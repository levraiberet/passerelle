// Metafichiers : lecture des EMF et des WMF. La relecture passe par nos fonctions GDI et par la transformation
// du DC (fenetre, puis transformation du fichier, puis cadre demande). Pas d'enregistrement.
#include "fen.h"

typedef struct LogFontW_ { int h, w, esc, orient, weight; uint8_t italic, underline, strike, charset, out, clip, quality, pitch; wchar16 face[32]; } FontW;
WINAPI Gdi *w_CreateFontIndirectW(const void *f);
WINAPI Gdi *w_CreatePen(int, int, uint32_t), *w_CreateSolidBrush(uint32_t), *w_GetStockObject(int), *w_SelectObject(DC *, Gdi *);
WINAPI BOOL w_DeleteObject(Gdi *), w_SetWorldTransform(DC *, const float *), w_GetWorldTransform(DC *, float *), w_RestoreDC(DC *, int);
WINAPI int w_SaveDC(DC *), w_SetBkMode(DC *, int), w_SetROP2(DC *, int), w_SetPolyFillMode(DC *, int), w_SetStretchBltMode(DC *, int);
WINAPI unsigned w_SetTextAlign(DC *, unsigned);
WINAPI uint32_t w_SetTextColor(DC *, uint32_t), w_SetBkColor(DC *, uint32_t), w_SetPixel(DC *, int, int, uint32_t);
WINAPI BOOL w_MoveToEx(DC *, int, int, Point *), w_LineTo(DC *, int, int), w_Rectangle(DC *, int, int, int, int), w_Ellipse(DC *, int, int, int, int), w_RoundRect(DC *, int, int, int, int, int, int);
WINAPI BOOL w_Arc(DC *, int, int, int, int, int, int, int, int), w_ArcTo(DC *, int, int, int, int, int, int, int, int), w_Chord(DC *, int, int, int, int, int, int, int, int), w_Pie(DC *, int, int, int, int, int, int, int, int);
WINAPI BOOL w_Polygon(DC *, const Point *, int), w_Polyline(DC *, const Point *, int), w_PolyBezier(DC *, const Point *, DWORD), w_PolyBezierTo(DC *, const Point *, DWORD);
WINAPI BOOL w_ExtTextOutW(DC *, int, int, unsigned, const WRect *, const wchar16 *, unsigned, const int *), w_ExtTextOutA(DC *, int, int, unsigned, const WRect *, const char *, unsigned, const int *);
WINAPI BOOL w_PatBlt(DC *, int, int, int, int, DWORD);
WINAPI int w_StretchDIBits(DC *, int, int, int, int, int, int, int, int, const void *, const void *, unsigned, DWORD);

typedef struct { Point worg, vorg, wext, vext; int mode; float world[6]; } PlayState;
typedef struct { DC *d; float base[6], frame[6]; PlayState s, stack[16]; int depth; Gdi **h; int nh; } Play;
static const float unit[6] = {1, 0, 0, 1, 0, 0};

static uint32_t u32(const uint8_t *p) { uint32_t v; memcpy(&v, p, 4); return v; }
static int32_t i32(const uint8_t *p) { int32_t v; memcpy(&v, p, 4); return v; }
static int16_t i16(const uint8_t *p) { int16_t v; memcpy(&v, p, 2); return v; }
static float f32(const uint8_t *p) { float v; memcpy(&v, p, 4); return v; }

static void mul(float *o, const float *a, const float *b) { // a puis b
	float r[6] = {a[0] * b[0] + a[1] * b[2], a[0] * b[1] + a[1] * b[3], a[2] * b[0] + a[3] * b[2], a[2] * b[1] + a[3] * b[3], a[4] * b[0] + a[5] * b[2] + b[4], a[4] * b[1] + a[5] * b[3] + b[5]};
	memcpy(o, r, sizeof r);
}
static void apply(Play *p) {
	const PlayState *s = &p->s;
	float sx = s->mode >= 7 && s->wext.x ? (float)s->vext.x / s->wext.x : 1, sy = s->mode >= 7 && s->wext.y ? (float)s->vext.y / s->wext.y : 1;
	float page[6] = {sx, 0, 0, sy, s->vorg.x - s->worg.x * sx, s->vorg.y - s->worg.y * sy}, m[6];
	mul(m, s->world, page);
	mul(m, m, p->frame);
	mul(m, m, p->base);
	w_SetWorldTransform(p->d, m);
}
static void start(Play *p, DC *d, int slots) {
	p->d = d;
	p->nh = slots;
	p->h = calloc(slots ? slots : 1, sizeof *p->h);
	w_GetWorldTransform(d, p->base);
	memcpy(p->frame, unit, sizeof unit);
	memcpy(p->s.world, unit, sizeof unit);
	p->s.wext = p->s.vext = (Point){1, 1};
	p->s.mode = 1;
	w_SaveDC(d);
	w_SelectObject(d, w_GetStockObject(0));
	w_SelectObject(d, w_GetStockObject(7));
	w_SelectObject(d, w_GetStockObject(13));
}
static void finish(Play *p) {
	w_RestoreDC(p->d, -1);
	for (int i = 0; i < p->nh; i++) if (p->h[i]) w_DeleteObject(p->h[i]);
	free(p->h);
}
static void put(Play *p, uint32_t i, Gdi *g) {
	if (i < (uint32_t)p->nh) { if (p->h[i]) w_DeleteObject(p->h[i]); p->h[i] = g; } else if (g) w_DeleteObject(g);
}
static void save(Play *p) { w_SaveDC(p->d); if (p->depth < 16) p->stack[p->depth] = p->s; p->depth++; }
static void restore(Play *p, int level) {
	int n = level < 0 ? -level : p->depth - level + 1;
	while (n-- > 0 && p->depth > 0) { w_RestoreDC(p->d, -1); if (--p->depth < 16) p->s = p->stack[p->depth]; }
	apply(p);
}
// Image DIB : la destination passe par la transformation (rectangle droit), le dessin se fait sans elle.
static void image(Play *p, int x, int y, int w, int h, int sx, int sy, int cw, int ch, const uint8_t *bi, const uint8_t *bits, unsigned usage, uint32_t rop) {
	Point a = dc_map(p->d, x, y), b = dc_map(p->d, x + w, y + h);
	float keep[6];
	w_GetWorldTransform(p->d, keep);
	w_SetWorldTransform(p->d, unit);
	if (bi) w_StretchDIBits(p->d, a.x, a.y, b.x - a.x, b.y - a.y, sx, sy, cw, ch, bits, bi, usage, rop);
	else w_PatBlt(p->d, imin(a.x, b.x), imin(a.y, b.y), abs(b.x - a.x), abs(b.y - a.y), rop);
	w_SetWorldTransform(p->d, keep);
}
static Point *points(const uint8_t *d, uint32_t n, bool small) {
	Point *p = malloc((n ? n : 1) * sizeof *p);
	for (uint32_t i = 0; i < n; i++) p[i] = small ? (Point){i16(d + 4 * i), i16(d + 4 * i + 2)} : (Point){i32(d + 8 * i), i32(d + 8 * i + 4)};
	return p;
}
static void lines_to(Play *p, const Point *q, uint32_t n) { for (uint32_t i = 0; i < n; i++) w_LineTo(p->d, q[i].x, q[i].y); }
static void shape(Play *p, int kind, const uint8_t *d, uint32_t n, bool small) { // 2 bezier 3 polygone 4 ligne 5 bezier_to 6 ligne_to
	Point *q = points(d, n, small);
	if (kind == 2) w_PolyBezier(p->d, q, n);
	else if (kind == 3) w_Polygon(p->d, q, n);
	else if (kind == 4) w_Polyline(p->d, q, n);
	else if (kind == 5) w_PolyBezierTo(p->d, q, n);
	else lines_to(p, q, n);
	free(q);
}

// --- EMF -----------------------------------------------------------------------------------------
static bool is_emf(const uint8_t *m, size_t n) { return n >= 88 && u32(m) == 1 && u32(m + 40) == 0x464d4520; }
static void emf_record(Play *p, const uint8_t *r, uint32_t size) {
	uint32_t type = u32(r);
	DC *d = p->d;
#define NEED(k) if (size < (uint32_t)(k)) return
	switch (type) {
	case 2: case 3: case 4: case 5: case 6: case 85: case 86: case 87: case 88: case 89: {
		NEED(28);
		bool small = type >= 85;
		uint32_t n = u32(r + 24);
		if (n > (size - 28) / (small ? 4 : 8)) return;
		shape(p, small ? type - 83 : type, r + 28, n, small);
		return;
	}
	case 7: case 8: case 90: case 91: { // plusieurs lignes ou polygones
		NEED(32);
		bool small = type >= 90;
		uint32_t np = u32(r + 24), total = u32(r + 28), at = 0;
		if (np > (size - 32) / 4 || total > (size - 32 - 4 * np) / (small ? 4 : 8)) return;
		const uint8_t *pts = r + 32 + 4 * np;
		for (uint32_t i = 0; i < np; i++) {
			uint32_t n = u32(r + 32 + 4 * i);
			if (n > total - at) return;
			shape(p, type == 8 || type == 91 ? 3 : 4, pts + at * (small ? 4 : 8), n, small);
			at += n;
		}
		return;
	}
	case 9: NEED(16); p->s.wext = (Point){i32(r + 8), i32(r + 12)}; apply(p); return;
	case 10: NEED(16); p->s.worg = (Point){i32(r + 8), i32(r + 12)}; apply(p); return;
	case 11: NEED(16); p->s.vext = (Point){i32(r + 8), i32(r + 12)}; apply(p); return;
	case 12: NEED(16); p->s.vorg = (Point){i32(r + 8), i32(r + 12)}; apply(p); return;
	case 15: NEED(20); w_SetPixel(d, i32(r + 8), i32(r + 12), u32(r + 16)); return;
	case 17: NEED(12); p->s.mode = u32(r + 8); apply(p); return;
	case 18: NEED(12); w_SetBkMode(d, u32(r + 8)); return;
	case 19: NEED(12); w_SetPolyFillMode(d, u32(r + 8)); return;
	case 20: NEED(12); w_SetROP2(d, u32(r + 8)); return;
	case 21: NEED(12); w_SetStretchBltMode(d, u32(r + 8)); return;
	case 22: NEED(12); w_SetTextAlign(d, u32(r + 8)); return;
	case 24: NEED(12); w_SetTextColor(d, u32(r + 8)); return;
	case 25: NEED(12); w_SetBkColor(d, u32(r + 8)); return;
	case 27: NEED(16); w_MoveToEx(d, i32(r + 8), i32(r + 12), NULL); return;
	case 33: save(p); return;
	case 34: NEED(12); restore(p, i32(r + 8)); return;
	case 35: NEED(32); for (int i = 0; i < 6; i++) p->s.world[i] = f32(r + 8 + 4 * i); apply(p); return;
	case 36: {
		NEED(36);
		float m[6];
		uint32_t mode = u32(r + 32);
		for (int i = 0; i < 6; i++) m[i] = f32(r + 8 + 4 * i);
		if (mode == 1) memcpy(p->s.world, unit, sizeof unit);
		else if (mode == 2) mul(p->s.world, m, p->s.world);
		else if (mode == 3) mul(p->s.world, p->s.world, m);
		else if (mode == 4) memcpy(p->s.world, m, sizeof m);
		apply(p);
		return;
	}
	case 37: {
		NEED(12);
		uint32_t i = u32(r + 8);
		if (i & 0x80000000u) { if ((i & 0x7fffffff) < 20) w_SelectObject(d, w_GetStockObject(i & 0x7fffffff)); }
		else if (i < (uint32_t)p->nh && p->h[i]) w_SelectObject(d, p->h[i]);
		return;
	}
	case 38: NEED(28); put(p, u32(r + 8), w_CreatePen(u32(r + 12), i32(r + 16), u32(r + 24))); return;
	case 95: NEED(44); put(p, u32(r + 8), w_CreatePen(u32(r + 28) & 15, i32(r + 32), u32(r + 40))); return;
	case 39: {
		NEED(24);
		if (u32(r + 12) == 1) { put(p, u32(r + 8), NULL); if (u32(r + 8) < (uint32_t)p->nh) p->h[u32(r + 8)] = w_GetStockObject(5); }
		else put(p, u32(r + 8), w_CreateSolidBrush(u32(r + 16)));
		return;
	}
	case 40: NEED(12); put(p, u32(r + 8), NULL); return;
	case 42: NEED(24); w_Ellipse(d, i32(r + 8), i32(r + 12), i32(r + 16) + 1, i32(r + 20) + 1); return;
	case 43: NEED(24); w_Rectangle(d, i32(r + 8), i32(r + 12), i32(r + 16) + 1, i32(r + 20) + 1); return;
	case 44: NEED(32); w_RoundRect(d, i32(r + 8), i32(r + 12), i32(r + 16) + 1, i32(r + 20) + 1, i32(r + 24), i32(r + 28)); return;
	case 45: case 46: case 47: case 55: {
		NEED(40);
		int v[8];
		for (int i = 0; i < 8; i++) v[i] = i32(r + 8 + 4 * i);
		(type == 45 ? w_Arc : type == 46 ? w_Chord : type == 47 ? w_Pie : w_ArcTo)(d, v[0], v[1], v[2], v[3], v[4], v[5], v[6], v[7]);
		return;
	}
	case 54: NEED(16); w_LineTo(d, i32(r + 8), i32(r + 12)); return;
	case 76: case 77: { // BitBlt, StretchBlt
		NEED(100);
		uint32_t obi = u32(r + 84), obits = u32(r + 92), nbi = u32(r + 88), nbits = u32(r + 96);
		int w = i32(r + 32), h = i32(r + 36), cw = type == 77 && size >= 108 ? i32(r + 100) : w, ch = type == 77 && size >= 108 ? i32(r + 104) : h;
		bool has = obi && nbi >= 40 && obi < size && nbi <= size - obi && obits < size && nbits <= size - obits;
		image(p, i32(r + 24), i32(r + 28), w, h, i32(r + 44), i32(r + 48), cw, ch, has ? r + obi : NULL, has ? r + obits : NULL, u32(r + 80), u32(r + 40));
		return;
	}
	case 80: case 81: { // SetDIBitsToDevice, StretchDIBits
		NEED(type == 81 ? 80 : 76);
		uint32_t obi = u32(r + 48), nbi = u32(r + 52), obits = u32(r + 56), nbits = u32(r + 60);
		if (!obi || nbi < 40 || obi >= size || nbi > size - obi || obits >= size || nbits > size - obits) return;
		int cw = i32(r + 40), ch = i32(r + 44);
		image(p, i32(r + 24), i32(r + 28), type == 81 ? i32(r + 72) : cw, type == 81 ? i32(r + 76) : ch, i32(r + 32), i32(r + 36), cw, ch, r + obi, r + obits, u32(r + 64), type == 81 ? u32(r + 68) : 0xcc0020);
		return;
	}
	case 82: NEED(12 + sizeof(FontW)); { FontW f; memcpy(&f, r + 12, sizeof f); f.face[31] = 0; put(p, u32(r + 8), w_CreateFontIndirectW(&f)); } return;
	case 83: case 84: {
		NEED(76);
		uint32_t n = u32(r + 44), off = u32(r + 48), opt = u32(r + 52);
		if (off >= size || n > (size - off) / (type == 84 ? 2 : 1)) return;
		WRect rc;
		memcpy(&rc, r + 56, sizeof rc);
		if (type == 84) w_ExtTextOutW(d, i32(r + 36), i32(r + 40), opt & 6, opt & 6 ? &rc : NULL, (const wchar16 *)(r + off), n, NULL);
		else w_ExtTextOutA(d, i32(r + 36), i32(r + 40), opt & 6, opt & 6 ? &rc : NULL, (const char *)(r + off), n, NULL);
		return;
	}
	}
#undef NEED
}
static bool emf_play(DC *d, const uint8_t *m, size_t len, const WRect *to) {
	if (!is_emf(m, len)) return false;
	Play p = {0};
	start(&p, d, (uint16_t)i16(m + 56));
	if (to) {
		float dx = i32(m + 72), dy = i32(m + 76), mx = i32(m + 80) * 100.0f, my = i32(m + 84) * 100.0f;
		float x0 = i32(m + 24) * dx / (mx ? mx : 1), y0 = i32(m + 28) * dy / (my ? my : 1), x1 = i32(m + 32) * dx / (mx ? mx : 1), y1 = i32(m + 36) * dy / (my ? my : 1);
		float sx = x1 > x0 ? (to->right - to->left) / (x1 - x0) : 1, sy = y1 > y0 ? (to->bottom - to->top) / (y1 - y0) : 1;
		float f[6] = {sx, 0, 0, sy, to->left - x0 * sx, to->top - y0 * sy};
		memcpy(p.frame, f, sizeof f);
	}
	apply(&p);
	for (size_t at = 0; at + 8 <= len;) {
		uint32_t type = u32(m + at), size = u32(m + at + 4);
		if (size < 8 || size > len - at || type == 14) break;
		emf_record(&p, m + at, size);
		at += size;
	}
	finish(&p);
	return true;
}

// --- WMF -----------------------------------------------------------------------------------------
static int wmf_start(const uint8_t *m, size_t n) { // decalage de l'en-tete standard, -1 si ce n'est pas un WMF
	int at = n >= 40 && u32(m) == 0x9ac6cdd7 ? 22 : 0;
	return n >= (size_t)at + 18 && (i16(m + at) == 1 || i16(m + at) == 2) && i16(m + at + 2) == 9 ? at : -1;
}
static int free_slot(Play *p) { for (int i = 0; i < p->nh; i++) if (!p->h[i]) return i; return p->nh; }
static void wmf_record(Play *p, const uint8_t *a, uint32_t n) { // a : parametres, n : leur taille en octets
	DC *d = p->d;
	int fn = (uint16_t)i16(a - 2);
#define W16(i) i16(a + 2 * (i))
#define NEED(k) if (n < 2u * (k)) return
	switch (fn) {
	case 0x20b: NEED(2); p->s.worg = (Point){W16(1), W16(0)}; apply(p); return;
	case 0x20c: NEED(2); p->s.wext = (Point){W16(1), W16(0)}; apply(p); return;
	case 0x102: NEED(1); w_SetBkMode(d, W16(0)); return;
	case 0x106: NEED(1); w_SetPolyFillMode(d, W16(0)); return;
	case 0x12e: NEED(1); w_SetTextAlign(d, (uint16_t)W16(0)); return;
	case 0x201: NEED(2); w_SetBkColor(d, u32(a)); return;
	case 0x209: NEED(2); w_SetTextColor(d, u32(a)); return;
	case 0x214: NEED(2); w_MoveToEx(d, W16(1), W16(0), NULL); return;
	case 0x213: NEED(2); w_LineTo(d, W16(1), W16(0)); return;
	case 0x41b: NEED(4); w_Rectangle(d, W16(3), W16(2), W16(1), W16(0)); return;
	case 0x418: NEED(4); w_Ellipse(d, W16(3), W16(2), W16(1), W16(0)); return;
	case 0x61c: NEED(6); w_RoundRect(d, W16(5), W16(4), W16(3), W16(2), W16(1), W16(0)); return;
	case 0x817: NEED(8); w_Arc(d, W16(7), W16(6), W16(5), W16(4), W16(3), W16(2), W16(1), W16(0)); return;
	case 0x81a: NEED(8); w_Pie(d, W16(7), W16(6), W16(5), W16(4), W16(3), W16(2), W16(1), W16(0)); return;
	case 0x830: NEED(8); w_Chord(d, W16(7), W16(6), W16(5), W16(4), W16(3), W16(2), W16(1), W16(0)); return;
	case 0x41f: NEED(4); w_SetPixel(d, W16(3), W16(2), u32(a)); return;
	case 0x324: case 0x325: {
		NEED(1);
		uint32_t k = (uint16_t)W16(0);
		if (k <= (n - 2) / 4) shape(p, fn == 0x324 ? 3 : 4, a + 2, k, true);
		return;
	}
	case 0x538: {
		NEED(1);
		uint32_t np = (uint16_t)W16(0), at = 2 + 2 * np;
		for (uint32_t i = 0; i < np && 2 + 2 * i + 2 <= n; i++) {
			uint32_t k = (uint16_t)W16(1 + i);
			if (at > n || k > (n - at) / 4) return;
			shape(p, 3, a + at, k, true);
			at += 4 * k;
		}
		return;
	}
	case 0x2fa: NEED(5); put(p, free_slot(p), w_CreatePen(W16(0), W16(1), u32(a + 6))); return;
	case 0x2fc: NEED(3); { int i = free_slot(p); if (i < p->nh) p->h[i] = W16(0) == 1 ? w_GetStockObject(5) : w_CreateSolidBrush(u32(a + 2)); } return;
	case 0x2fb: {
		NEED(9);
		FontW f = {.h = W16(0), .w = W16(1), .esc = W16(2), .orient = W16(3), .weight = W16(4), .italic = a[10], .underline = a[11], .strike = a[12]};
		for (uint32_t i = 0; i < 31 && 18 + i < n && a[18 + i]; i++) f.face[i] = a[18 + i];
		put(p, free_slot(p), w_CreateFontIndirectW(&f));
		return;
	}
	case 0x142: case 0x1f9: put(p, free_slot(p), w_CreateSolidBrush(0x808080)); return;
	case 0xf7: case 0x6ff: put(p, free_slot(p), w_CreateSolidBrush(0)); return; // palette, region : gardent leur numero
	case 0x12d: NEED(1); if ((uint16_t)W16(0) < p->nh && p->h[(uint16_t)W16(0)]) w_SelectObject(d, p->h[(uint16_t)W16(0)]); return;
	case 0x1f0: NEED(1); put(p, (uint16_t)W16(0), NULL); return;
	case 0x1e: save(p); return;
	case 0x127: NEED(1); restore(p, W16(0)); return;
	case 0x521: {
		NEED(1);
		uint32_t k = (uint16_t)W16(0), pad = (k + 1) & ~1u;
		if (6 + pad <= n) w_ExtTextOutA(d, i16(a + 4 + pad), i16(a + 2 + pad), 0, NULL, (const char *)a + 2, k, NULL);
		return;
	}
	case 0xa32: {
		NEED(4);
		uint32_t k = (uint16_t)W16(2), opt = (uint16_t)W16(3), at = 8;
		WRect rc = {0};
		if (opt & 6) { NEED(8); rc = (WRect){W16(4), W16(5), W16(6), W16(7)}; at = 16; }
		if (at + k <= n) w_ExtTextOutA(d, W16(1), W16(0), opt & 6, opt & 6 ? &rc : NULL, (const char *)a + at, k, NULL);
		return;
	}
	case 0x61d: NEED(6); image(p, W16(5), W16(4), W16(3), W16(2), 0, 0, 0, 0, NULL, NULL, 0, u32(a)); return;
	case 0xf43: if (n >= 22 + 40) image(p, W16(10), W16(9), W16(8), W16(7), W16(6), W16(5), W16(4), W16(3), a + 22, a + 22 + u32(a + 22) + (i16(a + 36) <= 8 ? 4u << i16(a + 36) : u32(a + 38) == 3 ? 12 : 0), (uint16_t)W16(2), u32(a)); return;
	case 0xb41: if (n >= 20 + 40) image(p, W16(9), W16(8), W16(7), W16(6), W16(5), W16(4), W16(3), W16(2), a + 20, a + 20 + u32(a + 20) + (i16(a + 34) <= 8 ? 4u << i16(a + 34) : u32(a + 36) == 3 ? 12 : 0), 0, u32(a)); return;
	}
#undef W16
#undef NEED
}
static bool wmf_play(DC *d, const uint8_t *m, size_t len, const WRect *to) {
	int head = wmf_start(m, len);
	if (head < 0) return false;
	Play p = {0};
	start(&p, d, (uint16_t)i16(m + head + 10));
	size_t first = head + 2 * (uint16_t)i16(m + head + 2);
	if (to) { // le cadre du fichier (fenetre ou en-tete deplacable) remplit le rectangle demande
		Point org = {0, 0}, ext = {0, 0};
		if (head) org = (Point){i16(m + 6), i16(m + 8)}, ext = (Point){i16(m + 10) - org.x, i16(m + 12) - org.y};
		for (size_t at = first; at + 6 <= len;) {
			uint32_t size = u32(m + at);
			int fn = (uint16_t)i16(m + at + 4);
			if (size < 3 || size > (len - at) / 2 || !fn) break;
			if (size >= 5 && fn == 0x20b) org = (Point){i16(m + at + 8), i16(m + at + 6)};
			if (size >= 5 && fn == 0x20c) { ext = (Point){i16(m + at + 8), i16(m + at + 6)}; break; }
			at += 2 * (size_t)size;
		}
		p.s.mode = 8;
		p.s.worg = org;
		p.s.wext = ext.x && ext.y ? ext : (Point){to->right - to->left, to->bottom - to->top};
		p.s.vorg = (Point){to->left, to->top};
		p.s.vext = (Point){to->right - to->left, to->bottom - to->top};
		apply(&p);
	} // sinon : le repere du DC (MM_TEXT), la fenetre du fichier n'y change rien
	for (size_t at = first; at + 6 <= len;) {
		uint32_t size = u32(m + at);
		if (size < 3 || size > (len - at) / 2 || !i16(m + at + 4)) break;
		wmf_record(&p, m + at + 6, 2 * size - 6);
		at += 2 * (size_t)size;
	}
	finish(&p);
	return true;
}

// --- poignees ------------------------------------------------------------------------------------
static Gdi *meta_new(const void *data, size_t n) {
	if (!data || n < 18 || n > 64u << 20) return NULL;
	Gdi *g = calloc(1, sizeof *g);
	g->type = O_META;
	g->meta = malloc(n);
	memcpy(g->meta, data, n);
	g->meta_size = n;
	return g;
}
static bool meta_ok(const Gdi *g) { return g && g->type == O_META; }
W(Gdi *, SetEnhMetaFileBits, unsigned n, const uint8_t *data) { return data && is_emf(data, n) ? meta_new(data, n) : NULL; }
W(Gdi *, SetMetaFileBitsEx, unsigned n, const uint8_t *data) { return data && wmf_start(data, n) >= 0 ? meta_new(data, n) : NULL; }
W(Gdi *, SetWinMetaFileBits, unsigned n, const uint8_t *data, DC *ref, const void *picture) { return data && wmf_start(data, n) >= 0 ? meta_new(data, n) : NULL; }
static Gdi *from_file(const wchar16 *name, bool enhanced) {
	char path[4096];
	w2lin(name, path, sizeof path);
	FILE *f = fopen(path, "rbe");
	if (!f) { SETERR(2); return NULL; }
	long n = fseek(f, 0, SEEK_END) ? -1 : ftell(f);
	uint8_t *m = n > 0 && n <= 64 << 20 ? malloc(n) : NULL;
	Gdi *g = NULL;
	if (m && !fseek(f, 0, SEEK_SET) && fread(m, 1, n, f) == (size_t)n && (enhanced ? is_emf(m, n) : wmf_start(m, n) >= 0)) g = meta_new(m, n);
	free(m);
	fclose(f);
	return g;
}
W(Gdi *, GetEnhMetaFileW, const wchar16 *name) { return from_file(name, true); }
W(Gdi *, GetEnhMetaFileA, const char *name) { wchar16 *n = u16dup(name); Gdi *g = from_file(n, true); free(n); return g; }
W(Gdi *, GetMetaFileW, const wchar16 *name) { return from_file(name, false); }
W(Gdi *, GetMetaFileA, const char *name) { wchar16 *n = u16dup(name); Gdi *g = from_file(n, false); free(n); return g; }
W(Gdi *, CopyEnhMetaFileW, const Gdi *g, const wchar16 *file) { return meta_ok(g) && !file ? meta_new(g->meta, g->meta_size) : NULL; }
W(Gdi *, CopyEnhMetaFileA, const Gdi *g, const char *file) { return meta_ok(g) && !file ? meta_new(g->meta, g->meta_size) : NULL; }
W(BOOL, DeleteEnhMetaFile, Gdi *g) { return meta_ok(g) && w_DeleteObject(g); }
ALIAS(DeleteMetaFile, w_DeleteEnhMetaFile)
static unsigned give(const Gdi *g, unsigned n, void *out) {
	if (!meta_ok(g)) return 0;
	if (!out) return g->meta_size;
	if (n < g->meta_size) return 0;
	memcpy(out, g->meta, g->meta_size);
	return g->meta_size;
}
W(unsigned, GetEnhMetaFileBits, const Gdi *g, unsigned n, void *out) { return give(g, n, out); }
W(unsigned, GetMetaFileBitsEx, const Gdi *g, unsigned n, void *out) { return give(g, n, out); }
W(unsigned, GetEnhMetaFileHeader, const Gdi *g, unsigned n, void *out) {
	if (!meta_ok(g) || !is_emf(g->meta, g->meta_size)) return 0;
	unsigned head = imin(u32(g->meta + 4), 108);
	if (!out) return head;
	if (n > head) n = head;
	memcpy(out, g->meta, n);
	return n;
}
W(BOOL, PlayEnhMetaFile, DC *d, const Gdi *g, const WRect *r) {
	if (!d || !meta_ok(g) || !r) return 0;
	return emf_play(d, g->meta, g->meta_size, r) || wmf_play(d, g->meta, g->meta_size, r);
}
W(BOOL, PlayMetaFile, DC *d, const Gdi *g) { return d && meta_ok(g) && wmf_play(d, g->meta, g->meta_size, NULL); }
