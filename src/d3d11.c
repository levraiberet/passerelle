// Direct3D 11 et DXGI, traduits en OpenGL 4.5 (Mesa) : peripherique, contexte immediat, tampons, textures, vues, etats,
// shaders DXBC (d3dbc.c) et chaine d'echange (vue_presente). Origine en haut et profondeur 0..1 par glClipControl :
// la ligne 0 d'une image est celle du haut, comme sous Windows. Pas de tessellation.
#include "d3d.h"
#include <stddef.h>
#include <time.h>

HR d3d_absente(const char *nom) {
	static const char *vus[64];
	static int n;
	int i = 0;
	while (i < n && vus[i] != nom) i++;
	if (i == n) { if (getenv("PASSERELLE_DEBUG")) fprintf(stderr, "passerelle : Direct3D, methode non faite : %s\n", nom); if (n < 64) vus[n++] = nom; }
	return E_NOTIMPL;
}

// --- tables des methodes ---------------------------------------------------------------------------
#define VT_ID3D11Device
#define VT_ID3D11DeviceContext
#define VT_ID3D11Buffer
#define VT_ID3D11Texture1D
#define VT_ID3D11Texture2D
#define VT_ID3D11Texture3D
#define VT_ID3D11ShaderResourceView
#define VT_ID3D11RenderTargetView
#define VT_ID3D11DepthStencilView
#define VT_ID3D11UnorderedAccessView
#define VT_ID3D11VertexShader
#define VT_ID3D11InputLayout
#define VT_ID3D11SamplerState
#define VT_ID3D11BlendState
#define VT_ID3D11RasterizerState
#define VT_ID3D11DepthStencilState
#define VT_ID3D11Query
#define VT_ID3D10Blob
#define VT_ID3D10Device1
#define VT_ID3D10Buffer
#define VT_ID3D10Texture1D
#define VT_ID3D10Texture2D
#define VT_ID3D10Texture3D
#define VT_ID3D10ShaderResourceView1
#define VT_ID3D10RenderTargetView
#define VT_ID3D10DepthStencilView
#define VT_ID3D10VertexShader
#define VT_ID3D10InputLayout
#define VT_ID3D10SamplerState
#define VT_ID3D10BlendState1
#define VT_ID3D10RasterizerState
#define VT_ID3D10DepthStencilState
#define VT_ID3D10Query
#define VT_IDXGIFactory2
#define VT_IDXGIAdapter1
#define VT_IDXGIOutput
#define VT_IDXGIDevice1
#define VT_IDXGISwapChain1
#define VT_IDXGISurface1
#define V(i, m, n) TALON(i, m, n)
#include "d3dvt.h"
#undef V
#define V(i, m, n) K_##i##_##m,
enum {
#include "d3dvt.h"
	K_total };
#undef V
#define VT(i) static void *vt_##i[128];
VT(ID3D11Device) VT(ID3D11DeviceContext) VT(ID3D11Buffer) VT(ID3D11Texture1D) VT(ID3D11Texture2D) VT(ID3D11Texture3D)
VT(ID3D11ShaderResourceView) VT(ID3D11RenderTargetView) VT(ID3D11DepthStencilView) VT(ID3D11VertexShader) VT(ID3D11InputLayout)
VT(ID3D11UnorderedAccessView) VT(ID3D11SamplerState) VT(ID3D11BlendState) VT(ID3D11RasterizerState) VT(ID3D11DepthStencilState) VT(ID3D11Query) VT(ID3D10Blob)
VT(ID3D10Device1) VT(ID3D10Buffer) VT(ID3D10Texture1D) VT(ID3D10Texture2D) VT(ID3D10Texture3D) VT(ID3D10ShaderResourceView1) VT(ID3D10RenderTargetView) VT(ID3D10DepthStencilView) VT(ID3D10VertexShader) VT(ID3D10InputLayout) VT(ID3D10SamplerState) VT(ID3D10BlendState1) VT(ID3D10RasterizerState) VT(ID3D10DepthStencilState) VT(ID3D10Query)
VT(IDXGIFactory2) VT(IDXGIAdapter1) VT(IDXGIOutput) VT(IDXGIDevice1) VT(IDXGISwapChain1) VT(IDXGISurface1)
static void talons11(void) {
	#undef V
	#define V(i, m, n) BASE(i, m) = (void *)s_##i##_##m;
	#include "d3dvt.h"
	#undef V
}
static void *vt_ps[8]; // ID3D11PixelShader : memes methodes que le shader de sommet

// --- objets (base COM dans d3d.h) -----------------------------------------------------------------------
typedef struct Device Device;
static HR surface_de(Com *texture, void **out);
static WINAPI HR o_QueryInterface(Com *o, const Guid *g, void **out) {
	if (!out) return E_INVALIDARG;
	if ((est(g, 0xcafcb56c) || est(g, 0x4ae63092)) && (o->vt == (void *const *)vt_ID3D11Texture2D || o->vt == (void *const *)vt_ID3D10Texture2D)) return surface_de(o, out);
	// IUnknown, l'interface propre, et les parents communs (DeviceChild, Resource, View, DXGIObject...)
	if (est(g, 0) || est(g, o->iid) || est(g, 0x1841e5c8) || est(g, 0xdc8e63f3) || est(g, 0x839d1216) || est(g, 0xaec22fb8)) { *out = o; retient(o); return S_OK; }
	*out = NULL;
	return E_NOINTERFACE;
}
static WINAPI void o_GetDevice(Com *o, void **d) { *d = o->dev; retient(o->dev); }
static WINAPI HR o_ok3(Com *o, const Guid *g, unsigned n, const void *p) { return S_OK; } // SetPrivateData
static WINAPI HR o_ok2(Com *o, const Guid *g, const void *p) { return S_OK; }
static WINAPI HR o_getpriv(Com *o, const Guid *g, unsigned *n, void *p) { if (n) *n = 0; return (HR)0x887A0002; }
static WINAPI void o_zero(Com *o) {}

// --- formats DXGI -------------------------------------------------------------------------------------
typedef struct { uint8_t dxgi; uint16_t interne, forme, type; uint8_t octets, bloc; } Fmt;
static const Fmt formats[] = { // bloc : 4 pour les formats compresses (octets = taille d'un bloc)
	{1, 0x8814, 0x1908, 0x1406, 16, 1}, {2, 0x8814, 0x1908, 0x1406, 16, 1}, {3, 0x8D70, 0x8D99, 0x1405, 16, 1}, {4, 0x8D82, 0x8D99, 0x1404, 16, 1},
	{5, 0x8815, 0x1907, 0x1406, 12, 1}, {6, 0x8815, 0x1907, 0x1406, 12, 1},
	{9, 0x881A, 0x1908, 0x140B, 8, 1}, {10, 0x881A, 0x1908, 0x140B, 8, 1}, {11, 0x805B, 0x1908, 0x1403, 8, 1}, {12, 0x8D76, 0x8D99, 0x1403, 8, 1},
	{13, 0x8F9B, 0x1908, 0x1402, 8, 1}, {14, 0x8D88, 0x8D99, 0x1402, 8, 1},
	{15, 0x8230, 0x8227, 0x1406, 8, 1}, {16, 0x8230, 0x8227, 0x1406, 8, 1}, {17, 0x823C, 0x8228, 0x1405, 8, 1},
	{23, 0x8059, 0x1908, 0x8368, 4, 1}, {24, 0x8059, 0x1908, 0x8368, 4, 1}, {25, 0x906F, 0x8D99, 0x8368, 4, 1}, {26, 0x8C3A, 0x1907, 0x8C3B, 4, 1},
	{27, 0x8058, 0x1908, 0x1401, 4, 1}, {28, 0x8058, 0x1908, 0x1401, 4, 1}, {29, 0x8C43, 0x1908, 0x1401, 4, 1}, {30, 0x8D7C, 0x8D99, 0x1401, 4, 1},
	{31, 0x8F97, 0x1908, 0x1400, 4, 1}, {32, 0x8D8E, 0x8D99, 0x1400, 4, 1},
	{33, 0x822F, 0x8227, 0x140B, 4, 1}, {34, 0x822F, 0x8227, 0x140B, 4, 1}, {35, 0x822C, 0x8227, 0x1403, 4, 1}, {36, 0x823A, 0x8228, 0x1403, 4, 1},
	{37, 0x8F99, 0x8227, 0x1402, 4, 1}, {38, 0x8239, 0x8228, 0x1402, 4, 1},
	{39, 0x822E, 0x1903, 0x1406, 4, 1}, {40, 0x8CAC, 0x1902, 0x1406, 4, 1}, {41, 0x822E, 0x1903, 0x1406, 4, 1}, {42, 0x8236, 0x8D94, 0x1405, 4, 1}, {43, 0x8235, 0x8D94, 0x1404, 4, 1},
	{44, 0x88F0, 0x84F9, 0x84FA, 4, 1}, {45, 0x88F0, 0x84F9, 0x84FA, 4, 1}, {46, 0x88F0, 0x84F9, 0x84FA, 4, 1},
	{49, 0x822B, 0x8227, 0x1401, 2, 1}, {50, 0x8238, 0x8228, 0x1401, 2, 1}, {51, 0x8F95, 0x8227, 0x1400, 2, 1},
	{53, 0x822D, 0x1903, 0x140B, 2, 1}, {54, 0x822D, 0x1903, 0x140B, 2, 1}, {55, 0x81A5, 0x1902, 0x1403, 2, 1}, {56, 0x822A, 0x1903, 0x1403, 2, 1},
	{57, 0x8234, 0x8D94, 0x1403, 2, 1}, {58, 0x8F98, 0x1903, 0x1402, 2, 1}, {59, 0x8233, 0x8D94, 0x1402, 2, 1},
	{60, 0x8229, 0x1903, 0x1401, 1, 1}, {61, 0x8229, 0x1903, 0x1401, 1, 1}, {62, 0x8232, 0x8D94, 0x1401, 1, 1}, {65, 0x8229, 0x1903, 0x1401, 1, 1},
	{70, 0x83F1, 0, 0, 8, 4}, {71, 0x83F1, 0, 0, 8, 4}, {72, 0x8C4D, 0, 0, 8, 4}, {73, 0x83F2, 0, 0, 16, 4}, {74, 0x83F2, 0, 0, 16, 4}, {75, 0x8C4E, 0, 0, 16, 4},
	{76, 0x83F3, 0, 0, 16, 4}, {77, 0x83F3, 0, 0, 16, 4}, {78, 0x8C4F, 0, 0, 16, 4}, {79, 0x8DBB, 0, 0, 8, 4}, {80, 0x8DBB, 0, 0, 8, 4}, {81, 0x8DBC, 0, 0, 8, 4},
	{82, 0x8DBD, 0, 0, 16, 4}, {83, 0x8DBD, 0, 0, 16, 4}, {84, 0x8DBE, 0, 0, 16, 4},
	{85, 0x8D62, 0x1907, 0x8363, 2, 1}, {86, 0x8057, 0x80E1, 0x8366, 2, 1},
	{87, 0x8058, 0x80E1, 0x1401, 4, 1}, {88, 0x8051, 0x80E1, 0x1401, 4, 1}, {90, 0x8058, 0x80E1, 0x1401, 4, 1}, {91, 0x8C43, 0x80E1, 0x1401, 4, 1},
	{92, 0x8051, 0x80E1, 0x1401, 4, 1}, {93, 0x8C41, 0x80E1, 0x1401, 4, 1},
	{94, 0x8E8F, 0, 0, 16, 4}, {95, 0x8E8F, 0, 0, 16, 4}, {96, 0x8E8E, 0, 0, 16, 4}, {97, 0x8E8C, 0, 0, 16, 4}, {98, 0x8E8C, 0, 0, 16, 4}, {99, 0x8E8D, 0, 0, 16, 4},
};
static const Fmt *fmt(unsigned d) {
	for (size_t i = 0; i < sizeof formats / sizeof *formats; i++) if (formats[i].dxgi == d) return &formats[i];
	return NULL;
}
static bool format_profondeur(unsigned f) { return f == 40 || f == 45 || f == 55 || f == 20; }
// Attribut de sommet : composantes, type GL, normalise, entier
static bool attribut(unsigned f, int *n, GLenum *t, bool *norm, bool *entier) {
	const Fmt *m = fmt(f);
	if (!m || m->bloc > 1) return false;
	*n = m->forme == 0x1908 || m->forme == 0x8D99 || m->forme == 0x80E1 ? 4 : m->forme == 0x1907 ? 3 : m->forme == 0x8227 || m->forme == 0x8228 ? 2 : 1;
	*t = m->type;
	*entier = m->forme == 0x8D99 || m->forme == 0x8228 || m->forme == 0x8D94;
	*norm = !*entier && m->type != 0x1406 && m->type != 0x140B && m->type != 0x8C3B;
	if (f == 87 || f == 91) { *n = GL_BGRA; *norm = true; }
	return true;
}

// --- peripherique et contextes ---------------------------------------------------------------------------
typedef struct Res Res;
typedef struct View View;
typedef struct Sampler Sampler;
typedef struct Sh Sh;
typedef struct Layout Layout;
typedef struct Blend Blend;
typedef struct Raster Raster;
typedef struct Depth Depth;
typedef struct Prog { Sh *vs, *gs, *ps; GLuint p; struct Prog *next; } Prog;
typedef struct { GLuint obj; uint32_t pas, off; Res *r; } Vb;
typedef struct Etat {
	Layout *layout;
	Vb vb[16];
	Res *ib; unsigned ib_fmt, ib_off;
	unsigned topologie;
	Sh *vs, *ps, *gs, *cs;
	Res *cb[4][14];      // etages : sommet, pixel, geometrie, calcul
	View *srv[4][64];
	Sampler *samp[4][16];
	View *uav[8];        // calcul
	View *rtv[8], *dsv;
	int nrtv;
	Blend *blend; float facteur[4]; unsigned masque_ech;
	Raster *raster;
	Depth *depth; unsigned ref;
	int nvp; float vp[6];
	int nsc; int sc[4];
} Etat;
struct Device {
	Com o;
	Com *ctx, *dxgi;
	EGLContext principal;
	EGLSurface pb;
	uint32_t proprietaire; // fil qui tient le contexte principal
	pthread_mutex_t verrou;
	Etat e;
	GLuint vao, fbo, fbo_lecture, vide_ps;
	Prog *progs;
	int niveau;
	Com *dix;    // peripherique Direct3D 10, s'il est demande par la
	unsigned premier_sommet; // Draw : SV_VertexID part de 0, le decalage va dans les tampons de sommets
};
static const PixFmt PF = {.alpha = 8};
static __thread Device *fil_dev;
static __thread EGLContext fil_partage;
// principal : appels du contexte immediat. Les creations de ressources d'un autre fil passent par un contexte partage.
static void entre(Device *d, bool principal) {
	uint32_t moi = teb()->tid;
	EGLContext c = gl_contexte_courant();
	if (d->proprietaire == moi && c == d->principal) return;
	if (principal || d->proprietaire == moi) {
		pthread_mutex_lock(&d->verrou);
		if (gl_courant(d->pb, d->principal)) d->proprietaire = moi;
		else fprintf(stderr, "passerelle : contexte Direct3D utilise par deux fils a la fois\n");
		pthread_mutex_unlock(&d->verrou);
		return;
	}
	if (fil_dev == d && fil_partage && c == fil_partage) return;
	if (fil_dev != d || !fil_partage) { fil_partage = gl_contexte(&PF, 4, 5, 1, 0, d->principal); fil_dev = d; }
	gl_courant(gl_tampon(&PF, 1, 1), fil_partage);
}
static void cree_fini(Device *d) { if (gl_contexte_courant() != d->principal) G(glFlush)(); }

// --- ressources -----------------------------------------------------------------------------------------
typedef struct { unsigned octets, usage, bind, cpu, misc, pas; } BufferDesc;
typedef struct { unsigned w, h, mips, couches, format, ech, qualite, usage, bind, cpu, misc; } Tex2DDesc;
typedef struct { const void *p; unsigned pas, tranche; } Init;
typedef struct { void *p; unsigned pas, tranche; } Mapped;
typedef struct { unsigned l, t, f, r, b, back; } Box;
struct Res {
	Com o;
	int dim; // 1 tampon, 2 1D, 3 2D, 4 3D (D3D11_RESOURCE_DIMENSION)
	GLuint id;
	GLenum cible;
	BufferDesc bd;
	Tex2DDesc td; // aussi pour 1D et 3D : couches = profondeur en 3D
	const Fmt *f;
	uint8_t *image; // ombre d'une sous-ressource mappee
	unsigned image_sub, image_pas;
	bool lecture;
};
static void res_fin(Com *o) {
	Res *r = (Res *)o;
	entre(o->dev, false);
	if (r->dim == 1) G(glDeleteBuffers)(1, &r->id); else G(glDeleteTextures)(1, &r->id);
	free(r->image);
}
static WINAPI void r_GetType(Res *r, int *d) { *d = r->dim; }
static WINAPI void r_prio(Res *r, unsigned p) {}
static WINAPI unsigned r_getprio(Res *r) { return 0; }
static WINAPI void buf_GetDesc(Res *r, BufferDesc *d) { *d = r->bd; }
static WINAPI void tex_GetDesc(Res *r, Tex2DDesc *d) { *d = r->td; }
static WINAPI void tex1_GetDesc(Res *r, unsigned *d) {
	unsigned v[8] = {r->td.w, r->td.mips, r->td.couches, r->td.format, r->td.usage, r->td.bind, r->td.cpu, r->td.misc};
	memcpy(d, v, sizeof v);
}
static WINAPI void tex3_GetDesc(Res *r, unsigned *d) {
	unsigned v[9] = {r->td.w, r->td.h, r->td.couches, r->td.mips, r->td.format, r->td.usage, r->td.bind, r->td.cpu, r->td.misc};
	memcpy(d, v, sizeof v);
}
static WINAPI HR dev_CreateBuffer(Device *d, const BufferDesc *desc, const Init *init, Res **out) {
	if (!desc || !desc->octets || desc->octets > 1u << 30) return E_INVALIDARG;
	if (!out) return S_FALSE;
	entre(d, false);
	Res *r = objet(sizeof *r, vt_ID3D11Buffer, 0x48570b85, d, res_fin);
	r->dim = 1; r->bd = *desc;
	G(glCreateBuffers)(1, &r->id);
	GLbitfield f = GL_DYNAMIC_STORAGE_BIT;
	if (desc->usage == 2) f |= GL_MAP_WRITE_BIT;
	if (desc->usage == 3) f |= GL_MAP_WRITE_BIT | GL_MAP_READ_BIT;
	unsigned taille = desc->bind & 4 ? (desc->octets + 255) & ~255u : desc->octets;
	G(glNamedBufferStorage)(r->id, taille, NULL, f);
	if (init && init->p) G(glNamedBufferSubData)(r->id, 0, desc->octets, init->p);
	cree_fini(d);
	*out = r;
	return S_OK;
}
static unsigned cote(unsigned v, unsigned niveau) { v >>= niveau; return v ? v : 1; }
static unsigned pas_ligne(const Fmt *f, unsigned w) { return (w + f->bloc - 1) / f->bloc * f->octets; }
static unsigned lignes(const Fmt *f, unsigned h) { return (h + f->bloc - 1) / f->bloc; }
static void depaquete(void) { G(glPixelStorei)(GL_UNPACK_ALIGNMENT, 1); G(glBindBuffer)(GL_PIXEL_UNPACK_BUFFER, 0); }
// Ecrit un rectangle dans la sous-ressource (niveau, couche) depuis une memoire au pas donne.
static void televerse(Res *r, unsigned niveau, unsigned couche, unsigned x, unsigned y, unsigned z, unsigned w, unsigned h, unsigned p, const void *src, unsigned pas, unsigned tranche) {
	const Fmt *f = r->f;
	if (!src || !w || !h || !p) return;
	depaquete();
	unsigned utile = pas_ligne(f, w), nl = lignes(f, h);
	uint8_t *copie = NULL;
	if (pas != utile || (p > 1 && tranche != utile * nl)) { // lignes resserrees : OpenGL n'accepte pas tout pas
		copie = malloc((size_t)utile * nl * p);
		for (unsigned k = 0; k < p; k++) for (unsigned i = 0; i < nl; i++) memcpy(copie + (size_t)utile * (nl * k + i), (const uint8_t *)src + (size_t)tranche * k + (size_t)pas * i, utile);
		src = copie;
	}
	bool trois = r->cible == GL_TEXTURE_2D_ARRAY || r->cible == GL_TEXTURE_CUBE_MAP || r->cible == GL_TEXTURE_CUBE_MAP_ARRAY || r->cible == GL_TEXTURE_3D;
	if (r->cible != GL_TEXTURE_3D) z = couche;
	if (r->cible == GL_TEXTURE_1D_ARRAY) { y = couche; h = 1; }
	if (f->bloc > 1) {
		if (trois) G(glCompressedTextureSubImage3D)(r->id, niveau, x, y, z, w, h, p, f->interne, utile * nl * p, src);
		else G(glCompressedTextureSubImage2D)(r->id, niveau, x, y, w, h, f->interne, utile * nl, src);
	} else if (trois) G(glTextureSubImage3D)(r->id, niveau, x, y, z, w, h, p, f->forme, f->type, src);
	else if (r->cible == GL_TEXTURE_1D) G(glTextureSubImage1D)(r->id, niveau, x, w, f->forme, f->type, src);
	else if (r->cible != GL_TEXTURE_2D_MULTISAMPLE) G(glTextureSubImage2D)(r->id, niveau, x, y, w, h, f->forme, f->type, src);
	free(copie);
}
static HR texture(Device *d, int dim, const Tex2DDesc *desc, const Init *init, Res **out) {
	const Fmt *f = fmt(desc->format);
	if (!f || !desc->w || !desc->h || desc->w > 16384 || desc->h > 16384 || desc->couches > 2048) {
		if (getenv("PASSERELLE_DEBUG")) fprintf(stderr, "Direct3D : texture refusee (format %u, %ux%u)\n", desc->format, desc->w, desc->h);
		return E_INVALIDARG;
	}
	if (!out) return S_FALSE;
	entre(d, false);
	Res *r = objet(sizeof *r, dim == 2 ? vt_ID3D11Texture1D : dim == 4 ? vt_ID3D11Texture3D : vt_ID3D11Texture2D,
		dim == 2 ? 0xf8fb5c27 : dim == 4 ? 0x037e866e : 0x6f15aaf2, d, res_fin);
	r->dim = dim; r->td = *desc; r->f = f;
	Tex2DDesc *t = &r->td;
	unsigned plus = desc->w > desc->h ? desc->w : desc->h, n = 1;
	if (dim == 4 && desc->couches > plus) plus = desc->couches;
	while (plus > 1) { plus >>= 1; n++; }
	if (!t->mips || t->mips > n) t->mips = n;
	if (!t->couches) t->couches = 1;
	if (!t->ech) t->ech = 1;
	GLenum interne = f->interne;
	if (t->bind & 0x40) interne = t->format == 39 ? GL_DEPTH_COMPONENT32F : t->format == 53 ? GL_DEPTH_COMPONENT16 : t->format == 19 ? GL_DEPTH32F_STENCIL8 : interne; // typeless employe en profondeur
	bool cube = dim == 3 && t->misc & 4;
	r->cible = dim == 4 ? GL_TEXTURE_3D : dim == 2 ? (t->couches > 1 ? GL_TEXTURE_1D_ARRAY : GL_TEXTURE_1D) :
		cube ? (t->couches > 6 ? GL_TEXTURE_CUBE_MAP_ARRAY : GL_TEXTURE_CUBE_MAP) :
		t->ech > 1 ? GL_TEXTURE_2D_MULTISAMPLE : t->couches > 1 ? GL_TEXTURE_2D_ARRAY : GL_TEXTURE_2D;
	G(glCreateTextures)(r->cible, 1, &r->id);
	if (r->cible == GL_TEXTURE_2D_MULTISAMPLE) G(glTextureStorage2DMultisample)(r->id, t->ech, interne, t->w, t->h, 1);
	else if (r->cible == GL_TEXTURE_1D) G(glTextureStorage1D)(r->id, t->mips, interne, t->w);
	else if (r->cible == GL_TEXTURE_1D_ARRAY) G(glTextureStorage2D)(r->id, t->mips, interne, t->w, t->couches);
	else if (r->cible == GL_TEXTURE_3D || r->cible == GL_TEXTURE_2D_ARRAY || r->cible == GL_TEXTURE_CUBE_MAP_ARRAY) G(glTextureStorage3D)(r->id, t->mips, interne, t->w, t->h, t->couches);
	else G(glTextureStorage2D)(r->id, t->mips, interne, t->w, t->h);
	if (t->format == 65) { GLint s[4] = {GL_ZERO, GL_ZERO, GL_ZERO, GL_RED}; G(glTextureParameteriv)(r->id, GL_TEXTURE_SWIZZLE_RGBA, s); } // A8
	if (init) {
		unsigned couches = dim == 4 ? 1 : t->couches;
		for (unsigned c = 0; c < couches; c++) for (unsigned m = 0; m < t->mips; m++) {
			const Init *i = &init[c * t->mips + m];
			televerse(r, m, c, 0, 0, 0, cote(t->w, m), dim == 2 ? 1 : cote(t->h, m), dim == 4 ? cote(t->couches, m) : 1, i->p, i->pas ? i->pas : pas_ligne(f, cote(t->w, m)), i->tranche);
		}
	}
	cree_fini(d);
	*out = r;
	return S_OK;
}
static WINAPI HR dev_CreateTexture2D(Device *d, const Tex2DDesc *desc, const Init *init, Res **out) { return desc ? texture(d, 3, desc, init, out) : E_INVALIDARG; }
static WINAPI HR dev_CreateTexture1D(Device *d, const unsigned *v, const Init *init, Res **out) {
	Tex2DDesc t = {.w = v[0], .h = 1, .mips = v[1], .couches = v[2], .format = v[3], .usage = v[4], .bind = v[5], .cpu = v[6], .misc = v[7], .ech = 1};
	return texture(d, 2, &t, init, out);
}
static WINAPI HR dev_CreateTexture3D(Device *d, const unsigned *v, const Init *init, Res **out) {
	Tex2DDesc t = {.w = v[0], .h = v[1], .couches = v[2], .mips = v[3], .format = v[4], .usage = v[5], .bind = v[6], .cpu = v[7], .misc = v[8], .ech = 1};
	return texture(d, 4, &t, init, out);
}

// --- vues ----------------------------------------------------------------------------------------------
struct View { Com o; int genre; Res *r; GLuint id; GLenum cible; unsigned format, mip, couche, ncouches; unsigned desc[8]; };
static void vue_fin(Com *o) {
	View *v = (View *)o;
	if (v->id && v->r->dim != 1 && v->id != v->r->id) { entre(o->dev, false); G(glDeleteTextures)(1, &v->id); }
	else if (v->id && v->r->dim == 1) { entre(o->dev, false); G(glDeleteTextures)(1, &v->id); }
}
static WINAPI void view_GetResource(View *v, Res **r) { *r = v->r; retient(v->r); }
static WINAPI void view_GetDesc(View *v, unsigned *d) { memcpy(d, v->desc, v->genre == 0 ? 24 : v->genre == 1 || v->genre == 3 ? 20 : 24); }
static View *vue(Device *d, int genre, Res *r, void *const *vt, uint32_t iid) {
	View *v = objet(sizeof *v, vt, iid, d, vue_fin);
	v->genre = genre; v->r = r; v->id = r->id; v->cible = r->cible; v->ncouches = 1;
	v->format = r->dim == 1 ? 0 : r->td.format;
	retient(r); v->o.garde = &r->o;
	return v;
}
// D3D11_SHADER_RESOURCE_VIEW_DESC : format, forme (1 tampon, 4 2D, 5 2D array, 9 cube...), puis les bornes
static WINAPI HR dev_CreateShaderResourceView(Device *d, Res *r, const unsigned *desc, View **out) {
	if (!r) return E_INVALIDARG;
	if (!out) return S_FALSE;
	entre(d, false);
	View *v = vue(d, 0, r, vt_ID3D11ShaderResourceView, 0xb0e06fe0);
	unsigned forme = 0, a = 0, b = ~0u, c = 0, n = 0;
	if (desc) { memcpy(v->desc, desc, 24); if (desc[0]) v->format = desc[0]; forme = desc[1]; a = desc[2]; b = desc[3]; c = desc[4]; n = desc[5]; }
	else {
		v->desc[0] = v->format;
		v->desc[1] = r->dim == 1 ? 1 : r->dim == 2 ? 2 : r->dim == 4 ? 8 : r->td.misc & 4 ? 9 : r->td.ech > 1 ? 6 : r->td.couches > 1 ? 5 : 4;
		v->desc[3] = r->td.mips; v->desc[5] = r->td.couches;
		n = r->td.couches;
	}
	if (r->dim == 1 && r->bd.misc & 0x60 && (v->format == 0 || forme == 11)) { // tampon structure ou brut : liaison directe
		unsigned pas = r->bd.misc & 0x40 ? r->bd.pas : 4;
		v->cible = GL_SHADER_STORAGE_BUFFER;
		v->couche = a * pas;
		v->ncouches = desc ? b * pas : r->bd.octets;
	} else if (r->dim == 1) { // tampon type : a = premier element, b = nombre
		const Fmt *f = fmt(v->format);
		if (!f) { lache(v); return E_INVALIDARG; }
		G(glCreateTextures)(GL_TEXTURE_BUFFER, 1, &v->id);
		G(glTextureBufferRange)(v->id, f->interne, r->id, (GLintptr)a * f->octets, (GLsizeiptr)b * f->octets);
		v->cible = GL_TEXTURE_BUFFER;
	} else {
		const Fmt *f = fmt(v->format);
		GLenum interne = f ? f->interne : r->f->interne;
		bool profond = r->td.bind & 0x40;
		if (profond) interne = r->td.format == 39 ? GL_DEPTH_COMPONENT32F : r->td.format == 53 ? GL_DEPTH_COMPONENT16 : r->td.format == 19 ? GL_DEPTH32F_STENCIL8 : r->f->interne;
		if (b == ~0u || a + b > r->td.mips) b = r->td.mips - imin(a, r->td.mips - 1);
		bool tout = a == 0 && b == r->td.mips && (interne == r->f->interne || profond) && !(forme == 5 && (c || n != r->td.couches));
		if (!tout && !(r->td.ech > 1)) {
			unsigned couches = r->cible == GL_TEXTURE_2D_ARRAY ? (n == ~0u || !n ? r->td.couches - c : n) : r->cible == GL_TEXTURE_CUBE_MAP ? 6 : 1;
			G(glGenTextures)(1, &v->id);
			G(glTextureView)(v->id, r->cible, r->id, interne, a, b, r->cible == GL_TEXTURE_2D_ARRAY ? c : 0, couches);
		}
		if (v->format == 65 && v->id != r->id) { GLint s[4] = {GL_ZERO, GL_ZERO, GL_ZERO, GL_RED}; G(glTextureParameteriv)(v->id, GL_TEXTURE_SWIZZLE_RGBA, s); }
		if (v->format == 46 || v->format == 45) G(glTextureParameteri)(v->id, GL_DEPTH_STENCIL_TEXTURE_MODE, GL_DEPTH_COMPONENT);
	}
	cree_fini(d);
	*out = v;
	return S_OK;
}
// RTV : format, forme (4 = 2D, 5 = 2D array...), mip, premiere couche, nombre ; DSV : format, forme (3 = 2D), drapeaux, mip...
static WINAPI HR dev_CreateRenderTargetView(Device *d, Res *r, const unsigned *desc, View **out) {
	if (!r || r->dim == 1) return E_INVALIDARG;
	if (!out) return S_FALSE;
	entre(d, false);
	View *v = vue(d, 1, r, vt_ID3D11RenderTargetView, 0xdfdba067);
	if (desc) {
		memcpy(v->desc, desc, 20);
		if (desc[0]) v->format = desc[0];
		if (desc[1] == 4 || desc[1] == 5 || desc[1] == 8 || desc[1] == 2) v->mip = desc[2];
		if (desc[1] == 5 || desc[1] == 8) { v->couche = desc[3]; v->ncouches = desc[4]; }
		if (desc[1] == 7) v->couche = desc[2];
	} else { v->desc[0] = v->format; v->desc[1] = r->dim == 4 ? 8 : r->td.ech > 1 ? 6 : 4; }
	const Fmt *f = fmt(v->format);
	if (f && r->f && f->interne != r->f->interne && r->td.ech <= 1) { // vue sRGB d'une image lineaire
		G(glGenTextures)(1, &v->id);
		G(glTextureView)(v->id, r->cible, r->id, f->interne, 0, r->td.mips, 0, r->cible == GL_TEXTURE_2D ? 1 : r->td.couches);
	}
	cree_fini(d);
	*out = v;
	return S_OK;
}
static WINAPI HR dev_CreateDepthStencilView(Device *d, Res *r, const unsigned *desc, View **out) {
	if (!r || r->dim == 1) return E_INVALIDARG;
	if (!out) return S_FALSE;
	View *v = vue(d, 2, r, vt_ID3D11DepthStencilView, 0x9fdac92a);
	if (desc) {
		memcpy(v->desc, desc, 24);
		if (desc[0]) v->format = desc[0];
		if (desc[1] == 3 || desc[1] == 4) v->mip = desc[3];
		if (desc[1] == 4) v->couche = desc[4];
	} else { v->desc[0] = v->format; v->desc[1] = r->td.ech > 1 ? 5 : 3; }
	*out = v;
	return S_OK;
}

// UAV : format, forme (1 tampon, 2 1D, 4 2D, 5 2D array, 8 3D), puis premier element/mip, nombre/premiere couche, drapeaux
static WINAPI HR dev_CreateUnorderedAccessView(Device *d, Res *r, const unsigned *desc, View **out) {
	if (!r) return E_INVALIDARG;
	if (!out) return S_FALSE;
	entre(d, false);
	View *v = vue(d, 3, r, vt_ID3D11UnorderedAccessView, 0x28acf509);
	if (desc) { memcpy(v->desc, desc, 20); if (desc[0]) v->format = desc[0]; }
	else { v->desc[0] = v->format; v->desc[1] = r->dim == 1 ? 1 : r->dim == 2 ? 2 : r->dim == 4 ? 8 : r->td.couches > 1 ? 5 : 4; v->desc[3] = r->dim == 1 ? 0 : r->td.couches; }
	if (r->dim == 1) {
		const Fmt *f = v->format ? fmt(v->format) : NULL;
		unsigned pas = r->bd.misc & 0x40 ? r->bd.pas : f ? f->octets : 4;
		bool brut = r->bd.misc & 0x40 || !v->format || (desc && desc[4] & 1);
		v->couche = desc ? desc[2] * pas : 0;
		v->ncouches = desc ? desc[3] * pas : r->bd.octets;
		if (brut) v->cible = GL_SHADER_STORAGE_BUFFER;
		else {
			if (!f) { lache(v); return E_INVALIDARG; }
			G(glCreateTextures)(GL_TEXTURE_BUFFER, 1, &v->id);
			G(glTextureBufferRange)(v->id, f->interne, r->id, v->couche, v->ncouches);
			v->cible = GL_TEXTURE_BUFFER;
		}
	} else {
		if (desc) v->mip = desc[2];
		if (desc && desc[1] == 5) { v->couche = desc[3]; v->ncouches = desc[4]; }
	}
	cree_fini(d);
	*out = v;
	return S_OK;
}

// --- shaders, disposition des sommets, etats -----------------------------------------------------------
struct Sh { Com o; Shader s; GLuint id, prog; }; // prog : shader de calcul lie
typedef struct { const char *nom; unsigned index, format, slot, offset, classe, pas; } ElemDesc;
struct Layout { Com o; int n; struct { char nom[24]; unsigned index, format, slot, offset, classe, pas; } e[32]; };
struct Sampler { Com o; GLuint id; bool mips; unsigned desc[13]; };
struct Raster { Com o; unsigned fill, cull, ccw; int biais; float borne, pente; unsigned clip, ciseau, multi, aa; };
typedef struct { unsigned actif, src, dst, op, srca, dsta, opa; uint8_t masque, pad[3]; } CibleMelange;
struct Blend { Com o; unsigned couverture, independant; CibleMelange rt[8]; };
typedef struct { unsigned echec, zechec, passe, fonction; } Face;
struct Depth { Com o; unsigned test, ecrit, fonction, pochoir; uint8_t lire, ecrire, pad[2]; Face devant, derriere; };
static void sh_fin(Com *o) {
	Sh *s = (Sh *)o;
	Device *d = o->dev;
	entre(d, true);
	for (Prog **p = &d->progs; *p;) {
		if ((*p)->vs == s || (*p)->gs == s || (*p)->ps == s) { Prog *x = *p; *p = x->next; G(glDeleteProgram)(x->p); free(x); }
		else p = &(*p)->next;
	}
	if (s->id) G(glDeleteShader)(s->id);
	if (s->prog) G(glDeleteProgram)(s->prog);
	shader_libere(&s->s);
}
static HR shader(Device *d, const void *code, size_t n, int type, void *const *vt, uint32_t iid, Sh **out) {
	Sh *s = objet(sizeof *s, vt, iid, d, NULL);
	if (!code || !dxbc_traduit(code, n, &s->s) || s->s.type != type) { free(s); return E_INVALIDARG; }
	if (!out) { shader_libere(&s->s); free(s); return S_FALSE; }
	entre(d, false);
	s->id = gl_compile(type == 1 ? GL_VERTEX_SHADER : type == 2 ? GL_GEOMETRY_SHADER : type == 5 ? GL_COMPUTE_SHADER : GL_FRAGMENT_SHADER, s->s.glsl);
	s->o.fin = sh_fin;
	cree_fini(d);
	*out = s;
	return S_OK;
}
static WINAPI HR dev_CreateVertexShader(Device *d, const void *c, size_t n, void *lien, Sh **out) { return shader(d, c, n, 1, vt_ID3D11VertexShader, 0x3b301d64, out); }
static WINAPI HR dev_CreatePixelShader(Device *d, const void *c, size_t n, void *lien, Sh **out) { return shader(d, c, n, 0, vt_ps, 0xea82e40d, out); }
static WINAPI HR dev_CreateGeometryShader(Device *d, const void *c, size_t n, void *lien, Sh **out) { return shader(d, c, n, 2, vt_ps, 0x38325b96, out); }
static WINAPI HR dev_CreateComputeShader(Device *d, const void *c, size_t n, void *lien, Sh **out) { return shader(d, c, n, 5, vt_ps, 0x4f5b196e, out); }
static WINAPI HR dev_CreateInputLayout(Device *d, const ElemDesc *e, unsigned n, const void *code, size_t taille, Layout **out) {
	if (!e || n > 32) return E_INVALIDARG;
	if (!out) return S_FALSE;
	Layout *l = objet(sizeof *l, vt_ID3D11InputLayout, 0xe4819ddc, d, NULL);
	unsigned fin[16] = {0};
	l->n = n;
	for (unsigned i = 0; i < n; i++) {
		snprintf(l->e[i].nom, sizeof l->e[i].nom, "%s", e[i].nom);
		l->e[i].index = e[i].index; l->e[i].format = e[i].format; l->e[i].slot = e[i].slot & 15; l->e[i].classe = e[i].classe; l->e[i].pas = e[i].pas;
		const Fmt *f = fmt(e[i].format);
		l->e[i].offset = e[i].offset == ~0u ? (fin[e[i].slot & 15] + 3) & ~3u : e[i].offset;
		fin[e[i].slot & 15] = l->e[i].offset + (f ? f->octets : 0);
	}
	*out = l;
	return S_OK;
}
static GLint adresse(unsigned a) { static const GLint m[] = {0, GL_REPEAT, GL_MIRRORED_REPEAT, GL_CLAMP_TO_EDGE, GL_CLAMP_TO_BORDER, GL_MIRROR_CLAMP_TO_EDGE}; return m[a >= 1 && a <= 5 ? a : 3]; }
static void samp_fin(Com *o) { entre(o->dev, false); G(glDeleteSamplers)(1, &((Sampler *)o)->id); }
static WINAPI HR dev_CreateSamplerState(Device *d, const unsigned *v, Sampler **out) {
	if (!v) return E_INVALIDARG;
	if (!out) return S_FALSE;
	entre(d, false);
	Sampler *s = objet(sizeof *s, vt_ID3D11SamplerState, 0xda6fea51, d, samp_fin);
	memcpy(s->desc, v, 52);
	float biais, bord[4], mn, mx;
	memcpy(&biais, &v[4], 4); memcpy(bord, &v[7], 16); memcpy(&mn, &v[11], 4); memcpy(&mx, &v[12], 4);
	unsigned f = v[0], aniso = (f & 0x55) == 0x55;
	G(glCreateSamplers)(1, &s->id);
	G(glSamplerParameteri)(s->id, GL_TEXTURE_MIN_FILTER, f & 0x10 ? (f & 1 ? GL_LINEAR_MIPMAP_LINEAR : GL_LINEAR_MIPMAP_NEAREST) : (f & 1 ? GL_NEAREST_MIPMAP_LINEAR : GL_NEAREST_MIPMAP_NEAREST));
	G(glSamplerParameteri)(s->id, GL_TEXTURE_MAG_FILTER, f & 4 ? GL_LINEAR : GL_NEAREST);
	G(glSamplerParameteri)(s->id, GL_TEXTURE_WRAP_S, adresse(v[1]));
	G(glSamplerParameteri)(s->id, GL_TEXTURE_WRAP_T, adresse(v[2]));
	G(glSamplerParameteri)(s->id, GL_TEXTURE_WRAP_R, adresse(v[3]));
	G(glSamplerParameterf)(s->id, GL_TEXTURE_LOD_BIAS, biais);
	G(glSamplerParameterf)(s->id, GL_TEXTURE_MIN_LOD, mn);
	G(glSamplerParameterf)(s->id, GL_TEXTURE_MAX_LOD, mx);
	G(glSamplerParameterfv)(s->id, GL_TEXTURE_BORDER_COLOR, bord);
	if (aniso && v[5] > 1) G(glSamplerParameterf)(s->id, GL_TEXTURE_MAX_ANISOTROPY, v[5] > 16 ? 16 : v[5]);
	if (f & 0x80) {
		G(glSamplerParameteri)(s->id, GL_TEXTURE_COMPARE_MODE, GL_COMPARE_REF_TO_TEXTURE);
		G(glSamplerParameteri)(s->id, GL_TEXTURE_COMPARE_FUNC, 0x200 + (v[6] - 1));
	}
	cree_fini(d);
	*out = s;
	return S_OK;
}
#define ETAT(nom, type, vt, iid, taille) static WINAPI HR dev_Create##nom(Device *d, const void *desc, type **out) { \
	if (!desc) return E_INVALIDARG; \
	if (!out) return S_FALSE; \
	type *s = objet(sizeof *s, vt, iid, d, NULL); \
	memcpy((char *)s + sizeof(Com), desc, taille); \
	*out = s; \
	return S_OK; }
ETAT(RasterizerState, Raster, vt_ID3D11RasterizerState, 0x9bb4ab81, 40)
ETAT(BlendState, Blend, vt_ID3D11BlendState, 0x75b68faa, 264)
ETAT(DepthStencilState, Depth, vt_ID3D11DepthStencilState, 0x03823efb, 52)
static WINAPI void state_GetDesc(Com *o, void *d) {
	memcpy(d, (char *)o + sizeof(Com), o->vt == (void *const *)vt_ID3D11RasterizerState ? 40 : o->vt == (void *const *)vt_ID3D11BlendState ? 264 : 52);
}
static WINAPI void samp_GetDesc(Sampler *s, void *d) { memcpy(d, s->desc, 52); }
typedef struct { Com o; unsigned genre, misc; } Query;
static WINAPI HR dev_CreateQuery(Device *d, const unsigned *desc, Query **out) {
	if (!out) return S_FALSE;
	Query *q = objet(sizeof *q, vt_ID3D11Query, 0xd6c00747, d, NULL);
	q->genre = desc[0]; q->misc = desc[1];
	*out = q;
	return S_OK;
}
static WINAPI unsigned q_GetDataSize(Query *q) { return q->genre == 0 ? 4 : q->genre == 3 ? 16 : 8; }
static WINAPI void q_GetDesc(Query *q, unsigned *d) { d[0] = q->genre; d[1] = q->misc; }

// --- peripherique ---------------------------------------------------------------------------------------
static WINAPI HR dev_QueryInterface(Device *d, const Guid *g, void **out);
static WINAPI int dev_GetFeatureLevel(Device *d) { return d->niveau; }
static WINAPI unsigned dev_GetCreationFlags(Device *d) { return 0; }
static WINAPI HR dev_GetDeviceRemovedReason(Device *d) { return S_OK; }
static WINAPI void dev_GetImmediateContext(Device *d, Com **c) { *c = d->ctx; retient(&d->o); }
static WINAPI unsigned dev_GetExceptionMode(Device *d) { return 0; }
static WINAPI HR dev_CheckFormatSupport(Device *d, unsigned f, unsigned *out) {
	const Fmt *m = fmt(f);
	if (!m) { *out = 0; return E_FAIL; }
	unsigned s = 0x1 | 0x10 | 0x20 | 0x40 | 0x100 | 0x200 | 0x800; // tampon, 1D, 2D, 3D, cube, lecture, echantillonnage
	if (m->bloc == 1) s |= 0x2 | 0x4000 | 0x8000 | 0x1000 | 0x200000;
	if (format_profondeur(f)) s |= 0x10000;
	if (f == 57 || f == 42) s |= 0x4;
	*out = s;
	return S_OK;
}
static WINAPI HR dev_CheckMultisampleQualityLevels(Device *d, unsigned f, unsigned n, unsigned *out) { *out = n == 1 || n == 2 || n == 4 ? 1 : 0; return S_OK; }
static WINAPI HR dev_CheckFeatureSupport(Device *d, int quoi, void *p, unsigned n) {
	if (!p) return E_INVALIDARG;
	memset(p, 0, n);
	if (quoi == 0 && n >= 8) { ((int *)p)[0] = 1; ((int *)p)[1] = 1; return S_OK; } // fils : creations concurrentes, listes de commandes non
	if (quoi == 4 && n >= 4) return S_OK;
	return quoi == 1 || quoi == 8 || quoi == 3 ? S_OK : E_INVALIDARG;
}

// --- contexte immediat -----------------------------------------------------------------------------------
typedef struct { Com o; } Context;
#define DEV Device *d = c->o.dev
#define ETATD Etat *e = &((Device *)c->o.dev)->e
static WINAPI uint32_t ctx_AddRef(Context *c) { retient(c->o.dev); return ((Device *)c->o.dev)->o.ref; }
static WINAPI uint32_t ctx_Release(Context *c) { uint32_t n = ((Device *)c->o.dev)->o.ref - 1; lache(c->o.dev); return n; }
static void pose(void *slot, void *o) { Com **s = slot; if (*s == o) return; retient(o); lache(*s); *s = o; }
static WINAPI void ctx_IASetInputLayout(Context *c, Layout *l) { ETATD; pose(&e->layout, l); }
static WINAPI void ctx_IASetVertexBuffers(Context *c, unsigned s, unsigned n, Res **b, const unsigned *pas, const unsigned *off) {
	ETATD;
	for (unsigned i = 0; i < n && s + i < 16; i++) { pose(&e->vb[s + i].r, b ? b[i] : NULL); e->vb[s + i].pas = pas ? pas[i] : 0; e->vb[s + i].off = off ? off[i] : 0; }
}
static WINAPI void ctx_IASetIndexBuffer(Context *c, Res *b, unsigned f, unsigned off) { ETATD; pose(&e->ib, b); e->ib_fmt = f; e->ib_off = off; }
static WINAPI void ctx_IASetPrimitiveTopology(Context *c, unsigned t) { ((Device *)c->o.dev)->e.topologie = t; }
static WINAPI void ctx_VSSetShader(Context *c, Sh *s, void *const *cls, unsigned n) { ETATD; pose(&e->vs, s); }
static WINAPI void ctx_PSSetShader(Context *c, Sh *s, void *const *cls, unsigned n) { ETATD; pose(&e->ps, s); }
#define ETAGE(X, k) \
	static WINAPI void ctx_##X##SetConstantBuffers(Context *c, unsigned s, unsigned n, Res **b) { ETATD; for (unsigned i = 0; i < n && s + i < 14; i++) pose(&e->cb[k][s + i], b ? b[i] : NULL); } \
	static WINAPI void ctx_##X##SetShaderResources(Context *c, unsigned s, unsigned n, View **v) { ETATD; for (unsigned i = 0; i < n && s + i < 64; i++) pose(&e->srv[k][s + i], v ? v[i] : NULL); } \
	static WINAPI void ctx_##X##SetSamplers(Context *c, unsigned s, unsigned n, Sampler **v) { ETATD; for (unsigned i = 0; i < n && s + i < 16; i++) pose(&e->samp[k][s + i], v ? v[i] : NULL); }
ETAGE(VS, 0)
ETAGE(PS, 1)
ETAGE(GS, 2)
ETAGE(CS, 3)
static WINAPI void ctx_GSSetShader(Context *c, Sh *s, void *const *cls, unsigned n) { ETATD; pose(&e->gs, s); }
static WINAPI void ctx_CSSetShader(Context *c, Sh *s, void *const *cls, unsigned n) { ETATD; pose(&e->cs, s); }
static WINAPI void ctx_CSSetUnorderedAccessViews(Context *c, unsigned s, unsigned n, View **v, const unsigned *ini) {
	ETATD;
	for (unsigned i = 0; i < n && s + i < 8; i++) pose(&e->uav[s + i], v ? v[i] : NULL);
}
static WINAPI void ctx_OMSetRenderTargets(Context *c, unsigned n, View **rt, View *ds) {
	ETATD;
	for (unsigned i = 0; i < 8; i++) pose(&e->rtv[i], rt && i < n ? rt[i] : NULL);
	pose(&e->dsv, ds);
	e->nrtv = rt ? imin(n, 8) : 0;
}
static WINAPI void ctx_OMSetRenderTargetsAndUnorderedAccessViews(Context *c, unsigned n, View **rt, View *ds, unsigned s, unsigned nu, void *u, const unsigned *ini) {
	if (n != ~0u) ctx_OMSetRenderTargets(c, n, rt, ds);
}
static WINAPI void ctx_OMSetBlendState(Context *c, Blend *b, const float *f, unsigned masque) {
	ETATD;
	pose(&e->blend, b);
	for (int i = 0; i < 4; i++) e->facteur[i] = f ? f[i] : 1;
	e->masque_ech = masque;
}
static WINAPI void ctx_OMSetDepthStencilState(Context *c, Depth *s, unsigned ref) { ETATD; pose(&e->depth, s); e->ref = ref; }
static WINAPI void ctx_RSSetState(Context *c, Raster *r) { ETATD; pose(&e->raster, r); }
static WINAPI void ctx_RSSetViewports(Context *c, unsigned n, const float *v) { ETATD; e->nvp = n; if (n) memcpy(e->vp, v, 24); }
static WINAPI void ctx_RSSetScissorRects(Context *c, unsigned n, const int *r) { ETATD; e->nsc = n; if (n) memcpy(e->sc, r, 16); }

static void attache(GLuint fbo, GLenum point, View *v) {
	if (!v) { G(glNamedFramebufferTexture)(fbo, point, 0, 0); return; }
	if (v->r->cible == GL_TEXTURE_2D || v->r->cible == GL_TEXTURE_2D_MULTISAMPLE || v->r->cible == GL_TEXTURE_1D) G(glNamedFramebufferTexture)(fbo, point, v->id, v->mip);
	else G(glNamedFramebufferTextureLayer)(fbo, point, v->id, v->mip, v->couche);
}
static GLuint framebuffer(Device *d) {
	Etat *e = &d->e;
	if (!d->fbo) G(glCreateFramebuffers)(1, &d->fbo);
	GLenum bufs[8];
	for (int i = 0; i < 8; i++) {
		attache(d->fbo, GL_COLOR_ATTACHMENT0 + i, e->rtv[i]);
		bufs[i] = e->rtv[i] ? GL_COLOR_ATTACHMENT0 + i : GL_NONE;
	}
	G(glNamedFramebufferDrawBuffers)(d->fbo, 8, bufs);
	G(glNamedFramebufferTexture)(d->fbo, GL_DEPTH_STENCIL_ATTACHMENT, 0, 0);
	if (e->dsv) {
		unsigned f = e->dsv->r->td.format;
		attache(d->fbo, f == 44 || f == 45 || f == 46 || f == 19 || f == 20 ? GL_DEPTH_STENCIL_ATTACHMENT : GL_DEPTH_ATTACHMENT, e->dsv);
	}
	return d->fbo;
}
static void facteur_melange(unsigned f, GLenum *o, bool alpha) {
	static const GLenum m[] = {0, GL_ZERO, GL_ONE, GL_SRC_COLOR, GL_ONE_MINUS_SRC_COLOR, GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_DST_ALPHA, GL_ONE_MINUS_DST_ALPHA,
		GL_DST_COLOR, GL_ONE_MINUS_DST_COLOR, GL_SRC_ALPHA_SATURATE, 0, 0, GL_CONSTANT_COLOR, GL_ONE_MINUS_CONSTANT_COLOR, GL_SRC1_COLOR, GL_ONE_MINUS_SRC1_COLOR, GL_SRC1_ALPHA, GL_ONE_MINUS_SRC1_ALPHA};
	*o = f < 20 && (m[f] || f == 1) ? m[f] : GL_ONE;
}
static const GLenum operation[] = {0, GL_FUNC_ADD, GL_FUNC_SUBTRACT, GL_FUNC_REVERSE_SUBTRACT, GL_MIN, GL_MAX};
static void etats(Device *d) {
	Etat *e = &d->e;
	// trame
	Raster *r = e->raster;
	unsigned cull = r ? r->cull : 3;
	if (cull == 1) G(glDisable)(GL_CULL_FACE); else { G(glEnable)(GL_CULL_FACE); G(glCullFace)(cull == 2 ? GL_FRONT : GL_BACK); }
	G(glFrontFace)(r && r->ccw ? GL_CCW : GL_CW);
	G(glPolygonMode)(GL_FRONT_AND_BACK, r && r->fill == 2 ? GL_LINE : GL_FILL);
	if (r && (r->biais || r->pente != 0)) { G(glEnable)(GL_POLYGON_OFFSET_FILL); G(glPolygonOffset)(r->pente, r->biais); } else G(glDisable)(GL_POLYGON_OFFSET_FILL);
	if (r && !r->clip) G(glEnable)(GL_DEPTH_CLAMP); else G(glDisable)(GL_DEPTH_CLAMP);
	if (r && r->ciseau) {
		G(glEnable)(GL_SCISSOR_TEST);
		if (e->nsc) G(glScissor)(e->sc[0], e->sc[1], imax(0, e->sc[2] - e->sc[0]), imax(0, e->sc[3] - e->sc[1]));
		else G(glScissor)(0, 0, 0, 0);
	} else G(glDisable)(GL_SCISSOR_TEST);
	G(glViewportIndexedf)(0, e->vp[0], e->vp[1], e->nvp ? e->vp[2] : 0, e->nvp ? e->vp[3] : 0);
	G(glDepthRange)(e->vp[4], e->vp[5]);
	// profondeur et pochoir
	Depth *z = e->depth;
	bool test = z ? z->test : true;
	if (test && e->dsv) { G(glEnable)(GL_DEPTH_TEST); G(glDepthFunc)(z ? 0x200 + z->fonction - 1 : GL_LESS); } else G(glDisable)(GL_DEPTH_TEST);
	G(glDepthMask)(!z || z->ecrit);
	if (z && z->pochoir && e->dsv) {
		G(glEnable)(GL_STENCIL_TEST);
		static const GLenum op[] = {0, GL_KEEP, GL_ZERO, GL_REPLACE, GL_INCR, GL_DECR, GL_INVERT, GL_INCR_WRAP, GL_DECR_WRAP};
		for (int k = 0; k < 2; k++) {
			Face *f = k ? &z->derriere : &z->devant;
			G(glStencilFuncSeparate)(k ? GL_BACK : GL_FRONT, 0x200 + f->fonction - 1, e->ref, z->lire);
			G(glStencilOpSeparate)(k ? GL_BACK : GL_FRONT, op[f->echec % 9], op[f->zechec % 9], op[f->passe % 9]);
		}
		G(glStencilMask)(z->ecrire);
	} else G(glDisable)(GL_STENCIL_TEST);
	// melange
	Blend *b = e->blend;
	for (int i = 0; i < 8; i++) {
		CibleMelange *m = b ? &b->rt[b->independant ? i : 0] : NULL;
		unsigned masque = m ? m->masque : 15;
		G(glColorMaski)(i, masque & 1, masque >> 1 & 1, masque >> 2 & 1, masque >> 3 & 1);
		if (m && m->actif) {
			GLenum s, t, sa, ta;
			facteur_melange(m->src, &s, false); facteur_melange(m->dst, &t, false); facteur_melange(m->srca, &sa, true); facteur_melange(m->dsta, &ta, true);
			G(glEnablei)(GL_BLEND, i);
			G(glBlendFuncSeparatei)(i, s, t, sa, ta);
			G(glBlendEquationSeparatei)(i, operation[m->op % 6], operation[m->opa % 6]);
		} else G(glDisablei)(GL_BLEND, i);
	}
	G(glBlendColor)(e->facteur[0], e->facteur[1], e->facteur[2], e->facteur[3]);
	G(glSampleMaski)(0, e->masque_ech);
	if (b && b->couverture) G(glEnable)(GL_SAMPLE_ALPHA_TO_COVERAGE); else G(glDisable)(GL_SAMPLE_ALPHA_TO_COVERAGE);
}
static GLuint programme(Device *d, Sh *vs, Sh *gs, Sh *ps) {
	for (Prog *p = d->progs; p; p = p->next) if (p->vs == vs && p->gs == gs && p->ps == ps) return p->p;
	Prog *p = calloc(1, sizeof *p);
	p->vs = vs; p->gs = gs; p->ps = ps;
	if (!ps && !d->vide_ps) d->vide_ps = gl_compile(GL_FRAGMENT_SHADER, "#version 450 core\nvoid main() {}\n");
	p->p = gl_lie3(vs->id, gs ? gs->id : 0, ps ? ps->id : d->vide_ps);
	p->next = d->progs; d->progs = p;
	return p->p;
}
static void liaisons(Device *d, Sh *s, int etage) {
	Etat *e = &d->e;
	for (int i = 0; i < 14; i++) {
		if (!s->s.cb[i]) continue;
		Res *b = e->cb[etage][i];
		G(glBindBufferBase)(GL_UNIFORM_BUFFER, (etage == 1 ? 14 : etage == 2 ? 28 : 0) + i, b ? b->id : 0);
	}
	for (int t = 0; t < 24; t++) {
		if (!(s->s.srv_tampons >> t & 1)) continue;
		View *v = e->srv[etage][t];
		if (v && v->cible == GL_SHADER_STORAGE_BUFFER) G(glBindBufferRange)(GL_SHADER_STORAGE_BUFFER, 8 + t, v->r->id, v->couche, v->ncouches);
		else G(glBindBufferBase)(GL_SHADER_STORAGE_BUFFER, 8 + t, 0);
	}
	for (int i = 0; i < s->s.npaire; i++) {
		int unite = (etage == 0 ? 16 : etage == 2 ? 48 : 0) + i, t = s->s.paire[i].t, sm = s->s.paire[i].s;
		View *v = t < 64 ? e->srv[etage][t] : NULL;
		G(glBindTextureUnit)(unite, v && v->cible != GL_SHADER_STORAGE_BUFFER ? v->id : 0);
		Sampler *sp = sm < 16 ? e->samp[etage][sm] : NULL;
		static GLuint defaut;
		if (!sp && sm < 16) { // etat par defaut de D3D11 : lineaire, borne aux bords
			if (!defaut) {
				G(glCreateSamplers)(1, &defaut);
				G(glSamplerParameteri)(defaut, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
				G(glSamplerParameteri)(defaut, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
				G(glSamplerParameteri)(defaut, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
			}
		}
		G(glBindSampler)(unite, sp ? sp->id : sm < 16 ? defaut : 0);
	}
}
// Met tout l'etat en place avant un dessin ; faux s'il n'y a rien a dessiner.
static bool prepare(Context *c, GLenum *mode) {
	DEV;
	Etat *e = &d->e;
	entre(d, true);
	static const GLenum modes[] = {0, GL_POINTS, GL_LINES, GL_LINE_STRIP, GL_TRIANGLES, GL_TRIANGLE_STRIP, 0, 0, 0, 0, GL_LINES_ADJACENCY, GL_LINE_STRIP_ADJACENCY, GL_TRIANGLES_ADJACENCY, GL_TRIANGLE_STRIP_ADJACENCY};
	if (!e->vs || e->topologie < 1 || e->topologie > 13) return false;
	*mode = modes[e->topologie];
	G(glBindFramebuffer)(GL_DRAW_FRAMEBUFFER, framebuffer(d));
	etats(d);
	G(glUseProgram)(programme(d, e->vs, e->gs, e->ps));
	if (!d->vao) G(glCreateVertexArrays)(1, &d->vao);
	G(glBindVertexArray)(d->vao);
	Layout *l = e->layout;
	uint32_t actifs = 0;
	for (int i = 0; i < e->vs->s.nentree; i++) {
		const Semantique *s = &e->vs->s.entree[i];
		if (s->systeme || !l || s->registre >= 16) continue;
		for (int k = 0; k < l->n; k++) {
			if ((int)l->e[k].index != s->index || strcasecmp(l->e[k].nom, s->nom)) continue;
			int n, a = s->registre;
			GLenum t;
			bool norm, entier;
			Vb *v = &e->vb[l->e[k].slot];
			if (!v->r || !attribut(l->e[k].format, &n, &t, &norm, &entier)) break;
			if (entier && s->type != 3) G(glVertexAttribIFormat)(a, n, t, 0);
			else G(glVertexAttribFormat)(a, n, t, norm, 0);
			G(glVertexAttribBinding)(a, a);
			G(glBindVertexBuffer)(a, v->r->id, (GLintptr)v->off + l->e[k].offset + (l->e[k].classe == 1 ? 0 : (GLintptr)d->premier_sommet * v->pas), v->pas);
			G(glVertexBindingDivisor)(a, l->e[k].classe == 1 ? l->e[k].pas : 0);
			G(glEnableVertexAttribArray)(a);
			actifs |= 1u << a;
			break;
		}
	}
	for (int a = 0; a < 16; a++) if (!(actifs >> a & 1)) G(glDisableVertexAttribArray)(a);
	liaisons(d, e->vs, 0);
	if (e->ps) liaisons(d, e->ps, 1);
	if (e->gs) liaisons(d, e->gs, 2);
	return true;
}
static void indexe(Context *c, unsigned n, unsigned debut, int base, unsigned inst, unsigned premier) {
	GLenum m;
	Etat *e = &((Device *)c->o.dev)->e;
	if (!e->ib || !prepare(c, &m)) return;
	G(glBindBuffer)(GL_ELEMENT_ARRAY_BUFFER, e->ib->id);
	bool court = e->ib_fmt == 57;
	G(glEnable)(GL_PRIMITIVE_RESTART_FIXED_INDEX); // D3D11 : -1 coupe toujours une bande
	G(glDrawElementsInstancedBaseVertexBaseInstance)(m, n, court ? GL_UNSIGNED_SHORT : GL_UNSIGNED_INT, (void *)(uintptr_t)(e->ib_off + debut * (court ? 2 : 4)), inst, base, premier);
}
static void lineaire(Context *c, unsigned n, unsigned debut, unsigned inst, unsigned premier) {
	DEV;
	GLenum m;
	d->premier_sommet = debut;
	if (prepare(c, &m)) G(glDrawArraysInstancedBaseInstance)(m, 0, n, inst, premier);
	d->premier_sommet = 0;
}
static WINAPI void ctx_Draw(Context *c, unsigned n, unsigned s) { lineaire(c, n, s, 1, 0); }
static WINAPI void ctx_DrawInstanced(Context *c, unsigned n, unsigned inst, unsigned s, unsigned si) { lineaire(c, n, s, inst, si); }
static WINAPI void ctx_DrawIndexed(Context *c, unsigned n, unsigned s, int base) { indexe(c, n, s, base, 1, 0); }
static WINAPI void ctx_DrawIndexedInstanced(Context *c, unsigned n, unsigned inst, unsigned s, int base, unsigned si) { indexe(c, n, s, base, inst, si); }

// --- calcul ------------------------------------------------------------------------------------------------
static bool prepare_calcul(Device *d) {
	Etat *e = &d->e;
	Sh *s = e->cs;
	if (!s) return false;
	entre(d, true);
	if (!s->prog) { s->prog = G(glCreateProgram)(); G(glAttachShader)(s->prog, s->id); G(glLinkProgram)(s->prog); }
	G(glUseProgram)(s->prog);
	liaisons(d, s, 3);
	for (int u = 0; u < 8; u++) {
		View *v = e->uav[u];
		if (s->s.uav_tampons >> u & 1) {
			if (v && v->cible == GL_SHADER_STORAGE_BUFFER) G(glBindBufferRange)(GL_SHADER_STORAGE_BUFFER, u, v->r->id, v->couche, v->ncouches);
			else G(glBindBufferBase)(GL_SHADER_STORAGE_BUFFER, u, 0);
		}
		if (!(s->s.uav_images >> u & 1) || !v || v->cible == GL_SHADER_STORAGE_BUFFER) continue;
		const Fmt *f = fmt(v->format);
		char l = s->s.uav_lue[u];
		GLenum interne = l == 'i' ? GL_R32I : l == 'u' ? GL_R32UI : l == 'f' ? GL_R32F : f ? f->interne : GL_RGBA8;
		bool tout = v->cible == GL_TEXTURE_3D || (v->cible == GL_TEXTURE_2D_ARRAY && v->ncouches > 1);
		G(glBindImageTexture)(u, v->id, v->mip, tout, tout ? 0 : v->couche, GL_READ_WRITE, interne);
	}
	return true;
}
static WINAPI void ctx_Dispatch(Context *c, unsigned x, unsigned y, unsigned z) {
	DEV;
	if (!prepare_calcul(d)) return;
	G(glDispatchCompute)(x, y, z);
	G(glMemoryBarrier)(GL_ALL_BARRIER_BITS);
}
static WINAPI void ctx_DispatchIndirect(Context *c, Res *b, unsigned off) {
	DEV;
	if (!b || !prepare_calcul(d)) return;
	G(glBindBuffer)(GL_DISPATCH_INDIRECT_BUFFER, b->id);
	G(glDispatchComputeIndirect)(off);
	G(glMemoryBarrier)(GL_ALL_BARRIER_BITS);
}
static void efface_uav(Context *c, View *v, const void *val, bool reel) {
	if (!v) return;
	DEV;
	entre(d, true);
	if (v->r->dim == 1) G(glClearNamedBufferSubData)(v->r->id, GL_R32UI, v->couche, v->ncouches & ~3u, GL_RED_INTEGER, GL_UNSIGNED_INT, val);
	else {
		const Fmt *f = fmt(v->format);
		bool entier = f && (f->forme == 0x8D99 || f->forme == 0x8228 || f->forme == 0x8D94);
		G(glClearTexSubImage)(v->r->id, v->mip, 0, 0, v->r->dim == 4 ? 0 : v->couche, cote(v->r->td.w, v->mip), cote(v->r->td.h, v->mip),
			v->r->dim == 4 ? cote(v->r->td.couches, v->mip) : v->ncouches, entier ? GL_RGBA_INTEGER : GL_RGBA, reel ? GL_FLOAT : GL_UNSIGNED_INT, val);
	}
}
static WINAPI void ctx_ClearUnorderedAccessViewUint(Context *c, View *v, const unsigned *val) { efface_uav(c, v, val, false); }
static WINAPI void ctx_ClearUnorderedAccessViewFloat(Context *c, View *v, const float *val) { efface_uav(c, v, val, true); }

static void sans_ciseau(void) { G(glDisable)(GL_SCISSOR_TEST); }
static WINAPI void ctx_ClearRenderTargetView(Context *c, View *v, const float *col) {
	if (!v) return;
	DEV;
	entre(d, true);
	if (!d->fbo_lecture) G(glCreateFramebuffers)(1, &d->fbo_lecture);
	attache(d->fbo_lecture, GL_COLOR_ATTACHMENT0, v);
	G(glNamedFramebufferDrawBuffer)(d->fbo_lecture, GL_COLOR_ATTACHMENT0);
	G(glBindFramebuffer)(GL_DRAW_FRAMEBUFFER, d->fbo_lecture);
	sans_ciseau();
	G(glColorMaski)(0, 1, 1, 1, 1);
	const Fmt *f = fmt(v->format);
	if (f && (f->forme == 0x8D99 || f->forme == 0x8228 || f->forme == 0x8D94)) { GLint i[4] = {col[0], col[1], col[2], col[3]}; G(glClearBufferiv)(GL_COLOR, 0, i); }
	else G(glClearBufferfv)(GL_COLOR, 0, col);
	G(glNamedFramebufferTexture)(d->fbo_lecture, GL_COLOR_ATTACHMENT0, 0, 0);
}
static WINAPI void ctx_ClearDepthStencilView(Context *c, View *v, unsigned quoi, float z, unsigned s) {
	if (!v) return;
	DEV;
	entre(d, true);
	if (!d->fbo_lecture) G(glCreateFramebuffers)(1, &d->fbo_lecture);
	unsigned f = v->r->td.format;
	bool pochoir = f == 44 || f == 45 || f == 46 || f == 19 || f == 20;
	G(glNamedFramebufferDrawBuffer)(d->fbo_lecture, GL_NONE);
	G(glNamedFramebufferTexture)(d->fbo_lecture, GL_DEPTH_STENCIL_ATTACHMENT, 0, 0);
	attache(d->fbo_lecture, pochoir ? GL_DEPTH_STENCIL_ATTACHMENT : GL_DEPTH_ATTACHMENT, v);
	G(glBindFramebuffer)(GL_DRAW_FRAMEBUFFER, d->fbo_lecture);
	sans_ciseau();
	G(glDepthMask)(1); G(glStencilMask)(0xff);
	GLint ref = s & 0xff;
	if (quoi & 1) G(glClearBufferfv)(GL_DEPTH, 0, &z);
	if (quoi & 2 && pochoir) G(glClearBufferiv)(GL_STENCIL, 0, &ref);
	G(glNamedFramebufferTexture)(d->fbo_lecture, GL_DEPTH_STENCIL_ATTACHMENT, 0, 0);
}
static WINAPI void ctx_ClearState(Context *c) {
	ETATD;
	Etat vide = {.facteur = {1, 1, 1, 1}, .masque_ech = ~0u};
	for (int i = 0; i < 16; i++) lache(e->vb[i].r);
	for (int i = 0; i < 8; i++) lache(e->uav[i]);
	lache(e->gs); lache(e->cs);
	for (int k = 0; k < 4; k++) { for (int i = 0; i < 14; i++) lache(e->cb[k][i]); for (int i = 0; i < 64; i++) lache(e->srv[k][i]); for (int i = 0; i < 16; i++) lache(e->samp[k][i]); }
	for (int i = 0; i < 8; i++) lache(e->rtv[i]);
	lache(e->dsv); lache(e->layout); lache(e->ib); lache(e->vs); lache(e->ps); lache(e->blend); lache(e->raster); lache(e->depth);
	*e = vide;
}
static WINAPI void ctx_Flush(Context *c) { DEV; entre(d, true); G(glFlush)(); }
static WINAPI unsigned ctx_GetType(Context *c) { return 0; }
static WINAPI void ctx_GenerateMips(Context *c, View *v) { DEV; if (!v) return; entre(d, true); G(glGenerateTextureMipmap)(v->id); }
// --- transferts
static void taille_sous(const Res *r, unsigned sub, unsigned *niveau, unsigned *couche, unsigned *w, unsigned *h, unsigned *p) {
	*niveau = sub % r->td.mips; *couche = sub / r->td.mips;
	*w = cote(r->td.w, *niveau); *h = r->dim == 2 ? 1 : cote(r->td.h, *niveau); *p = r->dim == 4 ? cote(r->td.couches, *niveau) : 1;
}
static void lit_texture(Res *r, unsigned sub, uint8_t *o) {
	unsigned m, c, w, h, p;
	taille_sous(r, sub, &m, &c, &w, &h, &p);
	unsigned n = pas_ligne(r->f, w) * lignes(r->f, h) * p, z = r->dim == 4 ? 0 : c;
	G(glPixelStorei)(GL_PACK_ALIGNMENT, 1);
	G(glBindBuffer)(GL_PIXEL_PACK_BUFFER, 0);
	if (r->f->bloc > 1) G(glGetCompressedTextureSubImage)(r->id, m, 0, 0, z, w, h, p, n, o);
	else G(glGetTextureSubImage)(r->id, m, 0, r->cible == GL_TEXTURE_1D_ARRAY ? c : 0, r->cible == GL_TEXTURE_1D_ARRAY ? 0 : z, w, h, p, r->f->forme, r->f->type, n, o);
}
static WINAPI HR ctx_Map(Context *c, Res *r, unsigned sub, unsigned type, unsigned drapeaux, Mapped *out) {
	DEV;
	if (!r || !out) return E_INVALIDARG;
	entre(d, true);
	if (r->dim == 1) {
		GLbitfield a = type == 1 ? GL_MAP_READ_BIT : type == 3 ? GL_MAP_READ_BIT | GL_MAP_WRITE_BIT : GL_MAP_WRITE_BIT;
		if (type == 4) a |= GL_MAP_INVALIDATE_BUFFER_BIT;
		if (type == 5) a |= GL_MAP_UNSYNCHRONIZED_BIT;
		out->p = G(glMapNamedBufferRange)(r->id, 0, r->bd.octets, a);
		out->pas = out->tranche = r->bd.octets;
		return out->p ? S_OK : E_FAIL;
	}
	unsigned m, co, w, h, p;
	if (sub >= r->td.mips * (r->dim == 4 ? 1 : r->td.couches)) return E_INVALIDARG;
	taille_sous(r, sub, &m, &co, &w, &h, &p);
	out->pas = pas_ligne(r->f, w);
	out->tranche = out->pas * lignes(r->f, h);
	free(r->image);
	r->image = malloc((size_t)out->tranche * p);
	r->image_sub = sub; r->image_pas = out->pas; r->lecture = type == 1;
	if (type == 1 || type == 3 || r->td.usage == 3) lit_texture(r, sub, r->image);
	out->p = r->image;
	return S_OK;
}
static WINAPI void ctx_Unmap(Context *c, Res *r, unsigned sub) {
	DEV;
	if (!r) return;
	entre(d, true);
	if (r->dim == 1) { G(glUnmapNamedBuffer)(r->id); return; }
	if (!r->image) return;
	if (!r->lecture) {
		unsigned m, co, w, h, p;
		taille_sous(r, r->image_sub, &m, &co, &w, &h, &p);
		televerse(r, m, co, 0, 0, 0, w, h, p, r->image, r->image_pas, r->image_pas * lignes(r->f, h));
	}
	free(r->image);
	r->image = NULL;
}
static WINAPI void ctx_UpdateSubresource(Context *c, Res *r, unsigned sub, const Box *b, const void *src, unsigned pas, unsigned tranche) {
	DEV;
	if (!r || !src) return;
	entre(d, true);
	if (r->dim == 1) {
		unsigned a = b ? b->l : 0, n = b ? b->r - b->l : r->bd.octets;
		if (a < r->bd.octets) G(glNamedBufferSubData)(r->id, a, n > r->bd.octets - a ? r->bd.octets - a : n, src);
		return;
	}
	unsigned m, co, w, h, p;
	taille_sous(r, sub, &m, &co, &w, &h, &p);
	if (b) televerse(r, m, co, b->l, b->t, b->f, b->r - b->l, b->b - b->t, b->back - b->f, src, pas, tranche);
	else televerse(r, m, co, 0, 0, 0, w, h, p, src, pas, tranche);
}
static void copie_region(Res *dst, unsigned ds, unsigned x, unsigned y, unsigned z, Res *src, unsigned ss, const Box *b) {
	if (dst->dim == 1 && src->dim == 1) {
		unsigned a = b ? b->l : 0, n = b ? b->r - b->l : src->bd.octets;
		if (x < dst->bd.octets && a < src->bd.octets) G(glCopyNamedBufferSubData)(src->id, dst->id, a, x, imin(imin(n, dst->bd.octets - x), src->bd.octets - a));
		return;
	}
	if (dst->dim == 1 || src->dim == 1) return;
	unsigned sm, sc, sw, sh, sp, dm, dc, dw, dh, dp;
	taille_sous(src, ss, &sm, &sc, &sw, &sh, &sp);
	taille_sous(dst, ds, &dm, &dc, &dw, &dh, &dp);
	unsigned l = b ? b->l : 0, t = b ? b->t : 0, f = b ? b->f : 0, w = b ? b->r - b->l : sw, h = b ? b->b - b->t : sh, p = b ? b->back - b->f : sp;
	G(glCopyImageSubData)(src->id, src->cible, sm, l, t, src->dim == 4 ? f : sc, dst->id, dst->cible, dm, x, y, dst->dim == 4 ? z : dc, w, h, p);
}
static WINAPI void ctx_CopySubresourceRegion(Context *c, Res *dst, unsigned ds, unsigned x, unsigned y, unsigned z, Res *src, unsigned ss, const Box *b) {
	DEV;
	if (!dst || !src) return;
	entre(d, true);
	copie_region(dst, ds, x, y, z, src, ss, b);
}
static WINAPI void ctx_CopyResource(Context *c, Res *dst, Res *src) {
	DEV;
	if (!dst || !src) return;
	entre(d, true);
	if (dst->dim == 1) { copie_region(dst, 0, 0, 0, 0, src, 0, NULL); return; }
	unsigned n = dst->td.mips * (dst->dim == 4 ? 1 : dst->td.couches);
	for (unsigned i = 0; i < n; i++) copie_region(dst, i, 0, 0, 0, src, i, NULL);
}
static WINAPI void ctx_ResolveSubresource(Context *c, Res *dst, unsigned ds, Res *src, unsigned ss, unsigned f) {
	DEV;
	if (!dst || !src) return;
	entre(d, true);
	GLuint a, b;
	G(glCreateFramebuffers)(1, &a); G(glCreateFramebuffers)(1, &b);
	G(glNamedFramebufferTexture)(a, GL_COLOR_ATTACHMENT0, src->id, 0);
	G(glNamedFramebufferTexture)(b, GL_COLOR_ATTACHMENT0, dst->id, ds % dst->td.mips);
	sans_ciseau();
	G(glBlitNamedFramebuffer)(a, b, 0, 0, src->td.w, src->td.h, 0, 0, src->td.w, src->td.h, GL_COLOR_BUFFER_BIT, GL_NEAREST);
	G(glDeleteFramebuffers)(1, &a); G(glDeleteFramebuffers)(1, &b);
}
static WINAPI void ctx_Begin(Context *c, Query *q) {}
static WINAPI void ctx_End(Context *c, Query *q) {}
static WINAPI HR ctx_GetData(Context *c, Query *q, void *o, unsigned n, unsigned f) {
	if (o && n) {
		memset(o, 0, n);
		if (q->genre == 0 && n >= 4) *(BOOL *)o = 1; // evenement : la puce a fini
		if ((q->genre == 1 || q->genre == 5) && n >= 8) *(uint64_t *)o = 1; // occlusion : visible
		if (q->genre == 2 && n >= 8) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); *(uint64_t *)o = t.tv_sec * 1000000000ull + t.tv_nsec; }
		if (q->genre == 3 && n >= 8) *(uint64_t *)o = 1000000000ull;
	}
	return S_OK;
}
static WINAPI void ctx_OMGetRenderTargets(Context *c, unsigned n, View **rt, View **ds) {
	ETATD;
	for (unsigned i = 0; rt && i < n && i < 8; i++) { rt[i] = e->rtv[i]; retient(rt[i]); }
	if (ds) { *ds = e->dsv; retient(*ds); }
}
static WINAPI void ctx_RSGetViewports(Context *c, unsigned *n, float *v) { ETATD; if (v && *n && e->nvp) memcpy(v, e->vp, 24); *n = e->nvp ? 1 : 0; }

// --- DXGI ------------------------------------------------------------------------------------------------
typedef struct { uint16_t nom[128]; uint32_t vendeur, produit, sous, revision; size_t video, systeme, partagee; uint32_t luid[2], drapeaux; } AdapterDesc;
typedef struct { uint32_t w, h, num, den, format, ordre, etirement, ech, qualite, usage, tampons; HWND fenetre; BOOL fenetree; uint32_t effet, drapeaux; } SwapDesc;
typedef struct { uint32_t w, h, format; BOOL stereo; uint32_t ech, qualite, usage, tampons, etirement, effet, alpha, drapeaux; } SwapDesc1;
typedef struct Swap { Com o; SwapDesc d; Res *image; GLuint fbo; bool plein; } Swap;
static void chaine_fin(Com *o) {
	Swap *s = (Swap *)o;
	if (s->fbo) { entre(o->dev, true); G(glDeleteFramebuffers)(1, &s->fbo); }
	lache(s->image);
}
static bool images_de(Swap *s) {
	Device *d = s->o.dev;
	int w = s->d.w, h = s->d.h;
	Win *win = win_of(s->d.fenetre);
	if (win) { int cw, ch; win_client(win, &cw, &ch); if (!w) w = cw; if (!h) h = ch; }
	s->d.w = imax(w, 1); s->d.h = imax(h, 1);
	Tex2DDesc t = {.w = s->d.w, .h = s->d.h, .mips = 1, .couches = 1, .format = s->d.format ? s->d.format : 28, .ech = imax(1, s->d.ech), .bind = 0x28};
	s->d.format = t.format;
	return !texture(d, 3, &t, NULL, &s->image);
}
static HR chaine(Device *d, const SwapDesc *desc, Swap **out) {
	Swap *s = objet(sizeof *s, vt_IDXGISwapChain1, 0x310d36a0, d, chaine_fin);
	s->d = *desc;
	entre(d, false);
	if (!images_de(s)) { s->o.fin = NULL; lache(s); return E_INVALIDARG; }
	*out = s;
	return S_OK;
}
static WINAPI HR sc_QueryInterface(Swap *s, const Guid *g, void **out) {
	if (est(g, 0x790a45f7)) { *out = s; retient(s); return S_OK; } // IDXGISwapChain1
	return o_QueryInterface(&s->o, g, out);
}
static WINAPI HR sc_GetDevice(Swap *s, const Guid *g, void **out) {
	Device *d = s->o.dev;
	if (d->dix && (est(g, 0x9b7e4c0f) || est(g, 0x9b7e4c8f))) { *out = d->dix; retient(d); return S_OK; }
	return dev_QueryInterface(d, g, out);
}
static WINAPI HR sc_Present(Swap *s, unsigned sync, unsigned drapeaux) {
	Device *d = s->o.dev;
	if (drapeaux & 1) return S_OK; // DXGI_PRESENT_TEST
	entre(d, true);
	if (!s->fbo) G(glCreateFramebuffers)(1, &s->fbo);
	G(glNamedFramebufferTexture)(s->fbo, GL_COLOR_ATTACHMENT0, s->image->id, 0);
	vue_presente(s->d.fenetre, s->fbo, GL_COLOR_ATTACHMENT0, s->d.w, s->d.h, false, sync);
	return S_OK;
}
static WINAPI HR sc_Present1(Swap *s, unsigned sync, unsigned drapeaux, const void *p) { return sc_Present(s, sync, drapeaux); }
static WINAPI HR sc_GetBuffer(Swap *s, unsigned i, const Guid *g, void **out) {
	if (est(g, 0xcafcb56c) || est(g, 0x4ae63092)) return surface_de(&s->image->o, out); // IDXGISurface(1)
	if (((Device *)s->o.dev)->dix) { s->image->o.vt = (void *const *)vt_ID3D10Texture2D; s->image->o.iid = 0x9b7e4c04; }
	retient(s->image);
	*out = s->image;
	return S_OK;
}
static WINAPI HR sc_ResizeBuffers(Swap *s, unsigned n, unsigned w, unsigned h, unsigned f, unsigned drapeaux) {
	entre(s->o.dev, true);
	lache(s->image);
	s->image = NULL;
	s->d.w = w; s->d.h = h;
	if (n) s->d.tampons = n;
	if (f) s->d.format = f;
	return images_de(s) ? S_OK : E_FAIL;
}
static WINAPI HR sc_GetDesc(Swap *s, SwapDesc *d) { *d = s->d; return S_OK; }
static WINAPI HR sc_GetDesc1(Swap *s, SwapDesc1 *d) {
	*d = (SwapDesc1){.w = s->d.w, .h = s->d.h, .format = s->d.format, .ech = s->d.ech, .qualite = s->d.qualite, .usage = s->d.usage, .tampons = s->d.tampons, .effet = s->d.effet, .drapeaux = s->d.drapeaux};
	return S_OK;
}
static WINAPI HR sc_GetHwnd(Swap *s, HWND *h) { *h = s->d.fenetre; return S_OK; }
static WINAPI HR sc_SetFullscreenState(Swap *s, BOOL plein, void *sortie) { s->plein = plein; return S_OK; }
static WINAPI HR sc_GetFullscreenState(Swap *s, BOOL *plein, void **sortie) { if (plein) *plein = s->plein; if (sortie) *sortie = NULL; return S_OK; }
static WINAPI HR sc_ResizeTarget(Swap *s, const void *m) { return S_OK; }
static WINAPI HR sc_GetCount(Swap *s, unsigned *n) { *n = 0; return S_OK; }

typedef struct { Com o; } Dxgi; // fabrique, adaptateur, sortie, peripherique DXGI
static Dxgi *fabrique(void);
static void nom_puce(uint16_t *o, int cap) {
	const char *s = gl_charge() && gl_contexte_courant() ? (const char *)G(glGetString)(GL_RENDERER) : NULL;
	char b[128];
	snprintf(b, sizeof b, "%s", s && !strstr(s, "llvmpipe") ? s : "Intel(R) Iris(R) Plus Graphics 650");
	u8_to_u16(b, -1, o, cap);
}
static WINAPI HR ad_GetDesc(Dxgi *a, AdapterDesc *d) {
	memset(d, 0, offsetof(AdapterDesc, drapeaux));
	nom_puce(d->nom, 127);
	d->vendeur = 0x8086; d->produit = 0x5927;
	d->video = 128u << 20; d->partagee = sizeof(size_t) == 8 ? (size_t)4 << 30 : (size_t)1 << 30;
	return S_OK;
}
static WINAPI HR ad_GetDesc1(Dxgi *a, AdapterDesc *d) { ad_GetDesc(a, d); d->drapeaux = 0; return S_OK; }
typedef struct { uint16_t nom[32]; int x0, y0, x1, y1; BOOL bureau; int rotation; void *moniteur; } OutputDesc;
static WINAPI HR out_GetDesc(Dxgi *o, OutputDesc *d) {
	memset(d, 0, sizeof *d);
	u8_to_u16("\\\\.\\DISPLAY1", -1, d->nom, 31);
	d->x1 = 1920; d->y1 = 1080; d->bureau = 1; d->rotation = 1; d->moniteur = (void *)0x10001;
	return S_OK;
}
typedef struct { uint32_t w, h, num, den, format, ordre, etirement; } Mode;
static const uint16_t modes_ecran[][2] = {{800, 600}, {1024, 768}, {1280, 720}, {1280, 1024}, {1600, 900}, {1920, 1080}};
static WINAPI HR out_GetDisplayModeList(Dxgi *o, unsigned f, unsigned drapeaux, unsigned *n, Mode *m) {
	if (m) for (unsigned i = 0; i < *n && i < 6; i++) m[i] = (Mode){modes_ecran[i][0], modes_ecran[i][1], 60, 1, f, 0, 0};
	*n = m && *n < 6 ? *n : 6;
	return S_OK;
}
static WINAPI HR out_FindClosestMatchingMode(Dxgi *o, const Mode *v, Mode *r, void *dev) {
	*r = *v;
	if (!r->w) r->w = 1920;
	if (!r->h) r->h = 1080;
	if (!r->num) { r->num = 60; r->den = 1; }
	if (!r->format) r->format = 28;
	return S_OK;
}
static WINAPI HR out_WaitForVBlank(Dxgi *o) { struct timespec t = {0, 16000000}; nanosleep(&t, NULL); return S_OK; }
static HR objet_dxgi(void *const *vt, uint32_t iid, Device *dev, void **out) {
	Dxgi *o = objet(sizeof *o, vt, iid, dev, NULL);
	*out = o;
	return S_OK;
}
static WINAPI HR ad_EnumOutputs(Dxgi *a, unsigned i, void **out) { *out = NULL; return i ? (HR)0x887A0002 : objet_dxgi(vt_IDXGIOutput, 0xae02eedb, NULL, out); }
static WINAPI HR ad_CheckInterfaceSupport(Dxgi *a, const Guid *g, int64_t *v) { if (v) *v = 0x001e000000000000ll; return S_OK; }
static WINAPI HR dx_QueryInterface(Dxgi *o, const Guid *g, void **out) {
	// toutes les versions servies d'une meme interface DXGI
	if (o->o.vt == (void *const *)vt_IDXGIAdapter1 && (est(g, 0x2411e7e1) || est(g, 0x29038f61))) { *out = o; retient(o); return S_OK; }
	if (o->o.vt == (void *const *)vt_IDXGIFactory2 && (est(g, 0x7b7166ec) || est(g, 0x770aae78) || est(g, 0x50c83a1c))) { *out = o; retient(o); return S_OK; }
	if (o->o.vt == (void *const *)vt_IDXGIDevice1 && (est(g, 0x54ec77fa) || est(g, 0x77db970f))) { *out = o; retient(o); return S_OK; }
	if (o->o.vt == (void *const *)vt_IDXGIDevice1 && o->o.dev) return dev_QueryInterface(o->o.dev, g, out);
	return o_QueryInterface(&o->o, g, out);
}
static WINAPI HR dx_GetParent(Com *o, const Guid *g, void **out) {
	if (o->vt == (void *const *)vt_IDXGIAdapter1) { *out = fabrique(); return S_OK; }
	if (o->vt == (void *const *)vt_IDXGIOutput || o->vt == (void *const *)vt_IDXGIDevice1) return objet_dxgi(vt_IDXGIAdapter1, 0x29038f61, NULL, out);
	if (o->vt == (void *const *)vt_IDXGISwapChain1) { *out = fabrique(); return S_OK; }
	*out = NULL;
	return E_NOINTERFACE;
}
static WINAPI HR fac_EnumAdapters(Dxgi *f, unsigned i, void **out) { *out = NULL; return i ? (HR)0x887A0002 : objet_dxgi(vt_IDXGIAdapter1, 0x29038f61, NULL, out); }
static WINAPI BOOL fac_IsCurrent(Dxgi *f) { return 1; }
static WINAPI HR fac_MakeWindowAssociation(Dxgi *f, HWND h, unsigned d) { return S_OK; }
static HWND fenetre_associee;
static WINAPI HR fac_GetWindowAssociation(Dxgi *f, HWND *h) { *h = fenetre_associee; return S_OK; }
static WINAPI HR fac_CreateSwapChain(Dxgi *f, Com *dev, const SwapDesc *desc, Swap **out) {
	if (!dev || !desc || !out) return E_INVALIDARG;
	if (dev->vt == (void *const *)vt_ID3D10Device1) dev = dev->dev;
	if (dev->vt != (void *const *)vt_ID3D11Device) return E_INVALIDARG;
	return chaine((Device *)dev, desc, out);
}
static WINAPI HR fac_CreateSwapChainForHwnd(Dxgi *f, Com *dev, HWND h, const SwapDesc1 *d1, const void *plein, void *sortie, Swap **out) {
	if (!dev || !d1 || !out || dev->vt != (void *const *)vt_ID3D11Device) return E_INVALIDARG;
	SwapDesc d = {.w = d1->w, .h = d1->h, .format = d1->format, .ech = d1->ech, .qualite = d1->qualite, .usage = d1->usage, .tampons = d1->tampons, .fenetre = h, .fenetree = 1, .effet = d1->effet, .drapeaux = d1->drapeaux};
	return chaine((Device *)dev, &d, out);
}
static WINAPI HR sc_GetContainingOutput(Swap *s, void **out) { return objet_dxgi(vt_IDXGIOutput, 0xae02eedb, NULL, out); }
static void tables(void);
static Dxgi *fabrique(void) {
	tables();
	void *o;
	objet_dxgi(vt_IDXGIFactory2, 0x50c83a1c, NULL, &o);
	return o;
}
static WINAPI HR dxd_GetAdapter(Dxgi *o, void **out) { return objet_dxgi(vt_IDXGIAdapter1, 0x29038f61, NULL, out); }
static WINAPI HR dxd_ok1(Dxgi *o, unsigned v) { return S_OK; }
static WINAPI HR dxd_get1(Dxgi *o, unsigned *v) { *v = 3; return S_OK; }

static WINAPI HR dev_QueryInterface(Device *d, const Guid *g, void **out) {
	if (est(g, 0x54ec77fa) || est(g, 0x77db970f) || est(g, 0x05008617)) return objet_dxgi(vt_IDXGIDevice1, 0x77db970f, d, out); // IDXGIDevice(1)
	return o_QueryInterface(&d->o, g, out);
}

// --- IDXGISurface : une texture 2D vue par DXGI, pour Direct2D surtout -----------------------------------
typedef struct { Com o; Res *r; uint8_t *image; unsigned drapeaux; } VueDxgi;
static void surface_fin(Com *o) { VueDxgi *s = (VueDxgi *)o; free(s->image); lache(s->r); }
static HR surface_de(Com *texture, void **out) {
	VueDxgi *s = objet(sizeof *s, vt_IDXGISurface1, 0xcafcb56c, texture->dev, surface_fin);
	s->r = (Res *)texture;
	retient(s->r);
	*out = s;
	return S_OK;
}
static WINAPI HR su_QueryInterface(VueDxgi *s, const Guid *g, void **out) {
	if (est(g, 0) || est(g, 0xcafcb56c) || est(g, 0x4ae63092) || est(g, 0xaec22fb8) || est(g, 0x3d3e0379)) { *out = s; retient(s); return S_OK; }
	return o_QueryInterface(&s->r->o, g, out); // retour a ID3D11Texture2D
}
static WINAPI HR su_GetDevice(VueDxgi *s, const Guid *g, void **out) { return dev_QueryInterface(s->o.dev, g, out); }
typedef struct { uint32_t w, h, format, ech, qualite; } SurfaceDesc;
static WINAPI HR su_GetDesc(VueDxgi *s, SurfaceDesc *d) { *d = (SurfaceDesc){s->r->td.w, s->r->td.h, s->r->td.format, s->r->td.ech, s->r->td.qualite}; return S_OK; }
typedef struct { int pas; uint8_t *p; } Verrou;
static WINAPI HR su_Map(VueDxgi *s, Verrou *r, unsigned drapeaux) {
	if (!r || s->image || s->r->f->bloc > 1) return E_INVALIDARG;
	entre(s->o.dev, true);
	r->pas = pas_ligne(s->r->f, s->r->td.w);
	r->p = s->image = malloc((size_t)r->pas * s->r->td.h);
	s->drapeaux = drapeaux;
	if (!(drapeaux & 4)) lit_texture(s->r, 0, s->image);
	return S_OK;
}
static WINAPI HR su_Unmap(VueDxgi *s) {
	if (!s->image) return E_INVALIDARG;
	entre(s->o.dev, true);
	unsigned pas = pas_ligne(s->r->f, s->r->td.w);
	if (s->drapeaux & 6) televerse(s->r, 0, 0, 0, 0, 0, s->r->td.w, s->r->td.h, 1, s->image, pas, pas * s->r->td.h);
	free(s->image);
	s->image = NULL;
	return S_OK;
}
static VueDxgi *surface_connue(void *p) { return p && ((Com *)p)->vt == (void *const *)vt_IDXGISurface1 ? p : NULL; }
bool dxgi_surface_infos(void *p, int *w, int *h) {
	VueDxgi *s = surface_connue(p);
	if (!s) return false;
	unsigned f = s->r->td.format;
	if (!(f >= 27 && f <= 29) && !(f >= 87 && f <= 93)) return false; // RGBA et BGRA sur 8 bits
	*w = s->r->td.w; *h = s->r->td.h;
	return true;
}
bool dxgi_surface_echange(void *p, uint32_t *bgra, int w, int h, bool lire) {
	VueDxgi *s = surface_connue(p);
	if (!s || w != (int)s->r->td.w || h != (int)s->r->td.h) return false;
	entre(s->o.dev, true);
	unsigned f = s->r->td.format;
	bool rouge = f >= 27 && f <= 29, opaque = f == 88 || f == 92 || f == 93;
	size_t n = (size_t)w * h;
	uint32_t *t = malloc(n * 4);
	if (lire) lit_texture(s->r, 0, (uint8_t *)t);
	const uint32_t *d = lire ? t : bgra;
	uint32_t *o = lire ? bgra : t;
	for (size_t i = 0; i < n; i++) {
		uint32_t v = d[i];
		if (rouge) v = (v & 0xff00ff00) | (v >> 16 & 255) | (v & 255) << 16;
		o[i] = opaque ? v | 0xff000000 : v;
	}
	if (!lire) televerse(s->r, 0, 0, 0, 0, 0, w, h, 1, t, w * 4, w * 4 * h);
	free(t);
	return true;
}

// --- tables completes -----------------------------------------------------------------------------------
#define COM(i) METHODE(i, QueryInterface, o_QueryInterface); METHODE(i, AddRef, o_AddRef); METHODE(i, Release, o_Release)
#define ENFANT(i) COM(i); METHODE(i, GetDevice, o_GetDevice); METHODE(i, GetPrivateData, o_getpriv); METHODE(i, SetPrivateData, o_ok3); METHODE(i, SetPrivateDataInterface, o_ok2)
#define RESSOURCE(i) ENFANT(i); METHODE(i, GetType, r_GetType); METHODE(i, SetEvictionPriority, r_prio); METHODE(i, GetEvictionPriority, r_getprio)
#define VUE(i) ENFANT(i); METHODE(i, GetResource, view_GetResource); METHODE(i, GetDesc, view_GetDesc)
#define DXGIOBJ(i) METHODE(i, QueryInterface, dx_QueryInterface); METHODE(i, AddRef, o_AddRef); METHODE(i, Release, o_Release); \
	METHODE(i, SetPrivateData, o_ok3); METHODE(i, SetPrivateDataInterface, o_ok2); METHODE(i, GetPrivateData, o_getpriv); METHODE(i, GetParent, dx_GetParent)
#define M_dev(m) METHODE(ID3D11Device, m, dev_##m)
#define M_ctx(m) METHODE(ID3D11DeviceContext, m, ctx_##m)
static void remplit10(void);
static void remplit(void) {
	talons11();
	METHODE(ID3D11Device, QueryInterface, dev_QueryInterface); METHODE(ID3D11Device, AddRef, o_AddRef); METHODE(ID3D11Device, Release, o_Release);
	M_dev(CreateBuffer); M_dev(CreateTexture1D); M_dev(CreateTexture2D); M_dev(CreateTexture3D); M_dev(CreateShaderResourceView);
	M_dev(CreateRenderTargetView); M_dev(CreateDepthStencilView); M_dev(CreateInputLayout); M_dev(CreateVertexShader); M_dev(CreatePixelShader);
	M_dev(CreateBlendState); M_dev(CreateDepthStencilState); M_dev(CreateRasterizerState); M_dev(CreateSamplerState); M_dev(CreateQuery);
	METHODE(ID3D11Device, CreatePredicate, dev_CreateQuery); M_dev(CheckFormatSupport); M_dev(CheckMultisampleQualityLevels); M_dev(CheckFeatureSupport);
	M_dev(GetFeatureLevel); M_dev(GetCreationFlags); M_dev(GetDeviceRemovedReason); M_dev(GetImmediateContext); M_dev(GetExceptionMode);
	METHODE(ID3D11Device, SetPrivateData, o_ok3); METHODE(ID3D11Device, SetPrivateDataInterface, o_ok2); METHODE(ID3D11Device, GetPrivateData, o_getpriv);

	ENFANT(ID3D11DeviceContext);
	METHODE(ID3D11DeviceContext, AddRef, ctx_AddRef); METHODE(ID3D11DeviceContext, Release, ctx_Release);
	M_ctx(IASetInputLayout); M_ctx(IASetVertexBuffers); M_ctx(IASetIndexBuffer); M_ctx(IASetPrimitiveTopology); M_ctx(VSSetShader); M_ctx(PSSetShader);
	M_ctx(VSSetConstantBuffers); M_ctx(VSSetShaderResources); M_ctx(VSSetSamplers); M_ctx(PSSetConstantBuffers); M_ctx(PSSetShaderResources); M_ctx(PSSetSamplers);
	M_ctx(OMSetRenderTargets); M_ctx(OMSetRenderTargetsAndUnorderedAccessViews); M_ctx(OMSetBlendState); M_ctx(OMSetDepthStencilState); M_ctx(OMGetRenderTargets);
	M_ctx(RSSetState); M_ctx(RSSetViewports); M_ctx(RSSetScissorRects); M_ctx(RSGetViewports);
	M_ctx(Draw); M_ctx(DrawIndexed); M_ctx(DrawInstanced); M_ctx(DrawIndexedInstanced);
	M_ctx(ClearRenderTargetView); M_ctx(ClearDepthStencilView); M_ctx(ClearState); M_ctx(Flush); M_ctx(GetType); M_ctx(GenerateMips);
	M_ctx(Map); M_ctx(Unmap); M_ctx(UpdateSubresource); M_ctx(CopyResource); M_ctx(CopySubresourceRegion); M_ctx(ResolveSubresource);
	M_ctx(Begin); M_ctx(End); M_ctx(GetData);
	// etages absents : poser « rien » ne doit pas compter comme une erreur
	M_ctx(GSSetShader); M_ctx(CSSetShader); M_ctx(Dispatch); M_ctx(DispatchIndirect); M_ctx(CSSetUnorderedAccessViews);
	M_ctx(GSSetConstantBuffers); M_ctx(GSSetShaderResources); M_ctx(GSSetSamplers); M_ctx(CSSetConstantBuffers); M_ctx(CSSetShaderResources); M_ctx(CSSetSamplers);
	M_ctx(ClearUnorderedAccessViewUint); M_ctx(ClearUnorderedAccessViewFloat);
	M_dev(CreateGeometryShader); M_dev(CreateComputeShader); M_dev(CreateUnorderedAccessView);
	ENFANT(ID3D11UnorderedAccessView); METHODE(ID3D11UnorderedAccessView, GetResource, view_GetResource); METHODE(ID3D11UnorderedAccessView, GetDesc, view_GetDesc);
	METHODE(ID3D11DeviceContext, HSSetShader, o_zero); METHODE(ID3D11DeviceContext, DSSetShader, o_zero);

	RESSOURCE(ID3D11Buffer); METHODE(ID3D11Buffer, GetDesc, buf_GetDesc);
	RESSOURCE(ID3D11Texture1D); METHODE(ID3D11Texture1D, GetDesc, tex1_GetDesc);
	RESSOURCE(ID3D11Texture2D); METHODE(ID3D11Texture2D, GetDesc, tex_GetDesc);
	RESSOURCE(ID3D11Texture3D); METHODE(ID3D11Texture3D, GetDesc, tex3_GetDesc);
	VUE(ID3D11ShaderResourceView); VUE(ID3D11RenderTargetView); VUE(ID3D11DepthStencilView);
	ENFANT(ID3D11VertexShader); ENFANT(ID3D11InputLayout);
	memcpy(vt_ps, vt_ID3D11VertexShader, sizeof vt_ps);
	ENFANT(ID3D11SamplerState); METHODE(ID3D11SamplerState, GetDesc, samp_GetDesc);
	ENFANT(ID3D11BlendState); METHODE(ID3D11BlendState, GetDesc, state_GetDesc);
	ENFANT(ID3D11RasterizerState); METHODE(ID3D11RasterizerState, GetDesc, state_GetDesc);
	ENFANT(ID3D11DepthStencilState); METHODE(ID3D11DepthStencilState, GetDesc, state_GetDesc);
	ENFANT(ID3D11Query); METHODE(ID3D11Query, GetDataSize, q_GetDataSize); METHODE(ID3D11Query, GetDesc, q_GetDesc);

	DXGIOBJ(IDXGIFactory2);
	METHODE(IDXGIFactory2, EnumAdapters, fac_EnumAdapters); METHODE(IDXGIFactory2, EnumAdapters1, fac_EnumAdapters); METHODE(IDXGIFactory2, IsCurrent, fac_IsCurrent);
	METHODE(IDXGIFactory2, MakeWindowAssociation, fac_MakeWindowAssociation); METHODE(IDXGIFactory2, GetWindowAssociation, fac_GetWindowAssociation);
	METHODE(IDXGIFactory2, CreateSwapChain, fac_CreateSwapChain); METHODE(IDXGIFactory2, CreateSwapChainForHwnd, fac_CreateSwapChainForHwnd);
	DXGIOBJ(IDXGIAdapter1);
	METHODE(IDXGIAdapter1, EnumOutputs, ad_EnumOutputs); METHODE(IDXGIAdapter1, GetDesc, ad_GetDesc); METHODE(IDXGIAdapter1, GetDesc1, ad_GetDesc1);
	METHODE(IDXGIAdapter1, CheckInterfaceSupport, ad_CheckInterfaceSupport);
	DXGIOBJ(IDXGIOutput);
	METHODE(IDXGIOutput, GetDesc, out_GetDesc); METHODE(IDXGIOutput, GetDisplayModeList, out_GetDisplayModeList);
	METHODE(IDXGIOutput, FindClosestMatchingMode, out_FindClosestMatchingMode); METHODE(IDXGIOutput, WaitForVBlank, out_WaitForVBlank);
	DXGIOBJ(IDXGIDevice1);
	METHODE(IDXGIDevice1, GetAdapter, dxd_GetAdapter); METHODE(IDXGIDevice1, SetGPUThreadPriority, dxd_ok1);
	METHODE(IDXGIDevice1, SetMaximumFrameLatency, dxd_ok1); METHODE(IDXGIDevice1, GetMaximumFrameLatency, dxd_get1);
	DXGIOBJ(IDXGISwapChain1);
	DXGIOBJ(IDXGISurface1);
	METHODE(IDXGISurface1, QueryInterface, su_QueryInterface); METHODE(IDXGISurface1, GetDevice, su_GetDevice);
	METHODE(IDXGISurface1, GetDesc, su_GetDesc); METHODE(IDXGISurface1, Map, su_Map); METHODE(IDXGISurface1, Unmap, su_Unmap);
	METHODE(IDXGISwapChain1, QueryInterface, sc_QueryInterface); METHODE(IDXGISwapChain1, GetDevice, sc_GetDevice);
	METHODE(IDXGISwapChain1, Present, sc_Present); METHODE(IDXGISwapChain1, Present1, sc_Present1); METHODE(IDXGISwapChain1, GetBuffer, sc_GetBuffer);
	METHODE(IDXGISwapChain1, ResizeBuffers, sc_ResizeBuffers); METHODE(IDXGISwapChain1, GetDesc, sc_GetDesc); METHODE(IDXGISwapChain1, GetDesc1, sc_GetDesc1);
	METHODE(IDXGISwapChain1, GetHwnd, sc_GetHwnd); METHODE(IDXGISwapChain1, SetFullscreenState, sc_SetFullscreenState);
	METHODE(IDXGISwapChain1, GetFullscreenState, sc_GetFullscreenState); METHODE(IDXGISwapChain1, ResizeTarget, sc_ResizeTarget);
	METHODE(IDXGISwapChain1, GetContainingOutput, sc_GetContainingOutput); METHODE(IDXGISwapChain1, GetLastPresentCount, sc_GetCount);
	remplit10();
}
static void tables(void) { static pthread_once_t une = PTHREAD_ONCE_INIT; pthread_once(&une, remplit); }

// --- points d'entree -------------------------------------------------------------------------------------
static void dev_fin(Com *o) {
	Device *d = (Device *)o;
	ctx_ClearState((Context *)d->ctx);
	gl_courant(NULL, NULL);
	gl_contexte_fin(d->principal);
	gl_tampon_fin(d->pb);
	free(d->ctx);
	free(d->dix);
}
static HR cree(const int *niveaux, unsigned n, Device **out, int *niveau, Context **ctx) {
	tables();
	if (out) *out = NULL;
	if (ctx) *ctx = NULL;
	int nv = 0xb000;
	if (niveaux && n) { nv = 0; for (unsigned i = 0; i < n && !nv; i++) if (niveaux[i] <= 0xb000) nv = niveaux[i]; if (!nv) return E_INVALIDARG; }
	if (!gl_charge()) return (HR)0x887A0004; // DXGI_ERROR_UNSUPPORTED
	if (niveau) *niveau = nv;
	if (!out && !ctx) return S_FALSE;
	EGLContext gc = gl_contexte(&PF, 4, 5, 1, 0, NULL);
	if (!gc) return (HR)0x887A0004;
	Device *d = objet(sizeof *d, vt_ID3D11Device, 0xdb6f6ddb, NULL, dev_fin);
	d->o.dev = d; d->principal = gc; d->pb = gl_tampon(&PF, 1, 1); d->niveau = nv;
	pthread_mutex_init(&d->verrou, NULL);
	d->e = (Etat){.facteur = {1, 1, 1, 1}, .masque_ech = ~0u};
	// reglages du contexte qui ne changent plus ; rendu au fil des qu'il sert
	gl_courant(d->pb, gc);
	G(glClipControl)(GL_UPPER_LEFT, GL_ZERO_TO_ONE);
	G(glEnable)(GL_FRAMEBUFFER_SRGB);
	G(glEnable)(GL_TEXTURE_CUBE_MAP_SEAMLESS);
	G(glEnable)(GL_SAMPLE_MASK);
	G(glEnable)(GL_PROGRAM_POINT_SIZE);
	gl_courant(NULL, NULL);
	Context *c = objet(sizeof *c, vt_ID3D11DeviceContext, 0xc0bfa96c, NULL, NULL);
	c->o.dev = d; // sans le retenir : il vit et meurt avec le peripherique
	d->ctx = &c->o;
	if (ctx) { *ctx = c; retient(d); }
	if (out) *out = d; else lache(d);
	return S_OK;
}
W(HR, D3D11CreateDevice, void *adaptateur, int pilote, void *logiciel, unsigned drapeaux, const int *niveaux, unsigned n, unsigned sdk, Device **out, int *niveau, Context **ctx) {
	return cree(niveaux, n, out, niveau, ctx);
}
W(HR, D3D11CreateDeviceAndSwapChain, void *adaptateur, int pilote, void *logiciel, unsigned drapeaux, const int *niveaux, unsigned n, unsigned sdk, const SwapDesc *desc, Swap **sc, Device **out, int *niveau, Context **ctx) {
	Device *d = NULL;
	HR r = cree(niveaux, n, (desc && sc) || out || ctx ? &d : NULL, niveau, ctx);
	if (r || !d) return r;
	if (desc && sc && (r = chaine(d, desc, sc))) { if (ctx) lache(d); lache(d); return r; }
	if (out) *out = d; else lache(d);
	return S_OK;
}
W(HR, CreateDXGIFactory, const Guid *g, void **out) { // sans Mesa : refus, le programme passe a son rendu de secours
	if (!gl_charge()) { *out = NULL; return (HR)0x887A0004; }
	*out = fabrique();
	return S_OK;
}
ALIAS_AS("CreateDXGIFactory1", w_CreateDXGIFactory)
W(HR, CreateDXGIFactory2, unsigned drapeaux, const Guid *g, void **out) { return w_CreateDXGIFactory(g, out); }

#include "d3d10.h"
