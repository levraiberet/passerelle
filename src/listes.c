// Liste detaillee (SysListView32) et son en-tete (SysHeader32) : quatre presentations, colonnes a la souris,
// defilement dans les deux sens, lasso, nom modifiable, debut de glisser.
#include "wnd.h"

typedef struct { char **text; int ntext, image; uint32_t state; intptr_t data; } Row; // text[k] == APPEL : demande au programme
typedef struct { char *text; int width, fmt, image; intptr_t data; } Col;
typedef struct { Col *col; int ncol; void *images; } Cols;
typedef struct {
	Row *it; int n, cap, focus, mark, hot;
	Cols c;
	void *lists[3];
	uint32_t ext, fg, bg;
	int sx, sy;                 // defilement, en points
	ScrollDrag vd, hd;
	int press, press_x, press_y; // ligne enfoncee (-1 : aucune), pour le glisser
	bool band, dragging; int bx, by, bx1, by1; // lasso, en coordonnees du contenu
	HWND header, edit; int editing;
	int slow;                   // ligne a renommer apres un clic lent (LVS_EDITLABELS)
	int cell_w, cell_h;         // LVM_SETICONSPACING
} Lv;
typedef struct { uint32_t mask; int item, sub; uint32_t state, state_mask; void *text; int ntext, image; intptr_t data; } LvItem; // debut commun de LVITEM
typedef struct { uint32_t mask; int fmt, cx; void *text; int ntext, sub; } LvCol;
typedef struct { NmHdr hdr; int item, sub; uint32_t new, old, changed; Point pt; intptr_t data; } NmLv;
static char lv_call[] = "";
#define APPEL lv_call
#define VIRTUEL(w) ((w)->style & 0x1000) // LVS_OWNERDATA : le programme garde les textes
enum { LV_HEAD = 25, V_ICON = 0, V_REPORT = 1, V_SMALL = 2, V_LIST = 3 };
static int view(const Win *w) { return w->style & 3; }
static Lv *lv_of(Win *w) {
	if (!w->ctl) { Lv *l = w->ctl = calloc(1, sizeof *l); l->focus = l->mark = l->hot = l->press = l->editing = -1; l->fg = C_TEXT; l->bg = C_FIELD; }
	return w->ctl;
}
static void icon_size(const Lv *l, int which, int *cx, int *cy) {
	*cx = *cy = 0;
	if (l->lists[which]) w_ImageList_GetIconSize(l->lists[which], cx, cy);
}
static int lv_row(const Lv *l) { int cx, cy; icon_size(l, 1, &cx, &cy); return imax(22, cy + 4); }
static int lv_head(const Win *w) { return view(w) == V_REPORT && !(w->style & 0x4000) ? LV_HEAD : 0; }
static int lv_box(const Lv *l) { return l->ext & 4 ? 20 : 0; }
static int cols_width(const Cols *c) { int n = 0; for (int i = 0; i < c->ncol; i++) n += c->col[i].width; return n; }

static void lv_text(Row *r, int sub, char *s) {
	if (sub < 0 || sub > 255) { if (s != APPEL) free(s); return; }
	if (sub >= r->ntext) { r->text = realloc(r->text, (sub + 1) * sizeof *r->text); while (r->ntext <= sub) r->text[r->ntext++] = NULL; }
	if (r->text[sub] != APPEL) free(r->text[sub]);
	r->text[sub] = s;
}
static void lv_free_row(Row *r) { for (int k = 0; k < r->ntext; k++) if (r->text[k] != APPEL) free(r->text[k]); free(r->text); }
static char *lv_arg(const void *t, bool wide) { return (intptr_t)t == -1 ? APPEL : from_wide_arg(t, wide); }
static LRESULT lv_notify(Win *w, int code, int item, int sub, uint32_t new, uint32_t old, uint32_t changed, Point pt) {
	if (!w->parent) return 0;
	const Lv *l = w->ctl;
	NmLv n = {{w->h, w->id, code}, item, sub, new, old, changed, pt, item >= 0 && item < l->n && !VIRTUEL(w) ? l->it[item].data : 0};
	return msg_send(w->parent->h, 0x4e, w->id, (LPARAM)&n, true);
}
// Texte et image d'une case, demandes au programme s'il le faut. A liberer ; w peut avoir disparu ensuite.
static char *lv_get(Win *w, int item, int sub, int *image) {
	Lv *l = w->ctl;
	const Row *r = VIRTUEL(w) ? NULL : &l->it[item];
	char *t = r ? (sub < r->ntext ? r->text[sub] : NULL) : APPEL;
	// Colonne jamais remplie d'une ligne dont le nom se demande : elle se demande aussi (7-Zip compte la-dessus).
	if (r && !t && sub && r->ntext && r->text[0] == APPEL) t = APPEL;
	int im = r ? r->image : -1;
	if ((t != APPEL && !(image && im == -1 && !sub && (l->lists[0] || l->lists[1]))) || !w->parent) { if (image) *image = im; return strdup(t ? t : ""); }
	wchar16 buf[512] = {0};
	struct { NmHdr hdr; LvItem i; int more[8]; } n = {{w->h, w->id, w->parent->wide ? -177 : -150}, {.mask = (t == APPEL ? 1 : 0) | (image ? 2 : 0), .item = item, .sub = sub, .text = buf, .ntext = 260, .image = im, .data = r ? r->data : 0}, {0}};
	bool wide = w->parent->wide;
	msg_send(w->parent->h, 0x4e, w->id, (LPARAM)&n, true);
	if (image) *image = n.i.image;
	return t == APPEL ? from_wide_arg(n.i.text, wide) : strdup(t ? t : "");
}

// --- geometrie ------------------------------------------------------------------------------------------
typedef struct { int view_w, view_h, total_w, total_h, per, cw, ch; bool vbar, hbar; } Geo; // per : cases par rangee (ou par colonne en « liste »)
static void cell_size(Win *w, const Lv *l, int *cw, int *ch) {
	int iw, ih, lh = font_height(control_font_size(w));
	if (view(w) == V_ICON) {
		icon_size(l, 0, &iw, &ih);
		if (!iw) iw = ih = 32;
		*cw = l->cell_w ? l->cell_w : imax(iw + 40, 90);
		*ch = l->cell_h ? l->cell_h : ih + 2 * lh + 14;
	} else {
		icon_size(l, 1, &iw, &ih);
		int longest = 0;
		for (int i = 0; i < imin(l->n, 500) && !VIRTUEL(w); i++) {
			const char *t = l->it[i].ntext && l->it[i].text[0] ? l->it[i].text[0] : "";
			longest = imax(longest, text_w(font_of(w), control_font_size(w), t));
		}
		*cw = l->c.ncol && view(w) == V_LIST && l->c.col[0].width > 40 ? l->c.col[0].width : iclamp((longest ? longest : 120) + iw + lv_box(l) + 24, 80, 320);
		*ch = lv_row(l);
	}
}
static Geo geometry_of(Win *w, const Lv *l) {
	Geo g = {0};
	int W_, H_;
	win_client(w, &W_, &H_);
	int head = lv_head(w);
	g.view_w = W_; g.view_h = imax(0, H_ - head);
	for (int pass = 0; pass < 3; pass++) {
		if (view(w) == V_REPORT) {
			g.cw = imax(cols_width(&l->c), 1); g.ch = lv_row(l); g.per = 1;
			g.total_w = cols_width(&l->c); g.total_h = l->n * g.ch;
		} else {
			cell_size(w, l, &g.cw, &g.ch);
			if (view(w) == V_LIST) {
				g.per = imax(1, g.view_h / g.ch);
				g.total_w = (l->n + g.per - 1) / g.per * g.cw; g.total_h = imin(g.per, l->n) * g.ch;
			} else {
				g.per = imax(1, g.view_w / g.cw);
				g.total_w = g.per > 1 ? 0 : g.cw; g.total_h = (l->n + g.per - 1) / g.per * g.ch;
			}
		}
		bool v = view(w) != V_LIST && g.total_h > g.view_h, h = g.total_w > g.view_w;
		if (v == g.vbar && h == g.hbar) break;
		g.vbar = v; g.hbar = h;
		g.view_w = W_ - (v ? SCROLL_W : 0); g.view_h = imax(0, H_ - head - (h ? SCROLL_W : 0));
	}
	return g;
}
static void clamp_scroll(Win *w, Lv *l, const Geo *g) {
	l->sx = iclamp(l->sx, 0, imax(0, g->total_w - g->view_w));
	l->sy = iclamp(l->sy, 0, imax(0, g->total_h - g->view_h + (view(w) == V_REPORT ? g->ch - 1 : 0)));
	if (view(w) == V_REPORT && g->ch) l->sy -= l->sy % g->ch;
}
static Rect cell_rect(Win *w, const Lv *l, const Geo *g, int i) { // dans le client
	int head = lv_head(w);
	if (view(w) == V_REPORT) return rect(-l->sx, head + i * g->ch - l->sy, imax(g->total_w, g->view_w + l->sx), g->ch);
	if (view(w) == V_LIST) return rect(i / g->per * g->cw - l->sx, i % g->per * g->ch, g->cw, g->ch);
	return rect(i % g->per * g->cw - l->sx, i / g->per * g->ch - l->sy, g->cw, g->ch);
}
static Rect column_rect(const Lv *l, int sub, Rect row) {
	int x = row.x;
	for (int c = 0; c < sub && c < l->c.ncol; c++) x += l->c.col[c].width;
	return rect(x, row.y, sub < l->c.ncol ? l->c.col[sub].width : 0, row.h);
}
static void header_place(Win *w, Lv *l) {
	Win *h = l->header ? win_of(l->header) : NULL;
	if (!h) return;
	int cw, ch;
	win_client(w, &cw, &ch);
	if (lv_head(w)) {
		w_MoveWindow(l->header, -l->sx, 0, imax(cw, cols_width(&l->c)) + l->sx, LV_HEAD, 0);
		if ((h = win_of(l->header))) { if (!VISIBLE(h)) w_ShowWindow(l->header, 5); invalidate(h, true); }
	} else if (VISIBLE(h)) w_ShowWindow(l->header, 0);
}
static void header_need(Win *w, Lv *l) {
	if (l->header || view(w) != V_REPORT || w->style & 0x4000) return;
	HWND h = w->h;
	HWND hd = win_create("SysHeader32", "", 0x40000000 | (w->style & 0x8000 ? 0 : 2), 0, 0, 0, 0, 0, h, 0);
	if ((w = win_of(h))) { l->header = hd; header_place(w, l); }
}
static void refresh(Win *w, Lv *l) { header_place(w, l); if ((w = win_of(w->h))) redraw(w); }
static void lv_reveal(Win *w, Lv *l, int i) {
	if (i < 0 || i >= l->n) return;
	Geo g = geometry_of(w, l);
	Rect r = cell_rect(w, l, &g, i);
	int head = lv_head(w);
	if (view(w) == V_LIST) {
		if (r.x < 0) l->sx += r.x; else if (r.x + r.w > g.view_w) l->sx += r.x + r.w - g.view_w;
	} else {
		if (r.y < head) l->sy += r.y - head;
		else if (r.y + r.h > head + g.view_h) l->sy += r.y + r.h - head - g.view_h + (view(w) == V_REPORT ? g.ch - 1 : 0);
	}
	clamp_scroll(w, l, &g);
	refresh(w, l);
}

// --- etat ---------------------------------------------------------------------------------------------------
static bool lv_state(Win *w, Lv *l, int i, uint32_t v, uint32_t mask) { // faux si la fenetre a disparu
	HWND h = w->h;
	if (i < 0 || i >= l->n) return true;
	uint32_t old = l->it[i].state, new = (old & ~mask) | (v & mask);
	if (new == old) return true;
	if (lv_notify(w, -100, i, 0, new, old, 8, (Point){0, 0})) return win_of(h) != NULL;
	if (!win_of(h) || i >= l->n) return win_of(h) != NULL;
	if (new & 1 && !(old & 1)) { for (int k = 0; k < l->n; k++) l->it[k].state &= ~1u; l->focus = i; }
	l->it[i].state = new;
	redraw(w);
	lv_notify(w, -101, i, 0, new, old, 8, (Point){0, 0});
	return win_of(h) != NULL;
}
static bool lv_only(Win *w, Lv *l, int i) { // choisit la ligne i seule
	for (int k = 0; k < l->n; k++) if (k != i && l->it[k].state & 2 && !lv_state(w, l, k, 0, 2)) return false;
	return lv_state(w, l, i, 3, 3);
}
static bool lv_room(Lv *l, int n) {
	if (n > 1000000) return false;
	if (n > l->cap) { Row *r = realloc(l->it, (size_t)imax(n, l->cap * 2) * sizeof *r); if (!r) return false; l->it = r; l->cap = imax(n, l->cap * 2); }
	return true;
}
static void lv_delete(Lv *l, int i) {
	lv_free_row(&l->it[i]);
	memmove(l->it + i, l->it + i + 1, (l->n - i - 1) * sizeof *l->it);
	l->n--;
	if (l->focus == i) l->focus = -1; else if (l->focus > i) l->focus--;
	if (l->mark >= l->n) l->mark = l->n - 1;
	l->hot = l->press = -1;
}

// --- dessin ---------------------------------------------------------------------------------------------------
static void two_lines(Rect r, int font, int size, uint32_t color, const char *s) { // nom sous une grande icone
	int lh = font_height(size), len = strlen(s), cut = len;
	if (text_w(font, size, s) > r.w) {
		int best = 0, last = 0;
		char t[300];
		for (int i = 1; i <= len && i < 299; i++) {
			if ((s[i] & 0xc0) == 0x80) continue;
			memcpy(t, s, i); t[i] = 0;
			if (text_w(font, size, t) > r.w) break;
			best = i;
			if (s[i] == ' ' || s[i - 1] == '-' || s[i - 1] == '_' || s[i] == '.') last = i;
		}
		cut = last ? last : imax(1, best);
		memcpy(t, s, imin(cut, 299)); t[imin(cut, 299)] = 0;
		text(rect(r.x, r.y, r.w, lh), CENTER, font, size, color, t);
		text(rect(r.x, r.y + lh, r.w, lh), CENTER, font, size, color, s + cut + (s[cut] == ' '));
	} else text(rect(r.x, r.y, r.w, lh), CENTER, font, size, color, s);
}
static void lv_paint(Win *w, Lv *l) {
	Paint p;
	HWND h = w->h;
	if (!paint_start(w, &p)) return;
	edge(w, &p, focus_win == w ? C_EDGE : C_LINE);
	Rect r = p.r;
	Geo g = geometry_of(w, l);
	clamp_scroll(w, l, &g);
	int size = control_font_size(w), font = font_of(w), v = view(w), head = lv_head(w), iw, ih;
	icon_size(l, v == V_ICON ? 0 : 1, &iw, &ih);
	fill(r, l->bg);
	Rect area = rect(r.x, r.y + head, g.view_w, g.view_h);
	int first = v == V_LIST ? l->sx / imax(1, g.cw) * g.per : l->sy / imax(1, g.ch) * g.per;
	for (int i = imax(0, first); i < l->n; i++) {
		Rect c = cell_rect(w, l, &g, i);
		if (v == V_LIST ? c.x >= g.view_w : c.y >= head + g.view_h) break;
		Rect a = rect(r.x + c.x, r.y + c.y, c.w, c.h);
		Rect old = gfx_clip(area);
		bool sel = l->it[i].state & 2 && (focus_win == w || w->style & 8 || l->editing >= 0 || !(w->style & 0x8000000));
		Color back = sel ? C_SELECT : i == l->hot ? C_HOVER : 0;
		if (back) {
			Rect b = v == V_REPORT ? rect(a.x + 2, a.y + 1, imax(0, imin(a.w, imax(cols_width(&l->c) + l->sx, 40)) - 4), a.h - 2) : inset(a, 1);
			fill_round(b, 4, C_ALL, back);
		}
		if (focus_win == w && i == l->focus && !sel) stroke_round(inset(a, 1), 4, C_EDGE);
		if (l->ext & 1 && v == V_REPORT) fill(rect(r.x, a.y + a.h - 1, g.view_w, 1), C_HOVER);
		gfx_unclip(old);
		int cols = v == V_REPORT ? l->c.ncol : 1;
		for (int col = 0; col < cols; col++) {
			Rect cr = v == V_REPORT ? column_rect(l, col, a) : a;
			if (v == V_REPORT && (cr.x >= area.x + area.w)) break;
			if (v == V_REPORT && cr.x + cr.w <= area.x) continue;
			int im = -1;
			char *t = lv_get(w, i, col, col ? NULL : &im);
			if (!win_of(h) || i >= l->n || !paint_start(w, &p)) { free(t); return; }
			old = gfx_clip(area);
			int at = cr.x + 6;
			if (!col && lv_box(l)) { box_paint(at, cr.y + (v == V_ICON ? 4 : (cr.h - 16) / 2), l->it[i].state >> 12 & 15 ? l->it[i].state >> 12 & 15 : 1); if (v != V_ICON) at += 20; }
			if (!col && iw && im >= 0) {
				int ix = v == V_ICON ? cr.x + (cr.w - iw) / 2 : at, iy = v == V_ICON ? cr.y + 6 : cr.y + (cr.h - ih) / 2;
				if (intersect(area, rect(ix, iy, iw, ih)).w > 0) {
					DC *d = win_dc(w);
					d->clip = intersect(d->clip, area);
					w_ImageList_Draw(l->lists[v == V_ICON ? 0 : 1], im, d, ix - r.x, iy - r.y, 1 | (l->it[i].state & 0xf00));
					dc_free(d);
					gfx_unclip(old);
					if (!paint_start(w, &p)) { free(t); return; }
					old = gfx_clip(area);
				}
			}
			if (!col && iw) at += iw + 4;
			if (i != l->editing || col) {
				uint32_t ink = col && l->fg == C_TEXT ? 0xff5c5c5c : l->fg;
				int fmt = v == V_REPORT ? l->c.col[col].fmt & 3 : 0;
				if (v == V_ICON) two_lines(rect(cr.x + 4, cr.y + ih + 10, cr.w - 8, 2 * font_height(size)), font, size, ink, t);
				else text(rect(at, cr.y, imax(0, cr.x + cr.w - at - 6), cr.h), fmt == 1 ? RIGHT : fmt == 2 ? CENTER : LEFT, font, size, ink, t);
			}
			gfx_unclip(old);
			free(t);
		}
	}
	if (l->band) {
		Rect b = rect(r.x + imin(l->bx, l->bx1) - l->sx, r.y + head + imin(l->by, l->by1) - l->sy, abs(l->bx1 - l->bx), abs(l->by1 - l->by));
		Rect old = gfx_clip(area);
		dim_round(b, 2, C_ACCENT, 30);
		stroke_round(b, 2, C_DIM);
		gfx_unclip(old);
	}
	if (g.vbar) sbar_paint(rect(r.x + r.w - SCROLL_W, r.y + head, SCROLL_W, g.view_h), true, l->sy, g.view_h, g.total_h, l->vd.on);
	if (g.hbar) sbar_paint(rect(r.x, r.y + r.h - SCROLL_W, g.view_w, SCROLL_W), false, l->sx, g.view_w, g.total_w, l->hd.on);
	if (g.vbar && g.hbar) fill(rect(r.x + g.view_w, r.y + head + g.view_h, SCROLL_W, SCROLL_W), C_FACE);
}

// --- recherche d'un point ------------------------------------------------------------------------------------
static int lv_at(Win *w, Lv *l, int x, int y, int *sub, unsigned *flags) {
	Geo g = geometry_of(w, l);
	int head = lv_head(w), i = -1, v = view(w), c = 0;
	if (x >= 0 && x < g.view_w && y >= head && y < head + g.view_h) {
		if (v == V_REPORT) i = (y - head + l->sy) / g.ch;
		else if (v == V_LIST) i = y / g.ch < g.per ? (x + l->sx) / g.cw * g.per + y / g.ch : -1;
		else i = (x + l->sx) / g.cw < g.per ? (y + l->sy) / g.ch * g.per + (x + l->sx) / g.cw : -1;
	}
	if (v == V_REPORT) for (int at = -l->sx; c < l->c.ncol && x >= at + l->c.col[c].width; at += l->c.col[c++].width) {}
	bool in = i >= 0 && i < l->n && (v != V_REPORT || c < l->c.ncol);
	if (sub) *sub = in ? c : 0;
	if (flags) {
		Rect r = in ? cell_rect(w, l, &g, i) : rect(0, 0, 0, 0);
		int iw, ih;
		icon_size(l, v == V_ICON ? 0 : 1, &iw, &ih);
		*flags = !in ? 1 : !c && lv_box(l) && x - r.x < 24 ? 8 : !c && v != V_ICON && x - r.x < lv_box(l) + iw + 8 ? 2 : v == V_ICON && y - r.y < ih + 8 ? 2 : 4;
	}
	return in ? i : -1;
}
static void band_select(Win *w, Lv *l) {
	Geo g = geometry_of(w, l);
	int head = lv_head(w);
	Rect b = rect(imin(l->bx, l->bx1), imin(l->by, l->by1), imax(1, abs(l->bx1 - l->bx)), imax(1, abs(l->by1 - l->by)));
	for (int i = 0; i < l->n && i < 100000; i++) {
		Rect c = cell_rect(w, l, &g, i);
		Rect a = rect(c.x + l->sx + 4, c.y + l->sy - head + 2, view(w) == V_REPORT ? imax(1, cols_width(&l->c) - 8) : c.w - 8, c.h - 4);
		bool hit = !empty(intersect(a, b));
		if (hit != ((l->it[i].state & 2) != 0) && !lv_state(w, l, i, hit ? 2 : 0, 2)) return;
	}
}

// --- nom modifiable --------------------------------------------------------------------------------------------
static void edit_end(Win *w, Lv *l, bool ok) {
	Win *e = l->edit ? win_of(l->edit) : NULL;
	int i = l->editing;
	if (!e) { l->editing = -1; return; }
	HWND h = w->h, eh = l->edit;
	l->edit = 0; l->editing = -1;
	wchar16 *t = u16dup(e->text);
	bool wide = w->parent && w->parent->wide;
	char *a = wide ? NULL : strdup(e->text);
	bool had = focus_win == e;
	w_DestroyWindow(eh);
	if (!(w = win_of(h))) { free(t); free(a); return; }
	if (had) w_SetFocus(h);
	if (w->parent && i < l->n) {
		struct { NmHdr hdr; LvItem i; int more[8]; } n = {{h, w->id, wide ? -176 : -106}, {.mask = 1, .item = i, .text = ok ? wide ? (void *)t : (void *)a : NULL, .ntext = 260, .data = VIRTUEL(w) ? 0 : l->it[i].data}, {0}};
		if (msg_send(w->parent->h, 0x4e, w->id, (LPARAM)&n, true) && ok && (w = win_of(h)) && i < l->n && !VIRTUEL(w) && !(l->it[i].ntext && l->it[i].text[0] == APPEL))
			lv_text(&l->it[i], 0, from_wide_arg(t, true));
	}
	free(t); free(a);
	if ((w = win_of(h))) redraw(w);
}
bool lv_edit_key(Win *edit, int vk) { // Entree et Echap dans le champ pose sur une ligne
	Win *w = edit->parent;
	if (!w || w->cls->builtin != CL_LISTVIEW || (vk != 13 && vk != 27)) return false;
	edit_end(w, lv_of(w), vk == 13);
	return true;
}
static HWND edit_begin(Win *w, Lv *l, int i) {
	HWND h = w->h;
	if (i < 0 || i >= l->n) return 0;
	edit_end(w, l, true);
	if (!(w = win_of(h))) return 0;
	lv_reveal(w, l, i);
	int im = 0;
	char *t = lv_get(w, i, 0, &im);
	if (!(w = win_of(h))) { free(t); return 0; }
	Geo g = geometry_of(w, l);
	Rect c = cell_rect(w, l, &g, i);
	int iw, ih, v = view(w);
	icon_size(l, v == V_ICON ? 0 : 1, &iw, &ih);
	Rect e = v == V_ICON ? rect(c.x + 2, c.y + ih + 8, c.w - 4, 22) : rect(c.x + lv_box(l) + (iw ? iw + 8 : 4), c.y, 0, 22);
	if (v != V_ICON) e.w = imax(80, (v == V_REPORT ? l->c.ncol ? l->c.col[0].width + c.x : g.view_w : c.x + c.w) - e.x - 4);
	l->editing = i;
	HWND eh = win_create("edit", t, 0x50800080, 0, e.x, e.y + (v == V_ICON ? 0 : (c.h - 22) / 2), e.w, 22, h, 1);
	free(t);
	if (!(w = win_of(h))) return 0;
	l->edit = eh;
	struct { NmHdr hdr; LvItem i; int more[8]; } n = {{h, w->id, w->parent && w->parent->wide ? -175 : -105}, {.item = i, .data = VIRTUEL(w) ? 0 : l->it[i].data}, {0}};
	if (w->parent && msg_send(w->parent->h, 0x4e, w->id, (LPARAM)&n, true)) { if ((w = win_of(h))) { l->edit = 0; l->editing = -1; w_DestroyWindow(eh); } return 0; }
	if (!(w = win_of(h)) || !win_of(eh)) return 0;
	w_SetFocus(eh);
	const char *s = win_of(eh)->text, *dot = strrchr(s, '.');
	msg_send(eh, 0xb1, 0, dot && dot > s ? u8_to_u16(s, dot - s, NULL, 0) : -1, true);
	redraw(w);
	return eh;
}

typedef int (WINAPI *LvCompare)(intptr_t, intptr_t, intptr_t);
static void lv_sort(Row *a, Row *tmp, int *ia, int *it, int n, LvCompare f, intptr_t arg) { // fusion : supporte un comparateur incoherent
	if (n < 2) return;
	int m = n / 2, i = 0, j = m, k = 0;
	lv_sort(a, tmp, ia, it, m, f, arg);
	lv_sort(a + m, tmp, ia ? ia + m : NULL, it, n - m, f, arg);
	while (i < m && j < n) {
		bool first = (ia ? f(ia[i], ia[j], arg) : f(a[i].data, a[j].data, arg)) <= 0;
		if (ia) it[k] = ia[first ? i : j];
		tmp[k++] = a[first ? i++ : j++];
	}
	while (i < m) { if (ia) it[k] = ia[i]; tmp[k++] = a[i++]; }
	while (j < n) { if (ia) it[k] = ia[j]; tmp[k++] = a[j++]; }
	memcpy(a, tmp, n * sizeof *a);
	if (ia) memcpy(ia, it, n * sizeof *ia);
}
static void set_column(Lv *l, int i, const LvCol *v, bool wide) {
	Col *c = &l->c.col[i];
	if (v->mask & 1) c->fmt = (c->fmt & ~0x3) | (v->fmt & 3);
	if (v->mask & 2) c->width = iclamp(v->cx, 0, 8192);
	if (v->mask & 4) { free(c->text); c->text = from_wide_arg(v->text, wide); }
}
static bool column_add(Cols *c, int at, Col v) {
	Col *a = c->ncol < 256 ? realloc(c->col, (c->ncol + 1) * sizeof *a) : NULL;
	if (!a || at < 0) { if (a) c->col = a; free(v.text); return false; }
	c->col = a;
	at = imin(at, c->ncol);
	memmove(a + at + 1, a + at, (c->ncol - at) * sizeof *a);
	a[at] = v;
	c->ncol++;
	return true;
}
static void column_drop(Cols *c, int i) {
	free(c->col[i].text);
	memmove(c->col + i, c->col + i + 1, (c->ncol - i - 1) * sizeof *c->col);
	c->ncol--;
}
static int column_best(Win *w, Lv *l, int i, bool title) { // largeur du texte le plus long
	HWND h = w->h;
	int size = control_font_size(w), font = font_of(w), iw, ih;
	int best = title && l->c.col[i].text ? text_w(font, size, l->c.col[i].text) + 20 : 0, extra = i ? 14 : 14 + lv_box(l);
	icon_size(l, 1, &iw, &ih);
	if (!i && iw) extra += iw + 4;
	for (int k = 0; k < imin(l->n, 2000); k++) {
		char *t = lv_get(w, k, i, NULL);
		best = imax(best, text_w(font, size, t) + extra);
		free(t);
		if (!win_of(h) || i >= l->c.ncol) return -1;
	}
	return best;
}

static void scroll_to(Win *w, Lv *l, int sx, int sy) {
	Geo g = geometry_of(w, l);
	if (l->editing >= 0) { HWND h = w->h; edit_end(w, l, true); if (!(w = win_of(h))) return; }
	l->sx = sx; l->sy = sy;
	clamp_scroll(w, l, &g);
	refresh(w, l);
}
#define SLOW_ID 0xed17
static void mouse_down(Win *w, Lv *l, int msg, Point pt) {
	HWND h = w->h;
	if (l->editing >= 0) { edit_end(w, l, true); if (!(w = win_of(h))) return; }
	bool had = focus_win == w;
	w_KillTimer(h, SLOW_ID);
	l->slow = -1;
	w_SetFocus(h); if (!(w = win_of(h))) return;
	Geo g = geometry_of(w, l);
	int head = lv_head(w), cw, ch, sub;
	win_client(w, &cw, &ch);
	if (g.vbar && pt.x >= g.view_w && pt.y >= head) {
		if (sbar_down(rect(g.view_w, head, SCROLL_W, g.view_h), true, &l->sy, g.view_h, g.total_h, pt, &l->vd)) w_SetCapture(h);
		if ((w = win_of(h))) scroll_to(w, l, l->sx, l->sy);
		return;
	}
	if (g.hbar && pt.y >= head + g.view_h) {
		if (sbar_down(rect(0, ch - SCROLL_W, g.view_w, SCROLL_W), false, &l->sx, g.view_w, g.total_w, pt, &l->hd)) w_SetCapture(h);
		if ((w = win_of(h))) scroll_to(w, l, l->sx, l->sy);
		return;
	}
	unsigned where;
	int k = lv_at(w, l, pt.x, pt.y, &sub, &where);
	if (where == 8) { lv_state(w, l, k, (l->it[k].state & 0xf000) == 0x2000 ? 0x1000 : 0x2000, 0xf000); return; }
	bool many = !(w->style & 4), ok = true, ctrl = key_state(0x11), shift = key_state(0x10);
	if (had && msg == 0x201 && w->style & 0x200 && k >= 0 && sub == 0 && !ctrl && !shift && (l->it[k].state & 3) == 3) {
		int chosen = 0;
		for (int j = 0; j < l->n && chosen < 2; j++) chosen += (l->it[j].state & 2) != 0;
		if (chosen == 1) l->slow = k;
	}
	if (k < 0) {
		if (!ctrl && !shift) for (int j = 0; j < l->n && ok; j++) ok = lv_state(w, l, j, 0, 2);
		if (ok && many && msg == 0x201 && (w = win_of(h))) {
			l->band = true; l->bx = l->bx1 = pt.x + l->sx; l->by = l->by1 = pt.y - head + l->sy;
			w_SetCapture(h);
		}
	} else if (many && ctrl && msg == 0x201) { ok = lv_state(w, l, k, (l->it[k].state & 2 ? 0 : 2) | 1, 3); l->mark = k; }
	else if (many && shift && l->mark >= 0 && msg == 0x201) { for (int j = 0; j < l->n && ok; j++) ok = lv_state(w, l, j, j >= imin(k, l->mark) && j <= imax(k, l->mark) ? 2 : 0, 2); if (ok) ok = lv_state(w, l, k, 1, 1); }
	else if (!(l->it[k].state & 2)) { ok = lv_only(w, l, k); if (ok) l->mark = k; }
	else ok = lv_state(w, l, k, 1, 1); // deja choisie : le choix reste, pour glisser le lot
	if (!ok || !(w = win_of(h))) return;
	if (msg == 0x203 && k >= 0) {
		lv_notify(w, -3, k, sub, 0, 0, 0, pt);
		if ((w = win_of(h))) lv_notify(w, -114, k, sub, 0, 0, 0, pt); // LVN_ITEMACTIVATE
		return;
	}
	if (msg == 0x203) { lv_notify(w, -3, -1, 0, 0, 0, 0, pt); return; }
	if (!l->band) { l->press = k; l->press_x = pt.x; l->press_y = pt.y; w_SetCapture(h); }
}

static LRESULT WINAPI lv_proc(HWND h, unsigned m, WPARAM wp, LPARAM lp) {
	Win *w = win_of(h);
	if (!w) return 0;
	Lv *l = lv_of(w);
	int i = (int)wp;
	bool in = i >= 0 && i < l->n;
	Point pt = {(int16_t)lp, (int16_t)(lp >> 16)};
	switch (m) {
	case 0x0f: header_need(w, l); if ((w = win_of(h))) lv_paint(w, l); return 0;
	case 0x14: return 1;
	case 0x87: return 0x81;
	case 0x1000: return colorref(l->bg) & 0xffffff;
	case 0x1001: if ((uint32_t)lp != 0xffffffff) l->bg = colorref(lp); redraw(w); return 1;
	case 0x1023: return colorref(l->fg) & 0xffffff;
	case 0x1024: l->fg = colorref(lp); redraw(w); return 1;
	case 0x1025: return colorref(l->bg) & 0xffffff;
	case 0x1026: return 1;
	case 0x1002: return wp < 3 ? (LRESULT)l->lists[wp] : 0;
	case 0x1003: { if (wp > 2) return 0; void *old = l->lists[wp]; l->lists[wp] = (void *)lp; refresh(w, l); return (LRESULT)old; }
	case 0x1004: return l->n;
	case 0x1007: case 0x104d: { // LVM_INSERTITEM
		const LvItem *v = (const LvItem *)lp;
		if (v->sub || VIRTUEL(w) || !lv_room(l, l->n + 1)) return -1;
		Row r = {.image = v->mask & 2 ? v->image : 0, .data = v->mask & 4 ? v->data : 0, .state = v->mask & 8 ? v->state : 0}; // a l insertion Windows ignore stateMask (7-Zip compte dessus)
		if (l->ext & 4 && !(r.state & 0xf000)) r.state |= 0x1000;
		if (v->mask & 1) lv_text(&r, 0, lv_arg(v->text, m == 0x104d));
		int at = iclamp(v->item, 0, l->n);
		const char *mine = r.ntext && r.text[0] ? r.text[0] : "";
		if (w->style & 0x30 && mine != APPEL) for (at = 0; at < l->n; at++) { // tri croissant ou decroissant
			const char *o = l->it[at].ntext && l->it[at].text[0] ? l->it[at].text[0] : "";
			int d = strcasecmp(o, mine);
			if (w->style & 0x10 ? d > 0 : d < 0) break;
		}
		memmove(l->it + at + 1, l->it + at, (l->n - at) * sizeof *l->it);
		l->it[at] = r;
		l->n++;
		if (l->focus >= at) l->focus++;
		redraw(w);
		return at;
	}
	case 0x1006: case 0x104c: case 0x102e: case 0x1074: { // LVM_SETITEM, LVM_SETITEMTEXT
		const LvItem *v = (const LvItem *)lp;
		bool only = m == 0x102e || m == 0x1074;
		int at = only ? i : v->item;
		if (at < 0 || at >= l->n || VIRTUEL(w)) return 0;
		Row *r = &l->it[at];
		if (only || v->mask & 1) lv_text(r, v->sub, lv_arg(v->text, m >= 0x104c));
		if (!only && !v->sub) {
			if (v->mask & 2) r->image = v->image;
			if (v->mask & 4) r->data = v->data;
			if (v->mask & 8) lv_state(w, l, at, v->state, v->state_mask);
		}
		redraw(w);
		return 1;
	}
	case 0x1005: case 0x104b: case 0x102d: case 0x1073: { // LVM_GETITEM, LVM_GETITEMTEXT
		LvItem *v = (LvItem *)lp;
		bool only = m == 0x102d || m == 0x1073, wide = m >= 0x104b;
		int at = only ? i : v->item, len = 0;
		if (at < 0 || at >= l->n) return 0;
		const Row *r = &l->it[at];
		if (!only) {
			if (v->mask & 2) v->image = r->image;
			if (v->mask & 4) v->data = r->data;
			if (v->mask & 8) v->state = r->state & v->state_mask;
		}
		if ((only || v->mask & 1) && v->text && v->ntext > 0) {
			void *out = v->text;
			int cap = v->ntext;
			char *t = lv_get(w, at, imax(0, v->sub), NULL);
			to_buffer(t, out, cap, wide);
			len = wide ? (int)wlen(out) : (int)strlen(out);
			free(t);
		}
		return only ? len : 1;
	}
	case 0x1008: if (!in) return 0; if (!VIRTUEL(w)) lv_notify(w, -103, i, 0, 0, 0, 0, (Point){0, 0}); if (!win_of(h) || i >= l->n) return 1; lv_delete(l, i); redraw(w); return 1;
	case 0x1009: edit_end(w, l, false); if (!(w = win_of(h))) return 1; if (l->n) lv_notify(w, -104, -1, 0, 0, 0, 0, (Point){0, 0}); if (!win_of(h)) return 1; while (l->n) lv_delete(l, l->n - 1); l->sy = l->sx = 0; l->focus = l->mark = -1; refresh(w, l); return 1;
	case 0x102f: { // LVM_SETITEMCOUNT
		if (!VIRTUEL(w)) return 1;
		if (i < 0 || !lv_room(l, i)) return 0;
		if (i > l->n) memset(l->it + l->n, 0, (i - l->n) * sizeof *l->it);
		l->n = i;
		if (l->focus >= i) l->focus = -1;
		redraw(w);
		return 1;
	}
	case 0x100c: { // LVM_GETNEXTITEM
		uint32_t need = (lp & 1 ? 1 : 0) | (lp & 2 ? 2 : 0);
		int step = lp & 0x100 ? -1 : 1;
		for (int k = i < 0 ? (step < 0 ? l->n - 1 : 0) : i + step; k >= 0 && k < l->n; k += step) if ((l->it[k].state & need) == need) return k;
		return -1;
	}
	case 0x100d: case 0x1053: { // LVM_FINDITEM
		const struct { unsigned flags; const void *text; intptr_t data; } *f = (const void *)lp;
		char *t = f->flags & 1 ? NULL : from_wide_arg(f->text, m == 0x1053);
		int found = -1;
		for (int k = i + 1; k < l->n && found < 0 && !VIRTUEL(w); k++) {
			const char *o = l->it[k].ntext && l->it[k].text[0] ? l->it[k].text[0] : "";
			if (!t ? l->it[k].data == f->data : f->flags & 8 ? !strncasecmp(o, t, strlen(t)) : !strcasecmp(o, t)) found = k;
		}
		free(t);
		return found;
	}
	case 0x100e: case 0x1038: { // LVM_GETITEMRECT, LVM_GETSUBITEMRECT
		if (!in) return 0;
		WRect *o = (WRect *)lp;
		Geo g = geometry_of(w, l);
		Rect c = cell_rect(w, l, &g, i);
		int code = o->left, iw, ih;
		icon_size(l, view(w) == V_ICON ? 0 : 1, &iw, &ih);
		if (view(w) == V_REPORT) {
			if (m == 0x1038 && o->top > 0) c = column_rect(l, iclamp(o->top, 0, 255), c);
			else { c.w = cols_width(&l->c); if (code == 2) { c = column_rect(l, 0, c); c.x += 6 + lv_box(l) + (iw ? iw + 4 : 0); c.w -= 6 + lv_box(l) + (iw ? iw + 4 : 0); } }
		}
		if (code == 1) c = view(w) == V_ICON ? rect(c.x + (c.w - iw) / 2, c.y + 6, iw, ih) : rect(c.x + 6 + lv_box(l), c.y + (c.h - ih) / 2, iw, ih);
		if (code == 2 && view(w) == V_ICON) c = rect(c.x, c.y + ih + 8, c.w, c.h - ih - 8);
		*o = (WRect){c.x, c.y, c.x + c.w, c.y + c.h};
		return 1;
	}
	case 0x1010: { if (!in) return 0; Geo g = geometry_of(w, l); Rect c = cell_rect(w, l, &g, i); *(Point *)lp = (Point){c.x, c.y}; return 1; }
	case 0x100f: case 0x1031: case 0x1016: redraw(w); return 1; // position des icones, arranger
	case 0x1014: scroll_to(w, l, l->sx + (int)wp, l->sy + (int)lp); return 1;
	case 0x1029: *(Point *)lp = (Point){l->sx, l->sy}; return view(w) != V_REPORT;
	case 0x1012: case 0x1039: { struct { Point pt; unsigned flags; int item, sub; } *t = (void *)lp; int sub; t->item = lv_at(w, l, t->pt.x, t->pt.y, &sub, &t->flags); if (m == 0x1039) t->sub = sub; return t->item; }
	case 0x1013: if (!in) return 0; lv_reveal(w, l, i); return 1;
	case 0x1015: case 0x102a: redraw(w); return 1;
	case 0x1017: case 0x1076: return edit_begin(w, l, i);
	case 0x1018: return l->edit;
	case 0x101f: header_need(w, l); return l->header;
	case 0x101b: case 0x1061: { // LVM_INSERTCOLUMN
		const LvCol *v = (const LvCol *)lp;
		int at = imin(imax(i, 0), l->c.ncol);
		if (i < 0 || !column_add(&l->c, at, (Col){v->mask & 4 ? from_wide_arg(v->text, m == 0x1061) : NULL, v->mask & 2 ? iclamp(v->cx, 0, 8192) : 10, v->mask & 1 ? v->fmt & 3 : 0, -1, 0})) return -1;
		if (at < l->c.ncol - 1) for (int k = 0; k < l->n && !VIRTUEL(w); k++) if (at < l->it[k].ntext) { // les textes suivent leur colonne
			Row *r = &l->it[k];
			lv_text(r, r->ntext, NULL);
			memmove(r->text + at + 1, r->text + at, (r->ntext - at - 1) * sizeof *r->text);
			r->text[at] = NULL;
		}
		header_need(w, l);
		if ((w = win_of(h))) refresh(w, l);
		return at;
	}
	case 0x101a: case 0x1060: if (i < 0 || i >= l->c.ncol) return 0; set_column(l, i, (const LvCol *)lp, m == 0x1060); refresh(w, l); return 1;
	case 0x1019: case 0x105f: { LvCol *v = (LvCol *)lp; if (i < 0 || i >= l->c.ncol) return 0; const Col *c = &l->c.col[i]; if (v->mask & 1) v->fmt = c->fmt; if (v->mask & 2) v->cx = c->width; if (v->mask & 4 && v->text && v->ntext > 0) to_buffer(c->text ? c->text : "", v->text, v->ntext, m == 0x105f); if (v->mask & 8) v->sub = i; return 1; }
	case 0x101c: {
		if (i < 0 || i >= l->c.ncol) return 0;
		column_drop(&l->c, i);
		for (int k = 0; k < l->n && !VIRTUEL(w); k++) if (i < l->it[k].ntext) { Row *r = &l->it[k]; lv_text(r, i, NULL); memmove(r->text + i, r->text + i + 1, (r->ntext - i - 1) * sizeof *r->text); r->ntext--; }
		refresh(w, l);
		return 1;
	}
	case 0x101d: return i >= 0 && i < l->c.ncol ? l->c.col[i].width : 0;
	case 0x101e: { // LVM_SETCOLUMNWIDTH ; -1 : au texte le plus long, -2 : au titre aussi (la derniere prend la place restante)
		int cx = (int16_t)lp, cw, ch;
		if (view(w) != V_REPORT) { if (view(w) == V_LIST && i >= 0 && i < l->c.ncol && cx > 0) l->c.col[i].width = cx; return 1; }
		if (i < 0 || i >= l->c.ncol) return 0;
		if (cx < 0) {
			int best = column_best(w, l, i, cx == -2);
			if (best < 0 || !(w = win_of(h))) return 0;
			if (cx == -2 && i == l->c.ncol - 1) { win_client(w, &cw, &ch); int used = cols_width(&l->c) - l->c.col[i].width; best = imax(best, cw - used - (l->n * lv_row(l) > ch - lv_head(w) ? SCROLL_W : 0)); }
			cx = best;
		}
		l->c.col[i].width = cx;
		refresh(w, l);
		return 1;
	}
	case 0x103a: return 1;
	case 0x103b: { for (int k = 0; k < i && k < l->c.ncol; k++) ((int *)lp)[k] = k; return i <= l->c.ncol; }
	case 0x1027: return view(w) == V_REPORT ? l->sy / imax(1, lv_row(l)) : 0;
	case 0x1028: { Geo g = geometry_of(w, l); return view(w) == V_REPORT ? imax(1, g.view_h / g.ch) : l->n; }
	case 0x1033: { int cw, ch; cell_size(w, l, &cw, &ch); return (uint16_t)cw | (uint32_t)(uint16_t)ch << 16; }
	case 0x1035: { l->cell_w = (int16_t)lp == -1 ? 0 : (uint16_t)lp; l->cell_h = (int16_t)(lp >> 16) == -1 ? 0 : (uint16_t)(lp >> 16); redraw(w); return 0; }
	case 0x102b: { // LVM_SETITEMSTATE ; -1 : toutes les lignes
		uint32_t v = ((const LvItem *)lp)->state, mask = ((const LvItem *)lp)->state_mask;
		if (i == -1) { for (int k = 0; k < l->n; k++) if (!lv_state(w, l, k, v, mask)) return 1; return 1; }
		if (!in) return 0;
		if (w->style & 4 && v & mask & 2) for (int k = 0; k < l->n; k++) if (k != i && l->it[k].state & 2 && !lv_state(w, l, k, 0, 2)) return 1;
		lv_state(w, l, i, v, mask);
		return 1;
	}
	case 0x102c: return in ? l->it[i].state & (uint32_t)lp : 0;
	case 0x1030: case 0x1051: { // LVM_SORTITEMS (avec les donnees), LVM_SORTITEMSEX (avec les numeros)
		int n = l->n;
		if (n < 2) return 1;
		Row *tmp = malloc(n * sizeof *tmp), *copy = malloc(n * sizeof *copy);
		int *ia = m == 0x1051 ? malloc(n * sizeof *ia) : NULL, *it = ia ? malloc(n * sizeof *it) : NULL;
		bool ok = tmp && copy && !VIRTUEL(w) && (m == 0x1030 || it);
		if (ok) {
			memcpy(copy, l->it, n * sizeof *copy);
			for (int k = 0; ia && k < n; k++) ia[k] = k;
			lv_sort(copy, tmp, ia, it, n, (LvCompare)lp, (intptr_t)wp);
			if (win_of(h) && l->n == n) memcpy(l->it, copy, n * sizeof *copy); // le comparateur n'a pas le droit de toucher a la liste
			l->focus = -1;
			for (int k = 0; k < l->n; k++) if (l->it[k].state & 1) l->focus = k;
			redraw(w);
		}
		free(tmp); free(copy); free(ia); free(it);
		return ok;
	}
	case 0x1032: { int c = 0; for (int k = 0; k < l->n; k++) c += (l->it[k].state & 2) != 0; return c; }
	case 0x1036: { uint32_t old = l->ext; l->ext = wp ? (old & ~(uint32_t)wp) | ((uint32_t)lp & (uint32_t)wp) : (uint32_t)lp; if (l->ext & 4 && !(old & 4)) for (int k = 0; k < l->n; k++) if (!(l->it[k].state & 0xf000)) l->it[k].state |= 0x1000; redraw(w); return old; }
	case 0x1037: return l->ext;
	case 0x103c: { int old = l->hot; l->hot = i; redraw(w); return old; }
	case 0x103d: return l->hot;
	case 0x1042: return l->mark;
	case 0x1043: { int old = l->mark; l->mark = (int)lp; return old; }
	case 0x108c: redraw(w); return 0;
	case 0x108e: if (wp <= 3) { static const uint8_t st[] = {0, 1, 2, 3}; w->style = (w->style & ~3u) | st[wp]; l->sx = l->sy = 0; refresh(w, l); return 1; } return -1;
	case 0x108f: return view(w);
	case 0x1011: case 0x1057: { char *t = from_wide_arg((const void *)lp, m == 0x1057); int r = text_w(font_of(w), control_font_size(w), t); free(t); return r; }
	case 0x201: case 0x203: case 0x204: mouse_down(w, l, m, pt); return 0;
	case 0x200: {
		if (l->vd.on) { Geo g = geometry_of(w, l); sbar_move(rect(g.view_w, lv_head(w), SCROLL_W, g.view_h), true, &l->sy, g.view_h, g.total_h, pt, &l->vd); scroll_to(w, l, l->sx, l->sy); return 0; }
		if (l->hd.on) { Geo g = geometry_of(w, l); int cw, ch; win_client(w, &cw, &ch); sbar_move(rect(0, ch - SCROLL_W, g.view_w, SCROLL_W), false, &l->sx, g.view_w, g.total_w, pt, &l->hd); scroll_to(w, l, l->sx, l->sy); return 0; }
		if (l->band) {
			Geo g = geometry_of(w, l);
			int head = lv_head(w);
			if (pt.y < head) l->sy -= g.ch; else if (pt.y > head + g.view_h) l->sy += g.ch;
			clamp_scroll(w, l, &g);
			l->bx1 = imax(0, pt.x + l->sx); l->by1 = imax(0, pt.y - head + l->sy);
			redraw(w);
			band_select(w, l);
			return 0;
		}
		if (l->press >= 0 && capture_win == w && !l->dragging && (abs(pt.x - l->press_x) > 4 || abs(pt.y - l->press_y) > 4)) {
			int k = l->press;
			l->press = -1;
			l->dragging = true;
			bool right = key_state(2);
			w_ReleaseCapture();
			if ((w = win_of(h))) lv_notify(w, right ? -111 : -109, k, 0, 0, 0, 0, pt);
			if ((w = win_of(h))) l->dragging = false;
			return 0;
		}
		unsigned where;
		int k = lv_at(w, l, pt.x, pt.y, NULL, &where);
		if (k != l->hot) { l->hot = k; redraw(w); }
		return 0;
	}
	case 0x2a3: if (l->hot >= 0) { l->hot = -1; redraw(w); } return 0;
	case 0x202: case 0x205: {
		bool was = l->press >= 0 || (capture_win == w && !l->vd.on && !l->hd.on && !l->band);
		if (l->vd.on || l->hd.on || l->band) {
			bool banded = l->band;
			l->vd.on = l->hd.on = l->band = false; l->press = -1;
			if (capture_win == w) w_ReleaseCapture();
			if (!(w = win_of(h))) return 0;
			redraw(w);
			if (banded) lv_notify(w, -2, -1, 0, 0, 0, 0, pt); // NM_CLICK apres le lasso, comme Windows (7-Zip y refait sa barre d'etat)
			return 0;
		}
		int sub;
		int k = lv_at(w, l, pt.x, pt.y, &sub, NULL);
		int pressed = l->press;
		l->press = -1;
		if (capture_win == w) w_ReleaseCapture();
		if (!(w = win_of(h))) return 0;
		if (m == 0x202 && k >= 0 && k == l->slow && pressed == k) w_SetTimer(h, SLOW_ID, 500, NULL); // le double-clic l'annule
		if (m == 0x202 && was && pressed >= 0 && pressed == k && !key_state(0x11) && !key_state(0x10)) { if (!lv_only(w, l, k) || !(w = win_of(h))) return 0; }
		if (pt.y >= lv_head(w)) {
			if (lv_notify(w, m == 0x202 ? -2 : -5, k, sub, 0, 0, 0, pt)) return 0;
			if (m == 0x205 && (w = win_of(h))) w_DefWindowProcW(h, m, wp, lp); // WM_CONTEXTMENU
		}
		return 0;
	}
	case 0x215: l->vd.on = l->hd.on = l->band = false; return 0;
	case 0x113: {
		if (wp != SLOW_ID) break;
		w_KillTimer(h, SLOW_ID);
		int k = l->slow;
		l->slow = -1;
		if (focus_win == w && k >= 0 && k < l->n && l->it[k].state & 2) edit_begin(w, l, k);
		return 0;
	}
	case 0x100: {
		struct { NmHdr hdr; uint16_t vk; uint32_t flags; } __attribute__((packed)) n = {{h, w->id, -155}, (uint16_t)wp, 0};
		if (w->parent) msg_send(w->parent->h, 0x4e, w->id, (LPARAM)&n, true);
		if (!(w = win_of(h))) return 0;
		Geo g = geometry_of(w, l);
		int v = view(w), page = v == V_LIST ? g.per : imax(1, g.view_h / imax(1, g.ch)) * g.per, k = l->focus;
		if (wp == 0x0d) { lv_notify(w, -4, k, 0, 0, 0, 0, (Point){0, 0}); if ((w = win_of(h)) && k >= 0) lv_notify(w, -114, k, 0, 0, 0, 0, (Point){0, 0}); return 0; }
		if (wp == 0x20 && l->ext & 4 && k >= 0) { lv_state(w, l, k, (l->it[k].state & 0xf000) == 0x2000 ? 0x1000 : 0x2000, 0xf000); return 0; }
		int up = v == V_LIST ? 1 : g.per, side = v == V_LIST ? g.per : 1;
		if (wp == 0x26) k -= up; else if (wp == 0x28) k += up; else if (wp == 0x25 && v != V_REPORT) k -= side; else if (wp == 0x27 && v != V_REPORT) k += side;
		else if (wp == 0x25 || wp == 0x27) { scroll_to(w, l, l->sx + (wp == 0x25 ? -40 : 40), l->sy); return 0; }
		else if (wp == 0x21) k -= page; else if (wp == 0x22) k += page; else if (wp == 0x24) k = 0; else if (wp == 0x23) k = l->n - 1; else return 0;
		if (!l->n) return 0;
		k = iclamp(k, 0, l->n - 1);
		if (key_state(0x10) && !(w->style & 4) && l->mark >= 0) {
			for (int j = 0; j < l->n; j++) if (!lv_state(w, l, j, j >= imin(k, l->mark) && j <= imax(k, l->mark) ? 2 : 0, 2)) return 0;
			if (lv_state(w, l, k, 1, 1)) lv_reveal(w, l, k);
		} else if (lv_only(w, l, k)) { l->mark = k; lv_reveal(w, l, k); }
		return 0;
	}
	case 0x102: { // frappe : la premiere ligne qui commence par cette lettre
		if (wp <= 32 || !l->n || VIRTUEL(w)) return 0;
		wchar16 u = wp;
		char t[8] = {0};
		u16_to_u8(&u, 1, t, 7);
		for (int k = 1; k <= l->n; k++) {
			int j = (imax(l->focus, -1) + k) % l->n;
			const char *o = l->it[j].ntext && l->it[j].text[0] ? l->it[j].text[0] : "";
			if (!strncasecmp(o, t, strlen(t))) { if (lv_only(w, l, j)) { l->mark = j; lv_reveal(w, l, j); } break; }
		}
		return 0;
	}
	case 0x20a: case 0x20e: {
		int d = (int16_t)(wp >> 16);
		Geo g = geometry_of(w, l);
		if (m == 0x20e || view(w) == V_LIST || !g.vbar) scroll_to(w, l, l->sx + (m == 0x20e ? d : -d) / 2, l->sy);
		else scroll_to(w, l, l->sx, l->sy - d * imax(1, view(w) == V_REPORT ? 3 * g.ch : g.ch) / 120);
		return 0;
	}
	case 0x111: if (l->edit && (HWND)lp == l->edit && (wp >> 16) == 0x200) { edit_end(w, l, true); return 0; } return 0;
	case 0x4e: { // l'en-tete previent sa liste
		const NmHdr *n = (const NmHdr *)lp;
		if (n->from != l->header) break;
		const struct { NmHdr hdr; int item, button; void *p; } *hd = (const void *)lp;
		if (n->code == -322) lv_notify(w, -108, -1, hd->item, 0, 0, 0, (Point){0, 0});
		else if (n->code == -321) refresh(w, l);
		else if (n->code == -325 && hd->item >= 0 && hd->item < l->c.ncol) { int best = column_best(w, l, hd->item, true); if (best >= 0 && (w = win_of(h))) { l->c.col[hd->item].width = best; refresh(w, l); } }
		return 0;
	}
	case 7: case 8: redraw(w); if (l->edit && m == 8) return 0; lv_notify(w, m == 7 ? -7 : -8, -1, 0, 0, 0, 0, (Point){0, 0}); return 0;
	case 0x05: refresh(w, l); return 0;
	case 0x0a: redraw(w); return 0;
	case 0x7d: l->sx = l->sy = 0; refresh(w, l); return 0;
	case 0x30: w->font = (Gdi *)wp; if (l->header) msg_send(l->header, 0x30, wp, 1, true); redraw(w); return 0;
	case 0x31: return (LRESULT)w->font;
	case 0x82:
		for (int k = 0; k < l->n; k++) lv_free_row(&l->it[k]);
		for (int c = 0; c < l->c.ncol; c++) free(l->c.col[c].text);
		free(l->it); free(l->c.col); free(l);
		w->ctl = NULL;
		break;
	}
	return w_DefWindowProcW(h, m, wp, lp);
}

// --- en-tete de colonnes ------------------------------------------------------------------------------------------
typedef struct { uint32_t mask; int cx; void *text; void *bitmap; int ntext, fmt; intptr_t data; int image, order; } HdItem;
typedef struct { Cols own; int hot, press, resize, grab, start; } Header;
static Cols *head_cols(Win *w, Header *h) { return w->parent && w->parent->cls->builtin == CL_LISTVIEW && w->parent->ctl ? &((Lv *)w->parent->ctl)->c : &h->own; }
static LRESULT head_notify(Win *w, int code, int item) {
	if (!w->parent) return 0;
	HdItem it = {0};
	struct { NmHdr hdr; int item, button; HdItem *p; } n = {{w->h, w->id, code}, item, 0, &it};
	Header *h = w->ctl;
	Cols *c = head_cols(w, h);
	if (item >= 0 && item < c->ncol) it = (HdItem){.mask = 1, .cx = c->col[item].width, .fmt = c->col[item].fmt, .data = c->col[item].data};
	return msg_send(w->parent->h, 0x4e, w->id, (LPARAM)&n, true);
}
static int divider_at(const Cols *c, int x) { // colonne dont le bord droit est sous le pointeur
	int at = 0, found = -1;
	for (int i = 0; i < c->ncol; i++) { at += c->col[i].width; if (abs(x - at) <= 4) found = i; }
	return found;
}
static int column_at(const Cols *c, int x) { int at = 0; for (int i = 0; i < c->ncol; i++) { if (x >= at && x < at + c->col[i].width) return i; at += c->col[i].width; } return -1; }
static void head_set(Cols *c, int i, const HdItem *v, bool wide) {
	Col *k = &c->col[i];
	if (v->mask & 1) k->width = iclamp(v->cx, 0, 8192);
	if (v->mask & 2) { free(k->text); k->text = from_wide_arg(v->text, wide); }
	if (v->mask & 4) k->fmt = v->fmt;
	if (v->mask & 8) k->data = v->data;
	if (v->mask & 0x20) k->image = v->image;
}
static LRESULT WINAPI header_proc(HWND h, unsigned m, WPARAM wp, LPARAM lp) {
	Win *w = win_of(h);
	if (!w) return 0;
	Header *hd = w->ctl;
	if (!hd) { hd = w->ctl = calloc(1, sizeof *hd); hd->hot = hd->press = hd->resize = -1; }
	Cols *c = head_cols(w, hd);
	int i = (int)wp, x = (int16_t)lp;
	bool in = i >= 0 && i < c->ncol;
	switch (m) {
	case 0x0f: {
		Paint p;
		if (!paint_start(w, &p)) return 0;
		Rect r = p.r;
		int size = control_font_size(w), font = font_of(w), at = r.x;
		fill(r, C_FIELD);
		fill(rect(r.x, r.y + r.h - 1, r.w, 1), C_LINE);
		for (int k = 0; k < c->ncol; k++) {
			Col *col = &c->col[k];
			Rect cell = rect(at, r.y, col->width, r.h - 1);
			if (k == hd->press || (k == hd->hot && w->style & 2)) fill(cell, k == hd->press ? C_PRESS : C_HOVER);
			int sort = col->fmt & 0x600, fmt = col->fmt & 3;
			text(rect(cell.x + 8, cell.y, imax(0, cell.w - 14 - (sort ? 14 : 0)), cell.h), fmt == 1 ? RIGHT : fmt == 2 ? CENTER : LEFT, font, size, 0xff4a4a4a, col->text ? col->text : "");
			if (sort && cell.w > 24) {
				float cx = cell.x + cell.w - 12, cy = cell.y + cell.h / 2.0f, s = col->fmt & 0x400 ? 1 : -1;
				line(cx - 4, cy + 2 * s, cx, cy - 2 * s, 1.3f, C_DIM);
				line(cx, cy - 2 * s, cx + 4, cy + 2 * s, 1.3f, C_DIM);
			}
			at += col->width;
			fill(rect(at - 1, r.y + 4, 1, r.h - 9), C_LINE);
		}
		return 0;
	}
	case 0x14: return 1;
	case 0x20: return 1; // le curseur suit la position, dans WM_MOUSEMOVE
	case 0x200: {
		if (hd->resize >= 0 && hd->resize < c->ncol) {
			int width = imax(8, hd->start + x + w->x - hd->grab);
			if (width != c->col[hd->resize].width) {
				c->col[hd->resize].width = width;
				int item = hd->resize;
				redraw(w);
				head_notify(w, -321, item);
			}
			return 0;
		}
		set_cursor_for((void *)(uintptr_t)(divider_at(c, x) >= 0 ? 32644 : 32512));
		int k = column_at(c, x);
		if (k != hd->hot) { hd->hot = k; redraw(w); }
		return 0;
	}
	case 0x2a3: if (hd->hot >= 0) { hd->hot = -1; redraw(w); } return 0;
	case 0x201: case 0x203: {
		int d = divider_at(c, x);
		if (d >= 0) {
			if (m == 0x203) { head_notify(w, -325, d); return 0; }
			hd->resize = d; hd->grab = x + w->x; hd->start = c->col[d].width;
			w_SetCapture(h);
			head_notify(w, -326, d);
		} else if (w->style & 2) { hd->press = column_at(c, x); if (hd->press >= 0) { w_SetCapture(h); redraw(w); } }
		return 0;
	}
	case 0x202: {
		int press = hd->press, resize = hd->resize;
		hd->press = hd->resize = -1;
		if (capture_win == w) w_ReleaseCapture();
		if (!(w = win_of(h))) return 0;
		redraw(w);
		if (resize >= 0) head_notify(w, -327, resize);
		else if (press >= 0 && press == column_at(c, x)) head_notify(w, -322, press);
		return 0;
	}
	case 0x215: hd->press = hd->resize = -1; return 0;
	case 0x205: if (w->parent) head_notify(w, -5, -1); w_DefWindowProcW(h, m, wp, lp); return 0;
	case 0x1200: return c->ncol;
	case 0x1201: case 0x120a: { const HdItem *v = (const HdItem *)lp; int at = imin(imax(i, 0), c->ncol); if (!column_add(c, at, (Col){NULL, 0, 0, -1, 0})) return -1; head_set(c, at, v, m == 0x120a); redraw(w); return at; }
	case 0x1202: if (!in) return 0; column_drop(c, i); redraw(w); return 1;
	case 0x1203: case 0x120b: {
		HdItem *v = (HdItem *)lp;
		if (!in) return 0;
		const Col *k = &c->col[i];
		if (v->mask & 1) v->cx = k->width;
		if (v->mask & 2 && v->text && v->ntext > 0) to_buffer(k->text ? k->text : "", v->text, v->ntext, m == 0x120b);
		if (v->mask & 4) v->fmt = k->fmt | 0x4000;
		if (v->mask & 8) v->data = k->data;
		if (v->mask & 0x20) v->image = k->image;
		if (v->mask & 0x80) v->order = i;
		return 1;
	}
	case 0x1204: case 0x120c: if (!in) return 0; head_set(c, i, (const HdItem *)lp, m == 0x120c); redraw(w); if (w->parent && w->parent->cls->builtin == CL_LISTVIEW) invalidate(w->parent, false); return 1;
	case 0x1205: { struct { WRect *rc; struct { HWND h, after; int x, y, cx, cy; unsigned flags; } *pos; } *l = (void *)lp; l->pos->x = l->rc->left; l->pos->y = l->rc->top; l->pos->cx = l->rc->right - l->rc->left; l->pos->cy = LV_HEAD; l->pos->flags = 0x14; l->rc->top += LV_HEAD; return 1; }
	case 0x1207: { if (!in) return 0; int at = 0; for (int k = 0; k < i; k++) at += c->col[k].width; *(WRect *)lp = (WRect){at, 0, at + c->col[i].width, LV_HEAD}; return 1; }
	case 0x1208: { void *old = c->images; c->images = (void *)lp; return (LRESULT)old; }
	case 0x1209: return (LRESULT)c->images;
	case 0x1211: for (int k = 0; k < i && k < c->ncol; k++) ((int *)lp)[k] = k; return 1;
	case 0x1212: return 1;
	case 0x30: w->font = (Gdi *)wp; redraw(w); return 0;
	case 0x31: return (LRESULT)w->font;
	case 0x82:
		for (int k = 0; k < hd->own.ncol; k++) free(hd->own.col[k].text);
		free(hd->own.col); free(hd);
		w->ctl = NULL;
		break;
	}
	return w_DefWindowProcW(h, m, wp, lp);
}
void listes_init(void) {
	Class *c = class_add("SysListView32", lv_proc, true, CL_LISTVIEW);
	c->cursor = (void *)32512; c->style = 8;
	c = class_add("SysHeader32", header_proc, true, CL_HEADER);
	c->cursor = (void *)32512; c->style = 8;
}
