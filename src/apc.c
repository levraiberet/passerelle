// Appels asynchrones (APC) : QueueUserAPC, routines d'achevement (WSARecv, WSASend, ReadFileEx, WriteFileEx) et attentes
// « alertables ». Rien n'existe tant qu'un programme n'en a pas besoin : la file d'un fil nait au premier appel.
#include "apc.h"
#include <time.h>

#define WAP(ret, name, ...) WINAPI ret w_##name(__VA_ARGS__)
WAP(HANDLE, CreateEventW, void *sa, BOOL manual, BOOL state, const wchar16 *name);
WAP(BOOL, SetEvent, HANDLE h);
WAP(DWORD, WaitForMultipleObjects, DWORD n, const HANDLE *h, BOOL all, DWORD ms);
WAP(DWORD, GetThreadId, HANDLE h);
WAP(DWORD, MsgWaitForMultipleObjects, DWORD n, const HANDLE *h, BOOL all, DWORD ms, DWORD mask);
WAP(BOOL, ReadFile, HANDLE h, void *b, DWORD n, DWORD *done, void *ov);
WAP(BOOL, WriteFile, HANDLE h, void *b, DWORD n, DWORD *done, void *ov);

typedef struct Apc { struct Apc *next; void *fn; int n; uintptr_t a[4]; } Apc;
typedef struct File { struct File *next; uint32_t tid; HANDLE ev; Apc *head, **tail; } File;
static File *files;
static pthread_mutex_t m = PTHREAD_MUTEX_INITIALIZER;

static File *file_of(uint32_t tid) { // sous le verrou
	File *f = files;
	while (f && f->tid != tid) f = f->next;
	if (!f) {
		f = calloc(1, sizeof *f);
		f->tid = tid; f->tail = &f->head;
		f->ev = w_CreateEventW(NULL, 0, 0, NULL);
		f->next = files; files = f;
	}
	return f;
}
void apc_post(uint32_t tid, void *fn, int n, uintptr_t a, uintptr_t b, uintptr_t c, uintptr_t d) {
	Apc *x = malloc(sizeof *x);
	*x = (Apc){NULL, fn, n, {a, b, c, d}};
	pthread_mutex_lock(&m);
	File *f = file_of(tid);
	*f->tail = x; f->tail = &x->next;
	HANDLE ev = f->ev;
	pthread_mutex_unlock(&m);
	w_SetEvent(ev);
}
int apc_run(void) { // lance les appels en attente de ce fil, y compris ceux qu'ils ajoutent
	int done = 0;
	uint32_t tid = teb()->tid;
	for (;;) {
		pthread_mutex_lock(&m);
		File *f = files;
		while (f && f->tid != tid) f = f->next;
		Apc *x = f ? f->head : NULL;
		if (x && !(f->head = x->next)) f->tail = &f->head;
		pthread_mutex_unlock(&m);
		if (!x) return done;
		if (x->n == 1) ((void (WINAPI *)(uintptr_t))x->fn)(x->a[0]);
		else if (x->n == 3) ((void (WINAPI *)(uintptr_t, uintptr_t, uintptr_t))x->fn)(x->a[0], x->a[1], x->a[2]);
		else ((void (WINAPI *)(uintptr_t, uintptr_t, uintptr_t, uintptr_t))x->fn)(x->a[0], x->a[1], x->a[2], x->a[3]);
		free(x);
		done++;
	}
}
static HANDLE my_event(void) {
	pthread_mutex_lock(&m);
	HANDLE ev = file_of(teb()->tid)->ev;
	pthread_mutex_unlock(&m);
	return ev;
}
static uint64_t ms_now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1000ull + t.tv_nsec / 1000000; }
// Attente alertable : n = 0 pour SleepEx (rend 0), sinon comme WaitForMultipleObjects ; 0xc0 si des appels ont tourne.
DWORD apc_wait(DWORD n, const HANDLE *h, BOOL all, DWORD ms) {
	HANDLE mine = my_event(), hs[64];
	if (apc_run()) return 0xc0;
	bool join = n < 64 && !(all && n > 1); // l'evenement du fil attendu avec les autres ; sinon par tranches
	if (join) { for (DWORD i = 0; i < n; i++) hs[i] = h[i]; hs[n] = mine; }
	uint64_t until = ms_now() + ms;
	for (;;) {
		uint64_t now = ms_now();
		DWORD left = ms == ~0u ? ms : now >= until ? 0 : (DWORD)(until - now);
		DWORD r = join ? w_WaitForMultipleObjects(n + 1, hs, 0, left) : w_WaitForMultipleObjects(n, h, all, left > 10 ? 10 : left);
		if (r == ~0u || (r != 0x102 && (!join || r != n))) return r;
		if (apc_run()) return 0xc0;
		if (!left || (ms != ~0u && ms_now() >= until)) return n ? 0x102 : 0;
	}
}
DWORD apc_msgwait(DWORD n, const HANDLE *h, DWORD ms, DWORD mask) { // MsgWaitForMultipleObjectsEx, alertable
	HANDLE mine = my_event(), hs[64];
	if (apc_run()) return 0xc0;
	if (n > 62) return w_MsgWaitForMultipleObjects(n, h, 0, ms, mask);
	for (DWORD i = 0; i < n; i++) hs[i] = h[i];
	hs[n] = mine;
	uint64_t until = ms_now() + ms;
	for (;;) {
		uint64_t now = ms_now();
		DWORD r = w_MsgWaitForMultipleObjects(n + 1, hs, 0, ms == ~0u ? ms : now >= until ? 0 : (DWORD)(until - now), mask);
		if (r == n + 1) return n; // messages
		if (r != n) return r;
		if (apc_run()) return 0xc0;
	}
}

W(DWORD, QueueUserAPC, void *fn, HANDLE thread, uintptr_t data) {
	uint32_t tid = w_GetThreadId(thread);
	if (!tid || !fn) { SETERR(6); return 0; }
	apc_post(tid, fn, 1, data, 0, 0, 0);
	return 1;
}
W(long, NtQueueApcThread, HANDLE thread, void *fn, uintptr_t a, uintptr_t b, uintptr_t c) {
	uint32_t tid = w_GetThreadId(thread);
	if (!tid || !fn) return 0xc0000008;
	apc_post(tid, fn, 3, a, b, c, 0);
	return 0;
}
W(long, NtTestAlert, void) { apc_run(); return 0; }
W(long, NtDelayExecution, BOOL alertable, const int64_t *due) {
	if (!due) return 0xc0000005;
	int64_t t = *due;
	uint64_t wait = 0;
	if (t <= 0) wait = (uint64_t)-t / 10000;
	else { struct timespec now; clock_gettime(CLOCK_REALTIME, &now); int64_t d = t - (int64_t)filetime_of(now.tv_sec, now.tv_nsec); wait = d > 0 ? d / 10000 : 0; }
	DWORD ms = wait > 0x7fffffff ? ~0u : (DWORD)wait;
	if (alertable) return apc_wait(0, NULL, 0, ms) == 0xc0 ? 0xc0 : 0;
	struct timespec ts = {ms / 1000, ms % 1000 * 1000000};
	while (nanosleep(&ts, &ts) && errno == EINTR) {}
	return 0;
}

// ReadFileEx et WriteFileEx : l'operation est faite tout de suite (fichiers), la routine passe a l'attente alertable.
typedef struct { uintptr_t status, high; uint32_t off, offh; HANDLE event; } Ov;
static BOOL file_ex(HANDLE h, void *b, DWORD n, Ov *ov, void *fn, bool wr) {
	if (!ov || !fn) { SETERR(87); return 0; }
	Obj *o = obj_get(h, H_FILE);
	if (!o) return 0;
	if (o->pipe) return pipe_rw_apc(h, b, n, ov, fn, wr);
	if (!(o->flags & 0x40000000)) { SETERR(87); return 0; } // FILE_FLAG_OVERLAPPED exige
	HANDLE ev = ov->event;
	ov->event = NULL; // hEvent est au programme
	DWORD done = 0;
	BOOL ok = wr ? w_WriteFile(h, b, n, &done, ov) : w_ReadFile(h, b, n, &done, ov);
	uint32_t e = ok ? 0 : teb()->last_error;
	ov->event = ev;
	if (!ok && e == 997) { SETERR(50); return 0; } // operation restee en attente (socket) : pas prise ici
	if (!ok && e != 38) return 0;
	apc_post(teb()->tid, fn, 3, e, done, (uintptr_t)ov, 0); // au-dela de la fin : accepte, l'erreur arrive a la routine
	SETERR(0);
	return 1;
}
W(BOOL, ReadFileEx, HANDLE h, void *b, DWORD n, Ov *ov, void *fn) { return file_ex(h, b, n, ov, fn, false); }
W(BOOL, WriteFileEx, HANDLE h, void *b, DWORD n, Ov *ov, void *fn) { return file_ex(h, b, n, ov, fn, true); }
