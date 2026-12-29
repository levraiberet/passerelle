// Essai SEH : fautes materielles rattrapees par un filtre vectoriel et par les registres de fonctions.
#include <setjmp.h>
#include <signal.h>
#include <stdio.h>
#include <windows.h>
static jmp_buf jb;
static LONG CALLBACK veh(EXCEPTION_POINTERS *p) {
	printf("filtre: code %08lx\n", p->ExceptionRecord->ExceptionCode);
	if (p->ExceptionRecord->ExceptionCode == EXCEPTION_ACCESS_VIOLATION) longjmp(jb, 1);
	return EXCEPTION_CONTINUE_SEARCH;
}
// __try { *p = 1; } __except (filtre) : table de portees ecrite comme le ferait le compilateur de Microsoft.
__attribute__((used)) static long filtre(EXCEPTION_POINTERS *p, void *cadre) { (void)cadre; return p->ExceptionRecord->ExceptionCode == EXCEPTION_ACCESS_VIOLATION ? 1 : 0; }
int essai_try(volatile int *p);
__asm__(".text\n.globl essai_try\n.seh_proc essai_try\nessai_try:\n"
	"subq $40, %rsp\n.seh_stackalloc 40\n.seh_endprologue\n"
	".Ld:\n movl $1, (%rcx)\n nop\n.Lf:\n xorl %eax, %eax\n addq $40, %rsp\n ret\n"
	".Lc:\n movl $1, %eax\n addq $40, %rsp\n ret\n"
	".seh_handler __C_specific_handler, @except\n.seh_handlerdata\n.long 1\n.rva .Ld, .Lf, filtre, .Lc\n.text\n.seh_endproc\n");
extern EXCEPTION_DISPOSITION __C_specific_handler(PEXCEPTION_RECORD, void *, PCONTEXT, PDISPATCHER_CONTEXT);
int main(int argc, char **argv) {
	void *h = AddVectoredExceptionHandler(1, veh);
	if (!setjmp(jb)) { *(volatile int *)16 = 1; puts("non"); } else puts("faute rattrapee");
	RemoveVectoredExceptionHandler(h);
	int x = 0, n = 0; for (int i = 0; i < 100; i++) n += essai_try(NULL);
	printf("__except : %d sur 100, sans faute %d\n", n, essai_try(&x));
	if (argc > 1) { fflush(stdout); *(volatile int *)32 = 1; }
	puts("fin");
	return 0;
}
