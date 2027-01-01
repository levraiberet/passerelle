// Les copies de vite.h a la place de celles de la libc, pour tout le reste de la passerelle.
#include <cpuid.h>
#include "vite.h"
uint8_t vite_rep;
__attribute__((constructor)) static void mesure_processeur(void) {
	unsigned a, b, c, d;
	if (__get_cpuid_count(7, 0, &a, &b, &c, &d)) vite_rep = b >> 9 & 1;
}
#ifndef VITE_ESSAI // l'essai compare justement a la libc
#define F __attribute__((used, optimize("no-tree-loop-distribute-patterns")))
F void *memcpy(void *restrict d, const void *restrict s, size_t n) { return v_memmove(d, s, n); }
F void *memmove(void *d, const void *s, size_t n) { return v_memmove(d, s, n); }
F void *memset(void *d, int c, size_t n) { return v_memset(d, c, n); }
F void *memchr(const void *s, int c, size_t n) { return v_memchr(s, c, n); }
F size_t strlen(const char *s) { return v_strlen(s); }
F int strcmp(const char *a, const char *b) { return v_compare(a, b, (size_t)-1, 0); }
#endif
