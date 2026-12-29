// Client Wayland de la passerelle : une surface xdg par fenetre Windows de premier niveau, images wl_shm,
// decorations dessinees par le bureau, clavier (xkbcommon), souris, presse-papiers.
#include "fen.h"
#include <linux/input-event-codes.h>
#include <poll.h>
#include <sys/eventfd.h>
#include <time.h>
#include <wayland-client.h>
#include <xkbcommon/xkbcommon.h>
#include "cursor-shape-client.h"
#include "xdg-decoration-client.h"
#include "xdg-shell-client.h"

typedef struct { struct wl_buffer *b; uint32_t *px; size_t len; int w, h; bool busy; } Buf;
struct Surface {
	HWND owner;
	struct wl_surface *s;
	struct xdg_surface *xs;
	struct xdg_toplevel *top;
	struct zxdg_toplevel_decoration_v1 *deco;
	Buf buf[3];
	int w, h, cw, ch, cur; // taille voulue par le programme ; proposee par le bureau ; image en cours
	bool configured, mapped, resizable;
	Surface *next;
};
static struct wl_display *dpy;
static struct wl_compositor *comp;
static struct wl_shm *shm;
static struct xdg_wm_base *wm;
static struct wl_seat *seat;
static struct wl_pointer *pointer;
static struct wl_keyboard *keyboard;
static struct zxdg_decoration_manager_v1 *decoman;
static struct wp_cursor_shape_manager_v1 *shapeman;
static struct wp_cursor_shape_device_v1 *shapedev;
static struct wl_data_device_manager *datamgr;
static struct wl_data_device *datadev;
static struct wl_data_offer *selection;
static char *clip_text;
static struct xkb_context *xkb;
static struct xkb_keymap *keymap;
static struct xkb_state *state;
static Surface *surfaces, *pfocus;
static int px_, py_, wake_fd = -1, shape_now;
static uint32_t enter_serial, input_serial;
static struct { uint32_t code; uint64_t at; } repeat;
int key_mods;
static uint64_t ms_now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1000ull + t.tv_nsec / 1000000; }
static Surface *of(struct wl_surface *s) { for (Surface *x = surfaces; x; x = x->next) if (x->s == s) return x; return NULL; }

static void released(void *d, struct wl_buffer *b) { ((Buf *)d)->busy = false; }
static const struct wl_buffer_listener buf_l = {released};
static void ping(void *d, struct xdg_wm_base *w, uint32_t serial) { xdg_wm_base_pong(w, serial); }
static const struct xdg_wm_base_listener wm_l = {ping};
static void xs_configure(void *d, struct xdg_surface *xs, uint32_t serial) {
	Surface *s = d;
	xdg_surface_ack_configure(xs, serial);
	s->configured = true;
	if (s->mapped && s->cw > 0 && s->ch > 0 && (s->cw != s->w || s->ch != s->h)) ev_size(s->owner, s->cw, s->ch);
}
static const struct xdg_surface_listener xs_l = {xs_configure};
static void top_configure(void *d, struct xdg_toplevel *t, int32_t w, int32_t h, struct wl_array *states) { Surface *s = d; s->cw = s->mapped ? w : 0; s->ch = s->mapped ? h : 0; }
static void top_close(void *d, struct xdg_toplevel *t) { ev_close(((Surface *)d)->owner); }
static void top_bounds(void *d, struct xdg_toplevel *t, int32_t w, int32_t h) {}
static void top_caps(void *d, struct xdg_toplevel *t, struct wl_array *c) {}
static const struct xdg_toplevel_listener top_l = {top_configure, top_close, top_bounds, top_caps};

// --- souris -----------------------------------------------------------------------------
static void p_enter(void *d, struct wl_pointer *p, uint32_t serial, struct wl_surface *s, wl_fixed_t x, wl_fixed_t y) {
	pfocus = of(s); enter_serial = serial; shape_now = -1;
	px_ = wl_fixed_to_int(x); py_ = wl_fixed_to_int(y);
	if (pfocus) ev_mouse(pfocus->owner, px_, py_, EV_MOVE, 0);
}
static void p_leave(void *d, struct wl_pointer *p, uint32_t serial, struct wl_surface *s) { if (pfocus) ev_mouse(pfocus->owner, -1, -1, EV_LEAVE, 0); pfocus = NULL; }
static void p_motion(void *d, struct wl_pointer *p, uint32_t time, wl_fixed_t x, wl_fixed_t y) {
	px_ = wl_fixed_to_int(x); py_ = wl_fixed_to_int(y);
	if (pfocus) ev_mouse(pfocus->owner, px_, py_, EV_MOVE, 0);
}
static void p_button(void *d, struct wl_pointer *p, uint32_t serial, uint32_t time, uint32_t button, uint32_t st) {
	input_serial = serial;
	if (pfocus) ev_mouse(pfocus->owner, px_, py_, st ? EV_DOWN : EV_UP, button == BTN_RIGHT ? 1 : button == BTN_MIDDLE ? 2 : 0);
}
static void p_axis(void *d, struct wl_pointer *p, uint32_t time, uint32_t axis, wl_fixed_t v) {
	double a = wl_fixed_to_double(v);
	if (pfocus && a != 0) ev_wheel(pfocus->owner, px_, py_, (int)(-a * 8), axis != 0); // 15 unites = un cran = 120
}
static void p_frame(void *d, struct wl_pointer *p) {}
static void p_source(void *d, struct wl_pointer *p, uint32_t s) {}
static void p_stop(void *d, struct wl_pointer *p, uint32_t t, uint32_t a) {}
static void p_discrete(void *d, struct wl_pointer *p, uint32_t a, int32_t v) {}
static const struct wl_pointer_listener pointer_l = {p_enter, p_leave, p_motion, p_button, p_axis, p_frame, p_source, p_stop, p_discrete};

// --- clavier ----------------------------------------------------------------------------
static void k_keymap(void *d, struct wl_keyboard *k, uint32_t format, int fd, uint32_t size) {
	char *m = mmap(NULL, size, PROT_READ, MAP_PRIVATE, fd, 0);
	if (m != MAP_FAILED) {
		if (keymap) xkb_keymap_unref(keymap);
		if (state) xkb_state_unref(state);
		keymap = xkb_keymap_new_from_buffer(xkb, m, strnlen(m, size), XKB_KEYMAP_FORMAT_TEXT_V1, 0);
		state = keymap ? xkb_state_new(keymap) : NULL;
		munmap(m, size);
	}
	close(fd);
}
static void send_key(uint32_t code, bool down, bool rep) {
	if (!state) return;
	uint32_t sym = xkb_state_key_get_one_sym(state, code + 8), cp = down ? xkb_state_key_get_utf32(state, code + 8) : 0;
	ev_key(code, down, sym, cp, rep);
}
static void k_enter(void *d, struct wl_keyboard *k, uint32_t serial, struct wl_surface *s, struct wl_array *keys) { Surface *x = of(s); input_serial = serial; if (x) ev_focus(x->owner, true); }
static void k_leave(void *d, struct wl_keyboard *k, uint32_t serial, struct wl_surface *s) { Surface *x = of(s); repeat.code = 0; if (x) ev_focus(x->owner, false); }
static void k_key(void *d, struct wl_keyboard *k, uint32_t serial, uint32_t time, uint32_t code, uint32_t st) {
	input_serial = serial;
	if (st && keymap && xkb_keymap_key_repeats(keymap, code + 8)) { repeat.code = code; repeat.at = ms_now() + 400; }
	else if (repeat.code == code) repeat.code = 0;
	send_key(code, st, false);
}
static void k_mods(void *d, struct wl_keyboard *k, uint32_t serial, uint32_t down, uint32_t latched, uint32_t locked, uint32_t group) {
	if (!state) return;
	xkb_state_update_mask(state, down, latched, locked, 0, 0, group);
	key_mods = (xkb_state_mod_name_is_active(state, XKB_MOD_NAME_SHIFT, XKB_STATE_MODS_EFFECTIVE) > 0 ? 1 : 0) |
		(xkb_state_mod_name_is_active(state, XKB_MOD_NAME_CTRL, XKB_STATE_MODS_EFFECTIVE) > 0 ? 2 : 0) |
		(xkb_state_mod_name_is_active(state, XKB_MOD_NAME_ALT, XKB_STATE_MODS_EFFECTIVE) > 0 ? 4 : 0);
}
static void k_info(void *d, struct wl_keyboard *k, int32_t rate, int32_t delay) {}
static const struct wl_keyboard_listener keyboard_l = {k_keymap, k_enter, k_leave, k_key, k_mods, k_info};
static void seat_caps(void *d, struct wl_seat *s, uint32_t caps) {
	if (caps & WL_SEAT_CAPABILITY_POINTER && !pointer) {
		pointer = wl_seat_get_pointer(s);
		wl_pointer_add_listener(pointer, &pointer_l, NULL);
		if (shapeman) shapedev = wp_cursor_shape_manager_v1_get_pointer(shapeman, pointer);
	}
	if (caps & WL_SEAT_CAPABILITY_KEYBOARD && !keyboard) { keyboard = wl_seat_get_keyboard(s); wl_keyboard_add_listener(keyboard, &keyboard_l, NULL); }
}
static void seat_name(void *d, struct wl_seat *s, const char *n) {}
static const struct wl_seat_listener seat_l = {seat_caps, seat_name};

// --- presse-papiers --------------------------------------------------------------------
static void o_offer(void *d, struct wl_data_offer *o, const char *mime) {}
static void o_actions(void *d, struct wl_data_offer *o, uint32_t a) {}
static const struct wl_data_offer_listener offer_l = {o_offer, o_actions, o_actions};
static void d_offer(void *d, struct wl_data_device *dd, struct wl_data_offer *o) { wl_data_offer_add_listener(o, &offer_l, NULL); }
static void d_enter(void *d, struct wl_data_device *dd, uint32_t s, struct wl_surface *sf, wl_fixed_t x, wl_fixed_t y, struct wl_data_offer *o) {}
static void d_leave(void *d, struct wl_data_device *dd) {}
static void d_motion(void *d, struct wl_data_device *dd, uint32_t t, wl_fixed_t x, wl_fixed_t y) {}
static void d_drop(void *d, struct wl_data_device *dd) {}
static void d_selection(void *d, struct wl_data_device *dd, struct wl_data_offer *o) { if (selection) wl_data_offer_destroy(selection); selection = o; }
static const struct wl_data_device_listener device_l = {d_offer, d_enter, d_leave, d_motion, d_drop, d_selection};
static void src_target(void *d, struct wl_data_source *s, const char *m) {}
static void src_send(void *d, struct wl_data_source *s, const char *m, int fd) {
	if (clip_text) { size_t n = strlen(clip_text), o = 0; while (o < n) { ssize_t r = write(fd, clip_text + o, n - o); if (r <= 0) break; o += r; } }
	close(fd);
}
static void src_cancelled(void *d, struct wl_data_source *s) { wl_data_source_destroy(s); }
static void src_nothing(void *d, struct wl_data_source *s) {}
static void src_action(void *d, struct wl_data_source *s, uint32_t a) {}
static const struct wl_data_source_listener source_l = {src_target, src_send, src_cancelled, src_nothing, src_nothing, src_action};
void ecran_copy(const char *utf8) {
	free(clip_text);
	clip_text = strdup(utf8);
	if (!datadev) return;
	struct wl_data_source *s = wl_data_device_manager_create_data_source(datamgr);
	wl_data_source_add_listener(s, &source_l, NULL);
	wl_data_source_offer(s, "text/plain;charset=utf-8");
	wl_data_source_offer(s, "text/plain");
	wl_data_device_set_selection(datadev, s, input_serial);
	wl_display_flush(dpy);
}
char *ecran_paste(void) {
	int p[2];
	if (!selection || pipe2(p, O_CLOEXEC)) return clip_text ? strdup(clip_text) : NULL;
	wl_data_offer_receive(selection, "text/plain;charset=utf-8", p[1]);
	close(p[1]);
	wl_display_roundtrip(dpy);
	char *b = NULL;
	size_t n = 0;
	for (;;) {
		struct pollfd f = {p[0], POLLIN, 0};
		if (poll(&f, 1, 300) <= 0) break;
		b = realloc(b, n + 4097);
		ssize_t r = read(p[0], b + n, 4096);
		if (r <= 0 || n > 1 << 22) break;
		n += r;
		wl_display_dispatch_pending(dpy);
	}
	close(p[0]);
	if (b) b[n] = 0;
	return b ? b : clip_text ? strdup(clip_text) : NULL;
}

// --- connexion et surfaces ------------------------------------------------------------------
static void global(void *d, struct wl_registry *r, uint32_t name, const char *i, uint32_t v) {
	#define BIND(var, iface, ver) if (!strcmp(i, iface.name)) var = wl_registry_bind(r, name, &iface, v < ver ? v : ver)
	BIND(comp, wl_compositor_interface, 4);
	BIND(shm, wl_shm_interface, 1);
	BIND(wm, xdg_wm_base_interface, 2);
	BIND(seat, wl_seat_interface, 5);
	BIND(decoman, zxdg_decoration_manager_v1_interface, 1);
	BIND(shapeman, wp_cursor_shape_manager_v1_interface, 1);
	BIND(datamgr, wl_data_device_manager_interface, 3);
}
static void global_remove(void *d, struct wl_registry *r, uint32_t name) {}
static const struct wl_registry_listener reg_l = {global, global_remove};
bool ecran_open(void) {
	static int tried;
	if (tried) return tried > 0;
	tried = -1;
	// WAYLAND_DISPLAY, sinon la prise du bureau de BeretOS
	const char *name = getenv("WAYLAND_DISPLAY");
	if (!name || !*name) name = "/run/beretos/wl/wayland-0";
	dpy = wl_display_connect(name);
	if (!dpy) return false;
	wake_fd = eventfd(0, EFD_CLOEXEC | EFD_NONBLOCK);
	struct wl_registry *r = wl_display_get_registry(dpy);
	wl_registry_add_listener(r, &reg_l, NULL);
	wl_display_roundtrip(dpy);
	if (!comp || !shm || !wm) return false;
	xkb = xkb_context_new(XKB_CONTEXT_NO_DEFAULT_INCLUDES);
	xdg_wm_base_add_listener(wm, &wm_l, NULL);
	if (seat) wl_seat_add_listener(seat, &seat_l, NULL);
	if (datamgr && seat) { datadev = wl_data_device_manager_get_data_device(datamgr, seat); wl_data_device_add_listener(datadev, &device_l, NULL); }
	wl_display_roundtrip(dpy);
	tried = 1;
	return true;
}
Surface *ecran_new(HWND owner, const char *title, int w, int h, Surface *parent, bool resizable) {
	Surface *s = calloc(1, sizeof *s);
	s->owner = owner; s->w = w; s->h = h; s->resizable = resizable;
	s->s = wl_compositor_create_surface(comp);
	s->xs = xdg_wm_base_get_xdg_surface(wm, s->s);
	xdg_surface_add_listener(s->xs, &xs_l, s);
	s->top = xdg_surface_get_toplevel(s->xs);
	xdg_toplevel_add_listener(s->top, &top_l, s);
	xdg_toplevel_set_title(s->top, title);
	const char *b = exe_module ? exe_module->name : "passerelle";
	xdg_toplevel_set_app_id(s->top, b);
	if (parent) xdg_toplevel_set_parent(s->top, parent->top);
	if (decoman) {
		s->deco = zxdg_decoration_manager_v1_get_toplevel_decoration(decoman, s->top);
		zxdg_toplevel_decoration_v1_set_mode(s->deco, 2);
	}
	s->next = surfaces; surfaces = s;
	wl_surface_commit(s->s);
	for (int i = 0; i < 20 && !s->configured; i++) if (wl_display_roundtrip(dpy) < 0) break;
	return s;
}
static void buf_free(Buf *b) { if (b->b) { wl_buffer_destroy(b->b); munmap(b->px, b->len); } memset(b, 0, sizeof *b); }
void ecran_destroy(Surface *s) {
	for (Surface **p = &surfaces; *p; p = &(*p)->next) if (*p == s) { *p = s->next; break; }
	if (pfocus == s) pfocus = NULL;
	if (s->deco) zxdg_toplevel_decoration_v1_destroy(s->deco);
	xdg_toplevel_destroy(s->top);
	xdg_surface_destroy(s->xs);
	wl_surface_destroy(s->s);
	for (int i = 0; i < 3; i++) buf_free(&s->buf[i]);
	free(s);
	wl_display_flush(dpy);
}
struct wl_surface *ecran_wl(Surface *s, struct wl_display **d) { *d = dpy; return s->s; } // glbase.c : sous-surface 3D
void ecran_title(Surface *s, const char *t) { xdg_toplevel_set_title(s->top, t); }
void ecran_minimize(Surface *s) { xdg_toplevel_set_minimized(s->top); }
void ecran_maximize(Surface *s, bool on) { if (on) xdg_toplevel_set_maximized(s->top); else xdg_toplevel_unset_maximized(s->top); }
uint32_t *ecran_buffer(Surface *s, int w, int h) {
	int i = 0;
	while (i < 3 && s->buf[i].busy) i++;
	if (i == 3) return NULL;
	Buf *b = &s->buf[i];
	if (b->w != w || b->h != h) {
		buf_free(b);
		size_t len = (size_t)w * h * 4;
		int fd = memfd_create("image", MFD_CLOEXEC);
		if (fd < 0 || ftruncate(fd, len)) { if (fd >= 0) close(fd); return NULL; }
		uint32_t *px = mmap(NULL, len, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
		if (px == MAP_FAILED) { close(fd); return NULL; }
		struct wl_shm_pool *p = wl_shm_create_pool(shm, fd, len);
		b->b = wl_shm_pool_create_buffer(p, 0, w, h, w * 4, WL_SHM_FORMAT_XRGB8888);
		wl_shm_pool_destroy(p);
		close(fd);
		wl_buffer_add_listener(b->b, &buf_l, b);
		b->px = px; b->len = len; b->w = w; b->h = h;
	}
	s->cur = i; s->w = w; s->h = h;
	return b->px;
}
void ecran_commit(Surface *s) {
	Buf *b = &s->buf[s->cur];
	if (!s->resizable) { xdg_toplevel_set_min_size(s->top, b->w, b->h); xdg_toplevel_set_max_size(s->top, b->w, b->h); }
	xdg_surface_set_window_geometry(s->xs, 0, 0, b->w, b->h);
	wl_surface_attach(s->s, b->b, 0, 0);
	wl_surface_damage_buffer(s->s, 0, 0, b->w, b->h);
	wl_surface_commit(s->s);
	b->busy = true;
	s->mapped = true;
	wl_display_flush(dpy);
}
void ecran_cursor(int shape) {
	if (shapedev && shape != shape_now) { shape_now = shape; wp_cursor_shape_device_v1_set_shape(shapedev, enter_serial, shape); }
}
void ecran_wake(void) { uint64_t one = 1; if (wake_fd >= 0 && write(wake_fd, &one, 8) < 0) {} }
void ecran_wait(int ms) {
	if (!dpy) { struct timespec t = {0, (ms < 0 || ms > 10 ? 10 : ms) * 1000000}; nanosleep(&t, NULL); return; }
	if (repeat.code) {
		int64_t d = (int64_t)repeat.at - (int64_t)ms_now();
		if (d <= 0) { repeat.at = ms_now() + 33; send_key(repeat.code, true, true); ms = 0; }
		else if (ms < 0 || d < ms) ms = d;
	}
	while (wl_display_prepare_read(dpy)) if (wl_display_dispatch_pending(dpy) > 0) ms = 0;
	wl_display_flush(dpy);
	struct pollfd p[2] = {{wl_display_get_fd(dpy), POLLIN, 0}, {wake_fd, POLLIN, 0}};
	poll(p, 2, ms);
	if (p[0].revents & POLLIN) wl_display_read_events(dpy);
	else wl_display_cancel_read(dpy);
	if (p[0].revents & (POLLHUP | POLLERR)) w_ExitProcess(0); // le bureau est parti
	wl_display_dispatch_pending(dpy);
	uint64_t v;
	if (p[1].revents && read(wake_fd, &v, 8) < 0) {}
}
