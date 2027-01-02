// Interieur du tas des programmes (noyau.c), partage avec tas_rend.c qui rend les pages libres au noyau.
#pragma once
#include <sched.h>
#include "noyau.h"
typedef struct { uint64_t size, magic; } Head;
enum { CLASSES = 85, PETIT = 32768, ZONE = 256 << 10 };
static inline unsigned classe(size_t n) { // par 16 octets jusqu'a 1 Kio, puis quatre tailles par puissance de deux
	if (n <= 1024) return n ? (n + 15) >> 4 : 1;
	unsigned e = 31 - __builtin_clz((uint32_t)n - 1);
	return 65 + (e - 10) * 4 + (((uint32_t)n - 1) >> (e - 2) & 3);
}
static inline size_t place(unsigned k) { return k < 65 ? k * 16 : (size_t)(5 + ((k - 65) & 3)) << (8 + ((k - 65) >> 2)); }
static inline unsigned lot(unsigned k) { size_t n = 32768 / place(k); return n > 32 ? 32 : n < 2 ? 2 : n; }
typedef struct Zone { struct Zone *suite; uint8_t *fin; } Zone; // reste d'une zone, garde au debut de ce reste
typedef struct { _Alignas(64) _Atomic int pris; Head *lots; } Commun;
extern Commun commun[CLASSES + 1]; // la derniere case garde les zones
static inline void prendre(_Atomic int *v) { for (int i = 0; atomic_exchange_explicit(v, 1, memory_order_acquire); i++) if (i & 63) __builtin_ia32_pause(); else if (i) sched_yield(); }
static inline void lacher(_Atomic int *v) { atomic_store_explicit(v, 0, memory_order_release); }
#define SUITE(h) (*(Head **)&(h)->size)  // bloc suivant du lot
#define LOT(h) (*(Head **)&(h)->magic)   // lot suivant, dans le premier bloc d'un lot
extern _Atomic size_t tas_rendus, tas_seuil; // octets rendus au pot commun depuis le dernier passage, et quand repasser
void tas_rend(void); // rend au noyau les pages des blocs libres voisins
