// Cote programme 32 bits de gl32.h : a la place de Mesa, les fonctions de glbase.c et tous les G(gl...) ecrivent dans
// l'anneau. L'etat GL qui decide de la longueur des donnees (alignement, tampons lies, tableaux en memoire du
// programme) est suivi ici, par contexte.
#ifdef __i386__
#include "gl32.h"
#include <poll.h>
#include <sched.h>
#include <sys/socket.h>
#include <sys/wait.h>

// --- etat suivi d'un contexte --------------------------------------------------------------------
typedef struct { GLint align, row, skipr, skipp, imgh, skipi; } Rangs;
enum { T_SOMMET, T_NORMALE, T_COULEUR, T_COULEUR2, T_BROUILLARD, T_INDEX, T_ARETE, T_TEX, T_ATTR = T_TEX + 8, T_N = T_ATTR + 32 };
typedef struct { const uint8_t *p; GLint size; GLenum type; GLsizei stride; uint8_t norm, entier; GLuint vbo, diviseur; } Tab;
typedef struct Vao { GLuint vao, ebuf; struct Vao *next; } Vao;
typedef struct Carte { GLuint nom; uint64_t debut; uint32_t len; GLbitfield acces; void *p; struct Carte *next; } Carte;
typedef struct Pile { GLbitfield masque; Rangs pack, unpack; Tab tab[T_N]; uint64_t actifs; GLuint abuf, ebuf, pbuf, ubuf, vao; int client; struct Pile *next; } Pile;
typedef struct { uint32_t gen; GLuint prog; GLint loc; char nom[52]; } Lieu;
#define NCIBLE 16
typedef struct Ctx32 {
	uint32_t id;
	Rangs pack, unpack;
	GLuint abuf, ebuf, pbuf, ubuf, vao;  // tableau, indices, PIXEL_PACK, PIXEL_UNPACK, objet de sommets
	struct { GLenum cible; GLuint nom; } lie[NCIBLE];
	Vao *vaos;
	Tab tab[T_N];
	uint64_t actifs;
	int client;
	Carte *cartes;
	Pile *pile;
	char *texte[5];
	char *ext, **exts;
	int next;
	GLenum err, rendu;
	void *sel; uint32_t sel_n, sel_type;
	Lieu lieux[128];
} Ctx32;
static Ctx32 aucun = {.pack.align = 4, .unpack.align = 4};
static __thread Ctx32 *C = &aucun;
static _Atomic uint32_t generation = 1; // glLinkProgram : les emplacements gardes ne valent plus

void *gl_fp[GL_NFN];

// --- transport -----------------------------------------------------------------------------------
typedef struct {
	Anneau *a;
	uint8_t *d;              // ANNEAU octets
	uint32_t pos, publie, queue;
	int id, gfd;
	uint8_t *grand; size_t grand_cap;  // zone de transfert
	uint8_t *cur; uint32_t cur_taille; bool cur_grand; // commande en cours
} Canal;
static __thread Canal *moi;
static __thread uint8_t *rebut; static __thread size_t rebut_cap;
static int sock = -1;
static pid_t serveur;
static _Atomic int morte;
static _Atomic uint32_t canaux; // masque
static pthread_mutex_t verrou = PTHREAD_MUTEX_INITIALIZER;
static pthread_key_t cle;
static int spin_max = 4000;

static void meurt(const char *pourquoi) {
	if (!atomic_exchange(&morte, 1)) fprintf(stderr, "passerelle : serveur 3D arrete (%s)\n", pourquoi);
}
static bool vivant(void) {
	char c;
	ssize_t n = recv(sock, &c, 1, MSG_PEEK | MSG_DONTWAIT);
	return n > 0 || (n < 0 && (errno == EAGAIN || errno == EINTR));
}
static void publie(Canal *t) {
	if (t->publie == t->pos) return;
	atomic_store(&t->a->tete, t->publie = t->pos);
	if (atomic_load(&t->a->dort_s)) futex_reveille(&t->a->tete);
}
// Attend que le serveur ait traite au moins jusqu'a « but ».
static void attends(Canal *t, uint32_t but) {
	publie(t);
	for (int i = 0;; i++) {
		t->queue = atomic_load_explicit(&t->a->queue, memory_order_acquire);
		if ((int32_t)(t->queue - but) >= 0 || atomic_load(&morte)) return;
		if (i < spin_max) { __builtin_ia32_pause(); continue; }
		atomic_store(&t->a->but, but);
		atomic_store(&t->a->dort_c, 1);
		uint32_t q = atomic_load(&t->a->queue);
		if ((int32_t)(q - but) < 0) {
			futex_attend(&t->a->queue, q);
			if (atomic_load(&t->a->queue) == q && !vivant()) meurt("il ne repond plus");
		}
		atomic_store(&t->a->dort_c, 0);
	}
}
static bool envoie(const void *m, size_t n, const int *fd, int nfd) {
	struct iovec v = {(void *)m, n};
	char c[CMSG_SPACE(2 * sizeof(int))] = {0};
	struct msghdr h = {.msg_iov = &v, .msg_iovlen = 1};
	if (nfd) {
		h.msg_control = c; h.msg_controllen = CMSG_SPACE(nfd * sizeof(int));
		struct cmsghdr *x = CMSG_FIRSTHDR(&h);
		x->cmsg_level = SOL_SOCKET; x->cmsg_type = SCM_RIGHTS; x->cmsg_len = CMSG_LEN(nfd * sizeof(int));
		memcpy(CMSG_DATA(x), fd, nfd * sizeof(int));
	}
	return sendmsg(sock, &h, MSG_NOSIGNAL) == (ssize_t)n;
}
static void canal_fin(void *p);
static Canal *canal(void) {
	if (moi) return moi;
	if (sock < 0 || atomic_load(&morte)) return NULL;
	pthread_mutex_lock(&verrou);
	int id = 0;
	while (id < CMAX && atomic_load(&canaux) & 1u << id) id++;
	Canal *t = id < CMAX ? calloc(1, sizeof *t) : NULL;
	if (t) {
		int fd = memfd_create("gl-anneau", MFD_CLOEXEC), g = memfd_create("gl-donnees", MFD_CLOEXEC);
		void *a = fd >= 0 && !ftruncate(fd, ANNEAU_TOUT) ? mmap(NULL, ANNEAU_TOUT, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0) : MAP_FAILED;
		Msg32 m = {1, id};
		if (a != MAP_FAILED && g >= 0 && envoie(&m, sizeof m, (int[]){fd, g}, 2)) {
			t->a = a; t->d = (uint8_t *)a + sizeof(Anneau); t->id = id; t->gfd = g;
			atomic_fetch_or(&canaux, 1u << id);
			pthread_setspecific(cle, t);
			moi = t;
		} else {
			if (a != MAP_FAILED) munmap(a, ANNEAU_TOUT);
			if (g >= 0) close(g);
			free(t);
		}
		if (fd >= 0) close(fd);
	}
	pthread_mutex_unlock(&verrou);
	return moi;
}
static void *sans_serveur(size_t n) { // serveur absent ou mort : la commande s'ecrit dans le vide
	if (n > rebut_cap) { free(rebut); rebut = malloc(rebut_cap = n + 256); if (!rebut) abort(); }
	memset(rebut, 0, n);
	return rebut;
}
// Place pour n octets d'arguments ; gl32_fin ou gl32_sync termine la commande.
static void *gl32_cmd(unsigned op, size_t n) {
	Canal *t = moi ? moi : canal();
	if (!t || atomic_load(&morte)) { if (t) t->cur = NULL; return sans_serveur(n); }
	bool grand = n > GRAND;
	uint32_t taille = sizeof(Cmd) + (grand ? 8 : AL(n));
	uint32_t o = t->pos % ANNEAU, saut = o + taille > ANNEAU ? ANNEAU - o : 0;
	if (t->pos + saut + taille - t->queue > ANNEAU) { // anneau plein : attendre un quart de place, pas commande par commande
		uint32_t but = t->pos + saut + taille - ANNEAU, large = t->pos - ANNEAU / 4 * 3;
		attends(t, (int32_t)(large - but) > 0 ? large : but);
	}
	if (saut) {
		*(Cmd *)(t->d + o) = (Cmd){saut, OP_SAUT, 0};
		t->pos += saut;
		o = 0;
	}
	Cmd *c = (Cmd *)(t->d + o);
	*c = (Cmd){taille, op, grand};
	t->cur_taille = taille; t->cur_grand = grand;
	if (!grand) return t->cur = (uint8_t *)(c + 1);
	if (n > t->grand_cap) {
		size_t cap = (n + 0x100000) & ~(size_t)0xFFFFF;
		if (t->grand) munmap(t->grand, t->grand_cap);
		void *g = n < 512u << 20 && !ftruncate(t->gfd, cap) ? mmap(NULL, cap, PROT_READ | PROT_WRITE, MAP_SHARED, t->gfd, 0) : MAP_FAILED;
		if (g == MAP_FAILED) {
			t->grand = NULL; t->grand_cap = 0; t->cur = NULL;
			C->err = 0x0505 /* GL_OUT_OF_MEMORY */;
			return sans_serveur(n);
		}
		t->grand = g; t->grand_cap = cap;
	}
	*(uint32_t *)(c + 1) = n;
	return t->cur = t->grand;
}
static void gl32_sync(void) {
	Canal *t = moi;
	if (!t || !t->cur) return;
	t->pos += t->cur_taille;
	t->cur = NULL;
	attends(t, t->pos);
}
static void gl32_fin(void) {
	Canal *t = moi;
	if (!t || !t->cur) return;
	if (t->cur_grand) { gl32_sync(); return; } // la zone de transfert resservira
	t->pos += t->cur_taille;
	t->cur = NULL;
	if (t->pos - t->publie >= 2048) publie(t);
}
static void canal_fin(void *p) {
	Canal *t = p;
	moi = t;
	gl32_cmd(OP_FIN, 0);
	gl32_sync();
	munmap(t->a, ANNEAU_TOUT);
	if (t->grand) munmap(t->grand, t->grand_cap);
	close(t->gfd);
	atomic_fetch_and(&canaux, ~(1u << t->id));
	free(t);
	moi = NULL;
}

// --- longueurs des donnees -----------------------------------------------------------------------
static uint32_t borne(size_t n) { return n > 1u << 30 ? 0 : n; } // longueur negative : GL refusera sans lire
#define LONG(e) borne(e)
#define DEC(lie, p, e) ((lie) ? DECALAGE : (p) ? borne(e) : NUL)
#define DEC_U(p, e) DEC(C->ubuf, p, e)
#define DEC_P(p, e) DEC(C->pbuf, p, e)
#define DEC_E(p, e) DEC(C->ebuf, p, e)
#define COPIE(b, p, l) do { if (l == DECALAGE) { *(uint64_t *)b = (uintptr_t)p; b += 8; } else if (l != NUL) { memcpy(b, p, l); b += AL(l); } } while (0)
#define OFFSET(b, p, l) do { *(uint64_t *)b = (uintptr_t)p; b += 8; } while (0)
#define VIDE(b, p, l) (b += PLACE(l))
static __thread bool trous; // la derniere image mesuree a des octets que GL n'ecrira pas : ils doivent rester
#define COPIE_PACK(b, p, l) do { if (l != DECALAGE && !trous) VIDE(b, p, l); else COPIE(b, p, l); } while (0)
#define RETOUR(b, p, l) do { if (l < DECALAGE) memcpy((void *)p, b, l); b += PLACE(l); } while (0)
#define RETOUR_PACK RETOUR

static unsigned n_pname(GLenum p) {
	switch (p) {
	case 0x1004: case 0x8E46: case 0x1200: case 0x1201: case 0x1202: case 0x1203: case 0x1600: case 0x1602:
	case 0x0B66: case 0x0B53: case 0x2201: case 0x2501: case 0x2502: case 0x8626: return 4;
	case 0x1204: case 0x1603: case 0x8129: case 0x8267: return 3;
	default: return 1;
	}
}
static unsigned n_get(GLenum p);
static unsigned n_pixel(GLenum format, GLenum type) { // octets d'un pixel
	switch (type) {
	case 0x8032: case 0x8362: return 1;
	case 0x8033: case 0x8034: case 0x8363: case 0x8364: case 0x8365: case 0x8366: return 2;
	case 0x8035: case 0x8036: case 0x8367: case 0x8368: case 0x84FA: case 0x8C3B: case 0x8C3E: return 4;
	case 0x8DAD: return 8;
	}
	unsigned n;
	switch (format) {
	case 0x1907: case 0x80E0: case 0x8D98: case 0x8D9A: n = 3; break;
	case 0x1908: case 0x80E1: case 0x8D99: case 0x8D9B: case 0x8000: n = 4; break;
	case 0x190A: case 0x8227: case 0x8228: case 0x84F9: n = 2; break;
	default: n = 1;
	}
	return n * (type == 0x1400 || type == 0x1401 ? 1 : type == 0x1402 || type == 0x1403 || type == 0x140B || type == 0x8D61 ? 2 : type == 0x140A ? 8 : 4);
}
static size_t img_len(const Rangs *r, GLsizei w, GLsizei h, GLsizei d, GLenum format, GLenum type, int en3d) {
	if (w <= 0 || h <= 0 || d <= 0 || w > 65536 || h > 65536 || d > 65536) return 0;
	size_t rang = r->row > 0 ? r->row : w, imgh = en3d && r->imgh > 0 ? r->imgh : h, al = r->align > 0 ? r->align : 1;
	size_t bpp = n_pixel(format, type), ligne, fin;
	if (type == 0x1A00 /* GL_BITMAP */) { ligne = (rang + 7) / 8; fin = (r->skipp + w + 7) / 8; }
	else { ligne = bpp * rang; fin = (size_t)(r->skipp + w) * bpp; }
	ligne = (ligne + al - 1) / al * al;
	trous = r->skipr || r->skipp || (en3d && (r->skipi || (d > 1 && imgh != (size_t)h))) || (h > 1 && ligne != (type == 0x1A00 ? (size_t)(w + 7) / 8 : bpp * w));
	return (en3d ? r->skipi * ligne * imgh : 0) + r->skipr * ligne + (d - 1) * ligne * imgh + (h - 1) * ligne + fin;
}
static unsigned n_type(GLenum t) { return t == 0x1401 ? 1 : t == 0x1403 ? 2 : 4; }
static unsigned n_liste(GLenum t) {
	switch (t) {
	case 0x1400: case 0x1401: return 1;
	case 0x1402: case 0x1403: case 0x1407: return 2;
	case 0x1408: return 3;
	default: return 4;
	}
}
static unsigned n_map(GLenum t) {
	static const uint8_t n[9] = {4, 1, 3, 1, 2, 3, 4, 3, 4};
	unsigned i = t >= 0x0DB0 ? t - 0x0DB0 : t - 0x0D90;
	return i < 9 ? n[i] : 0;
}
static size_t tex_len(GLenum target, GLint level, GLenum format, GLenum type);
static size_t tex_compresse(GLenum target, GLint level);

#define GL32_CLIENT
#include "gl32_gen.h"
#undef GL32_CLIENT

static unsigned n_get(GLenum p) {
	switch (p) {
	case 0x0BA6: case 0x0BA7: case 0x0BA8: case 0x84E3: case 0x84E4: case 0x84E5: case 0x84E6: case 0x80B1: return 16;
	case 0x0BA2: case 0x0C10: case 0x0C22: case 0x0C23: case 0x0B00: case 0x0B03: case 0x0B04: case 0x0B06: case 0x0B07:
	case 0x0B66: case 0x0B53: case 0x0B80: case 0x8005: case 0x8459: case 0x0DD2: return 4;
	case 0x0B02: case 0x8129: return 3;
	case 0x0B70: case 0x0D3A: case 0x0B12: case 0x0B22: case 0x846D: case 0x846E: case 0x0B40: case 0x0DD0: case 0x0DD3: case 0x825D: return 2;
	case 0x86A3: case 0x87FF: case 0x8DF8: { // listes dont la taille se demande
		GLint n = 0;
		c_glGetIntegerv(p == 0x86A3 ? 0x86A2 : p == 0x87FF ? 0x87FE : 0x8DF9, &n);
		return n > 0 && n < 1000 ? n : 0;
	}
	default: return 1;
	}
}
static size_t tex_len(GLenum target, GLint level, GLenum format, GLenum type) {
	GLint w = 0, h = 1, d = 1;
	c_glGetTexLevelParameteriv(target, level, 0x1000, &w);
	c_glGetTexLevelParameteriv(target, level, 0x1001, &h);
	c_glGetTexLevelParameteriv(target, level, 0x8071, &d);
	return img_len(&C->pack, w, h > 1 ? h : 1, d > 1 ? d : 1, format, type, d > 1);
}
static size_t tex_compresse(GLenum target, GLint level) {
	GLint n = 0;
	c_glGetTexLevelParameteriv(target, level, 0x86A0, &n);
	return n > 0 ? n : 0;
}

// --- erreurs, synchronisation, etat --------------------------------------------------------------
static void refus(void) { C->err = 0x0502; } // GL_INVALID_OPERATION : fonction non relayee
static int t_refus(void) { refus(); return 0; }
static GLenum m_glGetError(void) {
	GLenum e = C->err;
	if (e) { C->err = 0; return e; }
	return c_glGetError();
}
static void m_glFlush(void) { // avec plusieurs fils, glFlush doit rendre le travail visible aux autres
	c_glFlush();
	if (atomic_load(&canaux) & (atomic_load(&canaux) - 1)) { gl32_cmd(OP_SAUT, 0); gl32_sync(); }
	else if (moi) publie(moi);
}
static void m_glFinish(void) { c_glFinish(); gl32_cmd(OP_SAUT, 0); gl32_sync(); }
static void rangs(GLenum p, GLint v) {
	Rangs *r = p >= 0x0CF0 && p <= 0x0CF5 ? &C->unpack : &C->pack;
	switch (p) {
	case 0x0CF5: case 0x0D05: r->align = v; break;
	case 0x0CF2: case 0x0D02: r->row = v; break;
	case 0x0CF3: case 0x0D03: r->skipr = v; break;
	case 0x0CF4: case 0x0D04: r->skipp = v; break;
	case 0x806E: r->imgh = v; C->unpack.imgh = v; break;
	case 0x806D: C->unpack.skipi = v; break;
	case 0x806C: C->pack.imgh = v; break;
	case 0x806B: C->pack.skipi = v; break;
	}
}
static void m_glPixelStorei(GLenum p, GLint v) { if (v >= 0) rangs(p, v); c_glPixelStorei(p, v); }
static void m_glPixelStoref(GLenum p, GLfloat v) { if (v >= 0) rangs(p, (GLint)v); c_glPixelStoref(p, v); }
static void m_glLinkProgram(GLuint p) { atomic_fetch_add(&generation, 1); c_glLinkProgram(p); }
static void m_glLinkProgramARB(GLhandleARB p) { atomic_fetch_add(&generation, 1); c_glLinkProgramARB(p); }
static void m_glDeleteProgram(GLuint p) { atomic_fetch_add(&generation, 1); c_glDeleteProgram(p); }
static void m_glProgramBinary(GLuint p, GLenum f, const void *b, GLsizei n) { atomic_fetch_add(&generation, 1); c_glProgramBinary(p, f, b, n); }
// glGetUniformLocation a chaque image est courant : garde la reponse jusqu'au prochain glLinkProgram.
static GLint lieu(GLuint prog, const GLchar *nom, int genre) {
	uint32_t g = atomic_load(&generation), h = prog * 31 + genre;
	size_t n = nom ? strlen(nom) : 0;
	if (!nom || n >= sizeof C->lieux->nom - 1) return genre ? c_glGetAttribLocation(prog, nom) : c_glGetUniformLocation(prog, nom);
	for (size_t i = 0; i < n; i++) h = h * 31 + (uint8_t)nom[i];
	Lieu *l = &C->lieux[h % 128];
	if (l->gen == g && l->prog == prog && l->nom[0] == genre + 1 && !strcmp(l->nom + 1, nom)) return l->loc;
	GLint r = genre ? c_glGetAttribLocation(prog, nom) : c_glGetUniformLocation(prog, nom);
	*l = (Lieu){g, prog, r, {genre + 1}};
	memcpy(l->nom + 1, nom, n + 1);
	return r;
}
static GLint m_glGetUniformLocation(GLuint p, const GLchar *n) { return lieu(p, n, 0); }
static GLint m_glGetUniformLocationARB(GLhandleARB p, const GLcharARB *n) { return lieu(p, n, 0); }
static GLint m_glGetAttribLocation(GLuint p, const GLchar *n) { return lieu(p, n, 1); }
static GLint m_glGetAttribLocationARB(GLhandleARB p, const GLcharARB *n) { return lieu(p, n, 1); }

// --- textes --------------------------------------------------------------------------------------
static char *texte_serveur(GLenum nom) { // copie (a liberer) de glGetString ; les extensions en une seule liste
	const size_t cap = 65536;
	OpTexte *o = gl32_cmd(OP_TEXTE, sizeof *o + cap);
	*o = (OpTexte){nom, 0};
	gl32_sync();
	return o->longueur && o->longueur <= cap ? strndup((char *)(o + 1), o->longueur) : NULL;
}
// Ce qui n'est pas relaye n'est pas annonce.
static void extensions(void) {
	if (C->ext) return;
	static const char *const non[] = {"GL_ARB_buffer_storage", "GL_EXT_buffer_storage", "GL_ARB_bindless_texture", "GL_ARB_debug_output", "GL_KHR_debug",
		"GL_ARB_imaging", "GL_ARB_shading_language_include"};
	char *tout = texte_serveur(0x1F03);
	if (!tout) return;
	C->ext = calloc(1, strlen(tout) + 2);
	C->exts = calloc(strlen(tout) / 2 + 2, sizeof *C->exts);
	C->next = 0;
	char *o = C->ext, *sv;
	for (char *e = strtok_r(tout, " ", &sv); e; e = strtok_r(NULL, " ", &sv)) {
		bool ok = true;
		for (size_t i = 0; i < sizeof non / sizeof *non; i++) ok &= strcmp(e, non[i]) != 0;
		if (!ok) continue;
		C->exts[C->next++] = strdup(e);
		o += sprintf(o, "%s ", e);
	}
	free(tout);
}
static const GLubyte *m_glGetString(GLenum nom) {
	if (nom == 0x1F03) {
		GLint noyau = 0;
		c_glGetIntegerv(0x9126 /* PROFILE_MASK */, &noyau);
		if (noyau & 1) { C->err = 0x0500; return NULL; } // profil « core » : GL_INVALID_ENUM
		c_glGetError();
		extensions();
		return (const GLubyte *)C->ext;
	}
	int i = nom == 0x1F00 ? 0 : nom == 0x1F01 ? 1 : nom == 0x1F02 ? 2 : nom == 0x8B8C ? 3 : 4;
	if (!C->texte[i] || i == 4) { free(C->texte[i]); C->texte[i] = texte_serveur(nom); }
	return (const GLubyte *)C->texte[i];
}
static const GLubyte *m_glGetStringi(GLenum nom, GLuint i) {
	if (nom != 0x1F03) { C->err = 0x0500; return NULL; }
	extensions();
	if ((int)i >= C->next || !C->exts) { C->err = 0x0501; return NULL; }
	return (const GLubyte *)C->exts[i];
}
static void m_glGetIntegerv(GLenum p, GLint *v) {
	if (p == 0x821D /* NUM_EXTENSIONS */ && v) { extensions(); *v = C->next; return; }
	c_glGetIntegerv(p, v);
}
static void source(GLuint shader, GLsizei n, const GLchar *const *s, const GLint *len) {
	size_t total = 0;
	for (int i = 0; i < n && s; i++) total += len && len[i] >= 0 ? (size_t)len[i] : s[i] ? strlen(s[i]) : 0;
	OpSource *o = gl32_cmd(OP_SOURCE, sizeof *o + total);
	*o = (OpSource){shader, total};
	char *d = (char *)(o + 1);
	for (int i = 0; i < n && s; i++) {
		size_t l = len && len[i] >= 0 ? (size_t)len[i] : s[i] ? strlen(s[i]) : 0;
		memcpy(d, s[i], l);
		d += l;
	}
	gl32_fin();
}
static void m_glShaderSource(GLuint shader, GLsizei n, const GLchar *const *s, const GLint *len) { source(shader, n, s, len); }
static void m_glShaderSourceARB(GLhandleARB shader, GLsizei n, const GLcharARB **s, const GLint *len) { source(shader, n, s, len); }
// Fonctions a tableau de chaines : les chaines a la suite, les reponses derriere.
static uint32_t chaines(unsigned fn, GLuint objet, GLenum mode, GLsizei n, const GLchar *const *s, GLuint *reponses) {
	if (n < 0 || n > 4096) n = 0;
	size_t octets = 0;
	for (int i = 0; i < n; i++) octets += strlen(s[i]) + 1;
	OpChaines *o = gl32_cmd(OP_CHAINES, sizeof *o + AL(octets) + n * 4);
	*o = (OpChaines){fn, objet, mode, n, octets, 0};
	char *d = (char *)(o + 1);
	uint8_t *r = (uint8_t *)d + AL(octets);
	for (int i = 0; i < n; i++) d = stpcpy(d, s[i]) + 1;
	if (reponses) memcpy(r, reponses, n * 4);
	gl32_sync();
	if (reponses) memcpy(reponses, r, n * 4);
	return o->ret;
}
static GLuint m_glCreateShaderProgramv(GLenum type, GLsizei n, const GLchar *const *s) {
	atomic_fetch_add(&generation, 1);
	return chaines(I_glCreateShaderProgramv, 0, type, n, s, NULL);
}
static void m_glTransformFeedbackVaryings(GLuint p, GLsizei n, const GLchar *const *s, GLenum mode) { chaines(I_glTransformFeedbackVaryings, p, mode, n, s, NULL); }
static void m_glTransformFeedbackVaryingsEXT(GLuint p, GLsizei n, const GLchar *const *s, GLenum mode) { m_glTransformFeedbackVaryings(p, n, s, mode); }
static void m_glGetUniformIndices(GLuint p, GLsizei n, const GLchar *const *s, GLuint *i) { chaines(I_glGetUniformIndices, p, 0, n, s, i); }
static int uniforme(GLuint prog, GLint loc, int type, void *out, int taille) {
	OpUniforme *o = gl32_cmd(OP_UNIFORME, sizeof *o);
	*o = (OpUniforme){.prog = prog, .loc = loc, .type = type};
	gl32_sync();
	if (o->n <= 16 && out) memcpy(out, o->v, o->n * taille);
	return o->n;
}
static void m_glGetUniformfv(GLuint p, GLint l, GLfloat *v) { uniforme(p, l, 0, v, 4); }
static void m_glGetUniformiv(GLuint p, GLint l, GLint *v) { uniforme(p, l, 1, v, 4); }
static void m_glGetUniformuiv(GLuint p, GLint l, GLuint *v) { uniforme(p, l, 2, v, 4); }
static void m_glGetUniformdv(GLuint p, GLint l, GLdouble *v) { uniforme(p, l, 3, v, 8); }
static void m_glGetUniformfvARB(GLhandleARB p, GLint l, GLfloat *v) { uniforme(p, l, 0, v, 4); }
static void m_glGetUniformivARB(GLhandleARB p, GLint l, GLint *v) { uniforme(p, l, 1, v, 4); }

// --- selection et retour (GL 1.x) ----------------------------------------------------------------
static void selection(uint32_t type, GLsizei n, void *b) {
	if (n < 0 || n > 1 << 22) { C->err = 0x0501; return; }
	C->sel = b; C->sel_n = n; C->sel_type = type;
	OpSel *o = gl32_cmd(OP_SEL, sizeof *o);
	*o = (OpSel){type, n};
	gl32_fin();
}
static void m_glSelectBuffer(GLsizei n, GLuint *b) { selection(0, n, b); }
static void m_glFeedbackBuffer(GLsizei n, GLenum type, GLfloat *b) { selection(type, n, b); }
static GLint m_glRenderMode(GLenum mode) {
	GLenum avant = C->rendu;
	GLint r = c_glRenderMode(mode);
	C->rendu = mode;
	if ((avant == 0x1C01 /* FEEDBACK */ || avant == 0x1C02 /* SELECT */) && C->sel) {
		OpSel *o = gl32_cmd(OP_SEL_LIT, sizeof *o + C->sel_n * 4);
		*o = (OpSel){C->sel_type, C->sel_n};
		gl32_sync();
		memcpy(C->sel, o + 1, C->sel_n * 4);
	}
	return r;
}

// --- tampons lies et projetes --------------------------------------------------------------------
static GLuint *liaison(GLenum cible) {
	int libre = -1;
	for (int i = 0; i < NCIBLE; i++) {
		if (C->lie[i].cible == cible) return &C->lie[i].nom;
		if (libre < 0 && !C->lie[i].cible) libre = i;
	}
	if (libre < 0) libre = 0;
	C->lie[libre].cible = cible;
	C->lie[libre].nom = 0;
	return &C->lie[libre].nom;
}
static void lie(GLenum cible, GLuint b) {
	if (cible == 0x8892) C->abuf = b;
	else if (cible == 0x8893) C->ebuf = b;
	else if (cible == 0x88EB) C->pbuf = b;
	else if (cible == 0x88EC) C->ubuf = b;
	*liaison(cible) = b;
}
static GLuint nom_lie(GLenum cible) { return cible == 0x8893 ? C->ebuf : *liaison(cible); }
static void m_glBindBuffer(GLenum t, GLuint b) { lie(t, b); c_glBindBuffer(t, b); }
static void m_glBindBufferARB(GLenum t, GLuint b) { lie(t, b); c_glBindBufferARB(t, b); }
static void m_glBindBufferBase(GLenum t, GLuint i, GLuint b) { lie(t, b); c_glBindBufferBase(t, i, b); }
static void m_glBindBufferBaseEXT(GLenum t, GLuint i, GLuint b) { lie(t, b); c_glBindBufferBaseEXT(t, i, b); }
static void m_glBindBufferRange(GLenum t, GLuint i, GLuint b, GLintptr o, GLsizeiptr n) { lie(t, b); c_glBindBufferRange(t, i, b, o, n); }
static void m_glBindBufferRangeEXT(GLenum t, GLuint i, GLuint b, GLintptr o, GLsizeiptr n) { lie(t, b); c_glBindBufferRangeEXT(t, i, b, o, n); }
static Carte **carte(GLuint nom) {
	Carte **p = &C->cartes;
	while (*p && (*p)->nom != nom) p = &(*p)->next;
	return p;
}
static void oublie_carte(GLuint nom) {
	Carte **p = carte(nom), *c = *p;
	if (c) { *p = c->next; free(c->p); free(c); }
}
static void tampons_effaces(GLsizei n, const GLuint *ids) {
	for (int i = 0; i < n && ids; i++) {
		GLuint b = ids[i];
		if (!b) continue;
		if (C->abuf == b) C->abuf = 0;
		if (C->ebuf == b) C->ebuf = 0;
		if (C->pbuf == b) C->pbuf = 0;
		if (C->ubuf == b) C->ubuf = 0;
		for (int k = 0; k < NCIBLE; k++) if (C->lie[k].nom == b) C->lie[k].nom = 0;
		oublie_carte(b);
	}
}
static void m_glDeleteBuffers(GLsizei n, const GLuint *ids) { tampons_effaces(n, ids); c_glDeleteBuffers(n, ids); }
static void m_glDeleteBuffersARB(GLsizei n, const GLuint *ids) { tampons_effaces(n, ids); c_glDeleteBuffersARB(n, ids); }
static void ecrire(GLenum cible, GLuint nom, uint64_t debut, const void *p, size_t len, GLbitfield acces) {
	OpEcrire *o = gl32_cmd(OP_ECRIRE, sizeof *o + len);
	*o = (OpEcrire){cible, nom, acces, len, debut};
	memcpy(o + 1, p, len);
	gl32_fin();
}
// cible : point de liaison, ou 0 avec le nom du tampon (acces direct). entier : tout le tampon (glMapBuffer).
static void *projette(GLenum cible, GLuint nom, uint64_t debut, int64_t len, GLbitfield acces, bool entier) {
	if (cible) nom = nom_lie(cible);
	if (acces & 0x40 /* PERSISTENT */) { C->err = 0x0502; return NULL; } // impossible entre deux processus
	if (!nom || *carte(nom)) { C->err = 0x0502; return NULL; }
	if (entier) {
		GLint n = 0;
		if (cible) c_glGetBufferParameteriv(cible, 0x8764, &n); else c_glGetNamedBufferParameteriv(nom, 0x8764, &n);
		len = n;
	}
	if (len <= 0 || len > 1 << 30) { C->err = 0x0501; return NULL; }
	Carte *c = calloc(1, sizeof *c);
	if (!c || posix_memalign(&c->p, 64, len)) { free(c); C->err = 0x0505; return NULL; }
	c->nom = nom; c->debut = debut; c->len = len; c->acces = acces;
	// l'ancien contenu n'est demande que s'il peut servir : lecture, ou ecriture qui n'invalide pas
	if (acces & 1 || !(acces & (4 | 8))) {
		if (cible) c_glGetBufferSubData(cible, debut, len, c->p); else c_glGetNamedBufferSubData(nom, debut, len, c->p);
	}
	c->next = C->cartes; C->cartes = c;
	return c->p;
}
static GLboolean retire(GLenum cible, GLuint nom) {
	if (cible) nom = nom_lie(cible);
	Carte *c = *carte(nom);
	if (!c) { C->err = 0x0502; return 0; }
	if (c->acces & 2 && !(c->acces & 0x10 /* FLUSH_EXPLICIT */)) ecrire(cible, nom, c->debut, c->p, c->len, c->acces);
	oublie_carte(nom);
	return 1;
}
static void vide_carte(GLenum cible, GLuint nom, GLintptr debut, GLsizeiptr len) {
	if (cible) nom = nom_lie(cible);
	Carte *c = *carte(nom);
	if (!c || !(c->acces & 0x10) || debut < 0 || len < 0 || (uint64_t)debut + len > c->len) { C->err = 0x0501; return; }
	if (len) ecrire(cible, nom, c->debut + debut, (uint8_t *)c->p + debut, len, c->acces);
}
static GLbitfield acces_simple(GLenum a) { return a == 0x88B8 ? 1 : a == 0x88B9 ? 2 : 3; }
static void *m_glMapBuffer(GLenum t, GLenum a) { return projette(t, 0, 0, 0, acces_simple(a), true); }
static void *m_glMapBufferARB(GLenum t, GLenum a) { return m_glMapBuffer(t, a); }
static void *m_glMapBufferRange(GLenum t, GLintptr o, GLsizeiptr n, GLbitfield a) { return o < 0 ? NULL : projette(t, 0, o, n, a, false); }
static GLboolean m_glUnmapBuffer(GLenum t) { return retire(t, 0); }
static GLboolean m_glUnmapBufferARB(GLenum t) { return retire(t, 0); }
static void m_glFlushMappedBufferRange(GLenum t, GLintptr o, GLsizeiptr n) { vide_carte(t, 0, o, n); }
static void m_glGetBufferPointerv(GLenum t, GLenum pname, void **v) { Carte *c = *carte(nom_lie(t)); if (v) *v = c ? c->p : NULL; }
static void m_glGetBufferPointervARB(GLenum t, GLenum pname, void **v) { m_glGetBufferPointerv(t, pname, v); }
static void *m_glMapNamedBuffer(GLuint b, GLenum a) { return projette(0, b, 0, 0, acces_simple(a), true); }
static void *m_glMapNamedBufferEXT(GLuint b, GLenum a) { return m_glMapNamedBuffer(b, a); }
static void *m_glMapNamedBufferRange(GLuint b, GLintptr o, GLsizeiptr n, GLbitfield a) { return o < 0 ? NULL : projette(0, b, o, n, a, false); }
static void *m_glMapNamedBufferRangeEXT(GLuint b, GLintptr o, GLsizeiptr n, GLbitfield a) { return m_glMapNamedBufferRange(b, o, n, a); }
static GLboolean m_glUnmapNamedBuffer(GLuint b) { return retire(0, b); }
static GLboolean m_glUnmapNamedBufferEXT(GLuint b) { return retire(0, b); }
static void m_glFlushMappedNamedBufferRange(GLuint b, GLintptr o, GLsizeiptr n) { vide_carte(0, b, o, n); }
static void m_glFlushMappedNamedBufferRangeEXT(GLuint b, GLintptr o, GLsizeiptr n) { vide_carte(0, b, o, n); }
static void m_glGetNamedBufferPointerv(GLuint b, GLenum pname, void **v) { Carte *c = *carte(b); if (v) *v = c ? c->p : NULL; }
static void m_glGetNamedBufferPointervEXT(GLuint b, GLenum pname, void **v) { m_glGetNamedBufferPointerv(b, pname, v); }

// --- objets de sommets et tableaux en memoire du programme ---------------------------------------
static Vao *vao_de(GLuint v) {
	Vao *x = C->vaos;
	while (x && x->vao != v) x = x->next;
	if (!x) { x = calloc(1, sizeof *x); x->vao = v; x->next = C->vaos; C->vaos = x; }
	return x;
}
static void choisit_vao(GLuint v) {
	vao_de(C->vao)->ebuf = C->ebuf;
	C->vao = v;
	C->ebuf = vao_de(v)->ebuf;
}
static void m_glBindVertexArray(GLuint v) { choisit_vao(v); c_glBindVertexArray(v); }
static void m_glDeleteVertexArrays(GLsizei n, const GLuint *v) {
	for (int i = 0; i < n && v; i++) if (v[i]) {
		if (v[i] == C->vao) choisit_vao(0);
		vao_de(v[i])->ebuf = 0;
	}
	c_glDeleteVertexArrays(n, v);
}
static void m_glVertexArrayElementBuffer(GLuint v, GLuint b) {
	if (v == C->vao) C->ebuf = b; else vao_de(v)->ebuf = b;
	c_glVertexArrayElementBuffer(v, b);
}
// Note le tableau ; vrai s'il est en memoire du programme : le serveur le recevra au moment de dessiner.
static bool pose(int k, GLint size, GLenum type, GLsizei stride, const void *p, int norm, int entier) {
	if (C->vao) return false;
	Tab *t = &C->tab[k];
	t->p = p; t->size = size; t->type = type; t->stride = stride; t->norm = norm; t->entier = entier; t->vbo = C->abuf;
	return !C->abuf && p;
}
// Pointeur vers un tampon (ou nul) : transmis tout de suite, tel quel.
static void pointeur(int k, GLint size, GLenum type, GLsizei stride, const void *p, int norm, int entier) {
	if (pose(k, size, type, stride, p, norm, entier)) return;
	OpTableaux *o = gl32_cmd(OP_TABLEAUX, sizeof *o + sizeof(OpTableau));
	*o = (OpTableaux){1, C->abuf, C->client, 0};
	*(OpTableau *)(o + 1) = (OpTableau){k, size, type, stride, norm, entier, 0, (uintptr_t)p};
	gl32_fin();
}
static void m_glVertexPointer(GLint s, GLenum t, GLsizei st, const GLvoid *p) { pointeur(T_SOMMET, s, t, st, p, 0, 0); }
static void m_glNormalPointer(GLenum t, GLsizei st, const GLvoid *p) { pointeur(T_NORMALE, 3, t, st, p, 1, 0); }
static void m_glColorPointer(GLint s, GLenum t, GLsizei st, const GLvoid *p) { pointeur(T_COULEUR, s, t, st, p, 1, 0); }
static void m_glSecondaryColorPointer(GLint s, GLenum t, GLsizei st, const void *p) { pointeur(T_COULEUR2, s, t, st, p, 1, 0); }
static void m_glFogCoordPointer(GLenum t, GLsizei st, const void *p) { pointeur(T_BROUILLARD, 1, t, st, p, 0, 0); }
static void m_glIndexPointer(GLenum t, GLsizei st, const GLvoid *p) { pointeur(T_INDEX, 1, t, st, p, 0, 0); }
static void m_glEdgeFlagPointer(GLsizei st, const GLvoid *p) { pointeur(T_ARETE, 1, 0x1401, st, p, 0, 0); }
static void m_glTexCoordPointer(GLint s, GLenum t, GLsizei st, const GLvoid *p) { pointeur(T_TEX + C->client, s, t, st, p, 0, 0); }
static void attribut(GLuint i, GLint s, GLenum t, int norm, GLsizei st, const void *p, int entier) {
	if (i >= 32) { C->err = 0x0501; return; }
	pointeur(T_ATTR + i, s, t, st, p, norm, entier);
}
static void m_glVertexAttribPointer(GLuint i, GLint s, GLenum t, GLboolean n, GLsizei st, const void *p) { attribut(i, s, t, n, st, p, 0); }
static void m_glVertexAttribPointerARB(GLuint i, GLint s, GLenum t, GLboolean n, GLsizei st, const void *p) { attribut(i, s, t, n, st, p, 0); }
static void m_glVertexAttribIPointer(GLuint i, GLint s, GLenum t, GLsizei st, const void *p) { attribut(i, s, t, 0, st, p, 1); }
static void m_glVertexAttribLPointer(GLuint i, GLint s, GLenum t, GLsizei st, const void *p) { attribut(i, s, t, 0, st, p, 2); }
static int tableau_de(GLenum cap) {
	switch (cap) {
	case 0x8074: case 0x808E: return T_SOMMET;
	case 0x8075: case 0x808F: return T_NORMALE;
	case 0x8076: case 0x8090: return T_COULEUR;
	case 0x845E: case 0x845D: return T_COULEUR2;
	case 0x8457: case 0x8456: return T_BROUILLARD;
	case 0x8077: case 0x8091: return T_INDEX;
	case 0x8079: case 0x8093: return T_ARETE;
	case 0x8078: case 0x8092: return T_TEX + C->client;
	default: return -1;
	}
}
static void actif(int k, bool on) {
	if (C->vao || k < 0) return;
	if (on) C->actifs |= 1ull << k; else C->actifs &= ~(1ull << k);
}
static void m_glEnableClientState(GLenum c) { actif(tableau_de(c), 1); c_glEnableClientState(c); }
static void m_glDisableClientState(GLenum c) { actif(tableau_de(c), 0); c_glDisableClientState(c); }
static void m_glEnableVertexAttribArray(GLuint i) { if (i < 32) actif(T_ATTR + i, 1); c_glEnableVertexAttribArray(i); }
static void m_glDisableVertexAttribArray(GLuint i) { if (i < 32) actif(T_ATTR + i, 0); c_glDisableVertexAttribArray(i); }
static void m_glEnableVertexAttribArrayARB(GLuint i) { if (i < 32) actif(T_ATTR + i, 1); c_glEnableVertexAttribArrayARB(i); }
static void m_glDisableVertexAttribArrayARB(GLuint i) { if (i < 32) actif(T_ATTR + i, 0); c_glDisableVertexAttribArrayARB(i); }
static void m_glVertexAttribDivisor(GLuint i, GLuint d) { if (i < 32 && !C->vao) C->tab[T_ATTR + i].diviseur = d; c_glVertexAttribDivisor(i, d); }
static void m_glVertexAttribDivisorARB(GLuint i, GLuint d) { if (i < 32 && !C->vao) C->tab[T_ATTR + i].diviseur = d; c_glVertexAttribDivisorARB(i, d); }
static void m_glClientActiveTexture(GLenum t) { if (t - 0x84C0u < 8) C->client = t - 0x84C0; c_glClientActiveTexture(t); }
static void m_glClientActiveTextureARB(GLenum t) { if (t - 0x84C0u < 8) C->client = t - 0x84C0; c_glClientActiveTextureARB(t); }
static void m_glGetPointerv(GLenum p, GLvoid **v) {
	int k = tableau_de(p);
	if (!v) return;
	if (p == 0x0DF0 || p == 0x0DF3) *v = C->sel;
	else if (k >= 0) *v = (void *)C->tab[k].p;
	else { C->err = 0x0500; }
}
static void m_glGetPointervEXT(GLenum p, void **v) { m_glGetPointerv(p, v); }
static void m_glGetVertexAttribPointerv(GLuint i, GLenum pname, void **v) { if (v && i < 32) *v = (void *)C->tab[T_ATTR + i].p; }
static void m_glGetVertexAttribPointervARB(GLuint i, GLenum pname, void **v) { m_glGetVertexAttribPointerv(i, pname, v); }

static void m_glPushClientAttrib(GLbitfield m) {
	Pile *p = calloc(1, sizeof *p);
	if (p) {
		*p = (Pile){m, C->pack, C->unpack, {{0}}, C->actifs, C->abuf, C->ebuf, C->pbuf, C->ubuf, C->vao, C->client, C->pile};
		memcpy(p->tab, C->tab, sizeof p->tab);
		C->pile = p;
	}
	c_glPushClientAttrib(m);
}
static void m_glPopClientAttrib(void) {
	Pile *p = C->pile;
	if (p) {
		if (p->masque & 1) { C->pack = p->pack; C->unpack = p->unpack; C->pbuf = p->pbuf; C->ubuf = p->ubuf; *liaison(0x88EB) = p->pbuf; *liaison(0x88EC) = p->ubuf; }
		if (p->masque & 2) {
			choisit_vao(p->vao);
			C->ebuf = p->ebuf; C->abuf = p->abuf; C->client = p->client; C->actifs = p->actifs; *liaison(0x8892) = p->abuf;
			memcpy(C->tab, p->tab, sizeof C->tab);
		}
		C->pile = p->next;
		free(p);
	}
	c_glPopClientAttrib();
}

static uint64_t clients(void) { // tableaux actifs dont les donnees sont dans le programme
	uint64_t m = C->vao ? 0 : C->actifs, r = 0;
	for (int k = 0; m; k++, m >>= 1) if (m & 1 && !C->tab[k].vbo && C->tab[k].p) r |= 1ull << k;
	return r;
}
static unsigned element(const Tab *t) {
	unsigned n = t->size == 0x80E1 ? 4 : t->size;
	if (t->type == 0x8D9F || t->type == 0x8368 || t->type == 0x8C3B) return 4; // composantes groupees
	return n * (t->type == 0x1400 || t->type == 0x1401 ? 1 : t->type == 0x1402 || t->type == 0x1403 || t->type == 0x140B ? 2 : t->type == 0x140A ? 8 : 4);
}
// Envoie les sommets premier..dernier des tableaux du programme (instances : inst a partir de base).
static void tableaux(uint64_t m, uint32_t premier, uint32_t dernier, uint32_t inst, uint32_t base) {
	struct Zone { const uint8_t *a, *b; size_t ou; int k, zone; uint32_t pas; } z[T_N], f[T_N];
	int n = 0, nf = 0;
	for (int k = 0; m; k++, m >>= 1) {
		if (!(m & 1)) continue;
		const Tab *t = &C->tab[k];
		uint32_t el = element(t), pas = t->stride ? (uint32_t)t->stride : el, d = premier, fi = dernier;
		if (t->diviseur) { d = base; fi = base + (inst ? (inst - 1) / t->diviseur : 0); }
		z[n] = (struct Zone){t->p + (size_t)d * pas, t->p + (size_t)fi * pas + el, 0, k, 0, pas};
		n++;
	}
	// les tableaux entrelaces se recouvrent : chaque octet n'est envoye qu'une fois
	int ordre[T_N];
	for (int i = 0; i < n; i++) {
		int j = i;
		for (; j && z[ordre[j - 1]].a > z[i].a; j--) ordre[j] = ordre[j - 1];
		ordre[j] = i;
	}
	size_t octets = 0;
	for (int i = 0; i < n; i++) {
		struct Zone *x = &z[ordre[i]];
		if (nf && x->a <= f[nf - 1].b) { if (x->b > f[nf - 1].b) f[nf - 1].b = x->b; }
		else f[nf++] = (struct Zone){x->a, x->b};
		x->zone = nf - 1;
	}
	for (int i = 0; i < nf; i++) { f[i].ou = octets; octets += ((f[i].b - f[i].a) + 15) & ~15u; }
	if (octets > 256u << 20) { C->err = 0x0505; return; }
	OpTableaux *o = gl32_cmd(OP_TABLEAUX, sizeof *o + n * sizeof(OpTableau) + octets);
	*o = (OpTableaux){n, C->abuf, C->client, octets};
	OpTableau *e = (OpTableau *)(o + 1);
	uint8_t *don = (uint8_t *)(e + n);
	for (int i = 0; i < n; i++) {
		const Tab *t = &C->tab[z[i].k];
		// decalage du sommet 0 depuis le debut des donnees (negatif si premier > 0)
		e[i] = (OpTableau){z[i].k, t->size, t->type, z[i].pas, t->norm, t->entier, 0, (int64_t)f[z[i].zone].ou + (int64_t)((intptr_t)t->p - (intptr_t)f[z[i].zone].a)};
	}
	for (int i = 0; i < nf; i++) memcpy(don + f[i].ou, f[i].a, f[i].b - f[i].a);
	gl32_fin();
}
static void sommets(GLint first, GLsizei count, GLsizei inst, GLuint base) {
	uint64_t m = clients();
	if (m && count > 0 && first >= 0) tableaux(m, first, (uint32_t)first + count - 1, inst, base);
}
static void m_glDrawArrays(GLenum m, GLint f, GLsizei n) { sommets(f, n, 1, 0); c_glDrawArrays(m, f, n); }
static void m_glDrawArraysEXT(GLenum m, GLint f, GLsizei n) { sommets(f, n, 1, 0); c_glDrawArraysEXT(m, f, n); }
static void m_glDrawArraysInstanced(GLenum m, GLint f, GLsizei n, GLsizei i) { sommets(f, n, i, 0); c_glDrawArraysInstanced(m, f, n, i); }
static void m_glDrawArraysInstancedARB(GLenum m, GLint f, GLsizei n, GLsizei i) { sommets(f, n, i, 0); c_glDrawArraysInstancedARB(m, f, n, i); }
static void m_glDrawArraysInstancedEXT(GLenum m, GLint f, GLsizei n, GLsizei i) { sommets(f, n, i, 0); c_glDrawArraysInstancedEXT(m, f, n, i); }
static void m_glDrawArraysInstancedBaseInstance(GLenum m, GLint f, GLsizei n, GLsizei i, GLuint b) { sommets(f, n, i, b); c_glDrawArraysInstancedBaseInstance(m, f, n, i, b); }
static void m_glMultiDrawArrays(GLenum m, const GLint *f, const GLsizei *n, GLsizei d) {
	uint64_t t = clients();
	if (t && f && n) {
		uint32_t a = ~0u, b = 0;
		for (int i = 0; i < d; i++) if (n[i] > 0 && f[i] >= 0) { if ((uint32_t)f[i] < a) a = f[i]; if ((uint32_t)f[i] + n[i] - 1 > b) b = f[i] + n[i] - 1; }
		if (a <= b) tableaux(t, a, b, 1, 0);
	}
	c_glMultiDrawArrays(m, f, n, d);
}
static void m_glMultiDrawArraysEXT(GLenum m, const GLint *f, const GLsizei *n, GLsizei d) { m_glMultiDrawArrays(m, f, n, d); }
// Indices : avec des tableaux en memoire du programme, il faut connaitre le plus petit et le plus grand sommet.
static void indexes(GLsizei count, GLenum type, const void *ind, GLint base, GLsizei inst, GLuint binst) {
	uint64_t m = clients();
	if (!m || count <= 0 || count > 1 << 26) return;
	size_t len = (size_t)count * n_type(type);
	void *lu = NULL;
	if (C->ebuf) { // indices dans un tampon : les relire
		if (!(lu = malloc(len))) return;
		c_glGetBufferSubData(0x8893, (intptr_t)ind, len, lu);
		ind = lu;
	}
	uint32_t max_type = type == 0x1401 ? 0xFF : type == 0x1403 ? 0xFFFF : 0xFFFFFFFF, a = ~0u, b = 0, coupe = 0;
	bool coupures = false, demande = false;
	for (int i = 0; ind && i < count; i++) {
		uint32_t v = type == 0x1401 ? ((const uint8_t *)ind)[i] : type == 0x1403 ? ((const uint16_t *)ind)[i] : ((const uint32_t *)ind)[i];
		if (v == max_type || (demande && coupures && v == coupe)) {
			if (!demande) { // redemarrage de primitive : l'indice reserve n'est pas un sommet
				demande = true;
				if (c_glIsEnabled(0x8D69)) { coupures = true; coupe = max_type; }
				else if (c_glIsEnabled(0x8F9D)) { GLint r = -1; c_glGetIntegerv(0x8F9E, &r); coupures = true; coupe = r; }
			}
			if (coupures && v == coupe) continue;
		}
		if (v < a) a = v;
		if (v > b) b = v;
	}
	free(lu);
	if (a <= b && (int64_t)a + base >= 0) tableaux(m, a + base, b + base, inst, binst);
}
static void m_glDrawElements(GLenum m, GLsizei n, GLenum t, const GLvoid *p) { indexes(n, t, p, 0, 1, 0); c_glDrawElements(m, n, t, p); }
static void m_glDrawRangeElements(GLenum m, GLuint a, GLuint b, GLsizei n, GLenum t, const GLvoid *p) { indexes(n, t, p, 0, 1, 0); c_glDrawRangeElements(m, a, b, n, t, p); }
static void m_glDrawRangeElementsEXT(GLenum m, GLuint a, GLuint b, GLsizei n, GLenum t, const GLvoid *p) { indexes(n, t, p, 0, 1, 0); c_glDrawRangeElementsEXT(m, a, b, n, t, p); }
static void m_glDrawElementsBaseVertex(GLenum m, GLsizei n, GLenum t, const void *p, GLint bv) { indexes(n, t, p, bv, 1, 0); c_glDrawElementsBaseVertex(m, n, t, p, bv); }
static void m_glDrawRangeElementsBaseVertex(GLenum m, GLuint a, GLuint b, GLsizei n, GLenum t, const void *p, GLint bv) { indexes(n, t, p, bv, 1, 0); c_glDrawRangeElementsBaseVertex(m, a, b, n, t, p, bv); }
static void m_glDrawElementsInstanced(GLenum m, GLsizei n, GLenum t, const void *p, GLsizei i) { indexes(n, t, p, 0, i, 0); c_glDrawElementsInstanced(m, n, t, p, i); }
static void m_glDrawElementsInstancedARB(GLenum m, GLsizei n, GLenum t, const void *p, GLsizei i) { indexes(n, t, p, 0, i, 0); c_glDrawElementsInstancedARB(m, n, t, p, i); }
static void m_glDrawElementsInstancedEXT(GLenum m, GLsizei n, GLenum t, const void *p, GLsizei i) { indexes(n, t, p, 0, i, 0); c_glDrawElementsInstancedEXT(m, n, t, p, i); }
static void m_glDrawElementsInstancedBaseVertex(GLenum m, GLsizei n, GLenum t, const void *p, GLsizei i, GLint bv) { indexes(n, t, p, bv, i, 0); c_glDrawElementsInstancedBaseVertex(m, n, t, p, i, bv); }
static void m_glDrawElementsInstancedBaseInstance(GLenum m, GLsizei n, GLenum t, const void *p, GLsizei i, GLuint bi) { indexes(n, t, p, 0, i, bi); c_glDrawElementsInstancedBaseInstance(m, n, t, p, i, bi); }
static void m_glDrawElementsInstancedBaseVertexBaseInstance(GLenum m, GLsizei n, GLenum t, const void *p, GLsizei i, GLint bv, GLuint bi) {
	indexes(n, t, p, bv, i, bi);
	c_glDrawElementsInstancedBaseVertexBaseInstance(m, n, t, p, i, bv, bi);
}
// Plusieurs dessins en un : l'un apres l'autre (meme resultat).
static void m_glMultiDrawElements(GLenum m, const GLsizei *n, GLenum t, const void *const *p, GLsizei d) { for (int i = 0; i < d; i++) if (n[i] > 0) m_glDrawElements(m, n[i], t, p[i]); }
static void m_glMultiDrawElementsEXT(GLenum m, const GLsizei *n, GLenum t, const void *const *p, GLsizei d) { m_glMultiDrawElements(m, n, t, p, d); }
static void m_glMultiDrawElementsBaseVertex(GLenum m, const GLsizei *n, GLenum t, const void *const *p, GLsizei d, const GLint *bv) { for (int i = 0; i < d; i++) if (n[i] > 0) m_glDrawElementsBaseVertex(m, n[i], t, p[i], bv[i]); }
// glArrayElement est dans glBegin/glEnd, ou les pointeurs ne peuvent pas changer : le sommet est envoye valeur par valeur.
static void lit4(const Tab *t, GLint i, float v[4]) {
	unsigned n = t->size == 0x80E1 ? 4 : t->size, el = element(t);
	const uint8_t *p = t->p + (size_t)i * (t->stride ? (unsigned)t->stride : el);
	v[0] = v[1] = v[2] = 0; v[3] = 1;
	for (unsigned k = 0; k < n && k < 4; k++) {
		double x; float m = 1;
		switch (t->type) {
		case 0x1400: x = ((const int8_t *)p)[k]; m = 127; break;
		case 0x1401: x = p[k]; m = 255; break;
		case 0x1402: x = ((const int16_t *)p)[k]; m = 32767; break;
		case 0x1403: x = ((const uint16_t *)p)[k]; m = 65535; break;
		case 0x1404: x = ((const int32_t *)p)[k]; m = 2147483647.f; break;
		case 0x1405: x = ((const uint32_t *)p)[k]; m = 4294967295.f; break;
		case 0x140A: { double d; memcpy(&d, p + 8 * k, 8); x = d; } break;
		default: { float f; memcpy(&f, p + 4 * k, 4); x = f; } break;
		}
		v[k] = t->norm ? x / m : x;
	}
	if (t->size == 0x80E1) { float r = v[0]; v[0] = v[2]; v[2] = r; }
}
static void m_glArrayElement(GLint i) {
	uint64_t m = clients();
	if (!m) { c_glArrayElement(i); return; }
	float v[4];
	#define A(k) if (m >> (k) & 1) if (lit4(&C->tab[k], i, v), 1)
	A(T_NORMALE) c_glNormal3f(v[0], v[1], v[2]);
	if (m >> T_COULEUR & 1) { // octets : tels quels, pour la meme couleur au bit pres
		const Tab *t = &C->tab[T_COULEUR];
		if (t->type == 0x1401) {
			const uint8_t *p = t->p + (size_t)i * (t->stride ? (unsigned)t->stride : element(t));
			if (t->size == 3) c_glColor3ub(p[0], p[1], p[2]);
			else if (t->size == 0x80E1) c_glColor4ub(p[2], p[1], p[0], p[3]);
			else c_glColor4ub(p[0], p[1], p[2], p[3]);
		} else if (lit4(t, i, v), 1) c_glColor4f(v[0], v[1], v[2], v[3]);
	}
	A(T_COULEUR2) c_glSecondaryColor3f(v[0], v[1], v[2]);
	A(T_BROUILLARD) c_glFogCoordf(v[0]);
	for (int u = 0; u < 8; u++) A(T_TEX + u) c_glMultiTexCoord4f(0x84C0 + u, v[0], v[1], v[2], v[3]);
	for (int u = 1; u < 32; u++) A(T_ATTR + u) c_glVertexAttrib4f(u, v[0], v[1], v[2], v[3]);
	int dernier = m >> T_ATTR & 1 ? T_ATTR : T_SOMMET; // le sommet en dernier : c'est lui qui emet
	if (m >> dernier & 1) {
		lit4(&C->tab[dernier], i, v);
		if (dernier == T_SOMMET) c_glVertex4f(v[0], v[1], v[2], v[3]); else c_glVertexAttrib4f(0, v[0], v[1], v[2], v[3]);
	}
	#undef A
}
static void m_glInterleavedArrays(GLenum format, GLsizei stride, const GLvoid *p) {
	// composantes de texture, de couleur (et octets ?), normale, sommet
	static const struct { uint8_t t, c, cub, n, v; } f[14] = {{0, 0, 0, 0, 2}, {0, 0, 0, 0, 3}, {0, 4, 1, 0, 2}, {0, 4, 1, 0, 3}, {0, 3, 0, 0, 3},
		{0, 0, 0, 1, 3}, {0, 4, 0, 1, 3}, {2, 0, 0, 0, 3}, {4, 0, 0, 0, 4}, {2, 4, 1, 0, 3}, {2, 3, 0, 0, 3}, {2, 0, 0, 1, 3}, {2, 4, 0, 1, 3}, {4, 4, 0, 1, 4}};
	unsigned i = format - 0x2A20;
	if (i >= 14 || stride < 0) { C->err = 0x0500; return; }
	unsigned oc = f[i].t * 4, on = oc + (f[i].c ? f[i].cub ? 4 : f[i].c * 4 : 0), ov = on + (f[i].n ? 12 : 0);
	GLsizei pas = stride ? stride : (GLsizei)(ov + f[i].v * 4);
	const uint8_t *q = p;
	m_glDisableClientState(0x8079); m_glDisableClientState(0x8077); m_glDisableClientState(0x845E); m_glDisableClientState(0x8457);
	if (f[i].t) { m_glEnableClientState(0x8078); m_glTexCoordPointer(f[i].t, 0x1406, pas, q); } else m_glDisableClientState(0x8078);
	if (f[i].c) { m_glEnableClientState(0x8076); m_glColorPointer(f[i].c, f[i].cub ? 0x1401 : 0x1406, pas, q + oc); } else m_glDisableClientState(0x8076);
	if (f[i].n) { m_glEnableClientState(0x8075); m_glNormalPointer(0x1406, pas, q + on); } else m_glDisableClientState(0x8075);
	m_glEnableClientState(0x8074); m_glVertexPointer(f[i].v, 0x1406, pas, q + ov);
}

// --- table des fonctions ---------------------------------------------------------------------------
#pragma GCC diagnostic ignored "-Wcast-function-type"
static void *const talons32[GL_NFN] = {
#define GL32_TABLE
#include "gl32_gen.h"
#undef GL32_TABLE
};
static const char *const noms32[GL_NFN] = {
#define GLB(r, n, p, a) #n,
#define GLE GLB
#include "glfn.h"
#undef GLB
#undef GLE
	"glFlush", "glFinish", "glViewport"};
void *gl_sym(const char *n) {
	for (int i = 0; i < GL_NFN; i++) if (!strcmp(n, noms32[i])) return gl_fp[i] != (void *)t_refus ? gl_fp[i] : NULL;
	return NULL;
}

// --- le serveur ------------------------------------------------------------------------------------
// Notre propre chemin, lu au depart : apres le bac a sable (autre vue des fichiers), /proc/self/exe ne le donne plus.
static char moi_meme[4096];
__attribute__((constructor)) static void chez_moi(void) { if (readlink("/proc/self/exe", moi_meme, sizeof moi_meme - 1) < 0) *moi_meme = 0; }
static bool chemin_serveur(char *p, size_t n) {
	const char *e = getenv("PASSERELLE_GL");
	if (e) return strcmp(e, "non") && snprintf(p, n, "%s", e) < (int)n && !access(p, X_OK);
	const char *s = strrchr(moi_meme, '/');
	if (s) {
		// dans les logiciels du SSD (relais.c), la variante dynamique s'appelle « passerelle » a cote de nous
		const char *nom = !strncmp(moi_meme, "/run/beretos/gl/", 16) ? "passerelle" : "passerelle-gl";
		if (snprintf(p, n, "%.*s/%s", (int)(s - moi_meme), moi_meme, nom) < (int)n && !access(p, X_OK)) return true;
	}
	snprintf(p, n, "/usr/lib/beretos/passerelle-gl");
	return !access(p, X_OK);
}
static bool demarre(void) {
	char prog[4096];
	int s[2];
	if (!chemin_serveur(prog, sizeof prog)) return false;
	if (socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0, s)) return false;
	serveur = fork();
	if (!serveur) {
		if (s[1] == 3) fcntl(3, F_SETFD, 0); else dup2(s[1], 3);
		execl(prog, "passerelle-gl", "--serveur-gl", "3", (char *)NULL);
		_exit(127);
	}
	close(s[1]);
	sock = s[0];
	Salut h;
	ssize_t recu = serveur < 0 ? -1 : recv(sock, &h, sizeof h, 0);
	if (recu != sizeof h || !h.ok) {
		if (getenv("PASSERELLE_DEBUG")) fprintf(stderr, "serveur 3D : %s, reponse %d (%s)\n", prog, (int)recu, recu < 0 ? strerror(errno) : "");
		close(sock); sock = -1;
		if (serveur > 0) waitpid(serveur, NULL, 0);
		return false;
	}
	for (int i = 0; i < GL_NFN; i++) gl_fp[i] = h.presentes[i / 8] >> (i % 8) & 1 && talons32[i] ? talons32[i] : (void *)t_refus;
	pthread_key_create(&cle, canal_fin);
	cpu_set_t c;
	if (!sched_getaffinity(0, sizeof c, &c) && CPU_COUNT(&c) < 2) spin_max = 0;
	return true;
}
static bool pret;
static void charge(void) { pret = demarre(); if (!pret) fprintf(stderr, "passerelle : affichage 3D indisponible (pas de serveur 3D)\n"); }
bool gl_charge(void) {
	static pthread_once_t once = PTHREAD_ONCE_INIT;
	pthread_once(&once, charge);
	return pret && !atomic_load(&morte);
}
__attribute__((constructor)) static void talons(void) { for (int i = 0; i < GL_NFN; i++) gl_fp[i] = (void *)t_refus; }

int gl_serveur(int s) { return 126; } // le serveur est en 64 bits

// --- les fonctions de glbase.c ---------------------------------------------------------------------
static _Atomic uint32_t numero = 1;
EGLContext gl_contexte(const PixFmt *f, int major, int minor, int profil, int drapeaux, EGLContext partage) {
	if (!gl_charge()) return NULL;
	Ctx32 *x = calloc(1, sizeof *x);
	x->id = atomic_fetch_add(&numero, 1);
	x->pack.align = x->unpack.align = 4;
	x->rendu = 0x1C00;
	OpContexte *o = gl32_cmd(OP_CONTEXTE, sizeof *o);
	*o = (OpContexte){x->id, *f, major, minor, profil, drapeaux, partage ? ((Ctx32 *)partage)->id : 0};
	gl32_sync();
	if (!o->id || !gl_charge()) { free(x); return NULL; }
	return x;
}
void gl_contexte_fin(EGLContext c) {
	Ctx32 *x = c;
	if (!x) return;
	uint32_t *o = gl32_cmd(OP_CTX_FIN, 4);
	*o = x->id;
	gl32_fin();
	if (C == x) C = &aucun;
	while (x->cartes) { Carte *n = x->cartes->next; free(x->cartes->p); free(x->cartes); x->cartes = n; }
	while (x->vaos) { Vao *n = x->vaos->next; free(x->vaos); x->vaos = n; }
	while (x->pile) { Pile *n = x->pile->next; free(x->pile); x->pile = n; }
	for (int i = 0; i < 5; i++) free(x->texte[i]);
	for (int i = 0; i < x->next; i++) free(x->exts[i]);
	free(x->exts); free(x->ext); free(x);
}
EGLSurface gl_tampon(const PixFmt *f, int w, int h) {
	if (!gl_charge()) return NULL;
	uint32_t id = atomic_fetch_add(&numero, 1);
	OpTampon *o = gl32_cmd(OP_TAMPON, sizeof *o);
	*o = (OpTampon){id, *f, w, h};
	gl32_sync();
	return o->id && gl_charge() ? (EGLSurface)(uintptr_t)id : NULL;
}
void gl_tampon_fin(EGLSurface s) {
	if (!s) return;
	uint32_t *o = gl32_cmd(OP_TAMPON_FIN, 4);
	*o = (uintptr_t)s;
	gl32_fin();
}
bool gl_courant(EGLSurface s, EGLContext c) {
	if (!gl_charge()) return false;
	Ctx32 *x = c;
	OpCourant *o = gl32_cmd(OP_COURANT, sizeof *o);
	*o = (OpCourant){(uintptr_t)s, x ? x->id : 0, 0};
	gl32_sync();
	bool ok = o->ok && gl_charge();
	if (ok) C = x ? x : &aucun;
	return ok;
}
EGLContext gl_contexte_courant(void) { return C == &aucun ? NULL : C; }
void gl32_lit(uint32_t vue, GLuint fbo, GLenum tampon, int sw, int sh, int w, int h, bool flip, void *px) {
	OpLit *o = gl32_cmd(OP_LIT, sizeof *o + (size_t)w * h * 4);
	*o = (OpLit){vue, fbo, tampon, sw, sh, w, h, flip};
	gl32_sync();
	memcpy(px, o + 1, (size_t)w * h * 4);
}
void gl32_lit_fin(uint32_t vue) {
	uint32_t *o = gl32_cmd(OP_LIT_FIN, 4);
	*o = vue;
	gl32_fin();
}
#endif
