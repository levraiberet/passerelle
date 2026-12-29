// advapi32 et bcrypt : empreintes (MD5, SHA), identites (SID), descripteurs de securite et ACL, jetons, services.
// Un seul utilisateur, sans domaine ni services : les droits reels restent ceux de Linux (uid 1000, bac a sable).
#include "noyau.h"
#include <ctype.h>
#include <sys/random.h>

// --- empreintes ---------------------------------------------------------------------------------------
enum { MD5 = 1, SHA1, SHA256, SHA384, SHA512 };
typedef struct { int alg; uint64_t h[8], len; uint8_t buf[128]; int n; bool done; uint8_t out[64]; uint8_t *key; uint32_t keyn; bool hmac; } Hash;
static const int out_len[] = {0, 16, 20, 32, 48, 64}, block_len[] = {0, 64, 64, 64, 128, 128};
#define ROL(x, n) ((x) << (n) | (x) >> (32 - (n)))
#define ROR(x, n) ((x) >> (n) | (x) << (32 - (n)))
#define ROR64(x, n) ((x) >> (n) | (x) << (64 - (n)))
static void md5_block(Hash *s, const uint8_t *p) {
	static const uint32_t k[64] = {0xd76aa478, 0xe8c7b756, 0x242070db, 0xc1bdceee, 0xf57c0faf, 0x4787c62a, 0xa8304613, 0xfd469501, 0x698098d8, 0x8b44f7af, 0xffff5bb1, 0x895cd7be, 0x6b901122, 0xfd987193, 0xa679438e, 0x49b40821,
		0xf61e2562, 0xc040b340, 0x265e5a51, 0xe9b6c7aa, 0xd62f105d, 0x02441453, 0xd8a1e681, 0xe7d3fbc8, 0x21e1cde6, 0xc33707d6, 0xf4d50d87, 0x455a14ed, 0xa9e3e905, 0xfcefa3f8, 0x676f02d9, 0x8d2a4c8a,
		0xfffa3942, 0x8771f681, 0x6d9d6122, 0xfde5380c, 0xa4beea44, 0x4bdecfa9, 0xf6bb4b60, 0xbebfbc70, 0x289b7ec6, 0xeaa127fa, 0xd4ef3085, 0x04881d05, 0xd9d4d039, 0xe6db99e5, 0x1fa27cf8, 0xc4ac5665,
		0xf4292244, 0x432aff97, 0xab9423a7, 0xfc93a039, 0x655b59c3, 0x8f0ccc92, 0xffeff47d, 0x85845dd1, 0x6fa87e4f, 0xfe2ce6e0, 0xa3014314, 0x4e0811a1, 0xf7537e82, 0xbd3af235, 0x2ad7d2bb, 0xeb86d391};
	static const uint8_t r[16] = {7, 12, 17, 22, 5, 9, 14, 20, 4, 11, 16, 23, 6, 10, 15, 21};
	uint32_t w[16], a = s->h[0], b = s->h[1], c = s->h[2], d = s->h[3];
	memcpy(w, p, 64);
	for (int i = 0; i < 64; i++) {
		uint32_t f;
		int g;
		if (i < 16) { f = (b & c) | (~b & d); g = i; }
		else if (i < 32) { f = (d & b) | (~d & c); g = (5 * i + 1) & 15; }
		else if (i < 48) { f = b ^ c ^ d; g = (3 * i + 5) & 15; }
		else { f = c ^ (b | ~d); g = (7 * i) & 15; }
		uint32_t t = d;
		d = c; c = b;
		f += a + k[i] + w[g];
		b += ROL(f, r[(i / 16) * 4 + (i & 3)]);
		a = t;
	}
	s->h[0] = (uint32_t)(s->h[0] + a); s->h[1] = (uint32_t)(s->h[1] + b); s->h[2] = (uint32_t)(s->h[2] + c); s->h[3] = (uint32_t)(s->h[3] + d);
}
static void sha1_block(Hash *s, const uint8_t *p) {
	uint32_t w[80], a = s->h[0], b = s->h[1], c = s->h[2], d = s->h[3], e = s->h[4];
	for (int i = 0; i < 16; i++) w[i] = (uint32_t)p[4 * i] << 24 | p[4 * i + 1] << 16 | p[4 * i + 2] << 8 | p[4 * i + 3];
	for (int i = 16; i < 80; i++) w[i] = ROL(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);
	for (int i = 0; i < 80; i++) {
		uint32_t f = i < 20 ? ((b & c) | (~b & d)) + 0x5a827999 : i < 40 ? (b ^ c ^ d) + 0x6ed9eba1 : i < 60 ? ((b & c) | (b & d) | (c & d)) + 0x8f1bbcdc : (b ^ c ^ d) + 0xca62c1d6;
		uint32_t t = ROL(a, 5) + f + e + w[i];
		e = d; d = c; c = ROL(b, 30); b = a; a = t;
	}
	uint32_t v[5] = {a, b, c, d, e};
	for (int i = 0; i < 5; i++) s->h[i] = (uint32_t)(s->h[i] + v[i]);
}
static const uint64_t K512[80] = {0x428a2f98d728ae22, 0x7137449123ef65cd, 0xb5c0fbcfec4d3b2f, 0xe9b5dba58189dbbc, 0x3956c25bf348b538, 0x59f111f1b605d019, 0x923f82a4af194f9b, 0xab1c5ed5da6d8118, 0xd807aa98a3030242, 0x12835b0145706fbe, 0x243185be4ee4b28c, 0x550c7dc3d5ffb4e2, 0x72be5d74f27b896f, 0x80deb1fe3b1696b1, 0x9bdc06a725c71235, 0xc19bf174cf692694,
	0xe49b69c19ef14ad2, 0xefbe4786384f25e3, 0x0fc19dc68b8cd5b5, 0x240ca1cc77ac9c65, 0x2de92c6f592b0275, 0x4a7484aa6ea6e483, 0x5cb0a9dcbd41fbd4, 0x76f988da831153b5, 0x983e5152ee66dfab, 0xa831c66d2db43210, 0xb00327c898fb213f, 0xbf597fc7beef0ee4, 0xc6e00bf33da88fc2, 0xd5a79147930aa725, 0x06ca6351e003826f, 0x142929670a0e6e70,
	0x27b70a8546d22ffc, 0x2e1b21385c26c926, 0x4d2c6dfc5ac42aed, 0x53380d139d95b3df, 0x650a73548baf63de, 0x766a0abb3c77b2a8, 0x81c2c92e47edaee6, 0x92722c851482353b, 0xa2bfe8a14cf10364, 0xa81a664bbc423001, 0xc24b8b70d0f89791, 0xc76c51a30654be30, 0xd192e819d6ef5218, 0xd69906245565a910, 0xf40e35855771202a, 0x106aa07032bbd1b8,
	0x19a4c116b8d2d0c8, 0x1e376c085141ab53, 0x2748774cdf8eeb99, 0x34b0bcb5e19b48a8, 0x391c0cb3c5c95a63, 0x4ed8aa4ae3418acb, 0x5b9cca4f7763e373, 0x682e6ff3d6b2b8a3, 0x748f82ee5defb2fc, 0x78a5636f43172f60, 0x84c87814a1f0ab72, 0x8cc702081a6439ec, 0x90befffa23631e28, 0xa4506cebde82bde9, 0xbef9a3f7b2c67915, 0xc67178f2e372532b,
	0xca273eceea26619c, 0xd186b8c721c0c207, 0xeada7dd6cde0eb1e, 0xf57d4f7fee6ed178, 0x06f067aa72176fba, 0x0a637dc5a2c898a6, 0x113f9804bef90dae, 0x1b710b35131c471b, 0x28db77f523047d84, 0x32caab7b40c72493, 0x3c9ebe0a15c9bebc, 0x431d67c49c100d4c, 0x4cc5d4becb3e42b6, 0x597f299cfc657e2a, 0x5fcb6fab3ad6faec, 0x6c44198c4a475817};
static void sha256_block(Hash *s, const uint8_t *p) {
	uint32_t w[64], v[8];
	for (int i = 0; i < 8; i++) v[i] = s->h[i];
	for (int i = 0; i < 16; i++) w[i] = (uint32_t)p[4 * i] << 24 | p[4 * i + 1] << 16 | p[4 * i + 2] << 8 | p[4 * i + 3];
	for (int i = 16; i < 64; i++) w[i] = (ROR(w[i - 2], 17) ^ ROR(w[i - 2], 19) ^ w[i - 2] >> 10) + w[i - 7] + (ROR(w[i - 15], 7) ^ ROR(w[i - 15], 18) ^ w[i - 15] >> 3) + w[i - 16];
	for (int i = 0; i < 64; i++) { // les constantes de SHA-256 sont les 32 bits de poids fort de celles de SHA-512
		uint32_t t1 = v[7] + (ROR(v[4], 6) ^ ROR(v[4], 11) ^ ROR(v[4], 25)) + ((v[4] & v[5]) ^ (~v[4] & v[6])) + (uint32_t)(K512[i] >> 32) + w[i];
		uint32_t t2 = (ROR(v[0], 2) ^ ROR(v[0], 13) ^ ROR(v[0], 22)) + ((v[0] & v[1]) ^ (v[0] & v[2]) ^ (v[1] & v[2]));
		memmove(v + 1, v, 7 * 4);
		v[4] += t1; v[0] = t1 + t2;
	}
	for (int i = 0; i < 8; i++) s->h[i] = (uint32_t)(s->h[i] + v[i]);
}
static void sha512_block(Hash *s, const uint8_t *p) {
	uint64_t w[80], v[8];
	memcpy(v, s->h, sizeof v);
	for (int i = 0; i < 16; i++) { w[i] = 0; for (int j = 0; j < 8; j++) w[i] = w[i] << 8 | p[8 * i + j]; }
	for (int i = 16; i < 80; i++) w[i] = (ROR64(w[i - 2], 19) ^ ROR64(w[i - 2], 61) ^ w[i - 2] >> 6) + w[i - 7] + (ROR64(w[i - 15], 1) ^ ROR64(w[i - 15], 8) ^ w[i - 15] >> 7) + w[i - 16];
	for (int i = 0; i < 80; i++) {
		uint64_t t1 = v[7] + (ROR64(v[4], 14) ^ ROR64(v[4], 18) ^ ROR64(v[4], 41)) + ((v[4] & v[5]) ^ (~v[4] & v[6])) + K512[i] + w[i];
		uint64_t t2 = (ROR64(v[0], 28) ^ ROR64(v[0], 34) ^ ROR64(v[0], 39)) + ((v[0] & v[1]) ^ (v[0] & v[2]) ^ (v[1] & v[2]));
		memmove(v + 1, v, 7 * 8);
		v[4] += t1; v[0] = t1 + t2;
	}
	for (int i = 0; i < 8; i++) s->h[i] += v[i];
}
static void hash_init(Hash *s, int alg) {
	static const uint64_t iv[5][8] = {
		{0x67452301, 0xefcdab89, 0x98badcfe, 0x10325476},
		{0x67452301, 0xefcdab89, 0x98badcfe, 0x10325476, 0xc3d2e1f0},
		{0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a, 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19},
		{0xcbbb9d5dc1059ed8, 0x629a292a367cd507, 0x9159015a3070dd17, 0x152fecd8f70e5939, 0x67332667ffc00b31, 0x8eb44a8768581511, 0xdb0c2e0d64f98fa7, 0x47b5481dbefa4fa4},
		{0x6a09e667f3bcc908, 0xbb67ae8584caa73b, 0x3c6ef372fe94f82b, 0xa54ff53a5f1d36f1, 0x510e527fade682d1, 0x9b05688c2b3e6c1f, 0x1f83d9abfb41bd6b, 0x5be0cd19137e2179}};
	s->alg = alg; s->len = 0; s->n = 0; s->done = false;
	memcpy(s->h, iv[alg - 1], sizeof s->h);
}
static void block(Hash *s, const uint8_t *p) { s->alg == MD5 ? md5_block(s, p) : s->alg == SHA1 ? sha1_block(s, p) : s->alg == SHA256 ? sha256_block(s, p) : sha512_block(s, p); }
static void hash_add(Hash *s, const void *data, size_t n) {
	const uint8_t *p = data;
	int bs = block_len[s->alg];
	s->len += n;
	while (n) {
		int k = bs - s->n;
		if ((size_t)k > n) k = n;
		memcpy(s->buf + s->n, p, k);
		s->n += k; p += k; n -= k;
		if (s->n == bs) { block(s, s->buf); s->n = 0; }
	}
}
static void hash_end(Hash *s) {
	if (s->done) return;
	int bs = block_len[s->alg], tail = bs == 128 ? 16 : 8;
	uint64_t bits = s->len * 8;
	uint8_t pad = 0x80;
	hash_add(s, &pad, 1);
	pad = 0;
	while (s->n != bs - tail) hash_add(s, &pad, 1);
	uint8_t l[16] = {0};
	for (int i = 0; i < 8; i++) l[s->alg == MD5 ? i : tail - 1 - i] = bits >> (8 * i);
	hash_add(s, l, tail);
	int w = s->alg >= SHA384 ? 8 : 4;
	for (int i = 0; i < out_len[s->alg]; i++) s->out[i] = s->alg == MD5 ? s->h[i / 4] >> (8 * (i % 4)) : s->h[i / w] >> (8 * (w - 1 - i % w));
	if (s->hmac) { // empreinte exterieure
		Hash o = {0};
		uint8_t k[128] = {0};
		memcpy(k, s->key, s->keyn);
		for (int i = 0; i < bs; i++) k[i] ^= 0x5c;
		hash_init(&o, s->alg);
		hash_add(&o, k, bs);
		hash_add(&o, s->out, out_len[s->alg]);
		hash_end(&o);
		memcpy(s->out, o.out, sizeof o.out);
	}
	s->done = true;
}
static Hash *hash_new(int alg, const uint8_t *secret, uint32_t sn) {
	Hash *s = calloc(1, sizeof *s);
	hash_init(s, alg);
	if (secret) {
		int bs = block_len[alg];
		s->hmac = true;
		s->key = calloc(1, 128);
		if (sn > (uint32_t)bs) { Hash k = {0}; hash_init(&k, alg); hash_add(&k, secret, sn); hash_end(&k); memcpy(s->key, k.out, out_len[alg]); s->keyn = out_len[alg]; }
		else { memcpy(s->key, secret, sn); s->keyn = sn; }
		uint8_t k[128] = {0};
		memcpy(k, s->key, s->keyn);
		for (int i = 0; i < bs; i++) k[i] ^= 0x36;
		hash_add(s, k, bs);
	}
	return s;
}
static void hash_free(Hash *s) { if (s) { free(s->key); s->alg = 0; free(s); } }
// CryptoAPI
static int calg(uint32_t id) { return id == 0x8003 ? MD5 : id == 0x8004 ? SHA1 : id == 0x800c ? SHA256 : id == 0x800d ? SHA384 : id == 0x800e ? SHA512 : 0; }
W(BOOL, CryptCreateHash, uintptr_t prov, DWORD alg, uintptr_t key, DWORD flags, Hash **h) {
	(void)prov; (void)flags;
	if (!calg(alg) || key) { SETERR(0x80090008); return 0; } // NTE_BAD_ALGID
	*h = hash_new(calg(alg), NULL, 0);
	return 1;
}
W(BOOL, CryptHashData, Hash *h, const void *p, DWORD n, DWORD flags) { (void)flags; if (!h || h->done) { SETERR(0x80090002); return 0; } hash_add(h, p, n); return 1; }
W(BOOL, CryptGetHashParam, Hash *h, DWORD param, uint8_t *out, DWORD *n, DWORD flags) {
	(void)flags;
	if (!h || !n) { SETERR(87); return 0; }
	uint32_t v = 0, len = 4;
	const void *src = &v;
	if (param == 1) v = h->alg == MD5 ? 0x8003 : h->alg == SHA1 ? 0x8004 : h->alg == SHA256 ? 0x800c : h->alg == SHA384 ? 0x800d : 0x800e;
	else if (param == 4) v = out_len[h->alg];
	else if (param == 2) { len = out_len[h->alg]; if (out && *n >= len) hash_end(h); src = h->out; }
	else { SETERR(0x80090009); return 0; }
	if (!out) { *n = len; return 1; }
	if (*n < len) { *n = len; SETERR(234); return 0; }
	memcpy(out, src, len);
	*n = len;
	return 1;
}
W(BOOL, CryptDestroyHash, Hash *h) { hash_free(h); return 1; }
W(BOOL, CryptDuplicateHash, Hash *h, DWORD *res, DWORD flags, Hash **out) {
	(void)res; (void)flags;
	Hash *c = malloc(sizeof *c);
	*c = *h;
	if (h->key) { c->key = malloc(128); memcpy(c->key, h->key, 128); }
	*out = c;
	return 1;
}
// CNG : les « fournisseurs » sont des adresses de ce tableau (l'algorithme, et le drapeau HMAC).
static const char *const alg_names[] = {"MD5", "SHA1", "SHA256", "SHA384", "SHA512", "RNG"};
static const uint8_t algs[2][6];
void *bcrypt_alg(const wchar16 *id, uint32_t flags) {
	char *u = id ? u8dup(id) : NULL;
	void *r = NULL;
	for (int i = 0; u && i < 6; i++) if (!strcmp(u, alg_names[i])) r = (void *)&algs[flags & 8 ? 1 : 0][i];
	free(u);
	return r;
}
static int alg_of(const void *h, bool *hmac) {
	for (int m = 0; m < 2; m++) for (int i = 0; i < 6; i++) if (h == &algs[m][i]) { if (hmac) *hmac = m; return i + 1; }
	uintptr_t v = (uintptr_t)h; // pseudo-poignees de Windows 10 (BCRYPT_MD5_ALG_HANDLE...)
	static const struct { uint32_t v; int alg; bool hmac; } t[] = {{0x21, MD5, 0}, {0x31, SHA1, 0}, {0x41, SHA256, 0}, {0x51, SHA384, 0}, {0x61, SHA512, 0}, {0x91, MD5, 1}, {0xa1, SHA1, 1}, {0xb1, SHA256, 1}, {0xc1, SHA384, 1}, {0xd1, SHA512, 1}};
	for (size_t i = 0; i < 10; i++) if (v == t[i].v) { if (hmac) *hmac = t[i].hmac; return t[i].alg; }
	return 0;
}
W(long, BCryptCreateHash, void *alg, Hash **h, void *obj, DWORD on, const uint8_t *secret, DWORD sn, DWORD flags) {
	(void)obj; (void)on; (void)flags;
	bool hmac = false;
	int a = alg_of(alg, &hmac);
	if (!a || a > SHA512) return (long)0xc00000bb;
	*h = hash_new(a, hmac ? (secret ? secret : (const uint8_t *)"") : NULL, sn);
	return 0;
}
W(long, BCryptHashData, Hash *h, const void *p, DWORD n, DWORD f) { (void)f; if (!h || h->done) return (long)0xc0000008; hash_add(h, p, n); return 0; }
W(long, BCryptFinishHash, Hash *h, uint8_t *out, DWORD n, DWORD f) {
	(void)f;
	if (!h || h->done) return (long)0xc0000008;
	if (n != (uint32_t)out_len[h->alg]) return (long)0xc000000d;
	hash_end(h);
	memcpy(out, h->out, n);
	return 0;
}
W(long, BCryptDestroyHash, Hash *h) { hash_free(h); return 0; }
W(long, BCryptHash, void *alg, const uint8_t *secret, DWORD sn, const void *in, DWORD n, uint8_t *out, DWORD on) {
	Hash *h;
	long r = w_BCryptCreateHash(alg, &h, NULL, 0, secret, sn, 0);
	if (r) return r;
	hash_add(h, in, n);
	r = w_BCryptFinishHash(h, out, on, 0);
	hash_free(h);
	return r;
}
W(long, BCryptGetProperty, void *obj, const wchar16 *name, uint8_t *out, DWORD cap, DWORD *got, DWORD f) {
	(void)f;
	char *p = u8dup(name);
	int a = alg_of(obj, NULL);
	if (!a && obj) a = ((Hash *)obj)->alg;
	uint32_t v = 0;
	if (!strcmp(p, "ObjectLength")) v = sizeof(Hash);
	else if (!strcmp(p, "HashDigestLength") && a <= SHA512) v = out_len[a];
	else if (!strcmp(p, "HashBlockLength") && a <= SHA512) v = block_len[a];
	free(p);
	if (!v) return (long)0xc00000bb;
	if (got) *got = 4;
	if (out && cap >= 4) memcpy(out, &v, 4);
	else if (out) return (long)0xc0000023;
	return 0;
}

// --- SID -----------------------------------------------------------------------------------------------
static const uint8_t sid_user[] = {1, 5, 0, 0, 0, 0, 0, 5, 21, 0, 0, 0, 1, 0, 0, 0, 2, 0, 0, 0, 3, 0, 0, 0, 0xe9, 3, 0, 0};
static const uint8_t sid_admins[] = {1, 2, 0, 0, 0, 0, 0, 5, 32, 0, 0, 0, 0x20, 2, 0, 0};
static const uint8_t sid_world[] = {1, 1, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0};
static const uint8_t sid_system[] = {1, 1, 0, 0, 0, 0, 0, 5, 18, 0, 0, 0};
static const struct { const uint8_t *sid; const char *name, *domain; int use; } known[] = {
	{sid_user, "beret", "BERETOS", 1}, {sid_admins, "Administrateurs", "BUILTIN", 4}, {sid_world, "Tout le monde", "", 5}, {sid_system, "Système", "AUTORITE NT", 5}};
static uint32_t sid_len(const uint8_t *s) { return 8 + 4 * s[1]; }
static bool sid_eq(const uint8_t *a, const uint8_t *b) { return a[1] == b[1] && !memcmp(a, b, sid_len(a)); }
W(uint8_t *, GetSidIdentifierAuthority, uint8_t *s) { return s + 2; }
W(DWORD *, GetSidSubAuthority, uint8_t *s, DWORD i) { return (DWORD *)(s + 8 + 4 * i); }
W(uint8_t *, GetSidSubAuthorityCount, uint8_t *s) { return s + 1; }
W(DWORD, GetSidLengthRequired, uint8_t n) { return 8 + 4 * n; }
W(BOOL, InitializeSid, uint8_t *s, const uint8_t *auth, uint8_t n) { if (n > 15) { SETERR(87); return 0; } memset(s, 0, 8 + 4 * n); s[0] = 1; s[1] = n; memcpy(s + 2, auth, 6); return 1; }
// WELL_KNOWN_SID_TYPE les plus courants : autorite, puis jusqu'a deux sous-autorites.
static bool well_known(int type, uint8_t *s) {
	static const struct { int type; uint8_t auth, n; uint32_t a, b; } t[] = {{1, 1, 1, 0, 0}, {22, 5, 1, 18, 0}, {23, 5, 1, 19, 0}, {24, 5, 1, 20, 0}, {26, 5, 2, 32, 544}, {27, 5, 2, 32, 545}, {28, 5, 2, 32, 546}, {17, 5, 1, 11, 0}, {9, 5, 1, 2, 0}, {11, 5, 1, 4, 0}, {12, 5, 1, 6, 0}, {13, 5, 1, 7, 0}};
	for (size_t i = 0; i < sizeof t / sizeof *t; i++) if (t[i].type == type) {
		memset(s, 0, 8 + 4 * t[i].n);
		s[0] = 1; s[1] = t[i].n; s[7] = t[i].auth;
		memcpy(s + 8, &t[i].a, 4);
		if (t[i].n > 1) memcpy(s + 12, &t[i].b, 4);
		return true;
	}
	return false;
}
W(BOOL, CreateWellKnownSid, int type, uint8_t *domain, uint8_t *sid, DWORD *n) {
	(void)domain;
	uint8_t s[16];
	if (!well_known(type, s)) { SETERR(87); return 0; }
	if (!sid || *n < sid_len(s)) { *n = sid_len(s); SETERR(122); return 0; }
	*n = sid_len(s);
	memcpy(sid, s, *n);
	return 1;
}
W(BOOL, IsWellKnownSid, const uint8_t *sid, int type) { uint8_t s[16]; return sid && well_known(type, s) && sid_eq(sid, s); }
static uint8_t *sid_parse(const char *t, uint32_t *len) {
	static const struct { const char *a; int type; } sh[] = {{"WD", 1}, {"BA", 26}, {"BU", 27}, {"SY", 22}, {"AU", 17}, {"LS", 23}, {"NS", 24}};
	uint8_t tmp[72] = {1};
	bool ok = false;
	for (size_t i = 0; i < sizeof sh / sizeof *sh; i++) if (!strcasecmp(t, sh[i].a)) ok = well_known(sh[i].type, tmp);
	if (!ok && !strncasecmp(t, "S-1-", 4)) {
		char *end;
		unsigned long long a = strtoull(t + 4, &end, 0);
		for (int i = 0; i < 6; i++) tmp[7 - i] = a >> (8 * i);
		int n = 0;
		while (*end == '-' && n < 15) { uint32_t v = strtoul(end + 1, &end, 10); memcpy(tmp + 8 + 4 * n++, &v, 4); }
		tmp[1] = n;
		ok = !*end;
	}
	if (!ok) return NULL;
	*len = sid_len(tmp);
	uint8_t *s = heap_alloc(*len, false);
	memcpy(s, tmp, *len);
	return s;
}
W(BOOL, ConvertStringSidToSidW, const wchar16 *s, uint8_t **out) { char *a = u8dup(s); uint32_t n; *out = sid_parse(a, &n); free(a); if (!*out) SETERR(1337); return *out != NULL; }
W(BOOL, ConvertStringSidToSidA, const char *s, uint8_t **out) { uint32_t n; *out = sid_parse(s, &n); if (!*out) SETERR(1337); return *out != NULL; }
W(BOOL, ConvertSidToStringSidA, const uint8_t *sid, char **out) {
	if (!sid || sid[0] != 1 || sid[1] > 15) { SETERR(1337); return 0; }
	char s[256];
	int n = snprintf(s, sizeof s, "S-1-%u", sid[7]);
	for (int i = 0; i < sid[1]; i++) { uint32_t v; memcpy(&v, sid + 8 + 4 * i, 4); n += snprintf(s + n, sizeof s - n, "-%u", v); }
	*out = heap_alloc(n + 1, false);
	memcpy(*out, s, n + 1);
	return 1;
}
static int find_sid(const uint8_t *sid) { for (int i = 0; i < 4; i++) if (sid_eq(sid, known[i].sid)) return i; return -1; }
static int find_name(const char *name) {
	const char *b = strrchr(name, '\\');
	b = b ? b + 1 : name;
	if (!strcasecmp(b, "Administrators")) return 1;
	if (!strcasecmp(b, "Everyone")) return 2;
	if (!strcasecmp(b, "SYSTEM")) return 3;
	for (int i = 0; i < 4; i++) if (!strcasecmp(b, known[i].name)) return i;
	return -1;
}
static BOOL account_out(int k, wchar16 *name, DWORD *nn, wchar16 *dom, DWORD *dn, int *use) {
	DWORD a = u8_to_u16(known[k].name, -1, NULL, 0) + 1, b = u8_to_u16(known[k].domain, -1, NULL, 0) + 1;
	if (*nn < a || *dn < b || !name || !dom) { *nn = a; *dn = b; SETERR(122); return 0; }
	u8_to_u16(known[k].name, -1, name, a); u8_to_u16(known[k].domain, -1, dom, b);
	*nn = a - 1; *dn = b - 1;
	if (use) *use = known[k].use;
	return 1;
}
W(BOOL, LookupAccountSidW, const wchar16 *sys, const uint8_t *sid, wchar16 *name, DWORD *nn, wchar16 *dom, DWORD *dn, int *use) {
	(void)sys;
	int k = sid ? find_sid(sid) : -1;
	if (k < 0) { SETERR(1332); return 0; }
	return account_out(k, name, nn, dom, dn, use);
}
W(BOOL, LookupAccountSidA, const char *sys, const uint8_t *sid, char *name, DWORD *nn, char *dom, DWORD *dn, int *use) {
	(void)sys;
	int k = sid ? find_sid(sid) : -1;
	if (k < 0) { SETERR(1332); return 0; }
	DWORD a = strlen(known[k].name) + 1, b = strlen(known[k].domain) + 1;
	if (*nn < a || *dn < b || !name || !dom) { *nn = a; *dn = b; SETERR(122); return 0; }
	strcpy(name, known[k].name); strcpy(dom, known[k].domain);
	*nn = a - 1; *dn = b - 1;
	if (use) *use = known[k].use;
	return 1;
}
static BOOL lookup_name(int k, uint8_t *sid, DWORD *sn, wchar16 *dom, DWORD *dn, int *use) {
	if (k < 0) { SETERR(1332); return 0; }
	DWORD a = sid_len(known[k].sid), b = u8_to_u16(known[k].domain, -1, NULL, 0) + 1;
	if (!sid || *sn < a || *dn < b) { *sn = a; *dn = b; SETERR(122); return 0; }
	memcpy(sid, known[k].sid, a);
	u8_to_u16(known[k].domain, -1, dom, b);
	*sn = a; *dn = b - 1;
	if (use) *use = known[k].use;
	return 1;
}
W(BOOL, LookupAccountNameW, const wchar16 *sys, const wchar16 *name, uint8_t *sid, DWORD *sn, wchar16 *dom, DWORD *dn, int *use) {
	(void)sys;
	char *a = u8dup(name);
	int k = a ? find_name(a) : -1;
	free(a);
	return lookup_name(k, sid, sn, dom, dn, use);
}
W(BOOL, GetUserNameExW, int format, wchar16 *b, DWORD *n) {
	const char *s = format == 2 ? "BERETOS\\beret" : format == 3 ? "beret" : NULL; // NameSamCompatible, NameDisplay
	if (!s) { SETERR(1332); return 0; }
	DWORD l = u8_to_u16(s, -1, NULL, 0);
	if (*n <= l) { *n = l + 1; SETERR(234); return 0; }
	*n = u8_to_u16(s, -1, b, *n);
	return 1;
}
W(BOOL, GetUserNameExA, int format, char *b, DWORD *n) {
	const char *s = format == 2 ? "BERETOS\\beret" : format == 3 ? "beret" : NULL;
	if (!s) { SETERR(1332); return 0; }
	if (*n <= strlen(s)) { *n = strlen(s) + 1; SETERR(234); return 0; }
	strcpy(b, s);
	*n = strlen(s);
	return 1;
}

// --- descripteurs de securite et ACL ------------------------------------------------------------------
// Forme « relative » (20 octets d'en-tete, puis les decalages) ou « absolue » (des pointeurs).
typedef struct { uint8_t rev, sbz; uint16_t control; uint32_t owner, group, sacl, dacl; } SdRel;
typedef struct { uint8_t rev, sbz; uint16_t control; uint8_t *owner, *group, *sacl, *dacl; } SdAbs;
typedef struct { uint8_t rev, sbz; uint16_t size, count, sbz2; } Acl;
typedef struct { uint8_t type, flags; uint16_t size; uint32_t mask; uint8_t sid[]; } Ace;
#define FILE_ALL 0x1f01ffu
static size_t acl_build(uint8_t *p, const uint8_t *sid, uint32_t mask) {
	Acl *a = (void *)p;
	Ace *e = (void *)(p + 8);
	*e = (Ace){0, 0, 8 + sid_len(sid), mask};
	memcpy(e->sid, sid, sid_len(sid));
	*a = (Acl){2, 0, 8 + e->size, 1, 0};
	return a->size;
}
// Ce que l'on rapporte d'un fichier ou d'un objet : a l'utilisateur, ouvert a tous (les droits reels sont ceux de Linux).
static uint8_t *sd_new(uint32_t *len) {
	uint8_t *p = heap_alloc(128, true);
	SdRel *s = (void *)p;
	uint32_t at = 20;
	*s = (SdRel){1, 0, 0x8004, 0, 0, 0, 0};
	s->owner = at; memcpy(p + at, sid_user, sizeof sid_user); at += sizeof sid_user;
	s->group = at; memcpy(p + at, sid_admins, sizeof sid_admins); at += sizeof sid_admins;
	s->dacl = at; at += acl_build(p + at, sid_world, FILE_ALL);
	*len = at;
	return p;
}
static uint8_t *sd_part(const void *sd, int part) { // 0 proprietaire, 1 groupe, 2 sacl, 3 dacl
	const SdRel *r = sd;
	if (r->control & 0x8000) { uint32_t o = part == 0 ? r->owner : part == 1 ? r->group : part == 2 ? r->sacl : r->dacl; return o ? (uint8_t *)sd + o : NULL; }
	const SdAbs *a = sd;
	return part == 0 ? a->owner : part == 1 ? a->group : part == 2 ? a->sacl : a->dacl;
}
static BOOL file_sd(const char *p, void *sd, DWORD n, DWORD *need) {
	struct stat st;
	if (stat(p, &st)) { set_errno_last(); return 0; }
	uint32_t len;
	uint8_t *s = sd_new(&len);
	*need = len;
	if (n < len) { heap_free(s); SETERR(122); return 0; }
	memcpy(sd, s, len);
	heap_free(s);
	return 1;
}
W(BOOL, GetFileSecurityW, const wchar16 *f, DWORD what, void *sd, DWORD n, DWORD *need) { (void)what; char p[4096]; w2lin(f, p, sizeof p); return file_sd(p, sd, n, need); }
W(BOOL, GetFileSecurityA, const char *f, DWORD what, void *sd, DWORD n, DWORD *need) { (void)what; char p[4096]; win2lin(f, p, sizeof p); return file_sd(p, sd, n, need); }
W(BOOL, SetFileSecurityW, const wchar16 *f, DWORD what, void *sd) { (void)f; (void)what; (void)sd; SETERR(50); return 0; }
W(BOOL, SetFileSecurityA, const char *f, DWORD what, void *sd) { (void)f; (void)what; (void)sd; SETERR(50); return 0; }
W(BOOL, GetKernelObjectSecurity, HANDLE h, DWORD what, void *sd, DWORD n, DWORD *need) {
	(void)what;
	if (h != (HANDLE)-1 && h != (HANDLE)-2 && !obj_get(h, 0)) return 0;
	uint32_t len;
	uint8_t *s = sd_new(&len);
	*need = len;
	if (n >= len) memcpy(sd, s, len);
	heap_free(s);
	if (n < len) { SETERR(122); return 0; }
	return 1;
}
W(BOOL, SetKernelObjectSecurity, HANDLE h, DWORD what, void *sd) { (void)h; (void)what; (void)sd; return 1; }
static DWORD security_info(DWORD what, uint8_t **owner, uint8_t **group, uint8_t **dacl, uint8_t **sacl, void **sd) {
	uint32_t len;
	uint8_t *s = sd_new(&len);
	if (owner) *owner = what & 1 ? sd_part(s, 0) : NULL;
	if (group) *group = what & 2 ? sd_part(s, 1) : NULL;
	if (dacl) *dacl = what & 4 ? sd_part(s, 3) : NULL;
	if (sacl) *sacl = NULL;
	if (sd) *sd = s; else heap_free(s);
	return 0;
}
static DWORD named_info(const char *path, int type, DWORD what, uint8_t **o, uint8_t **g, uint8_t **d, uint8_t **sc, void **sd) {
	struct stat st;
	if (type == 1 && stat(path, &st)) return errno == ENOENT ? 2 : 5;
	return security_info(what, o, g, d, sc, sd);
}
W(DWORD, GetNamedSecurityInfoW, const wchar16 *name, int type, DWORD what, uint8_t **o, uint8_t **g, uint8_t **d, uint8_t **s, void **sd) { char p[4096]; w2lin(name, p, sizeof p); return named_info(p, type, what, o, g, d, s, sd); }
W(DWORD, GetNamedSecurityInfoA, const char *name, int type, DWORD what, uint8_t **o, uint8_t **g, uint8_t **d, uint8_t **s, void **sd) { char p[4096]; win2lin(name, p, sizeof p); return named_info(p, type, what, o, g, d, s, sd); }
W(DWORD, GetSecurityInfo, HANDLE h, int type, DWORD what, uint8_t **o, uint8_t **g, uint8_t **d, uint8_t **s, void **sd) {
	(void)type;
	if (h != (HANDLE)-1 && h != (HANDLE)-2 && !obj_get(h, 0)) return 6;
	return security_info(what, o, g, d, s, sd);
}
// Changer les droits ou le proprietaire n'a pas d'equivalent ici : le programme en est informe.
W(DWORD, SetNamedSecurityInfoW, wchar16 *name, int type, DWORD what, void *o, void *g, void *d, void *s) { (void)name; (void)type; (void)what; (void)o; (void)g; (void)d; (void)s; return 50; }
W(DWORD, SetNamedSecurityInfoA, char *name, int type, DWORD what, void *o, void *g, void *d, void *s) { (void)name; (void)type; (void)what; (void)o; (void)g; (void)d; (void)s; return 50; }
W(DWORD, SetSecurityInfo, HANDLE h, int type, DWORD what, void *o, void *g, void *d, void *s) { (void)h; (void)type; (void)what; (void)o; (void)g; (void)d; (void)s; return 0; } // objet en memoire : sans effet possible ni observable
W(BOOL, GetSecurityDescriptorOwner, const void *sd, uint8_t **o, BOOL *def) { *o = sd_part(sd, 0); if (def) *def = 0; return 1; }
W(BOOL, GetSecurityDescriptorGroup, const void *sd, uint8_t **g, BOOL *def) { *g = sd_part(sd, 1); if (def) *def = 0; return 1; }
W(BOOL, GetSecurityDescriptorDacl, const void *sd, BOOL *present, uint8_t **d, BOOL *def) { *present = (((const SdRel *)sd)->control & 4) != 0; if (*present) *d = sd_part(sd, 3); if (def) *def = 0; return 1; }
W(BOOL, GetSecurityDescriptorSacl, const void *sd, BOOL *present, uint8_t **d, BOOL *def) { *present = 0; (void)sd; (void)d; if (def) *def = 0; return 1; }
W(BOOL, GetSecurityDescriptorControl, const void *sd, uint16_t *c, DWORD *rev) { *c = ((const SdRel *)sd)->control; *rev = 1; return 1; }
W(BOOL, SetSecurityDescriptorControl, void *sd, uint16_t mask, uint16_t v) { SdRel *s = sd; s->control = (s->control & ~mask) | (v & mask); return 1; }
W(DWORD, GetSecurityDescriptorLength, const void *sd) {
	const SdRel *r = sd;
	DWORD n = r->control & 0x8000 ? 20 : sizeof(SdAbs);
	for (int i = 0; i < 4; i++) { uint8_t *p = sd_part(sd, i); if (p) n += i < 2 ? sid_len(p) : ((Acl *)p)->size; }
	return n;
}
W(BOOL, IsValidSecurityDescriptor, const void *sd) { return sd && ((const SdRel *)sd)->rev == 1; }
W(BOOL, MakeSelfRelativeSD, const void *abs, uint8_t *out, DWORD *n) {
	DWORD need = 20;
	for (int i = 0; i < 4; i++) { uint8_t *p = sd_part(abs, i); if (p) need += i < 2 ? sid_len(p) : ((Acl *)p)->size; }
	if (!out || *n < need) { *n = need; SETERR(122); return 0; }
	SdRel *r = (void *)out;
	*r = (SdRel){1, 0, ((const SdRel *)abs)->control | 0x8000, 0, 0, 0, 0};
	uint32_t at = 20, *off[] = {&r->owner, &r->group, &r->sacl, &r->dacl};
	for (int i = 0; i < 4; i++) {
		uint8_t *p = sd_part(abs, i);
		if (!p) continue;
		uint32_t l = i < 2 ? sid_len(p) : ((Acl *)p)->size;
		*off[i] = at; memcpy(out + at, p, l); at += l;
	}
	*n = need;
	return 1;
}
W(BOOL, InitializeAcl, Acl *a, DWORD n, DWORD rev) { if (n < 8 || n > 0xffff) { SETERR(122); return 0; } memset(a, 0, n); *a = (Acl){rev, 0, n, 0, 0}; return 1; }
static uint8_t *acl_end(Acl *a) { uint8_t *p = (uint8_t *)(a + 1); for (int i = 0; i < a->count; i++) p += ((Ace *)p)->size; return p; }
static BOOL add_ace(Acl *a, uint8_t type, uint8_t flags, uint32_t mask, const uint8_t *sid) {
	uint8_t *p = acl_end(a);
	uint32_t l = 8 + sid_len(sid);
	if (p + l > (uint8_t *)a + a->size) { SETERR(1344); return 0; }
	Ace *e = (void *)p;
	*e = (Ace){type, flags, l, mask};
	memcpy(e->sid, sid, l - 8);
	a->count++;
	return 1;
}
W(BOOL, AddAccessAllowedAce, Acl *a, DWORD rev, DWORD mask, const uint8_t *sid) { (void)rev; return add_ace(a, 0, 0, mask, sid); }
W(BOOL, AddAccessAllowedAceEx, Acl *a, DWORD rev, DWORD flags, DWORD mask, const uint8_t *sid) { (void)rev; return add_ace(a, 0, flags, mask, sid); }
W(BOOL, AddAccessDeniedAce, Acl *a, DWORD rev, DWORD mask, const uint8_t *sid) { (void)rev; return add_ace(a, 1, 0, mask, sid); }
W(BOOL, AddAccessDeniedAceEx, Acl *a, DWORD rev, DWORD flags, DWORD mask, const uint8_t *sid) { (void)rev; return add_ace(a, 1, flags, mask, sid); }
W(BOOL, AddAce, Acl *a, DWORD rev, DWORD at, const uint8_t *list, DWORD n) {
	(void)rev; (void)at;
	for (const uint8_t *p = list; p < list + n; p += ((const Ace *)p)->size) { const Ace *e = (const void *)p; if (e->size < 12 || !add_ace(a, e->type, e->flags, e->mask, e->sid)) return 0; }
	return 1;
}
W(BOOL, GetAce, Acl *a, DWORD i, void **out) {
	if (!a || i >= a->count) { SETERR(87); return 0; }
	uint8_t *p = (uint8_t *)(a + 1);
	while (i--) p += ((Ace *)p)->size;
	*out = p;
	return 1;
}
W(BOOL, GetAclInformation, Acl *a, uint32_t *info, DWORD n, int cls) {
	if (cls == 1 && n >= 4) { info[0] = a->rev; return 1; }
	if (cls == 2 && n >= 12) { info[0] = a->count; info[1] = acl_end(a) - (uint8_t *)a; info[2] = a->size - info[1]; return 1; }
	SETERR(87);
	return 0;
}
W(BOOL, IsValidAcl, const Acl *a) { return a && (a->rev == 2 || a->rev == 4); }
typedef struct { void *multiple; int multiple_op, form, type; wchar16 *name; } Trustee;
typedef struct { uint32_t perms; int mode; uint32_t inherit; Trustee t; } ExplicitAccess;
W(void, BuildExplicitAccessWithNameW, ExplicitAccess *e, wchar16 *name, DWORD perms, int mode, DWORD inherit) { *e = (ExplicitAccess){perms, mode, inherit, {NULL, 0, 1, 0, name}}; }
W(void, BuildTrusteeWithSidW, Trustee *t, void *sid) { *t = (Trustee){NULL, 0, 0, 0, sid}; }
W(void, BuildTrusteeWithNameW, Trustee *t, wchar16 *n) { *t = (Trustee){NULL, 0, 1, 0, n}; }
W(DWORD, SetEntriesInAclW, DWORD n, const ExplicitAccess *e, const Acl *old, Acl **out) {
	uint32_t size = 8 + n * 80 + (old ? old->size : 0);
	Acl *a = heap_alloc(size, true);
	*a = (Acl){2, 0, size, 0, 0};
	for (DWORD i = 0; i < n; i++) {
		const uint8_t *sid = sid_world;
		if (e[i].t.form == 0 && e[i].t.name) sid = (const uint8_t *)e[i].t.name;
		else if (e[i].t.form == 1) { char *s = u8dup(e[i].t.name); int k = s ? find_name(s) : -1; free(s); if (k < 0) { heap_free(a); return 1332; } sid = known[k].sid; }
		add_ace(a, e[i].mode == 3 ? 1 : 0, e[i].inherit, e[i].perms, sid);
	}
	if (old) {
		const uint8_t *p = (const uint8_t *)(old + 1);
		for (int i = 0; i < old->count; i++, p += ((const Ace *)p)->size) { const Ace *o = (const void *)p; add_ace(a, o->type, o->flags, o->mask, o->sid); }
	}
	*out = a;
	return 0;
}
typedef struct { uint32_t read, write, execute, all; } Mapping;
W(void, MapGenericMask, uint32_t *m, const Mapping *g) {
	if (*m & 0x80000000u) *m |= g->read;
	if (*m & 0x40000000u) *m |= g->write;
	if (*m & 0x20000000u) *m |= g->execute;
	if (*m & 0x10000000u) *m |= g->all;
	*m &= 0x0fffffffu;
}
W(BOOL, AccessCheck, const void *sd, HANDLE token, DWORD want, const Mapping *g, void *privs, DWORD *np, DWORD *granted, BOOL *status) {
	(void)sd; (void)privs;
	if (!obj_get(token, H_TOKEN)) return 0;
	uint32_t m = want;
	if (g) w_MapGenericMask(&m, g);
	if (np) *np = 0;
	*granted = m & 0x02000000 ? (g ? g->all : FILE_ALL) : m; // MAXIMUM_ALLOWED
	*status = 1;
	return 1;
}
extern __thread bool impersonating;
W(BOOL, ImpersonateSelf, int level) { (void)level; impersonating = true; return 1; }
W(BOOL, ImpersonateLoggedOnUser, HANDLE t) { (void)t; impersonating = true; return 1; }
W(BOOL, RevertToSelf, void) { impersonating = false; return 1; }
W(BOOL, SetThreadToken, HANDLE *t, HANDLE token) { (void)t; (void)token; return 1; }
W(BOOL, DuplicateToken, HANDLE t, int level, HANDLE *out) { (void)level; if (!obj_get(t, H_TOKEN)) return 0; obj_new(H_TOKEN, out); return 1; }
W(BOOL, DuplicateTokenEx, HANDLE t, DWORD a, void *sa, int level, int type, HANDLE *out) { (void)a; (void)sa; (void)type; return w_DuplicateToken(t, level, out); }
W(BOOL, SetTokenInformation, HANDLE t, int cls, void *b, DWORD n) { (void)cls; (void)b; (void)n; return obj_get(t, H_TOKEN) != NULL; }
W(BOOL, LogonUserW, const wchar16 *u, const wchar16 *d, const wchar16 *p, DWORD type, DWORD prov, HANDLE *t) { (void)u; (void)d; (void)p; (void)type; (void)prov; *t = NULL; SETERR(1326); return 0; }
W(BOOL, LookupPrivilegeValueA, const char *sys, const char *name, uint32_t *luid) { (void)sys; (void)name; luid[0] = 19; luid[1] = 0; return 1; }
W(BOOL, LookupPrivilegeNameW, const wchar16 *sys, const uint32_t *luid, wchar16 *b, DWORD *n) {
	(void)sys; (void)luid;
	DWORD need = strlen("SeShutdownPrivilege");
	if (*n <= need) { *n = need + 1; SETERR(122); return 0; }
	*n = u8_to_u16("SeShutdownPrivilege", -1, b, *n);
	return 1;
}
W(BOOL, PrivilegeCheck, HANDLE t, void *p, BOOL *r) { (void)t; (void)p; *r = 0; return 1; }
// Strategie de securite locale : interdite a un utilisateur ordinaire.
W(long, LsaOpenPolicy, void *sys, void *attr, DWORD access, void **h) { (void)sys; (void)attr; (void)access; *h = NULL; return (long)0xc0000022; }
W(long, LsaClose, void *h) { (void)h; return 0; }
W(long, LsaFreeMemory, void *p) { (void)p; return 0; }
W(long, LsaAddAccountRights, void *h, void *sid, void *rights, DWORD n) { (void)h; (void)sid; (void)rights; (void)n; return (long)0xc0000022; }
W(long, LsaRemoveAccountRights, void *h, void *sid, int all, void *rights, DWORD n) { (void)h; (void)sid; (void)all; (void)rights; (void)n; return (long)0xc0000022; }
W(long, LsaEnumerateAccountRights, void *h, void *sid, void **rights, DWORD *n) { (void)h; (void)sid; *rights = NULL; *n = 0; return (long)0xc0000022; }
W(DWORD, LsaNtStatusToWinError, long s) { return (uint32_t)s == 0xc0000022 ? 5 : s ? 317 : 0; }

// --- services : le gestionnaire existe, sans aucun service ----------------------------------------------
W(HANDLE, OpenSCManagerW, const wchar16 *m, const wchar16 *db, DWORD access) {
	(void)m; (void)db;
	if (access & 2) { SETERR(5); return NULL; } // creer un service : refuse
	HANDLE h;
	obj_new(H_TOKEN, &h);
	return h;
}
W(HANDLE, OpenSCManagerA, const char *m, const char *db, DWORD access) { (void)m; (void)db; return w_OpenSCManagerW(NULL, NULL, access); }
W(HANDLE, OpenServiceW, HANDLE scm, const wchar16 *n, DWORD a) { (void)n; (void)a; if (obj_get(scm, H_TOKEN)) SETERR(1060); return NULL; }
W(HANDLE, OpenServiceA, HANDLE scm, const char *n, DWORD a) { (void)n; (void)a; if (obj_get(scm, H_TOKEN)) SETERR(1060); return NULL; }
W(HANDLE, CreateServiceW, HANDLE scm, const wchar16 *n, const wchar16 *d, DWORD a, DWORD b, DWORD c, DWORD e, const wchar16 *p, const wchar16 *g, DWORD *tag, const wchar16 *dep, const wchar16 *u, const wchar16 *pw) { (void)scm; (void)n; (void)d; (void)a; (void)b; (void)c; (void)e; (void)p; (void)g; (void)tag; (void)dep; (void)u; (void)pw; SETERR(5); return NULL; }
W(HANDLE, CreateServiceA, HANDLE scm, const char *n, const char *d, DWORD a, DWORD b, DWORD c, DWORD e, const char *p, const char *g, DWORD *tag, const char *dep, const char *u, const char *pw) { (void)scm; (void)n; (void)d; (void)a; (void)b; (void)c; (void)e; (void)p; (void)g; (void)tag; (void)dep; (void)u; (void)pw; SETERR(5); return NULL; }
W(BOOL, CloseServiceHandle, HANDLE h) { return obj_close(h); }
static BOOL no_service(void) { SETERR(6); return 0; }
W(BOOL, StartServiceW, HANDLE s, DWORD n, void *a) { (void)s; (void)n; (void)a; return no_service(); }
W(BOOL, StartServiceA, HANDLE s, DWORD n, void *a) { (void)s; (void)n; (void)a; return no_service(); }
W(BOOL, ControlService, HANDLE s, DWORD c, void *st) { (void)s; (void)c; (void)st; return no_service(); }
W(BOOL, DeleteService, HANDLE s) { (void)s; return no_service(); }
W(BOOL, QueryServiceStatus, HANDLE s, void *st) { (void)s; (void)st; return no_service(); }
W(BOOL, QueryServiceStatusEx, HANDLE s, int c, void *st, DWORD n, DWORD *need) { (void)s; (void)c; (void)st; (void)n; (void)need; return no_service(); }
W(BOOL, QueryServiceConfigW, HANDLE s, void *c, DWORD n, DWORD *need) { (void)s; (void)c; (void)n; (void)need; return no_service(); }
W(BOOL, ChangeServiceConfigW, HANDLE s, DWORD a, DWORD b, DWORD c, void *d, void *e, void *f, void *g, void *h, void *i, void *j) { (void)s; (void)a; (void)b; (void)c; (void)d; (void)e; (void)f; (void)g; (void)h; (void)i; (void)j; return no_service(); }
W(BOOL, ChangeServiceConfig2W, HANDLE s, DWORD l, void *i) { (void)s; (void)l; (void)i; return no_service(); }
W(BOOL, EnumServicesStatusExW, HANDLE s, int lvl, DWORD type, DWORD state, void *b, DWORD n, DWORD *need, DWORD *count, DWORD *resume, const wchar16 *group) { (void)lvl; (void)type; (void)state; (void)b; (void)n; (void)resume; (void)group; if (!obj_get(s, H_TOKEN)) return 0; *need = 0; *count = 0; return 1; }
W(BOOL, StartServiceCtrlDispatcherW, const void *t) { (void)t; SETERR(1063); return 0; } // lance par l'utilisateur, pas par les services
W(BOOL, StartServiceCtrlDispatcherA, const void *t) { (void)t; SETERR(1063); return 0; }
W(HANDLE, RegisterServiceCtrlHandlerW, const wchar16 *n, void *f) { (void)n; (void)f; SETERR(1060); return NULL; }
W(HANDLE, RegisterServiceCtrlHandlerA, const char *n, void *f) { (void)n; (void)f; SETERR(1060); return NULL; }
W(HANDLE, RegisterServiceCtrlHandlerExW, const wchar16 *n, void *f, void *c) { (void)n; (void)f; (void)c; SETERR(1060); return NULL; }
W(BOOL, SetServiceStatus, HANDLE s, void *st) { (void)s; (void)st; return no_service(); }
// Traces ETW : personne n'ecoute.
W(DWORD, EventRegister, const void *id, void *cb, void *ctx, uint64_t *h) { (void)id; (void)cb; (void)ctx; *h = 1; return 0; }
W(DWORD, EventUnregister, uint64_t h) { (void)h; return 0; }
W(DWORD, EventWrite, uint64_t h, const void *d, DWORD n, void *data) { (void)h; (void)d; (void)n; (void)data; return 0; }
W(DWORD, EventWriteTransfer, uint64_t h, const void *d, const void *a, const void *r, DWORD n, void *data) { (void)h; (void)d; (void)a; (void)r; (void)n; (void)data; return 0; }
W(DWORD, EventSetInformation, uint64_t h, int c, void *i, DWORD n) { (void)h; (void)c; (void)i; (void)n; return 0; }
W(uint8_t, EventEnabled, uint64_t h, const void *d) { (void)h; (void)d; return 0; }
W(uint8_t, EventProviderEnabled, uint64_t h, uint8_t level, uint64_t key) { (void)h; (void)level; (void)key; return 0; }
