// Direct3D 10 : cube texture (tampon dynamique par Map, chaine d'echange, profondeur, geometrie, melange).
// Sous Windows : WARP, fenetre cachee. « montre » : presente dans la fenetre.
#define COBJMACROS
#include "commun.h"
#include <d3d10.h>
#include <stdint.h>
#include "t10_vs.h"
#include "t10_gs.h"
#include "t10_ps.h"
#define OK(x) do { HRESULT h_ = (x); if (FAILED(h_)) { printf("echec ligne %d : 0x%08lx\n", __LINE__, h_); exit(1); } } while (0)
static ID3D10Device *d;
static void capture(ID3D10Texture2D *rt, const char *nom) {
	D3D10_TEXTURE2D_DESC t;
	ID3D10Texture2D_GetDesc(rt, &t);
	t.Usage = D3D10_USAGE_STAGING; t.BindFlags = 0; t.CPUAccessFlags = D3D10_CPU_ACCESS_READ; t.MiscFlags = 0;
	ID3D10Texture2D *s;
	OK(ID3D10Device_CreateTexture2D(d, &t, NULL, &s));
	ID3D10Device_CopyResource(d, (ID3D10Resource *)s, (ID3D10Resource *)rt);
	D3D10_MAPPED_TEXTURE2D m;
	OK(ID3D10Texture2D_Map(s, 0, D3D10_MAP_READ, 0, &m));
	static unsigned char px[LARG * HAUT * 4];
	for (int y = 0; y < HAUT; y++) for (int x = 0; x < LARG; x++) {
		const unsigned char *p = (unsigned char *)m.pData + y * m.RowPitch + x * 4;
		unsigned char *o = px + (y * LARG + x) * 4;
		o[0] = p[2]; o[1] = p[1]; o[2] = p[0]; o[3] = p[3];
	}
	ID3D10Texture2D_Unmap(s, 0);
	ID3D10Texture2D_Release(s);
	ecrit_bmp(nom, px, LARG, HAUT, LARG * 4, 0);
}
int main(int argc, char **argv) {
	arguments(argc, argv);
	HWND h = fenetre("Essai Direct3D 10");
	DXGI_SWAP_CHAIN_DESC sd = {.BufferDesc = {.Width = LARG, .Height = HAUT, .Format = DXGI_FORMAT_R8G8B8A8_UNORM}, .SampleDesc = {1, 0},
		.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT, .BufferCount = 1, .OutputWindow = h, .Windowed = TRUE};
	IDXGISwapChain *sc;
	OK(D3D10CreateDeviceAndSwapChain(NULL, montre ? D3D10_DRIVER_TYPE_HARDWARE : D3D10_DRIVER_TYPE_WARP, NULL, 0, D3D10_SDK_VERSION, &sd, &sc, &d));
	ID3D10Texture2D *dos, *zt, *image;
	OK(IDXGISwapChain_GetBuffer(sc, 0, &IID_ID3D10Texture2D, (void **)&dos));
	ID3D10RenderTargetView *rtv;
	OK(ID3D10Device_CreateRenderTargetView(d, (ID3D10Resource *)dos, NULL, &rtv));
	D3D10_TEXTURE2D_DESC td = {.Width = LARG, .Height = HAUT, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_D32_FLOAT, .SampleDesc = {1, 0}, .BindFlags = D3D10_BIND_DEPTH_STENCIL};
	OK(ID3D10Device_CreateTexture2D(d, &td, NULL, &zt));
	ID3D10DepthStencilView *dsv;
	OK(ID3D10Device_CreateDepthStencilView(d, (ID3D10Resource *)zt, NULL, &dsv));
	static unsigned char tx[64 * 64 * 4];
	damier(tx, 64);
	D3D10_TEXTURE2D_DESC id = {.Width = 64, .Height = 64, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R8G8B8A8_UNORM, .SampleDesc = {1, 0}, .BindFlags = D3D10_BIND_SHADER_RESOURCE};
	D3D10_SUBRESOURCE_DATA init = {tx, 64 * 4, 0};
	OK(ID3D10Device_CreateTexture2D(d, &id, &init, &image));
	ID3D10ShaderResourceView *srv;
	OK(ID3D10Device_CreateShaderResourceView(d, (ID3D10Resource *)image, NULL, &srv));
	D3D10_SAMPLER_DESC sm = {.Filter = D3D10_FILTER_MIN_MAG_MIP_LINEAR, .AddressU = D3D10_TEXTURE_ADDRESS_WRAP, .AddressV = D3D10_TEXTURE_ADDRESS_WRAP, .AddressW = D3D10_TEXTURE_ADDRESS_WRAP, .MaxLOD = 100};
	ID3D10SamplerState *smp;
	OK(ID3D10Device_CreateSamplerState(d, &sm, &smp));
	Som s36[36];
	cube(s36);
	D3D10_BUFFER_DESC bv = {.ByteWidth = sizeof s36, .Usage = D3D10_USAGE_DYNAMIC, .BindFlags = D3D10_BIND_VERTEX_BUFFER, .CPUAccessFlags = D3D10_CPU_ACCESS_WRITE};
	ID3D10Buffer *vb, *cb;
	OK(ID3D10Device_CreateBuffer(d, &bv, NULL, &vb));
	void *p;
	OK(ID3D10Buffer_Map(vb, D3D10_MAP_WRITE_DISCARD, 0, &p));
	memcpy(p, s36, sizeof s36);
	ID3D10Buffer_Unmap(vb);
	D3D10_BUFFER_DESC bc = {.ByteWidth = 80, .Usage = D3D10_USAGE_DEFAULT, .BindFlags = D3D10_BIND_CONSTANT_BUFFER};
	OK(ID3D10Device_CreateBuffer(d, &bc, NULL, &cb));
	ID3D10VertexShader *vs;
	ID3D10GeometryShader *gs;
	ID3D10PixelShader *ps;
	OK(ID3D10Device_CreateVertexShader(d, t10_vs, sizeof t10_vs, &vs));
	OK(ID3D10Device_CreateGeometryShader(d, t10_gs, sizeof t10_gs, &gs));
	OK(ID3D10Device_CreatePixelShader(d, t10_ps, sizeof t10_ps, &ps));
	D3D10_INPUT_ELEMENT_DESC el[] = {{"POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, D3D10_INPUT_PER_VERTEX_DATA, 0},
		{"TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 12, D3D10_INPUT_PER_VERTEX_DATA, 0}};
	ID3D10InputLayout *il;
	OK(ID3D10Device_CreateInputLayout(d, el, 2, t10_vs, sizeof t10_vs, &il));
	D3D10_BLEND_DESC bd = {.BlendEnable = {TRUE}, .SrcBlend = D3D10_BLEND_SRC_ALPHA, .DestBlend = D3D10_BLEND_INV_SRC_ALPHA, .BlendOp = D3D10_BLEND_OP_ADD,
		.SrcBlendAlpha = D3D10_BLEND_ONE, .DestBlendAlpha = D3D10_BLEND_ZERO, .BlendOpAlpha = D3D10_BLEND_OP_ADD, .RenderTargetWriteMask = {15}};
	ID3D10BlendState *bl;
	OK(ID3D10Device_CreateBlendState(d, &bd, &bl));
	D3D10_VIEWPORT vp = {0, 0, LARG, HAUT, 0, 1};
	DWORD t0 = GetTickCount();
	for (int img = 0; pompe() && img < images; img++) {
		float a = 0.6f + img * 0.03f;
		struct { Mat m; float t[4]; } k = {mul(mul(mul(rot_y(a), rot_x(0.5f)), trans(0, 0, 5)), persp(1.0f, (float)LARG / HAUT, 1, 20)), {1, 0.9f, 0.7f, 0.8f}};
		Mat t;
		for (int i = 0; i < 4; i++) for (int j = 0; j < 4; j++) t.m[i][j] = k.m.m[j][i];
		k.m = t;
		ID3D10Device_UpdateSubresource(d, (ID3D10Resource *)cb, 0, NULL, &k, 0, 0);
		float fond[4] = {0.15f, 0.2f, 0.3f, 1}, f[4] = {0};
		ID3D10Device_ClearRenderTargetView(d, rtv, fond);
		ID3D10Device_ClearDepthStencilView(d, dsv, D3D10_CLEAR_DEPTH, 1, 0);
		ID3D10Device_OMSetRenderTargets(d, 1, &rtv, dsv);
		ID3D10Device_OMSetBlendState(d, bl, f, ~0u);
		ID3D10Device_RSSetViewports(d, 1, &vp);
		ID3D10Device_IASetInputLayout(d, il);
		UINT pas = sizeof(Som), zero = 0;
		ID3D10Device_IASetVertexBuffers(d, 0, 1, &vb, &pas, &zero);
		ID3D10Device_IASetPrimitiveTopology(d, D3D10_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
		ID3D10Device_VSSetShader(d, vs);
		ID3D10Device_VSSetConstantBuffers(d, 0, 1, &cb);
		ID3D10Device_GSSetShader(d, gs);
		ID3D10Device_PSSetShader(d, ps);
		ID3D10Device_PSSetConstantBuffers(d, 0, 1, &cb);
		ID3D10Device_PSSetShaderResources(d, 0, 1, &srv);
		ID3D10Device_PSSetSamplers(d, 0, 1, &smp);
		ID3D10Device_Draw(d, 36, 0);
		if (!img) capture(dos, "d10-cube.bmp");
		if (montre) OK(IDXGISwapChain_Present(sc, synchro, 0));
	}
	if (images > 1) printf("%d images en %lu ms\n", images, GetTickCount() - t0);
	D3D10_BUFFER_DESC relu;
	ID3D10Buffer_GetDesc(cb, &relu);
	ID3D10Device *d2;
	ID3D10Buffer_GetDevice(cb, &d2);
	printf("tampon %u octets, meme peripherique %d\n", relu.ByteWidth, d2 == d);
	printf("fini\n");
	return 0;
}
