// Noms de fichiers sans distinction de casse, comme sous Windows (casse.c).
#pragma once
#include <stdbool.h>
#include <sys/stat.h>
// Corrige sur place la casse des morceaux de p qui n'existent pas tels quels ; rend true si p a change.
// absent : l'appelant sait deja que rien n'existe a ce nom.
bool casse_disque(char *p, bool absent);
