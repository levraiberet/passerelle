// msvcp140 : locales et facettes. Les nombres (et les dates, msvcp_io.c) suivent la langue (langue.c) ; le classement et les
// classes de caracteres restent ceux de la locale « C ».
#include <time.h>
#include "msvcp.h"

// --- _Lockit ------------------------------------------------------------------------------
static pthread_mutex_t lockit;
__attribute__((constructor)) static void lockit_init(void) {
	pthread_mutexattr_t a;
	pthread_mutexattr_init(&a);
	pthread_mutexattr_settype(&a, PTHREAD_MUTEX_RECURSIVE);
	pthread_mutex_init(&lockit, &a);
}
MT(void *, lockit_ctor, M("??0_Lockit@std@@QAE@H@Z", "??0_Lockit@std@@QEAA@H@Z"), int *self, int kind) { *self = kind; pthread_mutex_lock(&lockit); return self; }
MT(void *, lockit_ctor0, M("??0_Lockit@std@@QAE@XZ", "??0_Lockit@std@@QEAA@XZ"), int *self) { *self = 0; pthread_mutex_lock(&lockit); return self; }
MT(void, lockit_dtor, M("??1_Lockit@std@@QAE@XZ", "??1_Lockit@std@@QEAA@XZ"), int *self) { pthread_mutex_unlock(&lockit); }

// --- _Yarn : une chaine possedee ------------------------------------------------------------
static void yarn_set(Yarn *y, const char *s) {
	char *d = s ? strcpy(heap_alloc(strlen(s) + 1, false), s) : NULL;
	heap_free(y->ptr);
	y->ptr = d; y->nul = 0;
}
MT(void *, yarn_assign, M("??4?$_Yarn@D@std@@QAEAAV01@PBD@Z", "??4?$_Yarn@D@std@@QEAAAEAV01@PEBD@Z"), Yarn *y, const char *s) { yarn_set(y, s); return y; }
MT(const char *, yarn_cstr, M("?c_str@?$_Yarn@D@std@@QBEPBDXZ", "?c_str@?$_Yarn@D@std@@QEBAPEBDXZ"), const Yarn *y) { return y->ptr ? y->ptr : &y->nul; }
ALIAS_AS(M("?_C_str@?$_Yarn@D@std@@QBEPBDXZ", "?_C_str@?$_Yarn@D@std@@QEBAPEBDXZ"), yarn_cstr)
MT(bool, yarn_empty, M("?_Empty@?$_Yarn@D@std@@QBE_NXZ", "?_Empty@?$_Yarn@D@std@@QEBA_NXZ"), const Yarn *y) { return !y->ptr; }
typedef struct { wchar16 *ptr; wchar16 nul; } YarnW;
MT(const wchar16 *, yarnw_cstr, M("?_C_str@?$_Yarn@_W@std@@QBEPB_WXZ", "?_C_str@?$_Yarn@_W@std@@QEBAPEB_WXZ"), const YarnW *y) { return y->ptr ? y->ptr : &y->nul; }
MT(bool, yarnw_empty, M("?_Empty@?$_Yarn@_W@std@@QBE_NXZ", "?_Empty@?$_Yarn@_W@std@@QEBA_NXZ"), const YarnW *y) { return !y->ptr; }

// --- facettes et locales --------------------------------------------------------------------
void *vcall(const Facet *f, int slot) { return f->vft[slot]; }
static METHOD void facet_incref(Facet *f) { __atomic_add_fetch(&f->refs, 1, __ATOMIC_SEQ_CST); }
static METHOD Facet *facet_decref(Facet *f) { return __atomic_sub_fetch(&f->refs, 1, __ATOMIC_SEQ_CST) ? NULL : f; }
EXPORT(M("?_Incref@facet@locale@std@@UAEXXZ", "?_Incref@facet@locale@std@@UEAAXXZ"), facet_incref)
EXPORT(M("?_Decref@facet@locale@std@@UAEPAV_Facet_base@3@XZ", "?_Decref@facet@locale@std@@UEAAPEAV_Facet_base@3@XZ"), facet_decref)
static METHOD void *facet_delete(Facet *f, unsigned flags) { if (flags & 1) heap_free(f); return f; }
static void *const facet_vft[] = {(void *)facet_delete, (void *)facet_incref, (void *)facet_decref};
MT(void *, facet_ctor, M("??0facet@locale@std@@IAE@I@Z", "??0facet@locale@std@@IEAA@_K@Z"), Facet *f, size_t refs) { f->vft = facet_vft; f->refs = refs; return f; }
MT(void, facet_dtor, M("??1facet@locale@std@@MAE@XZ", "??1facet@locale@std@@MEAA@XZ"), Facet *f) { f->vft = facet_vft; }
FC(size_t, facet_getcat, M("?_Getcat@facet@locale@std@@SAIPAPBV123@PBV23@@Z", "?_Getcat@facet@locale@std@@SA_KPEAPEBV123@PEBV23@@Z"), const Facet **f, const Locale *l) { return (size_t)-1; }

static void release(Facet *f) { // « delete f->_Decref() »
	if (f && ((METHOD Facet *(*)(Facet *))f->vft[2])(f)) ((METHOD void *(*)(Facet *, unsigned))f->vft[0])(f, 1);
}
static CRTAPI void locimp_addfac(Locimp *p, Facet *f, size_t id);
static void locimp_clear(Locimp *p) {
	for (size_t i = 0; i < p->count; i++) release(p->vec[i]);
	heap_free(p->vec); heap_free(p->name.ptr);
	p->vec = NULL; p->count = 0; p->name.ptr = NULL;
}
static METHOD void *locimp_delete(Locimp *p, unsigned flags) { locimp_clear(p); if (flags & 1) heap_free(p); return p; }
static void *const locimp_vft[] = {(void *)locimp_delete, (void *)facet_incref, (void *)facet_decref};
static char nom_c[] = "C";
static Locimp classic = {{locimp_vft, 1u << 30}, NULL, 0, 0x3f, 0, {nom_c, 0}};
static Locimp *global_imp = &classic;
static Locale classic_locale = {{0}, &classic};
static Locimp *locimp_new(bool transparent) {
	Locimp *p = heap_alloc(sizeof *p, true);
	p->f.vft = locimp_vft; p->f.refs = 1; p->xparent = transparent;
	yarn_set(&p->name, "*");
	return p;
}
static void locimp_copy(Locimp *d, const Locimp *s) {
	d->catmask = s->catmask; d->xparent = s->xparent;
	if (s->name.ptr) yarn_set(&d->name, s->name.ptr);
	d->count = s->count;
	d->vec = s->count ? heap_alloc(s->count * sizeof *d->vec, true) : NULL;
	for (size_t i = 0; i < s->count; i++) if ((d->vec[i] = s->vec[i])) ((METHOD void (*)(Facet *))s->vec[i]->vft[1])(s->vec[i]);
}
void locale_new(Locale *l) { l->imp = global_imp; facet_incref(&global_imp->f); }
void locale_copy(Locale *d, const Locale *s) { d->imp = s->imp; facet_incref(&s->imp->f); }
void locale_drop(Locale *l) { if (l->imp) release(&l->imp->f); }
void locale_assign(Locale *d, const Locale *s) {
	if (d->imp == s->imp) return;
	release(&d->imp->f);
	locale_copy(d, s);
}
const Facet *locale_facet(const Locale *l, size_t id) {
	const Locimp *p = l->imp;
	if (id && id < p->count && p->vec[id]) return p->vec[id];
	return NULL;
}
FC(Locimp *, loc_init, M("?_Init@locale@std@@CAPAV_Locimp@12@_N@Z", "?_Init@locale@std@@CAPEAV_Locimp@12@_N@Z"), bool incref) { if (incref) facet_incref(&global_imp->f); return global_imp; }
FC(Locimp *, loc_getglobal, M("?_Getgloballocale@locale@std@@CAPAV_Locimp@12@XZ", "?_Getgloballocale@locale@std@@CAPEAV_Locimp@12@XZ"), void) { return global_imp; }
FC(void, loc_setglobal, M("?_Setgloballocale@locale@std@@CAXPAX@Z", "?_Setgloballocale@locale@std@@CAXPEAX@Z"), Locimp *p) { global_imp = p; }
FC(const Locale *, loc_classic, M("?classic@locale@std@@SAABV12@XZ", "?classic@locale@std@@SAAEBV12@XZ"), void) { return &classic_locale; }
FC(Locale *, loc_global, M("?global@locale@std@@SA?AV12@ABV12@@Z", "?global@locale@std@@SA?AV12@AEBV12@@Z"), Locale *r, const Locale *l) {
	r->imp = global_imp; // la reference de la globale passe a l'appelant
	global_imp = l->imp;
	facet_incref(&global_imp->f);
	if (global_imp->name.ptr && strcmp(global_imp->name.ptr, "*")) crt_setlocale(0, global_imp->name.ptr);
	return r;
}
FC(Locimp *, locimp_new1, M("?_New_Locimp@_Locimp@locale@std@@CAPAV123@_N@Z", "?_New_Locimp@_Locimp@locale@std@@CAPEAV123@_N@Z"), bool transparent) { return locimp_new(transparent); }
FC(Locimp *, locimp_new2, M("?_New_Locimp@_Locimp@locale@std@@CAPAV123@ABV123@@Z", "?_New_Locimp@_Locimp@locale@std@@CAPEAV123@AEBV123@@Z"), const Locimp *s) {
	Locimp *p = locimp_new(false);
	locimp_copy(p, s);
	return p;
}
FC(void, locimp_addfac, M("?_Locimp_Addfac@_Locimp@locale@std@@CAXPAV123@PAVfacet@23@I@Z", "?_Locimp_Addfac@_Locimp@locale@std@@CAXPEAV123@PEAVfacet@23@_K@Z"), Locimp *p, Facet *f, size_t id) {
	if (id >= 4096) return;
	if (id >= p->count) {
		Facet **v = heap_alloc((id + 1) * sizeof *v, true);
		if (p->count) memcpy(v, p->vec, p->count * sizeof *v);
		heap_free(p->vec);
		p->vec = v; p->count = id + 1;
	}
	facet_incref(f);
	release(p->vec[id]);
	p->vec[id] = f;
}
FC(void, locimp_ctor, M("?_Locimp_ctor@_Locimp@locale@std@@CAXPAV123@ABV123@@Z", "?_Locimp_ctor@_Locimp@locale@std@@CAXPEAV123@AEBV123@@Z"), Locimp *d, const Locimp *s) { locimp_copy(d, s); }
FC(void, locimp_dtor, M("?_Locimp_dtor@_Locimp@locale@std@@CAXPAV123@@Z", "?_Locimp_dtor@_Locimp@locale@std@@CAXPEAV123@@Z"), Locimp *p) { locimp_clear(p); }
// identifiants des facettes (le programme les attribue au premier usage)
static int id_cnt;
DATA("?_Id_cnt@id@locale@std@@0HA", id_cnt)
#define ID(v, t) static size_t v; DATA("?id@?$" t "@std@@2V0locale@2@A", v)
size_t id_numpunct_c, id_numpunct_w;
DATA("?id@?$numpunct@D@std@@2V0locale@2@A", id_numpunct_c)
DATA("?id@?$numpunct@_W@std@@2V0locale@2@A", id_numpunct_w)
ID(id1, "codecvt@DDU_Mbstatet@@") ID(id2, "codecvt@_WDU_Mbstatet@@") ID(id3, "codecvt@GDU_Mbstatet@@") ID(id4, "codecvt@_SDU_Mbstatet@@") ID(id5, "codecvt@_UDU_Mbstatet@@")
size_t id_ctype_c;
DATA("?id@?$ctype@D@std@@2V0locale@2@A", id_ctype_c)
ID(id6, "collate@D") ID(id7, "collate@_W") ID(id8, "collate@G") ID(id10, "ctype@_W") ID(id11, "ctype@G")
ID(id12, "messages@D") ID(id13, "messages@_W") ID(id14, "numpunct@G")
ID(id15, "num_get@DV?$istreambuf_iterator@DU?$char_traits@D@std@@@std@@") ID(id16, "num_put@DV?$ostreambuf_iterator@DU?$char_traits@D@std@@@std@@")
ID(id17, "num_get@_WV?$istreambuf_iterator@_WU?$char_traits@_W@std@@@std@@") ID(id18, "num_put@_WV?$ostreambuf_iterator@_WU?$char_traits@_W@std@@@std@@")
ID(id19, "time_get@DV?$istreambuf_iterator@DU?$char_traits@D@std@@@std@@") ID(id20, "time_put@DV?$ostreambuf_iterator@DU?$char_traits@D@std@@@std@@")
ID(id21, "time_get@_WV?$istreambuf_iterator@_WU?$char_traits@_W@std@@@std@@") ID(id22, "time_put@_WV?$ostreambuf_iterator@_WU?$char_traits@_W@std@@@std@@")
ID(id23, "moneypunct@D$0A@") ID(id24, "moneypunct@D$00") ID(id25, "moneypunct@_W$0A@") ID(id26, "moneypunct@_W$00")

// locale("nom") : seule la facette des nombres est posee d'avance (sans quoi la premiere creee servirait a toutes les
// langues) ; les autres sont creees a la demande. Methodes rangees comme numpunct<char> et numpunct<wchar_t>.
typedef struct { Facet f; const Langue *l; } NumPunct;
static METHOD int np_point(const NumPunct *f) { return (uint8_t)f->l->dec; }
static METHOD int np_sep(const NumPunct *f) { return f->l->mil[0] ? (uint8_t)f->l->mil[0] : ','; }
static METHOD int np_wsep(const NumPunct *f) { return f->l->wmil ? f->l->wmil : ','; }
static MsStr *courte(MsStr *r, const char *s, int large) { // std::string ou std::wstring d'au plus 7 caracteres
	memset(r, 0, sizeof *r);
	r->size = strlen(s);
	r->res = large ? 7 : 15;
	for (size_t i = 0; i < r->size; i++) if (large) ((wchar16 *)r->u.b)[i] = s[i]; else r->u.b[i] = s[i];
	return r;
}
#define NPS(nom, large, texte) static METHOD MsStr *nom(const NumPunct *f, MsStr *r) { return courte(r, texte, large); }
NPS(np_group, 0, f->l->mil[0] ? "\3" : "")
NPS(np_false, 0, "false") NPS(np_true, 0, "true") NPS(np_wfalse, 1, "false") NPS(np_wtrue, 1, "true")
static METHOD void *np_delete(NumPunct *f, unsigned flags) { if (flags & 1) heap_free(f); return f; }
static void *const np_vft[] = {(void *)np_delete, (void *)facet_incref, (void *)facet_decref, (void *)np_point, (void *)np_sep, (void *)np_group, (void *)np_false, (void *)np_true};
static void *const wnp_vft[] = {(void *)np_delete, (void *)facet_incref, (void *)facet_decref, (void *)np_point, (void *)np_wsep, (void *)np_group, (void *)np_wfalse, (void *)np_wtrue};
static void np_add(Locimp *p, size_t *id, void *const *vft, const Langue *l) {
	if (!*id) *id = __atomic_add_fetch(&id_cnt, 1, __ATOMIC_SEQ_CST);
	NumPunct *f = heap_alloc(sizeof *f, true);
	f->f.vft = vft; f->l = l;
	locimp_addfac(p, &f->f, *id);
}
const Langue *locale_langue(const Locale *l) { // celle des nombres ; « C » si la facette n'est pas des notres
	const Facet *f = locale_facet(l, id_numpunct_c);
	return f && f->vft == np_vft ? ((const NumPunct *)f)->l : &langue_c;
}
// --- la locale C ----------------------------------------------------------------------------
enum { UP = 1, LO = 2, DI = 4, SP = 8, PU = 0x10, CN = 0x20, BL = 0x40, HX = 0x80 };
static short table[257]; // table[0] : EOF
__attribute__((constructor)) static void table_init(void) {
	for (int c = 0; c < 128; c++)
		table[c + 1] = c >= 'A' && c <= 'Z' ? UP | (c <= 'F' ? HX : 0) : c >= 'a' && c <= 'z' ? LO | (c <= 'f' ? HX : 0) : c >= '0' && c <= '9' ? DI | HX
			: c == ' ' ? SP | BL : c >= 9 && c <= 13 ? SP | CN : c < 32 || c == 127 ? CN : PU;
}
typedef struct { unsigned page; const short *table; int delfl; wchar16 *name; } Ctypevec;
typedef struct { unsigned page, mbcurmax; int isclocale; uint8_t lead[32]; } Cvtvec;
typedef struct { unsigned page; wchar16 *name; } Collvec;
typedef struct { uint8_t lock[4 + M(0, 4)]; Yarn days, months, wdays, wmonths, old, neu; } Locinfo;
_Static_assert(sizeof(Locinfo) == M(52, 104), "_Locinfo");
static const Ctypevec ctypevec = {0, table + 1, 0, NULL};
static const Cvtvec cvtvec = {0, 1, 1, {0}};
// comme Microsoft, _Locinfo change la locale C le temps de construire les facettes
static void locinfo_init(Locinfo *li, const char *name) {
	memset(li, 0, sizeof *li);
	pthread_mutex_lock(&lockit);
	yarn_set(&li->old, crt_setlocale(0, NULL));
	const char *neu = crt_setlocale(0, name ? name : "C");
	yarn_set(&li->neu, neu ? neu : "*");
}
MT(void *, locinfo_ctor, M("??0_Locinfo@std@@QAE@PBD@Z", "??0_Locinfo@std@@QEAA@PEBD@Z"), Locinfo *li, const char *name) { locinfo_init(li, name); return li; }
MT(void *, locinfo_ctor2, M("??0_Locinfo@std@@QAE@HPBD@Z", "??0_Locinfo@std@@QEAA@HPEBD@Z"), Locinfo *li, int cat, const char *name) { locinfo_init(li, name); return li; }
MT(void, locinfo_dtor, M("??1_Locinfo@std@@QAE@XZ", "??1_Locinfo@std@@QEAA@XZ"), Locinfo *li) {
	if (li->old.ptr) crt_setlocale(0, li->old.ptr);
	heap_free(li->days.ptr); heap_free(li->months.ptr); heap_free(li->wdays.ptr); heap_free(li->wmonths.ptr); heap_free(li->old.ptr); heap_free(li->neu.ptr);
	pthread_mutex_unlock(&lockit);
}
FC(Locimp *, loc_makeloc, M("?_Makeloc@_Locimp@locale@std@@CAPAV123@ABV_Locinfo@3@HPAV123@PBV23@@Z", "?_Makeloc@_Locimp@locale@std@@CAPEAV123@AEBV_Locinfo@3@HPEAV123@PEBV23@@Z"), const Locinfo *info, int cat, Locimp *p, const Locale *from) {
	char canon[64];
	const Langue *l = info->neu.ptr ? langue_trouver(info->neu.ptr, canon, sizeof canon) : NULL;
	if (l && cat & 8) { np_add(p, &id_numpunct_c, np_vft, l); np_add(p, &id_numpunct_w, wnp_vft, l); } // 8 : std::locale::numeric
	if (l && cat & 0x10) { // 0x10 : std::locale::time
		if (!id20) id20 = __atomic_add_fetch(&id_cnt, 1, __ATOMIC_SEQ_CST);
		Facet *f = NULL;
		msvcp_time_facet(&f, l);
		locimp_addfac(p, f, id20);
	}
	return p;
}
MT(const char *, locinfo_name, M("?_Getname@_Locinfo@std@@QBEPBDXZ", "?_Getname@_Locinfo@std@@QEBAPEBDXZ"), const Locinfo *li) { return li->neu.ptr ? li->neu.ptr : &li->neu.nul; }
MT(void *, locinfo_addcats, M("?_Addcats@_Locinfo@std@@QAEAAV12@HPBD@Z", "?_Addcats@_Locinfo@std@@QEAAAEAV12@HPEBD@Z"), Locinfo *li, int cat, const char *name) { return li; }
MT(Collvec *, locinfo_coll, M("?_Getcoll@_Locinfo@std@@QBE?AU_Collvec@@XZ", "?_Getcoll@_Locinfo@std@@QEBA?AU_Collvec@@XZ"), const Locinfo *li, Collvec *r) { *r = (Collvec){0, NULL}; return r; }
MT(Ctypevec *, locinfo_ctype, M("?_Getctype@_Locinfo@std@@QBE?AU_Ctypevec@@XZ", "?_Getctype@_Locinfo@std@@QEBA?AU_Ctypevec@@XZ"), const Locinfo *li, Ctypevec *r) { *r = ctypevec; return r; }
MT(Cvtvec *, locinfo_cvt, M("?_Getcvt@_Locinfo@std@@QBE?AU_Cvtvec@@XZ", "?_Getcvt@_Locinfo@std@@QEBA?AU_Cvtvec@@XZ"), const Locinfo *li, Cvtvec *r) { *r = cvtvec; return r; }
MT(const char *, locinfo_false, M("?_Getfalse@_Locinfo@std@@QBEPBDXZ", "?_Getfalse@_Locinfo@std@@QEBAPEBDXZ"), const Locinfo *li) { return "false"; }
MT(const char *, locinfo_true, M("?_Gettrue@_Locinfo@std@@QBEPBDXZ", "?_Gettrue@_Locinfo@std@@QEBAPEBDXZ"), const Locinfo *li) { return "true"; }
MT(int, locinfo_order, M("?_Getdateorder@_Locinfo@std@@QBEHXZ", "?_Getdateorder@_Locinfo@std@@QEBAHXZ"), const Locinfo *li) { return 2; }

// --- fonctions C de la locale (collate, ctype, codecvt des en-tetes) --------------------------
FC(Ctypevec *, c_getctype, "_Getctype", Ctypevec *r) { *r = ctypevec; return r; }
FC(Cvtvec *, c_getcvt, "_Getcvt", Cvtvec *r) { *r = cvtvec; return r; }
FC(Collvec *, c_getcoll, "_Getcoll", Collvec *r) { *r = (Collvec){0, NULL}; return r; }
FC(int, c_dateorder, "_Getdateorder", void) { return 2; }
FC(int, c_tolower, "_Tolower", int c, const Ctypevec *v) { return c >= 'A' && c <= 'Z' ? c + 32 : c; }
FC(int, c_toupper, "_Toupper", int c, const Ctypevec *v) { return c >= 'a' && c <= 'z' ? c - 32 : c; }
FC(wchar16, c_towlower, "_Towlower", wchar16 c, const Ctypevec *v) { return c >= 'A' && c <= 'Z' ? c + 32 : c; }
FC(wchar16, c_towupper, "_Towupper", wchar16 c, const Ctypevec *v) { return c >= 'a' && c <= 'z' ? c - 32 : c; }
static short wtype(wchar16 c) { return c < 128 ? table[c + 1] : 0; }
FC(short, c_getwctype, "_Getwctype", wchar16 c, const Ctypevec *v) { return wtype(c); }
FC(const wchar16 *, c_getwctypes, "_Getwctypes", const wchar16 *a, const wchar16 *b, short *d, const Ctypevec *v) { for (; a < b; a++) *d++ = wtype(*a); return b; }
FC(int, c_strcoll, "_Strcoll", const char *a, const char *ae, const char *b, const char *be, const Collvec *v) {
	size_t n = ae - a, m = be - b;
	int r = memcmp(a, b, n < m ? n : m);
	return r ? (r < 0 ? -1 : 1) : n == m ? 0 : n < m ? -1 : 1;
}
FC(int, c_wcscoll, "_Wcscoll", const wchar16 *a, const wchar16 *ae, const wchar16 *b, const wchar16 *be, const Collvec *v) {
	for (; a < ae && b < be; a++, b++) if (*a != *b) return *a < *b ? -1 : 1;
	return a < ae ? 1 : b < be ? -1 : 0;
}
FC(size_t, c_strxfrm, "_Strxfrm", char *d, char *de, const char *a, const char *ae, const Collvec *v) {
	size_t n = ae - a;
	if (n <= (size_t)(de - d)) memcpy(d, a, n);
	return n;
}
FC(size_t, c_wcsxfrm, "_Wcsxfrm", wchar16 *d, wchar16 *de, const wchar16 *a, const wchar16 *ae, const Collvec *v) {
	size_t n = ae - a;
	if (n <= (size_t)(de - d)) memcpy(d, a, n * 2);
	return n;
}
FC(int, c_mbrtowc, "_Mbrtowc", wchar16 *d, const char *s, size_t n, void *state, const Cvtvec *v) {
	if (!s || !n) return 0;
	if (d) *d = (uint8_t)*s;
	return *s != 0;
}
FC(int, c_wcrtomb, "_Wcrtomb", char *d, wchar16 c, void *state, const Cvtvec *v) {
	if (c > 255) { if (builtin("_errno")) *((int *(CRTAPI *)(void))builtin("_errno"))() = 42; return -1; }
	if (d) *d = c;
	return 1;
}

// --- ctype<char> -------------------------------------------------------------------------------
typedef struct { Facet f; Ctypevec c; } Ctype;
static void *facet_new(size_t n, void *const *vft) { Facet *f = heap_alloc(n, true); f->vft = vft; return f; }
#define C1(t) ((METHOD t (*)(const Ctype *, char)) 0)
static METHOD char ct_dolower(const Ctype *t, char c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; }
static METHOD char ct_doupper(const Ctype *t, char c) { return c >= 'a' && c <= 'z' ? c - 32 : c; }
static METHOD const char *ct_dolower_n(const Ctype *t, char *a, const char *b) { for (; a < b; a++) *a = ct_dolower(t, *a); return b; }
static METHOD const char *ct_doupper_n(const Ctype *t, char *a, const char *b) { for (; a < b; a++) *a = ct_doupper(t, *a); return b; }
static METHOD char ct_dowiden(const Ctype *t, char c) { return c; }
static METHOD const char *ct_dowiden_n(const Ctype *t, const char *a, const char *b, char *d) { memcpy(d, a, b - a); return b; }
static METHOD char ct_donarrow(const Ctype *t, char c, char dflt) { return c; }
static METHOD const char *ct_donarrow_n(const Ctype *t, const char *a, const char *b, char dflt, char *d) { memcpy(d, a, b - a); return b; }
EXPORT(M("?do_tolower@?$ctype@D@std@@MBEDD@Z", "?do_tolower@?$ctype@D@std@@MEBADD@Z"), ct_dolower)
EXPORT(M("?do_toupper@?$ctype@D@std@@MBEDD@Z", "?do_toupper@?$ctype@D@std@@MEBADD@Z"), ct_doupper)
EXPORT(M("?do_tolower@?$ctype@D@std@@MBEPBDPADPBD@Z", "?do_tolower@?$ctype@D@std@@MEBAPEBDPEADPEBD@Z"), ct_dolower_n)
EXPORT(M("?do_toupper@?$ctype@D@std@@MBEPBDPADPBD@Z", "?do_toupper@?$ctype@D@std@@MEBAPEBDPEADPEBD@Z"), ct_doupper_n)
EXPORT(M("?do_widen@?$ctype@D@std@@MBEDD@Z", "?do_widen@?$ctype@D@std@@MEBADD@Z"), ct_dowiden)
EXPORT(M("?do_widen@?$ctype@D@std@@MBEPBDPBD0PAD@Z", "?do_widen@?$ctype@D@std@@MEBAPEBDPEBD0PEAD@Z"), ct_dowiden_n)
EXPORT(M("?do_narrow@?$ctype@D@std@@MBEDDD@Z", "?do_narrow@?$ctype@D@std@@MEBADDD@Z"), ct_donarrow)
EXPORT(M("?do_narrow@?$ctype@D@std@@MBEPBDPBD0DPAD@Z", "?do_narrow@?$ctype@D@std@@MEBAPEBDPEBD0DPEAD@Z"), ct_donarrow_n)
static METHOD void *ct_delete(Ctype *t, unsigned flags) { if (flags & 1) heap_free(t); return t; }
static void *const ctype_vft[] = {(void *)ct_delete, (void *)facet_incref, (void *)facet_decref,
	(void *)ct_dolower_n, (void *)ct_dolower, (void *)ct_doupper_n, (void *)ct_doupper, (void *)ct_dowiden_n, (void *)ct_dowiden, (void *)ct_donarrow_n, (void *)ct_donarrow};
FC(size_t, ct_getcat, M("?_Getcat@?$ctype@D@std@@SAIPAPBVfacet@locale@2@PBV42@@Z", "?_Getcat@?$ctype@D@std@@SA_KPEAPEBVfacet@locale@2@PEBV42@@Z"), Facet **f, const Locale *l) {
	if (f && !*f) { Ctype *t = facet_new(sizeof *t, ctype_vft); t->c = ctypevec; *f = &t->f; }
	return 2; // _X_CTYPE
}
MT(void *, ct_ctor, M("??0?$ctype@D@std@@QAE@ABV_Locinfo@1@I@Z", "??0?$ctype@D@std@@QEAA@AEBV_Locinfo@1@_K@Z"), Ctype *t, const void *info, size_t refs) { t->f.vft = ctype_vft; t->f.refs = refs; t->c = ctypevec; return t; }
MT(void *, ct_ctor2, M("??0?$ctype@D@std@@QAE@PBF_NI@Z", "??0?$ctype@D@std@@QEAA@PEBF_N_K@Z"), Ctype *t, const short *tab, bool del, size_t refs) {
	t->f.vft = ctype_vft; t->f.refs = refs; t->c = ctypevec;
	if (tab) t->c.table = tab;
	return t;
}
MT(void, ct_dtor, M("??1?$ctype@D@std@@MAE@XZ", "??1?$ctype@D@std@@MEAA@XZ"), Ctype *t) {}
#define SLOT(t, n, type) ((METHOD type)VSLOT(t, n))
MT(bool, ct_is, M("?is@?$ctype@D@std@@QBE_NFD@Z", "?is@?$ctype@D@std@@QEBA_NFD@Z"), const Ctype *t, short mask, char c) { return t->c.table[(uint8_t)c] & mask; }
MT(const char *, ct_is_n, M("?is@?$ctype@D@std@@QBEPBDPBD0PAF@Z", "?is@?$ctype@D@std@@QEBAPEBDPEBD0PEAF@Z"), const Ctype *t, const char *a, const char *b, short *d) { for (; a < b; a++) *d++ = t->c.table[(uint8_t)*a]; return b; }
MT(const char *, ct_scan_is, M("?scan_is@?$ctype@D@std@@QBEPBDFPBD0@Z", "?scan_is@?$ctype@D@std@@QEBAPEBDFPEBD0@Z"), const Ctype *t, short mask, const char *a, const char *b) { while (a < b && !(t->c.table[(uint8_t)*a] & mask)) a++; return a; }
MT(const char *, ct_scan_not, M("?scan_not@?$ctype@D@std@@QBEPBDFPBD0@Z", "?scan_not@?$ctype@D@std@@QEBAPEBDFPEBD0@Z"), const Ctype *t, short mask, const char *a, const char *b) { while (a < b && t->c.table[(uint8_t)*a] & mask) a++; return a; }
MT(char, ct_lower, M("?tolower@?$ctype@D@std@@QBEDD@Z", "?tolower@?$ctype@D@std@@QEBADD@Z"), const Ctype *t, char c) { return SLOT(t, 4, char (*)(const Ctype *, char))(t, c); }
MT(const char *, ct_lower_n, M("?tolower@?$ctype@D@std@@QBEPBDPADPBD@Z", "?tolower@?$ctype@D@std@@QEBAPEBDPEADPEBD@Z"), const Ctype *t, char *a, const char *b) { return SLOT(t, 3, const char *(*)(const Ctype *, char *, const char *))(t, a, b); }
MT(char, ct_upper, M("?toupper@?$ctype@D@std@@QBEDD@Z", "?toupper@?$ctype@D@std@@QEBADD@Z"), const Ctype *t, char c) { return SLOT(t, 6, char (*)(const Ctype *, char))(t, c); }
MT(const char *, ct_upper_n, M("?toupper@?$ctype@D@std@@QBEPBDPADPBD@Z", "?toupper@?$ctype@D@std@@QEBAPEBDPEADPEBD@Z"), const Ctype *t, char *a, const char *b) { return SLOT(t, 5, const char *(*)(const Ctype *, char *, const char *))(t, a, b); }
MT(char, ct_widen, M("?widen@?$ctype@D@std@@QBEDD@Z", "?widen@?$ctype@D@std@@QEBADD@Z"), const Ctype *t, char c) { return SLOT(t, 8, char (*)(const Ctype *, char))(t, c); }
MT(const char *, ct_widen_n, M("?widen@?$ctype@D@std@@QBEPBDPBD0PAD@Z", "?widen@?$ctype@D@std@@QEBAPEBDPEBD0PEAD@Z"), const Ctype *t, const char *a, const char *b, char *d) { return SLOT(t, 7, const char *(*)(const Ctype *, const char *, const char *, char *))(t, a, b, d); }
MT(char, ct_narrow, M("?narrow@?$ctype@D@std@@QBEDDD@Z", "?narrow@?$ctype@D@std@@QEBADDD@Z"), const Ctype *t, char c, char dflt) { return SLOT(t, 10, char (*)(const Ctype *, char, char))(t, c, dflt); }
MT(const char *, ct_narrow_n, M("?narrow@?$ctype@D@std@@QBEPBDPBD0DPAD@Z", "?narrow@?$ctype@D@std@@QEBAPEBDPEBD0DPEAD@Z"), const Ctype *t, const char *a, const char *b, char dflt, char *d) { return SLOT(t, 9, const char *(*)(const Ctype *, const char *, const char *, char, char *))(t, a, b, dflt, d); }
MT(const short *, ct_table, M("?table@?$ctype@D@std@@QBEPBFXZ", "?table@?$ctype@D@std@@QEBAPEBFXZ"), const Ctype *t) { return t->c.table; }
FC(const short *, ct_classic, M("?classic_table@?$ctype@D@std@@SAPBFXZ", "?classic_table@?$ctype@D@std@@SAPEBFXZ"), void) { return table + 1; }

// --- ctype<wchar_t> ----------------------------------------------------------------------------
typedef struct { Facet f; Ctypevec c; Cvtvec cvt; } WCtype;
static METHOD bool wt_dois(const WCtype *t, short mask, wchar16 c) { return wtype(c) & mask; }
static METHOD const wchar16 *wt_dois_n(const WCtype *t, const wchar16 *a, const wchar16 *b, short *d) { for (; a < b; a++) *d++ = wtype(*a); return b; }
static METHOD const wchar16 *wt_doscan_is(const WCtype *t, short mask, const wchar16 *a, const wchar16 *b) { while (a < b && !(wtype(*a) & mask)) a++; return a; }
static METHOD const wchar16 *wt_doscan_not(const WCtype *t, short mask, const wchar16 *a, const wchar16 *b) { while (a < b && wtype(*a) & mask) a++; return a; }
static METHOD wchar16 wt_dolower(const WCtype *t, wchar16 c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; }
static METHOD wchar16 wt_doupper(const WCtype *t, wchar16 c) { return c >= 'a' && c <= 'z' ? c - 32 : c; }
static METHOD const wchar16 *wt_dolower_n(const WCtype *t, wchar16 *a, const wchar16 *b) { for (; a < b; a++) *a = wt_dolower(t, *a); return b; }
static METHOD const wchar16 *wt_doupper_n(const WCtype *t, wchar16 *a, const wchar16 *b) { for (; a < b; a++) *a = wt_doupper(t, *a); return b; }
static METHOD wchar16 wt_dowiden(const WCtype *t, char c) { return (uint8_t)c; }
static METHOD const char *wt_dowiden_n(const WCtype *t, const char *a, const char *b, wchar16 *d) { for (; a < b; a++) *d++ = (uint8_t)*a; return b; }
static METHOD char wt_donarrow(const WCtype *t, wchar16 c, char dflt) { return c < 256 ? c : dflt; }
static METHOD const wchar16 *wt_donarrow_n(const WCtype *t, const wchar16 *a, const wchar16 *b, char dflt, char *d) { for (; a < b; a++) *d++ = wt_donarrow(t, *a, dflt); return b; }
#define WN(s32, s64, f) EXPORT(M(s32, s64), f)
WN("?do_is@?$ctype@_W@std@@MBE_NF_W@Z", "?do_is@?$ctype@_W@std@@MEBA_NF_W@Z", wt_dois)
WN("?do_is@?$ctype@_W@std@@MBEPB_WPB_W0PAF@Z", "?do_is@?$ctype@_W@std@@MEBAPEB_WPEB_W0PEAF@Z", wt_dois_n)
WN("?do_scan_is@?$ctype@_W@std@@MBEPB_WFPB_W0@Z", "?do_scan_is@?$ctype@_W@std@@MEBAPEB_WFPEB_W0@Z", wt_doscan_is)
WN("?do_scan_not@?$ctype@_W@std@@MBEPB_WFPB_W0@Z", "?do_scan_not@?$ctype@_W@std@@MEBAPEB_WFPEB_W0@Z", wt_doscan_not)
WN("?do_tolower@?$ctype@_W@std@@MBE_W_W@Z", "?do_tolower@?$ctype@_W@std@@MEBA_W_W@Z", wt_dolower)
WN("?do_toupper@?$ctype@_W@std@@MBE_W_W@Z", "?do_toupper@?$ctype@_W@std@@MEBA_W_W@Z", wt_doupper)
WN("?do_tolower@?$ctype@_W@std@@MBEPB_WPA_WPB_W@Z", "?do_tolower@?$ctype@_W@std@@MEBAPEB_WPEA_WPEB_W@Z", wt_dolower_n)
WN("?do_toupper@?$ctype@_W@std@@MBEPB_WPA_WPB_W@Z", "?do_toupper@?$ctype@_W@std@@MEBAPEB_WPEA_WPEB_W@Z", wt_doupper_n)
WN("?do_widen@?$ctype@_W@std@@MBE_WD@Z", "?do_widen@?$ctype@_W@std@@MEBA_WD@Z", wt_dowiden)
WN("?do_widen@?$ctype@_W@std@@MBEPBDPBD0PA_W@Z", "?do_widen@?$ctype@_W@std@@MEBAPEBDPEBD0PEA_W@Z", wt_dowiden_n)
WN("?do_narrow@?$ctype@_W@std@@MBED_WD@Z", "?do_narrow@?$ctype@_W@std@@MEBAD_WD@Z", wt_donarrow)
WN("?do_narrow@?$ctype@_W@std@@MBEPB_WPB_W0DPAD@Z", "?do_narrow@?$ctype@_W@std@@MEBAPEB_WPEB_W0DPEAD@Z", wt_donarrow_n)
static void *const wctype_vft[] = {(void *)ct_delete, (void *)facet_incref, (void *)facet_decref, (void *)wt_dois_n, (void *)wt_dois, (void *)wt_doscan_is, (void *)wt_doscan_not,
	(void *)wt_dolower_n, (void *)wt_dolower, (void *)wt_doupper_n, (void *)wt_doupper, (void *)wt_dowiden_n, (void *)wt_dowiden, (void *)wt_donarrow_n, (void *)wt_donarrow};
FC(size_t, wt_getcat, M("?_Getcat@?$ctype@_W@std@@SAIPAPBVfacet@locale@2@PBV42@@Z", "?_Getcat@?$ctype@_W@std@@SA_KPEAPEBVfacet@locale@2@PEBV42@@Z"), Facet **f, const Locale *l) {
	if (f && !*f) { WCtype *t = facet_new(sizeof *t, wctype_vft); t->c = ctypevec; t->cvt = cvtvec; *f = &t->f; }
	return 2;
}
MT(bool, wt_is, M("?is@?$ctype@_W@std@@QBE_NF_W@Z", "?is@?$ctype@_W@std@@QEBA_NF_W@Z"), const WCtype *t, short mask, wchar16 c) { return SLOT(t, 4, bool (*)(const WCtype *, short, wchar16))(t, mask, c); }
MT(const wchar16 *, wt_is_n, M("?is@?$ctype@_W@std@@QBEPB_WPB_W0PAF@Z", "?is@?$ctype@_W@std@@QEBAPEB_WPEB_W0PEAF@Z"), const WCtype *t, const wchar16 *a, const wchar16 *b, short *d) { return SLOT(t, 3, const wchar16 *(*)(const WCtype *, const wchar16 *, const wchar16 *, short *))(t, a, b, d); }
MT(wchar16, wt_lower, M("?tolower@?$ctype@_W@std@@QBE_W_W@Z", "?tolower@?$ctype@_W@std@@QEBA_W_W@Z"), const WCtype *t, wchar16 c) { return SLOT(t, 8, wchar16 (*)(const WCtype *, wchar16))(t, c); }
MT(wchar16, wt_upper, M("?toupper@?$ctype@_W@std@@QBE_W_W@Z", "?toupper@?$ctype@_W@std@@QEBA_W_W@Z"), const WCtype *t, wchar16 c) { return SLOT(t, 10, wchar16 (*)(const WCtype *, wchar16))(t, c); }
MT(const wchar16 *, wt_lower_n, M("?tolower@?$ctype@_W@std@@QBEPB_WPA_WPB_W@Z", "?tolower@?$ctype@_W@std@@QEBAPEB_WPEA_WPEB_W@Z"), const WCtype *t, wchar16 *a, const wchar16 *b) { return SLOT(t, 7, const wchar16 *(*)(const WCtype *, wchar16 *, const wchar16 *))(t, a, b); }
MT(const wchar16 *, wt_upper_n, M("?toupper@?$ctype@_W@std@@QBEPB_WPA_WPB_W@Z", "?toupper@?$ctype@_W@std@@QEBAPEB_WPEA_WPEB_W@Z"), const WCtype *t, wchar16 *a, const wchar16 *b) { return SLOT(t, 9, const wchar16 *(*)(const WCtype *, wchar16 *, const wchar16 *))(t, a, b); }
MT(wchar16, wt_widen, M("?widen@?$ctype@_W@std@@QBE_WD@Z", "?widen@?$ctype@_W@std@@QEBA_WD@Z"), const WCtype *t, char c) { return SLOT(t, 12, wchar16 (*)(const WCtype *, char))(t, c); }
MT(const char *, wt_widen_n, M("?widen@?$ctype@_W@std@@QBEPBDPBD0PA_W@Z", "?widen@?$ctype@_W@std@@QEBAPEBDPEBD0PEA_W@Z"), const WCtype *t, const char *a, const char *b, wchar16 *d) { return SLOT(t, 11, const char *(*)(const WCtype *, const char *, const char *, wchar16 *))(t, a, b, d); }
MT(char, wt_narrow, M("?narrow@?$ctype@_W@std@@QBED_WD@Z", "?narrow@?$ctype@_W@std@@QEBAD_WD@Z"), const WCtype *t, wchar16 c, char dflt) { return SLOT(t, 14, char (*)(const WCtype *, wchar16, char))(t, c, dflt); }
MT(const wchar16 *, wt_scan_is, M("?scan_is@?$ctype@_W@std@@QBEPB_WFPB_W0@Z", "?scan_is@?$ctype@_W@std@@QEBAPEB_WFPEB_W0@Z"), const WCtype *t, short mask, const wchar16 *a, const wchar16 *b) { return SLOT(t, 5, const wchar16 *(*)(const WCtype *, short, const wchar16 *, const wchar16 *))(t, mask, a, b); }
MT(const wchar16 *, wt_scan_not, M("?scan_not@?$ctype@_W@std@@QBEPB_WFPB_W0@Z", "?scan_not@?$ctype@_W@std@@QEBAPEB_WFPEB_W0@Z"), const WCtype *t, short mask, const wchar16 *a, const wchar16 *b) { return SLOT(t, 6, const wchar16 *(*)(const WCtype *, short, const wchar16 *, const wchar16 *))(t, mask, a, b); }
MT(const wchar16 *, wt_narrow_n, M("?narrow@?$ctype@_W@std@@QBEPB_WPB_W0DPAD@Z", "?narrow@?$ctype@_W@std@@QEBAPEB_WPEB_W0DPEAD@Z"), const WCtype *t, const wchar16 *a, const wchar16 *b, char dflt, char *d) { return SLOT(t, 13, const wchar16 *(*)(const WCtype *, const wchar16 *, const wchar16 *, char, char *))(t, a, b, dflt, d); }
MT(void *, wt_ctor0, M("??0?$ctype@_W@std@@QAE@I@Z", "??0?$ctype@_W@std@@QEAA@_K@Z"), WCtype *t, size_t refs) { t->f.vft = wctype_vft; t->f.refs = refs; t->c = ctypevec; t->cvt = cvtvec; return t; }
MT(char, wt_dn, M("?_Donarrow@?$ctype@_W@std@@IBED_WD@Z", "?_Donarrow@?$ctype@_W@std@@IEBAD_WD@Z"), const WCtype *t, wchar16 c, char dflt) { return c < 256 ? (char)c : dflt; }
MT(wchar16, wt_dw, M("?_Dowiden@?$ctype@_W@std@@IBE_WD@Z", "?_Dowiden@?$ctype@_W@std@@IEBA_WD@Z"), const WCtype *t, char c) { return (uint8_t)c; }

// --- codecvt<char,char> et codecvt<wchar_t,char> (locale C : un octet, un caractere) ------------
enum { CV_OK, CV_PARTIAL, CV_ERROR, CV_NOCONV };
typedef struct { Facet f; } Codecvt;
static METHOD bool cv_yes(const Codecvt *c) { return true; }
static METHOD bool cv_no(const Codecvt *c) { return false; }
static METHOD int cv_one(const Codecvt *c) { return 1; }
static METHOD int cv_in(const Codecvt *c, void *st, const char *a, const char *b, const char **mid, char *d, char *de, char **mid2) { *mid = a; *mid2 = d; return CV_NOCONV; }
static METHOD int cv_unshift(const Codecvt *c, void *st, char *d, char *de, char **mid) { *mid = d; return CV_NOCONV; }
static METHOD int cv_length(const Codecvt *c, void *st, const char *a, const char *b, size_t n) { size_t m = b - a; return n < m ? n : m; }
static METHOD int cvw_in(const Codecvt *c, void *st, const char *a, const char *b, const char **mid, wchar16 *d, wchar16 *de, wchar16 **mid2) {
	while (a < b && d < de) *d++ = (uint8_t)*a++;
	*mid = a; *mid2 = d;
	return a < b ? CV_PARTIAL : CV_OK;
}
static METHOD int cvw_out(const Codecvt *c, void *st, const wchar16 *a, const wchar16 *b, const wchar16 **mid, char *d, char *de, char **mid2) {
	int r = CV_OK;
	while (a < b) {
		if (*a > 255) { r = CV_ERROR; break; }
		if (d >= de) { r = CV_PARTIAL; break; }
		*d++ = *a++;
	}
	*mid = a; *mid2 = d;
	return r;
}
static METHOD int cvw_unshift(const Codecvt *c, void *st, char *d, char *de, char **mid) { *mid = d; return CV_OK; }
EXPORT(M("?do_always_noconv@codecvt_base@std@@MBE_NXZ", "?do_always_noconv@codecvt_base@std@@MEBA_NXZ"), cv_no)
EXPORT(M("?do_max_length@codecvt_base@std@@MBEHXZ", "?do_max_length@codecvt_base@std@@MEBAHXZ"), cv_one)
EXPORT(M("?do_encoding@codecvt_base@std@@MBEHXZ", "?do_encoding@codecvt_base@std@@MEBAHXZ"), cv_one)
WN("?do_always_noconv@?$codecvt@DDU_Mbstatet@@@std@@MBE_NXZ", "?do_always_noconv@?$codecvt@DDU_Mbstatet@@@std@@MEBA_NXZ", cv_yes)
WN("?do_in@?$codecvt@DDU_Mbstatet@@@std@@MBEHAAU_Mbstatet@@PBD1AAPBDPAD3AAPAD@Z", "?do_in@?$codecvt@DDU_Mbstatet@@@std@@MEBAHAEAU_Mbstatet@@PEBD1AEAPEBDPEAD3AEAPEAD@Z", cv_in)
WN("?do_unshift@?$codecvt@DDU_Mbstatet@@@std@@MBEHAAU_Mbstatet@@PAD1AAPAD@Z", "?do_unshift@?$codecvt@DDU_Mbstatet@@@std@@MEBAHAEAU_Mbstatet@@PEAD1AEAPEAD@Z", cv_unshift)
WN("?do_length@?$codecvt@DDU_Mbstatet@@@std@@MBEHAAU_Mbstatet@@PBD1I@Z", "?do_length@?$codecvt@DDU_Mbstatet@@@std@@MEBAHAEAU_Mbstatet@@PEBD1_K@Z", cv_length)
ALIAS_AS(M("?do_out@?$codecvt@DDU_Mbstatet@@@std@@MBEHAAU_Mbstatet@@PBD1AAPBDPAD3AAPAD@Z", "?do_out@?$codecvt@DDU_Mbstatet@@@std@@MEBAHAEAU_Mbstatet@@PEBD1AEAPEBDPEAD3AEAPEAD@Z"), cv_in)
WN("?do_always_noconv@?$codecvt@_WDU_Mbstatet@@@std@@MBE_NXZ", "?do_always_noconv@?$codecvt@_WDU_Mbstatet@@@std@@MEBA_NXZ", cv_no)
WN("?do_max_length@?$codecvt@_WDU_Mbstatet@@@std@@MBEHXZ", "?do_max_length@?$codecvt@_WDU_Mbstatet@@@std@@MEBAHXZ", cv_one)
WN("?do_encoding@?$codecvt@_WDU_Mbstatet@@@std@@MBEHXZ", "?do_encoding@?$codecvt@_WDU_Mbstatet@@@std@@MEBAHXZ", cv_one)
WN("?do_in@?$codecvt@_WDU_Mbstatet@@@std@@MBEHAAU_Mbstatet@@PBD1AAPBDPA_W3AAPA_W@Z", "?do_in@?$codecvt@_WDU_Mbstatet@@@std@@MEBAHAEAU_Mbstatet@@PEBD1AEAPEBDPEA_W3AEAPEA_W@Z", cvw_in)
WN("?do_out@?$codecvt@_WDU_Mbstatet@@@std@@MBEHAAU_Mbstatet@@PB_W1AAPB_WPAD3AAPAD@Z", "?do_out@?$codecvt@_WDU_Mbstatet@@@std@@MEBAHAEAU_Mbstatet@@PEB_W1AEAPEB_WPEAD3AEAPEAD@Z", cvw_out)
WN("?do_unshift@?$codecvt@_WDU_Mbstatet@@@std@@MBEHAAU_Mbstatet@@PAD1AAPAD@Z", "?do_unshift@?$codecvt@_WDU_Mbstatet@@@std@@MEBAHAEAU_Mbstatet@@PEAD1AEAPEAD@Z", cvw_unshift)
WN("?do_length@?$codecvt@_WDU_Mbstatet@@@std@@MBEHAAU_Mbstatet@@PBD1I@Z", "?do_length@?$codecvt@_WDU_Mbstatet@@@std@@MEBAHAEAU_Mbstatet@@PEBD1_K@Z", cv_length)
static void *const cvc_vft[] = {(void *)ct_delete, (void *)facet_incref, (void *)facet_decref, (void *)cv_yes, (void *)cv_one, (void *)cv_one,
	(void *)cv_in, (void *)cv_in, (void *)cv_unshift, (void *)cv_length};
static void *const cvw_vft[] = {(void *)ct_delete, (void *)facet_incref, (void *)facet_decref, (void *)cv_no, (void *)cv_one, (void *)cv_one,
	(void *)cvw_in, (void *)cvw_out, (void *)cvw_unshift, (void *)cv_length};
#define CVT(id, tbl, s32, s64) \
	FC(size_t, id##_getcat, M("?_Getcat@?$codecvt@" s32 "@std@@SAIPAPBVfacet@locale@2@PBV42@@Z", "?_Getcat@?$codecvt@" s64 "@std@@SA_KPEAPEBVfacet@locale@2@PEBV42@@Z"), Facet **f, const Locale *l) { \
		if (f && !*f) *f = facet_new(sizeof(Codecvt), tbl); \
		return 2; } \
	MT(void *, id##_ctor, M("??0?$codecvt@" s32 "@std@@QAE@I@Z", "??0?$codecvt@" s64 "@std@@QEAA@_K@Z"), Codecvt *c, size_t refs) { c->f.vft = tbl; c->f.refs = refs; return c; } \
	MT(void *, id##_ctor2, M("??0?$codecvt@" s32 "@std@@QAE@ABV_Locinfo@1@I@Z", "??0?$codecvt@" s64 "@std@@QEAA@AEBV_Locinfo@1@_K@Z"), Codecvt *c, const void *info, size_t refs) { c->f.vft = tbl; c->f.refs = refs; return c; } \
	MT(void, id##_dtor, M("??1?$codecvt@" s32 "@std@@MAE@XZ", "??1?$codecvt@" s64 "@std@@MEAA@XZ"), Codecvt *c) {}
CVT(cvc, cvc_vft, "DDU_Mbstatet@@", "DDU_Mbstatet@@")
CVT(cvw, cvw_vft, "_WDU_Mbstatet@@", "_WDU_Mbstatet@@")
MT(bool, cv_always, M("?always_noconv@codecvt_base@std@@QBE_NXZ", "?always_noconv@codecvt_base@std@@QEBA_NXZ"), const Codecvt *c) { return SLOT(c, 3, bool (*)(const Codecvt *))(c); }
MT(int, cv_maxlen, M("?max_length@codecvt_base@std@@QBEHXZ", "?max_length@codecvt_base@std@@QEBAHXZ"), const Codecvt *c) { return SLOT(c, 4, int (*)(const Codecvt *))(c); }
MT(int, cv_encoding, M("?encoding@codecvt_base@std@@QBEHXZ", "?encoding@codecvt_base@std@@QEBAHXZ"), const Codecvt *c) { return SLOT(c, 5, int (*)(const Codecvt *))(c); }
typedef METHOD int InOut(const Codecvt *, void *, const void *, const void *, const void **, void *, void *, void **);
MT(int, cv_do_in, M("?in@?$codecvt@DDU_Mbstatet@@@std@@QBEHAAU_Mbstatet@@PBD1AAPBDPAD3AAPAD@Z", "?in@?$codecvt@DDU_Mbstatet@@@std@@QEBAHAEAU_Mbstatet@@PEBD1AEAPEBDPEAD3AEAPEAD@Z"), const Codecvt *c, void *st, const void *a, const void *b, const void **mid, void *d, void *de, void **mid2) {
	return ((InOut *)VSLOT(c, 6))(c, st, a, b, mid, d, de, mid2);
}
MT(int, cv_do_out, M("?out@?$codecvt@DDU_Mbstatet@@@std@@QBEHAAU_Mbstatet@@PBD1AAPBDPAD3AAPAD@Z", "?out@?$codecvt@DDU_Mbstatet@@@std@@QEBAHAEAU_Mbstatet@@PEBD1AEAPEBDPEAD3AEAPEAD@Z"), const Codecvt *c, void *st, const void *a, const void *b, const void **mid, void *d, void *de, void **mid2) {
	return ((InOut *)VSLOT(c, 7))(c, st, a, b, mid, d, de, mid2);
}
ALIAS_AS(M("?in@?$codecvt@_WDU_Mbstatet@@@std@@QBEHAAU_Mbstatet@@PBD1AAPBDPA_W3AAPA_W@Z", "?in@?$codecvt@_WDU_Mbstatet@@@std@@QEBAHAEAU_Mbstatet@@PEBD1AEAPEBDPEA_W3AEAPEA_W@Z"), cv_do_in)
ALIAS_AS(M("?out@?$codecvt@_WDU_Mbstatet@@@std@@QBEHAAU_Mbstatet@@PB_W1AAPB_WPAD3AAPAD@Z", "?out@?$codecvt@_WDU_Mbstatet@@@std@@QEBAHAEAU_Mbstatet@@PEB_W1AEAPEB_WPEAD3AEAPEAD@Z"), cv_do_out)
typedef METHOD int Unshift(const Codecvt *, void *, char *, char *, char **);
MT(int, cv_do_unshift, M("?unshift@?$codecvt@DDU_Mbstatet@@@std@@QBEHAAU_Mbstatet@@PAD1AAPAD@Z", "?unshift@?$codecvt@DDU_Mbstatet@@@std@@QEBAHAEAU_Mbstatet@@PEAD1AEAPEAD@Z"), const Codecvt *c, void *st, char *d, char *de, char **mid) {
	return ((Unshift *)VSLOT(c, 8))(c, st, d, de, mid);
}
ALIAS_AS(M("?unshift@?$codecvt@_WDU_Mbstatet@@@std@@QBEHAAU_Mbstatet@@PAD1AAPAD@Z", "?unshift@?$codecvt@_WDU_Mbstatet@@@std@@QEBAHAEAU_Mbstatet@@PEAD1AEAPEAD@Z"), cv_do_unshift)

// ce que les classes derivees et les appels directs demandent encore
MT(int, cv_len_c, M("?length@?$codecvt@DDU_Mbstatet@@@std@@QBEHAAU_Mbstatet@@PBD1I@Z", "?length@?$codecvt@DDU_Mbstatet@@@std@@QEBAHAEAU_Mbstatet@@PEBD1_K@Z"), const Codecvt *c, void *st, const char *a, const char *b, size_t n) { return SLOT(c, 9, int (*)(const Codecvt *, void *, const char *, const char *, size_t))(c, st, a, b, n); }
ALIAS_AS(M("?length@?$codecvt@_WDU_Mbstatet@@@std@@QBEHAAU_Mbstatet@@PBD1I@Z", "?length@?$codecvt@_WDU_Mbstatet@@@std@@QEBAHAEAU_Mbstatet@@PEBD1_K@Z"), cv_len_c)
static METHOD void facet_init(void *f, const void *info) {}
EXPORT(M("?_Init@?$codecvt@DDU_Mbstatet@@@std@@IAEXABV_Locinfo@2@@Z", "?_Init@?$codecvt@DDU_Mbstatet@@@std@@IEAAXAEBV_Locinfo@2@@Z"), facet_init)
EXPORT(M("?_Init@?$codecvt@_WDU_Mbstatet@@@std@@IAEXABV_Locinfo@2@@Z", "?_Init@?$codecvt@_WDU_Mbstatet@@@std@@IEAAXAEBV_Locinfo@2@@Z"), facet_init)
EXPORT(M("?_Init@?$ctype@D@std@@IAEXABV_Locinfo@2@@Z", "?_Init@?$ctype@D@std@@IEAAXAEBV_Locinfo@2@@Z"), facet_init)
EXPORT(M("?_Init@?$ctype@_W@std@@IAEXABV_Locinfo@2@@Z", "?_Init@?$ctype@_W@std@@IEAAXAEBV_Locinfo@2@@Z"), facet_init)
static METHOD void facet_nothing(void *f) {}
EXPORT(M("?_Tidy@?$ctype@D@std@@IAEXXZ", "?_Tidy@?$ctype@D@std@@IEAAXXZ"), facet_nothing)
EXPORT(M("??1?$ctype@_W@std@@MAE@XZ", "??1?$ctype@_W@std@@MEAA@XZ"), facet_nothing)
static const size_t ctype_table_size = 256;
DATA(M("?table_size@?$ctype@D@std@@2IB", "?table_size@?$ctype@D@std@@2_KB"), ctype_table_size)
