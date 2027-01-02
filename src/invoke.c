// oleaut32 : les fonctions d'un type (FUNCDESC, VARDESC, noms, GetIDsOfNames), ITypeInfo::Invoke, DispCallFunc et les Disp*.
#include <stddef.h>
#include "typelib.h"

#define MEMBERNOTFOUND HR(0x80020003)
#define PARAMNOTFOUND HR(0x80020004)
#define TYPEMISMATCH HR(0x80020005)
#define UNKNOWNNAME HR(0x80020006)
#define EXCEPTION HR(0x80020009)
#define BADPARAMCOUNT HR(0x8002000e)
#define PARAMNOTOPTIONAL HR(0x8002000f)
#define BADCALLEE HR(0x80020010)
#define NOELEMENT HR(0x8002802b)
enum { FIN = 1, FOUT = 2, FLCID = 4, FRETVAL = 8, FOPT = 0x10, FHASDEFAULT = 0x20 };

typedef struct { uint16_t vt, r1, r2, r3; union { int64_t i; uint64_t u; double d; float f; void *p; void *rec[2]; wchar16 *s; } u; } Variant;
typedef struct { Variant *args; int32_t *named; uint32_t n, nnamed; } DispParams;
typedef struct { uint16_t code, reserved; wchar16 *source, *description, *helpfile; uint32_t context; void *reserved2, *deferred; long scode; } ExcepInfo;
typedef struct { uint32_t size; Variant v __attribute__((aligned(8))); } DefaultValue; // PARAMDESCEX
typedef struct { void *p; uint16_t vt; DefaultValue *def; uint16_t flags; } ElemDesc; // TYPEDESC puis PARAMDESC
typedef struct { int32_t memid; long *scodes; ElemDesc *params; int funckind, invkind, callconv; int16_t nparams, nopt, vft, nscodes; ElemDesc ret; uint16_t flags; } FuncDesc;
typedef struct { int32_t memid; wchar16 *schema; Variant *value; ElemDesc elem; uint16_t flags; int kind; } VarDesc;
_Static_assert(sizeof(ElemDesc) == 4 * sizeof(void *) && sizeof(DefaultValue) == 8 + sizeof(Variant), "structures");

WINAPI long w_VariantClear(Variant *v);
WINAPI long w_VariantCopy(Variant *d, const Variant *s);
WINAPI long w_VariantChangeType(Variant *d, const Variant *s, uint16_t flags, uint16_t vt);
WINAPI wchar16 *w_SysAllocStringLen(const wchar16 *s, uint32_t n);
WINAPI wchar16 *w_SysAllocString(const wchar16 *s);
WINAPI void w_SysFreeString(wchar16 *s);
WINAPI int w_CompareStringW(DWORD lcid, DWORD flags, const wchar16 *a, int na, const wchar16 *b, int nb);

// --- appel d'une fonction avec des arguments connus a l'execution ---------------------------------------------------
#ifdef __x86_64__
// Convention Windows : les quatre premiers dans rcx, rdx, r8, r9 et xmm0-3 (les deux, le type n'importe pas), puis la pile.
uint64_t pz_call(const void *fn, const uint64_t *a, size_t n, double *f, int isfloat);
__asm__(".text\n.globl pz_call\n.hidden pz_call\npz_call:\n"
	"push %rbp; mov %rsp,%rbp; push %rbx; push %r12\n"
	"mov %rdi,%rbx; mov %rcx,%r12\n"
	"mov %rdx,%rax; cmp $4,%rax; jae 1f; mov $4,%eax\n"
	"1: shl $3,%rax; sub %rax,%rsp; and $-16,%rsp\n"
	"xor %ecx,%ecx\n"
	"2: cmp %rdx,%rcx; jae 3f; mov (%rsi,%rcx,8),%rax; mov %rax,(%rsp,%rcx,8); inc %rcx; jmp 2b\n"
	"3: mov (%rsp),%rcx; mov 8(%rsp),%rdx; mov 16(%rsp),%r8; mov 24(%rsp),%r9\n"
	"movq %rcx,%xmm0; movq %rdx,%xmm1; movq %r8,%xmm2; movq %r9,%xmm3\n"
	"call *%rbx; movsd %xmm0,(%r12)\n"
	"mov -8(%rbp),%rbx; mov -16(%rbp),%r12; leave; ret\n");
typedef uint64_t Slot;
#else
// 32 bits : tout sur la pile ; l'appele (stdcall) ou nous (cdecl) la rendons, le retour par ebp convient aux deux.
uint64_t pz_call(const void *fn, const uint32_t *a, size_t n, double *f, int isfloat);
__asm__(".text\n.globl pz_call\n.hidden pz_call\npz_call:\n"
	"push %ebp; mov %esp,%ebp; push %ebx; push %esi; push %edi\n"
	"mov 16(%ebp),%ecx; mov %ecx,%eax; shl $2,%eax; sub %eax,%esp; and $-16,%esp\n"
	"mov 12(%ebp),%esi; mov %esp,%edi; cld; rep movsl\n"
	"call *8(%ebp)\n"
	"cmpl $0,24(%ebp); je 1f; mov 20(%ebp),%ecx; fstpl (%ecx)\n"
	"1: lea -12(%ebp),%esp; pop %edi; pop %esi; pop %ebx; pop %ebp; ret\n");
typedef uint32_t Slot;
#endif
#define MAXSLOT 256
static bool push(Slot *s, int *n, const Variant *v, uint16_t vt, Variant *copy) { // un argument ; copy recoit un VARIANT passe entier
	if (*n + 4 > MAXSLOT) return false;
	if (vt & 0x6000) { s[(*n)++] = (uintptr_t)v->u.p; return true; } // tableau ou reference : un pointeur
	const void *whole = vt == 12 || vt == 14 ? v : NULL;
	if (whole) {
#ifdef __x86_64__
		*copy = *v;
		s[(*n)++] = (uintptr_t)copy;
#else
		memcpy(s + *n, whole, 16); *n += 4;
#endif
		return true;
	}
	uint64_t x = v->u.u;
	switch (vt) {
	case 0: case 1: return false;
	case 2: case 11: x = (uint64_t)(int64_t)(int16_t)x; break;
	case 16: x = (uint64_t)(int64_t)(int8_t)x; break;
	case 17: x = (uint8_t)x; break;
	case 18: x = (uint16_t)x; break;
	case 3: case 22: x = (uint64_t)(int64_t)(int32_t)x; break;
	case 4: case 10: case 19: case 23: case 25: x = (uint32_t)x; break;
	case 8: case 9: case 13: x = (uintptr_t)v->u.p; break;
	}
#ifdef __x86_64__
	s[(*n)++] = x;
#else
	s[(*n)++] = x;
	if (vt == 5 || vt == 6 || vt == 7 || vt == 20 || vt == 21) s[(*n)++] = x >> 32;
#endif
	return true;
}
// Range le resultat d'une fonction du type vt dans un VARIANT.
static void fetch(Variant *r, uint16_t vt, uint64_t x, double f) {
	r->vt = vt == 22 ? 3 : vt == 23 ? 19 : vt == 25 ? 10 : vt;
	r->u.u = 0;
	if (vt == 4) {
#ifdef __x86_64__
		memcpy(&r->u.f, &f, 4);
#else
		r->u.f = f;
#endif
	} else if (vt == 5 || vt == 7) r->u.d = f;
	else if (vt == 6 || vt == 20 || vt == 21) r->u.u = x;
	else if (vt == 8 || vt == 9 || vt == 13 || vt & 0x6000) r->u.p = (void *)(uintptr_t)x;
	else if (vt == 16 || vt == 17) r->u.u = (uint8_t)x;
	else if (vt == 2 || vt == 11 || vt == 18) r->u.u = (uint16_t)x;
	else if (vt == 0 || vt == 24) r->vt = 0;
	else r->u.u = (uint32_t)x;
}
static long call(void *instance, uintptr_t offset, uint16_t ret, uint32_t n, const uint16_t *types, Variant **args, Variant *result) {
	Slot s[MAXSLOT];
	int k = 0;
	const void *fn = instance ? *(void **)(*(char **)instance + offset) : (void *)offset;
	if (instance) s[k++] = (uintptr_t)instance;
	Variant tmp, *copies = n ? malloc(n * sizeof *copies) : NULL;
	if (ret == 12 || ret == 14) { memset(&tmp, 0, sizeof tmp); s[k++] = (uintptr_t)&tmp; } // retour entier : par un pointeur cache
	bool ok = true;
	for (uint32_t i = 0; i < n && ok; i++) ok = push(s, &k, args[i], types[i], &copies[i]);
	if (ok) {
		double f = 0;
		bool isfloat = ret == 4 || ret == 5 || ret == 7;
		uint64_t x = pz_call(fn, s, k, &f, isfloat);
		if (result) {
			if (ret == 12) *result = tmp;
			else if (ret == 14) { memcpy(result, &tmp, 16); result->vt = 14; }
			else fetch(result, ret, x, f);
		}
	}
	free(copies);
	return ok ? S_OK : E_INVALID;
}
W(long, DispCallFunc, void *instance, uintptr_t offset, int cc, uint16_t ret, uint32_t n, uint16_t *types, Variant **args, Variant *result) {
	if ((!instance && !offset) || (n && (!types || !args)) || (cc != 1 && cc != 4)) return E_INVALID;
	return call(instance, offset, ret, n, types, args, result);
}

// --- lecture des fonctions dans le fichier ---------------------------------------------------------------------------
typedef struct { const uint8_t *data; uint32_t size, total, n; } Members; // enregistrements d'un type : fonctions puis variables
static bool members(const Info *i, Members *m) {
	const Lib *l = i->lib;
	uint32_t at = rd32(i->base + 4), n = rd16(i->base + 0x18) + rd16(i->base + 0x1a);
	if (!n || at >= l->n || l->n - at < 4) return false;
	uint32_t total = rd32(l->d + at);
	if (total > l->n - at - 4 || (l->n - at - 4 - total) / 12 < n) return false;
	*m = (Members){l->d + at + 4, l->n - at - 4, total, n};
	return true;
}
static int32_t member_id(const Members *m, uint32_t k) { return rd32(m->data + m->total + k * 4); }
static uint32_t member_name(const Members *m, uint32_t k) { return rd32(m->data + m->total + (m->n + k) * 4); }
static const uint8_t *record(const Members *m, uint32_t k, uint32_t need) {
	uint32_t at = rd32(m->data + m->total + (2 * m->n + k) * 4);
	return at < m->total && m->total - at >= need && rd16(m->data + at) >= need && rd16(m->data + at) <= m->total - at ? m->data + at : NULL;
}
typedef struct { const uint8_t *r, *params, *defaults; int nparam, nopt, invkind, funckind, callconv; int32_t memid, ret; uint16_t vft, flags; } Func;
static bool func(const Info *i, uint32_t k, Func *f) {
	Members m;
	if (k >= rd16(i->base + 0x18) || !members(i, &m)) return false;
	const uint8_t *r = record(&m, k, 24);
	if (!r) return false;
	uint32_t size = rd16(r), kind = rd32(r + 16);
	int n = (int16_t)rd16(r + 20);
	if (n < 0 || n > 64 || size < 24 + n * (kind & 0x1000 ? 16u : 12u)) return false;
	int os = i->lib->a.syskind == 3 ? 8 : 4; // les places de la vtable sont ecrites pour la plate-forme de la bibliotheque
	*f = (Func){r, r + size - n * 12, kind & 0x1000 ? r + size - n * 16 : NULL, n, (int16_t)rd16(r + 22), kind >> 3 & 15, kind & 7, kind >> 8 & 15,
		member_id(&m, k), rd32(r + 4), (rd16(r + 12) & ~1) / os * sizeof(void *), rd32(r + 8)};
	return true;
}

// Un type du fichier : negatif = un type simple ; sinon une entree de la table des descriptions.
static uint16_t type_of(const Lib *l, int32_t t, uint32_t *arg) {
	*arg = 0;
	if (t < 0) return t & 0xfff;
	const uint8_t *p = in_seg(l, 9, t, 8);
	if (!p) return 0;
	*arg = rd32(p + 4);
	return rd16(p);
}
static int local_index(const Lib *l, uint32_t href) { return !(href & 3) && href / 100 < l->ntypes ? (int)(href / 100) : -1; }
static bool import_guid(const Lib *l, uint32_t href, uint8_t *guid) {
	const uint8_t *p = in_seg(l, S_IMPINFO, href & ~3u, 12);
	if (!p || !(rd32(p) & 0x10000)) return false;
	tl_guid(l, rd32(p + 8), guid);
	return true;
}
// Le type VARIANT qui transporte une valeur de ce type ; 0 si on ne sait pas la passer.
static uint16_t carry(const Lib *l, int32_t t, int depth) {
	uint32_t arg;
	uint16_t vt = type_of(l, t, &arg);
	if (depth > 8) return 0;
	if (vt == 25) return 10;
	if (vt == 27) { uint16_t e = carry(l, arg, depth + 1); return e ? 0x2000 | e : 0; }
	if (vt == 26) {
		uint32_t a2;
		if (type_of(l, arg, &a2) == 29) { // pointeur vers un type nomme : interface, ou reference
			int x = local_index(l, a2);
			if (x >= 0) {
				int kind = l->type[x].a.kind;
				if (kind == 3) return 13;
				if (kind == 4 || kind == 5) return 9;
			} else {
				uint8_t g[16];
				static const uint8_t disp[16] = {0, 4, 2, 0, 0, 0, 0, 0, 0xc0, 0, 0, 0, 0, 0, 0, 0x46};
				return import_guid(l, a2, g) && guid_eq(g, disp) ? 9 : 13;
			}
		}
		uint16_t e = carry(l, arg, depth + 1);
		return e ? 0x4000 | e : 0;
	}
	if (vt == 29) {
		int x = local_index(l, arg);
		if (x < 0) return 0;
		if (l->type[x].a.kind == 0) return 3; // enumeration
		if (l->type[x].a.kind == 6) return carry(l, rd32(l->type[x].base + 0x54), depth + 1);
		return 0;
	}
	return vt == 22 ? 3 : vt == 23 ? 19 : vt;
}

// --- FUNCDESC, VARDESC -----------------------------------------------------------------------------------------------
typedef struct { TypeDesc *pool; int left; } Pool;
static void describe(const Lib *l, int32_t t, TypeDesc *d, Pool *pool) {
	uint32_t arg;
	d->vt = type_of(l, t, &arg);
	d->p = NULL;
	if ((d->vt == 26 || d->vt == 27) && pool->left) {
		TypeDesc *n = &pool->pool[--pool->left];
		d->p = n;
		describe(l, arg, n, pool);
	} else if (d->vt == 29) d->p = (void *)(uintptr_t)arg;
}
static void elem(const Lib *l, int32_t t, ElemDesc *e, uint16_t flags, Pool *pool) {
	TypeDesc d;
	describe(l, t, &d, pool);
	e->p = d.p; e->vt = d.vt; e->def = NULL; e->flags = flags;
}
// Une constante : dans la valeur elle-meme, ou dans la table des donnees.
static void constant(const Lib *l, int32_t at, Variant *v) {
	memset(v, 0, sizeof *v);
	if (at < 0) { v->vt = (at >> 26) & 31; v->u.u = at & 0x3ffffff; return; }
	const uint8_t *p = in_seg(l, 11, at, 2);
	if (!p) return;
	uint16_t vt = rd16(p);
	if (vt == 8) {
		if (!in_seg(l, 11, at, 6)) return;
		int32_t n = rd32(p + 2);
		if (n < 0 || !in_seg(l, 11, at, 6 + n)) n = 0;
		wchar16 w[1024];
		int k = n && n < 1000 ? u8_to_u16((const char *)p + 6, n, w, 1023) : 0;
		v->vt = 8; v->u.s = w_SysAllocStringLen(w, k);
		return;
	}
	int size = vt == 5 || vt == 6 || vt == 7 || vt == 20 || vt == 21 ? 8 : vt == 2 || vt == 11 || vt == 18 ? 2 : vt == 16 || vt == 17 ? 1 : 4;
	if (!in_seg(l, 11, at, 2 + size)) return;
	v->vt = vt;
	memcpy(&v->u, p + 2, size);
}
// Les sept methodes d'IDispatch qu'une interface double montre en tete de sa vue dispatch.
typedef struct { const char *name; uint8_t t[3], flags; } Param; // t : le type puis ce qu'il designe (26 pointeur, 29 type nomme)
static const struct { const char *name; uint8_t ret; Param params[8]; } dispatch[] = {
	{"QueryInterface", 24, {{"riid", {26, 29}, FIN}, {"ppvObj", {26, 26, 24}, FOUT}}}, {"AddRef", 19}, {"Release", 19},
	{"GetTypeInfoCount", 24, {{"pctinfo", {26, 23}, FOUT}}},
	{"GetTypeInfo", 24, {{"itinfo", {23}, FIN}, {"lcid", {19}, FIN}, {"pptinfo", {26, 26, 24}, FOUT}}},
	{"GetIDsOfNames", 24, {{"riid", {26, 29}, FIN}, {"rgszNames", {26, 26, 16}, FIN}, {"cNames", {23}, FIN}, {"lcid", {19}, FIN}, {"rgdispid", {26, 3}, FOUT}}},
	{"Invoke", 24, {{"dispidMember", {3}, FIN}, {"riid", {26, 29}, FIN}, {"lcid", {19}, FIN}, {"wFlags", {18}, FIN}, {"pdispparams", {26, 29}, FIN},
		{"pvarResult", {26, 12}, FOUT}, {"pexcepinfo", {26, 29}, FOUT}, {"puArgErr", {26, 23}, FOUT}}}};
static int dispatch_params(int k) { int n = 0; while (n < 8 && dispatch[k].params[n].name) n++; return n; }
static int32_t dispatch_id(int k) { return k < 3 ? 0x60000000 + k : 0x60010000 + k - 3; }
static bool dual_view(const Info *i) { return !i->vtable && i->a.kind == 4 && i->a.flags & 0x40; }

WINAPI long ti_funcdesc(Info *i, uint32_t k, void **out) {
	*out = NULL;
	Func f;
	bool view = dual_view(i), inherited = view && k < 7;
	if (inherited) f = (Func){.nparam = dispatch_params(k), .invkind = 1, .callconv = 4, .memid = dispatch_id(k), .vft = k * 4, .flags = 1}; // Windows : des pas de 4 meme en 64 bits
	else if (!func(i, k - (view ? 7 : 0), &f)) return NOELEMENT;
	int n = f.nparam, pooln = 4 * (n + 1); // au plus quatre niveaux par parametre
	FuncDesc *d = calloc(1, sizeof *d + n * (sizeof(ElemDesc) + sizeof(DefaultValue)) + pooln * sizeof(TypeDesc) + 8);
	ElemDesc *p = (ElemDesc *)(d + 1);
	Pool pool = {(TypeDesc *)(p + n), pooln};
	DefaultValue *def = (DefaultValue *)(((uintptr_t)(pool.pool + pooln) + 7) & ~(uintptr_t)7);
	d->memid = f.memid; d->params = p; d->invkind = f.invkind; d->callconv = f.callconv; d->vft = f.vft; d->flags = f.flags; d->nopt = f.nopt;
	d->funckind = view || (i->a.kind == 4 && !i->vtable) ? 4 : f.funckind;
	if (inherited) {
		d->ret.vt = dispatch[k].ret;
		for (int j = 0; j < n; j++) {
			const Param *q = &dispatch[k].params[j];
			TypeDesc *last = NULL;
			for (int x = 0; x < 3 && q->t[x]; x++) {
				TypeDesc *t = x ? &pool.pool[--pool.left] : (TypeDesc *)&p[j];
				if (last) last->p = t;
				t->vt = q->t[x];
				t->p = q->t[x] == 29 ? (void *)1 : NULL; // le type nomme est dans stdole2, qu'on ne suit pas
				last = t;
			}
			p[j].flags = q->flags;
		}
		d->nparams = n;
		*out = d;
		return S_OK;
	}
	elem(i->lib, f.ret, &d->ret, 0, &pool);
	int m = 0;
	for (int j = 0; j < n; j++) {
		const uint8_t *q = f.params + 12 * j;
		uint16_t flags = rd32(q + 8);
		if (view && d->ret.vt == 25 && flags & FRETVAL && j == n - 1) { // la vue dispatch : le dernier parametre devient le retour
			uint32_t arg;
			if (type_of(i->lib, rd32(q), &arg) == 26) { elem(i->lib, arg, &d->ret, 0, &pool); continue; }
		}
		if (view && flags & FLCID) continue;
		elem(i->lib, rd32(q), &p[m], flags, &pool);
		if (flags & FHASDEFAULT && f.defaults) {
			p[m].def = &def[m];
			def[m].size = sizeof *def;
			constant(i->lib, rd32(f.defaults + 4 * j), &def[m].v);
		}
		m++;
	}
	if (view && d->ret.vt == 25) d->ret.vt = 24;
	d->nparams = m;
	*out = d;
	return S_OK;
}
WINAPI void ti_release_func(Info *i, void *p) {
	FuncDesc *d = p;
	if (!d) return;
	for (int j = 0; j < d->nparams; j++) if (d->params[j].def) w_VariantClear(&d->params[j].def->v);
	free(d);
}
WINAPI long ti_vardesc(Info *i, uint32_t k, void **out) {
	*out = NULL;
	Members m;
	uint32_t nf = rd16(i->base + 0x18);
	if (k >= rd16(i->base + 0x1a) || !members(i, &m)) return NOELEMENT;
	const uint8_t *r = record(&m, nf + k, 20);
	if (!r) return NOELEMENT;
	VarDesc *d = calloc(1, sizeof *d + sizeof(Variant) + 4 * sizeof(TypeDesc));
	Variant *v = (Variant *)(d + 1);
	Pool pool = {(TypeDesc *)(v + 1), 4};
	d->memid = member_id(&m, nf + k);
	d->kind = rd16(r + 12);
	d->flags = rd32(r + 8);
	elem(i->lib, rd32(r + 4), &d->elem, 0, &pool);
	if (d->kind == 2) { d->value = v; constant(i->lib, rd32(r + 16), v); }
	else d->value = (void *)(uintptr_t)rd32(r + 16);
	*out = d;
	return S_OK;
}
WINAPI void ti_release_var(Info *i, void *p) {
	VarDesc *d = p;
	if (!d) return;
	if (d->kind == 2) w_VariantClear(d->value);
	free(d);
}

// --- types de base, noms ---------------------------------------------------------------------------------------------
static bool base_of(const Info *i, uint32_t *href) {
	if ((i->a.kind != 3 && i->a.kind != 4) || !rd16(i->base + 0x4c)) return false;
	*href = rd32(i->base + 0x54);
	return *href != ~0u;
}
static Info *base_local(const Info *i) {
	uint32_t href;
	if (!base_of(i, &href)) return NULL;
	int x = local_index(i->lib, href);
	if (x < 0) return NULL;
	return i->lib->twin && i->lib->type[x].a.flags & 0x40 && i->lib->type[x].a.kind == 4 ? &i->lib->twin[x] : &i->lib->type[x];
}
#define TWIN_REF 0xfffffffeu // la vue par la vtable d'une interface double (reftype de l'indice -1)
WINAPI long ti_reftype(Info *i, uint32_t k, uint32_t *ref) {
	if (k == ~0u) {
		if (!dual_view(i)) return NOELEMENT;
		*ref = TWIN_REF;
		return S_OK;
	}
	if (i->a.kind == 5) { // coclass : la table de references
		uint32_t at = rd32(i->base + 0x54);
		for (uint32_t j = 0;; j++) {
			const uint8_t *p = in_seg(i->lib, S_REFTAB, at, 16);
			if (!p || j > 256) return NOELEMENT;
			if (j == k) { *ref = rd32(p); return S_OK; }
			at = rd32(p + 12);
		}
	}
	if (k || !base_of(i, ref)) return NOELEMENT;
	if (dual_view(i)) { // la vue dispatch d'une interface double derive d'IDispatch
		Info *t = &i->lib->twin[i - i->lib->type];
		base_of(t, ref);
	}
	return S_OK;
}
WINAPI long ti_implflags(Info *i, uint32_t k, int *flags) {
	if (i->a.kind == 5) {
		uint32_t at = rd32(i->base + 0x54);
		for (uint32_t j = 0; j <= k; j++) {
			const uint8_t *p = in_seg(i->lib, S_REFTAB, at, 16);
			if (!p || j > 256) return NOELEMENT;
			if (j == k) { *flags = rd32(p + 4); return S_OK; }
			at = rd32(p + 12);
		}
	}
	if (k || !i->a.impls) return NOELEMENT;
	*flags = 0;
	return S_OK;
}
WINAPI long ti_refinfo(Info *i, uint32_t ref, void **out) {
	*out = NULL;
	Info *t;
	if (ref == TWIN_REF) { if (!dual_view(i)) return NOELEMENT; t = &i->lib->twin[i - i->lib->type]; }
	else {
		int x = local_index(i->lib, ref);
		if (x < 0) return NOELEMENT; // types importes d'une autre bibliotheque (stdole) : non suivis
		t = &i->lib->type[x];
	}
	i->lib->refs++;
	*out = t;
	return S_OK;
}
static bool same(const wchar16 *a, const wchar16 *b) { return a && b && w_CompareStringW(0x400, 1, a, -1, b, -1) == 2; }
static wchar16 *bstr_ascii(const char *s) {
	wchar16 w[32];
	int n = 0;
	while (s[n] && n < 31) { w[n] = s[n]; n++; }
	return w_SysAllocStringLen(w, n);
}
WINAPI long ti_names(Info *i, int32_t id, wchar16 **names, uint32_t max, uint32_t *count) {
	if (!names || !count) return E_INVALID;
	*count = 0;
	if (dual_view(i))
		for (int k = 0; k < 7; k++) if (dispatch_id(k) == id) {
			if (max) names[(*count)++] = bstr_ascii(dispatch[k].name);
			for (int j = 0; j < dispatch_params(k) && *count < max; j++) names[(*count)++] = bstr_ascii(dispatch[k].params[j].name);
			return S_OK;
		}
	Members m;
	if (members(i, &m))
		for (uint32_t k = 0; k < m.n; k++) {
			if (member_id(&m, k) != id) continue;
			if (max) names[(*count)++] = tl_name(i->lib, member_name(&m, k));
			Func f;
			if (func(i, k, &f))
				for (int j = 0; j < f.nparam && *count < max; j++) {
					if (dual_view(i) && rd32(f.params + 12 * j + 8) & (FRETVAL | FLCID)) continue;
					wchar16 *n = tl_name(i->lib, rd32(f.params + 12 * j + 4));
					if (!n) break; // la valeur d'une ecriture de propriete n'a pas de nom
					names[(*count)++] = n;
				}
			return S_OK;
		}
	Info *b = base_local(i);
	return b ? ti_names(b, id, names, max, count) : NOELEMENT;
}
WINAPI long ti_ids(Info *i, wchar16 **names, uint32_t n, int32_t *ids) {
	if (!names || !ids || !n) return E_INVALID;
	for (uint32_t j = 0; j < n; j++) ids[j] = -1;
	Members m;
	if (members(i, &m))
		for (uint32_t k = 0; k < m.n; k++) {
			wchar16 *s = tl_name(i->lib, member_name(&m, k));
			bool hit = same(s, names[0]);
			w_SysFreeString(s);
			if (!hit) continue;
			ids[0] = member_id(&m, k);
			Func f;
			long r = S_OK;
			bool isf = func(i, k, &f);
			for (uint32_t j = 1; j < n; j++) {
				for (int p = 0; isf && p < f.nparam && ids[j] == -1; p++) {
					wchar16 *q = tl_name(i->lib, rd32(f.params + 12 * p + 4));
					if (same(q, names[j])) ids[j] = p;
					w_SysFreeString(q);
				}
				if (ids[j] == -1) r = UNKNOWNNAME;
			}
			return r;
		}
	if (dual_view(i))
		for (int k = 0; k < 7; k++) {
			wchar16 *s = bstr_ascii(dispatch[k].name);
			bool hit = same(s, names[0]);
			w_SysFreeString(s);
			if (hit) { ids[0] = dispatch_id(k); return S_OK; }
		}
	Info *b = base_local(i);
	return b ? ti_ids(b, names, n, ids) : UNKNOWNNAME;
}

// --- ITypeInfo::Invoke -----------------------------------------------------------------------------------------------
static bool find(Info *i, int32_t id, uint16_t flags, Info **in, Func *f) {
	for (int depth = 0; i && depth < 16; depth++, i = base_local(i))
		for (uint32_t k = 0; k < rd16(i->base + 0x18); k++)
			if (func(i, k, f) && f->memid == id && f->invkind & flags) { *in = i; return true; }
	return false;
}
WINAPI long ti_invoke(Info *i, void *obj, int32_t id, uint16_t flags, void *params, void *result, void *excep, uint32_t *err) {
	DispParams *dp = params;
	Variant *res = result;
	ExcepInfo *ex = excep;
	if (!dp || dp->nnamed > dp->n || (dp->n && !dp->args) || (dp->nnamed && !dp->named)) return E_INVALID;
	if (res) memset(res, 0, sizeof *res);
	if (!obj) return E_INVALID;
	Info *in;
	Func f;
	if (!find(i, id, flags, &in, &f)) return MEMBERNOTFOUND;
	const Lib *l = in->lib;
	if (f.funckind == 4) { // dispinterface pure : c'est l'objet qui sait
		static const uint8_t nil[16];
		return VT(obj, 6, long, void *, int32_t, const void *, DWORD, uint16_t, DispParams *, Variant *, ExcepInfo *, uint32_t *)(obj, id, nil, 0, flags, dp, res, ex, err);
	}
	int n = f.nparam;
	Variant val[64], temp[64], ret = {0}, *args[65];
	uint16_t types[65];
	bool owned[64] = {0};
	memset(temp, 0, n * sizeof *temp);
	int positional = dp->n - dp->nnamed, next = 0, retval = -1;
	uint32_t used = 0;
	long r = S_OK;
	uint32_t least = 0, most = 0; // le nombre d'arguments que la fonction accepte
	for (int j = 0; j < n; j++) {
		uint16_t pf = rd32(f.params + 12 * j + 8);
		if (pf & (FLCID | FRETVAL)) continue;
		most++;
		if (!(pf & (FOPT | FHASDEFAULT))) least++;
	}
	if (dp->n < least || dp->n > most) return BADPARAMCOUNT;
	for (int j = 0; j < n && !r; j++) {
		const uint8_t *q = f.params + 12 * j;
		uint16_t pf = rd32(q + 8), vt = carry(l, rd32(q), 0);
		if (!vt) { r = BADCALLEE; break; }
		args[j] = &val[j];
		types[j] = vt;
		val[j] = (Variant){.vt = vt};
		if (pf & FLCID) { val[j].u.u = 0; continue; }
		if (pf & FRETVAL) {
			if (!(vt & 0x4000)) { r = BADCALLEE; break; }
			retval = j;
			temp[j].vt = vt & ~0x4000;
			val[j].u.p = temp[j].vt == 12 ? (void *)&temp[j] : (void *)&temp[j].u;
			if (temp[j].vt == 12) temp[j].vt = 0;
			owned[j] = true;
			continue;
		}
		// l'argument : nomme (la valeur d'une propriete est le dernier parametre) ou a sa place
		Variant *a = NULL;
		uint32_t at = 0;
		for (uint32_t k = 0; k < dp->nnamed; k++)
			if (dp->named[k] == j || (dp->named[k] == -3 && j == n - 1 && f.invkind & 12)) { a = &dp->args[k]; at = k; }
		if (!a && next < positional) { at = dp->n - 1 - next++; a = &dp->args[at]; }
		if (a) used++;
		if (a && a->vt == 10 && (int32_t)a->u.u == PARAMNOTFOUND && pf & (FOPT | FHASDEFAULT)) a = NULL; // explicitement omis
		if (!a) {
			if (pf & FHASDEFAULT && f.defaults) { constant(l, rd32(f.defaults + 4 * j), &temp[j]); a = &temp[j]; owned[j] = true; }
			else if (pf & FOPT && (vt == 12 || vt == 0x400c)) { temp[j] = (Variant){.vt = 10, .u.u = (uint32_t)PARAMNOTFOUND}; a = &temp[j]; }
			else { r = PARAMNOTOPTIONAL; break; }
		}
		long c = S_OK;
		if (vt == 12) val[j] = *a;
		else if (vt == 0x400c) { types[j] = vt; val[j].u.p = a->vt == 0x400c ? a->u.p : a; }
		else if (vt & 0x4000) { // reference : la variable du programme si elle a le bon type, sinon une copie
			if (a->vt == vt) val[j].u.p = a->u.p;
			else if (a->vt & 0x4000) c = TYPEMISMATCH;
			else {
				Variant t = {0};
				c = w_VariantChangeType(&t, a, 0, vt & ~0x4000);
				if (!c) { if (owned[j]) w_VariantClear(&temp[j]); temp[j] = t; owned[j] = true; val[j].u.p = &temp[j].u; }
			}
		} else if (a->vt == vt) val[j] = *a;
		else {
			Variant t = {0};
			c = w_VariantChangeType(&t, a, 0, vt);
			if (!c) { if (owned[j]) w_VariantClear(&temp[j]); temp[j] = t; owned[j] = true; val[j] = t; }
		}
		if (c) { r = c == HR(0x8002000a) ? c : TYPEMISMATCH; if (err) *err = at; }
	}
	if (!r && used < dp->n) r = BADPARAMCOUNT;
	if (!r) {
		uint32_t arg;
		uint16_t rvt = type_of(l, f.ret, &arg), cvt = rvt == 25 ? 25 : rvt == 24 ? 24 : carry(l, f.ret, 0);
		r = call(obj, f.vft, cvt, n, types, args, &ret);
		long hr = rvt == 25 ? (long)(int32_t)ret.u.u : 0;
		if (!r && rvt == 25 && hr < 0) {
			if (ex) {
				memset(ex, 0, sizeof *ex);
				ex->scode = hr;
			}
			r = EXCEPTION;
		} else if (!r && res) {
			if (retval >= 0) {
				Variant *t = &temp[retval];
				if (types[retval] == 0x400c) { *res = *t; memset(t, 0, sizeof *t); }
				else { *res = *t; memset(t, 0, sizeof *t); }
				owned[retval] = false;
			} else if (rvt != 25 && rvt != 24) *res = ret;
		}
	}
	for (int j = 0; j < n; j++) if (owned[j]) w_VariantClear(&temp[j]);
	return r;
}

// --- les Disp* : un objet IDispatch a partir d'un ITypeInfo ------------------------------------------------------------
W(long, DispGetParam, DispParams *dp, uint32_t position, uint16_t vt, Variant *out, uint32_t *err) {
	if (!dp || !out) return E_INVALID;
	Variant *a = NULL;
	uint32_t at = 0;
	for (uint32_t k = 0; k < dp->nnamed; k++) if ((uint32_t)dp->named[k] == position) { a = &dp->args[k]; at = k; }
	if (!a && position < dp->n - dp->nnamed) { at = dp->n - 1 - position; a = &dp->args[at]; }
	if (!a) return PARAMNOTFOUND;
	long r = w_VariantChangeType(out, a, 0, vt);
	if (r && err) *err = at;
	return r;
}
W(long, DispGetIDsOfNames, void *info, wchar16 **names, uint32_t n, int32_t *ids) {
	return info ? VT(info, 10, long, void *, wchar16 **, uint32_t, int32_t *)(info, names, n, ids) : E_INVALID;
}
W(long, DispInvoke, void *obj, void *info, int32_t id, uint16_t flags, DispParams *dp, Variant *res, ExcepInfo *ex, uint32_t *err) {
	return info ? VT(info, 11, long, void *, void *, int32_t, uint16_t, DispParams *, Variant *, ExcepInfo *, uint32_t *)(info, obj, id, flags, dp, res, ex, err) : E_INVALID;
}
typedef struct { const void *const *v; _Atomic int refs; void *outer, *self, *info; const void *const *iv; } Std; // v : l'IUnknown propre
static Std *std_of(void *p) { return (Std *)((char *)p - offsetof(Std, iv)); }
static WINAPI uint32_t su_addref(Std *s) { return ++s->refs; }
static WINAPI uint32_t su_release(Std *s) { int r = --s->refs; if (!r) { unk_release(s->info); free(s); } return r; }
static WINAPI long su_query(Std *s, const void *iid, void **out) {
	if (guid_ole(iid, 0)) *out = s;
	else if (guid_ole(iid, 0x20400)) *out = &s->iv;
	else { *out = NULL; return E_NOINTERFACE; }
	unk_addref(*out);
	return S_OK;
}
static WINAPI long sd_query(void *p, const void *iid, void **out) { Std *s = std_of(p); return s->outer == (void *)s ? su_query(s, iid, out) : VT(s->outer, 0, long, void *, const void *, void **)(s->outer, iid, out); }
static WINAPI uint32_t sd_addref(void *p) { Std *s = std_of(p); return s->outer == (void *)s ? su_addref(s) : VT(s->outer, 1, uint32_t, void *)(s->outer); }
static WINAPI uint32_t sd_release(void *p) { Std *s = std_of(p); return s->outer == (void *)s ? su_release(s) : VT(s->outer, 2, uint32_t, void *)(s->outer); }
static WINAPI long sd_count(void *p, uint32_t *n) { *n = 1; return S_OK; }
static WINAPI long sd_info(void *p, uint32_t k, DWORD lcid, void **out) {
	if (k) { *out = NULL; return HR(0x8002000b); }
	unk_addref(*out = std_of(p)->info);
	return S_OK;
}
static WINAPI long sd_ids(void *p, const void *iid, wchar16 **names, uint32_t n, DWORD lcid, int32_t *ids) { return w_DispGetIDsOfNames(std_of(p)->info, names, n, ids); }
static WINAPI long sd_invoke(void *p, int32_t id, const void *iid, DWORD lcid, uint16_t flags, DispParams *dp, Variant *res, ExcepInfo *ex, uint32_t *err) {
	Std *s = std_of(p);
	return w_DispInvoke(s->self, s->info, id, flags, dp, res, ex, err);
}
static const void *const su_v[] = {(void *)su_query, (void *)su_addref, (void *)su_release};
static const void *const sd_v[] = {(void *)sd_query, (void *)sd_addref, (void *)sd_release, (void *)sd_count, (void *)sd_info, (void *)sd_ids, (void *)sd_invoke};
W(long, CreateStdDispatch, void *outer, void *self, void *info, void **out) {
	if (!self || !info || !out) return E_INVALID;
	Std *s = calloc(1, sizeof *s);
	s->v = su_v; s->iv = sd_v; s->refs = 1; s->self = self; s->info = info;
	s->outer = outer ? outer : s;
	unk_addref(info);
	*out = s;
	return S_OK;
}
#define ORD(n, f) ALIAS_AS("oleaut32#" #n, w_##f)
ORD(28, DispGetParam) ORD(29, DispGetIDsOfNames) ORD(30, DispInvoke) ORD(32, CreateStdDispatch) ORD(146, DispCallFunc)
