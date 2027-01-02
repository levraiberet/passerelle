// msiexec : la petite fenetre de progression (titre, etape, barre, Annuler) et les questions. Rien n'est cree
// sans bureau Wayland : l'installation continue alors en silence.
#include "wnd.h"

extern WINAPI BOOL w_PeekMessageW(Msg *m, HWND h, unsigned lo, unsigned hi, unsigned f);
extern WINAPI LRESULT w_DispatchMessageW(const Msg *m);
extern WINAPI BOOL w_TranslateMessage(const Msg *m);
extern WINAPI LRESULT w_SendMessageW(HWND h, unsigned m, WPARAM wp, LPARAM lp);
extern WINAPI BOOL w_SetWindowTextW(HWND h, const wchar16 *s);

static HWND win, label, bar;
static bool cancelled, removal;
static int shown = -1;

static bool desktop(void) { return getenv("WAYLAND_DISPLAY") != NULL; }
static void pump(void) {
	Msg m;
	while (w_PeekMessageW(&m, 0, 0, 0, 1)) { w_TranslateMessage(&m); w_DispatchMessageW(&m); }
}
static LRESULT WINAPI proc(HWND h, unsigned m, WPARAM wp, LPARAM lp) {
	if ((m == 0x111 && (wp & 0xffff) == 2) || m == 0x10) { // Annuler ou fermer
		cancelled = true;
		return 0;
	}
	return w_DefWindowProcW(h, m, wp, lp);
}
static void text_of(HWND h, const char *s) {
	wchar16 *w = u16dup(s);
	w_SetWindowTextW(h, w);
	free(w);
}
bool msiui_ask(const char *title, const char *text, bool question) {
	if (!desktop()) return true;
	wchar16 *t = u16dup(title), *x = u16dup(text);
	int r = w_MessageBoxW((HANDLE)win, x, t, question ? 0x21 : 0x30);
	free(t); free(x);
	return r != 2;
}
bool msiui_open(const char *product, bool removing) {
	if (!desktop() || win) return false;
	cancelled = false; removal = removing; shown = -1;
	static bool registered;
	if (!registered) { class_add("BeretMsi", proc, true, 0); registered = true; }
	char title[300];
	snprintf(title, sizeof title, "%s de %.200s", removing ? "Désinstallation" : "Installation", *product ? product : "ce logiciel");
	win = win_create("BeretMsi", title, 0x10c80000, 0, 200, 200, 440, 132, 0, 0);
	if (!win) return false;
	label = win_create("Static", "Préparation", 0x50000000 | 0x4000, 0, 20, 18, 400, 20, win, 100); // SS_ENDELLIPSIS
	bar = win_create("msctls_progress32", "", 0x50000000, 0, 20, 48, 400, 18, win, 101);
	win_create("Button", "Annuler", 0x50010000, 0, 330, 88, 90, 28, win, 2);
	w_SendMessageW(bar, 0x406, 0, 1000);
	pump();
	return true;
}
bool msiui_step(const char *what, int done, int total) {
	if (!win) return true;
	int pos = total > 0 && done >= 0 ? (int)(done * 1000LL / total) : -1;
	if (pos < 0 || pos != shown || done == total) { // pas plus d'un dessin par millieme
		text_of(label, what);
		if (pos >= 0) w_SendMessageW(bar, 0x402, pos, 0);
		shown = pos;
		pump();
	}
	return !cancelled;
}
void msiui_close(void) {
	if (win) w_DestroyWindow(win);
	win = label = bar = 0;
	pump();
}
