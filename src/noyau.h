// Partage entre les parties de kernel32 : poignees, tas, fichiers.
#pragma once
#include "passe.h"
enum { H_FILE = 1, H_THREAD, H_EVENT, H_MUTEX, H_SEM, H_PROCESS, H_FIND, H_MAPPING, H_TIMER, H_TOKEN, H_DIR, H_CHANGE, H_SNAP, H_JOB };
// Etat d'un evenement, mutex ou semaphore : dans l'objet, ou dans une page partagee quand il est nomme.
typedef struct { _Atomic int count; int max, manual; _Atomic uint32_t owner; int recur; } State;
typedef struct Obj {
	int type, fd;
	_Atomic int refs;
	uint32_t access, flags;
	int count, max;    // fil, processus : voir fils.c
	bool manual, delete_on_close;
	State *st, local;  // evenement, mutex, semaphore
	int name_fd;       // objet nomme : descripteur qui le garde en vie
	char *name_path;
	HANDLE port;       // port de completion associe au fichier, et sa cle
	uintptr_t key;
	uint32_t exit_code, tid;
	uint64_t due, period; // minuterie
	Teb *teb;
	void *pipe;        // tube nomme (tubes.c)
	bool skip_sync;    // pas d'annonce sur le port quand l'operation reussit tout de suite
	uint8_t nt_kind;   // peripherique ouvert par ntdll (ntdll.c)
	int autre;         // tube anonyme : bout client en attente (descripteur + 1, -1 : pris)
	void *data;        // chemin, recherche, contexte de fil
} Obj;
Obj *obj_new(int type, HANDLE *h);
Obj *obj_get(HANDLE h, int type); // type 0 : quelconque
BOOL obj_close(HANDLE h);
void obj_lache(Obj *o); // rend une reference prise sans poignee
HANDLE handle_fd(int fd, uint32_t access);
int handle_to_fd(HANDLE h);
HANDLE spawn_line(const char *app, const char *cmd, const char *env, int in, int out); // fils.c
int cmd_main(const char *tail); // cmd.c : notre cmd.exe
void wake_all(void);
void event_set(HANDLE h, int v);
void env_folders(bool inherited); // dossiers.c
void fls_thread_exit(void); // fibres.c
void io_done(Obj *o, void *ov, uint32_t status, uint32_t bytes); // fin d'une operation asynchrone : evenement et port
void port_post(HANDLE port, uint32_t bytes, uintptr_t key, void *ov, uintptr_t status);
int shared_open(const char *name, int type, bool create, bool *existed, char **path); // fils.c : objets nommes
void shared_close(int fd, const char *path);
HANDLE pipe_open(const char *name, DWORD access); // tubes.c : 0 si le nom n'est pas un tube
void pipe_close(Obj *o);
bool fd_is_pipe(int fd);          // fichiers.c
HANDLE pipe_anon(void);          // serveur d'un tube anonyme ; son bout client attend dans Obj.autre
HANDLE pipe_wrap_anon(int fd);
void afd_closing(HANDLE h);      // ntdll.c : sondages AFD d'une poignee qu'on ferme
int afd_cancel(HANDLE h, const void *io);
BOOL pipe_rw(HANDLE h, void *b, DWORD n, DWORD *done, void *ov, bool wr);
BOOL pipe_rw_apc(HANDLE h, void *b, DWORD n, void *ov, void *fn, bool wr); // ReadFileEx, WriteFileEx
BOOL pipe_peek(HANDLE h, void *b, DWORD n, DWORD *rd, DWORD *avail, DWORD *left);
void pipe_flush(HANDLE h);
BOOL net_rw(HANDLE h, int fd, void *b, DWORD n, DWORD *done, void *ov, bool wr); // reseau.c : socket superposee
void change_free(void *watch);
void snap_free(void *snap);
void dir_watch_close(Obj *o);
bool dir_watch_cancel(Obj *o);
void *heap_alloc(size_t n, bool zero);
void *heap_realloc(void *p, size_t n, bool zero);
void heap_free(void *p);
void heap_thread_exit(void); // rend les blocs gardes par ce fil
size_t heap_size(const void *p);
void *virtual_alloc(void *addr, size_t size, uint32_t type, uint32_t prot);
void *map_view(int fd, uint32_t prot, uint64_t off, size_t size);
uint32_t out_w(const char *s, wchar16 *b, uint32_t n);
uint32_t nls_upper(uint32_t c), nls_lower(uint32_t c); // nls.c
void nls_date_string(uint32_t lcid, const void *systime, bool day, bool clock, char *out, size_t n);
uint32_t out_a(const char *s, char *b, uint32_t n);
uint64_t filetime_of(int64_t sec, long nsec);
HANDLE WINAPI w_GetStdHandle(DWORD n);
HANDLE WINAPI w_GetModuleHandleW(const wchar16 *n);
HANDLE thread_create(size_t stack, void *fn, void *arg, DWORD flags, DWORD *tid);
void WINAPI w_ExitThread(DWORD code);
void WINAPI w_ExitProcess(uint32_t code);
