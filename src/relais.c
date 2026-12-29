// Bascule vers la variante dynamique (passerelle-gl) quand le programme dessine en 3D. Seul morceau de la 3D
// que la passerelle statique contient, avec les reponses d'absence (absent3d.c).
#include "noyau.h"
#include <dirent.h>
#include <sys/auxv.h>
#include <sys/wait.h>

void gl_relais(char **argv, const char *exe);

// --- bascule vers la variante dynamique ---------------------------------------------------------
static bool contient(const uint8_t *p, size_t n, const char *s) { // nom de DLL, en ASCII ou en UTF-16, sans casse
	size_t l = strlen(s);
	for (size_t i = 0; i + l <= n; i++) {
		if ((p[i] | 32) != s[0]) continue;
		size_t k = 1;
		while (k < l && (p[i + k] | 32) == (s[k] | 32)) k++;
		if (k == l) return true;
		if (i + 2 * l <= n && !p[i + 1]) {
			for (k = 1; k < l && (p[i + 2 * k] | 32) == (s[k] | 32) && !p[i + 2 * k + 1]; k++) {}
			if (k == l) return true;
		}
	}
	return false;
}
static bool dessine_3d(const char *path) {
	int fd = open(path, O_RDONLY | O_CLOEXEC | O_NONBLOCK);
	struct stat st;
	if (fd < 0 || fstat(fd, &st) || !S_ISREG(st.st_mode) || st.st_size < 64 || st.st_size > 512 << 20) { if (fd >= 0) close(fd); return false; }
	const uint8_t *p = mmap(NULL, st.st_size, PROT_READ, MAP_PRIVATE, fd, 0);
	close(fd);
	if (p == MAP_FAILED) return false;
	static const char *const d[] = {"opengl32.dll", "d3d11.dll", "d3d9.dll", "dxgi.dll", "d3d10.dll", "d3d10_1.dll"};
	bool ok = false;
	for (int i = 0; i < 6 && !ok; i++) ok = contient(p, st.st_size, d[i]);
	munmap((void *)p, st.st_size);
	return ok;
}
static bool copie_fichier(const char *src, const char *dst) { // /run est commun au systeme et aux logiciels du SSD
	struct stat a, b;
	if (stat(src, &a)) return false;
	if (!stat(dst, &b) && b.st_size == a.st_size && b.st_mtime >= a.st_mtime) return true;
	char tmp[600], buf[65536];
	snprintf(tmp, sizeof tmp, "%s.%d", dst, getpid());
	int in = open(src, O_RDONLY | O_CLOEXEC), out = open(tmp, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0755);
	ssize_t n = -1;
	if (in >= 0 && out >= 0) while ((n = read(in, buf, sizeof buf)) > 0) if (write(out, buf, n) != n) { n = -1; break; }
	if (out >= 0 && fchmod(out, 0755)) n = -1;
	if (in >= 0) close(in);
	if (out >= 0) close(out);
	if (n || rename(tmp, dst)) { unlink(tmp); return false; }
	return true;
}
// PASSERELLE_GL : autre variante dynamique (essais) ou « non ». Sans lui : /usr/lib/beretos/passerelle-gl, lancee en root
// dans les logiciels du SSD ; le bac a sable s'applique ensuite la-bas comme ici.
void gl_relais(char **argv, const char *exe) {
	const char *env = getenv("PASSERELLE_GL");
	const char *prog = env ? env : "/usr/lib/beretos/passerelle-gl";
	if (sizeof(void *) != 8 || getauxval(AT_BASE) || getenv("PASSERELLE_GL_ICI") || (env && !strcmp(env, "non")) || access(prog, X_OK)) return;
	if (!env && (getuid() || access("/data/logiciels/logiciels.sqsh", F_OK))) return;
	bool oui = dessine_3d(exe);
	if (!oui) { // les DLL livrees avec le programme (moteurs de jeu, SDL...)
		char dir[4096], p[4400];
		snprintf(dir, sizeof dir, "%s", exe);
		char *sl = strrchr(dir, '/');
		DIR *d = sl ? (*sl = 0, opendir(dir)) : NULL;
		int vus = 0;
		for (struct dirent *f; d && !oui && vus < 64 && (f = readdir(d));) {
			size_t n = strlen(f->d_name);
			if (n > 4 && !strcasecmp(f->d_name + n - 4, ".dll")) { vus++; snprintf(p, sizeof p, "%s/%s", dir, f->d_name); oui = dessine_3d(p); }
		}
		if (d) closedir(d);
	}
	if (!oui) return;
	setenv("PASSERELLE_GL_ICI", "1", 1); // jamais de boucle ; les programmes fils restent dans la variante dynamique
	if (env) { execv(prog, argv); return; }
	mkdir("/run/beretos", 0755);
	mkdir("/run/beretos/gl", 0755);
	mkdir("/run/beretos/gl/polices", 0755);
	if (!copie_fichier(prog, "/run/beretos/gl/passerelle")) return;
	copie_fichier("/usr/bin/passerelle32", "/run/beretos/gl/passerelle32");
	copie_fichier("/usr/lib/beretos/passerelle-tls", "/run/beretos/gl/passerelle-tls"); // HTTPS (http.c)
	DIR *d = opendir("/usr/share/beretos");
	for (struct dirent *f; d && (f = readdir(d));) {
		char a[600], b[600];
		if (f->d_name[0] == '.') continue;
		snprintf(a, sizeof a, "/usr/share/beretos/%s", f->d_name);
		snprintf(b, sizeof b, "/run/beretos/gl/polices/%s", f->d_name);
		copie_fichier(a, b);
	}
	if (d) closedir(d);
	setenv("BUREAU_DATA", "/run/beretos/gl/polices", 1);
	int n = 0;
	while (argv[n]) n++;
	char **v = calloc(n + 3, sizeof *v);
	v[0] = "atelier";
	v[1] = "/run/beretos/gl/passerelle";
	memcpy(v + 2, argv + 1, (n - 1) * sizeof *v);
	// les logiciels absents ou abimes : le programme doit quand meme demarrer (sans 3D)
	pid_t p = fork();
	if (!p) { execlp("atelier", "atelier", "true", (char *)NULL); _exit(127); }
	int st = 1;
	if (p > 0) while (waitpid(p, &st, 0) < 0 && errno == EINTR) {}
	if (!st) execvp("atelier", v);
	free(v);
}
