// oleaut32 : bibliotheques de types (format « MSFT » des fichiers .tlb et des ressources TYPELIB) : la bibliotheque, ses
// types, leurs noms et leur enregistrement. Les fonctions (FUNCDESC, Invoke) sont dans invoke.c.
#include "com.h"

#define CANTLOAD HR(0x80029c4a)
#define NOTREGISTERED HR(0x8002801d)
#define NOTFOUND HR(0x8002802b)
WINAPI HANDLE w_LoadLibraryExW(const wchar16 *name, HANDLE file, DWORD flags);
WINAPI BOOL w_FreeLibrary(HANDLE h);
WINAPI void *w_FindResourceW(void *inst, const void *name, const void *type);
WINAPI void *w_LoadResource(void *inst, void *res);
WINAPI DWORD w_SizeofResource(void *inst, void *res);
WINAPI long w_RegCreateKeyExW(void *key, const wchar16 *sub, DWORD r, wchar16 *cls, DWORD opt, DWORD sam, void *sec, void **out, DWORD *disp);
WINAPI long w_RegOpenKeyExW(void *key, const wchar16 *sub, DWORD opt, DWORD sam, void **out);
WINAPI long w_RegSetValueExW(void *key, const wchar16 *name, DWORD r, DWORD type, const void *data, DWORD n);
WINAPI long w_RegQueryValueExW(void *key, const wchar16 *name, DWORD *r, DWORD *type, void *data, DWORD *n);
WINAPI long w_RegCloseKey(void *key);
WINAPI long w_RegDeleteTreeW(void *key, const wchar16 *sub);
WINAPI wchar16 *w_SysAllocStringLen(const wchar16 *s, uint32_t n);
#define HKLM ((void *)(uintptr_t)(int32_t)0x80000002)
#define HKCU ((void *)(uintptr_t)(int32_t)0x80000001)
#define HKCR ((void *)(uintptr_t)(int32_t)0x80000000)

#include "typelib.h"
static const void *const lib_v[], *const info_v[];
static const Guid IID_TypeLib = {0x00020402, 0, 0, {0xc0, 0, 0, 0, 0, 0, 0, 0x46}}, IID_TypeInfo = {0x00020401, 0, 0, {0xc0, 0, 0, 0, 0, 0, 0, 0x46}};
static wchar16 *bstr_of(const uint8_t *s, size_t n) { // texte de la page ANSI
	wchar16 w[1024];
	int k = n && n < 1000 ? u8_to_u16((const char *)s, n, w, 1023) : 0;
	return w_SysAllocStringLen(w, k);
}
wchar16 *tl_name(const Lib *l, uint32_t at) {
	const uint8_t *p = in_seg(l, S_NAME, at, 12);
	if (!p || !in_seg(l, S_NAME, at, 12 + p[8])) return NULL;
	return bstr_of(p + 12, p[8]);
}
static wchar16 *string_of(const Lib *l, uint32_t at) {
	const uint8_t *p = in_seg(l, S_STRING, at, 2);
	if (!p || !in_seg(l, S_STRING, at, 2 + rd16(p))) return NULL;
	return bstr_of(p + 2, rd16(p));
}
void tl_guid(const Lib *l, uint32_t at, uint8_t *out) {
	const uint8_t *p = in_seg(l, S_GUID, at, 16);
	if (p) memcpy(out, p, 16); else memset(out, 0, 16);
}
static Lib *parse(const uint8_t *data, size_t n) {
	if (n < 0x54 || rd32(data) != 0x5446534d) return NULL;
	uint32_t varflags = rd32(data + 0x14), ntypes = rd32(data + 0x20);
	size_t offsets = 0x54 + (varflags & 0x100 ? 4 : 0), dir = offsets + (size_t)ntypes * 4;
	if (ntypes > 10000 || dir + 15 * 16 > n) return NULL;
	Lib *l = calloc(1, sizeof *l);
	l->v = lib_v; l->refs = 1; l->n = n; l->ntypes = ntypes;
	l->d = malloc(n);
	memcpy(l->d, data, n);
	for (int i = 0; i < 15; i++) {
		uint32_t at = rd32(data + dir + i * 16), len = rd32(data + dir + i * 16 + 4);
		if (at != ~0u && at <= n && len <= n - at) { l->seg[i] = at; l->segn[i] = len; }
	}
	tl_guid(l, rd32(data + 8), l->a.guid);
	l->a.lcid = rd32(data + 0x10);
	l->a.syskind = varflags & 15;
	l->a.major = rd16(data + 0x18); l->a.minor = rd16(data + 0x1a); l->a.flags = rd32(data + 0x1c);
	l->type = calloc(ntypes + 1, sizeof *l->type);
	for (uint32_t i = 0; i < ntypes; i++) {
		const uint8_t *t = in_seg(l, S_TYPEINFO, rd32(data + offsets + i * 4), 100);
		if (!t) { free(l->type); free(l->twin); free(l->d); free(l); return NULL; }
		Info *x = &l->type[i];
		x->v = info_v; x->lib = l; x->base = t;
		TypeAttr *a = &x->a;
		tl_guid(l, rd32(t + 0x2c), a->guid);
		a->lcid = l->a.lcid;
		a->kind = t[0] & 15;
		a->align = (rd32(t) >> 11) & 31;
		a->ctor = a->dtor = -1;
		a->size = rd32(t + 0x50);
		a->funcs = rd16(t + 0x18); a->vars = rd16(t + 0x1a);
		a->flags = rd32(t + 0x30);
		a->major = rd16(t + 0x38); a->minor = rd16(t + 0x3a);
		a->impls = rd16(t + 0x4c); a->vft = rd16(t + 0x4e);
		if (a->kind == 4) { // dispinterface ; une interface double montre aussi les sept methodes d'IDispatch
			a->impls = 1;
			a->vft = 7 * sizeof(void *); // les sept methodes d'IDispatch
			if (a->flags & 0x40) { // double : la vue par la vtable est un second type
				if (!l->twin) l->twin = calloc(ntypes, sizeof *l->twin);
				Info *w = &l->twin[i];
				*w = *x;
				w->vtable = true; w->a.kind = 3; w->a.vft = rd16(t + 0x4e);
				a->funcs += 7;
				a->flags &= ~0x100; // comme Windows : la vue dispatch est celle d'IDispatch
			}
		}
	}
	return l;
}

// --- ITypeLib ----------------------------------------------------------------------------------------------------------------
static WINAPI long b_query(Lib *l, const void *iid, void **out) {
	if (!guid_ole(iid, 0) && !guid_eq(iid, &IID_TypeLib)) { *out = NULL; return E_NOINTERFACE; }
	l->refs++;
	*out = l;
	return S_OK;
}
static WINAPI uint32_t b_addref(Lib *l) { return ++l->refs; }
static WINAPI uint32_t b_release(Lib *l) { int r = --l->refs; if (!r) { free(l->type); free(l->twin); free(l->d); free(l); } return r; }
static WINAPI uint32_t b_count(Lib *l) { return l->ntypes; }
static WINAPI long b_get(Lib *l, uint32_t i, void **out) {
	if (i >= l->ntypes) { *out = NULL; return NOTFOUND; }
	l->refs++; // un type retient sa bibliotheque
	*out = &l->type[i];
	return S_OK;
}
static WINAPI long b_type(Lib *l, uint32_t i, int *kind) { if (i >= l->ntypes) return NOTFOUND; *kind = l->type[i].a.kind; return S_OK; }
static WINAPI long b_ofguid(Lib *l, const void *guid, void **out) {
	for (uint32_t i = 0; i < l->ntypes; i++) if (guid_eq(l->type[i].a.guid, guid)) return b_get(l, i, out);
	*out = NULL;
	return NOTFOUND;
}
static WINAPI long b_attr(Lib *l, LibAttr **out) { *out = &l->a; return S_OK; }
static WINAPI long b_comp(Lib *l, void **out) { *out = NULL; return E_NOTIMPL; }
static void document(const Lib *l, uint32_t name, uint32_t doc, wchar16 **n, wchar16 **d, uint32_t *ctx, wchar16 **file) {
	if (n) *n = tl_name(l, name);
	if (d) *d = string_of(l, doc);
	if (ctx) *ctx = 0;
	if (file) *file = NULL;
}
static WINAPI long b_doc(Lib *l, int i, wchar16 **n, wchar16 **d, uint32_t *ctx, wchar16 **file) {
	if (i == -1) { document(l, rd32(l->d + 0x38), rd32(l->d + 0x24), n, d, ctx, file); return S_OK; }
	if (i < 0 || (uint32_t)i >= l->ntypes) return NOTFOUND;
	document(l, rd32(l->type[i].base + 0x34), rd32(l->type[i].base + 0x3c), n, d, ctx, file);
	return S_OK;
}
static WINAPI long b_isname(Lib *l, wchar16 *name, DWORD hash, BOOL *found) { *found = 0; return S_OK; }
static WINAPI long b_findname(Lib *l, wchar16 *name, DWORD hash, void **info, int32_t *id, uint16_t *n) { *n = 0; return S_OK; }
static WINAPI void b_releaseattr(Lib *l, LibAttr *a) {}
static const void *const lib_v[] = {(void *)b_query, (void *)b_addref, (void *)b_release, (void *)b_count, (void *)b_get, (void *)b_type, (void *)b_ofguid, (void *)b_attr, (void *)b_comp,
	(void *)b_doc, (void *)b_isname, (void *)b_findname, (void *)b_releaseattr};

// --- ITypeInfo ---------------------------------------------------------------------------------------------------------------
static WINAPI void ti_release_attr(Info *i, void *p);
static WINAPI long i_query(Info *i, const void *iid, void **out) {
	if (!guid_ole(iid, 0) && !guid_eq(iid, &IID_TypeInfo)) { *out = NULL; return E_NOINTERFACE; }
	i->lib->refs++;
	*out = i;
	return S_OK;
}
static WINAPI uint32_t i_addref(Info *i) { return ++i->lib->refs; }
static WINAPI uint32_t i_release(Info *i) { return b_release(i->lib); }
static WINAPI long i_attr(Info *i, TypeAttr **out) { *out = &i->a; return S_OK; }
static WINAPI long i_none1(Info *i, void **out) { *out = NULL; return E_NOTIMPL; }
static WINAPI long i_doc(Info *i, int32_t id, wchar16 **n, wchar16 **d, uint32_t *ctx, wchar16 **file) {
	if (id != -1) return NOTFOUND;
	document(i->lib, rd32(i->base + 0x34), rd32(i->base + 0x3c), n, d, ctx, file);
	return S_OK;
}
static WINAPI long i_dll(Info *i, int32_t id, int kind, wchar16 **dll, wchar16 **name, uint16_t *ord) { return E_NOTIMPL; }
static WINAPI long i_address(Info *i, int32_t id, int kind, void **out) { *out = NULL; return E_NOTIMPL; }
static WINAPI long i_create(Info *i, void *outer, const void *iid, void **out) { *out = NULL; return E_NOTIMPL; }
static WINAPI long i_mops(Info *i, int32_t id, wchar16 **out) { *out = NULL; return S_OK; }
static WINAPI long i_containing(Info *i, void **lib, uint32_t *index) {
	if (lib) { i->lib->refs++; *lib = i->lib; }
	if (index) *index = i - (i->vtable ? i->lib->twin : i->lib->type);
	return S_OK;
}
static const void *const info_v[] = {(void *)i_query, (void *)i_addref, (void *)i_release, (void *)i_attr, (void *)i_none1, (void *)ti_funcdesc, (void *)ti_vardesc, (void *)ti_names, (void *)ti_reftype,
	(void *)ti_implflags, (void *)ti_ids, (void *)ti_invoke, (void *)i_doc, (void *)i_dll, (void *)ti_refinfo, (void *)i_address, (void *)i_create, (void *)i_mops, (void *)i_containing,
	(void *)ti_release_attr, (void *)ti_release_func, (void *)ti_release_var};
static WINAPI void ti_release_attr(Info *i, void *p) {}

// --- chargement : fichier .tlb, ou ressource TYPELIB d'un programme (« x.dll\2 ») ------------------------------------------
static long load(const wchar16 *file, Lib **out) {
	*out = NULL;
	wchar16 name[1024];
	size_t n = wlen(file);
	if (n >= 1023) return CANTLOAD;
	memcpy(name, file, (n + 1) * 2);
	uintptr_t index = 1;
	size_t k = n;
	while (k && name[k - 1] >= '0' && name[k - 1] <= '9') k--;
	if (k && k < n && name[k - 1] == '\\') { index = 0; for (size_t i = k; i < n; i++) index = index * 10 + name[i] - '0'; name[k - 1] = 0; }
	char path[4096];
	w2lin(name, path, sizeof path);
	int fd = open(path, O_RDONLY | O_CLOEXEC);
	if (fd < 0) return CANTLOAD;
	struct stat st;
	uint8_t h[2] = {0};
	Lib *l = NULL;
	if (read(fd, h, 2) == 2 && h[0] == 'M' && h[1] == 'Z') {
		HANDLE m = w_LoadLibraryExW(name, NULL, 2); // LOAD_LIBRARY_AS_DATAFILE
		void *r = m ? w_FindResourceW(m, (void *)index, u"TYPELIB") : NULL;
		if (r) l = parse(w_LoadResource(m, r), w_SizeofResource(m, r));
		if (m) w_FreeLibrary(m);
	} else if (!fstat(fd, &st) && st.st_size > 0 && st.st_size < 64 << 20) {
		uint8_t *b = malloc(st.st_size);
		if (pread(fd, b, st.st_size, 0) == st.st_size) l = parse(b, st.st_size);
		free(b);
	}
	close(fd);
	*out = l;
	return l ? S_OK : CANTLOAD;
}
W(long, LoadTypeLib, const wchar16 *file, Lib **out) { return file && out ? load(file, out) : E_INVALID; }
W(long, LoadTypeLibEx, const wchar16 *file, DWORD kind, Lib **out) { return file && out ? load(file, out) : E_INVALID; }

// --- enregistrement : TypeLib\{guid}\v.r\lcid\win32|win64 ------------------------------------------------------------------
#define PLATFORM (sizeof(void *) == 8 ? "win64" : "win32")
static void set_text(void *root, const char *key, const wchar16 *text) {
	wchar16 *k = u16dup(key);
	void *h;
	if (!w_RegCreateKeyExW(root, k, 0, NULL, 0, 0x20006, NULL, &h, NULL)) {
		w_RegSetValueExW(h, NULL, 0, 1, text, (wlen(text) + 1) * 2);
		w_RegCloseKey(h);
	}
	free(k);
}
static void lib_key(char *out, size_t n, const char *prefix, const void *guid, uint16_t major, uint16_t minor) {
	char g[40];
	guid_text(guid, g);
	snprintf(out, n, "%sTypeLib\\%s\\%x.%x", prefix, g, major, minor);
}
static long record(void *root, const char *prefix, Lib *l, const wchar16 *path, const wchar16 *help) {
	if (!l || l->v != lib_v || !path) return E_INVALID;
	char key[200], sub[300];
	lib_key(key, sizeof key, prefix, l->a.guid, l->a.major, l->a.minor);
	wchar16 *doc = string_of(l, rd32(l->d + 0x24)), *name = tl_name(l, rd32(l->d + 0x38));
	set_text(root, key, doc && *doc ? doc : name ? name : u"");
	snprintf(sub, sizeof sub, "%s\\%x\\%s", key, l->a.lcid, PLATFORM);
	set_text(root, sub, path);
	wchar16 flags[8] = {'0' + (l->a.flags & 7)};
	snprintf(sub, sizeof sub, "%s\\FLAGS", key);
	set_text(root, sub, flags);
	if (help) { snprintf(sub, sizeof sub, "%s\\HELPDIR", key); set_text(root, sub, help); }
	return S_OK;
}
W(long, RegisterTypeLib, Lib *l, const wchar16 *path, const wchar16 *help) { return record(HKLM, "Software\\Classes\\", l, path, help); }
W(long, RegisterTypeLibForUser, Lib *l, wchar16 *path, wchar16 *help) { return record(HKCU, "Software\\Classes\\", l, path, help); }
static long forget(void *root, const void *guid, uint16_t major, uint16_t minor) {
	char key[200];
	lib_key(key, sizeof key, "Software\\Classes\\", guid, major, minor);
	wchar16 *k = u16dup(key);
	long r = w_RegDeleteTreeW(root, k);
	if (!r) { void *h; if (!w_RegOpenKeyExW(root, k, 0, 0x20019, &h)) w_RegCloseKey(h); }
	free(k);
	return r ? NOTREGISTERED : S_OK;
}
W(long, UnRegisterTypeLib, const void *guid, uint16_t major, uint16_t minor, DWORD lcid, int kind) { return forget(HKLM, guid, major, minor); }
W(long, UnRegisterTypeLibForUser, const void *guid, uint16_t major, uint16_t minor, DWORD lcid, int kind) { return forget(HKCU, guid, major, minor); }
static long registered(const void *guid, uint16_t major, uint16_t minor, DWORD lcid, wchar16 *path, DWORD *n) {
	char key[200], sub[300];
	lib_key(key, sizeof key, "", guid, major, minor);
	static const char *const platforms[] = {"win64", "win32"};
	for (int i = 0; i < 4; i++) {
		snprintf(sub, sizeof sub, "%s\\%x\\%s", key, i < 2 ? lcid : 0, platforms[(i + (sizeof(void *) == 4)) % 2]);
		wchar16 *k = u16dup(sub);
		void *h;
		long r = w_RegOpenKeyExW(HKCR, k, 0, 0x20019, &h);
		free(k);
		if (r) continue;
		DWORD size = *n;
		r = w_RegQueryValueExW(h, NULL, NULL, NULL, path, &size);
		w_RegCloseKey(h);
		if (!r) return S_OK;
	}
	return NOTREGISTERED;
}
W(long, LoadRegTypeLib, const void *guid, uint16_t major, uint16_t minor, DWORD lcid, Lib **out) {
	if (!guid || !out) return E_INVALID;
	*out = NULL;
	wchar16 path[1024] = {0};
	DWORD n = sizeof path - 2;
	long r = registered(guid, major, minor, lcid, path, &n);
	return r ? r : load(path, out);
}
W(long, QueryPathOfRegTypeLib, const void *guid, uint16_t major, uint16_t minor, DWORD lcid, wchar16 **out) {
	wchar16 path[1024] = {0};
	DWORD n = sizeof path - 2;
	long r = registered(guid, major, minor, lcid, path, &n);
	if (out) *out = r ? NULL : w_SysAllocStringLen(path, wlen(path));
	return r;
}
#define ORD(n, f) ALIAS_AS("oleaut32#" #n, w_##f)
ORD(161, LoadTypeLib) ORD(162, LoadRegTypeLib) ORD(163, RegisterTypeLib) ORD(164, QueryPathOfRegTypeLib) ORD(183, LoadTypeLibEx) ORD(186, UnRegisterTypeLib) ORD(442, RegisterTypeLibForUser) ORD(443, UnRegisterTypeLibForUser)
