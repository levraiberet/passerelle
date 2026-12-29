// msvcp140 : la bibliotheque C++ de Visual C++. Declarations communes aux fichiers msvcp*.c.
// Les noms exportes sont les noms decores ; la disposition des objets vient des en-tetes publics des Build Tools.
#pragma once
#include "langue.h"
#include <ctype.h>
#include <math.h>
#include "noyau.h"
#include "passe.h"
typedef uint64_t __attribute__((aligned(8))) win_u64;

#ifdef __i386__
#define METHOD __attribute__((thiscall, force_align_arg_pointer))
#define M(s32, s64) s32
#else
#define METHOD WINAPI
#define M(s32, s64) s64
#endif
#define FN(conv, ret, id, name, ...) static conv ret id(__VA_ARGS__); EXPORT(name, id) static conv ret id(__VA_ARGS__)
#define MT(ret, id, name, ...) FN(METHOD, ret, id, name, __VA_ARGS__)  // methode (this en premier)
#define FC(ret, id, name, ...) FN(CRTAPI, ret, id, name, __VA_ARGS__)  // fonction statique ou libre
#define DATA(name, obj) EXPORT(name, obj)

// Une fonction qui peut lancer une exception (4 arguments au plus). En 64 bits le deroulement ne traverse pas nos cadres :
// la fonction note l'exception et rend la main, un talon la lance alors comme depuis l'appelant.
#ifdef __i386__
#define LANCEUR(conv, ret, id, name, ...) FN(conv, ret, id, name, __VA_ARGS__)
#else
#define LANCEUR(conv, ret, id, name, ...) LANCEUR_(conv, ret, id, name, __VA_ARGS__) // id peut etre une macro
#define LANCEUR_(conv, ret, id, name, ...) \
	static __attribute__((used)) conv ret id(__VA_ARGS__) __asm__("mp_" #id); \
	__asm__(".text\n.p2align 4\nmw_" #id ":\n .cfi_startproc\n subq $40,%rsp\n .cfi_adjust_cfa_offset 40\n call mp_" #id "\n addq $40,%rsp\n .cfi_adjust_cfa_offset -40\n cmpq $0,%fs:msvcp_lance_obj@tpoff\n jne msvcp_relance\n ret\n .cfi_endproc\n"); \
	extern void mw_##id(void) __asm__("mw_" #id); EXPORT(name, mw_##id) \
	static __attribute__((used)) conv ret id(__VA_ARGS__)
#endif

// --- exceptions (msvcp_err.c) ----------------------------------------------------------
enum { X_EXCEPTION, X_LOGIC, X_LENGTH, X_RANGE, X_ARGUMENT, X_RUNTIME, X_OVERFLOW, X_ALLOC, X_FUNCTION, X_SYSTEM0, X_SYSTEM, X_FAILURE, X_REGEX, X_CAST, X_NB };
typedef struct { void *const *vft; uintptr_t addr; } Category; // std::error_category
extern Category cat_generic, cat_iostream;
void msvcp_throw(int classe, const char *what);                    // puis rendre la main aussitot
void msvcp_throw_code(int classe, const char *what, int code, const Category *cat);
void msvcp_libere(void *obj); // l'objet lance n'a plus d'usage (cxx64.h, seh32.c)
bool cxx_courante(uint32_t *code, uint32_t *n, uintptr_t params[4]); // l'exception du « catch » en cours

// appel d'un rappel du programme qui peut lancer (seh.c, seh32.c) : l'exception est retenue puis relancee ou oubliee
int cxx_essai(void (*fn)(void *), void *arg);
extern __thread void *msvcp_prise;
void msvcp_fin_prise(bool relancer); // en 64 bits, rendre la main aussitot apres

// std::string de Visual C++ (version release) : 16 caracteres sur place, sinon pointeur
typedef struct { union { char b[16]; char *p; } u; size_t size, res; } MsStr;
static inline const char *msstr(const MsStr *s) { return s->res > 15 ? s->u.p : s->u.b; }
static inline void msstr_free(MsStr *s) { if (s->res > 15) heap_free(s->u.p); }
static inline void msstr_make(MsStr *s, const char *t) {
	size_t n = strlen(t);
	s->size = n; s->res = n > 15 ? n : 15;
	char *d = n > 15 ? (s->u.p = heap_alloc(n + 1, false)) : s->u.b;
	memcpy(d, t, n + 1);
}

// --- locale (msvcp_loc.c) --------------------------------------------------------------
typedef struct Facet { void *const *vft; uint32_t refs; } Facet;
typedef struct { char *ptr; char nul; } Yarn;
typedef struct { Facet f; Facet **vec; size_t count; int catmask; uint8_t xparent; Yarn name; } Locimp;
typedef struct { uint8_t vide[sizeof(void *)]; Locimp *imp; } Locale;
void locale_new(Locale *l);                        // copie de la locale globale
void locale_copy(Locale *d, const Locale *s);
void locale_drop(Locale *l);
void locale_assign(Locale *d, const Locale *s);
const Facet *locale_facet(const Locale *l, size_t id); // facette posee par le programme, ou NULL
extern size_t id_numpunct_c, id_numpunct_w, id_ctype_c;
void *vcall(const Facet *f, int slot);
#define VSLOT(obj, n) (((void *const *)*(void *const *const *)(obj))[n])
const Langue *locale_langue(const Locale *l); // msvcp_loc.c
void msvcp_time_facet(Facet **f, const Langue *l); // msvcp_io.c
