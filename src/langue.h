// Les langues connues de setlocale et de std::locale : nombres, monnaie et dates comme Windows. Textes en UTF-8, la page de
// codes de la passerelle.
#pragma once
#include <stdint.h>
#include <stddef.h>
typedef struct Langue {
	char dec;                       // point decimal
	const char *mil;                // separateur de milliers (vide : aucun) ; en francais un espace pour « char »
	uint16_t wmil;                  // et U+202F pour « wchar_t »
	const char *symbole, *code_monnaie, *negatif;
	char frac, chiffres[8];         // localeconv : int_frac_digits, frac_digits, p_cs_precedes... n_sign_posn
	const char *jours[14], *mois[24], *am, *pm; // abreges puis complets
	const char *court, *longue, *heure;         // formats de %x, %#x et %X
} Langue;
extern const Langue langue_c;
const char *langue_systeme(void); // « fr-FR »... d apres LC_ALL, LC_MESSAGES, LANG
const Langue *langue_trouver(const char *nom, char *canon, size_t n); // NULL : nom inconnu
typedef struct { int sec, min, hour, mday, mon, year, wday, yday, isdst; } LTm;
size_t langue_date(const Langue *l, char *d, size_t n, const char *fmt, const LTm *t); // strftime de Microsoft
const Langue *crt_nombres(void);                                                     // LC_NUMERIC en cours (crt.c)
char *crt_setlocale(int categorie, const char *nom);                                 // setlocale (crt.c)
