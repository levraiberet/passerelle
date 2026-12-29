// Dossiers connus, CSIDL, registre et variables d'environnement : tous doivent dire la meme chose, comme sous Windows.
// Le dossier de l'utilisateur est remplace par %U dans la sortie.
#define _WIN32_WINNT 0x0A00
#define INITGUID
#include <windows.h>
#include <shlobj.h>
#include <knownfolders.h>
#include <userenv.h>
#include <stdio.h>
#pragma comment(lib, "shell32")
#pragma comment(lib, "ole32")
#pragma comment(lib, "advapi32")
#pragma comment(lib, "userenv")
#pragma comment(lib, "uuid")

static wchar_t user[MAX_PATH];
static const char *u(const wchar_t *w) {
	static char b[2048];
	wchar_t t[1024];
	size_t n = wcslen(user);
	if (n && !_wcsnicmp(w, user, n)) swprintf(t, 1024, L"%%U%s", w + n); else wcsncpy_s(t, 1024, w, _TRUNCATE);
	WideCharToMultiByte(CP_UTF8, 0, t, -1, b, sizeof b, 0, 0);
	return b;
}
#define F(x) {#x, &FOLDERID_##x}
int main(void) {
	static const struct { const char *name; const KNOWNFOLDERID *id; } f[] = {F(Desktop), F(Documents), F(Downloads), F(Pictures), F(Music), F(Videos), F(Profile), F(RoamingAppData), F(LocalAppData), F(LocalAppDataLow),
		F(ProgramData), F(Public), F(PublicDesktop), F(PublicDocuments), F(Windows), F(System), F(SystemX86), F(Fonts), F(ProgramFiles), F(ProgramFilesX86), F(ProgramFilesCommon), F(ProgramFilesCommonX86),
		F(Programs), F(StartMenu), F(Startup), F(CommonPrograms), F(CommonStartMenu), F(CommonStartup), F(SendTo), F(Recent), F(Favorites), F(Templates), F(History), F(InternetCache), F(Cookies), F(SavedGames), F(UserProgramFiles), F(QuickLaunch)};
	GetEnvironmentVariableW(L"USERPROFILE", user, MAX_PATH);
	for (int i = 0; i < (int)(sizeof f / sizeof *f); i++) {
		wchar_t *p = 0;
		HRESULT h = SHGetKnownFolderPath(f[i].id, KF_FLAG_DONT_VERIFY, 0, &p);
		printf("%s : %08lx %s\n", f[i].name, (unsigned long)h, p ? u(p) : "");
		CoTaskMemFree(p);
	}
	GUID none = {1, 2, 3, {4}};
	wchar_t *p = 0;
	printf("inconnu : %08lx %d\n", (unsigned long)SHGetKnownFolderPath(&none, 0, 0, &p), p == 0);
	for (int c = 0; c < 62; c++) {
		wchar_t b[MAX_PATH] = L"";
		HRESULT h = SHGetFolderPathW(0, c, 0, SHGFP_TYPE_CURRENT, b);
		if (c == 1 || c == 3 || c == 4 || c == 10 || c == 12 || c == 15 || c == 17 || c == 18 || c == 19 || c == 27 || c == 29 || c == 30 || c == 31 || c >= 45) continue; // virtuels ou absents chez nous
		printf("csidl %d : %08lx %s\n", c, (unsigned long)h, u(b));
	}
	wchar_t b[MAX_PATH];
	BOOL sp = SHGetSpecialFolderPathW(0, b, CSIDL_APPDATA, FALSE); // l'ordre d'evaluation des arguments n'est pas fixe
	printf("special : %d %s\n", sp, u(b));
	printf("sous-dossier : %08lx ", (unsigned long)SHGetFolderPathAndSubDirW(0, CSIDL_LOCAL_APPDATA, 0, 0, L"Beret\\x", b));
	puts(u(b));
	static const char *const vars[] = {"APPDATA", "LOCALAPPDATA", "ProgramData", "ALLUSERSPROFILE", "PUBLIC", "ProgramFiles", "ProgramFiles(x86)", "ProgramW6432", "CommonProgramFiles", "CommonProgramFiles(x86)", "SystemRoot", "windir", "SystemDrive", "HOMEDRIVE", "PATHEXT", "OS"};
	for (int i = 0; i < (int)(sizeof vars / sizeof *vars); i++) {
		wchar_t n[64], v[1024] = L"(absente)";
		MultiByteToWideChar(CP_UTF8, 0, vars[i], -1, n, 64);
		GetEnvironmentVariableW(n, v, 1024);
		printf("%s=%s\n", vars[i], u(v));
	}
	wchar_t x[300];
	ExpandEnvironmentStringsW(L"%APPDATA%\\a;%inconnue%;%ProgramData%", x, 300);
	printf("developpe : %s\n", u(x));
	static const wchar_t *const names[] = {L"Desktop", L"Personal", L"AppData", L"Local AppData", L"{374DE290-123F-4565-9164-39C4925E467B}", L"My Pictures", L"Programs", L"Start Menu", L"Startup"};
	static const wchar_t *const keys[] = {L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\Shell Folders", L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\User Shell Folders"};
	for (int k = 0; k < 2; k++) for (int i = 0; i < 9; i++) {
		wchar_t v[600] = L"";
		DWORD n = sizeof v, type = 0;
		LONG r = RegGetValueW(HKEY_CURRENT_USER, keys[k], names[i], RRF_RT_ANY | RRF_NOEXPAND, &type, v, &n);
		printf("reg%d %ls : %ld %lu %s\n", k, names[i], r, type, u(v));
	}
	static const wchar_t *const common[] = {L"Common Desktop", L"Common Programs", L"Common AppData"};
	for (int i = 0; i < 3; i++) {
		wchar_t v[600] = L"";
		DWORD n = sizeof v;
		LONG r = RegGetValueW(HKEY_LOCAL_MACHINE, keys[0], common[i], RRF_RT_REG_SZ, 0, v, &n);
		printf("hklm %ls : %ld %s\n", common[i], r, u(v));
	}
	static const wchar_t *const machine[] = {L"ProgramFilesDir", L"CommonFilesDir", L"ProgramFilesPath"};
	for (int i = 0; i < 3; i++) {
		wchar_t v[600] = L"";
		DWORD n = sizeof v;
		LONG r = RegGetValueW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion", machine[i], RRF_RT_REG_SZ, 0, v, &n);
		printf("%ls : %ld %s\n", machine[i], r, u(v));
	}
	static const wchar_t *const nt[] = {L"CurrentVersion", L"InstallationType", L"SystemRoot"};
	for (int i = 0; i < 3; i++) {
		wchar_t v[200] = L"";
		DWORD n = sizeof v;
		LONG r = RegGetValueW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion", nt[i], RRF_RT_REG_SZ, 0, v, &n);
		printf("%ls : %ld %s\n", nt[i], r, u(v));
	}
	DWORD major = 0, n = 4, type = 0;
	LONG r = RegGetValueW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion", L"CurrentMajorVersionNumber", RRF_RT_REG_DWORD, &type, &major, &n);
	printf("majeure : %ld %lu %lu\n", r, type, major);
	HANDLE t;
	OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &t);
	DWORD m = MAX_PATH;
	printf("profil %d %s\n", GetUserProfileDirectoryW(t, b, &m), u(b));
	m = MAX_PATH;
	printf("tous %d %s\n", GetAllUsersProfileDirectoryW(b, &m), u(b));
	return 0;
}
