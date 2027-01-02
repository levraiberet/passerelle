// Moteur d'installation MSI (msiexec.c) et msi.dll (msidll.c).
#pragma once
#include "cab.h"
#include "msibase.h"

typedef struct { char *name, *value; } Prop;
typedef struct { const char *name, *parent; int level; bool was, on; } Feat;
typedef struct { const char *name, *id, *dir, *cond, *key; int attrs; bool was, on, off; } Comp;
typedef struct Tx Tx; // journal d'annulation
typedef struct Msi {
	MsiDb *db;
	char path[4096];   // paquet, chemin Linux
	Prop *prop;
	int nprop;
	Feat *feat;
	int nfeat;
	Comp *comp;
	int ncomp;
	bool admin, costed, x64, is_client; // is_client : ouvert par un programme (MsiOpenPackage)
	int ui;            // 2 muet, 3 progression, 5 complet
	const char *deferred, *data; // action differee en cours et son CustomActionData
	int runmode;       // 0, 16 differe, 17 annulation, 18 validation
	Tx *tx;
	FILE *log;
	unsigned long handle;
} Msi;

Msi *msi_open_session(const char *lin, const char *cmdline_props, int ui, int *err);
void msi_close_session(Msi *s);
const char *msi_prop(Msi *s, const char *name); // "" si absente
void msi_set_prop(Msi *s, const char *name, const char *value);
int msi_condition(Msi *s, const char *expr); // 0 faux, 1 vrai, 2 vide, 3 erreur
// Texte « [Propriete] » : fields[0..nfields] sont les champs d'un enregistrement (peuvent etre NULL). *len compte les \0 de [~].
char *msi_format(Msi *s, const char *text, const char *const *fields, int nfields, size_t *len);
int msi_do_action(Msi *s, const char *name); // code d'erreur Windows
void msi_message(Msi *s, int type, const char *text);
int msi_install(const char *what, const char *props, int ui, int mode); // mode : 'i', 'x', 'a', 'f'
const char *msi_target_of(Msi *s, const char *dir);
void msi_set_target(Msi *s, const char *dir, const char *path);
int msi_package_bits(const char *lin);    // 32, 64 ou 0 si illisible
bool msi_cached_package(const char *code, char *lin, size_t n);

unsigned long msidll_session_handle(Msi *s);
void msidll_release(unsigned long h);

// registre en UTF-8, vue 0x100 (64 bits) ou 0x200 (32 bits) ; racine 0 HKCR, 1 HKCU, 2 HKLM, 3 HKU
bool msi_reg_get(int root, const char *key, const char *name, int view, uint32_t *type, char *out, uint32_t *size);
char *msi_reg_str(int root, const char *key, const char *name, int view); // a liberer, NULL si absente
bool msi_reg_subkey(int root, const char *key, int index, int view, char *out, uint32_t n);
#define MSI_DATA "Software\\Microsoft\\Windows\\CurrentVersion\\Installer\\Beret"
