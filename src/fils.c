// kernel32 : fils, synchronisation (futex), temps, processus, TLS/FLS, chaines.
#include "noyau.h"
#include "apc.h"
void WINAPI w_ExitProcess(uint32_t code);
#include <limits.h>
#include <linux/futex.h>
#include <poll.h>
#include <sys/file.h>
#include <sched.h>
#include <signal.h>
#include <sys/random.h>
#include <sys/resource.h>
#include <sys/syscall.h>
#include <sys/wait.h>
#include <time.h>
#include <wctype.h>

#ifdef SYS_futex_time64 // i386 : la timespec de musl a des secondes sur 64 bits
#define NR_FUTEX SYS_futex_time64
#else
#define NR_FUTEX SYS_futex
#endif
static inline long futex(void *a, int op, uint32_t v, const struct timespec *t) { return syscall(NR_FUTEX, a, op | FUTEX_PRIVATE_FLAG, v, t, NULL, 0); }
static uint64_t now_ns(int clk) { struct timespec t; clock_gettime(clk, &t); return t.tv_sec * 1000000000ull + t.tv_nsec; }
static uint64_t mono(void) { return now_ns(CLOCK_MONOTONIC); }
// Attend que *a change, jusqu'a l'echeance (ns, 0 : jamais). Faux si elle est passee.
static bool futex_wait(void *a, uint32_t v, uint64_t until) {
	struct timespec t, *p = NULL;
	if (until) {
		uint64_t n = mono();
		if (n >= until) return false;
		t.tv_sec = (until - n) / 1000000000; t.tv_nsec = (until - n) % 1000000000; p = &t;
	}
	futex(a, FUTEX_WAIT, v, p);
	return true;
}
static uint64_t deadline(DWORD ms) { return ms == ~0u ? 0 : mono() + ms * 1000000ull; }

// --- sections critiques, SRW, variables de condition ------------------------------------
typedef struct { void *debug; _Atomic uint32_t lock; int32_t recursion; uintptr_t owner; void *sem; uintptr_t spin; } Crit;
_Static_assert(sizeof(Crit) == (sizeof(void *) == 8 ? 40 : 24), "CRITICAL_SECTION");
static void lock_word(_Atomic uint32_t *w) { // 0 libre, 1 pris, 2 pris et attendu
	uint32_t c = 0;
	if (atomic_compare_exchange_strong(w, &c, 1)) return;
	if (c != 2) c = atomic_exchange(w, 2);
	while (c) { futex(w, FUTEX_WAIT, 2, NULL); c = atomic_exchange(w, 2); }
}
static void unlock_word(_Atomic uint32_t *w) { if (atomic_exchange(w, 0) == 2) futex(w, FUTEX_WAKE, 1, NULL); }
W(void, InitializeCriticalSection, Crit *c) { memset(c, 0, sizeof *c); }
W(BOOL, InitializeCriticalSectionAndSpinCount, Crit *c, DWORD n) { (void)n; memset(c, 0, sizeof *c); return 1; }
W(BOOL, InitializeCriticalSectionEx, Crit *c, DWORD n, DWORD f) { (void)n; (void)f; memset(c, 0, sizeof *c); return 1; }
W(DWORD, SetCriticalSectionSpinCount, Crit *c, DWORD n) { (void)c; (void)n; return 0; }
W(void, DeleteCriticalSection, Crit *c) { (void)c; }
W(void, EnterCriticalSection, Crit *c) {
	uint64_t me = teb()->tid;
	if (c->owner == me) { c->recursion++; return; }
	lock_word(&c->lock);
	c->owner = me; c->recursion = 1;
}
W(BOOL, TryEnterCriticalSection, Crit *c) {
	uint64_t me = teb()->tid;
	uint32_t z = 0;
	if (c->owner == me) { c->recursion++; return 1; }
	if (!atomic_compare_exchange_strong(&c->lock, &z, 1)) return 0;
	c->owner = me; c->recursion = 1;
	return 1;
}
W(void, LeaveCriticalSection, Crit *c) {
	if (--c->recursion) return;
	c->owner = 0;
	unlock_word(&c->lock);
}
ALIAS(RtlEnterCriticalSection, w_EnterCriticalSection)
ALIAS(RtlLeaveCriticalSection, w_LeaveCriticalSection)
ALIAS(RtlInitializeCriticalSection, w_InitializeCriticalSection)
ALIAS(RtlDeleteCriticalSection, w_DeleteCriticalSection)
// SRW : bit 31 ecrivain, bit 30 quelqu'un attend, le reste compte les lecteurs.
#define WR 0x80000000u
#define WAITERS 0x40000000u
W(void, InitializeSRWLock, _Atomic uint32_t *l) { l[0] = 0; l[1] = 0; }
W(uint8_t, TryAcquireSRWLockExclusive, _Atomic uint32_t *l) {
	uint32_t v = *l;
	return !(v & ~WAITERS) && atomic_compare_exchange_strong(l, &v, v | WR);
}
W(uint8_t, TryAcquireSRWLockShared, _Atomic uint32_t *l) {
	uint32_t v = *l;
	while (!(v & (WR | WAITERS))) if (atomic_compare_exchange_weak(l, &v, v + 1)) return 1;
	return 0;
}
static void srw_acquire(_Atomic uint32_t *l, bool ex) {
	for (;;) {
		uint32_t v = *l;
		if (ex ? !(v & ~WAITERS) : !(v & WR)) { if (atomic_compare_exchange_weak(l, &v, ex ? v | WR : v + 1)) return; continue; }
		if (!(v & WAITERS) && !atomic_compare_exchange_weak(l, &v, v | WAITERS)) continue;
		futex(l, FUTEX_WAIT, v | WAITERS, NULL);
	}
}
static void srw_release(_Atomic uint32_t *l, bool ex) {
	uint32_t v = *l, n;
	do n = ex ? 0 : (v - 1 == WAITERS ? 0 : v - 1);
	while (!atomic_compare_exchange_weak(l, &v, n));
	if (v & WAITERS && !(n & ~WAITERS)) futex(l, FUTEX_WAKE, INT_MAX, NULL);
}
W(void, AcquireSRWLockExclusive, _Atomic uint32_t *l) { srw_acquire(l, true); }
W(void, AcquireSRWLockShared, _Atomic uint32_t *l) { srw_acquire(l, false); }
W(void, ReleaseSRWLockExclusive, _Atomic uint32_t *l) { srw_release(l, true); }
W(void, ReleaseSRWLockShared, _Atomic uint32_t *l) { srw_release(l, false); }
ALIAS(RtlAcquireSRWLockExclusive, w_AcquireSRWLockExclusive)
ALIAS(RtlReleaseSRWLockExclusive, w_ReleaseSRWLockExclusive)
ALIAS(RtlAcquireSRWLockShared, w_AcquireSRWLockShared)
ALIAS(RtlReleaseSRWLockShared, w_ReleaseSRWLockShared)
W(void, InitializeConditionVariable, _Atomic uint32_t *c) { *c = 0; }
W(void, WakeConditionVariable, _Atomic uint32_t *c) { atomic_fetch_add(c, 1); futex(c, FUTEX_WAKE, 1, NULL); }
W(void, WakeAllConditionVariable, _Atomic uint32_t *c) { atomic_fetch_add(c, 1); futex(c, FUTEX_WAKE, INT_MAX, NULL); }
static BOOL cv_sleep(_Atomic uint32_t *c, DWORD ms, void (*unlock)(void *), void (*relock)(void *), void *l) {
	uint32_t v = *c;
	uint64_t until = deadline(ms);
	unlock(l);
	BOOL ok = futex_wait(c, v, until) && !(until && mono() >= until && *c == v);
	relock(l);
	if (!ok) SETERR(1460);
	return ok;
}
static void cs_un(void *c) { w_LeaveCriticalSection(c); }
static void cs_re(void *c) { w_EnterCriticalSection(c); }
W(BOOL, SleepConditionVariableCS, _Atomic uint32_t *c, Crit *cs, DWORD ms) { return cv_sleep(c, ms, cs_un, cs_re, cs); }
static void ex_un(void *l) { srw_release(l, true); }
static void ex_re(void *l) { srw_acquire(l, true); }
static void sh_un(void *l) { srw_release(l, false); }
static void sh_re(void *l) { srw_acquire(l, false); }
W(BOOL, SleepConditionVariableSRW, _Atomic uint32_t *c, void *l, DWORD ms, DWORD flags) { return flags & 1 ? cv_sleep(c, ms, sh_un, sh_re, l) : cv_sleep(c, ms, ex_un, ex_re, l); }
// WaitOnAddress : un compteur par case de hachage, verifie avec la valeur a surveiller.
static _Atomic uint32_t hashv[64];
static _Atomic uint32_t *slot_of(const void *a) { return &hashv[((uintptr_t)a >> 3) % 64]; }
W(BOOL, WaitOnAddress, volatile void *a, void *cmp, size_t n, DWORD ms) {
	_Atomic uint32_t *s = slot_of((void *)a);
	uint32_t seq = *s;
	uint64_t until = deadline(ms);
	if (n > 8 || memcmp((void *)a, cmp, n)) return 1;
	while (*s == seq) if (!futex_wait(s, seq, until)) { SETERR(1460); return 0; }
	return 1;
}
W(void, WakeByAddressAll, void *a) { _Atomic uint32_t *s = slot_of(a); atomic_fetch_add(s, 1); futex(s, FUTEX_WAKE, INT_MAX, NULL); }
ALIAS(WakeByAddressSingle, w_WakeByAddressAll)
// Initialisation unique : 0 a faire, 1 en cours, 2 faite (contexte dans les bits hauts).
static _Atomic uint32_t once_seq;
W(BOOL, InitOnceBeginInitialize, _Atomic uintptr_t *o, DWORD flags, BOOL *pending, void **ctx) {
	for (;;) {
		uintptr_t v = *o;
		if ((v & 3) == 2) { *pending = 0; if (ctx) *ctx = (void *)(v & ~3ull); return 1; }
		if (flags & 1) { SETERR(31); return 0; } // verification seule
		if (flags & 2) { *pending = 1; return 1; } // asynchrone
		if ((v & 3) == 0) { if (atomic_compare_exchange_strong(o, &v, 1)) { *pending = 1; return 1; } continue; }
		uint32_t s = once_seq;
		if ((*o & 3) == 1) futex(&once_seq, FUTEX_WAIT, s, NULL);
	}
}
W(BOOL, InitOnceComplete, _Atomic uintptr_t *o, DWORD flags, void *ctx) {
	*o = flags & 4 ? 0 : (uintptr_t)ctx | 2;
	atomic_fetch_add(&once_seq, 1);
	futex(&once_seq, FUTEX_WAKE, INT_MAX, NULL);
	return 1;
}
W(BOOL, InitOnceExecuteOnce, _Atomic uintptr_t *o, BOOL (WINAPI *fn)(void *, void *, void **), void *param, void **ctx) {
	BOOL pending;
	void *c = NULL;
	if (!w_InitOnceBeginInitialize(o, 0, &pending, ctx)) return 0;
	if (!pending) return 1;
	BOOL ok = fn(o, param, &c);
	w_InitOnceComplete(o, ok ? 0 : 4, c);
	if (ok && ctx) *ctx = c;
	return ok;
}
W(void, InitOnceInitialize, uintptr_t *o) { *o = 0; }

// --- objets d'attente --------------------------------------------------------------------
// Evenements, mutex et semaphores du programme : comme dans le noyau de Windows, un signal est donne directement au fil qui
// attend depuis le plus longtemps, et lui seul se reveille (voir signaler). Le reste passe par un compteur general :
// un seul compteur : tout changement d'etat le fait avancer et reveille ceux qui attendent. Des qu'un objet nomme
// existe, le compteur est dans une page partagee entre les programmes du meme bac a sable (/dev/shm y est prive).
static pthread_mutex_t wl = PTHREAD_MUTEX_INITIALIZER;
static _Atomic uint32_t seq_local, nwait;
static _Atomic(_Atomic uint32_t *) seqp = &seq_local;
static long sfutex(_Atomic uint32_t *a, int op, uint32_t v, const struct timespec *t) { return syscall(SYS_futex, a, a == &seq_local ? op | FUTEX_PRIVATE_FLAG : op, v, t, NULL, 0); }
void wake_all(void) {
	_Atomic uint32_t *s = seqp;
	atomic_fetch_add(s, 1);
	if (s != &seq_local || nwait) sfutex(s, FUTEX_WAKE, INT_MAX, NULL);
}
static bool process_over(int pid) { // parti, ou mort et pas encore ramasse
	char p[64], b[400];
	snprintf(p, sizeof p, "/proc/%d/stat", pid);
	int fd = open(p, O_RDONLY | O_CLOEXEC);
	if (fd < 0) return true;
	ssize_t n = read(fd, b, sizeof b - 1);
	close(fd);
	if (n <= 0) return true;
	b[n] = 0;
	char *e = strrchr(b, ')');
	return e && (e[2] == 'Z' || e[2] == 'X');
}
// Fin d'un processus : un fil l'attend (pidfd) et reveille ; aucune interrogation periodique.
static void *proc_wait(void *p) {
	struct pollfd f = {(int)(intptr_t)p, POLLIN, 0};
	while (poll(&f, 1, -1) < 0 && errno == EINTR) {}
	close(f.fd);
	wake_all();
	return NULL;
}
static bool watch_process(Obj *o) {
	if (o->due) return o->due == 1;
	int fd = syscall(434 /* pidfd_open */, o->count, 0);
	pthread_t t;
	pthread_attr_t a;
	pthread_attr_init(&a);
	pthread_attr_setdetachstate(&a, PTHREAD_CREATE_DETACHED);
	pthread_attr_setstacksize(&a, 65536);
	o->due = fd >= 0 && !pthread_create(&t, &a, proc_wait, (void *)(intptr_t)fd) ? 1 : 2;
	pthread_attr_destroy(&a);
	return o->due == 1;
}
static bool dead_thread(uint32_t tid) { return syscall(SYS_tkill, tid, 0) && errno == ESRCH; }
// Vrai si l'objet est signale ; take le consomme. *left : mutex abandonne par un fil disparu.
static bool ready(Obj *o, uint32_t me, bool take, bool *left) {
	State *s = o->st;
	switch (o->type) {
	case H_EVENT: {
		if (s->manual || !take) return s->count != 0;
		int one = 1;
		return atomic_compare_exchange_strong(&s->count, &one, 0);
	}
	case H_SEM: {
		int c = s->count;
		while (c > 0 && take && !atomic_compare_exchange_weak(&s->count, &c, c - 1)) {}
		return c > 0;
	}
	case H_MUTEX: {
		uint32_t w = s->owner;
		if (w == me) { if (take) s->recur++; return true; }
		bool gone = w && dead_thread(w);
		if (w && !gone) return false;
		if (!take) return true;
		if (!atomic_compare_exchange_strong(&s->owner, &w, me)) return false;
		s->recur = 1;
		if (gone && left) *left = true;
		return true;
	}
	case H_THREAD: case H_CHANGE: return o->count != 0;
	case H_TIMER: {
		if (!o->due || mono() < o->due) return o->count != 0;
		if (o->manual) o->count = 1;
		if (take) o->due = o->period ? o->due + o->period : 0;
		return true;
	}
	case H_PROCESS: {
		int st;
		if (o->flags && !o->manual) o->manual = process_over(o->count); // pas notre fils : son code de fin reste inconnu (0)
		else if (o->count && !o->manual && waitpid(o->count, &st, WNOHANG) == o->count) { o->manual = true; o->exit_code = WIFEXITED(st) ? WEXITSTATUS(st) : 0xc0000005; }
		return o->manual;
	}
	default: return true;
	}
}
// Un fil en attente d'objets propres au programme. mot : 0 il dort, 1 il doit revoir ses objets, 2 l'objet « donne » est a lui.
typedef struct Attente { struct Attente *suiv; Obj **o; DWORD n; uint32_t tid; bool all; _Atomic uint32_t mot; DWORD donne; } Attente;
static Attente *file; // du plus ancien au plus recent ; protegee par wl
static _Atomic uint32_t nfile;
static void inscrire(Attente *a) { Attente **p = &file; while (*p) p = &(*p)->suiv; a->suiv = NULL; *p = a; }
static void retirer(Attente *a) { Attente **p = &file; while (*p && *p != a) p = &(*p)->suiv; if (*p) { *p = a->suiv; atomic_fetch_sub(&nfile, 1); } }
typedef struct { int n; _Atomic uint32_t *mot[32]; } Reveils; // faits une fois le verrou rendu, sinon le fil reveille bute dessus
static void lever(Reveils *r) { while (r->n) futex(r->mot[--r->n], FUTEX_WAKE, 1, NULL); }
static void reveiller(Reveils *r, Attente *a, uint32_t mot) { // apres l'ecriture, a peut deja ne plus exister : seule son adresse sert
	if (r->n == 32) lever(r);
	r->mot[r->n++] = &a->mot;
	atomic_store(&a->mot, mot);
}
static void distribuer(Obj *o, Reveils *r) { // wl tenu
	for (Attente *a = file, *suiv; a; a = suiv) {
		suiv = a->suiv;
		DWORD i = 0;
		while (i < a->n && a->o[i] != o) i++;
		if (i == a->n) continue;
		if (a->all) { reveiller(r, a, 1); continue; }
		if (o->type == H_MUTEX) { // rendu sans etre donne : son proprietaire peut le reprendre aussitot sans changer de fil
			reveiller(r, a, 1);
			if (a->n == 1) return;
			continue;
		}
		if (!ready(o, a->tid, true, NULL)) return;
		retirer(a);
		a->donne = i;
		reveiller(r, a, 2);
	}
}
static void signaler(Obj *o) { // l'etat de o vient de changer
	if (o->st != &o->local) { wake_all(); return; }
	if (nfile) {
		Reveils r;
		r.n = 0;
		pthread_mutex_lock(&wl);
		distribuer(o, &r);
		pthread_mutex_unlock(&wl);
		lever(&r);
	}
	atomic_fetch_add(seqp, 1);
	if (nwait) wake_all();
}
static bool essayer(Obj **o, DWORD n, bool all, uint32_t me, DWORD *res) { // wl tenu
	bool left = false;
	DWORD i = 0;
	if (all) {
		while (i < n && o[i] && ready(o[i], me, false, NULL)) i++;
		if (i < n) return false;
		for (i = 0; i < n; i++) ready(o[i], me, true, &left);
		*res = left ? 0x80 : 0;
		return true;
	}
	while (i < n && !(o[i] && ready(o[i], me, true, &left))) i++;
	*res = left ? 0x80 + i : i;
	return i < n;
}
static DWORD attendre_ici(Obj **o, DWORD n, bool all, DWORD ms) {
	Attente a = {.o = o, .n = n, .all = all, .tid = teb()->tid};
	DWORD res = 0x102;
	bool mutex = false;
	for (DWORD i = 0; i < n; i++) mutex |= o[i] && o[i]->type == H_MUTEX;
	pthread_mutex_lock(&wl);
	bool ok = essayer(o, n, all, a.tid, &res);
	if (!ok && ms) { // inscrit d'abord, puis second regard : un signal parti entre-temps n'est pas perdu
		atomic_fetch_add(&nfile, 1);
		inscrire(&a);
		if ((ok = essayer(o, n, all, a.tid, &res))) retirer(&a);
	}
	pthread_mutex_unlock(&wl);
	if (ok || !ms) return ok ? res : 0x102;
	uint64_t until = deadline(ms);
	for (;;) {
		uint64_t stop = until, now = mono();
		if (mutex && (!stop || now + 100000000 < stop)) stop = now + 100000000; // un proprietaire disparu ne previent pas
		struct timespec ts, *tp = NULL;
		if (stop) { uint64_t d = stop > now ? stop - now : 0; ts.tv_sec = d / 1000000000; ts.tv_nsec = d % 1000000000; tp = &ts; }
		if (!a.mot) futex(&a.mot, FUTEX_WAIT, 0, tp);
		if (a.mot == 2) return a.donne;
		pthread_mutex_lock(&wl);
		if (a.mot == 2) { pthread_mutex_unlock(&wl); return a.donne; }
		a.mot = 0;
		ok = essayer(o, n, all, a.tid, &res);
		bool fini = ok || (until && mono() >= until);
		if (fini) retirer(&a);
		pthread_mutex_unlock(&wl);
		if (fini) return ok ? res : 0x102;
	}
}
static DWORD wait_many(DWORD n, const HANDLE *h, bool all, DWORD ms) {
	Obj *o[64];
	if (!n || n > 64) { SETERR(87); return ~0u; }
	for (DWORD i = 0; i < n; i++) {
		if (h[i] == (HANDLE)-1 || h[i] == (HANDLE)-2) { if (!ms) return 0x102; o[i] = NULL; continue; }
		if (!(o[i] = obj_get(h[i], 0))) return ~0u;
	}
	DWORD prives = 0;
	while (prives < n && (!o[prives] || (o[prives]->st == &o[prives]->local && (o[prives]->type == H_EVENT || o[prives]->type == H_SEM || o[prives]->type == H_MUTEX)))) prives++;
	if (prives == n) return attendre_ici(o, n, all, ms);
	uint64_t until = deadline(ms);
	uint32_t me = teb()->tid;
	for (;;) {
		_Atomic uint32_t *sp = seqp;
		uint32_t s = *sp;
		DWORD res;
		pthread_mutex_lock(&wl);
		bool ok = essayer(o, n, all, me, &res);
		pthread_mutex_unlock(&wl);
		if (ok) return res;
		uint64_t stop = until;
		for (DWORD i = 0; i < n; i++) if (o[i]) { // ce qui ne reveille pas tout seul : on revient voir
			uint64_t t = o[i]->type == H_PROCESS ? (watch_process(o[i]) ? 0 : mono() + 20000000) : o[i]->type == H_TIMER && o[i]->due ? o[i]->due : o[i]->type == H_MUTEX ? mono() + 100000000 : 0;
			if (t && (!stop || t < stop)) stop = t;
		}
		if (until && mono() >= until) return 0x102;
		struct timespec ts, *tp = NULL;
		if (stop) { uint64_t now = mono(), d = stop > now ? stop - now : 0; ts.tv_sec = d / 1000000000; ts.tv_nsec = d % 1000000000; tp = &ts; }
		atomic_fetch_add(&nwait, 1);
		if (sp == seqp) sfutex(sp, FUTEX_WAIT, s, tp);
		atomic_fetch_sub(&nwait, 1);
	}
}
W(DWORD, WaitForSingleObject, HANDLE h, DWORD ms) { return wait_many(1, &h, false, ms); }
W(DWORD, WaitForSingleObjectEx, HANDLE h, DWORD ms, BOOL a) { return a ? apc_wait(1, &h, false, ms) : wait_many(1, &h, false, ms); }
W(DWORD, WaitForMultipleObjects, DWORD n, const HANDLE *h, BOOL all, DWORD ms) { return wait_many(n, h, all, ms); }
W(DWORD, WaitForMultipleObjectsEx, DWORD n, const HANDLE *h, BOOL all, DWORD ms, BOOL a) { return a ? apc_wait(n, h, all, ms) : wait_many(n, h, all, ms); }

// --- objets nommes ------------------------------------------------------------------------
// Un fichier par nom dans /dev/shm. Chaque programme qui l'a ouvert garde un verrou partage : un fichier que personne
// ne verrouille est un reste (programme fini), et le nom est libre.
typedef struct { uint32_t magic, type; uint64_t size; uint32_t prot; State st; } Named;
static const char *shm_dir(void) {
	static char d[64];
	if (!*d) { snprintf(d, sizeof d, "/dev/shm/passerelle-%u", getuid()); mkdir(d, 0700); }
	return d;
}
static void share_seq(void) {
	if (seqp != &seq_local) return;
	char p[96];
	snprintf(p, sizeof p, "%s/.reveil", shm_dir());
	int fd = open(p, O_RDWR | O_CREAT | O_CLOEXEC | O_NOFOLLOW, 0600);
	if (fd < 0 || ftruncate(fd, 4096)) { if (fd >= 0) close(fd); return; }
	void *m = mmap(NULL, 4096, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
	close(fd);
	if (m == MAP_FAILED) return;
	seqp = m;
	atomic_fetch_add(&seq_local, 1);
	sfutex(&seq_local, FUTEX_WAKE, INT_MAX, NULL);
}
// Ouvre (ou cree) le nom ; renvoie un descripteur verrouille, -1 avec GetLastError.
int shared_open(const char *name, int type, bool create, bool *existed, char **path) {
	if (!strncmp(name, "Global\\", 7)) name += 7;
	else if (!strncmp(name, "Local\\", 6)) name += 6;
	char p[400], enc[256];
	size_t n = 0;
	uint64_t h = 1469598103934665603ull;
	for (const char *c = name; *c; c++) { h = (h ^ (uint8_t)*c) * 1099511628211ull; if (n < 180) enc[n++] = *c == '/' || *c == '\\' ? '%' : *c; }
	enc[n] = 0;
	if (strlen(name) > 180) snprintf(enc + 180, 24, "~%016llx", (unsigned long long)h);
	if (!*enc || strchr(name, '\\')) { SETERR(*enc ? 3 : 87); return -1; }
	snprintf(p, sizeof p, "%s/n.%s", shm_dir(), enc);
	char lk[96];
	snprintf(lk, sizeof lk, "%s/.verrou", shm_dir());
	int l = open(lk, O_RDWR | O_CREAT | O_CLOEXEC | O_NOFOLLOW, 0600);
	if (l >= 0) flock(l, LOCK_EX);
	int fd = open(p, O_RDWR | O_CLOEXEC | O_NOFOLLOW | (create ? O_CREAT : 0), 0600);
	*existed = false;
	if (fd < 0) SETERR(2);
	else if (!flock(fd, LOCK_EX | LOCK_NB)) {
		Named h0 = {0x4e616d65, type, 0, 0, {0}};
		if (!create) { unlink(p); close(fd); fd = -1; SETERR(2); }
		else if (ftruncate(fd, 0) || ftruncate(fd, 4096) || pwrite(fd, &h0, sizeof h0, 0) != sizeof h0) { close(fd); fd = -1; SETERR(8); }
		else flock(fd, LOCK_SH);
	} else {
		uint32_t head[2] = {0};
		flock(fd, LOCK_SH);
		if (pread(fd, head, 8, 0) != 8 || head[1] != (uint32_t)type) { close(fd); fd = -1; SETERR(6); }
		else *existed = true;
	}
	if (l >= 0) close(l);
	if (fd >= 0) { *path = strdup(p); share_seq(); }
	return fd;
}
void shared_close(int fd, const char *path) {
	if (!flock(fd, LOCK_EX | LOCK_NB)) { // dernier : le nom disparait, ses donnees aussi
		unlink(path);
		char d[420];
		snprintf(d, sizeof d, "%s", path);
		char *s = strrchr(d, '/');
		if (s && s[1] == 'n') { s[1] = 'd'; unlink(d); }
	}
	close(fd);
}
static HANDLE obj_named(int type, const char *name, bool create, State init, bool *existed) {
	HANDLE h;
	Obj *o;
	*existed = false;
	if (!name) {
		o = obj_new(type, &h);
		o->local.count = init.count; o->local.max = init.max; o->local.manual = init.manual; o->local.owner = init.owner; o->local.recur = init.recur;
		SETERR(0);
		return h;
	}
	char *path = NULL;
	int fd = shared_open(name, type, create, existed, &path);
	if (fd < 0) return NULL;
	Named *m = mmap(NULL, 4096, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
	if (m == MAP_FAILED) { close(fd); free(path); SETERR(8); return NULL; }
	if (!*existed) { m->st.count = init.count; m->st.max = init.max; m->st.manual = init.manual; m->st.recur = init.recur; m->st.owner = init.owner; }
	o = obj_new(type, &h);
	o->st = &m->st; o->name_fd = fd; o->name_path = path;
	SETERR(*existed ? 183 : 0);
	return h;
}
static HANDLE mk_event(const char *name, BOOL manual, BOOL init) { bool ex; return obj_named(H_EVENT, name, true, (State){.count = init != 0, .manual = manual != 0}, &ex); }
static HANDLE open_named(int type, const char *name) { bool ex; if (!name) { SETERR(87); return NULL; } return obj_named(type, name, false, (State){0}, &ex); }
#define NAMED(T, W_, A_, type) \
	W(HANDLE, W_, DWORD a, BOOL i, const wchar16 *name) { (void)a; (void)i; char *n = u8dup(name); HANDLE h = open_named(type, n); free(n); return h; } \
	W(HANDLE, A_, DWORD a, BOOL i, const char *name) { (void)a; (void)i; return open_named(type, name); }
NAMED(event, OpenEventW, OpenEventA, H_EVENT)
NAMED(mutex, OpenMutexW, OpenMutexA, H_MUTEX)
NAMED(sem, OpenSemaphoreW, OpenSemaphoreA, H_SEM)
W(HANDLE, CreateEventA, void *sa, BOOL manual, BOOL init, const char *name) { (void)sa; return mk_event(name, manual, init); }
W(HANDLE, CreateEventW, void *sa, BOOL manual, BOOL init, const wchar16 *name) { (void)sa; char *n = u8dup(name); HANDLE h = mk_event(n, manual, init); free(n); return h; }
W(HANDLE, CreateEventExW, void *sa, const wchar16 *name, DWORD f, DWORD a) { (void)a; return w_CreateEventW(sa, f & 1, f & 2, name); }
W(HANDLE, CreateEventExA, void *sa, const char *name, DWORD f, DWORD a) { (void)a; return w_CreateEventA(sa, f & 1, f & 2, name); }
void event_set(HANDLE h, int v) { Obj *o = obj_get(h, H_EVENT); if (o) { o->st->count = v; if (v) signaler(o); } }
static BOOL ev_set(HANDLE h, int v) { if (!obj_get(h, H_EVENT)) return 0; event_set(h, v); return 1; }
W(BOOL, SetEvent, HANDLE h) { return ev_set(h, 1); }
W(BOOL, ResetEvent, HANDLE h) { return ev_set(h, 0); }
W(BOOL, PulseEvent, HANDLE h) { // ceux qui attendent passent, l'evenement reste baisse
	Obj *o = obj_get(h, H_EVENT);
	if (!o) return 0;
	if (o->st != &o->local || nwait) { event_set(h, 1); sched_yield(); return ev_set(h, 0); }
	Reveils r;
	r.n = 0;
	pthread_mutex_lock(&wl);
	o->st->count = 1;
	distribuer(o, &r);
	o->st->count = 0;
	pthread_mutex_unlock(&wl);
	lever(&r);
	return 1;
}
static HANDLE mk_mutex(const char *name, BOOL own) {
	bool ex;
	uint32_t me = teb()->tid;
	return obj_named(H_MUTEX, name, true, (State){.owner = own ? me : 0, .recur = own ? 1 : 0}, &ex);
}
W(HANDLE, CreateMutexA, void *sa, BOOL own, const char *name) { (void)sa; return mk_mutex(name, own); }
W(HANDLE, CreateMutexW, void *sa, BOOL own, const wchar16 *name) { (void)sa; char *n = u8dup(name); HANDLE h = mk_mutex(n, own); free(n); return h; }
W(HANDLE, CreateMutexExW, void *sa, const wchar16 *name, DWORD f, DWORD a) { (void)a; return w_CreateMutexW(sa, f & 1, name); }
W(HANDLE, CreateMutexExA, void *sa, const char *name, DWORD f, DWORD a) { (void)a; return w_CreateMutexA(sa, f & 1, name); }
static bool release_mutex(Obj *o) {
	State *s = o->st;
	if (s->owner != (uint32_t)teb()->tid) { SETERR(288); return false; }
	if (!--s->recur) { s->owner = 0; signaler(o); }
	return true;
}
W(BOOL, ReleaseMutex, HANDLE h) { Obj *o = obj_get(h, H_MUTEX); return o && release_mutex(o); }
static HANDLE mk_sem(const char *name, int init, int max) {
	bool ex;
	if (max <= 0 || init < 0 || init > max) { SETERR(87); return NULL; }
	return obj_named(H_SEM, name, true, (State){.count = init, .max = max}, &ex);
}
W(HANDLE, CreateSemaphoreA, void *sa, int init, int max, const char *name) { (void)sa; return mk_sem(name, init, max); }
W(HANDLE, CreateSemaphoreW, void *sa, int init, int max, const wchar16 *name) { (void)sa; char *n = u8dup(name); HANDLE h = mk_sem(n, init, max); free(n); return h; }
W(HANDLE, CreateSemaphoreExW, void *sa, int init, int max, const wchar16 *name, DWORD f, DWORD a) { (void)f; (void)a; return w_CreateSemaphoreW(sa, init, max, name); }
W(HANDLE, CreateSemaphoreExA, void *sa, int init, int max, const char *name, DWORD f, DWORD a) { (void)f; (void)a; return w_CreateSemaphoreA(sa, init, max, name); }
static bool release_sem(Obj *o, int n, int32_t *prev) {
	State *s = o->st;
	int c = s->count;
	do if (n <= 0 || c > s->max - n) { SETERR(298); return false; }
	while (!atomic_compare_exchange_weak(&s->count, &c, c + n));
	if (prev) *prev = c;
	signaler(o);
	return true;
}
W(BOOL, ReleaseSemaphore, HANDLE h, int n, int32_t *prev) { Obj *o = obj_get(h, H_SEM); return o && release_sem(o, n, prev); }
W(DWORD, SignalObjectAndWait, HANDLE sig, HANDLE w, DWORD ms, BOOL a) {
	Obj *o = obj_get(sig, 0);
	if (!o) return ~0u;
	if (o->type == H_EVENT) event_set(sig, 1);
	else if (o->type == H_SEM) { if (!release_sem(o, 1, NULL)) return ~0u; }
	else if (o->type == H_MUTEX) { if (!release_mutex(o)) return ~0u; }
	else { SETERR(6); return ~0u; }
	return a ? apc_wait(1, &w, false, ms) : wait_many(1, &w, false, ms);
}

// --- travaux (jobs) : une liste de processus, tues ensemble si on le demande -------------------
typedef struct { uint32_t *pids; int n; uint32_t limits; } Job;
static HANDLE mk_job(void) { HANDLE h; Obj *o = obj_new(H_JOB, &h); o->data = calloc(1, sizeof(Job)); SETERR(0); return h; }
W(HANDLE, CreateJobObjectW, void *sa, const wchar16 *name) { (void)sa; (void)name; return mk_job(); }
W(HANDLE, CreateJobObjectA, void *sa, const char *name) { (void)sa; (void)name; return mk_job(); }
W(BOOL, AssignProcessToJobObject, HANDLE job, HANDLE p) {
	Obj *j = obj_get(job, H_JOB);
	if (!j) return 0;
	uint32_t pid = getpid();
	if (p != (HANDLE)-1) { Obj *o = obj_get(p, H_PROCESS); if (!o) return 0; pid = o->count; }
	Job *b = j->data;
	b->pids = realloc(b->pids, (b->n + 1) * 4);
	b->pids[b->n++] = pid;
	return 1;
}
W(BOOL, SetInformationJobObject, HANDLE job, int cls, const uint8_t *info, DWORD n) {
	Obj *j = obj_get(job, H_JOB);
	if (!j) return 0;
	if ((cls == 2 || cls == 9) && n >= 20) memcpy(&((Job *)j->data)->limits, info + 16, 4); // JOBOBJECT_*_LIMIT_INFORMATION
	return 1;
}
static void job_kill(Job *b, int code) { for (int i = 0; i < b->n; i++) if (b->pids[i] != (uint32_t)getpid()) kill(b->pids[i], SIGKILL); (void)code; }
void job_free(void *p) { Job *b = p; if (!b) return; if (b->limits & 0x2000) job_kill(b, 0); free(b->pids); free(b); }
W(BOOL, TerminateJobObject, HANDLE job, unsigned code) { Obj *j = obj_get(job, H_JOB); if (!j) return 0; job_kill(j->data, code); return 1; }
W(BOOL, IsProcessInJob, HANDLE p, HANDLE job, BOOL *in) { (void)p; (void)job; *in = 0; return 1; }
W(BOOL, QueryInformationJobObject, HANDLE job, int cls, void *b, DWORD n, DWORD *ret) { (void)job; (void)cls; memset(b, 0, n); if (ret) *ret = n; return 1; }

static HANDLE mk_timer(bool manual) { HANDLE h; Obj *o = obj_new(H_TIMER, &h); o->manual = manual; return h; }
W(HANDLE, CreateWaitableTimerW, void *sa, BOOL manual, const wchar16 *n) { (void)sa; (void)n; return mk_timer(manual); }
W(HANDLE, CreateWaitableTimerA, void *sa, BOOL manual, const char *n) { (void)sa; (void)n; return mk_timer(manual); }
W(HANDLE, CreateWaitableTimerExW, void *sa, const wchar16 *n, DWORD flags, DWORD a) { (void)sa; (void)n; (void)a; return mk_timer(flags & 1); }
W(BOOL, SetWaitableTimer, HANDLE h, const int64_t *due, long period, void *fn, void *arg, BOOL resume) {
	(void)fn; (void)arg; (void)resume;
	Obj *o = obj_get(h, H_TIMER);
	if (!o) return 0;
	int64_t d = *due;
	uint64_t wait = d <= 0 ? (uint64_t)-d * 100 : 0;
	if (d > 0) { int64_t diff = d - (int64_t)filetime_of(now_ns(CLOCK_REALTIME) / 1000000000, now_ns(CLOCK_REALTIME) % 1000000000); wait = diff > 0 ? diff * 100 : 0; }
	o->count = 0; o->period = period * 1000000ull; o->due = mono() + wait + 1;
	wake_all();
	return 1;
}
W(BOOL, CancelWaitableTimer, HANDLE h) { Obj *o = obj_get(h, H_TIMER); if (!o) return 0; o->due = 0; return 1; }
W(void, Sleep, DWORD ms) {
	if (!ms) { sched_yield(); return; }
	if (ms == ~0u) for (;;) pause();
	struct timespec t = {ms / 1000, ms % 1000 * 1000000};
	while (nanosleep(&t, &t) && errno == EINTR) {}
}
W(DWORD, SleepEx, DWORD ms, BOOL a) { if (a) return apc_wait(0, NULL, false, ms); w_Sleep(ms); return 0; }
W(BOOL, SwitchToThread, void) { sched_yield(); return 1; }

// --- fils ---------------------------------------------------------------------------------
static __thread Obj *self_obj;
static __thread HANDLE self_h;
static pthread_mutex_t threads = PTHREAD_MUTEX_INITIALIZER;
typedef struct Start { DWORD (WINAPI *fn)(void *); void *arg; unsigned (WINAPI *crt)(void *); Obj *o; HANDLE h; void *stack; size_t size; _Atomic uint32_t suspend, started; uint32_t tid, no; Teb *teb; _Atomic bool lache; struct Start *suite; } Start; // lache : le createur ne le lit plus
Obj *current_thread_obj(void) {
	if (!self_obj) { self_obj = obj_new(H_THREAD, &self_h); self_obj->tid = teb()->tid; self_obj->teb = teb(); }
	return self_obj;
}
// Fils termines : leur pile et leur TEB resservent au suivant, une fois que le noyau ne connait plus le fil.
static Start *finis;
static int nfinis;
static bool parti(const Start *s) { return syscall(SYS_tgkill, getpid(), s->tid, 0) < 0 && errno == ESRCH; }
static void rendre_teb(Teb *t) {
	if (!t) return;
	for (int i = 0; i < 64; i++) free(t->tls[i]);
	free(t->tls); free(t->expansion); free(t);
}
// Sous « threads ». Rend une pile de cette taille, deja protegee, ou NULL ; au-dela de 8 en reserve, les autres sont rendues au noyau.
static void *pile_libre(size_t size) {
	void *pile = NULL;
	for (Start **p = &finis, *s; (s = *p);) {
		bool sert = !pile && s->size == size;
		if ((!sert && nfinis <= 8) || !s->lache || !parti(s)) { p = &s->suite; continue; }
		*p = s->suite; nfinis--;
		rendre_teb(s->teb);
		if (sert) pile = s->stack; else munmap((char *)s->stack - 0x1000, s->size + 0x1000);
		free(s);
	}
	return pile;
}
static __thread Start *mon_depart;
static __attribute__((noreturn)) void thread_end(uint32_t code) {
	fls_thread_exit();
	pe_notify(3); // DLL_THREAD_DETACH
	fen_thread_gone(teb()->tid);
	if (self_obj) {
		pthread_mutex_lock(&wl);
		self_obj->exit_code = code; self_obj->count = 1;
		pthread_mutex_unlock(&wl);
		wake_all();
	}
	heap_thread_exit();
	stack_t alt, non = {.ss_flags = SS_DISABLE};
	if (!sigaltstack(NULL, &alt) && !(alt.ss_flags & SS_DISABLE) && !sigaltstack(&non, NULL)) free(alt.ss_sp); // celle de seh_thread_init
	if (mon_depart) {
		mon_depart->tid = teb()->tid; mon_depart->teb = teb();
		self_obj->teb = NULL; self_obj->data = NULL;
		obj_lache(self_obj);
		pthread_mutex_lock(&threads);
		mon_depart->suite = finis; finis = mon_depart; nfinis++;
		pthread_mutex_unlock(&threads);
	}
	pthread_exit(NULL);
}
static void *thread_main(void *p) {
	Start *s = p;
	teb_setup(s->stack, (char *)s->stack + s->size);
	seh_thread_init();
	self_obj = s->o;
	mon_depart = s;
	s->no = s->o->tid = teb()->tid; s->o->teb = teb();
	s->started = 1;
	futex(&s->started, FUTEX_WAKE, 1, NULL);
	while (s->suspend) futex(&s->suspend, FUTEX_WAIT, 1, NULL);
	tls_thread_init();
	pe_notify(2); // DLL_THREAD_ATTACH
	thread_end(s->fn(s->arg));
}
HANDLE thread_create(size_t stack, void *fn, void *arg, DWORD flags, DWORD *tid) {
	Start *s = calloc(1, sizeof *s);
	HANDLE h;
	Obj *o = obj_new(H_THREAD, &h);
	o->refs++; // le fil garde son objet
	o->exit_code = 259;
	s->fn = fn; s->arg = arg; s->o = o; s->h = h;
	s->suspend = (flags & 4) != 0;
	o->data = s;
	size_t need = exe_module ? *(uintptr_t *)(exe_module->base + *(uint32_t *)(exe_module->base + 0x3c) + 24 + 72) : 0; // reserve de pile de l'en-tete
	s->size = flags & 0x10000 && stack ? stack : stack > need ? stack : need;
	if (s->size < 1 << 20) s->size = 1 << 20;
	if (s->size > 1 << 28) s->size = 1 << 28;
	s->size = (s->size + 0x1ffff) & ~0xffffull;
	pthread_mutex_lock(&threads);
	s->stack = pile_libre(s->size);
	pthread_mutex_unlock(&threads);
	if (!s->stack) {
		uint8_t *m = mmap(NULL, s->size + 0x1000, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
		if (m == MAP_FAILED) { SETERR(8); return NULL; }
		mprotect(m, 0x1000, PROT_NONE); // page de garde
		s->stack = m + 0x1000;
	}
	pthread_attr_t a;
	pthread_attr_init(&a);
	pthread_attr_setstack(&a, s->stack, s->size);
	pthread_attr_setdetachstate(&a, PTHREAD_CREATE_DETACHED);
	pthread_t t;
	pthread_mutex_lock(&threads);
	int r = pthread_create(&t, &a, thread_main, s);
	pthread_mutex_unlock(&threads);
	pthread_attr_destroy(&a);
	if (r) { SETERR(8); return NULL; }
	while (!s->started) futex(&s->started, FUTEX_WAIT, 0, NULL);
	if (tid) *tid = s->no;
	s->lache = true;
	return h;
}
W(HANDLE, CreateThread, void *sa, size_t stack, void *fn, void *arg, DWORD flags, DWORD *tid) { (void)sa; return thread_create(stack, fn, arg, flags, tid); }
W(HANDLE, CreateRemoteThreadEx, HANDLE p, void *sa, size_t stack, void *fn, void *arg, DWORD flags, void *attr, DWORD *tid) { (void)p; (void)sa; (void)attr; return thread_create(stack, fn, arg, flags, tid); }
W(DWORD, ResumeThread, HANDLE h) {
	Obj *o = obj_get(h, H_THREAD);
	if (!o) return ~0u;
	Start *s = o->data;
	if (!s || !s->suspend) return 0;
	s->suspend = 0;
	futex(&s->suspend, FUTEX_WAKE, 1, NULL);
	return 1;
}
W(DWORD, SuspendThread, HANDLE h) { (void)h; SETERR(120); return ~0u; }
W(void, ExitThread, DWORD code) { thread_end(code); }
W(void, FreeLibraryAndExitThread, HANDLE m, DWORD code) { (void)m; thread_end(code); }
W(BOOL, TerminateThread, HANDLE h, DWORD c) { (void)h; (void)c; SETERR(120); return 0; }
W(BOOL, GetExitCodeThread, HANDLE h, DWORD *c) { if (h == (HANDLE)-2) { *c = 259; return 1; } Obj *o = obj_get(h, H_THREAD); if (!o) return 0; *c = o->count ? o->exit_code : 259; return 1; }
W(HANDLE, GetCurrentThread, void) { return (HANDLE)-2; }
W(HANDLE, GetCurrentProcess, void) { return (HANDLE)-1; }
W(DWORD, GetCurrentThreadId, void) { return teb()->tid; }
W(DWORD, GetCurrentProcessId, void) { return getpid(); }
W(DWORD, GetThreadId, HANDLE h) { if (h == (HANDLE)-2) return teb()->tid; Obj *o = obj_get(h, H_THREAD); return o ? o->tid : 0; }
W(DWORD, GetProcessId, HANDLE h) { if (h == (HANDLE)-1) return getpid(); Obj *o = obj_get(h, H_PROCESS); return o ? o->count : 0; }
W(HANDLE, OpenThread, DWORD a, BOOL i, DWORD tid) { (void)a; (void)i; if (tid == teb()->tid) { HANDLE h; Obj *o = obj_new(H_THREAD, &h); o->tid = tid; return h; } SETERR(87); return NULL; }
W(BOOL, SetThreadPriority, HANDLE h, int p) { (void)h; (void)p; return 1; }
W(int, GetThreadPriority, HANDLE h) { (void)h; return 0; }
W(BOOL, SetThreadPriorityBoost, HANDLE h, BOOL b) { (void)h; (void)b; return 1; }
W(BOOL, SetPriorityClass, HANDLE h, DWORD p) { (void)h; (void)p; return 1; }
W(DWORD, GetPriorityClass, HANDLE h) { (void)h; return 0x20; }
W(DWORD, SetThreadExecutionState, DWORD f) { (void)f; return 0x80000000; }
W(long, SetThreadDescription, HANDLE h, const wchar16 *n) { (void)h; (void)n; return 0; }
W(DWORD, SetThreadIdealProcessor, HANDLE h, DWORD p) { (void)h; (void)p; return 0; }
W(BOOL, SetThreadStackGuarantee, DWORD *n) { if (n) *n = 0; return 1; }
W(void, GetCurrentThreadStackLimits, uintptr_t *lo, uintptr_t *hi) { *lo = (uintptr_t)teb()->stack_limit; *hi = (uintptr_t)teb()->stack_base; }
W(void, FlushProcessWriteBuffers, void) { syscall(SYS_membarrier, 1, 0); }

// TLS (FLS et fibres : fibres.c)
static uint8_t tls_used[1088];
W(DWORD, TlsAlloc, void) {
	for (int i = 0; i < 1088; i++) if (!__atomic_exchange_n(&tls_used[i], 1, __ATOMIC_SEQ_CST)) { SETERR(0); if (i < 64) teb()->slots[i] = 0; else teb()->expansion[i - 64] = 0; return i; }
	SETERR(8);
	return ~0u;
}
W(BOOL, TlsFree, DWORD i) { if (i >= 1088) return 0; tls_used[i] = 0; return 1; }
W(void *, TlsGetValue, DWORD i) { SETERR(0); if (i < 64) return teb()->slots[i]; if (i < 1088) return teb()->expansion[i - 64]; SETERR(87); return NULL; }
W(BOOL, TlsSetValue, DWORD i, void *v) { if (i < 64) teb()->slots[i] = v; else if (i < 1088) teb()->expansion[i - 64] = v; else return 0; return 1; }

// --- temps ---------------------------------------------------------------------------------
W(uint64_t, GetTickCount64, void) { return now_ns(CLOCK_BOOTTIME) / 1000000; }
W(DWORD, GetTickCount, void) { return now_ns(CLOCK_BOOTTIME) / 1000000; }
W(BOOL, QueryPerformanceCounter, uint64_t *v) { *v = mono() / 100; return 1; }
W(BOOL, QueryPerformanceFrequency, uint64_t *v) { *v = 10000000; return 1; }
W(void, QueryUnbiasedInterruptTime, uint64_t *v) { *v = mono() / 100; }
W(void, GetSystemTimeAsFileTime, uint64_t *ft) { struct timespec t; clock_gettime(CLOCK_REALTIME, &t); *ft = filetime_of(t.tv_sec, t.tv_nsec); }
ALIAS(GetSystemTimePreciseAsFileTime, w_GetSystemTimeAsFileTime)
typedef struct { uint16_t y, m, dow, d, h, min, s, ms; } SysTime;
static void systime(uint64_t ft, SysTime *s, bool local) {
	time_t t = ft / 10000000 - 11644473600ll;
	struct tm m;
	if (local) localtime_r(&t, &m); else gmtime_r(&t, &m);
	*s = (SysTime){m.tm_year + 1900, m.tm_mon + 1, m.tm_wday, m.tm_mday, m.tm_hour, m.tm_min, m.tm_sec, ft / 10000 % 1000};
}
W(void, GetSystemTime, SysTime *s) { uint64_t f; w_GetSystemTimeAsFileTime(&f); systime(f, s, false); }
W(void, GetLocalTime, SysTime *s) { uint64_t f; w_GetSystemTimeAsFileTime(&f); systime(f, s, true); }
W(BOOL, FileTimeToSystemTime, const uint64_t *f, SysTime *s) { if (*f >> 63) return 0; systime(*f, s, false); return 1; }
W(BOOL, SystemTimeToFileTime, const SysTime *s, uint64_t *f) {
	struct tm m = {.tm_year = s->y - 1900, .tm_mon = s->m - 1, .tm_mday = s->d, .tm_hour = s->h, .tm_min = s->min, .tm_sec = s->s};
	if (s->m < 1 || s->m > 12 || s->d < 1 || s->d > 31 || s->h > 23) { SETERR(87); return 0; }
	*f = filetime_of(timegm(&m), s->ms * 1000000);
	return 1;
}
static int64_t tz_off(void) { time_t t = time(NULL); struct tm m; localtime_r(&t, &m); return m.tm_gmtoff * 10000000ll; }
W(BOOL, FileTimeToLocalFileTime, const uint64_t *u, uint64_t *l) { *l = *u + tz_off(); return 1; }
W(BOOL, LocalFileTimeToFileTime, const uint64_t *l, uint64_t *u) { *u = *l - tz_off(); return 1; }
W(BOOL, FileTimeToDosDateTime, const uint64_t *f, uint16_t *date, uint16_t *tm) {
	SysTime s;
	systime(*f, &s, false);
	if (s.y < 1980) return 0;
	*date = (s.y - 1980) << 9 | s.m << 5 | s.d; *tm = s.h << 11 | s.min << 5 | s.s / 2;
	return 1;
}
W(BOOL, DosDateTimeToFileTime, uint16_t date, uint16_t tm, uint64_t *f) {
	SysTime s = {1980 + (date >> 9), date >> 5 & 15, 0, date & 31, tm >> 11, tm >> 5 & 63, (tm & 31) * 2, 0};
	return w_SystemTimeToFileTime(&s, f);
}
W(long, CompareFileTime, const uint64_t *a, const uint64_t *b) { return *a < *b ? -1 : *a > *b; }
W(BOOL, GetProcessTimes, HANDLE h, uint64_t *create, uint64_t *ex, uint64_t *kernel, uint64_t *user) {
	(void)h;
	struct rusage r;
	getrusage(RUSAGE_SELF, &r);
	w_GetSystemTimeAsFileTime(create);
	*ex = 0;
	*kernel = r.ru_stime.tv_sec * 10000000ull + r.ru_stime.tv_usec * 10;
	*user = r.ru_utime.tv_sec * 10000000ull + r.ru_utime.tv_usec * 10;
	return 1;
}
W(BOOL, GetThreadTimes, HANDLE h, uint64_t *create, uint64_t *ex, uint64_t *kernel, uint64_t *user) {
	(void)h;
	struct rusage r;
	getrusage(RUSAGE_THREAD, &r);
	w_GetSystemTimeAsFileTime(create);
	*ex = 0;
	*kernel = r.ru_stime.tv_sec * 10000000ull + r.ru_stime.tv_usec * 10;
	*user = r.ru_utime.tv_sec * 10000000ull + r.ru_utime.tv_usec * 10;
	return 1;
}
W(BOOL, QueryProcessCycleTime, HANDLE h, uint64_t *c) { (void)h; *c = __builtin_ia32_rdtsc(); return 1; }
ALIAS(QueryThreadCycleTime, w_QueryProcessCycleTime)

// --- processus -----------------------------------------------------------------------------
EXPORT("ExitProcess", w_ExitProcess)
void WINAPI w_ExitProcess(uint32_t code) {
	static _Atomic int once;
	static __thread bool here;
	if (getenv("PASSERELLE_DEBUG")) fprintf(stderr, "ExitProcess(%u) depuis %p%s\n", code, __builtin_return_address(0), here ? " (rappele pendant la fermeture)" : "");
	if (here) { fflush(NULL); _exit(code & 255); } // rappele par la fermeture elle-meme : sortir tout de suite
	if (atomic_exchange(&once, 1)) { if (self_obj) thread_end(code); pause(); }
	here = true;
	pe_notify(0); // DLL_PROCESS_DETACH
	crt_exit_flush();
	fflush(NULL);
	_exit(code > 255 && !(code & 255) ? 255 : code & 255);
}
W(BOOL, TerminateProcess, HANDLE h, unsigned code) {
	if (h == (HANDLE)-1) { fflush(NULL); _exit(code & 255); }
	Obj *o = obj_get(h, H_PROCESS);
	return o && !kill(o->count, SIGKILL);
}
W(BOOL, GetExitCodeProcess, HANDLE h, DWORD *c) {
	if (h == (HANDLE)-1) { *c = 259; return 1; }
	Obj *o = obj_get(h, H_PROCESS);
	if (!o) return 0;
	*c = ready(o, 0, false, NULL) ? o->exit_code : 259;
	return 1;
}
W(HANDLE, OpenProcess, DWORD a, BOOL i, DWORD pid) { (void)a; (void)i; if (pid == (DWORD)getpid()) return (HANDLE)-1;
	if (pid <= 1 || pid > 0x7fffffff || kill(pid, 0) || process_over(pid)) { SETERR(87); return NULL; } // seuls les programmes du meme bac a sable sont visibles
	HANDLE h;
	Obj *o = obj_new(H_PROCESS, &h);
	o->count = pid; o->max = 1; o->flags = 1;
	return h;
}
W(void, RaiseFailFastException, void *r, void *c, DWORD f) { (void)r; (void)c; (void)f; fprintf(stderr, "passerelle : arret immediat demande par le programme\n"); _exit(3); }
typedef struct { uint32_t cb; wchar16 *reserved, *desktop, *title; uint32_t x, y, xs, ys, xc, yc, fill, flags; uint16_t show, cb2; void *r2; HANDLE in, out, err; } StartupInfo;
// Dans le fils : son environnement Windows et sa ligne de commande exacte, lus par noyau_init.
static void pass_env(const char *cmdline, const wchar16 *env, DWORD flags) {
	int fd = memfd_create("env", 0);
	if (fd < 0) return;
	dprintf(fd, "=CMDLINE=%s%c", cmdline, 0);
	if (!env) for (int i = 0; i < nenv; i++) dprintf(fd, "%s%c", envv[i], 0);
	else if (flags & 0x400) for (const wchar16 *p = env; *p; p += wlen(p) + 1) { char *s = u8dup(p); dprintf(fd, "%s%c", s, 0); free(s); }
	else for (const char *p = (const char *)env; *p; p += strlen(p) + 1) dprintf(fd, "%s%c", p, 0);
	char n[12];
	snprintf(n, sizeof n, "%d", fd);
	setenv("PASSERELLE_ENVFD", n, 1);
}
// Premier mot d'une ligne de commande ; rend la suite.
static const char *first_word(const char *s, char *out, size_t n) {
	size_t o = 0;
	while (*s == ' ' || *s == '\t') s++;
	for (bool q = false; *s && (q || (*s != ' ' && *s != '\t')); s++) if (*s == '"') q = !q; else if (o + 1 < n) out[o++] = *s;
	out[o] = 0;
	while (*s == ' ' || *s == '\t') s++;
	return s;
}
static bool is_file(const char *p) { struct stat st; return !stat(p, &st) && S_ISREG(st.st_mode); }
static bool est_cmd(const char *p, const char *base) { // notre cmd.exe (cmd.c) : aucun fichier de ce nom, ou celui, vide, de System32
	struct stat st;
	return (!strcasecmp(base, "cmd") || !strcasecmp(base, "cmd.exe")) && (stat(p, &st) || (S_ISREG(st.st_mode) && !st.st_size));
}
// Lance un autre programme Windows par une nouvelle passerelle (memes droits, meme bac a sable). io : descripteurs imposes.
const char *outil_nom(const char *program);
static BOOL create_process(const char *app, const char *cmd, const char *dir, const wchar16 *env, DWORD flags, BOOL inherit, const StartupInfo *si, void **pi, const int *io) {
	char *args[256], *copy = strdup(cmd ? cmd : app), *o = copy;
	int n = 0;
	for (const char *p = copy; *p && n < 250;) { // decoupage selon les regles de Windows
		while (*p == ' ' || *p == '\t') p++;
		if (!*p) break;
		args[n++] = o;
		bool q = false;
		while (*p && (q || (*p != ' ' && *p != '\t'))) {
			int bs = 0;
			while (*p == '\\') { p++; bs++; }
			if (*p == '"') { for (int i = 0; i < bs / 2; i++) *o++ = '\\'; if (bs & 1) *o++ = '"'; else q = !q; p++; }
			else { for (int i = 0; i < bs; i++) *o++ = '\\'; if (*p && (q || (*p != ' ' && *p != '\t'))) *o++ = *p++; }
		}
		if (*p) p++;
		*o++ = 0;
	}
	char path[4096], test[4200];
	const char *name = app ? app : n ? args[0] : "";
	win2lin(name, path, sizeof path);
	if (!is_file(path)) { snprintf(test, sizeof test, "%s.exe", path); if (!access(test, R_OK)) snprintf(path, sizeof path, "%s", test); }
	if (!is_file(path) && exe_module) {
		snprintf(test, sizeof test, "%s", exe_module->path);
		char *s = strrchr(test, '/');
		snprintf(s ? s + 1 : test, 200, "%s%s", n ? args[0] : "", strchr(n ? args[0] : ".", '.') ? "" : ".exe");
		if (!access(test, R_OK)) snprintf(path, sizeof path, "%s", test);
	}
	const char *dirs = env_get("PATH");
	if (!is_file(path) && dirs && *name && !strpbrk(name, "\\/:")) // puis le PATH, comme Windows
		for (const char *d = dirs; *d && !is_file(path);) {
			int len = strcspn(d, ";");
			snprintf(test, sizeof test, "%.*s\\%s%s", len, d, name, strchr(name, '.') ? "" : ".exe");
			char l[4096];
			win2lin(test, l, sizeof l);
			if (len && is_file(l)) snprintf(path, sizeof path, "%s", l);
			d += len + (d[len] == ';');
		}
	const char *line = cmd ? cmd : app;
	char *argv[260], self[] = "/proc/self/exe", *tail = NULL;
	int k = 0;
	argv[k++] = self; argv[k++] = (char *)"--enfant";
	size_t l = strlen(path);
	const char *base = name + strlen(name);
	while (base > name && base[-1] != '\\' && base[-1] != '/') base--;
	if (is_file(path) && l > 4 && (!strcasecmp(path + l - 4, ".bat") || !strcasecmp(path + l - 4, ".cmd"))) {
		char w[4096], first[4096];
		lin2win(path, w, sizeof w);
		const char *rest = cmd ? first_word(cmd, first, sizeof first) : "";
		if (asprintf(&tail, "/s /c \"\"%s\" %s\"", w, rest) < 0) tail = NULL;
		argv[k++] = (char *)"--cmd"; argv[k++] = tail;
	} else if (!is_file(path) && outil_nom(base)) { // msiexec, expand, sc, schtasks (commandes.c)
		argv[k++] = (char *)"--outil"; argv[k++] = (char *)outil_nom(base);
		for (int i = 1; i < n && k < 258; i++) argv[k++] = args[i];
	} else if (est_cmd(path, base)) {
		char first[4096];
		tail = strdup(cmd ? first_word(cmd, first, sizeof first) : "");
		argv[k++] = (char *)"--cmd"; argv[k++] = tail;
	} else {
		if (!is_file(path)) { free(copy); SETERR(2); return 0; }
		argv[k++] = path;
		for (int i = 1; i < n; i++) argv[k++] = args[i];
	}
	argv[k] = NULL;
	int fd[3] = {0, 1, 2};
	HANDLE std[3];
	for (int i = 0; i < 3; i++) std[i] = w_GetStdHandle(-10 - i);
	if (si && si->flags & 0x100) { std[0] = si->in; std[1] = si->out; std[2] = si->err; }
	for (int i = 0; i < 3; i++) fd[i] = io ? io[i] : handle_to_fd(std[i]);
	(void)inherit;
	pid_t pid = fork();
	if (!pid) {
		int tmp[3];
		for (int i = 0; i < 3; i++) tmp[i] = fd[i] >= 0 ? fcntl(fd[i], F_DUPFD, 10) : -1;
		for (int i = 0; i < 3; i++) if (tmp[i] >= 0) { dup2(tmp[i], i); close(tmp[i]); }
		if (dir && *dir) { char d[4096]; win2lin(dir, d, sizeof d); if (chdir(d)) _exit(126); }
		pass_env(line, env, flags);
		execv(self, argv);
		_exit(127);
	}
	free(copy);
	free(tail);
	if (pid < 0) { set_errno_last(); return 0; }
	HANDLE hp, ht;
	Obj *p = obj_new(H_PROCESS, &hp);
	p->count = pid; p->max = 1;
	Obj *t = obj_new(H_THREAD, &ht);
	t->tid = pid; t->count = 1;
	if (pi) { struct { HANDLE p, t; uint32_t pid, tid; } r = {hp, ht, pid, pid}; memcpy(pi, &r, sizeof r); } // 24 ou 16 octets
	return 1;
}
WINAPI BOOL w_CloseHandle(HANDLE h);
// ShellExecute sur un .exe : meme lancement que CreateProcess, jamais eleve ("runas" garde les memes droits).
DWORD shell_launch(const char *verb, const char *file, const char *params, const char *dir, HANDLE *proc) {
	size_t n = file ? strlen(file) : 0;
	if (n < 4 || strcasecmp(file + n - 4, ".exe")) return 1155; // aucune application associee
	if (verb && !strcasecmp(verb, "runas")) { // un programme qui exige l'administrateur ne doit pas se relancer sans fin
		const char *d = getenv("PASSERELLE_RUNAS");
		if (d && atoi(d) >= 3) return 1223;
		char t[12];
		snprintf(t, sizeof t, "%d", d ? atoi(d) + 1 : 1);
		setenv("PASSERELLE_RUNAS", t, 1);
	}
	size_t len = n + (params ? strlen(params) : 0) + 4;
	char *cmd = malloc(len);
	snprintf(cmd, len, "\"%s\" %s", file, params ? params : "");
	void *pi[4] = {0}; // assez grand pour PROCESS_INFORMATION
	BOOL ok = create_process(file, cmd, dir, NULL, 0, false, NULL, pi, NULL);
	free(cmd);
	if (!ok) return 2;
	w_CloseHandle(pi[1]);
	if (proc) *proc = pi[0]; else w_CloseHandle(pi[0]);
	return 0;
}
W(BOOL, CreateProcessA, const char *app, char *cmd, void *a, void *b, BOOL inherit, DWORD flags, void *env, const char *dir, StartupInfo *si, void **pi) {
	(void)a; (void)b;
	return create_process(app, cmd, dir, env, flags, inherit, si, pi, NULL);
}
W(BOOL, CreateProcessW, const wchar16 *app, wchar16 *cmd, void *a, void *b, BOOL inherit, DWORD flags, void *env, const wchar16 *dir, StartupInfo *si, void **pi) {
	(void)a; (void)b;
	char *x = u8dup(app), *y = u8dup(cmd), *z = u8dup(dir);
	BOOL r = create_process(x, y, z, env, flags, inherit, si, pi, NULL);
	free(x); free(y); free(z);
	return r;
}
W(unsigned, WinExec, const char *cmd, unsigned show) { (void)show; return create_process(NULL, cmd, NULL, NULL, 0, 0, NULL, NULL, NULL) ? 33 : 2; }
// system, _popen, _spawn (crt.c) : lance une ligne de commande, descripteurs -1 = ceux du programme ; rend la poignee du processus.
HANDLE spawn_line(const char *app, const char *cmd, const char *env, int in, int out) {
	void *pi[4] = {0};
	int io[3] = {in >= 0 ? in : 0, out >= 0 ? out : 1, 2};
	if (!create_process(app, cmd, NULL, (const wchar16 *)env, 0, true, NULL, pi, io)) return NULL;
	w_CloseHandle(pi[1]);
	return pi[0];
}

// --- chaines -----------------------------------------------------------------------------
W(int, lstrlenA, const char *s) { return s ? strlen(s) : 0; }
W(int, lstrlenW, const wchar16 *s) { return s ? wlen(s) : 0; }
W(char *, lstrcpyA, char *d, const char *s) { return strcpy(d, s); }
W(wchar16 *, lstrcpyW, wchar16 *d, const wchar16 *s) { memcpy(d, s, wlen(s) * 2 + 2); return d; }
W(char *, lstrcatA, char *d, const char *s) { return strcat(d, s); }
W(wchar16 *, lstrcatW, wchar16 *d, const wchar16 *s) { memcpy(d + wlen(d), s, wlen(s) * 2 + 2); return d; }
W(char *, lstrcpynA, char *d, const char *s, int n) { if (n > 0) { int i = 0; while (i < n - 1 && s[i]) { d[i] = s[i]; i++; } d[i] = 0; } return d; }
W(wchar16 *, lstrcpynW, wchar16 *d, const wchar16 *s, int n) { if (n > 0) { int i = 0; while (i < n - 1 && s[i]) { d[i] = s[i]; i++; } d[i] = 0; } return d; }

// --- hasard -------------------------------------------------------------------------------
static bool rnd(void *p, size_t n) {
	uint8_t *b = p;
	while (n) { ssize_t r = getrandom(b, n, 0); if (r <= 0) return false; b += r; n -= r; }
	return true;
}
W(uint8_t, SystemFunction036, void *p, DWORD n) { return rnd(p, n); }
W(long, BCryptGenRandom, void *alg, void *p, DWORD n, DWORD f) { (void)alg; (void)f; return rnd(p, n) ? 0 : (long)0xc0000001; }
W(BOOL, ProcessPrng, void *p, size_t n) { return rnd(p, n); }
W(BOOL, CryptAcquireContextW, uintptr_t *h, const wchar16 *c, const wchar16 *p, DWORD t, DWORD f) { (void)c; (void)p; (void)t; (void)f; *h = 1; return 1; }
W(BOOL, CryptAcquireContextA, uintptr_t *h, const char *c, const char *p, DWORD t, DWORD f) { (void)c; (void)p; (void)t; (void)f; *h = 1; return 1; }
W(BOOL, CryptGenRandom, uintptr_t h, DWORD n, void *p) { (void)h; return rnd(p, n); }
W(BOOL, CryptReleaseContext, uintptr_t h, DWORD f) { (void)h; (void)f; return 1; }

// Sessions Windows : il n'y en a qu'une, qui ne change jamais.
W(BOOL, WTSRegisterSessionNotification, HANDLE h, DWORD f) { (void)h; (void)f; return 1; }
W(BOOL, WTSUnRegisterSessionNotification, HANDLE h) { (void)h; return 1; }
// Signatures : voir signature.c.
