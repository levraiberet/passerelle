// msvcp140 : les exceptions lancees par la bibliotheque (_X*, _Throw*), exception_ptr, messages d'erreur.
// Objets, tables de classes (RTTI) et descriptions de lancement sont au format de Microsoft, pour etre attrapes par type.
#include "msvcp.h"

typedef struct { const void *vft; void *spare; char name[48]; } TypeInfo;
static TypeInfo ti[X_NB] = {
	{0, 0, ".?AVexception@std@@"}, {0, 0, ".?AVlogic_error@std@@"}, {0, 0, ".?AVlength_error@std@@"}, {0, 0, ".?AVout_of_range@std@@"},
	{0, 0, ".?AVinvalid_argument@std@@"}, {0, 0, ".?AVruntime_error@std@@"}, {0, 0, ".?AVoverflow_error@std@@"}, {0, 0, ".?AVbad_alloc@std@@"},
	{0, 0, ".?AVbad_function_call@std@@"}, {0, 0, ".?AV_System_error@std@@"}, {0, 0, ".?AVsystem_error@std@@"}, {0, 0, ".?AVfailure@ios_base@std@@"},
	{0, 0, ".?AVregex_error@std@@"}, {0, 0, ".?AVbad_cast@std@@"}};
static const int parent[X_NB] = {-1, X_EXCEPTION, X_LOGIC, X_LOGIC, X_LOGIC, X_EXCEPTION, X_RUNTIME, X_EXCEPTION, X_EXCEPTION, X_RUNTIME, X_SYSTEM0, X_SYSTEM, X_RUNTIME, X_EXCEPTION};

typedef struct { const void *vft; const char *what; bool owned; } Exc;     // std::exception
typedef struct { Exc e; int code; const Category *cat; } SysExc;           // std::system_error
typedef struct { Exc e; int code; } RegexExc;
static uint32_t size_of(int c) { return c == X_SYSTEM0 || c == X_SYSTEM || c == X_FAILURE ? sizeof(SysExc) : c == X_REGEX ? sizeof(RegexExc) : sizeof(Exc); }

typedef struct { uint32_t attr, destroy, forward, types; } Throw;
typedef struct { uint32_t prop, type; int32_t mdisp, pdisp, vdisp; uint32_t size, copy; } Catchable;
typedef struct { uint32_t sig, offset, cd, type, hier, self; } Locator;
typedef struct { uint32_t sig, attr, n, list; } Hier;
typedef struct { uint32_t type, contained; int32_t mdisp, pdisp, vdisp; uint32_t attr; } Base;
static struct Gen {
	Throw thr;
	struct { uint32_t n, t[6]; } cta;
	Catchable k[6];
	Locator loc;
	Hier hier;
	uint32_t list[6];
	Base base[6];
	const void *vt[3]; // vt[0] : le localisateur, puis destructeur et what()
} gen[X_NB];

#define AD(p) ((uint32_t)(uintptr_t)(p)) // image de base 0 : nos donnees sont sous 4 Gio
static METHOD void *x_dtor(Exc *e, unsigned flags) {
	if (e->owned) heap_free((void *)e->what);
	e->what = NULL; e->owned = false;
	if (flags & 1) heap_free(e);
	return e;
}
static METHOD const char *x_what(const Exc *e) { return e->what ? e->what : "Unknown exception"; }
static void exc_fill(Exc *d, const Exc *s) {
	d->what = s->what ? strcpy(heap_alloc(strlen(s->what) + 1, false), s->what) : NULL;
	d->owned = s->what != NULL;
}
static METHOD void x_dtor_obj(Exc *e) { x_dtor(e, 0); }
// constructeurs de copie, un par taille : la table de la classe attendue est posee
#define COPY(c) static METHOD void *x_copy_##c(Exc *d, const Exc *s) { \
	d->vft = gen[c].vt + 1; exc_fill(d, s); \
	if (size_of(c) > sizeof(Exc)) memcpy((char *)d + sizeof(Exc), (const char *)s + sizeof(Exc), size_of(c) - sizeof(Exc)); \
	return d; }
COPY(X_EXCEPTION) COPY(X_LOGIC) COPY(X_LENGTH) COPY(X_RANGE) COPY(X_ARGUMENT) COPY(X_RUNTIME) COPY(X_OVERFLOW) COPY(X_ALLOC)
COPY(X_FUNCTION) COPY(X_SYSTEM0) COPY(X_SYSTEM) COPY(X_FAILURE) COPY(X_REGEX) COPY(X_CAST)
static void *const copies[X_NB] = {(void *)x_copy_X_EXCEPTION, (void *)x_copy_X_LOGIC, (void *)x_copy_X_LENGTH, (void *)x_copy_X_RANGE, (void *)x_copy_X_ARGUMENT,
	(void *)x_copy_X_RUNTIME, (void *)x_copy_X_OVERFLOW, (void *)x_copy_X_ALLOC, (void *)x_copy_X_FUNCTION, (void *)x_copy_X_SYSTEM0, (void *)x_copy_X_SYSTEM,
	(void *)x_copy_X_FAILURE, (void *)x_copy_X_REGEX, (void *)x_copy_X_CAST};

__attribute__((constructor)) static void exc_init(void) {
	for (int c = 0; c < X_NB; c++) {
		struct Gen *g = &gen[c];
		int n = 0;
		for (int i = c; i >= 0; i = parent[i], n++) {
			g->k[n] = (Catchable){0, AD(&ti[i]), 0, -1, 0, size_of(i), AD(copies[i])};
			g->cta.t[n] = AD(&g->k[n]);
			g->base[n] = (Base){AD(&ti[i]), 0, 0, -1, 0, 0x40};
			g->list[n] = AD(&g->base[n]);
		}
		for (int i = 0; i < n; i++) g->base[i].contained = n - 1 - i;
		g->cta.n = n;
		g->hier = (Hier){0, 0, n, AD(g->list)};
		g->loc = (Locator){M(0, 1), 0, 0, AD(&ti[c]), AD(&g->hier), AD(&g->loc)};
		g->vt[0] = &g->loc; g->vt[1] = (void *)x_dtor; g->vt[2] = (void *)x_what;
		g->thr = (Throw){0, AD(x_dtor_obj), 0, AD(&g->cta)};
	}
}

// --- lancer ----------------------------------------------------------------------------
// Objets alloues par nous et lances : liberes quand le Â« catch Â» les detruit.
static __thread void *owned[32];
static __thread int nowned;
static void *own(void *p) { owned[nowned++ % 32] = p; return p; }
void msvcp_libere(void *obj) {
	for (int i = 0; i < 32; i++) if (owned[i] == obj && obj) { owned[i] = NULL; heap_free(obj); return; }
}
#ifndef __i386__
__thread void *msvcp_lance_obj __attribute__((used));
__thread const void *msvcp_lance_info __attribute__((used));
__asm__(".text\n.p2align 4\n.globl msvcp_relance\nmsvcp_relance:\n movq %fs:msvcp_lance_obj@tpoff,%rcx\n movq $0,%fs:msvcp_lance_obj@tpoff\n movq %fs:msvcp_lance_info@tpoff,%rdx\n jmp cxx_throw\n");
#endif
static void lance(void *obj, const void *info) {
#ifdef __i386__
	((void (WINAPI *)(void *, const void *))builtin("_CxxThrowException"))(obj, info);
#else
	msvcp_lance_obj = obj; msvcp_lance_info = info;
#endif
}
static void *exc_new(int c, const char *what) {
	Exc *e = heap_alloc(size_of(c), true);
	Exc model = {0, what, false};
	e->vft = gen[c].vt + 1;
	exc_fill(e, &model);
	return own(e);
}
void msvcp_throw(int c, const char *what) { lance(exc_new(c, what), &gen[c].thr); }
static const char *cat_message(const Category *c, int code);
void msvcp_throw_code(int c, const char *what, int code, const Category *cat) {
	char m[400];
	snprintf(m, sizeof m, "%s%s%s", what, *what ? ": " : "", cat_message(cat, code));
	SysExc *e = exc_new(c, m);
	e->code = code; e->cat = cat;
	lance(e, &gen[c].thr);
}

LANCEUR(CRTAPI, void, x_bad_alloc, "?_Xbad_alloc@std@@YAXXZ", void) { msvcp_throw(X_ALLOC, "bad allocation"); }
LANCEUR(CRTAPI, void, x_argument, M("?_Xinvalid_argument@std@@YAXPBD@Z", "?_Xinvalid_argument@std@@YAXPEBD@Z"), const char *s) { msvcp_throw(X_ARGUMENT, s); }
LANCEUR(CRTAPI, void, x_length, M("?_Xlength_error@std@@YAXPBD@Z", "?_Xlength_error@std@@YAXPEBD@Z"), const char *s) { msvcp_throw(X_LENGTH, s); }
LANCEUR(CRTAPI, void, x_range, M("?_Xout_of_range@std@@YAXPBD@Z", "?_Xout_of_range@std@@YAXPEBD@Z"), const char *s) { msvcp_throw(X_RANGE, s); }
LANCEUR(CRTAPI, void, x_overflow, M("?_Xoverflow_error@std@@YAXPBD@Z", "?_Xoverflow_error@std@@YAXPEBD@Z"), const char *s) { msvcp_throw(X_OVERFLOW, s); }
LANCEUR(CRTAPI, void, x_runtime, M("?_Xruntime_error@std@@YAXPBD@Z", "?_Xruntime_error@std@@YAXPEBD@Z"), const char *s) { msvcp_throw(X_RUNTIME, s); }
LANCEUR(CRTAPI, void, x_function, "?_Xbad_function_call@std@@YAXXZ", void) { msvcp_throw(X_FUNCTION, "bad function call"); }
LANCEUR(CRTAPI, void, x_regex, "?_Xregex_error@std@@YAXW4error_type@regex_constants@1@@Z", int code) {
	static const char *const m[] = { // « what() » mot pour mot comme Windows
		"collate): The expression contains an invalid collating element name.", "ctype): The expression contains an invalid character class name.",
		"escape): The expression contains an invalid escaped character, or a trailing escape.", "backref): The expression contains an invalid back reference.",
		"brack): The expression contained mismatched [ and ].", "paren): The expression contains mismatched ( and ).", "brace): The expression contains mismatched { and }.",
		"badbrace): The expression contains an invalid range in a {} expression.", "range): The expression contains an invalid character range, such as [b-a] in most encodings.",
		"space): There was insufficient memory to convert the expression into a finite state machine.", "badrepeat): One of *?+{ was not preceded by a valid regular expression.",
		"complexity): The complexity of an attempted match against a regular expression exceeded a pre-set level.",
		"stack): There was insufficient memory to determine whether the regular expression could match the specified character sequence.",
		"parse): The expression could not be parsed.", "syntax): The expression is not valid."};
	char s[160];
	snprintf(s, sizeof s, "regex_error(error_%s", (unsigned)code < 15 ? m[code] : "?)");
	RegexExc *e = exc_new(X_REGEX, s);
	e->code = code;
	lance(e, &gen[X_REGEX].thr);
}
LANCEUR(CRTAPI, void, x_cpp_error, "?_Throw_Cpp_error@std@@YAXH@Z", int c) { // codes de <xthreads.h>
	static const int err[] = {16, 22, 3, 12, 1, 36, 11};
	msvcp_throw_code(X_SYSTEM, "", (unsigned)c < 7 ? err[c] : 22, &cat_generic);
}

// --- exceptions en cours -------------------------------------------------------------------
extern __thread int cxx_vol; // cxx64.h, seh32.c
FC(int, uncaught_n, "?uncaught_exceptions@std@@YAHXZ", void) { return cxx_vol; }
FC(bool, uncaught_1, "?uncaught_exception@std@@YA_NXZ", void) { return cxx_vol > 0; }

// --- messages d'erreur ------------------------------------------------------------------
static const struct { int e; const char *s; } errs[] = { // errno de Windows et messages de generic_category
	{0, "success"}, {1, "operation not permitted"}, {2, "no such file or directory"}, {3, "no such process"}, {4, "interrupted"}, {5, "io error"},
	{6, "no such device or address"}, {7, "argument list too long"}, {8, "executable format error"}, {9, "bad file descriptor"}, {10, "no child process"},
	{11, "resource unavailable try again"}, {12, "not enough memory"}, {13, "permission denied"}, {14, "bad address"}, {16, "device or resource busy"},
	{17, "file exists"}, {18, "cross device link"}, {19, "no such device"}, {20, "not a directory"}, {21, "is a directory"}, {22, "invalid argument"},
	{23, "too many files open in system"}, {24, "too many files open"}, {25, "inappropriate io control operation"}, {27, "file too large"},
	{28, "no space on device"}, {29, "invalid seek"}, {30, "read only file system"}, {31, "too many links"}, {32, "broken pipe"},
	{33, "argument out of domain"}, {34, "result out of range"}, {36, "resource deadlock would occur"}, {38, "filename too long"},
	{39, "no lock available"}, {40, "function not supported"}, {41, "directory not empty"}, {42, "illegal byte sequence"},
	{100, "address in use"}, {101, "address not available"}, {102, "address family not supported"}, {106, "connection aborted"},
	{107, "connection refused"}, {108, "connection reset"}, {110, "host unreachable"}, {113, "network down"}, {115, "network unreachable"},
	{126, "not supported"}, {130, "operation not supported"}, {132, "value too large"}, {138, "timed out"}};
static const char *errmsg(int e) {
	for (size_t i = 0; i < sizeof errs / sizeof *errs; i++) if (errs[i].e == e) return errs[i].s;
	return "unknown error";
}
static const char *cat_message(const Category *c, int code) { return c == &cat_iostream ? code == 1 ? "iostream stream error" : errmsg(code) : errmsg(code); }
FC(const char *, syserror_map, M("?_Syserror_map@std@@YAPBDH@Z", "?_Syserror_map@std@@YAPEBDH@Z"), int e) { return errmsg(e); }
FC(int, winerror_map, "?_Winerror_map@std@@YAHH@Z", int w) { // code Windows -> errno, 0 si aucun
	static const short m[][2] = {{1, 40}, {2, 2}, {3, 2}, {4, 24}, {5, 13}, {6, 22}, {8, 12}, {14, 12}, {15, 19}, {16, 13}, {17, 18}, {19, 13}, {20, 19},
		{21, 11}, {25, 5}, {29, 5}, {30, 5}, {32, 13}, {33, 39}, {39, 28}, {50, 40}, {53, 2}, {55, 19}, {80, 17}, {82, 13}, {87, 22}, {110, 5}, {111, 38},
		{112, 28}, {123, 2}, {126, 2}, {131, 22}, {142, 16}, {145, 41}, {170, 16}, {183, 17}, {206, 38}, {212, 39}, {267, 20}, {995, 105}, {998, 13}, {1006, 5}, {1117, 5}, {1223, 4}};
	for (size_t i = 0; i < sizeof m / sizeof *m; i++) if (m[i][0] == w) return m[i][1];
	return 0;
}
// nos categories (generique = adresse 3, flux = 5 : les memes que celles des en-tetes, qui les comparent par cette adresse)
typedef struct { int value; const Category *cat; } ErrCode;
static METHOD void *c_dtor(Category *c, unsigned flags) { return c; }
static METHOD const char *c_name(const Category *c) { return c == &cat_iostream ? "iostream" : "generic"; }
static METHOD MsStr *c_message(const Category *c, MsStr *r, int code) { msstr_make(r, cat_message(c, code)); return r; }
static METHOD ErrCode *c_condition(const Category *c, ErrCode *r, int code) { r->value = code; r->cat = c; return r; }
static METHOD bool c_equivalent_code(const Category *c, const ErrCode *code, int value) { return code->cat->addr == c->addr && code->value == value; }
static METHOD bool c_equivalent(const Category *c, int code, const ErrCode *cond) { return cond->cat->addr == c->addr && cond->value == code; }
static void *const cat_vft[] = {(void *)c_dtor, (void *)c_name, (void *)c_message, (void *)c_condition, (void *)c_equivalent_code, (void *)c_equivalent};
Category cat_generic = {cat_vft, 3}, cat_iostream = {cat_vft, 5};

// --- exception_ptr ------------------------------------------------------------------------
// Un pointeur partage vers une copie de l'exception ; la disposition interne est la notre (le programme ne la lit pas).
typedef struct { _Atomic int refs; uint32_t code, n; uintptr_t p[4]; } Saved;
typedef struct { Saved *s; void *reserve; } Eptr;
#define CXX_CODE 0xe06d7363u
static const uint32_t *types_of(const uintptr_t *p, uint32_t n) { // premiere entree de la liste des types attrapables
	const Throw *t = (const Throw *)p[2];
	uintptr_t base = n > 3 ? p[3] : 0;
	return (const uint32_t *)(base + ((const uint32_t *)(base + t->types))[1]);
}
static void *copy_object(const uintptr_t *p, uint32_t n, const void *obj) {
	uintptr_t base = n > 3 ? p[3] : 0;
	const Catchable *k = (const Catchable *)types_of(p, n);
	void *d = heap_alloc(k->size ? k->size : 1, true);
	if (k->prop & 1 || !k->copy) memcpy(d, obj, k->size);
	else if (k->prop & 4) ((METHOD void (*)(void *, const void *, int))(base + k->copy))(d, obj, 1);
	else ((METHOD void (*)(void *, const void *))(base + k->copy))(d, obj);
	return d;
}
static void eptr_drop(Saved *s) {
	if (!s || atomic_fetch_sub(&s->refs, 1) != 1) return;
	if (s->code == CXX_CODE && s->p[1]) {
		const Throw *t = (const Throw *)s->p[2];
		if (t && t->destroy) ((METHOD void (*)(void *))((s->n > 3 ? s->p[3] : 0) + t->destroy))((void *)s->p[1]);
		heap_free((void *)s->p[1]);
	}
	heap_free(s);
}
static Saved *eptr_save(uint32_t code, uint32_t n, const uintptr_t *p) {
	Saved *s = heap_alloc(sizeof *s, true);
	s->refs = 1; s->code = code; s->n = n;
	memcpy(s->p, p, n * sizeof *p);
	if (code == CXX_CODE && p[1] && p[2]) s->p[1] = (uintptr_t)copy_object(p, n, (const void *)p[1]);
	return s;
}
FC(void, ep_create, M("?__ExceptionPtrCreate@@YAXPAX@Z", "?__ExceptionPtrCreate@@YAXPEAX@Z"), Eptr *e) { e->s = NULL; e->reserve = NULL; }
FC(void, ep_destroy, M("?__ExceptionPtrDestroy@@YAXPAX@Z", "?__ExceptionPtrDestroy@@YAXPEAX@Z"), Eptr *e) { eptr_drop(e->s); e->s = NULL; }
FC(void, ep_copy, M("?__ExceptionPtrCopy@@YAXPAXPBX@Z", "?__ExceptionPtrCopy@@YAXPEAXPEBX@Z"), Eptr *d, const Eptr *s) {
	if (s->s) atomic_fetch_add(&s->s->refs, 1);
	d->s = s->s; d->reserve = NULL;
}
FC(void, ep_assign, M("?__ExceptionPtrAssign@@YAXPAXPBX@Z", "?__ExceptionPtrAssign@@YAXPEAXPEBX@Z"), Eptr *d, const Eptr *s) {
	Saved *old = d->s;
	if (s->s) atomic_fetch_add(&s->s->refs, 1);
	d->s = s->s;
	eptr_drop(old);
}
FC(bool, ep_bool, M("?__ExceptionPtrToBool@@YA_NPBX@Z", "?__ExceptionPtrToBool@@YA_NPEBX@Z"), const Eptr *e) { return e->s != NULL; }
FC(bool, ep_compare, M("?__ExceptionPtrCompare@@YA_NPBX0@Z", "?__ExceptionPtrCompare@@YA_NPEBX0@Z"), const Eptr *a, const Eptr *b) { return a->s == b->s; }
FC(void, ep_swap, M("?__ExceptionPtrSwap@@YAXPAX0@Z", "?__ExceptionPtrSwap@@YAXPEAX0@Z"), Eptr *a, Eptr *b) { Eptr t = *a; *a = *b; *b = t; }
FC(void, ep_current, M("?__ExceptionPtrCurrentException@@YAXPAX@Z", "?__ExceptionPtrCurrentException@@YAXPEAX@Z"), Eptr *e) {
	uint32_t code, n;
	uintptr_t p[4] = {0};
	Saved *s = cxx_courante(&code, &n, p) ? eptr_save(code, n, p) : NULL;
	eptr_drop(e->s);
	e->s = s;
}
FC(void, ep_make, M("?__ExceptionPtrCopyException@@YAXPAXPBX1@Z", "?__ExceptionPtrCopyException@@YAXPEAXPEBX1@Z"), Eptr *e, const void *obj, const void *info) {
	Module *m = module_at(info);
	uintptr_t p[4] = {0x19930520, (uintptr_t)obj, (uintptr_t)info, m && sizeof(void *) == 8 ? (uintptr_t)m->base : 0};
	Saved *s = eptr_save(CXX_CODE, M(3, 4), p);
	eptr_drop(e->s);
	e->s = s;
}
LANCEUR(CRTAPI, void, ep_rethrow, M("?__ExceptionPtrRethrow@@YAXPBX@Z", "?__ExceptionPtrRethrow@@YAXPEBX@Z"), const Eptr *e) {
	const Saved *s = e->s;
	if (!s) { msvcp_throw(X_EXCEPTION, "bad exception"); return; }
	if (s->code != CXX_CODE || !s->p[2]) { // exception materielle ou logicielle : relancee telle quelle
		((void (WINAPI *)(uint32_t, uint32_t, uint32_t, const uintptr_t *))builtin("RaiseException"))(s->code, 0, s->n, s->p);
		return;
	}
	lance(own(copy_object(s->p, s->n, (const void *)s->p[1])), (const void *)s->p[2]);
}

// --- exception d'un rappel retenue le temps de refermer l'operation (badbit des flux) --------------
__thread void *msvcp_prise;
void msvcp_retenir(uint32_t code, uint32_t n, const uintptr_t *p) { // l'objet est encore sur la pile du lanceur : copie
	eptr_drop(msvcp_prise);
	msvcp_prise = eptr_save(code, n, p);
	const Throw *t = (const Throw *)p[2];
	if (p[1] && t && t->destroy) ((METHOD void (*)(void *))((n > 3 ? p[3] : 0) + t->destroy))((void *)p[1]);
	msvcp_libere((void *)p[1]);
}
void msvcp_fin_prise(bool relancer) {
	Saved *s = msvcp_prise;
	msvcp_prise = NULL;
	if (relancer && s && s->p[2]) {
		void *obj = own(copy_object(s->p, s->n, (const void *)s->p[1]));
		const void *info = (const void *)s->p[2];
		eptr_drop(s);
		lance(obj, info);
	} else eptr_drop(s);
}
