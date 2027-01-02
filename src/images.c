// Listes d'images (comctl32) : des vignettes de meme taille, gardees en ARGB deja multiplie par l'opacite.
#include "wnd.h"
#include <stddef.h>

#define MAGIC 0x4c494d47
#define NONE 0xffffffffu
#define DEFAULT 0xff000000u
typedef struct ImgList {
	uint32_t magic;
	int cx, cy, n, cap;
	uint32_t bk;       // COLORREF, NONE = transparent
	unsigned flags;
	int over[16];      // superpositions, a partir de 1
	uint32_t *px;      // vignettes l'une apres l'autre
	Gdi *vue;          // bitmap rendu par ImageList_GetImageInfo
} ImgList;

static ImgList *list(void *p) { ImgList *l = p; return (uintptr_t)l >= 0x10000 && l->magic == MAGIC ? l : NULL; }
static size_t cell(const ImgList *l) { return (size_t)l->cx * l->cy; }
static bool grow(ImgList *l, int n) {
	if (n < 0 || n > 65536) return false;
	if (n > l->cap) {
		int cap = imax(n, l->cap * 2);
		uint32_t *px = realloc(l->px, cap * cell(l) * 4);
		if (!px) return false;
		l->px = px;
		l->cap = cap;
	}
	if (n > l->n) memset(l->px + l->n * cell(l), 0, (n - l->n) * cell(l) * 4);
	l->n = n;
	return true;
}
static bool is_bitmap(const Gdi *g) { return (uintptr_t)g >= 0x10000 && g->type == O_BITMAP && g->px; }

// Copie une case d'une image. mask : blanc = transparent ; key : couleur transparente (NONE = aucune).
static void take(ImgList *l, int at, const Gdi *g, int sx, int sy, const Gdi *mask, uint32_t key) {
	uint32_t *o = l->px + at * cell(l);
	bool alpha = false, straight = false;
	for (int y = 0; y < l->cy && !mask && key == NONE; y++) for (int x = 0; x < l->cx; x++) {
		if (sx + x >= g->w || sy + y >= g->h) continue;
		uint32_t c = g->px[(size_t)(sy + y) * g->w + sx + x], a = c >> 24;
		if (a) alpha = true;
		if ((c >> 16 & 255) > a || (c >> 8 & 255) > a || (c & 255) > a) straight = true;
	}
	for (int y = 0; y < l->cy; y++) for (int x = 0; x < l->cx; x++, o++) {
		*o = 0;
		if (sx + x >= g->w || sy + y >= g->h) continue;
		size_t i = (size_t)(sy + y) * g->w + sx + x;
		uint32_t c = g->px[i], a = c >> 24;
		if (alpha) *o = !straight ? c : a << 24 | (c >> 16 & 255) * a / 255 << 16 | (c >> 8 & 255) * a / 255 << 8 | (c & 255) * a / 255;
		else if (mask && sx + x < mask->w && sy + y < mask->h && mask->px[(size_t)(sy + y) * mask->w + sx + x] & 0xffffff) continue;
		else if (key == NONE || (c & 0xffffff) != key) *o = c | 0xff000000;
	}
}
static int add(ImgList *l, Gdi *g, Gdi *mask, uint32_t key) {
	if (!l || !is_bitmap(g)) return -1;
	dib_pull(g);
	if (is_bitmap(mask)) dib_pull(mask); else mask = NULL;
	int first = l->n, n = g->w / l->cx;
	if (n < 1 || !grow(l, first + n)) return -1;
	for (int i = 0; i < n; i++) take(l, first + i, g, i * l->cx, 0, mask, key);
	return first;
}
W(void *, ImageList_Create, int cx, int cy, unsigned flags, int first, int more) {
	if (cx < 1 || cy < 1 || cx > 1024 || cy > 1024) return NULL;
	ImgList *l = calloc(1, sizeof *l);
	*l = (ImgList){.magic = MAGIC, .cx = cx, .cy = cy, .bk = NONE, .flags = flags};
	for (int i = 0; i < 16; i++) l->over[i] = -1;
	return l;
}
W(BOOL, ImageList_Destroy, void *p) { ImgList *l = list(p); if (!l) return 0; l->magic = 0; if (l->vue) w_DeleteObject(l->vue); free(l->px); free(l); return 1; }
// Bitmap des ressources (ou fichier) decoupe en vignettes de cx points de large.
W(void *, ImageList_LoadImageW, void *inst, const wchar16 *name, int cx, int grow_, uint32_t mask, unsigned type, unsigned flags) {
	extern WINAPI Gdi *w_LoadImageW(void *, const wchar16 *, unsigned, int, int, unsigned);
	Gdi *g = w_LoadImageW(inst, name, type, 0, 0, flags);
	if (!is_bitmap(g)) return NULL;
	if (cx <= 0) cx = g->h;
	ImgList *l = w_ImageList_Create(cx, g->h, 0x21, 0, grow_);
	if (l) {
		dib_pull(g);
		add(l, g, NULL, type != 0 || mask == NONE ? NONE : (mask == DEFAULT ? g->px[0] : colorref(mask)) & 0xffffff);
	}
	w_DeleteObject(g);
	return l;
}
W(void *, ImageList_LoadImageA, void *inst, const char *name, int cx, int grow_, uint32_t mask, unsigned type, unsigned flags) {
	wchar16 *k = (uintptr_t)name >= 0x10000 ? u16dup(name) : NULL;
	void *l = w_ImageList_LoadImageW(inst, k ? k : (const wchar16 *)name, cx, grow_, mask, type, flags);
	free(k);
	return l;
}
ALIAS(ImageList_LoadImage, w_ImageList_LoadImageA)
W(int, ImageList_Add, void *p, Gdi *g, Gdi *mask) { return add(list(p), g, mask, NONE); }
W(int, ImageList_AddMasked, void *p, Gdi *g, uint32_t c) {
	if (!is_bitmap(g)) return -1;
	dib_pull(g);
	return add(list(p), g, NULL, c == NONE ? NONE : (c == DEFAULT ? g->px[0] : colorref(c)) & 0xffffff);
}
W(BOOL, ImageList_Replace, void *p, int i, Gdi *g, Gdi *mask) {
	ImgList *l = list(p);
	if (!l || i < 0 || i >= l->n || !is_bitmap(g)) return 0;
	dib_pull(g);
	if (is_bitmap(mask)) dib_pull(mask); else mask = NULL;
	take(l, i, g, 0, 0, mask, NONE);
	return 1;
}
W(int, ImageList_ReplaceIcon, void *p, int i, Gdi *g) {
	ImgList *l = list(p);
	if (!l || i >= l->n) return -1;
	if (i < 0) { i = l->n; if (!grow(l, i + 1)) return -1; }
	uint32_t *o = l->px + i * cell(l);
	memset(o, 0, cell(l) * 4);
	if (!is_bitmap(g)) return i;
	for (int y = 0; y < l->cy; y++) for (int x = 0; x < l->cx; x++, o++) { // moyenne des points couverts
		int x0 = x * g->w / l->cx, x1 = imax(x0 + 1, (x + 1) * g->w / l->cx), y0 = y * g->h / l->cy, y1 = imax(y0 + 1, (y + 1) * g->h / l->cy);
		uint32_t s[4] = {0}, n = (x1 - x0) * (y1 - y0);
		for (int v = y0; v < y1; v++) for (int u = x0; u < x1; u++) for (int k = 0; k < 4; k++) s[k] += g->px[(size_t)v * g->w + u] >> 8 * k & 255;
		for (int k = 0; k < 4; k++) *o |= s[k] / n << 8 * k;
	}
	return i;
}
typedef struct { Gdi *image, *mask; int r1, r2; WRect rc; } ImageInfo;
W(BOOL, ImageList_GetImageInfo, void *p, int i, ImageInfo *out) { // la bande : une colonne de vignettes
	ImgList *l = list(p);
	if (!l || i < 0 || i >= l->n || !out) return 0;
	if (l->vue) w_DeleteObject(l->vue);
	extern WINAPI Gdi *w_CreateBitmap(int, int, unsigned, unsigned, const uint8_t *);
	l->vue = w_CreateBitmap(l->cx, l->cy * l->n, 1, 32, (const uint8_t *)l->px);
	*out = (ImageInfo){.image = l->vue, .rc = {0, i * l->cy, l->cx, (i + 1) * l->cy}};
	return l->vue != NULL;
}
W(int, ImageList_GetImageCount, void *p) { ImgList *l = list(p); return l ? l->n : 0; }
W(BOOL, ImageList_SetImageCount, void *p, unsigned n) { ImgList *l = list(p); return l && n <= 65536 && grow(l, n); }
W(BOOL, ImageList_Remove, void *p, int i) {
	ImgList *l = list(p);
	if (!l || i >= l->n) return 0;
	if (i < 0) { l->n = 0; return 1; }
	memmove(l->px + i * cell(l), l->px + (i + 1) * cell(l), (l->n - i - 1) * cell(l) * 4);
	l->n--;
	return 1;
}
W(BOOL, ImageList_Copy, void *dst, int i, void *src, int j, unsigned swap) {
	ImgList *l = list(dst);
	if (!l || dst != src || i < 0 || j < 0 || i >= l->n || j >= l->n) return 0;
	uint32_t *a = l->px + i * cell(l), *b = l->px + j * cell(l);
	for (size_t k = 0; k < cell(l); k++) { uint32_t t = a[k]; a[k] = b[k]; if (swap & 1) b[k] = t; }
	return 1;
}
W(void *, ImageList_Duplicate, void *p) {
	ImgList *l = list(p), *o;
	if (!l || !(o = w_ImageList_Create(l->cx, l->cy, l->flags, 0, 0))) return NULL;
	memcpy(o->over, l->over, sizeof o->over);
	o->bk = l->bk;
	if (l->n && grow(o, l->n)) memcpy(o->px, l->px, l->n * cell(l) * 4);
	return o;
}
W(uint32_t, ImageList_SetBkColor, void *p, uint32_t c) { ImgList *l = list(p); if (!l) return NONE; uint32_t old = l->bk; l->bk = c; return old; }
W(uint32_t, ImageList_GetBkColor, void *p) { ImgList *l = list(p); return l ? l->bk : NONE; }
W(BOOL, ImageList_GetIconSize, void *p, int *cx, int *cy) { ImgList *l = list(p); if (!l) return 0; if (cx) *cx = l->cx; if (cy) *cy = l->cy; return 1; }
W(BOOL, ImageList_SetIconSize, void *p, int cx, int cy) {
	ImgList *l = list(p);
	if (!l || cx < 1 || cy < 1 || cx > 1024 || cy > 1024) return 0;
	free(l->px);
	l->px = NULL; l->n = l->cap = 0; l->cx = cx; l->cy = cy;
	return 1;
}
W(BOOL, ImageList_SetOverlayImage, void *p, int i, int o) { ImgList *l = list(p); if (!l || o < 1 || o > 15 || i >= l->n) return 0; l->over[o] = i; return 1; }

// --- dessin -----------------------------------------------------------------------------------------------
static void put(ImgList *l, int i, DC *d, int x, int y, int w, int h, int sx, int sy, unsigned state) {
	if (i < 0 || i >= l->n) return;
	uint32_t *px = l->px + i * cell(l), *grey = NULL;
	if (state & 4 && (grey = malloc(cell(l) * 4))) { // ILS_SATURATE : bouton indisponible
		for (size_t k = 0; k < cell(l); k++) {
			uint32_t c = px[k], a = c >> 24, v = ((c >> 16 & 255) * 77 + (c >> 8 & 255) * 151 + (c & 255) * 28) >> 8;
			a /= 2; v /= 2;
			grey[k] = a << 24 | v * 0x10101;
		}
		px = grey;
	}
	DC *s = dc_new();
	s->memory = true;
	s->px = px; s->w = l->cx; s->h = l->cy; s->clip = rect(0, 0, l->cx, l->cy);
	w_AlphaBlend(d, x, y, w, h, s, sx, sy, w, h, 0x01ff0000);
	dc_free(s);
	free(grey);
}
static BOOL draw(ImgList *l, int i, DC *d, int x, int y, int w, int h, int sx, int sy, uint32_t bk, unsigned style, unsigned state) {
	if (!l || !d || i < 0 || i >= l->n || sx < 0 || sy < 0) return 0;
	if (w <= 0) w = l->cx;
	if (h <= 0) h = l->cy;
	w = imin(w, l->cx - sx);
	h = imin(h, l->cy - sy);
	if (w <= 0 || h <= 0) return 0;
	if (bk == DEFAULT) bk = l->bk;
	if (bk != NONE && !(style & 1)) dc_fill(d, x, y, w, h, colorref(bk));
	put(l, i, d, x, y, w, h, sx, sy, state);
	if (style >> 8 & 15) put(l, l->over[style >> 8 & 15], d, x, y, w, h, sx, sy, state);
	return 1;
}
W(BOOL, ImageList_Draw, void *p, int i, DC *d, int x, int y, unsigned style) { return draw(list(p), i, d, x, y, 0, 0, 0, 0, DEFAULT, style, 0); }
void w_ImageList_DrawState(void *p, int i, DC *d, int x, int y, bool off) { draw(list(p), i, d, x, y, 0, 0, 0, 0, NONE, 1, off ? 4 : 0); }
W(BOOL, ImageList_DrawEx, void *p, int i, DC *d, int x, int y, int cx, int cy, uint32_t bk, uint32_t fg, unsigned style) { return draw(list(p), i, d, x, y, cx, cy, 0, 0, bk, style, 0); }
typedef struct { uint32_t size; void *list; int i; DC *dc; int x, y, cx, cy, sx, sy; uint32_t bk, fg; unsigned style, rop, state, frame; uint32_t effect; } DrawParams;
W(BOOL, ImageList_DrawIndirect, const DrawParams *p) {
	if (!p || p->size < offsetof(DrawParams, state)) return 0;
	return draw(list(p->list), p->i, p->dc, p->x, p->y, p->cx, p->cy, p->sx, p->sy, p->bk, p->style, p->size >= offsetof(DrawParams, frame) ? p->state : 0);
}
W(Gdi *, ImageList_GetIcon, void *p, int i, unsigned style) {
	ImgList *l = list(p);
	Gdi *g = l && i >= 0 && i < l->n ? w_CreateCompatibleBitmap(NULL, l->cx, l->cy) : NULL;
	if (g) memcpy(g->px, l->px + i * cell(l), cell(l) * 4);
	return g;
}
// Deplacement a la souris : l'image qui suit le pointeur n'est pas montree, le reste du geste marche.
W(BOOL, ImageList_BeginDrag, void *p, int i, int x, int y) { return list(p) != NULL; }
W(void, ImageList_EndDrag, void) {}
W(BOOL, ImageList_DragEnter, HWND h, int x, int y) { return 1; }
W(BOOL, ImageList_DragLeave, HWND h) { return 1; }
W(BOOL, ImageList_DragMove, int x, int y) { return 1; }
W(BOOL, ImageList_DragShowNolock, BOOL show) { return 1; }
W(BOOL, ImageList_SetDragCursorImage, void *p, int i, int x, int y) { return 1; }
W(void *, ImageList_GetDragImage, Point *at, Point *spot) { if (at) *at = (Point){0, 0}; if (spot) *spot = (Point){0, 0}; return NULL; }

// --- lecture et ecriture dans un flux (IStream) ---------------------------------------------------------------
// En-tete de 28 octets, puis une image .bmp en grille, puis le masque .bmp a un bit si le drapeau 1 est mis.
typedef struct Stream { struct { void *base[3]; WINAPI long (*read)(struct Stream *, void *, uint32_t, uint32_t *); WINAPI long (*write)(struct Stream *, const void *, uint32_t, uint32_t *); } *v; } Stream;
typedef struct __attribute__((packed)) { uint16_t magic, version, n, max, grow, cx, cy; uint32_t bk; uint16_t flags; int16_t over[4]; } Head;
_Static_assert(sizeof(Head) == 28, "en-tete de liste d'images");
static bool get(Stream *s, void *o, uint32_t n) {
	for (uint32_t done = 0, k; done < n; done += k) { k = 0; if (s->v->read(s, (char *)o + done, n - done, &k) < 0 || !k || k > n - done) return false; }
	return true;
}
static Gdi *get_bmp(Stream *s) {
	uint8_t f[14];
	_Alignas(4) uint8_t h[40];
	if (!get(s, f, 14) || f[0] != 'B' || f[1] != 'M' || !get(s, h, 40)) return NULL;
	uint32_t hs, comp, used;
	int32_t w, ht;
	memcpy(&hs, h, 4); memcpy(&w, h + 4, 4); memcpy(&ht, h + 8, 4); memcpy(&comp, h + 16, 4); memcpy(&used, h + 32, 4);
	int bpp = h[14] | h[15] << 8;
	if (hs != 40 || comp || w < 1 || w > 16384 || !ht || ht < -65536 || ht > 65536 || bpp < 1 || bpp > 32) return NULL;
	uint32_t pal = bpp <= 8 ? (used && used < 1u << bpp ? used : 1u << bpp) * 4 : 0;
	uint64_t size = 40 + pal + (uint64_t)((w * bpp + 31) / 32 * 4) * abs(ht);
	uint8_t *d = size <= 256u << 20 ? malloc(size) : NULL;
	Gdi *g = NULL;
	if (d) { memcpy(d, h, 40); if (get(s, d + 40, size - 40)) g = bitmap_dib(d, size, 0); }
	free(d);
	return g;
}
W(void *, ImageList_Read, Stream *s) {
	Head h;
	if (!s || !get(s, &h, sizeof h) || h.magic != 0x4c49 || !h.cx || !h.cy) return NULL;
	Gdi *g = get_bmp(s), *m = g && h.flags & 1 ? get_bmp(s) : NULL;
	ImgList *l = g ? w_ImageList_Create(h.cx, h.cy, h.flags, h.n, h.grow) : NULL;
	int per = g ? g->w / h.cx : 0;
	if (l && per > 0 && grow(l, h.n)) for (int i = 0; i < l->n; i++) take(l, i, g, i % per * l->cx, i / per * l->cy, m, NONE);
	if (l) { l->bk = h.bk; for (int i = 0; i < 4; i++) l->over[i + 1] = h.over[i]; }
	if (g) w_DeleteObject(g);
	if (m) w_DeleteObject(m);
	return l;
}
static bool put_bmp(Stream *s, const ImgList *l, int bpp) {
	int w = l->cx * 4, rows = imax(1, (l->n + 3) / 4), h = rows * l->cy, stride = (w * bpp + 31) / 32 * 4;
	uint32_t pal = bpp == 1 ? 8 : 0, size = 54 + pal + stride * h, v, k;
	uint8_t *d = calloc(1, size);
	if (!d) return false;
	d[0] = 'B'; d[1] = 'M';
	memcpy(d + 2, &size, 4);
	v = 54 + pal; memcpy(d + 10, &v, 4);
	v = 40; memcpy(d + 14, &v, 4);
	memcpy(d + 18, &w, 4); memcpy(d + 22, &h, 4);
	d[26] = 1; d[28] = bpp;
	v = stride * h; memcpy(d + 34, &v, 4);
	if (pal) memset(d + 58, 255, 3);
	for (int i = 0; i < l->n; i++) for (int y = 0; y < l->cy; y++) for (int x = 0; x < l->cx; x++) {
		uint32_t c = l->px[i * cell(l) + y * l->cx + x], a = c >> 24;
		int X = i % 4 * l->cx + x;
		uint8_t *o = d + 54 + pal + (size_t)(h - 1 - (i / 4 * l->cy + y)) * stride;
		if (bpp == 1) { if (!a) o[X / 8] |= 128 >> X % 8; }
		else if (a) { for (int b = 0; b < 3; b++) o[4 * X + b] = imin(255, (c >> 8 * b & 255) * 255 / a); o[4 * X + 3] = a; }
	}
	bool ok = s->v->write(s, d, size, &k) >= 0;
	free(d);
	return ok;
}
W(BOOL, ImageList_Write, void *p, Stream *s) {
	ImgList *l = list(p);
	if (!l || !s) return 0;
	Head h = {0x4c49, 0x101, l->n, imax(l->n, 1), 4, l->cx, l->cy, l->bk, 0x21, {l->over[1], l->over[2], l->over[3], l->over[4]}};
	uint32_t k;
	return s->v->write(s, &h, sizeof h, &k) >= 0 && put_bmp(s, l, 32) && put_bmp(s, l, 1);
}
