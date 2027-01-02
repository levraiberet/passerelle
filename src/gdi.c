// gdi32 : contextes de dessin sur images en memoire (fenetres et bitmaps), rendus avec le moteur du bureau.
#include "fen.h"
#include "raster.h"

#define NEWOBJ(t) Gdi *g = calloc(1, sizeof *g); g->type = t
uint32_t colorref(uint32_t c) { return 0xff000000 | (c & 0xff) << 16 | (c & 0xff00) | (c >> 16 & 0xff); }
static uint32_t refcolor(uint32_t p) { return (p & 0xff) << 16 | (p & 0xff00) | (p >> 16 & 0xff); }
uint32_t sys_color(int i) {
	switch (i) {
	case 1: case 2: case 3: return C_FACE;
	case 5: case 20: return C_FIELD;
	case 6: case 16: case 21: return C_EDGE;
	case 7: case 8: case 9: case 18: case 19: return C_TEXT;
	case 13: return C_SELECT;
	case 14: return C_TEXT;
	case 17: return C_DIM;
	case 22: return C_LINE;
	default: return C_FACE;
	}
}
// Les programmes placent leurs controles pour Segoe UI 9 : Selawik, sa jumelle de chasses, au corps exact.
__attribute__((constructor)) static void font_metrics(void) { gfx_ui_scale = 64; }
int font_height(int size) { return (size * 133 + 50) / 100; }
Gdi *font_default(void) {
	static Gdi f = {.type = O_FONT, .stock = true, .font = F_REG, .size = 12, .weight = 400};
	return &f;
}
static Gdi *stock(int i) {
	static Gdi s[32];
	if (i < 0 || i >= 32) return NULL;
	Gdi *g = &s[i];
	if (!g->type) {
		g->stock = true;
		if (i <= 5 || i == 18) { g->type = O_BRUSH; static const uint32_t c[] = {0xffffffff, 0xffc0c0c0, 0xff808080, 0xff404040, 0xff000000, 0}; g->color = i == 18 ? 0xffffffff : c[i]; g->style = i == 5; }
		else if (i <= 8 || i == 19) { g->type = O_PEN; g->color = i == 6 ? 0xffffffff : 0xff000000; g->width = 1; g->style = i == 8 ? 5 : 0; }
		else if (i == 15) { g->type = O_REGION; }
		else { *g = *font_default(); if (i == 10 || i == 11 || i == 16) g->font = F_MONO; }
	}
	return g;
}
DC *dc_new(void) {
	gui_fonts(); // on peut ecrire dans un bitmap sans avoir de fenetre
	DC *d = calloc(1, sizeof *d);
	d->pen = stock(7); d->brush = stock(0); d->font = font_default();
	d->text = 0xff000000; d->bk = 0xffffffff; d->bkmode = 2;
	return d;
}
void dc_free(DC *d) {
	while (d->saved) { DC *s = d->saved; d->saved = s->saved; if (s->rgn) free(s->rgn->rc), free(s->rgn); free(s); }
	if (d->rgn) free(d->rgn->rc), free(d->rgn);
	free(d);
}
// --- bitmaps a section DIB : les octets du programme sont la reference ----------------------
// Seules les lignes et colonnes que l'operation touche sont converties : une image de bas en haut ne coute pas plus cher que son dessin.
static void dib_pull_z(Gdi *b, Rect z) {
	if (!b || !b->bits || (uint8_t *)b->px == b->bits) return;
	z = intersect(z, rect(0, 0, b->w, b->h));
	for (int y = z.y; y < z.y + z.h; y++) {
		const uint8_t *r = b->bits + (size_t)(b->topdown ? y : b->h - 1 - y) * b->stride;
		uint32_t *o = b->px + (size_t)y * b->w;
		int x = z.x, e = z.x + z.w;
		switch (b->bpp) {
		case 32: memcpy(o + x, r + 4 * x, (size_t)z.w * 4); break;
		case 24: for (; x < e; x++) o[x] = r[3 * x] | r[3 * x + 1] << 8 | r[3 * x + 2] << 16; break;
		case 16: for (; x < e; x++) { uint16_t v = ((const uint16_t *)r)[x]; o[x] = (v >> 10 & 31) * 255 / 31 << 16 | (v >> 5 & 31) * 255 / 31 << 8 | (v & 31) * 255 / 31; } break;
		case 8: for (; x < e; x++) o[x] = b->pal[r[x]]; break;
		case 4: for (; x < e; x++) o[x] = b->pal[x & 1 ? r[x / 2] & 15 : r[x / 2] >> 4]; break;
		default: for (; x < e; x++) o[x] = b->pal[r[x / 8] >> (7 - x % 8) & 1];
		}
	}
}
void dib_pull(Gdi *b) { if (b) dib_pull_z(b, rect(0, 0, b->w, b->h)); }
static void dib_push_z(Gdi *b, Rect z) {
	if (!b || !b->bits || (uint8_t *)b->px == b->bits || (b->bpp != 32 && b->bpp != 24)) return;
	z = intersect(z, rect(0, 0, b->w, b->h));
	for (int y = z.y; y < z.y + z.h; y++) {
		uint8_t *r = b->bits + (size_t)(b->topdown ? y : b->h - 1 - y) * b->stride;
		const uint32_t *o = b->px + (size_t)y * b->w;
		if (b->bpp == 32) memcpy(r + 4 * z.x, o + z.x, (size_t)z.w * 4);
		else for (int x = z.x; x < z.x + z.w; x++) { r[3 * x] = o[x]; r[3 * x + 1] = o[x] >> 8; r[3 * x + 2] = o[x] >> 16; }
	}
}
static void dib_push(Gdi *b) { if (b) dib_push_z(b, rect(0, 0, b->w, b->h)); }
static struct { uint32_t *px; size_t cap; Rect r; } keep;
static Rect zone; // ce que l'operation en cours peut ecrire, en points de l'image
static const Rect PARTOUT = {0, 0, 1 << 20, 1 << 20};
static void begin_z(DC *d, Rect z) {
	static uint32_t none;
	zone = intersect(z, PARTOUT);
	if (d->memory) dib_pull_z(d->bmp, zone);
	if (d->rgn && d->px) {
		keep.r = intersect(zone, intersect(d->clip, rect(0, 0, d->w, d->h)));
		size_t n = (size_t)keep.r.w * keep.r.h;
		if (n > keep.cap) keep.px = realloc(keep.px, (keep.cap = n) * 4);
		for (int y = 0; y < keep.r.h; y++) memcpy(keep.px + (size_t)y * keep.r.w, d->px + (size_t)(keep.r.y + y) * d->w + keep.r.x, keep.r.w * 4);
	}
	gfx_target(d->px ? d->px : &none, d->px ? d->w : 1, d->px ? d->h : 1);
	gfx_clip(d->clip);
}
static void begin(DC *d) { begin_z(d, PARTOUT); }
static void end(DC *d) {
	if (d->rgn && d->px) for (int y = 0; y < keep.r.h; y++) for (int x = 0; x < keep.r.w; x++) if (!rgn_has(d->rgn, keep.r.x + x, keep.r.y + y)) d->px[(size_t)(keep.r.y + y) * d->w + keep.r.x + x] = keep.px[(size_t)y * keep.r.w + x];
	if (d->memory) dib_push_z(d->bmp, zone);
	else if (d->wnd) wnd_damage(d->wnd);
}
void dc_debut(DC *d) { zone = PARTOUT; if (d->memory) dib_pull(d->bmp); }
void dc_fin(DC *d) { end(d); }
// Les lignes d'un texte pose en (y) sur « h » points de haut, avec de la marge pour ce qui depasse.
static Rect lignes(int y, int h) { return rect(0, y - h, 1 << 20, 3 * h + 4); }
static int X(DC *d, int x) { return x + d->ox - d->worg.x; }
static int Y(DC *d, int y) { return y + d->oy - d->worg.y; }
Point dc_map(const DC *d, int x, int y) {
	if (!d->xf) return (Point){x, y};
	return (Point){lroundf(d->m[0] * x + d->m[2] * y + d->m[4]), lroundf(d->m[1] * x + d->m[3] * y + d->m[5])};
}
static float dc_scale(const DC *d) { return d->xf ? sqrtf(fabsf(d->m[0] * d->m[3] - d->m[1] * d->m[2])) : 1; }
W(int, SetGraphicsMode, DC *d, int mode) { (void)d; (void)mode; return 1; }
W(int, GetGraphicsMode, DC *d) { return d->xf ? 2 : 1; }
static void xform_set(DC *d, const float *m) {
	memcpy(d->m, m, sizeof d->m);
	d->xf = m[0] != 1 || m[1] != 0 || m[2] != 0 || m[3] != 1 || m[4] != 0 || m[5] != 0;
}
static const float identity[6] = {1, 0, 0, 1, 0, 0};
static void xform_mul(float *o, const float *a, const float *b) { // applique a puis b
	float r[6] = {a[0] * b[0] + a[1] * b[2], a[0] * b[1] + a[1] * b[3], a[2] * b[0] + a[3] * b[2], a[2] * b[1] + a[3] * b[3], a[4] * b[0] + a[5] * b[2] + b[4], a[4] * b[1] + a[5] * b[3] + b[5]};
	memcpy(o, r, sizeof r);
}
W(BOOL, SetWorldTransform, DC *d, const float *m) { if (!d || !m) return 0; xform_set(d, m); return 1; }
W(BOOL, GetWorldTransform, DC *d, float *m) { if (!d || !m) return 0; memcpy(m, d->xf ? d->m : identity, sizeof d->m); return 1; }
W(BOOL, ModifyWorldTransform, DC *d, const float *m, DWORD mode) { // 1 identite, 2 m avant, 3 m apres, 4 remplace
	if (!d || mode < 1 || mode > 4 || (mode != 1 && !m)) return 0;
	float r[6];
	const float *now = d->xf ? d->m : identity;
	if (mode == 1) memcpy(r, identity, sizeof r); else if (mode == 4) memcpy(r, m, sizeof r); else if (mode == 2) xform_mul(r, m, now); else xform_mul(r, now, m);
	xform_set(d, r);
	return 1;
}
W(BOOL, CombineTransform, float *o, const float *a, const float *b) { if (!o || !a || !b) return 0; xform_mul(o, a, b); return 1; }
void dc_fill(DC *d, int x, int y, int w, int h, uint32_t color) {
	if (w < 0) { x += w; w = -w; }
	if (h < 0) { y += h; h = -h; }
	Rect a = rect(X(d, x), Y(d, y), w, h);
	begin_z(d, a);
	fill(a, color);
	end(d);
}
// Italique sans police italique : par tranches de 3 points, decalees d'un cinquieme de la hauteur (reste net).
int text_italic(int font, int size, int x, int base, uint32_t color, const char *s) {
	int end_ = x;
	for (int y = base - size - 2; y < base + size / 2; y += 3) {
		Rect old = gfx_clip(rect(-10000, y, 40000, 3));
		end_ = text_at(font, size, x + (base - y - 1) / 5, base, color, s) - (base - y - 1) / 5;
		gfx_unclip(old);
	}
	return end_;
}
static void draw_text(DC *d, int x, int y, const char *s, int font, int size, uint32_t color, bool underline) { // coordonnees image
	(d->font->italic ? text_italic : text_at)(font, size, x, y + (size * 97 + 50) / 100, color, s);
	if (underline) fill(rect(x, y + size + 1, text_w(font, size, s), 1), color);
}
void dc_text(DC *d, int x, int y, const char *s, int font, int size, uint32_t color) {
	begin_z(d, lignes(Y(d, y), 2 * size));
	draw_text(d, X(d, x), Y(d, y), s, font, size, color, false);
	end(d);
}

W(DC *, CreateCompatibleDC, DC *ref) { DC *d = dc_new(); d->memory = true; return d; }
W(BOOL, DeleteDC, DC *d) { if (d && d->memory) dc_free(d); return 1; }
W(int, SaveDC, DC *d) {
	DC *s = malloc(sizeof *s);
	*s = *d;
	s->rgn = rgn_copy(d->rgn);
	d->saved = s;
	int n = 0;
	for (DC *p = s; p; p = p->saved) n++;
	return n;
}
W(BOOL, RestoreDC, DC *d, int level) {
	int n = 0;
	for (DC *p = d->saved; p; p = p->saved) n++;
	int target = level < 0 ? n + level + 1 : level;
	if (target < 1 || target > n) return 0;
	while (n-- >= target) { DC *s = d->saved; if (d->rgn) free(d->rgn->rc), free(d->rgn); *d = *s; free(s); }
	return 1;
}
W(int, GetDeviceCaps, DC *d, int i) {
	switch (i) {
	case 8: return 1280; case 10: return 800; case 12: return 32; case 14: return 1;
	case 88: case 90: return 96; case 4: return 338; case 6: return 211; case 117: return 800; case 118: return 1280; case 116: return 60;
	case 2: return 1; case 24: return -1; case 38: return 0x7e99;
	}
	return 0;
}
W(Gdi *, GetStockObject, int i) { return stock(i); }
W(Gdi *, CreateSolidBrush, uint32_t c) { NEWOBJ(O_BRUSH); g->color = colorref(c); return g; }
W(Gdi *, CreateBrushIndirect, const uint32_t *lb) { NEWOBJ(O_BRUSH); g->style = lb[0] == 1; g->color = colorref(lb[1]); return g; }
W(Gdi *, CreateHatchBrush, int h, uint32_t c) { return w_CreateSolidBrush(c); }
W(Gdi *, CreatePen, int style, int width, uint32_t c) { NEWOBJ(O_PEN); g->style = style; g->width = width < 1 ? 1 : width > 256 ? 256 : width; g->color = colorref(c); return g; }
W(Gdi *, CreatePenIndirect, const int *lp) { return w_CreatePen(lp[0], lp[1], lp[3]); }
W(Gdi *, ExtCreatePen, DWORD style, DWORD width, const uint32_t *lb, DWORD n, const DWORD *s) { return w_CreatePen(style & 15, width, lb[1]); }
typedef struct { int h, w, esc, orient, weight; uint8_t italic, underline, strike, charset, out, clip, quality, pitch; } LogFont;
static Gdi *make_font(int h, int weight, bool underline, int pitch, const char *face) {
	NEWOBJ(O_FONT);
	int size = h < 0 ? -h : h > 0 ? (h * 100 + 66) / 133 : 12;
	g->size = iclamp(size, 7, 200);
	g->weight = weight ? weight : 400;
	g->underline = underline;
	bool mono = (pitch & 3) == 1 || (pitch & 0xf0) == 0x30;
	static const char *const monos[] = {"courier", "consolas", "lucida console", "terminal", "fixedsys", "mono"};
	for (int i = 0; face && i < 6; i++) if (strcasestr(face, monos[i])) mono = true;
	g->font = mono ? F_MONO : weight >= 600 ? F_BOLD : F_REG;
	return g;
}
W(Gdi *, CreateFontA, int h, int w, int e, int o, int weight, DWORD it, DWORD ul, DWORD so, DWORD cs, DWORD op, DWORD cp, DWORD q, DWORD pitch, const char *face) { Gdi *g = make_font(h, weight, ul, pitch, face); g->angle = e; g->italic = it & 1; return g; }
W(Gdi *, CreateFontW, int h, int w, int e, int o, int weight, DWORD it, DWORD ul, DWORD so, DWORD cs, DWORD op, DWORD cp, DWORD q, DWORD pitch, const wchar16 *face) { char *f = u8dup(face); Gdi *g = make_font(h, weight, ul, pitch, f); g->angle = e; g->italic = it & 1; free(f); return g; }
W(Gdi *, CreateFontIndirectA, const LogFont *f) { char n[33] = {0}; memcpy(n, f + 1, 32); Gdi *g = make_font(f->h, f->weight, f->underline, f->pitch, n); g->angle = f->esc; g->italic = f->italic; return g; }
W(Gdi *, CreateFontIndirectW, const LogFont *f) { char n[100]; u16_to_u8((const wchar16 *)(f + 1), -1, n, sizeof n - 1); n[99] = 0; Gdi *g = make_font(f->h, f->weight, f->underline, f->pitch, n); g->angle = f->esc; g->italic = f->italic; return g; }
W(Gdi *, SelectObject, DC *d, Gdi *g) {
	if (!d || !g) return NULL;
	Gdi *old = NULL;
	switch (g->type) {
	case O_PEN: old = d->pen; d->pen = g; break;
	case O_BRUSH: old = d->brush; d->brush = g; break;
	case O_FONT: old = d->font; d->font = g; break;
	case O_BITMAP:
		if (!d->memory) return NULL;
		old = d->bmp ? d->bmp : stock(31 - 1); d->bmp = g;
		d->px = g->px; d->w = g->w; d->h = g->h; d->clip = rect(0, 0, g->w, g->h);
		break;
	case O_REGION: return (Gdi *)1;
	}
	return old;
}
W(BOOL, DeleteObject, Gdi *g) {
	if (!g || g->stock) return 1;
	if (g->type == O_REGION) free(g->rc);
	if (g->type == O_META) free(g->meta);
	if (g->type == O_BITMAP) { if ((uint8_t *)g->px != g->bits) free(g->px); free(g->bits); }
	g->type = 0;
	free(g);
	return 1;
}
static int get_object(Gdi *g, int n, void *out, bool wide) {
	if (!g) return 0;
	if (g->type == O_REGION) free(g->rc);
	if (g->type == O_META) free(g->meta);
	if (g->type == O_BITMAP) {
		struct { int type, w, h, stride; uint16_t planes, bpp; uint8_t *bits; } b = {0, g->w, g->h, g->bits ? g->stride : g->w * 4, 1, g->bits ? g->bpp : 32, g->bits};
		if (!out) return sizeof b;
		int k = imin(n, sizeof b);
		memcpy(out, &b, k);
		return k;
	}
	if (g->type == O_FONT) {
		int size = sizeof(LogFont) + (wide ? 64 : 32);
		if (!out) return size;
		uint8_t t[sizeof(LogFont) + 64] = {0};
		LogFont *f = (void *)t;
		f->h = -g->size; f->weight = g->weight;
		const char *face = g->font == F_MONO ? "Consolas" : "Segoe UI";
		if (wide) u8_to_u16(face, -1, (wchar16 *)(f + 1), 31); else strcpy((char *)(f + 1), face);
		int k = imin(n, size);
		memcpy(out, t, k);
		return k;
	}
	int size = g->type == O_PEN ? 16 : 16;
	if (!out) return size;
	uint32_t t[4] = {g->type == O_PEN ? (uint32_t)g->style : (uint32_t)(g->style != 0), (uint32_t)g->width, 0, refcolor(g->color)};
	if (g->type == O_BRUSH) t[1] = refcolor(g->color);
	int k = imin(n, size);
	memcpy(out, t, k);
	return k;
}
W(int, GetObjectA, Gdi *g, int n, void *out) { return get_object(g, n, out, false); }
W(int, GetObjectW, Gdi *g, int n, void *out) { return get_object(g, n, out, true); }
W(Gdi *, GetCurrentObject, DC *d, unsigned t) { return t == 1 ? d->pen : t == 2 ? d->brush : t == 6 ? d->font : t == 7 ? d->bmp : NULL; }
W(uint32_t, SetTextColor, DC *d, uint32_t c) { uint32_t o = refcolor(d->text); d->text = colorref(c); return o; }
W(uint32_t, GetTextColor, DC *d) { return refcolor(d->text); }
W(uint32_t, SetBkColor, DC *d, uint32_t c) { uint32_t o = refcolor(d->bk); d->bk = colorref(c); return o; }
W(uint32_t, GetBkColor, DC *d) { return refcolor(d->bk); }
W(int, SetBkMode, DC *d, int m) { int o = d->bkmode; d->bkmode = m; return o; }
W(int, GetBkMode, DC *d) { return d->bkmode; }
W(unsigned, SetTextAlign, DC *d, unsigned a) { unsigned o = d->align; d->align = a; return o; }
W(unsigned, GetTextAlign, DC *d) { return d->align; }
W(uint32_t, SetDCBrushColor, DC *d, uint32_t c) { return c; }
W(uint32_t, SetDCPenColor, DC *d, uint32_t c) { return c; }
W(int, SetTextCharacterExtra, DC *d, int e) { return 0; }
W(int, SetStretchBltMode, DC *d, int m) { int o = d->stretch; d->stretch = m; return o ? o : 1; }
W(int, SetROP2, DC *d, int m) { int o = d->rop; d->rop = m; return o ? o : 13; }
W(int, SetMapMode, DC *d, int m) { return 1; }
W(int, GetROP2, DC *d) { return d && d->rop ? d->rop : 13; }
W(int, SetPolyFillMode, DC *d, int m) { return 1; } // toujours alterne
W(BOOL, SetBrushOrgEx, DC *d, int x, int y, Point *old) { if (old) *old = (Point){0, 0}; return 1; }
W(BOOL, SetViewportOrgEx, DC *d, int x, int y, Point *old) { if (old) *old = (Point){-d->worg.x, -d->worg.y}; d->worg = (Point){-x, -y}; return 1; }
W(BOOL, SetWindowOrgEx, DC *d, int x, int y, Point *old) { if (old) *old = d->worg; d->worg = (Point){x, y}; return 1; }
W(BOOL, GdiFlush, void) { return 1; }

// --- texte ---------------------------------------------------------------------------------------
// Texte penche : dessine a plat dans un masque, puis tourne en lisant le masque entre quatre points.
static void slanted(DC *d, int x, int y, const char *s, float angle, int size) {
	const Gdi *f = d->font;
	int w = text_w(f->font, size, s), h = font_height(size), mw = w + 4, mh = h + 4;
	if (w <= 0 || mw > 8192) return;
	uint32_t *m = calloc((size_t)mw * mh, 4);
	gfx_target(m, mw, mh);
	draw_text(d, 2, 2, s, f->font, size, 0xffffffff, f->underline);
	float ax = (d->align & 6) == 6 ? w / 2.0f : d->align & 2 ? w : 0, ay = (d->align & 24) == 24 ? (size * 97 + 50) / 100 : d->align & 8 ? h : 0;
	float c = cosf(angle), sn = sinf(angle);
	Point o = dc_map(d, x, y);
	int ox = X(d, o.x), oy = Y(d, o.y), reach = mw + mh;
	begin_z(d, rect(ox - reach, oy - reach, 2 * reach, 2 * reach));
	Rect area = intersect(rect(ox - reach, oy - reach, 2 * reach, 2 * reach), intersect(d->clip, rect(0, 0, d->w, d->h)));
	for (int py = area.y; d->px && py < area.y + area.h; py++) for (int px = area.x; px < area.x + area.w; px++) {
		float vx = px + 0.5f - ox, vy = py + 0.5f - oy;
		float u = vx * c - vy * sn + ax + 2 - 0.5f, v = vx * sn + vy * c + ay + 2 - 0.5f; // angle direct : y vers le bas
		int i = floorf(u), j = floorf(v);
		if (i < 0 || j < 0 || i >= mw - 1 || j >= mh - 1) continue;
		float fu = u - i, fv = v - j;
		const uint32_t *q = m + (size_t)j * mw + i;
		float a = (q[0] >> 8 & 255) * (1 - fu) * (1 - fv) + (q[1] >> 8 & 255) * fu * (1 - fv) + (q[mw] >> 8 & 255) * (1 - fu) * fv + (q[mw + 1] >> 8 & 255) * fu * fv;
		if (a < 1) continue;
		uint32_t *p = d->px + (size_t)py * d->w + px, k = a, out = 0xff000000;
		for (int sh = 0; sh < 24; sh += 8) out |= (((d->text >> sh & 255) * k + (*p >> sh & 255) * (255 - k)) / 255) << sh;
		*p = out;
	}
	end(d);
	free(m);
}
static void text_out(DC *d, int x, int y, unsigned flags, const WRect *r, const char *s, const int *dx, int n16) {
	float angle = d->font->angle * 3.14159265f / 1800 - (d->xf ? atan2f(d->m[1], d->m[0]) : 0);
	if (fabsf(angle) > 0.001f) {
		if (d->align & 1) x = d->pos.x, y = d->pos.y;
		slanted(d, x, y, s, angle, imax(1, lroundf(d->font->size * dc_scale(d))));
		return;
	}
	Gdi scaled;
	const Gdi *keep_font = d->font;
	if (d->xf) {
		scaled = *d->font;
		scaled.size = imax(1, lroundf(scaled.size * dc_scale(d)));
		d->font = &scaled;
		Point o = dc_map(d, x, y);
		x = o.x; y = o.y;
	}
	const Gdi *f = d->font;
	int h = font_height(f->size), w = text_w(f->font, f->size, s);
	if (dx) { w = 0; for (int i = 0; i < n16; i++) w += dx[i]; }
	bool update = d->align & 1;
	if (update) { x = d->pos.x; y = d->pos.y; }
	if ((d->align & 6) == 6) x -= w / 2; else if (d->align & 2) x -= w;
	if ((d->align & 24) == 24) y -= (f->size * 97 + 50) / 100; else if (d->align & 8) y -= h;
	if (update) d->pos.x = x + w;
	Rect old = rect(0, 0, 0, 0), rr = {0};
	if (r) rr = rect(X(d, r->left), Y(d, r->top), r->right - r->left, r->bottom - r->top);
	Rect z = lignes(Y(d, y), h);
	if (!dx && !d->font->angle) z.x = X(d, x) - 2 * h, z.w = w + 4 * h; // avances imposees : toute la largeur
	if (r && flags & 2) z = unite(z, rect(0, rr.y, 1 << 20, imax(0, rr.h)));
	begin_z(d, z);
	if (r && flags & 2) fill(rr, d->bk); // ETO_OPAQUE
	if (r && flags & 4) old = gfx_clip(rr);
	if (d->bkmode == 2 && *s) fill(rect(X(d, x), Y(d, y), w, h), d->bk);
	if (dx) { // avances imposees : un caractere a la fois
		const char *p = s;
		int pen = X(d, x), i = 0;
		while (*p && i < n16) {
			const char *q = p;
			uint32_t cp = utf8_next(&q);
			char c[8] = {0};
			memcpy(c, p, q - p);
			draw_text(d, pen, Y(d, y), c, f->font, f->size, d->text, f->underline);
			pen += dx[i];
			if (cp >= 0x10000 && ++i < n16) pen += dx[i];
			i++; p = q;
		}
	} else draw_text(d, X(d, x), Y(d, y), s, f->font, f->size, d->text, f->underline);
	if (r && flags & 4) gfx_unclip(old);
	end(d);
	d->font = (void *)keep_font;
}
static char *narrow_n(const char *s, int n) { return strndup(s, n < 0 ? 0 : n); }
static char *wide_n(const wchar16 *s, int n) {
	if (n < 0) n = 0;
	int l = u16_to_u8(s, n, NULL, 0);
	char *o = malloc(l + 1);
	u16_to_u8(s, n, o, l + 1);
	o[l] = 0;
	return o;
}
W(BOOL, TextOutA, DC *d, int x, int y, const char *s, int n) { char *t = narrow_n(s, n); text_out(d, x, y, 0, NULL, t, NULL, 0); free(t); return 1; }
W(BOOL, TextOutW, DC *d, int x, int y, const wchar16 *s, int n) { char *t = wide_n(s, n); text_out(d, x, y, 0, NULL, t, NULL, 0); free(t); return 1; }
W(BOOL, ExtTextOutW, DC *d, int x, int y, unsigned fl, const WRect *r, const wchar16 *s, unsigned n, const int *dx) { char *t = wide_n(s, s ? n : 0); text_out(d, x, y, fl, r, t, dx, n); free(t); return 1; }
W(BOOL, ExtTextOutA, DC *d, int x, int y, unsigned fl, const WRect *r, const char *s, unsigned n, const int *dx) { char *t = narrow_n(s ? s : "", n); text_out(d, x, y, fl, r, t, dx, n); free(t); return 1; }
static void extent(DC *d, const char *s, int *size) { size[0] = text_w(d->font->font, d->font->size, s); size[1] = font_height(d->font->size); }
W(BOOL, GetTextExtentPoint32A, DC *d, const char *s, int n, int *size) { char *t = narrow_n(s, n); extent(d, t, size); free(t); return 1; }
W(BOOL, GetTextExtentPoint32W, DC *d, const wchar16 *s, int n, int *size) { char *t = wide_n(s, n); extent(d, t, size); free(t); return 1; }
ALIAS(GetTextExtentPointA, w_GetTextExtentPoint32A)
ALIAS(GetTextExtentPointW, w_GetTextExtentPoint32W)
W(BOOL, GetTextExtentExPointW, DC *d, const wchar16 *s, int n, int max, int *fit, int *dx, int *size) {
	int count = 0;
	for (int i = 0; i < n; i++) {
		char *t = wide_n(s, i + 1);
		int w = text_w(d->font->font, d->font->size, t);
		free(t);
		if (fit && w <= max) count = i + 1;
		if (dx && (!fit || w <= max)) dx[i] = w;
	}
	if (fit) *fit = count;
	return w_GetTextExtentPoint32W(d, s, n, size);
}
W(BOOL, GetTextExtentExPointA, DC *d, const char *s, int n, int max, int *fit, int *dx, int *size) {
	wchar16 *w = malloc((n + 1) * 2);
	int k = u8_to_u16(s, n, w, n + 1);
	BOOL r = w_GetTextExtentExPointW(d, w, k, max, fit, dx, size);
	free(w);
	return r;
}
typedef struct { int h, asc, desc, lead, ext, avg, max, weight, overhang, ax, ay; uint16_t first, last, def, brk; uint8_t italic, underline, struck, pitch, charset; } MetricW;
typedef struct { int h, asc, desc, lead, ext, avg, max, weight, overhang, ax, ay; uint8_t first, last, def, brk, italic, underline, struck, pitch, charset; } MetricA;
static void metrics(DC *d, MetricW *m) {
	const Gdi *f = d->font;
	int h = font_height(f->size), asc = (f->size * 97 + 50) / 100;
	int avg = f->font == F_MONO ? text_w(f->font, f->size, "0") : (text_w(f->font, f->size, "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ") + 26) / 52;
	*m = (MetricW){h, asc, h - asc, 0, 0, avg, text_w(f->font, f->size, "W"), f->weight, 0, 96, 96, 32, 0xfffc, '?', ' ', 0, f->underline, 0, f->font == F_MONO ? 0x36 : 0x27, 0};
}
W(BOOL, GetTextMetricsW, DC *d, MetricW *m) { metrics(d, m); return 1; }
W(BOOL, GetTextMetricsA, DC *d, MetricA *m) { MetricW w; metrics(d, &w); memcpy(m, &w, 44); m->first = 32; m->last = 255; m->def = '?'; m->brk = ' '; m->italic = 0; m->underline = w.underline; m->struck = 0; m->pitch = w.pitch; m->charset = 0; return 1; }
W(int, GetTextFaceW, DC *d, int n, wchar16 *out) { const char *f = d->font->font == F_MONO ? "Consolas" : "Segoe UI"; if (out) u8_to_u16(f, -1, out, n); return strlen(f) + 1; }
W(int, GetTextFaceA, DC *d, int n, char *out) { const char *f = d->font->font == F_MONO ? "Consolas" : "Segoe UI"; if (out) snprintf(out, n, "%s", f); return strlen(f) + 1; }
W(BOOL, GetCharWidth32A, DC *d, unsigned a, unsigned b, int *w) {
	for (unsigned c = a; c <= b && c - a < 65536; c++) { wchar16 x = c; char t[8] = {0}; u16_to_u8(&x, 1, t, 7); w[c - a] = c ? text_w(d->font->font, d->font->size, t) : 0; }
	return 1;
}
ALIAS(GetCharWidth32W, w_GetCharWidth32A)
ALIAS(GetCharWidthA, w_GetCharWidth32A)
ALIAS(GetCharWidthW, w_GetCharWidth32A)

// DrawText : lignes, retour a la ligne, alignements, mnemoniques "&".
static int draw_text_block(DC *d, const char *src, WRect *r, unsigned f) {
	const Gdi *font = d->font;
	int lh = font_height(font->size), maxw = r->right - r->left, widest = 0, n = 0;
	char *s = strdup(src), *o = s;
	int mnem = -1;
	for (const char *p = src; *p; p++) { // "&x" souligne x ; "&&" affiche "&"
		if (*p == '&' && !(f & 0x800)) { if (p[1] == '&') p++; else { mnem = o - s; continue; } }
		if (*p == '\t') { *o++ = ' '; *o++ = ' '; continue; }
		*o++ = *p;
		if (o - s >= (long)strlen(src)) break;
	}
	*o = 0;
	struct { const char *a; int len; } line[512];
	for (char *p = s; n < 512;) {
		int len = f & 0x20 ? (int)strlen(p) : (int)strcspn(p, "\r\n");
		if (f & 0x10 && !(f & 0x20)) { // coupe aux espaces
			char save = p[len];
			p[len] = 0;
			if (text_w(font->font, font->size, p) > maxw) {
				int best = 0;
				for (int i = 1; i <= len; i++) if (p[i] == ' ' || !p[i]) {
					char c = p[i];
					p[i] = 0;
					int w = text_w(font->font, font->size, p);
					p[i] = c;
					if (w > maxw && best) break;
					best = i;
					if (w > maxw) break;
				}
				p[len] = save;
				if (best && best < len) { line[n].a = p; line[n++].len = best; p += best; while (*p == ' ') p++; continue; }
			} else p[len] = save;
		}
		line[n].a = p; line[n++].len = len;
		p += len;
		if (!*p) break;
		if (*p == '\r') p++;
		if (*p == '\n') p++;
		if (!*p) break;
	}
	int total = n * lh, y = r->top;
	if (f & 0x20) { if (f & 4) y += (r->bottom - r->top - lh) / 2; else if (f & 8) y = r->bottom - lh; }
	for (int i = 0; i < n; i++) {
		char *t = strndup(line[i].a, line[i].len);
		int w = text_w(font->font, font->size, t);
		widest = imax(widest, w);
		if (!(f & 0x400)) {
			int x = f & 1 ? r->left + (maxw - w) / 2 : f & 2 ? r->right - w : r->left;
			begin_z(d, lignes(Y(d, y + i * lh), lh));
			Rect old = rect(0, 0, 0, 0);
			if (!(f & 0x100)) old = gfx_clip(rect(X(d, r->left), Y(d, r->top), maxw, r->bottom - r->top));
			int px = X(d, x), py = Y(d, y + i * lh);
			if (d->bkmode == 2) fill(rect(px, py, w, lh), d->bk);
			if (f & 0x8000 && w > maxw) gfx_unclip(old), text(rect(X(d, r->left), py, maxw, lh), LEFT, font->font, font->size, d->text, t);
			else {
				draw_text(d, px, py, t, font->font, font->size, d->text, font->underline);
				int at = mnem - (int)(line[i].a - s);
				if (mnem >= 0 && at >= 0 && at < line[i].len && f & 0x100000) { // DT_PREFIXONLY
					char c = t[at]; t[at] = 0;
					fill(rect(px + text_w(font->font, font->size, t), py + font->size + 1, 6, 1), d->text);
					t[at] = c;
				}
				if (!(f & 0x100)) gfx_unclip(old);
			}
			end(d);
		}
		free(t);
	}
	if (f & 0x400) {
		if (!(f & 0x10) || f & 0x20) r->right = r->left + widest;
		r->bottom = r->top + total;
	}
	free(s);
	return f & 4 || f & 8 ? y + total - r->top : total;
}
W(int, DrawTextW, DC *d, const wchar16 *s, int n, WRect *r, unsigned f) { char *t = wide_n(s, n < 0 ? (int)wlen(s) : n); int h = draw_text_block(d, t, r, f); free(t); return h; }
W(int, DrawTextA, DC *d, const char *s, int n, WRect *r, unsigned f) { char *t = narrow_n(s, n < 0 ? (int)strlen(s) : n); int h = draw_text_block(d, t, r, f); free(t); return h; }
W(int, DrawTextExW, DC *d, const wchar16 *s, int n, WRect *r, unsigned f, void *p) { return w_DrawTextW(d, s, n, r, f); }
W(int, DrawTextExA, DC *d, const char *s, int n, WRect *r, unsigned f, void *p) { return w_DrawTextA(d, s, n, r, f); }

// --- formes ----------------------------------------------------------------------------------------
static bool has_pen(DC *d) { return d->pen && d->pen->style != 5; }
static bool has_brush(DC *d) { return d->brush && !d->brush->style; }
// Boite des points transformes, elargie de l'epaisseur de la plume.
static Rect autour(DC *d, const Point *p, int n, Rect z) {
	int m = (d->pen ? (int)(d->pen->width * dc_scale(d)) : 0) + 3;
	for (int i = 0; i < n; i++) { Point a = dc_map(d, p[i].x, p[i].y); z = unite(z, rect(X(d, a.x) - m, Y(d, a.y) - m, 2 * m, 2 * m)); }
	return z;
}
static void seg(DC *d, int x0, int y0, int x1, int y1) { // coordonnees image
	if (!has_pen(d)) return;
	int w = d->xf && d->pen->width > 1 ? imax(1, lroundf(d->pen->width * dc_scale(d))) : d->pen->width;
	uint32_t c = d->pen->color;
	if (y0 == y1) fill(rect(imin(x0, x1 + 1), y0 - w / 2, abs(x1 - x0), w), c);
	else if (x0 == x1) fill(rect(x0 - w / 2, imin(y0, y1 + 1), w, abs(y1 - y0)), c);
	else line(x0 + 0.5f, y0 + 0.5f, x1 + 0.5f, y1 + 0.5f, w, c);
}
W(BOOL, MoveToEx, DC *d, int x, int y, Point *old) { if (old) *old = d->pos; d->pos = (Point){x, y}; return 1; }
W(BOOL, GetCurrentPositionEx, DC *d, Point *p) { *p = d->pos; return 1; }
static void stroke(DC *d, int x0, int y0, int x1, int y1) { Point a = dc_map(d, x0, y0), b = dc_map(d, x1, y1); seg(d, X(d, a.x), Y(d, a.y), X(d, b.x), Y(d, b.y)); }
W(BOOL, LineTo, DC *d, int x, int y) { Point p[2] = {d->pos, {x, y}}; begin_z(d, autour(d, p, 2, rect(0, 0, 0, 0))); stroke(d, d->pos.x, d->pos.y, x, y); end(d); d->pos = (Point){x, y}; return 1; }
W(BOOL, Polyline, DC *d, const Point *p, int n) { begin_z(d, autour(d, p, n, rect(0, 0, 0, 0))); for (int i = 1; i < n; i++) stroke(d, p[i - 1].x, p[i - 1].y, p[i].x, p[i].y); end(d); return 1; }
W(BOOL, PolylineTo, DC *d, const Point *p, DWORD n) { for (DWORD i = 0; i < n; i++) w_LineTo(d, p[i].x, p[i].y); return 1; }
W(BOOL, Polygon, DC *d, const Point *p, int n) {
	if (n < 2 || n > 4096) return 0;
	Point *moved = NULL;
	Rect z = autour(d, p, n, rect(0, 0, 0, 0));
	if (d->xf) {
		moved = malloc(n * sizeof *moved);
		for (int i = 0; i < n; i++) moved[i] = dc_map(d, p[i].x, p[i].y);
		p = moved;
	}
	begin_z(d, z);
	if (has_brush(d)) { // remplissage ligne par ligne (regle pair-impair)
		int lo = p[0].y, hi = p[0].y;
		for (int i = 1; i < n; i++) { lo = imin(lo, p[i].y); hi = imax(hi, p[i].y); }
		lo = imax(lo, -4096); hi = imin(hi, 8192);
		float *xs = malloc(n * sizeof *xs);
		for (int y = lo; y < hi; y++) {
			int m = 0;
			float cy = y + 0.5f;
			for (int i = 0; i < n; i++) {
				Point a = p[i], b = p[(i + 1) % n];
				if ((a.y <= cy) != (b.y <= cy)) xs[m++] = a.x + (cy - a.y) * (b.x - a.x) / (float)(b.y - a.y);
			}
			for (int i = 1; i < m; i++) for (int j = i; j && xs[j] < xs[j - 1]; j--) { float t = xs[j]; xs[j] = xs[j - 1]; xs[j - 1] = t; }
			for (int i = 0; i + 1 < m; i += 2) { int a = lroundf(xs[i]), b = lroundf(xs[i + 1]); fill(rect(X(d, a), Y(d, y), b - a, 1), d->brush->color); }
		}
		free(xs);
	}
	for (int i = 0; i < n; i++) seg(d, X(d, p[i].x), Y(d, p[i].y), X(d, p[(i + 1) % n].x), Y(d, p[(i + 1) % n].y));
	end(d);
	free(moved);
	return 1;
}
static void box(DC *d, int l, int t, int r, int b, int rad) {
	if (d->xf) { Point p[4] = {{l, t}, {r - 1, t}, {r - 1, b - 1}, {l, b - 1}}; w_Polygon(d, p, 4); return; }
	if (r < l) { int x = l; l = r; r = x; }
	if (b < t) { int x = t; t = b; b = x; }
	Rect a = rect(X(d, l), Y(d, t), r - l, b - t);
	begin_z(d, rect(a.x - 1, a.y - 1, a.w + 2, a.h + 2));
	int pw_ = has_pen(d) ? d->pen->width : 0;
	if (has_pen(d)) { // contour puis interieur par-dessus
		if (rad) fill_round(a, rad, C_ALL, d->pen->color);
		else if (has_brush(d)) fill(a, d->pen->color);
		else { fill(rect(a.x, a.y, a.w, pw_), d->pen->color); fill(rect(a.x, a.y + a.h - pw_, a.w, pw_), d->pen->color); fill(rect(a.x, a.y, pw_, a.h), d->pen->color); fill(rect(a.x + a.w - pw_, a.y, pw_, a.h), d->pen->color); }
	}
	if (has_brush(d)) { if (rad) fill_round(inset(a, pw_), imax(0, rad - pw_), C_ALL, d->brush->color); else fill(inset(a, pw_), d->brush->color); }
	end(d);
}
W(BOOL, Rectangle, DC *d, int l, int t, int r, int b) { box(d, l, t, r, b, 0); return 1; }
W(BOOL, RoundRect, DC *d, int l, int t, int r, int b, int w, int h) { box(d, l, t, r, b, imin(w, h) / 2); return 1; }
W(BOOL, Ellipse, DC *d, int l, int t, int r, int b) {
	if (d->xf) {
		Point p[64];
		for (int i = 0; i < 64; i++) p[i] = (Point){lroundf((l + r) / 2.0f + (r - l - 1) / 2.0f * cosf(i * 6.2831853f / 64)), lroundf((t + b) / 2.0f + (b - t - 1) / 2.0f * sinf(i * 6.2831853f / 64))};
		return w_Polygon(d, p, 64);
	}
	begin_z(d, rect(X(d, imin(l, r)) - 2, Y(d, imin(t, b)) - 2, abs(r - l) + 4, abs(b - t) + 4));
	float rx = (r - l) / 2.0f, ry = (b - t) / 2.0f, cx = X(d, l) + rx, cy = Y(d, t) + ry;
	if (has_pen(d)) ellipse(cx, cy, fabsf(rx), fabsf(ry), d->pen->color);
	float pw_ = has_pen(d) ? d->pen->width : 0;
	if (has_brush(d) && fabsf(rx) > pw_ && fabsf(ry) > pw_) ellipse(cx, cy, fabsf(rx) - pw_, fabsf(ry) - pw_, d->brush->color);
	end(d);
	return 1;
}
// --- arcs et courbes -------------------------------------------------------------------------------
// Arc de l'ellipse du rectangle, du rayon vers (x1,y1) a celui vers (x2,y2), sens direct. Rend le nombre de points.
static int arc_points(int l, int t, int r, int b, int x1, int y1, int x2, int y2, Point *p) {
	float rx = (r - l) / 2.0f, ry = (b - t) / 2.0f, cx = l + rx, cy = t + ry, pi = 3.14159265f;
	if (!rx || !ry) return 0;
	float a = atan2f((cy - y1) / ry, (x1 - cx) / rx), z = atan2f((cy - y2) / ry, (x2 - cx) / rx);
	while (z <= a) z += 2 * pi;
	int n = iclamp((z - a) * (fabsf(rx) + fabsf(ry)) / 6, 4, 180);
	for (int i = 0; i <= n; i++) { float k = a + (z - a) * i / n; p[i] = (Point){lroundf(cx + rx * cosf(k)), lroundf(cy - ry * sinf(k))}; }
	return n + 1;
}
W(BOOL, Arc, DC *d, int l, int t, int r, int b, int x1, int y1, int x2, int y2) { Point p[184]; int n = arc_points(l, t, r, b, x1, y1, x2, y2, p); return w_Polyline(d, p, n); }
W(BOOL, ArcTo, DC *d, int l, int t, int r, int b, int x1, int y1, int x2, int y2) {
	Point p[184];
	int n = arc_points(l, t, r, b, x1, y1, x2, y2, p);
	if (!n) return 0;
	w_LineTo(d, p[0].x, p[0].y);
	for (int i = 1; i < n; i++) w_LineTo(d, p[i].x, p[i].y);
	return 1;
}
W(BOOL, Chord, DC *d, int l, int t, int r, int b, int x1, int y1, int x2, int y2) { Point p[184]; int n = arc_points(l, t, r, b, x1, y1, x2, y2, p); return n && w_Polygon(d, p, n); }
W(BOOL, Pie, DC *d, int l, int t, int r, int b, int x1, int y1, int x2, int y2) {
	Point p[184];
	int n = arc_points(l, t, r, b, x1, y1, x2, y2, p);
	if (!n) return 0;
	p[n] = (Point){(l + r) / 2, (t + b) / 2};
	return w_Polygon(d, p, n + 1);
}
static void bezier(DC *d, Point a, const Point *c) { // trace depuis la position courante : a, c[0], c[1], c[2]
	for (int i = 1; i <= 24; i++) {
		float t = i / 24.0f, u = 1 - t, k0 = u * u * u, k1 = 3 * u * u * t, k2 = 3 * u * t * t, k3 = t * t * t;
		w_LineTo(d, lroundf(k0 * a.x + k1 * c[0].x + k2 * c[1].x + k3 * c[2].x), lroundf(k0 * a.y + k1 * c[0].y + k2 * c[1].y + k3 * c[2].y));
	}
}
W(BOOL, PolyBezierTo, DC *d, const Point *p, DWORD n) { for (DWORD i = 0; i + 2 < n; i += 3) bezier(d, d->pos, p + i); return 1; }
W(BOOL, PolyBezier, DC *d, const Point *p, DWORD n) {
	if (!n) return 0;
	Point keep = d->pos;
	d->pos = p[0];
	w_PolyBezierTo(d, p + 1, n - 1);
	d->pos = keep;
	return 1;
}
// --- texte a tabulations ---------------------------------------------------------------------------
// Largeur (et dessin si demande) d'une ligne dont les tabulations sautent aux taquets.
static int tabbed(DC *d, int x, int y, const char *s, int n, const int *tabs, int origin, bool draw) {
	int em = imax(1, text_w(d->font->font, d->font->size, "0")), at = x;
	const char *p = s;
	for (;;) {
		size_t len = strcspn(p, "\t");
		char *part = strndup(p, len);
		if (draw) text_out(d, at, y, 0, NULL, part, NULL, 0);
		at += text_w(d->font->font, d->font->size, part);
		free(part);
		if (!p[len]) return at - x;
		p += len + 1;
		int next = 0;
		if (n == 1 && tabs && tabs[0] > 0) next = origin + ((at - origin) / tabs[0] + 1) * tabs[0];
		else for (int i = 0; i < n && tabs; i++) if (origin + abs(tabs[i]) > at) { next = origin + abs(tabs[i]); break; }
		at = next ? next : origin + ((at - origin) / (8 * em) + 1) * 8 * em;
	}
}
static long tabbed_out(DC *d, int x, int y, const char *s, int ntabs, const int *tabs, int origin, bool draw) {
	int w = tabbed(d, x, y, s, ntabs, tabs, origin, draw);
	return (uint16_t)w | (uint32_t)font_height(d->font->size) << 16;
}
W(long, TabbedTextOutA, DC *d, int x, int y, const char *s, int n, int nt, const int *tabs, int origin) { char *t = narrow_n(s, n); long r = tabbed_out(d, x, y, t, nt, tabs, origin, true); free(t); return r; }
W(long, TabbedTextOutW, DC *d, int x, int y, const wchar16 *s, int n, int nt, const int *tabs, int origin) { char *t = wide_n(s, n); long r = tabbed_out(d, x, y, t, nt, tabs, origin, true); free(t); return r; }
W(DWORD, GetTabbedTextExtentA, DC *d, const char *s, int n, int nt, const int *tabs) { char *t = narrow_n(s, n); long r = tabbed_out(d, 0, 0, t, nt, tabs, 0, false); free(t); return r; }
W(DWORD, GetTabbedTextExtentW, DC *d, const wchar16 *s, int n, int nt, const int *tabs) { char *t = wide_n(s, n); long r = tabbed_out(d, 0, 0, t, nt, tabs, 0, false); free(t); return r; }
W(int, FillRect, DC *d, const WRect *r, Gdi *b) {
	uint32_t c = (uintptr_t)b <= 31 ? sys_color((int)(uintptr_t)b - 1) : b->style ? 0 : b->color;
	if (c && d->xf) {
		Gdi fill_ = {.type = O_BRUSH, .color = c}, none = {.type = O_PEN, .style = 5}, *pen = d->pen, *brush = d->brush;
		d->pen = &none; d->brush = &fill_;
		Point p[4] = {{r->left, r->top}, {r->right, r->top}, {r->right, r->bottom}, {r->left, r->bottom}};
		w_Polygon(d, p, 4);
		d->pen = pen; d->brush = brush;
	} else if (c) dc_fill(d, r->left, r->top, r->right - r->left, r->bottom - r->top, c);
	return 1;
}
W(int, FrameRect, DC *d, const WRect *r, Gdi *b) {
	int w = r->right - r->left, h = r->bottom - r->top;
	dc_fill(d, r->left, r->top, w, 1, b->color); dc_fill(d, r->left, r->bottom - 1, w, 1, b->color);
	dc_fill(d, r->left, r->top, 1, h, b->color); dc_fill(d, r->right - 1, r->top, 1, h, b->color);
	return 1;
}
W(BOOL, InvertRect, DC *d, const WRect *r) {
	Rect a = intersect(rect(X(d, r->left), Y(d, r->top), r->right - r->left, r->bottom - r->top), intersect(d->clip, rect(0, 0, d->w, d->h)));
	begin_z(d, a);
	for (int y = a.y; d->px && y < a.y + a.h; y++) for (int x = a.x; x < a.x + a.w; x++) d->px[y * d->w + x] ^= 0xffffff;
	end(d);
	return 1;
}
W(BOOL, DrawFocusRect, DC *d, const WRect *r) { return 1; }
W(BOOL, DrawEdge, DC *d, WRect *r, unsigned edge, unsigned flags) {
	Gdi b = {.type = O_BRUSH, .color = C_EDGE};
	w_FrameRect(d, r, &b);
	if (flags & 0x800) { WRect in = {r->left + 1, r->top + 1, r->right - 1, r->bottom - 1}; dc_fill(d, in.left, in.top, in.right - in.left, in.bottom - in.top, C_FACE); }
	return 1;
}
// Cases, boutons radio, fleches et boutons que les programmes dessinent eux-memes (les listes d'Inno Setup, par exemple).
W(BOOL, DrawFrameControl, DC *d, WRect *r, unsigned type, unsigned state) {
	Rect a = rect(X(d, r->left), Y(d, r->top), r->right - r->left, r->bottom - r->top);
	begin_z(d, rect(a.x - 2, a.y - 2, imax(a.w, 16) + 4, imax(a.h, 16) + 4));
	bool off = state & 0x100, down = state & 0x200, on = state & 0x400;
	int n = imin(imin(a.w, a.h), 16), kind = state & 0x1f;
	float x = a.x + (a.w - n) / 2, y = a.y + (a.h - n) / 2, u = n / 16.0f;
	uint32_t ink = off ? C_EDGE : C_ACCENT, in = off ? C_FACE : down ? C_PRESS : C_FIELD;
	Rect c = rect((int)x, (int)y, n, n);
	if (type == 4 && kind != 0x10) {
		if (kind == 1 || kind == 2 || kind == 4) {
			ellipse(x + n / 2.0f, y + n / 2.0f, n / 2.0f, n / 2.0f, C_EDGE);
			ellipse(x + n / 2.0f, y + n / 2.0f, n / 2.0f - 1, n / 2.0f - 1, in);
			if (on) ellipse(x + n / 2.0f, y + n / 2.0f, n / 4.0f, n / 4.0f, ink);
		} else {
			fill_round(c, 3, C_ALL, on ? ink : C_EDGE);
			if (!on) fill_round(inset(c, 1), 2, C_ALL, in);
			else if (kind == 8) fill(rect(c.x + n / 4, c.y + n / 2 - 1, n / 2, 2), C_FIELD);
			else { line(x + 3.5f * u, y + 8.5f * u, x + 6.5f * u, y + 11.5f * u, 2 * u, C_FIELD); line(x + 6.5f * u, y + 11.5f * u, x + 12.5f * u, y + 4.5f * u, 2 * u, C_FIELD); }
		}
	} else if (type == 2 && kind == 1) { line(x + 3.5f * u, y + 8.5f * u, x + 6.5f * u, y + 11.5f * u, 2 * u, C_TEXT); line(x + 6.5f * u, y + 11.5f * u, x + 12.5f * u, y + 4.5f * u, 2 * u, C_TEXT); }
	else if (type == 2 && kind == 2) ellipse(x + n / 2.0f, y + n / 2.0f, 3 * u, 3 * u, C_TEXT);
	else {
		fill_round(a, 4, C_ALL, C_EDGE);
		fill_round(inset(a, 1), 3, C_ALL, down || on ? C_PRESS : off ? C_FACE : C_FIELD);
		int way = type == 2 ? (kind == 0 ? 3 : -1) : type == 3 ? (kind == 5 ? 1 : kind < 4 ? kind : -1) : -1; // haut, bas, gauche, droite
		if (way >= 0) {
			float cx = a.x + a.w / 2.0f, cy = a.y + a.h / 2.0f, s = 3.5f * u;
			uint32_t t = off ? C_DIM : C_TEXT;
			if (way < 2) { float e = way ? s / 2 : -s / 2; line(cx - s, cy - e, cx, cy + e, 1.5f, t); line(cx, cy + e, cx + s, cy - e, 1.5f, t); }
			else { float e = way == 3 ? s / 2 : -s / 2; line(cx - e, cy - s, cx + e, cy, 1.5f, t); line(cx + e, cy, cx - e, cy + s, 1.5f, t); }
		}
	}
	end(d);
	return 1;
}
W(uint32_t, SetPixel, DC *d, int x, int y, uint32_t c) { dc_fill(d, x, y, 1, 1, colorref(c)); return c; }
W(BOOL, SetPixelV, DC *d, int x, int y, uint32_t c) { dc_fill(d, x, y, 1, 1, colorref(c)); return 1; }
W(uint32_t, GetPixel, DC *d, int x, int y) {
	x = X(d, x); y = Y(d, y);
	if (d->memory) dib_pull_z(d->bmp, rect(x, y, 1, 1));
	return d->px && x >= 0 && y >= 0 && x < d->w && y < d->h ? refcolor(d->px[y * d->w + x]) : ~0u;
}

// --- decoupe : un rectangle (clip), plus une region quand la forme est quelconque ------------------------------
static void rgn_free(Gdi *g) { if (g) free(g->rc), free(g); }
static Rect full_clip(const DC *d) { return d->memory || !d->wnd ? rect(0, 0, d->w, d->h) : d->clip; }
static void clip_box(DC *d, Rect base) { // resserre clip sur la region ; un seul rectangle : plus de region
	if (!d->rgn) return;
	d->clip = intersect(base, rect(d->rgn->w, d->rgn->h, d->rgn->width - d->rgn->w, d->rgn->style - d->rgn->h));
	if (d->rgn->nrc <= 1) rgn_free(d->rgn), d->rgn = NULL;
}
static void clip_op(DC *d, Gdi *other, int mode) { // other : en points de l'image ; libere
	Gdi *now = d->rgn ? d->rgn : rgn_rect(d->clip.x, d->clip.y, d->clip.x + d->clip.w, d->clip.y + d->clip.h), *out = rgn_new();
	rgn_combine(out, now, other, mode);
	rgn_free(now); rgn_free(other);
	d->rgn = out;
	clip_box(d, rect(-32768, -32768, 65536, 65536));
}
static Gdi *device_rect(DC *d, int l, int t, int r, int b) { return rgn_rect(X(d, l), Y(d, t), X(d, r), Y(d, b)); }
W(int, IntersectClipRect, DC *d, int l, int t, int r, int b) {
	if (d->rgn) clip_op(d, device_rect(d, l, t, r, b), 1);
	else d->clip = intersect(d->clip, rect(X(d, l), Y(d, t), r - l, b - t));
	return d->rgn ? 3 : 2;
}
W(int, ExcludeClipRect, DC *d, int l, int t, int r, int b) { clip_op(d, device_rect(d, l, t, r, b), 4); return d->rgn ? 3 : 2; }
W(int, ExtSelectClipRgn, DC *d, const Gdi *g, int mode) { // les coordonnees d'une region sont celles de la surface
	if (mode == 5 && !g) { rgn_free(d->rgn); d->rgn = NULL; d->clip = full_clip(d); return 2; }
	if (!g || g->type != O_REGION) return 0;
	Gdi *o = rgn_copy(g);
	rgn_offset(o, d->ox, d->oy);
	if (mode == 5) { rgn_free(d->rgn); d->rgn = NULL; d->clip = full_clip(d); clip_op(d, o, 1); }
	else clip_op(d, o, mode);
	return d->rgn ? 3 : 2;
}
W(int, SelectClipRgn, DC *d, const Gdi *g) { return w_ExtSelectClipRgn(d, g, 5); }
W(int, OffsetClipRgn, DC *d, int x, int y) { if (d->rgn) rgn_offset(d->rgn, x, y); d->clip.x += x; d->clip.y += y; return d->rgn ? 3 : 2; }
// Seul MM_TEXT existe : il ne reste que l'origine de la fenetre.
W(BOOL, DPtoLP, DC *d, Point *p, int n) { if (!d || !p) return 0; for (int i = 0; i < n; i++) p[i].x += d->worg.x, p[i].y += d->worg.y; return 1; }
W(BOOL, OffsetWindowOrgEx, DC *d, int x, int y, Point *old) { if (!d) return 0; if (old) *old = d->worg; d->worg = (Point){d->worg.x + x, d->worg.y + y}; return 1; }
W(int, GetClipRgn, DC *d, Gdi *g) { // 0 : pas de region choisie, 1 : copiee dans g
	if (!d || !g || g->type != O_REGION) return -1;
	if (d->rgn) {
		extern WINAPI int w_CombineRgn(Gdi *, const Gdi *, const Gdi *, int);
		w_CombineRgn(g, d->rgn, NULL, 5);
		rgn_offset(g, -d->ox, -d->oy);
		return 1;
	}
	Rect f = full_clip(d);
	if (d->clip.x == f.x && d->clip.y == f.y && d->clip.w == f.w && d->clip.h == f.h) return 0;
	extern WINAPI BOOL w_SetRectRgn(Gdi *, int, int, int, int);
	w_SetRectRgn(g, d->clip.x - d->ox, d->clip.y - d->oy, d->clip.x + d->clip.w - d->ox, d->clip.y + d->clip.h - d->oy);
	return 1;
}
W(int, GetClipBox, DC *d, WRect *r) {
	Rect c = intersect(d->clip, rect(0, 0, d->w, d->h));
	*r = (WRect){c.x - d->ox + d->worg.x, c.y - d->oy + d->worg.y, c.x + c.w - d->ox + d->worg.x, c.y + c.h - d->oy + d->worg.y};
	return 2;
}

// --- bitmaps ---------------------------------------------------------------------------------------
static Gdi *bitmap(int w, int h) {
	if (w < 1) w = 1;
	if (h < 1) h = 1;
	if (w > 16384 || h > 16384) return NULL;
	NEWOBJ(O_BITMAP);
	g->w = w; g->h = h;
	g->px = calloc((size_t)w * h, 4);
	if (!g->px) { free(g); return NULL; }
	return g;
}
W(Gdi *, CreateCompatibleBitmap, DC *d, int w, int h) { return bitmap(w, h); }
W(Gdi *, CreateBitmap, int w, int h, unsigned planes, unsigned bpp, const uint8_t *bits) {
	Gdi *g = bitmap(w, h);
	if (!g || !bits) return g;
	int stride = (g->w * bpp + 15) / 16 * 2;
	for (int y = 0; y < g->h; y++) for (int x = 0; x < g->w; x++) {
		const uint8_t *r = bits + (size_t)y * stride;
		g->px[y * g->w + x] = bpp == 32 ? ((const uint32_t *)r)[x] : bpp == 1 ? (r[x / 8] >> (7 - x % 8) & 1 ? 0xffffff : 0) : bpp == 24 ? r[3 * x] | r[3 * x + 1] << 8 | r[3 * x + 2] << 16 : 0;
	}
	return g;
}
typedef struct { uint32_t size; int32_t w, h; uint16_t planes, bpp; uint32_t compression, image, xppm, yppm, used, important; } BmpHead;
// Decrit une image DIB : stride, palette. Faux si le format n'est pas pris en charge.
static bool dib_setup(Gdi *g, const BmpHead *bi, unsigned usage) {
	int w = bi->w, h = bi->h < 0 ? -bi->h : bi->h, bpp = bi->bpp;
	if (w < 1 || h < 1 || w > 16384 || h > 16384 || (bi->compression && bi->compression != 3) || (bpp != 1 && bpp != 4 && bpp != 8 && bpp != 16 && bpp != 24 && bpp != 32)) return false;
	memset(g, 0, sizeof *g);
	g->type = O_BITMAP; g->w = w; g->h = h; g->bpp = bpp; g->topdown = bi->h < 0; g->stride = (w * bpp + 31) / 32 * 4;
	if (bpp <= 8 && !usage) {
		int n = bi->used && bi->used < 1u << bpp ? (int)bi->used : 1 << bpp;
		const uint8_t *p = (const uint8_t *)bi + bi->size;
		for (int i = 0; i < n; i++) g->pal[i] = p[4 * i] | p[4 * i + 1] << 8 | p[4 * i + 2] << 16;
	}
	return true;
}
W(Gdi *, CreateDIBSection, DC *d, const BmpHead *bi, unsigned usage, void **bits, HANDLE section, DWORD off) {
	NEWOBJ(O_BITMAP);
	if (!dib_setup(g, bi, usage)) { free(g); if (bits) *bits = NULL; SETERR(87); return NULL; }
	g->bits = calloc(g->stride, g->h);
	g->px = g->bpp == 32 && g->topdown ? (uint32_t *)g->bits : calloc((size_t)g->w * g->h, 4);
	if (bits) *bits = g->bits;
	return g;
}
// Image ARGB provisoire a partir des octets DIB du programme.
static uint32_t *dib_image(const BmpHead *bi, const void *bits, unsigned usage, Gdi *g) {
	if (!bits || !dib_setup(g, bi, usage)) return NULL;
	g->bits = (uint8_t *)bits;
	g->px = calloc((size_t)g->w * g->h, 4);
	dib_pull(g);
	return g->px;
}
W(int, GetDIBits, DC *d, Gdi *b, unsigned start, unsigned lines, uint8_t *bits, BmpHead *bi, unsigned usage) {
	if (!b || b->type != O_BITMAP) return 0;
	if (!bits) { bi->w = b->w; bi->h = b->h; bi->planes = 1; bi->bpp = 32; bi->compression = 0; bi->image = b->w * b->h * 4; return 1; }
	if ((bi->bpp != 32 && bi->bpp != 24) || bi->w != b->w) return 0;
	dib_pull(b);
	int h = abs(bi->h), stride = (b->w * bi->bpp + 31) / 32 * 4;
	unsigned n = 0;
	for (unsigned i = start; i < start + lines && i < (unsigned)imin(h, b->h); i++, n++) {
		int y = bi->h < 0 ? (int)i : b->h - 1 - (int)i;
		uint8_t *o = bits + (size_t)(i - start) * stride;
		if (bi->bpp == 32) memcpy(o, b->px + (size_t)y * b->w, b->w * 4);
		else for (int x = 0; x < b->w; x++) { uint32_t c = b->px[y * b->w + x]; o[3 * x] = c; o[3 * x + 1] = c >> 8; o[3 * x + 2] = c >> 16; }
	}
	return n;
}
W(int, SetDIBits, DC *d, Gdi *b, unsigned start, unsigned lines, const void *bits, const BmpHead *bi, unsigned usage) {
	Gdi t;
	if (!b || b->type != O_BITMAP || !dib_image(bi, bits, usage, &t)) return 0;
	for (int y = 0; y < imin(t.h, b->h); y++) memcpy(b->px + (size_t)y * b->w, t.px + (size_t)y * t.w, imin(t.w, b->w) * 4);
	free(t.px);
	dib_push(b);
	return lines;
}
// Copie (avec mise a l'echelle au plus proche) d'un rectangle source vers le contexte, selon le code rop.
// « force » : SourceConstantAlpha d'AlphaBlend, ou -1 hors melange ; « alpha » : alpha point par point.
static void blit_rop(DC *d, int x, int y, int w, int h, const uint32_t *src, int sw, int sh, int sx, int sy, int cw, int ch, uint32_t rop, uint32_t key, bool alpha, int force) {
	int fx = w < 0, fy = h < 0;
	if (fx) { x += w; w = -w; }
	if (fy) { y += h; h = -h; }
	if (cw < 0) { sx += cw; cw = -cw; fx = !fx; }
	if (ch < 0) { sy += ch; ch = -ch; fy = !fy; }
	int X0 = X(d, x), Y0 = Y(d, y);
	Rect a = intersect(rect(X0, Y0, w, h), intersect(d->clip, rect(0, 0, d->w, d->h)));
	if (!d->px || w <= 0 || h <= 0 || empty(a)) return;
	bool melange = alpha || (force >= 0 && force < 255);
	if (melange && !alpha && !force) return;
	uint32_t pat = d->brush && !d->brush->style ? d->brush->color : 0;
	uint32_t *copy = NULL;
	if (src == d->px) { copy = malloc((size_t)sw * sh * 4); memcpy(copy, src, (size_t)sw * sh * 4); src = copy; }
	int n = a.w;
	bool direct = cw == w && !fx; // chaque colonne lit la suivante
	int u0 = sx + a.x - X0, lo = 0, hi = n; // colonnes lues dans la source
	if (direct) { lo = iclamp(-u0, 0, n); hi = iclamp(sw - u0, lo, n); }
	bool plein = direct && lo == 0 && hi == n;
	// ligne : points rassembles ; col : colonne source de chaque point, -1 hors de la source
	uint32_t *ligne = plein ? NULL : malloc((size_t)n * 4);
	int *col = direct ? NULL : malloc((size_t)n * sizeof *col);
	for (int k = 0; col && k < n; k++) {
		int u = (int)((int64_t)(a.x + k - X0) * cw / w);
		if (fx) u = cw - 1 - u;
		col[k] = sx + u >= 0 && sx + u < sw ? sx + u : -1;
	}
	bool copie = rop == 0xcc0020 && !melange && key == ~0u && src && cw == w && !fx;
	uint32_t *vide = NULL; // ligne hors de la source : des zeros
	for (int j = a.y; j < a.y + a.h; j++) {
		int v = (int)((int64_t)(j - Y0) * ch / h);
		if (fy) v = ch - 1 - v;
		int yy = sy + v;
		uint32_t *o = d->px + (size_t)j * d->w + a.x;
		bool dedans = src && yy >= 0 && yy < sh;
		const uint32_t *s;
		if (copie && dedans) { // cas courant : rien n'est ecrit hors de la source
			if (hi > lo) memcpy(o + lo, src + (size_t)yy * sw + u0 + lo, (size_t)(hi - lo) * 4);
			continue;
		}
		if (dedans && plein) s = src + (size_t)yy * sw + u0;
		else if (!dedans) {
			if (!vide) vide = calloc(n, 4);
			s = vide;
		} else {
			const uint32_t *row = src + (size_t)yy * sw;
			if (col) for (int k = 0; k < n; k++) ligne[k] = col[k] < 0 ? 0 : row[col[k]];
			else { memset(ligne, 0, (size_t)n * 4); if (hi > lo) memcpy(ligne + lo, row + u0 + lo, (size_t)(hi - lo) * 4); }
			s = ligne;
		}
		if (melange) melange_ligne(o, s, n, alpha, force);
		else rop_ligne(o, s, n, rop, pat, key);
	}
	free(ligne);
	free(col);
	free(vide);
	free(copy);
}
static void transfer(DC *d, int x, int y, int w, int h, DC *s, int sx, int sy, int cw, int ch, uint32_t rop, uint32_t key, bool alpha, int force) {
	if (!d) return;
	int ux = s ? X(s, sx) : 0, uy = s ? Y(s, sy) : 0;
	if (s && s->memory) dib_pull_z(s->bmp, rect(imin(ux, ux + cw), imin(uy, uy + ch), abs(cw), abs(ch)));
	zone = intersect(rect(X(d, imin(x, x + w)), Y(d, imin(y, y + h)), abs(w), abs(h)), PARTOUT);
	if (d->memory) dib_pull_z(d->bmp, zone);
	blit_rop(d, x, y, w, h, s ? s->px : NULL, s ? s->w : 0, s ? s->h : 0, ux, uy, cw, ch, rop & 0xffffff, key, alpha, force);
	end(d);
}
W(BOOL, PatBlt, DC *d, int x, int y, int w, int h, DWORD rop) { transfer(d, x, y, w, h, NULL, 0, 0, w, h, rop, ~0u, false, -1); return 1; }
W(BOOL, BitBlt, DC *d, int x, int y, int w, int h, DC *s, int sx, int sy, DWORD rop) { if (w > 0 && h > 0) transfer(d, x, y, w, h, s, sx, sy, w, h, rop, ~0u, false, -1); return 1; }
W(BOOL, StretchBlt, DC *d, int x, int y, int w, int h, DC *s, int sx, int sy, int cw, int ch, DWORD rop) { transfer(d, x, y, w, h, s, sx, sy, cw, ch, rop, ~0u, false, -1); return 1; }
W(BOOL, TransparentBlt, DC *d, int x, int y, int w, int h, DC *s, int sx, int sy, int cw, int ch, uint32_t key) { transfer(d, x, y, w, h, s, sx, sy, cw, ch, 0xcc0020, colorref(key) & 0xffffff, false, -1); return 1; }
ALIAS(GdiTransparentBlt, w_TransparentBlt)
W(BOOL, AlphaBlend, DC *d, int x, int y, int w, int h, DC *s, int sx, int sy, int cw, int ch, DWORD bf) { transfer(d, x, y, w, h, s, sx, sy, cw, ch, 0xcc0020, ~0u, bf >> 24 & 1, bf >> 16 & 255); return 1; }
ALIAS(GdiAlphaBlend, w_AlphaBlend)
static int dib_draw(DC *d, int x, int y, int w, int h, int sx, int sy, int cw, int ch, const void *bits, const BmpHead *bi, unsigned usage, uint32_t rop) {
	Gdi t;
	uint32_t *px = dib_image(bi, bits, usage, &t);
	if (!px) return 0;
	zone = intersect(rect(X(d, imin(x, x + w)), Y(d, imin(y, y + h)), abs(w), abs(h)), PARTOUT);
	if (d->memory) dib_pull_z(d->bmp, zone);
	// sy part du bas pour une image a l'endroit DIB (hauteur positive)
	blit_rop(d, x, y, w, h, px, t.w, t.h, sx, t.topdown ? sy : t.h - sy - ch, cw, ch, rop & 0xffffff, ~0u, false, -1);
	end(d);
	free(px);
	return t.h;
}
W(int, StretchDIBits, DC *d, int x, int y, int w, int h, int sx, int sy, int cw, int ch, const void *bits, const BmpHead *bi, unsigned usage, DWORD rop) { return dib_draw(d, x, y, w, h, sx, sy, cw, ch, bits, bi, usage, rop); }
W(int, SetDIBitsToDevice, DC *d, int x, int y, DWORD w, DWORD h, int sx, int sy, unsigned start, unsigned lines, const void *bits, const BmpHead *bi, unsigned usage) { return dib_draw(d, x, y, w, h, sx, sy, w, h, bits, bi, usage, 0xcc0020) ? (int)lines : 0; }

// --- palettes et mesures fines : les ecrans sont en 32 bits, les palettes ne changent rien -----------------------
W(Gdi *, CreatePalette, const void *lp) { NEWOBJ(O_REGION); return g; }
W(Gdi *, SelectPalette, DC *d, Gdi *p, BOOL bg) { return p; }
W(unsigned, RealizePalette, DC *d) { return 0; }
W(unsigned, SetPaletteEntries, Gdi *p, unsigned a, unsigned n, const void *e) { return n; }
W(BOOL, UnrealizeObject, Gdi *p) { return 1; }
W(BOOL, UpdateColors, DC *d) { return 1; }
W(BOOL, TranslateCharsetInfo, DWORD *src, uint32_t *cs, DWORD flags) {
	if (!cs) return 0;
	memset(cs, 0, 32);
	cs[0] = 1; cs[1] = 65001; // jeu de caracteres par defaut, page UTF-8
	return 1;
}
W(BOOL, GetCharABCWidthsFloatA, DC *d, unsigned a, unsigned b, float *abc) {
	for (unsigned c = a; c <= b && c - a < 65536; c++) { wchar16 x = c; char t[8] = {0}; u16_to_u8(&x, 1, t, 7); abc[3 * (c - a)] = abc[3 * (c - a) + 2] = 0; abc[3 * (c - a) + 1] = c ? text_w(d->font->font, d->font->size, t) : 0; }
	return 1;
}
W(BOOL, GetCharABCWidthsFloatW, DC *d, unsigned a, unsigned b, float *abc) { return w_GetCharABCWidthsFloatA(d, a, b, abc); }
typedef struct { uint32_t size; wchar16 *out; uint32_t *order; int *dx, *caret; char *cls; wchar16 *glyphs; uint32_t n; int maxfit; } Placement_;
W(DWORD, GetCharacterPlacementW, DC *d, const wchar16 *s, int n, int max, Placement_ *r, DWORD flags) {
	int size[2], x = 0;
	for (int i = 0; i < n && r && i < (int)r->n; i++) {
		char t[8] = {0};
		u16_to_u8(s + i, 1, t, 7);
		int w = text_w(d->font->font, d->font->size, t);
		if (r->out) r->out[i] = s[i];
		if (r->order) r->order[i] = i;
		if (r->dx) r->dx[i] = w;
		if (r->caret) r->caret[i] = x;
		if (r->glyphs) r->glyphs[i] = s[i];
		x += w;
	}
	w_GetTextExtentPoint32W(d, s, n, size);
	return (uint16_t)size[0] | (uint32_t)size[1] << 16;
}
W(unsigned, GetOutlineTextMetricsA, DC *d, unsigned n, void *p) { return 0; }
W(unsigned, GetOutlineTextMetricsW, DC *d, unsigned n, void *p) { return 0; }

// Ce que les programmes Delphi (Inno Setup) interrogent sans en dependre : pas de palettes ni de liste de polices.
W(BOOL, RectVisible, DC *d, const WRect *r) {
	Rect c = intersect(d->clip, rect(0, 0, d->w, d->h));
	return X(d, r->right) > c.x && X(d, r->left) < c.x + c.w && Y(d, r->bottom) > c.y && Y(d, r->top) < c.y + c.h;
}
W(unsigned, GetDIBColorTable, DC *d, unsigned start, unsigned n, void *c) { (void)d; (void)start; (void)n; (void)c; return 0; }
W(unsigned, SetDIBColorTable, DC *d, unsigned start, unsigned n, const void *c) { (void)d; (void)start; (void)n; (void)c; return 0; }
W(unsigned, GetSystemPaletteEntries, DC *d, unsigned start, unsigned n, void *c) { (void)d; (void)start; (void)n; (void)c; return 0; }
W(unsigned, GetPaletteEntries, void *p, unsigned start, unsigned n, void *c) { (void)p; (void)start; (void)n; (void)c; return 0; }
W(int, EnumFontsW, DC *d, const wchar16 *face, void *proc, LPARAM l) { (void)d; (void)face; (void)proc; (void)l; return 1; }
W(int, EnumFontFamiliesExW, DC *d, void *lf, void *proc, LPARAM l, DWORD f) { (void)d; (void)lf; (void)proc; (void)l; (void)f; return 1; }
W(BOOL, GetWindowOrgEx, DC *d, Point *p) { *p = d->worg; return 1; }
W(BOOL, GetViewportOrgEx, DC *d, Point *p) { (void)d; *p = (Point){0, 0}; return 1; }
W(int, GetStretchBltMode, DC *d) { return d->stretch ? d->stretch : 1; }
W(BOOL, GetBrushOrgEx, DC *d, Point *p) { (void)d; *p = (Point){0, 0}; return 1; }
// Brosse faite d'une image : sa couleur moyenne (nos brosses sont unies).
W(Gdi *, CreatePatternBrush, Gdi *b) {
	uint64_t s[3] = {0}, n;
	if (!b || b->type != O_BITMAP || !b->px) return NULL;
	dib_pull(b);
	n = (uint64_t)b->w * b->h;
	for (uint64_t i = 0; i < n; i++) for (int k = 0; k < 3; k++) s[k] += b->px[i] >> 8 * k & 255;
	NEWOBJ(O_BRUSH);
	g->color = 0xff000000 | (uint32_t)(s[2] / n) << 16 | (uint32_t)(s[1] / n) << 8 | (uint32_t)(s[0] / n);
	return g;
}
