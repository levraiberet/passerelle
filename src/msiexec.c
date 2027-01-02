// msiexec : execute un paquet .msi (dossiers, composants, fonctionnalites, conditions, sequence d'installation,
// actions personnalisees), desinstalle, fait une extraction administrative, et annule tout si une etape echoue.
#include "msi.h"
#include <ctype.h>
#include <dirent.h>
#include <stdarg.h>
#include <time.h>

#define HK(root) ((HANDLE)(uintptr_t)(0x80000000u + (root)))
extern WINAPI long w_RegCreateKeyExA(HANDLE, const char *, DWORD, char *, DWORD, DWORD, void *, HANDLE *, DWORD *);
extern WINAPI long w_RegOpenKeyExA(HANDLE, const char *, DWORD, DWORD, HANDLE *);
extern WINAPI long w_RegSetValueExA(HANDLE, const char *, DWORD, DWORD, const void *, DWORD);
extern WINAPI long w_RegQueryValueExA(HANDLE, const char *, DWORD *, DWORD *, void *, DWORD *);
extern WINAPI long w_RegDeleteValueA(HANDLE, const char *);
extern WINAPI long w_RegDeleteKeyExA(HANDLE, const char *, DWORD, DWORD);
extern WINAPI long w_RegEnumKeyExA(HANDLE, DWORD, char *, DWORD *, DWORD *, char *, DWORD *, void *);
extern WINAPI long w_RegEnumValueA(HANDLE, DWORD, char *, DWORD *, DWORD *, DWORD *, void *, DWORD *);
extern WINAPI long w_RegCloseKey(HANDLE);
extern WINAPI BOOL w_WritePrivateProfileStringA(const char *, const char *, const char *, const char *);
extern WINAPI DWORD w_GetPrivateProfileStringA(const char *, const char *, const char *, char *, DWORD, const char *);
extern WINAPI BOOL w_CreateProcessA(const char *, char *, void *, void *, BOOL, DWORD, void *, const char *, void *, void **);
extern WINAPI DWORD w_WaitForSingleObject(HANDLE, DWORD);
extern WINAPI BOOL w_GetExitCodeProcess(HANDLE, DWORD *);
extern WINAPI BOOL w_CloseHandle(HANDLE);
extern WINAPI HANDLE w_LoadLibraryA(const char *);
extern WINAPI void *w_GetProcAddress(HANDLE, const char *);
extern WINAPI DWORD w_GetFileVersionInfoSizeW(const wchar16 *, DWORD *);
extern WINAPI BOOL w_GetFileVersionInfoW(const wchar16 *, DWORD, DWORD, void *);
extern WINAPI BOOL w_VerQueryValueW(const uint8_t *, const wchar16 *, void **, unsigned *);
// services.c
bool svc_create(const char *name, const char *display, uint32_t type, uint32_t start, const char *image, const char *deps, const char *description);
bool svc_exists(const char *name);
bool svc_delete(const char *name);
bool svc_start(const char *name, const char *args, bool wait);
bool svc_stop(const char *name, bool wait);
// fenetre de progression (msiui.c)
bool msiui_open(const char *product, bool removing);
bool msiui_step(const char *text, int done, int total); // faux : annulation demandee
void msiui_close(void);
bool msiui_ask(const char *title, const char *text, bool question);

static void logf_(Msi *s, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
static void logf_(Msi *s, const char *fmt, ...) {
	va_list ap;
	static int debug = -1;
	if (debug < 0) debug = getenv("PASSERELLE_DEBUG") != NULL;
	if (s->log) { va_start(ap, fmt); vfprintf(s->log, fmt, ap); va_end(ap); fputc('\n', s->log); fflush(s->log); }
	if (debug) { fputs("msi : ", stderr); va_start(ap, fmt); vfprintf(stderr, fmt, ap); va_end(ap); fputc('\n', stderr); }
}
static void warn(Msi *s, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
static void warn(Msi *s, const char *fmt, ...) {
	va_list ap;
	char t[1200];
	va_start(ap, fmt); vsnprintf(t, sizeof t, fmt, ap); va_end(ap);
	fprintf(stderr, "msiexec : %s\n", t);
	if (s->log) { fprintf(s->log, "%s\n", t); fflush(s->log); }
}
static char *strf(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static char *strf(const char *fmt, ...) {
	va_list ap;
	char *r = NULL;
	va_start(ap, fmt); if (vasprintf(&r, fmt, ap) < 0) abort(); va_end(ap);
	return r;
}
#define C(t, n) int n##_ = mdb_col(t, #n)

// --- proprietes --------------------------------------------------------------------------------------------------------
const char *msi_prop(Msi *s, const char *name) {
	if (s->deferred) { // une action differee ne voit presque rien
		if (!strcmp(name, "CustomActionData")) return s->data ? s->data : "";
		if (strcmp(name, "ProductCode") && strcmp(name, "UserSID") && strcmp(name, "ProductLanguage")) return "";
	}
	for (int i = 0; i < s->nprop; i++) if (!strcmp(s->prop[i].name, name)) return s->prop[i].value;
	return "";
}
void msi_set_prop(Msi *s, const char *name, const char *value) {
	int i = 0;
	while (i < s->nprop && strcmp(s->prop[i].name, name)) i++;
	if (i < s->nprop) {
		char *v = value && *value ? strdup(value) : NULL;
		free(s->prop[i].value);
		if (v) s->prop[i].value = v;
		else { free(s->prop[i].name); memmove(s->prop + i, s->prop + i + 1, (--s->nprop - i) * sizeof *s->prop); }
	} else if (value && *value) {
		s->prop = realloc(s->prop, (s->nprop + 1) * sizeof *s->prop);
		s->prop[s->nprop++] = (Prop){strdup(name), strdup(value)};
	}
}

// --- conditions ------------------------------------------------------------------------------------------------------------
typedef struct { const char *p; Msi *s; bool err; int depth; } Cond;
typedef struct { bool isnum, literal, none; long num; char str[512]; } Val;
static void skip(Cond *c) { while (isspace((unsigned char)*c->p)) c->p++; }
static bool ident(char ch) { return isalnum((unsigned char)ch) || ch == '_' || ch == '.'; }
static bool word(Cond *c, const char *w) {
	skip(c);
	size_t n = strlen(w);
	if (strncasecmp(c->p, w, n) || ident(c->p[n])) return false;
	c->p += n;
	return true;
}
static bool to_number(const char *s, long *v) {
	const char *d = s + (*s == '-');
	if (!*d || strlen(d) > 10) return false;
	for (const char *p = d; *p; p++) if (!isdigit((unsigned char)*p)) return false;
	*v = strtol(s, NULL, 10);
	return true;
}
static Feat *feat_of(Msi *s, const char *n) {
	for (int i = 0; i < s->nfeat; i++) if (!strcmp(s->feat[i].name, n)) return &s->feat[i];
	return NULL;
}
static Comp *comp_of(Msi *s, const char *n) {
	for (int i = 0; i < s->ncomp; i++) if (!strcmp(s->comp[i].name, n)) return &s->comp[i];
	return NULL;
}
static void term(Cond *c, Val *v) {
	memset(v, 0, sizeof *v);
	skip(c);
	if (*c->p == '"') {
		const char *e = strchr(c->p + 1, '"');
		if (!e) { c->err = true; c->p += strlen(c->p); return; }
		snprintf(v->str, sizeof v->str, "%.*s", (int)(e - c->p - 1), c->p + 1);
		v->literal = true;
		c->p = e + 1;
		return;
	}
	if (isdigit((unsigned char)*c->p) || (*c->p == '-' && isdigit((unsigned char)c->p[1]))) {
		char *e;
		v->num = strtol(c->p, &e, 10);
		v->isnum = v->literal = true;
		c->p = e;
		return;
	}
	char kind = 0;
	if (*c->p && strchr("%$?&!", *c->p)) kind = *c->p++;
	char name[256];
	size_t n = 0;
	while (ident(*c->p) && n < sizeof name - 1) name[n++] = *c->p++;
	name[n] = 0;
	if (!n) { c->err = true; if (*c->p) c->p++; return; }
	if (kind == '%') { const char *e = env_get(name); snprintf(v->str, sizeof v->str, "%s", e ? e : ""); }
	else if (kind) {
		v->isnum = true;
		v->num = -1;
		if (!c->s->costed) v->none = true;
		else if (kind == '$' || kind == '?') {
			Comp *k = comp_of(c->s, name);
			if (k) v->num = kind == '$' ? k->on ? 3 : k->off ? 2 : -1 : k->was ? 3 : 2;
		} else {
			Feat *f = feat_of(c->s, name);
			if (f) v->num = kind == '&' ? f->on ? 3 : f->was ? 2 : -1 : f->was ? 3 : 2;
		}
	} else snprintf(v->str, sizeof v->str, "%s", msi_prop(c->s, name));
}
static bool truth(const Val *v) { return v->isnum ? v->num != 0 && !v->none : *v->str != 0; }
static bool compare(Cond *c, Val *a, Val *b, const char *op, bool nocase) {
	long x = 0, y = 0;
	bool na = a->isnum, nb = b->isnum;
	if (na) x = a->num;
	if (nb) y = b->num;
	// un texte compare a un nombre devient un nombre, s'il en est un
	if (na && !nb) { if (!to_number(b->str, &y)) return !strcmp(op, "<>"); nb = true; }
	else if (nb && !na) { if (!to_number(a->str, &x)) return !strcmp(op, "<>"); na = true; }
	else if (!na && !nb && !a->literal && !b->literal && to_number(a->str, &x) && to_number(b->str, &y)) na = nb = true;
	if (na && nb) {
		if (!strcmp(op, "=")) return x == y;
		if (!strcmp(op, "<>")) return x != y;
		if (!strcmp(op, "<")) return x < y;
		if (!strcmp(op, ">")) return x > y;
		if (!strcmp(op, "<=")) return x <= y;
		if (!strcmp(op, ">=")) return x >= y;
		if (!strcmp(op, "><")) return (x & y) != 0;
		if (!strcmp(op, "<<")) return ((unsigned long)x >> 16) == (unsigned long)y;
		return (x & 0xffff) == y;
	}
	int r = nocase ? strcasecmp(a->str, b->str) : strcmp(a->str, b->str);
	if (!strcmp(op, "=")) return !r;
	if (!strcmp(op, "<>")) return r != 0;
	if (!strcmp(op, "<")) return r < 0;
	if (!strcmp(op, ">")) return r > 0;
	if (!strcmp(op, "<=")) return r <= 0;
	if (!strcmp(op, ">=")) return r >= 0;
	size_t n = strlen(a->str), m = strlen(b->str);
	if (!strcmp(op, "><")) return nocase ? strcasestr(a->str, b->str) != NULL : strstr(a->str, b->str) != NULL;
	if (!strcmp(op, "<<")) return m <= n && !(nocase ? strncasecmp(a->str, b->str, m) : strncmp(a->str, b->str, m));
	return m <= n && !(nocase ? strcasecmp(a->str + n - m, b->str) : strcmp(a->str + n - m, b->str));
}
static bool expr(Cond *c, int level);
static bool simple(Cond *c) {
	skip(c);
	if (++c->depth > 64) { c->err = true; c->p += strlen(c->p); return false; }
	bool r = false;
	if (*c->p == '(') {
		c->p++;
		r = expr(c, 0);
		skip(c);
		if (*c->p == ')') c->p++; else c->err = true;
	} else if (word(c, "NOT")) r = !simple(c);
	else {
		Val a, b;
		term(c, &a);
		skip(c);
		bool nocase = *c->p == '~';
		if (nocase) c->p++;
		static const char *const ops[] = {"<>", "<=", ">=", "><", "<<", ">>", "=", "<", ">"};
		const char *op = NULL;
		for (size_t i = 0; i < sizeof ops / sizeof *ops && !op; i++) if (!strncmp(c->p, ops[i], strlen(ops[i]))) op = ops[i];
		if (op) {
			c->p += strlen(op);
			term(c, &b);
			r = compare(c, &a, &b, op, nocase);
		} else { r = truth(&a); if (nocase) c->err = true; }
	}
	c->depth--;
	return r;
}
static bool expr(Cond *c, int level) { // IMP, EQV, XOR, OR, AND du plus lache au plus serre
	static const char *const op[] = {"IMP", "EQV", "XOR", "OR", "AND"};
	if (level == 5) return simple(c);
	bool a = expr(c, level + 1);
	while (!c->err && word(c, op[level])) {
		bool b = expr(c, level + 1);
		a = level == 0 ? !a || b : level == 1 ? a == b : level == 2 ? a != b : level == 3 ? a || b : a && b;
	}
	return a;
}
int msi_condition(Msi *s, const char *text) {
	Cond c = {text, s, false, 0};
	if (!text) return 2;
	skip(&c);
	if (!*c.p) return 2;
	bool r = expr(&c, 0);
	skip(&c);
	return c.err || *c.p ? 3 : r;
}
static bool cond_ok(Msi *s, const char *text) { int r = msi_condition(s, text); return r == 1 || r == 2; }

// --- texte [formate] ------------------------------------------------------------------------------------------------------
typedef struct { char *p; size_t n, room; } Str;
static void add(Str *s, const char *p, size_t n) {
	if (s->n + n + 1 > s->room) s->p = realloc(s->p, s->room = (s->n + n) * 2 + 64);
	memcpy(s->p + s->n, p, n);
	s->n += n;
	s->p[s->n] = 0;
}
static char *file_target(Msi *s, const char *key);
static void fmt(Msi *s, Str *out, const char *p, const char *end, const char *const *fields, int nf, int *refs, int *missing, int depth) {
	while (p < end && out->n < 1 << 20) {
		if (*p == '[' && depth < 16) {
			if (p + 3 < end && p[1] == '\\' && p[3] == ']') { add(out, p + 2, 1); p += 4; continue; }
			const char *q = p + 1;
			for (int level = 1; q < end; q++) { if (*q == '[') level++; else if (*q == ']' && !--level) break; }
			if (q >= end) { add(out, p, 1); p++; continue; }
			Str in = {0};
			fmt(s, &in, p + 1, q, fields, nf, refs, missing, depth + 1);
			const char *n = in.p ? in.p : "", *v = NULL;
			char *tmp = NULL;
			(*refs)++;
			if (!strcmp(n, "~")) { add(out, "", 1); (*refs)--; }
			else if (*n == '#' || *n == '!') v = tmp = file_target(s, n + 1);
			else if (*n == '$') { Comp *c = comp_of(s, n + 1); v = c && s->costed ? msi_prop(s, c->dir) : ""; }
			else if (*n == '%') v = env_get(n + 1);
			else {
				char *e;
				long i = strtol(n, &e, 10);
				if (fields && *n && !*e && i >= 0) v = i < nf ? fields[i] : "";
				else if (*n) v = msi_prop(s, n);
				else v = "";
			}
			if (strcmp(n, "~")) {
				if (v && *v) add(out, v, strlen(v)); else (*missing)++;
			}
			free(tmp); free(in.p);
			p = q + 1;
		} else if (*p == '{' && depth < 16) { // {…[X]…} disparait si X est vide
			const char *q = p + 1;
			for (int level = 1; q < end; q++) { if (*q == '{') level++; else if (*q == '}' && !--level) break; }
			if (q >= end) { add(out, p, 1); p++; continue; }
			Str in = {0};
			int r = 0, m = 0;
			fmt(s, &in, p + 1, q, fields, nf, &r, &m, depth + 1);
			if (!r) add(out, "{", 1);
			if (!r || !m) { if (in.n) add(out, in.p, in.n); }
			if (!r) add(out, "}", 1);
			free(in.p);
			p = q + 1;
		} else { add(out, p, 1); p++; }
	}
}
char *msi_format(Msi *s, const char *text, const char *const *fields, int nfields, size_t *len) {
	Str out = {0};
	int r = 0, m = 0;
	add(&out, "", 0);
	if (text) fmt(s, &out, text, text + strlen(text), fields, nfields, &r, &m, 0);
	if (len) *len = out.n;
	return out.p;
}
static char *F(Msi *s, const char *text) { return msi_format(s, text, NULL, 0, NULL); }

// --- noms et dossiers -----------------------------------------------------------------------------------------------------
// « court|long » : le long ; faux si ce n'est pas un nom de fichier sur.
static bool long_name(const char *spec, char *out, size_t n) {
	const char *bar = strchr(spec, '|');
	const char *l = bar ? bar + 1 : spec;
	char t[1024];
	if (strchr(l, '\\') || strchr(l, '/') || !chemin_sur(l, t, sizeof t)) return false;
	snprintf(out, n, "%s", t);
	return true;
}
static char *join(const char *dir, const char *name) { return strf("%s%s%s", dir, *dir && dir[strlen(dir) - 1] == '\\' ? "" : "\\", name); }
static char *dir_slash(const char *p) {
	size_t n = strlen(p);
	char *r = strf("%s%s", p, n && p[n - 1] == '\\' ? "" : "\\");
	for (char *c = r; *c; c++) if (*c == '/') *c = '\\';
	return r;
}
// Chemin Linux d'un chemin Windows complet venu du paquet : refuse ce qui n'est pas absolu ou remonte.
static bool lin_of(const char *win, char *out, size_t n) {
	if (!isalpha((unsigned char)win[0]) || win[1] != ':' || (win[2] != '\\' && win[2] != '/')) return false;
	for (const char *p = win + 2; (p = strstr(p, "..")); p += 2) if ((p[-1] == '\\' || p[-1] == '/') && (!p[2] || p[2] == '\\' || p[2] == '/')) return false;
	win2lin(win, out, n);
	return true;
}
static int dir_row(MsiTable *t, const char *key) {
	int k = mdb_col(t, "Directory");
	for (int i = 0; t && i < t->nrows; i++) if (!strcmp(mdb_s(t, i, k), key)) return i;
	return -1;
}
typedef struct { char **done; int n; } Marks;
static void resolve_dir(Msi *s, MsiTable *t, int row, char *state, int depth) {
	C(t, Directory); C(t, Directory_Parent); C(t, DefaultDir);
	if (state[row]) return;
	state[row] = 1;
	const char *key = mdb_s(t, row, Directory_), *parent = mdb_s(t, row, Directory_Parent_), *def = mdb_s(t, row, DefaultDir_);
	int up = *parent && strcmp(parent, key) ? dir_row(t, parent) : -1;
	if (up >= 0 && depth < 64) resolve_dir(s, t, up, state, depth + 1);
	const char *v = msi_prop(s, key);
	char *path = NULL;
	if (*v && !(s->admin && strcmp(key, "TARGETDIR"))) {
		char w[4096];
		if (*v == '/') lin2win(v, w, sizeof w); // « TARGETDIR=/chemin/linux » : le meme dossier vu de Windows
		path = dir_slash(*v == '/' ? w : v);
	}
	else if (up < 0) path = dir_slash(*msi_prop(s, "ROOTDRIVE") ? msi_prop(s, "ROOTDRIVE") : "C:\\");
	else {
		char target[600], name[600];
		snprintf(target, sizeof target, "%.*s", (int)strcspn(def, ":"), def);
		const char *base = msi_prop(s, parent);
		if (!strcmp(target, ".")) path = dir_slash(base);
		else if (long_name(target, name, sizeof name)) { char *j = join(base, name); path = dir_slash(j); free(j); }
		else { warn(s, "nom de dossier refuse : %s", target); path = dir_slash(base); }
	}
	msi_set_prop(s, key, path);
	free(path);
}
static void resolve_all(Msi *s) {
	MsiTable *t = mdb_table(s->db, "Directory");
	if (!t) return;
	char *state = calloc(t->nrows + 1, 1);
	for (int i = 0; i < t->nrows; i++) resolve_dir(s, t, i, state, 0);
	free(state);
}
// Dossier source (relatif) d'un repertoire, pour les fichiers non compresses.
static char *source_dir(Msi *s, const char *key, int depth) {
	MsiTable *t = mdb_table(s->db, "Directory");
	int row = dir_row(t, key);
	if (row < 0 || depth > 64) return strdup("");
	C(t, Directory_Parent); C(t, DefaultDir);
	const char *parent = mdb_s(t, row, Directory_Parent_), *def = mdb_s(t, row, DefaultDir_);
	if (!*parent || !strcmp(parent, key)) return strdup("");
	char *up = source_dir(s, parent, depth + 1), spec[600], name[600];
	const char *colon = strchr(def, ':');
	snprintf(spec, sizeof spec, "%.*s", colon ? 600 : (int)strcspn(def, ":"), colon ? colon + 1 : def);
	int32_t wc = 0;
	mdb_summary(s->db, 15, &wc, NULL, NULL);
	if (wc & 1) { char *bar = strchr(spec, '|'); if (bar) *bar = 0; } // noms courts
	if (!strcmp(spec, ".") || !long_name(spec, name, sizeof name)) return up;
	char *r = strf("%s%s\\", up, name);
	free(up);
	return r;
}
const char *msi_target_of(Msi *s, const char *dir) { return msi_prop(s, dir); }
void msi_set_target(Msi *s, const char *dir, const char *path) {
	MsiTable *t = mdb_table(s->db, "Directory");
	char *v = dir_slash(path);
	msi_set_prop(s, dir, v);
	free(v);
	if (!s->costed || !t || dir_row(t, dir) < 0) return;
	// les dossiers en dessous suivent
	C(t, Directory); C(t, Directory_Parent);
	char *state = calloc(t->nrows + 1, 1);
	for (int i = 0; i < t->nrows; i++) {
		int r = i;
		bool below = false;
		for (int k = 0; r >= 0 && k < 64; k++) {
			const char *p = mdb_s(t, r, Directory_Parent_);
			if (!strcmp(p, mdb_s(t, r, Directory_))) break;
			if (!strcmp(p, dir)) { below = true; break; }
			r = dir_row(t, p);
		}
		if (below) msi_set_prop(s, mdb_s(t, i, Directory_), NULL);
		else state[i] = 1;
	}
	for (int i = 0; i < t->nrows; i++) if (!state[i]) resolve_dir(s, t, i, state, 0);
	free(state);
}
static int file_row(Msi *s, MsiTable **tp, const char *key) {
	MsiTable *t = *tp = mdb_table(s->db, "File");
	int k = mdb_col(t, "File");
	for (int i = 0; t && i < t->nrows; i++) if (!strcmp(mdb_s(t, i, k), key)) return i;
	return -1;
}
// Chemin d'installation d'une ligne de File ; NULL si le nom est refuse.
static char *row_target(Msi *s, MsiTable *t, int row) {
	C(t, Component_); C(t, FileName);
	Comp *c = comp_of(s, mdb_s(t, row, Component__));
	char name[600];
	if (!c || !*msi_prop(s, c->dir) || !long_name(mdb_s(t, row, FileName_), name, sizeof name)) return NULL;
	return join(msi_prop(s, c->dir), name);
}
static char *file_target(Msi *s, const char *key) {
	MsiTable *t;
	int r = file_row(s, &t, key);
	return r >= 0 && s->costed ? row_target(s, t, r) : NULL;
}
static char *key_path(Msi *s, const Comp *c) {
	if (c->attrs & 4) { // valeur du registre
		MsiTable *t = mdb_table(s->db, "Registry");
		int k = mdb_col(t, "Registry");
		C(t, Root); C(t, Key); C(t, Name);
		for (int i = 0; t && i < t->nrows; i++) if (!strcmp(mdb_s(t, i, k), c->key)) {
			char *key = F(s, mdb_s(t, i, Key_)), *name = F(s, mdb_s(t, i, Name_));
			int root = mdb_i(t, i, Root_);
			if (root < 0) root = *msi_prop(s, "ALLUSERS") ? 2 : 1;
			char *r = strf("%02d:\\%s\\%s", root, key, name);
			free(key); free(name);
			return r;
		}
		return strdup("");
	}
	if (*c->key) { char *p = file_target(s, c->key); return p ? p : strdup(""); }
	return strdup(msi_prop(s, c->dir));
}

// --- journal d'annulation -------------------------------------------------------------------------------------------------
enum { U_FILE_NEW, U_FILE_OLD, U_DIR_NEW, U_DIR_GONE, U_VALUE, U_KEY_NEW, U_ACTION, U_SERVICE_NEW, U_SERVICE_RUN, U_SERVICE_STOPPED };
typedef struct Undo { int kind, root, view; char *a, *b; uint32_t type, size; uint8_t *data; char *where, *text; bool had; struct Undo *next; } Undo;
struct Tx { Undo *undo, *commit; char dir[600]; int nbackup; HANDLE async[64]; int nasync; };
static Undo *push(Undo **list, int kind, const char *a, const char *b) {
	Undo *u = calloc(1, sizeof *u);
	u->kind = kind; u->a = a ? strdup(a) : NULL; u->b = b ? strdup(b) : NULL;
	u->next = *list;
	*list = u;
	return u;
}
static void make_parents(Msi *s, const char *lin) {
	char p[4096];
	snprintf(p, sizeof p, "%s", lin);
	for (char *c = strchr(p + 1, '/'); c; c = strchr(c + 1, '/')) {
		*c = 0;
		if (!mkdir(p, 0755) && s->tx) push(&s->tx->undo, U_DIR_NEW, p, NULL);
		*c = '/';
	}
}
static bool move_file(const char *from, const char *to) {
	if (!rename(from, to)) return true;
	if (errno != EXDEV) return false;
	int in = open(from, O_RDONLY | O_CLOEXEC), out = in < 0 ? -1 : open(to, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
	bool ok = out >= 0;
	char b[65536];
	for (ssize_t n; ok && (n = read(in, b, sizeof b));) ok = n > 0 && write(out, b, n) == n;
	if (in >= 0) close(in);
	if (out >= 0) close(out);
	if (ok) unlink(from);
	return ok;
}
// Avant de changer ou creer un fichier : l'ancien est mis de cote. keep : on en garde une copie en place.
static void tx_file(Msi *s, const char *lin, bool keep) {
	Tx *tx = s->tx;
	struct stat st;
	if (!tx) return;
	if (lstat(lin, &st)) { make_parents(s, lin); push(&tx->undo, U_FILE_NEW, lin, NULL); return; }
	if (S_ISDIR(st.st_mode)) return;
	if (!*tx->dir) {
		win2lin("C:\\Windows\\Temp", tx->dir, sizeof tx->dir - 40);
		snprintf(tx->dir + strlen(tx->dir), 40, "/msi-%d-%lx", (int)getpid(), (long)time(NULL));
		mkdir(tx->dir, 0700);
	}
	char b[700];
	snprintf(b, sizeof b, "%s/%d", tx->dir, tx->nbackup++);
	if (keep) {
		int in = open(lin, O_RDONLY | O_CLOEXEC), out = in < 0 ? -1 : open(b, O_WRONLY | O_CREAT | O_CLOEXEC, 0644);
		char buf[65536];
		for (ssize_t n; out >= 0 && (n = read(in, buf, sizeof buf)) > 0;) if (write(out, buf, n) != n) break;
		if (in >= 0) close(in);
		if (out >= 0) close(out);
		push(&tx->undo, U_FILE_OLD, lin, b);
	} else if (move_file(lin, b)) push(&tx->undo, U_FILE_OLD, lin, b);
}
static void remove_empty_dir(Msi *s, const char *lin) {
	if (!rmdir(lin) && s->tx) push(&s->tx->undo, U_DIR_GONE, lin, NULL);
}

// --- registre ---------------------------------------------------------------------------------------------------------------
bool msi_reg_get(int root, const char *key, const char *name, int view, uint32_t *type, char *out, uint32_t *size) {
	HANDLE h;
	if (w_RegOpenKeyExA(HK(root), key, 0, 0x20019 | view, &h)) return false;
	DWORD t = 0, n = *size;
	long r = w_RegQueryValueExA(h, name, NULL, &t, out, &n);
	w_RegCloseKey(h);
	if (r) return false;
	if (type) *type = t;
	*size = n;
	return true;
}
char *msi_reg_str(int root, const char *key, const char *name, int view) {
	uint32_t n = 65536, t;
	char *b = malloc(n + 1);
	if (!msi_reg_get(root, key, name, view, &t, b, &n) || (t != 1 && t != 2 && t != 7)) { free(b); return NULL; }
	b[n < 65536 ? n : 65536] = 0;
	return b;
}
bool msi_reg_subkey(int root, const char *key, int index, int view, char *out, uint32_t n) {
	HANDLE h;
	if (w_RegOpenKeyExA(HK(root), key, 0, 0x20019 | view, &h)) return false;
	DWORD len = n;
	long r = w_RegEnumKeyExA(h, index, out, &len, NULL, NULL, NULL, NULL);
	w_RegCloseKey(h);
	return !r;
}
static void key_new(Msi *s, int root, const char *key, int view) { // note les niveaux qui vont naitre
	if (!s->tx) return;
	char p[2048];
	snprintf(p, sizeof p, "%s", key);
	HANDLE h;
	for (;;) {
		if (!w_RegOpenKeyExA(HK(root), p, 0, 0x20019 | view, &h)) { w_RegCloseKey(h); break; }
		char *c = strrchr(p, '\\');
		if (!c) break;
		*c = 0;
	}
	size_t have = strlen(p), n = strlen(key);
	if (have == n) return;
	for (const char *c = key + have + 1; ; c++) {
		if (*c == '\\' || !*c) {
			char t[2048];
			snprintf(t, sizeof t, "%.*s", (int)(c - key), key);
			Undo *u = push(&s->tx->undo, U_KEY_NEW, t, NULL);
			u->root = root; u->view = view;
			if (!*c) break;
		}
	}
}
static void value_save(Msi *s, int root, const char *key, const char *name, int view) {
	if (!s->tx) return;
	Undo *u = push(&s->tx->undo, U_VALUE, key, name);
	u->root = root; u->view = view;
	uint32_t n = 65536;
	u->data = malloc(n);
	u->had = msi_reg_get(root, key, name, view, &u->type, (char *)u->data, &n);
	u->size = u->had ? n : 0;
}
static bool reg_key(Msi *s, int root, const char *key, int view) {
	HANDLE h;
	DWORD disp;
	key_new(s, root, key, view);
	if (w_RegCreateKeyExA(HK(root), key, 0, NULL, 0, 0x2001f | view, NULL, &h, &disp)) return false;
	w_RegCloseKey(h);
	return true;
}
static bool reg_set(Msi *s, int root, const char *key, const char *name, uint32_t type, const void *data, uint32_t size, int view) {
	HANDLE h;
	DWORD disp;
	key_new(s, root, key, view);
	if (w_RegCreateKeyExA(HK(root), key, 0, NULL, 0, 0x2001f | view, NULL, &h, &disp)) return false;
	value_save(s, root, key, name, view);
	long r = w_RegSetValueExA(h, name, 0, type, data, size);
	w_RegCloseKey(h);
	return !r;
}
static bool reg_sz(Msi *s, int root, const char *key, const char *name, const char *value, int view) { return reg_set(s, root, key, name, 1, value, strlen(value) + 1, view); }
static void reg_del_value(Msi *s, int root, const char *key, const char *name, int view) {
	HANDLE h;
	if (w_RegOpenKeyExA(HK(root), key, 0, 0x2001f | view, &h)) return;
	value_save(s, root, key, name, view);
	w_RegDeleteValueA(h, name);
	w_RegCloseKey(h);
}
// Efface la cle si elle est vide ; ses valeurs et sous-cles d'abord avec tree.
static void reg_del_key(Msi *s, int root, const char *key, int view, bool tree) {
	HANDLE h;
	if (w_RegOpenKeyExA(HK(root), key, 0, 0x2001f | view, &h)) return;
	char name[600];
	DWORD n, vn = sizeof name;
	if (tree) {
		char sub[600];
		while ((n = sizeof sub, !w_RegEnumKeyExA(h, 0, sub, &n, NULL, NULL, NULL, NULL))) {
			char *p = strf("%s\\%s", key, sub);
			reg_del_key(s, root, p, view, true);
			free(p);
			HANDLE t;
			if (!w_RegOpenKeyExA(HK(root), key, 0, 0x20019 | view, &t)) { DWORD k = sizeof name; char first[600]; long r = w_RegEnumKeyExA(t, 0, first, &k, NULL, NULL, NULL, NULL); w_RegCloseKey(t); if (!r && !strcmp(first, sub)) break; } else break;
		}
		for (int i = 0; i < 4096 && (vn = sizeof name, !w_RegEnumValueA(h, 0, name, &vn, NULL, NULL, NULL, NULL)); i++) { value_save(s, root, key, name, view); w_RegDeleteValueA(h, name); }
	}
	n = sizeof name; vn = sizeof name;
	bool empty = w_RegEnumKeyExA(h, 0, name, &n, NULL, NULL, NULL, NULL) && w_RegEnumValueA(h, 0, name, &vn, NULL, NULL, NULL, NULL);
	w_RegCloseKey(h);
	if (empty && !w_RegDeleteKeyExA(HK(root), key, view, 0) && s->tx) {
		Undo *u = push(&s->tx->undo, U_VALUE, key, NULL); // la recreer suffit
		u->root = root; u->view = view;
	}
}
// Cles videes : on remonte tant que la cle n'est pas une de celles que Windows a toujours.
static void reg_prune(Msi *s, int root, const char *key, int view) {
	char p[2048];
	snprintf(p, sizeof p, "%s", key);
	static const char *const keep[] = {"software", "software\\classes", "software\\microsoft", "software\\microsoft\\windows", "software\\microsoft\\windows\\currentversion", "software\\wow6432node", "system", "system\\currentcontrolset", "system\\currentcontrolset\\services",
		"software\\microsoft\\windows\\currentversion\\run", "software\\microsoft\\windows\\currentversion\\uninstall", "software\\microsoft\\windows\\currentversion\\app paths", "software\\classes\\clsid", "environment", "software\\policies"};
	for (;;) {
		for (size_t i = 0; i < sizeof keep / sizeof *keep; i++) if (!strcasecmp(p, keep[i])) return;
		HANDLE h;
		reg_del_key(s, root, p, view, false);
		if (!w_RegOpenKeyExA(HK(root), p, 0, 0x20019 | view, &h)) { w_RegCloseKey(h); return; } // pas vide
		char *c = strrchr(p, '\\');
		if (!c) return;
		*c = 0;
	}
}

static int run_custom(Msi *s, const char *action, int type, const char *source, const char *target, const char *where, const char *text);
static void rollback(Msi *s) {
	Tx *tx = s->tx;
	s->tx = NULL; // rien de ce qui suit n'est note
	for (Undo *u = tx->undo; u; u = u->next) {
		switch (u->kind) {
		case U_FILE_NEW: unlink(u->a); break;
		case U_FILE_OLD: unlink(u->a); cab_mkparents(u->a); move_file(u->b, u->a); break;
		case U_DIR_NEW: rmdir(u->a); break;
		case U_DIR_GONE: mkdir(u->a, 0755); break;
		case U_KEY_NEW: reg_del_key(s, u->root, u->a, u->view, false); break;
		case U_VALUE:
			if (!u->b) reg_key(s, u->root, u->a, u->view);
			else if (u->had) reg_set(s, u->root, u->a, u->b, u->type, u->data, u->size, u->view);
			else reg_del_value(s, u->root, u->a, u->b, u->view);
			break;
		case U_ACTION: {
			s->deferred = u->a; s->data = u->b; s->runmode = 17;
			MsiTable *t = mdb_table(s->db, "CustomAction");
			C(t, Action); C(t, Type); C(t, Source); C(t, Target);
			for (int i = 0; t && i < t->nrows; i++) if (!strcmp(mdb_s(t, i, Action_), u->a)) run_custom(s, u->a, mdb_i(t, i, Type_), mdb_s(t, i, Source_), mdb_s(t, i, Target_), u->where, u->text);
			s->deferred = s->data = NULL; s->runmode = 0;
			break;
		}
		case U_SERVICE_NEW: svc_delete(u->a); break;
		case U_SERVICE_RUN: svc_stop(u->a, true); break;
		case U_SERVICE_STOPPED: svc_start(u->a, NULL, false); break;
		}
	}
	s->tx = tx;
}
static void tx_end(Msi *s, bool ok) {
	Tx *tx = s->tx;
	if (!tx) return;
	if (!ok) rollback(s);
	for (Undo *u = tx->undo, *n; u; u = n) {
		n = u->next;
		if (u->kind == U_FILE_OLD) unlink(u->b);
		free(u->a); free(u->b); free(u->data); free(u);
	}
	for (Undo *u = tx->commit, *n; u; u = n) { n = u->next; free(u->a); free(u->b); free(u->where); free(u->text); free(u); }
	if (*tx->dir) rmdir(tx->dir);
	free(tx);
	s->tx = NULL;
}

// --- actions personnalisees -------------------------------------------------------------------------------------------------
static bool binary_to_file(Msi *s, const char *name, const char *lin) {
	char sn[300];
	snprintf(sn, sizeof sn, "Binary.%s", name);
	MsiStream *m = mdb_stream(s->db, sn);
	if (!m) return false;
	int fd = open(lin, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC | O_NOFOLLOW, 0755);
	uint8_t b[65536];
	bool ok = fd >= 0;
	for (uint64_t at = 0; ok && at < mst_size(m);) {
		int64_t n = mst_read(m, at, b, sizeof b);
		ok = n > 0 && write(fd, b, n) == n;
		at += n;
	}
	if (fd >= 0) close(fd);
	mst_close(m);
	return ok;
}
static char *temp_binary(Msi *s, const char *name) { // chemin Windows, NULL si le flux manque
	static int n;
	char *win = strf("C:\\Windows\\Temp\\msi%d-%d.tmp", (int)getpid(), ++n), lin[4096];
	win2lin(win, lin, sizeof lin);
	cab_mkparents(lin);
	if (binary_to_file(s, name, lin)) return win;
	free(win);
	return NULL;
}
static int run_exe(Msi *s, const char *exe, const char *args, const char *dir, int type) {
	char *cmd = exe ? strf("\"%s\" %s", exe, args) : strdup(args);
	logf_(s, "programme : %s", cmd);
	struct { HANDLE process, thread; uint32_t pid, tid; } pi = {0};
	struct { DWORD cb; void *rest[20]; } si = {sizeof si, {0}};
	bool ok = w_CreateProcessA(NULL, cmd, NULL, NULL, 0, 0, NULL, dir && *dir ? dir : NULL, &si, (void **)&pi);
	free(cmd);
	if (!ok) return 1721;
	w_CloseHandle(pi.thread);
	if (type & 0x80) { // asynchrone : attendue a la fin, ou jamais
		if (!(type & 0x40) && s->tx && s->tx->nasync < 64) { s->tx->async[s->tx->nasync++] = pi.process; return 0; }
		w_CloseHandle(pi.process);
		return 0;
	}
	w_WaitForSingleObject(pi.process, ~0u);
	DWORD code = 1;
	w_GetExitCodeProcess(pi.process, &code);
	w_CloseHandle(pi.process);
	return code ? 1722 : 0;
}
static int run_dll(Msi *s, const char *dll, const char *entry) {
	HANDLE m = w_LoadLibraryA(dll);
	void *fn = m ? w_GetProcAddress(m, entry) : NULL;
	if (!fn) { warn(s, "action personnalisee : %s introuvable dans %s", entry, dll); return 1723; }
	unsigned long h = msidll_session_handle(s);
	unsigned r = ((unsigned (WINAPI *)(unsigned long))fn)(h);
	msidll_release(h);
	return r == 259 || r == 1626 ? 0 : r;
}
// Rend 0, ou un code d'erreur. target et source viennent tels quels de la table.
static int run_custom(Msi *s, const char *action, int type, const char *source, const char *target, const char *where, const char *text) {
	int base = type & 0x3f, r = 0;
	char *t = NULL, *exe = NULL;
	logf_(s, "action personnalisee %s (type %d)", action, type);
	switch (base) {
	case 51: t = F(s, target); msi_set_prop(s, source, t); break;
	case 35: {
		t = F(s, target);
		MsiTable *d = mdb_table(s->db, "Directory");
		if (dir_row(d, source) < 0) r = 1603; else msi_set_target(s, source, t);
		break;
	}
	case 19: {
		MsiTable *e = mdb_table(s->db, "Error");
		C(e, Error); C(e, Message);
		t = NULL;
		for (int i = 0; e && i < e->nrows; i++) if (*target && mdb_i(e, i, Error_) == atol(target)) t = F(s, mdb_s(e, i, Message_));
		if (!t) t = F(s, target);
		msi_message(s, 0x01000000, t);
		r = 1603;
		break;
	}
	case 1: case 2:
		exe = temp_binary(s, source);
		t = text ? strdup(text) : F(s, target);
		if (!exe) { r = 1603; break; }
		r = base == 1 ? run_dll(s, exe, target) : run_exe(s, exe, t, "C:\\", type);
		break;
	case 17: case 18: {
		exe = where ? strdup(where) : file_target(s, source);
		t = text ? strdup(text) : F(s, target);
		if (!exe) { r = 1603; break; }
		r = base == 17 ? run_dll(s, exe, target) : run_exe(s, exe, t, NULL, type);
		break;
	}
	case 34: t = text ? strdup(text) : F(s, target); r = run_exe(s, NULL, t, where ? where : msi_prop(s, source), type); break;
	case 50: exe = strdup(where ? where : msi_prop(s, source)); t = text ? strdup(text) : F(s, target); r = *exe ? run_exe(s, exe, t, NULL, type) : 1603; break;
	default:
		warn(s, "action %s : les scripts JScript et VBScript ne sont pas pris en charge", action);
		r = 1603;
	}
	free(t); free(exe);
	if (r && type & 0x40) { logf_(s, "action %s : echec %d ignore", action, r); r = 0; }
	return r;
}
static int custom_action(Msi *s, const char *action, int row, MsiTable *t) {
	C(t, Type); C(t, Source); C(t, Target);
	int type = mdb_i(t, row, Type_);
	const char *source = mdb_s(t, row, Source_), *target = mdb_s(t, row, Target_);
	if (type & 0x400 && s->tx) { // dans le script : differee, d'annulation ou de validation
		const char *data = msi_prop(s, action);
		// Comme Windows, la cible se formate maintenant : l'action differee ne verra plus les proprietes.
		int base = type & 0x3f;
		char *where = base == 17 || base == 18 ? file_target(s, source) : base == 34 || base == 50 ? strdup(msi_prop(s, source)) : NULL;
		char *text = base == 2 || base == 18 || base == 34 || base == 50 ? F(s, target) : NULL;
		if (type & 0x300) {
			Undo *u = push(type & 0x100 ? &s->tx->undo : &s->tx->commit, U_ACTION, action, data);
			u->where = where; u->text = text;
			return 0;
		}
		char *d = strdup(data);
		const char *was = s->deferred, *wd = s->data;
		s->deferred = action; s->data = d; s->runmode = 16;
		int r = run_custom(s, action, type, source, target, where, text);
		s->deferred = was; s->data = wd; s->runmode = 0;
		free(d); free(where); free(text);
		return r;
	}
	return run_custom(s, action, type, source, target, NULL, NULL);
}

// --- recherches ---------------------------------------------------------------------------------------------------------------
static bool exe_version(const char *win, uint32_t v[4]) {
	wchar16 *w = u16dup(win);
	DWORD h, n = w_GetFileVersionInfoSizeW(w, &h);
	uint8_t *b = n && n < 1 << 22 ? malloc(n) : NULL;
	uint32_t *f = NULL;
	unsigned len = 0;
	static const wchar16 root[] = {'\\', 0};
	bool ok = b && w_GetFileVersionInfoW(w, 0, n, b) && w_VerQueryValueW(b, root, (void **)&f, &len) && len >= 16;
	if (ok) { v[0] = f[2] >> 16; v[1] = f[2] & 0xffff; v[2] = f[3] >> 16; v[3] = f[3] & 0xffff; }
	free(b); free(w);
	return ok;
}
static int version_cmp(const char *a, const char *b) { // champ par champ
	for (int i = 0; i < 4; i++) {
		long x = strtol(a, (char **)&a, 10), y = strtol(b, (char **)&b, 10);
		if (x != y) return x < y ? -1 : 1;
		if (*a == '.') a++;
		if (*b == '.') b++;
	}
	return 0;
}
static bool signature_ok(Msi *s, MsiTable *t, int row, const char *win) { // le fichier convient-il ?
	C(t, MinVersion); C(t, MaxVersion); C(t, MinSize); C(t, MaxSize);
	char lin[4096];
	struct stat st;
	if (!lin_of(win, lin, sizeof lin) || stat(lin, &st) || !S_ISREG(st.st_mode)) return false;
	intptr_t mn = mdb_i(t, row, MinSize_), mx = mdb_i(t, row, MaxSize_);
	if ((mn != MSI_NULL && st.st_size < mn) || (mx != MSI_NULL && st.st_size > mx)) return false;
	const char *a = mdb_s(t, row, MinVersion_), *b = mdb_s(t, row, MaxVersion_);
	if (*a || *b) {
		uint32_t v[4];
		if (!exe_version(win, v)) return false;
		char x[80];
		snprintf(x, sizeof x, "%u.%u.%u.%u", v[0], v[1], v[2], v[3]);
		if ((*a && version_cmp(x, a) < 0) || (*b && version_cmp(x, b) > 0)) return false;
	}
	return true;
}
static char *search_dir(Msi *s, const char *dir, const char *name, MsiTable *sig, int row, int depth) {
	char lin[4096], *r = NULL;
	if (!lin_of(dir, lin, sizeof lin)) return NULL;
	DIR *d = opendir(lin);
	if (!d) return NULL;
	for (struct dirent *e; !r && (e = readdir(d));) {
		if (e->d_name[0] == '.') continue;
		char *p = join(dir, e->d_name);
		if (e->d_type == DT_REG && !strcasecmp(e->d_name, name) && signature_ok(s, sig, row, p)) r = strdup(p);
		else if (e->d_type == DT_DIR && depth > 0) { char *q = dir_slash(p); r = search_dir(s, q, name, sig, row, depth - 1); free(q); }
		free(p);
	}
	closedir(d);
	return r;
}
// Cherche « signature » et rend le chemin ou la valeur trouvee.
static char *search(Msi *s, const char *sig, int depth) {
	MsiTable *st = mdb_table(s->db, "Signature");
	int sk = mdb_col(st, "Signature"), fc = mdb_col(st, "FileName"), sr = -1;
	for (int i = 0; st && i < st->nrows; i++) if (!strcmp(mdb_s(st, i, sk), sig)) sr = i;
	char name[600] = "";
	if (sr >= 0) { const char *f = mdb_s(st, sr, fc), *bar = strchr(f, '|'); snprintf(name, sizeof name, "%s", bar ? bar + 1 : f); }
	if (depth > 8) return NULL;
	MsiTable *t = mdb_table(s->db, "RegLocator");
	if (t) {
		C(t, Signature_); C(t, Root); C(t, Key); C(t, Name); C(t, Type);
		for (int i = 0; i < t->nrows; i++) {
			if (strcmp(mdb_s(t, i, Signature__), sig)) continue;
			char *key = F(s, mdb_s(t, i, Key_)), *vn = F(s, mdb_s(t, i, Name_));
			intptr_t type = mdb_i(t, i, Type_);
			if (type == MSI_NULL) type = 2;
			int view = type & 16 ? 0x100 : s->x64 ? 0x200 : 0x200, root = mdb_i(t, i, Root_);
			uint32_t n = 65536, vt = 0;
			char *b = calloc(n + 2, 1), *out = NULL;
			if (msi_reg_get(root, key, vn, view, &vt, b, &n)) {
				if (vt == 1 || vt == 2) {
					if (vt == 2) out = strf("#%%%s", b);
					else out = *b == '#' ? strf("#%s", b) : strdup(b);
					if ((type & 15) != 2) { free(out); out = strdup(b); }
				} else if (vt == 4 && n >= 4) { uint32_t v; memcpy(&v, b, 4); out = strf("#%u", v); }
				else if (vt == 3) { out = malloc(2 * n + 3); strcpy(out, "#x"); for (uint32_t k = 0; k < n; k++) sprintf(out + 2 + 2 * k, "%02X", (uint8_t)b[k]); }
				else if (vt == 7) out = strdup(b);
			}
			free(b); free(key); free(vn);
			if (!out || (type & 15) == 2) return out;
			char lin[4096];
			struct stat fs;
			char *r = NULL;
			if ((type & 15) == 1 && sr >= 0) { if (signature_ok(s, st, sr, out)) r = strdup(out); else if (*name) { char *p = dir_slash(out); r = search_dir(s, p, name, st, sr, 0); free(p); } }
			else if (lin_of(out, lin, sizeof lin) && !stat(lin, &fs)) r = S_ISDIR(fs.st_mode) ? dir_slash(out) : strdup(out);
			free(out);
			return r;
		}
	}
	if ((t = mdb_table(s->db, "IniLocator"))) {
		C(t, Signature_); C(t, FileName); C(t, Section); C(t, Key);
		for (int i = 0; i < t->nrows; i++) {
			if (strcmp(mdb_s(t, i, Signature__), sig)) continue;
			const char *f = mdb_s(t, i, FileName_), *bar = strchr(f, '|');
			char v[2048] = "";
			w_GetPrivateProfileStringA(mdb_s(t, i, Section_), mdb_s(t, i, Key_), "", v, sizeof v, bar ? bar + 1 : f);
			return *v ? strdup(v) : NULL;
		}
	}
	if ((t = mdb_table(s->db, "CompLocator"))) {
		C(t, Signature_); C(t, ComponentId);
		for (int i = 0; i < t->nrows; i++) {
			if (strcmp(mdb_s(t, i, Signature__), sig)) continue;
			char *k = strf(MSI_DATA "\\Components\\%s", mdb_s(t, i, ComponentId_)), n[64];
			char *r = NULL;
			HANDLE h;
			if (!w_RegOpenKeyExA(HK(2), k, 0, 0x20019 | 0x100, &h)) {
				DWORD len = sizeof n;
				if (!w_RegEnumValueA(h, 0, n, &len, NULL, NULL, NULL, NULL)) r = msi_reg_str(2, k, n, 0x100);
				w_RegCloseKey(h);
			}
			free(k);
			return r;
		}
	}
	if ((t = mdb_table(s->db, "DrLocator"))) {
		C(t, Signature_); C(t, Parent); C(t, Path); C(t, Depth);
		for (int i = 0; i < t->nrows; i++) {
			if (strcmp(mdb_s(t, i, Signature__), sig)) continue;
			const char *parent = mdb_s(t, i, Parent_);
			char *path = F(s, mdb_s(t, i, Path_)), *base = NULL, *r = NULL;
			if (*parent) {
				base = search(s, parent, depth + 1);
				if (!base) { free(path); continue; }
				char *j = *path ? join(base, path) : strdup(base);
				free(path); path = j;
			}
			char *d = dir_slash(path), lin[4096];
			struct stat fs;
			intptr_t dp = mdb_i(t, i, Depth_);
			if (*name) r = search_dir(s, d, name, st, sr, dp == MSI_NULL || dp > 8 ? 0 : dp);
			else if (lin_of(d, lin, sizeof lin) && !stat(lin, &fs) && S_ISDIR(fs.st_mode)) r = strdup(d);
			free(d); free(path); free(base);
			if (r) return r;
		}
	}
	return NULL;
}
static int AppSearch(Msi *s) {
	MsiTable *t = mdb_table(s->db, "AppSearch");
	if (!t) return 0;
	C(t, Property); C(t, Signature_);
	for (int i = 0; i < t->nrows; i++) {
		char *v = search(s, mdb_s(t, i, Signature__), 0);
		if (v) msi_set_prop(s, mdb_s(t, i, Property_), v);
		free(v);
	}
	return 0;
}
static int LaunchConditions(Msi *s) {
	MsiTable *t = mdb_table(s->db, "LaunchCondition");
	if (!t || *msi_prop(s, "Installed")) return 0;
	C(t, Condition); C(t, Description);
	for (int i = 0; i < t->nrows; i++) if (!cond_ok(s, mdb_s(t, i, Condition_))) {
		char *m = F(s, mdb_s(t, i, Description_));
		msi_message(s, 0x01000000, m);
		free(m);
		return 1603;
	}
	return 0;
}
// Produits installes qui partagent un code de mise a niveau.
static int FindRelatedProducts(Msi *s) {
	MsiTable *t = mdb_table(s->db, "Upgrade");
	if (!t || *msi_prop(s, "Installed")) return 0;
	C(t, UpgradeCode); C(t, VersionMin); C(t, VersionMax); C(t, Attributes); C(t, ActionProperty);
	char code[64];
	for (int k = 0; msi_reg_subkey(2, MSI_DATA "\\Products", k, 0x100, code, sizeof code); k++) {
		if (!strcasecmp(code, msi_prop(s, "ProductCode"))) continue;
		char *key = strf(MSI_DATA "\\Products\\%s", code);
		char *up = msi_reg_str(2, key, "UpgradeCode", 0x100), *ver = msi_reg_str(2, key, "ProductVersion", 0x100);
		for (int i = 0; up && ver && i < t->nrows; i++) {
			if (strcasecmp(up, mdb_s(t, i, UpgradeCode_))) continue;
			int a = mdb_i(t, i, Attributes_);
			const char *mn = mdb_s(t, i, VersionMin_), *mx = mdb_s(t, i, VersionMax_);
			if (*mn) { int c = version_cmp(ver, mn); if (c < 0 || (!c && !(a & 0x100))) continue; }
			if (*mx) { int c = version_cmp(ver, mx); if (c > 0 || (!c && !(a & 0x200))) continue; }
			const char *ap = mdb_s(t, i, ActionProperty_), *old = msi_prop(s, ap);
			char *v = strf("%s%s%s", old, *old ? ";" : "", code);
			msi_set_prop(s, ap, v);
			free(v);
		}
		free(up); free(ver); free(key);
	}
	return 0;
}
static int run_package(const char *lin, const char *props, int ui, int mode, Msi *parent);
static int RemoveExistingProducts(Msi *s) {
	MsiTable *t = mdb_table(s->db, "Upgrade");
	if (!t || *msi_prop(s, "Installed")) return 0;
	C(t, Attributes); C(t, ActionProperty);
	for (int i = 0; i < t->nrows; i++) {
		if (mdb_i(t, i, Attributes_) & 2) continue; // detection seule
		char *list = strdup(msi_prop(s, mdb_s(t, i, ActionProperty_))), *save = NULL;
		int err = 0;
		for (char *c = strtok_r(list, ";", &save); c && !err; c = strtok_r(NULL, ";", &save)) {
			char lin[4096];
			if (!msi_cached_package(c, lin, sizeof lin)) continue;
			logf_(s, "ancienne version retiree : %s", c);
			err = run_package(lin, "REMOVE=ALL UPGRADINGPRODUCTCODE=1", 2, 'x', s);
			if (mdb_i(t, i, Attributes_) & 4) err = 0;
		}
		free(list);
		if (err) return err;
	}
	return 0;
}

// --- choix des fonctionnalites et des composants ------------------------------------------------------------------------
static bool in_list(const char *list, const char *name) {
	size_t n = strlen(name);
	for (const char *p = list; *p;) {
		size_t l = strcspn(p, ",;");
		if ((l == n && !strncmp(p, name, n)) || (l == 3 && !strncmp(p, "ALL", 3))) return true;
		p += l + (p[l] != 0);
	}
	return false;
}
static char *saved(Msi *s, const char *name) {
	char *k = strf(MSI_DATA "\\Products\\%s", msi_prop(s, "ProductCode")), *v = msi_reg_str(2, k, name, 0x100);
	free(k);
	return v ? v : strdup("");
}
static void load_tables(Msi *s) {
	MsiTable *t = mdb_table(s->db, "Feature");
	if (t && !s->feat) {
		C(t, Feature); C(t, Feature_Parent); C(t, Level);
		s->feat = calloc(t->nrows + 1, sizeof *s->feat);
		s->nfeat = t->nrows;
		for (int i = 0; i < t->nrows; i++) s->feat[i] = (Feat){mdb_s(t, i, Feature_), mdb_s(t, i, Feature_Parent_), mdb_i(t, i, Level_), false, false};
	}
	if ((t = mdb_table(s->db, "Component")) && !s->comp) {
		C(t, Component); C(t, ComponentId); C(t, Directory_); C(t, Condition); C(t, KeyPath); C(t, Attributes);
		s->comp = calloc(t->nrows + 1, sizeof *s->comp);
		s->ncomp = t->nrows;
		for (int i = 0; i < t->nrows; i++) s->comp[i] = (Comp){mdb_s(t, i, Component_), mdb_s(t, i, ComponentId_), mdb_s(t, i, Directory__), mdb_s(t, i, Condition_), mdb_s(t, i, KeyPath_), mdb_i(t, i, Attributes_), false, false, false};
	}
}
static int CostInitialize(Msi *s) { return 0; }
static int FileCost(Msi *s) { return 0; }
static int CostFinalize(Msi *s) {
	load_tables(s);
	// dossiers choisis a l'installation : on les reprend
	if (*msi_prop(s, "Installed")) {
		MsiTable *d = mdb_table(s->db, "Directory");
		char *k = strf(MSI_DATA "\\Products\\%s\\Directories", msi_prop(s, "ProductCode"));
		C(d, Directory);
		for (int i = 0; d && i < d->nrows; i++) {
			char *v = msi_reg_str(2, k, mdb_s(d, i, Directory_), 0x100);
			if (v) msi_set_prop(s, mdb_s(d, i, Directory_), v);
			free(v);
		}
		free(k);
	}
	resolve_all(s);
	s->costed = true;
	if (s->admin) {
		for (int i = 0; i < s->ncomp; i++) s->comp[i].on = true;
		for (int i = 0; i < s->nfeat; i++) s->feat[i].on = true;
		return 0;
	}
	// niveaux conditionnels
	MsiTable *t = mdb_table(s->db, "Condition");
	if (t) {
		C(t, Feature_); C(t, Level); C(t, Condition);
		for (int i = 0; i < t->nrows; i++) {
			Feat *f = feat_of(s, mdb_s(t, i, Feature__));
			if (f && msi_condition(s, mdb_s(t, i, Condition_)) == 1) f->level = mdb_i(t, i, Level_);
		}
	}
	const char *il = msi_prop(s, "INSTALLLEVEL"), *add_ = msi_prop(s, "ADDLOCAL"), *rm = msi_prop(s, "REMOVE"), *def = msi_prop(s, "ADDDEFAULT");
	int level = *il ? atoi(il) : 1;
	bool installed = *msi_prop(s, "Installed");
	char *have = saved(s, "Features"), *comps = saved(s, "Components");
	for (int i = 0; i < s->nfeat; i++) {
		Feat *f = &s->feat[i];
		f->was = installed && *have && in_list(have, f->name) && f->level != 0;
		if (installed) f->on = f->was;
		else if (*add_ || *def) f->on = f->level > 0 && (in_list(add_, f->name) || in_list(def, f->name));
		else f->on = f->level > 0 && f->level <= level;
		if (installed && (in_list(add_, f->name) || in_list(def, f->name)) && f->level > 0) f->on = true;
		if (*rm && in_list(rm, f->name)) f->on = false;
	}
	for (int pass = 0; pass < 16; pass++) // une fonctionnalite suit son parent
		for (int i = 0; i < s->nfeat; i++) {
			Feat *f = &s->feat[i], *up = *f->parent ? feat_of(s, f->parent) : NULL;
			if (up && up != f && !up->on) f->on = false;
		}
	MsiTable *fc = mdb_table(s->db, "FeatureComponents");
	C(fc, Feature_); C(fc, Component_);
	bool *want = calloc(s->ncomp + 1, 1), *reinstall = calloc(s->ncomp + 1, 1);
	for (int i = 0; fc && i < fc->nrows; i++) {
		Feat *f = feat_of(s, mdb_s(fc, i, Feature__));
		Comp *c = comp_of(s, mdb_s(fc, i, Component__));
		if (f && c && f->on) want[c - s->comp] = true;
	}
	for (int i = 0; i < s->ncomp; i++) {
		Comp *c = &s->comp[i];
		c->was = installed && *comps && in_list(comps, c->name);
		// la condition ne s'evalue que quand on installe ; une desinstallation retire ce qui est la
		c->on = want[i] && cond_ok(s, c->cond);
		c->off = c->was && !want[i];
	}
	free(want); free(reinstall); free(have); free(comps);
	return 0;
}
static int InstallValidate(Msi *s) { return 0; }

// --- registre des composants et du produit ----------------------------------------------------------------------------
static bool others_use(Msi *s, const Comp *c) { // un autre produit tient-il ce composant ?
	if (!*c->id) return false;
	char *k = strf(MSI_DATA "\\Components\\%s", c->id), n[64];
	HANDLE h;
	bool used = false;
	if (!w_RegOpenKeyExA(HK(2), k, 0, 0x20019 | 0x100, &h)) {
		for (DWORD i = 0, len; !used && (len = sizeof n, !w_RegEnumValueA(h, i, n, &len, NULL, NULL, NULL, NULL)); i++)
			used = strcasecmp(n, msi_prop(s, "ProductCode")) != 0;
		w_RegCloseKey(h);
	}
	free(k);
	return used;
}
static bool removable(Msi *s, const Comp *c) { return c->off && !(c->attrs & 0x10) && !others_use(s, c); }
static int ProcessComponents(Msi *s) {
	for (int i = 0; i < s->ncomp; i++) {
		Comp *c = &s->comp[i];
		if (!*c->id || (!c->on && !c->off)) continue;
		char *k = strf(MSI_DATA "\\Components\\%s", c->id);
		if (c->on) {
			char *p = key_path(s, c);
			reg_sz(s, 2, k, msi_prop(s, "ProductCode"), p, 0x100);
			free(p);
		} else if (!(c->attrs & 0x10)) { reg_del_value(s, 2, k, msi_prop(s, "ProductCode"), 0x100); reg_del_key(s, 2, k, 0x100, false); }
		free(k);
	}
	return 0;
}

// --- fichiers -------------------------------------------------------------------------------------------------------------
typedef struct { int row, seq; char *lin; bool done; } Want;
typedef struct { CabJob job; Msi *s; MsiTable *t; Want *w; int n, fd; Want *cur; MsiStream *stream; char src[4096]; const char *cabinet; int total, count; bool cancel; } Extract;
static int64_t stream_read(void *h, uint64_t off, void *b, uint32_t n) { return mst_read(h, off, b, n); }
static void stream_close(void *h) { mst_close(h); }
static bool source_path(Msi *s, const char *name, char *lin, size_t n) {
	char *w = join(msi_prop(s, "SourceDir"), name);
	bool ok = lin_of(w, lin, n);
	free(w);
	return ok && !access(lin, R_OK);
}
static bool media_open(CabJob *j, const char *name, const char *disk, const CabInfo *from, CabIn *in) {
	Extract *x = (Extract *)j;
	if (!from && *name == '#') {
		MsiStream *m = mdb_stream(x->s->db, name + 1);
		if (!m) return false;
		*in = (CabIn){m, stream_read, stream_close};
		return true;
	}
	char lin[4096], t[600];
	if (!chemin_sur(name, t, sizeof t) || strchr(t, '\\')) return false;
	if (from) { // suite d'un cabinet coupe en plusieurs : peut-etre un flux lui aussi
		MsiStream *m = mdb_stream(x->s->db, t);
		if (m) { *in = (CabIn){m, stream_read, stream_close}; return true; }
	}
	return source_path(x->s, t, lin, sizeof lin) && cab_open_file(lin, in);
}
static bool progress(Msi *s, const char *what, int done, int total) {
	if (s->ui < 3) return true;
	return msiui_step(what, done, total);
}
static Want *wanted(Extract *x, const char *key) {
	int k = mdb_col(x->t, "File");
	for (int i = 0; i < x->n; i++) if (!x->w[i].done && !strcmp(mdb_s(x->t, x->w[i].row, k), key)) return &x->w[i];
	return NULL;
}
// Un fichier deja la avec une version plus recente est garde.
static bool keep_newer(Msi *s, MsiTable *t, int row, const char *lin) {
	const char *v = mdb_s(t, row, mdb_col(t, "Version"));
	uint32_t o[4];
	if (!*v || !strchr(v, '.') || access(lin, F_OK) || *msi_prop(s, "REINSTALLMODE")) return false;
	char w[4096], old[80];
	lin2win(lin, w, sizeof w);
	if (!exe_version(w, o)) return false;
	snprintf(old, sizeof old, "%u.%u.%u.%u", o[0], o[1], o[2], o[3]);
	return version_cmp(old, v) > 0;
}
static int create_target(Msi *s, const char *lin) {
	tx_file(s, lin, false);
	cab_mkparents((char *)lin);
	return open(lin, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC | O_NOFOLLOW, 0644);
}
static int media_file(CabJob *j, const CabFile *f) {
	Extract *x = (Extract *)j;
	Want *w = wanted(x, f->name);
	if (!w) return 0;
	x->fd = create_target(x->s, w->lin);
	if (x->fd < 0) { warn(x->s, "écriture impossible : %s (%s)", w->lin, strerror(errno)); return -1; }
	x->cur = w;
	return 1;
}
static bool media_write(CabJob *j, const void *d, uint32_t n) {
	Extract *x = (Extract *)j;
	return write(x->fd, d, n) == (ssize_t)n;
}
static bool media_done(CabJob *j, const CabFile *f, bool ok) {
	Extract *x = (Extract *)j;
	close(x->fd);
	x->fd = -1;
	if (!ok) return true;
	x->cur->done = true;
	const char *base = strrchr(x->cur->lin, '/');
	if (!progress(x->s, base ? base + 1 : x->cur->lin, ++x->count, x->total)) { x->cancel = true; return false; }
	return true;
}
static int want_cmp(const void *a, const void *b) { int x = ((const Want *)a)->seq, y = ((const Want *)b)->seq; return (x > y) - (x < y); }
static int InstallFiles(Msi *s) {
	MsiTable *t = mdb_table(s->db, "File"), *m = mdb_table(s->db, "Media");
	if (!t) return 0;
	C(t, File); C(t, Component_); C(t, Sequence); C(t, Attributes); C(t, FileName);
	Want *w = calloc(t->nrows + 1, sizeof *w);
	int n = 0, err = 0;
	for (int i = 0; i < t->nrows; i++) {
		Comp *c = comp_of(s, mdb_s(t, i, Component__));
		if (!c || !c->on) continue;
		char *win = row_target(s, t, i), lin[4096];
		if (!win || !lin_of(win, lin, sizeof lin)) { warn(s, "chemin refusé pour le fichier %s", mdb_s(t, i, File_)); free(win); err = 1603; break; }
		free(win);
		if (keep_newer(s, t, i, lin)) continue;
		w[n++] = (Want){i, mdb_i(t, i, Sequence_), strdup(lin), false};
	}
	qsort(w, n, sizeof *w, want_cmp);
	Extract *x = calloc(1, sizeof *x);
	*x = (Extract){.job = {.ctx = x, .open = media_open, .file = media_file, .write = media_write, .done = media_done, .all = true}, .s = s, .t = t, .w = w, .n = n, .fd = -1, .total = n};
	int32_t wc = 0;
	mdb_summary(s->db, 15, &wc, NULL, NULL);
	// les fichiers ranges a cote, non compresses
	for (int i = 0; i < n && !err; i++) {
		intptr_t a = mdb_i(t, w[i].row, Attributes_);
		if (a == MSI_NULL) a = 0;
		if (a & 0x4000 || (!(a & 0x2000) && wc & 2)) continue;
		Comp *c = comp_of(s, mdb_s(t, w[i].row, Component__));
		char *dir = source_dir(s, c->dir, 0), name[600], lin[4096];
		const char *spec = mdb_s(t, w[i].row, FileName_), *bar = strchr(spec, '|');
		if (wc & 1 && bar) snprintf(name, sizeof name, "%.*s", (int)(bar - spec), spec);
		else snprintf(name, sizeof name, "%s", bar ? bar + 1 : spec);
		char *rel = strf("%s%s", dir, name), safe[1200];
		if (!chemin_sur(rel, safe, sizeof safe) || !source_path(s, safe, lin, sizeof lin)) { warn(s, "fichier source absent : %s", rel); err = 1603; }
		else {
			int in = open(lin, O_RDONLY | O_CLOEXEC), out = in < 0 ? -1 : create_target(s, w[i].lin);
			char b[65536];
			ssize_t got = 0;
			while (out >= 0 && (got = read(in, b, sizeof b)) > 0) if (write(out, b, got) != got) { got = -1; break; }
			if (out < 0 || got < 0) { warn(s, "copie impossible : %s", w[i].lin); err = 1603; }
			if (in >= 0) close(in);
			if (out >= 0) close(out);
			w[i].done = true;
			if (!progress(s, name, ++x->count, n)) err = 1602;
		}
		free(rel); free(dir);
	}
	// puis chaque cabinet qui contient un fichier voulu
	if (m) {
		C(m, Cabinet); C(m, LastSequence);
		for (int k = 0; k < m->nrows && !err; k++) {
			const char *cab = mdb_s(m, k, Cabinet_);
			bool need = false;
			for (int i = 0; i < n && !need; i++) {
				if (w[i].done) continue;
				intptr_t best = INT32_MAX; // le premier support qui va jusque la
				int which = -1;
				for (int q = 0; q < m->nrows; q++) { intptr_t last = mdb_i(m, q, LastSequence_); if (last >= w[i].seq && last < best) best = last, which = q; }
				need = which == k;
			}
			if (!need || !*cab) continue;
			int r = cab_run(&x->job, cab);
			if (x->fd >= 0) close(x->fd), x->fd = -1;
			if (x->cancel) err = 1602;
			else if (r) { warn(s, "cabinet %s illisible (erreur %d)", cab, r); err = r == CABE_NOTFOUND ? 1334 : 1335; }
		}
	}
	for (int i = 0; i < n && !err; i++) if (!w[i].done) { warn(s, "fichier absent des cabinets : %s", mdb_s(t, w[i].row, File_)); err = 1334; }
	for (int i = 0; i < n; i++) free(w[i].lin);
	free(w); free(x);
	return err;
}
static void put_file(Msi *s, const char *from, const char *to) {
	char a[4096], b[4096], buf[65536];
	if (!lin_of(from, a, sizeof a) || !lin_of(to, b, sizeof b)) return;
	int in = open(a, O_RDONLY | O_CLOEXEC);
	if (in < 0) return;
	int out = create_target(s, b);
	for (ssize_t n; out >= 0 && (n = read(in, buf, sizeof buf)) > 0;) if (write(out, buf, n) != n) break;
	close(in);
	if (out >= 0) close(out);
}
// DuplicateFiles et MoveFiles : les copies demandees par le paquet.
static int duplicate(Msi *s, bool remove) {
	MsiTable *t = mdb_table(s->db, "DuplicateFile");
	if (!t) return 0;
	C(t, Component_); C(t, File_); C(t, DestName); C(t, DestFolder);
	for (int i = 0; i < t->nrows; i++) {
		Comp *c = comp_of(s, mdb_s(t, i, Component__));
		if (!c || !(remove ? removable(s, c) : c->on)) continue;
		char *src = file_target(s, mdb_s(t, i, File__)), name[600];
		if (!src) continue;
		const char *spec = mdb_s(t, i, DestName_), *folder = mdb_s(t, i, DestFolder_);
		if (!*spec) { const char *b = strrchr(src, '\\'); spec = b ? b + 1 : src; }
		const char *dir = msi_prop(s, *folder ? folder : c->dir);
		if (*dir && long_name(spec, name, sizeof name)) {
			char *dst = join(dir, name), lin[4096];
			if (remove) { if (lin_of(dst, lin, sizeof lin) && !access(lin, F_OK)) tx_file(s, lin, false); }
			else put_file(s, src, dst);
			free(dst);
		}
		free(src);
	}
	return 0;
}
static int DuplicateFiles(Msi *s) { return duplicate(s, false); }
static int RemoveDuplicateFiles(Msi *s) { return duplicate(s, true); }

static bool wildcard(const char *pat, const char *name) {
	if (*pat == '*') return wildcard(pat + 1, name) || (*name && wildcard(pat, name + 1));
	if (!*name) return !*pat;
	return (*pat == '?' || tolower((unsigned char)*pat) == tolower((unsigned char)*name)) && wildcard(pat + 1, name + 1);
}
static int RemoveFiles(Msi *s) {
	MsiTable *t = mdb_table(s->db, "File");
	if (t) {
		C(t, Component_); C(t, File);
		for (int i = 0; i < t->nrows; i++) {
			Comp *c = comp_of(s, mdb_s(t, i, Component__));
			if (!c || !removable(s, c)) continue;
			char *w = row_target(s, t, i), lin[4096];
			struct stat st;
			if (w && lin_of(w, lin, sizeof lin) && !lstat(lin, &st) && !S_ISDIR(st.st_mode)) {
				tx_file(s, lin, false);
				char *sl = strrchr(lin, '/');
				if (sl) { *sl = 0; remove_empty_dir(s, lin); }
				progress(s, mdb_s(t, i, File_), i + 1, t->nrows);
			}
			free(w);
		}
	}
	if (!(t = mdb_table(s->db, "RemoveFile"))) return 0;
	C(t, Component_); C(t, FileName); C(t, DirProperty); C(t, InstallMode);
	for (int i = 0; i < t->nrows; i++) {
		Comp *c = comp_of(s, mdb_s(t, i, Component__));
		int mode = mdb_i(t, i, InstallMode_);
		if (!c || !((c->on && mode & 1) || (c->off && mode & 2))) continue;
		const char *dir = msi_prop(s, mdb_s(t, i, DirProperty_)), *spec = mdb_s(t, i, FileName_), *bar = strchr(spec, '|');
		char lin[4096];
		if (!*dir || !lin_of(dir, lin, sizeof lin)) continue;
		size_t l = strlen(lin);
		while (l > 1 && lin[l - 1] == '/') lin[--l] = 0;
		if (!*spec) { remove_empty_dir(s, lin); continue; }
		DIR *d = opendir(lin);
		if (!d) continue;
		for (struct dirent *e; (e = readdir(d));) {
			if (e->d_type == DT_DIR || !wildcard(bar ? bar + 1 : spec, e->d_name)) continue;
			char *p = strf("%s/%s", lin, e->d_name);
			tx_file(s, p, false);
			free(p);
		}
		closedir(d);
	}
	return 0;
}
static int folders(Msi *s, bool remove) {
	MsiTable *t = mdb_table(s->db, "CreateFolder");
	if (!t) return 0;
	C(t, Directory_); C(t, Component_);
	for (int i = 0; i < t->nrows; i++) {
		Comp *c = comp_of(s, mdb_s(t, i, Component__));
		if (!c || !(remove ? removable(s, c) : c->on)) continue;
		char lin[4096];
		const char *dir = msi_prop(s, mdb_s(t, i, Directory__));
		if (!*dir || !lin_of(dir, lin, sizeof lin)) continue;
		size_t l = strlen(lin);
		while (l > 1 && lin[l - 1] == '/') lin[--l] = 0;
		if (remove) remove_empty_dir(s, lin);
		else { make_parents(s, lin); if (!mkdir(lin, 0755) && s->tx) push(&s->tx->undo, U_DIR_NEW, lin, NULL); }
	}
	return 0;
}
static int CreateFolders(Msi *s) { return folders(s, false); }
static int RemoveFolders(Msi *s) { return folders(s, true); }

// --- raccourcis -------------------------------------------------------------------------------------------------------------
static char *cache_dir(Msi *s) { return strf("C:\\Windows\\Installer\\%s", msi_prop(s, "ProductCode")); }
static int shortcuts(Msi *s, bool remove) {
	MsiTable *t = mdb_table(s->db, "Shortcut");
	if (!t) return 0;
	C(t, Directory_); C(t, Name); C(t, Component_); C(t, Target); C(t, Arguments); C(t, Description); C(t, Icon_); C(t, WkDir);
	for (int i = 0; i < t->nrows; i++) {
		Comp *c = comp_of(s, mdb_s(t, i, Component__));
		if (!c || !(remove ? removable(s, c) : c->on)) continue;
		char name[600], lin[4096];
		const char *dir = msi_prop(s, mdb_s(t, i, Directory__));
		if (!*dir || !long_name(mdb_s(t, i, Name_), name, sizeof name)) continue;
		char *base = join(dir, name), *lnk = strf("%s.lnk", base);
		free(base);
		if (lin_of(lnk, lin, sizeof lin)) {
			if (remove) {
				if (!access(lin, F_OK)) tx_file(s, lin, false);
				char *sl = strrchr(lin, '/');
				// le dossier du menu Demarrer part avec son dernier raccourci, jamais les dossiers de Windows
				if (sl) { *sl = 0; if (strcmp(mdb_s(t, i, Directory__), "ProgramMenuFolder") && strcmp(mdb_s(t, i, Directory__), "DesktopFolder")) remove_empty_dir(s, lin); }
			} else {
				const char *target = mdb_s(t, i, Target_);
				// raccourci « annonce » : la cible est une fonctionnalite, on vise le fichier cle du composant
				char *to = feat_of(s, target) ? key_path(s, c) : F(s, target);
				char *args = F(s, mdb_s(t, i, Arguments_));
				const char *wk = msi_prop(s, mdb_s(t, i, WkDir_)), *icon = mdb_s(t, i, Icon__);
				char *ip = NULL;
				if (*icon) {
					char safe[300], il[4096];
					char *cd = cache_dir(s), *p = long_name(icon, safe, sizeof safe) ? join(cd, safe) : NULL;
					if (p && lin_of(p, il, sizeof il)) {
						char sn[300];
						snprintf(sn, sizeof sn, "Icon.%s", icon);
						MsiStream *m = mdb_stream(s->db, sn);
						if (m) {
							int fd = create_target(s, il);
							uint8_t b[65536];
							for (uint64_t at = 0; fd >= 0 && at < mst_size(m);) { int64_t n = mst_read(m, at, b, sizeof b); if (n <= 0 || write(fd, b, n) != n) break; at += n; }
							if (fd >= 0) close(fd);
							mst_close(m);
							ip = strdup(p);
						}
					}
					free(p); free(cd);
				}
				tx_file(s, lin, false);
				cab_mkparents(lin);
				FILE *f = fopen(lin, "we");
				if (f) {
					const char *keys[] = {"cible", "arguments", "dossier", "icone", "description"};
					const char *vals[] = {to, args, wk, ip ? ip : "", mdb_s(t, i, Description_)};
					fputs("BERETLNK\n", f);
					for (int k = 0; k < 5; k++) if (*vals[k]) {
						fprintf(f, "%s=", keys[k]);
						for (const char *p = vals[k]; *p; p++) fputc(*p == '\n' || *p == '\r' ? ' ' : *p, f);
						fputc('\n', f);
					}
					fclose(f);
				}
				free(to); free(args); free(ip);
			}
		}
		free(lnk);
	}
	return 0;
}
static int CreateShortcuts(Msi *s) { return shortcuts(s, false); }
static int RemoveShortcuts(Msi *s) { return shortcuts(s, true); }

// --- registre du paquet -------------------------------------------------------------------------------------------------
static int comp_view(Msi *s, const Comp *c) { return c->attrs & 0x100 ? 0x100 : 0x200; }
static int root_of(Msi *s, int r) { return r < 0 || r > 3 ? *msi_prop(s, "ALLUSERS") ? 2 : 1 : r; }
static void write_value(Msi *s, int root, const char *key, const char *name, const char *raw, int view) {
	size_t len = 0;
	if (!strncmp(raw, "#x", 2) || !strncmp(raw, "#X", 2)) {
		char *v = F(s, raw + 2);
		uint8_t *b = malloc(strlen(v) / 2 + 1);
		uint32_t n = 0;
		for (char *p = v; isxdigit((unsigned char)p[0]) && isxdigit((unsigned char)p[1]); p += 2) { unsigned x; sscanf(p, "%2x", &x); b[n++] = x; }
		reg_set(s, root, key, name, 3, b, n, view);
		free(b); free(v);
	} else if (!strncmp(raw, "#%", 2)) { char *v = F(s, raw + 2); reg_set(s, root, key, name, 2, v, strlen(v) + 1, view); free(v); }
	else if (raw[0] == '#' && raw[1] != '#') { char *v = F(s, raw + 1); uint32_t d = strtoul(v, NULL, 10); reg_set(s, root, key, name, 4, &d, 4, view); free(v); }
	else if (strstr(raw, "[~]")) { // plusieurs chaines : les \0 viennent de [~]
		char *v = msi_format(s, raw, NULL, 0, &len);
		bool front = !strncmp(raw, "[~]", 3), back = strlen(raw) >= 3 && !strcmp(raw + strlen(raw) - 3, "[~]");
		Str out = {0};
		add(&out, "", 0);
		if (front != back) { // ajouter apres (front) ou avant (back) ce qui existe
			uint32_t n = 65536, t;
			char *old = calloc(n + 2, 1);
			if (msi_reg_get(root, key, name, view, &t, old, &n) && t == 7) {
				if (front) for (char *p = old; *p; p += strlen(p) + 1) add(&out, p, strlen(p) + 1);
				for (size_t i = 0; i < len; i += strlen(v + i) + 1) if (v[i]) add(&out, v + i, strlen(v + i) + 1);
				if (back) for (char *p = old; *p; p += strlen(p) + 1) add(&out, p, strlen(p) + 1);
				free(old);
				add(&out, "", 1);
				reg_set(s, root, key, name, 7, out.p, out.n, view);
				free(out.p); free(v);
				return;
			}
			free(old);
		}
		for (size_t i = 0; i < len; i += strlen(v + i) + 1) if (v[i]) add(&out, v + i, strlen(v + i) + 1);
		add(&out, "", 1);
		reg_set(s, root, key, name, 7, out.p, out.n, view);
		free(out.p); free(v);
	} else {
		char *v = F(s, raw + (raw[0] == '#'));
		reg_set(s, root, key, name, 1, v, strlen(v) + 1, view);
		free(v);
	}
}
static int WriteRegistryValues(Msi *s) {
	MsiTable *t = mdb_table(s->db, "Registry");
	if (!t) return 0;
	C(t, Root); C(t, Key); C(t, Name); C(t, Value); C(t, Component_);
	for (int i = 0; i < t->nrows; i++) {
		Comp *c = comp_of(s, mdb_s(t, i, Component__));
		if (!c || !c->on) continue;
		int root = root_of(s, mdb_i(t, i, Root_)), view = comp_view(s, c);
		char *key = F(s, mdb_s(t, i, Key_)), *name = F(s, mdb_s(t, i, Name_));
		const char *raw = mdb_s(t, i, Value_);
		if (!*raw && (!strcmp(name, "+") || !strcmp(name, "*"))) reg_key(s, root, key, view);
		else if (!*raw && !strcmp(name, "-")) {}
		else write_value(s, root, key, name, raw, view);
		free(key); free(name);
	}
	return 0;
}
static int RemoveRegistryValues(Msi *s) {
	MsiTable *t = mdb_table(s->db, "Registry");
	if (t) {
		C(t, Root); C(t, Key); C(t, Name); C(t, Value); C(t, Component_);
		for (int i = t->nrows - 1; i >= 0; i--) {
			Comp *c = comp_of(s, mdb_s(t, i, Component__));
			if (!c || !removable(s, c)) continue;
			int root = root_of(s, mdb_i(t, i, Root_)), view = comp_view(s, c);
			char *key = F(s, mdb_s(t, i, Key_)), *name = F(s, mdb_s(t, i, Name_));
			const char *raw = mdb_s(t, i, Value_);
			if (!*raw && (!strcmp(name, "-") || !strcmp(name, "*"))) reg_del_key(s, root, key, view, true);
			else if (!*raw && !strcmp(name, "+")) {}
			else reg_del_value(s, root, key, name, view);
			reg_prune(s, root, key, view);
			free(key); free(name);
		}
	}
	if (!(t = mdb_table(s->db, "RemoveRegistry"))) return 0;
	C(t, Root); C(t, Key); C(t, Name); C(t, Component_);
	for (int i = 0; i < t->nrows; i++) {
		Comp *c = comp_of(s, mdb_s(t, i, Component__));
		if (!c || !c->on) continue;
		int root = root_of(s, mdb_i(t, i, Root_)), view = comp_view(s, c);
		char *key = F(s, mdb_s(t, i, Key_)), *name = F(s, mdb_s(t, i, Name_));
		if (!strcmp(name, "-")) reg_del_key(s, root, key, view, true);
		else reg_del_value(s, root, key, name, view);
		free(key); free(name);
	}
	return 0;
}

// --- .ini -------------------------------------------------------------------------------------------------------------------
// Comme Windows : une section videe disparait, et le fichier avec elle s'il ne reste rien.
static void ini_prune(const char *sec, const char *file, const char *lin) {
	char rest[8];
	if (!w_GetPrivateProfileStringA(sec, NULL, "", rest, sizeof rest, file)) w_WritePrivateProfileStringA(sec, NULL, NULL, file);
	FILE *f = fopen(lin, "re");
	if (!f) return;
	int c;
	while ((c = getc(f)) != EOF && (isspace(c) || c == 0 || c == 0xef || c == 0xbb || c == 0xbf || c == 0xff || c == 0xfe)) {}
	fclose(f);
	if (c == EOF) unlink(lin);
}
static void ini(Msi *s, const char *table, bool removing) {
	MsiTable *t = mdb_table(s->db, table);
	if (!t) return;
	C(t, FileName); C(t, DirProperty); C(t, Section); C(t, Key); C(t, Value); C(t, Component_); C(t, Action);
	bool remove_table = !strcmp(table, "RemoveIniFile");
	for (int i = 0; i < t->nrows; i++) {
		Comp *c = comp_of(s, mdb_s(t, i, Component__));
		if (!c || !(removing && !remove_table ? removable(s, c) : c->on)) continue;
		const char *dp = mdb_s(t, i, DirProperty_), *dir = msi_prop(s, *dp ? dp : "WindowsFolder");
		char name[600], lin[4096];
		if (!long_name(mdb_s(t, i, FileName_), name, sizeof name)) continue;
		if (!*dir) dir = "C:\\Windows\\";
		char *file = join(dir, name), *sec = F(s, mdb_s(t, i, Section_)), *key = F(s, mdb_s(t, i, Key_)), *val = F(s, mdb_s(t, i, Value_));
		int action = mdb_i(t, i, Action_);
		if (lin_of(file, lin, sizeof lin)) {
			tx_file(s, lin, true);
			char old[4096] = "";
			w_GetPrivateProfileStringA(sec, key, "", old, sizeof old, file);
			bool take = (removing && !remove_table && action == 3) || action == 4; // retirer une etiquette d'une liste
			if (take) {
				Str out = {0};
				add(&out, "", 0);
				for (char *p = old, *save = NULL, *q = strtok_r(p, ",", &save); q; q = strtok_r(NULL, ",", &save))
					if (strcasecmp(q, val)) { if (out.n) add(&out, ",", 1); add(&out, q, strlen(q)); }
				w_WritePrivateProfileStringA(sec, key, out.n ? out.p : NULL, file);
				free(out.p);
			} else if ((removing && !remove_table) || action == 2) w_WritePrivateProfileStringA(sec, key, NULL, file);
			else if (action == 1) { if (!*old) w_WritePrivateProfileStringA(sec, key, val, file); }
			else if (action == 3) {
				char *v = *old ? strf("%s,%s", old, val) : strdup(val);
				w_WritePrivateProfileStringA(sec, key, v, file);
				free(v);
			} else w_WritePrivateProfileStringA(sec, key, val, file);
			if (removing) ini_prune(sec, file, lin);
		}
		free(file); free(sec); free(key); free(val);
	}
}
static int WriteIniValues(Msi *s) { ini(s, "IniFile", false); return 0; }
static int RemoveIniValues(Msi *s) { ini(s, "IniFile", true); ini(s, "RemoveIniFile", false); return 0; }

// --- variables d'environnement ----------------------------------------------------------------------------------------
static void environment(Msi *s, bool removing) {
	MsiTable *t = mdb_table(s->db, "Environment");
	if (!t) return;
	C(t, Name); C(t, Value); C(t, Component_);
	for (int i = 0; i < t->nrows; i++) {
		Comp *c = comp_of(s, mdb_s(t, i, Component__));
		if (!c || !(removing ? removable(s, c) : c->on)) continue;
		const char *name = mdb_s(t, i, Name_);
		bool set = false, absent = false, del_off = false, del_on = false, machine = false;
		for (; *name && strchr("=+-!*", *name); name++) {
			if (*name == '=') set = true; else if (*name == '+') absent = true; else if (*name == '-') del_off = true; else if (*name == '!') del_on = true; else machine = true;
		}
		const char *raw = mdb_s(t, i, Value_);
		bool append = !strncmp(raw, "[~]", 3), prepend = !append && strlen(raw) > 3 && !strcmp(raw + strlen(raw) - 3, "[~]");
		char *body = strdup(raw + (append ? 3 : 0));
		if (prepend) body[strlen(body) - 3] = 0;
		char *v = F(s, body), *part = v;
		free(body);
		if (append && *part) { if (strchr(";,", *part)) part++; }
		else if (prepend && *part && strchr(";,", part[strlen(part) - 1])) part[strlen(part) - 1] = 0;
		int root = machine ? 2 : 1;
		const char *key = machine ? "SYSTEM\\CurrentControlSet\\Control\\Session Manager\\Environment" : "Environment";
		uint32_t n = 32768, type = 1;
		char *old = calloc(n + 1, 1);
		bool had = msi_reg_get(root, key, name, 0, &type, old, &n);
		if (!had) *old = 0, type = strchr(v, '%') ? 2 : 1;
		char *now = NULL;
		if (removing ? del_off : del_on) {
			if (append || prepend) { // retirer seulement la part ajoutee
				Str out = {0};
				add(&out, "", 0);
				char *save = NULL;
				for (char *q = strtok_r(old, ";", &save); q; q = strtok_r(NULL, ";", &save))
					if (strcasecmp(q, part)) { if (out.n) add(&out, ";", 1); add(&out, q, strlen(q)); }
				if (out.n) now = strdup(out.p); else reg_del_value(s, root, key, name, 0);
				free(out.p);
			} else reg_del_value(s, root, key, name, 0);
		} else if (!removing && (set || absent) && !(absent && had && !append && !prepend)) {
			if (append) now = *old ? strf("%s;%s", old, part) : strdup(part);
			else if (prepend) now = *old ? strf("%s;%s", part, old) : strdup(part);
			else now = strdup(v);
			if (had && (append || prepend) && strcasestr(old, part)) { free(now); now = NULL; } // deja la
		}
		if (now) reg_set(s, root, key, name, type, now, strlen(now) + 1, 0);
		free(now); free(old); free(v);
	}
}
static int WriteEnvironmentStrings(Msi *s) { environment(s, false); return 0; }
static int RemoveEnvironmentStrings(Msi *s) { environment(s, true); return 0; }

// --- polices, classes, DLL a enregistrer, services -------------------------------------------------------------------------
static int fonts(Msi *s, bool remove) {
	MsiTable *t = mdb_table(s->db, "Font");
	if (!t) return 0;
	C(t, File_); C(t, FontTitle);
	for (int i = 0; i < t->nrows; i++) {
		MsiTable *ft;
		int r = file_row(s, &ft, mdb_s(t, i, File__));
		Comp *c = r >= 0 ? comp_of(s, mdb_s(ft, r, mdb_col(ft, "Component_"))) : NULL;
		if (!c || !(remove ? removable(s, c) : c->on)) continue;
		char *p = row_target(s, ft, r);
		if (!p) continue;
		const char *base = strrchr(p, '\\'), *title = mdb_s(t, i, FontTitle_);
		base = base ? base + 1 : p;
		const char *key = "Software\\Microsoft\\Windows NT\\CurrentVersion\\Fonts";
		if (!*title) title = base;
		if (remove) reg_del_value(s, 2, key, title, 0x100);
		else reg_sz(s, 2, key, title, strcasestr(p, "\\Fonts\\") ? base : p, 0x100);
		free(p);
	}
	return 0;
}
static int RegisterFonts(Msi *s) { return fonts(s, false); }
static int UnregisterFonts(Msi *s) { return fonts(s, true); }
static int self_register(Msi *s, bool remove) {
	MsiTable *t = mdb_table(s->db, "SelfReg");
	if (!t) return 0;
	C(t, File_);
	for (int i = 0; i < t->nrows; i++) {
		MsiTable *ft;
		int r = file_row(s, &ft, mdb_s(t, i, File__));
		Comp *c = r >= 0 ? comp_of(s, mdb_s(ft, r, mdb_col(ft, "Component_"))) : NULL;
		if (!c || !(remove ? removable(s, c) : c->on)) continue;
		char *p = row_target(s, ft, r);
		HANDLE m = p ? w_LoadLibraryA(p) : NULL;
		long (WINAPI *fn)(void) = m ? w_GetProcAddress(m, remove ? "DllUnregisterServer" : "DllRegisterServer") : NULL;
		if (!fn || fn() < 0) warn(s, "enregistrement de %s impossible", p ? p : mdb_s(t, i, File__));
		free(p);
	}
	return 0;
}
static int SelfRegModules(Msi *s) { return self_register(s, false); }
static int SelfUnregModules(Msi *s) { return self_register(s, true); }

static int class_info(Msi *s, bool remove) {
	MsiTable *t = mdb_table(s->db, "Class");
	if (t) {
		C(t, CLSID); C(t, Context); C(t, Component_); C(t, ProgId_Default); C(t, Description); C(t, Argument);
		for (int i = 0; i < t->nrows; i++) {
			Comp *c = comp_of(s, mdb_s(t, i, Component__));
			if (!c || !(remove ? removable(s, c) : c->on)) continue;
			char *k = strf("Software\\Classes\\CLSID\\%s", mdb_s(t, i, CLSID_));
			int view = comp_view(s, c);
			if (remove) { reg_del_key(s, 2, k, view, true); free(k); continue; }
			char *path = key_path(s, c), *arg = F(s, mdb_s(t, i, Argument_)), *ctx = strf("%s\\%s", k, mdb_s(t, i, Context_)), *cmd = strf("%s%s%s", path, *arg ? " " : "", arg);
			reg_sz(s, 2, ctx, "", cmd, view);
			if (*mdb_s(t, i, Description_)) reg_sz(s, 2, k, "", mdb_s(t, i, Description_), view);
			if (*mdb_s(t, i, ProgId_Default_)) { char *p = strf("%s\\ProgID", k); reg_sz(s, 2, p, "", mdb_s(t, i, ProgId_Default_), view); free(p); }
			free(path); free(arg); free(ctx); free(cmd); free(k);
		}
	}
	return 0;
}
static bool class_on(Msi *s, const char *clsid, bool remove) { // le composant d'une classe est-il concerne ?
	MsiTable *t = mdb_table(s->db, "Class");
	C(t, CLSID); C(t, Component_);
	for (int i = 0; t && i < t->nrows; i++) if (!strcasecmp(mdb_s(t, i, CLSID_), clsid)) {
		Comp *c = comp_of(s, mdb_s(t, i, Component__));
		return c && (remove ? removable(s, c) : c->on);
	}
	return false;
}
static int extension_info(Msi *s, bool remove) {
	MsiTable *t = mdb_table(s->db, "Extension");
	if (!t) return 0;
	C(t, Extension); C(t, Component_); C(t, ProgId_);
	MsiTable *v = mdb_table(s->db, "Verb");
	for (int i = 0; i < t->nrows; i++) {
		Comp *c = comp_of(s, mdb_s(t, i, Component__));
		if (!c || !(remove ? removable(s, c) : c->on)) continue;
		const char *pid = mdb_s(t, i, ProgId__);
		char *ext = strf("Software\\Classes\\.%s", mdb_s(t, i, Extension_)), *path = key_path(s, c);
		int view = comp_view(s, c);
		if (remove) reg_del_key(s, 2, ext, view, true);
		else if (*pid) reg_sz(s, 2, ext, "", pid, view);
		for (int k = 0; v && k < v->nrows; k++) {
			if (strcasecmp(mdb_s(v, k, mdb_col(v, "Extension_")), mdb_s(t, i, Extension_))) continue;
			const char *verb = mdb_s(v, k, mdb_col(v, "Verb"));
			char *key = strf("Software\\Classes\\%s%s\\shell\\%s", *pid ? "" : ".", *pid ? pid : mdb_s(t, i, Extension_), verb), *cmd = strf("%s\\command", key);
			if (remove) reg_del_key(s, 2, key, view, true);
			else {
				char *arg = F(s, mdb_s(v, k, mdb_col(v, "Argument"))), *line = strf("\"%s\"%s%s", path, *arg ? " " : "", arg);
				reg_sz(s, 2, cmd, "", line, view);
				const char *label = mdb_s(v, k, mdb_col(v, "Command"));
				if (*label) reg_sz(s, 2, key, "", label, view);
				free(arg); free(line);
			}
			free(key); free(cmd);
		}
		free(ext); free(path);
	}
	return 0;
}
static int progid_info(Msi *s, bool remove) {
	MsiTable *t = mdb_table(s->db, "ProgId");
	if (!t) return 0;
	C(t, ProgId); C(t, Class_); C(t, Description);
	for (int i = 0; i < t->nrows; i++) {
		const char *pid = mdb_s(t, i, ProgId_), *cls = mdb_s(t, i, Class__);
		// sans classe, le ProgId vient avec son extension
		bool on = *cls && class_on(s, cls, remove);
		if (!*cls) {
			MsiTable *e = mdb_table(s->db, "Extension");
			for (int k = 0; e && k < e->nrows && !on; k++) if (!strcmp(mdb_s(e, k, mdb_col(e, "ProgId_")), pid)) {
				Comp *c = comp_of(s, mdb_s(e, k, mdb_col(e, "Component_")));
				on = c && (remove ? removable(s, c) : c->on);
			}
		}
		if (!on) continue;
		char *k = strf("Software\\Classes\\%s", pid);
		if (remove) reg_del_key(s, 2, k, 0x100, true);
		else {
			reg_sz(s, 2, k, "", mdb_s(t, i, Description_), 0x100);
			if (*cls) { char *p = strf("%s\\CLSID", k); reg_sz(s, 2, p, "", cls, 0x100); free(p); }
		}
		free(k);
	}
	return 0;
}
static int RegisterClassInfo(Msi *s) { return class_info(s, false); }
static int UnregisterClassInfo(Msi *s) { return class_info(s, true); }
static int RegisterExtensionInfo(Msi *s) { return extension_info(s, false); }
static int UnregisterExtensionInfo(Msi *s) { return extension_info(s, true); }
static int RegisterProgIdInfo(Msi *s) { return progid_info(s, false); }
static int UnregisterProgIdInfo(Msi *s) { return progid_info(s, true); }

static int InstallServices(Msi *s) {
	MsiTable *t = mdb_table(s->db, "ServiceInstall");
	if (!t) return 0;
	C(t, Name); C(t, DisplayName); C(t, ServiceType); C(t, StartType); C(t, ErrorControl); C(t, Dependencies); C(t, Arguments); C(t, Component_); C(t, Description);
	for (int i = 0; i < t->nrows; i++) {
		Comp *c = comp_of(s, mdb_s(t, i, Component__));
		if (!c || !c->on) continue;
		char *name = F(s, mdb_s(t, i, Name_)), *display = F(s, mdb_s(t, i, DisplayName_)), *exe = key_path(s, c), *args = F(s, mdb_s(t, i, Arguments_));
		char *image = strf("\"%s\"%s%s", exe, *args ? " " : "", args), *desc = F(s, mdb_s(t, i, Description_));
		bool existed = svc_exists(name);
		bool ok = svc_create(name, display, mdb_i(t, i, ServiceType_), mdb_i(t, i, StartType_), image, mdb_s(t, i, Dependencies_), desc);
		if (ok && !existed && s->tx) push(&s->tx->undo, U_SERVICE_NEW, name, NULL);
		int err = !ok && mdb_i(t, i, ErrorControl_) & 0x8000 ? 1603 : 0;
		if (!ok) warn(s, "service %s non créé", name);
		free(name); free(display); free(exe); free(args); free(image); free(desc);
		if (err) return err;
	}
	return 0;
}
static int services(Msi *s, int start, int stop, int del) {
	MsiTable *t = mdb_table(s->db, "ServiceControl");
	if (!t) return 0;
	C(t, Name); C(t, Event); C(t, Arguments); C(t, Wait); C(t, Component_);
	for (int i = 0; i < t->nrows; i++) {
		Comp *c = comp_of(s, mdb_s(t, i, Component__));
		if (!c) continue;
		int ev = mdb_i(t, i, Event_);
		if (c->off) ev >>= 4; // les memes bits, 16 fois plus haut, a la desinstallation
		else if (!c->on) continue;
		char *name = F(s, mdb_s(t, i, Name_));
		bool wait = mdb_i(t, i, Wait_) != 0;
		if (ev & stop && svc_exists(name) && svc_stop(name, wait) && s->tx) push(&s->tx->undo, U_SERVICE_STOPPED, name, NULL);
		if (ev & del && svc_exists(name)) svc_delete(name);
		if (ev & start && svc_exists(name)) {
			char *args = F(s, mdb_s(t, i, Arguments_));
			if (!svc_start(name, args, wait)) warn(s, "le service %s n'a pas démarré", name);
			else if (s->tx) push(&s->tx->undo, U_SERVICE_RUN, name, NULL);
			free(args);
		}
		free(name);
	}
	return 0;
}
static int StopServices(Msi *s) { return services(s, 0, 2, 0); }
static int DeleteServices(Msi *s) { return services(s, 0, 0, 8); }
static int StartServices(Msi *s) { return services(s, 1, 0, 0); }

// --- enregistrement du produit ---------------------------------------------------------------------------------------------
static bool removing_all(Msi *s) {
	for (int i = 0; i < s->nfeat; i++) if (s->feat[i].on) return false;
	return *msi_prop(s, "REMOVE") != 0;
}
static int package_view(Msi *s) { return s->x64 ? 0x100 : 0x200; }
static int RegisterProduct(Msi *s) {
	if (removing_all(s)) return 0; // retire a la fin
	const char *code = msi_prop(s, "ProductCode");
	if (!*code) return 0;
	// le paquet est garde : la desinstallation et la reparation le relisent
	char *cached = strf("C:\\Windows\\Installer\\%s.msi", code), lin[4096], src[4096];
	win2lin(cached, lin, sizeof lin);
	if (!realpath(s->path, src) || strcmp(src, lin)) {
		int in = open(s->path, O_RDONLY | O_CLOEXEC), out = in < 0 ? -1 : create_target(s, lin);
		char b[65536];
		for (ssize_t n; out >= 0 && (n = read(in, b, sizeof b)) > 0;) if (write(out, b, n) != n) break;
		if (in >= 0) close(in);
		if (out >= 0) close(out);
	}
	int hive = *msi_prop(s, "ALLUSERS") ? 2 : 1, view = package_view(s);
	char *u = strf("Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\%s", code), *d = strf(MSI_DATA "\\Products\\%s", code);
	const char *name = msi_prop(s, "ProductName"), *ver = msi_prop(s, "ProductVersion"), *maker = msi_prop(s, "Manufacturer");
	reg_sz(s, hive, u, "DisplayName", name, view);
	reg_sz(s, hive, u, "DisplayVersion", ver, view);
	reg_sz(s, hive, u, "Publisher", maker, view);
	reg_sz(s, hive, u, "InstallLocation", msi_prop(s, "ARPINSTALLLOCATION"), view);
	reg_sz(s, hive, u, "InstallSource", msi_prop(s, "SourceDir"), view);
	char *un = strf("MsiExec.exe /X%s", code), date[16];
	reg_set(s, hive, u, "UninstallString", 2, un, strlen(un) + 1, view);
	time_t now = time(NULL);
	strftime(date, sizeof date, "%Y%m%d", localtime(&now));
	reg_sz(s, hive, u, "InstallDate", date, view);
	uint32_t one = 1;
	reg_set(s, hive, u, "WindowsInstaller", 4, &one, 4, view);
	if (*msi_prop(s, "ARPSYSTEMCOMPONENT")) reg_set(s, hive, u, "SystemComponent", 4, &one, 4, view);
	if (*msi_prop(s, "ARPNOREMOVE")) reg_set(s, hive, u, "NoRemove", 4, &one, 4, view);
	const char *icon = msi_prop(s, "ARPPRODUCTICON");
	if (*icon) {
		char safe[300], il[4096];
		char *cd = cache_dir(s), *p = long_name(icon, safe, sizeof safe) ? join(cd, safe) : NULL;
		if (p && lin_of(p, il, sizeof il)) {
			char sn[300];
			snprintf(sn, sizeof sn, "Icon.%s", icon);
			MsiStream *m = mdb_stream(s->db, sn);
			if (m) {
				int fd = create_target(s, il);
				uint8_t b[65536];
				for (uint64_t at = 0; fd >= 0 && at < mst_size(m);) { int64_t n = mst_read(m, at, b, sizeof b); if (n <= 0 || write(fd, b, n) != n) break; at += n; }
				if (fd >= 0) close(fd);
				mst_close(m);
				reg_sz(s, hive, u, "DisplayIcon", p, view);
			}
		}
		free(p); free(cd);
	}
	reg_sz(s, 2, d, "ProductName", name, 0x100);
	reg_sz(s, 2, d, "ProductVersion", ver, 0x100);
	reg_sz(s, 2, d, "Manufacturer", maker, 0x100);
	reg_sz(s, 2, d, "UpgradeCode", msi_prop(s, "UpgradeCode"), 0x100);
	reg_sz(s, 2, d, "Language", msi_prop(s, "ProductLanguage"), 0x100);
	reg_sz(s, 2, d, "LocalPackage", cached, 0x100);
	reg_sz(s, 2, d, "InstallLocation", msi_prop(s, "ARPINSTALLLOCATION"), 0x100);
	reg_sz(s, 2, d, "InstallSource", msi_prop(s, "SourceDir"), 0x100);
	reg_sz(s, 2, d, "AllUsers", msi_prop(s, "ALLUSERS"), 0x100);
	int32_t dummy;
	const char *pkg = NULL, *base = strrchr(s->path, '/');
	mdb_summary(s->db, 9, &dummy, &pkg, NULL);
	reg_sz(s, 2, d, "PackageCode", pkg ? pkg : "", 0x100);
	reg_sz(s, 2, d, "PackageName", base ? base + 1 : s->path, 0x100);
	Str f = {0}, c = {0};
	add(&f, "", 0); add(&c, "", 0);
	for (int i = 0; i < s->nfeat; i++) if (s->feat[i].on) { if (f.n) add(&f, ",", 1); add(&f, s->feat[i].name, strlen(s->feat[i].name)); }
	for (int i = 0; i < s->ncomp; i++) if (s->comp[i].on || (s->comp[i].was && !s->comp[i].off)) { if (c.n) add(&c, ",", 1); add(&c, s->comp[i].name, strlen(s->comp[i].name)); }
	reg_sz(s, 2, d, "Features", f.p, 0x100);
	reg_sz(s, 2, d, "Components", c.p, 0x100);
	free(f.p); free(c.p);
	MsiTable *dt = mdb_table(s->db, "Directory");
	if (dt) {
		char *dk = strf("%s\\Directories", d);
		int k = mdb_col(dt, "Directory");
		for (int i = 0; i < dt->nrows; i++) reg_sz(s, 2, dk, mdb_s(dt, i, k), msi_prop(s, mdb_s(dt, i, k)), 0x100);
		free(dk);
	}
	free(un); free(u); free(d); free(cached);
	return 0;
}
static void unregister(Msi *s) {
	const char *code = msi_prop(s, "ProductCode");
	char *u = strf("Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\%s", code), *d = strf(MSI_DATA "\\Products\\%s", code);
	int hive = *msi_prop(s, "ALLUSERS") ? 2 : 1;
	reg_del_key(s, hive, u, package_view(s), true);
	reg_del_key(s, 2, d, 0x100, true);
	reg_prune(s, 2, MSI_DATA "\\Products", 0x100);
	char *cd = cache_dir(s), lin[4096], *cached = strf("%s.msi", cd);
	win2lin(cached, lin, sizeof lin);
	if (!access(lin, F_OK)) tx_file(s, lin, false);
	win2lin(cd, lin, sizeof lin);
	DIR *dir = opendir(lin);
	if (dir) {
		for (struct dirent *e; (e = readdir(dir));) if (e->d_type != DT_DIR) { char *p = strf("%s/%s", lin, e->d_name); tx_file(s, p, false); free(p); }
		closedir(dir);
		remove_empty_dir(s, lin);
	}
	free(u); free(d); free(cd); free(cached);
}
static int PublishFeatures(Msi *s) { return 0; } // tout est fait par RegisterProduct et a la fin
static int UnpublishFeatures(Msi *s) { return 0; }
static int PublishProduct(Msi *s) { return 0; }
static int RegisterUser(Msi *s) { return 0; }
static int InstallInitialize(Msi *s) { return 0; }
static int InstallFinalize(Msi *s) {
	Tx *tx = s->tx;
	if (!tx) return 0;
	for (int i = 0; i < tx->nasync; i++) { // programmes asynchrones : leur code compte
		w_WaitForSingleObject(tx->async[i], ~0u);
		DWORD code = 1;
		w_GetExitCodeProcess(tx->async[i], &code);
		w_CloseHandle(tx->async[i]);
		if (code) { tx->nasync = 0; return 1722; }
	}
	tx->nasync = 0;
	if (removing_all(s) && *msi_prop(s, "ProductCode")) unregister(s);
	// actions de validation, dans l'ordre
	int n = 0;
	for (Undo *u = tx->commit; u; u = u->next) n++;
	for (int k = n - 1; k >= 0; k--) {
		Undo *u = tx->commit;
		for (int i = 0; i < k; i++) u = u->next;
		MsiTable *t = mdb_table(s->db, "CustomAction");
		C(t, Action); C(t, Type); C(t, Source); C(t, Target);
		for (int i = 0; t && i < t->nrows; i++) if (!strcmp(mdb_s(t, i, Action_), u->a)) {
			s->deferred = u->a; s->data = u->b; s->runmode = 18;
			run_custom(s, u->a, mdb_i(t, i, Type_), mdb_s(t, i, Source_), mdb_s(t, i, Target_), u->where, u->text);
			s->deferred = s->data = NULL; s->runmode = 0;
		}
	}
	return 0;
}
static int InstallAdminPackage(Msi *s) {
	const char *base = strrchr(s->path, '/');
	base = base ? base + 1 : s->path;
	char *w = join(msi_prop(s, "TARGETDIR"), base), lin[4096], real[4096];
	if (lin_of(w, lin, sizeof lin) && !(realpath(s->path, real) && !strcmp(real, lin))) {
		int in = open(s->path, O_RDONLY | O_CLOEXEC), out = in < 0 ? -1 : create_target(s, lin);
		char b[65536];
		for (ssize_t n; out >= 0 && (n = read(in, b, sizeof b)) > 0;) if (write(out, b, n) != n) break;
		if (in >= 0) close(in);
		if (out >= 0) close(out);
	}
	free(w);
	return 0;
}
static int Ignored(Msi *s) { return 0; }

// --- sequence ---------------------------------------------------------------------------------------------------------------
#define A(n) {#n, n}
static const struct { const char *name; int (*fn)(Msi *); } actions[] = {
	A(AppSearch), A(LaunchConditions), A(FindRelatedProducts), A(CostInitialize), A(FileCost), A(CostFinalize), A(InstallValidate), A(InstallInitialize), A(RemoveExistingProducts),
	A(ProcessComponents), A(UnpublishFeatures), A(StopServices), A(DeleteServices), A(RemoveRegistryValues), A(RemoveShortcuts), A(RemoveFiles), A(RemoveDuplicateFiles),
	A(RemoveIniValues), A(RemoveEnvironmentStrings), A(RemoveFolders), A(SelfUnregModules), A(UnregisterClassInfo), A(UnregisterExtensionInfo), A(UnregisterProgIdInfo), A(UnregisterFonts),
	A(InstallFiles), A(DuplicateFiles), A(CreateFolders), A(CreateShortcuts), A(WriteRegistryValues), A(WriteIniValues), A(WriteEnvironmentStrings), A(RegisterFonts),
	A(SelfRegModules), A(RegisterClassInfo), A(RegisterExtensionInfo), A(RegisterProgIdInfo), A(InstallServices), A(StartServices),
	A(RegisterUser), A(RegisterProduct), A(PublishFeatures), A(PublishProduct), A(InstallFinalize), A(InstallAdminPackage),
	{"ExecuteAction", Ignored}, {"ValidateProductID", Ignored}, {"MigrateFeatureStates", Ignored}, {"SetODBCFolders", Ignored}, {"AllocateRegistrySpace", Ignored}, {"CCPSearch", Ignored}, {"RMCCPSearch", Ignored}, {"IsolateComponents", Ignored}, {"ResolveSource", Ignored},
};
static const char *action_label(const char *a) {
	static const char *const l[][2] = {{"CostFinalize", "Préparation"}, {"RemoveExistingProducts", "Retrait de l'ancienne version"}, {"RemoveFiles", "Suppression des fichiers"}, {"RemoveRegistryValues", "Nettoyage du registre"},
		{"InstallFiles", "Copie des fichiers"}, {"CreateShortcuts", "Création des raccourcis"}, {"WriteRegistryValues", "Écriture du registre"}, {"InstallServices", "Installation des services"}, {"StartServices", "Démarrage des services"}, {"RegisterProduct", "Enregistrement"}};
	for (size_t i = 0; i < sizeof l / sizeof *l; i++) if (!strcmp(a, l[i][0])) return l[i][1];
	return NULL;
}
int msi_do_action(Msi *s, const char *name) {
	MsiTable *ca = mdb_table(s->db, "CustomAction");
	int k = mdb_col(ca, "Action");
	for (int i = 0; ca && i < ca->nrows; i++) if (!strcmp(mdb_s(ca, i, k), name)) return custom_action(s, name, i, ca);
	for (size_t i = 0; i < sizeof actions / sizeof *actions; i++) if (!strcmp(actions[i].name, name)) {
		logf_(s, "action %s", name);
		const char *label = action_label(name);
		if (label && s->ui >= 3 && !msiui_step(label, -1, 0)) return 1602;
		return actions[i].fn(s);
	}
	static const char *const unsupported[] = {"MsiPublishAssemblies", "MsiUnpublishAssemblies", "RegisterTypeLibraries", "UnregisterTypeLibraries", "RegisterComPlus", "RegisterMIMEInfo", "PublishComponents", "MoveFiles", "InstallODBC", "BindImage", "PatchFiles", "InstallSFPCatalogFile"};
	for (size_t i = 0; i < sizeof unsupported / sizeof *unsupported; i++) if (!strcmp(unsupported[i], name)) {
		static const char *const tables[] = {"MsiAssembly", "MsiAssembly", "TypeLib", "TypeLib", "Complus", "MIME", "PublishComponent", "MoveFile", "ODBCDriver", "BindImage", "Patch", "SFPCatalog"};
		MsiTable *t = mdb_table(s->db, tables[i]);
		if (t && t->nrows) warn(s, "étape non prise en charge, sautée : %s (%d lignes)", name, t->nrows);
		return 0;
	}
	MsiTable *d = mdb_table(s->db, "Dialog"); // une boite de dialogue : il n'y en a pas ici
	int dk = mdb_col(d, "Dialog");
	for (int i = 0; d && i < d->nrows; i++) if (!strcmp(mdb_s(d, i, dk), name)) return 0;
	logf_(s, "action inconnue : %s", name);
	return 2726;
}
static int run_sequence(Msi *s, const char *table) {
	MsiTable *t = mdb_table(s->db, table);
	if (!t) return 1603;
	C(t, Action); C(t, Condition); C(t, Sequence);
	intptr_t last = 0;
	bool *done = calloc(t->nrows + 1, 1);
	int err = 0;
	for (int step = 0; step < t->nrows && !err; step++) {
		int best = -1;
		for (int i = 0; i < t->nrows; i++) {
			intptr_t q = mdb_i(t, i, Sequence_);
			if (!done[i] && q > 0 && (best < 0 || q < mdb_i(t, best, Sequence_))) best = i;
		}
		if (best < 0) break;
		done[best] = true;
		last = mdb_i(t, best, Sequence_);
		const char *a = mdb_s(t, best, Action_);
		if (!cond_ok(s, mdb_s(t, best, Condition_))) continue;
		err = msi_do_action(s, a);
		if (err) warn(s, "l'étape %s a échoué (%d)", a, err);
		if (err == 2726) err = 1603;
	}
	(void)last;
	free(done);
	return err;
}

// --- session --------------------------------------------------------------------------------------------------------------
void msi_message(Msi *s, int type, const char *text) {
	fprintf(stderr, "msiexec : %s\n", text);
	if (s->log) { fprintf(s->log, "%s\n", text); fflush(s->log); }
	if (s->ui >= 3) msiui_ask(*msi_prop(s, "ProductName") ? msi_prop(s, "ProductName") : "Installation", text, false);
}
bool msi_cached_package(const char *code, char *lin, size_t n) {
	if (strchr(code, '\\') || strchr(code, '/') || strlen(code) > 60) return false;
	char *k = strf(MSI_DATA "\\Products\\%s", code), *p = msi_reg_str(2, k, "LocalPackage", 0x100);
	free(k);
	bool ok = p && lin_of(p, lin, n) && !access(lin, R_OK);
	free(p);
	return ok;
}
int msi_package_bits(const char *lin) {
	MsiDb *db = mdb_open(lin);
	if (!db) return 0;
	int32_t d;
	const char *tpl = "";
	mdb_summary(db, 7, &d, &tpl, NULL);
	int bits = !strncasecmp(tpl, "x64", 3) || !strncasecmp(tpl, "AMD64", 5) || !strncasecmp(tpl, "Intel64", 7) ? 64 : !strncasecmp(tpl, "arm", 3) ? 1 : 32;
	mdb_close(db);
	return bits;
}
// « NOM=valeur NOM2="deux mots" » : les proprietes donnees sur la ligne de commande.
static void set_line_props(Msi *s, const char *line) {
	const char *p = line ? line : "";
	while (*p) {
		while (isspace((unsigned char)*p)) p++;
		char name[128];
		size_t n = 0;
		while (*p && *p != '=' && !isspace((unsigned char)*p) && n < sizeof name - 1) name[n++] = *p++;
		name[n] = 0;
		if (*p != '=') continue;
		p++;
		Str v = {0};
		add(&v, "", 0);
		if (*p == '"') {
			for (p++; *p; p++) {
				if (*p == '"') { if (p[1] != '"') { p++; break; } p++; }
				add(&v, p, 1);
			}
		} else while (*p && !isspace((unsigned char)*p)) add(&v, p++, 1);
		if (n) msi_set_prop(s, name, v.p);
		free(v.p);
	}
}
static void predefined(Msi *s) {
	bool all = *msi_prop(s, "ALLUSERS");
	const char *user = "C:\\Users\\beret\\";
	static const struct { const char *name, *path; } f[] = {
		{"ProgramFilesFolder", "C:\\Program Files (x86)\\"}, {"CommonFilesFolder", "C:\\Program Files (x86)\\Common Files\\"}, {"SystemFolder", "C:\\Windows\\SysWOW64\\"},
		{"WindowsFolder", "C:\\Windows\\"}, {"WindowsVolume", "C:\\"}, {"System16Folder", "C:\\Windows\\System\\"}, {"FontsFolder", "C:\\Windows\\Fonts\\"}, {"TempFolder", "C:\\Users\\beret\\AppData\\Local\\Temp\\"},
		{"AppDataFolder", "C:\\Users\\beret\\AppData\\Roaming\\"}, {"LocalAppDataFolder", "C:\\Users\\beret\\AppData\\Local\\"}, {"CommonAppDataFolder", "C:\\ProgramData\\"}, {"PersonalFolder", "C:\\Users\\beret\\Documents\\"},
		{"MyPicturesFolder", "C:\\Users\\beret\\Pictures\\"}, {"FavoritesFolder", "C:\\Users\\beret\\Favorites\\"}, {"SendToFolder", "C:\\Users\\beret\\AppData\\Roaming\\Microsoft\\Windows\\SendTo\\"},
		{"NetHoodFolder", "C:\\Users\\beret\\AppData\\Roaming\\Microsoft\\Windows\\Network Shortcuts\\"}, {"PrintHoodFolder", "C:\\Users\\beret\\AppData\\Roaming\\Microsoft\\Windows\\Printer Shortcuts\\"},
		{"RecentFolder", "C:\\Users\\beret\\AppData\\Roaming\\Microsoft\\Windows\\Recent\\"}, {"TemplateFolder", "C:\\ProgramData\\Microsoft\\Windows\\Templates\\"},
	};
	for (size_t i = 0; i < sizeof f / sizeof *f; i++) msi_set_prop(s, f[i].name, f[i].path);
	if (s->x64) {
		msi_set_prop(s, "ProgramFiles64Folder", "C:\\Program Files\\");
		msi_set_prop(s, "CommonFiles64Folder", "C:\\Program Files\\Common Files\\");
		msi_set_prop(s, "System64Folder", "C:\\Windows\\System32\\");
		msi_set_prop(s, "VersionNT64", "603");
		msi_set_prop(s, "MsiAMD64", "6");
		msi_set_prop(s, "Msix64", "6");
	} else {
		// paquet 32 bits sur un Windows 64 bits : il le sait
		msi_set_prop(s, "VersionNT64", "603");
		msi_set_prop(s, "MsiAMD64", "6");
		msi_set_prop(s, "Msix64", "6");
		msi_set_prop(s, "ProgramFiles64Folder", "C:\\Program Files\\");
		msi_set_prop(s, "CommonFiles64Folder", "C:\\Program Files\\Common Files\\");
		msi_set_prop(s, "System64Folder", "C:\\Windows\\System32\\");
	}
	const char *menu = all ? "C:\\ProgramData\\Microsoft\\Windows\\Start Menu\\" : "C:\\Users\\beret\\AppData\\Roaming\\Microsoft\\Windows\\Start Menu\\";
	char *v;
	msi_set_prop(s, "StartMenuFolder", menu);
	v = strf("%sPrograms\\", menu); msi_set_prop(s, "ProgramMenuFolder", v); free(v);
	v = strf("%sPrograms\\Startup\\", menu); msi_set_prop(s, "StartupFolder", v); free(v);
	v = strf("%sPrograms\\Administrative Tools\\", menu); msi_set_prop(s, "AdminToolsFolder", v); free(v);
	msi_set_prop(s, "DesktopFolder", all ? "C:\\Users\\Public\\Desktop\\" : "C:\\Users\\beret\\Desktop\\");
	msi_set_prop(s, "USERPROFILE", user);
	static const char *const v_[][2] = {{"VersionNT", "603"}, {"Version9X", NULL}, {"WindowsBuild", "9600"}, {"ServicePackLevel", "0"}, {"MsiNTProductType", "1"}, {"Privileged", "1"}, {"AdminUser", "1"},
		{"Intel", "6"}, {"PhysicalMemory", "4096"}, {"VirtualMemory", "4096"}, {"SystemLanguageID", "1036"}, {"UserLanguageID", "1036"}, {"ComputerName", "BERETOS"}, {"LogonUser", "beret"},
		{"USERNAME", "beret"}, {"UserSID", "S-1-5-21-1-2-3-1001"}, {"RemoteAdminTS", NULL}, {"OLEAdvtSupport", "1"}, {"ShellAdvtSupport", NULL}, {"ColorBits", "32"}, {"ScreenX", "1920"}, {"ScreenY", "1080"}, {"VersionMsi", "5.00"}, {"NTProductType", "1"}};
	for (size_t i = 0; i < sizeof v_ / sizeof *v_; i++) if (v_[i][1]) msi_set_prop(s, v_[i][0], v_[i][1]);
}
Msi *msi_open_session(const char *lin, const char *cmdline, int ui, int *err) {
	MsiDb *db = mdb_open(lin);
	if (!db) { if (err) *err = access(lin, R_OK) ? 1619 : 1620; return NULL; }
	Msi *s = calloc(1, sizeof *s);
	s->db = db; s->ui = ui;
	snprintf(s->path, sizeof s->path, "%s", lin);
	int32_t d;
	const char *tpl = "";
	mdb_summary(db, 7, &d, &tpl, NULL);
	s->x64 = !strncasecmp(tpl, "x64", 3) || !strncasecmp(tpl, "AMD64", 5) || !strncasecmp(tpl, "Intel64", 7);
	MsiTable *t = mdb_table(db, "Property");
	if (!t) { msi_close_session(s); if (err) *err = 1620; return NULL; }
	C(t, Property); C(t, Value);
	for (int i = 0; i < t->nrows; i++) msi_set_prop(s, mdb_s(t, i, Property_), mdb_s(t, i, Value_));
	set_line_props(s, cmdline);
	if (!strcmp(msi_prop(s, "ALLUSERS"), "2")) msi_set_prop(s, "ALLUSERS", "1");
	predefined(s);
	set_line_props(s, cmdline); // la ligne de commande a le dernier mot
	if (!strcmp(msi_prop(s, "ALLUSERS"), "2")) msi_set_prop(s, "ALLUSERS", "1");
	char level[8];
	snprintf(level, sizeof level, "%d", ui);
	msi_set_prop(s, "UILevel", level);
	char w[4096];
	lin2win(lin, w, sizeof w);
	msi_set_prop(s, "OriginalDatabase", w);
	msi_set_prop(s, "DATABASE", w);
	char *sl = strrchr(w, '\\');
	if (sl) sl[1] = 0;
	msi_set_prop(s, "SourceDir", w);
	msi_set_prop(s, "SOURCEDIR", w);
	return s;
}
void msi_close_session(Msi *s) {
	if (!s) return;
	for (int i = 0; i < s->nprop; i++) free(s->prop[i].name), free(s->prop[i].value);
	free(s->prop); free(s->feat); free(s->comp);
	if (s->log) fclose(s->log);
	mdb_close(s->db);
	free(s);
}
static const char *log_path;
void msi_set_log(const char *win) { log_path = win; }
static int run_package(const char *lin, const char *props, int ui, int mode, Msi *parent) {
	static int depth;
	if (depth > 2) return 1618;
	int err = 0;
	Msi *s = msi_open_session(lin, props, ui, &err);
	if (!s) return err;
	depth++;
	if (log_path) {
		char l[4096];
		win2lin(log_path, l, sizeof l);
		s->log = fopen(l, "ae");
	}
	if (msi_package_bits(lin) == 1) { warn(s, "paquet prévu pour ARM"); err = 1633; goto end; }
	const char *code = msi_prop(s, "ProductCode"), *name = msi_prop(s, "ProductName");
	char *pk = strf(MSI_DATA "\\Products\\%s", code), *have = msi_reg_str(2, pk, "ProductCode", 0x100);
	free(have);
	have = msi_reg_str(2, pk, "LocalPackage", 0x100);
	bool installed = have != NULL && *code;
	if (installed && mode != 'a') {
		msi_set_prop(s, "Installed", "00:00:00");
		msi_set_prop(s, "ProductState", "5");
		char *a = msi_reg_str(2, pk, "AllUsers", 0x100), *src = msi_reg_str(2, pk, "InstallSource", 0x100);
		if (a) msi_set_prop(s, "ALLUSERS", a), predefined(s), set_line_props(s, props);
		if (src && !strncasecmp(lin + strlen(c_root), "/windows/installer/", 19)) msi_set_prop(s, "SourceDir", src); // paquet garde : les sources sont la d'ou il venait
		free(a); free(src);
	} else msi_set_prop(s, "ProductState", "-1");
	free(have); free(pk);
	if (mode == 'x') {
		if (!installed) { err = 1605; goto end; }
		msi_set_prop(s, "REMOVE", "ALL");
	}
	if (mode == 'f') msi_set_prop(s, "REINSTALL", "ALL");
	s->admin = mode == 'a';
	if (s->admin) {
		msi_set_prop(s, "ACTION", "ADMIN");
		if (!*msi_prop(s, "TARGETDIR")) { warn(s, "TARGETDIR= manque pour l'extraction administrative"); err = 1639; goto end; }
	} else msi_set_prop(s, "ACTION", "INSTALL");
	if (parent && parent->tx) s->tx = parent->tx;
	else s->tx = calloc(1, sizeof *s->tx);
	bool own_ui = !parent && ui >= 3 && msiui_open(name, mode == 'x');
	err = run_sequence(s, s->admin ? "AdminExecuteSequence" : "InstallExecuteSequence");
	if (!s->admin && !err && s->tx && s->tx->nasync) err = InstallFinalize(s);
	if (err && ui >= 3) msiui_step("Annulation des changements", -1, 0);
	if (parent && parent->tx) s->tx = NULL; // le parent decide
	else tx_end(s, !err);
	if (own_ui) msiui_close();
	logf_(s, "fin : %d", err);
end:
	depth--;
	msi_close_session(s);
	return err;
}
// what : chemin d'un paquet (Windows ou Linux) ou code produit.
int msi_install(const char *what, const char *props, int ui, int mode) {
	char lin[4096];
	if (*what == '{') {
		if (!msi_cached_package(what, lin, sizeof lin)) return 1605;
	} else {
		if (*what == '/' && !access(what, R_OK)) snprintf(lin, sizeof lin, "%s", what);
		else win2lin(what, lin, sizeof lin);
		char real[4096];
		if (!realpath(lin, real)) return 1619;
		snprintf(lin, sizeof lin, "%s", real);
	}
	return run_package(lin, props, ui, mode, NULL);
}
