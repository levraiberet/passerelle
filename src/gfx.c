// Dessin logiciel : aplats, coins arrondis, traits lisses, texte FreeType avec cache de glyphes.
#include "bureau.h"
#include "gfx_boucles.h"
#include <ft2build.h>
#include FT_FREETYPE_H
#include FT_OUTLINE_H
#include FT_TRUETYPE_TABLES_H
#include FT_TRUETYPE_TAGS_H
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>

static uint32_t *px;
static int pw, ph;
static Rect clip;
int gfx_ui_scale = 68; // 64 : chasses exactes de Segoe UI (passerelle : les boites des .exe sont mesurees pour elle)
static FT_Library lib;
static FT_Face face[F_COUNT];

typedef struct { uint32_t cp; short font, size, left, top, w, h; float adv; uint8_t *a; bool color; } Glyph; // color : a contient des pixels ARGB premultiplies
#define CACHE 4096
static Glyph cache[CACHE];
static int cached;

bool gfx_mesure;
double gfx_temps[G_N];
typedef struct { double at; int i; } Chrono;
static inline void chrono_end(Chrono *c) { if (c->at) gfx_temps[c->i] += now() - c->at; }
#define CHRONO(n) Chrono chrono __attribute__((cleanup(chrono_end))) = {gfx_mesure ? now() : 0, n}

Rect intersect(Rect a, Rect b) {
	int x = imax(a.x, b.x), y = imax(a.y, b.y);
	return rect(x, y, imax(0, imin(a.x + a.w, b.x + b.w) - x), imax(0, imin(a.y + a.h, b.y + b.h) - y));
}
Rect unite(Rect a, Rect b) {
	if (empty(a)) return b;
	if (empty(b)) return a;
	int x = imin(a.x, b.x), y = imin(a.y, b.y);
	return rect(x, y, imax(a.x + a.w, b.x + b.w) - x, imax(a.y + a.h, b.y + b.h) - y);
}

// Icones deja dessinees (icones.py), projetees depuis le fichier : rien a calculer, partage avec le cache disque.
static const uint8_t *pics;
static size_t pics_size;
static void pics_open(const char *dir) {
	char p[256];
	snprintf(p, sizeof p, "%s/icones.bin", dir);
	int fd = open(p, O_RDONLY | O_CLOEXEC);
	struct stat s;
	if (fd >= 0 && !fstat(fd, &s) && s.st_size > 12) {
		const uint8_t *m = mmap(NULL, s.st_size, PROT_READ, MAP_PRIVATE, fd, 0);
		if (m != MAP_FAILED && !memcmp(m, "BICO", 4)) { pics = m; pics_size = s.st_size; }
	}
	if (fd >= 0) close(fd);
}
__attribute__((weak)) bool magasin_picture(const char *p, int cx, int cy, int size) { (void)p; (void)cx; (void)cy; (void)size; return false; }
bool picture(const char *name, int cx, int cy, int size) { // taille exacte seulement : 20, 28, 32, 40, 48, 64
	if (name && name[0] == '/') return magasin_picture(name, cx, cy, size);
	if (!pics || !name) return false;
	const uint32_t *h = (const uint32_t *)pics, *sz = h + 3;
	uint32_t n = h[1], k = h[2], all = 0, before = 0;
	int at = -1;
	for (uint32_t i = 0; i < k; i++) { if ((int)sz[i] == size) { at = i; before = all; } all += sz[i] * sz[i]; }
	const char *names = (const char *)(sz + k);
	const uint32_t *px0 = (const uint32_t *)(names + 16 * n);
	if (at < 0 || (size_t)((const uint8_t *)px0 - pics) + (size_t)n * all * 4 > pics_size) return false;
	for (uint32_t i = 0; i < n; i++) if (!strncmp(names + 16 * i, name, 16)) { blit(px0 + (size_t)i * all + before, size, size, cx - size / 2, cy - size / 2, true); return true; }
	return false;
}

bool gfx_init(const char *dir) {
	pics_open(dir);
	static const char *const files[F_COUNT] = {"ui.ttf", "ui-bold.ttf", "mono.ttf", "fluent.ttf"};
	if (FT_Init_FreeType(&lib)) return false;
	for (int i = 0; i < F_COUNT; i++) {
		char p[1200];
		snprintf(p, sizeof p, "%s/%s", dir, files[i]);
		if (FT_New_Face(lib, p, 0, &face[i])) { fprintf(stderr, "police illisible : %s\n", p); return false; }
	}
	return true;
}
void gfx_target(uint32_t *p, int w, int h) { px = p; pw = w; ph = h; clip = rect(0, 0, w, h); }
Rect gfx_clip(Rect r) { Rect old = clip; clip = intersect(clip, intersect(r, rect(0, 0, pw, ph))); return old; }
void gfx_unclip(Rect old) { clip = old; }

static inline uint32_t alpha(Color c) { uint32_t a = c >> 24; return a + (a >> 7); }
static inline void put(int x, int y, Color c, float cov) {
	if (cov <= 0) return;
	uint32_t a = (uint32_t)((cov > 1 ? 1 : cov) * alpha(c));
	px[y * pw + x] = mix(px[y * pw + x], c, a);
}

void blit(const uint32_t *s, int sw, int sh, int x, int y, bool al) {
	CHRONO(G_BLIT);
	Rect r = intersect(rect(x, y, sw, sh), clip);
	for (int j = r.y; j < r.y + r.h; j++) {
		const uint32_t *f = s + (size_t)(j - y) * sw + r.x - x;
		uint32_t *d = px + j * pw + r.x;
		if (!al) memcpy(d, f, r.w * 4);
		else b_pose(d, f, r.w);
	}
}
// Fond d'ecran : la demi-image est agrandie sur place, avec un grain fixe qui evite les bandes.
void gfx_wall(const uint8_t *small, int w, int h) {
	CHRONO(G_BLIT);
	// La somme d'une ligne source avec elle-meme sert aux lignes paires ; une ligne impaire est la demi-somme de deux
	// voisines (exacte : les valeurs sont paires). Chaque ligne source n'est preparee qu'une fois.
	static uint16_t src[2][(8192 + 2) * 4], mid[(8192 + 2) * 4];
	int have[2] = {-1, -1};
	Rect r = intersect(rect(0, 0, imin(w, 8192), h), clip);
	int sw = w / 2 + 2, end = r.x + r.w;
	for (int y = r.y; y < r.y + r.h; y++) {
		int i0 = r.x / 2, i1 = (end + 1) / 2;
		for (int k = y / 2; k <= (y + 1) / 2; k++)
			if (have[k & 1] != k) { const uint8_t *a = small + (size_t)k * sw * 3; b_fond_somme(src[k & 1], a, a, i0, i1); have[k & 1] = k; }
		const uint16_t *sum = src[(y / 2) & 1];
		if (y & 1) {
			const uint16_t *o = src[!((y / 2) & 1)];
			for (int i = i0 * 8; i < i1 * 8; i++) mid[i] = (sum[i] + o[i]) >> 1;
			sum = mid;
		}
		b_fond(px + (size_t)y * pw, sum, r.x, end, y * 668265263u);
	}
}
void blit_fade(const uint32_t *s, int sw, int sh, int x, int y, int rad, int a) {
	CHRONO(G_BLIT);
	Rect r = intersect(rect(x, y, sw, sh), clip);
	for (int j = r.y; j < r.y + r.h; j++) {
		const uint32_t *f = s + (size_t)(j - y) * sw - x;
		uint32_t *d = px + j * pw;
		int dy = imax(rad - (j - y), rad - (y + sh - 1 - j)), cut = 0;
		if (dy > 0) cut = rad - (int)sqrtf(imax(0, rad * rad - dy * dy)); // le coin ne recopie pas l'ancien fond
		int l = imax(r.x, x + cut), e = imin(r.x + r.w, x + sw - cut);
		if (e > l) b_fondu(d + l, f + l, e - l, a);
	}
}
void fill(Rect r, Color c) {
	CHRONO(G_FILL);
	r = intersect(r, clip);
	uint32_t a = alpha(c), v = c & 0xffffff;
	for (int y = r.y; y < r.y + r.h; y++) {
		uint32_t *p = px + y * pw + r.x;
		if (a == 256) for (int i = 0; i < r.w; i++) p[i] = v;
		else b_voile(p, r.w, v, a);
	}
}

void fill_round(Rect r, int rad, int corners, Color c) {
	rad = imin(rad, imin(r.w, r.h) / 2);
	if (rad <= 0) { fill(r, c); return; }
	fill(rect(r.x, r.y + rad, r.w, r.h - 2 * rad), c);
	fill(rect(r.x + rad, r.y, r.w - 2 * rad, rad), c);
	fill(rect(r.x + rad, r.y + r.h - rad, r.w - 2 * rad, rad), c);
	const Rect box[4] = {{r.x, r.y, rad, rad}, {r.x + r.w - rad, r.y, rad, rad},
		{r.x + r.w - rad, r.y + r.h - rad, rad, rad}, {r.x, r.y + r.h - rad, rad, rad}};
	for (int k = 0; k < 4; k++) {
		if (!(corners & (1 << k))) { fill(box[k], c); continue; }
		float cx = k == 0 || k == 3 ? r.x + rad : r.x + r.w - rad, cy = k < 2 ? r.y + rad : r.y + r.h - rad;
		Rect b = intersect(box[k], clip);
		for (int y = b.y; y < b.y + b.h; y++)
			for (int x = b.x; x < b.x + b.w; x++)
				put(x, y, c, rad + 0.5f - hypotf(x + 0.5f - cx, y + 0.5f - cy));
	}
}

void stroke_round(Rect r, int rad, Color c) {
	rad = imin(rad, imin(r.w, r.h) / 2);
	fill(rect(r.x + rad, r.y, r.w - 2 * rad, 1), c);
	fill(rect(r.x + rad, r.y + r.h - 1, r.w - 2 * rad, 1), c);
	fill(rect(r.x, r.y + rad, 1, r.h - 2 * rad), c);
	fill(rect(r.x + r.w - 1, r.y + rad, 1, r.h - 2 * rad), c);
	for (int k = 0; k < 4; k++) {
		bool left = k == 0 || k == 3, top = k < 2;
		float cx = left ? r.x + rad : r.x + r.w - rad, cy = top ? r.y + rad : r.y + r.h - rad;
		Rect b = intersect(rect(left ? r.x : r.x + r.w - rad, top ? r.y : r.y + r.h - rad, rad, rad), clip);
		for (int y = b.y; y < b.y + b.h; y++)
			for (int x = b.x; x < b.x + b.w; x++)
				put(x, y, c, 1 - fabsf(hypotf(x + 0.5f - cx, y + 0.5f - cy) - (rad - 0.5f)));
	}
}

// Ombre en plusieurs couches (contact net, puis halo large), portee vers le bas. La courbe est calculee
// une fois par (etendue, force) ; le coeur, que la fenetre recouvre, est saute.
void shadow(Rect r, int rad, int spread, int strength) {
	CHRONO(G_SHADOW);
	static uint16_t lut[2 * 64 + 2];
	static int of_spread = -1, of_strength;
	spread = iclamp(spread, 4, 64);
	if (spread != of_spread || strength != of_strength) {
		of_spread = spread; of_strength = strength;
		for (int i = 0; i <= 2 * spread; i++) {
			float t = 1 - i / (2.f * spread), c = fmaxf(0, 1 - i / 8.f);
			float a = 1 - (1 - 0.72f * t * t * t) * (1 - 0.35f * c * c);
			lut[i] = a * strength;
		}
	}
	int off = spread / 4;
	Rect s = rect(r.x, r.y + off, r.w, r.h);
	Rect b = intersect(rect(s.x - spread, s.y - spread, s.w + 2 * spread, s.h + 2 * spread), clip);
	// Le long des cotes, sous le coeur de la fenetre : les memes opacites a chaque ligne, calculees une fois.
	uint16_t left[64], right[64]; // left[i] : colonne s.x - spread + 1 + i ; right[i] : colonne s.x + s.w + i
	for (int i = 0; i < spread - 1; i++) { left[i] = lut[2 * (spread - 1 - i)]; right[i] = lut[2 * (i + 1)]; }
	int l0 = imax(b.x, s.x - spread + 1), l1 = imin(b.x + b.w, s.x), r0 = imax(b.x, s.x + s.w), r1 = imin(b.x + b.w, s.x + s.w + spread - 1);
	for (int y = b.y; y < b.y + b.h; y++) {
		int dy = imax(imax(s.y + rad - y, y - (s.y + s.h - 1 - rad)), 0);
		bool core = y >= r.y + rad && y < r.y + r.h - rad, covered = y >= r.y && y < r.y + r.h;
		uint32_t *row = px + y * pw;
		if (core && !dy && rad >= 0) {
			if (l1 > l0) b_ombre(row + l0, left + (l0 - (s.x - spread + 1)), l1 - l0);
			if (r1 > r0) b_ombre(row + r0, right + (r0 - (s.x + s.w)), r1 - r0);
			continue;
		}
		int mid = imax(b.x, s.x + rad), mid_end = imin(b.x + b.w, s.x + s.w - rad);
		for (int x = b.x; x < b.x + b.w; x++) {
			if (core && x >= r.x && x < r.x + r.w) { x = r.x + r.w - 1; continue; }
			if (x == mid && mid_end > mid) { // entre les coins : la meme opacite sur toute la ligne
				float d = dy - rad;
				if (!covered && d < spread) b_voile(row + mid, mid_end - mid, 0, lut[d <= 0 ? 0 : (int)(2 * d)]);
				x = mid_end - 1;
				continue;
			}
			int dx = imax(imax(s.x + rad - x, x - (s.x + s.w - 1 - rad)), 0);
			float d = (dx && dy ? sqrtf(dx * dx + dy * dy) : dx + dy) - rad;
			if (d >= spread) continue;
			row[x] = mix(row[x], 0, lut[d <= 0 ? 0 : (int)(2 * d)]);
		}
	}
}

// --- verre : le fond flou, agrandi a la volee --------------------------------------------------
static const uint32_t *mica;
static int mw, mh;
_Static_assert(MICA == 8, "b_verre suppose des carres de 8 points");
void gfx_mica(const uint32_t *small, int w, int h) { mica = small; mw = w; mh = h; }
void glass(Rect r, int rad, int corners) {
	CHRONO(G_GLASS);
	rad = imax(0, imin(rad, imin(r.w, r.h) / 2));
	Rect b = intersect(r, clip);
	if (empty(b) || !mica) return;
	for (int y = b.y; y < b.y + b.h; y++) {
		int fy = imax(0, y * 256 / MICA - 128), y0 = imin(fy >> 8, mh - 1), y1 = imin(y0 + 1, mh - 1);
		uint32_t wy = fy & 255;
		const uint32_t *a = mica + y0 * mw, *c = mica + y1 * mw;
		uint32_t *p = px + y * pw, left = 0, right = 0;
		int cell = -2;
		bool top = y < r.y + rad, bottom = y >= r.y + r.h - rad;
		// hors des coins, les carres entiers (x = 4 modulo 8) d'un coup
		int from = b.x, to = b.x + b.w;
		if (top || bottom) from = imax(from, r.x + rad), to = imin(to, r.x + r.w - rad);
		for (int x = b.x; x < b.x + b.w; x++) {
			if ((x & 7) == 4 && x >= from && x + 8 <= to && (x >> 3) + 1 < mw) {
				int k = x >> 3;
				b_verre(p + x, mix(a[k], c[k], wy), mix(a[k + 1], c[k + 1], wy));
				x += 7;
				continue;
			}
			int fx = imax(0, x * 256 / MICA - 128), x0 = imin(fx >> 8, mw - 1);
			if (x0 != cell) {
				cell = x0;
				int x1 = imin(x0 + 1, mw - 1);
				left = mix(a[x0], c[x0], wy); right = mix(a[x1], c[x1], wy);
			}
			uint32_t v = mix(left, right, fx & 255);
			if ((top || bottom) && (x < r.x + rad || x >= r.x + r.w - rad)) {
				bool l = x < r.x + rad;
				if (corners & (top ? l ? C_TL : C_TR : l ? C_BL : C_BR)) {
					float cx = l ? r.x + rad : r.x + r.w - rad, cy = top ? r.y + rad : r.y + r.h - rad;
					float cov = rad + 0.5f - hypotf(x + 0.5f - cx, y + 0.5f - cy);
					if (cov <= 0) continue;
					if (cov < 1) v = mix(p[x], v, cov * 256);
				}
			}
			p[x] = v;
		}
	}
}
void dim_round(Rect r, int rad, Color c, int a) { fill_round(r, rad, C_ALL, (c & 0xffffff) | (uint32_t)iclamp(a, 0, 255) << 24); }

void line(float x0, float y0, float x1, float y1, float w, Color c) {
	float m = w / 2 + 1, dx = x1 - x0, dy = y1 - y0, l2 = dx * dx + dy * dy;
	int bx = floorf(fminf(x0, x1) - m), by = floorf(fminf(y0, y1) - m);
	Rect b = intersect(rect(bx, by, ceilf(fmaxf(x0, x1) + m) - bx, ceilf(fmaxf(y0, y1) + m) - by), clip);
	for (int y = b.y; y < b.y + b.h; y++)
		for (int x = b.x; x < b.x + b.w; x++) {
			float ax = x + 0.5f - x0, ay = y + 0.5f - y0;
			float t = l2 > 0 ? (ax * dx + ay * dy) / l2 : 0;
			t = t < 0 ? 0 : t > 1 ? 1 : t;
			put(x, y, c, w / 2 + 0.5f - hypotf(ax - t * dx, ay - t * dy));
		}
}
void ring(float cx, float cy, float rad, float w, Color c) { // w <= 0 : disque plein
	int m = ceilf(rad + fabsf(w) + 1);
	Rect b = intersect(rect(cx - m, cy - m, 2 * m + 1, 2 * m + 1), clip);
	for (int y = b.y; y < b.y + b.h; y++)
		for (int x = b.x; x < b.x + b.w; x++) {
			float d = hypotf(x + 0.5f - cx, y + 0.5f - cy);
			put(x, y, c, w > 0 ? w / 2 + 0.5f - fabsf(d - rad) : rad + 0.5f - d);
		}
}

void ellipse(float cx, float cy, float rx, float ry, Color c) {
	int top = imax(clip.y, floorf(cy - ry)), end = imin(clip.y + clip.h, ceilf(cy + ry));
	for (int y = top; y < end; y++) {
		float v = (y + 0.5f - cy) / ry;
		if (v * v >= 1) continue;
		float h = rx * sqrtf(1 - v * v), a = cx - h, b = cx + h;
		int l = ceilf(a), r = floorf(b);
		fill(rect(l, y, r - l, 1), c);
		if (l - 1 >= clip.x && l - 1 < clip.x + clip.w) put(l - 1, y, c, l - a);
		if (r >= clip.x && r < clip.x + clip.w) put(r, y, c, b - r);
	}
}

uint32_t utf8_next(const char **s) {
	const unsigned char *p = (const unsigned char *)*s;
	uint32_t c = *p++;
	int n = c >= 0xf0 ? 3 : c >= 0xe0 ? 2 : c >= 0xc0 ? 1 : 0;
	if (n) c &= 0x3f >> n;
	else if (c >= 0x80) c = 0xfffd;
	while (n-- && (*p & 0xc0) == 0x80) c = c << 6 | (*p++ & 0x3f);
	*s = (const char *)p;
	return c;
}

// --- polices de repli ---------------------------------------------------------------------------
// Les polices Noto et DejaVu sont dans les logiciels du SSD. Rien n'est ouvert tant que les polices du
// bureau couvrent le texte ; sans elles, les caracteres inconnus restent des carres.
enum { S_EMOJI, S_SYM, S_SYM2, S_MATH, S_CJK, S_ARABE, S_HEBREU, S_THAI, S_DEVA, S_DEJAVU, S_CHEROKEE, S_CANADIEN, S_ETHIOPIEN, S_TIBETAIN, S_COPTE, S_YI, S_N };
static const char *const sec_file[S_N] = {
	"noto/NotoColorEmoji.ttf", "noto/NotoSansSymbols-Regular.ttf", "noto/NotoSansSymbols2-Regular.ttf", "noto/NotoSansMath-Regular.ttf",
	"noto/NotoSansCJK-Regular.ttc", "noto/NotoSansArabic-Regular.ttf", "noto/NotoSansHebrew-Regular.ttf", "noto/NotoSansThai-Regular.ttf",
	"noto/NotoSansDevanagari-Regular.ttf", "dejavu/DejaVuSans.ttf", "noto/NotoSansCherokee-Regular.ttf", "noto/NotoSansCanadianAboriginal-Regular.ttf",
	"noto/NotoSansEthiopic-Regular.ttf", "noto/NotoSerifTibetan-Regular.ttf", "noto/NotoSansCoptic-Regular.ttf", "noto/NotoSansYi-Regular.ttf"};
static FT_Face sec[S_N];
static char sec_tried[S_N];
static const char *sec_dir; // NULL : pas (encore) trouve
static double sec_next;     // prochaine recherche du dossier
static uint8_t *gsub;       // ligatures des emojis (suites ZWJ, teintes, drapeaux)
static size_t gsub_len;
__attribute__((weak)) void gfx_secours_absent(void) {}

static void cache_clear(void) {
	for (int k = 0; k < CACHE; k++) free(cache[k].a);
	memset(cache, 0, sizeof cache);
	cached = 0;
}
void gfx_secours_relire(void) { // les logiciels viennent d'etre montes : les carres gardes sont oublies
	sec_next = 0;
	memset(sec_tried, 0, sizeof sec_tried);
	cache_clear();
}
static bool sec_find(void) {
	if (sec_dir) return true;
	if (now() < sec_next) return false;
	sec_next = now() + 5;
	const char *env = getenv("BUREAU_SECOURS");
	const char *const dirs[] = {env, env ? NULL : "/atelier/usr/share/fonts", env ? NULL : "/run/beretos/logiciels/usr/share/fonts"};
	for (int i = 0; i < 3; i++) {
		char p[256];
		if (!dirs[i]) continue;
		snprintf(p, sizeof p, "%s/noto", dirs[i]);
		if (!access(p, R_OK)) { sec_dir = dirs[i]; return true; }
	}
	static bool asked;
	if (!asked) { asked = true; gfx_secours_absent(); } // le bureau monte les logiciels en arriere-plan
	return false;
}
static FT_Face sec_open(int i) {
	if (!sec_tried[i] && sec_find()) {
		sec_tried[i] = 1;
		char p[256];
		snprintf(p, sizeof p, "%s/%s", sec_dir, sec_file[i]);
		if (!sec[i] && FT_New_Face(lib, p, 0, &sec[i])) sec[i] = NULL;
	}
	return sec[i];
}
// Emojis en couleur par defaut hors du plan 1 (les autres demandent le selecteur U+FE0F).
static bool emoji_default(uint32_t c) {
	static const uint16_t r[][2] = {{0x231a, 0x231b}, {0x23e9, 0x23ec}, {0x23f0, 0x23f0}, {0x23f3, 0x23f3}, {0x25fd, 0x25fe}, {0x2614, 0x2615},
		{0x2648, 0x2653}, {0x267f, 0x267f}, {0x2693, 0x2693}, {0x26a1, 0x26a1}, {0x26aa, 0x26ab}, {0x26bd, 0x26be}, {0x26c4, 0x26c5}, {0x26ce, 0x26ce},
		{0x26d4, 0x26d4}, {0x26ea, 0x26ea}, {0x26f2, 0x26f3}, {0x26f5, 0x26f5}, {0x26fa, 0x26fa}, {0x26fd, 0x26fd}, {0x2705, 0x2705}, {0x270a, 0x270b},
		{0x2728, 0x2728}, {0x274c, 0x274c}, {0x274e, 0x274e}, {0x2753, 0x2755}, {0x2757, 0x2757}, {0x2795, 0x2797}, {0x27b0, 0x27b0}, {0x27bf, 0x27bf},
		{0x2b1b, 0x2b1c}, {0x2b50, 0x2b50}, {0x2b55, 0x2b55}};
	if (c >= 0x1f000 && c <= 0x1faff) return true;
	if (c < 0x231a || c > 0x2b55) return false;
	for (size_t i = 0; i < sizeof r / sizeof *r; i++) if (c >= r[i][0] && c <= r[i][1]) return true;
	return false;
}
// La police qui a ce caractere : d'abord celle de son bloc, puis toutes les autres.
static FT_Face fallback(uint32_t c) {
	int first = emoji_default(c) ? S_EMOJI : c >= 0x1d400 && c <= 0x1d7ff ? S_MATH : c >= 0x2e80 && (c < 0xa000 || (c >= 0xac00 && c < 0xd800) || (c >= 0xf900 && c < 0xfb00) || (c >= 0xff00 && c < 0xfff0) || c >= 0x20000) ? S_CJK
		: c >= 0x590 && c < 0x600 ? S_HEBREU : (c >= 0x600 && c < 0x780) || (c >= 0xfb50 && c < 0xfe00) || (c >= 0xfe70 && c < 0xff00) ? S_ARABE : c >= 0x900 && c < 0x980 ? S_DEVA
		: c >= 0xe00 && c < 0xe80 ? S_THAI : c >= 0x2000 && c < 0x2c00 ? S_SYM : S_DEJAVU;
	for (int i = -1; i < S_N; i++) {
		FT_Face f = sec_open(i < 0 ? first : i == S_EMOJI ? S_N - 1 : i); // les emojis en dernier : un symbole reste un symbole
		if (f && FT_Get_Char_Index(f, c)) return f;
	}
	FT_Face f = sec_open(S_EMOJI);
	return f && FT_Get_Char_Index(f, c) ? f : NULL;
}

// Ligatures de la table GSUB (type 4, ou 7 qui y renvoie) : FreeType ne compose pas lui-meme.
static uint32_t rd16(size_t o) { return o + 2 <= gsub_len ? gsub[o] << 8 | gsub[o + 1] : 0; }
static uint32_t rd32(size_t o) { return rd16(o) << 16 | rd16(o + 2); }
static int covered(size_t o, uint32_t g) {
	int n = rd16(o + 2);
	if (rd16(o) == 1) { for (int i = 0; i < n; i++) if (rd16(o + 4 + 2 * i) == g) return i; }
	else for (int i = 0; i < n; i++) {
		size_t r = o + 4 + 6 * i;
		if (g >= rd16(r) && g <= rd16(r + 2)) return rd16(r + 4) + g - rd16(r);
	}
	return -1;
}
static uint32_t ligature(const uint32_t *g, int n, int *used) { // la plus longue suite qui commence en g[0]
	uint32_t best = 0;
	*used = 1;
	size_t list = rd16(8);
	for (int l = 0, nl = rd16(list); l < nl; l++) {
		size_t look = list + rd16(list + 2 + 2 * l);
		int type = rd16(look);
		for (int s = 0, ns = rd16(look + 4); s < ns && (type == 4 || type == 7); s++) {
			size_t sub = look + rd16(look + 6 + 2 * s);
			if (type == 7) { if (rd16(sub + 2) != 4) break; sub += rd32(sub + 4); }
			int at = rd16(sub) == 1 ? covered(sub + rd16(sub + 2), g[0]) : -1;
			if (at < 0 || at >= (int)rd16(sub + 4)) continue;
			size_t set = sub + rd16(sub + 6 + 2 * at);
			for (int k = 0, nk = rd16(set); k < nk; k++) {
				size_t lig = set + rd16(set + 2 + 2 * k);
				int len = rd16(lig + 2), j = 1;
				if (len <= *used || len > n) continue;
				while (j < len && rd16(lig + 4 + 2 * (j - 1)) == g[j]) j++;
				if (j == len) { *used = len; best = rd16(lig); }
			}
		}
	}
	return best;
}

// --- suites de caracteres ----------------------------------------------------------------------
static bool ignorable(uint32_t c) { // sans dessin ni chasse : joints, selecteurs, marques de sens
	return (c >= 0x200b && c <= 0x200f) || (c >= 0x202a && c <= 0x202e) || (c >= 0x2060 && c <= 0x2069) || (c >= 0xfe00 && c <= 0xfe0f) || c == 0xfeff || (c >= 0xe0000 && c <= 0xe01ef);
}
static bool extends(uint32_t c) { // se colle au caractere precedent
	return c >= 0x300 && (ignorable(c) || c <= 0x36f || (c >= 0x591 && c <= 0x5c7 && c != 0x5be) || (c >= 0x64b && c <= 0x65f) || c == 0xe31 || (c >= 0xe34 && c <= 0xe3a) ||
		(c >= 0xe47 && c <= 0xe4e) || (c >= 0x1ab0 && c <= 0x1aff) || (c >= 0x1dc0 && c <= 0x1dff) || (c >= 0x20d0 && c <= 0x20ff) || c == 0x3099 || c == 0x309a ||
		(c >= 0xfe20 && c <= 0xfe2f) || (c >= 0x1f3fb && c <= 0x1f3ff));
}
static bool flag_half(uint32_t c) { return c >= 0x1f1e6 && c <= 0x1f1ff; }
const char *cluster_next(const char *s) { // fin du caractere affiche qui commence en s
	if (!*s) return s;
	uint32_t first = utf8_next(&s);
	for (bool paired = false; (unsigned char)*s >= 0xc0;) {
		const char *q = s;
		uint32_t c = utf8_next(&q);
		if (c == 0x200d) { s = q; if (*s) utf8_next(&s); }
		else if (extends(c)) s = q;
		else if (!paired && flag_half(first) && flag_half(c)) { s = q; paired = true; }
		else break;
	}
	return s;
}
size_t cluster_prev(const char *s, size_t i) { // debut du caractere affiche qui finit en i
	while (i) {
		do i--; while (i && (s[i] & 0xc0) == 0x80);
		if (!i) break;
		const char *p = s + i;
		uint32_t c = utf8_next(&p);
		size_t j = i;
		do j--; while (j && (s[j] & 0xc0) == 0x80);
		p = s + j;
		uint32_t before = utf8_next(&p);
		if (before == '\n') break;
		if (extends(c) || before == 0x200d) continue;
		if (flag_half(c) && flag_half(before)) { // les drapeaux vont par deux depuis le debut de la suite
			int halves = 0;
			for (size_t k = i; k;) {
				do k--; while (k && (s[k] & 0xc0) == 0x80);
				p = s + k;
				if (!flag_half(utf8_next(&p))) break;
				halves++;
			}
			if (halves & 1) continue;
		}
		break;
	}
	return i;
}
static int cp_cols(uint32_t c) { // colonnes d'une police a chasse fixe
	if (c < 0x300) return 1;
	if (extends(c) && !(c >= 0x1f3fb && c <= 0x1f3ff)) return 0;
	return (c >= 0x1100 && c <= 0x115f) || (c >= 0x2e80 && c <= 0xa4cf) || (c >= 0xac00 && c <= 0xd7a3) || (c >= 0xf900 && c <= 0xfaff) || (c >= 0xfe30 && c <= 0xfe4f) ||
		(c >= 0xff00 && c <= 0xff60) || (c >= 0xffe0 && c <= 0xffe6) || (c >= 0x20000 && c <= 0x3fffd) || emoji_default(c) ? 2 : 1;
}
int cluster_cols(const char *s) {
	uint32_t c = utf8_next(&s);
	if ((unsigned char)*s >= 0xc0 && utf8_next(&s) == 0xfe0f) return 2;
	return cp_cols(c);
}
#define SEQ 0x80000000u // cle du cache : glyphe de la police d'emojis, suite composee ou demandee en couleur
// Le prochain dessin : un point de code, ou un emoji compose. Sans rien a combiner, sort tout de suite.
static uint32_t next_key(const char **s) {
	const char *start = *s;
	uint32_t c = utf8_next(s);
	if ((unsigned char)**s < 0xe2 || c == '\n') return c; // suivi d'ASCII, de latin ou d'un accent : rien a composer
	const char *q = *s;
	uint32_t n = utf8_next(&q);
	if (n != 0xfe0f && n != 0x200d && n != 0x20e3 && !(n >= 0x1f3fb && n <= 0x1f3ff) && !(n >= 0xe0020 && n <= 0xe007f) && !(flag_half(c) && flag_half(n))) return c;
	FT_Face f = sec_open(S_EMOJI);
	if (!f) return c;
	uint32_t g[16];
	const char *end[16], *p = *s;
	int len = 1;
	g[0] = FT_Get_Char_Index(f, c); end[0] = p;
	const char *stop = cluster_next(start);
	while (p < stop && len < 16) {
		uint32_t d = utf8_next(&p);
		if (d == 0xfe0f) { end[len - 1] = p; continue; }
		g[len] = FT_Get_Char_Index(f, d); end[len++] = p;
	}
	if (!g[0]) return c;
	if (!gsub) {
		FT_ULong size = 0;
		if (!FT_Load_Sfnt_Table(f, FT_MAKE_TAG('G', 'S', 'U', 'B'), 0, NULL, &size) && (gsub = malloc(size))) {
			if (!FT_Load_Sfnt_Table(f, FT_MAKE_TAG('G', 'S', 'U', 'B'), 0, gsub, &size)) gsub_len = size;
		}
	}
	int used = 1;
	uint32_t lig = len > 1 && gsub_len ? ligature(g, len, &used) : 0;
	if (!lig && n != 0xfe0f && !emoji_default(c)) return c;
	*s = end[used - 1];
	return SEQ | (lig ? lig : g[0]);
}

// Emoji en couleur : l'image de la police (136 x 128 pour un corps de 109) est reduite par moyenne.
static void color_glyph(Glyph *g, FT_Face f, uint32_t gi, float room) {
	if (!f->num_fixed_sizes || FT_Select_Size(f, 0) || FT_Load_Glyph(f, gi, FT_LOAD_COLOR)) return;
	FT_GlyphSlot s = f->glyph;
	if (s->bitmap.pixel_mode != FT_PIXEL_MODE_BGRA || !s->bitmap.width || !s->bitmap.rows) return;
	float k = g->size / 109.f, adv = s->advance.x / 64.f;
	if (room > 0 && adv * k > room) k = room / adv;
	int w = imax(1, lroundf(s->bitmap.width * k)), h = imax(1, lroundf(s->bitmap.rows * k)), sw = s->bitmap.width, sh = s->bitmap.rows;
	uint32_t *o = malloc((size_t)w * h * 4);
	if (!o) return;
	for (int y = 0; y < h; y++) {
		int y0 = y * sh / h, y1 = imax(y0 + 1, (y + 1) * sh / h);
		for (int x = 0; x < w; x++) {
			int x0 = x * sw / w, x1 = imax(x0 + 1, (x + 1) * sw / w);
			unsigned sum[4] = {0}, n = (y1 - y0) * (x1 - x0);
			for (int j = y0; j < y1; j++) {
				const uint8_t *p = s->bitmap.buffer + j * s->bitmap.pitch + 4 * x0;
				for (int i = x0; i < x1; i++, p += 4) for (int c = 0; c < 4; c++) sum[c] += p[c];
			}
			o[y * w + x] = sum[0] / n | sum[1] / n << 8 | sum[2] / n << 16 | (uint32_t)(sum[3] / n) << 24;
		}
	}
	g->a = (uint8_t *)o; g->color = true;
	g->w = w; g->h = h;
	g->left = lroundf(s->bitmap_left * k + (room > 0 ? (room - adv * k) / 2 : 0)); g->top = lroundf(s->bitmap_top * k);
	g->adv = room > 0 ? room : adv * k;
}
// Aucune police n'a ce caractere : un carre, plutot qu'un vide ou rien ne dit qu'il manque quelque chose.
static bool blank(uint32_t c) { return ignorable(c) || extends(c) || c < 0xa1 || (c >= 0x2000 && c <= 0x200a) || c == 0x202f || c == 0x205f || c == 0x3000; }
static void box_glyph(Glyph *g, int size, float room) {
	int w = imax(4, size / 2), h = imax(5, size * 7 / 10);
	if (room > 0) w = imin(w, imax(3, (int)room - 2));
	if (!(g->a = calloc(w * h, 1))) return;
	for (int y = 0; y < h; y++)
		for (int x = 0; x < w; x++) if (!x || !y || x == w - 1 || y == h - 1) g->a[y * w + x] = 190;
	g->w = w; g->h = h; g->left = 1; g->top = h;
	g->adv = room > 0 ? room : w + 2;
}

static Glyph *get(int font, int size, uint32_t cp) {
	uint32_t h = (cp * 2654435761u) ^ (uint32_t)(size * 40503 + font * 9973);
	for (int i = 0;; i++) {
		Glyph *g = &cache[(h + i) % CACHE];
		if (g->adv && g->cp == cp && g->font == font && g->size == size) return g;
		if (g->adv) continue;
		if (cached >= CACHE * 3 / 4) { // plein : on repart de zero
			cache_clear();
			return get(font, size, cp);
		}
		bool thick = font == F_MONOB;
		if (thick) font = F_MONO;
		FT_Face f = face[font];
		uint32_t c = cp == 0xa0 ? ' ' : cp; // espace insecable : meme dessin
		uint32_t gi = 0;
		float room = 0; // police a chasse fixe : un caractere de repli tient dans ses colonnes
		bool other = false;
		if (cp & SEQ) { f = sec_open(S_EMOJI); gi = cp & ~SEQ; other = true; }
		else if (font != F_ICON) {
			if (font <= F_BOLD && !FT_Get_Char_Index(f, c)) f = face[F_MONO]; // fleches : absentes de Selawik
			if (c >= 0x80 && !(gi = FT_Get_Char_Index(f, c))) {
				if (ignorable(c)) f = NULL;
				else { FT_Face s = fallback(c); if (s) f = s, gi = FT_Get_Char_Index(s, c), other = true; }
			}
		}
		if (font == F_MONO && c >= 0x80) room = imax(1, cp & SEQ ? 2 : cp_cols(c)) * size * 0.6f;
		*g = (Glyph){.cp = cp, .font = thick ? F_MONOB : font, .size = size, .adv = f ? size / 2.f : 0.01f};
		cached++;
		if (!f) return g;
		if (!other && font != F_ICON && c >= 0x80 && !blank(c) && !FT_Get_Char_Index(f, c)) { box_glyph(g, size, room > 0 ? room : 0); return g; }
		if (other && FT_HAS_COLOR(f) && !FT_IS_SCALABLE(f)) { color_glyph(g, f, gi, room); return g; }
		bool scaled = font <= F_BOLD && !other; // Selawik est plus petite que son corps ne le dit
		if (scaled || (font <= F_BOLD && f == face[F_MONO])) FT_Set_Char_Size(f, 0, size * gfx_ui_scale, 72, 72);
		else FT_Set_Pixel_Sizes(f, 0, size);
		thick &= !other && !(c >= 0x2500 && c < 0x25a0); // filets et blocs : ils doivent se toucher, tels quels
		int load = (thick ? 0 : FT_LOAD_RENDER) | (font == F_ICON ? FT_LOAD_NO_HINTING : FT_LOAD_TARGET_LIGHT);
		if (FT_Load_Char(f, c, load)) return g;
		FT_GlyphSlot s = f->glyph;
		if (thick) { FT_Outline_EmboldenXY(&s->outline, size * 64 / 18, size * 64 / 40); if (FT_Render_Glyph(s, FT_RENDER_MODE_LIGHT)) return g; }
		float adv = s->linearHoriAdvance / 65536.f;
		if (room > 0 && adv > room) { // trop large pour ses colonnes : plus petit
			FT_Set_Pixel_Sizes(f, 0, imax(4, size * room / adv));
			if (FT_Load_Char(f, c, load)) return g;
			adv = s->linearHoriAdvance / 65536.f;
		}
		g->adv = adv > 0 ? adv : 0.01f;
		g->left = s->bitmap_left; g->top = s->bitmap_top;
		if (room > 0 && adv > 0) g->left += lroundf((room - adv) / 2), g->adv = room;
		g->w = s->bitmap.width; g->h = s->bitmap.rows;
		if (g->w && g->h && s->bitmap.pixel_mode == FT_PIXEL_MODE_GRAY && (g->a = malloc(g->w * g->h)))
			for (int y = 0; y < g->h; y++) memcpy(g->a + y * g->w, s->bitmap.buffer + y * s->bitmap.pitch, g->w);
		else g->w = g->h = 0;
		return g;
	}
}
static void ink(const Glyph *g, int x, int base, Color c) {
	CHRONO(G_TEXT);
	Rect r = rect(x + g->left, base - g->top, g->w, g->h), b = intersect(r, clip);
	uint32_t ca = alpha(c);
	if (g->color) { // ses propres couleurs ; la transparence demandee s'applique
		for (int y = b.y; y < b.y + b.h; y++) {
			const uint32_t *f = (const uint32_t *)g->a + (y - r.y) * g->w + (b.x - r.x);
			uint32_t *p = px + y * pw + b.x;
			for (int i = 0; i < b.w; i++) {
				uint32_t v = f[i], a = v >> 24;
				if (!a) continue;
				uint32_t solid = ((v & 0xff0000) / a * 255 & 0xff0000) | ((v & 0xff00) * 255 / a & 0xff00) | imin(255, (v & 0xff) * 255 / a);
				p[i] = mix(p[i], solid, (a + (a >> 7)) * ca >> 8);
			}
		}
		return;
	}
	for (int y = b.y; y < b.y + b.h; y++) {
		const uint8_t *a = g->a + (y - r.y) * g->w + (b.x - r.x);
		uint32_t *p = px + y * pw + b.x;
		b_encre(p, a, b.w, c, ca);
	}
}
void glyph(int font, int size, int x, int base, Color c, uint32_t cp) { ink(get(font, size, cp), x, base, c); }
void glyph_s(int font, int size, int x, int base, Color c, const char *s) { // le seul caractere affiche qui commence en s
	const char *e = cluster_next(s);
	float pen = x;
	while (s < e) {
		const Glyph *g = get(font, size, next_key(&s));
		ink(g, lroundf(pen), base, c);
		pen += g->adv;
	}
}

static float measure(int font, int size, const char *s) {
	float w = 0;
	while (*s) w += get(font, size, next_key(&s))->adv;
	return w;
}
int text_w(int font, int size, const char *s) { return ceilf(measure(font, size, s)); }
int text_at(int font, int size, int x, int base, Color c, const char *s) {
	float pen = x;
	while (*s) {
		const Glyph *g = get(font, size, next_key(&s));
		ink(g, lroundf(pen), base, c);
		pen += g->adv;
	}
	return ceilf(pen) - x;
}
void text(Rect r, int align, int font, int size, Color c, const char *s) {
	if (empty(intersect(r, clip))) return;
	int w = text_w(font, size, s), base = r.y + (r.h + lroundf(size * 0.727f)) / 2;
	if (w <= r.w) {
		text_at(font, size, align == LEFT ? r.x : align == RIGHT ? r.x + r.w - w : r.x + (r.w - w) / 2, base, c, s);
		return;
	}
	float room = r.w - get(font, size, 0x2026)->adv, pen = 0;
	while (*s) {
		const Glyph *g = get(font, size, next_key(&s));
		if (pen + g->adv > room) break;
		ink(g, r.x + lroundf(pen), base, c);
		pen += g->adv;
	}
	if (room >= 0) glyph(font, size, r.x + lroundf(pen), base, c, 0x2026);
}
