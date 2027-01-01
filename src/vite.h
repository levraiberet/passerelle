// Copies, recherches et comparaisons en SSE2, a poser dans la fonction appelante (always_inline).
// Une fonction WINAPI qui appelle la libc doit sauver xmm6 a xmm15 : ecrites ici, memcpy et strlen s'en passent.
#pragma once
#include <emmintrin.h>
#include <stddef.h>
#include <stdint.h>
#define VITE static inline __attribute__((always_inline))
extern uint8_t vite_rep; // 1 : « rep movsb » est rapide (ERMS), voir vite.c
#define LD(p) _mm_loadu_si128((const __m128i *)(p))
#define ST(p, v) _mm_storeu_si128((__m128i *)(p), v)
typedef uint64_t __attribute__((may_alias, aligned(1))) vu64;
typedef uint32_t __attribute__((may_alias, aligned(1))) vu32;
typedef uint16_t __attribute__((may_alias, aligned(1))) vu16;

VITE void *v_memmove(void *dst, const void *src, size_t n) { // zones qui se recouvrent admises
	uint8_t *d = dst;
	const uint8_t *s = src;
	if (n <= 16) {
		if (n >= 8) { uint64_t a = *(vu64 *)s, b = *(vu64 *)(s + n - 8); *(vu64 *)d = a; *(vu64 *)(d + n - 8) = b; }
		else if (n >= 4) { uint32_t a = *(vu32 *)s, b = *(vu32 *)(s + n - 4); *(vu32 *)d = a; *(vu32 *)(d + n - 4) = b; }
		else if (n) { uint8_t a = s[0], b = s[n / 2], c = s[n - 1]; d[0] = a; d[n / 2] = b; d[n - 1] = c; }
		return dst;
	}
	if (n <= 32) { __m128i a = LD(s), b = LD(s + n - 16); ST(d, a); ST(d + n - 16, b); return dst; }
	if (n >= 2048 && vite_rep && (size_t)(d - s) >= n && (size_t)(s - d) >= n) {
		void *di = d; const void *si = s; size_t c = n;
		__asm__ volatile("rep movsb" : "+D"(di), "+S"(si), "+c"(c) :: "memory");
		return dst;
	}
	if ((size_t)(d - s) >= n) { // vers l'avant : la fin est lue d'abord
		__m128i y = LD(s + n - 32), z = LD(s + n - 16);
		for (size_t i = 0; i < n - 32; i += 32) { __m128i a = LD(s + i), b = LD(s + i + 16); ST(d + i, a); ST(d + i + 16, b); }
		ST(d + n - 32, y); ST(d + n - 16, z);
	} else {
		__m128i y = LD(s), z = LD(s + 16);
		for (size_t i = n; i > 32; i -= 32) { __m128i a = LD(s + i - 32), b = LD(s + i - 16); ST(d + i - 32, a); ST(d + i - 16, b); }
		ST(d, y); ST(d + 16, z);
	}
	return dst;
}
VITE void *v_memset(void *dst, int c, size_t n) {
	uint8_t *d = dst;
	if (n < 16) {
		uint64_t v = (uint8_t)c * 0x0101010101010101ull;
		if (n >= 8) { *(vu64 *)d = v; *(vu64 *)(d + n - 8) = v; }
		else if (n >= 4) { *(vu32 *)d = v; *(vu32 *)(d + n - 4) = v; }
		else if (n) { d[0] = v; d[n / 2] = v; d[n - 1] = v; }
		return dst;
	}
	if (n >= 2048 && vite_rep) {
		void *di = d; size_t k = n;
		__asm__ volatile("rep stosb" : "+D"(di), "+c"(k) : "a"(c) : "memory");
		return dst;
	}
	__m128i v = _mm_set1_epi8((char)c);
	for (size_t i = 0; i + 16 < n; i += 16) ST(d + i, v);
	ST(d + n - 16, v);
	return dst;
}
// Lectures alignees sur 16 octets : jamais dans une page ou la chaine n'est pas.
VITE size_t v_strlen(const char *s) {
	const __m128i z = _mm_setzero_si128();
	const char *p = (const char *)((uintptr_t)s & ~(uintptr_t)15);
	unsigned m = (unsigned)_mm_movemask_epi8(_mm_cmpeq_epi8(_mm_load_si128((const __m128i *)p), z)) >> (s - p);
	if (m) return __builtin_ctz(m);
	do { p += 16; m = _mm_movemask_epi8(_mm_cmpeq_epi8(_mm_load_si128((const __m128i *)p), z)); } while (!m);
	return p - s + __builtin_ctz(m);
}
VITE size_t v_wcslen(const uint16_t *w) {
	const char *s = (const char *)w;
	if ((uintptr_t)s & 1) { size_t n = 0; while (((const vu16 *)w)[n]) n++; return n; }
	const __m128i z = _mm_setzero_si128();
	const char *p = (const char *)((uintptr_t)s & ~(uintptr_t)15);
	unsigned m = (unsigned)_mm_movemask_epi8(_mm_cmpeq_epi16(_mm_load_si128((const __m128i *)p), z)) >> (s - p);
	if (m) return __builtin_ctz(m) / 2;
	do { p += 16; m = _mm_movemask_epi8(_mm_cmpeq_epi16(_mm_load_si128((const __m128i *)p), z)); } while (!m);
	return (p - s + __builtin_ctz(m)) / 2;
}
VITE void *v_memchr(const void *b, int c, size_t n) {
	if (!n) return NULL;
	const __m128i v = _mm_set1_epi8((char)c);
	const char *s = b, *p = (const char *)((uintptr_t)s & ~(uintptr_t)15);
	size_t at = 0;
	unsigned m = (unsigned)_mm_movemask_epi8(_mm_cmpeq_epi8(_mm_load_si128((const __m128i *)p), v)) >> (s - p);
	if (!m) for (at = 16 - (s - p); at < n; at += 16) if ((m = _mm_movemask_epi8(_mm_cmpeq_epi8(_mm_load_si128((const __m128i *)(s + at)), v)))) break;
	if (!m) return NULL;
	at += __builtin_ctz(m);
	return at < n ? (void *)(s + at) : NULL;
}
VITE __m128i v_minus(__m128i x) { // A-Z vers a-z, le reste intact
	__m128i k = _mm_cmplt_epi8(_mm_add_epi8(x, _mm_set1_epi8((char)(128 - 'A'))), _mm_set1_epi8(-128 + 26));
	return _mm_add_epi8(x, _mm_and_si128(k, _mm_set1_epi8(32)));
}
VITE int v_low(int c) { return (unsigned)c - 'A' < 26 ? c + 32 : c; }
// Avance de 16 en 16 tant que les deux chaines sont egales et sans fin ; pres d'un bord de page, octet par octet.
VITE int v_compare(const char *a, const char *b, size_t n, int casse) {
	const __m128i z = _mm_setzero_si128();
	for (size_t i = 0; i < n;) {
		if (((uintptr_t)(a + i) & 4095) <= 4080 && ((uintptr_t)(b + i) & 4095) <= 4080) {
			__m128i x = LD(a + i), y = LD(b + i), fin = _mm_cmpeq_epi8(x, z);
			if (casse) { x = v_minus(x); y = v_minus(y); }
			unsigned m = (unsigned)_mm_movemask_epi8(_mm_andnot_si128(fin, _mm_cmpeq_epi8(x, y))) ^ 0xffff;
			if (!m) { i += 16; continue; }
			i += __builtin_ctz(m);
			if (i >= n) return 0;
			int p = (uint8_t)a[i], q = (uint8_t)b[i];
			return casse ? v_low(p) - v_low(q) : p - q;
		}
		int p = (uint8_t)a[i], q = (uint8_t)b[i];
		if (casse) { p = v_low(p); q = v_low(q); }
		if (p != q || !p) return p - q;
		i++;
	}
	return 0;
}
