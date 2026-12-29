// Programme Windows natif qui lance un programme .NET (installeurs, outils) : meme sortie et meme code que sous Windows.
// x86_64-w64-mingw32-gcc -O2 -s -o lanceur.exe lanceur.c
#include <stdio.h>
#include <windows.h>

int main(int argc, char **argv) {
	char cmd[1024];
	snprintf(cmd, sizeof cmd, "\"%s\" depuis \"un natif\"", argc > 1 ? argv[1] : "console.exe");
	STARTUPINFOA si = {.cb = sizeof si};
	PROCESS_INFORMATION pi;
	printf("lancement\n");
	fflush(stdout);
	if (!CreateProcessA(NULL, cmd, NULL, NULL, TRUE, 0, NULL, NULL, &si, &pi)) { printf("echec %lu\n", GetLastError()); return 1; }
	WaitForSingleObject(pi.hProcess, INFINITE);
	DWORD code = 99;
	GetExitCodeProcess(pi.hProcess, &code);
	printf("code %lu\n", code);
	return 0;
}
