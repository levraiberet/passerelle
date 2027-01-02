// Noyaux de copie et de melange d'une ligne de points (raster.c).
#pragma once
#include <stdint.h>
// rop sur 24 bits, comme BitBlt ; « pat » : couleur de la brosse ; « cle » != ~0 : couleur transparente
void rop_ligne(uint32_t *d, const uint32_t *s, int n, uint32_t rop, uint32_t pat, uint32_t cle);
// AlphaBlend : par_point, alpha de la source (premultipliee) ; force : SourceConstantAlpha (0 a 255)
void melange_ligne(uint32_t *d, const uint32_t *s, int n, int par_point, uint32_t force);
