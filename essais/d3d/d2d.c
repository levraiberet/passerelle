// Direct2D et DirectWrite : formes, traits, degrades, images, calques (d2d-formes.bmp), texte et mesures
// (d2d-texte.bmp, mesures imprimees). Rendu dans un DC sur une section DIB, sans fenetre ; « montre » : dans la fenetre.
#define COBJMACROS
#include <initguid.h>
#include "commun.h"
#include <d2d1.h>
#include <dwrite.h>
#define OK(x) do { HRESULT h_ = (x); if (FAILED(h_)) { printf("echec ligne %d : 0x%08lx\n", __LINE__, h_); exit(1); } } while (0)
static ID2D1Factory *f;
static IDWriteFactory *dw;
static D2D1_COLOR_F coul(float r, float g, float b, float a) { D2D1_COLOR_F c = {r, g, b, a}; return c; }
static D2D1_RECT_F rectf(float l, float t, float r, float b) { D2D1_RECT_F x = {l, t, r, b}; return x; }
static D2D1_POINT_2F pt(float x, float y) { D2D1_POINT_2F p = {x, y}; return p; }
static const D2D1_MATRIX_3X2_F identite = {{{1, 0, 0, 1, 0, 0}}};
static ID2D1SolidColorBrush *uni;
static ID2D1Brush *u(ID2D1RenderTarget *t, float r, float g, float b, float a) {
	D2D1_COLOR_F c = coul(r, g, b, a);
	ID2D1SolidColorBrush_SetColor(uni, &c);
	return (ID2D1Brush *)uni;
}
static void formes(ID2D1RenderTarget *t) {
	D2D1_COLOR_F fond = coul(0.95f, 0.95f, 0.93f, 1);
	ID2D1RenderTarget_Clear(t, &fond);
	D2D1_RECT_F r = rectf(8, 8, 90, 60);
	ID2D1RenderTarget_FillRectangle(t, &r, u(t, 0.2f, 0.4f, 0.8f, 1));
	r = rectf(40.5f, 30.25f, 120.5f, 80.75f);
	ID2D1RenderTarget_FillRectangle(t, &r, u(t, 0.9f, 0.2f, 0.1f, 0.5f));
	D2D1_ROUNDED_RECT rr = {rectf(130, 10, 210, 70), 14, 10};
	ID2D1RenderTarget_FillRoundedRectangle(t, &rr, u(t, 0.1f, 0.6f, 0.3f, 1));
	ID2D1RenderTarget_DrawRoundedRectangle(t, &rr, u(t, 0, 0, 0, 1), 3, NULL);
	D2D1_ELLIPSE e = {pt(260, 40), 45, 28};
	ID2D1RenderTarget_DrawEllipse(t, &e, u(t, 0.5f, 0, 0.5f, 1), 5, NULL);
	// traits : pointilles, bouts, angles
	D2D1_STROKE_STYLE_PROPERTIES sp = {D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_SQUARE, D2D1_CAP_STYLE_FLAT, D2D1_LINE_JOIN_ROUND, 10, D2D1_DASH_STYLE_DASH_DOT, 0};
	ID2D1StrokeStyle *st;
	OK(ID2D1Factory_CreateStrokeStyle(f, &sp, NULL, 0, &st));
	ID2D1RenderTarget_DrawLine(t, pt(12, 95), pt(200, 95), u(t, 0, 0, 0, 1), 4, st);
	ID2D1RenderTarget_DrawLine(t, pt(12, 108), pt(200, 118), u(t, 0, 0.3f, 0.6f, 1), 1, NULL);
	// chemin : courbes, arcs, epingle aux angles vifs
	ID2D1PathGeometry *g;
	ID2D1GeometrySink *s;
	OK(ID2D1Factory_CreatePathGeometry(f, &g));
	OK(ID2D1PathGeometry_Open(g, &s));
	ID2D1GeometrySink_BeginFigure(s, pt(215, 90), D2D1_FIGURE_BEGIN_FILLED);
	ID2D1GeometrySink_AddLine(s, pt(250, 90));
	D2D1_BEZIER_SEGMENT bz = {pt(270, 60), pt(300, 130), pt(305, 90)};
	ID2D1GeometrySink_AddBezier(s, &bz);
	D2D1_ARC_SEGMENT arc = {pt(240, 130), {30, 22}, 20, D2D1_SWEEP_DIRECTION_CLOCKWISE, D2D1_ARC_SIZE_SMALL};
	ID2D1GeometrySink_AddArc(s, &arc);
	D2D1_QUADRATIC_BEZIER_SEGMENT q = {pt(225, 135), pt(215, 115)};
	ID2D1GeometrySink_AddQuadraticBezier(s, &q);
	ID2D1GeometrySink_EndFigure(s, D2D1_FIGURE_END_CLOSED);
	OK(ID2D1GeometrySink_Close(s));
	ID2D1GeometrySink_Release(s);
	ID2D1RenderTarget_FillGeometry(t, (ID2D1Geometry *)g, u(t, 1, 0.75f, 0.1f, 1), NULL);
	ID2D1RenderTarget_DrawGeometry(t, (ID2D1Geometry *)g, u(t, 0.3f, 0.2f, 0, 1), 2, NULL);
	BOOL dedans = 0;
	float aire = 0;
	D2D1_RECT_F bornes;
	ID2D1Geometry_FillContainsPoint((ID2D1Geometry *)g, pt(250, 105), NULL, 0.25f, &dedans);
	ID2D1Geometry_ComputeArea((ID2D1Geometry *)g, NULL, 0.25f, &aire);
	ID2D1Geometry_GetBounds((ID2D1Geometry *)g, NULL, &bornes);
	printf("chemin : dedans %d, aire %.0f, bornes %.0f %.0f %.0f %.0f\n", dedans, aire, bornes.left, bornes.top, bornes.right, bornes.bottom);
	// degrades
	D2D1_GRADIENT_STOP gs[3] = {{0, {1, 0, 0, 1}}, {0.5f, {1, 1, 0, 1}}, {1, {0, 0, 1, 1}}};
	ID2D1GradientStopCollection *col;
	OK(t->lpVtbl->CreateGradientStopCollection(t, gs, 3, D2D1_GAMMA_2_2, D2D1_EXTEND_MODE_CLAMP, &col));
	D2D1_LINEAR_GRADIENT_BRUSH_PROPERTIES lg = {pt(10, 130), pt(100, 170)};
	ID2D1LinearGradientBrush *lb;
	OK(ID2D1RenderTarget_CreateLinearGradientBrush(t, &lg, NULL, col, &lb));
	r = rectf(10, 130, 100, 170);
	ID2D1RenderTarget_FillRectangle(t, &r, (ID2D1Brush *)lb);
	D2D1_RADIAL_GRADIENT_BRUSH_PROPERTIES rg = {pt(150, 150), {-10, -6}, 40, 28};
	ID2D1RadialGradientBrush *rb;
	OK(ID2D1RenderTarget_CreateRadialGradientBrush(t, &rg, NULL, col, &rb));
	D2D1_ELLIPSE e2 = {pt(150, 150), 40, 28};
	ID2D1RenderTarget_FillEllipse(t, &e2, (ID2D1Brush *)rb);
	// image, etiree et en motif
	static unsigned char tx[16 * 16 * 4];
	damier(tx, 16);
	D2D1_BITMAP_PROPERTIES bp = {{DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED}, 96, 96};
	D2D1_SIZE_U sz = {16, 16};
	ID2D1Bitmap *img;
	OK(ID2D1RenderTarget_CreateBitmap(t, sz, tx, 64, &bp, &img));
	r = rectf(200, 140, 248, 188);
	ID2D1RenderTarget_DrawBitmap(t, img, &r, 1, D2D1_BITMAP_INTERPOLATION_MODE_NEAREST_NEIGHBOR, NULL);
	D2D1_RECT_F src = rectf(0, 0, 8, 8);
	r = rectf(255, 140, 310, 188);
	ID2D1RenderTarget_DrawBitmap(t, img, &r, 0.7f, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR, &src);
	D2D1_BITMAP_BRUSH_PROPERTIES bbp = {D2D1_EXTEND_MODE_WRAP, D2D1_EXTEND_MODE_MIRROR, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR};
	ID2D1BitmapBrush *bb;
	OK(t->lpVtbl->CreateBitmapBrush(t, img, &bbp, NULL, &bb));
	r = rectf(10, 180, 90, 232);
	ID2D1RenderTarget_FillRectangle(t, &r, (ID2D1Brush *)bb);
	// transformation, decoupe, calque a moitie opaque avec masque
	D2D1_MATRIX_3X2_F m;
	D2D1MakeRotateMatrix(20, pt(140, 205), &m);
	ID2D1RenderTarget_SetTransform(t, &m);
	r = rectf(115, 190, 165, 220);
	ID2D1RenderTarget_FillRectangle(t, &r, u(t, 0.1f, 0.1f, 0.1f, 0.8f));
	ID2D1RenderTarget_SetTransform(t, &identite);
	r = rectf(180, 195, 240, 232);
	ID2D1RenderTarget_PushAxisAlignedClip(t, &r, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
	D2D1_ELLIPSE e3 = {pt(180, 195), 50, 50};
	ID2D1RenderTarget_FillEllipse(t, &e3, u(t, 0, 0.5f, 0.5f, 1));
	ID2D1RenderTarget_PopAxisAlignedClip(t);
	ID2D1EllipseGeometry *rond;
	D2D1_ELLIPSE e4 = {pt(280, 215), 28, 20};
	OK(ID2D1Factory_CreateEllipseGeometry(f, &e4, &rond));
	D2D1_LAYER_PARAMETERS lp = {rectf(-1e9f, -1e9f, 1e9f, 1e9f), (ID2D1Geometry *)rond, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE, identite, 0.6f, NULL, D2D1_LAYER_OPTIONS_NONE};
	ID2D1Layer *layer;
	OK(ID2D1RenderTarget_CreateLayer(t, NULL, &layer));
	ID2D1RenderTarget_PushLayer(t, &lp, layer);
	r = rectf(245, 195, 315, 235);
	ID2D1RenderTarget_FillRectangle(t, &r, u(t, 0.6f, 0.1f, 0.1f, 1));
	r = rectf(260, 190, 275, 240);
	ID2D1RenderTarget_FillRectangle(t, &r, u(t, 0, 0, 0.6f, 1));
	ID2D1RenderTarget_PopLayer(t);
}
static IDWriteTextFormat *format(float taille, int poids, const WCHAR *police) {
	IDWriteTextFormat *x;
	OK(IDWriteFactory_CreateTextFormat(dw, police, NULL, poids, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, taille, L"fr-fr", &x));
	return x;
}
static void texte(ID2D1RenderTarget *t) {
	D2D1_COLOR_F blanc = coul(1, 1, 1, 1);
	ID2D1RenderTarget_Clear(t, &blanc);
	IDWriteTextFormat *n = format(14, 400, L"Segoe UI"), *g = format(20, 600, L"Segoe UI"), *m = format(13, 400, L"Consolas");
	D2D1_RECT_F r = rectf(8, 4, 312, 34);
	ID2D1RenderTarget_DrawText(t, L"Paramètres de l'écran", 21, g, &r, u(t, 0, 0, 0, 1), 0, DWRITE_MEASURING_MODE_NATURAL);
	IDWriteTextFormat_SetTextAlignment(n, DWRITE_TEXT_ALIGNMENT_CENTER);
	r = rectf(8, 36, 312, 56);
	ID2D1RenderTarget_DrawText(t, L"Centré : 1234567890 €", 21, n, &r, u(t, 0.2f, 0.2f, 0.2f, 1), 0, DWRITE_MEASURING_MODE_NATURAL);
	IDWriteTextFormat_SetTextAlignment(n, DWRITE_TEXT_ALIGNMENT_TRAILING);
	r = rectf(8, 56, 312, 76);
	ID2D1RenderTarget_DrawText(t, L"A droite, avec l'affichage", 26, n, &r, u(t, 0, 0.35f, 0, 1), 0, DWRITE_MEASURING_MODE_NATURAL);
	IDWriteTextFormat_SetTextAlignment(n, DWRITE_TEXT_ALIGNMENT_LEADING);
	// mise en page avec plages
	static const WCHAR long_[] = L"Un texte assez long pour revenir à la ligne plusieurs fois, avec du gras, un soulignement et une couleur différente.";
	IDWriteTextLayout *l;
	OK(IDWriteFactory_CreateTextLayout(dw, long_, lstrlenW(long_), n, 190, 100, &l));
	DWRITE_TEXT_RANGE gras = {47, 7}, soul = {59, 14}, rouge = {81, 7};
	IDWriteTextLayout_SetFontWeight(l, DWRITE_FONT_WEIGHT_BOLD, gras);
	IDWriteTextLayout_SetUnderline(l, TRUE, soul);
	ID2D1SolidColorBrush *rb;
	D2D1_COLOR_F cr = coul(0.8f, 0, 0, 1);
	OK(ID2D1RenderTarget_CreateSolidColorBrush(t, &cr, NULL, &rb));
	IDWriteTextLayout_SetDrawingEffect(l, (IUnknown *)rb, rouge);
	ID2D1RenderTarget_DrawTextLayout(t, pt(8, 80), l, u(t, 0, 0, 0, 1), D2D1_DRAW_TEXT_OPTIONS_NONE);
	DWRITE_TEXT_METRICS mt;
	IDWriteTextLayout_GetMetrics(l, &mt);
	printf("mise en page : lignes %u, largeur %.1f, hauteur %.1f\n", mt.lineCount, mt.width, mt.height);
	DWRITE_LINE_METRICS lm[8];
	UINT32 nl = 0;
	IDWriteTextLayout_GetLineMetrics(l, lm, 8, &nl);
	for (UINT32 i = 0; i < nl && i < 8; i++) printf("ligne %u : %u unites, blancs %u, hauteur %.2f, base %.2f\n", i, lm[i].length, lm[i].trailingWhitespaceLength, lm[i].height, lm[i].baseline);
	BOOL fin, in;
	DWRITE_HIT_TEST_METRICS h;
	IDWriteTextLayout_HitTestPoint(l, 60, 25, &fin, &in, &h);
	printf("point (60,25) : position %u, fin %d, dedans %d\n", h.textPosition, fin, in);
	float x, y;
	IDWriteTextLayout_HitTestTextPosition(l, 30, FALSE, &x, &y, &h);
	printf("position 30 : x %.1f y %.1f\n", x, y);
	// une ligne coupee avec points de suspension
	IDWriteTextFormat_SetWordWrapping(n, DWRITE_WORD_WRAPPING_NO_WRAP);
	DWRITE_TRIMMING tr = {DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0};
	IDWriteInlineObject *pts;
	OK(IDWriteFactory_CreateEllipsisTrimmingSign(dw, n, &pts));
	IDWriteTextFormat_SetTrimming(n, &tr, pts);
	r = rectf(8, 184, 150, 204);
	ID2D1RenderTarget_DrawText(t, L"Un nom de fichier beaucoup trop long.txt", 40, n, &r, u(t, 0, 0, 0, 1), 0, DWRITE_MEASURING_MODE_NATURAL);
	r = rectf(8, 206, 312, 226);
	ID2D1RenderTarget_DrawText(t, L"C:\\Windows> dir /b *.exe  0O1lI", 31, m, &r, u(t, 0.1f, 0.1f, 0.4f, 1), 0, DWRITE_MEASURING_MODE_NATURAL);
	IDWriteTextFormat_SetParagraphAlignment(g, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
	IDWriteTextFormat_SetTextAlignment(g, DWRITE_TEXT_ALIGNMENT_CENTER);
	r = rectf(210, 90, 310, 190);
	ID2D1RenderTarget_DrawRectangle(t, &r, u(t, 0.6f, 0.6f, 0.6f, 1), 1, NULL);
	ID2D1RenderTarget_DrawText(t, L"Milieu\nde case", 14, g, &r, u(t, 0, 0, 0, 1), 0, DWRITE_MEASURING_MODE_NATURAL);
}
int main(int argc, char **argv) {
	arguments(argc, argv);
	HWND fen = fenetre("Essai Direct2D");
	OK(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, &IID_ID2D1Factory, NULL, (void **)&f));
	OK(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, &IID_IDWriteFactory, (IUnknown **)&dw));
	D2D1_RENDER_TARGET_PROPERTIES p = {D2D1_RENDER_TARGET_TYPE_SOFTWARE, {DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_IGNORE}, 96, 96, D2D1_RENDER_TARGET_USAGE_NONE, D2D1_FEATURE_LEVEL_DEFAULT};
	BITMAPINFO bi = {{sizeof(BITMAPINFOHEADER), LARG, -HAUT, 1, 32, BI_RGB, 0, 0, 0, 0, 0}, {{0}}};
	void *px;
	HDC dc = CreateCompatibleDC(NULL);
	SelectObject(dc, CreateDIBSection(dc, &bi, DIB_RGB_COLORS, &px, NULL, 0));
	ID2D1DCRenderTarget *dt;
	OK(ID2D1Factory_CreateDCRenderTarget(f, &p, &dt));
	RECT tout = {0, 0, LARG, HAUT};
	OK(ID2D1DCRenderTarget_BindDC(dt, dc, &tout));
	ID2D1RenderTarget *t = (ID2D1RenderTarget *)dt;
	D2D1_COLOR_F noir = coul(0, 0, 0, 1);
	OK(ID2D1RenderTarget_CreateSolidColorBrush(t, &noir, NULL, &uni));
	for (int i = 0; i < 2; i++) {
		ID2D1RenderTarget_BeginDraw(t);
		if (i) texte(t); else formes(t);
		OK(ID2D1RenderTarget_EndDraw(t, NULL, NULL));
		GdiFlush();
		ecrit_bmp(i ? "d2d-texte.bmp" : "d2d-formes.bmp", px, LARG, HAUT, LARG * 4, 0);
	}
	if (montre) {
		ID2D1HwndRenderTarget *ht;
		D2D1_HWND_RENDER_TARGET_PROPERTIES hp = {fen, {LARG, HAUT}, D2D1_PRESENT_OPTIONS_NONE};
		D2D1_RENDER_TARGET_PROPERTIES p0 = {0};
		OK(ID2D1Factory_CreateHwndRenderTarget(f, &p0, &hp, &ht));
		t = (ID2D1RenderTarget *)ht;
		ID2D1SolidColorBrush_Release(uni);
		OK(ID2D1RenderTarget_CreateSolidColorBrush(t, &noir, NULL, &uni));
		DWORD t0 = GetTickCount();
		for (int i = 0; pompe() && i < images; i++) {
			ID2D1RenderTarget_BeginDraw(t);
			texte(t);
			OK(ID2D1RenderTarget_EndDraw(t, NULL, NULL));
			if (synchro) Sleep(16);
		}
		if (images > 1) printf("%d images en %lu ms\n", images, GetTickCount() - t0);
	}
	printf("fini\n");
	return 0;
}
