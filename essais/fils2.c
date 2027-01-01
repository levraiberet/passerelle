// Beaucoup de fils courts : piles reutilisees, rien ne s'accumule. Puis le tas sollicite par 8 fils a la fois.
#include <windows.h>
#include <psapi.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static LONG n;
static DWORD WINAPI court(void *p) { char *b = malloc(200); memset(b, 1, 200); free(b); InterlockedIncrement(&n); return (DWORD)(size_t)p; }
static void *boite[8][256];
static DWORD WINAPI tas(void *p) { // blocs alloues par un fil, liberes par un autre ; contenu verifie
	unsigned g = (unsigned)(size_t)p, r = g * 7919 + 1, faux = 0;
	for (int i = 0; i < 300000; i++) {
		r = r * 1103515245 + 12345;
		size_t t = 8 + (r >> 8) % 1500; unsigned char *b = malloc(t); memset(b, (unsigned char)t, t); *(size_t *)b = t;
		unsigned char *v = InterlockedExchangePointer(&boite[(r >> 4) % 8][(r >> 20) % 256], b);
		if (v) { size_t k = *(size_t *)v; if (k < 8 || k > 1508 || (k > 8 && v[k - 1] != (unsigned char)k)) faux++; if (r & 64) { v = realloc(v, k + 100); if (*(size_t *)v != k) faux++; } free(v); }
		if (!(i & 1023)) { unsigned char *z = calloc(1, t); for (size_t j = 0; j < t; j++) faux += z[j] != 0; free(z); }
	}
	return faux;
}
int main(int argc, char **argv) {
	PROCESS_MEMORY_COUNTERS m; SIZE_T avant = 0; DWORD faux = 0, c;
	for (int i = 0; i < 6000; i++) {
		HANDLE h = CreateThread(0, 0, court, (void *)(size_t)i, 0, 0);
		if (!h) { printf("fil %d refuse\n", i); return 1; }
		WaitForSingleObject(h, INFINITE); GetExitCodeThread(h, &c); faux += c != (DWORD)i; CloseHandle(h);
		if (i == 500) { GetProcessMemoryInfo(GetCurrentProcess(), &m, sizeof m); avant = m.WorkingSetSize; }
	}
	GetProcessMemoryInfo(GetCurrentProcess(), &m, sizeof m);
	if (argc > 1) printf("memoire : %u Kio de plus\n", (unsigned)(m.WorkingSetSize > avant ? (m.WorkingSetSize - avant) >> 10 : 0));
	printf("fils : %ld, faux %lu, memoire stable %d\n", n, faux, m.WorkingSetSize < avant + (8u << 20));
	HANDLE h[8]; LARGE_INTEGER a, b, f; QueryPerformanceFrequency(&f); QueryPerformanceCounter(&a);
	for (int i = 0; i < 8; i++) h[i] = CreateThread(0, 0, tas, (void *)(size_t)i, 0, 0);
	WaitForMultipleObjects(8, h, TRUE, INFINITE); QueryPerformanceCounter(&b); faux = 0;
	for (int i = 0; i < 8; i++) { GetExitCodeThread(h[i], &c); faux += c; }
	if (argc > 1) printf("tas a 8 fils : %.0f ms\n", (b.QuadPart - a.QuadPart) * 1e3 / f.QuadPart);
	printf("tas : faux %lu\n", faux);
	return 0;
}
