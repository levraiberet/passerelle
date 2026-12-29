// Pools de fils, minuteurs, attentes, fibres, FLS et barrieres : memes sorties que le vrai Windows.
#define _WIN32_WINNT 0x0A00
#include <windows.h>
#include <mmsystem.h>
#include <stdio.h>
#pragma comment(lib, "winmm")

static volatile LONG count, cancelled, fls_freed;
static HANDLE ev;
static void WINAPI work(PTP_CALLBACK_INSTANCE i, void *ctx, PTP_WORK w) { InterlockedAdd(&count, (LONG)(intptr_t)ctx); }
static void WINAPI slow(PTP_CALLBACK_INSTANCE i, void *ctx, PTP_WORK w) { Sleep(100); InterlockedIncrement(&count); }
static void WINAPI simple(PTP_CALLBACK_INSTANCE i, void *ctx) { InterlockedIncrement(&count); SetEventWhenCallbackReturns(i, (HANDLE)ctx); }
static void WINAPI timer(PTP_CALLBACK_INSTANCE i, void *ctx, PTP_TIMER t) { if (InterlockedIncrement(&count) == 3) SetEvent(ev); }
static void WINAPI waited(PTP_CALLBACK_INSTANCE i, void *ctx, PTP_WAIT w, TP_WAIT_RESULT r) { printf("attente : resultat %lu\n", r); SetEvent(ev); }
static DWORD WINAPI old(void *ctx) { SetEvent((HANDLE)ctx); return 0; }
static void CALLBACK queued(void *ctx, BOOLEAN fired) { if (InterlockedIncrement(&count) == 3) SetEvent(ev); }
static void CALLBACK once(void *ctx, BOOLEAN timedout) { printf("enregistree : expiree %d\n", timedout); SetEvent((HANDLE)ctx); }
static void CALLBACK media(UINT id, UINT msg, DWORD_PTR user, DWORD_PTR a, DWORD_PTR b) { if (InterlockedIncrement(&count) == 3) SetEvent((HANDLE)user); }
static void WINAPI cancel_cb(void *ctx, void *cleanup) { InterlockedIncrement(&cancelled); }

static void pools(void) {
	PTP_WORK w = CreateThreadpoolWork(work, (void *)3, 0);
	for (int i = 0; i < 100; i++) SubmitThreadpoolWork(w);
	WaitForThreadpoolWorkCallbacks(w, FALSE);
	printf("travaux : %ld\n", count);
	CloseThreadpoolWork(w);
	count = 0;
	w = CreateThreadpoolWork(slow, 0, 0);
	for (int i = 0; i < 1000; i++) SubmitThreadpoolWork(w);
	WaitForThreadpoolWorkCallbacks(w, TRUE);
	printf("annules : %d\n", count < 1000);
	CloseThreadpoolWork(w);
	count = 0;
	HANDLE done = CreateEventW(0, 0, 0, 0);
	printf("simple : %d", TrySubmitThreadpoolCallback(simple, done, 0));
	DWORD got = WaitForSingleObject(done, 3000);
	printf(" %lu %ld\n", got, count);
	printf("ancien : %d", QueueUserWorkItem(old, done, WT_EXECUTEDEFAULT));
	printf(" %lu\n", WaitForSingleObject(done, 3000));
	// minuteur periodique
	count = 0;
	PTP_TIMER t = CreateThreadpoolTimer(timer, 0, 0);
	printf("pose : %d\n", IsThreadpoolTimerSet(t));
	ULARGE_INTEGER due;
	due.QuadPart = (ULONGLONG)-(20 * 10000LL);
	FILETIME ft = {due.LowPart, due.HighPart};
	DWORD t0 = GetTickCount();
	SetThreadpoolTimer(t, &ft, 30, 0);
	printf("pose : %d\n", IsThreadpoolTimerSet(t));
	DWORD r = WaitForSingleObject(ev, 3000);
	DWORD ms = GetTickCount() - t0;
	printf("trois fois : %lu %d\n", r, ms >= 50 && ms < 600);
	SetThreadpoolTimer(t, 0, 0, 0);
	WaitForThreadpoolTimerCallbacks(t, TRUE);
	LONG n = count;
	Sleep(100);
	printf("arrete : %d %d\n", n == count, IsThreadpoolTimerSet(t));
	CloseThreadpoolTimer(t);
	// attente
	HANDLE obj = CreateEventW(0, 0, 0, 0);
	PTP_WAIT wt = CreateThreadpoolWait(waited, 0, 0);
	SetThreadpoolWait(wt, obj, 0);
	Sleep(30);
	SetEvent(obj);
	WaitForSingleObject(ev, 3000);
	due.QuadPart = (ULONGLONG)-(20 * 10000LL);
	ft.dwLowDateTime = due.LowPart;
	ft.dwHighDateTime = due.HighPart;
	SetThreadpoolWait(wt, obj, &ft);
	WaitForSingleObject(ev, 3000);
	SetThreadpoolWait(wt, obj, 0);
	SetThreadpoolWait(wt, 0, 0);
	SetEvent(obj);
	printf("retiree : %lu\n", WaitForSingleObject(ev, 100));
	WaitForThreadpoolWaitCallbacks(wt, FALSE);
	CloseThreadpoolWait(wt);
	// groupe de nettoyage
	count = 0;
	TP_CALLBACK_ENVIRON env;
	InitializeThreadpoolEnvironment(&env);
	PTP_CLEANUP_GROUP g = CreateThreadpoolCleanupGroup();
	SetThreadpoolCallbackCleanupGroup(&env, g, cancel_cb);
	PTP_WORK w2 = CreateThreadpoolWork(work, (void *)1, &env);
	for (int i = 0; i < 20; i++) SubmitThreadpoolWork(w2);
	CreateThreadpoolTimer(timer, 0, &env);
	CloseThreadpoolCleanupGroupMembers(g, FALSE, 0);
	CloseThreadpoolCleanupGroup(g);
	DestroyThreadpoolEnvironment(&env);
	printf("groupe : %ld, annules %ld\n", count, cancelled);
}
static void queues(void) {
	HANDLE q = CreateTimerQueue(), t = 0, done = CreateEventW(0, 0, 0, 0);
	count = 0;
	printf("file : %d\n", CreateTimerQueueTimer(&t, q, queued, 0, 10, 20, WT_EXECUTEDEFAULT));
	printf("trois : %lu\n", WaitForSingleObject(ev, 3000));
	printf("change : %d\n", ChangeTimerQueueTimer(q, t, 100000, 100000));
	printf("retire : %d\n", DeleteTimerQueueTimer(q, t, INVALID_HANDLE_VALUE));
	CreateTimerQueueTimer(&t, q, queued, 0, 100000, 0, 0);
	printf("file retiree : %d\n", DeleteTimerQueueEx(q, INVALID_HANDLE_VALUE));
	HANDLE obj = CreateEventW(0, 0, 0, 0), h = 0;
	printf("enregistre : %d\n", RegisterWaitForSingleObject(&h, obj, once, done, INFINITE, WT_EXECUTEONLYONCE));
	SetEvent(obj);
	WaitForSingleObject(done, 3000);
	printf("desenregistre : %d\n", UnregisterWaitEx(h, INVALID_HANDLE_VALUE));
	RegisterWaitForSingleObject(&h, obj, once, done, 20, WT_EXECUTEONLYONCE);
	WaitForSingleObject(done, 3000);
	printf("desenregistre : %d\n", UnregisterWaitEx(h, INVALID_HANDLE_VALUE));
	count = 0;
	UINT id = timeSetEvent(10, 0, media, (DWORD_PTR)done, TIME_PERIODIC | TIME_CALLBACK_FUNCTION);
	printf("multimedia : %d %lu\n", id != 0, WaitForSingleObject(done, 3000));
	printf("tue : %u\n", timeKillEvent(id));
	ResetEvent(done);
	id = timeSetEvent(10, 0, (LPTIMECALLBACK)done, 0, TIME_ONESHOT | TIME_CALLBACK_EVENT_SET);
	printf("evenement : %lu\n", WaitForSingleObject(done, 3000));
}
static void *main_fiber, *other;
static DWORD slot;
static void WINAPI fls_free(void *v) { InterlockedIncrement(&fls_freed); printf("fls rendu %d\n", (int)(intptr_t)v); }
static void WINAPI fiber(void *param) {
	printf("fibre : %s, donnee %d, valeur %p\n", (char *)param, *(char *)GetFiberData(), FlsGetValue(slot));
	FlsSetValue(slot, (void *)22);
	double x = 1.5;
	for (int i = 0; i < 3; i++) {
		x *= 2;
		printf("tour %d %.1f\n", i, x);
		SwitchToFiber(main_fiber);
	}
	SwitchToFiber(main_fiber);
}
static DWORD WINAPI thread(void *p) {
	printf("fil : fibre %d\n", IsThreadAFiber());
	FlsSetValue(slot, (void *)33);
	return 0;
}
static void fibers(void) {
	slot = FlsAlloc(fls_free);
	printf("fibre avant : %d\n", IsThreadAFiber());
	main_fiber = ConvertThreadToFiber("principal");
	printf("convertie : %d %d %s\n", main_fiber != 0, IsThreadAFiber(), (char *)GetFiberData());
	printf("deux fois : %d %lu\n", ConvertThreadToFiber(0) != 0, GetLastError());
	FlsSetValue(slot, (void *)11);
	other = CreateFiber(0, fiber, "autre");
	for (int i = 0; i < 4; i++) {
		SwitchToFiber(other);
		printf("retour %d, valeur %d, courante %d\n", i, (int)(intptr_t)FlsGetValue(slot), GetCurrentFiber() == main_fiber);
	}
	DeleteFiber(other);
	printf("rendus : %ld\n", fls_freed);
	printf("defaite : %d %d\n", ConvertFiberToThread(), IsThreadAFiber());
	printf("apres : %d\n", (int)(intptr_t)FlsGetValue(slot));
	HANDLE h = CreateThread(0, 0, thread, 0, 0, 0);
	WaitForSingleObject(h, 3000);
	printf("rendus : %ld\n", fls_freed);
	FlsFree(slot);
	printf("rendus : %ld\n", fls_freed);
}
static SYNCHRONIZATION_BARRIER bar;
static volatile LONG lasts;
static DWORD WINAPI barrier(void *p) {
	for (int i = 0; i < 50; i++) if (EnterSynchronizationBarrier(&bar, 0)) InterlockedIncrement(&lasts);
	return 0;
}
int main(void) {
	setvbuf(stdout, 0, _IONBF, 0);
	ev = CreateEventW(0, 0, 0, 0);
	pools();
	queues();
	fibers();
	HANDLE h[4];
	printf("barriere : %d\n", InitializeSynchronizationBarrier(&bar, 4, -1));
	for (int i = 0; i < 4; i++) h[i] = CreateThread(0, 0, barrier, 0, 0, 0);
	DWORD fin = WaitForMultipleObjects(4, h, TRUE, 10000);
	printf("fin %lu, derniers %ld\n", fin, lasts);
	return 0;
}
