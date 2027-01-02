// OpenGL des programmes 32 bits : Mesa n'existe qu'en 64 bits. passerelle32 (gl32_client.c) ecrit les appels GL dans un
// anneau en memoire partagee, un processus compagnon « passerelle-gl --serveur-gl » (gl32_serveur.c) les execute.
// Un anneau et un fil serveur par fil du programme qui dessine. Seules les fonctions qui rendent une valeur attendent.
#pragma once
#include "glb.h"
#include <linux/futex.h>
#include <sys/syscall.h>

#define ANNEAU (1u << 20)      // octets de commandes par fil
#define GRAND (ANNEAU / 4)     // au-dela, les donnees passent par la zone de transfert (et on attend)
#define CMAX 16                // fils dessinant en meme temps
typedef struct {
	_Atomic uint32_t tete; char p0[60];   // ecrit par le client : octets publies
	_Atomic uint32_t queue; char p1[60];  // ecrit par le serveur : octets traites
	_Atomic uint32_t dort_s, dort_c, but; char p2[52]; // but : la queue que le client endormi attend
} Anneau;
#define ANNEAU_TOUT (sizeof(Anneau) + ANNEAU)
typedef struct { uint32_t taille; uint16_t op, grand; } Cmd; // taille : octets dans l'anneau, en-tete compris ; puis les arguments
#define AL(x) (((x) + 7u) & ~7u)
#define NUL 0xFFFFFFFFu        // pointeur nul
#define DECALAGE 0xFFFFFFFEu   // pointeur = decalage dans un tampon lie : 8 octets
#define PLACE(l) ((l) == NUL ? 0u : (l) == DECALAGE ? 8u : AL(l))

// operations qui ne sont pas une fonction GL (les autres : op = I_nom)
enum { OP_SAUT = GL_NFN, OP_FIN, OP_CONTEXTE, OP_CTX_FIN, OP_TAMPON, OP_TAMPON_FIN, OP_COURANT, OP_LIT, OP_LIT_FIN,
	OP_TEXTE, OP_SOURCE, OP_CHAINES, OP_ECRIRE, OP_TABLEAUX, OP_UNIFORME, OP_SEL, OP_SEL_LIT };
typedef struct { uint32_t id; PixFmt f; int major, minor, profil, drapeaux; uint32_t partage; } OpContexte;
typedef struct { uint32_t id; PixFmt f; int w, h; } OpTampon;
typedef struct { uint32_t s, c, ok; } OpCourant;
typedef struct { uint32_t vue, fbo, tampon; int sw, sh, w, h; uint32_t flip; } OpLit; // suivi de w * h * 4 octets
typedef struct { uint32_t nom, longueur; } OpTexte;                                  // suivi du texte
typedef struct { uint32_t shader, longueur; } OpSource;                              // suivi de la source
typedef struct { uint32_t fn, objet, mode, n, octets, ret; } OpChaines;              // n chaines terminees, puis n reponses
typedef struct { uint32_t cible, nom, acces, longueur; win_u64 debut; } OpEcrire;    // suivi des donnees
typedef struct { uint32_t n, abuf, client; uint32_t octets; } OpTableaux;            // n OpTableau, puis les donnees
typedef struct { uint32_t k; int size; uint32_t type; int stride; uint8_t norm, entier; uint16_t libre; win_i64 decalage; } OpTableau;
typedef struct { uint32_t prog; int loc; uint32_t type, n; win_u64 v[16]; } OpUniforme;
typedef struct { uint32_t type, taille; } OpSel;                                     // type 0 : selection, sinon retour ; donnees
// les memes tailles des deux cotes (un entier de 64 bits s'aligne sur 4 octets en 32 bits sans win_i64)
_Static_assert(sizeof(OpTableau) == 32 && sizeof(OpTableaux) == 16 && sizeof(OpEcrire) == 24 && sizeof(OpUniforme) == 144 && sizeof(OpContexte) == 32, "fil 32/64");

typedef struct { uint32_t type, id; } Msg32;  // message de controle (socket) : 1 = nouveau canal, avec 2 descripteurs
typedef struct { uint32_t ok; uint8_t presentes[(GL_NFN + 7) / 8]; } Salut;

#define GL32_TYPES // les arguments de chaque fonction, tels qu'ils passent dans l'anneau
#include "gl32_gen.h"
#undef GL32_TYPES

static inline void futex_attend(_Atomic uint32_t *f, uint32_t v) { // 100 ms au plus
	struct { long s, ns; } t = {0, 100000000};
	syscall(SYS_futex, f, FUTEX_WAIT, v, &t, NULL, 0);
}
static inline void futex_reveille(_Atomic uint32_t *f) { syscall(SYS_futex, f, FUTEX_WAKE, 1, NULL, NULL, 0); }
