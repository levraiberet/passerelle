// Courtier du son et des manettes. Le programme Windows finit sans aucun droit ; lancer la sortie du son (« atelier »)
// et ouvrir /dev/input en demandent. Un petit processus, lance avant le bac a sable et seulement pour un programme qui
// joue ou lit des manettes, n'accepte que deux demandes : « S » + un tube (il le donne a la sortie du son), « M » + une
// prise (il y rend les manettes ouvertes, jamais un clavier ni une souris). Il s'arrete avec le programme.
#include "son.h"
#include "manettes.h"
#include "usage.h"
#include "droits.h"
#include <dirent.h>
#include <signal.h>
#include <sys/socket.h>
#include <sys/syscall.h>
#include <sys/wait.h>

static int fd_courtier = -2;
int courtier_fd(void) {
	if (fd_courtier == -2) {
		const char *e = getenv("PASSERELLE_COURTIER");
		fd_courtier = e ? atoi(e) : -1;
		struct stat st;
		if (fd_courtier >= 0 && (fd_courtier < 3 || fstat(fd_courtier, &st) || !S_ISSOCK(st.st_mode))) fd_courtier = -1;
	}
	return fd_courtier;
}
bool courtier_envoie(char quoi, int fd) {
	char c[CMSG_SPACE(sizeof fd)] = {0};
	struct iovec io = {&quoi, 1};
	struct msghdr m = {.msg_iov = &io, .msg_iovlen = 1, .msg_control = c, .msg_controllen = sizeof c};
	struct cmsghdr *h = CMSG_FIRSTHDR(&m);
	h->cmsg_level = SOL_SOCKET; h->cmsg_type = SCM_RIGHTS; h->cmsg_len = CMSG_LEN(sizeof fd);
	memcpy(CMSG_DATA(h), &fd, sizeof fd);
	return courtier_fd() >= 0 && sendmsg(courtier_fd(), &m, MSG_NOSIGNAL) == 1;
}
static void sortie(int tube) { // la sortie du son, dans les logiciels du SSD
	if (fork()) return;
	signal(SIGCHLD, SIG_DFL);
	if (dup2(tube, 0) != 0) _exit(127);
	syscall(SYS_close_range, 3u, ~0u, 0u);
	const char *essai = getenv("PASSERELLE_SON_AIDE");
	if (essai) execl(essai, essai, "--son", (char *)NULL);
	else {
		extern bool copie_fichier(const char *src, const char *dst); // relais.c
		mkdir("/run/beretos", 0755);
		mkdir("/run/beretos/gl", 0755);
		if (copie_fichier("/usr/lib/beretos/passerelle-gl", "/run/beretos/gl/passerelle"))
			execlp("atelier", "atelier", "/run/beretos/gl/passerelle", "--son", (char *)NULL);
	}
	_exit(127);
}
static void servir(int s, unsigned coupes) {
	signal(SIGCHLD, SIG_IGN); // les sorties finies ne restent pas en attente
	int lancees = 0;
	time_t depuis = time(NULL);
	for (;;) {
		char quoi, c[CMSG_SPACE(sizeof(int))];
		struct iovec io = {&quoi, 1};
		struct msghdr m = {.msg_iov = &io, .msg_iovlen = 1, .msg_control = c, .msg_controllen = sizeof c};
		ssize_t n = recvmsg(s, &m, MSG_CMSG_CLOEXEC);
		if (n < 0 && errno == EINTR) continue;
		if (n <= 0) _exit(0); // plus personne
		struct cmsghdr *h = CMSG_FIRSTHDR(&m);
		if (!h || h->cmsg_level != SOL_SOCKET || h->cmsg_type != SCM_RIGHTS || h->cmsg_len < CMSG_LEN(sizeof(int))) continue;
		int fd;
		memcpy(&fd, CMSG_DATA(h), sizeof fd);
		if (h->cmsg_len != CMSG_LEN(sizeof fd)) { // l'alignement laisse passer une seconde prise : ne rien garder
			int de_trop;
			memcpy(&de_trop, CMSG_DATA(h) + sizeof fd, sizeof fd);
			close(fd); close(de_trop);
			continue;
		}
		// au plus 30 sorties par minute : un programme ne peut pas s'en servir pour saturer la machine
		if (time(NULL) - depuis >= 60) { depuis = time(NULL); lancees = 0; }
		if (quoi == 'S' && !(coupes >> DROIT_SON & 1) && lancees++ < 30) sortie(fd);
		else if (quoi == 'M' && !(coupes >> DROIT_MANETTES & 1)) manettes_envoyer(fd);
		close(fd);
	}
}
// Avant le bac a sable, en root (ou aux essais, avec PASSERELLE_SON_AIDE).
void courtier_lance(const char *exe, unsigned coupes) {
	if (courtier_fd() >= 0 || (geteuid() && !getenv("PASSERELLE_SON_AIDE"))) return;
	const unsigned deux = 1u << DROIT_SON | 1u << DROIT_MANETTES;
	if ((coupes & deux) == deux) return;
	int s[2];
	if (!(usage_programme(exe) & USAGE_SON) || socketpair(AF_UNIX, SOCK_SEQPACKET, 0, s)) return;
	bool son = getenv("PASSERELLE_SON_AIDE") || !access("/data/logiciels/logiciels.sqsh", F_OK);
	pid_t p = fork();
	if (!p) { // detache (le programme n'a pas a l'attendre), sans les fichiers de l'appelant
		if (fork()) _exit(0);
		setsid();
		int nul = open("/dev/null", O_RDWR);
		for (int i = 0; i < 3; i++) if (nul >= 0) dup2(nul, i);
		int k = fcntl(s[1], F_DUPFD, 3);
		if (k < 0 || dup2(k, 3) != 3) _exit(1);
		syscall(SYS_close_range, 4u, ~0u, 0u);
		fcntl(3, F_SETFD, FD_CLOEXEC);
		servir(3, coupes);
	}
	close(s[1]);
	if (p < 0) { close(s[0]); return; }
	while (waitpid(p, NULL, 0) < 0 && errno == EINTR) {}
	int k = fcntl(s[0], F_DUPFD, 100); // loin des numeros que le programme manipule ; garde par ses fils
	close(s[0]);
	if (k < 0) return;
	char t[16];
	snprintf(t, sizeof t, "%d", k);
	setenv("PASSERELLE_COURTIER", t, 1);
	if (son) setenv("PASSERELLE_COURTIER_SON", "1", 1);
	fd_courtier = k;
}
