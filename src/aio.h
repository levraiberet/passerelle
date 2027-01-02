// Attente unique des descripteurs : operations superposees et evenements reseau (aio.c).
#pragma once
#include "noyau.h"
#include <sys/uio.h>

// Element surveille : want dit ce qu'on attend (0 : rien), ready est appele quand c'est la. Sous le verrou.
typedef struct Item { struct Item *next; int fd; uint64_t id; short (*want)(struct Item *); void (*ready)(struct Item *, short); } Item;
void aio_lock(void);
void aio_unlock(void);
void aio_add(Item *it); // sous le verrou
void aio_del(Item *it);
void aio_poke(void);    // ce qu'un element attend a change

// Operation superposee. step : 0 pas encore, 1 finie (status et bytes remplis).
typedef struct Op {
	Item it;
	HANDLE h;
	void *ov;
	short dir;
	int (*step)(struct Op *);
	void (*done)(struct Op *); // avant d'annoncer la fin (peut etre NULL)
	uint32_t status, bytes;
	// donnees propres a l'operation
	struct iovec iov[16];
	int niov, flags, stage;
	void *out; int *outlen; uint32_t *outflags;
	HANDLE other;
	uint32_t want_bytes, addr_room;
	void *apc; uint32_t tid; int (*apc_err)(int), apc_n; // routine d'achevement (apc.c), a la place de l'evenement et du port
} Op;
Op *aio_op(HANDLE h, int fd, void *ov, short dir, int (*step)(Op *));
// Lance l'operation : 1 reussie tout de suite, 0 en attente (ERROR_IO_PENDING), -1 echec (dernier code pose).
int aio_start(Op *op, uint32_t *bytes);
int aio_cancel(HANDLE h, void *ov); // ov NULL : toutes ; rend le nombre annule
uint32_t nt_of_errno(int e);
uint32_t win_of_nt(uint32_t s);
