// Controles communs de comctl32 : bandeaux (ReBar), liste deroulante a images (ComboBoxEx), onglets,
// fleches (UpDown), curseur (TrackBar), bulles d'aide et date.
#include "wnd.h"
#include <time.h>

static LRESULT notify(Win *w, int code, void *n) { // n commence par un NMHDR
	if (!w->parent && !w->owner) return 0;
	*(NmHdr *)n = (NmHdr){w->h, w->id, code};
	return msg_send(w->parent ? w->parent->h : w->owner->h, 0x4e, w->id, (LPARAM)n, true);
}
static LRESULT forward(Win *w, unsigned m, WPARAM wp, LPARAM lp) { return w->parent ? msg_send(w->parent->h, m, wp, lp, true) : 0; }
static void chevron(float cx, float cy, int way, uint32_t c) { // 0 bas, 1 haut, 2 gauche, 3 droite
	if (way < 2) { float s = way ? -1 : 1; line(cx - 3.5f, cy - 1.5f * s, cx, cy + 2 * s, 1.3f, c); line(cx, cy + 2 * s, cx + 3.5f, cy - 1.5f * s, 1.3f, c); }
	else { float s = way == 2 ? -1 : 1; line(cx - 1.5f * s, cy - 3.5f, cx + 2 * s, cy, 1.3f, c); line(cx + 2 * s, cy, cx - 1.5f * s, cy + 3.5f, 1.3f, c); }
}

// --- bandeaux ----------------------------------------------------------------------------------------------------
typedef struct {
	uint32_t size, mask, style, fg, bg;
	void *text; unsigned cch; int image;
	HWND child;
	unsigned cx_min, cy_min, cx;
	void *back;
	unsigned id, cy_child, cy_max, cy_step, cx_ideal;
	LPARAM data;
	unsigned cx_header;
} BandInfo;
typedef struct { uint32_t style, id; HWND child; int cx_min, cy_min, cx, cy_child, cx_ideal, head; LPARAM data; char *text; Rect r; } Band;
typedef struct { Band *b; int n, height, last; bool busy; void *images; } Rebar;
static int band_head(Win *w, const Band *b) { return b->head ? b->head : b->text && *b->text ? text_w(font_of(w), control_font_size(w), b->text) + 14 : 2; }
static void rebar_layout(Win *w, Rebar *rb) {
	if (rb->busy) return;
	rb->busy = true;
	HWND h = w->h;
	int cw, ch;
	win_client(w, &cw, &ch);
	if (w->parent && !(w->style & 0xc)) win_client(w->parent, &cw, &ch);
	int y = 0, i = 0;
	while (i < rb->n) {
		if (rb->b[i].style & 8) { rb->b[i++].r = rect(0, 0, 0, 0); continue; }
		int j = i, used = 0, high = 0;
		for (; j < rb->n; j++) {
			Band *b = &rb->b[j];
			if (b->style & 8) continue;
			int need = band_head(w, b) + imax(b->cx_min, 24) + 4; // cx n'est qu'un souhait : seul le minimum fait passer a la ligne
			if (j > i && (b->style & 1 || used + need > cw)) break;
			used += need;
			int child = imax(b->cy_child, b->cy_min);
			Win *c = win_of(b->child);
			if (!child) child = c ? c->h_ : 20;
			high = imax(high, child);
		}
		int x = 0, lastvis = j - 1;
		while (lastvis > i && rb->b[lastvis].style & 8) lastvis--;
		for (int k = i; k < j; k++) {
			Band *b = &rb->b[k];
			if (b->style & 8) { b->r = rect(0, 0, 0, 0); continue; }
			int width = k == lastvis ? cw - x : imin(cw - x, band_head(w, b) + imax(b->cx_min, b->cx ? b->cx : 40) + 4);
			b->r = rect(x, y, imax(0, width), high + 4);
			x += width;
		}
		y += high + 4;
		i = j;
	}
	rb->height = y;
	if (!(w->style & 0xc) && w->parent) w_MoveWindow(h, 0, w->style & 3 && (w->style & 3) == 3 ? ch - y : 0, cw, y, 1);
	else if (!(w->style & 4) && w->parent && w->h_ != y) w_MoveWindow(h, w->x, w->y, w->w, y, 1);
	for (int k = 0; (w = win_of(h)) && k < rb->n; k++) {
		Band *b = &rb->b[k];
		Win *c = win_of(b->child);
		if (!c) continue;
		if (b->style & 8) { w_ShowWindow(b->child, 0); continue; }
		int head = band_head(w, b), high = b->cy_child ? b->cy_child : b->cy_min ? b->cy_min : c->h_;
		if (c->cls->builtin == CL_COMBO || c->cls->builtin == CL_COMBOEX) high = 26;
		w_MoveWindow(b->child, b->r.x + head, b->r.y + (b->r.h - imin(high, b->r.h)) / 2, imax(0, b->r.w - head - 2), high, 1);
		if (win_of(b->child)) w_ShowWindow(b->child, 8);
	}
	rb->busy = false;
	if ((w = win_of(h))) {
		redraw(w);
		if (rb->height != rb->last) { rb->last = rb->height; NmHdr n; notify(w, -831, &n); } // RBN_HEIGHTCHANGE
	}
}
static void band_set(Band *b, const BandInfo *i, bool wide) {
	if (i->mask & 1) b->style = i->style;
	if (i->mask & 4) { free(b->text); b->text = i->text ? from_wide_arg(i->text, wide) : NULL; }
	if (i->mask & 0x10) b->child = i->child;
	if (i->mask & 0x20) { b->cx_min = i->cx_min; b->cy_min = i->cy_min; if (i->size >= offsetof(BandInfo, cy_max) && i->mask & 0x20) b->cy_child = i->cy_child == ~0u ? 0 : (int)i->cy_child; }
	if (i->mask & 0x40) b->cx = i->cx;
	if (i->mask & 0x100) b->id = i->id;
	if (i->mask & 0x200) b->cx_ideal = i->cx_ideal;
	if (i->mask & 0x400) b->data = i->data;
	if (i->mask & 0x800) b->head = i->cx_header;
}
static LRESULT WINAPI rebar_proc(HWND h, unsigned m, WPARAM wp, LPARAM lp) {
	Win *w = win_of(h);
	if (!w) return 0;
	Rebar *rb = w->ctl;
	if (!rb) rb = w->ctl = calloc(1, sizeof *rb);
	int i = (int)wp;
	bool in = i >= 0 && i < rb->n;
	switch (m) {
	case 0x0f: {
		Paint p;
		if (!paint_start(w, &p)) return 0;
		fill(p.r, C_FACE);
		for (int k = 0; k < rb->n; k++) {
			Band *b = &rb->b[k];
			if (b->style & 8) continue;
			if (b->text && *b->text) text(rect(p.r.x + b->r.x + 6, p.r.y + b->r.y, band_head(w, b) - 6, b->r.h), LEFT, font_of(w), control_font_size(w), C_TEXT, b->text);
			if (w->style & 0x400 && b->r.y) fill(rect(p.r.x, p.r.y + b->r.y, p.r.w, 1), C_LINE);
		}
		return 0;
	}
	case 0x14: return 1;
	case 0x05: rebar_layout(w, rb); return 0;
	case 0x401: case 0x40a: { // RB_INSERTBAND
		if (rb->n >= 64) return 0;
		rb->b = realloc(rb->b, (rb->n + 1) * sizeof *rb->b);
		int at = i < 0 || i > rb->n ? rb->n : i;
		memmove(rb->b + at + 1, rb->b + at, (rb->n - at) * sizeof *rb->b);
		rb->b[at] = (Band){0};
		rb->n++;
		band_set(&rb->b[at], (const BandInfo *)lp, m == 0x40a);
		if (win_of(rb->b[at].child)) { HWND c = rb->b[at].child; extern WINAPI HWND w_SetParent(HWND, HWND); w_SetParent(c, h); }
		if ((w = win_of(h))) rebar_layout(w, rb);
		return 1;
	}
	case 0x406: case 0x40b: if (!in) return 0; band_set(&rb->b[i], (const BandInfo *)lp, m == 0x40b); if (win_of(rb->b[i].child)) { extern WINAPI HWND w_SetParent(HWND, HWND); if (win_of(rb->b[i].child)->parent != w) w_SetParent(rb->b[i].child, h); } if ((w = win_of(h))) rebar_layout(w, rb); return 1;
	case 0x41c: case 0x41d: { // RB_GETBANDINFOW, A
		if (!in) return 0;
		BandInfo *o = (BandInfo *)lp;
		const Band *b = &rb->b[i];
		if (o->mask & 1) o->style = b->style;
		if (o->mask & 4 && o->text && o->cch) to_buffer(b->text ? b->text : "", o->text, o->cch, m == 0x41c);
		if (o->mask & 0x10) o->child = b->child;
		if (o->mask & 0x20) { o->cx_min = b->cx_min; o->cy_min = b->cy_min; if (o->size >= offsetof(BandInfo, cy_max)) o->cy_child = b->cy_child; }
		if (o->mask & 0x40) o->cx = b->r.w ? b->r.w : b->cx;
		if (o->mask & 0x100) o->id = b->id;
		if (o->mask & 0x200) o->cx_ideal = b->cx_ideal;
		if (o->mask & 0x400) o->data = b->data;
		return 1;
	}
	case 0x402: if (!in) return 0; free(rb->b[i].text); memmove(rb->b + i, rb->b + i + 1, (rb->n - i - 1) * sizeof *rb->b); rb->n--; rebar_layout(w, rb); return 1;
	case 0x404: return 1;
	case 0x409: if (!in) return 0; { Rect r = rb->b[i].r; *(WRect *)lp = (WRect){r.x, r.y, r.x + r.w, r.y + r.h}; } return 1;
	case 0x40c: return rb->n;
	case 0x40d: { int rows = 0, y = -1; for (int k = 0; k < rb->n; k++) if (!(rb->b[k].style & 8) && rb->b[k].r.y != y) { y = rb->b[k].r.y; rows++; } return rows; }
	case 0x40e: return in ? rb->b[i].r.h : 0;
	case 0x410: for (int k = 0; k < rb->n; k++) if (rb->b[k].id == (uint32_t)wp) return k; return -1;
	case 0x417: rebar_layout(w, rb); return 1;
	case 0x41b: return rb->height;
	case 0x41f: case 0x420: return 1;
	case 0x423: if (!in) return 0; rb->b[i].style = lp ? rb->b[i].style & ~8u : rb->b[i].style | 8; rebar_layout(w, rb); return 1;
	case 0x111: case 0x4e: case 0x114: case 0x115: case 0x2b: case 0x2c: case 0x133: case 0x134: case 0x135: case 0x138: return forward(w, m, wp, lp);
	case 0x30: w->font = (Gdi *)wp; redraw(w); return 0;
	case 0x31: return (LRESULT)w->font;
	case 0x82: for (int k = 0; k < rb->n; k++) free(rb->b[k].text); free(rb->b); free(rb); w->ctl = NULL; break;
	}
	return w_DefWindowProcW(h, m, wp, lp);
}

// --- liste deroulante a images (ComboBoxEx) ----------------------------------------------------------------------
typedef struct { uint32_t mask; intptr_t item; void *text; int ntext, image, selimage, overlay, indent; LPARAM data; } CbItem;
typedef struct { char *text; int image, selimage, indent; intptr_t data; } CbRow;
typedef struct { CbRow *it; int n, cur; void *images; HWND edit; uint32_t ex; bool hot, editing, changed; } Cbx;
static void cbx_place(Win *w, Cbx *c) {
	if (!c->edit) return;
	int cw, ch, ix = 0, iy = 0;
	win_client(w, &cw, &ch);
	if (c->images) w_ImageList_GetIconSize(c->images, &ix, &iy);
	int left = ix ? ix + 12 : 6;
	w_MoveWindow(c->edit, left, 3, imax(0, cw - left - 24), 20, 1);
}
static void cbx_text(Win *w, Cbx *c, const char *s) {
	free(w->text);
	w->text = strdup(s);
	Win *e = c->edit ? win_of(c->edit) : NULL;
	if (e) { free(e->text); e->text = strdup(s); redraw(e); }
	redraw(w);
}
static void cbx_pick(Win *w, Cbx *c, int i) { c->cur = i; c->changed = false; if (i >= 0 && i < c->n) cbx_text(w, c, c->it[i].text); else cbx_text(w, c, ""); }
static bool cbx_end(Win *w, Cbx *c, int why) { // CBEN_ENDEDIT
	HWND h = w->h;
	struct { NmHdr hdr; int changed, sel; wchar16 text[260]; int why; } n = {{0}, c->changed, c->cur, {0}, why};
	Win *e = c->edit ? win_of(c->edit) : NULL;
	to_buffer(e ? e->text : w->text, n.text, 260, true);
	bool wide = w->parent && w->parent->wide;
	struct { NmHdr hdr; int changed, sel; char text[260]; int why; } a = {{0}, c->changed, c->cur, {0}, why};
	if (!wide) to_buffer(e ? e->text : w->text, a.text, 260, false);
	LRESULT r = notify(w, wide ? -806 : -805, wide ? (void *)&n : (void *)&a);
	if (win_of(h)) { c->editing = false; c->changed = false; }
	return r != 0;
}
bool cbx_edit_key(Win *edit, int vk) {
	Win *w = edit->parent;
	if (!w || w->cls->builtin != CL_COMBOEX || !w->ctl || (vk != 13 && vk != 27)) return false;
	cbx_end(w, w->ctl, vk == 13 ? 2 : 3);
	return true;
}
static void cbx_drop(Win *w, Cbx *c) {
	HWND h = w->h;
	notify_parent(w, 7);
	if (!(w = win_of(h))) return;
	Menu menu = {0};
	menu.n = imin(c->n, 200);
	menu.it = calloc(menu.n + 1, sizeof *menu.it);
	menu.popup = true;
	for (int i = 0; i < menu.n; i++) menu.it[i] = (MenuItem){.text = c->it[i].text, .id = i + 1, .flags = i == c->cur ? 0x80000000u : 0, .list = c->images, .image = c->it[i].image, .indent = c->it[i].indent};
	int x, y, cw, ch;
	win_abs(w, &x, &y);
	win_client(w, &cw, &ch);
	menu.min_w = cw;
	int r = menu.n ? (int)menu_track(&menu, w, x, y + 27, 0x100 | 0x80) - 1 : -1;
	free(menu.it);
	if (!(w = win_of(h))) return;
	if (r >= 0 && r < c->n) {
		cbx_pick(w, c, r);
		c->changed = true;
		notify_parent(w, 9);
		if (win_of(h)) notify_parent(w, 1);
		if (win_of(h)) cbx_end(w, c, 4);
	}
	if (win_of(h)) notify_parent(w, 8);
}
static LRESULT WINAPI cbx_proc(HWND h, unsigned m, WPARAM wp, LPARAM lp) {
	Win *w = win_of(h);
	if (!w) return 0;
	Cbx *c = w->ctl;
	if (!c) { c = w->ctl = calloc(1, sizeof *c); c->cur = -1; }
	int i = (int)wp;
	bool in = i >= 0 && i < c->n;
	switch (m) {
	case 1: {
		w->h_ = 26;
		if ((w->style & 3) != 3) {
			HWND e = win_create("edit", "", 0x50000080, 0, 6, 3, 10, 20, h, 1001);
			if ((w = win_of(h))) { c->edit = e; cbx_place(w, c); }
		}
		return 0;
	}
	case 0x05: if (w->h_ != 26) w->h_ = 26; cbx_place(w, c); return 0;
	case 0x0f: {
		Paint p;
		if (!paint_start(w, &p)) return 0;
		Rect r = p.r;
		bool focus = focus_win && (focus_win == w || focus_win->parent == w);
		fill(r, C_FACE);
		fill_round(r, 4, C_ALL, C_EDGE);
		fill_round(inset(r, 1), 3, C_ALL, c->hot && !c->edit ? 0xfff6f6f6 : C_FIELD);
		if (focus) fill(rect(r.x + 2, r.y + r.h - 2, r.w - 4, 2), C_ACCENT);
		int ix = 0, iy = 0;
		if (c->images) w_ImageList_GetIconSize(c->images, &ix, &iy);
		if (!c->edit) text(rect(r.x + (ix ? ix + 12 : 8), r.y, imax(0, r.w - 34 - ix), r.h), LEFT, font_of(w), control_font_size(w), C_TEXT, w->text);
		chevron(r.x + r.w - 13, r.y + r.h / 2.0f, 0, C_TEXT);
		if (ix && c->cur >= 0 && c->cur < c->n && c->it[c->cur].image >= 0) {
			DC *d = win_dc(w);
			w_ImageList_Draw(c->images, c->it[c->cur].image, d, 6, (r.h - iy) / 2, 1);
			dc_free(d);
		}
		return 0;
	}
	case 0x14: return 1;
	case 0x200: if (!c->hot) { c->hot = true; redraw(w); } return 0;
	case 0x2a3: c->hot = false; redraw(w); return 0;
	case 0x87: return 0x81;
	case 0x201: case 0x203: { int cw, ch; win_client(w, &cw, &ch); if (!c->edit) w_SetFocus(h); if (win_of(h) && (!c->edit || (int16_t)lp >= cw - 24)) cbx_drop(win_of(h), c); return 0; }
	case 0x100: if ((wp == 0x26 || wp == 0x28) && c->n) { cbx_pick(w, c, iclamp(c->cur + (wp == 0x26 ? -1 : 1), 0, c->n - 1)); notify_parent(w, 1); } return 0;
	case 0x401: case 0x40b: { // CBEM_INSERTITEM
		const CbItem *v = (const CbItem *)lp;
		if (c->n >= 4096) return -1;
		c->it = realloc(c->it, (c->n + 1) * sizeof *c->it);
		int at = v->item < 0 || v->item > c->n ? c->n : (int)v->item;
		memmove(c->it + at + 1, c->it + at, (c->n - at) * sizeof *c->it);
		c->it[at] = (CbRow){v->mask & 1 && v->text && (intptr_t)v->text != -1 ? from_wide_arg(v->text, m == 0x40b) : strdup(""), v->mask & 2 ? v->image : -1, v->mask & 4 ? v->selimage : -1, v->mask & 0x10 ? v->indent : 0, v->mask & 0x20 ? v->data : 0};
		c->n++;
		if (c->cur >= at) c->cur++;
		return at;
	}
	case 0x143: case 0x14a: { c->it = realloc(c->it, (c->n + 1) * sizeof *c->it); c->it[c->n] = (CbRow){from_wide_arg((const void *)lp, true), -1, -1, 0, 0}; return c->n++; }
	case 0x405: case 0x40c: { // CBEM_SETITEM
		const CbItem *v = (const CbItem *)lp;
		if (v->item == -1) { if (v->mask & 1) { char *t = from_wide_arg(v->text, m == 0x40c); cbx_text(w, c, t); free(t); } return 1; }
		if (v->item < 0 || v->item >= c->n) return 0;
		CbRow *r = &c->it[v->item];
		if (v->mask & 1) { free(r->text); r->text = from_wide_arg(v->text, m == 0x40c); }
		if (v->mask & 2) r->image = v->image;
		if (v->mask & 4) r->selimage = v->selimage;
		if (v->mask & 0x10) r->indent = v->indent;
		if (v->mask & 0x20) r->data = v->data;
		redraw(w);
		return 1;
	}
	case 0x404: case 0x40d: { // CBEM_GETITEM
		CbItem *v = (CbItem *)lp;
		bool cur = v->item == -1;
		if (!cur && (v->item < 0 || v->item >= c->n)) return 0;
		const CbRow *r = cur ? NULL : &c->it[v->item];
		if (v->mask & 1 && v->text && v->ntext > 0) { Win *e = c->edit ? win_of(c->edit) : NULL; to_buffer(r ? r->text : e ? e->text : w->text, v->text, v->ntext, m == 0x40d); }
		if (r) { if (v->mask & 2) v->image = r->image; if (v->mask & 4) v->selimage = r->selimage; if (v->mask & 0x10) v->indent = r->indent; if (v->mask & 0x20) v->data = r->data; }
		return 1;
	}
	case 0x402: { void *old = c->images; c->images = (void *)lp; cbx_place(w, c); redraw(w); return (LRESULT)old; }
	case 0x403: return (LRESULT)c->images;
	case 0x406: return h;
	case 0x407: return c->edit;
	case 0x408: case 0x40e: { uint32_t old = c->ex; c->ex = lp; return old; }
	case 0x409: return c->ex;
	case 0x40a: return c->changed;
	case 0x144: if (!in) return -1; free(c->it[i].text); memmove(c->it + i, c->it + i + 1, (c->n - i - 1) * sizeof *c->it); c->n--; if (c->cur == i) c->cur = -1; else if (c->cur > i) c->cur--; return c->n;
	case 0x14b: for (int k = 0; k < c->n; k++) free(c->it[k].text); c->n = 0; c->cur = -1; cbx_text(w, c, ""); return 0;
	case 0x141: if (c->edit) msg_send(c->edit, 0xc5, wp, 0, true); return 1;
	case 0x142: if (c->edit) msg_send(c->edit, 0xb1, (int16_t)lp, (int16_t)(lp >> 16), true); return 1;
	case 0x146: return c->n;
	case 0x147: return c->cur;
	case 0x148: if (!in) return -1; return to_buffer(c->it[i].text, (void *)lp, 1 << 12, true);
	case 0x149: return in ? u8_to_u16(c->it[i].text, strlen(c->it[i].text), NULL, 0) : -1;
	case 0x14c: case 0x158: { char *t = from_wide_arg((const void *)lp, true); int r = -1; for (int k = 0; k < c->n && r < 0; k++) if (m == 0x158 ? !strcasecmp(c->it[k].text, t) : !strncasecmp(c->it[k].text, t, strlen(t))) r = k; free(t); return r; }
	case 0x14e: cbx_pick(w, c, in ? i : -1); return in ? i : -1;
	case 0x14f: if (wp) post(h, 0x400 + 99, 0, 0); return 1;
	case 0x400 + 99: cbx_drop(w, c); return 0;
	case 0x150: return in ? (LRESULT)c->it[i].data : -1;
	case 0x151: if (!in) return -1; c->it[i].data = lp; return 0;
	case 0x154: return 20;
	case 0x157: return 0;
	case 0x0c: { char *t = from_wide_arg((const void *)lp, true); cbx_text(w, c, t); free(t); c->cur = -1; return 1; }
	case 0x0d: { Win *e = c->edit ? win_of(c->edit) : NULL; return to_buffer(e ? e->text : w->text, (void *)lp, wp, true); }
	case 0x0e: { Win *e = c->edit ? win_of(c->edit) : NULL; const char *s = e ? e->text : w->text; return u8_to_u16(s, strlen(s), NULL, 0); }
	case 0x111: {
		if ((HWND)lp != c->edit) return forward(w, m, wp, lp);
		int code = wp >> 16;
		Win *e = win_of(c->edit);
		if (code == 0x300 && e) { free(w->text); w->text = strdup(e->text); c->changed = true; c->cur = -1; redraw(w); notify_parent(w, 5); }
		else if (code == 0x100) { redraw(w); notify_parent(w, 3); if (win_of(h) && !c->editing) { c->editing = true; NmHdr n; notify(win_of(h), -804, &n); } } // CBEN_BEGINEDIT
		else if (code == 0x200) { redraw(w); if (c->editing) cbx_end(w, c, 1); if ((w = win_of(h))) notify_parent(w, 4); }
		return 0;
	}
	case 7: if (c->edit) w_SetFocus(c->edit); else { redraw(w); notify_parent(w, 3); } return 0;
	case 8: redraw(w); if (!c->edit) notify_parent(w, 4); return 0;
	case 0x0a: redraw(w); if (c->edit) w_EnableWindow(c->edit, wp); return 0;
	case 0x30: w->font = (Gdi *)wp; if (c->edit) msg_send(c->edit, 0x30, wp, lp, true); redraw(w); return 0;
	case 0x31: return (LRESULT)w->font;
	case 0x82: for (int k = 0; k < c->n; k++) free(c->it[k].text); free(c->it); free(c); w->ctl = NULL; break;
	}
	return w_DefWindowProcW(h, m, wp, lp);
}

// --- onglets -----------------------------------------------------------------------------------------------------
typedef struct { uint32_t mask, state, state_mask; void *text; int ntext, image; LPARAM data; } TcItem;
typedef struct { char *text; int image; LPARAM data; Rect r; } Tab;
typedef struct { Tab *it; int n, cur, hot, focus, rows, minw, fixw, fixh, padx; void *images; } Tabs;
static void tab_layout(Win *w, Tabs *t) {
	int cw, ch, x = 2, y = 2, ix = 0, iy = 0;
	win_client(w, &cw, &ch);
	if (t->images) w_ImageList_GetIconSize(t->images, &ix, &iy);
	int high = t->fixh ? t->fixh : imax(28, iy + 8);
	t->rows = 1;
	for (int i = 0; i < t->n; i++) {
		Tab *it = &t->it[i];
		int wide = w->style & 0x400 && t->fixw ? t->fixw : imax(t->minw ? t->minw : 48, text_w(font_of(w), control_font_size(w), it->text) + (it->image >= 0 && ix ? ix + 6 : 0) + 2 * (t->padx ? t->padx : 11));
		if (w->style & 0x200 && x + wide > cw - 2 && x > 2) { x = 2; y += high; t->rows++; }
		it->r = rect(x, y, wide, high);
		x += wide + 2;
	}
}
static void tab_select(Win *w, Tabs *t, int i, bool ask) {
	if (i < 0 || i >= t->n || i == t->cur) return;
	HWND h = w->h;
	NmHdr n;
	if (ask && notify(w, -552, &n)) return; // TCN_SELCHANGING
	if (!(w = win_of(h))) return;
	t->cur = t->focus = i;
	redraw(w);
	if (ask) notify(w, -551, &n);
}
static void tab_set(Tab *it, const TcItem *v, bool wide) {
	if (v->mask & 1) { free(it->text); it->text = from_wide_arg(v->text, wide); }
	if (v->mask & 2) it->image = v->image;
	if (v->mask & 8) it->data = v->data;
}
static LRESULT WINAPI tab_proc(HWND h, unsigned m, WPARAM wp, LPARAM lp) {
	Win *w = win_of(h);
	if (!w) return 0;
	Tabs *t = w->ctl;
	if (!t) { t = w->ctl = calloc(1, sizeof *t); t->cur = t->hot = -1; }
	int i = (int)wp, x = (int16_t)lp, y = (int16_t)(lp >> 16);
	bool in = i >= 0 && i < t->n;
	switch (m) {
	case 0x0f: {
		tab_layout(w, t);
		Paint p;
		if (!paint_start(w, &p)) return 0;
		Rect r = p.r;
		int top = t->n ? t->it[t->n - 1].r.y + t->it[t->n - 1].r.h + 2 : 30, size = control_font_size(w), font = font_of(w), ix = 0, iy = 0;
		if (t->images) w_ImageList_GetIconSize(t->images, &ix, &iy);
		fill(rect(r.x, r.y, r.w, top), C_FACE);
		fill(rect(r.x, r.y + top - 1, r.w, 1), C_LINE);
		for (int k = 0; k < t->n; k++) {
			Tab *it = &t->it[k];
			Rect c = rect(r.x + it->r.x, r.y + it->r.y, it->r.w, it->r.h);
			bool sel = k == t->cur;
			if (k == t->hot && !sel) fill_round(inset(c, 1), 4, C_ALL, C_HOVER);
			if (sel) fill_round(rect(c.x, c.y, c.w, c.h), 5, C_TL | C_TR, C_FIELD);
			int at = c.x + (it->image >= 0 && ix ? 8 : 0);
			if (it->image >= 0 && ix) {
				DC *d = win_dc(w);
				w_ImageList_Draw(t->images, it->image, d, at - r.x, c.y - r.y + (c.h - iy) / 2, 1);
				dc_free(d);
				if (!paint_start(w, &p)) return 0;
				at += ix;
			}
			char label[256];
			strip_amp(it->text, label, sizeof label);
			text(rect(at, c.y, c.x + c.w - at, c.h), CENTER, font, size, sel ? C_TEXT : 0xff5c5c5c, label);
			if (sel) fill_round(rect(c.x + c.w / 2 - 10, c.y + c.h - 2, 20, 3), 1, C_ALL, C_ACCENT);
		}
		return 0;
	}
	case 0x14: return 1;
	case 0x87: return 0x01;
	case 0x200: { int k = -1; for (int j = 0; j < t->n; j++) if (inside(t->it[j].r, x, y)) k = j; if (k != t->hot) { t->hot = k; redraw(w); } return 0; }
	case 0x2a3: if (t->hot >= 0) { t->hot = -1; redraw(w); } return 0;
	case 0x201: tab_layout(w, t); for (int j = 0; j < t->n; j++) if (inside(t->it[j].r, x, y)) { if (!(w->style & 0x8000)) w_SetFocus(h); if ((w = win_of(h))) tab_select(w, t, j, true); break; } return 0;
	case 0x100: if (wp == 0x25 || wp == 0x27) tab_select(w, t, iclamp(t->cur + (wp == 0x25 ? -1 : 1), 0, t->n - 1), true); return 0;
	case 0x1302: return (LRESULT)t->images;
	case 0x1303: { void *old = t->images; t->images = (void *)lp; redraw(w); return (LRESULT)old; }
	case 0x1304: return t->n;
	case 0x1307: case 0x133e: { // TCM_INSERTITEM
		if (t->n >= 256) return -1;
		t->it = realloc(t->it, (t->n + 1) * sizeof *t->it);
		int at = i < 0 || i > t->n ? t->n : i;
		memmove(t->it + at + 1, t->it + at, (t->n - at) * sizeof *t->it);
		t->it[at] = (Tab){strdup(""), -1, 0, {0, 0, 0, 0}};
		tab_set(&t->it[at], (const TcItem *)lp, m == 0x133e);
		t->n++;
		if (t->cur < 0) t->cur = t->focus = 0; else if (t->cur >= at && t->n > 1) t->cur++;
		redraw(w);
		return at;
	}
	case 0x1306: case 0x133d: if (!in) return 0; tab_set(&t->it[i], (const TcItem *)lp, m == 0x133d); redraw(w); return 1;
	case 0x1305: case 0x133c: {
		if (!in) return 0;
		TcItem *v = (TcItem *)lp;
		if (v->mask & 1 && v->text && v->ntext > 0) to_buffer(t->it[i].text, v->text, v->ntext, m == 0x133c);
		if (v->mask & 2) v->image = t->it[i].image;
		if (v->mask & 8) v->data = t->it[i].data;
		return 1;
	}
	case 0x1308: if (!in) return 0; free(t->it[i].text); memmove(t->it + i, t->it + i + 1, (t->n - i - 1) * sizeof *t->it); t->n--; if (t->cur >= t->n) t->cur = t->n - 1; t->hot = -1; redraw(w); return 1;
	case 0x1309: for (int k = 0; k < t->n; k++) free(t->it[k].text); t->n = 0; t->cur = -1; redraw(w); return 1;
	case 0x130a: if (!in) return 0; tab_layout(w, t); { Rect r = t->it[i].r; *(WRect *)lp = (WRect){r.x, r.y, r.x + r.w, r.y + r.h}; } return 1;
	case 0x130b: return t->cur;
	case 0x130c: { int old = t->cur; if (in) { t->cur = t->focus = i; redraw(w); } return old; }
	case 0x130d: { struct { Point pt; unsigned flags; } *q = (void *)lp; tab_layout(w, t); for (int k = 0; k < t->n; k++) if (inside(t->it[k].r, q->pt.x, q->pt.y)) { q->flags = 6; return k; } q->flags = 1; return -1; }
	case 0x1328: { // TCM_ADJUSTRECT
		tab_layout(w, t);
		WRect *r = (WRect *)lp;
		int top = t->n ? t->it[t->n - 1].r.y + t->it[t->n - 1].r.h + 2 : 30, s = wp ? -1 : 1;
		r->left += 2 * s; r->right -= 2 * s; r->top += top * s; r->bottom -= 2 * s;
		return 0;
	}
	case 0x1329: { int old = (uint16_t)t->fixw | (uint32_t)(uint16_t)t->fixh << 16; t->fixw = x; t->fixh = y; redraw(w); return old; }
	case 0x132b: t->padx = x; redraw(w); return 0;
	case 0x132c: tab_layout(w, t); return t->rows;
	case 0x132f: return t->focus;
	case 0x1330: tab_select(w, t, i, true); return 0;
	case 0x1331: { int old = t->minw; t->minw = (int)lp < 0 ? 0 : (int)lp; return old; }
	case 7: case 8: redraw(w); return 0;
	case 0x05: redraw(w); return 0;
	case 0x30: w->font = (Gdi *)wp; redraw(w); return 0;
	case 0x31: return (LRESULT)w->font;
	case 0x82: for (int k = 0; k < t->n; k++) free(t->it[k].text); free(t->it); free(t); w->ctl = NULL; break;
	}
	return w_DefWindowProcW(h, m, wp, lp);
}

// --- fleches (UpDown) --------------------------------------------------------------------------------------------
typedef struct { int lo, hi, pos, base, down, hot, repeats; HWND buddy; } UpDown;
static bool horizontal(const Win *w) { return w->style & 0x40; }
static void buddy_write(Win *w, UpDown *u) {
	if (!(w->style & 2) || !win_of(u->buddy)) return;
	char t[32];
	if (u->base == 16) snprintf(t, sizeof t, "0x%04X", u->pos);
	else if (!(w->style & 0x80) && (u->pos >= 1000 || u->pos <= -1000)) snprintf(t, sizeof t, "%d %03d", u->pos / 1000, abs(u->pos % 1000));
	else snprintf(t, sizeof t, "%d", u->pos);
	wchar16 *s = u16dup(t);
	msg_send(u->buddy, 0x0c, 0, (LPARAM)s, true);
	free(s);
}
static void buddy_read(const Win *w, UpDown *u) {
	Win *b = w->style & 2 ? win_of(u->buddy) : NULL;
	if (!b) return;
	char t[32];
	int k = 0;
	for (const char *p = b->text; *p && k < 31; p++) if (*p != ' ') t[k++] = *p;
	t[k] = 0;
	char *end;
	long v = strtol(t, &end, u->base);
	if (end != t && !*end) u->pos = v;
}
static void buddy_attach(Win *w, UpDown *u, HWND b) {
	u->buddy = b;
	Win *bw = win_of(b);
	if (!bw || !(w->style & 0xc) || bw->parent != w->parent) return;
	int width = 18;
	if (w->style & 4) { w_MoveWindow(b, bw->x, bw->y, imax(0, bw->w - width), bw->h_, 1); if ((bw = win_of(b))) w_MoveWindow(w->h, bw->x + bw->w, bw->y, width, bw->h_, 1); }
	else { w_MoveWindow(b, bw->x + width, bw->y, imax(0, bw->w - width), bw->h_, 1); if ((bw = win_of(b))) w_MoveWindow(w->h, bw->x - width, bw->y, width, bw->h_, 1); }
}
static void updown_step(Win *w, UpDown *u, int dir) {
	HWND h = w->h;
	buddy_read(w, u);
	int delta = (u->lo > u->hi ? -dir : dir) * (u->repeats > 20 ? 5 : 1);
	struct { NmHdr hdr; int pos, delta; } n = {{0}, u->pos, delta};
	if (notify(w, -722, &n)) return;
	if (!(w = win_of(h))) return;
	int lo = imin(u->lo, u->hi), hi = imax(u->lo, u->hi);
	int64_t v = (int64_t)u->pos + n.delta;
	if (v > hi) v = w->style & 1 ? lo : hi;
	if (v < lo) v = w->style & 1 ? hi : lo;
	u->pos = v;
	buddy_write(w, u);
	if ((w = win_of(h))) forward(w, horizontal(w) ? 0x114 : 0x115, 4 | (uint32_t)(uint16_t)u->pos << 16, h);
}
static LRESULT WINAPI updown_proc(HWND h, unsigned m, WPARAM wp, LPARAM lp) {
	Win *w = win_of(h);
	if (!w) return 0;
	UpDown *u = w->ctl;
	if (!u) { u = w->ctl = calloc(1, sizeof *u); u->lo = 100; u->base = 10; }
	int cw, ch, x = (int16_t)lp, y = (int16_t)(lp >> 16);
	win_client(w, &cw, &ch);
	int part = horizontal(w) ? (x < cw / 2 ? -1 : 1) : (y < ch / 2 ? 1 : -1);
	switch (m) {
	case 1: if (w->style & 0x10 && w->parent) { Win *prev = NULL; for (Win *c = w->parent->child; c && c != w; c = c->next) prev = c; if (prev) buddy_attach(w, u, prev->h); } return 0;
	case 0x0f: {
		Paint p;
		if (!paint_start(w, &p)) return 0;
		Rect r = p.r;
		fill(r, C_FACE);
		for (int d = -1; d <= 1; d += 2) {
			Rect b = horizontal(w) ? rect(r.x + (d > 0 ? r.w / 2 : 0), r.y, r.w / 2, r.h) : rect(r.x, r.y + (d > 0 ? 0 : r.h / 2), r.w, d > 0 ? r.h / 2 : r.h - r.h / 2);
			fill_round(inset(b, 1), 3, C_ALL, u->down == d ? C_PRESS : u->hot == d ? C_HOVER : C_FIELD);
			chevron(b.x + b.w / 2.0f, b.y + b.h / 2.0f, horizontal(w) ? (d < 0 ? 2 : 3) : (d > 0 ? 1 : 0), DISABLED(w) ? C_DIM : C_TEXT);
		}
		return 0;
	}
	case 0x14: return 1;
	case 0x201: case 0x203: if (DISABLED(w)) return 0; u->down = part; u->repeats = 0; w_SetCapture(h); updown_step(w, u, part); if ((w = win_of(h))) { redraw(w); set_timer(h, 1, 400); } return 0;
	case 0x113: if (u->down) { u->repeats++; set_timer(h, 1, 60); updown_step(w, u, u->down); } return 0;
	case 0x202: if (u->down) { u->down = 0; kill_timer(h, 1); w_ReleaseCapture(); if ((w = win_of(h))) { redraw(w); forward(w, horizontal(w) ? 0x114 : 0x115, 8 | (uint32_t)(uint16_t)u->pos << 16, h); } } return 0;
	case 0x200: if (u->hot != part) { u->hot = part; redraw(w); } return 0;
	case 0x2a3: u->hot = 0; redraw(w); return 0;
	case 0x465: u->hi = (int16_t)lp; u->lo = (int16_t)(lp >> 16); return 0;
	case 0x466: return (uint16_t)u->hi | (uint32_t)(uint16_t)u->lo << 16;
	case 0x467: case 0x471: { int old = u->pos, v = m == 0x467 ? (int16_t)lp : (int)lp; u->pos = iclamp(v, imin(u->lo, u->hi), imax(u->lo, u->hi)); buddy_write(w, u); return old; }
	case 0x468: buddy_read(w, u); return (uint16_t)u->pos;
	case 0x472: buddy_read(w, u); if (lp) *(BOOL *)lp = 0; return u->pos;
	case 0x469: { HWND old = u->buddy; buddy_attach(w, u, (HWND)wp); return old; }
	case 0x46a: return u->buddy;
	case 0x46b: return 1;
	case 0x46d: { int old = u->base; if (wp == 10 || wp == 16) u->base = wp; return old; }
	case 0x46e: return u->base;
	case 0x46f: u->lo = wp; u->hi = lp; return 0;
	case 0x470: if (wp) *(int *)wp = u->lo; if (lp) *(int *)lp = u->hi; return 0;
	case 0x0a: redraw(w); return 0;
	case 0x82: kill_timer(h, 1); free(u); w->ctl = NULL; break;
	}
	return w_DefWindowProcW(h, m, wp, lp);
}

// --- curseur (TrackBar) ------------------------------------------------------------------------------------------
typedef struct { int lo, hi, pos, page, line, freq; bool drag, hot; } Track;
static int track_x(const Track *t, int length) { return 10 + (t->hi > t->lo ? (int)((int64_t)(t->pos - t->lo) * (length - 20) / (t->hi - t->lo)) : 0); }
static void track_move(Win *w, Track *t, int pos, int code) {
	pos = iclamp(pos, t->lo, imax(t->lo, t->hi));
	HWND h = w->h;
	bool changed = pos != t->pos;
	t->pos = pos;
	if (changed) redraw(w);
	if (changed || code == 8 || code == 4) forward(w, w->style & 2 ? 0x115 : 0x114, code | (code == 4 || code == 5 ? (uint32_t)(uint16_t)pos << 16 : 0), h);
}
static LRESULT WINAPI track_proc(HWND h, unsigned m, WPARAM wp, LPARAM lp) {
	Win *w = win_of(h);
	if (!w) return 0;
	Track *t = w->ctl;
	if (!t) { t = w->ctl = calloc(1, sizeof *t); t->hi = 100; t->page = 20; t->line = 1; t->freq = 1; }
	int cw, ch;
	win_client(w, &cw, &ch);
	bool vert = w->style & 2;
	int length = vert ? ch : cw, at = vert ? (int16_t)(lp >> 16) : (int16_t)lp;
	switch (m) {
	case 0x0f: {
		Paint p;
		if (!paint_start(w, &p)) return 0;
		Rect r = p.r;
		fill(r, C_FACE);
		int x = track_x(t, length), mid = imin(12, (vert ? r.w : r.h) / 2);
		if (vert) { fill_round(rect(r.x + mid - 2, r.y + 8, 4, r.h - 16), 2, C_ALL, 0xffc4c4c4); fill_round(rect(r.x + mid - 2, r.y + 8, 4, x - 8), 2, C_ALL, C_ACCENT); }
		else { fill_round(rect(r.x + 8, r.y + mid - 2, r.w - 16, 4), 2, C_ALL, 0xffc4c4c4); fill_round(rect(r.x + 8, r.y + mid - 2, x - 8, 4), 2, C_ALL, C_ACCENT); }
		if (w->style & 1 && !(w->style & 0x10) && t->hi > t->lo && (t->hi - t->lo) / imax(1, t->freq) <= 50)
			for (int v = t->lo; v <= t->hi; v += imax(1, t->freq)) { int q = 10 + (int)((int64_t)(v - t->lo) * (length - 20) / (t->hi - t->lo)); fill(vert ? rect(r.x + mid + 10, r.y + q, 4, 1) : rect(r.x + q, r.y + mid + 10, 1, 4), C_EDGE); }
		float cx = vert ? r.x + mid : r.x + x, cy = vert ? r.y + x : r.y + mid;
		ellipse(cx, cy, 9, 9, C_EDGE);
		ellipse(cx, cy, 8, 8, C_FIELD);
		ellipse(cx, cy, t->drag ? 4 : t->hot ? 6 : 5, t->drag ? 4 : t->hot ? 6 : 5, DISABLED(w) ? C_DIM : C_ACCENT);
		return 0;
	}
	case 0x14: return 1;
	case 0x87: return 0x01;
	case 0x201: case 0x203: if (DISABLED(w) || t->hi <= t->lo) return 0; w_SetFocus(h); if (!(w = win_of(h))) return 0; w_SetCapture(h); t->drag = true; redraw(w); track_move(w, t, t->lo + (int)((int64_t)(at - 10) * (t->hi - t->lo) + (length - 20) / 2) / imax(1, length - 20), 5); return 0;
	case 0x200: if (t->drag) track_move(w, t, t->lo + (int)((int64_t)(at - 10) * (t->hi - t->lo) + (length - 20) / 2) / imax(1, length - 20), 5); else if (!t->hot) { t->hot = true; redraw(w); } return 0;
	case 0x2a3: t->hot = false; redraw(w); return 0;
	case 0x202: if (t->drag) { t->drag = false; w_ReleaseCapture(); if ((w = win_of(h))) { redraw(w); track_move(w, t, t->pos, 4); if ((w = win_of(h))) track_move(w, t, t->pos, 8); } } return 0;
	case 0x100: {
		int code = wp == 0x25 || wp == 0x26 ? 0 : wp == 0x27 || wp == 0x28 ? 1 : wp == 0x21 ? 2 : wp == 0x22 ? 3 : wp == 0x24 ? 6 : wp == 0x23 ? 7 : -1;
		if (code < 0) return 0;
		int v = code == 0 ? t->pos - t->line : code == 1 ? t->pos + t->line : code == 2 ? t->pos - t->page : code == 3 ? t->pos + t->page : code == 6 ? t->lo : t->hi;
		track_move(w, t, v, code);
		if ((w = win_of(h))) track_move(w, t, t->pos, 8);
		return 0;
	}
	case 0x20a: track_move(w, t, t->pos - (int16_t)(wp >> 16) / 120 * t->line, 5); return 1;
	case 0x400: return t->pos;
	case 0x401: return t->lo;
	case 0x402: return t->hi;
	case 0x405: t->pos = iclamp((int)lp, t->lo, imax(t->lo, t->hi)); redraw(w); return 0;
	case 0x406: t->lo = (int16_t)lp; t->hi = (int16_t)(lp >> 16); t->pos = iclamp(t->pos, t->lo, imax(t->lo, t->hi)); redraw(w); return 0;
	case 0x407: t->lo = lp; t->pos = imax(t->pos, t->lo); redraw(w); return 0;
	case 0x408: t->hi = lp; t->pos = imin(t->pos, t->hi); redraw(w); return 0;
	case 0x414: t->freq = imax(1, (int)wp); redraw(w); return 0;
	case 0x415: { int old = t->page; t->page = lp; return old; }
	case 0x416: return t->page;
	case 0x417: { int old = t->line; t->line = lp; return old; }
	case 0x418: return t->line;
	case 0x419: { int x = track_x(t, length); *(WRect *)lp = vert ? (WRect){3, x - 9, 21, x + 9} : (WRect){x - 9, 3, x + 9, 21}; return 0; }
	case 7: case 8: case 0x0a: redraw(w); return 0;
	case 0x82: free(t); w->ctl = NULL; break;
	}
	return w_DefWindowProcW(h, m, wp, lp);
}

// --- bulles d'aide -----------------------------------------------------------------------------------------------
typedef struct { uint32_t size, flags; HWND hwnd; uintptr_t id; WRect r; void *inst; void *text; LPARAM data; } ToolInfo;
typedef struct Tool { struct Tool *next; HWND owner, hwnd; uintptr_t id; uint32_t flags; WRect r; void *inst; char *text; LPARAM data; bool ask, wide; } Tool;
static Tool *tools;
static struct { HWND win, top; Tool *tool; int item, x, y; uint64_t due, end; char text[512]; bool shown; } tip;
static uint64_t ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1000ull + t.tv_nsec / 1000000; }
void tip_hide(void) {
	if (tip.shown) { Win *t = win_of(tip.top); if (t) t->dirty = true; }
	tip.shown = false; tip.due = 0;
}
// Appele a chaque mouvement de souris : quel outil est sous le pointeur ? x, y : client de w.
void tip_move(Win *w, int x, int y, int tx, int ty) {
	Tool *found = NULL;
	for (Tool *o = tools; o && !found; o = o->next) {
		if (!win_of(o->owner)) continue;
		if (o->flags & 1) { if ((HWND)o->id == w->h) found = o; }
		else if (o->hwnd == w->h && x >= o->r.left && x < o->r.right && y >= o->r.top && y < o->r.bottom) found = o;
	}
	int item = !found && w->cls->builtin == CL_TOOLBAR && w->style & 0x100 ? bar_tip_at(w, x, y) : -1;
	if (w->h == tip.win && found == tip.tool && item == tip.item) { if (!tip.shown) tip.x = tx, tip.y = ty; return; }
	tip_hide();
	tip.win = w->h; tip.tool = found; tip.item = item; tip.x = tx; tip.y = ty;
	tip.top = top_of(w)->h;
	if (found || item >= 0) tip.due = ms() + 500;
}
int tip_wait(void) { // millisecondes avant d'afficher ou d'effacer ; -1 : rien a attendre
	uint64_t n = ms(), at = tip.shown ? tip.end : tip.due;
	return !at ? -1 : at > n ? (int)(at - n) : 0;
}
void tip_tick(void) {
	if (tip.shown) { if (ms() >= tip.end) tip_hide(); return; }
	if (!tip.due || ms() < tip.due) return;
	tip.due = 0;
	Win *w = win_of(tip.win);
	if (!w || menu_active()) return;
	tip.text[0] = 0;
	if (tip.tool) {
		Tool *o = tip.tool;
		if (!o->ask) snprintf(tip.text, sizeof tip.text, "%s", o->text ? o->text : "");
		else {
			struct { NmHdr hdr; void *text; wchar16 buf[80]; void *inst; unsigned flags; LPARAM data; } n = {{o->owner, o->id, o->wide ? -530 : -520}, NULL, {0}, NULL, o->flags, o->data};
			n.text = n.buf;
			msg_send(o->hwnd, 0x4e, o->id, (LPARAM)&n, true);
			if ((uintptr_t)n.text > 0xffff) { char *s = from_wide_arg(n.text, o->wide); snprintf(tip.text, sizeof tip.text, "%s", s); free(s); }
			else if (n.inst && n.text) { int len; const wchar16 *s = res_string(module_at(n.inst), (uintptr_t)n.text, &len); if (s) u16_to_u8(s, len, tip.text, sizeof tip.text - 1); }
		}
	} else bar_tip_text(w, tip.item, tip.text, sizeof tip.text);
	if (!tip.text[0]) return;
	tip.shown = true;
	tip.end = ms() + 8000;
	Win *t = win_of(tip.top);
	if (t) t->dirty = true;
}
void tip_overlay(Win *t, uint32_t *px, int w, int h) {
	if (!tip.shown || tip.top != t->h || menu_active()) return;
	gfx_target(px, w, h);
	gfx_clip(rect(0, 0, w, h));
	int lines = 1, wide = 0;
	for (const char *s = tip.text; *s;) {
		int len = strcspn(s, "\n");
		char l[512];
		snprintf(l, sizeof l, "%.*s", len, s);
		wide = imax(wide, text_w(F_REG, 12, l));
		s += len;
		if (*s) s++, lines++;
	}
	Rect r = rect(tip.x, tip.y + 20, imin(wide + 18, w - 4), lines * 16 + 10);
	r.x = iclamp(r.x, 2, imax(2, w - r.w - 2));
	if (r.y + r.h > h - 2) r.y = imax(2, tip.y - r.h - 4);
	shadow(r, 5, 6, 40);
	fill_round(inset(r, -1), 6, C_ALL, C_LINE);
	fill_round(r, 5, C_ALL, 0xfff9f9f9);
	text_lines(rect(r.x + 9, r.y + 5, r.w - 18, r.h - 10), LEFT, F_REG, 12, C_TEXT, tip.text, false, false);
}
static Tool *tool_find(HWND owner, const ToolInfo *i) {
	for (Tool *o = tools; o; o = o->next) if (o->owner == owner && o->hwnd == i->hwnd && o->id == i->id) return o;
	return NULL;
}
static void tool_text(Tool *o, const ToolInfo *i, bool wide) {
	free(o->text);
	o->text = NULL;
	o->ask = i->text == (void *)-1;
	o->wide = wide;
	if (o->ask) return;
	if ((uintptr_t)i->text <= 0xffff) {
		int len;
		char t[512] = {0};
		const wchar16 *s = i->text ? res_string(module_at(i->inst), (uintptr_t)i->text, &len) : NULL;
		if (s) u16_to_u8(s, len, t, sizeof t - 1);
		o->text = strdup(t);
	} else o->text = from_wide_arg(i->text, wide);
}
static void tool_free(Tool **p) { Tool *o = *p; *p = o->next; if (tip.tool == o) { tip_hide(); tip.tool = NULL; tip.win = 0; } free(o->text); free(o); }
static LRESULT WINAPI tooltip_proc(HWND h, unsigned m, WPARAM wp, LPARAM lp) {
	ToolInfo *i = (ToolInfo *)lp;
	switch (m) {
	case 0x0f: { Win *w = win_of(h); if (w) w->invalid = false; return 0; }
	case 0x18: return 0;
	case 0x404: case 0x432: { // TTM_ADDTOOL
		Tool *o = calloc(1, sizeof *o);
		*o = (Tool){tools, h, i->hwnd, i->id, i->flags, i->r, i->inst, NULL, i->size > offsetof(ToolInfo, data) ? i->data : 0, false, false};
		tool_text(o, i, m == 0x432);
		tools = o;
		return 1;
	}
	case 0x405: case 0x433: for (Tool **p = &tools; *p; p = &(*p)->next) if ((*p)->owner == h && (*p)->hwnd == i->hwnd && (*p)->id == i->id) { tool_free(p); break; } return 0;
	case 0x406: case 0x434: { Tool *o = tool_find(h, i); if (o) o->r = i->r; return 0; }
	case 0x409: case 0x436: { Tool *o = tool_find(h, i); if (o) { o->flags = i->flags; o->r = i->r; tool_text(o, i, m == 0x436); } return 0; }
	case 0x40c: case 0x439: { Tool *o = tool_find(h, i); if (o) tool_text(o, i, m == 0x439); tip_hide(); return 0; }
	case 0x40d: { int n = 0; for (Tool *o = tools; o; o = o->next) n += o->owner == h; return n; }
	case 0x401: if (!wp) tip_hide(); return 0;
	case 0x41c: tip_hide(); return 0;
	case 0x82: for (Tool **p = &tools; *p;) if ((*p)->owner == h) tool_free(p); else p = &(*p)->next; break;
	}
	return w_DefWindowProcW(h, m, wp, lp);
}

// --- date et heure -----------------------------------------------------------------------------------------------
typedef struct { uint16_t year, month, wday, day, hour, minute, second, ms; } SysTime;
typedef struct { SysTime t; int field; bool none; char format[64]; } Date;
typedef struct { SysTime sel; int year, month, hover; bool set; } Cal; // le mois montre et le jour choisi
enum { CAL_W = 7 * 34 + 16, CAL_H = 40 + 22 + 6 * 28 + 8 };
static int weekday(int y, int m, int d) { static const int t[] = {0, 3, 2, 5, 0, 3, 5, 1, 4, 6, 2, 4}; y -= m < 3; return (y + y / 4 - y / 100 + y / 400 + t[m - 1] + d) % 7; } // 0 : dimanche
static int month_days(int y, int m) { static const uint8_t len[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31}; return len[m - 1] + (m == 2 && !(y % 4) && (y % 100 || !(y % 400))); }
static SysTime today(void) {
	time_t now = time(NULL);
	struct tm tm;
	localtime_r(&now, &tm);
	return (SysTime){tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_wday, tm.tm_mday, tm.tm_hour, tm.tm_min, tm.tm_sec, 0};
}
static void cal_show(Cal *c, SysTime t) { c->sel = t; c->year = t.year; c->month = t.month; c->set = true; }
static void cal_paint(Rect r, const Cal *c) {
	static const char *const months[] = {"Janvier", "Février", "Mars", "Avril", "Mai", "Juin", "Juillet", "Août", "Septembre", "Octobre", "Novembre", "Décembre"};
	static const char *const days[] = {"lu", "ma", "me", "je", "ve", "sa", "di"};
	char t[64];
	snprintf(t, sizeof t, "%s %d", months[c->month - 1], c->year);
	text(rect(r.x + 16, r.y + 6, r.w - 90, 30), LEFT, F_BOLD, 13, C_TEXT, t);
	for (int i = 0; i < 2; i++) { // mois precedent, suivant
		Rect b = rect(r.x + r.w - 72 + i * 32, r.y + 6, 30, 30);
		if (c->hover == -1 - i) fill_round(b, 5, C_ALL, C_HOVER);
		float x = b.x + 15, y = b.y + 15, k = i ? 3 : -3;
		line(x - k, y - 6, x + k, y, 1.5f, C_TEXT); line(x + k, y, x - k, y + 6, 1.5f, C_TEXT);
	}
	for (int i = 0; i < 7; i++) text(rect(r.x + 8 + i * 34, r.y + 40, 34, 20), CENTER, F_REG, 12, C_DIM, days[i]);
	SysTime now = today();
	int skip = (weekday(c->year, c->month, 1) + 6) % 7, n = month_days(c->year, c->month);
	for (int d = 1; d <= n; d++) {
		int k = skip + d - 1;
		Rect q = rect(r.x + 8 + k % 7 * 34 + 3, r.y + 62 + k / 7 * 28, 28, 28);
		bool sel = c->set && c->sel.day == d && c->sel.month == c->month && c->sel.year == c->year;
		bool here = now.day == d && now.month == c->month && now.year == c->year;
		if (sel) fill_round(q, 14, C_ALL, C_ACCENT);
		else if (c->hover == d) fill_round(q, 14, C_ALL, C_HOVER);
		if (here && !sel) stroke_round(q, 14, C_ACCENT);
		snprintf(t, sizeof t, "%d", d);
		text(q, CENTER, F_REG, 12, sel ? C_FIELD : C_TEXT, t);
	}
}
static int cal_hit(const Cal *c, int x, int y) { // jour, -1 ou -2 pour les fleches, 0 sinon
	if (y >= 6 && y < 36 && x >= CAL_W - 72 && x < CAL_W - 8) return x < CAL_W - 40 ? -1 : -2;
	if (y < 62 || x < 8 || x >= 8 + 7 * 34) return 0;
	int d = (y - 62) / 28 * 7 + (x - 8) / 34 - (weekday(c->year, c->month, 1) + 6) % 7 + 1;
	return d >= 1 && d <= month_days(c->year, c->month) ? d : 0;
}
static bool cal_click(Cal *c, int hit) { // vrai si un jour est choisi
	if (hit < 0) {
		c->month += hit == -1 ? -1 : 1;
		if (!c->month) c->month = 12, c->year--;
		if (c->month > 12) c->month = 1, c->year++;
		return false;
	}
	if (!hit) return false;
	c->sel = (SysTime){c->year, c->month, weekday(c->year, c->month, hit), hit, c->sel.hour, c->sel.minute, c->sel.second, 0};
	c->set = true;
	return true;
}
// Le calendrier deroule d'une case de date : dessine par-dessus la fenetre, il prend les clics.
static struct { HWND ctl, top; Rect r; Cal c; } drop;
static void drop_close(void) {
	if (!drop.ctl) return;
	Win *t = win_of(drop.top), *w = win_of(drop.ctl);
	drop.ctl = 0;
	if (t) t->dirty = true;
	if (w) { struct { NmHdr hdr; } n; notify(w, -753, &n); } // DTN_CLOSEUP
}
static void drop_open(Win *w, const Date *d) {
	Win *t = top_of(w);
	int ax, ay;
	win_abs(w, &ax, &ay);
	drop.ctl = w->h; drop.top = t->h;
	drop.r = rect(iclamp(ax, 2, imax(2, t->cw - CAL_W - 2)), ay + w->h_ + 2, CAL_W, CAL_H);
	if (drop.r.y + CAL_H > t->ch - 2) drop.r.y = imax(2, ay - CAL_H - 2);
	drop.c = (Cal){0};
	cal_show(&drop.c, d->t);
	t->dirty = true;
	struct { NmHdr hdr; } n;
	notify(w, -754, &n); // DTN_DROPDOWN
}
static void date_changed(Win *w, const Date *d) {
	struct { NmHdr hdr; uint32_t flags; SysTime t; } n = {{0}, 0, d->t};
	redraw(w);
	notify(w, -759, &n); // DTN_DATETIMECHANGE
}
bool cal_mouse(Win *top, int x, int y, int what) {
	if (!drop.ctl || drop.top != top->h) return false;
	Win *w = win_of(drop.ctl);
	if (!w) { drop.ctl = 0; return false; }
	bool in = x >= drop.r.x && x < drop.r.x + drop.r.w && y >= drop.r.y && y < drop.r.y + drop.r.h;
	int hit = in ? cal_hit(&drop.c, x - drop.r.x, y - drop.r.y) : 0;
	if (what == EV_MOVE) { if (hit != drop.c.hover) drop.c.hover = hit, top->dirty = true; return true; }
	if (what != EV_DOWN) return true;
	if (!in) { drop_close(); return true; }
	if (cal_click(&drop.c, hit)) {
		Date *d = w->ctl;
		d->t = drop.c.sel; d->none = false;
		date_changed(w, d);
		drop_close();
	}
	top->dirty = true;
	return true;
}
bool cal_escape(void) { bool open = drop.ctl != 0; drop_close(); return open; }
void cal_overlay(Win *t, uint32_t *px, int w, int h) {
	if (!drop.ctl || drop.top != t->h) return;
	if (!win_of(drop.ctl)) { drop.ctl = 0; return; }
	gfx_target(px, w, h);
	gfx_clip(rect(0, 0, w, h));
	shadow(drop.r, 8, 10, 60);
	fill_round(inset(drop.r, -1), 9, C_ALL, C_LINE);
	fill_round(drop.r, 8, C_ALL, 0xfff9f9f9);
	cal_paint(drop.r, &drop.c);
}
static LRESULT WINAPI month_proc(HWND h, unsigned m, WPARAM wp, LPARAM lp) {
	Win *w = win_of(h);
	if (!w) return 0;
	Cal *c = w->ctl;
	if (!c) { c = w->ctl = calloc(1, sizeof *c); cal_show(c, today()); }
	switch (m) {
	case 0x0f: {
		Paint p;
		if (!paint_start(w, &p)) return 0;
		fill(p.r, C_FIELD);
		cal_paint(p.r, c);
		return 0;
	}
	case 0x14: return 1;
	case 0x200: { int k = cal_hit(c, (int16_t)lp, (int16_t)(lp >> 16)); if (k != c->hover) c->hover = k, redraw(w); return 0; }
	case 0x2a3: c->hover = 0; redraw(w); return 0;
	case 0x201: {
		if (cal_click(c, cal_hit(c, (int16_t)lp, (int16_t)(lp >> 16)))) {
			struct { NmHdr hdr; SysTime a, b; } n = {{0}, c->sel, c->sel};
			notify(w, -749, &n); // MCN_SELCHANGE
			if ((w = win_of(h))) { n.a = n.b = ((Cal *)w->ctl)->sel; notify(w, -746, &n); } // MCN_SELECT
		}
		if ((w = win_of(h))) redraw(w);
		return 0;
	}
	case 0x1001: *(SysTime *)lp = c->sel; return 1;
	case 0x1002: cal_show(c, *(const SysTime *)lp); redraw(w); return 1;
	case 0x1009: *(WRect *)lp = (WRect){0, 0, CAL_W, CAL_H}; return 1; // MCM_GETMINREQRECT
	case 0x0a: redraw(w); return 0;
	case 0x82: free(c); w->ctl = NULL; break;
	}
	return w_DefWindowProcW(h, m, wp, lp);
}
static void date_text(const Win *w, const Date *d, char *o, size_t n) {
	if ((w->style & 9) == 9) snprintf(o, n, "%02d:%02d:%02d", d->t.hour, d->t.minute, d->t.second);
	else snprintf(o, n, "%02d/%02d/%04d", d->t.day, d->t.month, d->t.year);
}
static void date_step(Win *w, Date *d, int by) {
	bool time_ = (w->style & 9) == 9;
	int v[3] = {time_ ? d->t.hour : d->t.day, time_ ? d->t.minute : d->t.month, time_ ? d->t.second : d->t.year};
	static const int lo[2][3] = {{1, 1, 1601}, {0, 0, 0}}, hi[2][3] = {{31, 12, 9999}, {23, 59, 59}};
	int f = d->field;
	v[f] += by;
	if (v[f] > hi[time_][f]) v[f] = lo[time_][f];
	if (v[f] < lo[time_][f]) v[f] = hi[time_][f];
	if (time_) d->t.hour = v[0], d->t.minute = v[1], d->t.second = v[2];
	else {
		static const uint8_t len[] = {31, 29, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
		int y = v[2], max = len[v[1] - 1] - (v[1] == 2 && (y % 4 || (!(y % 100) && y % 400)));
		d->t.day = imin(v[0], max); d->t.month = v[1]; d->t.year = y;
	}
	date_changed(w, d);
}
static LRESULT WINAPI date_proc(HWND h, unsigned m, WPARAM wp, LPARAM lp) {
	Win *w = win_of(h);
	if (!w) return 0;
	Date *d = w->ctl;
	if (!d) {
		d = w->ctl = calloc(1, sizeof *d);
		d->t = today();
	}
	switch (m) {
	case 0x0f: {
		Paint p;
		if (!paint_start(w, &p)) return 0;
		Rect r = p.r;
		int size = control_font_size(w), font = font_of(w);
		fill(r, C_FACE);
		fill_round(r, 4, C_ALL, C_EDGE);
		fill_round(inset(r, 1), 3, C_ALL, DISABLED(w) ? C_FACE : C_FIELD);
		char t[32];
		date_text(w, d, t, sizeof t);
		if (focus_win == w) {
			bool time_ = (w->style & 9) == 9;
			int from = d->field * 3, len = !time_ && d->field == 2 ? 4 : 2;
			char a[32], b[32];
			snprintf(a, sizeof a, "%.*s", from, t);
			snprintf(b, sizeof b, "%.*s", len, t + from);
			fill(rect(r.x + 6 + text_w(font, size, a), r.y + 4, text_w(font, size, b), r.h - 8), C_SELECT);
		}
		text(rect(r.x + 6, r.y, r.w - 10, r.h), LEFT, font, size, d->none || DISABLED(w) ? C_DIM : C_TEXT, t);
		if (!(w->style & 1)) { // icone de calendrier (les cases a fleches n'en ont pas)
			Rect i = rect(r.x + r.w - 21, r.y + (r.h - 13) / 2, 14, 13);
			stroke_round(i, 3, C_TEXT);
			fill(rect(i.x + 1, i.y + 3, i.w - 2, 1), C_TEXT);
			for (int k = 0; k < 6; k++) fill(rect(i.x + 3 + k % 3 * 3, i.y + 6 + k / 3 * 3, 2, 2), C_TEXT);
		}
		return 0;
	}
	case 0x14: return 1;
	case 0x87: return 0x01;
	case 0x201: { w_SetFocus(h); if (!(w = win_of(h))) return 0; int x = (int16_t)lp - 6; if (!(w->style & 1) && x + 6 >= w->w - 26) { if (drop.ctl == h) drop_close(); else drop_open(w, d); return 0; } char t[32], a[32]; date_text(w, d, t, sizeof t); d->field = 0; for (int f = 1; f < 3; f++) { snprintf(a, sizeof a, "%.*s", f * 3, t); if (x >= text_w(font_of(w), control_font_size(w), a)) d->field = f; } redraw(w); return 0; }
	case 0x100: if (wp == 0x26 || wp == 0x28) date_step(w, d, wp == 0x26 ? 1 : -1); else if (wp == 0x25 || wp == 0x27) { d->field = iclamp(d->field + (wp == 0x25 ? -1 : 1), 0, 2); redraw(w); } return 0;
	case 0x20a: date_step(w, d, (int16_t)(wp >> 16) > 0 ? 1 : -1); return 0;
	case 0x1001: if (d->none) return 1; *(SysTime *)lp = d->t; return 0;
	case 0x1002: if (wp == 1) d->none = true; else { d->none = false; d->t = *(const SysTime *)lp; } redraw(w); return 1;
	case 0x1003: return 0;
	case 0x1004: case 0x1005: case 0x1032: return 1;
	case 7: case 8: case 0x0a: redraw(w); return 0;
	case 0x30: w->font = (Gdi *)wp; redraw(w); return 0;
	case 0x31: return (LRESULT)w->font;
	case 0x82: free(d); w->ctl = NULL; break;
	}
	return w_DefWindowProcW(h, m, wp, lp);
}

void communs_init(void) {
	static const struct { const char *name; WndProc proc; int kind; } t[] = {
		{"ReBarWindow32", rebar_proc, CL_REBAR}, {"ComboBoxEx32", cbx_proc, CL_COMBOEX}, {"SysTabControl32", tab_proc, CL_TAB},
		{"msctls_updown32", updown_proc, CL_UPDOWN}, {"msctls_trackbar32", track_proc, CL_TRACKBAR},
		{"tooltips_class32", tooltip_proc, CL_TOOLTIP}, {"SysDateTimePick32", date_proc, CL_DATE}, {"SysMonthCal32", month_proc, CL_DATE},
	};
	for (unsigned i = 0; i < sizeof t / sizeof *t; i++) {
		Class *c = class_add(t[i].name, t[i].proc, true, t[i].kind);
		c->cursor = (void *)32512;
		c->style = 8;
	}
}
