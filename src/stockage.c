// ole32 : fichiers composes (StgCreateDocfile, StgOpenStorage, IStorage, IStream, ILockBytes), au format ouvert MS-CFB.
// L'arbre est lu entier en memoire ; il est recrit entier a la validation (ou a la derniere liberation, en mode direct).
#include "com.h"
#include <wctype.h>

#define STG(x) HR(0x80030000u | (x))
#define E_NOTFOUND STG(2)
#define E_DENIED STG(5)
#define E_MEDIUMFULL STG(0x70)
#define E_EXISTS STG(0x50)
#define E_BADNAME STG(0xfc)
#define E_BADPOINTER STG(9)
#define ENDCHAIN 0xfffffffeu
#define NOSTREAM 0xffffffffu

typedef struct Node {
	wchar16 name[32];
	int type; // 1 dossier, 2 flux, 5 racine
	uint8_t clsid[16];
	uint32_t state;
	uint64_t ctime, mtime;
	uint8_t *data;
	size_t size, room;
	struct Node *child, *next;
} Node;
typedef struct Doc {
	Node *root;
	_Atomic int refs;
	char *path;  // fichier Linux
	void *bytes; // ou ILockBytes
	bool writable, transacted, dirty;
} Doc;
typedef struct { const void *const *v; _Atomic int refs; Doc *d; Node *n; DWORD mode; } Stg;
typedef struct { const void *const *v; _Atomic int refs; Doc *d; Node *n; DWORD mode; uint64_t at; } Stm;
typedef struct { const wchar16 *name; DWORD type; uint64_t size __attribute__((aligned(8))); uint64_t mtime, ctime, atime; DWORD mode, locks; uint8_t clsid[16]; DWORD state, reserved; } StatStg;
static const void *const stg_v[], *const stm_v[], *const enum_v[], *const lock_v[];

static const Guid IID_Storage = {0x0000000b, 0, 0, {0xc0, 0, 0, 0, 0, 0, 0, 0x46}};

// --- arbre ---------------------------------------------------------------------------------------------------------------
static int node_cmp(const wchar16 *a, const wchar16 *b) { // ordre du format : longueur, puis majuscules
	size_t n = wlen(a), m = wlen(b);
	if (n != m) return n < m ? -1 : 1;
	for (size_t i = 0; i < n; i++) { uint32_t x = nls_upper(a[i]), y = nls_upper(b[i]); if (x != y) return x < y ? -1 : 1; }
	return 0;
}
static bool name_ok(const wchar16 *n) {
	if (!n || !*n || wlen(n) > 31) return false;
	for (; *n; n++) if (*n == '/' || *n == '\\' || *n == ':' || *n == '!') return false;
	return true;
}
static Node *find(Node *dir, const wchar16 *name) {
	for (Node *c = dir->child; c; c = c->next) if (!node_cmp(c->name, name)) return c;
	return NULL;
}
static Node *add(Node *dir, const wchar16 *name, int type) {
	Node *n = calloc(1, sizeof *n);
	memcpy(n->name, name, (wlen(name) + 1) * 2);
	n->type = type;
	Node **p = &dir->child;
	while (*p && node_cmp((*p)->name, name) < 0) p = &(*p)->next;
	n->next = *p;
	*p = n;
	return n;
}
// Les elements retires restent en memoire tant que le document vit : un objet ouvert peut encore les designer.
static void unlink_node(Node *dir, Node *n) {
	for (Node **p = &dir->child; *p; p = &(*p)->next) if (*p == n) { *p = n->next; return; }
}
static bool resize(Node *n, uint64_t size) {
	if (size > 1u << 30) return false;
	if (size > n->room) {
		size_t room = size < 512 ? 512 : size + size / 2;
		uint8_t *p = realloc(n->data, room);
		if (!p) return false;
		n->data = p; n->room = room;
	}
	if (size > n->size) memset(n->data + n->size, 0, size - n->size);
	n->size = size;
	return true;
}
static void node_free(Node *n) {
	while (n) { Node *next = n->next; node_free(n->child); free(n->data); free(n); n = next; }
}
static void copy_into(Node *to, const Node *from) { // contenu d'un dossier vers un autre (fusion)
	for (Node *c = from->child; c; c = c->next) {
		Node *d = find(to, c->name);
		if (d && d->type != c->type) { unlink_node(to, d); d = NULL; }
		if (!d) d = add(to, c->name, c->type);
		memcpy(d->clsid, c->clsid, 16);
		d->state = c->state; d->ctime = c->ctime; d->mtime = c->mtime;
		if (c->type == 2) { if (resize(d, c->size) && c->size) memcpy(d->data, c->data, c->size); }
		else copy_into(d, c);
	}
}

// --- lecture ---------------------------------------------------------------------------------------------------------------
static uint32_t rd32(const uint8_t *p) { uint32_t v; memcpy(&v, p, 4); return v; }
static const uint8_t magic[8] = {0xd0, 0xcf, 0x11, 0xe0, 0xa1, 0xb1, 0x1a, 0xe1};
typedef struct { const uint8_t *f; size_t n; uint32_t shift, *fat, nfat, *mini, nmini; uint8_t *dir, *ministream; size_t ndir, nministream; uint8_t *seen; } Cfb;
static const uint8_t *sector(const Cfb *c, uint32_t i) {
	uint64_t at = ((uint64_t)i + 1) << c->shift;
	return at + (1u << c->shift) <= c->n ? c->f + at : NULL;
}
// Chaine de secteurs rassemblee ; size = 0 : jusqu'au bout.
static uint8_t *chain(const Cfb *c, uint32_t start, size_t size, size_t *got) {
	size_t unit = 1u << c->shift, n = 0, room = 0;
	uint8_t *out = NULL;
	for (uint32_t s = start, k = 0; s < c->nfat && k <= c->nfat; s = c->fat[s], k++) {
		const uint8_t *p = sector(c, s);
		if (!p) break;
		if (n + unit > room) out = realloc(out, room = (n + unit) * 2);
		memcpy(out + n, p, unit);
		n += unit;
		if (size && n >= size) break;
	}
	if (n < size) { free(out); return NULL; }
	*got = size ? size : n;
	return out ? out : malloc(1);
}
static bool read_entry(Cfb *c, uint32_t id, Node *dir, int depth) {
	if (id == NOSTREAM) return true;
	if (id >= c->ndir / 128 || c->seen[id] || depth > 4000) return false;
	c->seen[id] = 1;
	const uint8_t *e = c->dir + id * 128;
	if (!read_entry(c, rd32(e + 68), dir, depth + 1)) return false;
	uint16_t len;
	memcpy(&len, e + 64, 2);
	int type = e[66];
	if ((type != 1 && type != 2) || len < 2 || len > 64) return false;
	wchar16 name[32] = {0};
	memcpy(name, e, len - 2);
	Node *n = add(dir, name, type);
	memcpy(n->clsid, e + 80, 16);
	n->state = rd32(e + 96);
	memcpy(&n->ctime, e + 100, 8);
	memcpy(&n->mtime, e + 108, 8);
	if (type == 2) {
		uint32_t start = rd32(e + 116), size = rd32(e + 120);
		if (size > 1u << 30) return false;
		if (size >= 4096) {
			size_t got;
			uint8_t *d = chain(c, start, size, &got);
			if (!d) return false;
			n->data = d; n->size = n->room = got;
		} else if (size) {
			if (!resize(n, size)) return false;
			size_t at = 0;
			for (uint32_t s = start, k = 0; at < size; s = c->mini[s], k++) {
				if (s >= c->nmini || k > c->nmini || (uint64_t)s * 64 + 64 > c->nministream) return false;
				size_t part = size - at < 64 ? size - at : 64;
				memcpy(n->data + at, c->ministream + (size_t)s * 64, part);
				at += part;
			}
		}
	} else if (!read_entry(c, rd32(e + 76), n, depth + 1)) return false;
	return read_entry(c, rd32(e + 72), dir, depth + 1);
}
static Node *parse(const uint8_t *f, size_t n) {
	if (n < 512 || memcmp(f, magic, 8)) return NULL;
	Cfb c = {.f = f, .n = n, .shift = f[30]};
	if (c.shift != 9 && c.shift != 12) return NULL;
	uint32_t nfat = rd32(f + 44), per = (1u << c.shift) / 4;
	if (!nfat || nfat > (n >> c.shift) + 1) return NULL;
	c.fat = malloc((size_t)nfat * per * 4);
	uint32_t have = 0, difat = rd32(f + 68);
	for (uint32_t i = 0; i < 109 && have < nfat; i++) {
		const uint8_t *p = sector(&c, rd32(f + 76 + i * 4));
		if (!p) break;
		memcpy(c.fat + (size_t)have++ * per, p, per * 4);
	}
	for (uint32_t k = 0; have < nfat && k <= nfat; k++) {
		const uint8_t *d = sector(&c, difat);
		if (!d) break;
		for (uint32_t i = 0; i < per - 1 && have < nfat; i++) {
			const uint8_t *p = sector(&c, rd32(d + i * 4));
			if (p) memcpy(c.fat + (size_t)have++ * per, p, per * 4);
		}
		difat = rd32(d + (per - 1) * 4);
	}
	c.nfat = have * per;
	Node *root = NULL;
	size_t got = 0;
	c.dir = chain(&c, rd32(f + 48), 0, &c.ndir);
	uint8_t *mf = chain(&c, rd32(f + 60), 0, &got);
	c.mini = (uint32_t *)mf;
	c.nmini = got / 4;
	if (c.dir && c.ndir >= 128 && c.dir[66] == 5) {
		uint32_t size = rd32(c.dir + 120);
		c.ministream = size && size <= n ? chain(&c, rd32(c.dir + 116), size, &c.nministream) : NULL;
		c.seen = calloc(c.ndir / 128 + 1, 1);
		c.seen[0] = 1;
		root = calloc(1, sizeof *root);
		root->type = 5;
		memcpy(root->name, u"Root Entry", 22);
		memcpy(root->clsid, c.dir + 80, 16);
		root->state = rd32(c.dir + 96);
		memcpy(&root->ctime, c.dir + 100, 8);
		memcpy(&root->mtime, c.dir + 108, 8);
		if (!read_entry(&c, rd32(c.dir + 76), root, 0)) { node_free(root); root = NULL; }
	}
	free(c.fat); free(c.dir); free(mf); free(c.ministream); free(c.seen);
	return root;
}

// --- ecriture --------------------------------------------------------------------------------------------------------------
typedef struct { Node *n; uint32_t left, right, child, start; int red; } Entry;
typedef struct { Entry *e; uint32_t n, room; } Dir;
static uint32_t entry_add(Dir *d, Node *n) {
	if (d->n == d->room) d->e = realloc(d->e, (d->room = d->room * 2 + 64) * sizeof *d->e);
	d->e[d->n] = (Entry){n, NOSTREAM, NOSTREAM, NOSTREAM, 0, 0};
	return d->n++;
}
// Freres ranges en arbre equilibre ; le dernier etage, s'il est incomplet, est « rouge ».
static uint32_t balance(Dir *d, const uint32_t *ids, int lo, int hi, int depth, int red_depth) {
	if (lo > hi) return NOSTREAM;
	int m = (lo + hi) / 2;
	Entry *e = &d->e[ids[m]];
	e->red = depth == red_depth;
	e->left = balance(d, ids, lo, m - 1, depth + 1, red_depth);
	e->right = balance(d, ids, m + 1, hi, depth + 1, red_depth);
	return ids[m];
}
static void collect(Dir *d, uint32_t parent) {
	Node *dir = d->e[parent].n;
	int n = 0;
	for (Node *c = dir->child; c; c = c->next) n++;
	if (!n) return;
	uint32_t *ids = malloc(n * 4);
	int i = 0;
	for (Node *c = dir->child; c; c = c->next) ids[i++] = entry_add(d, c);
	int depth = 0;
	while ((2 << depth) - 1 < n) depth++;
	uint32_t top = balance(d, ids, 0, n - 1, 0, (2 << depth) - 1 == n ? -1 : depth);
	d->e[parent].child = top;
	for (i = 0; i < n; i++) if (d->e[ids[i]].n->type == 1) collect(d, ids[i]);
	free(ids);
}
static uint8_t *serialize(Node *root, size_t *len) {
	Dir d = {0};
	entry_add(&d, root);
	collect(&d, 0);
	uint32_t big = 0, mini = 0;
	for (uint32_t i = 1; i < d.n; i++) {
		Node *n = d.e[i].n;
		if (n->type != 2 || !n->size) d.e[i].start = n->type == 2 ? ENDCHAIN : 0;
		else if (n->size >= 4096) { d.e[i].start = big; big += (n->size + 511) / 512; }
		else { d.e[i].start = mini; mini += (n->size + 63) / 64; }
	}
	uint32_t nms = (mini * 64 + 511) / 512, nmf = (mini + 127) / 128, ndir = (d.n + 3) / 4;
	uint32_t data = big + nms + nmf + ndir, nfat = 1, ndi = 0;
	for (;;) {
		uint32_t f = (data + nfat + ndi + 127) / 128, x = f > 109 ? (f - 109 + 126) / 127 : 0;
		if (f == nfat && x == ndi) break;
		nfat = f; ndi = x;
	}
	uint32_t total = data + nfat + ndi, ms_at = big, mf_at = ms_at + nms, dir_at = mf_at + nmf, fat_at = dir_at + ndir, di_at = fat_at + nfat;
	*len = 512 * ((size_t)total + 1);
	uint8_t *o = calloc(1, *len);
	if (!o) { free(d.e); return NULL; }
	uint8_t *sec = o + 512;
	uint32_t *fat = (uint32_t *)(sec + (size_t)fat_at * 512), *mfat = (uint32_t *)(sec + (size_t)mf_at * 512);
	memset(fat, 0xff, (size_t)nfat * 512);
	memset(mfat, 0xff, (size_t)nmf * 512);
#define LINK(t, a, k) for (uint32_t j = 0; j < (k); j++) t[(a) + j] = j + 1 < (k) ? (a) + j + 1 : ENDCHAIN
	for (uint32_t i = 1; i < d.n; i++) {
		Node *n = d.e[i].n;
		if (n->type != 2 || !n->size) continue;
		uint32_t a = d.e[i].start;
		if (n->size >= 4096) { memcpy(sec + (size_t)a * 512, n->data, n->size); LINK(fat, a, (uint32_t)((n->size + 511) / 512)); }
		else { memcpy(sec + (size_t)ms_at * 512 + (size_t)a * 64, n->data, n->size); LINK(mfat, a, (uint32_t)((n->size + 63) / 64)); }
	}
	LINK(fat, ms_at, nms);
	LINK(fat, mf_at, nmf);
	LINK(fat, dir_at, ndir);
	for (uint32_t i = 0; i < nfat; i++) fat[fat_at + i] = 0xfffffffd;
	for (uint32_t i = 0; i < ndi; i++) fat[di_at + i] = 0xfffffffc;
	for (uint32_t i = 0; i < ndir * 4; i++) {
		uint8_t *e = sec + (size_t)dir_at * 512 + i * 128;
		uint32_t none = NOSTREAM;
		memcpy(e + 68, &none, 4); memcpy(e + 72, &none, 4); memcpy(e + 76, &none, 4);
		if (i >= d.n) continue;
		Node *n = d.e[i].n;
		uint16_t l = (wlen(n->name) + 1) * 2;
		memcpy(e, n->name, l);
		memcpy(e + 64, &l, 2);
		e[66] = n->type; e[67] = !d.e[i].red;
		memcpy(e + 68, &d.e[i].left, 4); memcpy(e + 72, &d.e[i].right, 4); memcpy(e + 76, &d.e[i].child, 4);
		memcpy(e + 80, n->clsid, 16);
		memcpy(e + 96, &n->state, 4);
		memcpy(e + 100, &n->ctime, 8); memcpy(e + 108, &n->mtime, 8);
		uint32_t start = d.e[i].start, size = n->type == 2 ? n->size : 0;
		if (n->type == 2 && size && size >= 4096) start = d.e[i].start;
		if (n->type == 5) { start = nms ? ms_at : ENDCHAIN; size = mini * 64; }
		memcpy(e + 116, &start, 4); memcpy(e + 120, &size, 4);
	}
	memcpy(o, magic, 8);
	uint16_t h[] = {0x3e, 3, 0xfffe, 9, 6};
	memcpy(o + 24, h, sizeof h);
	uint32_t w[] = {nfat, dir_at, 0, 4096, nmf ? mf_at : ENDCHAIN, nmf, ndi ? di_at : ENDCHAIN, ndi};
	memcpy(o + 44, w, sizeof w);
	for (uint32_t i = 0; i < 109; i++) { uint32_t v = i < nfat ? fat_at + i : NOSTREAM; memcpy(o + 76 + i * 4, &v, 4); }
	for (uint32_t i = 0; i < ndi; i++) {
		uint32_t *p = (uint32_t *)(sec + (size_t)(di_at + i) * 512);
		for (uint32_t j = 0; j < 127; j++) p[j] = 109 + i * 127 + j < nfat ? fat_at + 109 + i * 127 + j : NOSTREAM;
		p[127] = i + 1 < ndi ? di_at + i + 1 : ENDCHAIN;
	}
	free(d.e);
	return o;
}
static long save(Doc *d) {
	if (!d->writable || !d->dirty) return S_OK;
	size_t n;
	uint8_t *o = serialize(d->root, &n);
	if (!o) return E_MEDIUMFULL;
	long r = S_OK;
	if (d->bytes) {
		uint32_t done = 0;
		r = VT(d->bytes, 6, long, void *, uint64_t)(d->bytes, n);
		if (!r) r = VT(d->bytes, 4, long, void *, uint64_t, const void *, uint32_t, uint32_t *)(d->bytes, 0, o, n, &done);
	} else { // le fichier est ecrit a cote puis pris d'un coup
		char tmp[4200];
		snprintf(tmp, sizeof tmp, "%s.%d.stg", d->path, getpid());
		int fd = open(tmp, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
		if (fd < 0 || write(fd, o, n) != (ssize_t)n || rename(tmp, d->path)) { r = E_DENIED; unlink(tmp); }
		if (fd >= 0) close(fd);
	}
	free(o);
	if (!r) d->dirty = false;
	return r;
}
static void doc_release(Doc *d) {
	if (--d->refs) return;
	if (!d->transacted) save(d);
	node_free(d->root);
	unk_release(d->bytes);
	free(d->path);
	free(d);
}

// --- IStorage --------------------------------------------------------------------------------------------------------------
static Stg *stg_new(Doc *d, Node *n, DWORD mode) {
	Stg *s = calloc(1, sizeof *s);
	s->v = stg_v; s->refs = 1; s->d = d; s->n = n; s->mode = mode;
	d->refs++;
	return s;
}
static Stm *stm_new(Doc *d, Node *n, DWORD mode) {
	Stm *s = calloc(1, sizeof *s);
	s->v = stm_v; s->refs = 1; s->d = d; s->n = n; s->mode = mode;
	d->refs++;
	return s;
}
#define CAN_WRITE(s) ((s)->d->writable && (s)->mode & 3)
static WINAPI long g_query(Stg *s, const void *iid, void **out) {
	if (!guid_ole(iid, 0) && !guid_eq(iid, &IID_Storage)) { *out = NULL; return E_NOINTERFACE; }
	s->refs++;
	*out = s;
	return S_OK;
}
static WINAPI uint32_t g_addref(Stg *s) { return ++s->refs; }
static WINAPI uint32_t g_release(Stg *s) { int r = --s->refs; if (!r) { doc_release(s->d); free(s); } return r; }
static long make(Stg *s, const wchar16 *name, DWORD mode, int type, void **out) {
	if (!out) return E_BADPOINTER;
	*out = NULL;
	if (!name_ok(name)) return E_BADNAME;
	if (!CAN_WRITE(s)) return E_DENIED;
	Node *n = find(s->n, name);
	if (n && !(mode & 0x1000)) return E_EXISTS; // STGM_CREATE
	if (n) unlink_node(s->n, n);
	n = add(s->n, name, type);
	s->d->dirty = true;
	*out = type == 2 ? (void *)stm_new(s->d, n, mode) : (void *)stg_new(s->d, n, mode);
	return S_OK;
}
static WINAPI long g_createstream(Stg *s, const wchar16 *name, DWORD mode, DWORD r1, DWORD r2, void **out) { return make(s, name, mode, 2, out); }
static WINAPI long g_openstream(Stg *s, const wchar16 *name, void *r1, DWORD mode, DWORD r2, void **out) {
	if (!out) return E_BADPOINTER;
	*out = NULL;
	Node *n = name ? find(s->n, name) : NULL;
	if (!n || n->type != 2) return E_NOTFOUND;
	if (mode & 3 && !CAN_WRITE(s)) return E_DENIED;
	*out = stm_new(s->d, n, mode);
	return S_OK;
}
static WINAPI long g_createstorage(Stg *s, const wchar16 *name, DWORD mode, DWORD r1, DWORD r2, void **out) { return make(s, name, mode, 1, out); }
static WINAPI long g_openstorage(Stg *s, const wchar16 *name, void *priority, DWORD mode, void *snb, DWORD r, void **out) {
	if (!out) return E_BADPOINTER;
	*out = NULL;
	Node *n = name ? find(s->n, name) : NULL;
	if (!n || n->type != 1) return E_NOTFOUND;
	if (mode & 3 && !CAN_WRITE(s)) return E_DENIED;
	*out = stg_new(s->d, n, mode);
	return S_OK;
}
static WINAPI long g_copyto(Stg *s, DWORD nx, const void *exclude, void *snb, Stg *dest) {
	if (!dest || dest->v != stg_v) return E_BADPOINTER;
	if (!CAN_WRITE(dest)) return E_DENIED;
	memcpy(dest->n->clsid, s->n->clsid, 16);
	copy_into(dest->n, s->n);
	dest->d->dirty = true;
	return S_OK;
}
static WINAPI long g_move(Stg *s, const wchar16 *name, Stg *dest, const wchar16 *newname, DWORD flags) {
	Node *n = name ? find(s->n, name) : NULL;
	if (!n) return E_NOTFOUND;
	if (!dest || dest->v != stg_v || !name_ok(newname)) return E_BADNAME;
	if (!CAN_WRITE(dest) || (!(flags & 1) && !CAN_WRITE(s))) return E_DENIED;
	if (find(dest->n, newname)) return E_EXISTS;
	Node *d = add(dest->n, newname, n->type);
	if (n->type == 2) { if (resize(d, n->size) && n->size) memcpy(d->data, n->data, n->size); }
	else copy_into(d, n);
	dest->d->dirty = true;
	if (!(flags & 1)) { unlink_node(s->n, n); s->d->dirty = true; }
	return S_OK;
}
static WINAPI long g_commit(Stg *s, DWORD flags) { return save(s->d); }
static WINAPI long g_revert(Stg *s) { return S_OK; }
static void stat_node(const Node *n, StatStg *st, DWORD flags, DWORD mode, const wchar16 *name) {
	memset(st, 0, sizeof *st);
	if (!(flags & 1)) { // STATFLAG_NONAME
		size_t k = (wlen(name) + 1) * 2;
		void *p = heap_alloc(k, false);
		memcpy(p, name, k);
		st->name = p;
	}
	st->type = n->type == 2 ? 2 : 1;
	st->size = n->type == 2 ? n->size : 0;
	st->mtime = n->mtime; st->ctime = n->ctime;
	st->mode = mode;
	memcpy(st->clsid, n->clsid, 16);
	st->state = n->state;
}
typedef struct { const void *const *v; _Atomic int refs; StatStg *item; uint32_t n, at; } Enum;
static WINAPI long e_query(Enum *e, const void *iid, void **out) {
	if (!guid_ole(iid, 0) && !guid_ole(iid, 0x0d)) { *out = NULL; return E_NOINTERFACE; }
	e->refs++;
	*out = e;
	return S_OK;
}
static WINAPI uint32_t e_addref(Enum *e) { return ++e->refs; }
static WINAPI uint32_t e_release(Enum *e) {
	int r = --e->refs;
	if (!r) { for (uint32_t i = 0; i < e->n; i++) heap_free((void *)e->item[i].name); free(e->item); free(e); }
	return r;
}
static WINAPI long e_next(Enum *e, DWORD n, StatStg *out, DWORD *got) {
	DWORD k = 0;
	for (; k < n && e->at < e->n; k++, e->at++) {
		out[k] = e->item[e->at];
		size_t len = (wlen(e->item[e->at].name) + 1) * 2;
		void *p = heap_alloc(len, false);
		memcpy(p, e->item[e->at].name, len);
		out[k].name = p;
	}
	if (got) *got = k;
	return k == n ? S_OK : S_FALSE;
}
static WINAPI long e_skip(Enum *e, DWORD n) { if (n > e->n - e->at) { e->at = e->n; return S_FALSE; } e->at += n; return S_OK; }
static WINAPI long e_reset(Enum *e) { e->at = 0; return S_OK; }
static WINAPI long e_clone(Enum *e, void **out) { *out = NULL; return E_NOTIMPL; }
static const void *const enum_v[] = {(void *)e_query, (void *)e_addref, (void *)e_release, (void *)e_next, (void *)e_skip, (void *)e_reset, (void *)e_clone};
static WINAPI long g_enum(Stg *s, DWORD r1, void *r2, DWORD r3, void **out) {
	if (!out) return E_BADPOINTER;
	Enum *e = calloc(1, sizeof *e);
	e->v = enum_v; e->refs = 1;
	for (Node *c = s->n->child; c; c = c->next) e->n++;
	e->item = calloc(e->n + 1, sizeof *e->item);
	uint32_t i = 0;
	for (Node *c = s->n->child; c; c = c->next) stat_node(c, &e->item[i++], 0, 0, c->name);
	*out = e;
	return S_OK;
}
static WINAPI long g_destroy(Stg *s, const wchar16 *name) {
	if (!CAN_WRITE(s)) return E_DENIED;
	Node *n = name ? find(s->n, name) : NULL;
	if (!n) return E_NOTFOUND;
	unlink_node(s->n, n);
	s->d->dirty = true;
	return S_OK;
}
static WINAPI long g_rename(Stg *s, const wchar16 *old, const wchar16 *name) {
	if (!CAN_WRITE(s)) return E_DENIED;
	Node *n = old ? find(s->n, old) : NULL;
	if (!n) return E_NOTFOUND;
	if (!name_ok(name)) return E_BADNAME;
	Node *other = find(s->n, name);
	if (other && other != n) return E_EXISTS;
	unlink_node(s->n, n);
	memset(n->name, 0, sizeof n->name);
	memcpy(n->name, name, wlen(name) * 2);
	Node **p = &s->n->child;
	while (*p && node_cmp((*p)->name, name) < 0) p = &(*p)->next;
	n->next = *p; *p = n;
	s->d->dirty = true;
	return S_OK;
}
static WINAPI long g_times(Stg *s, const wchar16 *name, const uint64_t *c, const uint64_t *a, const uint64_t *m) {
	Node *n = name ? find(s->n, name) : s->n;
	if (!n) return E_NOTFOUND;
	if (c) n->ctime = *c;
	if (m) n->mtime = *m;
	s->d->dirty = true;
	return S_OK;
}
static WINAPI long g_setclass(Stg *s, const void *id) { if (!CAN_WRITE(s)) return E_DENIED; memcpy(s->n->clsid, id, 16); s->d->dirty = true; return S_OK; }
static WINAPI long g_setstate(Stg *s, DWORD bits, DWORD mask) { s->n->state = (s->n->state & ~mask) | (bits & mask); s->d->dirty = true; return S_OK; }
static WINAPI long g_stat(Stg *s, StatStg *st, DWORD flags) {
	if (!st) return E_BADPOINTER;
	stat_node(s->n, st, flags, s->mode, s->n->name);
	return S_OK;
}
static const void *const stg_v[] = {(void *)g_query, (void *)g_addref, (void *)g_release, (void *)g_createstream, (void *)g_openstream, (void *)g_createstorage, (void *)g_openstorage, (void *)g_copyto,
	(void *)g_move, (void *)g_commit, (void *)g_revert, (void *)g_enum, (void *)g_destroy, (void *)g_rename, (void *)g_times, (void *)g_setclass, (void *)g_setstate, (void *)g_stat};

// --- IStream d'un fichier compose ------------------------------------------------------------------------------------------
static WINAPI long m_query(Stm *s, const void *iid, void **out) {
	if (!guid_ole(iid, 0) && !guid_ole(iid, 0x0c) && !guid_eq(iid, &(Guid){0x0c733a30, 0x2a1c, 0x11ce, {0xad, 0xe5, 0, 0xaa, 0, 0x44, 0x77, 0x3d}})) { *out = NULL; return E_NOINTERFACE; }
	s->refs++;
	*out = s;
	return S_OK;
}
static WINAPI uint32_t m_addref(Stm *s) { return ++s->refs; }
static WINAPI uint32_t m_release(Stm *s) { int r = --s->refs; if (!r) { doc_release(s->d); free(s); } return r; }
static WINAPI long m_read(Stm *s, void *b, DWORD n, DWORD *got) {
	DWORD k = s->at >= s->n->size ? 0 : n < s->n->size - s->at ? n : (DWORD)(s->n->size - s->at);
	if (k) memcpy(b, s->n->data + s->at, k);
	s->at += k;
	if (got) *got = k;
	return S_OK;
}
static WINAPI long m_write(Stm *s, const void *b, DWORD n, DWORD *got) {
	if (got) *got = 0;
	if (!CAN_WRITE(s)) return E_DENIED;
	if (n) {
		if (s->at + n > s->n->size && !resize(s->n, s->at + n)) return E_MEDIUMFULL;
		memcpy(s->n->data + s->at, b, n);
		s->at += n;
		s->d->dirty = true;
	}
	if (got) *got = n;
	return S_OK;
}
static WINAPI long m_seek(Stm *s, int64_t move, DWORD origin, uint64_t *pos) {
	int64_t base = origin == 1 ? (int64_t)s->at : origin == 2 ? (int64_t)s->n->size : 0;
	if (origin > 2 || base + move < 0) return STG(1);
	s->at = base + move;
	if (pos) *pos = s->at;
	return S_OK;
}
static WINAPI long m_setsize(Stm *s, uint64_t n) {
	if (!CAN_WRITE(s)) return E_DENIED;
	if (!resize(s->n, n)) return E_MEDIUMFULL;
	s->d->dirty = true;
	return S_OK;
}
static WINAPI long m_copyto(Stm *s, void *dest, uint64_t n, uint64_t *read, uint64_t *written) {
	uint64_t left = s->at >= s->n->size ? 0 : s->n->size - s->at;
	if (n < left) left = n;
	uint32_t w = 0;
	long r = left ? VT(dest, 4, long, void *, const void *, uint32_t, uint32_t *)(dest, s->n->data + s->at, left, &w) : S_OK;
	s->at += left;
	if (read) *read = left;
	if (written) *written = w;
	return r;
}
static WINAPI long m_commit(Stm *s, DWORD flags) { return S_OK; }
static WINAPI long m_revert(Stm *s) { return S_OK; }
static WINAPI long m_region(Stm *s, uint64_t at, uint64_t n, DWORD type) { return STG(1); }
static WINAPI long m_stat(Stm *s, StatStg *st, DWORD flags) {
	if (!st) return E_BADPOINTER;
	stat_node(s->n, st, flags, s->mode, s->n->name);
	return S_OK;
}
static WINAPI long m_clone(Stm *s, void **out) {
	Stm *c = stm_new(s->d, s->n, s->mode);
	c->at = s->at;
	*out = c;
	return S_OK;
}
static const void *const stm_v[] = {(void *)m_query, (void *)m_addref, (void *)m_release, (void *)m_read, (void *)m_write, (void *)m_seek, (void *)m_setsize,
	(void *)m_copyto, (void *)m_commit, (void *)m_revert, (void *)m_region, (void *)m_region, (void *)m_stat, (void *)m_clone};

// --- ILockBytes sur un bloc de memoire globale ----------------------------------------------------------------------------
typedef struct { const void *const *v; _Atomic int refs; uint8_t *data; size_t size; bool own; } Lock;
static WINAPI long l_query(Lock *l, const void *iid, void **out) {
	if (!guid_ole(iid, 0) && !guid_ole(iid, 0x0a)) { *out = NULL; return E_NOINTERFACE; }
	l->refs++;
	*out = l;
	return S_OK;
}
static WINAPI uint32_t l_addref(Lock *l) { return ++l->refs; }
static WINAPI uint32_t l_release(Lock *l) { int r = --l->refs; if (!r) { if (l->own) heap_free(l->data); free(l); } return r; }
static WINAPI long l_read(Lock *l, uint64_t at, void *b, DWORD n, DWORD *got) {
	DWORD k = at >= l->size ? 0 : n < l->size - at ? n : (DWORD)(l->size - at);
	if (k) memcpy(b, l->data + at, k);
	if (got) *got = k;
	return S_OK;
}
static WINAPI long l_setsize(Lock *l, uint64_t n) {
	if (n > 1u << 30) return E_MEDIUMFULL;
	uint8_t *d = heap_realloc(l->data, n, true);
	if (!d) return E_MEDIUMFULL;
	l->data = d; l->size = n;
	return S_OK;
}
static WINAPI long l_write(Lock *l, uint64_t at, const void *b, DWORD n, DWORD *got) {
	if (got) *got = 0;
	if (at + n > l->size) { long r = l_setsize(l, at + n); if (r) return r; }
	if (n) memcpy(l->data + at, b, n);
	if (got) *got = n;
	return S_OK;
}
static WINAPI long l_flush(Lock *l) { return S_OK; }
static WINAPI long l_region(Lock *l, uint64_t at, uint64_t n, DWORD type) { return STG(1); }
static WINAPI long l_stat(Lock *l, StatStg *st, DWORD flags) {
	memset(st, 0, sizeof *st);
	st->type = 3; // STGTY_LOCKBYTES
	st->size = l->size;
	return S_OK;
}
static const void *const lock_v[] = {(void *)l_query, (void *)l_addref, (void *)l_release, (void *)l_read, (void *)l_write, (void *)l_flush, (void *)l_setsize, (void *)l_region, (void *)l_region, (void *)l_stat};
W(long, CreateILockBytesOnHGlobal, void *mem, BOOL del, void **out) {
	if (!out) return E_INVALID;
	Lock *l = calloc(1, sizeof *l);
	l->v = lock_v; l->refs = 1; l->own = mem ? del : true;
	l->data = mem ? mem : heap_alloc(0, true);
	l->size = mem ? heap_size(mem) : 0;
	if (mem) l->own = del;
	*out = l;
	return S_OK;
}
W(long, GetHGlobalFromILockBytes, Lock *l, void **mem) {
	if (!l || l->v != lock_v || !mem) return E_INVALID;
	*mem = l->data;
	return S_OK;
}

// --- ouverture et creation -------------------------------------------------------------------------------------------------
static long open_doc(Doc *d, DWORD mode, void **out) {
	d->transacted = mode & 0x10000;
	Stg *s = stg_new(d, d->root, mode);
	*out = s;
	return S_OK;
}
static uint8_t *slurp_bytes(void *lb, size_t *n) { // tout le contenu d'un ILockBytes
	StatStg st = {0};
	if (VT(lb, 9, long, void *, StatStg *, DWORD)(lb, &st, 1) || st.size > 1u << 29) return NULL;
	uint8_t *b = malloc(st.size + 1);
	uint32_t got = 0;
	VT(lb, 3, long, void *, uint64_t, void *, uint32_t, uint32_t *)(lb, 0, b, st.size, &got);
	*n = got;
	return b;
}
static uint8_t *slurp_file(const char *path, size_t *n) {
	int fd = open(path, O_RDONLY | O_CLOEXEC);
	if (fd < 0) return NULL;
	struct stat st;
	uint8_t *b = NULL;
	if (!fstat(fd, &st) && S_ISREG(st.st_mode) && st.st_size <= 1 << 29 && (b = malloc(st.st_size + 1))) {
		ssize_t got = read(fd, b, st.st_size);
		*n = got < 0 ? 0 : got;
	}
	close(fd);
	return b;
}
static Node *new_root(void) {
	Node *r = calloc(1, sizeof *r);
	r->type = 5;
	memcpy(r->name, u"Root Entry", 22);
	return r;
}
W(long, StgCreateDocfile, const wchar16 *name, DWORD mode, DWORD reserved, void **out) {
	if (!out) return E_BADPOINTER;
	*out = NULL;
	char path[4096];
	if (name) w2lin(name, path, sizeof path);
	else { snprintf(path, sizeof path, "%s/Windows/Temp/stg-%d-%llx.tmp", c_root, getpid(), (unsigned long long)(uintptr_t)out); mode |= 0x1000; }
	if (!(mode & 3)) return STG(0xff); // STG_E_INVALIDFLAG
	if (!(mode & 0x1000) && !access(path, F_OK)) return E_EXISTS;
	Doc *d = calloc(1, sizeof *d);
	d->path = strdup(path); d->root = new_root(); d->writable = d->dirty = true;
	long r = save(d); // le fichier existe des sa creation
	d->dirty = true;
	if (r) { node_free(d->root); free(d->path); free(d); return r; }
	return open_doc(d, mode, out);
}
W(long, StgCreateStorageEx, const wchar16 *name, DWORD mode, DWORD fmt, DWORD attrs, void *opt, void *sec, const void *iid, void **out) { return w_StgCreateDocfile(name, mode, 0, out); }
W(long, StgCreateDocfileOnILockBytes, void *lb, DWORD mode, DWORD reserved, void **out) {
	if (!out || !lb) return E_BADPOINTER;
	Doc *d = calloc(1, sizeof *d);
	unk_addref(lb);
	d->bytes = lb; d->root = new_root(); d->writable = d->dirty = true;
	save(d);
	d->dirty = true;
	return open_doc(d, mode, out);
}
static long open_bytes(uint8_t *b, size_t n, Doc *d, DWORD mode, void **out) {
	d->root = b ? parse(b, n) : NULL;
	bool storage = b && n >= 8 && !memcmp(b, magic, 8);
	free(b);
	if (!d->root) { unk_release(d->bytes); free(d->path); free(d); return storage ? STG(0x109) : E_EXISTS; } // pas un fichier compose : comme Windows
	d->writable = mode & 3;
	return open_doc(d, mode, out);
}
W(long, StgOpenStorage, const wchar16 *name, void *priority, DWORD mode, void *snb, DWORD reserved, void **out) {
	if (!out || !name) return E_BADPOINTER;
	*out = NULL;
	char path[4096];
	w2lin(name, path, sizeof path);
	size_t n = 0;
	uint8_t *b = slurp_file(path, &n);
	if (!b) return E_NOTFOUND;
	Doc *d = calloc(1, sizeof *d);
	d->path = strdup(path);
	return open_bytes(b, n, d, mode, out);
}
W(long, StgOpenStorageEx, const wchar16 *name, DWORD mode, DWORD fmt, DWORD attrs, void *opt, void *sec, const void *iid, void **out) { return w_StgOpenStorage(name, NULL, mode, NULL, 0, out); }
W(long, StgOpenStorageOnILockBytes, void *lb, void *priority, DWORD mode, void *snb, DWORD reserved, void **out) {
	if (!out || !lb) return E_BADPOINTER;
	*out = NULL;
	size_t n = 0;
	uint8_t *b = slurp_bytes(lb, &n);
	Doc *d = calloc(1, sizeof *d);
	unk_addref(lb);
	d->bytes = lb;
	return open_bytes(b, n, d, mode, out);
}
W(long, StgIsStorageFile, const wchar16 *name) {
	char path[4096], h[8];
	if (!name) return E_BADNAME;
	w2lin(name, path, sizeof path);
	int fd = open(path, O_RDONLY | O_CLOEXEC);
	if (fd < 0) return E_NOTFOUND;
	bool yes = read(fd, h, 8) == 8 && !memcmp(h, magic, 8);
	close(fd);
	return yes ? S_OK : S_FALSE;
}
W(long, StgIsStorageILockBytes, void *lb) {
	uint8_t h[8];
	uint32_t got = 0;
	if (!lb) return E_BADPOINTER;
	VT(lb, 3, long, void *, uint64_t, void *, uint32_t, uint32_t *)(lb, 0, h, 8, &got);
	return got == 8 && !memcmp(h, magic, 8) ? S_OK : S_FALSE;
}
W(long, StgSetTimes, const wchar16 *name, const uint64_t *c, const uint64_t *a, const uint64_t *m) { return S_OK; }
