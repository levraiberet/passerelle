// Attentes de Windows : aucun signal perdu, puis cout d'un aller-retour quand d'autres fils dorment. Meme resultat attendu sous Windows.
#include <windows.h>
#include <stdio.h>
static HANDLE ping, pong, stop, sem, mtx, dort[32];
static volatile LONG recus, dedans, faux;
static int compte;
static DWORD WINAPI repond(void *p) { int n = (int)(INT_PTR)p; while (n--) { WaitForSingleObject(ping, INFINITE); SetEvent(pong); } return 0; }
static DWORD WINAPI dormeur(void *p) { HANDLE h[2] = {stop, p}; return WaitForMultipleObjects(2, h, FALSE, INFINITE); }
static DWORD WINAPI un(void *p) { if (!WaitForSingleObject(p, 3000)) InterlockedIncrement(&recus); return 0; }
static DWORD WINAPI prend(void *p) { for (int i = 0; i < 2000; i++) if (!WaitForSingleObject(sem, 3000)) InterlockedIncrement(&recus); return 0; }
static DWORD WINAPI verrou(void *p) {
	for (int i = 0; i < 5000; i++) {
		if (WaitForSingleObject(mtx, INFINITE)) InterlockedIncrement(&faux);
		if (InterlockedIncrement(&dedans) != 1) InterlockedIncrement(&faux);
		compte++;
		InterlockedDecrement(&dedans);
		ReleaseMutex(mtx);
	}
	return 0;
}
static double us(LARGE_INTEGER a, int n) { LARGE_INTEGER b, f; QueryPerformanceCounter(&b); QueryPerformanceFrequency(&f); return (b.QuadPart - a.QuadPart) * 1e6 / f.QuadPart / n; }
static double aller_retour(int n) {
	HANDLE t = CreateThread(0, 0, repond, (void *)(INT_PTR)n, 0, 0);
	LARGE_INTEGER a;
	QueryPerformanceCounter(&a);
	for (int i = 0; i < n; i++) SignalObjectAndWait(ping, pong, INFINITE, FALSE);
	double r = us(a, n);
	WaitForSingleObject(t, INFINITE);
	CloseHandle(t);
	return r;
}
int main(void) {
	HANDLE t[32];
	ping = CreateEventA(0, 0, 0, 0); pong = CreateEventA(0, 0, 0, 0); stop = CreateEventA(0, 1, 0, 0);
	int n = 20000;
	HANDLE e = CreateEventA(0, 0, 0, 0);
	recus = 0;
	for (int i = 0; i < 4; i++) t[i] = CreateThread(0, 0, un, e, 0, 0);
	Sleep(1000); // 100 ms ne suffisaient pas toujours a un Windows charge : deux fils ne dormaient pas encore
	for (int i = 0; i < 4; i++) SetEvent(e); // quatre signaux colles, quatre fils qui dorment deja
	WaitForMultipleObjects(4, t, TRUE, INFINITE);
	printf("quatre signaux colles : %ld recus, reste %lu\n", recus, WaitForSingleObject(e, 0));
	recus = 0;
	sem = CreateSemaphoreA(0, 0, 100000, 0);
	for (int i = 0; i < 8; i++) t[i] = CreateThread(0, 0, prend, 0, 0, 0);
	for (int i = 0; i < 4000; i++) ReleaseSemaphore(sem, 4, 0);
	WaitForMultipleObjects(8, t, TRUE, INFINITE);
	printf("semaphore : %ld sur 16000, reste %lu\n", recus, WaitForSingleObject(sem, 0));
	mtx = CreateMutexA(0, 0, 0);
	for (int i = 0; i < 8; i++) t[i] = CreateThread(0, 0, verrou, 0, 0, 0);
	WaitForMultipleObjects(8, t, TRUE, INFINITE);
	printf("mutex : %d sur 40000, %ld faux\n", compte, faux);
	HANDLE deux[2] = {CreateEventA(0, 0, 1, 0), CreateEventA(0, 0, 0, 0)};
	DWORD a = WaitForMultipleObjects(2, deux, TRUE, 30), b = WaitForSingleObject(deux[0], 0); // l'attente de tous ne prend rien si elle echoue
	SetEvent(deux[0]); SetEvent(deux[1]);
	DWORD c = WaitForMultipleObjects(2, deux, TRUE, 1000), d = WaitForSingleObject(deux[1], 0);
	printf("tous : %lu %lu %lu %lu\n", a, b, c, d);
	recus = 0;
	HANDLE m = CreateEventA(0, 1, 0, 0);
	for (int i = 0; i < 4; i++) t[i] = CreateThread(0, 0, un, m, 0, 0);
	Sleep(100);
	PulseEvent(m);
	WaitForMultipleObjects(4, t, TRUE, INFINITE);
	printf("impulsion : %ld recus, reste %lu\n", recus, WaitForSingleObject(m, 0));
	fflush(stdout);
	double seul = aller_retour(n);
	for (int i = 0; i < 32; i++) { dort[i] = CreateEventA(0, 0, 0, 0); t[i] = CreateThread(0, 65536, dormeur, dort[i], 0, 0); }
	Sleep(50);
	double charge = aller_retour(n);
	SetEvent(stop);
	DWORD fin = WaitForMultipleObjects(32, t, TRUE, 5000);
	printf("fin des dormeurs : %lu\n", fin);
	printf("aller-retour : %.1f us seul, %.1f us avec 32 fils endormis\n", seul, charge);
	return faux || fin;
}
