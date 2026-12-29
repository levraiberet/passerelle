// Direct2D 1.1 : contexte de peripherique obtenu d'une cible DC (d2d11-effets.bmp, sans Direct3D), puis contexte sur
// un peripherique Direct3D 11 avec partage DXGI (d2d11-dxgi.bmp, images intermediaires relues). Rien n'est affiche.
#define INITGUID
#include "commun.h"
#include <d3d11.h>
#include <dxgi1_2.h>
#include <d2d1_1.h>
#include <d2d1effects.h>
#define OK(x) do { HRESULT h_ = (x); if (FAILED(h_)) { printf("echec ligne %d : 0x%08lx\n", __LINE__, h_); exit(1); } } while (0)
using D2D1::ColorF; using D2D1::RectF; using D2D1::Point2F;
static ID2D1SolidColorBrush *uni;
static ID2D1Brush *u(float r, float g, float b, float a = 1) { uni->SetColor(ColorF(r, g, b, a)); return uni; }
static const D2D1_BITMAP_PROPERTIES1 pc = {{DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED}, 96, 96, D2D1_BITMAP_OPTIONS_TARGET, NULL};
// Un petit dessin dans une image a part : ce que les effets reprennent.
static void dessine(ID2D1RenderTarget *d) {
	d->Clear(ColorF(0, 0, 0, 0));
	d->FillRectangle(RectF(4, 4, 30, 30), u(0.85f, 0.2f, 0.15f));
	d->FillEllipse(D2D1::Ellipse(Point2F(31, 31), 13, 13), u(0.1f, 0.45f, 0.8f, 0.75f));
}
// Cible venue d'un DC : l'image est faite par une cible compatible (Direct2D 1.0).
static ID2D1Bitmap *motif_dc(ID2D1RenderTarget *d) {
	ID2D1BitmapRenderTarget *t;
	ID2D1Bitmap *m;
	OK(d->CreateCompatibleRenderTarget(D2D1::SizeF(48, 48), &t));
	t->BeginDraw();
	dessine(t);
	OK(t->EndDraw());
	OK(t->GetBitmap(&m));
	t->Release();
	return m;
}
static ID2D1Bitmap1 *motif(ID2D1DeviceContext *d) {
	ID2D1Bitmap1 *m;
	OK(d->CreateBitmap(D2D1::SizeU(48, 48), NULL, 0, &pc, &m));
	ID2D1Image *avant;
	d->GetTarget(&avant);
	d->SetTarget(m);
	dessine(d);
	d->SetTarget(avant);
	if (avant) avant->Release();
	return m;
}
static void effets(ID2D1DeviceContext *d) {
	ID2D1Bitmap *m = motif_dc(d);
	ID2D1Effect *e, *f, *g;
	d->Clear(ColorF(0.93f, 0.93f, 0.93f));
	// flou, bord doux
	OK(d->CreateEffect(CLSID_D2D1GaussianBlur, &e));
	e->SetInput(0, m);
	OK(e->SetValue(D2D1_GAUSSIANBLUR_PROP_STANDARD_DEVIATION, 3.0f));
	d->DrawImage(e, Point2F(10, 10));
	D2D1_RECT_F r;
	OK(d->GetImageLocalBounds(*&m, &r));
	printf("bornes image %.0f %.0f %.0f %.0f\n", r.left, r.top, r.right, r.bottom);
	ID2D1Image *sortie;
	e->GetOutput(&sortie);
	OK(d->GetImageLocalBounds(sortie, &r));
	printf("bornes flou %.0f %.0f %.0f %.0f\n", r.left, r.top, r.right, r.bottom);
	sortie->Release();
	// ombre portee sous l'image
	OK(d->CreateEffect(CLSID_D2D1Shadow, &f));
	f->SetInput(0, m);
	OK(f->SetValue(D2D1_SHADOW_PROP_BLUR_STANDARD_DEVIATION, 4.0f));
	OK(f->SetValue(D2D1_SHADOW_PROP_COLOR, D2D1::Vector4F(0, 0, 0, 0.6f)));
	d->DrawImage(f, Point2F(84, 16));
	d->DrawImage(m, Point2F(80, 12));
	// matrice de couleurs : echange rouge et bleu, plus clair
	OK(d->CreateEffect(CLSID_D2D1ColorMatrix, &g));
	g->SetInput(0, m);
	D2D1_MATRIX_5X4_F mc = D2D1::Matrix5x4F(0, 0, 1, 0, 0, 1, 0, 0, 1, 0, 0, 0, 0, 0, 0, 1, 0.1f, 0.1f, 0.1f, 0);
	OK(g->SetValue(D2D1_COLORMATRIX_PROP_COLOR_MATRIX, mc));
	d->DrawImage(g, Point2F(150, 12));
	g->Release();
	OK(d->CreateEffect(CLSID_D2D1Saturation, &g));
	g->SetInput(0, m);
	OK(g->SetValue(0, 0.0f));
	d->DrawImage(g, Point2F(220, 12));
	g->Release();
	// aplat rogne
	ID2D1Effect *a, *c;
	OK(d->CreateEffect(CLSID_D2D1Flood, &a));
	OK(a->SetValue(D2D1_FLOOD_PROP_COLOR, D2D1::Vector4F(0.2f, 0.6f, 0.3f, 1)));
	OK(d->CreateEffect(CLSID_D2D1Crop, &c));
	c->SetInputEffect(0, a);
	OK(c->SetValue(D2D1_CROP_PROP_RECT, D2D1::Vector4F(0, 0, 60, 40)));
	d->DrawImage(c, Point2F(10, 80));
	// composition : ombre sous l'image
	OK(d->CreateEffect(CLSID_D2D1Composite, &g));
	g->SetInputEffect(0, f);
	g->SetInput(1, m);
	d->DrawImage(g, Point2F(90, 80));
	OK(g->SetValue(D2D1_COMPOSITE_PROP_MODE, D2D1_COMPOSITE_MODE_XOR));
	d->DrawImage(g, Point2F(160, 80));
	g->Release();
	// transformation affine
	OK(d->CreateEffect(CLSID_D2D12DAffineTransform, &g));
	g->SetInput(0, m);
	OK(g->SetValue(D2D1_2DAFFINETRANSFORM_PROP_TRANSFORM_MATRIX, D2D1::Matrix3x2F::Scale(1.5f, 1.5f) * D2D1::Matrix3x2F::Rotation(20)));
	d->DrawImage(g, Point2F(250, 80));
	g->Release();
	// partie d'image, mode de composition a la pose
	d->DrawImage(m, Point2F(10, 150), RectF(8, 8, 40, 36));
	d->DrawImage(m, Point2F(60, 150), D2D1_INTERPOLATION_MODE_LINEAR, D2D1_COMPOSITE_MODE_XOR);
	d->DrawImage(m, Point2F(115, 150), D2D1_INTERPOLATION_MODE_LINEAR, D2D1_COMPOSITE_MODE_PLUS);
	// masque d'opacite, brosse image, couche 1.1
	d->SetAntialiasMode(D2D1_ANTIALIAS_MODE_ALIASED);
	d->FillOpacityMask(m, u(0.3f, 0.1f, 0.5f), RectF(170, 150, 218, 198), RectF(0, 0, 48, 48));
	d->SetAntialiasMode(D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
	ID2D1BitmapBrush1 *bb;
	OK(d->CreateBitmapBrush(m, D2D1::BitmapBrushProperties1(D2D1_EXTEND_MODE_WRAP, D2D1_EXTEND_MODE_MIRROR), &bb));
	d->FillRectangle(RectF(230, 150, 310, 230), bb);
	bb->Release();
	d->PushLayer(D2D1::LayerParameters1(RectF(10, 200, 100, 230), NULL, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE, D2D1::IdentityMatrix(), 0.5f), NULL);
	d->FillRectangle(RectF(0, 190, 200, 240), u(0, 0, 0));
	d->PopLayer();
	a->Release(); c->Release(); e->Release(); f->Release(); m->Release();
}
static void par_dc(ID2D1Factory1 *f) {
	BITMAPINFO bi = {{sizeof(BITMAPINFOHEADER), LARG, -HAUT, 1, 32, BI_RGB}};
	void *px;
	HDC dc = CreateCompatibleDC(NULL);
	HBITMAP h = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, &px, NULL, 0);
	SelectObject(dc, h);
	ID2D1DCRenderTarget *t;
	D2D1_RENDER_TARGET_PROPERTIES p = D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_SOFTWARE, D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_IGNORE));
	OK(f->CreateDCRenderTarget(&p, &t));
	RECT r = {0, 0, LARG, HAUT};
	OK(t->BindDC(dc, &r));
	ID2D1DeviceContext *d;
	OK(t->QueryInterface(IID_ID2D1DeviceContext, (void **)&d));
	OK(d->CreateSolidColorBrush(ColorF(0, 0, 0), &uni));
	t->BeginDraw();
	effets(d);
	OK(t->EndDraw());
	GdiFlush();
	ecrit_bmp("d2d11-effets.bmp", px, LARG, HAUT, LARG * 4, 0);
	uni->Release(); d->Release(); t->Release();
}
// Chaine d'affichage (fenetre cachee) : surface tiree de la chaine, et IDXGISurface::Map sur une texture de lecture.
static void par_chaine(ID2D1Device *d2, ID3D11Device *dev, ID3D11DeviceContext *ctx, IDXGIDevice *gd) {
	IDXGIAdapter *a;
	IDXGIFactory2 *fac;
	OK(gd->GetAdapter(&a));
	OK(a->GetParent(IID_IDXGIFactory2, (void **)&fac));
	DXGI_SWAP_CHAIN_DESC1 cd = {LARG, HAUT, DXGI_FORMAT_B8G8R8A8_UNORM, FALSE, {1, 0}, DXGI_USAGE_RENDER_TARGET_OUTPUT, 2};
	IDXGISwapChain1 *sc;
	OK(fac->CreateSwapChainForHwnd(dev, fenetre("d2d11"), &cd, NULL, NULL, &sc));
	IDXGISurface *surf, *ls;
	OK(sc->GetBuffer(0, IID_IDXGISurface, (void **)&surf));
	ID2D1DeviceContext *d;
	ID2D1Bitmap1 *cible;
	OK(d2->CreateDeviceContext(D2D1_DEVICE_CONTEXT_OPTIONS_NONE, &d));
	D2D1_BITMAP_PROPERTIES1 p = {{DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_IGNORE}, 96, 96, D2D1_BITMAP_OPTIONS_TARGET | D2D1_BITMAP_OPTIONS_CANNOT_DRAW, NULL};
	OK(d->CreateBitmapFromDxgiSurface(surf, &p, &cible));
	d->SetTarget(cible);
	ID2D1SolidColorBrush *b;
	OK(d->CreateSolidColorBrush(ColorF(0.9f, 0.3f, 0.1f), &b));
	d->BeginDraw();
	d->Clear(ColorF(0.2f, 0.4f, 0.6f));
	d->FillRectangle(RectF(10, 10, 60, 40), b);
	OK(d->EndDraw());
	ID3D11Texture2D *tampon, *lu;
	OK(sc->GetBuffer(0, IID_ID3D11Texture2D, (void **)&tampon));
	D3D11_TEXTURE2D_DESC td = {LARG, HAUT, 1, 1, DXGI_FORMAT_B8G8R8A8_UNORM, {1, 0}, D3D11_USAGE_STAGING, 0, D3D11_CPU_ACCESS_READ, 0};
	OK(dev->CreateTexture2D(&td, NULL, &lu));
	ctx->CopyResource(lu, tampon);
	OK(lu->QueryInterface(IID_IDXGISurface, (void **)&ls));
	DXGI_MAPPED_RECT mr;
	OK(ls->Map(&mr, DXGI_MAP_READ));
	printf("chaine : %08x %08x\n", *(unsigned *)(mr.pBits + 20 * mr.Pitch + 80), *(unsigned *)(mr.pBits + 100 * mr.Pitch + 400));
	OK(ls->Unmap());
	OK(sc->Present(0, 0));
	b->Release(); ls->Release(); lu->Release(); tampon->Release(); cible->Release(); surf->Release(); d->Release(); sc->Release(); fac->Release(); a->Release();
}
static void par_dxgi(ID2D1Factory1 *f) {
	ID3D11Device *dev;
	ID3D11DeviceContext *ctx;
	HRESULT h = D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, D3D11_CREATE_DEVICE_BGRA_SUPPORT, NULL, 0, D3D11_SDK_VERSION, &dev, NULL, &ctx);
	if (getenv("WARP") || FAILED(h)) h = D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_WARP, NULL, D3D11_CREATE_DEVICE_BGRA_SUPPORT, NULL, 0, D3D11_SDK_VERSION, &dev, NULL, &ctx);
	if (FAILED(h)) { printf("Direct3D 11 absent : 0x%08lx\n", h); return; }
	D3D11_TEXTURE2D_DESC td = {LARG, HAUT, 1, 1, DXGI_FORMAT_B8G8R8A8_UNORM, {1, 0}, D3D11_USAGE_DEFAULT, D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE, 0, 0};
	ID3D11Texture2D *tex, *lu;
	OK(dev->CreateTexture2D(&td, NULL, &tex));
	ID3D11RenderTargetView *vue;
	OK(dev->CreateRenderTargetView(tex, NULL, &vue));
	float fond[4] = {0.8f, 0.85f, 0.9f, 1};
	ctx->ClearRenderTargetView(vue, fond); // Direct2D doit dessiner par-dessus
	IDXGIDevice *gd;
	IDXGISurface *surf;
	OK(dev->QueryInterface(IID_IDXGIDevice, (void **)&gd));
	OK(tex->QueryInterface(IID_IDXGISurface, (void **)&surf));
	DXGI_SURFACE_DESC sd;
	OK(surf->GetDesc(&sd));
	printf("surface %ux%u format %u\n", sd.Width, sd.Height, sd.Format);
	ID2D1Device *d2;
	ID2D1DeviceContext *d;
	OK(f->CreateDevice(gd, &d2));
	OK(d2->CreateDeviceContext(D2D1_DEVICE_CONTEXT_OPTIONS_NONE, &d));
	ID2D1Bitmap1 *cible;
	D2D1_BITMAP_PROPERTIES1 p = {{DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED}, 96, 96, D2D1_BITMAP_OPTIONS_TARGET | D2D1_BITMAP_OPTIONS_CANNOT_DRAW, NULL};
	OK(d->CreateBitmapFromDxgiSurface(surf, &p, &cible));
	d->SetTarget(cible);
	OK(d->CreateSolidColorBrush(ColorF(0, 0, 0), &uni));
	d->BeginDraw();
	d->FillRectangle(RectF(8, 8, 150, 100), u(0.9f, 0.7f, 0.1f, 0.8f));
	ID2D1Bitmap1 *m = motif(d);
	ID2D1Effect *e;
	OK(d->CreateEffect(CLSID_D2D1Shadow, &e));
	e->SetInput(0, m);
	d->DrawImage(e, Point2F(104, 64));
	d->DrawImage(m, Point2F(100, 60));
	D2D1_MATRIX_3X2_F t = D2D1::Matrix3x2F::Rotation(15, Point2F(220, 160));
	d->SetTransform(t);
	d->DrawRoundedRectangle(D2D1::RoundedRect(RectF(180, 130, 280, 190), 12, 12), u(0.1f, 0.3f, 0.6f), 4);
	d->SetTransform(D2D1::IdentityMatrix());
	OK(d->EndDraw());
	// copie vers une image lisible par le processeur
	ID2D1Bitmap1 *cpu;
	D2D1_BITMAP_PROPERTIES1 pl = {{DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED}, 96, 96, D2D1_BITMAP_OPTIONS_CPU_READ | D2D1_BITMAP_OPTIONS_CANNOT_DRAW, NULL};
	OK(d->CreateBitmap(D2D1::SizeU(48, 48), NULL, 0, &pl, &cpu));
	OK(cpu->CopyFromBitmap(NULL, m, NULL));
	D2D1_MAPPED_RECT mr;
	OK(cpu->Map(D2D1_MAP_OPTIONS_READ, &mr));
	printf("image lue : %08x %08x %08x\n", *(unsigned *)(mr.bits + 10 * mr.pitch + 40), *(unsigned *)(mr.bits + 36 * mr.pitch + 36 * 4), *(unsigned *)(mr.bits + 24 * mr.pitch + 24 * 4));
	cpu->Unmap();
	// Direct3D relit la surface
	td.Usage = D3D11_USAGE_STAGING; td.BindFlags = 0; td.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
	OK(dev->CreateTexture2D(&td, NULL, &lu));
	ctx->CopyResource(lu, tex);
	D3D11_MAPPED_SUBRESOURCE ms;
	OK(ctx->Map(lu, 0, D3D11_MAP_READ, 0, &ms));
	ecrit_bmp("d2d11-dxgi.bmp", ms.pData, LARG, HAUT, ms.RowPitch, 0);
	ctx->Unmap(lu, 0);
	// Direct2D 1.0 pose directement sur la surface
	ID2D1RenderTarget *rt;
	D2D1_RENDER_TARGET_PROPERTIES rp = D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_DEFAULT, D2D1::PixelFormat(DXGI_FORMAT_UNKNOWN, D2D1_ALPHA_MODE_PREMULTIPLIED));
	h = f->CreateDxgiSurfaceRenderTarget(surf, &rp, &rt);
	printf("cible sur surface : 0x%08lx\n", h);
	if (SUCCEEDED(h)) rt->Release();
	par_chaine(d2, dev, ctx, gd);
	uni->Release(); e->Release(); m->Release(); cpu->Release(); cible->Release(); d->Release(); d2->Release(); surf->Release(); gd->Release();
}
int main(int argc, char **argv) {
	arguments(argc, argv);
	ID2D1Factory1 *f;
	D2D1_FACTORY_OPTIONS o = {D2D1_DEBUG_LEVEL_NONE};
	OK(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, IID_ID2D1Factory1, &o, (void **)&f));
	par_dc(f);
	fflush(stdout);
	par_dxgi(f);
	printf("fin\n");
	return 0;
}
