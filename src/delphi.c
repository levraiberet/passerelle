// Fonctions que tout programme Delphi importe, meme sans s'en servir : fenetres MDI, palettes, polices, trace.
// Celles qui dessinent sont vraies ; les palettes (ecrans de 256 couleurs) et les polices ajoutees repondent « non ».
#include "fen.h"

LRESULT WINAPI w_DefWindowProcW(HWND h, unsigned m, WPARAM wp, LPARAM lp);
LRESULT WINAPI w_DefWindowProcA(HWND h, unsigned m, WPARAM wp, LPARAM lp);
BOOL WINAPI w_BitBlt(DC *d, int x, int y, int w, int h, DC *s, int sx, int sy, DWORD rop);
BOOL WINAPI w_LineTo(DC *d, int x, int y);
BOOL WINAPI w_SetPixelV(DC *d, int x, int y, uint32_t c);
uint32_t WINAPI w_GetPixel(DC *d, int x, int y);
Gdi *WINAPI w_CreateCompatibleBitmap(DC *d, int w, int h);
int WINAPI w_SetDIBits(DC *d, Gdi *b, unsigned start, unsigned lines, const void *bits, const void *bi, unsigned usage);
Gdi *WINAPI w_CreateIconIndirect(const void *info);
Gdi *WINAPI w_CreatePalette(const void *lp);

// Sans vraie fenetre MDI, ces procedures se comportent comme celle par defaut.
W(LRESULT, DefFrameProcW, HWND h, HWND client, unsigned m, WPARAM wp, LPARAM lp) { return w_DefWindowProcW(h, m, wp, lp); }
W(LRESULT, DefFrameProcA, HWND h, HWND client, unsigned m, WPARAM wp, LPARAM lp) { return w_DefWindowProcA(h, m, wp, lp); }
W(LRESULT, DefMDIChildProcW, HWND h, unsigned m, WPARAM wp, LPARAM lp) { return w_DefWindowProcW(h, m, wp, lp); }
W(LRESULT, DefMDIChildProcA, HWND h, unsigned m, WPARAM wp, LPARAM lp) { return w_DefWindowProcA(h, m, wp, lp); }
W(BOOL, TranslateMDISysAccel, HWND client, void *msg) { return 0; }
W(BOOL, GetScrollBarInfo, HWND h, int objet, void *info) { SETERR(1400); return 0; }
W(Gdi *, CreateIcon, HANDLE inst, int w, int h, uint8_t planes, uint8_t bpp, const uint8_t *et, const uint8_t *ou) { return w_CreateIconIndirect(NULL); }

W(Gdi *, CreateHalftonePalette, DC *d) { return w_CreatePalette(NULL); }
W(BOOL, ResizePalette, Gdi *p, unsigned n) { return p != NULL; }
W(unsigned, GetNearestPaletteIndex, Gdi *p, uint32_t c) { return 0; }
W(unsigned, GetEnhMetaFilePaletteEntries, Gdi *g, unsigned n, void *e) { return 0; }
W(unsigned, GetEnhMetaFileDescriptionW, Gdi *g, unsigned n, wchar16 *t) { return 0; }
W(unsigned, GetWinMetaFileBits, Gdi *g, unsigned n, uint8_t *out, int mode, DC *d) { return 0; }
W(int, AddFontResourceW, const wchar16 *f) { return 0; }
W(int, AddFontResourceA, const char *f) { return 0; }
W(BOOL, RemoveFontResourceW, const wchar16 *f) { return 0; }
W(BOOL, RemoveFontResourceA, const char *f) { return 0; }

// Masque : un point blanc suit l'operation basse de rop, un point noir celle de l'octet haut.
W(BOOL, MaskBlt, DC *d, int x, int y, int w, int h, DC *s, int sx, int sy, Gdi *mask, int mx, int my, DWORD rop) {
	static const DWORD usual[] = {0x000042, 0x8800c6, 0x660046, 0xee0086, 0xcc0020, 0xaa0029, 0xff0062, 0x330008, 0x550009, 0xf00021, 0x5a0049};
	DWORD on = rop & 0xffffff, off = 0xaa0029;
	for (size_t i = 0; i < sizeof usual / sizeof *usual; i++) if (usual[i] >> 16 == rop >> 24) off = usual[i];
	if (!mask || !mask->px) return w_BitBlt(d, x, y, w, h, s, sx, sy, on);
	if (mx < 0 || my < 0 || w > mask->w - mx || h > mask->h - my) { SETERR(87); return 0; }
	dib_pull(mask);
	for (int j = 0; j < h; j++) {
		const uint32_t *m = mask->px + (size_t)(my + j) * mask->w + mx;
		for (int i = 0, n; i < w; i += n) {
			bool white = m[i] & 0xffffff;
			for (n = 1; i + n < w && !(m[i + n] & 0xffffff) == !white; n++) {}
			DWORD op = white ? on : off;
			if (op != 0xaa0029) w_BitBlt(d, x + i, y + j, n, 1, s, sx + i, sy + j, op);
		}
	}
	return 1;
}
W(BOOL, LineDDA, int x, int y, int x1, int y1, void WINAPI (*each)(int, int, LPARAM), LPARAM lp) { // sans le dernier point
	int dx = abs(x1 - x), dy = -abs(y1 - y), sx = x < x1 ? 1 : -1, sy = y < y1 ? 1 : -1, e = dx + dy;
	while (x != x1 || y != y1) {
		each(x, y, lp);
		int e2 = 2 * e;
		if (e2 >= dy) { e += dy; x += sx; }
		if (e2 <= dx) { e += dx; y += sy; }
	}
	return 1;
}
W(BOOL, AngleArc, DC *d, int x, int y, DWORD r, float start, float sweep) {
	int n = imax(2, imin(720, (int)(fabsf(sweep) / 3) + 2));
	for (int i = 0; i <= n; i++) {
		float a = (start + sweep * i / n) * (float)M_PI / 180;
		w_LineTo(d, x + (int)lroundf(r * cosf(a)), y - (int)lroundf(r * sinf(a)));
	}
	return 1;
}
W(int, GetBitmapBits, Gdi *b, int cb, uint8_t *out) { // lignes de haut en bas, 32 bits par point
	if (!b || !b->px) return 0;
	dib_pull(b);
	int all = b->w * b->h * 4;
	if (!out) return all;
	int n = imax(0, imin(cb, all));
	memcpy(out, b->px, n);
	return n;
}
W(Gdi *, CreateDIBitmap, DC *d, const int32_t *head, DWORD init, const void *bits, const void *bi, unsigned usage) {
	if (!head) return NULL;
	int w = head[1], h = abs(head[2]); // BITMAPINFOHEADER : taille, largeur, hauteur
	Gdi *g = w_CreateCompatibleBitmap(d, w, h);
	if (g && (init & 4) && bits && bi) w_SetDIBits(d, g, 0, h, bits, bi, usage);
	return g;
}
W(BOOL, ExtFloodFill, DC *d, int x, int y, uint32_t color, unsigned type) { // 0 : jusqu'au bord color, 1 : tant que c'est color
	enum { SIDE = 4096 };
	color &= 0xffffff;
	uint32_t c = w_GetPixel(d, x, y);
	if (c == ~0u || x < 0 || y < 0 || x >= SIDE || y >= SIDE || (c == color) != (type == 1) || !d->brush) return 0;
	uint32_t p = d->brush->color, ink = (p & 0xff) << 16 | (p & 0xff00) | (p >> 16 & 0xff);
	uint8_t *seen = calloc(SIDE / 8, SIDE);
	size_t cap = 1024, n = 1;
	uint32_t *todo = malloc(cap * sizeof *todo);
	if (!seen || !todo) { free(seen); free(todo); return 0; }
	todo[0] = y << 16 | x; seen[(y * SIDE + x) / 8] |= 1 << x % 8;
	while (n) {
		uint32_t q = todo[--n];
		int qx = q & 0xffff, qy = q >> 16;
		w_SetPixelV(d, qx, qy, ink);
		for (int k = 0; k < 4; k++) {
			int nx = qx + (k == 0) - (k == 1), ny = qy + (k == 2) - (k == 3);
			if (nx < 0 || ny < 0 || nx >= SIDE || ny >= SIDE || seen[(ny * SIDE + nx) / 8] >> nx % 8 & 1) continue;
			c = w_GetPixel(d, nx, ny);
			if (c == ~0u || (c == color) != (type == 1)) continue;
			seen[(ny * SIDE + nx) / 8] |= 1 << nx % 8;
			if (n == cap) { uint32_t *t = realloc(todo, (cap *= 2) * sizeof *todo); if (!t) { free(seen); free(todo); return 0; } todo = t; }
			todo[n++] = ny << 16 | nx;
		}
	}
	free(seen); free(todo);
	return 1;
}

#ifdef __i386__ // decalages 64 bits de ntdll : valeur dans edx:eax, compte dans cl
void w_allshl(void); void w_aullshr(void); void w_allshr(void);
__asm__(".text\n"
	".globl w_allshl\nw_allshl: cmpb $64,%cl\n jae 2f\n cmpb $32,%cl\n jae 1f\n shldl %cl,%eax,%edx\n shll %cl,%eax\n ret\n"
	"1: movl %eax,%edx\n xorl %eax,%eax\n andb $31,%cl\n shll %cl,%edx\n ret\n2: xorl %eax,%eax\n xorl %edx,%edx\n ret\n"
	".globl w_aullshr\nw_aullshr: cmpb $64,%cl\n jae 2f\n cmpb $32,%cl\n jae 1f\n shrdl %cl,%edx,%eax\n shrl %cl,%edx\n ret\n"
	"1: movl %edx,%eax\n xorl %edx,%edx\n andb $31,%cl\n shrl %cl,%eax\n ret\n2: xorl %eax,%eax\n xorl %edx,%edx\n ret\n"
	".globl w_allshr\nw_allshr: cmpb $64,%cl\n jae 2f\n cmpb $32,%cl\n jae 1f\n shrdl %cl,%edx,%eax\n sarl %cl,%edx\n ret\n"
	"1: movl %edx,%eax\n sarl $31,%edx\n andb $31,%cl\n sarl %cl,%eax\n ret\n2: sarl $31,%edx\n movl %edx,%eax\n ret\n");
EXPORT("_allshl", w_allshl)
EXPORT("_aullshr", w_aullshr)
EXPORT("_allshr", w_allshr)
#endif
