// winmm : waveOut, PlaySound, mixer (volume general), heure multimedia ; waveIn refuse. timeSetEvent : pool.c.
#include "fen.h"
#include "son.h"
#include <time.h>

WINAPI BOOL w_PostMessageW(HWND h, unsigned m, WPARAM wp, LPARAM lp);
WINAPI BOOL w_PostThreadMessageW(DWORD t, unsigned m, WPARAM wp, LPARAM lp);

#pragma pack(push, 1)
typedef struct WaveHdr { uint8_t *data; uint32_t len, enregistre; uintptr_t user; uint32_t flags, loops; struct WaveHdr *next; uintptr_t reserve; } WaveHdr;
typedef struct { uint32_t type, v, suite; } MmTime;
#pragma pack(pop)
enum { FAIT = 1, PRET = 2, DEBUT = 4, FIN = 8, EN_FILE = 16 };
enum { M_MAUVAIS_NUMERO = 2, M_POIGNEE = 5, M_SANS_PILOTE = 6, M_MEMOIRE = 7, M_NON = 8, M_PARAM = 11, M_FORMAT = 32, M_OCCUPE = 33, M_NON_PRET = 34 };

typedef struct {
	Source s;
	SonFmt f;
	uint32_t mode;
	uintptr_t cb, inst;
	WaveHdr *tete, *queue, *boucle; // boucle : premier tampon de la boucle en cours
	uint32_t at, tours, vol;
	bool pause;
	uint64_t joue; // trames donnees au melangeur
	Reech r;
} Onde;
static Onde *ondes[64];
static Onde *onde(Onde *o) { for (int i = 0; o && i < 64; i++) if (ondes[i] == o) return o; return NULL; }
static void prevenir(Onde *o, unsigned msg, WaveHdr *h) { // sans le verrou
	switch (o->mode) {
	case 0x10000: w_PostMessageW(o->cb, msg, (WPARAM)o, (LPARAM)h); break;
	case 0x20000: w_PostThreadMessageW(o->cb, msg, (WPARAM)o, (LPARAM)h); break;
	case 0x30000: ((void (WINAPI *)(void *, unsigned, uintptr_t, uintptr_t, uintptr_t))o->cb)(o, msg, o->inst, (uintptr_t)h, 0); break;
	case 0x50000: event_set((HANDLE)o->cb, 1); break;
	}
}
static void fini_rappel(void *o, uintptr_t h, uintptr_t b) { prevenir(o, 0x3bd, (WaveHdr *)h); }
static bool suivante(void *ctx, float *lr) {
	Onde *o = ctx;
	for (int garde = 0; garde < 10000; garde++) {
		WaveHdr *h = o->tete;
		if (!h) return false;
		if (!o->at && h->flags & DEBUT && o->boucle != h) { o->boucle = h; o->tours = h->loops; }
		if (o->at + o->f.bloc <= h->len) {
			son_trame(&o->f, h->data + o->at, lr);
			o->at += o->f.bloc;
			o->joue++;
			return true;
		}
		o->at = 0;
		if (h->flags & FIN && o->boucle) {
			if (o->tours > 1) { // on rejoue la boucle (les tampons deja passes sont rechaines devant)
				o->tours--;
				o->tete = o->boucle;
				continue;
			}
			// boucle finie : tous ses tampons sont rendus
			for (WaveHdr *b = o->boucle; b != h; b = b->next) { b->flags = (b->flags & ~EN_FILE) | FAIT; son_apres(fini_rappel, o, (uintptr_t)b, 0); }
			o->boucle = NULL;
		}
		o->tete = h->next;
		if (!o->tete) o->queue = NULL;
		if (!o->boucle) { h->flags = (h->flags & ~EN_FILE) | FAIT; son_apres(fini_rappel, o, (uintptr_t)h, 0); }
	}
	return false;
}
static void rendre(Source *s, float *mix) {
	Onde *o = (Onde *)s;
	float b[SON_BLOC * 2];
	int n = son_reech(&o->r, (double)o->f.rate / SON_HZ, 2, suivante, o, b, SON_BLOC);
	float g = (o->vol & 0xffff) / 65535.0f, d = (o->vol >> 16) / 65535.0f;
	for (int i = 0; i < n; i++) mix[i * 2] += b[i * 2] * g, mix[i * 2 + 1] += b[i * 2 + 1] * d;
}
static bool actif(Source *s) { Onde *o = (Onde *)s; return !o->pause && (o->tete || o->r.n); }
static void liberer(Source *s) { free(s); }

W(unsigned, waveOutGetNumDevs, void) { return son_disponible(); }
W(unsigned, waveOutOpen, Onde **out, unsigned id, const void *fmt, uintptr_t cb, uintptr_t inst, DWORD drapeaux) {
	SonFmt f;
	if (id != ~0u && id >= (unsigned)son_disponible()) return M_MAUVAIS_NUMERO;
	if (!fmt || (!out && !(drapeaux & 1))) return M_PARAM;
	if (!son_format(fmt, &f)) return M_FORMAT;
	if (drapeaux & 1) return son_disponible() ? 0 : M_SANS_PILOTE; // WAVE_FORMAT_QUERY
	if (!son_disponible()) return M_SANS_PILOTE;
	Onde *o = calloc(1, sizeof *o);
	if (!o) return M_MEMOIRE;
	o->s = (Source){.rendre = rendre, .actif = actif, .liberer = liberer};
	o->f = f; o->mode = drapeaux & 0x70000; o->cb = cb; o->inst = inst; o->vol = 0xffffffff;
	son_verrou();
	int i = 0;
	while (i < 64 && ondes[i]) i++;
	if (i == 64) { son_deverrou(); free(o); return 4; } // MMSYSERR_ALLOCATED
	ondes[i] = o;
	son_ajouter(&o->s);
	son_deverrou();
	*out = o;
	prevenir(o, 0x3bb, NULL);
	return 0;
}
W(unsigned, waveOutClose, Onde *o) {
	son_verrou();
	if (!onde(o)) { son_deverrou(); return M_POIGNEE; }
	if (o->tete) { son_deverrou(); return M_OCCUPE; }
	for (int i = 0; i < 64; i++) if (ondes[i] == o) ondes[i] = NULL;
	son_deverrou();
	prevenir(o, 0x3bc, NULL);
	son_attendre_rappels();
	son_verrou();
	son_retirer(&o->s);
	son_deverrou();
	return 0;
}
W(unsigned, waveOutPrepareHeader, Onde *o, WaveHdr *h, unsigned n) {
	if (!onde(o)) return M_POIGNEE;
	if (!h || n < sizeof *h) return M_PARAM;
	if (!(h->flags & EN_FILE)) h->flags = (h->flags | PRET) & ~FAIT;
	return 0;
}
W(unsigned, waveOutUnprepareHeader, Onde *o, WaveHdr *h, unsigned n) {
	if (!onde(o)) return M_POIGNEE;
	if (!h || n < sizeof *h) return M_PARAM;
	if (h->flags & EN_FILE) return M_OCCUPE;
	h->flags &= ~PRET;
	return 0;
}
W(unsigned, waveOutWrite, Onde *o, WaveHdr *h, unsigned n) {
	son_verrou();
	unsigned r = !onde(o) ? M_POIGNEE : !h || n < sizeof *h ? M_PARAM : !(h->flags & PRET) ? M_NON_PRET : h->flags & EN_FILE ? M_OCCUPE : 0;
	if (!r) {
		h->flags = (h->flags & ~FAIT) | EN_FILE;
		h->next = NULL;
		if (o->queue) o->queue->next = h; else o->tete = h, o->at = 0;
		o->queue = h;
	}
	son_deverrou();
	if (!r) son_demarrer();
	return r;
}
W(unsigned, waveOutPause, Onde *o) { son_verrou(); unsigned r = onde(o) ? 0 : M_POIGNEE; if (!r) o->pause = true; son_deverrou(); return r; }
W(unsigned, waveOutRestart, Onde *o) { son_verrou(); unsigned r = onde(o) ? 0 : M_POIGNEE; if (!r) o->pause = false; son_deverrou(); if (!r) son_demarrer(); return r; }
W(unsigned, waveOutReset, Onde *o) {
	son_verrou();
	if (!onde(o)) { son_deverrou(); return M_POIGNEE; }
	WaveHdr *h = o->boucle ? o->boucle : o->tete;
	o->tete = o->queue = o->boucle = NULL;
	o->at = 0; o->joue = 0; o->pause = false;
	memset(&o->r, 0, sizeof o->r);
	for (WaveHdr *p = h; p; p = p->next) p->flags = (p->flags & ~EN_FILE) | FAIT;
	son_deverrou();
	while (h) { WaveHdr *suite = h->next; prevenir(o, 0x3bd, h); h = suite; }
	return 0;
}
W(unsigned, waveOutBreakLoop, Onde *o) { son_verrou(); unsigned r = onde(o) ? 0 : M_POIGNEE; if (!r && o->boucle) o->tours = 1; son_deverrou(); return r; }
static void mmtime(MmTime *t, uint64_t trames, uint32_t hz, uint32_t bloc) {
	t->suite = 0;
	if (t->type == 1) t->v = trames * 1000 / hz;
	else if (t->type == 2) t->v = trames;
	else { t->type = 4; t->v = trames * bloc; }
}
W(unsigned, waveOutGetPosition, Onde *o, MmTime *t, unsigned n) {
	son_verrou();
	if (!onde(o) || !t || n < sizeof *t) { son_deverrou(); return t && n >= sizeof *t ? M_POIGNEE : M_PARAM; }
	mmtime(t, !o->tete ? o->joue : o->joue > (uint64_t)o->r.n ? o->joue - o->r.n : 0, o->f.rate, o->f.bloc); // file vide : tout est joue
	son_deverrou();
	return 0;
}
W(unsigned, waveOutGetVolume, Onde *o, uint32_t *v) {
	if (!v) return M_PARAM;
	son_verrou();
	*v = onde(o) ? o->vol : 0xffffffff; // un numero de peripherique : son volume d'origine
	son_deverrou();
	return 0;
}
W(unsigned, waveOutSetVolume, Onde *o, uint32_t v) {
	son_verrou();
	if (onde(o)) o->vol = v;
	else if ((uintptr_t)o == 0 || (uintptr_t)o == (uintptr_t)-1) for (int i = 0; i < 64; i++) { if (ondes[i]) ondes[i]->vol = v; }
	son_deverrou();
	return 0;
}
W(unsigned, waveOutGetID, Onde *o, unsigned *id) { if (!onde(o)) return M_POIGNEE; if (!id) return M_PARAM; *id = 0; return 0; }
W(unsigned, waveOutGetPitch, Onde *o, uint32_t *v) { return M_NON; }
W(unsigned, waveOutSetPitch, Onde *o, uint32_t v) { return M_NON; }
W(unsigned, waveOutGetPlaybackRate, Onde *o, uint32_t *v) { return M_NON; }
W(unsigned, waveOutSetPlaybackRate, Onde *o, uint32_t v) { return M_NON; }
W(unsigned, waveOutMessage, Onde *o, unsigned m, uintptr_t a, uintptr_t b) { return M_NON; }
static unsigned caps(unsigned id, void *p, unsigned n, bool large, bool entree) {
	if (entree || (id != ~0u && id >= (unsigned)son_disponible()) || !son_disponible()) return M_MAUVAIS_NUMERO;
	if (!p) return M_PARAM;
	uint8_t c[84] = {1, 0, 0x64, 0, 0, 1}; // fabricant Microsoft, produit, version 1.0
	unsigned car = large ? 64 : 32, total = 8 + car + 12;
	if (large) u8_to_u16("BeretOS", -1, (wchar16 *)(c + 8), 32); else strcpy((char *)c + 8, "BeretOS");
	uint32_t formats = 0xfffff, prises = 0x2c; // volume gauche et droit, position exacte
	uint16_t canaux = 2;
	memcpy(c + 8 + car, &formats, 4); memcpy(c + 8 + car + 4, &canaux, 2); memcpy(c + 8 + car + 8, &prises, 4);
	memcpy(p, c, n < total ? n : total);
	return 0;
}
W(unsigned, waveOutGetDevCapsW, uintptr_t id, void *p, unsigned n) { return caps(onde((Onde *)id) ? 0 : id, p, n, true, false); }
W(unsigned, waveOutGetDevCapsA, uintptr_t id, void *p, unsigned n) { return caps(onde((Onde *)id) ? 0 : id, p, n, false, false); }
static const char *erreur_texte(unsigned e) {
	switch (e) {
	case 0: return "L'operation a reussi.";
	case M_MAUVAIS_NUMERO: return "Numero de peripherique hors limites.";
	case M_SANS_PILOTE: return "Aucun peripherique audio.";
	case M_POIGNEE: return "Poignee de peripherique non valide.";
	case M_FORMAT: return "Format audio non pris en charge.";
	case M_OCCUPE: return "Des tampons sont encore en lecture.";
	case M_NON_PRET: return "L'en-tete n'est pas prepare.";
	default: return "Erreur du peripherique audio.";
	}
}
W(unsigned, waveOutGetErrorTextW, unsigned e, wchar16 *b, unsigned n) { if (b && n) { u8_to_u16(erreur_texte(e), -1, b, n); b[n - 1] = 0; } return 0; }
W(unsigned, waveOutGetErrorTextA, unsigned e, char *b, unsigned n) { if (b && n) snprintf(b, n, "%s", erreur_texte(e)); return 0; }

// --- enregistrement : aucun ------------------------------------------------------------------------------------------
W(unsigned, waveInGetNumDevs, void) { return 0; }
W(unsigned, waveInOpen, void **out, unsigned id, const void *fmt, uintptr_t cb, uintptr_t inst, DWORD d) { if (out) *out = NULL; return M_MAUVAIS_NUMERO; }
W(unsigned, waveInGetDevCapsW, uintptr_t id, void *p, unsigned n) { return M_MAUVAIS_NUMERO; }
W(unsigned, waveInGetDevCapsA, uintptr_t id, void *p, unsigned n) { return M_MAUVAIS_NUMERO; }
W(unsigned, waveInClose, void *h) { return M_POIGNEE; }
W(unsigned, waveInStart, void *h) { return M_POIGNEE; }
W(unsigned, waveInStop, void *h) { return M_POIGNEE; }
W(unsigned, waveInReset, void *h) { return M_POIGNEE; }
W(unsigned, waveInPrepareHeader, void *h, void *e, unsigned n) { return M_POIGNEE; }
W(unsigned, waveInUnprepareHeader, void *h, void *e, unsigned n) { return M_POIGNEE; }
W(unsigned, waveInAddBuffer, void *h, void *e, unsigned n) { return M_POIGNEE; }
W(unsigned, midiOutGetNumDevs, void) { return 0; }
W(unsigned, midiInGetNumDevs, void) { return 0; }
W(unsigned, auxGetNumDevs, void) { return 0; }

// --- PlaySound -------------------------------------------------------------------------------------------------------
static struct { Source s; SonFmt f; uint8_t *data; size_t len, at; bool boucle, joue; uint32_t tour; Reech r; } ps;
static bool ps_trame(void *ctx, float *lr) {
	if (ps.at + ps.f.bloc > ps.len) { if (!ps.boucle) return false; ps.at = 0; }
	son_trame(&ps.f, ps.data + ps.at, lr);
	ps.at += ps.f.bloc;
	return true;
}
static void ps_rendre(Source *s, float *mix) {
	float b[SON_BLOC * 2];
	int n = son_reech(&ps.r, (double)ps.f.rate / SON_HZ, 2, ps_trame, NULL, b, SON_BLOC);
	for (int i = 0; i < n * 2; i++) mix[i] += b[i];
	if (n < SON_BLOC) ps.joue = false;
}
static bool ps_actif(Source *s) { return ps.joue; }
static void ps_arreter(void) { ps.joue = false; ps.tour++; free(ps.data); ps.data = NULL; ps.len = 0; }
// Un WAV en memoire : taille connue (fichier, ressource) ou lue dans l'en-tete RIFF (SND_MEMORY).
static bool ps_wav(const uint8_t *p, size_t taille) {
	if (!p || (taille && taille < 12) || memcmp(p, "RIFF", 4) || memcmp(p + 8, "WAVE", 4)) return false;
	uint32_t riff;
	memcpy(&riff, p + 4, 4);
	size_t fin = (size_t)riff + 8;
	if (fin > 256u << 20) return false;
	if (taille && fin > taille) fin = taille;
	SonFmt f = {0};
	for (size_t at = 12; at + 8 <= fin;) {
		uint32_t n;
		memcpy(&n, p + at + 4, 4);
		if (n > fin - at - 8) n = fin - at - 8;
		if (!memcmp(p + at, "fmt ", 4) && n >= 16) {
			uint8_t w[40] = {0};
			memcpy(w, p + at + 8, n > 40 ? 40 : n);
			if (!son_format(w, &f)) return false;
		} else if (!memcmp(p + at, "data", 4) && f.bloc) {
			uint8_t *d = malloc(n ? n : 1);
			if (!d) return false;
			memcpy(d, p + at + 8, n);
			son_verrou();
			ps_arreter();
			ps.f = f; ps.data = d; ps.len = n - n % f.bloc; ps.at = 0;
			son_deverrou();
			return true;
		}
		at += 8 + n + (n & 1);
	}
	return false;
}
static bool ps_fichier(const char *chemin) {
	int fd = open(chemin, O_RDONLY | O_CLOEXEC | O_NONBLOCK);
	struct stat st;
	bool ok = false;
	if (fd >= 0 && !fstat(fd, &st) && S_ISREG(st.st_mode) && st.st_size >= 12 && st.st_size <= 256 << 20) {
		void *p = mmap(NULL, st.st_size, PROT_READ, MAP_PRIVATE, fd, 0);
		if (p != MAP_FAILED) { ok = ps_wav(p, st.st_size); munmap(p, st.st_size); }
	}
	if (fd >= 0) close(fd);
	return ok;
}
static BOOL jouer(const void *nom, HANDLE module, DWORD f, bool large) {
	son_verrou();
	if (f & 0x10 && ps.joue) { son_deverrou(); return 0; } // SND_NOSTOP
	if (!nom || f & 0x40) { ps_arreter(); son_deverrou(); return 1; }
	son_deverrou();
	if (!son_disponible()) return 0;
	bool ok = false;
	if ((f & 0x40004) == 0x40004) { // SND_RESOURCE
		const Module *m = exe_module;
		for (Module *x = modules; module && x; x = x->next) if (x->base == module) m = x;
		wchar16 *w = (uintptr_t)nom < 0x10000 ? NULL : large ? NULL : u16dup(nom);
		uint32_t n = 0;
		const uint8_t *r = res_find(m, u"WAVE", w ? (const void *)w : nom, &n);
		ok = r && ps_wav(r, n);
		free(w);
	} else if (f & 4) ok = ps_wav(nom, 0); // SND_MEMORY
	else if (!(f & 0x10000) || f & 0x20000) { // un fichier ; les sons du systeme (alias) n'existent pas ici
		char c[4200];
		if (large) w2lin(nom, c, sizeof c - 4); else win2lin(nom, c, sizeof c - 4);
		ok = ps_fichier(c);
		if (!ok) { strcat(c, ".wav"); ok = ps_fichier(c); }
	}
	if (!ok) return f & 1 ? 1 : 0; // en differe, Windows rend TRUE meme sans le fichier (constate)
	son_verrou();
	ps.boucle = f & 8 && f & 1;
	memset(&ps.r, 0, sizeof ps.r);
	ps.joue = true;
	uint32_t tour = ps.tour;
	ps.s.rendre = ps_rendre; ps.s.actif = ps_actif;
	son_ajouter(&ps.s);
	son_deverrou();
	son_demarrer();
	if (!(f & 1)) { // synchrone : on attend la fin
		bool reste = true;
		while (reste) {
			struct timespec t = {0, 5000000};
			nanosleep(&t, NULL);
			son_verrou();
			reste = ps.joue && ps.tour == tour;
			son_deverrou();
		}
		struct timespec t = {0, son_latence() * (1000000000l / SON_HZ)};
		nanosleep(&t, NULL);
	}
	return 1;
}
W(BOOL, PlaySoundW, const wchar16 *n, HANDLE m, DWORD f) { return jouer(n, m, f, true); }
W(BOOL, PlaySoundA, const char *n, HANDLE m, DWORD f) { return jouer(n, m, f, false); }
ALIAS_AS("PlaySound", w_PlaySoundA)
W(BOOL, sndPlaySoundW, const wchar16 *n, unsigned f) { return jouer(n, NULL, f & 0x1f, true); }
W(BOOL, sndPlaySoundA, const char *n, unsigned f) { return jouer(n, NULL, f & 0x1f, false); }

// --- mixer : une sortie, son volume et sa coupure ----------------------------------------------------------------------
#define MIXEUR ((void *)(uintptr_t)0x2001)
#define LIGNE 0xffff0000u
static bool mixeur(uintptr_t h, uint32_t drapeaux) { return h == (uintptr_t)MIXEUR || h < (uintptr_t)son_disponible(); }
static void chaine(uint8_t *p, const char *s, int n, bool large) { if (large) u8_to_u16(s, -1, (wchar16 *)p, n); else snprintf((char *)p, n, "%s", s); }
W(unsigned, mixerGetNumDevs, void) { return son_disponible(); }
W(unsigned, mixerOpen, void **out, unsigned id, uintptr_t cb, uintptr_t inst, DWORD d) {
	if (!out) return M_PARAM;
	if (id >= (unsigned)son_disponible()) return M_MAUVAIS_NUMERO;
	if (d & 0x70000) return M_NON; // pas d'avis de changement
	*out = MIXEUR;
	return 0;
}
W(unsigned, mixerClose, void *h) { return h == MIXEUR ? 0 : M_POIGNEE; }
W(unsigned, mixerGetID, uintptr_t h, unsigned *id, DWORD d) { if (!mixeur(h, d) || !id) return M_POIGNEE; *id = 0; return 0; }
static unsigned mix_caps(uintptr_t h, void *p, unsigned n, bool large) {
	if (!mixeur(h, 0) || !p) return M_MAUVAIS_NUMERO;
	uint8_t c[80] = {1, 0, 0x68, 0, 0, 1};
	unsigned car = large ? 64 : 32;
	chaine(c + 8, "BeretOS", 32, large);
	c[8 + car + 4] = 1; // une destination
	memcpy(p, c, n < 16 + car ? n : 16 + car);
	return 0;
}
W(unsigned, mixerGetDevCapsW, uintptr_t h, void *p, unsigned n) { return mix_caps(h, p, n, true); }
W(unsigned, mixerGetDevCapsA, uintptr_t h, void *p, unsigned n) { return mix_caps(h, p, n, false); }
#pragma pack(push, 1)
typedef struct { uint32_t taille, destination, source, ligne, etat; uintptr_t user; uint32_t composant, canaux, liens, controles; } MixLigne;
typedef struct { uint32_t taille, ligne, id, nombre, un; uint8_t *controles; } MixControles;
typedef struct { uint32_t taille, id, canaux; uintptr_t multiple; uint32_t un; uint32_t *valeurs; } MixDetails;
#pragma pack(pop)
static unsigned mix_ligne(uintptr_t h, MixLigne *l, DWORD d, bool large) {
	unsigned car = large ? 2 : 1, total = sizeof *l + 80 * car + 16 + 32 * car;
	if (!mixeur(h, d)) return M_POIGNEE;
	if (!l || l->taille < total) return M_PARAM;
	int par = d & 0xf;
	if ((par == 0 && l->destination) || par == 1) return 1024; // MIXERR_INVALLINE : aucune source
	if (par == 2 && l->ligne != LIGNE) return 1024;
	if (par == 3 && l->composant != 4) return 1024; // sorties vers les haut-parleurs
	uint8_t *p = (uint8_t *)l;
	memset(p + 4, 0, total - 4);
	l->ligne = LIGNE; l->etat = 1; l->composant = 4; l->canaux = 2; l->controles = 2;
	chaine(p + sizeof *l, "Sortie", 16, large);
	chaine(p + sizeof *l + 16 * car, "Haut-parleurs", 64, large);
	uint8_t *c = p + sizeof *l + 80 * car;
	c[0] = 1; c[8] = 1; c[10] = 0x64; c[13] = 1;
	chaine(c + 16, "BeretOS", 32, large);
	return 0;
}
W(unsigned, mixerGetLineInfoW, uintptr_t h, MixLigne *l, DWORD d) { return mix_ligne(h, l, d, true); }
W(unsigned, mixerGetLineInfoA, uintptr_t h, MixLigne *l, DWORD d) { return mix_ligne(h, l, d, false); }
static unsigned mix_controles(uintptr_t h, MixControles *c, DWORD d, bool large) {
	unsigned car = large ? 2 : 1, total = 20 + 80 * car + 48;
	if (!mixeur(h, d)) return M_POIGNEE;
	if (!c || c->taille < sizeof *c || c->un < total || !c->controles) return M_PARAM;
	int par = d & 0xf, de = 0, n = 2;
	if (par == 0 && c->ligne != LIGNE) return 1024;
	if (par == 1) { if (c->id > 1) return 1025; de = c->id; n = 1; } // MIXERR_INVALCONTROL
	if (par == 2) { if (c->ligne != LIGNE) return 1024; if (c->id != 0x50030001 && c->id != 0x20010002) return 1025; de = c->id == 0x20010002; n = 1; }
	if (par == 0 && c->nombre != 2) return M_PARAM;
	for (int i = 0; i < n; i++) {
		uint8_t *p = c->controles + i * c->un;
		int k = de + i;
		uint32_t t[5] = {total, k, k ? 0x20010002 : 0x50030001}, bornes[2] = {0, k ? 1 : 65535}, pas = k ? 0 : 1000;
		memset(p, 0, total);
		memcpy(p, t, sizeof t);
		chaine(p + 20, k ? "Muet" : "Volume", 16, large);
		chaine(p + 20 + 16 * car, k ? "Coupure du son" : "Volume general", 64, large);
		memcpy(p + 20 + 80 * car, bornes, 8);
		memcpy(p + 20 + 80 * car + 24, &pas, 4);
	}
	return 0;
}
W(unsigned, mixerGetLineControlsW, uintptr_t h, MixControles *c, DWORD d) { return mix_controles(h, c, d, true); }
W(unsigned, mixerGetLineControlsA, uintptr_t h, MixControles *c, DWORD d) { return mix_controles(h, c, d, false); }
static unsigned mix_details(uintptr_t h, MixDetails *x, DWORD d, bool ecrire) {
	if (!mixeur(h, d)) return M_POIGNEE;
	if (!x || x->taille < sizeof *x || !x->valeurs || x->un < 4 || !x->canaux || x->canaux > 2) return M_PARAM;
	if (x->id > 1) return 1025;
	for (unsigned i = 0; i < x->canaux; i++) {
		uint32_t *v = (uint32_t *)((uint8_t *)x->valeurs + i * x->un);
		if (ecrire) {
			if (x->id) son_muet = *v != 0;
			else if (x->canaux == 1) son_volume_maitre[0] = son_volume_maitre[1] = (*v > 65535 ? 65535 : *v) / 65535.0f;
			else son_volume_maitre[i] = (*v > 65535 ? 65535 : *v) / 65535.0f;
		} else *v = x->id ? son_muet : (uint32_t)(son_volume_maitre[i] * 65535 + 0.5f);
	}
	return 0;
}
W(unsigned, mixerGetControlDetailsW, uintptr_t h, MixDetails *x, DWORD d) { return mix_details(h, x, d, false); }
W(unsigned, mixerGetControlDetailsA, uintptr_t h, MixDetails *x, DWORD d) { return mix_details(h, x, d, false); }
W(unsigned, mixerSetControlDetails, uintptr_t h, MixDetails *x, DWORD d) { return mix_details(h, x, d, true); }

// --- heure multimedia ---------------------------------------------------------------------------------------------
static uint32_t millis(void) { struct timespec t; clock_gettime(CLOCK_BOOTTIME, &t); return t.tv_sec * 1000ull + t.tv_nsec / 1000000; } // comme GetTickCount
W(DWORD, timeGetTime, void) { return millis(); }
W(unsigned, timeBeginPeriod, unsigned p) { return p ? 0 : 97; } // nos attentes sont deja precises a la milliseconde
W(unsigned, timeEndPeriod, unsigned p) { return p ? 0 : 97; }
W(unsigned, timeGetDevCaps, uint32_t *c, unsigned n) { if (!c || n < 8) return 97; c[0] = 1; c[1] = 1000000; return 0; }
W(unsigned, timeGetSystemTime, MmTime *t, unsigned n) { if (!t || n < sizeof *t) return M_PARAM; t->type = 1; t->v = millis(); t->suite = 0; return 0; }
