// Tas : beaucoup de petits blocs alloues puis rendus. Verifie le contenu des blocs gardes, dit combien de memoire reste.
// « attends » : dit « pret » apres avoir tout rendu (mesure de memoire) ; la sortie finit par « tas : 0 faux ».
#include <windows.h>
#include <psapi.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define N 200000
static unsigned char *b[N];
static int taille[N], faux;
static unsigned graine = 1;
static int hasard(int n) { graine = graine * 1103515245 + 12345; return (graine >> 16) % n; }
static void prendre(HANDLE h, int i, int t) {
	b[i] = HeapAlloc(h, 0, t); taille[i] = t;
	if (!b[i]) { faux++; taille[i] = 0; return; }
	memset(b[i], i & 255, t);
}
static void rendre(HANDLE h, int i) {
	if (!b[i]) return;
	for (int k = 0; k < taille[i]; k += 97) if (b[i][k] != (i & 255)) { faux++; break; }
	if (taille[i] && b[i][taille[i] - 1] != (i & 255)) faux++;
	HeapFree(h, 0, b[i]); b[i] = NULL;
}
static unsigned long prive(void) {
	PROCESS_MEMORY_COUNTERS c = {sizeof c};
	return GetProcessMemoryInfo(GetCurrentProcess(), &c, sizeof c) ? (unsigned long)(c.PagefileUsage >> 10) : 0;
}
static DWORD WINAPI autre(void *h) { // un second fil alloue et rend en meme temps
	for (int tour = 0; tour < 20; tour++) {
		unsigned char *x[300];
		for (int i = 0; i < 300; i++) { x[i] = HeapAlloc(h, 8, 1 + i * 13 % 3000); if (x[i]) x[i][0] = i; }
		for (int i = 0; i < 300; i++) { if (x[i] && x[i][0] != (unsigned char)i) faux++; HeapFree(h, 0, x[i]); }
		Sleep(1);
	}
	return 0;
}
int main(int argc, char **argv) {
	HANDLE h = GetProcessHeap();
	HANDLE fil = CreateThread(NULL, 0, autre, h, 0, NULL);
	unsigned long avant = prive(), plein = 0;
	for (int tour = 0; tour < 3; tour++) {
		for (int i = 0; i < N; i++) prendre(h, i, tour == 2 ? 16 + hasard(2000) : 200 + tour * 300);
		if (prive() > plein) plein = prive();
		for (int i = 0; i < N; i++) if (i % 5000) rendre(h, i); // quelques blocs gardes, eparpilles
		for (int i = 0; i < N; i++) if (b[i]) { for (int k = 0; k < taille[i]; k++) if (b[i][k] != (i & 255)) { faux++; break; } }
		for (int i = 0; i < N; i++) rendre(h, i);
	}
	WaitForSingleObject(fil, INFINITE);
	// le tas resert apres avoir rendu ses pages : les blocs « a zero » le sont bien
	for (int i = 0; i < 20000; i++) { unsigned char *z = HeapAlloc(h, 8, 500); for (int k = 0; k < 500; k++) if (z[k]) { faux++; break; } memset(z, 7, 500); b[i] = z; taille[i] = 500; }
	for (int i = 0; i < 20000; i++) { HeapFree(h, 0, b[i]); b[i] = NULL; }
	printf("tas : prive %lu Kio au depart, %lu plein, %lu apres avoir tout rendu\n", avant, plein, prive());
	printf("tas : %d faux\n", faux);
	if (argc > 1 && !strcmp(argv[1], "attends")) {
		puts("pret"); fflush(stdout);
		char c; DWORD n;
		while (ReadFile(GetStdHandle(STD_INPUT_HANDLE), &c, 1, &n, NULL) && n) {}
	}
	return faux != 0;
}
