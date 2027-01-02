// ntdll et reseau bas niveau : tubes de NtCreateNamedPipeFile (bibliotheque de Rust), renseignements systeme (libuv)
// et sondage AFD (tokio/mio, libuv).
#include "aio.h"
#include <poll.h>
#include <netinet/in.h>
#include <sched.h>
#include <sys/eventfd.h>
#include <sys/socket.h>
#include <sys/statvfs.h>
#include <sys/sysinfo.h>

typedef struct { uint16_t len, max; wchar16 *s; } NtStr;
typedef struct { uint32_t size; HANDLE root; NtStr *name; uint32_t attr; void *sd, *qos; } NtObj;
typedef struct { union { uint32_t status; void *ptr; }; uintptr_t info; } NtIo;
static uint32_t done_io(NtIo *io, uint32_t s, uintptr_t info) { if (io) { io->status = s; io->info = info; } return s; }
enum { NT_TUBES = 1, NT_AFD = 2 };
HANDLE WINAPI w_CreateNamedPipeA(const char *n, DWORD open_mode, DWORD pipe_mode, DWORD max, DWORD out_size, DWORD in_size, DWORD ms, void *sa);

// --- ouvertures speciales de NtCreateFile : \??\PIPE\, \Device\NamedPipe\, \Device\Afd et le client d'un tube ---------
static HANDLE nt_device(int kind) {
	int fd = eventfd(0, EFD_CLOEXEC);
	if (fd < 0) return NULL;
	HANDLE h = handle_fd(fd, 0xc0000000);
	obj_get(h, H_FILE)->nt_kind = kind;
	return h;
}
static char *nt_name(const NtStr *n) {
	size_t cap = n->len * 2 + 1;
	char *u = malloc(cap);
	int k = u16_to_u8(n->s, n->len / 2, u, cap - 1);
	u[k < 0 ? 0 : k] = 0;
	return u;
}
// Rend faux si NtCreateFile doit continuer comme pour un fichier ; sinon *status et *h sont remplis.
bool nt_special(HANDLE *h, uint32_t access, uint32_t opt, const NtObj *a, NtIo *io, uint32_t *status) {
	Obj *root = a->root ? obj_get(a->root, H_FILE) : NULL;
	if (a->root && (!root || !(root->nt_kind || root->autre || (root->pipe && root->data)))) return false;
	if (!a->root && a->name->len < 14) return false;
	char *u = nt_name(a->name), full[600];
	const char *rest = NULL;
	HANDLE t = NULL;
	uint32_t s = 0;
	if (!a->root) {
		if (!strncasecmp(u, "\\??\\pipe\\", 9)) rest = u + 9;
		else if (!strncasecmp(u, "\\Device\\NamedPipe\\", 18)) rest = u + 18;
		else if (!strncasecmp(u, "\\Device\\Afd", 11)) t = nt_device(NT_AFD);
		else { free(u); return false; }
		if (rest && !*rest) t = nt_device(NT_TUBES);
	} else if (root->nt_kind == NT_TUBES) rest = u;
	else if (root->autre) { // le bout client du tube anonyme
		if (*u) s = 0xc000000d;
		else { t = pipe_wrap_anon(root->autre - 1); root->autre = -1; }
	} else if (root->autre < 0 || *u) s = 0xc00000ac; // STATUS_PIPE_NOT_AVAILABLE
	else rest = NULL, t = pipe_open(root->data, access);
	if (!t && !s && rest) {
		snprintf(full, sizeof full, "\\\\.\\pipe\\%s", rest);
		t = pipe_open(full, access);
	}
	free(u);
	if (t && t != (HANDLE)-1 && !(opt & 0x30) && obj_get(t, H_FILE)->pipe) obj_get(t, H_FILE)->flags |= 0x40000000;
	if (t == (HANDLE)-1) s = teb()->last_error == 2 ? 0xc0000034 : teb()->last_error == 5 ? 0xc0000022 : 0xc00000ae;
	else if (!t && !s) s = 0xc0000034;
	if (!s) *h = t;
	*status = done_io(io, s, s ? 0 : 1);
	return true;
}
W(uint32_t, NtCreateNamedPipeFile, HANDLE *h, DWORD access, const NtObj *a, NtIo *io, DWORD share, DWORD disp, DWORD opt,
  DWORD type, DWORD read_mode, DWORD completion, DWORD max, DWORD in, DWORD out, const int64_t *timeout) {
	(void)access; (void)disp; (void)completion; (void)timeout;
	if (!h || !a) return done_io(io, 0xc000000d, 0);
	if (!a->name || !a->name->len) { // tube anonyme
		HANDLE t = pipe_anon();
		if (!t) return done_io(io, 0xc000009a, 0);
		if (!(opt & 0x30)) obj_get(t, H_FILE)->flags |= 0x40000000; // pas de FILE_SYNCHRONOUS_IO_* : superpose
		*h = t;
		return done_io(io, 0, 2);
	}
	Obj *root = a->root ? obj_get(a->root, H_FILE) : NULL;
	char *u = nt_name(a->name), full[600];
	const char *rest = root && root->nt_kind == NT_TUBES ? u : !strncasecmp(u, "\\??\\pipe\\", 9) ? u + 9 : !strncasecmp(u, "\\Device\\NamedPipe\\", 18) ? u + 18 : NULL;
	if (!rest || !*rest) { free(u); return done_io(io, 0xc0000033, 0); }
	snprintf(full, sizeof full, "\\\\.\\pipe\\%s", rest);
	free(u);
	// partage lecture (1) : le client lit, le serveur ecrit ; partage ecriture (2) : l'inverse
	DWORD open_mode = (share & 1 ? 2 : 0) | (share & 2 ? 1 : 0) | (opt & 0x30 ? 0 : 0x40000000);
	HANDLE t = w_CreateNamedPipeA(full, open_mode ? open_mode : 3, (type & 1 ? 4 : 0) | (read_mode & 1 ? 2 : 0), max > 255 ? 255 : max ? max : 1, out, in, 0, NULL);
	if (t == (HANDLE)-1) return done_io(io, teb()->last_error == 231 ? 0xc00000ab : 0xc0000022, 0);
	Obj *o = obj_get(t, H_FILE);
	o->data = strdup(full);
	if (!(opt & 0x30)) o->flags |= 0x40000000;
	*h = t;
	return done_io(io, 0, 2);
}

// --- volume, systeme, processus -------------------------------------------------------------
W(uint32_t, NtQueryVolumeInformationFile, HANDLE h, NtIo *io, uint8_t *b, DWORD n, DWORD cls) {
	Obj *o = obj_get(h, H_FILE);
	struct stat st;
	struct statvfs v;
	if (!o || fstat(o->fd, &st)) return done_io(io, 0xc0000008, 0);
	static const uint8_t min[] = {0, 24, 0, 24, 8, 16, 0, 32};
	if (cls >= sizeof min || !min[cls]) return done_io(io, 0xc0000003, 0);
	if (n < min[cls]) return done_io(io, 0xc0000004, 0);
	if ((cls == 3 || cls == 7) && fstatvfs(o->fd, &v)) return done_io(io, 0xc000000d, 0);
	memset(b, 0, min[cls]);
	uint32_t x[4], len = min[cls];
	switch (cls) {
	case 1: { // volume : memes numero et nom que GetVolumeInformation
		x[0] = 0x1234abcd; x[1] = 14;
		memcpy(b + 8, x, 8);
		wchar16 label[8];
		u8_to_u16("BeretOS", 7, label, 8);
		uint32_t fit = n - 18 < 14 ? (n - 18) & ~1u : 14;
		memcpy(b + 18, label, fit);
		return done_io(io, fit < 14 ? 0x80000005 : 0, 18 + fit);
	}
	case 3: case 7: {
		uint64_t q[3] = {v.f_blocks * v.f_frsize / 4096, v.f_bavail * v.f_frsize / 4096, v.f_bfree * v.f_frsize / 4096};
		x[0] = 8; x[1] = 512;
		memcpy(b, q, cls == 3 ? 16 : 24);
		memcpy(b + (cls == 3 ? 16 : 24), x, 8);
		break;
	}
	case 4: // type de peripherique : disque, tube, console, nul
		x[0] = S_ISFIFO(st.st_mode) || S_ISSOCK(st.st_mode) || o->pipe ? 0x11 : isatty(o->fd) ? 0x50 : S_ISCHR(st.st_mode) ? 0x15 : 7;
		x[1] = x[0] == 7 ? 0x20 : 0;
		memcpy(b, x, 8);
		break;
	case 5: { // systeme de fichiers
		x[0] = 6; x[1] = 255; x[2] = 8;
		memcpy(b, x, 12);
		wchar16 fs[5];
		u8_to_u16("NTFS", 4, fs, 5);
		uint32_t fit = n - 12 < 8 ? (n - 12) & ~1u : 8;
		memcpy(b + 12, fs, fit);
		return done_io(io, fit < 8 ? 0x80000005 : 0, 12 + fit);
	}
	}
	return done_io(io, 0, len);
}
W(uint32_t, NtQuerySystemInformation, DWORD cls, uint8_t *b, DWORD n, DWORD *ret) {
	int cpus = sysconf(_SC_NPROCESSORS_ONLN);
	DWORD need;
	if (cls == 0) { // SYSTEM_BASIC_INFORMATION
		struct sysinfo si = {0};
		sysinfo(&si);
		uint32_t pages = (uint64_t)si.totalram * si.mem_unit / 4096;
		uint32_t head[8] = {0, 156250, 4096, pages, 1, pages, 0x10000, 0};
		uintptr_t tail[3] = {0x10000, (uintptr_t)(sizeof(void *) == 8 ? 0x7ffffffeffffull : 0x7ffeffffull), cpus >= (int)sizeof(void *) * 8 ? ~(uintptr_t)0 : ((uintptr_t)1 << cpus) - 1};
		size_t at = sizeof(void *) == 8 ? 32 : 28;
		need = sizeof(void *) == 8 ? 64 : 44;
		if (ret) *ret = need;
		if (n < need) return 0xc0000004;
		memset(b, 0, need);
		memcpy(b, head, 28);
		memcpy(b + at, tail, sizeof tail);
		b[at + sizeof tail] = cpus;
		return 0;
	}
	if (cls == 8) { // temps par processeur : repos, noyau (repos compris), utilisateur, DPC, interruptions
		need = cpus * 48;
		if (ret) *ret = need;
		if (n < need) return 0xc0000004;
		memset(b, 0, need);
		FILE *f = fopen("/proc/stat", "re");
		char line[256];
		uint64_t tick = 10000000 / sysconf(_SC_CLK_TCK);
		for (int k = 0; f && k < cpus && fgets(line, sizeof line, f);) {
			unsigned long long u = 0, nc = 0, s = 0, i = 0, w = 0, irq = 0, soft = 0;
			if (strncmp(line, "cpu", 3) || line[3] < '0' || line[3] > '9') continue;
			sscanf(line, "%*s %llu %llu %llu %llu %llu %llu %llu", &u, &nc, &s, &i, &w, &irq, &soft);
			uint64_t t[5] = {(i + w) * tick, (s + i + w + irq + soft) * tick, (u + nc) * tick, soft * tick, irq * tick};
			memcpy(b + 48 * k++, t, sizeof t);
		}
		if (f) fclose(f);
		return 0;
	}
	return 0xc0000003;
}
static int parent_of(int pid) {
	char p[64], line[512], *e;
	snprintf(p, sizeof p, "/proc/%d/stat", pid);
	FILE *f = fopen(p, "re");
	int ppid = 0;
	if (f && fgets(line, sizeof line, f) && (e = strrchr(line, ')'))) sscanf(e + 1, " %*c %d", &ppid);
	if (f) fclose(f);
	return ppid;
}
W(uint32_t, NtQueryInformationProcess, HANDLE h, DWORD cls, void *b, DWORD n, DWORD *ret) {
	int pid = getpid();
	if (h != (HANDLE)-1) {
		Obj *o = obj_get(h, H_PROCESS);
		if (!o) return 0xc0000008;
		pid = o->count;
	}
	if (cls == 0) { // PROCESS_BASIC_INFORMATION : code, PEB, affinite, priorite, identifiant, parent
		long cpus = sysconf(_SC_NPROCESSORS_ONLN);
		uintptr_t v[6] = {259, pid == getpid() ? (uintptr_t)peb : 0, cpus >= (long)sizeof(void *) * 8 ? ~(uintptr_t)0 : ((uintptr_t)1 << cpus) - 1, 8, pid, parent_of(pid)};
		if (ret) *ret = sizeof v;
		if (n < sizeof v) return 0xc0000004;
		memcpy(b, v, sizeof v);
		return 0;
	}
	if (cls == 26 && n >= sizeof(uintptr_t)) { // WOW64
		uintptr_t v = sizeof(void *) == 4;
		memcpy(b, &v, sizeof v);
		if (ret) *ret = sizeof v;
		return 0;
	}
	return 0xc0000003;
}
W(uint32_t, NtQueryKey, HANDLE key, DWORD cls, void *b, DWORD n, DWORD *ret) { (void)key; (void)cls; (void)b; (void)n; (void)ret; return 0xc00000bb; }

// --- sondage AFD : une demande attend des evenements sur un socket, la fin arrive au port de completion ---------------
typedef struct { HANDLE handle; uint32_t events, status; } AfdHandle;
typedef struct { win_i64 timeout; uint32_t n, exclusive; AfdHandle h[1]; } AfdPoll;
typedef struct Afd { Item it; struct Afd *next; HANDLE file, sock, event; void *ctx; NtIo *io; AfdPoll *out; uint32_t events; bool mute; } Afd;
static Afd *afds;
static bool listening(int fd) { int v = 0; socklen_t l = 4; return !getsockopt(fd, SOL_SOCKET, SO_ACCEPTCONN, &v, &l) && v; }
static bool connected(int fd) { struct sockaddr_storage a; socklen_t l = sizeof a; return !getpeername(fd, (void *)&a, &l); }
static short afd_want(Item *it) {
	Afd *a = (Afd *)it;
	if (a->mute) return 0;
	// un socket TCP ni connecte ni en ecoute se dit « raccroche » : rien avant connect (sauf un echec)
	int type = 0;
	socklen_t l = 4;
	if (!getsockopt(it->fd, SOL_SOCKET, SO_TYPE, &type, &l) && type == SOCK_STREAM && !listening(it->fd) && !connected(it->fd)) {
		struct pollfd p = {it->fd, POLLOUT, 0};
		if (poll(&p, 1, 0) > 0 && !(p.revents & POLLERR) && p.revents & POLLHUP) return 0;
	}
	uint32_t e = a->events;
	short w = (e & (1 | 0x80) ? POLLIN : 0) | (e & 2 ? POLLPRI : 0) | (e & (4 | 0x40) ? POLLOUT : 0) | (e & 8 ? POLLRDHUP : 0);
	return w ? w : POLLRDHUP;
}
static void afd_end(Afd *a, uint32_t status, uint32_t got) { // sous le verrou ; libere la demande
	for (Afd **p = &afds; *p; p = &(*p)->next) if (*p == a) { *p = a->next; break; }
	aio_del(&a->it);
	uint32_t bytes = 0;
	if (!status) {
		a->out->n = got ? 1 : 0;
		a->out->h[0] = (AfdHandle){a->sock, got, 0};
		bytes = sizeof(AfdPoll);
	}
	a->io->info = bytes;
	atomic_thread_fence(memory_order_seq_cst);
	a->io->status = status;
	Obj *o = obj_get(a->file, H_FILE);
	if ((uintptr_t)a->event & ~(uintptr_t)1) event_set((HANDLE)((uintptr_t)a->event & ~(uintptr_t)1), 1);
	if (o && o->port && a->ctx && !((uintptr_t)a->event & 1)) port_post(o->port, bytes, o->key, a->ctx, status);
	free(a);
	wake_all();
}
static uint32_t afd_events(Afd *a, short re) {
	uint32_t got = 0;
	bool up = connected(a->it.fd);
	if (re & POLLIN) got |= listening(a->it.fd) ? 0x80 : 1;
	if (re & POLLPRI) got |= 2;
	if (re & POLLOUT && !(re & POLLERR)) got |= 4 | 0x40;
	if (re & (POLLRDHUP | POLLHUP)) got |= 8;
	if (re & POLLERR) got |= up ? 0x10 : 0x100;
	return got & a->events;
}
static void afd_ready(Item *it, short re) {
	Afd *a = (Afd *)it;
	uint32_t got = afd_events(a, re);
	if (got) afd_end(a, 0, got);
	else a->mute = true, aio_poke(); // rien de demande : ne pas tourner sur le meme etat
}
// Annule les demandes d'une poignee AFD (io NULL : toutes) ; rend leur nombre.
int afd_cancel(HANDLE file, const void *io) {
	int n = 0;
	aio_lock();
	for (Afd *a = afds, *next; a; a = next) {
		next = a->next;
		if (a->file == file && (!io || a->io == io)) afd_end(a, 0xc0000120, 0), n++;
	}
	aio_unlock();
	return n;
}
void afd_closing(HANDLE h) { // fermeture d'un socket sonde, ou de la poignee AFD elle-meme
	aio_lock();
	for (Afd *a = afds, *next; a; a = next) {
		next = a->next;
		if (a->sock == h) afd_end(a, 0, 0x20); // LOCAL_CLOSE
		else if (a->file == h) afd_end(a, 0xc0000120, 0);
	}
	aio_unlock();
}
W(uint32_t, NtDeviceIoControlFile, HANDLE h, HANDLE ev, void *apc, void *ctx, NtIo *io, DWORD code, AfdPoll *in, DWORD ni, AfdPoll *out, DWORD no) {
	(void)apc;
	if (!obj_get(h, H_FILE)) return 0xc0000008;
	if (code != 0x12024) return done_io(io, 0xc0000010, 0); // STATUS_INVALID_DEVICE_REQUEST
	if (!io || !in || !out || ni < sizeof *in || no < sizeof *out || in->n != 1) return done_io(io, 0xc000000d, 0);
	int fd = handle_to_fd(in->h[0].handle);
	if (fd < 0) return done_io(io, 0xc0000008, 0);
	Afd *a = calloc(1, sizeof *a);
	a->it.fd = fd; a->it.want = afd_want; a->it.ready = afd_ready;
	a->file = h; a->sock = in->h[0].handle; a->event = ev; a->ctx = ctx; a->io = io; a->out = out; a->events = in->h[0].events;
	int64_t timeout = in->timeout;
	if ((uintptr_t)ev & ~(uintptr_t)1) event_set((HANDLE)((uintptr_t)ev & ~(uintptr_t)1), 0);
	io->status = 0x103;
	aio_lock();
	a->next = afds; afds = a;
	aio_add(&a->it);
	if (!timeout) { // sondage immediat
		struct pollfd p = {fd, afd_want(&a->it), 0};
		uint32_t got = p.events && poll(&p, 1, 0) > 0 ? afd_events(a, p.revents) : 0;
		afd_end(a, got ? 0 : 0x102, got);
	}
	aio_unlock();
	return 0x103;
}
W(uint32_t, NtCancelIoFileEx, HANDLE h, void *target, NtIo *io) {
	if (!obj_get(h, H_FILE)) return done_io(io, 0xc0000008, 0);
	int n = afd_cancel(h, target) + aio_cancel(h, target);
	return done_io(io, n ? 0 : 0xc0000225, 0);
}
