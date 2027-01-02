// Chargeur PE32+ : validation stricte, projection, relocalisations, imports, exports, TLS, DllMain.
#include "passe.h"
#include "index.h"
#include <dirent.h>
#include <time.h>

Module *modules, *exe_module;
int mesure, nmissing;
bool pe_analyse;
char first_missing[256], first_optional[256];
// DLL d'appoint (3D 12, ICU, habillage, annuaire, energie...) : leurs fonctions absentes sont essayees puis ignorees par
// les programmes. Elles ne font pas dire qu'un programme ne marchera pas.
static bool accessory(const char *dll) {
	static const char *const a[] = {"d3d12", "icuuc", "icuin", "icu", "authz", "ncrypt", "wldap32", "uxtheme", "dwmapi", "imm32", "powrprof", "dbghelp", "sensapi", "wtsapi32", "cfgmgr32", "setupapi", "api-ms-win-core-winrt-error-l1-1-1"};
	size_t l = strcspn(dll, ".");
	for (size_t i = 0; i < sizeof a / sizeof *a; i++) if (strlen(a[i]) == l && !strncasecmp(dll, a[i], l)) return true;
	return false;
}
PeFacts pe_facts;
static int ntls;
extern const WinFn __start_winfn[], __stop_winfn[];

static double ms_now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1e3 + t.tv_nsec / 1e6; }
static uint16_t r16(const uint8_t *p) { uint16_t v; memcpy(&v, p, 2); return v; }
static uint32_t r32(const uint8_t *p) { uint32_t v; memcpy(&v, p, 4); return v; }
static uint64_t r64(const uint8_t *p) { uint64_t v; memcpy(&v, p, 8); return v; }
static uintptr_t rp(const uint8_t *p) { uintptr_t v; memcpy(&v, p, sizeof v); return v; } // un pointeur de l'image
#define PTR ((uint32_t)sizeof(void *))

void *rva(const Module *m, uint32_t off, uint32_t len) { return off < m->size && len <= m->size - off ? m->base + off : NULL; }
static const char *rva_str(const Module *m, uint32_t off) { // chaine terminee dans l'image
	const char *s = rva(m, off, 1);
	return s && memchr(s, 0, m->size - off) ? s : NULL;
}
Module *module_at(const void *a) {
	for (Module *m = modules; m; m = m->next) if ((const uint8_t *)a >= m->base && (const uint8_t *)a < m->base + m->size) return m;
	return NULL;
}

// --- fonctions fournies par la passerelle ----------------------------------------
// Table de hachage deja remplie dans l'executable (outils/index.c) : rien a trier au demarrage, une ou deux cases lues par nom.
static const uint32_t index_vide[INDEX] __attribute__((used, section("winidx"))) = {0};
extern const uint32_t __start_winidx[]; // lue par ce nom : le compilateur, lui, croit la table vide
void *builtin(const char *name) {
	uint32_t h = nom_hache(name);
	for (uint32_t i = h, v; (v = __start_winidx[i % INDEX]); i++)
		if (!((v ^ h) >> 16)) { const WinFn *f = __start_winfn + (v & 0xffff) - 1; if (!strcmp(f->name, name)) return f->fn; }
	return NULL;
}
bool is_system_dll(const char *n) {
	static const char *const sys[] = {"kernel32", "kernelbase", "ntdll", "user32", "gdi32", "advapi32", "shell32", "comctl32", "comdlg32", "msvcrt", "ucrtbase", "ole32", "oleaut32", "shlwapi", "ws2_32", "wsock32", "version", "winmm", "bcrypt", "crypt32", "imm32", "uxtheme", "dwmapi", "psapi", "userenv", "iphlpapi", "secur32", "powrprof", "setupapi", "winspool", "shcore", "normaliz", "wldap32", "bcryptprimitives", "dbghelp", "rpcrt4", "netapi32", "mpr", "wininet", "winhttp", "mswsock", "d3d9", "d3d10", "d3d10_1", "d3d10core", "d3d11", "d2d1", "dwrite", "wtsapi32", "msimg32", "riched20", "riched32", "msftedit", "shfolder", "dxgi", "opengl32", "ddraw", "dinput8", "xinput1_4", "xinput1_3", "xinput1_2", "xinput1_1", "xinput9_1_0", "dsound", "xaudio2_7", "xaudio2_8", "xaudio2_9", "xaudio2_9redist", "x3daudio1_7", "mmdevapi", "avrt", "mscoree", "windowscodecs", "combase", "dnsapi", "wintrust", "msi", "cabinet", "cfgmgr32", "sensapi"};
	if (!strncasecmp(n, "api-ms-", 7) || !strncasecmp(n, "ext-ms-", 7)) return true;
	size_t l = strcspn(n, ".");
	for (size_t i = 0; i < sizeof sys / sizeof *sys; i++) if (strlen(sys[i]) == l && !strncasecmp(n, sys[i], l)) return true;
	return false;
}

// Fonction absente : un talon qui dit son nom a l'appel et renvoie 0.
#ifdef __i386__
// stdcall : le talon doit retirer de la pile autant d'octets que la vraie fonction (table pop32.h).
#include "pop32.h"
static int pop_of(const char *name) { // -1 : inconnu
	int lo = 0, hi = (int)(sizeof pop32 / sizeof *pop32) - 1;
	while (name && lo <= hi) {
		int mid = (lo + hi) / 2, c = strcmp(name, pop32[mid].name);
		if (!c) return pop32[mid].pop;
		if (c < 0) hi = mid - 1; else lo = mid + 1;
	}
	return -1;
}
#endif
static WINAPI uint32_t missing(const char *name, int fatal) {
	static const char *seen[64];
	static int n;
	int i = 0;
	while (i < n && seen[i] != name) i++;
	if (i == n) { fprintf(stderr, "passerelle : fonction Windows absente appelee : %s\n", name); if (n < 64) seen[n++] = name; }
	if (fatal) { // on ne sait pas combien d'arguments retirer : continuer casserait la pile
		char m[300];
		snprintf(m, sizeof m, "Ce programme a besoin d'une fonction Windows absente (%s).", name);
		message_fatal("Le programme s'est arrete", m);
		w_ExitProcess(1);
	}
	if (teb()) SETERR(120);
	return 0;
}
static void *stub(const char *dll, const char *name, int ord) {
	static uint8_t *page;
	static int used;
	static struct { char *s; void *t; } *all;
	static int nall;
	char full[256];
	if (name) snprintf(full, sizeof full, "%s!%s", dll, name);
	else snprintf(full, sizeof full, "%s!#%d", dll, ord);
	for (int i = 0; i < nall; i++) if (!strcmp(all[i].s, full)) return all[i].t;
	if (!page || used + 24 > 4096) {
		page = mmap(NULL, 4096, PROT_READ | PROT_WRITE | (pe_analyse ? 0 : PROT_EXEC), MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
		if (page == MAP_FAILED) abort();
		used = 0;
	}
	uint8_t *t = page + used;
	used += 24;
	nmissing++;
	char *first = accessory(dll) ? first_optional : first_missing;
	if (!*first) snprintf(first, sizeof first_missing, "%s", full);
	char *s = strdup(full);
	void *h = (void *)&missing;
#ifdef __i386__
	int pop = pop_of(name);
	uint16_t p16 = pop < 0 ? 0 : pop;
	t[0] = 0x6a; t[1] = pop < 0;                         // push fatal
	t[2] = 0x68; memcpy(t + 3, &s, 4);                   // push nom
	t[7] = 0xb8; memcpy(t + 8, &h, 4);                   // mov eax, missing (stdcall : retire les deux)
	t[12] = 0xff; t[13] = 0xd0;                          // call eax
	t[14] = 0xc2; memcpy(t + 15, &p16, 2);               // ret pop
#else
	memcpy(t, "\x48\xb9", 2); memcpy(t + 2, &s, 8);      // mov rcx, nom
	memcpy(t + 10, "\x48\xb8", 2); memcpy(t + 12, &h, 8); // mov rax, missing
	memcpy(t + 20, "\x31\xd2\xff\xe0", 4);                // xor edx, edx ; jmp rax
#endif
	all = realloc(all, (nall + 1) * sizeof *all);
	all[nall].s = s; all[nall++].t = t;
	if (getenv("PASSERELLE_ABSENTS")) fprintf(stderr, "absent : %s\n", full);
	return t;
}

// --- exports ----------------------------------------------------------------------
static void *export_at(Module *m, const char *name, int ordinal, int depth) {
	uint32_t va = m->dir[0].va, sz = m->dir[0].size;
	const uint8_t *e = rva(m, va, 40);
	if (!va || !e || depth > 8) return NULL;
	uint32_t base = r32(e + 16), nf = r32(e + 20), nn = r32(e + 24);
	if (nf > 65536 || nn > 65536) return NULL;
	const uint8_t *funcs = rva(m, r32(e + 28), nf * 4), *names = rva(m, r32(e + 32), nn * 4), *ords = rva(m, r32(e + 36), nn * 2);
	if (!funcs) return NULL;
	uint32_t idx = ~0u;
	if (name) {
		if (!names || !ords) return NULL;
		int lo = 0, hi = (int)nn - 1;
		while (lo <= hi) {
			int mid = (lo + hi) / 2;
			const char *s = rva_str(m, r32(names + 4 * mid));
			if (!s) return NULL;
			int c = strcmp(name, s);
			if (!c) { idx = r16(ords + 2 * mid); break; }
			if (c < 0) hi = mid - 1; else lo = mid + 1;
		}
	} else idx = (uint32_t)ordinal - base;
	if (idx >= nf) return NULL;
	uint32_t f = r32(funcs + 4 * idx);
	if (!f) return NULL;
	if (f >= va && f < va + sz) { // redirection "DLL.fonction"
		const char *s = rva_str(m, f), *dot = s ? strrchr(s, '.') : NULL;
		if (!dot || dot - s > 58) return NULL;
		char d[64];
		snprintf(d, sizeof d, "%.*s.dll", (int)(dot - s), s);
		return dot[1] == '#' ? resolve(d, NULL, atoi(dot + 2)) : resolve(d, dot + 1, 0);
	}
	return rva(m, f, 1);
}
void *pe_export(Module *m, const char *name, int ordinal) { return export_at(m, name, ordinal, 0); }

// Analyse d'un fichier non fiable : tout est ouvert avant d'abandonner les droits, plus rien apres.
bool pe_sealed;
static struct { char *path; int fd; size_t size; } given[256];
static int ngiven;
int pe_give(const char *path) {
	struct stat st;
	int fd = ngiven < 256 ? open(path, O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK) : -1;
	if (fd < 0 || fstat(fd, &st) || !S_ISREG(st.st_mode)) { if (fd >= 0) close(fd); return -1; }
	given[ngiven].path = strdup(path); given[ngiven].size = st.st_size;
	return given[ngiven++].fd = fd;
}
void pe_give_dlls(const char *exe) { // les DLL livrees a cote du programme
	char dir[4096], path[4400];
	snprintf(dir, sizeof dir, "%s", exe);
	char *sl = strrchr(dir, '/');
	if (!sl) return;
	*sl = 0;
	DIR *d = opendir(*dir ? dir : "/");
	if (!d) return;
	for (struct dirent *e; (e = readdir(d));) {
		size_t n = strlen(e->d_name);
		if (n > 4 && !strcasecmp(e->d_name + n - 4, ".dll")) { snprintf(path, sizeof path, "%s/%s", dir, e->d_name); pe_give(path); }
	}
	closedir(d);
}
static int source(const char *path, size_t *size) {
	if (pe_sealed) {
		for (int i = 0; i < ngiven; i++) if (!strcmp(given[i].path, path)) { *size = given[i].size; return given[i].fd; }
		return -1;
	}
	struct stat st;
	int fd = open(path, O_RDONLY | O_CLOEXEC);
	if (fd >= 0 && (fstat(fd, &st) || !S_ISREG(st.st_mode))) { close(fd); fd = -1; }
	if (fd >= 0) *size = st.st_size;
	return fd;
}
// Cherche un fichier sans tenir compte de la casse dans un dossier.
static bool find_file(const char *dir, const char *name, char *out, size_t n) {
	DIR *d = opendir(dir);
	if (!d) return false;
	struct dirent *e;
	bool ok = false;
	while (!ok && (e = readdir(d))) if (!strcasecmp(e->d_name, name)) { snprintf(out, n, "%s/%s", dir, e->d_name); ok = true; }
	closedir(d);
	return ok;
}
static Module *dll_by_name(const char *dll) {
	for (Module *m = modules; m; m = m->next) if (!strcasecmp(m->name, dll)) return m;
	if (strchr(dll, '/') || strchr(dll, '\\') || !exe_module) return NULL;
	char dir[1024], path[1300], err[200];
	snprintf(dir, sizeof dir, "%s", exe_module->path);
	char *sl = strrchr(dir, '/');
	if (sl) *sl = 0;
	if (pe_sealed) {
		*path = 0;
		for (int i = 0; i < ngiven && !*path; i++) { const char *b = strrchr(given[i].path, '/'); if (b && !strcasecmp(b + 1, dll)) snprintf(path, sizeof path, "%s", given[i].path); }
		if (!*path) return NULL;
	} else if (!find_file(sl ? dir : ".", dll, path, sizeof path)) return NULL;
	Module *m = pe_load(path, true, err, sizeof err);
	if (!m) fprintf(stderr, "passerelle : %s : %s\n", path, err);
	return m;
}
void *resolve(const char *dll, const char *name, int ordinal) {
	static char vue[64]; // les imports arrivent DLL par DLL
	static bool vue_sys;
	if (strcmp(vue, dll)) { vue_sys = is_system_dll(dll); snprintf(vue, sizeof vue, "%s", dll); }
	bool sys = strlen(dll) < sizeof vue ? vue_sys : is_system_dll(dll);
	if (!sys) {
		Module *m = dll_by_name(dll);
		if (m) { void *f = export_at(m, name, ordinal, 0); return f ? f : stub(dll, name, ordinal); }
	}
	char tmp[32];
	if (!name) { // ordinaux des DLL systeme (ws2_32, oleaut32, comctl32)
		snprintf(tmp, sizeof tmp, "%.*s#%d", (int)strcspn(dll, "."), dll, ordinal);
		for (char *p = tmp; *p; p++) if (*p >= 'A' && *p <= 'Z') *p += 32;
		void *f = builtin(tmp);
		return f ? f : stub(dll, NULL, ordinal);
	}
	void *f = builtin(name);
	if (f) return f;
	if (!strncmp(name, "_o_", 3) && (f = builtin(name + 3))) return f; // noms prives de la bibliotheque C universelle (cdecl)
	if (!sys) { if (pe_analyse && !*first_missing && !accessory(dll)) snprintf(first_missing, sizeof first_missing, "%s", dll); static char last[64]; if (!pe_analyse && strcmp(last, dll)) { snprintf(last, sizeof last, "%s", dll); fprintf(stderr, "passerelle : DLL introuvable : %s\n", dll); } }
	return stub(dll, name, ordinal);
}

// --- chargement ----------------------------------------------------------------------
#define FAIL(...) do { snprintf(err, errn, __VA_ARGS__); goto fail; } while (0)

// Copie dans une image toute neuve (destination alignee sur une page) : les pages nulles ne sont pas touchees, elles restent
// au zero commun du noyau ; les autres sont peuplees d'un coup, sans une faute de page chacune.
static void copier(uint8_t *d, const uint8_t *s, size_t n) {
	for (size_t o = 0, debut = 0; o < n || debut < o; o += 4096) {
		size_t l = o < n ? n - o < 4096 ? n - o : 4096 : 0;
		if (l && (s[o] || memcmp(s + o, s + o + 1, l - 1))) continue;
		size_t fin = o < n ? o : n;
		if (fin > debut) {
			if (fin - debut >= 8192) madvise(d + debut, fin - debut, 23 /* MADV_POPULATE_WRITE */); // noyau ancien : refuse, sans effet
			memcpy(d + debut, s + debut, fin - debut);
		}
		debut = o + 4096;
		if (o >= n) break;
	}
}
static bool relocate(Module *m, uint64_t delta) {
	uint32_t p = m->dir[5].va, end = p + m->dir[5].size;
	if (end < p || !rva(m, p, m->dir[5].size)) return false;
	while (p + 8 <= end) {
		uint32_t page = r32(m->base + p), sz = r32(m->base + p + 4);
		if (sz < 8 || sz > end - p) return sz == 0;
		for (uint32_t i = 8; i + 2 <= sz; i += 2) {
			uint16_t e = r16(m->base + p + i);
			int type = e >> 12;
			uint64_t at = (uint64_t)page + (e & 0xfff);
			if (!type) continue;
			if (type == 10 && at + 8 <= m->size) { uint64_t v = r64(m->base + at) + delta; memcpy(m->base + at, &v, 8); }
			else if (type == 3 && at + 4 <= m->size) { uint32_t v = r32(m->base + at) + (uint32_t)delta; memcpy(m->base + at, &v, 4); }
			else return false;
		}
		p += sz;
	}
	return true;
}
static bool imports(Module *m) {
	uint32_t d = m->dir[1].va;
	if (!d) return true;
	for (int n = 0; n < 512; n++, d += 20) {
		const uint8_t *e = rva(m, d, 20);
		if (!e) return false;
		uint32_t oft = r32(e), nm = r32(e + 12), ft = r32(e + 16);
		if (!nm || !ft) return true;
		const char *dll = rva_str(m, nm);
		if (!dll || strlen(dll) > 60) return false;
		uint32_t look = oft ? oft : ft;
		for (int i = 0; i < 16384; i++, look += PTR, ft += PTR) {
			const uint8_t *l = rva(m, look, PTR);
			uint8_t *slot = rva(m, ft, PTR);
			if (!l || !slot) return false;
			uintptr_t v = rp(l);
			if (!v) break;
			void *f;
			if (v >> (PTR * 8 - 1)) f = resolve(dll, NULL, v & 0xffff);
			else {
				const char *s = v < m->size ? rva_str(m, (uint32_t)v + 2) : NULL;
				if (!s) return false;
				f = resolve(dll, s, 0);
			}
			memcpy(slot, &f, PTR);
		}
	}
	return false;
}

Module *pe_load(const char *path, bool dll, char *err, size_t errn) {
	double t0 = ms_now();
	Module *m = NULL;
	const uint8_t *f = MAP_FAILED;
	size_t fsz = 0;
	int fd = source(path, &fsz);
	if (fd < 0) FAIL("fichier illisible");
	if (fsz < 64 || fsz > 1u << 30) FAIL("ce n'est pas un programme Windows");
	f = mmap(NULL, fsz, PROT_READ, MAP_PRIVATE, fd, 0);
	if (f == MAP_FAILED) FAIL("lecture impossible");
	if (r32(f) == 0xe011cfd0) FAIL("ce fichier est un paquet .msi, pas un programme : il s'installe avec msiexec");
	if (r16(f) != 0x5a4d) FAIL("ce n'est pas un programme Windows");
	uint32_t pe = r32(f + 0x3c);
	if (pe > fsz || fsz - pe < 24 + 112 || r32(f + pe) != 0x4550) FAIL("en-tete de programme invalide");
	const uint8_t *coff = f + pe + 4, *opt = coff + 20;
	uint16_t machine = r16(coff), nsec = r16(coff + 2), optsz = r16(coff + 16), flags = r16(coff + 18);
	bool is32 = r16(opt) == 0x10b;
	uint32_t od = is32 ? 96 : 112; // debut des repertoires
	if ((!is32 && r16(opt) != 0x20b) || optsz < od || optsz > fsz - pe - 24) FAIL("en-tete de programme invalide");
	uint32_t ndir = r32(opt + od - 4);
	if (ndir > 16) ndir = 16;
	if (od + ndir * 8 > optsz) FAIL("en-tete de programme invalide");
	bool net = ndir > 14 && r32(opt + od + 14 * 8);
	pe_facts = (PeFacts){true, machine, is32 ? 32 : 64, r16(opt + 68), net};
	if (!pe_analyse) {
		if (net) FAIL("les programmes .NET ne sont pas pris en charge");
		if (PTR == 8 && (machine != 0x8664 || is32)) FAIL("ce programme n'est pas pour processeur x86-64 (32 bits, ARM ou autre)");
		if (PTR == 4 && (machine != 0x14c || !is32)) FAIL("ce programme n'est pas un programme x86 32 bits");
		if (r16(opt + 68) == 1) FAIL("les pilotes Windows ne sont pas pris en charge");
	}
	uint32_t salign = r32(opt + 32), size = r32(opt + 56), hsize = r32(opt + 60), entry = r32(opt + 16);
	uint64_t pref = is32 ? r32(opt + 28) : r64(opt + 24);
	if (salign < 4096 || salign > 1u << 24 || salign & (salign - 1)) FAIL("alignement de sections non pris en charge (programme compresse ou pilote)");
	if (!size || size > 1u << 30 || hsize > size || hsize > fsz || !nsec || nsec > 96 || entry >= size) FAIL("en-tete de programme invalide");
	const uint8_t *sec = opt + optsz;
	if ((size_t)(sec - f) + (size_t)nsec * 40 > fsz) FAIL("table des sections tronquee");

	m = calloc(1, sizeof *m);
	m->size = (size + 4095) & ~4095u; m->entry = entry; m->nsec = nsec; m->dll = dll; m->tls_index = -1;
	m->gui = r16(opt + 68) == 2;
	for (uint32_t i = 0; i < ndir; i++) { m->dir[i].va = r32(opt + od + 8 * i); m->dir[i].size = r32(opt + od + 4 + 8 * i); }
	const char *sl = strrchr(path, '/');
	snprintf(m->name, sizeof m->name, "%.63s", sl ? sl + 1 : path);
	snprintf(m->path, sizeof m->path, "%s", path);

	// Adresse preferee d'abord : aucune relocalisation a faire.
	void *want = (void *)(uintptr_t)pref;
	m->base = MAP_FAILED;
	uint64_t relogee = 0;
	int commun = pe_analyse ? -1 : img_pour(fd, m->size, &relogee); // image deja mise en page, partagee (cache_pe.c)
	if (commun >= 0 && relogee) { // deja relogee pour cette adresse : la prendre, sinon se passer de l'image
		m->base = mmap((void *)(uintptr_t)relogee, m->size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0);
		if (m->base != (void *)(uintptr_t)relogee) { if (m->base != MAP_FAILED) munmap(m->base, m->size); m->base = MAP_FAILED; commun = -1; relogee = 0; }
	}
	if (m->base == MAP_FAILED && !pe_analyse && pref >= 0x10000 && pref < 0x7f0000000000ull && !(pref & 0xffff) && !getenv("PASSERELLE_RELOC"))
		m->base = mmap(want, m->size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0);
	if (!relogee && m->base != MAP_FAILED && m->base != want) { munmap(m->base, m->size); m->base = MAP_FAILED; }
	if (m->base == MAP_FAILED) {
		if (flags & 1 && !pe_analyse) FAIL("adresse de chargement occupee et programme non relogeable");
		m->base = mmap(NULL, m->size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
		if (m->base == MAP_FAILED) FAIL("memoire insuffisante");
	}
	memcpy(m->base, f, hsize);
	uint32_t prev_end = (hsize + salign - 1) & ~(salign - 1);
	for (int i = 0; i < nsec; i++) {
		const uint8_t *s = sec + 40 * i;
		uint32_t vs = r32(s + 8), va = r32(s + 12), rs = r32(s + 16), rp = r32(s + 20), ch = r32(s + 36);
		if (!vs) vs = rs;
		if (va < prev_end || va & (salign - 1) || va > m->size || vs > m->size - va) FAIL("sections incoherentes");
		prev_end = va + ((vs + salign - 1) & ~(salign - 1));
		if (rs > vs) rs = vs;
		if (ch & 0x80 && !rp) rs = 0;
		if (rs && (rp > fsz || rs > fsz - rp)) FAIL("programme tronque (section hors du fichier)");
		if (commun >= 0 && rs) {
			if (mmap(m->base + va, (rs + 4095) & ~4095u, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_FIXED, commun, va) != MAP_FAILED) continue;
			if (relogee) FAIL("projection impossible"); // une copie du fichier ne serait pas relogee
		}
		if (rs >= 16384 && !(rp & 4095)) { // section alignee : le fichier est projete, rien n'est recopie
			if (mmap(m->base + va, rs & ~4095u, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_FIXED, fd, rp) == MAP_FAILED) FAIL("projection impossible");
			copier(m->base + va + (rs & ~4095u), f + rp + (rs & ~4095u), rs & 4095);
		} else if (rs) copier(m->base + va, f + rp, rs);
	}
	double t1 = ms_now();
	uint64_t delta = (uint64_t)(uintptr_t)m->base - (relogee ? relogee : pref);
	if (delta && !pe_analyse) {
		if (!m->dir[5].va && flags & 1) FAIL("programme non relogeable");
		if (m->dir[5].va && !relocate(m, delta)) FAIL("relocalisations invalides");
	}
	double t2 = ms_now();
	Module **end = &modules;
	while (*end) end = &(*end)->next;
	*end = m; // visible avant les imports : les cycles entre DLL s'arretent la
	if (!dll) exe_module = m;
	if (pe_analyse && (is32 != (PTR == 4) || machine != (PTR == 4 ? 0x14c : 0x8664) || net)) m->dir[1].va = 0; // rien a resoudre : deja refuse
	if (m->dir[9].va && !pe_analyse) {
		if (!rva(m, m->dir[9].va, 4 * PTR + 8) || ntls >= 64) FAIL("donnees TLS invalides");
		m->tls_index = ntls++;
		uintptr_t idx = rp(m->base + m->dir[9].va + 2 * PTR) - (uintptr_t)m->base;
		if (idx < m->size && idx + 4 <= m->size) memcpy(m->base + idx, &m->tls_index, 4);
	}
	if (!imports(m)) FAIL("table des imports invalide");
	double t3 = ms_now();
	// Protections definitives : jamais plus que ce que la section demande. A l'analyse, rien n'est executable.
	if (pe_analyse) nsec = 0;
	mprotect(m->base, (hsize + 4095) & ~4095u, PROT_READ);
	for (int i = 0; i < nsec; i++) {
		const uint8_t *s = sec + 40 * i;
		uint32_t vs = r32(s + 8), va = r32(s + 12), ch = r32(s + 36);
		if (!vs) vs = r32(s + 16);
		int p = PROT_READ | (ch & 0x80000000u ? PROT_WRITE : 0) | (ch & 0x20000000u ? PROT_EXEC : 0);
		if (vs) mprotect(m->base + va, (vs + 4095) & ~4095u, p);
	}
	if (mesure) fprintf(stderr, "mesure : %s image %u Kio, projection %.3f ms, relocalisations %.3f ms (%s), imports %.3f ms, total %.3f ms\n",
		m->name, m->size / 1024, t1 - t0, t2 - t1, delta ? "faites" : "inutiles", t3 - t2, ms_now() - t0);
	munmap((void *)f, fsz);
	close(fd);
	return m;
fail:
	if (f != MAP_FAILED) munmap((void *)f, fsz);
	if (fd >= 0) close(fd);
	if (m) { // retire de la liste avant de liberer
		for (Module **p = &modules; *p; p = &(*p)->next) if (*p == m) { *p = m->next; break; }
		if (exe_module == m) exe_module = NULL;
		if (m->base && m->base != MAP_FAILED) munmap(m->base, m->size);
		free(m);
	}
	return NULL;
}

// --- TLS et points d'entree --------------------------------------------------------
static void tls_alloc(Module *m) {
	const uint8_t *d = m->base + m->dir[9].va;
	uintptr_t start = rp(d) - (uintptr_t)m->base, stop = rp(d + PTR) - (uintptr_t)m->base;
	uint32_t zero = r32(d + 4 * PTR);
	if (start > stop || stop > m->size || zero > 1 << 24) return;
	uint8_t *blk = aligned_alloc(64, (stop - start + zero + 127) & ~63ull);
	memset(blk, 0, stop - start + zero + 64);
	memcpy(blk, m->base + start, stop - start);
	teb()->tls[m->tls_index] = blk;
}
void tls_thread_init(void) {
	for (Module *m = modules; m; m = m->next) if (m->tls_index >= 0) tls_alloc(m);
}
static void callbacks(Module *m, int reason) {
	if (m->tls_index >= 0) {
		uintptr_t at = rp(m->base + m->dir[9].va + 3 * PTR) - (uintptr_t)m->base;
		for (int i = 0; i < 64 && at && at < m->size && at + PTR <= m->size; i++, at += PTR) {
			void (WINAPI *cb)(void *, uint32_t, void *) = (void *)rp(m->base + at);
			if (!cb) break;
			if (module_at((void *)cb)) cb(m->base, reason, NULL);
		}
	}
	if (m->dll && m->entry) {
		int (WINAPI *dllmain)(void *, uint32_t, void *) = (void *)(m->base + m->entry);
		if (!dllmain(m->base, reason, reason == 1 || reason == 0 ? (void *)1 : NULL) && reason == 1)
			fprintf(stderr, "passerelle : l'initialisation de %s a echoue\n", m->name);
	}
}
static void attach(Module *m) {
	if (!m || m->attached) return;
	m->attached = true;
	if (m->tls_index >= 0 && !teb()->tls[m->tls_index]) tls_alloc(m);
	callbacks(m, 1);
}
void pe_attach(Module *m) { // les dependances (chargees apres) d'abord
	if (m->next) pe_attach(m->next);
	attach(m);
}
void pe_notify(int reason) { for (Module *m = modules; m; m = m->next) if (m->attached) callbacks(m, reason); }
