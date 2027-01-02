// Permissions par programme. Une regle par ligne dans /data/beretos/permissions (ailleurs : ~/.config/passerelle/permissions) :
//   <dossier ou fichier du programme> <tab> network=off <tab> sound=on
// La regle la plus precise gagne. Sans regle, « auto » : tout ce dont le programme se sert, et le reseau coupe s'il ne
// peut pas s'en servir. Le noyau applique la coupure (bac.c) ; les processus lances par le programme en heritent.
#include "noyau.h"
#include "droits.h"
#include "usage.h"

static const char *const nom[NDROITS] = {"network", "sound", "gamepads", "downloads"};
enum { AUTO, OUI, NON };
static const char *const choix[] = {"auto", "on", "off"};

static unsigned ici; // options de ce lancement (--no-network...)
bool droits_option(const char *o) {
	static const char *const sans[NDROITS] = {"--no-network", "--no-sound", "--no-gamepads", "--no-downloads"};
	for (int d = 0; d < NDROITS; d++) if (!strcmp(o, sans[d])) { ici |= 1u << d; return true; }
	return false;
}
static bool fichier(char *p, size_t n) {
	if (!geteuid()) { snprintf(p, n, "/data/beretos/permissions"); return true; }
	const char *h = getenv("HOME");
	if (!h || *h != '/') return false;
	snprintf(p, n, "%s/.config/passerelle/permissions", h);
	return true;
}
static char *lire(void) { // a liberer ; jamais NULL
	char p[4200];
	int fd = fichier(p, sizeof p) ? open(p, O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK) : -1;
	struct stat st;
	char *t = NULL;
	if (fd >= 0 && !fstat(fd, &st) && S_ISREG(st.st_mode) && st.st_size < 1 << 20 && (t = malloc(st.st_size + 1))) {
		ssize_t k = read(fd, t, st.st_size);
		t[k > 0 ? k : 0] = 0;
	}
	if (fd >= 0) close(fd);
	return t ? t : calloc(1, 1);
}
static bool concerne(const char *cle, size_t l, const char *exe) { return l && !strncmp(cle, exe, l) && (!exe[l] || exe[l] == '/'); }
static void regles(const char *exe, int *r) {
	size_t mieux[NDROITS] = {0};
	char *t = lire(), *fin;
	for (char *l = t; *l; l = *fin ? fin + 1 : fin) {
		fin = l + strcspn(l, "\n");
		size_t cle = strcspn(l, "\t\n");
		if (!concerne(l, cle, exe)) continue;
		for (char *m = l + cle; m < fin && *m == '\t'; m += 1 + strcspn(m + 1, "\t\n"))
			for (int d = 0; d < NDROITS; d++) {
				size_t k = strlen(nom[d]);
				if (strncmp(m + 1, nom[d], k) || m[1 + k] != '=' || cle < mieux[d]) continue;
				mieux[d] = cle;
				r[d] = !strncmp(m + 2 + k, "off", 3) ? NON : !strncmp(m + 2 + k, "on", 2) ? OUI : AUTO;
			}
	}
	free(t);
}
static bool sans_reseau(int u) { return !(u & (USAGE_RESEAU | USAGE_LANCE | USAGE_INCONNU)); } // dans le doute, on laisse
unsigned droits_coupes(const char *exe) {
	int r[NDROITS] = {0};
	unsigned non = ici;
	regles(exe, r);
	for (int d = 0; d < NDROITS; d++) if (r[d] == NON) non |= 1u << d;
	if (r[DROIT_RESEAU] == AUTO && sans_reseau(usage_programme(exe))) non |= 1u << DROIT_RESEAU;
	return non;
}
int droits_dit(const char *exe) {
	int r[NDROITS] = {0}, u = usage_programme(exe);
	regles(exe, r);
	unsigned non = droits_coupes(exe);
	bool sert[NDROITS] = {!sans_reseau(u), u & USAGE_SON, u & USAGE_SON, true};
	printf("program\t%s\n", exe);
	for (int d = 0; d < NDROITS; d++) printf("%s\t%s\t%s\t%s\n", nom[d], choix[r[d]], non >> d & 1 ? "off" : "on", sert[d] ? "used" : "unused");
	return 0;
}
// Un programme installe a son dossier : la regle vaut pour tous ses .exe. Ailleurs (Telechargements...), pour le fichier seul.
static void cle_de(const char *exe, char *c, size_t n) {
	static const char *const installes[] = {"/Program Files/", "/Program Files (x86)/", "/Users/beret/AppData/Local/Programs/", "/Users/beret/AppData/Local/", "/Users/beret/AppData/Roaming/"};
	snprintf(c, n, "%s", exe);
	size_t l = strlen(c_root);
	if (strncmp(exe, c_root, l)) return;
	for (size_t i = 0; i < sizeof installes / sizeof *installes; i++) {
		size_t k = strlen(installes[i]);
		if (strncasecmp(exe + l, installes[i], k)) continue;
		char *s = strchr(c + l + k, '/');
		if (s) *s = 0; // le premier dossier sous Program Files
		return;
	}
}
int droits_regle(const char *exe, const char *regle) {
	const char *eg = strchr(regle, '=');
	int d = 0, v = 0;
	while (d < NDROITS && (!eg || strlen(nom[d]) != (size_t)(eg - regle) || strncmp(nom[d], regle, eg - regle))) d++;
	while (eg && v < 3 && strcmp(eg + 1, choix[v])) v++;
	if (d == NDROITS || v == 3) { fprintf(stderr, "passerelle: --permission network|sound|gamepads|downloads=on|off|auto program.exe\n"); return 2; }
	char p[4200], neuf[4300], cle[4096];
	cle_de(exe, cle, sizeof cle);
	if (strpbrk(cle, "\t\n") || !fichier(p, sizeof p)) { fprintf(stderr, "passerelle: permission not saved\n"); return 1; }
	for (char *s = strchr(p + 1, '/'); s; s = strchr(s + 1, '/')) { *s = 0; mkdir(p, 0700); *s = '/'; }
	snprintf(neuf, sizeof neuf, "%s.neuf", p);
	unlink(neuf);
	int fd = open(neuf, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC | O_NOFOLLOW, 0600);
	FILE *f = fd >= 0 ? fdopen(fd, "w") : NULL;
	if (!f) { perror("passerelle: permissions"); return 1; }
	char *t = lire(), *fin, suite[256] = "";
	size_t lc = strlen(cle), kn = strlen(nom[d]);
	for (char *l = t; *l; l = *fin ? fin + 1 : fin) {
		fin = l + strcspn(l, "\n");
		size_t k = strcspn(l, "\t\n");
		if (k != lc || strncmp(l, cle, lc)) { if (fin > l) fprintf(f, "%.*s\n", (int)(fin - l), l); continue; }
		for (char *m = l + k; m < fin && *m == '\t';) { // garder les autres droits de ce programme
			size_t q = 1 + strcspn(m + 1, "\t\n"), o = strlen(suite);
			if ((strncmp(m + 1, nom[d], kn) || m[1 + kn] != '=') && o + q < sizeof suite) snprintf(suite + o, sizeof suite - o, "%.*s", (int)q, m);
			m += q;
		}
	}
	free(t);
	if (v != AUTO || *suite) { fprintf(f, "%s%s", cle, suite); if (v != AUTO) fprintf(f, "\t%s=%s", nom[d], choix[v]); fputc('\n', f); }
	bool ok = !fflush(f) && !fsync(fd);
	if (fclose(f) || !ok || rename(neuf, p)) { perror("passerelle: permissions"); unlink(neuf); return 1; }
	return 0;
}
