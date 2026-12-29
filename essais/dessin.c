// Arbitre GDI et RichEdit : le meme .exe tourne en console sur Windows et dans la passerelle, sans fenetre visible.
// Chaque ligne "FAUX" est un ecart avec Windows. x86_64-w64-mingw32-gcc -O2 -static dessin.c -o dessin.exe -lgdi32
#include <windows.h>
#include <richedit.h>
#include <stdio.h>
#include <string.h>
#include "dessin_meta.h"

static int bad, done;
#define CHECK(c) do { done++; if (!(c)) { bad++; printf("FAUX ligne %d : %s\n", __LINE__, #c); fflush(stdout); } } while (0)
static unsigned *bits;
static HDC dc;
static void wipe(void) { RECT r = {0, 0, 200, 200}; FillRect(dc, &r, GetStockObject(WHITE_BRUSH)); }
// couleur 0xRRGGBB au point
static unsigned at(int x, int y) { GdiFlush(); return bits[y * 200 + x] & 0xffffff; }
static int reddish(unsigned c) { return (c >> 16) > 150 && (c & 255) < 90; }
static int bluish(unsigned c) { return (c & 255) > 150 && (c >> 16) < 90; }
static int greenish(unsigned c) { return (c >> 8 & 255) > 100 && (c >> 16) < 90 && (c & 255) < 90; }

static void regions(void) {
	HRGN a = CreateRectRgn(0, 0, 50, 50), b = CreateRectRgn(25, 25, 75, 75), r = CreateRectRgn(0, 0, 0, 0);
	RECT q;
	CHECK(CombineRgn(r, a, b, RGN_OR) == COMPLEXREGION);
	CHECK(GetRgnBox(r, &q) == COMPLEXREGION && q.left == 0 && q.top == 0 && q.right == 75 && q.bottom == 75);
	CHECK(PtInRegion(r, 60, 60) && !PtInRegion(r, 60, 10));
	CHECK(CombineRgn(r, a, b, RGN_AND) == SIMPLEREGION);
	GetRgnBox(r, &q);
	CHECK(q.left == 25 && q.top == 25 && q.right == 50 && q.bottom == 50);
	CHECK(CombineRgn(r, a, b, RGN_DIFF) == COMPLEXREGION && PtInRegion(r, 10, 40) && !PtInRegion(r, 40, 40));
	CHECK(CombineRgn(r, a, b, RGN_XOR) == COMPLEXREGION && !PtInRegion(r, 40, 40) && PtInRegion(r, 60, 60));
	CHECK(CombineRgn(r, a, a, RGN_DIFF) == NULLREGION);
	CHECK(OffsetRgn(a, 100, 100) == SIMPLEREGION && PtInRegion(a, 149, 149) && !PtInRegion(a, 150, 150));
	HRGN e = CreateEllipticRgn(0, 0, 100, 60);
	CHECK(PtInRegion(e, 50, 30) && !PtInRegion(e, 3, 3));
	q = (RECT){-10, -10, 5, 30};
	CHECK(RectInRegion(e, &q));
	POINT tri[3] = {{0, 0}, {100, 0}, {0, 100}};
	HRGN p = CreatePolygonRgn(tri, 3, ALTERNATE);
	CHECK(PtInRegion(p, 20, 20) && !PtInRegion(p, 80, 80));
	HRGN round = CreateRoundRectRgn(0, 0, 60, 60, 20, 20);
	CHECK(PtInRegion(round, 30, 1) && !PtInRegion(round, 1, 1));
	DWORD n = GetRegionData(r, 0, NULL);
	CHECK(GetRegionData(b, 0, NULL) == sizeof(RGNDATAHEADER) + sizeof(RECT) && n >= sizeof(RGNDATAHEADER));
	wipe();
	HBRUSH red = CreateSolidBrush(RGB(200, 0, 0));
	CombineRgn(r, b, NULL, RGN_COPY);
	FillRgn(dc, r, red);
	CHECK(reddish(at(30, 30)) && at(80, 80) == 0xffffff && at(20, 30) == 0xffffff);
	wipe();
	SelectClipRgn(dc, e);
	RECT all = {0, 0, 200, 200};
	FillRect(dc, &all, red);
	CHECK(reddish(at(50, 30)) && at(3, 3) == 0xffffff && at(150, 150) == 0xffffff);
	CHECK(GetClipBox(dc, &q) != ERROR && q.right >= 99 && q.right <= 100 && q.bottom >= 59 && q.bottom <= 60);
	SelectClipRgn(dc, NULL);
	wipe();
	IntersectClipRect(dc, 0, 0, 40, 40);
	ExcludeClipRect(dc, 10, 10, 20, 20);
	FillRect(dc, &all, red);
	CHECK(reddish(at(5, 5)) && at(15, 15) == 0xffffff && reddish(at(30, 30)) && at(50, 50) == 0xffffff);
	SelectClipRgn(dc, NULL);
	DeleteObject(a); DeleteObject(b); DeleteObject(r); DeleteObject(e); DeleteObject(p); DeleteObject(round); DeleteObject(red);
}

static void transforms(void) {
	HBRUSH red = CreateSolidBrush(RGB(200, 0, 0));
	SetGraphicsMode(dc, GM_ADVANCED);
	wipe();
	XFORM t = {2, 0, 0, 2, 10, 20};
	CHECK(SetWorldTransform(dc, &t));
	RECT r = {0, 0, 10, 10};
	FillRect(dc, &r, red);
	CHECK(reddish(at(12, 22)) && reddish(at(27, 37)) && at(33, 43) == 0xffffff && at(5, 5) == 0xffffff);
	XFORM back;
	CHECK(GetWorldTransform(dc, &back) && back.eM11 == 2 && back.eDy == 20);
	wipe();
	XFORM rot = {0, 1, -1, 0, 100, 100}; // quart de tour horaire autour de (100,100)
	SetWorldTransform(dc, &rot);
	RECT bar = {0, 0, 60, 10};
	FillRect(dc, &bar, red);
	CHECK(reddish(at(95, 140)) && at(140, 105) == 0xffffff);
	ModifyWorldTransform(dc, NULL, MWT_IDENTITY);
	SetGraphicsMode(dc, GM_COMPATIBLE);
	// texte penche a 90 degres : il monte au-dessus du point de depart
	wipe();
	HFONT f = CreateFontW(-20, 0, 900, 900, FW_BOLD, 0, 0, 0, DEFAULT_CHARSET, 0, 0, NONANTIALIASED_QUALITY, 0, L"Arial");
	HGDIOBJ old = SelectObject(dc, f);
	SetTextColor(dc, 0); SetBkMode(dc, TRANSPARENT);
	TextOutW(dc, 100, 150, L"HHHHHHHH", 8);
	int above = 0, right = 0;
	for (int y = 60; y < 145; y++) for (int x = 100; x < 120; x++) above += at(x, y) < 0x808080;
	for (int y = 155; y < 175; y++) for (int x = 110; x < 190; x++) right += at(x, y) < 0x808080;
	CHECK(above > 100 && right == 0);
	SelectObject(dc, old); DeleteObject(f); DeleteObject(red);
}

static void gradient(void) {
	wipe();
	TRIVERTEX v[3] = {{0, 0, 0xff00, 0, 0, 0}, {100, 100, 0, 0, 0xff00, 0}, {0, 100, 0, 0xff00, 0, 0}};
	GRADIENT_RECT g = {0, 1};
	CHECK(GdiGradientFill(dc, v, 2, &g, 1, GRADIENT_FILL_RECT_H));
	CHECK(reddish(at(2, 50)) && bluish(at(97, 50)));
	wipe();
	GRADIENT_TRIANGLE tr = {0, 1, 2};
	CHECK(GdiGradientFill(dc, v, 3, &tr, 1, GRADIENT_FILL_TRIANGLE));
	CHECK(reddish(at(2, 6)) && greenish(at(3, 96)) && at(90, 10) == 0xffffff);
}

static void picture(int ox) {
	CHECK(reddish(at(ox + 25, 25)));
	CHECK(bluish(at(ox + 75, 75)));
	CHECK(greenish(at(ox + 20, 75)));
	CHECK(at(ox + 25, 90) == 0xffffff);
}
static void metafiles(void) {
	RECT r = {0, 0, 101, 101};
	HENHMETAFILE e = SetEnhMetaFileBits(sizeof emf, emf);
	CHECK(e != NULL);
	ENHMETAHEADER h;
	CHECK(GetEnhMetaFileHeader(e, sizeof h, &h) && h.nRecords > 5);
	CHECK(GetEnhMetaFileBits(e, 0, NULL) == sizeof emf);
	wipe();
	CHECK(PlayEnhMetaFile(dc, e, &r));
	picture(0);
	wipe();
	RECT twice = {0, 0, 202, 202};
	PlayEnhMetaFile(dc, e, &twice);
	CHECK(reddish(at(80, 80)) && bluish(at(150, 150)));
	DeleteEnhMetaFile(e);
	METAFILEPICT mp = {MM_ANISOTROPIC, 0, 0, NULL};
	HENHMETAFILE w = SetWinMetaFileBits(sizeof wmf, wmf, NULL, &mp);
	CHECK(w != NULL);
	wipe();
	CHECK(PlayEnhMetaFile(dc, w, &r));
	CHECK(reddish(at(25, 25)) && bluish(at(75, 75)));
	DeleteEnhMetaFile(w);
	HMETAFILE m = SetMetaFileBitsEx(sizeof wmf, wmf);
	CHECK(m != NULL);
	wipe();
	CHECK(PlayMetaFile(dc, m));
	picture(0);
	DeleteMetaFile(m);
}

static DWORD CALLBACK sink(DWORD_PTR to, LPBYTE b, LONG n, LONG *done_) {
	char *s = (char *)to;
	size_t have = strlen(s);
	if (have + n < 8000) memcpy(s + have, b, n), s[have + n] = 0;
	*done_ = n;
	return 0;
}
static void rich(void) {
	LoadLibraryW(L"riched20.dll");
	HWND w = CreateWindowExW(0, L"RichEdit20W", L"", WS_POPUP | ES_MULTILINE, 0, 0, 300, 200, NULL, NULL, NULL, NULL);
	CHECK(w != NULL);
	static const char rtf[] = "{\\rtf1\\ansi{\\fonttbl{\\f0 Arial;}}{\\colortbl;\\red255\\green0\\blue0;}\\f0\\fs20 Un \\b gras\\b0  et \\cf1 rouge\\cf0 .\\par Deux}";
	SETTEXTEX st = {ST_DEFAULT, CP_ACP};
	CHECK(SendMessageW(w, EM_SETTEXTEX, (WPARAM)&st, (LPARAM)rtf));
	wchar_t t[200] = {0};
	GetWindowTextW(w, t, 200);
	CHECK(!wcscmp(t, L"Un gras et rouge.\r\nDeux"));
	CHARFORMATW cf = {sizeof cf};
	SendMessageW(w, EM_SETSEL, 3, 7);
	SendMessageW(w, EM_GETCHARFORMAT, SCF_SELECTION, (LPARAM)&cf);
	CHECK((cf.dwMask & CFM_BOLD) && (cf.dwEffects & CFE_BOLD));
	SendMessageW(w, EM_SETSEL, 0, 2);
	SendMessageW(w, EM_GETCHARFORMAT, SCF_SELECTION, (LPARAM)&cf);
	CHECK(!(cf.dwEffects & CFE_BOLD));
	SendMessageW(w, EM_SETSEL, 11, 16);
	SendMessageW(w, EM_GETCHARFORMAT, SCF_SELECTION, (LPARAM)&cf);
	CHECK(cf.crTextColor == RGB(255, 0, 0) && !(cf.dwEffects & CFE_AUTOCOLOR));
	CHARFORMATW set = {sizeof set};
	set.dwMask = CFM_ITALIC | CFM_COLOR; set.dwEffects = CFE_ITALIC; set.crTextColor = RGB(0, 0, 255);
	SendMessageW(w, EM_SETSEL, 0, 2);
	CHECK(SendMessageW(w, EM_SETCHARFORMAT, SCF_SELECTION, (LPARAM)&set));
	cf.cbSize = sizeof cf;
	SendMessageW(w, EM_GETCHARFORMAT, SCF_SELECTION, (LPARAM)&cf);
	CHECK((cf.dwEffects & CFE_ITALIC) && cf.crTextColor == RGB(0, 0, 255));
	wchar_t sel[50] = {0};
	CHECK(SendMessageW(w, EM_GETSELTEXT, 0, (LPARAM)sel) == 2 && !wcscmp(sel, L"Un"));
	TEXTRANGEW tr = {{3, 7}, sel};
	CHECK(SendMessageW(w, EM_GETTEXTRANGE, 0, (LPARAM)&tr) == 4 && !wcscmp(sel, L"gras"));
	SendMessageW(w, EM_SETSEL, -1, -1);
	SendMessageW(w, EM_SETSEL, 0, 0);
	SendMessageW(w, EM_REPLACESEL, TRUE, (LPARAM)L"Voici ");
	GetWindowTextW(w, t, 200);
	CHECK(!wcsncmp(t, L"Voici Un", 8));
	CHECK(SendMessageW(w, EM_CANUNDO, 0, 0));
	CHECK(SendMessageW(w, EM_UNDO, 0, 0));
	GetWindowTextW(w, t, 200);
	CHECK(!wcsncmp(t, L"Un gras", 7));
	CHECK(SendMessageW(w, EM_CANREDO, 0, 0) && SendMessageW(w, EM_REDO, 0, 0));
	GetWindowTextW(w, t, 200);
	CHECK(!wcsncmp(t, L"Voici Un", 8));
	static char out[8000];
	EDITSTREAM es = {(DWORD_PTR)out, 0, sink};
	SendMessageW(w, EM_STREAMOUT, SF_RTF, (LPARAM)&es);
	CHECK(!strncmp(out, "{\\rtf", 5) && strstr(out, "\\b") && strstr(out, "gras"));
	CHECK(SendMessageW(w, EM_GETLINECOUNT, 0, 0) == 2);
	DestroyWindow(w);
}

int main(void) {
	BITMAPINFO bi = {{sizeof(BITMAPINFOHEADER), 200, -200, 1, 32, BI_RGB}};
	dc = CreateCompatibleDC(NULL);
	HBITMAP b = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, (void **)&bits, NULL, 0);
	SelectObject(dc, b);
	static const struct { const char *name; void (*run)(void); } parts[] = {{"regions", regions}, {"transformations", transforms}, {"degrades", gradient}, {"metafichiers", metafiles}, {"richedit", rich}};
	for (int i = 0; i < 5; i++) { printf("-- %s\n", parts[i].name); fflush(stdout); parts[i].run(); fflush(stdout); }
	printf("%d verifications, %d faux\n", done, bad);
	return bad != 0;
}
