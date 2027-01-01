// Fichiers par ntdll et par poignee : ouverture relative, renommage, suppression, lecture d'un dossier. Meme sortie que Windows.
#include <windows.h>
#include <winternl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
typedef LONG(NTAPI *Create)(HANDLE *, DWORD, OBJECT_ATTRIBUTES *, IO_STATUS_BLOCK *, LARGE_INTEGER *, ULONG, ULONG, ULONG, ULONG, void *, ULONG);
typedef LONG(NTAPI *Open)(HANDLE *, DWORD, OBJECT_ATTRIBUTES *, IO_STATUS_BLOCK *, ULONG, ULONG);
typedef LONG(NTAPI *Info)(HANDLE, IO_STATUS_BLOCK *, void *, ULONG, ULONG);
typedef LONG(NTAPI *Lire)(HANDLE, HANDLE, void *, void *, IO_STATUS_BLOCK *, void *, ULONG, ULONG, BOOLEAN, UNICODE_STRING *, BOOLEAN);
typedef ULONG(NTAPI *Dos)(LONG);
static Create create; static Open ouvre; static Info demande, regle; static Lire lis; static Dos dos;
static LONG cree(HANDLE root, const WCHAR *n, DWORD acc, ULONG disp, ULONG opt, HANDLE *h, ULONG_PTR *info) {
	UNICODE_STRING s = {(USHORT)(wcslen(n) * 2), (USHORT)(wcslen(n) * 2), (WCHAR *)n};
	OBJECT_ATTRIBUTES a = {.Length = sizeof a, .RootDirectory = root, .ObjectName = &s, .Attributes = 0x40};
	IO_STATUS_BLOCK io = {0};
	*h = NULL;
	LONG r = create(h, acc | SYNCHRONIZE, &a, &io, NULL, 0x80, 7, disp, opt, NULL, 0);
	*info = r ? 0 : io.Information;
	return r;
}
static int cmp(const void *a, const void *b) { return wcscmp(a, b); }
static void liste(HANDLE d, int par, ULONG cls) { // par 0 : ntdll, 1 : kernel32 ; petit tampon pour obliger plusieurs appels
	static WCHAR noms[200][32];
	int n = 0, appels = 0;
	_Alignas(8) char b[700];
	size_t at = par ? (cls == 11 ? 104 : 68) : cls == 1 ? 64 : cls == 2 ? 68 : cls == 3 ? 94 : cls == 12 ? 12 : cls == 37 ? 104 : 80;
	for (;;) {
		IO_STATUS_BLOCK io = {0};
		if (par) { if (!GetFileInformationByHandleEx(d, appels ? cls - 1 : cls, b, sizeof b)) { printf("fin %lu, ", GetLastError()); break; } }
		else { LONG r = lis(d, NULL, NULL, NULL, &io, b, sizeof b, cls, 0, NULL, !appels); if (r) { printf("fin %08lx, ", (unsigned long)r); break; } }
		appels++;
		for (char *p = b;;) {
			DWORD len = *(DWORD *)(p + (!par && cls == 12 ? 8 : 60));
			memcpy(noms[n], p + at, len); noms[n++][len / 2] = 0;
			if (!*(DWORD *)p) break;
			p += *(DWORD *)p;
		}
	}
	qsort(noms, n, sizeof *noms, cmp);
	printf("%d noms, plusieurs appels %d, premiers :", n, appels > 1);
	for (int i = 0; i < n && i < 5; i++) { putchar(' '); for (WCHAR *c = noms[i]; *c; c++) printf(*c < 128 ? "%c" : "<%x>", *c); }
	puts("");
}
typedef struct { ULONG flags; HANDLE root; ULONG len; WCHAR name[64]; } Nom;
static LONG nomme(HANDLE h, HANDLE root, const WCHAR *n, ULONG f, ULONG cls) {
	Nom r = {f, root, (ULONG)wcslen(n) * 2, {0}};
	IO_STATUS_BLOCK io;
	wcscpy(r.name, n);
	return regle(h, &io, &r, sizeof r, cls);
}
int main(void) {
	HMODULE m = GetModuleHandleA("ntdll.dll");
	create = (Create)(void *)GetProcAddress(m, "NtCreateFile"); ouvre = (Open)(void *)GetProcAddress(m, "NtOpenFile");
	demande = (Info)(void *)GetProcAddress(m, "NtQueryInformationFile"); regle = (Info)(void *)GetProcAddress(m, "NtSetInformationFile");
	lis = (Lire)(void *)GetProcAddress(m, "NtQueryDirectoryFile"); dos = (Dos)(void *)GetProcAddress(m, "RtlNtStatusToDosError");
	if (!create || !ouvre || !demande || !regle || !lis || !dos) { puts("fonction absente"); return 1; }
	WCHAR t[300], p[400];
	HANDLE d, h, g;
	ULONG_PTR i;
	GetTempPathW(260, t);
	swprintf(p, 400, L"\\??\\%lsnt-essai-%lu", t, GetCurrentProcessId());
	LONG r = cree(NULL, p, 1 | 0x80, 2, 0x21, &d, &i);
	printf("dossier : %08lx info %d\n", (unsigned long)r, (int)i);
	if (r) return 1;
	r = cree(NULL, p, 1, 2, 0x21, &h, &i); printf("deja la : %08lx\n", (unsigned long)r);
	r = cree(d, L"absent", GENERIC_READ, 1, 0x20, &h, &i); printf("absent : %08lx = %lu\n", (unsigned long)r, dos(r));
	r = cree(d, L"non\\absent", GENERIC_READ, 1, 0x20, &h, &i); printf("route absente : %08lx = %lu\n", (unsigned long)r, dos(r));
	r = cree(d, L"a.txt", GENERIC_READ | GENERIC_WRITE | DELETE, 3, 0x60, &h, &i); printf("a.txt : %08lx info %d\n", (unsigned long)r, (int)i);
	DWORD w;
	WriteFile(h, "bonjour", 7, &w, NULL);
	IO_STATUS_BLOCK io;
	LONGLONG at = 0;
	r = demande(h, &io, &at, 8, 14); printf("place : %08lx %d\n", (unsigned long)r, (int)at);
	ULONG mode = 0;
	r = demande(h, &io, &mode, 4, 16); printf("mode : %08lx %lx\n", (unsigned long)r, mode);
	struct { LONGLONG al, fin; DWORD liens; BYTE sup, dos; } st;
	r = demande(h, &io, &st, sizeof st, 5); printf("taille : %08lx %d liens %lu dossier %d\n", (unsigned long)r, (int)st.fin, st.liens, st.dos);
	r = demande(h, &io, &st, 4, 5); printf("trop petit : %08lx\n", (unsigned long)r);
	LONGLONG fin = 3;
	r = regle(h, &io, &fin, 8, 20); printf("coupe : %08lx %lu o\n", (unsigned long)r, GetFileSize(h, NULL));
	r = nomme(h, d, L"lien.txt", 0, 11); printf("lien dur : %08lx\n", (unsigned long)r);
	r = nomme(h, d, L"lien.txt", 0, 10); printf("nom pris : %08lx\n", (unsigned long)r);
	cree(d, L"pris.txt", GENERIC_WRITE, 2, 0x60, &g, &i); CloseHandle(g);
	r = nomme(h, d, L"PRIS.txt", 0, 10); printf("nom d'un autre : %08lx = %lu\n", (unsigned long)r, dos(r));
	r = nomme(h, d, L"pris.txt", 1, 65); printf("remplace : %08lx\n", (unsigned long)r);
	r = nomme(h, d, L"b.txt", 0, 10); printf("renomme : %08lx\n", (unsigned long)r);
	CloseHandle(h);
	r = cree(d, L"B.TXT", GENERIC_READ, 1, 0x20, &h, &i); printf("b.txt : %08lx %lu o\n", (unsigned long)r, GetFileSize(h, NULL));
	CloseHandle(h);
	r = cree(d, L"b.txt", 1, 1, 0x21, &h, &i); printf("fichier pris pour un dossier : %08lx = %lu\n", (unsigned long)r, dos(r));
	r = cree(d, L"sous", 1 | DELETE, 2, 0x21, &g, &i); printf("sous : %08lx\n", (unsigned long)r);
	r = cree(d, L"sous", GENERIC_READ, 1, 0x60, &h, &i); printf("dossier pris pour un fichier : %08lx = %lu\n", (unsigned long)r, dos(r));
	for (int k = 0; k < 60; k++) { swprintf(p, 400, L"f%02d-\u00e9t\u00e9.dat", k); cree(g, p, GENERIC_WRITE, 2, 0x60, &h, &i); CloseHandle(h); }
	static const ULONG cls[] = {1, 2, 3, 12, 37, 38};
	for (int k = 0; k < 6; k++) { printf("lecture %lu : ", cls[k]); liste(g, 0, cls[k]); }
	printf("lecture par poignee : "); liste(g, 1, 11);
	printf("lecture complete : "); liste(g, 1, 15);
	BYTE un = 1;
	r = regle(g, &io, &un, 1, 13); printf("dossier plein : %08lx = %lu\n", (unsigned long)r, dos(r));
	for (int k = 0; k < 60; k++) {
		swprintf(p, 400, L"f%02d-\u00e9t\u00e9.dat", k);
		r = cree(g, p, DELETE, 1, 0x60, &h, &i);
		ULONG f = 0x13;
		if (r || (r = regle(h, &io, &f, 4, 64))) printf("suppression %d : %08lx\n", k, (unsigned long)r);
		CloseHandle(h);
	}
	r = regle(g, &io, &un, 1, 13); printf("dossier vide : %08lx\n", (unsigned long)r);
	CloseHandle(g);
	printf("reste : "); liste(d, 0, 12);
	FILE_BASIC_INFO bi = {0};
	cree(d, L"b.txt", FILE_READ_ATTRIBUTES | FILE_WRITE_ATTRIBUTES, 1, 0x20, &h, &i);
	bi.LastWriteTime.QuadPart = 132000000000000000ll; bi.FileAttributes = FILE_ATTRIBUTE_READONLY;
	BOOL ok = SetFileInformationByHandle(h, FileBasicInfo, &bi, sizeof bi);
	GetFileInformationByHandleEx(h, FileBasicInfo, &bi, sizeof bi);
	printf("date et lecture seule : %d %d %d\n", ok, bi.LastWriteTime.QuadPart == 132000000000000000ll, (int)(bi.FileAttributes & 1));
	CloseHandle(h);
	cree(d, L"b.txt", DELETE, 1, 0x20, &h, &i);
	r = regle(h, &io, &un, 1, 13); printf("suppression refusee : %08lx = %lu\n", (unsigned long)r, dos(r));
	ULONG f = 0x13;
	r = regle(h, &io, &f, 4, 64); printf("suppression forcee : %08lx\n", (unsigned long)r);
	CloseHandle(h);
	cree(d, L"lien.txt", DELETE, 1, 0x1020, &h, &i); CloseHandle(h); // supprime a la fermeture
	printf("reste : "); liste(d, 0, 12);
	CloseHandle(d);
	swprintf(p, 400, L"%lsnt-essai-%lu", t, GetCurrentProcessId());
	printf("menage : %d\n", RemoveDirectoryW(p));
	return 0;
}
