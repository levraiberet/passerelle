// Les boucles chaudes du dessin (gfx.c) : une version SIMD (SSE4.1, AVX2 si le processeur l'a) et une version C de
// reference (suffixe _c), identiques a l'octet pres (bancs/essai-boucles.c).
#pragma once
#include <stdint.h>

// Melange : d vers c, a de 0 a 256 ; l'octet de poids fort du resultat est nul.
static inline uint32_t mix(uint32_t d, uint32_t c, uint32_t a) {
	uint32_t rb = ((d & 0xff00ff) * (256 - a) + (c & 0xff00ff) * a) >> 8;
	uint32_t g = ((d & 0xff00) * (256 - a) + (c & 0xff00) * a) >> 8;
	return (rb & 0xff00ff) | (g & 0xff00);
}
void b_voile(uint32_t *p, int n, uint32_t c, uint32_t a);                  // p[i] = mix(p[i], c, a)
void b_fondu(uint32_t *d, const uint32_t *f, int n, uint32_t a);           // d[i] = mix(d[i], f[i], a)
void b_pose(uint32_t *d, const uint32_t *f, int n);                        // alpha premultiplie
void b_ombre(uint32_t *p, const uint16_t *w, int n);                         // p[i] = mix(p[i], noir, w[i])
void b_encre(uint32_t *p, const uint8_t *m, int n, uint32_t c, uint32_t ca); // couverture d'un glyphe, opacite ca (0 a 256)
// Fond d'ecran : une ligne agrandie deux fois (sommes de deux lignes, 4 valeurs par point, la 4e nulle), puis le grain.
void b_fond_somme(uint16_t *s, const uint8_t *a, const uint8_t *b, int i0, int i1); // demi-points i0 a i1 - 1
void b_fond(uint32_t *o, const uint16_t *s, int x, int end, uint32_t hy);
// 8 points d'un carre du verre (x = 4 modulo 8) : gauche et droite melanges selon la position (0, 32... 224 sur 256).
void b_verre(uint32_t *p, uint32_t gauche, uint32_t droite);

void b_voile_c(uint32_t *p, int n, uint32_t c, uint32_t a);
void b_fondu_c(uint32_t *d, const uint32_t *f, int n, uint32_t a);
void b_pose_c(uint32_t *d, const uint32_t *f, int n);
void b_ombre_c(uint32_t *p, const uint16_t *w, int n);
void b_encre_c(uint32_t *p, const uint8_t *m, int n, uint32_t c, uint32_t ca);
void b_fond_somme_c(uint16_t *s, const uint8_t *a, const uint8_t *b, int i0, int i1);
void b_fond_c(uint32_t *o, const uint16_t *s, int x, int end, uint32_t hy);
void b_verre_c(uint32_t *p, uint32_t gauche, uint32_t droite);
void b_sans_avx2(void); // essais : la voie du profil general
// Recopie f dans d et dit ce qui a change : par blocs de 16 points, [*a, *b[ (b = 0 : rien). Ce qui est identique n'est pas ecrit.
void b_recopie(uint32_t *d, const uint32_t *f, int n, int *a, int *b);
void b_recopie_c(uint32_t *d, const uint32_t *f, int n, int *a, int *b);
uint64_t b_empreinte(const uint32_t *p, int n); // jusqu'a 64 points ; ne se compare qu'au sein du meme processus
