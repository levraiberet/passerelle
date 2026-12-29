// Empreintes (CryptoAPI, CNG), SID, ACL, services : meme sortie sous Windows et sous passerelle.
#include <windows.h>
#include <wincrypt.h>
#include <bcrypt.h>
#include <sddl.h>
#include <aclapi.h>
#include <winsvc.h>
#include <stdio.h>
#define OK(x) printf("%-50s %s\n", #x, (x) ? "oui" : "non")
static void hex(const char *n, const BYTE *p, int l) { printf("%s ", n); for (int i = 0; i < l; i++) printf("%02x", p[i]); printf("\n"); }
int main(void) {
	setvbuf(stdout, NULL, _IONBF, 0);
	static BYTE data[100000];
	for (int i = 0; i < 100000; i++) data[i] = i * 7 + i / 251;
	HCRYPTPROV prov;
	OK(CryptAcquireContextW(&prov, NULL, NULL, PROV_RSA_AES, CRYPT_VERIFYCONTEXT));
	ALG_ID ids[] = {CALG_MD5, CALG_SHA1, CALG_SHA_256, CALG_SHA_384, CALG_SHA_512};
	int sizes[] = {0, 3, 55, 56, 64, 111, 112, 128, 100000};
	for (int a = 0; a < 5; a++) for (int s = 0; s < 9; s++) {
		HCRYPTHASH h;
		BYTE out[64];
		DWORD n = sizeof out;
		CryptCreateHash(prov, ids[a], 0, 0, &h);
		CryptHashData(h, data, sizes[s] / 2, 0);
		CryptHashData(h, data + sizes[s] / 2, sizes[s] - sizes[s] / 2, 0);
		CryptGetHashParam(h, HP_HASHVAL, out, &n, 0);
		printf("%x %6d", ids[a], sizes[s]);
		hex("", out, n);
		CryptDestroyHash(h);
	}
	LPCWSTR names[] = {BCRYPT_MD5_ALGORITHM, BCRYPT_SHA1_ALGORITHM, BCRYPT_SHA256_ALGORITHM, BCRYPT_SHA384_ALGORITHM, BCRYPT_SHA512_ALGORITHM};
	for (int a = 0; a < 5; a++) for (int hm = 0; hm < 2; hm++) {
		BCRYPT_ALG_HANDLE alg;
		BCRYPT_HASH_HANDLE h;
		DWORD len, got, obj;
		BYTE out[64];
		BCryptOpenAlgorithmProvider(&alg, names[a], NULL, hm ? BCRYPT_ALG_HANDLE_HMAC_FLAG : 0);
		BCryptGetProperty(alg, BCRYPT_HASH_LENGTH, (PUCHAR)&len, 4, &got, 0);
		BCryptGetProperty(alg, BCRYPT_OBJECT_LENGTH, (PUCHAR)&obj, 4, &got, 0);
		long st = BCryptCreateHash(alg, &h, NULL, 0, hm ? data : NULL, hm ? (a & 1 ? 200 : 20) : 0, 0);
		BCryptHashData(h, data, 1000, 0);
		BCryptFinishHash(h, out, len, 0);
		printf("cng %d %d %ld %lu", a, hm, st, len);
		hex("", out, len);
		BCryptDestroyHash(h);
		BCryptCloseAlgorithmProvider(alg, 0);
	}
	PSID sid;
	LPSTR s;
	OK(ConvertStringSidToSidA("S-1-5-32-544", &sid));
	ConvertSidToStringSidA(sid, &s);
	printf("%s %lu %d\n", s, GetLengthSid(sid), *GetSidSubAuthorityCount(sid));
	OK(IsWellKnownSid(sid, WinBuiltinAdministratorsSid));
	BYTE w[68];
	DWORD wn = sizeof w;
	OK(CreateWellKnownSid(WinWorldSid, NULL, w, &wn));
	ConvertSidToStringSidA(w, &s);
	printf("%s %lu\n", s, wn);
	BYTE aclb[256];
	ACL *acl = (ACL *)aclb;
	OK(InitializeAcl(acl, sizeof aclb, ACL_REVISION));
	OK(AddAccessAllowedAce(acl, ACL_REVISION, GENERIC_ALL, w));
	OK(AddAccessAllowedAceEx(acl, ACL_REVISION, 3, GENERIC_READ, sid));
	ACL_SIZE_INFORMATION si;
	OK(GetAclInformation(acl, &si, sizeof si, AclSizeInformation));
	printf("%lu entrees, %lu octets, %lu libres\n", si.AceCount, si.AclBytesInUse, si.AclBytesFree);
	ACCESS_ALLOWED_ACE *ace;
	OK(GetAce(acl, 1, (void **)&ace));
	printf("ace %d %d %d %lx\n", ace->Header.AceType, ace->Header.AceFlags, ace->Header.AceSize, ace->Mask);
	OK(!GetAce(acl, 2, (void **)&ace));
	SECURITY_DESCRIPTOR sd;
	OK(InitializeSecurityDescriptor(&sd, SECURITY_DESCRIPTOR_REVISION));
	GENERIC_MAPPING gm = {0x120089, 0x120116, 0x1200a0, 0x1f01ff};
	DWORD m = GENERIC_READ;
	MapGenericMask(&m, &gm);
	printf("generique %lx\n", m);
	CloseHandle(CreateFileA("f.txt", GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL));
	static BYTE fsd[4096];
	DWORD need = 0;
	OK(!GetFileSecurityA("f.txt", OWNER_SECURITY_INFORMATION | DACL_SECURITY_INFORMATION, NULL, 0, &need) && need > 0);
	printf("erreur %lu\n", GetLastError());
	OK(GetFileSecurityA("f.txt", OWNER_SECURITY_INFORMATION | DACL_SECURITY_INFORMATION, fsd, sizeof fsd, &need));
	PSID owner;
	BOOL def, present;
	PACL dacl;
	OK(GetSecurityDescriptorOwner(fsd, &owner, &def) && IsValidSid(owner));
	OK(GetSecurityDescriptorDacl(fsd, &present, &dacl, &def) && present);
	PSECURITY_DESCRIPTOR nsd;
	OK(GetNamedSecurityInfoA("f.txt", SE_FILE_OBJECT, OWNER_SECURITY_INFORMATION | DACL_SECURITY_INFORMATION, &owner, NULL, &dacl, NULL, &nsd) == ERROR_SUCCESS && IsValidSid(owner));
	printf("absent %lu\n", GetNamedSecurityInfoA("absent", SE_FILE_OBJECT, OWNER_SECURITY_INFORMATION, &owner, NULL, NULL, NULL, &nsd));
	HANDLE tok, imp;
	OK(ImpersonateSelf(SecurityImpersonation));
	OK(OpenThreadToken(GetCurrentThread(), TOKEN_QUERY | TOKEN_DUPLICATE, TRUE, &tok));
	PRIVILEGE_SET ps;
	DWORD pn = sizeof ps, granted = 0;
	BOOL status = 0;
	OK(AccessCheck(nsd, tok, FILE_READ_DATA, &gm, &ps, &pn, &granted, &status) || GetLastError() != 0);
	OK(RevertToSelf());
	SC_HANDLE scm = OpenSCManagerA(NULL, NULL, SC_MANAGER_CONNECT);
	OK(scm != NULL);
	OK(OpenServiceA(scm, "beret-absent", SERVICE_QUERY_STATUS) == NULL);
	printf("erreur %lu\n", GetLastError());
	OK(CloseServiceHandle(scm));
	SERVICE_TABLE_ENTRYA t[] = {{"x", NULL}, {NULL, NULL}};
	(void)t; (void)imp;
	DeleteFileA("f.txt");
	printf("fin\n");
	return 0;
}
