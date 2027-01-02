// Base graphique : Mesa (dans les logiciels du SSD) est dynamique et la passerelle statique ne peut pas la charger. La meme
// source est donc aussi liee en dynamique (musl) : main.c y passe la main quand le programme dessine en 3D (gl_relais),
// par « atelier » qui montre les logiciels. Aucun intermediaire ensuite : les appels GL vont droit a Mesa, et l'image est
// remise au bureau dans une sous-surface (dmabuf si la puce le permet, sinon memoire partagee).
#include "glb.h"
#include <dlfcn.h>
#include <poll.h>
#include <sys/auxv.h>
#include <time.h>
#include <wayland-client.h>
#include "linux-dmabuf-client.h"

#ifndef __i386__ // EGL et Mesa ; en 32 bits ces fonctions sont dans gl32_client.c
void *gl_fp[GL_NFN];
static void *egl_lib, *egl_dpy;
typedef void *(*GetProc)(const char *);
static GetProc get_proc;
static int (*eInitialize)(void *, int *, int *);
static int (*eBindAPI)(unsigned);
static int (*eChooseConfig)(void *, const int *, void **, int, int *);
static void *(*eCreateContext)(void *, void *, void *, const int *);
static int (*eDestroyContext)(void *, void *);
static void *(*eCreatePbufferSurface)(void *, void *, const int *);
static int (*eDestroySurface)(void *, void *);
static int (*eMakeCurrent)(void *, void *, void *, void *);
static void *(*eGetCurrentContext)(void);
static void *(*eGetPlatformDisplay)(unsigned, void *, const intptr_t *);
static void *(*eCreateImage)(void *, void *, unsigned, void *, const intptr_t *);
static int (*eDestroyImage)(void *, void *);
static void (*imageRenderbuffer)(GLenum, void *);

static uintptr_t nothing(void) { return 0; } // fonction que Mesa n'offre pas
void *gl_sym(const char *n) { return get_proc ? get_proc(n) : NULL; }
static void charge(void) {
	egl_lib = dlopen("libEGL.so.1", RTLD_NOW | RTLD_LOCAL);
	if (!egl_lib) { fprintf(stderr, "passerelle : affichage 3D indisponible (%s)\n", dlerror()); return; }
	get_proc = (GetProc)dlsym(egl_lib, "eglGetProcAddress");
	if (!get_proc) return;
	#define E(n) *(void **)&e##n = dlsym(egl_lib, "egl" #n)
	E(Initialize); E(BindAPI); E(ChooseConfig); E(CreateContext); E(DestroyContext); E(CreatePbufferSurface);
	E(DestroySurface); E(MakeCurrent); E(GetCurrentContext);
	*(void **)&eGetPlatformDisplay = get_proc("eglGetPlatformDisplay");
	*(void **)&eCreateImage = get_proc("eglCreateImage");
	*(void **)&eDestroyImage = get_proc("eglDestroyImage");
	void *d = eGetPlatformDisplay ? eGetPlatformDisplay(0x31DD /* surfaceless */, NULL, NULL) : NULL;
	int ma, mi;
	if (!d || !eInitialize(d, &ma, &mi) || !eBindAPI(0x30A2 /* OpenGL */)) { fprintf(stderr, "passerelle : pas de pilote 3D (EGL)\n"); return; }
	egl_dpy = d;
	void *f;
	#define GLB(r, n, p, a) if ((f = get_proc(#n))) gl_fp[I_##n] = f;
	#define GLE GLB
	#include "glfn.h"
	#undef GLB
	#undef GLE
	gl_fp[I_glFlush] = get_proc("glFlush"); gl_fp[I_glFinish] = get_proc("glFinish"); gl_fp[I_glViewport] = get_proc("glViewport");
	*(void **)&imageRenderbuffer = get_proc("glEGLImageTargetRenderbufferStorageOES");
}
__attribute__((constructor)) static void talons(void) { for (int i = 0; i < GL_NFN; i++) gl_fp[i] = (void *)nothing; }
bool gl_charge(void) {
	static pthread_once_t once = PTHREAD_ONCE_INIT;
	if (getauxval(AT_BASE)) pthread_once(&once, charge); // variante statique : pas de chargeur, rien a tenter
	return egl_dpy != NULL;
}

static void *config(const PixFmt *f) {
	int a[] = {0x3033 /* SURFACE_TYPE */, 1 /* pbuffer */, 0x3040 /* RENDERABLE */, 8 /* OpenGL */, 0x3024, 8, 0x3023, 8, 0x3022, 8,
		0x3021 /* ALPHA */, f->alpha, 0x3025 /* DEPTH */, f->depth, 0x3026 /* STENCIL */, f->stencil,
		0x3031 /* SAMPLES */, f->samples, 0x3032 /* SAMPLE_BUFFERS */, f->samples ? 1 : 0, 0x3038};
	void *c[64];
	int n = 0;
	if (!eChooseConfig(egl_dpy, a, c, 64, &n) || !n) return NULL;
	return c[0];
}
EGLContext gl_contexte(const PixFmt *f, int major, int minor, int profil, int drapeaux, EGLContext partage) {
	if (!gl_charge()) return NULL;
	int a[12], n = 0;
	if (major) {
		a[n++] = 0x3098; a[n++] = major; a[n++] = 0x30FB; a[n++] = minor;
		if (major > 3 || (major == 3 && minor >= 2)) { a[n++] = 0x30FD; a[n++] = profil & 1 ? 1 : 2; }
		if (drapeaux & 1) { a[n++] = 0x31B0; a[n++] = 1; }
		if (drapeaux & 2) { a[n++] = 0x31B1; a[n++] = 1; }
	}
	a[n] = 0x3038;
	eBindAPI(0x30A2);
	void *c = config(f);
	return c ? eCreateContext(egl_dpy, c, partage, a) : NULL;
}
void gl_contexte_fin(EGLContext c) { if (c) eDestroyContext(egl_dpy, c); }
EGLSurface gl_tampon(const PixFmt *f, int w, int h) {
	if (!gl_charge()) return NULL;
	int a[] = {0x3057, imax(w, 1), 0x3056, imax(h, 1), 0x3038};
	void *c = config(f);
	return c ? eCreatePbufferSurface(egl_dpy, c, a) : NULL;
}
void gl_tampon_fin(EGLSurface s) { if (s) eDestroySurface(egl_dpy, s); }
bool gl_courant(EGLSurface s, EGLContext c) {
	if (!egl_dpy) return false;
	eBindAPI(0x30A2); // propre a chaque fil
	return eMakeCurrent(egl_dpy, s, s, c);
}
EGLContext gl_contexte_courant(void) { return egl_dpy ? eGetCurrentContext() : NULL; }
bool gl_sym_present(int i) { return gl_fp[i] != (void *)nothing; }
#endif

// --- presentation -------------------------------------------------------------------------------
struct wl_surface *ecran_wl(Surface *s, struct wl_display **d); // ecran.c
typedef struct Vue {
	HWND h;
	Surface *parent;
	struct wl_surface *s;
	struct wl_subsurface *sub;
	Tampon t[3];
	Lecture l; // sortie par le processeur
	int w, h_, x, y;
	uint64_t due;
	bool montree;
	struct Vue *next;
} Vue;
static Vue *vues;
static pthread_mutex_t vlock = PTHREAD_MUTEX_INITIALIZER;
static struct wl_display *dpy;
static struct wl_event_queue *file;
static struct wl_compositor *comp;
static struct wl_subcompositor *subcomp;
static struct wl_shm *shm;
static struct zwp_linux_dmabuf_v1 *dmabuf;
static bool lineaire; // le bureau lit les images de la puce
static void *gbm;
static void *(*gbm_create)(void *, int, int, uint32_t, uint32_t);
static int (*gbm_fd)(void *);
static uint32_t (*gbm_stride)(void *);
static void (*gbm_destroy)(void *);

static void released(void *d, struct wl_buffer *b) { ((Tampon *)d)->busy = false; }
static const struct wl_buffer_listener buf_l = {released};
static void d_format(void *d, struct zwp_linux_dmabuf_v1 *z, uint32_t f) {}
static void d_modifier(void *d, struct zwp_linux_dmabuf_v1 *z, uint32_t f, uint32_t hi, uint32_t lo) { if (f == 0x34325258 /* XR24 */) lineaire = true; }
static const struct zwp_linux_dmabuf_v1_listener dmabuf_l = {d_format, d_modifier};
static void global(void *d, struct wl_registry *r, uint32_t name, const char *i, uint32_t v) {
	if (!strcmp(i, "wl_compositor")) comp = wl_registry_bind(r, name, &wl_compositor_interface, v < 4 ? v : 4);
	else if (!strcmp(i, "wl_subcompositor")) subcomp = wl_registry_bind(r, name, &wl_subcompositor_interface, 1);
	else if (!strcmp(i, "wl_shm")) shm = wl_registry_bind(r, name, &wl_shm_interface, 1);
	else if (!strcmp(i, "zwp_linux_dmabuf_v1") && v >= 3) {
		dmabuf = wl_registry_bind(r, name, &zwp_linux_dmabuf_v1_interface, 3);
		zwp_linux_dmabuf_v1_add_listener(dmabuf, &dmabuf_l, NULL);
	}
}
static void global_remove(void *d, struct wl_registry *r, uint32_t name) {}
static const struct wl_registry_listener reg_l = {global, global_remove};
#ifndef __i386__
static void gbm_ouvre(void) {
	const char *e = getenv("PASSERELLE_DMABUF");
	if ((e && !strcmp(e, "non")) || !lineaire || !imageRenderbuffer || !eCreateImage) return;
	void *l = dlopen("libgbm.so.1", RTLD_NOW | RTLD_LOCAL);
	int fd = open("/dev/dri/renderD128", O_RDWR | O_CLOEXEC);
	if (!l || fd < 0) return;
	void *(*dev)(int) = (void *)dlsym(l, "gbm_create_device");
	*(void **)&gbm_create = dlsym(l, "gbm_bo_create");
	*(void **)&gbm_fd = dlsym(l, "gbm_bo_get_fd");
	*(void **)&gbm_stride = dlsym(l, "gbm_bo_get_stride");
	*(void **)&gbm_destroy = dlsym(l, "gbm_bo_destroy");
	if (dev && gbm_create && gbm_fd && gbm_stride && gbm_destroy) gbm = dev(fd);
}
#endif
static bool wayland(struct wl_display *d) { // nos propres objets, sur notre file : utilisables depuis le fil qui dessine
	static int tried;
	if (tried) return tried > 0;
	tried = -1;
	dpy = d;
	file = wl_display_create_queue(d);
	struct wl_display *w = wl_proxy_create_wrapper(d);
	wl_proxy_set_queue((struct wl_proxy *)w, file);
	struct wl_registry *r = wl_display_get_registry(w);
	wl_proxy_wrapper_destroy(w);
	wl_registry_add_listener(r, &reg_l, NULL);
	wl_display_roundtrip_queue(d, file);
	wl_display_roundtrip_queue(d, file); // formats de dmabuf
	if (!comp || !subcomp || !shm) return false;
#ifndef __i386__
	gbm_ouvre();
#endif
	tried = 1;
	return true;
}
#ifdef __i386__
static void lecture_fin(Lecture *l);
#endif
static void libere(Tampon *t) {
	if (t->b) wl_buffer_destroy(t->b);
	if (t->px) munmap(t->px, t->len);
#ifndef __i386__
	if (t->ctx && t->ctx == gl_contexte_courant()) { G(glDeleteFramebuffers)(1, &t->fbo); G(glDeleteRenderbuffers)(1, &t->rb); }
	if (t->image) eDestroyImage(egl_dpy, t->image);
	if (t->bo) gbm_destroy(t->bo);
#endif
	memset(t, 0, sizeof *t);
}
static void detruit(Vue *v) {
	for (int i = 0; i < 3; i++) libere(&v->t[i]);
	lecture_fin(&v->l);
	if (v->sub) wl_subsurface_destroy(v->sub);
	if (v->s) wl_surface_destroy(v->s);
	v->sub = NULL; v->s = NULL; v->parent = NULL; v->montree = false; v->x = v->y = -1;
}
#ifndef __i386__
// Renderbuffer et FBO d'une image de sortie, dans le contexte courant (les FBO ne se partagent pas).
static bool cible(Tampon *t, int w, int h) {
	if (t->ctx == gl_contexte_courant() && t->fbo) return true;
	G(glGenFramebuffers)(1, &t->fbo);
	G(glGenRenderbuffers)(1, &t->rb);
	G(glBindRenderbuffer)(GL_RENDERBUFFER, t->rb);
	if (t->image) imageRenderbuffer(GL_RENDERBUFFER, t->image);
	else G(glRenderbufferStorage)(GL_RENDERBUFFER, GL_RGBA8, w, h);
	G(glBindFramebuffer)(GL_FRAMEBUFFER, t->fbo);
	G(glFramebufferRenderbuffer)(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, t->rb);
	t->ctx = gl_contexte_courant();
	return G(glCheckFramebufferStatus)(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
}
static bool tampon_gpu(Tampon *t, int w, int h) {
	t->bo = gbm_create(gbm, w, h, 0x34325258, 1 << 2 | 1 << 4 /* rendu, lineaire */);
	if (!t->bo) return false;
	int fd = gbm_fd(t->bo);
	uint32_t pas = gbm_stride(t->bo);
	if (fd < 0) return false;
	intptr_t a[] = {0x3057, w, 0x3056, h, 0x3271, 0x34325258, 0x3272, fd, 0x3273, 0, 0x3274, pas, 0x3038};
	t->image = eCreateImage(egl_dpy, NULL, 0x3270 /* dma_buf */, NULL, a);
	if (t->image) {
		struct zwp_linux_buffer_params_v1 *p = zwp_linux_dmabuf_v1_create_params(dmabuf);
		zwp_linux_buffer_params_v1_add(p, fd, 0, 0, pas, 0, 0);
		t->b = zwp_linux_buffer_params_v1_create_immed(p, w, h, 0x34325258, 0);
		zwp_linux_buffer_params_v1_destroy(p);
	}
	close(fd);
	return t->b != NULL;
}
#endif
static bool tampon_shm(Tampon *t, int w, int h) {
	size_t len = (size_t)w * h * 4;
	int fd = memfd_create("image3d", MFD_CLOEXEC);
	if (fd < 0 || ftruncate(fd, len)) { if (fd >= 0) close(fd); return false; }
	uint32_t *px = mmap(NULL, len, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
	if (px == MAP_FAILED) { close(fd); return false; }
	struct wl_shm_pool *p = wl_shm_create_pool(shm, fd, len);
	t->b = wl_shm_pool_create_buffer(p, 0, w, h, w * 4, WL_SHM_FORMAT_XRGB8888);
	wl_shm_pool_destroy(p);
	close(fd);
	t->px = px; t->len = len;
	return true;
}
#ifndef __i386__
// Etat du programme que la copie derange, a remettre ensuite.
typedef struct { GLint lire, ecrire, rb, pack, align, ligne, sl, sp, tampon; GLboolean ciseau, srgb; } Etat;
static void sauve(Etat *e) {
	G(glGetIntegerv)(GL_READ_FRAMEBUFFER_BINDING, &e->lire);
	G(glGetIntegerv)(GL_DRAW_FRAMEBUFFER_BINDING, &e->ecrire);
	G(glGetIntegerv)(GL_RENDERBUFFER_BINDING, &e->rb);
	G(glGetIntegerv)(GL_PIXEL_PACK_BUFFER_BINDING, &e->pack);
	G(glGetIntegerv)(GL_PACK_ALIGNMENT, &e->align);
	G(glGetIntegerv)(GL_PACK_ROW_LENGTH, &e->ligne);
	G(glGetIntegerv)(GL_PACK_SKIP_ROWS, &e->sl);
	G(glGetIntegerv)(GL_PACK_SKIP_PIXELS, &e->sp);
	e->ciseau = G(glIsEnabled)(GL_SCISSOR_TEST);
	e->srgb = G(glIsEnabled)(GL_FRAMEBUFFER_SRGB);
	G(glDisable)(GL_SCISSOR_TEST);
	G(glDisable)(GL_FRAMEBUFFER_SRGB);
	G(glBindBuffer)(GL_PIXEL_PACK_BUFFER, 0);
	G(glPixelStorei)(GL_PACK_ALIGNMENT, 4);
	G(glPixelStorei)(GL_PACK_ROW_LENGTH, 0);
	G(glPixelStorei)(GL_PACK_SKIP_ROWS, 0);
	G(glPixelStorei)(GL_PACK_SKIP_PIXELS, 0);
}
static void remet(const Etat *e) {
	G(glBindFramebuffer)(GL_READ_FRAMEBUFFER, e->lire);
	G(glBindFramebuffer)(GL_DRAW_FRAMEBUFFER, e->ecrire);
	G(glBindRenderbuffer)(GL_RENDERBUFFER, e->rb);
	G(glBindBuffer)(GL_PIXEL_PACK_BUFFER, e->pack);
	G(glPixelStorei)(GL_PACK_ALIGNMENT, e->align);
	G(glPixelStorei)(GL_PACK_ROW_LENGTH, e->ligne);
	G(glPixelStorei)(GL_PACK_SKIP_ROWS, e->sl);
	G(glPixelStorei)(GL_PACK_SKIP_PIXELS, e->sp);
	if (e->ciseau) G(glEnable)(GL_SCISSOR_TEST);
	if (e->srgb) G(glEnable)(GL_FRAMEBUFFER_SRGB);
}
#endif
static uint64_t ms_now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1000000ull + t.tv_nsec / 1000; }
static void cadence(Vue *v, int intervalle) { // comme la synchronisation verticale : pas plus d'une image par rafraichissement
	if (intervalle <= 0) return;
	uint64_t n = ms_now();
	if (v->due > n && v->due - n < 100000) { struct timespec t = {0, (v->due - n) * 1000}; nanosleep(&t, NULL); n = v->due; }
	v->due = n + 16667u * (intervalle > 4 ? 4 : intervalle);
}
#ifndef __i386__
static void taille_rb(const Tampon *t, int w, int h) {
	G(glBindRenderbuffer)(GL_RENDERBUFFER, t->rb);
	G(glRenderbufferStorage)(GL_RENDERBUFFER, GL_RGBA8, w, h);
}
// Copie (avec retournement et mise a la taille) vers le FBO dst, laisse celui-ci en lecture.
static void copie(Lecture *v, GLuint fbo, GLenum tampon, int sw, int sh, GLuint dst, int w, int h, bool flip) {
	GLint avant = 0, samples = 0;
	G(glBindFramebuffer)(GL_FRAMEBUFFER, fbo);
	G(glGetIntegerv)(GL_SAMPLE_BUFFERS, &samples);
	G(glBindFramebuffer)(GL_READ_FRAMEBUFFER, fbo);
	G(glGetIntegerv)(GL_READ_BUFFER, &avant);
	G(glReadBuffer)(tampon);
	if (samples && cible(&v->resolu, sw, sh)) { // le multi-echantillon se reduit sans retournement ni etirement
		if (v->sw != sw || v->sh != sh) { taille_rb(&v->resolu, sw, sh); v->sw = sw; v->sh = sh; }
		G(glBindFramebuffer)(GL_READ_FRAMEBUFFER, fbo);
		G(glBindFramebuffer)(GL_DRAW_FRAMEBUFFER, v->resolu.fbo);
		G(glBlitFramebuffer)(0, 0, sw, sh, 0, 0, sw, sh, GL_COLOR_BUFFER_BIT, GL_NEAREST);
		G(glReadBuffer)(avant);
		G(glBindFramebuffer)(GL_READ_FRAMEBUFFER, v->resolu.fbo);
		G(glGetIntegerv)(GL_READ_BUFFER, &avant);
		G(glReadBuffer)(GL_COLOR_ATTACHMENT0);
	}
	G(glBindFramebuffer)(GL_DRAW_FRAMEBUFFER, dst);
	G(glBlitFramebuffer)(0, 0, sw, sh, 0, flip ? h : 0, w, flip ? 0 : h, GL_COLOR_BUFFER_BIT, sw == w && sh == h ? GL_NEAREST : GL_LINEAR);
	G(glReadBuffer)(avant);
	G(glBindFramebuffer)(GL_READ_FRAMEBUFFER, dst);
	G(glReadBuffer)(GL_COLOR_ATTACHMENT0);
}
static bool scene(Lecture *v, int w, int h) {
	if (!cible(&v->scene, w, h)) return false;
	if (v->sc_w != w || v->sc_h != h) { taille_rb(&v->scene, w, h); v->sc_w = w; v->sc_h = h; }
	return true;
}
// Lit fbo/tampon (sw x sh) a la taille w x h, dans px (BGRA, haut en premier si flip).
void lecture_ecran(Lecture *l, GLuint fbo, GLenum tampon, int sw, int sh, int w, int h, bool flip, void *px) {
	Etat e;
	sauve(&e);
	if (scene(l, w, h)) {
		copie(l, fbo, tampon, sw, sh, l->scene.fbo, w, h, flip);
		G(glReadPixels)(0, 0, w, h, GL_BGRA, GL_UNSIGNED_BYTE, px);
	}
	remet(&e);
}
void lecture_fin(Lecture *l) {
	libere(&l->scene); libere(&l->resolu);
	l->sw = l->sc_w = 0;
}
#else
typedef int Etat;
static void sauve(Etat *e) {}
static void remet(const Etat *e) {}
static _Atomic uint32_t lectures;
static void lecture_ecran(Lecture *l, GLuint fbo, GLenum tampon, int sw, int sh, int w, int h, bool flip, void *px) {
	if (!l->id) l->id = atomic_fetch_add(&lectures, 1) + 1;
	gl32_lit(l->id, fbo, tampon, sw, sh, w, h, flip, px);
}
static void lecture_fin(Lecture *l) { if (l->id) gl32_lit_fin(l->id); l->id = 0; }
#endif
void vue_presente(HWND hwnd, GLuint fbo, GLenum tampon, int sw, int sh, bool flip, int intervalle) {
	Win *w = win_of(hwnd);
	if (!w) return;
	pthread_mutex_lock(&vlock);
	Vue *v = vues;
	while (v && v->h != hwnd) v = v->next;
	if (!v) { v = calloc(1, sizeof *v); v->h = hwnd; v->x = v->y = -1; v->next = vues; vues = v; }
	for (Vue *o = vues; o; o = o->next) if (o != v && o->s && !win_of(o->h)) detruit(o); // fenetres disparues
	cadence(v, intervalle);
	Win *t = top_of(w);
	bool fil = teb()->tid == t->tid;
	int cw, ch, ox, oy;
	win_client(w, &cw, &ch);
	win_abs(w, &ox, &oy);
	if (fil) { if (t->dirty) present_all(); ecran_wait(0); }
	if (cw <= 0 || ch <= 0 || !win_shown(w) || !t->canvas) {
		if (v->montree) { wl_surface_attach(v->s, NULL, 0, 0); wl_surface_commit(v->s); wl_display_flush(dpy); v->montree = false; }
		pthread_mutex_unlock(&vlock);
		return;
	}
	cw = imin(cw, 8192); ch = imin(ch, 8192);
	Etat e;
	sauve(&e);
	struct wl_display *d = NULL;
	struct wl_surface *ps = t->surf ? ecran_wl(t->surf, &d) : NULL;
	// sous-surface quand rien ne doit passer par-dessus ; sinon (menus) l'image rejoint la toile de la fenetre
	if (ps && wayland(d) && !menu_height(t) && !menu_active()) {
		if (v->parent != t->surf || !v->s) {
			detruit(v);
			v->parent = t->surf;
			v->s = wl_compositor_create_surface(comp);
			v->sub = wl_subcompositor_get_subsurface(subcomp, v->s, ps);
			wl_subsurface_set_desync(v->sub);
			struct wl_region *r = wl_compositor_create_region(comp); // la souris reste a la fenetre
			wl_surface_set_input_region(v->s, r);
			wl_region_destroy(r);
		}
		if (v->x != ox || v->y != oy) { wl_subsurface_set_position(v->sub, ox, oy); v->x = ox; v->y = oy; }
		if (v->w != cw || v->h_ != ch) { for (int i = 0; i < 3; i++) libere(&v->t[i]); v->w = cw; v->h_ = ch; }
		wl_display_dispatch_queue_pending(dpy, file);
		int i = 0;
		while (i < 3 && v->t[i].busy) i++;
		if (i == 3) { wl_display_roundtrip_queue(dpy, file); for (i = 0; i < 3 && v->t[i].busy; i++) {} }
		if (i < 3) {
			Tampon *b = &v->t[i];
			if (!b->b) {
#ifndef __i386__
				if (gbm && !tampon_gpu(b, cw, ch)) { libere(b); gbm = NULL; }
#endif
				if (!b->b && !tampon_shm(b, cw, ch)) goto fin;
				wl_buffer_add_listener(b->b, &buf_l, b);
				static bool dit;
				if (!dit && getenv("PASSERELLE_DEBUG")) { dit = true; fprintf(stderr, "image vers le bureau : %s, rendu %s\n", b->bo ? "partagee avec la puce (dmabuf)" : "recopiee (memoire partagee)", (const char *)G(glGetString)(GL_RENDERER)); }
			}
#ifndef __i386__
			if (b->bo) { // la puce ecrit directement l'image lue par le bureau
				if (cible(b, cw, ch)) { copie(&v->l, fbo, tampon, sw, sh, b->fbo, cw, ch, flip); G(glFinish)(); }
			} else
#endif
				lecture_ecran(&v->l, fbo, tampon, sw, sh, cw, ch, flip, b->px);
			wl_surface_attach(v->s, b->b, 0, 0);
			wl_surface_damage_buffer(v->s, 0, 0, cw, ch);
			wl_surface_commit(v->s);
			b->busy = true;
			v->montree = true;
			wl_display_flush(dpy);
		}
	} else {
		if (v->montree) { wl_surface_attach(v->s, NULL, 0, 0); wl_surface_commit(v->s); v->montree = false; }
		static uint32_t *px;
		static size_t cap;
		if ((size_t)cw * ch > cap) { cap = (size_t)cw * ch; px = realloc(px, cap * 4); }
		if (px) {
			lecture_ecran(&v->l, fbo, tampon, sw, sh, cw, ch, flip, px);
			Rect c = intersect(rect(ox, oy, cw, ch), rect(0, 0, t->cw, t->ch));
			for (int y = c.y; y < c.y + c.h; y++) {
				uint32_t *o = t->canvas + (size_t)y * t->cw + c.x;
				const uint32_t *s = px + (size_t)(y - oy) * cw + (c.x - ox);
				for (int x = 0; x < c.w; x++) o[x] = s[x] | 0xff000000;
			}
			t->dirty = true;
			if (fil) present_all(); else ecran_wake();
		}
	}
fin:
	remet(&e);
	pthread_mutex_unlock(&vlock);
}
