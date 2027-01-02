// DirectInput 8 : clavier, souris et manettes (evdev, manettes.c). Pas de retour de force ni de correspondance
// d'actions. La souris donne le deplacement du pointeur dans la fenetre (pas de capture par le bureau).
#include "fen.h"
#include "son.h"
#include "manettes.h"

#define DI_PARAM E_INVALID
#define DI_NON_ACQUIS HR(0x8007000c)
#define DI_ACQUIS HR(0x800700aa)
#define DI_ABSENT HR(0x80070002)   // OBJECTNOTFOUND
#define DI_PAS_ENREGISTRE HR(0x80040154)
#define DI_PERDU HR(0x8007001e)
#define DI_DEBORDE 1L              // DI_BUFFEROVERFLOW

WINAPI short w_GetAsyncKeyState(int vk);
WINAPI BOOL w_GetCursorPos(Point *p);
WINAPI DWORD w_timeGetTime(void);

// --- clavier : les codes DirectInput sont ceux du clavier PC, comme ceux de Linux pour le bloc principal ------------
static uint8_t touches[256];
static struct { uint8_t dik, bas; uint32_t temps; } passe[64]; // pour les lecteurs a tampon : les frappes breves comptent
static uint32_t npasse, roue;
static uint8_t dik_de(int code) {
	if (code >= 1 && code <= 88) return code;
	static const struct { uint8_t evdev, dik; } t[] = {{96, 0x9c}, {97, 0x9d}, {98, 0xb5}, {99, 0xb7}, {100, 0xb8}, {102, 0xc7}, {103, 0xc8}, {104, 0xc9}, {105, 0xcb},
		{106, 0xcd}, {107, 0xcf}, {108, 0xd0}, {109, 0xd1}, {110, 0xd2}, {111, 0xd3}, {119, 0xc5}, {125, 0xdb}, {126, 0xdc}, {127, 0xdd}};
	for (size_t i = 0; i < sizeof t / sizeof *t; i++) if (t[i].evdev == code) return t[i].dik;
	return 0;
}
void di_touche(int code, bool down) {
	if (code < 0) { memset(touches, 0, sizeof touches); return; }
	uint8_t d = dik_de(code);
	if (!d || !!touches[d] == down) return;
	touches[d] = down ? 0x80 : 0;
	passe[npasse % 64].dik = d; passe[npasse % 64].bas = down; passe[npasse % 64].temps = w_timeGetTime();
	npasse++;
}
void di_roue(int delta) { roue += delta; }

// --- objets d'un peripherique -----------------------------------------------------------------------------------------
enum { CLAVIER, SOURIS, MANETTE };
enum { AXE_X, AXE_Y, AXE_Z, AXE_RX, AXE_RY, AXE_RZ, AXE_CURSEUR, BOUTON, POV, TOUCHE };
static const uint32_t guid_axe[] = {0xa36d02e0, 0xa36d02e1, 0xa36d02e2, 0xa36d02f4, 0xa36d02f5, 0xa36d02e3, 0xa36d02e4, 0xa36d02f0, 0xa36d02f2, 0x55728220};
static Guid guid_objet(int genre) {
	if (genre == TOUCHE) return (Guid){0x55728220, 0xd33c, 0x11cf, {0xbf, 0xc7, 0x44, 0x45, 0x53, 0x54, 0, 0}};
	return (Guid){guid_axe[genre], 0xc9f3, 0x11cf, {0xbf, 0xc7, 0x44, 0x45, 0x53, 0x54, 0, 0}};
}
typedef struct { uint8_t genre; uint16_t numero; uint32_t type; int min, max; uint32_t zone_morte; int place; uintptr_t appli; } Objet;
typedef struct { uint32_t taille, tobjet, drapeaux, donnees, n; const struct { const Guid *guid; uint32_t place, type, drapeaux; } *objets; } Format;
typedef struct { uint32_t place, valeur, temps, suite; uintptr_t appli; } Evenement;
typedef struct Dev {
	const void *const *v;
	_Atomic int refs;
	bool large, acquis, absolu;
	int genre, manette;
	Objet *o;
	int no;
	uint32_t taille; // du format choisi
	uint32_t *povs; int npovs; // POV demandes mais absents : « au repos »
	uint32_t tampon, n, debut, suite, vu_clavier;
	bool deborde;
	Evenement *file;
	int dernier[64]; // dernieres valeurs (souris et manette)
	Point souris;
	uint32_t roue;
} Dev;

static int type_axe(bool rel) { return rel ? 1 : 2; }
static void ajouter(Dev *d, int genre, int numero, uint32_t type) {
	d->o[d->no++] = (Objet){genre, numero, type | numero << 8, 0, 65535, 0, -1, (uintptr_t)-1};
}
static bool objets(Dev *d) {
	d->o = calloc(d->genre == CLAVIER ? 256 : 32, sizeof *d->o);
	if (!d->o) return false;
	if (d->genre == CLAVIER) for (int i = 0; i < 256; i++) ajouter(d, TOUCHE, i, 4);
	else if (d->genre == SOURIS) {
		for (int i = 0; i < 3; i++) ajouter(d, i, i, type_axe(true));
		for (int i = 0; i < 8; i++) ajouter(d, BOUTON, i, 4);
	} else {
		for (int i = 0; i < 5; i++) ajouter(d, i, i, type_axe(false));
		for (int i = 0; i < 10; i++) ajouter(d, BOUTON, i, 4);
		ajouter(d, POV, 0, 0x10);
	}
	return true;
}
static int appliquer_zone(const Objet *o, int brut) { // brut 0..65535, rendu dans [min, max]
	int centre = 32767, e = brut - centre;
	if (o->zone_morte) {
		int m = (int64_t)32768 * o->zone_morte / 10000;
		e = e > m ? (int64_t)(e - m) * 32768 / (32768 - m) : e < -m ? (int64_t)(e + m) * 32768 / (32768 - m) : 0;
	}
	int64_t v = e + centre;
	v = v < 0 ? 0 : v > 65535 ? 65535 : v;
	return o->min + (int)(v * ((int64_t)o->max - o->min) / 65535);
}
// L'etat courant de tous les objets (dans l'ordre de d->o).
static long lire(Dev *d, int *v) {
	if (d->genre == CLAVIER) {
		w_GetAsyncKeyState(0); // fait avancer les messages du bureau
		for (int i = 0; i < d->no; i++) v[i] = touches[i];
	} else if (d->genre == SOURIS) {
		Point p;
		w_GetCursorPos(&p);
		int r = roue;
		v[0] = d->absolu ? p.x : p.x - d->souris.x;
		v[1] = d->absolu ? p.y : p.y - d->souris.y;
		v[2] = d->absolu ? r : r - (int)d->roue;
		d->souris = p; d->roue = r;
		static const int vk[8] = {1, 2, 4};
		for (int i = 0; i < 8; i++) v[3 + i] = i < 3 && w_GetAsyncKeyState(vk[i]) < 0 ? 0x80 : 0;
	} else {
		const Manette *m = manette(d->manette);
		if (!m || !m->la) return DI_PERDU;
		int brut[5] = {m->lx + 32768, 32767 - m->ly, 32767 + (m->lt - m->rt) * 128, m->rx + 32768, 32767 - m->ry};
		for (int i = 0; i < 5; i++) v[i] = appliquer_zone(&d->o[i], brut[i]);
		static const uint16_t b[10] = {0x1000, 0x2000, 0x4000, 0x8000, 0x100, 0x200, 0x20, 0x10, 0x40, 0x80};
		for (int i = 0; i < 10; i++) v[5 + i] = m->boutons & b[i] ? 0x80 : 0;
		static const int pov[16] = {-1, 0, 18000, -1, 27000, 31500, 22500, 27000, 9000, 4500, 13500, 9000, -1, 0, 18000, -1};
		v[15] = pov[m->boutons & 15];
	}
	return S_OK;
}
static void noter(Dev *d, uint32_t place, uint32_t valeur, uint32_t temps, uintptr_t appli) {
	if (!d->tampon) return;
	if (d->n == d->tampon) { d->deborde = true; d->debut = (d->debut + 1) % d->tampon; d->n--; }
	d->file[(d->debut + d->n++) % d->tampon] = (Evenement){place, valeur, temps, ++d->suite, appli};
}
// Met les changements depuis la derniere fois dans le tampon.
static long collecter(Dev *d, int *v) {
	long r = lire(d, v);
	if (r) return r;
	if (d->genre == CLAVIER) {
		if (npasse - d->vu_clavier > 64) d->vu_clavier = npasse - 64, d->deborde = true;
		for (; d->vu_clavier != npasse; d->vu_clavier++) {
			int dik = passe[d->vu_clavier % 64].dik;
			if (d->o[dik].place >= 0) noter(d, d->o[dik].place, passe[d->vu_clavier % 64].bas ? 0x80 : 0, passe[d->vu_clavier % 64].temps, d->o[dik].appli);
		}
		return S_OK;
	}
	uint32_t t = w_timeGetTime();
	for (int i = 0; i < d->no && i < 64; i++) {
		bool rel = d->genre == SOURIS && i < 3 && !d->absolu;
		if (rel ? !v[i] : v[i] == d->dernier[i]) continue;
		d->dernier[i] = v[i];
		if (d->o[i].place >= 0) noter(d, d->o[i].place, v[i], t, d->o[i].appli);
	}
	return S_OK;
}

// --- IDirectInputDevice8 ---------------------------------------------------------------------------------------------
static const char *const id_dev[] = {"54d41080-dc15-4833-a41b-748f73a38179", "54d41081-dc15-4833-a41b-748f73a38179", NULL};
static WINAPI long d_qi(Dev *d, const void *iid, void **out) { return com_demande(d, iid, out, id_dev + !!d->large); }
static WINAPI uint32_t d_addref(Dev *d) { return ++d->refs; }
static WINAPI uint32_t d_release(Dev *d) { int r = --d->refs; if (!r) { free(d->o); free(d->povs); free(d->file); free(d); } return r; }
static WINAPI long d_caps(Dev *d, uint32_t *c) {
	if (!c || (c[0] != 44 && c[0] != 24)) return DI_PARAM;
	memset(c + 1, 0, c[0] - 4);
	c[1] = 1; // attache
	c[2] = d->genre == CLAVIER ? 0x13 | 4 << 8 : d->genre == SOURIS ? 0x12 | 2 << 8 : 0x10015 | 1 << 8; // clavier, souris, manette
	c[3] = d->genre == CLAVIER ? 0 : d->genre == SOURIS ? 3 : 5;
	c[4] = d->genre == CLAVIER ? 256 : d->genre == SOURIS ? 8 : 10;
	c[5] = d->genre == MANETTE;
	return S_OK;
}
static void nom_objet(const Objet *o, char *s, size_t n) {
	static const char *const axes[] = {"Axe X", "Axe Y", "Axe Z", "Rotation X", "Rotation Y", "Rotation Z", "Curseur"};
	if (o->genre < BOUTON) snprintf(s, n, "%s", axes[o->genre]);
	else if (o->genre == BOUTON) snprintf(s, n, "Bouton %d", o->numero);
	else if (o->genre == POV) snprintf(s, n, "Chapeau");
	else snprintf(s, n, "Touche %d", o->numero);
}
static void ecrire_objet(const Dev *d, const Objet *o, uint8_t *p, uint32_t taille) {
	memset(p + 4, 0, taille - 4);
	Guid g = guid_objet(o->genre);
	memcpy(p + 4, &g, 16);
	uint32_t ofs = o->place >= 0 ? o->place : (o - d->o) * 4, flags = o->genre < BOUTON && d->genre == MANETTE ? 0x100 : 0; // DIDOI_ASPECTPOSITION
	memcpy(p + 20, &ofs, 4); memcpy(p + 24, &o->type, 4); memcpy(p + 28, &flags, 4);
	char nom[32];
	nom_objet(o, nom, sizeof nom);
	if (d->large) u8_to_u16(nom, -1, (wchar16 *)(p + 32), 260); else snprintf((char *)p + 32, 260, "%s", nom);
}
typedef BOOL (WINAPI *EnumObj)(const void *, void *);
static WINAPI long d_enum_objects(Dev *d, EnumObj f, void *ctx, uint32_t quoi) {
	if (!f) return DI_PARAM;
	uint8_t p[32 + 520 + 40];
	uint32_t taille = d->large ? 32 + 520 + 24 : 32 + 260 + 24; // DIDEVICEOBJECTINSTANCE
	for (int i = 0; i < d->no; i++) {
		if (quoi && !(quoi & d->o[i].type & 0xff)) continue;
		*(uint32_t *)p = taille;
		ecrire_objet(d, &d->o[i], p, taille);
		if (!f(p, ctx)) break;
	}
	return S_OK;
}
typedef struct { uint32_t taille, entete, objet, comment; } Prop;
static Objet *vise(Dev *d, const Prop *p) {
	for (int i = 0; i < d->no; i++) {
		Objet *o = &d->o[i];
		if (p->comment == 1 && o->place == (int)p->objet) return o;
		if (p->comment == 2 && (o->type & 0x00ffffff) == (p->objet & 0x00ffffff)) return o;
	}
	return NULL;
}
static WINAPI long d_get_property(Dev *d, const void *quoi, Prop *p) {
	uintptr_t g = (uintptr_t)quoi;
	if (!p || p->entete != sizeof *p || g >= 0x10000) return DI_PARAM;
	uint32_t *v = (uint32_t *)(p + 1);
	Objet *o = p->comment ? vise(d, p) : NULL;
	if (p->comment && !o) return DI_ABSENT;
	switch (g) {
	case 1: *v = d->tampon; return S_OK;
	case 2: *v = d->absolu ? 0 : 1; return S_OK;
	case 3: *v = o && o->genre == AXE_Z && d->genre == SOURIS ? 120 : 1; return S_OK;
	case 4: if (!o || o->genre >= BOUTON) return DI_PARAM;
		v[0] = d->genre == SOURIS ? 0x80000000 : (uint32_t)o->min; v[1] = d->genre == SOURIS ? 0x7fffffff : (uint32_t)o->max; return S_OK;
	case 5: if (!o) return DI_PARAM; *v = o->zone_morte; return S_OK;
	case 6: if (!o) return DI_PARAM; *v = 10000; return S_OK;
	case 24: if (d->genre != MANETTE) return E_NOTIMPL; { const Manette *m = manette(d->manette); *v = m->vendeur | (uint32_t)m->produit << 16; } return S_OK;
	default: return E_NOTIMPL;
	}
}
static WINAPI long d_set_property(Dev *d, const void *quoi, const Prop *p) {
	uintptr_t g = (uintptr_t)quoi;
	if (!p || p->entete != sizeof *p || g >= 0x10000) return DI_PARAM;
	const uint32_t *v = (const uint32_t *)(p + 1);
	if (g == 1) {
		if (d->acquis) return DI_ACQUIS;
		uint32_t n = *v > 1024 ? 1024 : *v;
		Evenement *f = n ? calloc(n, sizeof *f) : NULL;
		if (n && !f) return E_MEMORY;
		free(d->file);
		d->file = f; d->tampon = n; d->n = d->debut = 0;
		return S_OK;
	}
	if (g == 2) { if (d->acquis) return DI_ACQUIS; d->absolu = !*v; return S_OK; }
	if (g == 4 || g == 5) {
		Objet *cible = p->comment ? vise(d, p) : NULL;
		if (p->comment && !cible) return DI_ABSENT;
		if (g == 4 && (int)v[0] >= (int)v[1]) return DI_PARAM;
		if (g == 5 && *v > 10000) return DI_PARAM;
		for (int i = 0; i < d->no; i++) {
			Objet *o = &d->o[i];
			if (o->genre >= BOUTON || (cible && o != cible)) continue;
			if (g == 4) o->min = v[0], o->max = v[1]; else o->zone_morte = *v;
		}
		return S_OK;
	}
	return g == 6 || g == 7 || g == 9 || g == 10 ? S_OK : E_NOTIMPL; // sans effet sur nos peripheriques
}
static WINAPI long d_acquire(Dev *d) {
	if (!d->taille) return DI_PARAM;
	if (d->acquis) return S_FALSE;
	int v[256];
	long r = lire(d, v);
	if (r) return r;
	memcpy(d->dernier, v, sizeof d->dernier);
	w_GetCursorPos(&d->souris);
	d->roue = roue; d->vu_clavier = npasse; d->n = d->debut = 0; d->deborde = false;
	d->acquis = true;
	return S_OK;
}
static WINAPI long d_unacquire(Dev *d) { long r = d->acquis ? S_OK : S_FALSE; d->acquis = false; return r; }
static WINAPI long d_get_state(Dev *d, uint32_t n, uint8_t *out) {
	if (!d->acquis) return DI_NON_ACQUIS;
	if (!out || n != d->taille) return DI_PARAM;
	int v[256];
	long r = d->tampon ? collecter(d, v) : lire(d, v);
	if (r) return r;
	memset(out, 0, n);
	for (int i = 0; i < d->npovs; i++) memset(out + d->povs[i], 0xff, 4);
	for (int i = 0; i < d->no; i++) {
		int a = d->o[i].place;
		if (a < 0) continue;
		if (d->o[i].genre < BOUTON || d->o[i].genre == POV) memcpy(out + a, &v[i], 4);
		else out[a] = v[i];
	}
	return S_OK;
}
static WINAPI long d_get_data(Dev *d, uint32_t t, uint8_t *out, uint32_t *n, uint32_t drapeaux) {
	if (!d->acquis) return DI_NON_ACQUIS;
	if (!n || (t != 16 && t != 16 + sizeof(uintptr_t) && t != 20 && t != 24)) return DI_PARAM;
	if (!d->tampon) return HR(0x80040207); // DIERR_NOTBUFFERED
	int v[256];
	long r = collecter(d, v);
	if (r) return r;
	uint32_t k = *n < d->n ? *n : d->n;
	for (uint32_t i = 0; out && i < k; i++) {
		Evenement *e = &d->file[(d->debut + i) % d->tampon];
		uint8_t *p = out + i * t;
		memset(p, 0, t);
		memcpy(p, e, 16);
		if (t > 16) memcpy(p + 16, &e->appli, t - 16 < sizeof e->appli ? t - 16 : sizeof e->appli);
	}
	*n = k;
	r = d->deborde ? DI_DEBORDE : S_OK;
	if (!(drapeaux & 1)) { d->debut = (d->debut + k) % d->tampon; d->n -= k; d->deborde = false; }
	return r;
}
static WINAPI long d_set_format(Dev *d, const Format *f) {
	if (!f || f->taille != sizeof *f || f->donnees & 3 || f->donnees > 65536 || f->n > 1024 || (f->n && !f->objets)) return DI_PARAM;
	if (d->acquis) return DI_ACQUIS;
	for (int i = 0; i < d->no; i++) d->o[i].place = -1;
	free(d->povs);
	d->povs = calloc(f->n + 1, 4); d->npovs = 0;
	if (!d->povs) return E_MEMORY;
	for (uint32_t k = 0; k < f->n; k++) {
		uint32_t type = f->objets[k].type, place = f->objets[k].place, genres = type & 0x1f, num = type & 0x00ffff00;
		const Guid *g = f->objets[k].guid;
		if (place >= f->donnees) return DI_PARAM;
		Objet *pris = NULL;
		for (int i = 0; i < d->no && !pris; i++) {
			Objet *o = &d->o[i];
			if (o->place >= 0 || (genres && !(genres & o->type))) continue;
			if (num != 0x00ffff00 && (o->type & 0x00ffff00) != num) continue;
			if (g) { Guid a = guid_objet(o->genre); if (!guid_eq(&a, g)) continue; }
			pris = o;
		}
		if (pris) pris->place = place;
		else if (!(type & 0x80000000)) return DI_PARAM;
		if (!pris && genres & 0x10 && place + 4 <= f->donnees) d->povs[d->npovs++] = place;
	}
	d->taille = f->donnees;
	if (f->drapeaux & 1) d->absolu = true; else if (f->drapeaux & 2) d->absolu = false; // DIDF_ABSAXIS, DIDF_RELAXIS
	return S_OK;
}
static WINAPI long d_set_event(Dev *d, HANDLE h) { return h ? E_NOTIMPL : S_OK; } // pas d'avis : le programme doit relire
static WINAPI long d_coop(Dev *d, uintptr_t hwnd, DWORD f) { return (!!(f & 1) != !!(f & 2)) && (!!(f & 4) != !!(f & 8)) ? S_OK : DI_PARAM; }
static WINAPI long d_object_info(Dev *d, uint8_t *p, uint32_t objet, uint32_t comment) {
	if (!p) return DI_PARAM;
	Prop q = {0, sizeof q, objet, comment};
	Objet *o = vise(d, &q);
	if (!o) return DI_ABSENT;
	ecrire_objet(d, o, p, *(uint32_t *)p < 32 + 520 + 40 ? *(uint32_t *)p : 32 + 520 + 24);
	return S_OK;
}
static const Guid sys_souris = {0x6f1d2b60, 0xd5a0, 0x11cf, {0xbf, 0xc7, 0x44, 0x45, 0x53, 0x54, 0, 0}}, sys_clavier = {0x6f1d2b61, 0xd5a0, 0x11cf, {0xbf, 0xc7, 0x44, 0x45, 0x53, 0x54, 0, 0}};
static Guid instance_manette(int i) { return (Guid){0xbe4e7000 + i, 0x7e11, 0x11ef, {0x80, 0, 0x44, 0x45, 0x53, 0x54, 0, 0}}; }
// DIDEVICEINSTANCE (A : 580 octets, W : 1100)
static bool instance(int genre, int i, uint8_t *p, bool large) {
	uint32_t taille = large ? 1100 : 580, car = large ? 2 : 1, type = genre == CLAVIER ? 0x413 : genre == SOURIS ? 0x212 : 0x10115;
	Guid gi = genre == CLAVIER ? sys_clavier : genre == SOURIS ? sys_souris : instance_manette(i), gp = gi;
	const char *nom = genre == CLAVIER ? "Clavier" : genre == SOURIS ? "Souris" : NULL;
	if (genre == MANETTE) {
		const Manette *m = manette(i);
		if (!m || !m->la) return false;
		nom = m->nom;
		gp = (Guid){m->vendeur | (uint32_t)m->produit << 16, 0, 0, {0, 0, 'P', 'I', 'D', 'V', 'I', 'D'}};
	}
	memset(p, 0, taille);
	memcpy(p, &taille, 4); memcpy(p + 4, &gi, 16); memcpy(p + 20, &gp, 16); memcpy(p + 36, &type, 4);
	for (int k = 0; k < 2; k++)
		if (large) u8_to_u16(nom, -1, (wchar16 *)(p + 40 + k * 260 * car), 259); else snprintf((char *)p + 40 + k * 260, 260, "%s", nom);
	uint16_t page = 1, usage = genre == CLAVIER ? 6 : genre == SOURIS ? 2 : 5;
	memcpy(p + 40 + 520 * car + 16, &page, 2); memcpy(p + 40 + 520 * car + 18, &usage, 2);
	return true;
}
static WINAPI long d_device_info(Dev *d, uint8_t *p) {
	if (!p) return DI_PARAM;
	uint8_t q[1100];
	uint32_t n = *(uint32_t *)p, total = d->large ? 1100 : 580;
	if (n != total && n != total - 20) return DI_PARAM;
	if (!instance(d->genre, d->manette, q, d->large)) return DI_PERDU;
	memcpy(q, &n, 4);
	memcpy(p, q, n);
	return S_OK;
}
static WINAPI long d_panel(Dev *d, uintptr_t hwnd, DWORD f) { return E_NOTIMPL; }
static WINAPI long d_init(Dev *d, void *inst, DWORD v, const Guid *g) { return S_OK; }
static WINAPI long d_no_effect(Dev *d, const Guid *g, const void *p, void **out, void *outer) { if (out) *out = NULL; return E_NOTIMPL; }
static WINAPI long d_enum_effects(Dev *d, void *f, void *ctx, DWORD t) { return S_OK; }
static WINAPI long d_effect_info(Dev *d, void *p, const Guid *g) { return DI_PAS_ENREGISTRE; }
static WINAPI long d_ff_state(Dev *d, DWORD *s) { return E_NOTIMPL; }
static WINAPI long d_ff_command(Dev *d, DWORD c) { return E_NOTIMPL; }
static WINAPI long d_enum_created(Dev *d, void *f, void *ctx, DWORD x) { return S_OK; }
static WINAPI long d_escape(Dev *d, void *e) { return E_NOTIMPL; }
static WINAPI long d_poll(Dev *d) { return d->acquis ? S_FALSE : DI_NON_ACQUIS; } // DI_NOEFFECT : tout est lu a la demande
static WINAPI long d_send_data(Dev *d, uint32_t n, const void *p, uint32_t *k, uint32_t f) { return E_NOTIMPL; }
static WINAPI long d_effects_file(Dev *d, const void *n, void *f, void *ctx, DWORD x) { return E_NOTIMPL; }
static WINAPI long d_write_file(Dev *d, const void *n, DWORD k, void *e, DWORD x) { return E_NOTIMPL; }
static WINAPI long d_action_map(Dev *d, void *a, const void *u, DWORD x) { return E_NOTIMPL; }
static WINAPI long d_image_info(Dev *d, void *p) { return E_NOTIMPL; }
static const void *const dev_v[] = {(void *)d_qi, (void *)d_addref, (void *)d_release, (void *)d_caps, (void *)d_enum_objects, (void *)d_get_property, (void *)d_set_property,
	(void *)d_acquire, (void *)d_unacquire, (void *)d_get_state, (void *)d_get_data, (void *)d_set_format, (void *)d_set_event, (void *)d_coop, (void *)d_object_info,
	(void *)d_device_info, (void *)d_panel, (void *)d_init, (void *)d_no_effect, (void *)d_enum_effects, (void *)d_effect_info, (void *)d_ff_state, (void *)d_ff_command,
	(void *)d_enum_created, (void *)d_escape, (void *)d_poll, (void *)d_send_data, (void *)d_effects_file, (void *)d_write_file, (void *)d_action_map, (void *)d_action_map, (void *)d_image_info};

// --- IDirectInput8 -------------------------------------------------------------------------------------------------
typedef struct { const void *const *v; _Atomic int refs; bool large, init; } Di;
static const char *const id_di[] = {"bf798030-483a-4da2-aa99-5d64ed369700", "bf798031-483a-4da2-aa99-5d64ed369700", NULL};
static WINAPI long i_qi(Di *d, const void *iid, void **out) {
	if (out && iid && (guid_est(iid, id_di[0]) || guid_est(iid, id_di[1]))) { d->large = guid_est(iid, id_di[1]); d->refs++; *out = d; return S_OK; }
	return com_demande(d, iid, out, id_di + 2);
}
static WINAPI uint32_t i_addref(Di *d) { return ++d->refs; }
static WINAPI uint32_t i_release(Di *d) { int r = --d->refs; if (!r) free(d); return r; }
static bool trouver(const Guid *g, int *genre, int *i) {
	*i = 0;
	if (guid_eq(g, &sys_clavier)) { *genre = CLAVIER; return true; }
	if (guid_eq(g, &sys_souris)) { *genre = SOURIS; return true; }
	for (int k = 0; k < MANETTES; k++) {
		Guid a = instance_manette(k);
		const Manette *m;
		if (guid_eq(g, &a) && (m = manette(k)) && m->la) { *genre = MANETTE; *i = k; return true; }
	}
	return false;
}
static WINAPI long i_create(Di *d, const Guid *g, Dev **out, void *outer) {
	if (!out || !g) return E_POINTER;
	*out = NULL;
	int genre, i;
	if (!trouver(g, &genre, &i)) return DI_PAS_ENREGISTRE;
	Dev *x = calloc(1, sizeof *x);
	if (!x) return E_MEMORY;
	x->v = dev_v; x->refs = 1; x->large = d->large; x->genre = genre; x->manette = i; x->absolu = genre != SOURIS;
	if (!objets(x)) { free(x); return E_MEMORY; }
	*out = x;
	return S_OK;
}
typedef BOOL (WINAPI *EnumDev)(const void *, void *);
static WINAPI long i_enum(Di *d, uint32_t classe, EnumDev f, void *ctx, uint32_t drapeaux) {
	if (!f) return DI_PARAM;
	if (drapeaux & 0x100) { // DIEDFL_FORCEFEEDBACK : aucun
		return S_OK;
	}
	uint8_t p[1100];
	// classes DI8DEVCLASS (1 : autre, 2 : pointeur, 3 : clavier, 4 : manettes) ou types DI8DEVTYPE (0x12, 0x13, 0x15...)
	bool tout = !classe, manettes = tout || classe == 4 || (classe >= 0x14 && classe <= 0x18), souris = tout || classe == 2 || classe == 0x12, clavier = tout || classe == 3 || classe == 0x13;
	if (souris && instance(SOURIS, 0, p, d->large) && !f(p, ctx)) return S_OK;
	if (clavier && instance(CLAVIER, 0, p, d->large) && !f(p, ctx)) return S_OK;
	for (int i = 0; manettes && i < MANETTES; i++) if (instance(MANETTE, i, p, d->large) && !f(p, ctx)) break;
	return S_OK;
}
static WINAPI long i_status(Di *d, const Guid *g) { int genre, i; if (!g) return E_POINTER; return trouver(g, &genre, &i) ? S_OK : S_FALSE; }
static WINAPI long i_panel(Di *d, uintptr_t hwnd, DWORD f) { return E_NOTIMPL; }
static WINAPI long i_init(Di *d, void *inst, DWORD version) { if (version < 0x0800) return HR(0x80070481); d->init = true; return S_OK; }
static WINAPI long i_find(Di *d, const Guid *c, const void *nom, Guid *g) { return DI_PAS_ENREGISTRE; }
static WINAPI long i_actions(Di *d, const void *u, void *a, void *f, void *ctx, DWORD x) { return E_NOTIMPL; }
static WINAPI long i_configure(Di *d, void *f, void *p, DWORD x, void *ctx) { return E_NOTIMPL; }
static const void *const di_v[] = {(void *)i_qi, (void *)i_addref, (void *)i_release, (void *)i_create, (void *)i_enum, (void *)i_status, (void *)i_panel, (void *)i_init,
	(void *)i_find, (void *)i_actions, (void *)i_configure};
static Di *nouveau(void) {
	Di *d = calloc(1, sizeof *d);
	if (d) d->v = di_v, d->refs = 1;
	return d;
}
long dinput_classe(const Guid *clsid, const void *iid, void **out) {
	Di *d = nouveau();
	if (!d) return E_MEMORY;
	long r = i_qi(d, iid, out);
	i_release(d);
	return r;
}
W(long, DirectInput8Create, void *inst, DWORD version, const Guid *iid, void **out, void *outer) {
	if (!out) return E_POINTER;
	*out = NULL;
	if (version < 0x0800) return HR(0x80070481); // DIERR_OLDDIRECTINPUTVERSION
	Di *d = nouveau();
	if (!d || !iid) { free(d); return DI_PARAM; }
	long r = i_qi(d, iid, out);
	i_release(d);
	if (!r) ((Di *)*out)->init = true;
	return r;
}
