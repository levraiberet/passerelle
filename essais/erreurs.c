// FormatMessage : textes des erreurs dans la langue demandee ; langue de l'utilisateur (LANG). Lance avec LANG=fr_FR.UTF-8.
#include <windows.h>
#include <stdio.h>
static int faux;
#define V(x) do { if (!(x)) { faux++; printf("FAUX ligne %d : %s\n", __LINE__, #x); } } while (0)
static const wchar_t *texte(DWORD code, WORD langue) {
	static wchar_t b[512];
	b[0] = 0;
	FormatMessageW(FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, NULL, code, MAKELANGID(langue, SUBLANG_DEFAULT), b, 512, NULL);
	return b;
}
int main(void) {
	V(wcsstr(texte(2, LANG_ENGLISH), L"cannot find the file") != NULL);
	V(wcsstr(texte(2, LANG_FRENCH), L"fichier sp\x00e9" L"cifi\x00e9") != NULL);
	V(wcsstr(texte(5, LANG_NEUTRAL), L"Acc\x00e8s refus\x00e9") != NULL);
	V(wcsstr(texte(10061, LANG_ENGLISH), L"actively refused") != NULL);
	V(wcsstr(texte(1314, LANG_ENGLISH), L"privilege") != NULL);
	V(wcsstr(texte(0x80070005, LANG_ENGLISH), L"Access is denied") != NULL);
	V(wcsstr(texte(193, LANG_ENGLISH), L"%1") != NULL);
	const wchar_t *t = texte(87, LANG_ENGLISH);
	V(wcslen(t) > 2 && !wcscmp(t + wcslen(t) - 2, L"\r\n"));
	char *a = NULL;
	V(FormatMessageA(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_MAX_WIDTH_MASK, NULL, 32, MAKELANGID(LANG_ENGLISH, 1), (char *)&a, 0, NULL) && a && !strchr(a, '\n'));
	V(GetUserDefaultLCID() == 0x40c && GetUserDefaultUILanguage() == 0x40c);
	printf("erreurs : %d faux\n", faux);
	return faux != 0;
}
