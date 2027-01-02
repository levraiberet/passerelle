// advapi32 : le gestionnaire de services. Un service est un programme ordinaire de l'utilisateur, sans aucun droit
// de plus, lance par StartService : sa configuration est dans le registre, comme sous Windows, et son etat dans
// C:\Windows\Services (un verrou tenu tant qu'il vit, son etat, les ordres recus). Il s'arrete avec le bac a sable
// du programme qui l'a lance ; rien ne le relance au demarrage de la machine. Aussi : sc.exe et schtasks.exe.
#include "com.h"
#include <dirent.h>
#include <sys/file.h>
#include <time.h>

#define HKLM ((HANDLE)(uintptr_t)0x80000002u)
#define KEY "SYSTEM\\CurrentControlSet\\Services"
#define TASKS "Software\\Microsoft\\Windows\\CurrentVersion\\Installer\\Beret\\Tasks"
extern WINAPI long w_RegCreateKeyExA(HANDLE, const char *, DWORD, char *, DWORD, DWORD, void *, HANDLE *, DWORD *);
extern WINAPI long w_RegOpenKeyExA(HANDLE, const char *, DWORD, DWORD, HANDLE *);
extern WINAPI long w_RegSetValueExA(HANDLE, const char *, DWORD, DWORD, const void *, DWORD);
extern WINAPI long w_RegQueryValueExA(HANDLE, const char *, DWORD *, DWORD *, void *, DWORD *);
extern WINAPI long w_RegDeleteValueA(HANDLE, const char *);
extern WINAPI long w_RegDeleteKeyExA(HANDLE, const char *, DWORD, DWORD);
extern WINAPI long w_RegEnumKeyExA(HANDLE, DWORD, char *, DWORD *, DWORD *, char *, DWORD *, void *);
extern WINAPI long w_RegCloseKey(HANDLE);
extern WINAPI DWORD w_WaitForSingleObject(HANDLE, DWORD);
extern WINAPI BOOL w_CloseHandle(HANDLE);
extern WINAPI void w_Sleep(DWORD);

typedef struct { DWORD type, state, accept, exit, specific, checkpoint, hint; } Status;
typedef struct { Status s; DWORD pid, done; } SvcState; // done : ordres traites
enum { STOPPED = 1, START_PENDING, STOP_PENDING, RUNNING };

// --- configuration -------------------------------------------------------------------------------------------------------
static bool name_ok(const char *n) { return n && *n && strlen(n) <= 200 && !strchr(n, '\\') && !strchr(n, '/'); }
static bool key_of(const char *name, DWORD sam, bool create, HANDLE *h) {
	if (!name_ok(name)) return false;
	char p[400];
	snprintf(p, sizeof p, KEY "\\%s", name);
	DWORD d;
	return create ? !w_RegCreateKeyExA(HKLM, p, 0, NULL, 0, sam | 0x100, NULL, h, &d) : !w_RegOpenKeyExA(HKLM, p, 0, sam | 0x100, h);
}
static DWORD cfg_num(HANDLE h, const char *v, DWORD def) {
	DWORD n = 4, t, r = def;
	if (w_RegQueryValueExA(h, v, NULL, &t, &r, &n) || t != 4) return def;
	return r;
}
static char *cfg_str(HANDLE h, const char *v) {
	DWORD n = 8192, t;
	char *b = calloc(n + 2, 1);
	if (w_RegQueryValueExA(h, v, NULL, &t, b, &n)) *b = 0;
	return b;
}
static void set_str(HANDLE h, const char *v, DWORD type, const char *s) { if (s) w_RegSetValueExA(h, v, 0, type, s, strlen(s) + 1); }
static void set_num(HANDLE h, const char *v, DWORD n) { w_RegSetValueExA(h, v, 0, 4, &n, 4); }
bool svc_exists(const char *name) {
	HANDLE h;
	if (!key_of(name, 0x20019, false, &h)) return false;
	char *p = cfg_str(h, "ImagePath");
	bool ok = *p;
	free(p);
	w_RegCloseKey(h);
	return ok;
}
static void config_write(HANDLE h, const char *display, DWORD type, DWORD start, DWORD error, const char *image, const char *deps, const char *user) {
	if (type != 0xffffffffu) set_num(h, "Type", type);
	if (start != 0xffffffffu) set_num(h, "Start", start);
	if (error != 0xffffffffu) set_num(h, "ErrorControl", error);
	set_str(h, "ImagePath", 2, image);
	set_str(h, "DisplayName", 1, display);
	set_str(h, "ObjectName", 1, user);
	if (deps) { // suite de chaines ; « [~] » separe dans les paquets MSI
		size_t n = 0;
		while (deps[n]) n += strlen(deps + n) + 1;
		w_RegSetValueExA(h, "DependOnService", 0, 7, deps, n + 1);
	}
}
bool svc_create(const char *name, const char *display, uint32_t type, uint32_t start, const char *image, const char *deps, const char *description) {
	HANDLE h;
	if (!key_of(name, 0x2001f, true, &h)) return false;
	config_write(h, display && *display ? display : name, type, start, 1, image, NULL, "LocalSystem");
	(void)deps;
	if (description && *description) set_str(h, "Description", 1, description);
	w_RegCloseKey(h);
	return true;
}

// --- etat ----------------------------------------------------------------------------------------------------------------
static void state_path(const char *name, const char *ext, char *out, size_t n) {
	char low[256];
	size_t i = 0;
	for (; name[i] && i < sizeof low - 1; i++) low[i] = name[i] >= 'A' && name[i] <= 'Z' ? name[i] + 32 : name[i] == '/' ? '_' : name[i];
	low[i] = 0;
	snprintf(out, n, "%s/Windows/Services", c_root);
	mkdir(out, 0755);
	snprintf(out, n, "%s/Windows/Services/%s.%s", c_root, low, ext);
}
static bool running(const char *name) {
	char p[900];
	state_path(name, "lock", p, sizeof p);
	int fd = open(p, O_RDWR | O_CLOEXEC);
	if (fd < 0) return false;
	bool held = flock(fd, LOCK_EX | LOCK_NB) && errno == EWOULDBLOCK;
	close(fd);
	return held;
}
static void state_write(const char *name, const SvcState *s) {
	char p[900], t[920];
	state_path(name, "state", p, sizeof p);
	snprintf(t, sizeof t, "%s.tmp", p);
	int fd = open(t, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
	if (fd < 0) return;
	bool ok = write(fd, s, sizeof *s) == sizeof *s;
	close(fd);
	if (ok) rename(t, p);
}
static void state_read(const char *name, SvcState *s) {
	char p[900];
	state_path(name, "state", p, sizeof p);
	int fd = open(p, O_RDONLY | O_CLOEXEC);
	if (fd < 0 || read(fd, s, sizeof *s) != sizeof *s) memset(s, 0, sizeof *s);
	if (fd >= 0) close(fd);
}
static void current(const char *name, SvcState *s) { // ce qu'on en dit : arrete des que le processus n'est plus la
	state_read(name, s);
	HANDLE h;
	DWORD type = 0x10;
	if (key_of(name, 0x20019, false, &h)) { type = cfg_num(h, "Type", 0x10); w_RegCloseKey(h); }
	if (!s->s.state || (!running(name) && s->s.state != START_PENDING)) {
		DWORD code = s->s.state && s->s.state != STOPPED ? 1067 : s->s.state ? s->s.exit : 1077, specific = s->s.specific;
		*s = (SvcState){{type, STOPPED, 0, code, specific, 0, 0}, 0, 0};
	}
}

// --- demarrage et ordres -------------------------------------------------------------------------------------------------
static int start(const char *name, int argc, const char *const *argv, bool wait) {
	HANDLE h;
	if (!key_of(name, 0x20019, false, &h)) return 1060;
	char *image = cfg_str(h, "ImagePath");
	DWORD how = cfg_num(h, "Start", 3);
	w_RegCloseKey(h);
	int err = !*image ? 1060 : how == 4 ? 1058 : running(name) ? 1056 : 0;
	if (!err) {
		char p[900];
		state_path(name, "args", p, sizeof p);
		FILE *f = fopen(p, "we");
		for (int i = 0; f && i < argc; i++) fwrite(argv[i], 1, strlen(argv[i]) + 1, f);
		if (f) fclose(f);
		state_path(name, "ctl", p, sizeof p);
		unlink(p);
		SvcState s = {{0x10, START_PENDING, 0, 0, 0, 0, 30000}, 0, 0};
		state_write(name, &s);
		int null = open("/dev/null", O_RDWR | O_CLOEXEC);
		env_set("PASSERELLE_SERVICE", name);
		HANDLE proc = spawn_line(NULL, image, NULL, null, null);
		env_set("PASSERELLE_SERVICE", NULL);
		if (null >= 0) close(null);
		if (!proc) err = 2;
		else {
			for (int i = 0; wait && i < 3000; i++) {
				state_read(name, &s);
				if (s.pid && s.s.state != START_PENDING) break;
				if (!w_WaitForSingleObject(proc, 0)) { state_read(name, &s); err = s.pid && s.s.state == STOPPED && !s.s.exit ? 0 : 1053; break; }
				w_Sleep(10);
			}
			if (wait && !err && s.s.state == START_PENDING) err = 1053;
			w_CloseHandle(proc);
		}
		if (err) { s = (SvcState){{0x10, STOPPED, 0, err, 0, 0, 0}, 0, 0}; state_write(name, &s); }
	}
	free(image);
	return err;
}
static int control(const char *name, DWORD code, Status *out) {
	SvcState s;
	current(name, &s);
	if (out) *out = s.s;
	if (s.s.state == STOPPED) return 1062;
	DWORD need = code == 1 ? 1 : code == 2 || code == 3 ? 2 : code == 5 ? 4 : code == 6 ? 8 : 0;
	if (need && !(s.s.accept & need)) return 1052;
	if (!need && code != 4 && code < 128) return 87;
	if (s.s.state == START_PENDING || s.s.state == STOP_PENDING) return 1061;
	char p[900];
	state_path(name, "ctl", p, sizeof p);
	int fd = open(p, O_WRONLY | O_CREAT | O_APPEND | O_CLOEXEC, 0644);
	if (fd < 0 || write(fd, &code, 4) != 4) { if (fd >= 0) close(fd); return 5; }
	DWORD want = lseek(fd, 0, SEEK_CUR) / 4;
	close(fd);
	int i = 0;
	for (; i < 3000; i++) {
		current(name, &s);
		if (s.s.state == STOPPED || s.done >= want) break;
		w_Sleep(10);
	}
	if (out) *out = s.s;
	return i == 3000 ? 1053 : 0;
}
bool svc_start(const char *name, const char *args, bool wait) {
	const char *v[] = {args};
	return !start(name, args && *args ? 1 : 0, v, wait);
}
bool svc_stop(const char *name, bool wait) {
	if (!running(name)) return false;
	if (control(name, 1, NULL)) return false;
	for (int i = 0; wait && i < 3000 && running(name); i++) w_Sleep(10);
	return true;
}
bool svc_delete(const char *name) {
	HANDLE h;
	if (!key_of(name, 0x2001f, false, &h)) return false;
	char sub[300];
	DWORD n;
	for (int i = 0; i < 64 && (n = sizeof sub, !w_RegEnumKeyExA(h, 0, sub, &n, NULL, NULL, NULL, NULL)); i++) w_RegDeleteKeyExA(h, sub, 0x100, 0);
	w_RegCloseKey(h);
	char p[900];
	snprintf(p, sizeof p, KEY "\\%s", name);
	w_RegDeleteKeyExA(HKLM, p, 0x100, 0);
	static const char *const ext[] = {"state", "ctl", "args", "lock"};
	if (!running(name)) for (int i = 0; i < 4; i++) { state_path(name, ext[i], p, sizeof p); unlink(p); }
	return true;
}

// --- dans le service lui-meme ---------------------------------------------------------------------------------------------
typedef struct { const void *name; void *proc; } Entry;
static char service[256];
static int lockfd = -1;
static SvcState mine;
static pthread_mutex_t ml = PTHREAD_MUTEX_INITIALIZER;
static struct { void *fn, *ctx; bool ex; } handler;
static struct { void *fn; int argc; void **argv; } launch;
static DWORD WINAPI service_thread(void *p) {
	((void (WINAPI *)(DWORD, void **))launch.fn)(launch.argc, launch.argv);
	return 0;
}
// Le bac a sable ne finit qu'avec son dernier processus : un service qui reste seul empecherait l'installateur
// de rendre la main. Il vit donc tant qu'un programme de la session tourne (sauf lance par « sc start »).
static bool only_services(void) {
	DIR *d = opendir("/proc");
	if (!d) return false;
	bool only = true;
	for (struct dirent *e; only && (e = readdir(d));) {
		int pid = atoi(e->d_name);
		if (pid <= 1 || pid == getpid()) continue;
		char p[64], l[900];
		snprintf(p, sizeof p, "/proc/%d/fd", pid);
		DIR *f = opendir(p);
		bool svc = false;
		for (struct dirent *x; f && !svc && (x = readdir(f));) {
			ssize_t n = readlinkat(dirfd(f), x->d_name, l, sizeof l - 1);
			if (n > 0) { l[n] = 0; svc = n > 5 && strstr(l, "/Windows/Services/") && !strcmp(l + n - 5, ".lock"); }
		}
		if (f) closedir(f);
		only = svc;
	}
	closedir(d);
	return only;
}
static BOOL dispatcher(const Entry *t, bool wide) {
	const char *e = env_get("PASSERELLE_SERVICE");
	if (!e || !name_ok(e) || lockfd >= 0) { SETERR(1063); return 0; } // lance par l'utilisateur, pas par les services
	snprintf(service, sizeof service, "%s", e);
	env_set("PASSERELLE_SERVICE", NULL); // ses propres fils ne sont pas des services
	if (!t || !t->proc) { SETERR(13); return 0; }
	char p[900];
	state_path(service, "lock", p, sizeof p);
	lockfd = open(p, O_RDWR | O_CREAT | O_CLOEXEC, 0644);
	if (lockfd < 0 || flock(lockfd, LOCK_EX | LOCK_NB)) { if (lockfd >= 0) close(lockfd), lockfd = -1; SETERR(1056); return 0; }
	const Entry *pick = t;
	for (const Entry *x = t; x->proc; x++) {
		char *n = wide ? u8dup(x->name) : strdup(x->name ? x->name : "");
		if (n && !strcasecmp(n, service)) pick = x;
		free(n);
	}
	// les arguments de ServiceMain : le nom, puis ceux de StartService
	static char raw[8192];
	state_path(service, "args", p, sizeof p);
	FILE *f = fopen(p, "re");
	size_t len = f ? fread(raw, 1, sizeof raw - 1, f) : 0;
	if (f) fclose(f);
	raw[len] = 0;
	static void *argv[64];
	int n = 0;
	argv[n++] = wide ? (void *)u16dup(service) : (void *)service;
	for (char *a = raw; a < raw + len && n < 63; a += strlen(a) + 1) argv[n++] = wide ? (void *)u16dup(a) : (void *)a;
	launch.fn = pick->proc; launch.argc = n; launch.argv = argv;
	pthread_mutex_lock(&ml);
	mine = (SvcState){{0x10, START_PENDING, 0, 0, 0, 0, 30000}, (DWORD)getpid(), 0};
	state_write(service, &mine);
	pthread_mutex_unlock(&ml);
	DWORD tid;
	HANDLE th = thread_create(1 << 20, (void *)service_thread, NULL, 0, &tid);
	if (!th) { SETERR(8); return 0; }
	state_path(service, "ctl", p, sizeof p);
	bool keep = env_get("PASSERELLE_SERVICE_GARDE") != NULL;
	int alone = 0, closing = 0;
	for (int tick = 0;; tick++) {
		pthread_mutex_lock(&ml);
		bool stopped = mine.s.state == STOPPED;
		DWORD done = mine.done;
		pthread_mutex_unlock(&ml);
		if (stopped) break;
		DWORD code = 0;
		int fd = open(p, O_RDONLY | O_CLOEXEC);
		bool got = fd >= 0 && pread(fd, &code, 4, (off_t)done * 4) == 4;
		if (fd >= 0) close(fd);
		if (!got) {
			w_Sleep(30);
			if (closing && ++closing > 150) break; // 5 s pour s'arreter
			if (keep || closing || tick % 16) continue;
			alone = only_services() ? alone + 1 : 0;
			if (alone < 3) continue;
			closing = 1;
			code = 1; // SERVICE_CONTROL_STOP
		}
		if (handler.fn) {
			if (handler.ex) ((DWORD (WINAPI *)(DWORD, DWORD, void *, void *))handler.fn)(code, 0, NULL, handler.ctx);
			else ((void (WINAPI *)(DWORD))handler.fn)(code);
		}
		if (closing) continue;
		pthread_mutex_lock(&ml);
		mine.done = done + 1;
		state_write(service, &mine);
		pthread_mutex_unlock(&ml);
	}
	if (closing) {
		pthread_mutex_lock(&ml);
		mine.s.state = STOPPED;
		state_write(service, &mine);
		pthread_mutex_unlock(&ml);
	}
	close(lockfd);
	lockfd = -1;
	w_CloseHandle(th);
	return 1;
}
W(BOOL, StartServiceCtrlDispatcherW, const Entry *t) { return dispatcher(t, true); }
W(BOOL, StartServiceCtrlDispatcherA, const Entry *t) { return dispatcher(t, false); }
#define STATUS_HANDLE ((HANDLE)(uintptr_t)0x5d000001)
static HANDLE set_handler(void *fn, void *ctx, bool ex) {
	if (lockfd < 0 || !fn) { SETERR(lockfd < 0 ? 1060 : 87); return NULL; }
	handler.fn = fn; handler.ctx = ctx; handler.ex = ex;
	return STATUS_HANDLE;
}
W(HANDLE, RegisterServiceCtrlHandlerW, const wchar16 *n, void *f) { return set_handler(f, NULL, false); }
W(HANDLE, RegisterServiceCtrlHandlerA, const char *n, void *f) { return set_handler(f, NULL, false); }
W(HANDLE, RegisterServiceCtrlHandlerExW, const wchar16 *n, void *f, void *c) { return set_handler(f, c, true); }
W(HANDLE, RegisterServiceCtrlHandlerExA, const char *n, void *f, void *c) { return set_handler(f, c, true); }
W(BOOL, SetServiceStatus, HANDLE h, const Status *s) {
	if (h != STATUS_HANDLE || lockfd < 0) { SETERR(6); return 0; }
	if (!s || s->state < 1 || s->state > 7) { SETERR(13); return 0; }
	pthread_mutex_lock(&ml);
	mine.s = *s;
	state_write(service, &mine);
	pthread_mutex_unlock(&ml);
	return 1;
}

// --- gestionnaire ----------------------------------------------------------------------------------------------------------
typedef struct { bool used, manager; char name[208]; } Svc;
static Svc handles[256];
static pthread_mutex_t hl = PTHREAD_MUTEX_INITIALIZER;
#define HBASE 0x5c000000u
static HANDLE handle_new(bool manager, const char *name) {
	pthread_mutex_lock(&hl);
	int i = 0;
	while (i < 256 && handles[i].used) i++;
	if (i < 256) { handles[i] = (Svc){true, manager, ""}; snprintf(handles[i].name, sizeof handles[i].name, "%s", name); }
	pthread_mutex_unlock(&hl);
	if (i == 256) { SETERR(8); return NULL; }
	return (HANDLE)(uintptr_t)(HBASE + 4 * i);
}
static Svc *svc_of(HANDLE h, bool manager) {
	uintptr_t i = ((uintptr_t)h - HBASE) / 4;
	if (i >= 256 || !handles[i].used || handles[i].manager != manager) { SETERR(6); return NULL; }
	return &handles[i];
}
static BOOL fail(int err) { if (err) SETERR(err); return !err; }
W(HANDLE, OpenSCManagerW, const wchar16 *m, const wchar16 *db, DWORD access) {
	if (m && *m && !(m[0] == '.' && !m[1])) { SETERR(1722); return NULL; } // pas de machine distante
	return handle_new(true, "");
}
W(HANDLE, OpenSCManagerA, const char *m, const char *db, DWORD access) {
	if (m && *m && strcmp(m, ".")) { SETERR(1722); return NULL; }
	return handle_new(true, "");
}
static HANDLE open_service(HANDLE scm, const char *n) {
	if (!svc_of(scm, true)) return NULL;
	if (!n || !svc_exists(n)) { SETERR(1060); return NULL; }
	return handle_new(false, n);
}
W(HANDLE, OpenServiceW, HANDLE scm, const wchar16 *n, DWORD a) { char *u = u8dup(n); HANDLE h = open_service(scm, u); free(u); return h; }
W(HANDLE, OpenServiceA, HANDLE scm, const char *n, DWORD a) { return open_service(scm, n); }
static HANDLE create(HANDLE scm, const char *n, const char *display, DWORD type, DWORD how, DWORD error, const char *image, const char *deps, const char *user) {
	if (!svc_of(scm, true)) return NULL;
	if (!name_ok(n) || !image || !*image) { SETERR(!name_ok(n) ? 123 : 87); return NULL; }
	if (type & 0x0f) { SETERR(5); return NULL; } // pilotes : jamais
	if (svc_exists(n)) { SETERR(1073); return NULL; }
	HANDLE h;
	if (!key_of(n, 0x2001f, true, &h)) { SETERR(5); return NULL; }
	config_write(h, display && *display ? display : n, type, how, error, image, deps, user && *user ? user : "LocalSystem");
	w_RegCloseKey(h);
	return handle_new(false, n);
}
static char *u8list(const wchar16 *w) { // suite de chaines terminee par un double zero
	if (!w) return NULL;
	size_t n = 0;
	while (w[n]) n += wlen(w + n) + 1;
	char *o = calloc(n * 3 + 2, 1);
	u16_to_u8(w, n + 1, o, n * 3 + 2);
	return o;
}
W(HANDLE, CreateServiceW, HANDLE scm, const wchar16 *n, const wchar16 *d, DWORD access, DWORD type, DWORD how, DWORD error, const wchar16 *path, const wchar16 *group, DWORD *tag, const wchar16 *deps, const wchar16 *user, const wchar16 *pw) {
	char *a = u8dup(n), *b = u8dup(d), *c = u8dup(path), *e = u8list(deps), *f = u8dup(user);
	HANDLE h = create(scm, a, b, type, how, error, c, e, f);
	free(a); free(b); free(c); free(e); free(f);
	return h;
}
W(HANDLE, CreateServiceA, HANDLE scm, const char *n, const char *d, DWORD access, DWORD type, DWORD how, DWORD error, const char *path, const char *group, DWORD *tag, const char *deps, const char *user, const char *pw) {
	return create(scm, n, d, type, how, error, path, deps, user);
}
W(BOOL, CloseServiceHandle, HANDLE h) {
	uintptr_t i = ((uintptr_t)h - HBASE) / 4;
	if (i >= 256 || !handles[i].used) return fail(6);
	handles[i].used = false;
	return 1;
}
W(BOOL, DeleteService, HANDLE h) {
	Svc *s = svc_of(h, false);
	if (!s) return 0;
	return fail(svc_delete(s->name) ? 0 : 1060);
}
W(BOOL, StartServiceW, HANDLE h, DWORD n, const wchar16 *const *argv) {
	Svc *s = svc_of(h, false);
	if (!s) return 0;
	char *a[32] = {0};
	int k = 0;
	for (; argv && k < (int)n && k < 32; k++) a[k] = u8dup(argv[k]);
	int err = start(s->name, k, (const char *const *)a, true);
	for (int i = 0; i < k; i++) free(a[i]);
	return fail(err);
}
W(BOOL, StartServiceA, HANDLE h, DWORD n, const char *const *argv) {
	Svc *s = svc_of(h, false);
	return s ? fail(start(s->name, argv ? n > 32 ? 32 : n : 0, argv, true)) : 0;
}
W(BOOL, ControlService, HANDLE h, DWORD code, Status *out) {
	Svc *s = svc_of(h, false);
	return s ? fail(control(s->name, code, out)) : 0;
}
W(BOOL, ControlServiceExW, HANDLE h, DWORD code, DWORD level, void *params) {
	Svc *s = svc_of(h, false);
	if (!s || level != 1 || !params) return s ? fail(87) : 0;
	struct { DWORD reason; void *comment; struct { Status s; DWORD pid, flags; } st; } *p = params;
	return fail(control(s->name, code, &p->st.s));
}
W(BOOL, QueryServiceStatus, HANDLE h, Status *out) {
	Svc *s = svc_of(h, false);
	if (!s || !out) return 0;
	SvcState st;
	current(s->name, &st);
	*out = st.s;
	return 1;
}
typedef struct { Status s; DWORD pid, flags; } StatusProcess;
W(BOOL, QueryServiceStatusEx, HANDLE h, int level, StatusProcess *out, DWORD n, DWORD *need) {
	Svc *s = svc_of(h, false);
	if (!s) return 0;
	if (need) *need = sizeof *out;
	if (level) return fail(124);
	if (!out || n < sizeof *out) return fail(122);
	SvcState st;
	current(s->name, &st);
	*out = (StatusProcess){st.s, st.s.state == STOPPED ? 0 : st.pid, 0};
	return 1;
}
// Les structures a chaines : les champs, puis les textes a la suite dans le meme tampon.
typedef struct { uint8_t *base; size_t at, room; bool wide; } Out;
static void *put(Out *o, const char *s, size_t n) { // n : octets UTF-8 a copier, zeros compris
	size_t units = o->wide ? (size_t)u8_to_u16(s, n, NULL, 0) * 2 : n;
	void *at = NULL;
	if (o->base && o->at + units <= o->room) {
		at = o->base + o->at;
		if (o->wide) u8_to_u16(s, n, at, units / 2);
		else memcpy(at, s, n);
	}
	o->at += units;
	return at;
}
static void *put_s(Out *o, const char *s) { return put(o, s, strlen(s) + 1); }
typedef struct { DWORD type, start, error; void *path, *group; DWORD tag; void *deps, *user, *display; } Config;
static BOOL query_config(HANDLE h, Config *c, DWORD n, DWORD *need, bool wide) {
	Svc *s = svc_of(h, false);
	HANDLE k;
	if (!s) return 0;
	if (!key_of(s->name, 0x20019, false, &k)) return fail(1060);
	Out o = {(uint8_t *)c, sizeof *c, n, wide};
	Config r = {.type = cfg_num(k, "Type", 0x10), .start = cfg_num(k, "Start", 3), .error = cfg_num(k, "ErrorControl", 1)};
	char *path = cfg_str(k, "ImagePath"), *user = cfg_str(k, "ObjectName"), *display = cfg_str(k, "DisplayName");
	r.path = put_s(&o, path);
	r.group = put_s(&o, "");
	r.deps = put(&o, "\0", 2);
	r.user = put_s(&o, user);
	r.display = put_s(&o, display);
	free(path); free(user); free(display);
	w_RegCloseKey(k);
	if (need) *need = o.at;
	if (!c || n < o.at) return fail(122);
	*c = r;
	return 1;
}
W(BOOL, QueryServiceConfigW, HANDLE h, Config *c, DWORD n, DWORD *need) { return query_config(h, c, n, need, true); }
W(BOOL, QueryServiceConfigA, HANDLE h, Config *c, DWORD n, DWORD *need) { return query_config(h, c, n, need, false); }
static BOOL change(HANDLE h, DWORD type, DWORD how, DWORD error, const char *path, const char *deps, const char *user, const char *display) {
	Svc *s = svc_of(h, false);
	HANDLE k;
	if (!s) return 0;
	if (!key_of(s->name, 0x2001f, false, &k)) return fail(1060);
	config_write(k, display, type, how, error, path, deps, user);
	w_RegCloseKey(k);
	return 1;
}
W(BOOL, ChangeServiceConfigW, HANDLE h, DWORD type, DWORD how, DWORD error, const wchar16 *path, const wchar16 *group, DWORD *tag, const wchar16 *deps, const wchar16 *user, const wchar16 *pw, const wchar16 *display) {
	char *a = u8dup(path), *b = u8list(deps), *c = u8dup(user), *d = u8dup(display);
	BOOL r = change(h, type, how, error, a, b, c, d);
	free(a); free(b); free(c); free(d);
	return r;
}
W(BOOL, ChangeServiceConfigA, HANDLE h, DWORD type, DWORD how, DWORD error, const char *path, const char *group, DWORD *tag, const char *deps, const char *user, const char *pw, const char *display) {
	return change(h, type, how, error, path, deps, user, display);
}
// Description gardee ; les actions en cas d'echec et les autres reglages sont refuses (rien ne les appliquerait),
// sauf la description et le demarrage retarde, sans effet sur le fonctionnement.
static BOOL change2(HANDLE h, DWORD level, const void *info, bool wide) {
	Svc *s = svc_of(h, false);
	HANDLE k;
	if (!s) return 0;
	if (level == 3) return 1;
	if (level != 1 || !info) return fail(124);
	const void *text = *(const void *const *)info;
	if (!text) return 1;
	if (!key_of(s->name, 0x2001f, false, &k)) return fail(1060);
	char *d = wide ? u8dup(text) : strdup(text);
	set_str(k, "Description", 1, d);
	free(d);
	w_RegCloseKey(k);
	return 1;
}
W(BOOL, ChangeServiceConfig2W, HANDLE h, DWORD level, const void *info) { return change2(h, level, info, true); }
W(BOOL, ChangeServiceConfig2A, HANDLE h, DWORD level, const void *info) { return change2(h, level, info, false); }
typedef struct { void *name, *display; StatusProcess s; } EnumEntry;
W(BOOL, EnumServicesStatusExW, HANDLE scm, int level, DWORD type, DWORD state, uint8_t *b, DWORD n, DWORD *need, DWORD *count, DWORD *resume, const wchar16 *group) {
	if (!svc_of(scm, true)) return 0;
	if (level) return fail(124);
	char name[300];
	DWORD first = resume ? *resume : 0, total = 0, listed = 0, i = 0, fit = 0;
	HANDLE top;
	*need = 0; *count = 0;
	if (w_RegOpenKeyExA(HKLM, KEY, 0, 0x20019 | 0x100, &top)) return 1;
	// les entrees en tete du tampon, les textes a la fin
	size_t tail = n;
	DWORD len, k = 0;
	for (; (len = sizeof name, !w_RegEnumKeyExA(top, i, name, &len, NULL, NULL, NULL, NULL)); i++) {
		if (!svc_exists(name)) continue;
		SvcState st;
		current(name, &st);
		if (!(state & (st.s.state == STOPPED ? 2 : 1))) continue;
		if (k++ < first) continue;
		HANDLE h;
		if (!key_of(name, 0x20019, false, &h)) continue;
		char *display = cfg_str(h, "DisplayName");
		w_RegCloseKey(h);
		size_t nn = u8_to_u16(name, strlen(name) + 1, NULL, 0) * 2, dn = u8_to_u16(display, strlen(display) + 1, NULL, 0) * 2;
		size_t head = (size_t)(listed + 1) * sizeof(EnumEntry);
		if (!fit && b && head + nn + dn <= tail) {
			tail -= nn; u8_to_u16(name, strlen(name) + 1, (wchar16 *)(b + tail), nn / 2);
			wchar16 *np = (wchar16 *)(b + tail);
			tail -= dn; u8_to_u16(display, strlen(display) + 1, (wchar16 *)(b + tail), dn / 2);
			((EnumEntry *)b)[listed++] = (EnumEntry){np, b + tail, {st.s, st.s.state == STOPPED ? 0 : st.pid, 0}};
		} else { fit = 1; total += sizeof(EnumEntry) + nn + dn; }
		free(display);
	}
	w_RegCloseKey(top);
	*count = listed;
	*need = total;
	if (resume) *resume = fit ? first + listed : 0;
	return fail(fit ? 234 : 0);
}
static BOOL display_name(HANDLE scm, const char *want, char *out, DWORD cap, bool by_display) {
	if (!svc_of(scm, true)) return 0;
	HANDLE top, h;
	if (!by_display) {
		if (!svc_exists(want) || !key_of(want, 0x20019, false, &h)) return fail(1060);
		char *d = cfg_str(h, "DisplayName");
		snprintf(out, cap, "%s", d);
		free(d);
		w_RegCloseKey(h);
		return 1;
	}
	if (w_RegOpenKeyExA(HKLM, KEY, 0, 0x20019 | 0x100, &top)) return fail(1060);
	char name[300];
	bool found = false;
	for (DWORD i = 0, len; !found && (len = sizeof name, !w_RegEnumKeyExA(top, i, name, &len, NULL, NULL, NULL, NULL)); i++) {
		if (!key_of(name, 0x20019, false, &h)) continue;
		char *d = cfg_str(h, "DisplayName");
		found = !strcasecmp(d, want);
		free(d);
		w_RegCloseKey(h);
	}
	w_RegCloseKey(top);
	if (found) snprintf(out, cap, "%s", name);
	return fail(found ? 0 : 1060);
}
static BOOL name_w(HANDLE scm, const wchar16 *want, wchar16 *out, DWORD *n, bool by_display) {
	char *u = u8dup(want), r[600];
	BOOL ok = u && display_name(scm, u, r, sizeof r, by_display);
	free(u);
	if (!ok) return 0;
	DWORD len = u8_to_u16(r, strlen(r), NULL, 0);
	if (!out || *n <= len) { *n = len; return fail(122); }
	u8_to_u16(r, -1, out, *n);
	*n = len;
	return 1;
}
W(BOOL, GetServiceDisplayNameW, HANDLE scm, const wchar16 *name, wchar16 *out, DWORD *n) { return name_w(scm, name, out, n, false); }
W(BOOL, GetServiceKeyNameW, HANDLE scm, const wchar16 *display, wchar16 *out, DWORD *n) { return name_w(scm, display, out, n, true); }
W(HANDLE, LockServiceDatabase, HANDLE scm) { return svc_of(scm, true) ? (HANDLE)1 : NULL; }
W(BOOL, UnlockServiceDatabase, HANDLE lock) { return lock == (HANDLE)1; }

// --- sc.exe ------------------------------------------------------------------------------------------------------------------
static int sc_error(const char *what, int err) { printf("[SC] %s ÉCHEC %d\n", what, err); return err; }
static void sc_show(const char *name) {
	SvcState s;
	current(name, &s);
	static const char *const st[] = {"?", "STOPPED", "START_PENDING", "STOP_PENDING", "RUNNING", "CONTINUE_PENDING", "PAUSE_PENDING", "PAUSED"};
	printf("SERVICE_NAME: %s\n        STATE              : %u  %s\n        WIN32_EXIT_CODE    : %u\n", name, s.s.state, st[s.s.state < 8 ? s.s.state : 0], s.s.exit);
}
int sc_main(int argc, char **argv) {
	if (argc && !strncmp(argv[0], "\\\\", 2)) return sc_error("OpenSCManager", 1722);
	if (argc < 2) { printf("usage : sc create|delete|start|stop|query|config nom [binPath= ...] [start= auto|demand|disabled] [DisplayName= ...]\n"); return 1639; }
	env_set("PASSERELLE_SERVICE_GARDE", "1"); // demande a la main : le service reste jusqu'a « sc stop »
	const char *cmd = argv[0], *name = argv[1], *path = NULL, *display = NULL;
	DWORD how = 0xffffffffu;
	for (int i = 2; i < argc; i++) { // « binPath= valeur » : le signe egal colle au mot
		char *eq = strchr(argv[i], '=');
		if (!eq) continue;
		const char *v = eq[1] ? eq + 1 : i + 1 < argc ? argv[++i] : "";
		size_t k = eq - argv[i] + 1;
		if (!strncasecmp(argv[i], "binPath=", k)) path = v;
		else if (!strncasecmp(argv[i], "DisplayName=", k)) display = v;
		else if (!strncasecmp(argv[i], "start=", k)) how = !strcasecmp(v, "auto") || !strcasecmp(v, "delayed-auto") ? 2 : !strcasecmp(v, "demand") ? 3 : !strcasecmp(v, "disabled") ? 4 : 0xffffffffu;
	}
	if (!strcasecmp(cmd, "create")) {
		if (!path || !name_ok(name)) return sc_error("CreateService", 87);
		if (svc_exists(name)) return sc_error("CreateService", 1073);
		if (!svc_create(name, display, 0x10, how == 0xffffffffu ? 3 : how, path, NULL, NULL)) return sc_error("CreateService", 5);
		printf("[SC] CreateService réussite\n");
		return 0;
	}
	if (!svc_exists(name)) return sc_error("OpenService", 1060);
	if (!strcasecmp(cmd, "delete")) {
		if (!svc_delete(name)) return sc_error("DeleteService", 5);
		printf("[SC] DeleteService réussite\n");
	} else if (!strcasecmp(cmd, "start")) {
		int e = start(name, argc - 2, (const char *const *)argv + 2, true);
		if (e) return sc_error("StartService", e);
		sc_show(name);
	} else if (!strcasecmp(cmd, "stop")) {
		int e = control(name, 1, NULL);
		if (e) return sc_error("ControlService", e);
		sc_show(name);
	} else if (!strcasecmp(cmd, "query")) sc_show(name);
	else if (!strcasecmp(cmd, "config")) {
		HANDLE k;
		if (!key_of(name, 0x2001f, false, &k)) return sc_error("OpenService", 5);
		config_write(k, display, 0xffffffffu, how, 0xffffffffu, path, NULL, NULL);
		w_RegCloseKey(k);
		printf("[SC] ChangeServiceConfig réussite\n");
	} else if (!strcasecmp(cmd, "description") || !strcasecmp(cmd, "failure")) printf("[SC] sans effet sur BeretOS\n");
	else return sc_error(cmd, 1639);
	return 0;
}

// --- schtasks.exe --------------------------------------------------------------------------------------------------------
// Les taches sont notees, listees, effacees et lancables a la demande ; aucune ne part toute seule.
int schtasks_main(int argc, char **argv) {
	const char *what = NULL, *tn = NULL, *tr = NULL, *sc = "";
	bool force = false;
	for (int i = 0; i < argc; i++) {
		const char *a = argv[i], *o = *a == '/' || *a == '-' ? a + 1 : "";
		if (!strcasecmp(o, "create") || !strcasecmp(o, "delete") || !strcasecmp(o, "query") || !strcasecmp(o, "run")) what = o;
		else if (!strcasecmp(o, "tn") && i + 1 < argc) tn = argv[++i];
		else if (!strcasecmp(o, "tr") && i + 1 < argc) tr = argv[++i];
		else if (!strcasecmp(o, "sc") && i + 1 < argc) sc = argv[++i];
		else if (!strcasecmp(o, "f")) force = true;
		else if (!strcasecmp(o, "s")) { fprintf(stderr, "ERREUR : pas de machine distante.\n"); return 1; }
	}
	while (tn && *tn == '\\') tn++;
	char key[600] = TASKS;
	if (tn) {
		if (strlen(tn) > 200 || strstr(tn, "..")) { fprintf(stderr, "ERREUR : nom de tâche refusé.\n"); return 1; }
		snprintf(key, sizeof key, TASKS "\\%s", tn);
	}
	HANDLE h;
	DWORD d;
	if (what && !strcasecmp(what, "create") && tn && tr) {
		if (!force && !w_RegOpenKeyExA(HKLM, key, 0, 0x20019 | 0x100, &h)) { w_RegCloseKey(h); fprintf(stderr, "ERREUR : la tâche existe déjà (/F pour la remplacer).\n"); return 1; }
		if (w_RegCreateKeyExA(HKLM, key, 0, NULL, 0, 0x2001f | 0x100, NULL, &h, &d)) return 1;
		set_str(h, "Command", 1, tr);
		set_str(h, "Schedule", 1, sc);
		w_RegCloseKey(h);
		printf("RÉUSSITE : la tâche planifiée « %s » a été enregistrée.\n", tn);
		fprintf(stderr, "passerelle : BeretOS ne lance pas les tâches planifiées toutes seules ; « schtasks /run /tn \"%s\" » la lance.\n", tn);
		return 0;
	}
	if (what && !strcasecmp(what, "query") && !tn) {
		if (w_RegOpenKeyExA(HKLM, TASKS, 0, 0x20019 | 0x100, &h)) return 0;
		char name[300];
		for (DWORD i = 0, n; (n = sizeof name, !w_RegEnumKeyExA(h, i, name, &n, NULL, NULL, NULL, NULL)); i++) printf("%s\n", name);
		w_RegCloseKey(h);
		return 0;
	}
	if (!what || !tn || w_RegOpenKeyExA(HKLM, key, 0, 0x20019 | 0x100, &h)) { fprintf(stderr, "ERREUR : tâche introuvable ou commande non prise en charge.\n"); return 1; }
	char *cmd = cfg_str(h, "Command");
	w_RegCloseKey(h);
	int r = 0;
	if (!strcasecmp(what, "delete")) {
		w_RegDeleteKeyExA(HKLM, key, 0x100, 0);
		printf("RÉUSSITE : la tâche planifiée « %s » a été supprimée.\n", tn);
	} else if (!strcasecmp(what, "run")) {
		HANDLE p = spawn_line(NULL, cmd, NULL, -1, -1);
		if (p) w_CloseHandle(p);
		else r = 1;
		printf(p ? "RÉUSSITE : tâche « %s » lancée.\n" : "ERREUR : « %s » n'a pas démarré.\n", tn);
	} else printf("%s\n%s\n", tn, cmd);
	free(cmd);
	return r;
}
