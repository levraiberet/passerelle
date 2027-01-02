// user32 : classes, fenetres, messages, dessin, minuteries, entrees.
#include "wnd.h"
#include <time.h>
#include <signal.h>
#include <sys/socket.h>
#include <sys/un.h>

bool gui_on;
Win *focus_win, *capture_win, *active_top;
#define MAXWIN 4096
static Win *wins[MAXWIN];
static Class *classes;
static uint16_t next_atom = 0xc000;
static uint32_t gui_thread;
static pthread_mutex_t qlock = PTHREAD_MUTEX_INITIALIZER;
static struct { Msg m; uint32_t tid, mods; } *queue;
static uint32_t fetched_mods; // touches Maj/Ctrl/Alt au moment du message retire
static int qn, qcap;
static struct Timer { HWND h; uintptr_t id; unsigned ms; uint64_t due; void *fn; uint32_t tid; struct Timer *next; } *timers;
static Point mouse_pos;
static uint32_t msg_time, msg_pos;
static uint8_t keys[256];
static int quit_code;
static uint32_t state_mods; // modificateurs au moment du message en cours de traitement
static int buttons;
static uint32_t quit_tid;
static uintptr_t next_timer = 1;

static uint64_t now_ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1000ull + t.tv_nsec / 1000000; }
static uint32_t tid(void) { return teb()->tid; }
// Numero de fenetre : numero du processus + 2 dans les 16 bits hauts, place dans la table dans les 16 bits bas.
// Deux programmes d'un meme bac a sable n'ont donc jamais le meme, et on sait a qui envoyer un message.
static HWND base(void) { static HWND b; if (!b) b = (HWND)(getpid() % 0x7ffd + 2) << 16; return b; }
Win *win_of(HWND h) {
	uintptr_t i = (h & 0xffff) / 4;
	return h >= 0x20000 && !(h & 3) && i < MAXWIN && wins[i] && wins[i]->h == h ? wins[i] : NULL;
}
Win *top_of(Win *w) { while (w && IS_CHILD(w) && w->parent) w = w->parent; return w; }
int menu_height(const Win *w) { return w->menu && !IS_CHILD(w) ? MENU_H : 0; }
bool win_shown(const Win *w) { for (; w; w = IS_CHILD(w) ? w->parent : NULL) if (!VISIBLE(w)) return false; return true; }
static int border(const Win *w) { return IS_CHILD(w) && (w->style & 0x00800000 || w->exstyle & 0x200) ? 1 : 0; }
void win_abs(const Win *w, int *x, int *y) {
	*x = 0; *y = 0;
	for (; w && IS_CHILD(w) && w->parent; w = w->parent) { *x += w->x + border(w); *y += w->y + border(w); }
	if (w) *y += menu_height(w);
}
void win_client(const Win *w, int *cw, int *ch) {
	if (IS_CHILD(w)) { *cw = imax(0, w->w - 2 * border(w)); *ch = imax(0, w->h_ - 2 * border(w)); }
	else { *cw = w->w; *ch = imax(0, w->h_ - menu_height(w)); }
}
static Rect visible_rect(const Win *w) { // dans la toile
	int x, y, cw, ch;
	win_abs(w, &x, &y);
	win_client(w, &cw, &ch);
	Rect r = rect(x, y, cw, ch);
	for (const Win *p = w; IS_CHILD(p) && p->parent; p = p->parent) {
		win_abs(p->parent, &x, &y);
		win_client(p->parent, &cw, &ch);
		r = intersect(r, rect(x, y, cw, ch));
	}
	return r;
}
static void canvas_fit(Win *t) {
	int w = imax(1, t->w), h = imax(1, t->h_);
	if (t->canvas && t->cw == w && t->ch == h) return;
	uint32_t *c = malloc((size_t)w * h * 4);
	for (size_t i = 0; i < (size_t)w * h; i++) c[i] = C_FACE;
	free(t->canvas);
	t->canvas = c; t->cw = w; t->ch = h; t->dirty = true;
}
void invalidate(Win *w, bool erase) {
	if (!w) return;
	w->invalid = true;
	w->erase |= erase;
	for (Win *c = w->child; c; c = c->next) invalidate(c, true);
	if (tid() != gui_thread) ecran_wake();
}
void wnd_damage(HWND h) { Win *w = win_of(h); if (w) top_of(w)->dirty = true; }
static void dc_setup(DC *d, Win *w) {
	Win *t = top_of(w);
	canvas_fit(t);
	d->wnd = w->h;
	d->px = t->canvas; d->w = t->cw; d->h = t->ch;
	win_abs(w, &d->ox, &d->oy);
	d->clip = win_shown(w) ? visible_rect(w) : rect(0, 0, 0, 0);
}
DC *win_dc(Win *w) { DC *d = dc_new(); dc_setup(d, w); if (w->font) d->font = w->font; return d; }
static void children_over(Win *w) { for (Win *c = w->child; c; c = c->next) if (VISIBLE(c)) invalidate(c, true); }

// --- texte selon le jeu de caracteres ------------------------------------------------------------
char *from_wide_arg(const void *s, bool wide) {
	if (!s) return strdup("");
	if (!wide) return strdup(s);
	char *r = u8dup(s);
	return r ? r : strdup("");
}
int to_buffer(const char *s, void *out, int cap, bool wide) {
	if (cap <= 0 || !out) return 0;
	if (wide) {
		wchar16 *w = u16dup(s);
		int n = imin(wlen(w), cap - 1);
		memcpy(out, w, n * 2);
		((wchar16 *)out)[n] = 0;
		free(w);
		return n;
	}
	int n = imin(strlen(s), cap - 1);
	while (n && (s[n] & 0xc0) == 0x80) n--;
	memcpy(out, s, n);
	((char *)out)[n] = 0;
	return n;
}

// --- envoi ----------------------------------------------------------------------------------------
static LRESULT call(WndProc p, HWND h, unsigned m, WPARAM wp, LPARAM lp) { return p ? p(h, m, wp, lp) : 0; }
// Envoie un message dont les chaines sont dans le jeu "wide" a une fenetre qui peut attendre l'autre.
static LRESULT send_to(Win *w, WndProc proc, unsigned msg, WPARAM wp, LPARAM lp, bool wide) {
	HWND h = w->h;
	bool target = w->wide;
	int cl = w->cls->builtin;
	if (wide == target) return call(proc, h, msg, wp, lp);
	bool list = cl == CL_LIST || cl == CL_COMBO;
	bool in = msg == 0x0c || msg == 0xc2 ||
		(cl == CL_LIST && (msg == 0x180 || msg == 0x181 || msg == 0x18c || msg == 0x18f || msg == 0x1a2)) ||
		(cl == CL_COMBO && (msg == 0x143 || msg == 0x14a || msg == 0x14c || msg == 0x14d || msg == 0x158));
	if (in && lp) {
		void *t = wide ? (void *)u8dup((const wchar16 *)lp) : (void *)u16dup((const char *)lp);
		LRESULT r = call(proc, h, msg, wp, (LPARAM)t);
		free(t);
		return r;
	}
	bool gettext = msg == 0x0d, getitem = list && ((cl == CL_LIST && msg == 0x189) || (cl == CL_COMBO && msg == 0x148));
	if ((gettext || getitem) && lp) {
		int cap = gettext ? (int)wp : 4096;
		if (cap <= 0 || cap > 1 << 20) return 0;
		void *t = calloc(cap + 1, 4);
		LRESULT r = call(proc, h, msg, gettext ? (WPARAM)cap : wp, (LPARAM)t);
		if (r >= 0) {
			char *u = from_wide_arg(t, target);
			r = to_buffer(u, (void *)lp, gettext ? cap : 4096, wide);
			free(u);
		}
		free(t);
		return r;
	}
	return call(proc, h, msg, wp, lp);
}
// SendMessage vers la fenetre d'un autre fil : c'est ce fil qui l'execute, a son prochain retrait de message ;
// l'appelant attend (en servant lui-meme ce qu'on lui envoie). NSIS change de page ainsi depuis son fil d'installation.
typedef struct Sent { struct Sent *next; HWND h; unsigned msg; WPARAM wp; LPARAM lp; bool wide; uint32_t to; LRESULT r; _Atomic int done; int pid; uint32_t seq; } Sent; // pid : venu d'un autre programme (alloue, a liberer apres reponse)
static void repond(Sent *s);
static Sent *sent;
static uint32_t gone[64];
static unsigned ngone;
static void process_sent(void) {
	uint32_t me = tid();
	for (;;) {
		pthread_mutex_lock(&qlock);
		Sent **p = &sent;
		while (*p && (*p)->to != me) p = &(*p)->next;
		Sent *s = *p;
		if (s) *p = s->next;
		pthread_mutex_unlock(&qlock);
		if (!s) return;
		Win *w = win_of(s->h);
		s->r = w ? send_to(w, w->proc, s->msg, s->wp, s->lp, s->wide) : 0;
		if (s->pid) repond(s); else atomic_store(&s->done, 1);
	}
}
void fen_thread_gone(uint32_t t) { // fil termine : personne ne repondra plus pour ses fenetres
	pthread_mutex_lock(&qlock);
	gone[ngone++ % 64] = t;
	for (Sent **p = &sent; *p; ) {
		Sent *s = *p;
		if (s->to != t) { p = &s->next; continue; }
		*p = s->next;
		if (s->pid) repond(s); else atomic_store(&s->done, 1);
	}
	pthread_mutex_unlock(&qlock);
}
static void pump(int ms);
static LRESULT send_loin(HWND h, unsigned msg, WPARAM wp, LPARAM lp);
LRESULT msg_send(HWND h, unsigned msg, WPARAM wp, LPARAM lp, bool wide) {
	Win *w = win_of(h);
	if (!w) return send_loin(h, msg, wp, lp);
	if (w->tid == tid()) return send_to(w, w->proc, msg, wp, lp, wide);
	Sent s = {.h = h, .msg = msg, .wp = wp, .lp = lp, .wide = wide, .to = w->tid};
	pthread_mutex_lock(&qlock);
	for (unsigned i = 0; i < 64; i++) if (gone[i] == s.to) { pthread_mutex_unlock(&qlock); return send_to(w, w->proc, msg, wp, lp, wide); }
	Sent **p = &sent;
	while (*p) p = &(*p)->next;
	*p = &s;
	pthread_mutex_unlock(&qlock);
	if (tid() != gui_thread) ecran_wake();
	while (!atomic_load(&s.done)) { process_sent(); pump(1); }
	return s.r;
}
static LRESULT sendw(HWND h, unsigned msg, WPARAM wp, LPARAM lp) { return msg_send(h, msg, wp, lp, true); }
LRESULT notify_parent(Win *w, int code) {
	if (!w->parent) return 0;
	return sendw(w->parent->h, 0x111, (w->id & 0xffff) | (WPARAM)code << 16, w->h);
}

// --- file de messages ------------------------------------------------------------------------------
static void push(uint32_t t, HWND h, unsigned msg, WPARAM wp, LPARAM lp) {
	pthread_mutex_lock(&qlock);
	// les mouvements de souris successifs se remplacent
	if (msg == 0x200 && qn && queue[qn - 1].m.message == 0x200 && queue[qn - 1].m.hwnd == h) qn--;
	if (qn == qcap && qcap < 100000) { qcap = qcap ? qcap * 2 : 64; queue = realloc(queue, qcap * sizeof *queue); }
	if (qn < qcap) { queue[qn].m = (Msg){.hwnd = h, .message = msg, .wp = wp, .lp = lp, .time = now_ms(), .pt = mouse_pos}; queue[qn].mods = key_mods; queue[qn++].tid = t; }
	pthread_mutex_unlock(&qlock);
}
static void post_thread(uint32_t t, HWND h, unsigned msg, WPARAM wp, LPARAM lp) {
	push(t, h, msg, wp, lp);
	if (tid() != gui_thread) ecran_wake();
}
// --- messages d'un programme a l'autre (meme bac a sable : un installateur et ce qu'il lance) -------
// Une prise par programme dans /tmp, prive au bac a sable. Seulement les messages dont les parametres sont des nombres :
// WM_CLOSE, WM_COMMAND, ceux du programme (WM_USER et au-dela), et WM_COPYDATA dont les octets suivent l'en-tete.
// PostMessage n'attend rien ; SendMessage attend la reponse (h = 0, seq repris) ou la fin de l'autre programme.
enum { LOIN_MAX = 128 << 10, M_COPYDATA = 0x4a };
typedef struct { uint32_t h, msg; uint64_t wp, lp; int32_t pid; uint32_t seq, n, pad; } Loin; // pid : a qui repondre, 0 = personne ; n : octets de WM_COPYDATA
typedef struct { uintptr_t data; uint32_t n; void *p; } CopyData;
static struct { uint32_t seq; LRESULT r; bool done; } waits[32]; // sous qlock
static struct sockaddr_un prise(int pid) { struct sockaddr_un a = {.sun_family = AF_UNIX}; snprintf(a.sun_path, sizeof a.sun_path, "/dev/shm/passerelle-%u", getuid()); mkdir(a.sun_path, 0700); snprintf(a.sun_path, sizeof a.sun_path, "/dev/shm/passerelle-%u/f.%d", getuid(), pid); return a; }
static bool loin_ok(unsigned msg) { return !msg || msg == 0x10 || msg == 0x111 || msg >= 0x400; }
static bool loin_poste(int pid, const Loin *l, const void *data) {
	struct sockaddr_un a = prise(pid);
	struct iovec v[2] = {{(void *)l, sizeof *l}, {(void *)data, l->n}};
	struct msghdr m = {.msg_name = &a, .msg_namelen = sizeof a, .msg_iov = v, .msg_iovlen = l->n ? 2 : 1};
	int fd = socket(AF_UNIX, SOCK_DGRAM | SOCK_CLOEXEC, 0);
	bool ok = fd >= 0 && sendmsg(fd, &m, MSG_DONTWAIT | MSG_NOSIGNAL) == (ssize_t)(sizeof *l + l->n);
	if (fd >= 0) close(fd);
	return ok;
}
static void repond(Sent *s) {
	Loin l = {.lp = (uint64_t)(int64_t)s->r, .seq = s->seq};
	loin_poste(s->pid, &l, NULL);
	free(s);
}
static void *facteur(void *arg) {
	int fd = (int)(intptr_t)arg;
	Loin l;
	uint8_t *d = malloc(LOIN_MAX);
	if (!d) { close(fd); return NULL; }
	for (;;) {
		struct iovec v[2] = {{&l, sizeof l}, {d, LOIN_MAX}};
		struct msghdr m = {.msg_iov = v, .msg_iovlen = 2};
		ssize_t n = recvmsg(fd, &m, 0);
		if (n < 0 && errno != EINTR) { free(d); return NULL; }
		if (n < (ssize_t)sizeof l || (size_t)n != sizeof l + l.n) continue;
		if (!l.h && l.seq) { // reponse
			pthread_mutex_lock(&qlock);
			for (int i = 0; i < 32; i++) if (waits[i].seq == l.seq && !waits[i].done) { waits[i].r = (LRESULT)l.lp; waits[i].done = true; }
			pthread_mutex_unlock(&qlock);
			ecran_wake();
			continue;
		}
		if (l.msg != M_COPYDATA && (!loin_ok(l.msg) || l.n)) continue;
		Win *w = win_of((HWND)l.h);
		if (l.pid <= 0) { if (w && l.msg != M_COPYDATA) { push(w->tid, w->h, l.msg, (WPARAM)l.wp, (LPARAM)l.lp); ecran_wake(); } continue; }
		Sent *s = calloc(1, sizeof *s + sizeof(CopyData) + l.n);
		if (!s) continue;
		*s = (Sent){.h = (HWND)l.h, .msg = l.msg, .wp = (WPARAM)l.wp, .lp = (LPARAM)l.lp, .wide = true, .pid = l.pid, .seq = l.seq};
		if (l.msg == M_COPYDATA) {
			CopyData *c = (CopyData *)(s + 1);
			*c = (CopyData){(uintptr_t)l.lp, l.n, l.n ? memcpy(c + 1, d, l.n) : NULL};
			s->lp = (LPARAM)c;
		}
		if (!w) { repond(s); continue; }
		s->to = w->tid;
		pthread_mutex_lock(&qlock);
		bool dead = false;
		for (unsigned i = 0; i < 64; i++) dead |= gone[i] == s->to;
		Sent **p = &sent;
		while (*p) p = &(*p)->next;
		if (!dead) *p = s;
		pthread_mutex_unlock(&qlock);
		if (dead) repond(s); else ecran_wake();
	}
}
static void ouvre_prise(void) { // a la premiere fenetre, ou au premier SendMessage vers un autre programme
	static _Atomic bool open;
	if (atomic_exchange(&open, true)) return;
	if (getpid() >= 0x7ffd) return; // hors du bac a sable, un numero trop grand ne tient pas dans celui des fenetres
	struct sockaddr_un a = prise(getpid());
	int fd = socket(AF_UNIX, SOCK_DGRAM | SOCK_CLOEXEC, 0);
	if (fd < 0) return;
	unlink(a.sun_path); // reste d'un ancien processus de meme numero
	if (bind(fd, (void *)&a, sizeof a) || chmod(a.sun_path, 0600)) { close(fd); return; }
	sigset_t all, old;
	sigfillset(&all);
	pthread_sigmask(SIG_BLOCK, &all, &old);
	pthread_attr_t at;
	pthread_attr_init(&at);
	pthread_attr_setstacksize(&at, 65536);
	pthread_t p;
	if (pthread_create(&p, &at, facteur, (void *)(intptr_t)fd)) close(fd); else pthread_detach(p);
	pthread_attr_destroy(&at);
	pthread_sigmask(SIG_SETMASK, &old, NULL);
}
static int loin_pid(HWND h) { // processus d'une fenetre qui n'est pas a nous, 0 sinon
	uintptr_t v = (uintptr_t)h;
	if (v < 0x20000 || v > 0x7fffffff || (v >> 16) == (uintptr_t)base() >> 16) return 0;
	int pid = (int)(v >> 16) - 2;
	struct sockaddr_un a = prise(pid);
	return pid > 1 && !access(a.sun_path, F_OK) && !kill(pid, 0) ? pid : 0;
}
static bool post_loin(HWND h, unsigned msg, WPARAM wp, LPARAM lp) {
	int pid = loin_pid(h);
	if (!pid || !loin_ok(msg)) return false;
	Loin l = {.h = (uint32_t)h, .msg = msg, .wp = wp, .lp = lp};
	return loin_poste(pid, &l, NULL);
}
static LRESULT send_loin(HWND h, unsigned msg, WPARAM wp, LPARAM lp) {
	static uint32_t next;
	int pid = loin_pid(h), k = -1;
	const CopyData *c = msg == M_COPYDATA ? (const CopyData *)lp : NULL;
	if (!pid || !(c || loin_ok(msg))) return 0;
	if (c && c->n > LOIN_MAX) { SETERR(8); return 0; }
	if (getpid() >= 0x7ffd) return post_loin(h, msg, wp, lp), 0; // pas de prise ou recevoir la reponse
	ouvre_prise();
	Loin l = {.h = (uint32_t)h, .msg = msg, .wp = wp, .lp = c ? c->data : (uint64_t)lp, .pid = getpid(), .n = c ? c->n : 0};
	pthread_mutex_lock(&qlock);
	for (int i = 0; i < 32 && k < 0; i++) if (!waits[i].seq) k = i;
	if (k >= 0) { if (!++next) next = 1; l.seq = next; waits[k].seq = next; waits[k].done = false; waits[k].r = 0; }
	pthread_mutex_unlock(&qlock);
	if (k < 0) return 0;
	bool wait = loin_poste(pid, &l, c ? c->p : NULL);
	LRESULT r = 0;
	for (int n = 0; wait; n++) {
		pthread_mutex_lock(&qlock);
		if (waits[k].done) { r = waits[k].r; wait = false; }
		pthread_mutex_unlock(&qlock);
		if (!wait || (n % 16 == 15 && !loin_pid(h))) break;
		process_sent();
		pump(1);
	}
	pthread_mutex_lock(&qlock);
	waits[k].seq = 0;
	pthread_mutex_unlock(&qlock);
	return r;
}
void post(HWND h, unsigned msg, WPARAM wp, LPARAM lp) {
	Win *w = win_of(h);
	post_thread(w ? w->tid : tid(), h, msg, wp, lp);
}
void set_timer(HWND h, uintptr_t id, unsigned ms) {
	kill_timer(h, id);
	struct Timer *t = calloc(1, sizeof *t);
	*t = (struct Timer){h, id, ms < 10 ? 10 : ms, now_ms() + ms, NULL, tid(), timers};
	timers = t;
}
void kill_timer(HWND h, uintptr_t id) {
	for (struct Timer **p = &timers; *p; p = &(*p)->next)
		if ((*p)->h == h && (*p)->id == id) { struct Timer *t = *p; *p = t->next; free(t); return; }
}

// --- point d'insertion (dessine a la presentation, jamais dans la toile) ------------------------------
// Comme Windows, on combine (XOR) l'image du point d'insertion : une image vide ne montre rien (PuTTY dessine
// lui-meme son curseur et n'en cree un que pour l'accessibilite).
static struct { HWND h; int x, y, w, ht, hidden, gray; uint32_t *img; } caret;
static void caret_touch(void) { Win *w = win_of(caret.h); if (w) top_of(w)->dirty = true; }
void caret_overlay(Win *t, uint32_t *px, int w, int h) {
	Win *c = win_of(caret.h);
	if (!c || caret.hidden > 0 || focus_win != c || top_of(c) != t || !win_shown(c)) return;
	int x, y;
	win_abs(c, &x, &y);
	Rect r = intersect(rect(x + caret.x, y + caret.y, caret.w, caret.ht), intersect(visible_rect(c), rect(0, 0, w, h)));
	for (int j = r.y; j < r.y + r.h; j++) for (int i = r.x; i < r.x + r.w; i++)
		px[j * w + i] ^= caret.img ? caret.img[(j - y - caret.y) * caret.w + (i - x - caret.x)] & 0xffffff : caret.gray ? 0x808080 : 0xffffff;
}
W(BOOL, CreateCaret, HWND h, Gdi *bmp, int cx, int cy) {
	caret_touch();
	free(caret.img);
	caret.img = NULL;
	caret.h = h; caret.w = cx > 0 ? imin(cx, 256) : 1; caret.ht = cy > 0 ? imin(cy, 256) : 16; caret.hidden = 1;
	caret.gray = (uintptr_t)bmp == 1;
	if ((uintptr_t)bmp > 1 && bmp->type == O_BITMAP && bmp->px) {
		caret.w = imin(bmp->w, 256); caret.ht = imin(bmp->h, 256);
		caret.img = malloc((size_t)caret.w * caret.ht * 4);
		for (int y = 0; caret.img && y < caret.ht; y++) memcpy(caret.img + y * caret.w, bmp->px + y * bmp->w, caret.w * 4);
	}
	return win_of(h) != NULL;
}
W(BOOL, DestroyCaret, void) { caret_touch(); caret.h = 0; return 1; }
W(BOOL, SetCaretPos, int x, int y) { caret.x = x; caret.y = y; caret_touch(); return 1; }
W(BOOL, GetCaretPos, Point *p) { *p = (Point){caret.x, caret.y}; return 1; }
W(BOOL, ShowCaret, HWND h) { if (caret.hidden > 0) caret.hidden--; caret_touch(); return 1; }
W(BOOL, HideCaret, HWND h) { caret.hidden++; caret_touch(); return 1; }
W(unsigned, GetCaretBlinkTime, void) { return 530; }
W(BOOL, SetCaretBlinkTime, unsigned ms) { return 1; }

void post_message(uintptr_t hwnd, unsigned msg, uintptr_t wp, intptr_t lp) { post(hwnd, msg, wp, lp); } // reseau.c

// --- presentation ------------------------------------------------------------------------------------
void present_all(void) {
	tip_tick();
	for (int i = 0; i < MAXWIN; i++) {
		Win *t = wins[i];
		if (!t || !t->surf || !t->dirty || !VISIBLE(t)) continue;
		uint32_t *px = ecran_buffer(t->surf, t->cw, t->ch);
		if (!px) continue; // le bureau n'a pas rendu l'image precedente
		t->dirty = false;
		if (menu_height(t)) menu_draw_bar(t);
		memcpy(px, t->canvas, (size_t)t->cw * t->ch * 4);
		caret_overlay(t, px, t->cw, t->ch);
		menu_overlay(t, px, t->cw, t->ch);
		cal_overlay(t, px, t->cw, t->ch);
		tip_overlay(t, px, t->cw, t->ch);
		ecran_commit(t->surf);
	}
}

// --- recuperation d'un message -------------------------------------------------------------------------
WINAPI DWORD w_WaitForMultipleObjects(DWORD n, const HANDLE *h, BOOL all, DWORD ms);
static Win *next_paint(Win *w, uint32_t t) {
	if (!VISIBLE(w)) return NULL;
	if (w->invalid && w->tid == t) return w;
	for (Win *c = w->child; c; c = c->next) { Win *r = next_paint(c, t); if (r) return r; }
	return NULL;
}
static bool in_tree(Win *w, HWND root) { for (; w; w = w->parent) if (w->h == root) return true; return false; }
static bool match(const Msg *m, HWND h, unsigned lo, unsigned hi) {
	if (h && h != (HWND)-1 && m->hwnd != h) { Win *w = win_of(m->hwnd); if (!w || !in_tree(w, h)) return false; }
	if (h == (HWND)-1 && m->hwnd) return false;
	return (!lo && !hi) || (m->message >= lo && m->message <= hi);
}
static int next_wait(uint32_t t) {
	int64_t d = -1;
	uint64_t n = now_ms();
	for (struct Timer *x = timers; x; x = x->next) if (x->tid == t) { int64_t r = x->due > n ? x->due - n : 0; if (d < 0 || r < d) d = r; }
	for (int i = 0; i < MAXWIN; i++) if (wins[i] && wins[i]->surf && wins[i]->dirty && VISIBLE(wins[i]) && (d < 0 || d > 8)) d = 8;
	int tip = tip_wait();
	if (tip >= 0 && (d < 0 || tip < d)) d = tip;
	return d > 1000000 ? 1000000 : (int)d;
}
static bool fetch(Msg *out, HWND h, unsigned lo, unsigned hi, bool remove) {
	uint32_t me = tid();
	process_sent();
	pthread_mutex_lock(&qlock);
	for (int i = 0; i < qn; i++) {
		if (queue[i].tid != me || !match(&queue[i].m, h, lo, hi)) continue;
		*out = queue[i].m;
		fetched_mods = queue[i].mods;
		if (remove) { memmove(queue + i, queue + i + 1, (qn - i - 1) * sizeof *queue); qn--; }
		pthread_mutex_unlock(&qlock);
		return true;
	}
	pthread_mutex_unlock(&qlock);
	if (quit_tid == me && !lo && !hi) {
		*out = (Msg){.message = 0x12, .wp = (WPARAM)quit_code, .time = now_ms(), .pt = mouse_pos};
		if (remove) quit_tid = 0;
		return true;
	}
	for (int i = 0; i < MAXWIN; i++) {
		Win *t = wins[i];
		if (!t || (IS_CHILD(t) && t->parent)) continue;
		Win *p = next_paint(t, me);
		if (!p) continue;
		Msg m = {.hwnd = p->h, .message = 0x0f, .time = now_ms(), .pt = mouse_pos};
		if (match(&m, h, lo, hi)) { *out = m; return true; }
	}
	uint64_t n = now_ms();
	for (struct Timer *x = timers; x; x = x->next) {
		if (x->tid != me || x->due > n) continue;
		Msg m = {.hwnd = x->h, .message = 0x113, .wp = x->id, .lp = (LPARAM)x->fn, .time = n, .pt = mouse_pos};
		if (!match(&m, h, lo, hi)) continue;
		if (remove) x->due = n + x->ms;
		*out = m;
		return true;
	}
	return false;
}
static void pump(int ms) {
	if (gui_on && tid() == gui_thread) ecran_wait(ms);
	else if (ms) { struct timespec t = {0, (ms < 0 || ms > 5 ? 5 : ms) * 1000000L}; nanosleep(&t, NULL); }
}
static void got(const Msg *m) { if (m->message >= 0x100 && m->message <= 0x20e) state_mods = fetched_mods; msg_time = m->time; msg_pos = (uint16_t)m->pt.x | (uint32_t)(uint16_t)m->pt.y << 16; }
static int get_message(Msg *m, HWND h, unsigned lo, unsigned hi) {
	pump(0);
	for (;;) {
		if (fetch(m, h, lo, hi, true)) { got(m); if (m->message != 0x113 && m->message != 0x0f) return m->message != 0x12; present_all(); return 1; }
		present_all();
		pump(next_wait(tid()));
	}
}
static BOOL peek_message(Msg *m, HWND h, unsigned lo, unsigned hi, unsigned flags) {
	pump(0);
	if (fetch(m, h, lo, hi, flags & 1)) { got(m); return 1; }
	present_all();
	pump(0);
	if (fetch(m, h, lo, hi, flags & 1)) { got(m); return 1; }
	sched_yield();
	return 0;
}
static LRESULT dispatch(const Msg *m, bool wide) {
	Win *w = win_of(m->hwnd);
	if (m->message == 0x113 && m->lp) { ((void (WINAPI *)(HWND, unsigned, uintptr_t, uint32_t))m->lp)(m->hwnd, 0x113, m->wp, now_ms()); return 0; }
	if (!w) return 0;
	LRESULT r = call(w->proc, w->h, m->message, m->wp, m->lp);
	// un WM_PAINT que le programme ne valide pas tournerait sans fin
	if (m->message == 0x0f && (w = win_of(m->hwnd))) w->invalid = false;
	return r;
}
bool modal_step(bool wait) {
	Msg m;
	if (wait) {
		if (!get_message(&m, 0, 0, 0)) { quit_tid = tid(); quit_code = m.wp; return false; }
	} else if (!peek_message(&m, 0, 0, 0, 1)) return true;
	else if (m.message == 0x12) { quit_tid = tid(); quit_code = m.wp; return false; }
	Win *w = win_of(m.hwnd);
	w_TranslateMessage(&m);
	dispatch(&m, w ? w->wide : true);
	return true;
}

// --- focus, activation ------------------------------------------------------------------------------
void set_focus(Win *w) {
	if (w == focus_win) return;
	HWND old = focus_win ? focus_win->h : 0, new = w ? w->h : 0;
	focus_win = w;
	if (old) sendw(old, 8, new, 0);
	if (new && focus_win && focus_win->h == new) sendw(new, 7, old, 0);
}
static void activate(Win *t) {
	if (active_top == t) return;
	Win *old = active_top;
	active_top = t;
	if (old && win_of(old->h) == old) {
		HWND o = old->h;
		old->focus_save = focus_win && top_of(focus_win) == old ? focus_win->h : old->focus_save;
		sendw(o, 6, 0, t ? t->h : 0);
	}
	if (t) sendw(t->h, 6, 1, old ? old->h : 0);
}

// --- creation et destruction ---------------------------------------------------------------------------
static Class *class_find(const void *name, bool wide) {
	if ((uintptr_t)name < 0x10000) { for (Class *c = classes; c; c = c->next) if (c->atom == (uintptr_t)name) return c; return NULL; }
	char *n = from_wide_arg(name, wide);
	Class *c = classes;
	while (c && strcasecmp(c->name, n)) c = c->next;
	free(n);
	return c;
}
Class *class_add(const char *name, WndProc proc, bool wide, int builtin) {
	Class *c = calloc(1, sizeof *c);
	snprintf(c->name, sizeof c->name, "%s", name);
	c->proc = proc; c->wide = wide; c->builtin = builtin;
	c->atom = next_atom++;
	c->next = classes;
	classes = c;
	return c;
}
// BUREAU_DATA, sinon « polices » a cote du programme (archive), ../share/passerelle (installe), sinon BeretOS.
const char *dossier_polices(void) {
	static char d[1100];
	const char *e = getenv("BUREAU_DATA");
	if (e) return e;
	if (*d) return d;
	char x[1024];
	ssize_t n = readlink("/proc/self/exe", x, sizeof x - 1);
	static const char *const ou[] = {"polices", "../share/passerelle"};
	x[n > 0 ? n : 0] = 0;
	char *b = strrchr(x, '/');
	if (b) *b = 0;
	for (int i = 0; b && i < 2; i++) {
		snprintf(d, sizeof d, "%s/%s/ui.ttf", x, ou[i]);
		if (!access(d, R_OK)) { d[strlen(d) - 7] = 0; return d; }
	}
	return strcpy(d, "/usr/share/beretos");
}
void gui_fonts(void) {
	static bool done;
	if (done) return;
	done = true;
	const char *dir = dossier_polices();
	if (!gfx_init(dir)) fprintf(stderr, "passerelle : polices du bureau introuvables.\n");
}
static void start_gui(void) {
	static bool done;
	if (done) return;
	done = true;
	gui_thread = tid();
	controls_init();
	gui_fonts();
	gui_on = ecran_open();
	ouvre_prise();
	if (!gui_on) fprintf(stderr, "passerelle : pas de bureau Wayland ; les fenetres restent invisibles.\n");
}
typedef struct { void *param, *instance, *menu; HWND parent; int cy, cx, y, x; uint32_t style; const void *name, *cls; uint32_t exstyle; } CreateStruct;
static void show_surface(Win *w) {
	if (!gui_on || w->surf || IS_CHILD(w) || w->w <= 0 || w->h_ <= 0 || (w->w <= 1 && w->h_ <= 1)) return;
	Win *o = w->owner;
	w->surf = ecran_new(w->h, w->text && *w->text ? w->text : "", w->w, w->h_, o ? o->surf : NULL, w->style & 0x00040000);
	w->dirty = true;
}
static void first_size(Win *w) {
	HWND h = w->h;
	int cw, ch;
	w->need_size = false;
	win_client(w, &cw, &ch);
	sendw(h, 5, 0, (uint16_t)cw | (uint32_t)(uint16_t)ch << 16);
	if ((w = win_of(h))) sendw(h, 3, 0, (uint16_t)w->x | (uint32_t)(uint16_t)w->y << 16);
}
static void unlink_win(Win *w) {
	if (w->parent) for (Win **p = &w->parent->child; *p; p = &(*p)->next) if (*p == w) { *p = w->next; break; }
	w->next = NULL;
}
static void link_win(Win *w, Win *parent) {
	w->parent = parent;
	if (!parent) return;
	Win **p = &parent->child;
	while (*p) p = &(*p)->next;
	*p = w;
}
static HWND create_window(uint32_t ex, const void *cls, const void *name, uint32_t style, int x, int y, int cx, int cy, HWND hparent, void *menu, void *inst, void *param, bool wide) {
	start_gui();
	Class *c = class_find(cls, wide);
	if (!c) { SETERR(1407); return 0; }
	int slot = 1;
	while (slot < MAXWIN && wins[slot]) slot++;
	if (slot == MAXWIN) return 0;
	Win *w = calloc(1, sizeof *w);
	w->h = base() + slot * 4;
	w->cls = c; w->proc = c->proc; w->wide = c->wide;
	w->style = style & ~0x10000000u; w->exstyle = ex; w->tid = tid();
	w->instance = inst;
	w->nextra = c->wnd_extra;
	w->extra = calloc(1, c->wnd_extra + 1);
	bool child = style & 0x40000000;
	Win *parent = hparent && hparent != (HWND)-3 ? win_of(hparent) : NULL;
	if (hparent == (HWND)-3) w->style &= ~0x40000000u; // fenetre de messages seulement
	if (child && !parent && hparent != (HWND)-3) { free(w->extra); free(w); SETERR(1406); return 0; }
	if (child) {
		w->id = (uintptr_t)menu;
		if (cx < 0) cx = 0;
		if (cy < 0) cy = 0;
		if (x == INT32_MIN) x = y = 0;
	} else {
		w->owner = parent ? top_of(parent) : NULL;
		if (x == INT32_MIN) x = 100, y = 80;
		if (cx == INT32_MIN) cx = 640, cy = 480;
		if (menu) w->menu = menu;
		else if (c->menu) w->menu = menu_load(exe_module, (const void *)c->menu);
		if (!(style & 0x80000000)) w->style |= 0x00c00000; // une fenetre ordinaire a toujours un titre
	}
	w->x = x; w->y = y; w->w = imin(imax(cx, 0), 8192); w->h_ = imin(imax(cy, 0), 8192);
	wins[slot] = w;
	link_win(w, child ? parent : NULL);
	if (name && ((uintptr_t)name >= 0x10000)) w->text = from_wide_arg(name, wide);
	else w->text = strdup("");
	HWND h = w->h;
	CreateStruct cs = {param, inst, menu, hparent, cy, cx, y, x, style, name, cls, ex};
	if (!msg_send(h, 0x81, 0, (LPARAM)&cs, wide)) { if ((w = win_of(h))) w_DestroyWindow(h); return 0; }
	if (msg_send(h, 1, 0, (LPARAM)&cs, wide) == -1) { if (win_of(h)) w_DestroyWindow(h); return 0; }
	if (!(w = win_of(h))) return 0;
	if (child) first_size(w); else w->need_size = true; // Windows n'annonce la taille qu'au premier affichage
	if (!(w = win_of(h))) return 0;
	if (child && parent && !(ex & 4)) sendw(parent->h, 0x210, 1 | (w->id & 0xffff) << 16, h);
	if (style & 0x10000000 && win_of(h)) w_ShowWindow(h, 5);
	return win_of(h) ? h : 0;
}
static void destroy(Win *w) {
	HWND h = w->h;
	w->destroying = true;
	sendw(h, 2, 0, 0);
	if (!(w = win_of(h))) return;
	while (w->child) destroy(w->child);
	sendw(h, 0x82, 0, 0);
	if (!(w = win_of(h))) return;
	// les fenetres possedees disparaissent avec leur proprietaire
	for (int i = 0; i < MAXWIN; i++) if (wins[i] && wins[i]->owner == w) { wins[i]->owner = NULL; destroy(wins[i]); }
	if (focus_win == w) focus_win = NULL;
	if (caret.h == h) caret.h = 0;
	if (capture_win == w) capture_win = NULL;
	if (active_top == w) active_top = NULL;
	for (struct Timer **p = &timers; *p;) if ((*p)->h == h) { struct Timer *t = *p; *p = t->next; free(t); } else p = &(*p)->next;
	pthread_mutex_lock(&qlock);
	int n = 0;
	for (int i = 0; i < qn; i++) if (queue[i].m.hwnd != h) queue[n++] = queue[i];
	qn = n;
	pthread_mutex_unlock(&qlock);
	if (w->parent) invalidate(w->parent, true);
	unlink_win(w);
	if (w->surf) ecran_destroy(w->surf);
	wins[(h & 0xffff) / 4] = NULL;
	free(w->canvas); free(w->text); free(w->extra); free(w->ctl); free(w);
}
W(BOOL, DestroyWindow, HWND h) {
	Win *w = win_of(h);
	if (!w || w->destroying) return 0;
	Win *owner = w->owner;
	if (w->parent && !(w->exstyle & 4)) sendw(w->parent->h, 0x210, 2 | (w->id & 0xffff) << 16, h);
	bool was_active = active_top == w;
	if ((w = win_of(h))) destroy(w);
	if (was_active && owner && win_of(owner->h) == owner) { activate(owner); Win *f = win_of(owner->focus_save); set_focus(f ? f : owner); }
	return 1;
}
W(HWND, CreateWindowExA, uint32_t ex, const char *cls, const char *name, uint32_t style, int x, int y, int cx, int cy, HWND parent, void *menu, void *inst, void *param) { return create_window(ex, cls, name, style, x, y, cx, cy, parent, menu, inst, param, false); }
W(HWND, CreateWindowExW, uint32_t ex, const wchar16 *cls, const wchar16 *name, uint32_t style, int x, int y, int cx, int cy, HWND parent, void *menu, void *inst, void *param) { return create_window(ex, cls, name, style, x, y, cx, cy, parent, menu, inst, param, true); }
HWND win_create(const char *cls, const char *title, uint32_t style, uint32_t ex, int x, int y, int cx, int cy, HWND parent, uintptr_t id) { // usage interne
	wchar16 *c = u16dup(cls), *t = u16dup(title);
	HWND h = create_window(ex, c, t, style, x, y, cx, cy, parent, (void *)id, NULL, NULL, true);
	free(c); free(t);
	return h;
}

// --- classes ------------------------------------------------------------------------------------------
typedef struct { uint32_t style; WndProc proc; int cls_extra, wnd_extra; void *instance, *icon, *cursor, *background; const void *menu, *name; } WndClass;
static uint16_t register_class(const WndClass *w, void *small, bool wide) {
	start_gui();
	Class *c = NULL;
	if ((uintptr_t)w->name >= 0x10000) c = class_find(w->name, wide);
	if (c && !c->builtin) { SETERR(1410); return 0; }
	char *n = (uintptr_t)w->name >= 0x10000 ? from_wide_arg(w->name, wide) : strdup("?");
	c = class_add(n, w->proc, wide, 0);
	free(n);
	c->style = w->style; c->cls_extra = w->cls_extra; c->wnd_extra = iclamp(w->wnd_extra, 0, 65536);
	c->instance = w->instance; c->icon = w->icon; c->cursor = w->cursor; c->background = w->background; c->icon_small = small;
	if ((uintptr_t)w->menu >= 0x10000) c->menu = (uintptr_t)(wide ? u16dup(u8dup(w->menu)) : u16dup((const char *)w->menu));
	else c->menu = (uintptr_t)w->menu;
	return c->atom;
}
W(uint16_t, RegisterClassA, const WndClass *w) { return register_class(w, NULL, false); }
W(uint16_t, RegisterClassW, const WndClass *w) { return register_class(w, NULL, true); }
typedef struct { uint32_t size; uint32_t style; WndProc proc; int cls_extra, wnd_extra; void *instance, *icon, *cursor, *background; const void *menu, *name; void *small; } WndClassEx;
W(uint16_t, RegisterClassExA, const WndClassEx *w) { return register_class((const WndClass *)&w->style, w->small, false); }
W(uint16_t, RegisterClassExW, const WndClassEx *w) { return register_class((const WndClass *)&w->style, w->small, true); }
W(BOOL, UnregisterClassA, const char *n, void *inst) { return 1; }
W(BOOL, UnregisterClassW, const wchar16 *n, void *inst) { return 1; }
static BOOL class_info(const void *name, WndClass *o, bool wide) {
	start_gui();
	Class *c = class_find(name, wide);
	if (!c) { SETERR(1411); return 0; }
	*o = (WndClass){c->style, c->proc, c->cls_extra, c->wnd_extra, c->instance, c->icon, c->cursor, c->background, NULL, name};
	return c->atom;
}
W(BOOL, GetClassInfoA, void *inst, const char *n, WndClass *o) { return class_info(n, o, false); }
W(BOOL, GetClassInfoW, void *inst, const wchar16 *n, WndClass *o) { return class_info(n, o, true); }
W(BOOL, GetClassInfoExA, void *inst, const char *n, WndClassEx *o) { return class_info(n, (WndClass *)&o->style, false); }
W(BOOL, GetClassInfoExW, void *inst, const wchar16 *n, WndClassEx *o) { return class_info(n, (WndClass *)&o->style, true); }
W(int, GetClassNameA, HWND h, char *b, int n) { Win *w = win_of(h); return w ? to_buffer(w->cls->name, b, n, false) : 0; }
W(int, GetClassNameW, HWND h, wchar16 *b, int n) { Win *w = win_of(h); return w ? to_buffer(w->cls->name, b, n, true) : 0; }
static uintptr_t class_long(HWND h, int i) {
	Win *w = win_of(h);
	if (!w) return 0;
	Class *c = w->cls;
	switch (i) {
	case -10: return (uintptr_t)c->background;
	case -12: return (uintptr_t)c->cursor;
	case -14: return (uintptr_t)c->icon;
	case -24: return (uintptr_t)c->proc;
	case -26: return c->style;
	case -32: return c->atom;
	case -34: return (uintptr_t)c->icon_small;
	}
	return 0;
}
static uintptr_t set_class_long(HWND h, int i, uintptr_t v) {
	Win *w = win_of(h);
	if (!w) return 0;
	uintptr_t old = class_long(h, i);
	Class *c = w->cls;
	if (i == -10) c->background = (void *)v;
	else if (i == -12) c->cursor = (void *)v;
	else if (i == -14) c->icon = (void *)v;
	else if (i == -26) c->style = v;
	return old;
}
W(uintptr_t, GetClassLongPtrA, HWND h, int i) { return class_long(h, i); }
W(uintptr_t, GetClassLongPtrW, HWND h, int i) { return class_long(h, i); }
W(uint32_t, GetClassLongA, HWND h, int i) { return class_long(h, i); }
W(uint32_t, GetClassLongW, HWND h, int i) { return class_long(h, i); }
W(uintptr_t, SetClassLongPtrA, HWND h, int i, uintptr_t v) { return set_class_long(h, i, v); }
W(uintptr_t, SetClassLongPtrW, HWND h, int i, uintptr_t v) { return set_class_long(h, i, v); }
W(uint32_t, SetClassLongA, HWND h, int i, uint32_t v) { return set_class_long(h, i, v); }
W(uint32_t, SetClassLongW, HWND h, int i, uint32_t v) { return set_class_long(h, i, v); }

// --- attributs de fenetre ---------------------------------------------------------------------------------
static intptr_t get_long(HWND h, int i, int size) {
	Win *w = win_of(h);
	if (!w) { SETERR(1400); return 0; }
	switch (i) {
	case -4: return (intptr_t)w->proc;
	case -6: return (intptr_t)w->instance;
	case -8: return w->parent ? w->parent->h : w->owner ? w->owner->h : 0;
	case -12: return w->id;
	case -16: return (int32_t)w->style;
	case -20: return (int32_t)w->exstyle;
	case -21: return w->userdata;
	}
	intptr_t v = 0;
	if (i >= 0 && i + size <= w->nextra) memcpy(&v, w->extra + i, size);
	return size == 4 ? (int32_t)v : v;
}
static intptr_t set_long(HWND h, int i, intptr_t v, int size, bool wide) {
	Win *w = win_of(h);
	if (!w) { SETERR(1400); return 0; }
	SETERR(0);
	intptr_t old = get_long(h, i, size);
	switch (i) {
	case -4: w->proc = (WndProc)v; w->wide = wide; return old;
	case -6: w->instance = (void *)v; return old;
	case -8: w->owner = win_of(v); return old;
	case -12: w->id = v; return old;
	case -16: w->style = v; if (!IS_CHILD(w)) invalidate(w, true); return old;
	case -20: w->exstyle = v; return old;
	case -21: w->userdata = v; return old;
	}
	if (i >= 0 && i + size <= w->nextra) memcpy(w->extra + i, &v, size);
	return old;
}
W(intptr_t, GetWindowLongPtrA, HWND h, int i) { return get_long(h, i, sizeof(intptr_t)); }
W(intptr_t, GetWindowLongPtrW, HWND h, int i) { return get_long(h, i, sizeof(intptr_t)); }
W(int32_t, GetWindowLongA, HWND h, int i) { return get_long(h, i, 4); }
W(int32_t, GetWindowLongW, HWND h, int i) { return get_long(h, i, 4); }
W(intptr_t, SetWindowLongPtrA, HWND h, int i, intptr_t v) { return set_long(h, i, v, 8, false); }
W(intptr_t, SetWindowLongPtrW, HWND h, int i, intptr_t v) { return set_long(h, i, v, 8, true); }
W(int32_t, SetWindowLongA, HWND h, int i, int32_t v) { return set_long(h, i, v, 4, false); }
W(int32_t, SetWindowLongW, HWND h, int i, int32_t v) { return set_long(h, i, v, 4, true); }
W(uint16_t, GetWindowWord, HWND h, int i) { return get_long(h, i, 2); }
static struct Prop { HWND h; char *name; void *value; struct Prop *next; } *props;
static struct Prop *prop(HWND h, const void *name, bool wide, bool make) {
	char atom[16], *n;
	if ((uintptr_t)name < 0x10000) { snprintf(atom, sizeof atom, "#%u", (unsigned)(uintptr_t)name); n = strdup(atom); }
	else n = from_wide_arg(name, wide);
	struct Prop *p = props;
	while (p && !(p->h == h && !strcmp(p->name, n))) p = p->next;
	if (!p && make) { p = calloc(1, sizeof *p); p->h = h; p->name = n; n = NULL; p->next = props; props = p; }
	free(n);
	return p;
}
W(BOOL, SetPropA, HWND h, const char *n, void *v) { prop(h, n, false, true)->value = v; return 1; }
W(BOOL, SetPropW, HWND h, const wchar16 *n, void *v) { prop(h, n, true, true)->value = v; return 1; }
W(void *, GetPropA, HWND h, const char *n) { struct Prop *p = prop(h, n, false, false); return p ? p->value : NULL; }
W(void *, GetPropW, HWND h, const wchar16 *n) { struct Prop *p = prop(h, n, true, false); return p ? p->value : NULL; }
W(void *, RemovePropA, HWND h, const char *n) { struct Prop *p = prop(h, n, false, false); void *v = p ? p->value : NULL; if (p) p->h = 0; return v; }
W(void *, RemovePropW, HWND h, const wchar16 *n) { struct Prop *p = prop(h, n, true, false); void *v = p ? p->value : NULL; if (p) p->h = 0; return v; }

// --- affichage, geometrie --------------------------------------------------------------------------------
W(BOOL, ShowWindow, HWND h, int cmd) {
	Win *w = win_of(h);
	if (!w) return 0;
	bool was = VISIBLE(w), show = cmd != 0;
	if (cmd == 6 || cmd == 2 || cmd == 7 || cmd == 11) { if (w->surf) ecran_minimize(w->surf); if (was) return 1; }
	if (show == was && cmd != 3 && cmd != 9) return was;
	if (show != was) sendw(h, 0x18, show, 0);
	if (!(w = win_of(h))) return was;
	if (show) w->style |= 0x10000000; else w->style &= ~0x10000000u;
	if (!IS_CHILD(w)) {
		if (show) {
			show_surface(w);
			if (w->need_size) { first_size(w); if (!(w = win_of(h))) return was; }
			if (cmd == 3 && w->surf) { ecran_maximize(w->surf, true); w->maximized = true; }
			if (cmd == 9 && w->surf && w->maximized) { ecran_maximize(w->surf, false); w->maximized = false; }
			invalidate(w, true);
			if (cmd != 4 && cmd != 8 && !(w->exstyle & 0x08000000)) { activate(w); if (win_of(h) && (!focus_win || top_of(focus_win) != w)) set_focus(w); }
		} else if (w->surf) {
			ecran_destroy(w->surf);
			w->surf = NULL;
			if (active_top == w) { active_top = NULL; if (w->owner) activate(w->owner); }
		}
	} else if (show) invalidate(w, true);
	else { invalidate(w->parent, true); if (focus_win == w) set_focus(w->parent); }
	return was;
}
W(BOOL, ShowWindowAsync, HWND h, int cmd) { return w_ShowWindow(h, cmd); }
W(BOOL, UpdateWindow, HWND h) {
	Win *w = win_of(h);
	if (!w || !win_shown(w)) return 1;
	if (w->invalid) { sendw(h, 0x0f, 0, 0); if ((w = win_of(h))) w->invalid = false; }
	if (w) for (Win *c = w->child; c; c = c->next) w_UpdateWindow(c->h);
	return 1;
}
static void geometry(Win *w, int x, int y, int cx, int cy, bool from_screen) {
	HWND h = w->h;
	cx = iclamp(cx, 0, 8192); cy = iclamp(cy, 0, 8192);
	bool moved = x != w->x || y != w->y, sized = cx != w->w || cy != w->h_;
	if (!moved && !sized) return;
	w->x = x; w->y = y; w->w = cx; w->h_ = cy;
	if (IS_CHILD(w)) invalidate(w->parent, true);
	else {
		if (VISIBLE(w)) show_surface(w);
		if (sized) invalidate(w, true);
		(void)from_screen;
	}
	if (moved) sendw(h, 3, 0, (uint16_t)x | (uint32_t)(uint16_t)y << 16);
	if (sized && (w = win_of(h))) {
		int cw, ch;
		win_client(w, &cw, &ch);
		sendw(h, 5, 0, (uint16_t)cw | (uint32_t)(uint16_t)ch << 16);
	}
}
W(BOOL, MoveWindow, HWND h, int x, int y, int cx, int cy, BOOL repaint) { Win *w = win_of(h); if (!w) return 0; geometry(w, x, y, cx, cy, false); return 1; }
W(BOOL, SetWindowPos, HWND h, HWND after, int x, int y, int cx, int cy, unsigned f) {
	Win *w = win_of(h);
	if (!w) return 0;
	geometry(w, f & 2 ? w->x : x, f & 2 ? w->y : y, f & 1 ? w->w : cx, f & 1 ? w->h_ : cy, false);
	if (f & 0x80) w_ShowWindow(h, 0);
	if (f & 0x40) w_ShowWindow(h, f & 0x10 ? 4 : 5);
	return 1;
}
W(void *, BeginDeferWindowPos, int n) { return (void *)1; }
W(void *, DeferWindowPos, void *dwp, HWND h, HWND after, int x, int y, int cx, int cy, unsigned f) { w_SetWindowPos(h, after, x, y, cx, cy, f); return dwp; }
W(BOOL, EndDeferWindowPos, void *dwp) { return 1; }
W(BOOL, GetClientRect, HWND h, WRect *r) {
	Win *w = win_of(h);
	if (!w) { *r = h == 0x10010 ? (WRect){0, 0, 1280, 800} : (WRect){0, 0, 0, 0}; return h == 0x10010; }
	int cw, ch;
	win_client(w, &cw, &ch);
	*r = (WRect){0, 0, cw, ch};
	return 1;
}
static Point origin(const Win *w) { // coin du client en coordonnees "ecran"
	int x, y;
	win_abs(w, &x, &y);
	const Win *t = w;
	while (IS_CHILD(t) && t->parent) t = t->parent;
	return (Point){x + t->x, y + t->y};
}
W(BOOL, GetWindowRect, HWND h, WRect *r) {
	Win *w = win_of(h);
	if (!w) { *r = (WRect){0, 0, 1280, 800}; return h == 0x10010; }
	if (IS_CHILD(w) && w->parent) { Point o = origin(w->parent); *r = (WRect){o.x + w->x, o.y + w->y, o.x + w->x + w->w, o.y + w->y + w->h_}; }
	else *r = (WRect){w->x, w->y, w->x + w->w, w->y + w->h_};
	return 1;
}
W(BOOL, ClientToScreen, HWND h, Point *p) { Win *w = win_of(h); if (!w) return 0; Point o = origin(w); p->x += o.x; p->y += o.y; return 1; }
W(BOOL, ScreenToClient, HWND h, Point *p) { Win *w = win_of(h); if (!w) return 0;  Point o = origin(w); p->x -= o.x; p->y -= o.y; return 1; }
W(int, MapWindowPoints, HWND a, HWND b, Point *p, unsigned n) {
	Win *x = win_of(a), *y = win_of(b);
	Point oa = x ? origin(x) : (Point){0, 0}, ob = y ? origin(y) : (Point){0, 0};
	int dx = oa.x - ob.x, dy = oa.y - ob.y;
	for (unsigned i = 0; i < n; i++) { p[i].x += dx; p[i].y += dy; }
	return (uint16_t)dx | (uint32_t)(uint16_t)dy << 16;
}
W(BOOL, AdjustWindowRect, WRect *r, uint32_t style, BOOL menu) { if (menu) r->top -= MENU_H; return 1; }
W(BOOL, AdjustWindowRectEx, WRect *r, uint32_t style, BOOL menu, uint32_t ex) { if (menu) r->top -= MENU_H; return 1; }
W(BOOL, AdjustWindowRectExForDpi, WRect *r, uint32_t style, BOOL menu, uint32_t ex, unsigned dpi) { if (menu) r->top -= MENU_H; return 1; }
typedef struct { uint32_t len, flags, cmd; Point min, max; WRect normal; } Placement;
W(BOOL, GetWindowPlacement, HWND h, Placement *p) { Win *w = win_of(h); if (!w) return 0; p->flags = 0; p->cmd = w->maximized ? 3 : 1; p->min = (Point){-1, -1}; p->max = (Point){-1, -1}; w_GetWindowRect(h, &p->normal); if (IS_CHILD(w)) p->normal = (WRect){w->x, w->y, w->x + w->w, w->y + w->h_}; return 1; } // fenetre fille : dans le client du parent
W(BOOL, SetWindowPlacement, HWND h, const Placement *p) {
	Win *w = win_of(h);
	if (!w) return 0;
	geometry(w, p->normal.left, p->normal.top, p->normal.right - p->normal.left, p->normal.bottom - p->normal.top, false);
	w_ShowWindow(h, p->cmd);
	return 1;
}
W(BOOL, IsWindow, HWND h) { return win_of(h) || loin_pid(h); }
W(BOOL, IsWindowVisible, HWND h) { Win *w = win_of(h); return w && win_shown(w); }
W(BOOL, IsWindowEnabled, HWND h) { Win *w = win_of(h); return w && !DISABLED(w); }
W(BOOL, IsWindowUnicode, HWND h) { Win *w = win_of(h); return w && w->wide; }
W(BOOL, IsIconic, HWND h) { return 0; }
W(BOOL, IsZoomed, HWND h) { Win *w = win_of(h); return w && w->maximized; }
W(BOOL, IsChild, HWND p, HWND h) { Win *w = win_of(h); while (w && IS_CHILD(w)) { w = w->parent; if (w && w->h == p) return 1; } return 0; }
W(BOOL, EnableWindow, HWND h, BOOL on) {
	Win *w = win_of(h);
	if (!w) return 0;
	BOOL was_disabled = DISABLED(w) != 0;
	if (was_disabled == !on) return was_disabled; // deja dans l'etat demande
	if (on) w->style &= ~0x08000000u; else { w->style |= 0x08000000; if (focus_win == w) set_focus(IS_CHILD(w) ? w->parent : NULL); }
	sendw(h, 0x0a, on, 0);
	if ((w = win_of(h))) invalidate(w, true);
	return was_disabled;
}
W(HWND, GetParent, HWND h) { Win *w = win_of(h); if (!w) return 0; return IS_CHILD(w) ? (w->parent ? w->parent->h : 0) : w->owner ? w->owner->h : 0; }
W(HWND, GetAncestor, HWND h, unsigned f) {
	Win *w = win_of(h);
	if (!w) return 0;
	if (f == 1) return w->parent ? w->parent->h : 0;
	w = top_of(w);
	while (f == 3 && w->owner) w = w->owner;
	return w->h;
}
W(HWND, SetParent, HWND h, HWND p) {
	Win *w = win_of(h), *n = win_of(p);
	if (!w) return 0;
	HWND old = w->parent ? w->parent->h : 0;
	if (w->parent) invalidate(w->parent, true);
	unlink_win(w);
	link_win(w, n);
	if (n) invalidate(n, true);
	return old;
}
W(HWND, GetWindow, HWND h, unsigned cmd) {
	Win *w = win_of(h);
	if (!w) return 0;
	if (cmd == 4) return w->owner ? w->owner->h : 0;
	if (cmd == 5) return w->child ? w->child->h : 0;
	if (!w->parent) return cmd == 0 || cmd == 1 ? h : 0;
	Win *c = w->parent->child;
	if (cmd == 0) return c->h;
	if (cmd == 1) { while (c->next) c = c->next; return c->h; }
	if (cmd == 2) return w->next ? w->next->h : 0;
	if (cmd == 3) { if (c == w) return 0; while (c->next != w) c = c->next; return c->h; }
	return 0;
}
W(HWND, GetTopWindow, HWND h) { Win *w = win_of(h); return w && w->child ? w->child->h : 0; }
W(HWND, GetDesktopWindow, void) { start_gui(); return 0x10010; }
W(HWND, GetShellWindow, void) { return 0; }
W(HWND, GetForegroundWindow, void) { return active_top ? active_top->h : 0; }
W(HWND, GetActiveWindow, void) { return active_top ? active_top->h : 0; }
W(HWND, SetActiveWindow, HWND h) { HWND old = active_top ? active_top->h : 0; Win *w = win_of(h); if (w) activate(top_of(w)); return old; }
W(BOOL, SetForegroundWindow, HWND h) { Win *w = win_of(h); if (w) activate(top_of(w)); return w != NULL; }
W(BOOL, AllowSetForegroundWindow, DWORD pid) { return 1; }
W(BOOL, BringWindowToTop, HWND h) { return w_SetForegroundWindow(h); }
W(HWND, SetFocus, HWND h) {
	HWND old = focus_win ? focus_win->h : 0;
	Win *w = win_of(h);
	if (w && DISABLED(w)) return 0;
	if (w) activate(top_of(w));
	set_focus(win_of(h));
	return old;
}
W(HWND, GetFocus, void) { return focus_win && focus_win->tid == tid() ? focus_win->h : 0; }
W(HWND, SetCapture, HWND h) { HWND old = capture_win ? capture_win->h : 0; capture_win = win_of(h); return old; }
W(HWND, GetCapture, void) { return capture_win ? capture_win->h : 0; }
W(BOOL, ReleaseCapture, void) { Win *w = capture_win; capture_win = NULL; if (w) sendw(w->h, 0x215, 0, 0); return 1; }
static HWND find_window(const void *cls, const void *title, bool wide) {
	Class *c = cls ? class_find(cls, wide) : NULL;
	if (cls && !c) return 0;
	char *t = title ? from_wide_arg(title, wide) : NULL;
	HWND r = 0;
	for (int i = 0; i < MAXWIN && !r; i++) if (wins[i] && !IS_CHILD(wins[i]) && (!c || wins[i]->cls == c) && (!t || !strcmp(wins[i]->text, t))) r = wins[i]->h;
	free(t);
	return r;
}
W(HWND, FindWindowA, const char *c, const char *t) { return find_window(c, t, false); }
W(HWND, FindWindowW, const wchar16 *c, const wchar16 *t) { return find_window(c, t, true); }
W(HWND, FindWindowExA, HWND p, HWND after, const char *c, const char *t) { return p ? 0 : find_window(c, t, false); }
W(HWND, FindWindowExW, HWND p, HWND after, const wchar16 *c, const wchar16 *t) { return p ? 0 : find_window(c, t, true); }
typedef BOOL (WINAPI *EnumProc)(HWND, LPARAM);
static bool enum_tree(Win *w, EnumProc f, LPARAM lp) {
	HWND list[1024];
	int n = 0;
	for (Win *c = w->child; c && n < 1024; c = c->next) list[n++] = c->h;
	for (int i = 0; i < n; i++) {
		Win *c = win_of(list[i]);
		if (!c) continue;
		if (!f(list[i], lp)) return false;
		if ((c = win_of(list[i])) && !enum_tree(c, f, lp)) return false;
	}
	return true;
}
W(BOOL, EnumChildWindows, HWND h, EnumProc f, LPARAM lp) { Win *w = win_of(h); if (w) enum_tree(w, f, lp); return 1; }
W(BOOL, EnumWindows, EnumProc f, LPARAM lp) { for (int i = 0; i < MAXWIN; i++) if (wins[i] && !IS_CHILD(wins[i]) && !f(wins[i]->h, lp)) return 0; return 1; }
W(BOOL, EnumThreadWindows, DWORD t, EnumProc f, LPARAM lp) { for (int i = 0; i < MAXWIN; i++) if (wins[i] && !IS_CHILD(wins[i]) && wins[i]->tid == t && !f(wins[i]->h, lp)) return 0; return 1; }
W(DWORD, GetWindowThreadProcessId, HWND h, DWORD *pid) { Win *w = win_of(h); DWORD p = w ? (DWORD)teb()->pid : (DWORD)loin_pid(h); if (pid) *pid = p; return w ? w->tid : p; }
static HWND child_at(Win *w, int x, int y) { // x,y : client de w
	Win *hit = NULL;
	for (Win *c = w->child; c; c = c->next)
		if (VISIBLE(c) && x >= c->x && y >= c->y && x < c->x + c->w && y < c->y + c->h_ && !(c->cls->builtin == CL_BUTTON && (c->style & 15) == 7) && !(c->cls->builtin == CL_STATIC && !(c->style & 0x100))) hit = c;
	if (!hit) return w->h;
	return DISABLED(hit) ? w->h : child_at(hit, x - hit->x - border(hit), y - hit->y - border(hit));
}
W(HWND, ChildWindowFromPoint, HWND h, Point p) {
	Win *w = win_of(h);
	if (!w) return 0;
	for (Win *c = w->child; c; c = c->next) if (p.x >= c->x && p.y >= c->y && p.x < c->x + c->w && p.y < c->y + c->h_) return c->h;
	return h;
}
W(HWND, ChildWindowFromPointEx, HWND h, Point p, unsigned f) { return w_ChildWindowFromPoint(h, p); }
W(HWND, WindowFromPoint, Point p) {
	Win *t = active_top;
	if (!t) return 0;
	return child_at(t, p.x - t->x, p.y - t->y - menu_height(t));
}

// --- dessin ----------------------------------------------------------------------------------------------
typedef struct { DC *hdc; BOOL erase; WRect rc; BOOL restore, inc; uint8_t reserved[32]; } PaintStruct;
W(DC *, BeginPaint, HWND h, PaintStruct *ps) {
	Win *w = win_of(h);
	if (!w) return NULL;
	DC *d = win_dc(w);
	w->invalid = false;
	memset(ps, 0, sizeof *ps);
	ps->hdc = d;
	w_GetClientRect(h, &ps->rc);
	if (w->erase) { w->erase = false; if (!sendw(h, 0x14, (WPARAM)d, 0)) ps->erase = 1; }
	return d;
}
W(BOOL, EndPaint, HWND h, const PaintStruct *ps) {
	Win *w = win_of(h);
	if (ps->hdc) dc_free(ps->hdc);
	if (w) { children_over(w); top_of(w)->dirty = true; }
	return 1;
}
static DC *get_dc(HWND h) {
	Win *w = win_of(h);
	if (w) return win_dc(w);
	DC *d = dc_new(); // ecran : une surface sans image
	d->memory = true;
	return d;
}
W(DC *, GetDC, HWND h) { return get_dc(h); }
W(DC *, GetWindowDC, HWND h) { return get_dc(h); }
W(DC *, GetDCEx, HWND h, void *rgn, DWORD f) { return get_dc(h); }
W(int, ReleaseDC, HWND h, DC *d) {
	if (!d) return 0;
	Win *w = d->wnd ? win_of(d->wnd) : NULL;
	if (w) { children_over(w); top_of(w)->dirty = true; }
	dc_free(d);
	return 1;
}
W(HWND, WindowFromDC, DC *d) { return d ? d->wnd : 0; }
W(BOOL, InvalidateRect, HWND h, const WRect *r, BOOL erase) {
	if (!h) { for (int i = 0; i < MAXWIN; i++) if (wins[i] && !IS_CHILD(wins[i])) invalidate(wins[i], true); return 1; }
	Win *w = win_of(h);
	if (w) invalidate(w, erase);
	return w != NULL;
}
W(BOOL, InvalidateRgn, HWND h, void *rgn, BOOL erase) { return w_InvalidateRect(h, NULL, erase); }
W(BOOL, ValidateRect, HWND h, const WRect *r) { Win *w = win_of(h); if (w) w->invalid = false; return 1; }
W(BOOL, RedrawWindow, HWND h, const WRect *r, void *rgn, unsigned f) {
	if (f & 1) w_InvalidateRect(h, r, (f & 4) != 0);
	if (f & 8) w_ValidateRect(h, r);
	if (f & 0x100) w_UpdateWindow(h);
	return 1;
}
W(BOOL, GetUpdateRect, HWND h, WRect *r, BOOL erase) { Win *w = win_of(h); if (!w || !w->invalid) { if (r) *r = (WRect){0, 0, 0, 0}; return 0; } if (r) w_GetClientRect(h, r); return 1; }
W(BOOL, LockWindowUpdate, HWND h) { return 1; }
W(BOOL, ScrollWindow, HWND h, int dx, int dy, const WRect *a, const WRect *b) { return w_InvalidateRect(h, NULL, 1); }
W(int, ScrollWindowEx, HWND h, int dx, int dy, const WRect *a, const WRect *b, void *rgn, WRect *upd, unsigned f) { w_InvalidateRect(h, NULL, 1); return 2; }

// --- traitement par defaut ---------------------------------------------------------------------------------
static void set_text(Win *w, const void *s, bool wide) {
	char *n = from_wide_arg(s, wide);
	free(w->text);
	w->text = n;
	if (w->surf) ecran_title(w->surf, n);
}
static LRESULT def_proc(HWND h, unsigned m, WPARAM wp, LPARAM lp, bool wide) {
	Win *w = win_of(h);
	if (!w) return 0;
	switch (m) {
	case 0x81: return 1;
	case 0x0c: set_text(w, (const void *)lp, wide); return 1;
	case 0x0d: return to_buffer(w->text, (void *)lp, wp, wide);
	case 0x0e: {
		if (!wide) return strlen(w->text);
		return u8_to_u16(w->text, strlen(w->text), NULL, 0);
	}
	case 0x10: w_DestroyWindow(h); return 0;
	case 0x14: {
		void *b = w->cls->background;
		if (!b) return 0;
		WRect r;
		w_GetClientRect(h, &r);
		DC *d = (DC *)wp;
		uint32_t c = (uintptr_t)b <= 31 ? sys_color((int)(uintptr_t)b - 1) : ((Gdi *)b)->color;
		if ((uintptr_t)b > 31 && ((Gdi *)b)->style) return 1;
		dc_fill(d, 0, 0, r.right, r.bottom, c);
		return 1;
	}
	case 0x0f: w->invalid = false; if (w->erase) { DC *d = win_dc(w); w->erase = false; sendw(h, 0x14, (WPARAM)d, 0); dc_free(d); if ((w = win_of(h))) top_of(w)->dirty = true; } return 0;
	case 6: if ((wp & 0xffff) && !IS_CHILD(w)) { Win *f = win_of(w->focus_save); set_focus(f ? f : w); } return 0;
	case 0x20: { // WM_SETCURSOR
		if (w->parent && IS_CHILD(w) && sendw(w->parent->h, 0x20, wp, lp)) return 1;
		if ((lp & 0xffff) == 1) set_cursor_for(w->cls->cursor);
		return 0;
	}
	case 0x21: return 1;
	case 0x84: return 1;
	case 0x133: case 0x134: case 0x135: case 0x136: case 0x137: case 0x138: {
		static Gdi face = {.type = O_BRUSH, .color = C_FACE, .stock = true}, field = {.type = O_BRUSH, .color = C_FIELD, .stock = true};
		DC *d = (DC *)wp;
		d->text = C_TEXT;
		d->bk = m == 0x133 || m == 0x134 ? C_FIELD : C_FACE;
		return (LRESULT)(m == 0x133 || m == 0x134 ? &field : &face);
	}
	case 0x7b: if (IS_CHILD(w) && w->parent) sendw(w->parent->h, m, wp, lp); return 0;
	case 0x205: { Point p = {(int16_t)lp, (int16_t)(lp >> 16)}; w_ClientToScreen(h, &p); sendw(h, 0x7b, h, (uint16_t)p.x | (uint32_t)(uint16_t)p.y << 16); return 0; }
	case 0x20a: case 0x20e: return IS_CHILD(w) && w->parent ? sendw(w->parent->h, m, wp, lp) : 0;
	case 0x112: if ((wp & 0xfff0) == 0xf060) sendw(h, 0x10, 0, 0); return 0;
	case 0x104: case 0x105: return 0;
	}
	return 0;
}
W(LRESULT, DefWindowProcA, HWND h, unsigned m, WPARAM wp, LPARAM lp) { return def_proc(h, m, wp, lp, false); }
W(LRESULT, DefWindowProcW, HWND h, unsigned m, WPARAM wp, LPARAM lp) { return def_proc(h, m, wp, lp, true); }
W(LRESULT, CallWindowProcA, WndProc p, HWND h, unsigned m, WPARAM wp, LPARAM lp) { Win *w = win_of(h); return w ? send_to(w, p, m, wp, lp, false) : 0; }
W(LRESULT, CallWindowProcW, WndProc p, HWND h, unsigned m, WPARAM wp, LPARAM lp) { Win *w = win_of(h); return w ? send_to(w, p, m, wp, lp, true) : 0; }

// --- API des messages ----------------------------------------------------------------------------------------
W(LRESULT, SendMessageA, HWND h, unsigned m, WPARAM wp, LPARAM lp) { return msg_send(h, m, wp, lp, false); }
W(LRESULT, SendMessageW, HWND h, unsigned m, WPARAM wp, LPARAM lp) { return msg_send(h, m, wp, lp, true); }
W(BOOL, SendNotifyMessageA, HWND h, unsigned m, WPARAM wp, LPARAM lp) { msg_send(h, m, wp, lp, false); return 1; }
W(BOOL, SendNotifyMessageW, HWND h, unsigned m, WPARAM wp, LPARAM lp) { msg_send(h, m, wp, lp, true); return 1; }
W(LRESULT, SendMessageTimeoutA, HWND h, unsigned m, WPARAM wp, LPARAM lp, unsigned f, unsigned ms, uintptr_t *res) { LRESULT r = msg_send(h, m, wp, lp, false); if (res) *res = r; return win_of(h) != NULL; }
W(LRESULT, SendMessageTimeoutW, HWND h, unsigned m, WPARAM wp, LPARAM lp, unsigned f, unsigned ms, uintptr_t *res) { LRESULT r = msg_send(h, m, wp, lp, true); if (res) *res = r; return win_of(h) != NULL; }
W(BOOL, PostMessageA, HWND h, unsigned m, WPARAM wp, LPARAM lp) { if (h && h != 0xffff && !win_of(h)) return post_loin(h, m, wp, lp); if (h != 0xffff) post(h, m, wp, lp); return 1; }
W(BOOL, PostMessageW, HWND h, unsigned m, WPARAM wp, LPARAM lp) { return w_PostMessageA(h, m, wp, lp); }
W(BOOL, PostThreadMessageA, DWORD t, unsigned m, WPARAM wp, LPARAM lp) { post_thread(t, 0, m, wp, lp); return 1; }
W(BOOL, PostThreadMessageW, DWORD t, unsigned m, WPARAM wp, LPARAM lp) { post_thread(t, 0, m, wp, lp); return 1; }
W(void, PostQuitMessage, int code) { quit_code = code; quit_tid = tid(); }
W(int, GetMessageA, Msg *m, HWND h, unsigned lo, unsigned hi) { return get_message(m, h, lo, hi); }
W(int, GetMessageW, Msg *m, HWND h, unsigned lo, unsigned hi) { return get_message(m, h, lo, hi); }
W(BOOL, PeekMessageA, Msg *m, HWND h, unsigned lo, unsigned hi, unsigned f) { return peek_message(m, h, lo, hi, f); }
W(BOOL, PeekMessageW, Msg *m, HWND h, unsigned lo, unsigned hi, unsigned f) { return peek_message(m, h, lo, hi, f); }
W(BOOL, WaitMessage, void) {
	for (;;) {
		Msg m;
		if (fetch(&m, 0, 0, 0, false)) return 1;
		present_all();
		pump(next_wait(tid()));
	}
}
W(LRESULT, DispatchMessageA, const Msg *m) { return dispatch(m, false); }
W(LRESULT, DispatchMessageW, const Msg *m) { return dispatch(m, true); }
static uint32_t key_char[256]; // caractere produit par la derniere touche (par code virtuel)
W(BOOL, TranslateMessage, const Msg *m) {
	if ((m->message != 0x100 && m->message != 0x104) || m->wp > 255) return 0;
	uint32_t cp = key_char[m->wp];
	Win *w = win_of(m->hwnd);
	if (!cp || !w) return 0;
	unsigned msg = m->message == 0x100 ? 0x102 : 0x106;
	pthread_mutex_lock(&qlock);
	// le caractere passe avant les touches suivantes
	int at = 0;
	while (at < qn && !(queue[at].tid == w->tid && queue[at].m.message >= 0x100 && queue[at].m.message <= 0x20e)) at++;
	pthread_mutex_unlock(&qlock);
	char u[8] = {0};
	wchar16 u16[4];
	int n16 = 0;
	if (cp < 0x80) u[0] = cp, u16[0] = cp, n16 = 1;
	else {
		int n = 0;
		if (cp < 0x800) u[n++] = 0xc0 | cp >> 6;
		else if (cp < 0x10000) u[n++] = 0xe0 | cp >> 12, u[n++] = 0x80 | (cp >> 6 & 63);
		else u[n++] = 0xf0 | cp >> 18, u[n++] = 0x80 | (cp >> 12 & 63), u[n++] = 0x80 | (cp >> 6 & 63);
		u[n++] = 0x80 | (cp & 63);
		n16 = u8_to_u16(u, n, u16, 4);
	}
	int count = w->wide ? n16 : (int)strlen(u);
	for (int i = 0; i < count; i++) {
		post(m->hwnd, msg, w->wide ? u16[i] : (uint8_t)u[i], m->lp);
		pthread_mutex_lock(&qlock);
		if (at + i < qn - 1) { __typeof__(*queue) last = queue[qn - 1]; memmove(queue + at + i + 1, queue + at + i, (qn - 1 - at - i) * sizeof *queue); queue[at + i] = last; }
		pthread_mutex_unlock(&qlock);
	}
	return 1;
}
W(uint32_t, GetMessageTime, void) { return msg_time; }
W(uint32_t, GetMessagePos, void) { return msg_pos; }
W(intptr_t, GetMessageExtraInfo, void) { return 0; }
W(BOOL, InSendMessage, void) { return 0; }
W(BOOL, ReplyMessage, LRESULT r) { return 0; }
W(uint32_t, GetQueueStatus, unsigned f) { Msg m; return fetch(&m, 0, 0, 0, false) ? f | f << 16 : 0; }
W(DWORD, MsgWaitForMultipleObjects, DWORD n, const HANDLE *h, BOOL all, DWORD ms, DWORD mask) {
	uint64_t end = now_ms() + ms;
	for (;;) {
		Msg m;
		pump(0);
		if (n) { DWORD r = w_WaitForMultipleObjects(n, h, all, 0); if (r != 0x102) return r; }
		if (fetch(&m, 0, 0, 0, false)) return n;
		if (ms != ~0u && now_ms() >= end) return 0x102;
		present_all();
		int d = next_wait(tid());
		pump(n ? 2 : d < 0 ? (ms == ~0u ? -1 : (int)(end - now_ms())) : d);
	}
}
DWORD apc_msgwait(DWORD n, const HANDLE *h, DWORD ms, DWORD mask); // apc.c
W(DWORD, MsgWaitForMultipleObjectsEx, DWORD n, const HANDLE *h, DWORD ms, DWORD mask, DWORD flags) { return flags & 2 ? apc_msgwait(n, h, ms, mask) : w_MsgWaitForMultipleObjects(n, h, flags & 1, ms, mask); }
W(unsigned, RegisterWindowMessageA, const char *s) {
	static char *names[256];
	static int n;
	for (int i = 0; i < n; i++) if (!strcmp(names[i], s)) return 0xc000 + i;
	if (n == 256) return 0;
	names[n] = strdup(s);
	return 0xc000 + n++;
}
W(unsigned, RegisterWindowMessageW, const wchar16 *s) { char *u = u8dup(s); unsigned r = w_RegisterWindowMessageA(u); free(u); return r; }
// Atomes globaux : memes numeros que les messages enregistres, et rien a liberer.
W(uint16_t, GlobalAddAtomA, const char *s) { return (uintptr_t)s < 0x10000 ? (uintptr_t)s : w_RegisterWindowMessageA(s); }
W(uint16_t, GlobalAddAtomW, const wchar16 *s) { return (uintptr_t)s < 0x10000 ? (uintptr_t)s : w_RegisterWindowMessageW(s); }
W(uint16_t, GlobalFindAtomW, const wchar16 *s) { return w_GlobalAddAtomW(s); }
W(uint16_t, GlobalDeleteAtom, uint16_t a) { (void)a; return 0; }
W(int, GetUpdateRgn, HWND h, Gdi *rgn, BOOL erase) { WRect r; BOOL any = w_GetUpdateRect(h, &r, erase); w_SetRectRgn(rgn, r.left, r.top, r.right, r.bottom); return any ? 2 : 1; }
W(uintptr_t, SetTimer, HWND h, uintptr_t id, unsigned ms, void *fn) {
	start_gui();
	if (!h) id = next_timer++ + 0x100;
	set_timer(h, id, ms);
	timers->fn = fn;
	return h && !id ? 1 : id;
}
W(uintptr_t, SetCoalescableTimer, HWND h, uintptr_t id, unsigned ms, void *fn, DWORD slack) { return w_SetTimer(h, id, ms, fn); }
W(BOOL, KillTimer, HWND h, uintptr_t id) { kill_timer(h, id); return 1; }

// --- clavier et souris ----------------------------------------------------------------------------------------
static int vk_of(uint32_t sym, int code) {
	if (code >= 2 && code <= 11) return "1234567890"[code - 2]; // rangee des chiffres, quelle que soit la disposition
	if (sym >= 'a' && sym <= 'z') return sym - 32;
	if (sym >= 'A' && sym <= 'Z') return sym;
	if (sym >= 0xffbe && sym <= 0xffd5) return 0x70 + sym - 0xffbe;
	if (sym >= 0xffb0 && sym <= 0xffb9) return 0x60 + sym - 0xffb0;
	switch (sym) {
	case 0xff08: return 8; case 0xff09: case 0xfe20: return 9; case 0xff0d: case 0xff8d: return 13; case 0xff1b: return 27; case ' ': return 32;
	case 0xff55: return 0x21; case 0xff56: return 0x22; case 0xff57: return 0x23; case 0xff50: return 0x24;
	case 0xff51: return 0x25; case 0xff52: return 0x26; case 0xff53: return 0x27; case 0xff54: return 0x28;
	case 0xff63: return 0x2d; case 0xffff: return 0x2e; case 0xffe1: case 0xffe2: return 0x10; case 0xffe3: case 0xffe4: return 0x11;
	case 0xffe9: return 0x12; case 0xfe03: case 0xffea: return 0x12; case 0xffe5: return 0x14; case 0xff13: return 0x13;
	case 0xff7f: return 0x90; case 0xff14: return 0x91; case 0xff61: return 0x2c; case 0xffeb: return 0x5b; case 0xff67: return 0x5d;
	case 0xffaa: return 0x6a; case 0xffab: return 0x6b; case 0xffad: return 0x6d; case 0xffae: return 0x6e; case 0xffaf: return 0x6f;
	case '+': case '=': return 0xbb; case '-': return 0xbd; case ',': return 0xbc; case '.': return 0xbe; case ';': return 0xba;
	case '/': return 0xbf; case '`': return 0xc0; case '[': return 0xdb; case '\\': return 0xdc; case ']': return 0xdd; case '\'': return 0xde;
	}
	return 0xdf;
}
int key_state(int vk) {
	vk &= 255;
	if (vk == 0x10) return state_mods & 1;
	if (vk == 0x11) return (state_mods & 2) != 0;
	if (vk == 0x12) return (state_mods & 4) != 0;
	if (vk == 1 || vk == 2) return (buttons >> (vk - 1)) & 1;
	if (vk == 4) return (buttons >> 2) & 1;
	return keys[vk] & 1;
}
W(short, GetKeyState, int vk) { return (key_state(vk) ? (short)0x8000 : 0) | ((keys[vk & 255] >> 1) & 1); }
W(short, GetAsyncKeyState, int vk) {
	pump(0);
	int m = (vk & 255) - 0x10, down = m >= 0 && m < 3 ? (key_mods >> m) & 1 : key_state(vk);
	return down ? (short)0x8000 : 0;
}
W(BOOL, GetKeyboardState, uint8_t *s) { for (int i = 0; i < 256; i++) s[i] = (key_state(i) ? 0x80 : 0) | ((keys[i] >> 1) & 1); return 1; }
W(BOOL, SetKeyboardState, uint8_t *s) { return 1; }
W(uint32_t, MapVirtualKeyA, unsigned c, unsigned t) { return t == 2 ? (c < 128 ? c : 0) : c; }
W(uint32_t, MapVirtualKeyW, unsigned c, unsigned t) { return w_MapVirtualKeyA(c, t); }
W(uint32_t, MapVirtualKeyExW, unsigned c, unsigned t, void *l) { return w_MapVirtualKeyA(c, t); }
W(short, VkKeyScanA, char c) { return c >= 'a' && c <= 'z' ? c - 32 : c >= 'A' && c <= 'Z' ? c | 0x100 : (uint8_t)c; }
W(short, VkKeyScanW, wchar16 c) { return w_VkKeyScanA(c); }
W(int, ToUnicode, unsigned vk, unsigned sc, const uint8_t *st, wchar16 *b, int n, unsigned f) { if (n < 1 || sc & 0x8000 || !key_char[vk & 255]) return 0; // 0x8000 : touche relachee
	 b[0] = key_char[vk & 255]; return 1; }
W(int, ToUnicodeEx, unsigned vk, unsigned sc, const uint8_t *st, wchar16 *b, int n, unsigned f, void *l) { return w_ToUnicode(vk, sc, st, b, n, f); }
W(int, ToAscii, unsigned vk, unsigned sc, const uint8_t *st, uint16_t *b, unsigned f) { (void)st; (void)f; if (sc & 0x8000 || !key_char[vk & 255]) return 0; *b = key_char[vk & 255]; return 1; }
W(int, ToAsciiEx, unsigned vk, unsigned sc, const uint8_t *st, uint16_t *b, unsigned f, void *l) { if (sc & 0x8000 || !key_char[vk & 255]) return 0; *b = key_char[vk & 255]; return 1; }
W(void *, GetKeyboardLayout, DWORD t) { return (void *)0x040c040cul; }
W(int, GetKeyboardLayoutList, int n, void **l) { if (n > 0 && l) l[0] = (void *)0x040c040cul; return 1; }
W(void *, LoadKeyboardLayoutW, const wchar16 *n, unsigned f) { (void)n; (void)f; return (void *)0x040c040cul; }
W(void *, ActivateKeyboardLayout, void *l, unsigned f) { (void)l; (void)f; return (void *)0x040c040cul; }
W(BOOL, GetKeyboardLayoutNameW, wchar16 *b) { u8_to_u16("0000040C", -1, b, 9); return 1; }
W(HWND, GetLastActivePopup, HWND h) { return h; }
W(BOOL, ShowOwnedPopups, HWND h, BOOL show) { (void)h; (void)show; return 1; }
W(DWORD, WaitForInputIdle, HANDLE p, DWORD ms) { (void)p; (void)ms; return 0; }
W(int, SetWindowRgn, HWND h, void *r, BOOL redraw) { (void)h; (void)r; (void)redraw; return 1; }
W(int, GetKeyboardType, int t) { return t == 0 ? 4 : t == 2 ? 12 : 0; }
W(int, GetKeyNameTextW, long lp, wchar16 *b, int n) { if (n > 0) b[0] = 0; return 0; }
W(unsigned, GetDoubleClickTime, void) { return 500; }
W(BOOL, GetCursorPos, Point *p) { pump(0); *p = mouse_pos; return 1; }
W(BOOL, SetCursorPos, int x, int y) { return 1; }
W(BOOL, TrackMouseEvent, void *t) { return 1; }
ALIAS_AS("_TrackMouseEvent", w_TrackMouseEvent)

void di_touche(int code, bool down), di_roue(int delta); // dinput.c
void ev_key(int code, bool down, uint32_t sym, uint32_t cp, bool repeat) {
	if (!repeat) di_touche(code, down);
	int vk = vk_of(sym, code);
	if (down) keys[vk] = (keys[vk] ^ (repeat ? 0 : 2)) | 1; else keys[vk] &= ~1;
	uint32_t c = cp;
	if (vk == 8) c = 8; else if (vk == 9) c = 9; else if (vk == 13) c = 13; else if (vk == 27) c = 27;
	else if (key_mods & 2 && !(key_mods & 4) && vk >= 'A' && vk <= 'Z') c = vk - 'A' + 1;
	else if (c < 32 || c == 127) c = 0;
	if (down) key_char[vk] = c;
	if (down && vk == 27 && cal_escape()) return;
	if (menu_active()) { if (down) menu_key(vk, c, key_mods); return; }
	Win *w = focus_win ? focus_win : active_top;
	if (!w) return;
	if (down && key_mods & 4 && !(key_mods & 2) && c >= 32 && menu_key(vk, c, key_mods)) return; // Alt+lettre
	bool sys = key_mods & 4 && !(key_mods & 2);
	uint32_t lp = 1 | (uint32_t)(code & 0x1ff) << 16 | (sys ? 1u << 29 : 0) | (repeat || !down ? 1u << 30 : 0) | (down ? 0 : 1u << 31);
	post(w->h, (down ? 0x100 : 0x101) + (sys ? 4 : 0), vk, lp);
}
static Win *hover;
static uint64_t last_down;
static Point last_pos;
static int last_button = -1;
static HWND last_hwnd;
static void *cur_cursor = (void *)-1;
void set_cursor_for(void *cursor) { // IDC_* -> formes du protocole cursor-shape
	if (cursor == cur_cursor) return;
	cur_cursor = cursor;
	int shape = 1;
	switch ((uintptr_t)cursor) {
	case 32513: shape = 9; break;   // texte
	case 32649: shape = 4; break;   // main
	case 32514: case 32650: shape = 6; break; // attente
	case 32515: shape = 8; break;   // croix
	case 32644: shape = 26; break;  // largeur
	case 32645: shape = 27; break;  // hauteur
	}
	ecran_cursor(shape);
}
void ev_mouse(HWND top, int x, int y, int what, int button) {
	Win *t = win_of(top);
	if (!t) return;
	if (what == EV_LEAVE) { if (hover) post(hover->h, 0x2a3, 0, 0); hover = NULL; cur_cursor = (void *)-1; return; }
	mouse_pos = (Point){x + t->x, y + t->y};
	if (what == EV_DOWN) buttons |= 1 << button;
	if (what == EV_UP) buttons &= ~(1 << button);
	if (cal_mouse(t, x, y, what)) return;
	if (menu_mouse(t, x, y, what, button)) return;
	// une boite modale bloque sa fenetre proprietaire
	if (DISABLED(t)) {
		if (what == EV_DOWN) for (int i = 0; i < MAXWIN; i++) if (wins[i] && wins[i]->owner == t && VISIBLE(wins[i])) { post(wins[i]->h, 0, 0, 0); break; }
		return;
	}
	Win *w;
	if (capture_win) w = capture_win;
	else w = win_of(child_at(t, x, y - menu_height(t)));
	if (!w) return;
	int ax, ay;
	win_abs(w, &ax, &ay);
	int cx = x - ax, cy = y - ay;
	LPARAM lp = (uint16_t)cx | (uint32_t)(uint16_t)cy << 16;
	WPARAM mk = (buttons & 1 ? 1 : 0) | (buttons & 2 ? 2 : 0) | (buttons & 4 ? 0x10 : 0) | (key_mods & 1 ? 4 : 0) | (key_mods & 2 ? 8 : 0);
	if (hover != w) { if (hover && win_of(hover->h) == hover) post(hover->h, 0x2a3, 0, 0); hover = w; cur_cursor = (void *)-1; }
	if (what == EV_MOVE) tip_move(w, cx, cy, x, y); else tip_hide();
	if (what == EV_MOVE) { sendw(w->h, 0x20, w->h, 1 | 0x200 << 16); post(w->h, 0x200, mk, lp); return; }
	if (what == EV_DOWN) {
		if (!capture_win && !(w->exstyle & 0x08000000)) {
			activate(t);
			// un clic donne le focus aux champs ; les boutons le prennent eux-memes
			if (w == t && (!focus_win || top_of(focus_win) != t)) set_focus(t);
		}
		static const unsigned down[] = {0x201, 0x204, 0x207};
		unsigned m = down[button];
		uint64_t n = now_ms();
		if (w->h == last_hwnd && button == last_button && n - last_down < 500 && abs(x - last_pos.x) < 5 && abs(y - last_pos.y) < 5 && (w->cls->style & 8 || w->cls->builtin)) { m += 2; n = 0; }
		last_down = n; last_pos = (Point){x, y}; last_button = button; last_hwnd = w->h;
		if (IS_CHILD(w) && w->parent) sendw(w->parent->h, 0x210, m | (w->id & 0xffff) << 16, lp);
		post(w->h, m, mk, lp);
	} else {
		static const unsigned up[] = {0x202, 0x205, 0x208};
		post(w->h, up[button], mk, lp);
	}
}
void ev_wheel(HWND top, int x, int y, int delta, bool horizontal) {
	if (!horizontal) di_roue(delta);
	Win *t = win_of(top);
	if (menu_active()) { menu_wheel(delta); return; }
	tip_hide();
	if (!t || DISABLED(t)) return;
	Win *w = capture_win ? capture_win : win_of(child_at(t, x, y - menu_height(t)));
	if (!w) return;
	Point p = {x + t->x, y + t->y};
	post(w->h, horizontal ? 0x20e : 0x20a, (WPARAM)(uint32_t)((uint16_t)(horizontal ? -delta : delta) << 16 | (key_mods & 1 ? 4 : 0) | (key_mods & 2 ? 8 : 0)), (uint16_t)p.x | (uint32_t)(uint16_t)p.y << 16);
}
void ev_focus(HWND top, bool in) {
	Win *t = win_of(top);
	if (!t) return;
	if (in) activate(t);
	else {
		menu_close();
		memset(keys, 0, sizeof keys);
		di_touche(-1, false);
		buttons = 0;
		state_mods = 0;
		if (active_top == t) { t->focus_save = focus_win && top_of(focus_win) == t ? focus_win->h : t->focus_save; set_focus(NULL); activate(NULL); }
	}
	t->dirty = true;
}
void ev_close(HWND top) {
	Win *t = win_of(top);
	if (!t) return;
	menu_close();
	if (DISABLED(t)) return;
	post(top, 0x112, 0xf060, 0);
}
void ev_size(HWND top, int w, int h) {
	Win *t = win_of(top);
	if (!t || (t->w == w && t->h_ == h)) return;
	menu_close();
	geometry(t, t->x, t->y, w, h, true);
}
W(BOOL, FlashWindow, HWND h, BOOL on) { return 0; }
W(BOOL, FlashWindowEx, void *p) { return 0; }
W(BOOL, CloseWindow, HWND h) { return w_ShowWindow(h, 6); }
W(BOOL, OpenIcon, HWND h) { return w_ShowWindow(h, 9); }
W(BOOL, SetLayeredWindowAttributes, HWND h, uint32_t key, uint8_t a, DWORD f) { return 1; }
W(BOOL, AnimateWindow, HWND h, DWORD t, DWORD f) { return w_ShowWindow(h, f & 0x10000 ? 0 : 5); }

// Appels de confort qu'Inno Setup charge en differe : ils doivent exister, sans effet.
W(BOOL, ShutdownBlockReasonCreate, HWND h, const wchar16 *s) { (void)h; (void)s; return 1; }
W(BOOL, ShutdownBlockReasonDestroy, HWND h) { (void)h; return 1; }
W(BOOL, ChangeWindowMessageFilter, unsigned m, DWORD f) { (void)m; (void)f; return 1; }
W(BOOL, ChangeWindowMessageFilterEx, HWND h, unsigned m, DWORD a, void *s) { (void)h; (void)m; (void)a; (void)s; return 1; }
W(void *, GetWindowDpiAwarenessContext, HWND h) { (void)h; return (void *)(intptr_t)-2; }
W(long, SHPathPrepareForWriteW, HWND h, void *u, const wchar16 *p, DWORD f) { (void)h; (void)u; (void)p; (void)f; return 0; }
W(BOOL, AreDpiAwarenessContextsEqual, void *a, void *b) { return a == b; }
