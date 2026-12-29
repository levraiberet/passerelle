// Direct3D 9 : triangle transforme (FVF, melange, ciseaux), cube du pipeline fixe (lumiere, texture, brouillard),
// cube a shaders 3.0 et 2.0, rendu dans une texture. Sous Windows : puce du PC, sans fenetre visible.
#define COBJMACROS
#include "commun.h"
#include <d3d9.h>
#include "t9_vs.h"
#include "t9_ps.h"
#include "t9_vs_deux.h"
#include "t9_ps_deux.h"
#define OK(x) do { HRESULT h_ = (x); if (FAILED(h_)) { printf("echec ligne %d : 0x%08lx\n", __LINE__, h_); exit(1); } } while (0)
typedef struct { float x, y, z, w; DWORD c; } Plat;
typedef struct { float x, y, z, nx, ny, nz, u, v; } Sommet;
static IDirect3DDevice9 *d;
static IDirect3DSurface9 *rt, *copie;
static void capture(const char *nom) {
	OK(IDirect3DDevice9_GetRenderTargetData(d, rt, copie));
	D3DLOCKED_RECT r;
	OK(IDirect3DSurface9_LockRect(copie, &r, NULL, D3DLOCK_READONLY));
	ecrit_bmp(nom, r.pBits, LARG, HAUT, r.Pitch, 0);
	IDirect3DSurface9_UnlockRect(copie);
}
static D3DMATRIX dm(Mat m) { D3DMATRIX r; memcpy(&r, &m, sizeof r); return r; }
static Mat transpose(Mat a) { Mat r; for (int i = 0; i < 4; i++) for (int j = 0; j < 4; j++) r.m[i][j] = a.m[j][i]; return r; }
static void triangle(void) {
	static const Plat t[6] = {{160, 20, 0.5f, 1, 0xffff0000}, {290, 210, 0.5f, 1, 0xff00ff00}, {30, 210, 0.5f, 1, 0xff0000ff},
		{40, 40, 0.5f, 1, 0x80ffffff}, {200, 60, 0.5f, 1, 0x80ffff00}, {90, 180, 0.5f, 1, 0x80ff00ff}};
	IDirect3DDevice9_Clear(d, 0, NULL, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER, 0xff203040, 1, 0);
	IDirect3DDevice9_BeginScene(d);
	IDirect3DDevice9_SetRenderState(d, D3DRS_LIGHTING, FALSE);
	IDirect3DDevice9_SetRenderState(d, D3DRS_CULLMODE, D3DCULL_NONE);
	IDirect3DDevice9_SetFVF(d, D3DFVF_XYZRHW | D3DFVF_DIFFUSE);
	IDirect3DDevice9_DrawPrimitiveUP(d, D3DPT_TRIANGLELIST, 1, t, sizeof *t);
	IDirect3DDevice9_SetRenderState(d, D3DRS_ALPHABLENDENABLE, TRUE);
	IDirect3DDevice9_SetRenderState(d, D3DRS_SRCBLEND, D3DBLEND_SRCALPHA);
	IDirect3DDevice9_SetRenderState(d, D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA);
	IDirect3DDevice9_DrawPrimitiveUP(d, D3DPT_TRIANGLELIST, 1, t + 3, sizeof *t);
	IDirect3DDevice9_SetRenderState(d, D3DRS_ALPHABLENDENABLE, FALSE);
	RECT c = {220, 30, 300, 90};
	IDirect3DDevice9_SetRenderState(d, D3DRS_SCISSORTESTENABLE, TRUE);
	IDirect3DDevice9_SetScissorRect(d, &c);
	IDirect3DDevice9_Clear(d, 0, NULL, D3DCLEAR_TARGET, 0xffc0c0c0, 1, 0);
	IDirect3DDevice9_SetRenderState(d, D3DRS_SCISSORTESTENABLE, FALSE);
	IDirect3DDevice9_EndScene(d);
}
typedef struct { float x, y, z, w, u, v, t; } Face;
// carre i (grille 4 x 2) qui montre la face f d'une texture cube
static void carre(int i, int f) {
	float x = 8 + (i % 4) * 78, y = 20 + (i / 4) * 110, c = 70;
	static const float axes[6][3][3] = {
		{{1, 0, 0}, {0, 0, -1}, {0, -1, 0}}, {{-1, 0, 0}, {0, 0, 1}, {0, -1, 0}}, {{0, 1, 0}, {1, 0, 0}, {0, 0, 1}},
		{{0, -1, 0}, {1, 0, 0}, {0, 0, -1}}, {{0, 0, 1}, {1, 0, 0}, {0, -1, 0}}, {{0, 0, -1}, {-1, 0, 0}, {0, -1, 0}}};
	Face q[4];
	for (int k = 0; k < 4; k++) {
		float a = k & 1 ? 0.999f : -0.999f, b = k & 2 ? 0.999f : -0.999f;
		q[k] = (Face){x + (k & 1) * c, y + (k >> 1) * c, 0.5f, 1,
			axes[f][0][0] + a * axes[f][1][0] + b * axes[f][2][0], axes[f][0][1] + a * axes[f][1][1] + b * axes[f][2][1], axes[f][0][2] + a * axes[f][1][2] + b * axes[f][2][2]};
	}
	IDirect3DDevice9_DrawPrimitiveUP(d, D3DPT_TRIANGLESTRIP, 2, q, sizeof *q);
}
static DWORD etat(D3DRENDERSTATETYPE e) { DWORD v = 0; IDirect3DDevice9_GetRenderState(d, e, &v); return v; }
static void blocs(void) {
	IDirect3DCubeTexture9 *cube;
	OK(IDirect3DDevice9_CreateCubeTexture(d, 16, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &cube, NULL));
	static const DWORD teintes[6] = {0xffe04040, 0xff40c040, 0xff4060e0, 0xffe0c030, 0xffc040c0, 0xff30c0c0};
	for (int f = 0; f < 6; f++) {
		D3DLOCKED_RECT l;
		OK(IDirect3DCubeTexture9_LockRect(cube, f, 0, &l, NULL, 0));
		for (int y = 0; y < 16; y++) for (int x = 0; x < 16; x++) ((DWORD *)((char *)l.pBits + y * l.Pitch))[x] = x < 6 && y < 4 ? 0xffffffff : y >= 12 ? 0xff101010 : teintes[f];
		IDirect3DCubeTexture9_UnlockRect(cube, f, 0);
	}
	IDirect3DDevice9_SetRenderTarget(d, 0, rt);
	IDirect3DDevice9_Clear(d, 0, NULL, D3DCLEAR_TARGET, 0xff606060, 1, 0);
	IDirect3DDevice9_SetRenderState(d, D3DRS_LIGHTING, FALSE);
	IDirect3DDevice9_SetRenderState(d, D3DRS_ZENABLE, FALSE);
	IDirect3DDevice9_SetRenderState(d, D3DRS_CULLMODE, D3DCULL_NONE);
	IDirect3DDevice9_SetRenderState(d, D3DRS_ALPHABLENDENABLE, FALSE);
	IDirect3DDevice9_SetFVF(d, D3DFVF_XYZRHW | D3DFVF_TEX1 | D3DFVF_TEXCOORDSIZE3(0));
	IDirect3DDevice9_SetTexture(d, 0, (IDirect3DBaseTexture9 *)cube);
	IDirect3DDevice9_SetSamplerState(d, 0, D3DSAMP_MAGFILTER, D3DTEXF_POINT);
	IDirect3DDevice9_SetSamplerState(d, 0, D3DSAMP_MINFILTER, D3DTEXF_POINT);
	IDirect3DDevice9_SetTextureStageState(d, 0, D3DTSS_COLOROP, D3DTOP_SELECTARG1);
	IDirect3DDevice9_SetTextureStageState(d, 0, D3DTSS_COLORARG1, D3DTA_TEXTURE);
	IDirect3DDevice9_BeginScene(d);
	for (int f = 0; f < 4; f++) carre(f, f);
	// bloc complet : tout defaire, puis le reappliquer
	IDirect3DStateBlock9 *tout, *enreg;
	OK(IDirect3DDevice9_CreateStateBlock(d, D3DSBT_ALL, &tout));
	IDirect3DDevice9_SetTexture(d, 0, NULL);
	IDirect3DDevice9_SetFVF(d, D3DFVF_XYZRHW | D3DFVF_DIFFUSE);
	IDirect3DDevice9_SetRenderState(d, D3DRS_CULLMODE, D3DCULL_CW);
	IDirect3DDevice9_SetTextureStageState(d, 0, D3DTSS_COLOROP, D3DTOP_DISABLE);
	OK(IDirect3DStateBlock9_Apply(tout));
	printf("bloc complet : cull %lu\n", etat(D3DRS_CULLMODE));
	for (int f = 4; f < 6; f++) carre(f, f);
	// bloc enregistre : rien ne change avant Apply ; Apply ne touche que ce qui a ete enregistre
	OK(IDirect3DDevice9_BeginStateBlock(d));
	IDirect3DDevice9_SetRenderState(d, D3DRS_ALPHABLENDENABLE, TRUE);
	IDirect3DDevice9_SetRenderState(d, D3DRS_SRCBLEND, D3DBLEND_BLENDFACTOR);
	IDirect3DDevice9_SetRenderState(d, D3DRS_DESTBLEND, D3DBLEND_INVBLENDFACTOR);
	IDirect3DDevice9_SetRenderState(d, D3DRS_BLENDFACTOR, 0x60606060);
	OK(IDirect3DDevice9_EndStateBlock(d, &enreg));
	printf("apres enregistrement : melange %lu\n", etat(D3DRS_ALPHABLENDENABLE));
	carre(6, 0);
	IDirect3DDevice9_SetRenderState(d, D3DRS_CULLMODE, D3DCULL_NONE);
	OK(IDirect3DStateBlock9_Apply(enreg));
	printf("apres Apply : melange %lu, cull %lu\n", etat(D3DRS_ALPHABLENDENABLE), etat(D3DRS_CULLMODE));
	carre(7, 2);
	IDirect3DDevice9_SetRenderState(d, D3DRS_ALPHABLENDENABLE, FALSE);
	OK(IDirect3DStateBlock9_Capture(enreg));
	IDirect3DDevice9_SetRenderState(d, D3DRS_ALPHABLENDENABLE, TRUE);
	OK(IDirect3DStateBlock9_Apply(enreg));
	printf("apres Capture : melange %lu\n", etat(D3DRS_ALPHABLENDENABLE));
	IDirect3DDevice9_EndScene(d);
	capture("d9-blocs.bmp");
	IDirect3DStateBlock9_Release(tout);
	IDirect3DStateBlock9_Release(enreg);
	IDirect3DDevice9_SetTexture(d, 0, NULL);
	IDirect3DCubeTexture9_Release(cube);
}
int main(int argc, char **argv) {
	arguments(argc, argv);
	HWND h = fenetre("Essai Direct3D 9");
	IDirect3D9 *d3 = Direct3DCreate9(D3D_SDK_VERSION);
	if (!d3) { printf("echec : Direct3DCreate9\n"); return 1; }
	D3DADAPTER_IDENTIFIER9 id;
	OK(IDirect3D9_GetAdapterIdentifier(d3, 0, 0, &id));
	D3DCAPS9 caps;
	OK(IDirect3D9_GetDeviceCaps(d3, 0, D3DDEVTYPE_HAL, &caps));
	printf("puce %s, vs %#lx ps %#lx\n", id.Description, caps.VertexShaderVersion, caps.PixelShaderVersion);
	D3DPRESENT_PARAMETERS pp = {.BackBufferWidth = LARG, .BackBufferHeight = HAUT, .BackBufferFormat = D3DFMT_X8R8G8B8, .BackBufferCount = 1,
		.SwapEffect = D3DSWAPEFFECT_DISCARD, .hDeviceWindow = h, .Windowed = TRUE, .EnableAutoDepthStencil = TRUE, .AutoDepthStencilFormat = D3DFMT_D24S8};
	if (!synchro) pp.PresentationInterval = D3DPRESENT_INTERVAL_IMMEDIATE;
	OK(IDirect3D9_CreateDevice(d3, 0, D3DDEVTYPE_HAL, h, D3DCREATE_HARDWARE_VERTEXPROCESSING, &pp, &d));
	IDirect3DSurface9 *ecran;
	OK(IDirect3DDevice9_GetRenderTarget(d, 0, &ecran));
	OK(IDirect3DDevice9_CreateRenderTarget(d, LARG, HAUT, D3DFMT_A8R8G8B8, D3DMULTISAMPLE_NONE, 0, FALSE, &rt, NULL));
	OK(IDirect3DDevice9_CreateOffscreenPlainSurface(d, LARG, HAUT, D3DFMT_A8R8G8B8, D3DPOOL_SYSTEMMEM, &copie, NULL));
	OK(IDirect3DDevice9_SetRenderTarget(d, 0, rt));

	triangle();
	capture("d9-triangle.bmp");

	// cube : sommets et indices
	Som s36[36];
	cube(s36);
	IDirect3DVertexBuffer9 *vb;
	IDirect3DIndexBuffer9 *ib;
	OK(IDirect3DDevice9_CreateVertexBuffer(d, 36 * sizeof(Sommet), D3DUSAGE_WRITEONLY, 0, D3DPOOL_MANAGED, &vb, NULL));
	OK(IDirect3DDevice9_CreateIndexBuffer(d, 36 * 2, D3DUSAGE_WRITEONLY, D3DFMT_INDEX16, D3DPOOL_MANAGED, &ib, NULL));
	Sommet *sm;
	WORD *ix;
	OK(IDirect3DVertexBuffer9_Lock(vb, 0, 0, (void **)&sm, 0));
	static const float nf[6][3] = {{0, 0, -1}, {1, 0, 0}, {0, 0, 1}, {-1, 0, 0}, {0, 1, 0}, {0, -1, 0}};
	for (int i = 0; i < 36; i++) sm[i] = (Sommet){s36[i].x, s36[i].y, s36[i].z, nf[i / 6][0], nf[i / 6][1], nf[i / 6][2], s36[i].u, s36[i].v};
	IDirect3DVertexBuffer9_Unlock(vb);
	OK(IDirect3DIndexBuffer9_Lock(ib, 0, 0, (void **)&ix, 0));
	for (int i = 0; i < 36; i++) ix[i] = i;
	IDirect3DIndexBuffer9_Unlock(ib);
	static unsigned char tx[64 * 64 * 4];
	damier(tx, 64);
	IDirect3DTexture9 *image;
	OK(IDirect3DDevice9_CreateTexture(d, 64, 64, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &image, NULL));
	D3DLOCKED_RECT l;
	OK(IDirect3DTexture9_LockRect(image, 0, &l, NULL, 0));
	for (int y = 0; y < 64; y++) memcpy((char *)l.pBits + y * l.Pitch, tx + y * 64 * 4, 64 * 4);
	IDirect3DTexture9_UnlockRect(image, 0);
	D3DVERTEXELEMENT9 el[] = {{0, 0, D3DDECLTYPE_FLOAT3, 0, D3DDECLUSAGE_POSITION, 0}, {0, 12, D3DDECLTYPE_FLOAT3, 0, D3DDECLUSAGE_NORMAL, 0},
		{0, 24, D3DDECLTYPE_FLOAT2, 0, D3DDECLUSAGE_TEXCOORD, 0}, D3DDECL_END()};
	IDirect3DVertexDeclaration9 *decl;
	OK(IDirect3DDevice9_CreateVertexDeclaration(d, el, &decl));
	IDirect3DVertexShader9 *vs, *vs2;
	IDirect3DPixelShader9 *ps, *ps2;
	OK(IDirect3DDevice9_CreateVertexShader(d, (const DWORD *)t9_vs, &vs));
	OK(IDirect3DDevice9_CreatePixelShader(d, (const DWORD *)t9_ps, &ps));
	OK(IDirect3DDevice9_CreateVertexShader(d, (const DWORD *)t9_vs_deux, &vs2));
	OK(IDirect3DDevice9_CreatePixelShader(d, (const DWORD *)t9_ps_deux, &ps2));
	IDirect3DTexture9 *toile;
	IDirect3DSurface9 *toile_s;
	OK(IDirect3DDevice9_CreateTexture(d, 128, 128, 1, D3DUSAGE_RENDERTARGET, D3DFMT_A8R8G8B8, D3DPOOL_DEFAULT, &toile, NULL));
	OK(IDirect3DTexture9_GetSurfaceLevel(toile, 0, &toile_s));

	DWORD t0 = GetTickCount();
	for (int img = 0; pompe() && img < images; img++) {
		float a = 0.6f + img * 0.03f;
		Mat monde = mul(rot_y(a), rot_x(0.5f)), vue = trans(0, 0, 5), proj = persp(1.0f, (float)LARG / HAUT, 1, 20);
		D3DMATRIX mm = dm(monde), mv = dm(vue), mp = dm(proj);
		// 1. pipeline fixe
		IDirect3DDevice9_SetRenderTarget(d, 0, rt);
		IDirect3DDevice9_Clear(d, 0, NULL, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER, 0xff304050, 1, 0);
		IDirect3DDevice9_BeginScene(d);
		IDirect3DDevice9_SetRenderState(d, D3DRS_CULLMODE, D3DCULL_CCW);
		IDirect3DDevice9_SetRenderState(d, D3DRS_ZENABLE, TRUE);
		IDirect3DDevice9_SetTransform(d, D3DTS_WORLD, &mm);
		IDirect3DDevice9_SetTransform(d, D3DTS_VIEW, &mv);
		IDirect3DDevice9_SetTransform(d, D3DTS_PROJECTION, &mp);
		D3DLIGHT9 lu = {.Type = D3DLIGHT_DIRECTIONAL, .Diffuse = {1, 0.9f, 0.8f, 1}, .Direction = {0.4f, -0.5f, 0.8f}};
		D3DMATERIAL9 mat = {.Diffuse = {0.9f, 0.9f, 0.9f, 1}, .Ambient = {1, 1, 1, 1}};
		IDirect3DDevice9_SetLight(d, 0, &lu);
		IDirect3DDevice9_LightEnable(d, 0, TRUE);
		IDirect3DDevice9_SetMaterial(d, &mat);
		IDirect3DDevice9_SetRenderState(d, D3DRS_LIGHTING, TRUE);
		IDirect3DDevice9_SetRenderState(d, D3DRS_AMBIENT, 0xff404040);
		float debut = 3.5f, fin = 9;
		IDirect3DDevice9_SetRenderState(d, D3DRS_FOGENABLE, TRUE);
		IDirect3DDevice9_SetRenderState(d, D3DRS_FOGCOLOR, 0xff304050);
		IDirect3DDevice9_SetRenderState(d, D3DRS_FOGVERTEXMODE, D3DFOG_LINEAR);
		IDirect3DDevice9_SetRenderState(d, D3DRS_FOGSTART, *(DWORD *)&debut);
		IDirect3DDevice9_SetRenderState(d, D3DRS_FOGEND, *(DWORD *)&fin);
		IDirect3DDevice9_SetTexture(d, 0, (IDirect3DBaseTexture9 *)image);
		IDirect3DDevice9_SetSamplerState(d, 0, D3DSAMP_MAGFILTER, D3DTEXF_LINEAR);
		IDirect3DDevice9_SetSamplerState(d, 0, D3DSAMP_MINFILTER, D3DTEXF_LINEAR);
		IDirect3DDevice9_SetTextureStageState(d, 0, D3DTSS_COLOROP, D3DTOP_MODULATE);
		IDirect3DDevice9_SetFVF(d, D3DFVF_XYZ | D3DFVF_NORMAL | D3DFVF_TEX1);
		IDirect3DDevice9_SetStreamSource(d, 0, vb, 0, sizeof(Sommet));
		IDirect3DDevice9_SetIndices(d, ib);
		IDirect3DDevice9_DrawIndexedPrimitive(d, D3DPT_TRIANGLELIST, 0, 0, 36, 0, 12);
		IDirect3DDevice9_SetRenderState(d, D3DRS_FOGENABLE, FALSE);
		IDirect3DDevice9_EndScene(d);
		if (!img) capture("d9-fixe.bmp");
		// 2. shaders 3.0 : d'abord dans une texture, qui sert ensuite d'image
		Mat t = transpose(mul(mul(monde, vue), proj));
		float lum[4] = {-0.4f, 0.6f, -0.7f, 0}, table[16] = {1, 0.5f, 0.2f, 0, 0.2f, 1, 0.5f, 0, 0.4f, 0.3f, 1, 0, 0.9f, 0.9f, 0.9f, 0};
		int tours[4] = {3, 0, 0, 0};
		BOOL inv = TRUE;
		IDirect3DDevice9_SetVertexDeclaration(d, decl);
		IDirect3DDevice9_SetVertexShader(d, vs);
		IDirect3DDevice9_SetPixelShader(d, ps);
		IDirect3DDevice9_SetVertexShaderConstantF(d, 0, &t.m[0][0], 4);
		IDirect3DDevice9_SetVertexShaderConstantF(d, 5, table, 4);
		IDirect3DDevice9_SetVertexShaderConstantI(d, 0, tours, 1);
		IDirect3DDevice9_SetPixelShaderConstantF(d, 4, lum, 1);
		IDirect3DDevice9_SetPixelShaderConstantB(d, 0, &inv, 1);
		IDirect3DDevice9_SetSamplerState(d, 0, D3DSAMP_ADDRESSU, D3DTADDRESS_WRAP);
		IDirect3DDevice9_SetRenderTarget(d, 0, toile_s);
		IDirect3DDevice9_Clear(d, 0, NULL, D3DCLEAR_TARGET, 0xff802020, 1, 0);
		IDirect3DDevice9_SetRenderState(d, D3DRS_ZENABLE, FALSE);
		IDirect3DDevice9_BeginScene(d);
		IDirect3DDevice9_DrawIndexedPrimitive(d, D3DPT_TRIANGLELIST, 0, 0, 36, 0, 12);
		IDirect3DDevice9_EndScene(d);
		IDirect3DDevice9_SetRenderTarget(d, 0, rt);
		IDirect3DDevice9_SetRenderState(d, D3DRS_ZENABLE, TRUE);
		IDirect3DDevice9_Clear(d, 0, NULL, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER, 0xff404040, 1, 0);
		IDirect3DDevice9_SetTexture(d, 0, (IDirect3DBaseTexture9 *)toile);
		IDirect3DDevice9_BeginScene(d);
		IDirect3DDevice9_DrawIndexedPrimitive(d, D3DPT_TRIANGLELIST, 0, 0, 36, 0, 12);
		IDirect3DDevice9_EndScene(d);
		if (!img) capture("d9-shader.bmp");
		// 3. shaders 2.0
		IDirect3DDevice9_SetTexture(d, 0, (IDirect3DBaseTexture9 *)image);
		IDirect3DDevice9_SetVertexShader(d, vs2);
		IDirect3DDevice9_SetPixelShader(d, ps2);
		IDirect3DDevice9_SetVertexShaderConstantF(d, 0, &t.m[0][0], 4);
		IDirect3DDevice9_SetPixelShaderConstantF(d, 4, lum, 1);
		IDirect3DDevice9_Clear(d, 0, NULL, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER, 0xff202020, 1, 0);
		IDirect3DDevice9_BeginScene(d);
		IDirect3DDevice9_DrawIndexedPrimitive(d, D3DPT_TRIANGLELIST, 0, 0, 36, 0, 12);
		IDirect3DDevice9_EndScene(d);
		if (!img) capture("d9-shader2.bmp");
		IDirect3DDevice9_SetVertexShader(d, NULL);
		IDirect3DDevice9_SetPixelShader(d, NULL);
		if (montre) {
			IDirect3DDevice9_StretchRect(d, rt, NULL, ecran, NULL, D3DTEXF_NONE);
			OK(IDirect3DDevice9_Present(d, NULL, NULL, NULL, NULL));
		}
	}
	if (images > 1) printf("%d images en %lu ms\n", images, GetTickCount() - t0);
	blocs();
	// Reset : liberer ce qui est dans la puce, tout revient par defaut
	IDirect3DDevice9_SetRenderTarget(d, 0, ecran);
	IDirect3DDevice9_SetTexture(d, 0, NULL);
	IDirect3DSurface9_Release(rt);
	IDirect3DSurface9_Release(toile_s);
	IDirect3DTexture9_Release(toile);
	IDirect3DSurface9_Release(ecran);
	pp.BackBufferCount = 1;
	OK(IDirect3DDevice9_Reset(d, &pp));
	OK(IDirect3DDevice9_TestCooperativeLevel(d));
	printf("apres Reset : lumiere %lu, cull %lu\n", etat(D3DRS_LIGHTING), etat(D3DRS_CULLMODE));
	OK(IDirect3DDevice9_CreateRenderTarget(d, LARG, HAUT, D3DFMT_A8R8G8B8, D3DMULTISAMPLE_NONE, 0, FALSE, &rt, NULL));
	OK(IDirect3DDevice9_SetRenderTarget(d, 0, rt));
	triangle();
	capture("d9-reset.bmp");
	printf("fini\n");
	return 0;
}
