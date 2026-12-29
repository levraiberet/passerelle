// Commun a Direct3D 9, 11 et DXGI (d3d9.c, d3d11.c) : objets COM, tables de methodes (d3dvt.h), formats, traduction des shaders.
#pragma once
#include "glb.h"

typedef int32_t HR;
#define S_OK 0
#define S_FALSE 1
#define E_NOTIMPL ((HR)0x80004001)
#define E_NOINTERFACE ((HR)0x80004002)
#define E_FAIL ((HR)0x80004005)
#define E_INVALIDARG ((HR)0x80070057)
#define E_OUTOFMEMORY ((HR)0x8007000E)
typedef struct { uint32_t a; uint16_t b, c; uint8_t d[8]; } Guid;
static inline bool est(const Guid *g, uint32_t a) { return g->a == a; } // le premier mot suffit a distinguer les interfaces servies

HR d3d_absente(const char *nom); // methode pas faite : le dit une fois, E_NOTIMPL
#define A1 uintptr_t a
#define A2 A1, uintptr_t b
#define A3 A2, uintptr_t c
#define A4 A3, uintptr_t d
#define A5 A4, uintptr_t e
#define A6 A5, uintptr_t f
#define A7 A6, uintptr_t g
#define A8 A7, uintptr_t h
#define A9 A8, uintptr_t i
#define A10 A9, uintptr_t j
#define A11 A10, uintptr_t k
#define A12 A11, uintptr_t l
#define A13 A12, uintptr_t m
#define A14 A13, uintptr_t n
#define TALON(i, m, n) static WINAPI HR s_##i##_##m(A##n) { return d3d_absente(#i "::" #m); }
// La table vt_ d'une interface est remplie de talons puis completee avec METHODE ; les K_ d'une interface se suivent.
#define BASE(i, m) vt_##i[K_##i##_##m - K_##i##_QueryInterface]
#define METHODE(i, m, f) BASE(i, m) = (void *)f

// --- base COM : compte de references ; un enfant garde son peripherique en vie ------------------------------------
typedef struct Com Com;
struct Com { void *const *vt; long ref; void *dev; void (*fin)(Com *); uint32_t iid; Com *garde; }; // garde : objet retenu par celui-ci
static inline void retient(void *o) { if (o) __atomic_add_fetch(&((Com *)o)->ref, 1, __ATOMIC_SEQ_CST); }
static inline void lache(void *p) {
	Com *o = p;
	if (!o || __atomic_sub_fetch(&o->ref, 1, __ATOMIC_SEQ_CST)) return;
	Com *g = o->garde, *d = (Com *)o->dev != o ? (Com *)o->dev : NULL;
	if (o->fin) o->fin(o);
	free(o);
	lache(g);
	lache(d); // un enfant garde son peripherique en vie
}
static inline WINAPI uint32_t o_AddRef(Com *o) { retient(o); return o->ref; }
static inline WINAPI uint32_t o_Release(Com *o) { uint32_t n = o->ref - 1; lache(o); return n; }
static inline void *objet(size_t n, void *const *vt, uint32_t iid, void *dev, void (*fin)(Com *)) {
	Com *o = calloc(1, n);
	o->vt = vt; o->ref = 1; o->dev = dev; o->fin = fin; o->iid = iid;
	if (dev) retient(dev);
	return o;
}

// --- traduction des shaders (d3dbc.c : DXBC SM4/5 ; d3dsm.c : SM1 a 3) -------------------------------------------
typedef struct { char nom[24]; int index, registre, type, systeme; uint8_t masque; } Semantique; // type : 1 uint, 2 int, 3 float
typedef struct {
	char *glsl;
	int type;                      // 0 pixel, 1 sommet, 2 geometrie, 5 calcul
	uint32_t uav_tampons, uav_images, srv_tampons; // emplacements u# (tampons, images) et t# (tampons bruts ou structures)
	char uav_lue[8];               // image lue : 'f', 'i' ou 'u' (format r32) ; 0 : ecrite seulement
	Semantique entree[32], sortie[32];
	int nentree, nsortie;
	int cb[16];                    // vec4 declares par tampon constant (0 : absent)
	int npaire;
	struct { uint8_t t, s; bool comparaison; int dim; } paire[32]; // unites de texture : texture t, echantillonneur s (255 : aucun)
	uint32_t entrees_vs_lues;
} Shader;
bool dxbc_traduit(const void *code, size_t taille, Shader *s);
// Direct3D 9 : entree[].registre = v#, .type = emplacement de l'attribut ; paire[].t = echantillonneur s#
bool sm_traduit(const uint32_t *code, Shader *s);
int sm_attribut(int usage, int indice);
int sm_interpolation(int usage, int indice);
// fin commune des shaders de pixel 9 : test alpha et brouillard (etats du peripherique)
#define SM_FIN_PIXEL "vec4 k = cible[0]; bool garde = testAlpha == 0 || testAlpha == 8 ? true : testAlpha == 1 ? false : testAlpha == 2 ? k.a < refAlpha - 0.002 : testAlpha == 3 ? abs(k.a - refAlpha) < 0.002 : testAlpha == 4 ? k.a <= refAlpha + 0.002 : testAlpha == 5 ? k.a > refAlpha + 0.002 : testAlpha == 6 ? abs(k.a - refAlpha) >= 0.002 : k.a >= refAlpha - 0.002; if (!garde) discard; if (brume != 0) cible[0].rgb = mix(couleurBrume, cible[0].rgb, clamp(lv[10].x, 0.0, 1.0));"
void shader_libere(Shader *s);
GLuint gl_compile(GLenum type, const char *src);
GLuint gl_lie(GLuint vs, GLuint ps);
GLuint gl_lie3(GLuint vs, GLuint gs, GLuint ps);
typedef struct { char *p; size_t n, cap; } Texte;
void texte(Texte *t, const char *fmt, ...);
