// RichEdit : texte mis en forme (gras, souligne, barre, couleur, taille, liens), RTF simple, annuler et retablir.
// Une case par unite UTF-16, un paragraphe finit par un seul '\r' (comme RichEdit 2 et suivants).
#include "wnd.h"
#include <stddef.h>

enum { BOLD = 1, ITALIC = 2, UNDER = 4, STRIKE = 8, LINK = 16, MONO = 32 };
typedef struct { uint32_t color; uint16_t c, size; uint8_t flags; } Ch; // color 0 : celle du texte ; size en demi-points
typedef struct { Ch *t; int n; } Doc;
typedef struct { int start, len, y, h, base; } Line;
typedef struct { int at; char *url; } Url; // lien venu du RTF : position et adresse
typedef struct {
	Doc d;
	int cap, anchor, pos, sy, nline, total, want_x, limit;
	Line *line;
	Ch typing;                 // mise en forme de la prochaine frappe
	Doc undo[64], redo[64];
	int nundo, nredo, usel[64], rsel[64];
	uint32_t events, bg;
	bool dirty, autourl, modified, typing_run, ansi, has_bg;
	ScrollDrag drag;
} Rich;

static const uint16_t cp1252[32] = {0x20ac, 0x81, 0x201a, 0x192, 0x201e, 0x2026, 0x2020, 0x2021, 0x2c6, 0x2030, 0x160, 0x2039, 0x152, 0x8d, 0x17d, 0x8f, 0x90, 0x2018, 0x2019, 0x201c, 0x201d, 0x2022, 0x2013, 0x2014, 0x2dc, 0x2122, 0x161, 0x203a, 0x153, 0x9d, 0x17e, 0x178};
static const Ch plain = {0, 0, 18, 0}; // 9 points

static int px_of(const Ch *c) { return iclamp(c->size * 2 / 3, 7, 96); } // demi-points -> corps en pixels a 96 ppp
static int font_id(const Ch *c) { return c->flags & MONO ? F_MONO : c->flags & BOLD ? F_BOLD : F_REG; }
static bool same_fmt(const Ch *a, const Ch *b) { return a->flags == b->flags && a->color == b->color && a->size == b->size; }
static int run_u8(const Ch *t, int n, char *out) { // UTF-16 des cases vers UTF-8 ; out : 3 * n + 1 octets
	wchar16 *w = malloc((n + 1) * 2);
	for (int i = 0; i < n; i++) w[i] = t[i].c == '\t' ? ' ' : t[i].c;
	int k = u16_to_u8(w, n, out, 3 * n);
	out[k] = 0;
	free(w);
	return k;
}
static int run_w(const Ch *t, int n) {
	if (n <= 0) return 0;
	int w = 0;
	for (int i = 0; i < n;) {
		int j = i + 1;
		if (t[i].c == '\t') { w += 4 * text_w(font_id(t + i), px_of(t + i), " ") * 2; i = j; continue; }
		while (j < n && same_fmt(t + i, t + j) && t[j].c != '\t') j++;
		char *s = malloc(3 * (j - i) + 1);
		run_u8(t + i, j - i, s);
		w += text_w(font_id(t + i), px_of(t + i), s);
		free(s);
		i = j;
	}
	return w;
}
static void layout(Win *w, Rich *r) {
	if (!r->dirty) return;
	r->dirty = false;
	int cw, ch;
	win_client(w, &cw, &ch);
	bool wrap = w->style & 4 && !(w->style & 0x100000);
	int avail = imax(20, cw - 12 - (w->style & 0x200000 ? SCROLL_W : 0)), cap = 0, y = 4, i = 0;
	r->nline = 0;
	for (;;) {
		int j = i, space = -1, x = 0;
		for (; j < r->d.n && r->d.t[j].c != '\r' && r->d.t[j].c != '\n'; j++) {
			if (!wrap) continue;
			x += run_w(r->d.t + j, 1);
			if (x > avail && j > i && r->d.t[j].c != ' ') { if (space > i) j = space; break; }
			if (r->d.t[j].c == ' ') space = j + 1;
		}
		int size = 0;
		for (int k = i; k < j; k++) size = imax(size, px_of(r->d.t + k));
		if (!size) size = px_of(i < r->d.n ? r->d.t + i : &r->typing);
		if (r->nline == cap) r->line = realloc(r->line, (cap = cap * 2 + 64) * sizeof *r->line);
		int h = font_height(size) + 1;
		bool br = j < r->d.n && (r->d.t[j].c == '\r' || r->d.t[j].c == '\n');
		r->line[r->nline++] = (Line){i, j - i, y, h, (size * 100 + 50) / 100};
		y += h;
		if (br) j++;
		else if (j >= r->d.n) break;
		i = j;
	}
	r->total = y + 4;
}
static int line_at(const Rich *r, int pos) { int i = r->nline - 1; while (i > 0 && r->line[i].start > pos) i--; return i; }
static int x_of(const Rich *r, int pos) { const Line *l = &r->line[line_at(r, pos)]; return 6 + run_w(r->d.t + l->start, imin(pos - l->start, l->len)); }
static int pos_in_line(const Rich *r, int row, int x) {
	const Line *l = &r->line[row];
	int at = 6, k = 0;
	while (k < l->len) { int cw = run_w(r->d.t + l->start + k, 1); if (at + cw / 2 >= x) break; at += cw; k++; }
	return l->start + k;
}
static int hit(const Rich *r, int x, int y) {
	int row = 0;
	while (row < r->nline - 1 && y + r->sy >= r->line[row].y + r->line[row].h) row++;
	return pos_in_line(r, row, x);
}
static void page(Win *w, int *ch) { int cw; win_client(w, &cw, ch); }
static void clamp(Win *w, Rich *r) { int ch; page(w, &ch); r->sy = iclamp(r->sy, 0, imax(0, r->total - ch)); }
static void reveal(Win *w, Rich *r) {
	int ch;
	layout(w, r);
	page(w, &ch);
	const Line *l = &r->line[line_at(r, r->pos)];
	if (l->y - 4 < r->sy) r->sy = l->y - 4;
	if (l->y + l->h + 4 > r->sy + ch) r->sy = l->y + l->h + 4 - ch;
	clamp(w, r);
}
static LRESULT notify(Win *w, int code, void *n) {
	if (!w->parent) return 0;
	*(NmHdr *)n = (NmHdr){w->h, w->id, code};
	return msg_send(w->parent->h, 0x4e, w->id, (LPARAM)n, true);
}
static void changed(Win *w, Rich *r) {
	r->dirty = true;
	r->modified = true;
	if (r->autourl) { // les adresses ecrites deviennent des liens
		static const char *const heads[] = {"http://", "https://", "www.", "mailto:", "ftp://"};
		for (int i = 0; i < r->d.n; i++) r->d.t[i].flags &= ~LINK;
		for (int i = 0; i < r->d.n; i++) {
			if (i && r->d.t[i - 1].c > ' ' && !strchr("(<\"'", r->d.t[i - 1].c)) continue;
			for (int h = 0; h < 5; h++) {
				int k = 0;
				while (heads[h][k] && i + k < r->d.n && (r->d.t[i + k].c | 32) == (heads[h][k] | 32)) k++;
				if (heads[h][k]) continue;
				int j = i;
				while (j < r->d.n && r->d.t[j].c > ' ' && !strchr("<>\"", r->d.t[j].c)) j++;
				while (j > i && strchr(".,;:!?)", r->d.t[j - 1].c)) j--;
				for (; i < j; i++) r->d.t[i].flags |= LINK;
				break;
			}
		}
	}
	redraw(w);
	if (r->events & 1) notify_parent(w, 0x300); // ENM_CHANGE
}
// --- annuler --------------------------------------------------------------------------------------
static Doc copy_doc(const Doc *d) { Doc c = {malloc((d->n + 1) * sizeof(Ch)), d->n}; if (d->n) memcpy(c.t, d->t, d->n * sizeof(Ch)); return c; }
static void stack_clear(Doc *s, int *n) { while (*n) free(s[--*n].t); }
static void stack_push(Doc *s, int *sel, int *n, const Doc *d, int pos) {
	if (*n == 64) { free(s[0].t); memmove(s, s + 1, 63 * sizeof *s); memmove(sel, sel + 1, 63 * sizeof *sel); --*n; }
	s[*n] = copy_doc(d);
	sel[(*n)++] = pos;
}
static void snapshot(Rich *r) {
	if (r->d.n > 200000) { stack_clear(r->undo, &r->nundo); return; } // trop gros pour des copies entieres
	stack_push(r->undo, r->usel, &r->nundo, &r->d, r->pos);
	stack_clear(r->redo, &r->nredo);
}
static bool history(Win *w, Rich *r, bool redo) {
	Doc *from = redo ? r->redo : r->undo, *to = redo ? r->undo : r->redo;
	int *nf = redo ? &r->nredo : &r->nundo, *nt = redo ? &r->nundo : &r->nredo, *sf = redo ? r->rsel : r->usel, *st = redo ? r->usel : r->rsel;
	if (!*nf) return false;
	stack_push(to, st, nt, &r->d, r->pos);
	free(r->d.t);
	--*nf;
	r->d = from[*nf];
	r->cap = r->d.n + 1;
	r->pos = r->anchor = imin(sf[*nf], r->d.n);
	r->typing_run = false;
	changed(w, r);
	return true;
}
// --- contenu --------------------------------------------------------------------------------------
static void splice_ch(Rich *r, int a, int b, const Ch *s, int n) { // remplace [a, b) par s
	int total = r->d.n - (b - a) + n;
	if (total + 1 > r->cap) r->d.t = realloc(r->d.t, (r->cap = total * 2 + 256) * sizeof(Ch));
	memmove(r->d.t + a + n, r->d.t + b, (r->d.n - b) * sizeof(Ch));
	if (n) memcpy(r->d.t + a, s, n * sizeof(Ch));
	r->d.n = total;
}
static int plain_chars(const wchar16 *s, Ch fmt, Ch **out) { // "\r\n" et "\n" deviennent un seul '\r'
	int n = 0, len = s ? wlen(s) : 0;
	Ch *t = malloc((len + 1) * sizeof *t);
	for (int i = 0; i < len; i++) {
		uint16_t c = s[i];
		if (c == '\r' && s[i + 1] == '\n') continue;
		if (c == '\n') c = '\r';
		t[n] = fmt; t[n].flags &= ~LINK; t[n++].c = c;
	}
	*out = t;
	return n;
}
typedef struct { Ch *t; int n, cap; } Out;
static void put(Out *o, Ch fmt, uint16_t c) {
	if (o->n == o->cap) o->t = realloc(o->t, (o->cap = o->cap * 2 + 256) * sizeof *o->t);
	o->t[o->n] = fmt; o->t[o->n++].c = c;
}
// RTF : groupes avec leur etat, mots de commande, table des couleurs, champs HYPERLINK.
static void parse_rtf(const char *p, Ch base, Out *o) {
	typedef struct { Ch f; uint8_t skip, uc, colors, fonts, inst; } State;
	State st[64] = {{base, 0, 1, 0, 0, 0}};
	uint32_t color[256] = {0}, rgb = 0;
	bool mono_font[64] = {0};
	int depth = 0, ncolor = 0, font = 0, skip_chars = 0, link_group = -1;
	for (; *p; p++) {
		State *s = &st[depth];
		uint32_t c = (uint8_t)*p;
		if (c == '{') { if (depth < 63) st[depth + 1] = st[depth], depth++; continue; }
		if (c == '}') { if (link_group >= depth) link_group = -1; if (depth) depth--; continue; }
		if (c == '\r' || c == '\n') continue;
		if (c == '\\') {
			c = (uint8_t)*++p;
			if (!c) break;
			if (c == '\'' && p[1] && p[2]) { char h[3] = {p[1], p[2], 0}; c = strtoul(h, NULL, 16); p += 2; if (c >= 0x80 && c < 0xa0) c = cp1252[c - 0x80]; }
			else if (c == '*') { // destination inconnue : ignoree, sauf l'instruction d'un champ
				if (strncmp(p + 1, "\\fldinst", 8)) s->skip = 1;
				continue;
			} else if ((c | 32) >= 'a' && (c | 32) <= 'z') {
				char w[20];
				int k = 0;
				while ((*p | 32) >= 'a' && (*p | 32) <= 'z') { if (k < 19) w[k++] = *p; p++; }
				w[k] = 0;
				bool has = *p == '-' || (*p >= '0' && *p <= '9');
				long v = has ? strtol(p, (char **)&p, 10) : 0;
				if (*p != ' ') p--;
				if (!strcmp(w, "fonttbl")) s->fonts = 1;
				else if (!strcmp(w, "colortbl")) s->colors = 1;
				else if (!strcmp(w, "stylesheet") || !strcmp(w, "info") || !strcmp(w, "pict") || !strcmp(w, "object") || !strcmp(w, "header") || !strcmp(w, "footer")) s->skip = 1;
				else if (!strcmp(w, "fldinst")) s->inst = 1;
				else if (!strcmp(w, "fldrslt")) { if (link_group >= 0) s->f.flags |= LINK; }
				else if (!strcmp(w, "f")) { font = v; if (!s->fonts) s->f.flags = (s->f.flags & ~MONO) | (v >= 0 && v < 64 && mono_font[v] ? MONO : 0); }
				else if (!strcmp(w, "fmodern")) { if (font >= 0 && font < 64) mono_font[font] = true; }
				else if (!strcmp(w, "red")) rgb = (rgb & 0x00ffff) | (v & 255) << 16;
				else if (!strcmp(w, "green")) rgb = (rgb & 0xff00ff) | (v & 255) << 8;
				else if (!strcmp(w, "blue")) rgb = (rgb & 0xffff00) | (v & 255);
				else if (!strcmp(w, "cf")) s->f.color = v > 0 && v < ncolor ? color[v] : 0;
				else if (!strcmp(w, "fs")) s->f.size = iclamp(has ? v : 24, 10, 200);
				else if (!strcmp(w, "b")) s->f.flags = has && !v ? s->f.flags & ~BOLD : s->f.flags | BOLD;
				else if (!strcmp(w, "i")) s->f.flags = has && !v ? s->f.flags & ~ITALIC : s->f.flags | ITALIC;
				else if (!strcmp(w, "ul")) s->f.flags = has && !v ? s->f.flags & ~UNDER : s->f.flags | UNDER;
				else if (!strcmp(w, "ulnone")) s->f.flags &= ~UNDER;
				else if (!strcmp(w, "strike")) s->f.flags = has && !v ? s->f.flags & ~STRIKE : s->f.flags | STRIKE;
				else if (!strcmp(w, "plain")) s->f = base;
				else if (!strcmp(w, "uc")) s->uc = iclamp(v, 0, 8);
				else {
					static const struct { const char *w; uint16_t c; } named[] = {{"par", '\r'}, {"line", '\r'}, {"tab", '\t'}, {"bullet", 0x2022}, {"emdash", 0x2014}, {"endash", 0x2013}, {"lquote", 0x2018}, {"rquote", 0x2019}, {"ldblquote", 0x201c}, {"rdblquote", 0x201d}};
					c = 0;
					if (!strcmp(w, "u")) { c = (uint16_t)v; skip_chars = s->uc; }
					else for (unsigned i = 0; i < sizeof named / sizeof *named; i++) if (!strcmp(w, named[i].w)) c = named[i].c;
					if (c && !s->skip && !s->colors && !s->fonts) put(o, s->f, c);
				}
				continue;
			} else if (c == '~') c = 0xa0;
		}
		if (skip_chars) { skip_chars--; continue; }
		if (s->colors) { if (c == ';' && ncolor < 256) color[ncolor] = ncolor ? 0xff000000 | rgb : 0, ncolor++, rgb = 0; continue; }
		if (s->inst) { if (c == 'H' && !strncmp(p, "HYPERLINK", 9)) link_group = depth - 2; continue; }
		if (!s->skip && !s->fonts) put(o, s->f, c);
	}
	if (o->n && o->t[o->n - 1].c == '\r') o->n--; // le \par final ne fait pas de ligne vide
}
typedef struct { char *s; size_t n, cap; } Str;
static void add(Str *o, const char *s, size_t n) {
	if (o->n + n + 1 > o->cap) o->s = realloc(o->s, o->cap = (o->n + n) * 2 + 256);
	memcpy(o->s + o->n, s, n);
	o->s[o->n += n] = 0;
}
static void adds(Str *o, const char *s) { add(o, s, strlen(s)); }
static Str write_rtf(const Ch *t, int n) {
	uint32_t color[64];
	int nc = 0;
	Str o = {0};
	for (int i = 0; i < n; i++) { if (!t[i].color) continue; int k = 0; while (k < nc && color[k] != t[i].color) k++; if (k == nc && nc < 64) color[nc++] = t[i].color; }
	adds(&o, "{\\rtf1\\ansi\\deff0{\\fonttbl{\\f0 Segoe UI;}{\\f1\\fmodern Consolas;}}");
	char b[128];
	if (nc) {
		adds(&o, "{\\colortbl ;");
		for (int k = 0; k < nc; k++) { snprintf(b, sizeof b, "\\red%u\\green%u\\blue%u;", color[k] >> 16 & 255, color[k] >> 8 & 255, color[k] & 255); adds(&o, b); }
		adds(&o, "}");
	}
	Ch cur = {0, 0, 0, 0};
	for (int i = 0; i < n; i++) {
		if (!i || !same_fmt(&cur, t + i)) {
			cur = t[i];
			int k = 0;
			while (k < nc && color[k] != cur.color) k++;
			snprintf(b, sizeof b, "\\plain\\f%d\\fs%d%s%s%s%s\\cf%d ", !!(cur.flags & MONO), cur.size, cur.flags & BOLD ? "\\b" : "", cur.flags & ITALIC ? "\\i" : "", cur.flags & UNDER ? "\\ul" : "", cur.flags & STRIKE ? "\\strike" : "", cur.color && k < nc ? k + 1 : 0);
			adds(&o, b);
		}
		uint16_t c = t[i].c;
		if (c == '\r') adds(&o, "\\par\r\n");
		else if (c == '\t') adds(&o, "\\tab ");
		else if (c == '\\' || c == '{' || c == '}') { b[0] = '\\'; b[1] = c; add(&o, b, 2); }
		else if (c < 128) { b[0] = c; add(&o, b, 1); }
		else { snprintf(b, sizeof b, "\\u%d?", (int16_t)c); adds(&o, b); }
	}
	adds(&o, "}");
	return o;
}
// Texte simple d'un morceau, avec "\r\n" (WM_GETTEXT, presse-papiers, EM_STREAMOUT en texte).
static wchar16 *wide_of(const Ch *t, int n, bool crlf, int *len) {
	wchar16 *w = malloc((2 * n + 1) * 2);
	int k = 0;
	for (int i = 0; i < n; i++) { w[k++] = t[i].c; if (t[i].c == '\r' && crlf) w[k++] = '\n'; }
	w[k] = 0;
	if (len) *len = k;
	return w;
}
static char *utf8_of(const Ch *t, int n) { int len; wchar16 *w = wide_of(t, n, true, &len); char *s = malloc(3 * len + 1); s[u16_to_u8(w, len, s, 3 * len)] = 0; free(w); return s; }
static void load(Win *w, Rich *r, const char *data, bool rtf, bool selection) {
	int a = selection ? imin(r->pos, r->anchor) : 0, b = selection ? imax(r->pos, r->anchor) : r->d.n;
	Out o = {0};
	if (rtf && !strncmp(data, "{\\rtf", 5)) parse_rtf(data, plain, &o);
	else {
		wchar16 *u = u16dup(data);
		free(o.t);
		o.n = plain_chars(u, r->typing, &o.t);
		free(u);
	}
	if (selection) snapshot(r); else stack_clear(r->undo, &r->nundo), stack_clear(r->redo, &r->nredo);
	splice_ch(r, a, b, o.t, o.n);
	free(o.t);
	r->pos = r->anchor = selection ? a + o.n : 0;
	if (!selection) { r->sy = 0; if (r->d.n) r->typing = r->d.t[0], r->typing.flags &= ~LINK; } // la frappe au debut prend ce format
	r->typing_run = false;
	changed(w, r);
	if (!selection) r->modified = false;
}
// richedit.h aligne ses structures sur 4 octets, et LONG fait 32 bits
typedef struct __attribute__((packed, aligned(4))) { uintptr_t cookie; DWORD error; DWORD (WINAPI *call)(uintptr_t, uint8_t *, int, int *); } EditStream;
static LRESULT stream_in(Win *w, Rich *r, unsigned f, EditStream *es) {
	Str in = {0};
	uint8_t b[4096];
	for (int got = 0; in.n < 1 << 22;) {
		got = 0;
		if ((es->error = es->call(es->cookie, b, sizeof b, &got)) || got <= 0 || got > (int)sizeof b) break;
		add(&in, (char *)b, got);
	}
	HWND h = w->h;
	if (!(w = win_of(h))) { free(in.s); return 0; }
	if (f & 0x10) { // SF_UNICODE
		add(&in, "\0\0", 2);
		char *s = u8dup((const wchar16 *)in.s);
		load(w, r, s, false, f & 0x8000);
		free(s);
	} else load(w, r, in.s ? in.s : "", f & 2, f & 0x8000);
	LRESULT n = in.n;
	free(in.s);
	return n;
}
static LRESULT stream_out(Rich *r, unsigned f, EditStream *es) {
	int a = f & 0x8000 ? imin(r->pos, r->anchor) : 0, b = f & 0x8000 ? imax(r->pos, r->anchor) : r->d.n;
	Str o = {0};
	if (f & 2) o = write_rtf(r->d.t + a, b - a);
	else if (f & 0x10) { int len; wchar16 *u = wide_of(r->d.t + a, b - a, true, &len); add(&o, (char *)u, 2 * len); free(u); }
	else { char *s = utf8_of(r->d.t + a, b - a); adds(&o, s); free(s); }
	size_t at = 0;
	int got = 1;
	while (at < o.n && got > 0 && !(es->error = es->call(es->cookie, (uint8_t *)o.s + at, imin(o.n - at, 4096), &got))) at += imax(got, 0);
	free(o.s);
	return at;
}
// --- dessin ---------------------------------------------------------------------------------------
static void paint(Win *w, Rich *r) {
	Paint p;
	layout(w, r);
	clamp(w, r);
	if (!paint_start(w, &p)) return;
	uint32_t bg = r->has_bg ? r->bg : w->style & 0x800 ? C_FACE : C_FIELD;
	bool focused = focus_win == w, sb = w->style & 0x200000;
	Rect in = p.r;
	fill(in, bg);
	edge(w, &p, focused && !(w->style & 0x800) ? C_ACCENT : C_EDGE);
	int a = imin(r->pos, r->anchor), b = imax(r->pos, r->anchor);
	Rect old = gfx_clip(rect(in.x + 1, in.y + 1, in.w - 2 - (sb ? SCROLL_W : 0), in.h - 2));
	for (int i = 0; i < r->nline; i++) {
		const Line *l = &r->line[i];
		int y = in.y + l->y - r->sy;
		if (y + l->h < in.y || y > in.y + in.h) continue;
		if (b > a && b > l->start && a <= l->start + l->len && (focused || !(w->style & 0x100) || w->style & 0x800)) {
			int from = imax(a, l->start), to = imin(b, l->start + l->len);
			fill(rect(in.x + 6 + run_w(r->d.t + l->start, from - l->start), y, run_w(r->d.t + from, to - from) + (b > l->start + l->len ? 4 : 0), l->h), C_SELECT);
		}
		int x = in.x + 6;
		for (int k = l->start; k < l->start + l->len;) {
			const Ch *c = r->d.t + k;
			int j = k + 1;
			if (c->c != '\t') while (j < l->start + l->len && same_fmt(c, r->d.t + j) && r->d.t[j].c != '\t') j++;
			int width = run_w(c, j - k), size = px_of(c);
			uint32_t fg = c->flags & LINK ? 0xff0b57d0 : c->color ? c->color : C_TEXT; // un lien reste reconnaissable
			if (c->c != '\t') {
				char *s = malloc(3 * (j - k) + 1);
				run_u8(c, j - k, s);
				(c->flags & ITALIC ? text_italic : text_at)(font_id(c), size, x, y + l->base, fg, s);
				free(s);
			}
			if (c->flags & (UNDER | LINK)) fill(rect(x, y + l->base + 2, width, 1), fg);
			if (c->flags & STRIKE) fill(rect(x, y + l->base - size / 3, width, 1), fg);
			x += width;
			k = j;
		}
		if (focused && !(w->style & 0x800) && line_at(r, r->pos) == i && a == b) fill(rect(in.x + x_of(r, r->pos), y + 1, 1, l->h - 2), C_TEXT);
	}
	gfx_unclip(old);
	if (sb && r->total > in.h) sbar_paint(rect(in.x + in.w - SCROLL_W - 1, in.y + 1, SCROLL_W, in.h - 2), true, r->sy, in.h, r->total, r->drag.on);
}
// --- saisie ---------------------------------------------------------------------------------------
static void select_range(Win *w, Rich *r, int a, int b) {
	int old_a = imin(r->pos, r->anchor), old_b = imax(r->pos, r->anchor);
	r->anchor = iclamp(a, 0, r->d.n);
	r->pos = iclamp(b, 0, r->d.n);
	r->typing_run = false;
	const Ch *c = imin(r->pos, r->anchor) > 0 ? r->d.t + imin(r->pos, r->anchor) - 1 : r->d.n ? r->d.t : NULL;
	if (c) r->typing = *c, r->typing.flags &= ~LINK;
	redraw(w);
	if (r->events & 0x80000 && (imin(r->pos, r->anchor) != old_a || imax(r->pos, r->anchor) != old_b)) { // ENM_SELCHANGE
		struct __attribute__((packed, aligned(4))) { NmHdr hdr; int a, b; uint16_t type; } n = {{0}, imin(r->pos, r->anchor), imax(r->pos, r->anchor), 1};
		notify(w, 0x702, &n);
	}
}
static void move(Win *w, Rich *r, int pos, bool extend) {
	select_range(w, r, extend ? r->anchor : pos, pos);
	if ((w = win_of(w->h))) reveal(w, r);
}
static void replace(Win *w, Rich *r, const Ch *s, int n, bool undo, bool typing) {
	int a = imin(r->pos, r->anchor), b = imax(r->pos, r->anchor);
	if (a == b && !n) return;
	if (!undo) stack_clear(r->undo, &r->nundo), stack_clear(r->redo, &r->nredo);
	else if (!typing || !r->typing_run || a != b) snapshot(r); // une suite de frappes s'annule d'un coup
	splice_ch(r, a, b, s, n);
	r->pos = r->anchor = a + n;
	r->typing_run = typing;
	changed(w, r);
	if ((w = win_of(w->h))) reveal(w, r);
}
static void type_text(Win *w, Rich *r, const wchar16 *s) {
	Ch *t;
	int n = plain_chars(s, r->typing, &t);
	if (r->limit && r->d.n - abs(r->pos - r->anchor) + n > r->limit) n = imax(0, r->limit - r->d.n + abs(r->pos - r->anchor));
	replace(w, r, t, n, true, n == 1 && t[0].c != '\r' && t[0].c != ' ');
	free(t);
}
static void copy(Rich *r) {
	int a = imin(r->pos, r->anchor), b = imax(r->pos, r->anchor);
	if (b > a) { char *s = utf8_of(r->d.t + a, b - a); ecran_copy(s); free(s); }
}
static void paste(Win *w, Rich *r) {
	char *s = ecran_paste();
	if (!s) return;
	wchar16 *u = u16dup(s);
	r->typing_run = false;
	type_text(w, r, u);
	free(u); free(s);
}
static int word_edge(const Rich *r, int i, int dir) {
	while (i + (dir < 0 ? -1 : 0) >= 0 && i < r->d.n + (dir < 0 ? 1 : 0)) {
		int k = dir < 0 ? i - 1 : i;
		if (k < 0 || k >= r->d.n || r->d.t[k].c <= ' ' || strchr(".,;:()<>\"", r->d.t[k].c)) break;
		i += dir;
	}
	return i;
}
static bool link_click(Win *w, Rich *r, unsigned msg, WPARAM wp, LPARAM lp, int at) {
	if (!(r->events & 0x04000000) || at >= r->d.n || !(r->d.t[at].flags & LINK)) return false;
	int a = at, b = at;
	while (a > 0 && r->d.t[a - 1].flags & LINK) a--;
	while (b < r->d.n && r->d.t[b].flags & LINK) b++;
	struct __attribute__((packed, aligned(4))) { NmHdr hdr; unsigned msg; WPARAM wp; LPARAM lp; int a, b; } n = {{0}, msg, wp, lp, a, b};
	notify(w, 0x70b, &n); // EN_LINK
	return true;
}
// --- format ---------------------------------------------------------------------------------------
typedef struct { uint32_t size, mask, effects; int height, offset; uint32_t color; uint8_t charset, pitch; wchar16 face[32]; } CharFormat;
static void apply(Ch *c, const CharFormat *f) {
	static const struct { uint32_t mask; uint8_t flag; } bits[] = {{1, BOLD}, {2, ITALIC}, {4, UNDER}, {8, STRIKE}, {0x20, LINK}};
	for (int i = 0; i < 5; i++) if (f->mask & bits[i].mask) c->flags = f->effects & bits[i].mask ? c->flags | bits[i].flag : c->flags & ~bits[i].flag;
	if (f->mask & 0x40000000) c->color = f->effects & 0x40000000 ? 0 : 0xff000000 | (colorref(f->color) & 0xffffff);
	if (f->mask & 0x80000000) c->size = iclamp(f->height / 10, 10, 200);
}
static bool ansi_face(const CharFormat *f) { return f->size < sizeof(CharFormat); } // CHARFORMATA : 60 octets
static void get_format(const Rich *r, CharFormat *f, int a, int b) {
	Ch c = a < b && a < r->d.n ? r->d.t[a] : r->typing;
	uint32_t mask = 0xf800003f;
	for (int i = a + 1; i < b && i < r->d.n; i++) {
		const Ch *o = r->d.t + i;
		if ((o->flags ^ c.flags) & BOLD) mask &= ~1u;
		if ((o->flags ^ c.flags) & ITALIC) mask &= ~2u;
		if ((o->flags ^ c.flags) & UNDER) mask &= ~4u;
		if ((o->flags ^ c.flags) & STRIKE) mask &= ~8u;
		if (o->color != c.color) mask &= ~0x40000000u;
		if (o->size != c.size) mask &= ~0x80000000u;
	}
	f->mask = mask;
	f->effects = (c.flags & BOLD ? 1 : 0) | (c.flags & ITALIC ? 2 : 0) | (c.flags & UNDER ? 4 : 0) | (c.flags & STRIKE ? 8 : 0) | (c.flags & LINK ? 0x20 : 0) | (c.color ? 0 : 0x40000000);
	f->height = c.size * 10; f->offset = 0;
	f->color = colorref(c.color ? c.color : C_TEXT) & 0xffffff;
	f->charset = 1; f->pitch = c.flags & MONO ? 0x31 : 0x22;
	const char *face = c.flags & MONO ? "Consolas" : "Segoe UI";
	to_buffer(face, f->face, 32, !ansi_face(f));
}

static LRESULT WINAPI rich_proc(HWND h, unsigned m, WPARAM wp, LPARAM lp) {
	Win *w = win_of(h);
	if (!w) return 0;
	Rich *r = w->ctl;
	if (!r) {
		r = w->ctl = calloc(1, sizeof *r);
		r->typing = plain;
		r->dirty = true;
		r->want_x = -1;
		size_t n = strlen(w->cls->name);
		r->ansi = w->cls->name[n - 1] == 'A' || !strcasecmp(w->cls->name, "RichEdit");
		if (w->text && *w->text) load(w, r, w->text, true, false);
	}
	bool ro = w->style & 0x800, multi = w->style & 4;
	int x = (int16_t)lp, y = (int16_t)(lp >> 16), shift = key_state(0x10), ctrl = key_state(0x11), ch;
	page(w, &ch);
	int cw, chh;
	win_client(w, &cw, &chh);
	Rect bar = rect(cw - SCROLL_W - 1, 1, SCROLL_W, ch - 2);
	int a = imin(r->pos, r->anchor), b = imax(r->pos, r->anchor);
	switch (m) {
	case 0x0f: paint(w, r); return 0;
	case 0x14: return 1;
	case 0x05: r->dirty = true; redraw(w); return 0;
	case 0x87: return 0x81 | 0x08 | (multi && w->style & 0x1000 ? 0x04 : 0);
	case 7: case 8: redraw(w); notify_parent(w, m == 7 ? 0x100 : 0x200); return 0;
	case 0x0a: redraw(w); return 0;
	case 0x20: {
		Point pt;
		extern WINAPI BOOL w_GetCursorPos(Point *);
		extern WINAPI BOOL w_ScreenToClient(HWND, Point *);
		w_GetCursorPos(&pt); w_ScreenToClient(h, &pt);
		layout(w, r);
		int at = hit(r, pt.x, pt.y);
		set_cursor_for((void *)(uintptr_t)(at < r->d.n && r->d.t[at].flags & LINK ? 32649 : pt.x >= cw - SCROLL_W && w->style & 0x200000 ? 32512 : 32513));
		return 1;
	}
	case 0x0c: {
		char *s = u8dup((const wchar16 *)lp);
		load(w, r, s ? s : "", true, false);
		free(s);
		return 1;
	}
	case 0x0d: {
		if (!wp) return 0;
		int len;
		wchar16 *u = wide_of(r->d.t, r->d.n, true, &len), *out = (wchar16 *)lp;
		len = imin(len, wp - 1);
		memcpy(out, u, len * 2);
		out[len] = 0;
		free(u);
		return len;
	}
	case 0x0e: { int n = r->d.n; for (int i = 0; i < r->d.n; i++) n += r->d.t[i].c == '\r'; return n; }
	case 0x45f: { int n = r->d.n; if (*(const uint32_t *)wp & 1) for (int i = 0; i < r->d.n; i++) n += r->d.t[i].c == '\r'; return n; } // EM_GETTEXTLENGTHEX
	case 0x449: return lp ? stream_in(w, r, wp, (EditStream *)lp) : 0;
	case 0x44a: return lp ? stream_out(r, wp, (EditStream *)lp) : 0;
	case 0x461: { // EM_SETTEXTEX
		const struct { uint32_t flags; unsigned cp; } *s = (const void *)wp;
		if (!lp) return 0;
		char *t = s && s->cp == 1200 ? u8dup((const wchar16 *)lp) : !strncmp((const char *)lp, "{\\rtf", 5) || (s && s->cp == 65001) ? strdup((const char *)lp) : NULL;
		if (!t) { wchar16 *u = u16dup((const char *)lp); t = u8dup(u); free(u); }
		load(w, r, t, true, s && s->flags & 2);
		free(t);
		return 1;
	}
	case 0x45e: { // EM_GETTEXTEX
		const struct { DWORD cb; uint32_t flags; unsigned cp; } *s = (const void *)wp;
		int from = s->flags & 2 ? a : 0, n = (s->flags & 2 ? b : r->d.n) - from, len;
		wchar16 *u = wide_of(r->d.t + from, n, s->flags & 1, &len);
		if (s->cp == 1200) { len = imin(len, imax(0, (int)s->cb / 2 - 1)); memcpy((void *)lp, u, len * 2); ((wchar16 *)lp)[len] = 0; }
		else { char *t = u8dup(u); len = to_buffer(t, (void *)lp, s->cb, false); free(t); }
		free(u);
		return len;
	}
	case 0x44b: case 0x43e: { // EM_GETTEXTRANGE, EM_GETSELTEXT
		struct { int a, b; void *text; } *g = (void *)lp;
		int from = m == 0x44b ? iclamp(g->a, 0, r->d.n) : a, to = m == 0x44b ? (g->b < 0 ? r->d.n : iclamp(g->b, from, r->d.n)) : b;
		void *out = m == 0x44b ? g->text : (void *)lp;
		int len;
		wchar16 *u = wide_of(r->d.t + from, to - from, false, &len);
		if (!r->ansi) memcpy(out, u, len * 2 + 2);
		else { char *t = u8dup(u); len = to_buffer(t, out, 3 * len + 1, false); free(t); }
		free(u);
		return len;
	}
	case 0xb0: if (wp) *(DWORD *)wp = a; if (lp) *(DWORD *)lp = b; return a < 65536 && b < 65536 ? (int)(a | (uint32_t)b << 16) : -1;
	case 0xb1: select_range(w, r, (int)wp < 0 ? r->pos : (int)wp, (int)wp < 0 ? r->pos : (int)lp < 0 ? r->d.n : (int)lp); return 1;
	case 0x434: ((int *)lp)[0] = a; ((int *)lp)[1] = b; return 0;
	case 0x437: { const int *c = (const int *)lp; select_range(w, r, c[0], c[1] < 0 ? r->d.n : c[1]); return imax(r->pos, r->anchor); }
	case 0xc2: { // EM_REPLACESEL
		Ch *t;
		int n = plain_chars((const wchar16 *)lp, r->typing, &t);
		r->typing_run = false;
		replace(w, r, t, n, wp, false);
		free(t);
		return n;
	}
	case 0x444: { // EM_SETCHARFORMAT : la selection, tout, ou la prochaine frappe
		const CharFormat *f = (const CharFormat *)lp;
		int from = wp & 4 ? 0 : a, to = wp & 4 ? r->d.n : wp & 1 ? b : a;
		if (to > from) { snapshot(r); for (int i = from; i < to; i++) apply(&r->d.t[i], f); r->typing_run = false; }
		if (!(wp & 1) || a == b || wp & 4) apply(&r->typing, f);
		r->dirty = true;
		redraw(w);
		return 1;
	}
	case 0x43a: get_format(r, (CharFormat *)lp, wp & 1 ? a : 0, wp & 1 ? b : r->d.n); return ((CharFormat *)lp)->mask;
	case 0x447: return 1; // EM_SETPARAFORMAT : pas de retraits ni d'alignement
	case 0x443: { uint32_t old = r->bg; r->has_bg = !wp; if (!wp) r->bg = colorref(lp) | 0xff000000; redraw(w); return old; }
	case 0x445: { uint32_t old = r->events; r->events = lp; return old; }
	case 0x43b: return r->events;
	case 0x45b: r->autourl = wp != 0; if (r->autourl) { bool mod = r->modified; changed(w, r); r->modified = mod; } return 0;
	case 0x45c: return r->autourl;
	case 0xc7: return history(w, r, false);
	case 0x454: return history(w, r, true);
	case 0xc6: return r->nundo > 0;
	case 0x455: return r->nredo > 0;
	case 0xcd: stack_clear(r->undo, &r->nundo); stack_clear(r->redo, &r->nredo); return 0;
	case 0xc5: r->limit = wp; return 0;
	case 0x435: r->limit = lp; return 0;
	case 0xd5: return r->limit ? r->limit : 0x7fffffff;
	case 0xcf: w->style = wp ? w->style | 0x800 : w->style & ~0x800u; redraw(w); return 1;
	case 0xb8: return r->modified;
	case 0xb9: r->modified = wp != 0; return 0;
	case 0xba: layout(w, r); return r->nline;
	case 0xbb: layout(w, r); { int i = (int)wp < 0 ? line_at(r, r->pos) : (int)wp; return i < r->nline ? r->line[i].start : -1; }
	case 0xc9: layout(w, r); return line_at(r, (int)wp < 0 ? a : (int)wp);
	case 0x436: layout(w, r); return line_at(r, (int)lp < 0 ? a : (int)lp);
	case 0xc1: layout(w, r); return r->line[line_at(r, (int)wp < 0 ? r->pos : (int)wp)].len;
	case 0xce: { layout(w, r); int i = 0; while (i < r->nline - 1 && r->line[i].y + r->line[i].h <= r->sy + 4) i++; return i; }
	case 0xb6: layout(w, r); r->sy += (int)lp * 17; clamp(w, r); redraw(w); return 1;
	case 0xb7: reveal(w, r); redraw(w); return 1;
	case 0xb5: case 0x115: {
		layout(w, r);
		int code = wp & 0xffff;
		r->sy = code == 0 ? r->sy - 17 : code == 1 ? r->sy + 17 : code == 2 ? r->sy - ch : code == 3 ? r->sy + ch : code == 4 || code == 5 ? (int)(wp >> 16) : code == 6 ? 0 : code == 7 ? r->total : r->sy;
		clamp(w, r);
		redraw(w);
		return 0;
	}
	case 0x20a: layout(w, r); r->sy -= (int16_t)(wp >> 16) * 51 / 120; clamp(w, r); redraw(w); return 0;
	case 0x300: copy(r); if (!ro) replace(w, r, NULL, 0, true, false); return 0;
	case 0x301: copy(r); return 0;
	case 0x302: if (!ro) paste(w, r); return 0;
	case 0x303: if (!ro) replace(w, r, NULL, 0, true, false); return 0;
	case 0x201: {
		w_SetFocus(h);
		if (!(w = win_of(h))) return 0;
		layout(w, r);
		w_SetCapture(h);
		if (w->style & 0x200000 && x >= cw - SCROLL_W && r->total > ch) {
			if (!sbar_down(bar, true, &r->sy, ch, r->total, (Point){x, y}, &r->drag)) w_ReleaseCapture();
			redraw(w);
			return 0;
		}
		if (link_click(w, r, m, wp, lp, hit(r, x, y))) return 0;
		move(w, r, hit(r, x, y), shift);
		return 0;
	}
	case 0x200:
		if (capture_win != w) return 0;
		if (r->drag.on) { sbar_move(bar, true, &r->sy, ch, r->total, (Point){x, y}, &r->drag); redraw(w); }
		else move(w, r, hit(r, x, y), true);
		return 0;
	case 0x202: if (capture_win == w) w_ReleaseCapture(); if ((w = win_of(h))) { r->drag.on = false; redraw(w); layout(w, r); link_click(w, r, m, wp, lp, hit(r, x, y)); } return 0;
	case 0x203: { layout(w, r); int at = hit(r, x, y); if (!link_click(w, r, m, wp, lp, at)) select_range(w, r, word_edge(r, at, -1), word_edge(r, at, 1)); return 0; }
	case 0x100: {
		layout(w, r);
		int vk = wp, row = line_at(r, r->pos);
		if (vk != 0x26 && vk != 0x28 && vk != 0x21 && vk != 0x22) r->want_x = -1;
		if (vk == 0x25) move(w, r, !shift && a != b ? a : ctrl ? word_edge(r, imax(0, r->pos - 1), -1) : r->pos - 1, shift);
		else if (vk == 0x27) move(w, r, !shift && a != b ? b : ctrl ? word_edge(r, imin(r->d.n, r->pos + 1), 1) : r->pos + 1, shift);
		else if (vk == 0x24) move(w, r, ctrl ? 0 : r->line[row].start, shift);
		else if (vk == 0x23) move(w, r, ctrl ? r->d.n : r->line[row].start + r->line[row].len, shift);
		else if (vk == 0x26 || vk == 0x28 || vk == 0x21 || vk == 0x22) {
			int step = vk == 0x26 ? -1 : vk == 0x28 ? 1 : (vk == 0x21 ? -1 : 1) * imax(1, ch / 17 - 1);
			if (r->want_x < 0) r->want_x = x_of(r, r->pos);
			move(w, r, pos_in_line(r, iclamp(row + step, 0, r->nline - 1), r->want_x), shift);
		} else if (vk == 0x2e && !ro) { if (a == b && b < r->d.n) r->anchor = b + 1; r->typing_run = false; replace(w, r, NULL, 0, true, false); }
		else if (ctrl && vk == 'A') select_range(w, r, 0, r->d.n);
		else if (ctrl && vk == 'C') copy(r);
		else if (ctrl && vk == 'X' && !ro) { copy(r); replace(w, r, NULL, 0, true, false); }
		else if (ctrl && vk == 'V' && !ro) paste(w, r);
		else if (ctrl && vk == 'Z' && !ro) history(w, r, false);
		else if (ctrl && vk == 'Y' && !ro) history(w, r, true);
		else if (ctrl && (vk == 'B' || vk == 'I' || vk == 'U') && !ro) {
			uint8_t bit = vk == 'B' ? BOLD : vk == 'I' ? ITALIC : UNDER;
			bool on = !((a < b ? r->d.t[a].flags : r->typing.flags) & bit);
			if (a < b) { snapshot(r); for (int i = a; i < b; i++) r->d.t[i].flags = on ? r->d.t[i].flags | bit : r->d.t[i].flags & ~bit; r->typing_run = false; changed(w, r); }
			r->typing.flags = on ? r->typing.flags | bit : r->typing.flags & ~bit;
		}
		return 0;
	}
	case 0x102: {
		wchar16 s[2] = {wp, 0};
		if (ro || (wp < 32 && wp != 13 && wp != 9 && wp != 8) || wp == 127) return 0;
		if (wp == 13 && !multi) return 0;
		if (wp == 8) { if (a == b && a > 0) r->anchor = a - 1, r->pos = a; r->typing_run = false; replace(w, r, NULL, 0, true, false); return 0; }
		type_text(w, r, s);
		return 0;
	}
	case 0x30: case 0x31: return 0;
	case 0x43c: return 0; // EM_GETOLEINTERFACE : aucune
	case 0x82: stack_clear(r->undo, &r->nundo); stack_clear(r->redo, &r->nredo); free(r->d.t); free(r->line); free(r); w->ctl = NULL; break;
	}
	return w_DefWindowProcW(h, m, wp, lp);
}
void richedit_init(void) {
	static const char *const names[] = {"RichEdit", "RichEdit20A", "RichEdit20W", "RICHEDIT50W", "RichEdit60W", "RICHEDIT60W"};
	for (unsigned i = 0; i < sizeof names / sizeof *names; i++) {
		Class *c = class_add(names[i], rich_proc, true, CL_RICH);
		c->cursor = (void *)32513;
		c->style = 8;
	}
}
