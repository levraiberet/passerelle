// bcrypt.dll : verification de signatures ECDSA P-256 (FIPS 186), pour les installateurs qui controlent leurs propres fichiers.
// Verification seulement : tout y est public (cle, empreinte, signature), donc pas besoin de temps constant.
// Ne jamais s'en servir pour signer. Essai : essais/signature.py (contre une implementation independante et openssl).
#ifndef ESSAI
#include "noyau.h"
#endif
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

typedef uint32_t N[8]; // petit bout d'abord
typedef struct { N m, rr, un; uint32_t inv; } Mod; // arithmetique de Montgomery, R = 2^256
static Mod P, O;       // le corps, et l'ordre du groupe
typedef struct { N x, y, z; } Pt; // Jacobien, en Montgomery ; z = 0 : point a l'infini
static Pt G;
static N B;

static bool nul(const N a) { uint32_t v = 0; for (int i = 0; i < 8; i++) v |= a[i]; return !v; }
static int cmp(const N a, const N b) { for (int i = 7; i >= 0; i--) if (a[i] != b[i]) return a[i] < b[i] ? -1 : 1; return 0; }
static uint32_t brut_moins(N r, const N a, const N b) {
	uint64_t c = 0;
	for (int i = 0; i < 8; i++) { uint64_t d = (uint64_t)a[i] - b[i] - c; r[i] = d; c = d >> 63; }
	return c;
}
static void plus(N r, const N a, const N b, const Mod *m) {
	uint64_t c = 0;
	for (int i = 0; i < 8; i++) { c += (uint64_t)a[i] + b[i]; r[i] = c; c >>= 32; }
	if (c || cmp(r, m->m) >= 0) brut_moins(r, r, m->m);
}
static void moins(N r, const N a, const N b, const Mod *m) {
	if (!brut_moins(r, a, b)) return;
	uint64_t c = 0;
	for (int i = 0; i < 8; i++) { c += (uint64_t)r[i] + m->m[i]; r[i] = c; c >>= 32; }
}
static void fois(N r, const N a, const N b, const Mod *m) { // a * b / R
	uint32_t t[10] = {0};
	for (int i = 0; i < 8; i++) {
		uint64_t c = 0;
		for (int j = 0; j < 8; j++) { c += (uint64_t)a[j] * b[i] + t[j]; t[j] = c; c >>= 32; }
		c += t[8]; t[8] = c; t[9] = c >> 32;
		uint32_t q = t[0] * m->inv;
		c = ((uint64_t)q * m->m[0] + t[0]) >> 32;
		for (int j = 1; j < 8; j++) { c += (uint64_t)q * m->m[j] + t[j]; t[j - 1] = c; c >>= 32; }
		c += t[8]; t[7] = c; t[8] = t[9] + (uint32_t)(c >> 32);
	}
	if (t[8] || cmp(t, m->m) >= 0) brut_moins(t, t, m->m);
	memcpy(r, t, sizeof(N));
}
static void inverse(N r, const N a, const Mod *m) { // a^(m-2), m premier
	N e, x, deux = {2};
	brut_moins(e, m->m, deux);
	memcpy(x, m->un, sizeof x);
	for (int i = 255; i >= 0; i--) { fois(x, x, x, m); if (e[i / 32] >> i % 32 & 1) fois(x, x, a, m); }
	memcpy(r, x, sizeof x);
}
static void sort(N r, const N a, const Mod *m) { N un = {1}; fois(r, a, un, m); } // quitte Montgomery
static void lit(N r, const uint8_t *p) { for (int i = 0; i < 8; i++) { const uint8_t *q = p + 28 - 4 * i; r[i] = (uint32_t)q[0] << 24 | q[1] << 16 | q[2] << 8 | q[3]; } }
static void prepare(Mod *m, const char *hex) {
	uint8_t o[32];
	for (int i = 0; i < 32; i++) { int v = 0; for (int k = 0; k < 2; k++) { char c = hex[2 * i + k]; v = v * 16 + (c <= '9' ? c - '0' : c - 'a' + 10); } o[i] = v; }
	lit(m->m, o);
	m->inv = 1;
	for (int i = 0; i < 5; i++) m->inv *= 2 - m->m[0] * m->inv;
	m->inv = -m->inv;
	N x = {1};
	for (int i = 0; i < 512; i++) { plus(x, x, x, m); if (i == 255) memcpy(m->un, x, sizeof x); }
	memcpy(m->rr, x, sizeof x);
}
static void constante(N r, const char *hex) { Mod t; prepare(&t, hex); fois(r, t.m, P.rr, &P); }
static void courbe(void) {
	static bool fait;
	if (__atomic_load_n(&fait, __ATOMIC_ACQUIRE)) return;
	prepare(&P, "ffffffff00000001000000000000000000000000ffffffffffffffffffffffff");
	prepare(&O, "ffffffff00000000ffffffffffffffffbce6faada7179e84f3b9cac2fc632551");
	constante(B, "5ac635d8aa3a93e7b3ebbd55769886bc651d06b0cc53b0f63bce3c3e27d2604b");
	constante(G.x, "6b17d1f2e12c4247f8bce6e563a440f277037d812deb33a0f4a13945d898c296");
	constante(G.y, "4fe342e2fe1a7f9b8ee7eb4a7c0f9e162bce33576b315ececbb6406837bf51f5");
	memcpy(G.z, P.un, sizeof(N));
	__atomic_store_n(&fait, true, __ATOMIC_RELEASE); // deux fils a la fois : memes valeurs, sans danger
}
static void doublet(Pt *r, const Pt *a) { // a = -3
	if (nul(a->z)) { *r = *a; return; }
	N d, g, b, t, u, x, y, z;
	fois(d, a->z, a->z, &P); fois(g, a->y, a->y, &P); fois(b, a->x, g, &P);
	moins(t, a->x, d, &P); plus(u, a->x, d, &P); fois(t, t, u, &P); plus(u, t, t, &P); plus(t, u, t, &P); // t = 3(x-d)(x+d)
	plus(b, b, b, &P); plus(b, b, b, &P);                                                                 // 4 beta
	fois(x, t, t, &P); moins(x, x, b, &P); moins(x, x, b, &P);
	plus(z, a->y, a->z, &P); fois(z, z, z, &P); moins(z, z, g, &P); moins(z, z, d, &P);
	fois(g, g, g, &P); plus(g, g, g, &P); plus(g, g, g, &P); plus(g, g, g, &P);                           // 8 gamma^2
	moins(y, b, x, &P); fois(y, t, y, &P); moins(y, y, g, &P);
	memcpy(r->x, x, sizeof x); memcpy(r->y, y, sizeof y); memcpy(r->z, z, sizeof z);
}
static void somme(Pt *r, const Pt *a, const Pt *b) {
	if (nul(a->z)) { *r = *b; return; }
	if (nul(b->z)) { *r = *a; return; }
	N za, zb, ua, ub, sa, sb, h, k, hh, hhh, v, x, y, z;
	fois(za, a->z, a->z, &P); fois(zb, b->z, b->z, &P);
	fois(ua, a->x, zb, &P); fois(ub, b->x, za, &P);
	fois(sa, a->y, zb, &P); fois(sa, sa, b->z, &P); fois(sb, b->y, za, &P); fois(sb, sb, a->z, &P);
	moins(h, ub, ua, &P); moins(k, sb, sa, &P);
	if (nul(h)) { if (nul(k)) doublet(r, a); else memset(r, 0, sizeof *r); return; }
	fois(hh, h, h, &P); fois(hhh, hh, h, &P); fois(v, ua, hh, &P);
	fois(x, k, k, &P); moins(x, x, hhh, &P); moins(x, x, v, &P); moins(x, x, v, &P);
	moins(y, v, x, &P); fois(y, y, k, &P); fois(sa, sa, hhh, &P); moins(y, y, sa, &P);
	fois(z, a->z, b->z, &P); fois(z, z, h, &P);
	memcpy(r->x, x, sizeof x); memcpy(r->y, y, sizeof y); memcpy(r->z, z, sizeof z);
}
// Cle publique x || y (gros bout d'abord) : coordonnees valides et point sur la courbe.
static bool cle_lue(Pt *q, const uint8_t xy[64]) {
	courbe();
	N x, y, g, d, t;
	lit(x, xy); lit(y, xy + 32);
	if (cmp(x, P.m) >= 0 || cmp(y, P.m) >= 0) return false;
	fois(q->x, x, P.rr, &P); fois(q->y, y, P.rr, &P); memcpy(q->z, P.un, sizeof(N));
	fois(g, q->y, q->y, &P);
	fois(d, q->x, q->x, &P); fois(d, d, q->x, &P); plus(t, q->x, q->x, &P); plus(t, t, q->x, &P); moins(d, d, t, &P); plus(d, d, B, &P); // x^3 - 3x + b
	return !cmp(g, d);
}
static bool signature_bonne(const Pt *q, const uint8_t *hash, uint32_t hn, const uint8_t sig[64]) {
	N r, s, e, w, u, v, x, z;
	uint8_t h[32] = {0};
	if (hn >= 32) memcpy(h, hash, 32); else memcpy(h + 32 - hn, hash, hn);
	lit(r, sig); lit(s, sig + 32); lit(e, h);
	if (nul(r) || nul(s) || cmp(r, O.m) >= 0 || cmp(s, O.m) >= 0) return false;
	if (cmp(e, O.m) >= 0) brut_moins(e, e, O.m);
	fois(w, s, O.rr, &O); inverse(w, w, &O);
	fois(u, e, w, &O); fois(v, r, w, &O); // un seul facteur en Montgomery : resultat normal
	Pt t[4], a;
	memset(&a, 0, sizeof a);
	t[1] = G; t[2] = *q; somme(&t[3], &G, q);
	for (int i = 255; i >= 0; i--) {
		doublet(&a, &a);
		int k = (u[i / 32] >> i % 32 & 1) | (v[i / 32] >> i % 32 & 1) << 1;
		if (k) somme(&a, &a, &t[k]);
	}
	if (nul(a.z)) return false;
	inverse(z, a.z, &P); fois(z, z, z, &P); fois(x, a.x, z, &P); sort(x, x, &P);
	if (cmp(x, O.m) >= 0) brut_moins(x, x, O.m);
	return !cmp(x, r);
}

#ifndef ESSAI
#define NON_GERE (long)0xc00000bb
#define PARAMETRE (long)0xc000000d
#define SIGNATURE_FAUSSE (long)0xc000a000
static int autre, p256; // leurs adresses servent de poignees d'algorithme
typedef struct { uint32_t magic; Pt q; uint8_t blob[72]; } Cle;
#define CLE_MAGIC 0x50323536
static bool w_est(const wchar16 *a, const char *b) { char *u = a ? u8dup(a) : NULL; bool r = u && !strcmp(u, b); free(u); return r; }
W(long, BCryptOpenAlgorithmProvider, void **h, const wchar16 *id, const wchar16 *impl, DWORD f) { (void)impl; if (!h) return PARAMETRE; extern void *bcrypt_alg(const wchar16 *, uint32_t); void *a = bcrypt_alg(id, f); extern void *aes_provider(void); if (w_est(id, "AES")) { *h = aes_provider(); return 0; } *h = w_est(id, "ECDSA_P256") ? &p256 : a ? a : &autre; return 0; } // les autres s'ouvrent, leurs operations non
W(long, BCryptCloseAlgorithmProvider, void *h, DWORD f) { (void)f; extern bool aes_is(const void *); extern long aes_destroy(void *); if (aes_is(h)) aes_destroy(h); return 0; }
W(long, BCryptImportKeyPair, void *a, void *imp, const wchar16 *type, void **k, const uint8_t *in, DWORD n, DWORD f) {
	(void)f;
	if (!k) return PARAMETRE;
	*k = NULL;
	if (a != &p256 || imp || !w_est(type, "ECCPUBLICBLOB")) return NON_GERE;
	uint32_t t[2];
	if (!in || n != 72) return PARAMETRE;
	memcpy(t, in, 8);
	if (t[0] != 0x31534345 || t[1] != 32) return PARAMETRE; // « ECS1 », 32 octets par coordonnee
	Cle *c = calloc(1, sizeof *c);
	if (!c) return (long)0xc0000017;
	if (!cle_lue(&c->q, in + 8)) { free(c); return PARAMETRE; }
	memcpy(c->blob, in, 72);
	c->magic = CLE_MAGIC;
	*k = c;
	return 0;
}
W(long, BCryptDestroyKey, void *k) { extern bool aes_is(const void *); extern long aes_destroy(void *); if (aes_is(k)) return aes_destroy(k); Cle *c = k; if (!c || c->magic != CLE_MAGIC) return (long)0xc0000008; c->magic = 0; free(c); return 0; }
W(long, BCryptVerifySignature, void *k, void *pad, const uint8_t *hash, DWORD hn, const uint8_t *sig, DWORD sn, DWORD f) {
	(void)f;
	const Cle *c = k;
	if (!c || c->magic != CLE_MAGIC) return (long)0xc0000008;
	if (pad || !hash || !hn || !sig) return PARAMETRE;
	return sn == 64 && signature_bonne(&c->q, hash, hn, sig) ? 0 : SIGNATURE_FAUSSE;
}
W(long, BCryptGenerateKeyPair, void *a, void **k, DWORD bits, DWORD f) { (void)a; (void)bits; (void)f; if (k) *k = NULL; return NON_GERE; }
W(long, BCryptFinalizeKeyPair, void *k, DWORD f) { (void)k; (void)f; return NON_GERE; }
W(long, BCryptExportKey, void *k, void *exp, const wchar16 *type, uint8_t *out, DWORD cap, DWORD *n, DWORD f) { // la cle publique, telle qu'importee
	(void)f;
	const Cle *c = k;
	if (n) *n = 0;
	if (!c || c->magic != CLE_MAGIC) return (long)0xc0000008;
	if (!n) return PARAMETRE;
	if (exp || !w_est(type, "ECCPUBLICBLOB")) return NON_GERE;
	*n = 72;
	if (!out) return 0;
	if (cap < 72) return (long)0xc0000023; // tampon trop petit
	memcpy(out, c->blob, 72);
	return 0;
}
W(long, BCryptSignHash, void *k, void *pad, uint8_t *hash, DWORD hn, uint8_t *out, DWORD cap, DWORD *n, DWORD f) { (void)k; (void)pad; (void)hash; (void)hn; (void)out; (void)cap; (void)f; if (n) *n = 0; return NON_GERE; }
#else // essais/signature.py : une ligne = cle empreinte signature, en hexadecimal
#include <stdio.h>
static int hexa(const char *s, uint8_t *o, int max) { int n = 0; unsigned v; while (n < max && sscanf(s + 2 * n, "%2x", &v) == 1) o[n++] = v; return n; }
int main(void) {
	char k[200], h[200], s[200];
	while (scanf("%199s %199s %199s", k, h, s) == 3) {
		uint8_t kk[64], hh[64], ss[64];
		Pt q;
		hexa(k, kk, 64); int hn = hexa(h, hh, 64); hexa(s, ss, 64);
		puts(!cle_lue(&q, kk) ? "cle" : signature_bonne(&q, hh, hn, ss) ? "oui" : "non");
	}
}
#endif
