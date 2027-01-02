// Fonctions de fond (fond.c, fond_shell.c) : la sortie doit etre celle du vrai Windows.
#define _WIN32_WINNT 0x0A00
#include <windows.h>
#include <shlwapi.h>
#include <shlobj.h>
#include <stdio.h>
#include <string.h>

#define F(dll, ret, name, args) static ret (WINAPI *p##name) args; if (!p##name) p##name = (void *)GetProcAddress(LoadLibraryA(dll), #name); if (!p##name) { printf("absente : %s\n", #name); faux++; }
#define C(ret, name, args) static ret (__cdecl *p##name) args = 0; p##name = (void *)GetProcAddress(LoadLibraryA("msvcrt.dll"), #name); if (!p##name) { printf("absente : %s\n", #name); faux++; }
static int faux;
static const char *u8(const WCHAR *w) { static char b[8][600]; static int i; i = (i + 1) & 7; WideCharToMultiByte(CP_UTF8, 0, w, -1, b[i], 600, 0, 0); return b[i]; }

static void modules(void) {
	HMODULE h = 0;
	BOOL r = GetModuleHandleExA(0, "kernel32.dll", &h);
	printf("GetModuleHandleExA %d %d\n", r, h == GetModuleHandleA("kernel32"));
	char t[MAX_PATH], dir[MAX_PATH], b[200];
	GetTempPathA(MAX_PATH, dir);
	UINT u = GetTempFileNameA(dir, "abcdef", 0, t);
	const char *n = strrchr(t, '\\');
	printf("GetTempFileNameA %d %.3s %s %d\n", u != 0, n + 1, strrchr(t, '.'), GetFileAttributesA(t) != INVALID_FILE_ATTRIBUTES);
	DeleteFileA(t);
	SetEnvironmentVariableA("ESSAI_FOND", "valeur");
	DWORD k = ExpandEnvironmentStringsA("a %ESSAI_FOND% %PAS_LA% b", b, sizeof b);
	printf("ExpandEnvironmentStringsA %lu [%s]\n", k, b);
	k = ExpandEnvironmentStringsA("%ESSAI_FOND%", b, 2);
	printf("trop court %lu\n", k);
	WIN32_FIND_DATAA fd;
	char moi[MAX_PATH];
	GetModuleFileNameA(0, moi, MAX_PATH);
	HANDLE f = FindFirstFileExA(moi, FindExInfoBasic, &fd, FindExSearchNameMatch, 0, 0);
	printf("FindFirstFileExA %d %d\n", f != INVALID_HANDLE_VALUE, f != INVALID_HANDLE_VALUE && !lstrcmpiA(fd.cFileName, strrchr(moi, '\\') + 1));
	if (f != INVALID_HANDLE_VALUE) FindClose(f);
	F("userenv.dll", BOOL, CreateEnvironmentBlock, (void **, HANDLE, BOOL));
	F("userenv.dll", BOOL, DestroyEnvironmentBlock, (void *));
	void *env = 0;
	if (pCreateEnvironmentBlock && pCreateEnvironmentBlock(&env, 0, TRUE)) {
		int vu = 0;
		for (WCHAR *p = env; *p; p += lstrlenW(p) + 1) vu |= !lstrcmpW(p, L"ESSAI_FOND=valeur");
		printf("CreateEnvironmentBlock 1 %d\n", vu);
		pDestroyEnvironmentBlock(env);
	}
}
static DWORD WINAPI rien(void *p) { return (DWORD)(ULONG_PTR)p + 1; }
static void processus(void) {
	DWORD tid, code = 0, old = 0;
	HANDLE t = CreateRemoteThread(GetCurrentProcess(), 0, 0, rien, (void *)41, 0, &tid);
	WaitForSingleObject(t, INFINITE);
	GetExitCodeThread(t, &code);
	F("kernel32.dll", DWORD, GetProcessIdOfThread, (HANDLE));
	printf("CreateRemoteThread %d %lu, GetProcessIdOfThread %d\n", t != 0, code, pGetProcessIdOfThread(GetCurrentThread()) == GetCurrentProcessId());
	CloseHandle(t);
	void *m = VirtualAlloc(0, 8192, MEM_COMMIT, PAGE_READWRITE);
	BOOL pr = VirtualProtectEx(GetCurrentProcess(), m, 4096, PAGE_READONLY, &old);
	printf("VirtualProtectEx %d %lu", pr, old);
	printf(", VirtualFreeEx %d\n", VirtualFreeEx(GetCurrentProcess(), m, 0, MEM_RELEASE));
	SIZE_T mi = 0, ma = 0;
	BOOL r = GetProcessWorkingSetSize(GetCurrentProcess(), &mi, &ma);
	printf("GetProcessWorkingSetSize %d %d\n", r, mi && ma > mi);
	ULONG info = 9;
	SIZE_T got = 0;
	r = HeapQueryInformation(GetProcessHeap(), HeapCompatibilityInformation, &info, sizeof info, &got);
	printf("HeapQueryInformation %d %d %lu\n", r, (int)got, info);
	HANDLE tas[64];
	printf("GetProcessHeaps %d\n", GetProcessHeaps(64, tas) >= 1);
	void *g = GlobalAlloc(GMEM_FIXED, 10);
	printf("GlobalHandle %d, GlobalFlags %u\n", GlobalHandle(g) == g, GlobalFlags(g));
	GlobalFree(g);
	GROUP_AFFINITY a;
	r = GetThreadGroupAffinity(GetCurrentThread(), &a);
	printf("GetThreadGroupAffinity %d %d %d\n", r, a.Group, a.Mask != 0);
	F("kernel32.dll", HANDLE, CreateMemoryResourceNotification, (int));
	F("kernel32.dll", BOOL, QueryMemoryResourceNotification, (HANDLE, BOOL *));
	BOOL etat = 7;
	HANDLE bas = pCreateMemoryResourceNotification(0);
	pQueryMemoryResourceNotification(bas, &etat);
	printf("memoire basse %d %d", bas != 0, etat);
	pQueryMemoryResourceNotification(pCreateMemoryResourceNotification(1), &etat);
	printf(", haute %d\n", etat);
	F("kernel32.dll", WORD, RtlCaptureStackBackTrace, (DWORD, DWORD, void **, DWORD *));
	void *pile[20];
	WORD n = pRtlCaptureStackBackTrace(0, 20, pile, 0);
	HMODULE moi = GetModuleHandleA(0), m0 = 0;
	GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (const char *)pile[0], &m0);
	printf("RtlCaptureStackBackTrace %d %d\n", n >= 2, m0 == moi);
	SYSTEM_POWER_STATUS ps;
	r = GetSystemPowerStatus(&ps);
	printf("GetSystemPowerStatus %d %d\n", r, ps.ACLineStatus <= 1 || ps.ACLineStatus == 255);
	UINT32 len = 0;
	F("kernel32.dll", LONG, GetCurrentPackageFullName, (UINT32 *, WCHAR *));
	printf("GetCurrentPackageFullName %ld\n", pGetCurrentPackageFullName(&len, 0));
	SYSTEMTIME st;
	GetLocalTime(&st);
	r = SetLocalTime(&st);
	printf("SetLocalTime %d %lu\n", r, r ? 0 : GetLastError());
	ACTCTXW ac = { sizeof ac, 0, L"C:\\absent\\rien.manifest" };
	HANDLE h = CreateActCtxW(&ac);
	printf("CreateActCtxW %d %lu\n", h == INVALID_HANDLE_VALUE, GetLastError() == ERROR_FILE_NOT_FOUND ? 2 : GetLastError());
}
static void lieu(void) {
	F("kernel32.dll", int, GetGeoInfoW, (LONG, DWORD, WCHAR *, int, LANGID));
	F("kernel32.dll", int, ResolveLocaleName, (const WCHAR *, WCHAR *, int));
	int geos[] = { 84, 244, 242, 94, 217, 118 }, types[] = { 1, 4, 5, 12 };
	WCHAR b[100];
	for (int i = 0; i < 6; i++) {
		printf("geo %d :", geos[i]);
		for (int j = 0; j < 4; j++) { int n = pGetGeoInfoW(geos[i], types[j], b, 100, 0); printf(" %d:%s", n, n ? u8(b) : "-"); }
		printf("\n");
	}
	const WCHAR *noms[] = { L"fr-FR", L"fr", L"en-US", L"de", L"it-IT" };
	for (int i = 0; i < 5; i++) { int n = pResolveLocaleName(noms[i], b, 100); printf("ResolveLocaleName %s -> %d %s\n", u8(noms[i]), n, n ? u8(b) : "-"); }
	F("kernel32.dll", int, FindStringOrdinal, (DWORD, const WCHAR *, int, const WCHAR *, int, BOOL));
	DWORD modes[] = { 0x400000, 0x800000, 0x100000, 0x200000 };
	for (int i = 0; i < 4; i++)
		printf("FindStringOrdinal %lx : %d %d %d\n", modes[i], pFindStringOrdinal(modes[i], L"abcABCabc", -1, L"abc", -1, FALSE), pFindStringOrdinal(modes[i], L"abcABCabc", -1, L"abc", -1, TRUE), pFindStringOrdinal(modes[i], L"xyz", -1, L"abc", -1, TRUE));
}
static void chemins(void) {
	static const WCHAR *spec[][2] = { {L"a.txt", L"*.txt"}, {L"A.TXT", L"*.txt"}, {L"a.txt", L"*.*"}, {L"a", L"*.*"}, {L"a.doc", L"*.txt;*.doc"}, {L"a.doc", L"*.txt; *.doc"},
		{L"abc", L"a?c"}, {L"abc", L"a*"}, {L"abc", L"*b*"}, {L"abc", L"b"}, {L"", L"*"}, {L"a.tar.gz", L"*.gz"}, {L"C:\\x\\a.txt", L"*.txt"} };
	for (int i = 0; i < 13; i++) printf("PathMatchSpecW %d", PathMatchSpecW(spec[i][0], spec[i][1]));
	printf("\n");
	static const WCHAR *canon[] = { L"C:\\a\\..\\b", L"C:\\a\\.\\b", L"C:\\a\\b\\..", L"C:\\..", L"C:\\a\\..\\..\\b", L"a\\..\\b", L"..\\a", L"C:\\a\\.", L"\\a\\..", L"C:\\", L"C:", L"", L"\\\\srv\\part\\..\\x", L"C:\\a\\..." };
	WCHAR b[MAX_PATH];
	for (int i = 0; i < 14; i++) { BOOL r = PathCanonicalizeW(b, canon[i]); printf("PathCanonicalizeW [%s] %d [%s]\n", u8(canon[i]), r, u8(b)); }
	static const WCHAR *p[] = { L"C:\\a\\b.txt", L"C:\\a\\b", L"C:\\a.b\\c", L"b.tar.gz", L"C:\\a\\", L"C:\\", L"a b.c d", L"\\\\srv\\x" };
	F("kernelbase.dll", HRESULT, PathCchRemoveFileSpec, (WCHAR *, size_t));
	for (int i = 0; i < 8; i++) {
		lstrcpyW(b, p[i]); PathRemoveExtensionW(b); printf("[%s] ext=[%s]", u8(p[i]), u8(b));
		lstrcpyW(b, p[i]); WCHAR *q = PathRemoveBackslashW(b); printf(" anti=[%s] %d", u8(b), (int)(q - b));
		lstrcpyW(b, p[i]); HRESULT h = pPathCchRemoveFileSpec(b, MAX_PATH); printf(" dossier=%lx [%s] unc=%d\n", (unsigned long)h, u8(b), PathIsUNCW(p[i]));
	}
	printf("StrCmp %d %d %d %d %d\n", StrCmpW(L"a", L"B") < 0, StrCmpW(L"a", L"A") < 0, StrCmpIW(L"aBc", L"AbC"), StrCmpNW(L"abcd", L"abce", 3), StrCmpNIW(L"ABx", L"aby", 3) < 0);
	const WCHAR *s = L"Bonjour le Monde";
	printf("StrStr %d %d %d\n", (int)(StrStrIW(s, L"MONDE") - s), StrStrW(s, L"MONDE") == 0, (int)(StrStrW(s, L"le") - s));
	printf("StrChr %d %d %d %d\n", (int)(StrChrW(s, 'o') - s), (int)(StrChrIW(s, 'M') - s), (int)(StrRChrW(s, 0, 'o') - s), (int)(StrRChrIW(s, s + 5, 'O') - s));
	WCHAR *d = 0;
	HRESULT h = SHStrDupW(s, &d);
	printf("SHStrDupW %ld %d\n", h, !lstrcmpW(d, s));
	CoTaskMemFree(d);
	WCHAR tmp[MAX_PATH], full[MAX_PATH];
	GetTempPathW(MAX_PATH, tmp);
	swprintf(full, MAX_PATH, L"%lsessai_fond_%lu\\x\\y", tmp, GetCurrentProcessId());
	int r1 = SHCreateDirectoryExW(0, full, 0), r2 = SHCreateDirectoryExW(0, full, 0), r3 = SHCreateDirectoryExW(0, L"relatif\\x", 0);
	printf("SHCreateDirectoryExW %d %d %d\n", r1, r2, r3);
	RemoveDirectoryW(full); PathRemoveFileSpecW(full); RemoveDirectoryW(full); PathRemoveFileSpecW(full); RemoveDirectoryW(full);
}
typedef void *HS;
static void winrt(void) {
	F("combase.dll", HRESULT, WindowsCreateString, (const WCHAR *, UINT32, HS *));
	F("combase.dll", HRESULT, WindowsCreateStringReference, (const WCHAR *, UINT32, void *, HS *));
	F("combase.dll", HRESULT, WindowsDuplicateString, (HS, HS *));
	F("combase.dll", HRESULT, WindowsDeleteString, (HS));
	F("combase.dll", const WCHAR *, WindowsGetStringRawBuffer, (HS, UINT32 *));
	F("combase.dll", UINT32, WindowsGetStringLen, (HS));
	F("combase.dll", HRESULT, WindowsConcatString, (HS, HS, HS *));
	F("combase.dll", HRESULT, WindowsCompareStringOrdinal, (HS, HS, INT32 *));
	F("combase.dll", HRESULT, RoInitialize, (int));
	F("combase.dll", void, RoUninitialize, (void));
	F("combase.dll", HRESULT, RoGetActivationFactory, (HS, const GUID *, void **));
	HRESULT h0;
	HS a = 0, b = 0, r = 0, c = 0, vide = (HS)1;
	char header[32];
	UINT32 n = 9;
	INT32 o = 9;
	printf("RoInitialize %lx\n", (unsigned long)pRoInitialize(1));
	printf("create %lx", (unsigned long)pWindowsCreateString(L"bonjour", 7, &a));
	h0 = pWindowsCreateString(L"", 0, &vide);
	printf(" %lx %d", (unsigned long)h0, vide == 0);
	printf(" ref %lx", (unsigned long)pWindowsCreateStringReference(L"abc", 3, header, &r));
	printf(" non termine %lx\n", (unsigned long)pWindowsCreateStringReference(L"abc", 2, header, &b));
	pWindowsDuplicateString(r, &b);
	const WCHAR *tx = pWindowsGetStringRawBuffer(b, &n);
	printf("copie %d %s %u\n", b != r, u8(tx), n);
	pWindowsConcatString(a, b, &c);
	printf("concat %s %u\n", u8(pWindowsGetStringRawBuffer(c, 0)), pWindowsGetStringLen(c));
	pWindowsCompareStringOrdinal(a, b, &o);
	tx = pWindowsGetStringRawBuffer(0, &n);
	printf("compare %d, nulle [%s] %u\n", o, u8(tx), n);
	pWindowsDeleteString(a); pWindowsDeleteString(b); pWindowsDeleteString(c); pWindowsDeleteString(r);
	GUID iid = { 0x35, 0, 0, { 0xc0, 0, 0, 0, 0, 0, 0, 0x46 } };
	void *f = (void *)1;
	pWindowsCreateString(L"Pas.Une.Classe", 14, &a);
	HRESULT h = pRoGetActivationFactory(a, &iid, &f);
	printf("classe inconnue %lx %d\n", (unsigned long)h, f == 0);
	pWindowsDeleteString(a);
	pRoUninitialize();
}
static void ecran(void) {
	RECT a = { 0, 0, 10, 10 }, b[] = { {0, 0, 5, 10}, {5, 0, 20, 20}, {2, 0, 4, 10}, {-5, -5, 20, 3}, {0, 0, 10, 10}, {20, 20, 30, 30} }, o;
	for (int i = 0; i < 6; i++) { int r = SubtractRect(&o, &a, &b[i]); printf("SubtractRect %d %ld %ld %ld %ld\n", r, o.left, o.top, o.right, o.bottom); }
	DEVMODEW dm = { 0 };
	dm.dmSize = sizeof dm;
	BOOL r = EnumDisplaySettingsW(0, ENUM_CURRENT_SETTINGS, &dm);
	printf("EnumDisplaySettingsW %d %d %d\n", r, dm.dmPelsWidth == (DWORD)GetSystemMetrics(SM_CXSCREEN), dm.dmBitsPerPel == 32);
	DISPLAY_DEVICEW dd = { sizeof dd };
	r = EnumDisplayDevicesW(0, 0, &dd, 0);
	printf("EnumDisplayDevicesW %d %s %d\n", r, u8(dd.DeviceName), (dd.StateFlags & DISPLAY_DEVICE_PRIMARY_DEVICE) != 0);
	HDC dc = CreateDCW(L"DISPLAY", 0, 0, 0);
	int bits = GetDeviceCaps(dc, BITSPIXEL);
	printf("CreateDCW %d %d %d\n", dc != 0, bits == 32, dc && DeleteDC(dc));
	CURSORINFO ci = { sizeof ci };
	printf("GetCursorInfo %d\n", GetCursorInfo(&ci));
	HMENU m = CreateMenu();
	printf("IsMenu %d %d\n", IsMenu(m), IsMenu((HMENU)(ULONG_PTR)0x1234567));
	DestroyMenu(m);
}
static void bibliotheque(void) {
	C(int, _getpid, (void));
	C(wchar_t *, _ultow, (unsigned long, wchar_t *, int));
	C(int, _itow_s, (int, wchar_t *, size_t, int));
	C(int, wcsncat_s, (wchar_t *, size_t, const wchar_t *, size_t));
	C(int, _snwprintf_s, (wchar_t *, size_t, size_t, const wchar_t *, ...));
	C(int, _wcslwr_s, (wchar_t *, size_t));
	wchar_t b[40] = L"";
	printf("_getpid %d\n", p_getpid() == (int)GetCurrentProcessId());
	printf("_ultow %s\n", u8(p_ultow(4294967295u, b, 16)));
	int r = p_itow_s(-1234, b, 40, 10);
	printf("_itow_s %d %s\n", r, u8(b));
	lstrcpyW(b, L"ab");
	r = pwcsncat_s(b, 40, L"cdef", 2);
	printf("wcsncat_s %d %s", r, u8(b));
	r = pwcsncat_s(b, 6, L"XYZ", (size_t)-1);
	printf(" %d %s\n", r, u8(b));
	r = p_snwprintf_s(b, 40, (size_t)-1, L"%s=%d %5.2f|", L"n", 7, 3.5);
	printf("_snwprintf_s %d [%s]", r, u8(b));
	r = p_snwprintf_s(b, 5, (size_t)-1, L"%d", 1234567);
	printf(" %d [%s]", r, u8(b));
	r = p_snwprintf_s(b, 40, 3, L"%d", 1234567);
	printf(" %d [%s]\n", r, u8(b));
	lstrcpyW(b, L"ABcd");
	r = p_wcslwr_s(b, 40);
	printf("_wcslwr_s %d %s\n", r, u8(b));
}
static void version(void) {
	char moi[MAX_PATH];
	GetModuleFileNameA(0, moi, MAX_PATH);
	F("version.dll", DWORD, GetFileVersionInfoSizeA, (const char *, DWORD *));
	F("version.dll", BOOL, GetFileVersionInfoA, (const char *, DWORD, DWORD, void *));
	F("version.dll", BOOL, VerQueryValueA, (const void *, const char *, void **, UINT *));
	DWORD h, n = pGetFileVersionInfoSizeA(moi, &h);
	static char bloc[8192];
	printf("GetFileVersionInfoSizeA %d\n", n > 0);
	if (!n || n > sizeof bloc / 2 || !pGetFileVersionInfoA(moi, 0, sizeof bloc, bloc)) return;
	void *v = 0;
	UINT len = 0;
	BOOL r = pVerQueryValueA(bloc, "\\", &v, &len);
	printf("racine %d %u %08lx\n", r, len, ((VS_FIXEDFILEINFO *)v)->dwFileVersionMS);
	r = pVerQueryValueA(bloc, "\\StringFileInfo\\040904b0\\ProductName", &v, &len);
	printf("ProductName %d %u [%s]\n", r, len, r ? (char *)v : "");
	r = pVerQueryValueA(bloc, "\\StringFileInfo\\040904b0\\Absent", &v, &len);
	printf("absent %d\n", r);
}
int main(void) {
	SetConsoleOutputCP(CP_UTF8);
	setvbuf(stdout, NULL, _IONBF, 0);
	modules();
	processus();
	lieu();
	chemins();
	winrt();
	ecran();
	bibliotheque();
	version();
	printf("fond : %d faux\n", faux);
	return faux != 0;
}
