// Projections de fichiers, ports de completion (Go), listes chainees atomiques, et petites fonctions diverses.
#include "noyau.h"
#include "apc.h"
#include "aio.h"
#include <math.h>
#include <sched.h>
#include <sys/statvfs.h>
#include <time.h>
#include <ctype.h>

// --- CreateFileMapping ---------------------------------------------------------------
typedef struct { uint32_t prot; uint64_t size; } Map;
// Projection nommee : ses donnees sont un fichier de /dev/shm (ou le fichier du programme), partage entre programmes.
static HANDLE map_obj(int fd, uint32_t prot, uint64_t size) {
	HANDLE h;
	Obj *o = obj_new(H_MAPPING, &h);
	o->fd = fd;
	Map *m = malloc(sizeof *m);
	*m = (Map){prot, size};
	o->data = m;
	return h;
}
typedef struct { uint32_t magic, type; uint64_t size; uint32_t prot; } MapHead;
static HANDLE mapping_open(const char *name, bool create, int file, uint32_t prot, uint64_t size) {
	bool existed;
	char *path = NULL, data[420], target[4200] = "";
	int meta = shared_open(name, H_MAPPING, create, &existed, &path), fd = -1;
	if (meta < 0) return NULL;
	snprintf(data, sizeof data, "%s", path);
	char *s = strrchr(data, '/');
	s[1] = 'd';
	MapHead h;
	if (pread(meta, &h, sizeof h, 0) != sizeof h) goto fail;
	if (!existed) { // premier : les donnees
		h.size = size; h.prot = prot;
		if (pwrite(meta, &h, sizeof h, 0) != sizeof h) goto fail;
		unlink(data);
		if (file >= 0) { // fichier du programme : les autres l'atteignent par un lien
			char link[64];
			snprintf(link, sizeof link, "/proc/self/fd/%d", file);
			ssize_t n = readlink(link, target, sizeof target - 1);
			if (n < 0) goto fail;
			target[n] = 0;
			if (symlink(target, data)) goto fail;
			fd = fcntl(file, F_DUPFD_CLOEXEC, 3);
		} else {
			fd = open(data, O_RDWR | O_CREAT | O_EXCL | O_CLOEXEC, 0600);
			if (fd >= 0 && ftruncate(fd, size)) { close(fd); fd = -1; }
		}
	} else {
		if (file >= 0) close(file), file = -1;
		fd = open(data, O_RDWR | O_CLOEXEC);
		if (fd < 0) fd = open(data, O_RDONLY | O_CLOEXEC);
	}
	if (fd < 0) goto fail;
	HANDLE r = map_obj(fd, h.prot, h.size);
	Obj *o = obj_get(r, H_MAPPING);
	o->name_fd = meta; o->name_path = path;
	SETERR(existed ? 183 : 0);
	return r;
fail:
	shared_close(meta, path);
	free(path);
	SETERR(8);
	return NULL;
}
static HANDLE mapping(HANDLE file, DWORD prot, DWORD hi, DWORD lo, const char *name) {
	uint64_t size = (uint64_t)hi << 32 | lo;
	int f = -1;
	if (file != (HANDLE)-1) {
		f = handle_to_fd(file);
		struct stat st;
		if (f < 0 || fstat(f, &st)) return NULL;
		if (!size) size = st.st_size;
		else if (size > (uint64_t)st.st_size && ftruncate(f, size)) { set_errno_last(); return NULL; }
	}
	if (!size) { SETERR(f >= 0 ? 1006 : 87); return NULL; }
	if (name) return mapping_open(name, true, f, prot, size);
	int fd = f >= 0 ? fcntl(f, F_DUPFD_CLOEXEC, 3) : memfd_create("projection", MFD_CLOEXEC); // anonyme : partagee entre les vues
	if (fd < 0 || (f < 0 && ftruncate(fd, size))) { if (fd >= 0) close(fd); SETERR(8); return NULL; }
	HANDLE h = map_obj(fd, prot, size);
	SETERR(0);
	return h;
}
W(HANDLE, CreateFileMappingW, HANDLE f, void *sa, DWORD prot, DWORD hi, DWORD lo, const wchar16 *name) { (void)sa; char *n = u8dup(name); HANDLE h = mapping(f, prot, hi, lo, n); free(n); return h; }
W(HANDLE, CreateFileMappingA, HANDLE f, void *sa, DWORD prot, DWORD hi, DWORD lo, const char *name) { (void)sa; return mapping(f, prot, hi, lo, name); }
W(HANDLE, OpenFileMappingA, DWORD a, BOOL i, const char *n) { (void)a; (void)i; if (!n) { SETERR(87); return NULL; } return mapping_open(n, false, -1, 0, 0); }
W(HANDLE, OpenFileMappingW, DWORD a, BOOL i, const wchar16 *name) { char *n = u8dup(name); HANDLE h = w_OpenFileMappingA(a, i, n); free(n); return h; }
W(void *, MapViewOfFileEx, HANDLE h, DWORD access, DWORD hi, DWORD lo, size_t size, void *addr) {
	Obj *o = obj_get(h, H_MAPPING);
	if (!o) return NULL;
	Map *m = o->data;
	uint64_t off = (uint64_t)hi << 32 | lo;
	if (off >= m->size) { SETERR(87); return NULL; }
	if (!size) size = m->size - off;
	int kind = access & 1 && (m->prot & 0xff) == 8 ? 1 : access & 2 ? 2 : 0; // copie privee, ecriture, lecture
	void *p = map_view(o->fd, kind, off, size);
	if (!p) set_errno_last();
	return p;
}
W(void *, MapViewOfFile, HANDLE h, DWORD access, DWORD hi, DWORD lo, size_t size) { return w_MapViewOfFileEx(h, access, hi, lo, size, NULL); }

// --- listes chainees atomiques (SLIST) ------------------------------------------------
typedef struct Entry { struct Entry *next; } Entry;
typedef struct { Entry *first; uintptr_t depth; } SList; // SLIST_HEADER : 16 ou 8 octets
static _Atomic int slk;
static void slock(void) { while (atomic_exchange(&slk, 1)) sched_yield(); }
W(Entry *, InterlockedPushEntrySList, SList *h, Entry *e) { slock(); Entry *o = h->first; e->next = o; h->first = e; h->depth++; slk = 0; return o; }
W(Entry *, InterlockedPopEntrySList, SList *h) { slock(); Entry *e = h->first; if (e) { h->first = e->next; h->depth--; } slk = 0; return e; }
W(Entry *, InterlockedFlushSList, SList *h) { slock(); Entry *e = h->first; h->first = NULL; h->depth = 0; slk = 0; return e; }
W(uint16_t, QueryDepthSList, SList *h) { return h->depth; }

// --- ports de completion ---------------------------------------------------------------
typedef struct { uintptr_t key; void *ov; uintptr_t status; DWORD bytes; } Entry4;
typedef struct { pthread_mutex_t m; pthread_cond_t c; Entry4 *q; int head, n, cap; } Port; // file circulaire qui grandit
static struct { HANDLE h; Port *p; } ports[32];
static Port *port_of(HANDLE h) { for (int i = 0; i < 32; i++) if (ports[i].h == h && h) return ports[i].p; SETERR(6); return NULL; }
W(HANDLE, CreateIoCompletionPort, HANDLE file, HANDLE port, uintptr_t key, DWORD n) {
	if (port) { // association : les operations terminees sur ce fichier y seront annoncees
		Obj *o = file == (HANDLE)-1 ? NULL : obj_get(file, H_FILE);
		if (o) { o->port = port; o->key = key; }
		if (!port_of(port)) return NULL;
		return port;
	}
	for (int i = 0; i < 32; i++) if (!ports[i].h) {
		Port *p = calloc(1, sizeof *p);
		pthread_condattr_t a;
		pthread_condattr_init(&a);
		pthread_condattr_setclock(&a, CLOCK_MONOTONIC);
		pthread_mutex_init(&p->m, NULL);
		pthread_cond_init(&p->c, &a);
		obj_new(H_TOKEN, &ports[i].h);
		ports[i].p = p;
		if (file != (HANDLE)-1) { Obj *o = obj_get(file, H_FILE); if (o) { o->port = ports[i].h; o->key = key; } }
		return ports[i].h;
	}
	SETERR(8);
	return NULL;
}
static bool port_push(Port *p, Entry4 e) {
	pthread_mutex_lock(&p->m);
	if (p->n == p->cap) {
		Entry4 *q = malloc((p->cap * 2 + 64) * sizeof *q);
		if (!q) { pthread_mutex_unlock(&p->m); return false; }
		for (int i = 0; i < p->n; i++) q[i] = p->q[(p->head + i) % p->cap];
		free(p->q);
		p->q = q; p->head = 0; p->cap = p->cap * 2 + 64;
	}
	p->q[(p->head + p->n++) % p->cap] = e;
	pthread_cond_signal(&p->c);
	pthread_mutex_unlock(&p->m);
	return true;
}
W(BOOL, PostQueuedCompletionStatus, HANDLE h, DWORD bytes, uintptr_t key, void *ov) {
	Port *p = port_of(h);
	return p && port_push(p, (Entry4){key, ov, 0, bytes});
}
void port_post(HANDLE h, uint32_t bytes, uintptr_t key, void *ov, uintptr_t status) {
	Port *p = port_of(h);
	if (p) port_push(p, (Entry4){key, ov, status, bytes});
}
void io_done(Obj *o, void *ov, uint32_t status, uint32_t bytes) {
	struct { uintptr_t status, high; uint32_t off, offh; HANDLE event; } *v = ov;
	if (!v) return;
	HANDLE ev = v->event, port = o ? o->port : NULL;
	uintptr_t key = o ? o->key : 0;
	v->high = bytes;
	atomic_thread_fence(memory_order_seq_cst);
	v->status = status;
	if (ev) event_set((HANDLE)((uintptr_t)ev & ~(uintptr_t)1), 1);
	if (port && !((uintptr_t)ev & 1)) port_post(port, bytes, key, ov, status);
	wake_all();
}
static int port_wait(Port *p, Entry4 *out, int max, DWORD ms) {
	struct timespec t;
	clock_gettime(CLOCK_MONOTONIC, &t);
	t.tv_sec += ms / 1000; t.tv_nsec += ms % 1000 * 1000000l;
	if (t.tv_nsec >= 1000000000) { t.tv_sec++; t.tv_nsec -= 1000000000; }
	pthread_mutex_lock(&p->m);
	while (!p->n && ms) {
		if (ms == ~0u) pthread_cond_wait(&p->c, &p->m);
		else if (pthread_cond_timedwait(&p->c, &p->m, &t)) break;
	}
	int n = 0;
	while (p->n && n < max) { out[n++] = p->q[p->head]; p->head = (p->head + 1) % p->cap; p->n--; }
	pthread_mutex_unlock(&p->m);
	return n;
}
W(BOOL, GetQueuedCompletionStatus, HANDLE h, DWORD *bytes, uintptr_t *key, void **ov, DWORD ms) {
	Port *p = port_of(h);
	Entry4 e;
	if (!p) return 0;
	if (!port_wait(p, &e, 1, ms)) { *ov = NULL; SETERR(258); return 0; }
	*bytes = e.bytes; *key = e.key; *ov = e.ov;
	if (e.status) { SETERR(win_of_nt(e.status)); return 0; }
	return 1;
}
W(BOOL, GetQueuedCompletionStatusEx, HANDLE h, Entry4 *out, DWORD max, DWORD *n, DWORD ms, BOOL alertable) {
	Port *p = port_of(h);
	if (!p) return 0;
	if (!alertable) *n = port_wait(p, out, max, ms);
	else for (DWORD left = ms;; left -= left == ~0u ? 0 : left > 10 ? 10 : left) { // le port et les appels, par tranches
		*n = 0;
		if (apc_run()) { SETERR(0xc0); return 0; } // WAIT_IO_COMPLETION
		if ((*n = port_wait(p, out, max, left > 10 ? 10 : left)) || !left) break;
	}
	if (!*n) { SETERR(258); return 0; }
	return 1;
}

// --- appels ntdll utilises par Rust ------------------------------------------------------
typedef struct { uintptr_t status, info; } Io;
static long nt_rw(HANDLE h, HANDLE event, void *apc, void *ctx, Io *io, void *b, DWORD n, int64_t *off, bool wr) {
	int fd = handle_to_fd(h);
	if (fd < 0) return 0xc0000008;
	ssize_t r = off && *off >= 0 ? (wr ? pwrite(fd, b, n, *off) : pread(fd, b, n, *off)) : -1;
	if (r < 0 && (!off || *off < 0 || errno == ESPIPE)) r = wr ? write(fd, b, n) : read(fd, b, n);
	long s = r < 0 ? (errno == EPIPE || errno == ECONNRESET ? 0xc000014b : 0xc0000001) : !r && n && !wr ? (fd_is_pipe(fd) ? 0xc000014b : 0xc0000011) : 0; // fin de fichier ou de tube
	io->status = (uint32_t)s; io->info = r < 0 ? 0 : r;
	return s;
}
W(long, NtReadFile, HANDLE h, HANDLE ev, void *apc, void *ctx, Io *io, void *b, DWORD n, int64_t *off, DWORD *key) { return nt_rw(h, ev, apc, ctx, io, b, n, off, false); }
W(long, NtWriteFile, HANDLE h, HANDLE ev, void *apc, void *ctx, Io *io, void *b, DWORD n, int64_t *off, DWORD *key) { return nt_rw(h, ev, apc, ctx, io, b, n, off, true); }

// --- ce que la passerelle refuse proprement (le programme recoit une erreur normale) -------
static BOOL no(void) { SETERR(50); return 0; } // ERROR_NOT_SUPPORTED
W(BOOL, CancelIo, HANDLE h) { Obj *o = obj_get(h, H_FILE); if (!o) return 0; dir_watch_cancel(o); aio_cancel(h, NULL); afd_cancel(h, NULL); return 1; }
W(BOOL, CancelIoEx, HANDLE h, void *ov) { Obj *o = obj_get(h, H_FILE); if (o && (dir_watch_cancel(o) | (aio_cancel(h, ov) > 0) | (afd_cancel(h, ov) > 0))) return 1; SETERR(1168); return 0; }
W(BOOL, SetFileCompletionNotificationModes, HANDLE h, uint8_t modes) { Obj *o = obj_get(h, H_FILE); if (!o) return 0; o->skip_sync = modes & 1; return 1; }
W(BOOL, CancelSynchronousIo, HANDLE h) { SETERR(1168); return 0; }
W(BOOL, GetThreadContext, HANDLE h, void *c) { return no(); }
W(BOOL, SetThreadContext, HANDLE h, const void *c) { return no(); }
W(BOOL, GetCommState, HANDLE h, void *d) { return no(); }
W(BOOL, SetCommState, HANDLE h, void *d) { return no(); }
W(BOOL, SetCommTimeouts, HANDLE h, void *d) { return no(); }
W(BOOL, SetCommBreak, HANDLE h) { return no(); }
W(BOOL, ClearCommBreak, HANDLE h) { return no(); }

W(BOOL, InitializeProcThreadAttributeList, void *l, DWORD n, DWORD f, size_t *size) { if (!l) { *size = 64; SETERR(122); return 0; } return 1; }
W(BOOL, UpdateProcThreadAttribute, void *l, DWORD f, size_t a, void *v, size_t n, void *p, size_t *r) { return 1; }
W(void, DeleteProcThreadAttributeList, void *l) {}
W(BOOL, GetUserProfileDirectoryW, HANDLE t, wchar16 *b, DWORD *n) { uint32_t need = out_w("C:\\Users\\beret", b, *n); BOOL ok = need < *n; *n = need + 1; return ok; }
W(BOOL, GetProfilesDirectoryW, wchar16 *b, DWORD *n) { uint32_t need = out_w("C:\\Users", b, *n); BOOL ok = need < *n; *n = need + 1; return ok; }
W(long, WerSetFlags, DWORD f) { return 0; }
W(long, WerGetFlags, HANDLE h, DWORD *f) { *f = 0; return 0; }
W(BOOL, SetProcessPriorityBoost, HANDLE h, BOOL b) { return 1; }
W(BOOL, SetProcessAffinityMask, HANDLE h, size_t m) { return 1; }
W(BOOL, AreFileApisANSI, void) { return 1; }
W(void, SetFileApisToOEM, void) {}
W(void, SetFileApisToANSI, void) {}
W(BOOL, GetDiskFreeSpaceA, const char *n, DWORD *spc, DWORD *bps, DWORD *fr, DWORD *tot) {
	char p[4096];
	if (n) win2lin(n, p, sizeof p); else strcpy(p, ".");
	struct statvfs s;
	if (statvfs(p, &s)) return 0;
	*spc = 8; *bps = 512; *fr = s.f_bavail * s.f_frsize / 4096; *tot = s.f_blocks * s.f_frsize / 4096;
	return 1;
}
static CRTAPI size_t c_mbsrtowcs(wchar16 *d, const char **s, size_t n, void *st) {
	if (!d) return u8_to_u16(*s, -1, NULL, 0);
	int r = u8_to_u16(*s, -1, d, n);
	if ((size_t)r < n) { d[r] = 0; *s = NULL; }
	return r;
}
EXPORT("mbsrtowcs", c_mbsrtowcs)
static CRTAPI size_t c_mbrlen(const char *s, size_t n, void *st) { if (!s || !*s) return 0; uint8_t c = *s; size_t k = c < 0x80 ? 1 : c >= 0xf0 ? 4 : c >= 0xe0 ? 3 : 2; return k <= n ? k : (size_t)-2; }
EXPORT("mbrlen", c_mbrlen)
#define BESSEL(n) static CRTAPI double c_##n(double x) { return n(x); } EXPORT("_" #n, c_##n)
BESSEL(j0) BESSEL(j1) BESSEL(y0) BESSEL(y1)
static CRTAPI double c_jn(int n, double x) { return jn(n, x); }
static CRTAPI double c_yn(int n, double x) { return yn(n, x); }
EXPORT("_jn", c_jn)
EXPORT("_yn", c_yn)

// --- shlwapi : chemins ------------------------------------------------------------------
W(BOOL, PathIsRelativeA, const char *p) { return !(p[0] == '\\' || p[0] == '/' || (p[0] && p[1] == ':')); }
W(BOOL, PathIsRelativeW, const wchar16 *p) { return !(p[0] == '\\' || p[0] == '/' || (p[0] && p[1] == ':')); }
W(BOOL, PathFileExistsW, const wchar16 *p) { char l[4096]; w2lin(p, l, sizeof l); return !access(l, F_OK); }
W(BOOL, PathFileExistsA, const char *p) { char l[4096]; win2lin(p, l, sizeof l); return !access(l, F_OK); }
W(BOOL, PathIsDirectoryW, const wchar16 *p) { char l[4096]; w2lin(p, l, sizeof l); struct stat s; return !stat(l, &s) && S_ISDIR(s.st_mode) ? 0x10 : 0; }
W(wchar16 *, PathFindFileNameW, const wchar16 *p) { const wchar16 *r = p; for (; *p; p++) if ((*p == '\\' || *p == '/' || *p == ':') && p[1] && p[1] != '\\' && p[1] != '/') r = p + 1; return (wchar16 *)r; }
W(char *, PathFindFileNameA, const char *p) { const char *r = p; for (; *p; p++) if ((*p == '\\' || *p == '/' || *p == ':') && p[1] && p[1] != '\\' && p[1] != '/') r = p + 1; return (char *)r; }
W(wchar16 *, PathFindExtensionW, const wchar16 *p) { const wchar16 *d = NULL; for (; *p; p++) { if (*p == '.') d = p; else if (*p == '\\' || *p == ' ') d = NULL; } return (wchar16 *)(d ? d : p); }
W(char *, PathFindExtensionA, const char *p) { const char *d = NULL; for (; *p; p++) { if (*p == '.') d = p; else if (*p == '\\' || *p == ' ') d = NULL; } return (char *)(d ? d : p); }
W(BOOL, PathRemoveFileSpecW, wchar16 *p) { wchar16 *c = NULL, *q = p; for (; *q; q++) if (*q == '\\' || *q == '/') c = q; if (!c) c = p; BOOL r = *c != 0; if (c == p + 2 && p[1] == ':') c++; *c = 0; return r; }
W(BOOL, PathAppendW, wchar16 *p, const wchar16 *more) { size_t n = wlen(p), m = wlen(more); if (n + m + 2 > 260) return 0; if (n && p[n - 1] != '\\') p[n++] = '\\'; while (*more == '\\') more++; memcpy(p + n, more, wlen(more) * 2 + 2); return 1; }
W(wchar16 *, PathCombineW, wchar16 *d, const wchar16 *a, const wchar16 *b) { wchar16 t[520]; size_t n = a ? wlen(a) : 0; if (n > 259) return NULL; if (b && (b[0] == '\\' || (b[0] && b[1] == ':'))) n = 0; else if (n) { memcpy(t, a, n * 2); if (t[n - 1] != '\\') t[n++] = '\\'; } size_t m = b ? wlen(b) : 0; if (n + m >= 260) return NULL; memcpy(t + n, b, m * 2); t[n + m] = 0; memcpy(d, t, (n + m + 1) * 2); return d; }
W(wchar16 **, CommandLineToArgvW, const wchar16 *cmd, int *argc) {
	size_t n = wlen(cmd);
	wchar16 **v = heap_alloc((n / 2 + 2) * 8 + (n + 1) * 2 + 16, true), *o = (wchar16 *)(v + n / 2 + 2);
	int c = 0;
	for (const wchar16 *p = cmd; *p;) {
		while (*p == ' ' || *p == '\t') p++;
		if (!*p) break;
		v[c++] = o;
		bool q = false;
		while (*p && (q || (*p != ' ' && *p != '\t'))) {
			int bs = 0;
			while (*p == '\\') { p++; bs++; }
			if (*p == '"') { for (int i = 0; i < bs / 2; i++) *o++ = '\\'; if (bs & 1) *o++ = '"'; else q = !q; p++; }
			else { for (int i = 0; i < bs; i++) *o++ = '\\'; if (*p && (q || (*p != ' ' && *p != '\t'))) *o++ = *p++; }
		}
		if (*p) p++;
		*o++ = 0;
	}
	*argc = c;
	return v;
}


// --- petites fonctions demandees par curl -------------------------------------------------
static CRTAPI int c_getch(void) { unsigned char c; return read(0, &c, 1) == 1 ? c : -1; }
EXPORT("_getch", c_getch)
// _findfirst de msvcrt, sur FindFirstFileA
HANDLE WINAPI w_FindFirstFileA(const char *pat, void *data);
BOOL WINAPI w_FindNextFileA(HANDLE h, void *data);
BOOL WINAPI w_FindClose(HANDLE h);
typedef struct { uint32_t attr; uint32_t ct[2], at[2], wt[2]; uint32_t hi, lo, r0, r1; char name[260], alt[14]; } FindA;
typedef struct { uint32_t attrib; int64_t create, access, write; uint32_t size; char name[260]; } Found;
static int64_t unix_of(const uint32_t *ft) { return (int64_t)(((uint64_t)ft[1] << 32 | ft[0]) / 10000000) - 11644473600ll; }
static void conv(const FindA *a, Found *f) { f->attrib = a->attr; f->create = unix_of(a->ct); f->access = unix_of(a->at); f->write = unix_of(a->wt); f->size = a->lo; memcpy(f->name, a->name, 260); }
static CRTAPI intptr_t c_findfirst(const char *pat, Found *f) { FindA a; HANDLE h = w_FindFirstFileA(pat, &a); if (h == (HANDLE)-1) return -1; conv(&a, f); return (intptr_t)h; }
static CRTAPI int c_findnext(intptr_t h, Found *f) { FindA a; if (!w_FindNextFileA((HANDLE)h, &a)) return -1; conv(&a, f); return 0; }
static CRTAPI int c_findclose(intptr_t h) { return w_FindClose((HANDLE)h) ? 0 : -1; }
EXPORT("_findfirst64i32", c_findfirst)
EXPORT("_findnext64i32", c_findnext)
EXPORT("_findclose", c_findclose)

WINAPI BOOL w_IsUserAnAdmin(void);
ALIAS_AS("shell32#680", w_IsUserAnAdmin)
// user32, sans conversion (comme CharToOemA de ui.c) ; demandes par zip2exe.
W(BOOL, OemToCharBuffA, const char *s, char *d, DWORD n) { if (s != d) memmove(d, s, n); return 1; }
W(BOOL, CharToOemBuffA, const char *s, char *d, DWORD n) { if (s != d) memmove(d, s, n); return 1; }

// Message d'une exception Delphi (objet Exception, son texte suit la table des methodes). Lu a travers un tube : une adresse fausse ne fait pas de degat.
static bool copie_sure(void *o, uintptr_t from, size_t n) {
	int p[2];
	if (from < 0x10000 || n > 4096 || pipe2(p, O_CLOEXEC)) return false;
	bool ok = write(p[1], (const void *)from, n) == (ssize_t)n && read(p[0], o, n) == (ssize_t)n;
	close(p[0]);
	close(p[1]);
	return ok;
}
bool delphi_message(uint32_t code, uintptr_t objet, char *out, int cap) {
	uintptr_t s;
	int32_t n;
	wchar16 t[200];
	if (code != 0x0eedfade || !copie_sure(&s, objet + sizeof s, sizeof s) || !copie_sure(&n, s - 4, 4) || n < 1) return false;
	n = n > 199 ? 199 : n;
	if (!copie_sure(t, s, n * 2)) return false;
	out[u16_to_u8(t, n, out, cap - 1)] = 0;
	return true;
}
