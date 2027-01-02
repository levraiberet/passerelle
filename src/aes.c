// bcrypt : AES (ECB, CBC, GCM) d'apres FIPS 197 et NIST SP 800-38D, et PBKDF2 (RFC 8018).
#include "noyau.h"

#define AES_MAGIC 0x53454143u // en tete des objets : « CAES »
enum { CBC, ECB, GCM };
typedef struct { uint32_t magic; int mode, rounds; uint8_t key[32]; uint8_t rk[240]; } Aes; // rounds 0 : le fournisseur
#define NT_PARAM ((long)0xc000000d)
#define NT_UNSUPPORTED ((long)0xc00000bb)
#define NT_SMALL ((long)0xc0000023)
#define NT_BLOCK ((long)0xc0000206)
#define NT_TAG ((long)0xc000a002)

static uint8_t sbox[256], inv[256];
static uint8_t xt(uint8_t a) { return a << 1 ^ (a & 0x80 ? 0x1b : 0); }
static uint8_t mul(uint8_t a, uint8_t b) { uint8_t r = 0; for (; b; b >>= 1, a = xt(a)) if (b & 1) r ^= a; return r; }
static void tables(void) {
	if (sbox[0]) return;
	uint8_t p = 1, q = 1; // p parcourt les puissances de 3, q leurs inverses
	do {
		p ^= xt(p);
		q ^= q << 1; q ^= q << 2; q ^= q << 4; if (q & 0x80) q ^= 9;
		sbox[p] = (q ^ (q << 1 | q >> 7) ^ (q << 2 | q >> 6) ^ (q << 3 | q >> 5) ^ (q << 4 | q >> 4)) ^ 0x63;
	} while (p != 1);
	sbox[0] = 0x63;
	for (int i = 0; i < 256; i++) inv[sbox[i]] = i;
}
static void expand(Aes *a, const uint8_t *key, int n) {
	tables();
	int nk = n / 4;
	a->rounds = nk + 6;
	memcpy(a->key, key, n);
	memcpy(a->rk, key, n);
	uint8_t rc = 1;
	for (int i = nk; i < 4 * (a->rounds + 1); i++) {
		uint8_t t[4];
		memcpy(t, a->rk + 4 * (i - 1), 4);
		if (!(i % nk)) { uint8_t f = t[0]; t[0] = sbox[t[1]] ^ rc; t[1] = sbox[t[2]]; t[2] = sbox[t[3]]; t[3] = sbox[f]; rc = xt(rc); }
		else if (nk > 6 && i % nk == 4) for (int k = 0; k < 4; k++) t[k] = sbox[t[k]];
		for (int k = 0; k < 4; k++) a->rk[4 * i + k] = a->rk[4 * (i - nk) + k] ^ t[k];
	}
}
static void add_key(uint8_t *s, const uint8_t *k) { for (int i = 0; i < 16; i++) s[i] ^= k[i]; }
static void shift(uint8_t *s, int dir) {
	uint8_t t[16];
	for (int c = 0; c < 4; c++) for (int r = 0; r < 4; r++) t[4 * c + r] = s[4 * ((c + dir * r + 4) % 4) + r];
	memcpy(s, t, 16);
}
static void aes_chiffre(const Aes *a, const uint8_t *in, uint8_t *out) {
	uint8_t s[16];
	memcpy(s, in, 16);
	add_key(s, a->rk);
	for (int r = 1; r <= a->rounds; r++) {
		for (int i = 0; i < 16; i++) s[i] = sbox[s[i]];
		shift(s, 1);
		if (r < a->rounds) for (uint8_t *c = s; c < s + 16; c += 4) {
			uint8_t x = c[0] ^ c[1] ^ c[2] ^ c[3], f = c[0];
			c[0] ^= x ^ xt(c[0] ^ c[1]); c[1] ^= x ^ xt(c[1] ^ c[2]); c[2] ^= x ^ xt(c[2] ^ c[3]); c[3] ^= x ^ xt(c[3] ^ f);
		}
		add_key(s, a->rk + 16 * r);
	}
	memcpy(out, s, 16);
}
static void aes_dechiffre(const Aes *a, const uint8_t *in, uint8_t *out) {
	uint8_t s[16];
	memcpy(s, in, 16);
	add_key(s, a->rk + 16 * a->rounds);
	for (int r = a->rounds - 1; r >= 0; r--) {
		shift(s, -1);
		for (int i = 0; i < 16; i++) s[i] = inv[s[i]];
		add_key(s, a->rk + 16 * r);
		if (r) for (uint8_t *c = s; c < s + 16; c += 4) {
			uint8_t v[4];
			memcpy(v, c, 4);
			for (int i = 0; i < 4; i++) c[i] = mul(v[i], 14) ^ mul(v[(i + 1) % 4], 11) ^ mul(v[(i + 2) % 4], 13) ^ mul(v[(i + 3) % 4], 9);
		}
	}
	memcpy(out, s, 16);
}
// GCM : produit dans GF(2^128) bit a bit, condense et compteur.
static void gf(uint8_t *x, const uint8_t *h) {
	uint8_t z[16] = {0}, v[16];
	memcpy(v, h, 16);
	for (int i = 0; i < 128; i++) {
		if (x[i / 8] & 0x80 >> i % 8) add_key(z, v);
		int lsb = v[15] & 1;
		for (int k = 15; k; k--) v[k] = v[k] >> 1 | v[k - 1] << 7;
		v[0] >>= 1;
		if (lsb) v[0] ^= 0xe1;
	}
	memcpy(x, z, 16);
}
static void ghash(uint8_t *y, const uint8_t *h, const uint8_t *p, size_t n) {
	while (n) { size_t k = n < 16 ? n : 16; for (size_t i = 0; i < k; i++) y[i] ^= p[i]; gf(y, h); p += k; n -= k; }
}
static void lengths(uint8_t *b, uint64_t a, uint64_t c) { for (int i = 0; i < 8; i++) b[7 - i] = a * 8 >> 8 * i, b[15 - i] = c * 8 >> 8 * i; }
static void inc32(uint8_t *c) { for (int i = 15; i >= 12 && !++c[i]; i--); }
static void gcm(const Aes *a, const uint8_t *nonce, size_t nn, const uint8_t *aad, size_t na, const uint8_t *in, uint8_t *out, size_t n, bool dec, uint8_t tag[16]) {
	uint8_t h[16] = {0}, j[16] = {0}, y[16] = {0}, len[16], ctr[16], ks[16];
	aes_chiffre(a, h, h);
	if (nn == 12) { memcpy(j, nonce, 12); j[15] = 1; }
	else { ghash(j, h, nonce, nn); lengths(len, 0, nn); ghash(j, h, len, 16); }
	ghash(y, h, aad, na);
	if (dec) ghash(y, h, in, n);
	memcpy(ctr, j, 16);
	for (size_t o = 0; o < n; o += 16) {
		inc32(ctr);
		aes_chiffre(a, ctr, ks);
		for (size_t i = 0; i < 16 && o + i < n; i++) out[o + i] = in[o + i] ^ ks[i];
	}
	if (!dec) ghash(y, h, out, n);
	lengths(len, na, n);
	ghash(y, h, len, 16);
	aes_chiffre(a, j, tag);
	add_key(tag, y);
}

static Aes *object(const void *p) { Aes *a = (void *)p; return (uintptr_t)a >= 0x10000 && a->magic == AES_MAGIC ? a : NULL; }
// --- points d'entree appeles par securite.c et signature.c -----------------------------------------------------------
void *aes_provider(void) { Aes *a = calloc(1, sizeof *a); a->magic = AES_MAGIC; a->mode = CBC; return a; }
bool aes_is(const void *p) { // les pseudo-poignees de Windows sont de petits nombres
	const Aes *a = object(p);
	return a != NULL;
}
long aes_destroy(void *p) { Aes *a = object(p); if (!a) return (long)0xc0000008; explicit_bzero(a, sizeof *a); free(a); return 0; }
long aes_property(const void *p, const char *name, uint8_t *out, DWORD cap, DWORD *got) {
	const Aes *a = object(p);
	uint32_t v[3] = {0};
	DWORD n = 4;
	if (!strcmp(name, "ObjectLength")) v[0] = sizeof(Aes);
	else if (!strcmp(name, "BlockLength")) v[0] = 16;
	else if (!strcmp(name, "KeyLength") && a->rounds) v[0] = (a->rounds - 6) * 32;
	else if (!strcmp(name, "KeyLengths")) v[0] = 128, v[1] = 256, v[2] = 64, n = 12;
	else if (!strcmp(name, "AuthTagLength")) v[0] = 12, v[1] = 16, v[2] = 1, n = 12;
	else return NT_UNSUPPORTED;
	if (got) *got = n;
	if (out && cap < n) return NT_SMALL;
	if (out) memcpy(out, v, n);
	return 0;
}
W(long, BCryptSetProperty, void *obj, const wchar16 *name, const uint8_t *in, DWORD n, DWORD flags) {
	(void)flags; (void)n;
	Aes *a = object(obj);
	char *p = name ? u8dup(name) : NULL, *v = in ? u8dup((const wchar16 *)in) : NULL;
	long r = NT_UNSUPPORTED;
	if (a && p && v && !strcmp(p, "ChainingMode")) {
		int m = !strcmp(v, "ChainingModeCBC") ? CBC : !strcmp(v, "ChainingModeECB") ? ECB : !strcmp(v, "ChainingModeGCM") ? GCM : -1;
		if (m >= 0) a->mode = m, r = 0;
	}
	free(p); free(v);
	return r;
}
W(long, BCryptGenerateSymmetricKey, void *alg, void **key, void *obj, DWORD on, const uint8_t *secret, DWORD n, DWORD flags) {
	(void)obj; (void)on; (void)flags;
	const Aes *p = object(alg);
	if (!p && (uintptr_t)alg != 0x1a1 && (uintptr_t)alg != 0x1b1 && (uintptr_t)alg != 0x1e1) return NT_UNSUPPORTED; // pseudo-poignees AES
	if (!key || !secret || (n != 16 && n != 24 && n != 32)) return NT_PARAM;
	Aes *k = aes_provider();
	k->mode = p ? p->mode : (uintptr_t)alg == 0x1b1 ? ECB : (uintptr_t)alg == 0x1e1 ? GCM : CBC;
	expand(k, secret, n);
	*key = k;
	return 0;
}
typedef struct { // BCRYPT_AUTHENTICATED_CIPHER_MODE_INFO
	uint32_t size, version; uint8_t *nonce; uint32_t nnonce; uint8_t *aad; uint32_t naad; uint8_t *tag; uint32_t ntag; uint8_t *mac; uint32_t nmac, cbaad; win_u64 cbdata; uint32_t flags;
} AuthInfo;
static long cipher(Aes *k, const uint8_t *in, DWORD n, void *pad, uint8_t *iv, DWORD niv, uint8_t *out, DWORD cap, DWORD *got, DWORD flags, bool dec) {
	if (!k || !k->rounds) return (long)0xc0000008;
	if (!got || (n && !in)) return NT_PARAM;
	if (k->mode == GCM) {
		const AuthInfo *a = pad;
		if (!a || a->size != sizeof *a || !a->nonce || !a->nnonce || !a->tag || a->ntag < 12 || a->ntag > 16) return NT_PARAM;
		if (a->flags) return NT_UNSUPPORTED; // appels enchaines
		*got = n;
		if (!out) return 0;
		if (cap < n) return NT_SMALL;
		uint8_t tag[16], *t = malloc(n + 1);
		gcm(k, a->nonce, a->nnonce, a->aad, a->naad, in, t, n, dec, tag);
		long r = 0;
		if (!dec) { memcpy(a->tag, tag, a->ntag); memcpy(out, t, n); }
		else {
			int diff = 0;
			for (uint32_t i = 0; i < a->ntag; i++) diff |= tag[i] ^ a->tag[i];
			if (diff) r = NT_TAG, *got = 0;
			else memcpy(out, t, n);
		}
		free(t);
		return r;
	}
	bool block = flags & 1; // BCRYPT_BLOCK_PADDING (PKCS 7)
	if (k->mode == CBC && iv && niv != 16) return NT_PARAM;
	if ((!block || dec) && n % 16) return NT_BLOCK;
	if (block && dec && !n) return NT_BLOCK;
	DWORD total = block && !dec ? (n / 16 + 1) * 16 : n;
	*got = total;
	if (!out) return 0;
	if (cap < total && !(block && dec && cap + 16 >= total)) return NT_SMALL;
	uint8_t chain[16] = {0}, *t = malloc(total + 1);
	if (iv) memcpy(chain, iv, 16);
	for (DWORD o = 0; o < total; o += 16) {
		uint8_t b[16], c[16];
		for (int i = 0; i < 16; i++) b[i] = o + i < n ? in[o + i] : (uint8_t)(total - n);
		if (dec) {
			memcpy(c, b, 16);
			aes_dechiffre(k, b, b);
			if (k->mode == CBC) { add_key(b, chain); memcpy(chain, c, 16); }
		} else {
			if (k->mode == CBC) add_key(b, chain);
			aes_chiffre(k, b, b);
			memcpy(chain, b, 16);
		}
		memcpy(t + o, b, 16);
	}
	long r = 0;
	if (block && dec) {
		int p = t[total - 1], bad = p < 1 || p > 16;
		for (int i = 1; !bad && i <= p; i++) bad = t[total - i] != p;
		if (bad) r = (long)0xc000003e; // donnees fausses
		else *got = total - p;
	}
	if (!r && cap < *got) r = NT_SMALL;
	if (!r) { memcpy(out, t, *got); if (iv && k->mode == CBC) memcpy(iv, chain, 16); }
	free(t);
	return r;
}
W(long, BCryptEncrypt, void *key, const uint8_t *in, DWORD n, void *pad, uint8_t *iv, DWORD niv, uint8_t *out, DWORD cap, DWORD *got, DWORD flags) { return cipher(object(key), in, n, pad, iv, niv, out, cap, got, flags, false); }
W(long, BCryptDecrypt, void *key, const uint8_t *in, DWORD n, void *pad, uint8_t *iv, DWORD niv, uint8_t *out, DWORD cap, DWORD *got, DWORD flags) { return cipher(object(key), in, n, pad, iv, niv, out, cap, got, flags, true); }
// PBKDF2 avec le HMAC du fournisseur donne (securite.c).
W(long, BCryptDeriveKeyPBKDF2, void *alg, const uint8_t *pwd, DWORD npwd, const uint8_t *salt, DWORD nsalt, win_u64 iterations, uint8_t *out, DWORD n, DWORD flags) {
	(void)flags;
	extern WINAPI long w_BCryptHash(void *, const uint8_t *, DWORD, const void *, DWORD, uint8_t *, DWORD);
	extern WINAPI long w_BCryptGetProperty(void *, const wchar16 *, uint8_t *, DWORD, DWORD *, DWORD);
	static const wchar16 prop[] = u"HashDigestLength";
	uint32_t h = 0;
	DWORD got;
	if (!out || !n || !iterations || (nsalt && !salt) || nsalt > 1 << 20) return NT_PARAM;
	long r = w_BCryptGetProperty(alg, prop, (uint8_t *)&h, 4, &got, 0);
	if (r || !h || h > 64) return r ? r : NT_PARAM;
	uint8_t *s = malloc(nsalt + 4), u[64], t[64];
	if (nsalt) memcpy(s, salt, nsalt);
	for (uint32_t block = 1, o = 0; o < n && !r; block++, o += h) {
		for (int i = 0; i < 4; i++) s[nsalt + i] = block >> (24 - 8 * i);
		r = w_BCryptHash(alg, pwd ? pwd : (const uint8_t *)"", npwd, s, nsalt + 4, u, h);
		memcpy(t, u, h);
		for (win_u64 k = 1; k < iterations && !r; k++) {
			r = w_BCryptHash(alg, pwd ? pwd : (const uint8_t *)"", npwd, u, h, u, h);
			for (uint32_t i = 0; i < h; i++) t[i] ^= u[i];
		}
		if (!r) memcpy(out + o, t, n - o < h ? n - o : h);
	}
	free(s);
	return r;
}
