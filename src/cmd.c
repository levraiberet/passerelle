// cmd.exe minimal : system(), _popen, CreateProcess("cmd /c ...") et les fichiers .bat / .cmd simples.
#include "noyau.h"
#include <ctype.h>
#include <dirent.h>
#include <fcntl.h>
#include <fnmatch.h>
#include <regex.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

typedef char *Str; // chaines allouees ; rien n'est libere finement, cmd vit peu de temps
typedef struct { Str p; size_t n, cap; } Buf;
static void badd(Buf *b, const char *s, size_t n) {
	if (b->n + n + 1 > b->cap) b->p = realloc(b->p, b->cap = (b->n + n) * 2 + 32);
	memcpy(b->p + b->n, s, n);
	b->p[b->n += n] = 0;
}
static void bc(Buf *b, char c) { badd(b, &c, 1); }
static void bs(Buf *b, const char *s) { badd(b, s, strlen(s)); }
static Str bget(Buf *b) { if (!b->p) badd(b, "", 0); return b->p; }

static int errorlevel;
static bool echo_on = true, delayed, quit;
static int quit_code;
static char *forvar[128];

typedef struct Frame { char **line; int n, pos; char *path, *args[64]; int argc; char *rest; int locals; bool leave; char *label; struct Frame *up; } Frame;
static Frame *frame; // fichier .bat en cours, NULL sur la ligne de commande

static void wr(int fd, const char *s, size_t n) { while (n) { ssize_t r = write(fd, s, n); if (r <= 0) return; s += r; n -= r; } }
static void put(const char *s) { wr(1, s, strlen(s)); }
static void putl(const char *s) { put(s); put("\r\n"); }
static int fail(int code, const char *msg) { wr(2, msg, strlen(msg)); wr(2, "\r\n", 2); return errorlevel = code; }

static void lin(const char *w, char *out) { win2lin(w, out, 4096); }
static void cwd_w(char *out, size_t n) { char c[4096]; if (!getcwd(c, sizeof c)) strcpy(c, "/"); lin2win(c, out, n); }
static Str unquote(const char *s) { // retire tous les guillemets
	Buf b = {0};
	for (; *s; s++) if (*s != '"') bc(&b, *s);
	return bget(&b);
}
static bool isdelim(char c) { return c == ' ' || c == '\t' || c == ',' || c == ';' || c == '='; }
static const char *skip(const char *p) { while (*p == ' ' || *p == '\t') p++; return p; }
// Argument suivant ; les guillemets sont gardes.
static Str word(const char **p, const char *stop) {
	const char *s = *p;
	while (isdelim(*s)) s++;
	if (!*s) { *p = s; return NULL; }
	Buf b = {0};
	for (bool q = false; *s && (q || (!isdelim(*s) && !strchr(stop, *s))); s++) { if (*s == '"') q = !q; bc(&b, *s); }
	*p = s;
	return bget(&b);
}

// --- variables ----------------------------------------------------------------------------
static const char *dynamic(const char *name) {
	static char b[4200];
	const char *v = env_get(name);
	if (v) return v;
	time_t t = time(NULL);
	struct tm m;
	localtime_r(&t, &m);
	if (!strcasecmp(name, "errorlevel")) snprintf(b, sizeof b, "%d", errorlevel);
	else if (!strcasecmp(name, "cd")) cwd_w(b, sizeof b);
	else if (!strcasecmp(name, "date")) strftime(b, sizeof b, "%d/%m/%Y", &m);
	else if (!strcasecmp(name, "time")) { struct timespec s; clock_gettime(CLOCK_REALTIME, &s); snprintf(b, sizeof b, "%2d:%02d:%02d,%02ld", m.tm_hour, m.tm_min, m.tm_sec, s.tv_nsec / 10000000); }
	else if (!strcasecmp(name, "random")) { static bool seeded; if (!seeded) { srand(t ^ getpid() << 8); seeded = true; } snprintf(b, sizeof b, "%d", rand() & 32767); }
	else return NULL;
	return b;
}
// "nom", "nom:~deb,long" ou "nom:ancien=nouveau" ; NULL si la variable n'existe pas.
static Str var_value(const char *spec) {
	Str name = strdup(spec), op = strchr(name, ':');
	if (op) *op++ = 0;
	const char *v = dynamic(name);
	if (!v) return NULL;
	if (!op) return strdup(v);
	long len = strlen(v);
	if (*op == '~') {
		char *e;
		long from = strtol(op + 1, &e, 10), count = *e == ',' ? strtol(e + 1, NULL, 10) : len;
		if (from < 0) from += len;
		from = from < 0 ? 0 : from > len ? len : from;
		if (count < 0) count = len - from + count;
		if (count < 0) count = 0;
		if (count > len - from) count = len - from;
		return strndup(v + from, count);
	}
	char *eq = strchr(op, '=');
	if (!eq) return strdup(v);
	*eq++ = 0;
	bool star = *op == '*';
	op += star;
	size_t n = strlen(op);
	Buf b = {0};
	if (!n) return strdup(v);
	if (star) { const char *f = strcasestr(v, op); if (!f) return strdup(v); bs(&b, eq); bs(&b, f + n); return bget(&b); }
	while (*v) if (!strncasecmp(v, op, n)) { bs(&b, eq); v += n; } else bc(&b, *v++);
	return bget(&b);
}
// Modificateurs de %~ : f, d, p, n, x, s, a, t, z.
static Str modify(const char *val, const char *mods) {
	Str v = strdup(val);
	size_t n = strlen(v);
	if (n && v[0] == '"') { v++; n--; if (n && v[n - 1] == '"') v[n - 1] = 0; }
	if (!*mods || !*v) return v;
	char full[4096], l[4096];
	DWORD WINAPI w_GetFullPathNameA(const char *, DWORD, char *, char **);
	if (!w_GetFullPathNameA(v, sizeof full, full, NULL)) return v;
	Buf b = {0};
	struct stat st;
	lin(full, l);
	bool there = !stat(l, &st);
	if (strchr(mods, 'a') && there) { bs(&b, S_ISDIR(st.st_mode) ? "d----------" : "--a--------"); bc(&b, ' '); }
	if (strchr(mods, 't') && there) { struct tm m; localtime_r(&st.st_mtime, &m); char t[32]; strftime(t, sizeof t, "%d/%m/%Y %H:%M ", &m); bs(&b, t); }
	if (strchr(mods, 'z') && there) { char t[32]; snprintf(t, sizeof t, "%lld ", (long long)st.st_size); bs(&b, t); }
	bool f = strchr(mods, 'f') || strchr(mods, 's'), d = strchr(mods, 'd'), p = strchr(mods, 'p'), nm = strchr(mods, 'n'), x = strchr(mods, 'x');
	if (f) bs(&b, full);
	else if (d || p || nm || x) {
		char *slash = strrchr(full, '\\'), *base = slash ? slash + 1 : full, *dot = strrchr(base, '.');
		if (d) badd(&b, full, 2);
		if (p && base > full + 2) badd(&b, full + 2, base - full - 2);
		if (nm) badd(&b, base, dot ? (size_t)(dot - base) : strlen(base));
		if (x && dot) bs(&b, dot);
	} else if (b.n) b.p[--b.n] = 0;
	else return v;
	return bget(&b);
}
// Premiere passe, faite a la lecture de la ligne : %var%, et dans un .bat %1, %*, %% et %~dp0.
static Str percent(const char *s) {
	Buf b = {0};
	while (*s) {
		if (*s != '%') { bc(&b, *s++); continue; }
		if (frame) {
			if (s[1] == '%') { bc(&b, '%'); s += 2; continue; }
			if (s[1] == '*') { bs(&b, frame->rest); s += 2; continue; }
			const char *p = s + 1;
			char mods[16] = "";
			if (*p == '~') { int k = 0; for (p++; *p && strchr("fdpnxsatz", *p) && k < 15; p++) mods[k++] = *p; mods[k] = 0; }
			if (isdigit((unsigned char)*p)) {
				int i = *p - '0';
				const char *v = i < frame->argc ? frame->args[i] : "";
				if (s[1] == '~') bs(&b, modify(i ? v : frame->path, mods)); // %~dp0 : le fichier lui-meme
				else bs(&b, v);
				s = p + 1;
				continue;
			}
		}
		const char *e = strchr(s + 1, '%');
		if (!e) { if (!frame) bc(&b, '%'); s++; continue; }
		Str spec = strndup(s + 1, e - s - 1), v = var_value(spec);
		if (v) { bs(&b, v); s = e + 1; }
		else if (frame) { if (!strchr(spec, ':')) s = e + 1; else s++; }
		else bc(&b, *s++);
	}
	return bget(&b);
}
// Deuxieme passe, a l'execution : variables de boucle puis !var!.
static Str late(const char *s) {
	Buf b = {0};
	while (*s) {
		if (*s == '%') {
			const char *p = s + 1;
			char mods[16] = "";
			int k = 0;
			if (*p == '~') {
				for (p++; *p && strchr("fdpnxsatz", *p) && k < 15; p++) mods[k++] = *p;
				while (k && !(*p > 0 && forvar[(int)*p])) { p--; k--; } // la derniere lettre peut etre la variable
				mods[k] = 0;
			}
			if (*p > 0 && forvar[(int)*p]) { bs(&b, s[1] == '~' ? modify(forvar[(int)*p], mods) : forvar[(int)*p]); s = p + 1; continue; }
		}
		bc(&b, *s++);
	}
	Str r = bget(&b);
	if (!delayed || !strchr(r, '!')) return r;
	Buf d = {0};
	for (const char *p = r; *p;) {
		const char *e = *p == '!' ? strchr(p + 1, '!') : NULL;
		if (*p != '!') { bc(&d, *p++); continue; }
		if (!e) { p++; continue; }
		Str v = var_value(strndup(p + 1, e - p - 1));
		if (v) bs(&d, v);
		p = e + 1;
	}
	return bget(&d);
}

// --- analyse ------------------------------------------------------------------------------
typedef struct Redir { int fd, kind; char *to; struct Redir *next; } Redir; // kind : '>', 'a' (>>), '<', '&' (vers un autre descripteur)
enum { N_CMD, N_SEQ, N_AND, N_OR, N_PIPE, N_BLOCK, N_IF, N_FOR };
typedef struct Node {
	int type;
	struct Node *a, *b;
	char *text, *x, *y; // commande ; operandes du if ; ensemble et options du for
	bool not, nocase, quiet;
	int op, var;
	Redir *redir;
} Node;
typedef struct { const char *p; int depth; bool more, bad; } Parser;
static Node *node(int type) { Node *n = calloc(1, sizeof *n); n->type = type; return n; }
static Node *parse_seq(Parser *ps);
static Node *parse_line(Parser *ps, Node *first);

static bool keyword(Parser *ps, const char *k) {
	size_t n = strlen(k);
	const char *p = skip(ps->p);
	if (strncasecmp(p, k, n) || (p[n] && !isdelim(p[n]) && !strchr("(\n\"", p[n]))) return false;
	ps->p = p + n;
	return true;
}
static bool redirect(Parser *ps, Node *n, Buf *text) {
	const char *p = ps->p;
	if (*p != '<' && *p != '>') return false;
	Redir *r = calloc(1, sizeof *r);
	r->fd = *p == '<' ? 0 : 1;
	if (text && text->n && isdigit((unsigned char)text->p[text->n - 1]) && (text->n == 1 || isdelim(text->p[text->n - 2]))) { r->fd = text->p[text->n - 1] - '0'; text->p[--text->n] = 0; }
	r->kind = *p++;
	if (r->kind == '>' && *p == '>') { r->kind = 'a'; p++; }
	if (*p == '&') { r->kind = '&'; p = skip(p + 1); r->to = strndup(p, 1); if (*p) p++; }
	else {
		p = skip(p);
		Buf t = {0};
		for (bool q = false; *p && (q || (!isdelim(*p) && !strchr("&|<>()\n", *p))); p++) { if (*p == '^' && !q && p[1]) p++; else if (*p == '"') q = !q; bc(&t, *p); }
		r->to = bget(&t);
	}
	ps->p = p;
	Redir **end = &n->redir;
	while (*end) end = &(*end)->next;
	*end = r;
	return true;
}
static Node *parse_simple(Parser *ps) {
	Node *n = node(N_CMD);
	Buf t = {0};
	bool q = false;
	for (;;) {
		char c = *ps->p;
		if (!c || c == '\n') break;
		if (!q) {
			if (c == '&' || c == '|' || (c == ')' && ps->depth)) break;
			if (c == '^') { ps->p++; if (*ps->p == '\n') ps->p++; if (*ps->p) bc(&t, *ps->p++); else ps->more = true; continue; }
			if (redirect(ps, n, &t)) continue;
		}
		if (c == '"') q = !q;
		bc(&t, c);
		ps->p++;
	}
	n->text = bget(&t);
	return n;
}
static Str operand(Parser *ps) {
	const char *p = skip(ps->p);
	Buf b = {0};
	for (bool q = false; *p && *p != '\n' && (q || (!isdelim(*p) && *p != '(')); p++) { if (*p == '"') q = !q; bc(&b, *p); }
	ps->p = p;
	return bget(&b);
}
static Node *parse_unit(Parser *ps);
static Node *parse_if(Parser *ps) {
	Node *n = node(N_IF);
	if (keyword(ps, "/i")) n->nocase = true;
	if (keyword(ps, "not")) n->not = true;
	if (keyword(ps, "/i")) n->nocase = true;
	if (keyword(ps, "errorlevel")) { n->op = 'l'; n->x = operand(ps); }
	else if (keyword(ps, "exist")) { n->op = 'e'; n->x = operand(ps); }
	else if (keyword(ps, "defined")) { n->op = 'd'; n->x = operand(ps); }
	else {
		n->x = operand(ps);
		ps->p = skip(ps->p);
		static const char *const ops[] = {"==", "equ", "neq", "lss", "leq", "gtr", "geq"};
		for (int i = 0; i < 7 && !n->op; i++) if (!strncasecmp(ps->p, ops[i], strlen(ops[i]))) { n->op = '0' + i; ps->p += strlen(ops[i]); }
		if (!n->op) { ps->bad = true; return n; }
		n->y = operand(ps);
	}
	ps->p = skip(ps->p);
	if (*ps->p != '(') { n->a = parse_line(ps, NULL); return n; }
	Node *blk = parse_unit(ps);
	if (keyword(ps, "else")) { n->a = blk; n->b = parse_line(ps, NULL); }
	else n->a = parse_line(ps, blk);
	return n;
}
static Node *parse_for(Parser *ps) {
	Node *n = node(N_FOR);
	n->y = "";
	if (keyword(ps, "/l")) n->op = 'l';
	else if (keyword(ps, "/d")) n->op = 'd';
	else if (keyword(ps, "/r")) { n->op = 'r'; ps->p = skip(ps->p); if (*ps->p != '%') n->y = operand(ps); }
	else if (keyword(ps, "/f")) {
		n->op = 'f';
		ps->p = skip(ps->p);
		if (*ps->p == '"') { const char *e = strchr(ps->p + 1, '"'); if (e) { n->y = strndup(ps->p + 1, e - ps->p - 1); ps->p = e + 1; } }
		else if (*ps->p != '%') n->y = operand(ps);
	}
	ps->p = skip(ps->p);
	if (ps->p[0] != '%' || !ps->p[1]) { ps->bad = true; return n; }
	n->var = ps->p[1];
	ps->p += 2;
	if (!keyword(ps, "in")) { ps->bad = true; return n; }
	ps->p = skip(ps->p);
	if (*ps->p != '(') { ps->bad = true; return n; }
	Buf set = {0};
	const char *p = ps->p + 1;
	for (char q = 0; *p && (q || *p != ')'); p++) {
		if (*p == '"' || (*p == '\'' && n->op == 'f')) q = q == *p ? 0 : q ? q : *p;
		if (*p == '^' && !q && p[1]) p++;
		bc(&set, *p == '\n' ? ' ' : *p);
	}
	if (!*p) { ps->more = true; ps->p = p; return n; }
	n->x = bget(&set);
	ps->p = p + 1;
	if (!keyword(ps, "do")) { ps->bad = true; return n; }
	n->a = parse_line(ps, NULL);
	return n;
}
static Node *parse_unit(Parser *ps) {
	bool quiet = false;
	Node tmp = {0};
	for (;;) {
		while (isdelim(*ps->p)) ps->p++;
		if (*ps->p == '@') { quiet = true; ps->p++; }
		else if (!redirect(ps, &tmp, NULL)) break;
	}
	Node *n;
	if (*ps->p == '(') {
		ps->p++; ps->depth++;
		n = node(N_BLOCK);
		n->a = parse_seq(ps);
		ps->depth--;
		if (*ps->p == ')') ps->p++; else ps->more = true;
		for (;;) { ps->p = skip(ps->p); if (isdigit((unsigned char)*ps->p) && (ps->p[1] == '>' || ps->p[1] == '<')) { Buf t = {0}; bc(&t, *ps->p++); redirect(ps, n, &t); } else if (!redirect(ps, n, NULL)) break; }
	} else if (keyword(ps, "if")) n = parse_if(ps);
	else if (keyword(ps, "for")) n = parse_for(ps);
	else if (*ps->p == ':' || keyword(ps, "rem")) { n = node(N_SEQ); while (*ps->p && *ps->p != '\n') ps->p++; }
	else n = parse_simple(ps);
	n->quiet = quiet;
	if (tmp.redir) { Redir **end = &tmp.redir; while (*end) end = &(*end)->next; *end = n->redir; n->redir = tmp.redir; }
	return n;
}
static Node *join(int type, Node *a, Node *b) { Node *n = node(type); n->a = a; n->b = b; return n; }
static Node *parse_binary(Parser *ps, Node *first, int level) { // 0 : ||, 1 : &&, 2 : |
	static const char *const op[] = {"||", "&&", "|"};
	static const int type[] = {N_OR, N_AND, N_PIPE};
	if (level == 3) return first ? first : parse_unit(ps);
	Node *n = parse_binary(ps, first, level + 1);
	for (;;) {
		ps->p = skip(ps->p);
		size_t len = strlen(op[level]);
		if (strncmp(ps->p, op[level], len) || (level == 2 && ps->p[1] == '|')) return n;
		ps->p += len;
		while (*ps->p == '\n' || *ps->p == ' ') ps->p++;
		if (!*ps->p) ps->more = true;
		n = join(type[level], n, parse_binary(ps, NULL, level + 1));
	}
}
// La suite d'une ligne (jusqu'au retour a la ligne ou a la parenthese fermante) : le corps d'un if ou d'un for.
static Node *parse_line(Parser *ps, Node *first) {
	Node *n = parse_binary(ps, first, 0);
	for (;;) {
		ps->p = skip(ps->p);
		if (*ps->p != '&') return n;
		ps->p = skip(ps->p + 1);
		if (!*ps->p || *ps->p == '\n' || *ps->p == ')') return n;
		n = join(N_SEQ, n, parse_binary(ps, NULL, 0));
	}
}
static Node *parse_seq(Parser *ps) {
	Node *n = node(N_SEQ);
	for (;;) {
		while (isdelim(*ps->p) || *ps->p == '\n' || *ps->p == '&') ps->p++;
		if (!*ps->p || (*ps->p == ')' && ps->depth)) return n;
		const char *before = ps->p;
		n = join(N_SEQ, n, parse_line(ps, NULL));
		if (ps->bad || ps->p == before) { ps->bad = true; return n; }
	}
}

// --- programmes ---------------------------------------------------------------------------
static bool is_batch(const char *p) { size_t n = strlen(p); return n > 4 && (!strcasecmp(p + n - 4, ".bat") || !strcasecmp(p + n - 4, ".cmd")); }
// Cherche un programme comme le fait cmd : dossier courant puis PATH, avec les extensions habituelles.
static bool find_program(const char *name, char *win, size_t cap) {
	static const char *const ext[] = {"", ".com", ".exe", ".bat", ".cmd"};
	const char *base = name + strlen(name);
	while (base > name && base[-1] != '\\' && base[-1] != '/' && base[-1] != ':') base--;
	bool dotted = strchr(base, '.') != NULL, rooted = base != name;
	const char *path = env_get("PATH");
	Str dirs = malloc(strlen(path ? path : "") + 4);
	sprintf(dirs, ".;%s", path ? path : "");
	for (Str d = strtok(dirs, ";"); d; d = strtok(NULL, ";")) {
		for (int i = dotted ? 0 : 1; i < 5; i++) {
			char l[4096];
			struct stat st;
			if (rooted || !strcmp(d, ".")) snprintf(win, cap, "%s%s", name, ext[i]);
			else snprintf(win, cap, "%s\\%s%s", d, name, ext[i]);
			lin(win, l);
			if (!stat(l, &st) && S_ISREG(st.st_mode)) return true;
		}
		if (rooted) break;
	}
	return false;
}
static int run_program(const char *path, const char *cmdline) {
	BOOL WINAPI w_CreateProcessA(const char *, char *, void *, void *, BOOL, DWORD, void *, const char *, void *, void **);
	BOOL WINAPI w_CloseHandle(HANDLE);
	struct { HANDLE p, t; uint32_t pid, tid; } pi;
	Str c = strdup(cmdline);
	if (!w_CreateProcessA(path, c, NULL, NULL, 1, 0, NULL, NULL, NULL, (void **)&pi)) return fail(1, "Accès refusé.");
	int st = 0;
	while (waitpid(pi.pid, &st, 0) < 0 && errno == EINTR) {}
	w_CloseHandle(pi.t);
	w_CloseHandle(pi.p);
	return errorlevel = WIFEXITED(st) ? WEXITSTATUS(st) : 1;
}
static int execute(Node *n);
static int run_text(const char *text);
static int run_batch(const char *path, const char *rest, const char *label);

// --- commandes internes -------------------------------------------------------------------
typedef struct { char **v; int n; } List;
static void add(List *l, const char *s) { l->v = realloc(l->v, (l->n + 1) * sizeof *l->v); l->v[l->n++] = strdup(s); }
static int by_name(const void *a, const void *b) { return strcasecmp(*(char *const *)a, *(char *const *)b); }
// Noms du dossier qui correspondent au motif (partie fichier) ; kind : 0 fichiers, 1 dossiers, 2 tout.
static List match(const char *pattern, int kind) {
	List l = {0};
	const char *base = pattern + strlen(pattern);
	while (base > pattern && base[-1] != '\\' && base[-1] != '/' && base[-1] != ':') base--;
	Str dir = strndup(pattern, base - pattern);
	char ld[4096];
	lin(*dir ? dir : ".", ld);
	DIR *d = opendir(ld);
	if (!d) return l;
	const char *pat = !strcmp(base, "*.*") ? "*" : base;
	for (struct dirent *e; (e = readdir(d));) {
		if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..") || fnmatch(pat, e->d_name, FNM_CASEFOLD | FNM_NOESCAPE)) continue;
		char p[4500];
		struct stat st;
		snprintf(p, sizeof p, "%s/%s", ld, e->d_name);
		if (stat(p, &st) || (kind != 2 && (S_ISDIR(st.st_mode) != 0) != kind)) continue;
		add(&l, e->d_name);
	}
	closedir(d);
	qsort(l.v, l.n, sizeof *l.v, by_name);
	return l;
}
static Str dir_of(const char *p) {
	const char *base = p + strlen(p);
	while (base > p && base[-1] != '\\' && base[-1] != '/' && base[-1] != ':') base--;
	return strndup(p, base - p);
}
static Str cat2(const char *a, const char *b) { Str r = malloc(strlen(a) + strlen(b) + 1); strcpy(stpcpy(r, a), b); return r; }
static bool exists(const char *p) {
	Str u = unquote(p);
	if (!*u) return false;
	if (strpbrk(u, "*?")) return match(u, 2).n > 0;
	char l[4096];
	struct stat st;
	lin(u, l);
	return !stat(l, &st);
}
static bool isdir(const char *win) { char l[4096]; struct stat st; lin(win, l); return !stat(l, &st) && S_ISDIR(st.st_mode); }

static bool padded; // bloc entre parentheses d'un tube : cmd recompose les commandes avec une espace de plus
static int b_echo(const char *rest, char sep) {
	const char *t = skip(rest);
	if (!*t && (!sep || sep == ' ' || sep == '\t')) { putl(echo_on ? "La commande ECHO est activée." : "La commande ECHO est désactivée."); return 0; }
	Str w = strdup(t);
	size_t n = strlen(w);
	while (n && (w[n - 1] == ' ' || w[n - 1] == '\t')) w[--n] = 0;
	if ((sep == ' ' || sep == '\t') && !strcasecmp(w, "on")) echo_on = true;
	else if ((sep == ' ' || sep == '\t') && !strcasecmp(w, "off")) echo_on = false;
	else { put(rest); putl(padded ? " " : ""); }
	return 0;
}

// Arithmetique de set /a.
typedef struct { const char *p; bool bad, zero; } Expr;
static int32_t e_assign(Expr *e);
static void e_ws(Expr *e) { while (*e->p == ' ' || *e->p == '\t' || *e->p == '"') e->p++; }
static Str e_name(Expr *e) {
	const char *s = e->p;
	while (*e->p && !strchr(" \t\"+-*/%()!~<>&^|=,", *e->p)) e->p++;
	return strndup(s, e->p - s);
}
static int32_t e_unary(Expr *e) {
	e_ws(e);
	char c = *e->p;
	if (c == '-') { e->p++; return -(uint32_t)e_unary(e); }
	if (c == '+') { e->p++; return e_unary(e); }
	if (c == '!') { e->p++; return !e_unary(e); }
	if (c == '~') { e->p++; return ~e_unary(e); }
	if (c == '(') { e->p++; int32_t v = e_assign(e); while (*skip(e->p) == ',') { e->p = skip(e->p) + 1; v = e_assign(e); } e_ws(e); if (*e->p == ')') e->p++; else e->bad = true; return v; }
	if (isdigit((unsigned char)c)) { char *end; long long v = strtoll(e->p, &end, 0); if (isalnum((unsigned char)*end)) e->bad = true; e->p = end; return (int32_t)v; }
	Str name = e_name(e);
	if (!*name) { e->bad = true; return 0; }
	const char *v = dynamic(name);
	return v ? (int32_t)strtoll(v, NULL, 0) : 0;
}
static int32_t e_op(Expr *e, int op, int32_t a, int32_t b) {
	uint32_t x = a, y = b;
	switch (op) {
	case '*': return x * y;
	case '/': case '%': if (!b) { e->zero = true; return 0; } if (b == -1) return op == '/' ? (int32_t)-x : 0; return op == '/' ? a / b : a % b;
	case '+': return x + y;
	case '-': return x - y;
	case 'L': return y > 31 ? 0 : (int32_t)(x << y);
	case 'R': return a >> (y > 31 ? 31 : y);
	case '&': return a & b;
	case '^': return a ^ b;
	case '|': return a | b;
	}
	return b;
}
static const struct { const char *s; int op, level; } binops[] = {{"*", '*', 5}, {"/", '/', 5}, {"%", '%', 5}, {"+", '+', 4}, {"-", '-', 4}, {"<<", 'L', 3}, {">>", 'R', 3}, {"&", '&', 2}, {"^", '^', 1}, {"|", '|', 0}};
static int32_t e_bin(Expr *e, int level) {
	if (level == 6) return e_unary(e);
	int32_t v = e_bin(e, level + 1);
	for (;;) {
		e_ws(e);
		int i = 0;
		while (i < 10 && (binops[i].level != level || strncmp(e->p, binops[i].s, strlen(binops[i].s)) || e->p[strlen(binops[i].s)] == '=')) i++;
		if (i == 10) return v;
		e->p += strlen(binops[i].s);
		v = e_op(e, binops[i].op, v, e_bin(e, level + 1));
	}
}
static int32_t e_assign(Expr *e) {
	e_ws(e);
	const char *save = e->p;
	Str name = e_name(e);
	if (*name && !isdigit((unsigned char)*name)) {
		e_ws(e);
		int op = 0, len = 0;
		if (*e->p == '=') len = 1, op = '=';
		else for (int i = 0; i < 10; i++) { size_t k = strlen(binops[i].s); if (!strncmp(e->p, binops[i].s, k) && e->p[k] == '=') { op = binops[i].op; len = k + 1; break; } }
		if (op) {
			e->p += len;
			int32_t v = e_assign(e);
			const char *old = dynamic(name);
			if (op != '=') v = e_op(e, op, old ? (int32_t)strtoll(old, NULL, 0) : 0, v);
			char t[16];
			snprintf(t, sizeof t, "%d", v);
			if (!e->zero && !e->bad) env_set(name, t);
			return v;
		}
	}
	e->p = save;
	return e_bin(e, 0);
}
static bool read_line(int fd, Buf *b) { // octet par octet : le reste de l'entree doit rester aux programmes suivants
	char c;
	ssize_t r;
	bool any = false;
	while ((r = read(fd, &c, 1)) == 1) { any = true; if (c == '\n') break; if (c != '\r') bc(b, c); }
	return any;
}
static int b_set(const char *rest) {
	const char *p = skip(rest);
	if (!strncasecmp(p, "/a", 2)) {
		Expr e = {p + 2, false, false};
		int32_t v = 0;
		for (;;) { v = e_assign(&e); e_ws(&e); if (*e.p != ',') break; e.p++; }
		if (e.zero) return fail(1073750993, "Erreur de division par zéro.");
		if (e.bad || *e.p) return fail(1073750989, "Opérateur manquant.");
		if (!frame) { char t[16]; snprintf(t, sizeof t, "%d", v); put(t); }
		return 0;
	}
	bool ask = !strncasecmp(p, "/p", 2);
	if (ask) p = skip(p + 2);
	Str s = strdup(p);
	if (*s == '"') { s++; char *q = strrchr(s, '"'); if (q) *q = 0; }
	char *eq = *s ? strchr(s + 1, '=') : NULL;
	if (ask) {
		if (!eq) return fail(1, "La syntaxe de la commande n'est pas correcte.");
		*eq = 0;
		put(unquote(eq + 1));
		Buf in = {0};
		read_line(0, &in);
		if (!in.n) return errorlevel = 1;
		env_set(s, in.p);
		return 0;
	}
	if (eq) { *eq = 0; env_set(s, eq[1] ? eq + 1 : NULL); return 0; }
	List l = {0};
	for (int i = 0; i < nenv; i++) if (envv[i][0] != '=' && !strncasecmp(envv[i], s, strlen(s))) add(&l, envv[i]);
	qsort(l.v, l.n, sizeof *l.v, by_name);
	for (int i = 0; i < l.n; i++) putl(l.v[i]);
	if (!l.n && *s) { char m[512]; snprintf(m, sizeof m, "Variable d'environnement %.200s non définie", s); return fail(1, m); }
	return 0;
}
static int b_cd(const char *rest) {
	const char *p = skip(rest);
	if (!strncasecmp(p, "/d", 2)) p = skip(p + 2);
	Str d = unquote(p);
	size_t n = strlen(d);
	while (n && d[n - 1] == ' ') d[--n] = 0;
	if (!n || (n == 2 && d[1] == ':')) { char c[4200]; cwd_w(c, sizeof c); putl(c); return 0; }
	char l[4096];
	lin(d, l);
	if (chdir(l)) return fail(1, "Le chemin d’accès spécifié est introuvable.");
	return 0;
}
static int copy_data(int in, int out) {
	char b[65536];
	ssize_t r;
	while ((r = read(in, b, sizeof b)) > 0) wr(out, b, r);
	return r < 0;
}
static int open_win(const char *win, int flags) { char l[4096]; lin(win, l); return open(l, flags | O_CLOEXEC, 0644); }
static void switches(const char *rest, Str sw, List *args) { // separe /x des autres arguments
	Buf s = {0};
	const char *p = rest;
	for (Str w; (w = word(&p, "/"));) {
		if (!*w && *p == '/') {
			const char *e = p + 1;
			while (*e && !isdelim(*e) && *e != '/' && *e != '"') { bc(&s, tolower((unsigned char)*e)); e++; }
			p = e;
		} else add(args, unquote(w));
	}
	snprintf(sw, 64, "%s", bget(&s));
}
static int b_type(const char *rest) {
	const char *p = rest;
	int bad = 0, count = 0;
	for (Str w; (w = word(&p, "")); count++) {
		Str name = unquote(w);
		if (!strcasecmp(name, "nul")) continue;
		List l = strpbrk(name, "*?") ? match(name, 0) : (List){0};
		if (!strpbrk(name, "*?")) add(&l, name); else for (int i = 0; i < l.n; i++) l.v[i] = cat2(dir_of(name), l.v[i]);
		for (int i = 0; i < l.n; i++) {
			int fd = isdir(l.v[i]) ? -1 : open_win(l.v[i], O_RDONLY);
			if (fd < 0) { bad = fail(1, isdir(l.v[i]) ? "Accès refusé." : "Le fichier spécifié est introuvable."); continue; }
			copy_data(fd, 1);
			close(fd);
		}
		if (!l.n) bad = fail(1, "Le fichier spécifié est introuvable.");
	}
	return count ? bad : fail(1, "La syntaxe de la commande n'est pas correcte.");
}
static int b_copy(const char *rest, bool mv) {
	char sw[64];
	List a = {0};
	Str spaced = malloc(strlen(rest) * 3 + 1), o = spaced;
	bool q = false, plus = false;
	for (const char *s = rest; *s; s++) { if (*s == '"') q = !q; if (*s == '+' && !q) { *o++ = ' '; *o++ = '+'; *o++ = ' '; } else *o++ = *s; }
	*o = 0;
	switches(spaced, sw, &a);
	List src = {0};
	const char *dst = NULL;
	for (int i = 0; i < a.n; i++) {
		if (!strcmp(a.v[i], "+")) { plus = true; if (i + 1 < a.n) add(&src, a.v[++i]); }
		else if (!src.n) add(&src, a.v[i]);
		else dst = a.v[i];
	}
	if (!src.n) return fail(1, "La syntaxe de la commande n'est pas correcte.");
	if (!dst) dst = ".";
	bool to_dir = isdir(dst);
	int done = 0, out = -1;
	for (int i = 0; i < src.n; i++) {
		Str from = isdir(src.v[i]) && !mv ? cat2(src.v[i], "\\*") : src.v[i];
		bool wild = strpbrk(from, "*?");
		List l = wild ? match(from, 0) : (List){0};
		if (!wild) add(&l, from); else for (int k = 0; k < l.n; k++) l.v[k] = cat2(dir_of(from), l.v[k]);
		for (int k = 0; k < l.n; k++) {
			const char *base = l.v[k] + strlen(dir_of(l.v[k]));
			Str to = to_dir ? cat2(cat2(dst, "\\"), base) : (Str)dst;
			char ls[4096], lt[4096];
			struct stat s1, s2;
			lin(l.v[k], ls);
			lin(to, lt);
			if (stat(ls, &s1)) return fail(1, "Le fichier spécifié est introuvable.");
			bool same = !stat(lt, &s2) && s1.st_dev == s2.st_dev && s1.st_ino == s2.st_ino;
			if (mv) {
				BOOL WINAPI w_MoveFileExA(const char *, const char *, DWORD);
				if (!w_MoveFileExA(l.v[k], to, 3)) return fail(1, "Accès refusé.");
				done++;
				continue;
			}
			if (same) return fail(1, "Impossible de copier un fichier sur lui-même.\r\n        0 fichier(s) copié(s).");
			int in = open(ls, O_RDONLY | O_CLOEXEC);
			if (in < 0) return fail(1, "Accès refusé.");
			if (wild && !plus && to_dir) put(cat2(l.v[k], "\r\n"));
			if (out < 0) out = open(lt, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
			if (out < 0) { close(in); return fail(1, "Le chemin d’accès spécifié est introuvable."); }
			copy_data(in, out);
			close(in);
			if (!plus && (to_dir || !wild)) {
				struct timespec t[2] = {s1.st_atim, s1.st_mtim}; // copy garde la date du fichier
				futimens(out, t);
				close(out);
				out = -1;
				done++;
			}
		}
		if (!l.n) return fail(1, "Le fichier spécifié est introuvable.");
	}
	if (out >= 0) { close(out); done = 1; }
	if (!mv) { char m[96]; snprintf(m, sizeof m, "        %d fichier(s) copié(s).", done); putl(m); }
	return 0;
}
static void remove_tree(const char *path) {
	struct stat st;
	if (lstat(path, &st)) return;
	if (S_ISDIR(st.st_mode)) {
		DIR *d = opendir(path);
		for (struct dirent *e; d && (e = readdir(d));) if (strcmp(e->d_name, ".") && strcmp(e->d_name, "..")) { char p[4500]; snprintf(p, sizeof p, "%s/%s", path, e->d_name); remove_tree(p); }
		if (d) closedir(d);
	}
	remove(path);
}
static void del_in(const char *pattern, const char *sw) {
	bool wild = strpbrk(pattern, "*?");
	Str full = isdir(pattern) ? cat2(pattern, "\\*") : (Str)pattern, dir = dir_of(full);
	List l = match(full, 0);
	for (int i = 0; i < l.n; i++) {
		char p[4096];
		struct stat st;
		lin(cat2(dir, l.v[i]), p);
		if (!stat(p, &st) && !(st.st_mode & 0200) && !strchr(sw, 'f')) { fail(1, "Accès refusé."); continue; }
		unlink(p);
	}
	if (!l.n && !isdir(pattern) && !strchr(sw, 's')) { wr(2, "Impossible de trouver ", 22); fail(1, pattern); }
	if (strchr(sw, 's')) {
		List d = match(cat2(dir, "*"), 1);
		for (int i = 0; i < d.n; i++) del_in(cat2(cat2(cat2(dir, d.v[i]), "\\"), wild ? full + strlen(dir) : "*"), sw);
	}
}
static int b_del(const char *rest) {
	char sw[64];
	List a = {0};
	switches(rest, sw, &a);
	if (!a.n) return fail(1, "La syntaxe de la commande n'est pas correcte.");
	for (int i = 0; i < a.n; i++) del_in(a.v[i], sw);
	return 0;
}
static int b_md(const char *rest) {
	const char *p = rest;
	int count = 0, bad = 0;
	for (Str w; (w = word(&p, "")); count++) {
		char l[4096];
		lin(unquote(w), l);
		struct stat st;
		if (!stat(l, &st)) { char m[600]; snprintf(m, sizeof m, "Un sous-répertoire ou un fichier %.500s existe déjà.", unquote(w)); bad = fail(1, m); continue; }
		for (char *q = l + 1; *q; q++) if (*q == '/') { *q = 0; mkdir(l, 0755); *q = '/'; }
		if (mkdir(l, 0755)) bad = fail(1, "Le chemin d’accès spécifié est introuvable.");
	}
	return count ? bad : fail(1, "La syntaxe de la commande n'est pas correcte.");
}
static int b_rd(const char *rest) {
	char sw[64];
	List a = {0};
	switches(rest, sw, &a);
	int bad = 0;
	for (int i = 0; i < a.n; i++) {
		char l[4096];
		lin(a.v[i], l);
		if (!isdir(a.v[i])) bad = fail(2, "Le fichier spécifié est introuvable.");
		else if (strchr(sw, 's')) remove_tree(l);
		else if (rmdir(l)) bad = fail(145, "Le répertoire n’est pas vide.");
	}
	return a.n ? bad : fail(1, "La syntaxe de la commande n'est pas correcte.");
}
static int b_ren(const char *rest) {
	const char *p = rest;
	Str a = word(&p, ""), b = word(&p, "");
	if (!a || !b) return fail(1, "La syntaxe de la commande n'est pas correcte.");
	a = unquote(a); b = unquote(b);
	Str dir = dir_of(a);
	List l = match(a, 2);
	if (!l.n) return fail(1, "Le fichier spécifié est introuvable.");
	for (int i = 0; i < l.n; i++) {
		Str to = (Str)b;
		if (b[0] == '*' && b[1] == '.') { Str stem = strdup(l.v[i]), dot = strrchr(stem, '.'); if (dot) *dot = 0; to = cat2(stem, b + 1); }
		char x[4096], y[4096];
		struct stat st;
		lin(cat2(dir, l.v[i]), x);
		lin(cat2(dir, to), y);
		if (!stat(y, &st) && strcasecmp(x, y)) return fail(1, "Un fichier en double existe, ou bien le fichier est introuvable.");
		if (rename(x, y)) return fail(1, "Accès refusé.");
	}
	return 0;
}
static void list_dir(const char *pattern, const char *sw, int *files, long long *bytes) {
	bool bare = strchr(sw, 'b'), deep = strchr(sw, 's');
	Str full = isdir(pattern) ? cat2(pattern, "\\*") : (Str)pattern, dir = dir_of(full);
	List l = match(full, strstr(sw, "a-d") || strstr(sw, "a:-d") ? 0 : strstr(sw, "ad") || strstr(sw, "a:d") ? 1 : 2);
	char abs[4096];
	DWORD WINAPI w_GetFullPathNameA(const char *, DWORD, char *, char **);
	w_GetFullPathNameA(*dir ? dir : ".", sizeof abs, abs, NULL);
	size_t n = strlen(abs);
	if (n > 3 && abs[n - 1] == '\\') abs[n - 1] = 0;
	if (!bare && l.n) { put("\r\n Répertoire de "); putl(abs); putl(""); }
	for (int i = 0; i < l.n; i++) {
		if (l.v[i][0] == '.' && !strchr(sw, 'a')) continue;
		if (bare) { if (deep) { put(abs); if (abs[strlen(abs) - 1] != '\\') put("\\"); } putl(l.v[i]); (*files)++; continue; }
		char p[4096], line[4400], when[32];
		struct stat st;
		lin(cat2(dir, l.v[i]), p);
		if (stat(p, &st)) continue;
		struct tm m;
		localtime_r(&st.st_mtime, &m);
		strftime(when, sizeof when, "%d/%m/%Y  %H:%M", &m);
		if (S_ISDIR(st.st_mode)) snprintf(line, sizeof line, "%s    <DIR>          %s", when, l.v[i]);
		else { snprintf(line, sizeof line, "%s %17lld %s", when, (long long)st.st_size, l.v[i]); (*files)++; *bytes += st.st_size; }
		putl(line);
	}
	if (deep) {
		List d = match(cat2(dir, "*"), 1);
		for (int i = 0; i < d.n; i++) list_dir(cat2(cat2(cat2(dir, d.v[i]), "\\"), full + strlen(dir)), sw, files, bytes);
	}
}
static int b_dir(const char *rest) {
	char sw[64];
	List a = {0};
	switches(rest, sw, &a);
	if (!a.n) add(&a, ".");
	int files = 0;
	long long bytes = 0;
	for (int i = 0; i < a.n; i++) list_dir(a.v[i], sw, &files, &bytes);
	if (!files && (strchr(sw, 'b') ? !isdir(a.v[0]) : !exists(a.v[0]))) return fail(1, "Fichier introuvable");
	if (!strchr(sw, 'b')) { char m[128]; snprintf(m, sizeof m, "%16d fichier(s) %16lld octets", files, bytes); putl(m); }
	return 0;
}
// find et findstr : filtres de lignes.
static int b_find(const char *rest, bool str) {
	const char *p = rest;
	bool inv = false, nocase = false, count = false, number = false, literal = !str, exact = false, begin = false, end = false, only_names = false, whole = false;
	List pat = {0}, files = {0};
	for (Str w; (w = word(&p, "/"));) {
		if (!*w && *p == '/') {
			char c = tolower((unsigned char)p[1]);
			p += 2;
			if (c == 'v') inv = true; else if (c == 'i') nocase = true; else if (c == 'c' && !str) count = true; else if (c == 'n') number = true;
			else if (c == 'x') exact = true; else if (c == 'b') begin = true; else if (c == 'e') end = true; else if (c == 'l') literal = true; else if (c == 'r') literal = false; else if (c == 'm') only_names = true;
			else if (c == 'c' && *p == ':') { p++; Str s = word(&p, ""); add(&pat, unquote(s ? s : "")); literal = true; whole = true; }
		} else if (!pat.n || (!whole && !files.n && !pat.v[0])) {
			Str u = unquote(w);
			if (!str) add(&pat, u);
			else for (Str t = strtok(u, " "); t; t = strtok(NULL, " ")) add(&pat, t);
		} else add(&files, unquote(w));
	}
	if (!pat.n) return fail(2, str ? "FINDSTR : ligne de commande incorrecte" : "FIND : format de paramètre incorrect");
	regex_t *re = calloc(pat.n, sizeof *re);
	if (!literal) for (int i = 0; i < pat.n; i++) if (regcomp(&re[i], pat.v[i], REG_NOSUB | (nocase ? REG_ICASE : 0))) literal = true;
	int found = 0, nf = files.n ? files.n : 1;
	for (int f = 0; f < nf; f++) {
		int fd = files.n ? open_win(files.v[f], O_RDONLY) : 0;
		if (fd < 0) { wr(2, str ? "FINDSTR : impossible d'ouvrir " : "Fichier introuvable - ", str ? 30 : 22); fail(1, files.v[f]); continue; }
		if (!str && files.n) { Str u = strdup(files.v[f]); for (char *c = u; *c; c++) *c = toupper((unsigned char)*c); put("\r\n---------- "); put(u); if (count) put(": "); else put("\r\n"); }
		Buf line = {0};
		int lineno = 0, hits = 0;
		for (line.n = 0; read_line(fd, &line); line.n = 0) {
			const char *l = bget(&line);
			lineno++;
			bool m = false;
			for (int i = 0; i < pat.n && !m; i++) {
				size_t k = strlen(pat.v[i]), len = strlen(l);
				if (!literal) m = !regexec(&re[i], l, 0, NULL, 0);
				else if (exact) m = !(nocase ? strcasecmp : strcmp)(l, pat.v[i]);
				else if (begin) m = !(nocase ? strncasecmp : strncmp)(l, pat.v[i], k);
				else if (end) m = len >= k && !(nocase ? strcasecmp : strcmp)(l + len - k, pat.v[i]);
				else m = (nocase ? strcasestr(l, pat.v[i]) : strstr(l, pat.v[i])) != NULL;
			}
			if (m != inv) {
				hits++;
				if (only_names) { if (files.n) putl(files.v[f]); break; }
				if (!count) {
					if (str && files.n > 1) { put(files.v[f]); put(":"); }
					if (number) { char t[24]; snprintf(t, sizeof t, str ? "%d:" : "[%d]", lineno); put(t); }
					putl(l);
				}
			}
			if (line.p) line.p[0] = 0;
		}
		if (count) { char t[16]; snprintf(t, sizeof t, "%d", hits); putl(t); }
		found += hits;
		if (files.n) close(fd);
	}
	return errorlevel = !found;
}
static int b_sort(const char *rest) {
	char sw[64];
	List a = {0}, l = {0};
	switches(rest, sw, &a);
	int fd = a.n ? open_win(a.v[0], O_RDONLY) : 0;
	if (fd < 0) return fail(1, "Le fichier spécifié est introuvable.");
	Buf line = {0};
	for (line.n = 0; read_line(fd, &line); line.n = 0) { add(&l, bget(&line)); line.p[0] = 0; }
	if (l.n) qsort(l.v, l.n, sizeof *l.v, by_name);
	for (int i = 0; i < l.n; i++) putl(l.v[strchr(sw, 'r') ? l.n - 1 - i : i]);
	return 0;
}
static void sleep_s(double s) { struct timespec t = {(time_t)s, (long)((s - (time_t)s) * 1e9)}; while (nanosleep(&t, &t) && errno == EINTR) {} }
static int b_timeout(const char *rest) {
	const char *p = rest;
	for (Str w; (w = word(&p, ""));) {
		if (!strcasecmp(w, "/t")) continue;
		if (isdigit((unsigned char)*w) || *w == '-') { int s = atoi(w); if (s > 0) sleep_s(s); return 0; }
	}
	return fail(1, "Erreur : syntaxe non valide.");
}
static int b_ping(const char *rest) { // seul l'usage comme temporisation est pris en charge : pas de reseau ici
	const char *p = rest;
	int n = 4;
	bool local = false;
	for (Str w; (w = word(&p, ""));) {
		if (!strcasecmp(w, "-n") || !strcasecmp(w, "/n")) { Str v = word(&p, ""); if (v) n = atoi(v); }
		else if (!strcmp(w, "127.0.0.1") || !strcasecmp(w, "localhost") || !strcmp(w, "::1")) local = true;
	}
	if (!local) return fail(1, "La requête Ping n’a pas pu trouver l’hôte.");
	if (n > 1) sleep_s(n - 1);
	return 0;
}
static int b_where(const char *rest) {
	const char *p = rest;
	int bad = 0;
	for (Str w; (w = word(&p, ""));) {
		char win[4096], full[4096];
		DWORD WINAPI w_GetFullPathNameA(const char *, DWORD, char *, char **);
		if (*w == '/') continue;
		if (find_program(unquote(w), win, sizeof win) && w_GetFullPathNameA(win, sizeof full, full, NULL)) putl(full);
		else bad = fail(1, "INFORMATIONS : impossible de trouver des fichiers pour le(s) modèle(s) spécifié(s).");
	}
	return bad;
}

// --- setlocal -----------------------------------------------------------------------------
typedef struct Local { char **env; int n; bool delayed; char cwd[4096]; struct Local *up; } Local;
static Local *locals;
static int nlocals;
static int b_setlocal(const char *rest) {
	Local *l = calloc(1, sizeof *l);
	l->env = malloc(nenv * sizeof *l->env);
	for (int i = 0; i < nenv; i++) l->env[i] = envv[i];
	l->n = nenv;
	l->delayed = delayed;
	if (!getcwd(l->cwd, sizeof l->cwd)) *l->cwd = 0;
	l->up = locals;
	locals = l;
	nlocals++;
	if (strcasestr(rest, "enabledelayedexpansion")) delayed = true;
	if (strcasestr(rest, "disabledelayedexpansion")) delayed = false;
	return 0;
}
static void endlocal_to(int depth) {
	while (nlocals > depth && locals) {
		Local *l = locals;
		while (nenv) { Str k = strdup(envv[nenv - 1]), eq = strchr(k + 1, '='); if (eq) *eq = 0; env_set(k, NULL); }
		for (int i = 0; i < l->n; i++) { Str k = strdup(l->env[i]), eq = strchr(k + 1, '='); if (eq) { *eq = 0; env_set(k, eq + 1); } }
		delayed = l->delayed;
		if (*l->cwd && chdir(l->cwd)) {}
		locals = l->up;
		nlocals--;
	}
}
static char *dirstack[64];
static int ndirs;

static bool calling; // la commande en cours vient de call : un .bat appele rend la main
static int b_call(const char *rest) {
	const char *p = skip(rest);
	if (*p == ':') {
		if (!frame) return fail(1, "Tentative d’appel d’une étiquette en dehors d’un fichier de commandes.");
		p++;
		Str label = word(&p, "");
		return run_batch(frame->path, p, label ? label : "");
	}
	calling = true; // call relit les %variables%
	int r = run_text(percent(p));
	calling = false;
	return r;
}
static int b_shift(const char *rest) {
	if (!frame) return 0;
	const char *p = skip(rest);
	int from = *p == '/' ? atoi(p + 1) : 0;
	for (int i = from; i < frame->argc - 1; i++) frame->args[i] = frame->args[i + 1];
	if (frame->argc > from) frame->argc--;
	return 0;
}
static int b_start(const char *rest) {
	const char *p = skip(rest);
	bool wait = false;
	Str dir = NULL;
	if (*p == '"') { const char *e = strchr(p + 1, '"'); p = e ? e + 1 : p + strlen(p); } // titre
	for (p = skip(p); *p == '/'; p = skip(p)) {
		Str w = word(&p, "");
		if (!strcasecmp(w, "/wait") || !strcasecmp(w, "/w")) wait = true;
		else if (!strcasecmp(w, "/d")) { Str d = word(&p, ""); dir = d ? unquote(d) : NULL; }
	}
	const char *q = p;
	Str name = word(&q, "");
	if (!name) return 0;
	char win[4096];
	if (!find_program(unquote(name), win, sizeof win)) { char m[600]; snprintf(m, sizeof m, "Windows ne trouve pas '%.500s'.", unquote(name)); return fail(1, m); }
	// comme cmd : ERRORLEVEL prend le code du programme, mais la commande start elle-meme reussit
	if (wait) { run_program(is_batch(win) ? NULL : win, p); return 0; }
	BOOL WINAPI w_CreateProcessA(const char *, char *, void *, void *, BOOL, DWORD, void *, const char *, void *, void **);
	BOOL WINAPI w_CloseHandle(HANDLE);
	struct { HANDLE p, t; uint32_t pid, tid; } pi;
	Str c = strdup(p);
	if (!w_CreateProcessA(is_batch(win) ? NULL : win, c, NULL, NULL, 1, 0, NULL, dir, NULL, (void **)&pi)) return fail(1, "Accès refusé.");
	w_CloseHandle(pi.t);
	w_CloseHandle(pi.p);
	return 0;
}

// Une commande simple, variables deja remplacees.
static int command(Str text) {
	const char *t = text;
	while (isdelim(*t)) t++;
	if (!*t) return 0;
	static const char *const names[] = {"echo", "set", "cd", "chdir", "dir", "type", "copy", "move", "del", "erase", "ren", "rename", "md", "mkdir", "rd", "rmdir", "goto", "call", "exit", "setlocal", "endlocal",
		"shift", "pause", "title", "cls", "ver", "chcp", "pushd", "popd", "start", "color", "prompt", "break", "find", "findstr", "sort", "more", "timeout", "ping", "where", NULL};
	int id = -1;
	const char *rest = t;
	char sep = 0;
	for (int i = 0; names[i] && id < 0; i++) {
		size_t n = strlen(names[i]);
		if (strncasecmp(t, names[i], n)) continue;
		char c = t[n];
		bool ok = !c || isdelim(c) || c == '/' || c == '"' || (i == 0 && strchr(".(:+[]\\", c)) || ((i == 2 || i == 3) && (c == '.' || c == '\\'));
		if (!ok) continue;
		id = i;
		rest = t + n;
		sep = c;
	}
	if (id == 0 && sep == '.') { // « echo.cmd » lance le fichier s'il existe ; « echo. » affiche une ligne vide
		const char *q = t;
		Str w = word(&q, "/");
		char win[4096];
		if (w && w[5] && find_program(unquote(w), win, sizeof win)) id = -1;
	}
	if (id == 0) return b_echo(*rest && sep != '"' ? rest + 1 : rest, sep);
	if (id >= 0) {
		const char *a = skip(rest);
		// comme cmd, ces commandes remettent errorlevel a 0 quand elles reussissent
		if ((id >= 2 && id <= 7) || (id >= 10 && id <= 15) || (id >= 25 && id <= 27) || id == 39) errorlevel = 0;
		switch (id) {
		case 1: return b_set(rest);
		case 2: case 3: return b_cd(rest);
		case 4: return b_dir(rest);
		case 5: return b_type(rest);
		case 6: return b_copy(rest, false);
		case 7: return b_copy(rest, true);
		case 8: case 9: return b_del(rest);
		case 10: case 11: return b_ren(rest);
		case 12: case 13: return b_md(rest);
		case 14: case 15: return b_rd(rest);
		case 16: {
			if (!frame) return 0;
			if (*a == ':') a++;
			Str l = word(&a, ":");
			frame->label = l ? l : "";
			return 0;
		}
		case 17: return b_call(rest);
		case 18: {
			const char *p = a;
			bool b = !strncasecmp(p, "/b", 2);
			if (b) p = skip(p + 2);
			int code = *p ? atoi(p) : errorlevel;
			errorlevel = code;
			if (b && frame) frame->leave = true;
			else { quit = true; quit_code = code; }
			return code;
		}
		case 19: return b_setlocal(rest);
		case 20: if (frame ? nlocals > frame->locals : nlocals > 0) endlocal_to(nlocals - 1); return 0;
		case 21: return b_shift(rest);
		case 22: { put("Appuyez sur une touche pour continuer... "); char c; if (read(0, &c, 1) == 1 && isatty(0) && c != '\n') {} put("\r\n"); return 0; }
		case 23: case 30: case 31: case 32: return 0; // titre, couleur, invite : sans console
		case 24: if (isatty(1)) put("\033[2J\033[H"); return 0;
		case 25: put("\r\nMicrosoft Windows [version 10.0.19045]\r\n"); return 0;
		case 26: putl(*a ? "Page de codes active : 65001" : "Page de codes active : 65001"); return 0;
		case 27: {
			char c[4200];
			cwd_w(c, sizeof c);
			if (*a && b_cd(cat2("/d ", a))) return 1;
			if (ndirs < 64) dirstack[ndirs++] = strdup(c);
			return 0;
		}
		case 28: if (ndirs) b_cd(dirstack[--ndirs]); return 0;
		case 29: return b_start(rest);
		case 33: return b_find(rest, false);
		case 34: return b_find(rest, true);
		case 35: return b_sort(rest);
		case 36: return *a && *a != '/' ? b_type(rest) : copy_data(0, 1);
		case 37: return b_timeout(rest);
		case 38: return b_ping(rest);
		case 39: return b_where(rest);
		}
	}
	const char *p = t;
	Str name = word(&p, *t == '"' ? "" : "/");
	if (!name || !*name) return 0;
	Str bare = unquote(name);
	if (strlen(bare) == 2 && bare[1] == ':') return 0;
	const char *base = bare + strlen(bare);
	while (base > bare && base[-1] != '\\' && base[-1] != '/') base--;
	if (!strcasecmp(base, "cmd") || !strcasecmp(base, "cmd.exe")) return run_program(NULL, t);
	char win[4096];
	if (!find_program(bare, win, sizeof win)) {
		char m[700];
		snprintf(m, sizeof m, "'%.500s' n’est pas reconnu en tant que commande interne\r\nou externe, un programme exécutable ou un fichier de commandes.", name);
		return fail(9009, m);
	}
	if (is_batch(win)) {
		Frame *from = calling ? NULL : frame;
		calling = false;
		int r = run_batch(win, p, NULL);
		if (from) from->leave = true; // sans call, on ne revient pas au fichier appelant
		return r;
	}
	return run_program(win, t);
}

// --- execution ----------------------------------------------------------------------------
static bool stop(void) { return quit || (frame && (frame->leave || frame->label)); }
static int redirected(Node *n, int (*fn)(Node *)) {
	int save[10];
	for (int i = 0; i < 10; i++) save[i] = -2;
	int status = 0;
	for (Redir *r = n->redir; r; r = r->next) {
		if (r->fd > 9) continue;
		int fd = -1;
		if (r->kind == '&') fd = fcntl(atoi(r->to), F_DUPFD_CLOEXEC, 10);
		else {
			Str to = unquote(late(r->to));
			if (!strcasecmp(to, "nul")) to = "/dev/null", fd = open(to, O_RDWR | O_CLOEXEC);
			else fd = open_win(to, r->kind == '<' ? O_RDONLY : O_WRONLY | O_CREAT | (r->kind == 'a' ? O_APPEND : O_TRUNC));
		}
		if (fd < 0) { status = fail(1, r->kind == '<' ? "Le fichier spécifié est introuvable." : "Accès refusé."); break; }
		if (fd < 10) { int high = fcntl(fd, F_DUPFD_CLOEXEC, 10); close(fd); fd = high; }
		if (save[r->fd] == -2) save[r->fd] = fcntl(r->fd, F_DUPFD_CLOEXEC, 10);
		dup2(fd, r->fd);
		close(fd);
	}
	if (!status) status = fn(n);
	for (int i = 0; i < 10; i++) if (save[i] != -2) { if (save[i] < 0) close(i); else { dup2(save[i], i); close(save[i]); } }
	return status;
}
static int loop_body(Node *n, const char *value) {
	forvar[n->var & 127] = strdup(value);
	return execute(n->a);
}
// for /f : decoupe chaque ligne en jetons dans %a, %b...
static int for_f(Node *n) {
	Str opts = late(n->y), set = late(n->x);
	const char *delims = " \t", *eol = ";";
	int skipn = 0;
	bool want[32] = {0}, star = false, usebackq = strcasestr(opts, "usebackq");
	int last = 0;
	Str o;
	if ((o = strcasestr(opts, "skip="))) skipn = atoi(o + 5);
	if ((o = strcasestr(opts, "eol="))) eol = strndup(o + 4, 1);
	if ((o = strcasestr(opts, "delims="))) {
		const char *e = o + 7;
		while (*e && !(*e == ' ' && (strcasestr(e + 1, "tokens=") == e + 1 || strcasestr(e + 1, "skip=") == e + 1 || strcasestr(e + 1, "eol=") == e + 1 || strcasestr(e + 1, "usebackq") == e + 1))) e++;
		delims = strndup(o + 7, e - o - 7);
	}
	if ((o = strcasestr(opts, "tokens="))) {
		for (const char *p = o + 7; *p && *p != ' ';) {
			if (*p == '*') { star = true; p++; }
			else if (isdigit((unsigned char)*p)) {
				int a = strtol(p, (char **)&p, 10), b = a;
				if (*p == '-') b = strtol(p + 1, (char **)&p, 10);
				for (int i = a; i <= b && i < 32; i++) if (i > 0) { want[i] = true; if (i > last) last = i; }
			} else p++;
		}
	} else want[1] = true, last = 1;
	const char *s = skip(set);
	Buf data = {0};
	if (*s == (usebackq ? '`' : '\'')) { // sortie d'une commande
		Str c = strdup(s + 1), e = strrchr(c, *s);
		if (e) *e = 0;
		int fd[2];
		if (pipe2(fd, O_CLOEXEC)) return 1;
		pid_t pid = fork();
		if (!pid) { dup2(fd[1], 1); int r = run_text(c); _exit(quit ? quit_code : r); }
		close(fd[1]);
		char b[4096];
		for (ssize_t r; (r = read(fd[0], b, sizeof b)) > 0;) badd(&data, b, r);
		close(fd[0]);
		waitpid(pid, NULL, 0);
	} else if (*s == (usebackq ? '\'' : '"')) { // chaine litterale
		Str c = strdup(s + 1), e = strrchr(c, *s);
		if (e) *e = 0;
		bs(&data, c);
	} else {
		const char *p = set;
		for (Str w; (w = word(&p, ""));) {
			int fd = open_win(unquote(w), O_RDONLY);
			if (fd < 0) { char m[600]; snprintf(m, sizeof m, "Le fichier %.500s est introuvable.", w); return fail(1, m); }
			char b[4096];
			for (ssize_t r; (r = read(fd, b, sizeof b)) > 0;) badd(&data, b, r);
			close(fd);
		}
	}
	int status = 0, num = 0;
	for (Str line = bget(&data); *line && !stop();) {
		Str nl = strchr(line, '\n');
		if (nl) *nl = 0;
		size_t len = strlen(line);
		if (len && line[len - 1] == '\r') line[len - 1] = 0;
		Str next = nl ? nl + 1 : line + len;
		const char *start = line;
		while (*start && strchr(delims, *start)) start++; // les delimiteurs de tete passent avant eol
		if (num++ >= skipn && *line && !(*start && strchr(eol, *start))) {
			char *tok[34];
			int nt = 0;
			const char *p = line;
			for (int i = 1; i <= last; i++) {
				while (*p && strchr(delims, *p)) p++;
				if (!*p) break;
				const char *e = p;
				while (*e && !strchr(delims, *e)) e++;
				if (want[i]) tok[nt++] = strndup(p, e - p);
				p = e;
			}
			if (star) { while (*p && strchr(delims, *p)) p++; if (*p) tok[nt++] = strdup(p); }
			if (nt) {
				int total = star;
				for (int i = 1; i <= last; i++) total += want[i];
				for (int i = 0; i < total && n->var + i < 127; i++) forvar[n->var + i] = i < nt ? tok[i] : "";
				status = execute(n->a);
			}
		}
		line = next;
	}
	return status;
}
static void for_files(Node *n, const char *item, int kind, int *status) {
	if (!strpbrk(item, "*?")) { if (!stop()) *status = loop_body(n, item); return; }
	Str u = unquote(item), dir = dir_of(u);
	List l = match(u, kind);
	for (int i = 0; i < l.n && !stop(); i++) *status = loop_body(n, *item == '"' ? cat2(cat2("\"", cat2(dir, l.v[i])), "\"") : cat2(dir, l.v[i]));
}
static void for_tree(Node *n, const char *root, const char *set, int *status) {
	const char *p = set;
	for (Str w; (w = word(&p, "")) && !stop();) {
		Str full = cat2(cat2(root, "\\"), unquote(w));
		if (strpbrk(w, "*?")) for_files(n, full, 0, status);
		else *status = loop_body(n, full);
	}
	List d = match(cat2(root, "\\*"), 1);
	for (int i = 0; i < d.n && !stop(); i++) for_tree(n, cat2(cat2(root, "\\"), d.v[i]), set, status);
}
static int run_for(Node *n) {
	char *saved[128];
	memcpy(saved, forvar, sizeof saved);
	int status = 0;
	if (n->op == 'f') status = for_f(n);
	else {
		Str set = late(n->x);
		const char *p = set;
		if (n->op == 'l') {
			long v[3] = {0};
			for (int i = 0; i < 3; i++) { Str w = word(&p, ""); v[i] = w ? strtol(w, NULL, 0) : 0; }
			for (long i = v[0]; (v[1] >= 0 ? i <= v[2] : i >= v[2]) && !stop(); i += v[1]) { char t[24]; snprintf(t, sizeof t, "%ld", i); status = loop_body(n, t); }
		} else if (n->op == 'r') {
			char abs[4096];
			DWORD WINAPI w_GetFullPathNameA(const char *, DWORD, char *, char **);
			w_GetFullPathNameA(*n->y ? unquote(late(n->y)) : ".", sizeof abs, abs, NULL);
			size_t k = strlen(abs);
			if (k && abs[k - 1] == '\\') abs[k - 1] = 0;
			for_tree(n, abs, set, &status);
		} else for (Str w; (w = word(&p, "")) && !stop();) for_files(n, w, n->op == 'd', &status);
	}
	memcpy(forvar, saved, sizeof saved);
	return status;
}
static bool condition(Node *n) {
	Str x = late(n->x);
	if (n->op == 'l') return errorlevel >= atoi(x);
	if (n->op == 'e') return exists(x);
	if (n->op == 'd') return dynamic(x) != NULL;
	Str y = late(n->y);
	int c;
	char *ex, *ey;
	long long a = strtoll(x, &ex, 0), b = strtoll(y, &ey, 0);
	if (n->op != '0' && *x && *y && !*ex && !*ey) c = a < b ? -1 : a > b;
	else c = n->nocase ? strcasecmp(x, y) : strcmp(x, y);
	switch (n->op - '0') {
	case 0: case 1: return !c;
	case 2: return c != 0;
	case 3: return c < 0;
	case 4: return c <= 0;
	case 5: return c > 0;
	}
	return c >= 0;
}
static int inner(Node *n) {
	switch (n->type) {
	case N_CMD: return command(late(n->text));
	case N_BLOCK: return execute(n->a);
	case N_IF: return condition(n) != n->not ? execute(n->a) : n->b ? execute(n->b) : 0;
	case N_FOR: return run_for(n);
	case N_SEQ: {
		if (!n->a) return 0;
		int r = execute(n->a);
		return n->b && !stop() ? execute(n->b) : r;
	}
	case N_AND: { int r = execute(n->a); return r || stop() ? r : execute(n->b); }
	case N_OR: { int r = execute(n->a); return !r || stop() ? r : execute(n->b); }
	case N_PIPE: {
		int fd[2];
		if (pipe2(fd, O_CLOEXEC)) return 1;
		pid_t p[2];
		for (int i = 0; i < 2; i++) {
			p[i] = fork();
			if (!p[i]) {
				dup2(fd[i ? 0 : 1], i ? 0 : 1);
				close(fd[0]); close(fd[1]);
				padded = (i ? n->b : n->a)->type == N_BLOCK;
				int r = execute(i ? n->b : n->a);
				_exit(quit ? quit_code : r);
			}
		}
		close(fd[0]); close(fd[1]);
		int st = 0;
		waitpid(p[0], NULL, 0);
		waitpid(p[1], &st, 0);
		return errorlevel = WIFEXITED(st) ? WEXITSTATUS(st) : 1;
	}
	}
	return 0;
}
static int execute(Node *n) {
	if (!n) return 0;
	return n->redir ? redirected(n, inner) : inner(n);
}
// Analyse puis execute un texte ; more : il manque la suite (parenthese ou ^ en fin de ligne).
static Node *parse(const char *text, bool *more) {
	Parser ps = {text, 0, false, false};
	Node *n = parse_seq(&ps);
	if (more) *more = ps.more;
	if (ps.bad) { fail(1, "La syntaxe de la commande n'est pas correcte."); return NULL; }
	return n;
}
static int run_text(const char *text) {
	Node *n = parse(text, NULL);
	return n ? execute(n) : 1;
}

// --- fichiers de commandes ----------------------------------------------------------------
static bool seek_label(Frame *f, const char *label) {
	if (!strcasecmp(label, "eof") && f->label) return false;
	size_t n = strlen(label);
	for (int k = 0; k < f->n; k++) {
		int i = (f->pos + k) % f->n;
		const char *p = f->line[i];
		while (isdelim(*p)) p++;
		if (*p != ':' || p[1] == ':') continue;
		p++;
		if (!strncasecmp(p, label, n) && (!p[n] || isdelim(p[n]) || p[n] == ':' || p[n] == '+')) { f->pos = i + 1; return true; }
	}
	return false;
}
static int run_batch(const char *path, const char *rest, const char *label) {
	static int depth;
	Frame *f = calloc(1, sizeof *f);
	int fd = open_win(path, O_RDONLY);
	if (fd < 0) return fail(1, "Le fichier de commandes est introuvable.");
	Buf data = {0};
	char b[4096];
	for (ssize_t r; (r = read(fd, b, sizeof b)) > 0;) badd(&data, b, r);
	close(fd);
	Str s = bget(&data);
	if (!strncmp(s, "\xef\xbb\xbf", 3)) s += 3;
	while (*s) {
		Str nl = strchr(s, '\n');
		if (nl) *nl = 0;
		size_t len = strlen(s);
		if (len && s[len - 1] == '\r') s[len - 1] = 0;
		f->line = realloc(f->line, (f->n + 1) * sizeof *f->line);
		f->line[f->n++] = s;
		s = nl ? nl + 1 : s + len;
	}
	f->path = strdup(path);
	f->args[0] = frame && label ? strdup(cat2(":", label)) : f->path;
	f->argc = 1;
	f->rest = strdup(skip(rest));
	const char *p = rest;
	for (Str w; f->argc < 64 && (w = word(&p, ""));) f->args[f->argc++] = w;
	f->locals = nlocals;
	f->up = frame;
	if (depth > 200) return fail(1, "Récursion trop profonde.");
	depth++;
	frame = f;
	if (label && !seek_label(f, label)) fail(1, cat2("Le système ne trouve pas le nom de commande par lot spécifié - ", label));
	else while (!quit && !f->leave && f->pos < f->n) {
		const char *raw = f->line[f->pos++];
		while (isdelim(*raw)) raw++;
		if (!*raw || *raw == ':') continue;
		Str text = percent(raw);
		bool more = false;
		Node *n = parse(text, &more);
		while (more && f->pos < f->n) {
			text = cat2(cat2(text, "\n"), percent(f->line[f->pos++]));
			n = parse(text, &more);
		}
		if (!n) { quit = true; quit_code = 255; break; }
		Node *first = n;
		while ((first->type == N_SEQ || first->type == N_AND || first->type == N_OR || first->type == N_PIPE) && first->a) first = first->a->type == N_SEQ && !first->a->a && first->b ? first->b : first->a;
		if (echo_on && *raw != '@' && !first->quiet) {
			char c[4200];
			cwd_w(c, sizeof c);
			put("\r\n"); put(c); put(">"); putl(text);
		}
		execute(n);
		if (f->label) {
			Str l = f->label;
			bool ok = seek_label(f, l);
			f->label = NULL;
			if (!ok) {
				if (strcasecmp(l, "eof")) fail(1, cat2("Le système ne trouve pas le nom de commande par lot spécifié - ", l));
				break;
			}
		}
	}
	frame = f->up;
	depth--;
	endlocal_to(f->locals);
	return errorlevel;
}

// --- point d'entree -----------------------------------------------------------------------
// tail : la ligne de commande apres « cmd ». Rend le code de sortie.
int cmd_main(const char *tail) {
	const char *p = tail;
	bool run = false, keep = false, strip = false;
	while (*(p = skip(p)) == '/' && p[1]) {
		char c = tolower((unsigned char)p[1]);
		p += 2;
		if (c == 'c') { run = true; break; }
		if (c == 'k') { keep = true; break; }
		if (c == 's') strip = true;
		if (c == 'q') echo_on = false;
		if (c == 'v') delayed = !strncasecmp(p, ":on", 3);
		while (*p && !isdelim(*p) && *p != '/' && *p != '"') p++;
	}
	int status = 0;
	if (run || keep) {
		Str c = strdup(skip(p));
		if (*c == '"') { // regle des guillemets de cmd /?
			int quotes = 0;
			for (char *s = c; *s; s++) quotes += *s == '"';
			char *end = strrchr(c, '"');
			bool keepq = false;
			if (!strip && quotes == 2) {
				Str in = strndup(c + 1, end - c - 1);
				char win[4096];
				keepq = !strpbrk(in, "&<>()@^|") && strchr(in, ' ') && find_program(in, win, sizeof win);
			}
			if (!keepq) { if (end > c) memmove(end, end + 1, strlen(end)); c++; }
		}
		status = run_text(percent(c));
	}
	if (!run) {
		Buf line = {0};
		while (!quit) {
			if (echo_on) { char c[4200]; cwd_w(c, sizeof c); put(c); put(">"); }
			line.n = 0;
			if (line.p) *line.p = 0;
			if (!read_line(0, &line)) break;
			status = run_text(percent(bget(&line)));
			if (echo_on) put("\r\n");
		}
	}
	if (!quit && status == 9009) status = 1; // « cmd /c inconnu » rend 1, meme si errorlevel vaut 9009
	return quit ? quit_code : status;
}
