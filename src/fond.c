// Fonctions de fond de kernel32 et voisines les plus demandees par les programmes courants (outils/manques.py) :
// memoire et processus, lieu et langue, energie, manifestes, variantes ANSI, version.dll.
#include "noyau.h"
#include <sched.h>
#include <sys/utsname.h>
#include <dirent.h>

#define WAP(ret, name, ...) WINAPI ret w_##name(__VA_ARGS__)
WAP(BOOL, GetModuleHandleExW, DWORD flags, const void *n, HANDLE *h);
WAP(unsigned, GetTempFileNameW, const wchar16 *dir, const wchar16 *pre, unsigned u, wchar16 *out);
WAP(DWORD, ExpandEnvironmentStringsW, const wchar16 *in, wchar16 *out, DWORD n);
WAP(HANDLE, FindFirstFileA, const char *pat, void *d);
WAP(BOOL, VirtualProtect, void *p, size_t n, DWORD prot, DWORD *old);
WAP(BOOL, VirtualFree, void *p, size_t n, DWORD type);
WAP(HANDLE, CreateThread, void *sa, size_t stack, void *fn, void *arg, DWORD flags, DWORD *tid);
WAP(DWORD, GetProcessId, HANDLE h);
WAP(DWORD, GetThreadId, HANDLE h);
WAP(HANDLE, GetProcessHeap, void);
WAP(DWORD, GetLongPathNameW, const wchar16 *in, wchar16 *out, DWORD n);
WAP(DWORD, SearchPathW, const wchar16 *path, const wchar16 *name, const wchar16 *ext, DWORD n, wchar16 *out, wchar16 **part);
WAP(BOOL, GetComputerNameExW, int type, wchar16 *b, DWORD *n);
WAP(BOOL, SetWaitableTimer, HANDLE h, const int64_t *due, long period, void *fn, void *arg, BOOL resume);
WAP(HANDLE, CreateEventW, void *sa, BOOL manual, BOOL state, const wchar16 *name);
WAP(BOOL, PeekConsoleInputW, HANDLE h, void *r, DWORD n, DWORD *got);
WAP(BOOL, ReadConsoleInputW, HANDLE h, uint8_t *r, DWORD n, DWORD *got);
WAP(DWORD, GetUserDefaultLCID, void);
WAP(DWORD, GetFileVersionInfoSizeW, const wchar16 *file, DWORD *handle);
WAP(BOOL, GetFileVersionInfoW, const wchar16 *file, DWORD handle, DWORD len, void *data);
WAP(BOOL, VerQueryValueW, const uint8_t *data, const wchar16 *path, void **out, unsigned *len);

static wchar16 *wide(const char *s) { return s ? u16dup(s) : NULL; }
// Texte UTF-16 vers un tampon ANSI : longueur sans zero, ou la place qu'il faut (zero compris) si elle manque.
static DWORD narrow_out(const wchar16 *w, char *out, DWORD n) {
	int need = u16_to_u8(w, -1, NULL, 0);
	if (!out || (DWORD)need >= n) return need + 1;
	u16_to_u8(w, -1, out, n);
	return need;
}

// --- modules, fichiers, environnement : variantes ANSI -------------------------------------------------
W(BOOL, GetModuleHandleExA, DWORD flags, const char *n, HANDLE *h) {
	if (flags & 4) return w_GetModuleHandleExW(flags, n, h);
	wchar16 *w = wide(n);
	BOOL r = w_GetModuleHandleExW(flags, w, h);
	free(w);
	return r;
}
W(unsigned, GetTempFileNameA, const char *dir, const char *pre, unsigned u, char *out) {
	wchar16 *d = wide(dir), *p = wide(pre), w[264];
	unsigned r = d && p && out ? w_GetTempFileNameW(d, p, u, w) : 0;
	if (r) u16_to_u8(w, -1, out, 260);
	else if (!d || !p || !out) SETERR(87);
	free(d); free(p);
	return r;
}
W(DWORD, ExpandEnvironmentStringsA, const char *in, char *out, DWORD n) {
	if (!in) { SETERR(87); return 0; }
	wchar16 *w = wide(in);
	DWORD need = w_ExpandEnvironmentStringsW(w, NULL, 0);
	wchar16 *r = calloc(need + 1, 2);
	w_ExpandEnvironmentStringsW(w, r, need);
	DWORD k = u16_to_u8(r, -1, NULL, 0) + 1;
	if (out && k <= n) u16_to_u8(r, -1, out, n);
	free(w); free(r);
	return out && k > n ? k + 1 : k; // Windows compte un de plus quand la place manque
}
W(HANDLE, FindFirstFileExA, const char *pat, int level, void *data, int op, void *filter, DWORD flags) { return w_FindFirstFileA(pat, data); }
W(DWORD, GetShortPathNameA, const char *in, char *out, DWORD n) { // pas de noms courts : le chemin lui-meme, s'il existe
	wchar16 *w = wide(in), r[1040];
	DWORD k = w ? w_GetLongPathNameW(w, r, 1040) : (SETERR(87), 0);
	free(w);
	return k ? narrow_out(r, out, n) : 0;
}
W(DWORD, SearchPathA, const char *path, const char *name, const char *ext, DWORD n, char *out, char **part) {
	wchar16 *p = wide(path), *f = wide(name), *e = wide(ext), r[1040];
	DWORD k = w_SearchPathW(p, f, e, 1040, r, NULL);
	free(p); free(f); free(e);
	if (!k) return 0;
	DWORD got = narrow_out(r, out, n);
	if (got < n && part && out) { char *s = strrchr(out, '\\'); *part = s ? s + 1 : out; }
	return got;
}
W(BOOL, GetComputerNameExA, int type, char *b, DWORD *n) {
	wchar16 w[260];
	DWORD k = 260;
	if (!n || !w_GetComputerNameExW(type, w, &k)) return 0;
	DWORD need = u16_to_u8(w, -1, NULL, 0) + 1;
	if (!b || need > *n) { *n = need; SETERR(234); return 0; }
	u16_to_u8(w, -1, b, *n);
	*n = need - 1;
	return 1;
}
W(BOOL, CreateEnvironmentBlock, wchar16 **out, HANDLE token, BOOL inherit) { // userenv
	if (!out) { SETERR(87); return 0; }
	size_t n = 1;
	for (int i = 0; i < nenv; i++) n += u8_to_u16(envv[i], -1, NULL, 0) + 1;
	wchar16 *b = calloc(n + 1, 2), *p = b;
	for (int i = 0; i < nenv; i++) p += u8_to_u16(envv[i], -1, p, b + n - p) + 1;
	*out = b;
	return 1;
}
W(BOOL, DestroyEnvironmentBlock, void *b) { free(b); return 1; }

// --- processus et fils : « Ex » sur soi-meme seulement, le reste est refuse comme sans les droits -------
static bool self(HANDLE h) { return h == (HANDLE)-1 || w_GetProcessId(h) == (DWORD)getpid(); }
static BOOL deny(void) { SETERR(5); return 0; } // ERROR_ACCESS_DENIED
W(HANDLE, CreateRemoteThread, HANDLE p, void *sa, size_t stack, void *fn, void *arg, DWORD flags, DWORD *tid) {
	if (!self(p)) { deny(); return NULL; }
	return w_CreateThread(sa, stack, fn, arg, flags, tid);
}
W(BOOL, VirtualProtectEx, HANDLE p, void *a, size_t n, DWORD prot, DWORD *old) { return self(p) ? w_VirtualProtect(a, n, prot, old) : deny(); }
W(BOOL, VirtualFreeEx, HANDLE p, void *a, size_t n, DWORD type) { return self(p) ? w_VirtualFree(a, n, type) : deny(); }
W(DWORD, GetProcessIdOfThread, HANDLE t) { return w_GetThreadId(t) ? (DWORD)getpid() : 0; } // les fils des autres ne s'ouvrent pas
W(BOOL, GetProcessWorkingSetSize, HANDLE p, size_t *min, size_t *max) {
	if (!min || !max) { SETERR(87); return 0; }
	*min = 200 * 1024; *max = 1380 * 1024; // les valeurs par defaut de Windows
	return 1;
}
W(BOOL, GetThreadPriorityBoost, HANDLE t, BOOL *off) { *off = 0; return 1; }
W(BOOL, SetProcessInformation, HANDLE p, int cls, void *info, DWORD n) { if (!info) { SETERR(87); return 0; } return 1; } // des conseils au systeme
W(BOOL, SetThreadInformation, HANDLE t, int cls, void *info, DWORD n) { if (!info) { SETERR(87); return 0; } return 1; }
static uintptr_t cpu_mask(void) {
	cpu_set_t s;
	uintptr_t m = 0;
	if (!sched_getaffinity(0, sizeof s, &s)) for (unsigned i = 0; i < 8 * sizeof m; i++) if (CPU_ISSET(i, &s)) m |= (uintptr_t)1 << i;
	return m ? m : 1;
}
typedef struct { uintptr_t mask; uint16_t group, r[3]; } GroupAff;
W(BOOL, GetThreadGroupAffinity, HANDLE t, GroupAff *a) { if (!a) { SETERR(87); return 0; } *a = (GroupAff){cpu_mask()}; return 1; }
W(BOOL, SetThreadGroupAffinity, HANDLE t, const GroupAff *a, GroupAff *old) {
	if (!a || a->group || !(a->mask & cpu_mask())) { SETERR(87); return 0; }
	if (old) *old = (GroupAff){cpu_mask()};
	return 1;
}
W(DWORD, SetHandleCount, DWORD n) { return n; }
W(DWORD, GetProcessHeaps, DWORD n, HANDLE *h) { if (n && h) *h = w_GetProcessHeap(); return 1; }
W(BOOL, HeapQueryInformation, HANDLE h, int cls, void *info, size_t n, size_t *ret) {
	if (cls) { SETERR(87); return 0; } // HeapCompatibilityInformation : tas « LFH »
	if (ret) *ret = 4;
	if (!info || n < 4) { SETERR(122); return 0; }
	*(uint32_t *)info = 2;
	return 1;
}
W(void *, GlobalHandle, const void *p) { return (void *)p; } // GlobalAlloc rend le bloc lui-meme
W(unsigned, GlobalFlags, HANDLE h) { return 0; }
W(DWORD, DiscardVirtualMemory, void *p, size_t n) {
	if ((uintptr_t)p & 4095 || n & 4095 || !n) return 87;
	return madvise(p, n, MADV_DONTNEED) ? 487 : 0;
}
W(HANDLE, CreateMemoryResourceNotification, int type) { // 0 : memoire basse, jamais signalee ; 1 : memoire suffisante
	if (type != 0 && type != 1) { SETERR(87); return NULL; }
	return w_CreateEventW(NULL, 1, type, NULL);
}
W(BOOL, QueryMemoryResourceNotification, HANDLE h, BOOL *state) {
	extern WAP(DWORD, WaitForSingleObject, HANDLE h, DWORD ms);
	DWORD r = w_WaitForSingleObject(h, 0);
	if (r == 0xffffffff || !state) { SETERR(87); return 0; }
	*state = r == 0;
	return 1;
}
W(BOOL, SetWaitableTimerEx, HANDLE h, const int64_t *due, long period, void *fn, void *arg, void *context, DWORD tolerable) { return w_SetWaitableTimer(h, due, period, fn, arg, 0); }
W(void, FatalAppExitA, unsigned action, const char *text) {
	message_fatal("Erreur", text ? text : "");
	w_ExitProcess(3);
}

// --- pile d'appels ---------------------------------------------------------------------------------------
#ifdef __i386__
W(uint16_t, RtlCaptureStackBackTrace, DWORD skip, DWORD n, void **out, DWORD *hash) { // chaine des ebp, comme Windows x86
	void **fp = __builtin_frame_address(0), **bas = teb()->stack_limit, **haut = teb()->stack_base;
	uint16_t got = 0;
	uint32_t h = 0;
	for (DWORD i = 0; got < n && i < skip + n && fp >= bas && fp + 2 <= haut; i++) {
		void *pc = fp[1];
		if (!pc) break;
		if (i >= skip) { out[got++] = pc; h += (uint32_t)(uintptr_t)pc; }
		void **next = fp[0];
		if (next <= fp) break;
		fp = next;
	}
	if (hash) *hash = h;
	return got;
}
#else
typedef struct { uint8_t b[1232]; } __attribute__((aligned(16))) Ctx;
WAP(void *, RtlLookupFunctionEntry, uint64_t pc, uint64_t *base, void *history);
WAP(void *, RtlVirtualUnwind, uint32_t type, uint64_t base, uint64_t pc, void *fn, void *ctx, void **data, uint64_t *frame, void *nv);
WAP(void, RtlCaptureContext, void *c);
#define REG(c, off) (*(uint64_t *)((c).b + (off)))
W(uint16_t, RtlCaptureStackBackTrace, DWORD skip, DWORD n, void **out, DWORD *hash) {
	Ctx c;
	w_RtlCaptureContext(&c);
	// on repart de l'appelant : son compteur, sa pile et son rbp (le notre est garde en tete de notre cadre)
	uint64_t *fp = __builtin_frame_address(0);
	REG(c, 0xf8) = (uint64_t)__builtin_return_address(0); // Rip
	REG(c, 0x98) = (uint64_t)(fp + 2);                    // Rsp
	REG(c, 0xa0) = fp[0];                                 // Rbp
	uint16_t got = 0;
	uint32_t h = 0;
	for (DWORD i = 0; got < n && i < skip + n && i < 256; i++) {
		uint64_t pc = REG(c, 0xf8), base = 0, frame = 0, sp = REG(c, 0x98);
		if (!pc || !module_at((void *)pc)) break;
		if (i >= skip) { out[got++] = (void *)pc; h += (uint32_t)pc; }
		void *fn = w_RtlLookupFunctionEntry(pc, &base, NULL), *data = NULL;
		if (fn) w_RtlVirtualUnwind(0, base, pc, fn, &c, &data, &frame, NULL);
		else { REG(c, 0xf8) = *(uint64_t *)sp; REG(c, 0x98) = sp + 8; } // feuille : l'adresse de retour est au sommet
		if (REG(c, 0x98) <= sp || REG(c, 0x98) > (uint64_t)teb()->stack_base) break;
	}
	if (hash) *hash = h;
	return got;
}
#endif

// --- energie, heure, paquets -------------------------------------------------------------------------------
static int sys_num(const char *dir, const char *name, char *txt, size_t n) {
	char p[512];
	snprintf(p, sizeof p, "/sys/class/power_supply/%s/%s", dir, name);
	int fd = open(p, O_RDONLY | O_CLOEXEC);
	if (fd < 0) return -1;
	char b[64] = "";
	ssize_t r = read(fd, b, sizeof b - 1);
	close(fd);
	if (r <= 0) return -1;
	b[strcspn(b, "\n")] = 0;
	if (txt) snprintf(txt, n, "%s", b);
	return atoi(b);
}
typedef struct { uint8_t ac, flag, percent, saver; uint32_t life, full; } Power;
W(BOOL, GetSystemPowerStatus, Power *s) {
	if (!s) { SETERR(87); return 0; }
	*s = (Power){255, 128, 255, 0, ~0u, ~0u}; // pas de batterie
	int ac = -1;
	DIR *d = opendir("/sys/class/power_supply");
	for (struct dirent *e; d && (e = readdir(d));) {
		char type[32] = "", etat[32] = "", portee[32] = "";
		if (e->d_name[0] == '.') continue;
		sys_num(e->d_name, "type", type, sizeof type);
		if (!strcmp(type, "Mains")) { int v = sys_num(e->d_name, "online", NULL, 0); if (v >= 0) ac = ac > 0 ? ac : v; }
		sys_num(e->d_name, "scope", portee, sizeof portee);
		if (strcmp(type, "Battery") || !strcmp(portee, "Device")) continue; // pas les batteries de souris
		int pc = sys_num(e->d_name, "capacity", NULL, 0);
		sys_num(e->d_name, "status", etat, sizeof etat);
		if (pc < 0 || pc > 100) pc = 255;
		s->percent = pc;
		s->flag = (!strcmp(etat, "Charging") ? 8 : 0) | (pc == 255 ? 0 : pc > 66 ? 1 : pc < 5 ? 4 : pc < 33 ? 2 : 0);
		if (ac < 0 && *etat) ac = strcmp(etat, "Discharging") != 0;
	}
	if (d) closedir(d);
	s->ac = ac < 0 ? (s->flag == 128 ? 1 : 255) : ac;
	return 1;
}
static BOOL pas_le_droit(void) { SETERR(1314); return 0; } // ERROR_PRIVILEGE_NOT_HELD : sans elevation, comme Windows
W(BOOL, SetLocalTime, const void *t) { return pas_le_droit(); }
W(BOOL, SetSystemTime, const void *t) { return pas_le_droit(); }
W(long, GetCurrentPackageFullName, uint32_t *n, wchar16 *name) { return 15700; } // APPMODEL_ERROR_NO_PACKAGE
W(long, GetCurrentPackageId, uint32_t *n, void *buf) { return 15700; }
W(long, GetPackageFamilyName, HANDLE p, uint32_t *n, wchar16 *name) { return 15700; }

// --- manifestes (contextes d'activation) : acceptes, sans effet (une seule version de chaque DLL ici) -------
typedef struct { uint32_t size, flags; const wchar16 *source; uint16_t arch, lang; const wchar16 *dir, *resource, *app; HANDLE module; } ActDesc;
static int actctx; // une seule poignee factice
W(HANDLE, CreateActCtxW, const ActDesc *d) {
	if (!d || d->size < 8 + sizeof(void *) * 2) { SETERR(87); return (HANDLE)-1; }
	if (d->source && *d->source && !(d->flags & 0x80)) { // un fichier qui n'existe pas echoue comme sous Windows
		char p[4096];
		w2lin(d->source, p, sizeof p);
		if (access(p, R_OK)) { char *s = strrchr(p, '/'); if (s) *s = 0; SETERR(s && access(p, F_OK) ? 3 : 2); return (HANDLE)-1; }
	}
	return &actctx;
}
W(HANDLE, CreateActCtxA, const void *d) { return &actctx; }
W(BOOL, ActivateActCtx, HANDLE h, uintptr_t *cookie) { static uintptr_t n; if (h == (HANDLE)-1 || !cookie) { SETERR(87); return 0; } *cookie = ++n; return 1; }
W(BOOL, DeactivateActCtx, DWORD flags, uintptr_t cookie) { return 1; }
W(BOOL, GetCurrentActCtx, HANDLE *h) { if (!h) { SETERR(87); return 0; } *h = NULL; return 1; }
W(void, AddRefActCtx, HANDLE h) {}
W(void, ReleaseActCtx, HANDLE h) {}
W(BOOL, FindActCtxSectionStringW, DWORD flags, const void *guid, DWORD section, const wchar16 *name, void *out) { SETERR(14000); return 0; } // ERROR_SXS_SECTION_NOT_FOUND
W(BOOL, QueryActCtxW, DWORD flags, HANDLE h, void *sub, DWORD cls, void *b, size_t n, size_t *need) { SETERR(50); return 0; }

// --- lieu et langue ------------------------------------------------------------------------------------------
typedef struct { uint16_t lcid; uint8_t geo; const char *nom, *iso2, *iso3, *pays, *lat, *lon; uint16_t num; } Lieu;
static const Lieu lieux[] = {
	{0x40c, 84, "fr-FR", "FR", "FRA", "France", "46.3436", "2.566", 250},
	{0x409, 244, "en-US", "US", "USA", "United States", "39.45", "-98.908", 840},
	{0x809, 242, "en-GB", "GB", "GBR", "United Kingdom", "52.2", "-1.69", 826},
	{0x407, 94, "de-DE", "DE", "DEU", "Germany", "51.1", "10.4", 276},
	{0xc0a, 217, "es-ES", "ES", "ESP", "Spain", "39.9", "-3.1", 724},
	{0x410, 118, "it-IT", "IT", "ITA", "Italy", "42.8", "12.58", 380},
	{0x416, 32, "pt-BR", "BR", "BRA", "Brazil", "-10.8", "-53.1", 76},
	{0x413, 176, "nl-NL", "NL", "NLD", "Netherlands", "52.1", "5.3", 528},
	{0x415, 191, "pl-PL", "PL", "POL", "Poland", "52.1", "19.4", 616},
	{0x411, 122, "ja-JP", "JP", "JPN", "Japan", "36.3", "138.4", 392},
	{0x804, 45, "zh-CN", "CN", "CHN", "China", "36.5", "103.6", 156},
	{0x419, 203, "ru-RU", "RU", "RUS", "Russia", "61.5", "99", 643},
};
#define NLIEUX (sizeof lieux / sizeof *lieux)
static const Lieu *lieu_courant(void) {
	DWORD l = w_GetUserDefaultLCID();
	for (size_t i = 0; i < NLIEUX; i++) if (lieux[i].lcid == l) return &lieux[i];
	return &lieux[1];
}
W(long, GetUserGeoID, int cls) { return cls == 16 ? lieu_courant()->geo : -1; } // GEOCLASS_NATION
static int geo_field(long geo, DWORD type, char *out, size_t cap) {
	const Lieu *l = NULL;
	for (size_t i = 0; i < NLIEUX; i++) if (lieux[i].geo == geo) l = &lieux[i];
	if (!l) return 0;
	switch (type) {
	case 1: return snprintf(out, cap, "%d", l->geo);
	case 2: return snprintf(out, cap, "%s", l->lat);
	case 3: return snprintf(out, cap, "%s", l->lon);
	case 4: return snprintf(out, cap, "%s", l->iso2);
	case 5: return snprintf(out, cap, "%s", l->iso3);
	case 8: case 9: return snprintf(out, cap, "%s", l->pays);
	case 12: return snprintf(out, cap, "%d", l->num);
	}
	return -1;
}
W(int, GetGeoInfoW, long geo, DWORD type, wchar16 *out, int cap, uint16_t lang) {
	char b[64];
	int n = geo_field(geo, type, b, sizeof b);
	if (n <= 0) { SETERR(n ? 1004 : 87); return 0; }
	if (!cap) return n + 1;
	if (n >= cap) { SETERR(122); return 0; }
	u8_to_u16(b, -1, out, cap);
	return n + 1;
}
W(int, GetGeoInfoA, long geo, DWORD type, char *out, int cap, uint16_t lang) {
	char b[64];
	int n = geo_field(geo, type, b, sizeof b);
	if (n <= 0) { SETERR(n ? 1004 : 87); return 0; }
	if (!cap) return n + 1;
	if (n >= cap) { SETERR(122); return 0; }
	memcpy(out, b, n + 1);
	return n + 1;
}
W(int, GetUserDefaultGeoName, wchar16 *out, int cap) {
	const char *s = lieu_courant()->iso2;
	if (!cap) return 3;
	if (cap < 3) { SETERR(122); return 0; }
	u8_to_u16(s, -1, out, cap);
	return 3;
}
W(int, ResolveLocaleName, const wchar16 *name, wchar16 *out, int cap) {
	char b[64] = "";
	const char *r = NULL;
	if (name) u16_to_u8(name, -1, b, sizeof b - 1);
	if (!name) r = lieu_courant()->nom;
	for (size_t i = 0; i < NLIEUX && !r; i++) if (!strcasecmp(b, lieux[i].nom)) r = lieux[i].nom;
	static const char *const neutre[][2] = {{"fr", "fr-FR"}, {"en", "en-US"}, {"de", "de-DE"}, {"es", "es-ES"}, {"it", "it-IT"}, {"pt", "pt-BR"}, {"nl", "nl-NL"}, {"pl", "pl-PL"}, {"ja", "ja-JP"}, {"zh", "zh-CN"}, {"ru", "ru-RU"}};
	for (size_t i = 0; i < 11 && !r; i++) if (!strncasecmp(b, neutre[i][0], 2) && (!b[2] || b[2] == '-')) r = neutre[i][1];
	if (!r) r = ""; // inconnue (et l'invariante)
	int n = strlen(r) + 1;
	if (!cap) return n;
	if (n > cap) { SETERR(122); return 0; }
	u8_to_u16(r, -1, out, cap);
	return n;
}
W(uint32_t, ConvertDefaultLocale, uint32_t l) { return l == 0 || l == 0x400 || l == 0x800 ? w_GetUserDefaultLCID() : l == 0x7f ? 0x7f : l; }
W(BOOL, EnumSystemLocalesEx, void *fn, DWORD flags, intptr_t param, void *reserved) {
	if (!fn || reserved) { SETERR(87); return 0; }
	for (size_t i = 0; i < NLIEUX; i++) {
		wchar16 w[16];
		u8_to_u16(lieux[i].nom, -1, w, 16);
		if (!((BOOL (WINAPI *)(wchar16 *, DWORD, intptr_t))fn)(w, 0x21, param)) break;
	}
	return 1;
}
W(BOOL, EnumSystemLocalesA, void *fn, DWORD flags) {
	if (!fn) { SETERR(87); return 0; }
	for (size_t i = 0; i < NLIEUX; i++) {
		char t[12];
		snprintf(t, sizeof t, "%08x", lieux[i].lcid);
		if (!((BOOL (WINAPI *)(char *))fn)(t)) break;
	}
	return 1;
}
W(int, FindStringOrdinal, DWORD flags, const wchar16 *s, int ns, const wchar16 *v, int nv, BOOL ci) {
	if (!s || !v || ns < -1 || nv < -1) { SETERR(87); return -1; }
	if (ns < 0) ns = wlen(s);
	if (nv < 0) nv = wlen(v);
	int from = flags & 0x00200000 ? -1 : 0; // FIND_FROMEND
	int last = -1;
	for (int i = 0; i + nv <= ns; i++) {
		if (flags & 0x00400000 && i) break;           // FIND_STARTSWITH
		if (flags & 0x00800000 && i != ns - nv) continue; // FIND_ENDSWITH
		int k = 0;
		while (k < nv && (s[i + k] == v[k] || (ci && nls_upper(s[i + k]) == nls_upper(v[k])))) k++;
		if (k == nv) { last = i; if (!from) break; }
	}
	SETERR(0);
	return last;
}

// --- console : variantes ANSI ----------------------------------------------------------------------------------
static void to_ansi(uint8_t *r, DWORD n) { // INPUT_RECORD : le caractere d'une touche, sur un octet
	for (DWORD i = 0; i < n; i++, r += 20) if (*(uint16_t *)r == 1) { uint16_t c = *(uint16_t *)(r + 14); *(uint16_t *)(r + 14) = c < 128 ? c : '?'; }
}
W(BOOL, PeekConsoleInputA, HANDLE h, uint8_t *r, DWORD n, DWORD *got) { BOOL k = w_PeekConsoleInputW(h, r, n, got); if (k) to_ansi(r, *got); return k; }
W(BOOL, ReadConsoleInputA, HANDLE h, uint8_t *r, DWORD n, DWORD *got) { BOOL k = w_ReadConsoleInputW(h, r, n, got); if (k) to_ansi(r, *got); return k; }

// --- version.dll : variantes ANSI --------------------------------------------------------------------------------
W(DWORD, GetFileVersionInfoSizeA, const char *file, DWORD *handle) { wchar16 *w = wide(file); DWORD r = w_GetFileVersionInfoSizeW(w, handle); free(w); return r; }
W(BOOL, GetFileVersionInfoA, const char *file, DWORD handle, DWORD len, void *data) { wchar16 *w = wide(file); BOOL r = w_GetFileVersionInfoW(w, handle, len, data); free(w); return r; }
W(DWORD, GetFileVersionInfoSizeExA, DWORD flags, const char *file, DWORD *handle) { return w_GetFileVersionInfoSizeA(file, handle); }
W(BOOL, GetFileVersionInfoExA, DWORD flags, const char *file, DWORD handle, DWORD len, void *data) { return w_GetFileVersionInfoA(file, handle, len, data); }
W(BOOL, VerQueryValueA, const uint8_t *data, const char *path, void **out, unsigned *len) {
	wchar16 *w = wide(path);
	void *v = NULL;
	unsigned n = 0;
	BOOL r = w_VerQueryValueW(data, w, &v, &n);
	free(w);
	if (!r) return 0;
	if (path && !strncasecmp(path + (*path == '\\'), "StringFileInfo\\", 15) && v) { // un texte : rendu en ANSI, garde pour la vie du programme
		static struct { const void *v; char *s; } *vus;
		static int nvus;
		static pthread_mutex_t m = PTHREAD_MUTEX_INITIALIZER;
		pthread_mutex_lock(&m);
		int i = 0;
		while (i < nvus && vus[i].v != v) i++;
		int k = u16_to_u8(v, n, NULL, 0);
		if (i == nvus) { vus = realloc(vus, (nvus + 1) * sizeof *vus); vus[nvus].v = v; vus[nvus++].s = calloc(k + 1, 1); }
		else vus[i].s = realloc(vus[i].s, k + 1);
		u16_to_u8(v, n, vus[i].s, k + 1);
		vus[i].s[k] = 0;
		v = vus[i].s;
		n = strnlen(v, k) + (k > 0);
		pthread_mutex_unlock(&m);
	}
	if (out) *out = v;
	if (len) *len = n;
	return 1;
}
