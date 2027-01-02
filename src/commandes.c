// Programmes de Windows offerts par la passerelle elle-meme (cmd.exe est dans cmd.c) : msiexec, expand, sc,
// schtasks. « passerelle paquet.msi » lance msiexec.
#include "msi.h"
int bac_analyse(void);

int expand_main(int argc, char **argv);
int sc_main(int argc, char **argv);
int schtasks_main(int argc, char **argv);
void msi_set_log(const char *win);
bool msiui_ask(const char *title, const char *text, bool question);

static const char *const names[] = {"msiexec", "expand", "sc", "schtasks"};
// « C:\Windows\System32\msiexec.exe » ou « msiexec » : le nom d'un de nos programmes, ou NULL.
const char *outil_nom(const char *program) {
	const char *b = program + strlen(program);
	while (b > program && b[-1] != '\\' && b[-1] != '/') b--;
	size_t n = strlen(b);
	if (n > 4 && !strcasecmp(b + n - 4, ".exe")) n -= 4;
	for (size_t i = 0; i < sizeof names / sizeof *names; i++) if (strlen(names[i]) == n && !strncasecmp(b, names[i], n)) return names[i];
	return NULL;
}
static bool msi_suffix(const char *a) {
	size_t n = strlen(a);
	return n > 4 && !strcasecmp(a + n - 4, ".msi");
}
// Le paquet vise, en chemin Linux : le bac a sable doit montrer son dossier (et les cabinets a cote).
bool outil_paquet(int argc, char **argv, char *out, size_t n) {
	for (int i = 0; i < argc; i++) {
		const char *a = argv[i];
		if ((*a == '/' || *a == '-') && a[1] && strchr("iIxXaAfF", a[1]) && msi_suffix(a + 2)) a += 2;
		if (!msi_suffix(a)) continue;
		char p[4096], real[4096];
		if (!access(a, R_OK)) snprintf(p, sizeof p, "%s", a);
		else win2lin(a, p, sizeof p);
		if (realpath(p, real)) { snprintf(out, n, "%s", real); return true; }
	}
	return false;
}
static void usage_msi(void) {
	fprintf(stderr, "usage : msiexec /i|/x|/f paquet.msi|{code} [/qn|/qb] [/l*v journal] [PROPRIÉTÉ=valeur]\n"
		"        msiexec /a paquet.msi /qn TARGETDIR=dossier\n");
}
static int msiexec(int argc, char **argv) {
	const char *what = NULL, *log = NULL;
	int mode = 0, ui = 5;
	size_t room = 1, used = 0;
	for (int i = 0; i < argc; i++) room += 2 * strlen(argv[i]) + 8;
	char *props = calloc(room, 1);
	for (int i = 0; i < argc; i++) {
		const char *a = argv[i];
		// « /chemin/x.msi » est un fichier Linux, pas une option
		if ((*a == '/' || *a == '-') && a[1] && (!msi_suffix(a) || (strchr("iIxXaAfF", a[1]) && access(a, F_OK)))) goto option;
		if (strchr(a, '=') && !msi_suffix(a)) { // propriete : on remet les guillemets que le decoupage a enleves
			const char *eq = strchr(a, '=');
			used += sprintf(props + used, "%.*s=\"", (int)(eq - a), a);
			for (const char *p = eq + 1; *p; p++) { if (*p == '"') props[used++] = '"'; props[used++] = *p; }
			used += sprintf(props + used, "\" ");
		} else if (!what) what = a;
		continue;
	option:;
		const char *o = a + 1, *rest = NULL;
		if (!strncasecmp(o, "qn", 2) || !strcasecmp(o, "quiet")) ui = 2;
		else if (!strncasecmp(o, "qb", 2) || !strncasecmp(o, "qr", 2) || !strcasecmp(o, "passive")) ui = 3;
		else if (!strcasecmp(o, "q")) ui = 2;
		else if (!strncasecmp(o, "qf", 2)) ui = 5;
		else if (!strcasecmp(o, "norestart") || !strcasecmp(o, "forcerestart") || !strcasecmp(o, "promptrestart")) continue;
		else if (!strcasecmp(o, "uninstall") || !strcasecmp(o, "x")) mode = 'x';
		else if (!strcasecmp(o, "package") || !strcasecmp(o, "i")) mode = 'i';
		else if (!strcasecmp(o, "a")) mode = 'a';
		else if ((*o | 32) == 'l') { if (i + 1 < argc) log = argv[++i]; }
		else if ((*o | 32) == 'f') { mode = 'f'; if (msi_suffix(o + 1) || o[1] == '{') rest = o + 1; } // /fa, /fvomus...
		else if (strchr("iIxXaA", *o)) { mode = *o | 32; rest = o + 1; }
		else { usage_msi(); free(props); return 1639; }
		if (rest && *rest) what = rest;
		else if (mode && (o[0] | 32) != 'l' && !what && i + 1 < argc && *argv[i + 1] != '/' && !strchr(argv[i + 1], '=') && (!strcasecmp(o, "uninstall") || !strcasecmp(o, "package") || strchr("ixaf", *o | 32))) what = argv[++i];
	}
	if (!what) { usage_msi(); free(props); return 1639; }
	if (!mode) mode = 'i';
	msi_set_log(log);
	if (strstr(props, "TRANSFORMS=") || strstr(props, "PATCH=")) { fprintf(stderr, "msiexec : les transformations (.mst) et correctifs (.msp) ne sont pas pris en charge.\n"); free(props); return 1624; }
	// un paquet 32 bits s'installe avec passerelle32 : ses DLL d'actions personnalisees sont en 32 bits
	char lin[4096] = "";
	if (*what == '{') msi_cached_package(what, lin, sizeof lin);
	else if (!access(what, R_OK)) snprintf(lin, sizeof lin, "%s", what);
	else win2lin(what, lin, sizeof lin);
	int bits = msi_package_bits(lin), mine = sizeof(void *) * 8;
	if ((bits == 32 || bits == 64) && bits != mine && !getenv("PASSERELLE_MSI_ICI")) {
		char self[4096], other[4200];
		ssize_t n = readlink("/proc/self/exe", self, sizeof self - 1);
		self[n > 0 ? n : 0] = 0;
		char *s = strrchr(self, '/');
		snprintf(other, sizeof other, "%.*s/passerelle%s", s ? (int)(s - self) : 0, self, bits == 32 ? "32" : "");
		if (s && !access(other, X_OK)) {
			char **v = calloc(argc + 8, sizeof *v);
			int k = 0;
			v[k++] = other; v[k++] = "--enfant"; v[k++] = "--outil"; v[k++] = "msiexec";
			for (int i = 0; i < argc; i++) v[k++] = argv[i];
			setenv("PASSERELLE_MSI_ICI", "1", 1); // pas d'aller-retour
			fflush(NULL);
			execv(other, v);
		}
		if (bits == 64) { fprintf(stderr, "msiexec : paquet 64 bits et programme 64 bits absent.\n"); free(props); return 1633; }
	}
	// ouvert d'un double-clic : on demande avant
	if (ui == 5 && (mode == 'i') && *what != '{') {
		int err = 0;
		Msi *s = msi_open_session(lin, props, 2, &err);
		if (s) {
			char q[600], key[300];
			const char *name = msi_prop(s, "ProductName");
			snprintf(key, sizeof key, MSI_DATA "\\Products\\%s", msi_prop(s, "ProductCode"));
			char *have = msi_reg_str(2, key, "LocalPackage", 0x100);
			snprintf(q, sizeof q, have ? "%.200s est déjà installé.\nLe réparer ?" : "Installer %.200s ?", name);
			free(have);
			bool go = msiui_ask(name, q, true);
			msi_close_session(s);
			if (!go) { free(props); return 1602; }
		}
	}
	int r = msi_install(*what == '{' || access(what, R_OK) ? what : lin, props, ui, mode);
	if (ui >= 5) {
		const char *t = r == 0 ? mode == 'x' ? "La désinstallation est terminée." : "L'installation est terminée." : r == 1602 ? "Opération annulée. Rien n'a été changé." : NULL;
		char e[200];
		if (!t) { snprintf(e, sizeof e, "L'opération a échoué (erreur %d). Les changements ont été annulés.", r); t = e; }
		msiui_ask("Installation", t, false);
	}
	if (r == 1619 || r == 1620) fprintf(stderr, "msiexec : paquet illisible (%d).\n", r);
	if (r == 1605) fprintf(stderr, "msiexec : ce produit n'est pas installé (1605).\n");
	free(props);
	return r;
}
int outil_lance(const char *name, int argc, char **argv) {
	if (!strcmp(name, "msiexec")) return msiexec(argc, argv);
	if (!strcmp(name, "expand")) return expand_main(argc, argv);
	if (!strcmp(name, "sc")) return sc_main(argc, argv);
	return schtasks_main(argc, argv);
}

// --analyse : ce que la boite de dialogue du bureau montre pour un paquet. Le fichier est projete puis les droits
// abandonnes avant d'en lire le contenu.
int msi_analyse(const char *path) {
	alarm(10);
	char real[4096];
	MsiDb *db = NULL;
	const void *map = MAP_FAILED;
	struct stat st = {0};
	int fd = realpath(path, real) ? open(real, O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK) : -1;
	if (fd >= 0 && !fstat(fd, &st) && S_ISREG(st.st_mode) && st.st_size > 0 && st.st_size <= (off_t)1 << 30) map = mmap(NULL, st.st_size, PROT_READ, MAP_PRIVATE, fd, 0);
	if (bac_analyse()) { fprintf(stderr, "passerelle : droits impossibles à abandonner, fichier non analysé\n"); return 126; }
	if (map != MAP_FAILED) db = mdb_memory(map, st.st_size);
	const char *name = "", *ver = "", *maker = "", *tpl = "";
	const char *why = "";
	int32_t d;
	int bits = 0;
	if (!db) why = "Fichier refusé : ce paquet .msi est illisible.";
	else {
		MsiTable *t = mdb_table(db, "Property");
		int k = mdb_col(t, "Property"), v = mdb_col(t, "Value");
		for (int i = 0; t && i < t->nrows; i++) {
			const char *p = mdb_s(t, i, k);
			if (!strcmp(p, "ProductName")) name = mdb_s(t, i, v);
			else if (!strcmp(p, "ProductVersion")) ver = mdb_s(t, i, v);
			else if (!strcmp(p, "Manufacturer")) maker = mdb_s(t, i, v);
		}
		mdb_summary(db, 7, &d, &tpl, NULL);
		bits = !strncasecmp(tpl, "x64", 3) || !strncasecmp(tpl, "AMD64", 5) || !strncasecmp(tpl, "Intel64", 7) ? 64 : 32;
		if (!strncasecmp(tpl, "arm", 3)) why = "Ce paquet est prévu pour un autre processeur (ARM).";
		else if (!t) why = "Fichier refusé : ce paquet .msi est incomplet.";
	}
	if (!*name) { const char *b = strrchr(path, '/'); name = b ? b + 1 : path; }
	const char *keys[] = {"verdict", "raison", "nom", "editeur", "version", "bits", "type", "manque", "manquantes", "icone"};
	const char *vals[] = {*why ? "non_pris_en_charge" : "executable", why, name, maker, ver, bits == 64 ? "64" : bits ? "32" : "?", "fenetre", "", "0", "non"};
	for (int i = 0; i < 10; i++) { // une seule ligne par valeur, sans caracteres de controle
		printf("%s=", keys[i]);
		for (const char *c = vals[i]; *c; c++) putchar((unsigned char)*c < 32 || *c == 127 ? ' ' : *c);
		putchar('\n');
	}
	return *why ? 1 : 0;
}
