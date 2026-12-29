// kernel32 : pools de fils (nouveaux et anciens), minuteurs, attentes enregistrees, fibres, FLS et barrieres.
// Les fils du pool sont des fils Windows ordinaires ; sans travail ils dorment (aucun processeur).
#include "noyau.h"
#include <time.h>

WINAPI BOOL w_CloseHandle(HANDLE h);
WINAPI HANDLE w_CreateEventW(void *sa, BOOL manual, BOOL initial, const wchar16 *name);
WINAPI DWORD w_WaitForSingleObject(HANDLE h, DWORD ms);
WINAPI DWORD w_WaitForMultipleObjects(DWORD n, const HANDLE *h, BOOL all, DWORD ms);
WINAPI BOOL w_ReleaseSemaphore(HANDLE h, long n, long *prev);
WINAPI BOOL w_ReleaseMutex(HANDLE h);
WINAPI void w_LeaveCriticalSection(void *cs);
WINAPI BOOL w_FreeLibrary(HANDLE h);
typedef void (WINAPI *Simple)(void *instance, void *ctx);
typedef void (WINAPI *Work)(void *instance, void *ctx, void *work);
typedef void (WINAPI *Waited)(void *instance, void *ctx, void *wait, DWORD result);
typedef DWORD (WINAPI *Old)(void *ctx);
typedef void (WINAPI *Timed)(void *ctx, uint8_t fired);
typedef void (WINAPI *Media)(unsigned id, unsigned msg, uintptr_t user, uintptr_t a, uintptr_t b);
typedef struct { uintptr_t version; void *pool; struct Group *group; void (WINAPI *cancel)(void *ctx, void *cleanup); } Environ;

enum { T_WORK, T_SIMPLE, T_TIMER, T_WAIT, T_OLD, T_QTIMER, T_MEDIA };
typedef struct Item {
	int type;
	void *fn, *ctx;
	int pending, running;
	bool closed;
	struct Group *group;
	void (WINAPI *cancel)(void *, void *);
	struct Item *next_member;
	// minuteur
	uint64_t due, period; // ns, horloge monotone ; due 0 : arrete
	bool set, armed;
	struct Item *next_timer;
	void *queue;          // file de CreateTimerQueueTimer
	HANDLE done_event;    // signale quand l'objet est libere
	unsigned id;
	// attente
	HANDLE object, stop;
	uint64_t timeout;
	bool has_timeout, once;
	int waiter;           // fil d'attente en vie
} Item;
typedef struct Group { Item *members; } Group;
typedef struct Job { Item *it; DWORD result; struct Job *next; } Job;
typedef struct { HANDLE event, semaphore, mutex, library; void *section; long count; } Instance;

static pthread_mutex_t pl = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t work_cond, done_cond = PTHREAD_COND_INITIALIZER, timer_cond;
static pthread_once_t once = PTHREAD_ONCE_INIT;
static Job *first, **last = &first;
static int queued, idle, workers;
static Item *timers;
static bool timer_thread_on;
#define MAX_WORKERS 64

static void setup(void) {
	pthread_condattr_t a;
	pthread_condattr_init(&a);
	pthread_condattr_setclock(&a, CLOCK_MONOTONIC);
	pthread_cond_init(&work_cond, &a);
	pthread_cond_init(&timer_cond, &a);
}
static uint64_t now_ns(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1000000000ull + t.tv_nsec; }
static struct timespec at(uint64_t ns) { return (struct timespec){ns / 1000000000, ns % 1000000000}; }
static void item_free(Item *it) { // verrou tenu : plus rien en file ni en cours
	if (it->group) for (Item **p = &it->group->members; *p; p = &(*p)->next_member) if (*p == it) { *p = it->next_member; break; }
	if (it->done_event) event_set(it->done_event, 1);
	if (it->stop) w_CloseHandle(it->stop);
	free(it);
}
static void maybe_free(Item *it) { if (it->closed && !it->pending && !it->running && !it->waiter) item_free(it); }
static void run(Job *j) {
	Item *it = j->it;
	Instance in = {0};
	switch (it->type) {
	case T_WORK: case T_TIMER: ((Work)it->fn)(&in, it->ctx, it); break;
	case T_SIMPLE: ((Simple)it->fn)(&in, it->ctx); break;
	case T_WAIT: ((Waited)it->fn)(&in, it->ctx, it, j->result); break;
	case T_OLD: ((Old)it->fn)(it->ctx); break;
	case T_QTIMER: ((Timed)it->fn)(it->ctx, 1); break;
	case T_MEDIA: ((Media)it->fn)(it->id, 0, (uintptr_t)it->ctx, 0, 0); break;
	}
	// ce que la fonction a demande pour son retour
	if (in.section) w_LeaveCriticalSection(in.section);
	if (in.mutex) w_ReleaseMutex(in.mutex);
	if (in.semaphore) w_ReleaseSemaphore(in.semaphore, in.count, NULL);
	if (in.event) event_set(in.event, 1);
	if (in.library) w_FreeLibrary(in.library);
}
static DWORD WINAPI worker(void *arg) {
	pthread_mutex_lock(&pl);
	for (;;) {
		while (!first) {
			struct timespec t = at(now_ns() + 20000000000ull);
			idle++;
			int r = pthread_cond_timedwait(&work_cond, &pl, &t);
			idle--;
			if (r == ETIMEDOUT && !first) { workers--; pthread_mutex_unlock(&pl); return 0; }
		}
		Job *j = first;
		if (!(first = j->next)) last = &first;
		queued--;
		Item *it = j->it;
		it->pending--; it->running++;
		pthread_mutex_unlock(&pl);
		run(j);
		free(j);
		pthread_mutex_lock(&pl);
		it->running--;
		if ((it->type == T_SIMPLE || it->type == T_OLD) && !it->id) it->closed = true; // appel unique
		maybe_free(it);
		pthread_cond_broadcast(&done_cond);
	}
}
static void spawn(DWORD (WINAPI *fn)(void *), void *arg) {
	HANDLE h = thread_create(0, (void *)fn, arg, 0, NULL);
	if (h) w_CloseHandle(h);
}
// Met un appel en file ; rend vrai s'il faut un fil de plus (a lancer hors du verrou).
static bool post_locked(Item *it, DWORD result) {
	Job *j = calloc(1, sizeof *j);
	j->it = it; j->result = result;
	*last = j; last = &j->next;
	queued++;
	it->pending++;
	pthread_cond_signal(&work_cond);
	if (queued > idle && workers < MAX_WORKERS) { workers++; return true; }
	return false;
}
static void post(Item *it, DWORD result) {
	pthread_once(&once, setup);
	pthread_mutex_lock(&pl);
	bool more = post_locked(it, result);
	pthread_mutex_unlock(&pl);
	if (more) spawn(worker, NULL);
}
// Retire les appels pas encore commences ; rend leur nombre. Verrou tenu.
static int cancel_locked(Item *it) {
	int n = 0;
	for (Job **p = &first; *p;) {
		if ((*p)->it != it) { p = &(*p)->next; continue; }
		Job *j = *p;
		*p = j->next;
		free(j);
		queued--; it->pending--; n++;
	}
	last = &first;
	while (*last) last = &(*last)->next;
	return n;
}
static void drain(Item *it, bool cancel) {
	pthread_mutex_lock(&pl);
	if (cancel) cancel_locked(it);
	while (it->pending || it->running) pthread_cond_wait(&done_cond, &pl);
	pthread_mutex_unlock(&pl);
}
static Item *item_new(int type, void *fn, void *ctx, const Environ *env) {
	pthread_once(&once, setup);
	Item *it = calloc(1, sizeof *it);
	it->type = type; it->fn = fn; it->ctx = ctx;
	if (env && env->group) {
		pthread_mutex_lock(&pl);
		it->group = env->group;
		it->cancel = env->cancel;
		it->next_member = it->group->members;
		it->group->members = it;
		pthread_mutex_unlock(&pl);
	}
	return it;
}

// --- minuteurs : un seul fil les reveille ------------------------------------------------------------------------------
static void unlink_timer(Item *it) {
	for (Item **p = &timers; *p; p = &(*p)->next_timer) if (*p == it) { *p = it->next_timer; break; }
	it->armed = false;
}
static DWORD WINAPI timer_thread(void *arg) {
	pthread_mutex_lock(&pl);
	for (;;) {
		uint64_t next = 0, now = now_ns();
		int more = 0;
		for (Item *it = timers, *n; it; it = n) {
			n = it->next_timer;
			if (it->due <= now) {
				more += post_locked(it, 0);
				if (it->period) { it->due += it->period; if (it->due <= now) it->due = now + it->period; }
				else { unlink_timer(it); continue; }
			}
			if (!next || it->due < next) next = it->due;
		}
		if (more) {
			pthread_mutex_unlock(&pl);
			while (more--) spawn(worker, NULL);
			pthread_mutex_lock(&pl);
			continue;
		}
		if (!next) pthread_cond_wait(&timer_cond, &pl);
		else { struct timespec t = at(next); pthread_cond_timedwait(&timer_cond, &pl, &t); }
	}
	return 0;
}
static void arm(Item *it, uint64_t due, uint64_t period) { // due 0 : arreter
	pthread_mutex_lock(&pl);
	if (it->armed) unlink_timer(it);
	it->due = due; it->period = period;
	bool start = false;
	if (due) {
		it->armed = true;
		it->next_timer = timers;
		timers = it;
		start = !timer_thread_on;
		timer_thread_on = true;
		pthread_cond_signal(&timer_cond);
	}
	pthread_mutex_unlock(&pl);
	if (start) spawn(timer_thread, NULL);
}
// Echeance d'un FILETIME : negatif = dans tant de temps, positif = date.
static uint64_t due_of(const uint64_t *ft) {
	int64_t v;
	memcpy(&v, ft, 8);
	if (v <= 0) return now_ns() + (uint64_t)-v * 100;
	struct timespec t;
	clock_gettime(CLOCK_REALTIME, &t);
	int64_t diff = v - (int64_t)filetime_of(t.tv_sec, t.tv_nsec);
	return now_ns() + (diff > 0 ? diff * 100 : 0);
}
static void close_item(Item *it) {
	if (!it) return;
	pthread_mutex_lock(&pl);
	if (it->armed) unlink_timer(it);
	it->closed = true;
	maybe_free(it);
	pthread_mutex_unlock(&pl);
}

// --- pool Vista et plus ------------------------------------------------------------------------------------------------
W(void *, CreateThreadpool, void *reserved) { return calloc(1, 8); }
W(void, CloseThreadpool, void *p) { free(p); }
W(void, SetThreadpoolThreadMaximum, void *p, DWORD n) {}
W(BOOL, SetThreadpoolThreadMinimum, void *p, DWORD n) { return 1; }
W(BOOL, SetThreadpoolStackInformation, void *p, const void *info) { return 1; }
W(void *, CreateThreadpoolWork, Work fn, void *ctx, const Environ *env) { if (!fn) { SETERR(87); return NULL; } return item_new(T_WORK, fn, ctx, env); }
W(void, SubmitThreadpoolWork, void *work) { post(work, 0); }
W(void, WaitForThreadpoolWorkCallbacks, void *work, BOOL cancel) { drain(work, cancel); }
W(void, CloseThreadpoolWork, void *work) { close_item(work); }
W(BOOL, TrySubmitThreadpoolCallback, Simple fn, void *ctx, const Environ *env) { if (!fn) { SETERR(87); return 0; } post(item_new(T_SIMPLE, fn, ctx, env), 0); return 1; }
W(void *, CreateThreadpoolTimer, Work fn, void *ctx, const Environ *env) { if (!fn) { SETERR(87); return NULL; } return item_new(T_TIMER, fn, ctx, env); }
static BOOL set_timer(Item *it, const uint64_t *due, DWORD period) {
	pthread_mutex_lock(&pl);
	BOOL was = it->armed;
	it->set = due != NULL;
	pthread_mutex_unlock(&pl);
	arm(it, due ? due_of(due) : 0, due ? period * 1000000ull : 0);
	return was;
}
W(void, SetThreadpoolTimer, void *timer, const uint64_t *due, DWORD period, DWORD window) { set_timer(timer, due, period); }
W(BOOL, SetThreadpoolTimerEx, void *timer, const uint64_t *due, DWORD period, DWORD window) { return set_timer(timer, due, period); }
W(BOOL, IsThreadpoolTimerSet, void *timer) { return ((Item *)timer)->set; }
W(void, WaitForThreadpoolTimerCallbacks, void *timer, BOOL cancel) { drain(timer, cancel); }
W(void, CloseThreadpoolTimer, void *timer) { close_item(timer); }
// Attentes : un fil par objet surveille, reveille aussi par « stop ».
static DWORD WINAPI waiter(void *arg) {
	Item *it = arg;
	for (;;) {
		pthread_mutex_lock(&pl);
		HANDLE h[2] = {it->stop, it->object};
		uint64_t until = it->timeout;
		bool timed = it->has_timeout, quit = it->closed || !it->object;
		if (quit) { it->waiter = 0; maybe_free(it); pthread_cond_broadcast(&done_cond); }
		pthread_mutex_unlock(&pl);
		if (quit) return 0;
		uint64_t now = now_ns();
		DWORD ms = !timed ? ~0u : until > now ? (until - now + 999999) / 1000000 : 0;
		DWORD r = w_WaitForMultipleObjects(2, h, 0, ms);
		if (!r) continue; // change ou arrete
		pthread_mutex_lock(&pl);
		bool live = !it->closed && it->object == h[1], more = false;
		if (live) {
			more = post_locked(it, r == 1 ? 0 : r == 258 ? 258 : r);
			if (it->once) it->object = NULL;
			else if (it->has_timeout) it->timeout = now_ns() + it->period;
		}
		pthread_mutex_unlock(&pl);
		if (more) spawn(worker, NULL);
	}
}
static void set_wait(Item *it, HANDLE object, bool timed, uint64_t until) {
	pthread_mutex_lock(&pl);
	it->object = object; it->has_timeout = timed; it->timeout = until;
	bool start = object && !it->waiter;
	if (start) it->waiter = 1;
	pthread_mutex_unlock(&pl);
	event_set(it->stop, 1);
	if (start) spawn(waiter, it);
}
W(void *, CreateThreadpoolWait, Waited fn, void *ctx, const Environ *env) {
	if (!fn) { SETERR(87); return NULL; }
	Item *it = item_new(T_WAIT, fn, ctx, env);
	it->stop = w_CreateEventW(NULL, 0, 0, NULL);
	it->once = true;
	return it;
}
W(void, SetThreadpoolWait, void *wait, HANDLE object, const uint64_t *timeout) { set_wait(wait, object, timeout != NULL, object && timeout ? due_of(timeout) : 0); }
W(BOOL, SetThreadpoolWaitEx, void *wait, HANDLE object, const uint64_t *timeout, void *reserved) {
	BOOL was = ((Item *)wait)->object != NULL;
	w_SetThreadpoolWait(wait, object, timeout);
	return was;
}
W(void, WaitForThreadpoolWaitCallbacks, void *wait, BOOL cancel) { drain(wait, cancel); }
static void close_wait(Item *it) {
	pthread_mutex_lock(&pl);
	it->closed = true;
	bool alive = it->waiter;
	if (alive) event_set(it->stop, 1); // le fil d'attente libere l'objet
	else maybe_free(it);
	pthread_mutex_unlock(&pl);
}
W(void, CloseThreadpoolWait, void *wait) { if (wait) close_wait(wait); }
// Groupes de nettoyage.
W(void *, CreateThreadpoolCleanupGroup, void) { return calloc(1, sizeof(Group)); }
W(void, CloseThreadpoolCleanupGroupMembers, void *group, BOOL cancel, void *cleanup) {
	Group *g = group;
	for (;;) {
		pthread_mutex_lock(&pl);
		Item *it = g->members;
		if (!it) { pthread_mutex_unlock(&pl); return; }
		g->members = it->next_member;
		it->group = NULL;
		if (it->armed) unlink_timer(it);
		int dropped = cancel ? cancel_locked(it) : 0;
		if (it->type == T_WAIT) { it->object = NULL; event_set(it->stop, 1); }
		void (WINAPI *cb)(void *, void *) = it->cancel;
		void *ctx = it->ctx;
		bool simple = it->type == T_SIMPLE;
		while (!simple && (it->pending || it->running)) pthread_cond_wait(&done_cond, &pl);
		pthread_mutex_unlock(&pl);
		if (cb && (dropped || !simple)) cb(ctx, cleanup); // comme Windows : chaque objet encore membre
		if (simple) { // l'appel unique libere lui-meme l'objet
			pthread_mutex_lock(&pl);
			if (dropped && !it->pending && !it->running) item_free(it);
			pthread_mutex_unlock(&pl);
		} else if (it->type == T_WAIT) close_wait(it);
		else close_item(it);
	}
}
W(void, CloseThreadpoolCleanupGroup, void *group) { free(group); }
W(void, SetEventWhenCallbackReturns, Instance *i, HANDLE e) { i->event = e; }
W(void, ReleaseSemaphoreWhenCallbackReturns, Instance *i, HANDLE s, DWORD n) { i->semaphore = s; i->count = n; }
W(void, ReleaseMutexWhenCallbackReturns, Instance *i, HANDLE m) { i->mutex = m; }
W(void, LeaveCriticalSectionWhenCallbackReturns, Instance *i, void *cs) { i->section = cs; }
W(void, FreeLibraryWhenCallbackReturns, Instance *i, HANDLE m) { i->library = m; }
W(BOOL, CallbackMayRunLong, Instance *i) { return 1; }
W(void, DisassociateCurrentThreadFromCallback, Instance *i) {}

// --- pool d'origine ------------------------------------------------------------------------------------------------------
W(BOOL, QueueUserWorkItem, Old fn, void *ctx, DWORD flags) { if (!fn) { SETERR(87); return 0; } post(item_new(T_OLD, fn, ctx, NULL), 0); return 1; }
static int queue_marker; // file par defaut
W(HANDLE, CreateTimerQueue, void) { return calloc(1, 8); }
W(BOOL, CreateTimerQueueTimer, HANDLE *out, HANDLE queue, Timed fn, void *ctx, DWORD due, DWORD period, DWORD flags) {
	if (!out || !fn) { SETERR(87); return 0; }
	Item *it = item_new(T_QTIMER, fn, ctx, NULL);
	it->queue = queue ? queue : (void *)&queue_marker;
	*out = it;
	arm(it, now_ns() + due * 1000000ull, flags & 8 ? 0 : period * 1000000ull);
	return 1;
}
W(BOOL, ChangeTimerQueueTimer, HANDLE queue, HANDLE timer, DWORD due, DWORD period) {
	if (!timer) { SETERR(87); return 0; }
	arm(timer, now_ns() + due * 1000000ull, period * 1000000ull);
	return 1;
}
// completion : -1 attendre la fin des appels, evenement a signaler, ou rien (997 si un appel est en cours).
W(BOOL, DeleteTimerQueueTimer, HANDLE queue, HANDLE timer, HANDLE completion) {
	Item *it = timer;
	if (!it) { SETERR(87); return 0; }
	pthread_mutex_lock(&pl);
	if (it->armed) unlink_timer(it);
	cancel_locked(it);
	bool busy = it->running != 0;
	if (completion == (HANDLE)-1) while (it->running) pthread_cond_wait(&done_cond, &pl);
	else if (completion) it->done_event = completion;
	it->closed = true;
	maybe_free(it);
	pthread_mutex_unlock(&pl);
	if (busy && !completion) { SETERR(997); return 0; }
	return 1;
}
W(BOOL, DeleteTimerQueueEx, HANDLE queue, HANDLE completion) {
	for (;;) {
		pthread_mutex_lock(&pl);
		Item *it = timers;
		while (it && !(it->type == T_QTIMER && it->queue == queue)) it = it->next_timer;
		pthread_mutex_unlock(&pl);
		if (!it) break;
		w_DeleteTimerQueueTimer(queue, it, completion == (HANDLE)-1 ? completion : NULL);
	}
	if (completion && completion != (HANDLE)-1) event_set(completion, 1);
	free(queue);
	return 1;
}
W(BOOL, DeleteTimerQueue, HANDLE queue) { return w_DeleteTimerQueueEx(queue, NULL); }
// Attente enregistree : un fil a elle, qui appelle la fonction lui-meme.
static DWORD WINAPI registered(void *arg) {
	Item *it = arg;
	HANDLE h[2] = {it->stop, it->object};
	for (;;) {
		DWORD r = w_WaitForMultipleObjects(2, h, 0, it->has_timeout ? (DWORD)it->timeout : ~0u);
		if (!r || (r != 1 && r != 258)) break;
		((Timed)it->fn)(it->ctx, r == 258);
		if (it->once) { w_WaitForSingleObject(it->stop, ~0u); break; }
	}
	pthread_mutex_lock(&pl);
	it->waiter = 0;
	maybe_free(it);
	pthread_cond_broadcast(&done_cond);
	pthread_mutex_unlock(&pl);
	return 0;
}
W(BOOL, RegisterWaitForSingleObject, HANDLE *out, HANDLE object, Timed fn, void *ctx, DWORD ms, DWORD flags) {
	if (!out || !object || !fn) { SETERR(87); return 0; }
	Item *it = item_new(T_OLD, fn, ctx, NULL);
	it->object = object; it->once = (flags & 8) != 0;
	it->has_timeout = ms != ~0u; it->timeout = ms;
	it->stop = w_CreateEventW(NULL, 1, 0, NULL);
	it->waiter = 1;
	*out = it;
	spawn(registered, it);
	return 1;
}
W(HANDLE, RegisterWaitForSingleObjectEx, HANDLE object, Timed fn, void *ctx, DWORD ms, DWORD flags) { HANDLE h = NULL; w_RegisterWaitForSingleObject(&h, object, fn, ctx, ms, flags); return h; }
W(BOOL, UnregisterWaitEx, HANDLE wait, HANDLE completion) {
	Item *it = wait;
	if (!it) { SETERR(87); return 0; }
	pthread_mutex_lock(&pl);
	event_set(it->stop, 1);
	if (completion == (HANDLE)-1) {
		while (it->waiter) pthread_cond_wait(&done_cond, &pl);
		item_free(it);
	} else {
		if (completion) it->done_event = completion;
		it->closed = true;
		maybe_free(it);
	}
	pthread_mutex_unlock(&pl);
	return 1;
}
W(BOOL, UnregisterWait, HANDLE wait) { return w_UnregisterWaitEx(wait, NULL); }
// winmm : minuteurs « multimedia ».
static Item *media[64];
static void WINAPI media_signal(void *instance, void *ctx) { event_set(ctx, 1); }
W(unsigned, timeSetEvent, unsigned delay, unsigned resolution, void *fn, uintptr_t user, unsigned flags) {
	int i = 0;
	while (i < 64 && media[i] && media[i]->armed) i++;
	if (i == 64 || !fn) return 0;
	if (media[i]) close_item(media[i]);
	bool signal = flags & 0x30; // TIME_CALLBACK_EVENT_SET ou PULSE : fn est un evenement
	Item *it = media[i] = item_new(T_MEDIA, fn, (void *)user, NULL);
	it->id = i + 1;
	if (signal) { it->type = T_SIMPLE; it->fn = (void *)media_signal; it->ctx = fn; }
	uint64_t ns = (delay ? delay : 1) * 1000000ull;
	arm(it, now_ns() + ns, flags & 1 ? ns : 0);
	return it->id;
}
W(unsigned, timeKillEvent, unsigned id) {
	if (!id || id > 64 || !media[id - 1]) return 97; // MMSYSERR_INVALPARAM
	close_item(media[id - 1]);
	media[id - 1] = NULL;
	return 0;
}

// --- barrieres de synchronisation ----------------------------------------------------------------------------------------
typedef struct { uint32_t total; _Atomic uint32_t waiting, phase; } Barrier;
W(BOOL, InitializeSynchronizationBarrier, Barrier *b, long total, long spins) { if (total < 1) { SETERR(87); return 0; } *b = (Barrier){total, 0, 0}; return 1; }
W(BOOL, DeleteSynchronizationBarrier, Barrier *b) { return 1; }
W(BOOL, EnterSynchronizationBarrier, Barrier *b, DWORD flags) {
	uint32_t phase = b->phase;
	if (atomic_fetch_add(&b->waiting, 1) + 1 == b->total) {
		b->waiting = 0;
		atomic_fetch_add(&b->phase, 1);
		return 1;
	}
	while (b->phase == phase) { struct timespec t = {0, 100000}; nanosleep(&t, NULL); }
	return 0;
}

// 32 bits : certains programmes (7zr, 7-zip32.dll) les importent au lieu de les compiler en ligne
#ifdef __i386__
W(long, InterlockedIncrement, long *p) { return __sync_add_and_fetch(p, 1); }
W(long, InterlockedDecrement, long *p) { return __sync_sub_and_fetch(p, 1); }
W(long, InterlockedExchange, long *p, long v) { return __atomic_exchange_n(p, v, __ATOMIC_SEQ_CST); }
W(long, InterlockedExchangeAdd, long *p, long v) { return __sync_fetch_and_add(p, v); }
W(long, InterlockedCompareExchange, long *p, long v, long cmp) { return __sync_val_compare_and_swap(p, cmp, v); }
#endif
