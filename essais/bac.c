// Essai du bac a sable : ce qu'un programme Windows voit et peut faire.
#include <windows.h>
#include <stdio.h>
#include <string.h>
static void essai(const char *p) {
	DWORD a = GetFileAttributesA(p);
	printf("%-28s %s\n", p, a == INVALID_FILE_ATTRIBUTES ? "invisible" : "visible");
}
static void ecrire(const char *p) {
	HANDLE h = CreateFileA(p, GENERIC_WRITE, 0, 0, CREATE_ALWAYS, 0, 0);
	printf("ecrire %-26s %s\n", p, h == INVALID_HANDLE_VALUE ? "refuse" : "possible");
	if (h != INVALID_HANDLE_VALUE) CloseHandle(h);
}
int main(int argc, char **argv) {
	if (argc > 1 && !strcmp(argv[1], "fils")) { essai("Z:\\data\\beretos\\wifi.conf"); return 3; }
	static const char *const voir[] = {"data\\secret.txt", "root\\secret.txt", "home\\secret.txt", "data\\beretos\\ssh\\cle", "data\\beretos\\wifi.conf", "data\\firefox\\cookies", "data\\maison\\jeton",
		"data\\perso\\secret.txt", "atelier\\data\\beretos\\wifi.conf", "atelier\\root\\secret.txt", "var\\tmp\\secret.txt", "tmp\\secret.txt", "run\\beretos\\ssh\\cle", "var\\lib\\containers\\secret.txt"};
	for (size_t i = 0; i < sizeof voir / sizeof *voir; i++) { char p[200]; snprintf(p, sizeof p, "Z:\\%s", voir[i]); essai(p); }
	for (int i = 1; i < argc; i++) essai(argv[i]);
	int n = 0;
	WIN32_FIND_DATAA f;
	HANDLE h = FindFirstFileA("Z:\\proc\\*", &f);
	if (h != INVALID_HANDLE_VALUE) do if (f.cFileName[0] >= '0' && f.cFileName[0] <= '9') n++; while (FindNextFileA(h, &f));
	printf("processus visibles : %d\n", n);
	ecrire("Z:\\etc\\passerelle-essai");
	ecrire("C:\\essai.txt");
	ecrire("Z:\\data\\Téléchargements\\essai.txt");
	char moi[600], cmd[700];
	GetModuleFileNameA(0, moi, sizeof moi);
	snprintf(cmd, sizeof cmd, "\"%s\" fils", moi);
	STARTUPINFOA si = {sizeof si};
	PROCESS_INFORMATION pi;
	DWORD code = 0;
	fflush(stdout);
	if (CreateProcessA(0, cmd, 0, 0, TRUE, 0, 0, 0, &si, &pi)) { WaitForSingleObject(pi.hProcess, 10000); GetExitCodeProcess(pi.hProcess, &code); }
	printf("programme fils : code %lu\n", code);
	return 7;
}
