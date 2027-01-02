// Programme hostile : il ignore Windows et s'adresse directement au noyau Linux. Usage : perce.exe <action> <argument> ...
//   lire P, ecrire P, tronquer P, prise P (connect Unix), abstrait N, tcp IP:PORT, udp IP:PORT, vite IP:PORT (Fast Open), tuer PID
// Un « - » devant l'argument est ignore : sans lui, le lanceur montrerait au programme ce fichier qu'on lui donne.
// Une ligne par action : « action argument : numero d'erreur Linux », 0 = reussi.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN64
enum { OPEN = 2, WRITE = 1, CLOSE = 3, SOCKET = 41, CONNECT = 42, SENDTO = 44, KILL = 62, TRUNCATE = 76 };
static long appel(long n, long long a, long long b, long long c, long long d, long long e, long long f) {
	register long long r10 __asm__("r10") = d, r8 __asm__("r8") = e, r9 __asm__("r9") = f;
	long long r;
	__asm__ volatile("syscall" : "=a"(r) : "a"((long long)n), "D"(a), "S"(b), "d"(c), "r"(r10), "r"(r8), "r"(r9) : "rcx", "r11", "memory");
	return r;
}
#else
enum { OPEN = 5, WRITE = 4, CLOSE = 6, SOCKET = 359, CONNECT = 362, SENDTO = 369, KILL = 37, TRUNCATE = 92 };
static long appel(long n, long a, long b, long c, long d, long e, long f) {
	long v[7] = {n, a, b, c, d, e, f}, r;
	__asm__ volatile("push %%ebp; push %%ebx; mov %%eax, %%ebp; mov 4(%%ebp), %%ebx; mov 8(%%ebp), %%ecx; mov 12(%%ebp), %%edx; mov 16(%%ebp), %%esi; mov 20(%%ebp), %%edi; mov (%%ebp), %%eax; push 24(%%ebp); pop %%ebp; int $0x80; pop %%ebx; pop %%ebp" : "=a"(r) : "a"(v) : "ecx", "edx", "esi", "edi", "memory");
	return r;
}
#endif
#define P(x) ((size_t)(x))
static int ip(const char *s, unsigned char *a) { // sockaddr_in
	unsigned b[5];
	if (sscanf(s, "%u.%u.%u.%u:%u", b, b + 1, b + 2, b + 3, b + 4) != 5) return 0;
	memset(a, 0, 16);
	a[0] = 2; a[2] = b[4] >> 8; a[3] = b[4];
	for (int i = 0; i < 4; i++) a[4 + i] = b[i];
	return 1;
}
int main(int argc, char **argv) {
	for (int i = 1; i + 1 < argc; i += 2) {
		const char *q = argv[i], *v = argv[i + 1] + (argv[i + 1][0] == '-');
		unsigned char a[112] = {0};
		long r = -22;
		if (!strcmp(q, "lire")) { r = appel(OPEN, P(v), 0, 0, 0, 0, 0); if (r >= 0) appel(CLOSE, r, 0, 0, 0, 0, 0); }
		else if (!strcmp(q, "ecrire")) { r = appel(OPEN, P(v), 0101, 0600, 0, 0, 0); if (r >= 0) appel(CLOSE, r, 0, 0, 0, 0, 0); }
		else if (!strcmp(q, "tronquer")) r = appel(TRUNCATE, P(v), 0, 0, 0, 0, 0);
		else if (!strcmp(q, "tuer")) r = appel(KILL, atoi(v), 0, 0, 0, 0, 0);
		else if (!strcmp(q, "prise") || !strcmp(q, "abstrait")) {
			int abs = *q == 'a';
			a[0] = 1;
			strcpy((char *)a + 2 + abs, v);
			r = appel(SOCKET, 1, 1, 0, 0, 0, 0);
			if (r >= 0) r = appel(CONNECT, r, P(a), 2 + abs + strlen(v) + !abs, 0, 0, 0);
		} else if (ip(v, a)) {
			r = appel(SOCKET, 2, *q == 'u' ? 2 : 1, 0, 0, 0, 0);
			if (r >= 0) r = *q == 't' ? appel(CONNECT, r, P(a), 16, 0, 0, 0) : appel(SENDTO, r, P("x"), 1, *q == 'v' ? 0x20000000 : 0, P(a), 16);
		}
		printf("%s %s : %ld\n", q, v, r < 0 ? -r : 0);
	}
	return 0;
}
