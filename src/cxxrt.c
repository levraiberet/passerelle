// Petites fonctions de vcruntime : operateurs new et delete, std::exception, type_info, dynamic_cast.
#include "noyau.h"
#ifdef __i386__
#define METHOD __attribute__((thiscall, force_align_arg_pointer))
#define PTR(base, v) ((void *)(uintptr_t)(v))
#define M(sym32, sym64) sym32
#else
#define METHOD WINAPI
#define PTR(base, v) ((void *)((base) + (uint32_t)(v)))
#define M(sym32, sym64) sym64
#endif
#define X(ret, id, sym32, sym64, ...) static CRTAPI ret id(__VA_ARGS__); EXPORT(M(sym32, sym64), id) static CRTAPI ret id(__VA_ARGS__)

typedef struct { const char *what; bool owned; } ExcData; // __std_exception_data
static CRTAPI void std_copy(const ExcData *a, ExcData *b) {
	b->what = a->what; b->owned = false;
	if (a->owned && a->what) { size_t n = strlen(a->what) + 1; char *p = heap_alloc(n, false); if (p) { memcpy(p, a->what, n); b->what = p; b->owned = true; } else b->what = NULL; }
}
static CRTAPI void std_destroy(ExcData *a) { if (a->owned) heap_free((void *)a->what); a->what = NULL; a->owned = false; }
EXPORT("__std_exception_copy", std_copy)
EXPORT("__std_exception_destroy", std_destroy)

typedef struct { void *vft; char *undecorated; char name[]; } TypeInfo;
static CRTAPI int ti_compare(const TypeInfo *a, const TypeInfo *b) { return a == b ? 0 : strcmp((const char *)a + sizeof(void *) + 1, (const char *)b + sizeof(void *) + 1); }
static CRTAPI size_t ti_hash(const TypeInfo *a) { // recoit la partie « donnees » : apres le pointeur de table
	uint64_t h = 14695981039346656037ull;
	for (const uint8_t *p = (const uint8_t *)a + sizeof(void *) + 1; *p; p++) { h ^= *p; h *= 1099511628211ull; }
	return (size_t)(h ^ h >> 32);
}
static CRTAPI void ti_list(void *l) { (void)l; }
EXPORT("__std_type_info_compare", ti_compare)
EXPORT("__std_type_info_hash", ti_hash)
EXPORT("__std_type_info_destroy_list", ti_list)
// « .?AVnom@espace@@ » -> « class espace::nom » ; les modeles gardent leur nom brut.
static CRTAPI const char *ti_name(char **d, void *node) {
	(void)node;
	if (d[0]) return d[0];
	const char *raw = (const char *)(d + 1);
	char out[512];
	const char *kind = !strncmp(raw, ".?AV", 4) ? "class " : !strncmp(raw, ".?AU", 4) ? "struct " : !strncmp(raw, ".?AW4", 5) ? "enum " : NULL;
	static const char *const simple[] = {"H", "int", "I", "unsigned int", "D", "char", "E", "unsigned char", "F", "short", "G", "unsigned short", "J", "long", "K", "unsigned long", "M", "float", "N", "double", "X", "void", "_N", "bool", "_J", "__int64", "_K", "unsigned __int64", "_W", "wchar_t", "PEAD", "char * __ptr64", "PEBD", "char const * __ptr64", "PAD", "char *", "PBD", "char const *"};
	snprintf(out, sizeof out, "%s", raw + (*raw == '.'));
	if (kind && !strstr(raw, "?$")) {
		const char *b = raw + (kind[0] == 'e' ? 5 : 4);
		char parts[16][128];
		int n = 0;
		while (*b && *b != '@' && n < 16) { size_t l = strcspn(b, "@"); snprintf(parts[n++], 128, "%.*s", (int)l, b); b += l + (b[l] == '@'); }
		int o = snprintf(out, sizeof out, "%s", kind);
		while (n && o < (int)sizeof out) { n--; o += snprintf(out + o, sizeof out - o, "%s%s", parts[n], n ? "::" : ""); }
	} else for (size_t i = 0; i < sizeof simple / sizeof *simple; i += 2) if (!strcmp(raw + (*raw == '.'), simple[i])) snprintf(out, sizeof out, "%s", simple[i + 1]);
	return d[0] = strdup(out);
}
EXPORT("__std_type_info_name", ti_name)
static METHOD void ti_dtor(void *t) { (void)t; }
EXPORT(M("??1type_info@@UAE@XZ", "??1type_info@@UEAA@XZ"), ti_dtor)

// --- new / delete ---------------------------------------------------------------------
X(void *, op_new, "??2@YAPAXI@Z", "??2@YAPEAX_K@Z", size_t n) {
	void *p = heap_alloc(n ? n : 1, false);
	if (!p) { message_fatal("Le programme s'est arrete", "memoire insuffisante"); w_ExitProcess(3); }
	return p;
}
X(void *, op_new_a, "??_U@YAPAXI@Z", "??_U@YAPEAX_K@Z", size_t n) { return op_new(n); }
X(void, op_del, "??3@YAXPAX@Z", "??3@YAXPEAX@Z", void *p) { heap_free(p); }
X(void, op_del_a, "??_V@YAXPAX@Z", "??_V@YAXPEAX@Z", void *p) { heap_free(p); }

// --- dynamic_cast et typeid --------------------------------------------------------------
typedef struct { uint32_t sig, offset, cd, type, hier, self; } Locator;
typedef struct { uint32_t sig, attr, n, list; } Hier;
typedef struct { uint32_t type, contained; int32_t mdisp, pdisp, vdisp; uint32_t attr; } Base;
static const Locator *locator(void *obj, uintptr_t *image, char **whole) {
	const Locator *l = (*(const Locator ***)obj)[-1];
	*image = 0;
#ifdef __x86_64__
	Module *m = module_at(l);
	*image = l->sig ? (uintptr_t)l - l->self : m ? (uintptr_t)m->base : 0;
#endif
	*whole = (char *)obj - l->offset;
	if (l->cd) *whole -= *(int32_t *)((char *)obj - l->cd);
	return l;
}
static bool same(const TypeInfo *a, const TypeInfo *b) { return a == b || !strcmp(a->name, b->name); }
static char *base_at(char *whole, const Base *b) {
	char *r = whole + b->mdisp;
	if (b->pdisp >= 0) { r += b->pdisp; r += *(int32_t *)(*(char **)(whole + b->pdisp) + b->vdisp); }
	return r;
}
static CRTAPI void *rt_cast(void *obj, int32_t delta, const TypeInfo *from, const TypeInfo *to, int ref) {
	if (!obj) return NULL;
	uintptr_t image;
	char *whole, *in = (char *)obj - delta;
	const Locator *l = locator(obj, &image, &whole);
	const Hier *h = PTR(image, l->hier);
	const uint32_t *list = PTR(image, h->list);
	void *cross = NULL;
	bool visible = false;
	for (uint32_t i = 0; i < h->n; i++) {
		const Base *b = PTR(image, list[i]);
		if (same(PTR(image, b->type), from) && !(b->attr & 1) && base_at(whole, b) == in) visible = true;
	}
	for (uint32_t i = 0; i < h->n; i++) {
		const Base *b = PTR(image, list[i]);
		if (!same(PTR(image, b->type), to)) continue;
		char *at = base_at(whole, b);
		for (uint32_t j = i; j <= i + b->contained && j < h->n; j++) { // la source est-elle dans cette cible ?
			const Base *s = PTR(image, list[j]);
			if (same(PTR(image, s->type), from) && base_at(whole, s) == in && !(s->attr & 4)) return at;
		}
		if (visible && !(b->attr & 3)) cross = at;
	}
	if (!cross && ref) { message_fatal("Le programme s'est arrete", "std::bad_cast"); w_ExitProcess(3); }
	return cross;
}
static CRTAPI const void *rt_typeid(void *obj) {
	uintptr_t image;
	char *whole;
	if (!obj) { message_fatal("Le programme s'est arrete", "std::bad_typeid"); w_ExitProcess(3); }
	const Locator *l = locator(obj, &image, &whole);
	return PTR(image, l->type);
}
static CRTAPI void *rt_void(void *obj) { uintptr_t image; char *whole; if (!obj) return NULL; locator(obj, &image, &whole); return whole; }
EXPORT("__RTDynamicCast", rt_cast)
EXPORT("__RTtypeid", rt_typeid)
EXPORT("__RTCastToVoid", rt_void)
