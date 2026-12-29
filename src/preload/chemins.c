// Chargee dans le moteur .NET (LD_PRELOAD) : les programmes ecrivent des chemins de Windows (« C:\Users\... »,
// « donnees\Config.XML »). Seuls les arguments qui SONT des chemins passent ici, au moment d'ouvrir un fichier :
// aucune autre chaine n'est touchee. Un nom qui existe tel quel n'est jamais change.
#define _GNU_SOURCE
#include <ctype.h>
#include <dirent.h>
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>

#define MAXP 4096
#define VRAI(nom, type) static type vrai_##nom; if (!vrai_##nom) vrai_##nom = (type)dlsym(RTLD_NEXT, #nom)
typedef int (*f_stat)(const char *, struct stat *);
typedef DIR *(*f_opendir)(const char *);

static int existe(const char *p) { struct stat st; VRAI(lstat, f_stat); return !vrai_lstat(p, &st); }
static int sous(const char *p, const char *d) { size_t n = d ? strlen(d) : 0; return n && !strncmp(p, d, n) && (!p[n] || p[n] == '/'); }
// Windows ne distingue pas les majuscules : chaque morceau absent est cherche sans en tenir compte.
static void casse(char *p, size_t debut) {
	VRAI(opendir, f_opendir);
	for (char *s = p + debut; *s;) {
		while (*s == '/') s++;
		char *fin = strchrnul(s, '/'), c = *fin;
		*fin = 0;
		if (*s && !existe(p)) {
			char garde = s > p ? s[-1] : 0;
			if (s > p + 1) s[-1] = 0;
			DIR *d = vrai_opendir(s > p + 1 ? p : s > p ? "/" : ".");
			if (s > p + 1) s[-1] = garde;
			int trouve = 0;
			for (struct dirent *e; d && !trouve && (e = readdir(d));) if (!strcasecmp(e->d_name, s)) { memcpy(s, e->d_name, strlen(s)); trouve = 1; }
			if (d) closedir(d);
			if (!trouve) { *fin = c; return; } // a creer : le reste ne peut pas exister
		}
		*fin = c;
		s = fin;
	}
}
static const char *chemin(const char *p, char *out) {
	if (!p || !*p || strlen(p) >= MAXP / 2 || existe(p)) return p;
	const char *c = getenv("CHEMINS_C"), *disque = NULL;
	for (const char *s = p; *s; s++) // « C: » au debut ou apres un separateur (le moteur colle le dossier courant devant)
		if ((s == p || s[-1] == '/' || s[-1] == '\\') && (*s == 'c' || *s == 'C') && s[1] == ':' && (s[2] == '\\' || s[2] == '/' || !s[2])) disque = s;
	int barre = strchr(p, '\\') != NULL;
	size_t n = 0;
	if (disque && c) n = snprintf(out, MAXP, "%s/%s", c, disque[2] ? disque + 3 : "");
	else n = snprintf(out, MAXP, "%s", p);
	if (n >= MAXP) return p;
	for (char *s = out; *s; s++) if (*s == '\\') *s = '/';
	if (disque || barre || sous(out, c) || sous(out, getenv("CHEMINS_APP"))) { casse(out, 0); return out; }
	return p;
}
#define C1(nom, proto, args, ...) int nom proto { char t[MAXP]; typedef int (*f) proto; VRAI(nom, f); path = chemin(path, t); return vrai_##nom args; }
C1(stat, (const char *path, struct stat *b), (path, b))
C1(lstat, (const char *path, struct stat *b), (path, b))
C1(fstatat, (int d, const char *path, struct stat *b, int fl), (d, path, b, fl))
C1(access, (const char *path, int m), (path, m))
C1(faccessat, (int d, const char *path, int m, int fl), (d, path, m, fl))
C1(rmdir, (const char *path), (path))
C1(unlink, (const char *path), (path))
C1(remove, (const char *path), (path))
C1(chdir, (const char *path), (path))
C1(chmod, (const char *path, mode_t m), (path, m))
C1(truncate, (const char *path, off_t l), (path, l))
C1(utimensat, (int d, const char *path, const struct timespec t2[2], int fl), (d, path, t2, fl))
// Directory.CreateDirectory cree les parents en les decoupant aux « / » seulement : avec des « \ » il les manque tous.
int mkdir(const char *path, mode_t m) {
	char t[MAXP];
	typedef int (*f)(const char *, mode_t);
	VRAI(mkdir, f);
	const char *q = chemin(path, t);
	int r = vrai_mkdir(q, m);
	if (r && errno == ENOENT && q == t && strchr(path, '\\')) {
		for (char *s = strchr(t + 1, '/'); s; s = strchr(s + 1, '/')) { *s = 0; vrai_mkdir(t, m); *s = '/'; }
		r = vrai_mkdir(t, m);
	}
	return r;
}
int rename(const char *a, const char *b) {
	char t[MAXP], u[MAXP];
	typedef int (*f)(const char *, const char *);
	VRAI(rename, f);
	return vrai_rename(chemin(a, t), chemin(b, u));
}
int link(const char *a, const char *b) {
	char t[MAXP], u[MAXP];
	typedef int (*f)(const char *, const char *);
	VRAI(link, f);
	return vrai_link(chemin(a, t), chemin(b, u));
}
int open(const char *path, int fl, ...) {
	char t[MAXP];
	typedef int (*f)(const char *, int, ...);
	VRAI(open, f);
	va_list a;
	va_start(a, fl);
	mode_t m = va_arg(a, int);
	va_end(a);
	return vrai_open(chemin(path, t), fl, m);
}
int openat(int d, const char *path, int fl, ...) {
	char t[MAXP];
	typedef int (*f)(int, const char *, int, ...);
	VRAI(openat, f);
	va_list a;
	va_start(a, fl);
	mode_t m = va_arg(a, int);
	va_end(a);
	return vrai_openat(d, chemin(path, t), fl, m);
}
FILE *fopen(const char *path, const char *mode) {
	char t[MAXP];
	typedef FILE *(*f)(const char *, const char *);
	VRAI(fopen, f);
	return vrai_fopen(chemin(path, t), mode);
}
DIR *opendir(const char *path) {
	char t[MAXP];
	VRAI(opendir, f_opendir);
	return vrai_opendir(chemin(path, t));
}
ssize_t readlink(const char *path, char *b, size_t n) {
	char t[MAXP];
	typedef ssize_t (*f)(const char *, char *, size_t);
	VRAI(readlink, f);
	return vrai_readlink(chemin(path, t), b, n);
}
char *realpath(const char *path, char *out) {
	char t[MAXP];
	typedef char *(*f)(const char *, char *);
	VRAI(realpath, f);
	return vrai_realpath(chemin(path, t), out);
}
