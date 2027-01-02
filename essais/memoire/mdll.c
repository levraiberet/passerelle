// Mesure de memoire : une DLL de taille moyenne (code, constantes, table de pointeurs a reloger, donnees).
// Construite 8 fois avec -DNUMERO=0..7 ; la DLL n appelle la DLL n+1.
#include <windows.h>
#include <stdio.h>
#include <string.h>
#define CAT_(a, b) a##b
#define CAT(a, b) CAT_(a, b)
#define F(i) static int f##i(int x) { return x * (1##i) + (x >> 3) + (int)strlen("fonction " #i " de la DLL"); }
#define R(M, p) M(p##0) M(p##1) M(p##2) M(p##3) M(p##4) M(p##5) M(p##6) M(p##7) M(p##8) M(p##9)
#define R2(M, p) R(M, p##0) R(M, p##1) R(M, p##2) R(M, p##3) R(M, p##4) R(M, p##5) R(M, p##6) R(M, p##7) R(M, p##8) R(M, p##9)
#define R3(M) R2(M, 0) R2(M, 1) R2(M, 2) R2(M, 3) R2(M, 4) R2(M, 5) R2(M, 6) R2(M, 7) R2(M, 8) R2(M, 9)
R3(F)
#define P(i) f##i,
static int (*const table[])(int) = { R3(P) };
#define S(i) "message numero " #i " avec un peu de texte a garder en memoire",
const char *textes[] = { R3(S) };
char donnees[65536] = {1};
#if NUMERO < 7
__declspec(dllimport) int CAT(dll, CAT(SUIVANTE, _calcul))(int);
#endif
__declspec(dllexport) int CAT(dll, CAT(NUMERO, _calcul))(int x) {
	x += table[x % 1000](x) + (int)strlen(textes[x % 1000]) + donnees[x & 65535];
#if NUMERO < 7
	x += CAT(dll, CAT(SUIVANTE, _calcul))(x & 1023);
#endif
	return x;
}
BOOL WINAPI DllMain(HINSTANCE h, DWORD r, LPVOID p) { return TRUE; }
