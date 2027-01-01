// msvcrt / ucrtbase / api-ms-win-crt-* : la bibliotheque C vue par les programmes Windows.
#include "noyau.h"
#include "vite.h"
#include <ctype.h>
#include <dirent.h>
#include <locale.h>
#include <math.h>
#include <signal.h>
#include <stdarg.h>
#include <sys/wait.h>
#include <fcntl.h>
#include <time.h>
#include <wchar.h>
#include <wctype.h>
#include "langue.h"

#define C(ret, name, ...) static CRTAPI ret c_##name(__VA_ARGS__); EXPORT(#name, c_##name) static CRTAPI ret c_##name(__VA_ARGS__)
#define C_AS(label, ret, name, ...) static CRTAPI ret c_##name(__VA_ARGS__); EXPORT(label, c_##name) static CRTAPI ret c_##name(__VA_ARGS__)
#define DATA(name, var) EXPORT(name, var)

static __thread int c_errno;
static void seterr(void) { c_errno = errno == ENOENT ? 2 : errno == EACCES ? 13 : errno == EEXIST ? 17 : errno == ENOMEM ? 12 : errno == ERANGE ? 34 : errno == EINVAL ? 22 : errno; }
C(int *, _errno, void) { return &c_errno; }
C(int, _set_errno, int e) { c_errno = e; return 0; }
C(int, _get_errno, int *e) { *e = c_errno; return 0; }
C_AS("__doserrno", uint32_t *, doserrno, void) { return &teb()->last_error; }

// En 32 bits, les programmes Windows reglent le x87 sur 53 bits ; la libc suppose la precision etendue (printf,
// strtod, maths) : on la retablit le temps de l'appel. round et compagnie sont refaits sans dependre du x87,
// car le dessin des textes s'en sert aussi (sinon tout le texte se superpose a gauche).
#ifdef __i386__
static uint16_t x87_etendu(void) { uint16_t o, e; __asm__ volatile("fnstcw %0" : "=m"(o)); e = o | 0x300; __asm__ volatile("fldcw %0" :: "m"(e)); return o; }
static void x87_rendre(const uint16_t *o) { __asm__ volatile("fldcw %0" :: "m"(*o)); }
#define X87 uint16_t cw0 __attribute__((cleanup(x87_rendre))) = x87_etendu()
float roundf(float x) { return __builtin_truncf(x + __builtin_copysignf(0.49999997f, x)); }
double round(double x) { return __builtin_trunc(x + __builtin_copysign(0.49999999999999994, x)); }
long lroundf(float x) { return (long)roundf(x); }
long lround(double x) { return (long)round(x); }
long long llroundf(float x) { return (long long)roundf(x); }
long long llround(double x) { return (long long)round(x); }
#else
#define X87 (void)0
#endif

// --- formats ------------------------------------------------------------------------------
typedef struct { char *s; size_t n, cap; } Buf;
static void add(Buf *b, const char *s, size_t n) {
	if (b->n + n + 1 > b->cap) { b->cap = (b->n + n) * 2 + 128; b->s = realloc(b->s, b->cap); }
	memcpy(b->s + b->n, s, n);
	b->n += n;
	b->s[b->n] = 0;
}
static void pad(Buf *b, int n) { while (n-- > 0) add(b, " ", 1); }
// %d %i %u %x %X %o, avec drapeaux, largeur et precision (regles du C).
static void entier(Buf *b, uint64_t v, bool signe, char conv, const char *flags, bool left, int width, int prec) {
	char t[24], pre[3], *e = t + sizeof t, *p = e;
	int np = 0;
	bool diese = false, zero = false, plus = false, blanc = false;
	for (; *flags; flags++) { diese |= *flags == '#'; zero |= *flags == '0'; plus |= *flags == '+'; blanc |= *flags == ' '; }
	if (signe) { if ((int64_t)v < 0) { v = -v; pre[np++] = '-'; } else if (plus) pre[np++] = '+'; else if (blanc) pre[np++] = ' '; }
	bool nul = !v;
	if (conv == 'x' || conv == 'X') { const char *c = conv == 'x' ? "0123456789abcdef" : "0123456789ABCDEF"; for (; v; v >>= 4) *--p = c[v & 15]; if (diese && !nul) { pre[np++] = '0'; pre[np++] = conv; } }
	else if (conv == 'o') { for (; v; v >>= 3) *--p = '0' + (v & 7); if (diese && prec <= e - p) prec = e - p + 1; }
	else {
		for (; v >> 32; v /= 10) *--p = '0' + v % 10;
		for (uint32_t u = v; u; u /= 10) *--p = '0' + u % 10;
	}
	int nd = e - p, z = (prec < 0 ? 1 : prec) - nd;
	if (z < 0) z = 0;
	if (prec < 0 && zero && !left && width > np + nd + z) z = width - np - nd;
	int vide = width - np - z - nd;
	if (!left) pad(b, vide);
	add(b, pre, np);
	while (z > 0) { int k = z < 32 ? z : 32; add(b, "00000000000000000000000000000000", k); z -= k; }
	add(b, p, nd);
	if (left) pad(b, vide);
}
// Format facon Windows : long sur 32 bits, %S et %ls en UTF-16, %I64d, arguments de 8 octets chacun.
int win_format(char **out, const char *f, const uintptr_t *a, bool wide) {
	X87;
	Buf b = {0};
	add(&b, "", 0);
	while (*f) {
		const char *p = strchr(f, '%');
		if (!p) { add(&b, f, strlen(f)); break; }
		add(&b, f, p - f);
		f = p + 1;
		char flags[8];
		int nf = 0, width = -1, prec = -1, len = 0; // len : -2 hh, -1 h, 0, 1 l/w, 2 64 bits
		while (*f && strchr("-+ #0'", *f)) { if (nf < 6 && *f != '\'') flags[nf++] = *f; f++; }
		if (*f == '*') { width = (int)*a++; f++; if (width < 0) { width = -width; flags[nf++] = '-'; } }
		else while (*f >= '0' && *f <= '9') width = (width < 0 ? 0 : width * 10) + *f++ - '0';
		if (*f == '.') { f++; prec = 0; if (*f == '*') { prec = (int)*a++; f++; } else while (*f >= '0' && *f <= '9') prec = prec * 10 + *f++ - '0'; }
		for (;;) {
			if (*f == 'h') { len--; f++; }
			else if (*f == 'l') { len++; f++; }
			else if (*f == 'w') { len = 1; f++; }
			else if (*f == 'L') { f++; }
			else if (*f == 'j') { len = 2; f++; }
			else if (*f == 'z' || *f == 't') { len = sizeof(void *) / 4; f++; } // taille d'un pointeur
			else if (!strncmp(f, "I64", 3)) { len = 2; f += 3; }
			else if (!strncmp(f, "I32", 3)) f += 3;
			else if (*f == 'I') { len = sizeof(void *) / 4; f++; }
			else break;
		}
		flags[nf] = 0;
		char conv = *f ? *f++ : 0, spec[32], tmp[512];
		bool left = strchr(flags, '-') != NULL;
		if (width > 1 << 20) width = 1 << 20;
		if (prec > 1 << 20) prec = 1 << 20;
		if (!conv) break;
		if (conv == '%') { add(&b, "%", 1); continue; }
		if (strchr("diouxX", conv)) {
			uint64_t v = len >= 2 ? va64(&a) : *a++;
			bool sg = conv == 'd' || conv == 'i';
			if (len <= -2) v = sg ? (uint64_t)(int8_t)v : (uint8_t)v;
			else if (len == -1) v = sg ? (uint64_t)(int16_t)v : (uint16_t)v;
			else if (len < 2) v = sg ? (uint64_t)(int32_t)v : (uint32_t)v;
			entier(&b, v, sg, conv, flags, left, width, prec > 500 ? 500 : prec);
		} else if (strchr("fFeEgGaA", conv)) {
			double d;
			uint64_t u = va64(&a);
			memcpy(&d, &u, 8);
			snprintf(spec, sizeof spec, "%%%s*.*%c", flags, conv);
			int w = width < 0 ? 0 : width, n = snprintf(tmp, sizeof tmp, spec, w, prec, d);
			char *t = tmp;
			if (n >= (int)sizeof tmp) { t = malloc(n + 1); snprintf(t, n + 1, spec, w, prec, d); }
			char dec = crt_nombres()->dec, *p;
			if (dec != '.' && (p = strchr(t, '.'))) *p = dec;
			add(&b, t, n);
			if (t != tmp) free(t);
		} else if (conv == 'p') {
			int n = snprintf(tmp, sizeof tmp, "%0*llX", (int)sizeof(void *) * 2, (unsigned long long)*a++);
			if (!left) pad(&b, width - n);
			add(&b, tmp, n);
			if (left) pad(&b, width - n);
		} else if (conv == 'c' || conv == 'C') {
			bool w = len > 0 || (len == 0 && (conv == 'C') != wide);
			wchar16 c = *a++;
			int n = 1;
			if (w) n = u16_to_u8(&c, 1, tmp, 8);
			else tmp[0] = c;
			if (!left) pad(&b, width - 1);
			add(&b, tmp, n);
			if (left) pad(&b, width - 1);
		} else if (conv == 's' || conv == 'S') {
			bool w = len > 0 || (len == 0 && (conv == 'S') != wide);
			const void *s = (const void *)*a++;
			char *conv8 = NULL;
			int n;
			if (!s) { s = "(null)"; w = false; }
			if (w) {
				const wchar16 *ws = s;
				int l = 0;
				while ((prec < 0 || l < prec) && ws[l]) l++;
				n = u16_to_u8(ws, l, NULL, 0);
				conv8 = malloc(n + 1);
				u16_to_u8(ws, l, conv8, n + 1);
				s = conv8;
			} else n = prec < 0 ? (int)strlen(s) : (int)strnlen(s, prec);
			if (!left) pad(&b, width - n);
			add(&b, s, n);
			if (left) pad(&b, width - n);
			free(conv8);
		} else if (conv == 'n') a++; // ignore : jamais d'ecriture par un format
		else { add(&b, "%", 1); add(&b, &conv, 1); }
	}
	*out = b.s;
	return b.n;
}
static double lstrtod(const char *s, char **end) {
	char dec = crt_nombres()->dec, b[512], *e;
	if (dec == '.') return strtod(s, end);
	size_t i = 0;
	for (; s[i] && i < sizeof b - 1; i++) b[i] = s[i] == dec ? '.' : s[i] == '.' ? 1 : s[i];
	b[i] = 0;
	double v = strtod(b, &e);
	if (end) *end = (char *)s + (e - b);
	return v;
}
static __thread size_t scanned; // caracteres lus par le dernier win_scan
static int win_scan(const char *s, const char *f, const uintptr_t *a) {
	X87;
	const char *start = s;
	int got = 0;
	bool any = false;
	while (*f) {
		if (isspace((uint8_t)*f)) { while (isspace((uint8_t)*s)) s++; f++; continue; }
		if (*f != '%' || f[1] == '%') { if (*f == '%') f++; if (*s != *f) break; s++; f++; continue; }
		f++;
		bool skip = false;
		if (*f == '*') { skip = true; f++; }
		int width = 0, len = 0;
		while (isdigit((uint8_t)*f)) width = width * 10 + *f++ - '0';
		for (;;) {
			if (*f == 'h') { len--; f++; }
			else if (*f == 'l') { len++; f++; }
			else if (*f == 'L' || *f == 'w') f++;
			else if (*f == 'j') { len = 2; f++; }
			else if (*f == 'z') { len = sizeof(void *) / 4; f++; }
			else if (!strncmp(f, "I64", 3)) { len = 2; f += 3; }
			else break;
		}
		char conv = *f++;
		if (conv == 'n') { if (!skip) *(int *)*a++ = s - start; continue; }
		if (conv != 'c' && conv != '[') while (isspace((uint8_t)*s)) s++;
		if (!*s) { if (!any) { scanned = s - start; return -1; } break; }
		if (!width) width = conv == 'c' ? 1 : 1 << 30;
		if (strchr("diouxXp", conv)) {
			char t[128], *e;
			snprintf(t, width < 127 ? width + 1 : 128, "%s", s);
			int base = conv == 'd' || conv == 'u' ? 10 : conv == 'o' ? 8 : conv == 'i' ? 0 : 16;
			unsigned long long v = strtoull(t, &e, base);
			if (e == t) break;
			s += e - t;
			if (!skip) { void *d = (void *)*a++; if (conv == 'p') *(uintptr_t *)d = v; else if (len >= 2) *(uint64_t *)d = v; else if (len == -1) *(uint16_t *)d = v; else if (len <= -2) *(uint8_t *)d = v; else *(uint32_t *)d = v; got++; }
		} else if (strchr("fFeEgGa", conv)) {
			char t[128], *e;
			snprintf(t, width < 127 ? width + 1 : 128, "%s", s);
			double v = lstrtod(t, &e);
			if (e == t) break;
			s += e - t;
			if (!skip) { void *d = (void *)*a++; if (len >= 1) *(double *)d = v; else *(float *)d = v; got++; }
		} else if (conv == 's' || conv == 'c' || conv == '[') {
			char set[256] = {0};
			bool neg = false;
			if (conv == '[') {
				if (*f == '^') { neg = true; f++; }
				if (*f == ']') { set[(uint8_t)']'] = 1; f++; }
				for (; *f && *f != ']'; f++) {
					if (f[1] == '-' && f[2] && f[2] != ']') { for (int c = (uint8_t)*f; c <= (uint8_t)f[2]; c++) set[c] = 1; f += 2; }
					else set[(uint8_t)*f] = 1;
				}
				if (*f) f++;
			}
			char *d = skip ? NULL : (char *)*a++;
			int n = 0;
			while (*s && n < width && (conv == 'c' || (conv == 's' ? !isspace((uint8_t)*s) : set[(uint8_t)*s] != neg))) { if (d) d[n] = *s; s++; n++; }
			if (!n) break;
			if (d) { if (conv != 'c') d[n] = 0; got++; }
		} else break;
		any = true;
	}
	scanned = s - start;
	return got;
}

// --- flux ------------------------------------------------------------------------------------
#define FILE_WIN (sizeof(void *) == 8 ? 48 : 32) // taille de FILE dans msvcrt
typedef struct { FILE *f; int fd; int crlf; char pad[FILE_WIN - sizeof(FILE *) - 8]; } WFile;
_Static_assert(sizeof(WFile) == FILE_WIN, "FILE msvcrt");
static WFile iob[3] = {{0, 0, 0, {0}}, {0, 1, 0, {0}}, {0, 2, 0, {0}}};
static int c_fmode = 0x4000, c_commode;
DATA("_iob", iob)
DATA("_fmode", c_fmode)
DATA("_commode", c_commode)
static FILE *host(WFile *w) {
	if (!w) return NULL;
	if (!w->f && w >= iob && w < iob + 3) w->f = w == iob ? stdin : w == iob + 1 ? stdout : stderr;
	return w->f;
}
// Modes des descripteurs, comme le CRT de Microsoft : texte (« \n » ecrit « \r\n » et inversement, Ctrl+Z finit la
// lecture) sauf demande contraire. FD_U16 / FD_U8 : _setmode(_O_U16TEXT / _O_U8TEXT).
enum { FD_BIN = 1, FD_U16 = 2, FD_U8 = 4, FD_EOF = 8, FD_AHEAD = 16 };
static uint8_t fdm[4096], fdahead[4096];
#define FDM(fd) fdm[(unsigned)(fd) & 4095]
static int mode_flags(int m) { return m & 0x8000 ? FD_BIN : m & 0x30000 ? FD_U16 : m & 0x40000 ? FD_U8 : m & 0x4000 || c_fmode != 0x8000 ? 0 : FD_BIN; }
static size_t wr(FILE *f, int fd, const char *p, size_t n) { // renvoie le nombre d'octets du programme ecrits
	if (FDM(fd) & FD_BIN) return fwrite(p, 1, n, f);
	size_t done = 0;
	while (done < n) {
		const char *q = memchr(p + done, '\n', n - done);
		size_t k = q ? (size_t)(q - p) - done : n - done;
		if (k && fwrite(p + done, 1, k, f) != k) break;
		done += k;
		if (q) { if (fwrite("\r\n", 1, 2, f) != 2) break; done++; }
	}
	return done;
}
static int rd(FILE *f, int fd, int *crlf) {
	int c = getc(f);
	if (crlf) *crlf = 0;
	if (FDM(fd) & FD_BIN) return c;
	if (c == 26) { ungetc(c, f); FDM(fd) |= FD_EOF; return -1; }
	if (c == '\r') { int d = getc(f); if (d == '\n') { if (crlf) *crlf = 1; return d; } if (d >= 0) ungetc(d, f); }
	return c;
}
static void wr16(FILE *f, const wchar16 *w, size_t n) { fwrite(w, 2, n, f); }
// sortie large : UTF-16 brut sur un flux binaire ou _O_U16TEXT (hors terminal), UTF-8 sinon
static bool wide_raw(int fd) { return FDM(fd) & FD_BIN || (FDM(fd) & FD_U16 && !isatty(fd)); }
static void wr_wide(FILE *f, int fd, const wchar16 *w, size_t n) {
	if (!wide_raw(fd)) {
		char t[768];
		while (n) {
			size_t k = n > 250 ? 250 : n;
			if (k < n && w[k - 1] >= 0xd800 && w[k - 1] < 0xdc00) k--;
			wr(f, fd, t, u16_to_u8(w, k, t, sizeof t));
			w += k; n -= k;
		}
		return;
	}
	if (FDM(fd) & FD_BIN) { wr16(f, w, n); return; }
	for (size_t i = 0; i < n; i++) { if (w[i] == '\n') wr16(f, u"\r", 1); wr16(f, w + i, 1); }
}
// pour msvcp_io.c (cin, cout...)
size_t crt_fwrite(const void *p, size_t n, FILE *f) { return wr(f, fileno(f), p, n); }
int crt_getc(FILE *f) { return rd(f, fileno(f), NULL); }
bool crt_putwc(FILE *f, wchar16 c) {
	int fd = fileno(f);
	if (FDM(fd) & (FD_BIN | FD_U16 | FD_U8)) { wr_wide(f, fd, &c, 1); return !ferror(f); }
	char b = c;
	return c < 256 && wr(f, fd, &b, 1) == 1; // locale « C » : un octet, ou echec
}
C(WFile *, __acrt_iob_func, unsigned i) { return &iob[i % 3]; }
C(WFile *, __iob_func, void) { return iob; }
C(WFile *, __p__iob, void) { return iob; } // msvcrt 32 bits : c'est elle qu'appellent les MinGW recents
static WFile *wrap(FILE *f, const char *mode) {
	if (!f) { seterr(); return NULL; }
	// Les programmes MinGW verrouillent un flux avec la CRITICAL_SECTION que msvcrt place juste apres la FILE.
	WFile *w = calloc(1, sizeof *w + 64 + 3 * sizeof(void *));
	w->f = f; w->fd = fileno(f);
	FDM(w->fd) = mode_flags(strchr(mode, 'b') ? 0x8000 : strchr(mode, 't') ? 0x4000 : 0);
	return w;
}
static void clean_mode(const char *m, char *o) { // "r+b,ccs=UTF-8" -> "r+"
	int n = 0;
	for (; *m && *m != ',' && n < 6; m++) if (strchr("rwa+x", *m)) o[n++] = *m;
	o[n] = 0;
}
static void strip_ctrlz(int fd) { // ouverture en lecture et ecriture : le Ctrl+Z final est retire
	struct stat st;
	char c;
	if (!fstat(fd, &st) && S_ISREG(st.st_mode) && st.st_size && pread(fd, &c, 1, st.st_size - 1) == 1 && c == 26 && ftruncate(fd, st.st_size - 1)) {}
}
static WFile *open_stream(const char *path, const char *mode) {
	char p[4096], m[8];
	win2lin(path, p, sizeof p);
	clean_mode(mode, m);
	WFile *w = wrap(fopen(p, m), mode);
	if (w && strchr(m, '+') && *m != 'w' && !(FDM(w->fd) & FD_BIN)) strip_ctrlz(w->fd);
	return w;
}
C(WFile *, fopen, const char *p, const char *m) { return open_stream(p, m); }
C(WFile *, _wfopen, const wchar16 *p, const wchar16 *m) { char *a = u8dup(p), *b = u8dup(m); WFile *w = open_stream(a, b); free(a); free(b); return w; }
C(int, fopen_s, WFile **r, const char *p, const char *m) { *r = open_stream(p, m); return *r ? 0 : c_errno; }
C(int, _wfopen_s, WFile **r, const wchar16 *p, const wchar16 *m) { *r = c__wfopen(p, m); return *r ? 0 : c_errno; }
C(WFile *, _fsopen, const char *p, const char *m, int sh) { (void)sh; return open_stream(p, m); }
C(WFile *, _wfsopen, const wchar16 *p, const wchar16 *m, int sh) { (void)sh; return c__wfopen(p, m); }
C(WFile *, freopen, const char *p, const char *m, WFile *w) {
	if (!p) return w;
	char l[4096], md[8];
	win2lin(p, l, sizeof l);
	clean_mode(m, md);
	FILE *f = freopen(l, md, host(w));
	if (!f) { seterr(); return NULL; }
	w->f = f; w->fd = fileno(f); FDM(w->fd) = mode_flags(strchr(m, 'b') ? 0x8000 : strchr(m, 't') ? 0x4000 : 0);
	return w;
}
C(int, freopen_s, WFile **out, const char *p, const char *m, WFile *w) { *out = c_freopen(p, m, w); return *out ? 0 : c_errno; }
C(int, fclose, WFile *w) {
	if (!host(w)) return -1;
	FDM(w->fd) = 0;
	int r = fclose(w->f);
	w->f = NULL;
	if (w < iob || w >= iob + 3) free(w);
	return r;
}
C(int, _fcloseall, void) { return 0; }
// basic_filebuf branche ses pointeurs sur le tampon de la FILE : on lui en donne un vide, tout passe par fgetc/fputc.
C(int, _get_stream_buffer_pointers, WFile *w, void ***base, void ***ptr, int **count) {
	static void *std[3][3];
	void **v = w >= iob && w < iob + 3 ? std[w - iob] : (void **)((char *)(w + 1) + 64);
	if (base) *base = &v[0];
	if (ptr) *ptr = &v[1];
	if (count) *count = (int *)&v[2];
	return 0;
}
C(int, fflush, WFile *w) { return fflush(w ? host(w) : NULL); }
C(size_t, fread, void *b, size_t s, size_t n, WFile *w) {
	FILE *f = host(w);
	if (!s || !n) return 0;
	if (FDM(w->fd) & FD_BIN) return fread(b, s, n, f);
	char *d = b;
	size_t got = 0, want = s * n;
	flockfile(f);
	for (int c; got < want && (c = rd(f, w->fd, NULL)) >= 0;) d[got++] = c;
	funlockfile(f);
	return got / s;
}
C(size_t, fwrite, const void *b, size_t s, size_t n, WFile *w) { return s && n ? wr(host(w), w->fd, b, s * n) / s : 0; }
C_AS("_fread_nolock", size_t, fread_nl, void *b, size_t s, size_t n, WFile *w) { return c_fread(b, s, n, w); }
C_AS("_fwrite_nolock", size_t, fwrite_nl, const void *b, size_t s, size_t n, WFile *w) { return c_fwrite(b, s, n, w); }
C(int, fgetc, WFile *w) { FILE *f = host(w); return rd(f, w->fd, &w->crlf); }
ALIAS(getc, c_fgetc)
ALIAS(_fgetc_nolock, c_fgetc)
C(int, ungetc, int c, WFile *w) { // rendre un « \n » lu comme « \r\n » remet les deux : ftell reste juste
	FILE *f = host(w);
	if (c == '\n' && w->crlf) { w->crlf = 0; if (ungetc('\n', f) == EOF || ungetc('\r', f) == EOF) return EOF; return c; }
	return ungetc(c, f);
}
C(int, getchar, void) { return c_fgetc(iob); }
C(char *, fgets, char *b, int n, WFile *w) {
	FILE *f = host(w);
	int i = 0, c = 0;
	if (n <= 0) return NULL;
	flockfile(f);
	while (i < n - 1 && (c = rd(f, w->fd, NULL)) >= 0) { b[i++] = c; if (c == '\n') break; }
	funlockfile(f);
	if (!i && n > 1) return NULL;
	b[i] = 0;
	return b;
}
C(char *, gets_s, char *b, size_t n) { if (!c_fgets(b, n, iob)) return NULL; b[strcspn(b, "\n")] = 0; return b; }
C(int, fputc, int c, WFile *w) { char b = c; return wr(host(w), w->fd, &b, 1) == 1 ? (uint8_t)c : EOF; }
ALIAS(putc, c_fputc)
ALIAS(_fputc_nolock, c_fputc)
C(int, putchar, int c) { return c_fputc(c, iob + 1); }
C(int, fputs, const char *s, WFile *w) { size_t n = strlen(s); return wr(host(w), w->fd, s, n) == n ? 0 : EOF; }
C(int, puts, const char *s) { return c_fputs(s, iob + 1) || c_fputc('\n', iob + 1) < 0 ? EOF : 0; }
C(wint_t, fputwc, wchar16 c, WFile *w) { wr_wide(host(w), w->fd, &c, 1); return c; }
ALIAS(putwc, c_fputwc)
C(uint16_t, putwchar, wchar16 c) { c_fputwc(c, iob + 1); return c; }
C(int, fputws, const wchar16 *s, WFile *w) { size_t n = 0; while (s[n]) n++; wr_wide(host(w), w->fd, s, n); return 0; }
C(int, _putws, const wchar16 *s) { c_fputws(s, iob + 1); c_fputwc('\n', iob + 1); return 0; }
static int rdw(WFile *w) { // un caractere large
	FILE *f = host(w);
	if (!(FDM(w->fd) & (FD_BIN | FD_U16))) return c_fgetc(w);
	for (;;) {
		int a = getc(f), b = a < 0 ? -1 : getc(f);
		if (b < 0) return -1;
		int c = a | b << 8;
		if (FDM(w->fd) & FD_BIN) return c;
		if (c == 0xfeff && ftello(f) == 2) continue;
		if (c == 26) { FDM(w->fd) |= FD_EOF; fseeko(f, -2, SEEK_CUR); return -1; }
		if (c == '\r') continue;
		return c;
	}
}
C(wchar16 *, fgetws, wchar16 *b, int n, WFile *w) {
	if (FDM(w->fd) & (FD_BIN | FD_U16)) {
		int i = 0, c;
		while (i < n - 1 && (c = rdw(w)) >= 0) { b[i++] = c; if (c == '\n') break; }
		if (!i) return NULL;
		b[i] = 0;
		return b;
	}
	char *t = malloc(n * 3 + 1);
	if (!c_fgets(t, n, w)) { free(t); return NULL; }
	u8_to_u16(t, -1, b, n);
	free(t);
	return b;
}
C(uint16_t, fgetwc, WFile *w) { int c = rdw(w); return c < 0 ? 0xffff : c; }
ALIAS(getwc, c_fgetwc)
static WFile *moved(WFile *w) { FDM(w->fd) &= ~FD_EOF; w->crlf = 0; return w; }
C(int, fseek, WFile *w, int off, int how) { return fseek(host(moved(w)), off, how); }
C(int, _fseeki64, WFile *w, int64_t off, int how) { return fseeko(host(moved(w)), off, how); }
ALIAS(fseeko64, c__fseeki64)
C(int, ftell, WFile *w) { return ftell(host(w)); }
C(int64_t, _ftelli64, WFile *w) { return ftello(host(w)); }
ALIAS(ftello64, c__ftelli64)
C(void, rewind, WFile *w) { rewind(host(moved(w))); }
C(int, fgetpos, WFile *w, int64_t *p) { *p = ftello(host(w)); return *p < 0; }
C(int, fsetpos, WFile *w, const int64_t *p) { return fseeko(host(moved(w)), *p, SEEK_SET); }
C(int, feof, WFile *w) { return FDM(w->fd) & FD_EOF || feof(host(w)); }
C(int, ferror, WFile *w) { return ferror(host(w)); }
C(void, clearerr, WFile *w) { clearerr(host(moved(w))); }
C(int, setvbuf, WFile *w, char *b, int mode, size_t n) { (void)b; (void)n; if (mode == 4) setvbuf(host(w), NULL, _IONBF, 0); return 0; }
C(void, setbuf, WFile *w, char *b) { if (!b) setvbuf(host(w), NULL, _IONBF, 0); }
C(int, _fileno, WFile *w) { return w->fd; }
ALIAS(fileno, c__fileno)
C(void, _lock_file, WFile *w) { flockfile(host(w)); }
C(void, _unlock_file, WFile *w) { funlockfile(host(w)); }
C(WFile *, tmpfile, void) { return wrap(tmpfile(), "w+b"); }
C(char *, tmpnam, char *b) { static char s[64]; static int n; snprintf(b ? b : s, 64, "C:\\Users\\beret\\AppData\\Local\\Temp\\t%d_%d", getpid(), n++); return b ? b : s; }

static int to_stream(WFile *w, const char *fmt, const uintptr_t *a, bool wide) {
	char *s;
	int n = win_format(&s, fmt, a, wide);
	FILE *f = host(w);
	if (wide && wide_raw(w->fd)) {
		int k = u8_to_u16(s, n, NULL, 0);
		wchar16 *t = malloc(k * 2 + 2);
		wr_wide(f, w->fd, t, u8_to_u16(s, n, t, k + 1));
		free(t);
	} else wr(f, w->fd, s, n);
	free(s);
	return n;
}
// ecrit au plus cap octets ; renvoie la longueur complete
static int to_buf(char *d, size_t cap, const char *fmt, const uintptr_t *a) {
	char *s;
	int n = win_format(&s, fmt, a, false);
	if (cap) { size_t k = (size_t)n < cap ? (size_t)n : cap - 1; memcpy(d, s, k); d[k] = 0; }
	free(s);
	return n;
}
static int to_wbuf(wchar16 *d, size_t cap, const wchar16 *fmt, const uintptr_t *a) {
	char *f = u8dup(fmt), *s;
	win_format(&s, f, a, true);
	free(f);
	int n = u8_to_u16(s, -1, NULL, 0);
	if (cap) { int k = u8_to_u16(s, -1, d, cap - 1); d[k] = 0; }
	free(s);
	return n;
}
static int to_wstream(WFile *w, const wchar16 *fmt, const uintptr_t *a) { char *f = u8dup(fmt); int n = to_stream(w, f, a, true); free(f); return n; }
#define VA(last) MSVA(last)
C(int, printf, const char *f, ...) { VA(f); return to_stream(iob + 1, f, a, false); }
C(int, fprintf, WFile *w, const char *f, ...) { VA(f); return to_stream(w, f, a, false); }
C(int, sprintf, char *d, const char *f, ...) { VA(f); return to_buf(d, ~0u >> 1, f, a); }
C(int, snprintf, char *d, size_t n, const char *f, ...) { VA(f); return to_buf(d, n, f, a); }
C(int, _snprintf, char *d, size_t n, const char *f, ...) {
	VA(f);
	char *s;
	int l = win_format(&s, f, a, false);
	if ((size_t)l < n) memcpy(d, s, l + 1); else if (n) memcpy(d, s, n);
	free(s);
	return (size_t)l <= n ? l : -1;
}
C(int, sprintf_s, char *d, size_t n, const char *f, ...) { VA(f); return to_buf(d, n, f, a); }
C(int, _snprintf_s, char *d, size_t n, size_t c, const char *f, ...) { VA(f); return to_buf(d, c < n ? c + 1 : n, f, a); }
C(int, vprintf, const char *f, const uintptr_t *a) { return to_stream(iob + 1, f, a, false); }
C(int, vfprintf, WFile *w, const char *f, const uintptr_t *a) { return to_stream(w, f, a, false); }
C(int, vsprintf, char *d, const char *f, const uintptr_t *a) { return to_buf(d, ~0u >> 1, f, a); }
C(int, vsnprintf, char *d, size_t n, const char *f, const uintptr_t *a) { return to_buf(d, n, f, a); }
C(int, _vsnprintf, char *d, size_t n, const char *f, const uintptr_t *a) { char *s; int l = win_format(&s, f, a, false); if (d) memcpy(d, s, (size_t)l < n ? (size_t)l + 1 : n); free(s); return !d || (size_t)l <= n ? l : -1; }
C(int, vsprintf_s, char *d, size_t n, const char *f, const uintptr_t *a) { return to_buf(d, n, f, a); }
C(int, _vscprintf, const char *f, const uintptr_t *a) { return to_buf(NULL, 0, f, a); }
C(int, _scprintf, const char *f, ...) { VA(f); return to_buf(NULL, 0, f, a); }
C(int, wprintf, const wchar16 *f, ...) { VA(f); return to_wstream(iob + 1, f, a); }
C(int, fwprintf, WFile *w, const wchar16 *f, ...) { VA(f); return to_wstream(w, f, a); }
C(int, vfwprintf, WFile *w, const wchar16 *f, const uintptr_t *a) { return to_wstream(w, f, a); }
C(int, _snwprintf, wchar16 *d, size_t n, const wchar16 *f, ...) { VA(f); int l = to_wbuf(d, n + 1, f, a); return (size_t)l <= n ? l : -1; }
C(int, swprintf_s, wchar16 *d, size_t n, const wchar16 *f, ...) { VA(f); return to_wbuf(d, n, f, a); }
C(int, swprintf, wchar16 *d, size_t n, const wchar16 *f, ...) { VA(f); return to_wbuf(d, n, f, a); }
C(int, _vsnwprintf, wchar16 *d, size_t n, const wchar16 *f, const uintptr_t *a) { int l = to_wbuf(d, n + 1, f, a); return (size_t)l <= n ? l : -1; }
C(int, vswprintf_s, wchar16 *d, size_t n, const wchar16 *f, const uintptr_t *a) { return to_wbuf(d, n, f, a); }
C(int, _vscwprintf, const wchar16 *f, const uintptr_t *a) { return to_wbuf(NULL, 0, f, a); }
C(int, sscanf, const char *s, const char *f, ...) { VA(f); return win_scan(s, f, a); }
ALIAS(sscanf_s, c_sscanf)
static int file_scan(WFile *w, const char *f, const uintptr_t *a) { // sur un fichier, seul ce qui est reconnu est consomme
	FILE *h = host(w);
	off_t pos = ftello(h);
	char line[4096];
	if (!c_fgets(line, sizeof line, w)) return -1;
	int r = win_scan(line, f, a);
	if (pos >= 0 && !fseeko(h, pos, SEEK_SET)) for (size_t i = 0; i < scanned && rd(h, w->fd, NULL) >= 0; i++) {}
	return r;
}
C(int, fscanf, WFile *w, const char *f, ...) { VA(f); return file_scan(w, f, a); }
C(int, scanf, const char *f, ...) { VA(f); char line[4096]; if (!c_fgets(line, sizeof line, iob)) return -1; return win_scan(line, f, a); }
C(int, swscanf, const wchar16 *s, const wchar16 *f, ...) { VA(f); char *x = u8dup(s), *y = u8dup(f); int r = win_scan(x, y, a); free(x); free(y); return r; }
ALIAS(swscanf_s, c_swscanf)
// ucrt : un seul point d'entree par famille, les options en premier argument
C(int, __stdio_common_vfprintf, uint64_t opt, WFile *w, const char *f, void *loc, const uintptr_t *a) { (void)opt; (void)loc; return to_stream(w, f, a, false); }
ALIAS(__stdio_common_vfprintf_s, c___stdio_common_vfprintf)
ALIAS(__stdio_common_vfprintf_p, c___stdio_common_vfprintf)
C(int, __stdio_common_vsprintf, uint64_t opt, char *d, size_t n, const char *f, void *loc, const uintptr_t *a) {
	(void)loc;
	if (!d || !n) return to_buf(NULL, 0, f, a);
	char *s;
	int l = win_format(&s, f, a, false);
	if ((size_t)l < n) memcpy(d, s, l + 1);
	else if (opt & 1) memcpy(d, s, n); // comportement de _vsnprintf
	else { memcpy(d, s, n - 1); d[n - 1] = 0; }
	free(s);
	return (size_t)l < n || opt & 2 ? l : opt & 1 && (size_t)l == n ? l : -1;
}
ALIAS(__stdio_common_vsprintf_s, c___stdio_common_vsprintf)
ALIAS(__stdio_common_vsnprintf_s, c___stdio_common_vsprintf)
ALIAS(__stdio_common_vsprintf_p, c___stdio_common_vsprintf)
C(int, __stdio_common_vfwprintf, uint64_t opt, WFile *w, const wchar16 *f, void *loc, const uintptr_t *a) { (void)opt; (void)loc; return to_wstream(w, f, a); }
ALIAS(__stdio_common_vfwprintf_s, c___stdio_common_vfwprintf)
C(int, __stdio_common_vswprintf, uint64_t opt, wchar16 *d, size_t n, const wchar16 *f, void *loc, const uintptr_t *a) { (void)opt; (void)loc; if (!d || !n) return to_wbuf(NULL, 0, f, a); int l = to_wbuf(d, n, f, a); return (size_t)l < n || opt & 2 ? l : -1; }
ALIAS(__stdio_common_vswprintf_s, c___stdio_common_vswprintf)
ALIAS(__stdio_common_vsnwprintf_s, c___stdio_common_vswprintf)
C(int, __stdio_common_vsscanf, uint64_t opt, const char *s, size_t n, const char *f, void *loc, const uintptr_t *a) {
	(void)opt; (void)loc;
	char *t = n == (size_t)-1 ? NULL : strndup(s, n);
	int r = win_scan(t ? t : s, f, a);
	free(t);
	return r;
}
C(int, __stdio_common_vfscanf, uint64_t opt, WFile *w, const char *f, void *loc, const uintptr_t *a) { (void)opt; (void)loc; return file_scan(w, f, a); }
C(int, __stdio_common_vswscanf, uint64_t opt, const wchar16 *s, size_t n, const wchar16 *f, void *loc, const uintptr_t *a) { (void)opt; (void)n; (void)loc; char *x = u8dup(s), *y = u8dup(f); int r = win_scan(x, y, a); free(x); free(y); return r; }

// --- descripteurs ------------------------------------------------------------------------------
C(int, _open, const char *p, int flags, int mode) {
	(void)mode;
	char l[4096];
	win2lin(p, l, sizeof l);
	int f = flags & 3;
	if (flags & 8) f |= O_APPEND;
	if (flags & 0x100) f |= O_CREAT;
	if (flags & 0x200) f |= O_TRUNC;
	if (flags & 0x400) f |= O_EXCL;
	int fd = open(l, f, 0644);
	if (fd < 0) { seterr(); return fd; }
	FDM(fd) = mode_flags(flags);
	if (flags & 2 && !(FDM(fd) & FD_BIN)) strip_ctrlz(fd);
	return fd;
}
C(int, _wopen, const wchar16 *p, int flags, int mode) { char *a = u8dup(p); int r = c__open(a, flags, mode); free(a); return r; }
C(int, _sopen_s, int *fd, const char *p, int flags, int sh, int mode) { (void)sh; *fd = c__open(p, flags, mode); return *fd < 0 ? c_errno : 0; }
C(int, _wsopen_s, int *fd, const wchar16 *p, int flags, int sh, int mode) { (void)sh; *fd = c__wopen(p, flags, mode); return *fd < 0 ? c_errno : 0; }
C(int, _sopen_dispatch, const char *p, int flags, int sh, int mode, int *fd, int secure) { (void)secure; return c__sopen_s(fd, p, flags, sh, mode); }
C(int, _wsopen_dispatch, const wchar16 *p, int flags, int sh, int mode, int *fd, int secure) { (void)secure; return c__wsopen_s(fd, p, flags, sh, mode); }
C(int, _sopen, const char *p, int flags, int sh, int mode) { (void)sh; return c__open(p, flags, mode); }
C(int, _wsopen, const wchar16 *p, int flags, int sh, int mode) { (void)sh; return c__wopen(p, flags, mode); }
C(int, _close, int fd) { FDM(fd) = 0; int r = close(fd); if (r) seterr(); return r; }
C(int, _read, int fd, void *buf, unsigned n) {
	char *b = buf;
	if (!(FDM(fd) & FD_BIN) && n) {
		if (FDM(fd) & FD_EOF) return 0;
		int got = 0;
		if (FDM(fd) & FD_AHEAD) { b[got++] = fdahead[fd & 4095]; FDM(fd) &= ~FD_AHEAD; }
		int r = (unsigned)got < n ? read(fd, b + got, n - got) : 0;
		if (r < 0) { if (!got) { seterr(); return -1; } r = 0; }
		r += got;
		int k = 0;
		for (int i = 0; i < r; i++) {
			char c = b[i], d;
			if (c == 26) { FDM(fd) |= FD_EOF; if (lseek(fd, i - r, SEEK_CUR) < 0) {} break; }
			if (c == '\r') {
				if (i + 1 < r) { if (b[i + 1] == '\n') continue; }
				else if (read(fd, &d, 1) == 1) { // comme le CRT : « \r » en fin de tampon, on regarde l'octet suivant
					if (lseek(fd, 0, SEEK_CUR) < 0) { // tube
						if (d == '\n') c = d;
						else { fdahead[fd & 4095] = d; FDM(fd) |= FD_AHEAD; }
					} else if (!k && d == '\n') c = d;
					else { lseek(fd, -1, SEEK_CUR); if (d == '\n') continue; }
				}
			}
			b[k++] = c;
		}
		return k;
	}
	int r = read(fd, b, n);
	if (r < 0) seterr();
	return r;
}
C(int, _write, int fd, const void *buf, unsigned n) {
	const char *b = buf;
	if (!(FDM(fd) & FD_BIN) && n && memchr(b, '\n', n)) {
		char *t = malloc((size_t)n * 2);
		size_t k = 0;
		for (unsigned i = 0; i < n; i++) { if (b[i] == '\n') t[k++] = '\r'; t[k++] = b[i]; }
		size_t o = 0;
		while (o < k) { ssize_t r = write(fd, t + o, k - o); if (r <= 0) break; o += r; }
		free(t);
		if (o < k) { seterr(); return -1; }
		return n;
	}
	int r = write(fd, b, n);
	if (r < 0) seterr();
	return r;
}
C(int64_t, _lseeki64, int fd, int64_t o, int how) { FDM(fd) &= ~(FD_EOF | FD_AHEAD); return lseek(fd, o, how); }
C(int, _lseek, int fd, int o, int how) { return c__lseeki64(fd, o, how); }
C(int64_t, _telli64, int fd) { return lseek(fd, 0, SEEK_CUR); }
C(int, _isatty, int fd) { return isatty(fd) ? 64 : 0; }
C(int, _setmode, int fd, int mode) {
	if (fd < 0 || (mode != 0x4000 && mode != 0x8000 && mode != 0x10000 && mode != 0x20000 && mode != 0x40000)) { c_errno = 22; return -1; }
	int o = FDM(fd) & FD_BIN ? 0x8000 : FDM(fd) & FD_U16 ? 0x20000 : FDM(fd) & FD_U8 ? 0x40000 : 0x4000;
	FDM(fd) = mode_flags(mode);
	return o;
}
C(int, _dup, int fd) { int r = dup(fd); if (r >= 0) FDM(r) = FDM(fd); return r; }
C(int, _dup2, int a, int b) { if (dup2(a, b) < 0) return -1; FDM(b) = FDM(a); return 0; }
C(int, _commit, int fd) { return fsync(fd) && errno != EINVAL ? -1 : 0; }
C(int, _chsize_s, int fd, int64_t n) { return ftruncate(fd, n) ? 22 : 0; }
C(int, _chsize, int fd, int n) { return ftruncate(fd, n); }
C(int64_t, _filelengthi64, int fd) { struct stat s; return fstat(fd, &s) ? -1 : s.st_size; }
C(int, _filelength, int fd) { return c__filelengthi64(fd); }
C(WFile *, _fdopen, int fd, const char *m) {
	if (fd >= 0 && fd < 3) return &iob[fd];
	char md[8];
	clean_mode(m, md);
	uint8_t old = FDM(fd);
	WFile *w = wrap(fdopen(fd, md), m);
	if (!strchr(m, 'b') && !strchr(m, 't')) FDM(fd) = old; // le descripteur garde son mode
	return w;
}
C(WFile *, _wfdopen, int fd, const wchar16 *m) { char *a = u8dup(m); WFile *w = c__fdopen(fd, a); free(a); return w; }
C(intptr_t, _get_osfhandle, int fd) {
	static HANDLE h[1024];
	if (fd >= 0 && fd < 3) return (intptr_t)w_GetStdHandle(-10 - fd);
	if (fd < 0 || fd >= 1024 || fcntl(fd, F_GETFD) < 0) return -1;
	if (!h[fd]) h[fd] = handle_fd(fd, 0xc0000000);
	return (intptr_t)h[fd];
}
C(int, _open_osfhandle, intptr_t h, int flags) { int fd = handle_to_fd((HANDLE)h); if (fd >= 0) FDM(fd) = flags & 0x4000 ? 0 : FD_BIN; return fd; }
struct stat64w { uint32_t dev; uint16_t ino, mode; int16_t nlink, uid, gid; uint32_t rdev; win_i64 size, atime, mtime, ctime; };
struct stat32w { uint32_t dev; uint16_t ino, mode; int16_t nlink, uid, gid; uint32_t rdev; int32_t size; win_i64 atime, mtime, ctime; };
static uint16_t wmode(const struct stat *s) { return (S_ISDIR(s->st_mode) ? 0x4000 | 0111 : S_ISCHR(s->st_mode) ? 0x2000 : S_ISFIFO(s->st_mode) ? 0x1000 : 0x8000) | 0444 | (s->st_mode & 0200 ? 0222 : 0); }
#define STATFN(name, T, statcall) static int name(T *o, const struct stat *s) { memset(o, 0, sizeof *o); o->mode = wmode(s); o->nlink = s->st_nlink; o->size = s->st_size; o->atime = s->st_atime; o->mtime = s->st_mtime; o->ctime = s->st_ctime; o->dev = o->rdev = 2; return 0; }
STATFN(fill64, struct stat64w, stat)
STATFN(fill32, struct stat32w, stat)
static int stat_path(const char *p, struct stat *s) { char l[4096]; win2lin(p, l, sizeof l); if (stat(l, s)) { seterr(); return -1; } return 0; }
C(int, _stat64, const char *p, struct stat64w *o) { struct stat s; return stat_path(p, &s) ? -1 : fill64(o, &s); }
C(int, _stat64i32, const char *p, struct stat32w *o) { struct stat s; return stat_path(p, &s) ? -1 : fill32(o, &s); }
C(int, _wstat64, const wchar16 *p, struct stat64w *o) { char *a = u8dup(p); int r = c__stat64(a, o); free(a); return r; }
C(int, _wstat64i32, const wchar16 *p, struct stat32w *o) { char *a = u8dup(p); int r = c__stat64i32(a, o); free(a); return r; }
ALIAS(_stati64, c__stat64)
ALIAS(_wstati64, c__wstat64)
ALIAS(stat64, c__stat64)
C(int, _fstat64, int fd, struct stat64w *o) { struct stat s; if (fstat(fd, &s)) { seterr(); return -1; } return fill64(o, &s); }
C(int, _fstat64i32, int fd, struct stat32w *o) { struct stat s; if (fstat(fd, &s)) { seterr(); return -1; } return fill32(o, &s); }
ALIAS(_fstati64, c__fstat64)
static int ck(int r) { if (r) seterr(); return r; }
static int path_op(const char *p, int (*op)(const char *)) { char l[4096]; win2lin(p, l, sizeof l); return ck(op(l)); }
C(int, remove, const char *p) { return path_op(p, remove); }
C(int, _unlink, const char *p) { return path_op(p, unlink); }
ALIAS(unlink, c__unlink)
C(int, _rmdir, const char *p) { return path_op(p, rmdir); }
C(int, _mkdir, const char *p) { char l[4096]; win2lin(p, l, sizeof l); return ck(mkdir(l, 0755)); }
ALIAS(mkdir, c__mkdir)
C(int, _chdir, const char *p) { return path_op(p, chdir); }
C(int, _wremove, const wchar16 *p) { char *a = u8dup(p); int r = c_remove(a); free(a); return r; }
C(int, _wunlink, const wchar16 *p) { char *a = u8dup(p); int r = c__unlink(a); free(a); return r; }
C(int, _wmkdir, const wchar16 *p) { char *a = u8dup(p); int r = c__mkdir(a); free(a); return r; }
C(int, _wrmdir, const wchar16 *p) { char *a = u8dup(p); int r = c__rmdir(a); free(a); return r; }
C(int, _wchdir, const wchar16 *p) { char *a = u8dup(p); int r = c__chdir(a); free(a); return r; }
C(int, rename, const char *a, const char *b) { char x[4096], y[4096]; win2lin(a, x, sizeof x); win2lin(b, y, sizeof y); struct stat s; if (!stat(y, &s)) { c_errno = 17; return -1; } return ck(rename(x, y)); }
C(int, _wrename, const wchar16 *a, const wchar16 *b) { char *x = u8dup(a), *y = u8dup(b); int r = c_rename(x, y); free(x); free(y); return r; }
C(int, _access, const char *p, int m) { char l[4096]; win2lin(p, l, sizeof l); return ck(access(l, m & 2 ? W_OK : F_OK)); }
ALIAS(access, c__access)
C(int, _waccess, const wchar16 *p, int m) { char *a = u8dup(p); int r = c__access(a, m); free(a); return r; }
C(int, _access_s, const char *p, int m) { return c__access(p, m) ? c_errno : 0; }
C(int, _chmod, const char *p, int m) { char l[4096]; win2lin(p, l, sizeof l); struct stat s; if (stat(l, &s)) return ck(-1); return ck(chmod(l, m & 0x80 ? s.st_mode | 0200 : s.st_mode & ~0222)); }
C(char *, _getcwd, char *b, int n) {
	char c[4096], w[4200];
	if (!getcwd(c, sizeof c)) return NULL;
	lin2win(c, w, sizeof w);
	if (!b) return strdup(w);
	if ((int)strlen(w) >= n) { c_errno = 34; return NULL; }
	return strcpy(b, w);
}
C(char *, getcwd, char *b, int n) { return c__getcwd(b, n); }
C(wchar16 *, _wgetcwd, wchar16 *b, int n) { char *a = c__getcwd(NULL, 0); if (!a) return NULL; if (!b) { b = heap_alloc((strlen(a) + 1) * 2, true); n = strlen(a) + 1; } u8_to_u16(a, -1, b, n); free(a); return b; }
C(char *, _fullpath, char *o, const char *p, size_t n) {
	extern WINAPI DWORD w_GetFullPathNameA(const char *, DWORD, char *, char **);
	if (!o) { o = heap_alloc(4096, false); n = 4096; }
	w_GetFullPathNameA(p, n, o, NULL);
	return o;
}
C(wchar16 *, _wfullpath, wchar16 *o, const wchar16 *p, size_t n) { extern WINAPI DWORD w_GetFullPathNameW(const wchar16 *, DWORD, wchar16 *, wchar16 **); if (!o) { o = heap_alloc(8192, false); n = 4096; } w_GetFullPathNameW(p, n, o, NULL); return o; }
C(void, _splitpath, const char *p, char *drv, char *dir, char *name, char *ext) {
	const char *d = p[0] && p[1] == ':' ? p + 2 : p, *s = d + strlen(d);
	while (s > d && s[-1] != '/' && s[-1] != '\\') s--;
	const char *e = strrchr(s, '.');
	if (!e) e = s + strlen(s);
	if (drv) snprintf(drv, 3, "%.*s", (int)(d - p), p);
	if (dir) snprintf(dir, 256, "%.*s", (int)(s - d), d);
	if (name) snprintf(name, 256, "%.*s", (int)(e - s), s);
	if (ext) snprintf(ext, 256, "%s", e);
}

// --- memoire ----------------------------------------------------------------------------------
C(void *, malloc, size_t n) { void *p = heap_alloc(n, false); if (!p) c_errno = 12; return p; }
C(void *, calloc, size_t a, size_t b) { if (b && a > ((size_t)-1 >> 4) / b) return NULL; return heap_alloc(a * b, true); }
C(void *, realloc, void *p, size_t n) { if (p && !n) { heap_free(p); return NULL; } return heap_realloc(p, n, false); }
C(void *, _recalloc, void *p, size_t a, size_t b) { return heap_realloc(p, a * b, true); }
C(void, free, void *p) { heap_free(p); }
C(size_t, _msize, void *p) { return heap_size(p); }
C(void *, _expand, void *p, size_t n) { (void)p; (void)n; return NULL; }
C(void *, _aligned_malloc, size_t n, size_t al) {
	if (al < 16) al = 16;
	uint8_t *p = heap_alloc(n + al + 8, false);
	if (!p) return NULL;
	uint8_t *a = (uint8_t *)(((uintptr_t)p + 8 + al - 1) & ~(al - 1));
	((void **)a)[-1] = p;
	return a;
}
C(void, _aligned_free, void *p) { if (p) heap_free(((void **)p)[-1]); }
C(void *, _aligned_realloc, void *p, size_t n, size_t al) {
	if (!p) return c__aligned_malloc(n, al);
	if (!n) { c__aligned_free(p); return NULL; }
	void *q = c__aligned_malloc(n, al);
	if (q) { size_t old = heap_size(((void **)p)[-1]) - ((uint8_t *)p - (uint8_t *)((void **)p)[-1]); memcpy(q, p, old < n ? old : n); c__aligned_free(p); }
	return q;
}
C(int, _set_new_mode, int m) { (void)m; return 0; }
C(int, _callnewh, size_t n) { (void)n; return 0; }
C(void *, _set_new_handler, void *h) { (void)h; return NULL; }
C(void *, memcpy, void *d, const void *s, size_t n) { return v_memmove(d, s, n); }
ALIAS(memmove, c_memcpy)
C(int, memcpy_s, void *d, size_t dn, const void *s, size_t n) { if (n > dn) return 34; memmove(d, s, n); return 0; }
ALIAS(memmove_s, c_memcpy_s)
C(void *, memset, void *d, int c, size_t n) { return v_memset(d, c, n); }
C(int, memcmp, const void *a, const void *b, size_t n) { return memcmp(a, b, n); }
C(void *, memchr, const void *s, int c, size_t n) { return v_memchr(s, c, n); }
C(int, _memicmp, const void *a, const void *b, size_t n) { const uint8_t *x = a, *y = b; for (size_t i = 0; i < n; i++) if (tolower(x[i]) != tolower(y[i])) return tolower(x[i]) - tolower(y[i]); return 0; }

// --- chaines ------------------------------------------------------------------------------------
static inline int signe(int v) { return (v > 0) - (v < 0); } // Windows rend -1, 0 ou 1
#define S1(ret, name, T, call) C(ret, name, T a) { return call; }
#define S2(ret, name, T, U, call) C(ret, name, T a, U b) { return call; }
#define S3(ret, name, T, U, V, call) C(ret, name, T a, U b, V c) { return call; }
S1(size_t, strlen, const char *, v_strlen(a))
S2(size_t, strnlen, const char *, size_t, strnlen(a, b))
S2(int, strcmp, const char *, const char *, signe(v_compare(a, b, (size_t)-1, 0)))
S3(int, strncmp, const char *, const char *, size_t, signe(v_compare(a, b, c, 0)))
S2(int, _stricmp, const char *, const char *, v_compare(a, b, (size_t)-1, 1))
S3(int, _strnicmp, const char *, const char *, size_t, v_compare(a, b, c, 1))
ALIAS(stricmp, c__stricmp)
ALIAS(_strcmpi, c__stricmp)
ALIAS(strcasecmp, c__stricmp)
ALIAS(strnicmp, c__strnicmp)
ALIAS(strncasecmp, c__strnicmp)
S2(int, strcoll, const char *, const char *, strcoll(a, b))
ALIAS(_stricoll, c__stricmp)
S3(size_t, strxfrm, char *, const char *, size_t, strxfrm(a, b, c))
S2(char *, strcpy, char *, const char *, strcpy(a, b))
S3(char *, strncpy, char *, const char *, size_t, strncpy(a, b, c))
S2(char *, strcat, char *, const char *, strcat(a, b))
S3(char *, strncat, char *, const char *, size_t, strncat(a, b, c))
C(int, strcpy_s, char *d, size_t n, const char *s) { size_t l = strlen(s); if (l >= n) { if (n) *d = 0; return 34; } memcpy(d, s, l + 1); return 0; }
C(int, strcat_s, char *d, size_t n, const char *s) { size_t o = strnlen(d, n), l = strlen(s); if (o + l >= n) { if (n) *d = 0; return 34; } memcpy(d + o, s, l + 1); return 0; }
C(int, strncpy_s, char *d, size_t n, const char *s, size_t c) { size_t l = strnlen(s, c); if (l >= n) { if (c != (size_t)-1) { if (n) *d = 0; return 34; } l = n - 1; } memcpy(d, s, l); d[l] = 0; return 0; }
C(int, strncat_s, char *d, size_t n, const char *s, size_t c) { size_t o = strnlen(d, n); return o < n ? c_strncpy_s(d + o, n - o, s, c) : 22; }
S2(char *, strchr, const char *, int, strchr(a, b))
S2(char *, strrchr, const char *, int, strrchr(a, b))
S2(char *, strstr, const char *, const char *, strstr(a, b))
S2(char *, strpbrk, const char *, const char *, strpbrk(a, b))
S2(size_t, strspn, const char *, const char *, strspn(a, b))
S2(size_t, strcspn, const char *, const char *, strcspn(a, b))
S2(char *, strtok, char *, const char *, strtok(a, b))
S3(char *, strtok_s, char *, const char *, char **, strtok_r(a, b, c))
ALIAS(strtok_r, c_strtok_s)
C(char *, _strdup, const char *s) { size_t l = strlen(s) + 1; char *d = heap_alloc(l, false); if (d) memcpy(d, s, l); return d; }
ALIAS(strdup, c__strdup)
C(char *, _strlwr, char *s) { for (char *p = s; *p; p++) *p = tolower((uint8_t)*p); return s; }
C(char *, _strupr, char *s) { for (char *p = s; *p; p++) *p = toupper((uint8_t)*p); return s; }
C(int, _strlwr_s, char *s, size_t n) { (void)n; c__strlwr(s); return 0; }
C(int, _strupr_s, char *s, size_t n) { (void)n; c__strupr(s); return 0; }
C(char *, _strrev, char *s) { size_t n = strlen(s); for (size_t i = 0; i < n / 2; i++) { char t = s[i]; s[i] = s[n - 1 - i]; s[n - 1 - i] = t; } return s; }
C(char *, strerror, int e) { return strerror(e == 2 ? ENOENT : e == 13 ? EACCES : e == 17 ? EEXIST : e == 12 ? ENOMEM : e == 22 ? EINVAL : e == 34 ? ERANGE : e); }
C(int, strerror_s, char *b, size_t n, int e) { snprintf(b, n, "%s", c_strerror(e)); return 0; }
C(wchar16 *, _wcserror, int e) { static wchar16 w[128]; u8_to_u16(c_strerror(e), -1, w, 127); return w; }
C(void, perror, const char *s) { fprintf(stderr, "%s%s%s\n", s ? s : "", s && *s ? ": " : "", c_strerror(c_errno)); }
// UTF-16
S1(size_t, wcslen, const wchar16 *, v_wcslen(a))
C(size_t, wcsnlen, const wchar16 *s, size_t n) { size_t i = 0; while (i < n && s[i]) i++; return i; }
C(int, wcsncmp, const wchar16 *a, const wchar16 *b, size_t n) { for (size_t i = 0; i < n; i++) { if (a[i] != b[i]) return a[i] < b[i] ? -1 : 1; if (!a[i]) break; } return 0; }
C(int, wcscmp, const wchar16 *a, const wchar16 *b) { return c_wcsncmp(a, b, (size_t)-1); }
ALIAS(wcscoll, c_wcscmp)
C(int, _wcsnicmp, const wchar16 *a, const wchar16 *b, size_t n) { for (size_t i = 0; i < n; i++) { unsigned x = towlower(a[i]), y = towlower(b[i]); if (x != y) return x < y ? -1 : 1; if (!x) break; } return 0; }
C(int, _wcsicmp, const wchar16 *a, const wchar16 *b) { return c__wcsnicmp(a, b, (size_t)-1); }
ALIAS(wcsicmp, c__wcsicmp)
ALIAS(_wcsicoll, c__wcsicmp)
C(wchar16 *, wcscpy, wchar16 *d, const wchar16 *s) { memcpy(d, s, wlen(s) * 2 + 2); return d; }
C(wchar16 *, wcsncpy, wchar16 *d, const wchar16 *s, size_t n) { size_t l = c_wcsnlen(s, n); memcpy(d, s, l * 2); memset(d + l, 0, (n - l) * 2); return d; }
C(wchar16 *, wcscat, wchar16 *d, const wchar16 *s) { c_wcscpy(d + wlen(d), s); return d; }
C(wchar16 *, wcsncat, wchar16 *d, const wchar16 *s, size_t n) { size_t o = wlen(d), l = c_wcsnlen(s, n); memcpy(d + o, s, l * 2); d[o + l] = 0; return d; }
C(int, wcscpy_s, wchar16 *d, size_t n, const wchar16 *s) { size_t l = wlen(s); if (l >= n) { if (n) *d = 0; return 34; } memcpy(d, s, l * 2 + 2); return 0; }
C(int, wcscat_s, wchar16 *d, size_t n, const wchar16 *s) { size_t o = c_wcsnlen(d, n); return o < n ? c_wcscpy_s(d + o, n - o, s) : 22; }
C(int, wcsncpy_s, wchar16 *d, size_t n, const wchar16 *s, size_t c) { size_t l = c_wcsnlen(s, c); if (l >= n) { if (c != (size_t)-1) { if (n) *d = 0; return 34; } l = n - 1; } memcpy(d, s, l * 2); d[l] = 0; return 0; }
C(wchar16 *, wcschr, const wchar16 *s, wchar16 c) { for (;; s++) { if (*s == c) return (wchar16 *)s; if (!*s) return NULL; } }
C(wchar16 *, wcsrchr, const wchar16 *s, wchar16 c) { wchar16 *r = NULL; for (;; s++) { if (*s == c) r = (wchar16 *)s; if (!*s) return r; } }
C(wchar16 *, wcsstr, const wchar16 *s, const wchar16 *n) { size_t l = wlen(n); if (!l) return (wchar16 *)s; for (; *s; s++) if (!c_wcsncmp(s, n, l)) return (wchar16 *)s; return NULL; }
C(size_t, wcsspn, const wchar16 *s, const wchar16 *set) { size_t i = 0; while (s[i] && c_wcschr(set, s[i])) i++; return i; }
C(size_t, wcscspn, const wchar16 *s, const wchar16 *set) { size_t i = 0; while (s[i] && !c_wcschr(set, s[i])) i++; return i; }
C(wchar16 *, wcspbrk, const wchar16 *s, const wchar16 *set) { s += c_wcscspn(s, set); return *s ? (wchar16 *)s : NULL; }
C(wchar16 *, wcstok_s, wchar16 *s, const wchar16 *sep, wchar16 **save) {
	if (!s) s = *save;
	if (!s) return NULL;
	s += c_wcsspn(s, sep);
	if (!*s) { *save = NULL; return NULL; }
	wchar16 *e = s + c_wcscspn(s, sep);
	*save = *e ? e + 1 : NULL;
	*e = 0;
	return s;
}
C(wchar16 *, wcstok, wchar16 *s, const wchar16 *sep, wchar16 **save) { static __thread wchar16 *st; return c_wcstok_s(s, sep, save ? save : &st); }
C(wchar16 *, _wcsdup, const wchar16 *s) { size_t l = wlen(s) * 2 + 2; wchar16 *d = heap_alloc(l, false); if (d) memcpy(d, s, l); return d; }
C(wchar16 *, _wcslwr, wchar16 *s) { for (wchar16 *p = s; *p; p++) *p = towlower(*p); return s; }
C(wchar16 *, _wcsupr, wchar16 *s) { for (wchar16 *p = s; *p; p++) *p = towupper(*p); return s; }
C(size_t, mbstowcs, wchar16 *d, const char *s, size_t n) { if (!d) return u8_to_u16(s, -1, NULL, 0); int r = u8_to_u16(s, -1, d, n); if ((size_t)r < n) d[r] = 0; return r; }
C(int, mbstowcs_s, size_t *r, wchar16 *d, size_t n, const char *s, size_t c) { size_t k = d ? (c < n ? c : n - 1) : 0; int l = u8_to_u16(s, -1, d, d ? k : 0); if (d) d[l] = 0; if (r) *r = l + 1; return 0; }
C(size_t, wcstombs, char *d, const wchar16 *s, size_t n) { return u16_to_u8(s, -1, d, d ? n : 0); }
C(int, wcstombs_s, size_t *r, char *d, size_t n, const wchar16 *s, size_t c) { size_t k = d ? (c < n ? c : n - 1) : 0; int l = u16_to_u8(s, -1, d, d ? k : 0); if (d) d[l] = 0; if (r) *r = l + 1; return 0; }
C(int, mbtowc, wchar16 *d, const char *s, size_t n) {
	if (!s) return 0;
	if (!n) return -1;
	uint8_t c = *s;
	int k = c < 0x80 ? 1 : c >= 0xf0 ? 4 : c >= 0xe0 ? 3 : 2;
	if ((size_t)k > n) return -1;
	wchar16 t[2];
	u8_to_u16(s, k, t, 2);
	if (d) *d = t[0];
	return c ? k : 0;
}
C(size_t, mbrtowc, wchar16 *d, const char *s, size_t n, void *st) { (void)st; return c_mbtowc(d, s, n); }
C(int, wctomb, char *d, wchar16 c) { if (!d) return 0; return u16_to_u8(&c, 1, d, 4) ? u16_to_u8(&c, 1, NULL, 0) : -1; }
C(size_t, wcrtomb, char *d, wchar16 c, void *st) { (void)st; return c_wctomb(d, c); }
C(int, wctomb_s, int *r, char *d, size_t n, wchar16 c) { int l = u16_to_u8(&c, 1, d, n); if (r) *r = l; return 0; }
C(int, mblen, const char *s, size_t n) { return c_mbtowc(NULL, s, n); }

// --- conversions ----------------------------------------------------------------------------------
C(int, atoi, const char *s) { return strtoll(s, NULL, 10); }
C(int, atol, const char *s) { return strtoll(s, NULL, 10); }
C(int64_t, atoll, const char *s) { return strtoll(s, NULL, 10); }
ALIAS(_atoi64, c_atoll)
C(double, atof, const char *s) { X87; return lstrtod(s, NULL); }
C(double, strtod, const char *s, char **e) { X87; errno = 0; double r = lstrtod(s, e); if (errno) seterr(); return r; }
C(float, strtof, const char *s, char **e) { X87; return crt_nombres()->dec == '.' ? strtof(s, e) : (float)lstrtod(s, e); }
C(double, _strtod_l, const char *s, char **e, void *l) { X87; (void)l; return lstrtod(s, e); }
C(int, strtol, const char *s, char **e, int b) { errno = 0; long long r = strtoll(s, e, b); if (r > 0x7fffffffll) { r = 0x7fffffff; c_errno = 34; } if (r < -0x80000000ll) { r = -0x80000000ll; c_errno = 34; } return r; }
C(uint32_t, strtoul, const char *s, char **e, int b) { errno = 0; long long r = strtoll(s, e, b); if (r > 0xffffffffll || r < -0xffffffffll) { c_errno = 34; return ~0u; } return r; }
C(int64_t, strtoll, const char *s, char **e, int b) { errno = 0; long long r = strtoll(s, e, b); if (errno) seterr(); return r; }
ALIAS(_strtoi64, c_strtoll)
C(uint64_t, strtoull, const char *s, char **e, int b) { errno = 0; unsigned long long r = strtoull(s, e, b); if (errno) seterr(); return r; }
ALIAS(_strtoui64, c_strtoull)
ALIAS(strtoimax, c_strtoll)
ALIAS(strtoumax, c_strtoull)
static const char *narrow(const wchar16 *s, char *b, int n) { int i = 0; while (i < n - 1 && s[i] && s[i] < 128) { b[i] = s[i]; i++; } b[i] = 0; return b; }
#define WNUM(label, ret, expr) C(ret, label, const wchar16 *s, wchar16 **e, int base) { char b[256], *x; narrow(s, b, 256); ret r = expr; if (e) *e = (wchar16 *)s + (x - b); return r; }
WNUM(wcstol, int, strtoll(b, &x, base))
WNUM(wcstoul, uint32_t, strtoull(b, &x, base))
WNUM(wcstoll, int64_t, strtoll(b, &x, base))
WNUM(wcstoull, uint64_t, strtoull(b, &x, base))
ALIAS(_wcstoi64, c_wcstoll)
ALIAS(_wcstoui64, c_wcstoull)
C(double, wcstod, const wchar16 *s, wchar16 **e) { X87; char b[256], *x; narrow(s, b, 256); double r = lstrtod(b, &x); if (e) *e = (wchar16 *)s + (x - b); return r; }
C(int, _wtoi, const wchar16 *s) { char b[64]; return atoi(narrow(s, b, 64)); }
ALIAS(_wtol, c__wtoi)
C(int64_t, _wtoi64, const wchar16 *s) { char b[64]; return atoll(narrow(s, b, 64)); }
C(double, _wtof, const wchar16 *s) { X87; char b[256]; return atof(narrow(s, b, 256)); }
static char *num_to(uint64_t v, bool neg, char *d, int radix) {
	char t[72];
	int n = 0;
	do { t[n++] = "0123456789abcdefghijklmnopqrstuvwxyz"[v % radix]; v /= radix; } while (v);
	char *o = d;
	if (neg) *o++ = '-';
	while (n) *o++ = t[--n];
	*o = 0;
	return d;
}
#define SIGNED(v) (radix == 10 && (v) < 0)
C(char *, _itoa, int v, char *d, int radix) { return num_to(SIGNED(v) ? -(uint64_t)v : (uint32_t)v, SIGNED(v), d, radix); }
ALIAS(itoa, c__itoa)
ALIAS(_ltoa, c__itoa)
C(char *, _ultoa, uint32_t v, char *d, int radix) { return num_to(v, false, d, radix); }
C(char *, _i64toa, int64_t v, char *d, int radix) { return num_to(SIGNED(v) ? -(uint64_t)v : (uint64_t)v, SIGNED(v), d, radix); }
C(char *, _ui64toa, uint64_t v, char *d, int radix) { return num_to(v, false, d, radix); }
C(int, _itoa_s, int v, char *d, size_t n, int radix) { char t[72]; c__itoa(v, t, radix); return c_strcpy_s(d, n, t); }
C(wchar16 *, _itow, int v, wchar16 *d, int radix) { char t[72]; c__itoa(v, t, radix); u8_to_u16(t, -1, d, 72); return d; }
ALIAS(_ltow, c__itow)
C(wchar16 *, _i64tow, int64_t v, wchar16 *d, int radix) { char t[72]; c__i64toa(v, t, radix); u8_to_u16(t, -1, d, 72); return d; }
C(int, abs, int v) { return v < 0 ? -v : v; }
C(int, labs, int v) { return v < 0 ? -v : v; }
C(int64_t, llabs, int64_t v) { return v < 0 ? -v : v; }
ALIAS(_abs64, c_llabs)
C(uint64_t, div, int a, int b) { return (uint32_t)(a / b) | (uint64_t)(uint32_t)(a % b) << 32; }
ALIAS(ldiv, c_div)
C(uint32_t, _byteswap_ulong, uint32_t v) { return __builtin_bswap32(v); }
C(uint64_t, _byteswap_uint64, uint64_t v) { return __builtin_bswap64(v); }
C(uint16_t, _byteswap_ushort, uint16_t v) { return __builtin_bswap16(v); }
C(uint32_t, _rotl, uint32_t v, int n) { return v << (n & 31) | v >> (-n & 31); }
C(uint32_t, _rotr, uint32_t v, int n) { return v >> (n & 31) | v << (-n & 31); }

// --- caracteres ------------------------------------------------------------------------------------
#define CT(name, expr) C(int, name, int c) { return c < 0 || c > 255 ? 0 : (expr); }
CT(isalpha, isalpha(c) != 0) CT(isdigit, isdigit(c) != 0) CT(isalnum, isalnum(c) != 0) CT(isspace, isspace(c) != 0) CT(isupper, isupper(c) != 0) CT(islower, islower(c) != 0)
CT(isprint, isprint(c) != 0) CT(isgraph, isgraph(c) != 0) CT(ispunct, ispunct(c) != 0) CT(iscntrl, iscntrl(c) != 0) CT(isxdigit, isxdigit(c) != 0) CT(isblank, isblank(c) != 0)
C(int, tolower, int c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; }
C(int, toupper, int c) { return c >= 'a' && c <= 'z' ? c - 32 : c; }
ALIAS(_tolower, c_tolower)
ALIAS(_toupper, c_toupper)
C(int, __isascii, int c) { return !(c & ~127); }
C(int, isleadbyte, int c) { (void)c; return 0; }
#define WT(name, fn) C(int, name, uint16_t c) { return fn(c) != 0; }
WT(iswalpha, iswalpha) WT(iswdigit, iswdigit) WT(iswalnum, iswalnum) WT(iswspace, iswspace) WT(iswupper, iswupper) WT(iswlower, iswlower) WT(iswprint, iswprint) WT(iswpunct, iswpunct) WT(iswcntrl, iswcntrl) WT(iswxdigit, iswxdigit) WT(iswgraph, iswgraph)
C(int, iswascii, uint16_t c) { return c < 128; }
C(uint16_t, towlower, uint16_t c) { return towlower(c); }
C(uint16_t, towupper, uint16_t c) { return towupper(c); }
static uint16_t ctab[257 + 128];
static uint16_t *pctype = ctab + 1;
static uint8_t lmap[384], umap[384];
static const uint8_t *plmap = lmap + 128, *pumap = umap + 128;
static __attribute__((constructor)) void tables(void) {
	for (int c = 0; c < 256; c++) {
		ctab[c + 1] = c < 128 ? (isupper(c) ? 1 : 0) | (islower(c) ? 2 : 0) | (isdigit(c) ? 4 : 0) | (isspace(c) ? 8 : 0) | (ispunct(c) ? 16 : 0) | (iscntrl(c) ? 32 : 0) | (c == ' ' || c == '\t' ? 64 : 0) | (isxdigit(c) ? 128 : 0) | (isalpha(c) ? 0x100 : 0) : 0;
		lmap[c + 128] = tolower(c); umap[c + 128] = toupper(c);
	}
}
DATA("_pctype", pctype)
C(const uint16_t *, __pctype_func, void) { return pctype; }
C(const uint16_t **, __p__pctype, void) { return (const uint16_t **)&pctype; }
C(const uint8_t **, __p__tolower, void) { return &plmap; }
C(int, _isctype, int c, int m) { return c >= -1 && c < 256 ? pctype[c] & m : 0; }
C(int, iswctype, uint16_t c, uint16_t m) { return c < 256 ? pctype[c] & m : (iswalpha(c) ? m & 0x103 : 0); }
ALIAS(_iswctype_l, c_iswctype)

// --- locale ------------------------------------------------------------------------------------------
static struct { char *dp, *ts, *g, *i, *cs, *mdp, *mts, *mg, *ps, *ns; char c[8]; wchar16 *w[8]; } lc;
// categories : 0 LC_ALL, 1 COLLATE, 2 CTYPE, 3 MONETARY, 4 NUMERIC, 5 TIME
static const Langue *cat_langue[6] = {&langue_c, &langue_c, &langue_c, &langue_c, &langue_c, &langue_c};
static char cat_nom[6][64] = {"C", "C", "C", "C", "C", "C"};
static const char *const cat_noms[] = {"LC_ALL", "LC_COLLATE", "LC_CTYPE", "LC_MONETARY", "LC_NUMERIC", "LC_TIME"};
const Langue *crt_nombres(void) { return cat_langue[4]; }
C(void *, localeconv, void) {
	static char mon[8], mil[8], cs[16], code[8], neg[4], pt[4], mt[4];
	static wchar16 w[8][8];
	const Langue *n = cat_langue[4], *m = cat_langue[3];
	bool nc = n == &langue_c, mc = m == &langue_c;
	pt[0] = n->dec;
	mt[0] = mc ? 0 : m->dec;
	snprintf(mil, sizeof mil, "%s", n->mil);
	snprintf(mon, sizeof mon, "%s", m->wmil == 0x202f ? "\xe2\x80\xaf" : m->mil);
	snprintf(cs, sizeof cs, "%s", m->symbole);
	snprintf(code, sizeof code, "%s", m->code_monnaie);
	snprintf(neg, sizeof neg, "%s", m->negatif);
	lc.dp = pt; lc.ts = mil; lc.g = nc ? "" : "\3"; lc.i = code; lc.cs = cs; lc.mdp = mt; lc.mts = mon; lc.mg = mc ? "" : "\3"; lc.ps = ""; lc.ns = neg;
	lc.c[0] = m->frac; memcpy(lc.c + 1, m->chiffres, 7);
	const char *src[8] = {pt, n->wmil == 0x202f ? "\xe2\x80\xaf" : n->mil, code, cs, mt, mon, "", neg};
	for (int i = 0; i < 8; i++) { u8_to_u16(src[i], -1, w[i], 8); lc.w[i] = w[i]; }
	return &lc;
}
char *crt_setlocale(int cat, const char *name) {
	if (cat < 0 || cat > 5) return NULL;
	if (name) {
		char canon[64];
		if (!cat && !strncmp(name, "LC_", 3)) { // la chaine composee qu'on a rendue
			for (const char *p = name; *p;) {
				const char *eq = strchr(p, '='), *end = strchr(p, ';');
				if (!end) end = p + strlen(p);
				if (!eq || eq > end) return NULL;
				char v[64];
				snprintf(v, sizeof v, "%.*s", (int)(end - eq - 1), eq + 1);
				for (int i = 1; i < 6; i++) if ((size_t)(eq - p) == strlen(cat_noms[i]) && !memcmp(p, cat_noms[i], eq - p) && !crt_setlocale(i, v)) return NULL;
				p = *end ? end + 1 : end;
			}
		} else {
			const Langue *l = langue_trouver(name, canon, sizeof canon);
			if (!l) return NULL;
			for (int i = cat ? cat : 1; i <= (cat ? cat : 5); i++) { cat_langue[i] = l; strcpy(cat_nom[i], canon); }
		}
	}
	if (cat) return cat_nom[cat];
	static char all[400];
	int i = 2;
	while (i < 6 && !strcmp(cat_nom[i], cat_nom[1])) i++;
	if (i == 6) return cat_nom[1];
	snprintf(all, sizeof all, "LC_COLLATE=%s;LC_CTYPE=%s;LC_MONETARY=%s;LC_NUMERIC=%s;LC_TIME=%s", cat_nom[1], cat_nom[2], cat_nom[3], cat_nom[4], cat_nom[5]);
	return all;
}
C(char *, setlocale, int cat, const char *l) { return crt_setlocale(cat, l); }
C(wchar16 *, _wsetlocale, int cat, const wchar16 *l) {
	static wchar16 r[400];
	char *a = l ? u8dup(l) : NULL, *s = crt_setlocale(cat, a);
	free(a);
	if (!s) return NULL;
	u8_to_u16(s, -1, r, 400);
	return r;
}
C(int, _configthreadlocale, int f) { (void)f; return 2; }
C(uint32_t, ___lc_codepage_func, void) { return 65001; }
C(uint32_t, ___lc_collate_cp_func, void) { return 65001; }
C(int, ___mb_cur_max_func, void) { return 4; }
ALIAS(___mb_cur_max_l_func, c____mb_cur_max_func)
static int mb_cur_max = 4, lc_codepage = 65001;
DATA("__mb_cur_max", mb_cur_max)
DATA("__lc_codepage", lc_codepage)
C(int *, __p___mb_cur_max, void) { return &mb_cur_max; }
C(void *, ___lc_locale_name_func, void) { static wchar16 *n[6]; return n; }
C(void *, _create_locale, int c, const char *n) { (void)c; (void)n; return (void *)1; }
C(void *, _get_current_locale, void) { return (void *)1; }
C(void, _free_locale, void *l) { (void)l; }
C(int, _setmbcp, int c) { (void)c; return 0; }
C(int, _getmbcp, void) { return 65001; }
C(void, _lock_locales, void) {}
C(void, _unlock_locales, void) {}

// --- maths ----------------------------------------------------------------------------------------------
#define M1(n) C_AS(#n, double, n, double x) { X87; return n(x); } C_AS(#n "f", float, n##f, float x) { X87; return n##f(x); }
#define M2(n) C_AS(#n, double, n, double x, double y) { X87; return n(x, y); } C_AS(#n "f", float, n##f, float x, float y) { X87; return n##f(x, y); }
M1(sin) M1(cos) M1(tan) M1(asin) M1(acos) M1(atan) M1(sinh) M1(cosh) M1(tanh) M1(asinh) M1(acosh) M1(atanh) M1(exp) M1(exp2) M1(expm1) M1(log) M1(log10) M1(log2) M1(log1p) M1(sqrt) M1(cbrt) M1(floor) M1(ceil) M1(round) M1(trunc) M1(rint) M1(nearbyint) M1(fabs) M1(erf) M1(erfc) M1(tgamma) M1(lgamma) M1(logb)
M2(atan2) M2(pow) M2(fmod) M2(hypot) M2(fmin) M2(fmax) M2(copysign) M2(remainder) M2(fdim) M2(nextafter)
C_AS("frexp", double, frexp, double x, int *e) { X87; return frexp(x, e); }
C_AS("ldexp", double, ldexp, double x, int e) { X87; return ldexp(x, e); }
C_AS("ldexpf", float, ldexpf, float x, int e) { X87; return ldexpf(x, e); }
C_AS("scalbn", double, scalbn, double x, int e) { X87; return scalbn(x, e); }
C_AS("modf", double, modf, double x, double *i) { X87; return modf(x, i); }
C_AS("modff", float, modff, float x, float *i) { X87; return modff(x, i); }
C_AS("fma", double, fma, double a, double b, double c) { X87; return fma(a, b, c); }
C_AS("lround", int, lround, double x) { X87; return lround(x); }
C_AS("llround", int64_t, llround, double x) { X87; return llround(x); }
C_AS("lrint", int, lrint, double x) { X87; return lrint(x); }
C_AS("llrint", int64_t, llrint, double x) { X87; return llrint(x); }
C_AS("ilogb", int, ilogb, double x) { X87; return ilogb(x); }
C(double, _hypot, double a, double b) { X87; return hypot(a, b); }
C(double, _copysign, double a, double b) { return copysign(a, b); }
C(int, _isnan, double x) { return isnan(x); }
C(int, _finite, double x) { return isfinite(x); }
C(int, _fpclass, double x) { return isnan(x) ? 2 : isinf(x) ? (x < 0 ? 4 : 0x200) : x == 0 ? (signbit(x) ? 0x20 : 0x40) : x < 0 ? 8 : 0x100; }
static short classify(double x) { return isnan(x) ? 2 : isinf(x) ? 1 : x == 0 ? 0 : !isnormal(x) ? -2 : -1; }
C(short, _dclass, double x) { return classify(x); }
C(short, _fdclass, float x) { return isnan(x) ? 2 : isinf(x) ? 1 : x == 0 ? 0 : !isnormal(x) ? -2 : -1; }
C(short, _dtest, double *x) { return classify(*x); }
C(int, _dsign, double x) { return signbit(x) ? 0x8000 : 0; }
C(int, _fdsign, float x) { return signbit(x) ? 0x8000 : 0; }
C(unsigned, _controlfp, unsigned v, unsigned m) { (void)v; (void)m; return 0x9001f; }
ALIAS(_control87, c__controlfp)
C(int, _controlfp_s, unsigned *cur, unsigned v, unsigned m) { (void)v; (void)m; if (cur) *cur = 0x9001f; return 0; }
C(void, _clearfp, void) {}
C(void, _fpreset, void) {}
C(int, fegetround, void) { unsigned m = __builtin_ia32_stmxcsr(); return (m >> 5) & 0x300; }
C(int, fesetround, int r) { __builtin_ia32_ldmxcsr((__builtin_ia32_stmxcsr() & ~0x6000u) | (r & 0x300) << 5); return 0; }
C(int, fegetenv, uint32_t *e) { e[0] = __builtin_ia32_stmxcsr(); e[1] = 0; return 0; }
C(int, fesetenv, const uint32_t *e) { (void)e; return 0; }

// --- hasard, tri, temps -------------------------------------------------------------------------------------
static __thread uint32_t rnd_state = 1;
C(void, srand, unsigned s) { rnd_state = s; }
C(int, rand, void) { rnd_state = rnd_state * 214013 + 2531011; return rnd_state >> 16 & 0x7fff; } // la suite de Microsoft
C(int, rand_s, uint32_t *v) { extern WINAPI uint8_t w_SystemFunction036(void *, DWORD); return w_SystemFunction036(v, 4) ? 0 : 22; }
typedef CRTAPI int Cmp(const void *, const void *);
typedef CRTAPI int CmpS(void *, const void *, const void *);
// Tri a nous et pas celui de la libc : le comparateur du programme peut lancer une exception, et le deroulement ne sait
// remonter que des cadres qui ont leurs tables (.eh_frame), ce qui n'est pas le cas de musl.
typedef struct { Cmp *f; CmpS *fs; void *arg; size_t size; } Tri;
static int cmp(const Tri *t, const void *a, const void *b) { return t->fs ? t->fs(t->arg, a, b) : t->f(a, b); }
static void swap(const Tri *t, char *a, char *b) { if (a != b) for (size_t i = 0; i < t->size; i++) { char c = a[i]; a[i] = b[i]; b[i] = c; } }
static void sift(const Tri *t, char *p, size_t i, size_t n) { // tas : secours contre les cas quadratiques
	for (size_t c; (c = 2 * i + 1) < n; i = c) {
		if (c + 1 < n && cmp(t, p + c * t->size, p + (c + 1) * t->size) < 0) c++;
		if (cmp(t, p + i * t->size, p + c * t->size) >= 0) return;
		swap(t, p + i * t->size, p + c * t->size);
	}
}
static void trier(const Tri *t, char *p, size_t n, int depth) {
	size_t s = t->size;
	while (n > 8) {
		if (!depth--) {
			for (size_t i = n / 2; i--;) sift(t, p, i, n);
			for (size_t i = n; --i;) { swap(t, p, p + i * s); sift(t, p, 0, i); }
			return;
		}
		char *mid = p + n / 2 * s, *end = p + (n - 1) * s; // pivot : mediane de trois, rangee en tete
		if (cmp(t, p, mid) > 0) swap(t, p, mid);
		if (cmp(t, p, end) > 0) swap(t, p, end);
		if (cmp(t, mid, end) > 0) swap(t, mid, end);
		swap(t, p, mid);
		size_t i = 0, j = n;
		for (;;) { // bornes verifiees : un comparateur incoherent ne doit pas faire sortir du tableau
			while (++i < n && cmp(t, p + i * s, p) < 0) {}
			while (--j && cmp(t, p + j * s, p) > 0) {}
			if (i >= j) break;
			swap(t, p + i * s, p + j * s);
		}
		swap(t, p, p + j * s);
		if (j < n - j - 1) { trier(t, p, j, depth); p += (j + 1) * s; n -= j + 1; }
		else { trier(t, p + (j + 1) * s, n - j - 1, depth); n = j; }
	}
	for (size_t i = 1; i < n; i++) for (size_t j = i; j && cmp(t, p + (j - 1) * s, p + j * s) > 0; j--) swap(t, p + (j - 1) * s, p + j * s);
}
static void trier_tout(Tri t, void *p, size_t n) { int d = 0; for (size_t k = n; k; k >>= 1) d += 2; if (t.size) trier(&t, p, n, d); }
C(void, qsort, void *p, size_t n, size_t s, Cmp *f) { trier_tout((Tri){f, NULL, NULL, s}, p, n); }
C(void, qsort_s, void *p, size_t n, size_t s, CmpS *f, void *arg) { trier_tout((Tri){NULL, f, arg, s}, p, n); }
C(void *, bsearch, const void *k, const void *p, size_t n, size_t s, Cmp *f) {
	const char *b = p;
	while (n) { const char *m = b + n / 2 * s; int r = f(k, m); if (!r) return (void *)m; if (r > 0) { b = m + s; n -= n / 2 + 1; } else n /= 2; }
	return NULL;
}
C(void *, _lfind, const void *k, const void *p, unsigned *n, unsigned s, Cmp *f) { for (unsigned i = 0; i < *n; i++) if (!f(k, (char *)p + i * s)) return (char *)p + i * s; return NULL; }
C(int64_t, _time64, int64_t *t) { int64_t v = time(NULL); if (t) *t = v; return v; }
#ifdef __x86_64__
ALIAS(time, c__time64)
#endif
C(int, _time32, int *t) { int v = time(NULL); if (t) *t = v; return v; }
C(int, clock, void) { struct timespec t; clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &t); return t.tv_sec * 1000 + t.tv_nsec / 1000000; }
C(double, _difftime64, int64_t a, int64_t b) { return a - b; }
#ifdef __x86_64__
ALIAS(difftime, c__difftime64)
#endif
typedef struct { int sec, min, hour, mday, mon, year, wday, yday, isdst; } WTm;
static void to_w(const struct tm *m, WTm *w) { *w = (WTm){m->tm_sec, m->tm_min, m->tm_hour, m->tm_mday, m->tm_mon, m->tm_year, m->tm_wday, m->tm_yday, m->tm_isdst}; }
static struct tm to_h(const WTm *w) { return (struct tm){.tm_sec = w->sec, .tm_min = w->min, .tm_hour = w->hour, .tm_mday = w->mday, .tm_mon = w->mon, .tm_year = w->year, .tm_wday = w->wday, .tm_yday = w->yday, .tm_isdst = w->isdst}; }
static int tm_of(WTm *o, const int64_t *t, bool local) { time_t v = *t; struct tm m; if (v < 0 || !(local ? localtime_r(&v, &m) : gmtime_r(&v, &m))) return 22; to_w(&m, o); return 0; }
static __thread WTm tm_static;
C(WTm *, _localtime64, const int64_t *t) { return tm_of(&tm_static, t, true) ? NULL : &tm_static; }
#ifdef __x86_64__
ALIAS(localtime, c__localtime64)
#endif
C(WTm *, _gmtime64, const int64_t *t) { return tm_of(&tm_static, t, false) ? NULL : &tm_static; }
#ifdef __x86_64__
ALIAS(gmtime, c__gmtime64)
#endif
C(int, _localtime64_s, WTm *o, const int64_t *t) { return tm_of(o, t, true); }
C(int, _gmtime64_s, WTm *o, const int64_t *t) { return tm_of(o, t, false); }
C(int64_t, _mktime64, WTm *w) { struct tm m = to_h(w); time_t r = mktime(&m); to_w(&m, w); return r; }
#ifdef __x86_64__
ALIAS(mktime, c__mktime64)
#endif
C(int64_t, _mkgmtime64, WTm *w) { struct tm m = to_h(w); time_t r = timegm(&m); to_w(&m, w); return r; }
ALIAS(_mkgmtime, c__mkgmtime64)
C(size_t, strftime, char *d, size_t n, const char *f, const WTm *w) { return langue_date(cat_langue[5], d, n, f, (const LTm *)w); }
C(size_t, _strftime_l, char *d, size_t n, const char *f, const WTm *w, void *l) { (void)l; return c_strftime(d, n, f, w); }
C(size_t, wcsftime, wchar16 *d, size_t n, const wchar16 *f, const WTm *w) { char *a = u8dup(f), t[512]; size_t r = c_strftime(t, sizeof t, a, w); free(a); if (!r || (size_t)u8_to_u16(t, -1, NULL, 0) > n) { if (n) *d = 0; return 0; } return u8_to_u16(t, -1, d, n) - 1; }
C(char *, asctime, const WTm *w) { struct tm m = to_h(w); return asctime(&m); }
C(char *, _ctime64, const int64_t *t) { time_t v = *t; return ctime(&v); }
#ifdef __x86_64__
ALIAS(ctime, c__ctime64)
#endif
#ifdef __i386__
ALIAS(time, c__time32)
C_AS("difftime", double, difftime32, int a, int b) { return (double)a - b; }
C_AS("localtime", WTm *, localtime32, const int *t) { int64_t v = *t; return c__localtime64(&v); }
C_AS("gmtime", WTm *, gmtime32, const int *t) { int64_t v = *t; return c__gmtime64(&v); }
C_AS("mktime", int, mktime32, WTm *w) { return c__mktime64(w); }
C_AS("ctime", char *, ctime32, const int *t) { int64_t v = *t; return c__ctime64(&v); }
#endif
typedef struct { int64_t t; uint16_t ms; int16_t tz, dst; } TimeB;
C(void, _ftime64, TimeB *o) { struct timespec s; clock_gettime(CLOCK_REALTIME, &s); o->t = s.tv_sec; o->ms = s.tv_nsec / 1000000; o->tz = 0; o->dst = 0; }
ALIAS(_ftime64_s, c__ftime64)
#ifdef __i386__
typedef struct { int32_t t; uint16_t ms; int16_t tz, dst; } TimeB32; // en 32 bits, _ftime garde une heure sur 32 bits
C(void, _ftime32, TimeB32 *o) { TimeB b; c__ftime64(&b); *o = (TimeB32){(int32_t)b.t, b.ms, b.tz, b.dst}; }
ALIAS(_ftime, c__ftime32)
#else
ALIAS(_ftime, c__ftime64)
#endif
static int c_timezone, c_daylight, c_dstbias;
static char tz0[64] = "CET", tz1[64] = "CEST", *tzn[2] = {tz0, tz1};
DATA("_timezone", c_timezone)
DATA("_daylight", c_daylight)
DATA("_tzname", tzn)
C(int *, __timezone, void) { return &c_timezone; }
C(int *, __daylight, void) { return &c_daylight; }
C(int *, __dstbias, void) { return &c_dstbias; }
C(char **, __tzname, void) { return tzn; }
C(int *, __p__timezone, void) { return &c_timezone; }
C(int *, __p__daylight, void) { return &c_daylight; }
C(int *, __p__dstbias, void) { return &c_dstbias; }
C(char **, __p__tzname, void) { return tzn; }
C(int, _ismbblead, unsigned c) { return 0; } // UTF-8 n'a pas d'octet de tete au sens des pages 932 a 950
C(int, _ismbbtrail, unsigned c) { return 0; }
C(void, _tzset, void) { tzset(); }
ALIAS(tzset, c__tzset)
C(int, _get_timezone, int *v) { *v = c_timezone; return 0; }

// --- demarrage et fin ---------------------------------------------------------------------------------------
static int c_argc;
static char **c_argv, **c_env;
static wchar16 **c_wargv, **c_wenv, *c_wpgm;
static char *c_acmdln, *c_pgm;
static wchar16 *c_wcmdln;
DATA("__argc", c_argc)
DATA("__argv", c_argv)
DATA("__wargv", c_wargv)
DATA("_environ", c_env)
DATA("__initenv", c_env)
DATA("_wenviron", c_wenv)
DATA("__winitenv", c_wenv)
DATA("_acmdln", c_acmdln)
DATA("_wcmdln", c_wcmdln)
DATA("_pgmptr", c_pgm)
static void split_args(void) {
	if (c_argv) return;
	extern WINAPI char *w_GetCommandLineA(void);
	c_acmdln = w_GetCommandLineA();
	c_wcmdln = u16dup(c_acmdln);
	char *copy = strdup(c_acmdln), *o = copy;
	c_argv = calloc(strlen(copy) / 2 + 2, sizeof *c_argv);
	for (const char *p = c_acmdln; *p;) {
		while (*p == ' ' || *p == '\t') p++;
		if (!*p) break;
		c_argv[c_argc++] = o;
		bool q = false;
		while (*p && (q || (*p != ' ' && *p != '\t'))) {
			int bs = 0;
			while (*p == '\\') { p++; bs++; }
			if (*p == '"') { for (int i = 0; i < bs / 2; i++) *o++ = '\\'; if (bs & 1) *o++ = '"'; else q = !q; p++; }
			else { for (int i = 0; i < bs; i++) *o++ = '\\'; if (*p && (q || (*p != ' ' && *p != '\t'))) *o++ = *p++; }
		}
		if (*p) p++;
		*o++ = 0;
	}
	c_wargv = calloc(c_argc + 1, sizeof *c_wargv);
	for (int i = 0; i < c_argc; i++) c_wargv[i] = u16dup(c_argv[i]);
	c_env = calloc(nenv + 1, sizeof *c_env);
	c_wenv = calloc(nenv + 1, sizeof *c_wenv);
	for (int i = 0; i < nenv; i++) { c_env[i] = strdup(envv[i]); c_wenv[i] = u16dup(envv[i]); }
	c_pgm = exe_winpath;
	c_wpgm = u16dup(exe_winpath);
}
C(int, __getmainargs, int *argc, char ***argv, char ***env, int glob, void *si) { (void)glob; (void)si; split_args(); *argc = c_argc; *argv = c_argv; *env = c_env; return 0; }
C(int, __wgetmainargs, int *argc, wchar16 ***argv, wchar16 ***env, int glob, void *si) { (void)glob; (void)si; split_args(); *argc = c_argc; *argv = c_wargv; *env = c_wenv; return 0; }
C(int, _configure_narrow_argv, int m) { (void)m; split_args(); return 0; }
ALIAS(_configure_wide_argv, c__configure_narrow_argv)
C(int, _initialize_narrow_environment, void) { split_args(); return 0; }
ALIAS(_initialize_wide_environment, c__initialize_narrow_environment)
C(char **, _get_initial_narrow_environment, void) { split_args(); return c_env; }
C(wchar16 **, _get_initial_wide_environment, void) { split_args(); return c_wenv; }
C(int *, __p___argc, void) { split_args(); return &c_argc; }
C(char ***, __p___argv, void) { split_args(); return &c_argv; }
C(wchar16 ***, __p___wargv, void) { split_args(); return &c_wargv; }
C(char ***, __p__environ, void) { split_args(); return &c_env; }
C(wchar16 ***, __p__wenviron, void) { split_args(); return &c_wenv; }
C(char ***, __p___initenv, void) { split_args(); return &c_env; }
C(char **, __p__acmdln, void) { split_args(); return &c_acmdln; }
C(wchar16 **, __p__wcmdln, void) { split_args(); return &c_wcmdln; }
C(char **, __p__pgmptr, void) { split_args(); return &c_pgm; }
C(int, _get_pgmptr, char **p) { split_args(); *p = c_pgm; return 0; }
C(int, _get_wpgmptr, wchar16 **p) { split_args(); *p = c_wpgm; return 0; }
C(int *, __p__fmode, void) { return &c_fmode; }
C(int *, __p__commode, void) { return &c_commode; }
C(int, _set_fmode, int m) { c_fmode = m; return 0; }
static char *narrow_args(const char *cmd) { // la ligne de commande sans le nom du programme (WinMain)
	bool q = false;
	while (*cmd && (q || (*cmd != ' ' && *cmd != '\t'))) { if (*cmd == '"') q = !q; cmd++; }
	while (*cmd == ' ' || *cmd == '\t') cmd++;
	return (char *)cmd;
}
C(char *, _get_narrow_winmain_command_line, void) { split_args(); return narrow_args(c_acmdln); }
C(wchar16 *, _get_wide_winmain_command_line, void) { split_args(); return u16dup(narrow_args(c_acmdln)); }
C(char *, getenv, const char *k) {
	const char *v = env_get(k);
	return v ? (char *)v : NULL;
}
C(wchar16 *, _wgetenv, const wchar16 *k) { char *a = u8dup(k); const char *v = env_get(a); free(a); return v ? u16dup(v) : NULL; }
C(int, getenv_s, size_t *need, char *b, size_t n, const char *k) { const char *v = env_get(k); size_t l = v ? strlen(v) + 1 : 0; if (need) *need = l; if (!v) { if (n) *b = 0; return 0; } if (l > n) return 34; memcpy(b, v, l); return 0; }
C(int, _wgetenv_s, size_t *need, wchar16 *b, size_t n, const wchar16 *k) { char *a = u8dup(k); const char *v = env_get(a); free(a); size_t l = v ? u8_to_u16(v, -1, NULL, 0) + 1 : 0; if (need) *need = l; if (!v) { if (n) *b = 0; return 0; } if (l > n) return 34; u8_to_u16(v, -1, b, n); return 0; }
C(int, _dupenv_s, char **b, size_t *n, const char *k) { const char *v = env_get(k); *b = v ? c__strdup(v) : NULL; if (n) *n = v ? strlen(v) + 1 : 0; return 0; }
C(int, _wdupenv_s, wchar16 **b, size_t *n, const wchar16 *k) { char *a = u8dup(k); const char *v = env_get(a); free(a); *b = NULL; if (v) { int l = u8_to_u16(v, -1, NULL, 0) + 1; *b = heap_alloc(l * 2, true); u8_to_u16(v, -1, *b, l); } if (n) *n = v ? strlen(v) + 1 : 0; return 0; }
C(int, _putenv, const char *s) { char *k = strdup(s), *e = strchr(k, '='); if (e) { *e = 0; env_set(k, e[1] ? e + 1 : NULL); } free(k); return 0; }
ALIAS(putenv, c__putenv)
C(int, _wputenv, const wchar16 *s) { char *a = u8dup(s); c__putenv(a); free(a); return 0; }
C(int, _putenv_s, const char *k, const char *v) { env_set(k, *v ? v : NULL); return 0; }
C(int, _wputenv_s, const wchar16 *k, const wchar16 *v) { char *a = u8dup(k), *b = u8dup(v); c__putenv_s(a, b); free(a); free(b); return 0; }
// --- autres programmes : system, _popen, _spawn, _exec -----------------------------------
DWORD WINAPI w_WaitForSingleObject(HANDLE h, DWORD ms);
BOOL WINAPI w_GetExitCodeProcess(HANDLE h, DWORD *c);
BOOL WINAPI w_CloseHandle(HANDLE h);
static int finish(HANDLE p) {
	DWORD code = -1;
	w_WaitForSingleObject(p, 0xffffffff);
	w_GetExitCodeProcess(p, &code);
	w_CloseHandle(p);
	return code;
}
static HANDLE shell(const char *s, int in, int out) {
	char *line = NULL;
	if (asprintf(&line, "cmd.exe /c %s", s) < 0) return NULL;
	fflush(NULL);
	HANDLE p = spawn_line(NULL, line, NULL, in, out);
	free(line);
	return p;
}
C(int, system, const char *s) {
	if (!s) return 1;
	HANDLE p = shell(s, -1, -1);
	if (!p) { seterr(); return -1; }
	return finish(p);
}
C(int, _wsystem, const wchar16 *s) { if (!s) return 1; char *a = u8dup(s); int r = c_system(a); free(a); return r; }
static struct { WFile *w; HANDLE p; } piped[32];
C(WFile *, _popen, const char *cmd, const char *mode) {
	int fd[2], i = 0;
	while (i < 32 && piped[i].w) i++;
	bool rd = *mode == 'r';
	if (i == 32 || (!rd && *mode != 'w') || pipe2(fd, O_CLOEXEC)) { c_errno = 22; return NULL; }
	HANDLE p = shell(cmd, rd ? -1 : fd[0], rd ? fd[1] : -1);
	close(fd[rd]);
	if (!p) { close(fd[!rd]); seterr(); return NULL; }
	piped[i].p = p;
	return piped[i].w = wrap(fdopen(fd[!rd], rd ? "r" : "w"), mode);
}
C(WFile *, _wpopen, const wchar16 *cmd, const wchar16 *mode) { char *a = u8dup(cmd), *b = u8dup(mode); WFile *w = c__popen(a, b); free(a); free(b); return w; }
C(int, _pclose, WFile *w) {
	for (int i = 0; i < 32; i++) if (w && piped[i].w == w) {
		HANDLE p = piped[i].p;
		piped[i].w = NULL;
		c_fclose(w);
		return finish(p);
	}
	c_errno = 9;
	return -1;
}
// msvcrt colle les arguments avec des espaces, sans guillemets. envp nul : l'environnement courant.
static intptr_t spawn(int mode, const char *path, const char *const *argv, const char *const *envp) {
	size_t n = 1, ne = 2;
	for (int i = 0; argv[i]; i++) n += strlen(argv[i]) + 1;
	for (int i = 0; envp && envp[i]; i++) ne += strlen(envp[i]) + 1;
	char *line = calloc(1, n), *o = line, *env = envp ? calloc(1, ne) : NULL, *e = env;
	for (int i = 0; argv[i]; i++) { if (i) *o++ = ' '; o = stpcpy(o, argv[i]); }
	for (int i = 0; env && envp[i]; i++) e = stpcpy(e, envp[i]) + 1;
	fflush(NULL);
	HANDLE p = spawn_line(path, line, env, -1, -1);
	free(line);
	free(env);
	if (!p) { c_errno = 2; return -1; }
	if (mode == 1 || mode == 3 || mode == 4) return (intptr_t)p; // P_NOWAIT, P_NOWAITO, P_DETACH
	int code = finish(p);
	// P_OVERLAY : Windows rend 0 a l'appelant aussitot ; ici on attend et on transmet le vrai code.
	if (mode == 2) { fflush(NULL); _exit(code & 255); }
	return code;
}
static intptr_t spawn_w(int mode, const wchar16 *path, const wchar16 *const *argv, const wchar16 *const *envp) {
	const char *a[256], *e[512];
	int n = 0, m = 0;
	while (n < 255 && argv[n]) { a[n] = u8dup(argv[n]); n++; }
	a[n] = NULL;
	while (envp && m < 511 && envp[m]) { e[m] = u8dup(envp[m]); m++; }
	e[m] = NULL;
	char *p = u8dup(path);
	intptr_t r = spawn(mode, p, a, envp ? e : NULL);
	free(p);
	while (n) free((void *)a[--n]);
	while (m) free((void *)e[--m]);
	return r;
}
C(intptr_t, _spawnv, int m, const char *p, const char *const *a) { return spawn(m, p, a, NULL); }
C(intptr_t, _spawnve, int m, const char *p, const char *const *a, const char *const *e) { return spawn(m, p, a, e); }
C(intptr_t, _spawnvp, int m, const char *p, const char *const *a) { return spawn(m, p, a, NULL); }
C(intptr_t, _spawnvpe, int m, const char *p, const char *const *a, const char *const *e) { return spawn(m, p, a, e); }
C(intptr_t, _wspawnv, int m, const wchar16 *p, const wchar16 *const *a) { return spawn_w(m, p, a, NULL); }
C(intptr_t, _wspawnve, int m, const wchar16 *p, const wchar16 *const *a, const wchar16 *const *e) { return spawn_w(m, p, a, e); }
C(intptr_t, _wspawnvp, int m, const wchar16 *p, const wchar16 *const *a) { return spawn_w(m, p, a, NULL); }
C(intptr_t, _wspawnvpe, int m, const wchar16 *p, const wchar16 *const *a, const wchar16 *const *e) { return spawn_w(m, p, a, e); }
// Formes a liste : arguments jusqu'au pointeur nul ; « e » : l'environnement le suit.
#define LIST MSVA(first); typeof(first) v[128] = {first}; int i = 0; while (i < 127 && v[i]) { i++; v[i] = (typeof(first))a[i - 1]; }
C(intptr_t, _spawnl, int m, const char *p, const char *first, ...) { LIST return spawn(m, p, v, NULL); }
C(intptr_t, _spawnlp, int m, const char *p, const char *first, ...) { LIST return spawn(m, p, v, NULL); }
C(intptr_t, _spawnle, int m, const char *p, const char *first, ...) { LIST return spawn(m, p, v, (const char *const *)a[i]); }
C(intptr_t, _spawnlpe, int m, const char *p, const char *first, ...) { LIST return spawn(m, p, v, (const char *const *)a[i]); }
C(intptr_t, _wspawnl, int m, const wchar16 *p, const wchar16 *first, ...) { LIST return spawn_w(m, p, v, NULL); }
C(intptr_t, _wspawnlp, int m, const wchar16 *p, const wchar16 *first, ...) { LIST return spawn_w(m, p, v, NULL); }
C(intptr_t, _execv, const char *p, const char *const *a) { return spawn(2, p, a, NULL); }
C(intptr_t, _execvp, const char *p, const char *const *a) { return spawn(2, p, a, NULL); }
C(intptr_t, _execve, const char *p, const char *const *a, const char *const *e) { return spawn(2, p, a, e); }
C(intptr_t, _execvpe, const char *p, const char *const *a, const char *const *e) { return spawn(2, p, a, e); }
C(intptr_t, _execl, const char *p, const char *first, ...) { LIST return spawn(2, p, v, NULL); }
C(intptr_t, _execlp, const char *p, const char *first, ...) { LIST return spawn(2, p, v, NULL); }
C(intptr_t, _execle, const char *p, const char *first, ...) { LIST return spawn(2, p, v, (const char *const *)a[i]); }
C(intptr_t, _wexecv, const wchar16 *p, const wchar16 *const *a) { return spawn_w(2, p, a, NULL); }
C(intptr_t, _wexecvp, const wchar16 *p, const wchar16 *const *a) { return spawn_w(2, p, a, NULL); }
C(intptr_t, _wexecl, const wchar16 *p, const wchar16 *first, ...) { LIST return spawn_w(2, p, v, NULL); }
C(intptr_t, _cwait, int *status, intptr_t h, int action) {
	(void)action;
	DWORD code = -1;
	if (w_WaitForSingleObject((HANDLE)h, 0xffffffff) || !w_GetExitCodeProcess((HANDLE)h, &code)) { c_errno = 10; return -1; } // ECHILD
	w_CloseHandle((HANDLE)h);
	if (status) *status = code;
	return h;
}

// --- anciennes fonctions de msvcrt.dll (programmes construits avec Visual C++ 6) ---------------
static int c_fdiv; // _adjust_fdiv : la division du processeur n'a pas a etre corrigee
DATA("_adjust_fdiv", c_fdiv)
C(wchar16 ***, __p___winitenv, void) { split_args(); return &c_wenv; }
#ifdef __i386__
// _ftol : ST0 tronque vers un entier de 64 bits dans edx:eax.
void c__ftol(void);
__asm__(".text\n.globl c__ftol\nc__ftol:\n\tsub $12,%esp\n\tfnstcw (%esp)\n\tmovzwl (%esp),%eax\n\torw $0x0c00,%ax\n\tmovw %ax,2(%esp)\n"
	"\tfldcw 2(%esp)\n\tfistpll 4(%esp)\n\tfldcw (%esp)\n\tmovl 4(%esp),%eax\n\tmovl 8(%esp),%edx\n\tadd $12,%esp\n\tret\n");
EXPORT("_ftol", c__ftol)
// class exception de msvcrt : { table, texte, texte a liberer }, methodes thiscall
#define METHOD __attribute__((thiscall, force_align_arg_pointer))
typedef struct { void *const *vt; char *what; int owned; } Except;
static void except_set(Except *e, const char *s, bool copy) {
	e->what = (char *)s;
	e->owned = 0;
	if (s && copy) { size_t n = strlen(s) + 1; char *p = heap_alloc(n, false); if (p) memcpy(p, s, n); e->what = p; e->owned = p != NULL; }
}
static METHOD void except_end(Except *e) { if (e->owned) c_free(e->what); e->owned = 0; }
static METHOD void *except_delete(Except *e, unsigned flags) { except_end(e); if (flags & 1) c_free(e); return e; }
static METHOD const char *except_what(Except *e) { return e->what ? e->what : "Unknown exception"; }
static void *const except_vt[] = {except_delete, except_what};
static METHOD Except *except_new(Except *e, const char *const *s) { e->vt = except_vt; except_set(e, *s, true); return e; }
static METHOD Except *except_copy(Except *e, const Except *o) { e->vt = except_vt; except_set(e, o->what, o->owned); return e; }
EXPORT("??0exception@@QAE@ABQBD@Z", except_new)
EXPORT("??0exception@@QAE@ABV0@@Z", except_copy)
EXPORT("??1exception@@UAE@XZ", except_end)
EXPORT("?what@exception@@UBEPBDXZ", except_what)
EXPORT("??_7exception@@6B@", except_vt)
#endif

typedef CRTAPI void Void(void);
C(void, _initterm, Void **a, Void **b) { for (; a < b; a++) if (*a) (*a)(); }
C(int, _initterm_e, int (CRTAPI **a)(void), int (CRTAPI **b)(void)) { for (; a < b; a++) if (*a) { int r = (*a)(); if (r) return r; } return 0; }
C(void, __set_app_type, int t) { (void)t; }
ALIAS(_set_app_type, c___set_app_type)
C(void, __setusermatherr, void *f) { (void)f; }
C(void *, _set_invalid_parameter_handler, void *h) { (void)h; return NULL; }
ALIAS(_set_thread_local_invalid_parameter_handler, c__set_invalid_parameter_handler)
C(void *, _set_purecall_handler, void *h) { (void)h; return NULL; }
C(int, _set_abort_behavior, unsigned a, unsigned b) { (void)a; (void)b; return 0; }
C(int, _set_error_mode, int m) { (void)m; return 0; }
C(int, _CrtSetReportMode, int a, int b) { (void)a; (void)b; return 0; }
C(void, _invalid_parameter_noinfo, void) {}
C(void, _invalid_parameter_noinfo_noreturn, void) { fprintf(stderr, "passerelle : parametre invalide dans la bibliotheque C\n"); w_ExitProcess(0xc0000417); }
C(void, _invoke_watson, void) { w_ExitProcess(0xc0000417); }

// fonctions a la sortie
static struct { void *f; int kind; void *arg; } atex[512];
static int natex;
C(int, atexit, Void *f) { if (natex == 512) return -1; atex[natex].f = (void *)f; atex[natex++].kind = 0; return 0; }
ALIAS(_crt_atexit, c_atexit)
ALIAS(_crt_at_quick_exit, c_atexit)
C(void *, _onexit, Void *f) { c_atexit(f); return (void *)f; }
C(void *, __dllonexit, Void *f, void **a, void **b) { (void)a; (void)b; c_atexit(f); return (void *)f; }
C(int, _initialize_onexit_table, void **t) { if (t) t[0] = t[1] = t[2] = NULL; return 0; }
C(int, _register_onexit_function, void **t, Void *f) { (void)t; return c_atexit(f); }
C(int, _execute_onexit_table, void **t) { (void)t; return 0; }
void crt_exit_flush(void) { fflush(NULL); }
static void (WINAPI *tls_atexit)(void *, uint32_t, void *); // destructeurs des « thread_local » de l'exe
C(void, _register_thread_local_exe_atexit_callback, void *f) { tls_atexit = f; }
static void run_atexit(void) { if (tls_atexit) { tls_atexit(NULL, 0, NULL); tls_atexit = NULL; } while (natex) { natex--; ((Void *)atex[natex].f)(); } }
C(void, exit, int code) { run_atexit(); w_ExitProcess(code); }
C(void, _exit, int code) { fflush(NULL); w_ExitProcess(code); }
ALIAS(_Exit, c__exit)
ALIAS(quick_exit, c_exit)
C(void, _cexit, void) { run_atexit(); fflush(NULL); }
C(void, _c_exit, void) {}
C(void, _amsg_exit, int m) { fprintf(stderr, "passerelle : erreur d'execution C %d\n", m); w_ExitProcess(255); }
static void *sig_fn[32];
C(void *, signal, int s, void *f) { if (s < 0 || s >= 32) return (void *)-1; void *o = sig_fn[s]; sig_fn[s] = f; return o; }
C(int, raise, int s) { if (s >= 0 && s < 32 && (uintptr_t)sig_fn[s] > 1) { ((void (CRTAPI *)(int))sig_fn[s])(s); return 0; } if (sig_fn[s] == (void *)1) return 0; w_ExitProcess(3); return 0; }
C(void, abort, void) { if ((uintptr_t)sig_fn[22] > 1) ((void (CRTAPI *)(int))sig_fn[22])(22); fflush(NULL); fprintf(stderr, "passerelle : le programme a appele abort()\n"); if (getenv("PASSERELLE_DEBUG")) fprintf(stderr, "depuis %p\n", __builtin_return_address(0)); _exit(3); }
C(void, _purecall, void) { c_abort(); }
C(void, _assert, const char *m, const char *f, unsigned l) { fprintf(stderr, "Assertion failed: %s, file %s, line %u\n", m, f, l); c_abort(); }
C(void, _wassert, const wchar16 *m, const wchar16 *f, unsigned l) { char *a = u8dup(m), *b = u8dup(f); c__assert(a, b, l); }
C(int, _XcptFilter, unsigned long code, void *p) { (void)code; (void)p; return 0; }
ALIAS(_seh_filter_exe, c__XcptFilter)
ALIAS(_seh_filter_dll, c__XcptFilter)

// fils
static pthread_mutex_t crt_locks[64];
static __attribute__((constructor)) void init_locks(void) { pthread_mutexattr_t a; pthread_mutexattr_init(&a); pthread_mutexattr_settype(&a, PTHREAD_MUTEX_RECURSIVE); for (int i = 0; i < 64; i++) pthread_mutex_init(&crt_locks[i], &a); }
C(void, _lock, int i) { pthread_mutex_lock(&crt_locks[i & 63]); }
C(void, _unlock, int i) { pthread_mutex_unlock(&crt_locks[i & 63]); }
typedef struct { void *fn, *arg; } Bt;
static WINAPI DWORD bt_start(void *p) { Bt b = *(Bt *)p; free(p); ((void (CRTAPI *)(void *))b.fn)(b.arg); return 0; }
C(uintptr_t, _beginthreadex, void *sa, unsigned stack, void *fn, void *arg, unsigned flags, unsigned *tid) { (void)sa; return (uintptr_t)thread_create(stack, fn, arg, flags, (DWORD *)tid); }
C(uintptr_t, _beginthread, void *fn, unsigned stack, void *arg) { Bt *b = malloc(sizeof *b); b->fn = fn; b->arg = arg; return (uintptr_t)thread_create(stack, (void *)bt_start, b, 0, NULL); }
C(void, _endthreadex, unsigned c) { w_ExitThread(c); }
C(void, _endthread, void) { w_ExitThread(0); }

C(void, __lconv_init, void) {}

// --- setjmp / longjmp : registres conserves par la convention Windows -----------------------------
#ifdef __x86_64__
__asm__(".text\n.p2align 4\n.globl w_setjmp\nw_setjmp:\n"
	"movq %rdx,0(%rcx)\n movq %rbx,8(%rcx)\n leaq 8(%rsp),%rax\n movq %rax,16(%rcx)\n movq %rbp,24(%rcx)\n movq %rsi,32(%rcx)\n movq %rdi,40(%rcx)\n"
	"movq %r12,48(%rcx)\n movq %r13,56(%rcx)\n movq %r14,64(%rcx)\n movq %r15,72(%rcx)\n movq (%rsp),%rax\n movq %rax,80(%rcx)\n stmxcsr 88(%rcx)\n fnstcw 92(%rcx)\n"
	"movdqu %xmm6,96(%rcx)\n movdqu %xmm7,112(%rcx)\n movdqu %xmm8,128(%rcx)\n movdqu %xmm9,144(%rcx)\n movdqu %xmm10,160(%rcx)\n movdqu %xmm11,176(%rcx)\n movdqu %xmm12,192(%rcx)\n movdqu %xmm13,208(%rcx)\n movdqu %xmm14,224(%rcx)\n movdqu %xmm15,240(%rcx)\n"
	"xorl %eax,%eax\n ret\n"
	".p2align 4\n.globl w_longjmp\nw_longjmp:\n"
	"movl %edx,%eax\n testl %eax,%eax\n jnz 1f\n incl %eax\n1:\n"
	"movq 8(%rcx),%rbx\n movq 24(%rcx),%rbp\n movq 32(%rcx),%rsi\n movq 40(%rcx),%rdi\n movq 48(%rcx),%r12\n movq 56(%rcx),%r13\n movq 64(%rcx),%r14\n movq 72(%rcx),%r15\n ldmxcsr 88(%rcx)\n fldcw 92(%rcx)\n"
	"movdqu 96(%rcx),%xmm6\n movdqu 112(%rcx),%xmm7\n movdqu 128(%rcx),%xmm8\n movdqu 144(%rcx),%xmm9\n movdqu 160(%rcx),%xmm10\n movdqu 176(%rcx),%xmm11\n movdqu 192(%rcx),%xmm12\n movdqu 208(%rcx),%xmm13\n movdqu 224(%rcx),%xmm14\n movdqu 240(%rcx),%xmm15\n"
	"movq 16(%rcx),%rsp\n jmpq *80(%rcx)\n");
#else
// jmp_buf x86 : ebp ebx edi esi esp eip, puis la chaine SEH.
__asm__(".text\n.p2align 4\n.globl w_setjmp\nw_setjmp:\n"
	"movl 4(%esp),%ecx\n movl %ebp,0(%ecx)\n movl %ebx,4(%ecx)\n movl %edi,8(%ecx)\n movl %esi,12(%ecx)\n leal 4(%esp),%eax\n movl %eax,16(%ecx)\n movl (%esp),%eax\n movl %eax,20(%ecx)\n movl %fs:0,%eax\n movl %eax,24(%ecx)\n xorl %eax,%eax\n ret\n"
	".p2align 4\n.globl w_longjmp\nw_longjmp:\n"
	"movl 4(%esp),%ecx\n movl 8(%esp),%eax\n testl %eax,%eax\n jnz 1f\n incl %eax\n1:\n movl 24(%ecx),%edx\n movl %edx,%fs:0\n"
	"movl 0(%ecx),%ebp\n movl 4(%ecx),%ebx\n movl 8(%ecx),%edi\n movl 12(%ecx),%esi\n movl 16(%ecx),%esp\n jmp *20(%ecx)\n");
#endif
extern void w_setjmp(void), w_longjmp(void);
EXPORT("_setjmp", w_setjmp)
ALIAS(_setjmpex, w_setjmp)
ALIAS(__intrinsic_setjmp, w_setjmp)
ALIAS(__intrinsic_setjmpex, w_setjmp)
EXPORT("longjmp", w_longjmp)
#ifdef __i386__
ALIAS(_setjmp3, w_setjmp)
#endif

#ifdef __i386__ // fonctions mathematiques que Visual C++ 32 bits appelle avec ses arguments dans xmm0 (et xmm1)
#define SSE2(name, body) __asm__(".text\n.p2align 4\nmsse_" #name ":\n pushl %ebp\n movl %esp,%ebp\n andl $-16,%esp\n subl $16,%esp\n" \
	body " call " #name "\n fstpl (%esp)\n movsd (%esp),%xmm0\n leave\n ret\n"); extern void msse_##name(void) __asm__("msse_" #name); EXPORT("_libm_sse2_" #name "_precise", msse_##name)
#define UN " movsd %xmm0,(%esp)\n"
SSE2(log, UN) SSE2(log10, UN) SSE2(exp, UN) SSE2(sin, UN) SSE2(cos, UN) SSE2(tan, UN) SSE2(asin, UN) SSE2(acos, UN) SSE2(atan, UN) SSE2(sqrt, UN)
SSE2(pow, " movsd %xmm0,(%esp)\n movsd %xmm1,8(%esp)\n")
#endif
