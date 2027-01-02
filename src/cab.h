// Cabinets (.cab) : ce que cab.c offre au reste (cabinet.dll, msiexec, setupapi, expand).
#pragma once
#include "noyau.h"
typedef struct { const char *name; uint32_t size; uint16_t date, time, attribs, folder; } CabFile; // nom en UTF-8
typedef struct { void *h; int64_t (*read)(void *h, uint64_t off, void *b, uint32_t n); void (*close)(void *h); } CabIn;
typedef struct { uint32_t size; uint16_t folders, files, set, index, flags; char prev[256], prevdisk[256], next[256], nextdisk[256]; } CabInfo;
typedef struct CabJob CabJob;
struct CabJob {
	void *ctx;
	bool (*open)(CabJob *j, const char *name, const char *disk, const CabInfo *from, CabIn *in); // from : NULL pour le premier
	void (*info)(CabJob *j, const CabInfo *i);
	int (*file)(CabJob *j, const CabFile *f);     // < 0 : tout arreter, 0 : passer, 1 : extraire
	bool (*partial)(CabJob *j, const CabFile *f); // fichier commence dans le cabinet precedent ; facultatif
	bool (*write)(CabJob *j, const void *d, uint32_t n);
	bool (*done)(CabJob *j, const CabFile *f, bool ok);
	bool all; // continuer avec les cabinets suivants
};
// Codes d'erreur de FDI (fdi.h)
enum { CABE_OK, CABE_NOTFOUND, CABE_NOTCAB, CABE_VERSION, CABE_CORRUPT, CABE_ALLOC, CABE_COMPR, CABE_MDI, CABE_TARGET, CABE_RESERVE, CABE_WRONG, CABE_ABORT };
int cab_run(CabJob *j, const char *first);
bool cab_probe(const CabIn *in, CabInfo *i);
bool cab_open_file(const char *lin, CabIn *in); // un cabinet pose sur le disque
// Chemin relatif venu d'un fichier non fiable : ni « .. », ni lecteur, ni racine. Rend faux s'il est refuse.
bool chemin_sur(const char *name, char *out, size_t n);
void cab_mkparents(char *lin);
