// Permissions d'un programme Windows (droits.c) : choisies par l'utilisateur, sinon deduites de ce dont il se sert.
#pragma once
#include <stdbool.h>
enum { DROIT_RESEAU, DROIT_SON, DROIT_MANETTES, DROIT_TELECHARGEMENTS, DROIT_DOSSIER, NDROITS };
// Entre tout et rien : bits ajoutes a ceux des droits retires.
enum { COUPE_INTERNET_SEUL = 1 << 16, COUPE_LOCAL_SEUL = 1 << 17, COUPE_LECTURE = 1 << 18 };
unsigned droits_coupes(const char *exe);       // un bit par droit retire
bool droits_option(const char *option);        // --no-network, --no-sound... : pour ce lancement seulement
void bac_coupe(unsigned coupes);              // avant bac_enferme (bac.c)
int droits_dit(const char *exe);               // passerelle --permissions : une ligne par droit (nom, choix, effet, raison)
int droits_regle(const char *exe, const char *regle); // passerelle --permission network=on|internet|local|off|auto
