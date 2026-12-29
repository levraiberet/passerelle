// Direct2D et DirectWrite en logiciel (d2dbase.c, d2d1.c, dwrite.c), dans les deux passerelles, sans Mesa.
// Dessin par le rasteriseur de FreeType ; images BGRA premultipliees ; texte avec nos polices (Selawik = chasses de Segoe UI).
#pragma once
#include "wnd.h"
#include <math.h>

typedef int32_t HR;
#define S_OK 0
#define S_FALSE 1
#define E_NOTIMPL ((HR)0x80004001)
#define E_NOINTERFACE ((HR)0x80004002)
#define E_FAIL ((HR)0x80004005)
#define E_INVALIDARG ((HR)0x80070057)
#define E_OUTOFMEMORY ((HR)0x8007000E)
typedef struct { uint32_t a; uint16_t b, c; uint8_t d[8]; } Guid;

// --- base COM -----------------------------------------------------------------------------------
typedef struct Dobj Dobj;
struct Dobj { void *const *vt; long ref; void (*fin)(Dobj *); uint32_t iid[3]; }; // iid : premiers mots des interfaces servies
void *dobj_new(size_t n, void *const *vt, void (*fin)(Dobj *), uint32_t iid, uint32_t iid2, uint32_t iid3);
void obj_ref(void *o);
void obj_unref(void *o);
WINAPI HR obj_QueryInterface(Dobj *o, const Guid *g, void **out);
WINAPI uint32_t obj_AddRef(Dobj *o);
WINAPI uint32_t obj_Release(Dobj *o);
HR d2d_absente(const char *nom); // methode pas faite : le dit une fois, E_NOTIMPL

// Talons par nombre de cases de pile (d2dvt.py) : les tables sont remplies de talons puis completees avec METHODE.
#define A0 void *ego
#define A1 A0, uintptr_t a
#define A2 A1, uintptr_t b
#define A3 A2, uintptr_t c
#define A4 A3, uintptr_t d
#define A5 A4, uintptr_t e
#define A6 A5, uintptr_t f
#define A7 A6, uintptr_t g
#define A8 A7, uintptr_t h
#define A9 A8, uintptr_t i
#define TALON(i, m, n) static WINAPI HR s_##i##_##m(A##n) { return d2d_absente(#i "::" #m); }
#define BASE(i, m) vt_##i[K_##i##_##m - K_##i##_QueryInterface]
#define METHODE(i, m, f) BASE(i, m) = (void *)f
#define COM(i) METHODE(i, QueryInterface, obj_QueryInterface); METHODE(i, AddRef, obj_AddRef); METHODE(i, Release, obj_Release)

// --- surfaces DXGI partagees (d3d11.c ; refus dans absent3d.c) ------------------------------------
bool dxgi_surface_infos(void *surface, int *w, int *h);
bool dxgi_surface_echange(void *surface, uint32_t *bgra, int w, int h, bool lire); // BGRA premultiplie

// --- geometrie ----------------------------------------------------------------------------------
typedef struct { float x, y; } Pt;
typedef struct { float l, t, r, b; } RectF;
typedef struct { float a, b, c, d, e, f; } Mx; // x' = x a + y c + e ; y' = x b + y d + f (D2D1_MATRIX_3X2_F)
typedef struct {
	uint8_t *cmd; // 'M', 'L', 'C' (3 points), 'Z'
	Pt *p;
	int n, cap, np, capp;
	bool alterne;
} Path;
extern const Mx mx_un;
Mx mx_mul(Mx a, Mx b); // a puis b
bool mx_inverse(Mx m, Mx *o);
static inline Pt mx_pt(const Mx *m, float x, float y) { return (Pt){x * m->a + y * m->c + m->e, x * m->b + y * m->d + m->f}; }
void path_move(Path *p, float x, float y);
void path_line(Path *p, float x, float y);
void path_cubic(Path *p, Pt a, Pt b, Pt c);
void path_quad(Path *p, Pt c, Pt fin);
void path_arc(Path *p, Pt fin, float rx, float ry, float rotation, bool horaire, bool grand);
void path_close(Path *p);
void path_free(Path *p);
void path_add(Path *o, const Path *s, const Mx *m);
void path_rect(Path *p, RectF r);
void path_round(Path *p, RectF r, float rx, float ry);
void path_ellipse(Path *p, float cx, float cy, float rx, float ry);
bool path_bounds(const Path *p, const Mx *m, RectF *r);
bool path_contains(const Path *p, const Mx *m, float x, float y, float tol);
float path_area(const Path *p, const Mx *m);
float path_length(const Path *p, const Mx *m, float at, Pt *pos, Pt *tan); // at >= 0 : position a cette distance
typedef struct { float w, miter; int cap0, cap1, dcap, join; float dash[16]; int ndash; float offset; } Stroke;
void path_stroke(Path *o, const Path *s, const Stroke *st, float scale); // contour du trait, en coordonnees utilisateur

// --- peinture et rasterisation ------------------------------------------------------------------
typedef struct { float pos, c[4]; } Arret;
typedef struct {
	int kind;          // 0 uni, 1 degrade lineaire, 2 radial, 3 image
	float c[4];        // couleur droite (r, v, b, a), uni
	float opacite;
	Mx inv;            // points de l'image de sortie -> repere de la brosse
	Pt p0, p1;         // lineaire : debut, fin ; radial : centre, decalage d'origine
	float rx, ry;
	const Arret *arrets;
	int narrets, mode; // 0 borne, 1 repete, 2 miroir
	const uint32_t *px; // image premultipliee
	int w, h, ex, ey;
	bool proche, opaque;
	RectF borne;       // image : zone lisible
} Peint;
typedef struct { uint32_t *px; uint8_t *mask; int w, h; } Surf; // mask : couverture au lieu de couleur
void raster(Surf *s, const Path *p, const Mx *m, RectF clip, const Peint *paint, bool aliased, float gamma);
static inline RectF rect_inter(RectF a, RectF b) {
	RectF r = {a.l > b.l ? a.l : b.l, a.t > b.t ? a.t : b.t, a.r < b.r ? a.r : b.r, a.b < b.b ? a.b : b.b};
	if (r.r < r.l) r.r = r.l;
	if (r.b < r.t) r.b = r.t;
	return r;
}

// --- DirectWrite (dwrite.c) vers le dessin (d2d1.c) ---------------------------------------------
typedef struct { int face; uint32_t gi; float x, y, size; bool italic; void *effet; int pos; } Glyphe; // x, y : ligne de base
typedef struct { float x, y, w, h; void *effet; } Trait;     // soulignements, barres
typedef struct Layout Layout;
Layout *layout_cree(const wchar16 *s, uint32_t n, void *format, float w, float h);
void layout_glyphes(Layout *l, const Glyphe **g, int *ng, const Trait **t, int *nt, RectF *boite);
void glyphe_path(int face, uint32_t gi, Path *p, Mx *m, float size, bool italic, float x, float y); // m : unites -> utilisateur
bool face_de(void *fontface, int *face, bool *italic); // IDWriteFontFace rendu par nos soins
float glyphe_chasse(int face, uint32_t gi); // en fraction du corps
