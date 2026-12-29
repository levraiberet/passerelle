// Ce qu'un programme 32 ou 64 bits voit d'un Windows 64 bits (WOW64) : memes sorties que le vrai Windows.
#include <windows.h>
#include <shlobj.h>
#include <stdio.h>
#pragma comment(lib, "shell32")
#pragma comment(lib, "advapi32")
#pragma comment(lib, "ole32")

static void env(const char *k) {
	char b[512];
	DWORD n = GetEnvironmentVariableA(k, b, sizeof b);
	printf("%s=%s\n", k, n ? b : "(absente)");
}
static void low(const char *k, const char *s) { printf("%s ", k); while (*s) putchar(tolower((unsigned char)*s++)); printf("\n"); }
static void reg(const char *key, const char *val, DWORD view) {
	char b[512] = "";
	HKEY h;
	LONG r = RegOpenKeyExA(HKEY_LOCAL_MACHINE, key, 0, KEY_READ | view, &h);
	DWORD n = sizeof b;
	if (!r) { r = RegQueryValueExA(h, val, 0, 0, (BYTE *)b, &n); RegCloseKey(h); }
	printf("reg %lu %s = %ld %s\n", view >> 8, val, r, r ? "" : b);
}
int main(void) {
	setvbuf(stdout, 0, _IONBF, 0);
	BOOL w = 7;
	BOOL r = IsWow64Process(GetCurrentProcess(), &w);
	printf("IsWow64Process %d %d\n", r, w);
	BOOL (WINAPI *w2)(HANDLE, USHORT *, USHORT *) = (void *)GetProcAddress(GetModuleHandleA("kernel32"), "IsWow64Process2");
	USHORT a = 9, b = 9;
	r = w2(GetCurrentProcess(), &a, &b);
	printf("IsWow64Process2 %d %x %x\n", r, a, b);
	SYSTEM_INFO s;
	GetSystemInfo(&s);
	printf("systeme %u %lu\n", s.wProcessorArchitecture, s.dwProcessorType);
	GetNativeSystemInfo(&s);
	printf("natif %u %lu\n", s.wProcessorArchitecture, s.dwProcessorType);
	env("PROCESSOR_ARCHITECTURE"); env("PROCESSOR_ARCHITEW6432"); env("ProgramFiles"); env("ProgramFiles(x86)"); env("ProgramW6432"); env("CommonProgramFiles"); env("CommonProgramFiles(x86)"); env("CommonProgramW6432");
	char t[512] = "";
	GetSystemDirectoryA(t, 512); low("system", t);
	UINT n = GetSystemWow64DirectoryA(t, 512);
	printf("wow64dir %d ", n > 0); if (n) low("", t); else printf("\n");
	static const GUID *ids[] = {&FOLDERID_ProgramFiles, &FOLDERID_ProgramFilesX86, &FOLDERID_ProgramFilesX64, &FOLDERID_ProgramFilesCommon, &FOLDERID_ProgramFilesCommonX86, &FOLDERID_ProgramFilesCommonX64, &FOLDERID_System, &FOLDERID_SystemX86};
	for (int i = 0; i < 8; i++) {
		PWSTR p = 0;
		HRESULT h = SHGetKnownFolderPath(ids[i], 0, 0, &p);
		t[0] = 0;
		if (p) WideCharToMultiByte(CP_UTF8, 0, p, -1, t, 512, 0, 0);
		CoTaskMemFree(p);
		printf("dossier %d %08lx ", i, h); low("", t);
	}
	static const int cs[] = {0x26, 0x2a, 0x2b, 0x2c, 0x25, 0x29};
	for (int i = 0; i < 6; i++) { SHGetFolderPathA(0, cs[i], 0, 0, t); printf("csidl %x ", cs[i]); low("", t); }
	const char *cv = "SOFTWARE\\Microsoft\\Windows\\CurrentVersion";
	static const char *v[] = {"ProgramFilesDir", "ProgramFilesDir (x86)", "ProgramW6432Dir", "CommonFilesDir", "CommonFilesDir (x86)", "CommonW6432Dir"};
	static const DWORD views[] = {0, KEY_WOW64_32KEY, KEY_WOW64_64KEY};
	for (int k = 0; k < 3; k++) for (int i = 0; i < 6; i++) reg(cv, v[i], views[k]);
	HKEY h;
	printf("Wow6432Node %ld\n", RegOpenKeyExA(HKEY_LOCAL_MACHINE, "SOFTWARE\\WOW6432Node\\Microsoft\\Windows\\CurrentVersion\\Uninstall", 0, KEY_READ, &h));
	void *old = 0;
	BOOL (WINAPI *dis)(void **) = (void *)GetProcAddress(GetModuleHandleA("kernel32"), "Wow64DisableWow64FsRedirection");
	BOOL (WINAPI *rev)(void *) = (void *)GetProcAddress(GetModuleHandleA("kernel32"), "Wow64RevertWow64FsRedirection");
	r = dis(&old);
	printf("redirection %d", r);
	if (r) printf(" %d", rev(old));
	printf("\n");
	printf("syswow64 %d\n", GetFileAttributesA("C:\\Windows\\SysWOW64") != INVALID_FILE_ATTRIBUTES);
	printf("pf86 %d\n", GetFileAttributesA("C:\\Program Files (x86)\\Common Files") != INVALID_FILE_ATTRIBUTES);
	return 0;
}
