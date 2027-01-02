// Copie et melange, une ligne a la fois : des boucles simples que le compilateur vectorise (SSE2/SSE4.1, AVX2 si MARCH le permet).
// Deux voies (rouge et bleu) tiennent dans un mot de 32 bits ; x / 255 arrondi, exact, sans division.
#include "raster.h"
#include <string.h>
#pragma GCC optimize("O3")

// x : deux voies de 16 bits, chacune <= 255 * 255 ; rend les deux x / 255 arrondis
static inline uint32_t deux255(uint32_t x) { x += 0x800080; return ((x + ((x >> 8) & 0xff00ff)) >> 8) & 0xff00ff; }
static inline uint32_t sature(uint32_t x) { return (x | (((x >> 8) & 0x10001) * 0xff)) & 0xff00ff; }

void rop_ligne(uint32_t *restrict d, const uint32_t *restrict s, int n, uint32_t rop, uint32_t pat, uint32_t cle) {
	if (cle != ~0u) { // TransparentBlt
		for (int i = 0; i < n; i++) d[i] = (s[i] & 0xffffff) == cle ? d[i] : s[i];
		return;
	}
#define BOUCLE(e) for (int i = 0; i < n; i++) d[i] = (e); return
	switch (rop) {
	case 0x000042: BOUCLE(0);
	case 0xff0062: BOUCLE(0xffffff);
	case 0xf00021: BOUCLE(pat);
	case 0x550009: BOUCLE(d[i] ^ 0xffffff);
	case 0x5a0049: BOUCLE(d[i] ^ pat);
	case 0xee0086: BOUCLE(d[i] | s[i]);
	case 0x8800c6: BOUCLE(d[i] & (s[i] | 0xff000000));
	case 0x660046: BOUCLE(d[i] ^ (s[i] & 0xffffff));
	case 0x330008: BOUCLE(~s[i]);
	case 0xbb0226: BOUCLE(d[i] | ~s[i]);
	default: memcpy(d, s, n * 4);
	}
}
void melange_ligne(uint32_t *restrict d, const uint32_t *restrict s, int n, int par_point, uint32_t force) {
	if (!par_point) { // s * force + d * (255 - force)
		uint32_t k = 255 - force;
		for (int i = 0; i < n; i++) {
			uint32_t c = s[i], o = d[i];
			uint32_t rb = deux255((c & 0xff00ff) * force + (o & 0xff00ff) * k), g = deux255((c >> 8 & 0xff) * force + (o >> 8 & 0xff) * k);
			d[i] = 0xff000000 | rb | g << 8;
		}
	} else if (force == 255) { // s + d * (255 - alpha)
		for (int i = 0; i < n; i++) {
			uint32_t c = s[i], o = d[i], k = 255 - (c >> 24);
			uint32_t rb = sature((c & 0xff00ff) + deux255((o & 0xff00ff) * k)), g = sature((c >> 8 & 0xff) + deux255((o >> 8 & 0xff) * k));
			d[i] = 0xff000000 | rb | g << 8;
		}
	} else { // la source d'abord affaiblie par force
		for (int i = 0; i < n; i++) {
			uint32_t c = s[i], o = d[i];
			uint32_t crb = deux255((c & 0xff00ff) * force), cag = deux255((c >> 8 & 0xff00ff) * force), k = 255 - (cag >> 16);
			uint32_t rb = sature(crb + deux255((o & 0xff00ff) * k)), g = sature((cag & 0xff) + deux255((o >> 8 & 0xff) * k));
			d[i] = 0xff000000 | rb | g << 8;
		}
	}
}
