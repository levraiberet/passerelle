// Fonctions courantes ajoutees d'apres les imports de vrais logiciels (Notepad++, uv, CMake, bat, ninja, jq) : kernel32,
// bibliotheque C, shlwapi, dbghelp, sensapi, wtsapi32, cfgmgr32, advapi32, imm32, uxtheme, crypt32, ole32, divers.
// Sans equivalent sous Linux, une fonction echoue comme sa documentation le prevoit : jamais de faux succes.
#include "noyau.h"
#include <ifaddrs.h>
#include <net/if.h>
#include <signal.h>
#include <math.h>
#include <sys/ioctl.h>

#define FAIL(e) do { SETERR(e); return 0; } while (0)
#define HR_NOTIMPL ((long)0x80004001)
#define HR_FAIL ((long)0x80004005)
#define HR_HANDLE ((long)0x80070006)

// --- version --------------------------------------------------------------------------------------------------------------
// Conditions de VerSetConditionMask : 3 bits par champ, dans l'ordre des bits VER_*.
W(uint64_t, VerSetConditionMask, uint64_t m, DWORD type, uint8_t cond) {
	for (int i = 0; i < 8; i++) if (type & 1u << i) return m | (uint64_t)(cond & 7) << (i * 3);
	return m;
}
static bool compare(uint32_t have, uint32_t want, int c) {
	return c == 1 ? have == want : c == 2 ? have > want : c == 3 ? have >= want : c == 4 ? have < want : c == 5 ? have <= want : false;
}
// La version annoncee partout : 10.0 build 19045, sans service pack, poste de travail.
static BOOL verify_version(const uint8_t *v, unsigned spo, DWORD mask, uint64_t cm) {
	uint32_t want[5], have[5] = {10, 0, 19045, 0, 0};
	uint16_t sp[3];
	if (!v || !mask) FAIL(160);
	memcpy(want, v + 4, 12);
	memcpy(sp, v + spo, 6);
	want[3] = sp[0]; want[4] = sp[1];
	// majeur, mineur, build, service pack : compares dans l'ordre, avec la condition du plus significatif demande
	static const struct { uint8_t bit, field; } order[] = {{1, 0}, {0, 1}, {2, 2}, {5, 3}, {4, 4}};
	int cond = 0;
	bool decided = false, ok = true;
	for (int i = 0; i < 5; i++) {
		int b = order[i].bit, f = order[i].field;
		if (!(mask & 1u << b)) continue;
		if (!cond) cond = cm >> (b * 3) & 7;
		if (!decided && have[f] != want[f]) { ok = compare(have[f], want[f], cond); decided = true; }
	}
	if (!decided && cond) ok = cond == 1 || cond == 3 || cond == 5;
	uint32_t platform;
	memcpy(&platform, v + 16, 4);
	if (mask & 8) ok = ok && compare(2, platform, cm >> 9 & 7);
	if (mask & 0x80) ok = ok && compare(1, v[spo + 6], cm >> 21 & 7);
	if (mask & 0x40) { int c = cm >> 18 & 7; ok = ok && (c == 6 ? !(sp[2] & ~0x100) : (sp[2] & 0x100) != 0); } // suite : utilisateur unique
	if (!ok) FAIL(1150); // ERROR_OLD_WIN_VERSION
	return 1;
}
W(BOOL, VerifyVersionInfoW, const uint8_t *v, DWORD mask, uint64_t cm) { return verify_version(v, 276, mask, cm); }
W(BOOL, VerifyVersionInfoA, const uint8_t *v, DWORD mask, uint64_t cm) { return verify_version(v, 148, mask, cm); }

// --- processus, fichiers, divers de kernel32 -------------------------------------------------------------------------------
// Les numeros de processus sont ceux de Linux. Groupe 0 : le groupe au premier plan du terminal, et lui seul.
W(BOOL, GenerateConsoleCtrlEvent, DWORD event, DWORD group) {
	if (event > 1 || (int)group < 0 || group == 1) FAIL(87); // kill(-1) viserait tous les programmes du compte
	if (!group) {
		if (tcgetpgrp(0) != getpgrp()) FAIL(6);
		kill(0, SIGINT);
		return 1;
	}
	if (kill(-(pid_t)group, SIGINT) && kill(group, SIGINT)) FAIL(87);
	return 1;
}
static Obj *object_of(HANDLE h, int *pid) { // pid : processus designe, ou 0
	*pid = h == (HANDLE)-1 ? getpid() : 0;
	if (*pid) return NULL;
	if (h == (HANDLE)-2) { extern Obj *current_thread_obj(void); return current_thread_obj(); }
	Obj *o = obj_get(h, 0);
	if (o && o->type == H_PROCESS) *pid = o->count;
	return o;
}
W(BOOL, CompareObjectHandles, HANDLE a, HANDLE b) {
	int pa, pb;
	Obj *x = object_of(a, &pa), *y = object_of(b, &pb);
	if ((!x && !pa) || (!y && !pb)) FAIL(6);
	if (pa || pb ? pa == pb : x == y) return 1;
	FAIL(1656); // ERROR_NOT_SAME_OBJECT
}
static BOOL binary_type(const char *path, DWORD *type) {
	uint8_t h[64], p[24];
	int fd = open(path, O_RDONLY | O_CLOEXEC | O_NONBLOCK);
	if (fd < 0) { set_errno_last(); return 0; }
	uint32_t pe = 0;
	int r = -1;
	if (pread(fd, h, 64, 0) == 64 && h[0] == 'M' && h[1] == 'Z') {
		memcpy(&pe, h + 0x3c, 4);
		if (pread(fd, p, 24, pe) != 24 || memcmp(p, "PE\0\0", 4)) r = 1; // SCS_DOS_BINARY
		else if (!(p[23] & 0x20)) { uint16_t m = p[4] | p[5] << 8; r = m == 0x14c ? 0 : m == 0x8664 || m == 0xaa64 ? 6 : -1; }
	}
	close(fd);
	if (r < 0) FAIL(193);
	*type = r;
	return 1;
}
W(BOOL, GetBinaryTypeW, const wchar16 *name, DWORD *type) { char l[4096], *u = u8dup(name); win2lin(u, l, sizeof l); free(u); return binary_type(l, type); }
W(BOOL, GetBinaryTypeA, const char *name, DWORD *type) { char l[4096]; win2lin(name, l, sizeof l); return binary_type(l, type); }
// Redemarrage apres plantage ou mise a jour : il n'y en a pas ici, la demande est seulement retenue.
static wchar16 restart_cmd[1024];
static DWORD restart_flags;
static bool restart_on;
W(long, RegisterApplicationRestart, const wchar16 *cmd, DWORD flags) {
	size_t n = cmd ? wlen(cmd) : 0;
	if (n >= 1024) return (long)0x80070057;
	if (n) memcpy(restart_cmd, cmd, n * 2);
	restart_cmd[n] = 0; restart_flags = flags; restart_on = true;
	return 0;
}
W(long, UnregisterApplicationRestart, void) { restart_on = false; return 0; }
W(long, GetApplicationRestartSettings, HANDLE p, wchar16 *cmd, DWORD *size, DWORD *flags) {
	(void)p;
	if (!size) return (long)0x80070057;
	if (!restart_on) return (long)0x80070490; // introuvable
	DWORD need = wlen(restart_cmd) + 1;
	if (cmd && *size < need) { *size = need; return (long)0x8007007a; }
	if (cmd) memcpy(cmd, restart_cmd, need * 2);
	if (flags) *flags = restart_flags;
	*size = need;
	return 0;
}
static BOOL need_cwd(bool path) { return path || !env_get("NoDefaultCurrentDirectoryInExePath"); }
W(BOOL, NeedCurrentDirectoryForExePathW, const wchar16 *n) { bool s = false; for (; n && *n; n++) s |= *n == '\\'; return need_cwd(s); }
W(BOOL, NeedCurrentDirectoryForExePathA, const char *n) { return need_cwd(n && strchr(n, '\\')); }
W(DWORD, WTSGetActiveConsoleSessionId, void) { return 1; }
W(BOOL, GetStringTypeExA, DWORD loc, DWORD type, const char *s, int n, uint16_t *out) {
	extern WINAPI BOOL w_GetStringTypeA(DWORD, DWORD, const char *, int, uint16_t *);
	return w_GetStringTypeA(loc, type, s, n, out);
}
W(BOOL, GetNamedPipeHandleStateA, HANDLE h, DWORD *state, DWORD *count, DWORD *a, DWORD *b, char *user, DWORD n) {
	extern WINAPI BOOL w_GetNamedPipeHandleStateW(HANDLE, DWORD *, DWORD *, DWORD *, DWORD *, wchar16 *, DWORD);
	wchar16 u[260] = {0};
	if (!w_GetNamedPipeHandleStateW(h, state, count, a, b, user ? u : NULL, user ? 259 : 0)) return 0;
	if (user && n) { int k = u16_to_u8(u, wlen(u), user, n - 1); user[k > 0 ? k : 0] = 0; }
	return 1;
}

// --- console : second tampon d'ecran, ecriture par rectangle ---------------------------------------------------------------
// Le second tampon est l'ecran « alternatif » du terminal : ce qu'on y ecrit part au terminal.
static bool console_fd(HANDLE h, int *fd) { *fd = handle_to_fd(h); if (*fd >= 0 && isatty(*fd)) return true; SETERR(6); return false; }
static void term(int fd, const char *s, size_t n) { while (n) { ssize_t k = write(fd, s, n); if (k <= 0) break; s += k; n -= k; } }
W(HANDLE, CreateConsoleScreenBuffer, DWORD access, DWORD share, const void *sa, DWORD flags, void *data) {
	(void)access; (void)share; (void)sa; (void)data;
	int fd = flags == 1 && isatty(1) ? fcntl(1, F_DUPFD_CLOEXEC, 3) : -1;
	if (fd < 0) { SETERR(flags == 1 ? 6 : 87); return (HANDLE)-1; }
	HANDLE h = handle_fd(fd, 0xc0000000);
	Obj *o = obj_get(h, H_FILE);
	o->flags = 0x414c5400; // « ALT »
	return h;
}
W(BOOL, SetConsoleActiveScreenBuffer, HANDLE h) {
	int fd;
	if (!console_fd(h, &fd)) return 0;
	static bool alt;
	bool want = obj_get(h, H_FILE)->flags == 0x414c5400;
	if (want != alt) term(fd, want ? "\033[?1049h\033[H" : "\033[?1049l", want ? 11 : 8);
	alt = want;
	return 1;
}
// La taille de la fenetre est celle du terminal : seule une demande qui la garde est acceptee.
W(BOOL, SetConsoleWindowInfo, HANDLE h, BOOL absolute, const int16_t *r) {
	int fd;
	if (!console_fd(h, &fd)) return 0;
	struct winsize w = {25, 80, 0, 0};
	ioctl(fd, TIOCGWINSZ, &w);
	if (!r) FAIL(87);
	int c = absolute ? r[2] - r[0] + 1 : (w.ws_col ? w.ws_col : 80) + r[2] - r[0], l = absolute ? r[3] - r[1] + 1 : (w.ws_row ? w.ws_row : 25) + r[3] - r[1];
	if (c != (w.ws_col ? w.ws_col : 80) || l != (w.ws_row ? w.ws_row : 25)) FAIL(87);
	return 1;
}
// CHAR_INFO : caractere puis attribut. Le curseur est garde (ESC 7, ESC 8).
static BOOL write_output(HANDLE h, const uint16_t *src, uint32_t size, uint32_t from, int16_t *r, bool wide) {
	int fd;
	if (!console_fd(h, &fd)) return 0;
	int sw = (int16_t)size, sh = (int16_t)(size >> 16), fx = (int16_t)from, fy = (int16_t)(from >> 16);
	if (!src || !r || sw <= 0 || sh <= 0 || fx < 0 || fy < 0) FAIL(87);
	struct winsize w = {25, 80, 0, 0};
	ioctl(fd, TIOCGWINSZ, &w);
	int cols = w.ws_col ? w.ws_col : 80, x = r[0], y = r[1], n = r[2] - x + 1, l = r[3] - y + 1;
	if (x < 0 || y < 0) FAIL(87);
	if (n > sw - fx) n = sw - fx;
	if (l > sh - fy) l = sh - fy;
	if (n > cols - x) n = cols - x;
	if (n < 0) n = 0;
	if (l < 0) l = 0;
	term(fd, "\0337", 2);
	static const char map[] = "04261537";
	for (int j = 0; j < l && n; j++) {
		char b[32];
		term(fd, b, snprintf(b, sizeof b, "\033[%d;%dH", y + j + 1, x + 1));
		int attr = -1;
		for (int i = 0; i < n; i++) {
			const uint16_t *c = src + 2 * ((size_t)(fy + j) * sw + fx + i);
			if (c[1] != attr && (wide || (c[0] & 0xc0) != 0x80)) {
				attr = c[1];
				int k = snprintf(b, sizeof b, "\033[0;%c%c", attr & 8 ? '9' : '3', map[attr & 7]);
				if (attr & 0x70) k += snprintf(b + k, sizeof b - k, ";4%c", map[attr >> 4 & 7]);
				if ((attr & 0xff) == 7) k = 3;
				b[k++] = 'm';
				term(fd, b, k);
			}
			if (!wide) { char a = c[0] ? (char)c[0] : ' '; term(fd, &a, 1); continue; }
			wchar16 u[2] = {c[0] ? c[0] : ' ', 0};
			int units = 1;
			if (u[0] >= 0xd800 && u[0] < 0xdc00 && i + 1 < n) u[1] = c[2], units = 2, i++;
			term(fd, b, u16_to_u8(u, units, b, sizeof b));
		}
	}
	term(fd, "\033[0m\0338", 6);
	r[2] = x + n - 1; r[3] = y + l - 1;
	return 1;
}
W(BOOL, WriteConsoleOutputA, HANDLE h, const uint16_t *src, uint32_t size, uint32_t from, int16_t *r) { return write_output(h, src, size, from, r, false); }
W(BOOL, WriteConsoleOutputW, HANDLE h, const uint16_t *src, uint32_t size, uint32_t from, int16_t *r) { return write_output(h, src, size, from, r, true); }
// Linux ne laisse pas injecter de frappes dans un terminal.
W(BOOL, WriteConsoleInputW, HANDLE h, const void *rec, DWORD n, DWORD *done) {
	(void)rec; (void)n;
	int fd;
	if (done) *done = 0;
	if (!console_fd(h, &fd)) return 0;
	FAIL(50);
}
ALIAS(WriteConsoleInputA, w_WriteConsoleInputW)

// --- bibliotheque C -------------------------------------------------------------------------------------------------------
CDECL_W(int *, __fpecode, void) { static __thread int v; return &v; }
CDECL_W(void **, __pxcptinfoptrs, void) { static __thread void *v; return &v; }
CDECL_W(double, _nextafter, double a, double b) { return nextafter(a, b); }

// --- shlwapi : couleurs et chemins ------------------------------------------------------------------------------------------
// Teinte, luminosite, saturation de 0 a 240, comme les boites de couleurs de Windows.
static void rgb_hls(uint32_t c, int *h, int *l, int *s) {
	int r = c & 255, g = c >> 8 & 255, b = c >> 16 & 255, max = r > g ? r : g, min = r < g ? r : g;
	if (b > max) max = b;
	if (b < min) min = b;
	int sum = max + min, d = max - min;
	*l = (sum * 240 + 255) / 510;
	if (!d) { *h = 160; *s = 0; return; }
	*s = (d * 240 + (sum <= 255 ? sum : 510 - sum) / 2) / (sum <= 255 ? sum : 510 - sum);
	int rd = ((max - r) * 40 + d / 2) / d, gd = ((max - g) * 40 + d / 2) / d, bd = ((max - b) * 40 + d / 2) / d;
	int t = r == max ? bd - gd : g == max ? 80 + rd - bd : 160 + gd - rd;
	*h = (t + 240) % 240;
}
static int hue(int m1, int m2, int h) {
	h = (h + 240) % 240;
	return h < 40 ? m1 + ((m2 - m1) * h + 20) / 40 : h < 120 ? m2 : h < 160 ? m1 + ((m2 - m1) * (160 - h) + 20) / 40 : m1;
}
static uint32_t hls_rgb(int h, int l, int s) {
	if (!s) { int v = l * 255 / 240; return v | v << 8 | v << 16; }
	int m2 = l <= 120 ? (l * (240 + s) + 120) / 240 : l + s - (l * s + 120) / 240, m1 = 2 * l - m2;
	int r = (hue(m1, m2, h + 80) * 255 + 120) / 240, g = (hue(m1, m2, h) * 255 + 120) / 240, b = (hue(m1, m2, h - 80) * 255 + 120) / 240;
	return (r & 255) | (g & 255) << 8 | (uint32_t)(b & 255) << 16;
}
W(void, ColorRGBToHLS, uint32_t c, uint16_t *h, uint16_t *l, uint16_t *s) { int a, b, d; rgb_hls(c, &a, &b, &d); *h = a; *l = b; *s = d; }
W(uint32_t, ColorHLSToRGB, uint16_t h, uint16_t l, uint16_t s) { return hls_rgb(h, l > 240 ? 240 : l, s > 240 ? 240 : s); }
W(uint32_t, ColorAdjustLuma, uint32_t c, int n, BOOL scale) { // n en milliemes ; scale : part du chemin vers blanc ou noir (a 2 unites pres de Windows)
	if (!n) return c;
	int h, l, s;
	rgb_hls(c, &h, &l, &s);
	if (scale) l = n > 0 ? l + (240 - l) * n / 1000 : l + l * n / 1000;
	else l += n * 240 / 1000;
	return hls_rgb(h, l < 0 ? 0 : l > 240 ? 240 : l, s);
}
W(void, PathStripPathW, wchar16 *p) {
	wchar16 *last = p;
	for (wchar16 *s = p; *s; s++) if ((*s == '\\' || *s == '/' || *s == ':') && s[1] && s[1] != '\\' && s[1] != '/') last = s + 1;
	if (last != p) memmove(p, last, (wlen(last) + 1) * 2);
}
W(void, PathStripPathA, char *p) {
	char *last = p;
	for (char *s = p; *s; s++) if ((*s == '\\' || *s == '/' || *s == ':') && s[1] && s[1] != '\\' && s[1] != '/') last = s + 1;
	if (last != p) memmove(p, last, strlen(last) + 1);
}
static int drive_of(uint32_t a, uint32_t b) { return b == ':' && (a | 32) >= 'a' && (a | 32) <= 'z' ? (int)(a | 32) - 'a' : -1; }
W(int, PathGetDriveNumberW, const wchar16 *p) { return p && p[0] ? drive_of(p[0], p[1]) : -1; }
W(int, PathGetDriveNumberA, const char *p) { return p && p[0] ? drive_of((uint8_t)p[0], (uint8_t)p[1]) : -1; }
W(BOOL, PathIsNetworkPathW, const wchar16 *p) { return p && p[0] == '\\' && p[1] == '\\' && p[2] != '?'; }
W(BOOL, PathIsNetworkPathA, const char *p) { return p && p[0] == '\\' && p[1] == '\\' && p[2] != '?'; }
// « C:\dossier\...\fichier.txt » en cch - 1 caracteres au plus.
W(BOOL, PathCompactPathExW, wchar16 *out, const wchar16 *src, unsigned cch, DWORD flags) {
	(void)flags;
	if (!out || !src || !cch) return 0;
	size_t n = wlen(src), max = cch - 1;
	if (n <= max) { memcpy(out, src, (n + 1) * 2); return 1; }
	size_t name = n;
	while (name && src[name - 1] != '\\' && src[name - 1] != '/') name--;
	if (name) name--; // avec la barre
	size_t tail = n - name, head = 0, o = 0;
	if (name && max >= tail + 3) head = max - tail - 3;
	else if (!name) { head = max > 3 ? max - 3 : 0; tail = 0; }
	else tail = 0;
	memcpy(out, src, head * 2); o = head;
	for (int i = 0; i < 3 && o < max; i++) out[o++] = '.';
	if (tail) { memcpy(out + o, src + name, tail * 2); o += tail; }
	else if (name) for (size_t i = name; o < max && src[i]; i++) out[o++] = src[i];
	out[o] = 0;
	return 1;
}
// « file:///C:/a%20b » -> « C:\a b »
W(long, PathCreateFromUrlW, const wchar16 *url, wchar16 *path, DWORD *size, DWORD flags) {
	(void)flags;
	if (!url || !path || !size || !*size) return (long)0x80070057;
	char *u = u8dup(url), *s = u, *o = u;
	if (strncasecmp(s, "file:", 5)) { free(u); return (long)0x80070057; }
	s += 5;
	int bars = 0;
	while (s[bars] == '/' || s[bars] == '\\') bars++;
	s += bars;
	bool host = bars == 2 && drive_of((uint8_t)s[0], s[1] == '|' ? ':' : (uint8_t)s[1]) < 0 && strncasecmp(s, "localhost", 9);
	if (bars == 2 && !strncasecmp(s, "localhost/", 10)) s += 10;
	char *r = malloc(strlen(s) + 3);
	o = r;
	if (host) { *o++ = '\\'; *o++ = '\\'; }
	for (; *s; s++) {
		unsigned c;
		if (*s == '%' && sscanf(s + 1, "%2x", &c) == 1 && s[1] && s[2]) { *o++ = c; s += 2; }
		else *o++ = *s == '/' ? '\\' : *s;
	}
	*o = 0;
	if (r[0] && r[1] == '|') r[1] = ':';
	int need = u8_to_u16(r, -1, NULL, 0);
	long hr = 0;
	if ((DWORD)need >= *size) { *size = need + 1; hr = (long)0x80004003; }
	else { u8_to_u16(r, -1, path, *size); *size = need; }
	free(r); free(u);
	return hr;
}
// Aucune association : la documentation rend « pas d'association » (HRESULT de 1155).
W(long, AssocQueryStringW, DWORD flags, int str, const wchar16 *assoc, const wchar16 *extra, wchar16 *out, DWORD *n) {
	(void)flags; (void)str; (void)assoc; (void)extra;
	if (out && n && *n) out[0] = 0;
	return (long)0x80070483;
}

// --- dbghelp : pas de symboles, mais les modules charges et les en-tetes -------------------------------------------------
static DWORD sym_options = 2;
W(DWORD, SymSetOptions, DWORD o) { return sym_options = o; }
W(DWORD, SymGetOptions, void) { return sym_options; }
W(BOOL, SymInitialize, HANDLE p, const char *path, BOOL all) { (void)p; (void)path; (void)all; return 1; }
W(BOOL, SymInitializeW, HANDLE p, const wchar16 *path, BOOL all) { (void)p; (void)path; (void)all; return 1; }
W(BOOL, SymCleanup, HANDLE p) { (void)p; return 1; }
W(BOOL, SymFromAddr, HANDLE p, win_u64 a, win_u64 *disp, void *info) { (void)p; (void)a; (void)disp; (void)info; FAIL(487); }
W(BOOL, SymGetLineFromAddr64, HANDLE p, win_u64 a, DWORD *disp, void *line) { (void)p; (void)a; (void)disp; (void)line; FAIL(487); }
W(win_u64, SymGetModuleBase64, HANDLE p, win_u64 a) {
	(void)p;
	Module *m = module_at((void *)(uintptr_t)a);
	if (!m) FAIL(126);
	return (uintptr_t)m->base;
}
W(BOOL, SymGetModuleInfo64, HANDLE p, win_u64 a, void *info) { (void)p; (void)a; (void)info; FAIL(1168); }
W(void *, ImageNtHeader, uint8_t *base) {
	uint32_t off;
	if (!base || base[0] != 'M' || base[1] != 'Z') FAIL(193);
	memcpy(&off, base + 0x3c, 4);
	if (off > 1 << 20 || memcmp(base + off, "PE\0\0", 4)) FAIL(193);
	return base + off;
}
W(BOOL, MiniDumpWriteDump, HANDLE p, DWORD pid, HANDLE f, int type, void *ex, void *user, void *cb) { (void)p; (void)pid; (void)f; (void)type; (void)ex; (void)user; (void)cb; SETERR(0x80004001); return 0; }

// --- reseau disponible (sensapi) ---------------------------------------------------------------------------------------------
static bool network_alive(void) {
	struct ifaddrs *a, *i;
	if (getifaddrs(&a)) return false;
	bool ok = false;
	for (i = a; i && !ok; i = i->ifa_next) ok = i->ifa_addr && (i->ifa_addr->sa_family == 2 || i->ifa_addr->sa_family == 10) && i->ifa_flags & IFF_UP && i->ifa_flags & IFF_RUNNING && !(i->ifa_flags & IFF_LOOPBACK);
	freeifaddrs(a);
	return ok;
}
W(BOOL, IsNetworkAlive, DWORD *flags) { SETERR(0); bool ok = network_alive(); if (flags) *flags = ok ? 1 : 0; return ok; }
W(BOOL, IsDestinationReachableW, const wchar16 *dest, void *info) { (void)dest; (void)info; if (!network_alive()) FAIL(1231); return 1; }
W(BOOL, IsDestinationReachableA, const char *dest, void *info) { (void)dest; (void)info; if (!network_alive()) FAIL(1231); return 1; }

// --- sessions (wtsapi32), materiel (cfgmgr32, setupapi, powrprof), partages (netapi32) -------------------------------------
W(void, WTSFreeMemory, void *p) { heap_free(p); }
static BOOL wts_query(HANDLE server, DWORD session, int cls, void **out, DWORD *bytes, bool wide) {
	if (server || (session != 1 && session != 0xffffffffu) || !out || !bytes) FAIL(87);
	const char *s = cls == 5 ? "beret" : cls == 7 ? "BERETOS" : cls == 6 ? "Console" : NULL;
	if (s) {
		size_t n = strlen(s) + 1;
		void *p = heap_alloc(n * 2, true);
		if (wide) u8_to_u16(s, -1, p, n); else memcpy(p, s, n);
		*out = p; *bytes = wide ? n * 2 : n;
		return 1;
	}
	if (cls != 4 && cls != 8 && cls != 16) FAIL(50); // numero de session, etat (actif), protocole (console)
	DWORD *v = heap_alloc(4, true);
	*v = cls == 4 ? 1 : 0;
	*out = v; *bytes = cls == 16 ? 2 : 4;
	return 1;
}
W(BOOL, WTSQuerySessionInformationW, HANDLE s, DWORD id, int cls, void **out, DWORD *n) { return wts_query(s, id, cls, out, n, true); }
W(BOOL, WTSQuerySessionInformationA, HANDLE s, DWORD id, int cls, void **out, DWORD *n) { return wts_query(s, id, cls, out, n, false); }
// Aucun peripherique n'est montre : listes vides.
W(DWORD, CM_Get_Device_ID_List_SizeW, uint32_t *n, const wchar16 *filter, uint32_t flags) { (void)filter; (void)flags; if (!n) return 3; *n = 1; return 0; }
W(DWORD, CM_Get_Device_ID_ListW, const wchar16 *filter, wchar16 *b, uint32_t n, uint32_t flags) { (void)filter; (void)flags; if (!b || !n) return 3; b[0] = 0; return 0; }
W(HANDLE, SetupDiGetClassDevsW, const void *guid, const wchar16 *enumerator, HANDLE parent, DWORD flags) { (void)guid; (void)enumerator; (void)parent; (void)flags; SETERR(50); return (HANDLE)-1; }
W(BOOL, SetupDiDestroyDeviceInfoList, HANDLE h) { (void)h; FAIL(6); }
W(BOOL, SetupDiOpenDeviceInterfaceW, HANDLE h, const wchar16 *path, DWORD flags, void *data) { (void)h; (void)path; (void)flags; (void)data; FAIL(6); }
W(BOOL, SetupDiGetDeviceInterfaceDetailW, HANDLE h, void *data, void *detail, DWORD n, DWORD *need, void *dev) { (void)h; (void)data; (void)detail; (void)n; (void)need; (void)dev; FAIL(6); }
W(HANDLE, SetupDiOpenDevRegKey, HANDLE h, void *dev, DWORD scope, DWORD profile, DWORD type, DWORD access) { (void)h; (void)dev; (void)scope; (void)profile; (void)type; (void)access; SETERR(6); return (HANDLE)-1; }
W(long, CallNtPowerInformation, int level, void *in, DWORD nin, void *out, DWORD nout) { (void)level; (void)in; (void)nin; (void)out; (void)nout; return (long)0xc00000bb; }
W(DWORD, NetShareEnum, const wchar16 *server, DWORD level, void **buf, DWORD max, DWORD *read, DWORD *total, DWORD *resume) {
	(void)server; (void)level; (void)max; (void)resume;
	if (buf) *buf = NULL;
	if (read) *read = 0;
	if (total) *total = 0;
	return 2114; // NERR_ServerNotStarted : rien n'est partage
}

// --- advapi32 ---------------------------------------------------------------------------------------------------------------
// Pas de coffre de mots de passe : lecture « introuvable », ecriture refusee.
W(BOOL, CredReadW, const wchar16 *t, DWORD type, DWORD f, void **c) { (void)t; (void)type; (void)f; if (c) *c = NULL; FAIL(1168); }
W(BOOL, CredWriteW, const void *c, DWORD f) { (void)c; (void)f; FAIL(1312); }
W(BOOL, CredDeleteW, const wchar16 *t, DWORD type, DWORD f) { (void)t; (void)type; (void)f; FAIL(1168); }
W(void, CredFree, void *p) { heap_free(p); }
W(BOOL, CryptImportKey, uintptr_t prov, const uint8_t *data, DWORD n, uintptr_t pub, DWORD flags, uintptr_t *key) { (void)prov; (void)data; (void)n; (void)pub; (void)flags; if (key) *key = 0; FAIL(0x80090008); }
W(BOOL, CryptEncrypt, uintptr_t key, uintptr_t hash, BOOL final, DWORD flags, uint8_t *data, DWORD *n, DWORD cap) { (void)key; (void)hash; (void)final; (void)flags; (void)data; (void)n; (void)cap; FAIL(0x80090003); }
W(BOOL, CryptDestroyKey, uintptr_t key) { (void)key; FAIL(87); }
// Devine si un texte est en UTF-16 : marque en tete, ou des caracteres latins (octet haut nul) en majorite.
W(BOOL, IsTextUnicode, const uint8_t *b, int n, int *result) {
	int want = result ? *result : 0xffff, found = 0;
	if (b && n >= 2) {
		if (b[0] == 0xff && b[1] == 0xfe) found |= 8;  // signature
		if (b[0] == 0xfe && b[1] == 0xff) found |= 0x80; // signature a l'envers
		int pairs = n / 2, high = 0, low = 0, nul = 0;
		for (int i = 0; i + 1 < n; i += 2) { high += !b[i + 1] && b[i]; low += !b[i] && b[i + 1]; nul += !b[i] && !b[i + 1]; }
		if (high * 2 > pairs) found |= 2;   // statistiques
		if (low * 2 > pairs) found |= 0x20;
		if (high) found |= 0x4;             // caracteres de controle et octets nuls
		if (nul) found |= 0x1000;
		if (n & 1) found |= 0x200;          // taille impaire
	}
	found &= want;
	if (result) *result = found;
	return !(found & (0xf0 | 0xf00)) && found & (0x0f | 0x1000) && (found & (8 | 2));
}
W(long, RegCreateKeyTransactedW, HANDLE k, const wchar16 *sub, DWORD r, wchar16 *cls, DWORD opt, DWORD access, void *sa, HANDLE *out, DWORD *disp, HANDLE t, void *ext) {
	(void)k; (void)sub; (void)r; (void)cls; (void)opt; (void)access; (void)sa; (void)disp; (void)t; (void)ext;
	if (out) *out = NULL;
	return 6801; // ERROR_TRANSACTIONS_UNSUPPORTED_REMOTE : pas de transactions
}
W(long, RegOpenKeyTransactedW, HANDLE k, const wchar16 *sub, DWORD opt, DWORD access, HANDLE *out, HANDLE t, void *ext) { (void)k; (void)sub; (void)opt; (void)access; (void)t; (void)ext; if (out) *out = NULL; return 6801; }

// --- imm32 : aucun editeur de saisie (IME) ---------------------------------------------------------------------------------
W(HANDLE, ImmGetDefaultIMEWnd, HANDLE h) { (void)h; return NULL; }
W(BOOL, ImmGetOpenStatus, HANDLE c) { (void)c; return 0; }
W(BOOL, ImmNotifyIME, HANDLE c, DWORD a, DWORD i, DWORD v) { (void)c; (void)a; (void)i; (void)v; return 0; }
W(BOOL, ImmSetCandidateWindow, HANDLE c, void *f) { (void)c; (void)f; return 0; }
W(BOOL, ImmSetCompositionStringW, HANDLE c, DWORD i, void *comp, DWORD n, void *read, DWORD m) { (void)c; (void)i; (void)comp; (void)n; (void)read; (void)m; return 0; }
W(uintptr_t, ImmEscapeW, HANDLE kl, HANDLE c, unsigned e, void *d) { (void)kl; (void)c; (void)e; (void)d; return 0; }
W(unsigned, ImmGetVirtualKey, HANDLE h) { (void)h; return 0xe5; }

// --- uxtheme : aucun theme ouvert (OpenThemeData rend NULL), tout le reste refuse la poignee ------------------------------
#define THEME5(n) W(long, n, HANDLE t, int p, int s, int i, void *o) { (void)t; (void)p; (void)s; (void)i; (void)o; return HR_HANDLE; }
THEME5(GetThemeColor) THEME5(GetThemeBool) THEME5(GetThemeInt) THEME5(GetThemeEnumValue) THEME5(GetThemePropertyOrigin)
W(long, GetThemeFont, HANDLE t, HANDLE dc, int p, int s, int i, void *o) { (void)t; (void)dc; (void)p; (void)s; (void)i; (void)o; return HR_HANDLE; }
W(long, GetThemeMargins, HANDLE t, HANDLE dc, int p, int s, int i, const void *r, void *o) { (void)t; (void)dc; (void)p; (void)s; (void)i; (void)r; (void)o; return HR_HANDLE; }
W(long, GetThemePartSize, HANDLE t, HANDLE dc, int p, int s, const void *r, int kind, void *o) { (void)t; (void)dc; (void)p; (void)s; (void)r; (void)kind; (void)o; return HR_HANDLE; }
W(long, GetThemeBackgroundContentRect, HANDLE t, HANDLE dc, int p, int s, const void *r, void *o) { (void)t; (void)dc; (void)p; (void)s; (void)r; (void)o; return HR_HANDLE; }
W(long, GetThemeBackgroundRegion, HANDLE t, HANDLE dc, int p, int s, const void *r, void *o) { (void)t; (void)dc; (void)p; (void)s; (void)r; (void)o; return HR_HANDLE; }
W(long, DrawThemeBackground, HANDLE t, HANDLE dc, int p, int s, const void *r, const void *clip) { (void)t; (void)dc; (void)p; (void)s; (void)r; (void)clip; return HR_HANDLE; }
W(long, DrawThemeParentBackground, HANDLE h, HANDLE dc, const void *r) { (void)h; (void)dc; (void)r; return HR_NOTIMPL; }
W(long, GetThemeTransitionDuration, HANDLE t, int p, int from, int to, int prop, DWORD *ms) { (void)t; (void)p; (void)from; (void)to; (void)prop; if (ms) *ms = 0; return HR_HANDLE; }
W(BOOL, IsThemeBackgroundPartiallyTransparent, HANDLE t, int p, int s) { (void)t; (void)p; (void)s; return 0; }
W(long, GetCurrentThemeName, wchar16 *f, int nf, wchar16 *c, int nc, wchar16 *s, int ns) { (void)f; (void)nf; (void)c; (void)nc; (void)s; (void)ns; return (long)0x80070490; }
W(long, SetWindowThemeAttribute, HANDLE h, int a, void *v, DWORD n) { (void)h; (void)a; (void)v; (void)n; return 0; } // sans theme, rien a retirer
W(long, GetThemeSysFont, HANDLE t, int id, void *font) { (void)t; (void)id; (void)font; return HR_HANDLE; }
W(long, DwmEnableBlurBehindWindow, HANDLE h, const void *b) { (void)h; (void)b; return (long)0x80263001; } // composition desactivee

// --- crypt32 : signatures de fichiers, PFX et chaines personnalisees non geres ----------------------------------------------
W(BOOL, CryptQueryObject, DWORD type, const void *obj, DWORD content, DWORD format, DWORD flags, DWORD *enc, DWORD *ct, DWORD *ft, HANDLE *store, HANDLE *msg, const void **ctx) {
	(void)type; (void)obj; (void)content; (void)format; (void)flags; (void)enc; (void)ct; (void)ft;
	if (store) *store = NULL;
	if (msg) *msg = NULL;
	if (ctx) *ctx = NULL;
	FAIL(0x80092009); // CRYPT_E_NO_MATCH
}
W(BOOL, CryptMsgGetParam, HANDLE m, DWORD p, DWORD i, void *d, DWORD *n) { (void)m; (void)p; (void)i; (void)d; (void)n; FAIL(6); }
W(BOOL, CryptMsgClose, HANDLE m) { return !m; }
W(BOOL, CryptDecodeObjectEx, DWORD enc, const char *type, const uint8_t *in, DWORD n, DWORD flags, void *para, void *out, DWORD *got) { (void)enc; (void)type; (void)in; (void)n; (void)flags; (void)para; (void)out; (void)got; FAIL(2); }
W(BOOL, CryptImportPublicKeyInfoEx2, DWORD enc, void *info, DWORD flags, void *aux, HANDLE *key) { (void)enc; (void)info; (void)flags; (void)aux; if (key) *key = NULL; FAIL(0x80090008); }
W(BOOL, CertCreateCertificateChainEngine, void *config, HANDLE *engine) { (void)config; if (engine) *engine = NULL; FAIL(50); }
W(void, CertFreeCertificateChainEngine, HANDLE e) { (void)e; }
W(BOOL, CertFreeCTLContext, const void *c) { (void)c; return 1; }
W(BOOL, CertFreeCRLContext, const void *c) { (void)c; return 1; }
W(DWORD, CertNameToStrW, DWORD enc, const void *name, DWORD type, wchar16 *out, DWORD n) { (void)enc; (void)name; (void)type; if (out && n) out[0] = 0; return 1; }
W(void *, PFXImportCertStore, const void *blob, const wchar16 *pwd, DWORD flags) { (void)blob; (void)pwd; (void)flags; SETERR(50); return NULL; }
W(BOOL, PFXIsPFXBlob, const uint32_t *blob) { // SEQUENCE { INTEGER 3, ... }
	if (!blob) return 0;
	const uint8_t *p = *(const uint8_t *const *)((const char *)blob + sizeof(void *));
	uint32_t n = blob[0];
	if (n < 7 || p[0] != 0x30) return 0;
	uint32_t at = p[1] & 0x80 ? 2 + (p[1] & 0x7f) : 2;
	return at + 3 <= n && p[at] == 2 && p[at + 1] == 1 && p[at + 2] == 3;
}

// --- ole32 ------------------------------------------------------------------------------------------------------------------
W(long, OleRun, void ***obj) { // lance l'objet s'il sait l'etre (IRunnableObject), sinon rien a faire
	static const uint8_t iid[16] = {0x26, 1, 0, 0, 0, 0, 0, 0, 0xc0, 0, 0, 0, 0, 0, 0, 0x46};
	if (!obj) return (long)0x80070057;
	void ***run = NULL;
	if (((long (WINAPI *)(void *, const void *, void *))(*obj)[0])(obj, iid, &run) < 0 || !run) return 0;
	long r = ((long (WINAPI *)(void *, void *))(*run)[4])(run, NULL);
	((uint32_t (WINAPI *)(void *))(*run)[2])(run);
	return r;
}
W(long, CreateBindCtx, DWORD r, void **out) { (void)r; if (out) *out = NULL; return HR_NOTIMPL; }
W(long, GetRunningObjectTable, DWORD r, void **out) { (void)r; if (out) *out = NULL; return HR_NOTIMPL; }
W(long, OleSetClipboard, void *obj) { return obj ? (long)0x800401d0 : 0; } // le presse-papiers OLE ne s'ouvre pas
W(long, OleGetClipboard, void **out) { if (out) *out = NULL; return (long)0x800401d0; }
W(long, OleFlushClipboard, void) { return 0; }
W(long, OleIsCurrentClipboard, void *obj) { (void)obj; return 1; } // S_FALSE

// --- shell32 ----------------------------------------------------------------------------------------------------------------
W(long, SHOpenFolderAndSelectItems, const void *folder, unsigned n, const void **items, DWORD flags) { (void)folder; (void)n; (void)items; (void)flags; return HR_FAIL; }
W(long, Shell_NotifyIconGetRect, const void *id, void *r) { (void)id; (void)r; return HR_FAIL; }
W(long, SHGetStockIconInfo, int id, unsigned flags, void *info) { (void)id; (void)flags; (void)info; return HR_FAIL; }
