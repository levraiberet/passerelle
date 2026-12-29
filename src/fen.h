// Fenetres : structures partagees entre user32 (fenetre.c), gdi32 (gdi.c), les controles et Wayland (ecran.c).
#pragma once
#include "noyau.h"
#include "bureau.h"
#define RECT WRect
typedef struct { int left, top, right, bottom; } WRect;
typedef struct { int x, y; } Point;
typedef uintptr_t HWND;
typedef uintptr_t WPARAM;
typedef intptr_t LPARAM, LRESULT;
typedef LRESULT (WINAPI *WndProc)(HWND, unsigned, WPARAM, LPARAM);
typedef intptr_t (WINAPI *DlgProc)(HWND, unsigned, WPARAM, LPARAM);
typedef struct {
	HWND hwnd;
	uint32_t message;
#ifdef __x86_64__
	uint32_t pad;
#endif
	WPARAM wp; LPARAM lp; uint32_t time; Point pt; } Msg;
_Static_assert(sizeof(Msg) == (sizeof(void *) == 8 ? 48 : 28), "MSG de Windows : GetMessage ecrit chez le programme");

// Palette claire de BeretOS (les programmes Windows ecrivent en noir sur fond clair).
#define C_FACE 0xfff3f3f3
#define C_FIELD 0xffffffff
#define C_TEXT 0xff1a1a1a
#define C_DIM 0xff8a8a8a
#define C_LINE 0xffd4d4d4
#define C_EDGE 0xffb8b8b8
#define C_HOVER 0xffe9e9e9
#define C_PRESS 0xffdcdcdc
#define C_ACCENT 0xff333333
#define C_SELECT 0xffd6d6d6
#define MENU_H 28
#define SCROLL_W 14

// --- gdi.c -------------------------------------------------------------------------------
enum { O_PEN = 1, O_BRUSH, O_FONT, O_BITMAP, O_REGION, O_META };
typedef struct Gdi {
	int type;
	bool stock;
	uint32_t color;     // 0xAARRGGBB
	int style, width;   // plume, brosse
	int font, size;     // police
	bool underline;
	int weight;
	uint32_t *px;       // image
	int w, h;
	uint8_t *bits;      // section DIB : octets vus par le programme
	int bpp, stride;
	bool topdown;
	uint32_t pal[256];
	WRect *rc; int nrc;  // region : rectangles disjoints (formes.c)
	int angle; bool italic;           // police penchee, en dixiemes de degre, sens direct
	uint8_t *meta; uint32_t meta_size; // metafichier (formes.c)
} Gdi;
typedef struct DC {
	uint32_t *px;
	int w, h;           // image cible
	int ox, oy;         // origine
	Rect clip;
	Gdi *pen, *brush, *font, *bmp;
	uint32_t text, bk;
	int bkmode, align, rop, stretch;
	Point pos, worg;    // position du crayon, origine logique
	HWND wnd;
	struct DC *saved;
	bool memory;
	Gdi *rgn;            // decoupe de forme quelconque, en points de l'image ; NULL : clip suffit
	float m[6];          // transformation du monde (eM11 eM12 eM21 eM22 eDx eDy)
	bool xf;             // vrai : m n'est pas l'identite
} DC;
Gdi *rgn_new(void);
Gdi *rgn_rect(int l, int t, int r, int b);
Gdi *rgn_copy(const Gdi *a);
int rgn_combine(Gdi *dst, const Gdi *a, const Gdi *b, int mode);
void rgn_offset(Gdi *g, int x, int y);
bool rgn_has(const Gdi *g, int x, int y);
Point dc_map(const DC *d, int x, int y); // apres la transformation du monde
DC *dc_new(void);
void dc_free(DC *d);
bool wic_create(const void *clsid, const void *iid, void **out, long *r); // images_wic.c
void dc_debut(DC *d); // avant d'ecrire a la main dans d->px
void dc_fin(DC *d);
void dib_pull(Gdi *g); // reprend les points ecrits par le programme dans une section DIB
Gdi *bitmap_dib(const uint8_t *d, uint32_t size, uint32_t at);
void dc_fill(DC *d, int x, int y, int w, int h, uint32_t color);
void dc_text(DC *d, int x, int y, const char *s, int font, int size, uint32_t color); // y : haut de la ligne
Gdi *font_default(void);
int font_height(int size);
uint32_t colorref(uint32_t c);
void gui_fonts(void);
int text_italic(int font, int size, int x, int base, uint32_t color, const char *s);
uint32_t sys_color(int i);

// --- ecran.c (client Wayland) ----------------------------------------------------------------
typedef struct Surface Surface;
bool ecran_open(void);
Surface *ecran_new(HWND owner, const char *title, int w, int h, Surface *parent, bool resizable);
void ecran_destroy(Surface *s);
void ecran_title(Surface *s, const char *title);
uint32_t *ecran_buffer(Surface *s, int w, int h); // NULL : pas d'image libre pour l'instant
void ecran_commit(Surface *s);
void ecran_minimize(Surface *s);
void ecran_maximize(Surface *s, bool on);
void ecran_wait(int ms); // traite les evenements ; -1 : jusqu'au prochain
void ecran_wake(void);
void ecran_cursor(int shape);
void ecran_copy(const char *utf8);
char *ecran_paste(void); // a liberer

// rappels vers fenetre.c
enum { EV_MOVE, EV_DOWN, EV_UP, EV_LEAVE };
void ev_mouse(HWND top, int x, int y, int what, int button);
void ev_wheel(HWND top, int x, int y, int delta, bool horizontal);
void ev_key(int code, bool down, uint32_t sym, uint32_t cp, bool repeat);
void ev_focus(HWND top, bool in);
void ev_close(HWND top);
void ev_size(HWND top, int w, int h);
extern int key_mods; // 1 maj, 2 ctrl, 4 alt
void wnd_damage(HWND h); // gdi.c a dessine dans cette fenetre
