// crypt32 : recherche dans un magasin, proprietes, noms, base64 ; wintrust sur un programme non signe.
// La sortie doit etre celle du vrai Windows. Le certificat (cert_essai.h) n'est dans aucun magasin du systeme.
#include <windows.h>
#include <wincrypt.h>
#include <wintrust.h>
#include <softpub.h>
#include <stdio.h>
#include <string.h>
#include "cert_essai.h"

static void hex(const char *quoi, const BYTE *p, DWORD n) {
	printf("%s %lu :", quoi, n);
	for (DWORD i = 0; i < n; i++) printf("%02x", p[i]);
	printf("\n");
}
static void nom(PCCERT_CONTEXT c, DWORD type, DWORD flags, void *para) {
	WCHAR w[200] = L"?";
	char a[200] = "?";
	DWORD n = CertGetNameStringW(c, type, flags, para, w, 200), m = CertGetNameStringA(c, type, flags, para, a, 200);
	printf("nom %lu/%lu : %lu %lu [%ls] [%s] %lu\n", type, flags, n, m, w, a, CertGetNameStringW(c, type, flags, para, 0, 0));
}
int main(void) {
	setvbuf(stdout, NULL, _IONBF, 0);
	HCERTSTORE s = CertOpenStore(CERT_STORE_PROV_MEMORY, 0, 0, 0, 0);
	printf("ajout %d\n", CertAddEncodedCertificateToStore(s, X509_ASN_ENCODING, cert, sizeof cert, CERT_STORE_ADD_ALWAYS, 0));
	PCCERT_CONTEXT c = CertFindCertificateInStore(s, X509_ASN_ENCODING, 0, CERT_FIND_ANY, 0, 0);
	printf("ANY %d\n", c != 0);
	BYTE h[64];
	DWORD n;
	DWORD props[] = { CERT_SHA1_HASH_PROP_ID, CERT_MD5_HASH_PROP_ID, CERT_KEY_IDENTIFIER_PROP_ID };
	for (int i = 0; i < 3; i++) {
		n = sizeof h;
		if (CertGetCertificateContextProperty(c, props[i], h, &n)) hex("propriete", h, n);
		else printf("propriete %lu absente\n", props[i]);
	}
	n = 0;
	BOOL r = CertGetCertificateContextProperty(c, CERT_SHA1_HASH_PROP_ID, 0, &n);
	printf("taille %d %lu\n", r, n);
	n = 3;
	r = CertGetCertificateContextProperty(c, CERT_SHA1_HASH_PROP_ID, h, &n);
	DWORD e = GetLastError();
	printf("trop court %d %lu %lu\n", r, e, n);
	n = sizeof h;
	r = CertGetCertificateContextProperty(c, CERT_FRIENDLY_NAME_PROP_ID, h, &n);
	printf("nom convivial %d %08lx\n", r, GetLastError());
	nom(c, CERT_NAME_SIMPLE_DISPLAY_TYPE, 0, 0);
	nom(c, CERT_NAME_SIMPLE_DISPLAY_TYPE, CERT_NAME_ISSUER_FLAG, 0);
	nom(c, CERT_NAME_EMAIL_TYPE, 0, 0);
	nom(c, CERT_NAME_DNS_TYPE, 0, 0);
	nom(c, CERT_NAME_ATTR_TYPE, 0, szOID_ORGANIZATION_NAME);
	nom(c, CERT_NAME_ATTR_TYPE, 0, szOID_LOCALITY_NAME);
	n = 20;
	CertGetCertificateContextProperty(c, CERT_SHA1_HASH_PROP_ID, h, &n);
	CRYPT_HASH_BLOB b = { n, h };
	struct { DWORD type; const void *para; const char *quoi; } cherche[] = {
		{ CERT_FIND_SHA1_HASH, &b, "empreinte" }, { CERT_FIND_SUBJECT_STR_W, L"ESSAI.exe", "sujet" }, { CERT_FIND_SUBJECT_STR_A, "unite", "sujet A" },
		{ CERT_FIND_ISSUER_STR_W, L"Essai Org", "emetteur" }, { CERT_FIND_SUBJECT_STR_W, L"inconnu", "inconnu" },
		{ CERT_FIND_SUBJECT_NAME, &c->pCertInfo->Subject, "nom entier" }, { CERT_FIND_SUBJECT_CERT, c->pCertInfo, "numero" }, { CERT_FIND_EXISTING, c, "existant" },
	};
	for (int i = 0; i < 8; i++) {
		PCCERT_CONTEXT t = CertFindCertificateInStore(s, X509_ASN_ENCODING, 0, cherche[i].type, cherche[i].para, 0);
		DWORD err = t ? 0 : GetLastError();
		printf("cherche %s : %d %08lx", cherche[i].quoi, t != 0, err);
		if (t) { t = CertFindCertificateInStore(s, X509_ASN_ENCODING, 0, cherche[i].type, cherche[i].para, t); printf(", suivant %d", t != 0); }
		printf("\n");
	}
	const BYTE data[] = "Les binaires voyagent en base64 : une ligne de plus de soixante-quatre caracteres.";
	DWORD formes[] = { CRYPT_STRING_BASE64HEADER, CRYPT_STRING_BASE64, CRYPT_STRING_BASE64 | CRYPT_STRING_NOCRLF, CRYPT_STRING_HEXRAW | CRYPT_STRING_NOCRLF };
	for (int i = 0; i < 4; i++) {
		char t[400];
		DWORD need = 0, len = sizeof t, back = 0, skip = 9, used = 9;
		BOOL r1 = CryptBinaryToStringA(data, sizeof data - 1, formes[i], 0, &need);
		BOOL r2 = CryptBinaryToStringA(data, sizeof data - 1, formes[i], t, &len);
		printf("forme %lx : %d %lu %d %lu [%s]\n", formes[i], r1, need, r2, len, t);
		BYTE o[200];
		DWORD no = sizeof o;
		BOOL r3 = CryptStringToBinaryA(t, 0, formes[i] & 0xfffffff, o, &no, &skip, &used);
		printf("  retour %d %lu egal %d saut %lu forme %lu\n", r3, no, no == sizeof data - 1 && !memcmp(o, data, no), skip, used);
		CryptStringToBinaryA(t, 0, CRYPT_STRING_ANY, 0, &back, 0, &used);
		printf("  ANY %lu forme %lu\n", back, used);
	}
	n = sizeof h;
	r = CryptStringToBinaryW(L"pas de base64 !", 0, CRYPT_STRING_BASE64, h, &n, 0, 0);
	printf("invalide %d %lu\n", r, GetLastError());
	CertFreeCertificateContext(c);
	CertCloseStore(s, 0);
	char moi[MAX_PATH];
	WCHAR wmoi[MAX_PATH];
	GetModuleFileNameA(0, moi, MAX_PATH);
	GetModuleFileNameW(0, wmoi, MAX_PATH);
	WINTRUST_FILE_INFO f = { sizeof f, wmoi };
	WINTRUST_DATA d = { sizeof d };
	GUID action = WINTRUST_ACTION_GENERIC_VERIFY_V2;
	d.dwUIChoice = WTD_UI_NONE; d.dwUnionChoice = WTD_CHOICE_FILE; d.pFile = &f; d.dwStateAction = WTD_STATEACTION_VERIFY;
	LONG v = WinVerifyTrust((HWND)INVALID_HANDLE_VALUE, &action, &d);
	printf("WinVerifyTrust non signe %08lx\n", v);
	d.dwStateAction = WTD_STATEACTION_CLOSE;
	printf("fermeture %08lx\n", WinVerifyTrust((HWND)INVALID_HANDLE_VALUE, &action, &d));
	return 0;
}
