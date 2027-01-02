// Banc de Direct2D sans fenetre (DC lie a une section DIB, 1280x720) : « banc_d2d [passes] ». Microsecondes par appel (le meilleur des
// passes), puis une empreinte de l'image, qui ne doit pas changer d'une version a l'autre (Windows dessine les bords autrement).
#define COBJMACROS
#include <initguid.h>
#include <windows.h>
#include <d2d1.h>
#include <dwrite.h>
#include <stdio.h>
#include <stdlib.h>
#define L_ 1280
#define H_ 720
#define OK(x) do { HRESULT h_ = (x); if (FAILED(h_)) { printf("echec ligne %d : 0x%08lx\n", __LINE__, h_); exit(1); } } while (0)
static LARGE_INTEGER F;
static int passes = 3;
static double now(void) { LARGE_INTEGER t; QueryPerformanceCounter(&t); return t.QuadPart * 1e6 / F.QuadPart; }
static unsigned *px;
static ID2D1DCRenderTarget *dt;
static unsigned long long empreinte(void) {
	unsigned long long h = 1469598103934665603ull;
	GdiFlush();
	for (int k = 0; k < L_ * H_; k++) h = (h ^ (px[k] & 0xffffff)) * 1099511628211ull;
	return h;
}
#define MESURE(nom, n, ...) do { double best = 1e30; ID2D1DCRenderTarget_BeginDraw(dt); for (int p_ = 0; p_ < passes; p_++) { double a_ = now(); for (int i = 0; i < (n); i++) { __VA_ARGS__; ID2D1RenderTarget_Flush((ID2D1RenderTarget *)dt, NULL, NULL); } double d_ = (now() - a_) / (n); if (d_ < best) best = d_; } \
	OK(ID2D1DCRenderTarget_EndDraw(dt, NULL, NULL)); ID2D1DCRenderTarget_BeginDraw(dt); ID2D1DCRenderTarget_Clear(dt, &blanc); { int i = 3; __VA_ARGS__; } OK(ID2D1DCRenderTarget_EndDraw(dt, NULL, NULL)); printf("%-32s %10.1f us  %016llx\n", nom, best, empreinte()); fflush(stdout); } while (0)
int main(int argc, char **argv) {
	if (argc > 1) passes = atoi(argv[1]);
	QueryPerformanceFrequency(&F);
	ID2D1Factory *f;
	IDWriteFactory *dw;
	OK(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, &IID_ID2D1Factory, NULL, (void **)&f));
	OK(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, &IID_IDWriteFactory, (IUnknown **)&dw));
	BITMAPINFO bi = {{sizeof bi.bmiHeader, L_, -H_, 1, 32, 0, 0, 0, 0, 0, 0}};
	HDC dc = CreateCompatibleDC(0);
	SelectObject(dc, CreateDIBSection(dc, &bi, 0, (void **)&px, 0, 0));
	D2D1_RENDER_TARGET_PROPERTIES p = {D2D1_RENDER_TARGET_TYPE_SOFTWARE, {DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_IGNORE}, 96, 96, D2D1_RENDER_TARGET_USAGE_NONE, D2D1_FEATURE_LEVEL_DEFAULT};
	OK(ID2D1Factory_CreateDCRenderTarget(f, &p, &dt));
	RECT tout = {0, 0, L_, H_};
	OK(ID2D1DCRenderTarget_BindDC(dt, dc, &tout));
	ID2D1RenderTarget *t = (ID2D1RenderTarget *)dt;
	D2D1_COLOR_F blanc = {1, 1, 1, 1}, bleu = {0.1f, 0.3f, 0.8f, 1}, voile = {0.9f, 0.2f, 0.1f, 0.5f};
	ID2D1SolidColorBrush *uni, *trans;
	OK(ID2D1RenderTarget_CreateSolidColorBrush(t, &bleu, NULL, &uni));
	OK(ID2D1RenderTarget_CreateSolidColorBrush(t, &voile, NULL, &trans));
	D2D1_GRADIENT_STOP st[3] = {{0, {1, 0, 0, 1}}, {0.5f, {0, 1, 0, 1}}, {1, {0, 0, 1, 0.5f}}};
	ID2D1GradientStopCollection *gs;
	OK(t->lpVtbl->CreateGradientStopCollection(t, st, 3, D2D1_GAMMA_2_2, D2D1_EXTEND_MODE_CLAMP, &gs));
	ID2D1LinearGradientBrush *lin;
	D2D1_LINEAR_GRADIENT_BRUSH_PROPERTIES lp = {{0, 0}, {L_, H_}};
	OK(ID2D1RenderTarget_CreateLinearGradientBrush(t, &lp, NULL, gs, &lin));
	static unsigned img[256 * 256];
	for (int i = 0; i < 256 * 256; i++) img[i] = 0xff000000u | i * 7;
	ID2D1Bitmap *bm;
	D2D1_BITMAP_PROPERTIES bp = {{DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED}, 96, 96};
	D2D1_SIZE_U taille = {256, 256};
	OK(ID2D1RenderTarget_CreateBitmap(t, taille, img, 1024, &bp, &bm));
	IDWriteTextFormat *fmt;
	OK(IDWriteFactory_CreateTextFormat(dw, L"Segoe UI", NULL, 400, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, 14, L"fr-fr", &fmt));
	ID2D1LinearGradientBrush *vert;
	D2D1_LINEAR_GRADIENT_BRUSH_PROPERTIES vp = {{0, 0}, {0, H_}};
	OK(ID2D1RenderTarget_CreateLinearGradientBrush(t, &vp, NULL, gs, &vert));
	D2D1_RECT_F plein = {0, 0, L_, H_}, petit = {10, 10, 74, 42}, dest = {100, 50, 900, 650}, ligne = {8, 100, 900, 130};
	D2D1_ELLIPSE rond = {{640, 360}, 500, 300};
	D2D1_ROUNDED_RECT arrondi = {{20, 20, 320, 80}, 10, 10};
	const WCHAR *texte = L"Le vif renard brun saute par-dessus le chien paresseux 0123456789 ABCDEFGH";
	MESURE("Clear", 20, ID2D1RenderTarget_Clear(t, &bleu));
	MESURE("rectangle plein", 10, ID2D1RenderTarget_FillRectangle(t, &plein, (ID2D1Brush *)uni));
	MESURE("rectangle plein a moitie", 5, ID2D1RenderTarget_FillRectangle(t, &plein, (ID2D1Brush *)trans));
	MESURE("rectangle 64x32", 1000, ID2D1RenderTarget_FillRectangle(t, &petit, (ID2D1Brush *)uni));
	MESURE("rectangle arrondi 300x60", 300, ID2D1RenderTarget_FillRoundedRectangle(t, &arrondi, (ID2D1Brush *)uni));
	MESURE("ellipse 1000x600", 10, ID2D1RenderTarget_FillEllipse(t, &rond, (ID2D1Brush *)uni));
	MESURE("degrade lineaire plein", 3, ID2D1RenderTarget_FillRectangle(t, &plein, (ID2D1Brush *)lin));
	MESURE("degrade de haut en bas plein", 3, ID2D1RenderTarget_FillRectangle(t, &plein, (ID2D1Brush *)vert));
	MESURE("image etiree 800x600", 3, ID2D1RenderTarget_DrawBitmap(t, bm, &dest, 1, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR, NULL));
	MESURE("image a sa taille 256x256", 20, D2D1_RECT_F q = {50, 50, 306, 306}; ID2D1RenderTarget_DrawBitmap(t, bm, &q, 1, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR, NULL));
	MESURE("ligne de texte", 200, ID2D1RenderTarget_DrawText(t, texte, lstrlenW(texte), fmt, &ligne, (ID2D1Brush *)uni, 0, DWRITE_MEASURING_MODE_NATURAL));
	double best = 1e30;
	for (int p_ = 0; p_ < passes * 5; p_++) { double a = now(); ID2D1DCRenderTarget_BeginDraw(dt); ID2D1RenderTarget_FillRectangle(t, &petit, (ID2D1Brush *)uni); OK(ID2D1DCRenderTarget_EndDraw(dt, NULL, NULL)); double d = now() - a; if (d < best) best = d; }
	printf("%-32s %10.1f us  %016llx\n", "image DC : debut et fin", best, empreinte());
	return 0;
}
