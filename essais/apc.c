// APC : QueueUserAPC, attentes alertables, routines d'achevement (ReadFileEx, WriteFileEx, WSARecv, WSASend).
// La sortie doit etre celle du vrai Windows. Tout reste sur la machine (127.0.0.1).
#define _WIN32_WINNT 0x0A00
#include <winsock2.h>
#include <windows.h>
#include <stdio.h>
#include <string.h>

static int ordre[16], nordre;
static void CALLBACK note(ULONG_PTR v) { ordre[nordre++] = (int)v; }
static void CALLBACK renvoie(ULONG_PTR v) { ordre[nordre++] = (int)v; QueueUserAPC(note, GetCurrentThread(), v + 1); }
static void montre(const char *quoi, DWORD r) {
	printf("%s : %lu, appels", quoi, r);
	for (int i = 0; i < nordre; i++) printf(" %d", ordre[i]);
	printf("\n");
	nordre = 0;
}
static HANDLE pret, va;
static DWORD resultat;
static DWORD WINAPI dormeur(void *p) {
	SetEvent(pret);
	WaitForSingleObject(va, INFINITE); // pas alertable : les appels attendent
	printf("avant l'attente alertable : %d appel\n", nordre);
	resultat = WaitForSingleObjectEx(pret, 5000, TRUE);
	return 0;
}
static DWORD WINAPI attend_apc(void *p) { SetEvent(pret); resultat = SleepEx(5000, TRUE); return 0; }
static void base(void) {
	HANDLE moi = GetCurrentThread(), ev = CreateEventW(0, TRUE, FALSE, 0);
	printf("QueueUserAPC %d\n", QueueUserAPC(note, moi, 1) != 0);
	QueueUserAPC(note, moi, 2);
	montre("SleepEx non alertable", SleepEx(0, FALSE));
	montre("SleepEx alertable", SleepEx(0, TRUE));
	montre("SleepEx sans appel", SleepEx(10, TRUE));
	QueueUserAPC(renvoie, moi, 5);
	montre("appel qui en ajoute un", SleepEx(100, TRUE));
	montre("attente sans appel", WaitForSingleObjectEx(ev, 20, TRUE));
	QueueUserAPC(note, moi, 7);
	montre("objet non signale", WaitForSingleObjectEx(ev, INFINITE, TRUE));
	SetEvent(ev);
	montre("objet signale, rien a faire", WaitForSingleObjectEx(ev, 20, TRUE));
	HANDLE deux[2] = { CreateEventW(0, TRUE, FALSE, 0), CreateEventW(0, TRUE, FALSE, 0) };
	QueueUserAPC(note, moi, 8);
	montre("plusieurs objets, un appel", WaitForMultipleObjectsEx(2, deux, FALSE, 1000, TRUE));
	SetEvent(deux[1]);
	montre("le deuxieme signale", WaitForMultipleObjectsEx(2, deux, FALSE, 1000, TRUE));
	QueueUserAPC(note, moi, 9);
	montre("tous, un appel", WaitForMultipleObjectsEx(2, deux, TRUE, 1000, TRUE));
	montre("tous, delai", WaitForMultipleObjectsEx(2, deux, TRUE, 20, TRUE));
	QueueUserAPC(note, moi, 10);
	montre("SignalObjectAndWait", SignalObjectAndWait(ev, deux[0], 1000, TRUE));
	QueueUserAPC(note, moi, 11);
	montre("MsgWaitForMultipleObjectsEx", MsgWaitForMultipleObjectsEx(1, deux, 1000, QS_POSTMESSAGE, MWMO_ALERTABLE));
	HANDLE port = CreateIoCompletionPort(INVALID_HANDLE_VALUE, 0, 0, 0);
	OVERLAPPED_ENTRY e[4];
	ULONG n = 0;
	QueueUserAPC(note, moi, 12);
	BOOL r = GetQueuedCompletionStatusEx(port, e, 4, &n, 1000, TRUE);
	DWORD err = GetLastError();
	printf("GetQueuedCompletionStatusEx %d %lu\n", r, err);
	montre("  ses appels", 0);
	pret = CreateEventW(0, FALSE, FALSE, 0);
	va = CreateEventW(0, FALSE, FALSE, 0);
	HANDLE t = CreateThread(0, 0, dormeur, 0, 0, 0);
	WaitForSingleObject(pret, INFINITE);
	QueueUserAPC(note, t, 20);
	QueueUserAPC(note, t, 21);
	SetEvent(va);
	WaitForSingleObject(t, INFINITE);
	montre("fil : appels poses avant", resultat);
	t = CreateThread(0, 0, attend_apc, 0, 0, 0);
	WaitForSingleObject(pret, INFINITE);
	Sleep(50);
	QueueUserAPC(note, t, 22);
	WaitForSingleObject(t, INFINITE);
	montre("fil : appel pendant l'attente", resultat);
	NTSTATUS (NTAPI *delai)(BOOLEAN, LARGE_INTEGER *) = (void *)GetProcAddress(GetModuleHandleA("ntdll"), "NtDelayExecution");
	LARGE_INTEGER due;
	due.QuadPart = -100000;
	QueueUserAPC(note, moi, 23);
	montre("NtDelayExecution", (DWORD)delai(TRUE, &due));
}

static DWORD fin_err, fin_n, fin_fois;
static OVERLAPPED *fin_ov;
static void CALLBACK fini(DWORD err, DWORD n, OVERLAPPED *ov) { fin_err = err; fin_n = n; fin_ov = ov; fin_fois++; }
static void fichiers(void) {
	char dir[MAX_PATH], nom[MAX_PATH], b[64] = "";
	GetTempPathA(MAX_PATH, dir);
	GetTempFileNameA(dir, "apc", 0, nom);
	HANDLE f = CreateFileA(nom, GENERIC_READ | GENERIC_WRITE, 0, 0, CREATE_ALWAYS, FILE_FLAG_OVERLAPPED, 0);
	static OVERLAPPED o;
	o.hEvent = (HANDLE)(ULONG_PTR)0x1234; // au programme
	BOOL r = WriteFileEx(f, "bonjour le monde", 16, &o, fini);
	printf("WriteFileEx %d, routine pas encore lancee %d\n", r, fin_fois == 0);
	DWORD s = SleepEx(1000, TRUE);
	printf("  attente %lu : erreur %lu, %lu octets, bon OVERLAPPED %d, hEvent intact %d\n", s, fin_err, fin_n, fin_ov == &o, o.hEvent == (HANDLE)(ULONG_PTR)0x1234);
	o.Offset = 8;
	r = ReadFileEx(f, b, sizeof b - 1, &o, fini);
	s = SleepEx(1000, TRUE);
	printf("ReadFileEx %d, attente %lu : erreur %lu, %lu octets [%s]\n", r, s, fin_err, fin_n, b);
	o.Offset = 100;
	fin_fois = 0;
	r = ReadFileEx(f, b, 4, &o, fini);
	DWORD e = r ? 0 : GetLastError();
	s = SleepEx(50, TRUE);
	printf("au-dela de la fin %d %lu, attente %lu, routine %lu erreur %lu\n", r, e, s, fin_fois, fin_fois ? fin_err : 0);
	CloseHandle(f);
	DeleteFileA(nom);
}

static void CALLBACK recu(DWORD err, DWORD n, WSAOVERLAPPED *ov, DWORD flags) { fin_err = err; fin_n = n; fin_ov = ov; fin_fois++; }
static void voir(const char *quoi, int r, WSAOVERLAPPED *o) {
	int e = r ? WSAGetLastError() : 0;
	fin_fois = 0;
	DWORD s = SleepEx(200, TRUE);
	printf("%s : %d %d, attente %lu, routine %lu", quoi, r, e, s, fin_fois);
	if (fin_fois) printf(" erreur %lu octets %lu ov %d", fin_err, fin_n, fin_ov == o);
	printf("\n");
}
static void sockets(void) {
	WSADATA w;
	WSAStartup(0x202, &w);
	SOCKET l = socket(AF_INET, SOCK_STREAM, 0), c = socket(AF_INET, SOCK_STREAM, 0);
	struct sockaddr_in a = {0};
	a.sin_family = AF_INET;
	a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
	int n = sizeof a;
	bind(l, (void *)&a, n);
	listen(l, 1);
	getsockname(l, (void *)&a, &n);
	connect(c, (void *)&a, n);
	SOCKET s = accept(l, 0, 0);
	char b[64] = "";
	WSABUF wb = { sizeof b - 1, b }, out = { 5, "salut" };
	static WSAOVERLAPPED o, q;
	o.hEvent = (HANDLE)(ULONG_PTR)0x55;
	DWORD got = 0, flags = 0;
	int r = WSARecv(s, &wb, 1, &got, &flags, &o, recu);
	voir("WSARecv en attente", r, &o);
	fin_fois = 0;
	send(c, "abc", 3, 0);
	DWORD res = SleepEx(2000, TRUE);
	printf("  donnees arrivees : %lu, erreur %lu, %lu octets [%s], hEvent %d\n", res, fin_err, fin_n, b, o.hEvent == (HANDLE)(ULONG_PTR)0x55);
	DWORD m = 0, f2 = 0;
	printf("WSAGetOverlappedResult %d", WSAGetOverlappedResult(s, &o, &m, FALSE, &f2));
	printf(" %lu\n", m);
	send(c, "defg", 4, 0);
	Sleep(50);
	flags = 0;
	r = WSARecv(s, &wb, 1, &got, &flags, &o, recu);
	voir("WSARecv immediat", r, &o);
	r = WSASend(c, &out, 1, &got, 0, &q, recu);
	voir("WSASend", r, &q);
	recv(s, b, sizeof b, 0);
	flags = 0;
	shutdown(c, SD_SEND);
	Sleep(50);
	r = WSARecv(s, &wb, 1, &got, &flags, &o, recu);
	voir("pair ferme", r, &o);
	flags = 0;
	r = WSARecv(c, &wb, 1, &got, &flags, &o, recu);
	int e = r ? WSAGetLastError() : 0;
	closesocket(c);
	fin_fois = 0;
	res = SleepEx(2000, TRUE);
	printf("socket fermee pendant l'attente : %d %d, attente %lu, routine %lu erreur %lu\n", r, e, res, fin_fois, fin_err);
	closesocket(s);
	closesocket(l);
}
int main(void) {
	setvbuf(stdout, NULL, _IONBF, 0);
	base();
	fichiers();
	sockets();
	return 0;
}
