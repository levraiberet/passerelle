// Fichiers composes (Stg*), dossiers du shell (IShellFolder) et bibliotheques de types : memes sorties que le vrai Windows.
// « stock lire <fichier> » affiche le contenu d'un fichier compose.
#define COBJMACROS
#include <windows.h>
#include <objbase.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <oleauto.h>
#include <stdio.h>
#pragma comment(lib, "ole32")
#pragma comment(lib, "oleaut32")
#pragma comment(lib, "shell32")
#pragma comment(lib, "shlwapi")
#pragma comment(lib, "user32")

#define RW (STGM_READWRITE | STGM_SHARE_EXCLUSIVE)
static void hr(const char *k, HRESULT r) { printf("%s %08lx\n", k, r); }
static unsigned sum(const BYTE *p, ULONG n) { unsigned h = 2166136261u; while (n--) h = (h ^ *p++) * 16777619u; return h; }
static int by_name(const void *a, const void *b) { return wcscmp(((const STATSTG *)a)->pwcsName, ((const STATSTG *)b)->pwcsName); }
static void dump(IStorage *s, int depth) {
	IEnumSTATSTG *e;
	static STATSTG st[512];
	int n = 0;
	ULONG got;
	STATSTG all[64];
	if (IStorage_EnumElements(s, 0, 0, 0, &e)) return;
	while (n < 64 && IEnumSTATSTG_Next(e, 1, &all[n], &got) == S_OK) n++;
	IEnumSTATSTG_Release(e);
	qsort(all, n, sizeof *all, by_name);
	for (int i = 0; i < n; i++) {
		printf("%*s%ls type %lu taille %llu", depth * 2, "", all[i].pwcsName, all[i].type, all[i].type == STGTY_STREAM ? all[i].cbSize.QuadPart : 0);
		if (all[i].type == STGTY_STREAM) {
			IStream *f;
			HRESULT r = IStorage_OpenStream(s, all[i].pwcsName, 0, STGM_READ | STGM_SHARE_EXCLUSIVE, 0, &f);
			static BYTE buf[1 << 20];
			ULONG len = 0;
			if (!r) { f->lpVtbl->Read(f, buf, sizeof buf, &len); IStream_Release(f); }
			printf(" somme %08x\n", sum(buf, len));
		} else {
			IStorage *sub;
			printf("\n");
			if (!IStorage_OpenStorage(s, all[i].pwcsName, 0, STGM_READ | STGM_SHARE_EXCLUSIVE, 0, 0, &sub)) { dump(sub, depth + 1); IStorage_Release(sub); }
		}
		CoTaskMemFree(all[i].pwcsName);
	}
}
static void fill(IStorage *s, const wchar_t *name, ULONG n) {
	IStream *f;
	if (IStorage_CreateStream(s, name, RW | STGM_CREATE, 0, 0, &f)) return;
	static BYTE buf[1 << 20];
	for (ULONG i = 0; i < n; i++) buf[i] = (BYTE)(i * 7 + n);
	ULONG w;
	f->lpVtbl->Write(f, buf, n, &w);
	IStream_Release(f);
}
static void build(IStorage *s) {
	static const GUID id = {0x11223344, 0x5566, 0x7788, {1, 2, 3, 4, 5, 6, 7, 8}};
	IStorage_SetClass(s, &id);
	fill(s, L"petit", 10); fill(s, L"moyen", 4095); fill(s, L"seuil", 4096); fill(s, L"grand", 100000); fill(s, L"vide", 0); fill(s, L"\005Resume", 300);
	IStorage *a, *b;
	IStorage_CreateStorage(s, L"Dossier", RW | STGM_CREATE, 0, 0, &a);
	for (int i = 0; i < 20; i++) { wchar_t n[16]; wsprintfW(n, L"f%02d", i); fill(a, n, i * 100); }
	IStorage_CreateStorage(a, L"Sous", RW | STGM_CREATE, 0, 0, &b);
	fill(b, L"fond", 70000);
	IStorage_Release(b);
	IStorage_Release(a);
}
static void storage(void) {
	IStorage *s, *a;
	IStream *f;
	hr("cree", StgCreateDocfile(L"compose.stg", RW | STGM_CREATE, 0, &s));
	build(s);
	hr("existe", IStorage_CreateStream(s, L"petit", RW, 0, 0, &f));
	hr("absent", IStorage_OpenStream(s, L"rien", 0, RW, 0, &f));
	hr("casse", IStorage_OpenStream(s, L"PETIT", 0, RW, 0, &f));
	IStream_Release(f);
	hr("renomme", IStorage_RenameElement(s, L"vide", L"renomme"));
	hr("detruit", IStorage_DestroyElement(s, L"\005Resume"));
	hr("detruit", IStorage_DestroyElement(s, L"\005Resume"));
	hr("valide", IStorage_Commit(s, STGC_DEFAULT));
	IStorage_Release(s);
	hr("compose ?", StgIsStorageFile(L"compose.stg"));
	FILE *x = fopen("texte.txt", "w"); fputs("pas un fichier compose, mais assez long pour etre lu en entier par la bibliotheque", x); fclose(x);
	hr("compose ?", StgIsStorageFile(L"texte.txt"));
	hr("compose ?", StgIsStorageFile(L"rien.stg"));
	hr("ouvre texte", StgOpenStorage(L"texte.txt", 0, STGM_READ | STGM_SHARE_EXCLUSIVE, 0, 0, &s));
	hr("ouvre", StgOpenStorage(L"compose.stg", 0, STGM_READ | STGM_SHARE_EXCLUSIVE, 0, 0, &s));
	STATSTG st;
	IStorage_Stat(s, &st, STATFLAG_NONAME);
	printf("racine type %lu classe %08lx\n", st.type, st.clsid.Data1);
	dump(s, 0);
	hr("lecture seule", IStorage_CreateStream(s, L"neuf", RW, 0, 0, &f));
	IStorage_Release(s);
	// ILockBytes en memoire
	ILockBytes *lb;
	hr("octets", CreateILockBytesOnHGlobal(0, TRUE, &lb));
	hr("cree dessus", StgCreateDocfileOnILockBytes(lb, RW | STGM_CREATE, 0, &s));
	fill(s, L"un", 5000);
	IStorage_Commit(s, 0);
	IStorage_Release(s);
	hr("compose ?", StgIsStorageILockBytes(lb));
	HGLOBAL g;
	GetHGlobalFromILockBytes(lb, &g);
	printf("taille multiple de 512 : %d\n", GlobalSize(g) % 512 == 0);
	hr("ouvre dessus", StgOpenStorageOnILockBytes(lb, 0, RW, 0, 0, &s));
	dump(s, 0);
	hr("copie", StgCreateDocfile(L"copie.stg", RW | STGM_CREATE, 0, &a));
	hr("copie", IStorage_CopyTo(s, 0, 0, 0, a));
	dump(a, 0);
	IStorage_Release(a);
	IStorage_Release(s);
	ILockBytes_Release(lb);
}
static int by_str(const void *a, const void *b) { return _stricmp(a, b); }
static void shell(void) {
	wchar_t here[MAX_PATH];
	GetCurrentDirectoryW(MAX_PATH, here);
	CreateDirectoryW(L"vue", 0);
	CreateDirectoryW(L"vue\\sous", 0);
	CloseHandle(CreateFileW(L"vue\\a.txt", GENERIC_WRITE, 0, 0, CREATE_ALWAYS, 0, 0));
	CloseHandle(CreateFileW(L"vue\\sous\\b.bin", GENERIC_WRITE, 0, 0, CREATE_ALWAYS, 0, 0));
	IShellFolder *d, *v;
	hr("bureau", SHGetDesktopFolder(&d));
	wchar_t path[MAX_PATH + 8];
	wsprintfW(path, L"%s\\vue", here);
	LPITEMIDLIST id = 0;
	hr("lit", IShellFolder_ParseDisplayName(d, 0, 0, path, 0, &id, 0));
	hr("ouvre", IShellFolder_BindToObject(d, id, 0, &IID_IShellFolder, (void **)&v));
	IEnumIDList *e;
	static const DWORD what[] = {SHCONTF_FOLDERS | SHCONTF_NONFOLDERS, SHCONTF_FOLDERS, SHCONTF_NONFOLDERS};
	for (int k = 0; k < 3; k++) {
		hr("liste", IShellFolder_EnumObjects(v, 0, what[k], &e));
		LPITEMIDLIST c;
		ULONG got;
		char names[16][128];
		int n = 0;
		while (n < 16 && IEnumIDList_Next(e, 1, &c, &got) == S_OK) {
			STRRET r;
			wchar_t name[MAX_PATH], full[MAX_PATH];
			IShellFolder_GetDisplayNameOf(v, c, SHGDN_NORMAL, &r);
			StrRetToBufW(&r, c, name, MAX_PATH);
			IShellFolder_GetDisplayNameOf(v, c, SHGDN_FORPARSING, &r);
			StrRetToBufW(&r, c, full, MAX_PATH);
			ULONG at = SFGAO_FOLDER | SFGAO_FILESYSTEM;
			IShellFolder_GetAttributesOf(v, 1, (LPCITEMIDLIST *)&c, &at);
			sprintf(names[n++], "%ls %d %08lx", name, wcsstr(full, L"\\vue\\") != 0, at & (SFGAO_FOLDER | SFGAO_FILESYSTEM));
			CoTaskMemFree(c);
		}
		IEnumIDList_Release(e);
		qsort(names, n, 128, by_str);
		for (int i = 0; i < n; i++) printf("  %s\n", names[i]);
	}
	LPITEMIDLIST sub = 0;
	hr("relatif", IShellFolder_ParseDisplayName(v, 0, 0, L"sous\\b.bin", 0, &sub, 0));
	hr("absent", IShellFolder_ParseDisplayName(v, 0, 0, L"rien", 0, &sub, 0));
	wsprintfW(path, L"%s\\vue\\a.txt", here);
	LPITEMIDLIST full;
	hr("analyse", SHParseDisplayName(path, 0, &full, 0, 0));
	wchar_t out[MAX_PATH] = L"";
	BOOL got = SHGetPathFromIDListW(full, out);
	printf("chemin %d %d\n", got, wcsstr(out, L"\\vue\\a.txt") != 0);
	ILFree(full);
	CoTaskMemFree(id);
	IShellFolder_Release(v);
	IShellFolder_Release(d);
}
static void typelib(const wchar_t *file) {
	ITypeLib *l;
	hr("bibliotheque", LoadTypeLib(file, &l));
	hr("absente", LoadTypeLib(L"rien.tlb", &l));
	if (LoadTypeLib(file, &l)) return;
	TLIBATTR *a;
	ITypeLib_GetLibAttr(l, &a);
	printf("%08lx version %u.%u langue %lx types %u\n", a->guid.Data1, a->wMajorVerNum, a->wMinorVerNum, a->lcid, ITypeLib_GetTypeInfoCount(l));
	ITypeLib_ReleaseTLibAttr(l, a);
	BSTR n, d;
	ITypeLib_GetDocumentation(l, -1, &n, &d, 0, 0);
	printf("%ls : %ls\n", n, d ? d : L"-");
	for (UINT i = 0; i < ITypeLib_GetTypeInfoCount(l); i++) {
		ITypeInfo *t;
		TYPEATTR *ta;
		TYPEKIND k;
		ITypeLib_GetTypeInfo(l, i, &t);
		ITypeLib_GetTypeInfoType(l, i, &k);
		ITypeInfo_GetTypeAttr(t, &ta);
		ITypeLib_GetDocumentation(l, i, &n, &d, 0, 0);
		printf("  %ls genre %d %d guid %08lx-%02x fonctions %u variables %u interfaces %u doc %ls\n", n, k, ta->typekind, ta->guid.Data1, ta->guid.Data4[7], ta->cFuncs, ta->cVars, ta->cImplTypes, d ? d : L"-");
		ITypeInfo *back = 0;
		hr("  par guid", ITypeLib_GetTypeInfoOfGuid(l, &ta->guid, &back));
		if (back) ITypeInfo_Release(back);
		ITypeInfo_ReleaseTypeAttr(t, ta);
		ITypeInfo_Release(t);
	}
	hr("enregistre", RegisterTypeLibForUser(l, (wchar_t *)file, 0));
	static const GUID id = {0x5a1c0a11, 0x7d0e, 0x4b6e, {0x9d, 0x3a, 0x1f, 0x0b, 0x7c, 0x2e, 0x4a, 0x10}};
	ITypeLib *r;
	hr("par registre", LoadRegTypeLib(&id, 2, 3, 0, &r));
	ITypeLib_Release(l);
	UnRegisterTypeLibForUser(&id, 2, 3, 0, sizeof(void *) == 8 ? SYS_WIN64 : SYS_WIN32);
}
int wmain(int argc, wchar_t **argv) {
	setvbuf(stdout, 0, _IONBF, 0);
	CoInitialize(0);
	if (argc > 2 && !wcscmp(argv[1], L"lire")) {
		IStorage *s;
		hr("ouvre", StgOpenStorage(argv[2], 0, STGM_READ | STGM_SHARE_EXCLUSIVE, 0, 0, &s));
		if (s) dump(s, 0);
		return 0;
	}
	storage();
	shell();
	wchar_t tlb[MAX_PATH];
	GetModuleFileNameW(0, tlb, MAX_PATH);
	wcscpy(wcsrchr(tlb, L'\\') + 1, L"stock.tlb");
	typelib(tlb);
	return 0;
}
