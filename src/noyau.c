// kernel32 / ntdll : processus, modules, memoire. Traduction directe en appels Linux, aucun serveur.
#include "noyau.h"
#include "vite.h"
#ifdef __i386__
#include <asm/ldt.h>
#endif
#include <linux/futex.h>
#include <sched.h>
#include <signal.h>
#include <sys/random.h>
#include <sys/syscall.h>
#include <sys/sysinfo.h>
#include <sys/utsname.h>
#include <sys/wait.h>
#include <time.h>

uint8_t peb[0x1000];
char exe_winpath[1024];
static char *cmdline_a;
static wchar16 *cmdline_w, *envblock_w;
static uint8_t params[0x400];

void set_errno_last(void) {
	static const struct { int e, w; } t[] = {{ENOENT, 2}, {ENOTDIR, 3}, {EACCES, 5}, {EPERM, 5}, {EROFS, 19}, {EBADF, 6}, {ENOMEM, 8}, {EEXIST, 183}, {ENOTEMPTY, 145}, {ENOSPC, 112}, {EPIPE, 109}, {EINVAL, 87}, {EBUSY, 32}, {EISDIR, 5}, {ENAMETOOLONG, 206}, {EMFILE, 4}, {EAGAIN, 997}};
	uint32_t w = 31;
	for (size_t i = 0; i < sizeof t / sizeof *t; i++) if (t[i].e == errno) w = t[i].w;
	SETERR(w);
}

// --- TEB, PEB ----------------------------------------------------------------------
#ifdef __i386__
static void load_fs(Teb *t) { // chaque fil a sa case dans la table des segments, au meme numero
	static int entry = -1;
	struct user_desc d = {.entry_number = entry, .base_addr = (uint32_t)t, .limit = 0xfffff, .seg_32bit = 1, .limit_in_pages = 1, .useable = 1};
	if (syscall(SYS_set_thread_area, &d)) { perror("passerelle : set_thread_area"); _exit(126); }
	entry = d.entry_number;
	__asm__ volatile("movw %w0, %%fs" : : "q"(entry * 8 + 3));
}
#endif
void teb_setup(void *low, void *high) {
	Teb *t = aligned_alloc(4096, sizeof *t);
	memset(t, 0, sizeof *t);
	t->self = t;
	t->stack_base = high;
	t->stack_limit = low;
	t->exception_list = (void *)-1;
	t->fiber = (void *)0x1e00; // pas une fibre
	t->pid = getpid();
	t->tid = syscall(SYS_gettid);
	t->tls = calloc(64 + 1, sizeof(void *));
	t->expansion = calloc(1024, sizeof(void *));
	t->peb = peb;
#ifdef __i386__
	load_fs(t);
#else
	if (syscall(SYS_arch_prctl, 0x1001 /* ARCH_SET_GS */, t)) { perror("passerelle : arch_prctl"); _exit(126); }
#endif
}
static void quote(char **o, const char *a) { // regles de ligne de commande de Windows
	char *p = *o;
	if (*a && !strpbrk(a, " \t\"")) { p = stpcpy(p, a); *o = p; return; }
	*p++ = '"';
	for (;;) {
		int bs = 0;
		while (*a == '\\') { a++; bs++; }
		if (!*a) { for (int i = 0; i < bs * 2; i++) *p++ = '\\'; break; }
		if (*a == '"') { for (int i = 0; i < bs * 2 + 1; i++) *p++ = '\\'; }
		else for (int i = 0; i < bs; i++) *p++ = '\\';
		*p++ = *a++;
	}
	*p++ = '"';
	*p = 0;
	*o = p;
}
extern char **environ;
// Environnement et ligne de commande donnes par le programme Windows qui nous a lances (fils.c, pass_env).
static const char *herite(void) {
	const char *v = getenv("PASSERELLE_ENVFD");
	if (!v) return NULL;
	int fd = atoi(v);
	unsetenv("PASSERELLE_ENVFD");
	off_t n = lseek(fd, 0, SEEK_END);
	char *b = calloc(1, n > 0 ? n + 2 : 2);
	const char *line = NULL;
	if (n > 0 && pread(fd, b, n, 0) == n)
		for (char *p = b; *p; p += strlen(p) + 1) {
			if (!strncmp(p, "=CMDLINE=", 9)) { line = p + 9; continue; }
			char *q = strchr(p + 1, '=');
			if (*p == '=' || !q) continue;
			char *k = strndup(p, q - p);
			env_set(k, q + 1);
			free(k);
		}
	close(fd);
	return line ? line : "";
}
void noyau_init(int argc, char **argv) {
	const char *line = herite();
	if (!line) for (char **e = environ; *e; e++) { // PATH, HOME... sont remplaces par leurs equivalents Windows
		char k[128];
		size_t n = strcspn(*e, "=");
		if (n >= sizeof k || !(*e)[n]) continue;
		memcpy(k, *e, n); k[n] = 0;
		if (strcmp(k, "PATH") && strcmp(k, "HOME") && strcmp(k, "TMP") && strcmp(k, "TEMP") && strcmp(k, "PWD") && strcmp(k, "OLDPWD")) env_set(k, *e + n + 1);
	}
	static const char *const vars[][2] = {{"SystemDrive", "C:"}, {"SystemRoot", "C:\\Windows"}, {"windir", "C:\\Windows"}, {"USERNAME", "beret"}, {"USERPROFILE", "C:\\Users\\beret"}, {"HOMEDRIVE", "C:"}, {"HOMEPATH", "\\Users\\beret"}, {"HOME", "C:\\Users\\beret"},
		{"APPDATA", "C:\\Users\\beret\\AppData\\Roaming"}, {"LOCALAPPDATA", "C:\\Users\\beret\\AppData\\Local"}, {"TEMP", "C:\\Users\\beret\\AppData\\Local\\Temp"}, {"TMP", "C:\\Users\\beret\\AppData\\Local\\Temp"}, {"ProgramFiles", "C:\\Program Files"}, {"ProgramData", "C:\\ProgramData"},
		{"ComSpec", "C:\\Windows\\System32\\cmd.exe"}, {"PATH", "C:\\Windows\\System32;C:\\Windows"}, {"OS", "Windows_NT"}, {"PROCESSOR_ARCHITECTURE", "AMD64"}, {"COMPUTERNAME", "BERETOS"}};
	for (size_t i = 0; i < sizeof vars / sizeof *vars; i++) if (!line) env_set(vars[i][0], vars[i][1]);
	env_folders(line != NULL); // dossiers.c : toujours, les dossiers dependent de la taille du programme
	char num[16];
	snprintf(num, sizeof num, "%ld", sysconf(_SC_NPROCESSORS_ONLN));
	if (!line) env_set("NUMBER_OF_PROCESSORS", num);

	size_t len = 2048;
	for (int i = 0; i < argc; i++) len += strlen(argv[i]) * 2 + 3;
	cmdline_a = malloc(len);
	char *o = cmdline_a;
	quote(&o, exe_winpath);
	for (int i = 1; i < argc; i++) { *o++ = ' '; quote(&o, argv[i]); }
	*o = 0;
	if (line && *line) cmdline_a = strdup(line);
	cmdline_w = u16dup(cmdline_a);

	// PEB et parametres du processus
	Module *m = exe_module;
	static void *ldr[16];
	// Decalages du PEB et des parametres : ceux de Windows 64 bits, puis 32 bits.
	enum { P = sizeof(void *) };
	static const struct { int image, ldr, params, heap, cpus, major, build, std, cur, path, cmd; } at32 = {8, 0xc, 0x10, 0x18, 0x64, 0xa4, 0xac, 0x18, 0x24, 0x38, 0x40},
		at64 = {0x10, 0x18, 0x20, 0x30, 0xb8, 0x118, 0x120, 0x20, 0x38, 0x60, 0x70}, *w = P == 8 ? &at64 : &at32;
	*(void **)(peb + w->image) = m ? m->base : NULL;
	*(void **)(peb + w->ldr) = ldr;
	*(void **)(peb + w->params) = params;
	*(void **)(peb + w->heap) = (void *)1; // tas du processus
	*(uint32_t *)(peb + w->cpus) = sysconf(_SC_NPROCESSORS_ONLN);
	*(uint32_t *)(peb + w->major) = 10; // Windows 10
	*(uint16_t *)(peb + w->build) = 19045;
	static wchar16 *path_w, cwd_w[1024];
	path_w = u16dup(exe_winpath);
	char cwd[1024], wcwd[1100];
	if (!getcwd(cwd, sizeof cwd)) strcpy(cwd, "/");
	lin2win(cwd, wcwd, sizeof wcwd);
	u8_to_u16(wcwd, -1, cwd_w, 1023);
	for (int i = 0; i < 3; i++) *(void **)(params + w->std + P * i) = w_GetStdHandle((uint32_t)(-10 - i));
	wchar16 *str[] = {path_w, cmdline_w, cwd_w};
	const int where[] = {w->path, w->cmd, w->cur};
	for (int i = 0; i < 3; i++) { // UNICODE_STRING : longueur, taille, pointeur
		uint16_t l = wlen(str[i]) * 2, mx = l + 2;
		memcpy(params + where[i], &l, 2); memcpy(params + where[i] + 2, &mx, 2); memcpy(params + where[i] + P, &str[i], P);
	}
}
W(char *, GetCommandLineA, void) { return cmdline_a; }
W(wchar16 *, GetCommandLineW, void) { return cmdline_w; }
W(wchar16 *, GetEnvironmentStringsW, void) {
	size_t n = 1;
	for (int i = 0; i < nenv; i++) n += u8_to_u16(envv[i], -1, NULL, 0) + 1;
	wchar16 *b = malloc(n * 2 + 2), *p = b;
	for (int i = 0; i < nenv; i++) { p += u8_to_u16(envv[i], -1, p, n - (p - b)); *p++ = 0; }
	*p = 0;
	return envblock_w = b;
}
W(char *, GetEnvironmentStrings, void) {
	size_t n = 1;
	for (int i = 0; i < nenv; i++) n += strlen(envv[i]) + 1;
	char *b = malloc(n + 1), *p = b;
	for (int i = 0; i < nenv; i++) p = stpcpy(p, envv[i]) + 1;
	*p = 0;
	return b;
}
ALIAS(GetEnvironmentStringsA, w_GetEnvironmentStrings)
W(BOOL, FreeEnvironmentStringsW, void *p) { free(p); return 1; }
ALIAS(FreeEnvironmentStringsA, w_FreeEnvironmentStringsW)
// Copie une chaine UTF-8 dans un tampon UTF-16 ou octets selon la convention GetXxx(tampon, taille).
uint32_t out_w(const char *s, wchar16 *b, uint32_t n) {
	uint32_t need = u8_to_u16(s, -1, NULL, 0);
	if (need >= n) { SETERR(122); return need + 1; }
	u8_to_u16(s, -1, b, n);
	return need;
}
uint32_t out_a(const char *s, char *b, uint32_t n) {
	uint32_t need = strlen(s);
	if (need >= n) { SETERR(122); return need + 1; }
	memcpy(b, s, need + 1);
	return need;
}
W(DWORD, GetEnvironmentVariableW, const wchar16 *k, wchar16 *b, DWORD n) {
	char *s = u8dup(k);
	const char *v = env_get(s);
	free(s);
	if (!v) { SETERR(203); return 0; }
	SETERR(0);
	return out_w(v, b, n);
}
W(DWORD, GetEnvironmentVariableA, const char *k, char *b, DWORD n) {
	const char *v = env_get(k);
	if (!v) { SETERR(203); return 0; }
	SETERR(0);
	return out_a(v, b, n);
}
W(BOOL, SetEnvironmentVariableW, const wchar16 *k, const wchar16 *v) {
	char *a = u8dup(k), *b = u8dup(v);
	env_set(a, b);
	free(a); free(b);
	return 1;
}
W(BOOL, SetEnvironmentVariableA, const char *k, const char *v) { env_set(k, v); return 1; }
W(DWORD, ExpandEnvironmentStringsW, const wchar16 *in, wchar16 *out, DWORD n) {
	char *s = u8dup(in), r[8192];
	size_t o = 0;
	for (char *p = s; *p && o < sizeof r - 1;) {
		char *e = *p == '%' ? strchr(p + 1, '%') : NULL;
		if (e) {
			*e = 0;
			const char *v = env_get(p + 1);
			*e = '%';
			if (v) { o += snprintf(r + o, sizeof r - o, "%s", v); p = e + 1; continue; }
		}
		r[o++] = *p++;
	}
	r[o < sizeof r ? o : sizeof r - 1] = 0;
	free(s);
	uint32_t need = u8_to_u16(r, -1, NULL, 0) + 1;
	if (need <= n) u8_to_u16(r, -1, out, n);
	return need;
}

// --- modules ----------------------------------------------------------------------
// Les DLL systeme sont des poignees factices : adresse d'une case de "fake".
static struct { char name[64]; } fake[48];
static int nfake;
static Module *mod_of(HANDLE h) {
	if (!h) return exe_module;
	for (Module *m = modules; m; m = m->next) if (m->base == h) return m;
	return NULL;
}
static HANDLE module_handle(const char *name, bool load) {
	if (!name) return exe_module->base;
	const char *b = name + strlen(name);
	while (b > name && b[-1] != '\\' && b[-1] != '/') b--;
	char n[80];
	snprintf(n, sizeof n, "%.70s%s", b, strchr(b, '.') ? "" : ".dll");
	for (char *p = n; *p; p++) if (*p >= 'A' && *p <= 'Z') *p += 32;
	for (Module *m = modules; m; m = m->next) if (!strcasecmp(m->name, n)) return m->base;
	if (is_system_dll(n)) {
		for (int i = 0; i < nfake; i++) if (!strcmp(fake[i].name, n)) return &fake[i];
		if (nfake == 48) return NULL;
		snprintf(fake[nfake].name, 64, "%.63s", n);
		return &fake[nfake++];
	}
	if (!load) return NULL;
	char path[1300], err[200];
	if (strpbrk(name, "\\/")) win2lin(name, path, sizeof path);
	else {
		snprintf(path, sizeof path, "%s", exe_module->path);
		char *s = strrchr(path, '/');
		snprintf(s ? s + 1 : path, 80, "%s", n);
		if (access(path, R_OK)) snprintf(path, sizeof path, "%s", n);
		win2lin(path, path, sizeof path);
	}
	Module *m = pe_load(path, true, err, sizeof err);
	if (!m) { if (getenv("PASSERELLE_DEBUG")) fprintf(stderr, "LoadLibrary : introuvable %s\n", name); return NULL; }
	pe_attach(m);
	return m->base;
}
static HANDLE got(HANDLE h) { if (!h) SETERR(126); return h; }
W(HANDLE, GetModuleHandleW, const wchar16 *n) { char *s = u8dup(n); HANDLE h = module_handle(s, false); free(s); return got(h); }
W(HANDLE, GetModuleHandleA, const char *n) { return got(module_handle(n, false)); }
W(BOOL, GetModuleHandleExW, DWORD flags, const void *n, HANDLE *h) {
	if (flags & 4) { Module *m = module_at(n); *h = m ? m->base : NULL; }
	else *h = w_GetModuleHandleW(n);
	return *h != NULL;
}
W(HANDLE, LoadLibraryW, const wchar16 *n) { char *s = u8dup(n); HANDLE h = module_handle(s, true); free(s); return got(h); }
W(HANDLE, LoadLibraryA, const char *n) { return got(module_handle(n, true)); }
W(HANDLE, LoadLibraryExW, const wchar16 *n, HANDLE f, DWORD flags) {
	(void)f;
	if (flags & 0x62) { // en donnees seulement : ressources
		return w_GetModuleHandleW(n);
	}
	return w_LoadLibraryW(n);
}
W(HANDLE, LoadLibraryExA, const char *n, HANDLE f, DWORD flags) { (void)f; (void)flags; return w_LoadLibraryA(n); }
W(BOOL, FreeLibrary, HANDLE h) { (void)h; return 1; }
W(BOOL, DisableThreadLibraryCalls, HANDLE h) { (void)h; return 1; }
W(void *, GetProcAddress, HANDLE h, const char *name) {
	int ord = (uintptr_t)name < 0x10000 ? (int)(uintptr_t)name : 0;
	void *f = NULL;
	Module *m = mod_of(h);
	if (m) f = pe_export(m, ord ? NULL : name, ord);
	else if ((char *)h >= (char *)fake && (char *)h < (char *)(fake + 48)) {
		char by[96]; // fonction demandee par numero : inscrite sous "dll#numero"
		if (ord) snprintf(by, sizeof by, "%.*s#%d", (int)strcspn(h, "."), (char *)h, ord);
		f = builtin(ord ? by : name);
	}
	if (!f) { SETERR(127); static int dbg = -1; if (dbg < 0) dbg = getenv("PASSERELLE_DEBUG") != NULL; if (dbg && !ord) fprintf(stderr, "GetProcAddress : absente %s\n", name); }
	return f;
}
static const char *module_winpath(HANDLE h, char *b, size_t n) {
	Module *m = mod_of(h);
	if (!h || m == exe_module) return exe_winpath;
	if (m) { char a[1100]; if (m->path[0] != '/') { if (!realpath(m->path, a)) snprintf(a, sizeof a, "%s", m->path); } else snprintf(a, sizeof a, "%s", m->path); lin2win(a, b, n); return b; }
	snprintf(b, n, "C:\\Windows\\System32\\%s", (char *)h >= (char *)fake && (char *)h < (char *)(fake + 48) ? (char *)h : "kernel32.dll");
	return b;
}
W(DWORD, GetModuleFileNameW, HANDLE h, wchar16 *b, DWORD n) {
	char t[1200];
	const char *s = module_winpath(h, t, sizeof t);
	int l = u8_to_u16(s, -1, b, n);
	if ((DWORD)l >= n) { if (n) b[n - 1] = 0; SETERR(122); return n; }
	return l;
}
W(DWORD, GetModuleFileNameA, HANDLE h, char *b, DWORD n) {
	char t[1200];
	const char *s = module_winpath(h, t, sizeof t);
	if (strlen(s) >= n) { if (n) { memcpy(b, s, n - 1); b[n - 1] = 0; } SETERR(122); return n; }
	strcpy(b, s);
	return strlen(s);
}
W(void, GetStartupInfoW, uint8_t *si) {
	int n = sizeof(void *) == 8 ? 104 : 68;
	memset(si, 0, n);
	*(uint32_t *)si = n;
}
ALIAS(GetStartupInfoA, w_GetStartupInfoW)

// --- memoire -----------------------------------------------------------------------
#include "tas.h"
#define MAGIC 0x7061737365524c31ull
// Tas des programmes. Jusqu'a 32 Kio, chaque fil sert ses blocs sans verrou ; les surplus passent d'un fil a l'autre par lots.
// Au-dela, le malloc de la libc. Un bloc rendu a un magic different : une double liberation reste sans effet.
static __thread struct { Head *tete[CLASSES]; uint8_t nb[CLASSES]; uint8_t *libre, *fin; } cache;
Commun commun[CLASSES + 1];
// Un reste de zone d'au moins n octets : on n'en prend qu'une tranche, le reste retourne au pot.
static bool reste(size_t n) {
	prendre(&commun[CLASSES].pris);
	Zone **p = (Zone **)&commun[CLASSES].lots, *z;
	for (int i = 0; (z = *p) && (size_t)(z->fin - (uint8_t *)z) < n && i < 64; i++) p = &z->suite;
	if (z && (size_t)(z->fin - (uint8_t *)z) >= n) {
		size_t t = n > ZONE ? n : ZONE;
		cache.libre = (uint8_t *)z; cache.fin = z->fin;
		if ((size_t)(z->fin - (uint8_t *)z) >= t + sizeof(Zone)) {
			Zone *r = (Zone *)((uint8_t *)z + t);
			r->fin = z->fin; r->suite = z->suite; *p = r;
			cache.fin = (uint8_t *)r;
		} else *p = z->suite;
	} else z = NULL;
	lacher(&commun[CLASSES].pris);
	return z != NULL;
}
static __attribute__((noinline)) Head *remplir(unsigned k) {
	if (commun[k].lots) {
		prendre(&commun[k].pris);
		Head *h = commun[k].lots;
		if (h) commun[k].lots = LOT(h);
		lacher(&commun[k].pris);
		if (h) { cache.tete[k] = SUITE(h); for (Head *x = cache.tete[k]; x; x = SUITE(x)) cache.nb[k]++; return h; }
	}
	size_t n = place(k) + 16;
	if ((size_t)(cache.fin - cache.libre) < n && !reste(n)) {
		uint8_t *m = mmap(NULL, ZONE, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
		if (m == MAP_FAILED) return NULL;
		cache.libre = m; cache.fin = m + ZONE;
	}
	Head *h = (Head *)cache.libre;
	cache.libre += n;
	return h;
}
void *heap_alloc(size_t n, bool zero) {
	Head *h;
	if (n <= PETIT) {
		unsigned k = classe(n);
		if ((h = cache.tete[k])) { cache.tete[k] = SUITE(h); cache.nb[k]--; }
		else if (!(h = remplir(k))) return NULL;
		if (zero) v_memset(h + 1, 0, n);
	} else if (n > 1ull << 40 || !(h = zero ? calloc(1, n + 16) : malloc(n + 16))) return NULL;
	h->size = n; h->magic = MAGIC;
	return h + 1;
}
static Head *head(const void *p) { Head *h = (Head *)p - 1; return h->magic == MAGIC ? h : NULL; }
static void donner(unsigned k, unsigned n) { // n blocs du fil vers le pot commun
	Head *h = cache.tete[k], *x = h;
	for (unsigned i = 1; i < n; i++) x = SUITE(x);
	cache.tete[k] = SUITE(x); cache.nb[k] -= n;
	h->magic = 0; x->size = 0;
	prendre(&commun[k].pris);
	LOT(h) = commun[k].lots; commun[k].lots = h;
	lacher(&commun[k].pris);
}
// Trop de blocs revenus au pot commun : les pages libres sont rendues au noyau (tas_rend.c).
static __attribute__((noinline)) void trop_rendu(void) {
	for (unsigned k = 1; k < CLASSES; k++) if (cache.nb[k]) donner(k, cache.nb[k]);
	tas_rend();
}
void heap_free(void *p) {
	Head *h = p ? head(p) : NULL;
	if (!h) return;
	size_t n = h->size;
	h->magic = 0;
	if (n > PETIT) { free(h); return; }
	unsigned k = classe(n);
	h->size = 0; SUITE(h) = cache.tete[k];
	cache.tete[k] = h;
	if (++cache.nb[k] >= 2 * lot(k)) {
		donner(k, lot(k));
		if (atomic_fetch_add_explicit(&tas_rendus, lot(k) * place(k), memory_order_relaxed) >= atomic_load_explicit(&tas_seuil, memory_order_relaxed)) trop_rendu();
	}
}
void heap_thread_exit(void) {
	for (unsigned k = 1; k < CLASSES; k++) if (cache.nb[k]) donner(k, cache.nb[k]);
	if ((size_t)(cache.fin - cache.libre) >= sizeof(Zone)) {
		Zone *z = (Zone *)cache.libre;
		z->fin = cache.fin;
		prendre(&commun[CLASSES].pris);
		z->suite = (Zone *)commun[CLASSES].lots; commun[CLASSES].lots = (Head *)z;
		lacher(&commun[CLASSES].pris);
	}
	cache.libre = cache.fin = NULL;
}
size_t heap_size(const void *p) { Head *h = p ? head(p) : NULL; return h ? h->size : (size_t)-1; }
void *heap_realloc(void *p, size_t n, bool zero) {
	if (!p) return heap_alloc(n, zero);
	Head *h = head(p);
	if (!h || n > 1ull << 40) return NULL;
	size_t old = h->size;
	if (n > PETIT && old > PETIT) {
		if (!(h = realloc(h, n + 16))) return NULL;
	} else if (n > PETIT || old > PETIT || classe(n) != classe(old)) {
		void *q = heap_alloc(n, false);
		if (!q) return NULL;
		v_memmove(q, p, n < old ? n : old);
		heap_free(p);
		h = (Head *)q - 1;
	}
	h->size = n;
	if (zero && n > old) memset((char *)(h + 1) + old, 0, n - old);
	return h + 1;
}
W(HANDLE, GetProcessHeap, void) { return (HANDLE)1; }
W(HANDLE, HeapCreate, DWORD f, size_t a, size_t b) { (void)f; (void)a; (void)b; return (HANDLE)2; }
W(BOOL, HeapDestroy, HANDLE h) { (void)h; return 1; }
W(void *, HeapAlloc, HANDLE h, DWORD f, size_t n) { (void)h; void *p = heap_alloc(n, f & 8); if (!p) SETERR(8); return p; }
W(void *, HeapReAlloc, HANDLE h, DWORD f, void *p, size_t n) {
	(void)h;
	if (f & 0x10) { Head *x = head(p); if (x && n <= x->size) { x->size = n; return p; } return NULL; }
	return heap_realloc(p, n, f & 8);
}
W(BOOL, HeapFree, HANDLE h, DWORD f, void *p) { (void)h; (void)f; heap_free(p); return 1; }
W(size_t, HeapSize, HANDLE h, DWORD f, const void *p) { (void)h; (void)f; return heap_size(p); }
ALIAS(RtlAllocateHeap, w_HeapAlloc)
ALIAS(RtlReAllocateHeap, w_HeapReAlloc)
ALIAS(RtlFreeHeap, w_HeapFree)
ALIAS(RtlSizeHeap, w_HeapSize)
W(BOOL, HeapSetInformation, HANDLE h, int c, void *i, size_t n) { (void)h; (void)c; (void)i; (void)n; return 1; }
W(BOOL, HeapValidate, HANDLE h, DWORD f, void *p) { (void)h; (void)f; (void)p; return 1; }
W(size_t, HeapCompact, HANDLE h, DWORD f) { (void)h; (void)f; tas_rend(); return 1 << 20; }
W(BOOL, HeapLock, HANDLE h) { (void)h; return 1; }
W(BOOL, HeapUnlock, HANDLE h) { (void)h; return 1; }
W(void *, LocalAlloc, DWORD f, size_t n) { return heap_alloc(n, f & 0x40); }
W(void *, LocalReAlloc, void *p, size_t n, DWORD f) { return heap_realloc(p, n, f & 0x40); }
W(void *, LocalFree, void *p) { heap_free(p); return NULL; }
W(void *, LocalLock, void *p) { return p; }
W(BOOL, LocalUnlock, void *p) { (void)p; return 1; }
W(size_t, LocalSize, void *p) { return p ? heap_size(p) : 0; }
ALIAS(GlobalAlloc, w_LocalAlloc)
ALIAS(GlobalReAlloc, w_LocalReAlloc)
ALIAS(GlobalFree, w_LocalFree)
ALIAS(GlobalLock, w_LocalLock)
ALIAS(GlobalUnlock, w_LocalUnlock)
ALIAS(GlobalSize, w_LocalSize)
W(void *, CoTaskMemAlloc, size_t n) { return heap_alloc(n, false); }
W(void *, CoTaskMemRealloc, void *p, size_t n) { return heap_realloc(p, n, false); }
W(void, CoTaskMemFree, void *p) { heap_free(p); }

// Regions VirtualAlloc : base alignee sur 64 Kio, protection par page gardee pour VirtualQuery.
typedef struct { uint8_t *base; size_t size; uint32_t prot; uint8_t *page; bool mapped; } Region;
static Region *regs;
static int nregs;
static pthread_mutex_t vm = PTHREAD_MUTEX_INITIALIZER;
static const uint8_t protw[] = {0x01, 0x02, 0x04, 0x08, 0x10, 0x20, 0x40, 0x80}; // PAGE_*
static int prot_of(uint32_t p) {
	switch (p & 0xff) {
	case 0x02: return PROT_READ;
	case 0x04: case 0x08: return PROT_READ | PROT_WRITE;
	case 0x10: case 0x20: return PROT_READ | PROT_EXEC;
	case 0x40: case 0x80: return PROT_READ | PROT_WRITE | PROT_EXEC;
	}
	return PROT_NONE;
}
static int code_of(uint32_t p) { for (int i = 0; i < 8; i++) if (p & 0xff & protw[i]) return i + 1; return 1; }
static Region *region(const void *a) {
	for (int i = 0; i < nregs; i++) if ((uint8_t *)a >= regs[i].base && (uint8_t *)a < regs[i].base + regs[i].size) return &regs[i];
	return NULL;
}
static uint8_t *dessous; // la zone libre suivante est sans doute juste sous cette adresse : un seul appel au noyau au lieu de quatre
static void *reserve(void *want, size_t size, int prot) {
	if (want) {
		void *p = mmap(want, size, prot, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE | MAP_FIXED_NOREPLACE, -1, 0);
		if (p != want) { if (p != MAP_FAILED) munmap(p, size); return NULL; }
		return p;
	}
	if ((uintptr_t)dessous > size + 0x1000000) {
		uint8_t *v = (uint8_t *)((uintptr_t)(dessous - size) & ~(uintptr_t)0xffff), *p = mmap(v, size, prot, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
		if (p != MAP_FAILED && !((uintptr_t)p & 0xffff)) return dessous = p;
		if (p != MAP_FAILED) munmap(p, size);
	}
	uint8_t *p = mmap(NULL, size + 0x10000, prot, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
	if (p == MAP_FAILED) return NULL;
	uint8_t *a = (uint8_t *)(((uintptr_t)p + 0xffff) & ~0xffffull);
	if (a > p) munmap(p, a - p);
	if (p + 0x10000 > a) munmap(a + size, p + 0x10000 - a);
	return dessous = a;
}
void *virtual_alloc(void *addr, size_t size, uint32_t type, uint32_t prot) {
	if (!size || size > 1ull << 40) { SETERR(87); return NULL; }
	uint8_t *a = (uint8_t *)((uintptr_t)addr & ~0xfffull);
	size = (size + ((uint8_t *)addr - a) + 4095) & ~4095ull;
	pthread_mutex_lock(&vm);
	Region *r = addr ? region(a) : NULL;
	if (!r) {
		if (addr) a = (uint8_t *)((uintptr_t)a & ~0xffffull);
		uint8_t *b = reserve(a, size, type & 0x1000 ? prot_of(prot) : PROT_NONE);
		if (!b) goto fail;
		regs = realloc(regs, (nregs + 1) * sizeof *regs);
		r = &regs[nregs++];
		*r = (Region){b, size, prot, calloc(1, size / 4096), false};
		a = b;
		if (type & 0x1000) memset(r->page, code_of(prot), size / 4096); // sinon MEM_RESERVE seul
		goto done;
	} else if (!(type & 0x1000) || a + size > r->base + r->size) goto fail;
	if (mprotect(a, size, prot_of(prot))) goto fail;
	memset(r->page + (a - r->base) / 4096, code_of(prot), size / 4096);
done:
	pthread_mutex_unlock(&vm);
	return a;
fail:
	pthread_mutex_unlock(&vm);
	SETERR(487);
	return NULL;
}
W(void *, VirtualAlloc, void *a, size_t n, DWORD type, DWORD prot) { return virtual_alloc(a, n, type, prot); }
W(void *, VirtualAllocEx, HANDLE p, void *a, size_t n, DWORD type, DWORD prot) { (void)p; return virtual_alloc(a, n, type, prot); }
W(void *, VirtualAllocExNuma, HANDLE p, void *a, size_t n, DWORD type, DWORD prot, DWORD node) { (void)p; (void)node; return virtual_alloc(a, n, type, prot); }
W(BOOL, VirtualFree, void *a, size_t n, DWORD type) {
	pthread_mutex_lock(&vm);
	Region *r = region(a);
	BOOL ok = r != NULL;
	if (r && type & 0x8000) { // MEM_RELEASE
		if (a == r->base && !r->mapped) { munmap(r->base, r->size); dessous = (uint8_t *)(((uintptr_t)r->base + r->size + 0xffff) & ~(uintptr_t)0xffff); free(r->page); *r = regs[--nregs]; }
		else ok = 0;
	} else if (r) {
		uint8_t *p = (uint8_t *)((uintptr_t)a & ~0xfffull);
		if (!n) n = r->base + r->size - p;
		n = (n + ((uint8_t *)a - p) + 4095) & ~4095ull;
		if (p + n <= r->base + r->size) {
			mmap(p, n, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE | MAP_FIXED, -1, 0);
			memset(r->page + (p - r->base) / 4096, 0, n / 4096);
		} else ok = 0;
	}
	pthread_mutex_unlock(&vm);
	if (!ok) SETERR(87);
	return ok;
}
// Protection reelle d'une page d'image (sections differentes) et fin de la zone qui la partage, d'apres le noyau.
static uint32_t page_prot(const uint8_t *p, uintptr_t *end) {
	FILE *f = fopen("/proc/self/maps", "re");
	char line[512], perm[8];
	unsigned long lo, hi;
	uint32_t r = 0x20;
	if (end) *end = (uintptr_t)p + 4096;
	while (f && fgets(line, sizeof line, f))
		if (sscanf(line, "%lx-%lx %7s", &lo, &hi, perm) == 3 && lo <= (uintptr_t)p && (uintptr_t)p < hi) {
			r = perm[2] == 'x' ? perm[1] == 'w' ? 0x40 : 0x20 : perm[1] == 'w' ? 0x04 : perm[0] == 'r' ? 0x02 : 0x01;
			if (end) *end = hi;
			break;
		}
	if (f) fclose(f);
	return r;
}
W(BOOL, VirtualProtect, void *a, size_t n, DWORD prot, DWORD *old) {
	uint8_t *p = (uint8_t *)((uintptr_t)a & ~0xfffull);
	n = (n + ((uint8_t *)a - p) + 4095) & ~4095ull;
	pthread_mutex_lock(&vm);
	Region *r = region(a);
	Module *m = module_at(a);
	uint32_t prev = 0x04;
	if (r) {
		int c = r->page[(p - r->base) / 4096];
		prev = c ? protw[c - 1] : 0x01;
		if (p + n <= r->base + r->size) memset(r->page + (p - r->base) / 4096, code_of(prot), n / 4096);
	} else if (m) prev = page_prot(p, NULL);
	pthread_mutex_unlock(&vm);
	if (old) *old = prev;
	if (mprotect(p, n, prot_of(prot))) { set_errno_last(); return 0; }
	return 1;
}
typedef struct { uintptr_t base, alloc_base; uint32_t alloc_prot; uintptr_t size; uint32_t state, protect, type; } MemInfo; // 48 ou 28 octets
W(size_t, VirtualQuery, const void *a, MemInfo *info, size_t len) {
	if (len < sizeof *info) return 0;
	uint8_t *p = (uint8_t *)((uintptr_t)a & ~0xfffull);
	memset(info, 0, sizeof *info);
	info->base = (uintptr_t)p;
	pthread_mutex_lock(&vm);
	Region *r = region(a);
	Module *m = module_at(a);
	if (r) {
		size_t i = (p - r->base) / 4096, j = i;
		while (j < r->size / 4096 && r->page[j] == r->page[i]) j++;
		info->alloc_base = (uintptr_t)r->base; info->alloc_prot = r->prot; info->size = (j - i) * 4096;
		info->state = r->page[i] ? 0x1000 : 0x2000; info->protect = r->page[i] ? protw[r->page[i] - 1] : 0; info->type = r->mapped ? 0x40000 : 0x20000;
	} else if (m) {
		uintptr_t end, top = ((uintptr_t)m->base + m->size + 4095) & ~(uintptr_t)4095;
		info->protect = page_prot(p, &end);
		info->alloc_base = (uintptr_t)m->base; info->alloc_prot = 0x80; info->size = (end < top ? end : top) - (uintptr_t)p;
		info->state = 0x1000; info->type = 0x1000000;
	} else { // pile ou tas : on lit la carte du processus
		FILE *f = fopen("/proc/self/maps", "re");
		char line[512], perm[8];
		unsigned long lo, hi, next = (uintptr_t)(sizeof(void *) == 8 ? 0x7ffffffff000ull : 0xfffff000ull);
		bool found = false;
		while (f && fgets(line, sizeof line, f))
			if (sscanf(line, "%lx-%lx %7s", &lo, &hi, perm) == 3 && hi > (uintptr_t)p) {
				if (lo <= (uintptr_t)p) found = true; else next = lo;
				break;
			}
		if (f) fclose(f);
		if (found) {
			Teb *t = teb();
			bool stack = (void *)p >= t->stack_limit && (void *)p < t->stack_base;
			info->alloc_base = stack ? (uintptr_t)t->stack_limit : lo; info->alloc_prot = 0x04; info->size = (stack ? (uintptr_t)t->stack_base : hi) - (uintptr_t)p;
			info->state = 0x1000; info->protect = perm[2] == 'x' ? 0x20 : perm[1] == 'w' ? 0x04 : 0x02; info->type = 0x20000;
		} else { info->size = next - (uintptr_t)p; info->state = 0x10000; info->protect = 1; }
	}
	pthread_mutex_unlock(&vm);
	return sizeof *info;
}
W(BOOL, VirtualLock, void *a, size_t n) { (void)a; (void)n; return 1; }
W(BOOL, VirtualUnlock, void *a, size_t n) { (void)a; (void)n; return 1; }
W(size_t, GetLargePageMinimum, void) { return 0; }
W(BOOL, FlushInstructionCache, HANDLE p, const void *a, size_t n) { (void)p; (void)a; (void)n; return 1; }
W(BOOL, IsBadReadPtr, const void *p, size_t n) { (void)n; return !p; }
ALIAS(IsBadWritePtr, w_IsBadReadPtr)

// Projections de fichiers
void *map_view(int fd, uint32_t prot, uint64_t off, size_t size) {
	if (fd >= 0 && !size) { struct stat s; if (fstat(fd, &s) || (uint64_t)s.st_size <= off) return NULL; size = s.st_size - off; }
	if (!size) return NULL;
	int mp = prot ? PROT_READ | PROT_WRITE : PROT_READ;
	size_t len = (size + 4095) & ~4095ull;
	void *p = mmap(NULL, len, mp, (prot == 1 ? MAP_PRIVATE : MAP_SHARED) | (fd < 0 ? MAP_ANONYMOUS : 0), fd, fd < 0 ? 0 : off);
	if (p == MAP_FAILED) return NULL;
	pthread_mutex_lock(&vm);
	regs = realloc(regs, (nregs + 1) * sizeof *regs);
	regs[nregs] = (Region){p, len, 0x04, calloc(1, len / 4096), true};
	memset(regs[nregs++].page, mp & PROT_WRITE ? 3 : 2, len / 4096);
	pthread_mutex_unlock(&vm);
	return p;
}
W(BOOL, UnmapViewOfFile, void *a) {
	pthread_mutex_lock(&vm);
	Region *r = region(a);
	BOOL ok = r && r->mapped;
	if (ok) { munmap(r->base, r->size); free(r->page); *r = regs[--nregs]; }
	pthread_mutex_unlock(&vm);
	return ok;
}
W(BOOL, FlushViewOfFile, const void *a, size_t n) { return !msync((void *)((uintptr_t)a & ~0xfffull), n ? n : 4096, MS_SYNC) || 1; }

// --- informations systeme ----------------------------------------------------------
typedef struct { uint16_t arch, reserved; uint32_t page; uintptr_t min, max, mask; uint32_t n, type, granularity; uint16_t level, revision; } SystemInfo;
W(void, GetSystemInfo, SystemInfo *si) {
	int n = sysconf(_SC_NPROCESSORS_ONLN);
	bool x64 = sizeof(void *) == 8;
	*si = (SystemInfo){x64 ? 9 : 0, 0, 4096, 0x10000, (uintptr_t)(x64 ? 0x7ffffffeffffull : 0x7ffeffffull), n >= (int)sizeof(void *) * 8 ? ~(uintptr_t)0 : ((uintptr_t)1 << n) - 1, n, x64 ? 8664 : 586, 0x10000, 6, 0};
}
// Programme 32 bits : il tourne sur un Windows 64 bits (WOW64), que seule la version « native » montre.
W(void, GetNativeSystemInfo, SystemInfo *si) { w_GetSystemInfo(si); si->arch = 9; si->type = 8664; }
W(DWORD, GetActiveProcessorCount, uint16_t g) { (void)g; return sysconf(_SC_NPROCESSORS_ONLN); }
W(uint16_t, GetActiveProcessorGroupCount, void) { return 1; }
W(DWORD, GetCurrentProcessorNumber, void) { return sched_getcpu(); }
W(void, GetCurrentProcessorNumberEx, uint16_t *p) { p[0] = 0; p[1] = sched_getcpu(); }
W(BOOL, GetProcessAffinityMask, HANDLE h, uintptr_t *p, uintptr_t *s) {
	(void)h;
	cpu_set_t set;
	uint64_t m = 0;
	if (!sched_getaffinity(0, sizeof set, &set)) for (int i = 0; i < 64; i++) if (CPU_ISSET(i, &set)) m |= 1ull << i;
	*p = *s = m ? m : 1;
	return 1;
}
W(size_t, SetThreadAffinityMask, HANDLE h, size_t m) { (void)h; (void)m; return 1; }
W(BOOL, GetLogicalProcessorInformation, void *b, DWORD *n) { (void)b; *n = 0; SETERR(1); return 0; }
W(BOOL, GetLogicalProcessorInformationEx, int k, void *b, DWORD *n) { (void)k; (void)b; *n = 0; SETERR(1); return 0; }
W(BOOL, GetNumaHighestNodeNumber, uint32_t *n) { *n = 0; return 1; }
W(BOOL, IsProcessorFeaturePresent, DWORD f) {
	__builtin_cpu_init();
	switch (f) {
	case 3: case 6: case 8: case 10: case 12: return 1; // cmpxchg, sse, rdtsc, sse2, nx
	case 13: return __builtin_cpu_supports("sse3") != 0;
	case 14: case 17: return 1;
	case 36: return __builtin_cpu_supports("ssse3") != 0;
	case 37: return __builtin_cpu_supports("sse4.1") != 0;
	case 38: return __builtin_cpu_supports("sse4.2") != 0;
	case 39: return __builtin_cpu_supports("avx") != 0;
	case 40: return __builtin_cpu_supports("avx2") != 0;
	}
	return 0;
}
W(BOOL, IsDebuggerPresent, void) { return 0; }
W(BOOL, CheckRemoteDebuggerPresent, HANDLE h, BOOL *p) { (void)h; *p = 0; return 1; }
W(void, DebugBreak, void) {}
W(void, OutputDebugStringA, const char *s) { if (getenv("PASSERELLE_DEBUG")) fprintf(stderr, "debug : %s", s); }
W(void, OutputDebugStringW, const wchar16 *s) { char *a = u8dup(s); w_OutputDebugStringA(a); free(a); }
W(BOOL, GetVersionExW, uint32_t *v) {
	v[1] = 10; v[2] = 0; v[3] = 19045; v[4] = 2;
	uint32_t sz = v[0];
	if (sz > 20) memset(v + 5, 0, sz - 20);
	if (sz >= 284) ((uint8_t *)v)[282] = 1; // poste de travail
	return 1;
}
ALIAS(GetVersionExA, w_GetVersionExW)
W(DWORD, GetVersion, void) { return 10 | 19045u << 16; }
W(long, RtlGetVersion, uint32_t *v) { w_GetVersionExW(v); return 0; }
W(void, RtlGetNtVersionNumbers, DWORD *a, DWORD *b, DWORD *c) { if (a) *a = 10; if (b) *b = 0; if (c) *c = 0xf0000000 | 19045; }
W(BOOL, IsWow64Process, HANDLE h, BOOL *b) { (void)h; *b = sizeof(void *) == 4; return 1; }
W(BOOL, IsWow64Process2, HANDLE h, uint16_t *p, uint16_t *n) { (void)h; *p = sizeof(void *) == 4 ? 0x14c : 0; if (n) *n = 0x8664; return 1; }
// Redirection des fichiers (texte.c) : les programmes 32 bits seulement ; 64 bits : refus, comme Windows.
#ifdef __i386__
extern __thread bool wow_off;
W(BOOL, Wow64DisableWow64FsRedirection, void **old) { if (!old) { SETERR(87); return 0; } *old = (void *)(uintptr_t)wow_off; wow_off = true; return 1; }
W(BOOL, Wow64RevertWow64FsRedirection, void *old) { wow_off = old != NULL; return 1; }
W(uint8_t, Wow64EnableWow64FsRedirection, uint8_t on) { wow_off = !on; return 1; }
#else
W(BOOL, Wow64DisableWow64FsRedirection, void **old) { SETERR(1); return 0; }
W(BOOL, Wow64RevertWow64FsRedirection, void *old) { SETERR(1); return 0; }
W(uint8_t, Wow64EnableWow64FsRedirection, uint8_t on) { SETERR(1); return 0; }
#endif
W(BOOL, GetProductInfo, DWORD a, DWORD b, DWORD c, DWORD d, DWORD *t) { (void)a; (void)b; (void)c; (void)d; *t = 48; return 1; }
W(BOOL, GlobalMemoryStatusEx, uint64_t *m) {
	struct sysinfo s;
	if (sysinfo(&s)) return 0;
	uint64_t tot = (uint64_t)s.totalram * s.mem_unit, fr = (uint64_t)(s.freeram + s.bufferram) * s.mem_unit;
	((uint32_t *)m)[1] = 100 - fr * 100 / tot;
	m[1] = tot; m[2] = fr; m[3] = tot; m[4] = fr; m[5] = 1ull << 47; m[6] = 1ull << 46; m[7] = 0;
	return 1;
}
W(void, GlobalMemoryStatus, uint32_t *m) {
	uint64_t x[8] = {64};
	w_GlobalMemoryStatusEx(x);
	uintptr_t *v = (uintptr_t *)(m + 2);
	m[0] = 8 + 6 * sizeof *v; m[1] = ((uint32_t *)x)[1];
	for (int i = 0; i < 6; i++) v[i] = sizeof *v == 4 && x[i + 1] > 0x7fffffff ? 0x7fffffff : x[i + 1]; // 32 bits : 2 Go au plus, comme Windows
}
W(BOOL, GetPhysicallyInstalledSystemMemory, uint64_t *kb) { struct sysinfo s; sysinfo(&s); *kb = (uint64_t)s.totalram * s.mem_unit / 1024; return 1; }
W(BOOL, GetComputerNameW, wchar16 *b, DWORD *n) { if (*n < 8) { *n = 8; return 0; } *n = u8_to_u16("BERETOS", -1, b, *n); return 1; }
W(BOOL, GetComputerNameA, char *b, DWORD *n) { if (*n < 8) { *n = 8; return 0; } strcpy(b, "BERETOS"); *n = 7; return 1; }
W(BOOL, GetComputerNameExW, int f, wchar16 *b, DWORD *n) { (void)f; return w_GetComputerNameW(b, n); }
W(BOOL, GetUserNameW, wchar16 *b, DWORD *n) { if (*n < 6) { *n = 6; SETERR(122); return 0; } *n = u8_to_u16("beret", -1, b, *n) + 1; return 1; }
W(BOOL, GetUserNameA, char *b, DWORD *n) { if (*n < 6) { *n = 6; SETERR(122); return 0; } strcpy(b, "beret"); *n = 6; return 1; }

// --- erreurs, divers ------------------------------------------------------------------
W(DWORD, GetLastError, void) { return teb()->last_error; }
W(void, SetLastError, DWORD e) { SETERR(e); }
ALIAS(RtlRestoreLastWin32Error, w_SetLastError)
W(DWORD, RtlGetLastWin32Error, void) { return teb()->last_error; }
W(DWORD, SetErrorMode, DWORD m) { (void)m; return 0; }
W(DWORD, GetErrorMode, void) { return 0; }
W(BOOL, SetThreadErrorMode, DWORD m, DWORD *o) { (void)m; if (o) *o = 0; return 1; }
WINAPI uint16_t w_GetUserDefaultLangID(void);
const char *texte_erreur(uint32_t code, uint32_t lang); // erreurs.c
// Texte d'une erreur, fin de ligne comprise (FORMAT_MESSAGE_MAX_WIDTH_MASK : une espace a la place) ; %1 : premier argument.
static void message_of(DWORD flags, uint32_t id, uint32_t lang, const void *args, bool wide, char *m, size_t n) {
	const char *s = texte_erreur(id, lang), *fin = (flags & 0xff) == 0xff ? " " : "\r\n";
	if (!s) { snprintf(m, n, (lang & 0x3ff) == 0x0c || (!(lang & 0x3ff) && (w_GetUserDefaultLangID() & 0x3ff) == 0x0c) ? "Erreur %u.%s" : "Error %u.%s", id, fin); return; }
	const char *p = strstr(s, "%1");
	if (p && !(flags & 0x200) && args) {
		const void *a = flags & 0x2000 ? *(const void *const *)args : **(const void *const *const *)args;
		char *u = a && wide ? u8dup(a) : NULL;
		snprintf(m, n, "%.*s%s%s%s", (int)(p - s), s, u ? u : a ? (const char *)a : "", p + 2, fin);
		free(u);
	} else snprintf(m, n, "%s%s", s, fin);
}
W(DWORD, FormatMessageW, DWORD flags, const void *src, DWORD id, DWORD lang, wchar16 *b, DWORD n, void *args) {
	char m[1024];
	if (flags & 0x400) { char *s = u8dup(src); snprintf(m, sizeof m, "%s", s); free(s); }
	else message_of(flags, id, lang, args, true, m, sizeof m);
	int l = u8_to_u16(m, -1, NULL, 0);
	if (flags & 0x100) {
		wchar16 *p = heap_alloc((l + 1) * 2 + n * 2, true);
		u8_to_u16(m, -1, p, l + 1);
		*(wchar16 **)b = p;
	} else {
		if ((DWORD)l >= n) { SETERR(122); return 0; }
		u8_to_u16(m, -1, b, n);
	}
	return l;
}
W(DWORD, FormatMessageA, DWORD flags, const void *src, DWORD id, DWORD lang, char *b, DWORD n, void *args) {
	char m[1024];
	if (flags & 0x400) snprintf(m, sizeof m, "%s", (const char *)src);
	else message_of(flags, id, lang, args, false, m, sizeof m);
	size_t l = strlen(m);
	if (flags & 0x100) { char *p = heap_alloc(l + 1 + n, true); strcpy(p, m); *(char **)b = p; }
	else { if (l >= n) { SETERR(122); return 0; } strcpy(b, m); }
	return l;
}
W(void *, EncodePointer, void *p) { return p; }
W(void *, DecodePointer, void *p) { return p; }
ALIAS(EncodeSystemPointer, w_EncodePointer)
ALIAS(DecodeSystemPointer, w_DecodePointer)
W(void, RtlZeroMemory, void *p, size_t n) { memset(p, 0, n); }
W(void, RtlMoveMemory, void *d, const void *s, size_t n) { memmove(d, s, n); }
W(void, RtlFillMemory, void *d, size_t n, int c) { memset(d, c, n); }
W(int, MulDiv, int a, int b, int c) { if (!c) return -1; long long p = (long long)a * b, h = (c < 0 ? -(long long)c : c) / 2; return (p + (p >= 0 ? h : -h)) / c; }
W(void, InitializeSListHead, uint64_t *h) { h[0] = h[1] = 0; }
W(BOOL, Beep, DWORD f, DWORD d) { (void)f; (void)d; return 1; }
W(BOOL, SetProcessDEPPolicy, DWORD f) { (void)f; return 1; }
W(BOOL, SetDllDirectoryW, const wchar16 *d) { (void)d; return 1; }
W(BOOL, SetDllDirectoryA, const char *d) { (void)d; return 1; }
W(BOOL, SetDefaultDllDirectories, DWORD f) { (void)f; return 1; }
W(void *, AddDllDirectory, const wchar16 *d) { (void)d; return (void *)1; }
W(BOOL, SetSearchPathMode, DWORD f) { (void)f; return 1; }
W(BOOL, SetProcessShutdownParameters, DWORD a, DWORD b) { (void)a; (void)b; return 1; }
W(BOOL, SetProcessMitigationPolicy, int p, void *b, size_t n) { (void)p; (void)b; (void)n; return 1; }
W(BOOL, GetProcessMitigationPolicy, HANDLE h, int p, void *b, size_t n) { (void)h; (void)p; memset(b, 0, n); return 1; }
W(void *, RtlGetCurrentPeb, void) { return peb; }

// --- page partagee KUSER_SHARED_DATA (0x7ffe0000) ----------------------------------
// Certains programmes (Go) y lisent l'heure sans appel systeme. Elle n'est creee qu'au premier
// acces, avec un fil qui la tient a jour : rien ne tourne pour les autres programmes.
static void shared_time(volatile uint32_t *p, int clk, uint64_t add) {
	struct timespec t;
	clock_gettime(clk, &t);
	uint64_t v = t.tv_sec * 10000000ull + t.tv_nsec / 100 + add;
	p[2] = v >> 32; p[0] = v; p[1] = v >> 32; // lecteurs : High1 doit egaler High2
}
static void *shared_clock(void *page) {
	volatile uint32_t *u = page;
	for (;;) {
		shared_time(u + 2, CLOCK_MONOTONIC, 0);                       // 0x08 temps d'interruption
		shared_time(u + 5, CLOCK_REALTIME, 11644473600ull * 10000000); // 0x14 heure systeme
		struct timespec t = {0, 1000000};
		nanosleep(&t, NULL);
	}
	return NULL;
}
bool shared_page(void) {
	static _Atomic int made;
	if (atomic_exchange(&made, 1)) return false;
	uint8_t *p = mmap((void *)0x7ffe0000, 4096, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0);
	if (p != (void *)0x7ffe0000) return false;
	*(uint32_t *)(p + 0x26c) = 10;
	*(uint32_t *)(p + 0x260) = 19045;
	*(uint16_t *)(p + 0x30) = 'C'; *(uint16_t *)(p + 0x32) = ':';
	volatile uint32_t *u = (void *)p;
	shared_time(u + 2, CLOCK_MONOTONIC, 0);
	shared_time(u + 5, CLOCK_REALTIME, 11644473600ull * 10000000);
	pthread_t th;
	pthread_attr_t a;
	pthread_attr_init(&a);
	pthread_attr_setstacksize(&a, 65536);
	pthread_attr_setdetachstate(&a, PTHREAD_CREATE_DETACHED);
	return !pthread_create(&th, &a, shared_clock, p);
}


typedef BOOL (WINAPI *CalProc)(const wchar16 *);
// Calendrier gregorien seul : Delphi (Inno Setup) l'enumere au demarrage.
W(BOOL, EnumCalendarInfoW, CalProc proc, DWORD locale, DWORD cal, DWORD type) {
	static const wchar16 one[] = {'1', 0};
	(void)locale; (void)cal;
	if ((type & 0xffff) == 1) proc(one);
	return 1;
}
W(size_t, VirtualQueryEx, HANDLE p, const void *a, void *info, size_t len) { (void)p; return w_VirtualQuery(a, info, len); }
