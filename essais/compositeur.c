// Bureau Wayland d'essai, sans ecran : juste ce que la passerelle demande. Il garde la derniere image de chaque sorte
// de surface (vue.bmp : la sous-surface 3D ; fenetre.bmp : la fenetre) et compte les images recues.
// Usage : compositeur <dossier> <programme> [arguments...] ; le code de sortie est celui du programme.
// CLAVIER="~~bonjour{enter}^s!" : frappes (clavier US) une fois la premiere fenetre montree ; ~ : attendre 1 s, ^x : Ctrl+x,
// {enter} {tab} {esc} : touches, ! : garder l'image (etape1.bmp, etape2.bmp...). A la fin, le programme est arrete apres 2 s.
// Construction (racine de build.sh) : voir essais/d3d/essai32.sh, avec en plus -lxkbcommon.
#define _GNU_SOURCE
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <sys/wait.h>
#include <unistd.h>
#include <wayland-server.h>
#include <sys/mman.h>
#include <xkbcommon/xkbcommon.h>
#include "xdg-shell-serveur.h"

typedef struct { struct wl_resource *r, *tampon, *xdg, *top; int vue, mappee; struct wl_listener mort; } Surf;
static struct wl_display *ecran;
static const char *dossier;
static unsigned images[2];
static struct { uint32_t *px; int w, h; } derniere[2];
static int code = 1;
static pid_t fils;
static struct wl_resource *clavier, *actif; // le clavier du programme, la surface qui a le foyer
static struct wl_resource *fenetres[64];
static int nfenetres;
static void bmp(const char *nom, int k);

static void detruit(struct wl_client *c, struct wl_resource *r) { wl_resource_destroy(r); }
static void rien0(struct wl_client *c, struct wl_resource *r) {}
static void rien4(struct wl_client *c, struct wl_resource *r, int32_t a, int32_t b, int32_t x, int32_t y) {}
static void rien_res(struct wl_client *c, struct wl_resource *r, struct wl_resource *a) {}
static void rien_i(struct wl_client *c, struct wl_resource *r, int32_t a) {}
static void rien_ii(struct wl_client *c, struct wl_resource *r, int32_t a, int32_t b) {}
static void rien_u(struct wl_client *c, struct wl_resource *r, uint32_t a) {}
static void rien_s(struct wl_client *c, struct wl_resource *r, const char *s) {}

static void tampon_mort(struct wl_listener *l, void *d) { Surf *s = wl_container_of(l, s, mort); s->tampon = NULL; }
static void attache(struct wl_client *c, struct wl_resource *r, struct wl_resource *b, int32_t x, int32_t y) {
	Surf *s = wl_resource_get_user_data(r);
	if (s->tampon) wl_list_remove(&s->mort.link);
	s->tampon = b;
	if (b) { s->mort.notify = tampon_mort; wl_resource_add_destroy_listener(b, &s->mort); }
}
static void image_voulue(struct wl_client *c, struct wl_resource *r, uint32_t id) {
	struct wl_resource *cb = wl_resource_create(c, &wl_callback_interface, 1, id);
	wl_callback_send_done(cb, 0);
	wl_resource_destroy(cb);
}
static void valide(struct wl_client *c, struct wl_resource *r) {
	Surf *s = wl_resource_get_user_data(r);
	if (s->tampon) {
		struct wl_shm_buffer *b = wl_shm_buffer_get(s->tampon);
		if (b) {
			int w = wl_shm_buffer_get_width(b), h = wl_shm_buffer_get_height(b), pas = wl_shm_buffer_get_stride(b), k = s->vue;
			wl_shm_buffer_begin_access(b);
			derniere[k].px = realloc(derniere[k].px, (size_t)w * h * 4);
			for (int y = 0; y < h; y++) memcpy(derniere[k].px + (size_t)y * w, (char *)wl_shm_buffer_get_data(b) + (size_t)y * pas, w * 4);
			wl_shm_buffer_end_access(b);
			derniere[k].w = w; derniere[k].h = h;
			images[k]++;
		}
		wl_buffer_send_release(s->tampon);
		wl_list_remove(&s->mort.link);
		s->tampon = NULL;
	}
	if (s->top && !s->mappee) { // premiere validation : le programme attend sa configuration
		struct wl_array etats;
		wl_array_init(&etats);
		xdg_toplevel_send_configure(s->top, 0, 0, &etats);
		wl_array_release(&etats);
		xdg_surface_send_configure(s->xdg, wl_display_next_serial(ecran));
		s->mappee = 1;
		if (nfenetres < 64) fenetres[nfenetres++] = r;
	}
}
static const struct wl_surface_interface surface_i = {detruit, attache, rien4, image_voulue, rien_res, rien_res, valide, rien_i, rien_i, rien4};
static void surface_morte(struct wl_resource *r) {
	Surf *s = wl_resource_get_user_data(r);
	for (int i = 0; i < nfenetres; i++) if (fenetres[i] == r) memmove(fenetres + i, fenetres + i + 1, (--nfenetres - i) * sizeof *fenetres), i--;
	if (actif == r) actif = NULL;
	if (s->tampon) wl_list_remove(&s->mort.link);
	free(s);
}
static const struct wl_region_interface region_i = {detruit, rien4, rien4};
static void cree_surface(struct wl_client *c, struct wl_resource *r, uint32_t id) {
	Surf *s = calloc(1, sizeof *s);
	s->r = wl_resource_create(c, &wl_surface_interface, wl_resource_get_version(r), id);
	wl_resource_set_implementation(s->r, &surface_i, s, surface_morte);
}
static void cree_region(struct wl_client *c, struct wl_resource *r, uint32_t id) {
	wl_resource_set_implementation(wl_resource_create(c, &wl_region_interface, 1, id), &region_i, NULL, NULL);
}
static const struct wl_compositor_interface compositeur_i = {cree_surface, cree_region};

static const struct wl_subsurface_interface sous_i = {detruit, rien_ii, rien_res, rien_res, rien0, rien0};
static void cree_sous(struct wl_client *c, struct wl_resource *r, uint32_t id, struct wl_resource *surf, struct wl_resource *parent) {
	((Surf *)wl_resource_get_user_data(surf))->vue = 0;
	Surf *s = wl_resource_get_user_data(surf);
	s->vue = 1;
	wl_resource_set_implementation(wl_resource_create(c, &wl_subsurface_interface, 1, id), &sous_i, NULL, NULL);
}
static const struct wl_subcompositor_interface sous_compositeur_i = {detruit, cree_sous};

static const struct xdg_toplevel_interface top_i = {.destroy = detruit, .set_parent = rien_res, .set_title = rien_s, .set_app_id = rien_s,
	.set_max_size = rien_ii, .set_min_size = rien_ii, .set_maximized = rien0, .unset_maximized = rien0, .unset_fullscreen = rien0, .set_minimized = rien0};
static void top_mort(struct wl_resource *r) {}
static void cree_top(struct wl_client *c, struct wl_resource *r, uint32_t id) {
	Surf *s = wl_resource_get_user_data(r);
	s->top = wl_resource_create(c, &xdg_toplevel_interface, wl_resource_get_version(r), id);
	wl_resource_set_implementation(s->top, &top_i, s, top_mort);
}
static const struct xdg_surface_interface xdg_i = {.destroy = detruit, .get_toplevel = cree_top, .set_window_geometry = rien4, .ack_configure = rien_u};
static void cree_xdg(struct wl_client *c, struct wl_resource *r, uint32_t id, struct wl_resource *surf) {
	Surf *s = wl_resource_get_user_data(surf);
	s->xdg = wl_resource_create(c, &xdg_surface_interface, wl_resource_get_version(r), id);
	wl_resource_set_implementation(s->xdg, &xdg_i, s, NULL);
}
static const struct xdg_wm_base_interface wm_i = {.destroy = detruit, .get_xdg_surface = cree_xdg, .pong = rien_u};

// --- clavier joue depuis CLAVIER --------------------------------------------------------------------------------
static struct wl_event_source *minuterie;
static char *keymap_texte;
static const char *script;
static int etapes;
static uint32_t temps(void) { static uint32_t t; return t += 10; }
static const struct wl_keyboard_interface clavier_i = {detruit};
static const struct wl_pointer_interface pointeur_i = {.release = detruit};
static void donne_clavier(struct wl_client *c, struct wl_resource *r, uint32_t id) {
	clavier = wl_resource_create(c, &wl_keyboard_interface, wl_resource_get_version(r), id);
	wl_resource_set_implementation(clavier, &clavier_i, NULL, NULL);
	int fd = memfd_create("keymap", 0);
	size_t n = strlen(keymap_texte) + 1;
	if (write(fd, keymap_texte, n) != (ssize_t)n) return;
	wl_keyboard_send_keymap(clavier, WL_KEYBOARD_KEYMAP_FORMAT_XKB_V1, fd, n);
	close(fd);
}
static void donne_pointeur(struct wl_client *c, struct wl_resource *r, uint32_t id) {
	wl_resource_set_implementation(wl_resource_create(c, &wl_pointer_interface, wl_resource_get_version(r), id), &pointeur_i, NULL, NULL);
}
static void donne_tactile(struct wl_client *c, struct wl_resource *r, uint32_t id) {}
static const struct wl_seat_interface siege_i = {donne_pointeur, donne_clavier, donne_tactile, detruit};
static void lie_siege(struct wl_client *c, void *d, uint32_t v, uint32_t id) {
	struct wl_resource *r = wl_resource_create(c, &wl_seat_interface, v, id);
	wl_resource_set_implementation(r, &siege_i, NULL, NULL);
	wl_seat_send_capabilities(r, WL_SEAT_CAPABILITY_KEYBOARD);
}
static void touche(int code, int mods) { // code evdev ; mods : 1 maj, 4 ctrl
	wl_keyboard_send_modifiers(clavier, wl_display_next_serial(ecran), mods, 0, 0, 0);
	wl_keyboard_send_key(clavier, wl_display_next_serial(ecran), temps(), code, 1);
	wl_keyboard_send_key(clavier, wl_display_next_serial(ecran), temps(), code, 0);
	wl_keyboard_send_modifiers(clavier, wl_display_next_serial(ecran), 0, 0, 0, 0);
}
static int code_de(char c, int *mods) { // disposition US
	static const char *const rangs[] = {"1234567890-=", "qwertyuiop[]", "asdfghjkl;'", "zxcvbnm,./"};
	static const int debut[] = {2, 16, 30, 44};
	if (c == ' ') return 57;
	if (c >= 'A' && c <= 'Z') { *mods |= 1; c += 32; }
	for (int i = 0; i < 4; i++) { const char *p = strchr(rangs[i], c); if (p && c) return debut[i] + (int)(p - rangs[i]); }
	return 0;
}
static int joue(void *d) {
	struct wl_resource *f = nfenetres ? fenetres[nfenetres - 1] : NULL;
	int delai = 60;
	if (!clavier || !f) delai = 200;
	else if (f != actif) {
		struct wl_array k;
		wl_array_init(&k);
		wl_keyboard_send_enter(clavier, wl_display_next_serial(ecran), f, &k);
		wl_array_release(&k);
		actif = f;
		delai = 300;
	} else if (!*script) {
		static int fin;
		if (fin++) { kill(fils, SIGTERM); return 0; }
		delai = 2000;
	} else {
		char c = *script++;
		int mods = 0;
		if (c == '~') delai = 1000;
		else if (c == '!') { char n[32]; snprintf(n, sizeof n, "etape%d.bmp", ++etapes); bmp(n, 0); fprintf(stderr, "image %s\n", n); }
		else if (c == '{') {
			if (!strncmp(script, "enter}", 6)) touche(28, 0), script += 6;
			else if (!strncmp(script, "tab}", 4)) touche(15, 0), script += 4;
			else if (!strncmp(script, "esc}", 4)) touche(1, 0), script += 4;
			delai = 300;
		} else {
			if (c == '^') mods = 4, c = *script++, delai = 500;
			int k = code_de(c, &mods);
			if (k) touche(k, mods);
		}
	}
	wl_event_source_timer_update(minuterie, delai);
	return 0;
}

#define LIE(nom, iface, impl) static void nom(struct wl_client *c, void *d, uint32_t v, uint32_t id) { \
	wl_resource_set_implementation(wl_resource_create(c, &iface, v, id), &impl, NULL, NULL); }
LIE(lie_compositeur, wl_compositor_interface, compositeur_i)
LIE(lie_sous, wl_subcompositor_interface, sous_compositeur_i)
LIE(lie_wm, xdg_wm_base_interface, wm_i)

static void bmp(const char *nom, int k) {
	if (!derniere[k].px) return;
	char chemin[1024];
	snprintf(chemin, sizeof chemin, "%s/%s", dossier, nom);
	FILE *f = fopen(chemin, "wb");
	if (!f) return;
	int w = derniere[k].w, h = derniere[k].h;
	uint8_t e[54] = {'B', 'M'};
	uint32_t v[] = {54 + w * h * 4, 0, 54, 40, w, -h, 1 | 32 << 16};
	memcpy(e + 2, v, sizeof v);
	fwrite(e, 1, 54, f);
	for (int i = 0; i < w * h; i++) { uint32_t p = derniere[k].px[i] & 0xffffff; fwrite(&p, 4, 1, f); }
	fclose(f);
}
static int enfant_fini(int sig, void *d) {
	int st;
	if (waitpid(fils, &st, WNOHANG) == fils) {
		code = WIFEXITED(st) ? WEXITSTATUS(st) : 128 + WTERMSIG(st);
		wl_display_terminate(ecran);
	}
	return 0;
}
int main(int argc, char **argv) {
	if (argc < 3) return 2;
	dossier = argv[1];
	char run[1024];
	if (!realpath(dossier, run)) return 2;
	setenv("XDG_RUNTIME_DIR", run, 1);
	ecran = wl_display_create();
	const char *nom = wl_display_add_socket_auto(ecran);
	if (!nom) { perror("prise"); return 2; }
	wl_display_init_shm(ecran);
	wl_global_create(ecran, &wl_compositor_interface, 4, NULL, lie_compositeur);
	wl_global_create(ecran, &wl_subcompositor_interface, 1, NULL, lie_sous);
	wl_global_create(ecran, &xdg_wm_base_interface, 2, NULL, lie_wm);
	if ((script = getenv("CLAVIER"))) {
		struct xkb_context *x = xkb_context_new(0);
		struct xkb_rule_names noms = {.layout = "us"};
		struct xkb_keymap *k = xkb_keymap_new_from_names(x, &noms, 0);
		if (!k) { fprintf(stderr, "clavier : pas de disposition\n"); return 2; }
		keymap_texte = xkb_keymap_get_as_string(k, XKB_KEYMAP_FORMAT_TEXT_V1);
		wl_global_create(ecran, &wl_seat_interface, 5, NULL, lie_siege);
		minuterie = wl_event_loop_add_timer(wl_display_get_event_loop(ecran), joue, NULL);
		wl_event_source_timer_update(minuterie, 500);
	}
	wl_event_loop_add_signal(wl_display_get_event_loop(ecran), SIGCHLD, enfant_fini, NULL);
	char prise[1200];
	snprintf(prise, sizeof prise, "%s/%s", run, nom);
	setenv("WAYLAND_DISPLAY", prise, 1);
	fils = fork();
	if (!fils) {
		sigset_t m;
		sigemptyset(&m);
		sigprocmask(SIG_SETMASK, &m, NULL);
		execvp(argv[2], argv + 2);
		_exit(127);
	}
	wl_display_run(ecran);
	bmp("vue.bmp", 1);
	bmp("fenetre.bmp", 0);
	printf("bureau d'essai : %u images 3D, %u images de fenetre, code %d\n", images[1], images[0], code);
	return code;
}
