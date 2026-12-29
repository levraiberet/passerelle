// user32 : structures internes partagees entre fenetres, controles, menus et dialogues.
#pragma once
#include "fen.h"
#include <stddef.h>

enum { CL_NONE, CL_BUTTON, CL_STATIC, CL_EDIT, CL_LIST, CL_COMBO, CL_SCROLL, CL_DIALOG, CL_STATUS, CL_PROGRESS, CL_TREE, CL_TOOLBAR, CL_LISTVIEW, CL_HEADER, CL_TAB, CL_REBAR, CL_COMBOEX, CL_UPDOWN, CL_TRACKBAR, CL_TOOLTIP, CL_DATE, CL_RICH };
typedef struct Class {
	char name[96];
	WndProc proc;
	bool wide;
	int builtin, cls_extra, wnd_extra;
	uint32_t style;
	void *cursor, *icon, *icon_small, *background, *instance;
	uintptr_t menu; // nom de ressource
	uint16_t atom;
	struct Class *next;
} Class;
typedef struct Menu Menu;
typedef struct MenuItem { char *text; uintptr_t id; uint32_t flags; Menu *sub; uintptr_t data; Gdi *bitmap; void *list; int image, indent; } MenuItem; // list : liste d'images (ComboBoxEx)
struct Menu { MenuItem *it; int n, cap; bool popup; uintptr_t def; int min_w; };
#define Win Fen // "Win" est deja pris par le bureau
typedef struct Win Win;
struct Win {
	HWND h;
	Class *cls;
	WndProc proc;
	bool wide;
	Win *parent, *owner, *child, *next; // enfants en ordre de creation (le dernier est au-dessus)
	uint32_t style, exstyle, tid;
	uintptr_t id;
	int x, y, w, h_;       // dans le client du parent ; fenetre principale : position fictive
	char *text;
	intptr_t userdata;
	void *instance;
	uint8_t *extra;
	int nextra;
	Menu *menu;
	Gdi *font;
	bool invalid, erase, destroying;
	void *ctl;             // etat du controle
	// fenetres de premier niveau
	Surface *surf;
	uint32_t *canvas;
	int cw, ch;
	bool dirty, maximized, need_size;
	HWND focus_save;
};
#define VISIBLE(w) ((w)->style & 0x10000000)
#define DISABLED(w) ((w)->style & 0x08000000)
#define IS_CHILD(w) ((w)->style & 0x40000000)

Win *win_of(HWND h);
Win *top_of(Win *w);
int menu_height(const Win *w);
bool win_shown(const Win *w);            // visible, ancetres compris
void win_abs(const Win *w, int *x, int *y); // origine du client dans la toile
void win_client(const Win *w, int *cw, int *ch);
void invalidate(Win *w, bool erase);
DC *win_dc(Win *w);
LRESULT msg_send(HWND h, unsigned msg, WPARAM wp, LPARAM lp, bool wide);
LRESULT notify_parent(Win *w, int code);  // WM_COMMAND
void post(HWND h, unsigned msg, WPARAM wp, LPARAM lp);
void set_focus(Win *w);
extern Win *focus_win, *capture_win, *active_top;
bool modal_step(bool wait);               // boucle interne (menus, boites) ; faux apres WM_QUIT
void present_all(void);
void caret_overlay(Win *top, uint32_t *px, int w, int h);
void set_timer(HWND h, uintptr_t id, unsigned ms);
void kill_timer(HWND h, uintptr_t id);
int key_state(int vk);
void set_cursor_for(void *cursor);
char *from_wide_arg(const void *s, bool wide); // copie UTF-8 (a liberer)
int to_buffer(const char *utf8, void *out, int cap, bool wide); // renvoie les unites copiees

Class *class_add(const char *name, WndProc proc, bool wide, int builtin);
HWND win_create(const char *cls, const char *title, uint32_t style, uint32_t ex, int x, int y, int cx, int cy, HWND parent, uintptr_t id);
WINAPI LRESULT w_DefWindowProcW(HWND h, unsigned m, WPARAM wp, LPARAM lp);
WINAPI LRESULT w_DefWindowProcA(HWND h, unsigned m, WPARAM wp, LPARAM lp);
WINAPI BOOL w_DestroyWindow(HWND h);
WINAPI BOOL w_ShowWindow(HWND h, int cmd);
WINAPI BOOL w_EnableWindow(HWND h, BOOL on);
WINAPI BOOL w_InvalidateRect(HWND h, const WRect *r, BOOL erase);
WINAPI HWND w_SetFocus(HWND h);
WINAPI HWND w_SetCapture(HWND h);
WINAPI BOOL w_ReleaseCapture(void);
WINAPI BOOL w_MoveWindow(HWND h, int x, int y, int cx, int cy, BOOL repaint);

WINAPI int w_GetMessageW(Msg *m, HWND h, unsigned lo, unsigned hi);
WINAPI BOOL w_TranslateMessage(const Msg *m);
WINAPI LRESULT w_DispatchMessageW(const Msg *m);
WINAPI void w_PostQuitMessage(int code);
WINAPI HWND w_SetActiveWindow(HWND h);
WINAPI HWND w_GetDesktopWindow(void);
WINAPI BOOL w_SetWindowPos(HWND h, HWND after, int x, int y, int cx, int cy, unsigned f);

WINAPI LRESULT w_CallWindowProcW(WndProc p, HWND h, unsigned m, WPARAM wp, LPARAM lp);
WINAPI BOOL w_DeleteObject(Gdi *g);
WINAPI BOOL w_SetRectRgn(Gdi *g, int l, int t, int r, int b);
WINAPI Gdi *w_CreateCompatibleBitmap(DC *d, int w, int h);
WINAPI int w_SetDIBits(DC *d, Gdi *b, unsigned start, unsigned lines, const void *bits, const void *bi, unsigned usage);
WINAPI BOOL w_ImageList_GetIconSize(void *p, int *cx, int *cy);
void w_ImageList_DrawState(void *p, int i, DC *d, int x, int y, bool off);
WINAPI void *w_ImageList_Create(int cx, int cy, unsigned flags, int first, int more);
WINAPI BOOL w_ImageList_Destroy(void *p);
WINAPI int w_ImageList_ReplaceIcon(void *p, int i, Gdi *g);
WINAPI int w_ImageList_AddMasked(void *p, Gdi *g, uint32_t c);
WINAPI Gdi *w_LoadBitmapW(void *inst, const wchar16 *name);
WINAPI BOOL w_ImageList_Draw(void *p, int i, DC *d, int x, int y, unsigned style);
WINAPI BOOL w_AlphaBlend(DC *d, int x, int y, int w, int h, DC *s, int sx, int sy, int cw, int ch, DWORD bf);

// controles.c : briques communes a tous les controles
typedef struct { HWND from; uintptr_t id; int code; } NmHdr;
typedef struct { Rect r; Win *top; } Paint;
typedef struct { bool on; int grab; } ScrollDrag;
void controls_init(void);
void listes_init(void);  // listes.c
void communs_init(void);
void richedit_init(void); // communs.c
int control_font_size(const Win *w);
int font_of(const Win *w);
bool paint_start(Win *w, Paint *p);
void redraw(Win *w);
void frame(Rect r, uint32_t c);
void edge(Win *w, Paint *p, uint32_t color);
void box_paint(int x, int y, int k);
int strip_amp(const char *s, char *o, size_t n);
void text_lines(Rect r, int align, int font, int size, uint32_t color, const char *s, bool wrap, bool vcenter);
void owner_draw(Win *w, unsigned type, int item, uintptr_t data, int state, WRect rc);
void sbar_paint(Rect r, bool vert, int pos, int page, int total, bool hot);
bool sbar_down(Rect r, bool vert, int *pos, int page, int total, Point pt, ScrollDrag *d);
void sbar_move(Rect r, bool vert, int *pos, int page, int total, Point pt, ScrollDrag *d);
bool lv_edit_key(Win *edit, int vk);
bool tree_edit_key(Win *edit, int vk);
WINAPI uintptr_t w_SetTimer(HWND, uintptr_t, unsigned, void *);
WINAPI BOOL w_KillTimer(HWND, uintptr_t);
bool cbx_edit_key(Win *edit, int vk);
void *system_images(bool small);
int std_images_add(void *list, uintptr_t id, int size);                          // icones des fichiers (ui.c)
int bar_tip_at(Win *w, int x, int y);                      // bouton de barre d'outils sous le pointeur, ou -1
void bar_tip_text(Win *w, int item, char *out, int cap);
void tip_move(Win *w, int x, int y, int tx, int ty);       // bulles d'aide (communs.c)
int tip_wait(void);
void tip_tick(void);
void tip_hide(void);
void tip_overlay(Win *top, uint32_t *px, int w, int h);
bool cal_mouse(Win *top, int x, int y, int what);    // calendrier deroule (communs.c)
bool cal_escape(void);
void cal_overlay(Win *top, uint32_t *px, int w, int h);

// menus.c
Menu *menu_load(const Module *m, const void *name);
void menu_draw_bar(Win *top);
bool menu_mouse(Win *top, int x, int y, int what, int button); // vrai : evenement consomme
bool menu_key(int vk, uint32_t cp, int mods);
void menu_overlay(Win *top, uint32_t *px, int w, int h);
bool menu_active(void);
void menu_wheel(int delta);
void menu_close(void);
void menu_destroy(Menu *m);
uint32_t menu_track(Menu *m, Win *owner, int x, int y, uint32_t flags); // x,y : toile
MenuItem *menu_find(Menu *m, uintptr_t item, bool bypos);
