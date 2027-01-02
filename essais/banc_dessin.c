// Banc du dessin GDI sans fenetre : « banc_dessin [passes] ». En microsecondes par appel (le meilleur des passes), suivi d'une
// empreinte des images : elle ne doit pas changer d'une version a l'autre. « banc_dessin 0 » : les empreintes seules.
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
static LARGE_INTEGER F;
static int passes = 3;
static double now(void) { LARGE_INTEGER t; QueryPerformanceCounter(&t); return t.QuadPart * 1e6 / F.QuadPart; }
#define W 1280
#define H 720
typedef struct { HDC dc; HBITMAP bm; unsigned *px; int w, h; } Image;
static Image image(int w, int h, int haut) {
	BITMAPINFO bi = {{sizeof bi.bmiHeader, w, haut ? -h : h, 1, 32, 0, 0, 0, 0, 0, 0}};
	Image i = {CreateCompatibleDC(0), 0, 0, w, h};
	i.bm = CreateDIBSection(i.dc, &bi, DIB_RGB_COLORS, (void **)&i.px, 0, 0);
	SelectObject(i.dc, i.bm);
	return i;
}
static unsigned hasard = 12345;
static unsigned tire(void) { hasard = hasard * 1103515245 + 12345; return hasard >> 7; }
static void remplir(Image *i, int premultiplie) {
	for (int k = 0; k < i->w * i->h; k++) {
		unsigned v = tire() ^ tire() << 16, a = v >> 24;
		if ((k / 37) % 3 == 0) a = 0; else if ((k / 37) % 3 == 1) a = 255; // des plages pleines et vides, comme une vraie image
		if (premultiplie) v = a << 24 | ((v >> 16 & 255) * a / 255) << 16 | ((v >> 8 & 255) * a / 255) << 8 | (v & 255) * a / 255;
		i->px[k] = v;
	}
}
static unsigned long long empreinte(const Image *i) {
	unsigned long long h = 1469598103934665603ull;
	GdiFlush();
	for (int k = 0; k < i->w * i->h; k++) h = (h ^ (i->px[k] & 0xffffff)) * 1099511628211ull; // l'octet alpha n'a pas de sens ici
	return h;
}
#define MESURE(nom, cible, n, ...) do { double best = 0; if (passes) { best = 1e30; for (int p_ = 0; p_ < passes; p_++) { double a_ = now(); for (int i = 0; i < (n); i++) { __VA_ARGS__; } double d_ = (now() - a_) / (n); if (d_ < best) best = d_; } } \
	remplir(&cible, 0); { int i = 0; __VA_ARGS__; i = 7; __VA_ARGS__; } printf("%-34s %10.2f us  %016llx\n", nom, best, empreinte(&cible)); fflush(stdout); } while (0)
// Chaque melange et chaque rop, sur des milliers de rectangles au hasard (largeurs 0 a 200, decalages 0 a 63), compares
// point par point a la formule ecrite ici. « les deux alphas » : Windows arrondit autrement, un ecart de 1 est admis.
static unsigned d255(unsigned x) { return (x + 127) / 255; }
static unsigned borne(unsigned x) { return x > 255 ? 255 : x; }
static unsigned attendu(int quoi, unsigned d, unsigned s, unsigned force, unsigned brosse) {
	unsigned o = 0, a = s >> 24, cle = 0x030201;
	switch (quoi) {
	case 0: case 1: case 2:
		for (int c = 0; c < 24; c += 8) {
			unsigned D = d >> c & 255, S = s >> c & 255, A = a;
			if (quoi == 1) { o |= d255(S * force + D * (255 - force)) << c; continue; }
			if (quoi == 2) { S = d255(S * force); A = d255(a * force); }
			o |= borne(S + d255(D * (255 - A))) << c;
		}
		return o;
	case 3: return s;
	case 4: return d | s;
	case 5: return d & s;
	case 6: return d ^ s;
	case 7: return ~s;
	case 8: return d ^ brosse;
	case 9: return brosse;
	case 10: return ~d;
	default: return (s & 0xffffff) == cle ? d : s;
	}
}
static int verifier(void) {
	Image s = image(256, 8, 1), d = image(256, 8, 1), b = image(256, 8, 0);
	static unsigned avant[256 * 8], source[256 * 8];
	HBRUSH br = CreateSolidBrush(RGB(17, 140, 99));
	SelectObject(d.dc, br); SelectObject(b.dc, br);
	static const DWORD rop[] = {0, 0, 0, SRCCOPY, SRCPAINT, SRCAND, SRCINVERT, NOTSRCCOPY, PATINVERT, PATCOPY, DSTINVERT, 0};
	int faux = 0;
	for (int essai = 0; essai < 6000; essai++) {
		int quoi = essai % 12, bas = essai / 12 % 2;
		Image *c = bas ? &b : &d;
		int w = tire() % 201, x = tire() % (256 - w > 63 ? 64 : 256 - w), sx = tire() % (256 - w > 63 ? 64 : 256 - w), h = 1 + tire() % 5, y = tire() % 3;
		unsigned force = essai % 5 ? tire() % 256 : 255;
		remplir(&s, quoi == 0 || quoi == 2); remplir(c, 0);
		if (quoi == 11) for (int k = 0; k < 256 * 8; k += 3) s.px[k] = 0x030201;
		GdiFlush();
		for (int k = 0; k < 256 * 8; k++) avant[k] = c->px[k], source[k] = s.px[k];
		BLENDFUNCTION bf = {AC_SRC_OVER, 0, (BYTE)(quoi == 0 ? 255 : force), (BYTE)(quoi == 1 ? 0 : AC_SRC_ALPHA)};
		if (quoi < 3) AlphaBlend(c->dc, x, y, w, h, s.dc, sx, 0, w, h, bf);
		else if (quoi == 11) TransparentBlt(c->dc, x, y, w, h, s.dc, sx, 0, w, h, RGB(3, 2, 1));
		else BitBlt(c->dc, x, y, w, h, s.dc, sx, 0, rop[quoi]);
		GdiFlush();
		for (int j = 0; j < 8; j++)
			for (int i = 0; i < 256; i++) {
				int L = bas ? 7 - j : j; // ligne en memoire
				unsigned v = c->px[L * 256 + i] & 0xffffff, r = avant[L * 256 + i] & 0xffffff;
				if (i >= x && i < x + w && j >= y && j < y + h) {
					int SL = j - y; // la source est de haut en bas
					r = attendu(quoi, avant[L * 256 + i], source[SL * 256 + sx + i - x], force, 99 << 16 | 140 << 8 | 17 | 0) & 0xffffff;
					if (quoi == 8 || quoi == 9) r = attendu(quoi, avant[L * 256 + i], 0, 0, 17 << 16 | 140 << 8 | 99) & 0xffffff;
				}
				int ecart = 0;
				for (int k = 0; k < 24; k += 8) { int e = abs((int)(v >> k & 255) - (int)(r >> k & 255)); if (e > ecart) ecart = e; }
				if (ecart > (quoi == 2 && force != 255)) { if (faux++ < 8) printf("faux : cas %d essai %d x=%d w=%d force=%u point %d,%d : %06x au lieu de %06x\n", quoi, essai, x, w, force, i, j, v, r); }
			}
	}
	return faux;
}
int main(int argc, char **argv) {
	if (argc > 1) passes = atoi(argv[1]);
	QueryPerformanceFrequency(&F);
	Image a = image(W, H, 1), src = image(W, H, 1), alpha = image(W, H, 1), bas = image(W, H, 0), petit = image(64, 64, 1);
	remplir(&src, 0); remplir(&alpha, 1); remplir(&petit, 0);
	HBRUSH br = CreateSolidBrush(RGB(30, 90, 200));
	RECT tout = {0, 0, W, H}, bout = {10, 10, 74, 42};
	const wchar_t *texte = L"Le vif renard brun saute par-dessus le chien paresseux 0123456789 ABCDEFGH";
	int len = lstrlenW(texte);
	BLENDFUNCTION pixel = {AC_SRC_OVER, 0, 255, AC_SRC_ALPHA}, fixe = {AC_SRC_OVER, 0, 128, 0}, les2 = {AC_SRC_OVER, 0, 128, AC_SRC_ALPHA};
	MESURE("FillRect plein", a, 20, FillRect(a.dc, &tout, br));
	MESURE("FillRect 64x32", a, 2000, FillRect(a.dc, &bout, br));
	MESURE("PatBlt PATINVERT plein", a, 5, SelectObject(a.dc, br); PatBlt(a.dc, 0, 0, W, H, PATINVERT));
	MESURE("BitBlt plein", a, 20, BitBlt(a.dc, 0, 0, W, H, src.dc, 0, 0, SRCCOPY));
	MESURE("BitBlt 64x64", a, 2000, BitBlt(a.dc, i % 500, i % 300, 64, 64, petit.dc, 0, 0, SRCCOPY));
	MESURE("BitBlt SRCPAINT plein", a, 5, BitBlt(a.dc, 0, 0, W, H, src.dc, 0, 0, SRCPAINT));
	MESURE("StretchBlt x2", a, 5, StretchBlt(a.dc, 0, 0, W, H, src.dc, 0, 0, W / 2, H / 2, SRCCOPY));
	MESURE("StretchBlt reduit de moitie", a, 20, StretchBlt(a.dc, 0, 0, W / 2, H / 2, src.dc, 0, 0, W, H, SRCCOPY));
	MESURE("TransparentBlt plein", a, 5, TransparentBlt(a.dc, 0, 0, W, H, src.dc, 0, 0, W, H, RGB(1, 2, 3)));
	MESURE("AlphaBlend par point plein", a, 5, AlphaBlend(a.dc, 0, 0, W, H, alpha.dc, 0, 0, W, H, pixel));
	MESURE("AlphaBlend constant plein", a, 5, AlphaBlend(a.dc, 0, 0, W, H, src.dc, 0, 0, W, H, fixe));
	MESURE("AlphaBlend les deux plein", a, 5, AlphaBlend(a.dc, 0, 0, W, H, alpha.dc, 0, 0, W, H, les2));
	SetBkMode(a.dc, TRANSPARENT);
	MESURE("TextOutW 74 lettres", a, 500, TextOutW(a.dc, 5, i % 600, texte, len));
	SetBkMode(a.dc, OPAQUE);
	MESURE("TextOutW 74 lettres, fond", a, 500, TextOutW(a.dc, 5, i % 600, texte, len));
	SIZE t;
	MESURE("GetTextExtentPoint32W", a, 2000, GetTextExtentPoint32W(a.dc, texte, len, &t));
	MESURE("SetPixel", a, 20000, SetPixel(a.dc, i % W, i % H, RGB(i, 2, 3)));
	// image DIB de bas en haut (la forme par defaut de Windows) : petits dessins dans une grande image
	MESURE("bas en haut : FillRect 64x32", bas, 50, FillRect(bas.dc, &bout, br));
	MESURE("bas en haut : SetPixel", bas, 50, SetPixel(bas.dc, i % W, i % H, RGB(i, 2, 3)));
	MESURE("bas en haut : TextOutW", bas, 50, TextOutW(bas.dc, 5, i % 600, texte, len));
	MESURE("bas en haut : BitBlt depuis", a, 50, BitBlt(a.dc, 0, 0, 64, 64, bas.dc, 0, 0, SRCCOPY));
	int faux = verifier();
	printf("dessin : %d faux\n", faux);
	return faux != 0;
}
