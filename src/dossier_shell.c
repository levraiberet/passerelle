// shell32 : IShellFolder et IEnumIDList de base. Un PIDL est ici le chemin lui-meme (complet, ou un nom dans le dossier) :
// un programme qui lit les octets d'un ITEMIDLIST ne s'y retrouvera pas.
#include "com.h"
#include "wnd.h"
#include <dirent.h>

#define DESKTOP "C:\\Users\\beret\\Desktop"
WINAPI int w_CompareStringW(DWORD loc, DWORD f, const wchar16 *a, int na, const wchar16 *b, int nb);
typedef struct { const void *const *v; _Atomic int refs; char *path; } Folder;
typedef struct { const void *const *v; _Atomic int refs; wchar16 **item; uint32_t n, at; } List;
typedef struct { uint32_t type; union { wchar16 *w; char c[260]; } u; } StrRet;
static const void *const folder_v[], *const list_v[];
static const Guid IID_Folder = {0x000214e6, 0, 0, {0xc0, 0, 0, 0, 0, 0, 0, 0x46}};
static wchar16 *pidl_of(const char *s) {
	int n = u8_to_u16(s, -1, NULL, 0) + 1;
	wchar16 *w = heap_alloc(n * 2, true);
	u8_to_u16(s, -1, w, n);
	return w;
}
static bool absolute(const char *p) { return (p[0] && p[1] == ':') || (p[0] == '\\' && p[1] == '\\'); }
static void full(const Folder *f, const wchar16 *id, char *out, size_t n) {
	char *s = u8dup(id);
	if (absolute(s)) snprintf(out, n, "%s", s);
	else snprintf(out, n, "%s%s%s", f->path, *f->path && f->path[strlen(f->path) - 1] == '\\' ? "" : "\\", s);
	free(s);
}
static bool info(const char *win, struct stat *st) {
	wchar16 *w = u16dup(win);
	char lin[4096];
	w2lin(w, lin, sizeof lin);
	free(w);
	return !stat(lin, st);
}
static const char *leaf(const char *p) { const char *b = strrchr(p, '\\'); return b && b[1] ? b + 1 : p; }
static uint32_t attributes(const char *win) {
	struct stat st;
	if (!info(win, &st)) return 0;
	return 0x40000000 | 0x1 | 0x2 | 0x4 | 0x10 | 0x20 | (S_ISDIR(st.st_mode) ? 0x20000000 | 0x10000000 : 0x00400000);
}
static Folder *folder_new(const char *path) {
	Folder *f = calloc(1, sizeof *f);
	f->v = folder_v; f->refs = 1; f->path = strdup(path);
	return f;
}
static WINAPI long f_query(Folder *f, const void *iid, void **out) {
	if (!guid_ole(iid, 0) && !guid_eq(iid, &IID_Folder)) { *out = NULL; return E_NOINTERFACE; }
	f->refs++;
	*out = f;
	return S_OK;
}
static WINAPI uint32_t f_addref(Folder *f) { return ++f->refs; }
static WINAPI uint32_t f_release(Folder *f) { int r = --f->refs; if (!r) { free(f->path); free(f); } return r; }
static WINAPI long f_parse(Folder *f, HWND h, void *bc, const wchar16 *name, DWORD *eaten, wchar16 **id, DWORD *attrs) {
	if (!name || !id) return E_INVALID;
	*id = NULL;
	char p[4096];
	struct stat st;
	full(f, name, p, sizeof p);
	size_t n = strlen(p);
	if (n > 3 && p[n - 1] == '\\') p[n - 1] = 0;
	if (!info(p, &st)) return HR(0x80070002);
	if (eaten) *eaten = wlen(name);
	if (attrs) *attrs &= attributes(p);
	*id = pidl_of(p);
	return S_OK;
}
static WINAPI long l_query(List *l, const void *iid, void **out) {
	if (!guid_ole(iid, 0) && !guid_ole(iid, 0x000214f2)) { *out = NULL; return E_NOINTERFACE; }
	l->refs++;
	*out = l;
	return S_OK;
}
static WINAPI uint32_t l_addref(List *l) { return ++l->refs; }
static WINAPI uint32_t l_release(List *l) {
	int r = --l->refs;
	if (!r) { for (uint32_t i = 0; i < l->n; i++) heap_free(l->item[i]); free(l->item); free(l); }
	return r;
}
static WINAPI long l_next(List *l, DWORD n, wchar16 **out, DWORD *got) {
	DWORD k = 0;
	for (; k < n && l->at < l->n; k++, l->at++) {
		size_t len = (wlen(l->item[l->at]) + 1) * 2;
		out[k] = heap_alloc(len, false);
		memcpy(out[k], l->item[l->at], len);
	}
	if (got) *got = k;
	return k == n ? S_OK : S_FALSE;
}
static WINAPI long l_skip(List *l, DWORD n) { l->at = n > l->n - l->at ? l->n : l->at + n; return S_OK; }
static WINAPI long l_reset(List *l) { l->at = 0; return S_OK; }
static WINAPI long l_clone(List *l, void **out) { *out = NULL; return E_NOTIMPL; }
static const void *const list_v[] = {(void *)l_query, (void *)l_addref, (void *)l_release, (void *)l_next, (void *)l_skip, (void *)l_reset, (void *)l_clone};
static WINAPI long f_enum(Folder *f, HWND h, DWORD flags, List **out) {
	if (!out) return E_INVALID;
	*out = NULL;
	wchar16 *w = u16dup(f->path);
	char lin[4096];
	w2lin(w, lin, sizeof lin);
	free(w);
	DIR *d = opendir(lin);
	if (!d) return HR(0x80070002);
	List *l = calloc(1, sizeof *l);
	l->v = list_v; l->refs = 1;
	uint32_t room = 0;
	for (struct dirent *e; (e = readdir(d));) {
		if (e->d_name[0] == '.') continue;
		char sub[4400];
		struct stat st;
		snprintf(sub, sizeof sub, "%s/%s", lin, e->d_name);
		if (stat(sub, &st) || !(flags & (S_ISDIR(st.st_mode) ? 0x20 : 0x40))) continue; // SHCONTF_FOLDERS, NONFOLDERS
		if (l->n == room) l->item = realloc(l->item, (room = room * 2 + 32) * sizeof *l->item);
		l->item[l->n++] = pidl_of(e->d_name);
	}
	closedir(d);
	*out = l;
	return S_OK;
}
static WINAPI long f_bind(Folder *f, const wchar16 *id, void *bc, const void *iid, void **out) {
	if (!out) return E_INVALID;
	*out = NULL;
	if (!id) return E_INVALID;
	char p[4096];
	struct stat st;
	full(f, id, p, sizeof p);
	if (!info(p, &st) || !S_ISDIR(st.st_mode)) return HR(0x80070002);
	Folder *s = folder_new(p);
	long r = f_query(s, iid, out);
	f_release(s);
	return r;
}
static WINAPI long f_compare(Folder *f, LPARAM how, const wchar16 *a, const wchar16 *b) {
	int r = w_CompareStringW(0x400, 1, a, -1, b, -1) - 2;
	return (uint16_t)(int16_t)r; // le resultat est dans le code
}
static WINAPI long f_view(Folder *f, HWND h, const void *iid, void **out) { if (out) *out = NULL; return E_NOINTERFACE; }
static WINAPI long f_attrs(Folder *f, DWORD n, const wchar16 *const *ids, DWORD *inout) {
	if (!inout) return E_INVALID;
	uint32_t a = 0xffffffff;
	for (DWORD i = 0; i < n; i++) { char p[4096]; full(f, ids[i], p, sizeof p); a &= attributes(p); }
	*inout = n ? a : 0;
	return S_OK;
}
static WINAPI long f_ui(Folder *f, HWND h, DWORD n, const wchar16 *const *ids, const void *iid, DWORD *r, void **out) { if (out) *out = NULL; return E_NOINTERFACE; }
static WINAPI long f_name(Folder *f, const wchar16 *id, DWORD flags, StrRet *out) {
	if (!id || !out) return E_INVALID;
	char p[4096];
	full(f, id, p, sizeof p);
	const char *s = flags & 0x8000 && !(flags & 1 && flags & 0x4000) ? p : leaf(p); // FORPARSING : chemin complet
	out->type = 0; // STRRET_WSTR
	out->u.w = pidl_of(s);
	return S_OK;
}
static WINAPI long f_setname(Folder *f, HWND h, const wchar16 *id, const wchar16 *name, DWORD flags, wchar16 **out) { if (out) *out = NULL; return E_NOTIMPL; }
static const void *const folder_v[] = {(void *)f_query, (void *)f_addref, (void *)f_release, (void *)f_parse, (void *)f_enum, (void *)f_bind, (void *)f_bind, (void *)f_compare,
	(void *)f_view, (void *)f_attrs, (void *)f_ui, (void *)f_name, (void *)f_setname};
W(long, SHGetDesktopFolder, void **out) { if (!out) return E_INVALID; *out = folder_new(DESKTOP); return S_OK; }
W(long, SHParseDisplayName, const wchar16 *name, void *bc, wchar16 **id, DWORD in, DWORD *attrs) {
	Folder d = {.path = DESKTOP};
	if (attrs) *attrs = in;
	return f_parse(&d, 0, bc, name, NULL, id, attrs);
}
W(long, SHBindToParent, const wchar16 *id, const void *iid, void **out, const wchar16 **last) {
	if (!id || !out) return E_INVALID;
	size_t n = wlen(id);
	while (n && id[n - 1] != '\\') n--;
	char *p = u8dup(id);
	char *b = strrchr(p, '\\');
	if (b) b[b - p == 2 ? 1 : 0] = 0;
	Folder *f = folder_new(b ? p : DESKTOP);
	free(p);
	long r = f_query(f, iid, out);
	f_release(f);
	if (last) *last = id + n;
	return r;
}
W(void, ILFree, void *id) { heap_free(id); }
W(wchar16 *, ILClone, const wchar16 *id) { if (!id) return NULL; size_t n = (wlen(id) + 1) * 2; return memcpy(heap_alloc(n, false), id, n); }
W(wchar16 *, ILCombine, const wchar16 *a, const wchar16 *b) {
	if (!b || !a) return w_ILClone(a ? a : b);
	Folder f = {.path = u8dup(a)};
	char p[4096];
	full(&f, b, p, sizeof p);
	free(f.path);
	return pidl_of(p);
}
W(wchar16 *, ILCreateFromPathW, const wchar16 *path) {
	if (!path) return NULL;
	return w_ILClone(path);
}
W(BOOL, ILRemoveLastID, wchar16 *id) {
	if (!id || !*id) return 0;
	size_t n = wlen(id);
	while (n && id[n - 1] != '\\') n--;
	id[n > 3 ? n - 1 : n] = 0;
	return 1;
}
W(wchar16 *, ILFindLastID, wchar16 *id) { if (!id) return NULL; size_t n = wlen(id); while (n && id[n - 1] != '\\') n--; return id + n; }
ALIAS_AS("shell32#155", w_ILFree) // les programmes les importent aussi par numero
ALIAS_AS("shell32#18", w_ILClone)
ALIAS_AS("shell32#25", w_ILCombine)
ALIAS_AS("shell32#16", w_ILFindLastID)
ALIAS_AS("shell32#17", w_ILRemoveLastID)
ALIAS_AS("shell32#190", w_ILCreateFromPathW)
// STRRET vers une chaine.
W(long, StrRetToBufW, StrRet *s, const void *id, wchar16 *out, unsigned n) {
	if (!s || !out || !n) return E_INVALID;
	if (s->type) { u8_to_u16(s->type == 2 ? s->u.c : "", -1, out, n); return S_OK; }
	unsigned i = 0;
	for (; s->u.w && s->u.w[i] && i < n - 1; i++) out[i] = s->u.w[i];
	out[i] = 0;
	heap_free(s->u.w);
	s->u.w = NULL;
	return S_OK;
}
W(long, StrRetToStrW, StrRet *s, const void *id, wchar16 **out) {
	if (!s || !out) return E_INVALID;
	if (s->type) { *out = pidl_of(s->type == 2 ? s->u.c : ""); return S_OK; }
	*out = s->u.w;
	s->u.w = NULL;
	return S_OK;
}
