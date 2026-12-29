// Controles integres : bouton, texte fixe, champ de saisie, liste, liste deroulante, barre d'etat, progression.
#include "wnd.h"

int control_font_size(const Win *w) { return w->font ? w->font->size : 12; }
int font_of(const Win *w) { return w->font ? w->font->font : F_REG; }
// Prepare le moteur de dessin sur la toile ; r = zone client en coordonnees toile.
bool paint_start(Win *w, Paint *p) {
	w->invalid = false;
	w->erase = false;
	if (!win_shown(w)) return false;
	for (Win *c = w->child; c; c = c->next) if (VISIBLE(c)) invalidate(c, true); // on peint par-dessus : ils se repeignent
	DC *d = win_dc(w);
	gfx_target(d->px, d->w, d->h);
	gfx_clip(d->clip);
	int cw, ch;
	win_client(w, &cw, &ch);
	p->r = rect(d->ox, d->oy, cw, ch);
	p->top = top_of(w);
	p->top->dirty = true;
	dc_free(d);
	return true;
}
// Couleurs demandees par le parent (WM_CTLCOLOR*).
static void ctl_colors(Win *w, unsigned msg, uint32_t *bg, uint32_t *fg, bool *transparent) {
	DC *d = win_dc(w);
	d->text = C_TEXT;
	d->bkmode = 2;
	Gdi *b = w->parent ? (Gdi *)msg_send(w->parent->h, msg, (WPARAM)d, w->h, true) : NULL;
	*fg = d->text;
	*bg = msg == 0x133 || msg == 0x134 ? C_FIELD : C_FACE;
	if ((uintptr_t)b > 31 && b->type == O_BRUSH) { if (b->style) *transparent = true; else *bg = b->color; }
	else if ((uintptr_t)b > 0 && (uintptr_t)b <= 31) *bg = sys_color((int)(uintptr_t)b - 1);
	dc_free(d);
}
void redraw(Win *w) { w->invalid = true; }
void frame(Rect r, uint32_t c) {
	fill(rect(r.x, r.y, r.w, 1), c); fill(rect(r.x, r.y + r.h - 1, r.w, 1), c);
	fill(rect(r.x, r.y, 1, r.h), c); fill(rect(r.x + r.w - 1, r.y, 1, r.h), c);
}
// "&Fichier" -> "Fichier" ; renvoie la position de la lettre soulignee
int strip_amp(const char *s, char *o, size_t n) {
	int at = -1;
	size_t k = 0;
	for (; *s && k + 1 < n; s++) {
		if (*s == '&') { if (s[1] == '&') s++; else { at = k; continue; } }
		o[k++] = *s;
	}
	o[k] = 0;
	return at;
}
void text_lines(Rect r, int align, int font, int size, uint32_t color, const char *s, bool wrap, bool vcenter) {
	int lh = font_height(size), n = 0;
	char line[1024];
	const char *starts[64];
	int lens[64];
	for (const char *p = s; *p && n < 64;) {
		int len = strcspn(p, "\r\n");
		if (wrap) {
			int best = len, last = 0;
			for (int i = 1; i <= len && i < 1023; i++) if (i == len || p[i] == ' ') {
				memcpy(line, p, i); line[i] = 0;
				if (text_w(font, size, line) > r.w) { if (last) best = last; else best = i; break; }
				last = i;
			}
			len = best;
		}
		starts[n] = p; lens[n++] = imin(len, 1023);
		p += len;
		while (wrap && *p == ' ') p++;
		if (*p == '\r') p++;
		if (*p == '\n') p++;
	}
	int y = r.h < lh ? r.y - imin(lh - r.h, 2) : vcenter ? r.y + (r.h - n * lh) / 2 : r.y; // case basse : remonter pour garder les jambages
	Rect old = gfx_clip(r);
	for (int i = 0; i < n; i++, y += lh) {
		memcpy(line, starts[i], lens[i]); line[lens[i]] = 0;
		int w = text_w(font, size, line);
		int x = align == CENTER ? r.x + (r.w - w) / 2 : align == RIGHT ? r.x + r.w - w : r.x;
		text_at(font, size, x, y + (size * 97 + 50) / 100, color, line);
	}
	gfx_unclip(old);
}
void owner_draw(Win *w, unsigned type, int item, uintptr_t data, int state, WRect rc) {
	struct { uint32_t type, id, item, action, state; HWND hwnd; DC *dc; WRect rc; uintptr_t data; } di;
	DC *d = win_dc(w);
	di.type = type; di.id = w->id; di.item = item; di.action = 1; di.state = state; di.hwnd = w->h; di.dc = d; di.rc = rc; di.data = data;
	if (w->parent) msg_send(w->parent->h, 0x2b, w->id, (LPARAM)&di, true);
	dc_free(d);
}

// Cadre d'un pixel autour d'un controle a bordure (dessine dans la marge, hors de sa zone client).
void edge(Win *w, Paint *p, uint32_t color) {
	if (!w->parent || !(w->style & 0x00800000 || w->exstyle & 0x200)) return;
	DC *d = win_dc(w->parent);
	gfx_target(d->px, d->w, d->h);
	gfx_clip(d->clip);
	dc_free(d);
	frame(rect(p->r.x - 1, p->r.y - 1, p->r.w + 2, p->r.h + 2), color);
	paint_start(w, p);
}

// --- barre de defilement commune (dessinee par les controles) --------------------------------------
static int thumb(int length, int page, int total) { return iclamp((int)((int64_t)length * page / imax(1, total)), 24, imax(24, length)); }
void sbar_paint(Rect r, bool vert, int pos, int page, int total, bool hot) {
	int length = (vert ? r.h : r.w) - 4, th = thumb(length, page, total), room = imax(0, total - page);
	int at = 2 + (room ? (int)((int64_t)(length - th) * iclamp(pos, 0, room) / room) : 0);
	fill(r, 0xfff6f6f6);
	int thick = hot ? 8 : 6, side = ((vert ? r.w : r.h) - thick) / 2;
	fill_round(vert ? rect(r.x + side, r.y + at, thick, th) : rect(r.x + at, r.y + side, th, thick), thick / 2, C_ALL, hot ? 0xff808080 : 0xffb4b4b4);
}
// Clic : saisit le curseur (vrai : capturer la souris) ou avance d'une page.
bool sbar_down(Rect r, bool vert, int *pos, int page, int total, Point pt, ScrollDrag *d) {
	int length = (vert ? r.h : r.w) - 4, th = thumb(length, page, total), room = imax(0, total - page), p = vert ? pt.y - r.y : pt.x - r.x;
	int at = 2 + (room ? (int)((int64_t)(length - th) * iclamp(*pos, 0, room) / room) : 0);
	if (p >= at && p < at + th) { d->on = true; d->grab = p - at; return true; }
	*pos = iclamp(*pos + (p < at ? -page : page), 0, room);
	return false;
}
void sbar_move(Rect r, bool vert, int *pos, int page, int total, Point pt, ScrollDrag *d) {
	int length = (vert ? r.h : r.w) - 4, th = thumb(length, page, total), room = imax(0, total - page), p = vert ? pt.y - r.y : pt.x - r.x;
	if (length > th) *pos = iclamp((int)((int64_t)(p - d->grab - 2) * room / (length - th)), 0, room);
}

// --- bouton ----------------------------------------------------------------------------------------
typedef struct { int check; bool down, hot; void *image; } Button;
static void button_click(Win *w) {
	Button *b = w->ctl;
	int t = w->style & 15;
	HWND h = w->h;
	if (t == 3) b->check = !b->check;
	else if (t == 6) b->check = (b->check + 1) % 3;
	else if (t == 9 && w->parent) { // un seul bouton radio coche dans son groupe
		Win *first = w->parent->child;
		for (Win *c = w->parent->child; c && c != w; c = c->next) if (c->style & 0x20000) first = c;
		for (Win *c = first; c; c = c->next) {
			if (c != first && c->style & 0x20000) break;
			if (c->cls->builtin == CL_BUTTON && (c->style & 15) == 9 && c->ctl) { ((Button *)c->ctl)->check = c == w; redraw(c); }
		}
	}
	redraw(w);
	if (win_of(h)) notify_parent(w, 0);
}
static void button_paint(Win *w) {
	Button *b = w->ctl;
	Paint p;
	int t = w->style & 15, size = control_font_size(w), font = font_of(w);
	if (!paint_start(w, &p)) return;
	Rect r = p.r;
	uint32_t bg = C_FACE, fg = C_TEXT;
	bool clear = false;
	ctl_colors(w, 0x135, &bg, &fg, &clear);
	if (DISABLED(w)) fg = C_DIM;
	if (t == 0xb) {
		int cw, ch;
		win_client(w, &cw, &ch);
		owner_draw(w, 4, 0, 0, (b->down ? 1 : 0) | (DISABLED(w) ? 4 : 0) | (focus_win == w ? 0x10 : 0), (WRect){0, 0, cw, ch});
		return;
	}
	paint_start(w, &p);
	char label[512];
	strip_amp(w->text, label, sizeof label);
	if (t == 7) { // cadre de groupe : le cadre et le titre seulement
		Rect f = rect(r.x, r.y + size / 2, r.w, r.h - size / 2);
		frame(f, C_LINE);
		if (*label) { fill(rect(r.x + 8, r.y, text_w(font, size, label) + 8, size + 4), C_FACE); text_at(font, size, r.x + 12, r.y + size, fg, label); }
	} else if (t >= 2 && t <= 9 && t != 8 && !(w->style & 0x1000)) { // case a cocher et bouton radio
		fill(r, bg);
		bool radio = t == 4 || t == 9;
		Rect c = rect(r.x, r.y + (r.h - 16) / 2, 16, 16);
		if (radio) { ellipse(c.x + 8, c.y + 8, 8, 8, C_EDGE); ellipse(c.x + 8, c.y + 8, 7, 7, b->down ? C_PRESS : C_FIELD); if (b->check) ellipse(c.x + 8, c.y + 8, 4, 4, C_ACCENT); }
		else {
			fill_round(c, 3, C_ALL, b->check ? C_ACCENT : C_EDGE);
			if (!b->check) fill_round(inset(c, 1), 2, C_ALL, b->down ? C_PRESS : C_FIELD);
			else if (b->check == 2) fill(rect(c.x + 4, c.y + 7, 8, 2), C_FIELD);
			else { line(c.x + 3.5f, c.y + 8.5f, c.x + 6.5f, c.y + 11.5f, 2, C_FIELD); line(c.x + 6.5f, c.y + 11.5f, c.x + 12.5f, c.y + 4.5f, 2, C_FIELD); }
		}
		text_lines(rect(r.x + 24, r.y, r.w - 24, r.h), LEFT, font, size, fg, label, w->style & 0x2000, true);
		if (focus_win == w && *label) fill(rect(r.x + 24, r.y + (r.h + size) / 2 + 2, imin(r.w - 24, text_w(font, size, label)), 1), C_EDGE);
	} else {
		bool def = t == 1;
		uint32_t face = b->down ? C_PRESS : b->hot ? C_HOVER : C_FIELD;
		fill(r, C_FACE);
		if (def && !DISABLED(w)) { fill_round(r, 6, C_ALL, b->down ? 0xff111111 : b->hot ? 0xff444444 : C_ACCENT); fg = C_FIELD; }
		else {
			fill_round(r, 6, C_ALL, focus_win == w ? C_ACCENT : b->check ? C_ACCENT : C_EDGE);
			fill_round(inset(r, 1), 5, C_ALL, b->check ? C_PRESS : face);
		}
		text_lines(inset(r, 3), CENTER, font, size, fg, label, w->style & 0x2000, true);
	}
}
static LRESULT WINAPI button_proc(HWND h, unsigned m, WPARAM wp, LPARAM lp) {
	Win *w = win_of(h);
	if (!w) return 0;
	Button *b = w->ctl;
	if (!b) b = w->ctl = calloc(1, sizeof *b);
	int cw, ch;
	win_client(w, &cw, &ch);
	bool in = (int16_t)lp >= 0 && (int16_t)(lp >> 16) >= 0 && (int16_t)lp < cw && (int16_t)(lp >> 16) < ch;
	switch (m) {
	case 0x0f: button_paint(w); return 0;
	case 0x14: return 1;
	case 0x87: return (w->style & 15) <= 1 || (w->style & 15) == 0xb ? 0x2000 | ((w->style & 15) == 1 ? 0x10 : 0x20) : 0x2000 | 0x40;
	case 0x201: case 0x203:
		if ((w->style & 15) == 7) return 0;
		w_SetFocus(h); if (!(w = win_of(h))) return 0;
		w_SetCapture(h); b->down = true; redraw(w); return 0;
	case 0x200:
		if (capture_win == w) { bool d = in; if (d != b->down) { b->down = d; redraw(w); } }
		else if (!b->hot) { b->hot = true; redraw(w); }
		return 0;
	case 0x2a3: if (b->hot) { b->hot = false; redraw(w); } return 0;
	case 0x202:
		if (capture_win != w) return 0;
		b->down = false;
		w_ReleaseCapture();
		redraw(w);
		if (in && !DISABLED(w)) button_click(w);
		return 0;
	case 0x100: if (wp == 32) { b->down = true; redraw(w); } return 0;
	case 0x101: if (wp == 32 && b->down) { b->down = false; button_click(w); } return 0;
	case 7: redraw(w); if (w->style & 0x4000) notify_parent(w, 6); return 0;
	case 8: b->down = false; redraw(w); if (w->style & 0x4000) notify_parent(w, 7); return 0;
	case 0xf0: return b->check;
	case 0xf1: b->check = wp; redraw(w); return 0;
	case 0xf2: return b->check | (b->down ? 4 : 0) | (focus_win == w ? 8 : 0);
	case 0xf3: b->down = wp; redraw(w); return 0;
	case 0xf4: w->style = (w->style & ~0xffu) | (wp & 0xff); redraw(w); return 0;
	case 0xf5: button_click(w); return 0;
	case 0xf7: { void *old = b->image; b->image = (void *)lp; redraw(w); return (LRESULT)old; }
	case 0x0c: w_DefWindowProcW(h, m, wp, lp); redraw(w); return 1;
	case 0x0a: redraw(w); return 0;
	case 0x30: w->font = (Gdi *)wp; redraw(w); return 0;
	case 0x31: return (LRESULT)w->font;
	case 0x82: free(w->ctl); w->ctl = NULL; break;
	}
	return w_DefWindowProcW(h, m, wp, lp);
}

// --- texte fixe -------------------------------------------------------------------------------------
typedef struct { Gdi *image; } Static;
static LRESULT WINAPI static_proc(HWND h, unsigned m, WPARAM wp, LPARAM lp) {
	Win *w = win_of(h);
	if (!w) return 0;
	Static *s = w->ctl;
	if (!s) s = w->ctl = calloc(1, sizeof *s);
	int type = w->style & 0x1f;
	switch (m) {
	case 0x0f: {
		Paint p;
		uint32_t bg = C_FACE, fg = C_TEXT;
		bool clear = false;
		if (type == 0xd) { int cw, ch; win_client(w, &cw, &ch); w->invalid = false; owner_draw(w, 5, 0, 0, 0, (WRect){0, 0, cw, ch}); return 0; }
		ctl_colors(w, 0x138, &bg, &fg, &clear);
		if (!paint_start(w, &p)) return 0;
		if (!clear) fill(p.r, bg);
		if (DISABLED(w)) fg = C_DIM;
		if ((type == 3 || type == 0xe) && s->image) blit(s->image->px, s->image->w, s->image->h, p.r.x, p.r.y, true);
		else if (type >= 4 && type <= 6) fill(p.r, type == 4 ? C_TEXT : type == 5 ? C_DIM : C_LINE);
		else if (type >= 7 && type <= 9) frame(p.r, C_EDGE);
		else if (type == 0x10) fill(rect(p.r.x, p.r.y, p.r.w, 1), C_LINE);
		else if (type == 0x11) fill(rect(p.r.x, p.r.y, 1, p.r.h), C_LINE);
		else if (type == 0x12) frame(p.r, C_LINE);
		else if (type != 3 && type != 0xe) {
			char label[2048];
			if (w->style & 0x80) snprintf(label, sizeof label, "%s", w->text); else strip_amp(w->text, label, sizeof label);
			text_lines(p.r, type == 1 ? CENTER : type == 2 ? RIGHT : LEFT, font_of(w), control_font_size(w), fg, label, type != 0xc && type != 0xb, w->style & 0x200);
		}
		return 0;
	}
	case 0x14: return 1;
	case 0x87: return 0x100;
	case 0x170: case 0x172: { Gdi *old = s->image; s->image = (Gdi *)(m == 0x170 ? wp : (WPARAM)lp); redraw(w); return (LRESULT)old; }
	case 0x171: case 0x173: return (LRESULT)s->image;
	case 0x0c: w_DefWindowProcW(h, m, wp, lp); if (w->parent) invalidate(w, false); return 1;
	case 0x201: if (w->style & 0x100) notify_parent(w, 0); return 0;
	case 0x203: if (w->style & 0x100) notify_parent(w, 1); return 0;
	case 0x0a: redraw(w); return 0;
	case 0x30: w->font = (Gdi *)wp; redraw(w); return 0;
	case 0x31: return (LRESULT)w->font;
	case 0x82: free(w->ctl); w->ctl = NULL; break;
	}
	return w_DefWindowProcW(h, m, wp, lp);
}

// --- champ de saisie ---------------------------------------------------------------------------------
typedef struct { int pos, anchor, first, hscroll, limit; bool modified, caret_on; char *undo; } Edit;
typedef struct { int start, len; } Line;
#define MULTI(w) ((w)->style & 4)
static int char_w(int font, int size, const char *p, int n) {
	static int cache[3][128], cached_size[3];
	if (n == 1 && (unsigned char)*p < 128 && font < 3) {
		if (cached_size[font] != size) { memset(cache[font], 0, sizeof cache[font]); cached_size[font] = size; }
		int c = (unsigned char)*p;
		if (!cache[font][c]) { char t[2] = {(char)c, 0}; cache[font][c] = c < 32 ? 1 : text_w(font, size, t) + 1; }
		return cache[font][c] - 1;
	}
	char t[8] = {0};
	memcpy(t, p, n < 7 ? n : 7);
	return text_w(font, size, t);
}
static int next_char(const char *s, int i) { if (!s[i]) return i; if (s[i] == '\r' && s[i + 1] == '\n') return i + 2; i++; while ((s[i] & 0xc0) == 0x80) i++; return i; }
static int prev_char(const char *s, int i) { if (i <= 0) return 0; if (i >= 2 && s[i - 1] == '\n' && s[i - 2] == '\r') return i - 2; i--; while (i && (s[i] & 0xc0) == 0x80) i--; return i; }
// Coupe le texte en lignes affichees ; renvoie leur nombre.
static int layout(Win *w, const char *s, Line **out) {
	int cap = 64, n = 0, cw, ch;
	Line *l = malloc(cap * sizeof *l);
	win_client(w, &cw, &ch);
	int size = control_font_size(w), font = font_of(w), avail = cw - 10 - (w->style & 0x200000 ? SCROLL_W : 0);
	bool wrap = MULTI(w) && !(w->style & 0x100080);
	int i = 0;
	for (;;) {
		int j = i, x = 0, space = -1;
		while (s[j] && !(MULTI(w) && (s[j] == '\n' || (s[j] == '\r' && s[j + 1] == '\n')))) {
			int k = next_char(s, j);
			if (wrap) {
				x += char_w(font, size, s + j, k - j);
				if (x > avail && j > i) { if (space > i) j = space; break; }
				if (s[j] == ' ') space = k;
			}
			j = k;
		}
		if (n == cap) l = realloc(l, (cap *= 2) * sizeof *l);
		l[n++] = (Line){i, j - i};
		if (!s[j]) break;
		if (s[j] == '\r') j += 2; else if (s[j] == '\n') j++;
		i = j;
	}
	*out = l;
	return n;
}
static int span(Win *w, const char *s, int from, int to) { // largeur en pixels
	int size = control_font_size(w), font = font_of(w), x = 0;
	bool pass = w->style & 0x20;
	if (!pass && to > from && !memchr(s + from, '\t', to - from) && !memchr(s + from, '\r', to - from)) { // exact : la chaine entiere
		char *t = strndup(s + from, to - from);
		x = text_w(font, size, t);
		free(t);
		return x;
	}
	for (int i = from; i < to && s[i];) {
		int k = next_char(s, i);
		x += pass ? 8 : s[i] == '\t' ? 8 * char_w(font, size, " ", 1) : s[i] == '\r' ? 0 : char_w(font, size, s + i, k - i);
		i = k;
	}
	return x;
}
static int line_of(const Line *l, int n, int pos) { int i = n - 1; while (i > 0 && l[i].start > pos) i--; return i; }
static int hit(Win *w, int x, int y) {
	Edit *e = w->ctl;
	Line *l;
	int n = layout(w, w->text, &l), lh = font_height(control_font_size(w));
	int row = MULTI(w) ? iclamp(e->first + (y - 3) / lh, 0, n - 1) : 0;
	int want = x - 5 + e->hscroll, pos = l[row].start, end = l[row].start + l[row].len, acc = 0;
	while (pos < end) {
		int k = next_char(w->text, pos), cw_ = span(w, w->text, pos, k);
		if (acc + cw_ / 2 >= want) break;
		acc += cw_;
		pos = k;
	}
	free(l);
	return pos;
}
static void reveal(Win *w) {
	Edit *e = w->ctl;
	Line *l;
	int n = layout(w, w->text, &l), lh = font_height(control_font_size(w)), cw, ch;
	win_client(w, &cw, &ch);
	int row = line_of(l, n, e->pos);
	if (MULTI(w)) {
		int visible = imax(1, (ch - 4) / lh);
		if (row < e->first) e->first = row;
		if (row >= e->first + visible) e->first = row - visible + 1;
		e->first = iclamp(e->first, 0, imax(0, n - 1));
	}
	int x = span(w, w->text, l[row].start, e->pos), avail = imax(10, cw - 12 - (w->style & 0x200000 ? SCROLL_W : 0));
	if (x < e->hscroll) e->hscroll = imax(0, x - avail / 4);
	if (x > e->hscroll + avail) e->hscroll = x - avail;
	free(l);
}
static void edit_paint(Win *w) {
	Edit *e = w->ctl;
	Paint p;
	uint32_t bg = C_FIELD, fg = C_TEXT;
	bool clear = false;
	ctl_colors(w, w->style & 0x800 ? 0x138 : 0x133, &bg, &fg, &clear);
	if (!paint_start(w, &p)) return;
	if (DISABLED(w)) fg = C_DIM, bg = C_FACE;
	Rect r = p.r;
	fill(r, bg);
	bool focused = focus_win == w;
	edge(w, &p, focused ? C_ACCENT : C_EDGE);
	Line *l;
	int n = layout(w, w->text, &l), size = control_font_size(w), font = font_of(w), lh = font_height(size);
	int sa = imin(e->pos, e->anchor), sb = imax(e->pos, e->anchor);
	int visible = MULTI(w) ? r.h / lh + 1 : 1, first = MULTI(w) ? iclamp(e->first, 0, n - 1) : 0;
	int y = MULTI(w) ? r.y + 3 : r.y + (r.h - lh) / 2;
	Rect old = gfx_clip(rect(r.x + 3, r.y, r.w - 5 - (w->style & 0x200000 ? SCROLL_W : 0), r.h));
	for (int i = first; i < n && i < first + visible; i++, y += lh) {
		int a = l[i].start, b = a + l[i].len;
		int x = r.x + 5 - e->hscroll;
		if (!MULTI(w) && w->style & 3) { int tw = span(w, w->text, a, b); if (tw < r.w - 10) x = w->style & 2 ? r.x + r.w - 5 - tw : r.x + (r.w - tw) / 2; }
		if (sb > sa && sb > a && sa <= b && (focused || w->style & 0x100)) {
			int from = imax(sa, a), to = imin(sb, b);
			fill(rect(x + span(w, w->text, a, from), y, span(w, w->text, from, to) + (sb > b ? 4 : 0), lh), C_SELECT);
		}
		if (w->style & 0x20) { for (int k = a, px = x; k < b; k = next_char(w->text, k), px += 8) ellipse(px + 4, y + lh / 2.0f, 3, 3, fg); }
		else {
			char *t = strndup(w->text + a, l[i].len);
			for (char *c = t; *c; c++) if (*c == '\t' || *c == '\r') *c = ' ';
			text_at(font, size, x, y + (size * 97 + 50) / 100, fg, t);
			free(t);
		}
		if (focused && !(w->style & 0x800) && line_of(l, n, e->pos) == i) fill(rect(x + span(w, w->text, a, e->pos), y + 1, 1, lh - 2), C_TEXT);
	}
	gfx_unclip(old);
	if (w->style & 0x200000 && MULTI(w)) {
		Rect bar = rect(r.x + r.w - SCROLL_W, r.y, SCROLL_W, r.h);
		fill(bar, C_FACE);
		int shown = imax(1, (r.h - 4) / lh);
		if (n > shown) { int th = imax(20, bar.h * shown / n), ty = bar.y + (bar.h - th) * imin(first, n - shown) / (n - shown); fill_round(rect(bar.x + 4, ty, 6, th), 3, C_ALL, C_EDGE); }
	}
	free(l);
}
static void edit_changed(Win *w) {
	Edit *e = w->ctl;
	e->modified = true;
	reveal(w);
	redraw(w);
	HWND h = w->h;
	notify_parent(w, 0x400);
	if (win_of(h)) notify_parent(w, 0x300);
}
// Remplace la selection par s ; faux si la limite l'interdit.
static bool replace(Win *w, const char *s, bool user) {
	Edit *e = w->ctl;
	int len = strlen(w->text), a = iclamp(imin(e->pos, e->anchor), 0, len), b = iclamp(imax(e->pos, e->anchor), 0, len), n = strlen(s);
	if (user && e->limit && n) {
		int room = e->limit - (len - (b - a));
		if (room <= 0) n = 0; else if (n > room) { n = room; while (n && (s[n] & 0xc0) == 0x80) n--; }
	}
	if (!n && a == b) return false;
	char *t = malloc(len - (b - a) + n + 1);
	memcpy(t, w->text, a);
	memcpy(t + a, s, n);
	strcpy(t + a + n, w->text + b);
	free(e->undo);
	e->undo = w->text;
	w->text = t;
	e->pos = e->anchor = a + n;
	return true;
}
static void edit_copy(Win *w) {
	Edit *e = w->ctl;
	int a = imin(e->pos, e->anchor), b = imax(e->pos, e->anchor);
	if (b > a && !(w->style & 0x20)) { char *t = strndup(w->text + a, b - a); ecran_copy(t); free(t); }
}
static void edit_paste(Win *w) {
	char *t = ecran_paste();
	if (!t) return;
	char *o = malloc(strlen(t) * 2 + 1), *q = o;
	for (char *p = t; *p; p++) {
		if (*p == '\r') continue;
		if (*p == '\n') { if (!MULTI(w)) break; *q++ = '\r'; }
		*q++ = *p;
	}
	*q = 0;
	if (replace(w, o, true)) edit_changed(w);
	free(o); free(t);
}
// positions du programme (unites UTF-16) <-> octets
static int to_bytes(const char *s, int units) {
	int i = 0, u = 0;
	while (s[i] && u < units) {
		int k = i + 1;
		while ((s[k] & 0xc0) == 0x80) k++;
		u += k - i == 4 ? 2 : 1;
		i = k;
	}
	return i;
}
static int to_units(const char *s, int bytes) { return u8_to_u16(s, bytes, NULL, 0); }
static void move(Win *w, int pos, bool extend) {
	Edit *e = w->ctl;
	e->pos = iclamp(pos, 0, strlen(w->text));
	if (!extend) e->anchor = e->pos;
	reveal(w);
	redraw(w);
}
WINAPI BOOL w_SetWindowTextW(HWND h, const wchar16 *s);
static LRESULT WINAPI edit_proc(HWND h, unsigned m, WPARAM wp, LPARAM lp) {
	Win *w = win_of(h);
	if (!w) return 0;
	Edit *e = w->ctl;
	if (!e) { e = w->ctl = calloc(1, sizeof *e); e->limit = 30000; }
	bool ro = w->style & 0x800;
	int len = strlen(w->text);
	e->pos = iclamp(e->pos, 0, len); e->anchor = iclamp(e->anchor, 0, len);
	int x = (int16_t)lp, y = (int16_t)(lp >> 16), shift = key_state(0x10), ctrl = key_state(0x11);
	switch (m) {
	case 0x0f: edit_paint(w); return 0;
	case 0x14: return 1;
	case 0x87: return 0x80 | 0x08 | 0x01 | (MULTI(w) && w->style & 0x1000 ? 0x04 : 0);
	case 7: redraw(w); notify_parent(w, 0x100); return 0;
	case 8: redraw(w); notify_parent(w, 0x200); return 0;
	case 0x201: {
		bool was = focus_win == w;
		w_SetFocus(h); if (!(w = win_of(h))) return 0;
		w_SetCapture(h);
		move(w, hit(w, x, y), shift && was);
		return 0;
	}
	case 0x200: if (capture_win == w) move(w, hit(w, x, y), true); return 0;
	case 0x202: if (capture_win == w) w_ReleaseCapture(); return 0;
	case 0x203: { // double clic : le mot
		int a = hit(w, x, y), b = a;
		while (a > 0 && !strchr(" \t\r\n.,;:()", w->text[a - 1])) a = prev_char(w->text, a);
		while (w->text[b] && !strchr(" \t\r\n.,;:()", w->text[b])) b = next_char(w->text, b);
		e->anchor = a; e->pos = b; redraw(w);
		return 0;
	}
	case 0x20: set_cursor_for((void *)32513); return 1;
	case 0x20a: if (MULTI(w)) { e->first = imax(0, e->first - (int16_t)(wp >> 16) / 40); redraw(w); return 0; } break;
	case 0x100: {
		int vk = wp;
		if (lv_edit_key(w, vk) || tree_edit_key(w, vk) || cbx_edit_key(w, vk)) return 0;
		if (vk == 0x25) move(w, !shift && e->pos != e->anchor ? imin(e->pos, e->anchor) : prev_char(w->text, e->pos), shift);
		else if (vk == 0x27) move(w, !shift && e->pos != e->anchor ? imax(e->pos, e->anchor) : next_char(w->text, e->pos), shift);
		else if (vk == 0x24 || vk == 0x23 || vk == 0x26 || vk == 0x28 || vk == 0x21 || vk == 0x22) {
			Line *l;
			int n = layout(w, w->text, &l), row = line_of(l, n, e->pos), pos;
			if (vk == 0x24) pos = ctrl ? 0 : l[row].start;
			else if (vk == 0x23) pos = ctrl ? len : l[row].start + l[row].len;
			else {
				int cw, ch;
				win_client(w, &cw, &ch);
				int page = imax(1, ch / font_height(control_font_size(w)) - 1);
				int to = iclamp(row + (vk == 0x26 ? -1 : vk == 0x28 ? 1 : vk == 0x21 ? -page : page), 0, n - 1);
				int want = span(w, w->text, l[row].start, e->pos), acc = 0;
				pos = l[to].start;
				while (pos < l[to].start + l[to].len) { int k = next_char(w->text, pos), c = span(w, w->text, pos, k); if (acc + c / 2 >= want) break; acc += c; pos = k; }
			}
			free(l);
			move(w, pos, shift);
		} else if (vk == 0x2e && !ro) {
			if (e->pos == e->anchor) e->anchor = next_char(w->text, e->pos);
			if (replace(w, "", true)) edit_changed(w);
		} else if (vk == 0x2d && shift && !ro) edit_paste(w);
		return 0;
	}
	case 0x102: {
		unsigned c = wp;
		if (c == 1) { e->anchor = 0; e->pos = len; redraw(w); return 0; }
		if (c == 3) { edit_copy(w); return 0; }
		if (ro) return 0;
		if (c == 24) { edit_copy(w); if (replace(w, "", true)) edit_changed(w); return 0; }
		if (c == 22) { edit_paste(w); return 0; }
		if (c == 26) { if (e->undo) { char *t = w->text; w->text = e->undo; e->undo = t; move(w, strlen(w->text), false); edit_changed(w); } return 0; }
		if (c == 8) {
			if (e->pos == e->anchor) e->anchor = prev_char(w->text, e->pos);
			if (replace(w, "", true)) edit_changed(w);
			return 0;
		}
		if (c == 13) { if (MULTI(w) && replace(w, "\r\n", true)) edit_changed(w); return 0; }
		if (c < 32 && c != 9) return 0;
		if (c == 9 && !MULTI(w)) return 0;
		if (w->style & 0x2000 && (c < '0' || c > '9')) return 0;
		static wchar16 high;
		if (c >= 0xd800 && c < 0xdc00) { high = c; return 0; }
		wchar16 u[2] = {c, 0};
		int n16 = 1;
		if (c >= 0xdc00 && c < 0xe000 && high) { u[0] = high; u[1] = c; n16 = 2; }
		high = 0;
		char t[8] = {0};
		u16_to_u8(u, n16, t, 7);
		if (w->style & 8) for (char *p = t; *p; p++) if (*p >= 'a' && *p <= 'z') *p -= 32;
		if (w->style & 0x10) for (char *p = t; *p; p++) if (*p >= 'A' && *p <= 'Z') *p += 32;
		if (replace(w, t, true)) edit_changed(w);
		return 0;
	}
	case 0x0c: { // WM_SETTEXT
		w_DefWindowProcW(h, m, wp, lp);
		e->pos = e->anchor = e->first = e->hscroll = 0;
		e->modified = false;
		redraw(w);
		if (!MULTI(w)) notify_parent(w, 0x300);
		return 1;
	}
	case 0x300: edit_copy(w); if (!ro && replace(w, "", true)) edit_changed(w); return 0;
	case 0x301: edit_copy(w); return 0;
	case 0x302: if (!ro) edit_paste(w); return 0;
	case 0x303: if (!ro && replace(w, "", true)) edit_changed(w); return 0;
	case 0x304: case 0xc7: if (e->undo) { char *t = w->text; w->text = e->undo; e->undo = t; move(w, 0, false); edit_changed(w); } return 1;
	case 0xc6: return e->undo != NULL;
	case 0xb0: { int a = to_units(w->text, imin(e->pos, e->anchor)), b = to_units(w->text, imax(e->pos, e->anchor)); if (wp) *(DWORD *)wp = a; if (lp) *(DWORD *)lp = b; return (uint16_t)a | (uint32_t)(uint16_t)b << 16; }
	case 0xb1: {
		int a = (int)wp, b = (int)lp;
		if (a < 0) e->anchor = e->pos;
		else { e->anchor = to_bytes(w->text, a); e->pos = b < 0 ? len : to_bytes(w->text, b); }
		reveal(w); redraw(w);
		return 1;
	}
	case 0xc2: { // EM_REPLACESEL
		if (replace(w, "", false)) e->modified = true;
		char *t = lp ? u8dup((const wchar16 *)lp) : strdup("");
		replace(w, t, false);
		free(t);
		edit_changed(w);
		return 0;
	}
	case 0xc5: e->limit = wp ? (int)imin(wp, 1 << 26) : 0; return 0;
	case 0xd5: return e->limit;
	case 0xb7: reveal(w); redraw(w); return 1;
	case 0xb6: e->first = imax(0, e->first + (int)lp); redraw(w); return 1;
	case 0xb5: if (wp <= 3) e->first = imax(0, e->first + (wp == 0 ? -1 : wp == 1 ? 1 : wp == 2 ? -10 : 10)); redraw(w); return 0;
	case 0x115: if ((wp & 0xffff) == 7) { e->first = 1 << 30; Line *l; int n = layout(w, w->text, &l); free(l); e->first = imax(0, n - 1); redraw(w); } else if ((wp & 0xffff) == 6) { e->first = 0; redraw(w); } return 0;
	case 0xb8: return e->modified;
	case 0xb9: e->modified = wp; return 0;
	case 0xcf: if (wp) w->style |= 0x800; else w->style &= ~0x800u; redraw(w); return 1;
	case 0xcc: if (wp) w->style |= 0x20; else w->style &= ~0x20u; redraw(w); return 0;
	case 0xce: return e->first;
	case 0xba: case 0xbb: case 0xc1: case 0xc4: case 0xc9: {
		Line *l;
		int n = layout(w, w->text, &l);
		LRESULT r = 0;
		if (m == 0xba) r = n;
		else if (m == 0xbb) { int i = (int)wp < 0 ? line_of(l, n, e->pos) : (int)wp; r = i < n ? to_units(w->text, l[i].start) : -1; }
		else if (m == 0xc9) r = line_of(l, n, (int)wp < 0 ? e->pos : to_bytes(w->text, wp));
		else if (m == 0xc1) { int i = line_of(l, n, (int)wp < 0 ? e->pos : to_bytes(w->text, wp)); r = to_units(w->text + l[i].start, l[i].len); }
		else if ((int)wp >= 0 && (int)wp < n && lp) {
			int cap = *(uint16_t *)lp;
			r = u8_to_u16(w->text + l[wp].start, l[wp].len, NULL, 0);
			if (r > cap) r = cap;
			u8_to_u16(w->text + l[wp].start, l[wp].len, (wchar16 *)lp, cap);
		}
		free(l);
		return r;
	}
	case 0x0a: redraw(w); return 0;
	case 0x30: w->font = (Gdi *)wp; redraw(w); return 0;
	case 0x31: return (LRESULT)w->font;
	case 0x82: free(e->undo); free(e); w->ctl = NULL; break;
	}
	return w_DefWindowProcW(h, m, wp, lp);
}

// --- liste et liste deroulante ----------------------------------------------------------------------------
typedef struct { char *text; uintptr_t data; bool sel; int h; } Item;	// h : hauteur propre a la ligne, 0 = celle de la liste
typedef struct { Item *it; int n, cap, cur, top, item_h; uintptr_t cue; bool pressed, asked; } List;
static void list_clear(List *l) { for (int i = 0; i < l->n; i++) free(l->it[i].text); l->n = 0; l->cur = -1; l->top = 0; }
static int list_insert(List *l, int at, const char *text, uintptr_t data, bool sort) {
	if (l->n >= 100000) return -2;
	if (l->n == l->cap) { l->cap = l->cap ? l->cap * 2 : 16; l->it = realloc(l->it, l->cap * sizeof *l->it); }
	if (sort) for (at = 0; at < l->n && strcasecmp(l->it[at].text, text) <= 0; at++) {}
	if (at < 0 || at > l->n) at = l->n;
	memmove(l->it + at + 1, l->it + at, (l->n - at) * sizeof *l->it);
	l->it[at] = (Item){strdup(text), data, false, 0};
	l->n++;
	if (l->cur >= at) l->cur++;
	return at;
}
static void list_delete(List *l, int i) {
	free(l->it[i].text);
	memmove(l->it + i, l->it + i + 1, (l->n - i - 1) * sizeof *l->it);
	l->n--;
	if (l->cur == i) l->cur = -1; else if (l->cur > i) l->cur--;
}
static int list_find(const List *l, int after, const char *s, bool exact) {
	for (int k = 0; k < l->n; k++) {
		int i = (after + 1 + k) % l->n;
		if (i < 0) i = 0;
		if (exact ? !strcasecmp(l->it[i].text, s) : !strncasecmp(l->it[i].text, s, strlen(s))) return i;
	}
	return -1;
}
static int item_height(Win *w, List *l) { return l->item_h ? l->item_h : font_height(control_font_size(w)) + 4; }
static int row_height(Win *w, List *l, int i) { return i >= 0 && i < l->n && l->it[i].h ? l->it[i].h : item_height(w, l); }
static int row_top(Win *w, List *l, int i) {
	int y = 0;
	for (int k = l->top; k < i; k++) y += row_height(w, l, k);
	for (int k = i; k < l->top; k++) y -= row_height(w, l, k);
	return y;
}
static int row_at(Win *w, List *l, int y) {
	int k = l->top;
	for (int b = 0; k < l->n && y >= (b += row_height(w, l, k)); k++) {}
	return k;
}
// Premiere ligne la plus basse possible : au-dela, il resterait du vide sous la derniere.
static int last_top(Win *w, List *l, int ch) {
	int k = l->n;
	for (int y = 0; k > 0 && (y += row_height(w, l, k - 1)) <= ch; k--) {}
	return iclamp(k, 0, imax(0, l->n - 1));
}
// Le programme qui dessine ses lignes en choisit aussi la hauteur (WM_MEASUREITEM).
static int list_measure(HWND h, int item, uintptr_t data) {
	Win *w = win_of(h);
	if (!w || !w->parent) return 0;
	int cw, ch;
	win_client(w, &cw, &ch);
	struct { uint32_t type, id, item, width, height; uintptr_t data; } mi = {2, w->id, item, cw, item_height(w, w->ctl), data};
	return msg_send(w->parent->h, 0x2c, w->id, (LPARAM)&mi, true) && mi.height ? iclamp((int)mi.height, 1, 255) : 0;
}
static void list_reveal(Win *w, List *l) {
	int cw, ch;
	win_client(w, &cw, &ch);
	if (l->cur >= 0 && l->cur < l->top) l->top = l->cur;
	while (l->cur > l->top && row_top(w, l, l->cur + 1) > ch) l->top++;
	l->top = iclamp(l->top, 0, last_top(w, l, ch));
}
static bool multi_sel(const Win *w) { return w->style & 0x808; }
static void list_paint(Win *w) {
	List *l = w->ctl;
	Paint p;
	uint32_t bg = C_FIELD, fg = C_TEXT;
	bool clear = false, owner = w->style & 0x30;
	ctl_colors(w, 0x134, &bg, &fg, &clear);
	if (!paint_start(w, &p)) return;
	edge(w, &p, focus_win == w ? C_ACCENT : C_EDGE);
	Rect r = p.r;
	fill(r, bg);
	int size = control_font_size(w), font = font_of(w), cw, ch, h;
	win_client(w, &cw, &ch);
	int end = last_top(w, l, ch), y = 0;
	bool bar = end > 0;
	for (int i = l->top; i < l->n && y < r.h; i++, y += h) {
		h = row_height(w, l, i);
		bool sel = multi_sel(w) ? l->it[i].sel : i == l->cur;
		if (owner) { WRect rc = {0, y, cw - (bar ? SCROLL_W : 0), y + h}; owner_draw(w, 2, i, l->it[i].data, sel ? 1 : 0, rc); if (!paint_start(w, &p)) return; continue; }
		Rect row = rect(r.x, r.y + y, r.w - (bar ? SCROLL_W : 0), h);
		if (sel) fill(row, C_SELECT);
		text(rect(row.x + 6, row.y, row.w - 8, row.h), LEFT, font, size, fg, l->it[i].text);
	}
	if (bar) {
		Rect b = rect(r.x + r.w - SCROLL_W, r.y, SCROLL_W, r.h);
		fill(b, C_FACE);
		int th = imax(20, b.h * (l->n - end) / l->n), ty = b.y + (b.h - th) * imin(l->top, end) / end;
		fill_round(rect(b.x + 4, ty, 6, th), 3, C_ALL, C_EDGE);
	}
}
static void list_select(Win *w, List *l, int i, bool notify) {
	if (i < 0 || i >= l->n) return;
	bool changed = l->cur != i;
	l->cur = i;
	if (w->style & 8) l->it[i].sel = !l->it[i].sel;
	else if (w->style & 0x800) {
		if (!key_state(0x11)) for (int k = 0; k < l->n; k++) l->it[k].sel = false;
		l->it[i].sel = key_state(0x11) ? !l->it[i].sel : true;
	}
	list_reveal(w, l);
	redraw(w);
	if (notify && w->style & 1 && (changed || multi_sel(w))) notify_parent(w, 1);
}
static LRESULT WINAPI list_proc(HWND h, unsigned m, WPARAM wp, LPARAM lp) {
	Win *w = win_of(h);
	if (!w) return 0;
	List *l = w->ctl;
	if (!l) { l = w->ctl = calloc(1, sizeof *l); l->cur = -1; }
	bool nostr = w->style & 0x30 && !(w->style & 0x40);
	int i = (int)wp, cw, ch;
	win_client(w, &cw, &ch);
	switch (m) {
	case 0x0f: list_paint(w); return 0;
	case 0x14: return 1;
	case 0x87: return 0x81;
	case 0x180: case 0x181: {
		char *t = nostr ? strdup("") : u8dup((const wchar16 *)lp);
		int r = list_insert(l, m == 0x181 ? i : -1, t, nostr ? (uintptr_t)lp : 0, m == 0x180 && w->style & 2 && !nostr);
		free(t);
		if (r >= 0 && (w->style & 0x20 || (w->style & 0x10 && !l->asked && !l->item_h))) {
			l->asked = true;
			int mh = list_measure(h, r, l->it[r].data);
			if (!(w = win_of(h)) || w->ctl != l) return r;
			if (w->style & 0x10) l->item_h = mh; else if (r < l->n) l->it[r].h = mh;
		}
		redraw(w);
		return r;
	}
	case 0x182: if (i < 0 || i >= l->n) return -1; list_delete(l, i); redraw(w); return l->n;
	case 0x184: list_clear(l); redraw(w); return 0;
	case 0x185: if ((int)lp == -1) for (int k = 0; k < l->n; k++) l->it[k].sel = wp; else if ((int)lp >= 0 && (int)lp < l->n) l->it[lp].sel = wp; else return -1; redraw(w); return 0;
	case 0x186: l->cur = i >= 0 && i < l->n ? i : -1; list_reveal(w, l); redraw(w); return l->cur < 0 ? -1 : l->cur;
	case 0x187: return i >= 0 && i < l->n ? l->it[i].sel : -1;
	case 0x188: return multi_sel(w) ? (l->cur < 0 ? 0 : l->cur) : l->cur;
	case 0x189: if (i < 0 || i >= l->n) return -1; if (nostr) { *(uintptr_t *)lp = l->it[i].data; return 8; } { int n = u8_to_u16(l->it[i].text, strlen(l->it[i].text), NULL, 0); u8_to_u16(l->it[i].text, -1, (wchar16 *)lp, n + 1); return n; }
	case 0x18a: return i >= 0 && i < l->n ? u8_to_u16(l->it[i].text, strlen(l->it[i].text), NULL, 0) : -1;
	case 0x18b: return l->n;
	case 0x18c: case 0x18f: case 0x1a2: { char *t = u8dup((const wchar16 *)lp); int r = list_find(l, i, t, m == 0x1a2); free(t); if (m == 0x18c && r >= 0) list_select(w, l, r, false); return r; }
	case 0x18e: return l->top;
	case 0x190: { if (!multi_sel(w)) return -1; int n = 0; for (int k = 0; k < l->n; k++) n += l->it[k].sel; return n; }
	case 0x191: { int n = 0; for (int k = 0; k < l->n && n < i; k++) if (l->it[k].sel) ((int *)lp)[n++] = k; return n; }
	case 0x197: l->top = iclamp(i, 0, imax(0, l->n - 1)); redraw(w); return 0;
	case 0x198: *(WRect *)lp = (WRect){0, row_top(w, l, i), cw, row_top(w, l, i) + row_height(w, l, i)}; return 0;
	case 0x199: return i >= 0 && i < l->n ? (LRESULT)l->it[i].data : -1;
	case 0x19a: if (i < 0 || i >= l->n) return -1; l->it[i].data = lp; return 0;
	case 0x1a0: if (w->style & 0x20) { if (i < 0 || i >= l->n) return -1; l->it[i].h = iclamp((int)lp, 1, 255); } else l->item_h = iclamp((int)lp, 1, 255); redraw(w); return 0;
	case 0x1a1: return w->style & 0x20 ? row_height(w, l, i) : item_height(w, l);
	case 0x1a9: { int y = (int16_t)(lp >> 16), k = row_at(w, l, y); return k >= 0 && k < l->n ? k : (imax(0, l->n - 1) | 0x10000); }
	case 0x201: case 0x203: {
		w_SetFocus(h); if (!(w = win_of(h))) return 0;
		int k = row_at(w, l, (int16_t)(lp >> 16)), end = last_top(w, l, ch);
		if (end > 0 && (int16_t)lp >= cw - SCROLL_W) { l->top = iclamp((int16_t)(lp >> 16) * l->n / imax(1, ch), 0, end); redraw(w); return 0; }
		if (k >= 0 && k < l->n) { if (m == 0x201) list_select(w, l, k, true); else if (w->style & 1) notify_parent(w, 2); }
		return 0;
	}
	case 0x100: {
		int vis = imax(1, row_at(w, l, ch) - l->top), k = l->cur;
		if (wp == 0x26) k--; else if (wp == 0x28) k++; else if (wp == 0x21) k -= vis; else if (wp == 0x22) k += vis; else if (wp == 0x24) k = 0; else if (wp == 0x23) k = l->n - 1; else if (wp == 32 && w->style & 8) { list_select(w, l, l->cur, true); return 0; } else return 0;
		list_select(w, l, iclamp(k, 0, l->n - 1), true);
		return 0;
	}
	case 0x102: if (wp > 32 && wp < 127 && l->n) { char t[2] = {(char)wp, 0}; int k = list_find(l, l->cur, t, false); if (k >= 0) list_select(w, l, k, true); } return 0;
	case 0x20a: l->top = iclamp(l->top - (int16_t)(wp >> 16) / 40, 0, last_top(w, l, ch)); redraw(w); return 0;
	case 7: redraw(w); notify_parent(w, 4); return 0;
	case 8: redraw(w); notify_parent(w, 5); return 0;
	case 0x0a: redraw(w); return 0;
	case 0x30: w->font = (Gdi *)wp; redraw(w); return 0;
	case 0x31: return (LRESULT)w->font;
	case 0x82: list_clear(l); free(l->it); free(l); w->ctl = NULL; break;
	}
	return w_DefWindowProcW(h, m, wp, lp);
}
static void combo_pick(Win *w, List *l, int i) {
	l->cur = i;
	free(w->text);
	w->text = strdup(l->it[i].text);
	redraw(w);
}
static void combo_drop(Win *w, List *l) {
	HWND h = w->h;
	notify_parent(w, 7);
	if (!(w = win_of(h))) return;
	Menu menu = {0};
	menu.n = imin(l->n, 200);
	menu.it = calloc(menu.n + 1, sizeof *menu.it);
	menu.popup = true;
	for (int i = 0; i < menu.n; i++) menu.it[i] = (MenuItem){.text = l->it[i].text, .id = i + 1, .flags = i == l->cur ? 8 : 0};
	int x, y, cw, ch;
	win_abs(w, &x, &y);
	win_client(w, &cw, &ch);
	int r = menu.n ? (int)menu_track(&menu, w, x, y + ch, 0x100 | 0x80) - 1 : -1;
	free(menu.it);
	if (!(w = win_of(h))) return;
	if (r >= 0 && r < l->n) {
		combo_pick(w, l, r);
		notify_parent(w, 9);
		if (win_of(h)) notify_parent(w, 1);
		if (win_of(h) && (w->style & 3) != 3) notify_parent(w, 5);
	}
	if (win_of(h)) notify_parent(w, 8);
}
static LRESULT WINAPI combo_proc(HWND h, unsigned m, WPARAM wp, LPARAM lp) {
	Win *w = win_of(h);
	if (!w) return 0;
	List *l = w->ctl;
	if (!l) { l = w->ctl = calloc(1, sizeof *l); l->cur = -1; }
	bool nostr = w->style & 0x30 && !(w->style & 0x200), edit = (w->style & 3) != 3;
	int i = (int)wp;
	switch (m) {
	case 1: if (w->h_ > 26 && (w->style & 3) != 1) w->h_ = 26; return 0;
	case 0x0f: {
		Paint p;
		if (!paint_start(w, &p)) return 0;
		Rect r = p.r;
		int size = control_font_size(w), font = font_of(w);
		fill(r, C_FACE);
		fill_round(r, 4, C_ALL, focus_win == w ? C_ACCENT : C_EDGE);
		fill_round(inset(r, 1), 3, C_ALL, DISABLED(w) ? C_FACE : C_FIELD);
		text(rect(r.x + 6, r.y, r.w - 26, r.h), LEFT, font, size, DISABLED(w) ? C_DIM : C_TEXT, w->text);
		if (focus_win == w && edit) fill(rect(r.x + 7 + imin(text_w(font, size, w->text), r.w - 28), r.y + 5, 1, r.h - 10), C_TEXT);
		float cx = r.x + r.w - 12, cy = r.y + r.h / 2.0f;
		line(cx - 4, cy - 2, cx, cy + 2, 1.5f, C_TEXT);
		line(cx, cy + 2, cx + 4, cy - 2, 1.5f, C_TEXT);
		return 0;
	}
	case 0x14: return 1;
	case 0x87: return 0x81;
	case 0x143: case 0x14a: {
		char *t = nostr ? strdup("") : u8dup((const wchar16 *)lp);
		int r = list_insert(l, m == 0x14a ? i : -1, t, nostr ? (uintptr_t)lp : 0, m == 0x143 && w->style & 0x100 && !nostr);
		free(t);
		return r;
	}
	case 0x144: if (i < 0 || i >= l->n) return -1; list_delete(l, i); return l->n;
	case 0x146: return l->n;
	case 0x147: return l->cur;
	case 0x148: if (i < 0 || i >= l->n) return -1; { int n = u8_to_u16(l->it[i].text, strlen(l->it[i].text), NULL, 0); u8_to_u16(l->it[i].text, -1, (wchar16 *)lp, n + 1); return n; }
	case 0x149: return i >= 0 && i < l->n ? u8_to_u16(l->it[i].text, strlen(l->it[i].text), NULL, 0) : -1;
	case 0x14b: list_clear(l); free(w->text); w->text = strdup(""); redraw(w); return 0;
	case 0x14c: case 0x158: case 0x14d: { char *t = u8dup((const wchar16 *)lp); int r = list_find(l, i, t, m == 0x158); free(t); if (m == 0x14d && r >= 0) combo_pick(w, l, r); return r; }
	case 0x14e: if (i >= 0 && i < l->n) { combo_pick(w, l, i); return i; } l->cur = -1; free(w->text); w->text = strdup(""); redraw(w); return -1;
	case 0x14f: if (wp) post(h, 0x400 + 99, 0, 0); return 1;
	case 0x400 + 99: combo_drop(w, l); return 0;
	case 0x150: return i >= 0 && i < l->n ? (LRESULT)l->it[i].data : -1;
	case 0x151: if (i < 0 || i >= l->n) return -1; l->it[i].data = lp; return 0;
	case 0x157: return 0;
	case 0x201: case 0x203: w_SetFocus(h); if (win_of(h)) combo_drop(w, l); return 0;
	case 0x100: if ((wp == 0x26 || wp == 0x28) && l->n) { int k = iclamp(l->cur + (wp == 0x26 ? -1 : 1), 0, l->n - 1); if (k != l->cur) { combo_pick(w, l, k); notify_parent(w, 1); } } return 0;
	case 0x102: {
		if (!edit) { if (wp > 32 && wp < 127 && l->n) { char t[2] = {(char)wp, 0}; int k = list_find(l, l->cur, t, false); if (k >= 0) { combo_pick(w, l, k); notify_parent(w, 1); } } return 0; }
		size_t n = strlen(w->text);
		if (wp == 8) { while (n && (w->text[n - 1] & 0xc0) == 0x80) n--; if (n) n--; w->text[n] = 0; }
		else if (wp >= 32) { wchar16 u = wp; char t[8] = {0}; u16_to_u8(&u, 1, t, 7); w->text = realloc(w->text, n + strlen(t) + 1); strcpy(w->text + n, t); }
		else return 0;
		l->cur = -1;
		redraw(w);
		notify_parent(w, 5);
		return 0;
	}
	case 0x0c: w_DefWindowProcW(h, m, wp, lp); l->cur = -1; redraw(w); return 1;
	case 7: redraw(w); notify_parent(w, 3); return 0;
	case 8: redraw(w); notify_parent(w, 4); return 0;
	case 0x0a: redraw(w); return 0;
	case 0x30: w->font = (Gdi *)wp; redraw(w); return 0;
	case 0x31: return (LRESULT)w->font;
	case 0x82: list_clear(l); free(l->it); free(l); w->ctl = NULL; break;
	}
	return w_DefWindowProcW(h, m, wp, lp);
}

// --- barre d'etat et progression ------------------------------------------------------------------------------
typedef struct { int parts[64], n; char *text[64]; } Status;
static void status_place(Win *w) {
	if (!w->parent) return;
	int cw, ch;
	win_client(w->parent, &cw, &ch);
	w_MoveWindow(w->h, 0, ch - 24, cw, 24, 1);
}
static LRESULT WINAPI status_proc(HWND h, unsigned m, WPARAM wp, LPARAM lp) {
	Win *w = win_of(h);
	if (!w) return 0;
	Status *s = w->ctl;
	if (!s) { s = w->ctl = calloc(1, sizeof *s); s->n = 1; s->parts[0] = -1; }
	switch (m) {
	case 1: status_place(w); if (w->text && *w->text) s->text[0] = strdup(w->text); return 0;
	case 5: status_place(w); redraw(w); return 0;
	case 0x0f: {
		Paint p;
		if (!paint_start(w, &p)) return 0;
		Rect r = p.r;
		fill(r, C_FACE);
		fill(rect(r.x, r.y, r.w, 1), C_LINE);
		int x = 0;
		for (int i = 0; i < s->n; i++) {
			int right = s->parts[i] < 0 ? r.w : s->parts[i];
			if (s->text[i]) text(rect(r.x + x + 8, r.y + 1, right - x - 10, r.h - 1), LEFT, font_of(w), control_font_size(w) - 1, C_TEXT, s->text[i]);
			if (right < r.w) fill(rect(r.x + right, r.y + 4, 1, r.h - 8), C_LINE);
			x = right;
		}
		return 0;
	}
	case 0x14: return 1;
	case 0x401: case 0x40b: {
		int i = wp & 0xff;
		if (i == 255) i = 0;
		if (i >= 64) return 0;
		free(s->text[i]);
		s->text[i] = lp ? from_wide_arg((const void *)lp, m == 0x40b) : NULL;
		redraw(w);
		return 1;
	}
	case 0x404: s->n = iclamp(wp, 1, 64); memcpy(s->parts, (const int *)lp, s->n * sizeof(int)); redraw(w); return 1;
	case 0x406: { int n = imin(wp, s->n); if (lp) memcpy((int *)lp, s->parts, n * sizeof(int)); return s->n; }
	case 0x0c: w_DefWindowProcW(h, m, wp, lp); free(s->text[0]); s->text[0] = strdup(w->text); redraw(w); return 1;
	case 0x30: w->font = (Gdi *)wp; redraw(w); return 0;
	case 0x82: for (int i = 0; i < 64; i++) free(s->text[i]); free(s); w->ctl = NULL; break;
	}
	return w_DefWindowProcW(h, m, wp, lp);
}
typedef struct { int lo, hi, pos, step; } Progress;
static LRESULT WINAPI progress_proc(HWND h, unsigned m, WPARAM wp, LPARAM lp) {
	Win *w = win_of(h);
	if (!w) return 0;
	Progress *p = w->ctl;
	if (!p) { p = w->ctl = calloc(1, sizeof *p); p->hi = 100; p->step = 10; }
	int old = p->pos;
	switch (m) {
	case 0x0f: {
		Paint pa;
		if (!paint_start(w, &pa)) return 0;
		Rect r = pa.r;
		int rad = imin(r.h, r.w) / 2;
		fill(r, C_FACE);
		fill_round(r, imin(rad, 4), C_ALL, C_PRESS);
		if (p->hi > p->lo) {
			long k = (long)(p->pos - p->lo);
			if (w->style & 4) fill_round(rect(r.x, r.y + r.h - (int)(k * r.h / (p->hi - p->lo)), r.w, (int)(k * r.h / (p->hi - p->lo))), 3, C_ALL, C_ACCENT);
			else fill_round(rect(r.x, r.y, (int)(k * r.w / (p->hi - p->lo)), r.h), imin(rad, 4), C_ALL, C_ACCENT);
		}
		return 0;
	}
	case 0x14: return 1;
	case 0x401: { int o = (uint16_t)p->lo | (uint32_t)(uint16_t)p->hi << 16; p->lo = (uint16_t)lp; p->hi = (uint16_t)(lp >> 16); redraw(w); return o; }
	case 0x406: p->lo = wp; p->hi = lp; redraw(w); return 1;
	case 0x402: p->pos = iclamp((int)wp, p->lo, p->hi); redraw(w); return old;
	case 0x403: p->pos = iclamp(p->pos + (int)wp, p->lo, p->hi); redraw(w); return old;
	case 0x404: { int o = p->step; p->step = wp; return o; }
	case 0x405: p->pos += p->step; if (p->pos > p->hi) p->pos = p->lo; redraw(w); return old;
	case 0x407: return wp ? p->lo : p->hi;
	case 0x408: return p->pos;
	case 0x82: free(p); w->ctl = NULL; break;
	}
	return w_DefWindowProcW(h, m, wp, lp);
}
// --- arbre ------------------------------------------------------------------------------------------------
typedef struct Node { struct Node *parent, *child, *next; char *text; intptr_t data; bool open; uint32_t state; int img[2]; } Node; // state : tout sauf « ouvert » ; bits 12 a 15 : image d'etat (la case)
typedef struct { Node root; Node *sel; int count, top; void *lists[3]; HWND edit; Node *editing, *slow; } Tree; // lists[2] : images d'etat
typedef struct { uint32_t mask; Node *item; uint32_t state, state_mask; void *text; int ntext, image, selimage, children; intptr_t data; } TvItem;
typedef struct { NmHdr hdr; uint32_t action; TvItem old, new; Point pt; } NmTree;
static int tree_row(void) { return 22; }
static void tree_free(Tree *t, Node *n) {
	for (Node *c = n->child, *next; c; c = next) { next = c->next; tree_free(t, c); if (t->sel == c) t->sel = NULL; free(c->text); free(c); t->count--; }
	n->child = NULL;
}
static bool tree_has(const Node *root, const Node *n) { // le programme ne doit pas nous faire suivre un pointeur invente
	for (const Node *c = root->child; c; c = c->next) if (c == n || tree_has(c, n)) return true;
	return false;
}
static Node *visible_next(Tree *t, Node *n) {
	if (n->open && n->child) return n->child;
	for (; n && n != &t->root; n = n->parent) if (n->next) return n->next;
	return NULL;
}
static int depth(const Tree *t, const Node *n) { int d = 0; for (; n->parent && n->parent != &t->root; n = n->parent) d++; return d; }
static void tree_state(Node *n, uint32_t v, uint32_t mask) { if (mask & 0x20) n->open = v & 0x20; n->state = ((n->state & ~mask) | (v & mask)) & ~0x20u; }
// Case d'un element : 0 aucune, 1 vide, 2 cochee, 3 en partie, 4 vide et imposee, 5 cochee et imposee (l'ordre de NSIS ; TVS_CHECKBOXES n'a que 1 et 2).
static bool tree_checks(const Win *w, const Tree *t) { return t->lists[2] || w->style & 0x100; }
static int tree_box(const Win *w, const Node *n) { int k = n->state >> 12 & 15; return !k && w->style & 0x100 ? 1 : k; }
static int tree_image(const Tree *t) { int cx = 0, cy; return t->lists[0] && w_ImageList_GetIconSize(t->lists[0], &cx, &cy) ? cx + 4 : 0; }
static int tree_indent(const Win *w, const Tree *t) { return (tree_checks(w, t) ? 20 : 0) + tree_image(t); }
void box_paint(int x, int y, int k) {
	if (k < 1 || k > 5) return;
	Rect c = rect(x, y, 16, 16);
	bool full = k == 2 || k == 3 || k == 5;
	fill_round(c, 3, C_ALL, full && k != 5 ? C_ACCENT : C_EDGE);
	if (!full) fill_round(inset(c, 1), 2, C_ALL, k == 4 ? C_FACE : C_FIELD);
	else if (k == 3) fill(rect(c.x + 4, c.y + 7, 8, 2), C_FIELD);
	else { line(c.x + 3.5f, c.y + 8.5f, c.x + 6.5f, c.y + 11.5f, 2, C_FIELD); line(c.x + 6.5f, c.y + 11.5f, c.x + 12.5f, c.y + 4.5f, 2, C_FIELD); }
}
static void tree_fill(TvItem *i, Node *n, bool wide) {
	i->item = n; i->data = n->data;
	i->state = n->state | (n->open ? 0x20 : 0);
	i->children = n->child != NULL;
	if (i->mask & 1 && i->text) to_buffer(n->text, i->text, i->ntext, wide);
}
static LRESULT tree_notify(Win *w, int code, Node *old, Node *new) {
	if (!w->parent) return 0;
	bool wide = w->parent->wide;
	NmTree n = {{w->h, w->id, code}, 0, {0}, {0}, {0, 0}};
	if (old) { n.old.mask = 4 | 0x10; tree_fill(&n.old, old, wide); }
	if (new) { n.new.mask = 4 | 0x10; tree_fill(&n.new, new, wide); }
	return msg_send(w->parent->h, 0x4e, w->id, (LPARAM)&n, true);
}
static void tree_select(Win *w, Tree *t, Node *n, bool notify) {
	if (n == t->sel) return;
	Node *old = t->sel;
	HWND h = w->h;
	bool wide = w->parent && w->parent->wide;
	if (notify && tree_notify(w, wide ? -450 : -401, old, n)) return;
	if (!win_of(h)) return;
	t->sel = n;
	for (Node *p = n ? n->parent : NULL; p && p != &t->root; p = p->parent) p->open = true;
	redraw(w);
	if (notify) tree_notify(w, wide ? -451 : -402, old, n);
}
// Nom modifiable : un champ pose sur la ligne ; Entree valide, Echap annule, le focus perdu valide.
#define TREE_SLOW 0xed17
typedef struct { NmHdr hdr; TvItem item; } NmTreeName;
static void tree_edit_end(Win *w, Tree *t, bool ok) {
	Win *e = t->edit ? win_of(t->edit) : NULL;
	Node *n = t->editing;
	HWND h = w->h, eh = t->edit;
	t->edit = 0; t->editing = NULL;
	if (!e) return;
	bool wide = w->parent && w->parent->wide, had = focus_win == e;
	wchar16 *u = u16dup(e->text);
	char *a = strdup(e->text);
	w_DestroyWindow(eh);
	if (!(w = win_of(h))) { free(u); free(a); return; }
	if (had) w_SetFocus(h);
	if (w->parent && tree_has(&t->root, n)) {
		NmTreeName d = {{h, w->id, wide ? -460 : -411}, {.mask = 1 | 4 | 0x10, .item = n, .text = ok ? wide ? (void *)u : (void *)a : NULL, .ntext = 260, .data = n->data}};
		if (msg_send(w->parent->h, 0x4e, w->id, (LPARAM)&d, true) && ok && (w = win_of(h)) && tree_has(&t->root, n)) { free(n->text); n->text = strdup(a); }
	}
	free(u); free(a);
	if ((w = win_of(h))) redraw(w);
}
static HWND tree_edit_begin(Win *w, Tree *t, Node *n) {
	HWND h = w->h;
	if (!(w->style & 8) || !tree_has(&t->root, n)) return 0;
	tree_edit_end(w, t, true);
	if (!(w = win_of(h)) || !tree_has(&t->root, n)) return 0;
	int i = 0, row = tree_row(), cw, ch;
	Node *p = t->root.child;
	while (p && p != n) p = visible_next(t, p), i++;
	if (!p) return 0;
	win_client(w, &cw, &ch);
	if (i < t->top) t->top = i;
	if (i >= t->top + ch / row) t->top = i - ch / row + 1;
	int x = 4 + depth(t, n) * 16 + tree_indent(w, t) + 16;
	t->editing = n;
	HWND eh = win_create("edit", n->text, 0x50800080, 0, x, (i - t->top) * row + (row - 22) / 2, imax(80, cw - x - 4), 22, h, 1);
	if (!(w = win_of(h))) return 0;
	t->edit = eh;
	Win *e = win_of(eh);
	if (e) e->font = w->font;
	w_SetFocus(eh);
	msg_send(eh, 0xb1, 0, -1, true);
	if (w->parent) {
		bool wide = w->parent->wide;
		wchar16 *u = u16dup(n->text);
		NmTreeName d = {{h, w->id, wide ? -459 : -410}, {.mask = 1 | 4 | 0x10, .item = n, .text = wide ? (void *)u : (void *)n->text, .ntext = 260, .data = n->data}};
		bool refused = msg_send(w->parent->h, 0x4e, w->id, (LPARAM)&d, true) != 0;
		free(u);
		if (refused && (w = win_of(h)) && t->edit == eh) { t->edit = 0; t->editing = NULL; w_DestroyWindow(eh); return 0; }
	}
	return eh;
}
bool tree_edit_key(Win *edit, int vk) {
	Win *w = edit->parent;
	if (!w || w->cls->builtin != CL_TREE || (vk != 13 && vk != 27)) return false;
	tree_edit_end(w, w->ctl, vk == 13);
	return true;
}
static LRESULT WINAPI tree_proc(HWND h, unsigned m, WPARAM wp, LPARAM lp) {
	Win *w = win_of(h);
	if (!w) return 0;
	Tree *t = w->ctl;
	if (!t) { t = w->ctl = calloc(1, sizeof *t); t->root.open = true; }
	int row = tree_row(), cw, ch;
	win_client(w, &cw, &ch);
	switch (m) {
	case 0x0f: {
		Paint p;
		if (!paint_start(w, &p)) return 0;
		edge(w, &p, focus_win == w ? C_ACCENT : C_EDGE);
		Rect r = p.r;
		fill(r, C_FIELD);
		int i = 0, y = r.y;
		for (Node *n = t->root.child; n && y < r.y + r.h; n = visible_next(t, n), i++) {
			if (i < t->top) continue;
			int x = r.x + 4 + depth(t, n) * 16, k = tree_indent(w, t);
			if (tree_checks(w, t)) box_paint(x + 18, y + (row - 16) / 2, tree_box(w, n));
			if (tree_image(t)) {
				int cx, cy;
				w_ImageList_GetIconSize(t->lists[0], &cx, &cy);
				DC *d = win_dc(w);
				w_ImageList_Draw(t->lists[0], n->img[n == t->sel], d, x + k + 16 - cx - r.x, y + (row - cy) / 2 - r.y, 1);
				dc_free(d);
				paint_start(w, &p);
			}
			if (n == t->sel) fill_round(rect(x + k + 14, y + 1, text_w(font_of(w), control_font_size(w), n->text) + 10, row - 2), 4, C_ALL, C_SELECT);
			if (n->child) {
				float cx = x + 7, cy = y + row / 2.0f;
				if (n->open) { line(cx - 4, cy - 2, cx, cy + 2, 1.5f, C_TEXT); line(cx, cy + 2, cx + 4, cy - 2, 1.5f, C_TEXT); }
				else { line(cx - 2, cy - 4, cx + 2, cy, 1.5f, C_TEXT); line(cx + 2, cy, cx - 2, cy + 4, 1.5f, C_TEXT); }
			}
			text(rect(x + k + 19, y, imax(0, r.x + r.w - x - k - 20 - SCROLL_W), row), LEFT, font_of(w), control_font_size(w), C_TEXT, n->text);
			y += row;
		}
		int all = 0, shown = imax(1, r.h / row);
		for (Node *n = t->root.child; n; n = visible_next(t, n)) all++;
		if (all > shown) { int th = imax(20, r.h * shown / all); fill_round(rect(r.x + r.w - SCROLL_W + 4, r.y + (r.h - th) * imin(t->top, all - shown) / (all - shown), 6, th), 3, C_ALL, C_EDGE); }
		return 0;
	}
	case 0x14: return 1;
	case 0x87: return 0x81;
	case 0x1108: return wp < 3 ? (LRESULT)t->lists[wp] : 0;
	case 0x1109: { if (wp > 2) return 0; void *old = t->lists[wp]; t->lists[wp] = (void *)lp; redraw(w); return (LRESULT)old; }
	case 0x1127: return tree_has(&t->root, (Node *)wp) ? (LRESULT)((((Node *)wp)->state | (((Node *)wp)->open ? 0x20 : 0) | (tree_checks(w, t) ? tree_box(w, (Node *)wp) << 12 : 0)) & lp) : 0;
	case 0x1111: { // TVM_HITTEST
		struct { Point pt; uint32_t flags; Node *item; } *k = (void *)lp;
		k->item = NULL;
		k->flags = k->pt.x < 0 ? 0x800 : k->pt.x >= cw ? 0x400 : k->pt.y < 0 ? 0x100 : k->pt.y >= ch ? 0x200 : 1;
		if (k->flags != 1) return 0;
		int i = t->top + k->pt.y / row;
		Node *n = t->root.child;
		while (n && i-- > 0) n = visible_next(t, n);
		if (!n) return 0;
		int x = k->pt.x - 4 - depth(t, n) * 16, in = tree_indent(w, t);
		k->flags = x < 0 ? 8 : x < 16 ? (n->child ? 0x10 : 8) : x < 18 + in - tree_image(t) && in > tree_image(t) ? 0x40 : x < 18 + in && in ? 2 : x < 24 + in + text_w(font_of(w), control_font_size(w), n->text) ? 4 : 0x20;
		k->item = n;
		return (LRESULT)n;
	}
	case 0x1100: case 0x1132: { // TVM_INSERTITEM
		struct { Node *parent, *after; TvItem item; } const *in = (const void *)lp;
		if (t->count >= 20000) return 0;
		Node *parent = (intptr_t)in->parent == -0x10000 || !in->parent || !tree_has(&t->root, in->parent) ? &t->root : in->parent;
		Node *n = calloc(1, sizeof *n);
		n->parent = parent;
		n->text = from_wide_arg(in->item.mask & 1 ? in->item.text : NULL, m == 0x1132);
		if (in->item.mask & 4) n->data = in->item.data;
		if (in->item.mask & 2) n->img[0] = n->img[1] = in->item.image;
		if (in->item.mask & 0x20) n->img[1] = in->item.selimage;
		if (in->item.mask & 8) tree_state(n, in->item.state, in->item.state_mask);
		Node **at = &parent->child;
		intptr_t after = (intptr_t)in->after;
		while (*at && after != -0xffff && !(after == -0xfffd && strcasecmp((*at)->text, n->text) > 0)) {
			bool stop = *at == in->after;
			at = &(*at)->next;
			if (stop) break;
		}
		n->next = *at;
		*at = n;
		t->count++;
		redraw(w);
		return (LRESULT)n;
	}
	case 0x1101: { // TVM_DELETEITEM
		Node *n = (Node *)lp;
		if (!n || (intptr_t)n == -0x10000) { tree_free(t, &t->root); redraw(w); return 1; }
		if (!tree_has(&t->root, n)) return 0;
		tree_free(t, n);
		for (Node **at = &n->parent->child; *at; at = &(*at)->next) if (*at == n) { *at = n->next; break; }
		if (t->sel == n) t->sel = NULL;
		free(n->text); free(n); t->count--;
		redraw(w);
		return 1;
	}
	case 0x1102: { // TVM_EXPAND
		Node *n = (Node *)lp;
		if (!tree_has(&t->root, n)) return 0;
		n->open = wp == 2 ? true : wp == 1 ? false : !n->open;
		redraw(w);
		return 1;
	}
	case 0x1105: return t->count;
	case 0x110a: { // TVM_GETNEXTITEM
		Node *n = (Node *)lp;
		if (wp == 0) return (LRESULT)t->root.child;
		if (wp == 9) return (LRESULT)t->sel;
		if (wp == 5) { Node *f = t->root.child; for (int i = 0; f && i < t->top; i++) f = visible_next(t, f); return (LRESULT)f; }
		if (wp == 4 && (!n || (intptr_t)n == -0x10000)) return (LRESULT)t->root.child;
		if (!tree_has(&t->root, n)) return 0;
		if (wp == 1) return (LRESULT)n->next;
		if (wp == 2) { Node *p = n->parent->child; if (p == n) return 0; while (p->next != n) p = p->next; return (LRESULT)p; }
		if (wp == 3) return n->parent == &t->root ? 0 : (LRESULT)n->parent;
		if (wp == 4) return (LRESULT)n->child;
		if (wp == 6) return (LRESULT)visible_next(t, n);
		return 0;
	}
	case 0x110b: if (lp && !tree_has(&t->root, (Node *)lp)) return 0; if (wp == 9) tree_select(w, t, (Node *)lp, true); return 1;
	case 0x110c: case 0x113e: { TvItem *i = (TvItem *)lp; if (!tree_has(&t->root, i->item)) return 0; tree_fill(i, i->item, m == 0x113e); return 1; }
	case 0x110d: case 0x113f: {
		const TvItem *i = (const TvItem *)lp;
		if (!tree_has(&t->root, i->item)) return 0;
		if (i->mask & 1) { free(i->item->text); i->item->text = from_wide_arg(i->text, m == 0x113f); }
		if (i->mask & 4) i->item->data = i->data;
		if (i->mask & 2) i->item->img[0] = i->image;
		if (i->mask & 0x20) i->item->img[1] = i->selimage;
		if (i->mask & 8) tree_state(i->item, i->state, i->state_mask);
		redraw(w);
		return 1;
	}
	case 0x1104: { // TVM_GETITEMRECT
		Node *want = *(Node **)lp;
		int i = 0;
		for (Node *n = t->root.child; n; n = visible_next(t, n), i++) if (n == want) { *(WRect *)lp = (WRect){0, (i - t->top) * row, cw, (i - t->top + 1) * row}; return 1; }
		return 0;
	}
	case 0x1110: return ch / row;
	case 0x1114: return 1;
	case 0x111b: return row;
	case 0x111: if (t->edit && (HWND)lp == t->edit && (wp >> 16) == 0x200) { tree_edit_end(w, t, true); return 0; } break;
	case 0x110e: case 0x1141: return (LRESULT)tree_edit_begin(w, t, (Node *)lp);
	case 0x110f: return (LRESULT)t->edit;
	case 0x1116: tree_edit_end(w, t, !wp); return 1;
	case 0x113: if (wp != TREE_SLOW) break; w_KillTimer(h, TREE_SLOW); if (focus_win == w && t->slow && t->slow == t->sel) tree_edit_begin(w, t, t->slow); return 0;
	case 0x202: if (t->slow) w_SetTimer(h, TREE_SLOW, 500, NULL); return 0;
	case 0x201: case 0x203: {
		bool had = focus_win == w;
		w_KillTimer(h, TREE_SLOW);
		t->slow = NULL;
		tree_edit_end(w, t, true);
		if (!(w = win_of(h))) return 0;
		w_SetFocus(h); if (!(w = win_of(h))) return 0;
		int i = t->top + (int16_t)(lp >> 16) / row, x = (int16_t)lp;
		Node *n = t->root.child;
		while (n && i-- > 0) n = visible_next(t, n);
		if (!n) return 0;
		int left = 4 + depth(t, n) * 16;
		if (n->child && ((x >= left && x < left + 16) || m == 0x203)) { n->open = !n->open; redraw(w); if (m == 0x201) return 0; }
		int k = tree_indent(w, t);
		if (k && x >= left + 16 && x < left + 18 + k) { // sur la case : rien d'autre n'est choisi ; le programme la change lui-meme, sauf TVS_CHECKBOXES
			if (w->style & 0x100) { tree_state(n, (tree_box(w, n) == 2 ? 1u : 2u) << 12, 0xf000); redraw(w); }
			tree_notify(w, -2, NULL, NULL);
			return 0;
		}
		if (m == 0x201 && had && n == t->sel && w->style & 8 && x >= left + 16 + k) t->slow = n;
		tree_select(w, t, n, true);
		if (win_of(h)) tree_notify(w, m == 0x203 ? -3 : -2, NULL, NULL);
		return 0;
	}
	case 0x100: {
		Node *n = t->sel ? t->sel : t->root.child, *to = NULL;
		if (!n) return 0;
		if (w->parent) {
			struct { NmHdr hdr; uint16_t key; uint32_t flags; } nk = {{h, w->id, -412}, wp, 0}; // TVN_KEYDOWN
			msg_send(w->parent->h, 0x4e, w->id, (LPARAM)&nk, true);
			if (!win_of(h) || !tree_has(&t->root, n)) return 0;
		}
		if (wp == 0x20 && w->style & 0x100) tree_state(n, (tree_box(w, n) == 2 ? 1u : 2u) << 12, 0xf000);
		if (wp == 0x28) to = visible_next(t, n);
		else if (wp == 0x26) { for (Node *p = t->root.child; p && p != n; p = visible_next(t, p)) to = p; }
		else if (wp == 0x27) { if (n->child && !n->open) n->open = true; else to = n->child; }
		else if (wp == 0x25) { if (n->child && n->open) n->open = false; else if (n->parent != &t->root) to = n->parent; }
		if (to) {
			tree_select(w, t, to, true);
			if (!(w = win_of(h))) return 0;
			int i = 0;
			for (Node *p = t->root.child; p && p != to; p = visible_next(t, p)) i++;
			if (i < t->top) t->top = i;
			if (i >= t->top + ch / row) t->top = i - ch / row + 1;
		}
		redraw(w);
		return 0;
	}
	case 0x20a: { int n = 0; for (Node *p = t->root.child; p; p = visible_next(t, p)) n++; t->top = iclamp(t->top - (int16_t)(wp >> 16) / 40, 0, imax(0, n - ch / row)); redraw(w); return 0; }
	case 7: case 8: redraw(w); return 0;
	case 0x30: w->font = (Gdi *)wp; redraw(w); return 0;
	case 0x82: tree_free(t, &t->root); free(t); w->ctl = NULL; break;
	}
	return w_DefWindowProcW(h, m, wp, lp);
}
// --- barre d'outils -----------------------------------------------------------------------------------------
typedef struct { int image, cmd; uint8_t state, style; uintptr_t data; char *text; int width; Rect r; } Tool; // r : place calculee, dans le client
typedef struct { int image, cmd; uint8_t state, style; uint8_t pad[sizeof(void *) == 8 ? 6 : 2]; uintptr_t data; intptr_t text; } TbButton;
typedef struct { uint32_t size, mask; int cmd, image; uint8_t state, style; uint16_t cx; uintptr_t data; void *text; int ntext; } TbInfo;
_Static_assert(sizeof(TbButton) == (sizeof(void *) == 8 ? 32 : 20), "TBBUTTON");
_Static_assert(sizeof(TbInfo) == (sizeof(void *) == 8 ? 48 : 32), "TBBUTTONINFO");
typedef struct { Tool *it; int n, bw, bh, iw, ih, hot, down, rows, padx, pady; void *lists[3], *own; char **words; int nwords; uint32_t ext; } Bar; // lists : normale, survolee, indisponible
static int bar_index(const Bar *b, int cmd) { for (int i = 0; i < b->n; i++) if (b->it[i].cmd == cmd && !(b->it[i].style & 1)) return i; return -1; }
static void bar_sizes(Win *w, const Bar *b, int *iw, int *ih) {
	*iw = b->iw; *ih = b->ih;
	if (b->lists[0]) w_ImageList_GetIconSize(b->lists[0], iw, ih);
	(void)w;
}
static bool bar_label(const Win *w, const Bar *b, const Tool *t) { return t->text && *t->text && !(w->style & 0x1000 && b->ext & 8 && !(t->style & 0x40)); }
static void bar_layout(Win *w, Bar *b) {
	int iw, ih, cw, ch, x = 0, y = 0, high = b->bh, size = control_font_size(w), font = font_of(w);
	win_client(w, &cw, &ch);
	bar_sizes(w, b, &iw, &ih);
	bool any = false;
	for (int i = 0; i < b->n; i++) any |= bar_label(w, b, &b->it[i]);
	high = imax(high, ih + b->pady + (any && !(w->style & 0x1000) ? font_height(size) : 0));
	b->rows = b->n ? 1 : 0;
	for (int i = 0; i < b->n; i++) {
		Tool *t = &b->it[i];
		if (t->state & 8) { t->r = rect(0, 0, 0, 0); continue; }
		int tw = bar_label(w, b, t) ? text_w(font, size, t->text) : 0, wide;
		if (t->style & 1) wide = t->width ? t->width : t->image > 0 ? t->image : 8;
		else if (t->width) wide = t->width;
		else if (w->style & 0x1000) wide = imax(iw + b->padx + (tw ? tw + 6 : 0), t->style & 0x10 ? 0 : b->bw);
		else wide = imax(imax(iw + b->padx, tw + 8), b->bw);
		if (!t->width && t->style & 8 && b->ext & 1) wide += 14;
		if (w->style & 0x200 && x && x + wide > cw && !(t->style & 1)) { x = 0; y += high; b->rows++; }
		t->r = rect(x, y, wide, high);
		x += wide;
		if (t->state & 0x20) { x = 0; y += high; b->rows++; }
	}
}
static int bar_height(Win *w, Bar *b) { bar_layout(w, b); int h = b->bh; for (int i = 0; i < b->n; i++) h = imax(h, b->it[i].r.y + b->it[i].r.h); return h + 4; }
static void bar_dock(Win *w, Bar *b) { // se range en haut (ou en bas) de la fenetre, sauf CCS_NORESIZE et CCS_NOPARENTALIGN
	if (w->style & 0xc || !w->parent) return;
	int cw, ch, high = bar_height(w, b);
	win_client(w->parent, &cw, &ch);
	int y = (w->style & 3) == 3 ? ch - high : 0;
	if (w->x != 0 || w->y != y || w->w != cw || w->h_ != high) w_MoveWindow(w->h, 0, y, cw, high, 1);
}
static int bar_at(Win *w, Bar *b, LPARAM lp) {
	int x = (int16_t)lp, y = (int16_t)(lp >> 16);
	bar_layout(w, b);
	for (int i = 0; i < b->n; i++) { Rect r = b->it[i].r; if (x >= r.x && x < r.x + r.w && y >= r.y && y < r.y + r.h) return b->it[i].style & 1 ? -1 - i : i; }
	return -1 - b->n;
}
int bar_tip_at(Win *w, int x, int y) {
	Bar *b = w->ctl;
	int i = b ? bar_at(w, b, (uint16_t)x | (uint32_t)(uint16_t)y << 16) : -1;
	return i >= 0 && i < b->n ? i : -1;
}
void bar_tip_text(Win *w, int i, char *out, int cap) { // TTN_GETDISPINFO au parent, sinon le texte cache du bouton
	Bar *b = w->ctl;
	out[0] = 0;
	if (!b || i < 0 || i >= b->n || !w->parent) return;
	bool wide = w->parent->wide;
	int cmd = b->it[i].cmd;
	HWND h = w->h;
	struct { NmHdr hdr; void *text; wchar16 buf[80]; void *inst; unsigned flags; LPARAM data; } n = {{h, (uintptr_t)cmd, wide ? -530 : -520}, NULL, {0}, NULL, 0, (LPARAM)b->it[i].data};
	n.text = n.buf;
	msg_send(w->parent->h, 0x4e, cmd, (LPARAM)&n, true);
	if ((uintptr_t)n.text > 0xffff) { char *s = from_wide_arg(n.text, wide); snprintf(out, cap, "%s", s); free(s); }
	else if (n.inst && n.text) { int len; const wchar16 *s = res_string(module_at(n.inst), (uintptr_t)n.text, &len); if (s) u16_to_u8(s, len, out, cap - 1); }
	if (!out[0] && (w = win_of(h)) && (b = w->ctl) && i < b->n && b->it[i].text && !bar_label(w, b, &b->it[i])) snprintf(out, cap, "%s", b->it[i].text);
}
static bool bar_live(const Bar *b, int i) { return i >= 0 && i < b->n && b->it[i].state & 4 && !(b->it[i].style & 1); }
static void bar_check(Bar *b, int i, bool on) {
	Tool *t = &b->it[i];
	if (on && t->style & 4) { // groupe : un seul enfonce entre deux separateurs
		for (int k = i - 1; k >= 0 && b->it[k].style & 4 && !(b->it[k].style & 1); k--) b->it[k].state &= ~1;
		for (int k = i + 1; k < b->n && b->it[k].style & 4 && !(b->it[k].style & 1); k++) b->it[k].state &= ~1;
	}
	t->state = on ? t->state | 1 : t->state & ~1;
}
static char *bar_text(const Bar *b, intptr_t s, bool wide) {
	if (s == -1) return NULL;
	if ((uintptr_t)s >= 0x10000) return from_wide_arg((const void *)s, wide);
	return (int)(s & 0xffff) < b->nwords ? strdup(b->words[s & 0xffff]) : NULL;
}
static bool bar_insert(Bar *b, int at, const TbButton *in, bool wide) {
	Tool *it = b->n < 4096 ? realloc(b->it, (b->n + 1) * sizeof *it) : NULL;
	if (!it) return false;
	b->it = it;
	if (at < 0 || at > b->n) at = b->n;
	memmove(it + at + 1, it + at, (b->n - at) * sizeof *it);
	it[at] = (Tool){in->image, in->cmd, in->state, in->style, in->data, in->style & 1 ? NULL : bar_text(b, in->text, wide), 0, {0, 0, 0, 0}};
	b->n++;
	return true;
}
static void bar_paint(Win *w, Bar *b) {
	Paint p;
	bar_layout(w, b);
	if (!paint_start(w, &p)) return;
	int iw, ih, size = control_font_size(w), font = font_of(w);
	bar_sizes(w, b, &iw, &ih);
	fill(p.r, C_FACE);
	for (int i = 0; i < b->n; i++) {
		const Tool *t = &b->it[i];
		Rect r = rect(p.r.x + t->r.x, p.r.y + t->r.y, t->r.w, t->r.h);
		if (t->state & 8) continue;
		if (t->style & 1) { if (r.w >= 3) fill(rect(r.x + r.w / 2, r.y + 4, 1, r.h - 8), C_LINE); continue; }
		bool on = t->state & 4 && !DISABLED(w), press = t->state & 2 || (b->down == i && b->hot == i), label = bar_label(w, b, t), list = w->style & 0x1000;
		if (press || t->state & 1 || (on && b->hot == i)) fill_round(inset(r, 1), 4, C_ALL, press || t->state & 1 ? C_PRESS : C_HOVER);
		int arrow = t->style & 8 && b->ext & 1 ? 14 : 0, room = r.w - arrow, x = list && label ? r.x + b->padx / 2 : r.x + (room - iw) / 2;
		int y = label && !list ? r.y + (r.h - ih - font_height(size)) / 2 : r.y + (r.h - ih) / 2;
		void *l = !on && b->lists[2] ? b->lists[2] : on && b->hot == i && b->lists[1] ? b->lists[1] : b->lists[0];
		if (l && t->image >= 0) {
			DC *d = win_dc(w);
			w_ImageList_DrawState(l, t->image & 0xffff, d, x - p.r.x, y - p.r.y, !on && !b->lists[2]);
			dc_free(d);
			if (!paint_start(w, &p)) return;
		}
		if (label) text(list ? rect(x + iw + 4, r.y, r.x + room - x - iw - 4, r.h) : rect(r.x, y + ih, room, font_height(size)), list ? LEFT : CENTER, font, size, on ? C_TEXT : C_DIM, t->text);
		if (arrow) { float cx = r.x + r.w - 8, cy = r.y + r.h / 2.0f; line(cx - 3, cy - 1.5f, cx, cy + 1.5f, 1.5f, on ? C_TEXT : C_DIM); line(cx, cy + 1.5f, cx + 3, cy - 1.5f, 1.5f, on ? C_TEXT : C_DIM); }
	}
}
static void bar_out(const Bar *b, int i, TbButton *o) { const Tool *t = &b->it[i]; memset(o, 0, sizeof *o); o->image = t->image; o->cmd = t->cmd; o->state = t->state; o->style = t->style; o->data = t->data; o->text = -1; }
static void bar_free(Bar *b) {
	for (int i = 0; i < b->n; i++) free(b->it[i].text);
	for (int i = 0; i < b->nwords; i++) free(b->words[i]);
	if (b->own) w_ImageList_Destroy(b->own);
	free(b->it); free(b->words); free(b);
}
static LRESULT WINAPI bar_proc(HWND h, unsigned m, WPARAM wp, LPARAM lp) {
	Win *w = win_of(h);
	if (!w) return 0;
	Bar *b = w->ctl;
	if (!b) { b = w->ctl = calloc(1, sizeof *b); *b = (Bar){.bw = 23, .bh = 22, .iw = 16, .ih = 15, .hot = -1, .down = -1, .padx = 7, .pady = 6}; }
	int i = (int)wp, k = bar_index(b, i);
	bool in = i >= 0 && i < b->n;
	switch (m) {
	case 0x0f: bar_paint(w, b); return 0;
	case 0x14: return 1;
	case 0x05: bar_dock(w, b); return 0;
	case 0x401: case 0x402: case 0x403: case 0x404: case 0x405: { // activer, cocher, enfoncer, cacher, indetermine
		static const uint8_t bit[] = {4, 1, 2, 8, 0x10};
		if (k < 0) return 0;
		bool on = lp & 0xffff;
		uint8_t old = b->it[k].state;
		if (m == 0x402) bar_check(b, k, on); else b->it[k].state = on ? old | bit[m - 0x401] : old & ~bit[m - 0x401];
		if (b->it[k].state != old) redraw(w);
		return 1;
	}
	case 0x409: case 0x40a: case 0x40b: case 0x40c: case 0x40d: { static const uint8_t bit[] = {4, 1, 2, 8, 0x10}; return k < 0 ? 0 : (b->it[k].state & bit[m - 0x409]) != 0; }
	case 0x411: if (k < 0) return 0; if (b->it[k].state != (uint8_t)lp) { b->it[k].state = lp; redraw(w); } return 1;
	case 0x412: return k < 0 ? -1 : b->it[k].state;
	case 0x413: { // TB_ADDBITMAP : une image du programme, ou un bitmap deja charge
		const struct { void *inst; uintptr_t id; } *a = (const void *)lp;
		if (!a) return -1;
		if (a->inst == (void *)-1) { // images fournies par Windows
			if (!b->own) b->own = w_ImageList_Create(b->iw, b->ih, 0x21, 0, 0);
			if (!b->lists[0]) b->lists[0] = b->own;
			int first = std_images_add(b->own, a->id, imin(b->iw, b->ih));
			redraw(w);
			return first;
		}
		Gdi *g = a->inst ? w_LoadBitmapW(a->inst, (const wchar16 *)a->id) : (Gdi *)a->id;
		if (!b->own) b->own = w_ImageList_Create(b->iw, b->ih, 0x21, 0, 0);
		if (!b->lists[0]) b->lists[0] = b->own;
		int first = w_ImageList_AddMasked(b->own, g, 0xc0c0c0);
		if (a->inst && g) w_DeleteObject(g);
		redraw(w);
		return first;
	}
	case 0x432: // TB_LOADIMAGES
		if (lp != -1) return 0;
		if (!b->own) b->own = w_ImageList_Create(b->iw, b->ih, 0x21, 0, 0);
		if (!b->lists[0]) b->lists[0] = b->own;
		return std_images_add(b->own, wp, b->iw);
	case 0x414: case 0x444: { const TbButton *a = (const void *)lp; for (int j = 0; j < i; j++) if (!bar_insert(b, -1, a + j, m == 0x444)) return 0; redraw(w); return 1; }
	case 0x415: case 0x443: if (!bar_insert(b, i, (const void *)lp, m == 0x443)) return 0; redraw(w); return 1;
	case 0x416: if (!in) return 0; free(b->it[i].text); memmove(b->it + i, b->it + i + 1, (b->n - i - 1) * sizeof *b->it); b->n--; b->hot = b->down = -1; redraw(w); return 1;
	case 0x417: if (!in) return 0; bar_out(b, i, (TbButton *)lp); return 1;
	case 0x418: return b->n;
	case 0x419: return k;
	case 0x41c: case 0x44d: { // TB_ADDSTRING : textes separes par des zeros
		if (wp) return -1;
		int first = b->nwords;
		for (const char *s = (const char *)lp; s && (m == 0x44d ? *(const wchar16 *)s : *s); ) {
			b->words = realloc(b->words, (b->nwords + 1) * sizeof *b->words);
			b->words[b->nwords++] = from_wide_arg(s, m == 0x44d);
			s += m == 0x44d ? (wlen((const wchar16 *)s) + 1) * 2 : strlen(s) + 1;
		}
		return first;
	}
	case 0x433: i = k; in = k >= 0; // fallthrough
	case 0x41d: { if (!in || b->it[i].state & 8) return 0; bar_layout(w, b); Rect r = b->it[i].r; *(WRect *)lp = (WRect){r.x, r.y, r.x + r.w, r.y + r.h}; return 1; }
	case 0x41e: return 0;
	case 0x41f: b->bw = (uint16_t)lp; b->bh = (uint16_t)(lp >> 16); redraw(w); return 1;
	case 0x420: b->iw = imax(1, (uint16_t)lp); b->ih = imax(1, (uint16_t)(lp >> 16)); return 1;
	case 0x421: bar_dock(w, b); return 0;
	case 0x428: bar_layout(w, b); return b->rows;
	case 0x42a: if (!in) return 0; b->it[i].cmd = lp; return 1;
	case 0x42d: case 0x44b: { // TB_GETBUTTONTEXT
		if (k < 0 || !b->it[k].text) return -1;
		int n = u8_to_u16(b->it[k].text, strlen(b->it[k].text), NULL, 0);
		if (lp) to_buffer(b->it[k].text, (void *)lp, n + 1, m == 0x44b);
		return n;
	}
	case 0x430: case 0x434: case 0x436: { int j = m == 0x430 ? 0 : m == 0x434 ? 1 : 2; void *old = b->lists[j]; b->lists[j] = (void *)lp; redraw(w); return old == b->own ? 0 : (LRESULT)old; }
	case 0x431: return (LRESULT)b->lists[0];
	case 0x435: return (LRESULT)b->lists[1];
	case 0x437: return (LRESULT)b->lists[2];
	case 0x438: w->style = (uint32_t)lp; redraw(w); return 0;
	case 0x439: return w->style;
	case 0x43a: { int iw, ih; bar_sizes(w, b, &iw, &ih); return imax(b->bw, iw + b->padx) | imax(b->bh, ih + b->pady) << 16; }
	case 0x43f: case 0x441: case 0x440: case 0x442: { // TB_GETBUTTONINFO, TB_SETBUTTONINFO
		TbInfo *f = (TbInfo *)lp;
		int j = f->mask & 0x80000000 ? i : k;
		if (j < 0 || j >= b->n) return m == 0x43f || m == 0x441 ? -1 : 0;
		Tool *t = &b->it[j];
		if (m == 0x43f || m == 0x441) {
			if (f->mask & 1) f->image = t->image;
			if (f->mask & 2 && f->text && f->ntext > 0) to_buffer(t->text ? t->text : "", f->text, f->ntext, m == 0x43f);
			if (f->mask & 4) f->state = t->state;
			if (f->mask & 8) f->style = t->style;
			if (f->mask & 0x10) f->data = t->data;
			if (f->mask & 0x20) f->cmd = t->cmd;
			if (f->mask & 0x40) { bar_layout(w, b); f->cx = t->r.w; }
			return j;
		}
		if (f->mask & 1) t->image = f->image;
		if (f->mask & 2) { free(t->text); t->text = f->text ? from_wide_arg(f->text, m == 0x440) : NULL; }
		if (f->mask & 4) t->state = f->state;
		if (f->mask & 8) t->style = f->style;
		if (f->mask & 0x10) t->data = f->data;
		if (f->mask & 0x20) t->cmd = f->cmd;
		if (f->mask & 0x40) t->width = f->cx;
		redraw(w);
		return 1;
	}
	case 0x445: { const Point *p = (const Point *)lp; return bar_at(w, b, (uint16_t)p->x | (uint32_t)(uint16_t)p->y << 16); }
	case 0x447: return b->hot;
	case 0x448: { int old = b->hot; b->hot = bar_live(b, i) ? i : -1; redraw(w); return old; }
	case 0x453: { bar_layout(w, b); int cx = 0; for (int j = 0; j < b->n; j++) cx = imax(cx, b->it[j].r.x + b->it[j].r.w); ((int *)lp)[0] = cx; ((int *)lp)[1] = bar_height(w, b) - 4; return 1; }
	case 0x454: { uint32_t old = b->ext; b->ext = wp ? (old & ~(uint32_t)wp) | ((uint32_t)lp & (uint32_t)wp) : (uint32_t)lp; redraw(w); return old; }
	case 0x455: return b->ext;
	case 0x456: return b->padx | b->pady << 16;
	case 0x457: { int old = b->padx | b->pady << 16; if ((uint16_t)lp != 0xffff) b->padx = (uint16_t)lp; if ((uint16_t)(lp >> 16) != 0xffff) b->pady = (uint16_t)(lp >> 16); return old; }
	case 0x200: { int j = bar_at(w, b, lp); if (!bar_live(b, j)) j = -1; if (j != b->hot) { b->hot = j; redraw(w); } return 0; }
	case 0x2a3: if (b->hot >= 0) { b->hot = -1; redraw(w); } return 0;
	case 0x201: case 0x203: {
		int j = bar_at(w, b, lp);
		if (!bar_live(b, j)) return 0;
		Rect r = b->it[j].r;
		if (b->it[j].style & 0x80 || (b->it[j].style & 8 && (!(b->ext & 1) || (int16_t)lp >= r.x + r.w - 14))) { // TBN_DROPDOWN
			struct { NmHdr hdr; int item; TbButton b; int ntext; void *text; WRect r; } n = {{h, w->id, -710}, b->it[j].cmd, {0}, 0, NULL, {r.x, r.y, r.x + r.w, r.y + r.h}};
			bar_out(b, j, &n.b);
			LRESULT v = w->parent ? msg_send(w->parent->h, 0x4e, w->id, (LPARAM)&n, true) : 0;
			if (v != 2) return 0; // TBDDRET_TREATPRESSED : comme un bouton ordinaire
			if (!(w = win_of(h)) || !bar_live(b, j)) return 0;
		}
		b->hot = b->down = j;
		w_SetCapture(h);
		redraw(w);
		return 0;
	}
	case 0x202: {
		int j = b->down;
		if (j < 0) return 0;
		b->down = -1;
		bool hit = bar_at(w, b, lp) == j && bar_live(b, j);
		if (hit && b->it[j].style & 2 && !(b->it[j].style & 4 && b->it[j].state & 1)) bar_check(b, j, !(b->it[j].state & 1));
		int cmd = b->it[j].cmd;
		w_ReleaseCapture();
		if (!(w = win_of(h))) return 0;
		redraw(w);
		if (hit && w->parent) msg_send(w->parent->h, 0x111, cmd & 0xffff, (LPARAM)h, true);
		return 0;
	}
	case 0x215: if (b->down >= 0) { b->down = -1; redraw(w); } return 0;
	case 0x0a: redraw(w); return 0;
	case 0x30: w->font = (Gdi *)wp; redraw(w); return 0;
	case 0x31: return (LRESULT)w->font;
	case 0x82: w->ctl = NULL; bar_free(b); break;
	}
	return w_DefWindowProcW(h, m, wp, lp);
}
void controls_init(void) {
	static const struct { const char *name; WndProc proc; int kind; uintptr_t cursor; } t[] = {
		{"button", button_proc, CL_BUTTON, 32512}, {"static", static_proc, CL_STATIC, 32512}, {"edit", edit_proc, CL_EDIT, 32513},
		{"listbox", list_proc, CL_LIST, 32512}, {"combobox", combo_proc, CL_COMBO, 32512}, {"msctls_statusbar32", status_proc, CL_STATUS, 32512},
		{"msctls_progress32", progress_proc, CL_PROGRESS, 32512}, {"SysTreeView32", tree_proc, CL_TREE, 32512}, {"ToolbarWindow32", bar_proc, CL_TOOLBAR, 32512},
	};
	for (unsigned i = 0; i < sizeof t / sizeof *t; i++) {
		Class *c = class_add(t[i].name, t[i].proc, true, t[i].kind);
		c->cursor = (void *)t[i].cursor;
		c->style = 8;
	}
	listes_init();
	communs_init();
	richedit_init();
}
