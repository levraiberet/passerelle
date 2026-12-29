// Fichiers .ini : meme sortie sous Windows et sous passerelle. Se lance dans un dossier vide.
#include <windows.h>
#include <stdio.h>
static void montre(const char *n, const char *b, DWORD r, DWORD size) {
	printf("%s r=%lu [", n, r);
	for (DWORD i = 0; i < size && i <= r; i++) { if (b[i]) putchar(b[i]); else putchar('|'); }
	printf("]\n");
}
static void dump(const char *f) {
	FILE *h = fopen(f, "rb");
	int c;
	printf("--- ");
	while (h && (c = fgetc(h)) != EOF) if (c == '\r') printf("\\r"); else putchar(c);
	printf("---\n");
	if (h) fclose(h);
}
int main(void) {
	setvbuf(stdout, NULL, _IONBF, 0);
	const char *f = ".\\t.ini";
	char b[200];
	DWORD r;
	printf("%d\n", WritePrivateProfileStringA("un", "a", "1", f));
	printf("%d\n", WritePrivateProfileStringA("un", "b", "deux mots", f));
	printf("%d\n", WritePrivateProfileStringA("deux", "c", "0x1F", f));
	printf("%d\n", WritePrivateProfileStringA("UN", "A", "un", f));
	printf("%d\n", WritePrivateProfileStringA("un", "d", "\"cite\"", f));
	dump(f);
	r = GetPrivateProfileStringA("un", "a", "def", b, sizeof b, f); montre("a", b, r, sizeof b);
	r = GetPrivateProfileStringA("un", "d", "def", b, sizeof b, f); montre("d", b, r, sizeof b);
	r = GetPrivateProfileStringA("un", "zz", "defaut  ", b, sizeof b, f); montre("zz", b, r, sizeof b);
	r = GetPrivateProfileStringA("un", "b", "def", b, 5, f); montre("court", b, r, 5);
	r = GetPrivateProfileStringA("un", NULL, "def", b, sizeof b, f); montre("cles", b, r, sizeof b);
	r = GetPrivateProfileStringA("un", NULL, "def", b, 4, f); montre("cles4", b, r, 4);
	r = GetPrivateProfileStringA(NULL, NULL, "def", b, sizeof b, f); montre("sections", b, r, sizeof b);
	r = GetPrivateProfileSectionNamesA(b, sizeof b, f); montre("noms", b, r, sizeof b);
	r = GetPrivateProfileSectionA("un", b, sizeof b, f); montre("section", b, r, sizeof b);
	r = GetPrivateProfileSectionA("absente", b, sizeof b, f); montre("absente", b, r, sizeof b);
	printf("int %u %u %d %u\n", GetPrivateProfileIntA("deux", "c", 5, f), GetPrivateProfileIntA("un", "a", 5, f), (int)GetPrivateProfileIntA("un", "zz", -5, f), GetPrivateProfileIntA("un", "b", 9, f));
	wchar_t w[64];
	r = GetPrivateProfileStringW(L"deux", L"c", L"", w, 64, L".\\t.ini");
	printf("large r=%lu %ls\n", r, w);
	printf("%d\n", WritePrivateProfileStringA("un", "b", NULL, f));
	printf("%d\n", WritePrivateProfileStringA("deux", NULL, NULL, f));
	printf("%d\n", WritePrivateProfileSectionA("trois", "x=1\0y=2\0", f));
	printf("%d\n", WritePrivateProfileSectionA("un", "n=3\0", f));
	dump(f);
	r = GetPrivateProfileStringA("un", "a", "def", b, sizeof b, ".\\absent.ini"); montre("absent", b, r, sizeof b);
	DeleteFileA(f);
	return 0;
}
