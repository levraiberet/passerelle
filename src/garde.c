// Gardien : un processus hors du bac, parent du programme, qui etablit ses connexions a sa place.
// Le noyau suspend chaque connect() du programme (seccomp, USER_NOTIF). Le gardien copie l'adresse, decide, puis connecte
// lui-meme sa copie de la prise : le programme ne peut pas changer l'adresse apres le controle. S'il tue le gardien,
// ses connexions echouent toutes.
#define _GNU_SOURCE
#include "garde.h"
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <ifaddrs.h>
#include <linux/seccomp.h>
#include <net/if.h>
#include <poll.h>
#include <pthread.h>
#include <resolv.h>
#include <signal.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/prctl.h>
#include <sys/signalfd.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/uio.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <unistd.h>

// --- Landlock ------------------------------------------------------------------------------------------------------------
// Structures a nous : celles des en-tetes changent de taille avec les versions.
struct ll_regles { uint64_t fichiers, reseau, portee; };
struct ll_chemin { uint64_t droits; int32_t fd; } __attribute__((packed));
enum { LL_EXEC = 1, LL_ECRIT = 2, LL_LIT = 4, LL_LISTE = 8, LL_TOUT1 = (1 << 13) - 1, LL_DEPLACE = 1 << 13, LL_TRONQUE = 1 << 14 };
enum { LL_ABSTRAIT = 1, LL_SIGNAL = 2 };
#define SYS_LL_CREE 444
#define SYS_LL_AJOUTE 445
#define SYS_LL_APPLIQUE 446

int landlock_version(void) { long v = syscall(SYS_LL_CREE, NULL, 0, 1); return v > 0 ? v : 0; }
static int applique(int r) {
	int e = prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0) || syscall(SYS_LL_APPLIQUE, r, 0) ? -1 : 0;
	close(r);
	return e;
}
int landlock_fichiers(const char *const *lire, const char *const *ecrire) {
	int v = landlock_version();
	if (!v) return -1;
	struct ll_regles a = {LL_TOUT1 | (v >= 2 ? LL_DEPLACE : 0) | (v >= 3 ? LL_TRONQUE : 0), 0, v >= 6 ? LL_ABSTRAIT | LL_SIGNAL : 0};
	int r = syscall(SYS_LL_CREE, &a, v >= 6 ? sizeof a : sizeof a.fichiers, 0);
	if (r < 0) return -1;
	for (int k = 0; k < 2; k++) for (const char *const *p = k ? ecrire : lire; *p; p++) {
		struct stat st;
		struct ll_chemin c = {k ? a.fichiers : LL_EXEC | LL_LIT | LL_LISTE, open(*p, O_PATH | O_CLOEXEC)};
		if (c.fd < 0) continue; // absent de ce systeme
		if (fstat(c.fd, &st)) { close(c.fd); close(r); return -1; }
		if (!S_ISDIR(st.st_mode)) c.droits &= LL_EXEC | LL_ECRIT | LL_LIT | LL_TRONQUE;
		int e = syscall(SYS_LL_AJOUTE, r, 1, &c, 0);
		close(c.fd);
		if (e) { close(r); return -1; }
	}
	return applique(r);
}
void landlock_portee(void) {
	if (landlock_version() < 6) return;
	struct ll_regles a = {0, 0, LL_ABSTRAIT};
	int r = syscall(SYS_LL_CREE, &a, sizeof a, 0);
	if (r >= 0) applique(r);
}

// --- adresses ------------------------------------------------------------------------------------------------------------
static bool public4(uint32_t a) { // ordre de la machine
	static const struct { uint32_t base; int bits; } non[] = {{0x00000000, 8}, {0x0a000000, 8}, {0x64400000, 10}, {0x7f000000, 8}, {0xa9fe0000, 16}, {0xac100000, 12},
		{0xc0000000, 24}, {0xc0000200, 24}, {0xc0a80000, 16}, {0xc6120000, 15}, {0xc6336400, 24}, {0xcb007100, 24}, {0xe0000000, 3}};
	for (size_t i = 0; i < sizeof non / sizeof *non; i++) if (!((a ^ non[i].base) >> (32 - non[i].bits))) return false;
	return true;
}
static uint32_t lu32(const uint8_t *p) { return (uint32_t)p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3]; }
// Meme reseau qu'une des cartes de cette machine : une adresse « publique » du voisin (IPv6 surtout) reste locale.
static bool voisin(const struct sockaddr *a) {
	struct ifaddrs *l, *i;
	if (getifaddrs(&l)) return true; // dans le doute, pas Internet
	bool oui = false;
	for (i = l; i && !oui; i = i->ifa_next) {
		if (!i->ifa_addr || !i->ifa_netmask || i->ifa_addr->sa_family != a->sa_family) continue;
		size_t o = a->sa_family == AF_INET ? offsetof(struct sockaddr_in, sin_addr) : offsetof(struct sockaddr_in6, sin6_addr), n = a->sa_family == AF_INET ? 4 : 16;
		const uint8_t *x = (const uint8_t *)a + o, *y = (const uint8_t *)i->ifa_addr + o, *m = (const uint8_t *)i->ifa_netmask + o;
		size_t k = 0;
		while (k < n && !((x[k] ^ y[k]) & m[k])) k++;
		oui = k == n;
	}
	freeifaddrs(l);
	return oui;
}
static bool internet(const struct sockaddr *a) {
	if (a->sa_family == AF_INET) return public4(ntohl(((const struct sockaddr_in *)a)->sin_addr.s_addr)) && !voisin(a);
	const uint8_t *b = ((const struct sockaddr_in6 *)a)->sin6_addr.s6_addr;
	uint32_t v4 = 0;
	static const uint8_t mappee[12] = {[10] = 0xff, [11] = 0xff}, nat64[12] = {0, 0x64, 0xff, 0x9b};
	if (!memcmp(b, mappee, 12) || !memcmp(b, nat64, 12)) v4 = lu32(b + 12);
	else if (b[0] == 0x20 && b[1] == 2) v4 = lu32(b + 2); // 6to4
	else if (b[0] >> 5 != 1 || (b[0] == 0x20 && b[1] == 1 && !b[2] && !b[3])) return false; // hors 2000::/3, ou Teredo
	else return !voisin(a);
	struct sockaddr_in q = {.sin_family = AF_INET, .sin_addr.s_addr = htonl(v4)};
	return internet((void *)&q);
}

// --- noms ----------------------------------------------------------------------------------------------------------------
// Adresse convenue : le gardien la remplace par celle de sa propre prise. Sans gardien, personne n'y repond.
static const char MAGIE[] = "passerelle-noms";
static socklen_t magique(struct sockaddr_un *a) {
	*a = (struct sockaddr_un){.sun_family = AF_UNIX};
	memcpy(a->sun_path + 1, MAGIE, sizeof MAGIE);
	return offsetof(struct sockaddr_un, sun_path) + 1 + sizeof MAGIE;
}
static bool tout(int fd, void *b, size_t n, bool ecrire) {
	for (char *p = b; n;) {
		ssize_t k = ecrire ? send(fd, p, n, MSG_NOSIGNAL) : recv(fd, p, n, 0);
		if (k < 0 && errno == EINTR) continue;
		if (k <= 0) return false;
		p += k; n -= k;
	}
	return true;
}
// Reseau local seulement : une question envoyee a un serveur de noms peut sortir de la maison. Noms locaux uniquement.
static bool nom_local(const char *n) {
	static const char *const fin[] = {".local", ".lan", ".home", ".internal", ".home.arpa", ".localhost"};
	size_t l = strlen(n);
	if (l && n[l - 1] == '.') l--;
	if (!memchr(n, '.', l)) return true;
	for (size_t i = 0; i < sizeof fin / sizeof *fin; i++) { size_t k = strlen(fin[i]); if (l > k && !strncasecmp(n + l - k, fin[i], k)) return true; }
	return false;
}
static int portee_;
typedef struct { uint8_t type, famille; uint16_t n; } Question; // 'n' : un nom, puis n octets ; 'q' : un message DNS
static void *repond(void *arg) { // une question, une reponse (int : octets qui suivent, ou erreur negative)
	int fd = (intptr_t)arg;
	struct timeval t = {.tv_sec = 30};
	setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &t, sizeof t);
	Question q;
	unsigned char b[2048], r[16384];
	int n = -EAI_FAIL;
	if (tout(fd, &q, sizeof q, false) && q.n < sizeof b && tout(fd, b, q.n, false)) {
		b[q.n] = 0;
		if (q.type == 'n') {
			struct addrinfo h = {.ai_family = q.famille, .ai_socktype = SOCK_STREAM}, *l = NULL;
			int e = portee_ == PORTEE_LOCAL && !nom_local((char *)b) ? EAI_NONAME : getaddrinfo((char *)b, NULL, &h, &l);
			if (e) n = e < 0 ? e : -e;
			else { n = 0; for (struct addrinfo *i = l; i && n + sizeof(struct sockaddr_in6) < sizeof r; i = i->ai_next) { memset(r + n, 0, sizeof(struct sockaddr_in6)); memcpy(r + n, i->ai_addr, i->ai_addrlen); n += sizeof(struct sockaddr_in6); } freeaddrinfo(l); }
		} else if (q.type == 'q' && portee_ != PORTEE_LOCAL) n = res_send(b, q.n, r, sizeof r);
		if (n > (int)sizeof r) n = sizeof r;
		if (tout(fd, &n, sizeof n, true) && n > 0) tout(fd, r, n, true);
	}
	close(fd);
	return NULL;
}
static bool restreint(void) { // UDP refuse : c'est le filtre « internet » ou « local »
	static int r = -1;
	if (r < 0) { int e = errno, fd = socket(AF_INET, SOCK_DGRAM | SOCK_CLOEXEC, 0); r = fd < 0 && errno == EACCES; if (fd >= 0) close(fd); errno = e; }
	return r;
}
static int demande(int type, int famille, const void *q, int n, void *r, int cap) {
	struct sockaddr_un a;
	socklen_t l = magique(&a);
	int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0), k = -EAI_AGAIN;
	Question t = {type, famille, n};
	if (fd < 0) return k;
	if (connect(fd, (void *)&a, l) || !tout(fd, &t, sizeof t, true) || !tout(fd, (void *)q, n, true) || !tout(fd, &k, sizeof k, false) || (k > 0 && (k > cap || !tout(fd, r, k, false)))) k = -EAI_AGAIN;
	close(fd);
	return k;
}
int noms_envoie(const unsigned char *q, int n, unsigned char *a, int cap) {
	if (!restreint()) return res_send(q, n, a, cap);
	int k = n < 2048 ? demande('q', 0, q, n, a, cap) : -1;
	return k > 0 ? k : -1;
}
void noms_libere(struct addrinfo *r) {
	if (!restreint()) { freeaddrinfo(r); return; }
	while (r) { struct addrinfo *n = r->ai_next; free(r); r = n; }
}
static struct addrinfo **recopie(struct addrinfo **fin, const struct addrinfo *l, const char *nom) {
	for (; l; l = l->ai_next) {
		size_t c = nom ? strlen(nom) + 1 : 0;
		struct addrinfo *n = calloc(1, sizeof *n + sizeof(struct sockaddr_in6) + c);
		if (!n) break;
		*n = *l;
		n->ai_addr = (void *)(n + 1);
		memcpy(n->ai_addr, l->ai_addr, l->ai_addrlen);
		n->ai_canonname = nom ? memcpy((char *)(n + 1) + sizeof(struct sockaddr_in6), nom, c) : NULL;
		n->ai_next = NULL;
		*fin = n; fin = &n->ai_next; nom = NULL;
	}
	return fin;
}
int noms_cherche(const char *node, const char *service, const struct addrinfo *hint, struct addrinfo **r) {
	if (!restreint()) return getaddrinfo(node, service, hint, r);
	struct addrinfo h = hint ? *hint : (struct addrinfo){0}, *l;
	struct addrinfo **fin = r;
	const char *nom = h.ai_flags & AI_CANONNAME ? node : NULL;
	*r = NULL;
	h.ai_flags &= ~(AI_ADDRCONFIG | AI_CANONNAME);
	struct addrinfo num = h;
	num.ai_flags |= AI_NUMERICHOST;
	int e = getaddrinfo(node, service, &num, &l);
	if (!e) { recopie(r, l, nom); freeaddrinfo(l); return *r ? 0 : EAI_MEMORY; }
	if (e != EAI_NONAME || !node || h.ai_flags & AI_NUMERICHOST) return e;
	struct sockaddr_in6 a[64];
	size_t n = strlen(node);
	if (!n || n > 1000) return EAI_NONAME;
	int k = demande('n', h.ai_family, node, n, a, sizeof a);
	if (k < 0) return k;
	for (int i = 0; i < k / (int)sizeof *a; i++) {
		char t[64];
		const void *o = a[i].sin6_family == AF_INET ? (void *)&((struct sockaddr_in *)&a[i])->sin_addr : (void *)&a[i].sin6_addr;
		num.ai_family = a[i].sin6_family;
		if (!inet_ntop(num.ai_family, o, t, sizeof t) || (e = getaddrinfo(t, service, &num, &l))) continue;
		fin = recopie(fin, l, nom);
		nom = NULL;
		freeaddrinfo(l);
	}
	return *r ? 0 : e ? e : EAI_NONAME;
}

// --- connexions ----------------------------------------------------------------------------------------------------------
static int ecoute_ = -1, noms_ = -1;
static struct sockaddr_un noms_a; static socklen_t noms_l;
typedef struct { uint64_t id; int fd; socklen_t n; struct sockaddr_storage a; } Demande;

static bool meme_dossier(const char *p) { // prises du programme lui-meme : tubes nommes, messages entre fenetres
	char d[64];
	int n = snprintf(d, sizeof d, "/dev/shm/passerelle-%u/", (unsigned)getuid());
	return !strncmp(p, d, n) && !strchr(p + n, '/');
}
static bool affichage(const char *p) {
	const char *w = getenv("WAYLAND_DISPLAY"), *x = getenv("XDG_RUNTIME_DIR");
	char t[300];
	if (!w || !*w) w = "/run/beretos/wl/wayland-0";
	if (*w != '/') { snprintf(t, sizeof t, "%s/%s", x ? x : "/nul", w); w = t; }
	return !strcmp(p, w);
}
static int connecte(Demande *d) { // 0 ou -errno
	sa_family_t f = d->a.ss_family;
	if (d->n < sizeof f || f == AF_UNSPEC) return connect(d->fd, (void *)&d->a, d->n) ? -errno : 0;
	if (f == AF_UNIX) {
		struct sockaddr_un *u = (void *)&d->a, m;
		socklen_t l = magique(&m);
		if (d->n == l && !memcmp(u, &m, l)) return noms_ >= 0 && !connect(d->fd, (void *)&noms_a, noms_l) ? 0 : -ECONNREFUSED;
		char p[sizeof u->sun_path + 1] = "";
		size_t o = offsetof(struct sockaddr_un, sun_path);
		if (d->n > o) memcpy(p, u->sun_path, d->n - o < sizeof p ? d->n - o : sizeof p - 1);
		if (!affichage(p) && !meme_dossier(p)) return -EACCES;
		// Le chemin est ouvert sans suivre de lien, puis c'est ce fichier-la qu'on joint.
		int s = open(p, O_PATH | O_CLOEXEC | (affichage(p) ? 0 : O_NOFOLLOW));
		if (s < 0) return -errno;
		struct stat st;
		struct sockaddr_un v = {.sun_family = AF_UNIX};
		snprintf(v.sun_path, sizeof v.sun_path, "/proc/self/fd/%d", s);
		int e = fstat(s, &st) ? -errno : !S_ISSOCK(st.st_mode) ? -ECONNREFUSED : connect(d->fd, (void *)&v, sizeof v) ? -errno : 0;
		close(s);
		return e;
	}
	if (portee_ == PORTEE_TOUT) return connect(d->fd, (void *)&d->a, d->n) ? -errno : 0;
	if ((f != AF_INET || d->n < sizeof(struct sockaddr_in)) && (f != AF_INET6 || d->n < offsetof(struct sockaddr_in6, sin6_scope_id))) return -EACCES;
	if (internet((void *)&d->a) != (portee_ == PORTEE_INTERNET)) return -EACCES;
	return connect(d->fd, (void *)&d->a, d->n) ? -errno : 0;
}
static void rend(uint64_t id, int e) {
	struct seccomp_notif_resp r = {.id = id, .error = e};
	ioctl(ecoute_, SECCOMP_IOCTL_NOTIF_SEND, &r); // le programme a pu finir entre-temps
}
static void *a_part(void *arg) { Demande *d = arg; int e = connecte(d); close(d->fd); rend(d->id, e); free(d); return NULL; }
static bool fil(void *(*f)(void *), void *arg) {
	pthread_t t;
	pthread_attr_t a;
	pthread_attr_init(&a);
	pthread_attr_setdetachstate(&a, PTHREAD_CREATE_DETACHED);
	pthread_attr_setstacksize(&a, 128 << 10);
	int e = pthread_create(&t, &a, f, arg);
	pthread_attr_destroy(&a);
	return !e;
}
static void traite(void) {
	struct seccomp_notif q = {0};
	if (ioctl(ecoute_, SECCOMP_IOCTL_NOTIF_RECV, &q)) return;
	Demande *d = calloc(1, sizeof *d);
	if (!d) { rend(q.id, -ENOMEM); return; }
	*d = (Demande){.id = q.id, .fd = -1, .n = q.data.args[2]};
	int e = 0, p = -1;
	if (d->n > sizeof d->a) e = -EINVAL;
	struct iovec ici = {&d->a, d->n}, la = {(void *)(uintptr_t)q.data.args[1], d->n};
	if (!e && d->n && process_vm_readv(q.pid, &ici, 1, &la, 1, 0) != (ssize_t)d->n) e = errno == EPERM ? -EPERM : -EFAULT;
	// q.pid est un fil ; pidfd_open veut le processus
	char s[64], l[256];
	int pid = 0;
	snprintf(s, sizeof s, "/proc/%u/status", q.pid);
	FILE *f = e ? NULL : fopen(s, "re");
	while (f && fgets(l, sizeof l, f)) if (sscanf(l, "Tgid: %d", &pid) == 1) break;
	if (f) fclose(f);
	if (!e && (pid <= 0 || (p = syscall(SYS_pidfd_open, pid, 0)) < 0 || (d->fd = syscall(SYS_pidfd_getfd, p, (int)q.data.args[0], 0)) < 0)) e = pid > 0 && errno == EBADF ? -EBADF : -EPERM;
	if (p >= 0) close(p);
	if (!e && ioctl(ecoute_, SECCOMP_IOCTL_NOTIF_ID_VALID, &q.id)) e = -EINTR; // numero de fil reutilise depuis
	if (e) { if (d->fd >= 0) close(d->fd); free(d); rend(q.id, e); return; }
	int m = fcntl(d->fd, F_GETFL);
	if (d->a.ss_family != AF_UNIX && m >= 0 && !(m & O_NONBLOCK) && fil(a_part, d)) return; // peut attendre longtemps
	a_part(d);
}

static int tuyau[2] = {-1, -1}; // dans le programme : vers le gardien
static pid_t garde_cible;
static void transmet(int s) { if (garde_cible > 0) kill(garde_cible, s); }
static void surveille(pid_t p, int prise, void (*fin)(int)) {
	sigset_t m;
	sigemptyset(&m);
	sigaddset(&m, SIGCHLD);
	sigprocmask(SIG_BLOCK, &m, NULL);
	int s = signalfd(-1, &m, SFD_CLOEXEC | SFD_NONBLOCK), etat = 0;
	garde_cible = p;
	static const int sigs[] = {SIGINT, SIGTERM, SIGHUP, SIGQUIT};
	for (int i = 0; i < 4; i++) sigaction(sigs[i], &(struct sigaction){.sa_handler = transmet, .sa_flags = SA_RESTART}, NULL);
	for (bool vivant = true;;) {
		for (int st; vivant;) {
			pid_t q = waitpid(-1, &st, WNOHANG);
			if (q == p) { etat = st; garde_cible = 0; }
			if (!q) break;
			if (q < 0 && errno != EINTR) vivant = false;
		}
		if (!vivant) fin(etat); // ne revient pas
		struct pollfd e[4] = {{s, POLLIN, 0}, {ecoute_, POLLIN, 0}, {noms_, POLLIN, 0}, {prise, POLLIN, 0}};
		if (poll(e, 4, -1) < 0) continue;
		if (e[0].revents) { struct signalfd_siginfo si; if (read(s, &si, sizeof si)) {} }
		if (e[3].revents) { // le programme annonce le numero de son ecoute, puis attend « ok »
			int n = -1, f = -1;
			char ok = 0;
			if (read(prise, &n, sizeof n) == sizeof n && n >= 0) {
				int pf = syscall(SYS_pidfd_open, p, 0);
				if (pf >= 0) { f = syscall(SYS_pidfd_getfd, pf, n, 0); close(pf); }
				if (f >= 0) { fcntl(f, F_SETFD, FD_CLOEXEC); if (ecoute_ >= 0) close(ecoute_); ecoute_ = f; ok = 1; } // -1 : simple essai ci-dessous
			}
			if (n < 0 || send(prise, &ok, 1, MSG_NOSIGNAL) != 1) { close(prise); prise = -1; }
			continue;
		}
		if (e[1].revents & POLLIN) traite();
		else if (e[1].revents) { close(ecoute_); ecoute_ = -1; }
		if (e[2].revents) { int c = accept4(noms_, NULL, NULL, SOCK_CLOEXEC); if (c >= 0 && !fil(repond, (void *)(intptr_t)c)) close(c); }
	}
}
int garde_donne(int ecoute) {
	char ok = 0;
	// ecriture simple : le filtre est deja en place, et il ne suspend que connect()
	bool b = write(tuyau[0], &ecoute, sizeof ecoute) == sizeof ecoute && read(tuyau[0], &ok, 1) == 1 && ok;
	return b ? 0 : -1;
}
int garde_lance(int portee, void (*fin)(int etat)) {
	if (socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0, tuyau)) return -1;
	struct { int lu, ecrit; } feu;
	if (pipe2((int *)&feu, O_CLOEXEC)) { close(tuyau[0]); close(tuyau[1]); return -1; }
	pid_t avant = getpid(), p = fork();
	if (p < 0) { close(tuyau[0]); close(tuyau[1]); close(feu.lu); close(feu.ecrit); return -1; }
	if (p) {
		close(tuyau[0]); close(feu.ecrit);
		char c;
		while (read(feu.lu, &c, 1) < 0 && errno == EINTR) {} // l'enfant a regle sa fin avec la notre
		close(feu.lu);
		// Peut-on copier une prise du programme ? Refuse dans certains conteneurs : autant le savoir avant de poser le filtre.
		int pf = syscall(SYS_pidfd_open, p, 0), t = pf >= 0 ? syscall(SYS_pidfd_getfd, pf, tuyau[0], 0) : -1;
		char m = 0;
		struct iovec ici = {&c, 1}, la = {&m, 1};
		bool ok = t >= 0 && process_vm_readv(p, &ici, 1, &la, 1, 0) == 1;
		if (t >= 0) close(t);
		if (pf >= 0) close(pf);
		if (!ok) { // le programme continue seul, a notre place : on ne fait plus que rendre son code
			m = 0;
			if (write(tuyau[1], &m, 1)) {}
			close(tuyau[1]);
			surveille(p, -1, fin);
		}
		portee_ = portee;
		prctl(PR_SET_DUMPABLE, 0);           // /proc/<gardien>/mem ferme au programme
		prctl(PR_SET_CHILD_SUBREAPER, 1);    // les petits-enfants restent nos descendants (Yama) et attendus
		if (portee != PORTEE_TOUT) {
			noms_ = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
			struct sockaddr_un a = {.sun_family = AF_UNIX};
			noms_l = sizeof noms_a;
			if (bind(noms_, (void *)&a, sizeof(sa_family_t)) || listen(noms_, 16) || getsockname(noms_, (void *)&noms_a, &noms_l)) { close(noms_); noms_ = -1; }
		}
		m = 1;
		if (write(tuyau[1], &m, 1)) {}
		surveille(p, tuyau[1], fin);
	}
	close(tuyau[1]); close(feu.lu);
	prctl(PR_SET_PDEATHSIG, SIGKILL);
	if (getppid() != avant) _exit(126);
	close(feu.ecrit);
	char ok = 0;
	while (read(tuyau[0], &ok, 1) < 0 && errno == EINTR) {}
	if (!ok) { close(tuyau[0]); tuyau[0] = -1; return -1; }
	return 0;
}
