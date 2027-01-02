// user32 et voisins : rectangles, mesures du systeme, ressources, icones, presse-papiers, shell32, comctl32.
#include "wnd.h"
#include <ctype.h>
#include <stddef.h>
#include <time.h>
#include <wctype.h>

// --- rectangles ---------------------------------------------------------------------------------------
W(BOOL, SetRect, WRect *r, int l, int t, int rr, int b) { *r = (WRect){l, t, rr, b}; return 1; }
W(BOOL, SetRectEmpty, WRect *r) { *r = (WRect){0, 0, 0, 0}; return 1; }
W(BOOL, CopyRect, WRect *d, const WRect *s) { *d = *s; return 1; }
W(BOOL, OffsetRect, WRect *r, int x, int y) { r->left += x; r->right += x; r->top += y; r->bottom += y; return 1; }
W(BOOL, InflateRect, WRect *r, int x, int y) { r->left -= x; r->right += x; r->top -= y; r->bottom += y; return 1; }
W(BOOL, IsRectEmpty, const WRect *r) { return r->right <= r->left || r->bottom <= r->top; }
W(BOOL, EqualRect, const WRect *a, const WRect *b) { return !memcmp(a, b, sizeof *a); }
W(BOOL, PtInRect, const WRect *r, Point p) { return p.x >= r->left && p.x < r->right && p.y >= r->top && p.y < r->bottom; }
W(BOOL, IntersectRect, WRect *d, const WRect *a, const WRect *b) {
	WRect r = {imax(a->left, b->left), imax(a->top, b->top), imin(a->right, b->right), imin(a->bottom, b->bottom)};
	bool ok = r.right > r.left && r.bottom > r.top;
	*d = ok ? r : (WRect){0, 0, 0, 0};
	return ok;
}
W(BOOL, UnionRect, WRect *d, const WRect *a, const WRect *b) {
	if (w_IsRectEmpty(a)) *d = *b;
	else if (w_IsRectEmpty(b)) *d = *a;
	else *d = (WRect){imin(a->left, b->left), imin(a->top, b->top), imax(a->right, b->right), imax(a->bottom, b->bottom)};
	return !w_IsRectEmpty(d);
}

// --- systeme ----------------------------------------------------------------------------------------------
W(int, GetSystemMetrics, int i) {
	switch (i) {
	case 0: case 16: case 61: case 78: return 1280; case 1: case 17: case 62: case 79: return 800;
	case 2: case 3: case 20: case 21: return SCROLL_W; case 4: return 30; case 5: case 6: return 1; case 7: case 8: return 3;
	case 11: case 12: return 32; case 13: case 14: return 32; case 15: return MENU_H; case 19: case 75: return 1;
	case 28: return 120; case 29: return 30; case 32: case 33: return 4; case 34: return 120; case 35: return 30; case 36: case 37: return 4;
	case 43: return 3; case 45: case 46: return 2; case 49: case 50: return 16; case 54: case 55: return 26; case 68: case 69: return 4;
	case 80: return 1; case 92: return 0; case 5 * 16 + 3: return 0;
	}
	return 0;
}
W(int, GetSystemMetricsForDpi, int i, unsigned dpi) { return w_GetSystemMetrics(i); }
W(uint32_t, GetSysColor, int i) { uint32_t c = sys_color(i); return (c & 0xff) << 16 | (c & 0xff00) | (c >> 16 & 0xff); }
W(Gdi *, GetSysColorBrush, int i) {
	static Gdi b[32];
	if (i < 0 || i >= 32) return NULL;
	b[i] = (Gdi){.type = O_BRUSH, .stock = true, .color = sys_color(i)};
	return &b[i];
}
typedef struct { int h, w, esc, orient, weight; uint8_t italic, underline, strike, charset, out, clip, quality, pitch; } Lf;
static void message_font(void *out, bool wide) {
	Lf *f = out;
	memset(f, 0, sizeof *f + (wide ? 64 : 32));
	f->h = -13; f->weight = 400; f->charset = 1;
	if (wide) memcpy(f + 1, u"Segoe UI", 18); else strcpy((char *)(f + 1), "Segoe UI");
}
static BOOL system_parameters(unsigned a, unsigned n, void *p, bool wide) {
	switch (a) {
	case 48: if (p) *(WRect *)p = (WRect){0, 0, 1280, 760}; return 1; // zone de travail
	case 104: if (p) *(unsigned *)p = 3; return 1;                    // lignes par cran de molette
	case 41: { // mesures non clientes : 5 polices
		if (!p) return 0;
		int lf = sizeof(Lf) + (wide ? 64 : 32);
		uint8_t *m = p;
		int size = *(uint32_t *)m, full = 4 + 5 * 4 + lf + 2 * 4 + lf + 2 * 4 + 3 * lf;
		if (size < full) return 0;
		memset(m + 4, 0, size - 4);
		int v[5] = {1, 14, 14, 26, 26};
		memcpy(m + 4, v, sizeof v);
		int o = 24;
		message_font(m + o, wide); o += lf + 8;
		message_font(m + o, wide); o += lf + 8;
		for (int i = 0; i < 3; i++, o += lf) message_font(m + o, wide);
		return 1;
	}
	case 31: if (p) message_font(p, wide); return 1;
	case 0x42: return 0; // contraste eleve : non
	}
	return 1;
}
W(BOOL, SystemParametersInfoA, unsigned a, unsigned n, void *p, unsigned f) { return system_parameters(a, n, p, false); }
W(BOOL, SystemParametersInfoW, unsigned a, unsigned n, void *p, unsigned f) { return system_parameters(a, n, p, true); }
W(BOOL, SystemParametersInfoForDpi, unsigned a, unsigned n, void *p, unsigned f, unsigned dpi) { return system_parameters(a, n, p, true); }
W(BOOL, SetProcessDPIAware, void) { return 1; }
W(BOOL, SetProcessDpiAwarenessContext, void *c) { return 1; }
W(void *, SetThreadDpiAwarenessContext, void *c) { return (void *)-4; }
W(long, SetProcessDpiAwareness, int v) { return 0; }
W(unsigned, GetDpiForWindow, HWND h) { return 96; }
W(unsigned, GetDpiForSystem, void) { return 96; }
W(long, GetDpiForMonitor, void *m, int t, unsigned *x, unsigned *y) { *x = *y = 96; return 0; }
W(void *, MonitorFromWindow, HWND h, DWORD f) { return (void *)0x10001; }
W(void *, MonitorFromPoint, Point p, DWORD f) { return (void *)0x10001; }
W(void *, MonitorFromRect, const WRect *r, DWORD f) { return (void *)0x10001; }
typedef struct { uint32_t size; WRect monitor, work; uint32_t flags; } MonitorInfo;
W(BOOL, GetMonitorInfoA, void *m, MonitorInfo *i) { i->monitor = (WRect){0, 0, 1280, 800}; i->work = (WRect){0, 0, 1280, 760}; i->flags = 1; return 1; }
W(BOOL, GetMonitorInfoW, void *m, MonitorInfo *i) { return w_GetMonitorInfoA(m, i); }
typedef BOOL (WINAPI *MonProc)(void *, void *, WRect *, LPARAM);
W(BOOL, EnumDisplayMonitors, void *dc, const WRect *c, MonProc f, LPARAM lp) { WRect r = {0, 0, 1280, 800}; f((void *)0x10001, dc, &r, lp); return 1; }
W(BOOL, MessageBeep, unsigned t) { return 1; }
W(int, ShowCursor, BOOL show) { static int n; return show ? ++n : --n; }
W(BOOL, ClipCursor, const WRect *r) { return 1; }
W(void *, GetThreadDesktop, DWORD t) { return (void *)1; }
W(void *, GetProcessWindowStation, void) { return (void *)1; }
W(BOOL, GetUserObjectInformationW, void *h, int i, void *p, DWORD n, DWORD *need) { if (i == 1 && p && n >= 12) { ((uint32_t *)p)[0] = 0; ((uint32_t *)p)[1] = 0; ((uint32_t *)p)[2] = 1; if (need) *need = 12; return 1; } return 0; }
W(BOOL, ExitWindowsEx, unsigned f, DWORD r) { return 0; }
W(BOOL, LockWorkStation, void) { return 0; }
W(BOOL, RegisterHotKey, HWND h, int id, unsigned m, unsigned vk) { return 1; }
W(BOOL, UnregisterHotKey, HWND h, int id) { return 1; }
W(void *, SetWindowsHookExA, int id, void *fn, void *mod, DWORD t) { return (void *)1; }
W(void *, SetWindowsHookExW, int id, void *fn, void *mod, DWORD t) { return (void *)1; }
W(BOOL, UnhookWindowsHookEx, void *h) { return 1; }
W(LRESULT, CallNextHookEx, void *h, int c, WPARAM w, LPARAM l) { return 0; }
W(void *, SetWinEventHook, unsigned a, unsigned b, void *m, void *p, DWORD pid, DWORD tid, unsigned f) { return NULL; }
W(BOOL, UnhookWinEvent, void *h) { return 1; }

// --- barres de defilement (etat seulement pour les fenetres des programmes) -------------------------------------
typedef struct { uint32_t size, mask; int min, max; unsigned page; int pos, track; } ScrollInfo;
static struct Scroll { HWND h; int bar; ScrollInfo i; struct Scroll *next; } *scrolls;
static ScrollInfo *scroll_of(HWND h, int bar) {
	struct Scroll *s = scrolls;
	while (s && !(s->h == h && s->bar == bar)) s = s->next;
	if (!s) { s = calloc(1, sizeof *s); s->h = h; s->bar = bar; s->i.max = 100; s->next = scrolls; scrolls = s; }
	return &s->i;
}
static int clamp_pos(ScrollInfo *s) { int top = s->max - (s->page ? (int)s->page - 1 : 0); if (s->pos > top) s->pos = top; if (s->pos < s->min) s->pos = s->min; return s->pos; }
W(int, SetScrollInfo, HWND h, int bar, const ScrollInfo *i, BOOL redraw) {
	ScrollInfo *s = scroll_of(h, bar);
	if (i->mask & 1) s->min = i->min, s->max = i->max;
	if (i->mask & 2) s->page = i->page;
	if (i->mask & 4) s->pos = i->pos;
	return clamp_pos(s);
}
W(BOOL, GetScrollInfo, HWND h, int bar, ScrollInfo *i) {
	ScrollInfo *s = scroll_of(h, bar);
	if (i->mask & 1) i->min = s->min, i->max = s->max;
	if (i->mask & 2) i->page = s->page;
	if (i->mask & 4) i->pos = s->pos;
	if (i->mask & 16) i->track = s->pos;
	return 1;
}
W(int, SetScrollPos, HWND h, int bar, int pos, BOOL r) { ScrollInfo *s = scroll_of(h, bar); int old = s->pos; s->pos = pos; clamp_pos(s); return old; }
W(int, GetScrollPos, HWND h, int bar) { return scroll_of(h, bar)->pos; }
W(BOOL, SetScrollRange, HWND h, int bar, int lo, int hi, BOOL r) { ScrollInfo *s = scroll_of(h, bar); s->min = lo; s->max = hi; return 1; }
W(BOOL, GetScrollRange, HWND h, int bar, int *lo, int *hi) { ScrollInfo *s = scroll_of(h, bar); *lo = s->min; *hi = s->max; return 1; }
W(BOOL, ShowScrollBar, HWND h, int bar, BOOL show) { return 1; }
W(BOOL, EnableScrollBar, HWND h, unsigned bar, unsigned a) { return 1; }

// --- curseurs, icones, chaines, images -------------------------------------------------------------------------
W(void *, LoadCursorA, void *inst, const char *name) { return (void *)(uintptr_t)name; }
W(void *, LoadCursorW, void *inst, const wchar16 *name) { return (void *)(uintptr_t)name; }
W(void *, LoadCursorFromFileW, const wchar16 *n) { return (void *)32512; }
W(void *, SetCursor, void *c) { static void *old; void *r = old; old = c; set_cursor_for(c); return r; }
W(void *, GetCursor, void) { return (void *)32512; }
W(BOOL, DestroyCursor, void *c) { return 1; }
static Gdi *icon_of(const Module *m, const void *name, int want) {
	int w, h;
	uint32_t *px = m ? res_icon(m, name, want, &w, &h) : NULL;
	if (!px) { // icone du systeme : un carre neutre
		w = h = want;
		px = calloc((size_t)w * h, 4);
		for (int y = 3; y < h - 3; y++) for (int x = 3; x < w - 3; x++) px[y * w + x] = 0xff808080;
	}
	Gdi *g = calloc(1, sizeof *g);
	g->type = O_BITMAP; g->w = w; g->h = h; g->px = px;
	return g;
}
W(Gdi *, LoadIconA, void *inst, const char *name) { wchar16 *k = (uintptr_t)name >= 0x10000 ? u16dup(name) : NULL; Gdi *g = icon_of(inst ? module_at(inst) : NULL, k ? (const void *)k : name, 32); free(k); return g; }
W(Gdi *, LoadIconW, void *inst, const wchar16 *name) { return icon_of(inst ? module_at(inst) : NULL, name, 32); }
W(long, LoadIconWithScaleDown, void *inst, const wchar16 *name, int cx, int cy, Gdi **out) {
	extern WINAPI Gdi *w_LoadImageW(void *, const wchar16 *, unsigned, int, int, unsigned);
	if (!out) return (long)0x80070057;
	*out = w_LoadImageW(inst, name, 1, cx, cy, 0);
	return *out ? 0 : (long)0x80070715; // ressource absente
}
EXPORT("comctl32#381", w_LoadIconWithScaleDown)
W(long, LoadIconMetric, void *inst, const wchar16 *name, int metric, Gdi **out) { *out = icon_of(inst ? module_at(inst) : NULL, name, metric ? 32 : 16); return 0; }
Gdi *bitmap_dib(const uint8_t *d, uint32_t size, uint32_t at) { // at : debut des points, 0 = juste apres l'en-tete
	if (!d || size < 40) return NULL;
	const int32_t *hdr = (const void *)d;
	int hsize = hdr[0], w = hdr[1], h = abs(hdr[2]), bpp = d[14] | d[15] << 8;
	uint32_t used = *(const uint32_t *)(d + 32), comp = *(const uint32_t *)(d + 16);
	if (hsize < 40 || (uint32_t)hsize > size || w < 1 || h < 1 || w > 8192 || h > 8192 || bpp > 32) return NULL;
	uint64_t ncol = bpp <= 8 ? (used && used <= 1u << bpp ? used : 1u << bpp) : 0;
	uint64_t off = at ? at : hsize + ncol * 4 + (comp == 3 && hsize == 40 ? 12 : 0), need = (uint64_t)((w * bpp + 31) / 32 * 4) * h;
	if (hsize + ncol * 4 > size || off + need > size) return NULL;
	Gdi *g = w_CreateCompatibleBitmap(NULL, w, h);
	if (g) w_SetDIBits(NULL, g, 0, h, d + off, (const void *)d, 0);
	return g;
}
static Gdi *bitmap_res(const Module *m, const void *name) {
	uint32_t size = 0;
	const uint8_t *d = m ? res_find(m, (void *)2, name, &size) : NULL;
	return bitmap_dib(d, size, 0);
}
// Fichier .bmp ; cx et cy non nuls : mis a cette taille (moyenne des points couverts).
static Gdi *bitmap_file(const wchar16 *name, int cx, int cy) {
	char path[4096];
	w2lin(name, path, sizeof path);
	FILE *f = fopen(path, "re");
	if (!f) { SETERR(2); return NULL; }
	Gdi *g = NULL;
	uint8_t *d = NULL;
	long n = fseek(f, 0, SEEK_END) ? -1 : ftell(f);
	if (n >= 54 && n <= 64 << 20 && !fseek(f, 0, SEEK_SET) && (d = malloc(n)) && fread(d, 1, n, f) == (size_t)n && d[0] == 'B' && d[1] == 'M') {
		uint32_t at, comp;
		memcpy(&at, d + 10, 4);
		memcpy(&comp, d + 30, 4);
		memmove(d, d + 14, n - 14); // l'en-tete doit etre aligne
		if (at >= 54 && (comp == 0 || comp == 3)) g = bitmap_dib(d, n - 14, at - 14);
	}
	free(d);
	fclose(f);
	if (!g || cx < 0 || cy < 0 || cx > 8192 || cy > 8192 || (!cx && !cy)) return g;
	if (!cx) cx = g->w;
	if (!cy) cy = g->h;
	Gdi *o = cx == g->w && cy == g->h ? NULL : w_CreateCompatibleBitmap(NULL, cx, cy);
	if (!o) return g;
	for (int y = 0; y < cy; y++) for (int x = 0; x < cx; x++) {
		int x0 = (int64_t)x * g->w / cx, x1 = (int64_t)(x + 1) * g->w / cx, y0 = (int64_t)y * g->h / cy, y1 = (int64_t)(y + 1) * g->h / cy;
		if (x1 <= x0) x1 = x0 + 1;
		if (y1 <= y0) y1 = y0 + 1;
		uint64_t s[4] = {0};
		for (int j = y0; j < y1; j++) for (int i = x0; i < x1; i++) for (int k = 0; k < 4; k++) s[k] += g->px[j * g->w + i] >> k * 8 & 255;
		uint32_t v = 0, c = (x1 - x0) * (y1 - y0);
		for (int k = 0; k < 4; k++) v |= (uint32_t)(s[k] / c) << k * 8;
		o->px[y * cx + x] = v;
	}
	w_DeleteObject(g);
	return o;
}
// Images du systeme : seule la planche des cases a cocher (OBM_CHECKBOXES) est demandee, et seulement pour sa taille : 4 sur 3 cases de 16 points.
static Gdi *bitmap_sys(const void *inst, const void *name) { return !inst && (uintptr_t)name == 32759 ? w_CreateCompatibleBitmap(NULL, 64, 48) : NULL; }
W(Gdi *, LoadBitmapA, void *inst, const char *name) { Gdi *sys = bitmap_sys(inst, name); if (sys) return sys; wchar16 *k = (uintptr_t)name >= 0x10000 ? u16dup(name) : NULL; Gdi *g = bitmap_res(module_at(inst), k ? (const void *)k : name); free(k); return g; }
W(Gdi *, LoadBitmapW, void *inst, const wchar16 *name) { Gdi *sys = bitmap_sys(inst, name); if (sys) return sys; return bitmap_res(module_at(inst), name); }
W(Gdi *, LoadImageW, void *inst, const wchar16 *name, unsigned type, int cx, int cy, unsigned flags) {
	if (flags & 0x10) return type || (uintptr_t)name < 0x10000 ? NULL : bitmap_file(name, cx, cy); // icones et curseurs en fichier : non pris en charge
	if (type == 1) return icon_of(inst ? module_at(inst) : NULL, name, cx ? cx : 32);
	if (type == 2) return (Gdi *)(uintptr_t)name;
	return bitmap_res(module_at(inst), name);
}
W(Gdi *, LoadImageA, void *inst, const char *name, unsigned type, int cx, int cy, unsigned flags) { wchar16 *k = (uintptr_t)name >= 0x10000 ? u16dup(name) : NULL; Gdi *g = w_LoadImageW(inst, k ? k : (const wchar16 *)name, type, cx, cy, flags); free(k); return g; }
W(BOOL, DestroyIcon, Gdi *g) { return w_DeleteObject(g); }
W(Gdi *, CopyIcon, Gdi *g) { return g; }
W(Gdi *, CopyImage, Gdi *g, unsigned t, int cx, int cy, unsigned f) { return g; }
W(BOOL, DrawIconEx, DC *d, int x, int y, Gdi *g, int cx, int cy, unsigned step, Gdi *brush, unsigned flags) {
	if (!d || !g || (uintptr_t)g < 0x10000 || g->type != O_BITMAP) return 0;
	DC *s = dc_new();
	s->memory = true;
	s->px = g->px; s->w = g->w; s->h = g->h; s->clip = rect(0, 0, g->w, g->h);
	w_AlphaBlend(d, x, y, cx ? cx : g->w, cy ? cy : g->h, s, 0, 0, g->w, g->h, 0x01ff0000);
	dc_free(s);
	return 1;
}
W(BOOL, DrawIcon, DC *d, int x, int y, Gdi *g) { return w_DrawIconEx(d, x, y, g, 0, 0, 0, NULL, 3); }
W(Gdi *, CreateIconIndirect, const void *info) { return icon_of(NULL, NULL, 32); }
W(BOOL, GetIconInfo, Gdi *g, void *info) { return 0; }
W(int, LoadStringW, void *inst, unsigned id, wchar16 *out, int n) {
	int len = 0;
	const Module *m = module_at(inst);
	const wchar16 *s = res_string(m ? m : exe_module, id, &len);
	if (!s) { if (out && n > 0) out[0] = 0; return 0; }
	if (!n) { *(const wchar16 **)out = s; return len; }
	int k = imin(len, n - 1);
	memcpy(out, s, k * 2);
	out[k] = 0;
	return k;
}
W(int, LoadStringA, void *inst, unsigned id, char *out, int n) {
	int len = 0;
	const Module *m = module_at(inst);
	const wchar16 *s = res_string(m ? m : exe_module, id, &len);
	if (n <= 0) return 0;
	if (!s) { out[0] = 0; return 0; }
	wchar16 *t = calloc(len + 1, 2);
	memcpy(t, s, len * 2);
	char *u = u8dup(t);
	int k = to_buffer(u ? u : "", out, n, false);
	free(t); free(u);
	return k;
}

// --- presse-papiers --------------------------------------------------------------------------------------------
static void *clip_data;
W(BOOL, OpenClipboard, HWND h) { return 1; }
W(BOOL, CloseClipboard, void) { return 1; }
W(BOOL, EmptyClipboard, void) { clip_data = NULL; return 1; }
W(HANDLE, SetClipboardData, unsigned fmt, HANDLE mem) { // GlobalAlloc : le bloc est directement lisible
	if (mem && (fmt == 1 || fmt == 7)) ecran_copy(mem);
	else if (mem && fmt == 13) { char *u = u8dup(mem); if (u) ecran_copy(u); free(u); }
	return mem;
}
W(HANDLE, GetClipboardData, unsigned fmt) {
	if (fmt != 1 && fmt != 7 && fmt != 13) return NULL;
	char *t = ecran_paste();
	if (!t) return NULL;
	size_t n = strlen(t);
	heap_free(clip_data);
	clip_data = heap_alloc((n + 1) * 2, true);
	if (fmt == 13) u8_to_u16(t, -1, clip_data, n + 1); else memcpy(clip_data, t, n + 1);
	free(t);
	return clip_data;
}
W(BOOL, IsClipboardFormatAvailable, unsigned fmt) { if (fmt != 1 && fmt != 13 && fmt != 7) return 0; char *t = ecran_paste(); free(t); return t != NULL; }
W(int, CountClipboardFormats, void) { return w_IsClipboardFormatAvailable(13) ? 3 : 0; }
// Formats enregistres : un numero par nom (sans casse), a partir de 0xc000.
static char *clip_names[256];
W(unsigned, RegisterClipboardFormatA, const char *n) {
	if (!n || !*n) { SETERR(87); return 0; }
	for (int i = 0; i < 256; i++) {
		if (!clip_names[i]) clip_names[i] = strdup(n);
		if (!strcasecmp(clip_names[i], n)) return 0xc000 + i;
	}
	SETERR(8);
	return 0;
}
W(unsigned, RegisterClipboardFormatW, const wchar16 *n) { char *u = n ? u8dup(n) : NULL; unsigned r = w_RegisterClipboardFormatA(u); free(u); return r; }
W(int, GetClipboardFormatNameW, unsigned f, wchar16 *b, int n) {
	if (f < 0xc000 || f > 0xc0ff || !clip_names[f - 0xc000] || !b || n < 1) { SETERR(87); return 0; }
	int k = u8_to_u16(clip_names[f - 0xc000], -1, NULL, 0);
	if (k >= n) k = n - 1;
	u8_to_u16(clip_names[f - 0xc000], -1, b, k + 1);
	b[k] = 0;
	return k;
}
W(int, GetClipboardFormatNameA, unsigned f, char *b, int n) {
	if (f < 0xc000 || f > 0xc0ff || !clip_names[f - 0xc000] || !b || n < 1) { SETERR(87); return 0; }
	return snprintf(b, n, "%s", clip_names[f - 0xc000]) < n ? (int)strlen(b) : n - 1;
}
// Les changements du presse-papiers du bureau ne sont pas annonces : s'inscrire echoue.
W(HWND, SetClipboardViewer, HWND h) { (void)h; SETERR(50); return 0; }
W(BOOL, ChangeClipboardChain, HWND a, HWND b) { (void)a; (void)b; return 0; }

// --- pas d'ecran tactile, de stylet ni de fenetre translucide -------------------------------------------------------
W(BOOL, RegisterTouchWindow, HWND h, unsigned f) { (void)h; (void)f; SETERR(50); return 0; }
W(BOOL, UnregisterTouchWindow, HWND h) { (void)h; SETERR(50); return 0; }
W(BOOL, IsTouchWindow, HWND h, unsigned *f) { (void)h; if (f) *f = 0; return 0; }
W(BOOL, GetPointerType, unsigned id, DWORD *t) { (void)id; (void)t; SETERR(87); return 0; }
W(BOOL, GetPointerInfo, unsigned id, void *i) { (void)id; (void)i; SETERR(87); return 0; }
W(BOOL, GetPointerPenInfo, unsigned id, void *i) { (void)id; (void)i; SETERR(87); return 0; }
W(BOOL, GetPointerPenInfoHistory, unsigned id, DWORD *n, void *i) { (void)id; (void)n; (void)i; SETERR(87); return 0; }
W(BOOL, GetPointerFrameTouchInfo, unsigned id, DWORD *n, void *i) { (void)id; (void)n; (void)i; SETERR(87); return 0; }
W(BOOL, GetPointerFrameTouchInfoHistory, unsigned id, DWORD *e, DWORD *n, void *i) { (void)id; (void)e; (void)n; (void)i; SETERR(87); return 0; }
W(BOOL, SkipPointerFrameMessages, unsigned id) { (void)id; SETERR(87); return 0; }
W(BOOL, GetPointerDeviceRects, HANDLE d, void *a, void *b) { (void)d; (void)a; (void)b; SETERR(87); return 0; }
W(BOOL, UpdateLayeredWindow, HWND h, void *dc, void *pos, void *size, void *src, void *from, uint32_t key, void *blend, DWORD flags) { (void)h; (void)dc; (void)pos; (void)size; (void)src; (void)from; (void)key; (void)blend; (void)flags; SETERR(50); return 0; }
W(BOOL, UpdateLayeredWindowIndirect, HWND h, const void *info) { (void)h; (void)info; SETERR(50); return 0; }
W(HANDLE, RegisterPowerSettingNotification, HANDLE h, const void *guid, DWORD flags) { (void)h; (void)guid; (void)flags; SETERR(50); return NULL; }
W(BOOL, UnregisterPowerSettingNotification, HANDLE h) { (void)h; SETERR(6); return 0; }
W(long, GetDisplayConfigBufferSizes, uint32_t flags, uint32_t *np, uint32_t *nm) { (void)flags; if (np) *np = 0; if (nm) *nm = 0; return 50; }
W(long, QueryDisplayConfig, uint32_t flags, uint32_t *np, void *p, uint32_t *nm, void *m, void *topo) { (void)flags; (void)np; (void)p; (void)nm; (void)m; (void)topo; return 50; }
W(long, DisplayConfigGetDeviceInfo, void *h) { (void)h; return 50; }
W(BOOL, AttachThreadInput, DWORD a, DWORD b, BOOL on) { (void)a; (void)b; (void)on; return 0; }
W(BOOL, EnableNonClientDpiScaling, HWND h) { (void)h; return 1; }
W(BOOL, IsValidDpiAwarenessContext, void *c) { intptr_t v = (intptr_t)c; return v <= -1 && v >= -5; }
W(void *, GetThreadDpiAwarenessContext, void) { return (void *)-4; }
typedef struct { DWORD size; WRect item, button; DWORD state; HWND combo, edit, list; } ComboInfo;
W(BOOL, GetComboBoxInfo, HWND h, ComboInfo *i) { // pas de fenetre de liste a part ; « edit » : la boite elle-meme
	Win *w = win_of(h);
	if (!w || !i || i->size < sizeof *i || !w->cls) { SETERR(87); return 0; }
	int cw, ch;
	win_client(w, &cw, &ch);
	i->item = (WRect){3, 3, cw - 22, ch - 3};
	i->button = (WRect){cw - 20, 1, cw - 1, ch - 1};
	i->state = 0;
	i->combo = h; i->edit = h; i->list = 0;
	return 1;
}
W(BOOL, GetMenuBarInfo, HWND h, long object, long item, void *info) { (void)h; (void)object; (void)item; (void)info; SETERR(50); return 0; }
W(BOOL, AddClipboardFormatListener, HWND h) { return 1; }
W(BOOL, RemoveClipboardFormatListener, HWND h) { return 1; }
W(HWND, GetClipboardOwner, void) { return 0; }
W(uint32_t, GetClipboardSequenceNumber, void) { return 1; }

// --- texte ----------------------------------------------------------------------------------------------------------
CDECL_W(int, wsprintfA, char *d, const char *fmt, ...) {
	MSVA(fmt);
	char *s;
	int n = win_format(&s, fmt, a, false);
	if (n > 1023) n = 1023;
	memcpy(d, s, n); d[n] = 0;
	free(s);
	return n;
}
CDECL_W(int, wsprintfW, wchar16 *d, const wchar16 *fmt, ...) {
	MSVA(fmt);
	char *f = u8dup(fmt), *s;
	win_format(&s, f, a, true);
	int n = to_buffer(s, d, 1024, true);
	free(f); free(s);
	return n;
}
W(int, wvsprintfA, char *d, const char *fmt, const uintptr_t *a) { char *s; int n = win_format(&s, fmt, a, false); if (n > 1023) n = 1023; memcpy(d, s, n); d[n] = 0; free(s); return n; }
W(int, wvsprintfW, wchar16 *d, const wchar16 *fmt, const uintptr_t *a) { char *f = u8dup(fmt), *s; win_format(&s, f, a, true); int n = to_buffer(s, d, 1024, true); free(f); free(s); return n; }
static void change_utf8(char *s, size_t n, bool up) { // en place : les lettres accentuees gardent leur longueur en UTF-8
	for (size_t i = 0; i < n && s[i]; i++) {
		uint8_t c = s[i];
		if (c < 0x80) s[i] = up ? toupper(c) : tolower(c);
		else if (c == 0xc3 && i + 1 < n && s[i + 1]) { // Latin-1 : é <-> É
			uint8_t d = s[++i];
			if (up && d >= 0xa0 && d <= 0xbe && d != 0xb7) s[i] = d - 0x20;
			if (!up && d >= 0x80 && d <= 0x9e && d != 0x97) s[i] = d + 0x20;
		}
	}
}
static uintptr_t change_a(uintptr_t s, bool up) {
	if (s < 0x10000) return up ? toupper(s) : tolower(s);
	change_utf8((char *)s, strlen((char *)s), up);
	return s;
}
static uintptr_t change_w(uintptr_t s, bool up) {
	if (s < 0x10000) return up ? nls_upper(s) : nls_lower(s);
	for (wchar16 *p = (wchar16 *)s; *p; p++) *p = up ? nls_upper(*p) : nls_lower(*p);
	return s;
}
W(uintptr_t, CharUpperA, uintptr_t s) { return change_a(s, true); }
W(uintptr_t, CharLowerA, uintptr_t s) { return change_a(s, false); }
W(uintptr_t, CharUpperW, uintptr_t s) { return change_w(s, true); }
W(uintptr_t, CharLowerW, uintptr_t s) { return change_w(s, false); }
W(DWORD, CharUpperBuffW, wchar16 *s, DWORD n) { for (DWORD i = 0; i < n; i++) s[i] = nls_upper(s[i]); return n; }
W(DWORD, CharLowerBuffW, wchar16 *s, DWORD n) { for (DWORD i = 0; i < n; i++) s[i] = nls_lower(s[i]); return n; }
W(DWORD, CharUpperBuffA, char *s, DWORD n) { change_utf8(s, n, true); return n; }
W(DWORD, CharLowerBuffA, char *s, DWORD n) { change_utf8(s, n, false); return n; }
W(char *, CharNextA, const char *s) { if (*s) { s++; while ((*s & 0xc0) == 0x80) s++; } return (char *)s; }
W(wchar16 *, CharNextW, const wchar16 *s) { return (wchar16 *)(*s ? s + 1 : s); }
W(char *, CharPrevA, const char *start, const char *s) { if (s > start) { s--; while (s > start && (*s & 0xc0) == 0x80) s--; } return (char *)s; }
W(char *, CharPrevExA, uint16_t cp, const char *start, const char *s, DWORD f) { return w_CharPrevA(start, s); }
W(char *, CharNextExA, uint16_t cp, const char *s, DWORD f) { return w_CharNextA(s); }
W(BOOL, IsHungAppWindow, HWND h) { return 0; }
W(wchar16 *, CharPrevW, const wchar16 *start, const wchar16 *s) { return (wchar16 *)(s > start ? s - 1 : s); }
W(BOOL, CharToOemA, const char *s, char *d) { if (s != d) strcpy(d, s); return 1; }
W(BOOL, OemToCharA, const char *s, char *d) { return w_CharToOemA(s, d); }
W(BOOL, IsCharAlphaW, wchar16 c) { return iswalpha(c) != 0; }
W(BOOL, IsCharAlphaA, char c) { return isalpha((uint8_t)c) != 0; }
W(BOOL, IsCharAlphaNumericW, wchar16 c) { return iswalnum(c) != 0; }
W(BOOL, IsCharAlphaNumericA, char c) { return isalnum((uint8_t)c) != 0; }
W(BOOL, IsCharUpperW, wchar16 c) { return iswupper(c) != 0; }
W(BOOL, IsCharLowerW, wchar16 c) { return iswlower(c) != 0; }

// --- comctl32 -------------------------------------------------------------------------------------------------------------
W(void, InitCommonControls, void) {}
W(BOOL, InitCommonControlsEx, const void *p) { return 1; }
EXPORT("comctl32#17", w_InitCommonControls)
W(HWND, CreateStatusWindowW, int style, const wchar16 *t, HWND parent, unsigned id) { char *u = u8dup(t ? t : u""); HWND h = win_create("msctls_statusbar32", u ? u : "", style, 0, 0, 0, 0, 0, parent, id); free(u); return h; }
W(HWND, CreateStatusWindowA, int style, const char *t, HWND parent, unsigned id) { return win_create("msctls_statusbar32", t ? t : "", style, 0, 0, 0, 0, 0, parent, id); }
typedef LRESULT (WINAPI *SubProc)(HWND, unsigned, WPARAM, LPARAM, uintptr_t, uintptr_t);
typedef struct Sub { HWND h; SubProc fn; uintptr_t id, data; struct Sub *next; } Sub;
typedef struct Chain { HWND h; WndProc old; bool wide; Sub *cur; struct Chain *next; } Chain;
static Sub *subs;
static Chain *chains;
static Chain *chain_of(HWND h) { Chain *c = chains; while (c && c->h != h) c = c->next; return c; }
static LRESULT next_sub(Chain *c, Sub *s, HWND h, unsigned m, WPARAM wp, LPARAM lp) {
	while (s && s->h != h) s = s->next;
	if (!s) return w_CallWindowProcW(c->old, h, m, wp, lp);
	Sub *save = c->cur;
	c->cur = s;
	LRESULT r = s->fn(h, m, wp, lp, s->id, s->data);
	c->cur = save;
	return r;
}
static LRESULT WINAPI sub_entry(HWND h, unsigned m, WPARAM wp, LPARAM lp) { Chain *c = chain_of(h); return c ? next_sub(c, subs, h, m, wp, lp) : 0; }
W(BOOL, SetWindowSubclass, HWND h, SubProc fn, uintptr_t id, uintptr_t data) {
	Win *w = win_of(h);
	if (!w) return 0;
	for (Sub *s = subs; s; s = s->next) if (s->h == h && s->fn == fn && s->id == id) { s->data = data; return 1; }
	Sub *s = malloc(sizeof *s);
	*s = (Sub){h, fn, id, data, subs};
	subs = s;
	if (!chain_of(h)) { Chain *c = calloc(1, sizeof *c); *c = (Chain){h, w->proc, w->wide, NULL, chains}; chains = c; w->proc = sub_entry; w->wide = true; }
	return 1;
}
W(BOOL, RemoveWindowSubclass, HWND h, SubProc fn, uintptr_t id) {
	for (Sub *s = subs; s; s = s->next) if (s->h == h && s->fn == fn && s->id == id) { s->h = 0; return 1; } // jamais liberee : elle peut etre en cours
	return 0;
}
W(BOOL, GetWindowSubclass, HWND h, SubProc fn, uintptr_t id, uintptr_t *data) { for (Sub *s = subs; s; s = s->next) if (s->h == h && s->fn == fn && s->id == id) { if (data) *data = s->data; return 1; } return 0; }
W(LRESULT, DefSubclassProc, HWND h, unsigned m, WPARAM wp, LPARAM lp) { Chain *c = chain_of(h); return c && c->cur ? next_sub(c, c->cur->next, h, m, wp, lp) : 0; }
EXPORT("comctl32#410", w_SetWindowSubclass)
EXPORT("comctl32#411", w_GetWindowSubclass)
EXPORT("comctl32#412", w_RemoveWindowSubclass)
EXPORT("comctl32#413", w_DefSubclassProc)

// --- shell32 ----------------------------------------------------------------------------------------------------------------
DWORD shell_launch(const char *verb, const char *file, const char *params, const char *dir, HANDLE *proc); // fils.c
W(uintptr_t, ShellExecuteA, HWND h, const char *op, const char *file, const char *args, const char *dir, int show) {
	(void)h; (void)show;
	DWORD e = shell_launch(op, file, args, dir, NULL);
	return !e ? 33 : e == 2 ? 2 : 31;
}
W(uintptr_t, ShellExecuteW, HWND h, const wchar16 *op, const wchar16 *file, const wchar16 *args, const wchar16 *dir, int show) {
	char *o = u8dup(op), *f = u8dup(file), *a = u8dup(args), *d = u8dup(dir);
	uintptr_t r = w_ShellExecuteA(h, o, f, a, d, show);
	free(o); free(f); free(a); free(d);
	return r;
}
typedef struct { DWORD size, mask; HWND h; const void *verb, *file, *params, *dir; int show; uintptr_t inst; void *idl; const void *cls; HANDLE key; DWORD hotkey; HANDLE icon, process; } ExecInfo; // SHELLEXECUTEINFO
static BOOL exec_ex(ExecInfo *i, bool wide) {
	if (!i || i->size < sizeof *i) { SETERR(87); return 0; }
	char *s[4];
	const void *in[4] = {i->verb, i->file, i->params, i->dir};
	for (int k = 0; k < 4; k++) s[k] = !in[k] ? NULL : wide ? u8dup(in[k]) : strdup(in[k]);
	HANDLE p = NULL;
	DWORD e = shell_launch(s[0], s[1], s[2], s[3], i->mask & 0x40 ? &p : NULL); // SEE_MASK_NOCLOSEPROCESS
	for (int k = 0; k < 4; k++) free(s[k]);
	i->inst = e ? 31 : 33;
	if (i->mask & 0x40) i->process = p;
	if (e) SETERR(e);
	return !e;
}
W(BOOL, ShellExecuteExW, ExecInfo *i) { return exec_ex(i, true); }
W(BOOL, ShellExecuteExA, ExecInfo *i) { return exec_ex(i, false); }
W(void, DragAcceptFiles, HWND h, BOOL a) {}
W(unsigned, DragQueryFileW, void *d, unsigned i, wchar16 *b, unsigned n) { return 0; }
W(unsigned, DragQueryFileA, void *d, unsigned i, char *b, unsigned n) { return 0; }
W(BOOL, DragQueryPoint, void *d, Point *p) { return 0; }
W(void, DragFinish, void *d) {}
W(BOOL, Shell_NotifyIconW, DWORD m, void *d) { return 1; }
W(BOOL, Shell_NotifyIconA, DWORD m, void *d) { return 1; }
W(Gdi *, ExtractIconW, void *inst, const wchar16 *f, unsigned i) { return icon_of(exe_module, NULL, 32); }
W(Gdi *, ExtractIconA, void *inst, const char *f, unsigned i) { return icon_of(exe_module, NULL, 32); }
// --- icones des fichiers (shell32) : la liste d'images « systeme », dessinee avec les icones du bureau ------------------
static const struct Kind { const char *icon, *type, *ext; } kinds[] = {
	{"f-inconnu", "Fichier", ""}, {"f-dossier", "Dossier de fichiers", ""}, {"f-disque", "Disque local", ""}, {"ordinateur", "Dossier système", ""},
	{"appli", "Application", " exe com msi lnk "}, {"f-texte", "Document texte", " txt log ini cfg md nfo "}, {"f-image", "Image", " png jpg jpeg gif bmp ico svg webp tif "},
	{"f-video", "Vidéo", " mp4 mkv avi mov webm wmv "}, {"f-son", "Audio", " mp3 wav flac ogg m4a opus wma "}, {"f-archive", "Archive", " 7z zip rar tar gz xz bz2 zst cab iso "},
	{"f-pdf", "Document PDF", " pdf "}, {"f-word", "Document Word", " doc docx odt rtf "}, {"f-excel", "Feuille de calcul", " xls xlsx ods csv "}, {"f-ppt", "Présentation", " ppt pptx odp "},
	{"f-code", "Fichier de code", " c h cpp py js sh bat cmd ps1 json xml yml yaml toml dll sys inf reg nsi iss "}, {"f-web", "Page web", " htm html url "},
};
enum { K_FILE, K_FOLDER, K_DRIVE, K_COMPUTER, K_COUNT = sizeof kinds / sizeof *kinds };
// Une icone en ARGB multiplie : dessinee sur noir puis sur blanc pour retrouver l'opacite.
typedef bool (*Drawer)(const void *what, int big);
static uint32_t *render(Drawer draw, const void *what, int size) {
	int big = size <= 20 ? size * 2 : size;
	uint32_t *a = calloc((size_t)big * big, 4), *b = malloc((size_t)big * big * 4), *out = calloc((size_t)size * size, 4);
	memset(b, 0xff, (size_t)big * big * 4);
	gfx_target(a, big, big);
	bool ok = draw(what, big);
	gfx_target(b, big, big);
	draw(what, big);
	int f = big / size;
	for (int y = 0; ok && y < size; y++) for (int x = 0; x < size; x++) {
		unsigned r = 0, g = 0, bl = 0, al = 0;
		for (int v = 0; v < f; v++) for (int u = 0; u < f; u++) {
			uint32_t k = a[(y * f + v) * big + x * f + u], w = b[(y * f + v) * big + x * f + u];
			al += 255 - iclamp((int)(w >> 8 & 255) - (int)(k >> 8 & 255), 0, 255);
			r += k >> 16 & 255; g += k >> 8 & 255; bl += k & 255;
		}
		int n = f * f;
		out[y * size + x] = (al / n) << 24 | (r / n) << 16 | (g / n) << 8 | bl / n;
	}
	free(a); free(b);
	return out;
}
static bool draw_desk(const void *name, int big) { return picture(name, big / 2, big / 2, big); }
static uint32_t *desk_icon(const char *name, int size) { return render(draw_desk, name, size); }
// Images de barre d'outils fournies par Windows (IDB_STD, IDB_VIEW, IDB_HIST) : traits gris sur une grille de 16.
// Chaque lettre ouvre un trait : L x1 y1 x2 y2, R x y largeur hauteur ; coordonnees en base 17 (0-9a-g).
static const char *const std_art[] = { // couper copier coller annuler retablir supprimer nouveau ouvrir enregistrer apercu proprietes aide chercher remplacer imprimer
	"L42aa Lc26a R2a44 Ra a44", "R2259 R5759", "R3399 R5226 R7777", "L3577 L353 3 L3579 L77cc", "Ld599 Ld5d9 Ld595", "L44cc Lc44c", "R3297 L7277", "R2598 L2457 L4ddd",
	"R22cc R5266 R4986", "R3288 R9944 Lbbee", "R33aa L66aa L69a9", "R22cc L6697 L977a Lacac", "R3377 L99dd", "R2255 R9955 L9599", "R4286 R2acc R5a66"};
static const char *const view_art[] = { // grandes, petites, liste, details, tris (4), dossier parent, lecteur reseau (2), nouveau dossier
	"R2255 R9255 R2955 R9955", "R2333 L74e4 R2a33 L7be b", "R2333 R2a33 L74e4 L7bdb", "L2424 L5 4e4 L2828 L58e8 L2c2c L5cec", "L42 4d L24 42 L42 64 L92d2 L97c7 L9cac", "L424d L2b4d L4d6b L92a2 L97c7 L9ce c", "L424d L2b4d L4d6b R9266 R99 66", "L424d L2b4d L4d6b R9255 L9ede",
	"L8389 L8 35 6 L83b6 L89 8d L8ded", "R22cc", "L33dd", "R2598 L2457 Lc1c7 L9 4f4"};
static const char *const hist_art[] = {"L38d8 L3874 L387c", "Ld838 Ld894 Ld89c", "L8269 L6929 L295b L5b4e L4e8c L8cce Lceb b Lbbe9 Lead9 La982", "L8269 L6929 L295b L5b4e L4e8c Lc9cf L9 cfc", "R2255 L4747 L7747 R9688 "};
static int digit(char c) { return c >= 'a' ? c - 'a' + 10 : c - '0'; }
static bool draw_art(const void *art, int big) {
	float k = big / 16.0f, t = big / 16.0f * 1.3f;
	for (const char *s = art; *s;) {
		char op = *s++;
		if (op != 'L' && op != 'R') continue;
		int v[4], n = 0;
		for (; n < 4 && *s; s++) if (*s != ' ') v[n++] = digit(*s);
		if (n < 4) break;
		if (op == 'L') line(v[0] * k, v[1] * k, v[2] * k, v[3] * k, t, C_ACCENT);
		else {
			float x = v[0] * k, y = v[1] * k, x2 = x + v[2] * k, y2 = y + v[3] * k;
			line(x, y, x2, y, t, C_ACCENT); line(x2, y, x2, y2, t, C_ACCENT); line(x2, y2, x, y2, t, C_ACCENT); line(x, y2, x, y, t, C_ACCENT);
		}
	}
	return true;
}
int std_images_add(void *list, uintptr_t id, int size) {
	const char *const *art = id >= 8 ? hist_art : id >= 4 ? view_art : std_art;
	int n = id >= 8 ? 5 : id >= 4 ? 12 : 15, first = -1;
	for (int i = 0; i < n; i++) {
		Gdi g = {.type = O_BITMAP, .w = size, .h = size, .px = render(draw_art, art[i], size)};
		int at = w_ImageList_ReplaceIcon(list, -1, &g);
		if (!i) first = at;
		free(g.px);
	}
	return first;
}
void *system_images(bool small) {
	static void *lists[2];
	if (lists[small]) return lists[small];
	int size = small ? 16 : 32;
	void *l = w_ImageList_Create(size, size, 0x21, K_COUNT, 0);
	for (int i = 0; i < K_COUNT; i++) {
		Gdi g = {.type = O_BITMAP, .w = size, .h = size, .px = desk_icon(kinds[i].icon, size)};
		w_ImageList_ReplaceIcon(l, -1, &g);
		free(g.px);
	}
	return lists[small] = l;
}
static int kind_of(const char *path, bool dir) {
	size_t n = strlen(path);
	if (n <= 3 && n >= 2 && path[1] == ':') return K_DRIVE;
	if (dir) return K_FOLDER;
	const char *dot = strrchr(path, '.');
	if (!dot || strlen(dot) > 8 || strchr(dot, '\\')) return K_FILE;
	char e[16];
	snprintf(e, sizeof e, " %s ", dot + 1);
	for (char *p = e; *p; p++) if (*p >= 'A' && *p <= 'Z') *p += 32;
	for (int i = K_COMPUTER + 1; i < K_COUNT; i++) if (strstr(kinds[i].ext, e)) return i;
	return K_FILE;
}
typedef struct { Gdi *icon; int index; DWORD attr; wchar16 name[260], type[80]; } FileInfoW;
typedef struct { Gdi *icon; int index; DWORD attr; char name[260], type[80]; } FileInfoA;
static uintptr_t file_info(const void *path, DWORD attr, void *info, unsigned n, unsigned f, bool wide) {
	char *p = f & 8 ? u8dup(path) : from_wide_arg(path, wide); // 8 : PIDL, ici un chemin
	if (!(f & 0x10)) {
		char lin[4096];
		win2lin(p, lin, sizeof lin);
		struct stat st;
		if (!stat(lin, &st)) attr = S_ISDIR(st.st_mode) ? 0x10 : 0x80;
		else if (strlen(p) > 3) { free(p); return 0; }
	}
	int k = !*p ? K_COMPUTER : kind_of(p, attr & 0x10);
	Gdi *icon = NULL;
	if (f & 0x100) {
		int size = f & 1 ? 16 : 32;
		icon = calloc(1, sizeof *icon);
		*icon = (Gdi){.type = O_BITMAP, .w = size, .h = size, .px = desk_icon(kinds[k].icon, size)};
	}
	const char *base = strrchr(p, '\\');
	base = base && base[1] ? base + 1 : p;
	char type[80];
	const char *dot = strrchr(base, '.');
	if (k == K_FILE && dot && dot[1]) { char e[16]; snprintf(e, sizeof e, "%s", dot + 1); for (char *c = e; *c; c++) if (*c >= 'a' && *c <= 'z') *c -= 32; snprintf(type, sizeof type, "Fichier %s", e); }
	else snprintf(type, sizeof type, "%s", kinds[k].type);
	if (info && n >= (wide ? sizeof(FileInfoW) : sizeof(FileInfoA))) {
		FileInfoW *w = info;
		FileInfoA *a = info;
		if (f & 0x100) w->icon = icon;
		if (f & 0x4100) w->index = k;
		if (f & 0x800) w->attr = attr & 0x10 ? 0x20000000 : 0;
		if (f & 0x200) { if (wide) to_buffer(base, w->name, 260, true); else to_buffer(base, a->name, 260, false); }
		if (f & 0x400) { if (wide) to_buffer(type, w->type, 80, true); else to_buffer(type, a->type, 80, false); }
	}
	free(p);
	return f & 0x4000 ? (uintptr_t)system_images(f & 1) : 1;
}
W(uintptr_t, SHGetFileInfoW, const wchar16 *p, DWORD a, void *info, unsigned n, unsigned f) { return file_info(p, a, info, n, f, true); }
W(uintptr_t, SHGetFileInfoA, const char *p, DWORD a, void *info, unsigned n, unsigned f) { return file_info(p, a, info, n, f, false); }
W(BOOL, Shell_GetImageLists, void **large, void **small) { if (large) *large = system_images(false); if (small) *small = system_images(true); return 1; }
W(long, SHGetImageList, int which, const void *iid, void **out) { *out = system_images(which == 1 || which == 3); return 0; }
EXPORT("shell32#727", w_SHGetImageList)
// Icones d'un fichier : celles de ses ressources quand c'est le programme lui-meme, sinon celle de son type.
static unsigned extract_icons(const void *file, int index, Gdi **large, Gdi **small, unsigned n, bool wide) {
	if (index == -1 && !large && !small) return 1;
	if (!n) return 0;
	char *p = from_wide_arg(file, wide);
	bool own = !strcasecmp(p, exe_winpath);
	for (int s = 0; s < 2; s++) {
		Gdi **out = s ? small : large;
		if (!out) continue;
		int size = s ? 16 : 32;
		*out = NULL;
		if (own) *out = icon_of(exe_module, NULL, size);
		else { *out = calloc(1, sizeof **out); **out = (Gdi){.type = O_BITMAP, .w = size, .h = size, .px = desk_icon(kinds[kind_of(p, false)].icon, size)}; }
	}
	free(p);
	return 1;
}
W(unsigned, ExtractIconExW, const wchar16 *f, int i, Gdi **l, Gdi **s, unsigned n) { return extract_icons(f, i, l, s, n, true); }
W(unsigned, ExtractIconExA, const char *f, int i, Gdi **l, Gdi **s, unsigned n) { return extract_icons(f, i, l, s, n, false); }
W(uintptr_t, SHAppBarMessage, DWORD m, void *d) { return 0; }
W(void, SHChangeNotify, long e, unsigned f, const void *a, const void *b) {}
W(void, SHAddToRecentDocs, unsigned f, const void *p) {}
W(int, ShellAboutW, HWND h, const wchar16 *app, const wchar16 *other, Gdi *icon) {
	char *a = u8dup(app), *o = other ? u8dup(other) : NULL, t[1024];
	snprintf(t, sizeof t, "%s\n%s", a ? a : "", o ? o : "");
	wchar16 *wt = u16dup(t);
	w_MessageBoxW((HANDLE)h, wt, u"À propos", 0);
	free(a); free(o); free(wt);
	return 1;
}
W(int, ShellAboutA, HWND h, const char *app, const char *other, Gdi *icon) { wchar16 *a = u16dup(app), *o = other ? u16dup(other) : NULL; w_ShellAboutW(h, a, o, icon); free(a); free(o); return 1; }
WINAPI BOOL w_SHGetSpecialFolderPathW(HANDLE w, wchar16 *out, int c, BOOL create);
// Un PIDL est ici le chemin du dossier lui-meme (seuls les dossiers connus en fabriquent).
W(void *, SHCloneSpecialIDList, HANDLE w, int c, BOOL create) {
	wchar16 *p = heap_alloc(520, true);
	w_SHGetSpecialFolderPathW(w, p, c, create);
	return p;
}
W(long, SHGetSpecialFolderLocation, HANDLE w, int c, void **id) { *id = w_SHCloneSpecialIDList(w, c, 0); return 0; }
W(BOOL, SHGetPathFromIDListW, const void *id, wchar16 *p) {
	if (!id) return 0;
	memcpy(p, id, (wlen(id) + 1) * 2);
	return 1;
}
ALIAS_AS("shell32#89", w_SHCloneSpecialIDList)

// --- apparence : accepte sans effet -----------------------------------------------------------------------------------------
W(long, SetWindowTheme, HWND h, const wchar16 *a, const wchar16 *b) { return 0; }
W(BOOL, IsAppThemed, void) { return 0; }
W(BOOL, IsThemeActive, void) { return 0; }
W(void *, OpenThemeData, HWND h, const wchar16 *c) { return NULL; }
W(long, CloseThemeData, void *t) { return 0; }
W(long, EnableThemeDialogTexture, HWND h, DWORD f) { return 0; }
W(long, BufferedPaintInit, void) { return 0; }
W(long, BufferedPaintUnInit, void) { return 0; }
W(long, DwmSetWindowAttribute, HWND h, DWORD a, const void *p, DWORD n) { return 0; }
W(long, DwmGetWindowAttribute, HWND h, DWORD a, void *p, DWORD n) { return 0x80004005; }
W(long, DwmExtendFrameIntoClientArea, HWND h, const void *m) { return 0; }
W(long, DwmIsCompositionEnabled, BOOL *on) { *on = 0; return 0; }
W(void *, ImmGetContext, HWND h) { return NULL; }
W(BOOL, ImmReleaseContext, HWND h, void *c) { return 1; }
W(void *, ImmAssociateContext, HWND h, void *c) { return NULL; }
W(BOOL, ImmAssociateContextEx, HWND h, void *c, DWORD f) { return 1; }
W(BOOL, ImmDisableIME, DWORD t) { return 1; }

// --- ressources brutes (kernel32) ------------------------------------------------------------------------------
typedef struct { const uint8_t *data; uint32_t size; } Res;
static Res *find_resource(void *inst, const void *name, const void *type) {
	const Module *m = module_at(inst);
	uint32_t size;
	const uint8_t *d = res_find(m ? m : exe_module, type, name, &size);
	if (!d) { SETERR(1814); return NULL; }
	static Res pool[1024];
	static int n;
	for (int i = 0; i < n; i++) if (pool[i].data == d) return &pool[i];
	if (n == 1024) return NULL;
	pool[n] = (Res){d, size};
	return &pool[n++];
}
static const void *res_name(const char *n, wchar16 **k) { *k = (uintptr_t)n >= 0x10000 ? u16dup(n) : NULL; return *k ? (const void *)*k : (const void *)n; }
W(Res *, FindResourceW, void *inst, const wchar16 *name, const wchar16 *type) { return find_resource(inst, name, type); }
W(Res *, FindResourceExW, void *inst, const wchar16 *type, const wchar16 *name, uint16_t lang) { return find_resource(inst, name, type); }
W(Res *, FindResourceA, void *inst, const char *name, const char *type) { wchar16 *a, *b; Res *r = find_resource(inst, res_name(name, &a), res_name(type, &b)); free(a); free(b); return r; }
W(Res *, FindResourceExA, void *inst, const char *type, const char *name, uint16_t lang) { return w_FindResourceA(inst, name, type); }
W(const void *, LoadResource, void *inst, const Res *r) { return r ? r->data : NULL; }
W(const void *, LockResource, const void *p) { return p; }
W(DWORD, SizeofResource, void *inst, const Res *r) { return r ? r->size : 0; }
W(BOOL, FreeResource, const void *p) { return 0; }

// Ce qui suit le nom du programme dans une ligne de commande (une chaine vide s'il n'y a rien).
W(char *, PathGetArgsA, const char *p) { for (bool q = false; p && *p; p++) { if (*p == '"') q = !q; else if (*p == ' ' && !q) return (char *)p + 1; } return (char *)p; }
W(wchar16 *, PathGetArgsW, const wchar16 *p) { for (bool q = false; p && *p; p++) { if (*p == '"') q = !q; else if (*p == ' ' && !q) return (wchar16 *)p + 1; } return (wchar16 *)p; }
W(BOOL, PathUnquoteSpacesA, char *p) { size_t n = strlen(p); if (n < 2 || *p != '"' || p[n - 1] != '"') return 0; memmove(p, p + 1, n - 2); p[n - 2] = 0; return 1; }
W(BOOL, PathUnquoteSpacesW, wchar16 *p) { int n = wlen(p); if (n < 2 || *p != '"' || p[n - 1] != '"') return 0; memmove(p, p + 1, (n - 2) * 2); p[n - 2] = 0; return 1; }
W(long, RegisterDragDrop, HWND h, void *t) { return 0; }
W(long, RevokeDragDrop, HWND h) { return 0; }
// Glisser vers un autre programme : pas encore ; on dit que l'utilisateur a abandonne.
W(long, DoDragDrop, void *data, void *source, DWORD ok, DWORD *effect) { if (effect) *effect = 0; return 0x40101; } // DRAGDROP_S_CANCEL
W(void, ReleaseStgMedium, void *m) {
	struct { DWORD tymed; void *data; void **release; } *s = m;
	if (!s) return;
	if (s->release) ((unsigned (WINAPI *)(void *))(*(void ***)s->release)[2])(s->release);
	else if (s->tymed == 1 && s->data) heap_free(s->data);
	else if ((s->tymed == 4 || s->tymed == 8) && s->data) ((unsigned (WINAPI *)(void *))(*(void ***)s->data)[2])(s->data);
	s->tymed = 0;
}

// --- saisie asiatique : absente -----------------------------------------------------------------------------------
W(long, ImmGetCompositionStringW, void *c, DWORD i, void *b, DWORD n) { return 0; }
W(long, ImmGetCompositionStringA, void *c, DWORD i, void *b, DWORD n) { return 0; }
W(BOOL, ImmSetCompositionFontA, void *c, void *f) { return 0; }
W(BOOL, ImmSetCompositionFontW, void *c, void *f) { return 0; }
W(BOOL, ImmSetCompositionWindow, void *c, void *f) { return 0; }

// attendue par le moteur de dessin du bureau (gfx.c)
double now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec + t.tv_nsec / 1e9; }

// Barres de defilement "plates" (Delphi) : jamais activees, on renvoie vers les barres ordinaires.
W(BOOL, InitializeFlatSB, HWND h) { (void)h; return 0; }
W(long, UninitializeFlatSB, HWND h) { (void)h; return 0; }
W(BOOL, FlatSB_SetScrollProp, HWND h, unsigned what, intptr_t v, BOOL redraw) { (void)h; (void)what; (void)v; (void)redraw; return 0; }
W(BOOL, FlatSB_GetScrollProp, HWND h, int what, int *v) { (void)h; (void)what; (void)v; return 0; }
W(int, FlatSB_SetScrollInfo, HWND h, int bar, const ScrollInfo *i, BOOL r) { return w_SetScrollInfo(h, bar, i, r); }
W(BOOL, FlatSB_GetScrollInfo, HWND h, int bar, ScrollInfo *i) { return w_GetScrollInfo(h, bar, i); }
W(int, FlatSB_SetScrollPos, HWND h, int bar, int pos, BOOL r) { return w_SetScrollPos(h, bar, pos, r); }
W(int, FlatSB_GetScrollPos, HWND h, int bar) { return w_GetScrollPos(h, bar); }

// --- demandes au chargement par les programmes Delphi : ce qui n'existe pas chez nous est refuse proprement -------------------------
W(long, GetProcessDpiAwareness, HANDLE p, int *v) { if (!v) return 0x80070057; *v = 0; return 0; }
W(long, GetScaleFactorForMonitor, void *m, int *v) { if (!v) return 0x80070057; *v = 100; return 0; }
W(BOOL, PhysicalToLogicalPoint, HWND h, Point *p) { return 1; }
W(void *, OpenThemeDataForDpi, HWND h, const wchar16 *c, unsigned dpi) { SETERR(1168); return NULL; }
W(long, DrawThemeTextEx, void *t, DC *d, int part, int state, const wchar16 *s, int n, DWORD flags, WRect *r, const void *o) { return 0x80070006; }
W(void *, BeginBufferedPaint, DC *d, const WRect *r, int format, void *params, DC **out) { if (out) *out = NULL; return NULL; } // le programme dessine alors directement
W(long, EndBufferedPaint, void *b, BOOL update) { return 0x80070057; }
W(long, BufferedPaintSetAlpha, void *b, const WRect *r, uint8_t a) { return 0x80070057; }
W(void *, BeginBufferedAnimation, HWND h, DC *d, const WRect *r, int format, void *params, void *anim, DC **from, DC **to) { if (from) *from = NULL; if (to) *to = NULL; return NULL; }
W(long, EndBufferedAnimation, void *b, BOOL update) { return 0x80070057; }
W(BOOL, BufferedPaintRenderAnimation, HWND h, DC *d) { return 0; }
W(long, BufferedPaintStopAllAnimations, HWND h) { return 0; }
W(BOOL, DwmDefWindowProc, HWND h, unsigned m, WPARAM wp, LPARAM lp, LRESULT *r) { if (r) *r = 0; return 0; }
W(long, DwmGetColorizationColor, uint32_t *c, BOOL *opaque) { if (c) *c = C_ACCENT; if (opaque) *opaque = 1; return 0; }
W(BOOL, GetGestureInfo, void *g, void *info) { SETERR(6); return 0; }
W(BOOL, CloseGestureInfoHandle, void *g) { SETERR(6); return 0; }
W(BOOL, SetGestureConfig, HWND h, DWORD z, unsigned n, void *c, unsigned size) { return 1; }
W(BOOL, ImmGetConversionStatus, void *c, DWORD *a, DWORD *b) { return 0; }
W(BOOL, ImmSetConversionStatus, void *c, DWORD a, DWORD b) { return 0; }
W(BOOL, ImmSetOpenStatus, void *c, BOOL open) { return 0; }
W(BOOL, ImmIsIME, void *layout) { return 0; }
W(BOOL, ProcessIdToSessionId, DWORD pid, DWORD *session) { if (!session) return 0; *session = 1; return 1; }
// Degrade horizontal, vertical ou en triangles (couleur interpolee aux trois sommets).
W(BOOL, GradientFill, DC *d, const void *points, unsigned n, const uint32_t *mesh, unsigned nmesh, unsigned mode) {
	const struct { int x, y; uint16_t c[4]; } *v = points;
	if (!d || !v || !mesh || mode > 2) return 0;
	if (mode == 2) {
		for (unsigned i = 0; i < nmesh; i++) {
			const uint32_t *k = mesh + 3 * i;
			if (k[0] >= n || k[1] >= n || k[2] >= n) return 0;
			int ax = v[k[0]].x, ay = v[k[0]].y, bx = v[k[1]].x - ax, by = v[k[1]].y - ay, cx = v[k[2]].x - ax, cy = v[k[2]].y - ay;
			float det = (float)bx * cy - (float)cx * by;
			int x0 = ax + imin(0, imin(bx, cx)), x1 = ax + imax(0, imax(bx, cx)), y0 = ay + imin(0, imin(by, cy)), y1 = ay + imax(0, imax(by, cy));
			if (!det || x1 - x0 > 4096 || y1 - y0 > 4096) continue;
			for (int y = y0; y < y1; y++) for (int x = x0; x < x1; x++) {
				float px = x + 0.5f - ax, py = y + 0.5f - ay, s = (px * cy - cx * py) / det, t = (bx * py - px * by) / det;
				if (s < 0 || t < 0 || s + t > 1) continue;
				uint32_t c = 0xff;
				for (int j = 0; j < 3; j++) c = c << 8 | (uint32_t)(v[k[0]].c[j] * (1 - s - t) + v[k[1]].c[j] * s + v[k[2]].c[j] * t) >> 8;
				dc_fill(d, x, y, 1, 1, c);
			}
		}
		return 1;
	}
	for (unsigned i = 0; i < nmesh; i++) {
		uint32_t a = mesh[2 * i], b = mesh[2 * i + 1];
		if (a >= n || b >= n) return 0;
		if (mode ? v[a].y > v[b].y : v[a].x > v[b].x) { uint32_t t = a; a = b; b = t; }
		int x0 = imin(v[a].x, v[b].x), x1 = imax(v[a].x, v[b].x), y0 = imin(v[a].y, v[b].y), y1 = imax(v[a].y, v[b].y), len = mode ? y1 - y0 : x1 - x0;
		if (len > 16384) return 0;
		for (int k = 0; k < len; k++) {
			uint32_t c = 0xff;
			for (int j = 0; j < 3; j++) c = c << 8 | (uint32_t)((v[a].c[j] * (int64_t)(len - k) + v[b].c[j] * (int64_t)k) / len >> 8);
			if (mode) dc_fill(d, x0, y0 + k, x1 - x0, 1, c); else dc_fill(d, x0 + k, y0, 1, y1 - y0, c);
		}
	}
	return 1;
}
ALIAS(GdiGradientFill, w_GradientFill)
W(HWND, CreateToolbarEx, HWND parent, DWORD style, unsigned id, int nbmp, void *inst, uintptr_t bmp, const void *buttons, int n, int bw, int bh, int iw, int ih, unsigned size) {
	HWND h = win_create("ToolbarWindow32", "", style | 0x40000000, 0, 0, 0, 0, 0, parent, id);
	if (!h) return 0;
	struct { void *inst; uintptr_t id; } b = {inst, bmp};
	msg_send(h, 0x41e, size, 0, true);
	if (iw || ih) msg_send(h, 0x420, 0, (LPARAM)((iw ? iw : 16) | (uint32_t)(ih ? ih : 15) << 16), true);
	if (bw || bh) msg_send(h, 0x41f, 0, (LPARAM)((bw ? bw : 24) | (uint32_t)(bh ? bh : 22) << 16), true);
	if (nbmp > 0 || bmp) msg_send(h, 0x413, nbmp, (LPARAM)&b, true);
	if (n > 0) msg_send(h, 0x444, n, (LPARAM)buttons, true);
	return h;
}
