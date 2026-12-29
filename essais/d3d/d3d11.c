// Direct3D 11 : triangle sans tampon (instances, melange), cube texture (tampons, profondeur), calculs dans le shader.
// Sous Windows : pilote logiciel WARP, sans fenetre visible. « montre » : chaine d'echange dans la fenetre.
#define COBJMACROS
#include "commun.h"
#include <d3d11.h>
#include <stdint.h>
typedef struct { Mat mvp; float teinte[4]; float table[8][4]; unsigned entiers[4]; } Cadre;
#include "t11_vs.h"
#include "t11_ps.h"
#include "t11_vs_tri.h"
#include "t11_ps_tri.h"
#include "t11_ps_calc.h"
#define OK(x) do { HRESULT h_ = (x); if (FAILED(h_)) { printf("echec ligne %d : 0x%08lx\n", __LINE__, h_); exit(1); } } while (0)
static ID3D11Device *d;
static ID3D11DeviceContext *c;
static void capture(ID3D11Texture2D *rt, const char *nom) {
	D3D11_TEXTURE2D_DESC t;
	ID3D11Texture2D_GetDesc(rt, &t);
	t.Usage = D3D11_USAGE_STAGING; t.BindFlags = 0; t.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
	ID3D11Texture2D *s;
	OK(ID3D11Device_CreateTexture2D(d, &t, NULL, &s));
	ID3D11DeviceContext_CopyResource(c, (ID3D11Resource *)s, (ID3D11Resource *)rt);
	D3D11_MAPPED_SUBRESOURCE m;
	OK(ID3D11DeviceContext_Map(c, (ID3D11Resource *)s, 0, D3D11_MAP_READ, 0, &m));
	static unsigned char px[LARG * HAUT * 4];
	for (int y = 0; y < HAUT; y++) for (int x = 0; x < LARG; x++) {
		const unsigned char *p = (unsigned char *)m.pData + y * m.RowPitch + x * 4;
		unsigned char *o = px + (y * LARG + x) * 4;
		o[0] = p[2]; o[1] = p[1]; o[2] = p[0]; o[3] = p[3];
	}
	ID3D11DeviceContext_Unmap(c, (ID3D11Resource *)s, 0);
	ID3D11Texture2D_Release(s);
	ecrit_bmp(nom, px, LARG, HAUT, LARG * 4, 0);
}
int main(int argc, char **argv) {
	arguments(argc, argv);
	HWND h = fenetre("Essai Direct3D 11");
	D3D_FEATURE_LEVEL fl;
	IDXGISwapChain *sc = NULL;
	D3D_DRIVER_TYPE type = montre ? D3D_DRIVER_TYPE_HARDWARE : D3D_DRIVER_TYPE_WARP;
	if (montre) {
		DXGI_SWAP_CHAIN_DESC sd = {.BufferDesc = {.Width = LARG, .Height = HAUT, .Format = DXGI_FORMAT_R8G8B8A8_UNORM}, .SampleDesc = {1, 0},
			.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT, .BufferCount = 2, .OutputWindow = h, .Windowed = TRUE};
		OK(D3D11CreateDeviceAndSwapChain(NULL, type, NULL, 0, NULL, 0, D3D11_SDK_VERSION, &sd, &sc, &d, &fl, &c));
	} else OK(D3D11CreateDevice(NULL, type, NULL, 0, NULL, 0, D3D11_SDK_VERSION, &d, &fl, &c));
	printf("niveau %#x\n", fl);
	IDXGIDevice *xd; IDXGIAdapter *ad; DXGI_ADAPTER_DESC add;
	OK(ID3D11Device_QueryInterface(d, &IID_IDXGIDevice, (void **)&xd));
	OK(IDXGIDevice_GetAdapter(xd, &ad));
	OK(IDXGIAdapter_GetDesc(ad, &add));
	printf("puce %ls\n", add.Description);

	D3D11_TEXTURE2D_DESC td = {.Width = LARG, .Height = HAUT, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R8G8B8A8_UNORM, .SampleDesc = {1, 0}, .BindFlags = D3D11_BIND_RENDER_TARGET};
	ID3D11Texture2D *rt, *zt, *image;
	OK(ID3D11Device_CreateTexture2D(d, &td, NULL, &rt));
	ID3D11RenderTargetView *rtv, *ecran = NULL;
	OK(ID3D11Device_CreateRenderTargetView(d, (ID3D11Resource *)rt, NULL, &rtv));
	ID3D11Texture2D *dos = NULL;
	if (sc) { OK(IDXGISwapChain_GetBuffer(sc, 0, &IID_ID3D11Texture2D, (void **)&dos)); OK(ID3D11Device_CreateRenderTargetView(d, (ID3D11Resource *)dos, NULL, &ecran)); }
	td.Format = DXGI_FORMAT_D24_UNORM_S8_UINT; td.BindFlags = D3D11_BIND_DEPTH_STENCIL;
	OK(ID3D11Device_CreateTexture2D(d, &td, NULL, &zt));
	ID3D11DepthStencilView *dsv;
	OK(ID3D11Device_CreateDepthStencilView(d, (ID3D11Resource *)zt, NULL, &dsv));

	static unsigned char tx[64 * 64 * 4];
	damier(tx, 64);
	D3D11_TEXTURE2D_DESC id = {.Width = 64, .Height = 64, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R8G8B8A8_UNORM, .SampleDesc = {1, 0}, .BindFlags = D3D11_BIND_SHADER_RESOURCE};
	D3D11_SUBRESOURCE_DATA init = {tx, 64 * 4, 0};
	OK(ID3D11Device_CreateTexture2D(d, &id, &init, &image));
	ID3D11ShaderResourceView *srv;
	OK(ID3D11Device_CreateShaderResourceView(d, (ID3D11Resource *)image, NULL, &srv));
	D3D11_SAMPLER_DESC sm = {.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR, .AddressU = D3D11_TEXTURE_ADDRESS_WRAP, .AddressV = D3D11_TEXTURE_ADDRESS_WRAP, .AddressW = D3D11_TEXTURE_ADDRESS_WRAP, .MaxLOD = 100};
	ID3D11SamplerState *smp;
	OK(ID3D11Device_CreateSamplerState(d, &sm, &smp));

	ID3D11VertexShader *vs, *vst;
	ID3D11PixelShader *ps, *pst, *psc;
	OK(ID3D11Device_CreateVertexShader(d, t11_vs, sizeof t11_vs, NULL, &vs));
	OK(ID3D11Device_CreateVertexShader(d, t11_vs_tri, sizeof t11_vs_tri, NULL, &vst));
	OK(ID3D11Device_CreatePixelShader(d, t11_ps, sizeof t11_ps, NULL, &ps));
	OK(ID3D11Device_CreatePixelShader(d, t11_ps_tri, sizeof t11_ps_tri, NULL, &pst));
	OK(ID3D11Device_CreatePixelShader(d, t11_ps_calc, sizeof t11_ps_calc, NULL, &psc));
	D3D11_INPUT_ELEMENT_DESC el[] = {
		{"POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0},
		{"TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, D3D11_APPEND_ALIGNED_ELEMENT, D3D11_INPUT_PER_VERTEX_DATA, 0},
		{"COLOR", 0, DXGI_FORMAT_R8G8B8A8_UNORM, 0, D3D11_APPEND_ALIGNED_ELEMENT, D3D11_INPUT_PER_VERTEX_DATA, 0}};
	ID3D11InputLayout *il;
	OK(ID3D11Device_CreateInputLayout(d, el, 3, t11_vs, sizeof t11_vs, &il));

	Som v[36];
	cube(v);
	unsigned short ind[36];
	for (int i = 0; i < 36; i++) ind[i] = i;
	D3D11_BUFFER_DESC bd = {.ByteWidth = sizeof v, .Usage = D3D11_USAGE_IMMUTABLE, .BindFlags = D3D11_BIND_VERTEX_BUFFER};
	D3D11_SUBRESOURCE_DATA vi = {v}, ii = {ind};
	ID3D11Buffer *vb, *ib, *cb;
	OK(ID3D11Device_CreateBuffer(d, &bd, &vi, &vb));
	bd.ByteWidth = sizeof ind; bd.BindFlags = D3D11_BIND_INDEX_BUFFER;
	OK(ID3D11Device_CreateBuffer(d, &bd, &ii, &ib));
	D3D11_BUFFER_DESC cd = {.ByteWidth = sizeof(Cadre), .Usage = D3D11_USAGE_DYNAMIC, .BindFlags = D3D11_BIND_CONSTANT_BUFFER, .CPUAccessFlags = D3D11_CPU_ACCESS_WRITE};
	OK(ID3D11Device_CreateBuffer(d, &cd, NULL, &cb));
	D3D11_BLEND_DESC bl = {0};
	bl.RenderTarget[0] = (D3D11_RENDER_TARGET_BLEND_DESC){TRUE, D3D11_BLEND_SRC_ALPHA, D3D11_BLEND_INV_SRC_ALPHA, D3D11_BLEND_OP_ADD, D3D11_BLEND_ONE, D3D11_BLEND_ZERO, D3D11_BLEND_OP_ADD, 15};
	ID3D11BlendState *melange;
	OK(ID3D11Device_CreateBlendState(d, &bl, &melange));

	D3D11_VIEWPORT vp = {0, 0, LARG, HAUT, 0, 1};
	ID3D11DeviceContext_RSSetViewports(c, 1, &vp);
	const float fond[4] = {0.1f, 0.1f, 0.12f, 1};
	UINT pas = sizeof(Som), zero = 0;
	DWORD t0 = GetTickCount();
	for (int i = 0; i < images && pompe(); i++) {
		Cadre k = {.teinte = {1, 1, 1, 1}, .entiers = {20, 3, 0, 0}};
		for (int j = 0; j < 8; j++) { k.table[j][0] = j * 0.008f; k.table[j][1] = j / 7.0f; k.table[j][2] = 1 - j / 7.0f; }
		Mat m = mul(mul(mul(rot_y(0.7f + i * 0.02f), rot_x(-0.5f + i * 0.01f)), trans(0, 0, 4.5f)), persp(1.0f, (float)LARG / HAUT, 0.5f, 20));
		// HLSL range les matrices par colonnes
		for (int a = 0; a < 4; a++) for (int b = 0; b < 4; b++) k.mvp.m[a][b] = m.m[b][a];
		D3D11_MAPPED_SUBRESOURCE mp;
		OK(ID3D11DeviceContext_Map(c, (ID3D11Resource *)cb, 0, D3D11_MAP_WRITE_DISCARD, 0, &mp));
		memcpy(mp.pData, &k, sizeof k);
		ID3D11DeviceContext_Unmap(c, (ID3D11Resource *)cb, 0);
		ID3D11DeviceContext_VSSetConstantBuffers(c, 0, 1, &cb);
		ID3D11DeviceContext_PSSetConstantBuffers(c, 0, 1, &cb);
		ID3D11DeviceContext_PSSetShaderResources(c, 0, 1, &srv);
		ID3D11DeviceContext_PSSetSamplers(c, 0, 1, &smp);
		ID3D11DeviceContext_IASetPrimitiveTopology(c, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
		for (int scene = sc && i ? 1 : 0; scene < 3; scene++) {
			if (sc && i && scene != 1) continue;
			ID3D11DeviceContext_OMSetRenderTargets(c, 1, &rtv, dsv);
			ID3D11DeviceContext_ClearRenderTargetView(c, rtv, fond);
			ID3D11DeviceContext_ClearDepthStencilView(c, dsv, D3D11_CLEAR_DEPTH, 1, 0);
			if (scene == 0) {
				ID3D11DeviceContext_IASetInputLayout(c, NULL);
				ID3D11DeviceContext_VSSetShader(c, vst, NULL, 0);
				ID3D11DeviceContext_PSSetShader(c, pst, NULL, 0);
				ID3D11DeviceContext_OMSetBlendState(c, melange, NULL, 0xffffffff);
				ID3D11DeviceContext_DrawInstanced(c, 3, 2, 0, 0);
				ID3D11DeviceContext_OMSetBlendState(c, NULL, NULL, 0xffffffff);
			} else {
				ID3D11DeviceContext_IASetInputLayout(c, il);
				ID3D11DeviceContext_IASetVertexBuffers(c, 0, 1, &vb, &pas, &zero);
				ID3D11DeviceContext_IASetIndexBuffer(c, ib, DXGI_FORMAT_R16_UINT, 0);
				ID3D11DeviceContext_VSSetShader(c, vs, NULL, 0);
				ID3D11DeviceContext_PSSetShader(c, scene == 1 ? ps : psc, NULL, 0);
				if (scene == 1) ID3D11DeviceContext_DrawIndexed(c, 36, 0, 0);
				else {
					Som q[6] = {{-1, 1, 0, 0, 0, {255, 255, 255, 255}}, {1, 1, 0, 1, 0, {255, 255, 255, 255}}, {1, -1, 0, 1, 1, {255, 255, 255, 255}},
						{-1, 1, 0, 0, 0, {255, 255, 255, 255}}, {1, -1, 0, 1, 1, {255, 255, 255, 255}}, {-1, -1, 0, 0, 1, {255, 255, 255, 255}}};
					D3D11_BUFFER_DESC qd = {.ByteWidth = sizeof q, .BindFlags = D3D11_BIND_VERTEX_BUFFER};
					D3D11_SUBRESOURCE_DATA qi = {q};
					ID3D11Buffer *qb;
					OK(ID3D11Device_CreateBuffer(d, &qd, &qi, &qb));
					Mat un = {{{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}, {0, 0, 0, 1}}};
					k.mvp = un;
					OK(ID3D11DeviceContext_Map(c, (ID3D11Resource *)cb, 0, D3D11_MAP_WRITE_DISCARD, 0, &mp));
					memcpy(mp.pData, &k, sizeof k);
					ID3D11DeviceContext_Unmap(c, (ID3D11Resource *)cb, 0);
					ID3D11DeviceContext_IASetVertexBuffers(c, 0, 1, &qb, &pas, &zero);
					ID3D11DeviceContext_Draw(c, 6, 0);
					ID3D11Buffer_Release(qb);
				}
			}
			if (!i) capture(rt, scene == 0 ? "d11-triangle.bmp" : scene == 1 ? "d11-cube.bmp" : "d11-calcul.bmp");
		}
		if (sc && i) {
			ID3D11DeviceContext_CopyResource(c, (ID3D11Resource *)dos, (ID3D11Resource *)rt);
			OK(IDXGISwapChain_Present(sc, synchro, 0));
		}
	}
	if (images > 1) printf("%d images en %lu ms\n", images, GetTickCount() - t0);
	printf("fin\n");
	return 0;
}
