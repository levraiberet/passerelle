// Essai des fils : sections critiques, evenements, semaphores, SRW, variables de condition, TLS, debit.
#include <process.h>
#include <stdio.h>
#include <windows.h>
static CRITICAL_SECTION cs; static SRWLOCK srw = SRWLOCK_INIT; static CONDITION_VARIABLE cv = CONDITION_VARIABLE_INIT;
static volatile long compte, compte2, pret; static HANDLE ev, sem; static __thread int local_;
static unsigned __stdcall travail(void *p) {
	local_ = (int)(size_t)p;
	WaitForSingleObject(ev, INFINITE);
	for (int i = 0; i < 100000; i++) { EnterCriticalSection(&cs); compte++; LeaveCriticalSection(&cs); }
	for (int i = 0; i < 10000; i++) { AcquireSRWLockExclusive(&srw); compte2++; ReleaseSRWLockExclusive(&srw); }
	AcquireSRWLockExclusive(&srw); pret++; WakeAllConditionVariable(&cv); ReleaseSRWLockExclusive(&srw);
	ReleaseSemaphore(sem, 1, NULL);
	return local_ * 2;
}
int main(void) {
	InitializeCriticalSection(&cs); ev = CreateEvent(0, TRUE, FALSE, 0); sem = CreateSemaphore(0, 0, 8, 0);
	HANDLE t[8];
	LARGE_INTEGER a, b, f; QueryPerformanceFrequency(&f); QueryPerformanceCounter(&a);
	for (int i = 0; i < 8; i++) t[i] = (HANDLE)_beginthreadex(0, 0, travail, (void *)(size_t)(i + 1), 0, 0);
	SetEvent(ev);
	AcquireSRWLockExclusive(&srw); while (pret < 8) SleepConditionVariableSRW(&cv, &srw, INFINITE, 0); ReleaseSRWLockExclusive(&srw);
	for (int i = 0; i < 8; i++) WaitForSingleObject(sem, INFINITE);
	DWORD w = WaitForMultipleObjects(8, t, TRUE, 5000), s = 0, c;
	for (int i = 0; i < 8; i++) { GetExitCodeThread(t[i], &c); s += c; CloseHandle(t[i]); }
	QueryPerformanceCounter(&b);
	printf("compte=%ld attente=%lu somme=%lu\n", compte + compte2, w, s);
	printf("delai expire=%lu\n", WaitForSingleObject(CreateEvent(0, 0, 0, 0), 20));
	fprintf(stderr, "duree %.1f ms\n", (b.QuadPart - a.QuadPart) * 1000.0 / f.QuadPart);
	return compte + compte2 == 880000 ? 0 : 1;
}
