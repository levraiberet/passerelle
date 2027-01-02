// WinINet asynchrone contre un petit serveur HTTP du programme lui-meme (127.0.0.1). La sortie doit etre celle de Windows.
#include <winsock2.h>
#include <windows.h>
#include <wininet.h>
#include <stdio.h>
#include <string.h>
#ifdef _MSC_VER
#pragma comment(lib, "ws2_32")
#pragma comment(lib, "wininet")
#endif

static DWORD WINAPI serve(void *arg) {
	SOCKET s = (SOCKET)arg, c;
	while ((c = accept(s, NULL, NULL)) != INVALID_SOCKET) {
		char q[2000];
		int n = recv(c, q, sizeof q - 1, 0);
		q[n > 0 ? n : 0] = 0;
		const char *a = "HTTP/1.1 200 OK\r\nContent-Length: 7\r\nConnection: close\r\n\r\n";
		send(c, a, strlen(a), 0);
		if (strstr(q, "/lent")) Sleep(300); // le corps arrive apres les en-tetes
		send(c, "bonjour", 7, 0);
		closesocket(c);
	}
	return 0;
}
static HANDLE done;
static DWORD patience = 15000;
static DWORD_PTR result; static DWORD error;
static HINTERNET made[8]; static int nmade;
static void CALLBACK cb(HINTERNET h, DWORD_PTR ctx, DWORD status, LPVOID info, DWORD n) {
	if (status == INTERNET_STATUS_HANDLE_CREATED) {
		made[nmade++] = (HINTERNET)((INTERNET_ASYNC_RESULT *)info)->dwResult;
		printf("  [%lu descripteur cree]\n", (unsigned long)ctx);
	} else if (status == INTERNET_STATUS_HANDLE_CLOSING) printf("  [%lu descripteur ferme]\n", (unsigned long)ctx);
	else if (status == INTERNET_STATUS_REQUEST_COMPLETE) {
		result = ((INTERNET_ASYNC_RESULT *)info)->dwResult; error = ((INTERNET_ASYNC_RESULT *)info)->dwError;
		SetEvent(done);
	}
}
// attend la fin si l'appel est reste en cours ; rend l'erreur finale
static DWORD end(BOOL ok) {
	if (ok) return 0;
	DWORD e = GetLastError();
	if (e != ERROR_IO_PENDING) return e;
	if (WaitForSingleObject(done, patience)) return 12002;
	return result ? 0 : error;
}
static void body(HINTERNET r) {
	char data[200];
	DWORD status = 0, size = sizeof status, total = 0, got = 0, have = 0, e;
	HttpQueryInfoA(r, HTTP_QUERY_STATUS_CODE | HTTP_QUERY_FLAG_NUMBER, &status, &size, NULL);
	e = end(InternetQueryDataAvailable(r, &have, 0, 0));
	printf("code %lu, disponibles %s (%lu)\n", status, have ? "oui" : "non", e);
	for (;;) {
		got = 0;
		e = end(InternetReadFile(r, data + total, sizeof data - 1 - total, &got));
		if (e || !got) break;
		total += got;
	}
	data[total] = 0;
	printf("lu %lu [%s] (%lu)\n", total, data, e);
}
static void request(HINTERNET s, int port, const char *path, DWORD_PTR ctx, DWORD_PTR rctx) {
	nmade = 0;
	HINTERNET c = InternetConnectA(s, "127.0.0.1", port, NULL, NULL, INTERNET_SERVICE_HTTP, 0, ctx);
	HINTERNET r = HttpOpenRequestA(c, "GET", path, NULL, NULL, NULL, INTERNET_FLAG_RELOAD | INTERNET_FLAG_NO_CACHE_WRITE, rctx);
	printf("connexion %d requete %d\n", c != NULL, r != NULL);
	BOOL ok = HttpSendRequestA(r, NULL, 0, NULL, 0);
	DWORD first = ok ? 0 : GetLastError();
	printf("envoi %d %lu\n", ok, first);
	SetLastError(first);
	DWORD e = end(ok);
	printf("fin %lu\n", e);
	if (!e) body(r);
	InternetCloseHandle(r);
	InternetCloseHandle(c);
	Sleep(300); // les annonces de fermeture peuvent arriver un peu apres
}
int main(void) {
	setvbuf(stdout, NULL, _IONBF, 0);
	WSADATA w; WSAStartup(0x202, &w);
	SOCKET s = socket(AF_INET, SOCK_STREAM, 0);
	struct sockaddr_in a = {.sin_family = AF_INET};
	a.sin_addr.s_addr = htonl(0x7f000001);
	int n = sizeof a;
	if (bind(s, (struct sockaddr *)&a, sizeof a) || listen(s, 8) || getsockname(s, (struct sockaddr *)&a, &n)) return 1;
	int port = ntohs(a.sin_port);
	CreateThread(NULL, 0, serve, (void *)s, 0, NULL);
	done = CreateEventA(NULL, FALSE, FALSE, NULL);

	HINTERNET S = InternetOpenA("essai", INTERNET_OPEN_TYPE_DIRECT, NULL, NULL, INTERNET_FLAG_ASYNC);
	printf("session %d\n", S != NULL);
	printf("rappel precedent %d\n", InternetSetStatusCallbackA(S, cb) != NULL);
	printf("=== reponse immediate\n");
	request(S, port, "/ok", 10, 11);
	printf("=== corps en retard\n");
	request(S, port, "/lent", 20, 21);
	printf("=== personne n'ecoute\n");
	request(S, 1, "/ok", 30, 31);
	printf("=== InternetOpenUrl\n");
	char url[64];
	sprintf(url, "http://127.0.0.1:%d/lent", port);
	nmade = 0;
	HINTERNET r = InternetOpenUrlA(S, url, NULL, 0, INTERNET_FLAG_RELOAD | INTERNET_FLAG_NO_CACHE_WRITE, 40);
	DWORD e = r ? 0 : GetLastError();
	printf("rendu %d %lu\n", r != NULL, e);
	if (e == ERROR_IO_PENDING && !WaitForSingleObject(done, 10000)) r = (HINTERNET)result;
	printf("fin %d\n", r != NULL);
	if (r) { body(r); InternetCloseHandle(r); Sleep(300); }
	printf("=== contexte nul : en cours, jamais annonce\n");
	patience = 1000;
	request(S, port, "/ok", 0, 0);
	InternetCloseHandle(S);
	printf("=== fin\n");
	return 0;
}
