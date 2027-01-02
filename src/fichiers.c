// kernel32 : poignees, fichiers, repertoires, recherche, console.
#include "noyau.h"
#include "aio.h"
#include <sys/socket.h>
#include <dirent.h>
#include <fnmatch.h>
#include <poll.h>
#include <stddef.h>
#include <sys/file.h>
#include <sys/ioctl.h>
#include <sys/statvfs.h>
#include <sys/syscall.h>
#include <termios.h>
#include <time.h>

// --- poignees ----------------------------------------------------------------------
#define NH 8192
static Obj *handles[NH];
static pthread_mutex_t hl = PTHREAD_MUTEX_INITIALIZER;
static HANDLE put(Obj *o) {
	pthread_mutex_lock(&hl);
	static int next = 1;
	for (int i = 0; i < NH - 1; i++) {
		int k = 1 + (next - 1 + i) % (NH - 1);
		if (!handles[k]) { handles[k] = o; next = k + 1; o->refs++; pthread_mutex_unlock(&hl); return (HANDLE)(uintptr_t)(k * 4); }
	}
	pthread_mutex_unlock(&hl);
	return NULL;
}
Obj *obj_new(int type, HANDLE *h) {
	Obj *o = calloc(1, sizeof *o);
	o->type = type; o->fd = -1; o->name_fd = -1; o->st = &o->local;
	*h = put(o);
	return o;
}
Obj *obj_get(HANDLE h, int type) {
	uintptr_t v = (uintptr_t)h;
	if (v & 3 || v / 4 >= NH || !v) { SETERR(6); return NULL; }
	Obj *o = handles[v / 4];
	if (!o || (type && o->type != type)) { SETERR(6); return NULL; }
	return o;
}
static void obj_drop(Obj *o) {
	if (--o->refs > 0) return;
	if (o->pipe) pipe_close(o);
	if (o->type == H_FILE || o->type == H_MAPPING || o->type == H_DIR) {
		if (o->type == H_FILE && o->data) dir_watch_close(o);
		if (o->delete_on_close && o->data) remove(o->data);
		if (o->fd > 2) close(o->fd);
		if (o->autre > 0) close(o->autre - 1);
		free(o->data);
	} else if (o->type == H_FIND) { if (o->data) closedir(o->data); }
	else if (o->type == H_CHANGE) change_free(o->data);
	else if (o->type == H_SNAP) snap_free(o->data);
	else if (o->type == H_JOB) { extern void job_free(void *); job_free(o->data); }
	if (o->st != &o->local) munmap((char *)o->st - ((uintptr_t)o->st & 4095), 4096);
	if (o->name_fd >= 0) { shared_close(o->name_fd, o->name_path); free(o->name_path); }
	free(o);
}
BOOL obj_close(HANDLE h) {
	uintptr_t v = (uintptr_t)h;
	if (v && !(v & 3) && v / 4 < NH && handles[v / 4] && handles[v / 4]->type == H_FILE) afd_closing(h), aio_cancel(h, NULL); // avant le verrou des poignees
	pthread_mutex_lock(&hl);
	Obj *o = v && !(v & 3) && v / 4 < NH ? handles[v / 4] : NULL;
	if (o) { handles[v / 4] = NULL; obj_drop(o); }
	pthread_mutex_unlock(&hl);
	if (!o) SETERR(6);
	return o != NULL;
}
void obj_lache(Obj *o) { pthread_mutex_lock(&hl); obj_drop(o); pthread_mutex_unlock(&hl); }
W(BOOL, CloseHandle, HANDLE h) { return (intptr_t)h < 0 ? 1 : obj_close(h); }
W(BOOL, DuplicateHandle, HANDLE sp, HANDLE h, HANDLE tp, HANDLE *out, DWORD access, BOOL inherit, DWORD opt) {
	(void)sp; (void)tp; (void)access; (void)inherit;
	Obj *o = NULL;
	if (h == (HANDLE)-2) { // fil courant : une vraie poignee
		extern Obj *current_thread_obj(void);
		o = current_thread_obj();
	} else if (h == (HANDLE)-1) { o = obj_new(H_PROCESS, out); o->count = getpid(); return 1; }
	else o = obj_get(h, 0);
	if (!o) return 0;
	if (out) *out = put(o);
	if (opt & 1) obj_close(h);
	return 1;
}
W(BOOL, GetHandleInformation, HANDLE h, DWORD *f) { if (!obj_get(h, 0)) return 0; *f = 0; return 1; }
W(BOOL, SetHandleInformation, HANDLE h, DWORD mask, DWORD f) {
	Obj *o = obj_get(h, 0);
	if (!o) return 0;
	if (o->fd >= 0 && mask & 1) fcntl(o->fd, F_SETFD, f & 1 ? 0 : FD_CLOEXEC);
	return 1;
}
HANDLE handle_fd(int fd, uint32_t access) {
	HANDLE h;
	Obj *o = obj_new(H_FILE, &h);
	o->fd = fd; o->access = access;
	return h;
}
int handle_to_fd(HANDLE h) { Obj *o = obj_get(h, H_FILE); return o ? o->fd : -1; }
static HANDLE std_h[3];
W(HANDLE, GetStdHandle, DWORD n) {
	int i = -10 - (int)n;
	if (i < 0 || i > 2) { SETERR(6); return (HANDLE)-1; }
	if (!std_h[i]) std_h[i] = handle_fd(i, i ? 0x40000000 : 0x80000000);
	return std_h[i];
}
W(BOOL, SetStdHandle, DWORD n, HANDLE h) { int i = -10 - (int)n; if (i < 0 || i > 2) return 0; std_h[i] = h; return 1; }

// --- fichiers -----------------------------------------------------------------------
uint64_t filetime_of(int64_t sec, long nsec) { return (uint64_t)(sec + 11644473600ll) * 10000000ull + nsec / 100; }
static struct timespec timespec_of(uint64_t ft) { return (struct timespec){(time_t)(ft / 10000000) - 11644473600ll, ft % 10000000 * 100}; }
// « vu » : resultat du stat deja fait par win2lin_stat, ou NULL s'il n'y a rien a ce nom
static HANDLE open_lin(const char *path, const struct stat *vu, DWORD access, DWORD creation, DWORD flags) {
	int f = access & 0x40000000 || access & 0x10000000 || access & 0x6 ? (access & 0x80000001 || access & 0x10000000 ? O_RDWR : O_WRONLY) : O_RDONLY;
	if (access & 4 && !(access & 2) && !(access & 0x40000000)) f |= O_APPEND;
	struct stat st;
	bool existed = vu != NULL;
	switch (creation) {
	case 1: f |= O_CREAT | O_EXCL; break;          // CREATE_NEW
	case 2: f |= O_CREAT | O_TRUNC; break;         // CREATE_ALWAYS
	case 4: f |= O_CREAT; break;                   // OPEN_ALWAYS
	case 5: f |= O_TRUNC; break;                   // TRUNCATE_EXISTING
	}
	if (flags & 0x80000000) f |= O_SYNC;
	if (existed && S_ISDIR(vu->st_mode)) {
		if (!(flags & 0x02000000)) { SETERR(5); return (HANDLE)-1; }
		f = O_RDONLY | O_DIRECTORY;
	}
	int fd = open(path, f | O_CLOEXEC, 0644);
	if (fd < 0 && f & O_RDWR && (errno == EACCES || errno == EROFS) && !(f & (O_CREAT | O_TRUNC))) fd = open(path, O_RDONLY | O_CLOEXEC);
	if (fd < 0) {
		set_errno_last();
		if (errno == EEXIST) SETERR(80);
		if (errno == ENOENT) { // dossier absent ou fichier absent
			char p[4096];
			snprintf(p, sizeof p, "%s", path);
			char *s = strrchr(p, '/');
			if (s && s != p) { *s = 0; if (access && stat(p, &st)) SETERR(3); }
		}
		return (HANDLE)-1;
	}
	HANDLE h = handle_fd(fd, access);
	Obj *o = obj_get(h, H_FILE);
	o->data = strdup(path);
	o->delete_on_close = flags & 0x04000000;
	o->flags = flags;
	SETERR(existed && (creation == 2 || creation == 4) ? 183 : 0);
	return h;
}
static HANDLE pipe_flags(HANDLE t, DWORD flags) { // FILE_FLAG_OVERLAPPED, que NtQueryInformationFile redira
	if (t != (HANDLE)-1) obj_get(t, H_FILE)->flags |= flags & 0x40000000;
	return t;
}
W(HANDLE, CreateFileW, const wchar16 *name, DWORD access, DWORD share, void *sa, DWORD creation, DWORD flags, HANDLE tmpl) {
	(void)share; (void)sa; (void)tmpl;
	char p[4096];
	char *u = u8dup(name);
	HANDLE t = pipe_open(u, access);
	free(u);
	if (t) return pipe_flags(t, flags);
	struct stat st;
	bool existe = !w2lin_stat(name, p, sizeof p, &st);
	return open_lin(p, existe ? &st : NULL, access, creation, flags);
}
W(HANDLE, CreateFileA, const char *name, DWORD access, DWORD share, void *sa, DWORD creation, DWORD flags, HANDLE tmpl) {
	(void)share; (void)sa; (void)tmpl;
	char p[4096];
	HANDLE t = pipe_open(name, access);
	if (t) return pipe_flags(t, flags);
	struct stat st;
	bool existe = !win2lin_stat(name, p, sizeof p, &st);
	return open_lin(p, existe ? &st : NULL, access, creation, flags);
}
W(HANDLE, CreateFile2, const wchar16 *name, DWORD access, DWORD share, DWORD creation, void *ex) { (void)ex; return w_CreateFileW(name, access, share, 0, creation, 0, 0); }
typedef struct { uintptr_t internal, high; uint32_t off, offh; HANDLE event; } Overlapped;
DWORD WINAPI w_WaitForSingleObject(HANDLE h, DWORD ms);
bool fd_is_pipe(int fd) { // tube anonyme, ou prise locale heritee d'un tube de ntdll
	struct stat st;
	int dom = 0;
	socklen_t l = sizeof dom;
	if (fstat(fd, &st)) return false;
	return S_ISFIFO(st.st_mode) || (S_ISSOCK(st.st_mode) && !getsockopt(fd, SOL_SOCKET, SO_DOMAIN, &dom, &l) && dom == AF_UNIX);
}
static BOOL rw(HANDLE h, void *b, DWORD n, DWORD *done, Overlapped *ov, bool wr) {
	int fd = handle_to_fd(h);
	if (done) *done = 0;
	if (fd < 0) return 0;
	ssize_t r;
	Obj *f = obj_get(h, H_FILE);
	if (f && f->pipe) return pipe_rw(h, b, n, done, ov, wr);
	if (!n && !wr && !ov && fd_is_pipe(fd)) { // lecture vide d'un tube (libuv) : attend des octets
		struct pollfd p = {fd, POLLIN, 0};
		int c = 0;
		while (poll(&p, 1, -1) < 0 && errno == EINTR) {}
		if (p.revents & POLLHUP && (ioctl(fd, FIONREAD, &c) || !c)) { SETERR(109); return 0; }
		return 1;
	}
	struct stat kind;
	if (ov && !fstat(fd, &kind) && S_ISSOCK(kind.st_mode)) return net_rw(h, fd, b, n, done, ov, wr);
	if (ov) {
		off_t at = ov->off | (uint64_t)ov->offh << 32;
		r = wr ? pwrite(fd, b, n, at) : pread(fd, b, n, at);
		if (r < 0 && errno == ESPIPE) r = wr ? write(fd, b, n) : read(fd, b, n);
	} else if (wr) {
		size_t o = 0;
		do { r = write(fd, (char *)b + o, n - o); if (r > 0) o += r; } while ((r > 0 && o < n) || (r < 0 && errno == EINTR));
		if (o) r = o;
	} else do r = read(fd, b, n); while (r < 0 && errno == EINTR);
	if (r < 0) { set_errno_last(); if (errno == EPIPE) SETERR(232); return 0; }
	if (done) *done = r;
	if (ov) {
		ov->internal = 0; ov->high = r;
		if (ov->event) event_set((HANDLE)((uintptr_t)ov->event & ~(uintptr_t)1), 1);
		if (!wr && !r && n) { SETERR(38); return 0; }
		Obj *o = obj_get(h, H_FILE); // fichier associe a un port de completion
		if (o && o->port && !((uintptr_t)ov->event & 1)) port_post(o->port, r, o->key, ov, 0);
	}
	if (!wr && !r && n && fd_is_pipe(fd)) { SETERR(109); return 0; }
	return 1;
}
W(BOOL, ReadFile, HANDLE h, void *b, DWORD n, DWORD *done, Overlapped *ov) { return rw(h, b, n, done, ov, false); }
W(BOOL, WriteFile, HANDLE h, void *b, DWORD n, DWORD *done, Overlapped *ov) { return rw(h, b, n, done, ov, true); }
W(BOOL, GetOverlappedResult, HANDLE h, Overlapped *ov, DWORD *n, BOOL wait) {
	(void)h;
	while (*(volatile uintptr_t *)&ov->internal == 0x103) {
		if (!wait) { SETERR(996); return 0; }
		HANDLE ev = (HANDLE)((uintptr_t)ov->event & ~(uintptr_t)1);
		if (ev) w_WaitForSingleObject(ev, 10); else usleep(1000);
	}
	*n = ov->high;
	if (ov->internal) { SETERR(win_of_nt(ov->internal)); return 0; }
	return 1;
}
W(BOOL, FlushFileBuffers, HANDLE h) { Obj *o = obj_get(h, H_FILE); if (o && o->pipe) { pipe_flush(h); return 1; } int fd = handle_to_fd(h); if (fd < 0) return 0; fsync(fd); return 1; }
W(BOOL, SetFilePointerEx, HANDLE h, int64_t off, int64_t *pos, DWORD how) {
	int fd = handle_to_fd(h);
	if (fd < 0 || how > 2) return 0;
	off_t r = lseek(fd, off, how);
	if (r < 0) { SETERR(131); return 0; }
	if (pos) *pos = r;
	return 1;
}
W(DWORD, SetFilePointer, HANDLE h, int32_t lo, int32_t *hi, DWORD how) {
	int64_t off = hi ? (int64_t)((uint64_t)(uint32_t)*hi << 32 | (uint32_t)lo) : lo, pos;
	if (!w_SetFilePointerEx(h, off, &pos, how)) return ~0u;
	if (hi) *hi = pos >> 32;
	SETERR(0);
	return pos;
}
W(BOOL, SetEndOfFile, HANDLE h) { int fd = handle_to_fd(h); if (fd < 0 || ftruncate(fd, lseek(fd, 0, SEEK_CUR))) return 0; return 1; }
W(BOOL, GetFileSizeEx, HANDLE h, int64_t *n) {
	struct stat st;
	int fd = handle_to_fd(h), c = 0;
	if (fd < 0 || fstat(fd, &st)) return 0;
	if (S_ISFIFO(st.st_mode) && !ioctl(fd, FIONREAD, &c)) st.st_size = c;
	*n = st.st_size;
	return 1;
}
W(DWORD, GetFileSize, HANDLE h, DWORD *hi) { int64_t n; if (!w_GetFileSizeEx(h, &n)) return ~0u; if (hi) *hi = n >> 32; SETERR(0); return n; }
W(DWORD, GetFileType, HANDLE h) {
	struct stat st;
	int fd = handle_to_fd(h);
	if (fd < 0 || fstat(fd, &st)) return 0;
	SETERR(0);
	return S_ISCHR(st.st_mode) ? 2 : S_ISFIFO(st.st_mode) || S_ISSOCK(st.st_mode) ? 3 : 1;
}
static uint32_t attrs(const struct stat *st, const char *name) {
	uint32_t a = S_ISDIR(st->st_mode) ? 0x10 : 0x20;
	if (!(st->st_mode & 0200)) a |= 1;
	const char *s = strrchr(name, '/');
	s = s ? s + 1 : name;
	if (s[0] == '.' && s[1] && strcmp(s, "..")) a |= 2;
	return a;
}
static DWORD attr_lin(int r, const struct stat *st, const char *p) { if (r) { set_errno_last(); return ~0u; } return attrs(st, p); }
W(DWORD, GetFileAttributesW, const wchar16 *n) { char p[4096]; struct stat st; int r = w2lin_stat(n, p, sizeof p, &st); return attr_lin(r, &st, p); }
W(DWORD, GetFileAttributesA, const char *n) { char p[4096]; struct stat st; int r = win2lin_stat(n, p, sizeof p, &st); return attr_lin(r, &st, p); }
typedef struct { uint32_t attr; uint32_t ct[2], at[2], wt[2]; uint32_t hi, lo; } FileData;
static void times(uint32_t *ct, uint32_t *at, uint32_t *wt, const struct stat *st) {
	uint64_t c = filetime_of(st->st_ctim.tv_sec, st->st_ctim.tv_nsec), a = filetime_of(st->st_atim.tv_sec, st->st_atim.tv_nsec), m = filetime_of(st->st_mtim.tv_sec, st->st_mtim.tv_nsec);
	if (ct) memcpy(ct, &c, 8);
	if (at) memcpy(at, &a, 8);
	if (wt) memcpy(wt, &m, 8);
}
static BOOL attr_ex(int r, const struct stat *st, const char *p, FileData *d) {
	if (r) { set_errno_last(); return 0; }
	d->attr = attrs(st, p);
	times(d->ct, d->at, d->wt, st);
	d->hi = (uint64_t)st->st_size >> 32; d->lo = st->st_size;
	return 1;
}
W(BOOL, GetFileAttributesExW, const wchar16 *n, int k, FileData *d) { (void)k; char p[4096]; struct stat st; int r = w2lin_stat(n, p, sizeof p, &st); return attr_ex(r, &st, p, d); }
W(BOOL, GetFileAttributesExA, const char *n, int k, FileData *d) { (void)k; char p[4096]; struct stat st; int r = win2lin_stat(n, p, sizeof p, &st); return attr_ex(r, &st, p, d); }
static BOOL set_attr(const char *p, DWORD a) {
	struct stat st;
	if (stat(p, &st)) { set_errno_last(); return 0; }
	if (!S_ISDIR(st.st_mode)) chmod(p, a & 1 ? st.st_mode & ~0222 : st.st_mode | 0200);
	return 1;
}
W(BOOL, SetFileAttributesW, const wchar16 *n, DWORD a) { char p[4096]; w2lin(n, p, sizeof p); return set_attr(p, a); }
W(BOOL, SetFileAttributesA, const char *n, DWORD a) { char p[4096]; win2lin(n, p, sizeof p); return set_attr(p, a); }
W(BOOL, GetFileInformationByHandle, HANDLE h, uint32_t *d) {
	struct stat st;
	int fd = handle_to_fd(h);
	if (fd < 0 || fstat(fd, &st)) return 0;
	if (S_ISCHR(st.st_mode)) { SETERR(1); return 0; }
	Obj *o = obj_get(h, H_FILE);
	d[0] = attrs(&st, o->data ? o->data : "");
	if (S_ISFIFO(st.st_mode) || S_ISSOCK(st.st_mode)) { // comme Windows : fichier ordinaire, taille = octets en attente
		int c = 0;
		ioctl(fd, FIONREAD, &c);
		d[0] = 0x80; st.st_size = c; st.st_nlink = 1;
	}
	times(d + 1, d + 3, d + 5, &st);
	d[7] = st.st_dev; d[8] = (uint64_t)st.st_size >> 32; d[9] = st.st_size; d[10] = st.st_nlink; d[11] = (uint64_t)st.st_ino >> 32; d[12] = st.st_ino;
	return 1;
}
static BOOL info_ex(HANDLE h, int cls, uint8_t *b, DWORD n) {
	struct stat st;
	int fd = handle_to_fd(h);
	if (fd < 0 || fstat(fd, &st)) return 0;
	Obj *o = obj_get(h, H_FILE);
	memset(b, 0, n);
	uint32_t a = attrs(&st, o->data ? o->data : "");
	if (cls == 0 && n >= 40) { // FileBasicInfo
		times((uint32_t *)b, (uint32_t *)(b + 8), (uint32_t *)(b + 16), &st);
		memcpy(b + 24, b + 16, 8); memcpy(b + 32, &a, 4);
		return 1;
	}
	if (cls == 1 && n >= 24) { // FileStandardInfo
		int64_t al = st.st_blocks * 512, sz = st.st_size;
		memcpy(b, &al, 8); memcpy(b + 8, &sz, 8); memcpy(b + 16, &st.st_nlink, 4); b[21] = S_ISDIR(st.st_mode);
		return 1;
	}
	if (cls == 9 && n >= 8) { memcpy(b, &a, 4); return 1; } // FileAttributeTagInfo
	SETERR(87);
	return 0;
}
static BOOL set_info(HANDLE h, int cls, uint8_t *b, DWORD n) {
	Obj *o = obj_get(h, H_FILE);
	if (!o) return 0;
	if (cls == 4 && n >= 1) { // suppression ; un dossier doit etre vide
		struct stat st;
		if (b[0] && o->data && !lstat(o->data, &st) && S_ISDIR(st.st_mode)) {
			DIR *d = opendir(o->data);
			struct dirent *e;
			bool vide = true;
			while (d && vide && (e = readdir(d))) vide = !strcmp(e->d_name, ".") || !strcmp(e->d_name, "..");
			if (d) closedir(d);
			if (!vide) { SETERR(145); return 0; }
		}
		o->delete_on_close = b[0];
		return 1;
	}
	if (cls == 6 && n >= 8) return !ftruncate(o->fd, *(int64_t *)b);
	SETERR(87);
	return 0;
}
W(BOOL, GetFileTime, HANDLE h, uint32_t *ct, uint32_t *at, uint32_t *wt) {
	struct stat st;
	int fd = handle_to_fd(h);
	if (fd < 0 || fstat(fd, &st)) return 0;
	times(ct, at, wt, &st);
	return 1;
}
W(BOOL, SetFileTime, HANDLE h, const uint64_t *ct, const uint64_t *at, const uint64_t *wt) {
	(void)ct;
	struct timespec t[2] = {{0, UTIME_OMIT}, {0, UTIME_OMIT}};
	if (at && *at && *at != ~0ull) t[0] = timespec_of(*at);
	if (wt && *wt && *wt != ~0ull) t[1] = timespec_of(*wt);
	return !futimens(handle_to_fd(h), t);
}
static BOOL done(int r) { if (r) set_errno_last(); return !r; }
static BOOL del(const char *p) { struct stat st; if (!lstat(p, &st) && S_ISDIR(st.st_mode)) { SETERR(5); return 0; } return done(unlink(p)); }
W(BOOL, DeleteFileW, const wchar16 *n) { char p[4096]; w2lin(n, p, sizeof p); return del(p); }
W(BOOL, DeleteFileA, const char *n) { char p[4096]; win2lin(n, p, sizeof p); return del(p); }
static BOOL copy(const char *a, const char *b, bool fail) {
	int in = open(a, O_RDONLY | O_CLOEXEC);
	if (in < 0) { set_errno_last(); return 0; }
	struct stat st;
	fstat(in, &st);
	int out = open(b, O_WRONLY | O_CREAT | O_CLOEXEC | (fail ? O_EXCL : O_TRUNC), st.st_mode & 0777);
	if (out < 0) { set_errno_last(); if (errno == EEXIST) SETERR(80); close(in); return 0; }
	char buf[65536];
	ssize_t r;
	while ((r = copy_file_range(in, NULL, out, NULL, 1 << 24, 0)) > 0) {}
	if (r < 0) while ((r = read(in, buf, sizeof buf)) > 0) if (write(out, buf, r) != r) { r = -1; break; }
	struct timespec t[2] = {st.st_atim, st.st_mtim};
	futimens(out, t);
	close(in); close(out);
	return r >= 0;
}
static BOOL move(const char *a, const char *b, DWORD flags) {
	struct stat st;
	if (!(flags & 1) && !stat(b, &st) && strcasecmp(a, b)) { SETERR(183); return 0; }
	if (!rename(a, b)) return 1;
	if (errno == EXDEV && flags & 2) return copy(a, b, false) && !unlink(a);
	set_errno_last();
	return 0;
}
// Effacement demande « au prochain redemarrage » (MOVEFILE_DELAY_UNTIL_REBOOT) : note dans C:\Windows, fait par le premier
// programme lance apres un redemarrage de la machine. Les desinstalleurs marquent ainsi la copie d'eux-memes qu'ils lancent aussitot.
static BOOL del_later(const char *p) {
	struct stat st;
	char l[600];
	if (lstat(p, &st)) { set_errno_last(); return 0; }
	snprintf(l, sizeof l, "%s/Windows/a-effacer", c_root);
	FILE *f = strchr(p, '\n') ? NULL : fopen(l, "ae");
	if (!f) { SETERR(5); return 0; }
	fprintf(f, "%s\n", p);
	fclose(f);
	return 1;
}
void apres_redemarrage(void) { // dans le bac a sable : jamais avec les droits de root
	char l[600], b[600], id[64] = "", old[64] = "", p[4200];
	snprintf(l, sizeof l, "%s/Windows/a-effacer", c_root);
	snprintf(b, sizeof b, "%s/Windows/demarrage", c_root);
	FILE *f = fopen("/proc/sys/kernel/random/boot_id", "re");
	if (!f) return;
	if (!fgets(id, sizeof id, f)) *id = 0;
	fclose(f);
	if ((f = fopen(b, "re"))) { if (!fgets(old, sizeof old, f)) *old = 0; fclose(f); }
	if (!*id || !strcmp(id, old)) return;
	if ((f = fopen(l, "re"))) {
		while (fgets(p, sizeof p, f)) { p[strcspn(p, "\n")] = 0; remove(p); }
		fclose(f);
		unlink(l);
	}
	if ((f = fopen(b, "we"))) { fputs(id, f); fclose(f); }
}
W(BOOL, MoveFileExW, const wchar16 *a, const wchar16 *b, DWORD f) { char x[4096], y[4096]; w2lin(a, x, sizeof x); if (!b) return f & 4 ? del_later(x) : del(x); w2lin(b, y, sizeof y); return move(x, y, f); }
W(BOOL, MoveFileExA, const char *a, const char *b, DWORD f) { char x[4096], y[4096]; win2lin(a, x, sizeof x); if (!b) return f & 4 ? del_later(x) : del(x); win2lin(b, y, sizeof y); return move(x, y, f); }
W(BOOL, MoveFileW, const wchar16 *a, const wchar16 *b) { return w_MoveFileExW(a, b, 2); }
W(BOOL, MoveFileA, const char *a, const char *b) { return w_MoveFileExA(a, b, 2); }
W(BOOL, ReplaceFileW, const wchar16 *dst, const wchar16 *src, const wchar16 *bak, DWORD f, void *a, void *b) {
	(void)f; (void)a; (void)b;
	if (bak) w_MoveFileExW(dst, bak, 1);
	return w_MoveFileExW(src, dst, 1);
}
W(BOOL, CopyFileW, const wchar16 *a, const wchar16 *b, BOOL fail) { char x[4096], y[4096]; w2lin(a, x, sizeof x); w2lin(b, y, sizeof y); return copy(x, y, fail); }
W(BOOL, CopyFileA, const char *a, const char *b, BOOL fail) { char x[4096], y[4096]; win2lin(a, x, sizeof x); win2lin(b, y, sizeof y); return copy(x, y, fail); }
W(BOOL, CopyFileExW, const wchar16 *a, const wchar16 *b, void *cb, void *d, BOOL *cancel, DWORD f) { (void)cb; (void)d; (void)cancel; return w_CopyFileW(a, b, f & 1); }
W(BOOL, CreateHardLinkW, const wchar16 *a, const wchar16 *b, void *sa) { (void)sa; char x[4096], y[4096]; w2lin(a, x, sizeof x); w2lin(b, y, sizeof y); return done(link(y, x)); }
W(uint8_t, CreateSymbolicLinkW, const wchar16 *a, const wchar16 *b, DWORD f) { (void)f; char x[4096]; w2lin(a, x, sizeof x); char *t = u8dup(b); for (char *p = t; *p; p++) if (*p == '\\') *p = '/'; int r = symlink(t, x); free(t); return done(r); }
W(BOOL, CreateDirectoryW, const wchar16 *n, void *sa) { (void)sa; char p[4096]; w2lin(n, p, sizeof p); return done(mkdir(p, 0755)); }
W(BOOL, CreateDirectoryA, const char *n, void *sa) { (void)sa; char p[4096]; win2lin(n, p, sizeof p); return done(mkdir(p, 0755)); }
W(BOOL, CreateDirectoryExW, const wchar16 *t, const wchar16 *n, void *sa) { (void)t; return w_CreateDirectoryW(n, sa); }
W(BOOL, RemoveDirectoryW, const wchar16 *n) { char p[4096]; w2lin(n, p, sizeof p); return done(rmdir(p)); }
W(BOOL, RemoveDirectoryA, const char *n) { char p[4096]; win2lin(n, p, sizeof p); return done(rmdir(p)); }
static BOOL chdir_lin(const char *p) { return done(chdir(p)); }
W(BOOL, SetCurrentDirectoryW, const wchar16 *n) { char p[4096]; w2lin(n, p, sizeof p); return chdir_lin(p); }
W(BOOL, SetCurrentDirectoryA, const char *n) { char p[4096]; win2lin(n, p, sizeof p); return chdir_lin(p); }
static void cwd_win(char *b, size_t n) { char c[4096]; if (!getcwd(c, sizeof c)) strcpy(c, "/"); lin2win(c, b, n); }
W(DWORD, GetCurrentDirectoryW, DWORD n, wchar16 *b) { char c[4200]; cwd_win(c, sizeof c); return out_w(c, b, n); }
W(DWORD, GetCurrentDirectoryA, DWORD n, char *b) { char c[4200]; cwd_win(c, sizeof c); return out_a(c, b, n); }

// Chemin Windows complet et normalise (sans toucher au disque).
static void full_path(const char *in, char *out, size_t n) {
	char t[8192];
	char head[4] = "";
	int keep = 0; // morceaux que « .. » ne peut pas retirer : serveur et partage
#define SL(c) ((c) == '\\' || (c) == '/')
	if (SL(in[0]) && SL(in[1]) && (in[2] == '?' || in[2] == '.') && (!in[3] || SL(in[3]))) { snprintf(head, sizeof head, "\\\\%c", in[2]); snprintf(t, sizeof t, "  %s", in + 3); }
	else if (SL(in[0]) && SL(in[1]) && in[2]) { strcpy(head, "\\"); keep = 2; snprintf(t, sizeof t, "  %s", in + 1); }
	else if (in[0] && in[1] == ':' && (in[2] == '\\' || in[2] == '/')) snprintf(t, sizeof t, "%s", in);
	else if (in[0] == '/' && in[1] != '/') { char l[4096]; win2lin(in, l, sizeof l); lin2win(l, t, sizeof t); if (in[strlen(in) - 1] == '/') strcat(t, "\\"); }
	else {
		char c[4200];
		cwd_win(c, sizeof c);
		if (in[0] && in[1] == ':') { if ((in[0] | 32) == (c[0] | 32)) snprintf(t, sizeof t, "%s\\%s", c, in + 2); else snprintf(t, sizeof t, "%c:\\%s", in[0], in + 2); }
		else if (in[0] == '\\' || in[0] == '/') snprintf(t, sizeof t, "%c:%s", c[0], in);
		else if (!strcasecmp(in, "nul") || !strcasecmp(in, "con")) { snprintf(out, n, "\\\\.\\%s", in); return; }
		else snprintf(t, sizeof t, "%s\\%s", c, in);
	}
	char *seg[512];
	int ns = 0;
	bool trail = strlen(t) > 3 && (t[strlen(t) - 1] == '\\' || t[strlen(t) - 1] == '/');
	char drive[3] = {t[0], ':', 0};
	for (char *save, *s = strtok_r(t + 2, "\\/", &save); s && ns < 512; s = strtok_r(NULL, "\\/", &save)) {
		if (!strcmp(s, ".")) continue;
		if (!strcmp(s, "..")) { if (ns > keep) ns--; continue; }
		seg[ns++] = s;
	}
	if (ns && !trail) { // points et espaces de fin
		char *s = seg[ns - 1], *e = s + strlen(s);
		while (e > s && (e[-1] == '.' || e[-1] == ' ')) *--e = 0;
		if (e == s) { ns--; trail = true; }
		else if (!*head && !strcasecmp(s, "nul")) { snprintf(out, n, "\\\\.\\%s", s); return; }
	}
	size_t o = snprintf(out, n, "%s", *head ? head : drive);
	if (*head && !ns && !trail) return;
	for (int i = 0; i < ns && o < n; i++) o += snprintf(out + o, n - o, "\\%s", seg[i]);
	if ((!ns || trail) && o < n) snprintf(out + o, n - o, "\\");
}
W(DWORD, GetFullPathNameW, const wchar16 *in, DWORD n, wchar16 *out, wchar16 **part) {
	char *a = u8dup(in), r[8192];
	full_path(a, r, sizeof r);
	free(a);
	uint32_t l = out_w(r, out, n);
	if (part && l < n) { *part = out; for (wchar16 *p = out; *p; p++) if (*p == '\\' && p[1]) *part = p + 1; }
	return l;
}
W(DWORD, GetFullPathNameA, const char *in, DWORD n, char *out, char **part) {
	char r[8192];
	full_path(in, r, sizeof r);
	uint32_t l = out_a(r, out, n);
	if (part && l < n) { char *s = strrchr(out, '\\'); *part = s && s[1] ? s + 1 : out; }
	return l;
}
W(DWORD, GetLongPathNameW, const wchar16 *in, wchar16 *out, DWORD n) {
	size_t l = wlen(in);
	if (w_GetFileAttributesW(in) == ~0u) return 0;
	if (l < n) memmove(out, in, l * 2 + 2);
	return l < n ? l : l + 1;
}
ALIAS(GetShortPathNameW, w_GetLongPathNameW)
W(DWORD, GetFinalPathNameByHandleW, HANDLE h, wchar16 *b, DWORD n, DWORD f) {
	(void)f;
	int fd = handle_to_fd(h);
	char link[64], p[4096], w[4200] = "\\\\?\\";
	snprintf(link, sizeof link, "/proc/self/fd/%d", fd);
	ssize_t l = fd < 0 ? -1 : readlink(link, p, sizeof p - 1);
	if (l < 0) { SETERR(6); return 0; }
	p[l] = 0;
	lin2win(p, w + 4, sizeof w - 4);
	return out_w(w, b, n);
}
W(DWORD, GetTempPathW, DWORD n, wchar16 *b) { return out_w("C:\\Users\\beret\\AppData\\Local\\Temp\\", b, n); }
W(DWORD, GetTempPathA, DWORD n, char *b) { return out_a("C:\\Users\\beret\\AppData\\Local\\Temp\\", b, n); }
ALIAS(GetTempPath2W, w_GetTempPathW)
W(unsigned, GetTempFileNameW, const wchar16 *dir, const wchar16 *pre, unsigned u, wchar16 *out) {
	char *d = u8dup(dir), *p = u8dup(pre), w[1024], l[4096];
	for (unsigned i = 0; i < 100; i++) {
		unsigned id = u ? u : (unsigned)(getpid() * 31 + i + time(NULL)) & 0xffff;
		snprintf(w, sizeof w, "%s\\%.3s%X.tmp", d, p, id);
		u8_to_u16(w, -1, out, 260);
		if (u) { free(d); free(p); return u; }
		win2lin(w, l, sizeof l);
		int fd = open(l, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0644);
		if (fd >= 0) { close(fd); free(d); free(p); return id; }
	}
	free(d); free(p);
	return 0;
}
W(DWORD, GetSystemDirectoryW, wchar16 *b, DWORD n) { return out_w("C:\\Windows\\System32", b, n); }
W(DWORD, GetSystemDirectoryA, char *b, DWORD n) { return out_a("C:\\Windows\\System32", b, n); }
W(DWORD, GetWindowsDirectoryW, wchar16 *b, DWORD n) { return out_w("C:\\Windows", b, n); }
W(DWORD, GetWindowsDirectoryA, char *b, DWORD n) { return out_a("C:\\Windows", b, n); }
W(DWORD, GetLogicalDrives, void) { return 1 << 2 | 1 << 25; }
W(DWORD, GetLogicalDriveStringsW, DWORD n, wchar16 *b) {
	static const char s[] = "C:\\\0Z:\\\0";
	if (n < 9) return 9;
	for (int i = 0; i < 9; i++) b[i] = s[i];
	return 8;
}
W(unsigned, GetDriveTypeW, const wchar16 *p) { (void)p; return 3; }
ALIAS(GetDriveTypeA, w_GetDriveTypeW)
W(BOOL, GetDiskFreeSpaceExW, const wchar16 *n, uint64_t *avail, uint64_t *total, uint64_t *fr) {
	char p[4096];
	if (n) w2lin(n, p, sizeof p); else strcpy(p, ".");
	struct statvfs s;
	if (statvfs(p, &s)) { set_errno_last(); return 0; }
	if (avail) *avail = (uint64_t)s.f_bavail * s.f_frsize;
	if (total) *total = (uint64_t)s.f_blocks * s.f_frsize;
	if (fr) *fr = (uint64_t)s.f_bfree * s.f_frsize;
	return 1;
}
W(BOOL, GetDiskFreeSpaceW, const wchar16 *n, DWORD *spc, DWORD *bps, DWORD *fr, DWORD *tot) {
	uint64_t a, t;
	if (!w_GetDiskFreeSpaceExW(n, &a, &t, NULL)) return 0;
	*spc = 8; *bps = 512; *fr = a / 4096; *tot = t / 4096;
	return 1;
}
W(BOOL, GetVolumeInformationW, const wchar16 *root, wchar16 *name, DWORD nn, DWORD *serial, DWORD *maxc, DWORD *flags, wchar16 *fs, DWORD nf) {
	(void)root;
	if (name && nn) out_w("BeretOS", name, nn);
	if (serial) *serial = 0x1234abcd;
	if (maxc) *maxc = 255;
	if (flags) *flags = 6; // noms Unicode, casse conservee
	if (fs && nf) out_w("NTFS", fs, nf);
	return 1;
}
W(BOOL, GetVolumeInformationByHandleW, HANDLE h, wchar16 *name, DWORD nn, DWORD *serial, DWORD *maxc, DWORD *flags, wchar16 *fs, DWORD nf) { (void)h; return w_GetVolumeInformationW(0, name, nn, serial, maxc, flags, fs, nf); }
W(BOOL, LockFileEx, HANDLE h, DWORD f, DWORD r, DWORD a, DWORD b, Overlapped *ov) { (void)r; (void)a; (void)b; (void)ov; return !flock(handle_to_fd(h), (f & 2 ? LOCK_EX : LOCK_SH) | (f & 1 ? LOCK_NB : 0)); }
W(BOOL, LockFile, HANDLE h, DWORD a, DWORD b, DWORD c, DWORD d) { (void)a; (void)b; (void)c; (void)d; return !flock(handle_to_fd(h), LOCK_EX | LOCK_NB); }
W(BOOL, UnlockFileEx, HANDLE h, DWORD r, DWORD a, DWORD b, Overlapped *ov) { (void)r; (void)a; (void)b; (void)ov; return !flock(handle_to_fd(h), LOCK_UN); }
W(BOOL, UnlockFile, HANDLE h, DWORD a, DWORD b, DWORD c, DWORD d) { (void)a; (void)b; (void)c; (void)d; return !flock(handle_to_fd(h), LOCK_UN); }
W(BOOL, DeviceIoControl, HANDLE h, DWORD code, void *i, DWORD ni, void *o, DWORD no, DWORD *ret, Overlapped *ov) { (void)h; (void)code; (void)i; (void)ni; (void)o; (void)no; (void)ret; (void)ov; SETERR(1); return 0; }
W(BOOL, CreatePipe, HANDLE *r, HANDLE *w, void *sa, DWORD n) {
	(void)sa; (void)n;
	int p[2];
	if (pipe2(p, O_CLOEXEC)) { set_errno_last(); return 0; }
	*r = handle_fd(p[0], 0x80000000); *w = handle_fd(p[1], 0x40000000);
	return 1;
}
W(BOOL, PeekNamedPipe, HANDLE h, void *b, DWORD n, DWORD *rd, DWORD *avail, DWORD *left) {
	Obj *o = obj_get(h, H_FILE);
	if (o && o->pipe) return pipe_peek(h, b, n, rd, avail, left);
	int fd = handle_to_fd(h), c = 0;
	if (fd < 0 || ioctl(fd, FIONREAD, &c)) return 0;
	struct pollfd p = {fd, POLLIN, 0};
	if (!c && poll(&p, 1, 0) > 0 && p.revents & POLLHUP) { SETERR(109); return 0; }
	if (rd) *rd = 0;
	if (avail) *avail = c;
	if (left) *left = 0;
	return 1;
}

// --- recherche -------------------------------------------------------------------------
typedef struct { uint32_t attr; uint32_t ct[2], at[2], wt[2]; uint32_t hi, lo, r0, r1; wchar16 name[260], alt[14]; } FindW;
_Static_assert(sizeof(FindW) == 592, "WIN32_FIND_DATAW : un octet de trop ecrase la pile du programme");
typedef struct { DIR *d; char dir[4096], pat[512]; } Search;
static BOOL next_match(Search *s, char *name, struct stat *st) {
	struct dirent *e;
	while (s->d && (e = readdir(s->d))) {
		bool dots = !strcmp(e->d_name, ".") || !strcmp(e->d_name, "..");
		if (strcmp(s->pat, "*") && strcmp(s->pat, "*.*") && fnmatch(s->pat, e->d_name, FNM_CASEFOLD | FNM_NOESCAPE)) continue;
		if (dots && !strchr(s->pat, '*')) continue;
		if (fstatat(dirfd(s->d), e->d_name, st, 0) && fstatat(dirfd(s->d), e->d_name, st, AT_SYMLINK_NOFOLLOW)) continue;
		snprintf(name, 1024, "%s", e->d_name);
		return 1;
	}
	SETERR(18);
	return 0;
}
static void fill_find(FindW *d, const char *name, const struct stat *st) {
	memset(d, 0, sizeof *d);
	d->attr = attrs(st, name);
	times(d->ct, d->at, d->wt, st);
	if (!S_ISDIR(st->st_mode)) { d->hi = (uint64_t)st->st_size >> 32; d->lo = st->st_size; }
	u8_to_u16(name, -1, d->name, 259);
}
static void find_free(Search *s) { if (s->d) closedir(s->d); free(s); }
static HANDLE find_first(const char *lin, const char *winpat, FindW *d) {
	Search *s = calloc(1, sizeof *s);
	const char *slash = winpat + strlen(winpat);
	while (slash > winpat && slash[-1] != '\\' && slash[-1] != '/' && slash[-1] != ':') slash--;
	snprintf(s->pat, sizeof s->pat, "%s", slash);
	// '[' n'est pas un joker sous Windows
	char esc[512];
	int o = 0;
	for (char *p = s->pat; *p && o < 500; p++) { if (*p == '[') { memcpy(esc + o, "[[]", 3); o += 3; } else esc[o++] = *p; }
	esc[o] = 0;
	memcpy(s->pat, esc, o + 1);
	(void)lin;
	// sans joker, c'est une question sur un seul nom : un stat, pas de parcours du dossier
	if (*slash && !strpbrk(slash, "*?") && strcmp(slash, ".") && strcmp(slash, "..") && strlen(winpat) < 4096) {
		char p[4096];
		struct stat st;
		if (win2lin_stat(winpat, p, sizeof p, &st)) { // dossier absent ou seulement le nom
			char *c = strrchr(p, '/');
			if (c && c != p) { *c = 0; SETERR(stat(p, &st) ? 3 : 2); } else SETERR(2);
			find_free(s);
			return (HANDLE)-1;
		}
		const char *nom = strrchr(p, '/');
		fill_find(d, nom ? nom + 1 : p, &st);
		HANDLE h;
		Obj *ob = obj_new(H_FIND, &h);
		ob->data = s;
		return h;
	}
	char dirw[4096];
	snprintf(dirw, sizeof dirw, "%.*s", (int)(slash - winpat), winpat);
	if (*dirw) win2lin(dirw, s->dir, sizeof s->dir); else strcpy(s->dir, ".");
	s->d = opendir(s->dir);
	char name[1024];
	struct stat st;
	if (!s->d) { set_errno_last(); if (errno == ENOENT) SETERR(3); find_free(s); return (HANDLE)-1; }
	if (!next_match(s, name, &st)) { SETERR(2); find_free(s); return (HANDLE)-1; }
	fill_find(d, name, &st);
	HANDLE h;
	Obj *ob = obj_new(H_DIR, &h);
	ob->type = H_TOKEN; // referme a part
	ob->type = H_FIND;
	ob->data = s;
	return h;
}
W(HANDLE, FindFirstFileW, const wchar16 *pat, FindW *d) { char *a = u8dup(pat); HANDLE h = find_first(NULL, a, d); free(a); return h; }
W(HANDLE, FindFirstFileExW, const wchar16 *pat, int lvl, FindW *d, int op, void *f, DWORD fl) { (void)lvl; (void)op; (void)f; (void)fl; return w_FindFirstFileW(pat, d); }
W(BOOL, FindNextFileW, HANDLE h, FindW *d) {
	Obj *o = obj_get(h, H_FIND);
	char name[1024];
	struct stat st;
	if (!o || !next_match(o->data, name, &st)) return 0;
	fill_find(d, name, &st);
	return 1;
}
typedef struct { uint32_t attr; uint32_t ct[2], at[2], wt[2]; uint32_t hi, lo, r0, r1; char name[260], alt[14]; } FindA;
_Static_assert(sizeof(FindA) == 320, "WIN32_FIND_DATAA");
static void find_a(FindA *a, const FindW *w) { memcpy(a, w, 44); u16_to_u8(w->name, -1, a->name, 259); a->name[259] = 0; a->alt[0] = 0; }
W(HANDLE, FindFirstFileA, const char *pat, FindA *d) { FindW w; HANDLE h = find_first(NULL, pat, &w); if (h != (HANDLE)-1) find_a(d, &w); return h; }
W(BOOL, FindNextFileA, HANDLE h, FindA *d) { FindW w; if (!w_FindNextFileW(h, &w)) return 0; find_a(d, &w); return 1; }
W(BOOL, FindClose, HANDLE h) {
	Obj *o = obj_get(h, H_FIND);
	if (!o) return 0;
	find_free(o->data);
	o->data = NULL;
	return obj_close(h);
}

// --- console ------------------------------------------------------------------------------
static struct termios tty_saved;
static bool tty_changed;
static uint32_t in_mode = 0x1f7, out_mode = 3;
static void tty_restore(void) { if (tty_changed) tcsetattr(0, TCSANOW, &tty_saved); }
static bool is_console(HANDLE h) { int fd = handle_to_fd(h); return fd >= 0 && isatty(fd); }
W(BOOL, GetConsoleMode, HANDLE h, DWORD *m) { if (!is_console(h)) { SETERR(6); return 0; } *m = handle_to_fd(h) == 0 ? in_mode : out_mode; return 1; }
W(BOOL, SetConsoleMode, HANDLE h, DWORD m) {
	if (!is_console(h)) { SETERR(6); return 0; }
	if (handle_to_fd(h) == 0) {
		in_mode = m;
		if (!tty_changed && !tcgetattr(0, &tty_saved)) { tty_changed = true; atexit(tty_restore); }
		struct termios t = tty_saved;
		if (!(m & 2)) t.c_lflag &= ~ICANON;
		if (!(m & 4)) t.c_lflag &= ~ECHO;
		tcsetattr(0, TCSANOW, &t);
	} else out_mode = m;
	return 1;
}
static BOOL console_write(HANDLE h, const char *s, size_t n) { DWORD d; return rw(h, (void *)s, n, &d, NULL, true); }
W(BOOL, WriteConsoleW, HANDLE h, const wchar16 *s, DWORD n, DWORD *done, void *r) {
	(void)r;
	if (!is_console(h)) { SETERR(6); return 0; }
	int l = u16_to_u8(s, n, NULL, 0);
	char *b = malloc(l + 1);
	u16_to_u8(s, n, b, l + 1);
	BOOL ok = console_write(h, b, l);
	free(b);
	if (done) *done = n;
	return ok;
}
W(BOOL, WriteConsoleA, HANDLE h, const char *s, DWORD n, DWORD *done, void *r) { (void)r; if (done) *done = n; return console_write(h, s, n); }
W(BOOL, ReadConsoleA, HANDLE h, char *s, DWORD n, DWORD *done, void *r) { (void)r; return rw(h, s, n, done, NULL, false); }
W(BOOL, ReadConsoleW, HANDLE h, wchar16 *s, DWORD n, DWORD *done, void *r) {
	(void)r;
	char *b = malloc(n + 1);
	DWORD got = 0;
	BOOL ok = rw(h, b, n > 1 ? n - 1 : 1, &got, NULL, false);
	int o = 0;
	for (DWORD i = 0; i < got; i++) { if (b[i] == '\n' && (!i || b[i - 1] != '\r') && in_mode & 2) { char t[2] = {'\r', 0}; o += u8_to_u16(t, 1, s + o, n - o); } if (o < (int)n) o += u8_to_u16(b + i, (b[i] & 0x80) ? (b[i] & 0xe0) == 0xc0 ? 2 : (b[i] & 0xf0) == 0xe0 ? 3 : 4 : 1, s + o, n - o); if (b[i] & 0x80) while (i + 1 < got && (b[i + 1] & 0xc0) == 0x80) i++; }
	free(b);
	if (done) *done = o;
	return ok;
}
W(BOOL, GetConsoleScreenBufferInfo, HANDLE h, int16_t *i) {
	if (!is_console(h)) { SETERR(6); return 0; }
	struct winsize w = {25, 80, 0, 0};
	ioctl(handle_to_fd(h), TIOCGWINSZ, &w);
	int c = w.ws_col ? w.ws_col : 80, r = w.ws_row ? w.ws_row : 25;
	int16_t v[11] = {c, 9999, 0, 0, 7, 0, 0, c - 1, r - 1, c, r};
	memcpy(i, v, sizeof v);
	return 1;
}
static void ansi(HANDLE h, const char *s) { if (is_console(h)) console_write(h, s, strlen(s)); }
W(BOOL, SetConsoleTextAttribute, HANDLE h, uint16_t a) {
	static const char map[] = "04261537";
	char s[32];
	if ((a & 0xff) == 7) ansi(h, "\033[0m");
	else {
		snprintf(s, sizeof s, "\033[0;%c%c", a & 8 ? '9' : '3', map[a & 7]);
		if (a & 0x70) snprintf(s + strlen(s), 8, ";4%c", map[a >> 4 & 7]);
		strcat(s, "m");
		ansi(h, s);
	}
	return 1;
}
W(BOOL, SetConsoleCursorPosition, HANDLE h, uint32_t pos) { char s[32]; snprintf(s, sizeof s, "\033[%d;%dH", (pos >> 16) + 1, (pos & 0xffff) + 1); ansi(h, s); return 1; }
W(BOOL, FillConsoleOutputCharacterW, HANDLE h, wchar16 c, DWORD n, uint32_t at, DWORD *done) { (void)c; (void)at; if (n > 200) ansi(h, "\033[2J"); if (done) *done = n; return 1; }
ALIAS(FillConsoleOutputCharacterA, w_FillConsoleOutputCharacterW)
W(BOOL, FillConsoleOutputAttribute, HANDLE h, uint16_t a, DWORD n, uint32_t at, DWORD *done) { (void)h; (void)a; (void)at; if (done) *done = n; return 1; }
W(BOOL, GetConsoleCursorInfo, HANDLE h, uint32_t *i) { (void)h; i[0] = 25; i[1] = 1; return 1; }
W(BOOL, SetConsoleCursorInfo, HANDLE h, const uint32_t *i) { ansi(h, i[1] ? "\033[?25h" : "\033[?25l"); return 1; }
W(unsigned, GetConsoleCP, void) { return 65001; }
W(unsigned, GetConsoleOutputCP, void) { return 65001; }
W(unsigned, GetACP, void) { return 65001; }
W(unsigned, GetOEMCP, void) { return 65001; }
W(BOOL, SetConsoleCP, unsigned c) { (void)c; return 1; }
W(BOOL, SetConsoleOutputCP, unsigned c) { (void)c; return 1; }
W(BOOL, SetConsoleCtrlHandler, void *f, BOOL add) { (void)f; (void)add; return 1; }
W(BOOL, SetConsoleTitleW, const wchar16 *t) { (void)t; return 1; }
W(BOOL, SetConsoleTitleA, const char *t) { (void)t; return 1; }
W(DWORD, GetConsoleTitleW, wchar16 *t, DWORD n) { return out_w("passerelle", t, n); }
W(HANDLE, GetConsoleWindow, void) { return NULL; }
W(BOOL, AllocConsole, void) { return 1; }
W(BOOL, AttachConsole, DWORD p) { (void)p; return 1; }
W(BOOL, FreeConsole, void) { return 1; }
W(BOOL, GetNumberOfConsoleInputEvents, HANDLE h, DWORD *n) { if (!is_console(h)) return 0; int c = 0; ioctl(0, FIONREAD, &c); *n = c; return 1; }
W(BOOL, FlushConsoleInputBuffer, HANDLE h) { (void)h; tcflush(0, TCIFLUSH); return 1; }
W(BOOL, PeekConsoleInputW, HANDLE h, void *r, DWORD n, DWORD *got) { (void)h; (void)r; (void)n; *got = 0; return 1; }
W(BOOL, ReadConsoleInputW, HANDLE h, uint8_t *r, DWORD n, DWORD *got) {
	unsigned char c;
	if (!n || read(handle_to_fd(h), &c, 1) != 1) return 0;
	memset(r, 0, 20);
	*(uint16_t *)r = 1; *(uint32_t *)(r + 4) = 1; *(uint16_t *)(r + 8) = 1;
	*(uint16_t *)(r + 10) = c == '\n' ? 13 : c >= 'a' && c <= 'z' ? c - 32 : c;
	*(uint16_t *)(r + 14) = c == '\n' ? '\r' : c;
	*got = 1;
	return 1;
}

// --- ce que demandent les installateurs (NSIS, Inno) -----------------------------
W(DWORD, GetSystemWindowsDirectoryW, wchar16 *b, DWORD n) { return out_w("C:\\Windows", b, n); }
W(DWORD, SearchPathW, const wchar16 *dirs, const wchar16 *file, const wchar16 *ext, DWORD n, wchar16 *out, wchar16 **part) {
	char *f = u8dup(file), *e = u8dup(ext), *d = u8dup(dirs), w[2200], l[4096];
	const char *list = d ? d : "C:\\Windows\\System32;C:\\Windows", *dot = f ? strrchr(f, '.') : NULL;
	DWORD r = 0;
	bool full = f && (f[0] == '\\' || (f[0] && f[1] == ':'));
	for (const char *s = list; f && !r; ) {
		size_t k = strcspn(s, ";");
		if (full) snprintf(w, sizeof w, "%s%s", f, e && !dot ? e : "");
		else snprintf(w, sizeof w, "%.*s\\%s%s", (int)k, s, f, e && !dot ? e : "");
		win2lin(w, l, sizeof l);
		if (!access(l, F_OK)) {
			r = u8_to_u16(w, -1, NULL, 0);
			if (r < n) {
				u8_to_u16(w, -1, out, n);
				if (part) { *part = out; for (wchar16 *p = out; *p; p++) if (*p == '\\') *part = p + 1; }
			} else r++;
		}
		if (full || !s[k]) break;
		s += k + 1;
	}
	free(f); free(e); free(d);
	if (!r) SETERR(2);
	return r;
}

// SHFileOperation : copier, deplacer, supprimer, renommer des listes de chemins (jokers compris).
typedef struct
#ifdef __i386__
__attribute__((packed)) // shellapi.h tasse la structure en 32 bits
#endif
{ HANDLE hwnd; uint32_t func; const wchar16 *from, *to; uint16_t flags; BOOL aborted; void *names; const wchar16 *title; } FileOp;
static int tree_del(const char *p, int depth) {
	struct stat st;
	if (lstat(p, &st)) return 2;
	if (!S_ISDIR(st.st_mode)) return unlink(p) ? 5 : 0;
	DIR *d = depth < 64 ? opendir(p) : NULL;
	for (struct dirent *e; d && (e = readdir(d)); ) {
		char c[4096];
		if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
		if ((size_t)snprintf(c, sizeof c, "%s/%s", p, e->d_name) < sizeof c) tree_del(c, depth + 1);
	}
	if (d) closedir(d);
	return rmdir(p) ? 145 : 0;
}
static int tree_copy(const char *a, const char *b, int depth) {
	struct stat st;
	if (stat(a, &st)) return 2;
	if (!S_ISDIR(st.st_mode)) return copy(a, b, false) ? 0 : 5;
	if (depth > 32) return 5;
	mkdir(b, 0755);
	DIR *d = opendir(a);
	int r = d ? 0 : 3;
	for (struct dirent *e; d && !r && (e = readdir(d)); ) {
		char x[4096], y[4096];
		if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
		snprintf(x, sizeof x, "%s/%s", a, e->d_name);
		snprintf(y, sizeof y, "%s/%s", b, e->d_name);
		r = tree_copy(x, y, depth + 1);
	}
	if (d) closedir(d);
	return r;
}
static int one_op(uint32_t func, const char *src, const char *to, bool many) {
	if (func == 3) return tree_del(src, 0);
	char dst[4096];
	struct stat st;
	const char *base = strrchr(src, '/');
	base = base ? base + 1 : src;
	if (!stat(to, &st) && S_ISDIR(st.st_mode)) snprintf(dst, sizeof dst, "%s/%s", to, base);
	else if (many) { mkdir(to, 0755); snprintf(dst, sizeof dst, "%s/%s", to, base); }
	else snprintf(dst, sizeof dst, "%s", to);
	if (func != 2 && !rename(src, dst)) return 0;
	int r = tree_copy(src, dst, 0);
	if (!r && func != 2) r = tree_del(src, 0);
	return r;
}
W(int, SHFileOperationW, FileOp *op) {
	if (op->func < 1 || op->func > 4) return 87;
	char to[4096] = "";
	if (op->func != 3) { if (!op->to) return 87; w2lin(op->to, to, sizeof to); }
	int r = 0;
	for (const wchar16 *f = op->from; f && *f; f += wlen(f) + 1) {
		char src[4096];
		w2lin(f, src, sizeof src);
		char *s = strrchr(src, '/');
		if (s && strpbrk(s + 1, "*?")) {
			char pat[256], dir[4096];
			snprintf(pat, sizeof pat, "%s", strcmp(s + 1, "*.*") ? s + 1 : "*");
			snprintf(dir, sizeof dir, "%.*s", (int)(s - src), src);
			DIR *d = opendir(dir);
			for (struct dirent *e; d && (e = readdir(d)); ) {
				if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..") || fnmatch(pat, e->d_name, FNM_CASEFOLD)) continue;
				snprintf(src, sizeof src, "%s/%s", dir, e->d_name);
				int k = one_op(op->func, src, to, true);
				if (k) r = k;
			}
			if (d) closedir(d);
		} else {
			int k = one_op(op->func, src, to, f[wlen(f) + 1] != 0);
			if (k) r = k;
		}
	}
	op->aborted = 0;
	return r;
}

// --- fichiers vus par ntdll -------------------------------------------------------------------
// Go, Rust et Node passent par ces fonctions : ouverture relative a un dossier deja ouvert, renommage, suppression et
// lecture d'un dossier par poignee.
typedef struct { uint16_t len, max; wchar16 *s; } NtStr;
typedef struct { uint32_t size; HANDLE root; NtStr *name; uint32_t attr; void *sd, *qos; } NtObj;
typedef struct { union { uint32_t status; void *ptr; }; uintptr_t info; } NtIo;
static const struct { uint32_t nt, win; } nt_err[] = { // le premier d'une erreur Windows sert dans l'autre sens
	{0xc0000034, 2}, {0xc000000f, 2}, {0xc000003a, 3}, {0xc0000022, 5}, {0xc0000121, 5}, {0xc00000ba, 5}, {0xc0000008, 6}, {0xc0000017, 8},
	{0xc00000d4, 17}, {0x80000006, 18}, {0xc0000043, 32}, {0xc0000011, 38}, {0xc00000bb, 50}, {0xc000000d, 87}, {0xc0000003, 87},
	{0xc000007f, 112}, {0xc0000004, 24}, {0xc0000023, 122}, {0xc0000033, 123}, {0xc0000101, 145}, {0xc0000035, 183}, {0xc0000035, 80}, {0x80000005, 234},
	{0xc0000103, 267}, {0xc000050b, 4395}, {0xc0000002, 1}, {0x103, 997}, {0x102, 258},
};
static uint32_t nt_of_win(uint32_t e) {
	for (size_t i = 0; i < sizeof nt_err / sizeof *nt_err; i++) if (nt_err[i].win == e) return nt_err[i].nt;
	return 0xc0000001;
}
W(DWORD, RtlNtStatusToDosErrorNoTeb, uint32_t s) {
	if ((s & 0x3fff0000) == 0x70000) return s & 0xffff; // erreur Windows dans un NTSTATUS (libuv)
	for (size_t i = 0; i < sizeof nt_err / sizeof *nt_err; i++) if (nt_err[i].nt == s) return nt_err[i].win;
	return win_of_nt(s);
}
W(DWORD, RtlNtStatusToDosError, uint32_t s) { return w_RtlNtStatusToDosErrorNoTeb(s); }
static uint32_t nt_io(NtIo *io, uint32_t s, uintptr_t info) { if (io) { io->status = s; io->info = s ? 0 : info; } return s; }
bool nt_special(HANDLE *h, uint32_t access, uint32_t opt, const NtObj *a, NtIo *io, uint32_t *status); // ntdll.c
static uint32_t nt_last(NtIo *io) { return nt_io(io, nt_of_win(teb()->last_error), 0); }

// Nom donne en UTF-16 sans zero final, seul ou relatif a un dossier ouvert -> chemin Linux. `lien` : un lien symbolique se trouve sur la route.
static uint32_t nt_path(HANDLE root, const wchar16 *s, size_t n, char *out, size_t size, bool *lien) {
	char t[4096], w[8300];
	if (n * 3 >= sizeof t) return 0xc0000033;
	int k = u16_to_u8(s, n, t, sizeof t - 1);
	t[k < 0 ? 0 : k] = 0;
	if (!root) {
		char *p = !strncmp(t, "\\??\\", 4) || !strncmp(t, "\\\\?\\", 4) ? t + 4 : t;
		if (!*p) return 0xc0000033;
		if (!strncasecmp(p, "UNC\\", 4)) { p += 2; *p = '\\'; }
		else if (p == t && *p == '\\' && p[1] != '\\') return 0xc000003a; // \Device\... : rien de tel ici
		win2lin(p, out, size);
		return 0;
	}
	Obj *o = obj_get(root, H_FILE);
	if (!o) return 0xc0000008;
	char link[64], dir[4096];
	snprintf(link, sizeof link, "/proc/self/fd/%d", o->fd);
	ssize_t l = readlink(link, dir, sizeof dir - 1);
	if (l <= 0 || *dir != '/') return 0xc0000008;
	dir[l] = 0;
	if (*t == '\\') return 0xc000000d;
	if (!*t) { snprintf(out, size, "%s", dir); return 0; }
	lin2win(dir, w, 4096);
	size_t d = strlen(w);
	snprintf(w + d, sizeof w - d, "%s%s", d && w[d - 1] == '\\' ? "" : "\\", t);
	if (strlen(w) >= 4096) return 0xc0000033;
	win2lin(w, out, size);
	if (lien) for (char *p = out + (l > 1 ? l : 0); p && *p;) { // chaque morceau sous le dossier de depart
		char *e = strchr(p + 1, '/');
		struct stat st;
		if (e) *e = 0;
		if (!lstat(out, &st) && S_ISLNK(st.st_mode)) *lien = true;
		if (e) *e = '/';
		p = e;
	}
	return 0;
}
W(uint32_t, NtCreateFile, HANDLE *h, DWORD access, const NtObj *a, NtIo *io, int64_t *alloc, DWORD attr, DWORD share, DWORD disp, DWORD opt, void *ea, DWORD nea) {
	(void)alloc; (void)share; (void)ea; (void)nea;
	static const uint8_t how[] = {2, 3, 1, 4, 5, 2};
	if (!h || !a || !a->name || disp > 5) return nt_io(io, 0xc000000d, 0);
	char p[4096];
	bool lien = false;
	uint32_t ns;
	if (nt_special(h, access, opt, a, io, &ns)) return ns;
	uint32_t s = nt_path(a->root, a->name->s, a->name->len / 2, p, sizeof p, &lien);
	if (s) return nt_io(io, s, 0);
	struct stat st;
	if (lien && a->attr & 0x1000) return nt_io(io, 0xc000050b, 0); // OBJ_DONT_REPARSE
	bool link = opt & 0x200000 && !lstat(p, &st) && S_ISLNK(st.st_mode), existed = link || !stat(p, &st);
	if (existed && disp == 2) return nt_io(io, 0xc0000035, 0);
	if (existed && !link && S_ISDIR(st.st_mode) && opt & 0x40) return nt_io(io, 0xc00000ba, 0);
	if (existed && !link && !S_ISDIR(st.st_mode) && opt & 1) return nt_io(io, 0xc0000103, 0);
	if (link) { // le lien lui-meme
		int fd = open(p, O_PATH | O_NOFOLLOW | O_CLOEXEC);
		if (fd < 0) { set_errno_last(); return nt_last(io); }
		*h = handle_fd(fd, access);
		Obj *o = obj_get(*h, H_FILE);
		o->data = strdup(p);
		o->delete_on_close = opt & 0x1000;
		return nt_io(io, 0, 1);
	}
	if (!existed && opt & 1 && disp != 1 && disp != 4 && mkdir(p, 0755)) { set_errno_last(); return nt_last(io); }
	DWORD flags = 0x02000000 | (opt & 0x30 ? 0 : 0x40000000) | (opt & 2 ? 0x80000000 : 0) | (opt & 0x1000 ? 0x04000000 : 0);
	struct stat vu;
		HANDLE t = open_lin(p, stat(p, &vu) ? NULL : &vu, access, opt & 1 ? 3 : how[disp], flags);
	if (t == (HANDLE)-1) return nt_last(io);
	if (!existed && !(opt & 1) && attr & 1) fchmod(handle_to_fd(t), 0444);
	*h = t;
	return nt_io(io, 0, !existed ? 2 : disp == 0 ? 0 : disp >= 4 ? 3 : 1);
}
W(uint32_t, NtOpenFile, HANDLE *h, DWORD access, const NtObj *a, NtIo *io, DWORD share, DWORD opt) { return w_NtCreateFile(h, access, a, io, NULL, 0, share, 1, opt, NULL, 0); }

static uint32_t access_bits(uint32_t a) { // droits generiques -> droits d'un fichier (libuv y lit le sens d'un tube)
	return a & 0x0fffffff ? a & 0x0fffffff : (a & 0x90000000 ? 0x120089 : 0) | (a & 0x50000000 ? 0x120116 : 0);
}
W(uint32_t, NtQueryInformationFile, HANDLE h, NtIo *io, uint8_t *b, DWORD n, DWORD cls) {
	static const struct { uint8_t cls, size; } sizes[] = {{4, 40}, {5, 24}, {6, 8}, {9, 8}, {14, 8}, {16, 4}, {34, 56}, {35, 8}, {18, 104}, {7, 4}, {8, 4}};
	Obj *o = obj_get(h, H_FILE);
	struct stat st;
	size_t i = 0;
	while (i < sizeof sizes / sizeof *sizes && sizes[i].cls != cls) i++;
	if (i == sizeof sizes / sizeof *sizes) return 0xc0000003;
	if (n < sizes[i].size) return 0xc0000004;
	if (!o || fstat(o->fd, &st)) return 0xc0000008;
	uint32_t m;
	switch (cls) {
	case 4: if (!info_ex(h, 0, b, n)) return nt_last(io); break;
	case 5: if (!info_ex(h, 1, b, n)) return nt_last(io); break;
	case 35: if (!info_ex(h, 9, b, n)) return nt_last(io); break;
	case 6: memcpy(b, &st.st_ino, 8); break;
	case 7: memset(b, 0, 4); break; // pas d'attributs etendus
	case 8: m = access_bits(o->access); memcpy(b, &m, 4); break;
	case 18: { // tout : base, tailles, numero, acces, position, mode, nom
		uint8_t t[40];
		int64_t al = st.st_blocks * 512, sz = S_ISDIR(st.st_mode) ? 0 : st.st_size, at = lseek(o->fd, 0, SEEK_CUR);
		uint32_t links = st.st_nlink, mode = (o->flags & 0x40000000 ? 0 : 0x20), acc = access_bits(o->access);
		memset(b, 0, 104);
		if (info_ex(h, 0, t, sizeof t)) memcpy(b, t, 40);
		memcpy(b + 40, &al, 8); memcpy(b + 48, &sz, 8); memcpy(b + 56, &links, 4);
		b[60] = o->delete_on_close; b[61] = S_ISDIR(st.st_mode);
		memcpy(b + 64, &st.st_ino, 8); memcpy(b + 76, &acc, 4);
		if (at > 0) memcpy(b + 80, &at, 8);
		memcpy(b + 88, &mode, 4);
		char w[4200] = "C:\\";
		if (o->data) lin2win(o->data, w, sizeof w);
		wchar16 *u = malloc(2 * sizeof w);
		uint32_t len = 2 * u8_to_u16(w + 2, -1, u, sizeof w), fit = len < n - 100 ? len : (n - 100) & ~1u;
		memcpy(b + 96, &len, 4);
		memcpy(b + 100, u, fit);
		free(u);
		io->status = fit < len ? 0x80000005 : 0; io->info = 100 + fit;
		return io->status;
	}
	case 9: { // chemin sans la lettre du lecteur
		if (!o->data) return nt_io(io, 0xc000000d, 0);
		char w[4200];
		lin2win(o->data, w, sizeof w);
		wchar16 *u = malloc(2 * sizeof w);
		uint32_t len = 2 * u8_to_u16(w + 2, -1, u, sizeof w), fit = len < n - 4 ? len : (n - 4) & ~1u;
		memcpy(b, &len, 4);
		memcpy(b + 4, u, fit);
		free(u);
		io->status = fit < len ? 0x80000005 : 0; io->info = 4 + fit;
		return io->status;
	}
	case 14: { int64_t at = lseek(o->fd, 0, SEEK_CUR); if (at < 0) at = 0; memcpy(b, &at, 8); break; }
	case 16: m = (o->flags & 0x40000000 ? 0 : 0x20) | (o->flags & 0x80000000 ? 2 : 0) | (o->delete_on_close ? 0x1000 : 0); memcpy(b, &m, 4); break;
	case 34: {
		uint8_t t[40];
		int64_t al = st.st_blocks * 512, sz = st.st_size;
		if (!info_ex(h, 0, t, sizeof t)) return nt_last(io);
		memcpy(b, t, 32); memcpy(b + 32, &al, 8); memcpy(b + 40, &sz, 8); memcpy(b + 48, t + 32, 4); memset(b + 52, 0, 4);
	}
	}
	return nt_io(io, 0, sizes[i].size);
}

typedef struct { uint32_t flags; HANDLE root; uint32_t len; wchar16 name[]; } NtRename; // aussi pour un lien dur
static uint32_t nt_rename(Obj *o, const NtRename *r, DWORD n, bool replace, bool lier) {
	char to[4096];
	if (!o->data || n < offsetof(NtRename, name) || r->len > n - offsetof(NtRename, name)) return 0xc000000d;
	uint32_t s;
	size_t len = r->len / 2;
	if (!r->root && len && !memchr(r->name, '\\', r->len)) { // nom simple : meme dossier
		char *e;
		snprintf(to, sizeof to, "%s", (char *)o->data);
		if (!(e = strrchr(to, '/'))) return 0xc000000d;
		int k = u16_to_u8(r->name, len, e + 1, to + sizeof to - e - 2);
		e[1 + (k < 0 ? 0 : k)] = 0;
		if (strcasecmp(to, o->data)) { char w[4200]; lin2win(to, w, sizeof w); win2lin(w, to, sizeof to); } // casse d'un nom deja pris
	} else if ((s = nt_path(r->root, r->name, len, to, sizeof to, NULL))) return s;
	struct stat a, b;
	bool la = !lstat(to, &a);
	bool same = la && !lstat(o->data, &b) && a.st_ino == b.st_ino && a.st_dev == b.st_dev && strcmp(to, o->data);
	if (same && !lier) { // deux liens du meme fichier : Linux ne ferait rien, Windows retire l'ancien nom
		if (strcasecmp(to, o->data) && unlink(o->data)) { set_errno_last(); return nt_of_win(teb()->last_error); }
		free(o->data); o->data = strdup(to);
		return 0;
	}
	if (la && !replace && strcasecmp(to, o->data)) return 0xc0000035;
	if (lier) {
		if (la && unlink(to)) { set_errno_last(); return nt_of_win(teb()->last_error); }
		if (!link(o->data, to)) return 0;
	} else {
		if (la && S_ISDIR(a.st_mode) && !lstat(o->data, &b) && !S_ISDIR(b.st_mode)) return 0xc0000022;
		if (!rename(o->data, to)) { free(o->data); o->data = strdup(to); return 0; }
	}
	if (errno == ENOTEMPTY || errno == EEXIST) return 0xc0000101;
	if (errno == EXDEV) return 0xc00000d4;
	set_errno_last();
	return nt_of_win(teb()->last_error);
}
static uint32_t nt_delete(Obj *o, HANDLE h, uint32_t f) { // 1 supprimer, 2 tout de suite, 0x10 meme en lecture seule
	struct stat st;
	if (!(f & 1)) { o->delete_on_close = false; return 0; }
	if (!o->data) return 0xc000000d;
	if (!(f & 0x10) && !lstat(o->data, &st) && S_ISREG(st.st_mode) && !(st.st_mode & 0200)) return 0xc0000121;
	uint8_t un = 1;
	if (!set_info(h, 4, &un, 1)) return nt_of_win(teb()->last_error);
	if (!(f & 2)) return 0;
	o->delete_on_close = false;
	if (!remove(o->data)) return 0;
	if (errno == ENOTEMPTY || errno == EEXIST) return 0xc0000101;
	set_errno_last();
	return nt_of_win(teb()->last_error);
}
static uint32_t nt_basic(Obj *o, const uint8_t *b) {
	uint64_t t[4];
	uint32_t a;
	struct stat st;
	memcpy(t, b, 32); memcpy(&a, b + 32, 4);
	struct timespec ts[2] = {{0, UTIME_OMIT}, {0, UTIME_OMIT}};
	if (t[1] && t[1] < ~1ull) ts[0] = timespec_of(t[1]);
	if (t[2] && t[2] < ~1ull) ts[1] = timespec_of(t[2]);
	if ((ts[0].tv_nsec != UTIME_OMIT || ts[1].tv_nsec != UTIME_OMIT) && futimens(o->fd, ts)) { set_errno_last(); return nt_of_win(teb()->last_error); }
	if (a && !fstat(o->fd, &st) && S_ISREG(st.st_mode) && fchmod(o->fd, a & 1 ? st.st_mode & ~0222 : st.st_mode | 0200)) { set_errno_last(); return nt_of_win(teb()->last_error); }
	return 0;
}
W(uint32_t, NtSetInformationFile, HANDLE h, NtIo *io, void *b, DWORD n, DWORD cls) {
	Obj *o = obj_get(h, H_FILE);
	if (!o) return 0xc0000008;
	uint32_t s = 0xc0000003;
	switch (cls) {
	case 4: s = n < 36 ? 0xc0000004 : nt_basic(o, b); break;
	case 10: case 11: s = n < 1 ? 0xc0000004 : nt_rename(o, b, n, *(uint8_t *)b, cls == 11); break;
	case 65: case 72: s = n < 4 ? 0xc0000004 : nt_rename(o, b, n, *(uint32_t *)b & 1, cls == 72); break;
	case 13: s = n < 1 ? 0xc0000004 : nt_delete(o, h, *(uint8_t *)b != 0); break;
	case 64: s = n < 4 ? 0xc0000004 : nt_delete(o, h, *(uint32_t *)b); break;
	case 14: s = n < 8 ? 0xc0000004 : lseek(o->fd, *(int64_t *)b, SEEK_SET) < 0 ? 0xc000000d : 0; break;
	case 19: s = n < 8 ? 0xc0000004 : 0; break; // place reservee : simple conseil
	case 20: s = n < 8 ? 0xc0000004 : ftruncate(o->fd, *(int64_t *)b) ? 0xc0000022 : 0; break;
	case 30: case 61: // port de completion ; 61 peut aussi le retirer
		if (n < 2 * sizeof(void *)) { s = 0xc0000004; break; }
		if (cls == 30 && (o->port || !((HANDLE *)b)[0])) { s = 0xc000000d; break; }
		o->port = ((HANDLE *)b)[0]; o->key = ((uintptr_t *)b)[1];
		s = 0;
		break;
	case 41: if (n >= 4) { o->skip_sync = *(uint32_t *)b & 1; s = 0; } else s = 0xc0000004; break;
	}
	return nt_io(io, s, 0);
}

// Lecture d'un dossier par sa poignee. La place dans le dossier est celle du descripteur : rien a garder a cote.
struct dirent64_k { uint64_t ino; int64_t off; uint16_t len; uint8_t type; char name[]; };
static uint32_t dir_read(Obj *o, uint8_t *b, DWORD n, int cls, bool restart, bool un, const char *pat, size_t *used) {
	static const uint8_t at[39] = {[1] = 64, [2] = 68, [3] = 94, [12] = 12, [37] = 104, [38] = 80};
	size_t head = at[cls], pos = 0, last = 0;
	bool any = false, first;
	_Alignas(8) char d[8192];
	wchar16 u[512];
	if (restart) lseek(o->fd, 0, SEEK_SET);
	int64_t here = lseek(o->fd, 0, SEEK_CUR);
	first = !here;
	*used = 0;
	for (;;) {
		long r = syscall(SYS_getdents64, o->fd, d, sizeof d);
		if (r < 0) return errno == ENOTDIR ? 0xc000000d : 0xc0000001;
		if (!r) break;
		for (long i = 0; i < r;) {
			struct dirent64_k *e = (void *)(d + i);
			i += e->len;
			if (pat && fnmatch(pat, e->name, FNM_CASEFOLD | FNM_NOESCAPE)) { here = e->off; continue; }
			int l = u8_to_u16(e->name, -1, u, 512);
			size_t start = any ? (pos + 7) & ~(size_t)7 : 0;
			if (l < 0) l = 0;
			if (start + head + 2 * l > n) { lseek(o->fd, here, SEEK_SET); return any ? 0 : 0x80000005; } // la suite au prochain appel
			struct stat st;
			uint8_t *p = b + start;
			uint32_t len = 2 * l;
			memset(p, 0, head);
			if (cls == 12) memcpy(p + 8, &len, 4);
			else {
				if (fstatat(o->fd, e->name, &st, 0) && fstatat(o->fd, e->name, &st, AT_SYMLINK_NOFOLLOW)) { here = e->off; continue; } // disparu entre-temps
				uint32_t a = attrs(&st, e->name);
				int64_t sz = S_ISDIR(st.st_mode) ? 0 : st.st_size, al = S_ISDIR(st.st_mode) ? 0 : st.st_blocks * 512;
				times((uint32_t *)(p + 8), (uint32_t *)(p + 16), (uint32_t *)(p + 24), &st);
				memcpy(p + 32, p + 24, 8); memcpy(p + 40, &sz, 8); memcpy(p + 48, &al, 8); memcpy(p + 56, &a, 4); memcpy(p + 60, &len, 4);
				if (cls == 37) memcpy(p + 96, &st.st_ino, 8);
				if (cls == 38) memcpy(p + 72, &st.st_ino, 8);
			}
			memcpy(p + head, u, len);
			if (any) { uint32_t next = start - last; memcpy(b + last, &next, 4); }
			last = start; pos = start + head + len; any = true; *used = pos; here = e->off;
			if (un) { lseek(o->fd, here, SEEK_SET); return 0; }
		}
	}
	return any ? 0 : first && pat ? 0xc000000f : 0x80000006;
}
W(uint32_t, NtQueryDirectoryFile, HANDLE h, HANDLE ev, void *apc, void *ctx, NtIo *io, void *b, DWORD n, DWORD cls, uint8_t un, NtStr *pat, uint8_t restart) {
	(void)apc; (void)ctx;
	Obj *o = obj_get(h, H_FILE);
	char p[1024];
	size_t used;
	if (!o) return 0xc0000008;
	if (cls > 38 || !(cls == 1 || cls == 2 || cls == 3 || cls == 12 || cls == 37 || cls == 38)) return 0xc0000003;
	if (pat && pat->len) {
		int k = u16_to_u8(pat->s, pat->len / 2 < 340 ? pat->len / 2 : 340, p, sizeof p - 1);
		p[k < 0 ? 0 : k] = 0;
	} else *p = 0;
	uint32_t s = dir_read(o, b, n, cls, restart, un, *p && strcmp(p, "*") && strcmp(p, "*.*") ? p : NULL, &used);
	if (ev) event_set(ev, 1);
	return nt_io(io, s, used);
}
W(HANDLE, ReOpenFile, HANDLE h, DWORD access, DWORD share, DWORD flags) {
	(void)share;
	Obj *o = obj_get(h, H_FILE);
	if (!o) return (HANDLE)-1;
	if (!o->data) { SETERR(5); return (HANDLE)-1; }
	struct stat vu;
	return open_lin(o->data, stat(o->data, &vu) ? NULL : &vu, access, 3, flags);
}
W(BOOL, GetFileInformationByHandleEx, HANDLE h, int cls, uint8_t *b, DWORD n) {
	static const uint8_t dir[] = {[10] = 37, [11] = 37, [14] = 2, [15] = 2};
	if (cls < 0 || (size_t)cls >= sizeof dir || !dir[cls]) return info_ex(h, cls, b, n);
	Obj *o = obj_get(h, H_FILE);
	size_t used;
	if (!o) return 0;
	uint32_t s = dir_read(o, b, n, dir[cls], cls & 1, false, NULL, &used);
	if (s) SETERR(w_RtlNtStatusToDosErrorNoTeb(s));
	return !s;
}
W(BOOL, SetFileInformationByHandle, HANDLE h, int cls, uint8_t *b, DWORD n) {
	static const uint8_t nt[] = {[3] = 10, [5] = 19, [21] = 64, [22] = 65};
	Obj *o = obj_get(h, H_FILE);
	if (!o) return 0;
	uint32_t s;
	if (cls == 0 && n >= 36) s = nt_basic(o, b);
	else if (cls > 0 && (size_t)cls < sizeof nt && nt[cls]) { NtIo io; s = w_NtSetInformationFile(h, &io, b, n, nt[cls]); }
	else return set_info(h, cls, b, n);
	if (s) SETERR(w_RtlNtStatusToDosErrorNoTeb(s));
	return !s;
}
