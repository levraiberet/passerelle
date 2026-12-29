// Registre : types, tailles, enumeration, RegGetValue, suppression, HKCR, vues 32 et 64 bits, surveillance et
// ecritures simultanees de plusieurs programmes. N'ecrit que sous HKCU\Software\BeretEssai et deux cles a lui sous
// HKCU\Software\Classes, retirees a la fin.
#define _WIN32_WINNT 0x0A00
#include <windows.h>
#include <shlwapi.h>
#include <stdio.h>
#pragma comment(lib, "advapi32")
#pragma comment(lib, "shlwapi")

#define BASE L"Software\\BeretEssai"
#define ID L"{8d1f0a10-2b7e-4a53-9c11-424552455477}"
static const char *u(const wchar_t *w) {
	static char b[4][1024];
	static int n;
	char *s = b[n++ & 3];
	WideCharToMultiByte(CP_UTF8, 0, w, -1, s, 1024, 0, 0);
	return s;
}
static void query(HKEY k, const wchar_t *name) {
	BYTE d[256];
	DWORD type = 99, n = sizeof d;
	LONG r = RegQueryValueExW(k, name, 0, &type, d, &n);
	printf("%s : %ld type %lu taille %lu", u(name), r, type, r ? 0 : n);
	for (DWORD i = 0; !r && i < n && i < 24; i++) printf(" %02x", d[i]);
	puts("");
}
static void get(HKEY k, const wchar_t *name, DWORD flags, DWORD cap) {
	wchar_t d[256];
	memset(d, 0x55, sizeof d);
	DWORD type = 99, n = cap;
	LONG r = RegGetValueW(k, 0, name, flags, &type, d, &n);
	printf("get %s %08lx/%lu : %ld type %lu debut %04x", u(name), flags, cap, r, type, d[0]);
	if (r != ERROR_MORE_DATA && type != REG_EXPAND_SZ && wcscmp(name, L"chemin")) printf(" taille %lu", n);
	if (!r && (type == REG_SZ || type == REG_EXPAND_SZ)) printf(" [%s]", u(d));
	puts("");
}
static void list(HKEY k) {
	wchar_t name[128];
	for (DWORD i = 0;; i++) {
		DWORD n = 128;
		LONG r = RegEnumKeyExW(k, i, name, &n, 0, 0, 0, 0);
		if (r) { printf("fin des cles : %ld\n", r); break; }
		printf("cle %s %lu\n", u(name), n);
	}
	for (DWORD i = 0;; i++) {
		DWORD n = 128, type, size = 0;
		LONG r = RegEnumValueW(k, i, name, &n, 0, &type, 0, &size);
		if (r) { printf("fin des valeurs : %ld\n", r); break; }
		printf("valeur [%s] %lu type %lu taille %lu\n", u(name), n, type, size);
	}
	DWORD ns, ms, nv, mn, md;
	LONG r = RegQueryInfoKeyW(k, 0, 0, 0, &ns, &ms, 0, &nv, &mn, &md, 0, 0);
	printf("info %ld : %lu cles (%lu), %lu valeurs (%lu, %lu)\n", r, ns, ms, nv, mn, md);
}
static void set(HKEY k, const wchar_t *n, DWORD type, const void *d, DWORD size) { printf("pose %s : %ld\n", u(n), RegSetValueExW(k, n, 0, type, d, size)); }
static void child(const char *id) {
	HKEY k;
	RegCreateKeyExW(HKEY_CURRENT_USER, BASE L"\\Foule", 0, 0, 0, KEY_ALL_ACCESS, 0, &k, 0);
	for (int i = 0; i < 100; i++) {
		wchar_t n[32];
		swprintf(n, 32, L"f%hs_%d", id, i);
		DWORD v = i;
		if (RegSetValueExW(k, n, 0, REG_DWORD, (BYTE *)&v, 4)) exit(1);
	}
	RegCloseKey(k);
	exit(0);
}
int main(int argc, char **argv) {
	if (argc > 1) child(argv[1]);
	setvbuf(stdout, 0, _IONBF, 0);
	HKEY k, s, c;
	DWORD disp = 0;
	RegDeleteTreeW(HKEY_CURRENT_USER, BASE);
	printf("cree %ld", RegCreateKeyExW(HKEY_CURRENT_USER, BASE, 0, 0, 0, KEY_ALL_ACCESS, 0, &k, &disp));
	printf(" %lu\n", disp);
	printf("cree %ld", RegCreateKeyExW(HKEY_CURRENT_USER, BASE, 0, 0, 0, KEY_ALL_ACCESS, 0, &s, &disp));
	printf(" %lu\n", disp);
	RegCloseKey(s);
	printf("absente %ld\n", RegOpenKeyExW(HKEY_CURRENT_USER, BASE L"\\non", 0, KEY_READ, &s));
	DWORD d = 0x12345678;
	ULONGLONG q = 0x1122334455667788ull;
	set(k, L"texte", REG_SZ, L"abc", 8);
	set(k, L"sans zero", REG_SZ, L"abc", 6);
	set(k, L"chemin", REG_EXPAND_SZ, L"%SystemDrive%\\x", 32);
	set(k, L"liste", REG_MULTI_SZ, L"un\0deux\0", 18);
	set(k, L"nombre", REG_DWORD, &d, 4);
	set(k, L"long", REG_QWORD, &q, 8);
	set(k, L"octets", REG_BINARY, "\1\2\3\4\5", 5);
	set(k, L"", REG_SZ, L"défaut", 14);
	set(k, L"vide", REG_NONE, 0, 0);
	static const wchar_t *const names[] = {L"texte", L"sans zero", L"chemin", L"liste", L"nombre", L"long", L"octets", L"", L"vide", L"absente", L"TEXTE"};
	for (int i = 0; i < 11; i++) query(k, names[i]);
	DWORD n = 2, type;
	BYTE petit[4];
	printf("trop petit : %ld", RegQueryValueExW(k, L"texte", 0, &type, petit, &n));
	printf(" %lu %lu\n", n, type);
	printf("taille seule : %ld", RegQueryValueExW(k, L"texte", 0, 0, 0, &n));
	printf(" %lu\n", n);
	char a[64];
	n = sizeof a;
	printf("en A : %ld", RegQueryValueExA(k, "texte", 0, &type, (BYTE *)a, &n));
	printf(" %lu [%s]\n", n, a);
	get(k, L"texte", RRF_RT_REG_SZ, 512);
	get(k, L"sans zero", RRF_RT_REG_SZ, 512);
	get(k, L"texte", RRF_RT_REG_DWORD, 512);
	get(k, L"texte", RRF_RT_REG_DWORD | RRF_ZEROONFAILURE, 512);
	get(k, L"texte", RRF_RT_REG_SZ, 4);
	get(k, L"chemin", RRF_RT_REG_SZ, 512);
	get(k, L"chemin", RRF_RT_ANY, 512);
	get(k, L"chemin", RRF_RT_REG_EXPAND_SZ | RRF_NOEXPAND, 512);
	get(k, L"nombre", RRF_RT_DWORD, 512);
	get(k, L"long", RRF_RT_QWORD, 512);
	get(k, L"nombre", RRF_RT_QWORD, 512);
	get(k, L"octets", RRF_RT_REG_BINARY, 512);
	get(k, L"absente", RRF_RT_ANY, 512);
	const wchar_t *subs[] = {L"zeta", L"Alpha", L"beta", L"a1\\b1\\c1", L"_tiret", L"10", L"9"};
	for (int i = 0; i < 7; i++) { RegCreateKeyW(k, subs[i], &s); RegCloseKey(s); }
	list(k);
	printf("retire avec enfants : %ld\n", RegDeleteKeyW(k, L"a1"));
	printf("arbre : %ld\n", RegDeleteTreeW(k, L"a1"));
	printf("retiree : %ld\n", RegOpenKeyExW(k, L"a1", 0, KEY_READ, &s));
	printf("valeur : %ld\n", RegDeleteValueW(k, L"vide"));
	printf("valeur encore : %ld\n", RegDeleteValueW(k, L"vide"));
	printf("cle absente : %ld\n", RegDeleteKeyW(k, L"a1"));
	RegCreateKeyW(k, L"fermee", &s);
	RegCloseKey(s);
	RegCreateKeyW(k, L"perdue", &s);
	RegDeleteKeyW(k, L"perdue");
	printf("cle supprimee : %ld\n", RegSetValueExW(s, L"x", 0, REG_DWORD, (BYTE *)&d, 4));
	RegCloseKey(s);
	printf("SHSetValue : %ld\n", SHSetValueW(HKEY_CURRENT_USER, BASE L"\\sh", L"v", REG_DWORD, &d, 4));
	DWORD back = 0;
	n = 4;
	printf("SHGetValue : %ld", SHGetValueW(HKEY_CURRENT_USER, BASE L"\\sh", L"v", &type, &back, &n));
	printf(" %lx %lu\n", back, type);
	printf("SHDeleteKey : %ld\n", SHDeleteKeyW(k, L"sh"));
	long vn = sizeof a;
	printf("RegSetValue : %ld\n", RegSetValueA(k, "ancien", REG_SZ, "vieux", 5));
	printf("RegQueryValue : %ld", RegQueryValueA(k, "ancien", a, &vn));
	printf(" %ld [%s]\n", vn, a);
	// HKCR : fusion des classes de l'utilisateur et de la machine
	printf("classe : %ld\n", RegCreateKeyExW(HKEY_CURRENT_USER, L"Software\\Classes\\.beretessai", 0, 0, 0, KEY_ALL_ACCESS, 0, &c, 0));
	set(c, L"", REG_SZ, L"Beret.Fichier", 28);
	RegCloseKey(c);
	printf("par HKCR : %ld\n", RegOpenKeyExW(HKEY_CLASSES_ROOT, L".beretessai", 0, KEY_READ, &c));
	query(c, L"");
	RegCloseKey(c);
	printf("retrait : %ld\n", RegDeleteKeyW(HKEY_CURRENT_USER, L"Software\\Classes\\.beretessai"));
	printf("HKCR apres : %ld\n", RegOpenKeyExW(HKEY_CLASSES_ROOT, L".beretessai", 0, KEY_READ, &c));
	// vues : les classes CLSID ont deux vues
	RegDeleteTreeW(HKEY_CURRENT_USER, L"Software\\Classes\\Wow6432Node\\CLSID\\" ID);
	printf("vue 32 : %ld\n", RegCreateKeyExW(HKEY_CURRENT_USER, L"Software\\Classes\\CLSID\\" ID, 0, 0, 0, KEY_ALL_ACCESS | KEY_WOW64_32KEY, 0, &c, 0));
	set(c, L"", REG_SZ, L"trente-deux", 24);
	RegCloseKey(c);
	printf("par 64 : %ld\n", RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\Classes\\CLSID\\" ID, 0, KEY_READ | KEY_WOW64_64KEY, &c));
	printf("par le noeud : %ld\n", RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\Classes\\Wow6432Node\\CLSID\\" ID, 0, KEY_READ | KEY_WOW64_64KEY, &c));
	query(c, L"");
	RegCloseKey(c);
	printf("par 32 : %ld\n", RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\Classes\\CLSID\\" ID, 0, KEY_READ | KEY_WOW64_32KEY, &c));
	RegCloseKey(c);
	printf("retrait : %ld\n", RegDeleteKeyExW(HKEY_CURRENT_USER, L"Software\\Classes\\CLSID\\" ID, KEY_WOW64_32KEY, 0));
	// surveillance
	HANDLE ev = CreateEventW(0, 0, 0, 0), sub = CreateEventW(0, 0, 0, 0);
	printf("surveille : %ld\n", RegNotifyChangeKeyValue(k, FALSE, REG_NOTIFY_CHANGE_LAST_SET, ev, TRUE));
	printf("rien : %lu\n", WaitForSingleObject(ev, 100));
	set(k, L"change", REG_DWORD, &d, 4);
	printf("signal : %lu\n", WaitForSingleObject(ev, 2000));
	HKEY k2, k3;
	RegOpenKeyExW(HKEY_CURRENT_USER, BASE, 0, KEY_READ, &k2);
	RegOpenKeyExW(HKEY_CURRENT_USER, BASE, 0, KEY_READ, &k3);
	RegNotifyChangeKeyValue(k2, TRUE, REG_NOTIFY_CHANGE_NAME, sub, TRUE);
	set(k, L"change", REG_DWORD, &d, 4);
	printf("valeur seule : %lu\n", WaitForSingleObject(sub, 100));
	RegCreateKeyW(k, L"beta\\nouvelle", &s);
	RegCloseKey(s);
	printf("sous-cle : %lu\n", WaitForSingleObject(sub, 2000));
	// quatre programmes ecrivent ensemble
	wchar_t me[MAX_PATH];
	GetModuleFileNameW(0, me, MAX_PATH);
	HANDLE p[4];
	RegNotifyChangeKeyValue(k3, TRUE, REG_NOTIFY_CHANGE_NAME, sub, TRUE);
	for (int i = 0; i < 4; i++) {
		wchar_t cmd[600];
		// (le fils cree une sous-cle « Foule » : vu par la surveillance posee ci-dessus)
		STARTUPINFOW si = {sizeof si};
		PROCESS_INFORMATION pi = {0};
		swprintf(cmd, 600, L"\"%s\" %d", me, i);
		if (!CreateProcessW(0, cmd, 0, 0, FALSE, 0, 0, 0, &si, &pi)) printf("lancement %lu\n", GetLastError());
		p[i] = pi.hProcess;
		CloseHandle(pi.hThread);
	}
	printf("vu d'un autre programme : %lu\n", WaitForSingleObject(sub, 5000));
	WaitForMultipleObjects(4, p, TRUE, 30000);
	for (int i = 0; i < 4; i++) { DWORD e = 9; GetExitCodeProcess(p[i], &e); printf("fils %d : %lu\n", i, e); }
	RegOpenKeyExW(k, L"Foule", 0, KEY_READ, &s);
	n = 0;
	RegQueryInfoKeyW(s, 0, 0, 0, 0, 0, 0, &n, 0, 0, 0, 0);
	printf("valeurs ecrites : %lu\n", n);
	RegCloseKey(s);
	RegCloseKey(k);
	RegCloseKey(k2);
	RegCloseKey(k3);
	printf("fermeture signale : %lu\n", WaitForSingleObject(ev, 0));
	printf("menage : %ld", RegDeleteTreeW(HKEY_CURRENT_USER, BASE));
	printf(" %ld\n", RegOpenKeyExW(HKEY_CURRENT_USER, BASE, 0, KEY_READ, &k));
	return 0;
}
