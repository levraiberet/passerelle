// Exceptions 32 bits : chaine SEH en fs:[0], deroulement, fautes materielles, gestionnaires de Microsoft
// (_except_handler3/4, exceptions C++ __CxxFrameHandler). La version 64 bits est dans seh.c.
#ifdef __i386__
#include "passe.h"
#include <setjmp.h>
#include <signal.h>
#include <ucontext.h>

typedef struct { uint32_t code, flags; void *record; void *address; uint32_t nparams; uint32_t params[15]; } Record;
typedef struct {
	uint32_t context_flags, dr[6];
	uint8_t fsave[112];
	uint32_t gs, fs, es, ds, edi, esi, ebx, edx, ecx, eax, ebp, eip, cs, eflags, esp, ss;
	uint8_t ext[512];
} Context;
_Static_assert(__builtin_offsetof(Context, eax) == 0xb0 && sizeof(Context) == 0x2cc, "CONTEXT x86");
typedef struct Reg { struct Reg *prev; void *handler; } Reg;
typedef struct { Record *r; Context *c; } Pointers;
#define UNWINDING 2
#define EXIT_UNWIND 4
#define END ((Reg *)-1)

static Reg *head(void) { Reg *r; __asm__ volatile("movl %%fs:0, %0" : "=r"(r)); return r; }
static void set_head(Reg *r) { __asm__ volatile("movl %0, %%fs:0" : : "r"(r) : "memory"); }

// Appels vers le code du programme : il ne preserve pas toujours ebx, esi, edi.
int call_handler(void *fn, Record *r, void *frame, Context *c, void *disp);
int call_ebp(void *fn, void *ebp);                              // filtre ou bloc « funclet » : eax en retour
__attribute__((noreturn)) void jump_ebp(void *to, void *ebp, void *esp); // esp nul : inchange
void call_this(void *fn, void *self);                           // destructeur (thiscall)
void call_this1(void *fn, void *self, void *arg);               // constructeur de copie
void call_this2(void *fn, void *self, void *arg, int whole);    // le meme, avec base virtuelle
__attribute__((noreturn)) void load_context(const Context *c);
__asm__(".text\n"
	"call_handler:\n pushl %ebp\n movl %esp,%ebp\n pushl %ebx\n pushl %esi\n pushl %edi\n"
	// maillon du systeme dans la chaine pendant l'appel : le code de Microsoft le raccroche apres un deroulement
	" pushl $nested_handler\n pushl %fs:0\n movl %esp,%fs:0\n andl $-16,%esp\n"
	" pushl 24(%ebp)\n pushl 20(%ebp)\n pushl 16(%ebp)\n pushl 12(%ebp)\n call *8(%ebp)\n movl -20(%ebp),%ecx\n movl %ecx,%fs:0\n leal -12(%ebp),%esp\n popl %edi\n popl %esi\n popl %ebx\n popl %ebp\n ret\n"
	"nested_handler:\n movl $1,%eax\n ret\n"
	"call_ebp:\n pushl %ebp\n pushl %ebx\n pushl %esi\n pushl %edi\n movl 20(%esp),%eax\n movl 24(%esp),%ebp\n call *%eax\n popl %edi\n popl %esi\n popl %ebx\n popl %ebp\n ret\n"
	"jump_ebp:\n movl 4(%esp),%eax\n movl 8(%esp),%ebp\n movl 12(%esp),%ecx\n testl %ecx,%ecx\n jz 1f\n movl %ecx,%esp\n1: jmp *%eax\n"
	"call_this:\n pushl %ebp\n movl %esp,%ebp\n pushl %ebx\n pushl %esi\n pushl %edi\n movl 12(%ebp),%ecx\n call *8(%ebp)\n leal -12(%ebp),%esp\n popl %edi\n popl %esi\n popl %ebx\n popl %ebp\n ret\n"
	"call_this1:\n pushl %ebp\n movl %esp,%ebp\n pushl %ebx\n pushl %esi\n pushl %edi\n pushl 16(%ebp)\n movl 12(%ebp),%ecx\n call *8(%ebp)\n leal -12(%ebp),%esp\n popl %edi\n popl %esi\n popl %ebx\n popl %ebp\n ret\n"
	"call_this2:\n pushl %ebp\n movl %esp,%ebp\n pushl %ebx\n pushl %esi\n pushl %edi\n pushl 20(%ebp)\n pushl 16(%ebp)\n movl 12(%ebp),%ecx\n call *8(%ebp)\n leal -12(%ebp),%esp\n popl %edi\n popl %esi\n popl %ebx\n popl %ebp\n ret\n"
	"load_context:\n movl 4(%esp),%ecx\n movl 0x9c(%ecx),%edi\n movl 0xa0(%ecx),%esi\n movl 0xa4(%ecx),%ebx\n movl 0xb4(%ecx),%ebp\n"
	" movl 0xc4(%ecx),%eax\n subl $16,%eax\n movl 0xb8(%ecx),%edx\n movl %edx,12(%eax)\n movl 0xc0(%ecx),%edx\n movl %edx,8(%eax)\n movl 0xac(%ecx),%edx\n movl %edx,4(%eax)\n movl 0xb0(%ecx),%edx\n movl %edx,(%eax)\n"
	" movl 0xa8(%ecx),%edx\n movl %eax,%esp\n popl %eax\n popl %ecx\n popfl\n ret\n");
static __thread Context parked; // la cible peut recouvrir la copie de l'appelant
static __attribute__((noreturn)) void restore_context(const Context *c) { parked = *c; load_context(&parked); }

static long (WINAPI *top_filter)(Pointers *);
static long (WINAPI *vectored[16])(Pointers *);

static void unhandled(Record *rec, Context *ctx) {
	if (top_filter) {
		Pointers p = {rec, ctx};
		if (top_filter(&p) == -1) restore_context(ctx);
	}
	Module *m = module_at((void *)ctx->eip);
	char msg[400];
	const char *what = rec->code == 0xc0000005 ? "acces memoire interdit" : rec->code == 0xc0000094 ? "division par zero" : rec->code == 0xe06d7363 ? "exception C++ non rattrapee" : "erreur du programme";
	int n = snprintf(msg, sizeof msg, "%s (code 0x%08X) a %s+0x%x", what, rec->code, m ? m->name : "?", (unsigned)(ctx->eip - (m ? (uint32_t)m->base : 0)));
	if (rec->code == 0xc0000005 && rec->nparams > 1) snprintf(msg + n, sizeof msg - n, ", adresse 0x%x", rec->params[1]);
	char texte[600];
	bool dit = rec->nparams > 1 && delphi_message(rec->code, rec->params[1], texte, sizeof texte);
	if (dit) { char tout[1100]; snprintf(tout, sizeof tout, "%s\n%s", texte, msg); message_fatal("Le programme s'est arrete", tout); }
	else message_fatal("Le programme s'est arrete", msg);
	w_ExitProcess(rec->code);
}
static void dispatch(Record *rec, Context *ctx) {
	Pointers p = {rec, ctx};
	for (int i = 0; i < 16; i++) if (vectored[i] && vectored[i](&p) == -1) restore_context(ctx);
	int n = 0;
	for (Reg *r = head(); r && r != END && n < 4096; r = r->prev, n++) {
		void *disp = NULL;
		if (call_handler(r->handler, rec, r, ctx, &disp) == 0) { if (rec->flags & 1) break; restore_context(ctx); }
	}
	unhandled(rec, ctx);
}
static void unwind(Reg *target, Record *rec) {
	Record local = {0xc0000027, 0, 0, 0, 0, {0}};
	if (!rec) rec = &local;
	rec->flags |= UNWINDING | (target ? 0 : EXIT_UNWIND);
	Context ctx = {.context_flags = 0x10007};
	for (int n = 0; n < 4096; n++) {
		Reg *r = head();
		if (!r || r == END || r == target) break;
		void *disp = NULL;
		call_handler(r->handler, rec, r, &ctx, &disp);
		set_head(r->prev);
	}
}
W(void, RtlUnwind, Reg *target, void *ip, Record *rec, void *value) { (void)ip; (void)value; unwind(target, rec); }

// RaiseException : le contexte de l'appelant est capture pour pouvoir « continuer l'execution ».
__attribute__((used, noreturn, force_align_arg_pointer)) void raise32(uint32_t *f, const uint32_t *regs) {
	Record rec = {f[2], f[3] & 1, 0, (void *)f[1], 0, {0}};
	if (f[5]) { rec.nparams = f[4] > 15 ? 15 : f[4]; memcpy(rec.params, (void *)f[5], rec.nparams * 4); }
	Context c = {.context_flags = 0x10007, .edi = regs[0], .esi = regs[1], .ebx = regs[4], .edx = regs[5], .ecx = regs[6], .eax = regs[7], .eflags = regs[8], .ebp = f[0], .eip = f[1], .esp = (uint32_t)(f + 6)};
	dispatch(&rec, &c);
	abort();
}
__asm__(".globl w_RaiseException\nw_RaiseException:\n pushl %ebp\n movl %esp,%ebp\n pushfl\n pushal\n movl %esp,%eax\n subl $8,%esp\n pushl %eax\n pushl %ebp\n cld\n call raise32\n ud2\n");
extern void w_RaiseException(void);
EXPORT("RaiseException", w_RaiseException)

W(void *, SetUnhandledExceptionFilter, void *f) { void *o = (void *)top_filter; top_filter = f; return o; }
W(long, UnhandledExceptionFilter, Pointers *p) { (void)p; return 0; }
W(void *, AddVectoredExceptionHandler, uint32_t first, void *f) {
	(void)first;
	for (int i = 0; i < 16; i++) if (!vectored[i]) { vectored[i] = f; return &vectored[i]; }
	return NULL;
}
W(uint32_t, RemoveVectoredExceptionHandler, void *h) { for (int i = 0; i < 16; i++) if (h == &vectored[i]) { vectored[i] = 0; return 1; } return 0; }
W(void *, AddVectoredContinueHandler, uint32_t first, void *f) { (void)first; return f; }
W(void, RtlCaptureContext, Context *c) {
	memset(c, 0, sizeof *c);
	c->context_flags = 0x10007;
	c->eip = (uint32_t)__builtin_return_address(0);
	c->ebp = *(uint32_t *)__builtin_frame_address(0);
}
W(void, RtlRestoreContext, Context *c, Record *r) { (void)r; restore_context(c); }

// --- __try/__except de Microsoft ------------------------------------------------------------------
typedef struct { int enclosing; void *filter, *handler; } Scope;
typedef struct { Reg reg; const Scope *table; int level; } Frame3; // ebp = adresse du cadre + 16
static void local_unwind(Frame3 *f, const Scope *t, int stop, int top) {
	for (int n = 0; f->level != stop && f->level != top && n < 256; n++) {
		const Scope *e = &t[f->level];
		f->level = e->enclosing;
		if (!e->filter) call_ebp(e->handler, &f->level + 1);
	}
}
static int scopes(Record *rec, Frame3 *f, Context *ctx, const Scope *t, int top) {
	void *ebp = &f->level + 1;
	if (rec->flags & (UNWINDING | EXIT_UNWIND)) { local_unwind(f, t, top, top); return 1; }
	Pointers p = {rec, ctx};
	((Pointers **)f)[-1] = &p; // GetExceptionInformation
	int n = 0;
	for (int level = f->level; level != top && n < 256; n++) {
		const Scope *e = &t[level];
		if (e->filter) {
			int v = call_ebp(e->filter, ebp);
			if (v < 0) return 0;
			if (v > 0) {
				unwind(&f->reg, rec);
				rec->flags &= ~(UNWINDING | EXIT_UNWIND);
				local_unwind(f, t, level, top);
				f->level = e->enclosing;
				set_head(&f->reg);
				jump_ebp(e->handler, ebp, NULL);
			}
		}
		level = e->enclosing;
	}
	return 1;
}
static CRTAPI int except3(Record *rec, Frame3 *f, Context *ctx, void *disp) { (void)disp; return scopes(rec, f, ctx, f->table, -1); }
EXPORT("_except_handler3", except3)
static CRTAPI int except4(const uint32_t *cookie, void *check, Record *rec, Frame3 *f, Context *ctx, void *disp) {
	(void)check; (void)disp;
	const uint32_t *t = (const uint32_t *)((uint32_t)f->table ^ *cookie);
	return scopes(rec, f, ctx, (const Scope *)(t + 4), -2);
}
EXPORT("_except_handler4_common", except4)

// --- exceptions C++ de Microsoft -------------------------------------------------------------------
#define CXX_CODE 0xe06d7363
typedef struct { int to; void *action; } Unwind;
typedef struct { uint32_t adjectives; const char *type; int disp; void *handler; } Catch; // type : TypeDescriptor
typedef struct { int low, high, catch_high, ncatch; const Catch *catches; } Try;
typedef struct { uint32_t magic; int nstate; const Unwind *unwind; uint32_t ntry; const Try *tries; } Func;
typedef struct { uint32_t properties; const char *type; int mdisp, pdisp, vdisp; uint32_t size; void *copy; } Catchable;
typedef struct { uint32_t attributes; void *destroy, *forward; const struct { int n; const Catchable *t[]; } *types; } Throw;
typedef struct { Reg reg; int state; } FrameC; // ebp = adresse du cadre + 12
static __thread Record current; // pour « throw; »
__thread int cxx_vol; // exceptions lancees et pas encore attrapees (std::uncaught_exceptions)
void msvcp_libere(void *obj); // msvcp_err.c : objet lance par la bibliotheque C++
bool cxx_courante(uint32_t *code, uint32_t *n, uintptr_t p[4]) { // std::current_exception (msvcp_err.c)
	if (current.code != CXX_CODE) return false;
	*code = current.code; *n = current.nparams > 4 ? 4 : current.nparams;
	for (uint32_t i = 0; i < *n; i++) p[i] = current.params[i];
	return true;
}
static void (CRTAPI *cxx_term)(void);
static CRTAPI void c_terminate(void) {
	if (cxx_term) cxx_term();
	message_fatal("Le programme s'est arrete", "exception C++ non rattrapee (terminate)");
	w_ExitProcess(3);
}
static CRTAPI void *c_set_terminate(void *f) { void *o = (void *)cxx_term; cxx_term = (void (CRTAPI *)(void))f; return o; }
static CRTAPI void *c_get_terminate(void) { return (void *)cxx_term; }
static __thread void *cur_ptr[2];
static CRTAPI void **c_current_exception(void) { cur_ptr[0] = current.code ? &current : NULL; return &cur_ptr[0]; }
static CRTAPI void **c_current_context(void) { cur_ptr[1] = NULL; return &cur_ptr[1]; }
static CRTAPI int c_uncaught(void) { return cxx_vol; }
EXPORT("?terminate@@YAXXZ", c_terminate)
EXPORT("terminate", c_terminate)
EXPORT("__std_terminate", c_terminate)
EXPORT("set_terminate", c_set_terminate)
EXPORT("?set_terminate@@YAP6AXXZP6AXXZ@Z", c_set_terminate)
EXPORT("_get_terminate", c_get_terminate)
EXPORT("__current_exception", c_current_exception)
EXPORT("__current_exception_context", c_current_context)
EXPORT("__uncaught_exceptions", c_uncaught)
EXPORT("__uncaught_exception", c_uncaught)

// cxx_essai(fn, arg) : appelle fn(arg) ; rend 1 si elle a lance une exception C++ (retenue par msvcp_err.c).
void msvcp_retenir(uint32_t code, uint32_t n, const uintptr_t *p);
typedef struct { Reg reg; jmp_buf jb; } Essai;
static WINAPI int essai_handler(Record *rec, Essai *f, void *ctx, void *d) {
	if (rec->flags & (UNWINDING | EXIT_UNWIND) || rec->code != CXX_CODE || rec->nparams < 3) return 1;
	uintptr_t p[4] = {rec->params[0], rec->params[1], rec->params[2], 0};
	msvcp_retenir(rec->code, 3, p);
	if (cxx_vol > 0) cxx_vol--;
	unwind(&f->reg, rec);
	set_head(&f->reg);
	longjmp(f->jb, 1);
}
int cxx_essai(void (*fn)(void *), void *arg) {
	Essai f;
	f.reg.handler = (void *)essai_handler;
	f.reg.prev = head();
	if (setjmp(f.jb)) { set_head(f.reg.prev); return 1; }
	set_head(&f.reg);
	fn(arg);
	set_head(f.reg.prev);
	return 0;
}

static void cxx_unwind(FrameC *f, const Func *fn, int stop) {
	for (int n = 0; f->state != stop && f->state >= 0 && f->state < fn->nstate && n < 1024; n++) {
		const Unwind *u = &fn->unwind[f->state];
		f->state = u->to;
		if (u->action) call_ebp(u->action, &f->state + 1);
	}
}
static void *adjust(void *obj, const Catchable *c) { // vers la classe de base attendue
	char *p = obj, *r = p + c->mdisp;
	if (c->pdisp >= 0) { r += c->pdisp; r += *(int *)(*(char **)(p + c->pdisp) + c->vdisp); }
	return r;
}
static bool accepts(const Catch *c, const Throw *th, const Catchable *k) {
	if (strcmp(c->type + 8, k->type + 8)) return false;
	return !(k->properties & 2 && !(c->adjectives & 8)) && !(th->attributes & 1 && !(c->adjectives & 1)) && !(th->attributes & 2 && !(c->adjectives & 2));
}
static void caught(Record *rec, FrameC *f, const Func *fn, const Try *t, const Catch *c, const Catchable *ct) {
	void *obj = (void *)rec->params[1];
	const Throw *th = (const Throw *)rec->params[2];
	unwind(&f->reg, rec);
	rec->flags &= ~(UNWINDING | EXIT_UNWIND);
	set_head(&f->reg);
	cxx_unwind(f, fn, t->low);
	void *ebp = &f->state + 1;
	if (ct && c->type && c->type[8] && c->disp) { // copie de l'objet dans la variable du « catch »
		void **var = (void **)((char *)ebp + c->disp);
		if (c->adjectives & 8) *var = adjust(obj, ct);
		else if (ct->properties & 1) { memmove(var, obj, ct->size); if (ct->size == 4 && *var) *var = adjust(*var, ct); }
		else if (!ct->copy) memmove(var, adjust(obj, ct), ct->size);
		else if (ct->properties & 4) call_this2(ct->copy, var, adjust(obj, ct), 1); // base virtuelle : le constructeur la construit aussi
		else call_this1(ct->copy, var, adjust(obj, ct));
	}
	f->state = t->high + 1;
	Record outer = current;
	current = *rec;
	void *esp = ((void **)f)[-1]; // un « catch » imbrique y note le sien
	if (cxx_vol > 0) cxx_vol--;
	void *next = (void *)call_ebp(c->handler, ebp);
	((void **)f)[-1] = esp;
	current = outer;
	if (obj && th && th->destroy) call_this(th->destroy, obj);
	msvcp_libere(obj);
	jump_ebp(next, ebp, esp);
}
__attribute__((used, force_align_arg_pointer)) int cxx_handler(const Func *fn, Record *rec, FrameC *f) {
	if (rec->flags & (UNWINDING | EXIT_UNWIND)) { cxx_unwind(f, fn, -1); return 1; }
	if (rec->code != CXX_CODE || rec->nparams < 3) return 1;
	Record real = *rec;
	if (!real.params[1] && !real.params[2]) { if (current.code != CXX_CODE) return 1; real = current; real.flags = 0; }
	const Throw *th = (const Throw *)real.params[2];
	if (!th) return 1;
	for (uint32_t i = 0; i < fn->ntry; i++) {
		const Try *t = &fn->tries[i];
		if (f->state < t->low || f->state > t->high) continue;
		for (int k = 0; k < t->ncatch; k++) {
			const Catch *c = &t->catches[k];
			if (!c->type || !c->type[8]) caught(&real, f, fn, t, c, NULL); // catch (...)
			for (int j = 0; j < th->types->n; j++) if (accepts(c, th, th->types->t[j])) caught(&real, f, fn, t, c, th->types->t[j]);
		}
	}
	return 1;
}
__asm__(".globl cxx_frame\ncxx_frame:\n pushl %ebp\n movl %esp,%ebp\n pushl %ebx\n pushl %esi\n pushl %edi\n cld\n andl $-16,%esp\n subl $4,%esp\n pushl 12(%ebp)\n pushl 8(%ebp)\n pushl %eax\n call cxx_handler\n leal -12(%ebp),%esp\n popl %edi\n popl %esi\n popl %ebx\n popl %ebp\n ret\n");
extern void cxx_frame(void);
EXPORT("__CxxFrameHandler", cxx_frame)
EXPORT("__CxxFrameHandler3", cxx_frame)
__attribute__((used, force_align_arg_pointer)) static WINAPI void cxx_throw(void *obj, void *info) {
	uint32_t a[3] = {0x19930520, (uint32_t)obj, (uint32_t)info};
	cxx_vol++;
	void (WINAPI *raise)(uint32_t, uint32_t, uint32_t, const uint32_t *) = (void *)w_RaiseException;
	raise(CXX_CODE, 1, 3, a);
}
EXPORT("_CxxThrowException", cxx_throw)

// --- fautes materielles ---------------------------------------------------------------------------
static __attribute__((noreturn)) void fault_entry(Record *rec, Context *ctx) { dispatch(rec, ctx); abort(); }
static void on_signal(int sig, siginfo_t *si, void *uc_) {
	ucontext_t *uc = uc_;
	greg_t *g = uc->uc_mcontext.gregs;
	uint32_t pc = g[REG_EIP], sp = g[REG_ESP];
	if (sig == SIGSEGV && (uintptr_t)si->si_addr >> 12 == 0x7ffe0 && shared_page()) return;
	extern char __executable_start[], _end[];
	if (!module_at((void *)pc) && (char *)pc >= __executable_start && (char *)pc < _end) {
		char m[160];
		int n = snprintf(m, sizeof m, "passerelle : faute dans la passerelle (signal %d, pc %x, adresse %p)\n", sig, pc, si->si_addr);
		if (write(2, m, n) < 0) {}
		if (getenv("PASSERELLE_DEBUG")) { // adresses de retour probables, a passer a addr2line
			extern char etext[];
			for (uint32_t *q = (uint32_t *)sp, i = 0; i < 400; i++, q++) if (*q > 0x8049000 && *q < (uint32_t)etext) { n = snprintf(m, sizeof m, "pile %x\n", *q); if (write(2, m, n) < 0) {} }
		}
		_exit(139);
	}
	if (getenv("PASSERELLE_DEBUG")) {
		char m[200];
		uint32_t ret = !pc && sp ? *(uint32_t *)sp : 0;
		Module *x = module_at((void *)(pc ? pc : ret));
		int n = snprintf(m, sizeof m, "faute : signal %d pc %x (retour %x) %s+%x adresse %p\n", sig, pc, ret, x ? x->name : "?", (pc ? pc : ret) - (x ? (uint32_t)x->base : 0), si->si_addr);
		if (write(2, m, n) < 0) {}
		for (int i = -10; sp && i < 10; i++) { n = snprintf(m, sizeof m, "  [%d] %x\n", i, ((uint32_t *)sp)[i]); if (write(2, m, n) < 0) {} }
		n = snprintf(m, sizeof m, "  eax %x ebx %x esi %x edi %x ebp %x\n", (unsigned)g[REG_EAX], (unsigned)g[REG_EBX], (unsigned)g[REG_ESI], (unsigned)g[REG_EDI], (unsigned)g[REG_EBP]);
		if (write(2, m, n) < 0) {}
		for (int i = 0, k = 0; sp && i < 300 && k < 12; i++) { // adresses de modules encore sur la pile
			uint32_t v = ((uint32_t *)sp)[i];
			Module *y = module_at((void *)v);
			if (!y) continue;
			n = snprintf(m, sizeof m, "  pile %s+%x\n", y->name, v - (uint32_t)y->base);
			if (write(2, m, n) < 0) {}
			k++;
		}
	}
	Context *c = (Context *)((sp - 64 - sizeof(Context)) & ~63u);
	Record *r = (Record *)(((uint32_t)c - sizeof(Record)) & ~63u);
	memset(c, 0, sizeof *c);
	memset(r, 0, sizeof *r);
	c->context_flags = 0x10007;
	c->edi = g[REG_EDI]; c->esi = g[REG_ESI]; c->ebx = g[REG_EBX]; c->edx = g[REG_EDX]; c->ecx = g[REG_ECX]; c->eax = g[REG_EAX]; c->ebp = g[REG_EBP];
	c->eip = pc; c->esp = sp; c->eflags = g[REG_EFL];
	r->address = (void *)pc;
	switch (sig) {
	case SIGFPE: r->code = 0xc0000094; break;
	case SIGILL: r->code = 0xc000001d; break;
	case SIGTRAP: r->code = 0x80000003; c->eip = pc - 1; r->address = (void *)(pc - 1); break;
	default:
		r->code = 0xc0000005; r->nparams = 2;
		r->params[0] = g[REG_ERR] & 16 ? 8 : g[REG_ERR] & 2 ? 1 : 0;
		r->params[1] = (uint32_t)si->si_addr;
	}
	uint32_t *top = (uint32_t *)((((uint32_t)r - 64) & ~15u) - 4); // cdecl : arguments au-dessus d'une adresse de retour
	top[0] = 0; top[1] = (uint32_t)r; top[2] = (uint32_t)c;
	g[REG_EIP] = (greg_t)fault_entry;
	g[REG_ESP] = (greg_t)top;
	g[REG_EFL] &= ~0x400;
}
void seh_thread_init(void) {
	stack_t s = {.ss_sp = malloc(65536), .ss_size = 65536};
	sigaltstack(&s, NULL);
}
void seh_init(void) {
	struct sigaction a = {.sa_sigaction = on_signal, .sa_flags = SA_SIGINFO | SA_ONSTACK | SA_NODEFER};
	static const int sig[] = {SIGSEGV, SIGBUS, SIGFPE, SIGILL, SIGTRAP};
	for (int i = 0; i < 5; i++) sigaction(sig[i], &a, NULL);
	signal(SIGPIPE, SIG_IGN);
}
#endif
