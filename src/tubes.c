// Tubes nommes (\\.\pipe\...) : une prise locale par instance, dans le dossier partage du bac a sable.
// Mode message : SOCK_SEQPACKET garde les limites de chaque ecriture.
#include "aio.h"
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <sys/file.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>

enum { SLOTS = 64 };
typedef struct { char free, msg; uint8_t mode, max; uint32_t cuts; } State_; // etat d'une instance, dans son fichier verrou
typedef struct {
	bool server, msg, read_msg, nowait, connected;
	int mode, lock, slot; // mode : sens cote serveur (1 entrant, 2 sortant, 3 les deux)
	uint64_t hash;
	uint32_t cuts, out_size, in_size, max;
	char *stash; // reste d'un message lu en partie
	size_t stash_at, stash_len;
} Pipe;

static void slot_path(uint64_t h, int k, const char *ext, char *out, size_t n) {
	char d[64];
	snprintf(d, sizeof d, "/dev/shm/passerelle-%u", getuid());
	mkdir(d, 0700);
	snprintf(out, n, "%s/p.%016llx.%d%s", d, (unsigned long long)h, k, ext);
}
// Nom Windows -> empreinte ; faux si ce n'est pas un tube.
static bool pipe_name(const char *n, uint64_t *h) {
	if (!n || (n[0] != '\\' && n[0] != '/') || (n[1] != '\\' && n[1] != '/') || n[2] != '.' || (n[3] != '\\' && n[3] != '/') || strncasecmp(n + 4, "pipe", 4) || (n[8] != '\\' && n[8] != '/') || !n[9]) return false;
	uint64_t x = 0xcbf29ce484222325;
	for (const char *p = n + 9; *p; p++) x = (x ^ (uint8_t)(*p >= 'A' && *p <= 'Z' ? *p + 32 : *p)) * 0x100000001b3;
	*h = x;
	return true;
}
// Instance vivante ? rend le descripteur du verrou (a fermer) et son etat.
static int slot_open(uint64_t h, int k, State_ *s) {
	char p[160];
	slot_path(h, k, ".l", p, sizeof p);
	int fd = open(p, O_RDWR | O_CLOEXEC | O_NOFOLLOW);
	if (fd < 0) return -1;
	if (!flock(fd, LOCK_EX | LOCK_NB) || pread(fd, s, sizeof *s, 0) != sizeof *s) { // reste d'un programme fini
		unlink(p);
		slot_path(h, k, "", p, sizeof p);
		unlink(p);
		close(fd);
		return -1;
	}
	return fd;
}
static void set_state(Pipe *p, char free_, bool cut) {
	State_ s;
	char path[160];
	slot_path(p->hash, p->slot, ".l", path, sizeof path);
	int fd = open(path, O_RDWR | O_CLOEXEC | O_NOFOLLOW);
	if (fd < 0) return;
	if (pread(fd, &s, sizeof s, 0) == sizeof s) { s.free = free_; s.cuts += cut; if (pwrite(fd, &s, sizeof s, 0) != sizeof s) {} }
	close(fd);
}
static int listener(Pipe *p) {
	struct sockaddr_un a = {.sun_family = AF_UNIX};
	slot_path(p->hash, p->slot, "", a.sun_path, sizeof a.sun_path);
	int fd = socket(AF_UNIX, (p->msg ? SOCK_SEQPACKET : SOCK_STREAM) | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
	unlink(a.sun_path);
	if (fd >= 0 && (bind(fd, (void *)&a, sizeof a) || listen(fd, 0))) { close(fd); fd = -1; }
	return fd;
}
static HANDLE wrap_pipe(int fd, Pipe *p) {
	HANDLE h = handle_fd(fd, 0xc0000000);
	Obj *o = obj_get(h, H_FILE);
	o->pipe = p;
	return h;
}
static HANDLE create(const char *name, DWORD open_mode, DWORD pipe_mode, DWORD max, DWORD out_size, DWORD in_size) {
	uint64_t h;
	if (!pipe_name(name, &h)) { SETERR(123); return (HANDLE)-1; }
	if (!(open_mode & 3) || !max || max > 255) { SETERR(87); return (HANDLE)-1; }
	int free_slot = -1, live = 0;
	for (int k = 0; k < SLOTS; k++) {
		State_ s;
		int fd = slot_open(h, k, &s);
		if (fd < 0) { if (free_slot < 0) free_slot = k; continue; }
		close(fd);
		live++;
		if (open_mode & 0x80000 || s.msg != !!(pipe_mode & 4) || s.mode != (open_mode & 3)) { SETERR(5); return (HANDLE)-1; }
		max = s.max;
	}
	if (free_slot < 0 || (max < 255 && live >= (int)max)) { SETERR(231); return (HANDLE)-1; }
	Pipe *p = calloc(1, sizeof *p);
	p->server = true; p->msg = pipe_mode & 4; p->read_msg = pipe_mode & 2; p->nowait = pipe_mode & 1;
	p->mode = open_mode & 3; p->hash = h; p->slot = free_slot; p->max = max; p->out_size = out_size; p->in_size = in_size;
	char path[160];
	slot_path(h, free_slot, ".l", path, sizeof path);
	p->lock = open(path, O_RDWR | O_CREAT | O_CLOEXEC | O_NOFOLLOW, 0600);
	State_ s = {'0', p->msg, p->mode, max, 0};
	int fd = -1;
	if (p->lock >= 0 && !flock(p->lock, LOCK_EX | LOCK_NB) && pwrite(p->lock, &s, sizeof s, 0) == sizeof s) fd = listener(p);
	if (fd < 0) { if (p->lock >= 0) close(p->lock); free(p); SETERR(8); return (HANDLE)-1; }
	flock(p->lock, LOCK_SH);
	set_state(p, '1', false);
	HANDLE t = wrap_pipe(fd, p);
	obj_get(t, H_FILE)->flags |= open_mode & 0x40000000;
	return t;
}
W(HANDLE, CreateNamedPipeA, const char *n, DWORD open_mode, DWORD pipe_mode, DWORD max, DWORD out_size, DWORD in_size, DWORD ms, void *sa) { return create(n, open_mode, pipe_mode, max, out_size, in_size); }
W(HANDLE, CreateNamedPipeW, const wchar16 *n, DWORD open_mode, DWORD pipe_mode, DWORD max, DWORD out_size, DWORD in_size, DWORD ms, void *sa) {
	char *s = u8dup(n);
	HANDLE h = create(s, open_mode, pipe_mode, max, out_size, in_size);
	free(s);
	return h;
}
// Tube anonyme de ntdll : une paire de prises, sans fichier.
HANDLE pipe_wrap_anon(int fd) {
	Pipe *p = calloc(1, sizeof *p);
	p->mode = 3; p->lock = -1; p->max = 1; p->connected = true;
	return wrap_pipe(fd, p);
}
HANDLE pipe_anon(void) {
	int v[2];
	if (socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, v)) return NULL;
	HANDLE h = pipe_wrap_anon(v[0]);
	obj_get(h, H_FILE)->autre = v[1] + 1;
	return h;
}
// Ouverture cote client (CreateFile). Rend 0 si le nom n'est pas un tube.
HANDLE pipe_open(const char *name, DWORD access) {
	uint64_t h;
	if (!pipe_name(name, &h)) return 0;
	bool exists = false;
	for (int k = 0; k < SLOTS; k++) {
		State_ s;
		int lk = slot_open(h, k, &s);
		if (lk < 0) continue;
		exists = true;
		if (s.free != '1') { close(lk); continue; }
		if ((access & 0x80000000 && !(s.mode & 2)) || (access & 0x40000000 && !(s.mode & 1))) { close(lk); SETERR(5); return (HANDLE)-1; }
		struct sockaddr_un a = {.sun_family = AF_UNIX};
		slot_path(h, k, "", a.sun_path, sizeof a.sun_path);
		int fd = socket(AF_UNIX, (s.msg ? SOCK_SEQPACKET : SOCK_STREAM) | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
		if (fd < 0 || connect(fd, (void *)&a, sizeof a)) { if (fd >= 0) close(fd); close(lk); continue; }
		s.free = '0';
		if (pwrite(lk, &s, sizeof s, 0) != sizeof s) {}
		close(lk);
		fcntl(fd, F_SETFL, fcntl(fd, F_GETFL) & ~O_NONBLOCK);
		Pipe *p = calloc(1, sizeof *p);
		p->msg = s.msg; p->mode = s.mode; p->hash = h; p->slot = k; p->lock = -1; p->cuts = s.cuts; p->connected = true; p->max = s.max;
		return wrap_pipe(fd, p);
	}
	SETERR(exists ? 231 : 2);
	return (HANDLE)-1;
}
void pipe_close(Obj *o) {
	Pipe *p = o->pipe;
	if (p->server) {
		char path[160];
		slot_path(p->hash, p->slot, "", path, sizeof path);
		unlink(path);
		slot_path(p->hash, p->slot, ".l", path, sizeof path);
		unlink(path);
		close(p->lock);
	}
	free(p->stash);
	free(p);
	o->pipe = NULL;
}
static Pipe *pipe_of(HANDLE h, Obj **obj) {
	Obj *o = obj_get(h, H_FILE);
	if (!o || !o->pipe) { SETERR(6); return NULL; }
	if (obj) *obj = o;
	return o->pipe;
}
// Serveur : prend le client deja arrive, s'il y en a un.
static bool take_client(Obj *o, Pipe *p) {
	int c = accept4(o->fd, NULL, NULL, SOCK_CLOEXEC);
	if (c < 0) return false;
	dup3(c, o->fd, O_CLOEXEC); // le descripteur d'ecoute disparait : plus de place pour un autre client
	close(c);
	p->connected = true;
	set_state(p, '0', false);
	return true;
}
static int accept_step(Op *op) {
	Obj *o = obj_get(op->h, H_FILE);
	Pipe *p = o ? o->pipe : NULL;
	if (!p) { op->status = 0xc0000120; return 1; }
	if (!p->connected && !take_client(o, p)) return 0;
	op->status = 0; op->bytes = 0;
	return 1;
}
W(BOOL, ConnectNamedPipe, HANDLE h, void *ov) {
	Obj *o;
	Pipe *p = pipe_of(h, &o);
	if (!p) return 0;
	if (!p->server) { SETERR(1); return 0; }
	if (p->connected) {
		struct pollfd f = {o->fd, POLLIN, 0};
		SETERR(poll(&f, 1, 0) > 0 && f.revents & POLLHUP ? 232 : 535);
		return 0;
	}
	if (take_client(o, p)) { SETERR(535); return 0; }
	if (p->nowait) { SETERR(536); return 0; }
	if (ov) return aio_start(aio_op(h, o->fd, ov, POLLIN, accept_step), NULL) > 0;
	while (!take_client(o, p)) {
		struct pollfd f = {o->fd, POLLIN, 0};
		if (poll(&f, 1, -1) < 0 && errno != EINTR) { set_errno_last(); return 0; }
	}
	return 1;
}
W(BOOL, DisconnectNamedPipe, HANDLE h) {
	Obj *o;
	Pipe *p = pipe_of(h, &o);
	if (!p) return 0;
	if (!p->server) { SETERR(1); return 0; }
	aio_cancel(h, NULL);
	int fd = listener(p);
	if (fd < 0) { set_errno_last(); return 0; }
	dup3(fd, o->fd, O_CLOEXEC);
	close(fd);
	p->connected = false;
	p->stash_len = p->stash_at = 0;
	set_state(p, '1', true);
	return 1;
}
// Fin de flux : le serveur a-t-il coupe (233) ou ferme (109) ?
static uint32_t eof_status(Pipe *p) {
	if (p->server) return 0xc000014b;
	State_ s;
	int fd = slot_open(p->hash, p->slot, &s);
	if (fd < 0) return 0xc000014b;
	close(fd);
	return s.cuts != p->cuts ? 0xc00000b0 : 0xc000014b;
}
// Lecture : NTSTATUS, ou 0x103 s'il faut attendre (flags : MSG_DONTWAIT).
static uint32_t pipe_read(Obj *o, Pipe *p, void *b, size_t n, int flags, uint32_t *got) {
	*got = 0;
	if (p->stash_len > p->stash_at) {
		size_t k = p->stash_len - p->stash_at < n ? p->stash_len - p->stash_at : n;
		memcpy(b, p->stash + p->stash_at, k);
		p->stash_at += k; *got = k;
		return p->read_msg && p->stash_len > p->stash_at ? 0x80000005 : 0;
	}
	if (p->server && !p->connected && !take_client(o, p)) return 0xc00000b0;
	ssize_t r;
	if (!n && !p->msg) { // lecture vide (libuv) : finit quand des octets arrivent, sans les prendre
		struct pollfd f = {o->fd, POLLIN, 0};
		if (poll(&f, 1, flags & MSG_DONTWAIT ? 0 : -1) <= 0) return 0x103;
		char c;
		return recv(o->fd, &c, 1, MSG_PEEK | MSG_DONTWAIT) ? 0 : eof_status(p);
	}
	if (p->msg) {
		do r = recv(o->fd, NULL, 0, MSG_PEEK | MSG_TRUNC | flags); while (r < 0 && errno == EINTR);
		if (r > (ssize_t)n) { // message plus grand que le tampon : le reste attend
			p->stash = realloc(p->stash, r);
			r = recv(o->fd, p->stash, r, flags);
			if (r >= 0) {
				p->stash_len = r; p->stash_at = n;
				memcpy(b, p->stash, n); *got = n;
				return p->read_msg ? 0x80000005 : 0;
			}
		} else if (r >= 0) r = recv(o->fd, b, n, flags);
	} else do r = recv(o->fd, b, n, flags); while (r < 0 && errno == EINTR);
	if (r < 0) return errno == EAGAIN ? 0x103 : errno == ECONNRESET ? eof_status(p) : nt_of_errno(errno);
	if (!r && n) {
		struct pollfd f = {o->fd, POLLIN, 0};
		if (!p->msg || (poll(&f, 1, 0) > 0 && f.revents & POLLHUP)) return eof_status(p);
	}
	*got = r;
	return 0;
}
static uint32_t pipe_write(Obj *o, Pipe *p, const void *b, size_t n, int flags, uint32_t *done) {
	if (p->server && !p->connected && !take_client(o, p)) return 0xc00000b0;
	while (*done < n || (!n && p->msg)) {
		ssize_t r = send(o->fd, (const char *)b + *done, n - *done, MSG_NOSIGNAL | flags);
		if (r < 0) {
			if (errno == EINTR) continue;
			if (errno == EAGAIN) return 0x103;
			return errno == EPIPE || errno == ECONNRESET ? eof_status(p) == 0xc00000b0 ? 0xc00000b0 : 0xc00000b1 : nt_of_errno(errno);
		}
		*done += r;
		if (!n) break;
	}
	return 0;
}
static int read_step(Op *op) {
	Obj *o = obj_get(op->h, H_FILE);
	if (!o || !o->pipe) { op->status = 0xc0000120; return 1; }
	uint32_t s = pipe_read(o, o->pipe, op->iov[0].iov_base, op->iov[0].iov_len, MSG_DONTWAIT, &op->bytes);
	if (s == 0x103) return 0;
	op->status = s;
	return 1;
}
static int write_step(Op *op) {
	Obj *o = obj_get(op->h, H_FILE);
	if (!o || !o->pipe) { op->status = 0xc0000120; return 1; }
	uint32_t s = pipe_write(o, o->pipe, op->iov[0].iov_base, op->iov[0].iov_len, MSG_DONTWAIT, &op->bytes);
	if (s == 0x103) return 0;
	op->status = s;
	return 1;
}
static uint32_t pipe_error(uint32_t s) { return s == 0xc00000b1 ? 232 : win_of_nt(s); }
// ReadFile et WriteFile sur un tube nomme.
BOOL pipe_rw(HANDLE h, void *b, DWORD n, DWORD *done, void *ov, bool wr) {
	Obj *o;
	Pipe *p = pipe_of(h, &o);
	if (!p) return 0;
	if ((wr && p->mode == (p->server ? 1 : 2)) || (!wr && p->mode == (p->server ? 2 : 1))) { SETERR(5); return 0; }
	if (p->server && !p->connected && !take_client(o, p)) { SETERR(536); return 0; }
	uint32_t got = 0;
	if (ov) {
		Op *op = aio_op(h, o->fd, ov, wr ? POLLOUT : POLLIN, wr ? write_step : read_step);
		op->iov[0] = (struct iovec){b, n};
		int r = aio_start(op, &got);
		if (done) *done = got;
		return r > 0;
	}
	uint32_t s = wr ? pipe_write(o, p, b, n, p->nowait ? MSG_DONTWAIT : 0, &got) : pipe_read(o, p, b, n, p->nowait ? MSG_DONTWAIT : 0, &got);
	if (done) *done = got;
	if (s == 0x103) { if (wr) return 1; SETERR(232); return 0; }
	if (s) { SETERR(pipe_error(s)); return 0; }
	return 1;
}
static int file_err(int e) { return e; }
BOOL pipe_rw_apc(HANDLE h, void *b, DWORD n, void *ov, void *fn, bool wr) {
	Obj *o;
	Pipe *p = pipe_of(h, &o);
	if (!p) return 0;
	if (p->server && !p->connected && !take_client(o, p)) { SETERR(536); return 0; }
	Op *op = aio_op(h, o->fd, ov, wr ? POLLOUT : POLLIN, wr ? write_step : read_step);
	op->iov[0] = (struct iovec){b, n};
	op->apc = fn; op->tid = teb()->tid; op->apc_err = file_err; op->apc_n = 3;
	if (aio_start(op, NULL) < 0 && teb()->last_error != 234) return 0; // message coupe : la routine est appelee quand meme
	SETERR(0);
	return 1;
}
// PeekNamedPipe sur un tube nomme.
BOOL pipe_peek(HANDLE h, void *b, DWORD n, DWORD *rd, DWORD *avail, DWORD *left) {
	Obj *o;
	Pipe *p = pipe_of(h, &o);
	if (!p) return 0;
	if (p->server && !p->connected && !take_client(o, p)) { SETERR(233); return 0; }
	int c = 0;
	if (ioctl(o->fd, FIONREAD, &c)) c = 0;
	size_t stashed = p->stash_len - p->stash_at;
	if (!c && !stashed) {
		struct pollfd f = {o->fd, POLLIN, 0};
		if (poll(&f, 1, 0) > 0 && f.revents & POLLHUP) { SETERR(win_of_nt(eof_status(p))); return 0; }
	}
	size_t got = 0, message = stashed;
	if (stashed) { got = stashed < n ? stashed : n; if (b) memcpy(b, p->stash + p->stash_at, got); }
	else if (c) {
		ssize_t r = p->msg ? recv(o->fd, NULL, 0, MSG_PEEK | MSG_TRUNC | MSG_DONTWAIT) : 0;
		if (r > 0) message = r;
		if (b && n) { r = recv(o->fd, b, n, MSG_PEEK | MSG_DONTWAIT); got = r > 0 ? r : 0; }
	}
	if (rd) *rd = b ? got : 0;
	if (avail) *avail = c + stashed;
	if (left) *left = p->msg && message > (b ? got : 0) ? message - (b ? got : 0) : 0;
	return 1;
}
void pipe_flush(HANDLE h) { // attend que l'autre bout ait tout lu
	Obj *o;
	Pipe *p = pipe_of(h, &o);
	if (!p || !p->connected) return;
	for (int c = 1; c && !ioctl(o->fd, TIOCOUTQ, &c) && c;) {
		struct pollfd f = {o->fd, 0, 0};
		if (poll(&f, 1, 5) > 0) return; // coupe
	}
}
W(BOOL, SetNamedPipeHandleState, HANDLE h, DWORD *mode, DWORD *a, DWORD *b) {
	Obj *o = obj_get(h, H_FILE);
	if (!o) return 0;
	Pipe *p = o->pipe;
	if (!p || !mode) return 1; // tube anonyme : rien a changer
	if (*mode & 2 && !p->msg) { SETERR(87); return 0; }
	p->read_msg = *mode & 2;
	p->nowait = *mode & 1;
	return 1;
}
W(BOOL, GetNamedPipeInfo, HANDLE h, DWORD *flags, DWORD *out, DWORD *in, DWORD *max) {
	Pipe *p = pipe_of(h, NULL);
	if (!p) return 0;
	if (flags) *flags = (p->server ? 1 : 0) | (p->msg ? 4 : 0);
	if (out) *out = p->out_size;
	if (in) *in = p->in_size;
	if (max) *max = p->max;
	return 1;
}
W(BOOL, GetNamedPipeHandleStateW, HANDLE h, DWORD *state, DWORD *count, DWORD *a, DWORD *b, wchar16 *user, DWORD n) {
	Pipe *p = pipe_of(h, NULL);
	if (!p) return 0;
	if (state) *state = (p->read_msg ? 2 : 0) | (p->nowait ? 1 : 0);
	if (count) {
		*count = 0;
		for (int k = 0; k < SLOTS; k++) { State_ s; int fd = slot_open(p->hash, k, &s); if (fd >= 0) { close(fd); ++*count; } }
	}
	return 1;
}
ALIAS(GetNamedPipeHandleStateA, w_GetNamedPipeHandleStateW)
static BOOL peer_pid(HANDLE h, DWORD *pid, bool want_server) {
	Obj *o;
	Pipe *p = pipe_of(h, &o);
	if (!p) return 0;
	if (p->server == want_server) { *pid = getpid(); return 1; }
	struct ucred u;
	socklen_t l = sizeof u;
	if (!p->connected || getsockopt(o->fd, SOL_SOCKET, SO_PEERCRED, &u, &l)) { SETERR(233); return 0; }
	*pid = u.pid;
	return 1;
}
W(BOOL, GetNamedPipeClientProcessId, HANDLE h, DWORD *pid) { return peer_pid(h, pid, false); }
W(BOOL, GetNamedPipeServerProcessId, HANDLE h, DWORD *pid) { return peer_pid(h, pid, true); }
W(BOOL, TransactNamedPipe, HANDLE h, void *in, DWORD ni, void *out, DWORD no, DWORD *got, void *ov) {
	Pipe *p = pipe_of(h, NULL);
	if (!p) return 0;
	if (!p->read_msg) { SETERR(230); return 0; }
	DWORD w = 0;
	if (!pipe_rw(h, in, ni, &w, NULL, true)) return 0;
	return pipe_rw(h, out, no, got, ov, false);
}
static BOOL wait_pipe(const char *name, DWORD ms) {
	uint64_t h;
	if (!pipe_name(name, &h)) { SETERR(123); return 0; }
	if (!ms) ms = 50; // delai par defaut du tube
	for (uint64_t waited = 0;; waited += 10) {
		bool exists = false;
		for (int k = 0; k < SLOTS; k++) {
			State_ s;
			int fd = slot_open(h, k, &s);
			if (fd < 0) continue;
			close(fd);
			exists = true;
			if (s.free == '1') return 1;
		}
		if (!exists) { SETERR(2); return 0; }
		if (ms != ~0u && waited >= ms) { SETERR(121); return 0; }
		usleep(10000);
	}
}
W(BOOL, WaitNamedPipeA, const char *n, DWORD ms) { return wait_pipe(n, ms); }
W(BOOL, WaitNamedPipeW, const wchar16 *n, DWORD ms) { char *s = u8dup(n); BOOL r = wait_pipe(s, ms); free(s); return r; }
BOOL WINAPI w_CloseHandle(HANDLE h);
static BOOL call_pipe(const char *name, void *in, DWORD ni, void *out, DWORD no, DWORD *got, DWORD ms) {
	HANDLE h = pipe_open(name, 0xc0000000);
	if (!h) { SETERR(123); return 0; }
	if (h == (HANDLE)-1) {
		if (teb()->last_error != 231 || !ms || !wait_pipe(name, ms == 1 ? 0 : ms)) return 0;
		h = pipe_open(name, 0xc0000000);
		if (h == (HANDLE)-1) return 0;
	}
	DWORD mode = 2;
	BOOL ok = w_SetNamedPipeHandleState(h, &mode, NULL, NULL) && w_TransactNamedPipe(h, in, ni, out, no, got, NULL);
	DWORD e = teb()->last_error;
	w_CloseHandle(h);
	SETERR(e);
	return ok;
}
W(BOOL, CallNamedPipeA, const char *n, void *in, DWORD ni, void *out, DWORD no, DWORD *got, DWORD ms) { return call_pipe(n, in, ni, out, no, got, ms); }
W(BOOL, CallNamedPipeW, const wchar16 *n, void *in, DWORD ni, void *out, DWORD no, DWORD *got, DWORD ms) { char *s = u8dup(n); BOOL r = call_pipe(s, in, ni, out, no, got, ms); free(s); return r; }
