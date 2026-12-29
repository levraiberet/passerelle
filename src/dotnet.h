// Programmes .NET : detection et lancement par le moteur libre (dotnet.c).
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

enum { DN_AUCUN, DN_CADRE, DN_MODERNE, DN_REGROUPE }; // Framework (CLR), lanceur + DLL, fichier unique
typedef struct {
	int genre, majeur;
	bool fenetre, formulaires, wpf, bureau_windows, aspnet, autonome, ancien, natif, registre;
	char version[24], bits[8];
	const char *refus, *composant; // refus : NULL si on essaie ; composant : ce que le Magasin doit installer
} DotNet;
typedef struct { int genre, fd, fd_app; const uint8_t *f, *app; size_t n, na; char dll[4096], cfg[4096], config[65536]; } DotFichiers;

const char *dn_racine(void); // la racine .NET installee par le Magasin
bool dn_ouvre(const char *exe, DotFichiers *o); // faux : pas un programme .NET
void dn_lit(const DotFichiers *o, DotNet *d);
int dn_analyse(const char *exe, const DotFichiers *o);
int dn_execute(const DotFichiers *o, const char *exe, bool child, int argc, char **argv);
int dn_entre(const char *racine, const char *exe);
