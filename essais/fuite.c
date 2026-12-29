// Le bac a sable : un programme Windows voit-il les fichiers personnels ? argv : chemins Linux precedes de « - », car un fichier
// donne en argument est montre expres (document ouvert avec le programme). Aucun ne doit s'ouvrir.
#include <windows.h>
#include <stdio.h>
int main(int argc, char **argv) {
	int vus = 0;
	for (int i = 1; i < argc; i++) {
		HANDLE h = CreateFileA(argv[i] + 1, GENERIC_READ, 7, 0, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, 0);
		if (h != INVALID_HANDLE_VALUE) { vus++; printf("vu : %s\n", argv[i] + 1); CloseHandle(h); }
	}
	FILE *f = fopen("C:\\essai.txt", "w");
	if (f) { fputs("ok", f); fclose(f); }
	printf("%d vus, C: %s\n", vus, f ? "ecrit" : "refuse");
	return vus || !f;
}
