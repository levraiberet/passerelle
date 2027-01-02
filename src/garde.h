// Gardien d'un programme enferme (garde.c) : connexions verifiees une a une, et fichiers sans espaces de noms (Landlock).
#pragma once
#include <netdb.h>
#include <stdbool.h>
#include <sys/types.h>
enum { PORTEE_TOUT, PORTEE_INTERNET, PORTEE_LOCAL };
int landlock_version(void);                      // 0 : absent
int landlock_fichiers(const char *const *lire, const char *const *ecrire); // listes finies par NULL
void landlock_portee(void);                      // prises abstraites du systeme (X11...) hors d'atteinte ; sans effet avant Linux 6.12
// Cree le processus garde ; revient dans le programme. Le parent surveille puis rend le code de sortie : il ne revient pas.
// 0, ou -1 si ce systeme ne le permet pas : le programme continue, mais aucune connexion ne peut etre verifiee.
int garde_lance(int portee, void (*fin)(int etat));
int garde_donne(int ecoute);                     // dans le programme, une fois le filtre pose : confie l'ecoute au gardien
// Noms de machines : par le gardien quand le programme n'a pas le droit a UDP.
int noms_cherche(const char *node, const char *service, const struct addrinfo *hint, struct addrinfo **r);
void noms_libere(struct addrinfo *r);
int noms_envoie(const unsigned char *q, int n, unsigned char *a, int cap); // comme res_send
