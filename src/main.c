// passerelle : lance un programme Windows x86-64 sur BeretOS.
#include "noyau.h"
#include "dotnet.h"
#include <sys/fsuid.h>
#include <signal.h>
#include <sys/resource.h>
#include <sys/syscall.h>
#include <time.h>

int bac_enferme(bool child, const char *exe, int argc, char **argv, const char *racine);
void apres_redemarrage(void);
int bac_analyse(void);

void message_fatal(const char *title, const char *text) {
	fflush(NULL);
	fprintf(stderr, "passerelle : %s : %s\n", title, text);
	if (gui_on || (exe_module && exe_module->gui && getenv("WAYLAND_DISPLAY") != NULL)) {
		wchar16 *a = u16dup(text), *b = u16dup(title);
		w_MessageBoxW(NULL, a, b, 0x10);
	}
}
static void dirs(void) {
	static const char *const d[] = {"", "/Windows", "/Windows/System32", "/Windows/Temp", "/Program Files", "/Program Files/Common Files", "/Program Files (x86)", "/Program Files (x86)/Common Files", "/ProgramData", "/Users", "/Users/beret", "/Users/beret/Desktop", "/Users/beret/Documents", "/Users/beret/Downloads",
		"/Users/beret/AppData", "/Users/beret/AppData/Roaming", "/Users/beret/AppData/Local", "/Users/beret/AppData/Local/Temp",
		// les installateurs y posent leurs raccourcis sans creer ces dossiers : Windows les a toujours
		"/Users/beret/AppData/Roaming/Microsoft", "/Users/beret/AppData/Roaming/Microsoft/Windows", "/Users/beret/AppData/Roaming/Microsoft/Windows/Start Menu", "/Users/beret/AppData/Roaming/Microsoft/Windows/Start Menu/Programs",
		"/Users/beret/Pictures", "/Users/beret/Music", "/Users/beret/Videos", "/Users/Public", "/Users/Public/Desktop", "/Users/Public/Documents",
		"/ProgramData/Microsoft", "/ProgramData/Microsoft/Windows", "/ProgramData/Microsoft/Windows/Start Menu", "/ProgramData/Microsoft/Windows/Start Menu/Programs"};
	// En root, tout est cree au nom de l'utilisateur du bac : le programme peut y ecrire, et un lien piege dans C: ne mene nulle part ou il n'aurait deja droit.
	bool root = geteuid() == 0;
	if (root && !mkdir(c_root, 0755) && lchown(c_root, 1000, 1000) && errno != EINVAL) perror("passerelle : dossier C:");
	if (root) { setfsgid(1000); setfsuid(1000); }
	for (size_t i = 0; i < sizeof d / sizeof *d; i++) { char p[600]; snprintf(p, sizeof p, "%s%s", c_root, d[i]); mkdir(p, 0755); }
	char w[600];
	snprintf(w, sizeof w, "%s/Windows/SysWOW64", c_root);
	if (symlink("System32", w) && errno != EEXIST) perror("passerelle : SysWOW64"); // les memes fichiers
	if (root) { setfsuid(0); setfsgid(0); }
}
static void set_root(void) {
	const char *e = getenv("PASSERELLE_C");
	if (e) snprintf(c_root, sizeof c_root, "%s", e);
	else if (!access("/data", F_OK) && (getuid() == 0 || !access("/data/windows", W_OK))) snprintf(c_root, sizeof c_root, "/data/windows");
	else snprintf(c_root, sizeof c_root, "%s/.passerelle/c", getenv("HOME") ? getenv("HOME") : "/tmp");
	if (!e && strstr(c_root, "/.passerelle")) { char p[600]; snprintf(p, sizeof p, "%s/.passerelle", getenv("HOME") ? getenv("HOME") : "/tmp"); mkdir(p, 0700); }
}
static void usage(void) {
	fprintf(stderr, "usage : passerelle [--mesure] programme.exe [arguments]\n"
		"        passerelle --analyse programme.exe [icone.png]   (sans rien executer)\n"
		"        passerelle --imports programme.exe   (fonctions demandees, les absentes marquees *)\n");
	exit(2);
}
static Module *load(const char *path) {
	char err[256] = "";
	Module *m = pe_load(path, false, err, sizeof err);
	if (!m) {
		char t[1200];
		const char *b = strrchr(path, '/');
		snprintf(t, sizeof t, "%s : %s.", b ? b + 1 : path, err);
		exe_module = NULL;
		message_fatal("Impossible d'ouvrir ce programme", t);
		exit(126);
	}
	return m;
}
// Fil principal du programme : pile et TEB a lui, puis le point d'entree.
static DWORD WINAPI start(void *entry) {
	uint32_t r = ((uint32_t (WINAPI *)(void *))entry)(peb);
	w_ExitProcess(r);
	return r;
}
// Analyse sans execution, pour la boite de dialogue du bureau : lignes cle=valeur, toujours les memes cles.
static void line(const char *k, const char *v) { // valeurs venant du fichier : une seule ligne, sans caracteres de controle
	printf("%s=", k);
	for (; *v; v++) putchar((unsigned char)*v < 32 || *v == 127 ? ' ' : *v);
	putchar('\n');
}
// Ouvre tout ce qu'il faut tant qu'on a les droits, puis les abandonne avant de lire le premier octet.
static const char *seal(const char *path, const char *icon, FILE **png) {
	static char real[4096];
	syscall(SYS_close_range, 3u, ~0u, 0u); // rien d'herite de l'appelant
	int fd = -1;
	if (realpath(path, real)) { fd = pe_give(real); pe_give_dlls(real); path = real; }
	if (icon && png) {
		int o = open(icon, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0644);
		if (o >= 0) { if (fchmod(o, 0644)) {} } // lisible par le bureau
		else o = open(icon, O_WRONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
		struct stat a, b;
		if (o >= 0 && !fstat(o, &a) && S_ISREG(a.st_mode) && a.st_nlink == 1 && (fd < 0 || fstat(fd, &b) || a.st_ino != b.st_ino || a.st_dev != b.st_dev) && !ftruncate(o, 0)) *png = fdopen(o, "wb");
		else if (o >= 0) close(o);
	}
	pe_sealed = true;
	if (bac_analyse()) { fprintf(stderr, "passerelle : droits impossibles à abandonner, fichier non analysé\n"); exit(126); }
	return path;
}
static int analyse(const char *path, const char *icon) {
	pe_analyse = true;
	alarm(10); // fichier piege : jamais d'attente sans fin
	char err[256] = "", name[256] = "", ver[64] = "", company[128] = "", why[600] = "", num[16];
	FILE *png = NULL;
	const char *file = seal(path, icon, &png);
	Module *m = pe_load(file, false, err, sizeof err);
	bool icone = false;
	if (m) {
		if (!res_version(m, "ProductName", name, sizeof name) || !*name) res_version(m, "FileDescription", name, sizeof name);
		res_version(m, "ProductVersion", ver, sizeof ver);
		res_version(m, "CompanyName", company, sizeof company);
		char *f[] = {name, ver, company}; // certains editeurs completent avec des espaces
		for (int i = 0; i < 3; i++) for (size_t n = strlen(f[i]); n && f[i][n - 1] == ' '; ) f[i][--n] = 0;
		uint32_t n;
		icone = icon ? png && res_icon_png(m, png) : res_find(m, (void *)14, NULL, &n) != NULL;
	}
	if (!*name) { const char *b = strrchr(path, '/'); b = b ? b + 1 : path; const char *d = strrchr(b, '.'); snprintf(name, sizeof name, "%.*s", d ? (int)(d - b) : (int)strlen(b), b); }
	if (pe_facts.valid && pe_facts.net) strcpy(why, "Les programmes .NET ne sont pas pris en charge.");
	else if (pe_facts.valid && pe_facts.bits == 32 && sizeof(void *) == 8) strcpy(why, "Programme Windows 32 bits : le composant 32 bits (passerelle32) n'est pas installé.");
	else if (pe_facts.valid && pe_facts.machine != (sizeof(void *) == 8 ? 0x8664 : 0x14c)) strcpy(why, "Ce programme est prévu pour un autre processeur (ARM).");
	else if (pe_facts.valid && pe_facts.subsystem == 1) strcpy(why, "Les pilotes Windows ne sont pas pris en charge.");
	else if (!m) snprintf(why, sizeof why, "Fichier refusé : %s.", err);
	else if (*first_missing) snprintf(why, sizeof why, "Il demande des fonctions Windows absentes (%s).", first_missing);
	line("verdict", *why ? "non_pris_en_charge" : "executable");
	line("raison", why);
	line("nom", name);
	line("editeur", company);
	line("version", ver);
	line("bits", !pe_facts.valid ? "?" : pe_facts.bits == 32 ? "32" : "64");
	line("type", !pe_facts.valid ? "?" : pe_facts.subsystem == 2 ? "fenetre" : "console");
	line("manque", first_missing);
	snprintf(num, sizeof num, "%d", nmissing);
	line("manquantes", num);
	line("icone", icone ? "oui" : "non");
	return *why ? 1 : 0;
}
static int imports_report(const char *path) {
	pe_analyse = true; // rien d'executable
	alarm(10);
	setenv("PASSERELLE_ABSENTS", "1", 1);
	char err[256] = "";
	Module *m = pe_load(seal(path, NULL, NULL), false, err, sizeof err);
	if (!m) { printf("%s\n", err); return 1; }
	return 0;
}

// Programme de l'autre taille (32 ou 64 bits) : passer la main a l'autre executable, avant tout le reste.
// Seuls deux nombres a des positions verifiees sont lus ; la lecture du fichier se fait la-bas, apres le bac a sable.
static void other_size(const char *path, char **argv) {
	uint8_t h[64], o[26];
	int fd = open(path, O_RDONLY | O_CLOEXEC | O_NONBLOCK);
	if (fd < 0) return;
	uint32_t pe = 0;
	struct stat st;
	bool ok = !fstat(fd, &st) && S_ISREG(st.st_mode) && pread(fd, h, 64, 0) == 64 && h[0] == 'M' && h[1] == 'Z';
	if (ok) { memcpy(&pe, h + 0x3c, 4); ok = pe < 1 << 28 && pread(fd, o, 26, pe) == 26 && !memcmp(o, "PE\0\0", 4); }
	close(fd);
	if (!ok) return;
	uint16_t magic = o[24] | o[25] << 8, mine = sizeof(void *) == 8 ? 0x20b : 0x10b;
	if (magic == mine || (magic != 0x10b && magic != 0x20b)) return;
	char self[4096];
	ssize_t n = readlink("/proc/self/exe", self, sizeof self - 16);
	if (n <= 0) return;
	self[n] = 0;
	char *s = strrchr(self, '/');
	if (!s) return;
	strcpy(s + 1, sizeof(void *) == 8 ? "passerelle32" : "passerelle");
	execv(self, argv); // absent : on continue, et le chargeur dira clairement pourquoi il refuse
}

// Raccourci ecrit par un installateur (.lnk, voir ui.c) : lancer sa cible, avec ses arguments.
static char **shortcut(int *argc, char **argv, int i) {
	const char *p = argv[i];
	size_t n = strlen(p);
	if (n < 4 || strcasecmp(p + n - 4, ".lnk")) return argv;
	static char line[4096], target[4096], args[4096];
	static char *out[260];
	FILE *f = fopen(p, "re");
	if (!f || !fgets(line, sizeof line, f) || strncmp(line, "BERETLNK", 8)) { fprintf(stderr, "passerelle : %s : raccourci illisible\n", p); exit(126); }
	while (fgets(line, sizeof line, f)) {
		line[strcspn(line, "\r\n")] = 0;
		if (!strncmp(line, "cible=", 6)) win2lin(line + 6, target, sizeof target);
		else if (!strncmp(line, "arguments=", 10)) snprintf(args, sizeof args, "%s", line + 10);
	}
	fclose(f);
	size_t t = strlen(target);
	if (t < 4 || strcasecmp(target + t - 4, ".exe")) { fprintf(stderr, "passerelle : ce raccourci ne vise pas un programme.\n"); exit(126); }
	int k = 0;
	for (int j = 0; j < i; j++) out[k++] = argv[j];
	out[k++] = target;
	for (char *a = args; *a && k < 250;) { // decoupage simple : espaces, guillemets
		while (*a == ' ') a++;
		if (!*a) break;
		bool q = *a == '"';
		a += q;
		out[k++] = a;
		while (*a && *a != (q ? '"' : ' ')) a++;
		if (*a) *a++ = 0;
	}
	for (int j = i + 1; j < *argc && k < 259; j++) out[k++] = argv[j];
	out[k] = NULL;
	*argc = k;
	return out;
}

// cmd.exe (cmd.c) : pas de PE a charger, seulement le bac et le processus Windows.
static int interpreteur(const char *tail, int argc, char **argv) {
	setvbuf(stdout, NULL, _IONBF, 0);
	strcpy(exe_winpath, "C:\\Windows\\System32\\cmd.exe");
	teb_setup(NULL, NULL);
	noyau_init(argc, argv);
	int r = cmd_main(tail);
	fflush(NULL);
	return r > 255 && !(r & 255) ? 255 : r & 255;
}
int main(int argc, char **argv) {
	struct timespec t0;
	clock_gettime(CLOCK_MONOTONIC, &t0);
	int i = 1, what = 0;
	if (argc == 2 && !strcmp(argv[1], "--table")) {
		extern const WinFn __start_winfn[], __stop_winfn[];
		for (const WinFn *f = __start_winfn; f < __stop_winfn; f++) printf("%s %p\n", f->name, f->fn);
		return 0;
	}
	bool child = false, cmd = false;
	while (i < argc && !strncmp(argv[i], "--", 2)) {
		if (!strcmp(argv[i], "--mesure")) mesure = 1;
		else if (!strcmp(argv[i], "--enfant")) child = true;
		else if (!strcmp(argv[i], "--cmd") && child) { cmd = true; i++; break; } // suivi de la ligne de cmd.exe
		else if (!strcmp(argv[i], "--analyse")) what = 1;
		else if (!strcmp(argv[i], "--imports")) what = 3;
		else if (!strcmp(argv[i], "--")) { i++; break; }
		else usage();
		i++;
	}
	if (i >= argc) usage();
	set_root();
	if (cmd) {
		dirs();
		if (bac_enferme(true, "/proc/self/exe", 0, NULL, NULL)) return 126;
		return interpreteur(argv[i], 1, argv + i);
	}
	const char *icon = what == 1 && i + 1 < argc ? argv[i + 1] : NULL; // avant que les arguments du raccourci ne s'intercalent
	if (what != 3) argv = shortcut(&argc, argv, i);
	const char *path = argv[i];
	static char found[4096];
	if (access(path, F_OK)) { win2lin(path, found, sizeof found); if (!access(found, F_OK)) path = found; }
	// .NET avant le reste : ces programmes « 32 bits » tournent dans le moteur 64 bits, pas dans passerelle32.
	static DotFichiers dn;
	if (what != 3 && dn_ouvre(path, &dn)) {
		if (what == 1) { alarm(10); return dn_analyse(path, &dn); }
		dirs();
		static char vrai[4096];
		if (!realpath(path, vrai)) { fprintf(stderr, "passerelle : %s : fichier introuvable\n", path); return 127; }
		// realpath a pu changer le nom : les voisins se cherchent a cote du vrai fichier
		if (!dn_ouvre(vrai, &dn)) return 126;
		argv[i] = vrai;
		return dn_execute(&dn, vrai, child, argc - i, argv + i);
	}
	size_t len = strlen(path);
	if (!what && len > 4 && (!strcasecmp(path + len - 4, ".bat") || !strcasecmp(path + len - 4, ".cmd"))) { // lance directement
		dirs();
		static char lot[4096], tail[8192];
		if (!realpath(path, lot)) { fprintf(stderr, "passerelle : %s : fichier introuvable\n", path); return 127; }
		if (bac_enferme(child, lot, argc - i - 1, argv + i + 1, NULL)) return 126;
		char win[4096];
		lin2win(lot, win, sizeof win);
		size_t o = snprintf(tail, sizeof tail, "/s /c \"\"%s\"", win);
		for (int k = i + 1; k < argc && o < sizeof tail - 1; k++) o += snprintf(tail + o, sizeof tail - o, strchr(argv[k], ' ') ? " \"%s\"" : " %s", argv[k]);
		if (o < sizeof tail - 1) strcpy(tail + o, "\"");
		return interpreteur(tail, 1, argv + i);
	}
	other_size(path, argv);
	if (what == 1) return analyse(path, icon);
	if (what == 3) return imports_report(path);
	dirs();
	static char abs[4096];
	if (!realpath(path, abs)) { fprintf(stderr, "passerelle : %s : fichier introuvable\n", path); return 127; }
	void gl_relais(char **argv, const char *exe); // glbase.c : programmes 3D, variante dynamique dans les logiciels du SSD
	if (!child) gl_relais(argv, abs);
	// Bac a sable : jamais root, jamais acces aux donnees des autres.
	if (bac_enferme(child, abs, argc - i - 1, argv + i + 1, NULL)) return 126;
	if (!child) apres_redemarrage();
	lin2win(abs, exe_winpath, sizeof exe_winpath);
	setvbuf(stdout, NULL, isatty(1) ? _IONBF : _IOFBF, 65536);
	seh_init();
	seh_thread_init();
	Module *m = load(abs);
	// Le TEB doit exister avant les appels aux fonctions Windows du demarrage.
	size_t stack = *(uintptr_t *)(m->base + *(uint32_t *)(m->base + 0x3c) + 24 + 72);
	teb_setup(NULL, NULL);
	noyau_init(argc - i, argv + i);
	if (mesure) {
		struct timespec t;
		clock_gettime(CLOCK_MONOTONIC, &t);
		struct rusage u;
		getrusage(RUSAGE_SELF, &u);
		fprintf(stderr, "mesure : pret a executer apres %.3f ms (memoire %ld Kio)\n", (t.tv_sec - t0.tv_sec) * 1e3 + (t.tv_nsec - t0.tv_nsec) / 1e6, u.ru_maxrss);
	}
	// TLS et DllMain tournent sur le fil principal du programme
	static void *entry;
	entry = m->base + m->entry;
	extern DWORD WINAPI main_thread(void *);
	HANDLE h = thread_create(stack < 8 << 20 ? 8 << 20 : stack, (void *)main_thread, entry, 0, NULL);
	if (!h) { fprintf(stderr, "passerelle : impossible de creer le fil principal\n"); return 126; }
	// le fil initial reste en vie (sinon /proc/self se vide) ; le programme finit par ExitProcess
	sigset_t all;
	sigfillset(&all);
	sigdelset(&all, SIGINT);
	sigdelset(&all, SIGTERM);
	sigdelset(&all, SIGHUP);
	sigdelset(&all, SIGQUIT);
	pthread_sigmask(SIG_BLOCK, &all, NULL);
	for (;;) pause();
}
DWORD WINAPI main_thread(void *entry) {
	pe_attach(exe_module);
	return start(entry);
}
