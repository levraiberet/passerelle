// Classes COM du shell : raccourcis (IShellLink), elements (IShellItem), boites Ouvrir, Enregistrer et dossier
// (IFileDialog, sur les boites de dialogues.c) et la barre des taches (ITaskbarList3, sans effet).
#include "com.h"
#include "wnd.h"

// --- raccourcis (ShellLink) : Le fichier .lnk est a nous, en texte :
// "BERETLNK" puis cible=, arguments=, dossier=, icone=, description= (chemins Windows, UTF-8).
typedef struct { const void *const *link, *const *file, *const *props, *const *ansi; _Atomic int refs; int icon_index, show; wchar16 *s[5]; } Link;
enum { L_PATH, L_ARGS, L_DIR, L_ICON, L_DESC };
static const char *const lnk_keys[] = {"cible", "arguments", "dossier", "icone", "description"};
static long link_query(Link *l, const void *iid, void **out) {
	*out = guid_ole(iid, 0) || guid_ole(iid, 0x000214f9) ? (void *)&l->link : guid_ole(iid, 0x000214ee) ? (void *)&l->ansi : guid_ole(iid, 0x0000010b) || guid_ole(iid, 0x0000010c) ? (void *)&l->file : NULL; // IUnknown, IShellLinkW, IShellLinkA, IPersistFile
	static const uint8_t iid_props[16] = {0xeb, 0x8e, 0x6d, 0x88, 0xf2, 0x8c, 0x46, 0x44, 0x8d, 0x02, 0xcd, 0xba, 0x1d, 0xbd, 0xcf, 0x99}; // IPropertyStore
	if (!*out && !memcmp(iid, iid_props, 16)) *out = (void *)&l->props;
	if (!*out) {
		if (getenv("PASSERELLE_DEBUG")) { fprintf(stderr, "ShellLink : interface absente"); for (int i = 0; i < 16; i++) fprintf(stderr, " %02x", ((const uint8_t *)iid)[i]); fputc('\n', stderr); }
		return E_NOINTERFACE;
	}
	l->refs++;
	return 0;
}
static uint32_t link_release(Link *l) {
	int r = --l->refs;
	if (!r) { for (int i = 0; i < 5; i++) free(l->s[i]); free(l); }
	return r;
}
static void link_set(Link *l, int k, const wchar16 *v) { free(l->s[k]); l->s[k] = v ? memcpy(calloc(wlen(v) + 1, 2), v, wlen(v) * 2) : NULL; }
static long link_get(Link *l, int k, wchar16 *out, int n) {
	if (!out || n <= 0) return 0x80070057;
	int i = 0;
	for (; l->s[k] && l->s[k][i] && i < n - 1; i++) out[i] = l->s[k][i];
	out[i] = 0;
	return 0;
}
#define SL(name, ...) static WINAPI long sl_##name(Link *l, __VA_ARGS__)
static WINAPI long sl_query(Link *l, const void *iid, void **out) { return link_query(l, iid, out); }
static WINAPI uint32_t sl_addref(Link *l) { return ++l->refs; }
static WINAPI uint32_t sl_release(Link *l) { return link_release(l); }
SL(getpath, wchar16 *out, int n, void *find, DWORD f) { (void)find; (void)f; return link_get(l, L_PATH, out, n); }
SL(getidlist, void **id) { *id = NULL; return 1; }
SL(setidlist, const wchar16 *id) { link_set(l, L_PATH, id); return 0; } // nos PIDL sont des chemins
SL(getdesc, wchar16 *out, int n) { return link_get(l, L_DESC, out, n); }
SL(setdesc, const wchar16 *v) { link_set(l, L_DESC, v); return 0; }
SL(getdir, wchar16 *out, int n) { return link_get(l, L_DIR, out, n); }
SL(setdir, const wchar16 *v) { link_set(l, L_DIR, v); return 0; }
SL(getargs, wchar16 *out, int n) { return link_get(l, L_ARGS, out, n); }
SL(setargs, const wchar16 *v) { link_set(l, L_ARGS, v); return 0; }
SL(gethotkey, uint16_t *k) { (void)l; *k = 0; return 0; }
SL(sethotkey, unsigned k) { (void)l; (void)k; return 0; }
SL(getshow, int *s) { *s = l->show; return 0; }
SL(setshow, int s) { l->show = s; return 0; }
SL(geticon, wchar16 *out, int n, int *i) { if (i) *i = l->icon_index; return link_get(l, L_ICON, out, n); }
SL(seticon, const wchar16 *v, int i) { l->icon_index = i; link_set(l, L_ICON, v); return 0; }
SL(setrel, const wchar16 *v, DWORD r) { (void)l; (void)v; (void)r; return 0; }
SL(resolve, HWND h, DWORD f) { (void)l; (void)h; (void)f; return 0; }
SL(setpath, const wchar16 *v) { link_set(l, L_PATH, v); return 0; }
#define OF(p) ((Link *)((char *)(p) - offsetof(Link, file)))
static WINAPI long pf_query(void *p, const void *iid, void **out) { return link_query(OF(p), iid, out); }
static WINAPI uint32_t pf_addref(void *p) { return ++OF(p)->refs; }
static WINAPI uint32_t pf_release(void *p) { return link_release(OF(p)); }
static WINAPI long pf_classid(void *p, uint8_t *id) { (void)p; memcpy(id, &(Guid){0x00021401, 0, 0, {0xc0, 0, 0, 0, 0, 0, 0, 0x46}}, 16); return 0; }
static WINAPI long pf_dirty(void *p) { (void)p; return 1; }
static WINAPI long pf_load(void *p, const wchar16 *file, DWORD mode) {
	(void)mode;
	Link *l = OF(p);
	char path[4096], line[4200];
	w2lin(file, path, sizeof path);
	FILE *f = fopen(path, "re");
	if (!f) return 0x80070002;
	bool ours = fgets(line, sizeof line, f) && !strncmp(line, "BERETLNK", 8);
	while (ours && fgets(line, sizeof line, f)) {
		line[strcspn(line, "\r\n")] = 0;
		char *v = strchr(line, '=');
		if (!v) continue;
		*v++ = 0;
		for (int k = 0; k < 5; k++) if (!strcmp(line, lnk_keys[k])) { free(l->s[k]); l->s[k] = u16dup(v); }
	}
	fclose(f);
	return ours ? 0 : 0x80004005;
}
static WINAPI long pf_save(void *p, const wchar16 *file, BOOL remember) {
	(void)remember;
	Link *l = OF(p);
	char path[4096];
	if (!file) return 0x80070057;
	w2lin(file, path, sizeof path);
	FILE *f = fopen(path, "we");
	if (getenv("PASSERELLE_DEBUG")) fprintf(stderr, "raccourci : %s %s\n", path, f ? "ecrit" : strerror(errno));
	if (!f) return 0x80070005;
	fputs("BERETLNK\n", f);
	for (int k = 0; k < 5; k++) if (l->s[k] && *l->s[k]) {
		char *v = u8dup(l->s[k]);
		for (char *c = v; *c; c++) if (*c == '\n' || *c == '\r') *c = ' ';
		fprintf(f, "%s=%s\n", lnk_keys[k], v);
		free(v);
	}
	return fclose(f) ? 0x80070070 : 0;
}
static WINAPI long pf_saved(void *p, const wchar16 *file) { (void)p; (void)file; return 0; }
static WINAPI long pf_curfile(void *p, wchar16 **out) { (void)p; *out = NULL; return 1; }
// IPropertyStore : les installateurs y posent l'identifiant d'application ; accepte et non garde.
#define OFP(p) ((Link *)((char *)(p) - offsetof(Link, props)))
static WINAPI long ps_query(void *p, const void *iid, void **out) { return link_query(OFP(p), iid, out); }
static WINAPI uint32_t ps_addref(void *p) { return ++OFP(p)->refs; }
static WINAPI uint32_t ps_release(void *p) { return link_release(OFP(p)); }
static WINAPI long ps_count(void *p, DWORD *n) { (void)p; *n = 0; return 0; }
static WINAPI long ps_getat(void *p, DWORD i, void *key) { (void)p; (void)i; (void)key; return 0x80070057; }
static WINAPI long ps_get(void *p, const void *key, void *value) { (void)p; (void)key; memset(value, 0, 16); return 0; }
static WINAPI long ps_set(void *p, const void *key, const void *value) { (void)p; (void)key; (void)value; return 0; }
static WINAPI long ps_commit(void *p) { (void)p; return 0; }
// IShellLinkA : les memes champs, en octets (vieux installateurs).
#define OFA(p) ((Link *)((char *)(p) - offsetof(Link, ansi)))
static long link_get_a(Link *l, int k, char *out, int n) {
	if (!out || n <= 0) return E_INVALID;
	int u = l->s[k] ? u16_to_u8(l->s[k], -1, out, n - 1) : 0;
	out[u > 0 ? (u < n ? u : n - 1) : 0] = 0;
	return S_OK;
}
static void link_set_a(Link *l, int k, const char *v) { free(l->s[k]); l->s[k] = v ? u16dup(v) : NULL; }
#define SA(name, ...) static WINAPI long sa_##name(void *p, __VA_ARGS__)
static WINAPI long sa_query(void *p, const void *iid, void **out) { return link_query(OFA(p), iid, out); }
static WINAPI uint32_t sa_addref(void *p) { return ++OFA(p)->refs; }
static WINAPI uint32_t sa_release(void *p) { return link_release(OFA(p)); }
SA(getpath, char *out, int n, void *find, DWORD f) { return link_get_a(OFA(p), L_PATH, out, n); }
SA(getidlist, void **id) { *id = NULL; return S_FALSE; }
SA(setidlist, const wchar16 *id) { link_set(OFA(p), L_PATH, id); return S_OK; }
SA(getdesc, char *out, int n) { return link_get_a(OFA(p), L_DESC, out, n); }
SA(setdesc, const char *v) { link_set_a(OFA(p), L_DESC, v); return S_OK; }
SA(getdir, char *out, int n) { return link_get_a(OFA(p), L_DIR, out, n); }
SA(setdir, const char *v) { link_set_a(OFA(p), L_DIR, v); return S_OK; }
SA(getargs, char *out, int n) { return link_get_a(OFA(p), L_ARGS, out, n); }
SA(setargs, const char *v) { link_set_a(OFA(p), L_ARGS, v); return S_OK; }
SA(gethotkey, uint16_t *k) { *k = 0; return S_OK; }
SA(sethotkey, unsigned k) { return S_OK; }
SA(getshow, int *s) { *s = OFA(p)->show; return S_OK; }
SA(setshow, int s) { OFA(p)->show = s; return S_OK; }
SA(geticon, char *out, int n, int *i) { if (i) *i = OFA(p)->icon_index; return link_get_a(OFA(p), L_ICON, out, n); }
SA(seticon, const char *v, int i) { OFA(p)->icon_index = i; link_set_a(OFA(p), L_ICON, v); return S_OK; }
SA(setrel, const char *v, DWORD r) { return S_OK; }
SA(resolve, HWND h, DWORD f) { return S_OK; }
SA(setpath, const char *v) { link_set_a(OFA(p), L_PATH, v); return S_OK; }
static long link_create(const void *iid, void **out) {
	static const void *const lv[] = {(void *)sl_query, (void *)sl_addref, (void *)sl_release, (void *)sl_getpath, (void *)sl_getidlist, (void *)sl_setidlist, (void *)sl_getdesc, (void *)sl_setdesc,
		(void *)sl_getdir, (void *)sl_setdir, (void *)sl_getargs, (void *)sl_setargs, (void *)sl_gethotkey, (void *)sl_sethotkey, (void *)sl_getshow, (void *)sl_setshow,
		(void *)sl_geticon, (void *)sl_seticon, (void *)sl_setrel, (void *)sl_resolve, (void *)sl_setpath};
	static const void *const av[] = {(void *)sa_query, (void *)sa_addref, (void *)sa_release, (void *)sa_getpath, (void *)sa_getidlist, (void *)sa_setidlist, (void *)sa_getdesc, (void *)sa_setdesc,
		(void *)sa_getdir, (void *)sa_setdir, (void *)sa_getargs, (void *)sa_setargs, (void *)sa_gethotkey, (void *)sa_sethotkey, (void *)sa_getshow, (void *)sa_setshow,
		(void *)sa_geticon, (void *)sa_seticon, (void *)sa_setrel, (void *)sa_resolve, (void *)sa_setpath};
	static const void *const fv[] = {(void *)pf_query, (void *)pf_addref, (void *)pf_release, (void *)pf_classid, (void *)pf_dirty, (void *)pf_load, (void *)pf_save, (void *)pf_saved, (void *)pf_curfile};
	static const void *const pv[] = {(void *)ps_query, (void *)ps_addref, (void *)ps_release, (void *)ps_count, (void *)ps_getat, (void *)ps_get, (void *)ps_set, (void *)ps_commit};
	Link *l = calloc(1, sizeof *l);
	l->link = lv; l->file = fv; l->props = pv; l->ansi = av; l->refs = 1; l->show = 1;
	long r = link_query(l, iid, out);
	link_release(l);
	return r;
}

// --- IShellItem : un chemin Windows ------------------------------------------------------------------------------------
static const Guid IID_Item = {0x43826d1e, 0xe718, 0x42ee, {0xbc, 0x55, 0xa1, 0xe2, 0x61, 0xc3, 0x7b, 0xfe}};
static const Guid IID_ItemArray = {0xb63ea76d, 0x1f85, 0x456f, {0xa1, 0x9c, 0x48, 0x15, 0x9e, 0xfa, 0x85, 0x8b}};
typedef struct { const void *const *v; _Atomic int refs; wchar16 *path; } Item;
static void *item_new(const char *win);
static WINAPI long it_query(Item *i, const void *iid, void **out) {
	if (!guid_ole(iid, 0) && !guid_eq(iid, &IID_Item)) { *out = NULL; return E_NOINTERFACE; }
	i->refs++;
	*out = i;
	return S_OK;
}
static WINAPI uint32_t it_addref(Item *i) { return ++i->refs; }
static WINAPI uint32_t it_release(Item *i) { int r = --i->refs; if (!r) { free(i->path); free(i); } return r; }
static WINAPI long it_bind(Item *i, void *ctx, const void *bhid, const void *iid, void **out) { *out = NULL; return E_NOTIMPL; }
// Dernier element du chemin ; "C:\" reste entier.
static const char *leaf(const char *p) { const char *b = strrchr(p, '\\'); return b && b[1] ? b + 1 : p; }
static WINAPI long it_parent(Item *i, void **out) {
	char *p = u8dup(i->path), *b = strrchr(p, '\\');
	*out = NULL;
	if (!b || !b[1]) { free(p); return HR(0x80004005); }
	b[b - p == 2 ? 1 : 0] = 0;
	*out = item_new(p);
	free(p);
	return S_OK;
}
static WINAPI long it_name(Item *i, DWORD sigdn, wchar16 **out) {
	char *p = u8dup(i->path), url[4200];
	const char *s = p;
	if (sigdn == 0 || sigdn == 0x80018001 || sigdn == 0x80031001 || sigdn == 0x80080001 || sigdn == 0x8007c001) s = leaf(p);
	else if (sigdn == 0x80068000) {
		size_t n = snprintf(url, sizeof url, "file:///");
		for (const uint8_t *c = (uint8_t *)p; *c && n < sizeof url - 4; c++)
			if (*c == '\\') url[n++] = '/'; else if (*c <= ' ' || *c >= 127 || strchr("\"#%<>?[]^`{|}", *c)) n += snprintf(url + n, 4, "%%%02X", *c); else url[n++] = *c;
		url[n] = 0;
		s = url;
	}
	int n = u8_to_u16(s, -1, NULL, 0) + 1;
	*out = heap_alloc(n * 2, true);
	u8_to_u16(s, -1, *out, n);
	free(p);
	return S_OK;
}
static WINAPI long it_attrs(Item *i, DWORD mask, DWORD *attrs) {
	char lin[4096];
	struct stat st;
	w2lin(i->path, lin, sizeof lin);
	DWORD a = stat(lin, &st) ? 0 : 0x40000000 | (S_ISDIR(st.st_mode) ? 0x20000000 | 0x10000000 : 0x00400000); // FILESYSTEM, FOLDER, FILESYSANCESTOR, STREAM
	*attrs = a & mask;
	return *attrs == mask ? S_OK : S_FALSE;
}
static WINAPI long it_compare(Item *i, Item *other, DWORD hint, int *order) {
	char *a = u8dup(i->path), *b = u8dup(other->path);
	int r = strcasecmp(a, b);
	*order = r < 0 ? -1 : r > 0;
	free(a); free(b);
	return r ? S_FALSE : S_OK;
}
static const void *const item_v[] = {(void *)it_query, (void *)it_addref, (void *)it_release, (void *)it_bind, (void *)it_parent, (void *)it_name, (void *)it_attrs, (void *)it_compare};
static void *item_new(const char *win) {
	Item *i = calloc(1, sizeof *i);
	i->v = item_v; i->refs = 1; i->path = u16dup(win);
	return i;
}
static const wchar16 *item_path(void *p) { Item *i = p; return i && i->v == item_v ? i->path : NULL; }
W(long, SHCreateItemFromParsingName, const wchar16 *name, void *ctx, const void *iid, void **out) {
	if (!out || !name) return E_INVALID;
	*out = NULL;
	char lin[4096], full[4096], win[4200];
	struct stat st;
	w2lin(name, lin, sizeof lin);
	if (!*name || (name[1] != ':' && name[0] != '\\')) return HR(0x80070057);
	if (stat(lin, &st)) return HR(0x80070002);
	if (!realpath(lin, full)) snprintf(full, sizeof full, "%s", lin);
	lin2win(full, win, sizeof win);
	size_t n = strlen(win);
	if (n > 3 && win[n - 1] == '\\') win[n - 1] = 0;
	void *i = item_new(win);
	long r = it_query(i, iid, out);
	it_release(i);
	return r;
}
W(long, SHCreateShellItem, void *parent, void *folder, const wchar16 *id, void **out) { // nos PIDL sont des chemins
	return id && out ? w_SHCreateItemFromParsingName(id, NULL, &IID_Item, out) : E_INVALID;
}
W(long, SHCreateItemFromIDList, const wchar16 *id, const void *iid, void **out) { return id ? w_SHCreateItemFromParsingName(id, NULL, iid, out) : E_INVALID; }
typedef struct { const void *const *v; _Atomic int refs; DWORD n; void **item; } Items;
static WINAPI long ia_query(Items *a, const void *iid, void **out) {
	if (!guid_ole(iid, 0) && !guid_eq(iid, &IID_ItemArray)) { *out = NULL; return E_NOINTERFACE; }
	a->refs++;
	*out = a;
	return S_OK;
}
static WINAPI uint32_t ia_addref(Items *a) { return ++a->refs; }
static WINAPI uint32_t ia_release(Items *a) {
	int r = --a->refs;
	if (!r) { for (DWORD i = 0; i < a->n; i++) unk_release(a->item[i]); free(a->item); free(a); }
	return r;
}
static WINAPI long ia_bind(Items *a, void *ctx, const void *bhid, const void *iid, void **out) { *out = NULL; return E_NOTIMPL; }
static WINAPI long ia_store(Items *a, int flags, const void *iid, void **out) { *out = NULL; return E_NOTIMPL; }
static WINAPI long ia_desc(Items *a, const void *key, const void *iid, void **out) { *out = NULL; return E_NOTIMPL; }
static WINAPI long ia_attrs(Items *a, int how, DWORD mask, DWORD *out) { *out = 0; return E_NOTIMPL; }
static WINAPI long ia_count(Items *a, DWORD *n) { *n = a->n; return S_OK; }
static WINAPI long ia_at(Items *a, DWORD i, void **out) {
	if (i >= a->n) { *out = NULL; return E_INVALID; }
	unk_addref(*out = a->item[i]);
	return S_OK;
}
static WINAPI long ia_enum(Items *a, void **out) { *out = NULL; return E_NOTIMPL; }
static const void *const items_v[] = {(void *)ia_query, (void *)ia_addref, (void *)ia_release, (void *)ia_bind, (void *)ia_store, (void *)ia_desc, (void *)ia_attrs, (void *)ia_count, (void *)ia_at, (void *)ia_enum};

// --- IFileOpenDialog et IFileSaveDialog --------------------------------------------------------------------------------
typedef struct { const wchar16 *name, *spec; } Filter;
typedef struct {
	const void *const *v; _Atomic int refs; bool save;
	DWORD options, index;
	wchar16 *filter; size_t nfilter; // "nom\0motifs\0...\0\0"
	wchar16 *folder, *preferred, *name, *title, *ok, *ext; // preferred : SetDefaultFolder
	void *events;
	char *result; // chemins Windows separes par des zeros
	int nresult;
} FileDlg;
static wchar16 *wdup(const wchar16 *s) { return s ? memcpy(calloc(wlen(s) + 1, 2), s, wlen(s) * 2) : NULL; }
static void keep(wchar16 **to, const wchar16 *s) { free(*to); *to = wdup(s); }
static const Guid IID_FileDialog = {0x42f85136, 0xdb7e, 0x439c, {0x85, 0xf1, 0xe4, 0x07, 0x5d, 0x13, 0x5f, 0xc8}};
static const Guid IID_OpenDialog = {0xd57c7288, 0xd4ad, 0x4768, {0xbe, 0x02, 0x9d, 0x96, 0x95, 0x32, 0xd9, 0x60}};
static const Guid IID_SaveDialog = {0x84bccd23, 0x5fde, 0x4cdb, {0xae, 0xa4, 0xaf, 0x64, 0xb8, 0x3d, 0x78, 0xab}};
static const Guid IID_Modal = {0xb4db1657, 0x70d7, 0x485e, {0x8e, 0x3e, 0x6f, 0xcb, 0x5a, 0x5c, 0x18, 0x02}};
static WINAPI long fd_query(FileDlg *d, const void *iid, void **out) {
	if (!guid_ole(iid, 0) && !guid_eq(iid, &IID_FileDialog) && !guid_eq(iid, &IID_Modal) && !guid_eq(iid, d->save ? &IID_SaveDialog : &IID_OpenDialog)) { *out = NULL; return E_NOINTERFACE; }
	d->refs++;
	*out = d;
	return S_OK;
}
static WINAPI uint32_t fd_addref(FileDlg *d) { return ++d->refs; }
static WINAPI uint32_t fd_release(FileDlg *d) {
	int r = --d->refs;
	if (!r) { free(d->filter); free(d->folder); free(d->preferred); free(d->name); free(d->title); free(d->ok); free(d->ext); free(d->result); unk_release(d->events); free(d); }
	return r;
}
// Les structures d'OPENFILENAME et de BROWSEINFO, comme dans dialogues.c.
typedef struct { uint32_t size; HWND owner; void *inst; const void *filter; void *custom; uint32_t ncustom, index; void *file; uint32_t nfile; void *title_out; uint32_t ntitle; const void *initial, *caption; uint32_t flags; uint16_t off, ext; const void *defext; } OpenName;
typedef struct { HWND owner; void *root; void *display; const void *title; uint32_t flags; void *callback; LPARAM data; int image; } Browse;
WINAPI BOOL w_GetOpenFileNameW(OpenName *o);
WINAPI BOOL w_GetSaveFileNameW(OpenName *o);
WINAPI void *w_SHBrowseForFolderW(Browse *b);
static WINAPI long fd_show(FileDlg *d, HWND owner) {
	for (int turn = 0; turn < 16; turn++) {
		free(d->result);
		d->result = NULL;
		d->nresult = 0;
		const wchar16 *start = d->folder ? d->folder : d->preferred;
		if (d->options & 0x20) { // FOS_PICKFOLDERS
			Browse b = {.owner = owner, .root = (void *)start, .title = d->title, .flags = 0x80000041}; // bit 31 (prive) : le titre est celui de la fenetre
			wchar16 *got = w_SHBrowseForFolderW(&b);
			if (!got) return HR_WIN32(1223); // ERROR_CANCELLED
			char *u = u8dup(got);
			heap_free(got);
			d->result = calloc(strlen(u) + 2, 1);
			strcpy(d->result, u);
			free(u);
			d->nresult = 1;
		} else {
			size_t cap = d->options & 0x200 ? 32768 : 2048;
			wchar16 *file = calloc(cap, 2);
			if (d->name && wlen(d->name) < cap - 1) memcpy(file, d->name, wlen(d->name) * 2);
			OpenName o = {.size = sizeof o, .owner = owner, .filter = d->filter, .index = d->index, .file = file, .nfile = cap, .initial = start, .caption = d->title, .defext = d->ext,
				.flags = 0x80000 | (d->options & 0x200) | (d->options & 2)};
			if (!(d->save ? w_GetSaveFileNameW : w_GetOpenFileNameW)(&o)) { free(file); return HR_WIN32(1223); }
			d->index = o.index;
			bool many = d->options & 0x200 && o.off && !file[o.off - 1]; // dossier\0nom\0nom\0\0
			size_t at = 0, room = 0;
			char *dir = u8dup(file);
			for (const wchar16 *p = many ? file + o.off : file; *p; p += wlen(p) + 1) {
				char *u = u8dup(p), full[4200];
				if (many) snprintf(full, sizeof full, "%s\\%s", dir, u); else snprintf(full, sizeof full, "%s", u);
				room += strlen(full) + 1;
				d->result = realloc(d->result, room + 1);
				strcpy(d->result + at, full);
				at = room;
				d->result[at] = 0;
				d->nresult++;
				free(u);
				if (!many) break;
			}
			free(dir);
			free(file);
		}
		// IFileDialogEvents::OnFileOk : le programme peut refuser le choix, la boite revient.
		if (!d->events || VT(d->events, 3, long, void *, void *)(d->events, d) != S_FALSE) return d->nresult ? S_OK : HR_WIN32(1223);
	}
	return HR_WIN32(1223);
}
static WINAPI long fd_types(FileDlg *d, unsigned n, const Filter *f) {
	if (!f) return E_INVALID;
	if (d->filter) return E_UNEXPECTED;
	size_t len = 1;
	for (unsigned i = 0; i < n && i < 64; i++) len += wlen(f[i].name) + wlen(f[i].spec) + 2;
	wchar16 *b = d->filter = calloc(len, 2), *o = b;
	for (unsigned i = 0; i < n && i < 64; i++) {
		memcpy(o, f[i].name, wlen(f[i].name) * 2); o += wlen(f[i].name) + 1;
		memcpy(o, f[i].spec, wlen(f[i].spec) * 2); o += wlen(f[i].spec) + 1;
	}
	d->nfilter = n;
	return S_OK;
}
static WINAPI long fd_set_index(FileDlg *d, unsigned i) { d->index = i; return S_OK; }
static WINAPI long fd_get_index(FileDlg *d, unsigned *i) { *i = d->index; return S_OK; }
static WINAPI long fd_advise(FileDlg *d, void *events, DWORD *cookie) {
	if (!events || !cookie) return E_INVALID;
	unk_addref(events);
	unk_release(d->events);
	d->events = events;
	*cookie = 1;
	return S_OK;
}
static WINAPI long fd_unadvise(FileDlg *d, DWORD cookie) { if (cookie != 1 || !d->events) return E_INVALID; unk_release(d->events); d->events = NULL; return S_OK; }
static WINAPI long fd_set_options(FileDlg *d, DWORD o) { d->options = o; return S_OK; }
static WINAPI long fd_get_options(FileDlg *d, DWORD *o) { *o = d->options; return S_OK; }
static WINAPI long fd_default_folder(FileDlg *d, void *item) { keep(&d->preferred, item_path(item)); return S_OK; }
static WINAPI long fd_set_folder(FileDlg *d, void *item) { if (!item_path(item)) return E_INVALID; keep(&d->folder, item_path(item)); return S_OK; }
static WINAPI long fd_get_folder(FileDlg *d, void **out) {
	const wchar16 *p = d->folder ? d->folder : d->preferred;
	char *u = p ? u8dup(p) : strdup("C:\\Users\\beret\\Documents");
	*out = item_new(u);
	free(u);
	return S_OK;
}
static WINAPI long fd_selection(FileDlg *d, void **out) { *out = d->nresult ? item_new(d->result) : NULL; return *out ? S_OK : E_UNEXPECTED; }
static WINAPI long fd_set_name(FileDlg *d, const wchar16 *s) { keep(&d->name, s); return S_OK; }
static WINAPI long fd_get_name(FileDlg *d, wchar16 **out) {
	const wchar16 *s = d->name;
	*out = NULL;
	if (!s) return E_FAIL;
	*out = heap_alloc(wlen(s) * 2 + 2, true);
	memcpy(*out, s, wlen(s) * 2);
	return S_OK;
}
static WINAPI long fd_title(FileDlg *d, const wchar16 *s) { keep(&d->title, s); return S_OK; }
static WINAPI long fd_ok_label(FileDlg *d, const wchar16 *s) { keep(&d->ok, s); return S_OK; }
static WINAPI long fd_name_label(FileDlg *d, const wchar16 *s) { return S_OK; }
static WINAPI long fd_result(FileDlg *d, void **out) {
	*out = NULL;
	if (!d->nresult || d->nresult > 1) return E_UNEXPECTED;
	*out = item_new(d->result);
	return S_OK;
}
static WINAPI long fd_place(FileDlg *d, void *item, int where) { return S_OK; }
static WINAPI long fd_ext(FileDlg *d, const wchar16 *s) { keep(&d->ext, s); return S_OK; }
static WINAPI long fd_close(FileDlg *d, long hr) { return S_OK; }
static WINAPI long fd_client(FileDlg *d, const void *g) { return S_OK; }
static WINAPI long fd_clear(FileDlg *d) { return S_OK; }
static WINAPI long fd_filter(FileDlg *d, void *f) { return S_OK; }
static WINAPI long fo_results(FileDlg *d, void **out) {
	*out = NULL;
	if (!d->nresult) return E_UNEXPECTED;
	Items *a = calloc(1, sizeof *a);
	a->v = items_v; a->refs = 1; a->n = d->nresult;
	a->item = calloc(a->n, sizeof *a->item);
	const char *p = d->result;
	for (DWORD i = 0; i < a->n; i++, p += strlen(p) + 1) a->item[i] = item_new(p);
	*out = a;
	return S_OK;
}
static WINAPI long fs_save_item(FileDlg *d, void *item) {
	const wchar16 *p = item_path(item);
	if (!p) return E_INVALID;
	char *u = u8dup(p), *b = strrchr(u, '\\');
	if (b) { *b = 0; free(d->folder); d->folder = u16dup(u); free(d->name); d->name = u16dup(b + 1); }
	free(u);
	return S_OK;
}
static WINAPI long fs_props(FileDlg *d, void *p) { return S_OK; }
static WINAPI long fs_collect(FileDlg *d, void *p, BOOL append) { return S_OK; }
static WINAPI long fs_get_props(FileDlg *d, void **p) { *p = NULL; return E_NOTIMPL; }
static WINAPI long fs_apply(FileDlg *d, void *item, void *store, HWND h, void *sink) { return S_OK; }
#define FD_COMMON (void *)fd_query, (void *)fd_addref, (void *)fd_release, (void *)fd_show, (void *)fd_types, (void *)fd_set_index, (void *)fd_get_index, (void *)fd_advise, (void *)fd_unadvise, \
	(void *)fd_set_options, (void *)fd_get_options, (void *)fd_default_folder, (void *)fd_set_folder, (void *)fd_get_folder, (void *)fd_selection, (void *)fd_set_name, (void *)fd_get_name, (void *)fd_title, \
	(void *)fd_ok_label, (void *)fd_name_label, (void *)fd_result, (void *)fd_place, (void *)fd_ext, (void *)fd_close, (void *)fd_client, (void *)fd_clear, (void *)fd_filter
static const void *const open_v[] = {FD_COMMON, (void *)fo_results, (void *)fo_results};
static const void *const save_v[] = {FD_COMMON, (void *)fs_save_item, (void *)fs_props, (void *)fs_collect, (void *)fs_get_props, (void *)fs_apply};
static long dialog_create(bool save, const void *iid, void **out) {
	FileDlg *d = calloc(1, sizeof *d);
	d->v = save ? save_v : open_v;
	d->refs = 1; d->save = save;
	d->options = save ? 0x880a : 0x1808; // valeurs de depart de Windows
	long r = fd_query(d, iid, out);
	fd_release(d);
	return r;
}

// --- ITaskbarList 1 a 4 : la barre de BeretOS n'affiche ni progression ni vignettes, tout est accepte --------------------
typedef struct { const void *const *v; _Atomic int refs; } Taskbar;
static const Guid IID_Taskbar[] = {{0x56fdf342, 0xfd6d, 0x11d0, {0x95, 0x8a, 0, 0x60, 0x97, 0xc9, 0xa0, 0x90}}, {0x602d4995, 0xb13a, 0x429b, {0xa6, 0x6e, 0x19, 0x35, 0xe4, 0x4f, 0x43, 0x17}},
	{0xea1afb91, 0x9e28, 0x4b86, {0x90, 0xe9, 0x9e, 0x9f, 0x8a, 0x5e, 0xef, 0xaf}}, {0xc43dc798, 0x95d1, 0x4bea, {0x90, 0x30, 0xbb, 0x99, 0xe2, 0x98, 0x3a, 0x1a}}};
static WINAPI long tb_query(Taskbar *t, const void *iid, void **out) {
	bool ok = guid_ole(iid, 0);
	for (int i = 0; i < 4; i++) ok |= guid_eq(iid, &IID_Taskbar[i]);
	*out = ok ? t : NULL;
	if (!ok) return E_NOINTERFACE;
	t->refs++;
	return S_OK;
}
static WINAPI uint32_t tb_addref(Taskbar *t) { return ++t->refs; }
static WINAPI uint32_t tb_release(Taskbar *t) { int r = --t->refs; if (!r) free(t); return r; }
static WINAPI long tb_init(Taskbar *t) { return S_OK; }
static WINAPI long tb_one(Taskbar *t, HWND h) { return S_OK; }
static WINAPI long tb_two(Taskbar *t, HWND h, void *a) { return S_OK; }
static WINAPI long tb_int(Taskbar *t, HWND h, int a) { return S_OK; }
static WINAPI long tb_progress(Taskbar *t, HWND h, uint64_t done, uint64_t total) { return S_OK; }
static WINAPI long tb_active(Taskbar *t, HWND h, HWND mdi, DWORD r) { return S_OK; }
static WINAPI long tb_buttons(Taskbar *t, HWND h, unsigned n, void *b) { return S_OK; }
static WINAPI long tb_overlay(Taskbar *t, HWND h, void *icon, const wchar16 *d) { return S_OK; }
static const void *const taskbar_v[] = {(void *)tb_query, (void *)tb_addref, (void *)tb_release, (void *)tb_init, (void *)tb_one, (void *)tb_one, (void *)tb_one, (void *)tb_one, (void *)tb_int,
	(void *)tb_progress, (void *)tb_int, (void *)tb_two, (void *)tb_one, (void *)tb_two, (void *)tb_active, (void *)tb_buttons, (void *)tb_buttons, (void *)tb_two, (void *)tb_overlay, (void *)tb_two, (void *)tb_two, (void *)tb_int};

long shellcom_create(const Guid *clsid, const void *iid, void **out) {
	*out = NULL;
	if (guid_ole(clsid, 0x00021401)) return link_create(iid, out);
	if (guid_eq(clsid, &(Guid){0xdc1c5a9c, 0xe88a, 0x4dde, {0xa5, 0xa1, 0x60, 0xf8, 0x2a, 0x20, 0xae, 0xf7}})) return dialog_create(false, iid, out);
	if (guid_eq(clsid, &(Guid){0xc0b4e2f3, 0xba21, 0x4773, {0x8d, 0xba, 0x33, 0x5e, 0xc9, 0x46, 0xeb, 0x8b}})) return dialog_create(true, iid, out);
	if (guid_eq(clsid, &(Guid){0x56fdf344, 0xfd6d, 0x11d0, {0x95, 0x8a, 0, 0x60, 0x97, 0xc9, 0xa0, 0x90}})) {
		Taskbar *t = calloc(1, sizeof *t);
		t->v = taskbar_v; t->refs = 1;
		long r = tb_query(t, iid, out);
		tb_release(t);
		return r;
	}
	return HR(0x80040154); // REGDB_E_CLASSNOTREG
}
