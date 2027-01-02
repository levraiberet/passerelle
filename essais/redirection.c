// Redirection WOW64 : un programme 32 bits qui demande System32 va dans SysWOW64 ; Sysnative est le vrai System32.
// Les essais d'ecriture ne tournent que la ou System32 se laisse ecrire (pas sur un vrai Windows sans elevation).
#include <windows.h>
#include <stdio.h>

static int faux;
#define V(x) do { if (!(x)) { faux++; printf("faux ligne %d : %s (erreur %lu)\n", __LINE__, #x, GetLastError()); } } while (0)
static int la(const char *p) { return GetFileAttributesA(p) != INVALID_FILE_ATTRIBUTES; }
static int cree(const char *p) {
	HANDLE f = CreateFileA(p, GENERIC_WRITE, 0, 0, CREATE_ALWAYS, 0, 0);
	if (f == INVALID_HANDLE_VALUE) return 0;
	CloseHandle(f);
	return 1;
}
int main(void) {
	int w32 = sizeof(void *) == 4;
	void *old = (void *)1;
	BOOL r = Wow64DisableWow64FsRedirection(&old);
	if (w32) { V(r && !old); V(Wow64RevertWow64FsRedirection(old)); }
	else V(!r && GetLastError() == ERROR_INVALID_FUNCTION);
	V(la("C:\\Windows\\System32") && la("C:\\Windows\\SysWOW64"));
	V(la("C:\\Windows\\Sysnative") == w32);
	if (!cree("C:\\Windows\\System32\\essai_redir.txt")) printf("ecriture : pas les droits\n");
	else {
		V(la("C:\\Windows\\SysWOW64\\essai_redir.txt") == w32);
		if (w32) {
			V(!la("C:\\Windows\\Sysnative\\essai_redir.txt"));
			Wow64DisableWow64FsRedirection(&old);
			V(!la("C:\\Windows\\System32\\essai_redir.txt")); // le vrai System32
			V(cree("C:\\Windows\\System32\\essai_natif.txt"));
			Wow64RevertWow64FsRedirection(old);
			V(la("C:\\Windows\\Sysnative\\essai_natif.txt") && !la("C:\\Windows\\System32\\essai_natif.txt"));
			V(DeleteFileA("C:\\Windows\\Sysnative\\essai_natif.txt"));
		}
		V(DeleteFileA("c:/windows/system32/essai_redir.txt"));
		V(!la("C:\\Windows\\SysWOW64\\essai_redir.txt"));
	}
	printf("redirection : %d faux\n", faux);
	return faux != 0;
}
