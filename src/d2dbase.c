// Base de Direct2D/DirectWrite : objets COM, geometries, contours de traits et rasterisation (FreeType).
#include "d2d.h"
#include <ft2build.h>
#include FT_FREETYPE_H
#include FT_OUTLINE_H
#include FT_STROKER_H

// --- base COM -----------------------------------------------------------------------------------
void *dobj_new(size_t n, void *const *vt, void (*fin)(Dobj *), uint32_t iid, uint32_t iid2, uint32_t iid3) {
	Dobj *o = calloc(1, n);
	o->vt = vt; o->ref = 1; o->fin = fin; o->iid[0] = iid; o->iid[1] = iid2; o->iid[2] = iid3;
	return o;
}
void obj_ref(void *o) { if (o) __atomic_add_fetch(&((Dobj *)o)->ref, 1, __ATOMIC_SEQ_CST); }
void obj_unref(void *p) {
	Dobj *o = p;
	if (!o || __atomic_sub_fetch(&o->ref, 1, __ATOMIC_SEQ_CST)) return;
	if (o->fin) o->fin(o);
	free(o);
}
WINAPI HR obj_QueryInterface(Dobj *o, const Guid *g, void **out) {
	if (!out) return E_INVALIDARG;
	if (!g->a || g->a == o->iid[0] || g->a == o->iid[1] || g->a == o->iid[2]) { obj_ref(o); *out = o; return S_OK; }
	*out = NULL;
	return E_NOINTERFACE;
}
WINAPI uint32_t obj_AddRef(Dobj *o) { obj_ref(o); return o->ref; }
WINAPI uint32_t obj_Release(Dobj *o) { uint32_t n = o->ref - 1; obj_unref(o); return n; }
HR d2d_absente(const char *nom) {
	static const char *vus[32];
	static int n;
	for (int i = 0; i < n; i++) if (vus[i] == nom) return E_NOTIMPL;
	if (n < 32) vus[n++] = nom;
	fprintf(stderr, "passerelle : Direct2D : methode absente %s\n", nom);
	return E_NOTIMPL;
}

// --- matrices -----------------------------------------------------------------------------------
const Mx mx_un = {1, 0, 0, 1, 0, 0};
Mx mx_mul(Mx a, Mx b) {
	return (Mx){a.a * b.a + a.b * b.c, a.a * b.b + a.b * b.d, a.c * b.a + a.d * b.c, a.c * b.b + a.d * b.d,
		a.e * b.a + a.f * b.c + b.e, a.e * b.b + a.f * b.d + b.f};
}
bool mx_inverse(Mx m, Mx *o) {
	float d = m.a * m.d - m.b * m.c;
	if (fabsf(d) < 1e-12f) return false;
	*o = (Mx){m.d / d, -m.b / d, -m.c / d, m.a / d, (m.c * m.f - m.d * m.e) / d, (m.b * m.e - m.a * m.f) / d};
	return true;
}

// --- chemins ------------------------------------------------------------------------------------
static void ajoute(Path *p, int cmd, const Pt *pts, int k) {
	if (p->n == p->cap) p->cmd = realloc(p->cmd, p->cap = p->cap * 2 + 16);
	if (p->np + k > p->capp) p->p = realloc(p->p, (p->capp = p->capp * 2 + 32) * sizeof *p->p);
	p->cmd[p->n++] = cmd;
	for (int i = 0; i < k; i++) p->p[p->np++] = pts[i];
}
void path_move(Path *p, float x, float y) { ajoute(p, 'M', &(Pt){x, y}, 1); }
static Pt courant(const Path *p) { return p->np ? p->p[p->np - 1] : (Pt){0, 0}; }
static void ouvre(Path *p) { // apres une fermeture, le trace reprend au debut de la figure fermee
	if (p->n && p->cmd[p->n - 1] != 'Z') return;
	Pt d = {0, 0};
	for (int i = 0, k = 0; i < p->n; i++) { if (p->cmd[i] == 'M') d = p->p[k]; k += p->cmd[i] == 'C' ? 3 : p->cmd[i] != 'Z'; }
	path_move(p, d.x, d.y);
}
void path_line(Path *p, float x, float y) { ouvre(p); ajoute(p, 'L', &(Pt){x, y}, 1); }
void path_cubic(Path *p, Pt a, Pt b, Pt c) { ouvre(p); ajoute(p, 'C', (Pt[]){a, b, c}, 3); }
void path_quad(Path *p, Pt c, Pt f) {
	ouvre(p);
	Pt d = courant(p);
	path_cubic(p, (Pt){d.x + (c.x - d.x) * 2 / 3, d.y + (c.y - d.y) * 2 / 3}, (Pt){f.x + (c.x - f.x) * 2 / 3, f.y + (c.y - f.y) * 2 / 3}, f);
}
void path_close(Path *p) { if (p->n && p->cmd[p->n - 1] != 'Z') ajoute(p, 'Z', NULL, 0); }
void path_free(Path *p) { free(p->cmd); free(p->p); memset(p, 0, sizeof *p); }
void path_add(Path *o, const Path *s, const Mx *m) {
	for (int i = 0, k = 0; i < s->n; i++) {
		int c = s->cmd[i], np = c == 'C' ? 3 : c != 'Z';
		Pt q[3];
		for (int j = 0; j < np; j++, k++) q[j] = m ? mx_pt(m, s->p[k].x, s->p[k].y) : s->p[k];
		ajoute(o, c, q, np);
	}
}
// Arc d'ellipse par ses extremites (comme SVG), en au plus quatre cubiques.
void path_arc(Path *p, Pt fin, float rx, float ry, float rotation, bool horaire, bool grand) {
	ouvre(p);
	Pt d = courant(p);
	rx = fabsf(rx); ry = fabsf(ry);
	if (rx < 1e-4f || ry < 1e-4f || (d.x == fin.x && d.y == fin.y)) { path_line(p, fin.x, fin.y); return; }
	float phi = rotation * (float)M_PI / 180, co = cosf(phi), si = sinf(phi);
	float dx = (d.x - fin.x) / 2, dy = (d.y - fin.y) / 2;
	float x1 = co * dx + si * dy, y1 = -si * dx + co * dy;
	float l = x1 * x1 / (rx * rx) + y1 * y1 / (ry * ry);
	if (l > 1) { rx *= sqrtf(l); ry *= sqrtf(l); }
	float num = rx * rx * ry * ry - rx * rx * y1 * y1 - ry * ry * x1 * x1, den = rx * rx * y1 * y1 + ry * ry * x1 * x1;
	float k = sqrtf(num > 0 && den > 0 ? num / den : 0) * (grand != horaire ? 1 : -1);
	float cx1 = k * rx * y1 / ry, cy1 = -k * ry * x1 / rx;
	float cx = co * cx1 - si * cy1 + (d.x + fin.x) / 2, cy = si * cx1 + co * cy1 + (d.y + fin.y) / 2;
	float a0 = atan2f((y1 - cy1) / ry, (x1 - cx1) / rx), a1 = atan2f((-y1 - cy1) / ry, (-x1 - cx1) / rx), da = a1 - a0;
	if (horaire && da < 0) da += 2 * (float)M_PI;
	if (!horaire && da > 0) da -= 2 * (float)M_PI;
	int n = (int)ceilf(fabsf(da) / ((float)M_PI / 2) - 1e-4f);
	if (n < 1) n = 1;
	float pas = da / n, t = 4.f / 3 * tanf(pas / 4);
	for (int i = 0; i < n; i++) {
		float u = a0 + pas * i, v = u + pas;
		float q[3][2] = {{cosf(u) - t * sinf(u), sinf(u) + t * cosf(u)}, {cosf(v) + t * sinf(v), sinf(v) - t * cosf(v)}, {cosf(v), sinf(v)}};
		Pt r[3];
		for (int j = 0; j < 3; j++) r[j] = (Pt){cx + co * rx * q[j][0] - si * ry * q[j][1], cy + si * rx * q[j][0] + co * ry * q[j][1]};
		if (i == n - 1) r[2] = fin;
		path_cubic(p, r[0], r[1], r[2]);
	}
}
// Sens et depart des formes simples comme D2D : horaire a l'ecran.
void path_rect(Path *p, RectF r) {
	path_move(p, r.l, r.t); path_line(p, r.r, r.t); path_line(p, r.r, r.b); path_line(p, r.l, r.b); path_close(p);
}
void path_round(Path *p, RectF r, float rx, float ry) {
	float w = (r.r - r.l) / 2, h = (r.b - r.t) / 2;
	if (rx > w) rx = w;
	if (ry > h) ry = h;
	if (rx <= 0 || ry <= 0) { path_rect(p, r); return; }
	path_move(p, r.l + rx, r.t); path_line(p, r.r - rx, r.t);
	path_arc(p, (Pt){r.r, r.t + ry}, rx, ry, 0, true, false); path_line(p, r.r, r.b - ry);
	path_arc(p, (Pt){r.r - rx, r.b}, rx, ry, 0, true, false); path_line(p, r.l + rx, r.b);
	path_arc(p, (Pt){r.l, r.b - ry}, rx, ry, 0, true, false); path_line(p, r.l, r.t + ry);
	path_arc(p, (Pt){r.l + rx, r.t}, rx, ry, 0, true, false);
	path_close(p);
}
void path_ellipse(Path *p, float cx, float cy, float rx, float ry) {
	path_move(p, cx + rx, cy);
	path_arc(p, (Pt){cx - rx, cy}, rx, ry, 0, true, false);
	path_arc(p, (Pt){cx + rx, cy}, rx, ry, 0, true, false);
	path_close(p);
}
// Polylignes : une par figure ; f(points, nombre, fermee, donnees).
typedef void (*Figure)(const Pt *, int, bool, void *);
static void aplatit(const Path *p, const Mx *m, Figure f, void *d) {
	Pt *v = NULL;
	int n = 0, cap = 0, k = 0;
	#define POUSSE(q) do { if (n == cap) v = realloc(v, (cap = cap * 2 + 64) * sizeof *v); v[n++] = q; } while (0)
	for (int i = 0; i < p->n; i++) {
		int c = p->cmd[i];
		if (c == 'M') { if (n > 1) f(v, n, false, d); n = 0; Pt q = mx_pt(m, p->p[k].x, p->p[k].y); k++; POUSSE(q); }
		else if (c == 'L') { Pt q = mx_pt(m, p->p[k].x, p->p[k].y); k++; POUSSE(q); }
		else if (c == 'C') {
			Pt a = n ? v[n - 1] : (Pt){0, 0}, b = mx_pt(m, p->p[k].x, p->p[k].y), cc = mx_pt(m, p->p[k + 1].x, p->p[k + 1].y), e = mx_pt(m, p->p[k + 2].x, p->p[k + 2].y);
			k += 3;
			float l = hypotf(b.x - a.x, b.y - a.y) + hypotf(cc.x - b.x, cc.y - b.y) + hypotf(e.x - cc.x, e.y - cc.y);
			int s = (int)(sqrtf(l) * 2) + 4;
			if (s > 100) s = 100;
			for (int j = 1; j <= s; j++) {
				float t = (float)j / s, u = 1 - t;
				Pt q = {u * u * u * a.x + 3 * u * u * t * b.x + 3 * u * t * t * cc.x + t * t * t * e.x, u * u * u * a.y + 3 * u * u * t * b.y + 3 * u * t * t * cc.y + t * t * t * e.y};
				POUSSE(q);
			}
		} else if (n) { Pt q = v[0]; f(v, n, true, d); n = 0; POUSSE(q); }
	}
	if (n > 1) f(v, n, false, d);
	free(v);
	#undef POUSSE
}
typedef struct { RectF r; bool vu; float x, y, tol, aire, longueur, at; int tours, croise; bool sur, trouve; Pt pos, tan; bool alterne; } Mesure;
static void f_bornes(const Pt *v, int n, bool ferme, void *d) {
	Mesure *m = d;
	for (int i = 0; i < n; i++) {
		if (!m->vu) { m->r = (RectF){v[i].x, v[i].y, v[i].x, v[i].y}; m->vu = true; }
		m->r.l = fminf(m->r.l, v[i].x); m->r.t = fminf(m->r.t, v[i].y); m->r.r = fmaxf(m->r.r, v[i].x); m->r.b = fmaxf(m->r.b, v[i].y);
	}
}
static void f_dedans(const Pt *v, int n, bool ferme, void *d) {
	Mesure *m = d;
	for (int i = 0; i < n; i++) {
		Pt a = v[i], b = v[(i + 1) % n];
		if ((a.y <= m->y) != (b.y <= m->y) && a.x + (m->y - a.y) / (b.y - a.y) * (b.x - a.x) > m->x) { m->croise++; m->tours += b.y > a.y ? 1 : -1; }
	}
}
static void f_aire(const Pt *v, int n, bool ferme, void *d) {
	Mesure *m = d;
	for (int i = 0; i < n; i++) { Pt a = v[i], b = v[(i + 1) % n]; m->aire += (a.x * b.y - b.x * a.y) / 2; }
}
static void f_long(const Pt *v, int n, bool ferme, void *d) {
	Mesure *m = d;
	for (int i = 0; i < n - !ferme; i++) {
		Pt a = v[i], b = v[(i + 1) % n];
		float l = hypotf(b.x - a.x, b.y - a.y);
		if (!m->trouve && l > 0 && m->at >= 0 && m->longueur + l >= m->at) {
			float t = (m->at - m->longueur) / l;
			m->pos = (Pt){a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t};
			m->tan = (Pt){(b.x - a.x) / l, (b.y - a.y) / l};
			m->trouve = true;
		}
		m->longueur += l;
	}
}
bool path_bounds(const Path *p, const Mx *m, RectF *r) {
	Mesure s = {0};
	aplatit(p, m, f_bornes, &s);
	*r = s.r;
	return s.vu;
}
bool path_contains(const Path *p, const Mx *m, float x, float y, float tol) {
	Mesure s = {.x = x, .y = y, .tol = tol};
	aplatit(p, m, f_dedans, &s);
	return p->alterne ? s.croise & 1 : s.tours != 0;
}
float path_area(const Path *p, const Mx *m) { Mesure s = {0}; aplatit(p, m, f_aire, &s); return fabsf(s.aire); }
float path_length(const Path *p, const Mx *m, float at, Pt *pos, Pt *tan) {
	Mesure s = {.at = at};
	aplatit(p, m, f_long, &s);
	if (pos) *pos = s.pos;
	if (tan) *tan = s.tan;
	return s.longueur;
}

// --- FreeType : un verrou pour le rasteriseur et le traceur ----------------------------------------
static FT_Library ft;
static pthread_mutex_t verrou = PTHREAD_MUTEX_INITIALIZER;
static bool pret(void) { return ft || !FT_Init_FreeType(&ft); }
static FT_Vector v26(float x, float y) {
	return (FT_Vector){(FT_Pos)(fminf(fmaxf(x, -100000), 100000) * 64), (FT_Pos)(fminf(fmaxf(y, -100000), 100000) * 64)};
}

// --- traits -------------------------------------------------------------------------------------
typedef struct { Pt p, d; int cap; } Bout;
typedef struct { FT_Stroker s; const Stroke *st; float k; Bout b[64]; int nb; bool a_part; } Trace;
// bouts que FreeType ne fait pas (debut et fin differents, pointilles, triangle) : ajoutes a la main
static void bout(Trace *t, Pt a, Pt vers, int cap) { // a : extremite, vers : point voisin a l'interieur
	float l = hypotf(a.x - vers.x, a.y - vers.y);
	if (cap && l > 0 && t->nb < 64) t->b[t->nb++] = (Bout){a, {(a.x - vers.x) / l, (a.y - vers.y) / l}, cap};
}
static void pose_bouts(Path *o, const Trace *t, bool inverse) {
	float r = t->st->w * t->k / 2, k = t->k;
	for (int i = 0; i < t->nb; i++) {
		const Bout *b = &t->b[i];
		Pt v[16];
		int n = 0;
		float nx = -b->d.y, ny = b->d.x;
		if (b->cap == 2) for (int j = 0; j <= 12; j++) { float a = 3.14159265f * j / 12; v[n++] = (Pt){b->p.x + r * (nx * cosf(a) + b->d.x * sinf(a)), b->p.y + r * (ny * cosf(a) + b->d.y * sinf(a))}; }
		else {
			v[n++] = (Pt){b->p.x + r * nx, b->p.y + r * ny};
			if (b->cap == 1) { v[n++] = (Pt){b->p.x + r * (nx + b->d.x), b->p.y + r * (ny + b->d.y)}; v[n++] = (Pt){b->p.x + r * (b->d.x - nx), b->p.y + r * (b->d.y - ny)}; }
			else v[n++] = (Pt){b->p.x + r * b->d.x, b->p.y + r * b->d.y};
			v[n++] = (Pt){b->p.x - r * nx, b->p.y - r * ny};
		}
		for (int j = 0; j < n; j++) {
			Pt q = v[inverse ? n - 1 - j : j];
			if (!j) ajoute(o, 'M', &(Pt){q.x / k, q.y / k}, 1); else path_line(o, q.x / k, q.y / k);
		}
		path_close(o);
	}
}
static void trait_figure(const Pt *v, int n, bool ferme, void *d) { // v deja a l'echelle k
	Trace *t = d;
	const Stroke *st = t->st;
	if (!st->ndash) {
		// FreeType plante sur une figure sans segment : points confondus retires, figure reduite a un point ignoree
		FT_Vector *q = malloc(n * sizeof *q);
		int k = 0;
		for (int i = 0; i < n; i++) { FT_Vector b = v26(v[i].x, v[i].y); if (!k || b.x != q[k - 1].x || b.y != q[k - 1].y) q[k++] = b; }
		if (ferme && k > 1 && q[k - 1].x == q[0].x && q[k - 1].y == q[0].y) k--;
		if (k > 1 && !ferme && t->a_part) { bout(t, v[0], v[1], st->cap0); bout(t, v[n - 1], v[n - 2], st->cap1); }
		if (k > 1) {
			FT_Stroker_BeginSubPath(t->s, &q[0], !ferme);
			for (int i = 1; i < k; i++) FT_Stroker_LineTo(t->s, &q[i]);
			FT_Stroker_EndSubPath(t->s);
		}
		free(q);
		return;
	}
	// pointilles : longueurs en largeurs de trait
	float u = st->w * t->k, total = 0;
	for (int i = 0; i < st->ndash; i++) total += st->dash[i] * u;
	if (total <= 0) return;
	float reste = fmodf(st->offset * u, total);
	if (reste < 0) reste += total;
	int k = 0;
	while (reste >= st->dash[k] * u && st->dash[k] * u > 0) { reste -= st->dash[k] * u; k = (k + 1) % st->ndash; }
	float l = st->dash[k] * u - reste;
	bool ouvert = false;
	if (!ferme && n > 1 && !(k & 1) && !st->offset) bout(t, v[0], v[1], st->cap0 == st->dcap ? 0 : st->cap0);
	for (int i = 0; i < n - !ferme; i++) {
		Pt a = v[i], b = v[(i + 1) % n];
		float d2 = hypotf(b.x - a.x, b.y - a.y), fait = 0;
		if (d2 <= 0) continue;
		while (fait < d2) {
			float pas = fminf(l, d2 - fait);
			if (!(k & 1) && (st->dcap || st->dash[k] > 0)) { // tiret nul a bouts plats : invisible
				FT_Vector p = v26(a.x + (b.x - a.x) * fait / d2, a.y + (b.y - a.y) * fait / d2), q = v26(a.x + (b.x - a.x) * (fait + pas) / d2, a.y + (b.y - a.y) * (fait + pas) / d2);
				if (!ouvert) { FT_Stroker_BeginSubPath(t->s, &p, 1); ouvert = true; }
				if (p.x == q.x && p.y == q.y) q.x++; // tiret nul : point (capuchons ronds)
				FT_Stroker_LineTo(t->s, &q);
			}
			fait += pas; l -= pas;
			if (l <= 1e-4f) {
				if (ouvert) { FT_Stroker_EndSubPath(t->s); ouvert = false; }
				k = (k + 1) % st->ndash; l = st->dash[k] * u;
				if (l <= 0 && !(k & 1)) l = 1e-3f;
				else if (l <= 0) { k = (k + 1) % st->ndash; l = fmaxf(st->dash[k] * u, 1e-3f); }
			}
		}
	}
	if (ouvert) {
		FT_Stroker_EndSubPath(t->s);
		if (!ferme && n > 1 && st->cap1 != st->dcap) bout(t, v[n - 1], v[n - 2], st->cap1);
	}
}
typedef struct { Path *o; float k; } Sortie;
static int d_move(const FT_Vector *a, void *d) { Sortie *s = d; path_close(s->o); ajoute(s->o, 'M', &(Pt){a->x / 64.f / s->k, a->y / 64.f / s->k}, 1); return 0; }
static int d_line(const FT_Vector *a, void *d) { Sortie *s = d; path_line(s->o, a->x / 64.f / s->k, a->y / 64.f / s->k); return 0; }
#define DP(v) ((Pt){(v)->x / 64.f / s->k, (v)->y / 64.f / s->k})
static int d_conic(const FT_Vector *c, const FT_Vector *a, void *d) { Sortie *s = d; path_quad(s->o, DP(c), DP(a)); return 0; }
static int d_cubic(const FT_Vector *c, const FT_Vector *c2, const FT_Vector *a, void *d) { Sortie *s = d; path_cubic(s->o, DP(c), DP(c2), DP(a)); return 0; }
void path_stroke(Path *o, const Path *p, const Stroke *st, float k) {
	if (st->w <= 0) return;
	k = k > 0.001f ? k : 1;
	pthread_mutex_lock(&verrou);
	Trace t = {.st = st, .k = k};
	if (pret() && !FT_Stroker_New(ft, &t.s)) {
		static const FT_Stroker_LineCap caps[] = {FT_STROKER_LINECAP_BUTT, FT_STROKER_LINECAP_SQUARE, FT_STROKER_LINECAP_ROUND, FT_STROKER_LINECAP_ROUND};
		static const FT_Stroker_LineJoin joins[] = {FT_STROKER_LINEJOIN_MITER_VARIABLE, FT_STROKER_LINEJOIN_BEVEL, FT_STROKER_LINEJOIN_ROUND, FT_STROKER_LINEJOIN_MITER_FIXED};
		t.a_part = st->cap0 != st->cap1 || (st->cap0 & 3) == 3;
		int cap = st->ndash ? st->dcap : t.a_part ? 0 : st->cap0;
		FT_Stroker_Set(t.s, (FT_Fixed)(st->w * k * 32), caps[cap & 3], joins[st->join & 3], (FT_Fixed)(fmaxf(st->miter, 1) * 65536));
		Mx m = {k, 0, 0, k, 0, 0};
		aplatit(p, &m, trait_figure, &t);
		FT_UInt np = 0, nc = 0;
		FT_Outline out;
		if (!FT_Stroker_GetCounts(t.s, &np, &nc) && np && np < 32000 && nc < 16000 && !FT_Outline_New(ft, np, nc, &out)) {
			out.n_points = 0; out.n_contours = 0;
			FT_Stroker_Export(t.s, &out);
			Sortie s = {o, k};
			static const FT_Outline_Funcs f = {d_move, d_line, d_conic, d_cubic, 0, 0};
			FT_Orientation sens = FT_Outline_Get_Orientation(&out);
			FT_Outline_Decompose(&out, &f, &s);
			path_close(o);
			pose_bouts(o, &t, sens == FT_ORIENTATION_TRUETYPE);
			FT_Outline_Done(ft, &out);
		}
		FT_Stroker_Done(t.s);
	}
	pthread_mutex_unlock(&verrou);
}

// --- peinture -----------------------------------------------------------------------------------
// Sur le chemin de chaque point : fminf et fmaxf sont des appels a la libm, ces comparaisons non (un NaN donne le minimum).
static inline float entre(float v, float lo, float hi) { return v > lo ? v < hi ? v : hi : lo; }
static inline uint32_t premul(float r, float g, float b, float a) {
	a = entre(a, 0, 1);
	#define Q(v) ((uint32_t)(entre(v, 0, 1) * a * 255 + 0.5f))
	return (uint32_t)(a * 255 + 0.5f) << 24 | Q(r) << 16 | Q(g) << 8 | Q(b);
	#undef Q
}
static float etend(float t, int mode) {
	if (mode == 1) return t - floorf(t);
	if (mode == 2) { t = fabsf(t - 2 * floorf(t / 2)); return t > 1 ? 2 - t : t; }
	return entre(t, 0, 1);
}
static uint32_t degrade(const Peint *p, float t) {
	const Arret *a = p->arrets;
	int n = p->narrets, i = 0;
	if (!n) return 0;
	t = etend(t, p->mode);
	while (i < n && a[i].pos <= t) i++;
	float c[4];
	if (i == 0 || i == n) memcpy(c, a[i ? n - 1 : 0].c, sizeof c);
	else {
		float u = (t - a[i - 1].pos) / (a[i].pos - a[i - 1].pos);
		for (int k = 0; k < 4; k++) c[k] = a[i - 1].c[k] + (a[i].c[k] - a[i - 1].c[k]) * u;
	}
	return premul(c[0], c[1], c[2], c[3] * p->opacite);
}
static inline int indice(int v, int lo, int hi, int mode) { // hi exclu
	if (v >= lo && v < hi) return v;
	int n = hi - lo;
	if (n <= 0) return lo;
	v -= lo;
	if (mode == 1) v = ((v % n) + n) % n;
	else if (mode == 2) { v = ((v % (2 * n)) + 2 * n) % (2 * n); if (v >= n) v = 2 * n - 1 - v; }
	else v = v < 0 ? 0 : v >= n ? n - 1 : v;
	return v + lo;
}
static uint32_t image(const Peint *p, float u, float v) {
	int x0 = imax((int)p->borne.l, 0), y0 = imax((int)p->borne.t, 0), x1 = imin((int)ceilf(p->borne.r), p->w), y1 = imin((int)ceilf(p->borne.b), p->h);
	if (x1 <= x0 || y1 <= y0) return 0;
	u = entre(u, -1e7f, 1e7f); v = entre(v, -1e7f, 1e7f);
	uint32_t c;
	if (p->proche) c = p->px[(size_t)indice((int)floorf(v), y0, y1, p->ey) * p->w + indice((int)floorf(u), x0, x1, p->ex)];
	else {
		u -= 0.5f; v -= 0.5f;
		int iu = (int)floorf(u), iv = (int)floorf(v);
		int fu = (int)((u - iu) * 256), fv = (int)((v - iv) * 256);
		int xa = indice(iu, x0, x1, p->ex), xb = indice(iu + 1, x0, x1, p->ex);
		const uint32_t *a = p->px + (size_t)indice(iv, y0, y1, p->ey) * p->w, *b = p->px + (size_t)indice(iv + 1, y0, y1, p->ey) * p->w;
		if (!fu && !fv) c = a[xa]; // pile sur un point : image posee a sa taille
		else { // deux voies a la fois, dans les deux moities d'un mot de 64 bits : meme calcul que voie par voie
			#define DEUX(v, s) (((uint64_t)((v) >> (s) & 255)) | (uint64_t)((v) >> ((s) + 16) & 255) << 32)
			c = 0;
			for (int s = 0; s < 16; s += 8) {
				uint64_t haut = DEUX(a[xa], s) * (256 - fu) + DEUX(a[xb], s) * fu, bas = DEUX(b[xa], s) * (256 - fu) + DEUX(b[xb], s) * fu;
				uint64_t r = haut * (256 - fv) + bas * fv + 0x0000800000008000ull;
				c |= (uint32_t)(r >> 16 & 255) << s | (uint32_t)(r >> 48 & 255) << (s + 16);
			}
		}
	}
	if (p->opaque) c |= 0xff000000;
	if (p->opacite < 1) {
		uint32_t o = (uint32_t)(p->opacite * 256);
		c = (((c & 0x00ff00ff) * o >> 8) & 0x00ff00ff) | (((c >> 8 & 0x00ff00ff) * o) & 0xff00ff00);
	}
	return c;
}
static uint32_t echantillon(const Peint *p, int x, int y) {
	Pt q = mx_pt(&p->inv, x + 0.5f, y + 0.5f);
	if (p->kind == 1) {
		float dx = p->p1.x - p->p0.x, dy = p->p1.y - p->p0.y, l = dx * dx + dy * dy;
		return degrade(p, l > 0 ? ((q.x - p->p0.x) * dx + (q.y - p->p0.y) * dy) / l : 1);
	}
	if (p->kind == 2) { // ellipse de centre p0, foyer p0 + p1
		float rx = fmaxf(p->rx, 1e-4f), ry = fmaxf(p->ry, 1e-4f);
		float ux = (q.x - p->p0.x) / rx, uy = (q.y - p->p0.y) / ry, fx = p->p1.x / rx, fy = p->p1.y / ry;
		float dx = ux - fx, dy = uy - fy, a = fx * fx + fy * fy - 1, b = fx * dx + fy * dy, c = dx * dx + dy * dy;
		float t = fabsf(a) < 1e-5f ? (b ? -c / (2 * b) : 0) : (-b - sqrtf(fmaxf(b * b - a * c, 0))) / a;
		return degrade(p, t);
	}
	return image(p, q.x, q.y);
}
static inline uint32_t mul8(uint32_t c, uint32_t k) { // chaque octet * k / 255, arrondi
	uint32_t a = (c & 0x00ff00ff) * k + 0x00800080, b = (c >> 8 & 0x00ff00ff) * k + 0x00800080;
	a = (a + (a >> 8 & 0x00ff00ff)) >> 8 & 0x00ff00ff;
	b = (b + (b >> 8 & 0x00ff00ff)) & 0xff00ff00;
	return a | b;
}
typedef struct { Surf *s; const Peint *paint; uint32_t uni; bool aliased, par_ligne; const uint8_t *lut; int x0, y0, x1, y1; } Rendu;
__attribute__((optimize("O3"), flatten)) static void bandes(int y, int n, const FT_Span *sp, void *d) {
	Rendu *r = d;
	if (y < r->y0 || y >= r->y1) return;
	const Peint *p = r->paint;
	int x0 = r->x0, x1 = r->x1, l = r->s->w;
	uint8_t *masque = r->s->mask;
	uint32_t *ligne = r->s->px + (size_t)y * l, uni = r->uni;
	for (; n > 0; n--, sp++) {
		int a = imax(sp->x, x0), b = imin(sp->x + sp->len, x1);
		uint32_t cov = sp->coverage;
		if (r->aliased) cov = cov >= 128 ? 255 : 0;
		else if (r->lut) cov = r->lut[cov];
		if (!cov || b <= a) continue;
		if (masque) { memset(masque + (size_t)y * l + a, cov, b - a); continue; }
		uint32_t *restrict o = ligne + a;
		int k = b - a;
		if (!p->kind) { // une seule couleur pour toute la bande
			uint32_t c = cov < 255 ? mul8(uni, cov) : uni, reste = 255 - (c >> 24);
			if (!reste) for (int i = 0; i < k; i++) o[i] = c;
			else for (int i = 0; i < k; i++) o[i] = c + mul8(o[i], reste);
		} else if (r->par_ligne) { // degrade dont la couleur ne depend pas de x (de haut en bas, le plus courant)
			uint32_t c = echantillon(p, a, y);
			if (cov < 255) c = mul8(c, cov);
			uint32_t reste = 255 - (c >> 24);
			if (!reste) for (int i = 0; i < k; i++) o[i] = c;
			else for (int i = 0; i < k; i++) o[i] = c + mul8(o[i], reste);
		} else for (int i = 0; i < k; i++) {
			uint32_t c = echantillon(p, a + i, y);
			if (cov < 255) c = mul8(c, cov);
			uint32_t al = c >> 24;
			o[i] = al == 255 ? c : c + mul8(o[i], 255 - al);
		}
	}
}
void raster(Surf *s, const Path *p, const Mx *m, RectF clip, const Peint *paint, bool aliased, float gamma) {
	Rendu r = {.s = s, .paint = paint, .aliased = aliased,
		.x0 = imax((int)floorf(clip.l + 0.5f), 0), .y0 = imax((int)floorf(clip.t + 0.5f), 0),
		.x1 = imin((int)floorf(clip.r + 0.5f), s->w), .y1 = imin((int)floorf(clip.b + 0.5f), s->h)};
	if (r.x1 <= r.x0 || r.y1 <= r.y0 || !p->np || p->np > 30000) return;
	if (paint && paint->kind == 1) { float dx = paint->p1.x - paint->p0.x, dy = paint->p1.y - paint->p0.y; r.par_ligne = (dx == 0 && paint->inv.b == 0) || (dy == 0 && paint->inv.a == 0); }
	if (paint && !paint->kind) r.uni = premul(paint->c[0], paint->c[1], paint->c[2], paint->c[3] * paint->opacite);
	uint8_t lut[256];
	if (gamma != 1) { for (int i = 0; i < 256; i++) lut[i] = (uint8_t)(powf(i / 255.f, gamma) * 255 + 0.5f); r.lut = lut; }
	pthread_mutex_lock(&verrou);
	FT_Outline o;
	int nc = 0;
	for (int i = 0; i < p->n; i++) nc += p->cmd[i] == 'M';
	if (pret() && nc && !FT_Outline_New(ft, p->np, nc, &o)) {
		int np = 0, c = 0, debut = 0, k = 0;
		#define FINIT do { if (np > debut) o.contours[c++] = np - 1; debut = np; } while (0)
		for (int i = 0; i < p->n; i++) {
			int q = p->cmd[i];
			if (q == 'M') FINIT;
			int nn = q == 'C' ? 3 : q != 'Z';
			for (int j = 0; j < nn; j++, k++, np++) {
				Pt t = mx_pt(m, p->p[k].x, p->p[k].y);
				o.points[np] = v26(t.x, t.y);
				o.tags[np] = q == 'C' && j < 2 ? FT_CURVE_TAG_CUBIC : FT_CURVE_TAG_ON;
			}
		}
		FINIT;
		o.n_points = np; o.n_contours = c;
		o.flags = p->alterne ? FT_OUTLINE_EVEN_ODD_FILL : FT_OUTLINE_NONE;
		FT_Raster_Params rp = {.flags = FT_RASTER_FLAG_AA | FT_RASTER_FLAG_DIRECT | FT_RASTER_FLAG_CLIP, .gray_spans = bandes, .user = &r,
			.clip_box = {r.x0, r.y0, r.x1, r.y1}};
		if (c) FT_Outline_Render(ft, &o, &rp);
		FT_Outline_Done(ft, &o);
	}
	pthread_mutex_unlock(&verrou);
}
