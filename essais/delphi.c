// Essai de passerelle/delphi.c. Memes resultats attendus sur le vrai Windows.
#include <windows.h>
#include <stdio.h>
static int faux, points;
static void vu(int ok, const char *n) { if (!ok) { faux++; printf("FAUX %s\n", n); } }
static void CALLBACK un(int x, int y, LPARAM l) { points++; }
int main(void) {
	HDC s = GetDC(NULL), a = CreateCompatibleDC(s), b = CreateCompatibleDC(s);
	HBITMAP ba = CreateCompatibleBitmap(s, 16, 16), bb = CreateCompatibleBitmap(s, 16, 16);
	SelectObject(a, ba); SelectObject(b, bb);
	RECT r = {0, 0, 16, 16};
	HBRUSH rouge = CreateSolidBrush(RGB(255, 0, 0)), bleu = CreateSolidBrush(RGB(0, 0, 255)), vert = CreateSolidBrush(RGB(0, 255, 0));
	FillRect(a, &r, rouge); FillRect(b, &r, bleu);
	WORD m[16]; for (int i = 0; i < 16; i++) m[i] = 0x00ff; // octets ff 00 : moitie gauche blanche
	HBITMAP masque = CreateBitmap(16, 16, 1, 1, m);
	vu(MaskBlt(a, 0, 0, 16, 16, b, 0, 0, masque, 0, 0, MAKEROP4(SRCCOPY, 0x00aa0029)), "MaskBlt");
	vu(GetPixel(a, 3, 3) == RGB(0, 0, 255) && GetPixel(a, 12, 3) == RGB(255, 0, 0), "MaskBlt points");
	SelectObject(a, vert);
	vu(ExtFloodFill(a, 12, 5, RGB(255, 0, 0), FLOODFILLSURFACE), "ExtFloodFill");
	vu(GetPixel(a, 15, 15) == RGB(0, 255, 0) && GetPixel(a, 7, 15) == RGB(0, 0, 255), "ExtFloodFill points");
	LineDDA(0, 0, 10, 4, un, 0); vu(points == 10, "LineDDA");
	MSG v = {0}; vu(TranslateMDISysAccel(NULL, &v) == 0, "MDI");
	BITMAPINFO bi = {{sizeof bi.bmiHeader, 2, -2, 1, 32, BI_RGB}}; DWORD px[4] = {0xff0000, 0xff00, 0xff, 0xffffff};
	HBITMAP d = CreateDIBitmap(s, &bi.bmiHeader, CBM_INIT, px, &bi, DIB_RGB_COLORS);
	SelectObject(b, d); vu(GetPixel(b, 0, 0) == RGB(255, 0, 0) && GetPixel(b, 0, 1) == RGB(0, 0, 255), "CreateDIBitmap");
	SelectObject(b, bb); DWORD lu[4] = {0}; vu(GetBitmapBits(d, 16, lu) == 16 && (lu[1] & 0xffffff) == 0xff00, "GetBitmapBits");
	printf("delphi : %d faux\n", faux);
	return faux;
}
