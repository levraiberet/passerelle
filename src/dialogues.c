// Boites de dialogue : modeles des ressources, messages, ouverture et enregistrement de fichier.
#include "wnd.h"
#include <dirent.h>
#include <fnmatch.h>

typedef struct { bool ended; intptr_t result; uintptr_t defid; HWND focus; void *sheet; } DlgState; // sheet : feuille de proprietes, ou choix de fichier
static DlgState *dlg_of(Win *w) { // l'etat vit tant que la fenetre
	if (!w->ctl) { w->ctl = calloc(1, sizeof(DlgState)); ((DlgState *)w->ctl)->defid = 0; }
	return w->ctl;
}
static DlgProc dlg_proc(const Win *w) { DlgProc p = NULL; if (w->nextra >= (int)(2 * sizeof p)) memcpy(&p, w->extra + sizeof p, sizeof p); return p; }

WINAPI LRESULT w_DefDlgProcA(HWND h, unsigned m, WPARAM wp, LPARAM lp);
static LRESULT def_window(HWND h, unsigned m, WPARAM wp, LPARAM lp, bool wide) { return wide ? w_DefWindowProcW(h, m, wp, lp) : w_DefWindowProcA(h, m, wp, lp); }
static LRESULT def_dlg(HWND h, unsigned m, WPARAM wp, LPARAM lp, bool wide) {
	Win *w = win_of(h);
	if (!w) return 0;
	DlgProc p = dlg_proc(w);
	if (w->nextra >= (int)sizeof(LRESULT)) memset(w->extra, 0, sizeof(LRESULT));
	intptr_t r = p ? p(h, m, wp, lp) : 0;
	if (!(w = win_of(h))) return 0;
	if ((m >= 0x132 && m <= 0x138) || m == 0x110 || m == 0x39) return r ? r : def_window(h, m, wp, lp, wide);
	if (r) { LRESULT v = 0; if (w->nextra >= (int)sizeof v) memcpy(&v, w->extra, sizeof v); return v; }
	switch (m) {
	case 0x14: { // le fond est celui que le programme donne (WM_CTLCOLORDLG), sinon gris
		Gdi *b = p ? (Gdi *)p(h, 0x136, wp, (LPARAM)h) : NULL;
		if (!(w = win_of(h))) return 1;
		uint32_t c = C_FACE;
		if ((uintptr_t)b > 31 && b->type == O_BRUSH && !b->style) c = b->color;
		int cw, ch;
		win_client(w, &cw, &ch);
		dc_fill((DC *)wp, 0, 0, cw, ch, c);
		return 1;
	}
	case 0x10: { Win *c = w->child; while (c && c->id != 2) c = c->next; if (c && !DISABLED(c)) post(h, 0x111, 2, c->h); else post(h, 0x111, 2, 0); return 0; }
	case 0x400: { DlgState *d = dlg_of(w); return d->defid ? (LRESULT)(d->defid | 0x534bu << 16) : 0; }
	case 0x401: dlg_of(w)->defid = wp; return 1;
	case 6: if (!(wp & 0xffff)) { if (focus_win && top_of(focus_win) == w) dlg_of(w)->focus = focus_win->h; } else { Win *f = win_of(dlg_of(w)->focus); if (f) set_focus(f); } return 0;
	case 0x82: break;
	}
	return def_window(h, m, wp, lp, wide);
}
W(LRESULT, DefDlgProcW, HWND h, unsigned m, WPARAM wp, LPARAM lp) { return def_dlg(h, m, wp, lp, true); }
W(LRESULT, DefDlgProcA, HWND h, unsigned m, WPARAM wp, LPARAM lp) { return def_dlg(h, m, wp, lp, false); }
static void dialog_class(void) {
	static bool done;
	if (done) return;
	done = true;
	Class *c = class_add("#32770", w_DefDlgProcW, true, CL_DIALOG);
	c->wnd_extra = sizeof(void *) == 8 ? 48 : 30; // DLGWINDOWEXTRA
	c->cursor = (void *)32512;
}

// --- modele --------------------------------------------------------------------------------------------
typedef struct { const uint8_t *d; uint32_t size, off; bool bad; } Rd;
static uint16_t rd16(Rd *r) { if (r->off + 2 > r->size) { r->bad = true; return 0; } uint16_t v = r->d[r->off] | r->d[r->off + 1] << 8; r->off += 2; return v; }
static uint32_t rd32(Rd *r) { uint32_t a = rd16(r); return a | (uint32_t)rd16(r) << 16; }
static void align4(Rd *r) { r->off = (r->off + 3) & ~3u; }
// chaine ou numero (0xffff n) ; ord = -1 si c'est une chaine
static char *rd_name(Rd *r, int *ord) {
	uint16_t first = rd16(r);
	*ord = -1;
	if (first == 0xffff) { *ord = rd16(r); return strdup(""); }
	wchar16 w[512];
	int n = 0;
	for (uint16_t c = first; c && !r->bad; c = rd16(r)) if (n < 511) w[n++] = c;
	w[n] = 0;
	char *s = u8dup(w);
	return s ? s : strdup("");
}
#define DUX(x) ((x) * 7 / 4)
#define DUY(y) ((y) * 14 / 8)
static bool as_page; // la boite construite est une page d'une feuille a onglets : sans titre ni cadre, fille
static HWND build(const uint8_t *tpl, uint32_t size, HWND parent, DlgProc proc, LPARAM param, bool wide) {
	dialog_class();
	Rd r = {tpl, size, 0, false};
	bool ex = size > 4 && tpl[0] == 1 && !tpl[1] && tpl[2] == 0xff && tpl[3] == 0xff;
	uint32_t style, exstyle;
	if (ex) { r.off = 4; rd32(&r); exstyle = rd32(&r); style = rd32(&r); }
	else { style = rd32(&r); exstyle = rd32(&r); }
	int n = rd16(&r), x = (int16_t)rd16(&r), y = (int16_t)rd16(&r), cx = (int16_t)rd16(&r), cy = (int16_t)rd16(&r);
	int ord, cls_ord;
	char *menu = rd_name(&r, &ord), *cls = rd_name(&r, &cls_ord), *title = rd_name(&r, &ord);
	free(menu);
	if (style & 0x40) { rd16(&r); if (ex) { rd16(&r); rd16(&r); } free(rd_name(&r, &ord)); }
	uint32_t visible = style & 0x10000000;
	if (as_page) { style = (style & ~0x90cf0000u) | 0x40000000; exstyle = (exstyle & ~0x201u) | 0x10000; visible = 0; as_page = false; }
	HWND h = 0;
	if (!r.bad) h = win_create(*cls ? cls : "#32770", title, style & ~0x10000000u, exstyle, x > 0 ? DUX(x) : 100, y > 0 ? DUY(y) : 80, DUX(cx), DUY(cy), parent, 0);
	free(cls); free(title);
	Win *w = win_of(h);
	if (!w) return 0;
	if (w->nextra >= (int)(2 * sizeof proc)) memcpy(w->extra + sizeof proc, &proc, sizeof proc);
	if (w->cls->builtin == CL_DIALOG && !wide) w->wide = false, w->proc = w_DefDlgProcA; // boite "ANSI"
	for (int i = 0; i < n && !r.bad; i++) {
		align4(&r);
		uint32_t st, xs, id;
		if (ex) { rd32(&r); xs = rd32(&r); st = rd32(&r); } else { st = rd32(&r); xs = rd32(&r); }
		int ix = (int16_t)rd16(&r), iy = (int16_t)rd16(&r), iw = (int16_t)rd16(&r), ih = (int16_t)rd16(&r);
		id = ex ? rd32(&r) : rd16(&r);
		if (!ex && id == 0xffff) id = ~0u;
		int co, to;
		char *cc = rd_name(&r, &co), *tt = rd_name(&r, &to);
		int extra = rd16(&r);
		r.off += extra;
		static const char *const std[] = {"button", "edit", "static", "listbox", "scrollbar", "combobox"};
		if (co >= 0x80 && co <= 0x85) { free(cc); cc = strdup(std[co - 0x80]); }
		if (r.bad) { free(cc); free(tt); break; }
		int ph = DUY(ih);
		if (!strcasecmp(cc, "combobox")) ph = 26;
		else if (!strcasecmp(cc, "edit") && !(st & 4)) ph = imax(ph, 24);
		HWND c = win_create(cc, tt, st | 0x40000000, xs, DUX(ix), DUY(iy), DUX(iw), ph, h, id);
		if (!c) { // controle inconnu : une case grise qui garde sa place et son identifiant
			fprintf(stderr, "passerelle : controle de dialogue non pris en charge : %s\n", cc);
			c = win_create("static", "", 0x50000007, 0, DUX(ix), DUY(iy), DUX(iw), ph, h, id);
		}
		if (co == 0x82 && to >= 0 && (st & 0x1f) == 3) { // icone
			Win *cw = win_of(c);
			int pw_, ph_;
			uint32_t *px = res_icon(exe_module, (void *)(uintptr_t)to, 32, &pw_, &ph_);
			if (px && cw) { Gdi *g = calloc(1, sizeof *g); g->type = O_BITMAP; g->w = pw_; g->h = ph_; g->px = px; msg_send(c, 0x170, (WPARAM)g, 0, true); }
		}
		free(cc); free(tt);
	}
	if (!(w = win_of(h))) return 0;
	Win *first = NULL;
	for (Win *c = w->child; c && !first; c = c->next) if (c->style & 0x10000 && VISIBLE(c) && !DISABLED(c)) first = c;
	for (Win *c = w->child; c; c = c->next) if (c->cls->builtin == CL_BUTTON && (c->style & 15) == 1) dlg_of(w)->defid = c->id;
	LRESULT ok = msg_send(h, 0x110, first ? first->h : 0, param, true);
	if (!(w = win_of(h))) return 0;
	if (ok && first && win_of(first->h) == first && (!focus_win || top_of(focus_win) != w)) dlg_of(w)->focus = first->h;
	if (visible) w_ShowWindow(h, 5);
	return h;
}
static bool wants_all(Win *w, const Msg *m) { return msg_send(w->h, 0x87, m->wp, (LPARAM)m, true) & 4; }
static void tab_stops(Win *w, Win *from, Win **list, int *n, int *at, int depth) {
	for (Win *c = w->child; c && *n < 512; c = c->next) {
		if (c->exstyle & 0x10000 && c->child && depth < 4) { if (VISIBLE(c) && !DISABLED(c)) tab_stops(c, from, list, n, at, depth + 1); continue; }
		if (c == from) *at = *n;
		if (c == from || (c->style & 0x10000 && VISIBLE(c) && !DISABLED(c))) list[(*n)++] = c;
	}
}
static Win *next_tab(Win *dlg, Win *from, bool back) {
	Win *list[512];
	int n = 0, at = -1;
	tab_stops(dlg, from, list, &n, &at, 0);
	if (!n) return NULL;
	return list[at < 0 ? (back ? n - 1 : 0) : (at + (back ? n - 1 : 1)) % n];
}
static void click(Win *b) { msg_send(b->h, 0xf5, 0, 0, true); }
static BOOL dialog_message(HWND h, Msg *m) {
	Win *d = win_of(h), *t = win_of(m->hwnd);
	if (!d || !t) return 0;
	Win *p = t;
	while (p && p != d) p = p->parent;
	if (!p) return 0;
	Win *f = focus_win && focus_win->parent ? focus_win : NULL;
	if (m->message == 0x100 && !wants_all(t, m)) {
		if (m->wp == 9) {
			Win *n = next_tab(d, f, key_state(0x10));
			if (n) { set_focus(n); if (n->cls->builtin == CL_EDIT) msg_send(n->h, 0xb1, 0, -1, true); }
			return 1;
		}
		if (m->wp == 13) {
			if (f && f->cls->builtin == CL_BUTTON && ((f->style & 15) <= 1 || (f->style & 15) == 0xb)) { click(f); return 1; }
			uintptr_t id = dlg_of(d)->defid ? dlg_of(d)->defid : 1;
			Win *b = d->child;
			while (b && b->id != id) b = b->next;
			if (!b || !DISABLED(b)) msg_send(h, 0x111, id, b ? b->h : 0, true);
			return 1;
		}
		if (m->wp == 27) { msg_send(h, 0x111, 2, 0, true); return 1; }
		if (f && f->cls->builtin == CL_BUTTON && m->wp >= 0x25 && m->wp <= 0x28) {
			Win *n = m->wp >= 0x27 ? f->next : d->child;
			if (m->wp < 0x27) { while (n && n->next != f) n = n->next; }
			if (n && n->cls->builtin == CL_BUTTON) { set_focus(n); if ((n->style & 15) == 9) click(n); }
			return 1;
		}
	}
	if (m->message == 0x106 && m->wp > 32) { // Alt+lettre : le controle qui souligne cette lettre
		for (Win *c = d->child; c; c = c->next) {
			const char *a = c->text ? strchr(c->text, '&') : NULL;
			if (a && a[1] && (a[1] | 32) == (char)(m->wp | 32) && !DISABLED(c)) {
				if (c->cls->builtin == CL_BUTTON) { set_focus(c); click(c); }
				else if (c->cls->builtin == CL_STATIC && c->next) set_focus(c->next);
				return 1;
			}
		}
	}
	w_TranslateMessage(m);
	w_DispatchMessageW(m);
	return 1;
}
W(BOOL, IsDialogMessageW, HWND h, Msg *m) { return dialog_message(h, m); }
W(BOOL, IsDialogMessageA, HWND h, Msg *m) { return dialog_message(h, m); }
ALIAS(IsDialogMessage, w_IsDialogMessageA)
static intptr_t run_modal(HWND h, HWND parent) {
	Win *w = win_of(h);
	if (!w) return -1;
	Win *o = w->owner;
	HWND oh = o ? o->h : 0;
	bool was = oh ? w_EnableWindow(oh, 0) : false;
	if (!VISIBLE(w)) w_ShowWindow(h, 5);
	if ((w = win_of(h))) {
		Win *f = win_of(dlg_of(w)->focus);
		if (f) set_focus(f); else if (!focus_win || top_of(focus_win) != w) set_focus(w);
	}
	Msg m;
	intptr_t r = 0;
	while ((w = win_of(h)) && !dlg_of(w)->ended) {
		if (!gui_on) { fprintf(stderr, "passerelle : boite de dialogue sans bureau, fermee.\n"); break; }
		if (!w_GetMessageW(&m, 0, 0, 0)) { w_PostQuitMessage(m.wp); break; }
		if (!dialog_message(h, &m)) { w_TranslateMessage(&m); w_DispatchMessageW(&m); }
	}
	if ((w = win_of(h))) r = dlg_of(w)->result;
	if (oh && !was && win_of(oh)) w_EnableWindow(oh, 1);
	if (w) w_DestroyWindow(h);
	Win *ow = win_of(oh);
	if (ow) { w_SetActiveWindow(oh); Win *f = win_of(ow->focus_save); w_SetFocus(f ? f->h : oh); }
	return r;
}
static intptr_t dialog(const Module *mod, const void *name, const uint8_t *tpl, uint32_t size, HWND parent, DlgProc proc, LPARAM param, bool modal, bool wide) {
	if (!tpl) tpl = res_find(mod ? mod : exe_module, (void *)5, name, &size);
	if (!tpl) { SETERR(1814); return modal ? -1 : 0; }
	HWND h = build(tpl, size, parent, proc, param, wide);
	if (!h) return modal ? -1 : 0;
	Win *w = win_of(h);
	if (modal && w && dlg_of(w)->ended) { intptr_t r = dlg_of(w)->result; w_DestroyWindow(h); return r; }
	return modal ? run_modal(h, parent) : (intptr_t)h;
}
static const void *wname(const char *n, wchar16 **keep) { *keep = (uintptr_t)n >= 0x10000 ? u16dup(n) : NULL; return *keep ? (const void *)*keep : (const void *)n; }
W(intptr_t, DialogBoxParamW, void *inst, const wchar16 *name, HWND parent, DlgProc proc, LPARAM param) { return dialog(module_at(inst), name, NULL, 0, parent, proc, param, true, true); }
W(intptr_t, DialogBoxParamA, void *inst, const char *name, HWND parent, DlgProc proc, LPARAM param) { wchar16 *k; intptr_t r = dialog(module_at(inst), wname(name, &k), NULL, 0, parent, proc, param, true, false); free(k); return r; }
W(intptr_t, DialogBoxIndirectParamW, void *inst, const uint8_t *t, HWND parent, DlgProc proc, LPARAM param) { return dialog(NULL, NULL, t, 1 << 20, parent, proc, param, true, true); }
W(intptr_t, DialogBoxIndirectParamA, void *inst, const uint8_t *t, HWND parent, DlgProc proc, LPARAM param) { return dialog(NULL, NULL, t, 1 << 20, parent, proc, param, true, false); }
W(intptr_t, CreateDialogParamW, void *inst, const wchar16 *name, HWND parent, DlgProc proc, LPARAM param) { return dialog(module_at(inst), name, NULL, 0, parent, proc, param, false, true); }
W(intptr_t, CreateDialogParamA, void *inst, const char *name, HWND parent, DlgProc proc, LPARAM param) { wchar16 *k; intptr_t r = dialog(module_at(inst), wname(name, &k), NULL, 0, parent, proc, param, false, false); free(k); return r; }
W(intptr_t, CreateDialogIndirectParamW, void *inst, const uint8_t *t, HWND parent, DlgProc proc, LPARAM param) { return dialog(NULL, NULL, t, 1 << 20, parent, proc, param, false, true); }
W(intptr_t, CreateDialogIndirectParamA, void *inst, const uint8_t *t, HWND parent, DlgProc proc, LPARAM param) { return dialog(NULL, NULL, t, 1 << 20, parent, proc, param, false, false); }
W(BOOL, EndDialog, HWND h, intptr_t r) { Win *w = win_of(h); if (!w) return 0; DlgState *d = dlg_of(w); d->ended = true; d->result = r; w_ShowWindow(h, 0); post(h, 0, 0, 0); return 1; }
W(BOOL, MapDialogRect, HWND h, WRect *r) { *r = (WRect){DUX(r->left), DUY(r->top), DUX(r->right), DUY(r->bottom)}; return 1; }
W(long, GetDialogBaseUnits, void) { return 7 | 14 << 16; }

// --- acces aux controles ---------------------------------------------------------------------------------------
W(HWND, GetDlgItem, HWND h, int id) {
	Win *w = win_of(h);
	for (Win *c = w ? w->child : NULL; c; c = c->next) if ((int)c->id == id) return c->h;
	SETERR(1421);
	return 0;
}
W(int, GetDlgCtrlID, HWND h) { Win *w = win_of(h); return w ? w->id : 0; }
W(LRESULT, SendDlgItemMessageA, HWND h, int id, unsigned m, WPARAM wp, LPARAM lp) { return msg_send(w_GetDlgItem(h, id), m, wp, lp, false); }
W(LRESULT, SendDlgItemMessageW, HWND h, int id, unsigned m, WPARAM wp, LPARAM lp) { return msg_send(w_GetDlgItem(h, id), m, wp, lp, true); }
W(BOOL, SetWindowTextA, HWND h, const char *s) { return msg_send(h, 0x0c, 0, (LPARAM)s, false) != 0 || win_of(h) != NULL; }
W(BOOL, SetWindowTextW, HWND h, const wchar16 *s) { return msg_send(h, 0x0c, 0, (LPARAM)s, true) != 0 || win_of(h) != NULL; }
W(int, GetWindowTextA, HWND h, char *b, int n) { if (n <= 0) return 0; b[0] = 0; return msg_send(h, 0x0d, n, (LPARAM)b, false); }
W(int, GetWindowTextW, HWND h, wchar16 *b, int n) { if (n <= 0) return 0; b[0] = 0; return msg_send(h, 0x0d, n, (LPARAM)b, true); }
W(int, GetWindowTextLengthA, HWND h) { return msg_send(h, 0x0e, 0, 0, false); }
W(int, GetWindowTextLengthW, HWND h) { return msg_send(h, 0x0e, 0, 0, true); }
W(int, InternalGetWindowText, HWND h, wchar16 *b, int n) { Win *w = win_of(h); return w ? to_buffer(w->text, b, n, true) : 0; }
W(BOOL, SetDlgItemTextA, HWND h, int id, const char *s) { return w_SetWindowTextA(w_GetDlgItem(h, id), s); }
W(BOOL, SetDlgItemTextW, HWND h, int id, const wchar16 *s) { return w_SetWindowTextW(w_GetDlgItem(h, id), s); }
W(unsigned, GetDlgItemTextA, HWND h, int id, char *b, int n) { return w_GetWindowTextA(w_GetDlgItem(h, id), b, n); }
W(unsigned, GetDlgItemTextW, HWND h, int id, wchar16 *b, int n) { return w_GetWindowTextW(w_GetDlgItem(h, id), b, n); }
W(BOOL, SetDlgItemInt, HWND h, int id, unsigned v, BOOL sign) { char t[16]; snprintf(t, sizeof t, sign ? "%d" : "%u", v); return w_SetDlgItemTextA(h, id, t); }
W(unsigned, GetDlgItemInt, HWND h, int id, BOOL *ok, BOOL sign) {
	char t[64] = {0}, *end;
	w_GetDlgItemTextA(h, id, t, sizeof t);
	errno = 0;
	long long v = strtoll(t, &end, 10);
	bool good = end != t && !*end && !errno && (sign ? v >= INT32_MIN && v <= INT32_MAX : v >= 0 && v <= UINT32_MAX);
	if (ok) *ok = good;
	return good ? v : 0;
}
W(BOOL, CheckDlgButton, HWND h, int id, unsigned c) { msg_send(w_GetDlgItem(h, id), 0xf1, c, 0, true); return 1; }
W(unsigned, IsDlgButtonChecked, HWND h, int id) { return msg_send(w_GetDlgItem(h, id), 0xf0, 0, 0, true); }
W(BOOL, CheckRadioButton, HWND h, int first, int last, int check) { for (int i = first; i <= last && i - first < 1000; i++) { HWND c = w_GetDlgItem(h, i); if (c) msg_send(c, 0xf1, i == check, 0, true); } return 1; }
W(HWND, GetNextDlgTabItem, HWND h, HWND from, BOOL back) { Win *d = win_of(h); if (!d) return 0; Win *n = next_tab(d, win_of(from), back); return n ? n->h : 0; }
W(HWND, GetNextDlgGroupItem, HWND h, HWND from, BOOL back) { Win *c = win_of(from); return c && c->next && !(c->next->style & 0x20000) ? c->next->h : from; }

// --- boite de message -----------------------------------------------------------------------------------------------
static BOOL *box_checked; // case a cocher de TaskDialog
static intptr_t WINAPI box_proc(HWND h, unsigned m, WPARAM wp, LPARAM lp) {
	if (m == 0x111 && (wp & 0xffff) == 0xfffe) { if (box_checked) *box_checked = !*box_checked; return 1; }
	if (m == 0x111) { w_EndDialog(h, wp & 0xffff); return 1; }
	return 0;
}
uint16_t nls_user_lcid(void); // nls.c
// Boite de texte et de boutons ; « check » : case a cocher en bas.
static int run_box(HWND parent, const char *text, const char *title, int n, const int *id, const char *const *label, int def, const char *check, BOOL *checked) {
	dialog_class();
	HWND h = win_create("#32770", title, 0x00c80000, 0, 200, 160, 420, 140, parent, 0);
	Win *w = win_of(h);
	if (!w || !gui_on) {
		fprintf(stderr, "[%s] %s\n", title, text);
		if (w) w_DestroyWindow(h);
		return id[def];
	}
	DlgProc p = box_proc;
	memcpy(w->extra + sizeof p, &p, sizeof p);
	int widest = 0, lines = 0, lh = font_height(13), bw[16], total = 0;
	if (n > 16) n = 16;
	for (int i = 0; i < n; i++) { bw[i] = imax(100, text_w(F_REG, 12, label[i]) + 28); total += bw[i] + 8; }
	for (const char *s = text; *s && lines < 40;) {
		int len = strcspn(s, "\n");
		char t[1024];
		snprintf(t, sizeof t, "%.*s", len, s);
		int tw = text_w(F_REG, 12, t);
		widest = imax(widest, imin(tw, 460));
		lines += 1 + tw / 460;
		s += len + (s[len] == '\n');
	}
	int cw = iclamp(imax(widest + 48, total + 24), 260, 680), ch = imax(1, lines) * lh + 24 + 60;
	w_SetWindowPos(h, 0, 0, 0, cw, ch, 2 | 4 | 0x10);
	win_create("static", text, 0x50000080, 0, 24, 18, cw - 48, ch - 74, h, 0xffff);
	HWND focus = 0, box = check ? win_create("button", check, 0x50010003, 0, 24, ch - 40, cw - total - 40, 24, h, 0xfffe) : 0;
	for (int i = 0, x = cw - total - 12; i < n; x += bw[i] + 8, i++) {
		HWND b = win_create("button", label[i], 0x50010000 | (i == def), 0, x, ch - 44, bw[i], 32, h, id[i]);
		if (i == def) focus = b;
	}
	DlgState *d = dlg_of(w);
	d->focus = focus;
	d->defid = id[def];
	if (box) w_ShowWindow(box, 5);
	BOOL *avant = box_checked;
	box_checked = checked;
	int r = run_modal(h, parent);
	box_checked = avant;
	return r ? r : id[def];
}
static int message_box(HWND parent, const char *body, const char *title, uint32_t type) {
	static const struct { int n, id[3]; const char *label[3]; } tables[2][7] = {{
		{1, {1}, {"OK"}}, {2, {1, 2}, {"OK", "Annuler"}}, {3, {3, 4, 5}, {"Abandonner", "Réessayer", "Ignorer"}},
		{3, {6, 7, 2}, {"&Oui", "&Non", "Annuler"}}, {2, {6, 7}, {"&Oui", "&Non"}}, {2, {4, 2}, {"Réessayer", "Annuler"}}, {3, {2, 10, 11}, {"Annuler", "Réessayer", "Continuer"}}}, {
		{1, {1}, {"OK"}}, {2, {1, 2}, {"OK", "Cancel"}}, {3, {3, 4, 5}, {"&Abort", "&Retry", "&Ignore"}},
		{3, {6, 7, 2}, {"&Yes", "&No", "Cancel"}}, {2, {6, 7}, {"&Yes", "&No"}}, {2, {4, 2}, {"&Retry", "Cancel"}}, {3, {2, 10, 11}, {"Cancel", "&Retry", "&Continue"}}}}, *sets;
	sets = tables[(nls_user_lcid() & 0x3ff) != 0x0c];
	int k = (type & 15) < 7 ? type & 15 : 0, def = imin((type >> 8) & 15, sets[k].n - 1);
	return run_box(parent, body, title, sets[k].n, sets[k].id, sets[k].label, def, NULL, NULL);
}
static HWND box_parent(HWND p) { return win_of(p) ? p : 0; }
W(int, MessageBoxW, HANDLE parent, const wchar16 *text, const wchar16 *caption, uint32_t type) {
	char *a = from_wide_arg(text, true), *b = caption ? from_wide_arg(caption, true) : strdup("Erreur");
	w_GetDesktopWindow();
	int r = message_box(box_parent((HWND)parent), a, b, type);
	free(a); free(b);
	return r;
}
W(int, MessageBoxA, HWND parent, const char *text, const char *caption, uint32_t type) { return message_box(box_parent(parent), text ? text : "", caption ? caption : "Erreur", type); }
W(int, MessageBoxExW, HWND parent, const wchar16 *text, const wchar16 *caption, uint32_t type, uint16_t lang) { return w_MessageBoxW((HANDLE)parent, text, caption, type); }
W(int, MessageBoxExA, HWND parent, const char *text, const char *caption, uint32_t type, uint16_t lang) { return w_MessageBoxA(parent, text, caption, type); }
typedef struct { uint32_t size; HWND owner; void *inst; const wchar16 *text, *caption; uint32_t style; const void *icon; uintptr_t help; void *cb; uint32_t lang; } BoxParams;
W(int, MessageBoxIndirectW, const BoxParams *p) { return w_MessageBoxW((HANDLE)p->owner, p->text, p->caption, p->style); }
W(int, MessageBoxIndirectA, const BoxParams *p) { return w_MessageBoxA(p->owner, (const char *)p->text, (const char *)p->caption, p->style); }

// --- ouvrir, enregistrer, choisir un dossier -------------------------------------------------------------------------
// Une seule boite comme celle de Windows 11 : emplacements a gauche, contenu detaille, nom et type en bas.
typedef struct { char *name; bool dir; off_t size; time_t when; } Entry;
typedef struct { uint32_t size; HWND owner; void *inst; const void *filter; void *custom; uint32_t ncustom, index; void *file; uint32_t nfile; void *title_out; uint32_t ntitle; const void *initial, *caption; uint32_t flags; uint16_t off, ext; const void *defext; } OpenName;
typedef struct { HWND owner; void *root; void *display; const void *title; uint32_t flags; void *callback; LPARAM data; int image; } Browse;
typedef struct {
	char dir[1024], pattern[256];
	char *result;          // chemins choisis, separes par un zero, deux a la fin
	bool save, folder, multi, done;
	Entry *e; int n;
	char places[10][1024]; int nplaces;
	const void *filter; bool wide; uint32_t index, nfilter;
	Browse *browse;
} Picker;
typedef struct { NmHdr hdr; int item, sub; uint32_t new, old, changed; Point pt; intptr_t data; } NmView;
typedef struct { uint32_t mask; int item, sub; uint32_t state, state_mask; void *text; int ntext, image; intptr_t data; } ViewItem;
typedef struct { uint32_t mask; int fmt, cx; void *text; int ntext, sub; } ViewCol;
static Picker *picker_of(HWND h) { Win *w = win_of(h); return w ? dlg_of(w)->sheet : NULL; }
static bool matches(const char *name, const char *patterns) {
	char p[256], *save = NULL;
	snprintf(p, sizeof p, "%s", patterns);
	for (char *s = strtok_r(p, ";", &save); s; s = strtok_r(NULL, ";", &save)) if (!strcmp(s, "*.*") || !fnmatch(s, name, FNM_CASEFOLD)) return true;
	return !*patterns;
}
static int by_name(const void *a, const void *b) { const Entry *x = a, *y = b; return x->dir != y->dir ? y->dir - x->dir : strcasecmp(x->name, y->name); }
static void view_add(HWND list, int item, int sub, const char *s, int image) {
	wchar16 *u = u16dup(s);
	ViewItem v = {.mask = sub ? 1 : 3, .item = item, .sub = sub, .text = u, .image = image};
	msg_send(list, sub ? 0x104c : 0x104d, 0, (LPARAM)&v, true);
	free(u);
}
static int image_of(const char *name, bool dir) {
	struct { Gdi *icon; int index; DWORD attr; wchar16 name[260], type[80]; } f = {0};
	extern WINAPI uintptr_t w_SHGetFileInfoW(const wchar16 *, DWORD, void *, unsigned, unsigned);
	wchar16 *u = u16dup(name);
	w_SHGetFileInfoW(u, dir ? 0x10 : 0x80, &f, sizeof f, 0x4011);
	free(u);
	return f.index;
}
static void fill_list(HWND h) {
	Picker *p = picker_of(h);
	if (!p) return;
	HWND list = w_GetDlgItem(h, 100);
	msg_send(list, 0x1009, 0, 0, true);
	for (int i = 0; i < p->n; i++) free(p->e[i].name);
	p->n = 0;
	DIR *d = opendir(p->dir);
	for (struct dirent *e; d && (e = readdir(d)) && p->n < 4000;) {
		if (e->d_name[0] == '.') continue;
		char full[1600];
		struct stat st;
		snprintf(full, sizeof full, "%s/%s", p->dir, e->d_name);
		if (stat(full, &st)) continue;
		bool dir = S_ISDIR(st.st_mode);
		if (!dir && (p->folder || !matches(e->d_name, p->pattern))) continue;
		p->e = realloc(p->e, (p->n + 1) * sizeof *p->e);
		p->e[p->n++] = (Entry){strdup(e->d_name), dir, st.st_size, st.st_mtime};
	}
	if (d) closedir(d);
	if (p->n) qsort(p->e, p->n, sizeof *p->e, by_name);
	for (int i = 0; i < p->n; i++) {
		char t[64];
		struct tm tm;
		localtime_r(&p->e[i].when, &tm);
		view_add(list, i, 0, p->e[i].name, image_of(p->e[i].name, p->e[i].dir));
		strftime(t, sizeof t, "%d/%m/%Y %H:%M", &tm);
		view_add(list, i, 1, t, 0);
		if (!p->e[i].dir) {
			double s = p->e[i].size;
			if (s < 1024) snprintf(t, sizeof t, "%.0f o", s); else if (s < 1048576) snprintf(t, sizeof t, "%.0f Ko", s / 1024 + 0.5); else if (s < 1073741824) snprintf(t, sizeof t, "%.1f Mo", s / 1048576); else snprintf(t, sizeof t, "%.1f Go", s / 1073741824);
			view_add(list, i, 2, t, 0);
		}
	}
	char win[1200];
	lin2win(p->dir, win, sizeof win);
	w_SetDlgItemTextA(h, 101, win);
	if (p->browse && p->browse->callback) {
		wchar16 *u = u16dup(win);
		((int (WINAPI *)(HWND, unsigned, LPARAM, LPARAM))p->browse->callback)(h, 2, (LPARAM)u, p->browse->data); // BFFM_SELCHANGED
		free(u);
	}
}
static void set_dir(HWND h, const char *dir) {
	Picker *p = picker_of(h);
	struct stat st;
	if (!p || stat(dir, &st) || !S_ISDIR(st.st_mode)) return;
	char d[1024];
	snprintf(d, sizeof d, "%.1023s", dir);
	size_t l = strlen(d);
	if (l > 1 && d[l - 1] == '/') d[l - 1] = 0;
	snprintf(p->dir, sizeof p->dir, "%s", d);
	if (!p->save) w_SetDlgItemTextA(h, 102, "");
	fill_list(h);
}
static void full_path(const Picker *p, const char *name, char *full, size_t n) {
	if (strchr(name, '\\') || (name[0] && name[1] == ':')) win2lin(name, full, n);
	else if (name[0] == '/') snprintf(full, n, "%s", name);
	else if (!strcmp(name, "..")) { snprintf(full, n, "%s", p->dir); char *s = strrchr(full, '/'); if (s) s[s == full] = 0; }
	else snprintf(full, n, "%s%s%s", p->dir, strcmp(p->dir, "/") ? "/" : "", name);
}
static void result_add(Picker *p, size_t *len, const char *s) {
	size_t n = strlen(s) + 1;
	p->result = realloc(p->result, *len + n + 1);
	memcpy(p->result + *len, s, n);
	*len += n;
	p->result[*len] = 0;
}
static void accept(HWND h) { // le bouton principal : ouvrir un dossier, ou valider le choix
	Picker *p = picker_of(h);
	if (!p) return;
	char name[2048] = {0}, full[1600];
	w_GetDlgItemTextA(h, 102, name, sizeof name);
	HWND list = w_GetDlgItem(h, 100);
	int sel = msg_send(list, 0x100c, -1, 2, true), many = msg_send(list, 0x1032, 0, 0, true);
	size_t len = 0;
	free(p->result);
	p->result = NULL;
	if (p->folder) {
		if (sel >= 0 && sel < p->n) full_path(p, p->e[sel].name, full, sizeof full);
		else snprintf(full, sizeof full, "%s", p->dir);
		result_add(p, &len, full);
	} else if (p->multi && many > 1) {
		result_add(p, &len, p->dir);
		for (int i = -1; (i = msg_send(list, 0x100c, i, 2, true)) >= 0 && i < p->n;) if (!p->e[i].dir) result_add(p, &len, p->e[i].name);
	} else {
		if (!*name && sel >= 0 && sel < p->n) snprintf(name, sizeof name, "%.511s", p->e[sel].name);
		if (!*name) return;
		if (strchr(name, '*') || strchr(name, '?')) { snprintf(p->pattern, sizeof p->pattern, "%.255s", name); fill_list(h); return; }
		full_path(p, name, full, sizeof full);
		struct stat st;
		bool exists = !stat(full, &st);
		if (exists && S_ISDIR(st.st_mode)) { if (p->save) w_SetDlgItemTextA(h, 102, ""); set_dir(h, full); return; }
		if (!p->save && !exists) { message_box(h, "Ce fichier n'existe pas.", "Ouvrir", 0x30); return; }
		if (p->save && exists) {
			char q[700];
			snprintf(q, sizeof q, "%s existe déjà. Voulez-vous le remplacer ?", strrchr(full, '/') + 1);
			if (message_box(h, q, "Confirmer l'enregistrement", 4 | 0x100) != 6) return;
		}
		result_add(p, &len, full);
	}
	p->done = true;
	w_EndDialog(h, 1);
}
static void pick_filter(Picker *p, unsigned index) { // le index-ieme motif du filtre
	*p->pattern = 0;
	const uint8_t *f = p->filter;
	if (!f || !index) return;
	for (unsigned i = 0; i < 2 * index - 1; i++) {
		if (p->wide) { const wchar16 *s = (const void *)f; if (!*s) return; f += (wlen(s) + 1) * 2; }
		else { if (!*f) return; f += strlen((const char *)f) + 1; }
	}
	char *s = from_wide_arg(f, p->wide);
	snprintf(p->pattern, sizeof p->pattern, "%s", s);
	free(s);
}
static intptr_t WINAPI picker_proc(HWND h, unsigned m, WPARAM wp, LPARAM lp) {
	Picker *p = picker_of(h);
	if (!p) return 0;
	if (m == 0x466 || m == 0x467) { // BFFM_SETSELECTIONA, W
		if (wp) { char *s = from_wide_arg((const void *)lp, m == 0x467), d[1024]; win2lin(s, d, sizeof d); set_dir(h, d); free(s); }
		return 1;
	}
	if (m == 0x465) { w_EnableWindow(w_GetDlgItem(h, 1), lp != 0); return 1; }
	if (m == 0x469) { w_SetDlgItemTextW(h, 1, (const wchar16 *)lp); return 1; }
	if (m == 0x4e) {
		const NmView *n = (const void *)lp;
		if (n->hdr.id == 100) {
			if (n->hdr.code == -114 || n->hdr.code == -3) { // ouvrir d'un double clic
				if (n->item >= 0 && n->item < p->n) {
					if (p->e[n->item].dir) { char full[1600]; full_path(p, p->e[n->item].name, full, sizeof full); set_dir(h, full); }
					else if (n->hdr.code == -114) accept(h);
				}
			} else if (n->hdr.code == -101 && !p->folder && n->item >= 0 && n->item < p->n && n->new & 2 && !p->e[n->item].dir) w_SetDlgItemTextA(h, 102, p->e[n->item].name);
		} else if (n->hdr.id == 104 && n->hdr.code == -101 && n->new & 2 && n->item >= 0 && n->item < p->nplaces) set_dir(h, p->places[n->item]);
		return 1;
	}
	if (m != 0x111) return 0;
	int id = wp & 0xffff, code = wp >> 16;
	if (id == 2) w_EndDialog(h, 0);
	else if (id == 1) accept(h);
	else if (id == 103) { char full[1600]; full_path(p, "..", full, sizeof full); set_dir(h, full); }
	else if (id == 105 && code == 1) { p->index = msg_send(w_GetDlgItem(h, 105), 0x147, 0, 0, true) + 1; pick_filter(p, p->index); fill_list(h); }
	return 1;
}
static void place(Picker *p, HWND list, const char *label, const char *dir, int image) {
	struct stat st;
	if (p->nplaces >= 10 || stat(dir, &st)) return;
	snprintf(p->places[p->nplaces], sizeof p->places[0], "%s", dir);
	view_add(list, p->nplaces++, 0, label, image);
}
static bool run_picker(Picker *p, HWND owner, const char *caption, const char *name, const char *ok, const char *hint) {
	dialog_class();
	HWND parent = box_parent(owner), h = win_create("#32770", caption, 0x00cc0000, 0, 120, 80, 760, p->folder ? 470 : 500, parent, 0);
	Win *w = win_of(h);
	if (!w || !gui_on) { if (w) w_DestroyWindow(h); return false; }
	DlgProc proc = picker_proc;
	memcpy(w->extra + sizeof proc, &proc, sizeof proc);
	dlg_of(w)->sheet = p;
	int top = 12;
	if (hint && *hint) { win_create("static", hint, 0x50000080, 0, 16, 10, 728, 34, h, 0xffff); top = 48; }
	win_create("button", "↑", 0x50010000, 0, 12, top, 34, 28, h, 103);
	win_create("edit", "", 0x50810880, 0, 54, top, 694, 28, h, 101);
	HWND places = win_create("SysListView32", "", 0x50014005, 0, 12, top + 40, 170, 340 - top + 12, h, 104);
	HWND list = win_create("SysListView32", "", 0x50810001 | (p->multi ? 0 : 4), 0, 190, top + 40, 558, 340 - top + 12, h, 100);
	msg_send(places, 0x1003, 1, (LPARAM)system_images(true), true);
	msg_send(list, 0x1003, 1, (LPARAM)system_images(true), true);
	ViewCol col = {2, 0, 160, NULL, 0, 0};
	msg_send(places, 0x1061, 0, (LPARAM)&col, true);
	static const struct { const wchar16 *t; int cx, fmt; } cols[] = {{u"Nom", 300, 0}, {u"Modifié le", 140, 0}, {u"Taille", 90, 1}};
	for (int i = 0; i < 3; i++) { ViewCol c = {7, cols[i].fmt, cols[i].cx, (void *)cols[i].t, 0, 0}; msg_send(list, 0x1061, i, (LPARAM)&c, true); }
	static const char *const user[][2] = {{"Bureau", "Bureau"}, {"Documents", "Documents"}, {"Téléchargements", "Téléchargements"}, {"Images", "Images"}, {"Musique", "Musique"}, {"Vidéos", "Vidéos"}};
	for (int i = 0; i < 6; i++) { char d[1100]; snprintf(d, sizeof d, "/data/%s", user[i][1]); place(p, places, user[i][0], d, 1); }
	const char *home = getenv("HOME");
	if (!p->nplaces && home) place(p, places, "Mon dossier", home, 1);
	place(p, places, "Disque C:", c_root, 2);
	int y = top + 40 + 340 - top + 12 + 10;
	HWND edit = 0;
	if (!p->folder) {
		win_create("static", "Nom du fichier :", 0x50000080, 0, 90, y + 5, 100, 20, h, 0xffff);
		edit = win_create("edit", name, 0x50810080, 0, 196, y, p->filter ? 340 : 552, 28, h, 102);
		if (p->filter) {
			HWND combo = win_create("combobox", "", 0x50010003, 0, 544, y + 1, 204, 26, h, 105);
			const uint8_t *f = p->filter;
			for (p->nfilter = 0; p->nfilter < 32; p->nfilter++) {
				if (p->wide ? !*(const wchar16 *)f : !*f) break;
				char *s = from_wide_arg(f, p->wide);
				wchar16 *u = u16dup(s);
				msg_send(combo, 0x143, 0, (LPARAM)u, true);
				free(u); free(s);
				for (int k = 0; k < 2; k++) f += p->wide ? (wlen((const wchar16 *)f) + 1) * 2 : strlen((const char *)f) + 1;
			}
			msg_send(combo, 0x14e, p->index ? p->index - 1 : 0, 0, true);
		}
		y += 38;
	}
	win_create("button", ok, 0x50010001, 0, 540, y, 100, 30, h, 1);
	win_create("button", "Annuler", 0x50010000, 0, 648, y, 100, 30, h, 2);
	w_SetWindowPos(h, 0, 0, 0, 760, y + 44, 2 | 4 | 0x10);
	dlg_of(w)->defid = 1;
	dlg_of(w)->focus = edit ? edit : list;
	fill_list(h);
	if (p->browse && p->browse->callback) ((int (WINAPI *)(HWND, unsigned, LPARAM, LPARAM))p->browse->callback)(h, 1, 0, p->browse->data); // BFFM_INITIALIZED
	intptr_t r = run_modal(h, parent);
	for (int i = 0; i < p->n; i++) free(p->e[i].name);
	free(p->e);
	return r && p->done;
}
static void start_dir(Picker *p) {
	struct stat st;
	if (!*p->dir || stat(p->dir, &st) || !S_ISDIR(st.st_mode)) {
		snprintf(p->dir, sizeof p->dir, "/data/Téléchargements");
		if (stat(p->dir, &st) && (!getcwd(p->dir, sizeof p->dir) || !strcmp(p->dir, "/"))) snprintf(p->dir, sizeof p->dir, "%s", c_root);
	}
}
static BOOL file_dialog(OpenName *o, bool save, bool wide) {
	Picker *p = calloc(1, sizeof *p);
	p->save = save;
	p->multi = !save && o->flags & 0x200;
	p->filter = o->filter;
	p->wide = wide;
	p->index = o->index ? o->index : 1;
	pick_filter(p, p->index);
	char name[512] = {0};
	if (o->file && o->nfile) {
		char *s = from_wide_arg(o->file, wide);
		const char *b = strrchr(s, '\\');
		snprintf(name, sizeof name, "%s", b ? b + 1 : s);
		if (b) { char d[1024]; snprintf(d, sizeof d, "%.*s", (int)(b - s), s); win2lin(d, p->dir, sizeof p->dir); }
		free(s);
	}
	if (o->initial) { char *s = from_wide_arg(o->initial, wide); if (*s) win2lin(s, p->dir, sizeof p->dir); free(s); }
	start_dir(p);
	char *caption = o->caption ? from_wide_arg(o->caption, wide) : strdup(save ? "Enregistrer sous" : "Ouvrir");
	bool ok = run_picker(p, o->owner, caption, name, save ? "&Enregistrer" : "&Ouvrir", NULL);
	free(caption);
	if (ok) {
		bool many = p->multi && p->result[strlen(p->result) + 1];
		char win[1200];
		lin2win(p->result, win, sizeof win);
		if (many) { // dossier\0nom\0nom\0\0
			char *out = o->file;
			size_t at = 0, cap = o->nfile;
			for (const char *s = p->result; *s && out; s += strlen(s) + 1) {
				const char *t = s == p->result ? win : s;
				int n = u8_to_u16(t, strlen(t), NULL, 0);
				if (at + n + 2 > cap) { ok = false; break; }
				if (wide) { u8_to_u16(t, -1, (wchar16 *)out + at, n + 1); ((wchar16 *)out)[at + n + 1] = 0; }
				else { to_buffer(t, out + at, strlen(t) + 1, false); n = strlen(t); out[at + n + 1] = 0; }
				at += n + 1;
			}
			o->off = u8_to_u16(win, strlen(win), NULL, 0) + 1;
			o->ext = 0;
		} else {
			const char *base = strrchr(win, '\\');
			base = base ? base + 1 : win;
			if (save && o->defext && !strchr(base, '.')) { char *e = from_wide_arg(o->defext, wide); if (*e) snprintf(win + strlen(win), sizeof win - strlen(win), ".%s", e); free(e); base = strrchr(win, '\\'); base = base ? base + 1 : win; }
			if (o->file) to_buffer(win, o->file, o->nfile, wide);
			if (o->title_out) to_buffer(base, o->title_out, o->ntitle, wide);
			o->off = u8_to_u16(win, base - win, NULL, 0);
			const char *dot = strrchr(base, '.');
			o->ext = dot ? u8_to_u16(win, dot + 1 - win, NULL, 0) : 0;
		}
		o->index = p->index;
	}
	free(p->result);
	free(p);
	return ok;
}
W(BOOL, GetOpenFileNameW, OpenName *o) { return file_dialog(o, false, true); }
W(BOOL, GetOpenFileNameA, OpenName *o) { return file_dialog(o, false, false); }
W(BOOL, GetSaveFileNameW, OpenName *o) { return file_dialog(o, true, true); }
W(BOOL, GetSaveFileNameA, OpenName *o) { return file_dialog(o, true, false); }
W(short, GetFileTitleW, const wchar16 *f, wchar16 *out, uint16_t n) { const wchar16 *b = f; for (const wchar16 *p = f; *p; p++) if (*p == '\\' || *p == '/') b = p + 1; int l = wlen(b); if (l >= n) return l + 1; memcpy(out, b, l * 2 + 2); return 0; }
W(short, GetFileTitleA, const char *f, char *out, uint16_t n) { const char *b = strrchr(f, '\\'); b = b ? b + 1 : f; if (strlen(b) >= n) return strlen(b) + 1; strcpy(out, b); return 0; }
W(uint32_t, CommDlgExtendedError, void) { return 0; }
// Dossier : le resultat est un PIDL, ici le chemin lui-meme.
static void *browse(Browse *b, bool wide) {
	Picker *p = calloc(1, sizeof *p);
	p->folder = true;
	p->browse = b;
	p->wide = wide;
	if (b->root) { char *s = u8dup(b->root); win2lin(s, p->dir, sizeof p->dir); free(s); }
	start_dir(p);
	char *hint = b->title ? from_wide_arg(b->title, wide) : NULL;
	wchar16 *out = NULL;
	if (run_picker(p, b->owner, hint && b->flags >> 31 ? hint : "Sélectionner un dossier", "", "Sélectionner", b->flags >> 31 ? NULL : hint)) {
		char win[1200];
		lin2win(p->result, win, sizeof win);
		out = heap_alloc(2 * 1200, true);
		u8_to_u16(win, -1, out, 1199);
		if (b->display) { const char *base = strrchr(win, '\\'); to_buffer(base && base[1] ? base + 1 : win, b->display, 260, wide); }
	}
	free(hint);
	free(p->result);
	free(p);
	return out;
}
W(void *, SHBrowseForFolderW, Browse *b) { return browse(b, true); }
W(void *, SHBrowseForFolderA, Browse *b) { return browse(b, false); }

// --- couleur ----------------------------------------------------------------------------------------------------------
typedef struct { uint32_t size; HWND owner; void *inst; uint32_t result; uint32_t *custom; uint32_t flags; } ChooseColorT;
typedef struct { uint32_t color; uint32_t *custom; } ColorState;
static const uint32_t basic[48] = { // 0xRRGGBB
	0xff8080, 0xffff80, 0x80ff80, 0x00ff80, 0x80ffff, 0x0080ff, 0xff80c0, 0xff80ff, 0xff0000, 0xffff00, 0x80ff00, 0x00ff40, 0x00ffff, 0x0080c0, 0x8080c0, 0xff00ff,
	0x804040, 0xff8040, 0x00ff00, 0x008080, 0x004080, 0x8080ff, 0x800040, 0xff0080, 0x800000, 0xff8000, 0x008000, 0x008040, 0x0000ff, 0x0000a0, 0x800080, 0x8000ff,
	0x400000, 0x804000, 0x004000, 0x004040, 0x000080, 0x000040, 0x400040, 0x400080, 0x000000, 0x808000, 0x808040, 0x808080, 0x408080, 0xc0c0c0, 0x333333, 0xffffff};
static void color_show(HWND h, ColorState *s) {
	w_SetDlgItemInt(h, 201, s->color & 255, 0);
	w_SetDlgItemInt(h, 202, s->color >> 8 & 255, 0);
	w_SetDlgItemInt(h, 203, s->color >> 16 & 255, 0);
	w_InvalidateRect(h, NULL, 1);
}
static void swatch(DC *d, int x, int y, int cx, int cy, uint32_t rgb, bool chosen) {
	gfx_target(d->px, d->w, d->h);
	gfx_clip(d->clip);
	Rect r = rect(d->ox + x, d->oy + y, cx, cy);
	if (chosen) fill_round(inset(r, -2), 5, C_ALL, C_ACCENT), fill_round(inset(r, -1), 4, C_ALL, C_FIELD);
	fill_round(r, 3, C_ALL, C_EDGE);
	fill_round(inset(r, 1), 2, C_ALL, 0xff000000 | rgb);
}
static intptr_t WINAPI color_proc(HWND h, unsigned m, WPARAM wp, LPARAM lp) {
	Win *w = win_of(h);
	ColorState *s = w ? dlg_of(w)->sheet : NULL;
	if (!s) return 0;
	if (m == 0x0f) {
		w->invalid = false;
		DC *d = win_dc(w);
		uint32_t cur = (s->color & 255) << 16 | (s->color & 0xff00) | (s->color >> 16 & 255);
		gfx_target(d->px, d->w, d->h);
		gfx_clip(d->clip);
		fill(rect(d->ox, d->oy, w->w, w->h_), C_FACE);
		for (int i = 0; i < 48; i++) swatch(d, 16 + i % 8 * 32, 16 + i / 8 * 28, 26, 22, basic[i], basic[i] == cur);
		for (int i = 0; s->custom && i < 16; i++) { uint32_t c = s->custom[i]; swatch(d, 16 + i % 8 * 32, 196 + i / 8 * 28, 26, 22, (c & 255) << 16 | (c & 0xff00) | (c >> 16 & 255), false); }
		swatch(d, 288, 16, 80, 56, cur, false);
		dc_free(d);
		top_of(w)->dirty = true;
		for (Win *c = w->child; c; c = c->next) invalidate(c, true);
		return 1;
	}
	if (m == 0x201) {
		int x = (int16_t)lp - 16, y = (int16_t)(lp >> 16);
		if (x >= 0 && x < 256) {
			uint32_t rgb = ~0u;
			if (y >= 16 && y < 184) rgb = basic[(y - 16) / 28 * 8 + x / 32];
			if (rgb != ~0u) s->color = (rgb & 255) << 16 | (rgb & 0xff00) | (rgb >> 16 & 255);
			else if (s->custom && y >= 196 && y < 252) s->color = s->custom[(y - 196) / 28 * 8 + x / 32];
			color_show(h, s);
		}
		return 1;
	}
	if (m != 0x111) return 0;
	int id = wp & 0xffff, code = wp >> 16;
	if (id == 1 || id == 2) w_EndDialog(h, id == 1);
	else if (id == 204 && s->custom) { memmove(s->custom + 1, s->custom, 15 * 4); s->custom[0] = s->color; w_InvalidateRect(h, NULL, 1); }
	else if (id >= 201 && id <= 203 && code == 0x300 && focus_win && focus_win->id == (uintptr_t)id) {
		BOOL ok;
		unsigned v = w_GetDlgItemInt(h, id, &ok, 0);
		if (ok) { int shift = (id - 201) * 8; s->color = (s->color & ~(255u << shift)) | imin(v, 255) << shift; w_InvalidateRect(h, NULL, 1); }
	}
	return 1;
}
static BOOL choose_color(ChooseColorT *c) {
	dialog_class();
	ColorState s = {c->flags & 1 ? c->result : 0, c->custom};
	HWND parent = box_parent(c->owner), h = win_create("#32770", "Couleur", 0x00c80000, 0, 200, 140, 384, 312, parent, 0);
	Win *w = win_of(h);
	if (!w || !gui_on) { if (w) w_DestroyWindow(h); return 0; }
	DlgProc proc = color_proc;
	memcpy(w->extra + sizeof proc, &proc, sizeof proc);
	dlg_of(w)->sheet = &s;
	static const char *const label[] = {"Rouge", "Vert", "Bleu"};
	for (int i = 0; i < 3; i++) {
		win_create("static", label[i], 0x50000000, 0, 282, 88 + i * 32, 44, 20, h, 0xffff);
		win_create("edit", "", 0x50812000, 0, 326, 85 + i * 32, 44, 26, h, 201 + i);
	}
	win_create("button", "Ajouter", 0x50010000, 0, 282, 196, 88, 30, h, 204);
	win_create("button", "OK", 0x50010001, 0, 176, 266, 92, 30, h, 1);
	win_create("button", "Annuler", 0x50010000, 0, 276, 266, 92, 30, h, 2);
	dlg_of(w)->defid = 1;
	color_show(h, &s);
	if (!run_modal(h, parent)) return 0;
	c->result = s.color;
	return 1;
}
W(BOOL, ChooseColorW, ChooseColorT *c) { return choose_color(c); }
W(BOOL, ChooseColorA, ChooseColorT *c) { return choose_color(c); }

// --- police -----------------------------------------------------------------------------------------------------------
typedef struct { uint32_t size; HWND owner; DC *dc; void *lf; int points; uint32_t flags, color; } ChooseFontT;
typedef struct { int h, w, esc, orient, weight; uint8_t italic, underline, strike, charset, out, clip, quality, pitch; } FontLf;
typedef struct { int face, style, points; Gdi sample; } FontState;
static const char *const faces[] = {"Segoe UI", "Consolas", "Arial", "Courier New", "Tahoma", "Times New Roman", "Verdana", "Calibri"};
static const char *const styles[] = {"Normal", "Italique", "Gras", "Gras italique"};
static const int points[] = {8, 9, 10, 11, 12, 14, 16, 18, 20, 22, 24, 28, 36, 48, 72};
static void list_fill(HWND list, const char *s) { wchar16 *u = u16dup(s); msg_send(list, 0x180, 0, (LPARAM)u, true); free(u); }
static intptr_t WINAPI font_proc(HWND h, unsigned m, WPARAM wp, LPARAM lp) {
	Win *w = win_of(h);
	FontState *s = w ? dlg_of(w)->sheet : NULL;
	if (!s || m != 0x111) return 0;
	int id = wp & 0xffff, code = wp >> 16;
	if (id == 1 || id == 2) { w_EndDialog(h, id == 1); return 1; }
	if (code != 1) return 0;
	int i = msg_send(w_GetDlgItem(h, id), 0x188, 0, 0, true);
	if (i < 0) return 1;
	if (id == 301) s->face = i; else if (id == 302) s->style = i; else if (id == 303) s->points = points[i];
	bool mono = s->face == 1 || s->face == 3;
	s->sample = (Gdi){.type = O_FONT, .stock = true, .font = mono ? F_MONO : s->style >= 2 ? F_BOLD : F_REG, .size = iclamp(s->points * 96 / 72, 8, 48), .weight = s->style >= 2 ? 700 : 400};
	msg_send(w_GetDlgItem(h, 304), 0x30, (WPARAM)&s->sample, 1, true);
	w_InvalidateRect(h, NULL, 1);
	return 1;
}
static BOOL choose_font(ChooseFontT *c, bool wide) {
	dialog_class();
	FontState s = {0, 0, 10, {0}};
	FontLf *lf = c->lf;
	if (lf && c->flags & 0x40) { // CF_INITTOLOGFONTSTRUCT
		char name[64] = {0};
		if (wide) u16_to_u8((const wchar16 *)(lf + 1), -1, name, 63); else snprintf(name, sizeof name, "%.31s", (const char *)(lf + 1));
		for (int i = 0; i < 8; i++) if (!strcasecmp(faces[i], name)) s.face = i;
		s.style = (lf->weight >= 600 ? 2 : 0) + (lf->italic ? 1 : 0);
		if (lf->h) s.points = (abs(lf->h) * 72 + 48) / 96;
	}
	HWND parent = box_parent(c->owner), h = win_create("#32770", "Police", 0x00c80000, 0, 180, 120, 448, 350, parent, 0);
	Win *w = win_of(h);
	if (!w || !gui_on) { if (w) w_DestroyWindow(h); return 0; }
	DlgProc proc = font_proc;
	memcpy(w->extra + sizeof proc, &proc, sizeof proc);
	dlg_of(w)->sheet = &s;
	win_create("static", "Police :", 0x50000000, 0, 16, 12, 100, 18, h, 0xffff);
	win_create("static", "Style :", 0x50000000, 0, 222, 12, 100, 18, h, 0xffff);
	win_create("static", "Taille :", 0x50000000, 0, 362, 12, 70, 18, h, 0xffff);
	HWND a = win_create("listbox", "", 0x50a10001, 0, 16, 34, 196, 150, h, 301), b = win_create("listbox", "", 0x50a10001, 0, 222, 34, 130, 150, h, 302), z = win_create("listbox", "", 0x50a10001, 0, 362, 34, 70, 150, h, 303);
	for (int i = 0; i < 8; i++) list_fill(a, faces[i]);
	for (int i = 0; i < 4; i++) list_fill(b, styles[i]);
	for (int i = 0; i < 15; i++) { char t[8]; snprintf(t, sizeof t, "%d", points[i]); list_fill(z, t); if (points[i] <= s.points) msg_send(z, 0x186, i, 0, true); }
	msg_send(a, 0x186, s.face, 0, true);
	msg_send(b, 0x186, s.style, 0, true);
	win_create("static", "AaBbYyZz 123 éàç", 0x50000201, 0, 16, 196, 416, 70, h, 304);
	win_create("button", "OK", 0x50010001, 0, 238, 302, 92, 30, h, 1);
	win_create("button", "Annuler", 0x50010000, 0, 340, 302, 92, 30, h, 2);
	dlg_of(w)->defid = 1;
	if (!run_modal(h, parent)) return 0;
	if (lf) {
		memset(lf, 0, sizeof *lf + (wide ? 64 : 32));
		lf->h = -(s.points * 96 + 36) / 72;
		lf->weight = s.style >= 2 ? 700 : 400;
		lf->italic = s.style & 1;
		lf->charset = 1;
		to_buffer(faces[s.face], lf + 1, 32, wide);
	}
	c->points = s.points * 10;
	return 1;
}
W(BOOL, ChooseFontW, ChooseFontT *c) { return choose_font(c, true); }
W(BOOL, ChooseFontA, ChooseFontT *c) { return choose_font(c, false); }
W(BOOL, PrintDlgW, void *p) { return 0; }
W(BOOL, PrintDlgA, void *p) { return 0; }
W(BOOL, PageSetupDlgW, void *p) { return 0; }
W(void *, FindTextW, void *p) { return NULL; }
W(void *, ReplaceTextW, void *p) { return NULL; }

// --- feuille de proprietes (PropertySheet) -----------------------------------------------------------------------------
typedef struct { uint32_t size, flags; void *inst; const void *tmpl; void *icon; const void *title; DlgProc proc; LPARAM param; void *callback; unsigned *ref; } PageDef;
typedef struct { uint32_t size, flags; HWND parent; void *inst; void *icon; const void *caption; uint32_t n; const void *start; const void *pages; void *callback; } SheetDef;
typedef struct { PageDef *def; HWND hwnd; const uint8_t *tpl; uint32_t len; int cx, cy; } Page;
typedef struct { Page p[32]; int n, cur, px, py, pw, ph; bool wide, wizard, changed; HWND tabs; } Sheet;
static PageDef *page_copy(const PageDef *d) { size_t n = d->size >= 40 && d->size < 4096 ? d->size : sizeof *d; PageDef *c = calloc(1, imax(n, sizeof *c)); memcpy(c, d, n); return c; }
// Le modele d'une page : adresse, longueur, taille en unites de dialogue et titre.
static bool page_template(Page *p, bool wide, char **title) {
	const PageDef *d = p->def;
	const Module *mod = d->inst ? module_at(d->inst) : exe_module;
	if (!mod) mod = exe_module;
	if (d->flags & 1) { p->tpl = d->tmpl; p->len = 1 << 20; }
	else {
		wchar16 *k = !wide && (uintptr_t)d->tmpl >= 0x10000 ? u16dup((const char *)d->tmpl) : NULL;
		p->tpl = res_find(mod, (void *)5, k ? (const void *)k : d->tmpl, &p->len);
		free(k);
	}
	if (!p->tpl) return false;
	Rd r = {p->tpl, p->len, 0, false};
	bool ex = p->len > 4 && p->tpl[0] == 1 && !p->tpl[1] && p->tpl[2] == 0xff && p->tpl[3] == 0xff;
	if (ex) { r.off = 4; rd32(&r); rd32(&r); rd32(&r); } else { rd32(&r); rd32(&r); }
	rd16(&r); rd16(&r); rd16(&r);
	p->cx = (int16_t)rd16(&r); p->cy = (int16_t)rd16(&r);
	int ord;
	free(rd_name(&r, &ord)); free(rd_name(&r, &ord));
	*title = rd_name(&r, &ord);
	if (d->flags & 8) { // PSP_USETITLE
		free(*title);
		if ((uintptr_t)d->title >= 0x10000) *title = from_wide_arg(d->title, wide);
		else { int len; const wchar16 *s = res_string(mod, (uintptr_t)d->title, &len); *title = calloc(1, 512); if (s) u16_to_u8(s, len, *title, 511); }
	}
	return true;
}
static LRESULT page_notify(HWND sheet, HWND page, int code, LPARAM lp) {
	struct { NmHdr hdr; LPARAM lp; } n = {{sheet, 0, code}, lp};
	return page ? msg_send(page, 0x4e, 0, (LPARAM)&n, true) : 0;
}
static void sheet_show(HWND h, Sheet *s, int i) {
	if (i < 0 || i >= s->n) return;
	Page *p = &s->p[i];
	int old = s->cur;
	s->cur = i;
	if (!p->hwnd) {
		as_page = true;
		p->hwnd = build(p->tpl, p->len, h, p->def->proc, (LPARAM)p->def, s->wide);
		as_page = false;
		if (!p->hwnd) return;
		if (!win_of(h)) return;
	}
	w_SetWindowPos(p->hwnd, 0, s->px, s->py, s->pw, s->ph, 4 | 0x10);
	if (old >= 0 && old != i && s->p[old].hwnd) w_ShowWindow(s->p[old].hwnd, 0);
	if (s->tabs) msg_send(s->tabs, 0x130c, i, 0, true);
	LRESULT other = page_notify(h, p->hwnd, -200, 0); // PSN_SETACTIVE
	(void)other;
	if (!win_of(p->hwnd)) return;
	w_ShowWindow(p->hwnd, 5);
	Win *pw_ = win_of(p->hwnd);
	if (pw_ && !(focus_win && s->tabs && focus_win->h == s->tabs)) {
		DlgState *d = dlg_of(pw_);
		Win *f = win_of(d->focus);
		if (f && win_of(h) && active_top == win_of(h)) set_focus(f);
		else if (win_of(h)) dlg_of(win_of(h))->focus = d->focus;
	}
	w_InvalidateRect(h, NULL, 1);
}
static void sheet_dirty(HWND h, Sheet *s, bool on) { s->changed = on; w_EnableWindow(w_GetDlgItem(h, 0x3021), on); }
static bool sheet_apply(HWND h, Sheet *s, bool close) {
	if (s->cur >= 0 && page_notify(h, s->p[s->cur].hwnd, -201, 0)) return false; // PSN_KILLACTIVE
	for (int i = 0; i < s->n && win_of(h); i++) {
		if (!s->p[i].hwnd) continue;
		LRESULT r = page_notify(h, s->p[i].hwnd, -202, close); // PSN_APPLY
		if (r == 1 || r == 2) { if (win_of(h)) sheet_show(h, s, i); return false; }
	}
	if (win_of(h)) sheet_dirty(h, s, false);
	return true;
}
static intptr_t WINAPI sheet_proc(HWND h, unsigned m, WPARAM wp, LPARAM lp) {
	Win *w = win_of(h);
	Sheet *s = w ? dlg_of(w)->sheet : NULL;
	if (!s) return 0;
	LRESULT res = 0;
	switch (m) {
	case 0x4e: {
		const NmHdr *n = (const void *)lp;
		if (n->from != s->tabs) return 0;
		if (n->code == -552) res = s->cur >= 0 ? page_notify(h, s->p[s->cur].hwnd, -201, 0) : 0;
		else if (n->code == -551) sheet_show(h, s, msg_send(s->tabs, 0x130b, 0, 0, true));
		else return 0;
		break;
	}
	case 0x111: {
		int id = wp & 0xffff;
		if (id == 1) { if (sheet_apply(h, s, true) && win_of(h)) w_EndDialog(h, 1); }
		else if (id == 2) {
			if (s->cur >= 0 && page_notify(h, s->p[s->cur].hwnd, -209, 0)) return 1; // PSN_QUERYCANCEL
			for (int i = 0; i < s->n && win_of(h); i++) if (s->p[i].hwnd) page_notify(h, s->p[i].hwnd, -203, 0);
			if (win_of(h)) w_EndDialog(h, 0);
		} else if (id == 0x3021) sheet_apply(h, s, false);
		else if (id == 0x3023 || id == 0x3024) { // Precedent, Suivant
			int dir = id == 0x3023 ? -1 : 1;
			LRESULT r = page_notify(h, s->p[s->cur].hwnd, id == 0x3023 ? -206 : -207, 0);
			if (r != -1 && win_of(h)) sheet_show(h, s, s->cur + dir);
		} else if (id == 0x3025) { if (!page_notify(h, s->p[s->cur].hwnd, -208, 0) && win_of(h)) w_EndDialog(h, 1); }
		else return 0;
		return 1;
	}
	case 0x400 + 101: case 0x400 + 114: { // PSM_SETCURSEL, PSM_SETCURSELID
		int i = -1;
		for (int k = 0; k < s->n; k++) if (lp && (m == 0x400 + 114 ? (uintptr_t)s->p[k].def->tmpl == (uintptr_t)lp : s->p[k].hwnd == (HWND)lp)) i = k;
		sheet_show(h, s, i >= 0 ? i : (int)wp);
		res = 1;
		break;
	}
	case 0x400 + 104: sheet_dirty(h, s, true); break;           // PSM_CHANGED
	case 0x400 + 105: case 0x400 + 106: break;                // redemarrage
	case 0x400 + 107: w_SetDlgItemTextW(h, 2, u"Fermer"); break; // PSM_CANCELTOCLOSE
	case 0x400 + 108: for (int i = 0; i < s->n && !res; i++) if (s->p[i].hwnd) res = msg_send(s->p[i].hwnd, 0x400 + 108, wp, lp, true); break;
	case 0x400 + 109: sheet_dirty(h, s, false); break;          // PSM_UNCHANGED
	case 0x400 + 110: res = sheet_apply(h, s, false); break;    // PSM_APPLY
	case 0x400 + 111: w_SetWindowTextA(h, (const char *)lp); break;
	case 0x400 + 120: w_SetWindowTextW(h, (const wchar16 *)lp); break;
	case 0x400 + 112: { // PSM_SETWIZBUTTONS
		w_EnableWindow(w_GetDlgItem(h, 0x3023), (lp & 1) != 0);
		w_ShowWindow(w_GetDlgItem(h, 0x3024), lp & 4 ? 0 : 5);
		w_ShowWindow(w_GetDlgItem(h, 0x3025), lp & 4 ? 5 : 0);
		break;
	}
	case 0x400 + 113: { static const uint16_t id[] = {0x3023, 0x3024, 0x3025, 1, 0x3021, 2, 9}; if (wp < 7) post(h, 0x111, id[wp], 0); break; }
	case 0x400 + 116: res = s->tabs; break;
	case 0x400 + 118: res = s->cur >= 0 ? s->p[s->cur].hwnd : 0; break;
	default: return 0;
	}
	if (win_of(h)) memcpy(win_of(h)->extra, &res, sizeof res);
	return 1;
}
W(void *, CreatePropertySheetPageW, const PageDef *d) { return page_copy(d); }
W(void *, CreatePropertySheetPageA, const PageDef *d) { return page_copy(d); }
W(BOOL, DestroyPropertySheetPage, void *p) { free(p); return 1; }
static intptr_t property_sheet(const SheetDef *d, bool wide) {
	dialog_class();
	Sheet *s = calloc(1, sizeof *s);
	s->cur = -1;
	s->wide = wide;
	s->wizard = d->flags & 0x01002020; // PSH_WIZARD, WIZARD_LITE, AEROWIZARD
	char *titles[32];
	const uint8_t *at = d->pages;
	int mw = 160, mh = 60;
	for (unsigned i = 0; i < d->n && s->n < 32 && d->pages; i++) {
		const PageDef *src = d->flags & 8 ? (const PageDef *)at : ((PageDef *const *)d->pages)[i];
		if (d->flags & 8) at += src->size;
		Page *p = &s->p[s->n];
		p->def = page_copy(src);
		if (!page_template(p, wide, &titles[s->n])) { free(p->def); continue; }
		mw = imax(mw, DUX(p->cx)); mh = imax(mh, DUY(p->cy));
		s->n++;
	}
	intptr_t r = -1;
	char *caption = NULL;
	if (!s->n) goto end;
	if ((uintptr_t)d->caption >= 0x10000) caption = from_wide_arg(d->caption, wide);
	else if (d->caption) { int len; const wchar16 *t = res_string(d->inst ? module_at(d->inst) : exe_module, (uintptr_t)d->caption, &len); caption = calloc(1, 512); if (t) u16_to_u8(t, len, caption, 511); }
	if (d->flags & 1) { char *t; if (asprintf(&t, "Propriétés de %s", caption ? caption : "") > 0) free(caption), caption = t; }
	int tabs_h = s->wizard ? 0 : 32, W_ = mw + 24, H_ = 10 + tabs_h + mh + 58;
	HWND parent = box_parent(d->parent), h = win_create("#32770", caption ? caption : "", 0x00c80000, 0, 160, 90, W_, H_, parent, 0);
	Win *w = win_of(h);
	if (!w || !gui_on) { if (w) w_DestroyWindow(h); goto end; }
	DlgProc proc = sheet_proc;
	memcpy(w->extra + sizeof proc, &proc, sizeof proc);
	dlg_of(w)->sheet = s;
	s->px = 12; s->py = 10 + tabs_h + (s->wizard ? 0 : 4); s->pw = mw; s->ph = mh;
	if (!s->wizard) {
		s->tabs = win_create("SysTabControl32", "", 0x50010000, 0, 10, 8, mw + 4, tabs_h + 4, h, 0x3020);
		for (int i = 0; i < s->n; i++) {
			wchar16 *u = u16dup(titles[i]);
			struct { uint32_t mask, state, state_mask; void *text; int ntext, image; LPARAM data; } it = {1, 0, 0, u, 0, -1, 0};
			msg_send(s->tabs, 0x133e, i, (LPARAM)&it, true);
			free(u);
		}
	}
	int x = W_ - 12, y = H_ - 42;
	bool apply = !(d->flags & 0x80) && !s->wizard;
	if (apply) { x -= 96; win_create("button", "&Appliquer", 0x58010000, 0, x, y, 96, 30, h, 0x3021); x -= 8; }
	x -= 96; win_create("button", "Annuler", 0x50010000, 0, x, y, 96, 30, h, 2); x -= 8;
	if (s->wizard) {
		x -= 96;
		win_create("button", "&Suivant >", 0x50010001, 0, x, y, 96, 30, h, 0x3024);
		win_create("button", "&Terminer", 0x40010001, 0, x, y, 96, 30, h, 0x3025);
		x -= 104;
		win_create("button", "< &Précédent", 0x50010000, 0, x, y, 96, 30, h, 0x3023);
	} else { x -= 96; win_create("button", "OK", 0x50010001, 0, x, y, 96, 30, h, 1); }
	dlg_of(w)->defid = s->wizard ? 0x3024 : 1;
	if (d->flags & 0x100 && d->callback) ((int (WINAPI *)(HWND, unsigned, LPARAM))d->callback)(h, 1, 0); // PSCB_INITIALIZED
	unsigned start = (uintptr_t)d->start < (unsigned)s->n && !(d->flags & 0x40) ? (uintptr_t)d->start : 0;
	if (win_of(h)) sheet_show(h, s, start);
	if (!win_of(h)) goto end;
	if (d->flags & 0x400) { w_ShowWindow(h, 5); for (int i = 0; i < s->n; i++) free(titles[i]); free(caption); return h; }
	r = run_modal(h, parent) ? 1 : 0;
end:
	for (int i = 0; i < s->n; i++) { free(s->p[i].def); free(titles[i]); }
	free(s);
	free(caption);
	return r;
}
W(intptr_t, PropertySheetW, const SheetDef *d) { return property_sheet(d, true); }
W(intptr_t, PropertySheetA, const SheetDef *d) { return property_sheet(d, false); }

// --- TaskDialog (comctl32 6) : titre, consigne, texte, boutons et case a cocher ; ni choix radio ni volet deroulant ------
#pragma pack(push, 1)
typedef struct { int id; const wchar16 *text; } TaskButton;
typedef struct {
	uint32_t size; HWND parent; void *inst; uint32_t flags, common; const wchar16 *title, *icon, *main, *content;
	uint32_t n; const TaskButton *buttons; int def; uint32_t nradio; const TaskButton *radios; int radio;
	const wchar16 *verify, *expanded, *show, *hide, *footer_icon, *footer; void *callback; intptr_t data; uint32_t width;
} TaskConfig;
#pragma pack(pop)
_Static_assert(sizeof(TaskConfig) == (sizeof(void *) == 8 ? 160 : 96), "TASKDIALOGCONFIG");
static char *task_text(void *inst, const wchar16 *s) { // chaine, ou numero dans les ressources
	if (!s) return strdup("");
	if ((uintptr_t)s >= 0x10000) return u8dup(s);
	int n = 0;
	const wchar16 *r = inst ? res_string(module_at(inst), (uintptr_t)s, &n) : NULL;
	char *o = calloc(1, n * 3 + 1);
	if (r) u16_to_u8(r, n, o, n * 3);
	return o;
}
W(long, TaskDialogIndirect, const TaskConfig *c, int *button, int *radio, BOOL *verify) {
	if (!c || c->size != sizeof *c || c->n > 12) return (long)0x80070057;
	bool fr = (nls_user_lcid() & 0x3ff) == 0x0c;
	static const struct { uint32_t bit; int id; const char *fr, *en; } common[] = {{1, 1, "OK", "OK"}, {2, 6, "&Oui", "&Yes"}, {4, 7, "&Non", "&No"}, {0x10, 4, "Réessayer", "&Retry"}, {8, 2, "Annuler", "Cancel"}, {0x20, 8, "Fermer", "&Close"}};
	int id[20], n = 0, def = 0;
	char *label[20];
	for (uint32_t i = 0; i < c->n; i++) {
		id[n] = c->buttons[i].id; label[n] = task_text(c->inst, c->buttons[i].text);
		char *nl = strchr(label[n], '\n'); // lien de commande : la note en dessous n'est pas montree
		if (nl) *nl = 0;
		n++;
	}
	for (int i = 0; i < 6; i++) if (c->common & common[i].bit) { id[n] = common[i].id; label[n++] = strdup(fr ? common[i].fr : common[i].en); }
	if (!n) { id[0] = 1; label[n++] = strdup("OK"); }
	for (int i = 0; i < n; i++) if (id[i] == c->def) def = i;
	char *title = task_text(c->inst, c->title), *head = task_text(c->inst, c->main), *body = task_text(c->inst, c->content), *check = c->verify ? task_text(c->inst, c->verify) : NULL, *text = NULL;
	if (asprintf(&text, "%s%s%s", head, *head && *body ? "\n\n" : "", body) < 0) text = strdup(body);
	BOOL checked = !!(c->flags & 0x100);
	w_GetDesktopWindow();
	int r = run_box(box_parent(c->parent), text, *title ? title : "passerelle", n, id, (const char *const *)label, def, check, &checked);
	if (button) *button = r;
	if (radio) *radio = c->radio;
	if (verify) *verify = checked;
	for (int i = 0; i < n; i++) free(label[i]);
	free(title); free(head); free(body); free(check); free(text);
	return 0;
}
EXPORT("comctl32#345", w_TaskDialogIndirect)
W(long, TaskDialog, HWND parent, void *inst, const wchar16 *title, const wchar16 *main, const wchar16 *content, DWORD common, const wchar16 *icon, int *button) {
	TaskConfig c = {.size = sizeof c, .parent = parent, .inst = inst, .common = common, .title = title, .icon = icon, .main = main, .content = content};
	return w_TaskDialogIndirect(&c, button, NULL, NULL);
}
EXPORT("comctl32#344", w_TaskDialog)
