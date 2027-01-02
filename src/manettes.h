// Manettes (evdev) : etat commun a XInput, winmm (joy*) et DirectInput.
#pragma once
#include <stdbool.h>
#include <stdint.h>
typedef struct {
	bool la;                       // branchee
	uint16_t boutons;              // masque XInput (croix comprise)
	uint8_t lt, rt;
	int16_t lx, ly, rx, ry;        // convention XInput : haut positif
	uint32_t paquet;               // change a chaque nouvel etat
	uint16_t vendeur, produit;
	char nom[64];
} Manette;
#define MANETTES 4
const Manette *manette(int i);     // met a jour puis rend l'etat ; NULL si hors limites
bool manette_vibre(int i, uint16_t fort, uint16_t faible);
void manettes_envoyer(int prise);  // cote courtier
