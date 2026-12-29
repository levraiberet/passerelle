// COM : ce que com.c, oleaut.c et shellcom.c partagent.
#pragma once
#include "noyau.h"
typedef struct { uint32_t a; uint16_t b, c; uint8_t d[8]; } Guid;
#define S_OK 0L
#define S_FALSE 1L
#define E_NOTIMPL ((long)(int32_t)0x80004001)
#define E_NOINTERFACE ((long)(int32_t)0x80004002)
#define E_POINTER ((long)(int32_t)0x80004003)
#define E_FAIL ((long)(int32_t)0x80004005)
#define E_UNEXPECTED ((long)(int32_t)0x8000ffff)
#define E_ACCESS ((long)(int32_t)0x80070005)
#define E_MEMORY ((long)(int32_t)0x8007000e)
#define E_INVALID ((long)(int32_t)0x80070057)
#define HR(x) ((long)(int32_t)(x))
#define HR_WIN32(e) HR(0x80070000u | (e))
// Appel d'une methode d'un objet COM : VT(obj, 2, uint32_t, void *)(obj) libere.
#define VT(o, i, ret, ...) ((ret (WINAPI *)(__VA_ARGS__))(*(void ***)(o))[i])
static inline void unk_addref(void *o) { if (o) VT(o, 1, uint32_t, void *)(o); }
static inline void unk_release(void *o) { if (o) VT(o, 2, uint32_t, void *)(o); }
static inline bool guid_eq(const void *a, const void *b) { return !memcmp(a, b, 16); }
// GUID d'interface courts : {xxxxxxxx-0000-0000-C000-000000000046}
static inline bool guid_ole(const void *id, uint32_t first) { Guid g = {first, 0, 0, {0xc0, 0, 0, 0, 0, 0, 0, 0x46}}; return guid_eq(id, &g); }
void guid_text(const void *g, char *out); // 38 caracteres et un zero
bool guid_parse(const wchar16 *s, void *g);
long shellcom_create(const Guid *clsid, const void *iid, void **out); // shellcom.c : classes du shell
bool wic_create(const void *clsid, const void *iid, void **out, long *r); // images_wic.c
// passerelle32 garde le x87 sur 53 bits comme Windows ; printf et strtold de musl ont besoin des 64.
#ifdef __i386__
static inline uint16_t x87_full(void) { uint16_t o, e; __asm__ volatile("fnstcw %0" : "=m"(o)); e = o | 0x300; __asm__ volatile("fldcw %0" :: "m"(e)); return o; }
static inline void x87_restore(const uint16_t *o) { __asm__ volatile("fldcw %0" :: "m"(*o)); }
#define PRECIS __attribute__((cleanup(x87_restore))) uint16_t x87_ = x87_full()
#else
#define PRECIS
#endif
void *stream_memory(const void *d, size_t n); // IStream en memoire, curseur au debut
