// WASAPI en lecture : MMDeviceEnumerator, IAudioClient (1 a 3), rendu, horloge, volumes. Une seule sortie : celle de
// BeretOS (48 kHz stereo flottant). Mode partage seulement, comme repli tous les programmes le savent.
#include "son.h"
#include <math.h>
#include <time.h>

#define NON_INIT HR(0x88890001)
#define DEJA_INIT HR(0x88890002)
#define FORMAT_NON HR(0x88890008)
#define TROP_GRAND HR(0x88890006)
#define DANS_ORDRE HR(0x88890007) // AUDCLNT_E_OUT_OF_ORDER
#define EN_MARCHE HR(0x88890005)  // AUDCLNT_E_NOT_STOPPED
#define PAS_EVENEMENT HR(0x88890014)
#define PAS_EXCLUSIF HR(0x8889000e)
#define TAILLE_FAUSSE HR(0x88890009) // AUDCLNT_E_INVALID_SIZE
#define PAR_EVENEMENT 0x40000
#define CONVERTIR 0x80000000u

#pragma pack(push, 1)
typedef struct { uint16_t tag, ch; uint32_t rate, debit; uint16_t align, bits, extra, utiles; uint32_t masque; Guid sous; } WfxExt;
#pragma pack(pop)
static void format_mix(WfxExt *w) {
	*w = (WfxExt){0xfffe, 2, SON_HZ, SON_HZ * 8, 8, 32, 22, 32, 3, {3, 0, 0x10, {0x80, 0, 0, 0xaa, 0, 0x38, 0x9b, 0x71}}};
}

typedef struct Client {
	Source s;
	const void *const *v;
	_Atomic int refs;
	SonFmt f;
	bool init, marche;
	DWORD drapeaux;
	HANDLE event;
	uint32_t cap, demande; // trames du tampon ; demandees par GetBuffer
	uint8_t *anneau, *bloc;
	uint64_t ecrit, lu;
	Reech r;
	float vol[SON_CANAUX], session;
	bool muet;
} Client;

static bool wa_trame(void *ctx, float *lr) {
	Client *c = ctx;
	if (c->lu >= c->ecrit) return false;
	son_trame(&c->f, c->anneau + (c->lu % c->cap) * c->f.bloc, lr);
	c->lu++;
	return true;
}
static void wa_rendre(Source *s, float *mix) {
	Client *c = (Client *)s;
	float b[SON_BLOC * 2];
	int n = son_reech(&c->r, (double)c->f.rate / SON_HZ, 2, wa_trame, c, b, SON_BLOC);
	float g = c->muet ? 0 : c->session * c->vol[0], d = c->muet ? 0 : c->session * c->vol[c->f.ch > 1];
	for (int i = 0; i < n; i++) mix[i * 2] += b[i * 2] * g, mix[i * 2 + 1] += b[i * 2 + 1] * d;
	if (c->event) event_set(c->event, 1); // de la place s'est liberee
}
static bool wa_actif(Source *s) { return ((Client *)s)->marche; }
static void wa_liberer(Source *s) { Client *c = (Client *)s; free(c->anneau); free(c->bloc); free(c); }

static const char *const id_client[] = {"1cb9ad4c-dbfa-4c32-b178-c2f568a703b2", "726778cd-f60a-4eda-82de-e47610cd78aa", "7ed4ee07-8e67-4cd4-8c1a-2b7a5987ad42", NULL};
static WINAPI long c_qi(Client *c, const void *iid, void **out) { return com_demande(&c->v, iid, out, id_client); }
#define CLIENT(p) ((Client *)((char *)(p) - __builtin_offsetof(Client, v)))
static WINAPI uint32_t c_addref(void *p) { return ++CLIENT(p)->refs; }
static WINAPI uint32_t c_release(void *p) {
	Client *c = CLIENT(p);
	int r = --c->refs;
	if (!r) { son_verrou(); c->marche = false; son_retirer(&c->s); son_deverrou(); }
	return r;
}
static WINAPI long c_qi_(void *p, const void *iid, void **out) { return c_qi(CLIENT(p), iid, out); }
static long format_client(const void *w, SonFmt *f, DWORD drapeaux) {
	if (!w) return E_POINTER;
	if (!son_format(w, f)) return FORMAT_NON;
	// comme Windows en mode partage : la frequence et les canaux du melange, sauf demande de conversion
	if (!(drapeaux & CONVERTIR) && (f->rate != SON_HZ || f->ch != 2)) return FORMAT_NON;
	return S_OK;
}
static long initialiser(Client *c, DWORD drapeaux, int64_t duree, const void *w) {
	if (c->init) return DEJA_INIT;
	if (drapeaux & 0x20000) return HR(0x88890003); // boucle de capture : pas sur une sortie
	SonFmt f;
	long r = format_client(w, &f, drapeaux);
	if (r) return r;
	if (duree < 0 || duree > 20000000) return TAILLE_FAUSSE; // 2 s au plus
	uint32_t cap = (uint64_t)duree * f.rate / 10000000, mini = f.rate * 22 / 1000;
	if (cap < mini) cap = mini;
	c->anneau = calloc(cap, f.bloc);
	c->bloc = calloc(cap, f.bloc);
	if (!c->anneau || !c->bloc) { free(c->anneau); free(c->bloc); c->anneau = c->bloc = NULL; return E_MEMORY; }
	c->f = f; c->cap = cap; c->drapeaux = drapeaux; c->init = true;
	return S_OK;
}
static WINAPI long c_initialize(void *p, int mode, DWORD drapeaux, int64_t duree, int64_t periode, const void *w, const Guid *session) {
	if (mode == 1) return PAS_EXCLUSIF;
	if (mode) return E_INVALID;
	son_verrou();
	long r = initialiser(CLIENT(p), drapeaux, duree, w);
	son_deverrou();
	return r;
}
static WINAPI long c_buffer_size(void *p, uint32_t *n) { Client *c = CLIENT(p); if (!n) return E_POINTER; if (!c->init) return NON_INIT; *n = c->cap; return S_OK; }
static WINAPI long c_latency(void *p, int64_t *t) { Client *c = CLIENT(p); if (!t) return E_POINTER; if (!c->init) return NON_INIT; *t = 100000; return S_OK; }
static WINAPI long c_padding(void *p, uint32_t *n) {
	Client *c = CLIENT(p);
	if (!n) return E_POINTER;
	if (!c->init) return NON_INIT;
	son_verrou();
	*n = c->ecrit - c->lu;
	son_deverrou();
	return S_OK;
}
static WINAPI long c_supported(void *p, int mode, const void *w, WfxExt **proche) {
	if (proche) *proche = NULL;
	if (mode == 1) return PAS_EXCLUSIF;
	if (mode || !w || !proche) return E_POINTER;
	SonFmt f;
	long r = format_client(w, &f, 0);
	if (r != FORMAT_NON) return r;
	*proche = heap_alloc(sizeof **proche, true);
	if (!*proche) return E_MEMORY;
	format_mix(*proche);
	return S_FALSE;
}
static WINAPI long c_mix(void *p, WfxExt **w) {
	if (!w) return E_POINTER;
	*w = heap_alloc(sizeof **w, true);
	if (!*w) return E_MEMORY;
	format_mix(*w);
	return S_OK;
}
static WINAPI long c_period(void *p, int64_t *def, int64_t *min) {
	if (!def && !min) return E_POINTER;
	if (def) *def = 100000;
	if (min) *min = 100000;
	return S_OK;
}
static WINAPI long c_start(void *p) {
	Client *c = CLIENT(p);
	if (!c->init) return NON_INIT;
	son_verrou();
	long r = c->marche ? EN_MARCHE : c->drapeaux & PAR_EVENEMENT && !c->event ? PAS_EVENEMENT : S_OK;
	if (!r) { c->marche = true; son_ajouter(&c->s); }
	son_deverrou();
	if (!r) son_demarrer();
	return r;
}
static WINAPI long c_stop(void *p) {
	Client *c = CLIENT(p);
	if (!c->init) return NON_INIT;
	son_verrou();
	long r = c->marche ? S_OK : S_FALSE;
	c->marche = false;
	son_deverrou();
	return r;
}
static WINAPI long c_reset(void *p) {
	Client *c = CLIENT(p);
	if (!c->init) return NON_INIT;
	son_verrou();
	long r = c->marche ? EN_MARCHE : c->demande ? HR(0x8889000b) : S_OK;
	if (!r) { c->ecrit = c->lu = 0; memset(&c->r, 0, sizeof c->r); }
	son_deverrou();
	return r;
}
static WINAPI long c_set_event(void *p, HANDLE h) {
	Client *c = CLIENT(p);
	if (!h) return E_INVALID;
	if (!c->init) return NON_INIT;
	if (!(c->drapeaux & PAR_EVENEMENT)) return HR(0x88890011); // AUDCLNT_E_EVENTHANDLE_NOT_EXPECTED
	c->event = h;
	return S_OK;
}

// Les services d'un flux : objets legers qui gardent le client en vie.
typedef struct { const void *const *v; _Atomic int refs; Client *c; const char *iid; } Service;
static WINAPI long sv_qi(Service *s, const void *iid, void **out) { const char *const l[] = {s->iid, NULL}; return com_demande(s, iid, out, l); }
static WINAPI uint32_t sv_addref(Service *s) { return ++s->refs; }
static WINAPI uint32_t sv_release(Service *s) { int r = --s->refs; if (!r) { c_release(&s->c->v); free(s); } return r; }
static WINAPI long rc_get(Service *s, uint32_t n, uint8_t **p) {
	Client *c = s->c;
	if (!p) return E_POINTER;
	*p = NULL;
	son_verrou();
	long r = c->demande ? DANS_ORDRE : n > c->cap - (c->ecrit - c->lu) ? TROP_GRAND : S_OK;
	if (!r && n) { c->demande = n; *p = c->bloc; }
	son_deverrou();
	return r;
}
static WINAPI long rc_release(Service *s, uint32_t n, DWORD drapeaux) {
	Client *c = s->c;
	son_verrou();
	long r = !n ? S_OK : !c->demande ? DANS_ORDRE : n > c->demande ? TAILLE_FAUSSE : S_OK;
	if (!r) {
		if (drapeaux & 2) memset(c->bloc, c->f.bits == 8 ? 128 : 0, (size_t)n * c->f.bloc);
		for (uint32_t fait = 0; fait < n;) {
			uint32_t a = (c->ecrit + fait) % c->cap, k = c->cap - a < n - fait ? c->cap - a : n - fait;
			memcpy(c->anneau + (size_t)a * c->f.bloc, c->bloc + (size_t)fait * c->f.bloc, (size_t)k * c->f.bloc);
			fait += k;
		}
		c->ecrit += n;
		c->demande = 0;
	}
	son_deverrou();
	return r;
}
static const void *const rendu_v[] = {(void *)sv_qi, (void *)sv_addref, (void *)sv_release, (void *)rc_get, (void *)rc_release};
static WINAPI long ck_freq(Service *s, uint64_t *f) { if (!f) return E_POINTER; *f = (uint64_t)s->c->f.rate * s->c->f.bloc; return S_OK; }
static WINAPI long ck_pos(Service *s, uint64_t *pos, uint64_t *qpc) {
	Client *c = s->c;
	if (!pos) return E_POINTER;
	son_verrou();
	*pos = (c->lu > (uint64_t)c->r.n ? c->lu - c->r.n : 0) * c->f.bloc;
	son_deverrou();
	if (qpc) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); *qpc = t.tv_sec * 10000000ull + t.tv_nsec / 100; }
	return S_OK;
}
static WINAPI long ck_carac(Service *s, DWORD *c) { if (!c) return E_POINTER; *c = 1; return S_OK; }
static const void *const horloge_v[] = {(void *)sv_qi, (void *)sv_addref, (void *)sv_release, (void *)ck_freq, (void *)ck_pos, (void *)ck_carac};
static bool niveau(float v) { return v >= 0 && v <= 1; }
static WINAPI long sm_set(Service *s, float v, const Guid *ctx) { if (!niveau(v)) return E_INVALID; s->c->session = v; return S_OK; }
static WINAPI long sm_get(Service *s, float *v) { if (!v) return E_POINTER; *v = s->c->session; return S_OK; }
static WINAPI long sm_mute(Service *s, BOOL m, const Guid *ctx) { s->c->muet = m != 0; return S_OK; }
static WINAPI long sm_muted(Service *s, BOOL *m) { if (!m) return E_POINTER; *m = s->c->muet; return S_OK; }
static const void *const simple_v[] = {(void *)sv_qi, (void *)sv_addref, (void *)sv_release, (void *)sm_set, (void *)sm_get, (void *)sm_mute, (void *)sm_muted};
static WINAPI long st_count(Service *s, uint32_t *n) { if (!n) return E_POINTER; *n = s->c->f.ch; return S_OK; }
static WINAPI long st_set(Service *s, uint32_t i, float v) { if (i >= s->c->f.ch || !niveau(v)) return E_INVALID; s->c->vol[i] = v; return S_OK; }
static WINAPI long st_get(Service *s, uint32_t i, float *v) { if (i >= s->c->f.ch || !v) return E_INVALID; *v = s->c->vol[i]; return S_OK; }
static WINAPI long st_setall(Service *s, uint32_t n, const float *v) {
	if (n != s->c->f.ch || !v) return E_INVALID;
	for (uint32_t i = 0; i < n; i++) if (!niveau(v[i])) return E_INVALID;
	memcpy(s->c->vol, v, n * sizeof *v);
	return S_OK;
}
static WINAPI long st_getall(Service *s, uint32_t n, float *v) { if (n != s->c->f.ch || !v) return E_INVALID; memcpy(v, s->c->vol, n * sizeof *v); return S_OK; }
static const void *const flux_v[] = {(void *)sv_qi, (void *)sv_addref, (void *)sv_release, (void *)st_count, (void *)st_set, (void *)st_get, (void *)st_setall, (void *)st_getall};
static WINAPI long c_service(void *p, const void *iid, void **out) {
	Client *c = CLIENT(p);
	if (!out) return E_POINTER;
	*out = NULL;
	if (!c->init) return NON_INIT;
	static const struct { const char *iid; const void *const *v; } t[] = {{"f294acfc-3146-4483-a7bf-addca7c260e2", rendu_v}, {"cd63314f-3fba-4a1b-812c-ef96358728e7", horloge_v},
		{"87ce5498-68d6-44e5-9215-6da47ef883d8", simple_v}, {"93014887-242d-4068-8a15-cf5e93b90fe3", flux_v}};
	for (int i = 0; i < 4; i++) {
		if (!guid_est(iid, t[i].iid)) continue;
		Service *s = calloc(1, sizeof *s);
		if (!s) return E_MEMORY;
		*s = (Service){t[i].v, 1, c, t[i].iid};
		c_addref(p);
		*out = s;
		return S_OK;
	}
	return E_NOINTERFACE;
}
// IAudioClient2 et 3
static WINAPI long c_offload(void *p, int categorie, BOOL *b) { if (!b) return E_POINTER; *b = 0; return S_OK; }
static WINAPI long c_properties(void *p, const void *props) { return props ? S_OK : E_POINTER; }
static WINAPI long c_limits(void *p, const void *w, BOOL ev, int64_t *min, int64_t *max) { return HR(0x88890004); } // pas de decharge materielle
static long periode_de(const void *w, uint32_t *n) {
	SonFmt f;
	long r = format_client(w, &f, 0);
	if (!r) *n = f.rate / 100;
	return r;
}
static WINAPI long c_engine(void *p, const void *w, uint32_t *def, uint32_t *pas, uint32_t *min, uint32_t *max) {
	uint32_t n;
	if (!def || !pas || !min || !max) return E_POINTER;
	long r = periode_de(w, &n);
	if (!r) *def = *pas = *min = *max = n;
	return r;
}
static WINAPI long c_current(void *p, WfxExt **w, uint32_t *n) {
	if (!w || !n) return E_POINTER;
	*n = SON_BLOC;
	return c_mix(p, w);
}
static WINAPI long c_shared(void *p, DWORD drapeaux, uint32_t periode, const void *w, const Guid *session) {
	uint32_t n;
	long r = periode_de(w, &n);
	if (r) return r;
	if (periode != n) return HR(0x88890028); // AUDCLNT_E_ENGINE_PERIODICITY_LOCKED
	son_verrou();
	r = initialiser(CLIENT(p), drapeaux, 0, w);
	son_deverrou();
	return r;
}
static const void *const client_v[] = {(void *)c_qi_, (void *)c_addref, (void *)c_release, (void *)c_initialize, (void *)c_buffer_size, (void *)c_latency, (void *)c_padding,
	(void *)c_supported, (void *)c_mix, (void *)c_period, (void *)c_start, (void *)c_stop, (void *)c_reset, (void *)c_set_event, (void *)c_service,
	(void *)c_offload, (void *)c_properties, (void *)c_limits, (void *)c_engine, (void *)c_current, (void *)c_shared};

// --- volume general (IAudioEndpointVolume) ------------------------------------------------------------------------
typedef struct { const void *const *v; _Atomic int refs; } Obj1;
static WINAPI uint32_t o_addref(Obj1 *o) { return ++o->refs; }
static WINAPI uint32_t o_release(Obj1 *o) { int r = --o->refs; if (!r) free(o); return r; }
static void *objet(const void *const *v) { Obj1 *o = calloc(1, sizeof *o); if (o) { o->v = v; o->refs = 1; } return o; }
static WINAPI long ev_qi(Obj1 *o, const void *iid, void **out) { static const char *const l[] = {"5cdf2c82-841e-4546-9722-0cf74078229a", NULL}; return com_demande(o, iid, out, l); }
#define DB_MIN (-65.25f)
static float en_db(float v) { return v <= 0 ? DB_MIN : fmaxf(DB_MIN, 20 * log10f(v)); }
static float en_lineaire(float db) { return db <= DB_MIN ? 0 : powf(10, db / 20); }
static WINAPI long ev_notify(Obj1 *o, void *cb) { return E_NOTIMPL; }
static WINAPI long ev_channels(Obj1 *o, uint32_t *n) { if (!n) return E_POINTER; *n = 2; return S_OK; }
static WINAPI long ev_set_db(Obj1 *o, float db, const Guid *ctx) { if (!(db >= DB_MIN && db <= 0)) return E_INVALID; son_volume_maitre[0] = son_volume_maitre[1] = en_lineaire(db); return S_OK; }
static WINAPI long ev_set(Obj1 *o, float v, const Guid *ctx) { if (!niveau(v)) return E_INVALID; son_volume_maitre[0] = son_volume_maitre[1] = v; return S_OK; }
static WINAPI long ev_get_db(Obj1 *o, float *v) { if (!v) return E_POINTER; *v = en_db(son_volume_maitre[0]); return S_OK; }
static WINAPI long ev_get(Obj1 *o, float *v) { if (!v) return E_POINTER; *v = son_volume_maitre[0]; return S_OK; }
static WINAPI long ev_cset_db(Obj1 *o, uint32_t i, float db, const Guid *ctx) { if (i > 1 || !(db >= DB_MIN && db <= 0)) return E_INVALID; son_volume_maitre[i] = en_lineaire(db); return S_OK; }
static WINAPI long ev_cset(Obj1 *o, uint32_t i, float v, const Guid *ctx) { if (i > 1 || !niveau(v)) return E_INVALID; son_volume_maitre[i] = v; return S_OK; }
static WINAPI long ev_cget_db(Obj1 *o, uint32_t i, float *v) { if (i > 1 || !v) return E_INVALID; *v = en_db(son_volume_maitre[i]); return S_OK; }
static WINAPI long ev_cget(Obj1 *o, uint32_t i, float *v) { if (i > 1 || !v) return E_INVALID; *v = son_volume_maitre[i]; return S_OK; }
static WINAPI long ev_mute(Obj1 *o, BOOL m, const Guid *ctx) { long r = son_muet == (m != 0) ? S_FALSE : S_OK; son_muet = m != 0; return r; }
static WINAPI long ev_muted(Obj1 *o, BOOL *m) { if (!m) return E_POINTER; *m = son_muet; return S_OK; }
static WINAPI long ev_step(Obj1 *o, uint32_t *etape, uint32_t *n) { if (!etape || !n) return E_POINTER; *etape = (uint32_t)(son_volume_maitre[0] * 50 + 0.5f); *n = 51; return S_OK; }
static WINAPI long ev_up(Obj1 *o, const Guid *ctx) { son_volume_maitre[0] = son_volume_maitre[1] = fminf(1, son_volume_maitre[0] + 0.02f); return S_OK; }
static WINAPI long ev_down(Obj1 *o, const Guid *ctx) { son_volume_maitre[0] = son_volume_maitre[1] = fmaxf(0, son_volume_maitre[0] - 0.02f); return S_OK; }
static WINAPI long ev_support(Obj1 *o, DWORD *m) { if (!m) return E_POINTER; *m = 0; return S_OK; }
static WINAPI long ev_range(Obj1 *o, float *min, float *max, float *pas) { if (!min || !max || !pas) return E_POINTER; *min = DB_MIN; *max = 0; *pas = 0.75f; return S_OK; }
static const void *const endpoint_v[] = {(void *)ev_qi, (void *)o_addref, (void *)o_release, (void *)ev_notify, (void *)ev_notify, (void *)ev_channels, (void *)ev_set_db, (void *)ev_set,
	(void *)ev_get_db, (void *)ev_get, (void *)ev_cset_db, (void *)ev_cset, (void *)ev_cget_db, (void *)ev_cget, (void *)ev_mute, (void *)ev_muted, (void *)ev_step,
	(void *)ev_up, (void *)ev_down, (void *)ev_support, (void *)ev_range};

// --- peripherique, proprietes, enumerateur ------------------------------------------------------------------------
#define ID u"{0.0.0.00000000}.{b17e7050-0001-4000-8000-beret0000001}"
static wchar16 *chaine_com(const wchar16 *s) {
	size_t n = (wlen(s) + 1) * 2;
	wchar16 *r = heap_alloc(n, false);
	if (r) memcpy(r, s, n);
	return r;
}
typedef struct { uint16_t vt, r1, r2, r3; union { void *p; uint32_t u; struct { uint32_t n; void *d; } blob; } u; } Prop;
typedef struct { Guid fmt; uint32_t pid; } Cle;
static WINAPI long ps_qi(Obj1 *o, const void *iid, void **out) { static const char *const l[] = {"886d8eeb-8cf2-4446-8d02-cdba1dbdcf99", NULL}; return com_demande(o, iid, out, l); }
static WINAPI long ps_count(Obj1 *o, DWORD *n) { if (!n) return E_POINTER; *n = 4; return S_OK; }
static const struct { const char *fmt; uint32_t pid; } cles[] = {{"a45c254e-df1c-4efd-8020-67d146a850e0", 14}, {"a45c254e-df1c-4efd-8020-67d146a850e0", 2},
	{"026e516e-b814-414b-83cd-856d6fef4822", 2}, {"f19f064d-082c-4e27-bc73-6882a1bb8e4c", 0}, {"1da5d803-d492-4edd-8c23-e0c0ffee7f0e", 0}};
static WINAPI long ps_at(Obj1 *o, DWORD i, Cle *k) {
	unsigned d[11];
	if (i >= 4 || !k) return E_INVALID;
	sscanf(cles[i].fmt, "%8x-%4x-%4x-%2x%2x-%2x%2x%2x%2x%2x%2x", d, d + 1, d + 2, d + 3, d + 4, d + 5, d + 6, d + 7, d + 8, d + 9, d + 10);
	k->fmt = (Guid){d[0], d[1], d[2], {d[3], d[4], d[5], d[6], d[7], d[8], d[9], d[10]}};
	k->pid = cles[i].pid;
	return S_OK;
}
static WINAPI long ps_get(Obj1 *o, const Cle *k, Prop *v) {
	if (!k || !v) return E_POINTER;
	memset(v, 0, sizeof *v);
	int i = 0;
	while (i < 5 && !(k->pid == cles[i].pid && guid_est(&k->fmt, cles[i].fmt))) i++;
	if (i < 3) { v->vt = 31; v->u.p = chaine_com(i == 1 ? u"Haut-parleurs" : i == 0 ? u"Haut-parleurs (BeretOS)" : u"BeretOS"); } // VT_LPWSTR
	else if (i == 3) { // VT_BLOB : le format du peripherique
		WfxExt *w = heap_alloc(sizeof *w, true);
		if (!w) return E_MEMORY;
		format_mix(w);
		v->vt = 65; v->u.blob.n = sizeof *w; v->u.blob.d = w;
	} else if (i == 4) { v->vt = 19; v->u.u = 1; } // Speakers
	return S_OK;
}
static WINAPI long ps_set(Obj1 *o, const Cle *k, const Prop *v) { return HR(0x80030005); }
static WINAPI long ps_commit(Obj1 *o) { return S_OK; }
static const void *const props_v[] = {(void *)ps_qi, (void *)o_addref, (void *)o_release, (void *)ps_count, (void *)ps_at, (void *)ps_get, (void *)ps_set, (void *)ps_commit};

static const char *const id_device[] = {"d666063f-1587-4e43-81f1-b948e807363f", NULL};
static WINAPI long d_qi(Obj1 *o, const void *iid, void **out);
static WINAPI long d_activate(Obj1 *o, const void *iid, DWORD ctx, void *params, void **out) {
	if (!out || !iid) return E_POINTER;
	*out = NULL;
	for (const char *const *l = id_client; *l; l++) {
		if (!guid_est(iid, *l)) continue;
		Client *c = calloc(1, sizeof *c);
		if (!c) return E_MEMORY;
		c->s = (Source){.rendre = wa_rendre, .actif = wa_actif, .liberer = wa_liberer};
		c->v = client_v; c->refs = 1; c->session = 1;
		for (int i = 0; i < SON_CANAUX; i++) c->vol[i] = 1;
		*out = &c->v;
		return S_OK;
	}
	if (guid_est(iid, "5cdf2c82-841e-4546-9722-0cf74078229a")) return (*out = objet(endpoint_v)) ? S_OK : E_MEMORY;
	return E_NOINTERFACE;
}
static WINAPI long d_props(Obj1 *o, DWORD acces, void **out) { if (!out) return E_POINTER; return (*out = objet(props_v)) ? S_OK : E_MEMORY; }
static WINAPI long d_id(Obj1 *o, wchar16 **s) { if (!s) return E_POINTER; return (*s = chaine_com(ID)) ? S_OK : E_MEMORY; }
static WINAPI long d_state(Obj1 *o, DWORD *s) { if (!s) return E_POINTER; *s = 1; return S_OK; }
// IMMDevice, et IMMEndpoint comme seconde face du meme peripherique
static const void *const endpointid_v[];
typedef struct { const void *const *v; _Atomic int refs; const void *const *point; } Device;
static WINAPI long d_qi(Obj1 *o, const void *iid, void **out) {
	Device *d = (Device *)o;
	if (out && iid && guid_est(iid, "1be09788-6894-4089-8586-9a2a6c265ac5")) { d->refs++; *out = &d->point; return S_OK; }
	return com_demande(o, iid, out, id_device);
}
#define DEVICE(p) ((Device *)((char *)(p) - __builtin_offsetof(Device, point)))
static WINAPI long ep_qi(void *p, const void *iid, void **out) {
	if (out && iid && guid_est(iid, "1be09788-6894-4089-8586-9a2a6c265ac5")) { DEVICE(p)->refs++; *out = p; return S_OK; }
	return d_qi((Obj1 *)DEVICE(p), iid, out);
}
static WINAPI uint32_t ep_addref(void *p) { return ++DEVICE(p)->refs; }
static WINAPI uint32_t ep_release(void *p) { return o_release((Obj1 *)DEVICE(p)); }
static WINAPI long ep_flow(void *p, int *f) { if (!f) return E_POINTER; *f = 0; return S_OK; }
static const void *const endpointid_v[] = {(void *)ep_qi, (void *)ep_addref, (void *)ep_release, (void *)ep_flow};
static const void *const device_v[] = {(void *)d_qi, (void *)o_addref, (void *)o_release, (void *)d_activate, (void *)d_props, (void *)d_id, (void *)d_state};
static void *peripherique(void) {
	Device *d = calloc(1, sizeof *d);
	if (d) *d = (Device){device_v, 1, endpointid_v};
	return d;
}
typedef struct { const void *const *v; _Atomic int refs; int n; } Liste;
static WINAPI long l_qi(Liste *l, const void *iid, void **out) { static const char *const i[] = {"0bd7a1be-7a1a-44db-8397-cc5392387b5e", NULL}; return com_demande(l, iid, out, i); }
static WINAPI long l_count(Liste *l, uint32_t *n) { if (!n) return E_POINTER; *n = l->n; return S_OK; }
static WINAPI long l_item(Liste *l, uint32_t i, void **out) {
	if (!out) return E_POINTER;
	*out = NULL;
	if (i >= (uint32_t)l->n) return E_INVALID;
	return (*out = peripherique()) ? S_OK : E_MEMORY;
}
static const void *const liste_v[] = {(void *)l_qi, (void *)o_addref, (void *)o_release, (void *)l_count, (void *)l_item};
static WINAPI long e_qi(Obj1 *o, const void *iid, void **out) { static const char *const l[] = {"a95664d2-9614-4f35-a746-de8db63617e6", NULL}; return com_demande(o, iid, out, l); }
static WINAPI long e_enum(Obj1 *o, int flux, DWORD etats, void **out) {
	if (!out) return E_POINTER;
	*out = NULL;
	if (flux < 0 || flux > 2 || etats & ~0xfu) return E_INVALID;
	Liste *l = calloc(1, sizeof *l);
	if (!l) return E_MEMORY;
	*l = (Liste){liste_v, 1, flux != 1 && etats & 1 && son_disponible()};
	*out = l;
	return S_OK;
}
static WINAPI long e_default(Obj1 *o, int flux, int role, void **out) {
	if (!out) return E_POINTER;
	*out = NULL;
	if (flux < 0 || flux > 1 || role < 0 || role > 2) return E_INVALID;
	if (flux == 1 || !son_disponible()) return E_NOTFOUND; // aucun micro
	return (*out = peripherique()) ? S_OK : E_MEMORY;
}
static WINAPI long e_get(Obj1 *o, const wchar16 *id, void **out) {
	if (!out || !id) return E_POINTER;
	*out = NULL;
	if (wlen(id) != wlen(ID) || memcmp(id, ID, wlen(ID) * 2) || !son_disponible()) return E_NOTFOUND;
	return (*out = peripherique()) ? S_OK : E_MEMORY;
}
static WINAPI long e_register(Obj1 *o, void *cb) { return cb ? S_OK : E_POINTER; } // la sortie ne change jamais
static const void *const enum_v[] = {(void *)e_qi, (void *)o_addref, (void *)o_release, (void *)e_enum, (void *)e_default, (void *)e_get, (void *)e_register, (void *)e_register};
long wasapi_classe(const Guid *clsid, const void *iid, void **out) {
	Obj1 *o = objet(enum_v);
	if (!o) return E_MEMORY;
	long r = e_qi(o, iid, out);
	o_release(o);
	return r;
}

// --- avrt : les fils audio demandent la priorite « Pro Audio » --------------------------------------------------------
W(HANDLE, AvSetMmThreadCharacteristicsW, const wchar16 *tache, DWORD *index) { if (!tache || !index) { SETERR(87); return NULL; } if (!*index) *index = 1; return (HANDLE)(uintptr_t)0x4d4d; }
W(HANDLE, AvSetMmThreadCharacteristicsA, const char *tache, DWORD *index) { if (!tache || !index) { SETERR(87); return NULL; } if (!*index) *index = 1; return (HANDLE)(uintptr_t)0x4d4d; }
W(BOOL, AvRevertMmThreadCharacteristics, HANDLE h) { return h == (HANDLE)(uintptr_t)0x4d4d; }
W(BOOL, AvSetMmThreadPriority, HANDLE h, int priorite) { return h == (HANDLE)(uintptr_t)0x4d4d; }
