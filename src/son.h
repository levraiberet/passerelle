// Son et manettes : melangeur commun (son.c), API Windows (winmm.c, wasapi.c, dsound.c, xaudio2.c, dinput.c).
// Rien n'est ouvert ni lance tant que le programme ne joue rien.
#pragma once
#include "com.h"

#define SON_HZ 48000
#define SON_BLOC 480 // 10 ms

// Format des echantillons d'un programme.
typedef struct { uint32_t rate, ch, bits, octets, bloc, masque; bool flottant; } SonFmt; // bloc : octets par trame
bool son_format(const void *waveformatex, SonFmt *f); // PCM 8/16/24/32, flottant 32, extensible
void son_trame_autre(const SonFmt *f, const uint8_t *p, float *lr);
// Une trame ramenee en stereo. En ligne : appelee pour chaque trame de chaque son, le 16 bits sans autre appel.
static inline void son_trame(const SonFmt *f, const uint8_t *p, float *lr) {
	if (f->bits == 16 && !f->flottant && f->ch <= 2) {
		int16_t g, d;
		__builtin_memcpy(&g, p, 2);
		__builtin_memcpy(&d, p + (f->ch == 2 ? 2 : 0), 2);
		lr[0] = g / 32768.0f; lr[1] = d / 32768.0f;
	} else son_trame_autre(f, p, lr);
}
float son_ech(const SonFmt *f, const uint8_t *p);             // un echantillon

// Reechantillonnage lineaire : la source rend ses trames (stereo, ou ch canaux) une par une.
#define SON_CANAUX 8
typedef struct { float cur[SON_CANAUX], suite[SON_CANAUX]; double frac; int n; } Reech;
typedef bool (*SonSuivant)(void *ctx, float *trame);
// Rend au plus n trames de ch canaux dans out (remplace). Renvoie le nombre rendu : moins que n quand la source est vide.
// En ligne dans chaque appelant : � suivant � y est connu (plus d'appel par trame), la position reste en registres.
static inline __attribute__((always_inline)) int son_reech(Reech *r, double pas, int ch, SonSuivant suivant, void *ctx, float *restrict out, int n) {
	int i = 0, dispo = r->n;
	double frac = r->frac;
	while (i < n) {
		while (dispo < 2 && suivant(ctx, dispo ? r->suite : r->cur)) dispo++;
		if (!dispo) break;
		if (frac >= 1) {
			if (dispo == 2) { if (ch == 2) __builtin_memcpy(r->cur, r->suite, 8); else __builtin_memcpy(r->cur, r->suite, ch * sizeof(float)); }
			dispo--;
			frac -= 1;
			continue;
		}
		const float *b = dispo == 2 ? r->suite : r->cur;
		float f = frac;
		for (int c = 0; c < ch; c++) out[i * ch + c] = r->cur[c] + (b[c] - r->cur[c]) * f;
		frac += pas;
		i++;
	}
	r->n = dispo; r->frac = frac;
	return i;
}

// Une source du melangeur : un flux que le melangeur interroge tous les 10 ms tant qu'elle est active.
typedef struct Source Source;
struct Source {
	Source *next;
	void (*rendre)(Source *, float *mix); // ajoute SON_BLOC trames stereo ; verrou tenu
	bool (*actif)(Source *);              // verrou tenu
	void (*avant)(Source *);              // rappels avant la passe, verrou tenu (NULL : aucun)
	void (*liberer)(Source *);
	bool mort, liee;
};
void son_verrou(void);
void son_deverrou(void);
void son_ajouter(Source *s);   // verrou tenu
void son_retirer(Source *s);   // verrou tenu ; liberee ici ou par le melangeur
void son_demarrer(void);       // SANS le verrou : lance le melangeur s'il dort
bool son_disponible(void);     // une sortie existe
int son_latence(void);         // trames (a 48 kHz) entre le melange et l'oreille
// Rappels vers le programme : notes pendant le melange, faits ensuite, sans le verrou.
typedef void (*SonRappel)(void *objet, uintptr_t a, uintptr_t b);
void son_apres(SonRappel f, void *objet, uintptr_t a, uintptr_t b);
int son_en_attente(void);
void son_livrer(void);         // depuis rendre() : les fait tout de suite (le verrou est lache puis repris)
void son_attendre_rappels(void); // apres une destruction : plus aucun rappel en cours

void son_aide(void);           // « passerelle --son » : joue ce qui arrive sur l'entree
extern float son_volume_maitre[2]; // mixer de winmm
extern bool son_muet;

// courtier.c : petit processus lance avant le bac a sable, seul a pouvoir lancer la sortie et ouvrir les manettes.
void courtier_lance(const char *exe, unsigned coupes); // coupes : droits.h
int courtier_fd(void);
bool courtier_envoie(char quoi, int fd);

// COM : classes (appelees par com.c) et requete commune ; « iids » : liste terminee par NULL, IUnknown toujours accepte.
bool son_classe(const Guid *clsid, const void *iid, void **out, long *r);
long com_demande(void *objet, const void *iid, void **out, const char *const *iids); // S_OK : AddRef fait par vtable
long wasapi_classe(const Guid *clsid, const void *iid, void **out);
long dsound_classe(const Guid *clsid, const void *iid, void **out);
long xaudio_classe(const Guid *clsid, const void *iid, void **out);
long dinput_classe(const Guid *clsid, const void *iid, void **out);
#define E_NOTFOUND HR(0x80070490)
bool guid_est(const void *a, const char *texte); // « a95664d2-9614-4f35-a746-de8db63617e6 »
