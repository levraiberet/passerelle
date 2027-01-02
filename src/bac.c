// Bac a sable : un programme inconnu ne tourne ni en root ni au milieu des donnees du systeme.
#include "noyau.h"
#include "dotnet.h"
#include "droits.h"
#include "garde.h"
#include <dirent.h>
#include <grp.h>
#include <linux/audit.h>
#include <linux/filter.h>
#include <linux/seccomp.h>
#include <sched.h>
#include <stddef.h>
#include <sys/mount.h>
#include <signal.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/prctl.h>
#include <sys/resource.h>
#include <sys/socket.h>
#include <sys/statvfs.h>
#include <sys/syscall.h>
#include <sys/wait.h>

int courtier_fd(void);
#define UID 1000
#ifdef __i386__
#define ARCH AUDIT_ARCH_I386 // toute autre table d'appels (64 bits compris) tue le processus
#else
#define ARCH AUDIT_ARCH_X86_64
#endif

static unsigned coupes; // permissions retirees a ce programme (droits.c)
void bac_coupe(unsigned c) { coupes = c; }

static bool under(const char *p, const char *dir) { size_t n = strlen(dir); return !strncmp(p, dir, n) && (!p[n] || p[n] == '/'); }
static void mkparents(char *p, bool file) {
	for (char *s = strchr(p + 1, '/'); s; s = strchr(s + 1, '/')) { *s = 0; mkdir(p, 0755); *s = '/'; }
	if (file) { int fd = open(p, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0644); if (fd >= 0) close(fd); }
	else mkdir(p, 0755);
}
// Jamais montre a un programme, meme s'il est lance depuis la : cles SSH, Wi-Fi, profils, applis, systeme.
static bool denied(const char *p) {
	static const char *const d[] = {"/data/beretos", "/data/firefox", "/data/maison", "/data/containers", "/data/logiciels", "/atelier", "/run/beretos", "/var/lib/containers", "/proc", "/sys", "/dev"};
	for (size_t i = 0; i < sizeof d / sizeof *d; i++) if (under(p, d[i])) return true;
	return strstr(p, "/.ssh") || strstr(p, "/.mozilla");
}
// Dossiers trop larges : les rendre reviendrait a tout montrer.
static bool wide(const char *p) {
	static const char *const d[] = {"/", "/data", "/data/perso", "/root", "/home", "/mnt", "/tmp", "/run", "/var", "/var/lib", "/var/tmp", "/data/tmp", "/dev/shm", "/media", "/srv", "/run/user", "/run/media"};
	for (size_t i = 0; i < sizeof d / sizeof *d; i++) if (!strcmp(p, d[i])) return true;
	char h[4096];
	const char *e = getenv("HOME");
	return e && realpath(e, h) && !strcmp(p, h); // dossier personnel d'un utilisateur ordinaire
}
static bool single_uid(void) { // espace utilisateur d'essai : un seul identifiant disponible
	FILE *f = fopen("/proc/self/uid_map", "r");
	unsigned long a, b, c = 0;
	if (f) { if (fscanf(f, "%lu %lu %lu", &a, &b, &c) != 3) c = 0; fclose(f); }
	return c == 1;
}
// Ce que le programme a le droit de voir : son dossier, C:, les fichiers donnes en argument, le dossier courant.
typedef struct { char path[1024]; bool ro, file, moteur, moi; int fd; } Vu; // moi : la passerelle
enum { NVUS = 48 };
#define KEEP(p, readonly) do { struct stat st_; if (n < NVUS && !stat(p, &st_)) { snprintf(keep[n].path, 1024, "%s", p); keep[n].ro = readonly; keep[n].file = !S_ISDIR(st_.st_mode); keep[n].moteur = keep[n].moi = false; n++; } } while (0)
static int visibles(Vu *keep, const char *exe, int argc, char **argv, const char *racine, char dir[1024], char cwd[1024]) {
	int n = 0;
	char real[4096];
	const bool lecture = coupes & COUPE_LECTURE;
	if (denied(exe) || (realpath(c_root, real) && (denied(real) || wide(real)))) { fprintf(stderr, "passerelle : %s est dans un dossier protégé, programme non lancé\n", denied(exe) ? exe : c_root); errno = EACCES; return -1; }
	snprintf(dir, 1024, "%s", exe);
	char *s = strrchr(dir, '/');
	if (s && s != dir) *s = 0;
	KEEP(wide(dir) ? exe : dir, true); // le dossier du programme (ses DLL), sauf s'il est trop large
	KEEP(c_root, false);
	ssize_t nx = readlink("/proc/self/exe", real, sizeof real - 1); // la passerelle elle-meme : version 32 bits, HTTPS, polices
	real[nx > 0 ? nx : 0] = 0;
	if ((s = strrchr(real, '/')) && s != real && !denied(real)) { *s = 0; const int k = n; if (!wide(real)) KEEP(real, true); if (n > k) keep[k].moi = true; }
	if (!(coupes >> DROIT_TELECHARGEMENTS & 1)) KEEP("/data/Téléchargements", lecture);
	// Le moteur .NET, en lecture seule : celui qu'on lance, ou un programme .NET lance par ce programme Windows.
	int avant = n;
	KEEP(racine ? racine : dn_racine(), true);
	if (n > avant) keep[avant].moteur = true;
	for (int i = 0; i < argc; i++) // les fichiers donnes en argument (double-clic sur un document)
		if (argv[i][0] != '-' && realpath(argv[i], real) && !denied(real) && !wide(real)) KEEP(real, lecture);
	if (!getcwd(cwd, 1024)) strcpy(cwd, "/");
	if (!denied(cwd) && !wide(cwd) && !(coupes >> DROIT_DOSSIER & 1)) KEEP(cwd, lecture);
	for (int i = 0; i < n; i++) for (int j = i + 1; j < n; j++) if (!strcmp(keep[i].path, keep[j].path)) { keep[i].ro &= keep[j].ro; keep[i].moteur &= keep[j].moteur; keep[i].moi &= keep[j].moi; keep[j--] = keep[--n]; }
	// Deja visible avec C: ; un montage de plus en ferait un dossier impossible a effacer (le desinstalleur laissait le sien).
	for (int i = 0; i < n; i++) if (strcmp(keep[i].path, c_root) && under(keep[i].path, c_root)) keep[i--] = keep[--n];
	return n;
}
static bool montre(const Vu *keep, int n, const char *p) { for (int i = 0; i < n; i++) if (!keep[i].file && under(p, keep[i].path)) return true; return false; }
static const char *ecran_prise(char *t, size_t n) { // prise Wayland de la session
	const char *w = getenv("WAYLAND_DISPLAY"), *x = getenv("XDG_RUNTIME_DIR");
	if (!w || !*w || (*w != '/' && (!x || *x != '/'))) return NULL;
	if (*w == '/') snprintf(t, n, "%s", w); else snprintf(t, n, "%s/%s", x, w);
	return t;
}
// Dossier courant hors de portee : le programme demarre dans son dossier personnel Windows, ou il peut ecrire.
static void demarre_dans(const Vu *keep, int n, const char *cwd, const char *dir) {
	char p[4096];
	if (!denied(cwd) && !wide(cwd) && montre(keep, n, cwd) && !chdir(cwd)) return;
	snprintf(p, sizeof p, "%s/Users/beret", c_root);
	if (chdir(p)) { if (chdir(dir)) {} }
}
static int lecture_seule(const char *p) { // un utilisateur ordinaire doit garder les restrictions deja posees sur ce disque
	struct statvfs v;
	if (statvfs(p, &v)) return -1;
	unsigned long m = (v.f_flag & ST_NOSUID ? MS_NOSUID : 0) | (v.f_flag & ST_NODEV ? MS_NODEV : 0) | (v.f_flag & ST_NOEXEC ? MS_NOEXEC : 0) | (v.f_flag & ST_NOATIME ? MS_NOATIME : 0) | (v.f_flag & ST_NODIRATIME ? MS_NODIRATIME : 0) | (v.f_flag & ST_RELATIME ? MS_RELATIME : 0);
	return mount(NULL, p, NULL, MS_BIND | MS_REMOUNT | MS_RDONLY | m, NULL);
}
static const char *const systeme_run[] = {"/run/systemd/resolve", "/run/resolvconf", "/run/NetworkManager/resolv.conf", "/run/udev", "/run/beretos", NULL};
// Cache les donnees (tmpfs), puis remet seulement ce que le programme a le droit de voir.
static int isolate(const char *exe, int argc, char **argv, const char *racine) {
	// « /run » : D-Bus, Docker, agents de cles de la session. Un programme qui leur parle ferait tout ce que l'utilisateur peut faire.
	static const char *const hide[] = {"/data", "/root", "/home", "/mnt", "/media", "/srv", "/atelier", "/var/lib/containers", "/run/beretos/ssh", "/run/podman", "/run/user", "/run", "/tmp", "/var/tmp", "/dev/shm"};
	enum { HIDE = sizeof hide / sizeof *hide, PRIVATE = HIDE - 3, RUN = PRIVATE - 1 }; // les trois derniers restent ecrivables
	static Vu keep[NVUS];
	char dir[1024], cwd[1024], t[1024];
	const bool session = single_uid(); // vrai root (BeretOS) : /run garde ses services, l'identifiant 1000 n'y a pas de droits
	int n = visibles(keep, exe, argc, argv, racine, dir, cwd);
	if (n < 0) return -1;
	if (ecran_prise(t, sizeof t) && (session || under(t, "/run/user"))) KEEP(t, true);
	if (session) for (const char *const *r = systeme_run; *r; r++) KEEP(*r, true);
	if (unshare(CLONE_NEWNS) || mount(NULL, "/", NULL, MS_REC | MS_PRIVATE, NULL)) return -1;
	for (int i = 0; i < n; i++) {
		if ((keep[i].fd = open(keep[i].path, O_PATH | O_CLOEXEC)) < 0) return -1;
		// Un programme deja lance a pu remplacer le dossier par un lien depuis les controles : c'est le dossier ouvert qui compte.
		char lien[64], vrai[4096];
		snprintf(lien, sizeof lien, "/proc/self/fd/%d", keep[i].fd);
		ssize_t k = readlink(lien, vrai, sizeof vrai - 1);
		if (k <= 0) return -1;
		vrai[k] = 0;
		if (!keep[i].moteur && strcmp(vrai, keep[i].path) && (denied(vrai) || wide(vrai))) { errno = EACCES; return -1; }
	}
	for (size_t h = 0; h < HIDE; h++) {
		if (h == RUN && !session) continue;
		struct stat st;
		if (lstat(hide[h], &st) || !S_ISDIR(st.st_mode)) continue;
		if (mount("tmpfs", hide[h], "tmpfs", MS_NOSUID | MS_NODEV, h < PRIVATE ? "mode=755,size=16m" : "mode=1777,size=50%")) return -1;
	}
	// les dossiers les plus courts d'abord, pour que les plus precis restent au-dessus
	for (int i = 0; i < n; i++) for (int j = i + 1; j < n; j++) if (strlen(keep[j].path) < strlen(keep[i].path)) { typeof(*keep) t = keep[i]; keep[i] = keep[j]; keep[j] = t; }
	for (int i = 0; i < n; i++) {
		bool hidden = false;
		for (size_t h = 0; h < HIDE; h++) hidden |= (h != RUN || session) && under(keep[i].path, hide[h]);
		if (!hidden && (!keep[i].ro || keep[i].moi)) continue;
		char src[64], dst[1024];
		snprintf(src, sizeof src, "/proc/self/fd/%d", keep[i].fd);
		snprintf(dst, sizeof dst, "%s", keep[i].path);
		if (access(dst, F_OK)) mkparents(dst, keep[i].file);
		if (mount(src, dst, NULL, MS_BIND | MS_REC, NULL)) return -1;
		if (keep[i].ro && !under(keep[i].path, c_root) && lecture_seule(dst) && (!session || coupes & COUPE_LECTURE)) return -1;
		static const char *const secret[] = {".ssh", ".mozilla"};
		for (int k = 0; k < 2; k++) {
			char p[1100];
			snprintf(p, sizeof p, "%s/%s", dst, secret[k]);
			if (!keep[i].file && !access(p, F_OK) && mount("tmpfs", p, "tmpfs", MS_RDONLY, "size=4k")) return -1;
		}
	}
	for (size_t h = 0; h < PRIVATE; h++) if (h != RUN || session) mount(NULL, hide[h], NULL, MS_REMOUNT | MS_BIND | MS_RDONLY, NULL);
	// Dossier courant refuse, mais hors des dossiers caches ci-dessus (/travail...) : le cacher lui aussi.
	if (coupes >> DROIT_DOSSIER & 1 && !wide(cwd) && !denied(cwd) && !montre(keep, n, cwd) && !access(cwd, F_OK)) {
		bool dessus = false;
		for (int i = 0; i < n; i++) dessus |= under(keep[i].path, cwd);
		if (dessus ? mount(cwd, cwd, NULL, MS_BIND | MS_REC, NULL) || lecture_seule(cwd) : mount("tmpfs", cwd, "tmpfs", MS_RDONLY, "size=4k")) return -1;
	}
	demarre_dans(keep, n, cwd, dir);
	return 0;
}
// Sans espaces de noms (Ubuntu recent, conteneurs) : Landlock, que le noyau offre a tout utilisateur. Tout est ferme, sauf
// cette liste. Pas de /tmp prive : le programme a C:\Windows\Temp. Rend la version de Landlock, 0 s'il manque.
static int repli(const char *exe, int argc, char **argv) {
	static Vu keep[NVUS];
	static const char *const lis[] = {"/usr", "/bin", "/sbin", "/lib", "/lib32", "/lib64", "/libx32", "/etc", "/opt", "/nix/store", "/gnu/store", "/proc", "/sys"};
	static const char *const ecris[] = {"/dev/null", "/dev/zero", "/dev/full", "/dev/random", "/dev/urandom", "/dev/tty", "/dev/pts", "/dev/ptmx", "/dev/dri", "/dev/nvidiactl", "/dev/nvidia0", "/dev/nvidia-modeset", "/dev/snd", "/dev/input"};
	const char *lire[NVUS + 32], *ecrire[NVUS + 32];
	char dir[1024], cwd[1024], moi[64], *aide[] = {getenv("PASSERELLE_CA"), getenv("BUREAU_DATA")};
	int v = landlock_version(), l = 0, e = 0;
	if (!v) return 0;
	int n = visibles(keep, exe, argc, argv, NULL, dir, cwd);
	if (n < 0) return -1;
	snprintf(moi, sizeof moi, "/dev/shm/passerelle-%u", (unsigned)getuid()); // objets nommes, tubes, messages entre fenetres
	struct stat st;
	mkdir(moi, 0700);
	if (lstat(moi, &st) ? errno != ENOENT : !S_ISDIR(st.st_mode) || st.st_uid != getuid()) { fprintf(stderr, "passerelle : %s n'est pas à vous, programme non lancé\n", moi); errno = EACCES; return -1; }
	ecrire[e++] = moi;
	for (size_t i = 0; i < sizeof ecris / sizeof *ecris; i++) ecrire[e++] = ecris[i];
	for (size_t i = 0; i < sizeof lis / sizeof *lis; i++) lire[l++] = lis[i];
	for (const char *const *r = systeme_run; *r; r++) lire[l++] = *r;
	for (int i = 0; i < 2; i++) if (aide[i] && *aide[i]) lire[l++] = aide[i];
	for (int i = 0; i < n; i++) if (keep[i].ro) lire[l++] = keep[i].path; else ecrire[e++] = keep[i].path;
	lire[l] = ecrire[e] = NULL;
	demarre_dans(keep, n, cwd, dir);
	return landlock_fichiers(lire, ecrire) ? -1 : v;
}
// Appels systeme dont un programme Windows n'a jamais besoin. Le filtre couvre les deux tables, 64 et 32 bits :
// un programme peut basculer de l'une a l'autre, et un programme 32 bits peut lancer un programme 64 bits (et l'inverse).
static const int no64[] = {101, 165, 166, 155, 161, 272, 308, 169, 246, 175, 313, 176, 167, 168, 321, 298, 250, 248, 249, 323, 310, 311, 163, 179, 304, 164, 227, 320, 428, 429, 430, 431, 432, 433, 442, 425, 426, 427}; // puis horloge, kexec_file_load, nouvelle API de montage, io_uring (il ouvrirait des prises sans passer par ce filtre)
static const int no32[] = {26, 21, 52, 217, 61, 310, 346, 88, 283, 128, 350, 129, 87, 115, 357, 336, 288, 286, 287, 374, 347, 348, 51, 131, 342, 79, 264, 404, 25, 22, 166, 113, 428, 429, 430, 431, 432, 433, 442, 425, 426, 427};
#ifdef __i386__
_Static_assert(SYS_ptrace == 26, "ptrace"); _Static_assert(SYS_mount == 21, "mount"); _Static_assert(SYS_umount2 == 52, "umount2"); _Static_assert(SYS_pivot_root == 217, "pivot_root"); _Static_assert(SYS_chroot == 61, "chroot"); _Static_assert(SYS_unshare == 310, "unshare"); _Static_assert(SYS_setns == 346, "setns"); _Static_assert(SYS_reboot == 88, "reboot"); _Static_assert(SYS_kexec_load == 283, "kexec_load"); _Static_assert(SYS_init_module == 128, "init_module"); _Static_assert(SYS_finit_module == 350, "finit_module"); _Static_assert(SYS_delete_module == 129, "delete_module"); _Static_assert(SYS_swapon == 87, "swapon"); _Static_assert(SYS_swapoff == 115, "swapoff"); _Static_assert(SYS_bpf == 357, "bpf"); _Static_assert(SYS_perf_event_open == 336, "perf_event_open"); _Static_assert(SYS_keyctl == 288, "keyctl"); _Static_assert(SYS_add_key == 286, "add_key"); _Static_assert(SYS_request_key == 287, "request_key"); _Static_assert(SYS_userfaultfd == 374, "userfaultfd"); _Static_assert(SYS_process_vm_readv == 347, "process_vm_readv"); _Static_assert(SYS_process_vm_writev == 348, "process_vm_writev"); _Static_assert(SYS_acct == 51, "acct"); _Static_assert(SYS_quotactl == 131, "quotactl"); _Static_assert(SYS_open_by_handle_at == 342, "open_by_handle_at");
#else
_Static_assert(SYS_ptrace == 101, "ptrace"); _Static_assert(SYS_mount == 165, "mount"); _Static_assert(SYS_umount2 == 166, "umount2"); _Static_assert(SYS_pivot_root == 155, "pivot_root"); _Static_assert(SYS_chroot == 161, "chroot"); _Static_assert(SYS_unshare == 272, "unshare"); _Static_assert(SYS_setns == 308, "setns"); _Static_assert(SYS_reboot == 169, "reboot"); _Static_assert(SYS_kexec_load == 246, "kexec_load"); _Static_assert(SYS_init_module == 175, "init_module"); _Static_assert(SYS_finit_module == 313, "finit_module"); _Static_assert(SYS_delete_module == 176, "delete_module"); _Static_assert(SYS_swapon == 167, "swapon"); _Static_assert(SYS_swapoff == 168, "swapoff"); _Static_assert(SYS_bpf == 321, "bpf"); _Static_assert(SYS_perf_event_open == 298, "perf_event_open"); _Static_assert(SYS_keyctl == 250, "keyctl"); _Static_assert(SYS_add_key == 248, "add_key"); _Static_assert(SYS_request_key == 249, "request_key"); _Static_assert(SYS_userfaultfd == 323, "userfaultfd"); _Static_assert(SYS_process_vm_readv == 310, "process_vm_readv"); _Static_assert(SYS_process_vm_writev == 311, "process_vm_writev"); _Static_assert(SYS_acct == 163, "acct"); _Static_assert(SYS_quotactl == 179, "quotactl"); _Static_assert(SYS_open_by_handle_at == 304, "open_by_handle_at");
#endif
#define OP(c, k) f[n++] = (struct sock_filter)BPF_STMT(c, k)
#define SI(c, k, vrai, faux) f[n++] = (struct sock_filter)BPF_JUMP(c, k, vrai, faux)
#define LIRE(champ) OP(BPF_LD | BPF_W | BPF_ABS, offsetof(struct seccomp_data, champ))
#define RENDRE(v) OP(BPF_RET | BPF_K, v)
#define NON(e) RENDRE(SECCOMP_RET_ERRNO | (e))
#define EGAL(k, vrai, faux) SI(BPF_JMP | BPF_JEQ | BPF_K, k, vrai, faux)
typedef struct { int socket, connect, sendto, sendmsg, sendmmsg, socketcall, truncate, truncate64; } Appels;
// Reseau. Chaque bloc « si c'est cet appel » finit toujours par une reponse : le numero d'appel reste charge pour le suivant.
// socketcall (32 bits) cache ses arguments au filtre : refuse, la bibliotheque C prend alors les appels directs.
static int reseau(struct sock_filter *f, Appels a, bool garde, bool tronque) {
	int n = 0;
	const bool portee = coupes & (COUPE_INTERNET_SEUL | COUPE_LOCAL_SEUL), coupe = coupes >> DROIT_RESEAU & 1;
	if (a.socketcall && (coupe || garde)) { EGAL(a.socketcall, 0, 1); NON(ENOSYS); }
	if (coupe) { EGAL(a.socket, 0, 4); LIRE(args[0]); EGAL(AF_UNIX, 0, 1); RENDRE(SECCOMP_RET_ALLOW); NON(ENETDOWN); }
	else if (portee) { // TCP seulement : chaque connexion passe par le gardien, un datagramme lui echapperait
		EGAL(a.socket, 0, 13); LIRE(args[0]);
		EGAL(AF_UNIX, 10, 0); EGAL(AF_NETLINK, 9, 0); EGAL(AF_INET, 1, 0); EGAL(AF_INET6, 0, 6);
		LIRE(args[1]); OP(BPF_ALU | BPF_AND | BPF_K, 0xf); EGAL(SOCK_STREAM, 0, 3);
		LIRE(args[2]); EGAL(0, 2, 0); EGAL(6, 1, 0);
		NON(EACCES); RENDRE(SECCOMP_RET_ALLOW);
		// TCP Fast Open : un envoi qui connecte
		const int envoi[][2] = {{a.sendto, 3}, {a.sendmsg, 2}, {a.sendmmsg, 3}};
		for (int i = 0; i < 3; i++) { EGAL(envoi[i][0], 0, 4); LIRE(args[envoi[i][1]]); SI(BPF_JMP | BPF_JSET | BPF_K, 0x20000000, 0, 1); NON(EPERM); RENDRE(SECCOMP_RET_ALLOW); }
	}
	if (garde) { EGAL(a.connect, 0, 1); RENDRE(SECCOMP_RET_USER_NOTIF); }
	if (tronque) { EGAL(a.truncate, 1, 0); EGAL(a.truncate64, 0, 1); NON(EPERM); } // Landlock ne le voit pas avant sa version 3
	return n;
}
static int seccomp(bool garde, bool tronque) {
	struct sock_filter f[256], r64[64], r32[64];
	int n = 0, k64 = sizeof no64 / sizeof *no64, k32 = sizeof no32 / sizeof *no32;
	const int x64 = reseau(r64, (Appels){41, 42, 44, 46, 307, 0, 76, 76}, garde, tronque), x32 = reseau(r32, (Appels){359, 362, 369, 370, 345, 102, 92, 193}, garde, tronque);
	LIRE(arch);
	EGAL(AUDIT_ARCH_X86_64, 0, k64 + x64 + 4); // bloc 64 bits : charger, x32, liste, deux sorties
	LIRE(nr);
	SI(BPF_JMP | BPF_JGE | BPF_K, 0x40000000, k64 + x64 + 1, 0); // x32 : refuse
	for (int i = 0; i < k64; i++) EGAL(no64[i], k64 + x64 - i, 0);
	for (int i = 0; i < x64; i++) f[n++] = r64[i];
	RENDRE(SECCOMP_RET_ALLOW);
	NON(EPERM);
	EGAL(AUDIT_ARCH_I386, 1, 0);
	RENDRE(SECCOMP_RET_KILL_PROCESS);
	LIRE(nr);
	for (int i = 0; i < k32; i++) EGAL(no32[i], k32 + x32 - i, 0);
	for (int i = 0; i < x32; i++) f[n++] = r32[i];
	RENDRE(SECCOMP_RET_ALLOW);
	NON(EPERM);
	struct sock_fprog p = {n, f};
	if (!garde) {
		if (prctl(PR_SET_SECCOMP, SECCOMP_MODE_FILTER, &p)) { perror("passerelle : seccomp"); _exit(126); }
		return 0;
	}
	int e = syscall(SYS_seccomp, SECCOMP_SET_MODE_FILTER, SECCOMP_FILTER_FLAG_NEW_LISTENER, &p);
	if (e < 0) return -1;
	int r = garde_donne(e);
	close(e); // le programme ne doit pas pouvoir repondre a sa place
	if (r) { fprintf(stderr, "passerelle : gardien des connexions muet, programme non lancé\n"); _exit(126); }
	return 0;
}
// Donne un dossier et son contenu a l'utilisateur sans droits. De descripteur en descripteur, sans jamais suivre un lien ni
// changer de disque : un programme qui tourne deja ne peut pas y glisser un fichier du systeme. Ferme d.
static int donne(int d, dev_t disque, int fond) {
	DIR *r = fdopendir(d);
	if (!r) { close(d); return -1; }
	int mal = 0;
	for (struct dirent *e; (e = readdir(r));) {
		struct stat st;
		if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
		if (fstatat(d, e->d_name, &st, AT_SYMLINK_NOFOLLOW)) { mal = -1; continue; }
		if (st.st_dev != disque) continue;
		if (S_ISDIR(st.st_mode)) {
			int s = fond < 64 ? openat(d, e->d_name, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC) : -1;
			if (s < 0 || donne(s, disque, fond + 1)) mal = -1;
		} else if (fchownat(d, e->d_name, UID, UID, AT_SYMLINK_NOFOLLOW)) mal = -1;
	}
	if (fchown(d, UID, UID)) mal = -1; // en dernier : tant que ce n'est pas fini, le prochain lancement recommence
	closedir(r);
	return mal;
}
// Les deux processus qui ne font qu'attendre le programme : plus aucun droit de root (sauf lui transmettre un signal), et
// seulement les appels systeme de l'attente. Tout le reste est refuse.
static void attend_sans_droits(void) {
	struct { uint32_t version; int pid; } h = {0x20080522, 0};
	struct { uint32_t effectif, permis, herite; } z[2] = {{1u << 5, 1u << 5, 0}}; // CAP_KILL
	for (int k = 0; k < 64 && !prctl(PR_CAPBSET_DROP, k, 0, 0, 0); k++) {}
	if (syscall(SYS_capset, &h, z) || prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0)) { perror("passerelle : droits du lanceur"); _exit(126); }
	static const int ok[] = {SYS_wait4, SYS_kill, SYS_tkill, SYS_tgkill, SYS_getpid, SYS_gettid, SYS_rt_sigaction, SYS_rt_sigprocmask, SYS_rt_sigreturn, SYS_restart_syscall,
		SYS_flock, SYS_unlinkat, SYS_close, SYS_exit, SYS_exit_group,
#ifdef __i386__
		SYS_waitpid, SYS_sigreturn,
#endif
	};
	struct sock_filter f[32];
	int n = 0, k = sizeof ok / sizeof *ok;
	LIRE(arch); SI(BPF_JMP | BPF_JEQ | BPF_K, ARCH, 1, 0); OP(BPF_RET | BPF_K, SECCOMP_RET_KILL_PROCESS);
	LIRE(nr);
	for (int i = 0; i < k; i++) SI(BPF_JMP | BPF_JEQ | BPF_K, ok[i], k - i, 0);
	OP(BPF_RET | BPF_K, SECCOMP_RET_ERRNO | EPERM);
	OP(BPF_RET | BPF_K, SECCOMP_RET_ALLOW);
	struct sock_fprog p = {n, f};
	if (prctl(PR_SET_SECCOMP, SECCOMP_MODE_FILTER, &p)) { perror("passerelle : seccomp du lanceur"); _exit(126); }
}
// Analyse d'un fichier non fiable : plus de droits, plus d'ouverture, de reseau, de programme ni de memoire executable.
int bac_analyse(void) {
	if (!geteuid() && !single_uid()) {
		uid_t r, e, s;
		if (setgroups(0, NULL) || setresgid(UID, UID, UID) || setresuid(UID, UID, UID)) return -1;
		if (getresuid(&r, &e, &s) || r != UID || e != UID || s != UID || !setuid(0)) return -1;
	}
	static const struct { int res; rlim_t max; } lim[] = {{RLIMIT_CPU, 10}, {RLIMIT_AS, 1536ul << 20}, {RLIMIT_FSIZE, 16 << 20}, {RLIMIT_CORE, 0}};
	for (int i = 0; i < 4; i++) {
		struct rlimit l;
		if (getrlimit(lim[i].res, &l)) return -1;
		if (l.rlim_max > lim[i].max) l.rlim_max = lim[i].max;
		l.rlim_cur = l.rlim_max;
		if (setrlimit(lim[i].res, &l)) return -1;
	}
	if (prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0)) return -1;
	static const int ok[] = {SYS_read, SYS_readv, SYS_write, SYS_writev, SYS_close, SYS_munmap, SYS_brk, SYS_mremap, SYS_madvise, SYS_futex, SYS_rt_sigprocmask, SYS_rt_sigreturn, SYS_exit, SYS_exit_group,
#ifdef __i386__
		SYS__llseek, SYS_lseek, SYS_futex_time64, SYS_clock_gettime32, SYS_clock_gettime64, SYS_sigreturn,
#else
		SYS_lseek, SYS_clock_gettime,
#endif
	};
#ifdef __i386__
#define SYS_PROJETER SYS_mmap2
#else
#define SYS_PROJETER SYS_mmap
#endif
	struct sock_filter f[64];
	int n = 0;
	LIRE(arch); SI(BPF_JMP | BPF_JEQ | BPF_K, ARCH, 1, 0); OP(BPF_RET | BPF_K, SECCOMP_RET_KILL_PROCESS);
	LIRE(nr);
	for (int i = 0, k = sizeof ok / sizeof *ok; i < k; i++) { SI(BPF_JMP | BPF_JEQ | BPF_K, ok[i], 0, 1); OP(BPF_RET | BPF_K, SECCOMP_RET_ALLOW); }
	SI(BPF_JMP | BPF_JEQ | BPF_K, SYS_PROJETER, 1, 0); // mmap et mprotect : jamais executable
	SI(BPF_JMP | BPF_JEQ | BPF_K, SYS_mprotect, 0, 3);
	LIRE(args[2]); SI(BPF_JMP | BPF_JSET | BPF_K, PROT_EXEC, 4, 0); OP(BPF_RET | BPF_K, SECCOMP_RET_ALLOW);
	SI(BPF_JMP | BPF_JEQ | BPF_K, SYS_ioctl, 0, 2); // stdio demande seulement si la sortie est un terminal
	LIRE(args[1]); SI(BPF_JMP | BPF_JEQ | BPF_K, TIOCGWINSZ, 1, 0);
	OP(BPF_RET | BPF_K, SECCOMP_RET_KILL_PROCESS);
	OP(BPF_RET | BPF_K, SECCOMP_RET_ALLOW);
	struct sock_fprog p = {n, f};
	return prctl(PR_SET_SECCOMP, SECCOMP_MODE_FILTER, &p);
}
static pid_t cible;
static void passe(int sig) { if (cible > 0) kill(cible, sig); }
static void relaie(pid_t p) {
	cible = p;
	static const int sigs[] = {SIGINT, SIGTERM, SIGHUP, SIGQUIT};
	for (int i = 0; i < 4; i++) sigaction(sigs[i], &(struct sigaction){.sa_handler = passe, .sa_flags = SA_RESTART}, NULL);
}
static void finis(int st) {
	if (WIFSIGNALED(st)) { signal(WTERMSIG(st), SIG_DFL); raise(WTERMSIG(st)); _exit(128 + WTERMSIG(st)); }
	_exit(WEXITSTATUS(st));
}
// Espace de processus a part : le programme ne voit (ni /proc/<pid>/root) aucun processus du systeme,
// en particulier ceux qui tournent sous le meme compte (Firefox, applis). Revient dans le petit-fils.
static int seul(void) {
	if (unshare(CLONE_NEWPID)) return -1;
	pid_t p = fork();
	if (p < 0) return -1;
	if (p) { // le lanceur attend et rend le code de sortie
		int st = 0;
		relaie(p);
		attend_sans_droits();
		while (waitpid(p, &st, 0) < 0 && errno == EINTR) {}
		img_rend();
		finis(st);
	}
	prctl(PR_SET_PDEATHSIG, SIGKILL); // lanceur tue : tout s'arrete
	if (mount("proc", "/proc", "proc", MS_NOSUID | MS_NODEV | MS_NOEXEC, NULL) && !single_uid()) return -1;
	p = fork();
	if (p < 0) return -1;
	if (p) { // processus 1 : ramasse les orphelins jusqu'au dernier
		int st = 0, s;
		relaie(p);
		attend_sans_droits();
		for (pid_t q; (q = wait(&s)) > 0 || errno == EINTR;) if (q == p) st = s;
		_exit(WIFSIGNALED(st) ? 128 + WTERMSIG(st) : WEXITSTATUS(st));
	}
	return 0;
}
// Lance par un utilisateur ordinaire (autres Linux) : un espace de noms a lui, ou il a le droit de cacher des dossiers.
// Aucun droit de plus sur le systeme : root y designe toujours cet utilisateur.
static bool refuse_par_apparmor(void) { // Ubuntu : l'espace se cree mais ne donne aucun droit ; l'essayer a part d'abord
	char c = '0';
	int fd = open("/proc/sys/kernel/apparmor_restrict_unprivileged_userns", O_RDONLY | O_CLOEXEC);
	if (fd < 0) return false;
	if (read(fd, &c, 1) != 1) c = '0';
	close(fd);
	if (c == '0') return false;
	pid_t p = fork();
	if (p < 0) return true;
	if (!p) {
		char l[64];
		snprintf(l, sizeof l, "0 %u 1", (unsigned)geteuid());
		if (unshare(CLONE_NEWUSER) || (fd = open("/proc/self/uid_map", O_WRONLY | O_CLOEXEC)) < 0 || write(fd, l, strlen(l)) < 0) _exit(1);
		_exit(unshare(CLONE_NEWNS) || mount(NULL, "/", NULL, MS_REC | MS_PRIVATE, NULL) ? 1 : 0);
	}
	int st = 1;
	while (waitpid(p, &st, 0) < 0 && errno == EINTR) {}
	return st != 0;
}
static void ferme_tout(void) { // aucun fichier herite de l'appelant, sauf la prise du courtier (courtier.c)
	int son = courtier_fd();
	if (son >= 3) { syscall(SYS_close_range, 3u, son - 1u, 0u); syscall(SYS_close_range, son + 1u, ~0u, 0u); }
	else syscall(SYS_close_range, 3u, ~0u, 0u);
}
static bool espace_utilisateur(void) {
	if (refuse_par_apparmor()) return false;
	char l[2][64];
	snprintf(l[0], 64, "0 %u 1", (unsigned)geteuid());
	snprintf(l[1], 64, "0 %u 1", (unsigned)getegid());
	if (unshare(CLONE_NEWUSER)) return false;
	static const char *const f[] = {"/proc/self/setgroups", "/proc/self/uid_map", "/proc/self/gid_map"};
	for (int i = 0; i < 3; i++) {
		const char *v = i ? l[i - 1] : "deny";
		int fd = open(f[i], O_WRONLY | O_CLOEXEC);
		bool ok = fd >= 0 && write(fd, v, strlen(v)) == (ssize_t)strlen(v);
		if (fd >= 0) close(fd);
		if (!ok) { perror("passerelle : espace de noms utilisateur"); _exit(126); } // a moitie fait : plus aucun droit, on ne continue pas
	}
	return true;
}
int bac_enferme(bool child, const char *exe, int argc, char **argv, const char *racine) {
	// Un processus fils (CreateProcess) est deja enferme ; --enfant ne permet jamais de rester root.
	if (child && (geteuid() || single_uid())) return 0;
	// Deja enferme par le bureau de BeretOS : rien a ajouter. Ailleurs, no_new_privs ne dit rien des fichiers (conteneurs, services).
	const bool bureau = geteuid() && prctl(PR_GET_NO_NEW_PRIVS, 0, 0, 0, 0) == 1 && !access("/run/beretos", F_OK);
	const bool secours = geteuid() && !bureau && !espace_utilisateur();
	const int portee = coupes >> DROIT_RESEAU & 1 ? 0 : coupes & COUPE_INTERNET_SEUL ? PORTEE_INTERNET : coupes & COUPE_LOCAL_SEUL ? PORTEE_LOCAL : 0;
	if (!geteuid()) {
		bool test = single_uid();
		if (!test && !access("/data", F_OK) && !mkdir("/data/Téléchargements", 0755) && chown("/data/Téléchargements", UID, UID)) {}
		if (!test) { // Téléchargements appartient a l'utilisateur sans droits, comme pour Firefox
			struct stat st;
			if (!lstat("/data/Téléchargements", &st) && S_ISDIR(st.st_mode) && st.st_uid != UID && lchown("/data/Téléchargements", UID, UID)) {}
		}
		if (isolate(exe, argc, argv, racine) || (!test && !racine && (img_prepare(exe), 0)) || seul()) { perror("passerelle : bac à sable impossible, programme non lancé"); return -1; }
		ferme_tout();
		img_ouvre(); // sauf les images partagees, rouvertes ici et fermees apres le chargement
		if (!test) {
			// le dossier C: appartient a l'utilisateur sans droits (sans suivre les liens qu'un programme y aurait mis)
			struct stat st;
			int d = open(c_root, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
			if (d >= 0 && !fstat(d, &st) && st.st_uid != UID) { if (donne(d, st.st_dev, 0)) fprintf(stderr, "passerelle : droits du dossier C: non ajustes\n"); }
			else if (d >= 0) close(d);
		}
		if (racine && dn_entre(racine, exe)) { perror("passerelle : moteur .NET inaccessible, programme non lancé"); return -1; }
		if (!test) {
			for (int k = 0; k < 64 && !prctl(PR_CAPBSET_DROP, k, 0, 0, 0); k++) {} // aucun droit a regagner, jamais
			if (setgroups(0, NULL) || setresgid(UID, UID, UID) || setresuid(UID, UID, UID)) { perror("passerelle : impossible de quitter root, programme non lancé"); return -1; }
			prctl(PR_SET_DUMPABLE, 1); // sinon /proc/self (utilise pour relancer un fils) reste reserve a root
			prctl(PR_SET_PDEATHSIG, SIGKILL);
		}
	}
	if (!geteuid()) { // espace d'un seul utilisateur : les droits qui ont servi a monter les dossiers sont rendus
		struct { uint32_t version; int pid; } h = {0x20080522, 0};
		struct { uint32_t effectif, permis, herite; } z[2] = {0};
		for (int k = 0; k < 64 && !prctl(PR_CAPBSET_DROP, k, 0, 0, 0); k++) {}
		if (syscall(SYS_capset, &h, z)) return -1;
	}
	const bool fichiers = secours && !racine && landlock_version(); // un programme .NET sans sa racine ne peut de toute facon pas tourner
	bool garde = false;
	if (secours) ferme_tout();
	if (fichiers || portee) {
		garde = !garde_lance(portee, finis);
		if (!garde && portee) { fprintf(stderr, "passerelle : ce système ne permet pas de limiter le réseau à une partie, programme non lancé ; --no-network le coupe entièrement\n"); return -1; }
	}
	int v = fichiers ? repli(exe, argc, argv) : 0;
	if (v < 0) { perror("passerelle : bac à sable impossible, programme non lancé"); return -1; }
	if (secours && !v) fprintf(stderr, "passerelle : ce système refuse les espaces de noms utilisateur et n'a pas Landlock ; le programme verra tous vos fichiers\n");
	else if (secours && !garde) fprintf(stderr, "passerelle : vos fichiers sont cachés, mais pas les services de votre session (D-Bus...)\n");
	if (!secours && !bureau && !racine) landlock_portee();
	if (prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0)) return -1;
	if (seccomp(garde, v && v < 3)) { perror("passerelle : seccomp"); return -1; }
	return 0;
}
