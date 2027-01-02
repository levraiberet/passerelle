// Boucles chaudes du dessin, voir gfx_boucles.h. Les melanges travaillent sur des voies de 16 bits (un canal par voie :
// d * (256 - a) + c * a tient dans 65280), donc sans elargir : 8 points d'un coup avec AVX2, 4 sans.
#ifndef __SSE4_1__ // le profil general est x86-64-v2 ; la variante ASan du moteur compile sans -march
#pragma GCC target("sse4.1")
#endif
#include "gfx_boucles.h"
#include <immintrin.h>
#include <stdbool.h>
#include <string.h>

// --- versions C de reference ---------------------------------------------------------------------
void b_voile_c(uint32_t *p, int n, uint32_t c, uint32_t a) { for (int i = 0; i < n; i++) p[i] = mix(p[i], c, a); }
void b_fondu_c(uint32_t *d, const uint32_t *f, int n, uint32_t a) { for (int i = 0; i < n; i++) d[i] = mix(d[i], f[i], a); }
void b_pose_c(uint32_t *d, const uint32_t *f, int n) {
	for (int i = 0; i < n; i++) {
		uint32_t c = f[i], a = c >> 24;
		if (a == 255) d[i] = c;
		else if (c) {
			a = 256 - a;
			uint32_t rb = (c & 0xff00ff) + (((d[i] & 0xff00ff) * a >> 8) & 0xff00ff), g = (c & 0xff00) + (((d[i] & 0xff00) * a >> 8) & 0xff00);
			d[i] = (rb & 0xff00ff) | (g & 0xff00);
		}
	}
}
void b_ombre_c(uint32_t *p, const uint16_t *w, int n) { for (int i = 0; i < n; i++) p[i] = mix(p[i], 0, w[i]); }
void b_encre_c(uint32_t *p, const uint8_t *m, int n, uint32_t c, uint32_t ca) {
	for (int i = 0; i < n; i++) if (m[i]) p[i] = mix(p[i], c, (m[i] + (m[i] >> 7)) * ca >> 8);
}
void b_fond_somme_c(uint16_t *s, const uint8_t *a, const uint8_t *b, int i0, int i1) {
	for (int i = i0; i < i1; i++) for (int k = 0; k < 4; k++) {
		int p = k < 3 ? a[i * 3 + k] + b[i * 3 + k] : 0, q = k < 3 ? a[i * 3 + 3 + k] + b[i * 3 + 3 + k] : 0;
		s[i * 8 + k] = 2 * p; s[i * 8 + 4 + k] = p + q;
	}
}
void b_fond_c(uint32_t *o, const uint16_t *s, int x, int end, uint32_t hy) {
	for (; x < end; x++) {
		uint32_t n = x * 374761393u + hy;
		n = (n ^ n >> 13) * 1274126177u; n ^= n >> 16;
		int g = (int)(n & 3) - (int)(n >> 2 & 3) + 1 + (int)(n >> 8 & 3); // grain, surtout pres de 0
		int c0 = (s[x * 4] + g) >> 2, c1 = (s[x * 4 + 1] + g) >> 2, c2 = (s[x * 4 + 2] + g) >> 2;
		c0 = c0 < 0 ? 0 : c0 > 255 ? 255 : c0; c1 = c1 < 0 ? 0 : c1 > 255 ? 255 : c1; c2 = c2 < 0 ? 0 : c2 > 255 ? 255 : c2;
		o[x] = c0 | c1 << 8 | c2 << 16;
	}
}
void b_verre_c(uint32_t *p, uint32_t g, uint32_t d) { for (int i = 0; i < 8; i++) p[i] = mix(g, d, 32 * i); }

// --- SIMD ------------------------------------------------------------------------------------------
static bool avx2;
__attribute__((constructor)) static void choisir(void) { __builtin_cpu_init(); avx2 = __builtin_cpu_supports("avx2"); }
void b_sans_avx2(void) { avx2 = false; }

typedef uint32_t u32x8 __attribute__((vector_size(32)));
typedef uint16_t u16x16 __attribute__((vector_size(32)));
typedef uint32_t u32x4 __attribute__((vector_size(16)));
typedef uint16_t u16x8 __attribute__((vector_size(16)));
#define TOUT static inline __attribute__((always_inline))
#define LIT(v, p) memcpy(&(v), (p), sizeof(v))
#define ECRIT(p, v) memcpy((p), &(v), sizeof(v))
// mix() sur un vecteur : w = le poids de c, le meme dans les deux voies de 16 bits de chaque point.
#define MELANGE(T32, T16, d, c, w) __extension__({ \
	T16 w_ = (T16)(w), i_ = 256 - w_; \
	T16 rb_ = ((T16)((d) & 0x00ff00ff) * i_ + (T16)((c) & 0x00ff00ff) * w_) >> 8; \
	T16 g_ = ((T16)(((d) >> 8) & 0xff) * i_ + (T16)(((c) >> 8) & 0xff) * w_) >> 8; \
	(T32)rb_ | (((T32)g_ & 0xff) << 8); })

TOUT void voile(uint32_t *p, int n, uint32_t c, uint32_t a) {
	u32x8 vc = {c, c, c, c, c, c, c, c}, va = (u32x8){a, a, a, a, a, a, a, a} * 0x10001;
	int i = 0;
	for (; i + 8 <= n; i += 8) { u32x8 d; LIT(d, p + i); d = MELANGE(u32x8, u16x16, d, vc, va); ECRIT(p + i, d); }
	for (; i < n; i++) p[i] = mix(p[i], c, a);
}
TOUT void fondu(uint32_t *d, const uint32_t *f, int n, uint32_t a) {
	u32x8 va = (u32x8){a, a, a, a, a, a, a, a} * 0x10001;
	int i = 0;
	for (; i + 8 <= n; i += 8) { u32x8 x, c; LIT(x, d + i); LIT(c, f + i); x = MELANGE(u32x8, u16x16, x, c, va); ECRIT(d + i, x); }
	for (; i < n; i++) d[i] = mix(d[i], f[i], a);
}
TOUT void pose(uint32_t *d, const uint32_t *f, int n) {
	int i = 0;
	for (; i + 8 <= n; i += 8) {
		u32x8 c, x; LIT(c, f + i); LIT(x, d + i);
		u32x8 a = c >> 24;
		u16x16 ia = (u16x16)((256 - a) * 0x10001);
		u16x16 prb = ((u16x16)(x & 0x00ff00ff) * ia) >> 8, pg = ((u16x16)((x >> 8) & 0xff) * ia) >> 8;
		u32x8 rb = (c & 0x00ff00ff) + (u32x8)prb, g = (c & 0xff00) + (((u32x8)pg & 0xff) << 8);
		u32x8 m = (rb & 0x00ff00ff) | (g & 0xff00);
		u32x8 plein = (u32x8)(a == 255), vide = (u32x8)(c == 0); // opaque : tel quel (alpha compris) ; nul : inchange
		m = (c & plein) | (x & vide) | (m & ~(plein | vide));
		ECRIT(d + i, m);
	}
	b_pose_c(d + i, f + i, n - i);
}
__attribute__((target("avx2"))) static void voile_avx2(uint32_t *p, int n, uint32_t c, uint32_t a) { voile(p, n, c, a); }
__attribute__((target("avx2"))) static void fondu_avx2(uint32_t *d, const uint32_t *f, int n, uint32_t a) { fondu(d, f, n, a); }
__attribute__((target("avx2"))) static void pose_avx2(uint32_t *d, const uint32_t *f, int n) { pose(d, f, n); }
void b_voile(uint32_t *p, int n, uint32_t c, uint32_t a) { if (avx2) voile_avx2(p, n, c, a); else voile(p, n, c, a); }
void b_fondu(uint32_t *d, const uint32_t *f, int n, uint32_t a) { if (avx2) fondu_avx2(d, f, n, a); else fondu(d, f, n, a); }
void b_pose(uint32_t *d, const uint32_t *f, int n) { if (avx2) pose_avx2(d, f, n); else pose(d, f, n); }

// Bords d'ombre : un poids par point, quelques dizaines au plus.
void b_ombre(uint32_t *p, const uint16_t *w, int n) {
	int i = 0;
	for (; i + 4 <= n; i += 4) {
		u32x4 x, v = (u32x4)_mm_cvtepu16_epi32(_mm_loadl_epi64((const void *)(w + i))), noir = {0};
		LIT(x, p + i);
		x = MELANGE(u32x4, u16x8, x, noir, v * 0x10001);
		ECRIT(p + i, x);
	}
	for (; i < n; i++) p[i] = mix(p[i], 0, w[i]);
}
// Les lignes d'un glyphe sont courtes : vecteurs de 4 points.
void b_encre(uint32_t *p, const uint8_t *m, int n, uint32_t c, uint32_t ca) {
	u32x4 vc = {c, c, c, c};
	int i = 0;
	for (; i + 4 <= n; i += 4) {
		uint32_t quatre; LIT(quatre, m + i);
		if (!quatre) continue;
		u32x4 a = (u32x4)_mm_cvtepu8_epi32(_mm_cvtsi32_si128(quatre)), x;
		LIT(x, p + i);
		u32x4 w = ((a + (a >> 7)) * ca) >> 8;
		u32x4 r = MELANGE(u32x4, u16x8, x, vc, w * 0x10001), nul = (u32x4)(a == 0);
		r = (x & nul) | (r & ~nul);
		ECRIT(p + i, r);
	}
	for (; i < n; i++) if (m[i]) p[i] = mix(p[i], c, (m[i] + (m[i] >> 7)) * ca >> 8);
}

// Somme de deux lignes : a[i] + b[i] sur 16 bits par point, puis (2p, p + q) pour les deux points de l'ecran.
static inline __m128i point(const uint8_t *a, const uint8_t *b) { // 3 octets seulement : rien n'est lu au-dela
	__m128i x = _mm_cvtsi32_si128(a[0] | a[1] << 8 | a[2] << 16), y = _mm_cvtsi32_si128(b[0] | b[1] << 8 | b[2] << 16);
	return _mm_add_epi16(_mm_cvtepu8_epi16(x), _mm_cvtepu8_epi16(y));
}
void b_fond_somme(uint16_t *s, const uint8_t *a, const uint8_t *b, int i0, int i1) {
	int i = i0;
	if (i >= i1) return;
	const __m128i trois = _mm_setr_epi8(0, 1, 2, -1, 3, 4, 5, -1, 6, 7, 8, -1, 9, 10, 11, -1), z = _mm_setzero_si128();
	// par 4 tant que 16 octets restent dans les points utiles (i1 lui-meme est lu)
	for (; i + 4 <= i1 && i * 3 + 19 <= i1 * 3 + 3; i += 4) {
		__m128i xa = _mm_shuffle_epi8(_mm_loadu_si128((const void *)(a + i * 3)), trois), xb = _mm_shuffle_epi8(_mm_loadu_si128((const void *)(b + i * 3)), trois);
		__m128i ya = _mm_shuffle_epi8(_mm_loadu_si128((const void *)(a + i * 3 + 3)), trois), yb = _mm_shuffle_epi8(_mm_loadu_si128((const void *)(b + i * 3 + 3)), trois);
		for (int h = 0; h < 2; h++) {
			__m128i p = h ? _mm_add_epi16(_mm_unpackhi_epi8(xa, z), _mm_unpackhi_epi8(xb, z)) : _mm_add_epi16(_mm_unpacklo_epi8(xa, z), _mm_unpacklo_epi8(xb, z));
			__m128i q = h ? _mm_add_epi16(_mm_unpackhi_epi8(ya, z), _mm_unpackhi_epi8(yb, z)) : _mm_add_epi16(_mm_unpacklo_epi8(ya, z), _mm_unpacklo_epi8(yb, z));
			__m128i pp = _mm_add_epi16(p, p), pq = _mm_add_epi16(p, q);
			_mm_storeu_si128((void *)(s + i * 8 + h * 16), _mm_unpacklo_epi64(pp, pq));
			_mm_storeu_si128((void *)(s + i * 8 + h * 16 + 8), _mm_unpackhi_epi64(pp, pq));
		}
	}
	for (; i < i1; i++) {
		__m128i p = point(a + i * 3, b + i * 3), q = point(a + i * 3 + 3, b + i * 3 + 3);
		_mm_storeu_si128((void *)(s + i * 8), _mm_unpacklo_epi64(_mm_add_epi16(p, p), _mm_add_epi16(p, q)));
	}
}

// Grain : le meme calcul qu'en C ; packus borne a 0..255 comme le faisaient les comparaisons.
static void fond_sse(uint32_t *o, const uint16_t *s, int x, int end, uint32_t hy) {
	const __m128i k1 = _mm_set1_epi32(374761393), k2 = _mm_set1_epi32(1274126177), trois = _mm_set1_epi32(3), un = _mm_set1_epi32(1);
	__m128i vx = _mm_add_epi32(_mm_set1_epi32(x), _mm_setr_epi32(0, 1, 2, 3));
	for (; x + 4 <= end; x += 4, vx = _mm_add_epi32(vx, _mm_set1_epi32(4))) {
		__m128i n = _mm_add_epi32(_mm_mullo_epi32(vx, k1), _mm_set1_epi32(hy));
		n = _mm_mullo_epi32(_mm_xor_si128(n, _mm_srli_epi32(n, 13)), k2);
		n = _mm_xor_si128(n, _mm_srli_epi32(n, 16));
		__m128i g = _mm_add_epi32(_mm_add_epi32(_mm_sub_epi32(_mm_and_si128(n, trois), _mm_and_si128(_mm_srli_epi32(n, 2), trois)), un), _mm_and_si128(_mm_srli_epi32(n, 8), trois));
		g = _mm_or_si128(_mm_and_si128(g, _mm_set1_epi32(0xffff)), _mm_slli_epi32(g, 16));
		__m128i a = _mm_srai_epi16(_mm_add_epi16(_mm_loadu_si128((const void *)(s + x * 4)), _mm_unpacklo_epi32(g, g)), 2);
		__m128i b = _mm_srai_epi16(_mm_add_epi16(_mm_loadu_si128((const void *)(s + x * 4 + 8)), _mm_unpackhi_epi32(g, g)), 2);
		_mm_storeu_si128((void *)(o + x), _mm_and_si128(_mm_packus_epi16(a, b), _mm_set1_epi32(0xffffff)));
	}
	b_fond_c(o, s, x, end, hy);
}
__attribute__((target("avx2"))) static void fond_avx2(uint32_t *o, const uint16_t *s, int x, int end, uint32_t hy) {
	const __m256i k1 = _mm256_set1_epi32(374761393), k2 = _mm256_set1_epi32(1274126177), trois = _mm256_set1_epi32(3), un = _mm256_set1_epi32(1);
	const __m256i range = _mm256_setr_epi32(0, 1, 4, 5, 2, 3, 6, 7);
	__m256i vx = _mm256_add_epi32(_mm256_set1_epi32(x), _mm256_setr_epi32(0, 1, 2, 3, 4, 5, 6, 7));
	for (; x + 8 <= end; x += 8, vx = _mm256_add_epi32(vx, _mm256_set1_epi32(8))) {
		__m256i n = _mm256_add_epi32(_mm256_mullo_epi32(vx, k1), _mm256_set1_epi32(hy));
		n = _mm256_mullo_epi32(_mm256_xor_si256(n, _mm256_srli_epi32(n, 13)), k2);
		n = _mm256_xor_si256(n, _mm256_srli_epi32(n, 16));
		__m256i g = _mm256_add_epi32(_mm256_add_epi32(_mm256_sub_epi32(_mm256_and_si256(n, trois), _mm256_and_si256(_mm256_srli_epi32(n, 2), trois)), un), _mm256_and_si256(_mm256_srli_epi32(n, 8), trois));
		g = _mm256_or_si256(_mm256_and_si256(g, _mm256_set1_epi32(0xffff)), _mm256_slli_epi32(g, 16));
		g = _mm256_permutevar8x32_epi32(g, range);
		__m256i a = _mm256_srai_epi16(_mm256_add_epi16(_mm256_loadu_si256((const void *)(s + x * 4)), _mm256_unpacklo_epi32(g, g)), 2);
		__m256i b = _mm256_srai_epi16(_mm256_add_epi16(_mm256_loadu_si256((const void *)(s + x * 4 + 16)), _mm256_unpackhi_epi32(g, g)), 2);
		__m256i r = _mm256_permute4x64_epi64(_mm256_packus_epi16(a, b), 0xd8);
		_mm256_storeu_si256((void *)(o + x), _mm256_and_si256(r, _mm256_set1_epi32(0xffffff)));
	}
	b_fond_c(o, s, x, end, hy);
}
void b_fond(uint32_t *o, const uint16_t *s, int x, int end, uint32_t hy) { if (avx2) fond_avx2(o, s, x, end, hy); else fond_sse(o, s, x, end, hy); }

TOUT void verre(uint32_t *p, uint32_t g, uint32_t d) {
	u32x8 vg = {g, g, g, g, g, g, g, g}, vd = {d, d, d, d, d, d, d, d}, w = {0, 32, 64, 96, 128, 160, 192, 224};
	u32x8 r = MELANGE(u32x8, u16x16, vg, vd, w * 0x10001);
	ECRIT(p, r);
}
__attribute__((target("avx2"))) static void verre_avx2(uint32_t *p, uint32_t g, uint32_t d) { verre(p, g, d); }
void b_verre(uint32_t *p, uint32_t g, uint32_t d) { if (avx2) verre_avx2(p, g, d); else verre(p, g, d); }

// --- images recues des applications ------------------------------------------------------------------
TOUT void note(int i, int n, int *a, int *b) { if (!*b) *a = i; *b = i + 16 < n ? i + 16 : n; }
TOUT void reste(uint32_t *d, const uint32_t *f, int i, int n, int *a, int *b) {
	if (i < n && memcmp(d + i, f + i, (size_t)(n - i) * 4)) { memcpy(d + i, f + i, (size_t)(n - i) * 4); note(i, n, a, b); }
}
void b_recopie_c(uint32_t *d, const uint32_t *f, int n, int *a, int *b) {
	*a = *b = 0;
	for (int i = 0; i < n; i += 16) {
		int k = n - i < 16 ? n - i : 16;
		if (memcmp(d + i, f + i, (size_t)k * 4)) { memcpy(d + i, f + i, (size_t)k * 4); note(i, n, a, b); }
	}
}
__attribute__((target("avx2"))) static void recopie_avx2(uint32_t *d, const uint32_t *f, int n, int *a, int *b) {
	int i = 0;
	for (; i + 16 <= n; i += 16) {
		__m256i x = _mm256_loadu_si256((const void *)(f + i)), y = _mm256_loadu_si256((const void *)(f + i + 8));
		__m256i e = _mm256_or_si256(_mm256_xor_si256(x, _mm256_loadu_si256((const void *)(d + i))), _mm256_xor_si256(y, _mm256_loadu_si256((const void *)(d + i + 8))));
		if (_mm256_testz_si256(e, e)) continue;
		_mm256_storeu_si256((void *)(d + i), x); _mm256_storeu_si256((void *)(d + i + 8), y);
		note(i, n, a, b);
	}
	reste(d, f, i, n, a, b);
}
static void recopie_sse(uint32_t *d, const uint32_t *f, int n, int *a, int *b) {
	int i = 0;
	for (; i + 16 <= n; i += 16) {
		__m128i x[4], e = _mm_setzero_si128();
		for (int k = 0; k < 4; k++) { x[k] = _mm_loadu_si128((const void *)(f + i + 4 * k)); e = _mm_or_si128(e, _mm_xor_si128(x[k], _mm_loadu_si128((const void *)(d + i + 4 * k)))); }
		if (_mm_testz_si128(e, e)) continue;
		for (int k = 0; k < 4; k++) _mm_storeu_si128((void *)(d + i + 4 * k), x[k]);
		note(i, n, a, b);
	}
	reste(d, f, i, n, a, b);
}
void b_recopie(uint32_t *d, const uint32_t *f, int n, int *a, int *b) {
	*a = *b = 0;
	if (avx2) recopie_avx2(d, f, n, a, b); else recopie_sse(d, f, n, a, b);
}

// Un tour d'AES par bloc de 16 octets, sur quatre etats : chaque tour est une bijection, un seul bloc different change
// donc toujours l'etat. Sans cette instruction, l'ancien calcul, deux points a la fois.
static uint64_t empreinte_c(const uint32_t *p, int n) {
	uint64_t h = 1469598103934665603ull, v;
	for (int i = 0; i + 1 < n; i += 2) { memcpy(&v, p + i, 8); h = (h ^ v) * 0x9e3779b97f4a7c15ull; h ^= h >> 29; }
	if (n & 1) { h = (h ^ p[n - 1]) * 0x9e3779b97f4a7c15ull; h ^= h >> 29; }
	return h;
}
__attribute__((target("aes,sse4.1"))) static uint64_t empreinte_aes(const uint32_t *p, int n) {
	uint32_t t[64];
	if (n < 64) { memset(t, 0, sizeof t); memcpy(t, p, (size_t)n * 4); t[63] ^= (uint32_t)n; p = t; }
	const __m128i k = _mm_set_epi64x(0x243f6a8885a308d3, 0x13198a2e03707344);
	__m128i a = k, b = _mm_set1_epi32(0x299f31d0), c = _mm_set1_epi32(0x082efa98), d = _mm_set1_epi32(0x452821e6);
	const __m128i *v = (const void *)p;
	for (int i = 0; i < 16; i += 4) {
		a = _mm_aesenc_si128(_mm_xor_si128(a, _mm_loadu_si128(v + i)), k); b = _mm_aesenc_si128(_mm_xor_si128(b, _mm_loadu_si128(v + i + 1)), k);
		c = _mm_aesenc_si128(_mm_xor_si128(c, _mm_loadu_si128(v + i + 2)), k); d = _mm_aesenc_si128(_mm_xor_si128(d, _mm_loadu_si128(v + i + 3)), k);
	}
	a = _mm_aesenc_si128(_mm_aesenc_si128(a, b), k); c = _mm_aesenc_si128(_mm_aesenc_si128(c, d), k);
	a = _mm_aesenc_si128(_mm_aesenc_si128(_mm_aesenc_si128(a, c), k), k);
	uint64_t r[2]; memcpy(r, &a, 16); // et non _mm_cvtsi128_si64, absent en 32 bits
	return r[0] ^ r[1];
}
uint64_t b_empreinte(const uint32_t *p, int n) {
	static int aes = -1;
	if (aes < 0) aes = __builtin_cpu_supports("aes") != 0;
	return aes ? empreinte_aes(p, n) : empreinte_c(p, n);
}
