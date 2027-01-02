// Sondage AFD au port d'achevement, comme tokio/mio et libuv, sur 127.0.0.1. La sortie est celle du vrai Windows.
#include <winsock2.h>
#include <windows.h>
#include <winternl.h>
#include <stdio.h>

typedef struct { LARGE_INTEGER timeout; ULONG n, exclusive; struct { HANDLE handle; ULONG events; NTSTATUS status; } h[1]; } Poll;
typedef struct { IO_STATUS_BLOCK io; Poll p; } Req;
typedef NTSTATUS (NTAPI *Create)(HANDLE *, ULONG, OBJECT_ATTRIBUTES *, IO_STATUS_BLOCK *, LARGE_INTEGER *, ULONG, ULONG, ULONG, ULONG, void *, ULONG);
typedef NTSTATUS (NTAPI *Ioctl)(HANDLE, HANDLE, void *, void *, IO_STATUS_BLOCK *, ULONG, void *, ULONG, void *, ULONG);
typedef NTSTATUS (NTAPI *Cancel)(HANDLE, IO_STATUS_BLOCK *, IO_STATUS_BLOCK *);
static Ioctl ioctl_;
static Cancel cancel;
static HANDLE afd, port;

#define V(x) printf("%-40s %lx\n", #x, (unsigned long)(x))

static void arm(Req *r, SOCKET s, ULONG events) {
	memset(r, 0, sizeof *r);
	r->p.timeout.QuadPart = 0x7fffffffffffffffll;
	r->p.n = 1;
	r->p.h[0].handle = (HANDLE)s;
	r->p.h[0].events = events;
	NTSTATUS st = ioctl_(afd, NULL, NULL, r, &r->io, 0x12024, &r->p, sizeof r->p, &r->p, sizeof r->p);
	if (st && st != 0x103) printf("sondage refuse %lx\n", (unsigned long)st);
}
// Attend une annonce ; rend les evenements, ~0 si rien, ou le statut s'il n'est pas nul.
static ULONG next(Req *want, DWORD ms) {
	DWORD n = 0;
	ULONG_PTR key = 0;
	OVERLAPPED *ov = NULL;
	BOOL ok = GetQueuedCompletionStatus(port, &n, &key, &ov, ms);
	if (!ov) return ~0u;
	(void)ok;
	if ((Req *)ov != want || key != 42) { printf("annonce d'une autre demande\n"); return ~0u; }
	return want->io.Status ? (ULONG)want->io.Status : want->p.n ? want->p.h[0].events : 0;
}
static SOCKET tcp(void) {
	SOCKET s = socket(AF_INET, SOCK_STREAM, 0);
	u_long on = 1;
	ioctlsocket(s, FIONBIO, &on);
	return s;
}
int main(void) {
	setvbuf(stdout, NULL, _IONBF, 0);
	WSADATA w;
	WSAStartup(0x202, &w);
	HMODULE nt = GetModuleHandleA("ntdll.dll");
	Create create = (Create)GetProcAddress(nt, "NtCreateFile");
	ioctl_ = (Ioctl)GetProcAddress(nt, "NtDeviceIoControlFile");
	cancel = (Cancel)GetProcAddress(nt, "NtCancelIoFileEx");
	UNICODE_STRING name = {30, 30, L"\\Device\\Afd\\Mio"};
	OBJECT_ATTRIBUTES a;
	InitializeObjectAttributes(&a, &name, 0, NULL, NULL);
	IO_STATUS_BLOCK io;
	V(create(&afd, SYNCHRONIZE, &a, &io, NULL, 0, 3, 1, 0, NULL, 0));
	port = CreateIoCompletionPort(INVALID_HANDLE_VALUE, NULL, 0, 0);
	V(CreateIoCompletionPort(afd, port, 42, 0) == port);
	V(SetFileCompletionNotificationModes(afd, FILE_SKIP_SET_EVENT_ON_HANDLE));

	SOCKET ls = tcp(), base = 0;
	DWORD got = 0;
	V(WSAIoctl(ls, 0x48000022, NULL, 0, &base, sizeof base, &got, NULL, NULL));
	V(base == ls && got == sizeof base);
	struct sockaddr_in ad = {0};
	ad.sin_family = AF_INET;
	ad.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
	int len = sizeof ad;
	V(bind(ls, (void *)&ad, len));
	V(listen(ls, 4));
	getsockname(ls, (void *)&ad, &len);

	static Req r, r2;
	arm(&r, ls, 0x80);
	V(next(&r, 50));
	SOCKET c = tcp();
	V(connect(c, (void *)&ad, len) == -1 && WSAGetLastError() == WSAEWOULDBLOCK);
	V(next(&r, 5000));
	SOCKET s = accept(ls, NULL, NULL);
	V(s != INVALID_SOCKET);
	arm(&r, c, 0x4 | 0x100);
	V(next(&r, 5000));
	arm(&r, s, 0x1 | 0x8 | 0x10);
	V(next(&r, 50));
	V(send(c, "ping", 4, 0));
	V(next(&r, 5000));
	char buf[16];
	V(recv(s, buf, sizeof buf, 0));
	arm(&r, s, 0x1 | 0x8);
	V(cancel(afd, &r.io, &io));
	V(next(&r, 5000));

	// lecture vide (libuv) : ne finit qu'a l'arrivee de donnees
	HANDLE p2 = CreateIoCompletionPort((HANDLE)s, NULL, 7, 0);
	OVERLAPPED ov = {0};
	WSABUF zero = {0, buf};
	DWORD flags = 0, n = 0;
	ULONG_PTR key;
	OVERLAPPED *o;
	V(WSARecv(s, &zero, 1, NULL, &flags, &ov, NULL) == -1 && WSAGetLastError() == WSA_IO_PENDING);
	V(GetQueuedCompletionStatus(p2, &n, &key, &o, 50));
	send(c, "x", 1, 0);
	V(GetQueuedCompletionStatus(p2, &n, &key, &o, 5000));
	V(n);
	V(recv(s, buf, sizeof buf, 0));

	arm(&r, s, 0x1 | 0x8);
	closesocket(c);
	V((next(&r, 5000) & 0x8) != 0);
	arm(&r2, ls, 0x80);
	closesocket(ls);
	V(next(&r2, 5000));
	closesocket(s);

	// connexion refusee
	SOCKET d = tcp();
	connect(d, (void *)&ad, len);
	arm(&r, d, 0x4 | 0x100);
	V(next(&r, 10000));
	int e = 0, el = sizeof e;
	getsockopt(d, SOL_SOCKET, SO_ERROR, (char *)&e, &el);
	printf("%-40s %d\n", "SO_ERROR", e);
	closesocket(d);
	CloseHandle(afd);
	CloseHandle(port);
	return 0;
}
