// Base d'un paquet MSI (msibase.c) : fichier compose, chaines, tables, flux. Lecture seule sur le disque ;
// les lignes ajoutees ou changees restent en memoire.
#pragma once
#include "noyau.h"
typedef struct MsiDb MsiDb;
typedef struct { const char *name; uint16_t type; } MsiCol;
#define MSICOL_STRING 0x0800
#define MSICOL_NULLABLE 0x1000
#define MSICOL_KEY 0x2000
#define MSI_NULL ((intptr_t)INT32_MIN)
typedef struct MsiTable {
	const char *name;
	int ncols, nrows, room;
	MsiCol *cols;
	intptr_t *v; // nrows * ncols : chaine (NULL = vide), entier (MSI_NULL) ou 1 pour un flux present
	bool loaded, changed;
	struct MsiTable *next;
} MsiTable;
static inline bool msicol_binary(uint16_t t) { return (t & 0x0fff) == 0x0900; }
static inline bool msicol_text(uint16_t t) { return t & MSICOL_STRING && !msicol_binary(t); }

MsiDb *mdb_open(const char *lin);
MsiDb *mdb_memory(const void *f, size_t n); // projection que la base libere en se fermant
void mdb_close(MsiDb *db);
MsiTable *mdb_table(MsiDb *db, const char *name); // NULL si absente
int mdb_col(const MsiTable *t, const char *col);  // -1 si absente
const char *mdb_s(const MsiTable *t, int row, int col); // "" si vide ou hors table
intptr_t mdb_i(const MsiTable *t, int row, int col);    // MSI_NULL si vide ou hors table
const char *mdb_intern(MsiDb *db, const char *s);       // copie qui vit autant que la base
void mdb_stream_name(const MsiTable *t, int row, char *out, size_t n); // flux d'une colonne binaire
void mdb_row_insert(MsiTable *t, const intptr_t *cells);
void mdb_row_delete(MsiTable *t, int row);

typedef struct MsiStream MsiStream;
MsiStream *mdb_stream(MsiDb *db, const char *name);
uint64_t mst_size(const MsiStream *s);
int64_t mst_read(MsiStream *s, uint64_t off, void *b, uint32_t n);
void mst_close(MsiStream *s);

// Flux d'information (titre, plate-forme, code du paquet...) : type 2/3 entier, 30 chaine, 64 date.
int mdb_summary(MsiDb *db, int pid, int32_t *num, const char **str, uint64_t *ft);
