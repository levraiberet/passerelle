// DirectSound 8 : tampons secondaires (boucle, position, notifications, volume, panoramique, frequence) melanges par
// son.c ; le tampon primaire ne fait que porter le format et le volume general. Pas de 3D ni d'effets.
#include "son.h"
#include <math.h>

#define DS_PARAM E_INVALID
#define DS_FERME HR(0x8878001e)  // CONTROLUNAVAIL
#define DS_APPEL HR(0x88780032)  // INVALIDCALL
#define DS_PRIORITE HR(0x88780046)
#define DS_FORMAT HR(0x88780064)
#define DS_SANS_PILOTE HR(0x88780078)
#define DS_DEJA HR(0x88780082)
#define DS_PAS_INIT HR(0x887800aa)
enum { CAP_PRIMAIRE = 1, CAP_3D = 0x10, CAP_FREQ = 0x20, CAP_PAN = 0x40, CAP_VOL = 0x80, CAP_NOTIF = 0x100, CAP_FX = 0x200 };

typedef struct { _Atomic int refs; uint32_t n; uint8_t o[]; } Donnees;
typedef struct { uint32_t at; HANDLE event; } Note;
typedef struct Ds Ds;
typedef struct Tampon {
	const void *const *v, *const *notif_v; // les deux faces COM : v doit rester en tete
	Source s;
	_Atomic int refs;
	Ds *ds;
	DWORD caps;
	SonFmt f;
	uint8_t wfx[40];
	Donnees *d;
	uint32_t trames, at;
	bool joue, boucle;
	int volume, pan;
	uint32_t freq; // 0 : celle du format
	Note *notes;
	uint32_t nnotes;
	Reech r;
} Tampon;
struct Ds { const void *const *v; _Atomic int refs; int niveau; bool init; Tampon *primaire; };

static bool ds_trame(void *ctx, float *lr) {
	Tampon *t = ctx;
	if (!t->joue) return false;
	if (t->at >= t->trames) {
		if (!t->boucle) return false;
		t->at = 0;
	}
	son_trame(&t->f, t->d->o + (size_t)t->at++ * t->f.bloc, lr);
	return true;
}
// Signale les positions de notification franchies : [de, de + octets[ modulo la taille.
static void signaler(Tampon *t, uint32_t de, uint32_t octets) {
	for (uint32_t i = 0; i < t->nnotes; i++) {
		uint32_t a = t->notes[i].at;
		if (a < t->d->n && (a + t->d->n - de) % t->d->n < octets) event_set(t->notes[i].event, 1);
	}
}
static void arreter(Tampon *t) {
	t->joue = false;
	for (uint32_t i = 0; i < t->nnotes; i++) if (t->notes[i].at == ~0u) event_set(t->notes[i].event, 1); // DSBPN_OFFSETSTOP
}
static float gain(int centiemes_db) { return centiemes_db <= -10000 ? 0 : powf(10, centiemes_db / 2000.0f); }
#define DE_SOURCE(p) ((Tampon *)((char *)(p) - __builtin_offsetof(Tampon, s)))
static void ds_rendre(Source *s, float *mix) {
	Tampon *t = DE_SOURCE(s);
	float b[SON_BLOC * 2];
	uint32_t avant = t->at, hz = t->freq ? t->freq : t->f.rate;
	bool boucle = t->boucle;
	int n = son_reech(&t->r, (double)hz / SON_HZ, 2, ds_trame, t, b, SON_BLOC);
	int v = t->ds->primaire ? t->ds->primaire->volume : 0;
	float g = gain(t->volume + v) * gain(t->pan > 0 ? -t->pan : 0), d = gain(t->volume + v) * gain(t->pan < 0 ? t->pan : 0);
	for (int i = 0; i < n; i++) mix[i * 2] += b[i * 2] * g, mix[i * 2 + 1] += b[i * 2 + 1] * d;
	uint32_t lu = boucle && t->at < avant ? t->trames - avant + t->at : t->at - avant;
	if (n < SON_BLOC && !boucle && t->at >= t->trames) { // fini : la position revient au debut, comme sous Windows
		signaler(t, avant * t->f.bloc, t->d->n - avant * t->f.bloc);
		t->at = 0;
		memset(&t->r, 0, sizeof t->r);
		arreter(t);
	} else if (lu) signaler(t, (avant % t->trames) * t->f.bloc, lu * t->f.bloc);
}
static bool ds_actif(Source *s) { Tampon *t = DE_SOURCE(s); return t->joue; }
static void ds_liberer(Source *s) {
	Tampon *t = DE_SOURCE(s);
	if (t->d && !--t->d->refs) free(t->d);
	free(t->notes);
	free(t);
}
static const char *const id_tampon[] = {"279afa85-4981-11ce-a521-0020af0be560", "6825a449-7524-4d82-920f-50e36ab3ab1e", NULL};
static WINAPI uint32_t b_addref(Tampon *t) { return ++t->refs; }
static WINAPI uint32_t b_release(Tampon *t) {
	int r = --t->refs;
	if (!r) {
		son_verrou();
		t->joue = false;
		if (t->ds->primaire == t) t->ds->primaire = NULL;
		son_retirer(&t->s);
		son_deverrou();
	}
	return r;
}
static WINAPI long b_qi(Tampon *t, const void *iid, void **out) {
	if (out && iid && t->caps & CAP_NOTIF && guid_est(iid, "b0210783-89cd-11d0-af08-00a0c925cd16")) { t->refs++; *out = &t->notif_v; return S_OK; }
	return com_demande(t, iid, out, id_tampon);
}
static WINAPI long b_caps(Tampon *t, uint32_t *c) {
	if (!c || c[0] < 20) return DS_PARAM;
	c[1] = t->caps | 8; c[2] = t->d ? t->d->n : 0; c[3] = 0; c[4] = 0; // LOCSOFTWARE
	return S_OK;
}
static uint32_t position(Tampon *t) { // trames jouees, la trame d'avance du reechantillonnage en moins
	if (!t->joue || !t->trames) return t->at % (t->trames ? t->trames : 1);
	uint32_t n = t->r.n;
	return (t->at + t->trames - n % t->trames) % t->trames;
}
static WINAPI long b_get_pos(Tampon *t, DWORD *lecture, DWORD *ecriture) {
	if (t->caps & CAP_PRIMAIRE) return DS_PRIORITE;
	son_verrou();
	uint32_t p = position(t) * t->f.bloc, marge = t->joue ? t->f.rate * 15 / 1000 * t->f.bloc : 0;
	if (lecture) *lecture = p;
	if (ecriture) *ecriture = (p + marge) % t->d->n;
	son_deverrou();
	return S_OK;
}
static WINAPI long b_get_format(Tampon *t, void *w, DWORD n, DWORD *ecrit) {
	uint16_t extra = 0, tag;
	memcpy(&tag, t->wfx, 2);
	if (tag != 1) memcpy(&extra, t->wfx + 16, 2);
	DWORD total = 18 + (extra > 22 ? 22 : extra);
	if (!w) { if (!ecrit) return DS_PARAM; *ecrit = total; return S_OK; }
	if (n > total) n = total;
	memcpy(w, t->wfx, n);
	if (ecrit) *ecrit = n;
	return S_OK;
}
static WINAPI long b_get_volume(Tampon *t, int *v) { if (!v) return DS_PARAM; if (!(t->caps & CAP_VOL)) return DS_FERME; *v = t->volume; return S_OK; }
static WINAPI long b_get_pan(Tampon *t, int *v) { if (!v) return DS_PARAM; if (!(t->caps & CAP_PAN)) return DS_FERME; *v = t->pan; return S_OK; }
static WINAPI long b_get_freq(Tampon *t, DWORD *v) { if (!v) return DS_PARAM; if (!(t->caps & CAP_FREQ)) return DS_FERME; *v = t->freq ? t->freq : t->f.rate; return S_OK; }
static WINAPI long b_get_status(Tampon *t, DWORD *s) {
	if (!s) return DS_PARAM;
	son_verrou();
	*s = t->joue ? 1 | (t->boucle ? 4 : 0) : 0;
	son_deverrou();
	return S_OK;
}
static WINAPI long b_initialize(Tampon *t, void *ds, const void *desc) { return DS_DEJA; }
static WINAPI long b_lock(Tampon *t, DWORD at, DWORD n, void **p1, DWORD *n1, void **p2, DWORD *n2, DWORD drapeaux) {
	if (t->caps & CAP_PRIMAIRE) return DS_PRIORITE;
	if (!p1 || !n1) return DS_PARAM;
	if (drapeaux & 1) { DWORD e; b_get_pos(t, NULL, &e); at = e; }
	if (drapeaux & 2) n = t->d->n;
	if (at >= t->d->n || !n || n > t->d->n) return DS_PARAM;
	DWORD a = n > t->d->n - at ? t->d->n - at : n;
	if (a < n && (!p2 || !n2)) n = a;
	*p1 = t->d->o + at; *n1 = a;
	if (p2) *p2 = n > a ? t->d->o : NULL;
	if (n2) *n2 = n - a;
	return S_OK;
}
static WINAPI long b_play(Tampon *t, DWORD reserve, DWORD priorite, DWORD drapeaux) {
	if (t->caps & CAP_PRIMAIRE) return drapeaux & 1 ? S_OK : DS_PARAM;
	son_verrou();
	t->joue = true; t->boucle = drapeaux & 1;
	son_ajouter(&t->s);
	son_deverrou();
	son_demarrer();
	return S_OK;
}
static WINAPI long b_set_pos(Tampon *t, DWORD p) {
	if (t->caps & CAP_PRIMAIRE) return DS_APPEL;
	if (p >= t->d->n) return DS_PARAM;
	son_verrou();
	t->at = p / t->f.bloc;
	memset(&t->r, 0, sizeof t->r);
	son_deverrou();
	return S_OK;
}
static WINAPI long b_set_format(Tampon *t, const void *w) {
	if (!(t->caps & CAP_PRIMAIRE)) return DS_APPEL;
	if (!t->ds->niveau || t->ds->niveau < 2) return DS_PRIORITE;
	SonFmt f;
	if (!son_format(w, &f)) return DS_FORMAT;
	t->f = f;
	memset(t->wfx, 0, sizeof t->wfx);
	memcpy(t->wfx, w, *(const uint16_t *)w == 1 ? 16 : 40);
	return S_OK;
}
static WINAPI long b_set_volume(Tampon *t, int v) { if (!(t->caps & CAP_VOL)) return DS_FERME; if (v > 0 || v < -10000) return DS_PARAM; t->volume = v; return S_OK; }
static WINAPI long b_set_pan(Tampon *t, int v) { if (!(t->caps & CAP_PAN)) return DS_FERME; if (v > 10000 || v < -10000) return DS_PARAM; t->pan = v; return S_OK; }
static WINAPI long b_set_freq(Tampon *t, DWORD v) {
	if (!(t->caps & CAP_FREQ)) return DS_FERME;
	if (v && (v < 100 || v > 200000)) return DS_PARAM;
	t->freq = v; // 0 : DSBFREQUENCY_ORIGINAL
	return S_OK;
}
static WINAPI long b_stop(Tampon *t) {
	son_verrou();
	if (t->joue) { t->at = position(t); memset(&t->r, 0, sizeof t->r); arreter(t); }
	son_deverrou();
	return S_OK;
}
static WINAPI long b_unlock(Tampon *t, void *p1, DWORD n1, void *p2, DWORD n2) { return p1 ? S_OK : DS_PARAM; }
static WINAPI long b_restore(Tampon *t) { return S_OK; } // un tampon en memoire n'est jamais perdu
static WINAPI long b_set_fx(Tampon *t, DWORD n, const void *d, DWORD *r) { return n ? DS_FERME : S_OK; }
static WINAPI long b_acquire(Tampon *t, DWORD f, DWORD n, DWORD *r) { return S_OK; }
static WINAPI long b_object(Tampon *t, const void *g, DWORD i, const void *iid, void **out) { if (out) *out = NULL; return HR(0x88781161); } // OBJECTNOTFOUND
static const void *const tampon_v[] = {(void *)b_qi, (void *)b_addref, (void *)b_release, (void *)b_caps, (void *)b_get_pos, (void *)b_get_format, (void *)b_get_volume,
	(void *)b_get_pan, (void *)b_get_freq, (void *)b_get_status, (void *)b_initialize, (void *)b_lock, (void *)b_play, (void *)b_set_pos, (void *)b_set_format,
	(void *)b_set_volume, (void *)b_set_pan, (void *)b_set_freq, (void *)b_stop, (void *)b_unlock, (void *)b_restore, (void *)b_set_fx, (void *)b_acquire, (void *)b_object};
// IDirectSoundNotify : la seconde face du tampon
#define TAMPON(p) ((Tampon *)((char *)(p) - __builtin_offsetof(Tampon, notif_v)))
static WINAPI long n_qi(void *p, const void *iid, void **out) {
	if (out && iid && guid_est(iid, "b0210783-89cd-11d0-af08-00a0c925cd16")) { TAMPON(p)->refs++; *out = p; return S_OK; }
	return b_qi(TAMPON(p), iid, out);
}
static WINAPI uint32_t n_addref(void *p) { return b_addref(TAMPON(p)); }
static WINAPI uint32_t n_release(void *p) { return b_release(TAMPON(p)); }
static WINAPI long n_set(void *p, DWORD n, const Note *notes) {
	Tampon *t = TAMPON(p);
	if (n && !notes) return DS_PARAM;
	if (n > 10000) return DS_PARAM;
	son_verrou();
	long r = S_OK;
	if (t->joue) r = DS_APPEL;
	for (DWORD i = 0; !r && i < n; i++) if (notes[i].at != ~0u && notes[i].at >= t->d->n) r = DS_PARAM;
	Note *c = !r && n ? malloc(n * sizeof *c) : NULL;
	if (!r && n && !c) r = E_MEMORY;
	if (!r) {
		if (n) memcpy(c, notes, n * sizeof *c);
		free(t->notes);
		t->notes = c; t->nnotes = n;
	}
	son_deverrou();
	return r;
}
static const void *const notif_v[] = {(void *)n_qi, (void *)n_addref, (void *)n_release, (void *)n_set};

// --- IDirectSound8 ---------------------------------------------------------------------------------------------------
static Tampon *nouveau(Ds *ds, DWORD caps) {
	Tampon *t = calloc(1, sizeof *t);
	if (!t) return NULL;
	t->s = (Source){.rendre = ds_rendre, .actif = ds_actif, .liberer = ds_liberer};
	t->v = tampon_v; t->notif_v = notif_v; t->refs = 1; t->ds = ds; t->caps = caps;
	return t;
}
static const char *const id_ds[] = {"279afa83-4981-11ce-a521-0020af0be560", "c50a7e93-f395-4834-9ef6-7fa99de50966", NULL};
static WINAPI long d_qi(Ds *d, const void *iid, void **out) { return com_demande(d, iid, out, id_ds); }
static WINAPI uint32_t d_addref(Ds *d) { return ++d->refs; }
static WINAPI uint32_t d_release(Ds *d) { return --d->refs; } // les tampons s'y referent encore : quelques octets gardes
typedef struct { uint32_t taille, drapeaux, octets, reserve; const uint8_t *format; } Desc;
static WINAPI long d_create_buffer(Ds *d, const Desc *desc, Tampon **out, void *outer) {
	if (!out) return DS_PARAM;
	*out = NULL;
	if (!d->init) return DS_PAS_INIT;
	if (outer) return HR(0x80040110);
	if (!desc || (desc->taille != sizeof *desc && desc->taille != sizeof *desc + 16)) return DS_PARAM;
	if (desc->drapeaux & CAP_PRIMAIRE) {
		if (desc->octets || desc->format) return DS_PARAM;
		if (d->primaire) { d->primaire->refs++; *out = d->primaire; return S_OK; }
		Tampon *t = nouveau(d, desc->drapeaux);
		if (!t) return E_MEMORY;
		uint16_t w[9] = {1, 2, SON_HZ, 0, (SON_HZ * 4) & 0xffff, (SON_HZ * 4) >> 16, 4, 16, 0};
		memcpy(t->wfx, w, 18);
		son_format(w, &t->f);
		*out = d->primaire = t;
		return S_OK;
	}
	SonFmt f;
	if (!desc->format) return DS_PARAM;
	if (!son_format(desc->format, &f)) return DS_FORMAT;
	if (desc->octets < 4 || desc->octets > 0x0fffffff) return DS_PARAM;
	uint32_t n = desc->octets - desc->octets % f.bloc;
	if (!n) return DS_PARAM;
	Tampon *t = nouveau(d, desc->drapeaux);
	Donnees *data = calloc(1, sizeof *data + n);
	if (!t || !data) { free(t); free(data); return E_MEMORY; }
	data->refs = 1; data->n = n;
	if (f.bits == 8) memset(data->o, 128, n);
	t->d = data; t->f = f; t->trames = n / f.bloc;
	memcpy(t->wfx, desc->format, *(const uint16_t *)desc->format == 1 ? 16 : 40);
	*out = t;
	return S_OK;
}
static WINAPI long d_caps(Ds *d, uint32_t *c) {
	if (!d->init) return DS_PAS_INIT;
	if (!c || c[0] < 96) return DS_PARAM;
	memset(c + 1, 0, 92);
	c[1] = 0xf5f; // tampons primaire et secondaires, 8 et 16 bits, mono et stereo, frequence continue
	c[2] = 100; c[3] = 200000; c[4] = 1;
	return S_OK;
}
static WINAPI long d_duplicate(Ds *d, Tampon *src, Tampon **out) {
	if (!out) return DS_PARAM;
	*out = NULL;
	if (!src || src->v != tampon_v) return DS_PARAM;
	if (src->caps & (CAP_PRIMAIRE | CAP_FX)) return DS_APPEL;
	Tampon *t = nouveau(d, src->caps);
	if (!t) return E_MEMORY;
	son_verrou();
	t->d = src->d; t->d->refs++;
	t->f = src->f; t->trames = src->trames; t->volume = src->volume; t->pan = src->pan; t->freq = src->freq;
	memcpy(t->wfx, src->wfx, sizeof t->wfx);
	son_deverrou();
	*out = t;
	return S_OK;
}
static WINAPI long d_level(Ds *d, uintptr_t hwnd, DWORD niveau) {
	if (!d->init) return DS_PAS_INIT;
	if (niveau < 1 || niveau > 4) return DS_PARAM;
	d->niveau = niveau;
	return S_OK;
}
static WINAPI long d_compact(Ds *d) { return d->niveau < 2 ? DS_PRIORITE : S_OK; }
static WINAPI long d_get_speakers(Ds *d, DWORD *c) { if (!c) return DS_PARAM; *c = 4; return S_OK; } // stereo
static WINAPI long d_set_speakers(Ds *d, DWORD c) { return S_OK; }
static WINAPI long d_initialize(Ds *d, const Guid *g) {
	if (d->init) return DS_DEJA;
	if (!son_disponible()) return DS_SANS_PILOTE;
	d->init = true;
	return S_OK;
}
static WINAPI long d_certified(Ds *d, DWORD *c) { if (!c) return DS_PARAM; *c = 0; return S_OK; } // certifie
static const void *const ds_v[] = {(void *)d_qi, (void *)d_addref, (void *)d_release, (void *)d_create_buffer, (void *)d_caps, (void *)d_duplicate, (void *)d_level,
	(void *)d_compact, (void *)d_get_speakers, (void *)d_set_speakers, (void *)d_initialize, (void *)d_certified};
static Ds *ds_nouveau(void) {
	Ds *d = calloc(1, sizeof *d);
	if (d) d->v = ds_v, d->refs = 1;
	return d;
}
long dsound_classe(const Guid *clsid, const void *iid, void **out) {
	if (clsid->a == 0xb0210780 || clsid->a == 0xb0210781) return DS_SANS_PILOTE; // enregistrement
	Ds *d = ds_nouveau();
	if (!d) return E_MEMORY;
	long r = d_qi(d, iid, out);
	d_release(d);
	return r;
}
static long creer(const Guid *g, Ds **out, void *outer) {
	if (!out) return DS_PARAM;
	*out = NULL;
	if (outer) return HR(0x80040110);
	if (!son_disponible()) return DS_SANS_PILOTE;
	Ds *d = ds_nouveau();
	if (!d) return E_MEMORY;
	d->init = true;
	*out = d;
	return S_OK;
}
W(long, DirectSoundCreate, const Guid *g, Ds **out, void *outer) { return creer(g, out, outer); }
W(long, DirectSoundCreate8, const Guid *g, Ds **out, void *outer) { return creer(g, out, outer); }
W(long, DirectSoundCaptureCreate, const Guid *g, void **out, void *outer) { if (out) *out = NULL; return DS_SANS_PILOTE; }
W(long, DirectSoundCaptureCreate8, const Guid *g, void **out, void *outer) { if (out) *out = NULL; return DS_SANS_PILOTE; }
W(long, DirectSoundFullDuplexCreate, const Guid *c, const Guid *r, const void *dc, const void *dr, uintptr_t hwnd, DWORD niveau, void **a, void **b, void **e, void *outer) { return DS_SANS_PILOTE; }
static const Guid la_sortie = {0xb17e7050, 1, 0x4000, {0x80, 0, 0xbe, 0x2e, 0, 0, 0, 1}};
typedef BOOL (WINAPI *EnumA)(const Guid *, const char *, const char *, void *);
typedef BOOL (WINAPI *EnumW)(const Guid *, const wchar16 *, const wchar16 *, void *);
W(long, DirectSoundEnumerateA, EnumA f, void *ctx) {
	if (!f) return DS_PARAM;
	if (son_disponible() && f(NULL, "Primary Sound Driver", "", ctx)) f(&la_sortie, "Haut-parleurs (BeretOS)", "beretos", ctx);
	return S_OK;
}
W(long, DirectSoundEnumerateW, EnumW f, void *ctx) {
	if (!f) return DS_PARAM;
	if (son_disponible() && f(NULL, u"Primary Sound Driver", u"", ctx)) f(&la_sortie, u"Haut-parleurs (BeretOS)", u"beretos", ctx);
	return S_OK;
}
W(long, DirectSoundCaptureEnumerateA, EnumA f, void *ctx) { return f ? S_OK : DS_PARAM; }
W(long, DirectSoundCaptureEnumerateW, EnumW f, void *ctx) { return f ? S_OK : DS_PARAM; }
W(long, GetDeviceID, const Guid *de, Guid *vers) {
	if (!de || !vers) return DS_PARAM;
	*vers = la_sortie;
	return S_OK;
}
ALIAS_AS("dsound#1", w_DirectSoundCreate) ALIAS_AS("dsound#2", w_DirectSoundEnumerateA) ALIAS_AS("dsound#3", w_DirectSoundEnumerateW)
ALIAS_AS("dsound#6", w_DirectSoundCaptureCreate) ALIAS_AS("dsound#7", w_DirectSoundCaptureEnumerateA) ALIAS_AS("dsound#8", w_DirectSoundCaptureEnumerateW)
ALIAS_AS("dsound#9", w_GetDeviceID) ALIAS_AS("dsound#10", w_DirectSoundFullDuplexCreate) ALIAS_AS("dsound#11", w_DirectSoundCreate8) ALIAS_AS("dsound#12", w_DirectSoundCaptureCreate8)
