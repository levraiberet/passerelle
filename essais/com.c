// COM, oleaut32 et shell : meme programme sur le vrai Windows et sur passerelle, sorties comparees.
// Construit par com.cmd (Visual C++). N'ecrit que dans le dossier courant et dans sa cle HKCU\Software\Classes\CLSID.
#define _WIN32_WINNT 0x0A00
#define COBJMACROS
#define INITGUID
#include <windows.h>
#include <objbase.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <shobjidl.h>
#include <oleauto.h>
#include <stdio.h>
#pragma comment(lib, "ole32")
#pragma comment(lib, "oleaut32")
#pragma comment(lib, "shell32")
#pragma comment(lib, "shlwapi")
#pragma comment(lib, "advapi32")
#pragma comment(lib, "uuid")
#pragma comment(lib, "user32")

DEFINE_GUID(CLSID_Essai, 0x8d1f0a10, 0x2b7e, 0x4a53, 0x9c, 0x11, 0x42, 0x45, 0x52, 0x45, 0x54, 0x01);
DEFINE_GUID(CLSID_EssaiDll, 0x8d1f0a10, 0x2b7e, 0x4a53, 0x9c, 0x11, 0x42, 0x45, 0x52, 0x45, 0x54, 0x02);

static void p(const char *what, HRESULT h) { printf("%s : %08lx\n", what, (unsigned long)h); }
static const char *u(const wchar_t *w) {
	static char b[4][1024];
	static int n;
	char *s = b[n++ & 3];
	if (!w) return "(nul)";
	WideCharToMultiByte(CP_UTF8, 0, w, -1, s, 1024, 0, 0);
	return s;
}

static HRESULT WINAPI f_query(IClassFactory *f, REFIID iid, void **out) {
	if (IsEqualGUID(iid, &IID_IUnknown) || IsEqualGUID(iid, &IID_IClassFactory)) { *out = f; return S_OK; }
	*out = 0;
	return E_NOINTERFACE;
}
static ULONG WINAPI f_ref(IClassFactory *f) { return 1; }
static HRESULT WINAPI f_create(IClassFactory *f, IUnknown *o, REFIID iid, void **out) { puts("fabrique : CreateInstance"); return SHCreateStreamOnFileEx(L"fabrique.bin", STGM_CREATE | STGM_READWRITE, 0, 0, 0, (IStream **)out); }
static HRESULT WINAPI f_lock(IClassFactory *f, BOOL l) { return S_OK; }
static IClassFactoryVtbl fv = {f_query, f_ref, f_ref, f_create, f_lock};
static IClassFactory factory = {&fv};

static void variant_line(const char *name, VARIANT *src, VARTYPE vt) {
	VARIANT d;
	VariantInit(&d);
	HRESULT h = VariantChangeType(&d, src, 0, vt);
	printf("%s -> %d : %08lx", name, vt, (unsigned long)h);
	if (!h) switch (vt) {
	case VT_BSTR: printf(" [%s]", u(d.bstrVal)); break;
	case VT_R8: case VT_DATE: printf(" %.10g", d.dblVal); break;
	case VT_R4: printf(" %.6g", d.fltVal); break;
	case VT_I2: case VT_BOOL: printf(" %d", d.iVal); break;
	case VT_UI1: printf(" %u", d.bVal); break;
	case VT_I8: printf(" %lld", d.llVal); break;
	case VT_CY: printf(" %lld", d.cyVal.int64); break;
	default: printf(" %ld", d.lVal);
	}
	puts("");
	VariantClear(&d);
}
static void variants(void) {
	static const wchar_t *texts[] = {L"123", L" -42 ", L"12,5", L"12.5", L"1 234", L"2,5", L"3,5", L"abc", L"", L"True", L"#FALSE#", L"&H10", L"1e3", L"70000", L"25/12/2026", L"25/12/2026 14:05:09"};
	for (int i = 0; i < (int)(sizeof texts / sizeof *texts); i++) {
		VARIANT s;
		s.vt = VT_BSTR;
		s.bstrVal = SysAllocString(texts[i]);
		char n[80];
		snprintf(n, sizeof n, "texte[%s]", u(texts[i]));
		variant_line(n, &s, VT_I4);
		variant_line(n, &s, VT_R8);
		variant_line(n, &s, VT_BOOL);
		variant_line(n, &s, VT_I2);
		if (i >= 14) variant_line(n, &s, VT_DATE);
		VariantClear(&s);
	}
	static const double reals[] = {0, 1.5, 2.5, -2.5, 0.1, 1.0 / 3, 1e20, 1e15, 123456789.125, -0.000001, 3e9};
	for (int i = 0; i < (int)(sizeof reals / sizeof *reals); i++) {
		VARIANT s;
		s.vt = VT_R8;
		s.dblVal = reals[i];
		char n[60];
		snprintf(n, sizeof n, "reel %.10g", reals[i]);
		variant_line(n, &s, VT_BSTR);
		variant_line(n, &s, VT_I4);
		variant_line(n, &s, VT_UI1);
		variant_line(n, &s, VT_CY);
	}
	static const double dates[] = {0, 1, 46381, 46381.586909722, 0.5, -1.25};
	for (int i = 0; i < 6; i++) {
		VARIANT s;
		s.vt = VT_DATE;
		s.date = dates[i];
		char n[60];
		snprintf(n, sizeof n, "date %.10g", dates[i]);
		variant_line(n, &s, VT_BSTR);
		SYSTEMTIME t;
		int ok = VariantTimeToSystemTime(dates[i], &t);
		double back = 0;
		if (ok) SystemTimeToVariantTime(&t, &back);
		printf("  %d %04d-%02d-%02d %02d:%02d:%02d j%d retour %.10g\n", ok, t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond, t.wDayOfWeek, back);
	}
	VARIANT s;
	s.vt = VT_I4;
	s.lVal = -123456;
	variant_line("entier", &s, VT_BSTR);
	variant_line("entier", &s, VT_I8);
	variant_line("entier", &s, VT_I2);
	s.vt = VT_BOOL;
	s.boolVal = VARIANT_TRUE;
	variant_line("vrai", &s, VT_BSTR);
	variant_line("vrai", &s, VT_I4);
	s.vt = VT_EMPTY;
	variant_line("vide", &s, VT_BSTR);
	variant_line("vide", &s, VT_I4);
	s.vt = VT_NULL;
	variant_line("nul", &s, VT_I4);
	long x = 77;
	s.vt = VT_BYREF | VT_I4;
	s.plVal = &x;
	variant_line("byref", &s, VT_BSTR);
	VARIANT d;
	VariantInit(&d);
	p("copyind", VariantCopyInd(&d, &s));
	printf("%d %ld taille %u\n", d.vt, d.lVal, (unsigned)(sizeof(void *) == 8 ? sizeof(VARIANT) == 24 : sizeof(VARIANT) == 16));
}
static void arrays(void) {
	SAFEARRAYBOUND b[2] = {{3, 1}, {2, 0}};
	SAFEARRAY *a = SafeArrayCreate(VT_BSTR, 2, b);
	VARTYPE vt = 0;
	LONG lo, hi, idx[2] = {2, 1};
	SafeArrayGetVartype(a, &vt);
	printf("tableau : dim %u elem %d type %d drapeaux %04x\n", SafeArrayGetDim(a), SafeArrayGetElemsize(a) == sizeof(void *), vt, a->fFeatures);
	for (int i = 1; i <= 2; i++) { SafeArrayGetLBound(a, i, &lo); SafeArrayGetUBound(a, i, &hi); printf("borne %d : %ld..%ld\n", i, lo, hi); }
	BSTR t = SysAllocString(L"case");
	p("put", SafeArrayPutElement(a, idx, t));
	SysFreeString(t);
	BSTR g = 0;
	p("get", SafeArrayGetElement(a, idx, &g));
	printf("lu %s %u\n", u(g), SysStringLen(g));
	SysFreeString(g);
	idx[0] = 9;
	p("hors", SafeArrayGetElement(a, idx, &g));
	SAFEARRAY *c = 0;
	p("copie", SafeArrayCopy(a, &c));
	b[0].cElements = 5;
	p("redim", SafeArrayRedim(c, &b[1]));
	SafeArrayGetUBound(c, 2, &hi);
	printf("apres redim %ld\n", hi);
	void *data;
	SafeArrayAccessData(a, &data);
	p("detruit verrouille", SafeArrayDestroy(a));
	SafeArrayUnaccessData(a);
	p("detruit", SafeArrayDestroy(a));
	p("detruit copie", SafeArrayDestroy(c));
	a = SafeArrayCreateVector(VT_VARIANT, 0, 3);
	printf("vecteur drapeaux %04x elements %lu\n", a->fFeatures, a->rgsabound[0].cElements);
	SafeArrayDestroy(a);
	VARIANT v, w;
	v.vt = VT_ARRAY | VT_I4;
	v.parray = SafeArrayCreateVector(VT_I4, 0, 4);
	VariantInit(&w);
	p("copie de variant tableau", VariantCopy(&w, &v));
	printf("%d %d\n", w.vt, w.parray != v.parray);
	VariantClear(&v);
	VariantClear(&w);
}
static void guids(void) {
	GUID g;
	wchar_t b[64], *s = 0;
	int len = StringFromGUID2(&CLSID_ShellLink, b, 64);
	printf("GUID %d %s\n", len, u(b));
	printf("GUID court %d\n", StringFromGUID2(&CLSID_ShellLink, b, 38));
	p("StringFromCLSID", StringFromCLSID(&CLSID_Essai, &s));
	puts(u(s));
	CoTaskMemFree(s);
	p("IIDFromString", IIDFromString(L"{00021401-0000-0000-c000-000000000046}", &g));
	printf("%d\n", IsEqualGUID(&g, &CLSID_ShellLink));
	p("IID sans accolades", IIDFromString(L"00021401-0000-0000-C000-000000000046", &g));
	p("IID faux", IIDFromString(L"{0002140z-0000-0000-C000-000000000046}", &g));
	p("CLSID faux", CLSIDFromString(L"bonjour", &g));
	p("CLSID nul", CLSIDFromString(0, &g));
	p("ProgID inconnu", CLSIDFromProgID(L"Beret.Absent", &g));
	p("CoCreateGuid", CoCreateGuid(&g));
	printf("version %x variante %x\n", g.Data3 >> 12, g.Data4[0] >> 6);
}
static void streams(void) {
	IStream *s = 0, *c = 0, *d = 0;
	LARGE_INTEGER z = {0}, m;
	ULARGE_INTEGER pos;
	STATSTG st;
	char b[64] = {0};
	ULONG n = 0;
	p("flux memoire", CreateStreamOnHGlobal(0, TRUE, &s));
	p("ecrit", IStream_Write(s, "bonjour le monde", 16));
	m.QuadPart = -5;
	IStream_Seek(s, m, STREAM_SEEK_END, &pos);
	p("lit", s->lpVtbl->Read(s, b, 64, &n));
	printf("pos %llu lu %lu [%s]\n", pos.QuadPart, n, b);
	p("lit vide", s->lpVtbl->Read(s, b, 4, &n));
	m.QuadPart = -100;
	p("avant le debut", IStream_Seek(s, m, STREAM_SEEK_CUR, &pos));
	p("stat", IStream_Stat(s, &st, STATFLAG_NONAME));
	printf("type %lu taille %llu\n", st.type, st.cbSize.QuadPart);
	HGLOBAL h = 0;
	p("GetHGlobal", GetHGlobalFromStream(s, &h));
	printf("%d [%.7s]\n", GlobalSize(h) >= 16, (char *)GlobalLock(h));
	p("clone", IStream_Clone(s, &c));
	IStream_Seek(c, z, STREAM_SEEK_SET, 0);
	c->lpVtbl->Read(c, b, 3, &n);
	printf("clone [%.3s]\n", b);
	ULARGE_INTEGER sz = {0};
	sz.QuadPart = 7;
	p("taille", IStream_SetSize(s, sz));
	IStream_Stat(c, &st, STATFLAG_NONAME);
	printf("taille %llu\n", st.cbSize.QuadPart);
	IStream_Seek(s, z, STREAM_SEEK_SET, 0);
	p("fichier", SHCreateStreamOnFileEx(L"flux.bin", STGM_CREATE | STGM_WRITE, 0, 0, 0, &d));
	ULARGE_INTEGER all, r, w;
	all.QuadPart = 1000;
	p("CopyTo", IStream_CopyTo(s, d, all, &r, &w));
	printf("%llu %llu\n", r.QuadPart, w.QuadPart);
	IStream_Release(d);
	p("relu", SHCreateStreamOnFileW(L"flux.bin", STGM_READ, &d));
	p("stat fichier", IStream_Stat(d, &st, STATFLAG_DEFAULT));
	printf("%s %llu\n", u(st.pwcsName), st.cbSize.QuadPart);
	CoTaskMemFree(st.pwcsName);
	p("ecrit en lecture", IStream_Write(d, "x", 1));
	n = 0;
	p("lit au-dela", d->lpVtbl->Read(d, b, 64, &n));
	printf("%lu\n", n);
	IStream_Release(d);
	p("fichier absent", SHCreateStreamOnFileW(L"absent.bin", STGM_READ, &d));
	IStream_Release(c);
	printf("refs %lu\n", IStream_Release(s));
	s = SHCreateMemStream((const BYTE *)"abc", 3);
	s->lpVtbl->Read(s, b, 8, &n);
	printf("memstream %lu\n", n);
	IStream_Release(s);
}
static void links(void) {
	IShellLinkW *l = 0;
	IPersistFile *f = 0;
	wchar_t b[MAX_PATH], full[MAX_PATH];
	p("lien", CoCreateInstance(&CLSID_ShellLink, 0, CLSCTX_INPROC_SERVER, &IID_IShellLinkW, (void **)&l));
	IShellLinkW_SetPath(l, L"C:\\Windows\\System32\\cmd.exe");
	IShellLinkW_SetArguments(l, L"/c echo été");
	IShellLinkW_SetDescription(l, L"Invite");
	IShellLinkW_SetWorkingDirectory(l, L"C:\\Windows");
	IShellLinkW_SetShowCmd(l, 3);
	IShellLinkW_QueryInterface(l, &IID_IPersistFile, (void **)&f);
	GetFullPathNameW(L"essai.lnk", MAX_PATH, full, 0);
	p("enregistre", IPersistFile_Save(f, full, TRUE));
	IPersistFile_Release(f);
	IShellLinkW_Release(l);
	IShellLinkA *a = 0;
	p("lien A", CoCreateInstance(&CLSID_ShellLink, 0, CLSCTX_ALL, &IID_IShellLinkA, (void **)&a));
	IShellLinkA_QueryInterface(a, &IID_IPersistFile, (void **)&f);
	p("relu", IPersistFile_Load(f, full, STGM_READ));
	char x[MAX_PATH];
	IShellLinkA_GetArguments(a, x, MAX_PATH);
	printf("arguments %d\n", !strncmp(x, "/c echo ", 8));
	IShellLinkA_GetDescription(a, x, MAX_PATH);
	puts(x);
	IShellLinkA_GetWorkingDirectory(a, x, MAX_PATH);
	puts(x);
	IPersistFile_Release(f);
	IShellLinkA_Release(a);
}
static void shell(void) {
	wchar_t dir[MAX_PATH], file[MAX_PATH], *s;
	GetCurrentDirectoryW(MAX_PATH, dir);
	GetFullPathNameW(L"flux.bin", MAX_PATH, file, 0);
	IShellItem *i = 0, *par = 0;
	p("element", SHCreateItemFromParsingName(file, 0, &IID_IShellItem, (void **)&i));
	p("nom", IShellItem_GetDisplayName(i, SIGDN_NORMALDISPLAY, &s));
	puts(u(s));
	CoTaskMemFree(s);
	IShellItem_GetDisplayName(i, SIGDN_FILESYSPATH, &s);
	printf("chemin %d\n", !lstrcmpiW(s, file));
	CoTaskMemFree(s);
	p("parent", IShellItem_GetParent(i, &par));
	IShellItem_GetDisplayName(par, SIGDN_FILESYSPATH, &s);
	printf("parent %d\n", !lstrcmpiW(s, dir));
	CoTaskMemFree(s);
	SFGAOF at = 0;
	p("attributs", IShellItem_GetAttributes(i, SFGAO_FOLDER | SFGAO_FILESYSTEM, &at));
	printf("%08lx\n", at);
	int order = 9;
	p("compare", IShellItem_Compare(i, par, SICHINT_DISPLAY, &order));
	p("absent", SHCreateItemFromParsingName(L"C:\\nulle\\part.txt", 0, &IID_IShellItem, (void **)&par));
	static const CLSID *const cl[] = {&CLSID_FileOpenDialog, &CLSID_FileSaveDialog};
	for (int k = 0; k < 2; k++) {
		IFileDialog *d = 0;
		p("boite", CoCreateInstance(cl[k], 0, CLSCTX_INPROC_SERVER, &IID_IFileDialog, (void **)&d));
		DWORD o = 0;
		UINT idx = 99;
		IFileDialog_GetOptions(d, &o);
		printf("options %08lx\n", o);
		IFileDialog_GetFileTypeIndex(d, &idx);
		printf("type %u\n", idx);
		s = 0;
		p("nom vide", IFileDialog_GetFileName(d, &s));
		p("nom", IFileDialog_SetFileName(d, L"rapport.txt"));
		IFileDialog_GetFileName(d, &s);
		puts(u(s));
		CoTaskMemFree(s);
		COMDLG_FILTERSPEC fs[] = {{L"Texte", L"*.txt"}, {L"Tous", L"*.*"}};
		p("types", IFileDialog_SetFileTypes(d, 2, fs));
		p("types encore", IFileDialog_SetFileTypes(d, 2, fs));
		IFileDialog_SetFileTypeIndex(d, 2);
		IFileDialog_GetFileTypeIndex(d, &idx);
		printf("type %u\n", idx);
		p("dossier", IFileDialog_SetFolder(d, par ? par : i));
		IShellItem *g = 0;
		p("resultat avant", IFileDialog_GetResult(d, &g));
		IFileDialog_Release(d);
	}
	ITaskbarList3 *t = 0;
	p("barre des taches", CoCreateInstance(&CLSID_TaskbarList, 0, CLSCTX_ALL, &IID_ITaskbarList3, (void **)&t));
	if (t) { p("HrInit", ITaskbarList3_HrInit(t)); ITaskbarList3_Release(t); }
	IShellItem_Release(i);
}
static void classes(void) {
	IUnknown *o = 0;
	IStream *s = 0;
	DWORD cookie = 0;
	p("classe inconnue", CoCreateInstance(&CLSID_Essai, 0, CLSCTX_ALL, &IID_IUnknown, (void **)&o));
	p("inscrit", CoRegisterClassObject(&CLSID_Essai, (IUnknown *)&factory, CLSCTX_INPROC_SERVER, REGCLS_MULTIPLEUSE, &cookie));
	p("cree", CoCreateInstance(&CLSID_Essai, 0, CLSCTX_INPROC_SERVER, &IID_IStream, (void **)&s));
	if (s) IStream_Release(s);
	p("retire", CoRevokeClassObject(cookie));
	p("retiree", CoCreateInstance(&CLSID_Essai, 0, CLSCTX_ALL, &IID_IUnknown, (void **)&o));
	IClassFactory *cf = 0;
	p("fabrique du shell", CoGetClassObject(&CLSID_ShellLink, CLSCTX_INPROC_SERVER, 0, &IID_IClassFactory, (void **)&cf));
	if (cf) { p("par la fabrique", IClassFactory_CreateInstance(cf, 0, &IID_IShellLinkW, (void **)&o)); if (o) IUnknown_Release(o); IClassFactory_Release(cf); }
	// classe servie par une DLL inscrite au registre (comsrv.dll, a cote)
	wchar_t dll[MAX_PATH], key[200], id[64];
	GetFullPathNameW(sizeof(void *) == 8 ? L"comsrv64.dll" : L"comsrv32.dll", MAX_PATH, dll, 0);
	GetModuleFileNameW(0, dll, MAX_PATH);
	wcscpy(wcsrchr(dll, L'\\') + 1, sizeof(void *) == 8 ? L"comsrv64.dll" : L"comsrv32.dll");
	StringFromGUID2(&CLSID_EssaiDll, id, 64);
	wsprintfW(key, L"Software\\Classes\\CLSID\\%s", id);
	HKEY k, k2;
	RegCreateKeyExW(HKEY_CURRENT_USER, key, 0, 0, 0, KEY_ALL_ACCESS, 0, &k, 0);
	RegCreateKeyExW(k, L"InprocServer32", 0, 0, 0, KEY_ALL_ACCESS, 0, &k2, 0);
	RegSetValueExW(k2, 0, 0, REG_SZ, (BYTE *)dll, (lstrlenW(dll) + 1) * 2);
	RegCloseKey(k2);
	RegCreateKeyExW(k, L"ProgID", 0, 0, 0, KEY_ALL_ACCESS, 0, &k2, 0);
	RegSetValueExW(k2, 0, 0, REG_SZ, (BYTE *)L"Beret.Essai", 24);
	RegCloseKey(k2);
	RegCloseKey(k);
	p("DLL du registre", CoCreateInstance(&CLSID_EssaiDll, 0, CLSCTX_INPROC_SERVER, &IID_IStream, (void **)&s));
	if (s) { char b[16] = {0}; ULONG n; s->lpVtbl->Read(s, b, 15, &n); printf("servi [%s]\n", b); IStream_Release(s); }
	wchar_t *prog = 0;
	p("ProgIDFromCLSID", ProgIDFromCLSID(&CLSID_EssaiDll, &prog));
	puts(u(prog));
	CoTaskMemFree(prog);
	RegDeleteTreeW(HKEY_CURRENT_USER, key);
}
static void errors(void) {
	ICreateErrorInfo *c = 0;
	IErrorInfo *e = 0;
	p("CreateErrorInfo", CreateErrorInfo(&c));
	ICreateErrorInfo_SetDescription(c, L"raté");
	ICreateErrorInfo_QueryInterface(c, &IID_IErrorInfo, (void **)&e);
	SetErrorInfo(0, e);
	IErrorInfo_Release(e);
	ICreateErrorInfo_Release(c);
	e = 0;
	p("GetErrorInfo", GetErrorInfo(0, &e));
	BSTR d = 0;
	IErrorInfo_GetDescription(e, &d);
	puts(u(d));
	SysFreeString(d);
	IErrorInfo_Release(e);
	p("GetErrorInfo vide", GetErrorInfo(0, &e));
	IMalloc *m = 0;
	p("CoGetMalloc", CoGetMalloc(1, &m));
	void *x = IMalloc_Alloc(m, 100);
	printf("taille %d\n", IMalloc_GetSize(m, x) >= 100);
	x = IMalloc_Realloc(m, x, 200);
	IMalloc_Free(m, x);
}
int main(void) {
	setvbuf(stdout, 0, _IONBF, 0);
	IShellLinkW *l = 0;
	p("avant init", CoCreateInstance(&CLSID_ShellLink, 0, CLSCTX_ALL, &IID_IShellLinkW, (void **)&l));
	p("init", CoInitializeEx(0, COINIT_APARTMENTTHREADED));
	p("init encore", CoInitialize(0));
	p("autre modele", CoInitializeEx(0, COINIT_MULTITHREADED));
	CoUninitialize();
	guids();
	variants();
	arrays();
	streams();
	links();
	shell();
	classes();
	errors();
	CoUninitialize();
	DeleteFileW(L"essai.lnk");
	DeleteFileW(L"flux.bin");
	DeleteFileW(L"fabrique.bin");
	puts("fin");
	return 0;
}
