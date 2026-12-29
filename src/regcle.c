// Registre : un arbre en memoire, garde dans C:\registre.bin, commun aux programmes. Le fichier est un journal :
// chaque ecriture y ajoute un enregistrement sous verrou, chaque lecture rattrape ce que les autres ont ajoute ;
// il est recrit quand les enregistrements perimes prennent trop de place. Vues 32 et 64 bits (WOW6432Node),
// HKEY_CLASSES_ROOT fusionne HKCU et HKLM, et les valeurs que Windows a toujours sont fournies d'office.
#include "noyau.h"
#include <sys/file.h>
#include <sys/inotify.h>
#include <time.h>

enum { R_SZ = 1, R_EXPAND = 2, R_BINARY = 3, R_DWORD = 4, R_MULTI = 7, R_QWORD = 11 };
#define DEL_VALUE 0xffffffffu
#define DEL_KEY 0xfffffffeu
typedef struct { char *name; uint32_t type, size; uint8_t *data; bool builtin; } Value; // textes en UTF-8
typedef struct Key {
	char *name;
	struct Key *parent, **sub; // sous-cles triees sans tenir compte de la casse, comme Windows
	int nsub, capsub;
	Value *val;                // valeurs dans l'ordre de creation
	int nval, capval;
	bool builtin;
	uint64_t written;          // FILETIME
	uint32_t changed[4];       // sous-cles, valeurs, sous-cles de l'arbre, valeurs de l'arbre
} Key;

static Key *top;
static pthread_mutex_t rl = PTHREAD_MUTEX_INITIALIZER;
static int lockfd = -1;
static struct { ino_t ino; off_t at; } seen; // jusqu'ou le journal est lu
static size_t records;
static bool building;

void folders_registry(void (*def)(const char *, const char *, const char *)); // dossiers.c

// --- arbre -----------------------------------------------------------------------------------------------------------
// Ordre de Windows : en majuscules (« _ » vient apres les lettres).
static int upcmp(const char *a, const char *b, size_t n) {
	for (size_t i = 0; i < n; i++) {
		int x = (uint8_t)a[i], y = (uint8_t)b[i];
		if (x >= 'a' && x <= 'z') x -= 32;
		if (y >= 'a' && y <= 'z') y -= 32;
		if (x != y) return x - y;
		if (!x) break;
	}
	return 0;
}
static int child_at(const Key *k, const char *name, size_t n, bool *found) {
	int lo = 0, hi = k->nsub;
	while (lo < hi) {
		int mid = (lo + hi) / 2, r = upcmp(k->sub[mid]->name, name, n);
		if (!r && k->sub[mid]->name[n]) r = 1;
		if (!r) { *found = true; return mid; }
		if (r < 0) lo = mid + 1; else hi = mid;
	}
	*found = false;
	return lo;
}
static void touch(Key *k, bool name) { // name : une sous-cle apparait ou disparait ; sinon une valeur
	struct timespec t;
	clock_gettime(CLOCK_REALTIME, &t);
	k->written = filetime_of(t.tv_sec, t.tv_nsec);
	k->changed[name ? 0 : 1]++;
	for (; k; k = k->parent) k->changed[name ? 2 : 3]++;
}
// Cle au bout du chemin « A\B\C », creee au besoin.
static Key *walk(const char *path, bool create) {
	Key *k = top;
	while (*path) {
		size_t n = strcspn(path, "\\");
		if (n) {
			bool found;
			int i = child_at(k, path, n, &found);
			if (!found) {
				if (!create) return NULL;
				if (k->nsub == k->capsub) k->sub = realloc(k->sub, (k->capsub = k->capsub * 2 + 4) * sizeof *k->sub);
				memmove(k->sub + i + 1, k->sub + i, (k->nsub - i) * sizeof *k->sub);
				Key *c = calloc(1, sizeof *c);
				c->name = strndup(path, n);
				c->parent = k;
				c->builtin = building;
				k->sub[i] = c;
				k->nsub++;
				if (!building) touch(c, false), touch(k, true);
			} else if (create && !building) k->sub[i]->builtin = false;
			k = k->sub[i];
		}
		path += n + (path[n] == '\\');
	}
	return k;
}
static Value *value_of(const Key *k, const char *name) {
	for (int i = 0; k && i < k->nval; i++) if (!strcasecmp(k->val[i].name, name)) return &k->val[i];
	return NULL;
}
static void put_value(Key *k, const char *name, uint32_t type, const void *data, uint32_t size) {
	Value *v = value_of(k, name);
	if (!v) {
		if (k->nval == k->capval) k->val = realloc(k->val, (k->capval = k->capval * 2 + 4) * sizeof *k->val);
		v = &k->val[k->nval++];
		*v = (Value){strdup(name), 0, 0, NULL, false};
	} else free(v->data);
	v->type = type; v->size = size; v->builtin = building;
	v->data = malloc(size + 2);
	if (size) memcpy(v->data, data, size);
	if (!building) touch(k, false);
}
static bool drop_value(Key *k, const char *name) {
	Value *v = value_of(k, name);
	if (!v) return false;
	free(v->name); free(v->data);
	int i = v - k->val;
	memmove(v, v + 1, (--k->nval - i) * sizeof *v);
	touch(k, false);
	return true;
}
static void free_tree(Key *k) {
	for (int i = 0; i < k->nsub; i++) free_tree(k->sub[i]);
	for (int i = 0; i < k->nval; i++) free(k->val[i].name), free(k->val[i].data);
	free(k->sub); free(k->val); free(k->name); free(k);
}
static void drop_key(Key *k) {
	Key *p = k->parent;
	bool found;
	int i = child_at(p, k->name, strlen(k->name), &found);
	if (!found) return;
	memmove(p->sub + i, p->sub + i + 1, (--p->nsub - i) * sizeof *p->sub);
	free_tree(k);
	touch(p, true);
}

// --- journal ---------------------------------------------------------------------------------------------------------
static void path_of(char *p, size_t n, const char *ext) { snprintf(p, n, "%s/registre.bin%s", c_root, ext); }
static void apply(const char *key, const char *name, uint32_t type, const uint8_t *data, uint32_t size) {
	char moved[4200];
	if (!strncasecmp(key, "HKCR", 4) && (!key[4] || key[4] == '\\')) { // ancien format : HKCR a part
		snprintf(moved, sizeof moved, "HKLM\\Software\\Classes%s", key + 4);
		key = moved;
	}
	records++;
	if (type == DEL_KEY) { Key *k = walk(key, false); if (k && k->parent) drop_key(k); }
	else if (type == DEL_VALUE) { Key *k = walk(key, false); if (k) drop_value(k, name); }
	else { Key *k = walk(key, true); if (name) put_value(k, name, type, data, size); }
}
// Lit les enregistrements complets de b ; rend le nombre d'octets consommes.
static size_t replay(const uint8_t *b, size_t n) {
	size_t at = 0;
	for (;;) {
		size_t p = at;
		uint32_t kl, nl, type, size;
		if (n - p < 4) return at;
		memcpy(&kl, b + p, 4); p += 4;
		if (kl > 1 << 16 || n - p < kl) return at;
		const uint8_t *k = b + p; p += kl;
		if (n - p < 4) return at;
		memcpy(&nl, b + p, 4); p += 4;
		if (nl > 1 << 16 || n - p < nl) return at;
		const uint8_t *nm = b + p; p += nl;
		if (n - p < 8) return at;
		memcpy(&type, b + p, 4); memcpy(&size, b + p + 4, 4); p += 8;
		if (size > 1 << 24 || n - p < size) return at;
		char *key = strndup((const char *)k, kl), *name = nl == 1 && *nm == 1 ? NULL : strndup((const char *)nm, nl);
		apply(key, name, type, b + p, size);
		free(key); free(name);
		at = p + size;
	}
}
typedef struct { uint8_t *d; size_t n, cap; } Buf;
static void buf_add(Buf *b, const void *d, size_t n) {
	if (b->n + n > b->cap) b->d = realloc(b->d, b->cap = (b->n + n) * 2 + 256);
	if (n) memcpy(b->d + b->n, d, n);
	b->n += n;
}
static void record(Buf *b, const char *key, const char *name, uint32_t type, const void *data, uint32_t size) {
	uint32_t kl = strlen(key), nl = name ? strlen(name) : 1;
	buf_add(b, &kl, 4); buf_add(b, key, kl);
	buf_add(b, &nl, 4); buf_add(b, name ? name : "\1", nl);
	buf_add(b, &type, 4); buf_add(b, &size, 4); buf_add(b, data, size);
}
static void add_defaults(void);
static void reset(void) {
	if (top) free_tree(top);
	top = calloc(1, sizeof *top);
	top->name = strdup("");
	building = true;
	add_defaults();
	building = false;
	seen.at = 0;
	records = 0;
}
static void catch_up(void) {
	char p[600];
	path_of(p, sizeof p, "");
	struct stat st;
	bool there = !stat(p, &st);
	if (!top || (there && st.st_ino != seen.ino) || (there && st.st_size < seen.at)) { reset(); seen.ino = there ? st.st_ino : 0; }
	if (!there || st.st_size == seen.at) return;
	int fd = open(p, O_RDONLY | O_CLOEXEC);
	if (fd < 0) return;
	size_t n = st.st_size - seen.at;
	uint8_t *b = n <= 256u << 20 ? malloc(n) : NULL;
	ssize_t got = b ? pread(fd, b, n, seen.at) : -1;
	if (got > 0) seen.at += replay(b, got);
	free(b);
	close(fd);
}
// Verrou entre programmes, puis etat a jour. excl : on va ecrire.
static void lock(bool excl) {
	pthread_mutex_lock(&rl);
	if (lockfd < 0) {
		char p[600];
		path_of(p, sizeof p, ".lock");
		lockfd = open(p, O_RDWR | O_CREAT | O_CLOEXEC, 0644);
	}
	if (lockfd >= 0) while (flock(lockfd, excl ? LOCK_EX : LOCK_SH) && errno == EINTR) {}
	catch_up();
}
static void unlock(void) {
	if (lockfd >= 0) flock(lockfd, LOCK_UN);
	pthread_mutex_unlock(&rl);
}
static void dump(Buf *b, const Key *k, char *path, size_t len, size_t *count) {
	bool stored = false;
	for (int i = 0; i < k->nval; i++) if (!k->val[i].builtin) { record(b, path, k->val[i].name, k->val[i].type, k->val[i].data, k->val[i].size); stored = true; ++*count; }
	if (!stored && len && !k->builtin && !k->nsub) { record(b, path, NULL, 0, NULL, 0); ++*count; }
	for (int i = 0; i < k->nsub; i++) {
		size_t n = strlen(k->sub[i]->name);
		if (len + n + 2 > 4096) continue;
		sprintf(path + len, "%s%s", len ? "\\" : "", k->sub[i]->name);
		dump(b, k->sub[i], path, len + n + (len ? 1 : 0), count);
		path[len] = 0;
	}
}
static void compact(void) {
	Buf b = {0};
	char path[4100] = "", p[600], t[620];
	size_t count = 0;
	dump(&b, top, path, 0, &count);
	path_of(p, sizeof p, "");
	snprintf(t, sizeof t, "%s.%d", p, getpid());
	int fd = open(t, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
	struct stat st;
	if (fd >= 0 && write(fd, b.d, b.n) == (ssize_t)b.n && !fsync(fd) && !rename(t, p) && !fstat(fd, &st)) {
		seen.ino = st.st_ino; seen.at = b.n; records = count;
	} else unlink(t);
	if (fd >= 0) close(fd);
	free(b.d);
}
// Ajoute des enregistrements (verrou exclusif tenu) et les applique.
static long commit(Buf *b) {
	char p[600];
	path_of(p, sizeof p, "");
	int fd = open(p, O_WRONLY | O_CREAT | O_CLOEXEC, 0644);
	long r = 0;
	struct stat st;
	if (fd < 0 || fstat(fd, &st)) r = 5;
	else {
		if (st.st_size > seen.at && ftruncate(fd, seen.at)) r = 5; // fin d'un enregistrement coupe
		if (!r && pwrite(fd, b->d, b->n, seen.at) != (ssize_t)b->n) { r = 112; if (ftruncate(fd, seen.at)) r = 112; }
		if (!r) { seen.ino = st.st_ino; seen.at += replay(b->d, b->n); }
	}
	if (fd >= 0) close(fd);
	free(b->d);
	*b = (Buf){0};
	if (!r && seen.at > 1 << 16) {
		static size_t last_check;
		if (records > last_check * 2 + 2000 || records < last_check) { // compte les valeurs vivantes de temps en temps
			Buf live = {0};
			char path[4100] = "";
			size_t count = 0;
			dump(&live, top, path, 0, &count);
			free(live.d);
			if ((size_t)seen.at > live.n * 3) compact();
			last_check = records;
		}
	}
	return r;
}

// --- poignees et chemins ------------------------------------------------------------------------------------------------
#define VIEW32 0x200
#define VIEW64 0x100
typedef struct { char *path; uint32_t view; HANDLE event; bool used; } HKey;
static HKey *hk;
static int nhk;
#define HBASE 0x1000
static const char *const roots[] = {"HKCR", "HKCU", "HKLM", "HKU", "HKPD", "HKCC", "HKPD", "HKCU\\Software\\Classes\\Local Settings"};
static HKey *handle_of(HANDLE h) {
	uint32_t v = (uint32_t)(uintptr_t)h;
	return v >= HBASE && v - HBASE < (uint32_t)nhk && hk[v - HBASE].used ? &hk[v - HBASE] : NULL;
}
static const char *key_path(HANDLE h) {
	uint32_t v = (uint32_t)(uintptr_t)h;
	if (v >= 0x80000000u && v <= 0x80000007u) return roots[v - 0x80000000u];
	HKey *k = handle_of(h);
	return k ? k->path : NULL;
}
static bool prefix(const char *s, const char *p) { size_t n = strlen(p); return !strncasecmp(s, p, n) && (!s[n] || s[n] == '\\'); }
// Chemin logique : racines synonymes, barres en trop retirees.
static char *join(HANDLE h, const char *sub) {
	const char *k = key_path(h);
	if (!k) return NULL;
	char *s = malloc(strlen(k) + (sub ? strlen(sub) : 0) + 64), *o = stpcpy(s, k);
	for (const char *c = sub ? sub : ""; *c;) {
		size_t n = strcspn(c, "\\");
		if (n) { *o++ = '\\'; memcpy(o, c, n); o += n; }
		c += n + (c[n] == '\\');
	}
	*o = 0;
	static const char *const alias[][2] = {{"HKCC", "HKLM\\System\\CurrentControlSet\\Hardware Profiles\\Current"}, {"HKU\\S-1-5-21-1-2-3-1001_Classes", "HKCU\\Software\\Classes"}, {"HKU\\S-1-5-21-1-2-3-1001", "HKCU"}};
	for (int i = 0; i < 3; i++) if (prefix(s, alias[i][0])) {
		char *t;
		if (asprintf(&t, "%s%s", alias[i][1], s + strlen(alias[i][0])) > 0) { free(s); s = t; }
		break;
	}
	return s;
}
// La vue 32 bits : HKLM\Software\X devient HKLM\Software\WOW6432Node\X, sauf les cles que les deux vues partagent.
static char *redirect(const char *p, uint32_t view) {
	bool w32 = view & VIEW32 || (sizeof(void *) == 4 && !(view & VIEW64));
	static const char *const classes[] = {"CLSID", "Interface", "AppID"};
	static const char *const shared[] = {"Classes", "Policies", "WOW6432Node", "Microsoft\\Windows\\CurrentVersion\\App Paths", "Microsoft\\Windows NT\\CurrentVersion"};
	if (!w32) return NULL;
	for (int user = 0; user < 2; user++) {
		const char *base = user ? "HKCU\\Software" : "HKLM\\Software";
		if (!prefix(p, base) || !p[strlen(base)]) continue;
		const char *rest = p + strlen(base) + 1;
		char *out = NULL;
		if (prefix(rest, "Classes") && rest[7]) {
			for (int i = 0; i < 3; i++) if (prefix(rest + 8, classes[i])) { if (asprintf(&out, "%s\\Classes\\WOW6432Node\\%s", base, rest + 8) < 0) out = NULL; return out; }
			return NULL;
		}
		if (user) return NULL;
		for (int i = 0; i < 5; i++) if (prefix(rest, shared[i])) return NULL;
		if (asprintf(&out, "%s\\WOW6432Node\\%s", base, rest) < 0) out = NULL;
		return out;
	}
	return NULL;
}
typedef struct { Key *k[2]; char *path[2]; int n; } Where; // n chemins possibles, k NULL s'il n'existe pas
static void find_where(const char *logical, uint32_t view, Where *w) {
	*w = (Where){0};
	const char *paths[2];
	char *cr[2] = {0};
	int n = 1;
	paths[0] = logical;
	if (prefix(logical, "HKCR")) { // fusion : l'utilisateur d'abord, puis la machine
		if (asprintf(&cr[0], "HKCU\\Software\\Classes%s", logical + 4) < 0 || asprintf(&cr[1], "HKLM\\Software\\Classes%s", logical + 4) < 0) return;
		paths[0] = cr[0]; paths[1] = cr[1]; n = 2;
	}
	for (int i = 0; i < n; i++) {
		char *r = redirect(paths[i], view);
		w->path[i] = r ? r : strdup(paths[i]);
		w->k[i] = walk(w->path[i], false);
		// vue 32 bits : une cle absente de WOW6432Node est cherchee du cote 64 (ecrite par une ancienne version)
		if (r && !w->k[i] && !(view & VIEW32)) { Key *k = walk(paths[i], false); if (k) { free(w->path[i]); w->path[i] = strdup(paths[i]); w->k[i] = k; } }
	}
	w->n = n;
	free(cr[0]); free(cr[1]);
}
static void where_free(Where *w) { free(w->path[0]); free(w->path[1]); }
static bool there(const Where *w) { return w->k[0] || (w->n > 1 && w->k[1]); }
// Ou ecrire : la premiere cle qui existe, sinon la derniere possibilite (la machine pour HKCR).
static int target(const Where *w) { return w->k[0] ? 0 : w->n - 1; }
static Value *look(const Where *w, const char *name) {
	for (int i = 0; i < w->n; i++) { Value *v = value_of(w->k[i], name); if (v) return v; }
	return NULL;
}
// Ouvre h\sub ; rend un code d'erreur. Le verrou est tenu.
static long resolve_key(HANDLE h, const char *sub, uint32_t view, Where *w, char **logical) {
	*w = (Where){0};
	if (!view && handle_of(h)) view = handle_of(h)->view;
	char *l = join(h, sub);
	if (!l) return 6;
	if (handle_of(h)) { // la cle de la poignee a ete retiree depuis son ouverture
		Where own;
		find_where(handle_of(h)->path, view, &own);
		bool gone = !there(&own);
		where_free(&own);
		if (gone) { free(l); return 1018; }
	}
	find_where(l, view, w);
	if (logical) *logical = l; else free(l);
	return there(w) ? 0 : 2;
}
static HANDLE new_handle(char *path, uint32_t view) {
	int i = 0;
	while (i < nhk && hk[i].used) i++;
	if (i == nhk) {
		hk = realloc(hk, (nhk + 64) * sizeof *hk);
		memset(hk + nhk, 0, 64 * sizeof *hk);
		nhk += 64;
	}
	hk[i] = (HKey){path, view, NULL, true};
	return (HANDLE)(uintptr_t)(HBASE + i);
}
static long open_key(HANDLE h, const char *sub, uint32_t sam, HANDLE *out, bool create, DWORD *disp) {
	if (!out) return 87;
	lock(create);
	Where w;
	char *logical = NULL;
	long r = resolve_key(h, sub, sam & (VIEW32 | VIEW64), &w, &logical);
	*out = 0;
	if (r == 2 && create) {
		Buf b = {0};
		record(&b, w.path[target(&w)], NULL, 0, NULL, 0);
		r = commit(&b);
		if (disp && !r) *disp = 1;
	} else if (!r && disp) *disp = 2;
	uint32_t view = sam & (VIEW32 | VIEW64);
	if (!view && handle_of(h)) view = handle_of(h)->view;
	if (!r) *out = new_handle(logical, view), logical = NULL;
	free(logical);
	where_free(&w);
	unlock();
	return r;
}
static bool is_text(uint32_t t) { return t == R_SZ || t == R_EXPAND || t == R_MULTI; }
// Donnees telles que le programme les voit : UTF-16 pour les textes si wide. A liberer.
static uint8_t *as_seen(const Value *v, bool wide, uint32_t *size) {
	if (wide && is_text(v->type)) {
		int n = v->size ? u8_to_u16((char *)v->data, v->size, NULL, 0) : 0;
		wchar16 *w = calloc(n + 2, 2);
		if (v->size) u8_to_u16((char *)v->data, v->size, w, n);
		*size = n * 2;
		return (uint8_t *)w;
	}
	uint8_t *d = calloc(1, v->size + 2);
	if (v->size) memcpy(d, v->data, v->size);
	*size = v->size;
	return d;
}
static long give(const uint8_t *d, uint32_t need, void *data, DWORD *size) {
	long r = 0;
	if (data && !size) return 87;
	if (data && size) { if (*size < need) r = 234; else memcpy(data, d, need); }
	if (size) *size = need;
	return r;
}
static long query(HANDLE h, const char *sub, const char *name, DWORD *type, void *data, DWORD *size, bool wide) {
	lock(false);
	Where w;
	long r = resolve_key(h, sub, 0, &w, NULL);
	Value *v = r ? NULL : look(&w, name ? name : "");
	if (!r && !v) r = 2;
	if (r == 2 && type) *type = 0;
	if (v) {
		uint32_t need;
		uint8_t *d = as_seen(v, wide, &need);
		if (type) *type = v->type;
		r = give(d, need, data, size);
		free(d);
	}
	where_free(&w);
	unlock();
	return r;
}
// Ecrit une valeur ; les textes arrivent deja en UTF-8.
static long set_utf8(HANDLE h, const char *sub, const char *name, uint32_t type, const void *data, uint32_t size) {
	if (size > 1 << 20) return 8;
	if (size && !data) return 998;
	char *zero = NULL;
	if ((type == R_SZ || type == R_EXPAND) && size && ((const char *)data)[size - 1]) {
		zero = calloc(1, size + 1);
		memcpy(zero, data, size);
		data = zero; size++;
	}
	lock(true);
	Where w;
	long r = resolve_key(h, sub, 0, &w, NULL);
	if (r == 2 || !r) {
		Buf b = {0};
		record(&b, w.path[target(&w)], name ? name : "", type, data, size);
		r = commit(&b);
	}
	where_free(&w);
	unlock();
	free(zero);
	return r;
}
static long set_wide(HANDLE h, const char *sub, const char *name, uint32_t type, const void *data, uint32_t size) {
	if (!is_text(type) || !data) return set_utf8(h, sub, name, type, data, size);
	int l = size / 2 ? u16_to_u8(data, size / 2, NULL, 0) : 0;
	char *t = malloc(l + 1);
	if (l) u16_to_u8(data, size / 2, t, l + 1);
	long r = set_utf8(h, sub, name, type, t, l);
	free(t);
	return r;
}
#define WIDE(v, w) char *v = u8dup(w)
W(long, RegOpenKeyExA, HANDLE h, const char *sub, DWORD o, DWORD sam, HANDLE *out) { return open_key(h, sub, sam, out, false, NULL); }
W(long, RegOpenKeyExW, HANDLE h, const wchar16 *sub, DWORD o, DWORD sam, HANDLE *out) { WIDE(s, sub); long r = open_key(h, s, sam, out, false, NULL); free(s); return r; }
W(long, RegOpenKeyA, HANDLE h, const char *sub, HANDLE *out) { return open_key(h, sub, 0, out, false, NULL); }
W(long, RegOpenKeyW, HANDLE h, const wchar16 *sub, HANDLE *out) { return w_RegOpenKeyExW(h, sub, 0, 0, out); }
W(long, RegCreateKeyExA, HANDLE h, const char *sub, DWORD res, char *cls, DWORD opt, DWORD sam, void *sa, HANDLE *out, DWORD *disp) { return sub ? open_key(h, sub, sam, out, true, disp) : 87; }
W(long, RegCreateKeyExW, HANDLE h, const wchar16 *sub, DWORD res, wchar16 *cls, DWORD opt, DWORD sam, void *sa, HANDLE *out, DWORD *disp) {
	if (!sub) return 87;
	WIDE(s, sub);
	long r = open_key(h, s, sam, out, true, disp);
	free(s);
	return r;
}
W(long, RegCreateKeyA, HANDLE h, const char *sub, HANDLE *out) { return open_key(h, sub, 0, out, true, NULL); }
W(long, RegCreateKeyW, HANDLE h, const wchar16 *sub, HANDLE *out) { WIDE(s, sub); long r = open_key(h, s, 0, out, true, NULL); free(s); return r; }
W(long, RegOpenCurrentUser, DWORD sam, HANDLE *out) { return open_key((HANDLE)(uintptr_t)0x80000001u, NULL, sam, out, false, NULL); }
W(long, RegOpenUserClassesRoot, HANDLE token, DWORD opt, DWORD sam, HANDLE *out) { return open_key((HANDLE)(uintptr_t)0x80000001u, "Software\\Classes", sam, out, true, NULL); }
W(long, RegConnectRegistryW, const wchar16 *machine, HANDLE h, HANDLE *out) { if (machine && *machine) return 53; return open_key(h, NULL, 0, out, false, NULL); }
W(long, RegConnectRegistryA, const char *machine, HANDLE h, HANDLE *out) { if (machine && *machine) return 53; return open_key(h, NULL, 0, out, false, NULL); }
W(long, RegCloseKey, HANDLE h) {
	uint32_t v = (uint32_t)(uintptr_t)h;
	if (v >= 0x80000000u && v <= 0x80000007u) return 0;
	pthread_mutex_lock(&rl);
	HKey *k = handle_of(h);
	long r = k ? 0 : 6;
	if (k) { free(k->path); k->path = NULL; k->used = false; if (k->event) event_set(k->event, 1); k->event = 0; }
	pthread_mutex_unlock(&rl);
	return r;
}
W(long, RegFlushKey, HANDLE h) { return 0; }
W(long, RegQueryValueExA, HANDLE h, const char *n, DWORD *res, DWORD *type, void *data, DWORD *size) { return query(h, NULL, n, type, data, size, false); }
W(long, RegQueryValueExW, HANDLE h, const wchar16 *n, DWORD *res, DWORD *type, void *data, DWORD *size) { WIDE(s, n); long r = query(h, NULL, s, type, data, size, true); free(s); return r; }
// Anciennes fonctions : la valeur par defaut d'une sous-cle, en texte.
W(long, RegQueryValueA, HANDLE h, const char *sub, char *data, long *size) {
	DWORD n = size ? *size : 0, type;
	long r = query(h, sub, "", &type, data, size ? &n : NULL, false);
	if (r == 2 && data && size && *size > 0) { lock(false); Where w; long e = resolve_key(h, sub, 0, &w, NULL); where_free(&w); unlock(); if (!e) { *data = 0; n = 1; r = 0; } }
	if (size && (!r || r == 234)) *size = n;
	return r;
}
W(long, RegQueryValueW, HANDLE h, const wchar16 *sub, wchar16 *data, long *size) {
	WIDE(s, sub);
	DWORD n = size ? *size : 0, type;
	long r = query(h, s, "", &type, data, size ? &n : NULL, true);
	if (r == 2 && data && size && *size > 1) { lock(false); Where w; long e = resolve_key(h, s, 0, &w, NULL); where_free(&w); unlock(); if (!e) { *data = 0; n = 2; r = 0; } }
	if (size && (!r || r == 234)) *size = n;
	free(s);
	return r;
}
W(long, RegSetValueA, HANDLE h, const char *sub, DWORD type, const char *data, DWORD size) { return type == R_SZ && data ? set_utf8(h, sub, "", R_SZ, data, strlen(data) + 1) : 87; }
W(long, RegSetValueW, HANDLE h, const wchar16 *sub, DWORD type, const wchar16 *data, DWORD size) {
	if (type != R_SZ || !data) return 87;
	WIDE(s, sub);
	long r = set_wide(h, s, "", R_SZ, data, wlen(data) * 2 + 2);
	free(s);
	return r;
}
W(long, RegSetValueExA, HANDLE h, const char *n, DWORD res, DWORD type, const void *data, DWORD size) { return set_utf8(h, NULL, n, type, data, size); }
W(long, RegSetValueExW, HANDLE h, const wchar16 *n, DWORD res, DWORD type, const void *data, DWORD size) { WIDE(s, n); long r = set_wide(h, NULL, s, type, data, size); free(s); return r; }
W(long, RegSetKeyValueA, HANDLE h, const char *sub, const char *n, DWORD type, const void *data, DWORD size) { return set_utf8(h, sub, n, type, data, size); }
W(long, RegSetKeyValueW, HANDLE h, const wchar16 *sub, const wchar16 *n, DWORD type, const void *data, DWORD size) {
	char *s = u8dup(sub), *t = u8dup(n);
	long r = set_wide(h, s, t, type, data, size);
	free(s); free(t);
	return r;
}
// RegGetValue : type exige, chaines terminees, REG_EXPAND_SZ developpee sauf demande contraire.
WINAPI DWORD w_ExpandEnvironmentStringsW(const wchar16 *s, wchar16 *d, DWORD n);
static long get_value(HANDLE h, const char *sub, const char *name, DWORD flags, DWORD *type, void *data, DWORD *size, bool wide) {
	static const uint16_t allow[] = {0x01, 0x02, 0x04, 0x08, 0x10, 0, 0, 0x20, 0, 0, 0, 0x40}; // par type : RRF_RT_*
	uint32_t want = flags & 0xffff ? flags & 0xffff : 0xffff, bytes = data && size ? *size : 0;
	uint32_t wow = flags & 0x20000 ? VIEW32 : flags & 0x10000 ? VIEW64 : 0;
	if ((flags & 0xffff) == 0x04 && !(flags & 0x10000000)) return 87;
	lock(false);
	Where w;
	long r = resolve_key(h, sub, wow, &w, NULL);
	Value *v = r ? NULL : look(&w, name ? name : "");
	if (!r && !v) r = 2;
	if (r == 2 && type) *type = 0;
	if (v) {
		uint32_t t = v->type, need;
		uint8_t *d = as_seen(v, wide, &need);
		if (t == R_EXPAND && !(flags & 0x10000000)) {
			wchar16 *src = wide ? (wchar16 *)d : u16dup((char *)d);
			DWORD n = w_ExpandEnvironmentStringsW(src, NULL, 0);
			wchar16 *exp = calloc(n + 2, 2);
			w_ExpandEnvironmentStringsW(src, exp, n + 1);
			if (!wide) free(src);
			free(d);
			if (wide) { d = (uint8_t *)exp; need = wlen(exp) * 2 + 2; }
			else { d = (uint8_t *)u8dup(exp); need = strlen((char *)d) + 1; free(exp); }
			t = R_SZ;
		}
		bool ok = want == 0xffff || (t < 12 && want & allow[t]) || (!t && want & 0x01);
		if (ok && (t == R_DWORD && want == 0x08 && need != 4)) ok = false;
		if (ok && (t == R_BINARY) && ((want == 0x18 && need != 4) || (want == 0x48 && need != 8))) ok = false;
		if (!ok) { if (type) *type = t; give(d, need, data, size); r = 1630; } // Windows copie quand meme
		else {
			if (is_text(t)) { // toujours un zero final (deux pour une liste)
				int unit = wide ? 2 : 1, zeros = t == R_MULTI ? 2 : 1, have = 0;
				while (have < zeros && need >= (uint32_t)(have + 1) * unit && !memcmp(d + need - (have + 1) * unit, "\0", unit)) have++;
				if (have < zeros) {
					d = realloc(d, need + (zeros - have) * unit);
					memset(d + need, 0, (zeros - have) * unit);
					need += (zeros - have) * unit;
				}
			}
			if (type) *type = t;
			r = give(d, need, data, size);
		}
		free(d);
	}
	if (r && flags & 0x20000000 && data && bytes) memset(data, 0, bytes);
	where_free(&w);
	unlock();
	return r;
}
W(long, RegGetValueA, HANDLE h, const char *sub, const char *n, DWORD flags, DWORD *type, void *data, DWORD *size) { return get_value(h, sub, n, flags, type, data, size, false); }
W(long, RegGetValueW, HANDLE h, const wchar16 *sub, const wchar16 *n, DWORD flags, DWORD *type, void *data, DWORD *size) {
	char *s = u8dup(sub), *t = u8dup(n);
	long r = get_value(h, s, t, flags, type, data, size, true);
	free(s); free(t);
	return r;
}
// --- suppression -----------------------------------------------------------------------------------------------------
static long remove_value(HANDLE h, const char *sub, const char *name) {
	lock(true);
	Where w;
	long r = resolve_key(h, sub, 0, &w, NULL);
	if (!r) {
		int i = value_of(w.k[0], name) || w.n < 2 ? 0 : 1;
		Value *v = value_of(w.k[i], name);
		if (!v) r = 2;
		else { Buf b = {0}; record(&b, w.path[i], name, DEL_VALUE, NULL, 0); r = commit(&b); }
	}
	where_free(&w);
	unlock();
	return r;
}
// tree : avec les sous-cles. empty : seulement si elle n'a ni sous-cle ni valeur. keep : vide la cle sans la retirer.
static long remove_key(HANDLE h, const char *sub, uint32_t view, bool tree, bool keep_it) {
	lock(true);
	Where w;
	long r = resolve_key(h, sub, view, &w, NULL);
	if (!r) {
		int i = target(&w);
		Key *k = w.k[i];
		Buf b = {0};
		if (keep_it) {
			char *p;
			for (int j = 0; j < k->nsub; j++) if (asprintf(&p, "%s\\%s", w.path[i], k->sub[j]->name) > 0) { record(&b, p, NULL, DEL_KEY, NULL, 0); free(p); }
			for (int j = 0; j < k->nval; j++) record(&b, w.path[i], k->val[j].name, DEL_VALUE, NULL, 0);
		} else if (!tree && k->nsub) r = 5;
		else if (!strchr(w.path[i], '\\')) r = 5;
		else record(&b, w.path[i], NULL, DEL_KEY, NULL, 0);
		if (!r && b.n) r = commit(&b); else free(b.d);
	}
	where_free(&w);
	unlock();
	return r;
}
W(long, RegDeleteKeyA, HANDLE h, const char *sub) { return sub ? remove_key(h, sub, 0, false, false) : 87; }
W(long, RegDeleteKeyW, HANDLE h, const wchar16 *sub) { if (!sub) return 87; WIDE(s, sub); long r = remove_key(h, s, 0, false, false); free(s); return r; }
W(long, RegDeleteKeyExA, HANDLE h, const char *sub, DWORD sam, DWORD res) { return sub ? remove_key(h, sub, sam & 0x300, false, false) : 87; }
W(long, RegDeleteKeyExW, HANDLE h, const wchar16 *sub, DWORD sam, DWORD res) { if (!sub) return 87; WIDE(s, sub); long r = remove_key(h, s, sam & 0x300, false, false); free(s); return r; }
W(long, RegDeleteTreeA, HANDLE h, const char *sub) { return remove_key(h, sub, 0, true, !sub || !*sub); }
W(long, RegDeleteTreeW, HANDLE h, const wchar16 *sub) { WIDE(s, sub); long r = remove_key(h, s, 0, true, !s || !*s); free(s); return r; }
W(long, RegDeleteValueA, HANDLE h, const char *n) { return remove_value(h, NULL, n ? n : ""); }
W(long, RegDeleteValueW, HANDLE h, const wchar16 *n) { WIDE(s, n); long r = remove_value(h, NULL, s ? s : ""); free(s); return r; }
W(long, RegDeleteKeyValueA, HANDLE h, const char *sub, const char *n) { return remove_value(h, sub, n ? n : ""); }
W(long, RegDeleteKeyValueW, HANDLE h, const wchar16 *sub, const wchar16 *n) { char *s = u8dup(sub), *t = u8dup(n); long r = remove_value(h, s, t ? t : ""); free(s); free(t); return r; }

// --- enumeration ------------------------------------------------------------------------------------------------------
// La i-eme sous-cle, toutes possibilites fusionnees dans l'ordre.
static Key *nth_key(const Where *w, DWORD index) {
	int a = 0, b = 0;
	Key *x = w->k[0], *y = w->n > 1 ? w->k[1] : NULL;
	for (;;) {
		Key *p = x && a < x->nsub ? x->sub[a] : NULL, *q = y && b < y->nsub ? y->sub[b] : NULL, *got;
		if (!p && !q) return NULL;
		int r = !p ? 1 : !q ? -1 : upcmp(p->name, q->name, SIZE_MAX);
		if (r <= 0) got = p, a++, b += !r;
		else got = q, b++;
		if (!index--) return got;
	}
}
static Value *nth_value(const Where *w, DWORD index) {
	for (int i = 0; i < w->n; i++) for (int j = 0; w->k[i] && j < w->k[i]->nval; j++) {
		Value *v = &w->k[i]->val[j];
		if (i && value_of(w->k[0], v->name)) continue;
		if (!index--) return v;
	}
	return NULL;
}
static long text_out(const char *s, void *out, DWORD *n, bool wide) { // n : places a l'entree, longueur a la sortie
	if (!out || !n) return 87;
	DWORD len = wide ? (DWORD)(*s ? u8_to_u16(s, -1, NULL, 0) : 0) : strlen(s);
	if (len >= *n) return 234;
	if (wide) { if (len) u8_to_u16(s, -1, out, len + 1); ((wchar16 *)out)[len] = 0; }
	else memcpy(out, s, len + 1);
	*n = len;
	return 0;
}
static long enum_key(HANDLE h, DWORD index, void *name, DWORD *n, void *cls, DWORD *cn, uint64_t *when, bool wide) {
	lock(false);
	Where w;
	long r = resolve_key(h, NULL, 0, &w, NULL);
	Key *k = r ? NULL : nth_key(&w, index);
	if (!r && !k) r = 259;
	if (k) {
		r = text_out(k->name, name, n, wide);
		if (!r && cls && cn && *cn) { memset(cls, 0, wide ? 2 : 1); }
		if (!r && cn) *cn = 0;
		if (!r && when) memcpy(when, &k->written, 8);
	}
	where_free(&w);
	unlock();
	return r;
}
W(long, RegEnumKeyExA, HANDLE h, DWORD i, char *name, DWORD *n, DWORD *res, char *cls, DWORD *cn, uint64_t *t) { return enum_key(h, i, name, n, cls, cn, t, false); }
W(long, RegEnumKeyExW, HANDLE h, DWORD i, wchar16 *name, DWORD *n, DWORD *res, wchar16 *cls, DWORD *cn, uint64_t *t) { return enum_key(h, i, name, n, cls, cn, t, true); }
W(long, RegEnumKeyA, HANDLE h, DWORD i, char *name, DWORD n) { return enum_key(h, i, name, &n, NULL, NULL, NULL, false); }
W(long, RegEnumKeyW, HANDLE h, DWORD i, wchar16 *name, DWORD n) { return enum_key(h, i, name, &n, NULL, NULL, NULL, true); }
static long enum_value(HANDLE h, DWORD index, void *name, DWORD *n, DWORD *type, void *data, DWORD *size, bool wide) {
	lock(false);
	Where w;
	long r = resolve_key(h, NULL, 0, &w, NULL);
	Value *v = r ? NULL : nth_value(&w, index);
	if (!r && !v) r = 259;
	if (v) {
		r = text_out(v->name, name, n, wide);
		if (!r) {
			uint32_t need;
			uint8_t *d = as_seen(v, wide, &need);
			if (type) *type = v->type;
			r = give(d, need, data, size);
			free(d);
		}
	}
	where_free(&w);
	unlock();
	return r;
}
W(long, RegEnumValueA, HANDLE h, DWORD i, char *name, DWORD *n, DWORD *res, DWORD *type, void *data, DWORD *size) { return enum_value(h, i, name, n, type, data, size, false); }
W(long, RegEnumValueW, HANDLE h, DWORD i, wchar16 *name, DWORD *n, DWORD *res, DWORD *type, void *data, DWORD *size) { return enum_value(h, i, name, n, type, data, size, true); }
static long info(HANDLE h, DWORD *nsub, DWORD *maxsub, DWORD *maxcls, DWORD *nval, DWORD *maxname, DWORD *maxdata, DWORD *sd, uint64_t *when, bool wide) {
	lock(false);
	Where w;
	long r = resolve_key(h, NULL, 0, &w, NULL);
	if (!r) {
		DWORD ns = 0, ms = 0, nv = 0, mn = 0, md = 0;
		for (Key *k; (k = nth_key(&w, ns)); ns++) { DWORD l = *k->name ? u8_to_u16(k->name, -1, NULL, 0) : 0; if (l > ms) ms = l; }
		for (Value *v; (v = nth_value(&w, nv)); nv++) {
			DWORD l = *v->name ? u8_to_u16(v->name, -1, NULL, 0) : 0;
			uint32_t need;
			free(as_seen(v, wide, &need));
			if (l > mn) mn = l;
			if (need > md) md = need;
		}
		if (nsub) *nsub = ns;
		if (maxsub) *maxsub = ms;
		if (maxcls) *maxcls = 0;
		if (nval) *nval = nv;
		if (maxname) *maxname = mn;
		if (maxdata) *maxdata = md;
		if (sd) *sd = 0;
		if (when) memcpy(when, &w.k[target(&w)]->written, 8);
	}
	where_free(&w);
	unlock();
	return r;
}
W(long, RegQueryInfoKeyW, HANDLE h, wchar16 *cls, DWORD *cn, DWORD *res, DWORD *nsub, DWORD *maxsub, DWORD *maxcls, DWORD *nv, DWORD *maxname, DWORD *maxdata, DWORD *sd, uint64_t *t) {
	if (cls && cn && *cn) *cls = 0;
	if (cn) *cn = 0;
	return info(h, nsub, maxsub, maxcls, nv, maxname, maxdata, sd, t, true);
}
W(long, RegQueryInfoKeyA, HANDLE h, char *cls, DWORD *cn, DWORD *res, DWORD *nsub, DWORD *maxsub, DWORD *maxcls, DWORD *nv, DWORD *maxname, DWORD *maxdata, DWORD *sd, uint64_t *t) {
	if (cls && cn && *cn) *cls = 0;
	if (cn) *cn = 0;
	return info(h, nsub, maxsub, maxcls, nv, maxname, maxdata, sd, t, false);
}
W(long, RegCopyTreeW, HANDLE src, const wchar16 *sub, HANDLE dst) {
	WIDE(s, sub);
	lock(true);
	Where a, b;
	long r = resolve_key(src, s, 0, &a, NULL);
	long r2 = resolve_key(dst, NULL, 0, &b, NULL);
	if (!r && r2) r = r2;
	if (!r) {
		Buf out = {0};
		char path[4100];
		size_t count = 0;
		int n = snprintf(path, sizeof path, "%s", b.path[target(&b)]);
		dump(&out, a.k[target(&a)], path, n, &count);
		r = commit(&out);
	}
	where_free(&a); where_free(&b);
	unlock();
	free(s);
	return r;
}

// --- surveillance ------------------------------------------------------------------------------------------------------
// Un fil attend sur le dossier du journal ; il ne tourne que tant qu'une surveillance est posee.
typedef struct Watch { struct Watch *next; HANDLE key, event; char *path; uint32_t view, filter, was[2]; bool subtree; _Atomic int *done; } Watch;
static Watch *watches;
static bool watching;
static void snapshot(const Watch *w, uint32_t *out) {
	Where at;
	find_where(w->path, w->view, &at);
	out[0] = out[1] = 0;
	for (int i = 0; i < at.n; i++) if (at.k[i]) {
		out[0] += at.k[i]->changed[w->subtree ? 2 : 0] + 1; // +1 : la disparition de la cle compte aussi
		out[1] += at.k[i]->changed[w->subtree ? 3 : 1];
	}
	where_free(&at);
}
static void check(void) { // verrou tenu
	for (Watch **p = &watches; *p;) {
		Watch *w = *p;
		uint32_t now[2];
		snapshot(w, now);
		bool hit = (w->filter & 3 && now[0] != w->was[0]) || (w->filter & 12 && now[1] != w->was[1]) || !handle_of(w->key);
		if (!hit) { p = &w->next; continue; }
		*p = w->next;
		if (w->event) event_set(w->event, 1);
		if (w->done) *w->done = 1;
		free(w->path); free(w);
	}
}
static void *watcher(void *arg) {
	int fd = (intptr_t)arg;
	char b[4096];
	for (;;) {
		if (read(fd, b, sizeof b) <= 0 && errno != EINTR) break;
		lock(false);
		check();
		bool more = watches != NULL;
		if (!more) watching = false;
		unlock();
		if (!more) break;
	}
	close(fd);
	return NULL;
}
W(long, RegNotifyChangeKeyValue, HANDLE h, BOOL subtree, DWORD filter, HANDLE event, BOOL async) {
	if (async && !event) return 87;
	lock(false);
	Watch *w = calloc(1, sizeof *w);
	long r = 0;
	uint32_t v = (uint32_t)(uintptr_t)h;
	HKey *k = handle_of(h);
	if (!k && !(v >= 0x80000000u && v <= 0x80000007u)) r = 6;
	_Atomic int done = 0;
	if (!r) {
		*w = (Watch){watches, h, async ? event : 0, join(h, NULL), k ? k->view : 0, filter, {0}, subtree, async ? NULL : &done};
		if (!k) w->key = new_handle(strdup(w->path), 0); // racine : poignee interne
		snapshot(w, w->was);
		watches = w;
		if (!watching) {
			int fd = inotify_init1(IN_CLOEXEC);
			pthread_t t;
			pthread_attr_t a;
			pthread_attr_init(&a);
			pthread_attr_setdetachstate(&a, PTHREAD_CREATE_DETACHED);
			if (fd < 0 || inotify_add_watch(fd, c_root, IN_MODIFY | IN_MOVED_TO | IN_CREATE | IN_CLOSE_WRITE) < 0 || pthread_create(&t, &a, watcher, (void *)(intptr_t)fd)) r = 8;
			else watching = true;
			pthread_attr_destroy(&a);
		}
	} else free(w);
	unlock();
	while (!r && !async && !done) { struct timespec t = {0, 20000000}; nanosleep(&t, NULL); }
	return r;
}

// --- shlwapi : raccourcis sur le registre --------------------------------------------------------------------------------
W(long, SHGetValueW, HANDLE h, const wchar16 *sub, const wchar16 *n, DWORD *type, void *data, DWORD *size) { return w_RegGetValueW(h, sub, n, 0xffff | 0x10000000, type, data, size); }
W(long, SHGetValueA, HANDLE h, const char *sub, const char *n, DWORD *type, void *data, DWORD *size) { return get_value(h, sub, n, 0xffff | 0x10000000, type, data, size, false); }
W(long, SHRegGetValueW, HANDLE h, const wchar16 *sub, const wchar16 *n, DWORD flags, DWORD *type, void *data, DWORD *size) { return w_RegGetValueW(h, sub, n, flags, type, data, size); }
W(long, SHRegGetValueA, HANDLE h, const char *sub, const char *n, DWORD flags, DWORD *type, void *data, DWORD *size) { return get_value(h, sub, n, flags, type, data, size, false); }
W(long, SHSetValueW, HANDLE h, const wchar16 *sub, const wchar16 *n, DWORD type, const void *data, DWORD size) { return w_RegSetKeyValueW(h, sub, n, type, data, size); }
W(long, SHSetValueA, HANDLE h, const char *sub, const char *n, DWORD type, const void *data, DWORD size) { return set_utf8(h, sub, n, type, data, size); }
W(long, SHQueryValueExW, HANDLE h, const wchar16 *n, DWORD *res, DWORD *type, void *data, DWORD *size) { return w_RegGetValueW(h, NULL, n, 0xffff, type, data, size); }
W(long, SHQueryValueExA, HANDLE h, const char *n, DWORD *res, DWORD *type, void *data, DWORD *size) { return get_value(h, NULL, n, 0xffff, type, data, size, false); }
W(long, SHDeleteKeyW, HANDLE h, const wchar16 *sub) { WIDE(s, sub); long r = remove_key(h, s, 0, true, false); free(s); return r; }
W(long, SHDeleteKeyA, HANDLE h, const char *sub) { return remove_key(h, sub, 0, true, false); }
W(long, SHDeleteValueW, HANDLE h, const wchar16 *sub, const wchar16 *n) { return w_RegDeleteKeyValueW(h, sub, n); }
W(long, SHDeleteValueA, HANDLE h, const char *sub, const char *n) { return w_RegDeleteKeyValueA(h, sub, n); }
W(long, SHCopyKeyW, HANDLE src, const wchar16 *sub, HANDLE dst, DWORD res) { return w_RegCopyTreeW(src, sub, dst); }
W(long, SHEnumKeyExW, HANDLE h, DWORD i, wchar16 *name, DWORD *n) { return enum_key(h, i, name, n, NULL, NULL, NULL, true); }
W(long, SHEnumKeyExA, HANDLE h, DWORD i, char *name, DWORD *n) { return enum_key(h, i, name, n, NULL, NULL, NULL, false); }
W(long, SHEnumValueW, HANDLE h, DWORD i, wchar16 *name, DWORD *n, DWORD *type, void *data, DWORD *size) { return enum_value(h, i, name, n, type, data, size, true); }
W(long, SHEnumValueA, HANDLE h, DWORD i, char *name, DWORD *n, DWORD *type, void *data, DWORD *size) { return enum_value(h, i, name, n, type, data, size, false); }
W(long, SHQueryInfoKeyW, HANDLE h, DWORD *nsub, DWORD *maxsub, DWORD *nval, DWORD *maxname) { return info(h, nsub, maxsub, NULL, nval, maxname, NULL, NULL, NULL, true); }
W(long, SHQueryInfoKeyA, HANDLE h, DWORD *nsub, DWORD *maxsub, DWORD *nval, DWORD *maxname) { return info(h, nsub, maxsub, NULL, nval, maxname, NULL, NULL, NULL, false); }
ALIAS_AS("shlwapi#761", w_SHCopyKeyW) // numeros des fonctions de registre
ALIAS_AS("shlwapi#762", w_SHCopyKeyW)
ALIAS_AS("shlwapi#771", w_SHDeleteKeyA)
ALIAS_AS("shlwapi#772", w_SHDeleteKeyW)
ALIAS_AS("shlwapi#775", w_SHDeleteValueA)
ALIAS_AS("shlwapi#776", w_SHDeleteValueW)
ALIAS_AS("shlwapi#783", w_SHGetValueA)
ALIAS_AS("shlwapi#784", w_SHGetValueW)
ALIAS_AS("shlwapi#792", w_SHQueryValueExA)
ALIAS_AS("shlwapi#793", w_SHQueryValueExW)

// --- valeurs que tout Windows a -------------------------------------------------------------------------------------------
static void def(const char *key, const char *name, const char *text) { put_value(walk(key, true), name, strchr(text, '%') ? R_EXPAND : R_SZ, text, strlen(text) + 1); }
static void def_n(const char *key, const char *name, uint32_t v) { put_value(walk(key, true), name, R_DWORD, &v, 4); }
static void add_defaults(void) {
#define NT "HKLM\\Software\\Microsoft\\Windows NT\\CurrentVersion"
#define CV "HKLM\\Software\\Microsoft\\Windows\\CurrentVersion"
#define CV32 "HKLM\\Software\\WOW6432Node\\Microsoft\\Windows\\CurrentVersion"
	walk("HKCU\\Software\\Classes", true);
	walk("HKLM\\Software\\Classes\\CLSID", true);
	walk("HKU\\.DEFAULT", true);
	walk(CV "\\Uninstall", true); walk(CV32 "\\Uninstall", true);
	walk(CV "\\Run", true);
	walk("HKCU\\Software\\Microsoft\\Windows\\CurrentVersion\\Run", true);
	// la meme version que le noyau (peb, GetVersionEx)
	def(NT, "ProductName", "Windows 10 Pro"); def(NT, "EditionID", "Professional"); def(NT, "InstallationType", "Client");
	def(NT, "CurrentVersion", "6.3"); def(NT, "CurrentBuild", "19045"); def(NT, "CurrentBuildNumber", "19045"); def(NT, "DisplayVersion", "22H2"); def(NT, "ReleaseId", "2009");
	def_n(NT, "CurrentMajorVersionNumber", 10); def_n(NT, "CurrentMinorVersionNumber", 0); def_n(NT, "UBR", 0);
	def(NT, "SystemRoot", "C:\\Windows"); def(NT, "RegisteredOwner", "beret"); def(NT, "RegisteredOrganization", "");
	for (int i = 0; i < 2; i++) {
		const char *k = i ? CV32 : CV, *pf = i ? "C:\\Program Files (x86)" : "C:\\Program Files";
		def(k, "ProgramFilesDir", pf); def(k, "CommonFilesDir", i ? "C:\\Program Files (x86)\\Common Files" : "C:\\Program Files\\Common Files");
		def(k, "ProgramFilesDir (x86)", "C:\\Program Files (x86)"); def(k, "CommonFilesDir (x86)", "C:\\Program Files (x86)\\Common Files");
		def(k, "ProgramW6432Dir", "C:\\Program Files"); def(k, "CommonW6432Dir", "C:\\Program Files\\Common Files");
		def(k, "ProgramFilesPath", "%ProgramFiles%");
	}
	def("HKLM\\System\\CurrentControlSet\\Control\\ProductOptions", "ProductType", "WinNT");
	def("HKLM\\System\\CurrentControlSet\\Control\\Session Manager\\Environment", "PROCESSOR_ARCHITECTURE", "AMD64");
	def("HKLM\\System\\CurrentControlSet\\Control\\Session Manager\\Environment", "OS", "Windows_NT");
	def("HKLM\\System\\CurrentControlSet\\Control\\Session Manager\\Environment", "windir", "%SystemRoot%");
	def("HKCU\\Environment", "TEMP", "%USERPROFILE%\\AppData\\Local\\Temp");
	def("HKCU\\Environment", "TMP", "%USERPROFILE%\\AppData\\Local\\Temp");
	def("HKCU\\Volatile Environment", "USERPROFILE", "C:\\Users\\beret");
	def("HKCU\\Volatile Environment", "APPDATA", "C:\\Users\\beret\\AppData\\Roaming");
	def("HKCU\\Volatile Environment", "LOCALAPPDATA", "C:\\Users\\beret\\AppData\\Local");
	def("HKCU\\Control Panel\\International", "LocaleName", "fr-FR");
	def("HKCU\\Control Panel\\International", "sDecimal", ",");
	def("HKCU\\Control Panel\\International", "sThousand", "\xe2\x80\xaf");
	def("HKCU\\Control Panel\\International", "sList", ";");
	def("HKCU\\Control Panel\\International", "sShortDate", "dd/MM/yyyy");
	def("HKCU\\Control Panel\\International", "sTimeFormat", "HH:mm:ss");
	def("HKCU\\Control Panel\\Desktop", "LogPixels", "96");
	folders_registry(def);
}
