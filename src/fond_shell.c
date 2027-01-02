// Suite de fond.c : shlwapi, chaines WinRT, traces ETW classiques, impression (aucune imprimante, comme un Windows
// sans imprimante), ecran et saisie (user32), quelques fonctions C.
#include "noyau.h"
#include <langinfo.h>

#define WAP(ret, name, ...) WINAPI ret w_##name(__VA_ARGS__)
WAP(int, CompareStringW, uint32_t lcid, DWORD flags, const wchar16 *a, int na, const wchar16 *b, int nb);
WAP(void *, CoTaskMemAlloc, size_t n);
WAP(long, CoInitializeEx, void *p, DWORD flags);
WAP(void, CoUninitialize, void);
WAP(BOOL, CreateDirectoryW, const wchar16 *p, void *sa);
WAP(DWORD, GetFullPathNameW, const wchar16 *in, DWORD n, wchar16 *out, wchar16 **part);
WAP(DWORD, GetFileAttributesW, const wchar16 *p);
WAP(int, GetSystemMetrics, int i);
WAP(void *, GetCursor, void);
WAP(BOOL, GetCursorPos, int32_t *pt);
WAP(BOOL, GetWindowRect, HANDLE h, int32_t *r);
WAP(BOOL, GetClientRect, HANDLE h, int32_t *r);
WAP(BOOL, ClientToScreen, HANDLE h, int32_t *pt);
WAP(int32_t, GetWindowLongW, HANDLE h, int i);
WAP(HANDLE, GetForegroundWindow, void);
WAP(HANDLE, GetActiveWindow, void);
WAP(HANDLE, GetFocus, void);
WAP(HANDLE, GetCapture, void);
WAP(BOOL, IsWindow, HANDLE h);
WAP(BOOL, IsClipboardFormatAvailable, unsigned f);
WAP(HANDLE, CreateCompatibleDC, HANDLE dc);

// --- shlwapi : chaines ------------------------------------------------------------------------------
static int cmp(const wchar16 *a, const wchar16 *b, DWORD flags, int n) {
	int na = -1, nb = -1;
	if (n >= 0) { for (na = 0; na < n && a[na]; na++) {} for (nb = 0; nb < n && b[nb]; nb++) {} }
	return w_CompareStringW(0x400, flags, a, na, b, nb) - 2;
}
W(int, StrCmpW, const wchar16 *a, const wchar16 *b) { return cmp(a, b, 0, -1); }
W(int, StrCmpIW, const wchar16 *a, const wchar16 *b) { return cmp(a, b, 1, -1); }
W(int, StrCmpNW, const wchar16 *a, const wchar16 *b, int n) { return n > 0 ? cmp(a, b, 0, n) : 0; }
W(int, StrCmpNIW, const wchar16 *a, const wchar16 *b, int n) { return n > 0 ? cmp(a, b, 1, n) : 0; }
static bool same(wchar16 a, wchar16 b, bool ci) { return a == b || (ci && nls_upper(a) == nls_upper(b)); }
static wchar16 *find(const wchar16 *s, const wchar16 *v, bool ci) {
	if (!s || !v || !*v) return NULL;
	for (; *s; s++) {
		size_t i = 0;
		while (v[i] && s[i] && same(s[i], v[i], ci)) i++;
		if (!v[i]) return (wchar16 *)s;
	}
	return NULL;
}
W(wchar16 *, StrStrW, const wchar16 *s, const wchar16 *v) { return find(s, v, false); }
W(wchar16 *, StrStrIW, const wchar16 *s, const wchar16 *v) { return find(s, v, true); }
static wchar16 *chr(const wchar16 *s, wchar16 c, bool ci) { for (; s && *s; s++) if (same(*s, c, ci)) return (wchar16 *)s; return NULL; }
W(wchar16 *, StrChrW, const wchar16 *s, uint32_t c) { return chr(s, c, false); }
W(wchar16 *, StrChrIW, const wchar16 *s, uint32_t c) { return chr(s, c, true); }
static wchar16 *rchr(const wchar16 *s, const wchar16 *end, wchar16 c, bool ci) {
	wchar16 *r = NULL;
	for (; s && *s && (!end || s < end); s++) if (same(*s, c, ci)) r = (wchar16 *)s;
	return r;
}
W(wchar16 *, StrRChrW, const wchar16 *s, const wchar16 *end, uint32_t c) { return rchr(s, end, c, false); }
W(wchar16 *, StrRChrIW, const wchar16 *s, const wchar16 *end, uint32_t c) { return rchr(s, end, c, true); }
W(long, SHStrDupW, const wchar16 *s, wchar16 **out) {
	if (!out) return 0x80004003;
	*out = NULL;
	if (!s) return 0x80070057;
	size_t n = (wlen(s) + 1) * 2;
	if (!(*out = w_CoTaskMemAlloc(n))) return 0x8007000e;
	memcpy(*out, s, n);
	return 0;
}

// --- shlwapi : chemins --------------------------------------------------------------------------------
static bool match_one(const wchar16 *s, const wchar16 *p, const wchar16 *end) { // * et ?, sans la casse
	const wchar16 *star = NULL, *back = NULL;
	while (*s) {
		if (p < end && *p == '*') { star = ++p; back = s; }
		else if (p < end && (*p == '?' || same(*p, *s, true))) { p++; s++; }
		else if (star) { p = star; s = ++back; }
		else return false;
	}
	while (p < end && *p == '*') p++;
	return p == end;
}
static bool path_match(const wchar16 *file, const wchar16 *spec) { // « a;b;c » : l'un des motifs
	if (!file || !spec) return false;
	while (*spec) {
		while (*spec == ' ') spec++;
		const wchar16 *end = spec;
		while (*end && *end != ';') end++;
		if ((end - spec == 3 && spec[0] == '*' && spec[1] == '.' && spec[2] == '*') || match_one(file, spec, end)) return true;
		spec = *end ? end + 1 : end;
	}
	return false;
}
W(BOOL, PathMatchSpecW, const wchar16 *file, const wchar16 *spec) { return path_match(file, spec); }
W(BOOL, PathMatchSpecA, const char *file, const char *spec) {
	if (!file || !spec) return 0;
	wchar16 *f = u16dup(file), *s = u16dup(spec);
	BOOL r = path_match(f, s);
	free(f); free(s);
	return r;
}
W(long, PathMatchSpecExW, const wchar16 *file, const wchar16 *spec, DWORD flags) { return path_match(file, spec) ? 0 : 1; }
W(BOOL, PathIsUNCW, const wchar16 *p) { return p && p[0] == '\\' && p[1] == '\\'; }
W(void, PathRemoveExtensionW, wchar16 *p) {
	wchar16 *dot = NULL;
	for (; p && *p; p++) { if (*p == '.') dot = p; else if (*p == '\\' || *p == ' ') dot = NULL; }
	if (dot) *dot = 0;
}
W(wchar16 *, PathRemoveBackslashW, wchar16 *p) {
	if (!p) return NULL;
	size_t n = wlen(p);
	if (!n) return p;
	wchar16 *last = p + n - 1;
	bool root = (n == 3 && p[1] == ':') || n == 1; // « C:\ » et « \ » gardent le leur
	if (*last == '\\' && !root) *last = 0;
	return last;
}
static size_t strspn16(const wchar16 *s) { size_t n = 0; while (s[n] == '.') n++; return n; }
// La partie qu'on ne remonte pas : « C:\ », « \ », « \\serveur\partage ».
static size_t racine(const wchar16 *p) {
	if (p[0] && p[1] == ':') return p[2] == '\\' ? 3 : 2;
	if (p[0] != '\\') return 0;
	if (p[1] != '\\') return 1;
	size_t k = 2;
	while (p[k] && p[k] != '\\') k++;
	if (p[k]) for (k++; p[k] && p[k] != '\\'; k++) {}
	return k;
}
// « . » et « .. » retires, comme PathCanonicalize : la racine (« C:\ », « \\srv », « \ ») ne se remonte pas.
static void canonical(const wchar16 *in, wchar16 *out) {
	size_t o = 0, root = in[0] == '\\' && in[1] == '\\' ? 2 : racine(in); // le partage d'un UNC se remonte
	for (size_t i = 0; i < root; i++) out[o++] = *in++;
	while (*in && o < 259) {
		size_t n = 0;
		while (in[n] && in[n] != '\\') n++;
		bool sep = in[n] == '\\';
		if (n == 1 && in[0] == '.') {
			if (!sep && o > root && out[o - 1] == '\\') o--;
		} else if (n == 2 && in[0] == '.' && in[1] == '.') {
			size_t avant = o;
			if (o > root && out[o - 1] == '\\') o--;
			while (o > root && out[o - 1] != '\\') o--;
			if (!sep && o > root && out[o - 1] == '\\') o--;
			if (sep && !root && !o && avant) out[o++] = '\\'; // « a\..\b » devient « \b »
		} else if (n > 2 && !sep && strspn16(in) >= n) { // « ... » en fin de chemin : retire
		} else {
			for (size_t i = 0; i < n + sep && o < 259; i++) out[o++] = in[i];
		}
		in += n + sep;
	}
	if (!o) out[o++] = '\\';
	if (o == 2 && out[1] == ':') out[o++] = '\\';
	out[o] = 0;
}
W(BOOL, PathCanonicalizeW, wchar16 *out, const wchar16 *in) {
	if (!out || !in) { SETERR(87); return 0; }
	wchar16 r[261];
	canonical(in, r);
	memcpy(out, r, (wlen(r) + 1) * 2);
	return 1;
}
W(long, PathCchRemoveFileSpec, wchar16 *p, size_t cch) {
	if (!p || !cch || cch > 32768) return 0x80070057;
	size_t n = 0;
	while (n < cch && p[n]) n++;
	if (n == cch) return 0x80070057;
	size_t root = racine(p);
	size_t k = n;
	while (k > root && p[k - 1] != '\\') k--;
	while (k > root && p[k - 1] == '\\') k--;
	if (k == n) return 1; // S_FALSE
	p[k] = 0;
	return 0;
}
W(int, SHCreateDirectoryExW, HANDLE hwnd, const wchar16 *path, void *sa) { // shell32 : tous les dossiers du chemin
	if (!path || !*path) return 161; // ERROR_BAD_PATHNAME
	if (!(path[1] == ':' || (path[0] == '\\' && path[1] == '\\'))) return 161; // chemin complet exige
	wchar16 full[1040];
	if (!w_GetFullPathNameW(path, 1040, full, NULL)) return 161;
	DWORD a = w_GetFileAttributesW(full);
	if (a != ~0u) return a & 0x10 ? 183 : 80;
	for (wchar16 *p = full + 3; ; p++) {
		wchar16 c = *p;
		if (c && c != '\\') continue;
		*p = 0;
		if (w_GetFileAttributesW(full) == ~0u && !w_CreateDirectoryW(full, sa)) return teb()->last_error;
		*p = c;
		if (!c) return 0;
	}
}
W(int, SHCreateDirectory, HANDLE h, const wchar16 *path) { return w_SHCreateDirectoryExW(h, path, NULL); }
EXPORT("shell32#165", w_SHCreateDirectory)

// --- chaines WinRT (combase) : les seules choses de WinRT offertes ; aucune classe n'existe --------------
typedef struct { uint32_t flags, len; const wchar16 *p; _Atomic int refs; } Hs; // tient dans un HSTRING_HEADER
static Hs *hs_new(const wchar16 *a, uint32_t na, const wchar16 *b, uint32_t nb) {
	Hs *s = malloc(sizeof *s + ((size_t)na + nb + 1) * 2);
	if (!s) return NULL;
	wchar16 *d = (wchar16 *)(s + 1);
	memcpy(d, a, na * 2); memcpy(d + na, b, nb * 2);
	d[na + nb] = 0;
	*s = (Hs){0, na + nb, d, 1};
	return s;
}
W(long, WindowsCreateString, const wchar16 *s, uint32_t n, Hs **out) {
	if (!out) return 0x80070057;
	*out = NULL;
	if (!n) return 0;
	if (!s) return 0x80004003;
	return (*out = hs_new(s, n, s, 0)) ? 0 : 0x8007000e;
}
W(long, WindowsCreateStringReference, const wchar16 *s, uint32_t n, Hs *header, Hs **out) {
	if (!out || !header) return 0x80070057;
	*out = NULL;
	if (!s) return n ? 0x80004003 : 0;
	if (s[n]) return 0x80000017; // E_STRING_NOT_NULL_TERMINATED
	if (!n) return 0;
	*header = (Hs){1, n, s, 0};
	*out = header;
	return 0;
}
W(long, WindowsDeleteString, Hs *s) { if (s && !(s->flags & 1) && atomic_fetch_sub(&s->refs, 1) == 1) free(s); return 0; }
W(long, WindowsDuplicateString, Hs *s, Hs **out) {
	if (!out) return 0x80070057;
	if (!s || !(s->flags & 1)) { if (s) atomic_fetch_add(&s->refs, 1); *out = s; return 0; }
	return (*out = hs_new(s->p, s->len, s->p, 0)) ? 0 : 0x8007000e; // une reference est recopiee
}
W(const wchar16 *, WindowsGetStringRawBuffer, Hs *s, uint32_t *n) {
	if (n) *n = s ? s->len : 0;
	return s ? s->p : u"";
}
W(uint32_t, WindowsGetStringLen, Hs *s) { return s ? s->len : 0; }
W(BOOL, WindowsIsStringEmpty, Hs *s) { return !s; }
W(long, WindowsConcatString, Hs *a, Hs *b, Hs **out) {
	if (!out) return 0x80070057;
	*out = NULL;
	if (!a && !b) return 0;
	return (*out = hs_new(a ? a->p : u"", a ? a->len : 0, b ? b->p : u"", b ? b->len : 0)) ? 0 : 0x8007000e;
}
W(long, WindowsCompareStringOrdinal, Hs *a, Hs *b, int *r) {
	if (!r) return 0x80070057;
	uint32_t na = a ? a->len : 0, nb = b ? b->len : 0, i = 0;
	while (i < na && i < nb && a->p[i] == b->p[i]) i++;
	*r = i < na && i < nb ? (a->p[i] < b->p[i] ? -1 : 1) : na < nb ? -1 : na > nb;
	return 0;
}
W(long, RoInitialize, int type) { return type == 0 || type == 1 ? w_CoInitializeEx(NULL, type ? 0 : 2) : 0x80070057; }
W(void, RoUninitialize, void) { w_CoUninitialize(); }
W(long, RoGetActivationFactory, Hs *cls, const void *iid, void **out) { if (out) *out = NULL; return 0x80040154; } // REGDB_E_CLASSNOTREG
W(long, RoActivateInstance, Hs *cls, void **out) { if (out) *out = NULL; return 0x80040154; }
W(BOOL, RoOriginateError, long hr, Hs *msg) { return 0; }
W(BOOL, RoOriginateErrorW, long hr, uint32_t n, const wchar16 *msg) { return 0; }
W(BOOL, RoTransformError, long old, long hr, Hs *msg) { return 0; }
W(long, GetRestrictedErrorInfo, void **out) { if (out) *out = NULL; return 1; } // S_FALSE : rien de garde
W(long, SetRestrictedErrorInfo, void *info) { return 0; }

// --- traces ETW classiques : personne n'ecoute ------------------------------------------------------------
static DWORD trace_register(uint64_t *handle) { static _Atomic uint32_t n; if (!handle) return 87; *handle = 0x100 + ++n; return 0; }
W(DWORD, RegisterTraceGuidsW, void *request, void *ctx, const void *guid, DWORD n, void *regs, const wchar16 *mof, const wchar16 *res, uint64_t *h) { return trace_register(h); }
W(DWORD, RegisterTraceGuidsA, void *request, void *ctx, const void *guid, DWORD n, void *regs, const char *mof, const char *res, uint64_t *h) { return trace_register(h); }
W(DWORD, UnregisterTraceGuids, win_u64 h) { return h > 0x100 ? 0 : 87; }
W(uint64_t, GetTraceLoggerHandle, void *buffer) { SETERR(87); return ~0ull; }
W(uint8_t, GetTraceEnableLevel, win_u64 h) { SETERR(87); return 0; }
W(uint32_t, GetTraceEnableFlags, win_u64 h) { SETERR(87); return 0; }
CDECL_W(uint32_t, TraceMessage, win_u64 h, DWORD flags, const void *guid, int number, ...) { return 6; } // ERROR_INVALID_HANDLE

// --- impression : aucune imprimante installee ------------------------------------------------------------
static BOOL fail(DWORD e) { SETERR(e); return 0; }
W(BOOL, OpenPrinterW, const wchar16 *name, HANDLE *h, void *def) { if (h) *h = NULL; return fail(1801); } // ERROR_INVALID_PRINTER_NAME
W(BOOL, OpenPrinterA, const char *name, HANDLE *h, void *def) { if (h) *h = NULL; return fail(1801); }
W(BOOL, ClosePrinter, HANDLE h) { return fail(6); }
W(BOOL, GetPrinterW, HANDLE h, DWORD level, void *b, DWORD n, DWORD *need) { return fail(6); }
static BOOL no_printers(DWORD *need, DWORD *got) { if (!need || !got) return fail(87); *need = *got = 0; return 1; }
W(BOOL, EnumPrintersW, DWORD flags, const wchar16 *name, DWORD level, void *b, DWORD n, DWORD *need, DWORD *got) { return no_printers(need, got); }
W(BOOL, EnumPrintersA, DWORD flags, const char *name, DWORD level, void *b, DWORD n, DWORD *need, DWORD *got) { return no_printers(need, got); }
W(BOOL, GetDefaultPrinterW, wchar16 *b, DWORD *n) { return fail(2); }
W(BOOL, GetDefaultPrinterA, char *b, DWORD *n) { return fail(2); }
W(long, DocumentPropertiesW, HANDLE wnd, HANDLE h, wchar16 *name, void *out, void *in, DWORD mode) { SETERR(6); return -1; }
W(int, DeviceCapabilitiesW, const wchar16 *dev, const wchar16 *port, uint16_t cap, wchar16 *out, void *mode) { SETERR(1801); return -1; }
W(int, StartDocW, HANDLE dc, const void *doc) { SETERR(6); return -1; }
W(int, StartDocA, HANDLE dc, const void *doc) { SETERR(6); return -1; }
W(int, StartPage, HANDLE dc) { return -1; }
W(int, EndPage, HANDLE dc) { return -1; }
W(int, EndDoc, HANDLE dc) { return -1; }
W(int, AbortDoc, HANDLE dc) { return -1; }
static bool display(const char *drv, const char *dev) { return (drv && !strcasecmp(drv, "DISPLAY")) || (dev && !strncasecmp(dev, "\\\\.\\DISPLAY", 11)); }
W(HANDLE, CreateDCA, const char *drv, const char *dev, const char *out, const void *mode) { // l'ecran seulement
	if (display(drv, dev)) return w_CreateCompatibleDC(NULL);
	SETERR(1801);
	return NULL;
}
W(HANDLE, CreateDCW, const wchar16 *drv, const wchar16 *dev, const wchar16 *out, const void *mode) {
	char *a = drv ? u8dup(drv) : NULL, *b = dev ? u8dup(dev) : NULL;
	HANDLE r = w_CreateDCA(a, b, NULL, mode);
	free(a); free(b);
	return r;
}

// --- ecran, fenetres, saisie -------------------------------------------------------------------------------
static void devmode(uint8_t *d, size_t total) { // DEVMODEW : le mode courant, le seul
	uint16_t size;
	memcpy(&size, d + 68, 2);
	if (size < 188 || size > total) size = total;
	memset(d, 0, size);
	u8_to_u16("\\\\.\\DISPLAY1", -1, (wchar16 *)d, 32);
	uint16_t v = 0x401;
	memcpy(d + 64, &v, 2); memcpy(d + 66, &v, 2); memcpy(d + 68, &size, 2);
	uint32_t f = 0x007c0020; // position, couleurs, largeur, hauteur, drapeaux, frequence
	memcpy(d + 72, &f, 4);
	uint32_t m[5] = {32, w_GetSystemMetrics(0), w_GetSystemMetrics(1), 0, 60};
	memcpy(d + 168, m, sizeof m);
}
W(BOOL, EnumDisplaySettingsExW, const wchar16 *dev, DWORD mode, uint8_t *dm, DWORD flags) {
	if (!dm || (mode != ~0u && mode != ~1u && mode)) return 0;
	devmode(dm, 220);
	return 1;
}
W(BOOL, EnumDisplaySettingsW, const wchar16 *dev, DWORD mode, uint8_t *dm) { return w_EnumDisplaySettingsExW(dev, mode, dm, 0); }
typedef struct { uint32_t cb; wchar16 name[32], string[128]; uint32_t flags; wchar16 id[128], key[128]; } DisplayW;
W(BOOL, EnumDisplayDevicesW, const wchar16 *dev, DWORD i, DisplayW *d, DWORD flags) {
	if (i || !d || d->cb < 4 + 64 + 256 + 4) return 0;
	DWORD cb = d->cb;
	memset(d, 0, cb > sizeof *d ? sizeof *d : cb);
	d->cb = cb;
	u8_to_u16(dev ? "\\\\.\\DISPLAY1\\Monitor0" : "\\\\.\\DISPLAY1", -1, d->name, 32);
	u8_to_u16(dev ? "Generic PnP Monitor" : "BeretOS", -1, d->string, 128);
	d->flags = dev ? 3 : 5; // active et rattache, ou bureau principal
	return 1;
}
W(BOOL, EnumDisplayDevicesA, const char *dev, DWORD i, uint8_t *d, DWORD flags) {
	uint32_t cb = d ? *(uint32_t *)d : 0;
	if (i || cb < 4 + 32 + 128 + 4) return 0;
	memset(d, 0, cb > 424 ? 424 : cb);
	memcpy(d, &cb, 4);
	strcpy((char *)d + 4, dev ? "\\\\.\\DISPLAY1\\Monitor0" : "\\\\.\\DISPLAY1");
	strcpy((char *)d + 36, dev ? "Generic PnP Monitor" : "BeretOS");
	uint32_t f = dev ? 3 : 5;
	memcpy(d + 164, &f, 4);
	return 1;
}
// Injecter de la saisie dans le bureau n'est pas permis : refuse comme quand Windows bloque (UIPI).
W(unsigned, SendInput, unsigned n, const void *in, int size) { SETERR(5); return 0; }
W(void, keybd_event, uint8_t vk, uint8_t scan, DWORD flags, uintptr_t extra) { SETERR(5); }
W(void, mouse_event, DWORD flags, DWORD dx, DWORD dy, DWORD data, uintptr_t extra) { SETERR(5); }
typedef struct { uint32_t size, flags; HANDLE cursor; int32_t pt[2]; } CursorInfo;
W(BOOL, GetCursorInfo, CursorInfo *c) {
	if (!c || c->size != sizeof *c) return fail(87);
	c->cursor = w_GetCursor();
	c->flags = c->cursor != NULL; // CURSOR_SHOWING
	w_GetCursorPos(c->pt);
	return 1;
}
W(BOOL, SubtractRect, int32_t *out, const int32_t *a, const int32_t *b) { // b ne retire qu'une bande qui traverse a
	int32_t r[4] = {a[0], a[1], a[2], a[3]};
	bool vide = r[0] >= r[2] || r[1] >= r[3];
	if (!vide && b[0] < b[2] && b[1] < b[3]) {
		if (b[1] <= r[1] && b[3] >= r[3]) {
			if (b[0] <= r[0] && b[2] > r[0]) r[0] = b[2] < r[2] ? b[2] : r[2];
			else if (b[2] >= r[2] && b[0] < r[2]) r[2] = b[0] > r[0] ? b[0] : r[0];
		}
		if (b[0] <= r[0] && b[2] >= r[2]) {
			if (b[1] <= r[1] && b[3] > r[1]) r[1] = b[3] < r[3] ? b[3] : r[3];
			else if (b[3] >= r[3] && b[1] < r[3]) r[3] = b[1] > r[1] ? b[1] : r[1];
		}
		vide = r[0] >= r[2] || r[1] >= r[3];
	}
	if (vide) memset(r, 0, sizeof r);
	memcpy(out, r, sizeof r);
	return !vide;
}
typedef struct { uint32_t size; int32_t window[4], client[4]; uint32_t style, ex, status, bx, by; uint16_t atom, version; } WinInfo;
W(BOOL, GetWindowInfo, HANDLE h, WinInfo *i) {
	if (!i || !w_IsWindow(h)) return fail(1400);
	w_GetWindowRect(h, i->window);
	w_GetClientRect(h, i->client);
	w_ClientToScreen(h, i->client);
	w_ClientToScreen(h, i->client + 2);
	i->style = w_GetWindowLongW(h, -16);
	i->ex = w_GetWindowLongW(h, -20);
	i->status = w_GetForegroundWindow() == h;
	i->bx = i->client[0] - i->window[0];
	i->by = i->window[3] - i->client[3];
	i->atom = 0; i->version = 0x500;
	return 1;
}
typedef struct { uint32_t size, flags; HANDLE active, focus, capture, menu, move, caret; int32_t rc[4]; } GuiInfo;
W(BOOL, GetGUIThreadInfo, DWORD tid, GuiInfo *g) {
	if (!g || g->size != sizeof *g) return fail(87);
	memset((char *)g + 4, 0, sizeof *g - 4);
	g->active = w_GetActiveWindow(); g->focus = w_GetFocus(); g->capture = w_GetCapture();
	return 1;
}
W(void, NotifyWinEvent, DWORD event, HANDLE wnd, long object, long child) {} // aucun outil d'accessibilite n'ecoute
W(unsigned, EnumClipboardFormats, unsigned after) { // les formats presents, par numero croissant
	for (unsigned f = after + 1; f < 18; f++) if (w_IsClipboardFormatAvailable(f)) return f;
	for (unsigned f = after < 0xc000 ? 0xc000 : after + 1; f < 0xc100; f++) if (w_IsClipboardFormatAvailable(f)) return f;
	SETERR(0);
	return 0;
}
// Notifications de peripheriques : l'inscription est prise, aucun branchement n'est annonce.
W(HANDLE, RegisterDeviceNotificationW, HANDLE to, void *filter, DWORD flags) {
	static int token;
	if (!to || !filter) { SETERR(87); return NULL; }
	return &token;
}
ALIAS(RegisterDeviceNotificationA, w_RegisterDeviceNotificationW)
W(BOOL, UnregisterDeviceNotification, HANDLE h) { return h ? 1 : fail(6); }

// --- C ----------------------------------------------------------------------------------------------------
CDECL_W(int, _getpid, void) { return getpid(); }
CDECL_W(wchar16 *, _ultow, unsigned long v, wchar16 *out, int radix) {
	char b[34], *p = b + 33;
	*p = 0;
	unsigned n = v;
	if (radix < 2 || radix > 36) radix = 10;
	do { *--p = "0123456789abcdefghijklmnopqrstuvwxyz"[n % radix]; n /= radix; } while (n);
	int i = 0;
	while ((out[i] = p[i])) i++;
	return out;
}
CDECL_W(int, _itow_s, int v, wchar16 *out, size_t cap, int radix) {
	wchar16 b[35];
	if (!out || !cap || radix < 2 || radix > 36) return 22;
	bool neg = radix == 10 && v < 0;
	b[0] = '-';
	w__ultow(neg ? 0u - (unsigned)v : (unsigned)v, b + neg, radix);
	size_t n = wlen(b);
	if (n >= cap) { *out = 0; return 34; }
	memcpy(out, b, (n + 1) * 2);
	return 0;
}
CDECL_W(int, _wcslwr_s, wchar16 *s, size_t cap) {
	size_t n = 0;
	while (s && n < cap && s[n]) n++;
	if (!s || n == cap) { if (s && cap) *s = 0; return 22; }
	for (size_t i = 0; i < n; i++) if (s[i] >= 'A' && s[i] <= 'Z') s[i] += 32; // locale "C"
	return 0;
}
CDECL_W(int, wcsncat_s, wchar16 *d, size_t cap, const wchar16 *s, size_t count) {
	if (!d || !cap) return 22;
	size_t n = 0, k = 0;
	while (n < cap && d[n]) n++;
	if (n == cap || (!s && count)) { *d = 0; return 22; }
	while (k < count && s[k]) k++;
	if (n + k >= cap) {
		if (count != (size_t)-1) { *d = 0; return 34; }
		memcpy(d + n, s, (cap - n - 1) * 2); d[cap - 1] = 0;
		return 80; // STRUNCATE
	}
	memcpy(d + n, s, k * 2); d[n + k] = 0;
	return 0;
}
CDECL_W(int, wmemcpy_s, wchar16 *d, size_t cap, const wchar16 *s, size_t n) {
	if (!n) return 0;
	if (!d) return 22;
	if (!s || n > cap) { memset(d, 0, cap * 2); return s ? 34 : 22; }
	memcpy(d, s, n * 2);
	return 0;
}
CDECL_W(int, _snwprintf_s, wchar16 *d, size_t cap, size_t count, const wchar16 *fmt, ...) {
	MSVA(fmt);
	if (!d || !cap || !fmt) return -1;
	char *f = u8dup(fmt), *out = NULL;
	int r = win_format(&out, f, a, true);
	free(f);
	if (r < 0) { *d = 0; return -1; }
	int n = u8_to_u16(out, r, NULL, 0);
	wchar16 *w = malloc((n + 1) * 2);
	u8_to_u16(out, r, w, n);
	free(out);
	size_t k = n;
	int ret = n;
	if (count != (size_t)-1 && k > count) { k = count; ret = -1; }
	if (k >= cap) { k = count == (size_t)-1 ? cap - 1 : 0; ret = -1; }
	memcpy(d, w, k * 2);
	d[k] = 0;
	free(w);
	return ret;
}
