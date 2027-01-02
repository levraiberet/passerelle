// Bureau BeretOS : declarations communes.
#pragma once
#define _GNU_SOURCE
#include <math.h>
#include <poll.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

typedef struct { int x, y, w, h; } Rect;
typedef uint32_t Color; // 0xAARRGGBB, alpha non premultiplie

static inline int imin(int a, int b) { return a < b ? a : b; }
static inline int imax(int a, int b) { return a > b ? a : b; }
static inline int iclamp(int v, int a, int b) { return v < a ? a : v > b ? b : v; }
static inline Rect rect(int x, int y, int w, int h) { return (Rect){x, y, w, h}; }
static inline Rect inset(Rect r, int d) { return rect(r.x + d, r.y + d, r.w - 2 * d, r.h - 2 * d); }
static inline bool inside(Rect r, int x, int y) { return x >= r.x && y >= r.y && x < r.x + r.w && y < r.y + r.h; }
static inline bool empty(Rect r) { return r.w <= 0 || r.h <= 0; }
static inline bool same(Rect a, Rect b) { return a.x == b.x && a.y == b.y && a.w == b.w && a.h == b.h; }
Rect intersect(Rect a, Rect b);
Rect unite(Rect a, Rect b);

// --- gfx.c : dessin logiciel -------------------------------------------------
enum { F_REG, F_BOLD, F_MONO, F_ICON, F_COUNT, F_MONOB }; // F_MONOB : F_MONO epaissie, sans police de plus en memoire
extern int gfx_ui_scale; // taille des polices de l'interface, en 64e du corps demande
enum { LEFT, CENTER, RIGHT };
enum { C_TL = 1, C_TR = 2, C_BR = 4, C_BL = 8, C_ALL = 15 };
bool gfx_init(const char *fontdir);
void gfx_target(uint32_t *px, int w, int h);
Rect gfx_clip(Rect r);     // restreint la zone de dessin, renvoie l'ancienne
void gfx_unclip(Rect old);
void fill(Rect r, Color c);
void fill_round(Rect r, int radius, int corners, Color c);
void stroke_round(Rect r, int radius, Color c);
void shadow(Rect r, int radius, int spread, int alpha);
#define MICA 8 // le verre : le fond d'ecran flou et teinte, garde au 1/8
void gfx_mica(const uint32_t *small, int w, int h);
void glass(Rect r, int radius, int corners);
void dim_round(Rect r, int radius, Color c, int alpha); // aplat dont l'opacite est donnee a part (0 a 255)
void line(float x0, float y0, float x1, float y1, float width, Color c);
void ellipse(float cx, float cy, float rx, float ry, Color c);
void ring(float cx, float cy, float radius, float width, Color c);
int text_w(int font, int size, const char *s);
int text_at(int font, int size, int x, int baseline, Color c, const char *s);
void text(Rect r, int align, int font, int size, Color c, const char *s); // centre en hauteur, coupe si trop long
void gfx_wall(const uint8_t *small, int w, int h);
void blit_fade(const uint32_t *s, int sw, int sh, int x, int y, int rad, int a); // coins arrondis, opacite a (0 a 256)
void blit(const uint32_t *src, int sw, int sh, int x, int y, bool alpha); // alpha premultiplie
bool picture(const char *name, int cx, int cy, int size); // icone en couleur ; faux si absente
void glyph(int font, int size, int x, int baseline, Color c, uint32_t cp);
// Caracteres affiches (emoji compose, lettre et accents) : polices de repli ouvertes au premier besoin.
void glyph_s(int font, int size, int x, int baseline, Color c, const char *s);
const char *cluster_next(const char *s);
size_t cluster_prev(const char *s, size_t i);
int cluster_cols(const char *s); // 0, 1 ou 2 colonnes d'une police a chasse fixe
void gfx_secours_relire(void), gfx_secours_absent(void); // le second : a definir par qui sait monter les logiciels
uint32_t utf8_next(const char **s);

// --- theme.c -----------------------------------------------------------------
typedef struct {
	Color bar, surface, panel, hover, line;
	Color raised, pick, track, field; // bouton, option choisie, rail d'un segment, champ
	Color edge;                       // contour tres fin, translucide
	Color wall;                       // voile sombre derriere un dialogue (l'opacite se choisit a l'usage)
	Color text, dim, accent, on_accent, soft, warn, danger, on_danger;
	int shadow;
} Theme;
extern Theme T;
extern bool theme_light;
void theme_set(bool light); // un seul accent : gris
uint8_t *theme_paint(int w, int h); // peint le fond d'ecran de la teinte et du theme

enum Icon { I_START, I_MONITOR, I_BOX, I_LOG, I_TERM, I_SYSTEM, I_POWER, I_RESTART, I_SEARCH, I_TEMP, I_NET, I_MIN, I_MAX,
	I_RESTORE, I_CLOSE, I_CPU, I_MEM, I_DISK, I_LIST, I_FOLDER, I_FILE, I_EDIT, I_CALC, I_TUNE, I_BOLT, I_LEFT, I_RIGHT, I_UP, I_CAMERA, I_CHECK, I_GLOBE, I_VIM, I_CODE, I_APP, I_WIFI, I_SOUND, I_MUTE, I_IMAGE,
	I_CUT, I_COPY, I_PASTE, I_RENAME, I_TRASH, I_ADD, I_MOON, I_BACK, I_FORWARD, I_LEAF, I_RESTOREF, I_ARCHIVE, I_DOWN, I_MORE,
	I_OPEN, I_INFO, I_WARN, I_ERROR, I_SELALL, I_EYE, I_NEWDIR, I_NEWFILE, I_REDO, I_SAVE, I_PROPS, I_SORT, I_PIN, I_SHARE, I_PERSON, I_DEVICES, I_PAINT, I_APPS, I_CLOCK, I_SHIELD, I_SYNC, I_KEYBOARD, I_GPU, I_SERVICE, I_FOLD, I_MIC };
void icon(enum Icon i, int cx, int cy, int size, Color c);

// --- plat.c : ecran, clavier, souris ------------------------------------------
enum { M_SHIFT = 1, M_CTRL = 2, M_ALT = 4, M_SUPER = 8 };
typedef struct { int code; uint32_t sym; uint32_t cp; int mods; } Key;
enum { CUR_ARROW, CUR_H, CUR_V, CUR_D1, CUR_D2, CUR_TEXT, CUR_HAND, CUR_WAIT, CUR_CROSS, CUR_MOVE, CUR_NO, CUR_COUNT };
extern int W, H;
extern uint32_t *screen_px; // image composee, en memoire
bool plat_init(bool headless);
bool plat_open_display(void); // vrai si un ecran est actif (nouvelle taille dans W, H)
void plat_present(const Rect *damage, int n);
bool plat_ready(void);        // une nouvelle image peut etre envoyee
void plat_cursor(int kind);
void plat_cursor_image(const uint32_t *px, int w, int h, int hx, int hy); // 64x64 au plus
void plat_mods(uint32_t *down, uint32_t *latched, uint32_t *locked, uint32_t *group);
void plat_cursor_move(int x, int y);
void plat_power(bool on);
int plat_poll_fds(struct pollfd *p, int max);
void plat_handle(void);
void plat_layout(int index); // 0 AZERTY, 1 QWERTY
void plat_key_code(int code, bool down);
int plat_repeat_timeout(void);
void plat_repeat(void);
void plat_close(void);
bool plat_screen(void);       // un ecran est branche
void plat_virtual(int w, int h); // sans ecran : la taille voulue par le PC
void plat_text_mode(void);

// --- wm.c : fenetres, barre, menu ---------------------------------------------
typedef struct Win Win;
typedef struct App {
	const char *name, *words; // words : mots trouves par la recherche
	enum Icon icon;
	Color tile;
	int w, h, min_w, min_h;
	void (*open)(Win *);
	void (*draw)(Win *, Rect);
	void (*action)(Win *, int id, int arg);
	bool (*key)(Win *, Key);
	void (*wheel)(Win *, int);
	void (*tick)(Win *); // toutes les 2 s tant que la fenetre est visible
	void (*close)(Win *);
	bool (*closing)(Win *); // faux : la fenetre reste ouverte
	void (*mouse)(Win *, int x, int y, int what); // hors des zones cliquables
	int (*fd)(void);     // descripteur a surveiller, ou -1
	void (*readable)(void);
	const char *id;            // identifiant Wayland de ses fenetres
	const char *const *run;    // commande a lancer
	const char *img;           // icone en couleur (icones/<img>.svg)
	const char *term;          // programme a ouvrir dans le terminal
	void (*title)(Win *, Rect); // dessine dans la barre de titre, a gauche des boutons (onglets)
	const struct App *group;   // fenetre supplementaire d'une application : meme bouton dans la barre
} App;
typedef struct { Rect r; int id, arg; } Zone;
#define MAX_ZONES 420
struct Win {
	const App *app;
	Rect r, restore;
	bool open, min, max, full, bare, was_max; // bare : l'application dessine son propre cadre
	bool fixed;                      // boite de dialogue : ni redimensionnable ni agrandissable
	int desk;                        // bureau virtuel ; ailleurs, elle compte comme reduite
	bool kept_min, by_show;          // reduite avant de changer de bureau ; reduite par Win+D
	void *ext;                       // surface Wayland
	int scroll, scroll_max, focus;
	Zone zones[MAX_ZONES];
	int nzones;
};
enum { MS_DOWN, MS_MOVE, MS_UP, MS_RIGHT };
extern const App app_suivi, app_conteneurs, app_fichiers, app_terminal, app_editeur, app_calculatrice, app_journal, app_systeme, app_firefox, app_vim, app_emacs, app_python, app_reseau, app_visionneuse, app_magasin, app_capture, app_paint, app_horloge, app_pensebete, app_lecteur;
// Applications installees par le Magasin : relues quand le dossier change, pointeurs stables. Toutes ont .run et .id.
int magasin_apps(const App *const **liste);
bool magasin_picture(const char *chemin, int cx, int cy, int size);
void magasin_windows(const char *chemin); // .exe ou .msi ouvert depuis Fichiers : ouvrir ensuite le Magasin
void magasin_document(const char *id, const char *chemin); // ouvre avec cette application, ou propose de l'installer
bool magasin_installe(const char *id);
void wm_init(void);
void wm_resized(void);
void wm_frame(void);
void wm_tick(void);
void wm_readable(const struct pollfd *p, int n); // descripteurs des applications prets
void wm_motion(int x, int y);
void wm_button(int button, bool down);
void wm_wheel(int d);
void wm_wheel_fine(int d); // en 1/120 de cran
void wm_key(Key k, bool down);
void wm_damage(Rect r);
void wm_damage_app(const App *a);
void wm_damage_all(void);
void wm_launch(const App *a);
bool wm_visible(const App *a);
int wm_poll_fds(struct pollfd *p, int max);
bool wm_dirty(void);
void toast(enum Icon i, const char *title, const char *body);
void capture_start(void); // Outil Capture (app_capture.c)
bool lecteur_type(const char *name); // son ou video que le Lecteur multimedia sait lire (app_lecteur.c)
void lecteur_open(const char *path);
void toast_end(enum Icon i); // retire la notification de cette icone
bool shell_animating(void);
extern bool want_nap;
extern bool clip_secret; // la prochaine copie est un mot de passe : jamais dans l'historique
void clip_set(const char *s, size_t n);
const char *clip_get(void);
void wm_close(Win *w);            // ferme sans rappeler closing() : la question est deja posee
void editor_open(const char *path);
void fichiers_open(const char *path);     // comme un double-clic : dossier, document, archive, programme Windows
void fichiers_dir(const char *path);      // montre ce dossier
const char *fichiers_pic(const char *name, bool dir); // icone en couleur de ce type de fichier
#define RECENTS 6
int fichiers_recents(char out[RECENTS][1024]);        // derniers fichiers ouverts qui existent encore
void viewer_open(const char *path);
void terminal_run(const char *cmd);

// Elements d'interface : une zone declaree au dessin devient cliquable et accessible au clavier.
enum { B_NORMAL, B_PRIMARY, B_DANGER, B_GHOST };
bool ui_zone(Rect r, int id, int arg); // vrai si survolee
int ui_button(int x, int y, const char *label, int style, bool enabled, int id, int arg); // renvoie la largeur
int ui_button_w(const char *label);
bool ui_pressed(Rect r, int id, int arg);
int ui_segment(int x, int y, const char *const *labels, int n, int cur, int id);
bool ui_icon_button(Rect r, enum Icon i, bool enabled, int id, int arg);
void ui_field(Rect r, const char *hint, const char *value, bool focus, int id, int arg);
void ui_field_secret(Rect r, const char *hint, const char *value, bool focus, int id, int arg); // des points
extern char compte[32]; // nom affiche du compte (main.c), garde dans bureau.conf
bool field_key(char *s, size_t n, Key k); // vrai si la touche a servi
int utf8_put(char *out, uint32_t cp);
void app_tile(const App *a, int cx, int cy, int size);
void ui_scroll(Win *w, Rect view, int content_h);

// Boite de dialogue commune (ui.c) : une fenetre a part, sans application hote, quatre au plus.
// done(arg, ok) : ok est vrai pour le bouton principal, faux pour Annuler, Echap ou fermer. Renvoyer
// vrai ferme la boite ; faux la garde (le temps d'une installation, avec dialog_set).
typedef bool (*DialogDone)(void *arg, bool ok);
typedef struct {
	const char *title;
	const char *img;    // nom d'icone ou chemin .bico (48 px) ; NULL : le trait icon
	enum Icon icon;
	const char *text;   // coupe en lignes tout seul ; \n force un retour
	int progress;       // -1 : pas de barre ; 0 a 100 ; DIALOG_BUSY : en cours, duree inconnue
	const char *ok, *cancel; // NULL ou "" : pas de bouton
	DialogDone done;
	void *arg;
} Dialog;
#define DIALOG_BUSY (-2)
int dialog_open(const Dialog *d);  // un numero > 0, ou 0 s'il n'y a plus de place ; les textes sont copies
bool dialog_alive(int id);
void dialog_set(int id, const char *text, int progress, const char *ok, const char *cancel); // NULL : inchange
void dialog_close(int id);
#define BTN_H 32

// --- sys.c : mesures ----------------------------------------------------------
#define HIST 120
enum { S_CPU, S_MEM, S_TEMP, S_RX, S_TX, S_READ, S_WRITE, S_WATT, S_COUNT };
typedef struct {
	float h[S_COUNT][HIST]; // la plus recente en dernier
	int n;
	bool online; // une route vers Internet existe
	float core[32];
	int cores, mhz;
	long mem_total, mem_avail, swap_total, swap_free; // Kio
	double uptime;
	uint64_t disk_total, disk_used;
	char ip[48], ifc[32], disk[32], health[96], wifi[72], thermal[128], version[64], cpu_name[96];
} Sys;
extern Sys sys;
void sys_sample(void);
float sys_last(int series);
extern int power_mode; // 0 silencieux, 1 equilibre, 2 performance
void power_mode_set(int m);
extern bool power_elan;
void power_boost(void), power_launch(void); // geste de l'utilisateur : pleine vitesse un court instant
int power_timeout(void);
typedef struct { int pid; char name[40]; float cpu; long rss; uint64_t ticks; bool kernel; int ppid, sid, tty; float io; uint64_t iob; } Proc; // io : octets/s lus et ecrits
int sys_procs(Proc **out); // trie par processeur puis memoire
void fmt_pct(char *buf, size_t n, double v);
void fmt_bytes(char *buf, size_t n, double v);
int read_file(const char *path, char *buf, size_t n);

// --- son.c
extern int sound_volume, sound_want;
extern bool sound_mute, sound_mic;
bool sound_mic_there(void);
void sound_mic_set(bool on);
void sound_scan(void);
bool sound_on(void);
const char *sound_name(void);
void sound_set(int pct, bool mute);
void sound_next(void);

// --- job.c : commandes en arriere-plan -----------------------------------------
void job_run(const char *const argv[], void (*done)(char *out, int status, int arg), int arg);
void job_call(void (*fn)(void), void (*done)(char *out, int status, int arg), int arg); // fn dans un processus copie
int job_poll_fds(struct pollfd *p, int max);
void job_handle(void);

// --- distant.c : ecran et commandes depuis le PC ---------------------------------
void distant_init(void);
bool distant_on(void);
void distant_damage(const Rect *d, int n);
int distant_poll_fds(struct pollfd *p); // deux au plus
bool distant_handle(void);              // vrai si le client a agi
void distant_flush(void);
bool distant_ready(void);               // le client peut recevoir une image
int distant_timeout(void);
int distant_bridge(bool direct);

// --- main.c --------------------------------------------------------------------
extern bool kbd_us;
extern int sleep_min; // veille de l'ecran, en minutes (0 : jamais)
void config_save(void);
double now(void);
// Chronometre de gfx.c, allume seulement pendant une mesure (Super+Maj+M).
enum { G_FILL, G_SHADOW, G_GLASS, G_TEXT, G_BLIT, G_N };
extern bool gfx_mesure;
extern double gfx_temps[G_N];
