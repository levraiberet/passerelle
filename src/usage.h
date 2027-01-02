// Ce dont un programme se sert, d'apres les noms ecrits dans son fichier et dans les DLL livrees avec lui (usage.c).
#pragma once
// LANCE : peut lancer un autre programme. INCONNU : compresse, trop gros ou a morceaux ailleurs, on ne peut rien en dire.
enum { USAGE_3D = 1, USAGE_SON = 2, USAGE_RESEAU = 4, USAGE_LANCE = 8, USAGE_TOUT = 15, USAGE_INCONNU = 16 };
int usage_programme(const char *exe); // lu une seule fois par lancement
