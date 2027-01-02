// Windows ne distingue pas la casse : on corrige chaque composant qui n'existe pas tel quel.
// On part de la fin : le plus souvent tout le dossier existe et seul le dernier nom est a chercher (ou n'existe pas).
#include "passe.h"
#include "casse.h"
#include <dirent.h>
#include <time.h>

// Les grands dossiers deja lus (plus d'un bloc), noms tries : revalides par la date de changement, qu'aucun programme
// ne peut reculer. Un dossier change depuis moins de 100 ms n'est pas garde : l'horloge des fichiers avance par a-coups.
typedef struct { dev_t dev; ino_t ino; struct timespec ct; char *noms; char **v; int n; } Liste;
static Liste listes[4];
static pthread_mutex_t verrou = PTHREAD_MUTEX_INITIALIZER;
static int ordre(const void *a, const void *b) { return strcasecmp(*(char *const *)a, *(char *const *)b); }
static bool meme(const Liste *l, const struct stat *st) { return l->v && l->dev == st->st_dev && l->ino == st->st_ino && l->ct.tv_sec == st->st_ctim.tv_sec && l->ct.tv_nsec == st->st_ctim.tv_nsec; }
static void garde(DIR *d, const struct stat *st) {
	size_t pris = 0, place = 0;
	int n = 0;
	char *noms = NULL;
	struct dirent *e;
	rewinddir(d);
	while ((e = readdir(d))) {
		size_t k = strlen(e->d_name) + 1;
		if (pris + k > place) { char *x = realloc(noms, place = (place + k) * 2); if (!x) { free(noms); return; } noms = x; }
		memcpy(noms + pris, e->d_name, k);
		pris += k; n++;
	}
	char **v = malloc(n * sizeof *v);
	if (!v) { free(noms); return; }
	for (size_t i = 0, at = 0; i < (size_t)n; i++, at += strlen(noms + at) + 1) v[i] = noms + at;
	qsort(v, n, sizeof *v, ordre);
	static int suivant;
	pthread_mutex_lock(&verrou);
	Liste *l = &listes[suivant++ & 3];
	for (int i = 0; i < 4; i++) if (listes[i].v && listes[i].dev == st->st_dev && listes[i].ino == st->st_ino) l = &listes[i];
	free(l->noms); free(l->v);
	*l = (Liste){st->st_dev, st->st_ino, st->st_ctim, noms, v, n};
	pthread_mutex_unlock(&verrou);
}
// Cherche « nom » sans casse dans le dossier « dossier », et recopie la casse du disque.
static bool cherche(const char *dossier, char *nom) {
	struct stat st;
	size_t long_nom = strlen(nom);
	if (listes[0].v && !stat(dossier, &st)) {
		pthread_mutex_lock(&verrou);
		for (int i = 0; i < 4; i++)
			if (meme(&listes[i], &st)) {
				char **r = bsearch(&nom, listes[i].v, listes[i].n, sizeof *r, ordre);
				if (r) memcpy(nom, *r, long_nom);
				pthread_mutex_unlock(&verrou);
				return r != NULL;
			}
		pthread_mutex_unlock(&verrou);
	}
	DIR *d = opendir(dossier);
	if (!d) return false;
	struct dirent *e;
	bool trouve = false;
	int vus = 0;
	while (!trouve && (e = readdir(d))) { vus++; if (!strcasecmp(e->d_name, nom)) { memcpy(nom, e->d_name, long_nom); trouve = true; } }
	if (vus > 100 && !fstat(dirfd(d), &st) && st.st_size > 4096) { // plus d'un bloc : il vaut d'etre garde
		struct timespec t;
		clock_gettime(CLOCK_REALTIME_COARSE, &t);
		if ((t.tv_sec - st.st_ctim.tv_sec) * 1000000000ll + t.tv_nsec - st.st_ctim.tv_nsec > 100000000) garde(d, &st);
	}
	closedir(d);
	return trouve;
}
bool casse_disque(char *p, bool absent) {
	struct stat st;
	if (!absent && !lstat(p, &st)) return false;
	// recule jusqu'au plus long debut qui existe ; « a » : premier morceau a chercher
	char *a = p + strlen(p);
	for (;;) {
		while (a > p && a[-1] != '/') a--;
		if (a <= p + 1) break; // dossier courant ou racine
		a[-1] = 0;
		int r = lstat(p, &st);
		a[-1] = '/';
		if (!r) break;
		a--;
	}
	bool change = false, connu_absent = true;
	for (;;) {
		char *b = strchr(a, '/');
		if (b) *b = 0;
		if (*a && (connu_absent || lstat(p, &st))) {
			bool ok;
			if (a == p) ok = cherche(".", a);
			else if (a == p + 1) { char nom[256]; snprintf(nom, sizeof nom, "%s", a); ok = cherche("/", nom); if (ok) memcpy(a, nom, strlen(a)); }
			else { a[-1] = 0; ok = cherche(p, a); a[-1] = '/'; }
			if (!ok) { if (b) *b = '/'; return change; }
			change = true;
		}
		connu_absent = false;
		if (!b) return change;
		*b = '/';
		a = b + 1;
	}
}
