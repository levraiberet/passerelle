// ole32 : appartements, classes (les notres, celles que le programme enregistre, les DLL du registre), allocateur,
// GUID et flux (IStream en memoire et sur fichier).
#include "com.h"
bool son_classe(const Guid *clsid, const void *iid, void **out, long *r);
#include <sys/random.h>
#include <time.h>

WINAPI long w_RegOpenKeyExW(HANDLE h, const wchar16 *sub, DWORD o, DWORD am, HANDLE *out);
WINAPI long w_RegQueryValueExW(HANDLE h, const wchar16 *n, DWORD *res, DWORD *type, void *data, DWORD *size);
WINAPI long w_RegCloseKey(HANDLE h);
WINAPI HANDLE w_LoadLibraryExW(const wchar16 *n, HANDLE f, DWORD flags);
WINAPI void *w_GetProcAddress(HANDLE h, const char *name);
WINAPI DWORD w_ExpandEnvironmentStringsW(const wchar16 *s, wchar16 *d, DWORD n);
#define HKCR ((HANDLE)(uintptr_t)(int32_t)0x80000000)

// --- appartements : on ne transporte aucun appel d'un fil a l'autre, seuls les comptes sont tenus -----------------------
static __thread int com_depth, com_model; // model : 2 appartement (STA), 0 multiple (MTA)
static _Atomic int mta_threads;
static long com_init(DWORD flags) {
	int model = flags & 2;
	if (com_depth) {
		if (model != com_model) return HR(0x80010106); // RPC_E_CHANGED_MODE
		com_depth++;
		return S_FALSE;
	}
	com_depth = 1;
	com_model = model;
	if (!model) mta_threads++;
	return S_OK;
}
static bool com_ready(void) { return com_depth || mta_threads > 0; }
W(long, CoInitialize, void *p) { return com_init(2); }
W(long, CoInitializeEx, void *p, DWORD flags) { return com_init(flags); }
W(long, OleInitialize, void *p) { return com_init(2); }
W(void, CoUninitialize, void) { if (com_depth && !--com_depth && !com_model) mta_threads--; }
W(void, OleUninitialize, void) { w_CoUninitialize(); }
W(long, CoInitializeSecurity, void *a, long b, void *c, void *d, DWORD e, DWORD f, void *g, DWORD h, void *i) { return S_OK; }
W(long, CoSetProxyBlanket, void *p, DWORD a, DWORD b, void *c, DWORD d, DWORD e, void *f, DWORD g) { return S_OK; }
W(long, CoGetApartmentType, int *type, int *qual) {
	if (!type || !qual) return E_INVALID;
	*type = *qual = 0;
	if (!com_ready()) return HR(0x800401f0);
	*type = com_depth && com_model ? 0 : 1; // STA, MTA
	if (!com_depth) *qual = 1;              // MTA implicite
	return S_OK;
}

// --- GUID ------------------------------------------------------------------------------------------------------------
void guid_text(const void *id, char *out) {
	const Guid *g = id;
	snprintf(out, 39, "{%08X-%04X-%04X-%02X%02X-%02X%02X%02X%02X%02X%02X}", g->a, g->b, g->c, g->d[0], g->d[1], g->d[2], g->d[3], g->d[4], g->d[5], g->d[6], g->d[7]);
}
static int hexv(int c) { return c >= '0' && c <= '9' ? c - '0' : (c | 32) >= 'a' && (c | 32) <= 'f' ? (c | 32) - 'a' + 10 : -1; }
bool guid_parse(const wchar16 *s, void *g) {
	static const uint8_t at[16] = {7, 5, 3, 1, 12, 10, 17, 15, 20, 22, 25, 27, 29, 31, 33, 35};
	if (!s || wlen(s) != 38 || s[0] != '{' || s[37] != '}' || s[9] != '-' || s[14] != '-' || s[19] != '-' || s[24] != '-') return false;
	uint8_t v[16];
	for (int i = 0; i < 16; i++) {
		int h = hexv(s[at[i]]), l = hexv(s[at[i] + 1]);
		if (h < 0 || l < 0) return false;
		v[i] = h << 4 | l;
	}
	memcpy(g, v, 16);
	return true;
}
W(int, StringFromGUID2, const void *g, wchar16 *out, int cch) {
	char t[40];
	if (!g || !out || cch < 39) return 0;
	guid_text(g, t);
	u8_to_u16(t, -1, out, 39);
	out[38] = 0;
	return 39;
}
W(long, StringFromCLSID, const void *g, wchar16 **out) {
	*out = heap_alloc(80, true);
	if (!*out) return E_MEMORY;
	w_StringFromGUID2(g, *out, 39);
	return S_OK;
}
ALIAS(StringFromIID, w_StringFromCLSID)
W(long, IIDFromString, const wchar16 *s, void *iid) {
	if (!iid) return E_INVALID;
	if (!s) { memset(iid, 0, 16); return S_OK; }
	return guid_parse(s, iid) ? S_OK : HR(wlen(s) == 38 ? 0x800401f4 : 0x80070057);
}
static long reg_text(const wchar16 *key, wchar16 *out, DWORD bytes) { // valeur par defaut d'une cle de HKCR
	HANDLE h;
	if (w_RegOpenKeyExW(HKCR, key, 0, 0x20019, &h)) return 2;
	DWORD type = 0, n = bytes - 2;
	memset(out, 0, bytes);
	long r = w_RegQueryValueExW(h, NULL, NULL, &type, out, &n);
	w_RegCloseKey(h);
	if (!r && type == 2) { wchar16 t[600]; DWORD k = w_ExpandEnvironmentStringsW(out, t, 600); if (k && k <= bytes / 2) memcpy(out, t, k * 2); }
	return r;
}
W(long, CLSIDFromProgID, const wchar16 *s, void *id) {
	if (!s || !id) return E_INVALID;
	memset(id, 0, 16);
	wchar16 key[300], val[64];
	size_t n = wlen(s);
	if (n && n < 250) {
		memcpy(key, s, n * 2);
		memcpy(key + n, u"\\CLSID", 14);
		if (!reg_text(key, val, sizeof val) && guid_parse(val, id)) return S_OK;
	}
	return HR(0x800401f3); // CO_E_CLASSSTRING
}
W(long, CLSIDFromString, const wchar16 *s, void *id) {
	if (!id) return E_INVALID;
	if (!s) { memset(id, 0, 16); return S_OK; }
	if (guid_parse(s, id)) return S_OK;
	if (*s != '{' && !w_CLSIDFromProgID(s, id)) return S_OK;
	return HR(0x800401f3);
}
static void class_key(const void *clsid, const char *tail, wchar16 *out) {
	char t[120], g[40];
	guid_text(clsid, g);
	snprintf(t, sizeof t, "CLSID\\%s\\%s", g, tail);
	u8_to_u16(t, -1, out, 120);
}
W(long, ProgIDFromCLSID, const void *clsid, wchar16 **out) {
	wchar16 key[120], val[260];
	*out = NULL;
	class_key(clsid, "ProgID", key);
	if (reg_text(key, val, sizeof val) || !*val) return HR(0x80040154);
	*out = heap_alloc(wlen(val) * 2 + 2, true);
	memcpy(*out, val, wlen(val) * 2);
	return S_OK;
}
W(long, CoCreateGuid, Guid *g) {
	if (!g) return E_INVALID;
	if (getrandom(g, 16, 0) != 16) return E_FAIL;
	g->c = (g->c & 0x0fff) | 0x4000; // version 4
	g->d[0] = (g->d[0] & 0x3f) | 0x80;
	return S_OK;
}
W(long, UuidCreate, Guid *g) { return w_CoCreateGuid(g) ? 1 : 0; }
W(long, UuidCreateSequential, Guid *g) { w_CoCreateGuid(g); return 1824; } // RPC_S_UUID_LOCAL_ONLY
W(long, UuidCreateNil, Guid *g) { memset(g, 0, 16); return 0; }
W(long, UuidToStringW, const Guid *g, wchar16 **out) {
	char t[40];
	guid_text(g, t);
	t[37] = 0;
	for (char *c = t; *c; c++) if (*c >= 'A' && *c <= 'F') *c += 32;
	*out = heap_alloc(74, true);
	u8_to_u16(t + 1, -1, *out, 37);
	return 0;
}
W(long, UuidToStringA, const Guid *g, char **out) {
	char t[40];
	guid_text(g, t);
	t[37] = 0;
	for (char *c = t; *c; c++) if (*c >= 'A' && *c <= 'F') *c += 32;
	*out = heap_alloc(37, true);
	memcpy(*out, t + 1, 37);
	return 0;
}
W(long, UuidFromStringW, const wchar16 *s, Guid *g) {
	wchar16 t[39] = {'{'};
	if (!s) { memset(g, 0, 16); return 0; }
	if (wlen(s) != 36) return 1705;
	memcpy(t + 1, s, 72);
	t[37] = '}';
	return guid_parse(t, g) ? 0 : 1705; // RPC_S_INVALID_STRING_UUID
}
W(long, RpcStringFreeW, wchar16 **s) { if (s) { heap_free(*s); *s = NULL; } return 0; }
ALIAS(RpcStringFreeA, w_RpcStringFreeW)

// --- IMalloc : le tas du processus ---------------------------------------------------------------------------------
static WINAPI long m_query(void *t, const void *iid, void **o) {
	if (!guid_ole(iid, 0) && !guid_ole(iid, 2)) { *o = NULL; return E_NOINTERFACE; }
	*o = t;
	return S_OK;
}
static WINAPI uint32_t m_ref(void *t) { return 1; }
static WINAPI void *m_alloc(void *t, size_t n) { return heap_alloc(n, false); }
static WINAPI void *m_realloc(void *t, void *p, size_t n) { if (p && !n) { heap_free(p); return NULL; } return heap_realloc(p, n, false); }
static WINAPI void m_free(void *t, void *p) { heap_free(p); }
static WINAPI size_t m_size(void *t, void *p) { return p ? heap_size(p) : (size_t)-1; }
static WINAPI int m_did(void *t, void *p) { return p ? 1 : -1; }
static WINAPI void m_min(void *t) {}
static void *const malloc_table[] = {(void *)m_query, (void *)m_ref, (void *)m_ref, (void *)m_alloc, (void *)m_realloc, (void *)m_free, (void *)m_size, (void *)m_did, (void *)m_min};
static void *const *malloc_object = malloc_table;
W(long, CoGetMalloc, DWORD ctx, void **out) { if (ctx != 1 || !out) return E_INVALID; *out = (void *)&malloc_object; return S_OK; }
W(long, SHGetMalloc, void **out) { *out = (void *)&malloc_object; return S_OK; }
W(void *, SHAlloc, size_t n) { return heap_alloc(n, false); }
W(void, SHFree, void *p) { heap_free(p); }

// --- classes -------------------------------------------------------------------------------------------------------
// Les classes que le programme enregistre lui-meme (CoRegisterClassObject).
static struct { Guid clsid; void *factory; DWORD cookie; } reg[64];
static DWORD cookies;
static pthread_mutex_t rl = PTHREAD_MUTEX_INITIALIZER;
W(long, CoRegisterClassObject, const Guid *clsid, void *factory, DWORD ctx, DWORD flags, DWORD *cookie) {
	if (!clsid || !factory || !cookie) return E_INVALID;
	long r = E_MEMORY;
	pthread_mutex_lock(&rl);
	for (int i = 0; i < 64; i++) if (!reg[i].factory) {
		reg[i].clsid = *clsid; reg[i].factory = factory; *cookie = reg[i].cookie = ++cookies;
		unk_addref(factory);
		r = S_OK;
		break;
	}
	pthread_mutex_unlock(&rl);
	return r;
}
W(long, CoRevokeClassObject, DWORD cookie) {
	void *f = NULL;
	pthread_mutex_lock(&rl);
	for (int i = 0; i < 64; i++) if (reg[i].factory && reg[i].cookie == cookie) { f = reg[i].factory; reg[i].factory = NULL; break; }
	pthread_mutex_unlock(&rl);
	if (!f) return E_INVALID;
	unk_release(f);
	return S_OK;
}
static long builtin_create(const Guid *clsid, const void *iid, void **out) {
	long r;
	if (wic_create(clsid, iid, out, &r)) return r;
	if (son_classe(clsid, iid, out, &r)) return r; // son.c : DirectSound, XAudio2, WASAPI, DirectInput
	return shellcom_create(clsid, iid, out);
}
// Fabrique pour nos propres classes.
typedef struct { const void *const *v; _Atomic int refs; Guid clsid; } Factory;
static WINAPI long f_query(Factory *f, const void *iid, void **out) {
	if (!guid_ole(iid, 0) && !guid_ole(iid, 1)) { *out = NULL; return E_NOINTERFACE; }
	f->refs++;
	*out = f;
	return S_OK;
}
static WINAPI uint32_t f_addref(Factory *f) { return ++f->refs; }
static WINAPI uint32_t f_release(Factory *f) { int r = --f->refs; if (!r) free(f); return r; }
static WINAPI long f_create(Factory *f, void *outer, const void *iid, void **out) {
	*out = NULL;
	return outer ? HR(0x80040110) : builtin_create(&f->clsid, iid, out); // CLASS_E_NOAGGREGATION
}
static WINAPI long f_lock(Factory *f, BOOL lock) { return S_OK; }
static const void *const factory_v[] = {(void *)f_query, (void *)f_addref, (void *)f_release, (void *)f_create, (void *)f_lock};
// Serveur en processus inscrit au registre : charger la DLL et lui demander sa fabrique.
static long dll_class(const Guid *clsid, const void *iid, void **out) {
	wchar16 key[120], path[600];
	class_key(clsid, "InprocServer32", key);
	if (reg_text(key, path, sizeof path) || !*path) return HR(0x80040154); // REGDB_E_CLASSNOTREG
	wchar16 *p = path;
	if (*p == '"') { p++; wchar16 *e = p; while (*e && *e != '"') e++; *e = 0; }
	HANDLE m = w_LoadLibraryExW(p, NULL, 8);
	if (!m) return HR(0x8007007e);
	long (WINAPI *get)(const void *, const void *, void **) = w_GetProcAddress(m, "DllGetClassObject");
	return get ? get(clsid, iid, out) : HR(0x800401f9); // CO_E_ERRORINDLL
}
W(long, CoGetClassObject, const Guid *clsid, DWORD ctx, void *server, const void *iid, void **out) {
	if (!out || !clsid || !iid) return E_POINTER;
	*out = NULL;
	if (!com_ready()) return HR(0x800401f0); // CO_E_NOTINITIALIZED
	void *f = NULL;
	pthread_mutex_lock(&rl);
	for (int i = 0; i < 64 && !f; i++) if (reg[i].factory && guid_eq(&reg[i].clsid, clsid)) f = reg[i].factory;
	pthread_mutex_unlock(&rl);
	if (f) return VT(f, 0, long, void *, const void *, void **)(f, iid, out);
	long r = dll_class(clsid, iid, out);
	if (r != HR(0x80040154)) return r;
	void *probe = NULL; // une de nos classes ? on la fabrique une fois pour le savoir
	Guid unknown = {0, 0, 0, {0xc0, 0, 0, 0, 0, 0, 0, 0x46}};
	if (builtin_create(clsid, &unknown, &probe)) return r;
	unk_release(probe);
	Factory *o = calloc(1, sizeof *o);
	o->v = factory_v; o->refs = 1; o->clsid = *clsid;
	long q = f_query(o, iid, out);
	f_release(o);
	return q;
}
W(long, CoCreateInstance, const Guid *clsid, void *outer, DWORD ctx, const void *iid, void **out) {
	if (!out) return E_POINTER;
	*out = NULL;
	if (!clsid || !iid) return E_INVALID;
	if (!com_ready()) return HR(0x800401f0);
	bool custom = false;
	pthread_mutex_lock(&rl);
	for (int i = 0; i < 64; i++) if (reg[i].factory && guid_eq(&reg[i].clsid, clsid)) custom = true;
	pthread_mutex_unlock(&rl);
	long r = HR(0x80040154);
	if (!custom && !outer) r = builtin_create(clsid, iid, out);
	if (r == HR(0x80040154)) {
		void *f = NULL;
		Guid factory = {1, 0, 0, {0xc0, 0, 0, 0, 0, 0, 0, 0x46}};
		r = w_CoGetClassObject(clsid, ctx, NULL, &factory, &f);
		if (!r) {
			r = VT(f, 3, long, void *, void *, const void *, void **)(f, outer, iid, out);
			unk_release(f);
		}
	}
	if (r && getenv("PASSERELLE_DEBUG")) { char t[40]; guid_text(clsid, t); fprintf(stderr, "CoCreateInstance %s : %08x\n", t, (unsigned)r); }
	return r;
}
typedef struct { const void *iid; void *itf; long hr; } MultiQi;
W(long, CoCreateInstanceEx, const Guid *clsid, void *outer, DWORD ctx, void *server, DWORD n, MultiQi *q) {
	if (!n || !q) return E_INVALID;
	void *u = NULL;
	Guid unknown = {0, 0, 0, {0xc0, 0, 0, 0, 0, 0, 0, 0x46}};
	long r = w_CoCreateInstance(clsid, outer, ctx, &unknown, &u);
	DWORD got = 0;
	for (DWORD i = 0; i < n; i++) {
		q[i].itf = NULL;
		q[i].hr = r ? r : VT(u, 0, long, void *, const void *, void **)(u, q[i].iid, &q[i].itf);
		got += !q[i].hr;
	}
	unk_release(u);
	return r ? r : got == n ? S_OK : got ? HR(0x00080012) : E_NOINTERFACE;
}
W(long, CoDisconnectObject, void *o, DWORD r) { return S_OK; }
W(long, CoLockObjectExternal, void *o, BOOL lock, BOOL last) { if (lock) unk_addref(o); else unk_release(o); return S_OK; }
W(void, CoFreeUnusedLibraries, void) {}
W(void, CoFreeUnusedLibrariesEx, DWORD a, DWORD b) {}
W(long, GetActiveObject, const void *clsid, void *r, void **out) { *out = NULL; return HR(0x800401e3); }
// Passage d'une interface d'un fil a l'autre : tout est dans le meme espace, le pointeur suffit.
W(long, CoMarshalInterThreadInterfaceInStream, const void *iid, void *unk, void **stream) {
	if (!unk || !stream) return E_INVALID;
	*stream = stream_memory(&unk, sizeof unk);
	if (!*stream) return E_MEMORY;
	unk_addref(unk);
	return S_OK;
}
W(long, CoGetInterfaceAndReleaseStream, void *stream, const void *iid, void **out) {
	if (!stream || !out) return E_INVALID;
	void *u = NULL;
	uint32_t n = 0;
	VT(stream, 3, long, void *, void *, uint32_t, uint32_t *)(stream, &u, sizeof u, &n);
	unk_release(stream);
	if (n != sizeof u || !u) return E_INVALID;
	long r = VT(u, 0, long, void *, const void *, void **)(u, iid, out);
	unk_release(u);
	return r;
}

// --- IStream : bloc de memoire globale (HGLOBAL) ou fichier ----------------------------------------------------------
// En memoire : le bloc est un bloc du tas, que GlobalLock rend tel quel ; plusieurs curseurs (Clone) le partagent.
typedef struct { uint8_t *data; size_t size; _Atomic int refs; bool own; } Blob;
typedef struct { const void *const *v; _Atomic int refs; Blob *b; int fd; uint64_t at; DWORD mode; wchar16 *name; } Strm;
static const void *const stream_v[];
static Strm *stream_new(Blob *b, int fd, DWORD mode) {
	Strm *s = calloc(1, sizeof *s);
	if (!s) return NULL;
	s->v = stream_v; s->refs = 1; s->b = b; s->fd = fd; s->mode = mode;
	return s;
}
static bool blob_resize(Blob *b, size_t n) {
	if (n > 1u << 30) return false;
	uint8_t *d = heap_realloc(b->data, n, true);
	if (!d) return false;
	b->data = d; b->size = n;
	return true;
}
static uint64_t stream_size(Strm *s) {
	struct stat st;
	return s->b ? s->b->size : fstat(s->fd, &st) ? 0 : (uint64_t)st.st_size;
}
void *stream_memory(const void *d, size_t n) {
	Blob *b = calloc(1, sizeof *b);
	if (!b) return NULL;
	b->data = heap_alloc(n, true); b->size = n; b->refs = 1; b->own = true;
	if (!b->data) { free(b); return NULL; }
	if (d) memcpy(b->data, d, n);
	return stream_new(b, -1, 2);
}
static WINAPI long s_query(Strm *s, const void *iid, void **out) {
	if (!guid_ole(iid, 0) && !guid_ole(iid, 0x0c) && !guid_eq(iid, &(Guid){0x0c733a30, 0x2a1c, 0x11ce, {0xad, 0xe5, 0, 0xaa, 0, 0x44, 0x77, 0x3d}})) { *out = NULL; return E_NOINTERFACE; }
	s->refs++;
	*out = s;
	return S_OK;
}
static WINAPI uint32_t s_addref(Strm *s) { return ++s->refs; }
static WINAPI uint32_t s_release(Strm *s) {
	int r = --s->refs;
	if (r) return r;
	if (s->b && !--s->b->refs) { if (s->b->own) heap_free(s->b->data); free(s->b); }
	if (s->fd >= 0) close(s->fd);
	free(s->name);
	free(s);
	return 0;
}
static WINAPI long s_read(Strm *s, void *p, uint32_t n, uint32_t *got) {
	ssize_t k = 0;
	if (s->b) {
		k = s->at < s->b->size ? (s->b->size - s->at < n ? s->b->size - s->at : n) : 0;
		if (k) memcpy(p, s->b->data + s->at, k);
	} else {
		ssize_t r;
		while ((size_t)k < n && (r = pread(s->fd, (char *)p + k, n - k, s->at + k)) > 0) k += r;
	}
	s->at += k;
	if (got) *got = k;
	return s->b || (uint32_t)k == n ? S_OK : S_FALSE; // en memoire, Windows rend S_OK meme a la fin
}
static WINAPI long s_write(Strm *s, const void *p, uint32_t n, uint32_t *wrote) {
	if (wrote) *wrote = 0;
	if (!(s->mode & 3)) return HR(0x80030005); // STG_E_ACCESSDENIED
	if (!n) return S_OK;
	if (s->b) {
		if (s->at + n > s->b->size && !blob_resize(s->b, s->at + n)) return HR(0x80030070);
		memcpy(s->b->data + s->at, p, n);
	} else if (pwrite(s->fd, p, n, s->at) != (ssize_t)n) return HR(0x80030070);
	s->at += n;
	if (wrote) *wrote = n;
	return S_OK;
}
static WINAPI long s_seek(Strm *s, int64_t off, DWORD from, uint64_t *pos) {
	int64_t base = from == 0 ? 0 : from == 1 ? (int64_t)s->at : from == 2 ? (int64_t)stream_size(s) : -1;
	if (base < 0) return HR(0x80030001); // STG_E_INVALIDFUNCTION
	if (from ? base + off < 0 : off < 0) return HR(0x80030019); // STG_E_SEEKERROR
	s->at = base + off;
	if (pos) *pos = s->at;
	return S_OK;
}
static WINAPI long s_setsize(Strm *s, uint64_t n) {
	if (!(s->mode & 3)) return HR(0x80030005);
	if (s->b) return n <= 1u << 30 && blob_resize(s->b, n) ? S_OK : HR(0x80030070);
	return ftruncate(s->fd, n) ? HR(0x80030070) : S_OK;
}
static WINAPI long s_copyto(Strm *s, void *to, uint64_t n, uint64_t *in, uint64_t *out) {
	uint64_t r = 0, w = 0;
	uint8_t buf[32768];
	long hr = S_OK;
	if (!to) return HR(0x80030009);
	while (r < n && !hr) {
		uint32_t k = n - r < sizeof buf ? n - r : sizeof buf, got = 0, put = 0;
		s_read(s, buf, k, &got);
		if (!got) break;
		r += got;
		hr = VT(to, 4, long, void *, const void *, uint32_t, uint32_t *)(to, buf, got, &put);
		w += put;
	}
	if (in) *in = r;
	if (out) *out = w;
	return hr;
}
static WINAPI long s_commit(Strm *s, DWORD f) { return S_OK; }
static WINAPI long s_revert(Strm *s) { return S_OK; }
static WINAPI long s_region(Strm *s, uint64_t at, uint64_t n, DWORD type) { return HR(0x80030001); }
typedef struct { wchar16 *name; uint32_t type; win_u64 size; uint32_t times[6], mode, locks; Guid clsid; uint32_t bits, res; } StatStg;
static WINAPI long s_stat(Strm *s, StatStg *st, DWORD flags) {
	if (!st) return HR(0x80030009);
	memset(st, 0, sizeof *st);
	st->type = 2; // STGTY_STREAM
	st->size = stream_size(s);
	st->mode = s->mode;
	struct stat f;
	if (s->fd >= 0 && !fstat(s->fd, &f)) {
		uint64_t m = filetime_of(f.st_mtim.tv_sec, f.st_mtim.tv_nsec), a = filetime_of(f.st_atim.tv_sec, f.st_atim.tv_nsec);
		memcpy(st->times, &m, 8); memcpy(st->times + 2, &m, 8); memcpy(st->times + 4, &a, 8);
	}
	if (!(flags & 1) && s->name) { st->name = heap_alloc(wlen(s->name) * 2 + 2, true); memcpy(st->name, s->name, wlen(s->name) * 2); }
	return S_OK;
}
static WINAPI long s_clone(Strm *s, void **out) {
	Strm *c = stream_new(s->b, s->fd >= 0 ? fcntl(s->fd, F_DUPFD_CLOEXEC, 3) : -1, s->mode);
	*out = c;
	if (!c) return E_MEMORY;
	if (s->b) s->b->refs++;
	c->at = s->at;
	return S_OK;
}
static const void *const stream_v[] = {(void *)s_query, (void *)s_addref, (void *)s_release, (void *)s_read, (void *)s_write, (void *)s_seek, (void *)s_setsize,
	(void *)s_copyto, (void *)s_commit, (void *)s_revert, (void *)s_region, (void *)s_region, (void *)s_stat, (void *)s_clone};
W(long, CreateStreamOnHGlobal, void *mem, BOOL del, void **out) {
	if (!out) return E_INVALID;
	*out = NULL;
	Blob *b = calloc(1, sizeof *b);
	b->data = mem ? mem : heap_alloc(0, true);
	b->size = mem ? heap_size(mem) : 0;
	b->refs = 1; b->own = del;
	if (!b->data || b->size == (size_t)-1) { free(b); return E_INVALID; }
	*out = stream_new(b, -1, 2);
	return *out ? S_OK : E_MEMORY;
}
W(long, GetHGlobalFromStream, void *s, void **mem) {
	Strm *t = s;
	if (!t || !mem || t->v != stream_v || !t->b) return E_INVALID;
	*mem = t->b->data;
	return S_OK;
}
static long stream_file(const wchar16 *file, DWORD mode, DWORD attrs, BOOL create, void **out) {
	if (!file || !out) return E_INVALID;
	*out = NULL;
	char path[4096];
	w2lin(file, path, sizeof path);
	int acc = mode & 3, flags = acc == 0 ? O_RDONLY : acc == 1 ? O_WRONLY : O_RDWR;
	if (mode & 0x1000) flags |= O_CREAT | O_TRUNC; // STGM_CREATE
	else if (create) flags |= O_CREAT | O_EXCL;
	int fd = open(path, flags | O_CLOEXEC, 0644);
	if (fd < 0) return HR_WIN32(errno == ENOENT ? 2 : errno == EEXIST ? 80 : errno == ENOTDIR ? 3 : 5);
	struct stat st;
	if (fstat(fd, &st) || S_ISDIR(st.st_mode)) { close(fd); return E_ACCESS; }
	Strm *s = stream_new(NULL, fd, mode);
	const char *base = strrchr(path, '/');
	s->name = u16dup(base ? base + 1 : path);
	*out = s;
	return S_OK;
}
W(long, SHCreateStreamOnFileEx, const wchar16 *file, DWORD mode, DWORD attrs, BOOL create, void *tpl, void **out) { return stream_file(file, mode, attrs, create, out); }
W(long, SHCreateStreamOnFileW, const wchar16 *file, DWORD mode, void **out) { return stream_file(file, mode, 0, 0, out); }
W(long, SHCreateStreamOnFileA, const char *file, DWORD mode, void **out) { wchar16 *w = file ? u16dup(file) : NULL; long r = stream_file(w, mode, 0, 0, out); free(w); return r; }
W(long, IStream_Size, void *s, uint64_t *size) { StatStg st; long r = VT(s, 12, long, void *, StatStg *, DWORD)(s, &st, 1); if (!r) *size = st.size; return r; }
W(long, IStream_Reset, void *s) { return VT(s, 5, long, void *, int64_t, DWORD, uint64_t *)(s, 0, 0, NULL); }
W(long, IStream_Read, void *s, void *p, uint32_t n) { uint32_t got = 0; long r = VT(s, 3, long, void *, void *, uint32_t, uint32_t *)(s, p, n, &got); return r >= 0 && got != n ? E_FAIL : r; }
W(long, IStream_Write, void *s, const void *p, uint32_t n) { uint32_t got = 0; long r = VT(s, 4, long, void *, const void *, uint32_t, uint32_t *)(s, p, n, &got); return r >= 0 && got != n ? E_FAIL : r; }

ALIAS_AS("shlwapi#184", w_IStream_Read)
ALIAS_AS("shlwapi#212", w_IStream_Write)
ALIAS_AS("shlwapi#213", w_IStream_Reset)
ALIAS_AS("shlwapi#214", w_IStream_Size)
// --- PROPVARIANT : memes types que VARIANT, plus les chaines allouees par le systeme ---------------------------------
typedef struct { uint16_t vt, r1, r2, r3; union { void *p; wchar16 *bstr; uint64_t v; struct { uint32_t n; void *data; } blob; } u; } PropVariant;
WINAPI void w_SysFreeString(wchar16 *b);
WINAPI wchar16 *w_SysAllocStringByteLen(const char *s, uint32_t n);
WINAPI uint32_t w_SysStringByteLen(const wchar16 *b);
W(long, PropVariantClear, PropVariant *v) {
	if (!v) return S_OK;
	if (v->vt == 8) w_SysFreeString(v->u.bstr);
	else if (v->vt == 30 || v->vt == 31 || v->vt == 72) heap_free(v->u.p); // LPSTR, LPWSTR, CLSID
	else if (v->vt == 65) heap_free(v->u.blob.data);
	else if (v->vt == 13 || v->vt == 9 || v->vt == 66) unk_release(v->u.p);
	memset(v, 0, sizeof *v);
	return S_OK;
}
static void *dup_mem(const void *p, size_t n) { void *d = p ? heap_alloc(n, false) : NULL; if (d) memcpy(d, p, n); return d; }
W(long, PropVariantCopy, PropVariant *d, const PropVariant *s) {
	*d = *s;
	if (s->vt == 8 && s->u.bstr) d->u.bstr = w_SysAllocStringByteLen((const char *)s->u.bstr, w_SysStringByteLen(s->u.bstr));
	else if (s->vt == 30 && s->u.p) d->u.p = dup_mem(s->u.p, strlen(s->u.p) + 1);
	else if (s->vt == 31 && s->u.p) d->u.p = dup_mem(s->u.p, wlen(s->u.p) * 2 + 2);
	else if (s->vt == 72) d->u.p = dup_mem(s->u.p, 16);
	else if (s->vt == 65) d->u.blob.data = dup_mem(s->u.blob.data, s->u.blob.n);
	else if (s->vt == 13 || s->vt == 9 || s->vt == 66) unk_addref(s->u.p);
	return S_OK;
}
W(long, FreePropVariantArray, DWORD n, PropVariant *v) { for (DWORD i = 0; v && i < n; i++) w_PropVariantClear(v + i); return S_OK; }
W(BOOL, IsEqualGUID, const void *a, const void *b) { return !memcmp(a, b, 16); }
