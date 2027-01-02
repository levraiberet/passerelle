// Banc des fonctions de fichiers : chemins absents, casse differente, grands dossiers. « banc_fichiers [passes] » ;
// en ns par appel (le meilleur des passes). Le resultat de chaque fonction est verifie : « 0 faux » a la fin.
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static LARGE_INTEGER F;
static int passes = 5, faux;
static double now(void) { LARGE_INTEGER t; QueryPerformanceCounter(&t); return t.QuadPart * 1e9 / F.QuadPart; }
#define MESURE(nom, n, ...) do { double best = 1e30; for (int p_ = 0; p_ < passes; p_++) { double a_ = now(); for (int i = 0; i < (n); i++) { __VA_ARGS__; } double d_ = (now() - a_) / (n); if (d_ < best) best = d_; } printf("%-30s %10.0f ns\n", nom, best); fflush(stdout); } while (0)
#define VRAI(c) do { if (!(c)) { if (faux < 20) printf("faux : ligne %d\n", __LINE__); faux++; } } while (0)
static int existe(const char *p) { return GetFileAttributesA(p) != INVALID_FILE_ATTRIBUTES; }
static void creer(const char *p) { HANDLE f = CreateFileA(p, GENERIC_WRITE, 0, 0, CREATE_ALWAYS, 0, 0); VRAI(f != INVALID_HANDLE_VALUE); CloseHandle(f); }
int main(int argc, char **argv) {
	if (argc > 1) passes = atoi(argv[1]);
	QueryPerformanceFrequency(&F);
	CreateDirectoryA("Banc", 0); CreateDirectoryA("Banc\\Sous", 0); CreateDirectoryA("Banc\\Gros", 0);
	creer("Banc\\Sous\\Fichier.dat"); creer("Racine.txt");
	char p[300], abs[600], abm[700];
	for (int i = 0; i < 2000; i++) { sprintf(p, "Banc\\Gros\\Ressource_%04d.bin", i); creer(p); }
	GetFullPathNameA("Banc\\Sous\\Fichier.dat", sizeof abs, abs, 0);
	strcpy(abm, abs); for (char *c = abm + 3; *c; c++) *c = *c >= 'a' && *c <= 'z' ? *c - 32 : *c >= 'A' && *c <= 'Z' ? *c + 32 : *c;
	MESURE("attributs presents", 5000, VRAI(existe("Banc\\Sous\\Fichier.dat")));
	MESURE("attributs complet", 5000, VRAI(existe(abs)));
	MESURE("attributs complet, autre casse", 2000, VRAI(existe(abm)));
	MESURE("autre casse relatif", 2000, VRAI(existe("BANC\\sous\\fichier.DAT")));
	MESURE("autre casse, un seul nom", 2000, VRAI(existe("racine.TXT")));
	MESURE("absent", 2000, VRAI(!existe("absent.tmp")));
	MESURE("absent, sous-dossier", 2000, VRAI(!existe("Banc\\Sous\\absent.dll")));
	MESURE("absent, dossier absent", 2000, VRAI(!existe("Banc\\Rien\\absent.dll")));
	MESURE("absent, 2000 fichiers", 300, VRAI(!existe("Banc\\Gros\\absent.dll")));
	MESURE("autre casse, 2000 fichiers", 300, VRAI(existe("banc\\gros\\ressource_1999.BIN")));
	MESURE("ouvrir+fermer", 3000, HANDLE f = CreateFileA("Banc\\Sous\\Fichier.dat", GENERIC_READ, 1, 0, OPEN_EXISTING, 0, 0); VRAI(f != INVALID_HANDLE_VALUE); CloseHandle(f));
	MESURE("ouvrir absent", 2000, VRAI(CreateFileA("Banc\\Sous\\absent", GENERIC_READ, 1, 0, OPEN_EXISTING, 0, 0) == INVALID_HANDLE_VALUE && GetLastError() == ERROR_FILE_NOT_FOUND));
	// un nom qui apparait, change de casse puis disparait : aucune reponse gardee d'avant
	for (int k = 0; k < 50; k++) {
		VRAI(!existe("banc\\gros\\NOUVEAU.tmp"));
		creer("Banc\\Gros\\Nouveau.tmp"); VRAI(existe("banc\\gros\\NOUVEAU.tmp"));
		VRAI(DeleteFileA("banc\\GROS\\nouveau.TMP")); VRAI(!existe("banc\\gros\\NOUVEAU.tmp"));
	}
	creer("MAJUSCULE.TMP"); VRAI(existe("majuscule.tmp")); DeleteFileA("majuscule.tmp"); VRAI(!existe("MAJUSCULE.TMP"));
	for (int i = 0; i < 2000; i++) { sprintf(p, "Banc\\Gros\\Ressource_%04d.bin", i); DeleteFileA(p); }
	DeleteFileA("Banc\\Sous\\Fichier.dat"); DeleteFileA("Racine.txt"); RemoveDirectoryA("Banc\\Gros"); RemoveDirectoryA("Banc\\Sous"); RemoveDirectoryA("Banc");
	printf("fichiers : %d faux\n", faux);
	return faux != 0;
}
