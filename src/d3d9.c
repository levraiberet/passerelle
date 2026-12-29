// Direct3D 9, traduit en OpenGL 4.5 (Mesa) : peripherique, tampons, textures, surfaces, shaders 1.x a 3.0 (d3dsm.c)
// et pipeline fixe (transformations, lumieres, etages de texture, brouillard, test alpha). Image a origine en haut
// par glClipControl, decalage d'un demi-pixel fait dans les shaders de sommet.
#include "d3d.h"
#include <stddef.h>

#define D3DERR_INVALIDCALL ((HR)0x8876086C)
#define D3DERR_NOTAVAILABLE ((HR)0x8876086A)
typedef struct Dev9 Dev9;
#define VT_IDirect3D9
#define VT_IDirect3DDevice9
#define VT_IDirect3DVertexBuffer9
#define VT_IDirect3DIndexBuffer9
#define VT_IDirect3DTexture9
#define VT_IDirect3DCubeTexture9
#define VT_IDirect3DSurface9
#define VT_IDirect3DSwapChain9
#define VT_IDirect3DVertexDeclaration9
#define VT_IDirect3DVertexShader9
#define VT_IDirect3DPixelShader9
#define VT_IDirect3DStateBlock9
#define VT_IDirect3DQuery9
#define V(i, m, n) TALON(i, m, n)
#include "d3dvt.h"
#undef V
#define V(i, m, n) K_##i##_##m,
enum {
#include "d3dvt.h"
	K_total9 };
#undef V
#define VT(i) static void *vt_##i[128];
VT(IDirect3D9) VT(IDirect3DDevice9) VT(IDirect3DVertexBuffer9) VT(IDirect3DIndexBuffer9) VT(IDirect3DTexture9) VT(IDirect3DCubeTexture9)
VT(IDirect3DSurface9) VT(IDirect3DSwapChain9) VT(IDirect3DVertexDeclaration9) VT(IDirect3DVertexShader9) VT(IDirect3DPixelShader9)
VT(IDirect3DStateBlock9) VT(IDirect3DQuery9)
static void talons9(void) {
	#define V(i, m, n) BASE(i, m) = (void *)s_##i##_##m;
	#include "d3dvt.h"
	#undef V
}

// --- formats ------------------------------------------------------------------------------------
typedef struct { uint32_t d3d; uint16_t interne, forme, type; uint8_t octets, bloc, echange; } F9; // echange : canaux a remplacer
#define FCC(a, b, c, d) ((a) | (b) << 8 | (c) << 16 | (uint32_t)(d) << 24)
static const F9 f9[] = {
	{21, 0x8058, 0x80E1, 0x1401, 4, 1, 0}, {22, 0x8058, 0x80E1, 0x1401, 4, 1, 1}, {20, 0x8051, 0x80E0, 0x1401, 3, 1, 0},
	{23, 0x8D62, 0x1907, 0x8363, 2, 1, 0}, {24, 0x8058, 0x80E1, 0x8366, 2, 1, 1}, {25, 0x8057, 0x80E1, 0x8366, 2, 1, 0},
	{26, 0x8056, 0x80E1, 0x8365, 2, 1, 0}, {30, 0x8056, 0x80E1, 0x8365, 2, 1, 1}, {28, 0x8229, 0x1903, 0x1401, 1, 1, 2},
	{32, 0x8058, 0x1908, 0x1401, 4, 1, 0}, {33, 0x8058, 0x1908, 0x1401, 4, 1, 1}, {50, 0x8229, 0x1903, 0x1401, 1, 1, 3}, {51, 0x822B, 0x8227, 0x1401, 2, 1, 4},
	{34, 0x822C, 0x8227, 0x1403, 4, 1, 0}, {35, 0x8059, 0x80E1, 0x8368, 4, 1, 0}, {36, 0x805B, 0x1908, 0x1403, 8, 1, 0},
	{111, 0x822D, 0x1903, 0x140B, 2, 1, 0}, {112, 0x822F, 0x8227, 0x140B, 4, 1, 0}, {113, 0x881A, 0x1908, 0x140B, 8, 1, 0},
	{114, 0x822E, 0x1903, 0x1406, 4, 1, 0}, {115, 0x8230, 0x8227, 0x1406, 8, 1, 0}, {116, 0x8814, 0x1908, 0x1406, 16, 1, 0},
	{75, 0x88F0, 0x84F9, 0x84FA, 4, 1, 0}, {77, 0x81A6, 0x1902, 0x1405, 4, 1, 0}, {80, 0x81A5, 0x1902, 0x1403, 2, 1, 0}, {71, 0x88F0, 0x84F9, 0x84FA, 4, 1, 0},
	{FCC('D', 'X', 'T', '1'), 0x83F1, 0, 0, 8, 4, 0}, {FCC('D', 'X', 'T', '2'), 0x83F2, 0, 0, 16, 4, 0}, {FCC('D', 'X', 'T', '3'), 0x83F2, 0, 0, 16, 4, 0},
	{FCC('D', 'X', 'T', '4'), 0x83F3, 0, 0, 16, 4, 0}, {FCC('D', 'X', 'T', '5'), 0x83F3, 0, 0, 16, 4, 0},
};
static const F9 *fmt9(uint32_t f) { for (size_t i = 0; i < sizeof f9 / sizeof *f9; i++) if (f9[i].d3d == f) return &f9[i]; return NULL; }
static bool profondeur9(uint32_t f) { return f == 70 || f == 71 || f == 73 || f == 75 || f == 77 || f == 79 || f == 80 || f == 82; }
static void canaux(GLuint id, int echange) {
	static const GLint s[5][4] = {{GL_RED, GL_GREEN, GL_BLUE, GL_ALPHA}, {GL_RED, GL_GREEN, GL_BLUE, GL_ONE}, {GL_ZERO, GL_ZERO, GL_ZERO, GL_RED}, {GL_RED, GL_RED, GL_RED, GL_ONE}, {GL_RED, GL_RED, GL_RED, GL_GREEN}};
	if (echange) G(glTextureParameteriv)(id, GL_TEXTURE_SWIZZLE_RGBA, s[echange]);
}

// --- objets ----------------------------------------------------------------------------------------
typedef struct { uint32_t format, type, usage, pool, ms, qualite, w, h; } Desc9;
typedef struct Tex Tex;
typedef struct Surf9 {
	Com o;
	Desc9 d;
	const F9 *f;
	Tex *tex;           // surface d'une texture (la texture compte les references), sinon NULL
	GLuint id;          // texture GL qui porte l'image
	unsigned niveau, face;
	uint8_t *ombre;     // copie en memoire ordinaire (Lock)
	int lx, ly, lw, lh; // rectangle verrouille
	bool lecture;
} Surf9;
struct Tex { Com o; GLuint id; unsigned niveaux, faces; bool cube; const F9 *f; Desc9 d; Surf9 *s[6][15]; unsigned lod; };
typedef struct { Com o; GLuint id; uint8_t *ombre; unsigned taille, usage, fvf, format, pool; unsigned lo, ln; bool jeter; } Buf9;
typedef struct { uint16_t flux, offset; uint8_t type, methode, usage, indice; } Elem;
typedef struct { Com o; int n; Elem e[65]; uint32_t fvf; } Decl;
typedef struct { Com o; Shader s; GLuint id; uint32_t *code; unsigned mots; } Sh9;
typedef struct { uint32_t x, y, w, h; float zn, zf; } Vp;
typedef struct { float diffuse[4], ambient[4], specular[4], emissive[4], puissance; } Materiau;
typedef struct { uint32_t type; float diffuse[4], specular[4], ambient[4], pos[3], dir[3], portee, falloff, att[3], theta, phi; } Lumiere;
typedef struct { Buf9 *b; uint32_t off, pas, freq; } Flux;
// Tout ce qu'un bloc d'etats enregistre et rejoue (octet par octet) : que des donnees simples.
typedef struct {
	uint32_t rs[256];
	uint32_t ss[21][16];
	uint32_t tss[8][33];
	float transfo[11][16]; // vue, projection, textures 0-7, monde
	Materiau mat;
	Lumiere lum[8];
	uint8_t allumee[8];
	Vp vp;
	int ciseau[4];
	float vsc[256][4], psc[256][4];
	int vsi[16][4], psi[16][4], vsb[16], psb[16];
	Flux flux[16];
	Buf9 *indices;
	Decl *decl;
	Sh9 *vs, *ps;
	Tex *tex[21];
	uint32_t fvf;
} Etat9;
typedef struct Bloc { Com o; Etat9 e; uint8_t masque[sizeof(Etat9)]; } Bloc;
typedef struct Lien { const void *vs, *ps; uint64_t cle; GLuint p; struct Lien *next; } Lien;
typedef struct Fixe { uint64_t cle[8]; GLuint id; struct Fixe *next; } Fixe;
typedef struct { uint32_t w, h, format, nombre, ms, qualite, effet; HWND fenetre; BOOL fenetree, auto_z; uint32_t format_z, drapeaux, hz, intervalle; } Params;
struct Dev9 {
	Com o;
	Com *d3d;
	EGLContext gl;
	EGLSurface pb;
	Params p;
	HWND focus;
	uint32_t creation;
	Surf9 *dos, *zauto, *rt[4], *z;
	Etat9 e;
	Bloc *enregistre; // BeginStateBlock
	Etat9 avant;
	GLuint vao, fbo, fbo2, ubo_vs, ubo_ps, up_v, up_i, fixe_vs, fixe_vsrhw;
	bool cv_sale, cp_sale;
	Lien *liens;
	Fixe *fixes;
	Lumiere lum_def;
};
static const PixFmt PF9 = {.alpha = 8};
static void entre(Dev9 *d) { if (gl_contexte_courant() != d->gl && !gl_courant(d->pb, d->gl)) fprintf(stderr, "passerelle : contexte Direct3D 9 utilise par deux fils\n"); }

static WINAPI HR q9(Com *o, const Guid *g, void **out) { // IUnknown et l'interface elle-meme
	if (!out) return D3DERR_INVALIDCALL;
	*out = o; retient(o);
	return S_OK;
}
static WINAPI HR com_GetDevice(Com *o, void **d) { *d = o->dev; retient(o->dev); return S_OK; }
static WINAPI HR com_SetPrivate(Com *o, const Guid *g, const void *p, DWORD n, DWORD f) { return S_OK; }
static WINAPI HR com_GetPrivate(Com *o, const Guid *g, void *p, DWORD *n) { return (HR)0x88760866; }
static WINAPI HR com_FreePrivate(Com *o, const Guid *g) { return S_OK; }
static WINAPI DWORD com_prio(Com *o, DWORD p) { return 0; }
static WINAPI DWORD com_getprio(Com *o) { return 0; }
static WINAPI void com_preload(Com *o) {}

// --- surfaces et textures ---------------------------------------------------------------------------
static unsigned cote9(unsigned v, unsigned n) { v >>= n; return v ? v : 1; }
static unsigned pas9(const F9 *f, unsigned w) { return (w + f->bloc - 1) / f->bloc * f->octets; }
static unsigned lignes9(const F9 *f, unsigned h) { return (h + f->bloc - 1) / f->bloc; }
// les images 24 bits et les profondeurs ont un pas aligne sur 4 comme les donne Windows
static unsigned pas_lock(const F9 *f, unsigned w) { return (pas9(f, w) + 3) & ~3u; }
static void surface_fin(Com *o) {
	Surf9 *s = (Surf9 *)o;
	if (!s->tex && s->id) { entre(o->dev); G(glDeleteTextures)(1, &s->id); }
	free(s->ombre);
}
static Surf9 *surface(Dev9 *d, const Desc9 *desc) { // image seule : cible de rendu, profondeur, memoire
	const F9 *f = fmt9(desc->format);
	Surf9 *s = objet(sizeof *s, vt_IDirect3DSurface9, 0x0cfbaf3a, d, surface_fin);
	s->d = *desc; s->f = f; s->d.type = 1;
	if (desc->pool != 2 && desc->pool != 3) { // en memoire ordinaire : pas d'image GL
		entre(d);
		G(glCreateTextures)(desc->ms > 1 ? GL_TEXTURE_2D_MULTISAMPLE : GL_TEXTURE_2D, 1, &s->id);
		GLenum interne = profondeur9(desc->format) ? (desc->format == 80 ? GL_DEPTH_COMPONENT16 : GL_DEPTH24_STENCIL8) : f ? f->interne : GL_RGBA8;
		if (desc->ms > 1) G(glTextureStorage2DMultisample)(s->id, desc->ms > 8 ? 8 : desc->ms, interne, desc->w, desc->h, 1);
		else G(glTextureStorage2D)(s->id, 1, interne, desc->w, desc->h);
	}
	return s;
}
static void televerse9(Surf9 *s, int x, int y, int w, int h) {
	const F9 *f = s->f;
	if (!s->id || !s->ombre || !f || w <= 0 || h <= 0) return;
	entre(s->o.dev);
	unsigned pas = pas_lock(f, cote9(s->d.w, 0));
	G(glBindBuffer)(GL_PIXEL_UNPACK_BUFFER, 0);
	G(glPixelStorei)(GL_UNPACK_ALIGNMENT, 1);
	bool cube = s->tex && s->tex->cube;
	const uint8_t *src = s->ombre + (size_t)(y / f->bloc) * pas + (size_t)(x / f->bloc) * f->octets;
	unsigned utile = pas9(f, w), nl = lignes9(f, h);
	uint8_t *c = malloc((size_t)utile * nl);
	for (unsigned i = 0; i < nl; i++) memcpy(c + (size_t)i * utile, src + (size_t)i * pas, utile);
	if (f->bloc > 1) {
		if (cube) G(glCompressedTextureSubImage3D)(s->id, s->niveau, x, y, s->face, w, h, 1, f->interne, utile * nl, c);
		else G(glCompressedTextureSubImage2D)(s->id, s->niveau, x, y, w, h, f->interne, utile * nl, c);
	} else if (cube) G(glTextureSubImage3D)(s->id, s->niveau, x, y, s->face, w, h, 1, f->forme, f->type, c);
	else G(glTextureSubImage2D)(s->id, s->niveau, x, y, w, h, f->forme, f->type, c);
	free(c);
}
static void relit9(Surf9 *s) { // image de la puce vers l'ombre
	const F9 *f = s->f;
	if (!s->id || !f || f->bloc > 1) return;
	entre(s->o.dev);
	unsigned pas = pas_lock(f, s->d.w);
	G(glBindBuffer)(GL_PIXEL_PACK_BUFFER, 0);
	G(glPixelStorei)(GL_PACK_ALIGNMENT, 4);
	G(glPixelStorei)(GL_PACK_ROW_LENGTH, 0);
	G(glGetTextureSubImage)(s->id, s->niveau, 0, 0, s->tex && s->tex->cube ? s->face : 0, s->d.w, s->d.h, 1, f->forme, f->type, pas * s->d.h, s->ombre);
}
typedef struct { int pas; void *bits; } Lock9;
static WINAPI HR surf_LockRect(Surf9 *s, Lock9 *l, const WRect *r, DWORD drapeaux) {
	if (!l || !s->f) return D3DERR_INVALIDCALL;
	unsigned pas = pas_lock(s->f, s->d.w);
	bool neuve = !s->ombre;
	if (neuve) s->ombre = calloc(lignes9(s->f, s->d.h), pas);
	if (s->d.usage & 3 && s->id && !(drapeaux & 0x2000)) relit9(s); // cible de rendu : la puce a pu l'ecrire
	s->lx = r ? r->left : 0; s->ly = r ? r->top : 0;
	s->lw = r ? r->right - r->left : (int)s->d.w; s->lh = r ? r->bottom - r->top : (int)s->d.h;
	if (s->lx < 0 || s->ly < 0 || s->lx + s->lw > (int)s->d.w || s->ly + s->lh > (int)s->d.h) return D3DERR_INVALIDCALL;
	s->lecture = drapeaux & 0x10;
	l->pas = pas;
	l->bits = s->ombre + (size_t)(s->ly / s->f->bloc) * pas + (size_t)(s->lx / s->f->bloc) * s->f->octets;
	return S_OK;
}
static WINAPI HR surf_UnlockRect(Surf9 *s) { if (!s->lecture) televerse9(s, s->lx, s->ly, s->lw, s->lh); return S_OK; }
static WINAPI HR surf_GetDesc(Surf9 *s, Desc9 *d) { *d = s->d; return S_OK; }
static WINAPI uint32_t surf_AddRef(Surf9 *s) { if (s->tex) { retient(s->tex); return s->tex->o.ref; } retient(s); return s->o.ref; }
static WINAPI uint32_t surf_Release(Surf9 *s) {
	if (s->tex) { uint32_t n = s->tex->o.ref - 1; lache(s->tex); return n; }
	uint32_t n = s->o.ref - 1;
	lache(s);
	return n;
}
static void surf_retient(Surf9 *s) { if (s) surf_AddRef(s); }
static void surf_lache(Surf9 *s) { if (s) surf_Release(s); }
static WINAPI HR surf_QueryInterface(Surf9 *s, const Guid *g, void **out) { *out = s; surf_AddRef(s); return S_OK; }
static WINAPI HR surf_GetContainer(Surf9 *s, const Guid *g, void **out) {
	if (!s->tex) { *out = NULL; return E_NOINTERFACE; }
	*out = s->tex; retient(s->tex);
	return S_OK;
}
static WINAPI int surf_GetType(Surf9 *s) { return 1; }

static void tex_fin(Com *o) {
	Tex *t = (Tex *)o;
	for (int f = 0; f < 6; f++) for (int i = 0; i < 15; i++) if (t->s[f][i]) { Surf9 *s = t->s[f][i]; free(s->ombre); free(s); lache(o->dev); }
	if (t->id) { entre(o->dev); G(glDeleteTextures)(1, &t->id); }
}
static HR texture9(Dev9 *d, unsigned w, unsigned h, unsigned niveaux, DWORD usage, uint32_t format, DWORD pool, bool cube, Tex **out) {
	const F9 *f = fmt9(format);
	if (!out) return D3DERR_INVALIDCALL;
	*out = NULL;
	bool prof = profondeur9(format);
	if ((!f && !prof) || !w || !h || w > 8192 || h > 8192) return D3DERR_INVALIDCALL;
	entre(d);
	Tex *t = objet(sizeof *t, cube ? vt_IDirect3DCubeTexture9 : vt_IDirect3DTexture9, cube ? 0xfff32f81 : 0x85c31227, d, tex_fin);
	unsigned n = 1, plus = w > h ? w : h;
	while (plus > 1) { plus >>= 1; n++; }
	if (usage & 0x400) niveaux = n; // AUTOGENMIPMAP
	t->niveaux = niveaux && niveaux < n ? niveaux : n;
	t->faces = cube ? 6 : 1; t->cube = cube; t->f = f;
	t->d = (Desc9){format, 1, usage, pool, 0, 0, w, h};
	G(glCreateTextures)(cube ? GL_TEXTURE_CUBE_MAP : GL_TEXTURE_2D, 1, &t->id);
	G(glTextureStorage2D)(t->id, t->niveaux, prof ? (format == 80 ? GL_DEPTH_COMPONENT16 : GL_DEPTH24_STENCIL8) : f->interne, w, h);
	if (f) canaux(t->id, f->echange);
	for (unsigned fc = 0; fc < t->faces; fc++) for (unsigned i = 0; i < t->niveaux; i++) {
		Surf9 *s = calloc(1, sizeof *s);
		s->o = (Com){.vt = (void *const *)vt_IDirect3DSurface9, .ref = 1, .dev = d, .iid = 0x0cfbaf3a};
		retient(d);
		s->d = t->d; s->d.w = cote9(w, i); s->d.h = cote9(h, i);
		s->f = f; s->tex = t; s->id = t->id; s->niveau = i; s->face = fc;
		t->s[fc][i] = s;
	}
	*out = t;
	return S_OK;
}
static WINAPI DWORD tex_GetLevelCount(Tex *t) { return t->niveaux; }
static WINAPI DWORD tex_SetLOD(Tex *t, DWORD l) { DWORD a = t->lod; t->lod = l; return a; }
static WINAPI DWORD tex_GetLOD(Tex *t) { return t->lod; }
static WINAPI int tex_GetType(Tex *t) { return t->cube ? 5 : 3; }
static WINAPI HR tex_SetAuto(Tex *t, DWORD f) { return S_OK; }
static WINAPI DWORD tex_GetAuto(Tex *t) { return 2; }
static WINAPI void tex_GenerateMips(Tex *t) { entre(t->o.dev); G(glGenerateTextureMipmap)(t->id); }
static Surf9 *niveau(Tex *t, unsigned face, unsigned i) { return face < t->faces && i < t->niveaux ? t->s[face][i] : NULL; }
static WINAPI HR tex_GetLevelDesc(Tex *t, unsigned i, Desc9 *d) { Surf9 *s = niveau(t, 0, i); if (!s) return D3DERR_INVALIDCALL; *d = s->d; return S_OK; }
static WINAPI HR tex_GetSurfaceLevel(Tex *t, unsigned i, Surf9 **out) { Surf9 *s = niveau(t, 0, i); if (!s) return D3DERR_INVALIDCALL; *out = s; retient(t); return S_OK; }
static WINAPI HR tex_LockRect(Tex *t, unsigned i, Lock9 *l, const WRect *r, DWORD f) { Surf9 *s = niveau(t, 0, i); return s ? surf_LockRect(s, l, r, f) : D3DERR_INVALIDCALL; }
static void apres_ecriture(Tex *t) { if (t->d.usage & 0x400) tex_GenerateMips(t); }
static WINAPI HR tex_UnlockRect(Tex *t, unsigned i) { Surf9 *s = niveau(t, 0, i); if (!s) return D3DERR_INVALIDCALL; surf_UnlockRect(s); if (!i) apres_ecriture(t); return S_OK; }
static WINAPI HR tex_AddDirtyRect(Tex *t, const WRect *r) { return S_OK; }
static WINAPI HR cube_GetCubeMapSurface(Tex *t, unsigned f, unsigned i, Surf9 **out) { Surf9 *s = niveau(t, f, i); if (!s) return D3DERR_INVALIDCALL; *out = s; retient(t); return S_OK; }
static WINAPI HR cube_LockRect(Tex *t, unsigned f, unsigned i, Lock9 *l, const WRect *r, DWORD dr) { Surf9 *s = niveau(t, f, i); return s ? surf_LockRect(s, l, r, dr) : D3DERR_INVALIDCALL; }
static WINAPI HR cube_UnlockRect(Tex *t, unsigned f, unsigned i) { Surf9 *s = niveau(t, f, i); if (!s) return D3DERR_INVALIDCALL; surf_UnlockRect(s); return S_OK; }

// --- tampons, declarations, shaders ------------------------------------------------------------------
static void buf_fin(Com *o) { Buf9 *b = (Buf9 *)o; entre(o->dev); G(glDeleteBuffers)(1, &b->id); free(b->ombre); }
static HR tampon9(Dev9 *d, unsigned n, DWORD usage, DWORD autre, DWORD pool, bool indices, Buf9 **out) {
	if (!out || !n || n > 1u << 28) return D3DERR_INVALIDCALL;
	entre(d);
	Buf9 *b = objet(sizeof *b, indices ? vt_IDirect3DIndexBuffer9 : vt_IDirect3DVertexBuffer9, indices ? 0x7c9dd65e : 0xb64bb1b5, d, buf_fin);
	b->taille = n; b->usage = usage; b->pool = pool; b->fvf = indices ? 0 : autre; b->format = indices ? autre : 100;
	b->ombre = calloc(1, n + 16);
	G(glCreateBuffers)(1, &b->id);
	G(glNamedBufferData)(b->id, n, NULL, usage & 0x200 ? GL_DYNAMIC_DRAW : GL_STATIC_DRAW);
	*out = b;
	return S_OK;
}
static WINAPI HR buf_Lock(Buf9 *b, unsigned off, unsigned n, void **p, DWORD f) {
	if (!p || off > b->taille) return D3DERR_INVALIDCALL;
	if (!n || n > b->taille - off) n = b->taille - off;
	b->lo = off; b->ln = f & 0x10 ? 0 : n; // READONLY
	b->jeter = f & 0x2000;                // DISCARD
	*p = b->ombre + off;
	return S_OK;
}
static WINAPI HR buf_Unlock(Buf9 *b) {
	if (!b->ln) return S_OK;
	entre(b->o.dev);
	if (b->jeter) G(glNamedBufferData)(b->id, b->taille, NULL, GL_DYNAMIC_DRAW);
	G(glNamedBufferSubData)(b->id, b->lo, b->ln, b->ombre + b->lo);
	b->ln = 0;
	return S_OK;
}
typedef struct { uint32_t format, type, usage, pool, taille, fvf; } BufDesc9;
static WINAPI HR vb_GetDesc(Buf9 *b, BufDesc9 *d) { *d = (BufDesc9){100, 6, b->usage, b->pool, b->taille, b->fvf}; return S_OK; }
static WINAPI HR ib_GetDesc(Buf9 *b, uint32_t *d) { d[0] = b->format; d[1] = 7; d[2] = b->usage; d[3] = b->pool; d[4] = b->taille; return S_OK; }

static const uint8_t taille_type[] = {4, 8, 12, 16, 4, 4, 4, 8, 4, 4, 8, 4, 8, 4, 4, 4, 8, 0};
static void decl_fvf(uint32_t fvf, Decl *d) {
	int n = 0;
	unsigned off = 0;
	#define EL(t, u, i) do { d->e[n++] = (Elem){0, off, t, 0, u, i}; off += taille_type[t]; } while (0)
	unsigned pos = fvf & 0x400e;
	if (pos == 0x4) EL(3, 9, 0);
	else if (pos == 0x4002) EL(3, 0, 0);
	else if (pos) {
		EL(2, 0, 0);
		if (pos >= 0x6) { int k = (pos - 4) / 2; if (fvf & 0x1000 || fvf & 0x8000) k--; if (k > 0) EL((k > 4 ? 4 : k) - 1, 1, 0); if (fvf & 0x1000) EL(5, 2, 0); else if (fvf & 0x8000) EL(4, 2, 0); }
	}
	if (fvf & 0x10) EL(2, 3, 0);
	if (fvf & 0x20) EL(0, 4, 0);
	if (fvf & 0x40) EL(4, 10, 0);
	if (fvf & 0x80) EL(4, 10, 1);
	int nt = fvf >> 8 & 15;
	for (int i = 0; i < nt && i < 8; i++) {
		static const uint8_t t[4] = {1, 2, 3, 0};
		EL(t[fvf >> (16 + 2 * i) & 3], 5, i);
	}
	d->n = n; d->fvf = fvf;
}
static WINAPI HR decl_GetDeclaration(Decl *d, Elem *e, unsigned *n) {
	if (e) { memcpy(e, d->e, d->n * sizeof *e); e[d->n] = (Elem){0xff, 0, 17, 0, 0, 0}; }
	*n = d->n + 1;
	return S_OK;
}
static WINAPI HR dev_CreateVertexDeclaration(Dev9 *d, const Elem *e, Decl **out) {
	if (!e || !out) return D3DERR_INVALIDCALL;
	Decl *v = objet(sizeof *v, vt_IDirect3DVertexDeclaration9, 0xdd13c59c, d, NULL);
	while (v->n < 64 && e[v->n].flux != 0xff) { v->e[v->n] = e[v->n]; v->n++; }
	*out = v;
	return S_OK;
}
static void sh9_fin(Com *o) {
	Sh9 *s = (Sh9 *)o;
	Dev9 *d = o->dev;
	entre(d);
	for (Lien **p = &d->liens; *p;) {
		if ((*p)->vs == s || (*p)->ps == s) { Lien *x = *p; *p = x->next; G(glDeleteProgram)(x->p); free(x); }
		else p = &(*p)->next;
	}
	G(glDeleteShader)(s->id);
	shader_libere(&s->s);
	free(s->code);
}
static HR shader9(Dev9 *d, const uint32_t *code, int type, Sh9 **out) {
	if (!code || !out) return D3DERR_INVALIDCALL;
	Sh9 *s = objet(sizeof *s, type ? vt_IDirect3DVertexShader9 : vt_IDirect3DPixelShader9, type ? 0xefc5557e : 0x6d3bdbdc, d, NULL);
	if (!sm_traduit(code, &s->s) || s->s.type != type) { lache(s); return D3DERR_INVALIDCALL; }
	unsigned n = 1;
	while (n < 65536 && code[n] != 0x0000ffff) n += (code[n] & 0xffff) == 0xfffe ? 1 + (code[n] >> 16 & 0x7fff) : 1;
	s->mots = n + 1;
	s->code = malloc(s->mots * 4);
	memcpy(s->code, code, s->mots * 4);
	entre(d);
	s->id = gl_compile(type ? GL_VERTEX_SHADER : GL_FRAGMENT_SHADER, s->s.glsl);
	s->o.fin = sh9_fin;
	*out = s;
	return S_OK;
}
static WINAPI HR dev_CreateVertexShader(Dev9 *d, const uint32_t *c, Sh9 **out) { return shader9(d, c, 1, out); }
static WINAPI HR dev_CreatePixelShader(Dev9 *d, const uint32_t *c, Sh9 **out) { return shader9(d, c, 0, out); }
static WINAPI HR sh_GetFunction(Sh9 *s, void *o, unsigned *n) { if (o) memcpy(o, s->code, s->mots * 4); *n = s->mots * 4; return S_OK; }

// --- pipeline fixe ---------------------------------------------------------------------------------
static const char *const fixe_commun =
	"#version 450 core\n"
	"layout(location = 0) in vec4 aPos; layout(location = 1) in vec4 aNormale; layout(location = 2) in vec4 aDiffuse; layout(location = 3) in vec4 aSpeculaire;\n"
	"layout(location = 4) in vec4 aTex0; layout(location = 5) in vec4 aTex1; layout(location = 6) in vec4 aTex2; layout(location = 7) in vec4 aTex3;\n"
	"layout(location = 8) in vec4 aTex4; layout(location = 9) in vec4 aTex5; layout(location = 10) in vec4 aTex6; layout(location = 11) in vec4 aTex7;\n"
	"layout(location = 0) out vec4 lv[16];\n"
	"uniform vec2 demi; uniform int tci[8]; uniform int ttf[8]; uniform mat4 mtex[8];\n"
	"uniform int brumeMode; uniform float brumeDebut, brumeFin, brumeDensite; uniform float taillePoint;\n"
	"vec4 jeu(int i) { switch (i & 7) { case 0: return aTex0; case 1: return aTex1; case 2: return aTex2; case 3: return aTex3; case 4: return aTex4; case 5: return aTex5; case 6: return aTex6; default: return aTex7; } }\n"
	"float brouillard(float z) { if (brumeMode == 3) return clamp((brumeFin - z) / max(brumeFin - brumeDebut, 1e-5), 0.0, 1.0);\n"
	" if (brumeMode == 1) return exp(-brumeDensite * z); if (brumeMode == 2) return exp(-pow(brumeDensite * z, 2.0)); return 1.0; }\n"
	"void coordonnees(vec3 ev, vec3 en) { for (int i = 0; i < 8; i++) {\n"
	" vec4 t = jeu(tci[i] & 7); int g = tci[i] >> 16;\n"
	" if (g == 1) t = vec4(en, 1.0); else if (g == 2) t = vec4(ev, 1.0); else if (g == 3) t = vec4(reflect(normalize(ev), en), 1.0);\n"
	" if (ttf[i] != 0) { int n = ttf[i] & 255; vec4 e = t; if (g == 0 && n <= 2) e = vec4(t.xy, 1.0, 0.0); e = mtex[i] * e;\n"
	"  if ((ttf[i] & 256) != 0) e.xy /= n == 4 ? e.w : n == 3 ? e.z : e.y; t = e; }\n"
	" lv[2 + i] = t; } }\n";
static const char *const fixe_3d =
	"uniform mat4 mvp, mv; uniform int eclaire, speculaireOn, normaliser, couleurSommet; uniform ivec4 sources; uniform vec4 ambianteGlobale;\n"
	"uniform vec4 matD, matA, matS, matE; uniform float matP; uniform int nlum;\n"
	"struct L { int type; vec4 d, s, a; vec3 pos, dir; vec3 att; float portee, falloff, ct, cp; }; uniform L lum[8];\n"
	"uniform int aDiffuseOn, aSpeculaireOn;\n"
	"vec4 source(int s, vec4 m) { if (couleurSommet != 0) { if (s == 1 && aDiffuseOn != 0) return aDiffuse; if (s == 2 && aSpeculaireOn != 0) return aSpeculaire; } return m; }\n"
	"void main() {\n"
	" vec4 p = vec4(aPos.xyz, 1.0); gl_Position = mvp * p; vec3 ev = (mv * p).xyz; vec3 en = mat3(mv) * aNormale.xyz; if (normaliser != 0 && dot(en, en) > 0.0) en = normalize(en);\n"
	" vec4 cd = aDiffuse, cs = aSpeculaire;\n"
	" if (eclaire != 0) {\n"
	"  vec4 md = source(sources.x, matD), ma = source(sources.z, matA), ms = source(sources.y, matS), me = source(sources.w, matE);\n"
	"  vec3 d = vec3(0.0), a = ambianteGlobale.rgb, s = vec3(0.0);\n"
	"  for (int i = 0; i < nlum; i++) { vec3 l; float f = 1.0;\n"
	"   if (lum[i].type == 3) l = -normalize(lum[i].dir);\n"
	"   else { vec3 v = lum[i].pos - ev; float r = length(v); if (r > lum[i].portee) continue; l = v / max(r, 1e-6);\n"
	"    f = 1.0 / max(dot(lum[i].att, vec3(1.0, r, r * r)), 1e-6);\n"
	"    if (lum[i].type == 2) { float c = dot(-l, normalize(lum[i].dir)); if (c <= lum[i].cp) f = 0.0; else if (c < lum[i].ct) f *= pow((c - lum[i].cp) / (lum[i].ct - lum[i].cp), lum[i].falloff); } }\n"
	"   float nl = max(dot(en, l), 0.0); a += lum[i].a.rgb * f; d += lum[i].d.rgb * nl * f;\n"
	"   if (speculaireOn != 0 && nl > 0.0) { vec3 h = normalize(l - normalize(ev)); s += lum[i].s.rgb * pow(max(dot(en, h), 0.0), matP) * f; } }\n"
	"  cd = vec4(clamp(me.rgb + ma.rgb * a + md.rgb * d, 0.0, 1.0), md.a); cs = vec4(clamp(ms.rgb * s, 0.0, 1.0), ms.a); }\n"
	" for (int i = 0; i < 16; i++) lv[i] = vec4(0.0);\n"
	" lv[0] = cd; lv[1] = cs; coordonnees(ev, en);\n"
	" lv[10] = vec4(brumeMode != 0 ? brouillard(abs(ev.z)) : cs.a);\n"
	" gl_Position.x += demi.x * gl_Position.w; gl_Position.y -= demi.y * gl_Position.w; gl_PointSize = taillePoint;\n}\n";
static const char *const fixe_rhw = // sommets deja transformes : coordonnees en pixels
	"uniform vec4 vue;\n"
	"void main() {\n"
	" float w = aPos.w != 0.0 ? 1.0 / aPos.w : 1.0;\n"
	" vec3 n = vec3((aPos.x + 0.49609375 - vue.x) / vue.z * 2.0 - 1.0, 1.0 - (aPos.y + 0.49609375 - vue.y) / vue.w * 2.0, aPos.z);\n"
	" gl_Position = vec4(n * w, w);\n"
	" for (int i = 0; i < 16; i++) lv[i] = vec4(0.0);\n"
	" lv[0] = aDiffuse; lv[1] = aSpeculaire; coordonnees(vec3(0.0), vec3(0.0)); lv[10] = vec4(aSpeculaire.a); gl_PointSize = taillePoint;\n}\n";
static GLuint fixe_sommet(Dev9 *d, bool rhw) {
	GLuint *o = rhw ? &d->fixe_vsrhw : &d->fixe_vs;
	if (!*o) {
		Texte t = {0};
		texte(&t, "%s%s", fixe_commun, rhw ? fixe_rhw : fixe_3d);
		*o = gl_compile(GL_VERTEX_SHADER, t.p);
		free(t.p);
	}
	return *o;
}
static void argument(char *o, size_t n, unsigned a, int etage, bool texturee, const char *canal) {
	const char *v;
	char tex[24];
	switch (a & 15) {
	case 0: v = "lv[0]"; break;
	case 1: v = etage ? "cur" : "lv[0]"; break;
	case 2: snprintf(tex, sizeof tex, "t%d", etage); v = texturee ? tex : "vec4(1.0)"; break;
	case 3: v = "facteur"; break;
	case 4: v = "lv[1]"; break;
	case 5: v = "tmp"; break;
	case 6: snprintf(tex, sizeof tex, "cst[%d]", etage); v = tex; break;
	default: v = "vec4(0.0)";
	}
	snprintf(o, n, "%s(%s)%s%s.%s", a & 0x10 ? "(vec4(1.0) - " : "", v, a & 0x10 ? ")" : "", a & 0x20 ? ".aaaa" : "", canal);
}
static void operation9(Texte *t, unsigned op, unsigned a1, unsigned a2, unsigned a0, int e, bool texturee, const char *canal, const char *dest) {
	char x[80], y[80], z[80], dif[40], cur[40], tx[40], fac[40];
	argument(x, sizeof x, a1, e, texturee, canal);
	argument(y, sizeof y, a2, e, texturee, canal);
	argument(z, sizeof z, a0, e, texturee, canal);
	argument(dif, sizeof dif, 0x20, e, texturee, "a");
	argument(cur, sizeof cur, 0x21, e, texturee, "a");
	argument(tx, sizeof tx, 0x22, e, texturee, "a");
	argument(fac, sizeof fac, 0x23, e, texturee, "a");
	char r[600];
	switch (op) {
	case 2: snprintf(r, sizeof r, "%s", x); break;
	case 3: snprintf(r, sizeof r, "%s", y); break;
	case 4: snprintf(r, sizeof r, "%s * %s", x, y); break;
	case 5: snprintf(r, sizeof r, "%s * %s * 2.0", x, y); break;
	case 6: snprintf(r, sizeof r, "%s * %s * 4.0", x, y); break;
	case 7: snprintf(r, sizeof r, "%s + %s", x, y); break;
	case 8: snprintf(r, sizeof r, "%s + %s - 0.5", x, y); break;
	case 9: snprintf(r, sizeof r, "(%s + %s - 0.5) * 2.0", x, y); break;
	case 10: snprintf(r, sizeof r, "%s - %s", x, y); break;
	case 11: snprintf(r, sizeof r, "%s + %s - %s * %s", x, y, x, y); break;
	case 12: snprintf(r, sizeof r, "mix(%s, %s, %s.x)", y, x, dif); break;
	case 13: snprintf(r, sizeof r, "mix(%s, %s, %s.x)", y, x, tx); break;
	case 14: snprintf(r, sizeof r, "mix(%s, %s, %s.x)", y, x, fac); break;
	case 15: snprintf(r, sizeof r, "%s + %s * (1.0 - %s.x)", x, y, tx); break;
	case 16: snprintf(r, sizeof r, "mix(%s, %s, %s.x)", y, x, cur); break;
	case 18: case 19: case 20: case 21: {
		char xa[80];
		argument(xa, sizeof xa, a1 | 0x20, e, texturee, "a");
		if (op == 18) snprintf(r, sizeof r, "%s + %s.x * %s", x, xa, y);
		else if (op == 19) snprintf(r, sizeof r, "%s * %s + %s.x", x, y, xa);
		else if (op == 20) snprintf(r, sizeof r, "(1.0 - %s.x) * %s + %s", xa, y, x);
		else snprintf(r, sizeof r, "(1.0 - %s) * %s + %s.x", x, y, xa);
		break; }
	case 24: {
		char xc[80], yc[80];
		argument(xc, sizeof xc, a1, e, texturee, "rgb");
		argument(yc, sizeof yc, a2, e, texturee, "rgb");
		snprintf(r, sizeof r, "vec4(clamp(dot(%s - 0.5, %s - 0.5) * 4.0, 0.0, 1.0)).%s", xc, yc, canal);
		break; }
	case 25: snprintf(r, sizeof r, "%s + %s * %s", z, x, y); break;
	case 26: snprintf(r, sizeof r, "mix(%s, %s, %s)", y, x, z); break;
	default: snprintf(r, sizeof r, "%s", x);
	}
	// argument « texture » sans texture liee : l'etage laisse passer la valeur courante, comme les pilotes Windows
	if (!texturee && ((op != 3 && (a1 & 15) == 2) || (op != 2 && (a2 & 15) == 2))) snprintf(r, sizeof r, "cur.%s", canal);
	texte(t, " %s.%s = clamp(%s, 0.0, 1.0);\n", dest, canal, r);
}
static GLuint fixe_pixel(Dev9 *d) {
	Etat9 *e = &d->e;
	uint64_t cle[8] = {0};
	int n = 0;
	for (; n < 8 && e->tss[n][1] > 1; n++) {
		const uint32_t *s = e->tss[n];
		cle[n] = (uint64_t)(s[1] & 31) | (s[2] & 63) << 5 | (s[3] & 63) << 11 | (uint64_t)(s[26] & 63) << 17 | (uint64_t)(s[4] & 31) << 23 | (uint64_t)(s[5] & 63) << 28 |
			(uint64_t)(s[6] & 63) << 34 | (uint64_t)(s[27] & 63) << 40 | (uint64_t)(s[28] == 5) << 46 | (uint64_t)(e->tex[n] != NULL) << 47 |
			(uint64_t)(e->tex[n] && e->tex[n]->cube) << 48 | (uint64_t)((s[24] & 256) != 0) << 49 | 1ull << 63;
	}
	for (Fixe *f = d->fixes; f; f = f->next) if (!memcmp(f->cle, cle, sizeof cle)) return f->id;
	Texte t = {0};
	texte(&t, "#version 450 core\nlayout(location = 0) in vec4 lv[16];\nlayout(location = 0) out vec4 cible[4];\n"
		"uniform int testAlpha; uniform float refAlpha; uniform int brume; uniform vec3 couleurBrume; uniform int speculaireOn; uniform vec4 facteur, cst[8];\n");
	for (int i = 0; i < n; i++) if (e->tex[i]) texte(&t, "layout(binding = %d) uniform %s s%d;\n", i, e->tex[i]->cube ? "samplerCube" : "sampler2D", i);
	texte(&t, "void main() {\n vec4 cur = lv[0], tmp = vec4(0.0), res;\n");
	for (int i = 0; i < n; i++) {
		const uint32_t *s = e->tss[i];
		bool tx = e->tex[i] != NULL;
		if (tx) {
			if (e->tex[i]->cube) texte(&t, " vec4 t%d = texture(s%d, lv[%d].xyz);\n", i, i, 2 + i);
			else texte(&t, " vec4 t%d = texture(s%d, lv[%d].xy);\n", i, i, 2 + i);
		}
		const char *dest = s[28] == 5 ? "tmp" : "cur";
		texte(&t, " res = %s;\n", dest);
		operation9(&t, s[1], s[2], s[3], s[26], i, tx, "rgb", "res");
		if (s[1] == 24) texte(&t, " res.a = res.r;\n");
		else if (s[4] > 1) operation9(&t, s[4], s[5], s[6], s[27], i, tx, "a", "res");
		else texte(&t, " res.a = cur.a;\n");
		texte(&t, " %s = res;\n", dest);
	}
	texte(&t, " cible[0] = cur;\n if (speculaireOn != 0) cible[0].rgb += lv[1].rgb;\n %s\n}\n", SM_FIN_PIXEL);
	Fixe *f = calloc(1, sizeof *f);
	memcpy(f->cle, cle, sizeof cle);
	f->id = gl_compile(GL_FRAGMENT_SHADER, t.p);
	free(t.p);
	f->next = d->fixes; d->fixes = f;
	return f->id;
}

// --- mise en place avant de dessiner -----------------------------------------------------------------
static float flot(uint32_t v) { float f; memcpy(&f, &v, 4); return f; }
static void couleur(uint32_t c, float *o) { o[0] = (c >> 16 & 255) / 255.f; o[1] = (c >> 8 & 255) / 255.f; o[2] = (c & 255) / 255.f; o[3] = (c >> 24) / 255.f; }
static void produit(const float *a, const float *b, float *o) { // matrices D3D (vecteur ligne) : a puis b
	for (int i = 0; i < 4; i++) for (int j = 0; j < 4; j++) { float s = 0; for (int k = 0; k < 4; k++) s += a[i * 4 + k] * b[k * 4 + j]; o[i * 4 + j] = s; }
}
static void vecteur_vue(const float *v, const float *m, float w, float *o) {
	for (int j = 0; j < 3; j++) o[j] = v[0] * m[j] + v[1] * m[4 + j] + v[2] * m[8 + j] + w * m[12 + j];
}
static GLint u(GLuint p, const char *n) { return G(glGetUniformLocation)(p, n); }
#define U1i(n, v) G(glProgramUniform1i)(p, u(p, n), v)
#define U1f(n, v) G(glProgramUniform1f)(p, u(p, n), v)
#define U4fv(n, c, v) G(glProgramUniform4fv)(p, u(p, n), c, v)
static void uniformes_fixes(Dev9 *d, GLuint p, bool rhw, const Decl *decl) {
	Etat9 *e = &d->e;
	int tci[8], ttf[8];
	float mtex[8][16];
	for (int i = 0; i < 8; i++) { tci[i] = e->tss[i][11]; ttf[i] = e->tss[i][24]; memcpy(mtex[i], e->transfo[2 + i], 64); }
	G(glProgramUniform1iv)(p, u(p, "tci[0]"), 8, tci);
	G(glProgramUniform1iv)(p, u(p, "ttf[0]"), 8, ttf);
	G(glProgramUniformMatrix4fv)(p, u(p, "mtex[0]"), 8, 0, mtex[0]);
	bool brume = e->rs[28];
	U1i("brumeMode", brume && !rhw ? (e->rs[35] ? e->rs[35] : e->rs[140]) : 0);
	U1f("brumeDebut", flot(e->rs[36])); U1f("brumeFin", flot(e->rs[37])); U1f("brumeDensite", flot(e->rs[38]));
	U1f("taillePoint", flot(e->rs[154]));
	if (rhw) { float v[4] = {e->vp.x, e->vp.y, e->vp.w, e->vp.h}; U4fv("vue", 1, v); return; }
	float wv[16], wvp[16];
	produit(e->transfo[10], e->transfo[0], wv);
	produit(wv, e->transfo[1], wvp);
	G(glProgramUniformMatrix4fv)(p, u(p, "mvp"), 1, 0, wvp);
	G(glProgramUniformMatrix4fv)(p, u(p, "mv"), 1, 0, wv);
	bool diffuse = false, spec = false;
	for (int i = 0; decl && i < decl->n; i++) if (decl->e[i].usage == 10) { if (decl->e[i].indice) spec = true; else diffuse = true; }
	U1i("aDiffuseOn", diffuse); U1i("aSpeculaireOn", spec);
	U1i("eclaire", e->rs[137]); U1i("normaliser", e->rs[143]); U1i("couleurSommet", e->rs[141]);
	G(glProgramUniform4i)(p, u(p, "sources"), e->rs[145], e->rs[146], e->rs[147], e->rs[148]);
	float amb[4];
	couleur(e->rs[139], amb);
	U4fv("ambianteGlobale", 1, amb);
	U4fv("matD", 1, e->mat.diffuse); U4fv("matA", 1, e->mat.ambient); U4fv("matS", 1, e->mat.specular); U4fv("matE", 1, e->mat.emissive);
	U1f("matP", e->mat.puissance > 0 ? e->mat.puissance : 1);
	int n = 0;
	if (e->rs[137]) for (int i = 0; i < 8; i++) {
		if (!e->allumee[i]) continue;
		const Lumiere *l = &e->lum[i];
		char nom[32];
		float pos[3], dir[3];
		vecteur_vue(l->pos, e->transfo[0], 1, pos);
		vecteur_vue(l->dir, e->transfo[0], 0, dir);
		#define LU(champ) (snprintf(nom, sizeof nom, "lum[%d]." champ, n), u(p, nom))
		G(glProgramUniform1i)(p, LU("type"), l->type);
		G(glProgramUniform4fv)(p, LU("d"), 1, l->diffuse);
		G(glProgramUniform4fv)(p, LU("s"), 1, l->specular);
		G(glProgramUniform4fv)(p, LU("a"), 1, l->ambient);
		G(glProgramUniform3fv)(p, LU("pos"), 1, pos);
		G(glProgramUniform3fv)(p, LU("dir"), 1, dir);
		G(glProgramUniform3fv)(p, LU("att"), 1, l->att);
		G(glProgramUniform1f)(p, LU("portee"), l->portee);
		G(glProgramUniform1f)(p, LU("falloff"), l->falloff);
		G(glProgramUniform1f)(p, LU("ct"), __builtin_cosf(l->theta / 2));
		G(glProgramUniform1f)(p, LU("cp"), __builtin_cosf(l->phi / 2));
		n++;
	}
	U1i("nlum", n);
}
static void attache9(GLuint fbo, GLenum point, Surf9 *s) {
	if (!s || !s->id) { G(glNamedFramebufferTexture)(fbo, point, 0, 0); return; }
	if (s->tex && s->tex->cube) G(glNamedFramebufferTextureLayer)(fbo, point, s->id, s->niveau, s->face);
	else G(glNamedFramebufferTexture)(fbo, point, s->id, s->niveau);
}
static void cible9(Dev9 *d) {
	if (!d->fbo) G(glCreateFramebuffers)(1, &d->fbo);
	GLenum b[4];
	for (int i = 0; i < 4; i++) { attache9(d->fbo, GL_COLOR_ATTACHMENT0 + i, d->rt[i]); b[i] = d->rt[i] ? GL_COLOR_ATTACHMENT0 + i : GL_NONE; }
	G(glNamedFramebufferDrawBuffers)(d->fbo, 4, b);
	G(glNamedFramebufferTexture)(d->fbo, GL_DEPTH_STENCIL_ATTACHMENT, 0, 0);
	if (d->z) attache9(d->fbo, d->z->d.format == 80 || d->z->d.format == 77 ? GL_DEPTH_ATTACHMENT : GL_DEPTH_STENCIL_ATTACHMENT, d->z);
	G(glBindFramebuffer)(GL_DRAW_FRAMEBUFFER, d->fbo);
}
static const GLenum melanges[] = {0, GL_ZERO, GL_ONE, GL_SRC_COLOR, GL_ONE_MINUS_SRC_COLOR, GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_DST_ALPHA, GL_ONE_MINUS_DST_ALPHA,
	GL_DST_COLOR, GL_ONE_MINUS_DST_COLOR, GL_SRC_ALPHA_SATURATE, GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_CONSTANT_COLOR, GL_ONE_MINUS_CONSTANT_COLOR};
static GLenum melange9(uint32_t v) { return v == 1 ? GL_ZERO : v < 16 ? melanges[v] : GL_ONE; }
static void etats9(Dev9 *d) {
	Etat9 *e = &d->e;
	const uint32_t *r = e->rs;
	uint32_t cull = r[22];
	if (cull == 1) G(glDisable)(GL_CULL_FACE);
	else { G(glEnable)(GL_CULL_FACE); G(glCullFace)(GL_BACK); G(glFrontFace)(cull == 3 ? GL_CW : GL_CCW); }
	G(glPolygonMode)(GL_FRONT_AND_BACK, r[8] == 2 ? GL_LINE : r[8] == 1 ? GL_POINT : GL_FILL);
	if (r[174]) { G(glEnable)(GL_SCISSOR_TEST); G(glScissor)(e->ciseau[0], e->ciseau[1], imax(0, e->ciseau[2] - e->ciseau[0]), imax(0, e->ciseau[3] - e->ciseau[1])); }
	else G(glDisable)(GL_SCISSOR_TEST);
	G(glViewport)(e->vp.x, e->vp.y, e->vp.w, e->vp.h);
	G(glDepthRange)(e->vp.zn, e->vp.zf);
	if (r[7] && d->z) { G(glEnable)(GL_DEPTH_TEST); G(glDepthFunc)(0x200 + (r[23] - 1) % 8); } else G(glDisable)(GL_DEPTH_TEST);
	G(glDepthMask)(r[14] != 0);
	if (r[175] || r[195]) { G(glEnable)(GL_POLYGON_OFFSET_FILL); G(glPolygonOffset)(flot(r[175]), flot(r[195]) * 16777216.f); } else G(glDisable)(GL_POLYGON_OFFSET_FILL);
	if (r[52] && d->z) {
		static const GLenum op[] = {GL_KEEP, GL_KEEP, GL_ZERO, GL_REPLACE, GL_INCR, GL_DECR, GL_INVERT, GL_INCR_WRAP, GL_DECR_WRAP};
		G(glEnable)(GL_STENCIL_TEST);
		G(glStencilFunc)(0x200 + (r[56] - 1) % 8, r[57], r[58]);
		G(glStencilOp)(op[r[53] % 9], op[r[54] % 9], op[r[55] % 9]);
		G(glStencilMask)(r[59]);
	} else G(glDisable)(GL_STENCIL_TEST);
	static const GLenum ops[] = {GL_FUNC_ADD, GL_FUNC_ADD, GL_FUNC_SUBTRACT, GL_FUNC_REVERSE_SUBTRACT, GL_MIN, GL_MAX};
	if (r[27]) {
		G(glEnable)(GL_BLEND);
		GLenum s = melange9(r[19]), t = melange9(r[20]), sa = s, ta = t, op = ops[r[171] % 6], opa = op;
		if (r[19] == 13) t = sa = ta = GL_SRC_ALPHA; // BOTHINVSRCALPHA
		if (r[206]) { sa = melange9(r[207]); ta = melange9(r[208]); opa = ops[r[209] % 6]; }
		G(glBlendFuncSeparate)(s, t, sa, ta);
		G(glBlendEquationSeparate)(op, opa);
		float c[4];
		couleur(r[193], c);
		G(glBlendColor)(c[0], c[1], c[2], c[3]);
	} else G(glDisable)(GL_BLEND);
	for (int i = 0; i < 4; i++) { uint32_t m = r[i ? 189 + i : 168]; G(glColorMaski)(i, m & 1, m >> 1 & 1, m >> 2 & 1, m >> 3 & 1); }
	if (r[194]) G(glEnable)(GL_FRAMEBUFFER_SRGB); else G(glDisable)(GL_FRAMEBUFFER_SRGB);
}
static GLuint echantillonneur[21];
static GLint adresse9(uint32_t a) { static const GLint m[] = {GL_REPEAT, GL_REPEAT, GL_MIRRORED_REPEAT, GL_CLAMP_TO_EDGE, GL_CLAMP_TO_BORDER, GL_MIRROR_CLAMP_TO_EDGE}; return m[a < 6 ? a : 0]; }
static void texture_liee(Dev9 *d, int unite, int i) {
	Etat9 *e = &d->e;
	Tex *t = e->tex[i];
	G(glBindTextureUnit)(unite, t ? t->id : 0);
	if (!t) return;
	if (!echantillonneur[i]) G(glCreateSamplers)(1, &echantillonneur[i]);
	GLuint s = echantillonneur[i];
	const uint32_t *v = e->ss[i];
	G(glSamplerParameteri)(s, GL_TEXTURE_WRAP_S, adresse9(v[1]));
	G(glSamplerParameteri)(s, GL_TEXTURE_WRAP_T, adresse9(v[2]));
	G(glSamplerParameteri)(s, GL_TEXTURE_WRAP_R, adresse9(v[3]));
	float bord[4];
	couleur(v[4], bord);
	G(glSamplerParameterfv)(s, GL_TEXTURE_BORDER_COLOR, bord);
	bool lin = v[6] >= 2;
	G(glSamplerParameteri)(s, GL_TEXTURE_MAG_FILTER, v[5] >= 2 ? GL_LINEAR : GL_NEAREST);
	G(glSamplerParameteri)(s, GL_TEXTURE_MIN_FILTER, !v[7] || t->niveaux < 2 ? (lin ? GL_LINEAR : GL_NEAREST) :
		v[7] >= 2 ? (lin ? GL_LINEAR_MIPMAP_LINEAR : GL_NEAREST_MIPMAP_LINEAR) : (lin ? GL_LINEAR_MIPMAP_NEAREST : GL_NEAREST_MIPMAP_NEAREST));
	G(glSamplerParameterf)(s, GL_TEXTURE_LOD_BIAS, flot(v[8]));
	G(glSamplerParameterf)(s, GL_TEXTURE_MAX_ANISOTROPY, v[6] == 3 && v[10] > 1 ? (v[10] > 16 ? 16 : v[10]) : 1);
	G(glBindSampler)(unite, s);
}
static void attributs(Dev9 *d, const Decl *decl, const Sh9 *vs, const uint8_t *up, unsigned up_pas, unsigned premier_sommet) {
	Etat9 *e = &d->e;
	uint32_t actifs = 0;
	for (int i = 0; i < decl->n; i++) {
		const Elem *a = &decl->e[i];
		int loc = sm_attribut(a->usage, a->indice);
		if (loc < 0 || actifs >> loc & 1 || a->type > 16) continue;
		static const struct { uint8_t n, norm; uint16_t t; } types[] = {{1, 0, 0x1406}, {2, 0, 0x1406}, {3, 0, 0x1406}, {4, 0, 0x1406}, {0, 1, 0x1401}, {4, 0, 0x1401},
			{2, 0, 0x1402}, {4, 0, 0x1402}, {4, 1, 0x1401}, {2, 1, 0x1402}, {4, 1, 0x1402}, {2, 1, 0x1403}, {4, 1, 0x1403}, {3, 0, 0x8368}, {3, 1, 0x8D9F}, {2, 0, 0x140B}, {4, 0, 0x140B}};
		int n = types[a->type].n, flux = up ? 0 : a->flux & 15;
		if (a->flux && up) continue;
		if (a->type == 4) n = GL_BGRA; // D3DCOLOR : BGRA en memoire
		if (a->type == 13 || a->type == 14) n = 4;
		if (!up && !e->flux[flux].b) continue;
		G(glVertexAttribFormat)(loc, n, types[a->type].t, types[a->type].norm, a->offset);
		G(glVertexAttribBinding)(loc, flux);
		if (up) G(glBindVertexBuffer)(flux, d->up_v, 0, up_pas);
		else {
			G(glBindVertexBuffer)(flux, e->flux[flux].b->id, e->flux[flux].off, e->flux[flux].pas);
			G(glVertexBindingDivisor)(flux, e->flux[flux].freq >> 30 == 2 ? (e->flux[flux].freq & 0x3fffffff) : 0);
		}
		G(glEnableVertexAttribArray)(loc);
		actifs |= 1u << loc;
	}
	// attributs absents : valeurs de D3D9
	for (int a = 0; a < 16; a++) {
		if (actifs >> a & 1) continue;
		G(glDisableVertexAttribArray)(a);
		if (a == 2) G(glVertexAttrib4f)(a, 1, 1, 1, 1); else G(glVertexAttrib4f)(a, 0, 0, 0, a == 1 || a == 3 ? 0 : 1);
	}
}
static bool prepare9(Dev9 *d, const uint8_t *up, unsigned up_pas) {
	Etat9 *e = &d->e;
	entre(d);
	Decl fvf, *decl = e->decl;
	if (!decl) { if (!e->fvf) return false; decl_fvf(e->fvf, &fvf); decl = &fvf; }
	bool rhw = false;
	for (int i = 0; i < decl->n; i++) if (decl->e[i].usage == 9) rhw = true;
	Sh9 *vs = rhw ? NULL : e->vs, *ps = e->ps;
	cible9(d);
	etats9(d);
	GLuint sv = vs ? vs->id : fixe_sommet(d, rhw), sp = ps ? ps->id : fixe_pixel(d);
	Lien *l = d->liens;
	while (l && !(l->vs == (vs ? (void *)vs : (void *)(uintptr_t)sv) && l->ps == (ps ? (void *)ps : (void *)(uintptr_t)sp))) l = l->next;
	if (!l) {
		l = calloc(1, sizeof *l);
		l->vs = vs ? (void *)vs : (void *)(uintptr_t)sv; l->ps = ps ? (void *)ps : (void *)(uintptr_t)sp;
		l->p = gl_lie(sv, sp);
		l->next = d->liens; d->liens = l;
	}
	GLuint p = l->p;
	G(glUseProgram)(p);
	float demi[2] = {(127.f / 128) / imax(e->vp.w, 1), (127.f / 128) / imax(e->vp.h, 1)}; // centres de pixel D3D9, un rien en deca pour la regle haut-gauche
	if (!rhw) G(glProgramUniform2fv)(p, u(p, "demi"), 1, demi);
	if (!vs) uniformes_fixes(d, p, rhw, decl);
	else {
		if (d->cv_sale) { G(glNamedBufferSubData)(d->ubo_vs, 0, sizeof e->vsc, e->vsc); d->cv_sale = false; }
		G(glBindBufferBase)(GL_UNIFORM_BUFFER, 0, d->ubo_vs);
		G(glProgramUniform4iv)(p, u(p, "vic[0]"), 16, e->vsi[0]);
		G(glProgramUniform1iv)(p, u(p, "vbc[0]"), 16, e->vsb);
		for (int i = 0; i < vs->s.npaire; i++) texture_liee(d, 16 + vs->s.paire[i].t, 17 + (vs->s.paire[i].t & 3));
	}
	// test alpha, brouillard, speculaire : communs aux deux sortes de pixels
	U1i("testAlpha", e->rs[15] ? e->rs[25] : 0);
	U1f("refAlpha", (e->rs[24] & 255) / 255.f);
	U1i("brume", e->rs[28] != 0 && !(ps && ps->code[0] >= 0xffff0300));
	float cb[4];
	couleur(e->rs[34], cb);
	G(glProgramUniform3fv)(p, u(p, "couleurBrume"), 1, cb);
	if (ps) {
		if (d->cp_sale) { G(glNamedBufferSubData)(d->ubo_ps, 0, sizeof e->psc, e->psc); d->cp_sale = false; }
		G(glBindBufferBase)(GL_UNIFORM_BUFFER, 14, d->ubo_ps);
		if (ps->code[0] >= 0xffff0200) {
			G(glProgramUniform4iv)(p, u(p, "pic[0]"), 16, e->psi[0]);
			G(glProgramUniform1iv)(p, u(p, "pbc[0]"), 16, e->psb);
		}
		for (int i = 0; i < ps->s.npaire; i++) texture_liee(d, ps->s.paire[i].t, ps->s.paire[i].t);
	} else {
		float fac[4], cst[8][4];
		couleur(e->rs[60], fac);
		for (int i = 0; i < 8; i++) couleur(e->tss[i][32], cst[i]);
		U4fv("facteur", 1, fac);
		U4fv("cst[0]", 8, cst[0]);
		U1i("speculaireOn", e->rs[29] != 0);
		for (int i = 0; i < 8 && e->tss[i][1] > 1; i++) texture_liee(d, i, i);
	}
	if (!d->vao) G(glCreateVertexArrays)(1, &d->vao);
	G(glBindVertexArray)(d->vao);
	attributs(d, decl, vs, up, up_pas, 0);
	return true;
}
static const GLenum prim[] = {0, GL_POINTS, GL_LINES, GL_LINE_STRIP, GL_TRIANGLES, GL_TRIANGLE_STRIP, GL_TRIANGLE_FAN};
static unsigned sommets(unsigned t, unsigned n) { return t == 1 ? n : t == 2 ? n * 2 : t == 3 ? n + 1 : t == 4 ? n * 3 : n + 2; }
static unsigned instances(const Etat9 *e) { return e->flux[0].freq >> 30 == 1 ? imax(1, e->flux[0].freq & 0x3fffffff) : 1; }
static WINAPI HR dev_DrawPrimitive(Dev9 *d, unsigned t, unsigned debut, unsigned n) {
	if (t < 1 || t > 6 || !n) return D3DERR_INVALIDCALL;
	if (prepare9(d, NULL, 0)) G(glDrawArrays)(prim[t], debut, sommets(t, n));
	return S_OK;
}
static WINAPI HR dev_DrawIndexedPrimitive(Dev9 *d, unsigned t, int base, unsigned min, unsigned nv, unsigned debut, unsigned n) {
	Buf9 *ib = d->e.indices;
	if (t < 1 || t > 6 || !n || !ib) return D3DERR_INVALIDCALL;
	if (!prepare9(d, NULL, 0)) return S_OK;
	bool court = ib->format != 102;
	G(glBindBuffer)(GL_ELEMENT_ARRAY_BUFFER, ib->id);
	G(glDrawElementsInstancedBaseVertex)(prim[t], sommets(t, n), court ? GL_UNSIGNED_SHORT : GL_UNSIGNED_INT, (void *)(uintptr_t)(debut * (court ? 2 : 4)), instances(&d->e), base);
	return S_OK;
}
static WINAPI HR dev_DrawPrimitiveUP(Dev9 *d, unsigned t, unsigned n, const void *data, unsigned pas) {
	if (t < 1 || t > 6 || !n || !data || !pas || n > 1u << 22) return D3DERR_INVALIDCALL;
	entre(d);
	unsigned nv = sommets(t, n);
	G(glNamedBufferData)(d->up_v, (GLsizeiptr)nv * pas, data, GL_STREAM_DRAW);
	if (prepare9(d, data, pas)) G(glDrawArrays)(prim[t], 0, nv);
	d->e.flux[0].b = NULL;
	return S_OK;
}
static WINAPI HR dev_DrawIndexedPrimitiveUP(Dev9 *d, unsigned t, unsigned min, unsigned nv, unsigned n, const void *idx, uint32_t fi, const void *data, unsigned pas) {
	if (t < 1 || t > 6 || !n || !data || !idx || !pas || n > 1u << 22 || nv > 1u << 22) return D3DERR_INVALIDCALL;
	entre(d);
	bool court = fi != 102;
	G(glNamedBufferData)(d->up_v, (GLsizeiptr)(min + nv) * pas, data, GL_STREAM_DRAW);
	G(glNamedBufferData)(d->up_i, (GLsizeiptr)sommets(t, n) * (court ? 2 : 4), idx, GL_STREAM_DRAW);
	if (prepare9(d, data, pas)) {
		G(glBindBuffer)(GL_ELEMENT_ARRAY_BUFFER, d->up_i);
		G(glDrawElements)(prim[t], sommets(t, n), court ? GL_UNSIGNED_SHORT : GL_UNSIGNED_INT, NULL);
	}
	d->e.flux[0].b = NULL;
	d->e.indices = NULL;
	return S_OK;
}
static WINAPI HR dev_Clear(Dev9 *d, DWORD nr, const WRect *r, DWORD quoi, uint32_t col, float z, DWORD s) {
	entre(d);
	cible9(d);
	const Etat9 *e = &d->e;
	// D3D9 efface le rectangle de la vue
	G(glEnable)(GL_SCISSOR_TEST);
	float c[4];
	couleur(col, c);
	if (e->rs[194]) G(glEnable)(GL_FRAMEBUFFER_SRGB); else G(glDisable)(GL_FRAMEBUFFER_SRGB);
	for (unsigned i = 0; i < (nr && r ? nr : 1); i++) {
		int x0 = e->vp.x, y0 = e->vp.y, x1 = x0 + e->vp.w, y1 = y0 + e->vp.h;
		if (nr && r) { x0 = imax(x0, r[i].left); y0 = imax(y0, r[i].top); x1 = imin(x1, r[i].right); y1 = imin(y1, r[i].bottom); }
		if (e->rs[174]) { x0 = imax(x0, e->ciseau[0]); y0 = imax(y0, e->ciseau[1]); x1 = imin(x1, e->ciseau[2]); y1 = imin(y1, e->ciseau[3]); }
		G(glScissor)(x0, y0, imax(0, x1 - x0), imax(0, y1 - y0));
		if (quoi & 1) for (int k = 0; k < 4; k++) if (d->rt[k]) { G(glColorMaski)(k, 1, 1, 1, 1); G(glClearBufferfv)(GL_COLOR, k, c); }
		if (quoi & 2 && d->z) { G(glDepthMask)(1); G(glClearBufferfv)(GL_DEPTH, 0, &z); }
		if (quoi & 4 && d->z) { GLint v = s; G(glStencilMask)(0xff); G(glClearBufferiv)(GL_STENCIL, 0, &v); }
	}
	return S_OK;
}

// --- etats -------------------------------------------------------------------------------------------
#define NOTE(champ) do { if (d->enregistre) memset(d->enregistre->masque + ((uint8_t *)&(champ) - (uint8_t *)&d->e), 1, sizeof(champ)); } while (0)
static WINAPI HR dev_SetRenderState(Dev9 *d, unsigned s, DWORD v) { if (s < 256) { d->e.rs[s] = v; NOTE(d->e.rs[s]); } return S_OK; }
static WINAPI HR dev_GetRenderState(Dev9 *d, unsigned s, DWORD *v) { if (s >= 256) return D3DERR_INVALIDCALL; *v = d->e.rs[s]; return S_OK; }
static int echan(unsigned s) { return s < 16 ? (int)s : s >= 256 && s <= 260 ? 16 + (int)(s - 256) : -1; } // 256 : DMAP, 257-260 : sommet
static WINAPI HR dev_SetSamplerState(Dev9 *d, unsigned s, unsigned t, DWORD v) { int i = echan(s); if (i >= 0 && t < 16) { d->e.ss[i][t] = v; NOTE(d->e.ss[i][t]); } return S_OK; }
static WINAPI HR dev_GetSamplerState(Dev9 *d, unsigned s, unsigned t, DWORD *v) { int i = echan(s); if (i < 0 || t >= 16) return D3DERR_INVALIDCALL; *v = d->e.ss[i][t]; return S_OK; }
static WINAPI HR dev_SetTextureStageState(Dev9 *d, unsigned s, unsigned t, DWORD v) { if (s < 8 && t < 33) { d->e.tss[s][t] = v; NOTE(d->e.tss[s][t]); } return S_OK; }
static WINAPI HR dev_GetTextureStageState(Dev9 *d, unsigned s, unsigned t, DWORD *v) { if (s >= 8 || t >= 33) return D3DERR_INVALIDCALL; *v = d->e.tss[s][t]; return S_OK; }
static int transfo(unsigned t) { return t == 2 ? 0 : t == 3 ? 1 : t >= 16 && t < 24 ? (int)t - 14 : t == 256 ? 10 : -1; }
static WINAPI HR dev_SetTransform(Dev9 *d, unsigned t, const float *m) { int i = transfo(t); if (i >= 0 && m) { memcpy(d->e.transfo[i], m, 64); NOTE(d->e.transfo[i]); } return S_OK; }
static WINAPI HR dev_GetTransform(Dev9 *d, unsigned t, float *m) { int i = transfo(t); if (i < 0) return D3DERR_INVALIDCALL; memcpy(m, d->e.transfo[i], 64); return S_OK; }
static WINAPI HR dev_MultiplyTransform(Dev9 *d, unsigned t, const float *m) {
	int i = transfo(t);
	if (i >= 0) { float r[16]; produit(m, d->e.transfo[i], r); memcpy(d->e.transfo[i], r, 64); NOTE(d->e.transfo[i]); }
	return S_OK;
}
static WINAPI HR dev_SetMaterial(Dev9 *d, const Materiau *m) { if (m) { d->e.mat = *m; NOTE(d->e.mat); } return S_OK; }
static WINAPI HR dev_GetMaterial(Dev9 *d, Materiau *m) { *m = d->e.mat; return S_OK; }
static WINAPI HR dev_SetLight(Dev9 *d, DWORD i, const Lumiere *l) { if (i < 8 && l) { d->e.lum[i] = *l; NOTE(d->e.lum[i]); } return S_OK; }
static WINAPI HR dev_GetLight(Dev9 *d, DWORD i, Lumiere *l) { if (i >= 8) return D3DERR_INVALIDCALL; *l = d->e.lum[i]; return S_OK; }
static WINAPI HR dev_LightEnable(Dev9 *d, DWORD i, BOOL on) { if (i < 8) { d->e.allumee[i] = on != 0; NOTE(d->e.allumee[i]); if (on && !d->e.lum[i].type) d->e.lum[i] = d->lum_def; } return S_OK; }
static WINAPI HR dev_GetLightEnable(Dev9 *d, DWORD i, BOOL *on) { *on = i < 8 && d->e.allumee[i]; return S_OK; }
static WINAPI HR dev_SetViewport(Dev9 *d, const Vp *v) { if (!v) return D3DERR_INVALIDCALL; d->e.vp = *v; NOTE(d->e.vp); return S_OK; }
static WINAPI HR dev_GetViewport(Dev9 *d, Vp *v) { *v = d->e.vp; return S_OK; }
static WINAPI HR dev_SetScissorRect(Dev9 *d, const WRect *r) { if (r) { memcpy(d->e.ciseau, r, 16); NOTE(d->e.ciseau); } return S_OK; }
static WINAPI HR dev_GetScissorRect(Dev9 *d, WRect *r) { memcpy(r, d->e.ciseau, 16); return S_OK; }
// Les ressources liees a l'etat sont retenues tant qu'elles le sont.
static void lie(void *case_, void *o) { Com **c = case_; if (*c == o) return; retient(o); lache(*c); *c = o; }
static WINAPI HR dev_SetStreamSource(Dev9 *d, unsigned n, Buf9 *b, unsigned off, unsigned pas) {
	if (n >= 16) return D3DERR_INVALIDCALL;
	lie(&d->e.flux[n].b, b);
	d->e.flux[n].off = off; d->e.flux[n].pas = pas;
	NOTE(d->e.flux[n].b); NOTE(d->e.flux[n].off); NOTE(d->e.flux[n].pas);
	return S_OK;
}
static WINAPI HR dev_GetStreamSource(Dev9 *d, unsigned n, Buf9 **b, unsigned *off, unsigned *pas) {
	if (n >= 16) return D3DERR_INVALIDCALL;
	*b = d->e.flux[n].b; retient(*b); if (off) *off = d->e.flux[n].off; *pas = d->e.flux[n].pas;
	return S_OK;
}
static WINAPI HR dev_SetStreamSourceFreq(Dev9 *d, unsigned n, unsigned f) { if (n >= 16) return D3DERR_INVALIDCALL; d->e.flux[n].freq = f == 1 ? 0 : f; NOTE(d->e.flux[n].freq); return S_OK; }
static WINAPI HR dev_SetIndices(Dev9 *d, Buf9 *b) { lie(&d->e.indices, b); NOTE(d->e.indices); return S_OK; }
static WINAPI HR dev_GetIndices(Dev9 *d, Buf9 **b) { *b = d->e.indices; retient(*b); return S_OK; }
static WINAPI HR dev_SetVertexDeclaration(Dev9 *d, Decl *v) { lie(&d->e.decl, v); NOTE(d->e.decl); return S_OK; }
static WINAPI HR dev_GetVertexDeclaration(Dev9 *d, Decl **v) { *v = d->e.decl; retient(*v); return S_OK; }
static WINAPI HR dev_SetFVF(Dev9 *d, DWORD f) { lie(&d->e.decl, NULL); d->e.fvf = f; NOTE(d->e.decl); NOTE(d->e.fvf); return S_OK; }
static WINAPI HR dev_GetFVF(Dev9 *d, DWORD *f) { *f = d->e.fvf; return S_OK; }
static WINAPI HR dev_SetVertexShader(Dev9 *d, Sh9 *s) { lie(&d->e.vs, s); NOTE(d->e.vs); return S_OK; }
static WINAPI HR dev_GetVertexShader(Dev9 *d, Sh9 **s) { *s = d->e.vs; retient(*s); return S_OK; }
static WINAPI HR dev_SetPixelShader(Dev9 *d, Sh9 *s) { lie(&d->e.ps, s); NOTE(d->e.ps); return S_OK; }
static WINAPI HR dev_GetPixelShader(Dev9 *d, Sh9 **s) { *s = d->e.ps; retient(*s); return S_OK; }
static int etage_tex(unsigned s) { return echan(s); }
static WINAPI HR dev_SetTexture(Dev9 *d, DWORD s, Tex *t) { int i = etage_tex(s); if (i >= 0) { lie(&d->e.tex[i], t); NOTE(d->e.tex[i]); } return S_OK; }
static WINAPI HR dev_GetTexture(Dev9 *d, DWORD s, Tex **t) { int i = etage_tex(s); if (i < 0) return D3DERR_INVALIDCALL; *t = d->e.tex[i]; retient(*t); return S_OK; }
#define CONSTANTES(Nom, champ, type, max, par, sale) \
	static WINAPI HR dev_Set##Nom(Dev9 *d, unsigned s, const type *v, unsigned n) { \
		if (!v || s >= max || n > max - s) return D3DERR_INVALIDCALL; \
		memcpy((type *)d->e.champ + s * par, v, n * par * sizeof(type)); sale; \
		if (d->enregistre) memset(d->enregistre->masque + ((uint8_t *)((type *)d->e.champ + s * par) - (uint8_t *)&d->e), 1, n * par * sizeof(type)); \
		return S_OK; } \
	static WINAPI HR dev_Get##Nom(Dev9 *d, unsigned s, type *v, unsigned n) { \
		if (!v || s >= max || n > max - s) return D3DERR_INVALIDCALL; \
		memcpy(v, (type *)d->e.champ + s * par, n * par * sizeof(type)); return S_OK; }
CONSTANTES(VertexShaderConstantF, vsc, float, 256, 4, d->cv_sale = true)
CONSTANTES(PixelShaderConstantF, psc, float, 224, 4, d->cp_sale = true)
CONSTANTES(VertexShaderConstantI, vsi, int, 16, 4, (void)0)
CONSTANTES(PixelShaderConstantI, psi, int, 16, 4, (void)0)
CONSTANTES(VertexShaderConstantB, vsb, int, 16, 1, (void)0)
CONSTANTES(PixelShaderConstantB, psb, int, 16, 1, (void)0)

// --- blocs d'etats --------------------------------------------------------------------------------------
static void bloc_copie(Bloc *b, Dev9 *d, bool vers_etat) {
	uint8_t *src = (uint8_t *)(vers_etat ? &b->e : &d->e), *dst = (uint8_t *)(vers_etat ? &d->e : &b->e);
	size_t debut = offsetof(Etat9, flux);
	for (size_t i = 0; i < debut; i++) if (b->masque[i]) dst[i] = src[i];
	for (size_t i = debut; i < sizeof(Etat9); i++) if (b->masque[i] && (i < offsetof(Etat9, indices))) dst[i] = src[i];
	// pointeurs : avec leur compte de references
	#define P(champ) do { size_t o = offsetof(Etat9, champ); if (b->masque[o]) lie(dst + o, *(void **)(src + o)); } while (0)
	for (int i = 0; i < 16; i++) P(flux[i].b);
	P(indices); P(decl); P(vs); P(ps);
	for (int i = 0; i < 21; i++) P(tex[i]);
	#undef P
	if (b->masque[offsetof(Etat9, fvf)]) memcpy(dst + offsetof(Etat9, fvf), src + offsetof(Etat9, fvf), 4);
	if (vers_etat) d->cv_sale = d->cp_sale = true;
}
static WINAPI HR bloc_Capture(Bloc *b) { bloc_copie(b, b->o.dev, false); return S_OK; }
static WINAPI HR bloc_Apply(Bloc *b) { bloc_copie(b, b->o.dev, true); return S_OK; }
static Bloc *bloc(Dev9 *d) { return objet(sizeof(Bloc), vt_IDirect3DStateBlock9, 0xb07c4fe5, d, NULL); }
static WINAPI HR dev_CreateStateBlock(Dev9 *d, int type, Bloc **out) {
	Bloc *b = bloc(d);
	memset(b->masque, 1, sizeof b->masque);
	bloc_copie(b, d, false);
	*out = b;
	return S_OK;
}
static WINAPI HR dev_BeginStateBlock(Dev9 *d) {
	if (d->enregistre) return D3DERR_INVALIDCALL;
	d->avant = d->e;
	d->enregistre = bloc(d);
	return S_OK;
}
static WINAPI HR dev_EndStateBlock(Dev9 *d, Bloc **out) {
	Bloc *b = d->enregistre;
	if (!b || !out) return D3DERR_INVALIDCALL;
	d->enregistre = NULL;
	bloc_copie(b, d, false);
	// l'enregistrement ne change pas l'etat du peripherique (les ressources restent comptees)
	Bloc *r = bloc(d);
	memcpy(r->masque, b->masque, sizeof r->masque);
	r->e = d->avant;
	bloc_copie(r, d, true);
	lache(r);
	*out = b;
	return S_OK;
}

// --- cibles, copies, presentation ----------------------------------------------------------------------
static void vue_entiere(Dev9 *d, Surf9 *s) { d->e.vp = (Vp){0, 0, s->d.w, s->d.h, 0, 1}; d->e.ciseau[0] = d->e.ciseau[1] = 0; d->e.ciseau[2] = s->d.w; d->e.ciseau[3] = s->d.h; }
static WINAPI HR dev_SetRenderTarget(Dev9 *d, DWORD i, Surf9 *s) {
	if (i >= 4 || (!i && !s)) return D3DERR_INVALIDCALL;
	surf_retient(s); surf_lache(d->rt[i]); d->rt[i] = s;
	if (!i) vue_entiere(d, s);
	return S_OK;
}
static WINAPI HR dev_GetRenderTarget(Dev9 *d, DWORD i, Surf9 **s) { if (i >= 4 || !d->rt[i]) return (HR)0x88760866; *s = d->rt[i]; surf_retient(*s); return S_OK; }
static WINAPI HR dev_SetDepthStencilSurface(Dev9 *d, Surf9 *s) { surf_retient(s); surf_lache(d->z); d->z = s; return S_OK; }
static WINAPI HR dev_GetDepthStencilSurface(Dev9 *d, Surf9 **s) { *s = d->z; surf_retient(*s); return d->z ? S_OK : (HR)0x88760866; }
static WINAPI HR dev_GetBackBuffer(Dev9 *d, unsigned chaine, unsigned i, DWORD type, Surf9 **s) { *s = d->dos; surf_retient(*s); return S_OK; }
static void lectures(Dev9 *d, Surf9 *s, GLuint *fbo) {
	if (!*fbo) G(glCreateFramebuffers)(1, fbo);
	attache9(*fbo, GL_COLOR_ATTACHMENT0, s);
}
static WINAPI HR dev_StretchRect(Dev9 *d, Surf9 *src, const WRect *rs, Surf9 *dst, const WRect *rd, DWORD filtre) {
	if (!src || !dst || !src->id || !dst->id) return D3DERR_INVALIDCALL;
	entre(d);
	GLuint a = 0, b = 0;
	lectures(d, src, &a); lectures(d, dst, &b);
	WRect s = rs ? *rs : (WRect){0, 0, src->d.w, src->d.h}, t = rd ? *rd : (WRect){0, 0, dst->d.w, dst->d.h};
	G(glDisable)(GL_SCISSOR_TEST);
	G(glDisable)(GL_FRAMEBUFFER_SRGB);
	G(glNamedFramebufferReadBuffer)(a, GL_COLOR_ATTACHMENT0);
	G(glBlitNamedFramebuffer)(a, b, s.left, s.top, s.right, s.bottom, t.left, t.top, t.right, t.bottom, GL_COLOR_BUFFER_BIT, filtre == 2 ? GL_LINEAR : GL_NEAREST);
	G(glDeleteFramebuffers)(1, &a); G(glDeleteFramebuffers)(1, &b);
	return S_OK;
}
static WINAPI HR dev_ColorFill(Dev9 *d, Surf9 *s, const WRect *r, uint32_t col) {
	if (!s || !s->id) return D3DERR_INVALIDCALL;
	entre(d);
	GLuint f = 0;
	lectures(d, s, &f);
	float c[4];
	couleur(col, c);
	if (r) { G(glEnable)(GL_SCISSOR_TEST); G(glScissor)(r->left, r->top, r->right - r->left, r->bottom - r->top); } else G(glDisable)(GL_SCISSOR_TEST);
	G(glColorMaski)(0, 1, 1, 1, 1);
	G(glClearNamedFramebufferfv)(f, GL_COLOR, 0, c);
	G(glDeleteFramebuffers)(1, &f);
	return S_OK;
}
static WINAPI HR dev_GetRenderTargetData(Dev9 *d, Surf9 *rt, Surf9 *mem) {
	if (!rt || !mem || !rt->id || !mem->f || rt->d.w != mem->d.w || rt->d.h != mem->d.h) return D3DERR_INVALIDCALL;
	if (!mem->ombre) mem->ombre = calloc(mem->d.h, pas_lock(mem->f, mem->d.w));
	Surf9 v = *rt;
	v.f = mem->f; v.ombre = mem->ombre;
	relit9(&v);
	return S_OK;
}
static WINAPI HR dev_UpdateSurface(Dev9 *d, Surf9 *src, const WRect *r, Surf9 *dst, const Point *p) {
	if (!src || !dst || !src->ombre || !src->f || src->f != dst->f) return D3DERR_INVALIDCALL;
	WRect s = r ? *r : (WRect){0, 0, src->d.w, src->d.h};
	int x = p ? p->x : 0, y = p ? p->y : 0, w = s.right - s.left, h = s.bottom - s.top;
	const F9 *f = src->f;
	if (x < 0 || y < 0 || x + w > (int)dst->d.w || y + h > (int)dst->d.h || s.left < 0 || s.top < 0 || s.right > (int)src->d.w || s.bottom > (int)src->d.h) return D3DERR_INVALIDCALL;
	unsigned ps = pas_lock(f, src->d.w), pd = pas_lock(f, dst->d.w);
	if (!dst->ombre) dst->ombre = calloc(lignes9(f, dst->d.h), pd);
	for (unsigned i = 0; i < lignes9(f, h); i++) memcpy(dst->ombre + (size_t)(y / f->bloc + i) * pd + x / f->bloc * f->octets, src->ombre + (size_t)(s.top / f->bloc + i) * ps + s.left / f->bloc * f->octets, pas9(f, w));
	televerse9(dst, x, y, w, h);
	return S_OK;
}
static WINAPI HR dev_UpdateTexture(Dev9 *d, Tex *src, Tex *dst) {
	if (!src || !dst) return D3DERR_INVALIDCALL;
	for (unsigned f = 0; f < src->faces && f < dst->faces; f++) {
		unsigned saut = src->niveaux > dst->niveaux ? src->niveaux - dst->niveaux : 0;
		for (unsigned i = 0; i < dst->niveaux && i + saut < src->niveaux; i++) if (src->s[f][i + saut]->ombre) dev_UpdateSurface(d, src->s[f][i + saut], NULL, dst->s[f][i], NULL);
	}
	apres_ecriture(dst);
	return S_OK;
}
static HR presente(Dev9 *d, HWND h) {
	entre(d);
	GLuint *f = &d->fbo2;
	if (!*f) G(glCreateFramebuffers)(1, f);
	attache9(*f, GL_COLOR_ATTACHMENT0, d->dos);
	vue_presente(h ? h : d->p.fenetre, *f, GL_COLOR_ATTACHMENT0, d->dos->d.w, d->dos->d.h, false, d->p.intervalle == 0x80000000u ? 0 : 1);
	return S_OK;
}
static WINAPI HR dev_Present(Dev9 *d, const WRect *s, const WRect *r, HWND h, const void *sale) { return presente(d, h); }
static WINAPI HR dev_scene(Dev9 *d) { return S_OK; }

// --- creation, remise a zero -----------------------------------------------------------------------------
static void defauts(Dev9 *d) {
	Etat9 *e = &d->e;
	for (int i = 0; i < 16; i++) lie(&e->flux[i].b, NULL);
	lie(&e->indices, NULL); lie(&e->decl, NULL); lie(&e->vs, NULL); lie(&e->ps, NULL);
	for (int i = 0; i < 21; i++) lie(&e->tex[i], NULL);
	memset(e, 0, sizeof *e);
	uint32_t *r = e->rs;
	static const uint32_t def[][2] = {{8, 3}, {9, 2}, {14, 1}, {16, 1}, {19, 2}, {20, 1}, {22, 3}, {23, 4}, {25, 8}, {53, 1}, {54, 1}, {55, 1}, {56, 8}, {58, ~0u}, {59, ~0u},
		{60, ~0u}, {136, 1}, {137, 1}, {141, 1}, {142, 1}, {145, 1}, {146, 2}, {168, 15}, {171, 1}, {190, 15}, {191, 15}, {192, 15}, {193, ~0u}, {207, 2}, {208, 1}, {209, 1}};
	for (size_t i = 0; i < sizeof def / sizeof *def; i++) r[def[i][0]] = def[i][1];
	float un = 1.f;
	r[7] = d->p.auto_z ? 1 : 0;
	memcpy(&r[37], &un, 4); memcpy(&r[38], &un, 4); memcpy(&r[154], &un, 4);
	for (int i = 0; i < 21; i++) { e->ss[i][1] = e->ss[i][2] = e->ss[i][3] = 1; e->ss[i][5] = e->ss[i][6] = 1; e->ss[i][10] = 1; }
	for (int i = 0; i < 8; i++) {
		uint32_t *t = e->tss[i];
		t[1] = i ? 1 : 4; t[2] = 2; t[3] = 1; t[4] = i ? 1 : 2; t[5] = 2; t[6] = 1; t[11] = i; t[26] = 1; t[27] = 1; t[28] = 1;
	}
	for (int i = 0; i < 11; i++) for (int k = 0; k < 4; k++) e->transfo[i][k * 5] = 1;
	e->mat.diffuse[0] = e->mat.diffuse[1] = e->mat.diffuse[2] = 1;
	d->cv_sale = d->cp_sale = true;
}
static bool images9(Dev9 *d) {
	Params *p = &d->p;
	if (!p->fenetre) p->fenetre = d->focus;
	Win *w = win_of(p->fenetre);
	if (w) { int cw, ch; win_client(w, &cw, &ch); if (!p->w) p->w = cw; if (!p->h) p->h = ch; }
	p->w = imax(p->w, 1); p->h = imax(p->h, 1);
	if (!p->format) p->format = 22;
	if (!p->nombre) p->nombre = 1;
	Desc9 c = {.format = fmt9(p->format) ? p->format : 22, .usage = 1, .w = p->w, .h = p->h, .ms = p->ms};
	d->dos = surface(d, &c);
	if (d->dos->f) canaux(d->dos->id, d->dos->f->echange);
	surf_retient(d->dos); d->rt[0] = d->dos;
	if (p->auto_z) {
		Desc9 z = {.format = p->format_z, .usage = 2, .w = p->w, .h = p->h, .ms = p->ms};
		d->zauto = surface(d, &z);
		surf_retient(d->zauto); d->z = d->zauto;
	}
	vue_entiere(d, d->dos);
	return true;
}
static void libere_images(Dev9 *d) {
	for (int i = 0; i < 4; i++) { surf_lache(d->rt[i]); d->rt[i] = NULL; }
	surf_lache(d->z); d->z = NULL;
	surf_lache(d->dos); d->dos = NULL;
	surf_lache(d->zauto); d->zauto = NULL;
}
static WINAPI HR dev_Reset(Dev9 *d, Params *p) {
	if (!p) return D3DERR_INVALIDCALL;
	entre(d);
	libere_images(d);
	HWND h = d->p.fenetre;
	d->p = *p;
	if (!d->p.fenetre) d->p.fenetre = h;
	if (!d->p.fenetree) { d->p.w = imax(d->p.w, 1); d->p.h = imax(d->p.h, 1); }
	defauts(d);
	images9(d);
	p->w = d->p.w; p->h = d->p.h; p->format = d->p.format; p->nombre = d->p.nombre;
	return S_OK;
}
static WINAPI HR dev_ok(Dev9 *d) { return S_OK; }
static WINAPI HR dev_ok1(Dev9 *d, uintptr_t a) { return S_OK; }
static WINAPI DWORD dev_GetAvailableTextureMem(Dev9 *d) { return 1u << 30; }
static WINAPI unsigned dev_GetNumberOfSwapChains(Dev9 *d) { return 1; }
static WINAPI HR dev_GetDirect3D(Dev9 *d, void **o) { *o = d->d3d; retient(d->d3d); return S_OK; }
typedef struct { uint32_t adaptateur, type; HWND fenetre; uint32_t drapeaux; } CreationParams;
static WINAPI HR dev_GetCreationParameters(Dev9 *d, CreationParams *c) { *c = (CreationParams){0, 1, d->focus, d->creation}; return S_OK; }
typedef struct { uint32_t w, h, hz, format; } Mode9;
static WINAPI HR dev_GetDisplayMode(Dev9 *d, unsigned i, Mode9 *m) { *m = (Mode9){1920, 1080, 60, 22}; return S_OK; }
static void caps(uint32_t *c) {
	memset(c, 0xff, 304);
	float f;
	#define FL(i, v) (f = v, memcpy(&c[i], &f, 4))
	c[0] = 1; c[1] = 0; c[2] = 0x20000; c[3] = 0x60020000; c[5] = 0x8000000f;
	c[22] = c[23] = 8192; c[24] = 2048; c[25] = 8192; c[26] = 8192; c[27] = 16;
	FL(28, 1e10f); FL(29, -1e8f); FL(30, -1e8f); FL(31, 1e8f); FL(32, 1e8f); FL(33, 0);
	c[37] = 8; c[38] = 8; c[40] = 8; c[41] = 6; c[42] = 4; c[43] = 0; FL(44, 256);
	c[45] = 0x555555; c[46] = 0xffffff; c[47] = 16; c[48] = 508;
	c[49] = 0xfffe0300; c[50] = 256; c[51] = 0xffff0300; FL(52, 65504); FL(54, 1);
	c[56] = 0; c[57] = 0; c[58] = 1; c[59] = 0x1ff; c[60] = 4;
	c[62] = 1; c[63] = 24; c[64] = 32; c[65] = 4; c[66] = 0x1f; c[67] = 24; c[68] = 32; c[69] = 4; c[70] = 512;
	c[72] = 65535; c[73] = 65535; c[74] = 32768; c[75] = 32768;
}
static WINAPI HR dev_GetDeviceCaps(Dev9 *d, uint32_t *c) { caps(c); return S_OK; }
static WINAPI HR dev_CreateVertexBuffer(Dev9 *d, unsigned n, DWORD usage, DWORD fvf, DWORD pool, Buf9 **out, void *h) { return tampon9(d, n, usage, fvf, pool, false, out); }
static WINAPI HR dev_CreateIndexBuffer(Dev9 *d, unsigned n, DWORD usage, DWORD f, DWORD pool, Buf9 **out, void *h) { return tampon9(d, n, usage, f, pool, true, out); }
static WINAPI HR dev_CreateTexture(Dev9 *d, unsigned w, unsigned h, unsigned n, DWORD usage, DWORD f, DWORD pool, Tex **out, void *p) { return texture9(d, w, h, n, usage, f, pool, false, out); }
static WINAPI HR dev_CreateCubeTexture(Dev9 *d, unsigned w, unsigned n, DWORD usage, DWORD f, DWORD pool, Tex **out, void *p) { return texture9(d, w, w, n, usage, f, pool, true, out); }
static HR image_seule(Dev9 *d, unsigned w, unsigned h, uint32_t format, uint32_t ms, uint32_t usage, uint32_t pool, Surf9 **out) {
	if (!out || !w || !h || w > 8192 || h > 8192 || (!fmt9(format) && !profondeur9(format))) return D3DERR_INVALIDCALL;
	Desc9 c = {.format = format, .usage = usage, .pool = pool, .ms = ms, .w = w, .h = h};
	*out = surface(d, &c);
	return S_OK;
}
static WINAPI HR dev_CreateRenderTarget(Dev9 *d, unsigned w, unsigned h, DWORD f, DWORD ms, DWORD q, BOOL lock, Surf9 **out, void *p) { return image_seule(d, w, h, f, ms, 1, 0, out); }
static WINAPI HR dev_CreateDepthStencilSurface(Dev9 *d, unsigned w, unsigned h, DWORD f, DWORD ms, DWORD q, BOOL jeter, Surf9 **out, void *p) { return image_seule(d, w, h, f, ms, 2, 0, out); }
static WINAPI HR dev_CreateOffscreenPlainSurface(Dev9 *d, unsigned w, unsigned h, DWORD f, DWORD pool, Surf9 **out, void *p) { return image_seule(d, w, h, f, 0, 0, pool ? pool : 0, out); }
typedef struct { Com o; uint32_t type; } Query9;
static WINAPI HR dev_CreateQuery(Dev9 *d, DWORD type, Query9 **out) {
	if (type != 8 && type != 9 && type != 10 && type != 11) return D3DERR_NOTAVAILABLE; // evenement, occlusion, horodatage
	if (!out) return S_OK;
	Query9 *q = objet(sizeof *q, vt_IDirect3DQuery9, 0xd9771460, d, NULL);
	q->type = type;
	*out = q;
	return S_OK;
}
static WINAPI DWORD q_GetType(Query9 *q) { return q->type; }
static WINAPI DWORD q_GetDataSize(Query9 *q) { return q->type == 10 ? 8 : 4; }
static WINAPI HR q_Issue(Query9 *q, DWORD f) { return S_OK; }
static WINAPI HR q_GetData(Query9 *q, void *o, DWORD n, DWORD f) { if (o && n) { memset(o, 0, n); if (n >= 4) *(uint32_t *)o = 1; } return S_OK; }

static void dev_fin9(Com *o) {
	Dev9 *d = (Dev9 *)o;
	gl_courant(NULL, NULL);
	gl_contexte_fin(d->gl);
	gl_tampon_fin(d->pb);
	lache(d->d3d);
}
static WINAPI uint32_t dev_Release(Dev9 *d) {
	// les images du peripherique le retiennent : les rendre quand il ne reste qu'elles
	long internes = (d->dos != NULL) + (d->zauto != NULL);
	if (d->o.ref - 1 == internes && internes) { d->o.ref++; libere_images(d); d->o.ref--; }
	uint32_t n = d->o.ref - 1;
	lache(d);
	return n;
}
static WINAPI HR d3d_CreateDevice(Com *f, unsigned a, unsigned type, HWND focus, DWORD drapeaux, Params *p, Dev9 **out) {
	if (!p || !out || a) return D3DERR_INVALIDCALL;
	*out = NULL;
	if (!gl_charge()) return D3DERR_NOTAVAILABLE;
	EGLContext gl = gl_contexte(&PF9, 4, 5, 1, 0, NULL);
	if (!gl) return D3DERR_NOTAVAILABLE;
	Dev9 *d = objet(sizeof *d, vt_IDirect3DDevice9, 0xd0223b96, NULL, dev_fin9);
	d->gl = gl; d->pb = gl_tampon(&PF9, 1, 1);
	d->d3d = f; retient(f);
	d->p = *p; d->focus = focus; d->creation = drapeaux;
	gl_courant(d->pb, gl);
	G(glClipControl)(GL_UPPER_LEFT, GL_ZERO_TO_ONE);
	G(glEnable)(GL_TEXTURE_CUBE_MAP_SEAMLESS);
	G(glEnable)(GL_PROGRAM_POINT_SIZE);
	G(glCreateBuffers)(1, &d->ubo_vs); G(glNamedBufferData)(d->ubo_vs, 4096, NULL, GL_DYNAMIC_DRAW);
	G(glCreateBuffers)(1, &d->ubo_ps); G(glNamedBufferData)(d->ubo_ps, 4096, NULL, GL_DYNAMIC_DRAW);
	G(glCreateBuffers)(1, &d->up_v); G(glCreateBuffers)(1, &d->up_i);
	d->lum_def = (Lumiere){.type = 3, .diffuse = {1, 1, 1, 0}, .dir = {0, 0, 1}};
	defauts(d);
	images9(d);
	p->w = d->p.w; p->h = d->p.h; p->format = d->p.format; p->nombre = d->p.nombre; p->fenetre = d->p.fenetre;
	*out = d;
	return S_OK;
}
static WINAPI unsigned d3d_GetAdapterCount(Com *f) { return 1; }
typedef struct { char pilote[512], nom[512], peripherique[32]; uint64_t version; uint32_t vendeur, produit, sous, revision; Guid id; uint32_t whql; } Ident;
static WINAPI HR d3d_GetAdapterIdentifier(Com *f, unsigned a, DWORD drapeaux, Ident *i) {
	if (a || !i) return D3DERR_INVALIDCALL;
	memset(i, 0, sizeof *i);
	strcpy(i->pilote, "beretos.dll"); strcpy(i->nom, "Intel(R) Iris(R) Plus Graphics 650"); strcpy(i->peripherique, "\\\\.\\DISPLAY1");
	i->version = 0x001e000000000000ull; i->vendeur = 0x8086; i->produit = 0x5927;
	return S_OK;
}
static const uint16_t modes9[][2] = {{640, 480}, {800, 600}, {1024, 768}, {1280, 720}, {1280, 1024}, {1600, 900}, {1920, 1080}};
#define NMODES9 (sizeof modes9 / sizeof *modes9)
static WINAPI unsigned d3d_GetAdapterModeCount(Com *f, unsigned a, DWORD format) { return format == 22 || format == 23 ? NMODES9 : 0; }
static WINAPI HR d3d_EnumAdapterModes(Com *f, unsigned a, DWORD format, unsigned i, Mode9 *m) {
	if (a || i >= NMODES9 || (format != 22 && format != 23)) return D3DERR_INVALIDCALL;
	*m = (Mode9){modes9[i][0], modes9[i][1], 60, format};
	return S_OK;
}
static WINAPI HR d3d_GetAdapterDisplayMode(Com *f, unsigned a, Mode9 *m) { *m = (Mode9){1920, 1080, 60, 22}; return S_OK; }
static WINAPI HR d3d_CheckDeviceType(Com *f, unsigned a, DWORD type, DWORD aff, DWORD dos, BOOL fen) { return S_OK; }
static WINAPI HR d3d_CheckDeviceFormat(Com *f, unsigned a, DWORD type, DWORD aff, DWORD usage, DWORD rtype, DWORD format) {
	if (usage & 2) return profondeur9(format) ? S_OK : D3DERR_NOTAVAILABLE;
	const F9 *x = fmt9(format);
	if (!x && !(profondeur9(format) && rtype == 3)) return D3DERR_NOTAVAILABLE;
	if (usage & 1 && x && x->bloc > 1) return D3DERR_NOTAVAILABLE;
	return S_OK;
}
static WINAPI HR d3d_CheckDeviceMultiSampleType(Com *f, unsigned a, DWORD type, DWORD format, BOOL fen, DWORD ms, DWORD *q) {
	if (q) *q = 1;
	return ms == 0 || ms == 2 || ms == 4 ? S_OK : D3DERR_NOTAVAILABLE;
}
static WINAPI HR d3d_CheckDepthStencilMatch(Com *f, unsigned a, DWORD type, DWORD aff, DWORD rt, DWORD z) { return profondeur9(z) ? S_OK : D3DERR_NOTAVAILABLE; }
static WINAPI HR d3d_CheckDeviceFormatConversion(Com *f, unsigned a, DWORD type, DWORD s, DWORD c) { return S_OK; }
static WINAPI HR d3d_GetDeviceCaps(Com *f, unsigned a, DWORD type, uint32_t *c) { caps(c); return S_OK; }
static WINAPI void *d3d_GetAdapterMonitor(Com *f, unsigned a) { return (void *)0x10001; }
static WINAPI HR d3d_RegisterSoftwareDevice(Com *f, void *p) { return D3DERR_NOTAVAILABLE; }

#define COM9(i) METHODE(i, QueryInterface, q9); METHODE(i, AddRef, o_AddRef); METHODE(i, Release, o_Release)
#define ENFANT9(i) COM9(i); METHODE(i, GetDevice, com_GetDevice)
#define RESSOURCE9(i) ENFANT9(i); METHODE(i, SetPrivateData, com_SetPrivate); METHODE(i, GetPrivateData, com_GetPrivate); METHODE(i, FreePrivateData, com_FreePrivate); \
	METHODE(i, SetPriority, com_prio); METHODE(i, GetPriority, com_getprio); METHODE(i, PreLoad, com_preload)
#define D(m) METHODE(IDirect3DDevice9, m, dev_##m)
#define F(m) METHODE(IDirect3D9, m, d3d_##m)
#define T(i) RESSOURCE9(i); METHODE(i, SetLOD, tex_SetLOD); METHODE(i, GetLOD, tex_GetLOD); METHODE(i, GetLevelCount, tex_GetLevelCount); METHODE(i, GetType, tex_GetType); \
	METHODE(i, SetAutoGenFilterType, tex_SetAuto); METHODE(i, GetAutoGenFilterType, tex_GetAuto); METHODE(i, GenerateMipSubLevels, tex_GenerateMips); METHODE(i, GetLevelDesc, tex_GetLevelDesc)
static void remplit9(void) {
	talons9();
	COM9(IDirect3D9);
	F(RegisterSoftwareDevice); F(GetAdapterCount); F(GetAdapterIdentifier); F(GetAdapterModeCount); F(EnumAdapterModes); F(GetAdapterDisplayMode);
	F(CheckDeviceType); F(CheckDeviceFormat); F(CheckDeviceMultiSampleType); F(CheckDepthStencilMatch); F(CheckDeviceFormatConversion); F(GetDeviceCaps);
	F(GetAdapterMonitor); F(CreateDevice);
	METHODE(IDirect3DDevice9, QueryInterface, q9); METHODE(IDirect3DDevice9, AddRef, o_AddRef); D(Release);
	METHODE(IDirect3DDevice9, TestCooperativeLevel, dev_ok); METHODE(IDirect3DDevice9, EvictManagedResources, dev_ok);
	METHODE(IDirect3DDevice9, ValidateDevice, dev_ok1); METHODE(IDirect3DDevice9, SetDialogBoxMode, dev_ok1);
	D(GetAvailableTextureMem); D(GetDirect3D); D(GetDeviceCaps); D(GetDisplayMode); D(GetCreationParameters); D(Reset); D(Present); D(GetBackBuffer); D(GetNumberOfSwapChains);
	D(CreateTexture); D(CreateCubeTexture); D(CreateVertexBuffer); D(CreateIndexBuffer); D(CreateRenderTarget); D(CreateDepthStencilSurface); D(CreateOffscreenPlainSurface);
	D(UpdateSurface); D(UpdateTexture); D(GetRenderTargetData); D(StretchRect); D(ColorFill);
	D(SetRenderTarget); D(GetRenderTarget); D(SetDepthStencilSurface); D(GetDepthStencilSurface);
	METHODE(IDirect3DDevice9, BeginScene, dev_scene); METHODE(IDirect3DDevice9, EndScene, dev_scene); D(Clear);
	D(SetTransform); D(GetTransform); D(MultiplyTransform); D(SetViewport); D(GetViewport); D(SetMaterial); D(GetMaterial); D(SetLight); D(GetLight); D(LightEnable); D(GetLightEnable);
	D(SetRenderState); D(GetRenderState); D(CreateStateBlock); D(BeginStateBlock); D(EndStateBlock); D(GetTexture); D(SetTexture);
	D(GetTextureStageState); D(SetTextureStageState); D(GetSamplerState); D(SetSamplerState); D(SetScissorRect); D(GetScissorRect);
	D(DrawPrimitive); D(DrawIndexedPrimitive); D(DrawPrimitiveUP); D(DrawIndexedPrimitiveUP);
	D(CreateVertexDeclaration); D(SetVertexDeclaration); D(GetVertexDeclaration); D(SetFVF); D(GetFVF);
	D(CreateVertexShader); D(SetVertexShader); D(GetVertexShader); D(SetVertexShaderConstantF); D(GetVertexShaderConstantF);
	D(SetVertexShaderConstantI); D(GetVertexShaderConstantI); D(SetVertexShaderConstantB); D(GetVertexShaderConstantB);
	D(SetStreamSource); D(GetStreamSource); D(SetStreamSourceFreq); D(SetIndices); D(GetIndices);
	D(CreatePixelShader); D(SetPixelShader); D(GetPixelShader); D(SetPixelShaderConstantF); D(GetPixelShaderConstantF);
	D(SetPixelShaderConstantI); D(GetPixelShaderConstantI); D(SetPixelShaderConstantB); D(GetPixelShaderConstantB); D(CreateQuery);

	RESSOURCE9(IDirect3DVertexBuffer9); METHODE(IDirect3DVertexBuffer9, Lock, buf_Lock); METHODE(IDirect3DVertexBuffer9, Unlock, buf_Unlock); METHODE(IDirect3DVertexBuffer9, GetDesc, vb_GetDesc);
	RESSOURCE9(IDirect3DIndexBuffer9); METHODE(IDirect3DIndexBuffer9, Lock, buf_Lock); METHODE(IDirect3DIndexBuffer9, Unlock, buf_Unlock); METHODE(IDirect3DIndexBuffer9, GetDesc, ib_GetDesc);
	T(IDirect3DTexture9);
	METHODE(IDirect3DTexture9, GetSurfaceLevel, tex_GetSurfaceLevel); METHODE(IDirect3DTexture9, LockRect, tex_LockRect);
	METHODE(IDirect3DTexture9, UnlockRect, tex_UnlockRect); METHODE(IDirect3DTexture9, AddDirtyRect, tex_AddDirtyRect);
	T(IDirect3DCubeTexture9);
	METHODE(IDirect3DCubeTexture9, GetCubeMapSurface, cube_GetCubeMapSurface); METHODE(IDirect3DCubeTexture9, LockRect, cube_LockRect);
	METHODE(IDirect3DCubeTexture9, UnlockRect, cube_UnlockRect);
	RESSOURCE9(IDirect3DSurface9);
	METHODE(IDirect3DSurface9, QueryInterface, surf_QueryInterface); METHODE(IDirect3DSurface9, AddRef, surf_AddRef); METHODE(IDirect3DSurface9, Release, surf_Release);
	METHODE(IDirect3DSurface9, GetContainer, surf_GetContainer); METHODE(IDirect3DSurface9, GetDesc, surf_GetDesc); METHODE(IDirect3DSurface9, GetType, surf_GetType);
	METHODE(IDirect3DSurface9, LockRect, surf_LockRect); METHODE(IDirect3DSurface9, UnlockRect, surf_UnlockRect);
	ENFANT9(IDirect3DVertexDeclaration9); METHODE(IDirect3DVertexDeclaration9, GetDeclaration, decl_GetDeclaration);
	ENFANT9(IDirect3DVertexShader9); METHODE(IDirect3DVertexShader9, GetFunction, sh_GetFunction);
	ENFANT9(IDirect3DPixelShader9); METHODE(IDirect3DPixelShader9, GetFunction, sh_GetFunction);
	ENFANT9(IDirect3DStateBlock9); METHODE(IDirect3DStateBlock9, Capture, bloc_Capture); METHODE(IDirect3DStateBlock9, Apply, bloc_Apply);
	ENFANT9(IDirect3DQuery9); METHODE(IDirect3DQuery9, GetType, q_GetType); METHODE(IDirect3DQuery9, GetDataSize, q_GetDataSize);
	METHODE(IDirect3DQuery9, Issue, q_Issue); METHODE(IDirect3DQuery9, GetData, q_GetData);
}
W(void *, Direct3DCreate9, unsigned version) {
	static pthread_once_t une = PTHREAD_ONCE_INIT;
	pthread_once(&une, remplit9);
	if (!gl_charge()) return NULL;
	return objet(sizeof(Com), vt_IDirect3D9, 0x81bdcbca, NULL, NULL);
}
W(int, D3DPERF_BeginEvent, uint32_t c, const wchar16 *n) { return 0; }
W(int, D3DPERF_EndEvent, void) { return 0; }
W(void, D3DPERF_SetMarker, uint32_t c, const wchar16 *n) {}
W(void, D3DPERF_SetOptions, DWORD o) {}
W(DWORD, D3DPERF_GetStatus, void) { return 0; }
