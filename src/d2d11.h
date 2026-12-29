// Direct2D 1.1 (inclus par d2d1.c) : peripherique, contexte de peripherique, images partagees avec DXGI, effets courants.
// Tout est calcule par le processeur ; une surface Direct3D 11 est relue a BeginDraw et recrite a EndDraw.

// --- contexte vu depuis une cible 1.0 -------------------------------------------------------------
// QueryInterface(ID2D1DeviceContext) sur une cible de fenetre, de DC... : la table des methodes 1.0 renvoie
// vers celle de la cible (memes rangs), les methodes 1.1 recoivent l'alias et retrouvent la cible par de().
#define RT_METHODES 57
extern const uint8_t d2d_renvois[] __attribute__((visibility("hidden")));
#ifdef __x86_64__
__asm__(".pushsection .text\n.balign 32\n.globl d2d_renvois\n.hidden d2d_renvois\nd2d_renvois:\n.set d2dn,0\n.rept 57\n"
	"movq 8(%rcx),%rcx\nmovq (%rcx),%rax\njmp *d2dn*8(%rax)\n.balign 32\n.set d2dn,d2dn+1\n.endr\n.popsection");
#else
__asm__(".pushsection .text\n.balign 32\n.globl d2d_renvois\n.hidden d2d_renvois\nd2d_renvois:\n.set d2dn,0\n.rept 57\n"
	"movl 4(%esp),%eax\nmovl 4(%eax),%eax\nmovl %eax,4(%esp)\nmovl (%eax),%eax\njmp *d2dn*4(%eax)\n.balign 32\n.set d2dn,d2dn+1\n.endr\n.popsection");
#endif
static void *vt_alias[sizeof vt_ID2D1DeviceContext / sizeof *vt_ID2D1DeviceContext];
static Cible *de(void *o) { return *(void *const *const *)o == (void *const *)vt_alias ? ((Alias *)o)->c : o; }
static WINAPI HR cible_QueryInterface(Cible *c, const Guid *g, void **out) {
	if (out && g->a == 0xe8f7fe7a) {
		obj_ref(c);
		*out = c->o.vt == (void *const *)vt_ID2D1DeviceContext ? (void *)c : (void *)&c->alias;
		return S_OK;
	}
	return obj_QueryInterface(&c->o, g, out);
}
static WINAPI HR alias_QueryInterface(Alias *a, const Guid *g, void **out) { return cible_QueryInterface(a->c, g, out); }
static WINAPI uint32_t alias_AddRef(Alias *a) { return obj_AddRef(&a->c->o); }
static WINAPI uint32_t alias_Release(Alias *a) { return obj_Release(&a->c->o); }

// --- images partagees avec DXGI -------------------------------------------------------------------
static void surface_lit(Image *m) {
	if (m && m->surface) dxgi_surface_echange(m->surface, m->px, m->w, m->h, true);
}
static void surface_ecrit(Image *m) {
	if (m && m->surface) dxgi_surface_echange(m->surface, m->px, m->w, m->h, false);
}
// Source de dessin : le programme a pu la changer par Direct3D depuis la derniere fois.
static void surface_source(Image *m) { if (m && m->surface && !(m->options & 1)) surface_lit(m); }

typedef struct { Format f; float dpix, dpiy; uint32_t options; void *couleurs; } ProprImage1;
static HR image_de(Cible *c, int w, int h, const void *src, uint32_t pas, const ProprImage1 *p, Image **out) {
	uint32_t f = p && p->f.format ? p->f.format : 87;
	Image *m = image_cree(w, h, p && p->dpix > 0 ? p->dpix : c ? c->dpix : 96, p && p->dpiy > 0 ? p->dpiy : c ? c->dpiy : 96, p && p->f.alpha == 3);
	if (!m) return E_INVALIDARG;
	m->options = p ? p->options : 0;
	if (src) for (int y = 0; y < h; y++) convertit(m->px + (size_t)y * w, (const uint8_t *)src + (size_t)y * pas, w, f, m->opaque ? 3 : 1);
	*out = m;
	return S_OK;
}
static WINAPI HR dc_CreateBitmap(void *x, TailleU t, const void *src, uint32_t pas, const ProprImage1 *p, Image **out) { return image_de(de(x), t.w, t.h, src, pas, p, out); }
static WINAPI HR dc_CreateBitmapFromWic(void *x, void *src, const ProprImage1 *p, Image **out) {
	HR r = rt_CreateBitmapFromWic(de(x), src, p, out);
	if (!r && p) (*out)->options = p->options;
	return r;
}
static HR image_surface(Cible *c, void *surface, const ProprImage1 *p, Image **out) {
	int w, h;
	if (!out) return E_INVALIDARG;
	*out = NULL;
	if (!surface || !dxgi_surface_infos(surface, &w, &h)) return E_INVALIDARG;
	ProprImage1 q = {{87, 1}, c ? c->dpix : 96, c ? c->dpiy : 96, 3, NULL};
	if (p) q = *p;
	q.f.format = 87;
	HR r = image_de(c, w, h, NULL, 0, &q, out);
	if (r) return r;
	(*out)->surface = surface;
	((uint32_t (WINAPI *)(void *))VM(surface, 1))(surface);
	surface_lit(*out);
	return S_OK;
}
static WINAPI HR dc_CreateBitmapFromDxgi(void *x, void *surface, const ProprImage1 *p, Image **out) { return image_surface(de(x), surface, p, out); }
static WINAPI uint32_t bm_GetOptions(Image *m) { return m->options; }
static WINAPI HR bm_GetSurface(Image *m, void **out) {
	if (!out) return E_INVALIDARG;
	*out = m->surface;
	if (!m->surface) return E_FAIL;
	((uint32_t (WINAPI *)(void *))VM(m->surface, 1))(m->surface);
	return S_OK;
}
typedef struct { uint32_t pas; uint8_t *p; } Vue;
static WINAPI HR bm_Map(Image *m, int options, Vue *v) {
	if (!v) return E_INVALIDARG;
	surface_source(m);
	*v = (Vue){m->w * 4, (uint8_t *)m->px};
	return S_OK;
}
static WINAPI HR bm_Unmap(Image *m) { return S_OK; }
static WINAPI void bm_GetColorContext(Image *m, void **out) { *out = NULL; }

// --- la cible -------------------------------------------------------------------------------------
static void vise(Cible *c, Image *m) {
	if (c->dessine) surface_ecrit(c->image);
	obj_ref(m);
	obj_unref(c->image);
	c->image = m;
	c->s = m ? (Surf){m->px, NULL, m->w, m->h} : (Surf){0};
	c->sans_alpha = m && m->opaque;
	c->nclip = 0;
	if (c->dessine) surface_lit(m);
}
static WINAPI void dc_SetTarget(void *x, Image *m) {
	Cible *c = de(x);
	if (c->kind != C_PERIPH || c->ncouche || (m && m->o.vt != (void *const *)vt_ID2D1Bitmap1)) return;
	vise(c, m);
}
static WINAPI void dc_GetTarget(void *x, Image **out) { Cible *c = de(x); *out = c->kind == C_PERIPH ? c->image : NULL; obj_ref(*out); }

// --- effets ---------------------------------------------------------------------------------------
enum { E_FLOU, E_OMBRE, E_MATRICE, E_APLAT, E_COMPOSE, E_ROGNE, E_AFFINE, E_OPACITE, E_SATURATION, E_NB };
static const uint32_t clsid_effets[E_NB] = {0x1feb6d69, 0xc67ea361, 0x921f03d6, 0x61c23c20, 0x48fc9f51, 0xe23f7110, 0x6aa97485, 0x811d79a4, 0x5cb2d9cf};
#define ENTREES 16
typedef struct { Dobj o; int type, n; Dobj *in[ENTREES]; float p[6][20]; uint8_t taille[6]; } Effet;
typedef struct { Dobj o; Effet *e; } Sortie; // ID2D1Image d'un effet
static void effet_fin(Dobj *o) { Effet *e = (Effet *)o; for (int i = 0; i < ENTREES; i++) obj_unref(e->in[i]); }
static void sortie_fin(Dobj *o) { obj_unref(((Sortie *)o)->e); }
static HR effet_cree(const Guid *g, Effet **out) {
	static const float unite[20] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0};
	if (!g || !out) return E_INVALIDARG;
	*out = NULL;
	int type = 0;
	while (type < E_NB && clsid_effets[type] != g->a) type++;
	if (type == E_NB) {
		fprintf(stderr, "passerelle : Direct2D : effet %08x absent\n", g->a);
		return (HR)0x88990028; // D2DERR_EFFECT_IS_NOT_REGISTERED
	}
	Effet *e = dobj_new(sizeof *e, vt_ID2D1Effect, effet_fin, 0x28211a43, 0x483473d7, 0);
	e->type = type;
	e->n = type == E_APLAT ? 0 : type == E_COMPOSE ? 2 : 1;
	#define P(i, k, v) e->p[i][k] = v, e->taille[i] = imax(e->taille[i], (k + 1) * 4)
	if (type == E_FLOU) { P(0, 0, 3); e->taille[1] = e->taille[2] = 4; }
	if (type == E_OMBRE) { P(0, 0, 3); P(1, 3, 1); e->taille[2] = 4; }
	if (type == E_COMPOSE) e->taille[0] = 4;
	if (type == E_MATRICE) { memcpy(e->p[0], unite, sizeof unite); e->taille[0] = 80; int un = 1; memcpy(e->p[1], &un, 4); e->taille[1] = e->taille[2] = 4; }
	if (type == E_APLAT) P(0, 3, 1);
	if (type == E_ROGNE) { P(0, 0, -3.4e38f); P(0, 1, -3.4e38f); P(0, 2, 3.4e38f); P(0, 3, 3.4e38f); e->taille[1] = 4; }
	if (type == E_AFFINE) { int un = 1; memcpy(e->p[0], &un, 4); e->taille[0] = e->taille[1] = e->taille[3] = 4; P(2, 0, 1); P(2, 3, 1); e->taille[2] = 24; }
	if (type == E_OPACITE) P(0, 0, 1);
	if (type == E_SATURATION) P(0, 0, 0.5f);
	#undef P
	*out = e;
	return S_OK;
}
static WINAPI HR dc_CreateEffect(void *x, const Guid *g, Effet **out) { return effet_cree(g, out); }
static WINAPI HR ef_SetValue(Effet *e, uint32_t i, int type, const void *d, uint32_t n) {
	if (i >= 0x80000000) return S_OK; // proprietes systeme : cache, precision
	if (i >= 6 || !e->taille[i] || !d || n > sizeof e->p[0]) return E_INVALIDARG;
	memcpy(e->p[i], d, n);
	return S_OK;
}
static WINAPI HR ef_GetValue(Effet *e, uint32_t i, int type, void *d, uint32_t n) {
	if (i >= 6 || !e->taille[i] || !d || n < e->taille[i]) return E_INVALIDARG;
	memcpy(d, e->p[i], e->taille[i]);
	return S_OK;
}
static WINAPI uint32_t ef_GetValueSize(Effet *e, uint32_t i) { return i < 6 ? e->taille[i] : 0; }
static WINAPI uint32_t ef_GetPropertyCount(Effet *e) { int n = 0; while (n < 6 && e->taille[n]) n++; return n; }
static WINAPI void ef_SetInput(Effet *e, uint32_t i, Dobj *m, BOOL invalide) {
	if (i >= (uint32_t)e->n) return;
	obj_ref(m);
	obj_unref(e->in[i]);
	e->in[i] = m;
}
static WINAPI HR ef_SetInputCount(Effet *e, uint32_t n) {
	if (e->type != E_COMPOSE || n < 1 || n > ENTREES) return E_INVALIDARG;
	for (uint32_t i = n; i < ENTREES; i++) { obj_unref(e->in[i]); e->in[i] = NULL; }
	e->n = n;
	return S_OK;
}
static WINAPI uint32_t ef_GetInputCount(Effet *e) { return e->n; }
static WINAPI void ef_GetInput(Effet *e, uint32_t i, Dobj **out) { *out = i < (uint32_t)e->n ? e->in[i] : NULL; obj_ref(*out); }
static WINAPI void ef_GetOutput(Effet *e, Sortie **out) {
	Sortie *s = dobj_new(sizeof *s, vt_ID2D1Image, sortie_fin, 0x65019f75, 0x2cd90691, 0);
	s->e = e;
	obj_ref(e);
	*out = s;
}

// Une image intermediaire : points premultiplies et place, en pixels, dans le repere de l'image.
typedef struct { uint32_t *px; int x, y, w, h; bool infini; } Rendu;
typedef struct { int l, t, r, b; } Boite;
static Rendu rendu_vide(int x, int y, int w, int h) {
	if (w < 0 || h < 0 || w > 8192 || h > 8192) w = h = 0;
	return (Rendu){calloc((size_t)imax(w, 1) * imax(h, 1), 4), x, y, w, h, false};
}
static inline uint32_t pixel(const Rendu *r, int x, int y) { // hors de l'image : transparent
	x -= r->x; y -= r->y;
	return x >= 0 && y >= 0 && x < r->w && y < r->h ? r->px[(size_t)y * r->w + x] : 0;
}
static uint32_t assemble(const float *c) { // a, r, v, b entre 0 et 255
	uint32_t v = 0;
	for (int k = 0; k < 4; k++) v |= (uint32_t)(fminf(fmaxf(c[k], 0), 255) + 0.5f) << (24 - 8 * k);
	return v;
}
// Les compositions de D2D1_COMPOSITE_MODE, sur des points premultiplies.
static uint32_t compose(uint32_t s, uint32_t d, int mode) {
	uint32_t sa = s >> 24, da = d >> 24, r = 0, fs = 0, fd = 0;
	switch (mode) {
		case 0: fs = 255; fd = 255 - sa; break;
		case 1: fs = 255 - da; fd = 255; break;
		case 2: fs = da; break;
		case 3: fd = sa; break;
		case 4: fs = 255 - da; break;
		case 5: fd = 255 - sa; break;
		case 6: fs = da; fd = 255 - sa; break;
		case 7: fs = 255 - da; fd = sa; break;
		case 8: fs = 255 - da; fd = 255 - sa; break;
		case 9: fs = fd = 255; break;
		case 12: for (int b = 0; b < 24; b += 8) { int sc = s >> b & 255, dc = d >> b & 255; r |= (uint32_t)imin(255, mul8(sc, 255 - dc) + mul8(dc, 255 - sa)) << b; } return r | da << 24;
		default: return s; // copie
	}
	for (int b = 0; b < 32; b += 8) r |= (uint32_t)imin(255, mul8(s >> b & 255, fs) + mul8(d >> b & 255, fd)) << b;
	return r;
}
// Flou gaussien, une direction a la fois ; au-dela d'un ecart de 6 points, trois moyennes glissantes.
static void flou_ligne(float *v, float *t, int n, int pas, float ecart, bool dur) {
	for (int i = 0; i < n; i++) memcpy(t + 4 * i, v + (size_t)pas * i * 4, 16);
	#define LU(k) ((k) >= 0 && (k) < n ? t + 4 * (k) : dur ? t + 4 * iclamp(k, 0, n - 1) : zero)
	static const float zero[4];
	if (ecart <= 6) {
		int r = (int)ceilf(ecart * 3);
		float noyau[40], somme = 0;
		for (int k = 0; k <= r; k++) somme += (k ? 2 : 1) * (noyau[k] = expf(-k * k / (2 * ecart * ecart)));
		for (int i = 0; i < n; i++) {
			float c[4] = {0};
			for (int k = -r; k <= r; k++) { const float *s = LU(i + k); float q = noyau[abs(k)] / somme; for (int b = 0; b < 4; b++) c[b] += s[b] * q; }
			memcpy(v + (size_t)pas * i * 4, c, 16);
		}
		return;
	}
	int r = (int)(sqrtf(4 * ecart * ecart + 1) - 1) / 2; // trois largeurs 2r+1 : variance r(r+1)
	for (int passe = 0; passe < 3; passe++) {
		float c[4] = {0};
		for (int k = -r; k <= r; k++) { const float *s = LU(k); for (int b = 0; b < 4; b++) c[b] += s[b]; }
		for (int i = 0; i < n; i++) {
			for (int b = 0; b < 4; b++) v[(size_t)pas * i * 4 + b] = c[b] / (2 * r + 1);
			const float *e = LU(i + r + 1), *s = LU(i - r);
			for (int b = 0; b < 4; b++) c[b] += e[b] - s[b];
		}
		if (passe < 2) for (int i = 0; i < n; i++) memcpy(t + 4 * i, v + (size_t)pas * i * 4, 16);
	}
	#undef LU
}
static Rendu flou(const Rendu *e, float ecart, bool dur) {
	ecart = fminf(fmaxf(ecart, 0), 250);
	int m = dur ? 0 : (int)ceilf(ecart * 3);
	Rendu o = rendu_vide(e->x - m, e->y - m, e->w + 2 * m, e->h + 2 * m);
	size_t n = (size_t)o.w * o.h;
	float *v = malloc((n + 1) * 16), *t = malloc((size_t)(imax(o.w, o.h) + 1) * 16);
	for (int y = 0; y < o.h; y++) for (int x = 0; x < o.w; x++) {
		uint32_t p = pixel(e, o.x + x, o.y + y);
		for (int k = 0; k < 4; k++) v[((size_t)y * o.w + x) * 4 + k] = p >> (24 - 8 * k) & 255;
	}
	if (ecart > 0.05f && n) {
		for (int y = 0; y < o.h; y++) flou_ligne(v + (size_t)y * o.w * 4, t, o.w, 1, ecart, dur);
		for (int x = 0; x < o.w; x++) flou_ligne(v + (size_t)x * 4, t, o.h, o.w, ecart, dur);
	}
	for (size_t i = 0; i < n; i++) o.px[i] = assemble(v + i * 4);
	free(v); free(t);
	return o;
}
// lim : la zone utile (pour les aplats, sans bord) ; ech : pixels par point independant.
static Rendu evalue(Dobj *m, Boite lim, float ech, int prof) {
	if (!m || prof > 32) return rendu_vide(0, 0, 0, 0);
	if (m->vt == (void *const *)vt_ID2D1Bitmap1) {
		Image *i = (Image *)m;
		surface_source(i);
		Rendu o = rendu_vide(0, 0, i->w, i->h);
		memcpy(o.px, i->px, (size_t)o.w * o.h * 4);
		return o;
	}
	if (m->vt != (void *const *)vt_ID2D1Image) return rendu_vide(0, 0, 0, 0);
	Effet *e = ((Sortie *)m)->e;
	Rendu o;
	if (e->type == E_APLAT) {
		o = rendu_vide(lim.l, lim.t, lim.r - lim.l, lim.b - lim.t);
		float a = fminf(fmaxf(e->p[0][3], 0), 1);
		float c[4] = {a * 255, e->p[0][0] * a * 255, e->p[0][1] * a * 255, e->p[0][2] * a * 255};
		for (size_t i = 0, n = (size_t)o.w * o.h; i < n; i++) o.px[i] = assemble(c);
		o.infini = true;
		return o;
	}
	int ecart_lim = e->type == E_FLOU || e->type == E_OMBRE ? (int)ceilf(fminf(e->p[0][0] * ech, 250) * 3) : 0;
	Boite large = {lim.l - ecart_lim, lim.t - ecart_lim, lim.r + ecart_lim, lim.b + ecart_lim};
	if (e->type == E_COMPOSE) {
		int mode;
		memcpy(&mode, e->p[0], 4);
		o = evalue(e->in[0], lim, ech, prof + 1);
		for (int k = 1; k < e->n; k++) {
			Rendu s = evalue(e->in[k], lim, ech, prof + 1);
			int l = imin(o.x, s.x), t = imin(o.y, s.y);
			Rendu u = rendu_vide(l, t, imax(o.x + o.w, s.x + s.w) - l, imax(o.y + o.h, s.y + s.h) - t);
			for (int y = 0; y < u.h; y++) for (int x = 0; x < u.w; x++)
				u.px[(size_t)y * u.w + x] = compose(pixel(&s, l + x, t + y), pixel(&o, l + x, t + y), mode);
			u.infini = o.infini || s.infini;
			free(o.px); free(s.px);
			o = u;
		}
		return o;
	}
	Rendu s = evalue(e->in[0], large, ech, prof + 1);
	bool sans_fin = s.infini;
	switch (e->type) {
	case E_FLOU: {
		int bord;
		memcpy(&bord, e->p[2], 4);
		o = flou(&s, e->p[0][0] * ech, bord == 1 || sans_fin);
		break;
	}
	case E_OMBRE: {
		float a = fminf(fmaxf(e->p[1][3], 0), 1);
		for (size_t i = 0, n = (size_t)s.w * s.h; i < n; i++) {
			float q = (s.px[i] >> 24) * a;
			float c[4] = {q, e->p[1][0] * q, e->p[1][1] * q, e->p[1][2] * q};
			s.px[i] = assemble(c);
		}
		o = flou(&s, e->p[0][0] * ech, false);
		break;
	}
	case E_MATRICE: case E_SATURATION: case E_OPACITE: {
		float t[20] = {0};
		int alpha = 1;
		if (e->type == E_MATRICE) { memcpy(t, e->p[0], sizeof t); memcpy(&alpha, e->p[1], 4); }
		else if (e->type == E_SATURATION) {
			float q = fminf(fmaxf(e->p[0][0], 0), 1);
			const float m1[20] = {0.213f + 0.787f * q, 0.213f - 0.213f * q, 0.213f - 0.213f * q, 0, 0.715f - 0.715f * q, 0.715f + 0.285f * q, 0.715f - 0.715f * q, 0,
				0.072f - 0.072f * q, 0.072f - 0.072f * q, 0.072f + 0.928f * q, 0, 0, 0, 0, 1, 0, 0, 0, 0};
			memcpy(t, m1, sizeof t);
		}
		float op = e->type == E_OPACITE ? fminf(fmaxf(e->p[0][0], 0), 1) : 1;
		for (size_t i = 0, n = (size_t)s.w * s.h; i < n; i++) {
			uint32_t p = s.px[i];
			if (e->type == E_OPACITE) { s.px[i] = 0; for (int b = 0; b < 32; b += 8) s.px[i] |= (uint32_t)((p >> b & 255) * op + 0.5f) << b; continue; }
			float a = (p >> 24) / 255.f, d = alpha == 1 && a > 0 ? 1 / (a * 255) : 1 / 255.f;
			float v[5] = {(p >> 16 & 255) * d, (p >> 8 & 255) * d, (p & 255) * d, a, 1}, r[4];
			for (int k = 0; k < 4; k++) { r[k] = 0; for (int j = 0; j < 5; j++) r[k] += v[j] * t[j * 4 + k]; r[k] = fminf(fmaxf(r[k], 0), 1); }
			float c[4] = {r[3] * 255, r[0] * r[3] * 255, r[1] * r[3] * 255, r[2] * r[3] * 255};
			s.px[i] = assemble(c);
		}
		return s;
	}
	case E_ROGNE: {
		const float *r = e->p[0];
		#define COTE(v) (int)floorf(fminf(fmaxf((v) * ech, -30000), 30000) + 0.5f)
		int l = imax(s.x, COTE(r[0])), t = imax(s.y, COTE(r[1])), d = imin(s.x + s.w, COTE(r[2])), b = imin(s.y + s.h, COTE(r[3]));
		#undef COTE
		o = rendu_vide(l, t, imax(d - l, 0), imax(b - t, 0));
		for (int y = 0; y < o.h; y++) for (int x = 0; x < o.w; x++) o.px[(size_t)y * o.w + x] = pixel(&s, l + x, t + y);
		break;
	}
	case E_AFFINE: {
		int interp;
		memcpy(&interp, e->p[0], 4);
		Mx m = {e->p[2][0], e->p[2][1], e->p[2][2], e->p[2][3], e->p[2][4] * ech, e->p[2][5] * ech}, inv;
		Path p = {0};
		path_rect(&p, (RectF){s.x, s.y, s.x + s.w, s.y + s.h});
		RectF r;
		if (!mx_inverse(m, &inv) || !s.w || !s.h || !path_bounds(&p, &m, &r)) { path_free(&p); o = rendu_vide(0, 0, 0, 0); break; }
		int l = (int)floorf(r.l), t = (int)floorf(r.t);
		o = rendu_vide(l, t, (int)ceilf(r.r) - l, (int)ceilf(r.b) - t);
		m.e -= l; m.f -= t;
		mx_inverse(m, &inv);
		Peint pt = {.kind = 3, .opacite = 1, .inv = mx_mul(inv, (Mx){1, 0, 0, 1, -s.x, -s.y}), .px = s.px, .w = s.w, .h = s.h, .proche = !interp, .borne = {0, 0, s.w, s.h}};
		Surf so = {o.px, NULL, o.w, o.h};
		raster(&so, &p, &m, (RectF){0, 0, o.w, o.h}, &pt, false, 1);
		path_free(&p);
		break;
	}
	default:
		return s;
	}
	o.infini = sans_fin;
	free(s.px);
	return o;
}

// Met un rendu dans la cible : son pixel (0, 0) tombe sur le point origine (independant du materiel).
static void depose(Cible *c, const Rendu *r, Pt origine, int interp, int mode) {
	if ((!r->w || !r->h) && (!mode || mode == 12)) return;
	float k = c->unites == 1 ? 1 : c->dpix / 96, ky = c->unites == 1 ? 1 : c->dpiy / 96;
	Mx m = appareil(c), inv;
	if (!mx_inverse(m, &inv)) return;
	RectF d = {origine.x + r->x / k, origine.y + r->y / ky, origine.x + (r->x + r->w) / k, origine.y + (r->y + r->h) / ky};
	Peint pt = {.kind = 3, .opacite = 1, .inv = mx_mul(inv, (Mx){k, 0, 0, ky, -d.l * k, -d.t * ky}), .px = r->px, .w = r->w, .h = r->h, .proche = !interp, .borne = {0, 0, r->w, r->h}};
	Path p = {0};
	path_rect(&p, d);
	if (!mode) raster(&c->s, &p, &m, zone(c), &pt, c->aa == 1, 1);
	else if (c->s.px) {
		Surf s = {calloc((size_t)imax(c->s.w, 1) * imax(c->s.h, 1), 4), NULL, c->s.w, c->s.h};
		raster(&s, &p, &m, zone(c), &pt, true, 1);
		// comme Windows (mesure) : la formule vaut aussi la ou l'image est transparente ou absente, copie bornee comprise
		RectF z = zone(c);
		for (int y = imax((int)z.t, 0); y < imin((int)ceilf(z.b), c->s.h); y++) for (int x = imax((int)z.l, 0); x < imin((int)ceilf(z.r), c->s.w); x++) {
			size_t i = (size_t)y * c->s.w + x;
			c->s.px[i] = compose(s.px[i], c->s.px[i], mode);
		}
		free(s.px);
	}
	path_free(&p);
}
// La partie du repere de l'image qui peut se voir dans la cible.
static Boite visible(const Cible *c, Pt origine) {
	float k = c->unites == 1 ? 1 : c->dpix / 96, ky = c->unites == 1 ? 1 : c->dpiy / 96;
	Mx m = appareil(c), inv;
	RectF r = {0, 0, 0, 0};
	if (mx_inverse(m, &inv)) {
		Path p = {0};
		path_rect(&p, zone(c));
		path_bounds(&p, &inv, &r);
		path_free(&p);
	}
	#define COTE(v) (int)fminf(fmaxf(v, -8000), 8000)
	Boite b = {COTE(floorf((r.l - origine.x) * k)), COTE(floorf((r.t - origine.y) * ky)), COTE(ceilf((r.r - origine.x) * k)), COTE(ceilf((r.b - origine.y) * ky))};
	#undef COTE
	b.r = imin(b.r, b.l + 4096); b.b = imin(b.b, b.t + 4096);
	return b;
}
static WINAPI void dc_DrawImage(void *x, Dobj *image, const Pt *decalage, const RectF *partie, int interp, int mode) {
	Cible *c = de(x);
	if (!image) return;
	float k = c->unites == 1 ? 1 : c->dpix / 96, ky = c->unites == 1 ? 1 : c->dpiy / 96;
	Pt o = decalage ? *decalage : (Pt){0, 0};
	if (partie) { o.x -= partie->l; o.y -= partie->t; }
	Boite lim = visible(c, o);
	if (partie) lim = (Boite){(int)floorf(partie->l * k), (int)floorf(partie->t * ky), (int)ceilf(partie->r * k), (int)ceilf(partie->b * ky)};
	Rendu r = evalue(image, lim, k, 0);
	if (partie) {
		Rendu q = rendu_vide(lim.l, lim.t, lim.r - lim.l, lim.b - lim.t);
		for (int y = 0; y < q.h; y++) for (int i = 0; i < q.w; i++) q.px[(size_t)y * q.w + i] = pixel(&r, q.x + i, q.y + y);
		free(r.px);
		r = q;
	}
	depose(c, &r, o, interp, mode);
	free(r.px);
}
static HR bornes_image(Cible *c, Dobj *image, bool monde, RectF *r) {
	if (!image || !r) return E_INVALIDARG;
	float k = c->unites == 1 ? 1 : c->dpix / 96, ky = c->unites == 1 ? 1 : c->dpiy / 96;
	Rendu o = evalue(image, (Boite){0, 0, 1, 1}, k, 0);
	*r = o.infini ? (RectF){-3.4e38f, -3.4e38f, 3.4e38f, 3.4e38f} : (RectF){o.x / k, o.y / ky, (o.x + o.w) / k, (o.y + o.h) / ky};
	if (monde && !o.infini) {
		Path p = {0};
		path_rect(&p, *r);
		path_bounds(&p, &c->monde, r);
		path_free(&p);
	}
	free(o.px);
	return S_OK;
}
static WINAPI HR dc_GetImageLocalBounds(void *x, Dobj *image, RectF *r) { return bornes_image(de(x), image, false, r); }
static WINAPI HR dc_GetImageWorldBounds(void *x, Dobj *image, RectF *r) { return bornes_image(de(x), image, true, r); }

// --- le reste du contexte -------------------------------------------------------------------------
static WINAPI void dc_DrawBitmap(void *x, Image *m, const RectF *dest, float opacite, int interp, const RectF *src, const void *perspective) {
	rt_DrawBitmap(de(x), m, dest, opacite, interp != 0, src);
}
// La brosse a travers l'alpha d'une image.
static void masque(Cible *c, Image *m, const Brosse *br, const RectF *dest, const RectF *src) {
	if (!m || !br || !c->s.px) return;
	surface_source(m);
	RectF s = src ? *src : (RectF){0, 0, m->w * 96 / m->dpix, m->h * 96 / m->dpiy};
	RectF d = dest ? *dest : (RectF){0, 0, s.r - s.l, s.b - s.t};
	if (d.r <= d.l || d.b <= d.t || s.r <= s.l || s.b <= s.t) return;
	Mx mx = appareil(c), inv;
	if (!mx_inverse(mx, &inv)) return;
	Surf t = {calloc((size_t)imax(c->s.w, 1) * imax(c->s.h, 1), 4), NULL, c->s.w, c->s.h};
	Peint pt = peinture(br, &mx);
	AVEC_CHEMIN(path_rect(&p, d), raster(&t, &p, &mx, zone(c), &pt, c->aa == 1, 1));
	float kx = (s.r - s.l) / (d.r - d.l) * m->dpix / 96, ky = (s.b - s.t) / (d.b - d.t) * m->dpiy / 96;
	for (int y = 0; y < c->s.h; y++) for (int i = 0; i < c->s.w; i++) {
		size_t n = (size_t)y * c->s.w + i;
		if (!t.px[n]) continue;
		Pt u = mx_pt(&inv, i + 0.5f, y + 0.5f);
		int mi = (int)floorf(s.l * m->dpix / 96 + (u.x - d.l) * kx), mj = (int)floorf(s.t * m->dpiy / 96 + (u.y - d.t) * ky);
		uint32_t a = mi >= 0 && mj >= 0 && mi < m->w && mj < m->h ? m->px[(size_t)mj * m->w + mi] >> 24 : 0, v = 0;
		for (int b = 0; b < 32; b += 8) v |= (uint32_t)mul8(t.px[n] >> b & 255, a) << b;
		c->s.px[n] = compose(v, c->s.px[n], 0);
	}
	free(t.px);
}
static WINAPI void rt_FillOpacityMask(Cible *c, Image *m, Brosse *br, int contenu, const RectF *dest, const RectF *src) { masque(c, m, br, dest, src); }
static WINAPI void dc_FillOpacityMask(void *x, Image *m, Brosse *br, const RectF *dest, const RectF *src) { masque(de(x), m, br, dest, src); }
static WINAPI void dc_PushLayer(void *x, const ProprCouche *p, void *couche) { rt_PushLayer(de(x), p, couche); }
static WINAPI void dc_DrawGlyphRun(void *x, Pt o, const Suite *s, const void *desc, Brosse *br, int mesure) { rt_DrawGlyphRun(de(x), o, s, br, mesure); }
static WINAPI HR dc_CreateStops(void *x, const Arret *s, uint32_t n, int avant, int apres, int precision, int mode, int interp, Arrets **out) {
	return rt_CreateStops(de(x), s, n, apres == 2 ? 1 : 0, mode, out);
}
typedef struct { uint32_t ex, ey, interp; } ProprImageBrosse;
static WINAPI HR dc_CreateBitmapBrush(void *x, Image *m, const ProprImageBrosse *pi, const ProprBrosse *pb, Brosse **out) {
	ProprImage q = {0, 0, 1};
	if (pi) q = (ProprImage){pi->ex, pi->ey, pi->interp != 0};
	return rt_CreateBitmapBrush(de(x), m, &q, pb, out);
}
static WINAPI BOOL dc_IsDxgiFormat(void *x, uint32_t f) { return f == 87 || f == 28 || f == 88 || f == 65; }
static WINAPI BOOL dc_IsPrecision(void *x, int p) { return 1; }
static WINAPI void dc_SetControls(void *x, const void *p) {}
static WINAPI void dc_GetControls(void *x, uint32_t *p) { p[0] = 0; p[1] = p[2] = 1024; }
static WINAPI void dc_SetBlend(void *x, int v) { de(x)->melange = v; }
static WINAPI int dc_GetBlend(void *x) { return de(x)->melange; }
static WINAPI void dc_SetUnits(void *x, int v) { de(x)->unites = v; }
static WINAPI int dc_GetUnits(void *x) { return de(x)->unites; }
static WINAPI HR dc_InvalidateRect(void *x, void *e, uint32_t i, const RectF *r) { return S_OK; }

// --- peripherique ---------------------------------------------------------------------------------
typedef struct { Dobj o; void *dxgi; uint64_t memoire; } Periph;
static void periph_fin(Dobj *o) { void *d = ((Periph *)o)->dxgi; if (d) ((uint32_t (WINAPI *)(void *))VM(d, 2))(d); }
static HR periph_cree(void *dxgi, Periph **out) {
	if (!out) return E_INVALIDARG;
	*out = NULL;
	if (!dxgi) return E_INVALIDARG;
	Periph *p = dobj_new(sizeof *p, vt_ID2D1Device, periph_fin, 0x47dd575d, 0x2cd90691, 0);
	p->dxgi = dxgi;
	((uint32_t (WINAPI *)(void *))VM(dxgi, 1))(dxgi);
	*out = p;
	return S_OK;
}
static HR contexte_cree(Periph *p, Cible **out) {
	Cible *c = cible(vt_ID2D1DeviceContext, 0xe8f7fe7a, C_PERIPH, NULL);
	c->periph = &p->o;
	obj_ref(p);
	*out = c;
	return S_OK;
}
static WINAPI HR pe_CreateDeviceContext(Periph *p, int options, Cible **out) { return out ? contexte_cree(p, out) : E_INVALIDARG; }
static WINAPI void pe_SetMax(Periph *p, uint64_t v) { p->memoire = v; }
static WINAPI uint64_t pe_GetMax(Periph *p) { return p->memoire; }
static WINAPI void pe_Clear(Periph *p, uint32_t ms) {}
static WINAPI void dc_GetDevice(void *x, Dobj **out) { Cible *c = de(x); *out = c->periph; obj_ref(c->periph); }
static WINAPI HR f_CreateDevice(Dobj *f, void *dxgi, Periph **out) { return periph_cree(dxgi, out); }
// Cible posee directement sur une surface DXGI (Direct2D 1.0 et Direct3D).
static WINAPI HR f_CreateDxgiTarget(Dobj *f, void *surface, const ProprCible *p, Cible **out) {
	Image *m;
	if (!out) return E_INVALIDARG;
	*out = NULL;
	ProprImage1 q = {{87, p && p->f.alpha == 3 ? 3 : 1}, p && p->dpix > 0 ? p->dpix : 96, p && p->dpiy > 0 ? p->dpiy : 96, 3, NULL};
	HR r = image_surface(NULL, surface, &q, &m);
	if (r) return r;
	Cible *c = cible(vt_ID2D1DeviceContext, 0xe8f7fe7a, C_PERIPH, p);
	vise(c, m);
	obj_unref(m);
	*out = c;
	return S_OK;
}

static void tables11(void) {
	#define D(i, m, f) METHODE(i, m, f)
	COM(ID2D1Device); COM(ID2D1DeviceContext); COM(ID2D1Image); COM(ID2D1Effect);
	D(ID2D1Factory1, CreateDevice, f_CreateDevice); D(ID2D1Factory1, CreateDxgiSurfaceRenderTarget, f_CreateDxgiTarget);
	D(ID2D1Device, GetFactory, get_factory); D(ID2D1Device, CreateDeviceContext, pe_CreateDeviceContext); D(ID2D1Device, SetMaximumTextureMemory, pe_SetMax);
	D(ID2D1Device, GetMaximumTextureMemory, pe_GetMax); D(ID2D1Device, ClearResources, pe_Clear);
	// les methodes 1.0 du contexte sont celles des cibles
	memcpy(vt_ID2D1DeviceContext + 3, vt_ID2D1BitmapRenderTarget + 3, (RT_METHODES - 3) * sizeof(void *));
	METHODE(ID2D1DeviceContext, QueryInterface, cible_QueryInterface);
	METHODE(ID2D1HwndRenderTarget, QueryInterface, cible_QueryInterface); METHODE(ID2D1DCRenderTarget, QueryInterface, cible_QueryInterface);
	METHODE(ID2D1BitmapRenderTarget, QueryInterface, cible_QueryInterface);
	#define DC_(m, f) D(ID2D1DeviceContext, m, f)
	DC_(CreateBitmap_, dc_CreateBitmap); DC_(CreateBitmapFromWicBitmap_, dc_CreateBitmapFromWic); DC_(CreateBitmapFromDxgiSurface, dc_CreateBitmapFromDxgi);
	DC_(CreateEffect, dc_CreateEffect); DC_(CreateGradientStopCollection_, dc_CreateStops); DC_(CreateBitmapBrush_, dc_CreateBitmapBrush);
	DC_(IsDxgiFormatSupported, dc_IsDxgiFormat); DC_(IsBufferPrecisionSupported, dc_IsPrecision); DC_(GetImageLocalBounds, dc_GetImageLocalBounds);
	DC_(GetImageWorldBounds, dc_GetImageWorldBounds); DC_(GetDevice, dc_GetDevice); DC_(SetTarget, dc_SetTarget); DC_(GetTarget, dc_GetTarget);
	DC_(SetRenderingControls, dc_SetControls); DC_(GetRenderingControls, dc_GetControls); DC_(SetPrimitiveBlend, dc_SetBlend); DC_(GetPrimitiveBlend, dc_GetBlend);
	DC_(SetUnitMode, dc_SetUnits); DC_(GetUnitMode, dc_GetUnits); DC_(DrawGlyphRun_, dc_DrawGlyphRun); DC_(DrawImage, dc_DrawImage); DC_(DrawBitmap_, dc_DrawBitmap);
	DC_(PushLayer_, dc_PushLayer); DC_(InvalidateEffectInputRectangle, dc_InvalidateRect); DC_(FillOpacityMask_, dc_FillOpacityMask);
	D(ID2D1Image, GetFactory, get_factory);
	#define EF(m, f) D(ID2D1Effect, m, f)
	EF(SetValue, ef_SetValue); EF(GetValue, ef_GetValue); EF(GetValueSize, ef_GetValueSize); EF(GetPropertyCount, ef_GetPropertyCount);
	EF(SetInput, ef_SetInput); EF(SetInputCount, ef_SetInputCount); EF(GetInput, ef_GetInput); EF(GetInputCount, ef_GetInputCount); EF(GetOutput, ef_GetOutput);
	// l'alias : renvois vers la cible pour les methodes 1.0, methodes 1.1 partagees
	memcpy(vt_alias, vt_ID2D1DeviceContext, sizeof vt_alias);
	vt_alias[0] = (void *)alias_QueryInterface; vt_alias[1] = (void *)alias_AddRef; vt_alias[2] = (void *)alias_Release;
	for (int i = 3; i < RT_METHODES; i++) vt_alias[i] = (void *)(d2d_renvois + 32 * i);
}
W(HR, D2D1CreateDevice, void *dxgi, const void *p, Periph **out) {
	d2d_demarre();
	return periph_cree(dxgi, out);
}
W(HR, D2D1CreateDeviceContext, void *surface, const void *p, Cible **out) {
	void *dxgi = NULL;
	d2d_demarre();
	if (!out) return E_INVALIDARG;
	*out = NULL;
	Image *m;
	HR r = image_surface(NULL, surface, NULL, &m);
	if (r) return r;
	static const Guid iid = {0x54ec77fa, 0x1377, 0x44e6, {0x8c, 0x32, 0x88, 0xfd, 0x5f, 0x44, 0xc8, 0x4c}}; // IDXGIDevice
	((HR (WINAPI *)(void *, const Guid *, void **))VM(surface, 7))(surface, &iid, &dxgi);
	Periph *pe;
	r = periph_cree(dxgi, &pe);
	if (!r) { contexte_cree(pe, out); vise(*out, m); obj_unref(pe); }
	if (dxgi) ((uint32_t (WINAPI *)(void *))VM(dxgi, 2))(dxgi);
	obj_unref(m);
	return r;
}
