// msvcp140 (et _atomic_wait, concrt) : mutex, variables de condition, std::thread, atomiques, taches de std::async.
#include <sched.h>
#include <time.h>
#include "msvcp.h"

WINAPI void w_AcquireSRWLockExclusive(void *);
WINAPI void w_ReleaseSRWLockExclusive(void *);
WINAPI uint8_t w_TryAcquireSRWLockExclusive(void *);
WINAPI BOOL w_SleepConditionVariableSRW(void *, void *, DWORD, DWORD);
WINAPI void w_WakeConditionVariable(void *);
WINAPI void w_WakeAllConditionVariable(void *);
WINAPI BOOL w_WaitOnAddress(volatile void *, void *, size_t, DWORD);
WINAPI void w_WakeByAddressAll(void *);
WINAPI DWORD w_WaitForSingleObject(HANDLE, DWORD);
WINAPI BOOL w_GetExitCodeThread(HANDLE, DWORD *);
WINAPI BOOL w_CloseHandle(HANDLE);
WINAPI DWORD w_GetCurrentThreadId(void);
WINAPI BOOL w_InitOnceBeginInitialize(_Atomic uintptr_t *, DWORD, BOOL *, void **);
WINAPI BOOL w_InitOnceComplete(_Atomic uintptr_t *, DWORD, void *);
ALIAS(__std_init_once_begin_initialize, w_InitOnceBeginInitialize)
ALIAS(__std_init_once_complete, w_InitOnceComplete)

enum { OK, NOMEM, TIMEDOUT, BUSY, FAILED }; // _Thrd_result
// std::mutex : type, puis une CRITICAL_SECTION facon Microsoft (un mot libre et un SRWLOCK) ; proprietaire et compte plus loin
typedef struct { int type; struct { void *unused, *srw; } __attribute__((aligned(sizeof(void *)))) cs; } Mtx;
_Static_assert(__builtin_offsetof(Mtx, cs.srw) == M(8, 16), "_Mtx_internal_imp_t");
#define OWNER(m) (*(int32_t *)((char *)(m) + M(40, 72)))
#define COUNT(m) (*(int32_t *)((char *)(m) + M(44, 76)))
static int mtx_take(Mtx *m, bool wait) {
	int me = w_GetCurrentThreadId();
	if (OWNER(m) == me) {
		if (!(m->type & 0x100)) return BUSY; // pas recursif
		COUNT(m)++;
		return OK;
	}
	if (wait) w_AcquireSRWLockExclusive(&m->cs.srw);
	else if (!w_TryAcquireSRWLockExclusive(&m->cs.srw)) return BUSY;
	OWNER(m) = me; COUNT(m) = 1;
	return OK;
}
FC(void, mtx_init_in, "_Mtx_init_in_situ", Mtx *m, int type) { memset(m, 0, M(48, 80)); m->type = type; OWNER(m) = -1; }
FC(void, mtx_destroy_in, "_Mtx_destroy_in_situ", Mtx *m) { (void)m; }
FC(int, mtx_init, "_Mtx_init", Mtx **m, int type) { *m = heap_alloc(M(48, 80), true); mtx_init_in(*m, type); return OK; }
FC(void, mtx_destroy, "_Mtx_destroy", Mtx *m) { heap_free(m); }
FC(int, mtx_lock, "_Mtx_lock", Mtx *m) { return mtx_take(m, true); }
FC(int, mtx_trylock, "_Mtx_trylock", Mtx *m) { return mtx_take(m, false); }
FC(int, mtx_unlock, "_Mtx_unlock", Mtx *m) {
	if (--COUNT(m) == 0) { OWNER(m) = -1; w_ReleaseSRWLockExclusive(&m->cs.srw); }
	return OK;
}
FC(int, mtx_owns, "_Mtx_current_owns", Mtx *m) { return COUNT(m) && OWNER(m) == (int)w_GetCurrentThreadId(); }

// std::condition_variable : un compteur (futex) dans le deuxieme mot
typedef void Cnd;
static void *cv_word(Cnd *c) { return (char *)c + sizeof(void *); }
static int cnd_sleep(Cnd *c, Mtx *m, DWORD ms) {
	int owner = OWNER(m), count = COUNT(m);
	OWNER(m) = -1; COUNT(m) = 0;
	BOOL ok = w_SleepConditionVariableSRW(cv_word(c), &m->cs.srw, ms, 0);
	OWNER(m) = owner; COUNT(m) = count;
	return ok ? OK : TIMEDOUT;
}
FC(void, cnd_init_in, "_Cnd_init_in_situ", Cnd *c) { memset(c, 0, M(40, 72)); }
FC(void, cnd_destroy_in, "_Cnd_destroy_in_situ", Cnd *c) { (void)c; }
FC(int, cnd_init, "_Cnd_init", Cnd **c) { *c = heap_alloc(M(40, 72), true); return OK; }
FC(void, cnd_destroy, "_Cnd_destroy", Cnd *c) { heap_free(c); }
FC(int, cnd_wait, "_Cnd_wait", Cnd *c, Mtx *m) { cnd_sleep(c, m, ~0u); return OK; }
FC(int, cnd_signal, "_Cnd_signal", Cnd *c) { w_WakeConditionVariable(cv_word(c)); return OK; }
FC(int, cnd_broadcast, "_Cnd_broadcast", Cnd *c) { w_WakeAllConditionVariable(cv_word(c)); return OK; }
static WINAPI int cnd_timedwait_for(Cnd *c, Mtx *m, unsigned ms) { return cnd_sleep(c, m, ms); }
EXPORT("_Cnd_timedwait_for_unchecked", cnd_timedwait_for)
// std::*_at_thread_exit
static __thread struct { Cnd *c; Mtx *m; int *ready; } at_exit[8];
FC(void, cnd_register, "_Cnd_register_at_thread_exit", Cnd *c, Mtx *m, int *ready) {
	for (int i = 0; i < 8; i++) if (!at_exit[i].m) { at_exit[i].c = c; at_exit[i].m = m; at_exit[i].ready = ready; return; }
}
FC(void, cnd_unregister, "_Cnd_unregister_at_thread_exit", Mtx *m) { for (int i = 0; i < 8; i++) if (at_exit[i].m == m) at_exit[i].m = NULL; }
FC(void, cnd_do_broadcast, "_Cnd_do_broadcast_at_thread_exit", void) {
	for (int i = 0; i < 8; i++) if (at_exit[i].m) {
		if (at_exit[i].ready) *at_exit[i].ready = 1;
		mtx_unlock(at_exit[i].m);
		cnd_broadcast(at_exit[i].c);
		at_exit[i].m = NULL;
	}
}

// --- fils ---------------------------------------------------------------------------------
typedef struct { HANDLE h; uint32_t id; } Thr;
FC(int, thr_join, "_Thrd_join", Thr t, int *code) {
	DWORD c = 0;
	if (w_WaitForSingleObject(t.h, ~0u) || (code && !w_GetExitCodeThread(t.h, &c))) return FAILED;
	if (code) *code = c;
	w_CloseHandle(t.h);
	return OK;
}
FC(int, thr_detach, "_Thrd_detach", Thr t) { return w_CloseHandle(t.h) ? OK : FAILED; }
FC(void, thr_yield, "_Thrd_yield", void) { sched_yield(); }
FC(unsigned, thr_hw, "_Thrd_hardware_concurrency", void) { long n = sysconf(_SC_NPROCESSORS_ONLN); return n > 0 ? n : 1; }
FC(unsigned, thr_id, "_Thrd_id", void) { return w_GetCurrentThreadId(); }
static WINAPI void thr_sleep(unsigned long ms) {
	struct timespec t = {ms / 1000, ms % 1000 * 1000000L};
	while (nanosleep(&t, &t)) {}
}
EXPORT("_Thrd_sleep_for", thr_sleep)
ALIAS(__std_parallel_algorithms_hw_threads, thr_hw)

// --- temps --------------------------------------------------------------------------------
static int64_t mono_ns(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1000000000ll + t.tv_nsec; }
FC(win_i64, perf_count, "_Query_perf_counter", void) { return mono_ns() / 100; }
FC(win_i64, perf_freq, "_Query_perf_frequency", void) { return 10000000; }
FC(win_i64, xtime_ticks, "_Xtime_get_ticks", void) { struct timespec t; clock_gettime(CLOCK_REALTIME, &t); return t.tv_sec * 10000000ll + t.tv_nsec / 100; }

// --- atomiques (std::atomic::wait, et sa variante pour les grandes tailles) ----------------
static WINAPI int wait_direct(const void *a, void *cmp, size_t n, unsigned long ms) { return w_WaitOnAddress((volatile void *)a, cmp, n, ms); }
static WINAPI void notify_direct(const void *a) { w_WakeByAddressAll((void *)a); }
EXPORT("__std_atomic_wait_direct", wait_direct)
EXPORT("__std_atomic_notify_one_direct", notify_direct)
EXPORT("__std_atomic_notify_all_direct", notify_direct)
static pthread_mutex_t ind_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t ind_cond = PTHREAD_COND_INITIALIZER;
typedef WINAPI uint8_t Equal(const void *, void *, size_t, void *);
static WINAPI int wait_indirect(const void *a, void *cmp, size_t n, void *param, Equal *equal, unsigned long ms) {
	struct timespec end;
	clock_gettime(CLOCK_REALTIME, &end);
	end.tv_sec += ms / 1000; end.tv_nsec += ms % 1000 * 1000000L;
	if (end.tv_nsec >= 1000000000L) { end.tv_sec++; end.tv_nsec -= 1000000000L; }
	int r = 1;
	pthread_mutex_lock(&ind_lock);
	if (equal(a, cmp, n, param)) {
		if (ms == ~0u) pthread_cond_wait(&ind_cond, &ind_lock);
		else r = !pthread_cond_timedwait(&ind_cond, &ind_lock, &end);
	}
	pthread_mutex_unlock(&ind_lock);
	if (!r) SETERR(1460);
	return r;
}
static WINAPI void notify_indirect(const void *a) { pthread_mutex_lock(&ind_lock); pthread_cond_broadcast(&ind_cond); pthread_mutex_unlock(&ind_lock); }
EXPORT("__std_atomic_wait_indirect", wait_indirect)
EXPORT("__std_atomic_notify_one_indirect", notify_indirect)
EXPORT("__std_atomic_notify_all_indirect", notify_indirect)
static WINAPI win_u64 deadline(win_u64 ms) { return ms == ~0ull ? ~0ull : (win_u64)(mono_ns() / 1000000) + ms; }
static WINAPI unsigned long remaining(win_u64 end) {
	if (end == ~0ull) return ~0u;
	uint64_t now = mono_ns() / 1000000;
	return now >= end ? 0 : end - now > 864000000 ? 864000000 : (unsigned long)(end - now);
}
EXPORT("__std_atomic_wait_get_deadline", deadline)
EXPORT("__std_atomic_wait_get_remaining_timeout", remaining)

// --- std::async (taches de la bibliotheque de Microsoft) : un fil par tache ---------------
typedef struct { void *work; void (CRTAPI *run)(void *); void *data; } Chore;
static WINAPI DWORD chore_thread(void *p) { Chore *c = p; c->run(c->data); return 0; }
FC(int, chore_schedule, M("?_Schedule_chore@details@Concurrency@@YAHPAU_Threadpool_chore@12@@Z", "?_Schedule_chore@details@Concurrency@@YAHPEAU_Threadpool_chore@12@@Z"), Chore *c) {
	DWORD id;
	HANDLE h = thread_create(0, (void *)chore_thread, c, 0, &id);
	if (!h) return 1;
	w_CloseHandle(h);
	return 0;
}
FC(void, chore_release, M("?_Release_chore@details@Concurrency@@YAXPAU_Threadpool_chore@12@@Z", "?_Release_chore@details@Concurrency@@YAXPEAU_Threadpool_chore@12@@Z"), Chore *c) { if (c) c->work = NULL; }
FC(void, chore_unobserved, "?_ReportUnobservedException@details@Concurrency@@YAXXZ", void) {
	message_fatal("Le programme s'est arrete", "exception jamais observee dans une tache");
	w_ExitProcess(3);
}
MT(void, report_unhandled, M("?ReportUnhandledError@_ExceptionHolder@details@Concurrency@@AAEXXZ", "?ReportUnhandledError@_ExceptionHolder@details@Concurrency@@AEAAXXZ"), void *self) { chore_unobserved(); }
MT(void, context_capture, M("?_Capture@_ContextCallback@details@Concurrency@@AAEXXZ", "?_Capture@_ContextCallback@details@Concurrency@@AEAAXXZ"), void *self) { *(void **)self = NULL; }
MT(void, context_reset, M("?_Reset@_ContextCallback@details@Concurrency@@AAEXXZ", "?_Reset@_ContextCallback@details@Concurrency@@AEAAXXZ"), void *self) { *(void **)self = NULL; }
MT(void *, continuation_ctor, M("??0task_continuation_context@Concurrency@@AAE@XZ", "??0task_continuation_context@Concurrency@@AEAA@XZ"), void **self) { self[0] = NULL; *(uint8_t *)(self + 1) = 0; return self; }
// _CallInContext(std::function<void()>, bool) : appelle la fonction puis la detruit (vtable : copie, deplacement, appel, type, destruction)
typedef struct { uintptr_t w[M(10, 8)]; } Function;
static void function_run(Function *f) {
	void *impl = (void *)f->w[M(9, 7)];
	if (!impl) return;
	((METHOD void (*)(void *))VSLOT(impl, 2))(impl);
	((METHOD void (*)(void *, int))VSLOT(impl, 4))(impl, impl != (void *)f);
}
#ifdef __i386__
MT(void, call_in_context, "?_CallInContext@_ContextCallback@details@Concurrency@@QBEXV?$function@$$A6AXXZ@std@@_N@Z", void *self, Function f, int ignore) { function_run(&f); }
#else
MT(void, call_in_context, "?_CallInContext@_ContextCallback@details@Concurrency@@QEBAXV?$function@$$A6AXXZ@std@@_N@Z", void *self, Function *f, int ignore) { function_run(f); }
#endif
#define NOP(id, s32, s64) MT(void, id, M(s32, s64), void *self) {}
NOP(log_cancel, "?_LogCancelTask@_TaskEventLogger@details@Concurrency@@QAEXXZ", "?_LogCancelTask@_TaskEventLogger@details@Concurrency@@QEAAXXZ")
NOP(log_done, "?_LogTaskCompleted@_TaskEventLogger@details@Concurrency@@QAEXXZ", "?_LogTaskCompleted@_TaskEventLogger@details@Concurrency@@QEAAXXZ")
NOP(log_exec, "?_LogTaskExecutionCompleted@_TaskEventLogger@details@Concurrency@@QAEXXZ", "?_LogTaskExecutionCompleted@_TaskEventLogger@details@Concurrency@@QEAAXXZ")
NOP(log_work, "?_LogWorkItemCompleted@_TaskEventLogger@details@Concurrency@@QAEXXZ", "?_LogWorkItemCompleted@_TaskEventLogger@details@Concurrency@@QEAAXXZ")
NOP(log_start, "?_LogWorkItemStarted@_TaskEventLogger@details@Concurrency@@QAEXXZ", "?_LogWorkItemStarted@_TaskEventLogger@details@Concurrency@@QEAAXXZ")
MT(void, log_schedule, M("?_LogScheduleTask@_TaskEventLogger@details@Concurrency@@QAEX_N@Z", "?_LogScheduleTask@_TaskEventLogger@details@Concurrency@@QEAAX_N@Z"), void *self, int b) {}
FC(long, concurrency_id, "?GetCurrentThreadId@platform@details@Concurrency@@YAJXZ", void) { return w_GetCurrentThreadId(); }
