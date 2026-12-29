// WinHTTP et WinINet contre essais/tls/serveur.py (127.0.0.1). La sortie doit etre celle de Windows.
// « web ac » ajoute les cas ou l'autorite d'essai est connue (PASSERELLE_CA) : sans rien ignorer.
#include <windows.h>
#include <stdio.h>
#include <string.h>

// --- WinHTTP ---------------------------------------------------------------------------
#include <winhttp.h>
static HINTERNET sess;
static void h_get(const char *label, const wchar_t *host, int port, const wchar_t *verb, const wchar_t *path, BOOL secure, DWORD ignore, const char *body) {
	HINTERNET c = WinHttpConnect(sess, host, port, 0);
	HINTERNET r = WinHttpOpenRequest(c, verb, path, NULL, NULL, NULL, secure ? WINHTTP_FLAG_SECURE : 0);
	if (ignore) WinHttpSetOption(r, WINHTTP_OPTION_SECURITY_FLAGS, &ignore, sizeof ignore);
	printf("%-28s ", label);
	DWORD n = body ? strlen(body) : 0;
	if (!WinHttpSendRequest(r, body ? L"Content-Type: text/essai\r\n" : NULL, -1, (void *)body, n, n, 0) || !WinHttpReceiveResponse(r, NULL)) {
		printf("echec %lu\n", GetLastError());
	} else {
		DWORD status = 0, size = sizeof status, total = 0, got;
		WinHttpQueryHeaders(r, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, NULL, &status, &size, NULL);
		static char data[400000];
		unsigned sum = 0;
		BOOL ok = TRUE;
		while ((ok = WinHttpReadData(r, data + total, sizeof data - 1 - total, &got)) && got) total += got;
		for (DWORD i = 0; i < total; i++) sum = sum * 31 + (unsigned char)data[i];
		data[total] = 0;
		if (!ok) printf("%lu lecture : echec %lu\n", status, GetLastError());
		else if (total < 60) printf("%lu %lu [%s]\n", status, total, data);
		else printf("%lu %lu somme %08x\n", status, total, sum);
	}
	WinHttpCloseHandle(r);
	WinHttpCloseHandle(c);
}
static HANDLE done;
static DWORD last_status, last_len, fail_flags, fail_error;
static void CALLBACK callback(HINTERNET h, DWORD_PTR ctx, DWORD status, void *info, DWORD len) {
	if (status == WINHTTP_CALLBACK_STATUS_SECURE_FAILURE) { fail_flags = *(DWORD *)info; return; }
	if (status == WINHTTP_CALLBACK_STATUS_REQUEST_ERROR) fail_error = ((WINHTTP_ASYNC_RESULT *)info)->dwError;
	last_status = status;
	last_len = status == WINHTTP_CALLBACK_STATUS_DATA_AVAILABLE ? *(DWORD *)info : len;
	SetEvent(done);
}
static void await(const char *what) {
	if (WaitForSingleObject(done, 10000)) printf("  %s : rien\n", what);
	else printf("  %s : annonce %08lx %lu\n", what, last_status, last_status == WINHTTP_CALLBACK_STATUS_REQUEST_ERROR ? fail_error : last_len);
}
static void async_run(int port, const wchar_t *path, DWORD ignore) {
	HINTERNET s = WinHttpOpen(L"essai", 1, NULL, NULL, WINHTTP_FLAG_ASYNC);
	WinHttpSetStatusCallback(s, callback, WINHTTP_CALLBACK_FLAG_ALL_COMPLETIONS | WINHTTP_CALLBACK_FLAG_SECURE_FAILURE, 0);
	HINTERNET c = WinHttpConnect(s, L"127.0.0.1", port, 0);
	HINTERNET r = WinHttpOpenRequest(c, L"GET", path, NULL, NULL, NULL, WINHTTP_FLAG_SECURE);
	if (ignore) WinHttpSetOption(r, WINHTTP_OPTION_SECURITY_FLAGS, &ignore, sizeof ignore);
	fail_flags = 0;
	printf("asynchrone %d envoi %d\n", port, WinHttpSendRequest(r, NULL, 0, NULL, 0, 0, 7));
	await("envoi");
	if (last_status == WINHTTP_CALLBACK_STATUS_SENDREQUEST_COMPLETE) {
		WinHttpReceiveResponse(r, NULL);
		await("reponse");
		WinHttpQueryDataAvailable(r, NULL);
		await("disponible");
		char data[64] = "";
		WinHttpReadData(r, data, sizeof data - 1, NULL);
		await("lecture");
		printf("  [%s]\n", data);
	} else printf("  drapeaux %lx\n", fail_flags);
	WinHttpCloseHandle(r); WinHttpCloseHandle(c); WinHttpCloseHandle(s);
}

static void winhttp(BOOL ac) {
	done = CreateEventA(NULL, FALSE, FALSE, NULL);
	sess = WinHttpOpen(L"essai/1.0", WINHTTP_ACCESS_TYPE_NO_PROXY, NULL, NULL, 0);
	printf("=== WinHTTP\n");
	const wchar_t *ip = L"127.0.0.1";
	DWORD ca = SECURITY_FLAG_IGNORE_UNKNOWN_CA;
	if (ac) {
		h_get("ac bon", ip, 47431, L"GET", L"/ok", TRUE, 0, NULL);
		h_get("ac bon par nom", L"localhost", 47431, L"GET", L"/ok", TRUE, 0, NULL);
		h_get("ac mauvais nom", ip, 47432, L"GET", L"/ok", TRUE, 0, NULL);
		h_get("ac expire", ip, 47433, L"GET", L"/ok", TRUE, 0, NULL);
		h_get("ac autosigne", ip, 47434, L"GET", L"/ok", TRUE, 0, NULL);
	}
	h_get("http", ip, 47430, L"GET", L"/ok", FALSE, 0, NULL);
	h_get("autorite inconnue", ip, 47431, L"GET", L"/ok", TRUE, ac ? 0x1000 : 0, NULL);
	h_get("autosigne", ip, 47434, L"GET", L"/ok", TRUE, 0, NULL);
	h_get("ignore ac, bon", ip, 47431, L"GET", L"/ok", TRUE, ca, NULL);
	h_get("ignore ac, mauvais nom", ip, 47432, L"GET", L"/ok", TRUE, ca, NULL);
	h_get("ignore ac, expire", ip, 47433, L"GET", L"/ok", TRUE, ca, NULL);
	h_get("ignore ac+nom, nom", ip, 47432, L"GET", L"/ok", TRUE, ca | SECURITY_FLAG_IGNORE_CERT_CN_INVALID, NULL);
	h_get("ignore ac+date, expire", ip, 47433, L"GET", L"/ok", TRUE, ca | SECURITY_FLAG_IGNORE_CERT_DATE_INVALID, NULL);
	h_get("morceaux", ip, 47431, L"GET", L"/morceaux", TRUE, ca, NULL);
	h_get("redirection", ip, 47431, L"GET", L"/redirige", TRUE, ca, NULL);
	h_get("https vers http", ip, 47431, L"GET", L"/bas", TRUE, ca, NULL);
	h_get("envoi", ip, 47431, L"POST", L"/poste", TRUE, ca, "a=1&b=2");
	h_get("tete", ip, 47430, L"HEAD", L"/ok", FALSE, 0, NULL);
	h_get("gros", ip, 47431, L"GET", L"/gros", TRUE, ca, NULL);
	h_get("coupe", ip, 47430, L"GET", L"/coupe", FALSE, 0, NULL);
	h_get("absent", ip, 47430, L"GET", L"/rien", FALSE, 0, NULL);
	h_get("pose cookies", ip, 47430, L"GET", L"/pose", FALSE, 0, NULL);
	h_get("voit cookies", ip, 47430, L"GET", L"/voit", FALSE, 0, NULL);
	h_get("port ferme", ip, 1, L"GET", L"/", FALSE, 0, NULL);
	h_get("nom inconnu", L"nom.invalid", 80, L"GET", L"/", FALSE, 0, NULL);

	HINTERNET c = WinHttpConnect(sess, ip, 47430, 0), r = WinHttpOpenRequest(c, NULL, L"/ok", NULL, NULL, NULL, 0);
	wchar_t w[512];
	DWORD size = sizeof w, index = 0, number;
	BOOL ok = WinHttpQueryHeaders(r, WINHTTP_QUERY_STATUS_CODE, NULL, w, &size, NULL);
	printf("avant envoi %d %lu\n", ok, GetLastError());
	WinHttpSendRequest(r, NULL, 0, NULL, 0, 0, 0);
	WinHttpReceiveResponse(r, NULL);
	size = sizeof w; WinHttpQueryHeaders(r, WINHTTP_QUERY_CONTENT_TYPE, NULL, w, &size, NULL); printf("type [%ls] %lu\n", w, size);
	size = sizeof w; WinHttpQueryHeaders(r, WINHTTP_QUERY_CUSTOM, L"x-essai", w, &size, &index); printf("x-essai [%ls] %lu index %lu\n", w, size, index);
	size = sizeof number; WinHttpQueryHeaders(r, WINHTTP_QUERY_CONTENT_LENGTH | WINHTTP_QUERY_FLAG_NUMBER, NULL, &number, &size, NULL); printf("longueur %lu\n", number);
	size = sizeof w; WinHttpQueryHeaders(r, WINHTTP_QUERY_STATUS_TEXT, NULL, w, &size, NULL); printf("texte [%ls]\n", w);
	size = 0; ok = WinHttpQueryHeaders(r, WINHTTP_QUERY_RAW_HEADERS_CRLF, NULL, NULL, &size, NULL); printf("taille %d %lu %lu\n", ok, GetLastError(), size);
	size = sizeof w; WinHttpQueryHeaders(r, WINHTTP_QUERY_RAW_HEADERS_CRLF, NULL, w, &size, NULL); // l'ordre des lignes differe : presence seulement
	printf("entetes %d %d %d\n", wcsncmp(w, L"HTTP/1.1 200 OK\r\n", 17) == 0, wcsstr(w, L"\r\nX-Essai: oui\r\n") != NULL, wcsstr(w, L"\r\n\r\n") != NULL);
	size = sizeof w; ok = WinHttpQueryHeaders(r, WINHTTP_QUERY_ETAG, NULL, w, &size, NULL); printf("etag %d %lu\n", ok, GetLastError());
	WinHttpCloseHandle(r); WinHttpCloseHandle(c);

	c = WinHttpConnect(sess, ip, 47430, 0); r = WinHttpOpenRequest(c, L"GET", L"/secret", NULL, NULL, NULL, 0);
	WinHttpSendRequest(r, NULL, 0, NULL, 0, 0, 0); WinHttpReceiveResponse(r, NULL);
	size = sizeof number; WinHttpQueryHeaders(r, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, NULL, &number, &size, NULL); printf("secret %lu\n", number);
	DWORD sup = 0, first = 0, target = 0, got;
	ok = WinHttpQueryAuthSchemes(r, &sup, &first, &target); printf("schemas %d %lx %lx %lx\n", ok, sup, first, target);
	char drop[64]; while (WinHttpReadData(r, drop, sizeof drop, &got) && got) {}
	WinHttpSetCredentials(r, WINHTTP_AUTH_TARGET_SERVER, WINHTTP_AUTH_SCHEME_BASIC, L"moi", L"mot", NULL);
	WinHttpSendRequest(r, NULL, 0, NULL, 0, 0, 0); WinHttpReceiveResponse(r, NULL);
	size = sizeof number; WinHttpQueryHeaders(r, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, NULL, &number, &size, NULL); printf("secret avec mot de passe %lu\n", number);
	WinHttpCloseHandle(r); WinHttpCloseHandle(c);

	URL_COMPONENTS u = {sizeof u};
	wchar_t host[64], path[64];
	u.lpszHostName = host; u.dwHostNameLength = 64; u.lpszUrlPath = path; u.dwUrlPathLength = 64; u.dwSchemeLength = -1; u.dwExtraInfoLength = -1;
	ok = WinHttpCrackUrl(L"https://a:b@exemple.test:8443/x/y.z?q=1#f", 0, 0, &u);
	printf("adresse %d [%.*ls] [%ls] %u [%ls] [%.*ls] %d\n", ok, (int)u.dwSchemeLength, u.lpszScheme, host, u.nPort, path, (int)u.dwExtraInfoLength, u.lpszExtraInfo, u.nScheme);
	URL_COMPONENTS v = {sizeof v};
	v.dwHostNameLength = -1;
	ok = WinHttpCrackUrl(L"ftp://x/", 0, 0, &v); printf("ftp %d %lu\n", ok, GetLastError());
	async_run(47431, L"/ok", ca);
	async_run(47434, L"/ok", 0);
	WinHttpCloseHandle(sess);
}
int main(int argc, char **argv) {
	setvbuf(stdout, NULL, _IONBF, 0);
	winhttp(argc > 1);
	// les serveurs au certificat faux ne doivent avoir recu que les requetes ou le programme passait outre
	sess = WinHttpOpen(NULL, 1, NULL, NULL, 0);
	h_get("requetes recues", L"127.0.0.1", 47430, L"GET", L"/compte", FALSE, 0, NULL);
	return 0;
}
