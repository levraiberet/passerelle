// system() d'un programme lie a la bibliotheque statique de Visual C++ (/MT) : elle verifie que %ComSpec% existe.
#include <io.h>
#include <stdio.h>
#include <stdlib.h>
#include <windows.h>
int main(void) {
	STARTUPINFOA si = {sizeof si};
	PROCESS_INFORMATION pi;
	char l[] = "cmd.exe /c exit 6";
	DWORD c = 0;
	printf("existe=%d ", !_access(getenv("ComSpec"), 0));
	printf("system=%d ", system("exit 5"));
	if (CreateProcessA(getenv("ComSpec"), l, NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi)) { WaitForSingleObject(pi.hProcess, INFINITE); GetExitCodeProcess(pi.hProcess, &c); }
	printf("chemin=%lu\n", c);
	return 0;
}
