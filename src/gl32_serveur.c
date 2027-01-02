// Serveur de gl32.h (dans passerelle-gl, 64 bits) : lit les anneaux du programme 32 bits et execute sur Mesa.
// Un fil par anneau, comme un fil du programme : les contextes courants suivent tout seuls. Il s'arrete quand le
// programme ferme sa prise (fin ou plantage). Lance par lui, il est dans le meme bac a sable.
#ifndef __i386__
#include "gl32.h"
#include <sys/socket.h>

int gl_serveur(int sock);

#define NOBJ 1024
typedef struct { uint32_t id; void *p; } Objet;
static Objet contextes[NOBJ], tampons[NOBJ];
static GLsync syncs[4096];
static pthread_mutex_t verrou = PTHREAD_MUTEX_INITIALIZER;
static void **objet(Objet *t, uint32_t id, bool cree) {
	Objet *libre = NULL;
	for (int i = 0; i < NOBJ; i++) {
		if (t[i].id == id) return &t[i].p;
		if (!libre && !t[i].id) libre = &t[i];
	}
	if (!cree || !libre) return NULL;
	libre->id = id;
	return &libre->p;
}
static void *pris(Objet *t, uint32_t id, bool oublie) {
	pthread_mutex_lock(&verrou);
	void **p = id ? objet(t, id, false) : NULL, *r = p ? *p : NULL;
	if (p && oublie) { *p = NULL; ((Objet *)((char *)p - offsetof(Objet, p)))->id = 0; }
	pthread_mutex_unlock(&verrou);
	return r;
}
static bool garde(Objet *t, uint32_t id, void *v) {
	pthread_mutex_lock(&verrou);
	void **p = v ? objet(t, id, true) : NULL;
	if (p) *p = v;
	pthread_mutex_unlock(&verrou);
	return p;
}
static uint32_t sync_garde(GLsync s) {
	uint32_t r = 0;
	pthread_mutex_lock(&verrou);
	for (uint32_t i = 1; s && i < 4096 && !r; i++) if (!syncs[i]) { syncs[i] = s; r = i; }
	pthread_mutex_unlock(&verrou);
	return r;
}
static GLsync sync_de(uint32_t i) { return i && i < 4096 ? syncs[i] : NULL; }
static void sync_oublie(uint32_t i) { if (i && i < 4096) syncs[i] = NULL; }
static void *ptr_de(uint8_t **b, uint32_t l) {
	if (l == NUL) return NULL;
	if (l == DECALAGE) { void *r = (void *)(uintptr_t)*(uint64_t *)*b; *b += 8; return r; }
	void *r = *b;
	*b += AL(l);
	return r;
}
#define PTR(b, l) ptr_de(&b, l)

typedef struct { Lecture l; uint32_t vue; } Vue32;
typedef struct {
	int fd_anneau, fd_grand;
	uint8_t *grand; size_t grand_cap;
	uint8_t *tab; size_t tab_cap;  // copie des tableaux du programme, valable jusqu'aux suivants
	uint32_t *sel; uint32_t sel_n;
	Vue32 vues[8];
} Fil;

static void chaines(const OpChaines *o, uint8_t *d) {
	OpChaines *r = (OpChaines *)d;
	const char **s = calloc(o->n + 1, sizeof *s), *c = (char *)(o + 1);
	GLuint *rep = (GLuint *)((char *)(o + 1) + AL(o->octets));
	for (uint32_t i = 0; s && i < o->n; i++) { s[i] = c; c += strlen(c) + 1; }
	if (!s) return;
	if (o->fn == I_glCreateShaderProgramv) r->ret = G(glCreateShaderProgramv)(o->mode, o->n, s);
	else if (o->fn == I_glTransformFeedbackVaryings) G(glTransformFeedbackVaryings)(o->objet, o->n, s, o->mode);
	else G(glGetUniformIndices)(o->objet, o->n, s, rep);
	free(s);
}
static void tableaux(Fil *f, uint8_t *d) {
	const OpTableaux *o = (const OpTableaux *)d;
	const OpTableau *e = (const OpTableau *)(o + 1);
	if (o->octets) { // donnees du programme : copiees, GL les lira au dessin qui suit
		if (o->octets > f->tab_cap) { free(f->tab); f->tab = malloc(f->tab_cap = o->octets + 4096); }
		if (!f->tab) { f->tab_cap = 0; return; }
		memcpy(f->tab, e + o->n, o->octets);
		G(glBindBuffer)(GL_ARRAY_BUFFER, 0);
	}
	for (uint32_t i = 0; i < o->n; i++, e++) {
		const void *p = o->octets ? (const void *)(f->tab + e->decalage) : (const void *)(uintptr_t)e->decalage;
		if (e->k == 0) G(glVertexPointer)(e->size, e->type, e->stride, p);
		else if (e->k == 1) G(glNormalPointer)(e->type, e->stride, p);
		else if (e->k == 2) G(glColorPointer)(e->size, e->type, e->stride, p);
		else if (e->k == 3) G(glSecondaryColorPointer)(e->size, e->type, e->stride, p);
		else if (e->k == 4) G(glFogCoordPointer)(e->type, e->stride, p);
		else if (e->k == 5) G(glIndexPointer)(e->type, e->stride, p);
		else if (e->k == 6) G(glEdgeFlagPointer)(e->stride, p);
		else if (e->k < 15) {
			if (e->k - 7 != o->client) G(glClientActiveTexture)(GL_TEXTURE0 + e->k - 7);
			G(glTexCoordPointer)(e->size, e->type, e->stride, p);
			if (e->k - 7 != o->client) G(glClientActiveTexture)(GL_TEXTURE0 + o->client);
		} else if (e->entier == 1) G(glVertexAttribIPointer)(e->k - 15, e->size, e->type, e->stride, p);
		else if (e->entier == 2) G(glVertexAttribLPointer)(e->k - 15, e->size, e->type, e->stride, p);
		else G(glVertexAttribPointer)(e->k - 15, e->size, e->type, e->norm, e->stride, p);
	}
	if (o->octets) G(glBindBuffer)(GL_ARRAY_BUFFER, o->abuf);
}
// Valeurs d'un uniforme : leur nombre depend de son type, il se voit a ce que GL a ecrit.
static void uniforme(OpUniforme *o) {
	memset(o->v, 0xA5, sizeof o->v);
	if (o->type == 0) G(glGetUniformfv)(o->prog, o->loc, (GLfloat *)o->v);
	else if (o->type == 1) G(glGetUniformiv)(o->prog, o->loc, (GLint *)o->v);
	else if (o->type == 2) G(glGetUniformuiv)(o->prog, o->loc, (GLuint *)o->v);
	else G(glGetUniformdv)(o->prog, o->loc, (GLdouble *)o->v);
	uint32_t n = 16, m32 = 0xA5A5A5A5;
	if (o->type == 3) while (n && o->v[n - 1] == 0xA5A5A5A5A5A5A5A5ull) n--;
	else while (n && ((uint32_t *)o->v)[n - 1] == m32) n--;
	o->n = n;
}
static Vue32 *vue(Fil *f, uint32_t id) {
	int libre = -1;
	for (int i = 0; i < 8; i++) {
		if (f->vues[i].vue == id) return &f->vues[i];
		if (libre < 0 && !f->vues[i].vue) libre = i;
	}
	if (libre < 0) libre = 0;
	memset(&f->vues[libre], 0, sizeof f->vues[libre]);
	f->vues[libre].vue = id;
	return &f->vues[libre];
}
static bool execute(Fil *f, unsigned op, uint8_t *d) { // faux : fin du fil
	switch (op) {
	#define GL32_SERVEUR
	#include "gl32_gen.h"
	#undef GL32_SERVEUR
	case OP_FIN: gl_courant(NULL, NULL); return false;
	case OP_CONTEXTE: {
		OpContexte *o = (void *)d;
		EGLContext c = gl_contexte(&o->f, o->major, o->minor, o->profil, o->drapeaux, pris(contextes, o->partage, false));
		if (!garde(contextes, o->id, c)) { gl_contexte_fin(c); o->id = 0; }
	} break;
	case OP_CTX_FIN: gl_contexte_fin(pris(contextes, *(uint32_t *)d, true)); break;
	case OP_TAMPON: {
		OpTampon *o = (void *)d;
		EGLSurface s = gl_tampon(&o->f, o->w, o->h);
		if (!garde(tampons, o->id, s)) { gl_tampon_fin(s); o->id = 0; }
	} break;
	case OP_TAMPON_FIN: gl_tampon_fin(pris(tampons, *(uint32_t *)d, true)); break;
	case OP_COURANT: {
		OpCourant *o = (void *)d;
		o->ok = gl_courant(pris(tampons, o->s, false), pris(contextes, o->c, false));
	} break;
	case OP_LIT: {
		OpLit *o = (void *)d;
		lecture_ecran(&vue(f, o->vue)->l, o->fbo, o->tampon, o->sw, o->sh, o->w, o->h, o->flip, o + 1);
	} break;
	case OP_LIT_FIN: {
		Vue32 *v = vue(f, *(uint32_t *)d);
		lecture_fin(&v->l);
		v->vue = 0;
	} break;
	case OP_TEXTE: {
		OpTexte *o = (void *)d;
		char *s = (char *)(o + 1);
		size_t cap = 65536, n = 0;
		if (o->nom == GL_EXTENSIONS) { // une par une : valable dans tous les profils
			GLint k = 0;
			G(glGetIntegerv)(GL_NUM_EXTENSIONS, &k);
			for (int i = 0; i < k; i++) {
				const char *e = (const char *)G(glGetStringi)(GL_EXTENSIONS, i);
				if (e && n + strlen(e) + 2 < cap) n += sprintf(s + n, "%s ", e);
			}
		} else {
			const char *e = (const char *)G(glGetString)(o->nom);
			if (e && (n = strlen(e) + 1) <= cap) memcpy(s, e, n); else n = 0;
		}
		o->longueur = n;
	} break;
	case OP_SOURCE: {
		OpSource *o = (void *)d;
		const GLchar *s = (char *)(o + 1);
		GLint n = o->longueur;
		G(glShaderSource)(o->shader, 1, &s, &n);
	} break;
	case OP_CHAINES: chaines((OpChaines *)d, d); break;
	case OP_ECRIRE: {
		OpEcrire *o = (void *)d;
		GLbitfield a = GL_MAP_WRITE_BIT | GL_MAP_INVALIDATE_RANGE_BIT | (o->acces & GL_MAP_UNSYNCHRONIZED_BIT);
		void *p = o->cible ? G(glMapBufferRange)(o->cible, o->debut, o->longueur, a) : G(glMapNamedBufferRange)(o->nom, o->debut, o->longueur, a);
		if (!p) break;
		memcpy(p, o + 1, o->longueur);
		if (o->cible) G(glUnmapBuffer)(o->cible); else G(glUnmapNamedBuffer)(o->nom);
	} break;
	case OP_TABLEAUX: tableaux(f, d); break;
	case OP_UNIFORME: uniforme((OpUniforme *)d); break;
	case OP_SEL: {
		OpSel *o = (void *)d;
		free(f->sel);
		f->sel_n = o->taille;
		f->sel = calloc(o->taille + 1, 4);
		if (!f->sel) break;
		if (o->type) G(glFeedbackBuffer)(o->taille, o->type, (GLfloat *)f->sel);
		else G(glSelectBuffer)(o->taille, f->sel);
	} break;
	case OP_SEL_LIT: {
		OpSel *o = (void *)d;
		if (f->sel && o->taille <= f->sel_n) memcpy(o + 1, f->sel, o->taille * 4);
	} break;
	default: break; // OP_SAUT : rien (attente simple)
	}
	return true;
}
static void *fil(void *arg) {
	Fil *f = arg;
	Anneau *a = mmap(NULL, ANNEAU_TOUT, PROT_READ | PROT_WRITE, MAP_SHARED, f->fd_anneau, 0);
	close(f->fd_anneau);
	if (a == MAP_FAILED) _exit(1);
	uint8_t *anneau = (uint8_t *)a + sizeof(Anneau);
	uint32_t q = 0;
	int spin_max = sysconf(_SC_NPROCESSORS_ONLN) > 1 ? 4000 : 0;
	for (bool vivant = true; vivant;) {
		uint32_t h = atomic_load_explicit(&a->tete, memory_order_acquire);
		if (h == q) {
			for (int i = 0; i < spin_max && (h = atomic_load_explicit(&a->tete, memory_order_acquire)) == q; i++) __builtin_ia32_pause();
			if (h == q) {
				atomic_store(&a->dort_s, 1);
				if (atomic_load(&a->tete) == q) futex_attend(&a->tete, q);
				atomic_store(&a->dort_s, 0);
				continue;
			}
		}
		Cmd c = *(Cmd *)(anneau + q % ANNEAU);
		if (c.taille < sizeof(Cmd) || c.taille > ANNEAU - q % ANNEAU) _exit(1); // anneau abime
		uint8_t *d = anneau + q % ANNEAU + sizeof(Cmd);
		if (c.grand) {
			uint32_t n = *(uint32_t *)d;
			if (n > f->grand_cap) {
				struct stat st;
				if (fstat(f->fd_grand, &st) || (size_t)st.st_size < n) _exit(1);
				if (f->grand) munmap(f->grand, f->grand_cap);
				f->grand = mmap(NULL, f->grand_cap = st.st_size, PROT_READ | PROT_WRITE, MAP_SHARED, f->fd_grand, 0);
				if (f->grand == MAP_FAILED) _exit(1);
			}
			d = f->grand;
		}
		if (c.op != OP_SAUT) vivant = execute(f, c.op, d);
		q += c.taille;
		atomic_store(&a->queue, q);
		if (atomic_load(&a->dort_c) && (int32_t)(q - atomic_load(&a->but)) >= 0) futex_reveille(&a->queue);
	}
	for (int i = 0; i < 8; i++) if (f->vues[i].vue) lecture_fin(&f->vues[i].l);
	munmap(a, ANNEAU_TOUT);
	if (f->grand) munmap(f->grand, f->grand_cap);
	close(f->fd_grand);
	free(f->tab); free(f->sel); free(f);
	return NULL;
}
int gl_serveur(int sock) {
	Salut s = {gl_charge(), {0}};
	for (int i = 0; s.ok && i < GL_NFN; i++) if (gl_sym_present(i)) s.presentes[i / 8] |= 1 << i % 8;
	if (send(sock, &s, sizeof s, MSG_NOSIGNAL) != sizeof s || !s.ok) return 1;
	for (;;) {
		Msg32 m;
		char c[CMSG_SPACE(2 * sizeof(int))];
		struct iovec v = {&m, sizeof m};
		struct msghdr h = {.msg_iov = &v, .msg_iovlen = 1, .msg_control = c, .msg_controllen = sizeof c};
		ssize_t n = recvmsg(sock, &h, MSG_CMSG_CLOEXEC);
		if (n < 0 && errno == EINTR) continue;
		if (n <= 0) _exit(0); // le programme est parti
		struct cmsghdr *x = CMSG_FIRSTHDR(&h);
		if (n != sizeof m || m.type != 1 || !x || x->cmsg_len != CMSG_LEN(2 * sizeof(int))) continue;
		Fil *f = calloc(1, sizeof *f);
		if (!f) _exit(1);
		int fd[2];
		memcpy(fd, CMSG_DATA(x), sizeof fd);
		f->fd_anneau = fd[0]; f->fd_grand = fd[1];
		pthread_t t;
		pthread_attr_t at;
		pthread_attr_init(&at);
		pthread_attr_setdetachstate(&at, PTHREAD_CREATE_DETACHED);
		pthread_attr_setstacksize(&at, 1 << 20);
		if (pthread_create(&t, &at, fil, f)) _exit(1);
	}
}
#endif
