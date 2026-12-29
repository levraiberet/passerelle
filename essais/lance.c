// _spawn, _exec, start, cmd /k, recherche dans le PATH. Sortie identique a Windows. Se lance dans un dossier vide.
#include <windows.h>
#include <direct.h>
#include <process.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static char self[MAX_PATH];
static void file(const char *name, const char *text) {
	FILE *f = fopen(name, "wb");
	fputs(text, f);
	fclose(f);
}
static void run(const char *app, char *line) {
	STARTUPINFOA si = {sizeof si};
	PROCESS_INFORMATION pi;
	DWORD code = 0;
	fflush(stdout);
	if (!CreateProcessA(app, line, NULL, NULL, TRUE, 0, NULL, NULL, &si, &pi)) { printf("echec %lu\n", GetLastError()); return; }
	WaitForSingleObject(pi.hProcess, 20000);
	GetExitCodeProcess(pi.hProcess, &code);
	CloseHandle(pi.hThread); CloseHandle(pi.hProcess);
	printf("=%lu\n", code);
}
int main(int argc, char **argv) {
	setvbuf(stdout, NULL, _IONBF, 0);
	GetModuleFileNameA(NULL, self, sizeof self);
	if (argc > 1 && !strcmp(argv[1], "fils")) {
		printf("fils");
		for (int i = 2; i < argc; i++) printf(" [%s]", argv[i]);
		printf("\n");
		return 5;
	}
	if (argc > 1 && !strcmp(argv[1], "exec")) {
		printf("avant exec\n");
		_execl(self, self, "fils", "par", "execl", NULL);
		printf("apres exec : errno %d\n", errno);
		return 1;
	}
	if (argc > 1 && !strcmp(argv[1], "marque")) { // lance par start
		file(argv[2], "fait\n");
		return 0;
	}
	file("oui.bat", "@echo off\r\necho bat %1 %2\r\nexit /b 4\r\n");

	printf("--- spawn\n");
	printf("=%d\n", (int)_spawnl(_P_WAIT, self, "nom", "fils", "a", "b c", NULL));
	const char *v[] = {"nom", "fils", "vecteur", NULL};
	printf("=%d\n", (int)_spawnv(_P_WAIT, self, v));
	printf("=%d\n", (int)_spawnlp(_P_WAIT, "oui.bat", "oui.bat", "x", "y", NULL));
	intptr_t h = _spawnv(_P_NOWAIT, self, v);
	int status = -1;
	_cwait(&status, h, 0);
	printf("attendu =%d\n", status);
	int absent = _spawnl(_P_WAIT, "absent.exe", "absent.exe", NULL), why = errno;
	printf("absent =%d errno %d\n", absent, why);
	const wchar_t *w[] = {L"nom", L"fils", L"large", NULL};
	wchar_t wself[MAX_PATH];
	GetModuleFileNameW(NULL, wself, MAX_PATH);
	printf("=%d\n", (int)_wspawnv(_P_WAIT, wself, w));
	char line[2048];
	snprintf(line, sizeof line, "\"%s\" exec", self);
	STARTUPINFOA si = {sizeof si};
	PROCESS_INFORMATION pi;
	if (CreateProcessA(NULL, line, NULL, NULL, TRUE, 0, NULL, NULL, &si, &pi)) WaitForSingleObject(pi.hProcess, 20000);
	Sleep(1000); // sous Windows le programme lance par _exec survit a son lanceur

	printf("--- PATH\n");
	_mkdir("outils");
	CopyFileA(self, "outils\\trouvemoi.exe", FALSE);
	file("outils\\lot.cmd", "@echo off\r\necho lot du PATH %1\r\n");
	char seek[] = "trouvemoi fils par le PATH";
	run(NULL, seek);
	char cwd[MAX_PATH], path[8192];
	GetCurrentDirectoryA(sizeof cwd, cwd);
	snprintf(path, sizeof path, "%s\\outils;%s", cwd, getenv("PATH"));
	SetEnvironmentVariableA("PATH", path);
	run(NULL, seek);
	fflush(stdout);
	printf("=%d\n", system("trouvemoi fils par cmd"));
	printf("=%d\n", system("lot un"));
	printf("=%d\n", system("where lot.cmd >nul && echo where ok"));

	printf("--- start\n");
	snprintf(line, sizeof line, "start \"\" /b \"%s\" marque m1.txt", self);
	printf("=%d\n", system(line));
	for (int i = 0; i < 100 && GetFileAttributesA("m1.txt") == INVALID_FILE_ATTRIBUTES; i++) Sleep(50);
	printf("sans attendre : %d\n", GetFileAttributesA("m1.txt") != INVALID_FILE_ATTRIBUTES);
	snprintf(line, sizeof line, "start \"\" /b /wait \"%s\" fils par start", self);
	printf("=%d\n", system(line));

	printf("--- cmd /k\n");
	file("entree.txt", "set X=12\r\necho valeur %X%\r\nexit 6\r\n");
	// sortie de cmd /k filtree : l'invite contient le dossier courant
	printf("=%d\n", system("cmd /q /k echo depart < entree.txt > vu.txt"));
	printf("=%d\n", system("findstr /c:\"depart\" /c:\"valeur\" vu.txt >nul && echo lu"));
	printf("=%d\n", system("cmd /k exit 3 < entree.txt"));
	return 0;
}
