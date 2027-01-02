// Structures des bibliotheques de types, partagees par typelib.c (chargement) et invoke.c (fonctions, Invoke).
#pragma once
#include "com.h"
typedef struct { uint8_t guid[16]; uint32_t lcid; int syskind; uint16_t major, minor, flags; } LibAttr;
typedef struct { void *p; uint16_t vt; } TypeDesc;
typedef struct {
	uint8_t guid[16]; uint32_t lcid, reserved; int32_t ctor, dtor; wchar16 *schema; uint32_t size; int kind;
	uint16_t funcs, vars, impls, vft, align, flags, major, minor; TypeDesc alias; struct { uintptr_t reserved; uint16_t flags; } idl;
} TypeAttr;
typedef struct Lib Lib;
typedef struct { const void *const *v; Lib *lib; const uint8_t *base; TypeAttr a; bool vtable; } Info;
struct Lib { const void *const *v; _Atomic int refs; uint8_t *d; size_t n; uint32_t ntypes, seg[15], segn[15]; Info *type, *twin; LibAttr a; };
static inline uint32_t rd32(const uint8_t *p) { uint32_t v; memcpy(&v, p, 4); return v; }
static inline uint16_t rd16(const uint8_t *p) { uint16_t v; memcpy(&v, p, 2); return v; }
enum { S_TYPEINFO, S_IMPINFO, S_IMPFILES, S_REFTAB, S_GUIDHASH, S_GUID, S_NAMEHASH, S_NAME, S_STRING };
static inline const uint8_t *in_seg(const Lib *l, int s, uint32_t at, uint32_t need) {
	return at != ~0u && at < l->segn[s] && need <= l->segn[s] - at ? l->d + l->seg[s] + at : NULL;
}
wchar16 *tl_name(const Lib *l, uint32_t at);
void tl_guid(const Lib *l, uint32_t at, uint8_t *out);
WINAPI long ti_funcdesc(Info *i, uint32_t k, void **out);
WINAPI long ti_vardesc(Info *i, uint32_t k, void **out);
WINAPI long ti_names(Info *i, int32_t id, wchar16 **names, uint32_t max, uint32_t *n);
WINAPI long ti_reftype(Info *i, uint32_t k, uint32_t *ref);
WINAPI long ti_implflags(Info *i, uint32_t k, int *flags);
WINAPI long ti_ids(Info *i, wchar16 **names, uint32_t n, int32_t *ids);
WINAPI long ti_invoke(Info *i, void *obj, int32_t id, uint16_t flags, void *params, void *result, void *excep, uint32_t *err);
WINAPI long ti_refinfo(Info *i, uint32_t ref, void **out);
WINAPI void ti_release_func(Info *i, void *p);
WINAPI void ti_release_var(Info *i, void *p);
