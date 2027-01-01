// passerelle-tls : le TLS de WinHTTP et WinINet, hors de la passerelle, avec la libssl du systeme.
// Lance par la passerelle a sa premiere connexion HTTPS (voir protocole.h) ; il herite de son bac a sable.
// Le certificat est toujours verifie (chaine, dates, nom) : seuls les ecarts que le programme demande
// lui-meme sont toleres, et rien n'est envoye avant la fin de la verification. Aucun repli en clair.
#define _GNU_SOURCE
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <openssl/err.h>
#include <openssl/ssl.h>
#include <openssl/x509v3.h>
#include <poll.h>
#include <pthread.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/syscall.h>
#include <unistd.h>
#include "protocole.h"

static SSL_CTX *ctx;
typedef struct { TlsDemande q; int server, data; uint32_t error; } Conn;

static int verify_callback(int ok, X509_STORE_CTX *store) {
	if (ok) return 1;
	SSL *ssl = X509_STORE_CTX_get_ex_data(store, SSL_get_ex_data_X509_STORE_CTX_idx());
	Conn *c = SSL_get_app_data(ssl);
	int e = X509_STORE_CTX_get_error(store);
	uint32_t bit = e == X509_V_ERR_CERT_HAS_EXPIRED || e == X509_V_ERR_CERT_NOT_YET_VALID ? BAD_DATE
		: e == X509_V_ERR_HOSTNAME_MISMATCH || e == X509_V_ERR_IP_ADDRESS_MISMATCH ? BAD_CN
		: e == X509_V_ERR_INVALID_PURPOSE ? BAD_USAGE : BAD_CA;
	if (c->q.ignore & bit) return 1; // le programme a demande a passer outre
	c->error = bit;
	return 0;
}
static int wait_fd(int fd, short ev, int ms) {
	struct pollfd p = {fd, ev, 0};
	int r;
	do r = poll(&p, 1, ms > 0 ? ms : -1); while (r < 0 && errno == EINTR);
	return r;
}
static int handshake(Conn *c, SSL *ssl) {
	const char *host = c->q.hote;
	SSL_set_app_data(ssl, c);
	if (!SSL_set_fd(ssl, c->server)) return TLS_CANAL;
	unsigned char ip[16];
	if (inet_pton(AF_INET, host, ip) == 1 || inet_pton(AF_INET6, host, ip) == 1) {
		if (!X509_VERIFY_PARAM_set1_ip_asc(SSL_get0_param(ssl), host)) return TLS_CANAL;
	} else if (!*host || !SSL_set1_host(ssl, host) || !SSL_set_tlsext_host_name(ssl, host)) return TLS_CANAL;
	for (;;) {
		ERR_clear_error();
		int k = SSL_connect(ssl);
		if (k == 1) break;
		int e = SSL_get_error(ssl, k);
		if (e == SSL_ERROR_WANT_READ || e == SSL_ERROR_WANT_WRITE) {
			if (wait_fd(c->server, e == SSL_ERROR_WANT_READ ? POLLIN : POLLOUT, c->q.delai) > 0) continue;
			return TLS_DELAI;
		}
		return c->error ? TLS_CERTIFICAT : TLS_CANAL;
	}
	// ceinture : sans demande du programme, seul un resultat de verification parfait passe
	if (!SSL_get0_peer_certificate(ssl) || (!c->q.ignore && SSL_get_verify_result(ssl) != X509_V_OK)) { c->error = BAD_CA; return TLS_CERTIFICAT; }
	return TLS_OK;
}
// Fait passer les octets dans les deux sens sans jamais bloquer sur un seul ; rend quand la passerelle ferme.
static void relay(Conn *c, SSL *ssl) {
	char up[TLS_BLOC], down[1 + TLS_BLOC];
	int nup = 0, ndown = 0;
	int ended = 0; // TLS_FIN ou TLS_ERREUR : plus rien a lire du serveur
	for (;;) {
		int moved = 0;
		short server = 0;
		if (!nup) {
			ssize_t k = recv(c->data, up, sizeof up, MSG_DONTWAIT);
			if (!k || (k < 0 && errno != EAGAIN && errno != EINTR)) return;
			if (k > 0) nup = k, moved = 1;
		}
		if (nup && ended != TLS_ERREUR) {
			ERR_clear_error();
			int k = SSL_write(ssl, up, nup);
			if (k > 0) nup = 0, moved = 1;
			else {
				int e = SSL_get_error(ssl, k);
				if (e == SSL_ERROR_WANT_READ) server |= POLLIN;
				else if (e == SSL_ERROR_WANT_WRITE) server |= POLLOUT;
				else { ended = TLS_ERREUR; down[0] = TLS_ERREUR; ndown = 1; moved = 1; }
			}
		}
		if (!ndown && !ended) {
			ERR_clear_error();
			int k = SSL_read(ssl, down + 1, TLS_BLOC);
			if (k > 0) down[0] = TLS_DONNEES, ndown = k + 1, moved = 1;
			else {
				int e = SSL_get_error(ssl, k);
				if (e == SSL_ERROR_WANT_READ) server |= POLLIN;
				else if (e == SSL_ERROR_WANT_WRITE) server |= POLLOUT;
				else { // fin normale, ou fin sans au revoir ; tout le reste est une erreur
					int clean = e == SSL_ERROR_ZERO_RETURN || (e == SSL_ERROR_SYSCALL ? !k || !errno : ERR_GET_REASON(ERR_peek_error()) == SSL_R_UNEXPECTED_EOF_WHILE_READING);
					ended = down[0] = clean ? TLS_FIN : TLS_ERREUR;
					ndown = 1; moved = 1;
				}
			}
		}
		if (ndown) {
			ssize_t k = send(c->data, down, ndown, MSG_DONTWAIT | MSG_NOSIGNAL);
			if (k == ndown) ndown = 0, moved = 1;
			else if (errno != EAGAIN && errno != EINTR) return;
		}
		if (moved) continue;
		struct pollfd p[2] = {{c->data, (nup ? 0 : POLLIN) | (ndown ? POLLOUT : 0), 0}, {server ? c->server : -1, server, 0}};
		if (poll(p, 2, -1) < 0 && errno != EINTR) return;
		if (p[0].revents & (POLLHUP | POLLERR) && nup) return; // la passerelle est partie, le reste est perdu
	}
}
// --- certificats sans connexion -------------------------------------------------------------
static bool get(int fd, void *p, size_t n) { return read(fd, p, n) == (ssize_t)n; }
static uint32_t trust_of(int e) { // erreur d'OpenSSL -> CERT_TRUST_*
	switch (e) {
	case X509_V_OK: return 0;
	case X509_V_ERR_CERT_HAS_EXPIRED: case X509_V_ERR_CERT_NOT_YET_VALID: return 1;
	case X509_V_ERR_CERT_REVOKED: return 4;
	case X509_V_ERR_CERT_SIGNATURE_FAILURE: return 8;
	case X509_V_ERR_INVALID_PURPOSE: return 0x10;
	case X509_V_ERR_UNABLE_TO_GET_ISSUER_CERT: case X509_V_ERR_UNABLE_TO_GET_ISSUER_CERT_LOCALLY: case X509_V_ERR_UNABLE_TO_VERIFY_LEAF_SIGNATURE: return 0x10000;
	case X509_V_ERR_INVALID_CA: case X509_V_ERR_PATH_LENGTH_EXCEEDED: return 0x400;
	case X509_V_ERR_PERMITTED_VIOLATION: case X509_V_ERR_EXCLUDED_VIOLATION: return 0x4000;
	}
	return 0x20;
}
static uint32_t check_chain(X509 *leaf, STACK_OF(X509) *others, const CertDemande *q, int purpose, STACK_OF(X509) **chain) {
	X509_STORE_CTX *s = X509_STORE_CTX_new();
	uint32_t r = 0x20;
	if (s && X509_STORE_CTX_init(s, SSL_CTX_get_cert_store(ctx), leaf, others)) {
		X509_VERIFY_PARAM *p = X509_STORE_CTX_get0_param(s);
		X509_VERIFY_PARAM_set_time(p, q->quand);
		X509_VERIFY_PARAM_set_auth_level(p, 2);
		if (!purpose || X509_STORE_CTX_set_purpose(s, purpose)) {
			int ok = X509_verify_cert(s), e = X509_STORE_CTX_get_error(s);
			r = ok == 1 && e == X509_V_OK ? 0 : trust_of(e);
			if (ok != 1 && !r) r = 0x20;
			sk_X509_pop_free(*chain, X509_free);
			*chain = X509_STORE_CTX_get1_chain(s);
		}
	}
	X509_STORE_CTX_free(s);
	return r;
}
static uint32_t check_usages(X509 *leaf, STACK_OF(X509) *others, const CertDemande *q, STACK_OF(X509) **chain) {
	static const int purposes[] = {X509_PURPOSE_SSL_SERVER, X509_PURPOSE_SSL_CLIENT, X509_PURPOSE_CODE_SIGN, X509_PURPOSE_SMIME_SIGN, X509_PURPOSE_TIMESTAMP_SIGN};
	uint32_t all = q->usages & CERT_TOUS, r = 0x10;
	if (!(q->usages & ~(uint32_t)CERT_TOUS)) return check_chain(leaf, others, q, 0, chain);
	if (all && q->usages & CERT_INCONNU) return 0x10;
	for (int i = 0; i < 5; i++) if (q->usages >> i & 1) {
		r = check_chain(leaf, others, q, purposes[i], chain);
		if (all ? r != 0 : r == 0) return r;
	}
	return r;
}
static int check(Conn *c, TlsReponse *a) { // rend faux : demande illisible
	CertDemande q;
	X509 *leaf = NULL;
	STACK_OF(X509) *others = sk_X509_new_null(), *chain = NULL;
	bool ok = ctx && others && !lseek(c->server, 0, SEEK_SET) && get(c->server, &q, sizeof q) && q.n && q.n <= CERT_MAX;
	for (uint32_t i = 0; ok && i < q.n; i++) {
		uint32_t n;
		unsigned char *d = NULL;
		ok = get(c->server, &n, 4) && n && n <= 1 << 20 && (d = malloc(n)) && get(c->server, d, n);
		const unsigned char *p = d;
		X509 *x = ok ? d2i_X509(NULL, &p, n) : NULL;
		free(d);
		if (!i) { leaf = x; ok = ok && x; }
		else if (x && !sk_X509_push(others, x)) X509_free(x); // un intermediaire illisible ne compte pas
	}
	if (ok && *c->q.hote) {
		unsigned char ip[16];
		const char *h = c->q.hote;
		int is_ip = inet_pton(AF_INET, h, ip) == 1 || inet_pton(AF_INET6, h, ip) == 1;
		a->certificat = (is_ip ? X509_check_ip_asc(leaf, h, 0) : X509_check_host(leaf, h, strlen(h), 0, NULL)) == 1 ? 0 : BAD_CN;
	} else if (ok) {
		a->certificat = check_usages(leaf, others, &q, &chain);
		uint32_t n = chain ? sk_X509_num(chain) : 0;
		if (n > CERT_MAX) n = CERT_MAX;
		ok = !ftruncate(c->server, 0) && !lseek(c->server, 0, SEEK_SET) && write(c->server, &n, 4) == 4;
		for (uint32_t i = 0; ok && i < n; i++) {
			unsigned char *d = NULL;
			int l = i2d_X509(sk_X509_value(chain, i), &d);
			ok = l > 0 && write(c->server, &l, 4) == 4 && write(c->server, d, l) == l;
			OPENSSL_free(d);
		}
	}
	a->etat = a->certificat ? TLS_CERTIFICAT : TLS_OK;
	X509_free(leaf);
	sk_X509_pop_free(others, X509_free);
	sk_X509_pop_free(chain, X509_free);
	ERR_clear_error();
	return ok;
}
static void *serve(void *arg) {
	Conn *c = arg;
	if (c->q.ignore == CERT_VERIFIER) {
		TlsReponse a = {TLS_CANAL, 0};
		if (!check(c, &a)) a = (TlsReponse){TLS_CANAL, 0};
		send(c->data, &a, sizeof a, MSG_NOSIGNAL);
		close(c->server);
		close(c->data);
		free(c);
		return NULL;
	}
	fcntl(c->server, F_SETFL, O_NONBLOCK);
	SSL *ssl = ctx ? SSL_new(ctx) : NULL;
	TlsReponse a = {ssl ? handshake(c, ssl) : TLS_CANAL, c->error};
	if (send(c->data, &a, sizeof a, MSG_NOSIGNAL) == sizeof a && a.etat == TLS_OK) relay(c, ssl);
	SSL_free(ssl);
	close(c->server);
	close(c->data);
	free(c);
	return NULL;
}
int main(void) {
	// rien d'herite hors du controle : sinon un tube du programme resterait ouvert tant que ce processus vit
	syscall(SYS_close_range, 4u, ~0u, 0u);
	int null = open("/dev/null", O_RDWR);
	if (null >= 0) { for (int i = 0; i < 3; i++) dup2(null, i); if (null > 3) close(null); }
	ctx = SSL_CTX_new(TLS_client_method());
	if (ctx) {
		SSL_CTX_set_min_proto_version(ctx, TLS1_2_VERSION);
		SSL_CTX_set_verify(ctx, SSL_VERIFY_PEER, verify_callback);
		SSL_CTX_load_verify_locations(ctx, "/etc/ssl/certs/ca-certificates.crt", NULL);
		const char *extra = getenv("PASSERELLE_CA");
		if (extra) SSL_CTX_load_verify_locations(ctx, extra, NULL);
	}
	for (;;) {
		Conn *c = calloc(1, sizeof *c);
		if (!c) return 1;
		int fds[2];
		union { char b[CMSG_SPACE(sizeof fds)]; struct cmsghdr align; } u;
		struct iovec v = {&c->q, sizeof c->q};
		struct msghdr m = {.msg_iov = &v, .msg_iovlen = 1, .msg_control = u.b, .msg_controllen = sizeof u.b};
		ssize_t n = recvmsg(3, &m, MSG_CMSG_CLOEXEC);
		if (n < 0 && errno == EINTR) { free(c); continue; }
		struct cmsghdr *h = n > 0 ? CMSG_FIRSTHDR(&m) : NULL;
		if (n != sizeof c->q || !h || h->cmsg_type != SCM_RIGHTS || h->cmsg_len != CMSG_LEN(sizeof fds)) return 0; // la passerelle a fini
		memcpy(fds, CMSG_DATA(h), sizeof fds);
		c->server = fds[0];
		c->data = fds[1];
		c->q.hote[sizeof c->q.hote - 1] = 0;
		pthread_t t;
		if (pthread_create(&t, NULL, serve, c)) { close(c->server); close(c->data); free(c); }
		else pthread_detach(t);
	}
}
