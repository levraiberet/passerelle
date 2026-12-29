// Winsock (select, evenements, messages, superpose, ports d'achevement, AcceptEx, IPv6) et tubes nommes.
// La sortie doit etre la meme sous Windows et sous passerelle. Tout reste sur la machine (127.0.0.1, ::1).
#include <winsock2.h>
#include <ws2tcpip.h>
#include <mswsock.h>
#include <windows.h>
#include <stdio.h>

#define V(x) printf("%-52s %ld\n", #x, (long)(x))
#define E(x) do { SetLastError(0); long r_ = (long)(x); printf("%-52s %ld err %lu\n", #x, r_, r_ == 0 || r_ == -1 ? GetLastError() : 0); } while (0)

static SOCKET serve(int family, int *port) {
	SOCKET s = socket(family, SOCK_STREAM, 0);
	struct sockaddr_storage a = {0};
	a.ss_family = family;
	if (family == AF_INET) ((struct sockaddr_in *)&a)->sin_addr.s_addr = htonl(INADDR_LOOPBACK);
	else ((struct sockaddr_in6 *)&a)->sin6_addr = in6addr_loopback;
	int n = family == AF_INET ? sizeof(struct sockaddr_in) : sizeof(struct sockaddr_in6);
	V(bind(s, (void *)&a, n));
	V(listen(s, 4));
	getsockname(s, (void *)&a, &n);
	*port = family == AF_INET ? ntohs(((struct sockaddr_in *)&a)->sin_port) : ntohs(((struct sockaddr_in6 *)&a)->sin6_port);
	return s;
}
static struct sockaddr_in local4(int port) {
	struct sockaddr_in a = {0};
	a.sin_family = AF_INET;
	a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
	a.sin_port = htons(port);
	return a;
}
static void sockets_simple(void) {
	printf("--- select, IPv6, delais\n");
	int port;
	SOCKET l = serve(AF_INET6, &port), c = socket(AF_INET6, SOCK_STREAM, 0);
	struct sockaddr_in6 a = {0};
	a.sin6_family = AF_INET6; a.sin6_addr = in6addr_loopback; a.sin6_port = htons(port);
	V(connect(c, (void *)&a, sizeof a));
	fd_set r;
	FD_ZERO(&r); FD_SET(l, &r);
	struct timeval t = {2, 0};
	V(select(0, &r, NULL, NULL, &t));
	struct sockaddr_in6 peer;
	int pn = sizeof peer;
	SOCKET s = accept(l, (void *)&peer, &pn);
	char text[64] = "";
	inet_ntop(AF_INET6, &peer.sin6_addr, text, sizeof text);
	printf("pair %s famille %d taille %d\n", text, peer.sin6_family, pn);
	V(send(c, "bonjour", 7, 0));
	V(recv(s, text, 3, MSG_PEEK));
	V(recv(s, text, sizeof text, 0));
	FD_ZERO(&r); FD_SET(s, &r);
	t.tv_sec = 0; t.tv_usec = 20000;
	V(select(0, &r, NULL, NULL, &t));
	DWORD ms = 100;
	V(setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, (char *)&ms, sizeof ms));
	E(recv(s, text, sizeof text, 0));
	u_long on = 1;
	V(ioctlsocket(c, FIONBIO, &on));
	E(recv(c, text, sizeof text, 0));
	E(select(0, NULL, NULL, NULL, &t));
	closesocket(c);
	V(recv(s, text, sizeof text, 0));
	closesocket(s); closesocket(l);
	E(connect(s = socket(AF_INET, SOCK_STREAM, 0), (void *)&a, 3));
	closesocket(s);
	struct addrinfo h = {0}, *res = NULL, *i;
	h.ai_family = AF_INET; h.ai_socktype = SOCK_STREAM;
	V(getaddrinfo("localhost", "8080", &h, &res));
	for (i = res; i; i = i->ai_next) printf("  adresse %s port %d famille %d\n", inet_ntoa(((struct sockaddr_in *)i->ai_addr)->sin_addr), ntohs(((struct sockaddr_in *)i->ai_addr)->sin_port), i->ai_family);
	freeaddrinfo(res);
	h.ai_family = AF_INET6; h.ai_flags = AI_NUMERICHOST;
	V(getaddrinfo("::1", NULL, &h, &res));
	freeaddrinfo(res);
	E(getaddrinfo("pas-une-adresse", NULL, &h, &res));
}
static void events(void) {
	printf("--- WSAEventSelect\n");
	int port;
	SOCKET l = serve(AF_INET, &port), c = socket(AF_INET, SOCK_STREAM, 0);
	HANDLE el = WSACreateEvent(), ec = WSACreateEvent(), es = WSACreateEvent();
	V(WSAEventSelect(l, el, FD_ACCEPT));
	V(WSAEventSelect(c, ec, FD_CONNECT | FD_READ | FD_CLOSE));
	V(WaitForSingleObject(ec, 100));
	struct sockaddr_in a = local4(port);
	E(connect(c, (void *)&a, sizeof a));
	WSANETWORKEVENTS n;
	V(WaitForSingleObject(el, 3000));
	V(WSAEnumNetworkEvents(l, el, &n));
	V(n.lNetworkEvents);
	SOCKET s = accept(l, NULL, NULL);
	V(WSAEventSelect(s, es, FD_READ | FD_CLOSE));
	V(WaitForSingleObject(ec, 3000));
	WSAEnumNetworkEvents(c, ec, &n);
	V(n.lNetworkEvents);
	V(n.iErrorCode[FD_CONNECT_BIT]);
	V(send(s, "abcdef", 6, 0));
	HANDLE h[2] = {es, ec};
	V(WSAWaitForMultipleEvents(2, h, FALSE, 3000, FALSE));
	WSAEnumNetworkEvents(c, ec, &n);
	V(n.lNetworkEvents);
	char b[16];
	V(recv(c, b, 2, 0));
	V(WaitForSingleObject(ec, 3000));
	WSAEnumNetworkEvents(c, ec, &n);
	V(n.lNetworkEvents);
	V(recv(c, b, sizeof b, 0));
	closesocket(s);
	V(WaitForSingleObject(ec, 3000));
	WSAEnumNetworkEvents(c, ec, &n);
	V(n.lNetworkEvents);
	V(n.iErrorCode[FD_CLOSE_BIT]);
	closesocket(c); closesocket(l);
	// connexion refusee
	c = socket(AF_INET, SOCK_STREAM, 0);
	WSAEventSelect(c, ec, FD_CONNECT);
	ResetEvent(ec);
	a = local4(1);
	E(connect(c, (void *)&a, sizeof a));
	V(WaitForSingleObject(ec, 10000));
	WSAEnumNetworkEvents(c, ec, &n);
	V(n.lNetworkEvents);
	V(n.iErrorCode[FD_CONNECT_BIT]);
	closesocket(c);
}
static int stage;
static SOCKET ws_listen, ws_client, ws_server;
static LRESULT CALLBACK proc(HWND w, UINT m, WPARAM wp, LPARAM lp) {
	if (m != WM_APP) return DefWindowProcA(w, m, wp, lp);
	SOCKET s = wp;
	int ev = WSAGETSELECTEVENT(lp), err = WSAGETSELECTERROR(lp);
	char b[64];
	const char *who = s == ws_listen ? "ecoute" : s == ws_client ? "client" : "serveur";
	if (ev == FD_ACCEPT) { ws_server = accept(s, NULL, NULL); printf("message %s ACCEPT %d\n", who, err); }
	else if (ev == FD_CONNECT) printf("message %s CONNECT %d\n", who, err);
	else if (ev == FD_WRITE) { if (s == ws_client) { printf("message %s WRITE %d\n", who, err); send(s, "salut", 5, 0); } }
	else if (ev == FD_READ) { int n = recv(s, b, sizeof b, 0); printf("message %s READ %d octets %d\n", who, err, n); if (s == ws_server) closesocket(s), ws_server = 0; }
	else if (ev == FD_CLOSE) { printf("message %s CLOSE %d\n", who, err); stage = 1; }
	return 0;
}
static void messages(void) {
	printf("--- WSAAsyncSelect\n");
	WNDCLASSA wc = {0};
	wc.lpfnWndProc = proc; wc.lpszClassName = "essai-reseau"; wc.hInstance = GetModuleHandleA(NULL);
	RegisterClassA(&wc);
	HWND w = CreateWindowExA(0, "essai-reseau", "", 0, 0, 0, 0, 0, HWND_MESSAGE, NULL, wc.hInstance, NULL);
	V(w != NULL);
	int port;
	ws_listen = serve(AF_INET, &port);
	ws_client = socket(AF_INET, SOCK_STREAM, 0);
	V(WSAAsyncSelect(ws_listen, w, WM_APP, FD_ACCEPT | FD_READ | FD_CLOSE));
	V(WSAAsyncSelect(ws_client, w, WM_APP, FD_CONNECT | FD_READ | FD_WRITE | FD_CLOSE));
	struct sockaddr_in a = local4(port);
	E(connect(ws_client, (void *)&a, sizeof a));
	SetTimer(w, 1, 5000, NULL);
	MSG m;
	// l'ordre entre les deux sockets n'est pas garanti : CONNECT/WRITE du client et ACCEPT sont tries a la lecture
	while (!stage && GetMessageA(&m, NULL, 0, 0) > 0 && m.message != WM_TIMER) DispatchMessageA(&m);
	V(stage);
	closesocket(ws_client); closesocket(ws_listen);
	DestroyWindow(w);
}
static void overlapped(void) {
	printf("--- superpose et port d'achevement\n");
	int port;
	SOCKET l = serve(AF_INET, &port);
	HANDLE cp = CreateIoCompletionPort(INVALID_HANDLE_VALUE, NULL, 0, 0);
	V(cp != NULL);
	V(CreateIoCompletionPort((HANDLE)l, cp, 11, 0) == cp);
	LPFN_ACCEPTEX acceptx;
	LPFN_CONNECTEX connectx;
	LPFN_GETACCEPTEXSOCKADDRS addrs;
	GUID g1 = WSAID_ACCEPTEX, g2 = WSAID_CONNECTEX, g3 = WSAID_GETACCEPTEXSOCKADDRS;
	DWORD n;
	V(WSAIoctl(l, SIO_GET_EXTENSION_FUNCTION_POINTER, &g1, sizeof g1, &acceptx, sizeof acceptx, &n, NULL, NULL));
	V(WSAIoctl(l, SIO_GET_EXTENSION_FUNCTION_POINTER, &g2, sizeof g2, &connectx, sizeof connectx, &n, NULL, NULL));
	V(WSAIoctl(l, SIO_GET_EXTENSION_FUNCTION_POINTER, &g3, sizeof g3, &addrs, sizeof addrs, &n, NULL, NULL));
	SOCKET s = WSASocketA(AF_INET, SOCK_STREAM, 0, NULL, 0, WSA_FLAG_OVERLAPPED), c = WSASocketA(AF_INET, SOCK_STREAM, 0, NULL, 0, WSA_FLAG_OVERLAPPED);
	static char ab[256], rb[64], rb2[64];
	OVERLAPPED oa = {0}, oc = {0}, orv = {0}, os = {0};
	DWORD got = 0, bytes;
	ULONG_PTR key;
	OVERLAPPED *po;
	V(acceptx(l, s, ab, 16, sizeof(struct sockaddr_in) + 16, sizeof(struct sockaddr_in) + 16, &got, &oa));
	V(WSAGetLastError());
	CreateIoCompletionPort((HANDLE)c, cp, 22, 0);
	struct sockaddr_in any = local4(0), a = local4(port);
	V(bind(c, (void *)&any, sizeof any));
	BOOL ok = connectx(c, (void *)&a, sizeof a, "premier", 7, NULL, &oc);
	V(ok || WSAGetLastError() == ERROR_IO_PENDING);
	int seen = 0;
	while (seen < 2) {
		ok = GetQueuedCompletionStatus(cp, &bytes, &key, &po, 3000);
		if (!po) break;
		seen++;
		if (po == &oa) printf("  accepte : ok %d cle %lu octets %lu [%.*s]\n", ok, (unsigned long)key, bytes, (int)bytes, ab);
	}
	V(seen);
	struct sockaddr *la, *ra;
	int ll, rl;
	addrs(ab, 16, sizeof(struct sockaddr_in) + 16, sizeof(struct sockaddr_in) + 16, &la, &ll, &ra, &rl);
	printf("  local %d port ok %d, distant %d %s\n", la->sa_family, ntohs(((struct sockaddr_in *)la)->sin_port) == port, ra->sa_family, inet_ntoa(((struct sockaddr_in *)ra)->sin_addr));
	CreateIoCompletionPort((HANDLE)s, cp, 33, 0);
	WSABUF wb[2] = {{4, rb}, {60, rb2}};
	DWORD flags = 0;
	E(WSARecv(s, wb, 2, &got, &flags, &orv, NULL));
	E(GetQueuedCompletionStatus(cp, &bytes, &key, &po, 50));
	WSABUF sb[2] = {{3, "abc"}, {5, "defgh"}};
	V(WSASend(c, sb, 2, &got, 0, &os, NULL));
	char fin[2][96] = {"", ""}; // l'ordre des deux annonces n'est pas garanti
	for (seen = 0; seen < 2; seen++) {
		ok = GetQueuedCompletionStatus(cp, &bytes, &key, &po, 3000);
		if (po == &orv) snprintf(fin[0], 96, "  recu : ok %d cle %lu octets %lu [%.4s|%.4s]", ok, (unsigned long)key, bytes, rb, rb2);
		else if (po == &os) snprintf(fin[1], 96, "  envoye : ok %d cle %lu octets %lu", ok, (unsigned long)key, bytes);
	}
	printf("%s\n%s\n", fin[0], fin[1]);
	HANDLE ev = CreateEventA(NULL, TRUE, FALSE, NULL);
	OVERLAPPED oe = {0};
	oe.hEvent = (HANDLE)((ULONG_PTR)ev | 1); // pas d'annonce sur le port
	E(ReadFile((HANDLE)s, rb, sizeof rb, &got, &oe));
	V(send(c, "xyz", 3, 0));
	V(WaitForSingleObject(ev, 3000));
	V(GetOverlappedResult((HANDLE)s, &oe, &bytes, FALSE));
	V(bytes);
	memset(&orv, 0, sizeof orv);
	flags = 0;
	E(WSARecv(s, wb, 1, &got, &flags, &orv, NULL));
	V(CancelIoEx((HANDLE)s, &orv));
	ok = GetQueuedCompletionStatus(cp, &bytes, &key, &po, 3000);
	printf("  annule : ok %d err %lu cle %lu\n", ok, GetLastError(), (unsigned long)key);
	memset(&orv, 0, sizeof orv);
	E(WSARecv(s, wb, 1, &got, &flags, &orv, NULL));
	closesocket(c);
	ok = GetQueuedCompletionStatus(cp, &bytes, &key, &po, 3000);
	printf("  pair ferme : ok %d octets %lu\n", ok, bytes);
	closesocket(s); closesocket(l);
	V(PostQueuedCompletionStatus(cp, 5, 6, NULL));
	V(GetQueuedCompletionStatus(cp, &bytes, &key, &po, 0));
	V(bytes + key);
	CloseHandle(cp);
}
#define PIPE "\\\\.\\pipe\\essai-beret"
static DWORD WINAPI client(void *arg) {
	DWORD n;
	char b[64];
	V(WaitNamedPipeA(PIPE, 3000));
	HANDLE h = CreateFileA(PIPE, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
	V(h != INVALID_HANDLE_VALUE);
	V(WriteFile(h, "du client", 9, &n, NULL));
	BOOL lu = ReadFile(h, b, sizeof b, &n, NULL);
	Sleep(100); // laisse le serveur sortir de FlushFileBuffers et l'ecrire avant nous
	V(lu);
	printf("  le client lit %lu [%.*s]\n", n, (int)n, b);
	CloseHandle(h);
	return 0;
}
static void pipes(void) {
	printf("--- tubes nommes\n");
	DWORD n, avail, left, mode;
	char b[64];
	E(CreateFileA(PIPE, GENERIC_READ, 0, NULL, OPEN_EXISTING, 0, NULL) == INVALID_HANDLE_VALUE ? 0 : 1);
	E(WaitNamedPipeA(PIPE, 10));
	HANDLE s = CreateNamedPipeA(PIPE, PIPE_ACCESS_DUPLEX, PIPE_TYPE_BYTE, 1, 4096, 4096, 0, NULL);
	V(s != INVALID_HANDLE_VALUE);
	E(CreateNamedPipeA(PIPE, PIPE_ACCESS_DUPLEX, PIPE_TYPE_BYTE, 1, 4096, 4096, 0, NULL) == INVALID_HANDLE_VALUE ? 0 : 1);
	HANDLE t = CreateThread(NULL, 0, client, NULL, 0, NULL);
	BOOL relie = ConnectNamedPipe(s, NULL) || GetLastError() == ERROR_PIPE_CONNECTED;
	V(ReadFile(s, b, 3, &n, NULL));
	V(relie);
	printf("  le serveur lit %lu [%.*s]\n", n, (int)n, b);
	V(PeekNamedPipe(s, b, sizeof b, &n, &avail, &left));
	printf("  apercu %lu dispo %lu [%.*s]\n", n, avail, (int)n, b);
	V(ReadFile(s, b, sizeof b, &n, NULL));
	V(n);
	V(WriteFile(s, "du serveur", 10, &n, NULL));
	V(FlushFileBuffers(s));
	WaitForSingleObject(t, 5000);
	E(ReadFile(s, b, sizeof b, &n, NULL)); // le client a ferme
	V(DisconnectNamedPipe(s));
	// superpose, puis coupure par le serveur
	CloseHandle(s);
	s = CreateNamedPipeA(PIPE, PIPE_ACCESS_DUPLEX | FILE_FLAG_OVERLAPPED, PIPE_TYPE_MESSAGE | PIPE_READMODE_MESSAGE, 2, 4096, 4096, 0, NULL);
	OVERLAPPED o = {0}, r = {0};
	o.hEvent = CreateEventA(NULL, TRUE, FALSE, NULL);
	r.hEvent = CreateEventA(NULL, TRUE, FALSE, NULL);
	E(ConnectNamedPipe(s, &o));
	V(WaitForSingleObject(o.hEvent, 20));
	HANDLE c = CreateFileA(PIPE, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
	V(c != INVALID_HANDLE_VALUE);
	V(WaitForSingleObject(o.hEvent, 3000));
	V(GetOverlappedResult(s, &o, &n, TRUE));
	E(CreateFileA(PIPE, GENERIC_READ, 0, NULL, OPEN_EXISTING, 0, NULL) == INVALID_HANDLE_VALUE ? 0 : 1);
	E(ReadFile(s, b, 4, &n, &r));
	DWORD w;
	V(WriteFile(c, "un message", 10, &w, NULL));
	V(WaitForSingleObject(r.hEvent, 3000));
	E(GetOverlappedResult(s, &r, &n, TRUE));
	V(n);
	E(ReadFile(s, b, sizeof b, &n, &r) ? 1 : GetLastError() == ERROR_IO_PENDING);
	GetOverlappedResult(s, &r, &n, TRUE);
	printf("  suite %lu [%.*s]\n", n, (int)n, b);
	mode = PIPE_READMODE_MESSAGE;
	V(SetNamedPipeHandleState(c, &mode, NULL, NULL));
	OVERLAPPED os = {0};
	os.hEvent = CreateEventA(NULL, TRUE, FALSE, NULL);
	WriteFile(s, "A", 1, NULL, &os); GetOverlappedResult(s, &os, &w, TRUE);
	WriteFile(s, "BCDEF", 5, NULL, &os); GetOverlappedResult(s, &os, &w, TRUE);
	V(PeekNamedPipe(c, NULL, 0, NULL, &avail, &left));
	printf("  dispo %lu reste %lu\n", avail, left);
	V(ReadFile(c, b, sizeof b, &n, NULL)); V(n);
	E(ReadFile(c, b, 2, &n, NULL)); V(n);
	V(ReadFile(c, b, sizeof b, &n, NULL)); V(n);
	V(DisconnectNamedPipe(s));
	E(ReadFile(c, b, sizeof b, &n, NULL));
	E(WriteFile(c, "x", 1, &n, NULL));
	CloseHandle(c);
	ResetEvent(o.hEvent);
	E(ConnectNamedPipe(s, &o));
	V(CancelIo(s));
	E(GetOverlappedResult(s, &o, &n, TRUE));
	CloseHandle(s);
}
static int pipe_child(void) { // autre programme : interroge le serveur du pere
	char b[64];
	DWORD n = 0;
	BOOL ok = CallNamedPipeA(PIPE "2", "question", 8, b, sizeof b, &n, 3000);
	Sleep(300); // laisse le pere finir d'ecrire sa ligne
	V(ok);
	printf("  reponse %lu [%.*s]\n", n, (int)n, b);
	return 0;
}
static void pipe_process(const char *self) {
	printf("--- tube entre deux programmes\n");
	HANDLE cp = CreateIoCompletionPort(INVALID_HANDLE_VALUE, NULL, 0, 0);
	HANDLE s = CreateNamedPipeA(PIPE "2", PIPE_ACCESS_DUPLEX | FILE_FLAG_OVERLAPPED, PIPE_TYPE_MESSAGE | PIPE_READMODE_MESSAGE, 4, 4096, 4096, 0, NULL);
	V(CreateIoCompletionPort(s, cp, 7, 0) == cp);
	OVERLAPPED o = {0}, *po;
	E(ConnectNamedPipe(s, &o));
	char cmd[1024];
	snprintf(cmd, sizeof cmd, "\"%s\" fils", self);
	STARTUPINFOA si = {sizeof si};
	PROCESS_INFORMATION pi;
	fflush(stdout);
	V(CreateProcessA(NULL, cmd, NULL, NULL, TRUE, 0, NULL, NULL, &si, &pi));
	DWORD n;
	ULONG_PTR key;
	V(GetQueuedCompletionStatus(cp, &n, &key, &po, 5000));
	V(key);
	char b[64];
	memset(&o, 0, sizeof o);
	ReadFile(s, b, sizeof b, NULL, &o);
	V(GetQueuedCompletionStatus(cp, &n, &key, &po, 5000));
	printf("  question %lu [%.*s]\n", n, (int)n, b);
	memset(&o, 0, sizeof o);
	WriteFile(s, "quarante-deux", 13, NULL, &o);
	V(GetQueuedCompletionStatus(cp, &n, &key, &po, 5000));
	WaitForSingleObject(pi.hProcess, 5000);
	CloseHandle(s); CloseHandle(cp);
}
int main(int argc, char **argv) {
	setvbuf(stdout, NULL, _IONBF, 0);
	WSADATA d;
	WSAStartup(MAKEWORD(2, 2), &d);
	if (argc > 1) return pipe_child();
	sockets_simple();
	events();
	messages();
	overlapped();
	pipes();
	pipe_process(argv[0]);
	printf("fin\n");
	return 0;
}
