// passerelle : executeur de programmes Windows x86-64 de BeretOS. Declarations communes.
#pragma once
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

// La meme source donne deux executables : passerelle (x86-64) et passerelle32 (i386, programmes 32 bits).
#ifdef __i386__
// Pile Windows 32 bits alignee sur 4 octets seulement : chaque entree la realigne.
#define WINAPI __attribute__((stdcall, force_align_arg_pointer))
#define CRTAPI __attribute__((cdecl, force_align_arg_pointer))
#else
#define WINAPI __attribute__((ms_abi))
#define CRTAPI __attribute__((ms_abi))
#endif
// Arguments variables facon Windows : une case par argument, de la taille d'un registre ; un 64 bits en prend deux en i386.
#ifdef __i386__
#define MSVA(last) __builtin_va_list ap; __builtin_va_start(ap, last); const uintptr_t *a = (const uintptr_t *)ap
#else
#define MSVA(last) __builtin_ms_va_list ap; __builtin_ms_va_start(ap, last); const uintptr_t *a = (const uintptr_t *)ap
#endif
static inline uint64_t va64(const uintptr_t **a) { uint64_t v; __builtin_memcpy(&v, *a, 8); *a += 8 / sizeof **a; return v; }
typedef int64_t __attribute__((aligned(8))) win_i64; // Windows aligne les 64 bits sur 8 octets, meme en 32 bits
typedef uint64_t __attribute__((aligned(8))) win_u64;
typedef uint16_t wchar16;
typedef void *HANDLE;
typedef int BOOL;
typedef uint32_t DWORD;

// Toute fonction offerte aux programmes Windows s'inscrit dans la section "winfn" (triee au demarrage).
typedef struct { const char *name; void *fn; } WinFn;
#define CAT_(a, b) a##b
#define CAT(a, b) CAT_(a, b)
#define EXPORT(label, sym) static const WinFn CAT(reg_, __COUNTER__) __attribute__((used, section("winfn"), aligned(8))) = {label, (void *)&sym};
#define W(ret, name, ...) WINAPI ret w_##name(__VA_ARGS__); EXPORT(#name, w_##name) WINAPI ret w_##name(__VA_ARGS__)
#define CDECL_W(ret, name, ...) CRTAPI ret w_##name(__VA_ARGS__); EXPORT(#name, w_##name) CRTAPI ret w_##name(__VA_ARGS__)
#define ALIAS(label, sym) static const WinFn al_##label __attribute__((used, section("winfn"), aligned(8))) = {#label, (void *)&sym};
#define ALIAS_AS(label, sym) EXPORT(label, sym)

// --- memoire partagee des images (cache_pe.c) --------------------------------
void img_prepare(const char *exe);
void img_ouvre(void);
int img_pour(int src, uint32_t taille, uint64_t *base); // *base : adresse deja relogee, ou 0
void img_ferme(void);
void img_rend(void);

// --- chargeur (pe.c) ---------------------------------------------------------
typedef struct Module Module;
struct Module {
	char name[64], path[1024]; // nom en minuscules, chemin Linux
	uint8_t *base;
	uint32_t size, entry, nsec;
	struct { uint32_t va, size; } dir[16];
	int tls_index; // -1 : pas de TLS
	bool dll, attached, gui;
	Module *next;
};
extern Module *modules, *exe_module;
Module *pe_load(const char *path, bool dll, char *err, size_t errn);
void pe_attach(Module *m);      // TLS et DllMain
void pe_notify(int reason);     // attache ou detache de fil
void *pe_export(Module *m, const char *name, int ordinal);
void *resolve(const char *dll, const char *name, int ordinal);
void *builtin(const char *name);
bool is_system_dll(const char *name);
Module *module_at(const void *addr);
void *rva(const Module *m, uint32_t off, uint32_t len); // NULL si hors de l'image
void tls_thread_init(void);
extern int mesure, nmissing;
extern bool pe_analyse; // inspection seule : accepte aussi 32 bits et .NET, rien n'est executable
extern char first_missing[256], first_optional[256]; // first_optional : dans une DLL d'appoint, sans effet sur le verdict
extern bool pe_sealed; // plus aucune ouverture : seuls les fichiers donnes par pe_give sont lus
int pe_give(const char *path);
void pe_give_dlls(const char *exe);
typedef struct { bool valid; int machine, bits, subsystem; bool net; } PeFacts;
extern PeFacts pe_facts;

// --- ressources (res.c) ------------------------------------------------------
const uint8_t *res_find(const Module *m, const void *type, const void *name, uint32_t *size); // type/name : entier ou UTF-16
const wchar16 *res_string(const Module *m, unsigned id, int *len);
bool res_version(const Module *m, const char *key, char *out, size_t n);
bool res_icon_png(const Module *m, FILE *f);
uint32_t *res_icon(const Module *m, const void *name, int want, int *w, int *h); // ARGB, a liberer

// --- exceptions (seh.c) ------------------------------------------------------
void seh_init(void);
void seh_thread_init(void);
bool shared_page(void); // noyau.c : KUSER_SHARED_DATA au premier acces

// --- fils et processus (noyau.c) ---------------------------------------------
typedef struct Teb Teb;
#ifdef __i386__
struct Teb { // decalages fixes par Windows 32 bits
	void *exception_list, *stack_base, *stack_limit, *subsystem, *fiber, *arbitrary;
	Teb *self;           // 0x18
	void *env;
	uint32_t pid, tid;   // 0x20, 0x24
	void *rpc, **tls;    // 0x28, 0x2c
	void *peb;           // 0x30
	uint32_t last_error; // 0x34
	uint8_t pad[0xe10 - 0x38];
	void *slots[64];     // 0xe10
	uint8_t pad2[0xf94 - 0xf10];
	void **expansion;    // 0xf94
	uint8_t pad3[0x1000 - 0xf98];
};
_Static_assert(__builtin_offsetof(struct Teb, last_error) == 0x34 && __builtin_offsetof(struct Teb, expansion) == 0xf94, "TEB32");
static inline Teb *teb(void) { Teb *t; __asm__ volatile("movl %%fs:0x18, %0" : "=r"(t)); return t; }
#else
struct Teb { // decalages fixes par Windows
	void *exception_list, *stack_base, *stack_limit, *subsystem, *fiber, *arbitrary;
	Teb *self;           // 0x30
	void *env;
	uint64_t pid, tid;   // 0x40, 0x48
	void *rpc, **tls;    // 0x50, 0x58
	void *peb;           // 0x60
	uint32_t last_error; // 0x68
	uint8_t pad[0x1480 - 0x6c];
	void *slots[64];     // 0x1480
	uint8_t pad2[0x1780 - 0x1680];
	void **expansion;    // 0x1780
	uint8_t pad3[0x2000 - 0x1788];
};
static inline Teb *teb(void) { Teb *t; __asm__("mov %%gs:0x30, %0" : "=r"(t)); return t; }
#endif
#define SETERR(e) (teb()->last_error = (e))
void teb_setup(void *stack_low, void *stack_high);
void noyau_init(int argc, char **argv);
void WINAPI w_ExitProcess(uint32_t code);
void fen_thread_gone(uint32_t t); // fenetre.c : SendMessage ne l'attendra plus
void set_errno_last(void); // errno Linux -> GetLastError
extern uint8_t peb[0x1000];
extern char exe_winpath[1024];

// --- chemins et texte --------------------------------------------------------
extern char c_root[512];
void win2lin(const char *w, char *out, size_t n);
struct stat;
int win2lin_stat(const char *w, char *out, size_t n, struct stat *st); // et stat du resultat, en un appel s il existe
int w2lin_stat(const wchar16 *w, char *out, size_t n, struct stat *st);
void lin2win(const char *l, char *out, size_t n);
void w2lin(const wchar16 *w, char *out, size_t n);
size_t wlen(const wchar16 *s);
int u16_to_u8(const wchar16 *in, int n, char *out, int cap); // n < 0 : jusqu'au zero ; renvoie les octets (sans zero)
int u8_to_u16(const char *in, int n, wchar16 *out, int cap);
char *u8dup(const wchar16 *w);
wchar16 *u16dup(const char *s);
const char *env_get(const char *k);
void env_set(const char *k, const char *v);
extern char **envv;
extern int nenv;

// --- C (crt.c) ----------------------------------------------------------------
size_t crt_fwrite(const void *p, size_t n, FILE *f); // ecriture et lecture selon le mode texte ou binaire
int crt_getc(FILE *f);
bool crt_putwc(FILE *f, wchar16 c);
int win_format(char **out, const char *fmt, const uintptr_t *args, bool wide); // renvoie la longueur ; *out a liberer
void crt_exit_flush(void);

// --- fenetres (fenetre.c) -------------------------------------------------------
int WINAPI w_MessageBoxW(HANDLE hwnd, const wchar16 *text, const wchar16 *caption, uint32_t type);
extern bool gui_on;
bool delphi_message(uint32_t code, uintptr_t objet, char *out, int cap); // divers.c
void message_fatal(const char *title, const char *text); // boite si possible, sinon texte
