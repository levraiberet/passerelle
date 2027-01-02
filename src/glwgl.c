// opengl32 : WGL, formats de pixels de gdi32 et toutes les fonctions OpenGL, en passe-plats vers Mesa (glfn.h).
// L'image par defaut d'un contexte est un « pbuffer » a la taille de la fenetre : le programme dessine dans le
// framebuffer 0 comme sous Windows, et SwapBuffers la copie dans la fenetre (glbase.c).
#include "glb.h"
#include <time.h>

typedef struct Cible { HWND h; DC *dc; EGLSurface s; int w, h_, format, intervalle; struct Cible *next; } Cible;
typedef struct Ctx { EGLContext c; int format; struct Ctx *partage; } Ctx;
static Cible *cibles;
static pthread_mutex_t verrou = PTHREAD_MUTEX_INITIALIZER;
static __thread Ctx *courant;
static __thread DC *courant_dc;
static __thread Cible *courant_cible;

// --- formats de pixels ------------------------------------------------------------------------
// 1 a NFMT : profondeur/pochoir x multi-echantillon x double tampon. Toujours 32 bits BGRA.
static const uint8_t dz[4][2] = {{24, 8}, {24, 0}, {16, 0}, {0, 0}}, ech[3] = {0, 4, 8};
#define NFMT (4 * 3 * 2)
static PixFmt format(int i) {
	i = i < 1 || i > NFMT ? 0 : i - 1;
	return (PixFmt){.alpha = 8, .depth = dz[i % 4][0], .stencil = dz[i % 4][1], .samples = ech[i / 4 % 3], .dbl = i / 12 == 0};
}
static int cherche(bool dbl, int depth, int stencil, int samples) {
	int best = 1, score = 1 << 30;
	for (int i = 1; i <= NFMT; i++) {
		PixFmt f = format(i);
		if (f.dbl != dbl) continue;
		int s = (depth > f.depth ? 10000 : f.depth - depth) + (stencil > f.stencil ? 10000 : f.stencil - stencil) +
			abs(f.samples - samples) * 100 + (depth == 0 && f.depth == 24 ? -20 : 0); // Windows donne une profondeur meme non demandee
		if (s < score) { score = s; best = i; }
	}
	return best;
}
#pragma pack(push, 1)
typedef struct {
	uint16_t size, version;
	uint32_t flags;
	uint8_t type, color, r, rs, g, gs, b, bs, a, as, accum, ar, ag, ab, aa, depth, stencil, aux, layer, reserved;
	uint32_t lmask, vmask, dmask;
} Pfd;
#pragma pack(pop)
_Static_assert(sizeof(Pfd) == 40, "PIXELFORMATDESCRIPTOR");
static void decrit(int i, Pfd *p) {
	PixFmt f = format(i);
	*p = (Pfd){.size = 40, .version = 1, .flags = 0x20 /* OpenGL */ | 0x4 /* fenetre */ | 0x8 /* image */ | (f.dbl ? 1 : 0x10) | 0x8000 /* composition */,
		.color = 32, .r = 8, .rs = 16, .g = 8, .gs = 8, .b = 8, .a = 8, .as = 24, .depth = f.depth, .stencil = f.stencil};
}
static struct Choix { HWND h; DC *d; int format; struct Choix *next; } *choix;
static int format_de(DC *d) {
	for (struct Choix *c = choix; c; c = c->next) if (d->wnd ? c->h == d->wnd : c->d == d) return c->format;
	return 0;
}
W(int, ChoosePixelFormat, DC *d, const Pfd *p) { return p ? cherche(p->flags & 1, p->flags & 0x20000000 ? 0 : p->depth, p->stencil, 0) : 0; }
W(int, DescribePixelFormat, DC *d, int i, unsigned n, Pfd *p) {
	if (p && n >= sizeof *p && i >= 1 && i <= NFMT) decrit(i, p);
	return p && (i < 1 || i > NFMT) ? 0 : NFMT;
}
W(int, GetPixelFormat, DC *d) { return d ? format_de(d) : 0; }
W(BOOL, SetPixelFormat, DC *d, int i, const Pfd *p) {
	if (!d || i < 1 || i > NFMT) { SETERR(87); return 0; }
	pthread_mutex_lock(&verrou);
	struct Choix *c = choix;
	while (c && !(d->wnd ? c->h == d->wnd : c->d == d)) c = c->next;
	if (!c) { c = calloc(1, sizeof *c); c->h = d->wnd; c->d = d->wnd ? NULL : d; c->next = choix; choix = c; c->format = i; }
	else if (!d->wnd) c->format = i;
	bool ok = c->format == i; // comme Windows : une fenetre ne change pas de format
	pthread_mutex_unlock(&verrou);
	return ok;
}

// --- surfaces et contextes ----------------------------------------------------------------------
static void taille(DC *d, int *w, int *h) {
	Win *win = d->wnd ? win_of(d->wnd) : NULL;
	if (win) win_client(win, w, h);
	else { *w = d->w; *h = d->h; }
	*w = iclamp(*w, 1, 8192); *h = iclamp(*h, 1, 8192);
}
static Cible *cible_de(DC *d) {
	pthread_mutex_lock(&verrou);
	Cible *c = cibles;
	while (c && !(d->wnd ? c->h == d->wnd : c->dc == d)) c = c->next;
	if (!c) {
		c = calloc(1, sizeof *c);
		c->h = d->wnd; c->dc = d->wnd ? NULL : d; c->intervalle = 1;
		c->format = format_de(d) ? format_de(d) : 1;
		c->next = cibles; cibles = c;
	}
	pthread_mutex_unlock(&verrou);
	return c;
}
// Suit la taille de la fenetre : nouveau tampon si elle a change. Rend le tampon courant avec le contexte du fil.
static bool ajuste(Cible *c, DC *d, bool relier) {
	int w, h;
	taille(d, &w, &h);
	EGLSurface vieux = NULL;
	if (!c->s || w != c->w || h != c->h_) {
		PixFmt f = format(c->format);
		EGLSurface s = gl_tampon(&f, w, h);
		if (!s) return false;
		vieux = c->s;
		c->s = s; c->w = w; c->h_ = h;
		relier = true;
	}
	// un second fil sur la meme fenetre (chargement) : le tampon est deja pris, son contexte reste sans image
	bool ok = !relier || !courant || gl_courant(c->s, courant->c) || gl_courant(NULL, courant->c);
	gl_tampon_fin(vieux);
	return ok;
}
static bool prepare(Ctx *x) {
	if (x->c) return true;
	if (x->partage && !prepare(x->partage)) return false;
	PixFmt f = format(x->format);
	x->c = gl_contexte(&f, 0, 0, 0, 0, x->partage ? x->partage->c : NULL);
	return x->c != NULL;
}
W(Ctx *, wglCreateContext, DC *d) {
	if (!d || !gl_charge()) { SETERR(2000); return NULL; }
	Ctx *x = calloc(1, sizeof *x);
	x->format = format_de(d) ? format_de(d) : 1;
	return x;
}
W(Ctx *, wglCreateLayerContext, DC *d, int layer) { return layer ? NULL : w_wglCreateContext(d); }
W(BOOL, wglDeleteContext, Ctx *x) {
	if (!x) return 0;
	if (courant == x) { gl_courant(NULL, NULL); courant = NULL; courant_cible = NULL; courant_dc = NULL; }
	gl_contexte_fin(x->c);
	free(x);
	return 1;
}
W(BOOL, wglMakeCurrent, DC *d, Ctx *x) {
	if (!x) {
		if (courant) gl_courant(NULL, NULL);
		courant = NULL; courant_cible = NULL; courant_dc = NULL;
		return 1;
	}
	if (!d || !prepare(x)) { SETERR(2000); return 0; }
	Cible *c = cible_de(d);
	Ctx *avant = courant;
	courant = x;
	if (!ajuste(c, d, true)) { courant = avant; SETERR(2000); return 0; }
	courant_dc = d; courant_cible = c;
	return 1;
}
W(Ctx *, wglGetCurrentContext, void) { return courant; }
W(DC *, wglGetCurrentDC, void) { return courant_dc; }
W(BOOL, wglShareLists, Ctx *a, Ctx *b) {
	if (!a || !b || a == b || courant == b) return 0;
	if (b->c) { gl_contexte_fin(b->c); b->c = NULL; }
	b->partage = a;
	return 1;
}
W(BOOL, wglCopyContext, Ctx *a, Ctx *b, unsigned masque) { return 0; }
W(BOOL, wglDescribeLayerPlane, DC *d, int i, int l, unsigned n, void *p) { return 0; }
W(BOOL, wglRealizeLayerPalette, DC *d, int l, BOOL r) { return 0; }
W(BOOL, wglUseFontBitmapsA, DC *d, DWORD first, DWORD count, DWORD base) { return 1; } // texte bitmap GL 1.x : non dessine
W(BOOL, wglUseFontBitmapsW, DC *d, DWORD first, DWORD count, DWORD base) { return 1; }

// Image du contexte dans la section DIB ou le bitmap d'un DC memoire.
static void vers_bitmap(Cible *c) {
	DC *d = c->dc;
	Gdi *b = d->bmp;
	if (!b || !d->px) return;
	int w = imin(c->w, d->w), h = imin(c->h_, d->h);
	uint32_t *px = malloc((size_t)c->w * c->h_ * 4);
	GLint lire = 0;
	G(glGetIntegerv)(GL_READ_FRAMEBUFFER_BINDING, &lire);
	G(glBindFramebuffer)(GL_READ_FRAMEBUFFER, 0);
	G(glReadPixels)(0, 0, c->w, c->h_, GL_BGRA, GL_UNSIGNED_BYTE, px);
	G(glBindFramebuffer)(GL_READ_FRAMEBUFFER, lire);
	for (int y = 0; y < h; y++) {
		const uint32_t *s = px + (size_t)(c->h_ - 1 - y) * c->w;
		memcpy(d->px + (size_t)y * d->w, s, w * 4);
		if (b->bits && (uint8_t *)b->px != b->bits && b->bpp >= 24) {
			uint8_t *o = b->bits + (size_t)(b->topdown ? y : b->h - 1 - y) * b->stride;
			if (b->bpp == 32) memcpy(o, s, w * 4);
			else for (int x = 0; x < w; x++) { o[3 * x] = s[x]; o[3 * x + 1] = s[x] >> 8; o[3 * x + 2] = s[x] >> 16; }
		}
	}
	free(px);
}
static void montre(Cible *c, DC *d, GLenum tampon, int intervalle) {
	if (c->dc) { vers_bitmap(c); return; }
	vue_presente(c->h, 0, tampon, c->w, c->h_, true, intervalle);
}
W(BOOL, SwapBuffers, DC *d) {
	if (!d) return 0;
	Cible *c = cible_de(d);
	if (!courant || !c->s) return 0;
	Cible *avant = courant_cible;
	if (c != avant && !gl_courant(c->s, courant->c)) return 0;
	G(glFlush)();
	montre(c, d, GL_BACK, c->intervalle);
	if (c != avant && avant) gl_courant(avant->s, courant->c);
	else ajuste(c, d, false); // la fenetre a pu changer de taille pendant la presentation
	return 1;
}
W(BOOL, wglSwapBuffers, DC *d) { return w_SwapBuffers(d); }
W(BOOL, wglSwapLayerBuffers, DC *d, unsigned planes) { return w_SwapBuffers(d); }
// Sans double tampon, l'image apparait a glFlush/glFinish.
static void avant_vidage(void) {
	if (courant_cible && !format(courant_cible->format).dbl) montre(courant_cible, courant_dc, GL_FRONT, 0);
}
static WINAPI void t_glFlush(void) { G(glFlush)(); avant_vidage(); }
static WINAPI void t_glFinish(void) { G(glFinish)(); avant_vidage(); }
static WINAPI void t_glViewport(GLint x, GLint y, GLsizei w, GLsizei h) { // apres WM_SIZE : le tampon suit avant de dessiner
	if (courant_cible && courant_dc && courant_cible->h) ajuste(courant_cible, courant_dc, false);
	G(glViewport)(x, y, w, h);
}
EXPORT("glFlush", t_glFlush)
EXPORT("glFinish", t_glFinish)
EXPORT("glViewport", t_glViewport)

typedef void (WINAPI *Debug)(GLenum, GLenum, GLuint, GLenum, GLsizei, const GLchar *, const void *);
static Debug debug_fn;
static const void *debug_user;
static void debug_relai(GLenum a, GLenum b, GLuint c, GLenum d, GLsizei n, const GLchar *m, const void *u) { if (debug_fn) debug_fn(a, b, c, d, n, m, debug_user); }
static WINAPI void t_glDebugMessageCallback(Debug f, const void *user) {
	debug_fn = f; debug_user = user;
	void (*poser)(void *, const void *) = (void (*)(void *, const void *))gl_sym("glDebugMessageCallback");
	if (poser) poser(f ? (void *)debug_relai : NULL, NULL);
}

// --- passe-plats ---------------------------------------------------------------------------------
#define GLB(r, n, p, a) static WINAPI r t_##n p { return G(n) a; } EXPORT(#n, t_##n)
#define GLE(r, n, p, a) static WINAPI r t_##n p { return G(n) a; }
#include "glfn.h"
#undef GLB
#undef GLE
typedef struct { const char *nom; void *fn; } Nom;
#define GLB(r, n, p, a) {#n, (void *)t_##n},
#define GLE GLB
static const Nom noms[] = {
#include "glfn.h"
	{"glFlush", (void *)t_glFlush}, {"glFinish", (void *)t_glFinish}, {"glViewport", (void *)t_glViewport},
	{"glDebugMessageCallback", (void *)t_glDebugMessageCallback}, {"glDebugMessageCallbackARB", (void *)t_glDebugMessageCallback},
	{"glDebugMessageCallbackKHR", (void *)t_glDebugMessageCallback}};
#undef GLB
#undef GLE

// --- extensions WGL -------------------------------------------------------------------------------
static const char *const wgl_ext = "WGL_ARB_extensions_string WGL_EXT_extensions_string WGL_ARB_create_context WGL_ARB_create_context_profile "
	"WGL_ARB_pixel_format WGL_ARB_multisample WGL_EXT_swap_control WGL_ARB_framebuffer_sRGB";
static WINAPI const char *x_wglGetExtensionsStringARB(DC *d) { return wgl_ext; }
static WINAPI const char *x_wglGetExtensionsStringEXT(void) { return wgl_ext; }
static WINAPI BOOL x_wglSwapIntervalEXT(int n) { if (!courant_cible) return 0; courant_cible->intervalle = n; return 1; }
static WINAPI int x_wglGetSwapIntervalEXT(void) { return courant_cible ? courant_cible->intervalle : 1; }
static WINAPI Ctx *x_wglCreateContextAttribsARB(DC *d, Ctx *share, const int *a) {
	int major = 1, minor = 0, flags = 0, profil = 1;
	for (; a && *a; a += 2) {
		if (a[0] == 0x2091) major = a[1];
		else if (a[0] == 0x2092) minor = a[1];
		else if (a[0] == 0x2094) flags = a[1];
		else if (a[0] == 0x9126) profil = a[1];
	}
	if (!d || !gl_charge() || (share && !prepare(share))) return NULL;
	Ctx *x = calloc(1, sizeof *x);
	x->format = format_de(d) ? format_de(d) : 1;
	PixFmt f = format(x->format);
	// en dessous de 3.2 sans « forward compatible » : le contexte le plus recent compatible, comme les pilotes Windows
	bool vieux = (major < 3 || (major == 3 && minor < 2)) && !(flags & 2);
	x->c = gl_contexte(&f, vieux ? 0 : major, minor, profil, flags & 3, share ? share->c : NULL);
	if (!x->c) { free(x); SETERR(0x2095); return NULL; }
	return x;
}
static int attribut(int i, int a) {
	PixFmt f = format(i);
	switch (a) {
	case 0x2000: return NFMT;           // NUMBER_PIXEL_FORMATS
	case 0x2001: case 0x2010: return 1;  // DRAW_TO_WINDOW, SUPPORT_OPENGL
	case 0x2002: return 1;              // DRAW_TO_BITMAP
	case 0x2003: return 0x2027;         // ACCELERATION : complete
	case 0x2011: return f.dbl;
	case 0x2013: return 0x202B;         // PIXEL_TYPE : RGBA
	case 0x2014: return 32;             // COLOR_BITS
	case 0x2015: case 0x2017: case 0x2019: return 8;
	case 0x2016: return 16;             // RED_SHIFT
	case 0x2018: return 8;
	case 0x201B: return f.alpha;
	case 0x201C: return 24;
	case 0x2022: return f.depth;
	case 0x2023: return f.stencil;
	case 0x2041: return f.samples != 0;  // SAMPLE_BUFFERS
	case 0x2042: return f.samples;
	case 0x20A9: return 0;              // FRAMEBUFFER_SRGB_CAPABLE
	default: return 0;
	}
}
static WINAPI BOOL x_wglGetPixelFormatAttribivARB(DC *d, int i, int layer, unsigned n, const int *a, int *v) {
	if (i < 0 || i > NFMT) return 0;
	for (unsigned k = 0; k < n; k++) v[k] = attribut(i ? i : 1, a[k]);
	return 1;
}
static WINAPI BOOL x_wglGetPixelFormatAttribfvARB(DC *d, int i, int layer, unsigned n, const int *a, float *v) {
	if (i < 0 || i > NFMT) return 0;
	for (unsigned k = 0; k < n; k++) v[k] = attribut(i ? i : 1, a[k]);
	return 1;
}
static WINAPI BOOL x_wglChoosePixelFormatARB(DC *d, const int *a, const float *fa, unsigned max, int *out, unsigned *n) {
	int depth = 0, stencil = 0, samples = 0, dbl = 1;
	for (; a && *a; a += 2) {
		if (a[0] == 0x2022) depth = a[1];
		else if (a[0] == 0x2023) stencil = a[1];
		else if (a[0] == 0x2042) samples = a[1];
		else if (a[0] == 0x2011) dbl = a[1] != 0;
		else if (a[0] == 0x2041 && !a[1]) samples = 0;
		else if (a[0] == 0x2014 && a[1] > 32) { if (n) *n = 0; return 1; } // rien au-dela de 8 bits par couleur
	}
	int f = cherche(dbl, depth, stencil, samples);
	if (samples > 8 || format(f).samples < samples) { if (n) *n = 0; return 1; }
	if (max && out) out[0] = f;
	if (n) *n = max ? 1 : 0;
	return 1;
}
#define WX(n) {#n, (void *)x_##n}
static const Nom wgls[] = {WX(wglGetExtensionsStringARB), WX(wglGetExtensionsStringEXT), WX(wglSwapIntervalEXT), WX(wglGetSwapIntervalEXT),
	WX(wglCreateContextAttribsARB), WX(wglGetPixelFormatAttribivARB), WX(wglGetPixelFormatAttribfvARB), WX(wglChoosePixelFormatARB)};
W(void *, wglGetProcAddress, const char *n) {
	if (!n || !courant) { SETERR(6); return NULL; }
	for (size_t i = 0; i < sizeof wgls / sizeof *wgls; i++) if (!strcmp(n, wgls[i].nom)) return wgls[i].fn;
	if (!strncmp(n, "gl", 2) && gl_sym(n)) for (size_t i = 0; i < sizeof noms / sizeof *noms; i++) if (!strcmp(n, noms[i].nom)) return noms[i].fn;
	if (getenv("PASSERELLE_DEBUG")) fprintf(stderr, "wglGetProcAddress : absente %s\n", n);
	SETERR(127);
	return NULL;
}
