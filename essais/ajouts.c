// Fonctions ajoutees d'apres de vrais logiciels. Chaque attente est aussi verifiee sous Windows : « ajouts : 0 faux ».
#define _WIN32_WINNT 0x0A00
#define COBJMACROS
#include <windows.h>
#include <bcrypt.h>
#include <commctrl.h>
#include <shlwapi.h>
#include <stdio.h>
static int faux;
#define V(x) do { if (!(x)) { faux++; printf("FAUX ligne %d : %s (erreur %lu)\n", __LINE__, #x, GetLastError()); } } while (0)
static void *f(const char *dll, const char *nom) { void *p = (void *)GetProcAddress(LoadLibraryA(dll), nom); if (!p) { printf("FAUX absente : %s\n", nom); faux++; ExitProcess(1); } return p; }
#define F(dll, ret, nom, args) ret (WINAPI *p##nom) args = f(dll, #nom)

static void version(void) {
	OSVERSIONINFOEXA v = {sizeof v};
	v.dwMajorVersion = 6; v.dwMinorVersion = 1;
	DWORDLONG m = 0;
	VER_SET_CONDITION(m, VER_MAJORVERSION, VER_GREATER_EQUAL);
	VER_SET_CONDITION(m, VER_MINORVERSION, VER_GREATER_EQUAL);
	V(VerifyVersionInfoA(&v, VER_MAJORVERSION | VER_MINORVERSION, m));
	v.dwMajorVersion = 11; v.dwMinorVersion = 0;
	V(!VerifyVersionInfoA(&v, VER_MAJORVERSION | VER_MINORVERSION, m) && GetLastError() == ERROR_OLD_WIN_VERSION);
	OSVERSIONINFOEXW w = {sizeof w};
	w.dwMajorVersion = 5;
	m = 0;
	VER_SET_CONDITION(m, VER_MAJORVERSION, VER_LESS);
	V(!VerifyVersionInfoW(&w, VER_MAJORVERSION, m));
}
static void noyau(void) {
	F("kernel32.dll", BOOL, NeedCurrentDirectoryForExePathW, (const wchar_t *));
	V(pNeedCurrentDirectoryForExePathW(L"a\\b.exe"));
	HANDLE a = CreateEventA(NULL, 0, 0, NULL), b = NULL, c = CreateEventA(NULL, 0, 0, NULL);
	DuplicateHandle(GetCurrentProcess(), a, GetCurrentProcess(), &b, 0, FALSE, DUPLICATE_SAME_ACCESS);
	F("kernelbase.dll", BOOL, CompareObjectHandles, (HANDLE, HANDLE));
	V(pCompareObjectHandles(a, b));
	V(!pCompareObjectHandles(a, c) && GetLastError() == ERROR_NOT_SAME_OBJECT);
	char moi[MAX_PATH];
	GetModuleFileNameA(NULL, moi, sizeof moi);
	DWORD t = 99;
	V(GetBinaryTypeA(moi, &t) && t == (sizeof(void *) == 8 ? SCS_64BIT_BINARY : SCS_32BIT_BINARY));
	WORD types[3] = {0};
	V(GetStringTypeExA(LOCALE_USER_DEFAULT, CT_CTYPE1, "a1 ", 3, types) && types[0] & C1_LOWER && types[1] & C1_DIGIT && types[2] & C1_SPACE);
	V(RegisterApplicationRestart(L"-reprise", 0) == S_OK);
	wchar_t cmd[64];
	DWORD n = 64, fl = 7;
	V(GetApplicationRestartSettings(GetCurrentProcess(), cmd, &n, &fl) == S_OK && !wcscmp(cmd, L"-reprise") && !fl);
	V(UnregisterApplicationRestart() == S_OK);
	V(WTSGetActiveConsoleSessionId() != 0xffffffff);
}
static void chemins(void) {
	wchar_t s[MAX_PATH] = L"C:\\a\\b\\fichier.txt";
	PathStripPathW(s);
	V(!wcscmp(s, L"fichier.txt"));
	V(PathGetDriveNumberW(L"c:\\x") == 2 && PathGetDriveNumberW(L"\\x") == -1);
	V(PathIsNetworkPathW(L"\\\\srv\\x") && !PathIsNetworkPathW(L"C:\\x"));
	wchar_t o[64];
	V(PathCompactPathExW(o, L"C:\\un\\deux\\trois\\quatre.txt", 20, 0) && wcslen(o) <= 19 && wcsstr(o, L"...") && wcsstr(o, L"quatre.txt"));
	DWORD n = 64;
	V(PathCreateFromUrlW(L"file:///C:/a%20b/c.txt", o, &n, 0) == S_OK && !wcscmp(o, L"C:\\a b\\c.txt") && n == 12);
	WORD h, l, sat;
	ColorRGBToHLS(RGB(255, 0, 0), &h, &l, &sat);
	V(h == 0 && l == 120 && sat == 240);
	V(ColorHLSToRGB(h, l, sat) == RGB(255, 0, 0));
	ColorRGBToHLS(RGB(128, 128, 128), &h, &l, &sat);
	V(h == 160 && l == 120 && sat == 0);
	V(ColorAdjustLuma(RGB(40, 120, 200), 0, TRUE) == RGB(40, 120, 200));
}
static void chiffrement(void) {
	// FIPS 197, annexe C.1
	static const UCHAR cle[16] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15};
	static const UCHAR clair[16] = {0, 0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77, 0x88, 0x99, 0xaa, 0xbb, 0xcc, 0xdd, 0xee, 0xff};
	static const UCHAR attendu[16] = {0x69, 0xc4, 0xe0, 0xd8, 0x6a, 0x7b, 0x04, 0x30, 0xd8, 0xcd, 0xb7, 0x80, 0x70, 0xb4, 0xc5, 0x5a};
	BCRYPT_ALG_HANDLE alg;
	BCRYPT_KEY_HANDLE k;
	UCHAR out[64], back[64], iv[16] = {0};
	ULONG n = 0, len = 0;
	V(!BCryptOpenAlgorithmProvider(&alg, BCRYPT_AES_ALGORITHM, NULL, 0));
	V(!BCryptGetProperty(alg, BCRYPT_BLOCK_LENGTH, (PUCHAR)&len, 4, &n, 0) && len == 16);
	V(!BCryptSetProperty(alg, BCRYPT_CHAINING_MODE, (PUCHAR)BCRYPT_CHAIN_MODE_ECB, sizeof BCRYPT_CHAIN_MODE_ECB, 0));
	V(!BCryptGenerateSymmetricKey(alg, &k, NULL, 0, (PUCHAR)cle, 16, 0));
	V(!BCryptEncrypt(k, (PUCHAR)clair, 16, NULL, NULL, 0, out, 16, &n, 0) && n == 16 && !memcmp(out, attendu, 16));
	V(!BCryptDecrypt(k, out, 16, NULL, NULL, 0, back, 16, &n, 0) && !memcmp(back, clair, 16));
	BCryptDestroyKey(k);
	// CBC avec bourrage, aller et retour
	V(!BCryptSetProperty(alg, BCRYPT_CHAINING_MODE, (PUCHAR)BCRYPT_CHAIN_MODE_CBC, sizeof BCRYPT_CHAIN_MODE_CBC, 0));
	V(!BCryptGenerateSymmetricKey(alg, &k, NULL, 0, (PUCHAR)cle, 16, 0));
	UCHAR v1[16] = {0}, v2[16] = {0};
	V(!BCryptEncrypt(k, (PUCHAR)"bonjour le monde, encore", 24, NULL, v1, 16, out, sizeof out, &n, BCRYPT_BLOCK_PADDING) && n == 32);
	V(!BCryptDecrypt(k, out, 32, NULL, v2, 16, back, sizeof back, &n, BCRYPT_BLOCK_PADDING) && n == 24 && !memcmp(back, "bonjour le monde, encore", 24));
	BCryptDestroyKey(k);
	// GCM : cas 2 de la description de McGrew et Viega (cle et bloc nuls)
	static const UCHAR zero[16] = {0}, c2[16] = {0x03, 0x88, 0xda, 0xce, 0x60, 0xb6, 0xa3, 0x92, 0xf3, 0x28, 0xc2, 0xb9, 0x71, 0xb2, 0xfe, 0x78};
	static const UCHAR t2[16] = {0xab, 0x6e, 0x47, 0xd4, 0x2c, 0xec, 0x13, 0xbd, 0xf5, 0x3a, 0x67, 0xb2, 0x12, 0x57, 0xbd, 0xdf};
	V(!BCryptSetProperty(alg, BCRYPT_CHAINING_MODE, (PUCHAR)BCRYPT_CHAIN_MODE_GCM, sizeof BCRYPT_CHAIN_MODE_GCM, 0));
	V(!BCryptGenerateSymmetricKey(alg, &k, NULL, 0, (PUCHAR)zero, 16, 0));
	UCHAR nonce[12] = {0}, tag[16];
	BCRYPT_AUTHENTICATED_CIPHER_MODE_INFO a;
	BCRYPT_INIT_AUTH_MODE_INFO(a);
	a.pbNonce = nonce; a.cbNonce = 12; a.pbTag = tag; a.cbTag = 16;
	V(!BCryptEncrypt(k, (PUCHAR)zero, 16, &a, NULL, 0, out, 16, &n, 0) && !memcmp(out, c2, 16) && !memcmp(tag, t2, 16));
	V(!BCryptDecrypt(k, out, 16, &a, NULL, 0, back, 16, &n, 0) && !memcmp(back, zero, 16));
	tag[0] ^= 1;
	V(BCryptDecrypt(k, out, 16, &a, NULL, 0, back, 16, &n, 0) == (NTSTATUS)0xC000A002);
	BCryptDestroyKey(k);
	BCryptCloseAlgorithmProvider(alg, 0);
	// PBKDF2-HMAC-SHA1, RFC 6070
	static const UCHAR dk[20] = {0xea, 0x6c, 0x01, 0x4d, 0xc7, 0x2d, 0x6f, 0x8c, 0xcd, 0x1e, 0xd9, 0x2a, 0xce, 0x1d, 0x41, 0xf0, 0xd8, 0xde, 0x89, 0x57};
	V(!BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA1_ALGORITHM, NULL, BCRYPT_ALG_HANDLE_HMAC_FLAG));
	V(!BCryptDeriveKeyPBKDF2(alg, (PUCHAR)"password", 8, (PUCHAR)"salt", 4, 2, out, 20, 0) && !memcmp(out, dk, 20));
}
static void fenetres(void) {
	V(RegisterClipboardFormatA("Essai A") != RegisterClipboardFormatA("Essai B"));
	V(RegisterClipboardFormatA("Essai A") == RegisterClipboardFormatW(L"essai a"));
	char nom[32];
	V(GetClipboardFormatNameA(RegisterClipboardFormatA("Essai B"), nom, sizeof nom) == 7 && !strcmp(nom, "Essai B"));
	HDC dc = CreateCompatibleDC(NULL);
	POINT p = {1, 2}, ancien;
	SetWindowOrgEx(dc, 10, 20, NULL);
	OffsetWindowOrgEx(dc, 5, 5, &ancien);
	V(ancien.x == 10 && ancien.y == 20);
	DPtoLP(dc, &p, 1);
	V(p.x == 16 && p.y == 27);
	V(GetROP2(dc) == R2_COPYPEN);
	HRGN r = CreateRectRgn(0, 0, 1, 1);
	V(GetClipRgn(dc, r) == 0);
	HIMAGELIST il = ImageList_Create(8, 8, ILC_COLOR32, 2, 2);
	HBITMAP bm = CreateBitmap(16, 8, 1, 32, NULL);
	ImageList_Add(il, bm, NULL);
	IMAGEINFO ii;
	V(ImageList_GetImageInfo(il, 1, &ii) && ii.rcImage.right - ii.rcImage.left == 8 && ii.rcImage.bottom - ii.rcImage.top == 8 && ii.hbmImage);
	V(IsTextUnicode(L"bonjour", 14, NULL));
	V(!IsTextUnicode("bonjour tout le monde", 20, NULL));
}
int main(void) {
	version(); noyau(); chemins(); chiffrement(); fenetres();
	printf("ajouts : %d faux\n", faux);
	return faux != 0;
}
