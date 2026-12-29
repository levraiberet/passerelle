// Exceptions structurees x64 : .pdata, derouleur, distribution, et fautes materielles (signaux).
// Assez pour SEH (__try/__except/__finally) et les exceptions C++ (MinGW et MSVC statique).
#ifdef __x86_64__
#include "passe.h"
#include <signal.h>
#include <stddef.h>
#include <time.h>
#include <ucontext.h>

typedef struct { uint32_t code, flags; void *record; void *address; uint32_t nparams, pad; uint64_t params[15]; } Record;
typedef struct __attribute__((aligned(16))) {
	uint64_t home[6];
	uint32_t context_flags, mxcsr;
	uint16_t seg[6];
	uint32_t eflags;
	uint64_t dr[6];
	uint64_t r[16]; // rax rcx rdx rbx rsp rbp rsi rdi r8..r15
	uint64_t rip;
	uint8_t flt[512]; // FXSAVE : xmm0 a l'octet 160
	uint8_t vec[0x4d0 - 0x100 - 512];
} Context;
_Static_assert(offsetof(Context, rip) == 0xf8 && offsetof(Context, r) == 0x78 && sizeof(Context) == 0x4d0, "CONTEXT");
enum { RSP = 4, RBP = 5 };
typedef struct { uint32_t begin, end, unwind; } RFunc;
typedef struct { uint64_t control_pc, image_base; RFunc *func; uint64_t frame, target_ip; Context *ctx; void *handler, *data, *history; uint32_t scope, fill; } Dispatch;
typedef WINAPI int Handler(Record *, uint64_t, Context *, Dispatch *);
#define UNWINDING 2
#define EXIT_UNWIND 4
#define TARGET_UNWIND 0x20

// --- tables de fonctions ---------------------------------------------------------
static struct { RFunc *t; uint32_t n; uint64_t base; } dyn[64]; // RtlAddFunctionTable (code engendre)
static int ndyn;
static RFunc *find(RFunc *t, uint32_t n, uint32_t rel) {
	int lo = 0, hi = (int)n - 1;
	while (lo <= hi) {
		int m = (lo + hi) / 2;
		if (rel < t[m].begin) hi = m - 1;
		else if (rel >= t[m].end) lo = m + 1;
		else return &t[m];
	}
	return NULL;
}
W(RFunc *, RtlLookupFunctionEntry, uint64_t pc, uint64_t *base, void *history) {
	(void)history;
	Module *m = module_at((void *)pc);
	if (m) {
		if (base) *base = (uint64_t)m->base;
		RFunc *t = m->dir[3].va ? rva(m, m->dir[3].va, m->dir[3].size) : NULL;
		return t ? find(t, m->dir[3].size / 12, pc - (uint64_t)m->base) : NULL;
	}
	for (int i = 0; i < ndyn; i++) {
		RFunc *f = find(dyn[i].t, dyn[i].n, pc - dyn[i].base);
		if (f) { if (base) *base = dyn[i].base; return f; }
	}
	return NULL;
}
W(uint8_t, RtlAddFunctionTable, RFunc *t, uint32_t n, uint64_t base) {
	if (ndyn == 64) return 0;
	dyn[ndyn].t = t; dyn[ndyn].n = n; dyn[ndyn++].base = base;
	return 1;
}
W(uint8_t, RtlDeleteFunctionTable, RFunc *t) {
	for (int i = 0; i < ndyn; i++) if (dyn[i].t == t) { dyn[i] = dyn[--ndyn]; return 1; }
	return 0;
}
W(void *, RtlPcToFileHeader, void *pc, void **base) { Module *m = module_at(pc); return *base = m ? m->base : NULL; }

// --- derouleur ------------------------------------------------------------------
static uint64_t rd(uint64_t a) { return *(uint64_t *)a; }
// Defait le prologue de la fonction. Renvoie le gestionnaire si ses drapeaux correspondent.
static Handler *unwind_one(int type, uint64_t base, uint64_t pc, RFunc *f, Context *c, void **data, uint64_t *frame) {
	Handler *h = NULL;
	uint32_t off = pc - base - f->begin;
	const uint8_t *u = (const uint8_t *)(base + (f->unwind & ~1u));
	bool machframe = false, first = true;
	for (int chain = 0; chain < 32; chain++) {
		int flags = u[0] >> 3, prolog = u[1], n = u[2], freg = u[3] & 15, fofs = u[3] >> 4;
		const uint16_t *code = (const uint16_t *)(u + 4);
		bool in_prolog = first && off < (uint32_t)prolog;
		bool fp_set = freg != 0;
		if (fp_set && in_prolog) { // le registre de cadre n'est valable qu'apres SET_FPREG
			fp_set = false;
			for (int i = 0; i < n; i++) if ((code[i] >> 8 & 15) == 3 && (code[i] & 0xff) <= off) fp_set = true;
		}
		uint64_t est = fp_set ? c->r[freg] - fofs * 16 : c->r[RSP];
		if (first && frame) *frame = est;
		for (int i = 0; i < n;) {
			int at = code[i] & 0xff, op = code[i] >> 8 & 15, info = code[i] >> 12;
			int slots = op == 1 ? (info ? 3 : 2) : op == 4 || op == 8 || op == 6 ? 2 : op == 5 || op == 9 || op == 7 ? 3 : 1;
			if (in_prolog && (uint32_t)at > off) { i += slots; continue; }
			switch (op) {
			case 0: c->r[info] = rd(c->r[RSP]); c->r[RSP] += 8; break;
			case 1: c->r[RSP] += info ? (uint32_t)code[i + 1] | (uint32_t)code[i + 2] << 16 : code[i + 1] * 8u; break;
			case 2: c->r[RSP] += info * 8 + 8; break;
			case 3: c->r[RSP] = c->r[freg] - fofs * 16; break;
			case 4: c->r[info] = rd(est + code[i + 1] * 8u); break;
			case 5: c->r[info] = rd(est + ((uint32_t)code[i + 1] | (uint32_t)code[i + 2] << 16)); break;
			case 8: memcpy(c->flt + 160 + 16 * info, (void *)(est + code[i + 1] * 16u), 16); break;
			case 9: memcpy(c->flt + 160 + 16 * info, (void *)(est + ((uint32_t)code[i + 1] | (uint32_t)code[i + 2] << 16)), 16); break;
			case 10: c->r[RSP] += info * 8; c->rip = rd(c->r[RSP]); c->r[RSP] = rd(c->r[RSP] + 24); machframe = true; break;
			}
			i += slots;
		}
		const uint8_t *after = u + 4 + ((n + 1) & ~1) * 2;
		if (flags & 4) { // suite dans une autre entree
			const RFunc *next = (const RFunc *)after;
			u = (const uint8_t *)(base + (next->unwind & ~1u));
			first = false;
			continue;
		}
		if (flags & type && !in_prolog) {
			h = (Handler *)(base + *(const uint32_t *)after);
			if (data) *data = (void *)(after + 4);
		}
		break;
	}
	if (!machframe) { c->rip = rd(c->r[RSP]); c->r[RSP] += 8; }
	return h;
}
W(Handler *, RtlVirtualUnwind, uint32_t type, uint64_t base, uint64_t pc, RFunc *f, Context *c, void **data, uint64_t *frame, void *ptrs) {
	(void)ptrs;
	return unwind_one(type, base, pc, f, c, data, frame);
}

// --- capture et reprise d'un contexte ----------------------------------------------
__asm__(".text\n.p2align 4\n.globl w_RtlCaptureContext\nw_RtlCaptureContext:\n"
	"pushfq\n movq %rax,0x78(%rcx)\n popq %rax\n movl %eax,0x44(%rcx)\n"
	"movq %rcx,0x80(%rcx)\n movq %rdx,0x88(%rcx)\n movq %rbx,0x90(%rcx)\n movq %rbp,0xa0(%rcx)\n movq %rsi,0xa8(%rcx)\n movq %rdi,0xb0(%rcx)\n"
	"movq %r8,0xb8(%rcx)\n movq %r9,0xc0(%rcx)\n movq %r10,0xc8(%rcx)\n movq %r11,0xd0(%rcx)\n movq %r12,0xd8(%rcx)\n movq %r13,0xe0(%rcx)\n movq %r14,0xe8(%rcx)\n movq %r15,0xf0(%rcx)\n"
	"leaq 8(%rsp),%rax\n movq %rax,0x98(%rcx)\n movq (%rsp),%rax\n movq %rax,0xf8(%rcx)\n"
	"stmxcsr 0x34(%rcx)\n fxsave 0x100(%rcx)\n movl $0x10000f,0x30(%rcx)\n movq 0x78(%rcx),%rax\n ret\n"
	// restaure(rcx) : les trois derniers registres passent par la pile visee
	".p2align 4\n.globl restore_context\nrestore_context:\n"
	"fxrstor 0x100(%rcx)\n ldmxcsr 0x34(%rcx)\n movq 0x98(%rcx),%rax\n subq $24,%rax\n"
	"movq 0x90(%rcx),%rbx\n movq 0xa0(%rcx),%rbp\n movq 0xa8(%rcx),%rsi\n movq 0xb0(%rcx),%rdi\n"
	"movq 0xb8(%rcx),%r8\n movq 0xc0(%rcx),%r9\n movq 0xc8(%rcx),%r10\n movq 0xd0(%rcx),%r11\n movq 0xd8(%rcx),%r12\n movq 0xe0(%rcx),%r13\n movq 0xe8(%rcx),%r14\n movq 0xf0(%rcx),%r15\n"
	"movq 0x78(%rcx),%rdx\n movq %rdx,(%rax)\n movq 0x80(%rcx),%rdx\n movq %rdx,8(%rax)\n movq 0xf8(%rcx),%rdx\n movq %rdx,16(%rax)\n"
	"movq 0x88(%rcx),%rdx\n movq %rax,%rsp\n popq %rax\n popq %rcx\n ret\n"
	// RaiseException et RtlUnwindEx : capturent le contexte de l'appelant puis passent au C
	".p2align 4\n.globl w_RaiseException\nw_RaiseException:\n"
	"subq $0x528,%rsp\n movq %rcx,0x4f0(%rsp)\n movq %rdx,0x4f8(%rsp)\n movq %r8,0x500(%rsp)\n movq %r9,0x508(%rsp)\n"
	"leaq 0x20(%rsp),%rcx\n call w_RtlCaptureContext\n"
	"movq 0x528(%rsp),%rax\n movq %rax,0x118(%rsp)\n leaq 0x530(%rsp),%rax\n movq %rax,0xb8(%rsp)\n"
	"movl 0x4f0(%rsp),%ecx\n movl 0x4f8(%rsp),%edx\n movl 0x500(%rsp),%r8d\n movq 0x508(%rsp),%r9\n leaq 0x20(%rsp),%rax\n movq %rax,0x20(%rsp)\n"
	"leaq 0x20(%rsp),%rax\n subq $16,%rsp\n movq %rax,(%rsp)\n movq %rcx,%rdi\n movl %edx,%esi\n movl %r8d,%edx\n movq %r9,%rcx\n movq %rax,%r8\n call raise_c\n ud2\n"
	".p2align 4\n.globl w_RtlUnwindEx\nw_RtlUnwindEx:\n"
	"subq $0x528,%rsp\n movq %rcx,0x4f0(%rsp)\n movq %rdx,0x4f8(%rsp)\n movq %r8,0x500(%rsp)\n movq %r9,0x508(%rsp)\n"
	"leaq 0x20(%rsp),%rcx\n call w_RtlCaptureContext\n"
	"movq 0x528(%rsp),%rax\n movq %rax,0x118(%rsp)\n leaq 0x530(%rsp),%rax\n movq %rax,0xb8(%rsp)\n"
	"movq 0x4f0(%rsp),%rdi\n movq 0x4f8(%rsp),%rsi\n movq 0x500(%rsp),%rdx\n movq 0x508(%rsp),%rcx\n leaq 0x20(%rsp),%r8\n call unwind_c\n ud2\n");
extern void WINAPI w_RtlCaptureContext(Context *);
extern void WINAPI __attribute__((noreturn)) restore_context(Context *);
extern void w_RaiseException(void), w_RtlUnwindEx(void);
EXPORT("RtlCaptureContext", w_RtlCaptureContext)
EXPORT("RaiseException", w_RaiseException)
EXPORT("RtlUnwindEx", w_RtlUnwindEx)
EXPORT("RtlUnwind", w_RtlUnwindEx)

// --- distribution ----------------------------------------------------------------
// Pendant qu'un gestionnaire s'execute, nos cadres sont sur la pile : le derouleur les saute
// en repartant du contexte de l'exception (comme le fait la machine-frame de ntdll).
static __thread struct { uintptr_t host; Context *ctx; } active[24];
static __thread int nactive;
static long (WINAPI *top_filter)(void *);
static long (WINAPI *vectored[16])(void *);

// cxx_essai(fn, arg) : appelle fn(arg) ; rend 1 si elle a lance une exception C++ (retenue par msvcp_err.c).
__asm__(".text\n.p2align 4\n.globl cxx_essai\ncxx_essai:\n .cfi_startproc\n subq $8,%rsp\n .cfi_adjust_cfa_offset 8\n"
	"movq %rdi,%rax\n movq %rsi,%rdi\n call *%rax\n.globl cxx_essai_retour\ncxx_essai_retour:\n xorl %eax,%eax\n"
	".globl cxx_essai_prise\ncxx_essai_prise:\n addq $8,%rsp\n .cfi_adjust_cfa_offset -8\n ret\n .cfi_endproc\n");
extern void cxx_essai_retour(void), cxx_essai_prise(void);
static WINAPI int essai_handler(Record *rec, uint64_t frame, Context *ctx, Dispatch *d);
#include "cfi.h"
static bool walkable(uint64_t pc) { uint64_t b; return module_at((void *)pc) || w_RtlLookupFunctionEntry(pc, &b, 0); }
// Passe au cadre appelant ; renvoie le gestionnaire du cadre quitte. Faux quand la pile PE est finie.
static bool step(int type, bool *top, Context *c, Context *next, uint64_t *frame, uint64_t *base, RFunc **func, void **data, Handler **h) {
	*h = NULL;
	extern char __executable_start[], etext[];
	if ((char *)c->rip > __executable_start && (char *)c->rip <= etext) { // un cadre a nous
		int i = nactive - 1;
		while (i >= 0 && active[i].host <= c->r[RSP]) i--;
		*next = *c;
		if (cfi_step(next) && next->r[RSP] > c->r[RSP] && (i < 0 || next->r[RSP] <= active[i].host)) {
			*frame = 0; *base = 0; *func = NULL; *top = false;
			if (c->rip == (uint64_t)cxx_essai_retour) { *frame = c->r[RSP]; *data = NULL; *h = essai_handler; }
			return true;
		}
		if (i < 0) return false;
		*next = *active[i].ctx; *frame = 0; *func = NULL; *top = true;
		return true;
	}
	if (!walkable(c->rip)) {
		for (int i = nactive - 1; i >= 0; i--)
			if (active[i].host > c->r[RSP]) { *next = *active[i].ctx; *frame = 0; *func = NULL; *top = true; return true; }
		return false;
	}
	*next = *c;
	*func = w_RtlLookupFunctionEntry(c->rip, base, 0);
	bool leaf = *top;
	*top = false;
	if (!*func) { // seule la fonction interrompue peut etre une feuille sans table
		if (!leaf) return false;
		*frame = c->r[RSP]; next->rip = rd(c->r[RSP]); next->r[RSP] += 8;
	}
	else *h = unwind_one(type, *base, c->rip, *func, next, data, frame);
	return next->r[RSP] > c->r[RSP];
}

static const char *code_name(uint32_t c) {
	switch (c) {
	case 0xc0000005: return "acces memoire interdit";
	case 0xc0000094: return "division par zero";
	case 0xc000001d: return "instruction invalide";
	case 0xc00000fd: return "pile saturee";
	case 0xe06d7363: return "exception C++ non rattrapee";
	case 0x20474343: return "exception C++ non rattrapee";
	default: return "erreur du programme";
	}
}
static void unhandled(Record *rec, Context *ctx) {
	if (top_filter) {
		struct { Record *r; Context *c; } p = {rec, ctx};
		if (top_filter(&p) == -1) restore_context(ctx);
	}
	Module *m = module_at((void *)ctx->rip);
	char msg[400];
	int n = snprintf(msg, sizeof msg, "%s (code 0x%08X) a %s+0x%llx", code_name(rec->code), rec->code, m ? m->name : "?", (unsigned long long)(ctx->rip - (m ? (uint64_t)m->base : 0)));
	if (rec->code == 0xc0000005 && rec->nparams > 1) snprintf(msg + n, sizeof msg - n, ", adresse 0x%llx", (unsigned long long)rec->params[1]);
	char texte[600];
	bool dit = rec->nparams > 1 && delphi_message(rec->code, rec->params[1], texte, sizeof texte);
	if (dit) { char tout[1100]; snprintf(tout, sizeof tout, "%s\n%s", texte, msg); message_fatal("Le programme s'est arrete", tout); }
	else message_fatal("Le programme s'est arrete", msg);
	w_ExitProcess(rec->code);
}
static void dispatch(Record *rec, Context *ctx) {
	struct { Record *r; Context *c; } ptrs = {rec, ctx};
	for (int i = 0; i < 16; i++) if (vectored[i] && vectored[i](&ptrs) == -1) restore_context(ctx);
	Context c = *ctx, next;
	bool top = true;
	while (nactive && active[nactive - 1].host <= (uintptr_t)&c) nactive--;
	if (nactive < 24) { active[nactive].host = (uintptr_t)&c; active[nactive++].ctx = ctx; }
	int depth = nactive;
	for (int i = 0; i < 4096; i++) {
		uint64_t frame, base = 0;
		RFunc *f;
		void *data = NULL;
		Handler *h;
		if (!step(1, &top, &c, &next, &frame, &base, &f, &data, &h)) break;
		if (h) {
			Dispatch d = {c.rip, base, f, frame, 0, &next, (void *)h, data, NULL, 0, 0};
			int r = h(rec, frame, ctx, &d);
			if (r == 0) { if (rec->flags & 1) break; nactive = depth - 1; restore_context(ctx); }
		}
		c = next;
	}
	unhandled(rec, ctx);
}
__attribute__((used, noreturn, force_align_arg_pointer)) void raise_c(uint32_t code, uint32_t flags, uint32_t n, const uint64_t *args, Context *ctx) {
	Record rec = {code, flags & 1, 0, (void *)ctx->rip, 0, 0, {0}};
	if (args) { rec.nparams = n > 15 ? 15 : n; memcpy(rec.params, args, rec.nparams * 8); }
	dispatch(&rec, ctx);
	abort();
}
static __attribute__((noreturn)) void unwind(uint64_t target, uint64_t ip, Record *rec, uint64_t ret, Context *start) {
	Record local = {0xc0000027, 0, 0, (void *)start->rip, 0, 0, {0}};
	if (!rec) rec = &local;
	rec->flags |= UNWINDING | (target ? 0 : EXIT_UNWIND);
	Context c = *start, next;
	bool top = true;
	for (int i = 0; i < 4096; i++) {
		uint64_t frame, base = 0;
		RFunc *f;
		void *data = NULL;
		Handler *h;
		if (!step(2, &top, &c, &next, &frame, &base, &f, &data, &h)) break;
		if (h) {
			if (frame == target) rec->flags |= TARGET_UNWIND;
			c.r[0] = ret;
			Dispatch d = {c.rip, base, f, frame, ip, &c, (void *)h, data, NULL, 0, 0};
			// un gestionnaire peut relancer un deroulement (collision) : il repartira de ce cadre
			Context cur = c;
			int depth = nactive;
			if (nactive < 24) { active[nactive].host = (uintptr_t)&cur; active[nactive++].ctx = &cur; }
			h(rec, frame, &c, &d);
			nactive = depth;
			rec->flags &= ~TARGET_UNWIND;
		}
		if (frame == target && frame) {
			c.r[0] = ret;
			c.rip = ip;
			while (nactive && active[nactive - 1].host < c.r[RSP]) nactive--;
			if (rec->code == 0x80000029 && rec->nparams) { // le « catch » de Visual C++ : il tourne ici, et dit ou reprendre
				int depth = nactive;
				if (nactive < 24) { active[nactive].host = (uintptr_t)&c; active[nactive++].ctx = &c; }
				c.rip = ((uint64_t (WINAPI *)(Record *))rec->params[0])(rec);
				nactive = depth;
			}
			restore_context(&c);
		}
		c = next;
	}
	fprintf(stderr, "passerelle : deroulement d'exception sans cadre cible\n");
	w_ExitProcess(rec->code);
	abort();
}
__attribute__((used, noreturn, force_align_arg_pointer)) void unwind_c(uint64_t target, uint64_t ip, Record *rec, uint64_t ret, Context *ctx) { unwind(target, ip, rec, ret, ctx); }

void msvcp_retenir(uint32_t code, uint32_t n, const uintptr_t *p); // msvcp_err.c
extern __thread int cxx_vol;
static WINAPI int essai_handler(Record *rec, uint64_t frame, Context *ctx, Dispatch *d) {
	if (rec->flags & (UNWINDING | EXIT_UNWIND) || rec->code != 0xe06d7363 || rec->nparams < 3) return 1;
	msvcp_retenir(rec->code, rec->nparams > 4 ? 4 : rec->nparams, (const uintptr_t *)rec->params);
	if (cxx_vol > 0) cxx_vol--;
	unwind(frame, (uint64_t)cxx_essai_prise, rec, 1, ctx);
}

// __try / __except / __finally des programmes compiles avec la table de portees de Microsoft.
typedef struct { uint32_t count; struct { uint32_t begin, end, handler, jump; } s[]; } Scopes;
W(int, __C_specific_handler, Record *rec, uint64_t frame, Context *ctx, Dispatch *d) {
	const Scopes *t = d->data;
	uint32_t pc = d->control_pc - d->image_base, target = d->target_ip - d->image_base;
	for (uint32_t i = d->scope; i < t->count; i++) {
		if (pc < t->s[i].begin || pc >= t->s[i].end) continue;
		if (rec->flags & (UNWINDING | EXIT_UNWIND)) {
			if (rec->flags & TARGET_UNWIND && target >= t->s[i].begin && target < t->s[i].end) break;
			if (t->s[i].jump) { if (rec->flags & TARGET_UNWIND && target == t->s[i].jump) break; continue; }
			d->scope = i + 1;
			((void (WINAPI *)(int, uint64_t))(d->image_base + t->s[i].handler))(1, frame); // __finally
		} else if (t->s[i].jump) {
			struct { Record *r; Context *c; } p = {rec, ctx};
			int v = 1;
			if (t->s[i].handler != 1) v = ((int (WINAPI *)(void *, uint64_t))(d->image_base + t->s[i].handler))(&p, frame);
			if (v < 0) return 0;
			if (v > 0) unwind(frame, d->image_base + t->s[i].jump, rec, rec->code, ctx);
		}
	}
	return 1;
}
W(void *, SetUnhandledExceptionFilter, void *f) { void *o = (void *)top_filter; top_filter = f; return o; }
W(long, UnhandledExceptionFilter, void *p) { (void)p; return 0; }
W(void *, AddVectoredExceptionHandler, uint32_t first, void *f) {
	(void)first;
	for (int i = 0; i < 16; i++) if (!vectored[i]) { vectored[i] = f; return &vectored[i]; }
	return NULL;
}
W(uint32_t, RemoveVectoredExceptionHandler, void *h) { for (int i = 0; i < 16; i++) if (h == &vectored[i]) { vectored[i] = 0; return 1; } return 0; }
W(void *, AddVectoredContinueHandler, uint32_t first, void *f) { (void)first; return f; }
W(void, RtlRestoreContext, Context *c, Record *r) { (void)r; restore_context(c); }

#include "cxx64.h"

// --- fautes materielles -----------------------------------------------------------
static __attribute__((noreturn)) void fault_entry(Record *rec, Context *ctx) { dispatch(rec, ctx); abort(); }
static void on_signal(int sig, siginfo_t *si, void *uc_) {
	ucontext_t *uc = uc_;
	greg_t *g = uc->uc_mcontext.gregs;
	uint64_t pc = g[REG_RIP], sp = g[REG_RSP];
	if (sig == SIGSEGV && (uintptr_t)si->si_addr >> 12 == 0x7ffe0 && shared_page()) return;
	bool ours = module_at((void *)pc) != NULL;
	if (!ours) { // code engendre par le programme : hors de notre binaire (0x400000) et de la libc statique
		extern char __executable_start[], _end[];
		ours = !((char *)pc >= __executable_start && (char *)pc < _end);
	}
	if (!ours) {
		char m[160];
		int n = snprintf(m, sizeof m, "passerelle : faute dans la passerelle (signal %d, pc %llx, adresse %p)\n", sig, (unsigned long long)pc, si->si_addr);
		if (write(2, m, n) < 0) {}
		if (getenv("PASSERELLE_DEBUG")) { // adresses de retour probables, a passer a addr2line
			extern char etext[];
			for (uint64_t *q = (uint64_t *)sp, i = 0; i < 600; i++, q++) if (*q > 0x401000 && *q < (uint64_t)etext) { n = snprintf(m, sizeof m, "pile %llx\n", (unsigned long long)*q); if (write(2, m, n) < 0) {} }
		}
		_exit(139);
	}
	if (getenv("PASSERELLE_DEBUG")) {
		char m[200];
		uint64_t ret = !pc && sp ? *(uint64_t *)sp : 0;
		Module *x = module_at((void *)(pc ? pc : ret));
		int n = snprintf(m, sizeof m, "faute : signal %d pc %llx (retour %llx) %s+%llx adresse %p\n", sig, (unsigned long long)pc, (unsigned long long)ret, x ? x->name : "?", (unsigned long long)((pc ? pc : ret) - (x ? (uint64_t)x->base : 0)), si->si_addr);
		if (write(2, m, n) < 0) {}
	}
	static const int regs[16] = {REG_RAX, REG_RCX, REG_RDX, REG_RBX, REG_RSP, REG_RBP, REG_RSI, REG_RDI, REG_R8, REG_R9, REG_R10, REG_R11, REG_R12, REG_R13, REG_R14, REG_R15};
	Context *c = (Context *)((sp - 256 - sizeof(Context)) & ~63ull);
	Record *r = (Record *)(((uintptr_t)c - sizeof(Record)) & ~63ull);
	memset(c, 0, sizeof *c);
	memset(r, 0, sizeof *r);
	for (int i = 0; i < 16; i++) c->r[i] = g[regs[i]];
	c->rip = pc;
	c->eflags = g[REG_EFL];
	c->context_flags = 0x10000f;
	if (uc->uc_mcontext.fpregs) { memcpy(c->flt, uc->uc_mcontext.fpregs, 512); c->mxcsr = uc->uc_mcontext.fpregs->mxcsr; }
	r->address = (void *)pc;
	switch (sig) {
	case SIGFPE: r->code = 0xc0000094; break;
	case SIGILL: r->code = 0xc000001d; break;
	case SIGTRAP: r->code = 0x80000003; c->rip = pc - 1; r->address = (void *)(pc - 1); break;
	default:
		r->code = 0xc0000005; r->nparams = 2;
		r->params[0] = g[REG_ERR] & 16 ? 8 : g[REG_ERR] & 2 ? 1 : 0;
		r->params[1] = (uint64_t)si->si_addr;
	}
	g[REG_RIP] = (greg_t)fault_entry;
	g[REG_RDI] = (greg_t)r;
	g[REG_RSI] = (greg_t)c;
	g[REG_RSP] = (greg_t)(((uintptr_t)r - 64) & ~15ull) - 8;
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
