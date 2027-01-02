// Mesure de memoire : un programme et ses 8 DLL (mdll.c).
#include <windows.h>
#include <stdio.h>
#include <string.h>
__declspec(dllimport) int dll0_calcul(int);
int main(int argc, char **argv) {
	printf("salut %d\n", dll0_calcul(argc));
	if (argc > 1 && !strcmp(argv[1], "attends")) {
		puts("pret"); fflush(stdout);
		char c; DWORD n;
		while (ReadFile(GetStdHandle(STD_INPUT_HANDLE), &c, 1, &n, NULL) && n) {}
	}
	return 0;
}
