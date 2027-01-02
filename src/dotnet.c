// Programmes .NET : code intermediaire, pas de code Windows a executer. On les confie au moteur libre du SSD
// (.NET ou Mono, paquets Alpine signes, installes par le Magasin dans /data/magasin/dotnet), dans le meme bac
// a sable que les autres .exe. Voir COMPATIBILITE.md, partie .NET.
#include "noyau.h"
#include "dotnet.h"
#include "droits.h"
#include <dirent.h>
#include <poll.h>
#include <signal.h>
#include <sys/mount.h>
#include <sys/prctl.h>
#include <sys/syscall.h>
#include <sys/wait.h>
#include <time.h>
#include <zlib.h>

int bac_enferme(bool child, const char *exe, int argc, char **argv, const char *racine);
int bac_analyse(void);
extern const char chemins_so[] __attribute__((weak)), chemins_so_fin[] __attribute__((weak)); // preload/chemins.c

#define RACINE "/data/magasin/dotnet"
#define MOTEUR 10 // version majeure installee par le Magasin
static const uint8_t SIGNATURE[32] = {0x8b,0x12,0x02,0xb9,0x6a,0x61,0x20,0x38,0x72,0x7b,0x93,0x02,0x14,0xd7,0xa0,0x32,0x13,0xf5,0xb9,0xe6,0xef,0xae,0x33,0x18,0xee,0x3b,0x2d,0xce,0x24,0xb3,0x6a,0xae};
const char *dn_racine(void) { return getenv("PASSERELLE_DOTNET") ?: RACINE; }
static uint16_t r16(const uint8_t *p) { return p[0] | p[1] << 8; }
static uint32_t r32(const uint8_t *p) { return r16(p) | (uint32_t)r16(p + 2) << 16; }
static uint64_t r64(const uint8_t *p) { return r32(p) | (uint64_t)r32(p + 4) << 32; }

// --- lecture de l'en-tete : tout est borne, le fichier n'est pas fiable ----------------------------
typedef struct { size_t cor; bool pe, gui, is32; } Tete; // cor : position de l'en-tete .NET, 0 si aucun
static Tete tete(const uint8_t *f, size_t n) {
	Tete t = {0};
	if (n < 512 || r16(f) != 0x5a4d) return t;
	size_t pe = r32(f + 0x3c);
	if (pe > n || n - pe < 24 + 112 || r32(f + pe) != 0x4550) return t;
	const uint8_t *coff = f + pe + 4, *opt = coff + 20;
	size_t nsec = r16(coff + 2), osz = r16(coff + 16);
	t.is32 = r16(opt) == 0x10b;
	size_t od = t.is32 ? 96 : 112;
	if (osz < od || osz > n - pe - 24) return t;
	t.pe = true;
	t.gui = r16(opt + 68) == 2;
	if (r32(opt + od - 4) <= 14 || od + 15 * 8 > osz) return t;
	uint32_t va = r32(opt + od + 14 * 8);
	if (!va) return t;
	const uint8_t *s = opt + osz;
	for (size_t i = 0; i < nsec && i < 96 && (size_t)(s - f) + (i + 1) * 40 <= n; i++) {
		uint32_t v = r32(s + i * 40 + 12), sz = r32(s + i * 40 + 16), raw = r32(s + i * 40 + 20);
		if (va >= v && va - v < sz && (size_t)raw + (va - v) + 72 <= n) { t.cor = (size_t)raw + (va - v); break; }
	}
	return t;
}
static bool nom(const uint8_t *f, size_t n, const char *s) { // chaine entiere du tas des noms .NET
	char b[96];
	int k = snprintf(b + 1, sizeof b - 1, "%s", s);
	b[0] = 0;
	return memmem(f, n, b, k + 2) != NULL;
}
static void version_cible(const uint8_t *f, size_t n, const char *cle, char *out, size_t max) {
	const uint8_t *p = memmem(f, n, cle, strlen(cle));
	out[0] = 0;
	if (!p) return;
	p += strlen(cle);
	size_t k = 0;
	while (k + 1 < max && p + k < f + n && ((p[k] >= '0' && p[k] <= '9') || p[k] == '.')) out[k] = p[k], k++;
	out[k] = 0;
}
// Position de l'en-tete d'un programme .NET regroupe en un seul fichier (PublishSingleFile), 0 sinon.
static uint64_t regroupe(const uint8_t *f, size_t n) {
	const uint8_t *p = memmem(f, n, SIGNATURE, sizeof SIGNATURE);
	if (!p || p - f < 8) return 0;
	uint64_t at = r64(p - 8);
	return at && at < n ? at : 0;
}

// « Microsoft.NETCore.App » + version, dans un runtimeconfig.json (quelques Ko, ecrit par le SDK).
static void lit_config(const char *cfg, DotNet *d) {
	static const char *const noms[] = {"Microsoft.NETCore.App", "Microsoft.AspNetCore.App", "Microsoft.WindowsDesktop.App"};
	d->autonome = strstr(cfg, "\"includedFrameworks\"") != NULL;
	for (int i = 0; i < 3; i++) {
		char cle[64];
		snprintf(cle, sizeof cle, "\"%s\"", noms[i]);
		const char *p = strstr(cfg, cle);
		if (!p) continue;
		const char *v = strstr(p, "\"version\"");
		if (v) v = strchr(v + 9, '"');
		if (v) { int m = atoi(v + 1); if (m > d->majeur) { d->majeur = m; snprintf(d->version, sizeof d->version, "%.*s", (int)strcspn(v + 1, "\""), v + 1); } }
		if (i == 1) d->aspnet = true;
		if (i == 2) d->bureau_windows = true;
	}
}

// Ce que le programme demande. f : le .exe ; app : la DLL .NET s'il s'agit d'un lanceur (ou NULL) ; cfg : son runtimeconfig.
void dn_decrit(const uint8_t *f, size_t n, const uint8_t *app, size_t na, const char *cfg, DotNet *d) {
	Tete t = tete(f, n);
	d->fenetre = t.gui;
	snprintf(d->bits, sizeof d->bits, "%s", t.is32 ? "32" : "64");
	const uint8_t *code = f;
	size_t nc = n;
	if (d->genre == DN_CADRE) {
		uint32_t fl = r32(f + t.cor + 16);
		if (!(fl & 1)) d->refus = "Programme mélangé (C++/CLI) : il contient du code machine Windows.";
		if (t.is32) snprintf(d->bits, sizeof d->bits, "%s", (fl & 2) && !(fl & 0x20000) ? "32" : "tous");
		char v[16];
		version_cible(f, n, ".NETCoreApp,Version=v", v, sizeof v);
		if (*v) { d->genre = DN_MODERNE; snprintf(d->version, sizeof d->version, "%s", v); d->majeur = atoi(v); }
		else {
			version_cible(f, n, ".NETFramework,Version=v", v, sizeof v);
			const uint8_t *m = memmem(f, n, "BSJB", 4); // racine des metadonnees : version du moteur demande
			if (!*v && m && f + n - m > 20) snprintf(v, sizeof v, "%.*s", 3, (const char *)m + 17);
			snprintf(d->version, sizeof d->version, "%s", *v ? v : "4");
		}
	} else if (app) code = app, nc = na;
	if (cfg) lit_config(cfg, d);
	d->formulaires = nom(code, nc, "System.Windows.Forms");
	d->wpf = nom(code, nc, "PresentationFramework") || nom(code, nc, "PresentationCore");
	d->registre = d->genre == DN_CADRE && (nom(code, nc, "RegistryKey") || nom(code, nc, "Registry"));
	d->natif = nom(code, nc, "kernel32.dll") || nom(code, nc, "user32.dll") || nom(code, nc, "kernel32") || nom(code, nc, "user32") || nom(code, nc, "gdi32.dll") || nom(code, nc, "advapi32.dll");
	static const char *const mono_seul[] = {"System.Configuration", "System.Web", "System.Runtime.Remoting", "System.Data", "System.ServiceProcess", "System.Drawing", "System.Management"};
	for (size_t i = 0; i < sizeof mono_seul / sizeof *mono_seul; i++) d->ancien |= nom(code, nc, mono_seul[i]);
	if (d->wpf) d->refus = "Interface WPF : hors de portée sur BeretOS (elle repose sur le moteur graphique de Windows).";
	else if (d->genre != DN_CADRE && (d->formulaires || d->bureau_windows)) d->refus = "Fenêtres .NET moderne (WinForms ou WPF de .NET 5 et suivants) : pas encore prises en charge. Seules les fenêtres du .NET Framework le sont.";
	else if (d->majeur > MOTEUR) d->refus = "Ce programme demande un .NET plus récent que celui de BeretOS (10).";
	d->composant = d->genre == DN_CADRE && d->formulaires ? "dotnet-fenetres" : d->registre ? "dotnet-mono" : d->aspnet ? "aspnet" : "dotnet";
}

static void lit_fichier(const char *path, char *b, size_t max) {
	int fd = open(path, O_RDONLY | O_CLOEXEC | O_NONBLOCK);
	ssize_t n = 0, r;
	while (fd >= 0 && n < (ssize_t)max - 1 && (r = read(fd, b + n, max - 1 - n)) > 0) n += r;
	b[n] = 0;
	if (fd >= 0) close(fd);
}
// Ouvre le programme (et ses voisins s'il s'agit d'un lanceur). Le contenu n'est interprete que par dn_decrit.
bool dn_ouvre(const char *exe, DotFichiers *o) {
	memset(o, 0, sizeof *o);
	o->fd = o->fd_app = -1;
	o->fd = open(exe, O_RDONLY | O_CLOEXEC | O_NONBLOCK);
	struct stat st;
	if (o->fd < 0 || fstat(o->fd, &st) || !S_ISREG(st.st_mode) || st.st_size < 512 || st.st_size > 1 << 30) goto non;
	o->n = st.st_size;
	o->f = mmap(NULL, o->n, PROT_READ, MAP_PRIVATE, o->fd, 0);
	if (o->f == MAP_FAILED) goto non;
	Tete t = tete(o->f, o->n);
	if (!t.pe) goto non;
	if (t.cor) { o->genre = DN_CADRE; return true; }
	char tige[4096];
	size_t k = strlen(exe);
	if (k < 5 || k > sizeof tige - 32 || strcasecmp(exe + k - 4, ".exe")) goto non;
	snprintf(tige, sizeof tige, "%.*s", (int)k - 4, exe);
	snprintf(o->dll, sizeof o->dll, "%s.dll", tige);
	snprintf(o->cfg, sizeof o->cfg, "%s.runtimeconfig.json", tige);
	if (!access(o->cfg, R_OK) && !access(o->dll, R_OK)) {
		o->genre = DN_MODERNE;
		o->fd_app = open(o->dll, O_RDONLY | O_CLOEXEC | O_NONBLOCK);
		lit_fichier(o->cfg, o->config, sizeof o->config); // lu tout de suite : le bac a sable ferme les descripteurs
		if (o->fd_app >= 0 && !fstat(o->fd_app, &st) && S_ISREG(st.st_mode) && st.st_size < 1 << 30) {
			o->na = st.st_size;
			o->app = mmap(NULL, o->na, PROT_READ, MAP_PRIVATE, o->fd_app, 0);
			if (o->app == MAP_FAILED) o->app = NULL, o->na = 0;
		}
		return true;
	}
	if (regroupe(o->f, o->n)) { o->genre = DN_REGROUPE; return true; }
non:
	if (o->f && o->f != MAP_FAILED) munmap((void *)o->f, o->n);
	if (o->fd >= 0) close(o->fd);
	return false;
}
// Sans rien ecrire ni ouvrir : appelable derriere le filtre de l'analyse.
void dn_lit(const DotFichiers *o, DotNet *d) {
	static char cfg[65536];
	memset(d, 0, sizeof *d);
	d->genre = o->genre;
	const uint8_t *app = o->app;
	size_t na = o->na;
	snprintf(cfg, sizeof cfg, "%s", o->genre == DN_MODERNE ? o->config : "");
	if (o->genre == DN_REGROUPE) { // le runtimeconfig est dans le fichier, au decalage annonce par l'en-tete
		const uint8_t *p = o->f + regroupe(o->f, o->n), *end = o->f + o->n;
		if (end - p > 14 && (r32(p) >= 2)) {
			p += 12;
			p += 1 + *p; // identifiant du paquet
			if (end - p > 32) {
				uint64_t off = r64(p + 16), sz = r64(p + 24);
				if (off < o->n && sz < sizeof cfg && sz <= o->n - off) { memcpy(cfg, o->f + off, sz); cfg[sz] = 0; }
			}
		}
		app = o->f, na = o->n;
	}
	dn_decrit(o->f, o->n, app, na, *cfg ? cfg : NULL, d);
}
bool dn_present(const char *composant) {
	static const char *const f[][2] = {{"dotnet", "/usr/bin/dotnet"}, {"aspnet", "/usr/lib/dotnet/shared/Microsoft.AspNetCore.App"}, {"dotnet-fenetres", "/usr/bin/xwayland-satellite"}, {"dotnet-mono", "/usr/bin/mono-sgen"}};
	for (int i = 0; i < 4; i++) if (!strcmp(f[i][0], composant)) {
		char p[512];
		snprintf(p, sizeof p, "%s%s", dn_racine(), f[i][1]);
		struct stat st;
		return !lstat(p, &st);
	}
	return false;
}
static const char *titre(const char *composant) {
	return !strcmp(composant, "dotnet-fenetres") ? ".NET pour les fenêtres" : !strcmp(composant, "dotnet-mono") ? ".NET Framework" : !strcmp(composant, "aspnet") ? "ASP.NET" : ".NET";
}

// --- retoucher les assemblages que le moteur Linux refuse ------------------------------------------
// Deux cas, tous deux avec un code intermediaire complet : « x86 seulement » (refuse par le moteur 64 bits) et
// precompile pour Windows (ReadyToRun). Renvoie vrai s'il faut retoucher ; f n'est modifie que si ecrire.
static bool adapte(uint8_t *f, size_t n, bool ecrire) {
	Tete t = tete(f, n);
	if (!t.cor) return false;
	uint32_t fl = r32(f + t.cor + 16);
	uint32_t va = r32(f + t.cor + 64); // en-tete « natif » : present dans une image ReadyToRun
	bool r2r = va && memmem(f, n, "RTR\0", 4) && !(fl & 1);
	bool x86 = t.is32 && (fl & 1) && (fl & 2) && !(fl & 0x20000);
	if (!r2r && !x86) return false;
	if (!ecrire) return true;
	uint32_t nouveau = (fl | 1) & ~2u;
	memcpy(f + t.cor + 16, &nouveau, 4);
	if (r2r) { // le code Windows est ignore (le moteur recompile) : il reste une image « code intermediaire seul »
		memset(f + t.cor + 64, 0, 8);
		uint8_t *dirs = f + r32(f + 0x3c) + 24 + (t.is32 ? 96 : 112);
		static const int windows[] = {0, 1, 3, 5, 12}; // exports, imports, exceptions, relogements, table d'adresses
		for (int i = 0; i < 5; i++) memset(dirs + 8 * windows[i], 0, 8);
	}
	return true;
}
// --- entree dans la racine du moteur (encore root, apres l'isolement) ------------------------------
// La copie retouchee est posee par-dessus l'original, dans ce seul bac a sable : le programme garde son dossier.
static void retouche(const char *path) {
	int fd = open(path, O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK);
	struct stat st;
	if (fd < 0) return;
	uint8_t *f = !fstat(fd, &st) && S_ISREG(st.st_mode) && st.st_size > 0 && st.st_size < 256 << 20 ? mmap(NULL, st.st_size, PROT_READ | PROT_WRITE, MAP_PRIVATE, fd, 0) : MAP_FAILED;
	if (f != MAP_FAILED) {
		if (adapte(f, st.st_size, true)) {
			char tmp[] = "/tmp/retouche-XXXXXX";
			int o = mkstemp(tmp);
			if (o >= 0 && write(o, f, st.st_size) == st.st_size && !fchmod(o, 0444) && !mount(tmp, path, NULL, MS_BIND, NULL))
				mount(NULL, path, NULL, MS_BIND | MS_REMOUNT | MS_RDONLY, NULL);
			if (o >= 0) { close(o); unlink(tmp); }
		}
		munmap(f, st.st_size);
	}
	close(fd);
}
int dn_entre(const char *r, const char *exe) {
	char dir[4096], p[5000], cwd[4096];
	snprintf(dir, sizeof dir, "%s", exe);
	char *s = strrchr(dir, '/');
	if (s && s != dir) *s = 0;
	retouche(exe);
	DIR *d = opendir(dir);
	int vus = 0;
	for (struct dirent *e; d && vus < 400 && (e = readdir(d));) {
		size_t k = strlen(e->d_name);
		if (k < 4 || strcasecmp(e->d_name + k - 4, ".dll")) continue;
		snprintf(p, sizeof p, "%s/%s", dir, e->d_name);
		retouche(p), vus++;
	}
	if (d) closedir(d);
	if (!getcwd(cwd, sizeof cwd)) strcpy(cwd, "/");
	if (mount(r, r, NULL, MS_BIND | MS_REC, NULL)) return -1;
	static const char *const m[] = {"/proc", "/sys", "/dev", "/run", "/tmp", "/data", "/root", "/home", "/mnt"};
	for (size_t i = 0; i < sizeof m / sizeof *m; i++) {
		snprintf(p, sizeof p, "%s%s", r, m[i]);
		if (!access(m[i], F_OK) && mount(m[i], p, NULL, MS_BIND | MS_REC, NULL)) return -1;
	}
	static const char *const etc[] = {"/etc/resolv.conf", "/etc/hosts"};
	for (int i = 0; i < 2; i++) {
		snprintf(p, sizeof p, "%s%s", r, etc[i]);
		if (!access(etc[i], F_OK) && !access(p, F_OK) && mount(etc[i], p, NULL, MS_BIND, NULL)) return -1;
	}
	// un programme hors de ces dossiers (essais) : lui aussi doit rester visible
	bool couvert = false;
	for (size_t i = 0; i < sizeof m / sizeof *m; i++) couvert |= !strncmp(dir, m[i], strlen(m[i])) && (dir[strlen(m[i])] == '/' || !dir[strlen(m[i])]);
	if (!couvert) { snprintf(p, sizeof p, "%s%s", r, dir); if (access(p, F_OK) || mount(dir, p, NULL, MS_BIND | MS_REC, NULL)) return -1; }
	snprintf(p, sizeof p, "%s/.ancien", r);
	if (chdir(r) || syscall(SYS_pivot_root, ".", ".ancien") || chdir("/") || umount2("/.ancien", MNT_DETACH)) return -1;
	if (chdir(cwd)) { if (chdir("/tmp")) {} }
	return 0;
}

// --- lancement (utilisateur 1000, dans la racine du moteur) ----------------------------------------
static void echoue(const char *fmt, const char *a) {
	fprintf(stderr, "passerelle : ");
	fprintf(stderr, fmt, a);
	fputc('\n', stderr);
	exit(126);
}
static bool ecrit(const char *path, const void *p, size_t n) {
	int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
	bool ok = fd >= 0 && write(fd, p, n) == (ssize_t)n;
	if (fd >= 0) close(fd);
	return ok;
}
static void parents(char *p) {
	for (char *s = strchr(p + 1, '/'); s; s = strchr(s + 1, '/')) { *s = 0; mkdir(p, 0700); *s = '/'; }
}
// Sort les fichiers d'un programme regroupe dans dst. Renvoie le nom de la DLL principale dans dll.
static bool deballe(const DotFichiers *o, const char *dst, char *dll, size_t ndll, const char *tige) {
	const uint8_t *f = o->f, *end = f + o->n, *p = f + regroupe(f, o->n);
	if (end - p < 14) return false;
	uint32_t maj = r32(p), nf = r32(p + 8);
	p += 12;
	p += 1 + *p;
	if (maj < 2 || end - p < 40 || nf > 2000) return false;
	p += 40;
	size_t total = 0;
	for (uint32_t i = 0; i < nf; i++) {
		if (end - p < (maj >= 6 ? 26 : 18)) return false;
		uint64_t off = r64(p), sz = r64(p + 8), csz = 0;
		p += 16;
		if (maj >= 6) csz = r64(p), p += 8;
		p++; // nature
		uint32_t len = *p++;
		if (len & 0x80) { if (p >= end) return false; len = (len & 0x7f) | *p++ << 7; }
		if (len > 400 || (size_t)(end - p) < len) return false;
		char nomf[512], chemin[1200];
		snprintf(nomf, sizeof nomf, "%.*s", (int)len, (const char *)p);
		p += len;
		for (char *s = nomf; *s; s++) if (*s == '\\') *s = '/';
		size_t utile = csz ? csz : sz;
		if (nomf[0] == '/' || strstr(nomf, "..") || off > o->n || utile > o->n - off || sz > 200u << 20 || (total += sz) > 600u << 20) return false;
		snprintf(chemin, sizeof chemin, "%s/%s", dst, nomf);
		parents(chemin);
		if (csz) {
			uint8_t *out = malloc(sz ?: 1);
			z_stream z = {.next_in = (void *)(f + off), .avail_in = csz, .next_out = out, .avail_out = sz};
			bool ok = out && inflateInit2(&z, -15) == Z_OK && inflate(&z, Z_FINISH) == Z_STREAM_END && z.total_out == sz;
			if (ok) { adapte(out, sz, true); ok = ecrit(chemin, out, sz); }
			inflateEnd(&z); free(out);
			if (!ok) return false;
		} else if (adapte((uint8_t *)f + off, sz, false)) {
			uint8_t *out = malloc(sz);
			if (!out) return false;
			memcpy(out, f + off, sz);
			adapte(out, sz, true);
			bool ok = ecrit(chemin, out, sz);
			free(out);
			if (!ok) return false;
		} else if (!ecrit(chemin, f + off, sz)) return false;
		size_t t = strlen(tige), k = strlen(nomf);
		if (k == t + 4 && !strncasecmp(nomf, tige, t) && !strcmp(nomf + t, ".dll")) snprintf(dll, ndll, "%s", chemin);
		if (k > 4 && !*dll && !strcmp(nomf + k - 4, ".dll") && !strchr(nomf, '/')) snprintf(dll, ndll, "%s", chemin);
	}
	return true;
}
// Programme « autonome » (il embarque le .NET de Windows) : dossier de liens qui ne garde que ses fichiers a lui,
// pour que le .NET de BeretOS serve a la place. Les autres fichiers (donnees) restent visibles a cote de la DLL.
static void ombre(const char *de, const char *vers) {
	static const char *const moteur[] = {"/usr/lib/dotnet/shared/Microsoft.NETCore.App", "/usr/lib/dotnet/shared/Microsoft.AspNetCore.App"};
	char base[2][400] = {"", ""};
	for (int i = 0; i < 2; i++) {
		DIR *d = opendir(moteur[i]);
		for (struct dirent *e; d && (e = readdir(d));) if (e->d_name[0] != '.') snprintf(base[i], sizeof base[i], "%s/%.100s", moteur[i], e->d_name);
		if (d) closedir(d);
	}
	DIR *d = opendir(de);
	for (struct dirent *e; d && (e = readdir(d));) {
		const char *n = e->d_name;
		size_t k = strlen(n);
		if (n[0] == '.' || (k > 10 && !strcmp(n + k - 10, ".deps.json")) || (k > 19 && !strcmp(n + k - 19, ".runtimeconfig.json"))) continue;
		char p[1200], l[1200];
		bool fourni = false;
		for (int i = 0; i < 2; i++) { snprintf(p, sizeof p, "%s/%s", base[i], n); fourni |= *base[i] && !access(p, F_OK); }
		if (fourni) continue;
		snprintf(p, sizeof p, "%s/%s", de, n);
		snprintf(l, sizeof l, "%s/%s", vers, n);
		if (symlink(p, l)) {}
	}
	if (d) closedir(d);
}
static pid_t fils[2]; // le moteur, l'affichage
static void passe(int sig) { for (int i = 0; i < 2; i++) if (fils[i] > 0) kill(fils[i], sig); }
static pid_t demarre(char *const *a, int out, int err) {
	pid_t p = fork();
	if (p) return p;
	prctl(PR_SET_PDEATHSIG, SIGKILL);
	if (out >= 0) dup2(out, 1);
	if (err >= 0) dup2(err, 2);
	execv(a[0], a);
	fprintf(stderr, "passerelle : %s : %s\n", a[0], strerror(errno));
	_exit(127);
}
// Les formulaires du .NET Framework (Mono) parlent X11 : xwayland-satellite (paquet Alpine) fait de chacune de leurs
// fenetres une vraie fenetre du bureau (titre, boites de dialogue, demande de fermeture WM_DELETE_WINDOW).
static bool affiche_x(void) {
	// Xwayland sans accelerateur (pas de libEGL) ni socket abstraite, visible des autres programmes.
	mkdir("/tmp/bin", 0700);
	static const char x[] = "#!/bin/sh\nexec /usr/bin/Xwayland \"$@\" -shm -nolisten local -nolisten tcp\n";
	if (!ecrit("/tmp/bin/Xwayland", x, sizeof x - 1) || chmod("/tmp/bin/Xwayland", 0700)) return false;
	mkdir("/tmp/.X11-unix", 0700);
	struct timespec t;
	clock_gettime(CLOCK_MONOTONIC, &t);
	char disp[16];
	snprintf(disp, sizeof disp, ":%d", (int)(100 + t.tv_nsec % 30000));
	int log = open("/tmp/affichage.log", O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
	if (log < 0) return false;
	char *path = strdup(getenv("PATH")), p2[512];
	snprintf(p2, sizeof p2, "/tmp/bin:%s", path);
	setenv("PATH", p2, 1); setenv("RUST_LOG", "info", 1);
	char *a[] = {"/usr/bin/xwayland-satellite", disp, NULL};
	fils[1] = demarre(a, log, log);
	setenv("PATH", path, 1); unsetenv("RUST_LOG");
	close(log);
	for (int i = 0; i < 600; i++, usleep(20000)) { // pret quand il l'ecrit ; 12 s au plus
		char b[8192];
		lit_fichier("/tmp/affichage.log", b, sizeof b);
		if (strstr(b, "Connected to Xwayland")) { setenv("DISPLAY", disp, 1); return true; }
		if (waitpid(fils[1], NULL, WNOHANG) == fils[1]) { fils[1] = 0; break; }
	}
	if (getenv("PASSERELLE_XLOG")) { char b[8192]; lit_fichier("/tmp/affichage.log", b, sizeof b); fputs(b, stderr); }
	return false;
}
// Lance le moteur, recopie ses erreurs, et dit en francais quand il a bute sur une fonction propre a Windows.
static int suit(char *const *a) {
	int tube[2];
	if (pipe(tube)) return 126;
	signal(SIGPIPE, SIG_IGN);
	for (int i = 0; i < 4; i++) { static const int s[] = {SIGINT, SIGTERM, SIGHUP, SIGQUIT}; sigaction(s[i], &(struct sigaction){.sa_handler = passe, .sa_flags = SA_RESTART}, NULL); }
	fils[0] = demarre(a, -1, tube[1]);
	close(tube[1]);
	static const char *const signes[] = {"DllNotFoundException", "EntryPointNotFoundException", "PlatformNotSupportedException", "TypeLoadException", "FileNotFoundException: Could not load file or assembly"};
	char buf[4096], queue[128] = "";
	int vu = -1, st = 0;
	bool moteur_fini = false, serveur_fini = false, force = false;
	fcntl(tube[0], F_SETFL, O_NONBLOCK);
	while (!moteur_fini) {
		struct pollfd pf = {tube[0], POLLIN, 0};
		poll(&pf, 1, 100);
		for (ssize_t n; (n = read(tube[0], buf + strlen(queue), sizeof buf - strlen(queue) - 1)) > 0;) {
			if (write(2, buf + strlen(queue), n) < 0) {}
			memcpy(buf, queue, strlen(queue));
			buf[strlen(queue) + n] = 0;
			for (int i = 0; vu < 0 && i < 5; i++) if (strstr(buf, signes[i])) vu = i;
			size_t k = strlen(buf);
			snprintf(queue, sizeof queue, "%s", buf + (k > 100 ? k - 100 : 0));
		}
		pid_t p = waitpid(-1, &st, WNOHANG);
		if (p == fils[0]) moteur_fini = true;
		else if (p > 0 && p == fils[1]) { // « Forcer l'arret » au bureau (tue par SIGKILL), ou affichage en panne
			fils[1] = 0;
			serveur_fini = true;
			force = WIFSIGNALED(st) && WTERMSIG(st) == SIGKILL;
			kill(fils[0], SIGKILL);
		}
		else if (p < 0 && errno == ECHILD) break;
	}
	if (fils[1] > 0) kill(fils[1], SIGTERM);
	if (serveur_fini) {
		if (force) return 0;
		fprintf(stderr, "passerelle : l'affichage des fenêtres s'est arrêté.\n");
		return 1;
	}
	int code = WIFSIGNALED(st) ? 128 + WTERMSIG(st) : WEXITSTATUS(st);
	if (code && vu >= 0)
		fprintf(stderr, "passerelle : ce programme demande une partie de Windows que le .NET de BeretOS n'a pas (%s).\n", vu < 2 ? "bibliothèque ou fonction Windows" : vu == 2 ? "fonction réservée à Windows" : "composant .NET absent");
	return code;
}
// Les variables et dossiers qu'un programme Windows attend, dans son C:. Les valeurs sont des chemins Linux : les
// fonctions de chemins du moteur (Combine, GetFileName...) y marchent.
static void variables_windows(const char *exe) {
	static const char *const v[][2] = {{"USERPROFILE", "/Users/beret"}, {"APPDATA", "/Users/beret/AppData/Roaming"}, {"LOCALAPPDATA", "/Users/beret/AppData/Local"},
		{"TEMP", "/Users/beret/AppData/Local/Temp"}, {"TMP", "/Users/beret/AppData/Local/Temp"}, {"ProgramData", "/ProgramData"}, {"ALLUSERSPROFILE", "/ProgramData"},
		{"ProgramFiles", "/Program Files"}, {"ProgramFiles(x86)", "/Program Files (x86)"}, {"PUBLIC", "/Users/Public"}, {"SystemRoot", "/Windows"}, {"windir", "/Windows"},
		{"XDG_CONFIG_HOME", "/Users/beret/AppData/Roaming"}, {"XDG_DATA_HOME", "/Users/beret/AppData/Local"}, {"XDG_DESKTOP_DIR", "/Users/beret/Desktop"}};
	static const char *const dossiers[] = {"/Users", "/Users/Public", "/Users/beret", "/Users/beret/AppData", "/Users/beret/AppData/Roaming", "/Users/beret/AppData/Local",
		"/Users/beret/AppData/Local/Temp", "/Users/beret/Desktop", "/Users/beret/Documents", "/Users/beret/Downloads", "/ProgramData", "/Program Files", "/Windows"};
	char p[700], maj[64];
	for (size_t i = 0; i < sizeof dossiers / sizeof *dossiers; i++) { snprintf(p, sizeof p, "%s%s", c_root, dossiers[i]); mkdir(p, 0755); }
	for (size_t i = 0; i < sizeof v / sizeof *v; i++) {
		snprintf(p, sizeof p, "%s%s", c_root, v[i][1]);
		setenv(v[i][0], p, 1);
		for (size_t k = 0; k < sizeof maj; k++) if (!(maj[k] = v[i][0][k] >= 'a' && v[i][0][k] <= 'z' ? v[i][0][k] - 32 : v[i][0][k])) break;
		setenv(maj, p, 1); // Windows ne distingue pas la casse
	}
	setenv("SystemDrive", "C:", 1); setenv("HOMEDRIVE", "C:", 1); setenv("HOMEPATH", "\\Users\\beret", 1); setenv("USERNAME", "beret", 1);
	setenv("COMPUTERNAME", "BERETOS", 1); setenv("OS", "Windows_NT", 1);
	snprintf(p, sizeof p, "%s/Windows/registre-net", c_root); // registre des programmes du .NET Framework (Mono)
	mkdir(p, 0755);
	setenv("MONO_REGISTRY_PATH", p, 1);
	setenv("CHEMINS_C", c_root, 1);
	snprintf(p, sizeof p, "%s", exe);
	char *s = strrchr(p, '/');
	if (s && s != p) *s = 0;
	setenv("CHEMINS_APP", p, 1);
}
// « pre » : vide quand la racine .NET est devenue « / » (lancement normal) ; sinon son chemin, pour un programme lance
// par un autre programme Windows : deja enferme, il ne peut plus y entrer, mais il la voit en lecture seule.
static int lance_moteur(const DotFichiers *o, const char *exe, int argc, char **argv, const char *pre) {
	DotNet d;
	dn_lit(o, &d);
	if (d.refus) echoue("%s", d.refus);
	static char net[700];
	snprintf(net, sizeof net, "%s/usr/lib/dotnet/dotnet", pre);
	bool mono_la = !*pre && !access("/usr/bin/mono", X_OK), net_la = !access(net, X_OK);
	if (*pre && d.formulaires) echoue("%s", "un programme Windows ne peut pas ouvrir la fenêtre d'un programme .NET : lancez-le depuis l'explorateur.");
	bool mono = d.genre == DN_CADRE && mono_la && (d.formulaires || d.ancien || d.registre || !net_la);
	if (d.genre == DN_CADRE && d.formulaires && (!mono_la || access("/usr/bin/xwayland-satellite", X_OK))) echoue("il manque « %s ». Ouvrez le Magasin pour l'installer.", titre("dotnet-fenetres"));
	if (!mono && !net_la) echoue("il manque « %s ». Ouvrez le Magasin pour l'installer.", titre("dotnet"));
	if (d.aspnet && access("/usr/lib/dotnet/shared/Microsoft.AspNetCore.App", F_OK)) echoue("il manque « %s ». Ouvrez le Magasin pour l'installer.", titre("aspnet"));
	// Le profil « Windows » de l'utilisateur : Documents, AppData... du programme tombent dans C:.
	static char home[600];
	snprintf(home, sizeof home, "%s/Users/beret", c_root);
	const char *wl = getenv("WAYLAND_DISPLAY");
	static char wls[600];
	snprintf(wls, sizeof wls, "%s", wl && *wl == '/' ? wl : "/run/beretos/wl/wayland-0");
	const char *term = getenv("TERM");
	static char terms[64];
	snprintf(terms, sizeof terms, "%s", term ? term : "xterm");
	bool xlog = getenv("PASSERELLE_XLOG") != NULL;
	clearenv();
	setenv("HOME", home, 1); setenv("USER", "beret", 1); setenv("LOGNAME", "beret", 1); setenv("TERM", terms, 1);
	setenv("PATH", "/usr/local/bin:/usr/bin:/bin", 1); setenv("LANG", "fr_FR.UTF-8", 1);
	setenv("XDG_RUNTIME_DIR", "/tmp", 1); setenv("WAYLAND_DISPLAY", wls, 1); setenv("TMPDIR", "/tmp", 1);
	setenv("DOTNET_ROLL_FORWARD", "Major", 1); setenv("DOTNET_CLI_TELEMETRY_OPTOUT", "1", 1);
	setenv("DOTNET_EnableDiagnostics", "0", 1); setenv("DOTNET_gcServer", "0", 1); setenv("DOTNET_GCConcurrent", "0", 1);
	if (xlog) setenv("PASSERELLE_XLOG", "1", 1);
	variables_windows(exe);
	if (*pre) { // bibliotheques et donnees du moteur, hors de leur place habituelle
		static char b[1500];
		snprintf(b, sizeof b, "%s/usr/lib:%s/lib", pre, pre);
		setenv("LD_LIBRARY_PATH", b, 1);
		snprintf(b, sizeof b, "%s/usr/lib/dotnet", pre);
		setenv("DOTNET_ROOT", b, 1);
		snprintf(b, sizeof b, "%s/usr/share/icu", pre);
		DIR *di = opendir(b);
		for (struct dirent *e; di && (e = readdir(di));)
			if (e->d_name[0] >= '0' && e->d_name[0] <= '9') { size_t n = strlen(b); snprintf(b + n, sizeof b - n, "/%s", e->d_name); setenv("ICU_DATA", b, 1); break; }
		if (di) closedir(di);
	}

	char *a[256];
	int k = 0;
	static char dll[1200], ici[1100], cfg[1100];
	snprintf(ici, sizeof ici, "/tmp/dotnet-%d", (int)getpid());
	if (mono) {
		a[k++] = "/usr/bin/mono";
		a[k++] = (char *)exe;
	} else {
		a[k++] = net;
		if (d.genre == DN_CADRE) {
			// Le .NET moderne execute aussi les consoles du .NET Framework : il suffit de lui dire quel moteur prendre.
			static const char t[] = "{\"runtimeOptions\":{\"rollForward\":\"LatestMajor\",\"framework\":{\"name\":\"Microsoft.NETCore.App\",\"version\":\"6.0.0\"}}}";
			mkdir(ici, 0700);
			snprintf(cfg, sizeof cfg, "%s/fx.json", ici);
			if (!ecrit(cfg, t, sizeof t - 1)) echoue("%s", "impossible de préparer le lancement.");
			a[k++] = "exec"; a[k++] = "--runtimeconfig"; a[k++] = cfg; a[k++] = (char *)exe;
		} else if (d.genre == DN_MODERNE && !d.autonome) {
			snprintf(dll, sizeof dll, "%s", o->dll);
			a[k++] = dll;
		} else {
			char dir[1024], tige[256];
			snprintf(dir, sizeof dir, "%s", exe);
			char *s = strrchr(dir, '/');
			snprintf(tige, sizeof tige, "%.*s", (int)strlen(s + 1) - 4, s + 1);
			*s = 0;
			mkdir(ici, 0700);
			if (d.genre == DN_REGROUPE) {
				if (!deballe(o, ici, dll, sizeof dll, tige) || !*dll) echoue("%s", "programme regroupé illisible.");
				// ses voisins (donnees, reglages) restent a portee
				DIR *di = opendir(dir);
				for (struct dirent *e; di && (e = readdir(di));) {
					if (e->d_name[0] == '.') continue;
					char p[1400], l[1400];
					snprintf(p, sizeof p, "%s/%s", dir, e->d_name);
					snprintf(l, sizeof l, "%s/%s", ici, e->d_name);
					if (symlink(p, l)) {}
				}
				if (di) closedir(di);
				if (d.autonome) { static char ici2[1200]; snprintf(ici2, sizeof ici2, "%s-o", ici); mkdir(ici2, 0700); ombre(ici, ici2); char *b = strrchr(dll, '/'); static char d2[1400]; snprintf(d2, sizeof d2, "%s%s", ici2, b); snprintf(ici, sizeof ici, "%s", ici2); snprintf(dll, sizeof dll, "%s", d2); }
			} else {
				ombre(dir, ici);
				snprintf(dll, sizeof dll, "%s/%.255s.dll", ici, tige);
			}
			if (d.autonome) {
				static char t[300];
				int n = snprintf(t, sizeof t, "{\"runtimeOptions\":{\"rollForward\":\"LatestMajor\",\"framework\":{\"name\":\"%s\",\"version\":\"%d.0.0\"}}}",
					d.aspnet ? "Microsoft.AspNetCore.App" : "Microsoft.NETCore.App", d.majeur ? d.majeur : 6);
				snprintf(cfg, sizeof cfg, "%s.runtimeconfig.json", ici);
				if (!ecrit(cfg, t, n)) echoue("%s", "impossible de préparer le lancement.");
				a[k++] = "exec"; a[k++] = "--runtimeconfig"; a[k++] = cfg;
			} else { // regroupe non autonome : son runtimeconfig est parmi les fichiers sortis
				static char rc[1400];
				snprintf(rc, sizeof rc, "%.*s.runtimeconfig.json", (int)strlen(dll) - 4, dll);
				a[k++] = "exec"; a[k++] = "--runtimeconfig"; a[k++] = rc;
			}
			a[k++] = dll;
		}
	}
	for (int i = 1; i < argc && k < 255; i++) a[k++] = argv[i];
	a[k] = NULL;
	if (mono && d.formulaires && !affiche_x()) echoue("%s", "l'affichage des fenêtres n'a pas démarré.");
	// seulement pour le moteur et le programme (pas pour le serveur X) : les chemins de Windows
	static char so[64];
	snprintf(so, sizeof so, "/tmp/chemins-%d.so", (int)getpid());
	if (chemins_so && ecrit(so, chemins_so, chemins_so_fin - chemins_so)) setenv("LD_PRELOAD", so, 1);
	return suit(a);
}

int dn_execute(const DotFichiers *o, const char *exe, bool child, int argc, char **argv) {
	if (!child && geteuid()) echoue("%s", "un programme .NET se lance depuis l'explorateur, le menu ou un terminal de BeretOS.");
	const char *r = dn_racine();
	struct stat st;
	char p[600];
	snprintf(p, sizeof p, "%s/.pret", r);
	if (stat(p, &st)) {
		DotNet d;
		dn_lit(o, &d);
		echoue("%s", d.refus ? d.refus : "il manque « .NET » (programme .NET). Ouvrez le fichier depuis l'explorateur, ou installez-le depuis le Magasin.");
	}
	if (!child) bac_coupe(droits_coupes(exe));
	if (bac_enferme(child, exe, argc - 1, argv + 1, child ? NULL : r)) return 126;
	return lance_moteur(o, exe, argc, argv, child ? r : "");
}

// Les memes lignes cle=valeur que l'analyse des programmes ordinaires, plus ce qui concerne .NET.
int dn_analyse(const char *exe, const DotFichiers *o) {
	static const char *const comp[] = {"dotnet", "aspnet", "dotnet-fenetres", "dotnet-mono"};
	bool la[4];
	for (int i = 0; i < 4; i++) la[i] = dn_present(comp[i]); // avant le filtre : plus rien ne s'ouvre apres
	syscall(SYS_close_range, 3u, ~0u, 0u); // rien d'herite ; les fichiers utiles sont deja en memoire
	const char *b = strrchr(exe, '/');
	b = b ? b + 1 : exe;
	char name[256];
	snprintf(name, sizeof name, "%.*s", (int)(strlen(b) > 4 ? strlen(b) - 4 : strlen(b)), b);
	for (char *s = name; *s; s++) if ((unsigned char)*s < 32 || *s == 127) *s = ' ';
	if (bac_analyse()) { fprintf(stderr, "passerelle : droits impossibles à abandonner, fichier non analysé\n"); exit(126); }
	DotNet d;
	dn_lit(o, &d);
	int k = 0;
	while (k < 3 && strcmp(comp[k], d.composant)) k++;
	for (char *s = d.version; *s; s++) if ((unsigned char)*s < 32) *s = ' ';
	printf("verdict=%s\nraison=%s\nnom=%s\nediteur=\nversion=\nbits=%s\ntype=%s\n", d.refus ? "non_pris_en_charge" : "executable", d.refus ? d.refus : "", name, d.bits, d.fenetre ? "fenetre" : "console");
	printf("manque=\nmanquantes=0\nicone=non\ndotnet=%s %s\ncomposant=%s\ncomposant_pret=%s\nnatif=%s\n", d.genre == DN_CADRE ? "Framework" : "moderne", d.version,
		d.composant, la[k] ? "oui" : "non", d.natif ? "oui" : "non");
	return d.refus ? 1 : 0;
}
