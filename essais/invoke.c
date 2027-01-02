// Bibliotheques de types : descriptions des fonctions, GetIDsOfNames, ITypeInfo::Invoke, DispCallFunc, Disp*.
// La bibliotheque est invoke.idl (invoke64.tlb / invoke32.tlb dans les ressources). La sortie doit etre celle de Windows.
#define COBJMACROS
#include <windows.h>
#include <oleauto.h>
#include <stdio.h>
#ifdef _MSC_VER
#pragma comment(lib, "oleaut32")
#pragma comment(lib, "ole32")
#endif

#define M(ret) static ret STDMETHODCALLTYPE
typedef struct { const void *const *v; long total; BSTR nom; VARIANT item; } Obj;
M(HRESULT) o_query(Obj *o, REFIID iid, void **out) { *out = o; return S_OK; }
M(ULONG) o_ref(Obj *o) { return 2; }
M(HRESULT) o_none(Obj *o) { return E_NOTIMPL; }
M(HRESULT) o_somme(Obj *o, long a, long b, long *r) { *r = a * 100 + b; return S_OK; }
M(HRESULT) o_colle(Obj *o, BSTR a, BSTR b, BSTR *r) {
	WCHAR t[100];
	wsprintfW(t, L"%s+%s", a, b);
	*r = SysAllocString(t);
	return S_OK;
}
M(HRESULT) o_moyenne(Obj *o, double a, float b, short c, double *r) { *r = (a + b + c) / 3; return S_OK; }
M(HRESULT) o_omis(Obj *o, VARIANT a, long b, BSTR *r) {
	WCHAR t[100];
	wsprintfW(t, L"vt %d val %08x b %ld", a.vt, a.vt == VT_ERROR ? a.scode : a.lVal, b);
	*r = SysAllocString(t);
	return S_OK;
}
M(HRESULT) o_nom(Obj *o, BSTR *n) { *n = SysAllocString(o->nom ? o->nom : L"personne"); return S_OK; }
M(HRESULT) o_pnom(Obj *o, BSTR n) { SysFreeString(o->nom); o->nom = SysAllocString(n); return S_OK; }
M(HRESULT) o_double(Obj *o, long *v) { *v *= 2; return S_OK; }
M(HRESULT) o_rate(Obj *o, long code) { return code; }
M(HRESULT) o_choisit(Obj *o, int t, long *r) { *r = t + 1000; return S_OK; }
M(HRESULT) o_beaucoup(Obj *o, long a, double b, CY c, BYTE d, VARIANT e, VARIANT_BOOL f, float g, long h, BSTR *r) {
	char s[200];
	sprintf(s, "%ld %.2f %ld %u %d:%ld %d %.2f %ld", a, b, (long)c.int64, d, e.vt, e.lVal, f, g, h);
	WCHAR w[200];
	MultiByteToWideChar(CP_ACP, 0, s, -1, w, 200);
	*r = SysAllocString(w);
	return S_OK;
}
M(HRESULT) o_rien(Obj *o) { o->total++; return S_FALSE; }
M(long) o_brut(Obj *o, long a) { return a * 3; }
M(HRESULT) o_item(Obj *o, long i, VARIANT *v) { V_VT(v) = VT_I4; V_I4(v) = i + (o->item.vt == VT_I4 ? o->item.lVal : 0); return S_OK; }
M(HRESULT) o_pitem(Obj *o, long i, VARIANT v) { VariantInit(&o->item); o->item.vt = VT_I4; o->item.lVal = i * 10 + (v.vt == VT_I4 ? v.lVal : v.vt); return S_OK; }
static const void *const o_v[] = {o_query, o_ref, o_ref, o_none, o_none, o_none, o_none, o_somme, o_colle, o_moyenne, o_omis, o_nom, o_pnom,
	o_double, o_rate, o_choisit, o_beaucoup, o_rien, o_brut, o_item, o_pitem};

static void show(const VARIANT *v) {
	VARIANT t;
	VariantInit(&t);
	printf("vt %d", v->vt);
	if (v->vt && v->vt != VT_ERROR && !VariantChangeTypeEx(&t, v, 0x409, 0, VT_BSTR)) printf(" [%ls]", t.bstrVal);
	VariantClear(&t);
}
static void type_text(ITypeInfo *ti, const TYPEDESC *d) {
	printf("%d", d->vt);
	if (d->vt == VT_PTR || d->vt == VT_SAFEARRAY) { printf(">"); type_text(ti, d->lptdesc); }
}
static void dump(ITypeInfo *ti, int depth) {
	TYPEATTR *a;
	ITypeInfo_GetTypeAttr(ti, &a);
	BSTR name = NULL;
	ITypeInfo_GetDocumentation(ti, -1, &name, 0, 0, 0);
	printf("type %ls genre %d fonctions %d variables %d heritage %d vft %d drapeaux %x\n", name, a->typekind, a->cFuncs, a->cVars, a->cImplTypes, a->cbSizeVft / (int)sizeof(void *), a->wTypeFlags);
	SysFreeString(name);
	for (int i = 0; i < a->cFuncs; i++) {
		FUNCDESC *f;
		if (ITypeInfo_GetFuncDesc(ti, i, &f)) { printf(" fonction %d absente\n", i); continue; }
		BSTR n[12];
		UINT count = 0;
		ITypeInfo_GetNames(ti, f->memid, n, 12, &count);
		printf(" %08lx genre %d appel %d conv %d place %d opt %d drap %x retour ", f->memid, f->funckind, f->invkind, f->callconv, f->oVft / (f->memid >= 0x60000000 ? 4 : (int)sizeof(void *)), f->cParamsOpt, f->wFuncFlags);
		type_text(ti, &f->elemdescFunc.tdesc);
		for (UINT k = 0; k < count; k++) { printf(k ? " %ls" : " %ls :", n[k]); SysFreeString(n[k]); }
		for (int k = 0; k < f->cParams; k++) {
			ELEMDESC *e = &f->lprgelemdescParam[k];
			printf(" (");
			type_text(ti, &e->tdesc);
			printf(" %x", e->paramdesc.wParamFlags);
			if (e->paramdesc.wParamFlags & PARAMFLAG_FHASDEFAULT) { printf(" = "); show(&e->paramdesc.pparamdescex->varDefaultValue); }
			printf(")");
		}
		printf("\n");
		ITypeInfo_ReleaseFuncDesc(ti, f);
	}
	for (int i = 0; i < a->cVars; i++) {
		VARDESC *v;
		if (ITypeInfo_GetVarDesc(ti, i, &v)) { printf(" variable %d absente\n", i); continue; }
		BSTR n = NULL;
		UINT count = 0;
		ITypeInfo_GetNames(ti, v->memid, &n, 1, &count);
		printf(" %ls %08lx genre %d type %d = ", n, v->memid, v->varkind, v->elemdescVar.tdesc.vt);
		show(v->lpvarValue);
		printf("\n");
		SysFreeString(n);
		ITypeInfo_ReleaseVarDesc(ti, v);
	}
	HREFTYPE ref;
	ITypeInfo *other;
	if (a->typekind == TKIND_DISPATCH && a->wTypeFlags & TYPEFLAG_FDUAL && !depth) {
		HRESULT r = ITypeInfo_GetRefTypeOfImplType(ti, -1, &ref);
		if (!r) r = ITypeInfo_GetRefTypeInfo(ti, ref, &other);
		printf("vue par la vtable %08lx\n", r);
		if (!r) { dump(other, 1); ITypeInfo_Release(other); }
	}
	if (a->typekind == TKIND_COCLASS)
		for (int i = 0; i < a->cImplTypes; i++) {
			int flags = 0;
			name = NULL;
			HRESULT r = ITypeInfo_GetImplTypeFlags(ti, i, &flags);
			if (!r) r = ITypeInfo_GetRefTypeOfImplType(ti, i, &ref);
			if (!r) r = ITypeInfo_GetRefTypeInfo(ti, ref, &other);
			if (!r) { ITypeInfo_GetDocumentation(other, -1, &name, 0, 0, 0); ITypeInfo_Release(other); }
			printf(" interface %08lx %x %ls\n", r, flags, name ? name : L"?");
			SysFreeString(name);
		}
	ITypeInfo_ReleaseTypeAttr(ti, a);
}

static Obj obj = {o_v};
static ITypeInfo *info;
static VARIANT arg[12];
static VARIANT *L(int i, long v) { arg[i].vt = VT_I4; arg[i].lVal = v; return &arg[i]; }
static VARIANT *S(int i, const WCHAR *v) { arg[i].vt = VT_BSTR; arg[i].bstrVal = SysAllocString(v); return &arg[i]; }
// les arguments sont dans arg[] a l'envers, comme dans DISPPARAMS
static void invoke(const char *label, int id, int flags, int n, int put) {
	DISPID named = DISPID_PROPERTYPUT;
	DISPPARAMS dp = {arg, put ? &named : NULL, n, put};
	VARIANT res;
	EXCEPINFO ex = {0};
	UINT err = 99;
	VariantInit(&res);
	HRESULT r = ITypeInfo_Invoke(info, &obj, id, flags, &dp, &res, &ex, &err);
	printf("%-22s %08lx ", label, r);
	show(&res);
	if (r == DISP_E_EXCEPTION) printf(" scode %08lx code %u", ex.scode, ex.wCode);
	if (r == DISP_E_TYPEMISMATCH || r == DISP_E_PARAMNOTFOUND) printf(" argument %u", err);
	printf("\n");
	VariantClear(&res);
}
static void ids(const WCHAR *a, const WCHAR *b, const WCHAR *c) {
	LPOLESTR names[3] = {(LPOLESTR)a, (LPOLESTR)b, (LPOLESTR)c};
	DISPID d[3] = {77, 77, 77};
	int n = c ? 3 : b ? 2 : 1;
	HRESULT r = DispGetIDsOfNames(info, names, n, d);
	printf("ids %ls %08lx %ld %ld %ld\n", a, r, d[0], d[1], d[2]);
}

static int STDMETHODCALLTYPE std_add(int a, int b) { return a + b; }
static double STDMETHODCALLTYPE mix(int a, double b, float c, long long d, short e, double f) { return a + b * 10 + c * 100 + d * 1000.0 + e * 10000.0 + f * 100000; }
static float STDMETHODCALLTYPE half(float a) { return a / 2; }
static long long STDMETHODCALLTYPE wide(long long a, int b) { return a * b; }
static void direct(const char *label, void *o, ULONG_PTR fn, VARTYPE ret, UINT n, VARIANT **p) {
	VARTYPE t[12];
	VARIANT res;
	for (UINT i = 0; i < n; i++) t[i] = p[i]->vt;
	VariantInit(&res);
	HRESULT r = DispCallFunc(o, fn, CC_STDCALL, ret, n, t, p, &res);
	printf("DispCallFunc %-10s %08lx ", label, r);
	show(&res);
	printf("\n");
}

int main(void) {
	setvbuf(stdout, NULL, _IONBF, 0);
	WCHAR self[MAX_PATH];
	GetModuleFileNameW(NULL, self, MAX_PATH);
	ITypeLib *lib;
	HRESULT r = LoadTypeLibEx(self, REGKIND_NONE, &lib);
	printf("bibliotheque %08lx\n", r);
	if (r) return 1;
	UINT count = ITypeLib_GetTypeInfoCount(lib);
	for (UINT i = 0; i < count; i++) {
		ITypeInfo *ti;
		ITypeLib_GetTypeInfo(lib, i, &ti);
		dump(ti, 0);
		ITypeInfo_Release(ti);
	}
	static const GUID iid = {0x7b2d0b21, 0x1c4e, 0x4f6a, {0x8a, 0x3b, 0x2e, 0x9d, 0x4c, 0x5f, 0x6a, 0x11}};
	if (ITypeLib_GetTypeInfoOfGuid(lib, &iid, &info)) return 1;

	printf("=== noms\n");
	ids(L"Somme", NULL, NULL);
	ids(L"somme", L"B", L"a");
	ids(L"NOM", NULL, NULL);
	ids(L"Invoke", NULL, NULL);
	ids(L"Absent", NULL, NULL);
	ids(L"Somme", L"zz", NULL);

	printf("=== Invoke\n");
	L(1, 3); L(0, 4); invoke("somme", 1, DISPATCH_METHOD, 2, 0);
	S(1, L"12"); L(0, 4); invoke("somme texte", 1, DISPATCH_METHOD | DISPATCH_PROPERTYGET, 2, 0);
	S(1, L"douze"); L(0, 4); invoke("somme mauvais type", 1, DISPATCH_METHOD, 2, 0);
	L(0, 4); invoke("somme un seul", 1, DISPATCH_METHOD, 1, 0);
	invoke("somme trop", 1, DISPATCH_METHOD, 3, 0);
	invoke("membre absent", 99, DISPATCH_METHOD, 0, 0);
	invoke("somme en ecriture", 1, DISPATCH_PROPERTYPUT, 2, 0);
	S(1, L"un"); L(0, 2); invoke("colle", 2, DISPATCH_METHOD, 2, 0);
	L(2, 10); arg[1].vt = VT_R8; arg[1].dblVal = 2.5; L(0, 5); invoke("moyenne", 3, DISPATCH_METHOD, 3, 0);
	invoke("omis tout", 4, DISPATCH_METHOD, 0, 0);
	L(0, 11); invoke("omis un", 4, DISPATCH_METHOD, 1, 0);
	L(1, 11); L(0, 12); invoke("omis deux", 4, DISPATCH_METHOD, 2, 0);
	invoke("nom lu", 5, DISPATCH_PROPERTYGET, 0, 0);
	S(0, L"Ada"); invoke("nom ecrit", 5, DISPATCH_PROPERTYPUT, 1, 1);
	invoke("nom relu", 5, DISPATCH_PROPERTYGET | DISPATCH_METHOD, 0, 0);
	long v = 21;
	arg[0].vt = VT_BYREF | VT_I4; arg[0].plVal = &v; invoke("reference", 6, DISPATCH_METHOD, 1, 0);
	printf("valeur %ld\n", v);
	L(0, 8); invoke("reference sur copie", 6, DISPATCH_METHOD, 1, 0);
	L(0, 0); invoke("reussite", 7, DISPATCH_METHOD, 1, 0);
	L(0, 0x80004005); invoke("echec", 7, DISPATCH_METHOD, 1, 0);
	L(0, 5); invoke("enumeration", 8, DISPATCH_METHOD, 1, 0);
	L(7, -5); arg[6].vt = VT_R8; arg[6].dblVal = 1.25; L(5, 3); L(4, 200); L(3, 42); L(2, 1); L(1, 7); L(0, 123456); invoke("beaucoup", 9, DISPATCH_METHOD, 8, 0);
	invoke("rien", 10, DISPATCH_METHOD, 0, 0);
	L(0, 14); invoke("sans HRESULT", 11, DISPATCH_METHOD, 1, 0);
	L(1, 3); L(0, 9); invoke("item ecrit", 12, DISPATCH_PROPERTYPUT, 2, 1);
	L(0, 2); invoke("item lu", 12, DISPATCH_PROPERTYGET, 1, 0);

	printf("=== DispCallFunc\n");
	VARIANT x[6], *p[6];
	for (int i = 0; i < 6; i++) { VariantInit(&x[i]); p[i] = &x[i]; }
	x[0].vt = VT_I4; x[0].lVal = 30; x[1].vt = VT_I4; x[1].lVal = 12;
	direct("somme", NULL, (ULONG_PTR)std_add, VT_I4, 2, p);
	x[0].vt = VT_I4; x[0].lVal = 1; x[1].vt = VT_R8; x[1].dblVal = 2; x[2].vt = VT_R4; x[2].fltVal = 3; x[3].vt = VT_I8; x[3].llVal = 4; x[4].vt = VT_I2; x[4].iVal = 5; x[5].vt = VT_R8; x[5].dblVal = 6;
	direct("melange", NULL, (ULONG_PTR)mix, VT_R8, 6, p);
	x[0].vt = VT_R4; x[0].fltVal = 5;
	direct("float", NULL, (ULONG_PTR)half, VT_R4, 1, p);
	x[0].vt = VT_I8; x[0].llVal = 3000000000LL; x[1].vt = VT_I4; x[1].lVal = 5;
	direct("64 bits", NULL, (ULONG_PTR)wide, VT_I8, 2, p);
	x[0].vt = VT_I4; x[0].lVal = 14;
	direct("methode", &obj, 18 * sizeof(void *), VT_I4, 1, p);

	printf("=== Disp*\n");
	DISPPARAMS dp = {arg, NULL, 2, 0};
	S(1, L"15"); L(0, 4);
	VARIANT got;
	VariantInit(&got);
	UINT err = 99;
	r = DispGetParam(&dp, 0, VT_I4, &got, &err);
	printf("DispGetParam 0 %08lx ", r); show(&got); printf("\n");
	r = DispGetParam(&dp, 2, VT_I4, &got, &err);
	printf("DispGetParam 2 %08lx\n", r);
	IUnknown *unk;
	IDispatch *d;
	r = CreateStdDispatch(NULL, &obj, info, &unk);
	printf("CreateStdDispatch %08lx\n", r);
	if (!r && !IUnknown_QueryInterface(unk, &IID_IDispatch, (void **)&d)) {
		LPOLESTR name = L"Somme";
		DISPID id = 0;
		r = IDispatch_GetIDsOfNames(d, &IID_NULL, &name, 1, 0, &id);
		VARIANT res;
		VariantInit(&res);
		L(1, 3); L(0, 4);
		HRESULT r2 = IDispatch_Invoke(d, id, &IID_NULL, 0, DISPATCH_METHOD, &dp, &res, NULL, NULL);
		printf("par IDispatch %08lx %ld %08lx ", r, id, r2); show(&res); printf("\n");
		IDispatch_Release(d);
		IUnknown_Release(unk);
	}
	ITypeInfo_Release(info);
	ITypeLib_Release(lib);
	printf("=== fin\n");
	return 0;
}
