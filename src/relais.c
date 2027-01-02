// Bascule vers la variante dynamique (passerelle-gl) quand le programme dessine en 3D. Un programme 32 bits garde
// passerelle32, placee dans les logiciels du SSD ou son serveur 3D (gl32_serveur.c) peut charger Mesa.
#include "noyau.h"
#include "usage.h"
#include <dirent.h>
#include <sys/auxv.h>
#include <sys/wait.h>

void gl_relais(char **argv, const char *exe);
bool copie_fichier(const char *src, const char *dst);

// --- bascule vers la variante dynamique ---------------------------------------------------------
bool copie_fichier(const char *src, const char *dst) { // /run est commun au systeme et aux logiciels du SSD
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
	bool p64 = sizeof(void *) == 8;
	// 32 bits avec PASSERELLE_GL : rien a deplacer, le serveur 3D part au premier contexte (gl32_client.c)
	if ((!p64 && env) || getauxval(AT_BASE) || getenv("PASSERELLE_GL_ICI") || (env && !strcmp(env, "non")) || access(prog, X_OK)) return;
	if (!env && (getuid() || access("/data/logiciels/logiciels.sqsh", F_OK))) return;
	if (!(usage_programme(exe) & USAGE_3D)) return;
	setenv("PASSERELLE_GL_ICI", "1", 1); // jamais de boucle ; les programmes fils restent dans la variante dynamique
	if (env) { execv(prog, argv); return; }
	mkdir("/run/beretos", 0755);
	mkdir("/run/beretos/gl", 0755);
	mkdir("/run/beretos/gl/polices", 0755);
	if (!copie_fichier(prog, "/run/beretos/gl/passerelle")) return;
	if (!copie_fichier("/usr/bin/passerelle32", "/run/beretos/gl/passerelle32") && !p64) return;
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
	v[1] = p64 ? "/run/beretos/gl/passerelle" : "/run/beretos/gl/passerelle32"; // 32 bits : le serveur 3D sera a cote
	memcpy(v + 2, argv + 1, (n - 1) * sizeof *v);
	// les logiciels absents ou abimes : le programme doit quand meme demarrer (sans 3D)
	pid_t p = fork();
	if (!p) { execlp("atelier", "atelier", "true", (char *)NULL); _exit(127); }
	int st = 1;
	if (p > 0) while (waitpid(p, &st, 0) < 0 && errno == EINTR) {}
	if (!st) execvp("atelier", v);
	free(v);
}
