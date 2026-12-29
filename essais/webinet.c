// WinINet contre essais/tls/serveur.py. La sortie doit etre celle de Windows.
#include <windows.h>
#include <wininet.h>
#include <stdio.h>
#include <string.h>

static HINTERNET sess;
static void body(HINTERNET r) {
	static char data[400000];
	DWORD got, total = 0, status = 0, size = sizeof status;
	unsigned sum = 0;
	BOOL ok;
	HttpQueryInfoA(r, HTTP_QUERY_STATUS_CODE | HTTP_QUERY_FLAG_NUMBER, &status, &size, NULL);
	while ((ok = InternetReadFile(r, data + total, sizeof data - 1 - total, &got)) && got) total += got;
	for (DWORD i = 0; i < total; i++) sum = sum * 31 + (unsigned char)data[i];
	data[total] = 0;
	if (!ok) printf("%lu lecture : echec %lu\n", status, GetLastError());
	else if (total < 60) printf("%lu %lu [%s]\n", status, total, data);
	else printf("%lu %lu somme %08x\n", status, total, sum);
}
static void get(const char *label, int port, const char *path, DWORD flags, DWORD ignore) {
	HINTERNET c = InternetConnectA(sess, "127.0.0.1", port, NULL, NULL, INTERNET_SERVICE_HTTP, 0, 0);
	HINTERNET r = HttpOpenRequestA(c, "GET", path, NULL, NULL, NULL, flags | INTERNET_FLAG_RELOAD | INTERNET_FLAG_NO_CACHE_WRITE, 0);
	if (ignore) InternetSetOptionA(r, INTERNET_OPTION_SECURITY_FLAGS, &ignore, sizeof ignore);
	printf("%-28s ", label);
	if (!HttpSendRequestA(r, NULL, 0, NULL, 0)) printf("echec %lu\n", GetLastError());
	else body(r);
	InternetCloseHandle(r);
	InternetCloseHandle(c);
}
int main(int argc, char **argv) {
	setvbuf(stdout, NULL, _IONBF, 0);
	BOOL ac = argc > 1;
	printf("=== WinINet\n");
	sess = InternetOpenA("essai/1.0", INTERNET_OPEN_TYPE_DIRECT, NULL, NULL, 0);
	DWORD S = INTERNET_FLAG_SECURE, ca = 0x100 | 0x80; // les certificats d'essai n'ont pas de liste de revocation
	if (ac) {
		get("ac bon", 47431, "/ok", S, 0);
		get("ac mauvais nom", 47432, "/ok", S, 0);
		get("ac expire", 47433, "/ok", S, 0);
		get("ac autosigne", 47434, "/ok", S, 0);
	}
	get("http", 47430, "/ok", 0, 0);
	if (!ac) get("autorite inconnue", 47431, "/ok", S, 0);
	get("ignore ac, bon", 47431, "/ok", S, ca);
	get("ignore ac, mauvais nom", 47432, "/ok", S, ca);
	get("ignore ac, expire", 47433, "/ok", S, ca);
	get("drapeau nom", 47432, "/ok", S | INTERNET_FLAG_IGNORE_CERT_CN_INVALID, ca);
	get("drapeau date", 47433, "/ok", S | INTERNET_FLAG_IGNORE_CERT_DATE_INVALID, ca);
	get("redirection", 47431, "/redirige", S, ca);
	get("gros", 47430, "/gros", 0, 0);
	printf("%-28s ", "adresse entiere");
	HINTERNET r = InternetOpenUrlA(sess, "http://127.0.0.1:47430/morceaux", NULL, 0, INTERNET_FLAG_RELOAD, 0);
	if (r) body(r); else printf("echec %lu\n", GetLastError());
	InternetCloseHandle(r);
	r = InternetOpenUrlA(sess, "https://127.0.0.1:47434/ok", NULL, 0, INTERNET_FLAG_RELOAD, 0);
	printf("adresse autosignee %d %lu\n", r != NULL, r ? 0 : GetLastError());
	r = InternetOpenUrlW(sess, L"http://127.0.0.1:47430/ok", L"X-A: 1\r\n", -1, INTERNET_FLAG_RELOAD, 0);
	char text[256];
	DWORD size = sizeof text, avail = 0;
	BOOL ok = HttpQueryInfoA(r, HTTP_QUERY_CONTENT_TYPE, text, &size, NULL);
	printf("type %d [%s] %lu\n", ok, text, size);
	ok = InternetQueryDataAvailable(r, &avail, 0, 0);
	printf("disponible %d %lu\n", ok, avail);
	InternetCloseHandle(r);
	// envoi en deux temps
	HINTERNET c = InternetConnectA(sess, "127.0.0.1", 47430, NULL, NULL, INTERNET_SERVICE_HTTP, 0, 0);
	r = HttpOpenRequestA(c, "PUT", "/poste", NULL, NULL, NULL, INTERNET_FLAG_RELOAD, 0);
	INTERNET_BUFFERSA b = {sizeof b};
	b.dwBufferTotal = 6;
	DWORD w;
	ok = HttpSendRequestExA(r, &b, NULL, 0, 0);
	printf("envoi %d\n", ok);
	InternetWriteFile(r, "abc", 3, &w);
	InternetWriteFile(r, "def", 3, &w);
	ok = HttpEndRequestA(r, NULL, 0, 0);
	printf("%-28s ", "fin");
	body(r);
	InternetCloseHandle(r);
	InternetCloseHandle(c);
	URL_COMPONENTSA u = {sizeof u};
	u.dwSchemeLength = u.dwHostNameLength = u.dwUrlPathLength = u.dwExtraInfoLength = u.dwUserNameLength = u.dwPasswordLength = 1;
	ok = InternetCrackUrlA("https://a:b@exemple.test/x?q=1", 0, 0, &u);
	printf("adresse %d [%.*s] [%.*s] %u [%.*s] [%.*s] %d [%.*s]\n", ok, (int)u.dwSchemeLength, u.lpszScheme, (int)u.dwHostNameLength, u.lpszHostName, u.nPort,
		(int)u.dwUrlPathLength, u.lpszUrlPath, (int)u.dwExtraInfoLength, u.lpszExtraInfo, u.nScheme, (int)u.dwUserNameLength, u.lpszUserName);
	InternetCloseHandle(sess);
	return 0;
}
