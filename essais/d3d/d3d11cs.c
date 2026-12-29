// Direct3D 11 : calcul et geometrie (t11cs.hlsl). Sous Windows : WARP, sans fenetre ; valeurs imprimees et deux images.
#define COBJMACROS
#include "commun.h"
#include <d3d11.h>
#include <stdint.h>
#include "t11cs_cs_somme.h"
#include "t11cs_cs_image.h"
#include "t11cs_cs_relit.h"
#include "t11cs_vs_pt.h"
#include "t11cs_gs_point.h"
#include "t11cs_gs_tri.h"
#include "t11cs_ps_gs.h"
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
static ID3D11Buffer *tampon(unsigned octets, unsigned bind, unsigned misc, unsigned pas, const void *init) {
	D3D11_BUFFER_DESC b = {.ByteWidth = octets, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = bind, .MiscFlags = misc, .StructureByteStride = pas};
	D3D11_SUBRESOURCE_DATA s = {init, 0, 0};
	ID3D11Buffer *r;
	OK(ID3D11Device_CreateBuffer(d, &b, init ? &s : NULL, &r));
	return r;
}
static void lit(ID3D11Buffer *b, unsigned *out, unsigned n) {
	D3D11_BUFFER_DESC desc = {.ByteWidth = n * 4, .Usage = D3D11_USAGE_STAGING, .CPUAccessFlags = D3D11_CPU_ACCESS_READ};
	ID3D11Buffer *s;
	OK(ID3D11Device_CreateBuffer(d, &desc, NULL, &s));
	D3D11_BOX box = {0, 0, 0, n * 4, 1, 1};
	ID3D11DeviceContext_CopySubresourceRegion(c, (ID3D11Resource *)s, 0, 0, 0, 0, (ID3D11Resource *)b, 0, &box);
	D3D11_MAPPED_SUBRESOURCE m;
	OK(ID3D11DeviceContext_Map(c, (ID3D11Resource *)s, 0, D3D11_MAP_READ, 0, &m));
	memcpy(out, m.pData, n * 4);
	ID3D11DeviceContext_Unmap(c, (ID3D11Resource *)s, 0);
	ID3D11Buffer_Release(s);
}
int main(int argc, char **argv) {
	arguments(argc, argv);
	D3D_FEATURE_LEVEL fl;
	OK(D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_WARP, NULL, 0, NULL, 0, D3D11_SDK_VERSION, &d, &fl, &c));
	struct { float x, y; unsigned col; float r; } e[4] = {{10, 0, 1, 0}, {20, 0, 0x5a, 0}, {30, 0, 3, 0}, {40, 0, 4, 0}};
	ID3D11Buffer *in = tampon(sizeof e, D3D11_BIND_SHADER_RESOURCE, D3D11_RESOURCE_MISC_BUFFER_STRUCTURED, 16, e);
	ID3D11Buffer *out = tampon(128 * 4, D3D11_BIND_UNORDERED_ACCESS, D3D11_RESOURCE_MISC_BUFFER_STRUCTURED, 4, NULL);
	ID3D11Buffer *raw = tampon(144 * 4, D3D11_BIND_UNORDERED_ACCESS, D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS, 0, NULL);
	unsigned k[4] = {7, 0, 0, 0};
	ID3D11Buffer *cb = tampon(16, D3D11_BIND_CONSTANT_BUFFER, 0, 0, k);
	ID3D11ShaderResourceView *srv;
	OK(ID3D11Device_CreateShaderResourceView(d, (ID3D11Resource *)in, NULL, &srv));
	ID3D11UnorderedAccessView *uo, *ur, *ui, *un;
	OK(ID3D11Device_CreateUnorderedAccessView(d, (ID3D11Resource *)out, NULL, &uo));
	D3D11_UNORDERED_ACCESS_VIEW_DESC ud = {.Format = DXGI_FORMAT_R32_TYPELESS, .ViewDimension = D3D11_UAV_DIMENSION_BUFFER, .Buffer = {0, 144, D3D11_BUFFER_UAV_FLAG_RAW}};
	OK(ID3D11Device_CreateUnorderedAccessView(d, (ID3D11Resource *)raw, &ud, &ur));
	D3D11_TEXTURE2D_DESC td = {.Width = LARG, .Height = HAUT, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R8G8B8A8_UNORM, .SampleDesc = {1, 0}, .BindFlags = D3D11_BIND_UNORDERED_ACCESS | D3D11_BIND_RENDER_TARGET};
	ID3D11Texture2D *img, *cpt, *rt;
	OK(ID3D11Device_CreateTexture2D(d, &td, NULL, &img));
	OK(ID3D11Device_CreateTexture2D(d, &td, NULL, &rt));
	D3D11_TEXTURE2D_DESC tc = {.Width = 4, .Height = 1, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R32_UINT, .SampleDesc = {1, 0}, .BindFlags = D3D11_BIND_UNORDERED_ACCESS};
	OK(ID3D11Device_CreateTexture2D(d, &tc, NULL, &cpt));
	OK(ID3D11Device_CreateUnorderedAccessView(d, (ID3D11Resource *)img, NULL, &ui));
	OK(ID3D11Device_CreateUnorderedAccessView(d, (ID3D11Resource *)cpt, NULL, &un));
	ID3D11ComputeShader *cs1, *cs2, *cs3;
	OK(ID3D11Device_CreateComputeShader(d, t11cs_cs_somme, sizeof t11cs_cs_somme, NULL, &cs1));
	OK(ID3D11Device_CreateComputeShader(d, t11cs_cs_image, sizeof t11cs_cs_image, NULL, &cs2));
	OK(ID3D11Device_CreateComputeShader(d, t11cs_cs_relit, sizeof t11cs_cs_relit, NULL, &cs3));
	unsigned zero[4] = {0}, grand[4] = {~0u, ~0u, ~0u, ~0u};
	ID3D11DeviceContext_ClearUnorderedAccessViewUint(c, ur, zero);
	ID3D11DeviceContext_ClearUnorderedAccessViewUint(c, un, zero);
	// le minimum part du plus grand
	D3D11_BOX b8 = {8, 0, 0, 12, 1, 1};
	ID3D11DeviceContext_UpdateSubresource(c, (ID3D11Resource *)raw, 0, &b8, grand, 0, 0);
	ID3D11UnorderedAccessView *u[4] = {uo, ur, ui, un};
	ID3D11DeviceContext_CSSetUnorderedAccessViews(c, 0, 4, u, NULL);
	ID3D11DeviceContext_CSSetShaderResources(c, 0, 1, &srv);
	ID3D11DeviceContext_CSSetConstantBuffers(c, 0, 1, &cb);
	ID3D11DeviceContext_CSSetShader(c, cs1, NULL, 0);
	ID3D11DeviceContext_Dispatch(c, 2, 1, 1);
	static unsigned r[144];
	lit(out, r, 128);
	unsigned somme = 0;
	for (int i = 0; i < 128; i++) somme = somme * 31 + r[i];
	printf("structure : %u %u %u %u %u, empreinte %08x\n", r[0], r[1], r[63], r[64], r[127], somme);
	lit(raw, r, 144);
	somme = 0;
	for (int i = 4; i < 132; i++) somme = somme * 31 + r[i];
	printf("brut : ajout %u, max %u, min %u, ou %08x, empreinte %08x\n", r[0], r[1], r[2], r[3], somme);
	ID3D11DeviceContext_CSSetShader(c, cs2, NULL, 0);
	ID3D11DeviceContext_Dispatch(c, LARG / 8, HAUT / 8, 1);
	ID3D11DeviceContext_CSSetShader(c, cs3, NULL, 0);
	ID3D11DeviceContext_Dispatch(c, 1, 1, 1);
	lit(out, r, 4);
	printf("image lue : %u %u %u %u\n", r[0], r[1], r[2], r[3]);
	ID3D11UnorderedAccessView *rien[4] = {0};
	ID3D11DeviceContext_CSSetUnorderedAccessViews(c, 0, 4, rien, NULL);
	capture(img, "d11-cs.bmp");
	// geometrie
	ID3D11VertexShader *vs;
	ID3D11GeometryShader *gp, *gt;
	ID3D11PixelShader *ps;
	OK(ID3D11Device_CreateVertexShader(d, t11cs_vs_pt, sizeof t11cs_vs_pt, NULL, &vs));
	OK(ID3D11Device_CreateGeometryShader(d, t11cs_gs_point, sizeof t11cs_gs_point, NULL, &gp));
	OK(ID3D11Device_CreateGeometryShader(d, t11cs_gs_tri, sizeof t11cs_gs_tri, NULL, &gt));
	OK(ID3D11Device_CreatePixelShader(d, t11cs_ps_gs, sizeof t11cs_ps_gs, NULL, &ps));
	ID3D11RenderTargetView *rtv;
	OK(ID3D11Device_CreateRenderTargetView(d, (ID3D11Resource *)rt, NULL, &rtv));
	float fond[4] = {0.1f, 0.12f, 0.15f, 1};
	ID3D11DeviceContext_ClearRenderTargetView(c, rtv, fond);
	ID3D11DeviceContext_OMSetRenderTargets(c, 1, &rtv, NULL);
	D3D11_VIEWPORT vp = {0, 0, LARG, HAUT, 0, 1};
	ID3D11DeviceContext_RSSetViewports(c, 1, &vp);
	D3D11_RASTERIZER_DESC rd = {.FillMode = D3D11_FILL_SOLID, .CullMode = D3D11_CULL_NONE, .DepthClipEnable = TRUE};
	ID3D11RasterizerState *rs;
	OK(ID3D11Device_CreateRasterizerState(d, &rd, &rs));
	ID3D11DeviceContext_RSSetState(c, rs);
	ID3D11DeviceContext_VSSetShader(c, vs, NULL, 0);
	ID3D11DeviceContext_PSSetShader(c, ps, NULL, 0);
	ID3D11DeviceContext_GSSetShader(c, gp, NULL, 0);
	ID3D11DeviceContext_IASetPrimitiveTopology(c, D3D11_PRIMITIVE_TOPOLOGY_POINTLIST);
	ID3D11DeviceContext_Draw(c, 8, 0);
	ID3D11DeviceContext_GSSetShader(c, gt, NULL, 0);
	ID3D11DeviceContext_IASetPrimitiveTopology(c, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
	ID3D11DeviceContext_Draw(c, 3, 1);
	capture(rt, "d11-gs.bmp");
	printf("fini\n");
	return 0;
}
