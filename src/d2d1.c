// Direct2D en logiciel : fabrique, geometries, brosses, images, cibles de rendu (fenetre, DC, image WIC, hors ecran),
// texte par DirectWrite. L'image d'une cible est en BGRA premultiplie.
#include "d2d.h"

#define VT_ID2D1Factory1
#define VT_ID2D1HwndRenderTarget
#define VT_ID2D1DCRenderTarget
#define VT_ID2D1BitmapRenderTarget
#define VT_ID2D1Bitmap1
#define VT_ID2D1SolidColorBrush
#define VT_ID2D1LinearGradientBrush
#define VT_ID2D1RadialGradientBrush
#define VT_ID2D1BitmapBrush1
#define VT_ID2D1GradientStopCollection1
#define VT_ID2D1StrokeStyle
#define VT_ID2D1RectangleGeometry
#define VT_ID2D1RoundedRectangleGeometry
#define VT_ID2D1EllipseGeometry
#define VT_ID2D1PathGeometry
#define VT_ID2D1TransformedGeometry
#define VT_ID2D1GeometryGroup
#define VT_ID2D1GeometrySink
#define VT_ID2D1Layer
#define VT_ID2D1DrawingStateBlock
#define VT_ID2D1Device
#define VT_ID2D1DeviceContext
#define VT_ID2D1Image
#define VT_ID2D1Effect
#define V(i, m, n) K_##i##_##m,
enum {
#include "d2dvt.h"
};
#undef V
#define V(i, m, n) TALON(i, m, n)
#include "d2dvt.h"
#undef V
#undef VT_ID2D1Factory1
#undef VT_ID2D1HwndRenderTarget
#undef VT_ID2D1DCRenderTarget
#undef VT_ID2D1BitmapRenderTarget
#undef VT_ID2D1Bitmap1
#undef VT_ID2D1SolidColorBrush
#undef VT_ID2D1LinearGradientBrush
#undef VT_ID2D1RadialGradientBrush
#undef VT_ID2D1BitmapBrush1
#undef VT_ID2D1GradientStopCollection1
#undef VT_ID2D1StrokeStyle
#undef VT_ID2D1RectangleGeometry
#undef VT_ID2D1RoundedRectangleGeometry
#undef VT_ID2D1EllipseGeometry
#undef VT_ID2D1PathGeometry
#undef VT_ID2D1TransformedGeometry
#undef VT_ID2D1GeometryGroup
#undef VT_ID2D1GeometrySink
#undef VT_ID2D1Layer
#undef VT_ID2D1DrawingStateBlock
#undef VT_ID2D1Device
#undef VT_ID2D1DeviceContext
#undef VT_ID2D1Image
#undef VT_ID2D1Effect
#define V(i, m, n) (void *)s_##i##_##m,
static void *vt_ID2D1Factory1[] = {
#define VT_ID2D1Factory1
#include "d2dvt.h"
#undef VT_ID2D1Factory1
};
static void *vt_ID2D1HwndRenderTarget[] = {
#define VT_ID2D1HwndRenderTarget
#include "d2dvt.h"
#undef VT_ID2D1HwndRenderTarget
};
static void *vt_ID2D1DCRenderTarget[] = {
#define VT_ID2D1DCRenderTarget
#include "d2dvt.h"
#undef VT_ID2D1DCRenderTarget
};
static void *vt_ID2D1BitmapRenderTarget[] = {
#define VT_ID2D1BitmapRenderTarget
#include "d2dvt.h"
#undef VT_ID2D1BitmapRenderTarget
};
static void *vt_ID2D1Bitmap1[] = {
#define VT_ID2D1Bitmap1
#include "d2dvt.h"
#undef VT_ID2D1Bitmap1
};
static void *vt_ID2D1SolidColorBrush[] = {
#define VT_ID2D1SolidColorBrush
#include "d2dvt.h"
#undef VT_ID2D1SolidColorBrush
};
static void *vt_ID2D1LinearGradientBrush[] = {
#define VT_ID2D1LinearGradientBrush
#include "d2dvt.h"
#undef VT_ID2D1LinearGradientBrush
};
static void *vt_ID2D1RadialGradientBrush[] = {
#define VT_ID2D1RadialGradientBrush
#include "d2dvt.h"
#undef VT_ID2D1RadialGradientBrush
};
static void *vt_ID2D1BitmapBrush1[] = {
#define VT_ID2D1BitmapBrush1
#include "d2dvt.h"
#undef VT_ID2D1BitmapBrush1
};
static void *vt_ID2D1GradientStopCollection1[] = {
#define VT_ID2D1GradientStopCollection1
#include "d2dvt.h"
#undef VT_ID2D1GradientStopCollection1
};
static void *vt_ID2D1StrokeStyle[] = {
#define VT_ID2D1StrokeStyle
#include "d2dvt.h"
#undef VT_ID2D1StrokeStyle
};
static void *vt_ID2D1RectangleGeometry[] = {
#define VT_ID2D1RectangleGeometry
#include "d2dvt.h"
#undef VT_ID2D1RectangleGeometry
};
static void *vt_ID2D1RoundedRectangleGeometry[] = {
#define VT_ID2D1RoundedRectangleGeometry
#include "d2dvt.h"
#undef VT_ID2D1RoundedRectangleGeometry
};
static void *vt_ID2D1EllipseGeometry[] = {
#define VT_ID2D1EllipseGeometry
#include "d2dvt.h"
#undef VT_ID2D1EllipseGeometry
};
static void *vt_ID2D1PathGeometry[] = {
#define VT_ID2D1PathGeometry
#include "d2dvt.h"
#undef VT_ID2D1PathGeometry
};
static void *vt_ID2D1TransformedGeometry[] = {
#define VT_ID2D1TransformedGeometry
#include "d2dvt.h"
#undef VT_ID2D1TransformedGeometry
};
static void *vt_ID2D1GeometryGroup[] = {
#define VT_ID2D1GeometryGroup
#include "d2dvt.h"
#undef VT_ID2D1GeometryGroup
};
static void *vt_ID2D1GeometrySink[] = {
#define VT_ID2D1GeometrySink
#include "d2dvt.h"
#undef VT_ID2D1GeometrySink
};
static void *vt_ID2D1Layer[] = {
#define VT_ID2D1Layer
#include "d2dvt.h"
#undef VT_ID2D1Layer
};
static void *vt_ID2D1DrawingStateBlock[] = {
#define VT_ID2D1DrawingStateBlock
#include "d2dvt.h"
#undef VT_ID2D1DrawingStateBlock
};
static void *vt_ID2D1Device[] = {
#define VT_ID2D1Device
#include "d2dvt.h"
#undef VT_ID2D1Device
};
static void *vt_ID2D1DeviceContext[] = {
#define VT_ID2D1DeviceContext
#include "d2dvt.h"
#undef VT_ID2D1DeviceContext
};
static void *vt_ID2D1Image[] = {
#define VT_ID2D1Image
#include "d2dvt.h"
#undef VT_ID2D1Image
};
static void *vt_ID2D1Effect[] = {
#define VT_ID2D1Effect
#include "d2dvt.h"
#undef VT_ID2D1Effect
};
#undef V

WINAPI DC *w_GetDC(HWND h);
WINAPI int w_ReleaseDC(HWND h, DC *d);
static Dobj *factory;
typedef struct { float r, g, b, a; } Couleur;
typedef struct { uint32_t w, h; } TailleU;
typedef struct { float w, h; } TailleF;
typedef struct { uint32_t l, t, r, b; } RectU;
typedef struct { uint32_t x, y; } PointU;
typedef struct { uint32_t format, alpha; } Format;
static WINAPI void get_factory(Dobj *o, Dobj **out) { *out = factory; obj_ref(factory); }

// --- images --------------------------------------------------------------------------------------
typedef struct { Dobj o; uint32_t *px; int w, h; float dpix, dpiy; bool opaque; void *surface; uint32_t options; } Image; // surface : IDXGISurface partagee
static void image_fin(Dobj *o) {
	Image *m = (Image *)o;
	free(m->px);
	if (m->surface) ((uint32_t (WINAPI *)(void *))(*(void ***)m->surface)[2])(m->surface);
}
static Image *image_cree(int w, int h, float dpix, float dpiy, bool opaque) {
	if (w < 0 || h < 0 || w > 16384 || h > 16384) return NULL;
	Image *m = dobj_new(sizeof *m, vt_ID2D1Bitmap1, image_fin, 0xa2296057, 0xa898a84c, 0x65019f75);
	m->w = w; m->h = h; m->dpix = dpix > 0 ? dpix : 96; m->dpiy = dpiy > 0 ? dpiy : 96; m->opaque = opaque;
	m->px = calloc((size_t)imax(w, 1) * imax(h, 1), 4);
	return m;
}
static inline uint32_t mul8(uint32_t a, uint32_t b) { uint32_t t = a * b + 128; return (t + (t >> 8)) >> 8; }
// Lignes venues du programme (DXGI_FORMAT) vers le BGRA premultiplie.
static void convertit(uint32_t *o, const uint8_t *s, int n, uint32_t format, int alpha) {
	for (int i = 0; i < n; i++) {
		uint32_t r, g, b, a;
		if (format == 65) { r = g = b = 0; a = s[i]; }
		else {
			const uint8_t *p = s + 4 * i;
			b = p[0]; g = p[1]; r = p[2]; a = format == 88 || alpha == 3 ? 255 : p[3];
			if (format == 28 || format == 29) { r = p[0]; b = p[2]; }
			if (alpha == 2) { r = mul8(r, a); g = mul8(g, a); b = mul8(b, a); }
		}
		o[i] = a << 24 | r << 16 | g << 8 | b;
	}
}
static void copie_memoire(Image *m, const RectU *r, const uint8_t *src, uint32_t pas) {
	RectU z = r ? *r : (RectU){0, 0, m->w, m->h};
	if (z.r > (uint32_t)m->w) z.r = m->w;
	if (z.b > (uint32_t)m->h) z.b = m->h;
	for (uint32_t y = z.t; y < z.b && z.r > z.l; y++) convertit(m->px + (size_t)y * m->w + z.l, src + (size_t)(y - z.t) * pas, z.r - z.l, 87, m->opaque ? 3 : 1);
}
static WINAPI HR bm_CopyFromMemory(Image *m, const RectU *r, const void *src, uint32_t pas) { if (!src) return E_INVALIDARG; copie_memoire(m, r, src, pas); return S_OK; }
static void copie_image(Image *m, const PointU *d, const uint32_t *src, int sw, int sh, const RectU *r) {
	RectU z = r ? *r : (RectU){0, 0, sw, sh};
	int dx = d ? d->x : 0, dy = d ? d->y : 0;
	for (int y = z.t; y < (int)z.b && y < sh; y++) {
		int oy = dy + y - z.t, n = imin(imin(z.r, sw) - z.l, m->w - dx);
		if (oy >= 0 && oy < m->h && n > 0) memmove(m->px + (size_t)oy * m->w + dx, src + (size_t)y * sw + z.l, n * 4);
	}
}
static WINAPI HR bm_CopyFromBitmap(Image *m, const PointU *d, Image *s, const RectU *r) { if (!s) return E_INVALIDARG; copie_image(m, d, s->px, s->w, s->h, r); return S_OK; }
static WINAPI TailleF *bm_GetSize(Image *m, TailleF *r) { *r = (TailleF){m->w * 96 / m->dpix, m->h * 96 / m->dpiy}; return r; }
static WINAPI TailleU *bm_GetPixelSize(Image *m, TailleU *r) { *r = (TailleU){m->w, m->h}; return r; }
static WINAPI Format *bm_GetPixelFormat(Image *m, Format *r) { *r = (Format){87, m->opaque ? 3 : 1}; return r; }
static WINAPI void bm_GetDpi(Image *m, float *x, float *y) { *x = m->dpix; *y = m->dpiy; }

// --- brosses -------------------------------------------------------------------------------------
typedef struct { Dobj o; Arret *a; int n, mode, gamma; } Arrets;
static void arrets_fin(Dobj *o) { free(((Arrets *)o)->a); }
static WINAPI uint32_t gs_Count(Arrets *a) { return a->n; }
static WINAPI void gs_GetStops(Arrets *a, void *out, uint32_t n) { memcpy(out, a->a, (n < (uint32_t)a->n ? n : (uint32_t)a->n) * sizeof(Arret)); }
static WINAPI int gs_Gamma(Arrets *a) { return a->gamma; }
static WINAPI int gs_Extend(Arrets *a) { return a->mode; }
typedef struct {
	Dobj o;
	int kind;
	float opacite;
	Mx mx;
	Couleur c;
	Pt p0, p1;
	float rx, ry;
	Arrets *arrets;
	Image *image;
	int ex, ey, interp;
} Brosse;
typedef struct { float opacite; Mx mx; } ProprBrosse;
static void brosse_fin(Dobj *o) { Brosse *b = (Brosse *)o; obj_unref(b->arrets); obj_unref(b->image); }
static Brosse *brosse(void *const *vt, uint32_t iid, int kind, const ProprBrosse *p) {
	Brosse *b = dobj_new(sizeof *b, vt, brosse_fin, iid, 0x2cd906a8, 0x2cd90691);
	b->kind = kind;
	b->opacite = p ? p->opacite : 1;
	b->mx = p ? p->mx : mx_un;
	return b;
}
static WINAPI void br_SetOpacity(Brosse *b, float v) { b->opacite = v; }
static WINAPI void br_SetTransform(Brosse *b, const Mx *m) { b->mx = *m; }
static WINAPI float br_GetOpacity(Brosse *b) { return b->opacite; }
static WINAPI void br_GetTransform(Brosse *b, Mx *m) { *m = b->mx; }
static WINAPI void br_SetColor(Brosse *b, const Couleur *c) { b->c = *c; }
static WINAPI Couleur *br_GetColor(Brosse *b, Couleur *r) { *r = b->c; return r; }
static WINAPI void br_SetStart(Brosse *b, Pt p) { b->p0 = p; }
static WINAPI void br_SetEnd(Brosse *b, Pt p) { b->p1 = p; }
static WINAPI Pt *br_GetStart(Brosse *b, Pt *r) { *r = b->p0; return r; }
static WINAPI Pt *br_GetEnd(Brosse *b, Pt *r) { *r = b->p1; return r; }
static WINAPI void br_SetCenter(Brosse *b, Pt p) { b->p0 = p; }
static WINAPI void br_SetOffset(Brosse *b, Pt p) { b->p1 = p; }
static WINAPI void br_SetRadiusX(Brosse *b, float v) { b->rx = v; }
static WINAPI void br_SetRadiusY(Brosse *b, float v) { b->ry = v; }
static WINAPI void br_GetStops(Brosse *b, Arrets **o) { *o = b->arrets; obj_ref(b->arrets); }
static WINAPI void bb_SetExtendX(Brosse *b, int v) { b->ex = v; }
static WINAPI void bb_SetExtendY(Brosse *b, int v) { b->ey = v; }
static WINAPI void bb_SetInterp(Brosse *b, int v) { b->interp = v; }
static WINAPI void bb_SetBitmap(Brosse *b, Image *m) { obj_ref(m); obj_unref(b->image); b->image = m; }
static WINAPI int bb_GetExtendX(Brosse *b) { return b->ex; }
static WINAPI int bb_GetExtendY(Brosse *b) { return b->ey; }
static WINAPI int bb_GetInterp(Brosse *b) { return b->interp; }
static WINAPI void bb_GetBitmap(Brosse *b, Image **o) { *o = b->image; obj_ref(b->image); }
static void surface_source(Image *m);
static Peint peinture(const Brosse *b, const Mx *appareil) {
	Peint p = {.kind = b->kind, .opacite = fminf(fmaxf(b->opacite, 0), 1), .c = {b->c.r, b->c.g, b->c.b, b->c.a}};
	if (!b->kind) return p;
	Mx m = mx_mul(b->mx, *appareil);
	if (!mx_inverse(m, &p.inv)) p.inv = mx_un;
	p.p0 = b->p0; p.p1 = b->p1; p.rx = b->rx; p.ry = b->ry;
	if (b->arrets) { p.arrets = b->arrets->a; p.narrets = b->arrets->n; p.mode = b->arrets->mode; }
	if (b->kind == 3 && b->image) {
		Image *i = b->image;
		surface_source(i);
		p.inv = mx_mul(p.inv, (Mx){i->dpix / 96, 0, 0, i->dpiy / 96, 0, 0});
		p.px = i->px; p.w = i->w; p.h = i->h; p.ex = b->ex; p.ey = b->ey; p.proche = !b->interp; p.opaque = i->opaque;
		p.borne = (RectF){0, 0, i->w, i->h};
	}
	return p;
}

// --- traits et geometries ------------------------------------------------------------------------
typedef struct { uint32_t cap0, cap1, dcap, join; float miter; uint32_t dash; float offset; } ProprTrait;
typedef struct { Dobj o; ProprTrait p; float dash[16]; int n; } StyleTrait;
static Stroke trait(float w, const StyleTrait *s) {
	Stroke t = {.w = w, .miter = 10};
	if (!s) return t;
	t.cap0 = s->p.cap0; t.cap1 = s->p.cap1; t.dcap = s->p.dcap; t.join = s->p.join; t.miter = s->p.miter; t.offset = s->p.offset;
	static const float predef[5][6] = {{0}, {2, 2}, {0, 2}, {2, 2, 0, 2}, {2, 2, 0, 2, 0, 2}};
	static const int np[5] = {0, 2, 2, 4, 6};
	if (s->p.dash >= 1 && s->p.dash <= 4) { t.ndash = np[s->p.dash]; memcpy(t.dash, predef[s->p.dash], t.ndash * 4); }
	else if (s->p.dash == 5 && s->n) { t.ndash = s->n; memcpy(t.dash, s->dash, s->n * 4); }
	return t;
}
static WINAPI int st_GetStartCap(StyleTrait *s) { return s->p.cap0; }
static WINAPI int st_GetEndCap(StyleTrait *s) { return s->p.cap1; }
static WINAPI int st_GetDashCap(StyleTrait *s) { return s->p.dcap; }
static WINAPI float st_GetMiterLimit(StyleTrait *s) { return s->p.miter; }
static WINAPI int st_GetLineJoin(StyleTrait *s) { return s->p.join; }
static WINAPI float st_GetDashOffset(StyleTrait *s) { return s->p.offset; }
static WINAPI int st_GetDashStyle(StyleTrait *s) { return s->p.dash; }
static WINAPI uint32_t st_GetDashesCount(StyleTrait *s) { return s->n; }
typedef struct { Pt c; float rx, ry; } Ellipse;
typedef struct { RectF r; float rx, ry; } RectArrondi;
typedef struct { Dobj o; Path p; RectF r; float rx, ry; Pt c; Mx mx; Dobj *source; bool ouverte, fermee; int figures, segments; } Geo;
static void geo_fin(Dobj *o) { Geo *g = (Geo *)o; path_free(&g->p); obj_unref(g->source); }
static Geo *geo(void *const *vt, uint32_t iid) {
	Geo *g = dobj_new(sizeof *g, vt, geo_fin, iid, 0x2cd906a1, 0x2cd90691);
	g->mx = mx_un;
	return g;
}
static const Mx *mxo(const Mx *m) { return m ? m : &mx_un; }
static WINAPI HR g_GetBounds(Geo *g, const Mx *m, RectF *r) { if (!path_bounds(&g->p, mxo(m), r)) *r = (RectF){INFINITY, INFINITY, -INFINITY, -INFINITY}; return S_OK; }
static void elargi(Geo *g, Path *o, float w, const StyleTrait *s) { Stroke t = trait(w, s); path_stroke(o, &g->p, &t, 4); }
static WINAPI HR g_GetWidenedBounds(Geo *g, float w, StyleTrait *s, const Mx *m, float tol, RectF *r) {
	Path o = {0};
	elargi(g, &o, w, s);
	if (!path_bounds(&o, mxo(m), r)) *r = (RectF){0, 0, 0, 0};
	path_free(&o);
	return S_OK;
}
static WINAPI HR g_StrokeContainsPoint(Geo *g, Pt p, float w, StyleTrait *s, const Mx *m, float tol, BOOL *ok) {
	Path o = {0};
	elargi(g, &o, w, s);
	*ok = path_contains(&o, mxo(m), p.x, p.y, tol);
	path_free(&o);
	return S_OK;
}
static WINAPI HR g_FillContainsPoint(Geo *g, Pt p, const Mx *m, float tol, BOOL *ok) { *ok = path_contains(&g->p, mxo(m), p.x, p.y, tol); return S_OK; }
static WINAPI HR g_ComputeArea(Geo *g, const Mx *m, float tol, float *a) { *a = path_area(&g->p, mxo(m)); return S_OK; }
static WINAPI HR g_ComputeLength(Geo *g, const Mx *m, float tol, float *l) { *l = path_length(&g->p, mxo(m), -1, NULL, NULL); return S_OK; }
static WINAPI HR g_ComputePointAtLength(Geo *g, float at, const Mx *m, float tol, Pt *pos, Pt *tan) { path_length(&g->p, mxo(m), at < 0 ? 0 : at, pos, tan); return S_OK; }
// Rejoue un chemin dans un recepteur (le notre ou celui du programme).
static void vers_recepteur(const Path *p, const Mx *m, void **s) {
	void **vt = *(void ***)s;
	void (WINAPI *mode)(void *, int) = vt[K_ID2D1GeometrySink_SetFillMode];
	void (WINAPI *debut)(void *, Pt, int) = vt[K_ID2D1GeometrySink_BeginFigure];
	void (WINAPI *lignes)(void *, const Pt *, uint32_t) = vt[K_ID2D1GeometrySink_AddLines];
	void (WINAPI *courbes)(void *, const Pt *, uint32_t) = vt[K_ID2D1GeometrySink_AddBeziers];
	void (WINAPI *fin)(void *, int) = vt[K_ID2D1GeometrySink_EndFigure];
	mode(s, p->alterne ? 0 : 1);
	bool ouvert = false;
	for (int i = 0, k = 0; i < p->n; i++) {
		int c = p->cmd[i], np = c == 'C' ? 3 : c != 'Z';
		Pt q[3];
		for (int j = 0; j < np; j++, k++) q[j] = mx_pt(m, p->p[k].x, p->p[k].y);
		if (c == 'M') { if (ouvert) fin(s, 0); debut(s, q[0], 0); ouvert = true; }
		else if (c == 'L') lignes(s, q, 1);
		else if (c == 'C') courbes(s, q, 1);
		else { fin(s, 1); ouvert = false; }
	}
	if (ouvert) fin(s, 0);
}
static WINAPI HR g_Simplify(Geo *g, int option, const Mx *m, float tol, void **s) { vers_recepteur(&g->p, mxo(m), s); return S_OK; }
static WINAPI HR g_Outline(Geo *g, const Mx *m, float tol, void **s) { vers_recepteur(&g->p, mxo(m), s); return S_OK; }
static WINAPI HR g_Widen(Geo *g, float w, StyleTrait *st, const Mx *m, float tol, void **s) {
	Path o = {0};
	elargi(g, &o, w, st);
	vers_recepteur(&o, mxo(m), s);
	path_free(&o);
	return S_OK;
}
static WINAPI void rg_GetRect(Geo *g, RectF *r) { *r = g->r; }
static WINAPI void rr_GetRoundedRect(Geo *g, RectArrondi *r) { *r = (RectArrondi){g->r, g->rx, g->ry}; }
static WINAPI void el_GetEllipse(Geo *g, Ellipse *e) { *e = (Ellipse){g->c, g->rx, g->ry}; }
static WINAPI void tg_GetSource(Geo *g, Dobj **o) { *o = g->source; obj_ref(g->source); }
static WINAPI void tg_GetTransform(Geo *g, Mx *m) { *m = g->mx; }
static WINAPI HR pg_Open(Geo *g, Dobj **out) {
	if (g->ouverte) return (HR)0x88990001; // D2DERR_WRONG_STATE
	g->ouverte = true;
	Geo *s = dobj_new(sizeof *s, vt_ID2D1GeometrySink, geo_fin, 0x2cd9069f, 0x2cd9069e, 0);
	s->source = &g->o; obj_ref(g);
	g->p.alterne = true;
	*out = &s->o;
	return S_OK;
}
static WINAPI HR pg_Stream(Geo *g, void **s) { if (!g->fermee) return (HR)0x88990001; vers_recepteur(&g->p, &mx_un, s); return S_OK; }
static WINAPI HR pg_GetSegmentCount(Geo *g, uint32_t *n) { *n = g->segments; return S_OK; }
static WINAPI HR pg_GetFigureCount(Geo *g, uint32_t *n) { *n = g->figures; return S_OK; }
#define PG ((Geo *)s->source)
static WINAPI void sk_SetFillMode(Geo *s, int m) { PG->p.alterne = m == 0; }
static WINAPI void sk_SetSegmentFlags(Geo *s, int f) {}
static WINAPI void sk_BeginFigure(Geo *s, Pt p, int mode) { path_move(&PG->p, p.x, p.y); PG->figures++; }
static WINAPI void sk_AddLines(Geo *s, const Pt *p, uint32_t n) { for (uint32_t i = 0; i < n; i++) path_line(&PG->p, p[i].x, p[i].y); PG->segments += n; }
static WINAPI void sk_AddBeziers(Geo *s, const Pt *p, uint32_t n) { for (uint32_t i = 0; i < n; i++) path_cubic(&PG->p, p[3 * i], p[3 * i + 1], p[3 * i + 2]); PG->segments += n; }
static WINAPI void sk_EndFigure(Geo *s, int fin) { if (fin == 1) path_close(&PG->p); }
static WINAPI HR sk_Close(Geo *s) { PG->fermee = true; return S_OK; }
static WINAPI void sk_AddLine(Geo *s, Pt p) { path_line(&PG->p, p.x, p.y); PG->segments++; }
static WINAPI void sk_AddBezier(Geo *s, const Pt *p) { path_cubic(&PG->p, p[0], p[1], p[2]); PG->segments++; }
static WINAPI void sk_AddQuad(Geo *s, const Pt *p) { path_quad(&PG->p, p[0], p[1]); PG->segments++; }
static WINAPI void sk_AddQuads(Geo *s, const Pt *p, uint32_t n) { for (uint32_t i = 0; i < n; i++) path_quad(&PG->p, p[2 * i], p[2 * i + 1]); PG->segments += n; }
typedef struct { Pt fin; float rx, ry, rotation; int sens, taille; } Arc;
static WINAPI void sk_AddArc(Geo *s, const Arc *a) { path_arc(&PG->p, a->fin, a->rx, a->ry, a->rotation, a->sens == 1, a->taille == 1); PG->segments++; }

// --- cibles de rendu -----------------------------------------------------------------------------
enum { C_FENETRE, C_DC, C_WIC, C_HORS, C_PERIPH };
typedef struct { uint32_t *px; float opacite; uint8_t *masque; int nclip; } Couche;
typedef struct Cible Cible;
typedef struct { void *const *vt; Cible *c; } Alias; // la cible vue comme ID2D1DeviceContext
struct Cible {
	Dobj o;
	int kind;
	Surf s;
	float dpix, dpiy;
	Mx monde;
	int aa, taa;
	uint64_t tag1, tag2;
	RectF clips[64];
	int nclip;
	Couche couches[16];
	int ncouche;
	HWND hwnd;
	DC *dc;
	WRect dcr;
	bool sans_alpha, dessine;
	Dobj *wic;
	Image *image; // C_HORS, C_PERIPH : la surface est celle de l'image
	Alias alias;
	Dobj *periph;
	int unites, melange;
};
static void cible_fin(Dobj *o) {
	Cible *c = (Cible *)o;
	while (c->ncouche) { Couche *k = &c->couches[--c->ncouche]; free(c->s.px); c->s.px = k->px; free(k->masque); }
	if (c->image) obj_unref(c->image); else free(c->s.px);
	obj_unref(c->wic);
	obj_unref(c->periph);
}
static void redim(Cible *c, int w, int h) {
	w = iclamp(w, 0, 16384); h = iclamp(h, 0, 16384);
	free(c->s.px);
	c->s.w = w; c->s.h = h;
	c->s.px = calloc((size_t)imax(w, 1) * imax(h, 1), 4);
}
typedef struct { uint32_t type; Format f; float dpix, dpiy; uint32_t usage, niveau; } ProprCible;
static Cible *cible(void *const *vt, uint32_t iid, int kind, const ProprCible *p) {
	Cible *c = dobj_new(sizeof *c, vt, cible_fin, iid, 0x2cd90694, 0x2cd90691);
	c->kind = kind;
	c->monde = mx_un;
	c->dpix = p && p->dpix > 0 ? p->dpix : 96;
	c->dpiy = p && p->dpiy > 0 ? p->dpiy : 96;
	c->sans_alpha = p && p->f.alpha == 3;
	extern void *d2d_vt_alias(void);
	c->alias = (Alias){d2d_vt_alias(), c};
	return c;
}
static Mx appareil(const Cible *c) { return c->unites == 1 ? c->monde : mx_mul(c->monde, (Mx){c->dpix / 96, 0, 0, c->dpiy / 96, 0, 0}); }
static float ech(const Mx *m) { float a = hypotf(m->a, m->b), b = hypotf(m->c, m->d); return a > b ? a : b; }
static RectF zone(const Cible *c) { return c->nclip ? c->clips[c->nclip - 1] : (RectF){0, 0, c->s.w, c->s.h}; }
static void remplit(Cible *c, const Path *p, const Brosse *b) {
	if (!b) return;
	Mx m = appareil(c);
	Peint pt = peinture(b, &m);
	raster(&c->s, p, &m, zone(c), &pt, c->aa == 1, 1);
}
static void borde(Cible *c, const Path *p, const Brosse *b, float w, const StyleTrait *st) {
	if (!b || w <= 0) return;
	Mx m = appareil(c);
	Stroke t = trait(w, st);
	Path o = {0};
	path_stroke(&o, p, &t, ech(&m));
	remplit(c, &o, b);
	path_free(&o);
}
#define AVEC_CHEMIN(construit, suite) Path p = {0}; construit; suite; path_free(&p)
static WINAPI void rt_DrawLine(Cible *c, Pt a, Pt b, Brosse *br, float w, StyleTrait *s) { AVEC_CHEMIN((path_move(&p, a.x, a.y), path_line(&p, b.x, b.y)), borde(c, &p, br, w, s)); }
static WINAPI void rt_DrawRectangle(Cible *c, const RectF *r, Brosse *br, float w, StyleTrait *s) { AVEC_CHEMIN(path_rect(&p, *r), borde(c, &p, br, w, s)); }
static WINAPI void rt_FillRectangle(Cible *c, const RectF *r, Brosse *br) { AVEC_CHEMIN(path_rect(&p, *r), remplit(c, &p, br)); }
static WINAPI void rt_DrawRounded(Cible *c, const RectArrondi *r, Brosse *br, float w, StyleTrait *s) { AVEC_CHEMIN(path_round(&p, r->r, r->rx, r->ry), borde(c, &p, br, w, s)); }
static WINAPI void rt_FillRounded(Cible *c, const RectArrondi *r, Brosse *br) { AVEC_CHEMIN(path_round(&p, r->r, r->rx, r->ry), remplit(c, &p, br)); }
static WINAPI void rt_DrawEllipse(Cible *c, const Ellipse *e, Brosse *br, float w, StyleTrait *s) { AVEC_CHEMIN(path_ellipse(&p, e->c.x, e->c.y, e->rx, e->ry), borde(c, &p, br, w, s)); }
static WINAPI void rt_FillEllipse(Cible *c, const Ellipse *e, Brosse *br) { AVEC_CHEMIN(path_ellipse(&p, e->c.x, e->c.y, e->rx, e->ry), remplit(c, &p, br)); }
static WINAPI void rt_DrawGeometry(Cible *c, Geo *g, Brosse *br, float w, StyleTrait *s) { if (g) borde(c, &g->p, br, w, s); }
static WINAPI void rt_FillGeometry(Cible *c, Geo *g, Brosse *br, Brosse *op) { if (g) remplit(c, &g->p, br); }
static WINAPI void rt_DrawBitmap(Cible *c, Image *im, const RectF *dest, float opacite, int interp, const RectF *src) {
	if (!im) return;
	surface_source(im);
	RectF s = src ? *src : (RectF){0, 0, im->w * 96 / im->dpix, im->h * 96 / im->dpiy};
	RectF d = dest ? *dest : (RectF){0, 0, s.r - s.l, s.b - s.t};
	if (d.r <= d.l || d.b <= d.t || s.r <= s.l || s.b <= s.t) return;
	float kx = im->dpix / 96, ky = im->dpiy / 96;
	s = (RectF){s.l * kx, s.t * ky, s.r * kx, s.b * ky};
	Mx m = appareil(c), inv;
	if (!mx_inverse(m, &inv)) return;
	Mx vers = {(s.r - s.l) / (d.r - d.l), 0, 0, (s.b - s.t) / (d.b - d.t), 0, 0};
	vers.e = s.l - d.l * vers.a; vers.f = s.t - d.t * vers.d;
	Peint pt = {.kind = 3, .opacite = fminf(fmaxf(opacite, 0), 1), .inv = mx_mul(inv, vers), .px = im->px, .w = im->w, .h = im->h,
		.proche = !interp, .opaque = im->opaque, .borne = s};
	AVEC_CHEMIN(path_rect(&p, d), raster(&c->s, &p, &m, zone(c), &pt, c->aa == 1, 1));
}
// Glyphes en une fois par brosse ; la ligne de base tombe sur un point entier quand rien n'est tourne.
static void glyphes(Cible *c, const Glyphe *g, int n, float ox, float oy, const Brosse *br) {
	Mx m = appareil(c);
	bool droit = fabsf(m.b) < 1e-5f && fabsf(m.c) < 1e-5f && m.d > 0;
	Path tout = {0}, un = {0};
	const Brosse *courante = NULL;
	float droite = -1e30f; // bord droit, en points d'ecran, de ce qui attend d'etre rendu
	for (int i = 0; i <= n; i++) {
		const Brosse *b = i < n ? (g[i].effet && ((Dobj *)g[i].effet)->iid[1] == 0x2cd906a8 ? g[i].effet : br) : NULL;
#define REND do { if (tout.n && courante) { Peint pt = peinture(courante, &m); raster(&c->s, &tout, &m, zone(c), &pt, c->taa == 3, 0.83f); } tout.n = tout.np = 0; droite = -1e30f; } while (0)
		if (i == n || b != courante || tout.np > 8000) {
			REND;
			courante = b;
		}
		if (i == n) break;
		float x = ox + g[i].x, y = oy + g[i].y;
		if (droit) y = (floorf(y * m.d + m.f + 0.5f) - m.f) / m.d;
		Mx mg;
		un.n = un.np = 0;
		glyphe_path(g[i].face, g[i].gi, &un, &mg, g[i].size, g[i].italic, x, y);
		// FreeType redecoupe tout le trace a chaque bande trop pleine : une longue ligne se rend bien plus vite par paquets.
		// On ne coupe qu'entre deux glyphes qui ne touchent aucune colonne commune, l'image est donc la meme.
		if (droit && m.a > 0 && un.np) {
			float min = 1e30f, max = -1e30f;
			for (int k = 0; k < un.np; k++) { Pt q = mx_pt(&mg, un.p[k].x, un.p[k].y); float e = q.x * m.a + m.e; min = e < min ? e : min; max = e > max ? e : max; }
			if (tout.np > 60 && floorf(min) > ceilf(droite)) REND;
			droite = max > droite ? max : droite;
		}
		path_add(&tout, &un, &mg);
	}
	path_free(&tout); path_free(&un);
}
static void pousse_zone(Cible *c, RectF r) {
	RectF z = rect_inter(zone(c), r);
	if (c->nclip < 64) c->clips[c->nclip++] = z;
}
static RectF en_appareil(const Cible *c, const RectF *r) {
	Mx m = appareil(c);
	RectF o;
	Path p = {0};
	path_rect(&p, *r);
	if (!path_bounds(&p, &m, &o)) o = (RectF){0, 0, 0, 0};
	path_free(&p);
	return o;
}
static void mise_en_texte(Cible *c, Layout *l, float ox, float oy, Brosse *br, int options) {
	const Glyphe *g;
	const Trait *t;
	int ng, nt;
	RectF boite;
	layout_glyphes(l, &g, &ng, &t, &nt, &boite);
	if (options & 2) { RectF r = {ox + boite.l, oy + boite.t, ox + boite.r, oy + boite.b}; pousse_zone(c, en_appareil(c, &r)); }
	glyphes(c, g, ng, ox, oy, br);
	for (int i = 0; i < nt; i++) {
		RectF r = {ox + t[i].x, oy + t[i].y, ox + t[i].x + t[i].w, oy + t[i].y + t[i].h};
		AVEC_CHEMIN(path_rect(&p, r), remplit(c, &p, t[i].effet && ((Dobj *)t[i].effet)->iid[1] == 0x2cd906a8 ? t[i].effet : br));
	}
	if (options & 2 && c->nclip) c->nclip--;
}
static WINAPI void rt_DrawText(Cible *c, const wchar16 *s, uint32_t n, void *format, const RectF *r, Brosse *br, int options, int mesure) {
	Layout *l = layout_cree(s, n, format, fmaxf(r->r - r->l, 0), fmaxf(r->b - r->t, 0));
	if (!l) return;
	mise_en_texte(c, l, r->l, r->t, br, options);
	obj_unref(l);
}
static WINAPI void rt_DrawTextLayout(Cible *c, Pt o, Layout *l, Brosse *br, int options) { if (l) mise_en_texte(c, l, o.x, o.y, br, options); }
typedef struct { float av, dy; } Decalage;
typedef struct { void *face; float corps; uint32_t n; const uint16_t *g; const float *av; const Decalage *dec; BOOL couche; uint32_t bidi; } Suite;
static WINAPI void rt_DrawGlyphRun(Cible *c, Pt o, const Suite *s, Brosse *br, int mesure) {
	int face;
	bool it;
	if (!s || !face_de(s->face, &face, &it) || s->n > 100000) return;
	Glyphe *g = malloc((s->n + 1) * sizeof *g);
	float x = 0;
	for (uint32_t i = 0; i < s->n; i++) {
		g[i] = (Glyphe){face, s->g[i], x + (s->dec ? s->dec[i].av : 0), s->dec ? -s->dec[i].dy : 0, s->corps, it, NULL, 0};
		x += s->av ? s->av[i] : glyphe_chasse(face, s->g[i]) * s->corps;
	}
	glyphes(c, g, s->n, o.x, o.y, br);
	free(g);
}

static WINAPI void rt_SetTransform(Cible *c, const Mx *m) { c->monde = *m; }
static WINAPI void rt_GetTransform(Cible *c, Mx *m) { *m = c->monde; }
static WINAPI void rt_SetAA(Cible *c, int v) { c->aa = v; }
static WINAPI int rt_GetAA(Cible *c) { return c->aa; }
static WINAPI void rt_SetTAA(Cible *c, int v) { c->taa = v; }
static WINAPI int rt_GetTAA(Cible *c) { return c->taa; }
static WINAPI void rt_SetParams(Cible *c, void *p) {}
static WINAPI void rt_GetParams(Cible *c, void **p) { *p = NULL; }
static WINAPI void rt_SetTags(Cible *c, uint64_t a, uint64_t b) { c->tag1 = a; c->tag2 = b; }
static WINAPI void rt_GetTags(Cible *c, uint64_t *a, uint64_t *b) { if (a) *a = c->tag1; if (b) *b = c->tag2; }
typedef struct { RectF bornes; Geo *masque; int aa; Mx mx; float opacite; Brosse *brosse; int options; } ProprCouche;
static WINAPI void rt_PushLayer(Cible *c, const ProprCouche *p, void *couche) {
	if (c->ncouche >= 16 || !p) return;
	Couche *k = &c->couches[c->ncouche++];
	*k = (Couche){c->s.px, p->opacite, NULL, c->nclip};
	c->s.px = calloc((size_t)imax(c->s.w, 1) * imax(c->s.h, 1), 4);
	if (p->bornes.r - p->bornes.l < 1e30f) pousse_zone(c, en_appareil(c, &p->bornes));
	else pousse_zone(c, zone(c));
	if (p->masque) {
		k->masque = calloc((size_t)imax(c->s.w, 1) * imax(c->s.h, 1), 1);
		Surf s = {NULL, k->masque, c->s.w, c->s.h};
		Mx m = mx_mul(p->mx, appareil(c));
		raster(&s, &p->masque->p, &m, zone(c), NULL, p->aa == 1, 1);
	}
}
static WINAPI void rt_PopLayer(Cible *c) {
	if (!c->ncouche) return;
	Couche *k = &c->couches[--c->ncouche];
	RectF z = zone(c);
	uint32_t *haut = c->s.px;
	c->s.px = k->px;
	uint32_t op = (uint32_t)(fminf(fmaxf(k->opacite, 0), 1) * 255 + 0.5f);
	for (int y = imax((int)z.t, 0); y < imin((int)ceilf(z.b), c->s.h); y++)
		for (int x = imax((int)z.l, 0); x < imin((int)ceilf(z.r), c->s.w); x++) {
			size_t i = (size_t)y * c->s.w + x;
			uint32_t s = haut[i], m = k->masque ? mul8(k->masque[i], op) : op, d = c->s.px[i], r = 0;
			if (!s || !m) continue;
			uint32_t a = mul8(s >> 24, m);
			for (int b = 0; b < 32; b += 8) r |= (mul8(s >> b & 255, m) + mul8(d >> b & 255, 255 - a)) << b;
			c->s.px[i] = r;
		}
	free(haut);
	free(k->masque);
	c->nclip = k->nclip;
}
typedef struct { Dobj o; int aa, taa; uint64_t t1, t2; Mx mx; } Etat;
static WINAPI void rt_Save(Cible *c, Etat *e) { e->aa = c->aa; e->taa = c->taa; e->t1 = c->tag1; e->t2 = c->tag2; e->mx = c->monde; }
static WINAPI void rt_Restore(Cible *c, Etat *e) { c->aa = e->aa; c->taa = e->taa; c->tag1 = e->t1; c->tag2 = e->t2; c->monde = e->mx; }
typedef struct { int aa, taa; uint64_t t1, t2; Mx mx; } DescEtat;
static WINAPI void sb_Get(Etat *e, DescEtat *d) { *d = (DescEtat){e->aa, e->taa, e->t1, e->t2, e->mx}; }
static WINAPI void sb_Set(Etat *e, const DescEtat *d) { e->aa = d->aa; e->taa = d->taa; e->t1 = d->t1; e->t2 = d->t2; e->mx = d->mx; }
static WINAPI void rt_PushClip(Cible *c, const RectF *r, int aa) { pousse_zone(c, en_appareil(c, r)); }
static WINAPI void rt_PopClip(Cible *c) { if (c->nclip) c->nclip--; }
__attribute__((optimize("O3"))) static void aplat(uint32_t *restrict o, uint32_t p, int n) { for (int i = 0; i < n; i++) o[i] = p; }
// Copie de points, avec un alpha force (0xff000000) ou non (0).
__attribute__((optimize("O3"))) static void recopie(uint32_t *restrict o, const uint32_t *restrict s, int n, uint32_t force) { for (int i = 0; i < n; i++) o[i] = s[i] | force; }
static WINAPI void rt_Clear(Cible *c, const Couleur *col) {
	Couleur k = col ? *col : (Couleur){0, 0, 0, 0};
	if (c->sans_alpha) k.a = 1;
	float a = fminf(fmaxf(k.a, 0), 1);
	#define Q(v) ((uint32_t)(fminf(fmaxf(v, 0), 1) * a * 255 + 0.5f))
	uint32_t p = (uint32_t)(a * 255 + 0.5f) << 24 | Q(k.r) << 16 | Q(k.g) << 8 | Q(k.b);
	RectF z = zone(c);
	int x0 = imax((int)(z.l + 0.5f), 0), x1 = imin((int)(z.r + 0.5f), c->s.w);
	for (int y = imax((int)(z.t + 0.5f), 0), y1 = imin((int)(z.b + 0.5f), c->s.h); y < y1 && x1 > x0; y++) aplat(c->s.px + (size_t)y * c->s.w + x0, p, x1 - x0);
}

// IWICBitmap du programme (ou le notre) : 3 GetSize, 4 GetPixelFormat, 7 CopyPixels, 8 Lock ; verrou : 4 GetStride, 5 GetDataPointer.
#define VM(o, i) ((*(void ***)(o))[i])
static void wic_echange(Cible *c, bool lire) {
	void *verrou = NULL;
	if (((HR (WINAPI *)(void *, const void *, uint32_t, void **))VM(c->wic, 8))(c->wic, NULL, lire ? 1 : 2, &verrou) || !verrou) return;
	uint32_t pas = 0, n = 0;
	uint8_t *p = NULL;
	((HR (WINAPI *)(void *, uint32_t *))VM(verrou, 4))(verrou, &pas);
	((HR (WINAPI *)(void *, uint32_t *, uint8_t **))VM(verrou, 5))(verrou, &n, &p);
	for (int y = 0; p && y < c->s.h; y++) {
		if (lire) memcpy(c->s.px + (size_t)y * c->s.w, p + (size_t)y * pas, c->s.w * 4);
		else memcpy(p + (size_t)y * pas, c->s.px + (size_t)y * c->s.w, c->s.w * 4);
	}
	((uint32_t (WINAPI *)(void *))VM(verrou, 2))(verrou);
}
// Le DC lie : ses points deviennent le fond de la cible, puis la recoivent.
static void dc_echange(Cible *c, bool lire) {
	DC *d = c->dc;
	if (!d || !d->px) return;
	if (lire) dc_debut(d);
	int x0 = c->dcr.left + d->ox - d->worg.x, y0 = c->dcr.top + d->oy - d->worg.y;
	Rect vu = intersect(rect(x0, y0, c->s.w, c->s.h), intersect(d->clip, rect(0, 0, d->w, d->h)));
	for (int yy = vu.y; yy < vu.y + vu.h && vu.w > 0; yy++) {
		uint32_t *o = d->px + (size_t)yy * d->w + vu.x, *s = c->s.px + (size_t)(yy - y0) * c->s.w + vu.x - x0;
		if (lire) recopie(s, o, vu.w, c->sans_alpha ? 0xff000000 : 0);
		else recopie(o, s, vu.w, 0);
	}
	if (!lire) dc_fin(d);
}
// La fenetre : copie de l'image (etiree si sa taille n'a pas suivi, comme Windows).
static void montre(Cible *c) {
	Win *w = win_of(c->hwnd);
	if (!w || !c->s.w || !c->s.h) return;
	int cw, ch;
	win_client(w, &cw, &ch);
	DC *d = w_GetDC(c->hwnd);
	if (!d) return;
	Rect vu = intersect(rect(d->ox, d->oy, cw, ch), intersect(d->clip, rect(0, 0, d->w, d->h)));
	for (int yy = vu.y; d->px && yy < vu.y + vu.h && vu.w > 0; yy++) {
		int y = yy - d->oy, x = vu.x - d->ox;
		const uint32_t *s = c->s.px + (size_t)(ch == c->s.h ? y : (int64_t)y * c->s.h / ch) * c->s.w;
		uint32_t *o = d->px + (size_t)yy * d->w + vu.x;
		if (cw == c->s.w) recopie(o, s + x, vu.w, 0xff000000);
		else for (int i = 0; i < vu.w; i++) o[i] = s[(int64_t)(x + i) * c->s.w / cw] | 0xff000000;
	}
	w_ReleaseDC(c->hwnd, d);
	if (teb()->tid == top_of(w)->tid) present_all(); else ecran_wake();
}
static void surface_lit(Image *m);
static void surface_ecrit(Image *m);
static WINAPI void rt_BeginDraw(Cible *c) {
	c->nclip = 0;
	c->dessine = true;
	if (c->kind == C_PERIPH) surface_lit(c->image);
	if (c->kind == C_DC) dc_echange(c, true);
	if (c->kind == C_WIC) wic_echange(c, true);
}
static HR vide(Cible *c, uint64_t *t1, uint64_t *t2) {
	if (t1) *t1 = 0;
	if (t2) *t2 = 0;
	while (c->ncouche) rt_PopLayer(c);
	if (c->sans_alpha) for (size_t i = 0, n = (size_t)c->s.w * c->s.h; i < n; i++) c->s.px[i] |= 0xff000000;
	if (c->kind == C_FENETRE) montre(c);
	if (c->kind == C_DC) dc_echange(c, false);
	if (c->kind == C_WIC) wic_echange(c, false);
	if (c->kind == C_PERIPH) surface_ecrit(c->image);
	return S_OK;
}
static WINAPI HR rt_Flush(Cible *c, uint64_t *t1, uint64_t *t2) { if (t1) *t1 = 0; if (t2) *t2 = 0; return S_OK; }
static WINAPI HR rt_EndDraw(Cible *c, uint64_t *t1, uint64_t *t2) {
	if (!c->dessine) return (HR)0x88990001;
	c->dessine = false;
	return vide(c, t1, t2);
}
static WINAPI Format *rt_GetPixelFormat(Cible *c, Format *f) { *f = (Format){87, c->sans_alpha ? 3 : 1}; return f; }
static WINAPI void rt_SetDpi(Cible *c, float x, float y) { c->dpix = x > 0 ? x : 96; c->dpiy = y > 0 ? y : 96; }
static WINAPI void rt_GetDpi(Cible *c, float *x, float *y) { *x = c->dpix; *y = c->dpiy; }
static WINAPI TailleF *rt_GetSize(Cible *c, TailleF *r) { *r = (TailleF){c->s.w * 96 / c->dpix, c->s.h * 96 / c->dpiy}; return r; }
static WINAPI TailleU *rt_GetPixelSize(Cible *c, TailleU *r) { *r = (TailleU){c->s.w, c->s.h}; return r; }
static WINAPI uint32_t rt_GetMax(Cible *c) { return 16384; }
static WINAPI BOOL rt_IsSupported(Cible *c, const ProprCible *p) { return 1; }
static WINAPI int hw_CheckWindowState(Cible *c) { Win *w = win_of(c->hwnd); return w && win_shown(w) ? 0 : 1; }
static WINAPI HR hw_Resize(Cible *c, const TailleU *t) { if (!t) return E_INVALIDARG; redim(c, t->w, t->h); return S_OK; }
static WINAPI HWND hw_GetHwnd(Cible *c) { return c->hwnd; }
static WINAPI HR dc_BindDC(Cible *c, DC *d, const WRect *r) {
	if (!d || !r) return E_INVALIDARG;
	c->dc = d; c->dcr = *r;
	redim(c, r->right - r->left, r->bottom - r->top);
	return S_OK;
}
static WINAPI HR bt_GetBitmap(Cible *c, Image **out) { *out = c->image; obj_ref(c->image); return S_OK; }

static WINAPI HR rt_CreateBitmap(Cible *c, TailleU t, const void *src, uint32_t pas, const void *propr, Image **out) {
	const struct { Format f; float dpix, dpiy; } *p = propr;
	Image *m = image_cree(t.w, t.h, p && p->dpix > 0 ? p->dpix : c->dpix, p && p->dpiy > 0 ? p->dpiy : c->dpiy, p && p->f.alpha == 3);
	if (!m) return E_INVALIDARG;
	uint32_t f = p && p->f.format ? p->f.format : 87;
	if (src) for (uint32_t y = 0; y < t.h; y++) convertit(m->px + (size_t)y * t.w, (const uint8_t *)src + (size_t)y * pas, t.w, f, m->opaque ? 3 : 1);
	*out = m;
	return S_OK;
}
static WINAPI HR rt_CreateBitmapFromWic(Cible *c, void *src, const void *propr, Image **out) {
	const struct { Format f; float dpix, dpiy; } *p = propr;
	uint32_t w = 0, h = 0;
	Guid fmt;
	if (!src) return E_INVALIDARG;
	HR r = ((HR (WINAPI *)(void *, uint32_t *, uint32_t *))VM(src, 3))(src, &w, &h);
	if (!r) r = ((HR (WINAPI *)(void *, Guid *))VM(src, 4))(src, &fmt);
	if (r) return r;
	Image *m = image_cree(w, h, p && p->dpix > 0 ? p->dpix : 96, p && p->dpiy > 0 ? p->dpiy : 96, p && p->f.alpha == 3);
	if (!m) return E_INVALIDARG;
	r = ((HR (WINAPI *)(void *, const void *, uint32_t, uint32_t, void *))VM(src, 7))(src, NULL, w * 4, w * h * 4, m->px);
	if (r) { obj_unref(m); return r; }
	// 32bppBGR, BGRA, PBGRA, RGBA, PRGBA : le premier mot du GUID, ou le dernier octet pour la famille BGR
	bool rgb = fmt.a == 0xf5c7ad2d || fmt.a == 0x3cc4a650, droit = fmt.a == 0xf5c7ad2d || (fmt.a == 0x6fddc324 && fmt.d[7] == 0x0f);
	bool sans = fmt.a == 0x6fddc324 && fmt.d[7] == 0x0e;
	for (size_t i = 0, n = (size_t)w * h; i < n; i++) {
		uint32_t v = m->px[i];
		if (rgb) v = (v & 0xff00ff00) | (v >> 16 & 255) | (v & 255) << 16;
		if (sans || m->opaque) v |= 0xff000000;
		else if (droit) { uint32_t a = v >> 24; v = a << 24 | mul8(v >> 16 & 255, a) << 16 | mul8(v >> 8 & 255, a) << 8 | mul8(v & 255, a); }
		m->px[i] = v;
	}
	*out = m;
	return S_OK;
}
typedef struct { uint32_t ex, ey, interp; } ProprImage;
static WINAPI HR rt_CreateBitmapBrush(Cible *c, Image *m, const ProprImage *pi, const ProprBrosse *pb, Brosse **out) {
	Brosse *b = brosse(vt_ID2D1BitmapBrush1, 0x2cd906aa, 3, pb);
	b->ex = pi ? pi->ex : 0; b->ey = pi ? pi->ey : 0; b->interp = pi ? pi->interp : 1;
	bb_SetBitmap(b, m);
	*out = b;
	return S_OK;
}
static WINAPI HR rt_CreateSolidColorBrush(Cible *c, const Couleur *col, const ProprBrosse *p, Brosse **out) {
	if (!col || !out) return E_INVALIDARG;
	Brosse *b = brosse(vt_ID2D1SolidColorBrush, 0x2cd906a9, 0, p);
	b->c = *col;
	*out = b;
	return S_OK;
}
static WINAPI HR rt_CreateStops(Cible *c, const Arret *s, uint32_t n, int gamma, int mode, Arrets **out) {
	if (!s || !n || n > 4096) return E_INVALIDARG;
	Arrets *a = dobj_new(sizeof *a, vt_ID2D1GradientStopCollection1, arrets_fin, 0x2cd906a7, 0x2cd90691, 0);
	a->a = malloc(n * sizeof *a->a);
	a->n = n; a->mode = mode; a->gamma = gamma;
	for (uint32_t i = 0; i < n; i++) { // tri par position, stable
		int k = i;
		while (k && a->a[k - 1].pos > s[i].pos) { a->a[k] = a->a[k - 1]; k--; }
		a->a[k] = s[i];
	}
	*out = a;
	return S_OK;
}
static WINAPI HR rt_CreateLinear(Cible *c, const Pt *p, const ProprBrosse *pb, Arrets *a, Brosse **out) {
	if (!p || !a) return E_INVALIDARG;
	Brosse *b = brosse(vt_ID2D1LinearGradientBrush, 0x2cd906ab, 1, pb);
	b->p0 = p[0]; b->p1 = p[1]; b->arrets = a; obj_ref(a);
	*out = b;
	return S_OK;
}
static WINAPI HR rt_CreateRadial(Cible *c, const float *p, const ProprBrosse *pb, Arrets *a, Brosse **out) {
	if (!p || !a) return E_INVALIDARG;
	Brosse *b = brosse(vt_ID2D1RadialGradientBrush, 0x2cd906ac, 2, pb);
	b->p0 = (Pt){p[0], p[1]}; b->p1 = (Pt){p[2], p[3]}; b->rx = p[4]; b->ry = p[5]; b->arrets = a; obj_ref(a);
	*out = b;
	return S_OK;
}
static WINAPI HR rt_CreateCompatible(Cible *c, const TailleF *taille, const TailleU *points, const Format *f, int options, Cible **out) {
	float w = taille ? taille->w : c->s.w * 96 / c->dpix, h = taille ? taille->h : c->s.h * 96 / c->dpiy;
	int pw = points ? (int)points->w : (int)ceilf(w * c->dpix / 96), ph = points ? (int)points->h : (int)ceilf(h * c->dpiy / 96);
	ProprCible p = {.dpix = points && w > 0 ? pw * 96 / w : c->dpix, .dpiy = points && h > 0 ? ph * 96 / h : c->dpiy};
	Cible *n = cible(vt_ID2D1BitmapRenderTarget, 0x2cd90695, C_HORS, &p);
	n->image = image_cree(pw, ph, n->dpix, n->dpiy, f && f->alpha == 3);
	if (!n->image) { obj_unref(n); return E_INVALIDARG; }
	n->sans_alpha = n->image->opaque;
	n->s = (Surf){n->image->px, NULL, pw, ph};
	*out = n;
	return S_OK;
}
static WINAPI HR rt_CreateLayer(Cible *c, const TailleF *t, Dobj **out) { *out = dobj_new(sizeof(Dobj), vt_ID2D1Layer, NULL, 0x2cd9069b, 0x2cd90691, 0); return S_OK; }
static WINAPI HR bm_CopyFromTarget(Image *m, const PointU *d, Cible *c, const RectU *r) { copie_image(m, d, c->s.px, c->s.w, c->s.h, r); return S_OK; }

// --- fabrique ------------------------------------------------------------------------------------
static WINAPI HR f_Reload(Dobj *f) { return S_OK; }
static WINAPI void f_GetDesktopDpi(Dobj *f, float *x, float *y) { *x = 96; *y = 96; }
static WINAPI HR f_CreateRectangle(Dobj *f, const RectF *r, Geo **out) {
	Geo *g = geo(vt_ID2D1RectangleGeometry, 0x2cd906a2);
	g->r = *r;
	path_rect(&g->p, *r);
	*out = g;
	return S_OK;
}
static WINAPI HR f_CreateRounded(Dobj *f, const RectArrondi *r, Geo **out) {
	Geo *g = geo(vt_ID2D1RoundedRectangleGeometry, 0x2cd906a3);
	g->r = r->r; g->rx = r->rx; g->ry = r->ry;
	path_round(&g->p, r->r, r->rx, r->ry);
	*out = g;
	return S_OK;
}
static WINAPI HR f_CreateEllipse(Dobj *f, const Ellipse *e, Geo **out) {
	Geo *g = geo(vt_ID2D1EllipseGeometry, 0x2cd906a4);
	g->c = e->c; g->rx = e->rx; g->ry = e->ry;
	path_ellipse(&g->p, e->c.x, e->c.y, e->rx, e->ry);
	*out = g;
	return S_OK;
}
static WINAPI HR f_CreateGroup(Dobj *f, int mode, Geo **s, uint32_t n, Geo **out) {
	Geo *g = geo(vt_ID2D1GeometryGroup, 0x2cd906a6);
	for (uint32_t i = 0; i < n; i++) path_add(&g->p, &s[i]->p, NULL);
	g->p.alterne = mode == 0;
	*out = g;
	return S_OK;
}
static WINAPI HR f_CreateTransformed(Dobj *f, Geo *s, const Mx *m, Geo **out) {
	if (!s || !m) return E_INVALIDARG;
	Geo *g = geo(vt_ID2D1TransformedGeometry, 0x2cd906bb);
	g->mx = *m; g->source = &s->o; obj_ref(s);
	path_add(&g->p, &s->p, m);
	g->p.alterne = s->p.alterne;
	*out = g;
	return S_OK;
}
static WINAPI HR f_CreatePath(Dobj *f, Geo **out) { *out = geo(vt_ID2D1PathGeometry, 0x2cd906a5); return S_OK; }
static WINAPI HR f_CreateStrokeStyle(Dobj *f, const ProprTrait *p, const float *dash, uint32_t n, StyleTrait **out) {
	if (!p) return E_INVALIDARG;
	StyleTrait *s = dobj_new(sizeof *s, vt_ID2D1StrokeStyle, NULL, 0x2cd9069d, 0x2cd90691, 0);
	s->p = *p;
	s->n = dash ? imin(n, 16) : 0;
	for (int i = 0; i < s->n; i++) s->dash[i] = dash[i];
	*out = s;
	return S_OK;
}
static WINAPI HR f_CreateState(Dobj *f, const DescEtat *d, void *params, Etat **out) {
	Etat *e = dobj_new(sizeof *e, vt_ID2D1DrawingStateBlock, NULL, 0x28506e39, 0x2cd90691, 0);
	e->mx = mx_un;
	if (d) sb_Set(e, d);
	*out = e;
	return S_OK;
}
typedef struct { HWND hwnd; TailleU t; uint32_t options; } ProprFenetre;
static WINAPI HR f_CreateHwndTarget(Dobj *f, const ProprCible *p, const ProprFenetre *h, Cible **out) {
	Win *w = h ? win_of(h->hwnd) : NULL;
	if (!w || !out) return E_INVALIDARG;
	Cible *c = cible(vt_ID2D1HwndRenderTarget, 0x2cd90698, C_FENETRE, p);
	c->sans_alpha = true;
	c->hwnd = h->hwnd;
	int cw, ch;
	win_client(w, &cw, &ch);
	redim(c, h->t.w ? (int)h->t.w : cw, h->t.h ? (int)h->t.h : ch);
	*out = c;
	return S_OK;
}
static WINAPI HR f_CreateDCTarget(Dobj *f, const ProprCible *p, Cible **out) {
	Cible *c = cible(vt_ID2D1DCRenderTarget, 0x1c51bc64, C_DC, p);
	redim(c, 0, 0);
	*out = c;
	return S_OK;
}
static WINAPI HR f_CreateWicTarget(Dobj *f, void *wic, const ProprCible *p, Cible **out) {
	if (!wic) return E_INVALIDARG;
	uint32_t w = 0, h = 0;
	((HR (WINAPI *)(void *, uint32_t *, uint32_t *))VM(wic, 3))(wic, &w, &h);
	Cible *c = cible(vt_ID2D1BitmapRenderTarget, 0x2cd90694, C_WIC, p);
	c->wic = wic;
	((uint32_t (WINAPI *)(void *))VM(wic, 1))(wic);
	redim(c, w, h);
	*out = c;
	return S_OK;
}

static void d2d_demarre(void);
#include "d2d11.h"
void *d2d_vt_alias(void) { return vt_alias; }

static void tables(void) {
	#define D(i, m, f) METHODE(i, m, f)
	COM(ID2D1Factory1); COM(ID2D1HwndRenderTarget); COM(ID2D1DCRenderTarget); COM(ID2D1BitmapRenderTarget); COM(ID2D1Bitmap1); COM(ID2D1SolidColorBrush);
	COM(ID2D1LinearGradientBrush); COM(ID2D1RadialGradientBrush); COM(ID2D1BitmapBrush1); COM(ID2D1GradientStopCollection1); COM(ID2D1StrokeStyle);
	COM(ID2D1RectangleGeometry); COM(ID2D1RoundedRectangleGeometry); COM(ID2D1EllipseGeometry); COM(ID2D1PathGeometry); COM(ID2D1TransformedGeometry);
	COM(ID2D1GeometryGroup); COM(ID2D1GeometrySink); COM(ID2D1Layer); COM(ID2D1DrawingStateBlock);
	#define F(m, f) D(ID2D1Factory1, m, f)
	F(ReloadSystemMetrics, f_Reload); F(GetDesktopDpi, f_GetDesktopDpi); F(CreateRectangleGeometry, f_CreateRectangle); F(CreateRoundedRectangleGeometry, f_CreateRounded);
	F(CreateEllipseGeometry, f_CreateEllipse); F(CreateGeometryGroup, f_CreateGroup); F(CreateTransformedGeometry, f_CreateTransformed); F(CreatePathGeometry, f_CreatePath);
	F(CreatePathGeometry_, f_CreatePath); F(CreateStrokeStyle, f_CreateStrokeStyle); F(CreateStrokeStyle_, f_CreateStrokeStyle); F(CreateDrawingStateBlock, f_CreateState);
	F(CreateDrawingStateBlock_, f_CreateState); F(CreateHwndRenderTarget, f_CreateHwndTarget); F(CreateDCRenderTarget, f_CreateDCTarget); F(CreateWicBitmapRenderTarget, f_CreateWicTarget);
	#define RT(m, f) D(ID2D1HwndRenderTarget, m, f); D(ID2D1DCRenderTarget, m, f); D(ID2D1BitmapRenderTarget, m, f)
	RT(GetFactory, get_factory); RT(CreateBitmap, rt_CreateBitmap); RT(CreateBitmapFromWicBitmap, rt_CreateBitmapFromWic); RT(CreateBitmapBrush, rt_CreateBitmapBrush);
	RT(CreateSolidColorBrush, rt_CreateSolidColorBrush); RT(CreateGradientStopCollection, rt_CreateStops); RT(CreateLinearGradientBrush, rt_CreateLinear);
	RT(CreateRadialGradientBrush, rt_CreateRadial); RT(CreateCompatibleRenderTarget, rt_CreateCompatible); RT(CreateLayer, rt_CreateLayer);
	RT(DrawLine, rt_DrawLine); RT(DrawRectangle, rt_DrawRectangle); RT(FillRectangle, rt_FillRectangle); RT(DrawRoundedRectangle, rt_DrawRounded);
	RT(FillRoundedRectangle, rt_FillRounded); RT(DrawEllipse, rt_DrawEllipse); RT(FillEllipse, rt_FillEllipse); RT(DrawGeometry, rt_DrawGeometry);
	RT(FillGeometry, rt_FillGeometry); RT(DrawBitmap, rt_DrawBitmap); RT(FillOpacityMask, rt_FillOpacityMask); RT(DrawText, rt_DrawText); RT(DrawTextLayout, rt_DrawTextLayout); RT(DrawGlyphRun, rt_DrawGlyphRun);
	RT(SetTransform, rt_SetTransform); RT(GetTransform, rt_GetTransform); RT(SetAntialiasMode, rt_SetAA); RT(GetAntialiasMode, rt_GetAA);
	RT(SetTextAntialiasMode, rt_SetTAA); RT(GetTextAntialiasMode, rt_GetTAA); RT(SetTextRenderingParams, rt_SetParams); RT(GetTextRenderingParams, rt_GetParams);
	RT(SetTags, rt_SetTags); RT(GetTags, rt_GetTags); RT(PushLayer, rt_PushLayer); RT(PopLayer, rt_PopLayer); RT(Flush, rt_Flush);
	RT(SaveDrawingState, rt_Save); RT(RestoreDrawingState, rt_Restore); RT(PushAxisAlignedClip, rt_PushClip); RT(PopAxisAlignedClip, rt_PopClip);
	RT(Clear, rt_Clear); RT(BeginDraw, rt_BeginDraw); RT(EndDraw, rt_EndDraw); RT(GetPixelFormat, rt_GetPixelFormat); RT(SetDpi, rt_SetDpi); RT(GetDpi, rt_GetDpi);
	RT(GetSize, rt_GetSize); RT(GetPixelSize, rt_GetPixelSize); RT(GetMaximumBitmapSize, rt_GetMax); RT(IsSupported, rt_IsSupported);
	D(ID2D1HwndRenderTarget, CheckWindowState, hw_CheckWindowState); D(ID2D1HwndRenderTarget, Resize, hw_Resize); D(ID2D1HwndRenderTarget, GetHwnd, hw_GetHwnd);
	D(ID2D1DCRenderTarget, BindDC, dc_BindDC); D(ID2D1BitmapRenderTarget, GetBitmap, bt_GetBitmap);
	#define B(m, f) D(ID2D1Bitmap1, m, f)
	B(GetFactory, get_factory); B(GetSize, bm_GetSize); B(GetPixelSize, bm_GetPixelSize); B(GetPixelFormat, bm_GetPixelFormat); B(GetDpi, bm_GetDpi);
	B(CopyFromBitmap, bm_CopyFromBitmap); B(CopyFromRenderTarget, bm_CopyFromTarget); B(CopyFromMemory, bm_CopyFromMemory);
	#define BR(i) D(i, GetFactory, get_factory); D(i, SetOpacity, br_SetOpacity); D(i, SetTransform, br_SetTransform); D(i, GetOpacity, br_GetOpacity); D(i, GetTransform, br_GetTransform)
	BR(ID2D1SolidColorBrush); BR(ID2D1LinearGradientBrush); BR(ID2D1RadialGradientBrush); BR(ID2D1BitmapBrush1);
	D(ID2D1SolidColorBrush, SetColor, br_SetColor); D(ID2D1SolidColorBrush, GetColor, br_GetColor);
	D(ID2D1LinearGradientBrush, SetStartPoint, br_SetStart); D(ID2D1LinearGradientBrush, GetStartPoint, br_GetStart); D(ID2D1LinearGradientBrush, GetEndPoint, br_GetEnd);
	 D(ID2D1LinearGradientBrush, SetEndPoint, br_SetEnd); D(ID2D1LinearGradientBrush, GetGradientStopCollection, br_GetStops);
	D(ID2D1RadialGradientBrush, SetCenter, br_SetCenter); D(ID2D1RadialGradientBrush, SetGradientOriginOffset, br_SetOffset); D(ID2D1RadialGradientBrush, SetRadiusX, br_SetRadiusX);
	D(ID2D1RadialGradientBrush, SetRadiusY, br_SetRadiusY); D(ID2D1RadialGradientBrush, GetGradientStopCollection, br_GetStops);
	#define BB(m, f) D(ID2D1BitmapBrush1, m, f)
	BB(SetExtendModeX, bb_SetExtendX); BB(SetExtendModeY, bb_SetExtendY); BB(SetInterpolationMode, bb_SetInterp); BB(SetBitmap, bb_SetBitmap);
	BB(GetExtendModeX, bb_GetExtendX); BB(GetExtendModeY, bb_GetExtendY); BB(GetInterpolationMode, bb_GetInterp); BB(GetBitmap, bb_GetBitmap);
	#define GS(m, f) D(ID2D1GradientStopCollection1, m, f)
	GS(GetFactory, get_factory); GS(GetGradientStopCount, gs_Count); GS(GetColorInterpolationGamma, gs_Gamma); GS(GetGradientStops, gs_GetStops); GS(GetExtendMode, gs_Extend);
	#define ST(m, f) D(ID2D1StrokeStyle, m, f)
	ST(GetFactory, get_factory); ST(GetStartCap, st_GetStartCap); ST(GetEndCap, st_GetEndCap); ST(GetDashCap, st_GetDashCap); ST(GetMiterLimit, st_GetMiterLimit);
	ST(GetLineJoin, st_GetLineJoin); ST(GetDashOffset, st_GetDashOffset); ST(GetDashStyle, st_GetDashStyle); ST(GetDashesCount, st_GetDashesCount);
	#define G(i) D(i, GetFactory, get_factory); D(i, GetBounds, g_GetBounds); D(i, GetWidenedBounds, g_GetWidenedBounds); D(i, StrokeContainsPoint, g_StrokeContainsPoint); \
		D(i, FillContainsPoint, g_FillContainsPoint); D(i, Simplify, g_Simplify); D(i, Outline, g_Outline); D(i, ComputeArea, g_ComputeArea); D(i, ComputeLength, g_ComputeLength); \
		D(i, ComputePointAtLength, g_ComputePointAtLength); D(i, Widen, g_Widen)
	G(ID2D1RectangleGeometry); G(ID2D1RoundedRectangleGeometry); G(ID2D1EllipseGeometry); G(ID2D1PathGeometry); G(ID2D1TransformedGeometry); G(ID2D1GeometryGroup);
	D(ID2D1RectangleGeometry, GetRect, rg_GetRect); D(ID2D1RoundedRectangleGeometry, GetRoundedRect, rr_GetRoundedRect); D(ID2D1EllipseGeometry, GetEllipse, el_GetEllipse);
	D(ID2D1TransformedGeometry, GetSourceGeometry, tg_GetSource); D(ID2D1TransformedGeometry, GetTransform, tg_GetTransform);
	D(ID2D1PathGeometry, Open, pg_Open); D(ID2D1PathGeometry, Stream, pg_Stream); D(ID2D1PathGeometry, GetSegmentCount, pg_GetSegmentCount); D(ID2D1PathGeometry, GetFigureCount, pg_GetFigureCount);
	#define SK(m, f) D(ID2D1GeometrySink, m, f)
	SK(SetFillMode, sk_SetFillMode); SK(SetSegmentFlags, sk_SetSegmentFlags); SK(BeginFigure, sk_BeginFigure); SK(AddLines, sk_AddLines); SK(AddBeziers, sk_AddBeziers);
	SK(EndFigure, sk_EndFigure); SK(Close, sk_Close); SK(AddLine, sk_AddLine); SK(AddBezier, sk_AddBezier); SK(AddQuadraticBezier, sk_AddQuad);
	SK(AddQuadraticBeziers, sk_AddQuads); SK(AddArc, sk_AddArc);
	D(ID2D1Layer, GetFactory, get_factory); D(ID2D1DrawingStateBlock, GetFactory, get_factory);
	D(ID2D1DrawingStateBlock, GetDescription, sb_Get); D(ID2D1DrawingStateBlock, SetDescription, sb_Set);
	D(ID2D1Bitmap1, GetColorContext, bm_GetColorContext); D(ID2D1Bitmap1, GetOptions, bm_GetOptions); D(ID2D1Bitmap1, GetSurface, bm_GetSurface);
	D(ID2D1Bitmap1, Map, bm_Map); D(ID2D1Bitmap1, Unmap, bm_Unmap);
	D(ID2D1BitmapBrush1, SetInterpolationMode1, bb_SetInterp); D(ID2D1BitmapBrush1, GetInterpolationMode1, bb_GetInterp);
	tables11();
}
static void demarre(void) {
	tables();
	factory = dobj_new(sizeof *factory, vt_ID2D1Factory1, NULL, 0x06152247, 0xbb12d362, 0);
}
static void d2d_demarre(void) {
	static pthread_once_t once = PTHREAD_ONCE_INIT;
	pthread_once(&once, demarre);
}
W(HR, D2D1CreateFactory, int type, const Guid *g, const void *options, void **out) {
	d2d_demarre();
	if (!out || !g) return E_INVALIDARG;
	return obj_QueryInterface(factory, g, out); // une seule fabrique : elle ne garde aucun etat
}
W(void, D2D1MakeRotateMatrix, float angle, Pt c, Mx *m) {
	float a = angle * (float)M_PI / 180, co = cosf(a), si = sinf(a);
	*m = (Mx){co, si, -si, co, c.x - co * c.x + si * c.y, c.y - si * c.x - co * c.y};
}
W(void, D2D1MakeSkewMatrix, float ax, float ay, Pt c, Mx *m) {
	float x = tanf(ax * (float)M_PI / 180), y = tanf(ay * (float)M_PI / 180);
	*m = (Mx){1, y, x, 1, -x * c.y, -y * c.x};
}
W(BOOL, D2D1IsMatrixInvertible, const Mx *m) { Mx o; return mx_inverse(*m, &o); }
W(BOOL, D2D1InvertMatrix, Mx *m) { Mx o; if (!mx_inverse(*m, &o)) return 0; *m = o; return 1; }
W(void, D2D1SinCos, float a, float *s, float *c) { *s = sinf(a); *c = cosf(a); }
W(float, D2D1Tan, float a) { return tanf(a); }
W(float, D2D1Vec3Length, float x, float y, float z) { return sqrtf(x * x + y * y + z * z); }
