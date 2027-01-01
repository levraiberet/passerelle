// Essai de vite.h contre la libc : tailles, alignements, recouvrements et fins de page. gcc -O2 -msse2 -DVITE_ESSAI essais/vite.c vite.c
#define _GNU_SOURCE
#include "../vite.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/mman.h>
static int faux;
#define VRAI(c) do { if (!(c)) { if (faux++ < 10) printf("faux ligne %d : n=%zu a=%zu b=%zu\n", __LINE__, n, a, b); } } while (0)
static int sg(int v) { return (v > 0) - (v < 0); }
__attribute__((noinline)) static void *mv(void *d, const void *s, size_t n) { return v_memmove(d, s, n); }
int main(void) {
	static uint8_t x[16384], y[16384], z[16384];
	for (int passe = 0; passe < 2; passe++) { // avec et sans « rep movsb »
		vite_rep = passe;
		for (size_t n = 0; n < 5000; n += n < 300 ? 1 : 97) for (size_t a = 0; a < 34; a += 3) for (size_t b = 0; b < 40; b += n < 300 ? 1 : 13) {
			for (size_t i = 0; i < n + 128; i++) x[i] = y[i] = rand();
			memcpy(z, x, n + 128); memmove(z + a, z + b, n); mv(x + a, x + b, n); VRAI(!memcmp(x, z, n + 128));
			memcpy(z, y, n + 128); memset(z + a, 7, n); v_memset(y + a, 7, n); VRAI(!memcmp(y, z, n + 128));
		}
	}
	char *p = (char *)mmap(NULL, 12288, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0), *q = (char *)mmap(NULL, 12288, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
	mprotect(p + 8192, 4096, PROT_NONE); mprotect(q + 8192, 4096, PROT_NONE); // la chaine finit au ras d'une page interdite
	for (size_t n = 0; n < 200; n++) for (size_t b = 0; b < 200; b += 1) {
		size_t a = n;
		char *s = p + 8192 - n - 1, *t = q + 8192 - n - 1 - b % 33;
		for (size_t i = 0; i < n; i++) s[i] = t[i] = "aZ[@`{zA\xe9 9"[rand() % 11];
		s[n] = t[n] = 0;
		VRAI(v_strlen(s) == n); VRAI(v_memchr(s, 0, n + 1) == s + n); VRAI(v_memchr(s, 'Z', n) == memchr(s, 'Z', n)); VRAI(!v_compare(s, t, -1, 0)); VRAI(!v_compare(s, t, -1, 1));
		if (n) { t[b % n] ^= b & 32 ? 32 : 1 + b % 90; if (!t[b % n]) t[b % n] = 'x'; }
		VRAI(sg(v_compare(s, t, -1, 0)) == sg(strcmp(s, t))); VRAI(sg(v_compare(s, t, -1, 1)) == sg(strcasecmp(s, t))); VRAI(sg(v_compare(s, t, b, 0)) == sg(strncmp(s, t, b))); VRAI(sg(v_compare(s, t, b, 1)) == sg(strncasecmp(s, t, b)));
		uint16_t *w = (uint16_t *)(p + 8192) - n - 1;
		for (size_t i = 0; i < n; i++) w[i] = 1 + rand() % 65535;
		w[n] = 0; VRAI(v_wcslen(w) == n);
	}
	printf("vite : %d faux\n", faux);
	return faux != 0;
}
