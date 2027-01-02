// ws2_32 et mswsock : les sockets Windows sont des sockets Linux ; les constantes, les erreurs et les annonces changent.
// Les evenements (WSAAsyncSelect, WSAEventSelect) et les operations superposees passent par le fil unique d'aio.c.
#include "aio.h"
#include "garde.h"
#include <errno.h>
#include <arpa/inet.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <fcntl.h>
#include <poll.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <netpacket/packet.h>

typedef uintptr_t Sock;
static int wsa_of(int e) {
	static const struct { int e, w; } t[] = {{EAGAIN, 10035}, {EINPROGRESS, 10035}, {EALREADY, 10037}, {ENOTSOCK, 10038}, {EDESTADDRREQ, 10039}, {EMSGSIZE, 10040}, {EPROTOTYPE, 10041}, {ENOPROTOOPT, 10042}, {EPROTONOSUPPORT, 10043}, {EOPNOTSUPP, 10045}, {EAFNOSUPPORT, 10047}, {EADDRINUSE, 10048}, {EADDRNOTAVAIL, 10049}, {ENETDOWN, 10050}, {ENETUNREACH, 10051}, {ECONNABORTED, 10053}, {ECONNRESET, 10054}, {ENOBUFS, 10055}, {EISCONN, 10056}, {ENOTCONN, 10057}, {ETIMEDOUT, 10060}, {ECONNREFUSED, 10061}, {EHOSTUNREACH, 10065}, {EBADF, 10038}, {EINTR, 10004}, {EACCES, 10013}, {EFAULT, 10014}, {EINVAL, 10022}, {EMFILE, 10024}, {EPIPE, 10054}, {ECANCELED, 995}};
	for (size_t i = 0; i < sizeof t / sizeof *t; i++) if (t[i].e == e) return t[i].w;
	return 10022;
}
static int fail(void) { SETERR(wsa_of(errno)); return -1; }
static int ck(long r) { return r < 0 ? fail() : (int)r; }
static int fdof(Sock s) { int fd = handle_to_fd((HANDLE)s); if (fd < 0) SETERR(10038); return fd; }
static Sock wrap(int fd) { if (fd < 0) { fail(); return ~(Sock)0; } return (Sock)handle_fd(fd, 0xc0000000); }
typedef struct { uint16_t family; uint8_t rest[26]; } WAddr;
static int fam_in(int f) { return f == 23 ? AF_INET6 : f; }
static int fam_out(int f) { return f == AF_INET6 ? 23 : f; }
static socklen_t addr_in(const void *a, int n, struct sockaddr_storage *s) {
	memset(s, 0, sizeof *s);
	if (n > (int)sizeof *s) n = sizeof *s;
	if (a) memcpy(s, a, n);
	s->ss_family = fam_in(s->ss_family);
	return n;
}
static void addr_out(const struct sockaddr_storage *s, socklen_t l, void *a, int *n) {
	if (!a || !n) return;
	struct sockaddr_storage t = *s;
	t.ss_family = fam_out(t.ss_family);
	int k = (int)l < *n ? (int)l : *n;
	memcpy(a, &t, k);
	*n = l;
}
W(int, WSAStartup, uint16_t ver, uint8_t *d) { memset(d, 0, sizeof(void *) == 8 ? 408 : 400); *(uint16_t *)d = ver; *(uint16_t *)(d + 2) = 0x202; return 0; }
W(int, WSACleanup, void) { return 0; }
W(int, WSAGetLastError, void) { return teb()->last_error; }
W(void, WSASetLastError, int e) { SETERR(e); }
W(Sock, socket, int af, int type, int proto) {
	int fd = socket(fam_in(af), type | SOCK_CLOEXEC, proto), one = 1;
	if (fd >= 0 && af == 23) setsockopt(fd, IPPROTO_IPV6, IPV6_V6ONLY, &one, sizeof one); // defaut de Windows
	return wrap(fd);
}
W(Sock, WSASocketW, int af, int type, int proto, void *info, unsigned g, DWORD flags) { return w_socket(af, type, proto); }
ALIAS(WSASocketA, w_WSASocketW)
// --- WSAAsyncSelect et WSAEventSelect : memes evenements, annonces par message ou par evenement ------------------
// FD_READ 1, FD_WRITE 2, FD_ACCEPT 8, FD_CONNECT 16, FD_CLOSE 32. Un evenement annonce n'est rearme que par l'appel
// correspondant (recv, send, accept), comme sous Windows.
typedef struct Sel { Item it; Sock s; uintptr_t hwnd; unsigned msg; HANDLE ev; long mask, armed, got; int err[10]; bool connecting; struct Sel *next; } Sel;
static Sel *sels;
void post_message(uintptr_t hwnd, unsigned msg, uintptr_t wp, intptr_t lp); // fenetre.c
BOOL WINAPI w_SetEvent(HANDLE h);
BOOL WINAPI w_ResetEvent(HANDLE h);
static Sel *sel_of(Sock s) { Sel *x = sels; while (x && x->s != s) x = x->next; return x; }
static int so_int(int fd, int name) { int v = 0; socklen_t l = 4; if (getsockopt(fd, SOL_SOCKET, name, &v, &l)) v = 0; return v; }
static short sel_want(Item *it) {
	Sel *x = (Sel *)it;
	if (!x->armed || handle_to_fd((HANDLE)x->s) != it->fd) return 0;
	struct sockaddr_storage a;
	socklen_t l = sizeof a;
	// un socket TCP ni connecte ni en ecoute se dit « raccroche » : on ne le regarde pas encore
	if (so_int(it->fd, SO_TYPE) == SOCK_STREAM && !x->connecting && !so_int(it->fd, SO_ACCEPTCONN) && getpeername(it->fd, (void *)&a, &l)) return 0;
	return (x->armed & (1 | 8) ? POLLIN : 0) | (x->armed & (2 | 16) ? POLLOUT : 0) | (x->armed & 32 ? POLLRDHUP : 0);
}
static void emit(Sel *x, int bit, int code) {
	x->armed &= ~bit;
	if (x->ev) {
		x->got |= bit;
		x->err[__builtin_ctz(bit)] = code;
		w_SetEvent(x->ev);
	} else post_message(x->hwnd, x->msg, x->s, bit | (uint32_t)code << 16);
}
static void sel_ready(Item *it, short re) {
	Sel *x = (Sel *)it;
	int fd = it->fd, err = so_int(fd, SO_ERROR), code = err ? wsa_of(err) : 0;
	bool listening = so_int(fd, SO_ACCEPTCONN), stream = so_int(fd, SO_TYPE) == SOCK_STREAM, any = false;
	if (x->connecting && re & (POLLOUT | POLLERR | POLLHUP)) {
		x->connecting = false;
		if (x->armed & 16) { emit(x, 16, code); any = true; }
		if (err) { x->armed = 0; return; }
	}
	if (listening) { if (re & POLLIN && x->armed & 8) emit(x, 8, 0), any = true; }
	else if (re & POLLIN && x->armed & 1) {
		char c;
		if (recv(fd, &c, 1, MSG_PEEK | MSG_DONTWAIT) >= (stream ? 1 : 0)) emit(x, 1, 0), any = true;
	}
	if (stream && !listening && x->armed & 32 && re & (POLLRDHUP | POLLHUP | POLLERR)) emit(x, 32, err == ECONNRESET ? 10053 : code), any = true;
	if (x->armed & 2 && re & POLLOUT && !(re & (POLLERR | POLLHUP))) emit(x, 2, 0), any = true;
	if (!any) { // rien a dire : ne pas tourner sur le meme etat
		if (re & POLLIN) x->armed &= ~(1 | 8);
		if (re & POLLOUT) x->armed &= ~(2 | 16);
		if (re & (POLLERR | POLLHUP | POLLNVAL)) x->armed = 0;
		if (re & POLLRDHUP) x->armed &= ~32;
	}
}
static void rearm(Sock s, long bits) {
	aio_lock();
	Sel *x = sel_of(s);
	if (x && (x->armed | (bits & x->mask)) != x->armed) { x->armed |= bits & x->mask; aio_poke(); }
	aio_unlock();
}
static void forget(Sock s) {
	aio_lock();
	for (Sel **p = &sels; *p; p = &(*p)->next) if ((*p)->s == s) {
		Sel *x = *p;
		*p = x->next;
		aio_del(&x->it);
		free(x);
		break;
	}
	aio_unlock();
}
static int select_events(Sock s, uintptr_t hwnd, unsigned msg, HANDLE ev, long mask) {
	int fd = fdof(s);
	if (fd < 0) return -1;
	forget(s);
	if (!mask) return 0;
	fcntl(fd, F_SETFL, fcntl(fd, F_GETFL) | O_NONBLOCK);
	Sel *x = calloc(1, sizeof *x);
	x->it.fd = fd; x->it.want = sel_want; x->it.ready = sel_ready;
	x->s = s; x->hwnd = hwnd; x->msg = msg; x->ev = ev; x->mask = x->armed = mask;
	struct sockaddr_storage a;
	socklen_t l = sizeof a;
	if (!getpeername(fd, (void *)&a, &l)) x->armed &= ~16; // deja connecte : pas de FD_CONNECT
	aio_lock();
	x->next = sels; sels = x;
	aio_add(&x->it);
	aio_unlock();
	return 0;
}
W(int, WSAAsyncSelect, Sock s, uintptr_t hwnd, unsigned msg, long mask) { return select_events(s, hwnd, msg, NULL, mask); }
W(int, WSAEventSelect, Sock s, HANDLE ev, long mask) { return select_events(s, 0, 0, ev, mask); }
W(int, WSAEnumNetworkEvents, Sock s, HANDLE ev, int32_t *out) {
	if (fdof(s) < 0) return -1;
	memset(out, 0, 44);
	aio_lock();
	Sel *x = sel_of(s);
	if (x) {
		out[0] = x->got;
		for (int i = 0; i < 10; i++) if (x->got & 1 << i) out[1 + i] = x->err[i];
		x->got = 0;
	}
	aio_unlock();
	if (ev) w_ResetEvent(ev);
	return 0;
}
W(int, closesocket, Sock s) { forget(s); if (!obj_close((HANDLE)s)) { SETERR(10038); return -1; } return 0; }
// Windows laisse reouvrir un port dont les anciennes connexions trainent (TIME_WAIT) : SO_REUSEADDR ici.
W(int, bind, Sock s, const void *a, int n) {
	struct sockaddr_storage x;
	socklen_t l = addr_in(a, n, &x);
	int fd = fdof(s), one = 1;
	if (fd >= 0 && so_int(fd, SO_TYPE) == SOCK_STREAM) setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
	return ck(bind(fd, (void *)&x, l));
}
static int do_connect(Sock s, const void *a, int n) {
	if (!a || n < (a && ((const WAddr *)a)->family == 23 ? 28 : 16)) { SETERR(10014); return -1; }
	struct sockaddr_storage x;
	socklen_t l = addr_in(a, n, &x);
	int fd = fdof(s);
	if (fd < 0) return -1;
	aio_lock();
	Sel *sel = sel_of(s); // un socket surveille n'est pas bloquant : on peut garder le verrou, pour n'annoncer qu'une fois
	if (!sel) aio_unlock();
	else sel->connecting = true, sel->armed |= sel->mask & (16 | 2);
	int r = connect(fd, (void *)&x, l), e = errno;
	if (sel) aio_unlock();
	aio_poke(); // sondages AFD poses avant connect
	errno = e;
	return ck(r);
}
W(int, connect, Sock s, const void *a, int n) { return do_connect(s, a, n); }
W(int, WSAConnect, Sock s, const void *a, int n, void *c, void *d, void *e, void *f) { return do_connect(s, a, n); }
W(int, listen, Sock s, int b) { return ck(listen(fdof(s), b)); }
// Une operation bloquante qui echoue par delai (SO_RCVTIMEO) rend WSAETIMEDOUT, pas WSAEWOULDBLOCK.
static int io_result(int fd, long r) {
	if (r < 0 && errno == EAGAIN && !(fcntl(fd, F_GETFL) & O_NONBLOCK)) errno = ETIMEDOUT;
	return ck(r);
}
static int msg_flags(int f) { return (f & 7) | (f & 8 ? MSG_WAITALL : 0); }
W(Sock, accept, Sock s, void *a, int *n) {
	struct sockaddr_storage x;
	socklen_t l = sizeof x;
	int fd = accept4(fdof(s), (void *)&x, &l, SOCK_CLOEXEC), e = errno;
	rearm(s, 8);
	if (fd >= 0) addr_out(&x, l, a, n);
	errno = e;
	Sock c = wrap(fd);
	if (fd >= 0) { // le nouveau socket herite de l'association de celui qui ecoute
		aio_lock();
		Sel *p = sel_of(s);
		Sel copy = p ? *p : (Sel){0};
		aio_unlock();
		if (p) select_events(c, copy.hwnd, copy.msg, copy.ev, copy.mask);
	}
	return c;
}
W(int, send, Sock s, const void *b, int n, int f) {
	int fd = fdof(s);
	long r = send(fd, b, n, msg_flags(f) | MSG_NOSIGNAL);
	if (r < 0 && errno == EAGAIN) { rearm(s, 2); errno = EAGAIN; }
	return io_result(fd, r);
}
W(int, recv, Sock s, void *b, int n, int f) {
	int fd = fdof(s);
	long r = recv(fd, b, n, msg_flags(f));
	int e = errno;
	rearm(s, 1);
	errno = e;
	return io_result(fd, r);
}
W(int, sendto, Sock s, const void *b, int n, int f, const void *a, int an) { struct sockaddr_storage x; socklen_t l = addr_in(a, an, &x); int fd = fdof(s); return io_result(fd, sendto(fd, b, n, msg_flags(f) | MSG_NOSIGNAL, a ? (void *)&x : NULL, a ? l : 0)); }
W(int, recvfrom, Sock s, void *b, int n, int f, void *a, int *an) {
	struct sockaddr_storage x;
	socklen_t l = sizeof x;
	int fd = fdof(s);
	long r = recvfrom(fd, b, n, msg_flags(f) | MSG_TRUNC, (void *)&x, &l);
	int e = errno;
	rearm(s, 1);
	if (r >= 0) addr_out(&x, l, a, an);
	errno = e;
	if (r > n && so_int(fd, SO_TYPE) == SOCK_DGRAM) { SETERR(10040); return -1; } // datagramme tronque
	return io_result(fd, r > n ? n : r);
}

// --- operations superposees : WSARecv, WSASend, AcceptEx, ConnectEx -------------------------------------------
typedef struct { uint32_t len; char *buf; } WBuf;
static int wsa_win(int w) { // code d'un echec d'operation superposee, vu par Winsock
	static const int t[][2] = {{64, 10054}, {1225, 10061}, {1236, 10053}, {121, 10060}, {1231, 10051}, {1232, 10065}, {234, 10040}, {233, 10057}, {109, 10054}};
	for (size_t i = 0; i < sizeof t / sizeof *t; i++) if (t[i][0] == w) return t[i][1];
	return w;
}
static int recv_step(Op *op) {
	struct sockaddr_storage x;
	struct msghdr m = {.msg_iov = op->iov, .msg_iovlen = op->niov, .msg_name = op->out ? &x : NULL, .msg_namelen = op->out ? sizeof x : 0};
	ssize_t r = recvmsg(op->it.fd, &m, op->flags | MSG_DONTWAIT);
	if (r < 0) { if (errno == EAGAIN) return 0; op->status = nt_of_errno(errno); return 1; }
	op->bytes = r; op->status = m.msg_flags & MSG_TRUNC ? 0x80000005 : 0;
	if (op->out) addr_out(&x, m.msg_namelen, op->out, op->outlen);
	if (op->outflags) *op->outflags = 0;
	return 1;
}
static void after_recv(Op *op) { rearm((Sock)op->h, 1); }
static int send_step(Op *op) { // ne finit que tout envoye, comme sous Windows
	size_t total = 0, at = op->bytes;
	for (int i = 0; i < op->niov; i++) total += op->iov[i].iov_len;
	for (;;) {
		struct iovec v[16];
		int n = 0;
		size_t skip = at;
		for (int i = 0; i < op->niov; i++) {
			if (skip >= op->iov[i].iov_len) { skip -= op->iov[i].iov_len; continue; }
			v[n++] = (struct iovec){(char *)op->iov[i].iov_base + skip, op->iov[i].iov_len - skip};
			skip = 0;
		}
		struct msghdr m = {.msg_iov = v, .msg_iovlen = n, .msg_name = op->out, .msg_namelen = op->addr_room};
		ssize_t r = sendmsg(op->it.fd, &m, MSG_NOSIGNAL | MSG_DONTWAIT);
		if (r < 0) { if (errno == EAGAIN) return 0; op->status = nt_of_errno(errno); return 1; }
		op->bytes = at += r;
		if (at >= total || so_int(op->it.fd, SO_TYPE) != SOCK_STREAM) { op->status = 0; return 1; }
	}
}
static void set_bufs(Op *op, const WBuf *b, DWORD n) {
	op->niov = n > 16 ? 16 : n;
	for (int i = 0; i < op->niov; i++) op->iov[i] = (struct iovec){b[i].buf, b[i].len};
}
static int start(Op *op, DWORD *got) {
	uint32_t n = 0;
	int r = aio_start(op, &n);
	if (got && r > 0) *got = n;
	if (r > 0) return 0;
	SETERR(wsa_win(teb()->last_error));
	return -1;
}
BOOL net_rw(HANDLE h, int fd, void *b, DWORD n, DWORD *done, void *ov, bool wr) {
	Op *op = aio_op(h, fd, ov, wr ? POLLOUT : POLLIN, wr ? send_step : recv_step);
	op->iov[0] = (struct iovec){b, n}; op->niov = 1;
	if (!wr) op->done = after_recv;
	uint32_t got = 0;
	int r = aio_start(op, &got);
	if (done) *done = r > 0 ? got : 0;
	return r > 0;
}
static int transfer(Sock s, const WBuf *b, DWORD n, DWORD *done, int flags, DWORD *outflags, void *a, int *an, int alen, void *ov, void *fn, bool wr) {
	int fd = fdof(s);
	if (fd < 0) return -1;
	if (ov) {
		Op *op = aio_op((HANDLE)s, fd, ov, wr ? POLLOUT : POLLIN, wr ? send_step : recv_step);
		set_bufs(op, b, n);
		if (fn) { op->apc = fn; op->tid = teb()->tid; op->apc_err = wsa_win; }
		op->flags = msg_flags(flags) & ~MSG_WAITALL;
		if (wr && a) { struct sockaddr_storage *x = malloc(sizeof *x); op->addr_room = addr_in(a, alen, x); op->out = x; }
		if (!wr) { op->out = a; op->outlen = an; op->outflags = outflags; op->done = after_recv; }
		return start(op, done);
	}
	struct iovec v[16];
	int k = n > 16 ? 16 : n;
	for (int i = 0; i < k; i++) v[i] = (struct iovec){b[i].buf, b[i].len};
	struct sockaddr_storage x;
	struct msghdr m = {.msg_iov = v, .msg_iovlen = k};
	if (a) { m.msg_name = &x; m.msg_namelen = wr ? addr_in(a, alen, &x) : sizeof x; }
	ssize_t r = wr ? sendmsg(fd, &m, msg_flags(flags) | MSG_NOSIGNAL) : recvmsg(fd, &m, msg_flags(flags));
	int e = errno;
	rearm(s, wr ? (r < 0 && e == EAGAIN ? 2 : 0) : 1);
	errno = e;
	if (r < 0) { io_result(fd, r); return -1; }
	if (done) *done = r;
	if (!wr && outflags) *outflags = 0;
	if (!wr && a) addr_out(&x, m.msg_namelen, a, an);
	if (m.msg_flags & MSG_TRUNC && !wr) { SETERR(10040); return -1; }
	return 0;
}
W(int, WSARecv, Sock s, WBuf *b, DWORD n, DWORD *got, DWORD *flags, void *ov, void *fn) { return transfer(s, b, n, got, flags ? *flags : 0, flags, NULL, NULL, 0, ov, fn, false); }
W(int, WSASend, Sock s, WBuf *b, DWORD n, DWORD *sent, DWORD flags, void *ov, void *fn) { return transfer(s, b, n, sent, flags, NULL, NULL, NULL, 0, ov, fn, true); }
W(int, WSARecvFrom, Sock s, WBuf *b, DWORD n, DWORD *got, DWORD *flags, void *a, int *an, void *ov, void *fn) { return transfer(s, b, n, got, flags ? *flags : 0, flags, a, an, 0, ov, fn, false); }
W(int, WSASendTo, Sock s, WBuf *b, DWORD n, DWORD *sent, DWORD flags, const void *a, int alen, void *ov, void *fn) { return transfer(s, b, n, sent, flags, NULL, (void *)a, NULL, alen, ov, fn, true); }
BOOL WINAPI w_GetOverlappedResult(HANDLE h, void *ov, DWORD *n, BOOL wait);
W(BOOL, WSAGetOverlappedResult, Sock s, void *ov, DWORD *n, BOOL wait, DWORD *flags) {
	if (flags) *flags = 0;
	BOOL ok = w_GetOverlappedResult((HANDLE)s, ov, n, wait);
	if (!ok) SETERR(wsa_win(teb()->last_error));
	return ok;
}
// Adresses rendues par AcceptEx : longueur puis sockaddr, dans la place reservee par le programme (adresse + 16).
static void put_addr(char *at, uint32_t room, const struct sockaddr_storage *x, socklen_t l) {
	int n = room >= 4 ? room - 4 : 0;
	if (n < 4) return;
	char t[sizeof *x];
	addr_out(x, l, t, &n);
	int32_t k = n > (int)room - 4 ? (int)room - 4 : n;
	memcpy(at, &k, 4);
	memcpy(at + 4, t, k);
}
static int accept_step(Op *op) {
	if (!op->stage) {
		struct sockaddr_storage x;
		socklen_t l = sizeof x;
		int c = accept4(op->it.fd, (void *)&x, &l, SOCK_CLOEXEC), to = handle_to_fd(op->other);
		if (c < 0) { if (errno == EAGAIN) return 0; op->status = nt_of_errno(errno); return 1; }
		if (to < 0) { close(c); op->status = 0xc0000008; return 1; }
		struct sockaddr_storage me;
		socklen_t ml = sizeof me;
		getsockname(c, (void *)&me, &ml);
		uint32_t local = op->addr_room & 0xffff, remote = op->addr_room >> 16;
		put_addr((char *)op->out + op->want_bytes, local, &me, ml);
		put_addr((char *)op->out + op->want_bytes + local, remote, &x, l);
		dup3(c, to, O_CLOEXEC);
		close(c);
		op->status = 0;
		if (!op->want_bytes) return 1;
		op->stage = 1; op->it.fd = to; // puis les premieres donnees
	}
	ssize_t r = recv(op->it.fd, op->out, op->want_bytes, MSG_DONTWAIT);
	if (r < 0) { if (errno == EAGAIN) return 0; op->status = nt_of_errno(errno); return 1; }
	op->bytes = r;
	return 1;
}
static WINAPI BOOL accept_ex(Sock ls, Sock as, void *out, DWORD data, DWORD local, DWORD remote, DWORD *got, void *ov) {
	int fd = fdof(ls);
	if (fd < 0 || fdof(as) < 0) return 0;
	if (!ov || !out) { SETERR(10022); return 0; }
	fcntl(fd, F_SETFL, fcntl(fd, F_GETFL) | O_NONBLOCK);
	Op *op = aio_op((HANDLE)ls, fd, ov, POLLIN, accept_step);
	op->other = (HANDLE)as; op->out = out; op->want_bytes = data; op->addr_room = local | remote << 16;
	return !start(op, got);
}
static int connect_step(Op *op) {
	if (!op->stage) {
		struct pollfd p = {op->it.fd, POLLOUT, 0};
		if (poll(&p, 1, 0) <= 0) return 0;
		int e = so_int(op->it.fd, SO_ERROR);
		if (e) { op->status = nt_of_errno(e); return 1; }
		op->stage = 1;
		op->status = 0;
		if (!op->niov) return 1;
	}
	return send_step(op);
}
// Envoi d'un fichier, avec un debut et une fin en memoire (iov 0 et 1). addr_room : descripteur du fichier, a nous.
static int file_step(Op *op) {
	const struct { uintptr_t status, high; uint32_t off, offh; } *v = op->ov;
	char buf[65536];
	size_t h = op->iov[0].iov_len, f = op->want_bytes, t = op->iov[1].iov_len;
	while (op->bytes < h + f + t) {
		size_t at = op->bytes;
		const char *p = buf;
		ssize_t n;
		if (at < h) { p = (char *)op->iov[0].iov_base + at; n = h - at; }
		else if (at >= h + f) { p = (char *)op->iov[1].iov_base + (at - h - f); n = h + f + t - at; }
		else {
			size_t left = h + f - at;
			n = pread(op->addr_room, buf, left < sizeof buf ? left : sizeof buf, (off_t)(v->off | (uint64_t)v->offh << 32) + (at - h));
			if (n <= 0) { op->status = n ? nt_of_errno(errno) : 0xc0000011; return 1; } // fichier raccourci entre-temps
		}
		ssize_t r = send(op->it.fd, p, n, MSG_NOSIGNAL | MSG_DONTWAIT);
		if (r < 0) { if (errno == EAGAIN) return 0; if (errno == EINTR) continue; op->status = nt_of_errno(errno); return 1; }
		op->bytes += r;
	}
	if (op->flags & 1) shutdown(op->it.fd, SHUT_WR); // TF_DISCONNECT
	return 1;
}
static void file_done(Op *op) { close(op->addr_room); }
W(BOOL, TransmitFile, Sock s, HANDLE file, DWORD n, DWORD each, void *ov, const void *bufs, DWORD flags) {
	const struct { void *head; uint32_t nhead; void *tail; uint32_t ntail; } *b = bufs;
	struct { uintptr_t status, high; uint32_t off, offh; HANDLE event; } now = {0};
	int fd = fdof(s), f = file ? handle_to_fd(file) : -1;
	struct stat st = {0};
	if (fd < 0) return 0;
	if (file && (f < 0 || fstat(f, &st))) { SETERR(6); return 0; }
	if (file && !S_ISREG(st.st_mode)) { SETERR(87); return 0; }
	off_t from = ov ? (off_t)(((uint32_t *)((uintptr_t *)ov + 2))[0] | (uint64_t)((uint32_t *)((uintptr_t *)ov + 2))[1] << 32) : file ? lseek(f, 0, SEEK_CUR) : 0;
	off_t left = st.st_size > from ? st.st_size - from : 0;
	if (n && n < left) left = n;
	if (left > 0x7ffffffe) left = 0x7ffffffe;
	Op one = {0}, *op = ov ? aio_op((HANDLE)s, fd, ov, POLLOUT, file_step) : &one;
	if (b) { op->iov[0] = (struct iovec){b->head, b->head ? b->nhead : 0}; op->iov[1] = (struct iovec){b->tail, b->tail ? b->ntail : 0}; }
	op->want_bytes = left; op->flags = flags;
	op->addr_room = file ? fcntl(f, F_DUPFD_CLOEXEC, 3) : open("/dev/null", O_RDONLY | O_CLOEXEC);
	if (ov) { op->done = file_done; return !start(op, NULL); }
	now.off = from; now.offh = (uint64_t)from >> 32;
	op->ov = &now; op->it.fd = fd;
	while (!file_step(op)) { struct pollfd p = {fd, POLLOUT, 0}; poll(&p, 1, -1); }
	file_done(op);
	if (file) lseek(f, from + left, SEEK_SET);
	if (op->status) { SETERR(wsa_win(win_of_nt(op->status))); return 0; }
	return 1;
}
static WINAPI BOOL connect_ex(Sock s, const void *a, int n, const void *data, DWORD len, DWORD *sent, void *ov) {
	int fd = fdof(s);
	if (fd < 0) return 0;
	if (!ov) { SETERR(10022); return 0; }
	struct sockaddr_storage x;
	socklen_t l = addr_in(a, n, &x);
	fcntl(fd, F_SETFL, fcntl(fd, F_GETFL) | O_NONBLOCK);
	if (connect(fd, (void *)&x, l) && errno != EINPROGRESS) return !fail() - 1;
	Op *op = aio_op((HANDLE)s, fd, ov, POLLOUT, connect_step);
	if (data && len) { op->iov[0] = (struct iovec){(void *)data, len}; op->niov = 1; }
	return !start(op, sent);
}
static int now_step(Op *op) { op->status = 0; return 1; }
static WINAPI BOOL disconnect_ex(Sock s, void *ov, DWORD flags, DWORD reserved) {
	int fd = fdof(s);
	if (fd < 0) return 0;
	forget(s);
	shutdown(fd, SHUT_RDWR);
	if (flags & 2) { // TF_REUSE_SOCKET : un socket neuf sous la meme poignee
		int fam = so_int(fd, SO_DOMAIN), n = socket(fam, SOCK_STREAM | SOCK_CLOEXEC, 0);
		if (n >= 0) { dup3(n, fd, O_CLOEXEC); close(n); }
	}
	return !ov || !start(aio_op((HANDLE)s, fd, ov, POLLOUT, now_step), NULL);
}
static WINAPI void accept_addrs(char *buf, DWORD data, DWORD local, DWORD remote, char **la, int *ll, char **ra, int *rl) {
	*la = buf + data + 4; memcpy(ll, buf + data, 4);
	*ra = buf + data + local + 4; memcpy(rl, buf + data + local, 4);
}
EXPORT("AcceptEx", accept_ex)
EXPORT("GetAcceptExSockaddrs", accept_addrs)
W(int, shutdown, Sock s, int how) { return ck(shutdown(fdof(s), how)); }
W(int, getsockname, Sock s, void *a, int *n) { struct sockaddr_storage x; socklen_t l = sizeof x; if (getsockname(fdof(s), (void *)&x, &l)) return fail(); addr_out(&x, l, a, n); return 0; }
W(int, getpeername, Sock s, void *a, int *n) { struct sockaddr_storage x; socklen_t l = sizeof x; if (getpeername(fdof(s), (void *)&x, &l)) return fail(); addr_out(&x, l, a, n); return 0; }
static bool opt(int *level, int *name) {
	static const int sol[][2] = {{2, SO_ACCEPTCONN}, {4, SO_REUSEADDR}, {8, SO_KEEPALIVE}, {0x20, SO_BROADCAST}, {0x80, SO_LINGER}, {0x1001, SO_SNDBUF}, {0x1002, SO_RCVBUF}, {0x1005, SO_SNDTIMEO}, {0x1006, SO_RCVTIMEO}, {0x1007, SO_ERROR}, {0x1008, SO_TYPE}};
	static const int ip[][2] = {{1, IP_OPTIONS}, {2, IP_HDRINCL}, {3, IP_TOS}, {4, IP_TTL}, {9, IP_MULTICAST_IF}, {10, IP_MULTICAST_TTL}, {11, IP_MULTICAST_LOOP}, {12, IP_ADD_MEMBERSHIP}, {13, IP_DROP_MEMBERSHIP}};
	static const int ip6[][2] = {{4, IPV6_UNICAST_HOPS}, {9, IPV6_MULTICAST_IF}, {10, IPV6_MULTICAST_HOPS}, {11, IPV6_MULTICAST_LOOP}, {12, IPV6_ADD_MEMBERSHIP}, {13, IPV6_DROP_MEMBERSHIP}, {27, IPV6_V6ONLY}};
	const int (*t)[2];
	size_t n;
	if (*level == 0xffff) t = sol, n = sizeof sol / sizeof *sol, *level = SOL_SOCKET;
	else if (*level == 0) t = ip, n = sizeof ip / sizeof *ip;
	else if (*level == 41) t = ip6, n = sizeof ip6 / sizeof *ip6;
	else return *level == 6 && *name == 1; // TCP_NODELAY
	for (size_t i = 0; i < n; i++) if (t[i][0] == *name) { *name = t[i][1]; return true; }
	return false;
}
W(int, setsockopt, Sock s, int level, int name, const void *v, int n) {
	int fd = fdof(s);
	if (fd < 0) return -1;
	if (!opt(&level, &name)) return 0; // option propre a Windows : ignoree
	if (level == SOL_SOCKET && (name == SO_SNDTIMEO || name == SO_RCVTIMEO) && n >= 4) {
		uint32_t ms = *(const uint32_t *)v;
		struct timeval t = {ms / 1000, ms % 1000 * 1000};
		return ck(setsockopt(fd, level, name, &t, sizeof t));
	}
	if (level == SOL_SOCKET && name == SO_LINGER) { struct linger l = {((const uint16_t *)v)[0], ((const uint16_t *)v)[1]}; return ck(setsockopt(fd, level, name, &l, sizeof l)); }
	int x = n >= 4 ? *(const int *)v : *(const char *)v;
	setsockopt(fd, level, name, &x, sizeof x);
	return 0;
}
W(int, getsockopt, Sock s, int level, int name, void *v, int *n) {
	int fd = fdof(s), x = 0;
	socklen_t l = 4;
	if (fd < 0 || !opt(&level, &name)) { SETERR(10042); return -1; }
	if (getsockopt(fd, level, name, &x, &l)) return fail();
	if (level == SOL_SOCKET && name == SO_ERROR && x) x = wsa_of(x);
	if (*n > 4) *n = 4;
	memcpy(v, &x, *n);
	return 0;
}
W(int, ioctlsocket, Sock s, long cmd, DWORD *arg) {
	int fd = fdof(s);
	if ((uint32_t)cmd == 0x8004667e) return ck(fcntl(fd, F_SETFL, *arg ? fcntl(fd, F_GETFL) | O_NONBLOCK : fcntl(fd, F_GETFL) & ~O_NONBLOCK));
	if ((uint32_t)cmd == 0x4004667f) { int c = 0; if (ioctl(fd, FIONREAD, &c)) return fail(); *arg = c; return 0; }
	SETERR(10022);
	return -1;
}
W(int, WSAIoctl, Sock s, DWORD code, void *in, DWORD ni, void *out, DWORD no, DWORD *ret, void *ov, void *fn) {
	int fd = fdof(s);
	if (fd < 0) return -1;
	DWORD n = 0;
	if (code == 0xc8000006 && ni >= 16 && no >= sizeof(void *)) { // fonctions d'extension de mswsock, par leur GUID
		uint32_t g = *(const uint32_t *)in;
		void *f = g == 0xb5367df0 ? (void *)w_TransmitFile : g == 0xb5367df1 ? (void *)accept_ex : g == 0xb5367df2 ? (void *)accept_addrs : g == 0x25a207b9 ? (void *)connect_ex : g == 0x7fda2e11 ? (void *)disconnect_ex : NULL;
		if (!f) { SETERR(10045); return -1; }
		memcpy(out, &f, n = sizeof f);
	} else if (code == 0x8004667e && ni >= 4) return w_ioctlsocket(s, code, in);
	else if (code == 0x4004667f && no >= 4) { if (w_ioctlsocket(s, code, out)) return -1; n = 4; }
	else if (code == 0x98000004 && ni >= 12) { // SIO_KEEPALIVE_VALS
		const uint32_t *k = in;
		int on = k[0] != 0, idle = k[1] / 1000, each = k[2] / 1000;
		setsockopt(fd, SOL_SOCKET, SO_KEEPALIVE, &on, 4);
		if (on && idle) setsockopt(fd, IPPROTO_TCP, TCP_KEEPIDLE, &idle, 4);
		if (on && each) setsockopt(fd, IPPROTO_TCP, TCP_KEEPINTVL, &each, 4);
	} else if ((code == 0x48000022 || code == 0x4800001d) && no >= sizeof(Sock)) memcpy(out, &s, n = sizeof s); // SIO_BASE_HANDLE : pas de couche intermediaire
	else if (code != 0x9800000c) { SETERR(10045); return -1; } // SIO_UDP_CONNRESET : rien a faire ici
	if (ret) *ret = n;
	if (ov) { uint32_t got = 0; Op *op = aio_op((HANDLE)s, fd, ov, POLLOUT, now_step); aio_start(op, &got); }
	return 0;
}
W(uint32_t, htonl, uint32_t v) { return htonl(v); }
W(uint16_t, htons, uint16_t v) { return htons(v); }
W(uint32_t, ntohl, uint32_t v) { return ntohl(v); }
W(uint16_t, ntohs, uint16_t v) { return ntohs(v); }
W(uint32_t, inet_addr, const char *s) { return inet_addr(s); }
W(char *, inet_ntoa, uint32_t a) { return inet_ntoa((struct in_addr){a}); }
W(int, inet_pton, int af, const char *s, void *d) { return inet_pton(fam_in(af), s, d); }
W(const char *, inet_ntop, int af, const void *s, char *d, size_t n) { return inet_ntop(fam_in(af), s, d, n); }
W(int, gethostname, char *b, int n) { return ck(gethostname(b, n)); }
W(unsigned, if_nametoindex, const char *n) { return if_nametoindex(n); }
typedef struct WInfo { int flags, family, socktype, protocol; size_t addrlen; char *canon; struct sockaddr *addr; struct WInfo *next; } WInfo;
W(void, freeaddrinfo, WInfo *p) { while (p) { WInfo *n = p->next; free(p->addr); free(p->canon); free(p); p = n; } }
ALIAS(FreeAddrInfoW, w_freeaddrinfo)
static int resolve_addr(const char *node, const char *service, const WInfo *h, WInfo **out) {
	struct addrinfo hint = {0}, *r, *i;
	*out = NULL;
	if (h) {
		if (h->family && h->family != 2 && h->family != 23) { SETERR(10047); return 10047; }
		hint.ai_family = fam_in(h->family); hint.ai_socktype = h->socktype; hint.ai_protocol = h->protocol;
		hint.ai_flags = (h->flags & (AI_PASSIVE | AI_CANONNAME | AI_NUMERICHOST)) | (h->flags & 8 ? AI_NUMERICSERV : 0);
	}
	int e = noms_cherche(node, service, &hint, &r);
	if (e) {
		int w = e == EAI_AGAIN ? 11002 : e == EAI_SERVICE ? 10109 : e == EAI_SOCKTYPE ? 10044 : e == EAI_FAMILY ? 10047 : e == EAI_BADFLAGS ? 10022 : e == EAI_FAIL ? 11003 : 11001;
		SETERR(w);
		return w;
	}
	WInfo **end = out;
	for (i = r; i; i = i->ai_next) {
		if (!hint.ai_socktype && i->ai_socktype != SOCK_STREAM) continue; // Windows rend une adresse par resultat
		WInfo *w = calloc(1, sizeof *w);
		w->family = fam_out(i->ai_family); w->socktype = h ? h->socktype : 0; w->protocol = h ? h->protocol : 0; w->addrlen = i->ai_addrlen;
		w->addr = malloc(i->ai_addrlen);
		memcpy(w->addr, i->ai_addr, i->ai_addrlen);
		w->addr->sa_family = w->family;
		if (i->ai_canonname) w->canon = strdup(i->ai_canonname);
		*end = w; end = &w->next;
	}
	noms_libere(r);
	return 0;
}
W(int, getaddrinfo, const char *node, const char *service, const WInfo *h, WInfo **out) { return resolve_addr(node, service, h, out); }
W(int, GetAddrInfoW, const wchar16 *node, const wchar16 *service, const WInfo *h, WInfo **out) {
	char *a = u8dup(node), *b = u8dup(service);
	int r = resolve_addr(a, b, h, out);
	free(a); free(b);
	if (!r) for (WInfo *w = *out; w; w = w->next) if (w->canon) { char *c = w->canon; w->canon = (char *)u16dup(c); free(c); }
	return r;
}
W(int, getnameinfo, const void *a, int an, char *host, DWORD hn, char *serv, DWORD sn, int flags) { struct sockaddr_storage x; socklen_t l = addr_in(a, an, &x); return getnameinfo((void *)&x, l, host, hn, serv, sn, ((flags & 2) ? NI_NUMERICHOST : 0) | ((flags & 8) ? NI_NUMERICSERV : 0)) ? 11001 : 0; }
typedef struct { char *name; char **aliases; short type, len; char **list; } WHost;
W(WHost *, gethostbyname, const char *n) {
	static __thread WHost w;
	static __thread char *none[1], *list[2];
	static __thread uint32_t ip;
	struct addrinfo hint = {.ai_family = AF_INET, .ai_socktype = SOCK_STREAM}, *r;
	char moi[256];
	if (!n || !*n) { if (gethostname(moi, sizeof moi)) return NULL; } // nom vide : cette machine
	if (noms_cherche(n && *n ? n : moi, NULL, &hint, &r)) { SETERR(11001); return NULL; }
	ip = ((struct sockaddr_in *)r->ai_addr)->sin_addr.s_addr;
	noms_libere(r);
	list[0] = (char *)&ip;
	w = (WHost){(char *)n, none, AF_INET, 4, list};
	return &w;
}
W(void *, getservbyname, const char *n, const char *p) { SETERR(11004); return NULL; }
W(void *, getservbyport, int port, const char *p) { SETERR(11004); return NULL; }
W(void *, getprotobyname, const char *n) { SETERR(11004); return NULL; }

// select / WSAPoll
typedef struct { uint32_t n; Sock s[64]; } WSet;
W(int, select, int nf, WSet *r, WSet *wr, WSet *ex, const int32_t *tv) {
	struct pollfd p[192];
	Sock s[192];
	int n = 0, ms = tv ? tv[0] * 1000 + tv[1] / 1000 : -1;
	WSet *sets[3] = {r, wr, ex};
	static const short ev[3] = {POLLIN, POLLOUT, POLLPRI};
	for (int k = 0; k < 3; k++) if (sets[k]) for (uint32_t i = 0; i < sets[k]->n && i < 64; i++) { s[n] = sets[k]->s[i]; p[n] = (struct pollfd){fdof(s[n]), ev[k], k}; p[n].revents = 0; n++; }
	int which[192], m = 0;
	for (int k = 0; k < 3; k++) if (sets[k]) for (uint32_t i = 0; i < sets[k]->n && i < 64; i++) which[m++] = k;
	if (!n) { SETERR(10022); return -1; }
	int got = poll(p, n, ms);
	if (got < 0) return fail();
	for (int i = 0; i < n; i++) if (p[i].revents & POLLNVAL) { SETERR(10038); return -1; }
	for (int k = 0; k < 3; k++) if (sets[k]) sets[k]->n = 0;
	int count = 0;
	for (int i = 0; i < n; i++) {
		int k = which[i];
		short want = k == 0 ? POLLIN | POLLHUP | POLLERR : k == 1 ? POLLOUT : POLLPRI | POLLERR;
		if (p[i].revents & want) { sets[k]->s[sets[k]->n++] = s[i]; count++; }
	}
	return count;
}
W(int, __WSAFDIsSet, Sock s, const WSet *set) { for (uint32_t i = 0; i < set->n && i < 64; i++) if (set->s[i] == s) return 1; return 0; }
typedef struct { Sock fd; short events, revents; } WPoll;
W(int, WSAPoll, WPoll *f, DWORD n, int ms) {
	if (n > 1024) { SETERR(10022); return -1; }
	struct pollfd *p = calloc(n, sizeof *p);
	for (DWORD i = 0; i < n; i++) p[i] = (struct pollfd){f[i].fd == ~(Sock)0 ? -1 : handle_to_fd((HANDLE)f[i].fd), (f[i].events & 0x300 ? POLLIN : 0) | (f[i].events & 0x10 ? POLLOUT : 0), 0};
	int r = poll(p, n, ms);
	for (DWORD i = 0; i < n; i++) f[i].revents = (p[i].revents & POLLIN ? 0x100 : 0) | (p[i].revents & POLLOUT ? 0x10 : 0) | (p[i].revents & POLLERR ? 1 : 0) | (p[i].revents & POLLHUP ? 2 : 0) | (p[i].revents & POLLNVAL ? 4 : 0);
	free(p);
	return ck(r);
}
HANDLE WINAPI w_CreateEventW(void *sa, BOOL manual, BOOL init, const wchar16 *name);
DWORD WINAPI w_WaitForMultipleObjectsEx(DWORD n, const HANDLE *h, BOOL all, DWORD ms, BOOL alertable);
W(HANDLE, WSACreateEvent, void) { return w_CreateEventW(NULL, 1, 0, NULL); }
W(BOOL, WSACloseEvent, HANDLE h) { return obj_close(h); }
W(BOOL, WSASetEvent, HANDLE h) { return w_SetEvent(h); }
W(BOOL, WSAResetEvent, HANDLE h) { return w_ResetEvent(h); }
W(DWORD, WSAWaitForMultipleEvents, DWORD n, const HANDLE *h, BOOL all, DWORD ms, BOOL alertable) { return w_WaitForMultipleObjectsEx(n, h, all, ms, alertable); }
W(int, WSAAddressToStringA, const void *a, DWORD len, void *info, char *out, DWORD *n) {
	struct sockaddr_storage x;
	addr_in(a, len, &x);
	char ip[64] = "", t[96];
	int port = 0;
	if (x.ss_family == AF_INET) { struct sockaddr_in *v = (void *)&x; inet_ntop(AF_INET, &v->sin_addr, ip, sizeof ip); port = ntohs(v->sin_port); snprintf(t, sizeof t, port ? "%s:%d" : "%s", ip, port); }
	else if (x.ss_family == AF_INET6) { struct sockaddr_in6 *v = (void *)&x; inet_ntop(AF_INET6, &v->sin6_addr, ip, sizeof ip); port = ntohs(v->sin6_port); snprintf(t, sizeof t, port ? "[%s]:%d" : "%s", ip, port); }
	else { SETERR(10022); return -1; }
	if (strlen(t) >= *n) { *n = strlen(t) + 1; SETERR(10014); return -1; }
	strcpy(out, t);
	*n = strlen(t) + 1;
	return 0;
}
// ordinaux de ws2_32.dll
#define ORD(n, f) static const WinFn ord_##n __attribute__((used, section("winfn"), aligned(8))) = {"ws2_32#" #n, (void *)&w_##f}; static const WinFn ord2_##n __attribute__((used, section("winfn"), aligned(8))) = {"wsock32#" #n, (void *)&w_##f};
ORD(1, accept) ORD(2, bind) ORD(3, closesocket) ORD(4, connect) ORD(5, getpeername) ORD(6, getsockname) ORD(7, getsockopt) ORD(8, htonl) ORD(9, htons) ORD(10, ioctlsocket)
ORD(11, inet_addr) ORD(12, inet_ntoa) ORD(13, listen) ORD(14, ntohl) ORD(15, ntohs) ORD(16, recv) ORD(17, recvfrom) ORD(18, select) ORD(19, send) ORD(20, sendto)
ORD(21, setsockopt) ORD(22, shutdown) ORD(23, socket) ORD(101, WSAAsyncSelect) ORD(52, gethostbyname) ORD(55, getservbyname) ORD(56, getservbyport) ORD(57, gethostname) ORD(111, WSAGetLastError) ORD(112, WSASetLastError) ORD(115, WSAStartup) ORD(116, WSACleanup) ORD(151, __WSAFDIsSet)

// --- ce que curl demande et que la passerelle refuse proprement -------------------------------
CDECL_W(void *, ldap_init, const char *h, unsigned port) { return NULL; }
CDECL_W(void *, ldap_sslinit, const char *h, unsigned port, int s) { return NULL; }
static WINAPI unsigned ldap_no(void) { return 0x51; }
EXPORT("ldap_bind_s", ldap_no) EXPORT("ldap_simple_bind_s", ldap_no) EXPORT("ldap_search_s", ldap_no) EXPORT("ldap_set_option", ldap_no) EXPORT("ldap_unbind_s", ldap_no) EXPORT("ldap_msgfree", ldap_no) EXPORT("ber_free", ldap_no) EXPORT("ldap_memfree", ldap_no) EXPORT("ldap_value_free_len", ldap_no)
static WINAPI void *ldap_null(void) { return NULL; }
EXPORT("ldap_first_entry", ldap_null) EXPORT("ldap_next_entry", ldap_null) EXPORT("ldap_first_attribute", ldap_null) EXPORT("ldap_next_attribute", ldap_null) EXPORT("ldap_get_dn", ldap_null) EXPORT("ldap_get_values_len", ldap_null) EXPORT("ldap_err2string", ldap_null)
// Schannel absent : une table dont chaque fonction repond "non pris en charge" (curl s'initialise et se sert de sa propre TLS).
static WINAPI long sec_no(void) { return (long)0x80090302; }
static void *sec_table[64];
static void *sec(void) { for (int i = 1; i < 64; i++) sec_table[i] = (void *)sec_no; *(uint32_t *)sec_table = 1; return sec_table; }
W(void *, InitSecurityInterfaceA, void) { return sec(); }
W(void *, InitSecurityInterfaceW, void) { return sec(); }
W(int, IdnToAscii, DWORD f, const wchar16 *s, int n, wchar16 *out, int cap) { if (n < 0) n = wlen(s) + 1; if (!cap) return n; if (n > cap) { SETERR(122); return 0; } memcpy(out, s, n * 2); return n; }
ALIAS(IdnToUnicode, w_IdnToAscii)

// --- protocoles et cartes reseau --------------------------------------------------------------
typedef struct { uint32_t service[4], provider; uint8_t id[16]; uint32_t catalog; int len; uint32_t chain[7]; int version, family, max, min, type, proto, proto_max, big_endian, security; uint32_t message, rsv; wchar16 name[256]; } Proto;
W(int, WSAEnumProtocolsW, const int *want, Proto *p, DWORD *size) {
	static const struct { int family, type, proto; const char *name; } all[] = {{2, 1, 6, "TCP/IP"}, {2, 2, 17, "UDP/IP"}, {23, 1, 6, "TCP/IPv6"}, {23, 2, 17, "UDP/IPv6"}};
	int n = 0, out = 0;
	bool keep[4];
	for (int i = 0; i < 4; i++) {
		keep[i] = !want;
		for (const int *w = want; w && *w; w++) if (*w == all[i].proto) keep[i] = true;
		n += keep[i];
	}
	if (!p || *size < n * sizeof *p) { *size = n * sizeof *p; SETERR(10055); return -1; }
	for (int i = 0; i < 4; i++) if (keep[i]) {
		Proto *q = &p[out++];
		*q = (Proto){.service = {all[i].proto == 6 ? 0x20066 : 0x20609}, .provider = 8, .catalog = 1001 + i, .len = 1, .version = 2, .family = all[i].family, .max = all[i].family == 2 ? 16 : 28, .min = all[i].family == 2 ? 16 : 28, .type = all[i].type, .proto = all[i].proto, .message = all[i].proto == 6 ? 0 : 65527};
		char t[64];
		snprintf(t, sizeof t, "MSAFD Tcpip [%s]", all[i].name);
		out_w(t, q->name, 256);
	}
	return n;
}
typedef struct { void *addr; int len; } SockAddr;
typedef struct Uni { _Alignas(8) uint32_t size; uint32_t flags; struct Uni *next; SockAddr a; int prefix_from, suffix_from, dad; uint32_t valid, preferred, lease; uint8_t prefix; } Uni;
typedef struct Link { _Alignas(8) uint32_t size; uint32_t rsv; struct Link *next; SockAddr a; uint32_t prefix; } Link; // DNS, passerelle, prefixe
typedef struct Card {
	_Alignas(8) uint32_t size; uint32_t index; struct Card *next; char *name; Uni *uni; void *any, *multi; Link *dns; wchar16 *suffix, *description, *friendly;
	uint8_t mac[8]; uint32_t nmac, flags, mtu, type, status, index6, zones[16]; Link *prefix; _Alignas(8) uint64_t up; uint64_t down; void *wins; Link *gateway;
	uint32_t metric4, metric6; _Alignas(8) uint64_t luid; SockAddr dhcp4; uint32_t compartment; uint8_t guid[16]; uint32_t connection, tunnel; SockAddr dhcp6; uint8_t duid[130]; uint32_t nduid, iaid; void *suffixes;
} Card;
// Tout est range dans le tampon du programme : `base` est son adresse, `mem` notre brouillon a la meme disposition.
typedef struct { char *mem, *base; size_t n, cap; } Arena;
static void *arena(Arena *a, size_t n) { a->n = (a->n + 7) & ~(size_t)7; size_t at = a->n; a->n += n; return a->n <= a->cap ? a->mem + at : NULL; }
#define REAL(a, p) ((void *)((a)->base + ((char *)(p) - (a)->mem)))
static SockAddr arena_addr(Arena *a, const struct sockaddr *s) {
	struct sockaddr_storage t = {0};
	int n = s->sa_family == AF_INET ? 16 : 28;
	memcpy(&t, s, n);
	t.ss_family = fam_out(t.ss_family);
	void *p = arena(a, n);
	if (!p) return (SockAddr){NULL, 0};
	memcpy(p, &t, n);
	return (SockAddr){REAL(a, p), n};
}
static wchar16 *arena_text(Arena *a, const char *s) { size_t n = strlen(s) + 1; wchar16 *w = arena(a, 2 * n); if (!w) return NULL; out_w(s, w, n); return REAL(a, w); }
static int mask_bits(const struct sockaddr *s) {
	if (!s) return 0;
	const uint8_t *p = s->sa_family == AF_INET ? (const uint8_t *)&((const struct sockaddr_in *)s)->sin_addr : (const uint8_t *)&((const struct sockaddr_in6 *)s)->sin6_addr;
	int n = 0, max = s->sa_family == AF_INET ? 32 : 128;
	while (n < max && p[n / 8] >> (7 - n % 8) & 1) n++;
	return n;
}
static Link *arena_link(Arena *a, Link ***end, const struct sockaddr *s) {
	Link *l = arena(a, sizeof *l);
	if (!l) return NULL;
	l->size = sizeof *l; l->a = arena_addr(a, s);
	**end = REAL(a, l); *end = &l->next; // lien suivant, encore dans le brouillon
	return l;
}
W(DWORD, GetAdaptersAddresses, DWORD family, DWORD flags, void *rsv, void *out, DWORD *size) {
	struct ifaddrs *all, *i, *j;
	if (!size || (family && family != 2 && family != 23)) return 87;
	if (getifaddrs(&all)) return 31;
	Arena a = {calloc(1, 1 << 18), out, 0, 1 << 18};
	Card *last = NULL;
	int sk = socket(AF_INET, SOCK_DGRAM | SOCK_CLOEXEC, 0);
	for (i = all; i; i = i->ifa_next) {
		for (j = all; j != i && strcmp(j->ifa_name, i->ifa_name); j = j->ifa_next) {}
		if (j != i) continue; // carte deja vue
		Card *c = arena(&a, sizeof *c);
		if (!c) break;
		if (last) last->next = REAL(&a, c);
		last = c;
		bool lo = i->ifa_flags & IFF_LOOPBACK;
		unsigned index = if_nametoindex(i->ifa_name);
		*c = (Card){.size = sizeof *c, .index = index, .index6 = index, .mtu = 1500, .type = lo ? 24 : 6, .status = i->ifa_flags & IFF_RUNNING ? 1 : 2, .flags = 0x180 | (i->ifa_flags & IFF_MULTICAST ? 0 : 0x10), .compartment = 1, .connection = 1, .metric4 = lo ? 75 : 25, .metric6 = lo ? 75 : 25, .luid = (uint64_t)(lo ? 24 : 6) << 48 | (uint64_t)index << 24};
		struct ifreq r = {0};
		snprintf(r.ifr_name, sizeof r.ifr_name, "%s", i->ifa_name);
		if (!ioctl(sk, SIOCGIFMTU, &r)) c->mtu = r.ifr_mtu;
		char id[64], path[80];
		snprintf(id, sizeof id, "{00000000-0000-0000-0000-%012X}", index);
		char *name = arena(&a, strlen(id) + 1);
		if (name) { strcpy(name, id); c->name = REAL(&a, name); }
		c->suffix = arena_text(&a, ""); c->friendly = arena_text(&a, i->ifa_name); c->description = arena_text(&a, lo ? "Software Loopback Interface" : i->ifa_name);
		snprintf(path, sizeof path, "/sys/class/net/%.32s/speed", i->ifa_name);
		FILE *f = fopen(path, "re");
		long mbit = -1;
		if (f) { if (fscanf(f, "%ld", &mbit) != 1) mbit = -1; fclose(f); }
		c->up = c->down = lo ? 1073741824ull : mbit > 0 ? mbit * 1000000ull : ~0ull;
		Uni **u = &c->uni;
		Link **px = &c->prefix, **d = &c->dns, **g = &c->gateway;
		for (j = i; j; j = j->ifa_next) {
			if (strcmp(j->ifa_name, i->ifa_name) || !j->ifa_addr) continue;
			int fam = j->ifa_addr->sa_family;
			if (fam == AF_PACKET && !lo) { const struct sockaddr_ll *l = (void *)j->ifa_addr; if (l->sll_halen && l->sll_halen <= 8) memcpy(c->mac, l->sll_addr, c->nmac = l->sll_halen); }
			if ((fam != AF_INET && fam != AF_INET6) || (family && fam_in(family) != fam)) continue;
			c->flags |= 0;
			int bits = mask_bits(j->ifa_netmask);
			Uni *x = flags & 1 ? NULL : arena(&a, sizeof *x);
			if (x) {
				*x = (Uni){.size = sizeof *x, .flags = 1, .prefix_from = 1, .suffix_from = 1, .dad = 4, .valid = ~0u, .preferred = ~0u, .lease = ~0u, .prefix = bits};
				x->a = arena_addr(&a, j->ifa_addr);
				*u = REAL(&a, x); u = (void *)&x->next;
			}
			if (flags & 0x10) { Link *l = arena_link(&a, &px, j->ifa_addr); if (l) l->prefix = bits; }
		}
		char line[300], ip[80], ifn[40];
		if (!lo && !(flags & 8) && (f = fopen("/etc/resolv.conf", "re"))) {
			while (fgets(line, sizeof line, f)) if (sscanf(line, " nameserver %79[^% \n]", ip) == 1) {
				struct sockaddr_in s4 = {.sin_family = AF_INET};
				struct sockaddr_in6 s6 = {.sin6_family = AF_INET6};
				if (inet_pton(AF_INET, ip, &s4.sin_addr) == 1) arena_link(&a, &d, (void *)&s4);
				else if (inet_pton(AF_INET6, ip, &s6.sin6_addr) == 1) arena_link(&a, &d, (void *)&s6);
			}
			fclose(f);
		}
		if (flags & 0x80 && (!family || family == 2) && (f = fopen("/proc/net/route", "re"))) {
			unsigned dst, gw;
			while (fgets(line, sizeof line, f)) if (sscanf(line, "%39s %x %x", ifn, &dst, &gw) == 3 && !strcmp(ifn, i->ifa_name) && !dst && gw) {
				struct sockaddr_in s4 = {.sin_family = AF_INET, .sin_addr = {gw}};
				arena_link(&a, &g, (void *)&s4);
			}
			fclose(f);
		}
	}
	if (sk >= 0) close(sk);
	freeifaddrs(all);
	DWORD r = !last ? 232 : !out || *size < a.n ? 111 : 0;
	if (!r) memcpy(out, a.mem, a.n);
	*size = a.n;
	free(a.mem);
	return r;
}
