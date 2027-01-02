// Menus : barre, menus surgissants dessines par-dessus la fenetre, accelerateurs.
#include "wnd.h"

#define ITEM_H 28
#define SEP_H 9
typedef struct { Menu *m; Rect r; int hot, scroll, full; } Popup; // full : hauteur sans coupe
static Popup pop[8];
static int npop, bar_open = -1, bar_hot = -1;
static HWND owner;   // fenetre qui recoit les commandes
static HWND surface; // fenetre principale sur laquelle on dessine
static bool tracking, return_cmd;
static uint32_t chosen;

bool menu_active(void) { return npop > 0; }
static void touch(void) { Win *t = win_of(surface); if (t) t->dirty = true; }
static Menu **vivants; // les menus existants, pour IsMenu : une poignee quelconque ne doit pas etre lue
static int nvivants;
static Menu *new_menu(bool popup) {
	Menu *m = calloc(1, sizeof *m);
	m->popup = popup;
	vivants = realloc(vivants, (nvivants + 1) * sizeof *vivants);
	vivants[nvivants++] = m;
	return m;
}
W(BOOL, IsMenu, Menu *m) {
	for (int i = 0; m && i < nvivants; i++) if (vivants[i] == m) return 1;
	SETERR(1401);
	return 0;
}
void menu_destroy(Menu *m) {
	if (!m) return;
	for (int i = 0; i < m->n; i++) { free(m->it[i].text); menu_destroy(m->it[i].sub); }
	free(m->it);
	for (int i = 0; i < nvivants; i++) if (vivants[i] == m) { vivants[i] = vivants[--nvivants]; break; }
	free(m);
}
static MenuItem *insert(Menu *m, int at) {
	if (m->n >= 4096) return NULL;
	if (m->n == m->cap) { m->cap = m->cap ? m->cap * 2 : 8; m->it = realloc(m->it, m->cap * sizeof *m->it); }
	if (at < 0 || at > m->n) at = m->n;
	memmove(m->it + at + 1, m->it + at, (m->n - at) * sizeof *m->it);
	m->n++;
	memset(&m->it[at], 0, sizeof *m->it);
	return &m->it[at];
}
static MenuItem *find_in(Menu *m, uintptr_t item, bool bypos, Menu **parent, int *index, int depth) {
	if (!m || depth > 8) return NULL;
	if (bypos) {
		if (item >= (uintptr_t)m->n) return NULL;
		if (parent) *parent = m, *index = item;
		return &m->it[item];
	}
	for (int i = 0; i < m->n; i++) {
		if (m->it[i].id == item && !(m->it[i].flags & 0x800)) { if (parent) *parent = m, *index = i; return &m->it[i]; }
		if (m->it[i].sub) { MenuItem *r = find_in(m->it[i].sub, item, false, parent, index, depth + 1); if (r) return r; }
	}
	return NULL;
}
MenuItem *menu_find(Menu *m, uintptr_t item, bool bypos) { return find_in(m, item, bypos, NULL, NULL, 0); }

// --- ressources ------------------------------------------------------------------------------------
static uint16_t g16(const uint8_t *p) { return p[0] | p[1] << 8; }
static uint32_t g32(const uint8_t *p) { return g16(p) | (uint32_t)g16(p + 2) << 16; }
static char *rtext(const uint8_t *d, uint32_t size, uint32_t *off) {
	uint32_t o = *off, n = 0;
	while (o + 2 * n + 2 <= size && g16(d + o + 2 * n)) n++;
	wchar16 *w = calloc(n + 1, 2);
	memcpy(w, d + o, 2 * n);
	*off = o + 2 * n + 2;
	char *s = u8dup(w);
	free(w);
	return s ? s : strdup("");
}
static void parse(Menu *m, const uint8_t *d, uint32_t size, uint32_t *off, bool ex, int depth) {
	while (depth < 8 && m->n < 1000) {
		uint32_t flags, id = 0, state = 0;
		bool last, sub;
		if (ex) {
			if (*off + 14 > size) return;
			uint32_t type = g32(d + *off);
			state = g32(d + *off + 4); id = g32(d + *off + 8);
			uint16_t info = g16(d + *off + 12);
			*off += 14;
			last = info & 0x80; sub = info & 1;
			flags = type & 0x800;
		} else {
			if (*off + 4 > size) return;
			flags = g16(d + *off);
			*off += 2;
			last = flags & 0x80; sub = flags & 0x10;
			if (!sub) { if (*off + 2 > size) return; id = g16(d + *off); *off += 2; }
		}
		MenuItem *it = insert(m, -1);
		it->text = rtext(d, size, off);
		it->id = id;
		it->flags = (flags & ~0x90u) | (state & 0x100b);
		if (!ex && !sub && !id && !*it->text) it->flags |= 0x800;
		if (ex) *off = (*off + 3) & ~3u;
		if (sub) {
			if (ex) *off += 4;
			it->sub = new_menu(true);
			it->flags |= 0x10;
			parse(it->sub, d, size, off, ex, depth + 1);
		}
		if (last) return;
	}
}
static Menu *from_template(const uint8_t *d, uint32_t size) {
	if (size < 4) return NULL;
	bool ex = g16(d) == 1;
	uint32_t off = 4 + g16(d + 2);
	Menu *m = new_menu(false);
	parse(m, d, size, &off, ex, 0);
	return m;
}
Menu *menu_load(const Module *mod, const void *name) {
	uint32_t size;
	const uint8_t *d = mod && name ? res_find(mod, (void *)4, name, &size) : NULL;
	return d ? from_template(d, size) : NULL;
}

// --- dessin -----------------------------------------------------------------------------------------------
static void label(const char *s, char *o, size_t n, const char **accel) {
	size_t k = 0;
	const char *tab = strchr(s, '\t');
	*accel = tab ? tab + 1 : "";
	for (const char *p = s; *p && p != tab && k + 1 < n; p++) { if (*p == '&') { if (p[1] == '&') p++; else continue; } o[k++] = *p; }
	o[k] = 0;
}
static uint32_t mnemonic(const char *s) {
	for (; *s; s++) if (*s == '&') { if (s[1] == '&') s++; else return (uint32_t)(uint8_t)s[1] | 32; }
	return 0;
}
static int bar_item(Menu *m, int i, Rect *r) {
	int x = 4;
	for (int k = 0; k < m->n; k++) {
		char l[256];
		const char *a;
		label(m->it[k].text ? m->it[k].text : "", l, sizeof l, &a);
		int w = text_w(F_REG, 14, l) + 18;
		if (k == i) { if (r) *r = rect(x, 2, w, MENU_H - 4); return w; }
		x += w;
	}
	return 0;
}
static int bar_at(Menu *m, int x, int y) {
	Rect r;
	for (int i = 0; y < MENU_H && i < m->n; i++) { bar_item(m, i, &r); if (x >= r.x && x < r.x + r.w) return i; }
	return -1;
}
void menu_draw_bar(Win *t) {
	Menu *m = t->menu;
	gfx_target(t->canvas, t->cw, t->ch);
	gfx_clip(rect(0, 0, t->cw, MENU_H));
	fill(rect(0, 0, t->cw, MENU_H), C_FACE);
	fill(rect(0, MENU_H - 1, t->cw, 1), C_LINE);
	for (int i = 0; i < m->n; i++) {
		Rect r;
		bar_item(m, i, &r);
		if (surface == t->h && (i == bar_open || i == bar_hot)) fill_round(r, 5, C_ALL, i == bar_open ? C_PRESS : C_HOVER);
		char l[256];
		const char *a;
		label(m->it[i].text ? m->it[i].text : "", l, sizeof l, &a);
		text(r, CENTER, F_REG, 14, m->it[i].flags & 3 ? C_DIM : C_TEXT, l);
	}
}
static int item_h(const MenuItem *it) { return it->flags & 0x800 ? SEP_H : ITEM_H; }
static void size_popup(Menu *m, int *w, int *h) {
	*w = imax(160, m->min_w); *h = 10;
	for (int i = 0; i < m->n; i++) {
		char l[256];
		const char *a;
		label(m->it[i].text ? m->it[i].text : "", l, sizeof l, &a);
		*w = imax(*w, text_w(F_REG, 14, l) + text_w(F_REG, 14, a) + 72 + m->it[i].indent * 10 + (m->it[i].list ? 8 : 0));
		*h += item_h(&m->it[i]);
	}
}
void menu_overlay(Win *t, uint32_t *px, int w, int h) {
	if (!npop || surface != t->h) return;
	gfx_target(px, w, h);
	for (int p = 0; p < npop; p++) {
		Menu *m = pop[p].m;
		Rect r = pop[p].r;
		gfx_clip(rect(0, 0, w, h));
		shadow(r, 8, 12, 70);
		fill_round(rect(r.x - 1, r.y - 1, r.w + 2, r.h + 2), 9, C_ALL, C_LINE);
		fill_round(r, 8, C_ALL, 0xfff9f9f9);
		gfx_clip(rect(r.x, r.y + 1, r.w, r.h - 2));
		int y = r.y + 5 - pop[p].scroll;
		for (int i = 0; i < m->n; i++) {
			MenuItem *it = &m->it[i];
			if (it->flags & 0x800) { fill(rect(r.x + 1, y + SEP_H / 2, r.w - 2, 1), C_LINE); y += SEP_H; continue; }
			Rect row = rect(r.x + 4, y + 1, r.w - 8, ITEM_H - 2);
			if (i == pop[p].hot && !(it->flags & 3)) fill_round(row, 5, C_ALL, 0xffececec);
			if (it->flags & 0x80000000u) { fill_round(row, 5, C_ALL, 0xffececec); fill_round(rect(row.x, row.y + 6, 3, row.h - 12), 1, C_ALL, C_ACCENT); }
			uint32_t c = it->flags & 3 ? C_DIM : C_TEXT;
			char l[256];
			const char *a;
			label(it->text ? it->text : "", l, sizeof l, &a);
			int mid = y + ITEM_H / 2, left = 30 + it->indent * 10;
			if (it->flags & 8 && it->flags & 0x200) ellipse(r.x + 16, mid, 3.5f, 3.5f, c);
			else if (it->flags & 8) { line(r.x + 11, mid, r.x + 14, mid + 3, 1.6f, c); line(r.x + 14, mid + 3, r.x + 20, mid - 4, 1.6f, c); }
			else if (it->bitmap && (uintptr_t)it->bitmap > 0x10000 && it->bitmap->px && it->bitmap->w <= 24 && it->bitmap->h <= 24) blit(it->bitmap->px, it->bitmap->w, it->bitmap->h, r.x + 8, mid - it->bitmap->h / 2, it->bitmap->bpp == 32);
			if (it->list) {
				int ix, iy;
				if (w_ImageList_GetIconSize(it->list, &ix, &iy) && it->image >= 0) {
					DC *d = dc_new();
					d->px = px; d->w = w; d->h = h; d->clip = rect(r.x, r.y + 1, r.w, r.h - 2);
					w_ImageList_Draw(it->list, it->image, d, r.x + 10 + it->indent * 10, mid - iy / 2, 1);
					dc_free(d);
					gfx_target(px, w, h);
					gfx_clip(rect(r.x, r.y + 1, r.w, r.h - 2));
					left = 16 + ix + it->indent * 10;
				}
			}
			int font = (uintptr_t)it->id == m->def && m->def && !it->sub ? F_BOLD : F_REG;
			text(rect(r.x + left, y, r.w - left - 8, ITEM_H), LEFT, font, 13, c, l);
			if (*a) text(rect(r.x, y, r.w - 16, ITEM_H), RIGHT, F_REG, 14, C_DIM, a);
			if (it->sub) { line(r.x + r.w - 15, mid - 4, r.x + r.w - 11, mid, 1.3f, c); line(r.x + r.w - 11, mid, r.x + r.w - 15, mid + 4, 1.3f, c); }
			y += ITEM_H;
		}
		gfx_clip(rect(0, 0, w, h));
		if (pop[p].full > r.h) { int th = imax(20, (r.h - 10) * r.h / pop[p].full); fill_round(rect(r.x + r.w - 5, r.y + 5 + (r.h - 10 - th) * pop[p].scroll / (pop[p].full - r.h), 3, th), 1, C_ALL, C_EDGE); }
	}
}
void menu_wheel(int delta) { // un menu plus haut que la fenetre defile
	if (!npop) return;
	Popup *p = &pop[npop - 1];
	p->scroll = iclamp(p->scroll - delta * ITEM_H * 2 / 120, 0, imax(0, p->full - p->r.h));
	touch();
}

// --- etat ----------------------------------------------------------------------------------------------------
static void open_popup(int level, Menu *m, int x, int y) {
	Win *t = win_of(surface);
	if (!t || level >= 8 || !m) return;
	msg_send(owner, 0x117, (WPARAM)m, 0, true); // WM_INITMENUPOPUP
	if (!(t = win_of(surface))) return;
	int w, h;
	size_popup(m, &w, &h);
	int full = h;
	h = imin(h, imax(ITEM_H + 10, t->ch - 2));
	x = iclamp(x, 1, imax(1, t->cw - w - 1));
	y = iclamp(y, 1, imax(1, t->ch - h - 1));
	pop[level] = (Popup){m, rect(x, y, w, h), -1, 0, full};
	npop = level + 1;
	touch();
}
void menu_close(void) {
	if (!npop) return;
	touch();
	npop = 0;
	bar_open = bar_hot = -1;
	tracking = false;
	msg_send(owner, 0x212, 0, 0, true); // WM_EXITMENULOOP
	post(owner, 0, 0, 0);          // reveille une boucle en attente
}
static void choose(MenuItem *it) {
	uint32_t id = it->id;
	bool ret = tracking && return_cmd;
	HWND o = owner;
	menu_close();
	chosen = id;
	if (!ret) post(o, 0x111, id & 0xffff, 0);
}
static void open_bar(Win *t, int i) {
	Menu *m = t->menu;
	Rect r;
	bar_item(m, i, &r);
	surface = owner = t->h;
	bar_open = i;
	tracking = false;
	if (!npop) msg_send(owner, 0x211, 0, 0, true), msg_send(owner, 0x116, (WPARAM)m, 0, true);
	if (!(t = win_of(surface))) return;
	if (m->it[i].sub) open_popup(0, m->it[i].sub, r.x, MENU_H);
}
static int item_at(const Popup *p, int y) {
	int top = p->r.y + 5 - p->scroll;
	for (int i = 0; i < p->m->n; i++) { int h = item_h(&p->m->it[i]); if (y >= top && y < top + h) return p->m->it[i].flags & 0x800 ? -1 : i; top += h; }
	return -1;
}
static int item_y(const Popup *p, int i) { int y = p->r.y + 5 - p->scroll; for (int k = 0; k < i; k++) y += item_h(&p->m->it[k]); return y; }
static void hover_item(int level, int i) {
	if (pop[level].hot == i && (npop > level + 1) == (i >= 0 && pop[level].m->it[i].sub != NULL)) return;
	pop[level].hot = i;
	npop = level + 1;
	MenuItem *it = i >= 0 ? &pop[level].m->it[i] : NULL;
	if (it) msg_send(owner, 0x11f, (it->id & 0xffff) | (WPARAM)it->flags << 16, (LPARAM)pop[level].m, true); // WM_MENUSELECT
	if (it && it->sub && !(it->flags & 3)) open_popup(level + 1, it->sub, pop[level].r.x + pop[level].r.w - 4, item_y(&pop[level], i) - 5);
	touch();
}
bool menu_mouse(Win *t, int x, int y, int what, int button) {
	Menu *bar = menu_height(t) ? t->menu : NULL;
	if (!npop) {
		if (!bar || capture_win) return false;
		int i = bar_at(bar, x, y);
		if (i != bar_hot || surface != t->h) { surface = t->h; bar_hot = i; t->dirty = true; }
		if (y >= MENU_H) return false;
		if (what == EV_DOWN && i >= 0 && !DISABLED(t) && !(bar->it[i].flags & 3)) {
			if (bar->it[i].sub) open_bar(t, i);
			else { owner = surface = t->h; choose(&bar->it[i]); }
		}
		return true;
	}
	if (t->h != surface) { if (what == EV_DOWN) menu_close(); return true; }
	for (int p = npop - 1; p >= 0; p--) {
		if (!inside(pop[p].r, x, y)) continue;
		int i = item_at(&pop[p], y);
		if (what == EV_MOVE || what == EV_DOWN) hover_item(p, i);
		else if (what == EV_UP && i >= 0) { MenuItem *it = &pop[p].m->it[i]; if (!it->sub && !(it->flags & 3)) choose(it); }
		return true;
	}
	if (bar && bar_open >= 0) {
		int i = bar_at(bar, x, y);
		if (i >= 0) {
			if (i != bar_open && (what == EV_MOVE || what == EV_DOWN)) { npop = 0; open_bar(t, i); touch(); }
			else if (what == EV_DOWN) menu_close();
			return true;
		}
	}
	if (what == EV_DOWN) menu_close();
	return true;
}
bool menu_key(int vk, uint32_t cp, int mods) {
	if (!npop) {
		Win *f = focus_win ? top_of(focus_win) : active_top;
		if (!f || !menu_height(f)) return false;
		for (int i = 0; i < f->menu->n; i++)
			if (f->menu->it[i].sub && mnemonic(f->menu->it[i].text ? f->menu->it[i].text : "") == (cp | 32)) { open_bar(f, i); return true; }
		return false;
	}
	Popup *p = &pop[npop - 1];
	int i = p->hot, n = p->m->n;
	if (vk == 27) { if (npop > 1) { npop--; touch(); } else menu_close(); return true; }
	if (vk == 0x26 || vk == 0x28) {
		for (int k = 0; k < n; k++) {
			i = i < 0 ? (vk == 0x28 ? 0 : n - 1) : (i + (vk == 0x28 ? 1 : n - 1)) % n;
			if (!(p->m->it[i].flags & 0x800)) break;
		}
		p->hot = i;
		if (i >= 0) { int y = item_y(p, i); if (y < p->r.y + 5) p->scroll -= p->r.y + 5 - y; else if (y + ITEM_H > p->r.y + p->r.h - 5) p->scroll += y + ITEM_H - (p->r.y + p->r.h - 5); }
		touch();
		return true;
	}
	Win *t = win_of(surface);
	if (vk == 0x25 || (vk == 0x27 && (i < 0 || !p->m->it[i].sub))) {
		if (vk == 0x25 && npop > 1) { npop--; touch(); }
		else if (t && bar_open >= 0 && t->menu) { int k = (bar_open + (vk == 0x25 ? t->menu->n - 1 : 1)) % t->menu->n; npop = 0; open_bar(t, k); touch(); }
		return true;
	}
	if ((vk == 13 || vk == 0x27) && i >= 0) {
		MenuItem *it = &p->m->it[i];
		if (it->sub) { hover_item(npop - 1, i); open_popup(npop, it->sub, p->r.x + p->r.w - 4, item_y(p, i) - 5); if (npop > 1) pop[npop - 1].hot = 0; }
		else if (!(it->flags & 3)) choose(it);
		return true;
	}
	if (cp > 32) for (int k = 0; k < n; k++) if (mnemonic(p->m->it[k].text ? p->m->it[k].text : "") == (cp | 32)) {
		p->hot = k;
		if (p->m->it[k].sub) hover_item(npop - 1, k); else if (!(p->m->it[k].flags & 3)) choose(&p->m->it[k]);
		touch();
		break;
	}
	return true;
}
uint32_t menu_track(Menu *m, Win *o, int x, int y, uint32_t flags) {
	menu_close();
	Win *t = top_of(o);
	if (!m || !t) return 0;
	owner = o->h; surface = t->h;
	tracking = true; return_cmd = flags & 0x100; chosen = 0;
	bar_open = -1;
	open_popup(0, m, x, y);
	while (npop && tracking && modal_step(true)) {}
	return return_cmd ? chosen : 1;
}

// --- API ----------------------------------------------------------------------------------------------------------
W(Menu *, CreateMenu, void) { return new_menu(false); }
W(Menu *, CreatePopupMenu, void) { return new_menu(true); }
W(BOOL, DestroyMenu, Menu *m) { if (npop) menu_close(); menu_destroy(m); return 1; }
static BOOL add(Menu *m, unsigned pos, unsigned flags, uintptr_t id, const void *s, bool wide) {
	if (!m) return 0;
	int at = -1;
	if (pos != ~0u) {
		Menu *pm = m;
		int i = -1;
		if (find_in(m, pos, flags & 0x400, &pm, &i, 0)) m = pm, at = i;
	}
	MenuItem *it = insert(m, at);
	if (!it) return 0;
	it->flags = flags & ~0x400u;
	it->id = id;
	if (flags & 0x10) it->sub = (Menu *)id;
	if (flags & 0x100) it->data = (uintptr_t)s;
	else if (!(flags & 0x804)) it->text = from_wide_arg(s, wide);
	return 1;
}
W(BOOL, AppendMenuA, Menu *m, unsigned f, uintptr_t id, const char *s) { return add(m, ~0u, f, id, s, false); }
W(BOOL, AppendMenuW, Menu *m, unsigned f, uintptr_t id, const wchar16 *s) { return add(m, ~0u, f, id, s, true); }
W(BOOL, InsertMenuA, Menu *m, unsigned pos, unsigned f, uintptr_t id, const char *s) { return add(m, pos, f, id, s, false); }
W(BOOL, InsertMenuW, Menu *m, unsigned pos, unsigned f, uintptr_t id, const wchar16 *s) { return add(m, pos, f, id, s, true); }
static BOOL modify(Menu *m, unsigned item, unsigned flags, uintptr_t id, const void *s, bool wide) {
	MenuItem *it = menu_find(m, item, flags & 0x400);
	if (!it) return 0;
	it->flags = flags & ~0x400u; it->id = id;
	it->sub = flags & 0x10 ? (Menu *)id : NULL;
	if (!(flags & 0x904)) { free(it->text); it->text = from_wide_arg(s, wide); }
	return 1;
}
W(BOOL, ModifyMenuA, Menu *m, unsigned i, unsigned f, uintptr_t id, const char *s) { return modify(m, i, f, id, s, false); }
W(BOOL, ModifyMenuW, Menu *m, unsigned i, unsigned f, uintptr_t id, const wchar16 *s) { return modify(m, i, f, id, s, true); }
static BOOL remove_item(Menu *m, unsigned item, unsigned flags, bool destroy) {
	Menu *pm;
	int i;
	if (!find_in(m, item, flags & 0x400, &pm, &i, 0)) return 0;
	menu_close();
	free(pm->it[i].text);
	if (destroy) menu_destroy(pm->it[i].sub);
	memmove(pm->it + i, pm->it + i + 1, (pm->n - i - 1) * sizeof *pm->it);
	pm->n--;
	return 1;
}
W(BOOL, RemoveMenu, Menu *m, unsigned i, unsigned f) { return remove_item(m, i, f, false); }
W(BOOL, DeleteMenu, Menu *m, unsigned i, unsigned f) { return remove_item(m, i, f, true); }
W(BOOL, SetMenu, HWND h, Menu *m) { Win *w = win_of(h); if (!w || IS_CHILD(w)) return 0; menu_close(); w->menu = m; invalidate(w, true); return 1; }
W(Menu *, GetMenu, HWND h) { Win *w = win_of(h); return w ? w->menu : NULL; }
W(Menu *, GetSystemMenu, HWND h, BOOL revert) { static Menu *sys; if (!sys) sys = new_menu(true); return revert ? NULL : sys; }
W(Menu *, GetSubMenu, Menu *m, int i) { return m && i >= 0 && i < m->n ? m->it[i].sub : NULL; }
W(int, GetMenuItemCount, Menu *m) { return m ? m->n : -1; }
W(unsigned, GetMenuItemID, Menu *m, int i) { return m && i >= 0 && i < m->n && !m->it[i].sub ? (unsigned)m->it[i].id : ~0u; }
W(unsigned, CheckMenuItem, Menu *m, unsigned i, unsigned f) { MenuItem *it = menu_find(m, i, f & 0x400); if (!it) return ~0u; unsigned old = it->flags & 8; it->flags = (it->flags & ~8u) | (f & 8); return old; }
W(BOOL, EnableMenuItem, Menu *m, unsigned i, unsigned f) { MenuItem *it = menu_find(m, i, f & 0x400); if (!it) return -1; int old = it->flags & 3; it->flags = (it->flags & ~3u) | (f & 3); Win *t = active_top; if (t) t->dirty = true; return old; }
W(BOOL, CheckMenuRadioItem, Menu *m, unsigned first, unsigned last, unsigned check, unsigned f) {
	for (unsigned i = first; i <= last && i - first < 1000; i++) { MenuItem *it = menu_find(m, i, f & 0x400); if (it) it->flags = (it->flags & ~8u) | (i == check ? 8 : 0); }
	return 1;
}
W(unsigned, GetMenuState, Menu *m, unsigned i, unsigned f) { MenuItem *it = menu_find(m, i, f & 0x400); return it ? it->flags | (it->sub ? (unsigned)it->sub->n << 8 : 0) : ~0u; }
W(int, GetMenuStringA, Menu *m, unsigned i, char *b, int n, unsigned f) { MenuItem *it = menu_find(m, i, f & 0x400); return it ? to_buffer(it->text ? it->text : "", b, n, false) : 0; }
W(int, GetMenuStringW, Menu *m, unsigned i, wchar16 *b, int n, unsigned f) { MenuItem *it = menu_find(m, i, f & 0x400); return it ? to_buffer(it->text ? it->text : "", b, n, true) : 0; }
W(BOOL, DrawMenuBar, HWND h) { Win *w = win_of(h); if (w) top_of(w)->dirty = true; return 1; }
W(BOOL, SetMenuDefaultItem, Menu *m, unsigned i, unsigned bypos) {
	if (!m) return 0;
	MenuItem *it = i == ~0u ? NULL : menu_find(m, i, bypos);
	m->def = it ? it->id : 0;
	return i == ~0u || it;
}
W(unsigned, GetMenuDefaultItem, Menu *m, unsigned bypos, unsigned flags) {
	for (int i = 0; m && m->def && i < m->n; i++) if (m->it[i].id == m->def) return bypos ? (unsigned)i : (unsigned)m->it[i].id;
	return ~0u;
}
W(BOOL, SetMenuInfo, Menu *m, const void *info) { return 1; }
W(BOOL, GetMenuInfo, Menu *m, void *info) { return 0; }
W(BOOL, SetMenuItemBitmaps, Menu *m, unsigned i, unsigned f, void *a, void *b) { return 1; }
W(int, GetMenuCheckMarkDimensions, void) { return 16 | 16 << 16; }
typedef struct { uint32_t size, mask, type, state, id; Menu *sub; void *checked, *unchecked; uintptr_t data; void *text; uint32_t cch; void *bitmap; } ItemInfo;
static void apply(MenuItem *it, const ItemInfo *i, bool wide) {
	if (i->mask & 0x110) it->flags = (it->flags & ~0x900u) | (i->type & 0x900);
	if (i->mask & 1) it->flags = (it->flags & ~0xbu) | (i->state & 0xb);
	if (i->mask & 2) it->id = i->id;
	if (i->mask & 4) { it->sub = i->sub; it->flags = i->sub ? it->flags | 0x10 : it->flags & ~0x10u; }
	if (i->mask & 0x20) it->data = i->data;
	if (i->mask & 0x80 && i->size >= offsetof(ItemInfo, bitmap) + sizeof i->bitmap) it->bitmap = i->bitmap;
	if ((i->mask & 0x40 || (i->mask & 0x10 && !(i->type & 0x904))) && i->text) { free(it->text); it->text = from_wide_arg(i->text, wide); }
}
static BOOL insert_info(Menu *m, unsigned item, BOOL bypos, const ItemInfo *i, bool wide) {
	if (!m) return 0;
	Menu *pm = m;
	int at = -1;
	find_in(m, item, bypos, &pm, &at, 0);
	MenuItem *it = insert(pm, at);
	if (!it) return 0;
	apply(it, i, wide);
	return 1;
}
W(BOOL, InsertMenuItemA, Menu *m, unsigned i, BOOL p, const ItemInfo *info) { return insert_info(m, i, p, info, false); }
W(BOOL, InsertMenuItemW, Menu *m, unsigned i, BOOL p, const ItemInfo *info) { return insert_info(m, i, p, info, true); }
W(BOOL, SetMenuItemInfoA, Menu *m, unsigned i, BOOL p, const ItemInfo *info) { MenuItem *it = menu_find(m, i, p); if (it) apply(it, info, false); return it != NULL; }
W(BOOL, SetMenuItemInfoW, Menu *m, unsigned i, BOOL p, const ItemInfo *info) { MenuItem *it = menu_find(m, i, p); if (it) apply(it, info, true); return it != NULL; }
static BOOL get_info(Menu *m, unsigned item, BOOL bypos, ItemInfo *i, bool wide) {
	MenuItem *it = menu_find(m, item, bypos);
	if (!it) return 0;
	if (i->mask & 0x110) i->type = it->flags & 0x900;
	if (i->mask & 1) i->state = it->flags & 0xb;
	if (i->mask & 2) i->id = it->id;
	if (i->mask & 4) i->sub = it->sub;
	if (i->mask & 0x20) i->data = it->data;
	if (i->mask & 0x50) {
		const char *s = it->text ? it->text : "";
		if (i->text && i->cch) i->cch = to_buffer(s, i->text, i->cch, wide);
		else i->cch = strlen(s);
	}
	return 1;
}
W(BOOL, GetMenuItemInfoA, Menu *m, unsigned i, BOOL p, ItemInfo *info) { return get_info(m, i, p, info, false); }
W(BOOL, GetMenuItemInfoW, Menu *m, unsigned i, BOOL p, ItemInfo *info) { return get_info(m, i, p, info, true); }
W(Menu *, LoadMenuA, const Module *mod, const char *name) { wchar16 *n = (uintptr_t)name >= 0x10000 ? u16dup(name) : NULL; Menu *m = menu_load(exe_module, n ? (const void *)n : name); free(n); return m; }
W(Menu *, LoadMenuW, const Module *mod, const wchar16 *name) { return menu_load(exe_module, name); }
W(Menu *, LoadMenuIndirectA, const uint8_t *d) { return from_template(d, 1 << 20); }
W(Menu *, LoadMenuIndirectW, const uint8_t *d) { return from_template(d, 1 << 20); }
W(BOOL, TrackPopupMenu, Menu *m, unsigned f, int x, int y, int r, HWND h, const void *rc) {
	Win *w = win_of(h);
	if (!w) return 0;
	Win *t = top_of(w);
	return menu_track(m, w, x - t->x, y - t->y, f);
}
W(BOOL, TrackPopupMenuEx, Menu *m, unsigned f, int x, int y, HWND h, const void *p) { return w_TrackPopupMenu(m, f, x, y, 0, h, NULL); }
W(BOOL, EndMenu, void) { menu_close(); return 1; }

// --- accelerateurs ----------------------------------------------------------------------------------------------------
typedef struct { uint8_t flags, pad; uint16_t key, cmd; } Accel;
typedef struct { int n; Accel a[]; } Table;
static Table *load_accel(const void *name) {
	uint32_t size;
	const uint8_t *d = res_find(exe_module, (void *)9, name, &size);
	if (!d) return NULL;
	Table *t = malloc(sizeof *t + size / 8 * sizeof(Accel));
	t->n = size / 8;
	for (int i = 0; i < t->n; i++) t->a[i] = (Accel){d[8 * i], 0, g16(d + 8 * i + 2), g16(d + 8 * i + 4)};
	return t;
}
W(Table *, LoadAcceleratorsA, const Module *mod, const char *name) { wchar16 *n = (uintptr_t)name >= 0x10000 ? u16dup(name) : NULL; Table *t = load_accel(n ? (const void *)n : name); free(n); return t; }
W(Table *, LoadAcceleratorsW, const Module *mod, const wchar16 *name) { return load_accel(name); }
W(Table *, CreateAcceleratorTableW, const Accel *a, int n) { if (n < 1 || n > 4096) return NULL; Table *t = malloc(sizeof *t + n * sizeof *a); t->n = n; memcpy(t->a, a, n * sizeof *a); return t; }
W(Table *, CreateAcceleratorTableA, const Accel *a, int n) { return w_CreateAcceleratorTableW(a, n); }
W(BOOL, DestroyAcceleratorTable, Table *t) { free(t); return 1; }
W(int, TranslateAcceleratorW, HWND h, const Table *t, const Msg *m) {
	if (!t || !m || (m->message != 0x100 && m->message != 0x104 && m->message != 0x102)) return 0;
	int mods = (key_state(0x10) ? 4 : 0) | (key_state(0x11) ? 8 : 0) | (key_state(0x12) ? 0x10 : 0);
	for (int i = 0; i < t->n; i++) {
		const Accel *a = &t->a[i];
		bool virt = a->flags & 1;
		if (a->key != m->wp || virt != (m->message != 0x102) || (virt && (a->flags & 0x1c) != mods)) continue;
		msg_send(h, 0x111, a->cmd | 1 << 16, 0, true);
		return 1;
	}
	return 0;
}
W(int, TranslateAcceleratorA, HWND h, const Table *t, const Msg *m) { return w_TranslateAcceleratorW(h, t, m); }
