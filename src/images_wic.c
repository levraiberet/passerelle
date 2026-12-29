// Decodeur d'images de Windows (WIC) et flux en memoire : la partie que les programmes utilisent pour charger leurs PNG.
// Lit PNG et BMP, convertit entre les formats a 24 et 32 bits, met a l'echelle, decoupe. Pas d'ecriture, ni JPEG, ni GIF, ni palettes.
#include "wnd.h"
#include <png.h>
#include <stddef.h>

#define OK 0
#define E_NOTIMPL ((long)0x80004001)
#define E_NOINTERFACE ((long)0x80004002)
#define E_POINTER ((long)0x80004003)
#define E_FAIL ((long)0x80004005)
#define E_MEMORY ((long)0x8007000e)
#define E_INVALID ((long)0x80070057)
#define E_FORMAT ((long)0x88982f80)   // WINCODEC_ERR_UNSUPPORTEDPIXELFORMAT
#define E_NOCODEC ((long)0x88982f50)  // WINCODEC_ERR_COMPONENTNOTFOUND
#define E_STATE ((long)0x88982f0c)    // WINCODEC_ERR_NOTINITIALIZED
#define F static WINAPI
typedef struct { uint32_t a; uint16_t b, c; uint8_t d[8]; } Guid;
#define G(...) &(const Guid){__VA_ARGS__}
#define WIC_TAIL 0xa8f2, 0x4877, {0xba, 0x0a, 0xfd, 0x2b, 0x66, 0x45, 0xfb, 0x94}
static bool same_id(const void *x, const Guid *g) { return x && !memcmp(x, g, 16); }

// --- flux ----------------------------------------------------------------------------------------------------
typedef struct Stream { struct StreamV {
	WINAPI long (*query)(struct Stream *, const void *, void **);
	WINAPI uint32_t (*addref)(struct Stream *), (*release)(struct Stream *);
	WINAPI long (*read)(struct Stream *, void *, uint32_t, uint32_t *);
	WINAPI long (*write)(struct Stream *, const void *, uint32_t, uint32_t *);
} const *v; } Stream;
typedef struct { const void *const *v; _Atomic int refs; uint8_t *d; uint64_t n, cap, at; } Mem;

// Tout ce qui reste a lire dans un flux du programme (256 Mo au plus).
static uint8_t *slurp(Stream *s, size_t *n) {
	uint8_t *d = NULL;
	size_t cap = 0;
	for (*n = 0;;) {
		if (*n == cap) {
			uint8_t *more = cap < 256u << 20 ? realloc(d, cap = cap ? cap * 2 : 65536) : NULL;
			if (!more) { free(d); return NULL; }
			d = more;
		}
		uint32_t k = 0;
		long r = s->v->read(s, d + *n, cap - *n, &k);
		if ((int32_t)r < 0 || !k || k > cap - *n) break;
		*n += k;
	}
	return d;
}
F long ms_query(Mem *m, const void *iid, void **out) {
	if (!out) return E_POINTER;
	*out = NULL;
	if (!same_id(iid, G(0, 0, 0, {0xc0, 0, 0, 0, 0, 0, 0, 0x46})) && !same_id(iid, G(0xc, 0, 0, {0xc0, 0, 0, 0, 0, 0, 0, 0x46})) && !same_id(iid, G(0x0c733a30, 0x2a1c, 0x11ce, {0xad, 0xe5, 0, 0xaa, 0, 0x44, 0x77, 0x3d}))
		&& !same_id(iid, G(0x135ff860, 0x22b7, 0x4ddf, {0xb0, 0xf6, 0x21, 0x8f, 0x4f, 0x29, 0x9a, 0x43}))) return E_NOINTERFACE;
	m->refs++;
	*out = m;
	return OK;
}
F uint32_t ms_addref(Mem *m) { return ++m->refs; }
F uint32_t ms_release(Mem *m) { int r = --m->refs; if (!r) { free(m->d); free(m); } return r; }
F long ms_read(Mem *m, void *o, uint32_t n, uint32_t *done) {
	uint64_t left = m->at < m->n ? m->n - m->at : 0;
	uint32_t k = n < left ? n : left;
	if (k) memcpy(o, m->d + m->at, k);
	m->at += k;
	if (done) *done = k;
	return k < n; // S_FALSE : fin du flux
}
static bool ms_room(Mem *m, uint64_t n) {
	if (n > 1u << 30) return false;
	if (n > m->cap) {
		uint64_t cap = n * 2 < 4096 ? 4096 : n * 2;
		uint8_t *d = realloc(m->d, cap);
		if (!d) return false;
		memset(d + m->cap, 0, cap - m->cap);
		m->d = d; m->cap = cap;
	}
	return true;
}
F long ms_write(Mem *m, const void *d, uint32_t n, uint32_t *done) {
	if (done) *done = 0;
	if (m->at > 1u << 30 || !ms_room(m, m->at + n)) return E_MEMORY;
	if (n) memcpy(m->d + m->at, d, n);
	m->at += n;
	if (m->at > m->n) m->n = m->at;
	if (done) *done = n;
	return OK;
}
F long ms_seek(Mem *m, int64_t to, DWORD from, uint64_t *now) {
	if (from > 2) return E_INVALID;
	int64_t p = to + (from == 1 ? (int64_t)m->at : from == 2 ? (int64_t)m->n : 0);
	if (p < 0) return (long)0x80030019;
	m->at = p;
	if (now) *now = p;
	return OK;
}
F long ms_resize(Mem *m, uint64_t n) {
	if (!ms_room(m, n)) return E_MEMORY;
	if (n < m->n) memset(m->d + n, 0, m->n - n);
	m->n = n;
	return OK;
}
F long ms_copyto(Mem *m, Stream *to, uint64_t n, uint64_t *in, uint64_t *out) {
	uint64_t left = m->at < m->n ? m->n - m->at : 0;
	uint32_t k = n < left ? n : left, w = 0;
	long r = k ? to->v->write(to, m->d + m->at, k, &w) : OK;
	m->at += k;
	if (in) *in = k;
	if (out) *out = w;
	return r;
}
F long ms_commit(Mem *m, DWORD f) { return OK; }
F long ms_revert(Mem *m) { return OK; }
F long ms_region(Mem *m, uint64_t a, uint64_t n, DWORD t) { return (long)0x80030001; }
F long ms_stat(Mem *m, void *st, DWORD f) { // STATSTG : nom, type (2 = flux), taille
	struct { wchar16 *name; uint32_t type; uint64_t size __attribute__((aligned(8))); uint64_t times[3]; uint32_t mode, locks; Guid c; uint32_t bits, res; } *s = st;
	memset(s, 0, sizeof *s);
	s->type = 2; s->size = m->n; s->mode = 2;
	return OK;
}
static Mem *mem_new(const void *d, size_t n);
F long ms_clone(Mem *m, void **out) { Mem *c = mem_new(m->d, m->n); *out = c; if (!c) return E_MEMORY; c->at = m->at; return OK; }
static long mem_set(Mem *m, uint8_t *d, size_t n) { if (!d) return E_FAIL; free(m->d); m->d = d; m->n = m->cap = n; m->at = 0; return OK; }
F long ms_from_stream(Mem *m, Stream *s) { size_t n; uint8_t *d = s ? slurp(s, &n) : NULL; return d ? mem_set(m, d, n) : E_INVALID; }
F long ms_from_file(Mem *m, const wchar16 *name, DWORD access) {
	if (access & 0x40000000) return E_NOTIMPL; // ecriture
	char path[4096];
	w2lin(name, path, sizeof path);
	FILE *f = fopen(path, "re");
	if (!f) return (long)0x80070002;
	long n = fseek(f, 0, SEEK_END) ? -1 : ftell(f);
	uint8_t *d = n >= 0 && n <= 256 << 20 ? malloc(n + 1) : NULL;
	rewind(f);
	if (d && fread(d, 1, n, f) != (size_t)n) { free(d); d = NULL; }
	fclose(f);
	return mem_set(m, d, n);
}
F long ms_from_mem(Mem *m, const uint8_t *p, DWORD n) { uint8_t *d = p ? malloc(n + 1) : NULL; if (d) memcpy(d, p, n); return mem_set(m, d, n); }
F long ms_from_region(Mem *m, Stream *s, uint64_t at, uint64_t max) { return E_NOTIMPL; }
static const void *const mem_v[] = {ms_query, ms_addref, ms_release, ms_read, ms_write, ms_seek, ms_resize, ms_copyto, ms_commit, ms_revert, ms_region, ms_region, ms_stat, ms_clone,
	ms_from_stream, ms_from_file, ms_from_mem, ms_from_region};
static Mem *mem_new(const void *d, size_t n) {
	Mem *m = calloc(1, sizeof *m);
	if (!m) return NULL;
	m->v = mem_v; m->refs = 1;
	if (n && ms_room(m, n)) { memcpy(m->d, d, n); m->n = n; }
	return m;
}
W(void *, SHCreateMemStream, const void *d, unsigned n) { return mem_new(d, d ? n : 0); }
EXPORT("shlwapi#12", w_SHCreateMemStream)

// --- images -----------------------------------------------------------------------------------------------------
enum { P_BGR24, P_RGB24, P_BGR, P_BGRA, P_PBGRA, P_RGBA, P_PRGBA, P_COUNT };
static const Guid formats[P_COUNT] = {
	[P_BGR24] = {0x6fddc324, 0x4e03, 0x4bfe, {0xb1, 0x85, 0x3d, 0x77, 0x76, 0x8d, 0xc9, 0x0c}}, [P_RGB24] = {0x6fddc324, 0x4e03, 0x4bfe, {0xb1, 0x85, 0x3d, 0x77, 0x76, 0x8d, 0xc9, 0x0d}},
	[P_BGR] = {0x6fddc324, 0x4e03, 0x4bfe, {0xb1, 0x85, 0x3d, 0x77, 0x76, 0x8d, 0xc9, 0x0e}}, [P_BGRA] = {0x6fddc324, 0x4e03, 0x4bfe, {0xb1, 0x85, 0x3d, 0x77, 0x76, 0x8d, 0xc9, 0x0f}},
	[P_PBGRA] = {0x6fddc324, 0x4e03, 0x4bfe, {0xb1, 0x85, 0x3d, 0x77, 0x76, 0x8d, 0xc9, 0x10}}, [P_RGBA] = {0xf5c7ad2d, 0x6a8d, 0x43dd, {0xa7, 0xa8, 0xa2, 0x99, 0x35, 0x26, 0x1a, 0xe9}},
	[P_PRGBA] = {0x3cc4a650, 0xa527, 0x4d37, {0xa9, 0x16, 0x31, 0x42, 0xc7, 0xeb, 0xed, 0xba}}};
static int format_of(const void *g) { for (int i = 0; i < P_COUNT; i++) if (same_id(g, &formats[i])) return i; return -1; }
static int bytes_of(int f) { return f <= P_RGB24 ? 3 : 4; }
enum { K_FRAME, K_BITMAP, K_CONVERTER, K_SCALER, K_CLIPPER, K_FLIP, K_COUNT };
typedef struct Img { const void *const *v; _Atomic int refs; int kind, w, h, fmt; double dx, dy; uint8_t *px; } Img; // px NULL : pas encore prepare
typedef struct { int x, y, w, h; } WicRect;
typedef struct Source { struct {
	void *base[3];
	WINAPI long (*size)(struct Source *, uint32_t *, uint32_t *);
	WINAPI long (*format)(struct Source *, Guid *);
	WINAPI long (*dpi)(struct Source *, double *, double *);
	WINAPI long (*palette)(struct Source *, void *);
	WINAPI long (*pixels)(struct Source *, const WicRect *, uint32_t, uint32_t, uint8_t *);
} const *v; } Source;
static const void *const *const img_v[K_COUNT];
static size_t stride_of(int w, int f) { return (size_t)w * bytes_of(f); }
static Img *img_new(int kind) { Img *g = calloc(1, sizeof *g); if (g) *g = (Img){.v = img_v[kind], .refs = 1, .kind = kind, .dx = 96, .dy = 96}; return g; }
static bool img_alloc(Img *g, int64_t w, int64_t h, int f) {
	if (w < 1 || h < 1 || w > 32768 || h > 32768 || w * h > 1 << 28) return false;
	uint8_t *px = calloc(h, stride_of(w, f));
	if (!px) return false;
	free(g->px);
	g->px = px; g->w = w; g->h = h; g->fmt = f;
	return true;
}
// Un point, d'un format a l'autre.
static void convert(const uint8_t *s, int sf, uint8_t *d, int df) {
	bool srgb = sf == P_RGB24 || sf >= P_RGBA, drgb = df == P_RGB24 || df >= P_RGBA;
	unsigned b = s[srgb ? 2 : 0], g = s[1], r = s[srgb ? 0 : 2], a = sf <= P_BGR ? 255 : s[3];
	bool sp = sf == P_PBGRA || sf == P_PRGBA, dp = df == P_PBGRA || df == P_PRGBA;
	if (dp && !sp) { b = (b * a + 127) / 255; g = (g * a + 127) / 255; r = (r * a + 127) / 255; }
	if (sp && !dp && a && a < 255) { b = imin(255, b * 255 / a); g = imin(255, g * 255 / a); r = imin(255, r * 255 / a); }
	d[drgb ? 2 : 0] = b; d[1] = g; d[drgb ? 0 : 2] = r;
	if (bytes_of(df) == 4) d[3] = df == P_BGR ? 255 : a;
}
// Reprend les points d'une source (la notre ou celle du programme) dans g ; f < 0 : garder le format.
static long pull(Img *g, Source *s, int f) {
	uint32_t w = 0, h = 0;
	Guid id;
	if (!s) return E_INVALID;
	long r = s->v->size(s, &w, &h);
	if ((int32_t)r < 0 || (int32_t)(r = s->v->format(s, &id)) < 0) return r;
	int sf = format_of(&id);
	if (sf < 0) return E_FORMAT;
	Img t = {0};
	if (!img_alloc(&t, w, h, sf)) return E_MEMORY;
	size_t st = stride_of(w, sf);
	r = s->v->pixels(s, NULL, st, st * h, t.px);
	if ((int32_t)r < 0) { free(t.px); return r; }
	s->v->dpi(s, &g->dx, &g->dy);
	if (f < 0) f = sf;
	if (f != sf) {
		Img o = {0};
		if (!img_alloc(&o, w, h, f)) { free(t.px); return E_MEMORY; }
		size_t n = (size_t)w * h;
		for (size_t i = 0; i < n; i++) convert(t.px + i * bytes_of(sf), sf, o.px + i * bytes_of(f), f);
		free(t.px);
		t = o;
	}
	free(g->px);
	g->px = t.px; g->w = w; g->h = h; g->fmt = f;
	return OK;
}
F long im_query(Img *g, const void *iid, void **out) {
	static const Guid own[K_COUNT] = {[K_FRAME] = {0x3b16811b, 0x6a43, 0x4ec9, {0xa8, 0x13, 0x3d, 0x93, 0x0c, 0x13, 0xb9, 0x40}}, [K_BITMAP] = {0x121, WIC_TAIL}, [K_CONVERTER] = {0x301, WIC_TAIL},
		[K_SCALER] = {0x302, WIC_TAIL}, [K_CLIPPER] = {0xe4fbcf03, 0x223d, 0x4e81, {0x93, 0x33, 0xd6, 0x35, 0x55, 0x6d, 0xd1, 0xb5}}, [K_FLIP] = {0x5009834f, 0x2d6a, 0x41ce, {0x9e, 0x1b, 0x17, 0xc5, 0xaf, 0xf7, 0xa7, 0x82}}};
	if (!out) return E_POINTER;
	*out = NULL;
	if (!same_id(iid, G(0, 0, 0, {0xc0, 0, 0, 0, 0, 0, 0, 0x46})) && !same_id(iid, G(0x120, WIC_TAIL)) && !same_id(iid, &own[g->kind])) return E_NOINTERFACE;
	g->refs++;
	*out = g;
	return OK;
}
F uint32_t im_addref(Img *g) { return ++g->refs; }
F uint32_t im_release(Img *g) { int r = --g->refs; if (!r) { free(g->px); free(g); } return r; }
F long im_size(Img *g, uint32_t *w, uint32_t *h) { if (!w || !h) return E_INVALID; if (!g->px) return E_STATE; *w = g->w; *h = g->h; return OK; }
F long im_format(Img *g, Guid *f) { if (!f) return E_INVALID; if (!g->px) return E_STATE; *f = formats[g->fmt]; return OK; }
F long im_dpi(Img *g, double *x, double *y) { if (!x || !y) return E_INVALID; *x = g->dx; *y = g->dy; return OK; }
F long im_palette(Img *g, void *p) { return (long)0x88982f45; } // WINCODEC_ERR_PALETTEUNAVAILABLE
F long im_pixels(Img *g, const WicRect *a, uint32_t stride, uint32_t size, uint8_t *out) {
	if (!g->px) return E_STATE;
	WicRect r = a ? *a : (WicRect){0, 0, g->w, g->h};
	if (!out || r.x < 0 || r.y < 0 || r.w < 1 || r.h < 1 || r.w > g->w - r.x || r.h > g->h - r.y) return E_INVALID;
	size_t row = stride_of(r.w, g->fmt);
	if (stride < row || (uint64_t)stride * (r.h - 1) + row > size) return (long)0x88982f8c; // tampon trop petit
	for (int y = 0; y < r.h; y++) memcpy(out + (size_t)y * stride, g->px + (r.y + y) * stride_of(g->w, g->fmt) + r.x * bytes_of(g->fmt), row);
	return OK;
}
F long fr_metadata(Img *g, void **o) { if (o) *o = NULL; return (long)0x88982f81; }
F long fr_contexts(Img *g, unsigned n, void **c, unsigned *count) { if (count) *count = 0; return OK; }
F long fr_thumb(Img *g, void **o) { if (o) *o = NULL; return (long)0x88982f44; }

// Verrou : montre directement les points de l'image.
typedef struct { const void *const *v; _Atomic int refs; Img *g; WicRect r; } Lock;
F long lk_query(Lock *l, const void *iid, void **out) {
	*out = NULL;
	if (!same_id(iid, G(0, 0, 0, {0xc0, 0, 0, 0, 0, 0, 0, 0x46})) && !same_id(iid, G(0x123, WIC_TAIL))) return E_NOINTERFACE;
	l->refs++; *out = l;
	return OK;
}
F uint32_t lk_addref(Lock *l) { return ++l->refs; }
F uint32_t lk_release(Lock *l) { int r = --l->refs; if (!r) { im_release(l->g); free(l); } return r; }
F long lk_size(Lock *l, uint32_t *w, uint32_t *h) { *w = l->r.w; *h = l->r.h; return OK; }
F long lk_stride(Lock *l, uint32_t *s) { *s = stride_of(l->g->w, l->g->fmt); return OK; }
F long lk_data(Lock *l, uint32_t *n, uint8_t **p) {
	size_t st = stride_of(l->g->w, l->g->fmt);
	*n = st * (l->r.h - 1) + stride_of(l->r.w, l->g->fmt);
	*p = l->g->px + l->r.y * st + l->r.x * bytes_of(l->g->fmt);
	return OK;
}
F long lk_format(Lock *l, Guid *f) { return im_format(l->g, f); }
static const void *const lock_v[] = {lk_query, lk_addref, lk_release, lk_size, lk_stride, lk_data, lk_format};
F long bm_lock(Img *g, const WicRect *a, DWORD flags, void **out) {
	WicRect r = a ? *a : (WicRect){0, 0, g->w, g->h};
	if (!out) return E_POINTER;
	*out = NULL;
	if (r.x < 0 || r.y < 0 || r.w < 1 || r.h < 1 || r.w > g->w - r.x || r.h > g->h - r.y) return E_INVALID;
	Lock *l = calloc(1, sizeof *l);
	if (!l) return E_MEMORY;
	*l = (Lock){lock_v, 1, g, r};
	g->refs++;
	*out = l;
	return OK;
}
F long bm_setpalette(Img *g, void *p) { return E_NOTIMPL; }
F long bm_setdpi(Img *g, double x, double y) { g->dx = x; g->dy = y; return OK; }

F long cv_init(Img *g, Source *s, const void *to, DWORD dither, void *palette, double threshold, DWORD kind) { int f = format_of(to); return f < 0 ? E_FORMAT : pull(g, s, f); }
F long cv_can(Img *g, const void *from, const void *to, BOOL *yes) { if (!yes) return E_INVALID; *yes = format_of(from) >= 0 && format_of(to) >= 0; return OK; }
F long sc_init(Img *g, Source *s, uint32_t w, uint32_t h, DWORD mode) { // moyenne des points couverts, toujours en opacite deja multipliee
	Img t = {0};
	long r = pull(&t, s, -1);
	if (r) return r;
	int f = t.fmt, n = bytes_of(f);
	if (!img_alloc(g, w, h, f)) { free(t.px); return E_INVALID; }
	for (int y = 0; y < g->h; y++) for (int x = 0; x < g->w; x++) {
		int x0 = (int64_t)x * t.w / g->w, x1 = imax(x0 + 1, (int64_t)(x + 1) * t.w / g->w), y0 = (int64_t)y * t.h / g->h, y1 = imax(y0 + 1, (int64_t)(y + 1) * t.h / g->h);
		if (!mode) { x1 = x0 + 1; y1 = y0 + 1; }
		uint64_t sum[4] = {0}, c = (uint64_t)(x1 - x0) * (y1 - y0);
		bool straight = f == P_BGRA || f == P_RGBA;
		for (int v = y0; v < y1; v++) for (int u = x0; u < x1; u++) {
			const uint8_t *p = t.px + ((size_t)v * t.w + u) * n;
			for (int k = 0; k < n; k++) sum[k] += straight && k < 3 ? p[k] * p[3] : p[k];
		}
		uint8_t *o = g->px + ((size_t)y * g->w + x) * n;
		for (int k = 0; k < n; k++) o[k] = straight && k < 3 ? (sum[3] ? sum[k] / sum[3] : 0) : sum[k] / c;
	}
	g->dx = t.dx; g->dy = t.dy;
	free(t.px);
	return OK;
}
F long cl_init(Img *g, Source *s, const WicRect *a) {
	Img t = {0};
	long r = a ? pull(&t, s, -1) : E_INVALID;
	if (r) return r;
	if (a->x < 0 || a->y < 0 || a->w < 1 || a->h < 1 || a->w > t.w - a->x || a->h > t.h - a->y || !img_alloc(g, a->w, a->h, t.fmt)) r = E_INVALID;
	else for (int y = 0; y < a->h; y++) memcpy(g->px + y * stride_of(a->w, t.fmt), t.px + (a->y + y) * stride_of(t.w, t.fmt) + a->x * bytes_of(t.fmt), stride_of(a->w, t.fmt));
	free(t.px);
	return r;
}
F long fl_init(Img *g, Source *s, DWORD how) { // 1, 2, 3 : quarts de tour a droite ; 8 : miroir horizontal ; 16 : vertical
	Img t = {0};
	long r = pull(&t, s, -1);
	if (r) return r;
	int q = how & 3, n = bytes_of(t.fmt);
	if (!img_alloc(g, q & 1 ? t.h : t.w, q & 1 ? t.w : t.h, t.fmt)) { free(t.px); return E_MEMORY; }
	for (int y = 0; y < g->h; y++) for (int x = 0; x < g->w; x++) {
		int a = how & 8 ? g->w - 1 - x : x, b = how & 16 ? g->h - 1 - y : y;
		int u = q == 0 ? a : q == 1 ? b : q == 2 ? t.w - 1 - a : t.w - 1 - b, v = q == 0 ? b : q == 1 ? t.h - 1 - a : q == 2 ? t.h - 1 - b : a;
		memcpy(g->px + ((size_t)y * g->w + x) * n, t.px + ((size_t)v * t.w + u) * n, n);
	}
	free(t.px);
	return OK;
}
#define SOURCE im_query, im_addref, im_release, im_size, im_format, im_dpi, im_palette, im_pixels
static const void *const *const img_v[K_COUNT] = {
	[K_FRAME] = (const void *const[]){SOURCE, fr_metadata, fr_contexts, fr_thumb}, [K_BITMAP] = (const void *const[]){SOURCE, bm_lock, bm_setpalette, bm_setdpi},
	[K_CONVERTER] = (const void *const[]){SOURCE, cv_init, cv_can}, [K_SCALER] = (const void *const[]){SOURCE, sc_init},
	[K_CLIPPER] = (const void *const[]){SOURCE, cl_init}, [K_FLIP] = (const void *const[]){SOURCE, fl_init}};

// --- decodeur ---------------------------------------------------------------------------------------------------
typedef struct { const void *const *v; _Atomic int refs; Img *g; bool png; } Decoder;
static long decode(Decoder *d, const uint8_t *p, size_t n) {
	Img *g = img_new(K_FRAME);
	if (!g) return E_MEMORY;
	long r = E_NOCODEC;
	if (n > 8 && !memcmp(p, "\x89PNG\r\n\x1a\n", 8)) {
		png_image im = {.version = PNG_IMAGE_VERSION};
		r = (long)0x88982f60; // image abimee
		if (png_image_begin_read_from_memory(&im, p, n)) {
			im.format = PNG_FORMAT_BGRA;
			if (img_alloc(g, im.width, im.height, P_BGRA) && png_image_finish_read(&im, NULL, g->px, 0, NULL)) r = OK;
			png_image_free(&im);
		}
		d->png = true;
	} else if (n > 54 && p[0] == 'B' && p[1] == 'M') {
		uint32_t at;
		memcpy(&at, p + 10, 4);
		uint8_t *c = malloc(n);
		if (c) memcpy(c, p + 14, n - 14); // en-tete aligne
		Gdi *b = c && at >= 54 && at < n ? bitmap_dib(c, n - 14, at - 14) : NULL;
		r = E_FAIL;
		if (b && img_alloc(g, b->w, b->h, P_BGR)) { memcpy(g->px, b->px, (size_t)b->w * b->h * 4); r = OK; }
		if (b) w_DeleteObject(b);
		free(c);
	}
	if (r) { im_release(g); return r; }
	if (d->g) im_release(d->g);
	d->g = g;
	return OK;
}
F long dc_query(Decoder *d, const void *iid, void **out) {
	*out = NULL;
	if (!same_id(iid, G(0, 0, 0, {0xc0, 0, 0, 0, 0, 0, 0, 0x46})) && !same_id(iid, G(0x9edde9e7, 0x8dee, 0x47ea, {0x99, 0xdf, 0xe6, 0xfa, 0xf2, 0xed, 0x44, 0xbf}))) return E_NOINTERFACE;
	d->refs++; *out = d;
	return OK;
}
F uint32_t dc_addref(Decoder *d) { return ++d->refs; }
F uint32_t dc_release(Decoder *d) { int r = --d->refs; if (!r) { if (d->g) im_release(d->g); free(d); } return r; }
F long dc_can(Decoder *d, Stream *s, DWORD *what) { *what = 0xb; return OK; }
F long dc_init(Decoder *d, Stream *s, DWORD cache) { size_t n; uint8_t *p = s ? slurp(s, &n) : NULL; long r = p ? decode(d, p, n) : E_INVALID; free(p); return r; }
F long dc_container(Decoder *d, Guid *g) {
	*g = d->png ? (Guid){0x1b7cfaf4, 0x713f, 0x473c, {0xbb, 0xcd, 0x61, 0x37, 0x42, 0x5f, 0xae, 0xaf}} : (Guid){0x0af1d87e, 0xfcfe, 0x4188, {0xbd, 0xeb, 0xa7, 0x90, 0x64, 0x71, 0xcb, 0xe3}};
	return OK;
}
F long dc_none(Decoder *d, void **o) { if (o) *o = NULL; return (long)0x88982f81; } // operation absente
F long dc_palette(Decoder *d, void *p) { return (long)0x88982f45; }
F long dc_contexts(Decoder *d, unsigned n, void **c, unsigned *count) { if (count) *count = 0; return OK; }
F long dc_count(Decoder *d, unsigned *n) { *n = d->g ? 1 : 0; return OK; }
F long dc_frame(Decoder *d, unsigned i, void **out) { *out = NULL; if (!d->g) return E_STATE; if (i) return (long)0x88982f62; d->g->refs++; *out = d->g; return OK; }
static const void *const dec_v[] = {dc_query, dc_addref, dc_release, dc_can, dc_init, dc_container, dc_none, dc_palette, dc_none, dc_none, dc_contexts, dc_none, dc_count, dc_frame};
static long decoder(const uint8_t *p, size_t n, void **out) {
	Decoder *d = calloc(1, sizeof *d);
	if (!d) return E_MEMORY;
	d->v = dec_v; d->refs = 1;
	long r = p ? decode(d, p, n) : OK;
	if (r) dc_release(d); else *out = d;
	return r;
}

// --- fabrique : un seul objet, jamais libere --------------------------------------------------------------------------
typedef struct { const void *const *v; } Factory;
F long fa_query(Factory *f, const void *iid, void **out) {
	*out = NULL;
	if (!same_id(iid, G(0, 0, 0, {0xc0, 0, 0, 0, 0, 0, 0, 0x46})) && !same_id(iid, G(0xec5ec8a9, 0xc395, 0x4314, {0x9c, 0x77, 0x54, 0xd7, 0xa9, 0x35, 0xff, 0x70}))) return E_NOINTERFACE;
	*out = f;
	return OK;
}
F uint32_t fa_refs(Factory *f) { return 1; }
F long fa_file(Factory *f, const wchar16 *name, const void *vendor, DWORD access, DWORD cache, void **out) {
	*out = NULL;
	Mem *m = mem_new(NULL, 0);
	if (!m) return E_MEMORY;
	long r = ms_from_file(m, name, access & ~0x40000000u);
	if (!r) r = decoder(m->d, m->n, out);
	ms_release(m);
	return r;
}
F long fa_stream(Factory *f, Stream *s, const void *vendor, DWORD cache, void **out) {
	*out = NULL;
	size_t n;
	uint8_t *p = s ? slurp(s, &n) : NULL;
	long r = p ? decoder(p, n, out) : E_INVALID;
	free(p);
	return r;
}
F long fa_handle(Factory *f, uintptr_t h, const void *vendor, DWORD cache, void **out) { *out = NULL; return E_NOTIMPL; }
F long fa_one(Factory *f, void **out) { *out = NULL; return E_NOTIMPL; }
F long fa_two(Factory *f, const void *a, void **out) { *out = NULL; return E_NOCODEC; }
F long fa_three(Factory *f, const void *a, const void *b, void **out) { *out = NULL; return E_NOCODEC; }
F long fa_decoder(Factory *f, const void *container, const void *vendor, void **out) {
	*out = NULL;
	return same_id(container, G(0x1b7cfaf4, 0x713f, 0x473c, {0xbb, 0xcd, 0x61, 0x37, 0x42, 0x5f, 0xae, 0xaf})) || same_id(container, G(0x0af1d87e, 0xfcfe, 0x4188, {0xbd, 0xeb, 0xa7, 0x90, 0x64, 0x71, 0xcb, 0xe3})) ? decoder(NULL, 0, out) : E_NOCODEC;
}
static long give(int kind, void **out) { return (*out = img_new(kind)) ? OK : E_MEMORY; }
F long fa_converter(Factory *f, void **out) { return give(K_CONVERTER, out); }
F long fa_scaler(Factory *f, void **out) { return give(K_SCALER, out); }
F long fa_clipper(Factory *f, void **out) { return give(K_CLIPPER, out); }
F long fa_flip(Factory *f, void **out) { return give(K_FLIP, out); }
F long fa_newstream(Factory *f, void **out) { return (*out = mem_new(NULL, 0)) ? OK : E_MEMORY; }
static long bitmap_new(int64_t w, int64_t h, int fmt, Img **out) {
	*out = NULL;
	if (fmt < 0) return E_FORMAT;
	Img *g = img_new(K_BITMAP);
	if (!g || !img_alloc(g, w, h, fmt)) { if (g) im_release(g); return E_INVALID; }
	*out = g;
	return OK;
}
F long fa_bitmap(Factory *f, uint32_t w, uint32_t h, const void *fmt, DWORD opt, Img **out) { return bitmap_new(w, h, format_of(fmt), out); }
F long fa_copy(Factory *f, Source *s, DWORD opt, Img **out) {
	*out = NULL;
	Img *g = img_new(K_BITMAP);
	long r = g ? pull(g, s, -1) : E_MEMORY;
	if (!r) *out = g; else if (g) im_release(g);
	return r;
}
F long fa_part(Factory *f, Source *s, uint32_t x, uint32_t y, uint32_t w, uint32_t h, Img **out) {
	*out = NULL;
	Img *g = img_new(K_BITMAP);
	WicRect a = {x, y, w, h};
	long r = g ? cl_init(g, s, &a) : E_MEMORY;
	if (!r) *out = g; else if (g) im_release(g);
	return r;
}
F long fa_memory(Factory *f, uint32_t w, uint32_t h, const void *fmt, uint32_t stride, uint32_t size, const uint8_t *d, Img **out) {
	long r = bitmap_new(w, h, format_of(fmt), out);
	if (r) return r;
	size_t row = stride_of(w, (*out)->fmt);
	if (!d || stride < row || (uint64_t)stride * (h - 1) + row > size) { im_release(*out); *out = NULL; return E_INVALID; }
	for (uint32_t y = 0; y < h; y++) memcpy((*out)->px + y * row, d + (size_t)y * stride, row);
	return OK;
}
static long from_gdi(Gdi *b, int fmt, Img **out) {
	*out = NULL;
	if ((uintptr_t)b < 0x10000 || b->type != O_BITMAP || !b->px) return E_INVALID;
	dib_pull(b);
	long r = bitmap_new(b->w, b->h, fmt, out);
	if (!r) memcpy((*out)->px, b->px, (size_t)b->w * b->h * 4);
	return r;
}
F long fa_hbitmap(Factory *f, Gdi *b, void *palette, DWORD alpha, Img **out) { return from_gdi(b, alpha == 0 ? P_BGRA : alpha == 1 ? P_PBGRA : P_BGR, out); }
F long fa_hicon(Factory *f, Gdi *b, Img **out) { return from_gdi(b, P_BGRA, out); }
F long fa_enum(Factory *f, DWORD types, DWORD opt, void **out) { *out = NULL; return E_NOTIMPL; }
static const void *const fac_v[] = {fa_query, fa_refs, fa_refs, fa_file, fa_stream, fa_handle, fa_two, fa_decoder, fa_three, fa_one, fa_converter, fa_scaler, fa_clipper, fa_flip, fa_newstream, fa_one, fa_one,
	fa_bitmap, fa_copy, fa_part, fa_memory, fa_hbitmap, fa_hicon, fa_enum, fa_two, fa_two, fa_three, fa_three};
static Factory factory = {fac_v};
// Vrai si la classe demandee est la fabrique d'images ; le resultat est alors dans r.
bool wic_create(const void *clsid, const void *iid, void **out, long *r) {
	if (!same_id(clsid, G(0xcacaf262, 0x9370, 0x4615, {0xa1, 0x3b, 0x9f, 0x55, 0x39, 0xda, 0x4c, 0x0a})) && !same_id(clsid, G(0x317d06e8, 0x5f24, 0x433d, {0xbd, 0xf7, 0x79, 0xce, 0x68, 0xd8, 0xab, 0xc2}))) return false;
	*r = fa_query(&factory, iid, out);
	return true;
}
W(long, WICCreateImagingFactory_Proxy, unsigned version, void **out) { if (!out) return E_POINTER; *out = &factory; return OK; }
W(long, WICConvertBitmapSource, const void *to, Source *s, Img **out) {
	if (!out) return E_POINTER;
	*out = NULL;
	Img *g = img_new(K_CONVERTER);
	int f = format_of(to);
	long r = !g ? E_MEMORY : f < 0 ? E_FORMAT : pull(g, s, f);
	if (!r) *out = g; else if (g) im_release(g);
	return r;
}
