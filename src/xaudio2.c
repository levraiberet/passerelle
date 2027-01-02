// XAudio2 2.7 (COM), 2.8 et 2.9 : voix source, sous-mixage et maitre, rappels, changement de frequence, matrices,
// filtre d'etat. Pas d'effets (XAPO, reverberation) : ils sont refuses. X3DAudio : attenuation, panoramique, Doppler.
#include "son.h"
#include <math.h>

#define XA_APPEL HR(0x88960001)
#define XA_FORMAT HR(0x88890008)
enum { V_SOURCE, V_MIX, V_MAITRE };
#define FILE_MAX 64
#define DRAPEAU_FIN 0x40
#define INFINI 255

#pragma pack(push, 1)
typedef struct { uint32_t flags, octets; const uint8_t *data; uint32_t debut, longueur, boucle_debut, boucle_longueur, boucles; void *ctx; } Tampon;
typedef struct { void *ctx; uint32_t en_file; uint64_t joues; } Etat;
typedef struct { uint32_t drapeaux; struct Voix *sortie; } Envoi;
typedef struct { uint32_t n; const Envoi *envois; } Envois;
typedef struct { int type; float freq, unsurq; } Filtre;
typedef struct { uint32_t n; const void *effets; } Chaine;
#pragma pack(pop)
#define SORTIES 8
typedef struct Moteur Moteur;
typedef struct Voix {
	const void *const *v;
	Moteur *m;
	struct Voix *next;
	int type;
	bool mort;
	uint32_t drapeaux, ch, rate;
	float volume, vol_ch[SON_CANAUX];
	int nsorties; // -1 : le maitre, par defaut
	struct { struct Voix *v; float *mat; } sorties[SORTIES];
	float *bus; // sous-mixage et maitre : SON_BLOC trames de ch canaux
	int etage;
	Filtre filtre;
	float f_bas[SON_CANAUX], f_bande[SON_CANAUX];
	// voix source
	SonFmt f;
	uint8_t wfx[40];
	void *rappels;
	struct { Tampon t; uint32_t debut, fin, boucle_a, boucle_b, restant; bool commence; } file[FILE_MAX];
	int tete, n;
	uint32_t at;
	uint64_t joues;
	bool joue;
	float ratio, ratio_max;
	Reech r;
} Voix;
struct Moteur {
	Source s;
	const void *const *v;
	_Atomic int refs;
	int version;
	bool en_marche;
	Voix *voix, *maitre;
	void *rappels[8];
};

// --- rappels : faits par le melangeur, sans le verrou ---------------------------------------------------------------
static void r_voix(void *o, uintptr_t quoi, uintptr_t ctx) {
	Voix *v = o;
	if (v->mort || !v->rappels) return;
	void *c = v->rappels;
	if (quoi == 0) VT(c, 0, void, void *, uint32_t)(c, ctx);
	else if (quoi <= 2) VT(c, quoi, void, void *)(c);
	else VT(c, quoi, void, void *, void *)(c, (void *)ctx);
}
static void rappel(Voix *v, int quoi, void *ctx) { if (v->rappels) son_apres(r_voix, v, quoi, (uintptr_t)ctx); }
static void r_moteur(void *o, uintptr_t quoi, uintptr_t cb) { VT((void *)cb, quoi, void, void *)((void *)cb); }

static void depiler(Voix *v) {
	v->tete = (v->tete + 1) % FILE_MAX;
	v->n--;
}
static bool xa_trame(void *ctx, float *t) {
	Voix *v = ctx;
	for (int garde = 0; garde < 1000 && v->joue && !v->mort; garde++) {
		if (!v->n) return false;
		__typeof__(*v->file) *b = &v->file[v->tete];
		if (!b->commence) { b->commence = true; v->at = b->debut; rappel(v, 3, b->t.ctx); }
		uint32_t fin = b->restant ? b->boucle_b : b->fin;
		if (v->at < fin) {
			const uint8_t *p = b->t.data + (size_t)v->at++ * v->f.bloc;
			for (uint32_t c = 0; c < v->ch; c++) t[c] = son_ech(&v->f, p + c * v->f.octets);
			v->joues++;
			return true;
		}
		if (b->restant) {
			v->at = b->boucle_a;
			if (b->restant != INFINI) b->restant--;
			rappel(v, 5, b->t.ctx);
			continue;
		}
		rappel(v, 4, b->t.ctx); // OnBufferEnd
		if (b->t.flags & DRAPEAU_FIN) { rappel(v, 2, NULL); v->joues = 0; }
		depiler(v);
		if (!v->n) son_livrer(); // le programme envoie souvent le suivant dans ce rappel : on ne laisse pas de trou
	}
	return false;
}
static void matrice_defaut(float *m, uint32_t de, uint32_t vers) {
	memset(m, 0, sizeof *m * de * vers);
	if (de == 1) for (uint32_t d = 0; d < vers && d < 2; d++) m[d] = 1;
	else if (vers == 1) for (uint32_t s = 0; s < de; s++) m[s] = 1.0f / de;
	else if (vers == 2 && de > 2) { // avant, centre et arrieres attenues
		SonFmt f = {0, de, 32, 4, de * 4, 0, true};
		for (uint32_t s = 0; s < de; s++) {
			float un[SON_CANAUX] = {0}, lr[2];
			un[s] = 1;
			son_trame(&f, (const uint8_t *)un, lr);
			m[s] = lr[0]; m[de + s] = lr[1];
		}
	} else for (uint32_t c = 0; c < de && c < vers; c++) m[c * de + c] = 1;
}
static void filtrer(Voix *v, float *b, int n) {
	float F = v->filtre.freq, q = v->filtre.unsurq;
	if (v->rate && v->rate != SON_HZ) F = 2 * sinf(fminf(asinf(fminf(F / 2, 1)) * v->rate / SON_HZ, (float)M_PI / 6)); // la frequence est donnee pour celle de la voix
	for (uint32_t c = 0; c < v->ch; c++) {
		float bas = v->f_bas[c], bande = v->f_bande[c];
		for (int i = 0; i < n; i++) {
			float x = b[i * v->ch + c];
			bas += F * bande;
			float haut = x - bas - q * bande;
			bande += F * haut;
			b[i * v->ch + c] = v->filtre.type == 0 ? bas : v->filtre.type == 1 ? bande : v->filtre.type == 2 ? haut : haut + bas;
		}
		v->f_bas[c] = bas; v->f_bande[c] = bande;
	}
}
// Envoie n trames d'une voix vers ses sorties.
static void envoyer(Voix *v, const float *b, int n) {
	Moteur *m = v->m;
	int ns = v->nsorties < 0 ? 1 : v->nsorties;
	for (int i = 0; i < ns; i++) {
		Voix *d = v->nsorties < 0 ? m->maitre : v->sorties[i].v;
		if (!d || d->mort || !d->bus) continue;
		float mat[SON_CANAUX * SON_CANAUX];
		const float *x = v->nsorties < 0 ? NULL : v->sorties[i].mat;
		if (!x) { matrice_defaut(mat, v->ch, d->ch); x = mat; }
		for (uint32_t s = 0; s < v->ch; s++) {
			float g = v->volume * v->vol_ch[s];
			for (uint32_t c = 0; c < d->ch; c++) {
				float k = g * x[c * v->ch + s];
				if (k != 0) for (int j = 0; j < n; j++) d->bus[j * d->ch + c] += b[j * v->ch + s] * k;
			}
		}
	}
}
static bool xa_actif(Source *s) {
	Moteur *m = (Moteur *)s;
	if (!m->en_marche || !m->maitre) return false;
	for (Voix *v = m->voix; v; v = v->next) if (v->type == V_SOURCE && !v->mort && v->joue) return true;
	return false;
}
static void liberer_voix(Voix *v) {
	for (int i = 0; i < SORTIES; i++) free(v->sorties[i].mat);
	free(v->bus);
	free(v);
}
static void xa_avant(Source *s) {
	Moteur *m = (Moteur *)s;
	if (!son_en_attente()) for (Voix **p = &m->voix; *p;) { // les voix detruites, quand plus aucun rappel ne les vise
		Voix *v = *p;
		if (v->mort) { *p = v->next; liberer_voix(v); } else p = &v->next;
	}
	for (int i = 0; i < 8; i++) if (m->rappels[i]) son_apres(r_moteur, m, 0, (uintptr_t)m->rappels[i]);
	for (Voix *v = m->voix; v; v = v->next) {
		if (v->type != V_SOURCE || v->mort || !v->joue || !v->rappels) continue;
		uint64_t besoin = (uint64_t)(SON_BLOC * (double)v->rate * v->ratio / SON_HZ) + 2, a = 0;
		for (int i = 0; i < v->n && a < besoin; i++) {
			__typeof__(*v->file) *b = &v->file[(v->tete + i) % FILE_MAX];
			a += b->restant ? besoin : b->fin - (b->commence ? v->at : b->debut);
		}
		son_apres(r_voix, v, 0, a < besoin ? (besoin - a) * v->f.bloc : 0);
	}
}
static void xa_rendre(Source *s, float *mix) {
	Moteur *m = (Moteur *)s;
	float b[SON_BLOC * SON_CANAUX];
	for (Voix *v = m->voix; v; v = v->next) if (v->bus && !v->mort) memset(v->bus, 0, SON_BLOC * v->ch * sizeof(float));
	for (Voix *v = m->voix; v; v = v->next) {
		if (v->type != V_SOURCE || v->mort || !v->joue) continue;
		int n = son_reech(&v->r, (double)v->rate * v->ratio / SON_HZ, v->ch, xa_trame, v, b, SON_BLOC);
		if (n) { if (v->drapeaux & 8) filtrer(v, b, n); envoyer(v, b, n); }
		rappel(v, 1, NULL);
	}
	if (!m->maitre) return;
	// les sous-mixages, dans l'ordre de leur etage
	for (int dernier = -1;;) {
		int etage = 0x7fffffff;
		for (Voix *v = m->voix; v; v = v->next) if (v->type == V_MIX && !v->mort && v->etage > dernier && v->etage < etage) etage = v->etage;
		if (etage == 0x7fffffff) break;
		for (Voix *v = m->voix; v; v = v->next) if (v->type == V_MIX && !v->mort && v->etage == etage) {
			if (v->drapeaux & 8) filtrer(v, v->bus, SON_BLOC);
			envoyer(v, v->bus, SON_BLOC);
		}
		dernier = etage;
	}
	Voix *v = m->maitre;
	float mat[SON_CANAUX * 2];
	matrice_defaut(mat, v->ch, 2);
	if (v->ch == 1) mat[0] = mat[1] = 1;
	for (uint32_t c = 0; c < v->ch; c++) {
		float g = v->volume * v->vol_ch[c];
		for (int j = 0; j < SON_BLOC; j++) { mix[j * 2] += v->bus[j * v->ch + c] * g * mat[c]; mix[j * 2 + 1] += v->bus[j * v->ch + c] * g * mat[v->ch + c]; }
	}
	for (int i = 0; i < 8; i++) if (m->rappels[i]) son_apres(r_moteur, m, 1, (uintptr_t)m->rappels[i]);
}

// --- methodes communes aux voix -------------------------------------------------------------------------------------
static uint32_t canaux_de(const Voix *d, const Voix *v) { return d ? d->ch : v->m->maitre ? v->m->maitre->ch : 2; }
static WINAPI void v_details(Voix *v, uint32_t *d) {
	if (v->m->version < 28) { d[0] = v->drapeaux; d[1] = v->ch; d[2] = v->rate; }
	else { d[0] = v->drapeaux; d[1] = v->drapeaux; d[2] = v->ch; d[3] = v->rate; }
}
static long sorties(Voix *v, const Envois *l) {
	if (l && (l->n > SORTIES || (l->n && !l->envois))) return E_INVALID;
	for (uint32_t i = 0; l && i < l->n; i++) {
		Voix *d = l->envois[i].sortie;
		if (!d || d->type == V_SOURCE || d->m != v->m || d == v || (v->type == V_MIX && d->type == V_MIX && d->etage <= v->etage)) return XA_APPEL;
	}
	for (int i = 0; i < SORTIES; i++) { free(v->sorties[i].mat); v->sorties[i].mat = NULL; v->sorties[i].v = NULL; }
	v->nsorties = l ? (int)l->n : -1;
	for (uint32_t i = 0; l && i < l->n; i++) v->sorties[i].v = l->envois[i].sortie;
	return S_OK;
}
static WINAPI long v_set_outputs(Voix *v, const Envois *l) {
	if (v->type == V_MAITRE) return XA_APPEL;
	son_verrou(); long r = sorties(v, l); son_deverrou();
	return r;
}
static WINAPI long v_set_chain(Voix *v, const Chaine *c) { return c && c->n ? E_NOTIMPL : S_OK; }
static WINAPI long v_effet(Voix *v, uint32_t i, uint32_t op) { return XA_APPEL; }
static WINAPI void v_effet_etat(Voix *v, uint32_t i, BOOL *e) { if (e) *e = 0; }
static WINAPI long v_effet_set(Voix *v, uint32_t i, const void *p, uint32_t n, uint32_t op) { return XA_APPEL; }
static WINAPI long v_effet_get(Voix *v, uint32_t i, void *p, uint32_t n) { return XA_APPEL; }
static WINAPI long v_set_filter(Voix *v, const Filtre *f, uint32_t op) {
	if (!(v->drapeaux & 8)) return XA_APPEL;
	if (!f || f->type < 0 || f->type > 3 || !(f->freq >= 0 && f->freq <= 1) || !(f->unsurq > 0 && f->unsurq <= 1.5f)) return E_INVALID;
	son_verrou(); v->filtre = *f; son_deverrou();
	return S_OK;
}
static WINAPI void v_get_filter(Voix *v, Filtre *f) { if (f) *f = v->filtre; }
static WINAPI long v_set_ofilter(Voix *v, Voix *d, const Filtre *f, uint32_t op) { return XA_APPEL; }
static WINAPI void v_get_ofilter(Voix *v, Voix *d, Filtre *f) { if (f) *f = (Filtre){0, 1, 1}; }
static WINAPI long v_set_volume(Voix *v, float g, uint32_t op) { if (!(g >= -16777216.0f && g <= 16777216.0f)) return E_INVALID; v->volume = g; return S_OK; }
static WINAPI void v_get_volume(Voix *v, float *g) { if (g) *g = v->volume; }
static WINAPI long v_set_chvol(Voix *v, uint32_t n, const float *g, uint32_t op) {
	if (n != v->ch || !g) return XA_APPEL;
	son_verrou(); memcpy(v->vol_ch, g, n * sizeof *g); son_deverrou();
	return S_OK;
}
static WINAPI void v_get_chvol(Voix *v, uint32_t n, float *g) { if (n == v->ch && g) memcpy(g, v->vol_ch, n * sizeof *g); }
static int sortie_de(Voix *v, Voix **d) { // indice de l'envoi vise ; NULL : le seul
	if (v->nsorties < 0) { if (*d && *d != v->m->maitre) return -1; *d = v->m->maitre; return *d ? 0 : -1; }
	if (!*d && v->nsorties == 1) *d = v->sorties[0].v;
	for (int i = 0; i < v->nsorties; i++) if (v->sorties[i].v == *d) return i;
	return -1;
}
static WINAPI long v_set_matrix(Voix *v, Voix *d, uint32_t de, uint32_t vers, const float *m, uint32_t op) {
	son_verrou();
	long r = S_OK;
	int i = v->type == V_MAITRE || !m ? -1 : sortie_de(v, &d);
	if (i < 0 || de != v->ch || vers != canaux_de(d, v)) r = XA_APPEL;
	if (!r && v->nsorties < 0) { v->nsorties = 1; v->sorties[0].v = v->m->maitre; }
	if (!r) {
		float *x = v->sorties[i].mat ? v->sorties[i].mat : malloc(de * vers * sizeof *x);
		if (x) memcpy(x, m, de * vers * sizeof *x), v->sorties[i].mat = x; else r = E_MEMORY;
	}
	son_deverrou();
	return r;
}
static WINAPI void v_get_matrix(Voix *v, Voix *d, uint32_t de, uint32_t vers, float *m) {
	son_verrou();
	int i = v->type == V_MAITRE || !m ? -1 : sortie_de(v, &d);
	if (i >= 0 && de == v->ch && vers == canaux_de(d, v)) {
		if (v->nsorties >= 0 && v->sorties[i].mat) memcpy(m, v->sorties[i].mat, de * vers * sizeof *m);
		else matrice_defaut(m, de, vers);
	}
	son_deverrou();
}
static WINAPI void v_destroy(Voix *v) {
	son_verrou();
	Moteur *m = v->m;
	// comme Windows : une voix qui recoit encore le son d'une autre n'est pas detruite
	for (Voix *o = m->voix; o; o = o->next) {
		if (o->mort || o == v) continue;
		for (int i = 0; i < o->nsorties; i++) if (o->sorties[i].v == v) { son_deverrou(); return; }
	}
	v->mort = true; v->joue = false;
	if (m->maitre == v) m->maitre = NULL;
	son_deverrou();
	son_attendre_rappels();
}
#define VOIX (void *)v_details, (void *)v_set_outputs, (void *)v_set_chain, (void *)v_effet, (void *)v_effet, (void *)v_effet_etat, (void *)v_effet_set, (void *)v_effet_get, \
	(void *)v_set_filter, (void *)v_get_filter, (void *)v_set_ofilter, (void *)v_get_ofilter, (void *)v_set_volume, (void *)v_get_volume, (void *)v_set_chvol, (void *)v_get_chvol, \
	(void *)v_set_matrix, (void *)v_get_matrix, (void *)v_destroy

// --- voix source -------------------------------------------------------------------------------------------------------
static WINAPI long s_start(Voix *v, uint32_t drapeaux, uint32_t op) {
	son_verrou(); v->joue = true; son_deverrou();
	son_demarrer();
	return S_OK;
}
static WINAPI long s_stop(Voix *v, uint32_t drapeaux, uint32_t op) { son_verrou(); v->joue = false; son_deverrou(); return S_OK; }
static WINAPI long s_submit(Voix *v, const Tampon *t, const void *wma) {
	if (!t || !t->data || !t->octets || wma) return XA_APPEL;
	uint32_t n = t->octets / v->f.bloc;
	uint32_t debut = t->debut, fin = t->longueur ? t->debut + t->longueur : n;
	if (debut >= n || fin > n || fin <= debut || t->boucles > INFINI) return XA_APPEL;
	uint32_t a = 0, b = 0;
	if (t->boucles) {
		a = t->boucle_debut;
		b = t->boucle_longueur ? a + t->boucle_longueur : fin;
		if (a >= fin || b > fin || b <= a || b <= debut) return XA_APPEL;
	} else if (t->boucle_debut || t->boucle_longueur) return XA_APPEL;
	son_verrou();
	long r = v->n == FILE_MAX ? XA_APPEL : S_OK;
	if (!r) {
		__typeof__(*v->file) *e = &v->file[(v->tete + v->n++) % FILE_MAX];
		e->t = *t; e->debut = debut; e->fin = fin; e->boucle_a = a; e->boucle_b = b; e->restant = t->boucles; e->commence = false;
	}
	bool joue = v->joue;
	son_deverrou();
	if (!r && joue) son_demarrer();
	return r;
}
static WINAPI long s_flush(Voix *v) {
	son_verrou();
	int garde = v->joue && v->n && v->file[v->tete].commence ? 1 : 0; // le tampon en cours de lecture reste
	for (int i = garde; i < v->n; i++) rappel(v, 4, v->file[(v->tete + i) % FILE_MAX].t.ctx);
	v->n = garde;
	if (!garde) { memset(&v->r, 0, sizeof v->r); v->joues = 0; }
	son_deverrou();
	son_demarrer(); // pour rendre les tampons (OnBufferEnd)
	return S_OK;
}
static WINAPI long s_discontinuity(Voix *v) {
	son_verrou();
	if (v->n) v->file[(v->tete + v->n - 1) % FILE_MAX].t.flags |= DRAPEAU_FIN;
	son_deverrou();
	return S_OK;
}
static WINAPI long s_exit_loop(Voix *v, uint32_t op) { son_verrou(); if (v->n) v->file[v->tete].restant = 0; son_deverrou(); return S_OK; }
static void etat(Voix *v, Etat *e, bool sans_joues) {
	son_verrou();
	e->ctx = v->n && v->file[v->tete].commence ? v->file[v->tete].t.ctx : NULL;
	e->en_file = v->n;
	if (!sans_joues) e->joues = v->joues > (uint64_t)v->r.n ? v->joues - v->r.n : 0;
	son_deverrou();
}
static WINAPI void s_state27(Voix *v, Etat *e) { if (e) etat(v, e, false); }
static WINAPI void s_state(Voix *v, Etat *e, uint32_t drapeaux) { if (e) etat(v, e, drapeaux & 0x100); }
static WINAPI long s_set_ratio(Voix *v, float r, uint32_t op) {
	if (v->drapeaux & 2) return XA_APPEL; // XAUDIO2_VOICE_NOPITCH
	if (!(r == r)) return E_INVALID;
	v->ratio = r < 1 / 1024.0f ? 1 / 1024.0f : r > v->ratio_max ? v->ratio_max : r;
	return S_OK;
}
static WINAPI void s_get_ratio(Voix *v, float *r) { if (r) *r = v->ratio; }
static WINAPI long s_set_rate(Voix *v, uint32_t hz) {
	if (hz < 1000 || hz > 200000) return E_INVALID;
	son_verrou();
	long r = v->n && v->m->version >= 28 ? XA_APPEL : S_OK; // 2.7 l'accepte (constate)
	if (!r) v->rate = hz;
	son_deverrou();
	return r;
}
static const void *const source27_v[] = {VOIX, (void *)s_start, (void *)s_stop, (void *)s_submit, (void *)s_flush, (void *)s_discontinuity, (void *)s_exit_loop, (void *)s_state27, (void *)s_set_ratio, (void *)s_get_ratio, (void *)s_set_rate};
static const void *const source_v[] = {VOIX, (void *)s_start, (void *)s_stop, (void *)s_submit, (void *)s_flush, (void *)s_discontinuity, (void *)s_exit_loop, (void *)s_state, (void *)s_set_ratio, (void *)s_get_ratio, (void *)s_set_rate};
static const void *const mix_v[] = {VOIX};
static WINAPI long v_mask(Voix *v, DWORD *m) {
	static const DWORD t[9] = {0, 4, 3, 7, 0x33, 0x37, 0x3f, 0x13f, 0x63f};
	if (!m) return E_INVALID;
	*m = t[v->ch];
	return S_OK;
}
static const void *const maitre_v[] = {VOIX, (void *)v_mask};

// --- IXAudio2 --------------------------------------------------------------------------------------------------------
static Voix *voix_nouvelle(Moteur *m, int type, const void *const *v, uint32_t ch, uint32_t rate, uint32_t drapeaux) {
	Voix *x = calloc(1, sizeof *x);
	if (!x) return NULL;
	x->v = v; x->m = m; x->type = type; x->ch = ch; x->rate = rate; x->drapeaux = drapeaux;
	x->volume = 1; x->nsorties = -1; x->ratio = 1; x->ratio_max = 2; x->filtre = (Filtre){0, 1, 1};
	for (int i = 0; i < SON_CANAUX; i++) x->vol_ch[i] = 1;
	if (type != V_SOURCE && !(x->bus = calloc(SON_BLOC * ch, sizeof(float)))) { free(x); return NULL; }
	return x;
}
static void brancher(Moteur *m, Voix *x) { // a la fin : l'ordre de creation
	Voix **p = &m->voix;
	while (*p) p = &(*p)->next;
	*p = x;
}
static WINAPI long x_source(Moteur *m, Voix **out, const uint8_t *w, uint32_t drapeaux, float ratio_max, void *rappels, const Envois *l, const Chaine *c) {
	if (!out) return E_POINTER;
	*out = NULL;
	SonFmt f;
	if (!w) return E_INVALID;
	if (!son_format(w, &f)) return XA_FORMAT;
	if (!(ratio_max >= 1 / 1024.0f && ratio_max <= 1024)) return XA_APPEL;
	if (c && c->n) return E_NOTIMPL;
	Voix *v = voix_nouvelle(m, V_SOURCE, m->version < 28 ? source27_v : source_v, f.ch, f.rate, drapeaux);
	if (!v) return E_MEMORY;
	v->f = f; v->rappels = rappels; v->ratio_max = ratio_max;
	memcpy(v->wfx, w, *(const uint16_t *)w == 1 ? 16 : 40);
	son_verrou();
	long r = sorties(v, l);
	if (!r) brancher(m, v);
	son_deverrou();
	if (r) { liberer_voix(v); return r; }
	*out = v;
	return S_OK;
}
static WINAPI long x_submix(Moteur *m, Voix **out, uint32_t ch, uint32_t rate, uint32_t drapeaux, uint32_t etage, const Envois *l, const Chaine *c) {
	if (!out) return E_POINTER;
	*out = NULL;
	if (!ch || ch > SON_CANAUX || rate < 1000 || rate > 200000 || etage > 0x7ffffff0) return XA_APPEL;
	if (c && c->n) return E_NOTIMPL;
	Voix *v = voix_nouvelle(m, V_MIX, mix_v, ch, rate, drapeaux);
	if (!v) return E_MEMORY;
	v->etage = etage;
	v->rate = rate;
	son_verrou();
	long r = sorties(v, l);
	if (!r) brancher(m, v);
	son_deverrou();
	if (r) { liberer_voix(v); return r; }
	*out = v;
	return S_OK;
}
static long maitre(Moteur *m, Voix **out, uint32_t ch, uint32_t rate, uint32_t drapeaux, const Chaine *c) {
	if (!out) return E_POINTER;
	*out = NULL;
	if (ch > SON_CANAUX || (rate && (rate < 1000 || rate > 200000))) return E_INVALID;
	if (c && c->n) return E_NOTIMPL;
	if (!son_disponible()) return E_NOTFOUND;
	son_verrou();
	long r = m->maitre ? XA_APPEL : S_OK;
	if (!r) {
		Voix *v = voix_nouvelle(m, V_MAITRE, maitre_v, ch ? ch : 2, rate ? rate : SON_HZ, drapeaux);
		if (v) { brancher(m, v); m->maitre = *out = v; }
		else r = E_MEMORY;
	}
	son_deverrou();
	return r;
}
static WINAPI long x_master27(Moteur *m, Voix **out, uint32_t ch, uint32_t rate, uint32_t drapeaux, uint32_t device, const Chaine *c) {
	return device ? E_INVALID : maitre(m, out, ch, rate, drapeaux, c);
}
static WINAPI long x_master(Moteur *m, Voix **out, uint32_t ch, uint32_t rate, uint32_t drapeaux, const wchar16 *device, const Chaine *c, int categorie) { return maitre(m, out, ch, rate, drapeaux, c); }
static const char *const id_xa27[] = {"8bcf1f58-9fe7-4583-8ac6-e2adc465c8bb", NULL};
static const char *const id_xa28[] = {"60d8dac8-5aa1-4e8e-b597-2f5e2883d484", "2b02e3cf-2e0b-4ec3-be45-1b2a3fe7210d", NULL};
static WINAPI long x_qi(void *p, const void *iid, void **out);
#define MOTEUR(p) ((Moteur *)((char *)(p) - __builtin_offsetof(Moteur, v)))
static WINAPI uint32_t x_addref(void *p) { return ++MOTEUR(p)->refs; }
static void xa_liberer(Source *s) {
	Moteur *m = (Moteur *)s;
	for (Voix *v = m->voix, *n; v; v = n) { n = v->next; liberer_voix(v); }
	free(m);
}
static WINAPI uint32_t x_release(void *p) {
	Moteur *m = MOTEUR(p);
	int r = --m->refs;
	if (!r) {
		son_verrou();
		m->en_marche = false;
		for (Voix *v = m->voix; v; v = v->next) v->mort = true;
		memset(m->rappels, 0, sizeof m->rappels);
		son_deverrou();
		son_attendre_rappels();
		son_verrou();
		son_retirer(&m->s);
		son_deverrou();
	}
	return r;
}
static WINAPI long x_qi(void *p, const void *iid, void **out) { return com_demande(p, iid, out, MOTEUR(p)->version < 28 ? id_xa27 : id_xa28); }
static WINAPI long x_register(void *p, void *cb) {
	Moteur *m = MOTEUR(p);
	if (!cb) return E_POINTER;
	son_verrou();
	int i = 0;
	while (i < 8 && m->rappels[i] && m->rappels[i] != cb) i++;
	if (i < 8) m->rappels[i] = cb;
	son_deverrou();
	return i < 8 ? S_OK : E_MEMORY;
}
static WINAPI void x_unregister(void *p, void *cb) {
	Moteur *m = MOTEUR(p);
	son_verrou();
	for (int i = 0; i < 8; i++) if (m->rappels[i] == cb) m->rappels[i] = NULL;
	son_deverrou();
	son_attendre_rappels();
}
static WINAPI long m_start(void *p) { son_verrou(); MOTEUR(p)->en_marche = true; son_deverrou(); son_demarrer(); return S_OK; }
static WINAPI void m_stop(void *p) { son_verrou(); MOTEUR(p)->en_marche = false; son_deverrou(); }
static WINAPI long m_commit(void *p, uint32_t op) { return S_OK; } // les changements « differes » sont deja faits
static WINAPI void m_perf(void *p, uint8_t *d) {
	if (!d) return;
	memset(d, 0, 64);
	uint32_t lat = son_latence(), actives = 0, total = 0, mixes = 0;
	son_verrou();
	for (Voix *v = MOTEUR(p)->voix; v; v = v->next) {
		if (v->mort) continue;
		if (v->type == V_SOURCE) total++, actives += v->joue;
		mixes += v->type == V_MIX;
	}
	son_deverrou();
	memcpy(d + 28, &lat, 4); memcpy(d + 36, &actives, 4); memcpy(d + 40, &total, 4); memcpy(d + 44, &mixes, 4);
}
static WINAPI void m_debug(void *p, const void *c, void *r) {}
static WINAPI long m_count(void *p, uint32_t *n) { if (!n) return E_POINTER; *n = son_disponible(); return S_OK; }
static WINAPI long m_device(void *p, uint32_t i, uint8_t *d) {
	if (!d) return E_POINTER;
	if (i >= (uint32_t)son_disponible()) return E_INVALID;
	memset(d, 0, 1068);
	u8_to_u16("{b17e7050-0001-4000-8000-beret0000001}", -1, (wchar16 *)d, 255);
	u8_to_u16("Haut-parleurs (BeretOS)", -1, (wchar16 *)(d + 512), 255);
	uint32_t role = 0xf; // peripherique par defaut pour tout
	memcpy(d + 1024, &role, 4);
	static const uint8_t fmt[40] = {0xfe, 0xff, 2, 0, 0x80, 0xbb, 0, 0, 0, 0xdc, 5, 0, 8, 0, 32, 0, 22, 0, 32, 0, 3, 0, 0, 0, 3, 0, 0, 0, 0, 0, 0x10, 0, 0x80, 0, 0, 0xaa, 0, 0x38, 0x9b, 0x71};
	memcpy(d + 1028, fmt, 40);
	return S_OK;
}
static WINAPI long m_init(void *p, uint32_t drapeaux, uint32_t processeur) { return S_OK; }
// Les methodes de creation recoivent l'objet COM (l'adresse de v) : on la ramene au moteur.
static WINAPI long y_source(void *p, Voix **o, const uint8_t *w, uint32_t d, float r, void *cb, const Envois *l, const Chaine *c) { return x_source(MOTEUR(p), o, w, d, r, cb, l, c); }
static WINAPI long y_submix(void *p, Voix **o, uint32_t ch, uint32_t hz, uint32_t d, uint32_t e, const Envois *l, const Chaine *c) { return x_submix(MOTEUR(p), o, ch, hz, d, e, l, c); }
static WINAPI long y_master27(void *p, Voix **o, uint32_t ch, uint32_t hz, uint32_t d, uint32_t dev, const Chaine *c) { return x_master27(MOTEUR(p), o, ch, hz, d, dev, c); }
static WINAPI long y_master(void *p, Voix **o, uint32_t ch, uint32_t hz, uint32_t d, const wchar16 *dev, const Chaine *c, int cat) { return x_master(MOTEUR(p), o, ch, hz, d, dev, c, cat); }
static const void *const v27[] = {(void *)x_qi, (void *)x_addref, (void *)x_release, (void *)m_count, (void *)m_device, (void *)m_init, (void *)x_register, (void *)x_unregister,
	(void *)y_source, (void *)y_submix, (void *)y_master27, (void *)m_start, (void *)m_stop, (void *)m_commit, (void *)m_perf, (void *)m_debug};
static const void *const v28[] = {(void *)x_qi, (void *)x_addref, (void *)x_release, (void *)x_register, (void *)x_unregister,
	(void *)y_source, (void *)y_submix, (void *)y_master, (void *)m_start, (void *)m_stop, (void *)m_commit, (void *)m_perf, (void *)m_debug};
static Moteur *moteur(int version) {
	Moteur *m = calloc(1, sizeof *m);
	if (!m) return NULL;
	m->s = (Source){.rendre = xa_rendre, .actif = xa_actif, .avant = xa_avant, .liberer = xa_liberer};
	m->v = version < 28 ? v27 : v28; m->refs = 1; m->version = version; m->en_marche = true;
	son_verrou();
	son_ajouter(&m->s);
	son_deverrou();
	return m;
}
long xaudio_classe(const Guid *clsid, const void *iid, void **out) {
	Moteur *m = moteur(27);
	if (!m) return E_MEMORY;
	long r = x_qi(&m->v, iid, out);
	x_release(&m->v);
	return r;
}
W(long, XAudio2Create, void **out, uint32_t drapeaux, uint32_t processeur) {
	if (!out) return E_POINTER;
	Moteur *m = moteur(29);
	*out = m ? (void *)&m->v : NULL;
	return m ? S_OK : E_MEMORY;
}
W(long, XAudio2CreateWithVersionInfo, void **out, uint32_t drapeaux, uint32_t processeur, DWORD version) { return w_XAudio2Create(out, drapeaux, processeur); }
ALIAS_AS("xaudio2_8#1", w_XAudio2Create) ALIAS_AS("xaudio2_9#1", w_XAudio2Create)
W(long, XAudio2CreateReverb, void **out, uint32_t f) { if (out) *out = NULL; return E_NOTIMPL; }
W(long, XAudio2CreateVolumeMeter, void **out, uint32_t f) { if (out) *out = NULL; return E_NOTIMPL; }
W(long, CreateAudioReverb, void **out) { if (out) *out = NULL; return E_NOTIMPL; }
W(long, CreateAudioVolumeMeter, void **out) { if (out) *out = NULL; return E_NOTIMPL; }

// --- X3DAudio ----------------------------------------------------------------------------------------------------------
#pragma pack(push, 1)
typedef struct { float x, y, z; } V3;
typedef struct { float d, v; } Point3;
typedef struct { const Point3 *p; uint32_t n; } Courbe;
typedef struct { V3 avant, haut, position, vitesse; const void *cone; } Auditeur;
typedef struct { const void *cone; V3 avant, haut, position, vitesse; float rayon, angle; uint32_t canaux; float rayon_canaux; const float *azimuts; const Courbe *volume, *lfe, *lpf_direct, *lpf_reverb, *reverb; float echelle, doppler; } Emetteur;
typedef struct { float *matrice, *retards; uint32_t de, vers; float lpf_direct, lpf_reverb, reverb, doppler, angle, distance, v_emetteur, v_auditeur; } Reglages;
#pragma pack(pop)
typedef struct { uint32_t masque; float c; } Poignee3;
static float courbe(const Courbe *c, float x, float defaut) {
	if (!c || !c->n) return defaut;
	if (x <= c->p[0].d) return c->p[0].v;
	for (uint32_t i = 1; i < c->n; i++) if (x <= c->p[i].d) return c->p[i - 1].v + (c->p[i].v - c->p[i - 1].v) * (x - c->p[i - 1].d) / (c->p[i].d - c->p[i - 1].d);
	return c->p[c->n - 1].v;
}
static float scalaire(V3 a, V3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
CDECL_W(long, X3DAudioInitialize, uint32_t masque, float vitesse_son, uint8_t *poignee) {
	if (!poignee || !masque || !(vitesse_son >= 1e-7f)) return E_INVALID;
	memset(poignee, 0, 20);
	memcpy(poignee, &(Poignee3){masque, vitesse_son}, 8);
	return S_OK;
}
// Panoramique a puissance constante entre les haut-parleurs gauche et droit, attenuation en 1/distance ou selon la
// courbe du programme, effet Doppler. Les cones et les filtres ne sont pas calcules.
CDECL_W(void, X3DAudioCalculate, const uint8_t *poignee, const Auditeur *a, const Emetteur *e, uint32_t drapeaux, Reglages *r) {
	if (!poignee || !a || !e || !r) return;
	Poignee3 h;
	memcpy(&h, poignee, 8);
	V3 haut = a->haut, avant = a->avant;
	V3 d = {e->position.x - a->position.x, e->position.y - a->position.y, e->position.z - a->position.z};
	V3 droite = {haut.y * avant.z - haut.z * avant.y, haut.z * avant.x - haut.x * avant.z, haut.x * avant.y - haut.y * avant.x};
	float dist = sqrtf(scalaire(d, d)), x = 0, z = 0;
	if (dist > 1e-6f) x = scalaire(d, droite) / dist, z = scalaire(d, avant) / dist;
	float n = dist / (e->echelle > 0 ? e->echelle : 1);
	if (drapeaux & 1 && r->matrice && r->de && r->vers) {
		float g = courbe(e->volume, n, n <= 1 ? 1 : 1 / n);
		float pan = fmaxf(-1, fminf(1, x)), gauche = cosf((pan + 1) * (float)M_PI / 4) * g, dr = sinf((pan + 1) * (float)M_PI / 4) * g;
		for (uint32_t c = 0; c < r->vers; c++) for (uint32_t s = 0; s < r->de; s++)
			r->matrice[c * r->de + s] = r->vers == 1 ? g : c == 0 ? gauche : c == 1 ? dr : 0;
	}
	if (drapeaux & 2 && r->retards) for (uint32_t c = 0; c < r->vers; c++) r->retards[c] = 0;
	if (drapeaux & 4) r->lpf_direct = courbe(e->lpf_direct, n, 1);
	if (drapeaux & 8) r->lpf_reverb = courbe(e->lpf_reverb, n, 1);
	if (drapeaux & 0x10) r->reverb = courbe(e->reverb, n, 0);
	float ve = 0, va = 0;
	if (dist > 1e-6f) ve = -scalaire(e->vitesse, d) / dist, va = -scalaire(a->vitesse, d) / dist; // vers l'auditeur
	if (drapeaux & 0x20) {
		float k = e->doppler, num = h.c + fmaxf(-h.c / 2, -va * k), den = h.c - fminf(h.c / 2, ve * k);
		r->doppler = den > 0 ? num / den : 1;
		r->v_emetteur = ve; r->v_auditeur = va;
	}
	if (drapeaux & 0x40) r->angle = atan2f(fabsf(x), z);
	r->distance = dist;
}
