// Action personnalisee EXE : ecrit ses arguments dans le fichier donne en premier.
#include <stdio.h>
int main(int argc, char **argv) {
	if (argc < 2) { printf("app d'essai\n"); return 0; }
	FILE *f = fopen(argv[1], "w");
	if (!f) return 1;
	for (int i = 2; i < argc; i++) fprintf(f, "%s\n", argv[i]);
	fclose(f);
	return 0;
}
