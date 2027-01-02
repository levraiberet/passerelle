// Un seul fil attend tous les descripteurs surveilles : aucun reveil periodique, rien ne tourne a vide.
#include "aio.h"
#include "apc.h"
#include <errno.h>
#include <poll.h>
#include <pthread.h>
#include <sys/eventfd.h>

static pthread_mutex_t lock;
__attribute__((constructor)) static void lock_init(void) { // recursif : ready() peut ajouter ou retirer des elements
	pthread_mutexattr_t a;
	pthread_mutexattr_init(&a);
	pthread_mutexattr_settype(&a, PTHREAD_MUTEX_RECURSIVE);
	pthread_mutex_init(&lock, &a);
}
static Item *items, **tail = &items;
static int wake = -1;
static uint64_t ids;
void aio_lock(void) { pthread_mutex_lock(&lock); }
void aio_unlock(void) { pthread_mutex_unlock(&lock); }
void aio_poke(void) { uint64_t one = 1; if (wake >= 0 && write(wake, &one, 8)) {} }

static void *loop(void *arg) {
	teb_setup(NULL, NULL); // les annonces (evenements, messages) passent par les fonctions Windows
	struct pollfd *p = NULL;
	Item **who = NULL;
	uint64_t *id = NULL;
	size_t cap = 0;
	for (;;) {
		aio_lock();
		size_t n = 1;
		for (Item *i = items; i; i = i->next) n++;
		if (n > cap) { cap = n * 2; p = realloc(p, cap * sizeof *p); who = realloc(who, cap * sizeof *who); id = realloc(id, cap * sizeof *id); }
		p[0] = (struct pollfd){wake, POLLIN, 0};
		size_t k = 1;
		for (Item *i = items; i; i = i->next) {
			short ev = i->want(i);
			if (ev) { p[k] = (struct pollfd){i->fd, ev, 0}; who[k] = i; id[k] = i->id; k++; }
		}
		aio_unlock();
		if (poll(p, k, -1) <= 0) continue;
		if (p[0].revents) { uint64_t x; if (read(wake, &x, 8)) {} }
		aio_lock();
		for (size_t j = 1; j < k; j++) {
			if (!p[j].revents) continue;
			Item *i = items;
			while (i && !(i == who[j] && i->id == id[j])) i = i->next; // retire entre-temps ?
			if (i) i->ready(i, p[j].revents);
		}
		aio_unlock();
	}
	return NULL;
}
static void start_thread(void) {
	static bool started;
	if (started) return;
	wake = eventfd(0, EFD_CLOEXEC | EFD_NONBLOCK);
	pthread_t t;
	pthread_attr_t a;
	pthread_attr_init(&a);
	pthread_attr_setdetachstate(&a, PTHREAD_CREATE_DETACHED);
	started = !pthread_create(&t, &a, loop, NULL);
}
void aio_add(Item *it) {
	start_thread();
	it->id = ++ids;
	it->next = NULL;
	*tail = it;
	tail = &it->next;
	aio_poke();
}
void aio_del(Item *it) {
	for (Item **p = &items; *p; p = &(*p)->next) if (*p == it) {
		*p = it->next;
		if (tail == &it->next) tail = p;
		break;
	}
	aio_poke();
}

// --- codes d'erreur -------------------------------------------------------------------------
static const struct { int e; uint32_t nt, win; } codes[] = {
	{ECONNRESET, 0xc000020d, 64}, {ECONNREFUSED, 0xc0000236, 1225}, {ECONNABORTED, 0xc0000241, 1236}, {ETIMEDOUT, 0xc00000b5, 121},
	{ENETUNREACH, 0xc000023c, 1231}, {EHOSTUNREACH, 0xc000023d, 1232}, {EPIPE, 0xc000014b, 109}, {ENOTCONN, 0xc00000b0, 233},
	{ECANCELED, 0xc0000120, 995}, {EMSGSIZE, 0x80000005, 234}, {-1, 0xc00000b1, 232},
};
uint32_t nt_of_errno(int e) { for (size_t i = 0; i < sizeof codes / sizeof *codes; i++) if (codes[i].e == e) return codes[i].nt; return 0xc0000001; }
uint32_t win_of_nt(uint32_t s) { for (size_t i = 0; i < sizeof codes / sizeof *codes; i++) if (codes[i].nt == s) return codes[i].win; return s ? 31 : 0; }

// --- operations superposees -----------------------------------------------------------------
typedef struct { uintptr_t status, high; uint32_t off, offh; HANDLE event; } Ov;
static void finish(Op *op, bool sync) {
	Ov *v = op->ov;
	Obj *o = op->h ? obj_get(op->h, 0) : NULL;
	if (op->done) op->done(op);
	if (!v) return;
	bool skip = sync && o && o->skip_sync; // SetFileCompletionNotificationModes
	HANDLE ev = op->apc ? NULL : v->event, port = o && !op->apc ? o->port : NULL;
	uintptr_t key = o ? o->key : 0;
	v->high = op->bytes;
	atomic_thread_fence(memory_order_seq_cst);
	v->status = op->status;
	if ((uintptr_t)ev & ~(uintptr_t)1) event_set((HANDLE)((uintptr_t)ev & ~(uintptr_t)1), 1);
	if (port && !((uintptr_t)ev & 1) && !skip) port_post(port, op->bytes, key, v, op->status);
	if (op->apc) {
		int err = op->status ? (int)win_of_nt(op->status) : 0;
		apc_post(op->tid, op->apc, op->apc_n ? op->apc_n : 4, err && op->apc_err ? op->apc_err(err) : err, op->bytes, (uintptr_t)v, 0);
	}
	wake_all();
}
static bool earlier(Op *op);
static short op_want(Item *it) { Op *op = (Op *)it; return earlier(op) ? 0 : op->dir; }
static void op_ready(Item *it, short ev) {
	Op *op = (Op *)it;
	if (earlier(op) || !op->step(op)) return;
	aio_del(it);
	finish(op, false);
	free(op);
}
static bool earlier(Op *op) { // les operations d'un meme sens se terminent dans l'ordre
	for (Item *i = items; i && i != &op->it; i = i->next) if (i->fd == op->it.fd && i->ready == op_ready && ((Op *)i)->dir == op->dir) return true;
	return false;
}
Op *aio_op(HANDLE h, int fd, void *ov, short dir, int (*step)(Op *)) {
	Op *op = calloc(1, sizeof *op);
	op->it.fd = fd; op->it.want = op_want; op->it.ready = op_ready;
	op->h = h; op->ov = ov; op->dir = dir; op->step = step;
	return op;
}
int aio_start(Op *op, uint32_t *bytes) {
	Ov *v = op->ov;
	HANDLE ev = op->apc ? NULL : (HANDLE)((uintptr_t)v->event & ~(uintptr_t)1); // avec une routine, hEvent est au programme
	if (ev) event_set(ev, 0);
	v->status = 0x103;
	v->high = 0;
	aio_lock();
	bool queued = false;
	for (Item *i = items; i; i = i->next) if (i->fd == op->it.fd && i->ready == op_ready && ((Op *)i)->dir == op->dir) queued = true;
	if (!queued && op->step(op)) {
		int r = 1;
		if (bytes) *bytes = op->bytes;
		if (op->status && op->status != 0x80000005) { // echec immediat : rien n'est annonce
			v->status = op->status;
			SETERR(win_of_nt(op->status));
			r = -1;
		} else {
			finish(op, true);
			if (op->status) { SETERR(234); r = -1; }
		}
		free(op);
		aio_unlock();
		return r;
	}
	aio_add(&op->it);
	aio_unlock();
	SETERR(997);
	return 0;
}
int aio_cancel(HANDLE h, void *ov) {
	int n = 0;
	aio_lock();
	for (Item *i = items, *next; i; i = next) {
		next = i->next;
		Op *op = (Op *)i;
		if (i->ready != op_ready || op->h != h || (ov && op->ov != ov)) continue;
		aio_del(i);
		op->status = 0xc0000120; op->bytes = 0; op->done = NULL;
		finish(op, false);
		free(op);
		n++;
	}
	aio_unlock();
	return n;
}
