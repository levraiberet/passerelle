// Ce que les applications courantes demandent au systeme : liste des processus (Toolhelp, psapi), surveillance de
// dossiers, lecteurs et volumes, ports serie (absents), securite de fichiers, netapi32.
#include "noyau.h"
#include <ctype.h>
#include <dirent.h>
#include <poll.h>
#include <stddef.h>
#include <wctype.h>
#include <sys/eventfd.h>
#include <sys/inotify.h>
#include <sys/resource.h>
#include <sys/statvfs.h>
#include <time.h>

// --- fichiers : deplacement avec suivi, flux, taille sur disque -------------------------------------------------
BOOL WINAPI w_MoveFileExW(const wchar16 *a, const wchar16 *b, DWORD f);
BOOL WINAPI w_MoveFileExA(const char *a, const char *b, DWORD f);
W(BOOL, MoveFileWithProgressW, const wchar16 *a, const wchar16 *b, void *progress, void *data, DWORD f) { (void)progress; (void)data; return w_MoveFileExW(a, b, f); }
W(BOOL, MoveFileWithProgressA, const char *a, const char *b, void *progress, void *data, DWORD f) { (void)progress; (void)data; return w_MoveFileExA(a, b, f); }
// Les seuls flux d'un fichier : son contenu (« ::$DATA »). Un dossier n'en a aucun.
typedef struct { win_i64 size; wchar16 name[296]; } StreamData;
W(HANDLE, FindFirstStreamW, const wchar16 *name, int level, StreamData *d, DWORD flags) {
	(void)flags;
	char p[4096];
	struct stat st;
	if (level || !d) { SETERR(87); return (HANDLE)-1; }
	w2lin(name, p, sizeof p);
	if (stat(p, &st)) { set_errno_last(); return (HANDLE)-1; }
	if (S_ISDIR(st.st_mode)) { SETERR(38); return (HANDLE)-1; }
	d->size = st.st_size;
	u8_to_u16("::$DATA", -1, d->name, 296);
	HANDLE h;
	obj_new(H_TOKEN, &h);
	return h;
}
W(BOOL, FindNextStreamW, HANDLE h, StreamData *d) { (void)d; if (obj_get(h, H_TOKEN)) SETERR(38); return 0; }
static DWORD disk_size(const char *p, DWORD *hi) {
	struct stat st;
	if (stat(p, &st)) { set_errno_last(); return ~0u; }
	if (hi) *hi = (uint64_t)st.st_size >> 32;
	SETERR(0);
	return st.st_size;
}
W(DWORD, GetCompressedFileSizeW, const wchar16 *n, DWORD *hi) { char p[4096]; w2lin(n, p, sizeof p); return disk_size(p, hi); }
W(DWORD, GetCompressedFileSizeA, const char *n, DWORD *hi) { char p[4096]; win2lin(n, p, sizeof p); return disk_size(p, hi); }

// --- surveillance de dossiers (inotify) ----------------------------------------------------------------------
typedef struct Watch {
	int in, stop;         // inotify et eventfd d'arret
	uint32_t mask;        // FILE_NOTIFY_CHANGE_*
	bool tree;
	char root[4096];
	struct { int wd; char *rel; } *dirs;
	int ndirs;
	Obj *obj;             // FindFirstChangeNotification : objet a signaler
	_Atomic int refs;
} Watch;
static uint32_t in_mask(uint32_t f) {
	uint32_t m = IN_DELETE_SELF | IN_ONLYDIR;
	if (f & 0x3) m |= IN_CREATE | IN_DELETE | IN_MOVE; // noms de fichiers, de dossiers
	if (f & 0x4 || f & 0x100) m |= IN_ATTRIB;
	if (f & 0x18) m |= IN_MODIFY | IN_CLOSE_WRITE; // taille, derniere ecriture
	return m;
}
static void watch_add(Watch *w, const char *rel, int depth) {
	char p[8300];
	snprintf(p, sizeof p, "%s%s%s", w->root, *rel ? "/" : "", rel);
	int wd = inotify_add_watch(w->in, p, in_mask(w->mask) | (w->tree ? IN_CREATE | IN_MOVE : 0));
	if (wd < 0 || w->ndirs >= 4096) return;
	w->dirs = realloc(w->dirs, (w->ndirs + 1) * sizeof *w->dirs);
	w->dirs[w->ndirs].wd = wd;
	w->dirs[w->ndirs++].rel = strdup(rel);
	if (!w->tree || depth > 32) return;
	DIR *d = opendir(p);
	for (struct dirent *e; d && (e = readdir(d));) {
		if (e->d_type != DT_DIR || !strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
		char r[4200];
		snprintf(r, sizeof r, "%s%s%s", rel, *rel ? "/" : "", e->d_name);
		watch_add(w, r, depth + 1);
	}
	if (d) closedir(d);
}
static Watch *watch_new(const char *root, bool tree, uint32_t mask) {
	Watch *w = calloc(1, sizeof *w);
	w->in = inotify_init1(IN_CLOEXEC | IN_NONBLOCK);
	w->stop = eventfd(0, EFD_CLOEXEC);
	w->mask = mask; w->tree = tree; w->refs = 1;
	snprintf(w->root, sizeof w->root, "%s", root);
	if (w->in >= 0 && w->stop >= 0) watch_add(w, "", 0);
	if (!w->ndirs) { set_errno_last(); if (w->in >= 0) close(w->in); if (w->stop >= 0) close(w->stop); free(w); return NULL; }
	return w;
}
static void watch_drop(Watch *w) {
	if (--w->refs) return;
	close(w->in); close(w->stop);
	for (int i = 0; i < w->ndirs; i++) free(w->dirs[i].rel);
	free(w->dirs); free(w);
}
static void watch_stop(Watch *w) { uint64_t one = 1; if (write(w->stop, &one, 8)) {} }
// Attend des evenements. Faux : arret demande.
static bool watch_wait(Watch *w) {
	struct pollfd p[2] = {{w->in, POLLIN, 0}, {w->stop, POLLIN, 0}};
	for (;;) {
		if (poll(p, 2, -1) < 0) { if (errno == EINTR) continue; return false; }
		if (p[1].revents) return false;
		if (p[0].revents) return true;
	}
}
// Lit les evenements en attente ; ecrit des FILE_NOTIFY_INFORMATION dans out (s'il y en a un). Renvoie les octets, -1 si trop.
static int watch_read(Watch *w, uint8_t *out, uint32_t cap, int *count) {
	char buf[16384] __attribute__((aligned(8)));
	uint32_t n = 0, last = 0;
	bool over = false;
	*count = 0;
	for (ssize_t r; (r = read(w->in, buf, sizeof buf)) > 0;) {
		for (char *q = buf; q < buf + r;) {
			struct inotify_event *e = (void *)q;
			q += sizeof *e + e->len;
			if (e->mask & IN_Q_OVERFLOW) { over = true; continue; }
			if (e->mask & (IN_IGNORED | IN_DELETE_SELF) || !e->len) continue;
			int k = 0;
			while (k < w->ndirs && w->dirs[k].wd != e->wd) k++;
			if (k == w->ndirs) continue;
			char rel[4400];
			snprintf(rel, sizeof rel, "%s%s%s", w->dirs[k].rel, *w->dirs[k].rel ? "/" : "", e->name);
			if (w->tree && e->mask & (IN_CREATE | IN_MOVED_TO) && e->mask & IN_ISDIR) watch_add(w, rel, 1);
			uint32_t action = e->mask & IN_CREATE ? 1 : e->mask & IN_DELETE ? 2 : e->mask & IN_MOVED_FROM ? 4 : e->mask & IN_MOVED_TO ? 5 : 3;
			bool dir = e->mask & IN_ISDIR;
			if (action != 3 && !(w->mask & (dir ? 2 : 1))) continue;
			if (action == 3 && !(w->mask & ~3u)) continue;
			(*count)++;
			if (!out) continue;
			for (char *c = rel; *c; c++) if (*c == '/') *c = '\\';
			wchar16 name[1024];
			int l = u8_to_u16(rel, -1, name, 1024) * 2;
			uint32_t at = (n + 3) & ~3u, len = 12 + l;
			if (at + len > cap) { over = true; continue; }
			if (*count > 1) { uint32_t off = at - last; memcpy(out + last, &off, 4); }
			uint32_t head[3] = {0, action, l};
			memcpy(out + at, head, 12);
			memcpy(out + at + 12, name, l);
			last = at;
			n = at + len;
		}
	}
	return over ? -1 : (int)n;
}
// FindFirstChangeNotification : un fil attend les evenements et signale l'objet ; il ne tourne que sur evenement.
static void *watch_signal(void *p) {
	Watch *w = p;
	while (watch_wait(w)) {
		int n;
		watch_read(w, NULL, 0, &n);
		if (n) { w->obj->count = 1; wake_all(); }
	}
	watch_drop(w);
	return NULL;
}
static void detached(void *(*fn)(void *), void *arg) {
	pthread_t t;
	pthread_attr_t a;
	pthread_attr_init(&a);
	pthread_attr_setdetachstate(&a, PTHREAD_CREATE_DETACHED);
	pthread_attr_setstacksize(&a, 1 << 18);
	pthread_create(&t, &a, fn, arg);
	pthread_attr_destroy(&a);
}
static HANDLE change_first(const char *p, BOOL tree, DWORD filter) {
	Watch *w = watch_new(p, tree, filter);
	if (!w) return (HANDLE)-1;
	HANDLE h;
	Obj *o = obj_new(H_CHANGE, &h);
	o->data = w; o->manual = true; w->obj = o; w->refs = 2;
	detached(watch_signal, w);
	return h;
}
W(HANDLE, FindFirstChangeNotificationW, const wchar16 *n, BOOL tree, DWORD filter) { char p[4096]; w2lin(n, p, sizeof p); return change_first(p, tree, filter); }
W(HANDLE, FindFirstChangeNotificationA, const char *n, BOOL tree, DWORD filter) { char p[4096]; win2lin(n, p, sizeof p); return change_first(p, tree, filter); }
W(BOOL, FindNextChangeNotification, HANDLE h) { Obj *o = obj_get(h, H_CHANGE); if (!o) return 0; o->count = 0; return 1; }
void change_free(void *p) { Watch *w = p; if (w) { watch_stop(w); watch_drop(w); } }
W(BOOL, FindCloseChangeNotification, HANDLE h) { return obj_get(h, H_CHANGE) ? obj_close(h) : 0; }

// ReadDirectoryChangesW : une surveillance par poignee de dossier, gardee entre les appels (aucun evenement perdu).
typedef struct { uintptr_t internal, high; uint32_t off, offh; HANDLE event; } Overlapped;
typedef struct { Obj *o; Watch *w; uint8_t *buf; uint32_t cap; Overlapped *ov; bool pending; } DirRead;
static DirRead *reads[32];
static pthread_mutex_t readl = PTHREAD_MUTEX_INITIALIZER;
static void *dir_thread(void *p) {
	DirRead *r = p;
	int n = 0, c = 0;
	while (!c) {
		if (!watch_wait(r->w)) { r->pending = false; io_done(r->o, r->ov, 0xc0000120, 0); watch_drop(r->w); free(r); return NULL; } // annule
		n = watch_read(r->w, r->buf, r->cap, &c);
		if (n < 0) c = 1;
	}
	pthread_mutex_lock(&readl);
	for (int i = 0; i < 32; i++) if (reads[i] == r) r->pending = false;
	pthread_mutex_unlock(&readl);
	io_done(r->o, r->ov, 0, n < 0 ? 0 : n);
	return NULL;
}
W(BOOL, ReadDirectoryChangesW, HANDLE h, void *buf, DWORD cap, BOOL tree, DWORD filter, DWORD *got, Overlapped *ov, void *apc) {
	Obj *o = obj_get(h, H_FILE);
	if (!o || !o->data) return 0;
	if (apc) { SETERR(50); return 0; } // routine de fin : non prise en charge
	pthread_mutex_lock(&readl);
	int i = 0, free_ = -1;
	for (; i < 32; i++) { if (reads[i] && reads[i]->o == o) break; if (!reads[i] && free_ < 0) free_ = i; }
	DirRead *r = i < 32 ? reads[i] : NULL;
	if (!r && free_ >= 0) {
		Watch *w = watch_new(o->data, tree, filter);
		if (w) { r = reads[free_] = calloc(1, sizeof *r); r->o = o; r->w = w; }
	}
	pthread_mutex_unlock(&readl);
	if (!r) { SETERR(free_ < 0 ? 8 : 87); return 0; }
	if (r->pending) { SETERR(87); return 0; }
	r->buf = buf; r->cap = cap; r->ov = ov;
	if (ov) {
		ov->internal = 0x103; ov->high = 0; // en cours
		if (ov->event) { Obj *e = obj_get(ov->event, H_EVENT); if (e) e->count = 0; }
		r->pending = true;
		detached(dir_thread, r);
		return 1;
	}
	int n = 0, c = 0;
	while (!c) {
		if (!watch_wait(r->w)) { SETERR(995); return 0; }
		n = watch_read(r->w, buf, cap, &c);
		if (n < 0) c = 1;
	}
	if (got) *got = n < 0 ? 0 : n;
	return 1;
}
void dir_watch_close(Obj *o) { // poignee de dossier fermee
	pthread_mutex_lock(&readl);
	for (int i = 0; i < 32; i++) if (reads[i] && reads[i]->o == o) {
		DirRead *r = reads[i];
		reads[i] = NULL;
		if (r->pending) { r->o = NULL; watch_stop(r->w); } // le fil libere tout
		else { watch_drop(r->w); free(r); }
	}
	pthread_mutex_unlock(&readl);
}
bool dir_watch_cancel(Obj *o) {
	bool hit = false;
	pthread_mutex_lock(&readl);
	for (int i = 0; i < 32; i++) if (reads[i] && reads[i]->o == o && reads[i]->pending) { watch_stop(reads[i]->w); reads[i] = NULL; hit = true; }
	pthread_mutex_unlock(&readl);
	return hit;
}

// --- processus : Toolhelp et psapi ------------------------------------------------------------------------------
// Un programme ne voit que les programmes Windows de son bac a sable : les processus passerelle dans /proc.
typedef struct { uint32_t pid, ppid, threads; char path[1024]; } Proc; // chemin Linux de l'exe
static bool proc_info(uint32_t pid, Proc *out) {
	char f[64], cmd[4096], self[64] = "", exe[512];
	if (pid == (uint32_t)getpid()) {
		out->pid = pid; out->ppid = getppid();
		snprintf(out->path, sizeof out->path, "%s", exe_module ? exe_module->path : "");
	} else {
		snprintf(f, sizeof f, "/proc/%u/exe", pid);
		ssize_t n = readlink(f, exe, sizeof exe - 1);
		if (n < 0) return false;
		exe[n] = 0;
		const char *b = strrchr(exe, '/');
		if (!b || strncmp(b + 1, "passerelle", 10)) return false;
		snprintf(f, sizeof f, "/proc/%u/cmdline", pid);
		int fd = open(f, O_RDONLY | O_CLOEXEC);
		if (fd < 0) return false;
		n = read(fd, cmd, sizeof cmd - 2);
		close(fd);
		if (n <= 0) return false;
		cmd[n] = cmd[n + 1] = 0;
		const char *path = NULL;
		for (char *a = cmd + strlen(cmd) + 1; a < cmd + n; a += strlen(a) + 1) if (strncmp(a, "--", 2)) { path = a; break; }
		if (!path) return false;
		out->pid = pid; out->ppid = 0;
		snprintf(out->path, sizeof out->path, "%s", path);
	}
	snprintf(f, sizeof f, "/proc/%u/status", pid);
	FILE *s = fopen(f, "re");
	out->threads = 1;
	while (s && fgets(self, sizeof self, s)) {
		sscanf(self, "PPid: %u", &out->ppid);
		sscanf(self, "Threads: %u", &out->threads);
	}
	if (s) fclose(s);
	return true;
}
static int proc_list(Proc **out) {
	DIR *d = opendir("/proc");
	int n = 0;
	Proc *v = NULL, p;
	for (struct dirent *e; d && (e = readdir(d));) {
		uint32_t pid = strtoul(e->d_name, NULL, 10);
		if (!pid || !proc_info(pid, &p)) continue;
		v = realloc(v, (n + 1) * sizeof *v);
		v[n++] = p;
	}
	if (d) closedir(d);
	*out = v;
	return n;
}
static const char *base_of(const char *p) { const char *b = strrchr(p, '/'); return b ? b + 1 : p; }
static void win_of(const char *lin, char *out, size_t n) {
	char abs[4096];
	if (lin[0] != '/' && realpath(lin, abs)) lin = abs;
	lin2win(lin, out, n);
}
// PROCESSENTRY32, MODULEENTRY32, THREADENTRY32 : l'instantane est fige a la creation.
typedef struct { Proc *procs; int nprocs, ip; uint32_t *tids, *towners; int ntids, it; Module **mods; int nmods, im; uint32_t pid; } Snap;
W(HANDLE, CreateToolhelp32Snapshot, DWORD flags, DWORD pid) {
	Snap *s = calloc(1, sizeof *s);
	s->pid = pid ? pid : (uint32_t)getpid();
	if (flags & 0x2 || flags & 0x4) s->nprocs = proc_list(&s->procs);
	if (flags & 0x4) for (int i = 0; i < s->nprocs; i++) { // fils d'execution
		char f[64];
		snprintf(f, sizeof f, "/proc/%u/task", s->procs[i].pid);
		DIR *d = opendir(f);
		for (struct dirent *e; d && (e = readdir(d));) {
			uint32_t t = strtoul(e->d_name, NULL, 10);
			if (!t) continue;
			s->tids = realloc(s->tids, (s->ntids + 1) * 4); s->towners = realloc(s->towners, (s->ntids + 1) * 4);
			s->tids[s->ntids] = t; s->towners[s->ntids++] = s->procs[i].pid;
		}
		if (d) closedir(d);
	}
	if (flags & 0x18 && s->pid == (uint32_t)getpid()) for (Module *m = modules; m; m = m->next) {
		s->mods = realloc(s->mods, (s->nmods + 1) * sizeof *s->mods);
		s->mods[s->nmods++] = m;
	}
	else if (flags & 0x18) { free(s); SETERR(5); return (HANDLE)-1; }
	HANDLE h;
	Obj *o = obj_new(H_SNAP, &h);
	o->data = s;
	return h;
}
void snap_free(void *p) { Snap *s = p; if (s) { free(s->procs); free(s->tids); free(s->towners); free(s->mods); free(s); } }
typedef struct { uint32_t size, usage, pid; uintptr_t heap; uint32_t module, threads, parent; int32_t pri; uint32_t flags; wchar16 exe[260]; } ProcW;
typedef struct { uint32_t size, usage, pid; uintptr_t heap; uint32_t module, threads, parent; int32_t pri; uint32_t flags; char exe[260]; } ProcA;
static BOOL next_proc(HANDLE h, void *e, bool wide, bool first) {
	Obj *o = obj_get(h, H_SNAP);
	if (!o) return 0;
	Snap *s = o->data;
	if (first) s->ip = 0;
	if (s->ip >= s->nprocs) { SETERR(18); return 0; }
	Proc *p = &s->procs[s->ip++];
	uint32_t size;
	memcpy(&size, e, 4);
	if (size < (wide ? sizeof(ProcW) : sizeof(ProcA))) { SETERR(87); return 0; }
	ProcW *w = e;
	w->usage = 0; w->pid = p->pid; w->heap = 0; w->module = 0; w->threads = p->threads; w->parent = p->ppid; w->pri = 8; w->flags = 0;
	if (wide) u8_to_u16(base_of(p->path), -1, w->exe, 260);
	else snprintf(((ProcA *)e)->exe, 260, "%s", base_of(p->path));
	return 1;
}
W(BOOL, Process32FirstW, HANDLE h, ProcW *e) { return next_proc(h, e, true, true); }
W(BOOL, Process32NextW, HANDLE h, ProcW *e) { return next_proc(h, e, true, false); }
W(BOOL, Process32First, HANDLE h, ProcA *e) { return next_proc(h, e, false, true); }
W(BOOL, Process32Next, HANDLE h, ProcA *e) { return next_proc(h, e, false, false); }
typedef struct { uint32_t size, module, pid, glbl, proc; uint8_t *base; uint32_t msize; HANDLE h; wchar16 name[256], path[260]; } ModW;
typedef struct { uint32_t size, module, pid, glbl, proc; uint8_t *base; uint32_t msize; HANDLE h; char name[256], path[260]; } ModA;
static BOOL next_mod(HANDLE h, void *e, bool wide, bool first) {
	Obj *o = obj_get(h, H_SNAP);
	if (!o) return 0;
	Snap *s = o->data;
	if (first) s->im = 0;
	if (s->im >= s->nmods) { SETERR(18); return 0; }
	Module *m = s->mods[s->im++];
	uint32_t size;
	memcpy(&size, e, 4);
	if (size < (wide ? sizeof(ModW) : sizeof(ModA))) { SETERR(87); return 0; }
	char path[1200];
	win_of(m->path, path, sizeof path);
	ModW *w = e;
	w->module = 1; w->pid = s->pid; w->glbl = w->proc = 1; w->base = m->base; w->msize = m->size; w->h = m->base;
	if (wide) { u8_to_u16(base_of(m->path), -1, w->name, 256); u8_to_u16(path, -1, w->path, 260); }
	else { ModA *a = e; snprintf(a->name, 256, "%s", base_of(m->path)); snprintf(a->path, 260, "%.259s", path); }
	return 1;
}
W(BOOL, Module32FirstW, HANDLE h, ModW *e) { return next_mod(h, e, true, true); }
W(BOOL, Module32NextW, HANDLE h, ModW *e) { return next_mod(h, e, true, false); }
W(BOOL, Module32First, HANDLE h, ModA *e) { return next_mod(h, e, false, true); }
W(BOOL, Module32Next, HANDLE h, ModA *e) { return next_mod(h, e, false, false); }
typedef struct { uint32_t size, usage, tid, owner; int32_t base, delta; uint32_t flags; } ThreadEntry;
static BOOL next_thread(HANDLE h, ThreadEntry *e, bool first) {
	Obj *o = obj_get(h, H_SNAP);
	if (!o) return 0;
	Snap *s = o->data;
	if (first) s->it = 0;
	if (s->it >= s->ntids) { SETERR(18); return 0; }
	e->usage = 0; e->tid = s->tids[s->it]; e->owner = s->towners[s->it++]; e->base = 8; e->delta = 0; e->flags = 0;
	return 1;
}
W(BOOL, Thread32First, HANDLE h, ThreadEntry *e) { return next_thread(h, e, true); }
W(BOOL, Thread32Next, HANDLE h, ThreadEntry *e) { return next_thread(h, e, false); }

static uint32_t pid_of(HANDLE h) {
	if (h == (HANDLE)-1) return getpid();
	Obj *o = obj_get(h, H_PROCESS);
	return o ? o->count : 0;
}
W(BOOL, EnumProcesses, DWORD *ids, DWORD cb, DWORD *need) {
	Proc *v;
	int n = proc_list(&v), k = 0;
	for (; k < n && (uint32_t)(k + 1) * 4 <= cb; k++) ids[k] = v[k].pid;
	free(v);
	*need = k * 4;
	return 1;
}
ALIAS(K32EnumProcesses, w_EnumProcesses)
W(BOOL, EnumProcessModulesEx, HANDLE p, HANDLE *out, DWORD cb, DWORD *need, DWORD filter) {
	(void)filter;
	uint32_t pid = pid_of(p);
	if (!pid) return 0;
	if (pid != (uint32_t)getpid()) { SETERR(299); return 0; } // memoire d'un autre programme : illisible
	DWORD n = 0;
	if (exe_module) { if (cb >= sizeof *out) out[0] = exe_module->base; n++; }
	for (Module *m = modules; m; m = m->next) if (m != exe_module) { if (cb >= (n + 1) * sizeof *out) out[n] = m->base; n++; }
	*need = n * sizeof *out;
	return 1;
}
ALIAS(K32EnumProcessModulesEx, w_EnumProcessModulesEx)
W(BOOL, EnumProcessModules, HANDLE p, HANDLE *out, DWORD cb, DWORD *need) { return w_EnumProcessModulesEx(p, out, cb, need, 0); }
ALIAS(K32EnumProcessModules, w_EnumProcessModules)
// Chemin Windows du module demande d'un processus (module nul : le programme lui-meme).
static bool module_path(HANDLE p, HANDLE mod, char *out, size_t n) {
	uint32_t pid = pid_of(p);
	Proc info;
	if (!pid) return false;
	if (!mod) {
		if (pid == (uint32_t)getpid()) { snprintf(out, n, "%s", exe_winpath); return true; }
		if (!proc_info(pid, &info)) { SETERR(87); return false; }
		win_of(info.path, out, n);
		return true;
	}
	if (pid == (uint32_t)getpid()) for (Module *m = modules; m; m = m->next) if (m->base == mod) { win_of(m->path, out, n); return true; }
	SETERR(6);
	return false;
}
static const char *win_base(const char *p) { const char *b = strrchr(p, '\\'); return b ? b + 1 : p; }
static DWORD copy_w(const char *s, wchar16 *b, DWORD n) {
	if (!n) return 0;
	int l = u8_to_u16(s, -1, b, n);
	if ((DWORD)l >= n) { b[n - 1] = 0; SETERR(122); return n; }
	return l;
}
static DWORD copy_a(const char *s, char *b, DWORD n) {
	if (!n) return 0;
	size_t l = strlen(s);
	if (l >= n) { memcpy(b, s, n - 1); b[n - 1] = 0; SETERR(122); return n; }
	memcpy(b, s, l + 1);
	return l;
}
#define PSAPI(name, type, copy, expr) \
	W(DWORD, name, HANDLE p, HANDLE mod, type *b, DWORD n) { char t[1200]; return module_path(p, mod, t, sizeof t) ? copy(expr, b, n) : 0; } \
	ALIAS(K32##name, w_##name)
PSAPI(GetModuleBaseNameW, wchar16, copy_w, win_base(t))
PSAPI(GetModuleBaseNameA, char, copy_a, win_base(t))
PSAPI(GetModuleFileNameExW, wchar16, copy_w, t)
PSAPI(GetModuleFileNameExA, char, copy_a, t)
W(DWORD, GetProcessImageFileNameW, HANDLE p, wchar16 *b, DWORD n) { char t[1200], d[1300]; if (!module_path(p, NULL, t, sizeof t)) return 0; snprintf(d, sizeof d, "\\Device\\HarddiskVolume1%s", t + 2); return copy_w(d, b, n); }
ALIAS(K32GetProcessImageFileNameW, w_GetProcessImageFileNameW)
W(DWORD, GetProcessImageFileNameA, HANDLE p, char *b, DWORD n) { char t[1200], d[1300]; if (!module_path(p, NULL, t, sizeof t)) return 0; snprintf(d, sizeof d, "\\Device\\HarddiskVolume1%s", t + 2); return copy_a(d, b, n); }
ALIAS(K32GetProcessImageFileNameA, w_GetProcessImageFileNameA)
W(BOOL, QueryFullProcessImageNameW, HANDLE p, DWORD flags, wchar16 *b, DWORD *n) {
	char t[1200];
	if (!module_path(p, NULL, t, sizeof t)) return 0;
	int l = u8_to_u16(t, -1, NULL, 0);
	if (flags & 1 || (DWORD)l >= *n) { if ((DWORD)l >= *n) { SETERR(122); return 0; } }
	*n = u8_to_u16(t, -1, b, *n);
	return 1;
}
W(BOOL, QueryFullProcessImageNameA, HANDLE p, DWORD flags, char *b, DWORD *n) {
	(void)flags;
	char t[1200];
	if (!module_path(p, NULL, t, sizeof t)) return 0;
	if (strlen(t) >= *n) { SETERR(122); return 0; }
	strcpy(b, t);
	*n = strlen(t);
	return 1;
}
typedef struct { void *base; uint32_t size; void *entry; } ModInfo;
W(BOOL, GetModuleInformation, HANDLE p, HANDLE mod, ModInfo *i, DWORD cb) {
	if (pid_of(p) != (uint32_t)getpid() || cb < sizeof *i) { SETERR(6); return 0; }
	for (Module *m = modules; m; m = m->next) if (m->base == mod || (!mod && m == exe_module)) { *i = (ModInfo){m->base, m->size, m->base + m->entry}; return 1; }
	SETERR(126);
	return 0;
}
ALIAS(K32GetModuleInformation, w_GetModuleInformation)
typedef struct { uint32_t cb, faults; size_t peak_ws, ws, peak_paged, paged, peak_nonpaged, nonpaged, pagefile, peak_pagefile, private_; } MemCounters;
W(BOOL, GetProcessMemoryInfo, HANDLE p, MemCounters *c, DWORD cb) {
	uint32_t pid = pid_of(p);
	if (!pid || cb < offsetof(MemCounters, private_)) { SETERR(87); return 0; }
	char f[64], line[128];
	snprintf(f, sizeof f, "/proc/%u/status", pid);
	FILE *s = fopen(f, "re");
	if (!s) { SETERR(5); return 0; }
	unsigned long long rss = 0, hwm = 0, data = 0;
	while (fgets(line, sizeof line, s)) { sscanf(line, "VmRSS: %llu", &rss); sscanf(line, "VmHWM: %llu", &hwm); sscanf(line, "VmData: %llu", &data); }
	fclose(s);
	MemCounters m = {.cb = cb, .peak_ws = hwm * 1024, .ws = rss * 1024, .pagefile = data * 1024, .peak_pagefile = data * 1024, .private_ = data * 1024};
	memcpy(c, &m, cb < sizeof m ? cb : sizeof m);
	return 1;
}
ALIAS(K32GetProcessMemoryInfo, w_GetProcessMemoryInfo)
W(BOOL, GetProcessHandleCount, HANDLE p, DWORD *n) { (void)p; *n = 64; return 1; }
W(BOOL, GetProcessIoCounters, HANDLE p, uint64_t *c) {
	uint32_t pid = pid_of(p);
	char f[64], line[128];
	unsigned long long v;
	snprintf(f, sizeof f, "/proc/%u/io", pid);
	FILE *s = pid ? fopen(f, "re") : NULL;
	memset(c, 0, 48);
	while (s && fgets(line, sizeof line, s)) {
		if (sscanf(line, "syscr: %llu", &v) == 1) c[0] = v;
		else if (sscanf(line, "syscw: %llu", &v) == 1) c[1] = v;
		else if (sscanf(line, "rchar: %llu", &v) == 1) c[3] = v;
		else if (sscanf(line, "wchar: %llu", &v) == 1) c[4] = v;
	}
	if (s) fclose(s);
	return pid != 0;
}
// La memoire d'un autre programme reste inaccessible ; la sienne se copie (verifiee par le noyau).
static BOOL mem_copy(HANDLE p, const void *src, void *dst, size_t n, size_t *done) {
	if (done) *done = 0;
	if (pid_of(p) != (uint32_t)getpid()) { SETERR(5); return 0; }
	int fd[2];
	size_t o = 0;
	if (pipe2(fd, O_CLOEXEC)) { set_errno_last(); return 0; }
	while (o < n) {
		size_t k = n - o > 4096 ? 4096 : n - o;
		char t[4096];
		if (write(fd[1], (const char *)src + o, k) != (ssize_t)k || read(fd[0], t, k) != (ssize_t)k) break;
		int back[2];
		if (pipe2(back, O_CLOEXEC)) break;
		bool ok = write(back[1], t, k) == (ssize_t)k && read(back[0], (char *)dst + o, k) == (ssize_t)k;
		close(back[0]); close(back[1]);
		if (!ok) break;
		o += k;
	}
	close(fd[0]); close(fd[1]);
	if (done) *done = o;
	if (o < n) SETERR(299);
	return o == n;
}
W(BOOL, ReadProcessMemory, HANDLE p, const void *a, void *b, size_t n, size_t *done) { return mem_copy(p, a, b, n, done); }
W(BOOL, WriteProcessMemory, HANDLE p, void *a, const void *b, size_t n, size_t *done) { return mem_copy(p, b, a, n, done); }
W(BOOL, GetSystemTimes, uint64_t *idle, uint64_t *kernel, uint64_t *user) {
	FILE *f = fopen("/proc/stat", "re");
	unsigned long long u = 0, n = 0, s = 0, i = 0;
	if (f) { if (fscanf(f, "cpu %llu %llu %llu %llu", &u, &n, &s, &i) != 4) i = 0; fclose(f); }
	uint64_t tick = 10000000 / sysconf(_SC_CLK_TCK);
	if (idle) *idle = i * tick;
	if (kernel) *kernel = (s + i) * tick; // Windows compte l'inactivite dans le noyau
	if (user) *user = (u + n) * tick;
	return 1;
}

// --- lecteurs et volumes ------------------------------------------------------------------------------------
static const wchar16 volume_name[] = u"\\\\?\\Volume{4265726f-744f-5300-0000-000000000001}\\";
static BOOL wide_name(const wchar16 *src, wchar16 *b, DWORD n) {
	size_t l = wlen(src);
	if (l >= n) { SETERR(206); return 0; }
	memcpy(b, src, l * 2 + 2);
	return 1;
}
W(BOOL, GetVolumeNameForVolumeMountPointW, const wchar16 *m, wchar16 *b, DWORD n) {
	if (!m || (m[0] | 32) != 'c' || m[1] != ':') { SETERR(3); return 0; }
	return wide_name(volume_name, b, n);
}
W(BOOL, GetVolumeNameForVolumeMountPointA, const char *m, char *b, DWORD n) {
	if (!m || (m[0] | 32) != 'c' || m[1] != ':') { SETERR(3); return 0; }
	if (n < 50) { SETERR(206); return 0; }
	u16_to_u8(volume_name, -1, b, n);
	return 1;
}
W(HANDLE, FindFirstVolumeW, wchar16 *b, DWORD n) {
	if (!wide_name(volume_name, b, n)) return (HANDLE)-1;
	HANDLE h;
	obj_new(H_TOKEN, &h);
	return h;
}
W(BOOL, FindNextVolumeW, HANDLE h, wchar16 *b, DWORD n) { (void)b; (void)n; if (obj_get(h, H_TOKEN)) SETERR(18); return 0; }
W(BOOL, FindVolumeClose, HANDLE h) { return obj_close(h); }
W(BOOL, GetVolumePathNameW, const wchar16 *p, wchar16 *b, DWORD n) {
	wchar16 r[4] = {'C', ':', '\\', 0};
	if (p && p[0] && p[1] == ':') r[0] = towupper(p[0]);
	else { char c[4096]; if (getcwd(c, sizeof c)) { char w[4200]; lin2win(c, w, sizeof w); r[0] = w[0]; } }
	return wide_name(r, b, n);
}
W(BOOL, GetVolumePathNameA, const char *p, char *b, DWORD n) {
	if (n < 4) { SETERR(206); return 0; }
	snprintf(b, n, "%c:\\", p && p[0] && p[1] == ':' ? toupper((uint8_t)p[0]) : 'C');
	return 1;
}
W(BOOL, GetVolumePathNamesForVolumeNameW, const wchar16 *v, wchar16 *b, DWORD n, DWORD *need) {
	(void)v;
	if (need) *need = 5;
	if (n < 5) { SETERR(234); return 0; }
	memcpy(b, u"C:\\\0", 10);
	return 1;
}
W(DWORD, QueryDosDeviceW, const wchar16 *name, wchar16 *b, DWORD n) {
	char *s = name ? u8dup(name) : NULL, t[64];
	int l;
	if (!s) { static const char all[] = "C:\0Z:\0NUL\0"; l = sizeof all; if ((DWORD)l > n) { SETERR(122); return 0; } for (int i = 0; i < l; i++) b[i] = all[i]; return l; }
	bool c = !strcasecmp(s, "C:"), z = !strcasecmp(s, "Z:");
	free(s);
	if (!c && !z) { SETERR(2); return 0; }
	snprintf(t, sizeof t, "\\Device\\HarddiskVolume%d", c ? 1 : 2);
	l = strlen(t) + 2;
	if ((DWORD)l > n) { SETERR(122); return 0; }
	u8_to_u16(t, -1, b, n);
	b[l - 1] = 0;
	return l;
}
BOOL WINAPI w_GetVolumeInformationW(const wchar16 *root, wchar16 *name, DWORD nn, DWORD *serial, DWORD *maxc, DWORD *flags, wchar16 *fs, DWORD nf);
W(BOOL, GetVolumeInformationA, const char *root, char *name, DWORD nn, DWORD *serial, DWORD *maxc, DWORD *flags, char *fs, DWORD nf) {
	wchar16 r[300], vn[261] = {0}, f[261] = {0};
	if (root) u8_to_u16(root, -1, r, 300);
	if (!w_GetVolumeInformationW(root ? r : NULL, name ? vn : NULL, 260, serial, maxc, flags, fs ? f : NULL, 260)) return 0;
	if (name && nn) u16_to_u8(vn, -1, name, nn);
	if (fs && nf) u16_to_u8(f, -1, fs, nf);
	return 1;
}
W(DWORD, GetLogicalDriveStringsA, DWORD n, char *b) {
	if (n < 9) return 9;
	memcpy(b, "C:\\\0Z:\\\0", 9);
	return 8;
}
BOOL WINAPI w_GetDiskFreeSpaceExW(const wchar16 *n, uint64_t *avail, uint64_t *total, uint64_t *fr);
W(BOOL, GetDiskFreeSpaceExA, const char *n, uint64_t *avail, uint64_t *total, uint64_t *fr) {
	wchar16 w[1024];
	if (n) u8_to_u16(n, -1, w, 1023);
	return w_GetDiskFreeSpaceExW(n ? w : NULL, avail, total, fr);
}

// --- ports serie et paralleles : absents, chaque appel le dit ----------------------------------------------------
static BOOL not_comm(HANDLE h) { SETERR(obj_get(h, 0) ? 1 : 6); return 0; }
W(BOOL, SetupComm, HANDLE h, DWORD i, DWORD o) { (void)i; (void)o; return not_comm(h); }
W(BOOL, PurgeComm, HANDLE h, DWORD f) { (void)f; return not_comm(h); }
W(BOOL, ClearCommError, HANDLE h, DWORD *e, void *s) { (void)e; (void)s; return not_comm(h); }
W(BOOL, GetCommModemStatus, HANDLE h, DWORD *s) { (void)s; return not_comm(h); }
W(BOOL, EscapeCommFunction, HANDLE h, DWORD f) { (void)f; return not_comm(h); }
W(BOOL, SetCommMask, HANDLE h, DWORD m) { (void)m; return not_comm(h); }
W(BOOL, GetCommMask, HANDLE h, DWORD *m) { (void)m; return not_comm(h); }
W(BOOL, WaitCommEvent, HANDLE h, DWORD *e, void *ov) { (void)e; (void)ov; return not_comm(h); }
W(BOOL, GetCommTimeouts, HANDLE h, void *t) { (void)t; return not_comm(h); }
W(BOOL, GetCommProperties, HANDLE h, void *p) { (void)p; return not_comm(h); }
W(BOOL, TransmitCommChar, HANDLE h, char c) { (void)c; return not_comm(h); }
W(BOOL, BuildCommDCBW, const wchar16 *d, void *dcb) { (void)d; (void)dcb; SETERR(87); return 0; }
W(BOOL, BuildCommDCBA, const char *d, void *dcb) { (void)d; (void)dcb; SETERR(87); return 0; }
W(BOOL, BuildCommDCBAndTimeoutsW, const wchar16 *d, void *dcb, void *t) { (void)d; (void)dcb; (void)t; SETERR(87); return 0; }
W(BOOL, GetDefaultCommConfigW, const wchar16 *n, void *c, DWORD *size) { (void)n; (void)c; (void)size; SETERR(87); return 0; }
W(BOOL, GetDefaultCommConfigA, const char *n, void *c, DWORD *size) { (void)n; (void)c; (void)size; SETERR(87); return 0; }
W(BOOL, CommConfigDialogW, const wchar16 *n, HANDLE w, void *c) { (void)n; (void)w; (void)c; SETERR(87); return 0; }
W(BOOL, CommConfigDialogA, const char *n, HANDLE w, void *c) { (void)n; (void)w; (void)c; SETERR(87); return 0; }

// --- netapi32 : pas de domaine, pas d'annuaire ------------------------------------------------------------------
W(DWORD, NetGetDCName, const wchar16 *server, const wchar16 *domain, void **buf) { (void)server; (void)domain; if (buf) *buf = NULL; return 2453; } // NERR_DCNotFound
W(DWORD, NetGetAnyDCName, const wchar16 *server, const wchar16 *domain, void **buf) { (void)server; (void)domain; if (buf) *buf = NULL; return 1355; }
W(DWORD, NetUserGetInfo, const wchar16 *server, const wchar16 *user, DWORD level, void **buf) { (void)server; (void)user; (void)level; if (buf) *buf = NULL; return 2221; } // NERR_UserNotFound
W(DWORD, NetWkstaGetInfo, const wchar16 *server, DWORD level, void **buf) { (void)server; (void)level; if (buf) *buf = NULL; return 50; }
W(DWORD, NetApiBufferFree, void *p) { heap_free(p); return 0; }
W(DWORD, NetGetJoinInformation, const wchar16 *server, wchar16 **name, int *status) {
	(void)server;
	*name = heap_alloc(20, true);
	u8_to_u16("WORKGROUP", -1, *name, 10);
	*status = 2; // groupe de travail
	return 0;
}
