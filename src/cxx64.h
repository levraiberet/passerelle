// Exceptions C++ de Visual C++ en 64 bits : __CxxFrameHandler (1 a 3), __CxxFrameHandler4 (tables compressees)
// et _CxxThrowException. Inclus par seh.c, dont il prolonge le derouleur.
//
// Un « catch » est une petite fonction a part, appelee avec le cadre de sa fonction mere. Il tourne plus bas sur la pile,
// pendant que l'exception (posee dans le cadre qui l'a lancee) existe encore. La liste « active » dit au derouleur
// comment passer de ce « catch » au cadre qui contient le « try ».
#define CXX_CODE 0xe06d7363u
#define CXX_MAGIC 0x19930520u
typedef struct { int32_t to; uint32_t action; int kind; uint32_t obj; } Undo; // kind : 0 rien, 1 objet, 2 pointeur d'objet, 3 fonction
typedef struct { uint32_t adj, type; int32_t obj; uint32_t handler, frame, cont[2]; int ncont; } Catch;
typedef struct { int low, high, chigh, ncatch; const Catch *c; } Try;
typedef struct { // description d'une fonction, commune aux deux formats
	int nstate, ntry, state;    // etat a l'adresse courante
	bool only_cxx, noexcept_;
	uint32_t frame4;
	Undo *undo;
	Try *tries;
	Catch *pool;
} Func;
typedef struct { uint32_t attr, destroy, compat, types; } Throw;
typedef struct { uint32_t prop, type; int32_t mdisp, pdisp, vdisp; uint32_t size, copy; } Catchable;
typedef struct { void *vft, *spare; char name[]; } TypeInfo;

// --- lecture des tables --------------------------------------------------------------
static uint32_t rdu(const uint8_t **p) { // entier compact du format 4 : les bits bas donnent la longueur
	const uint8_t *b = *p;
	uint32_t v;
	if (!(b[0] & 1)) { *p += 1; return b[0] >> 1; }
	if (!(b[0] & 2)) { *p += 2; return (b[0] | b[1] << 8) >> 2; }
	if (!(b[0] & 4)) { *p += 3; return (b[0] | b[1] << 8 | (uint32_t)b[2] << 16) >> 3; }
	if (!(b[0] & 8)) { *p += 4; memcpy(&v, b, 4); return v >> 4; }
	*p += 5; memcpy(&v, b + 1, 4); return v;
}
static int32_t rdi(const uint8_t **p) { int32_t v; memcpy(&v, *p, 4); *p += 4; return v; }
static RFunc *primary(uint64_t base, RFunc *f) { // une fonction coupee en morceaux renvoie a son debut
	for (int i = 0; f && i < 32; i++) {
		const uint8_t *u = (const uint8_t *)(base + (f->unwind & ~1u));
		if (!(u[0] >> 3 & 4)) break;
		f = (RFunc *)(u + 4 + ((u[2] + 1) & ~1) * 2);
	}
	return f;
}
static void func_free(Func *f) { free(f->undo); free(f->tries); free(f->pool); }
static bool func_read3(Func *f, uint64_t base, uint32_t at, uint32_t pc) {
	const int32_t *d = (const int32_t *)(base + at);
	uint32_t magic = d[0] & 0x1fffffff;
	if (magic < CXX_MAGIC || magic > CXX_MAGIC + 2 || d[1] < 0 || d[1] > 1 << 20 || d[3] < 0 || d[3] > 1 << 20) return false;
	f->nstate = d[1]; f->ntry = d[3];
	f->undo = calloc(f->nstate + 1, sizeof *f->undo);
	f->tries = calloc(f->ntry + 1, sizeof *f->tries);
	const int32_t *u = (const int32_t *)(base + (uint32_t)d[2]), *t = (const int32_t *)(base + (uint32_t)d[4]);
	for (int i = 0; i < f->nstate; i++) f->undo[i] = (Undo){u[2 * i], u[2 * i + 1], u[2 * i + 1] ? 3 : 0, 0};
	int total = 0, k = 0;
	for (int i = 0; i < f->ntry; i++) total += t[5 * i + 3];
	f->pool = calloc(total + 1, sizeof *f->pool);
	for (int i = 0; i < f->ntry; i++, t += 5) {
		f->tries[i] = (Try){t[0], t[1], t[2], t[3], f->pool + k};
		const int32_t *h = (const int32_t *)(base + (uint32_t)t[4]);
		for (int j = 0; j < t[3]; j++, h += 5) f->pool[k++] = (Catch){h[0], h[1], h[2], h[3], h[4], {0}, 0};
	}
	f->state = -1;
	const int32_t *ip = (const int32_t *)(base + (uint32_t)d[6]);
	for (int i = 0; i < d[5] && (uint32_t)ip[2 * i] <= pc; i++) f->state = ip[2 * i + 1];
	f->only_cxx = magic >= CXX_MAGIC + 2 && d[9] & 1;
	f->noexcept_ = magic >= CXX_MAGIC + 2 && d[9] & 4;
	return true;
}
static bool func_read4(Func *f, uint64_t base, uint32_t at, uint32_t pc, uint32_t begin) {
	const uint8_t *p = (const uint8_t *)(base + at), *ip = NULL;
	int h = *p++;
	uint32_t undo = 0, tries = 0;
	if (h & 4) rdu(&p);
	if (h & 8) undo = rdi(&p);
	if (h & 16) tries = rdi(&p);
	uint32_t map = rdi(&p);
	if (h & 2) { // fonction en plusieurs morceaux : une table par morceau
		const uint8_t *s = (const uint8_t *)(base + map);
		for (uint32_t n = rdu(&s); n; n--) { uint32_t seg = rdi(&s), m = rdi(&s); if (seg == begin) ip = (const uint8_t *)(base + m); }
	} else ip = (const uint8_t *)(base + map);
	if (h & 1) f->frame4 = rdu(&p);
	f->only_cxx = h & 32; f->noexcept_ = h & 64;
	f->state = -1;
	if (ip) for (uint32_t n = rdu(&ip), a = begin; n; n--) { a += rdu(&ip); int st = (int)rdu(&ip) - 1; if (a > pc) break; f->state = st; }
	if (undo) {
		const uint8_t *q = (const uint8_t *)(base + undo);
		f->nstate = rdu(&q);
		if (f->nstate > 1 << 20) return false;
		const uint8_t **pos = calloc(f->nstate + 1, sizeof *pos);
		f->undo = calloc(f->nstate + 1, sizeof *f->undo);
		for (int i = 0; i < f->nstate; i++) {
			pos[i] = q;
			uint32_t v = rdu(&q);
			Undo *u = &f->undo[i];
			u->kind = v & 3; u->to = -1;
			for (int j = i - 1; j >= 0; j--) if (pos[j] == pos[i] - (v >> 2)) { u->to = j; break; }
			if (u->kind) u->action = rdi(&q);
			if (u->kind == 1 || u->kind == 2) u->obj = rdu(&q);
		}
		free(pos);
	}
	if (tries) {
		const uint8_t *q = (const uint8_t *)(base + tries);
		f->ntry = rdu(&q);
		if (f->ntry > 1 << 16) { f->ntry = 0; return false; }
		f->tries = calloc(f->ntry + 1, sizeof *f->tries);
		uint32_t *maps = calloc(f->ntry + 1, sizeof *maps);
		int total = 0, k = 0;
		for (int i = 0; i < f->ntry; i++) {
			Try *t = &f->tries[i];
			t->low = rdu(&q); t->high = rdu(&q); t->chigh = rdu(&q); maps[i] = rdi(&q);
			const uint8_t *c = (const uint8_t *)(base + maps[i]);
			total += t->ncatch = rdu(&c);
		}
		f->pool = calloc(total + 1, sizeof *f->pool);
		for (int i = 0; i < f->ntry; i++) {
			const uint8_t *c = (const uint8_t *)(base + maps[i]);
			rdu(&c);
			f->tries[i].c = f->pool + k;
			for (int j = 0; j < f->tries[i].ncatch; j++) {
				Catch *o = &f->pool[k++];
				int b = *c++;
				if (b & 1) o->adj = rdu(&c);
				if (b & 2) o->type = rdi(&c);
				if (b & 4) o->obj = rdu(&c);
				o->handler = rdi(&c);
				o->ncont = b >> 4 & 3;
				for (int n = 0; n < o->ncont && n < 2; n++) o->cont[n] = b & 8 ? (uint32_t)rdi(&c) : begin + rdu(&c);
			}
		}
		free(maps);
	}
	return true;
}

// --- objets -------------------------------------------------------------------------
static __thread struct { uint64_t host, frame; int state; Record rec; } live[24]; // « catch » en cours, du plus ancien au plus recent
static __thread int nlive;
static _Atomic(void (CRTAPI *)(void)) cxx_term;
static __attribute__((noreturn)) void cxx_terminate(void) {
	void (CRTAPI *t)(void) = cxx_term;
	if (t) t();
	message_fatal("Le programme s'est arrete", "exception C++ non rattrapee (terminate)");
	w_ExitProcess(3);
	abort();
}
static void *adjust(void *obj, const Catchable *c) { // vers la classe de base attendue
	char *p = obj, *r = p + c->mdisp;
	if (c->pdisp >= 0) { r += c->pdisp; r += *(int32_t *)(*(char **)(p + c->pdisp) + c->vdisp); }
	return r;
}
void msvcp_libere(void *obj); // msvcp_err.c : objet lance par la bibliotheque C++
static void exc_destroy(const Record *r) {
	const Throw *t = (const Throw *)r->params[2];
	if (r->code == CXX_CODE && r->params[1] && t && t->destroy) ((void (WINAPI *)(void *))(r->params[3] + t->destroy))((void *)r->params[1]);
	if (r->code == CXX_CODE) msvcp_libere((void *)r->params[1]);
}
static const Catchable *type_match(const Catch *c, uint64_t base, const Record *r, bool *any) {
	const TypeInfo *want = c->type ? (const TypeInfo *)(base + c->type) : NULL;
	*any = !want || !want->name[0];
	if (*any || r->code != CXX_CODE) return NULL;
	const Throw *th = (const Throw *)r->params[2];
	const uint32_t *list = (const uint32_t *)(r->params[3] + th->types);
	for (uint32_t i = 0; i < list[0]; i++) {
		const Catchable *k = (const Catchable *)(r->params[3] + list[1 + i]);
		const TypeInfo *got = (const TypeInfo *)(r->params[3] + k->type);
		if (got != want && strcmp(got->name, want->name)) continue;
		if ((k->prop & 2 && !(c->adj & 8)) || (th->attr & 1 && !(c->adj & 1)) || (th->attr & 2 && !(c->adj & 2)) || (th->attr & 4 && !(c->adj & 4))) continue;
		return k;
	}
	return NULL;
}
static void build_catch(const Catch *c, const Catchable *k, const Record *r, uint64_t est) {
	if (!k || !c->obj) return;
	void **var = (void **)(est + c->obj), *obj = (void *)r->params[1];
	if (c->adj & 8) *var = adjust(obj, k);
	else if (k->prop & 1) { memmove(var, obj, k->size); if (k->size == 8 && *var) *var = adjust(*var, k); }
	else if (!k->copy) memmove(var, adjust(obj, k), k->size);
	else if (k->prop & 4) ((void (WINAPI *)(void *, void *, int))(r->params[3] + k->copy))(var, adjust(obj, k), 1);
	else ((void (WINAPI *)(void *, void *))(r->params[3] + k->copy))(var, adjust(obj, k));
}

// --- deroulement ---------------------------------------------------------------------
typedef WINAPI uint64_t Funclet(void *, uint64_t);
static int enter(Context *ctx, uintptr_t host) { // du code du programme va tourner sous ce cadre
	int depth = nactive;
	if (nactive == 24) cxx_terminate();
	active[nactive].host = host; active[nactive++].ctx = ctx;
	return depth;
}
static void local_unwind(const Func *f, int stop, uint64_t base, uint64_t est, Context *ctx) { // destructeurs des objets locaux
	Context here = *ctx;
	int depth = enter(&here, (uintptr_t)&here);
	for (int s = f->state, n = 0; s > stop && s >= 0 && s < f->nstate && n <= f->nstate; n++) {
		const Undo *u = &f->undo[s];
		s = u->to;
		void *fn = (void *)(base + u->action);
		if (u->kind == 3) ((Funclet *)fn)(fn, est);
		else if (u->kind == 1) ((void (WINAPI *)(void *))fn)((void *)(est + u->obj));
		else if (u->kind == 2) ((void (WINAPI *)(void *))fn)(*(void **)(est + u->obj));
	}
	nactive = depth;
}
// Defait les cadres situes sous « target » et rend le contexte de celui-ci.
static bool unwind_below(uint64_t target, Record *rec, const Context *start, Context *out) {
	Context c = *start, next;
	bool top = true;
	Record r = *rec;
	r.flags |= UNWINDING;
	for (int i = 0; i < 4096; i++) {
		uint64_t frame, base = 0;
		RFunc *f;
		void *data = NULL;
		Handler *h;
		if (!step(2, &top, &c, &next, &frame, &base, &f, &data, &h)) return false;
		if (frame == target && frame) { *out = c; return true; }
		if (h) {
			Context cur = c;
			Dispatch d = {c.rip, base, f, frame, 0, &cur, (void *)h, data, NULL, 0, 0};
			int depth = enter(&cur, (uintptr_t)&cur);
			h(&r, frame, &cur, &d);
			nactive = depth;
		}
		c = next;
	}
	return false;
}
extern __thread int cxx_vol;
static __attribute__((noreturn, noinline)) void caught(const Record *real, Record *rec, uint64_t frame, uint64_t est, Context *start, Dispatch *d, const Func *f, const Try *t, const Catch *c, const Catchable *k) {
	Context ctx;
	Record keep = *real;
	uint64_t base = d->image_base;
	build_catch(c, k, &keep, est); // avant les destructeurs : l'objet lance peut dependre d'eux
	if (!unwind_below(frame, rec, start, &ctx)) { fprintf(stderr, "passerelle : cadre du « catch » introuvable\n"); cxx_terminate(); }
	local_unwind(f, t->low, base, est, &ctx);
	// les « catch » quittes par cette exception n'ont plus besoin de la leur, sauf si c'est la meme (« throw; »)
	while (nlive && live[nlive - 1].host < ctx.r[RSP]) { nlive--; if (live[nlive].rec.params[1] != keep.params[1]) exc_destroy(&live[nlive].rec); }
	while (nactive && active[nactive - 1].host < ctx.r[RSP]) nactive--;
	int depth = enter(&ctx, (uintptr_t)&ctx);
	if (nlive == 24) cxx_terminate();
	int me = nlive++;
	live[me].host = (uintptr_t)&ctx; live[me].frame = frame; live[me].rec = keep;
	live[me].state = t->low < f->nstate ? f->undo[t->low].to : -1; // pour cette fonction, on est maintenant hors du « try »
	void *fn = (void *)(base + c->handler);
	if (keep.code == CXX_CODE && cxx_vol > 0) cxx_vol--;
	uint64_t next = ((Funclet *)fn)(fn, est);
	if (c->ncont && next < 2 && (int)next < c->ncont) next = base + c->cont[next];
	Record done = live[me].rec;
	nlive = me;
	exc_destroy(&done);
	nactive = depth;
	ctx.rip = next;
	restore_context(&ctx);
}
static int cxx_handler(Record *rec, uint64_t frame, Context *ctx, Dispatch *d, int version) {
	uint64_t base = d->image_base;
	RFunc *main = primary(base, d->func);
	Func f = {0};
	uint32_t at = *(const uint32_t *)d->data, pc = d->control_pc - base;
	if (!(version == 4 ? func_read4(&f, base, at, pc, d->func->begin) : func_read3(&f, base, at, pc))) { func_free(&f); return 1; }
	const Try *owner = NULL; // sommes-nous dans un « catch » de cette fonction ?
	uint64_t est = frame;
	for (int i = 0; i < f.ntry && !owner; i++)
		for (int j = 0; j < f.tries[i].ncatch; j++) if (f.tries[i].c[j].handler == main->begin) {
			owner = &f.tries[i];
			est = *(uint64_t *)(frame + (version == 4 ? f.frame4 : f.tries[i].c[j].frame));
			break;
		}
	if (version == 4 && f.frame4 && !owner) est = *(uint64_t *)(frame + f.frame4);
	for (int i = nlive - 1; i >= 0; i--) if (live[i].frame == frame && live[i].host > (uintptr_t)&f) { f.state = live[i].state; break; }
	int floor = owner ? owner->high : -1; // les etats plus bas appartiennent a la fonction mere
	if (rec->flags & (UNWINDING | EXIT_UNWIND)) {
		int stop = floor;
		if (rec->flags & TARGET_UNWIND && d->target_ip) { // longjmp dans cette fonction
			Func g = {0};
			if (version == 4 ? func_read4(&g, base, at, d->target_ip - base, d->func->begin) : func_read3(&g, base, at, d->target_ip - base)) stop = g.state;
			func_free(&g);
		}
		local_unwind(&f, stop, base, est, ctx);
		func_free(&f);
		return 1;
	}
	bool cxx = rec->code == CXX_CODE && rec->nparams >= 4 && (rec->params[0] & 0x1fffffff) - CXX_MAGIC <= 2;
	if (!cxx && f.only_cxx) { func_free(&f); return 1; }
	Record real = *rec;
	if (cxx && !real.params[2]) { // « throw; » : l'exception du « catch » en cours
		int i = nlive - 1;
		while (i >= 0 && live[i].host <= (uintptr_t)rec) i--;
		if (i < 0) cxx_terminate();
		real = live[i].rec; real.flags = rec->flags;
		if (real.code != CXX_CODE) cxx = false;
	}
	for (int i = 0; i < f.ntry; i++) {
		const Try *t = &f.tries[i];
		if (f.state < t->low || f.state > t->high || t->low <= floor) continue;
		for (int j = 0; j < t->ncatch; j++) {
			bool any;
			const Catchable *k = type_match(&t->c[j], base, &real, &any);
			if (any || k) caught(&real, rec, frame, est, ctx, d, &f, t, &t->c[j], k); // f n'est plus utile apres : quelques octets par exception
		}
	}
	bool ne = f.noexcept_ && cxx;
	func_free(&f);
	if (ne) cxx_terminate();
	return 1;
}
static WINAPI int cxx_frame3(Record *r, uint64_t frame, Context *c, Dispatch *d) { return cxx_handler(r, frame, c, d, 3); }
static WINAPI int cxx_frame4(Record *r, uint64_t frame, Context *c, Dispatch *d) { return cxx_handler(r, frame, c, d, 4); }
EXPORT("__CxxFrameHandler", cxx_frame3)
EXPORT("__CxxFrameHandler2", cxx_frame3)
EXPORT("__CxxFrameHandler3", cxx_frame3)
EXPORT("__CxxFrameHandler4", cxx_frame4)
// _CxxThrowException(objet, description) : saute dans RaiseException, l'adresse de retour reste celle du programme.
__thread int cxx_vol; // exceptions lancees et pas encore attrapees (std::uncaught_exceptions)
__attribute__((used)) static WINAPI uint64_t cxx_image(const void *info) { cxx_vol++; Module *m = info ? module_at(info) : NULL; return m ? (uint64_t)m->base : 0; }
__asm__(".text\n.p2align 4\n.globl cxx_throw\ncxx_throw:\n"
	"movq %rcx,8(%rsp)\n movq %rdx,16(%rsp)\n movq %rdx,%rcx\n subq $40,%rsp\n call cxx_image\n addq $40,%rsp\n"
	"movq %rax,32(%rsp)\n movq 8(%rsp),%rcx\n movq 16(%rsp),%rdx\n movq %rdx,24(%rsp)\n movq %rcx,16(%rsp)\n movq $0x19930520,8(%rsp)\n"
	"leaq 8(%rsp),%r9\n movl $4,%r8d\n movl $1,%edx\n movl $0xe06d7363,%ecx\n jmp w_RaiseException\n");
extern void cxx_throw(void);
EXPORT("_CxxThrowException", cxx_throw)
static CRTAPI void c_terminate(void) { cxx_terminate(); }
static CRTAPI void *c_set_terminate(void *f) { return (void *)atomic_exchange(&cxx_term, (void (CRTAPI *)(void))f); }
static CRTAPI void *c_get_terminate(void) { return (void *)cxx_term; }
EXPORT("?terminate@@YAXXZ", c_terminate)
EXPORT("terminate", c_terminate)
EXPORT("__std_terminate", c_terminate)
EXPORT("set_terminate", c_set_terminate)
EXPORT("?set_terminate@@YAP6AXXZP6AXXZ@Z", c_set_terminate)
EXPORT("_get_terminate", c_get_terminate)
// std::current_exception et compagnie lisent l'exception du « catch » en cours a travers ces deux pointeurs.
static __thread void *cur_ptr[2];
static CRTAPI void **c_current_exception(void) { cur_ptr[0] = nlive ? &live[nlive - 1].rec : NULL; return &cur_ptr[0]; }
static CRTAPI void **c_current_context(void) { cur_ptr[1] = NULL; return &cur_ptr[1]; }
static CRTAPI int c_uncaught(void) { return cxx_vol; }
bool cxx_courante(uint32_t *code, uint32_t *n, uintptr_t p[4]) { // std::current_exception (msvcp_err.c)
	if (!nlive) return false;
	const Record *r = &live[nlive - 1].rec;
	*code = r->code; *n = r->nparams > 4 ? 4 : r->nparams;
	for (uint32_t i = 0; i < *n; i++) p[i] = r->params[i];
	return true;
}
EXPORT("__current_exception", c_current_exception)
EXPORT("__current_exception_context", c_current_context)
EXPORT("__uncaught_exceptions", c_uncaught)
EXPORT("__uncaught_exception", c_uncaught)
