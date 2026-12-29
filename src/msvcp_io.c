// msvcp140 : iostream. Les programmes instancient eux-memes les flux de fichiers et de chaines (en-tetes) ; la
// bibliotheque fournit ios, streambuf, istream, ostream (char et wchar_t) et les objets cin, cout, cerr, clog.
#include <sys/random.h>
#include <time.h>
#include "msvcp.h"

enum { F_SKIPWS = 1, F_UNITBUF = 2, F_UPPER = 4, F_SHOWBASE = 8, F_SHOWPOINT = 0x10, F_SHOWPOS = 0x20, F_LEFT = 0x40, F_RIGHT = 0x80,
	F_INTERNAL = 0x100, F_DEC = 0x200, F_OCT = 0x400, F_HEX = 0x800, F_SCI = 0x1000, F_FIXED = 0x2000, F_ALPHA = 0x4000, F_MASK = 0xffff,
	F_ADJUST = 0x1c0, F_BASE = 0xe00, F_FLOAT = 0x3000 };
enum { S_EOF = 1, S_FAIL = 2, S_BAD = 4, S_MASK = 0x17 };
#define SPACE_BITS 0x48 // ctype_base::space

typedef struct IosArr { struct IosArr *next; int index; int32_t lo; void *vp; } IosArr;
typedef struct FnArr { struct FnArr *next; int index; void (CRTAPI *fn)(int, void *, int); } FnArr;
typedef struct {
	void *const *vft;
	char pad[M(4, 0)];
	size_t stdstr;
	int state, except, fmtfl;
	win_i64 prec, wide;
	IosArr *arr;
	FnArr *calls;
	Locale *ploc;
} IosBase;
_Static_assert(sizeof(IosBase) == M(56, 72), "ios_base");
typedef struct Sb {
	void *const *vft;
	void *gfirst, *pfirst, **igfirst, **ipfirst, *gnext, *pnext, **ignext, **ipnext;
	int gcount, pcount, *igcount, *ipcount;
	Locale *ploc;
} Sb;
_Static_assert(sizeof(Sb) == M(56, 104), "basic_streambuf");
typedef struct { IosBase b; Sb *sb; void *tie; uint32_t fill; char pad[M(4, 0)]; } Ios; // fill : char ou wchar_t
_Static_assert(sizeof(Ios) == M(72, 96), "basic_ios");
typedef struct { win_i64 off, pos; struct { uint32_t wchar; uint16_t byte, state; } st; } Fpos;
_Static_assert(sizeof(Fpos) == 24, "fpos");
#define IOS(o) ((Ios *)((char *)(o) + (*(const int *const *)(o))[1])) // la base virtuelle basic_ios, par la vbtable
#define GCOUNT(o) (*(win_i64 *)((char *)(o) + 8))

// --- ios_base ---------------------------------------------------------------------------
static void clear_state(IosBase *b, int state) { // peut noter une exception : rendre la main aussitot apres
	b->state = state &= S_MASK;
	int f = state & b->except;
	if (f) msvcp_throw_code(X_FAILURE, f & S_BAD ? "ios_base::badbit set" : f & S_FAIL ? "ios_base::failbit set" : "ios_base::eofbit set", 1, &cat_iostream);
}
static __thread int op; // operations de flux ouvertes (entre _Lock et _Unlock)
static void set_bits(Ios *i, int s) {
	if (msvcp_prise) { // un rappel a lance pendant l'operation : badbit seul, a sa fermeture
		if (op) return;
		i->b.state |= S_BAD;
		msvcp_fin_prise((i->b.except & S_BAD) != 0);
		return;
	}
	if (s) clear_state(&i->b, i->b.state | s | (i->sb ? 0 : S_BAD));
}
static void callfns(IosBase *b, int ev) { for (FnArr *f = b->calls; f; f = f->next) f->fn(ev, b, f->index); }
static void tidy(IosBase *b) {
	callfns(b, 0);
	for (IosArr *a = b->arr, *n; a; a = n) { n = a->next; heap_free(a); }
	for (FnArr *a = b->calls, *n; a; a = n) { n = a->next; heap_free(a); }
	b->arr = NULL; b->calls = NULL;
}
static void ios_base_init(IosBase *b) {
	b->stdstr = 0; b->except = 0; b->fmtfl = F_SKIPWS | F_DEC; b->prec = 6; b->wide = 0; b->arr = NULL; b->calls = NULL; b->state = 0;
	b->ploc = heap_alloc(sizeof(Locale), true);
	locale_new(b->ploc);
}
static void ios_base_drop(IosBase *b) {
	if (b->stdstr) return;
	tidy(b);
	if (b->ploc) { locale_drop(b->ploc); heap_free(b->ploc); b->ploc = NULL; }
}
static METHOD void *ios_delete(IosBase *b, unsigned flags) { ios_base_drop(b); if (flags & 1) heap_free(b); return b; }
typedef struct { const void *vft; void *spare; char name[72]; } TypeInfo;
typedef struct { uint32_t sig, offset, cd, type, hier, self; } Locator;
static const void *ios_vft[2];
MT(void *, ios_base_ctor, M("??0ios_base@std@@IAE@XZ", "??0ios_base@std@@IEAA@XZ"), IosBase *b) { memset(b, 0, sizeof *b); b->vft = (void *const *)ios_vft + 1; return b; }
MT(void, ios_base_dtor, M("??1ios_base@std@@UAE@XZ", "??1ios_base@std@@UEAA@XZ"), IosBase *b) { ios_base_drop(b); }
FC(void, ios_base_dtor2, M("?_Ios_base_dtor@ios_base@std@@CAXPAV12@@Z", "?_Ios_base_dtor@ios_base@std@@CAXPEAV12@@Z"), IosBase *b) { ios_base_drop(b); }
FC(void, ios_addstd, M("?_Addstd@ios_base@std@@SAXPAV12@@Z", "?_Addstd@ios_base@std@@SAXPEAV12@@Z"), IosBase *b) {}
MT(void, ios_base_reinit, M("?_Init@ios_base@std@@IAEXXZ", "?_Init@ios_base@std@@IEAAXXZ"), IosBase *b) { ios_base_init(b); }
MT(void *, init_ctor, M("??0Init@ios_base@std@@QAE@XZ", "??0Init@ios_base@std@@QEAA@XZ"), void *s) { return s; }
MT(void, init_dtor, M("??1Init@ios_base@std@@QAE@XZ", "??1Init@ios_base@std@@QEAA@XZ"), void *s) {}
FC(void, init_ctor2, M("?_Init_ctor@Init@ios_base@std@@CAXPAV123@@Z", "?_Init_ctor@Init@ios_base@std@@CAXPEAV123@@Z"), void *s) {}
FC(void, init_dtor2, M("?_Init_dtor@Init@ios_base@std@@CAXPAV123@@Z", "?_Init_dtor@Init@ios_base@std@@CAXPEAV123@@Z"), void *s) {}
static bool sync_stdio = true;
FC(bool, ios_sync, "?sync_with_stdio@ios_base@std@@SA_N_N@Z", int v) { bool o = sync_stdio; sync_stdio = v & 1; return o; }
static int xindex;
FC(int, ios_xalloc, "?xalloc@ios_base@std@@SAHXZ", void) { return xindex++; }
static IosArr *findarr(IosBase *b, int idx) {
	IosArr *spare = NULL;
	for (IosArr *a = b->arr; a; a = a->next) {
		if (a->index == idx) return a;
		if (!spare && !a->lo && !a->vp) spare = a;
	}
	if (spare) { spare->index = idx; return spare; }
	IosArr *a = heap_alloc(sizeof *a, true);
	a->next = b->arr; a->index = idx;
	return b->arr = a;
}
MT(int32_t *, ios_iword, M("?iword@ios_base@std@@QAEAAJH@Z", "?iword@ios_base@std@@QEAAAEAJH@Z"), IosBase *b, int i) { return &findarr(b, i)->lo; }
MT(void **, ios_pword, M("?pword@ios_base@std@@QAEAAPAXH@Z", "?pword@ios_base@std@@QEAAAEAPEAXH@Z"), IosBase *b, int i) { return &findarr(b, i)->vp; }
MT(void, ios_register, M("?register_callback@ios_base@std@@QAEXP6AXW4event@12@AAV12@H@ZH@Z", "?register_callback@ios_base@std@@QEAAXP6AXW4event@12@AEAV12@H@ZH@Z"), IosBase *b, void (CRTAPI *fn)(int, void *, int), int idx) {
	FnArr *a = heap_alloc(sizeof *a, true);
	a->next = b->calls; a->index = idx; a->fn = fn;
	b->calls = a;
}
static void copy_base(IosBase *d, const IosBase *s) {
	tidy(d);
	locale_assign(d->ploc, s->ploc);
	d->fmtfl = s->fmtfl; d->prec = s->prec; d->wide = s->wide;
	for (const IosArr *a = s->arr; a; a = a->next) if (a->lo || a->vp) { IosArr *n = findarr(d, a->index); n->lo = a->lo; n->vp = a->vp; }
	for (const FnArr *f = s->calls; f; f = f->next) ios_register(d, f->fn, f->index);
	callfns(d, 2);
	d->except = s->except;
}
LANCEUR(METHOD, IosBase *, ios_copyfmt, M("?copyfmt@ios_base@std@@QAEAAV12@ABV12@@Z", "?copyfmt@ios_base@std@@QEAAAEAV12@AEBV12@@Z"), IosBase *d, const IosBase *s) {
	if (d != s) { copy_base(d, s); clear_state(d, d->state); }
	return d;
}
LANCEUR(METHOD, void, ios_clear, M("?clear@ios_base@std@@QAEXH_N@Z", "?clear@ios_base@std@@QEAAXH_N@Z"), IosBase *b, int s, int reraise) { clear_state(b, s); }
LANCEUR(METHOD, void, ios_clear1, M("?clear@ios_base@std@@QAEXH@Z", "?clear@ios_base@std@@QEAAXH@Z"), IosBase *b, int s) { clear_state(b, s); }
LANCEUR(METHOD, void, ios_setstate, M("?setstate@ios_base@std@@QAEXH_N@Z", "?setstate@ios_base@std@@QEAAXH_N@Z"), IosBase *b, int s, int reraise) { clear_state(b, b->state | s); }
LANCEUR(METHOD, void, ios_exceptions_set, M("?exceptions@ios_base@std@@QAEXH@Z", "?exceptions@ios_base@std@@QEAAXH@Z"), IosBase *b, int e) { b->except = e & S_MASK; clear_state(b, b->state); }
#define GET(ret, id, s32, s64, expr) MT(ret, id, M(s32, s64), const IosBase *b) { return expr; }
GET(int, ios_exceptions, "?exceptions@ios_base@std@@QBEHXZ", "?exceptions@ios_base@std@@QEBAHXZ", b->except)
GET(int, ios_rdstate, "?rdstate@ios_base@std@@QBEHXZ", "?rdstate@ios_base@std@@QEBAHXZ", b->state)
GET(bool, ios_good, "?good@ios_base@std@@QBE_NXZ", "?good@ios_base@std@@QEBA_NXZ", !b->state)
GET(bool, ios_eof, "?eof@ios_base@std@@QBE_NXZ", "?eof@ios_base@std@@QEBA_NXZ", (b->state & S_EOF) != 0)
GET(bool, ios_fail, "?fail@ios_base@std@@QBE_NXZ", "?fail@ios_base@std@@QEBA_NXZ", (b->state & (S_FAIL | S_BAD)) != 0)
GET(bool, ios_bad, "?bad@ios_base@std@@QBE_NXZ", "?bad@ios_base@std@@QEBA_NXZ", (b->state & S_BAD) != 0)
GET(bool, ios_not, "??7ios_base@std@@QBE_NXZ", "??7ios_base@std@@QEBA_NXZ", (b->state & (S_FAIL | S_BAD)) != 0)
GET(bool, ios_bool, "??Bios_base@std@@QBE_NXZ", "??Bios_base@std@@QEBA_NXZ", !(b->state & (S_FAIL | S_BAD)))
GET(int, ios_flags, "?flags@ios_base@std@@QBEHXZ", "?flags@ios_base@std@@QEBAHXZ", b->fmtfl)
GET(win_i64, ios_precision, "?precision@ios_base@std@@QBE_JXZ", "?precision@ios_base@std@@QEBA_JXZ", b->prec)
GET(win_i64, ios_width, "?width@ios_base@std@@QBE_JXZ", "?width@ios_base@std@@QEBA_JXZ", b->wide)
MT(int, ios_setflags, M("?flags@ios_base@std@@QAEHH@Z", "?flags@ios_base@std@@QEAAHH@Z"), IosBase *b, int f) { int o = b->fmtfl; b->fmtfl = f & F_MASK; return o; }
MT(int, ios_setf, M("?setf@ios_base@std@@QAEHH@Z", "?setf@ios_base@std@@QEAAHH@Z"), IosBase *b, int f) { int o = b->fmtfl; b->fmtfl |= f & F_MASK; return o; }
MT(int, ios_setf2, M("?setf@ios_base@std@@QAEHHH@Z", "?setf@ios_base@std@@QEAAHHH@Z"), IosBase *b, int f, int m) { int o = b->fmtfl; b->fmtfl = (o & ~m) | (f & m & F_MASK); return o; }
MT(void, ios_unsetf, M("?unsetf@ios_base@std@@QAEXH@Z", "?unsetf@ios_base@std@@QEAAXH@Z"), IosBase *b, int m) { b->fmtfl &= ~m; }
MT(win_i64, ios_setprec, M("?precision@ios_base@std@@QAE_J_J@Z", "?precision@ios_base@std@@QEAA_J_J@Z"), IosBase *b, win_i64 p) { win_i64 o = b->prec; b->prec = p; return o; }
MT(win_i64, ios_setwidth, M("?width@ios_base@std@@QAE_J_J@Z", "?width@ios_base@std@@QEAA_J_J@Z"), IosBase *b, win_i64 w) { win_i64 o = b->wide; b->wide = w; return o; }
MT(Locale *, ios_getloc, M("?getloc@ios_base@std@@QBE?AVlocale@2@XZ", "?getloc@ios_base@std@@QEBA?AVlocale@2@XZ"), const IosBase *b, Locale *r) { locale_copy(r, b->ploc); return r; }
static void base_imbue(IosBase *b, Locale *old, const Locale *l) {
	locale_copy(old, b->ploc);
	locale_assign(b->ploc, l);
	callfns(b, 1);
}
MT(Locale *, ios_base_imbue, M("?imbue@ios_base@std@@QAE?AVlocale@2@ABV32@@Z", "?imbue@ios_base@std@@QEAA?AVlocale@2@AEBV32@@Z"), IosBase *b, Locale *r, const Locale *l) { base_imbue(b, r, l); return r; }

// manipulateurs : std::setw et compagnie rendent {fonction, argument}
typedef struct { void (CRTAPI *fn)(IosBase *, win_i64); win_i64 arg; } Smanip64;
typedef struct { void (CRTAPI *fn)(IosBase *, int); int arg; } Smanip32;
static CRTAPI void man_width(IosBase *b, win_i64 v) { b->wide = v; }
static CRTAPI void man_prec(IosBase *b, win_i64 v) { b->prec = v; }
static CRTAPI void man_set(IosBase *b, int v) { b->fmtfl |= v & F_MASK; }
static CRTAPI void man_reset(IosBase *b, int v) { b->fmtfl &= ~v; }
static CRTAPI void man_base(IosBase *b, int v) { b->fmtfl = (b->fmtfl & ~F_BASE) | (v == 8 ? F_OCT : v == 10 ? F_DEC : v == 16 ? F_HEX : 0); }
FC(Smanip64 *, setw_, "?setw@std@@YA?AU?$_Smanip@_J@1@_J@Z", Smanip64 *r, win_i64 v) { r->fn = man_width; r->arg = v; return r; }
FC(Smanip64 *, setprecision_, "?setprecision@std@@YA?AU?$_Smanip@_J@1@_J@Z", Smanip64 *r, win_i64 v) { r->fn = man_prec; r->arg = v; return r; }
FC(Smanip32 *, setiosflags_, "?setiosflags@std@@YA?AU?$_Smanip@H@1@H@Z", Smanip32 *r, int v) { r->fn = man_set; r->arg = v; return r; }
FC(Smanip32 *, resetiosflags_, "?resetiosflags@std@@YA?AU?$_Smanip@H@1@H@Z", Smanip32 *r, int v) { r->fn = man_reset; r->arg = v; return r; }
FC(Smanip32 *, setbase_, "?setbase@std@@YA?AU?$_Smanip@H@1@H@Z", Smanip32 *r, int v) { r->fn = man_base; r->arg = v; return r; }

// --- ce qui ne depend pas du type de caractere ----------------------------------------------
#define SBV(sb, n, type) ((METHOD type)VSLOT(sb, n))
// Methodes virtuelles du streambuf (souvent celles du programme) : pendant une operation de flux, une exception qu'elles
// lancent est retenue ; l'operation s'arrete, pose badbit et ne relance que si exceptions() le demande (comme Windows).
typedef struct { int slot, way, mode; Sb *s; void *p; const Fpos *fp; win_i64 n, r; } Appel;
static void appeler(void *v) {
	Appel *a = v;
	Sb *s = a->s;
	switch (a->slot) {
	case 3: case 4: a->r = SBV(s, a->slot, int (*)(Sb *, int))(s, (int)a->n); break;
	case 5: a->r = SBV(s, 5, win_i64 (*)(Sb *))(s); break;
	case 8: case 9: a->r = SBV(s, a->slot, win_i64 (*)(Sb *, void *, win_i64))(s, a->p, a->n); break;
	case 10: SBV(s, 10, Fpos *(*)(Sb *, Fpos *, win_i64, int, int))(s, a->p, a->n, a->way, a->mode); break;
	case 11: {
#ifdef __i386__
		SBV(s, 11, Fpos *(*)(Sb *, Fpos *, Fpos, int))(s, a->p, *a->fp, a->mode);
#else
		Fpos copy = *a->fp;
		SBV(s, 11, Fpos *(*)(Sb *, Fpos *, Fpos *, int))(s, a->p, &copy, a->mode);
#endif
		break;
	}
	default: a->r = SBV(s, a->slot, int (*)(Sb *))(s); // underflow, uflow, sync
	}
}
static win_i64 virt(Appel a) {
	a.r = a.slot == 8 || a.slot == 9 ? 0 : -1;
	if (a.slot == 10 || a.slot == 11) { memset(a.p, 0, sizeof(Fpos)); ((Fpos *)a.p)->off = -1; }
	if (!op) appeler(&a);
	else if (!msvcp_prise) {
		int d = op;
		op = 0; // le rappel n'est pas dans l'operation : ses propres appels ne sont pas retenus
		cxx_essai(appeler, &a);
		op = d;
	}
	return a.r;
}
static void sb_lock(Sb *s) { op++; if (s) SBV(s, 1, void (*)(Sb *))(s); }
static void sb_unlock(Sb *s) { if (op) op--; if (s) SBV(s, 2, void (*)(Sb *))(s); }
static int sb_sync(Sb *s) { return virt((Appel){.slot = 13, .s = s}); }
static void sb_seekoff(Sb *s, Fpos *r, win_i64 off, int way, int mode) { virt((Appel){.slot = 10, .s = s, .p = r, .n = off, .way = way, .mode = mode}); }
static void sb_seekpos(Sb *s, Fpos *r, const Fpos *p, int mode) { virt((Appel){.slot = 11, .s = s, .p = r, .fp = p, .mode = mode}); }
#define SB_INIT(s) do { (s)->igfirst = &(s)->gfirst; (s)->ipfirst = &(s)->pfirst; (s)->ignext = &(s)->gnext; (s)->ipnext = &(s)->pnext; \
	(s)->igcount = &(s)->gcount; (s)->ipcount = &(s)->pcount; *(s)->ipfirst = *(s)->ipnext = *(s)->igfirst = *(s)->ignext = NULL; *(s)->igcount = *(s)->ipcount = 0; } while (0)
MT(void, sb_init6, M("?_Init@?$basic_streambuf@DU?$char_traits@D@std@@@std@@IAEXPAPAD0PAH001@Z", "?_Init@?$basic_streambuf@DU?$char_traits@D@std@@@std@@IEAAXPEAPEAD0PEAH001@Z"), Sb *s, void **gf, void **gn, int *gc, void **pf, void **pn, int *pc) {
	s->igfirst = gf; s->ignext = gn; s->igcount = gc; s->ipfirst = pf; s->ipnext = pn; s->ipcount = pc;
}
ALIAS_AS(M("?_Init@?$basic_streambuf@_WU?$char_traits@_W@std@@@std@@IAEXPAPA_W0PAH001@Z", "?_Init@?$basic_streambuf@_WU?$char_traits@_W@std@@@std@@IEAAXPEAPEA_W0PEAH001@Z"), sb_init6)

// ecriture d'un champ avec sa largeur ; prefix : le signe ou « 0x » qu'un alignement « internal » laisse devant
static int numpunct_str(IosBase *b, size_t id, int slot, char *out, int cap, int wide) { // -1 : pas de facette posee
	const Facet *np = locale_facet(b->ploc, id);
	if (!np) return -1;
	MsStr s;
	((METHOD MsStr *(*)(const Facet *, MsStr *))vcall(np, slot))(np, &s);
	int n = s.size < (size_t)cap - 1 ? (int)s.size : cap - 1;
	const void *d = wide ? (s.res > 7 ? (const void *)s.u.p : s.u.b) : msstr(&s);
	for (int i = 0; i < n; i++) out[i] = wide ? (char)((const wchar16 *)d)[i] : ((const char *)d)[i];
	out[n] = 0;
	if (s.res > (size_t)(wide ? 7 : 15)) heap_free(s.u.p);
	return n;
}
static int numpunct_char(IosBase *b, size_t id, int slot, int dflt) {
	const Facet *np = locale_facet(b->ploc, id);
	return np ? ((METHOD int (*)(const Facet *))vcall(np, slot))(np) & (id == id_numpunct_w ? 0xffff : 0xff) : dflt;
}
static __thread uint16_t sep_large; // separateur hors d'un octet (U+202F en francais) : marque par 1 jusqu'a padded_a
static int group(IosBase *b, int wide, char *s, int n, int cap, int prefix) { // separateurs de milliers d'une facette posee
	size_t id = wide ? id_numpunct_w : id_numpunct_c;
	char g[16];
	if (numpunct_str(b, id, 5, g, sizeof g, 0) <= 0) return n;
	int sep = numpunct_char(b, id, 4, ',');
	if (sep > 0xff) sep_large = sep, sep = 1;
	int end = prefix;
	while (end < n && isdigit((uint8_t)s[end])) end++;
	int pos = end, gi = 0;
	while (n < cap - 1) {
		int size = (signed char)g[gi];
		if (size <= 0 || size == 127 || pos - size <= prefix) break;
		pos -= size;
		memmove(s + pos + 1, s + pos, n - pos + 1);
		s[pos] = sep; n++;
		if (g[gi + 1]) gi++;
	}
	return n;
}
static bool groupes_ok(IosBase *b, size_t id, const int *len, int n) { // groupes lus, comme num_get : sinon failbit
	char g[16];
	if (n < 2 || numpunct_str(b, id, 5, g, sizeof g, 0) <= 0) return true;
	int gi = 0;
	for (int k = n - 1; k > 0; k--) {
		int size = (signed char)g[gi];
		if (size <= 0 || size == 127 || len[k] != size) return false;
		if (g[gi + 1]) gi++;
	}
	int size = (signed char)g[gi];
	return len[0] > 0 && (size <= 0 || size == 127 || len[0] <= size);
}
static int format_int(char *s, int cap, uint64_t v, bool neg, bool sign, int fl, int *prefix) {
	int base = (fl & F_BASE) == F_HEX ? 16 : (fl & F_BASE) == F_OCT ? 8 : 10;
	const char *digits = fl & F_UPPER ? "0123456789ABCDEF" : "0123456789abcdef";
	char t[32];
	int n = 0, o = 0;
	uint64_t x = v;
	do { t[n++] = digits[x % base]; x /= base; } while (x);
	if (base == 10) { if (neg) s[o++] = '-'; else if (sign && fl & F_SHOWPOS) s[o++] = '+'; }
	else if (fl & F_SHOWBASE && v) { s[o++] = '0'; if (base == 16) s[o++] = fl & F_UPPER ? 'X' : 'x'; }
	*prefix = o;
	while (n) s[o++] = t[--n];
	s[o] = 0;
	return o;
}
static int format_float(char *s, int cap, double v, int fl, win_i64 prec, int *prefix) {
	int f = fl & F_FLOAT, o = 0;
	char fmt[12];
	fmt[o++] = '%';
	if (fl & F_SHOWPOS) fmt[o++] = '+';
	if (fl & F_SHOWPOINT) fmt[o++] = '#';
	fmt[o++] = '.'; fmt[o++] = '*';
	char conv = f == F_FIXED ? 'f' : f == F_SCI ? 'e' : f == F_FLOAT ? 'a' : 'g';
	fmt[o++] = fl & F_UPPER ? conv - 32 : conv;
	fmt[o] = 0;
	int p = prec > 500 ? 500 : prec < 0 || (!prec && f != F_FIXED) ? 6 : (int)prec;
	if (f == F_FLOAT) { memmove(strchr(fmt, '.'), strchr(fmt, '*') + 1, 3); snprintf(s, cap, fmt, v); }
	else snprintf(s, cap, fmt, p, v);
	if (isnan(v)) { // comme la bibliotheque C de Microsoft
		uint64_t bits;
		memcpy(&bits, &v, 8);
		snprintf(s, cap, "%s", bits >> 63 ? (bits == 0xfff8000000000000ull ? "-nan(ind)" : "-nan") : "nan");
		if (fl & F_UPPER) for (char *c = s; *c; c++) *c = toupper((uint8_t)*c);
	}
	*prefix = s[0] == '-' || s[0] == '+';
	if (f == F_FLOAT) *prefix += 2;
	return strlen(s);
}

// --- tampons des flux standard (modes texte et binaire de crt.c) ----------------------------------------------------------------
typedef struct { Sb sb; FILE *f; } StdSb;
// valeurs par defaut des methodes virtuelles, communes
static METHOD void *sb_self(Sb *s, void *p, win_i64 n) { return s; }
static METHOD int sb_zero(Sb *s) { return 0; }
static METHOD win_i64 sb_zero64(Sb *s) { return 0; }
static METHOD void sb_nothing(Sb *s) {}
static METHOD void sb_noimbue(Sb *s, const void *l) {}
static METHOD Fpos *sb_noseek(Sb *s, Fpos *r, win_i64 off, int way, int mode) { memset(r, 0, sizeof *r); r->off = -1; return r; }
#ifdef __i386__
static METHOD Fpos *sb_noseekpos(Sb *s, Fpos *r, Fpos p, int mode) { return sb_noseek(s, r, 0, 0, 0); }
#else
static METHOD Fpos *sb_noseekpos(Sb *s, Fpos *r, Fpos *p, int mode) { return sb_noseek(s, r, 0, 0, 0); }
#endif
static METHOD int std_sync(StdSb *s) { return fflush(s->f) ? -1 : 0; }

#define CH char
#define W16 0
#define ID(x) c##x
#define T "DU?$char_traits@D@std@@"
#define TI "DU?$char_traits@D"
#define C "D"
#define INT "H"
#define EOF_ (-1)
#define TOINT(c) ((int)(uint8_t)(c))
#define NUMPUNCT id_numpunct_c
#define W_ ""
#include "msvcp_flux.h"
#undef CH
#undef W16
#undef ID
#undef T
#undef TI
#undef C
#undef INT
#undef EOF_
#undef TOINT
#undef NUMPUNCT
#undef W_
#define W_ "w"
#define CH wchar16
#define W16 1
#define ID(x) w##x
#define T "_WU?$char_traits@_W@std@@"
#define TI "_WU?$char_traits@_W"
#define C "_W"
#define INT "G"
#define EOF_ 0xffff
#define TOINT(c) ((int)(c))
#define NUMPUNCT id_numpunct_w
#include "msvcp_flux.h"

LANCEUR(CRTAPI, unsigned, random_device, "?_Random_device@std@@YAIXZ", void) { unsigned v = 0; if (getrandom(&v, sizeof v, 0) != sizeof v) msvcp_throw(X_RUNTIME, "invalid random_device value"); return v; }

// --- objets cin, cout, cerr, clog ---------------------------------------------------------
__attribute__((constructor)) static void std_streams(void) {
	static TypeInfo ti_ios = {0, 0, ".?AV?$basic_ios@DU?$char_traits@D@std@@@std@@"};
	static Locator loc_ios;
	static struct { uint32_t type, contained; int32_t mdisp, pdisp, vdisp; uint32_t attr; } bd;
	static struct { uint32_t sig, attr, n, list; } hier;
	static uint32_t list[1];
	bd.type = (uint32_t)(uintptr_t)&ti_ios; bd.pdisp = -1;
	list[0] = (uint32_t)(uintptr_t)&bd;
	hier.n = 1; hier.list = (uint32_t)(uintptr_t)list;
	loc_ios = (Locator){M(0, 1), 0, 0, (uint32_t)(uintptr_t)&ti_ios, (uint32_t)(uintptr_t)&hier, (uint32_t)(uintptr_t)&loc_ios};
	ios_vft[0] = &loc_ios; ios_vft[1] = (void *)ios_delete;
	cstd_init();
	wstd_init();
}

// --- fopen des filebuf ---------------------------------------------------------------------
static void *fiopen(const char *name, int mode, const wchar16 *wname) {
	int app = mode & 8, trunc = mode & 16, in = mode & 1, out = mode & 2 || app;
	const char *m = in && out ? app ? "a+" : trunc ? "w+" : "r+" : out ? app ? "a" : "w" : "r";
	if (!in && !out) return NULL;
	if (trunc && (app || !out)) return NULL;
	char mm[8];
	snprintf(mm, sizeof mm, "%s%s", m, mode & 32 ? "b" : "");
	void *(CRTAPI *open)(const char *, const char *) = builtin("fopen");
	int (CRTAPI *close)(void *) = builtin("fclose");
	int (CRTAPI *seek)(void *, long, int) = builtin("fseek");
	char *u = wname ? u8dup(wname) : NULL;
	if (u) name = u;
	void *f = NULL;
	if (mode & 0xc0) { // _Nocreate, _Noreplace
		void *probe = open(name, "r");
		if (probe) close(probe);
		if ((mode & 0x40 && !probe) || (mode & 0x80 && probe && out)) goto done;
	}
	f = open(name, mm);
	if (f && mode & 4 && seek(f, 0, SEEK_END)) { close(f); f = NULL; }
done:
	free(u);
	return f;
}
FC(void *, fiopen_a, M("?_Fiopen@std@@YAPAU_iobuf@@PBDHH@Z", "?_Fiopen@std@@YAPEAU_iobuf@@PEBDHH@Z"), const char *n, int mode, int prot) { return fiopen(n, mode, NULL); }
FC(void *, fiopen_w, M("?_Fiopen@std@@YAPAU_iobuf@@PB_WHH@Z", "?_Fiopen@std@@YAPEAU_iobuf@@PEB_WHH@Z"), const wchar16 *n, int mode, int prot) { return fiopen(NULL, mode, n); }
ALIAS_AS(M("?_Fiopen@std@@YAPAU_iobuf@@PBGHH@Z", "?_Fiopen@std@@YAPEAU_iobuf@@PEBGHH@Z"), fiopen_w)

// --- dates : std::put_time et std::get_time -----------------------------------------------
typedef struct { Facet f; void *names; } TimeFacet;
typedef struct { uint8_t failed; Sb *sb; } OutIt;
typedef struct { Sb *sb; uint8_t got, val; } InIt;
typedef struct { int sec, min, hour, mday, mon, year, wday, yday, isdst; } Tm;
static const char *const days[] = {"Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday"};
static const char *const months[] = {"January", "February", "March", "April", "May", "June", "July", "August", "September", "October", "November", "December"};
static void outc(OutIt *o, int c) { if (!o->failed && csb_sputc(o->sb, c) == -1) o->failed = 1; }
static void time_one(OutIt *o, const TimeFacet *f, const Tm *t, char spec, char mod) {
	char fmt[4] = {'%', spec, 0}, out[128];
	if (mod == '#') fmt[1] = '#', fmt[2] = spec;
	if (!langue_date(f && f->names ? f->names : &langue_c, out, sizeof out, fmt, (const LTm *)t)) *out = 0;
	for (char *p = out; *p; p++) outc(o, (uint8_t)*p);
}
MT(OutIt *, time_put_one, M("?do_put@?$time_put@DV?$ostreambuf_iterator@DU?$char_traits@D@std@@@std@@@std@@MBE?AV?$ostreambuf_iterator@DU?$char_traits@D@std@@@2@V32@AAVios_base@2@DPBUtm@@DD@Z", "?do_put@?$time_put@DV?$ostreambuf_iterator@DU?$char_traits@D@std@@@std@@@std@@MEBA?AV?$ostreambuf_iterator@DU?$char_traits@D@std@@@2@V32@AEAVios_base@2@DPEBUtm@@DD@Z"),
#ifdef __i386__
	const TimeFacet *f, OutIt *r, OutIt dest, IosBase *b, int fill, const Tm *t, int spec, int mod) {
	*r = dest;
#else
	const TimeFacet *f, OutIt *r, OutIt *dest, IosBase *b, int fill, const Tm *t, int spec, int mod) {
	*r = *dest;
#endif
	time_one(r, f, t, spec, mod);
	return r;
}
MT(OutIt *, time_put, M("?put@?$time_put@DV?$ostreambuf_iterator@DU?$char_traits@D@std@@@std@@@std@@QBE?AV?$ostreambuf_iterator@DU?$char_traits@D@std@@@2@V32@AAVios_base@2@DPBUtm@@PBD3@Z", "?put@?$time_put@DV?$ostreambuf_iterator@DU?$char_traits@D@std@@@std@@@std@@QEBA?AV?$ostreambuf_iterator@DU?$char_traits@D@std@@@2@V32@AEAVios_base@2@DPEBUtm@@PEBD3@Z"),
#ifdef __i386__
	const TimeFacet *f, OutIt *r, OutIt dest, IosBase *b, int fill, const Tm *t, const char *a, const char *e) {
	*r = dest;
#else
	const TimeFacet *f, OutIt *r, OutIt *dest, IosBase *b, int fill, const Tm *t, const char *a, const char *e) {
	*r = *dest;
#endif
	while (a < e) {
		if (*a != '%' || a + 1 >= e) { outc(r, (uint8_t)*a++); continue; }
		a++;
		char mod = 0;
		if ((*a == 'E' || *a == 'O' || *a == '#') && a + 1 < e) mod = *a++;
		time_one(r, f, t, *a++, mod);
	}
	return r;
}
static METHOD void *time_delete(TimeFacet *f, unsigned flags) { if (flags & 1) heap_free(f); return f; }
static void *const time_put_vft[] = {(void *)time_delete, (void *)0, (void *)0, (void *)time_put_one};
static void *const time_get_vft[] = {(void *)time_delete, (void *)0, (void *)0};
static void *time_vft_put[4], *time_vft_get[3];
static void time_new(Facet **f, void **vft, const void *const *model, int n) {
	for (int i = 0; i < n; i++) vft[i] = (void *)model[i];
	vft[1] = builtin(M("?_Incref@facet@locale@std@@UAEXXZ", "?_Incref@facet@locale@std@@UEAAXXZ"));
	vft[2] = builtin(M("?_Decref@facet@locale@std@@UAEPAV_Facet_base@3@XZ", "?_Decref@facet@locale@std@@UEAAPEAV_Facet_base@3@XZ"));
	TimeFacet *t = heap_alloc(sizeof *t, true);
	t->f.vft = vft;
	*f = &t->f;
}
void msvcp_time_facet(Facet **f, const Langue *l) { // la facette de time_put d'une langue (locale("nom"))
	time_new(f, time_vft_put, (const void *const *)time_put_vft, 4);
	((TimeFacet *)*f)->names = (void *)l;
}
FC(size_t, time_put_getcat, M("?_Getcat@?$time_put@DV?$ostreambuf_iterator@DU?$char_traits@D@std@@@std@@@std@@SAIPAPBVfacet@locale@2@PBV42@@Z", "?_Getcat@?$time_put@DV?$ostreambuf_iterator@DU?$char_traits@D@std@@@std@@@std@@SA_KPEAPEBVfacet@locale@2@PEBV42@@Z"), Facet **f, const Locale *l) {
	if (f && !*f) time_new(f, time_vft_put, (const void *const *)time_put_vft, 4);
	return 5; // _X_TIME
}
FC(size_t, time_get_getcat, M("?_Getcat@?$time_get@DV?$istreambuf_iterator@DU?$char_traits@D@std@@@std@@@std@@SAIPAPBVfacet@locale@2@PBV42@@Z", "?_Getcat@?$time_get@DV?$istreambuf_iterator@DU?$char_traits@D@std@@@std@@@std@@SA_KPEAPEBVfacet@locale@2@PEBV42@@Z"), Facet **f, const Locale *l) {
	if (f && !*f) time_new(f, time_vft_get, (const void *const *)time_get_vft, 3);
	return 5;
}
static int in_peek(InIt *it) { return it->sb ? csb_sgetc(it->sb) : -1; }
static void in_next(InIt *it) { if (it->sb) csb_sbumpc(it->sb); }
static bool in_num(InIt *it, int maxd, int lo, int hi, int *out) {
	int v = 0, n = 0, c = in_peek(it);
	while (c >= 0 && isspace(c)) in_next(it), c = in_peek(it);
	while (n < maxd && c >= '0' && c <= '9') { v = v * 10 + c - '0'; n++; in_next(it); c = in_peek(it); }
	if (!n || v < lo || v > hi) return false;
	*out = v;
	return true;
}
static bool in_name(InIt *it, const char *const *names, int n, int *out) { // nom complet ou abrege a 3 lettres
	int c = in_peek(it);
	while (c >= 0 && isspace(c)) in_next(it), c = in_peek(it);
	char w[16];
	int len = 0;
	while (c >= 0 && isalpha(c) && len < 15) { w[len++] = c; in_next(it); c = in_peek(it); }
	w[len] = 0;
	for (int i = 0; i < n; i++) if (!strcasecmp(w, names[i]) || (len == 3 && !strncasecmp(w, names[i], 3))) { *out = i; return true; }
	return false;
}
static bool in_time(InIt *it, Tm *t, char spec) {
	int v;
	switch (spec) {
	case 'Y': if (!in_num(it, 4, 0, 9999, &v)) return false; t->year = v - 1900; return true;
	case 'y': if (!in_num(it, 2, 0, 99, &v)) return false; t->year = v < 69 ? v + 100 : v; return true;
	case 'm': if (!in_num(it, 2, 1, 12, &v)) return false; t->mon = v - 1; return true;
	case 'd': case 'e': return in_num(it, 2, 1, 31, &t->mday);
	case 'H': return in_num(it, 2, 0, 23, &t->hour);
	case 'M': return in_num(it, 2, 0, 59, &t->min);
	case 'S': return in_num(it, 2, 0, 60, &t->sec);
	case 'j': if (!in_num(it, 3, 1, 366, &v)) return false; t->yday = v - 1; return true;
	case 'b': case 'B': case 'h': return in_name(it, months, 12, &t->mon);
	case 'a': case 'A': return in_name(it, days, 7, &t->wday);
	case 'D': case 'x': return in_time(it, t, 'm') && (in_next(it), in_time(it, t, 'd')) && (in_next(it), in_time(it, t, 'y'));
	case 'T': case 'X': return in_time(it, t, 'H') && (in_next(it), in_time(it, t, 'M')) && (in_next(it), in_time(it, t, 'S'));
	case 'R': return in_time(it, t, 'H') && (in_next(it), in_time(it, t, 'M'));
	}
	return false;
}
MT(InIt *, time_get, M("?get@?$time_get@DV?$istreambuf_iterator@DU?$char_traits@D@std@@@std@@@std@@QBE?AV?$istreambuf_iterator@DU?$char_traits@D@std@@@2@V32@0AAVios_base@2@AAHPAUtm@@PBD4@Z", "?get@?$time_get@DV?$istreambuf_iterator@DU?$char_traits@D@std@@@std@@@std@@QEBA?AV?$istreambuf_iterator@DU?$char_traits@D@std@@@2@V32@0AEAVios_base@2@AEAHPEAUtm@@PEBD4@Z"),
#ifdef __i386__
	const TimeFacet *f, InIt *r, InIt first, InIt last, IosBase *b, int *state, Tm *t, const char *a, const char *e) {
	*r = first;
#else
	const TimeFacet *f, InIt *r, InIt *first, InIt *last, IosBase *b, int *state, Tm *t, const char *a, const char *e) {
	*r = *first;
#endif
	*state = 0;
	while (a < e && !*state) {
		int c = in_peek(r);
		if (*a == '%' && a + 1 < e) {
			a++;
			if ((*a == 'E' || *a == 'O') && a + 1 < e) a++;
			if (!in_time(r, t, *a++)) *state |= S_FAIL;
		} else if (isspace((uint8_t)*a)) {
			while (c >= 0 && isspace(c)) in_next(r), c = in_peek(r);
			a++;
		} else if (c >= 0 && tolower(c) == tolower((uint8_t)*a)) { in_next(r); a++; }
		else *state |= S_FAIL;
	}
	if (in_peek(r) < 0) *state |= S_EOF;
	return r;
}
