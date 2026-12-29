// advapi32 : les jetons et les droits. Le registre est dans regcle.c.
#include "noyau.h"

// Jeton de securite : le programme est administrateur de SON Windows. C: est un dossier de l'utilisateur, les
// droits Linux ne changent pas (uid 1000, bac a sable). Les installateurs n'ont donc pas a se relancer : un
// relais entre deux processus (Inno Setup) exigerait des messages entre programmes, que passerelle n'a pas.
W(BOOL, OpenProcessToken, HANDLE p, DWORD a, HANDLE *t) { obj_new(H_TOKEN, t); return 1; }
__thread bool impersonating; // ImpersonateSelf (securite.c)
W(BOOL, OpenThreadToken, HANDLE p, DWORD a, BOOL self, HANDLE *t) { if (impersonating) { obj_new(H_TOKEN, t); return 1; } SETERR(1008); return 0; }
W(BOOL, GetTokenInformation, HANDLE t, int cls, uint8_t *b, DWORD n, DWORD *ret) {
	static const uint8_t sid[] = {1, 5, 0, 0, 0, 0, 0, 5, 21, 0, 0, 0, 1, 0, 0, 0, 2, 0, 0, 0, 3, 0, 0, 0, 0xe9, 3, 0, 0};
	DWORD need = cls == 1 ? 16 + sizeof sid : cls == 20 || cls == 18 ? 4 : 0;
	if (!need) { SETERR(87); return 0; }
	if (ret) *ret = need;
	if (n < need) { SETERR(122); return 0; }
	memset(b, 0, need);
	if (cls == 1) { void *p = b + 16; memcpy(b, &p, sizeof p); memcpy(p, sid, sizeof sid); }
	else if (cls == 18) *(uint32_t *)b = 2; // TokenElevationTypeFull
	else if (cls == 20) *(uint32_t *)b = 1;
	return 1;
}
W(BOOL, CheckTokenMembership, HANDLE t, const uint8_t *sid, BOOL *member) {
	uint32_t a = 0, b = 0; // groupe BUILTIN\Administrateurs : S-1-5-32-544
	if (sid && sid[0] == 1 && sid[1] == 2) { memcpy(&a, sid + 8, 4); memcpy(&b, sid + 12, 4); }
	*member = a == 32 && b == 544;
	return 1;
}
W(BOOL, IsUserAnAdmin, void) { return 1; }
W(DWORD, GetLengthSid, const uint8_t *s) { return 8 + 4 * s[1]; }
W(BOOL, CopySid, DWORD n, void *d, const uint8_t *s) { DWORD l = 8 + 4 * s[1]; if (l > n) return 0; memcpy(d, s, l); return 1; }
W(BOOL, EqualSid, const uint8_t *a, const uint8_t *b) { return a[1] == b[1] && !memcmp(a, b, 8 + 4 * a[1]); }
W(BOOL, IsValidSid, const uint8_t *s) { return s && s[0] == 1; }
W(BOOL, AllocateAndInitializeSid, const uint8_t *auth, uint8_t n, DWORD a, DWORD b, DWORD c, DWORD d, DWORD e, DWORD f, DWORD g, DWORD h, void **out) {
	uint32_t v[8] = {a, b, c, d, e, f, g, h};
	if (n > 8) return 0;
	uint8_t *s = heap_alloc(8 + 4 * n, true);
	s[0] = 1; s[1] = n;
	memcpy(s + 2, auth, 6); memcpy(s + 8, v, 4 * n);
	*out = s;
	return 1;
}
W(void *, FreeSid, void *s) { heap_free(s); return NULL; }
W(BOOL, InitializeSecurityDescriptor, void *d, DWORD rev) { memset(d, 0, sizeof(void *) == 8 ? 40 : 20); return 1; }
W(BOOL, SetSecurityDescriptorDacl, void *d, BOOL p, void *a, BOOL def) { return 1; }
W(BOOL, SetSecurityDescriptorOwner, void *d, void *s, BOOL def) { return 1; }
W(HANDLE, RegisterEventSourceA, const char *s, const char *n) { return (HANDLE)1; }
W(HANDLE, RegisterEventSourceW, const wchar16 *s, const wchar16 *n) { return (HANDLE)1; }
W(BOOL, ReportEventA, HANDLE h, uint16_t t, uint16_t c, DWORD id, void *sid, uint16_t n, DWORD dn, const char **s, void *d) { return 1; }
W(BOOL, ReportEventW, HANDLE h, uint16_t t, uint16_t c, DWORD id, void *sid, uint16_t n, DWORD dn, const wchar16 **s, void *d) { return 1; }
W(BOOL, DeregisterEventSource, HANDLE h) { return 1; }

// Privileges et descripteurs de securite : acceptes sans effet, on reste un utilisateur ordinaire.
W(BOOL, LookupPrivilegeValueW, const wchar16 *sys, const wchar16 *name, uint32_t *luid) { (void)sys; (void)name; luid[0] = 19; luid[1] = 0; return 1; }
W(BOOL, AdjustTokenPrivileges, HANDLE t, BOOL off, void *state, DWORD n, void *prev, DWORD *ret) {
	(void)t; (void)off; (void)state; (void)n; (void)prev;
	if (ret) *ret = 0;
	SETERR(1300); // ERROR_NOT_ALL_ASSIGNED
	return 1;
}
W(BOOL, ConvertStringSecurityDescriptorToSecurityDescriptorW, const wchar16 *s, DWORD rev, void **sd, DWORD *n) {
	(void)s; (void)rev;
	uint8_t *d = heap_alloc(40, true);
	d[0] = 1;
	*sd = d;
	if (n) *n = 40;
	return 1;
}
W(BOOL, ConvertSidToStringSidW, const uint8_t *sid, wchar16 **out) {
	if (!sid || sid[0] != 1 || sid[1] > 15) { SETERR(1337); return 0; }
	char s[256];
	int n = snprintf(s, sizeof s, "S-1-%u", sid[7]);
	for (int i = 0; i < sid[1]; i++) { uint32_t v; memcpy(&v, sid + 8 + 4 * i, 4); n += snprintf(s + n, sizeof s - n, "-%u", v); }
	*out = heap_alloc(2 * n + 2, true);
	u8_to_u16(s, -1, *out, n + 1);
	return 1;
}
