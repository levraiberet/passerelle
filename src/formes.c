// gdi32 : regions (decoupe de forme quelconque), transformation du monde et metafichiers EMF / WMF rejoues.
#include "wnd.h"
#include <math.h>

// --- regions : rectangles disjoints, ranges par bandes ---------------------------------------------
typedef struct { WRect *r; int n, cap; } Rects;
static void add_rect(Rects *o, int l, int t, int r, int b) {
	if (r <= l || b <= t || o->n >= 1 << 18) return;
	if (o->n == o->cap) o->r = realloc(o->r, (o->cap = o->cap * 2 + 16) * sizeof *o->r);
	o->r[o->n++] = (WRect){l, t, r, b};
}
static void set(Gdi *g, Rects v) { // prend les rectangles ; w, h, width, style : le rectangle englobant
	free(g->rc);
	g->rc = v.r; g->nrc = v.n;
	WRect b = {0, 0, 0, 0};
	for (int i = 0; i < v.n; i++) {
		if (!i) b = v.r[0];
		b.left = imin(b.left, v.r[i].left); b.top = imin(b.top, v.r[i].top); b.right = imax(b.right, v.r[i].right); b.bottom = imax(b.bottom, v.r[i].bottom);
	}
	g->w = b.left; g->h = b.top; g->width = b.right; g->style = b.bottom;
}
static int kind(const Gdi *g) { return !g->nrc ? 1 : g->nrc == 1 ? 2 : 3; } // NULLREGION, SIMPLE, COMPLEX
Gdi *rgn_new(void) { Gdi *g = calloc(1, sizeof *g); g->type = O_REGION; return g; }
Gdi *rgn_rect(int l, int t, int r, int b) {
	Gdi *g = rgn_new();
	Rects v = {0};
	add_rect(&v, imin(l, r), imin(t, b), imax(l, r), imax(t, b));
	set(g, v);
	return g;
}
Gdi *rgn_copy(const Gdi *a) {
	if (!a) return NULL;
	Gdi *g = rgn_new();
	Rects v = {0};
	for (int i = 0; i < a->nrc; i++) add_rect(&v, a->rc[i].left, a->rc[i].top, a->rc[i].right, a->rc[i].bottom);
	set(g, v);
	return g;
}
static int cmp_int(const void *a, const void *b) { int x = *(const int *)a, y = *(const int *)b; return (x > y) - (x < y); }
typedef struct { int a, b; } Span;
static int cmp_span(const void *a, const void *b) { return ((const Span *)a)->a - ((const Span *)b)->a; }
static int spans(const Gdi *g, int y, Span *s) { // intervalles de la region sur la ligne y
	int n = 0, m = 0;
	for (int i = 0; g && i < g->nrc; i++) if (g->rc[i].top <= y && y < g->rc[i].bottom) s[n++] = (Span){g->rc[i].left, g->rc[i].right};
	if (n) qsort(s, n, sizeof *s, cmp_span);
	for (int i = 0; i < n; i++) if (m && s[i].a <= s[m - 1].b) s[m - 1].b = imax(s[m - 1].b, s[i].b); else s[m++] = s[i];
	return m;
}
static bool in_span(const Span *s, int n, int x) { for (int i = 0; i < n; i++) if (x >= s[i].a && x < s[i].b) return true; return false; }
// mode : 1 et, 2 ou, 3 ou exclusif, 4 difference, 5 copie
int rgn_combine(Gdi *dst, const Gdi *a, const Gdi *b, int mode) {
	int na = a ? a->nrc : 0, nb = mode == 5 || !b ? 0 : b->nrc, n = na + nb, ny = 0;
	int *ys = malloc((2 * n + 1) * sizeof *ys), *xs = malloc((4 * n + 2) * sizeof *xs);
	Span *sa = malloc((na + 1) * sizeof *sa), *sb = malloc((nb + 1) * sizeof *sb);
	for (int i = 0; i < n; i++) { const WRect *r = i < na ? &a->rc[i] : &b->rc[i - na]; ys[ny++] = r->top; ys[ny++] = r->bottom; }
	if (ny) qsort(ys, ny, sizeof *ys, cmp_int);
	Rects v = {0};
	int last = 0, nlast = 0; // bande precedente, pour fondre les bandes identiques
	for (int k = 0; k + 1 < ny; k++) {
		int y = ys[k], y2 = ys[k + 1];
		if (y == y2) continue;
		int ma = spans(a, y, sa), mb = nb ? spans(b, y, sb) : 0, nx = 0, start = v.n;
		for (int i = 0; i < ma; i++) xs[nx++] = sa[i].a, xs[nx++] = sa[i].b;
		for (int i = 0; i < mb; i++) xs[nx++] = sb[i].a, xs[nx++] = sb[i].b;
		if (nx) qsort(xs, nx, sizeof *xs, cmp_int);
		for (int i = 0; i + 1 < nx; i++) {
			if (xs[i] == xs[i + 1]) continue;
			bool p = in_span(sa, ma, xs[i]), q = in_span(sb, mb, xs[i]);
			if (!(mode == 1 ? p && q : mode == 2 ? p || q : mode == 3 ? p != q : mode == 4 ? p && !q : p)) continue;
			if (v.n > start && v.r[v.n - 1].right == xs[i]) v.r[v.n - 1].right = xs[i + 1]; else add_rect(&v, xs[i], y, xs[i + 1], y2);
		}
		int count = v.n - start;
		bool join = count && count == nlast && v.r[last].bottom == y;
		for (int i = 0; join && i < count; i++) join = v.r[last + i].left == v.r[start + i].left && v.r[last + i].right == v.r[start + i].right;
		if (join) { for (int i = 0; i < count; i++) v.r[last + i].bottom = y2; v.n = start; }
		else last = start, nlast = count;
	}
	free(ys); free(xs); free(sa); free(sb);
	set(dst, v);
	return kind(dst);
}
void rgn_offset(Gdi *g, int x, int y) {
	for (int i = 0; i < g->nrc; i++) g->rc[i].left += x, g->rc[i].right += x, g->rc[i].top += y, g->rc[i].bottom += y;
	g->w += x; g->width += x; g->h += y; g->style += y;
}
bool rgn_has(const Gdi *g, int x, int y) {
	for (int i = 0; i < g->nrc; i++) if (x >= g->rc[i].left && x < g->rc[i].right && y >= g->rc[i].top && y < g->rc[i].bottom) return true;
	return false;
}
// Polygones (regle pair-impair ou non nulle) : une ligne a la fois, au centre des points.
static Gdi *rgn_poly(const Point *p, const int *counts, int npoly, int mode) {
	int total = 0, lo = 1 << 30, hi = -(1 << 30);
	for (int i = 0; i < npoly; i++) { if (counts[i] < 0 || counts[i] > 4096) return NULL; total += counts[i]; }
	for (int i = 0; i < total; i++) lo = imin(lo, p[i].y), hi = imax(hi, p[i].y);
	lo = imax(lo, -8192); hi = imin(hi, 8192);
	struct { float x; int dir; } *cut = malloc((total + 1) * sizeof *cut), t;
	Rects v = {0};
	for (int y = lo; y < hi; y++) {
		int m = 0, at = 0;
		float cy = y + 0.5f;
		for (int k = 0; k < npoly; k++) {
			for (int i = 0; i < counts[k]; i++) {
				Point a = p[at + i], b = p[at + (i + 1) % counts[k]];
				if ((a.y <= cy) != (b.y <= cy)) cut[m].x = a.x + (cy - a.y) * (b.x - a.x) / (float)(b.y - a.y), cut[m++].dir = b.y > a.y ? 1 : -1;
			}
			at += counts[k];
		}
		for (int i = 1; i < m; i++) for (int j = i; j && cut[j].x < cut[j - 1].x; j--) t = cut[j], cut[j] = cut[j - 1], cut[j - 1] = t;
		for (int i = 0, wind = 0; i + 1 < m; i++) {
			wind += cut[i].dir;
			if (mode == 2 ? wind != 0 : !(i & 1)) add_rect(&v, ceilf(cut[i].x - 0.5f), y, ceilf(cut[i + 1].x - 0.5f), y + 1);
		}
	}
	free(cut);
	Gdi *lines = rgn_new(), *g = rgn_new();
	set(lines, v);
	rgn_combine(g, lines, NULL, 5);
	free(lines->rc); free(lines);
	return g;
}
static Gdi *rgn_round(int l, int t, int r, int b, float rx, float ry) { // rectangle aux coins en ellipse
	Rects v = {0};
	rx = fminf(rx, (r - l) / 2.0f); ry = fminf(ry, (b - t) / 2.0f);
	for (int y = t; y < b && y < t + 16384; y++) {
		float d = y + 0.5f < t + ry ? t + ry - (y + 0.5f) : y + 0.5f > b - ry ? y + 0.5f - (b - ry) : 0, in = 0;
		if (d > 0 && ry > 0) in = rx - rx * sqrtf(fmaxf(0, 1 - d * d / (ry * ry)));
		add_rect(&v, l + (int)lroundf(in), y, r - (int)lroundf(in), y + 1);
	}
	Gdi *lines = rgn_new(), *g = rgn_new();
	set(lines, v);
	rgn_combine(g, lines, NULL, 5);
	free(lines->rc); free(lines);
	return g;
}
W(Gdi *, CreateRectRgn, int l, int t, int r, int b) { return rgn_rect(l, t, r, b); }
W(Gdi *, CreateRectRgnIndirect, const WRect *r) { return rgn_rect(r->left, r->top, r->right, r->bottom); }
W(Gdi *, CreateEllipticRgn, int l, int t, int r, int b) { return rgn_round(l, t, r, b, (r - l) / 2.0f, (b - t) / 2.0f); }
W(Gdi *, CreateEllipticRgnIndirect, const WRect *r) { return w_CreateEllipticRgn(r->left, r->top, r->right, r->bottom); }
W(Gdi *, CreateRoundRectRgn, int l, int t, int r, int b, int w, int h) { return rgn_round(l, t, r, b, abs(w) / 2.0f, abs(h) / 2.0f); }
W(Gdi *, CreatePolygonRgn, const Point *p, int n, int mode) { return n > 1 ? rgn_poly(p, &n, 1, mode) : NULL; }
W(Gdi *, CreatePolyPolygonRgn, const Point *p, const int *counts, int n, int mode) { return n > 0 && n < 1024 ? rgn_poly(p, counts, n, mode) : NULL; }
W(int, CombineRgn, Gdi *dst, const Gdi *a, const Gdi *b, int mode) {
	if (!dst || !a || dst->type != O_REGION || a->type != O_REGION || mode < 1 || mode > 5 || (mode != 5 && (!b || b->type != O_REGION))) return 0;
	Gdi *ca = rgn_copy(a), *cb = mode != 5 ? rgn_copy(b) : NULL;
	int k = rgn_combine(dst, ca, cb, mode);
	free(ca->rc); free(ca);
	if (cb) free(cb->rc), free(cb);
	return k;
}
W(BOOL, SetRectRgn, Gdi *g, int l, int t, int r, int b) {
	if (!g || g->type != O_REGION) return 0;
	Rects v = {0};
	add_rect(&v, imin(l, r), imin(t, b), imax(l, r), imax(t, b));
	set(g, v);
	return 1;
}
W(int, GetRgnBox, const Gdi *g, WRect *r) { if (!g || g->type != O_REGION) return 0; *r = (WRect){g->w, g->h, g->width, g->style}; return kind(g); }
W(int, OffsetRgn, Gdi *g, int x, int y) { if (!g || g->type != O_REGION) return 0; rgn_offset(g, x, y); return kind(g); }
W(BOOL, PtInRegion, const Gdi *g, int x, int y) { return g && g->type == O_REGION && rgn_has(g, x, y); }
W(BOOL, RectInRegion, const Gdi *g, const WRect *r) {
	if (!g || g->type != O_REGION) return 0;
	for (int i = 0; i < g->nrc; i++) if (imax(g->rc[i].left, imin(r->left, r->right)) < imin(g->rc[i].right, imax(r->left, r->right)) && imax(g->rc[i].top, imin(r->top, r->bottom)) < imin(g->rc[i].bottom, imax(r->top, r->bottom))) return 1;
	return 0;
}
W(BOOL, EqualRgn, const Gdi *a, const Gdi *b) { return a && b && a->nrc == b->nrc && (!a->nrc || !memcmp(a->rc, b->rc, a->nrc * sizeof *a->rc)); }
W(DWORD, GetRegionData, const Gdi *g, DWORD n, uint32_t *out) {
	if (!g || g->type != O_REGION) return 0;
	DWORD need = 32 + g->nrc * 16;
	if (!out) return need;
	if (n < need) return 0;
	out[0] = 32; out[1] = 1; out[2] = g->nrc; out[3] = g->nrc * 16;
	memcpy(out + 4, &(WRect){g->w, g->h, g->width, g->style}, 16);
	memcpy(out + 8, g->rc, g->nrc * 16);
	return need;
}
W(Gdi *, ExtCreateRegion, const float *xf, DWORD n, const uint32_t *d) {
	if (!d || n < 32 || d[2] > (n - 32) / 16 || d[2] > 1 << 16) return NULL;
	const WRect *r = (const WRect *)(d + 8);
	Rects v = {0};
	for (uint32_t i = 0; i < d[2]; i++) add_rect(&v, r[i].left, r[i].top, r[i].right, r[i].bottom);
	Gdi *lines = rgn_new(), *g = rgn_new();
	set(lines, v);
	rgn_combine(g, lines, NULL, 5);
	free(lines->rc); free(lines);
	return g;
}
W(BOOL, FillRgn, DC *d, const Gdi *g, const Gdi *brush) {
	if (!d || !g || g->type != O_REGION || !brush || brush->style) return 0;
	for (int i = 0; i < g->nrc; i++) dc_fill(d, g->rc[i].left, g->rc[i].top, g->rc[i].right - g->rc[i].left, g->rc[i].bottom - g->rc[i].top, brush->color);
	return 1;
}
W(BOOL, PaintRgn, DC *d, const Gdi *g) { return d && w_FillRgn(d, g, d->brush); }
W(BOOL, FrameRgn, DC *d, const Gdi *g, const Gdi *brush, int w, int h) { // la region moins son interieur
	if (!g || g->type != O_REGION || w <= 0 || h <= 0) return 0;
	Gdi *in = rgn_copy(g), *move = rgn_new(), *edge_ = rgn_new();
	static const int8_t dir[4][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
	for (int i = 0; i < 4; i++) {
		rgn_combine(move, g, NULL, 5);
		rgn_offset(move, dir[i][0] * w, dir[i][1] * h);
		Gdi *keep = rgn_copy(in);
		rgn_combine(in, keep, move, 1);
		free(keep->rc); free(keep);
	}
	rgn_combine(edge_, g, in, 4);
	BOOL ok = w_FillRgn(d, edge_, brush);
	free(in->rc); free(in); free(move->rc); free(move); free(edge_->rc); free(edge_);
	return ok;
}
