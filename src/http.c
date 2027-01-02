// WinHTTP et WinINet : un seul client HTTP/1.1. Le TLS est fait par le programme passerelle-tls (tls/aide.c).
// Le certificat est toujours verifie (chaine, dates, nom) : seuls les ecarts que le programme demande
// lui-meme (SECURITY_FLAG_IGNORE_*) sont toleres, et rien n'est envoye avant la fin de la verification.
#include "noyau.h"
#include <arpa/inet.h>
#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <netdb.h>
#include "tls/protocole.h"
#include "garde.h"
#include <poll.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <time.h>

enum { E_TIMEOUT = 12002, E_INTERNAL = 12004, E_URL = 12005, E_SCHEME = 12006, E_NAME = 12007, E_OPTION = 12009, E_STATE = 12019, E_CONNECT = 12029, E_CONNECTION = 12030,
	E_DATE = 12037, E_CN = 12038, E_CA = 12045, E_HEADER = 12150, E_RESPONSE = 12152, E_REDIRECT = 12156, E_CHANNEL = 12157, E_USAGE = 12179, E_SECURE = 12175, E_CANCELLED = 12017 };

typedef struct { char *p; size_t n, cap; } Buf;
static void add(Buf *b, const void *s, size_t n) {
	if (b->n + n + 1 > b->cap) b->p = realloc(b->p, b->cap = (b->n + n) * 2 + 64);
	memcpy(b->p + b->n, s, n);
	b->p[b->n += n] = 0;
}
static void adds(Buf *b, const char *s) { add(b, s, strlen(s)); }

typedef struct Cookie { char *domain, *path, *name, *value; bool secure, host_only; struct Cookie *next; } Cookie;
enum { H_SESSION = 1, H_CONNECT, H_REQUEST };
typedef void (WINAPI *Callback)(void *, uintptr_t, DWORD, void *, DWORD);
typedef struct H {
	uint32_t magic;
	int type;
	_Atomic int refs;
	bool wininet, closed;
	struct H *parent, *next;
	uintptr_t context;
	Callback cb;
	DWORD cb_mask;
	DWORD flags;                  // drapeaux d'ouverture
	int t_resolve, t_connect, t_send, t_receive; // ms
	DWORD ignore;                 // ecarts de certificat toleres a la demande du programme
	DWORD redirect_policy, disable;
	// session
	char *agent, *proxy;
	int proxy_port;
	Cookie *cookies;
	// connexion
	char *host, *user, *pass;
	int port;
	// requete
	char *verb, *path, *version;
	Buf headers;                  // « Nom: valeur\r\n » de la requete
	bool secure;
	int fd;
	bool tls;                     // fd mene a passerelle-tls et non au serveur
	Buf in;                       // recu et pas encore lu
	size_t in_at;
	int status;
	char *reason, *http_version;
	Buf raw;                      // en-tetes de reponse, ligne d'etat comprise, separes par \r\n
	bool chunked, eof, have_length, sent, received;
	uint64_t left;                // reste du corps (ou du morceau)
	uint64_t upload;              // octets que le programme doit encore ecrire
	Buf body;                     // corps donne a SendRequest, rejoue apres une redirection 307
	DWORD cert_error;
	int redirects;
	char *url;
} H;

static pthread_mutex_t hl = PTHREAD_MUTEX_INITIALIZER;
static H *all;
static H *handle(void *p, int type) {
	pthread_mutex_lock(&hl);
	H *h = all;
	while (h && h != p) h = h->next;
	if (h && (h->closed || (type && h->type != type))) h = NULL;
	pthread_mutex_unlock(&hl);
	if (!h) SETERR(6);
	return h;
}
static H *make(int type, H *parent) {
	H *h = calloc(1, sizeof *h);
	h->type = type; h->parent = parent; h->fd = -1; h->refs = 1;
	h->t_resolve = 0; h->t_connect = 60000; h->t_send = 30000; h->t_receive = 30000;
	h->redirect_policy = 1;
	if (parent) {
		parent->refs++;
		h->wininet = parent->wininet; h->context = parent->context; h->cb = parent->cb; h->cb_mask = parent->cb_mask; h->flags = parent->flags;
		h->t_resolve = parent->t_resolve; h->t_connect = parent->t_connect; h->t_send = parent->t_send; h->t_receive = parent->t_receive;
		h->ignore = parent->ignore; h->redirect_policy = parent->redirect_policy; h->disable = parent->disable;
	}
	pthread_mutex_lock(&hl);
	h->next = all; all = h;
	pthread_mutex_unlock(&hl);
	return h;
}
// WinINet a ses propres numeros d'annonce, sans masque, et n'annonce rien pour un contexte nul.
static void inotify(H *h, DWORD status, void *info, DWORD n) { if (h->wininet && h->cb && h->context) h->cb(h, h->context, status, info, n); }
static void notify(H *h, DWORD status, void *info, DWORD n) {
	if (h->wininet) { if (status == 0x800) inotify(h, 70, info, n); return; } // HANDLE_CLOSING
	if (h->cb && h->cb_mask & status) h->cb(h, h->context, status, info, n);
}
static void disconnect(H *h) {
	h->tls = false;
	if (h->fd >= 0) { close(h->fd); h->fd = -1; }
}
static void release(H *h) {
	if (--h->refs > 0) return;
	pthread_mutex_lock(&hl);
	for (H **p = &all; *p; p = &(*p)->next) if (*p == h) { *p = h->next; break; }
	pthread_mutex_unlock(&hl);
	disconnect(h);
	for (Cookie *c = h->cookies, *n; c; c = n) { n = c->next; free(c->domain); free(c->path); free(c->name); free(c->value); free(c); }
	free(h->agent); free(h->proxy); free(h->host); free(h->user); free(h->pass); free(h->verb); free(h->path); free(h->version);
	free(h->headers.p); free(h->in.p); free(h->reason); free(h->http_version); free(h->raw.p); free(h->body.p); free(h->url);
	H *parent = h->parent;
	free(h);
	if (parent) release(parent);
}
static BOOL close_handle(void *p) {
	H *h = handle(p, 0);
	if (!h) return 0;
	h->closed = true;
	if (h->fd >= 0 && h->refs > 1) shutdown(h->fd, SHUT_RDWR); // une operation en cours s'arrete
	notify(h, 0x800, &p, sizeof p); // HANDLE_CLOSING
	release(h);
	return 1;
}
static H *session_of(H *h) { while (h->parent) h = h->parent; return h; }

// --- cookies ----------------------------------------------------------------------------
static void set_cookie(H *r, const char *line) {
	H *s = session_of(r), *c = r->parent;
	const char *eq = strchr(line, '='), *end = strchr(line, ';');
	if (!eq || (end && end < eq)) return;
	Cookie *k = calloc(1, sizeof *k);
	k->name = strndup(line, eq - line);
	k->value = end ? strndup(eq + 1, end - eq - 1) : strdup(eq + 1);
	k->host_only = true;
	bool expired = false;
	for (const char *p = end; p; p = strchr(p + 1, ';')) {
		const char *a = p + 1;
		while (*a == ' ') a++;
		if (!strncasecmp(a, "domain=", 7)) {
			const char *d = a + 7 + (a[7] == '.');
			char *v = strndup(d, strcspn(d, ";"));
			size_t lv = strlen(v), lh = strlen(c->host);
			// un serveur ne pose de cookie que pour son domaine (et pas pour un suffixe seul comme « com »)
			if (strchr(v, '.') && lv <= lh && !strcasecmp(c->host + lh - lv, v) && (lv == lh || c->host[lh - lv - 1] == '.')) { free(k->domain); k->domain = v; k->host_only = false; }
			else free(v);
		} else if (!strncasecmp(a, "path=", 5)) { free(k->path); k->path = strndup(a + 5, strcspn(a + 5, ";")); }
		else if (!strncasecmp(a, "secure", 6)) k->secure = true;
		else if (!strncasecmp(a, "max-age=", 8)) expired = atol(a + 8) <= 0;
	}
	if (!k->domain) k->domain = strdup(c->host);
	if (!k->path) k->path = strdup("/");
	for (Cookie **p = &s->cookies; *p; p = &(*p)->next) if (!strcmp((*p)->name, k->name) && !strcasecmp((*p)->domain, k->domain) && !strcmp((*p)->path, k->path)) {
		Cookie *old = *p;
		*p = old->next;
		free(old->domain); free(old->path); free(old->name); free(old->value); free(old);
		break;
	}
	if (expired) { free(k->domain); free(k->path); free(k->name); free(k->value); free(k); return; }
	k->next = s->cookies; s->cookies = k;
}
static void add_cookies(H *r, Buf *out) {
	H *s = session_of(r), *c = r->parent;
	if (r->disable & 1) return; // WINHTTP_DISABLE_COOKIES
	bool any = false;
	for (Cookie *k = s->cookies; k; k = k->next) {
		size_t lv = strlen(k->domain), lh = strlen(c->host);
		bool host = k->host_only ? !strcasecmp(c->host, k->domain) : lv <= lh && !strcasecmp(c->host + lh - lv, k->domain) && (lv == lh || c->host[lh - lv - 1] == '.');
		if (!host || (k->secure && !r->secure) || strncmp(r->path, k->path, strlen(k->path))) continue;
		adds(out, any ? "; " : "Cookie: ");
		adds(out, k->name); adds(out, "="); adds(out, k->value);
		any = true;
	}
	if (any) adds(out, "\r\n");
}

// --- en-tetes ---------------------------------------------------------------------------
// Ligne « Nom: valeur » suivante d'un bloc ; rend le debut de la valeur et sa longueur.
static const char *find_header(const char *block, const char *name, int index, size_t *len) {
	size_t n = strlen(name);
	for (const char *p = block; p && *p;) {
		const char *e = strstr(p, "\r\n");
		size_t l = e ? (size_t)(e - p) : strlen(p);
		if (l > n && p[n] == ':' && !strncasecmp(p, name, n) && !index--) {
			const char *v = p + n + 1;
			while (v < p + l && (*v == ' ' || *v == '\t')) v++;
			size_t k = p + l - v;
			while (k && (v[k - 1] == ' ' || v[k - 1] == '\t')) k--;
			*len = k;
			return v;
		}
		p = e ? e + 2 : NULL;
	}
	return NULL;
}
static void remove_header(Buf *b, const char *name, size_t n) {
	for (char *p = b->p; p && *p;) {
		char *e = strstr(p, "\r\n");
		char *next = e ? e + 2 : p + strlen(p);
		if ((size_t)(next - p) > n && p[n] == ':' && !strncasecmp(p, name, n)) { memmove(p, next, b->p + b->n - next + 1); b->n -= next - p; }
		else p = next;
	}
}
// Drapeaux d'ajout : ADD 0x20000000, ADD_IF_NEW 0x10000000, REPLACE 0x80000000, fusion par virgule 0x40000000.
static BOOL add_headers(H *h, const char *s, DWORD mode) {
	while (s && *s) {
		const char *e = strpbrk(s, "\r\n");
		size_t l = e ? (size_t)(e - s) : strlen(s);
		const char *c = memchr(s, ':', l);
		if (l) {
			if (!c || c == s) { SETERR(87); return 0; }
			size_t n = c - s, vl;
			char *name = strndup(s, n);
			const char *old = find_header(h->headers.p, name, 0, &vl), *v = c + 1;
			while (v < s + l && *v == ' ') v++;
			if (mode & 0x10000000 && old) { free(name); SETERR(12155); return 0; }
			if (mode & 0x40000000 && old) {
				char *merged;
				if (asprintf(&merged, "%s: %.*s, %.*s\r\n", name, (int)vl, old, (int)(s + l - v), v) >= 0) { remove_header(&h->headers, name, n); adds(&h->headers, merged); free(merged); }
			} else {
				if (mode & 0x80000000) remove_header(&h->headers, name, n);
				if (v < s + l) { add(&h->headers, s, l); adds(&h->headers, "\r\n"); }
			}
			free(name);
		}
		s = e ? e + 1 : s + l;
	}
	return 1;
}

// --- transport --------------------------------------------------------------------------
static int wait_fd(int fd, short ev, int ms) {
	struct pollfd p = {fd, ev, 0};
	int r;
	do r = poll(&p, 1, ms > 0 ? ms : -1); while (r < 0 && errno == EINTR);
	return r;
}
static int tcp_connect(H *r, const char *host, int port) {
	char service[12];
	snprintf(service, sizeof service, "%d", port);
	struct addrinfo hint = {.ai_socktype = SOCK_STREAM}, *list, *a;
	if (noms_cherche(host, service, &hint, &list)) return E_NAME;
	int error = E_CONNECT;
	for (a = list; a; a = a->ai_next) {
		int fd = socket(a->ai_family, SOCK_STREAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
		if (fd < 0) continue;
		int ok = !connect(fd, a->ai_addr, a->ai_addrlen);
		if (!ok && errno == EINPROGRESS) {
			int w = wait_fd(fd, POLLOUT, r->t_connect), e = 0;
			socklen_t l = 4;
			getsockopt(fd, SOL_SOCKET, SO_ERROR, &e, &l);
			ok = w > 0 && !e;
			error = w ? E_CONNECT : E_TIMEOUT;
		}
		if (ok) { r->fd = fd; error = 0; break; }
		close(fd);
	}
	noms_libere(list);
	return error;
}
// Lecture et ecriture : rendent le nombre d'octets, 0 a la fin, -code en cas d'echec.
static int io(H *r, void *b, size_t n, bool wr) {
	if (r->tls && n > TLS_BLOC) n = TLS_BLOC; // la lecture se fait toujours avec au moins TLS_BLOC de place
	for (;;) {
		long k;
		if (wr) {
			k = send(r->fd, b, n, MSG_NOSIGNAL);
			if (k >= 0) return k;
		} else if (!r->tls) {
			k = recv(r->fd, b, n, 0);
			if (k >= 0) return k;
		} else { // un message : sa nature puis les donnees ; seul TLS_FIN est une fin normale
			char kind = 0;
			struct iovec v[2] = {{&kind, 1}, {b, n}};
			struct msghdr m = {.msg_iov = v, .msg_iovlen = 2};
			k = recvmsg(r->fd, &m, 0);
			if (k > 1 && kind == TLS_DONNEES && !(m.msg_flags & MSG_TRUNC)) return k - 1;
			if (k == 1 && kind == TLS_FIN) return 0;
			if (k >= 0) return -E_CONNECTION; // erreur TLS, ou programme TLS disparu
		}
		if (errno == EINTR) continue;
		if (errno != EAGAIN) return -E_CONNECTION;
		if (!wait_fd(r->fd, wr ? POLLOUT : POLLIN, wr ? r->t_send : r->t_receive)) return -E_TIMEOUT;
	}
}
static int send_all(H *r, const void *b, size_t n) {
	for (size_t o = 0; o < n;) {
		int k = io(r, (char *)b + o, n - o > 1 << 20 ? 1 << 20 : n - o, true);
		if (k <= 0) return k ? -k : E_CONNECTION;
		o += k;
	}
	return 0;
}
static int fill(H *r) { // ajoute ce qui arrive au tampon : octets lus, 0 a la fin, -code
	char t[16384];
	int k = io(r, t, sizeof t, false);
	if (k > 0) {
		if (r->in_at == r->in.n) r->in.n = r->in_at = 0;
		add(&r->in, t, k);
	}
	return k;
}

// Le programme TLS : lance a la premiere connexion HTTPS, un seul par processus, pour les deux tailles.
// Il est a cote de la passerelle ou dans /usr/lib/beretos ; rien du programme Windows n'entre dans son environnement.
static pid_t tls_spawn(int *control) {
	char self[4096], path[4200];
	ssize_t n = readlink("/proc/self/exe", self, sizeof self - 1);
	self[n > 0 ? n : 0] = 0;
	char *slash = strrchr(self, '/');
	snprintf(path, sizeof path, "%.*s/passerelle-tls", slash ? (int)(slash - self) : 0, self);
	const char *prog = access(path, X_OK) ? "/usr/lib/beretos/passerelle-tls" : path;
	int s[2];
	if (access(prog, X_OK) || socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0, s)) return -1;
	char ca[4200] = "", *argv[] = {"passerelle-tls", NULL}, *envp[] = {NULL, NULL};
	const char *extra = getenv("PASSERELLE_CA"); // autorite ajoutee par l'utilisateur (essais, entreprise)
	if (extra) { snprintf(ca, sizeof ca, "PASSERELLE_CA=%s", extra); envp[0] = ca; }
	pid_t p = fork();
	if (!p) {
		if (s[1] == 3) fcntl(3, F_SETFD, 0); else dup2(s[1], 3);
		execve(prog, argv, envp);
		_exit(127);
	}
	close(s[1]);
	if (p < 0) { close(s[0]); return -1; }
	*control = s[0];
	return p;
}
// Confie la connexion deja ouverte : le programme TLS recoit la prise du serveur et un bout d'une paire.
static bool tls_hand(const TlsDemande *q, int server, int data) {
	static int control = -1;
	static pid_t helper;
	static pthread_mutex_t m = PTHREAD_MUTEX_INITIALIZER;
	int fds[2] = {server, data};
	union { char b[CMSG_SPACE(sizeof fds)]; struct cmsghdr align; } c = {0};
	struct iovec v = {(void *)q, sizeof *q};
	struct msghdr msg = {.msg_iov = &v, .msg_iovlen = 1, .msg_control = c.b, .msg_controllen = sizeof c.b};
	struct cmsghdr *h = CMSG_FIRSTHDR(&msg);
	h->cmsg_level = SOL_SOCKET; h->cmsg_type = SCM_RIGHTS; h->cmsg_len = CMSG_LEN(sizeof fds);
	memcpy(CMSG_DATA(h), fds, sizeof fds);
	bool sent = false;
	pthread_mutex_lock(&m);
	for (int attempt = 0; attempt < 2 && !sent; attempt++) {
		if (control < 0 && (helper = tls_spawn(&control)) < 0) break;
		sent = sendmsg(control, &msg, MSG_NOSIGNAL) == (ssize_t)sizeof *q;
		if (!sent) { close(control); control = -1; waitpid(helper, NULL, WNOHANG); } // mort : on le relance une fois
	}
	pthread_mutex_unlock(&m);
	return sent;
}
// Verification de certificats sans connexion (certificats.c) : fd porte la demande puis la chaine. Faux : pas de reponse.
bool tls_certificats(int fd, const char *host, TlsReponse *a) {
	TlsDemande q = {.ignore = CERT_VERIFIER};
	int s[2];
	if (host && (!*host || strlen(host) >= sizeof q.hote)) return false;
	if (host) strcpy(q.hote, host);
	if (socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0, s)) return false;
	bool ok = tls_hand(&q, fd, s[1]);
	close(s[1]);
	ok = ok && wait_fd(s[0], POLLIN, 30000) && recv(s[0], a, sizeof *a, 0) == sizeof *a;
	close(s[0]);
	return ok;
}
// 0, -1 (certificat refuse, voir cert_error) ou un code d'erreur. Aucun repli : sans programme TLS, echec.
static int tls_start(H *r, const char *host) {
	TlsDemande q = {.ignore = r->ignore, .delai = r->t_receive};
	int s[2];
	if (strlen(host) >= sizeof q.hote) return E_CHANNEL;
	strcpy(q.hote, host);
	if (socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0, s)) return E_CHANNEL;
	bool sent = tls_hand(&q, r->fd, s[1]);
	close(s[1]);
	if (!sent) { close(s[0]); return E_CHANNEL; }
	close(r->fd); // le programme TLS a la sienne
	r->fd = s[0];
	fcntl(r->fd, F_SETFL, O_NONBLOCK);
	r->cert_error = 0;
	TlsReponse a;
	// le delai est tenu par le programme TLS a chaque echange ; la marge couvre un programme bloque
	if (!wait_fd(r->fd, POLLIN, r->t_receive > 0 ? r->t_receive + 5000 : 0)) return E_TIMEOUT;
	if (recv(r->fd, &a, sizeof a, 0) != sizeof a) return E_CHANNEL;
	if (a.etat == TLS_CERTIFICAT) { r->cert_error = a.certificat; return -1; }
	if (a.etat) return a.etat == TLS_DELAI ? E_TIMEOUT : E_CHANNEL;
	r->tls = true;
	return 0;
}
static int cert_code(H *r) {
	if (!r->wininet) return E_SECURE;
	return r->cert_error == BAD_DATE ? E_DATE : r->cert_error == BAD_CN ? E_CN : r->cert_error == BAD_USAGE ? E_USAGE : E_CA;
}
static int open_connection(H *r) {
	H *c = r->parent, *s = session_of(r);
	disconnect(r);
	r->in.n = r->in_at = 0;
	int e = s->proxy ? tcp_connect(r, s->proxy, s->proxy_port) : tcp_connect(r, c->host, c->port);
	if (e) return e;
	if (s->proxy && r->secure) { // tunnel : le TLS reste de bout en bout
		Buf q = {0};
		char t[600];
		snprintf(t, sizeof t, "CONNECT %s:%d HTTP/1.1\r\nHost: %s:%d\r\n\r\n", c->host, c->port, c->host, c->port);
		adds(&q, t);
		e = send_all(r, q.p, q.n);
		free(q.p);
		while (!e && !(r->in.p && memmem(r->in.p, r->in.n, "\r\n\r\n", 4))) if (fill(r) <= 0 || r->in.n > 65536) e = E_CONNECT;
		if (!e && (r->in.n < 12 || memcmp(r->in.p + 9, "200", 3))) e = E_CONNECT;
		r->in.n = r->in_at = 0;
		if (e) return e;
	}
	if (r->secure) {
		e = tls_start(r, c->host);
		if (e == -1) {
			DWORD why = r->cert_error == BAD_CA ? 8 : r->cert_error == BAD_CN ? 0x10 : r->cert_error == BAD_DATE ? 0x20 : 0x40; // drapeaux de l'annonce SECURE_FAILURE
			if (!r->wininet) notify(r, 0x10000, &why, 4);
			e = cert_code(r);
		}
		if (e) { disconnect(r); return e; }
	}
	return 0;
}

// --- requete ----------------------------------------------------------------------------
static void base64(Buf *out, const char *s, size_t n) {
	static const char t[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
	for (size_t i = 0; i < n; i += 3) {
		unsigned v = (uint8_t)s[i] << 16 | (i + 1 < n ? (uint8_t)s[i + 1] << 8 : 0) | (i + 2 < n ? (uint8_t)s[i + 2] : 0);
		char q[4] = {t[v >> 18], t[v >> 12 & 63], i + 1 < n ? t[v >> 6 & 63] : '=', i + 2 < n ? t[v & 63] : '='};
		add(out, q, 4);
	}
}
static bool default_port(H *r) { return r->parent->port == (r->secure ? 443 : 80); }
static int send_request(H *r, uint64_t total) {
	H *c = r->parent, *s = session_of(r);
	int e = open_connection(r);
	if (e) return e;
	Buf q = {0};
	char t[700], port[12] = "";
	if (!default_port(r)) snprintf(port, sizeof port, ":%d", c->port);
	adds(&q, r->verb); adds(&q, " ");
	if (s->proxy && !r->secure) { snprintf(t, sizeof t, "http://%s:%d", c->host, c->port); adds(&q, t); }
	for (const char *p = r->path; *p; p++) if ((uint8_t)*p <= ' ' || (uint8_t)*p >= 127) { snprintf(t, sizeof t, "%%%02X", (uint8_t)*p); adds(&q, t); } else add(&q, p, 1);
	adds(&q, " HTTP/1.1\r\n");
	size_t vl;
	if (!find_header(r->headers.p, "Host", 0, &vl)) { snprintf(t, sizeof t, strchr(c->host, ':') ? "Host: [%.600s]%s\r\n" : "Host: %.600s%s\r\n", c->host, port); adds(&q, t); }
	if (s->agent && *s->agent && !find_header(r->headers.p, "User-Agent", 0, &vl)) { adds(&q, "User-Agent: "); adds(&q, s->agent); adds(&q, "\r\n"); }
	const char *user = r->user ? r->user : c->user, *pass = r->user ? r->pass : c->pass;
	if (user && *user && !find_header(r->headers.p, "Authorization", 0, &vl)) {
		Buf cred = {0};
		adds(&cred, user); adds(&cred, ":"); adds(&cred, pass ? pass : "");
		adds(&q, "Authorization: Basic "); base64(&q, cred.p, cred.n); adds(&q, "\r\n");
		free(cred.p);
	}
	if (r->headers.n) adds(&q, r->headers.p);
	add_cookies(r, &q);
	if (!find_header(r->headers.p, "Content-Length", 0, &vl) && !find_header(r->headers.p, "Transfer-Encoding", 0, &vl) && (total || !strcmp(r->verb, "POST") || !strcmp(r->verb, "PUT"))) {
		snprintf(t, sizeof t, "Content-Length: %llu\r\n", (unsigned long long)total);
		adds(&q, t);
	}
	adds(&q, "Connection: close\r\n\r\n");
	e = send_all(r, q.p, q.n);
	free(q.p);
	if (!e && r->body.n) e = send_all(r, r->body.p, r->body.n);
	r->upload = total > r->body.n ? total - r->body.n : 0;
	r->sent = !e;
	r->received = false;
	return e;
}
static bool split_url(const char *url, bool *secure, char **user, char **pass, char **host, int *port, char **path);
static int receive(H *r) {
	if (!r->sent) return E_STATE;
	for (;;) {
		char *end;
		while (!(r->in.p && (end = memmem(r->in.p + r->in_at, r->in.n - r->in_at, "\r\n\r\n", 4)))) {
			int k = fill(r);
			if (k < 0) return -k;
			if (!k) return E_CONNECTION;
			if (r->in.n - r->in_at > 1 << 18) return E_RESPONSE;
		}
		const char *head = r->in.p + r->in_at;
		size_t n = end + 2 - head;
		if (n < 13 || strncmp(head, "HTTP/1.", 7)) return E_RESPONSE;
		r->raw.n = 0;
		add(&r->raw, head, n);
		r->in_at = end + 4 - r->in.p;
		r->status = atoi(head + 9);
		free(r->http_version); r->http_version = strndup(head, 8);
		const char *eol = strstr(r->raw.p, "\r\n"), *why = r->raw.p + 12;
		if (*why == ' ') why++;
		free(r->reason); r->reason = strndup(why, eol > why ? eol - why : 0);
		if (r->status >= 100 && r->status < 200) continue; // « 100 Continue »
		break;
	}
	const char *fields = strstr(r->raw.p, "\r\n") + 2, *v;
	size_t l;
	for (int i = 0; (v = find_header(fields, "Set-Cookie", i, &l)); i++) if (!(r->disable & 1)) { char *line = strndup(v, l); set_cookie(r, line); free(line); }
	r->chunked = (v = find_header(fields, "Transfer-Encoding", 0, &l)) && memmem(v, l, "chunked", 7);
	r->have_length = !r->chunked && (v = find_header(fields, "Content-Length", 0, &l));
	r->left = r->have_length ? strtoull(v, NULL, 10) : 0;
	r->eof = !strcmp(r->verb, "HEAD") || r->status == 204 || r->status == 304 || (r->have_length && !r->left);
	r->received = true;
	return 0;
}
// Envoie (si besoin) puis lit la reponse, en suivant les redirections.
static int response(H *r) {
	for (;;) {
		int e = receive(r);
		if (e) return e;
		int s = r->status;
		size_t l;
		const char *loc = find_header(strstr(r->raw.p, "\r\n") + 2, "Location", 0, &l);
		if (!(s == 301 || s == 302 || s == 303 || s == 307 || s == 308) || !loc || r->redirect_policy == 0 || r->disable & 2) return 0;
		if (++r->redirects > 10) return E_REDIRECT;
		char *url = strndup(loc, l), *user = NULL, *pass = NULL, *host = NULL, *path = NULL;
		bool secure = r->secure;
		int port = r->parent->port;
		if (strstr(url, "://")) {
			if (!split_url(url, &secure, &user, &pass, &host, &port, &path)) { free(url); return 0; }
		} else if (*url == '/') path = strdup(url);
		else {
			const char *slash = strrchr(r->path, '/');
			if (asprintf(&path, "%.*s%s", slash ? (int)(slash + 1 - r->path) : 0, r->path, url) < 0) path = NULL;
		}
		free(url); free(user); free(pass);
		// jamais de passage de https a http sans que le programme l'ait permis
		if (r->secure && !secure && r->redirect_policy != 2) { free(host); free(path); return 0; }
		bool moved = host && (strcasecmp(host, r->parent->host) || port != r->parent->port);
		if (s == 303 || ((s == 301 || s == 302) && !strcmp(r->verb, "POST"))) {
			if (strcmp(r->verb, "HEAD")) { free(r->verb); r->verb = strdup("GET"); }
			r->body.n = 0;
			remove_header(&r->headers, "Content-Type", 12);
			remove_header(&r->headers, "Content-Length", 14);
		} else if (r->upload) { free(host); free(path); return 0; } // corps ecrit au fil de l'eau : impossible a rejouer
		if (moved || secure != r->secure) { // autre serveur : une connexion a part, sans les identifiants
			H *old = r->parent, *c = make(H_CONNECT, old->parent);
			c->host = host ? host : strdup(old->host); c->port = port; c->closed = true; // interne
			r->parent = c;
			release(old);
			remove_header(&r->headers, "Authorization", 13);
			free(r->user); free(r->pass); r->user = r->pass = NULL;
		} else free(host);
		// les ecarts de certificat toleres ne suivent pas vers un autre serveur (ni, sous WinINet, apres une redirection)
		if (moved || r->wininet) r->ignore = 0;
		free(r->path); r->path = path;
		r->secure = secure;
		void *u = r->path;
		notify(r, 0x4000, u, 0); // REDIRECT
		e = send_request(r, r->body.n);
		if (e) return e;
	}
}
// Corps : octets copies, 0 a la fin, -code. wait : attendre qu'il y en ait.
static int chunk_header(H *r) {
	for (;;) {
		char *p = r->in.p + r->in_at, *e = r->in.p ? memmem(p, r->in.n - r->in_at, "\r\n", 2) : NULL;
		if (e) {
			if (e == p) { r->in_at += 2; continue; } // fin du morceau precedent
			r->left = strtoull(p, NULL, 16);
			if (!isxdigit((unsigned char)*p)) return E_RESPONSE;
			r->in_at = e + 2 - r->in.p;
			if (!r->left) r->eof = true;
			return 0;
		}
		int k = fill(r);
		if (k <= 0) return k ? -k : E_CONNECTION;
	}
}
static int available(H *r, int *error) { // octets du corps prets a lire
	*error = 0;
	if (!r->received) { *error = E_STATE; return 0; }
	for (;;) {
		if (r->eof) return 0;
		if (r->chunked && !r->left) { if ((*error = chunk_header(r))) return 0; continue; }
		size_t have = r->in.n - r->in_at;
		if (have) return (r->chunked || r->have_length) && have > r->left ? r->left : have;
		int k = fill(r);
		if (k < 0) { *error = -k; return 0; }
		if (!k) {
			if (r->chunked || r->have_length) *error = E_CONNECTION; // coupe avant la fin annoncee
			r->eof = true;
			return 0;
		}
	}
}
static int read_body(H *r, void *out, int cap, int *error) {
	int done = 0;
	while (done < cap) {
		if (done && r->in.n == r->in_at && wait_fd(r->fd, POLLIN, 1) <= 0 && !r->wininet) break;
		int n = available(r, error);
		if (!n) break;
		if (n > cap - done) n = cap - done;
		memcpy((char *)out + done, r->in.p + r->in_at, n);
		r->in_at += n; done += n;
		if (r->chunked || r->have_length) r->left -= n;
		if (r->have_length && !r->left) r->eof = true;
	}
	return done;
}
static int write_data(H *r, const void *b, DWORD n) {
	if (!r->sent) return E_STATE;
	int e = send_all(r, b, n);
	r->upload = r->upload > n ? r->upload - n : 0;
	return e;
}
static int begin(H *r, const void *body, DWORD n, uint64_t total) {
	r->redirects = 0;
	r->body.n = 0;
	if (body && n) add(&r->body, body, n);
	if (total < n) total = n;
	return send_request(r, total);
}

// --- adresses ---------------------------------------------------------------------------
static bool split_url(const char *url, bool *secure, char **user, char **pass, char **host, int *port, char **path) {
	*user = *pass = *host = *path = NULL;
	if (!strncasecmp(url, "https://", 8)) *secure = true, url += 8;
	else if (!strncasecmp(url, "http://", 7)) *secure = false, url += 7;
	else return false;
	size_t a = strcspn(url, "/?#");
	const char *at = memchr(url, '@', a);
	if (at) {
		const char *colon = memchr(url, ':', at - url);
		*user = strndup(url, (colon ? colon : at) - url);
		if (colon) *pass = strndup(colon + 1, at - colon - 1);
		a -= at + 1 - url; url = at + 1;
	}
	*port = *secure ? 443 : 80;
	const char *colon = NULL;
	if (*url == '[') {
		const char *close_ = memchr(url, ']', a);
		if (!close_) return false;
		*host = strndup(url + 1, close_ - url - 1);
		if (close_ + 1 < url + a && close_[1] == ':') colon = close_ + 1;
	} else {
		colon = memchr(url, ':', a);
		*host = strndup(url, colon ? (size_t)(colon - url) : a);
	}
	if (colon) *port = atoi(colon + 1);
	if (url[a] != '/' && asprintf(path, "/%s", url + a) < 0) *path = NULL;
	if (url[a] == '/') *path = strdup(url + a);
	return **host && *port > 0 && *port < 65536;
}

// --- reponses aux questions -------------------------------------------------------------
// Texte demande par QueryHeaders (UTF-8) ; NULL si absent. Les RAW_HEADERS non CRLF rendent des zeros.
static char *query_text(H *r, DWORD level, const char *name, DWORD *index, size_t *len) {
	static const struct { int code; const char *name; } known[] = {{1, "Content-Type"}, {5, "Content-Length"}, {9, "Date"}, {10, "Expires"}, {11, "Last-Modified"}, {23, "Connection"}, {25, "Cache-Control"}, {26, "Content-Base"},
		{28, "Content-Encoding"}, {29, "Content-Encoding"}, {33, "Location"}, {37, "Server"}, {40, "WWW-Authenticate"}, {42, "Accept-Ranges"}, {43, "Set-Cookie"}, {44, "Cookie"}, {47, "Content-Disposition"}, {53, "Content-Range"}, {54, "ETag"}, {63, "Transfer-Encoding"}};
	int code = level & 0xffff;
	bool request = level & 0x80000000;
	const char *block = request ? r->headers.p : r->raw.p ? strstr(r->raw.p, "\r\n") + 2 : NULL;
	if (!request && !r->received) return NULL;
	char t[32];
	if (code == 19) { snprintf(t, sizeof t, "%d", r->status); *len = strlen(t); return strdup(t); }
	if (code == 20) { *len = strlen(r->reason ? r->reason : ""); return strdup(r->reason ? r->reason : ""); }
	if (code == 18) { const char *v = request ? "HTTP/1.1" : r->http_version; *len = strlen(v); return strdup(v); }
	if (code == 45) { *len = strlen(r->verb); return strdup(r->verb); }
	if (code == 21 || code == 22) {
		Buf b = {0};
		if (request) { adds(&b, r->verb); adds(&b, " "); adds(&b, r->path); adds(&b, " HTTP/1.1\r\n"); if (r->headers.n) adds(&b, r->headers.p); }
		else add(&b, r->raw.p, r->raw.n);
		adds(&b, "\r\n");
		if (code == 21) { // lignes separees par des zeros
			size_t o = 0;
			for (size_t i = 0; i < b.n; i++) if (b.p[i] == '\r' && b.p[i + 1] == '\n') b.p[o++] = 0, i++; else b.p[o++] = b.p[i];
			b.n = o;
		}
		*len = b.n;
		return b.p;
	}
	if (code != 65535) {
		name = NULL;
		for (size_t i = 0; i < sizeof known / sizeof *known; i++) if (known[i].code == code) name = known[i].name;
	}
	size_t l;
	const char *v = name && block ? find_header(block, name, index ? *index : 0, &l) : NULL;
	if (!v) return NULL;
	if (index) ++*index;
	*len = l;
	return strndup(v, l);
}
static BOOL query_headers(H *r, DWORD level, const char *name, void *buf, DWORD *size, DWORD *index, bool wide) {
	size_t len;
	DWORD at = index ? *index : 0, next = at;
	char *s = query_text(r, level, name, &next, &len);
	if (!s) { SETERR(E_HEADER); return 0; }
	BOOL ok = 1;
	if (level & (0x20000000 | 0x08000000)) { // nombre
		size_t need = level & 0x08000000 ? 8 : 4;
		if (!buf || *size < need) { *size = need; SETERR(122); ok = 0; }
		else { uint64_t v = strtoull(s, NULL, 10); memcpy(buf, &v, need); *size = need; }
	} else if (level & 0x40000000) { // SYSTEMTIME
		struct tm m = {0};
		if (!strptime(s, "%a, %d %b %Y %H:%M:%S", &m)) { SETERR(E_HEADER); ok = 0; }
		else if (!buf || *size < 16) { *size = 16; SETERR(122); ok = 0; }
		else { uint16_t v[8] = {m.tm_year + 1900, m.tm_mon + 1, m.tm_wday, m.tm_mday, m.tm_hour, m.tm_min, m.tm_sec, 0}; memcpy(buf, v, 16); *size = 16; }
	} else if (wide) {
		int n = u8_to_u16(s, len, NULL, 0);
		if (!buf || *size < (DWORD)(n + 1) * 2) { *size = (n + 1) * 2; SETERR(122); ok = 0; }
		else { u8_to_u16(s, len, buf, n); ((wchar16 *)buf)[n] = 0; *size = n * 2; }
	} else {
		if (!buf || *size < len + 1) { *size = len + 1; SETERR(122); ok = 0; }
		else { memcpy(buf, s, len); ((char *)buf)[len] = 0; *size = len; }
	}
	if (ok && index) *index = next;
	free(s);
	return ok;
}
static BOOL fail(int e) { SETERR(e); return 0; }

// --- CrackUrl, commun aux deux bibliotheques -------------------------------------------
typedef struct { DWORD size; void *scheme; DWORD scheme_n; int id; void *host; DWORD host_n; uint16_t port; void *user; DWORD user_n; void *pass; DWORD pass_n; void *path; DWORD path_n; void *extra; DWORD extra_n; } Parts;
static BOOL part(void **ptr, DWORD *n, const void *src, size_t len, int w) { // NULL + longueur non nulle : pointer dans l'adresse
	if (*ptr) {
		if (*n <= len) { *n = len + 1; SETERR(122); return 0; }
		memcpy(*ptr, src, len * w);
		memset((char *)*ptr + len * w, 0, w);
		*n = len;
	} else if (*n) { *ptr = len ? (void *)src : NULL; *n = len; }
	return 1;
}
// s : adresse en UTF-16 reduite a un octet par position (seuls les separateurs ASCII comptent) ; base : l'originale.
static BOOL crack(const char *s, size_t len, const char *base, int w, Parts *p, bool wininet) {
	const char *colon = strstr(s, "://");
	if (!colon || colon == s) return fail(E_SCHEME);
	size_t sl = colon - s;
	bool https = sl == 5 && !strncasecmp(s, "https", 5), http = sl == 4 && !strncasecmp(s, "http", 4), ftp = sl == 3 && !strncasecmp(s, "ftp", 3);
	if (!https && !http && !ftp) return fail(E_SCHEME);
	size_t h = sl + 3, a = h + strcspn(s + h, "/?#");
	const char *at = memchr(s + h, '@', a - h);
	size_t ub = 0, un = 0, pb = 0, pn = 0;
	if (at) {
		const char *c = memchr(s + h, ':', at - (s + h));
		ub = h; un = (c ? c : at) - (s + h);
		if (c) pb = c + 1 - s, pn = at - c - 1;
		h = at + 1 - s;
	}
	const char *c = memchr(s + h, ':', a - h);
	if (s[h] == '[') { const char *b = memchr(s + h, ']', a - h); c = b && b + 1 < s + a && b[1] == ':' ? b + 1 : NULL; }
	size_t hn = (c ? (size_t)(c - s) : a) - h;
	if (!hn) return fail(E_URL);
	int port = c ? atoi(c + 1) : https ? 443 : http ? 80 : 21;
	size_t x = a + strcspn(s + a, "?#");
	p->id = wininet ? ftp ? 1 : https ? 4 : 3 : https ? 2 : 1;
	p->port = port;
	if (!part(&p->scheme, &p->scheme_n, base, sl, w) || !part(&p->host, &p->host_n, base + (s[h] == '[' ? h + 1 : h) * w, s[h] == '[' ? hn - 2 : hn, w)
		|| !part(&p->user, &p->user_n, base + ub * w, un, w) || !part(&p->pass, &p->pass_n, base + pb * w, pn, w)) return 0;
	if (!p->extra && !p->extra_n) x = len; // sans champ « extra », le chemin garde la suite
	if (!part(&p->path, &p->path_n, base + a * w, x - a, w)) return 0;
	if (!part(&p->extra, &p->extra_n, base + x * w, len - x, w)) return 0;
	return 1;
}
static BOOL crack_w(const wchar16 *url, DWORD n, Parts *p, bool wininet) {
	if (!url || !p) return fail(87);
	size_t len = n ? n : wlen(url);
	char *s = calloc(1, len + 1);
	for (size_t i = 0; i < len; i++) s[i] = url[i] < 128 ? url[i] : 'x';
	BOOL ok = crack(s, len, (const char *)url, 2, p, wininet);
	free(s);
	return ok;
}
static BOOL crack_a(const char *url, DWORD n, Parts *p, bool wininet) {
	if (!url || !p) return fail(87);
	size_t len = n ? n : strlen(url);
	char *s = strndup(url, len);
	BOOL ok = crack(s, len, url, 1, p, wininet);
	free(s);
	return ok;
}

// --- options communes -------------------------------------------------------------------
static BOOL set_common(H *h, DWORD opt, const void *v, DWORD n, bool wide) {
	DWORD x = n >= 4 && v ? *(const DWORD *)v : 0;
	bool wi = h->wininet;
	if (opt == 31) { // SECURITY_FLAGS ; WinINet les ajoute a ceux deja demandes a l'ouverture de la requete
		h->ignore = (wi ? h->ignore : 0) | (x & (BAD_CA | BAD_USAGE | BAD_CN | BAD_DATE));
		return 1;
	}
	if (opt == 45 && n >= sizeof(void *)) { h->context = *(const uintptr_t *)v; return 1; } // CONTEXT_VALUE
	if (opt == 2) { h->t_connect = x; return 1; }
	if (opt == 5) { h->t_send = x; return 1; }
	if (opt == 6) { h->t_receive = x; return 1; }
	if (!wi) {
		if (opt == 3) { h->t_connect = x; return 1; }
		if (opt == 63) { h->disable |= (x & 1) | (x & 2 ? 2 : 0); return 1; } // DISABLE_FEATURE : cookies, redirections
		if (opt == 88) { h->redirect_policy = x; return 1; }
		if (opt == 79) return x & 1 ? fail(E_OPTION) : 1; // ENABLE_FEATURE : verifier la revocation n'est pas pris en charge
		if (opt == 84 || opt == 133 || opt == 73 || opt == 74 || opt == 4 || opt == 7 || opt == 77 || opt == 91) return 1; // protocoles TLS, HTTP/2, limites : sans effet ici
	} else {
		if (opt == 3 || opt == 4 || opt == 7 || opt == 8 || opt == 73 || opt == 74 || opt == 76 || opt == 77) return 1;
		if (opt == 41) { H *s = session_of(h); free(s->agent); s->agent = wide ? u8dup(v) : strndup(v, n); return 1; }
		if (opt == 28 || opt == 29) { char **f = opt == 28 ? &h->user : &h->pass; free(*f); *f = wide ? u8dup(v) : strdup(v); return 1; }
	}
	return fail(E_OPTION);
}
static BOOL query_common(H *h, DWORD opt, void *v, DWORD *n) {
	DWORD x;
	if (opt == 31) x = h->ignore | (h->secure ? 0x10000000 : 0); // SECURITY_FLAG_STRENGTH_STRONG
	else if (opt == 45) {
		if (!v || *n < sizeof(void *)) { *n = sizeof(void *); return fail(122); }
		memcpy(v, &h->context, sizeof(void *)); *n = sizeof(void *); return 1;
	} else if (opt == 2 || opt == 3) x = h->t_connect;
	else if (opt == 5) x = h->t_send;
	else if (opt == 6) x = h->t_receive;
	else return fail(E_OPTION);
	if (!v || *n < 4) { *n = 4; return fail(122); }
	memcpy(v, &x, 4); *n = 4;
	return 1;
}

// --- WinHTTP ----------------------------------------------------------------------------
static void set_proxy(H *s, const wchar16 *proxy) {
	char *p = u8dup(proxy), *q = p, *f;
	if ((f = strstr(q, "https="))) q = f + 6; else if ((f = strstr(q, "http="))) q = f + 5;
	if ((f = strstr(q, "://"))) q = f + 3;
	q[strcspn(q, "; /")] = 0;
	s->proxy_port = 80;
	if ((f = strrchr(q, ':'))) { *f = 0; s->proxy_port = atoi(f + 1); }
	if (*q) s->proxy = strdup(q);
	free(p);
}
W(void *, WinHttpOpen, const wchar16 *agent, DWORD access, const wchar16 *proxy, const wchar16 *bypass, DWORD flags) {
	H *s = make(H_SESSION, NULL);
	s->agent = u8dup(agent);
	s->flags = flags;
	if (access == 3 && proxy) set_proxy(s, proxy); // WINHTTP_ACCESS_TYPE_NAMED_PROXY
	SETERR(0);
	return s;
}
W(void *, WinHttpConnect, void *hs, const wchar16 *host, uint16_t port, DWORD reserved) {
	H *s = handle(hs, H_SESSION);
	if (!s) return NULL;
	if (!host || !*host) { SETERR(87); return NULL; }
	H *c = make(H_CONNECT, s);
	c->host = u8dup(host); c->port = port;
	if (*c->host == '[') { size_t n = strlen(c->host); memmove(c->host, c->host + 1, n); c->host[n - 2] = 0; }
	SETERR(0);
	return c;
}
W(void *, WinHttpOpenRequest, void *hc, const wchar16 *verb, const wchar16 *path, const wchar16 *version, const wchar16 *referrer, const wchar16 **types, DWORD flags) {
	H *c = handle(hc, H_CONNECT);
	if (!c) return NULL;
	H *r = make(H_REQUEST, c);
	r->secure = flags & 0x00800000;
	if (!c->port) c->port = r->secure ? 443 : 80;
	r->verb = verb && *verb ? u8dup(verb) : strdup("GET");
	char *p = path ? u8dup(path) : strdup("");
	if (asprintf(&r->path, "%s%s", *p == '/' ? "" : "/", p) < 0) r->path = NULL;
	free(p);
	if (referrer) { char *f = u8dup(referrer); adds(&r->headers, "Referer: "); adds(&r->headers, f); adds(&r->headers, "\r\n"); free(f); }
	for (; types && *types; types++) { char *t = u8dup(*types); adds(&r->headers, "Accept: "); adds(&r->headers, t); adds(&r->headers, "\r\n"); free(t); }
	SETERR(0);
	return r;
}
W(BOOL, WinHttpAddRequestHeaders, void *hr, const wchar16 *headers, DWORD len, DWORD mode) {
	H *r = handle(hr, H_REQUEST);
	if (!r) return 0;
	if (!headers) return fail(87);
	char *u = len == ~0u ? u8dup(headers) : NULL;
	if (!u) { wchar16 *t = calloc(len + 1, 2); memcpy(t, headers, len * 2); u = u8dup(t); free(t); }
	BOOL ok = add_headers(r, u, mode);
	free(u);
	if (ok) SETERR(0);
	return ok;
}
// Operations asynchrones : un fil fait le travail puis appelle le programme.
typedef struct { H *r; int kind; void *buf; DWORD n; uint64_t total; } Job;
enum { J_SEND = 5, J_RECEIVE = 1, J_QUERY = 2, J_READ = 3, J_WRITE = 4 }; // aussi le « resultat » d'une annonce d'erreur
static void do_job(Job *j) {
	H *r = j->r;
	int e = 0;
	DWORD n = 0;
	if (j->kind == J_SEND) e = begin(r, j->buf, j->n, j->total);
	else if (j->kind == J_RECEIVE) e = response(r);
	else if (j->kind == J_QUERY) n = available(r, &e);
	else if (j->kind == J_READ) n = read_body(r, j->buf, j->n, &e);
	else { e = write_data(r, j->buf, j->n); n = j->n; }
	if (!r->closed) {
		if (e) {
			struct { uintptr_t result; DWORD error; } why = {j->kind, e};
			SETERR(e);
			notify(r, 0x200000, &why, sizeof why);
		} else if (j->kind == J_SEND) notify(r, 0x400000, NULL, 0);
		else if (j->kind == J_RECEIVE) notify(r, 0x20000, NULL, 0);
		else if (j->kind == J_QUERY) notify(r, 0x40000, &n, 4);
		else if (j->kind == J_READ) notify(r, 0x80000, j->buf, n);
		else notify(r, 0x100000, &n, 4);
	}
}
static DWORD WINAPI job_thread(void *arg) {
	Job *j = arg;
	do_job(j);
	release(j->r);
	free(j);
	return 0;
}
static BOOL run_job(H *r, int kind, void *buf, DWORD n, uint64_t total) {
	Job *j = malloc(sizeof *j);
	*j = (Job){r, kind, buf, n, total};
	r->refs++;
	BOOL WINAPI w_CloseHandle(HANDLE);
	HANDLE t = thread_create(0, (void *)job_thread, j, 0, NULL);
	if (!t) { release(r); free(j); return fail(8); }
	w_CloseHandle(t);
	SETERR(0);
	return 1;
}
W(BOOL, WinHttpSendRequest, void *hr, const wchar16 *headers, DWORD hlen, void *body, DWORD n, DWORD total, uintptr_t context_) {
	H *r = handle(hr, H_REQUEST);
	if (!r) return 0;
	if (context_) r->context = context_;
	if (headers && hlen && !w_WinHttpAddRequestHeaders(hr, headers, hlen, 0xa0000000)) return 0;
	if (r->flags & 0x10000000) return run_job(r, J_SEND, body, n, total);
	int e = begin(r, body, n, total);
	return e ? fail(e) : (SETERR(0), 1);
}
W(BOOL, WinHttpReceiveResponse, void *hr, void *reserved) {
	H *r = handle(hr, H_REQUEST);
	if (!r) return 0;
	if (r->flags & 0x10000000) return run_job(r, J_RECEIVE, NULL, 0, 0);
	int e = response(r);
	return e ? fail(e) : (SETERR(0), 1);
}
W(BOOL, WinHttpWriteData, void *hr, const void *b, DWORD n, DWORD *written) {
	H *r = handle(hr, H_REQUEST);
	if (!r) return 0;
	if (r->flags & 0x10000000) return run_job(r, J_WRITE, (void *)b, n, 0);
	int e = write_data(r, b, n);
	if (e) return fail(e);
	if (written) *written = n;
	SETERR(0);
	return 1;
}
W(BOOL, WinHttpQueryDataAvailable, void *hr, DWORD *n) {
	H *r = handle(hr, H_REQUEST);
	if (!r) return 0;
	if (r->flags & 0x10000000) return run_job(r, J_QUERY, NULL, 0, 0);
	int e, k = available(r, &e);
	if (e) return fail(e);
	if (n) *n = k;
	SETERR(0);
	return 1;
}
W(BOOL, WinHttpReadData, void *hr, void *b, DWORD n, DWORD *got) {
	H *r = handle(hr, H_REQUEST);
	if (!r) return 0;
	if (got) *got = 0;
	if (r->flags & 0x10000000) return run_job(r, J_READ, b, n, 0);
	int e = 0, k = read_body(r, b, n, &e);
	if (e && !k) return fail(e);
	if (got) *got = k;
	SETERR(0);
	return 1;
}
W(BOOL, WinHttpQueryHeaders, void *hr, DWORD level, const wchar16 *name, void *buf, DWORD *size, DWORD *index) {
	H *r = handle(hr, H_REQUEST);
	if (!r) return 0;
	if (!(level & 0x80000000) && !r->received) return fail(E_STATE);
	char *n = (level & 0xffff) == 65535 && name ? u8dup(name) : NULL;
	BOOL ok = query_headers(r, level, n, buf, size, index, true);
	free(n);
	if (ok) SETERR(0);
	return ok;
}
W(BOOL, WinHttpCloseHandle, void *h) { return close_handle(h); }
W(BOOL, WinHttpSetTimeouts, void *h, int resolve_, int connect_, int send_, int receive_) {
	H *x = handle(h, 0);
	if (!x) return 0;
	x->t_resolve = resolve_; x->t_connect = connect_; x->t_send = send_; x->t_receive = receive_;
	return 1;
}
W(BOOL, WinHttpSetOption, void *h, DWORD opt, const void *v, DWORD n) {
	H *x = handle(h, 0);
	return x && set_common(x, opt, v, n, true);
}
W(BOOL, WinHttpQueryOption, void *h, DWORD opt, void *v, DWORD *n) {
	H *x = handle(h, 0);
	return x && query_common(x, opt, v, n);
}
W(Callback, WinHttpSetStatusCallback, void *h, Callback cb, DWORD mask, uintptr_t reserved) {
	H *x = handle(h, 0);
	if (!x) return (Callback)(intptr_t)-1;
	Callback old = x->cb;
	x->cb = cb; x->cb_mask = mask;
	return old;
}
W(BOOL, WinHttpSetCredentials, void *hr, DWORD target, DWORD scheme, const wchar16 *user, const wchar16 *pass, void *params) {
	H *r = handle(hr, H_REQUEST);
	if (!r) return 0;
	if (target || scheme != 1) return fail(87); // seulement Basic, vers le serveur
	free(r->user); free(r->pass);
	r->user = u8dup(user); r->pass = u8dup(pass);
	return 1;
}
W(BOOL, WinHttpQueryAuthSchemes, void *hr, DWORD *supported, DWORD *first, DWORD *target) {
	H *r = handle(hr, H_REQUEST);
	if (!r || !r->received) return 0;
	size_t l;
	const char *v = find_header(strstr(r->raw.p, "\r\n") + 2, "WWW-Authenticate", 0, &l);
	if (!v || strncasecmp(v, "Basic", 5)) return fail(E_HEADER);
	*supported = *first = 1; *target = 0;
	return 1;
}
W(BOOL, WinHttpCrackUrl, const wchar16 *url, DWORD n, DWORD flags, Parts *p) { return crack_w(url, n, p, false); }
W(BOOL, WinHttpCheckPlatform, void) { return 1; }
W(BOOL, WinHttpGetIEProxyConfigForCurrentUser, void *c) { memset(c, 0, 4 * sizeof(void *)); return 1; } // aucun mandataire
W(BOOL, WinHttpGetDefaultProxyConfiguration, void *c) { memset(c, 0, 3 * sizeof(void *)); *(DWORD *)c = 1; return 1; }
W(BOOL, WinHttpGetProxyForUrl, void *s, const wchar16 *url, void *options, void *info) { return fail(12180); } // pas de decouverte automatique

// --- WinINet ----------------------------------------------------------------------------
static H *inet_open(char *agent, DWORD access, char *proxy_, DWORD flags) {
	H *s = make(H_SESSION, NULL);
	s->wininet = true;
	s->flags = flags;
	s->agent = agent;
	if (access == 3 && proxy_) { wchar16 *w = u16dup(proxy_); set_proxy(s, w); free(w); }
	free(proxy_);
	SETERR(0);
	return s;
}
W(void *, InternetOpenW, const wchar16 *agent, DWORD access, const wchar16 *proxy, const wchar16 *bypass, DWORD flags) { return inet_open(agent ? u8dup(agent) : NULL, access, proxy ? u8dup(proxy) : NULL, flags); }
W(void *, InternetOpenA, const char *agent, DWORD access, const char *proxy, const char *bypass, DWORD flags) { return inet_open(agent ? strdup(agent) : NULL, access, proxy ? strdup(proxy) : NULL, flags); }
static H *inet_connect(void *hs, const char *host, uint16_t port, const char *user, const char *pass, DWORD service, uintptr_t ctx) {
	H *s = handle(hs, H_SESSION);
	if (!s) return NULL;
	if (service != 3) { SETERR(service == 1 ? E_CONNECT : 87); return NULL; } // FTP absent : la connexion echoue
	if (!host || !*host) { SETERR(87); return NULL; }
	H *c = make(H_CONNECT, s);
	c->host = strdup(host); c->port = port; c->context = ctx;
	c->user = user ? strdup(user) : NULL; c->pass = pass ? strdup(pass) : NULL;
	inotify(c, 60, &c, sizeof c); // HANDLE_CREATED
	SETERR(0);
	return c;
}
W(void *, InternetConnectA, void *s, const char *host, uint16_t port, const char *user, const char *pass, DWORD service, DWORD flags, uintptr_t ctx) { return inet_connect(s, host, port, user, pass, service, ctx); }
W(void *, InternetConnectW, void *s, const wchar16 *host, uint16_t port, const wchar16 *user, const wchar16 *pass, DWORD service, DWORD flags, uintptr_t ctx) {
	char *h = u8dup(host), *u = user ? u8dup(user) : NULL, *p = pass ? u8dup(pass) : NULL;
	H *c = inet_connect(s, h, port, u, p, service, ctx);
	free(h); free(u); free(p);
	return c;
}
static void inet_flags(H *r, DWORD flags) {
	r->secure = flags & 0x00800000;
	if (flags & 0x1000) r->ignore |= BAD_CN;    // INTERNET_FLAG_IGNORE_CERT_CN_INVALID : demande par le programme
	if (flags & 0x2000) r->ignore |= BAD_DATE;
	if (flags & 0x00200000) r->redirect_policy = 0;
	if (flags & 0x00080000) r->disable |= 1;    // NO_COOKIES
}
static H *inet_request(void *hc, const char *verb, const char *path, const char *referrer, const char *const *types, DWORD flags, uintptr_t ctx) {
	H *c = handle(hc, H_CONNECT);
	if (!c) return NULL;
	H *r = make(H_REQUEST, c);
	r->context = ctx;
	inet_flags(r, flags);
	if (!c->port || (c->port == 80 && r->secure)) c->port = r->secure ? 443 : 80;
	r->verb = strdup(verb && *verb ? verb : "GET");
	if (asprintf(&r->path, "%s%s", path && *path == '/' ? "" : "/", path ? path : "") < 0) r->path = NULL;
	if (referrer) { adds(&r->headers, "Referer: "); adds(&r->headers, referrer); adds(&r->headers, "\r\n"); }
	for (; types && *types; types++) { adds(&r->headers, "Accept: "); adds(&r->headers, *types); adds(&r->headers, "\r\n"); }
	inotify(r, 60, &r, sizeof r);
	SETERR(0);
	return r;
}
W(void *, HttpOpenRequestA, void *c, const char *verb, const char *path, const char *version, const char *referrer, const char **types, DWORD flags, uintptr_t ctx) { return inet_request(c, verb, path, referrer, types, flags, ctx); }
W(void *, HttpOpenRequestW, void *c, const wchar16 *verb, const wchar16 *path, const wchar16 *version, const wchar16 *referrer, const wchar16 **types, DWORD flags, uintptr_t ctx) {
	char *v = verb ? u8dup(verb) : NULL, *p = path ? u8dup(path) : NULL, *f = referrer ? u8dup(referrer) : NULL, *t[33] = {0};
	for (int i = 0; types && i < 32 && types[i]; i++) t[i] = u8dup(types[i]);
	H *r = inet_request(c, v, p, f, (const char *const *)t, flags, ctx);
	free(v); free(p); free(f);
	for (int i = 0; t[i]; i++) free(t[i]);
	return r;
}
static BOOL inet_headers(void *hr, const char *h, DWORD mode) {
	H *r = handle(hr, H_REQUEST);
	return r && add_headers(r, h, mode);
}
static char *narrow(const wchar16 *s, DWORD n) {
	if (!s) return NULL;
	if (n == ~0u) return u8dup(s);
	wchar16 *t = calloc(n + 1, 2);
	memcpy(t, s, n * 2);
	char *u = u8dup(t);
	free(t);
	return u;
}
W(BOOL, HttpAddRequestHeadersA, void *r, const char *h, DWORD n, DWORD mode) {
	if (!h) return fail(87);
	char *t = n == ~0u ? strdup(h) : strndup(h, n);
	BOOL ok = inet_headers(r, t, mode ? mode : 0x20000000);
	free(t);
	return ok;
}
W(BOOL, HttpAddRequestHeadersW, void *r, const wchar16 *h, DWORD n, DWORD mode) {
	if (!h) return fail(87);
	char *t = narrow(h, n);
	BOOL ok = inet_headers(r, t, mode ? mode : 0x20000000);
	free(t);
	return ok;
}
// Mode asynchrone (INTERNET_FLAG_ASYNC, avec une fonction de rappel et un contexte) : l'appel rend ERROR_IO_PENDING,
// un fil fait le travail puis annonce INTERNET_STATUS_REQUEST_COMPLETE.
typedef struct { uintptr_t result; DWORD error; } AsyncResult;
typedef struct { H *r; int kind; void *buf; DWORD n; uint64_t total; DWORD *got; } IJob;
enum { I_SEND, I_BEGIN, I_END, I_READ, I_QUERY, I_URL };
static bool later(const H *r) { return r->flags & 0x10000000 && r->cb; } // contexte nul : en cours, mais sans annonce, comme Windows
static DWORD WINAPI inet_thread(void *arg) {
	IJob *j = arg;
	H *r = j->r;
	int e = 0;
	if (j->kind == I_URL) { // Windows annonce le descripteur apres le retour de l'appel
		usleep(10000);
		if (!r->closed) inotify(r, 60, &r, sizeof r);
	}
	if (j->kind == I_SEND || j->kind == I_BEGIN || j->kind == I_URL) {
		e = begin(r, j->buf, j->n, j->total);
		if (!e && j->kind != I_BEGIN) e = response(r);
	} else if (j->kind == I_END) e = response(r);
	else if (j->kind == I_READ) {
		int k = read_body(r, j->buf, j->n, &e);
		if (k) e = 0;
		if (j->got) *j->got = k;
	} else {
		int k = available(r, &e);
		if (j->got) *j->got = k;
	}
	if (!r->closed) {
		AsyncResult a = {e ? 0 : j->kind == I_URL ? (uintptr_t)r : 1, e};
		SETERR(e);
		inotify(r, 100, &a, sizeof a);
		if (j->kind == I_URL && e) close_handle(r);
	}
	if (j->kind == I_SEND || j->kind == I_BEGIN || j->kind == I_URL) free(j->buf);
	release(r);
	free(j);
	return 0;
}
static BOOL inet_later(H *r, int kind, const void *buf, DWORD n, uint64_t total, DWORD *got) {
	IJob *j = malloc(sizeof *j);
	*j = (IJob){r, kind, (void *)buf, n, total, got};
	if (kind == I_SEND || kind == I_BEGIN || kind == I_URL) j->buf = n ? memcpy(malloc(n), buf, n) : NULL; // le programme peut reprendre son tampon
	r->refs++;
	BOOL WINAPI w_CloseHandle(HANDLE);
	HANDLE t = thread_create(0, (void *)inet_thread, j, 0, NULL);
	if (!t) { release(r); free(j); return fail(8); }
	w_CloseHandle(t);
	SETERR(997);
	return 0;
}
static BOOL inet_send(void *hr, const char *headers, const void *body, DWORD n, uint64_t total, bool finish) {
	H *r = handle(hr, H_REQUEST);
	if (!r) return 0;
	if (headers && !add_headers(r, headers, 0xa0000000)) return 0;
	if (later(r)) return inet_later(r, finish ? I_SEND : I_BEGIN, body, n, total, NULL);
	int e = begin(r, body, n, total);
	if (!e && finish) e = response(r);
	if (e) return fail(e);
	SETERR(0);
	return 1;
}
W(BOOL, HttpSendRequestA, void *r, const char *h, DWORD hn, void *body, DWORD n) {
	char *t = h && hn ? hn == ~0u ? strdup(h) : strndup(h, hn) : NULL;
	BOOL ok = inet_send(r, t, body, n, n, true);
	free(t);
	return ok;
}
W(BOOL, HttpSendRequestW, void *r, const wchar16 *h, DWORD hn, void *body, DWORD n) {
	char *t = h && hn ? narrow(h, hn) : NULL;
	BOOL ok = inet_send(r, t, body, n, n, true);
	free(t);
	return ok;
}
typedef struct { DWORD size; void *next; const void *headers; DWORD hlen, htotal; void *body; DWORD blen, btotal; } Buffers; // INTERNET_BUFFERS
W(BOOL, HttpSendRequestExA, void *r, const Buffers *in, void *out, DWORD flags, uintptr_t ctx) {
	char *t = in && in->headers && in->hlen ? strndup(in->headers, in->hlen) : NULL;
	BOOL ok = inet_send(r, t, in ? in->body : NULL, in ? in->blen : 0, in ? in->btotal : 0, false);
	free(t);
	return ok;
}
W(BOOL, HttpSendRequestExW, void *r, const Buffers *in, void *out, DWORD flags, uintptr_t ctx) {
	char *t = in && in->headers && in->hlen ? narrow(in->headers, in->hlen) : NULL;
	BOOL ok = inet_send(r, t, in ? in->body : NULL, in ? in->blen : 0, in ? in->btotal : 0, false);
	free(t);
	return ok;
}
static BOOL inet_end(void *hr) {
	H *r = handle(hr, H_REQUEST);
	if (!r) return 0;
	if (later(r)) return inet_later(r, I_END, NULL, 0, 0, NULL);
	int e = response(r);
	return e ? fail(e) : 1;
}
W(BOOL, HttpEndRequestA, void *r, void *out, DWORD flags, uintptr_t ctx) { return inet_end(r); }
W(BOOL, HttpEndRequestW, void *r, void *out, DWORD flags, uintptr_t ctx) { return inet_end(r); }
W(BOOL, InternetWriteFile, void *hr, const void *b, DWORD n, DWORD *written) {
	H *r = handle(hr, H_REQUEST);
	if (!r) return 0;
	int e = write_data(r, b, n);
	if (e) return fail(e);
	if (written) *written = n;
	return 1;
}
static H *inet_url(void *hs, const char *url, const char *headers, DWORD flags, uintptr_t ctx) {
	H *s = handle(hs, H_SESSION);
	if (!s || !url) return NULL;
	bool secure;
	char *user, *pass, *host, *path;
	int port;
	if (!split_url(url, &secure, &user, &pass, &host, &port, &path)) { SETERR(E_SCHEME); return NULL; }
	H *c = inet_connect(s, host, port, user, pass, 3, 0); // connexion interne : jamais annoncee
	H *r = NULL;
	if (c) {
		r = inet_request(c, "GET", path, NULL, NULL, flags | (secure ? 0x00800000 : 0), 0);
		if (r) r->context = ctx;
		c->closed = true; // la requete seule est rendue au programme : la connexion part avec elle
		release(c);
	}
	free(user); free(pass); free(host); free(path);
	if (r && !later(r)) inotify(r, 60, &r, sizeof r);
	if (r && later(r)) { // le descripteur arrive avec l'annonce
		if (headers && !add_headers(r, headers, 0xa0000000)) { close_handle(r); return NULL; }
		inet_later(r, I_URL, NULL, 0, 0, NULL);
		return NULL;
	}
	if (r && !inet_send(r, headers, NULL, 0, 0, true)) {
		DWORD e = teb()->last_error;
		close_handle(r);
		SETERR(e);
		return NULL;
	}
	return r;
}
W(void *, InternetOpenUrlA, void *s, const char *url, const char *h, DWORD hn, DWORD flags, uintptr_t ctx) {
	char *t = h && hn ? hn == ~0u ? strdup(h) : strndup(h, hn) : NULL;
	H *r = inet_url(s, url, t, flags, ctx);
	free(t);
	return r;
}
W(void *, InternetOpenUrlW, void *s, const wchar16 *url, const wchar16 *h, DWORD hn, DWORD flags, uintptr_t ctx) {
	char *u = u8dup(url), *t = h && hn ? narrow(h, hn) : NULL;
	H *r = inet_url(s, u, t, flags, ctx);
	free(u); free(t);
	return r;
}
W(BOOL, InternetReadFile, void *hr, void *b, DWORD n, DWORD *got) {
	H *r = handle(hr, H_REQUEST);
	if (!r) return 0;
	if (got) *got = 0;
	if (later(r) && r->in.n == r->in_at && !r->eof) return inet_later(r, I_READ, b, n, 0, got); // rien de recu : plus tard
	int e = 0, k = read_body(r, b, n, &e);
	if (e && !k) return fail(e);
	if (got) *got = k;
	SETERR(0);
	return 1;
}
W(BOOL, InternetQueryDataAvailable, void *hr, DWORD *n, DWORD flags, uintptr_t ctx) {
	H *r = handle(hr, H_REQUEST);
	if (!r) return 0;
	if (later(r) && r->in.n == r->in_at && !r->eof) return inet_later(r, I_QUERY, NULL, 0, 0, n);
	int e, k = available(r, &e);
	if (e) return fail(e);
	if (n) *n = k;
	return 1;
}
static BOOL inet_query(void *hr, DWORD level, void *buf, DWORD *size, DWORD *index, bool wide) {
	H *r = handle(hr, H_REQUEST);
	if (!r) return 0;
	char *name = NULL;
	if ((level & 0xffff) == 65535) { // le nom est dans le tampon
		if (!buf) return fail(87);
		name = wide ? u8dup(buf) : strdup(buf);
	}
	BOOL ok = query_headers(r, level, name, buf, size, index, wide);
	free(name);
	return ok;
}
W(BOOL, HttpQueryInfoA, void *r, DWORD level, void *buf, DWORD *size, DWORD *index) { return inet_query(r, level, buf, size, index, false); }
W(BOOL, HttpQueryInfoW, void *r, DWORD level, void *buf, DWORD *size, DWORD *index) { return inet_query(r, level, buf, size, index, true); }
W(BOOL, InternetCloseHandle, void *h) { return close_handle(h); }
static BOOL inet_set(void *h, DWORD opt, const void *v, DWORD n, bool wide) {
	if (!h) return opt == 37 || opt == 39 || opt == 75 || opt == 73 || opt == 74 ? 1 : fail(E_OPTION);
	H *x = handle(h, 0);
	return x && set_common(x, opt, v, n, wide);
}
W(BOOL, InternetSetOptionA, void *h, DWORD opt, const void *v, DWORD n) { return inet_set(h, opt, v, n, false); }
W(BOOL, InternetSetOptionW, void *h, DWORD opt, const void *v, DWORD n) { return inet_set(h, opt, v, n, true); }
static BOOL inet_get(void *h, DWORD opt, void *v, DWORD *n) {
	H *x = handle(h, 0);
	return x && query_common(x, opt, v, n);
}
W(BOOL, InternetQueryOptionA, void *h, DWORD opt, void *v, DWORD *n) { return inet_get(h, opt, v, n); }
W(BOOL, InternetQueryOptionW, void *h, DWORD opt, void *v, DWORD *n) { return inet_get(h, opt, v, n); }
W(BOOL, InternetCrackUrlA, const char *url, DWORD n, DWORD flags, Parts *p) { return crack_a(url, n, p, true); }
W(BOOL, InternetCrackUrlW, const wchar16 *url, DWORD n, DWORD flags, Parts *p) { return crack_w(url, n, p, true); }
W(BOOL, InternetGetConnectedState, DWORD *flags, DWORD reserved) { if (flags) *flags = 2; return 1; } // reseau local
W(BOOL, InternetGetConnectedStateExW, DWORD *flags, wchar16 *name, DWORD n, DWORD reserved) { if (flags) *flags = 2; if (name && n) *name = 0; return 1; }
W(DWORD, InternetAttemptConnect, DWORD reserved) { return 0; }
static BOOL check_connection(const char *url) {
	bool secure;
	char *user, *pass, *host, *path;
	int port;
	if (!url || !split_url(url, &secure, &user, &pass, &host, &port, &path)) return fail(E_URL);
	H probe = {.fd = -1, .t_connect = 10000};
	int e = tcp_connect(&probe, host, port);
	disconnect(&probe);
	free(user); free(pass); free(host); free(path);
	return e ? fail(e) : 1;
}
W(BOOL, InternetCheckConnectionA, const char *url, DWORD flags, DWORD reserved) { return check_connection(url); }
W(BOOL, InternetCheckConnectionW, const wchar16 *url, DWORD flags, DWORD reserved) { char *u = url ? u8dup(url) : NULL; BOOL ok = check_connection(u); free(u); return ok; }
static void *inet_callback(void *h, void *cb) {
	H *x = handle(h, 0);
	if (!x) return (void *)-1;
	void *old = (void *)x->cb;
	x->cb = (Callback)cb;
	return old;
}
W(void *, InternetSetStatusCallbackA, void *h, void *cb) { return inet_callback(h, cb); }
W(void *, InternetSetStatusCallbackW, void *h, void *cb) { return inet_callback(h, cb); }
