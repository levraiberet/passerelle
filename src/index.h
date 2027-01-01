// Index des fonctions Windows, calcule a la compilation (outils/index.c) et lu au chargement (pe.c).
#pragma once
#include <stdint.h>
#define INDEX 32768 // cases : bits bas = numero + 1 dans « winfn », bits hauts = ceux du hachage
static inline uint32_t nom_hache(const char *s) {
	uint32_t h = 2166136261u;
	for (; *s; s++) h = (h ^ (uint8_t)*s) * 16777619u;
	return h ^ h >> 15;
}
