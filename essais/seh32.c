// Essai SEH 32 bits : memes sorties que seh.c, avec des cadres fs:[0] ecrits comme le ferait un compilateur.
#include <setjmp.h>
#include <stdio.h>
#include <windows.h>
static jmp_buf jb;
static LONG CALLBACK veh(EXCEPTION_POINTERS *p) {
	printf("filtre: code %08lx\n", p->ExceptionRecord->ExceptionCode);
#ifndef _MSC_VER // son longjmp deroule la pile : pas depuis un filtre vectoriel
	if (p->ExceptionRecord->ExceptionCode == EXCEPTION_ACCESS_VIOLATION) longjmp(jb, 1);
#endif
	return EXCEPTION_CONTINUE_SEARCH;
}
#ifdef _MSC_VER // le vrai __try/__except de Visual C++
static int essai(volatile int *p) { __try { *p = 1; } __except (GetExceptionCode() == EXCEPTION_ACCESS_VIOLATION) { return 1; } return 0; }
#else
typedef struct Cadre { struct Cadre *prev; void *handler; int *repris; } Cadre;
// gestionnaire de cadre : note la faute et reprend apres l'instruction fautive (movl $1,(%eax) : 6 octets)
static EXCEPTION_DISPOSITION rattrape(EXCEPTION_RECORD *r, void *cadre, CONTEXT *c, void *d) {
	(void)d;
	if (r->ExceptionCode != EXCEPTION_ACCESS_VIOLATION) return ExceptionContinueSearch;
	++*((Cadre *)cadre)->repris;
	c->Eip += 6;
	return ExceptionContinueExecution;
}
static int essai(volatile int *p) {
	int repris = 0;
	Cadre c = {0, (void *)rattrape, &repris};
	__asm__ volatile("movl %%fs:0, %0" : "=r"(c.prev));
	__asm__ volatile("movl %0, %%fs:0" : : "r"(&c) : "memory");
	__asm__ volatile("movl $1, (%%eax)" : : "a"(p) : "memory");
	__asm__ volatile("movl %0, %%fs:0" : : "r"(c.prev) : "memory");
	return repris;
}
#endif
int main(int argc, char **argv) {
	(void)argv;
	void *h = AddVectoredExceptionHandler(1, veh);
#ifdef _MSC_VER
	__try { *(volatile int *)16 = 1; puts("non"); } __except (EXCEPTION_EXECUTE_HANDLER) { puts("faute rattrapee"); }
#else
	if (!setjmp(jb)) { *(volatile int *)16 = 1; puts("non"); } else puts("faute rattrapee");
#endif
	RemoveVectoredExceptionHandler(h);
	int x = 0, n = 0;
	for (int i = 0; i < 100; i++) n += essai(NULL);
	printf("__except : %d sur 100, sans faute %d\n", n, essai(&x));
	if (argc > 1) { fflush(stdout); *(volatile int *)32 = 1; }
	puts("fin");
	return 0;
}
