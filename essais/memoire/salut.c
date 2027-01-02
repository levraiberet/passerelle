// Mesure de memoire : le plus petit programme console. « attends » : dit « pret » puis attend la fin de l'entree.
#include <windows.h>
#include <stdio.h>
#include <string.h>
int main(int argc, char **argv) {
	puts("salut");
	if (argc > 1 && !strcmp(argv[1], "attends")) {
		puts("pret"); fflush(stdout);
		char c; DWORD n;
		while (ReadFile(GetStdHandle(STD_INPUT_HANDLE), &c, 1, &n, NULL) && n) {}
	}
	return 0;
}
