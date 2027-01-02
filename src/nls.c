// kernel32 et normaliz : langues (infos, dates, heures, nombres, monnaie), tri, majuscules, normalisation Unicode, pages de
// codes et fuseaux horaires. Les noms des jours et des mois viennent de langue.c (partage avec la bibliotheque C) ; le reste
// de nlstab.h (essais/nls_tables.py).
#include "noyau.h"
#include "vite.h"
#include "langue.h"
#include "nlstab.h"
#include "nlsplus.h"
#include <time.h>
#include <ctype.h>
#include <wctype.h>

typedef struct { uint16_t y, m, dow, d, h, min, s, ms; } SysTime;
WINAPI BOOL w_SystemTimeToFileTime(const SysTime *s, uint64_t *f);
WINAPI BOOL w_FileTimeToSystemTime(const uint64_t *f, SysTime *s);
WINAPI void w_GetLocalTime(SysTime *s);
#define FAIL(e) do { SETERR(e); return 0; } while (0)

static void u16_to_u8z(const wchar16 *w, char *b, size_t n) { // chaine entiere, coupee a la taille
	int k = u16_to_u8(w, wlen(w), b, n - 1);
	b[k > 0 && k < (int)n ? k : 0] = 0;
}

// --- langues --------------------------------------------------------------------------------------------------------------
// idx : rang dans nlstab.h (fr-FR, en-US, en-GB, de-DE, es-ES, it-IT, invariante) ; 7 a 12 : nlsplus.h (les autres reglages : en-US)
static const struct { const char *name; uint16_t lcid; uint8_t idx; } locales[] = {
	{"fr-FR", 0x40c, 0}, {"en-US", 0x409, 1}, {"en-GB", 0x809, 2}, {"de-DE", 0x407, 3}, {"es-ES", 0xc0a, 4}, {"it-IT", 0x410, 5}, {"", 0x7f, 6},
	{"pt-BR", 0x416, 7}, {"nl-NL", 0x413, 8}, {"pl-PL", 0x415, 9}, {"ja-JP", 0x411, 10}, {"zh-CN", 0x804, 11}, {"ru-RU", 0x419, 12},
	{"fr-CA", 0xc0c, 0}, {"fr-BE", 0x80c, 0}, {"fr-CH", 0x100c, 0}, {"en-AU", 0xc09, 2}, {"en-CA", 0x1009, 1}, {"en-IE", 0x1809, 2}, {"de-AT", 0xc07, 3}, {"de-CH", 0x807, 3}, {"es-MX", 0x80a, 4},
	{"zh-TW", 0x404, 1}, {"ko-KR", 0x412, 1}, {"pt-PT", 0x816, 7},
	{"sv-SE", 0x41d, 1}, {"da-DK", 0x406, 1}, {"nb-NO", 0x414, 1}, {"fi-FI", 0x40b, 1}, {"cs-CZ", 0x405, 1}, {"hu-HU", 0x40e, 1}, {"el-GR", 0x408, 1}, {"tr-TR", 0x41f, 1}, {"he-IL", 0x40d, 1}, {"ar-SA", 0x401, 1}, {"uk-UA", 0x422, 1}};
#define NL ((int)(sizeof locales / sizeof *locales))
static __thread uint32_t thread_lcid; // 0 : celle de l'utilisateur
static int user_row(void) {
	static int r = -1;
	if (r < 0) {
		const char *n = langue_systeme();
		int i = 0;
		while (i < NL && strcmp(locales[i].name, n)) i++;
		r = i < NL ? i : 1;
	}
	return r;
}
uint16_t nls_user_lcid(void) { return locales[user_row()].lcid; }
static int by_lcid(uint32_t l) { // rang dans locales ; -1 : inconnu
	l &= 0xfffff;
	if (!l || l == 0x400 || l == 0x800 || l == 0xc00 || l == 0x1000) return user_row();
	for (int i = 0; i < NL; i++) if (locales[i].lcid == (l & 0xffff)) return i;
	for (int i = 0; i < NL; i++) if ((locales[i].lcid & 0x3ff) == (l & 0x3ff)) return i;
	return -1;
}
// Nom de langue : NULL (utilisateur), « !x-sys-default-locale », « » (invariante), « fr », « fr-FR »...
static int by_name(const wchar16 *w) {
	if (!w || w[0] == '!') return user_row();
	char n[86];
	int k = 0;
	for (; w[k] && k < 85; k++) { if (w[k] > 127) return -1; n[k] = w[k] == '_' ? '-' : w[k]; }
	n[k] = 0;
	if (!k) return 6;
	for (int i = 0; i < NL; i++) if (!strcasecmp(n, locales[i].name)) return i;
	size_t l = strcspn(n, "-");
	if (l < 2 || l > 3 || k >= 85) return -1;
	for (size_t i = 0; i < l; i++) if (!isalpha((uint8_t)n[i])) return -1;
	for (int i = 0; i < NL; i++) if (locales[i].name[0] && !strncasecmp(n, locales[i].name, l) && locales[i].name[l] == '-') return i;
	return 1;
}
static int data(int row) { return row < 0 ? 1 : locales[row].idx; }
static const Langue *lang(int idx) {
	char c[64];
	return idx == 6 ? &langue_c : langue_trouver(locales[idx].name, c, sizeof c);
}
static const char *raw(int idx, unsigned type) {
	if (idx >= 7) {
		for (size_t i = 0; i < sizeof uplus / sizeof *uplus; i++) if (uplus[i].type == type) return uplus[i].v[idx - 7];
		idx = 1;
	}
	for (size_t i = 0; i < sizeof uinfo / sizeof *uinfo; i++) if (uinfo[i].type == type) return uinfo[i].v[idx];
	return NULL;
}
static const char *info(int idx, unsigned type) {
	const Langue *l = lang(idx);
	if (type >= 0x2a && type <= 0x30) return l->jours[7 + (type - 0x2a + 1) % 7];
	if (type >= 0x31 && type <= 0x37) return l->jours[(type - 0x31 + 1) % 7];
	if (type >= 0x38 && type <= 0x43) return l->mois[12 + type - 0x38];
	if (type >= 0x44 && type <= 0x4f) return l->mois[type - 0x44];
	if (type >= 0x61 && type <= 0x66) { // jours tres courts, du mardi au dimanche (le lundi est releve)
		static const char *const d[13][6] = {{"ma", "me", "je", "ve", "sa", "di"}, {"Tu", "We", "Th", "Fr", "Sa", "Su"}, {"Tu", "We", "Th", "Fr", "Sa", "Su"},
			{"Di", "Mi", "Do", "Fr", "Sa", "So"}, {"M", "X", "J", "V", "S", "D"}, {"ma", "me", "gi", "ve", "sa", "do"}, {"Tu", "We", "Th", "Fr", "Sa", "Su"},
			{"ter", "qua", "qui", "sex", "sáb", "dom"}, {"di", "wo", "do", "vr", "za", "zo"}, {"wt", "śr", "cz", "pt", "so", "ni"},
			{"火", "水", "木", "金", "土", "日"}, {"二", "三", "四", "五", "六", "日"}, {"вт", "ср", "чт", "пт", "сб", "вс"}};
		return d[idx][type - 0x61];
	}
	if (type == 0x100f) return "";
	return raw(idx, type);
}
static int out8(const char *s, wchar16 *b, int n) { // texte et zero final ; n 0 : taille voulue
	int need = u8_to_u16(s, strlen(s), NULL, 0) + 1;
	if (!n) return need;
	if (n < 0) FAIL(87);
	if (need > n) FAIL(122);
	u8_to_u16(s, strlen(s), b, n);
	b[need - 1] = 0;
	return need;
}
static int locale_info(int idx, DWORD type, wchar16 *b, int n) {
	unsigned t = type & 0xffff;
	const char *s = info(idx, t);
	if (!s) FAIL(1004);
	if (type & 0x20000000) { // LOCALE_RETURN_NUMBER
		if (!n) return 2;
		if (n < 2) FAIL(122);
		uint32_t v = strtoul(s, NULL, t == 1 || t == 9 ? 16 : 10);
		memcpy(b, &v, 4);
		return 2;
	}
	return out8(s, b, n);
}
W(int, GetLocaleInfoW, DWORD loc, DWORD type, wchar16 *b, int n) { int r = by_lcid(loc); if (r < 0) FAIL(87); return locale_info(data(r), type, b, n); }
W(int, GetLocaleInfoEx, const wchar16 *loc, DWORD type, wchar16 *b, int n) { int r = by_name(loc); if (r < 0) FAIL(87); return locale_info(data(r), type, b, n); }
W(int, GetLocaleInfoA, DWORD loc, DWORD type, char *b, int n) {
	wchar16 w[128];
	int r = w_GetLocaleInfoW(loc, type, w, 128);
	if (!r) return 0;
	if (type & 0x20000000) { if (!n) return 4; if (n < 4) FAIL(122); memcpy(b, w, 4); return 4; }
	int need = u16_to_u8(w, -1, NULL, 0);
	if (!need || w[0] == 0) need = 1;
	else need = u16_to_u8(w, wlen(w), NULL, 0) + 1;
	if (!n) return need;
	if (need > n) FAIL(122);
	u16_to_u8(w, wlen(w), b, n);
	b[need - 1] = 0;
	return need;
}
W(DWORD, GetUserDefaultLCID, void) { return nls_user_lcid(); }
W(DWORD, GetSystemDefaultLCID, void) { return nls_user_lcid(); }
W(DWORD, GetThreadLocale, void) { return thread_lcid ? thread_lcid : nls_user_lcid(); }
W(BOOL, SetThreadLocale, DWORD l) { if (by_lcid(l) < 0) FAIL(87); thread_lcid = l & 0xffff; return 1; }
W(uint16_t, GetUserDefaultLangID, void) { return nls_user_lcid(); }
W(uint16_t, GetSystemDefaultLangID, void) { return nls_user_lcid(); }
W(uint16_t, GetUserDefaultUILanguage, void) { return nls_user_lcid(); }
W(uint16_t, GetSystemDefaultUILanguage, void) { return nls_user_lcid(); }
W(uint16_t, GetThreadUILanguage, void) { return nls_user_lcid(); }
W(uint16_t, SetThreadUILanguage, uint16_t l) { return l ? l : nls_user_lcid(); }
// Liste des langues de l'interface : "fr-FR" (ou "040C" en numero), terminee par deux zeros.
static BOOL ui_languages(DWORD flags, DWORD *count, wchar16 *b, DWORD *size) {
	char num[8];
	snprintf(num, sizeof num, "%04X", nls_user_lcid());
	const char *s = flags & 4 ? num : locales[user_row()].name;
	DWORD need = strlen(s) + 2;
	if (count) *count = 1;
	if (!size) return 0;
	if (b && *size && *size < need) { *size = need; SETERR(122); return 0; }
	if (b && *size) { u8_to_u16(s, -1, b, *size); b[need - 1] = 0; }
	*size = need;
	return 1;
}
W(BOOL, GetThreadPreferredUILanguages, DWORD f, DWORD *n, wchar16 *b, DWORD *size) { return ui_languages(f, n, b, size); }
W(BOOL, GetUserPreferredUILanguages, DWORD f, DWORD *n, wchar16 *b, DWORD *size) { return ui_languages(f, n, b, size); }
W(BOOL, GetSystemPreferredUILanguages, DWORD f, DWORD *n, wchar16 *b, DWORD *size) { return ui_languages(f, n, b, size); }
W(BOOL, GetProcessPreferredUILanguages, DWORD f, DWORD *n, wchar16 *b, DWORD *size) { return ui_languages(f, n, b, size); }
W(BOOL, SetThreadPreferredUILanguages, DWORD f, const wchar16 *l, DWORD *n) { if (n) *n = 1; return 1; }
W(BOOL, SetProcessPreferredUILanguages, DWORD f, const wchar16 *l, DWORD *n) { if (n) *n = 1; return 1; }
W(BOOL, IsValidLocale, DWORD l, DWORD f) { return by_lcid(l) >= 0; }
W(BOOL, IsValidLocaleName, const wchar16 *n) { return !n ? 0 : by_name(n) >= 0; }
W(int, GetUserDefaultLocaleName, wchar16 *b, int n) { return out8(locales[user_row()].name, b, n); }
ALIAS(GetSystemDefaultLocaleName, w_GetUserDefaultLocaleName)
void nls_registre(void (*def)(const char *, const char *, const char *)) {
	static const struct { const char *nom; unsigned type; } v[] = {{"sDecimal", 0xe}, {"sThousand", 0xf}, {"sList", 0xc}, {"sShortDate", 0x1f}, {"sTimeFormat", 0x1003}};
	def("HKCU\\Control Panel\\International", "LocaleName", locales[user_row()].name);
	for (size_t i = 0; i < sizeof v / sizeof *v; i++) def("HKCU\\Control Panel\\International", v[i].nom, info(data(user_row()), v[i].type));
}
W(int, LCIDToLocaleName, DWORD l, wchar16 *b, int n, DWORD f) { int r = by_lcid(l); if (r < 0) FAIL(87); return out8(locales[r].name, b, n); }
W(DWORD, LocaleNameToLCID, const wchar16 *n, DWORD f) {
	int r = by_name(n);
	if (r < 0) FAIL(87);
	if (n && *n) { // une langue connue seulement par son nom general n'a pas de numero a elle
		char a[86];
		u16_to_u8z(n, a, sizeof a);
		if (strlen(a) > 3 && strcasecmp(a, locales[r].name)) return 0x1000;
	}
	return locales[r].lcid;
}
W(BOOL, EnumSystemLocalesW, void *fn, DWORD f) { return 1; }

// --- dates et heures ------------------------------------------------------------------------------------------------------
typedef struct { char t[512]; int n; } Text;
static void put(Text *t, const char *s) { size_t k = strlen(s); if (t->n + k < sizeof t->t - 1) { memcpy(t->t + t->n, s, k); t->n += k; t->t[t->n] = 0; } }
static void putn(Text *t, int v, int width) { char b[16]; snprintf(b, sizeof b, "%0*d", width, v); put(t, b); }
// Decoupage d'un format : un champ (lettre repetee) ou un texte fixe.
typedef struct { char c; int n; char lit[64]; } Tok;
static int tokens(const char *f, const char *fields, Tok *k, int max) {
	int n = 0;
	while (*f && n < max) {
		Tok *t = &k[n];
		if (strchr(fields, *f)) {
			t->c = *f;
			t->n = 0;
			while (*f == t->c) f++, t->n++;
			n++;
			continue;
		}
		t->c = 0;
		int m = 0;
		if (*f == '\'') {
			f++;
			while (*f && m < 62) {
				if (*f == '\'') { if (f[1] != '\'') { f++; break; } f++; }
				t->lit[m++] = *f++;
			}
		} else t->lit[m++] = *f++;
		t->lit[m] = 0;
		n++;
	}
	return n;
}
static const char *const eras[] = {"ap. J.-C.", "A.D.", "A.D.", "n. Chr.", "d. C.", "d.C.", "A.D.", "d.C.", "n.Chr.", "n.e.", "西暦", "公元", "н. э."};
static void date_text(Text *o, int idx, const SysTime *s, int dow, const char *fmt) {
	const Langue *l = lang(idx);
	Tok k[64];
	int n = tokens(fmt, "dMyg", k, 64);
	for (int i = 0; i < n; i++) {
		Tok *t = &k[i];
		switch (t->c) {
		case 0: put(o, t->lit); break;
		case 'd': if (t->n < 3) putn(o, s->d, t->n); else put(o, l->jours[(t->n > 3) * 7 + dow]); break;
		case 'M': if (t->n < 3) putn(o, s->m, t->n); else put(o, l->mois[(t->n > 3) * 12 + s->m - 1]); break;
		case 'y': if (t->n < 3) putn(o, s->y % 100, t->n); else putn(o, s->y, 4); break;
		case 'g': put(o, eras[idx]); break;
		}
	}
}
static void drop(Tok *k, int *n, int i) { // retire le champ i et le texte qui le lie au reste
	int a = i, b = i;
	while (a > 0 && !k[a - 1].c) a--;
	if (!a) while (b + 1 < *n && !k[b + 1].c) b++;
	memmove(k + a, k + b + 1, (*n - b - 1) * sizeof *k);
	*n -= b - a + 1;
}
static void time_text(Text *o, int idx, const SysTime *s, const char *fmt, DWORD flags) {
	Tok k[64];
	int n = tokens(fmt, "hHmst", k, 64);
	const char *mark = info(idx, s->h < 12 ? 0x28 : 0x29);
	for (int i = n - 1; i >= 0; i--) {
		char c = i < n ? k[i].c : 0;
		if (!c) continue;
		if ((c == 's' && flags & 3) || (c == 'm' && flags & 1) || (c == 't' && (flags & 4 || !*mark))) { drop(k, &n, i); i = i > n ? n : i; }
	}
	for (int i = 0; i < n; i++) {
		Tok *t = &k[i];
		int w = t->n > 2 ? 2 : t->n;
		switch (t->c) {
		case 0: put(o, t->lit); break;
		case 'h': if (flags & 8) putn(o, s->h, w); else putn(o, s->h % 12 ? s->h % 12 : 12, w); break;
		case 'H': putn(o, s->h, w); break;
		case 'm': putn(o, s->min, w); break;
		case 's': putn(o, s->s, w); break;
		case 't': { char m[16]; snprintf(m, sizeof m, "%s", mark); if (t->n == 1 && *m) m[1] = 0; put(o, m); break; }
		}
	}
}
static int weekday(int y, int m, int d) {
	static const int t[] = {0, 3, 2, 5, 0, 3, 5, 1, 4, 6, 2, 4};
	y -= m < 3;
	return (y + y / 4 - y / 100 + y / 400 + t[m - 1] + d) % 7;
}
static bool date_ok(const SysTime *s) {
	static const int len[] = {31, 29, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
	return s->y >= 1601 && s->y <= 30827 && s->m >= 1 && s->m <= 12 && s->d >= 1 && s->d <= len[s->m - 1] && (s->m != 2 || s->d < 29 || (!(s->y % 4) && (s->y % 100 || !(s->y % 400))));
}
static int copy_text(const Text *t, wchar16 *b, int n) { return out8(t->t, b, n); }
static int date_format(int idx, DWORD f, const SysTime *s, const wchar16 *fmt, wchar16 *b, int n) {
	SysTime now;
	if (!s) { w_GetLocalTime(&now); s = &now; }
	else if (!date_ok(s)) FAIL(87);
	if (fmt && f & (1 | 2 | 8 | 0x80 | 0x80000000)) FAIL(1004);
	if (f & 0x80 || (!!(f & 1) + !!(f & 2) + !!(f & 8)) > 1) FAIL(1004);
	char pic[512];
	if (fmt) u16_to_u8z(fmt, pic, sizeof pic);
	else snprintf(pic, sizeof pic, "%s", info(idx, f & 2 ? 0x20 : f & 8 ? 0x1006 : 0x1f));
	Text o = {.n = 0};
	date_text(&o, idx, s, weekday(s->y, s->m, s->d), pic);
	return copy_text(&o, b, n);
}
static int time_format(int idx, DWORD f, const SysTime *s, const wchar16 *fmt, wchar16 *b, int n) {
	SysTime now;
	if (!s) { w_GetLocalTime(&now); s = &now; }
	else if (s->h > 23 || s->min > 59 || s->s > 59) FAIL(87);
	if (fmt && f & 0x80000000) FAIL(1004);
	char pic[512];
	if (fmt) u16_to_u8z(fmt, pic, sizeof pic);
	else {
		snprintf(pic, sizeof pic, "%s", info(idx, 0x1003));
		if (f & 8) for (char *c = pic; *c; c++) if (*c == 'h') *c = 'H';
	}
	Text o = {.n = 0};
	time_text(&o, idx, s, pic, f & 15);
	return copy_text(&o, b, n);
}
W(int, GetDateFormatW, DWORD l, DWORD f, const SysTime *s, const wchar16 *fmt, wchar16 *b, int n) { int r = by_lcid(l); if (r < 0) FAIL(87); return date_format(data(r), f, s, fmt, b, n); }
W(int, GetDateFormatEx, const wchar16 *l, DWORD f, const SysTime *s, const wchar16 *fmt, wchar16 *b, int n, const wchar16 *cal) { int r = by_name(l); if (r < 0) FAIL(87); return date_format(data(r), f, s, fmt, b, n); }
W(int, GetTimeFormatW, DWORD l, DWORD f, const SysTime *s, const wchar16 *fmt, wchar16 *b, int n) { int r = by_lcid(l); if (r < 0) FAIL(87); return time_format(data(r), f, s, fmt, b, n); }
W(int, GetTimeFormatEx, const wchar16 *l, DWORD f, const SysTime *s, const wchar16 *fmt, wchar16 *b, int n) { int r = by_name(l); if (r < 0) FAIL(87); return time_format(data(r), f, s, fmt, b, n); }
static int out_a8(const wchar16 *w, int r, char *b, int n) {
	if (!r) return 0;
	int need = u16_to_u8(w, r - 1, NULL, 0) + 1;
	if (r == 1) need = 1;
	if (!n) return need;
	if (need > n) FAIL(122);
	u16_to_u8(w, r - 1, b, n);
	b[need - 1] = 0;
	return need;
}
W(int, GetDateFormatA, DWORD l, DWORD f, const SysTime *s, const char *fmt, char *b, int n) {
	wchar16 w[512], pic[256];
	if (fmt) u8_to_u16(fmt, -1, pic, 255);
	return out_a8(w, w_GetDateFormatW(l, f, s, fmt ? pic : NULL, w, 512), b, n);
}
W(int, GetTimeFormatA, DWORD l, DWORD f, const SysTime *s, const char *fmt, char *b, int n) {
	wchar16 w[512], pic[256];
	if (fmt) u8_to_u16(fmt, -1, pic, 255);
	return out_a8(w, w_GetTimeFormatW(l, f, s, fmt ? pic : NULL, w, 512), b, n);
}
// Pour oleaut32 : date courte et heure dans la langue demandee.
void nls_date_string(uint32_t lcid, const void *st, bool day, bool clock, char *out, size_t n) {
	const SysTime *s = st;
	int idx = data(by_lcid(lcid));
	Text o = {.n = 0};
	if (day) date_text(&o, idx, s, weekday(s->y, s->m, s->d), info(idx, 0x1f));
	if (clock) { if (day) put(&o, " "); time_text(&o, idx, s, info(idx, 0x1003), 0); }
	snprintf(out, n, "%s", o.t);
}

// --- nombres et monnaie ---------------------------------------------------------------------------------------------------
typedef struct { unsigned digits, zero, grouping; const wchar16 *dec, *thou; unsigned neg; } NumFmt;
typedef struct { unsigned digits, zero, grouping; const wchar16 *dec, *thou; unsigned neg, pos; const wchar16 *symbol; } CurFmt;
// Nombre ecrit (« -123.45 ») arrondi a « digits » decimales, groupe et separe ; *minus : negatif non nul.
static bool digits_of(const wchar16 *v, unsigned digits, unsigned zero, unsigned grouping, const char *dec, const char *thou, Text *o, bool *minus) {
	if (!v) return false;
	bool neg = *v == '-';
	if (neg) v++;
	char d[600];
	int ni = 0, n = 0;
	bool dot = false;
	d[n++] = '0'; // retenue possible
	for (; *v; v++) {
		if (*v == '.') { if (dot) return false; dot = true; ni = n; }
		else if (*v >= '0' && *v <= '9' && n < 500) d[n++] = *v;
		else return false;
	}
	if (!dot) ni = n;
	int end = ni + (int)digits;
	while (n <= end) d[n++] = '0';
	if (d[end] >= '5') for (int i = end - 1; i >= 0; i--) { if (d[i] == '9') { d[i] = '0'; continue; } d[i]++; break; }
	int first = 0;
	while (first < ni && d[first] == '0') first++;
	*minus = false;
	for (int i = first; i < end; i++) if (d[i] != '0') *minus = neg;
	// groupes : « 3 » se repete, « 30 » une seule fois, « 32 » puis des 2
	int sizes[10], ns = 0;
	bool repeat = true;
	char g[16];
	snprintf(g, sizeof g, "%u", grouping);
	for (char *c = g; *c && ns < 9; c++) { if (*c == '0') { repeat = false; break; } sizes[ns++] = *c - '0'; }
	int cut[500] = {0};
	for (int pos = ni, i = 0; ns;) {
		if (i >= ns) { if (!repeat) break; i = ns - 1; }
		pos -= sizes[i++];
		if (pos <= first) break;
		cut[pos] = 1;
	}
	if (first == ni) { if (zero || !digits) put(o, "0"); }
	for (int i = first; i < ni; i++) {
		if (cut[i]) put(o, thou);
		char c[2] = {d[i], 0};
		put(o, c);
	}
	if (digits) {
		put(o, dec);
		for (int i = ni; i < end; i++) { char c[2] = {d[i], 0}; put(o, c); }
	}
	return true;
}
static void pattern(Text *o, const char *p, const char *num, const char *sym) { // « n » : le nombre, « $ » : le symbole
	for (; *p; p++) {
		char c[2] = {*p, 0};
		put(o, *p == 'n' ? num : *p == '$' ? sym : c);
	}
}
static const char *const num_neg[] = {"(n)", "-n", "- n", "n-", "n -"};
static const char *const cur_neg[] = {"($n)", "-$n", "$-n", "$n-", "(n$)", "-n$", "n-$", "n$-", "-n $", "-$ n", "n $-", "$ n-", "$ -n", "n- $", "($ n)", "(n $)"};
static const char *const cur_pos[] = {"$n", "n$", "$ n", "n $"};
static unsigned grouping_of(const char *s) { // « 3;0 » : 3 ; « 3;2;0 » : 32 ; « 3 » : 30
	unsigned g = 0;
	for (; *s >= '0' && *s <= '9'; s += s[1] ? 2 : 1) {
		if (*s == '0') return g;
		g = g * 10 + *s - '0';
	}
	return g * 10;
}
static int number(int idx, DWORD flags, const wchar16 *value, const NumFmt *f, wchar16 *b, int n) {
	if (f && flags) FAIL(1004);
	char dec[16], thou[16];
	unsigned digits, zero, grouping, neg;
	if (f) {
		if (f->digits > 9 || f->neg > 4 || !f->dec || !f->thou) FAIL(87);
		digits = f->digits; zero = f->zero; grouping = f->grouping; neg = f->neg;
		u16_to_u8z(f->dec, dec, sizeof dec); u16_to_u8z(f->thou, thou, sizeof thou);
	} else {
		digits = atoi(info(idx, 0x11)); zero = atoi(info(idx, 0x12)); grouping = grouping_of(info(idx, 0x10)); neg = atoi(info(idx, 0x1010));
		snprintf(dec, sizeof dec, "%s", info(idx, 0xe)); snprintf(thou, sizeof thou, "%s", info(idx, 0xf));
	}
	Text d = {.n = 0}, o = {.n = 0};
	bool minus;
	if (!digits_of(value, digits, zero, grouping, dec, thou, &d, &minus)) FAIL(87);
	pattern(&o, minus ? num_neg[neg % 5] : "n", d.t, "");
	return copy_text(&o, b, n);
}
static int currency(int idx, DWORD flags, const wchar16 *value, const CurFmt *f, wchar16 *b, int n) {
	if (f && flags) FAIL(1004);
	char dec[16], thou[16], sym[32];
	unsigned digits, zero, grouping, neg, pos;
	if (f) {
		if (f->digits > 9 || f->neg > 15 || f->pos > 3 || !f->dec || !f->thou || !f->symbol) FAIL(87);
		digits = f->digits; zero = f->zero; grouping = f->grouping; neg = f->neg; pos = f->pos;
		u16_to_u8z(f->dec, dec, sizeof dec); u16_to_u8z(f->thou, thou, sizeof thou); u16_to_u8z(f->symbol, sym, sizeof sym);
	} else {
		digits = atoi(info(idx, 0x19)); zero = atoi(info(idx, 0x12)); grouping = grouping_of(info(idx, 0x18)); neg = atoi(info(idx, 0x1c)); pos = atoi(info(idx, 0x1b));
		snprintf(dec, sizeof dec, "%s", info(idx, 0x16)); snprintf(thou, sizeof thou, "%s", info(idx, 0x17)); snprintf(sym, sizeof sym, "%s", info(idx, 0x14));
	}
	Text d = {.n = 0}, o = {.n = 0};
	bool minus;
	if (!digits_of(value, digits, zero, grouping, dec, thou, &d, &minus)) FAIL(87);
	pattern(&o, minus ? cur_neg[neg & 15] : cur_pos[pos & 3], d.t, sym);
	return copy_text(&o, b, n);
}
W(int, GetNumberFormatW, DWORD l, DWORD f, const wchar16 *v, const NumFmt *fmt, wchar16 *b, int n) { int r = by_lcid(l); if (r < 0) FAIL(87); return number(data(r), f, v, fmt, b, n); }
W(int, GetNumberFormatEx, const wchar16 *l, DWORD f, const wchar16 *v, const NumFmt *fmt, wchar16 *b, int n) { int r = by_name(l); if (r < 0) FAIL(87); return number(data(r), f, v, fmt, b, n); }
W(int, GetCurrencyFormatW, DWORD l, DWORD f, const wchar16 *v, const CurFmt *fmt, wchar16 *b, int n) { int r = by_lcid(l); if (r < 0) FAIL(87); return currency(data(r), f, v, fmt, b, n); }
W(int, GetCurrencyFormatEx, const wchar16 *l, DWORD f, const wchar16 *v, const CurFmt *fmt, wchar16 *b, int n) { int r = by_name(l); if (r < 0) FAIL(87); return currency(data(r), f, v, fmt, b, n); }

// --- majuscules et types de caracteres ------------------------------------------------------------------------------------
uint32_t nls_upper(uint32_t c) { // comme CharUpper : les cas « linguistiques » ne changent pas
	if (c < 128) return c >= 'a' && c <= 'z' ? c - 32 : c;
	if (c == 0xdf || c == 0x131 || c == 0x3c2 || c == 0x17f || c == 0xb5 || c == 0x1c5 || c == 0x1c8 || c == 0x1cb || c == 0x1f2) return c;
	return towupper(c);
}
uint32_t nls_lower(uint32_t c) { return c < 128 ? (c >= 'A' && c <= 'Z' ? c + 32 : c) : c == 0x1c5 || c == 0x1c8 || c == 0x1cb || c == 0x1f2 ? c : towlower(c); }
static uint16_t ctype1(uint32_t c) {
	uint16_t t = 0x200;
	if (iswupper(c)) t |= 1 | 0x100;
	if (iswlower(c)) t |= 2 | 0x100;
	if (c >= '0' && c <= '9') t |= 4;
	if (c == ' ' || (c >= 9 && c <= 13)) t |= 8;
	if (c == ' ' || c == 9) t |= 0x40;
	if (c < 32 || c == 127) t |= 0x20;
	if (c < 128 && c > 32 && c != 127 && !(t & (4 | 0x100))) t |= 0x10;
	if ((c >= '0' && c <= '9') || (c | 32) - 'a' < 6) t |= 0x80;
	if (c >= 128 && iswalpha(c)) t |= 0x100;
	return t;
}
static void types(int type, const wchar16 *s, int n, uint16_t *out) { for (int i = 0; i < n; i++) out[i] = type == 1 ? ctype1(s[i]) : type == 2 ? 1 : 0; }
W(BOOL, GetStringTypeW, DWORD type, const wchar16 *s, int n, uint16_t *out) { if (n < 0) n = wlen(s) + 1; types(type, s, n, out); return 1; }
W(BOOL, GetStringTypeExW, DWORD loc, DWORD type, const wchar16 *s, int n, uint16_t *out) { return w_GetStringTypeW(type, s, n, out); }
W(BOOL, GetStringTypeA, DWORD loc, DWORD type, const char *s, int n, uint16_t *out) { if (n < 0) n = strlen(s) + 1; for (int i = 0; i < n; i++) out[i] = type == 1 ? ctype1((uint8_t)s[i]) : 1; return 1; }

// --- Unicode : decomposition ----------------------------------------------------------------------------------------------
static int ccc(uint32_t c, bool *mark) {
	int a = 0, b = sizeof ucc / sizeof *ucc - 1;
	if (mark) *mark = false;
	if (c < 0x300) return 0;
	while (a <= b) {
		int m = (a + b) / 2;
		if (c < ucc[m].a) b = m - 1;
		else if (c > ucc[m].b) a = m + 1;
		else { if (mark) *mark = true; return ucc[m].k; }
	}
	return 0;
}
static int find_dec(uint32_t c) {
	int a = 0, b = sizeof udec / sizeof *udec - 1;
	while (a <= b) {
		int m = (a + b) / 2;
		if (c < udec[m].c) b = m - 1;
		else if (c > udec[m].c) a = m + 1;
		else return m;
	}
	return -1;
}
static uint32_t next_point(const uint16_t *s, int n, int *i) {
	uint32_t c = s[(*i)++];
	if (c >= 0xd800 && c < 0xdc00 && *i < n && s[*i] >= 0xdc00 && s[*i] < 0xe000) c = 0x10000 + ((c - 0xd800) << 10) + (s[(*i)++] - 0xdc00);
	return c;
}
static void decompose(uint32_t c, bool compat, uint32_t *o, int *n, int max) {
	if (c >= 0xac00 && c <= 0xd7a3) { // hangul : calcule
		uint32_t s = c - 0xac00;
		if (*n + 3 <= max) { o[(*n)++] = 0x1100 + s / 588; o[(*n)++] = 0x1161 + s % 588 / 28; if (s % 28) o[(*n)++] = 0x11a7 + s % 28; }
		return;
	}
	int k = c >= 0x80 ? find_dec(c) : -1;
	if (k >= 0 && (compat || !(udec[k].f & 1))) {
		for (int i = 0; i < udec[k].n;) decompose(next_point(upool + udec[k].at, udec[k].n, &i), compat, o, n, max);
		return;
	}
	if (*n < max) o[(*n)++] = c;
}
static uint32_t compose(uint32_t a, uint32_t b) {
	if (a >= 0x1100 && a <= 0x1112 && b >= 0x1161 && b <= 0x1175) return 0xac00 + ((a - 0x1100) * 21 + b - 0x1161) * 28;
	if (a >= 0xac00 && a <= 0xd7a3 && !((a - 0xac00) % 28) && b > 0x11a7 && b <= 0x11c2) return a + b - 0x11a7;
	for (size_t i = 0; i < sizeof udec / sizeof *udec; i++) {
		if (!(udec[i].f & 2)) continue;
		int k = 0;
		uint32_t x = next_point(upool + udec[i].at, udec[i].n, &k), y = next_point(upool + udec[i].at, udec[i].n, &k);
		if (x == a && y == b) return udec[i].c;
	}
	return 0;
}
static uint16_t *normalize(int form, const wchar16 *s, int n, int *len) { // texte normalise (a liberer) ; NULL : texte invalide
	bool compat = form & 4, comp = form & 1;
	int max = n * 18 + 8, m = 0;
	uint32_t *p = malloc(max * 4);
	for (int i = 0; i < n;) {
		uint32_t c = next_point(s, n, &i);
		if (c >= 0xd800 && c < 0xe000) { free(p); return NULL; }
		decompose(c, compat, p, &m, max);
	}
	for (int i = 1; i < m; i++) // ordre canonique des marques
		for (int j = i; j && ccc(p[j], 0) && ccc(p[j - 1], 0) > ccc(p[j], 0); j--) { uint32_t x = p[j]; p[j] = p[j - 1]; p[j - 1] = x; }
	if (comp && m) {
		int o = 1, starter = 0, last = ccc(p[0], 0);
		if (last) starter = -1;
		for (int i = 1; i < m; i++) {
			int k = ccc(p[i], 0);
			uint32_t c = starter >= 0 && (last < k || o == starter + 1) ? compose(p[starter], p[i]) : 0;
			if (c) { p[starter] = c; continue; }
			if (!k) starter = o;
			last = k;
			p[o++] = p[i];
		}
		m = o;
	}
	uint16_t *r = malloc(m * 4 + 2);
	int k = 0;
	for (int i = 0; i < m; i++) {
		if (p[i] >= 0x10000) { r[k++] = 0xd800 + ((p[i] - 0x10000) >> 10); r[k++] = 0xdc00 + (p[i] & 0x3ff); }
		else r[k++] = p[i];
	}
	free(p);
	*len = k;
	return r;
}
static bool form_ok(int f) { return f == 1 || f == 2 || f == 5 || f == 6; }
W(int, NormalizeString, int form, const wchar16 *s, int n, wchar16 *out, int cap) {
	if (!form_ok(form) || !s || n < -1 || cap < 0 || (cap && !out)) { SETERR(87); return 0; }
	if (n < 0) n = wlen(s) + 1;
	SETERR(0);
	if (!cap) return n * (form & 4 ? 18 : 3);
	int len;
	uint16_t *r = normalize(form, s, n, &len);
	if (!r) { SETERR(1113); return 0; }
	if (len > cap) { free(r); SETERR(122); return -(n * (form & 4 ? 18 : 3)); }
	memcpy(out, r, len * 2);
	free(r);
	return len;
}
W(BOOL, IsNormalizedString, int form, const wchar16 *s, int n) {
	if (!form_ok(form) || !s || n < -1) { SETERR(87); return 0; }
	if (n < 0) n = wlen(s);
	int len;
	uint16_t *r = normalize(form, s, n, &len);
	if (!r) { SETERR(1113); return 0; }
	BOOL same = len == n && !memcmp(r, s, n * 2);
	free(r);
	SETERR(0);
	return same;
}

// --- tri -------------------------------------------------------------------------------------------------------------------
// Une cle en quatre niveaux (lettre, accent, casse, traits d'union et apostrophes), comme le tri « par mots » de Windows.
typedef struct { uint8_t *p, *s, *t, *x; int np, ns, nx; } Key; // np : octets de p ; ns : elements ; nx : octets de x
static int base254(uint8_t *o, uint32_t v, int bytes) { for (int i = bytes - 1; i >= 0; i--) { o[i] = v % 254 + 2; v /= 254; } return bytes; }
static void element(Key *k, uint32_t primary, int sec, int ter) {
	k->np += base254(k->p + k->np, primary, 3);
	k->s[k->ns] = sec; k->t[k->ns] = ter; k->ns++;
}
static int accent(uint32_t m) {
	static const uint16_t order[] = {0x301, 0x300, 0x306, 0x302, 0x30c, 0x30a, 0x308, 0x30b, 0x303, 0x307, 0x304, 0x338, 0x327, 0x328};
	for (int i = 0; i < 14; i++) if (order[i] == m) return 1 + i;
	return 20 + (m & 63);
}
static void letter(Key *k, uint32_t c, DWORD flags) {
	uint32_t l = nls_lower(c);
	int ter = flags & 0x11 || l == c ? 2 : 3, sec = 2;
	if (l == 0xf8) l = 'o', sec += accent(0x338);
	else if (l == 0x111) l = 'd', sec += accent(0x338);
	else if (l == 0x142) l = 'l', sec += accent(0x338);
	element(k, l >= 'a' && l <= 'z' ? 200000 + (l - 'a') * 32 : 400000 + l, flags & 0x22 ? 2 : sec, ter);
}
static void make_key(Key *k, const wchar16 *s, int n, DWORD flags) {
	int max = n * 4 + 1;
	k->p = malloc(max * 9);
	k->s = k->p + max * 3; k->t = k->s + max; k->x = k->t + max; // x : 4 max
	k->np = k->ns = k->nx = 0;
	static const char order[] = " !\"#$%&()*,./:;?@[\\]^_`{|}~+<=>";
	for (int i = 0; i < n;) {
		uint32_t c = next_point(s, n, &i);
		if (!c) continue;
		bool hyphen = c == '-' || (c >= 0x2010 && c <= 0x2015), quote = c == '\'' || c == 0x2019;
		if (hyphen || quote) {
			if (flags & 4) continue;
			int w = (hyphen ? 90 : 80) + (c > 127);
			if (flags & 0x1000) element(k, w, 2, 2);
			else { k->nx += base254(k->x + k->nx, k->ns, 2); k->x[k->nx++] = w; }
			continue;
		}
		if (c >= '0' && c <= '9') {
			if (flags & 8) { // les chiffres comptent comme un nombre
				int zeros = 0, start = i - 1;
				while (start < n && s[start] == '0') start++, zeros++;
				int end = start;
				while (end < n && s[end] >= '0' && s[end] <= '9') end++;
				element(k, 100000, 2 + (zeros < 40 ? 40 - zeros : 0), 2);
				element(k, end - start, 2, 2);
				for (int j = start; j < end; j++) element(k, s[j] - '0', 2, 2);
				i = end > i ? end : i;
			} else element(k, 100000 + c - '0', 2, 2);
			continue;
		}
		if (c == 0x153 || c == 0x152 || c == 0xe6 || c == 0xc6 || c == 0xdf) {
			bool up = c == 0x152 || c == 0xc6;
			const char *two = c == 0x153 || c == 0x152 ? "oe" : c == 0xdf ? "ss" : "ae";
			for (int j = 0; j < 2; j++) letter(k, up ? two[j] - 32 : two[j], flags);
			continue;
		}
		bool mark;
		ccc(c, &mark);
		if (mark) {
			if (k->ns && !(flags & 0x22)) { int v = k->s[k->ns - 1] + accent(c); k->s[k->ns - 1] = v > 250 ? 250 : v; }
			continue;
		}
		if (c < 128 && !isalnum(c)) {
			if (flags & 4) continue;
			const char *p = strchr(order, c);
			element(k, p ? 100 + (p - order) : 50 + c, 2, 2);
			continue;
		}
		uint32_t d[8];
		int nd = 0;
		decompose(c, false, d, &nd, 8);
		if (iswalpha(d[0])) letter(k, d[0], flags);
		else { if (flags & 4) continue; element(k, 1000 + (c < 90000 ? c : 90000), 2, 2); }
		for (int j = 1; j < nd; j++) if (k->ns && !(flags & 0x22)) { int v = k->s[k->ns - 1] + accent(d[j]); k->s[k->ns - 1] = v > 250 ? 250 : v; }
	}
}
static uint8_t *sort_key(const wchar16 *s, int n, DWORD flags, int row, int *len) { // chaine sans zero, terminee par un zero
	Key k;
	make_key(&k, s, n, flags);
	uint8_t *o = malloc(k.np + k.ns * 2 + k.nx + 4);
	int m = 0;
	memcpy(o, k.p, k.np); m = k.np;
	o[m++] = 1;
	int at = m;
	bool backwards = row >= 0 && (locales[row].lcid & 0x3ff) == 0x0c; // en francais, les accents se comparent par la fin
	for (int i = 0; i < k.ns; i++) o[m++] = k.s[backwards ? k.ns - 1 - i : i];
	while (m > at && o[m - 1] == 2) m--;
	o[m++] = 1;
	at = m;
	for (int i = 0; i < k.ns; i++) o[m++] = k.t[i];
	while (m > at && o[m - 1] == 2) m--;
	o[m++] = 1;
	memcpy(o + m, k.x, k.nx); m += k.nx;
	o[m] = 0;
	free(k.p);
	*len = m;
	return o;
}
static int compare(int row, DWORD flags, const wchar16 *a, int na, const wchar16 *b, int nb) {
	if (!a || !b) { SETERR(87); return 0; }
	if (na < 0) na = wlen(a);
	if (nb < 0) nb = wlen(b);
	if (na == nb && !memcmp(a, b, na * 2)) return 2;
	int i, j;
	uint8_t *x = sort_key(a, na, flags, row, &i), *y = sort_key(b, nb, flags, row, &j);
	int r = strcmp((char *)x, (char *)y);
	free(x); free(y);
	return r < 0 ? 1 : r > 0 ? 3 : 2;
}
W(int, CompareStringW, DWORD loc, DWORD f, const wchar16 *a, int na, const wchar16 *b, int nb) { return compare(by_lcid(loc), f, a, na, b, nb); }
W(int, CompareStringEx, const wchar16 *loc, DWORD f, const wchar16 *a, int na, const wchar16 *b, int nb, void *x, void *y, void *z) { int r = by_name(loc); if (r < 0) FAIL(87); return compare(r, f, a, na, b, nb); }
W(int, CompareStringOrdinal, const wchar16 *a, int na, const wchar16 *b, int nb, BOOL nocase) {
	if (!a || !b) { SETERR(87); return 0; }
	if (na < 0) na = wlen(a);
	if (nb < 0) nb = wlen(b);
	for (int i = 0; i < na && i < nb; i++) {
		uint32_t x = a[i], y = b[i];
		if (nocase) { x = nls_upper(x); y = nls_upper(y); }
		if (x != y) return x < y ? 1 : 3;
	}
	return na < nb ? 1 : na > nb ? 3 : 2;
}
static wchar16 *wide(const char *s, int *n) { // chaine « A » en UTF-16 (a liberer)
	int len = *n < 0 ? (int)strlen(s) : *n;
	wchar16 *w = malloc(len * 2 + 2);
	*n = len ? u8_to_u16(s, len, w, len) : 0;
	w[*n] = 0;
	return w;
}
W(int, CompareStringA, DWORD loc, DWORD f, const char *a, int na, const char *b, int nb) {
	if (!a || !b) { SETERR(87); return 0; }
	wchar16 *x = wide(a, &na), *y = wide(b, &nb);
	int r = compare(by_lcid(loc), f, x, na, y, nb);
	free(x); free(y);
	return r;
}
W(int, lstrcmpW, const wchar16 *a, const wchar16 *b) { static const wchar16 e[1]; return compare(0, 0, a ? a : e, -1, b ? b : e, -1) - 2; }
W(int, lstrcmpiW, const wchar16 *a, const wchar16 *b) { static const wchar16 e[1]; return compare(0, 1, a ? a : e, -1, b ? b : e, -1) - 2; }
W(int, lstrcmpA, const char *a, const char *b) { return w_CompareStringA(0, 0, a ? a : "", -1, b ? b : "", -1) - 2; }
W(int, lstrcmpiA, const char *a, const char *b) { return w_CompareStringA(0, 1, a ? a : "", -1, b ? b : "", -1) - 2; }
static int find(int row, DWORD flags, const wchar16 *s, int n, const wchar16 *v, int nv, int *found) {
	if (!s || !v) { SETERR(87); return -1; }
	if (n < 0) n = wlen(s);
	if (nv < 0) nv = wlen(v);
	DWORD f = flags & 0x3f;
	bool from_end = flags & 0xa00000; // FIND_FROMEND ou FIND_ENDSWITH
	SETERR(0);
	for (int k = 0; k <= n; k++) {
		int i = from_end ? n - k : k;
		if (flags & 0x100000 && i) break; // FIND_STARTSWITH
		for (int l = 0; l <= nv * 2 + 2 && i + l <= n; l++) {
			int len = l;
			if (flags & 0x200000) { len = n - i; if (l) break; }
			if (compare(row, f, s + i, len, v, nv) == 2) { if (found) *found = len; return i; }
		}
	}
	return -1;
}
W(int, FindNLSStringEx, const wchar16 *loc, DWORD f, const wchar16 *s, int n, const wchar16 *v, int nv, int *found, void *a, void *b, void *c) { return find(by_name(loc), f, s, n, v, nv, found); }
W(int, FindNLSString, DWORD loc, DWORD f, const wchar16 *s, int n, const wchar16 *v, int nv, int *found) { return find(by_lcid(loc), f, s, n, v, nv, found); }
static int lcmap(int row, DWORD flags, const wchar16 *s, int n, wchar16 *out, int cap) {
	if (!s || !n || cap < 0) { SETERR(87); return 0; }
	if (flags & 0x400) { // cle de tri
		if (n < 0) n = wlen(s);
		int len;
		uint8_t *k = sort_key(s, n, flags, row, &len);
		if (cap && len + 1 > cap) { free(k); SETERR(122); return 0; }
		if (cap) memcpy(out, k, len + 1);
		free(k);
		return len + 1;
	}
	if (n < 0) n = wlen(s) + 1;
	if (!cap) return n;
	if (n > cap) { SETERR(122); return 0; }
	bool ling = flags & 0x01000000, start = true;
	for (int i = 0; i < n; i++) {
		uint32_t c = s[i];
		if ((flags & 0x300) == 0x300) { // titre : premiere lettre de chaque mot
			c = start ? nls_upper(c) : nls_lower(c);
			start = !iswalnum(s[i]) && s[i] != '\'';
		} else if (flags & 0x100) c = nls_lower(c);
		else if (flags & 0x200) c = ling ? (c == 0x1c5 || c == 0x1c8 || c == 0x1cb ? c - 1 : c == 0x1f2 ? 0x1f1 : c == 0xdf ? c : towupper(c)) : nls_upper(c);
		if (flags & 0x800) c = (c << 8 | c >> 8) & 0xffff;
		out[i] = c;
	}
	return n;
}
W(int, LCMapStringW, DWORD loc, DWORD flags, const wchar16 *s, int n, wchar16 *out, int cap) { return lcmap(by_lcid(loc), flags, s, n, out, cap); }
W(int, LCMapStringEx, const wchar16 *loc, DWORD flags, const wchar16 *s, int n, wchar16 *out, int cap, void *x, void *y, void *z) { int r = by_name(loc); if (r < 0) FAIL(87); return lcmap(r, flags, s, n, out, cap); }
W(int, LCMapStringA, DWORD loc, DWORD flags, const char *s, int n, char *out, int cap) {
	if (!s || !n) { SETERR(87); return 0; }
	int len = n < 0 ? (int)strlen(s) + 1 : n;
	wchar16 *w = wide(s, &len), *o = malloc(len * 2 + 2);
	int r;
	if (flags & 0x400) r = lcmap(by_lcid(loc), flags, w, len && !w[len - 1] ? len - 1 : len, (wchar16 *)out, cap);
	else {
		r = lcmap(by_lcid(loc), flags, w, len, o, len);
		if (r) {
			int need = u16_to_u8(o, r, NULL, 0);
			if (cap && need > cap) { SETERR(122); need = 0; }
			else if (cap) u16_to_u8(o, r, out, cap);
			r = need;
		}
	}
	free(w); free(o);
	return r;
}

// --- pages de codes --------------------------------------------------------------------------------------------------------
static const uint16_t *page_high(unsigned cp) {
	for (size_t i = 0; i < sizeof upages / sizeof *upages; i++) if (upages[i].cp == cp) return upages[i].h;
	return NULL;
}
static bool utf_page(unsigned cp) { return cp <= 3 || cp == 65001; } // la page « ANSI » de la passerelle est l'UTF-8
static bool valid_u8(const uint8_t *s, int n) {
	for (int i = 0; i < n;) {
		while (i + 16 <= n && !_mm_movemask_epi8(LD(s + i))) i += 16;
		if (i == n) break;
		uint32_t c = s[i++], m;
		if (c < 0x80) continue;
		int k = c >= 0xc2 && c < 0xe0 ? 1 : c >= 0xe0 && c < 0xf0 ? 2 : c >= 0xf0 && c < 0xf5 ? 3 : 0;
		if (!k || i + k > n) return false;
		m = c & (0x3f >> k);
		for (int j = 0; j < k; j++) { if ((s[i] & 0xc0) != 0x80) return false; m = m << 6 | (s[i++] & 0x3f); }
		if ((k == 2 && (m < 0x800 || (m >= 0xd800 && m < 0xe000))) || (k == 3 && m < 0x10000)) return false;
	}
	return true;
}
W(int, MultiByteToWideChar, unsigned cp, DWORD flags, const char *s, int n, wchar16 *out, int cap) {
	if (!s || !n || n < -1 || cap < 0) { SETERR(87); return 0; }
	int len = n < 0 ? (int)strlen(s) + 1 : n;
	const uint16_t *h = page_high(cp);
	if (h || cp == 20127) {
		if (!cap) return len;
		if (len > cap) { SETERR(122); return 0; }
		for (int i = 0; i < len; i++) { uint8_t c = s[i]; out[i] = c < 128 ? c : h ? h[c - 128] : c & 0x7f; }
		return len;
	}
	if (!utf_page(cp)) { SETERR(87); return 0; }
	if (flags & 8 && !valid_u8((const uint8_t *)s, len)) { SETERR(1113); return 0; }
	if (valid_u8((const uint8_t *)s, len)) {
		int r = u8_to_u16(s, len, NULL, 0);
		if (!cap) return r;
		if (r > cap) { SETERR(122); return 0; }
		u8_to_u16(s, len, out, cap);
		return r;
	}
	int r = 0; // octets invalides : U+FFFD a la place de chacun
	for (int i = 0; i < len;) {
		uint8_t c = s[i];
		int k = c < 0x80 ? 1 : c >= 0xc2 && c < 0xe0 ? 2 : c >= 0xe0 && c < 0xf0 ? 3 : c >= 0xf0 && c < 0xf5 ? 4 : 0;
		wchar16 u[2] = {0xfffd, 0};
		int m = 1;
		if (k && i + k <= len && valid_u8((const uint8_t *)s + i, k)) { m = u8_to_u16(s + i, k, u, 2); if (!c) m = 1, u[0] = 0; }
		else k = 1;
		if (cap) { if (r + m > cap) { SETERR(122); return 0; } memcpy(out + r, u, m * 2); }
		r += m; i += k;
	}
	return r;
}
// Caractere absent de la page : Windows prend le plus proche (« é » vers « e »).
static int closest(unsigned cp, const uint16_t *h, uint32_t c) {
	if (c == 0x153 || c == 0x152) {
		static const unsigned no[] = {855, 866, 869, 874, 1251, 1253, 1255, 1257, 20866};
		for (int i = 0; i < 9; i++) if (no[i] == cp) return -1;
		return c == 0x153 ? 'o' : 'O';
	}
	if (cp == 862 || cp == 874 || cp == 1255) return -1;
	uint32_t d[8];
	int nd = 0;
	decompose(c, false, d, &nd, 8);
	return nd > 1 && d[0] < 128 ? (int)d[0] : -1;
}
W(int, WideCharToMultiByte, unsigned cp, DWORD flags, const wchar16 *s, int n, char *out, int cap, const char *def, BOOL *used) {
	if (used) *used = 0;
	if (!s || !n || n < -1 || cap < 0) { SETERR(87); return 0; }
	int len = n < 0 ? (int)wlen(s) + 1 : n;
	const uint16_t *h = page_high(cp);
	if (h || cp == 20127) {
		if (!cap && !used) return len;
		if (cap && len > cap) { SETERR(122); return 0; }
		for (int i = 0; i < len; i++) {
			uint32_t c = s[i];
			int b = c < 128 ? (int)c : -1;
			if (b < 0 && h) for (int j = 0; j < 128; j++) if (h[j] == c) { b = 128 + j; break; }
			if (b < 0) {
				if (!(flags & 0x400)) b = closest(cp, h, c); // WC_NO_BEST_FIT_CHARS
				if (b < 0) { b = def ? (uint8_t)*def : '?'; if (used) *used = 1; }
				else if (used) *used = 1;
			}
			if (cap) out[i] = b;
		}
		return len;
	}
	// Windows refuse « def » et « used » en UTF-8 ; comme la page ANSI est ici l'UTF-8, des programmes les passent : toleres.
	if (!utf_page(cp)) { SETERR(87); return 0; }
	int r = u16_to_u8(s, len, NULL, 0);
	if (!cap) return r;
	if (r > cap) { SETERR(122); return 0; }
	u16_to_u8(s, len, out, cap);
	return r;
}
W(BOOL, IsValidCodePage, unsigned cp) { return page_high(cp) || cp == 65001 || cp == 20127 || cp == 1200; }
W(BOOL, IsDBCSLeadByte, uint8_t c) { return 0; }
W(BOOL, IsDBCSLeadByteEx, unsigned cp, uint8_t c) { return 0; }
W(BOOL, GetCPInfo, unsigned cp, uint8_t *i) {
	if (!utf_page(cp) && !page_high(cp) && cp != 20127) { SETERR(87); return 0; }
	memset(i, 0, 18);
	*(uint32_t *)i = utf_page(cp) ? 4 : 1;
	i[4] = '?';
	return 1;
}
W(BOOL, GetCPInfoExW, unsigned cp, DWORD f, uint8_t *i) { // CPINFOEXW : defaut Unicode, numero et nom
	if (!w_GetCPInfo(cp, i)) return 0;
	uint16_t u = '?';
	uint32_t real = utf_page(cp) ? 65001 : cp;
	memcpy(i + 18, &u, 2); memcpy(i + 20, &real, 4);
	char name[32];
	snprintf(name, sizeof name, "%u", real);
	memset(i + 24, 0, 520);
	u8_to_u16(name, -1, (wchar16 *)(i + 24), 259);
	return 1;
}

// --- fuseaux horaires -----------------------------------------------------------------------------------------------------
typedef struct { int32_t bias; wchar16 std_name[32]; SysTime std_date; int32_t std_bias; wchar16 day_name[32]; SysTime day_date; int32_t day_bias; } Zone;
static const char *zone_name(void) { // nom Windows du fuseau du systeme
	static const struct { const char *tz, *win; } t[] = {{"Europe/Paris", "Romance Standard Time"}, {"Europe/Brussels", "Romance Standard Time"}, {"Europe/Madrid", "Romance Standard Time"},
		{"Europe/Berlin", "W. Europe Standard Time"}, {"Europe/Zurich", "W. Europe Standard Time"}, {"Europe/Rome", "W. Europe Standard Time"}, {"Europe/London", "GMT Standard Time"},
		{"America/New_York", "Eastern Standard Time"}, {"America/Montreal", "Eastern Standard Time"}, {"America/Toronto", "Eastern Standard Time"}, {"America/Chicago", "Central Standard Time"},
		{"America/Los_Angeles", "Pacific Standard Time"}, {"Asia/Tokyo", "Tokyo Standard Time"}, {"Indian/Reunion", "Mauritius Standard Time"}};
	static char link[256];
	const char *tz = getenv("TZ");
	if (!tz || !*tz) { ssize_t n = readlink("/etc/localtime", link, sizeof link - 1); link[n > 0 ? n : 0] = 0; tz = link; }
	for (size_t i = 0; i < sizeof t / sizeof *t; i++) if (strstr(tz, t[i].tz)) return t[i].win;
	return "UTC";
}
static long offset_at(time_t t) { struct tm m; localtime_r(&t, &m); return m.tm_gmtoff; }
static void rule(SysTime *d, time_t when, long before) { // instant du changement, a l'heure d'avant
	time_t local = when + before;
	struct tm m;
	gmtime_r(&local, &m);
	struct tm next = m;
	next.tm_mday += 7;
	timegm(&next);
	*d = (SysTime){0, m.tm_mon + 1, m.tm_wday, next.tm_mon != m.tm_mon ? 5 : (m.tm_mday - 1) / 7 + 1, m.tm_hour, m.tm_min, 0, 0};
}
static int zone_of_year(int year, Zone *z) { // 0 : pas d'heure d'ete ; 1 : heure d'hiver ; 2 : heure d'ete
	memset(z, 0, sizeof *z);
	struct tm m = {.tm_year = year - 1900, .tm_mday = 1, .tm_hour = 12};
	time_t a = timegm(&m);
	m = (struct tm){.tm_year = year - 1900, .tm_mon = 6, .tm_mday = 1, .tm_hour = 12};
	time_t b = timegm(&m);
	long x = offset_at(a), y = offset_at(b), low = x < y ? x : y, high = x < y ? y : x;
	z->bias = -low / 60;
	u8_to_u16(zone_name(), -1, z->std_name, 31);
	u8_to_u16(zone_name(), -1, z->day_name, 31);
	if (low == high) return 0;
	z->day_bias = -(high - low) / 60;
	for (time_t t = a - 86400 * 1; t < a + 366 * 86400; t += 86400) {
		long o = offset_at(t), p = offset_at(t + 86400);
		if (o == p) continue;
		time_t lo = t, hi = t + 86400;
		while (hi - lo > 1) { time_t mid = lo + (hi - lo) / 2; if (offset_at(mid) == o) lo = mid; else hi = mid; }
		rule(p > o ? &z->day_date : &z->std_date, hi, o);
	}
	return offset_at(time(NULL)) == high ? 2 : 1;
}
static int this_year(void) { time_t t = time(NULL); struct tm m; localtime_r(&t, &m); return m.tm_year + 1900; }
W(DWORD, GetTimeZoneInformation, Zone *z) { return zone_of_year(this_year(), z); }
W(DWORD, GetDynamicTimeZoneInformation, uint8_t *z) {
	memset(z, 0, 432);
	DWORD r = zone_of_year(this_year(), (Zone *)z);
	u8_to_u16(zone_name(), -1, (wchar16 *)(z + 172), 127);
	return r;
}
W(BOOL, GetTimeZoneInformationForYear, uint16_t year, const void *dtzi, Zone *z) { zone_of_year(year, z); return 1; }
// Instant (heure locale) ou la regle « d » prend effet dans l'annee.
static int64_t rule_seconds(const SysTime *d, int year) {
	struct tm m = {.tm_year = year - 1900, .tm_mon = d->m - 1, .tm_mday = 1};
	timegm(&m);
	int day = 1 + (d->dow - m.tm_wday + 7) % 7 + (d->d - 1) * 7;
	struct tm x = {.tm_year = year - 1900, .tm_mon = d->m - 1, .tm_mday = day, .tm_hour = d->h, .tm_min = d->min};
	time_t t = timegm(&x);
	if (x.tm_mon != d->m - 1) t -= 7 * 86400; // « la derniere » du mois
	return t;
}
static int bias_at(const Zone *z, int64_t local_std, int year) { // minutes a ajouter a l'heure locale pour l'UTC
	if (!z->day_date.m || !z->std_date.m) return z->bias;
	int64_t day = rule_seconds(&z->day_date, year), std = rule_seconds(&z->std_date, year) + z->day_bias * 60;
	bool summer = day < std ? local_std >= day && local_std < std : local_std >= day || local_std < std;
	return z->bias + (summer ? z->day_bias : z->std_bias);
}
static BOOL convert(const Zone *z, const SysTime *in, SysTime *out, bool to_local) {
	uint64_t f;
	if (!w_SystemTimeToFileTime(in, &f)) return 0;
	int64_t sec = f / 10000000 - 11644473600ll;
	int bias;
	if (z) bias = bias_at(z, to_local ? sec - (int64_t)z->bias * 60 : sec, in->y);
	else if (to_local) bias = -offset_at(sec) / 60;
	else {
		// heure repetee a l'automne : Windows choisit l'heure d'ete (le plus grand decalage qui convient)
		long a = offset_at(sec - 86400), b = offset_at(sec + 86400), high = a > b ? a : b, low = a > b ? b : a;
		bias = -(offset_at(sec - high) == high ? high : low) / 60;
	}
	f += (to_local ? -bias : bias) * 600000000ll;
	return w_FileTimeToSystemTime(&f, out);
}
W(BOOL, SystemTimeToTzSpecificLocalTime, const Zone *z, const SysTime *u, SysTime *l) { return convert(z, u, l, true); }
W(BOOL, TzSpecificLocalTimeToSystemTime, const Zone *z, const SysTime *l, SysTime *u) { return convert(z, l, u, false); }
ALIAS(SystemTimeToTzSpecificLocalTimeEx, w_SystemTimeToTzSpecificLocalTime)
ALIAS(TzSpecificLocalTimeToSystemTimeEx, w_TzSpecificLocalTimeToSystemTime)
