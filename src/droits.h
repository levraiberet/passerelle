// Permissions d'un programme Windows (droits.c) : choisies par l'utilisateur, sinon deduites de ce dont il se sert.
#pragma once
#include <stdbool.h>
enum { DROIT_RESEAU, DROIT_SON, DROIT_MANETTES, DROIT_TELECHARGEMENTS, NDROITS };
unsigned droits_coupes(const char *exe);       // un bit par droit retire
bool droits_option(const char *option);        // --no-network, --no-sound... : pour ce lancement seulement
void bac_coupe(unsigned coupes);              // avant bac_enferme (bac.c)
int droits_dit(const char *exe);               // passerelle --permissions : une ligne par droit (nom, choix, effet, raison)
int droits_regle(const char *exe, const char *regle); // passerelle --permission network=on|off|auto
