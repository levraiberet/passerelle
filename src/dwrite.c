// DirectWrite : formats, mise en page (retours a la ligne, alignements, coupure), mesures et tests de position,
// polices. Nos polices tiennent lieu de celles de Windows : Selawik a les chasses de Segoe UI, les hauteurs de ligne
// annoncees sont celles de Segoe UI et de Consolas pour que les mises en page tombent juste.
#include "d2d.h"
#include <ft2build.h>
#include FT_FREETYPE_H
#include FT_OUTLINE_H

enum { P_REG, P_GRAS, P_MONO, P_N };
// tables : index K_, talons, puis une table par interface (d2dvt.h)
#define VT_IDWriteFactory
#define VT_IDWriteTextFormat
#define VT_IDWriteTextLayout
#define VT_IDWriteFontCollection
#define VT_IDWriteFontFamily
#define VT_IDWriteFont
#define VT_IDWriteFontFace
#define VT_IDWriteLocalizedStrings
#define VT_IDWriteInlineObject
#define VT_IDWriteRenderingParams
#define VT_IDWriteTypography
#define VT_IDWriteGdiInterop
#define V(i, m, n) K_##i##_##m,
enum {
#include "d2dvt.h"
};
#undef V
#define V(i, m, n) TALON(i, m, n)
#include "d2dvt.h"
#undef V
#undef VT_IDWriteFactory
#undef VT_IDWriteTextFormat
#undef VT_IDWriteTextLayout
#undef VT_IDWriteFontCollection
#undef VT_IDWriteFontFamily
#undef VT_IDWriteFont
#undef VT_IDWriteFontFace
#undef VT_IDWriteLocalizedStrings
#undef VT_IDWriteInlineObject
#undef VT_IDWriteRenderingParams
#undef VT_IDWriteTypography
#undef VT_IDWriteGdiInterop
#define V(i, m, n) (void *)s_##i##_##m,
static void *vt_IDWriteFactory[] = {
#define VT_IDWriteFactory
#include "d2dvt.h"
#undef VT_IDWriteFactory
};
static void *vt_IDWriteTextFormat[] = {
#define VT_IDWriteTextFormat
#include "d2dvt.h"
#undef VT_IDWriteTextFormat
};
static void *vt_IDWriteTextLayout[] = {
#define VT_IDWriteTextLayout
#include "d2dvt.h"
#undef VT_IDWriteTextLayout
};
static void *vt_IDWriteFontCollection[] = {
#define VT_IDWriteFontCollection
#include "d2dvt.h"
#undef VT_IDWriteFontCollection
};
static void *vt_IDWriteFontFamily[] = {
#define VT_IDWriteFontFamily
#include "d2dvt.h"
#undef VT_IDWriteFontFamily
};
static void *vt_IDWriteFont[] = {
#define VT_IDWriteFont
#include "d2dvt.h"
#undef VT_IDWriteFont
};
static void *vt_IDWriteFontFace[] = {
#define VT_IDWriteFontFace
#include "d2dvt.h"
#undef VT_IDWriteFontFace
};
static void *vt_IDWriteLocalizedStrings[] = {
#define VT_IDWriteLocalizedStrings
#include "d2dvt.h"
#undef VT_IDWriteLocalizedStrings
};
static void *vt_IDWriteInlineObject[] = {
#define VT_IDWriteInlineObject
#include "d2dvt.h"
#undef VT_IDWriteInlineObject
};
static void *vt_IDWriteRenderingParams[] = {
#define VT_IDWriteRenderingParams
#include "d2dvt.h"
#undef VT_IDWriteRenderingParams
};
static void *vt_IDWriteTypography[] = {
#define VT_IDWriteTypography
#include "d2dvt.h"
#undef VT_IDWriteTypography
};
static void *vt_IDWriteGdiInterop[] = {
#define VT_IDWriteGdiInterop
#include "d2dvt.h"
#undef VT_IDWriteGdiInterop
};
#undef V

// --- polices --------------------------------------------------------------------------------------
static FT_Library ft;
static FT_Face faces[P_N];
static pthread_mutex_t verrou = PTHREAD_MUTEX_INITIALIZER;
static FT_Face face_ft(int i) { // verrou tenu
	static const char *const noms[P_N] = {"ui.ttf", "ui-bold.ttf", "mono.ttf"};
	if (!ft && FT_Init_FreeType(&ft)) return NULL;
	if (!faces[i]) {
		const char *dossier_polices(void); // fenetre.c
		char p[1200];
		snprintf(p, sizeof p, "%s/%s", dossier_polices(), noms[i]);
		if (FT_New_Face(ft, p, 0, &faces[i])) faces[i] = NULL;
	}
	return faces[i];
}
static uint32_t glyphe_de(int face, uint32_t cp) {
	pthread_mutex_lock(&verrou);
	FT_Face f = face_ft(face);
	uint32_t g = f ? FT_Get_Char_Index(f, cp) : 0;
	pthread_mutex_unlock(&verrou);
	return g;
}
float glyphe_chasse(int face, uint32_t gi) { // en fraction du corps
	pthread_mutex_lock(&verrou);
	FT_Face f = face_ft(face);
	float a = 0.5f;
	if (f && !FT_Load_Glyph(f, gi, FT_LOAD_NO_SCALE)) a = (float)f->glyph->metrics.horiAdvance / f->units_per_EM;
	pthread_mutex_unlock(&verrou);
	return a;
}
typedef struct { const char *nom; bool mono; float asc, desc, gap; } Famille;
static const Famille familles[] = {
	{"Segoe UI", false, 2210 / 2048.f, 514 / 2048.f, 0}, {"Arial", false, 0.905f, 0.212f, 0.033f}, {"Consolas", true, 0.743f, 0.257f, 0.171f},
	{"Courier New", true, 0.833f, 0.300f, 0}, {"Tahoma", false, 1.0f, 0.207f, 0}, {"Verdana", false, 1.005f, 0.210f, 0},
	{"Microsoft Sans Serif", false, 0.922f, 0.210f, 0}, {"Times New Roman", false, 0.891f, 0.216f, 0.042f}, {"Calibri", false, 0.750f, 0.250f, 0.221f}};
#define NFAM (int)(sizeof familles / sizeof *familles)
static int famille_de(const char *n) {
	for (int i = 0; i < NFAM; i++) if (!strcasecmp(n, familles[i].nom)) return i;
	if (strcasestr(n, "mono") || strcasestr(n, "consol") || strcasestr(n, "courier") || strcasestr(n, "cascadia code")) return 2;
	return 0;
}
static int face_pour(int fam, int poids) { return familles[fam].mono ? P_MONO : poids >= 600 ? P_GRAS : P_REG; }

// --- objets de police -----------------------------------------------------------------------------
typedef struct { Dobj o; int fam, poids, style, face; } Police; // IDWriteFont, FontFamily et FontFace
static void *police(void *const *vt, uint32_t iid, int fam, int poids, int style) {
	Police *p = dobj_new(sizeof *p, vt, NULL, iid, iid == 0x1a0d8438 ? 0xda20d8ef : 0, iid == 0xda20d8ef ? 0x1a0d8438 : 0);
	p->fam = fam; p->poids = poids; p->style = style; p->face = face_pour(fam, poids);
	return p;
}
bool face_de(void *ff, int *face, bool *italic) {
	Police *p = ff;
	if (!p || p->o.vt != vt_IDWriteFontFace) return false;
	*face = p->face; *italic = p->style != 0;
	return true;
}
typedef struct { Dobj o; char *s; } Chaine; // IDWriteLocalizedStrings, une seule langue
static void chaine_fin(Dobj *o) { free(((Chaine *)o)->s); }
static void *chaine(const char *s) {
	Chaine *c = dobj_new(sizeof *c, vt_IDWriteLocalizedStrings, chaine_fin, 0x08256209, 0, 0);
	c->s = strdup(s);
	return c;
}
static HR copie_w(const char *s, wchar16 *o, uint32_t n) {
	wchar16 *w = u16dup(s);
	uint32_t l = wlen(w);
	HR r = S_OK;
	if (o && n > l) memcpy(o, w, (l + 1) * 2);
	else r = (HR)0x8007007A;
	free(w);
	return r;
}
static uint32_t long_w(const char *s) { wchar16 *w = u16dup(s); uint32_t l = wlen(w); free(w); return l; }
static WINAPI uint32_t ls_GetCount(Chaine *c) { return 1; }
static WINAPI HR ls_FindLocaleName(Chaine *c, const wchar16 *n, uint32_t *i, BOOL *ok) { *i = 0; *ok = 1; return S_OK; }
static WINAPI HR ls_GetLocaleNameLength(Chaine *c, uint32_t i, uint32_t *n) { *n = 5; return S_OK; }
static WINAPI HR ls_GetLocaleName(Chaine *c, uint32_t i, wchar16 *o, uint32_t n) { return copie_w("en-us", o, n); }
static WINAPI HR ls_GetStringLength(Chaine *c, uint32_t i, uint32_t *n) { *n = long_w(c->s); return S_OK; }
static WINAPI HR ls_GetString(Chaine *c, uint32_t i, wchar16 *o, uint32_t n) { return copie_w(c->s, o, n); }

typedef struct { uint16_t upem, asc, desc; int16_t gap; uint16_t cap, x; int16_t upos; uint16_t uep; int16_t bpos; uint16_t bep; } Metriques;
static void metriques(int fam, Metriques *m) {
	const Famille *f = &familles[fam];
	*m = (Metriques){2048, (uint16_t)(f->asc * 2048 + 0.5f), (uint16_t)(f->desc * 2048 + 0.5f), (int16_t)(f->gap * 2048 + 0.5f), 1434, 1024, -205, 134, 530, 102};
}
static WINAPI void fo_GetMetrics(Police *p, Metriques *m) { metriques(p->fam, m); }
static WINAPI int fo_GetWeight(Police *p) { return p->poids; }
static WINAPI int fo_GetStretch(Police *p) { return 5; }
static WINAPI int fo_GetStyle(Police *p) { return p->style; }
static WINAPI BOOL fo_IsSymbol(Police *p) { return 0; }
static WINAPI int fo_GetSimulations(Police *p) { return 0; }
static WINAPI HR fo_GetFaceNames(Police *p, void **out) { *out = chaine(p->poids >= 600 ? "Bold" : "Regular"); return S_OK; }
static WINAPI HR fo_HasCharacter(Police *p, uint32_t cp, BOOL *ok) { *ok = glyphe_de(p->face, cp) != 0; return S_OK; }
static WINAPI HR fo_GetFontFamily(Police *p, void **out) { *out = police(vt_IDWriteFontFamily, 0xda20d8ef, p->fam, p->poids, p->style); return S_OK; }
static WINAPI HR fo_CreateFontFace(Police *p, void **out) { *out = police(vt_IDWriteFontFace, 0x5f49804d, p->fam, p->poids, p->style); return S_OK; }
static WINAPI HR fa_GetFamilyNames(Police *p, void **out) { *out = chaine(familles[p->fam].nom); return S_OK; }
static WINAPI uint32_t fa_GetFontCount(Police *p) { return 4; }
static WINAPI HR fa_GetFont(Police *p, uint32_t i, void **out) { *out = police(vt_IDWriteFont, 0xacd16696, p->fam, i & 1 ? 700 : 400, i & 2 ? 2 : 0); return S_OK; }
static WINAPI HR fa_GetFirstMatching(Police *p, int w, int stretch, int style, void **out) { *out = police(vt_IDWriteFont, 0xacd16696, p->fam, w, style); return S_OK; }
static WINAPI int ff_GetType(Police *p) { return 1; } // TrueType
static WINAPI uint32_t ff_GetIndex(Police *p) { return 0; }
static WINAPI BOOL ff_IsSymbol(Police *p) { return 0; }
static WINAPI void ff_GetMetrics(Police *p, Metriques *m) { metriques(p->fam, m); }
static WINAPI uint16_t ff_GetGlyphCount(Police *p) {
	pthread_mutex_lock(&verrou);
	FT_Face f = face_ft(p->face);
	int n = f ? f->num_glyphs : 0;
	pthread_mutex_unlock(&verrou);
	return n;
}
static WINAPI HR ff_GetGlyphIndices(Police *p, const uint32_t *cps, uint32_t n, uint16_t *o) {
	for (uint32_t i = 0; i < n; i++) o[i] = glyphe_de(p->face, cps[i]);
	return S_OK;
}
typedef struct { int32_t lsb; uint32_t aw; int32_t rsb, tsb; uint32_t ah; int32_t bsb, voy; } MGlyphe;
static WINAPI HR ff_GetDesignGlyphMetrics(Police *p, const uint16_t *g, uint32_t n, MGlyphe *o, BOOL sideways) {
	for (uint32_t i = 0; i < n; i++) o[i] = (MGlyphe){.aw = (uint32_t)((familles[p->fam].mono ? 1126 / 2048.f : glyphe_chasse(p->face, g[i])) * 2048 + 0.5f), .ah = 2048, .voy = 1638};
	return S_OK;
}
static WINAPI uint32_t col_GetFontFamilyCount(Dobj *c) { return NFAM; }
static WINAPI HR col_GetFontFamily(Dobj *c, uint32_t i, void **out) { if (i >= NFAM) { *out = NULL; return E_INVALIDARG; } *out = police(vt_IDWriteFontFamily, 0xda20d8ef, i, 400, 0); return S_OK; }
static WINAPI HR col_FindFamilyName(Dobj *c, const wchar16 *n, uint32_t *i, BOOL *ok) {
	char *s = u8dup(n);
	*ok = 0; *i = ~0u;
	for (int k = 0; s && k < NFAM; k++) if (!strcasecmp(s, familles[k].nom)) { *i = k; *ok = 1; break; }
	free(s);
	return S_OK;
}

// --- format et mise en page -------------------------------------------------------------------------
typedef struct { uint32_t debut, longueur; } Plage;
typedef struct { uint32_t granularite, delimiteur, nombre; } Coupure;
typedef struct { int fam, poids, style; float corps; bool souligne, barre; void *effet; } Attr;
typedef struct {
	uint32_t pos, len, cp;
	int face;
	uint32_t gi;
	float x, av;     // x : dans la ligne
	bool blanc, saut, coupe; // coupe : ne s'affiche pas (au-dela des points de suspension)
} Grappe;
typedef struct { int debut, n; float x, y, h, base, larg, larg_blancs; uint32_t blancs, saut; bool rogne; } Ligne;
struct Layout { // IDWriteTextFormat n'en a que les reglages ; IDWriteTextLayout y ajoute le texte
	Dobj o;
	char famille[64];
	Attr a;
	int align, para, retour, sens, flux, methode;
	float tab, interligne, ligne_base;
	Coupure coupure;
	Dobj *signe;
	char locale[32];
	wchar16 *txt;
	uint32_t n;
	Attr *attr; // un par unite UTF-16
	float mw, mh;
	bool fait;
	Grappe *g;
	int ng;
	Ligne *l;
	int nl;
	float haut, larg, larg_blancs, gauche, dessus;
	Glyphe *sortie;
	int nsortie;
	Trait *traits;
	int ntraits;
};
static void layout_vide(Layout *l) { free(l->g); free(l->l); free(l->sortie); free(l->traits); l->g = NULL; l->l = NULL; l->sortie = NULL; l->traits = NULL; l->fait = false; }
static void layout_fin(Dobj *o) { Layout *l = (Layout *)o; layout_vide(l); free(l->txt); free(l->attr); obj_unref(l->signe); }
static void mesure_grappe(Grappe *g, const Attr *a) {
	g->face = face_pour(a->fam, a->poids);
	g->gi = glyphe_de(g->face, g->cp);
	if (!g->gi && g->cp > 32) for (int f = P_MONO; f >= 0; f--) { uint32_t x = glyphe_de(f, g->cp); if (x) { g->face = f; g->gi = x; break; } }
	g->av = familles[a->fam].mono && g->gi ? 1126 / 2048.f * a->corps : glyphe_chasse(g->face, g->gi) * a->corps;
	if (g->cp >= 0x300 && g->cp < 0x370) g->av = 0;
}
static bool sinogramme(uint32_t c) { return (c >= 0x2e80 && c < 0xa000) || (c >= 0xac00 && c < 0xd800) || (c >= 0xf900 && c < 0xfb00) || (c >= 0x20000 && c < 0x30000); }
static void mise_en_page(Layout *l) {
	if (l->fait) return;
	layout_vide(l);
	l->fait = true;
	l->g = calloc(l->n + 2, sizeof *l->g);
	l->l = calloc(l->n + 2, sizeof *l->l);
	int ng = 0;
	for (uint32_t i = 0; i < l->n;) {
		Grappe *g = &l->g[ng++];
		g->pos = i; g->len = 1; g->cp = l->txt[i];
		if (g->cp >= 0xd800 && g->cp < 0xdc00 && i + 1 < l->n && (l->txt[i + 1] & 0xfc00) == 0xdc00) { g->cp = 0x10000 + ((g->cp - 0xd800) << 10) + (l->txt[i + 1] - 0xdc00); g->len = 2; }
		if (g->cp == '\r' && i + 1 < l->n && l->txt[i + 1] == '\n') { g->len = 2; g->cp = '\n'; }
		g->saut = g->cp == '\n' || g->cp == '\r' || g->cp == 0x2028 || g->cp == 0x2029;
		g->blanc = g->saut || g->cp == ' ' || g->cp == '\t' || g->cp == 0x3000;
		if (!g->saut && g->cp != '\t') mesure_grappe(g, &l->attr[i]);
		i += g->len;
	}
	l->ng = ng;
	// lignes
	int nl = 0, debut = 0;
	float y = 0, lim = l->mw + 0.001f;
	while (debut <= ng) {
		if (debut == ng && nl && !(ng && l->g[ng - 1].saut)) break;
		float x = 0;
		int i = debut, coupe = -1;
		for (; i < ng; i++) {
			Grappe *g = &l->g[i];
			if (g->cp == '\t') { float t = l->tab > 0 ? l->tab : 4 * l->attr[g->pos].corps; g->av = (floorf(x / t) + 1) * t - x; }
			if (l->retour != 1 && !g->blanc && i > debut && x + g->av > lim) {
				if (coupe > debut) i = coupe;
				else if (l->retour == 3) { x += g->av; g->x = x - g->av; continue; }
				break;
			}
			g->x = x; x += g->av;
			if (g->saut) { i++; break; }
			if (l->retour == 4 || g->blanc || g->cp == '-' || sinogramme(g->cp) || (i + 1 < ng && sinogramme(l->g[i + 1].cp))) coupe = i + 1;
		}
		Ligne *q = &l->l[nl++];
		q->debut = debut; q->n = i - debut;
		float asc = 0, desc = 0, gap = 0;
		for (int k = debut; k < i; k++) {
			const Attr *a = &l->attr[l->g[k].pos];
			const Famille *f = &familles[a->fam];
			asc = fmaxf(asc, f->asc * a->corps); desc = fmaxf(desc, f->desc * a->corps); gap = fmaxf(gap, f->gap * a->corps);
		}
		if (!q->n) { const Attr *a = l->n ? &l->attr[l->n - 1] : &l->a; asc = familles[a->fam].asc * a->corps; desc = familles[a->fam].desc * a->corps; gap = familles[a->fam].gap * a->corps; }
		q->h = asc + desc + gap; q->base = asc;
		if (l->methode == 1) { q->h = l->interligne; q->base = l->ligne_base; }
		int fin = i;
		while (fin > debut && l->g[fin - 1].blanc) { q->blancs += l->g[fin - 1].len; if (l->g[fin - 1].saut) q->saut = l->g[fin - 1].len; fin--; }
		q->larg = fin > debut ? l->g[fin - 1].x + l->g[fin - 1].av : 0;
		q->larg_blancs = i > debut ? l->g[i - 1].x + l->g[i - 1].av : 0;
		q->y = y; y += q->h;
		if (i == debut) break;
		debut = i;
	}
	l->nl = nl;
	// coupure : lignes trop larges (sans retour) et dernieres lignes qui depassent la hauteur
	if (l->coupure.granularite) {
		int garde = nl;
		while (garde > 1 && l->l[garde - 1].y + l->l[garde - 1].h > l->mh + 0.001f) garde--;
		for (int k = 0; k < garde; k++) {
			Ligne *q = &l->l[k];
			bool dernier = k == garde - 1 && garde < nl;
			if (!dernier && q->larg <= lim) continue;
			const Attr *a = &l->attr[l->n ? l->g[q->debut].pos : 0];
			float ell = l->signe ? (familles[a->fam].mono ? 3 * 1126 / 2048.f : glyphe_chasse(face_pour(a->fam, a->poids), glyphe_de(face_pour(a->fam, a->poids), 0x2026))) * a->corps : 0;
			int fin = q->debut + q->n;
			while (fin > q->debut && (l->g[fin - 1].saut || l->g[fin - 1].x + l->g[fin - 1].av + ell > lim)) fin--;
			if (l->coupure.granularite == 2 && fin < q->debut + q->n && !l->g[fin].blanc) { int m = fin; while (m > q->debut && !l->g[m - 1].blanc) m--; if (m > q->debut) fin = m; }
			while (fin > q->debut && l->g[fin - 1].blanc) fin--;
			for (int i = fin; i < q->debut + q->n; i++) l->g[i].coupe = true;
			q->rogne = true;
			q->larg = q->larg_blancs = (fin > q->debut ? l->g[fin - 1].x + l->g[fin - 1].av : 0) + ell;
		}
		if (garde < nl) { nl = l->nl = garde; }
	}
	// alignements
	l->larg = l->larg_blancs = 0; l->haut = nl ? l->l[nl - 1].y + l->l[nl - 1].h : 0;
	float dy = l->para == 1 ? l->mh - l->haut : l->para == 2 ? (l->mh - l->haut) / 2 : 0;
	l->dessus = dy;
	l->gauche = 1e30f;
	for (int k = 0; k < nl; k++) {
		Ligne *q = &l->l[k];
		int al = l->align;
		if (l->sens == 1 && al < 2) al ^= 1;
		if (al == 3 && k < nl - 1 && !q->saut) { // justifie : la place libre va aux espaces
			int blancs = 0, fin = q->debut + q->n;
			while (fin > q->debut && l->g[fin - 1].blanc) fin--;
			for (int i = q->debut; i < fin; i++) blancs += l->g[i].blanc;
			if (blancs) {
				float plus = (l->mw - q->larg) / blancs, d = 0;
				for (int i = q->debut; i < q->debut + q->n; i++) { l->g[i].x += d; if (l->g[i].blanc && i < fin) { l->g[i].av += plus; d += plus; } }
				q->larg = l->mw; q->larg_blancs += d;
			}
		}
		q->x = al == 1 ? l->mw - q->larg : al == 2 ? (l->mw - q->larg) / 2 : 0;
		q->y += dy;
		l->larg = fmaxf(l->larg, q->larg); l->larg_blancs = fmaxf(l->larg_blancs, q->larg_blancs);
		l->gauche = fminf(l->gauche, q->x);
	}
	if (!nl) l->gauche = 0;
	// glyphes et traits
	l->sortie = malloc((l->ng + nl + 1) * sizeof *l->sortie);
	l->traits = malloc((2 * l->ng + 1) * sizeof *l->traits);
	l->nsortie = l->ntraits = 0;
	for (int k = 0; k < nl; k++) {
		Ligne *q = &l->l[k];
		float base = q->y + q->base;
		int sdeb = -1, bdeb = -1;
		for (int i = q->debut; i <= q->debut + q->n; i++) {
			Grappe *g = i < q->debut + q->n && !l->g[i].coupe ? &l->g[i] : NULL;
			const Attr *a = g ? &l->attr[g->pos] : NULL;
			if (g && !g->blanc) l->sortie[l->nsortie++] = (Glyphe){g->face, g->gi, q->x + g->x, base, a->corps, a->style != 0, a->effet, g->pos};
			for (int t = 0; t < 2; t++) {
				int *d = t ? &bdeb : &sdeb;
				bool actif = a && !g->saut && (t ? a->barre : a->souligne);
				if (*d >= 0 && (!actif || a->effet != l->attr[l->g[*d].pos].effet)) {
					const Attr *a0 = &l->attr[l->g[*d].pos];
					Grappe *der = &l->g[i - 1];
					float x0 = q->x + l->g[*d].x, c = a0->corps;
					l->traits[l->ntraits++] = (Trait){x0, base + (t ? -0.26f * c : 0.1f * c), q->x + der->x + der->av - x0, fmaxf(c * (t ? 0.05f : 0.065f), 1), a0->effet};
					*d = -1;
				}
				if (actif && *d < 0) *d = i;
			}
		}
		if (q->rogne && l->signe) {
			const Attr *a = &l->attr[l->n ? l->g[q->debut].pos : 0];
			int f = face_pour(a->fam, a->poids);
			float ell = (familles[a->fam].mono ? 3 * 1126 / 2048.f : glyphe_chasse(f, glyphe_de(f, 0x2026))) * a->corps;
			l->sortie[l->nsortie++] = (Glyphe){f, glyphe_de(f, 0x2026), q->x + q->larg - ell, base, a->corps, false, a->effet, l->n};
		}
	}
}
Layout *layout_cree(const wchar16 *s, uint32_t n, void *format, float w, float h) {
	Layout *f = format;
	if (!f || (f->o.vt != vt_IDWriteTextFormat && f->o.vt != vt_IDWriteTextLayout)) return NULL;
	Layout *l = dobj_new(sizeof *l, vt_IDWriteTextLayout, layout_fin, 0x53737037, 0x9c906818, 0);
	Dobj o = l->o;
	*l = *f;
	l->o = o;
	obj_ref(l->signe);
	l->g = NULL; l->l = NULL; l->sortie = NULL; l->traits = NULL; l->fait = false;
	l->n = n; l->txt = calloc(n + 1, 2); if (n) memcpy(l->txt, s, n * 2);
	l->attr = calloc(n + 1, sizeof *l->attr);
	for (uint32_t i = 0; i <= n; i++) l->attr[i] = f->a;
	l->mw = w; l->mh = h;
	return l;
}
void layout_glyphes(Layout *l, const Glyphe **g, int *ng, const Trait **t, int *nt, RectF *boite) {
	mise_en_page(l);
	*g = l->sortie; *ng = l->nsortie; *t = l->traits; *nt = l->ntraits;
	if (boite) *boite = (RectF){0, 0, l->mw, l->mh};
}
// Contour d'un glyphe en unites de la police, et la matrice qui le place : corps, ligne de base, penche si italique.
typedef struct { Path *p; } Trace;
#define PT(v) ((Pt){(v)->x, (v)->y})
static int g_move(const FT_Vector *a, void *d) { Trace *t = d; path_close(t->p); path_move(t->p, a->x, a->y); return 0; }
static int g_line(const FT_Vector *a, void *d) { Trace *t = d; path_line(t->p, a->x, a->y); return 0; }
static int g_conic(const FT_Vector *c, const FT_Vector *a, void *d) { Trace *t = d; path_quad(t->p, PT(c), PT(a)); return 0; }
static int g_cubic(const FT_Vector *c, const FT_Vector *c2, const FT_Vector *a, void *d) { Trace *t = d; path_cubic(t->p, PT(c), PT(c2), PT(a)); return 0; }
void glyphe_path(int face, uint32_t gi, Path *p, Mx *m, float size, bool italic, float x, float y) {
	static Path cache[P_N][512];
	static uint32_t qui[P_N][512];
	static float upem[P_N];
	int h = gi % 512;
	pthread_mutex_lock(&verrou);
	Path *c = &cache[face][h];
	if (qui[face][h] != gi + 1) {
		FT_Face f = face_ft(face);
		path_free(c);
		if (f && !FT_Load_Glyph(f, gi, FT_LOAD_NO_SCALE | FT_LOAD_NO_BITMAP) && f->glyph->format == FT_GLYPH_FORMAT_OUTLINE) {
			Trace t = {c};
			static const FT_Outline_Funcs fn = {g_move, g_line, g_conic, g_cubic, 0, 0};
			FT_Outline_Decompose(&f->glyph->outline, &fn, &t);
			path_close(c);
		}
		if (f) upem[face] = f->units_per_EM;
		qui[face][h] = gi + 1;
	}
	path_add(p, c, NULL);
	float s = size / (upem[face] ? upem[face] : 2048);
	pthread_mutex_unlock(&verrou);
	*m = (Mx){s, 0, italic ? s * 0.21f : 0, -s, x, y};
}

// --- methodes de format et de mise en page -----------------------------------------------------------
static void sale(Layout *l) { l->fait = false; }
#define REGLE(nom, champ, max) static WINAPI HR tf_Set##nom(Layout *l, int v) { if (v < 0 || v > max) return E_INVALIDARG; l->champ = v; sale(l); return S_OK; } \
	static WINAPI int tf_Get##nom(Layout *l) { return l->champ; }
REGLE(TextAlignment, align, 3)
REGLE(ParagraphAlignment, para, 2)
REGLE(WordWrapping, retour, 4)
REGLE(ReadingDirection, sens, 3)
REGLE(FlowDirection, flux, 3)
static WINAPI HR tf_SetIncrementalTabStop(Layout *l, float v) { l->tab = v; sale(l); return S_OK; }
static WINAPI float tf_GetIncrementalTabStop(Layout *l) { return l->tab > 0 ? l->tab : 4 * l->a.corps; }
static WINAPI HR tf_SetTrimming(Layout *l, const Coupure *c, Dobj *signe) { l->coupure = *c; obj_ref(signe); obj_unref(l->signe); l->signe = signe; sale(l); return S_OK; }
static WINAPI HR tf_GetTrimming(Layout *l, Coupure *c, Dobj **signe) { *c = l->coupure; *signe = l->signe; obj_ref(l->signe); return S_OK; }
static WINAPI HR tf_SetLineSpacing(Layout *l, int m, float h, float b) { l->methode = m; l->interligne = h; l->ligne_base = b; sale(l); return S_OK; }
static WINAPI HR tf_GetLineSpacing(Layout *l, int *m, float *h, float *b) { *m = l->methode; *h = l->interligne; *b = l->ligne_base; return S_OK; }
static WINAPI HR tf_GetFontCollection(Layout *l, void **out) { *out = dobj_new(sizeof(Dobj), vt_IDWriteFontCollection, NULL, 0xa84cee02, 0, 0); return S_OK; }
static WINAPI uint32_t tf_GetFontFamilyNameLength(Layout *l) { return long_w(l->famille); }
static WINAPI HR tf_GetFontFamilyName(Layout *l, wchar16 *o, uint32_t n) { return copie_w(l->famille, o, n); }
static WINAPI int tf_GetFontWeight(Layout *l) { return l->a.poids; }
static WINAPI int tf_GetFontStyle(Layout *l) { return l->a.style; }
static WINAPI int tf_GetFontStretch(Layout *l) { return 5; }
static WINAPI float tf_GetFontSize(Layout *l) { return l->a.corps; }
static WINAPI uint32_t tf_GetLocaleNameLength(Layout *l) { return long_w(l->locale); }
static WINAPI HR tf_GetLocaleName(Layout *l, wchar16 *o, uint32_t n) { return copie_w(l->locale, o, n); }

static WINAPI HR tl_SetMaxWidth(Layout *l, float v) { if (v < 0) return E_INVALIDARG; l->mw = v; sale(l); return S_OK; }
static WINAPI HR tl_SetMaxHeight(Layout *l, float v) { if (v < 0) return E_INVALIDARG; l->mh = v; sale(l); return S_OK; }
static WINAPI float tl_GetMaxWidth(Layout *l) { return l->mw; }
static WINAPI float tl_GetMaxHeight(Layout *l) { return l->mh; }
#define PLAGE(r, e) for (uint32_t i = (r).debut; i < l->n && i - (r).debut < (r).longueur; i++) e; sale(l); return S_OK
static WINAPI HR tl_SetFontCollection(Layout *l, void *c, Plage r) { return S_OK; }
static WINAPI HR tl_SetFontFamilyName(Layout *l, const wchar16 *n, Plage r) { char *s = u8dup(n); int f = famille_de(s ? s : ""); free(s); PLAGE(r, l->attr[i].fam = f); }
static WINAPI HR tl_SetFontWeight(Layout *l, int v, Plage r) { PLAGE(r, l->attr[i].poids = v); }
static WINAPI HR tl_SetFontStyle(Layout *l, int v, Plage r) { PLAGE(r, l->attr[i].style = v); }
static WINAPI HR tl_SetFontStretch(Layout *l, int v, Plage r) { return S_OK; }
static WINAPI HR tl_SetFontSize(Layout *l, float v, Plage r) { if (v <= 0) return E_INVALIDARG; PLAGE(r, l->attr[i].corps = v); }
static WINAPI HR tl_SetUnderline(Layout *l, BOOL v, Plage r) { PLAGE(r, l->attr[i].souligne = v); }
static WINAPI HR tl_SetStrikethrough(Layout *l, BOOL v, Plage r) { PLAGE(r, l->attr[i].barre = v); }
static WINAPI HR tl_SetDrawingEffect(Layout *l, void *v, Plage r) { PLAGE(r, l->attr[i].effet = v); }
static WINAPI HR tl_SetTypography(Layout *l, void *v, Plage r) { return S_OK; }
static WINAPI HR tl_SetLocaleName(Layout *l, const wchar16 *v, Plage r) { return S_OK; }
static const Attr *en(Layout *l, uint32_t pos, Plage *r) {
	uint32_t i = pos < l->n ? pos : l->n;
	if (r) *r = (Plage){i, 1};
	return &l->attr[i];
}
static WINAPI HR tl_GetFontWeight_(Layout *l, uint32_t pos, int *v, Plage *r) { *v = en(l, pos, r)->poids; return S_OK; }
static WINAPI HR tl_GetFontStyle_(Layout *l, uint32_t pos, int *v, Plage *r) { *v = en(l, pos, r)->style; return S_OK; }
static WINAPI HR tl_GetFontSize_(Layout *l, uint32_t pos, float *v, Plage *r) { *v = en(l, pos, r)->corps; return S_OK; }
static WINAPI HR tl_GetUnderline(Layout *l, uint32_t pos, BOOL *v, Plage *r) { *v = en(l, pos, r)->souligne; return S_OK; }
static WINAPI HR tl_GetStrikethrough(Layout *l, uint32_t pos, BOOL *v, Plage *r) { *v = en(l, pos, r)->barre; return S_OK; }
static WINAPI HR tl_GetDrawingEffect(Layout *l, uint32_t pos, void **v, Plage *r) { *v = en(l, pos, r)->effet; obj_ref(*v); return S_OK; }

typedef struct { float gauche, dessus, larg, larg_blancs, haut, mw, mh; uint32_t bidi, lignes; } MTexte;
static WINAPI HR tl_GetMetrics(Layout *l, MTexte *m) {
	mise_en_page(l);
	*m = (MTexte){l->gauche, l->dessus, l->larg, l->larg_blancs, l->haut, l->mw, l->mh, 1, l->nl};
	return S_OK;
}
static WINAPI HR tl_GetOverhangMetrics(Layout *l, RectF *r) {
	mise_en_page(l);
	*r = (RectF){-l->gauche, -l->dessus, l->gauche + l->larg - l->mw, l->dessus + l->haut - l->mh};
	return S_OK;
}
typedef struct { uint32_t len, blancs, saut; float haut, base; BOOL rogne; } MLigne;
static WINAPI HR tl_GetLineMetrics(Layout *l, MLigne *m, uint32_t max, uint32_t *n) {
	mise_en_page(l);
	*n = l->nl;
	if (max < (uint32_t)l->nl) return (HR)0x8007007A;
	for (int k = 0; m && k < l->nl; k++) {
		Ligne *q = &l->l[k];
		uint32_t len = 0;
		for (int i = q->debut; i < q->debut + q->n; i++) len += l->g[i].len;
		m[k] = (MLigne){len, q->blancs, q->saut, q->h, q->base, q->rogne};
	}
	return S_OK;
}
static WINAPI HR tl_DetermineMinWidth(Layout *l, float *w) { // le plus long mot
	mise_en_page(l);
	float mot = 0, max = 0;
	for (int i = 0; i < l->ng; i++) { if (l->g[i].blanc) mot = 0; else mot += l->g[i].av; max = fmaxf(max, mot); }
	*w = max;
	return S_OK;
}
typedef struct { uint32_t pos, len; float x, y, w, h; uint32_t bidi; BOOL texte, rogne; } MTest;
static int ligne_de(const Layout *l, int i) { int k = 0; while (k < l->nl - 1 && i >= l->l[k].debut + l->l[k].n) k++; return k; }
static void test(const Layout *l, int i, MTest *m) {
	const Ligne *q = &l->l[ligne_de(l, i)];
	const Grappe *g = &l->g[i];
	*m = (MTest){g->pos, g->len, q->x + g->x, q->y, g->saut ? 0 : g->av, q->h, 0, 1, g->coupe};
}
static WINAPI HR tl_HitTestPoint(Layout *l, float x, float y, BOOL *fin, BOOL *dedans, MTest *m) {
	mise_en_page(l);
	int k = 0;
	while (k < l->nl - 1 && y >= l->l[k].y + l->l[k].h) k++;
	const Ligne *q = l->nl ? &l->l[k] : NULL;
	*fin = 0; *dedans = 0;
	if (!q || !q->n) { *m = (MTest){q ? l->n : 0, 0, q ? q->x : 0, q ? q->y : 0, 0, q ? q->h : 0, 0, 0, 0}; return S_OK; }
	int i = q->debut;
	while (i < q->debut + q->n - 1 && x >= q->x + l->g[i].x + l->g[i].av && !l->g[i + 1].saut) i++;
	const Grappe *g = &l->g[i];
	*fin = x > q->x + g->x + g->av / 2 && !g->saut;
	*dedans = x >= q->x && x < q->x + q->larg_blancs && y >= q->y && y < q->y + q->h;
	test(l, i, m);
	return S_OK;
}
static WINAPI HR tl_HitTestTextPosition(Layout *l, uint32_t pos, BOOL fin, float *x, float *y, MTest *m) {
	mise_en_page(l);
	int i = 0;
	while (i < l->ng && pos >= l->g[i].pos + l->g[i].len) i++;
	if (i >= l->ng) { // apres le dernier caractere
		const Ligne *q = l->nl ? &l->l[l->nl - 1] : NULL;
		float qx = q ? q->x + q->larg_blancs : 0;
		if (q && !q->n) qx = q->x;
		*x = qx; *y = q ? q->y : 0;
		*m = (MTest){l->n, 0, qx, *y, 0, q ? q->h : 0, 0, 0, 0};
		return S_OK;
	}
	test(l, i, m);
	*x = m->x + (fin ? m->w : 0); *y = m->y;
	return S_OK;
}
static WINAPI HR tl_HitTestTextRange(Layout *l, uint32_t pos, uint32_t len, float ox, float oy, MTest *m, uint32_t max, uint32_t *n) {
	mise_en_page(l);
	uint32_t k = 0;
	for (int q = 0; q < l->nl; q++) {
		const Ligne *li = &l->l[q];
		float a = 1e30f, b = -1e30f;
		uint32_t p0 = 0, p1 = 0;
		for (int i = li->debut; i < li->debut + li->n; i++) {
			const Grappe *g = &l->g[i];
			if (g->pos + g->len <= pos || g->pos >= pos + len) continue;
			if (a > b) p0 = g->pos;
			p1 = g->pos + g->len;
			a = fminf(a, li->x + g->x); b = fmaxf(b, li->x + g->x + (g->saut ? 0 : g->av));
		}
		if (a > b) continue;
		if (m && k < max) m[k] = (MTest){p0, p1 - p0, ox + a, oy + li->y, b - a, li->h, 0, 1, 0};
		k++;
	}
	*n = k;
	return k > max || !m ? (HR)0x8007007A : S_OK;
}
// Dessin par un afficheur du programme (IDWriteTextRenderer) : suites de glyphes d'un meme trait.
typedef struct { float av, dy; } Decalage;
typedef struct { void *face; float corps; uint32_t n; const uint16_t *g; const float *av; const Decalage *dec; BOOL couche; uint32_t bidi; } Suite;
typedef struct { const wchar16 *loc, *txt; uint32_t len; const uint16_t *carte; uint32_t pos; } Desc;
typedef HR (WINAPI *DessineSuite)(void *, void *, float, float, int, const Suite *, const Desc *, void *);
typedef HR (WINAPI *DessineTrait)(void *, void *, float, float, const void *, void *);
static WINAPI HR tl_Draw(Layout *l, void *ctx, void **rendu, float ox, float oy) {
	mise_en_page(l);
	void **vt = *(void ***)rendu;
	uint16_t *g = malloc((l->nsortie + 1) * 2), *carte = malloc((l->n + 1) * 2);
	float *av = malloc((l->nsortie + 1) * sizeof *av);
	HR r = S_OK;
	for (int i = 0; i < l->nsortie && !r;) {
		const Glyphe *d = &l->sortie[i];
		int n = 0;
		for (int j = i; j < l->nsortie; j++, n++) {
			const Glyphe *s = &l->sortie[j];
			if (s->y != d->y || s->face != d->face || s->size != d->size || s->effet != d->effet || s->italic != d->italic) break;
			g[n] = s->gi;
			bool suit = j + 1 < l->nsortie && l->sortie[j + 1].y == d->y;
			av[n] = suit ? l->sortie[j + 1].x - s->x : glyphe_chasse(s->face, s->gi) * s->size;
		}
		Police *f = police(vt_IDWriteFontFace, 0x5f49804d, l->a.fam, d->face == P_GRAS ? 700 : 400, d->italic ? 2 : 0);
		f->face = d->face;
		Suite s = {f, d->size, n, g, av, NULL, 0, 0};
		uint32_t pos = d->pos < (int)l->n ? (uint32_t)d->pos : l->n;
		for (int k = 0; k < n; k++) carte[k] = k;
		Desc desc = {u"fr-FR", l->txt + pos, (uint32_t)imin(n, (int)l->n - (int)pos), carte, pos};
		r = ((DessineSuite)vt[6])(rendu, ctx, ox + d->x, oy + d->y, 0, &s, &desc, d->effet);
		obj_unref(f);
		i += n;
	}
	for (int i = 0; i < l->ntraits && !r; i++) {
		const Trait *t = &l->traits[i];
		struct { float w, ep, off, h; int sens, flux; const wchar16 *loc; int mesure; } s = {t->w, t->h, 0, t->h, 0, 0, u"fr-FR", 0};
		r = ((DessineTrait)vt[7])(rendu, ctx, ox + t->x, oy + t->y, &s, t->effet);
	}
	free(g); free(carte); free(av);
	return r;
}
typedef struct { float w, h, base; BOOL couche; } MObjet;
static WINAPI HR io_GetMetrics(Dobj *o, MObjet *m) { *m = (MObjet){12, 16, 12, 0}; return S_OK; }
static WINAPI HR io_GetOverhang(Dobj *o, RectF *r) { *r = (RectF){0, 0, 0, 0}; return S_OK; }
static WINAPI float rp_GetGamma(Dobj *o) { return 1.8f; }
static WINAPI float rp_GetContraste(Dobj *o) { return 0.5f; }
static WINAPI float rp_GetClearType(Dobj *o) { return 0; }
static WINAPI int rp_GetGeometrie(Dobj *o) { return 0; }
static WINAPI int rp_GetMode(Dobj *o) { return 0; }

// --- fabrique ---------------------------------------------------------------------------------------
static WINAPI HR f_GetSystemFontCollection(Dobj *f, void **out, BOOL verifie) { return tf_GetFontCollection(NULL, out); }
static WINAPI HR f_CreateTextFormat(Dobj *f, const wchar16 *nom, void *col, int poids, int style, int stretch, float corps, const wchar16 *locale, Layout **out) {
	if (!nom || corps <= 0 || !out) return E_INVALIDARG;
	Layout *l = dobj_new(sizeof *l, vt_IDWriteTextFormat, layout_fin, 0x9c906818, 0, 0);
	char *s = u8dup(nom), *lo = locale ? u8dup(locale) : NULL;
	snprintf(l->famille, sizeof l->famille, "%s", s ? s : "");
	snprintf(l->locale, sizeof l->locale, "%s", lo ? lo : "");
	free(s); free(lo);
	l->a = (Attr){famille_de(l->famille), poids, style, corps, false, false, NULL};
	*out = l;
	return S_OK;
}
static WINAPI HR f_CreateTextLayout(Dobj *f, const wchar16 *s, uint32_t n, void *format, float w, float h, Layout **out) {
	if (!out || (!s && n) || w < 0 || h < 0 || n > 1u << 22) return E_INVALIDARG;
	*out = layout_cree(s, n, format, w, h);
	return *out ? S_OK : E_INVALIDARG;
}
static WINAPI HR f_CreateGdiLayout(Dobj *f, const wchar16 *s, uint32_t n, void *format, float w, float h, float ppd, const void *m, BOOL naturel, Layout **out) { return f_CreateTextLayout(f, s, n, format, w, h, out); }
static WINAPI HR f_CreateSign(Dobj *f, void *format, Dobj **out) { *out = dobj_new(sizeof(Dobj), vt_IDWriteInlineObject, NULL, 0x8339fde3, 0, 0); return S_OK; }
static void *params(void) { return dobj_new(sizeof(Dobj), vt_IDWriteRenderingParams, NULL, 0x2f0da53a, 0, 0); }
static WINAPI HR f_CreateRenderingParams(Dobj *f, void **out) { *out = params(); return S_OK; }
static WINAPI HR f_CreateMonitorParams(Dobj *f, void *mon, void **out) { *out = params(); return S_OK; }
static WINAPI HR f_CreateCustomParams(Dobj *f, float a, float b, float c, int d, int e, void **out) { *out = params(); return S_OK; }
static WINAPI HR f_CreateTypography(Dobj *f, void **out) { *out = dobj_new(sizeof(Dobj), vt_IDWriteTypography, NULL, 0x55f1112b, 0, 0); return S_OK; }
static WINAPI HR f_GetGdiInterop(Dobj *f, void **out) { *out = dobj_new(sizeof(Dobj), vt_IDWriteGdiInterop, NULL, 0x1edd9491, 0, 0); return S_OK; }

static void tables(void) {
	#define D(i, m, f) METHODE(i, m, f)
	COM(IDWriteFactory); COM(IDWriteTextFormat); COM(IDWriteTextLayout); COM(IDWriteFontCollection); COM(IDWriteFontFamily); COM(IDWriteFont); COM(IDWriteFontFace);
	COM(IDWriteLocalizedStrings); COM(IDWriteInlineObject); COM(IDWriteRenderingParams); COM(IDWriteTypography); COM(IDWriteGdiInterop);
	#define F(m, f) D(IDWriteFactory, m, f)
	F(GetSystemFontCollection, f_GetSystemFontCollection); F(CreateTextFormat, f_CreateTextFormat); F(CreateTextLayout, f_CreateTextLayout);
	F(CreateGdiCompatibleTextLayout, f_CreateGdiLayout); F(CreateEllipsisTrimmingSign, f_CreateSign); F(CreateRenderingParams, f_CreateRenderingParams);
	F(CreateMonitorRenderingParams, f_CreateMonitorParams); F(CreateCustomRenderingParams, f_CreateCustomParams); F(CreateTypography, f_CreateTypography); F(GetGdiInterop, f_GetGdiInterop);
	#define FT(m) D(IDWriteTextFormat, m, tf_##m); D(IDWriteTextLayout, m, tf_##m)
	FT(SetTextAlignment); FT(GetTextAlignment); FT(SetParagraphAlignment); FT(GetParagraphAlignment); FT(SetWordWrapping); FT(GetWordWrapping);
	FT(SetReadingDirection); FT(GetReadingDirection); FT(SetFlowDirection); FT(GetFlowDirection); FT(SetIncrementalTabStop); FT(GetIncrementalTabStop);
	FT(SetTrimming); FT(GetTrimming); FT(SetLineSpacing); FT(GetLineSpacing); FT(GetFontCollection); FT(GetFontFamilyNameLength); FT(GetFontFamilyName);
	FT(GetFontWeight); FT(GetFontStyle); FT(GetFontStretch); FT(GetFontSize); FT(GetLocaleNameLength); FT(GetLocaleName);
	#define L(m) D(IDWriteTextLayout, m, tl_##m)
	L(SetMaxWidth); L(SetMaxHeight); L(GetMaxWidth); L(GetMaxHeight); L(SetFontCollection); L(SetFontFamilyName); L(SetFontWeight); L(SetFontStyle);
	L(SetFontStretch); L(SetFontSize); L(SetUnderline); L(SetStrikethrough); L(SetDrawingEffect); L(SetTypography); L(SetLocaleName);
	L(GetFontWeight_); L(GetFontStyle_); L(GetFontSize_); L(GetUnderline); L(GetStrikethrough); L(GetDrawingEffect);
	L(GetMetrics); L(GetOverhangMetrics); L(GetLineMetrics); L(DetermineMinWidth); L(HitTestPoint); L(HitTestTextPosition); L(HitTestTextRange); L(Draw);
	D(IDWriteFontCollection, GetFontFamilyCount, col_GetFontFamilyCount); D(IDWriteFontCollection, GetFontFamily, col_GetFontFamily); D(IDWriteFontCollection, FindFamilyName, col_FindFamilyName);
	D(IDWriteFontFamily, GetFontCollection, tf_GetFontCollection); D(IDWriteFontFamily, GetFontCount, fa_GetFontCount); D(IDWriteFontFamily, GetFont, fa_GetFont);
	D(IDWriteFontFamily, GetFamilyNames, fa_GetFamilyNames); D(IDWriteFontFamily, GetFirstMatchingFont, fa_GetFirstMatching);
	#define P(m, f) D(IDWriteFont, m, f)
	P(GetFontFamily, fo_GetFontFamily); P(GetWeight, fo_GetWeight); P(GetStretch, fo_GetStretch); P(GetStyle, fo_GetStyle); P(IsSymbolFont, fo_IsSymbol);
	P(GetFaceNames, fo_GetFaceNames); P(GetSimulations, fo_GetSimulations); P(GetMetrics, fo_GetMetrics); P(HasCharacter, fo_HasCharacter); P(CreateFontFace, fo_CreateFontFace);
	#define Q(m, f) D(IDWriteFontFace, m, f)
	Q(GetType, ff_GetType); Q(GetIndex, ff_GetIndex); Q(GetSimulations, ff_GetIndex); Q(IsSymbolFont, ff_IsSymbol); Q(GetMetrics, ff_GetMetrics);
	Q(GetGlyphCount, ff_GetGlyphCount); Q(GetGlyphIndices, ff_GetGlyphIndices); Q(GetDesignGlyphMetrics, ff_GetDesignGlyphMetrics);
	#define S(m) D(IDWriteLocalizedStrings, m, ls_##m)
	S(GetCount); S(FindLocaleName); S(GetLocaleNameLength); S(GetLocaleName); S(GetStringLength); S(GetString);
	D(IDWriteInlineObject, GetMetrics, io_GetMetrics); D(IDWriteInlineObject, GetOverhangMetrics, io_GetOverhang);
	D(IDWriteRenderingParams, GetGamma, rp_GetGamma); D(IDWriteRenderingParams, GetEnhancedContrast, rp_GetContraste);
	D(IDWriteRenderingParams, GetClearTypeLevel, rp_GetClearType); D(IDWriteRenderingParams, GetPixelGeometry, rp_GetGeometrie); D(IDWriteRenderingParams, GetRenderingMode, rp_GetMode);
}
W(HR, DWriteCreateFactory, int type, const Guid *g, void **out) {
	static pthread_once_t once = PTHREAD_ONCE_INIT;
	pthread_once(&once, tables);
	if (!out) return E_INVALIDARG;
	Dobj *f = dobj_new(sizeof *f, vt_IDWriteFactory, NULL, 0xb859ee5a, 0, 0);
	HR r = obj_QueryInterface(f, g, out);
	obj_unref(f);
	return r;
}
