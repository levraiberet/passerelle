// kernel32 : fibres (piles changees a la main) et FLS, propre a chaque fibre.
#include "noyau.h"

WINAPI void w_ExitThread(DWORD code);
#define NOT_A_FIBER ((void *)0x1e00) // ce que Windows met dans le TEB d'un fil ordinaire

// --- FLS -------------------------------------------------------------------------------------------------------------
#define NFLS 512
typedef void (WINAPI *FlsCallback)(void *);
static uint8_t fls_used[NFLS];
static FlsCallback fls_cb[NFLS];
static __thread void **fls; // valeurs de la fibre en cours (ou du fil)
static void **values(void) { if (!fls) fls = calloc(NFLS, sizeof *fls); return fls; }
static void fls_release(void **v) { // fin d'un fil ou d'une fibre : les valeurs posees sont rendues au programme
	if (!v) return;
	for (int i = 1; i < NFLS; i++) if (fls_used[i] && v[i] && fls_cb[i]) { void *x = v[i]; v[i] = NULL; fls_cb[i](x); }
	free(v);
}
void fls_thread_exit(void) { void **v = fls; fls = NULL; fls_release(v); }
W(DWORD, FlsAlloc, FlsCallback cb) {
	for (int i = 1; i < NFLS; i++) if (!__atomic_exchange_n(&fls_used[i], 1, __ATOMIC_SEQ_CST)) { fls_cb[i] = cb; if (fls) fls[i] = NULL; return i; }
	SETERR(8);
	return ~0u;
}
W(BOOL, FlsFree, DWORD i) {
	if (!i || i >= NFLS || !fls_used[i]) { SETERR(87); return 0; }
	if (fls && fls[i] && fls_cb[i]) fls_cb[i](fls[i]);
	if (fls) fls[i] = NULL;
	fls_used[i] = 0;
	return 1;
}
W(void *, FlsGetValue, DWORD i) { if (i >= NFLS) { SETERR(87); return NULL; } SETERR(0); return fls ? fls[i] : NULL; }
ALIAS(FlsGetValue2, w_FlsGetValue)
W(BOOL, FlsSetValue, DWORD i, void *v) { if (!i || i >= NFLS) { SETERR(87); return 0; } values()[i] = v; return 1; }

// --- fibres ------------------------------------------------------------------------------------------------------------
typedef struct Fiber {
	void *param; // premier champ : GetFiberData lit *GetCurrentFiber()
	void *sp, *stack_base, *stack_limit, *exception_list;
	void (WINAPI *fn)(void *);
	uint8_t *map;
	size_t size;
	void **fls;
} Fiber;
// Enregistre la pile en cours dans *save et reprend celle de sp. Les registres que Windows garde en plus sont
// sauves par l'appelant (fonction ms_abi qui appelle une fonction SysV).
void fiber_switch(void **save, void *sp);
void fiber_entry(void);
#ifdef __x86_64__
__asm__(".text\n.globl fiber_switch\nfiber_switch:\n pushq %rbp\n pushq %rbx\n pushq %r12\n pushq %r13\n pushq %r14\n pushq %r15\n subq $8,%rsp\n stmxcsr (%rsp)\n fnstcw 4(%rsp)\n"
	" movq %rsp,(%rdi)\n movq %rsi,%rsp\n ldmxcsr (%rsp)\n fldcw 4(%rsp)\n addq $8,%rsp\n popq %r15\n popq %r14\n popq %r13\n popq %r12\n popq %rbx\n popq %rbp\n ret\n"
	".globl fiber_entry\nfiber_entry:\n movq %rbx,%rdi\n andq $-16,%rsp\n call fiber_start\n ud2\n");
#else
__asm__(".text\n.globl fiber_switch\nfiber_switch:\n movl 4(%esp),%eax\n movl 8(%esp),%edx\n pushl %ebp\n pushl %ebx\n pushl %esi\n pushl %edi\n subl $8,%esp\n stmxcsr (%esp)\n fnstcw 4(%esp)\n"
	" movl %esp,(%eax)\n movl %edx,%esp\n ldmxcsr (%esp)\n fldcw 4(%esp)\n addl $8,%esp\n popl %edi\n popl %esi\n popl %ebx\n popl %ebp\n ret\n"
	".globl fiber_entry\nfiber_entry:\n andl $-16,%esp\n subl $12,%esp\n pushl %ebx\n call fiber_start\n ud2\n");
#endif
__attribute__((used)) void fiber_start(Fiber *f) {
	f->fn(f->param);
	w_ExitThread(0); // une fibre qui se termine termine son fil
}
static Fiber *current(void) { void *f = teb()->fiber; return f && f != NOT_A_FIBER ? f : NULL; }
static void *convert(void *param) {
	if (current()) { SETERR(1280); return NULL; } // ERROR_ALREADY_FIBER
	Fiber *f = calloc(1, sizeof *f);
	f->param = param;
	teb()->fiber = f;
	return f;
}
W(void *, ConvertThreadToFiber, void *param) { return convert(param); }
W(void *, ConvertThreadToFiberEx, void *param, DWORD flags) { return convert(param); }
W(BOOL, ConvertFiberToThread, void) {
	Fiber *f = current();
	if (!f) { SETERR(1286); return 0; }
	teb()->fiber = NOT_A_FIBER;
	if (!f->map) free(f);
	return 1;
}
static void *create(size_t commit, size_t reserve, void (WINAPI *fn)(void *), void *param) {
	if (!fn) { SETERR(87); return NULL; }
	size_t size = reserve > commit ? reserve : commit;
	if (size < 1 << 20) size = 1 << 20;
	if (size > 1 << 28) size = 1 << 28;
	size = (size + 0xffff) & ~0xffffull;
	uint8_t *m = mmap(NULL, size + 0x1000, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
	if (m == MAP_FAILED) { SETERR(8); return NULL; }
	mprotect(m, 0x1000, PROT_NONE); // page de garde
	Fiber *f = calloc(1, sizeof *f);
	f->map = m; f->size = size + 0x1000; f->fn = fn; f->param = param;
	f->stack_limit = m + 0x1000;
	f->stack_base = m + 0x1000 + size;
	f->exception_list = (void *)-1;
	uintptr_t *sp = (uintptr_t *)((uint8_t *)f->stack_base - 64);
	*--sp = (uintptr_t)fiber_entry;
#ifdef __x86_64__
	*--sp = 0; *--sp = (uintptr_t)f;                     // rbp, rbx
	*--sp = 0; *--sp = 0; *--sp = 0; *--sp = 0;          // r12 a r15
#else
	*--sp = 0; *--sp = (uintptr_t)f; *--sp = 0; *--sp = 0; // ebp, ebx, esi, edi
	sp -= 2;                                               // 8 octets pour les registres de calcul
#endif
	uint32_t ctl[2] = {0x1f80, 0x027f};
#ifdef __x86_64__
	sp--;
#endif
	memcpy(sp, ctl, 8);
	f->sp = sp;
	return f;
}
W(void *, CreateFiber, size_t stack, void (WINAPI *fn)(void *), void *param) { return create(stack, 0, fn, param); }
W(void *, CreateFiberEx, size_t commit, size_t reserve, DWORD flags, void (WINAPI *fn)(void *), void *param) { return create(commit, reserve, fn, param); }
W(void, SwitchToFiber, void *to) {
	Teb *t = teb();
	Fiber *from = current(), *f = to;
	if (!from || !f || f == from) return;
	from->stack_base = t->stack_base; from->stack_limit = t->stack_limit; from->exception_list = t->exception_list;
	from->fls = fls;
	t->stack_base = f->stack_base; t->stack_limit = f->stack_limit; t->exception_list = f->exception_list;
	t->fiber = f;
	fls = f->fls;
	fiber_switch(&from->sp, f->sp);
}
W(void, DeleteFiber, void *fiber) {
	Fiber *f = fiber;
	if (!f) return;
	if (f == current()) w_ExitThread(0);
	fls_release(f->fls);
	if (f->map) munmap(f->map, f->size);
	free(f);
}
W(BOOL, IsThreadAFiber, void) { return current() != NULL; }
