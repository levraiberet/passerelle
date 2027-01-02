// Le tas rend ses pages : un programme qui a alloue puis libere des centaines de Mo les gardait tous (Windows, lui, les rend).
// Quand assez de blocs sont revenus au pot commun, les blocs libres voisins sont reunis en zones, reutilisables par toutes
// les tailles, et leurs pages entieres sont rendues au noyau (elles reviendront a zero au besoin).
#include "tas.h"

enum { SEUIL = 16 << 20, PAGE = 4096 };
_Atomic size_t tas_rendus, tas_seuil = SEUIL;
static _Atomic int en_cours;

static void tri(uint64_t *v, uint64_t *t, size_t n) { // par base 256 : lineaire, et sans les appels de qsort
	uint64_t diff = 0;
	for (size_t i = 1; i < n; i++) diff |= v[i] ^ v[0];
	uint64_t *de = v, *vers = t;
	for (int d = 0; d < 64; d += 8) {
		if (!(diff >> d & 255)) continue;
		size_t c[256] = {0}, s = 0;
		for (size_t i = 0; i < n; i++) c[de[i] >> d & 255]++;
		for (int i = 0; i < 256; i++) { size_t x = c[i]; c[i] = s; s += x; }
		for (size_t i = 0; i < n; i++) vers[c[de[i] >> d & 255]++] = de[i];
		uint64_t *x = de; de = vers; vers = x;
	}
	if (de != v) memcpy(v, de, n * 8);
}
// Un bloc libre : son adresse et sa classe dans un mot, qui se trie par adresse. Les zones ont la classe 0, leur fin a part.
#define MOT(p, k) ((uint64_t)((uintptr_t)(p) >> 4) << 7 | (k))
#define ADRESSE(m) ((uint8_t *)(uintptr_t)(((m) >> 7) << 4))
void tas_rend(void) {
	if (atomic_exchange(&en_cours, 1)) return;
	atomic_store(&tas_rendus, 0);
	Head *lots[CLASSES];
	Zone *zones = NULL;
	size_t n = 0;
	for (unsigned k = 1; k <= CLASSES; k++) { // tout prendre : les autres fils taillent dans du neuf pendant ce temps
		unsigned i = k == CLASSES ? CLASSES : k;
		prendre(&commun[i].pris);
		Head *h = commun[i].lots;
		commun[i].lots = NULL;
		lacher(&commun[i].pris);
		if (i == CLASSES) { zones = (Zone *)h; for (Zone *z = zones; z; z = z->suite) n++; }
		else { lots[i] = h; for (; h; h = LOT(h)) for (Head *x = h; x; x = SUITE(x)) n++; }
	}
	size_t octets = (2 * n * 8 + n * 8 + PAGE) & ~(size_t)(PAGE - 1), rendu = 0;
	uint64_t *v = mmap(NULL, octets, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0), *t = v + n;
	uint8_t **fins = (uint8_t **)(v + 2 * n); // fins des zones, dans l'ordre de leur numero
	if (v != MAP_FAILED) {
		size_t m = 0;
		for (unsigned k = 1; k < CLASSES; k++) for (Head *h = lots[k]; h; h = LOT(h)) for (Head *x = h; x; x = SUITE(x)) v[m++] = MOT(x, k);
		for (Zone *z = zones; z; z = z->suite) v[m++] = MOT(z, 0);
		tri(v, t, m);
		size_t nz = 0;
		for (size_t i = 0; i < m; i++) if (!(v[i] & 127)) fins[nz++] = ((Zone *)ADRESSE(v[i]))->fin;
		Head *tete[CLASSES] = {0}, *neuf[CLASSES] = {0};
		unsigned nb[CLASSES] = {0};
		Zone *liste = NULL, *queue = NULL;
		size_t z = 0;
		for (size_t i = 0; i < m;) {
			uint8_t *debut = ADRESSE(v[i]), *fin = debut;
			size_t j = i, zj = z;
			int deja = 0; // une zone seule, deja rendue
			while (j < m && ADRESSE(v[j]) == fin) { unsigned k = v[j] & 127; fin = k ? fin + 16 + place(k) : fins[zj++]; j++; }
			if (j == i + 1 && !(v[i] & 127)) deja = 1;
			if (fin - debut >= 2 * PAGE) { // la suite devient une zone
				uint8_t *a = (uint8_t *)(((uintptr_t)debut + sizeof(Zone) + PAGE - 1) & ~(uintptr_t)(PAGE - 1)), *b = (uint8_t *)((uintptr_t)fin & ~(uintptr_t)(PAGE - 1));
				if (b > a && !deja) { madvise(a, b - a, MADV_DONTNEED); rendu += b - a; }
				Zone *x = (Zone *)debut;
				x->fin = fin; x->suite = liste; liste = x;
				if (!queue) queue = x;
				z = zj;
				i = j;
			} else {
				for (; i < j; i++) {
					unsigned k = v[i] & 127;
					if (!k) { Zone *x = (Zone *)ADRESSE(v[i]); x->fin = fins[z++]; x->suite = liste; liste = x; if (!queue) queue = x; continue; }
					Head *x = (Head *)ADRESSE(v[i]);
					x->magic = 0; SUITE(x) = tete[k]; tete[k] = x;
					if (++nb[k] == lot(k)) { LOT(x) = neuf[k]; neuf[k] = x; tete[k] = NULL; nb[k] = 0; }
				}
			}
		}
		munmap(v, octets);
		for (unsigned k = 1; k < CLASSES; k++) {
			if (tete[k]) { LOT(tete[k]) = neuf[k]; neuf[k] = tete[k]; }
			lots[k] = neuf[k];
		}
		zones = liste;
	}
	for (unsigned k = 1; k < CLASSES; k++) if (lots[k]) {
		Head *der = lots[k];
		while (LOT(der)) der = LOT(der);
		prendre(&commun[k].pris);
		LOT(der) = commun[k].lots; commun[k].lots = lots[k];
		lacher(&commun[k].pris);
	}
	if (zones) {
		Zone *der = zones;
		while (der->suite) der = der->suite;
		prendre(&commun[CLASSES].pris);
		der->suite = (Zone *)commun[CLASSES].lots; commun[CLASSES].lots = (Head *)zones;
		lacher(&commun[CLASSES].pris);
	}
	// Rien a rendre (tas trop morcele) : attendre plus longtemps avant de recommencer.
	size_t s = atomic_load(&tas_seuil);
	atomic_store(&tas_seuil, rendu >= SEUIL / 4 ? SEUIL : s < 1u << 30 ? s * 2 : s);
	atomic_store(&en_cours, 0);
}
