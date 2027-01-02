// msi.dll : bases et vues (un SQL simple), enregistrements, informations de resume, session des actions
// personnalisees, produits installes, installation. Les programmes de Visual C++ importent par numero : voir la fin.
#include "msi.h"
#include <ctype.h>

extern WINAPI DWORD w_WaitForSingleObject(HANDLE, DWORD);
extern WINAPI BOOL w_GetExitCodeProcess(HANDLE, DWORD *);
extern WINAPI BOOL w_CloseHandle(HANDLE);
void msi_set_log(const char *win);

typedef uint32_t H;
enum { M_DB = 1, M_VIEW, M_RECORD, M_SUMMARY, M_SESSION };
enum { OK = 0, E_PARAM = 87, E_HANDLE = 6, E_MORE = 234, E_NOITEMS = 259, E_UNKNOWN_PRODUCT = 1605, E_UNKNOWN_PROPERTY = 1608, E_BAD_QUERY = 1615, E_INVALID_PACKAGE = 1620, E_FAILED = 1627, E_INVALID_TABLE = 1628, E_DATATYPE = 1629 };

typedef struct { MsiDb *db; Msi *session; bool owned, dirty; int refs; } Db;
typedef struct { int type; int64_t num; char *str; MsiStream *stream; uint64_t at; uint8_t *data; size_t size; } Field; // 0 vide, 1 entier, 2 texte, 3 flux de la base, 4 octets
typedef struct { int n; Field *f; MsiTable *table; int row; } Record;

static struct { int type; void *p; } *all;
static int nall;
static pthread_mutex_t hl = PTHREAD_MUTEX_INITIALIZER;
static H add_handle(int type, void *p) {
	pthread_mutex_lock(&hl);
	int i = 0;
	while (i < nall && all[i].type) i++;
	if (i == nall && nall < 1 << 16) { all = realloc(all, (nall + 64) * sizeof *all); memset(all + nall, 0, 64 * sizeof *all); nall += 64; }
	if (i < nall) { all[i].type = type; all[i].p = p; }
	pthread_mutex_unlock(&hl);
	return i < nall ? i + 1 : 0;
}
static void *get(H h, int type) {
	void *p = NULL;
	pthread_mutex_lock(&hl);
	if (h && h <= (H)nall && all[h - 1].type == type) p = all[h - 1].p;
	pthread_mutex_unlock(&hl);
	return p;
}
static void db_unref(Db *d) {
	if (--d->refs) return;
	if (d->session && d->owned) msi_close_session(d->session);
	else if (d->owned) mdb_close(d->db);
	free(d);
}
static void record_clear(Record *r) {
	for (int i = 0; i <= r->n; i++) { free(r->f[i].str); free(r->f[i].data); mst_close(r->f[i].stream); r->f[i] = (Field){0}; }
}
static Record *record_new(int n) {
	Record *r = calloc(1, sizeof *r);
	r->n = n; r->row = -1;
	r->f = calloc(n + 1, sizeof *r->f);
	return r;
}
static void record_free(Record *r) { if (r) { record_clear(r); free(r->f); free(r); } }

// --- SQL ------------------------------------------------------------------------------------------------------------------
enum { N_AND = 1, N_OR, N_CMP, N_ISNULL, N_NOTNULL };
typedef struct { int kind, table, col; char *str; int64_t num; int param; } Term; // kind : 0 colonne, 1 texte, 2 nombre, 3 « ? », 4 NULL
typedef struct Node { int op; struct Node *a, *b; Term x, y; char cmp[3]; } Node;
typedef struct {
	Db *db;
	int what; // 's', 'i', 'u', 'd'
	MsiTable *t[4];
	int nt, ncol, col_table[40], col[40], norder, order_table[8], order_col[8], nset, set_col[40];
	Term val[40];
	Node *where;
	int nparam;
	bool temporary, distinct;
	int *rows, nrows, next; // tuples de nt indices
	Record *params;
} View;
typedef struct { const char *p; View *v; bool err; char tok[1024]; int kind; int depth; } Lex; // kind : 'i' nom, 's' texte, 'n' nombre, 'p' signe, 0 fin

static void next(Lex *l) {
	while (isspace((unsigned char)*l->p)) l->p++;
	size_t n = 0;
	l->kind = 0;
	char c = *l->p;
	if (!c) { l->tok[0] = 0; return; }
	if (c == '\'' || c == '`') {
		const char *e = strchr(l->p + 1, c);
		if (!e || (size_t)(e - l->p) >= sizeof l->tok) { l->err = true; l->p += strlen(l->p); return; }
		memcpy(l->tok, l->p + 1, n = e - l->p - 1);
		l->kind = c == '`' ? 'i' : 's';
		l->p = e + 1;
	} else if (isdigit((unsigned char)c) || (c == '-' && isdigit((unsigned char)l->p[1]))) {
		do l->tok[n++] = *l->p++; while (isdigit((unsigned char)*l->p) && n < 30);
		l->kind = 'n';
	} else if (isalpha((unsigned char)c) || c == '_') {
		while ((isalnum((unsigned char)*l->p) || *l->p == '_') && n < sizeof l->tok - 1) l->tok[n++] = *l->p++;
		l->kind = 'w';
	} else {
		l->tok[n++] = *l->p++;
		if ((c == '<' && (*l->p == '>' || *l->p == '=')) || (c == '>' && *l->p == '=')) l->tok[n++] = *l->p++;
		l->kind = 'p';
	}
	l->tok[n] = 0;
}
static bool is(Lex *l, const char *w) { return (l->kind == 'w' || l->kind == 'p') && !strcasecmp(l->tok, w); }
static bool eat(Lex *l, const char *w) { if (!is(l, w)) return false; next(l); return true; }
static bool need(Lex *l, const char *w) { if (eat(l, w)) return true; l->err = true; return false; }
static bool is_name(Lex *l) { return l->kind == 'w' || l->kind == 'i'; }
// [table.]colonne
static bool column(Lex *l, int *table, int *col) {
	if (!is_name(l)) { l->err = true; return false; }
	char a[256], b[256] = "";
	snprintf(a, sizeof a, "%.255s", l->tok);
	next(l);
	if (eat(l, ".")) { if (!is_name(l)) { l->err = true; return false; } snprintf(b, sizeof b, "%.255s", l->tok); next(l); }
	const char *tn = *b ? a : NULL, *cn = *b ? b : a;
	for (int i = 0; i < l->v->nt; i++) {
		if (tn && strcmp(l->v->t[i]->name, tn)) continue;
		int c = mdb_col(l->v->t[i], cn);
		if (c >= 0) { *table = i; *col = c; return true; }
	}
	l->err = true;
	return false;
}
static Term value(Lex *l, bool allow_column) {
	Term t = {0};
	if (l->kind == 's') { t.kind = 1; t.str = strdup(l->tok); next(l); }
	else if (l->kind == 'n') { t.kind = 2; t.num = strtoll(l->tok, NULL, 10); next(l); }
	else if (is(l, "?")) { t.kind = 3; t.param = ++l->v->nparam; next(l); }
	else if (eat(l, "NULL")) t.kind = 4;
	else if (allow_column) column(l, &t.table, &t.col);
	else l->err = true;
	return t;
}
static Node *expr(Lex *l);
static Node *node(int op) { Node *n = calloc(1, sizeof *n); n->op = op; return n; }
static Node *factor(Lex *l) {
	if (++l->depth > 200) { l->err = true; return node(0); }
	Node *n;
	if (eat(l, "(")) { n = expr(l); need(l, ")"); }
	else {
		n = node(N_CMP);
		n->x = value(l, true);
		if (eat(l, "IS")) {
			bool no = eat(l, "NOT");
			need(l, "NULL");
			n->op = no ? N_NOTNULL : N_ISNULL;
		} else if (is(l, "=") || is(l, "<>") || is(l, "<") || is(l, ">") || is(l, "<=") || is(l, ">=")) {
			snprintf(n->cmp, sizeof n->cmp, "%.2s", l->tok);
			next(l);
			n->y = value(l, true);
		} else l->err = true;
	}
	l->depth--;
	return n;
}
static Node *conjunction(Lex *l) {
	Node *a = factor(l);
	int k = 0;
	while (!l->err && eat(l, "AND")) { Node *n = node(N_AND); n->a = a; n->b = factor(l); a = n; if (++k > 200) l->err = true; }
	return a;
}
static Node *expr(Lex *l) {
	Node *a = conjunction(l);
	int k = 0;
	while (!l->err && eat(l, "OR")) { Node *n = node(N_OR); n->a = a; n->b = conjunction(l); a = n; if (++k > 200) l->err = true; }
	return a;
}
static void node_free(Node *n) { if (n) { node_free(n->a); node_free(n->b); free(n->x.str); free(n->y.str); free(n); } }
static void view_free(View *v) {
	if (!v) return;
	node_free(v->where);
	for (int i = 0; i < 40; i++) free(v->val[i].str);
	free(v->rows);
	record_free(v->params);
	if (v->db) db_unref(v->db);
	free(v);
}
static bool table_name(Lex *l) {
	if (!is_name(l) || l->v->nt >= 4) { l->err = true; return false; }
	MsiTable *t = mdb_table(l->v->db->db, l->tok);
	if (!t) { l->err = true; return false; }
	l->v->t[l->v->nt++] = t;
	next(l);
	return true;
}
static bool parse(View *v, const char *sql) {
	Lex *l = calloc(1, sizeof *l);
	l->p = sql; l->v = v;
	next(l);
	if (eat(l, "SELECT")) {
		v->what = 's';
		v->distinct = eat(l, "DISTINCT");
		const char *cols = l->p - strlen(l->tok) - (l->kind == 'i' || l->kind == 's' ? 2 : 0); // les colonnes se lisent apres les tables
		Lex at = *l;
		(void)cols;
		while (l->kind && !is(l, "FROM")) next(l);
		need(l, "FROM");
		do table_name(l); while (!l->err && eat(l, ","));
		Lex rest = *l;
		*l = at;
		if (eat(l, "*")) {
			for (int i = 0; i < v->nt; i++) for (int c = 0; c < v->t[i]->ncols && v->ncol < 40; c++) { v->col_table[v->ncol] = i; v->col[v->ncol++] = c; }
		} else do {
			if (v->ncol >= 40) { l->err = true; break; }
			column(l, &v->col_table[v->ncol], &v->col[v->ncol]);
			v->ncol++;
		} while (!l->err && eat(l, ","));
		if (!is(l, "FROM")) l->err = true;
		bool bad = l->err;
		*l = rest;
		l->err |= bad;
		if (eat(l, "WHERE")) v->where = expr(l);
		if (eat(l, "ORDER")) {
			need(l, "BY");
			do {
				if (v->norder >= 8) { l->err = true; break; }
				column(l, &v->order_table[v->norder], &v->order_col[v->norder]);
				v->norder++;
			} while (!l->err && eat(l, ","));
		}
	} else if (eat(l, "INSERT")) {
		v->what = 'i';
		need(l, "INTO");
		table_name(l);
		need(l, "(");
		do {
			int tb;
			if (v->nset >= 40) { l->err = true; break; }
			column(l, &tb, &v->set_col[v->nset]);
			v->nset++;
		} while (!l->err && eat(l, ","));
		need(l, ")"); need(l, "VALUES"); need(l, "(");
		for (int i = 0; i < v->nset && !l->err; i++) { if (i) need(l, ","); v->val[i] = value(l, false); }
		need(l, ")");
		v->temporary = eat(l, "TEMPORARY");
	} else if (eat(l, "UPDATE")) {
		v->what = 'u';
		table_name(l);
		need(l, "SET");
		do {
			int tb;
			if (v->nset >= 40) { l->err = true; break; }
			column(l, &tb, &v->set_col[v->nset]);
			need(l, "=");
			v->val[v->nset++] = value(l, false);
		} while (!l->err && eat(l, ","));
		if (eat(l, "WHERE")) v->where = expr(l);
	} else if (eat(l, "DELETE")) {
		v->what = 'd';
		need(l, "FROM");
		table_name(l);
		if (eat(l, "WHERE")) v->where = expr(l);
	} else l->err = true; // CREATE, ALTER, DROP : non pris en charge
	if (l->kind) l->err = true;
	bool ok = !l->err && v->nt;
	free(l);
	return ok;
}
typedef struct { bool null, text; int64_t num; const char *str; } Cell;
static Cell cell_of(View *v, const Term *t, const int *row) {
	if (t->kind == 0) {
		MsiTable *tb = v->t[t->table];
		if (msicol_text(tb->cols[t->col].type)) { const char *s = mdb_s(tb, row[t->table], t->col); return (Cell){!*s, true, 0, s}; }
		intptr_t n = tb->v[(size_t)row[t->table] * tb->ncols + t->col];
		return (Cell){n == MSI_NULL, false, n, ""};
	}
	if (t->kind == 1) return (Cell){!*t->str, true, 0, t->str};
	if (t->kind == 2) return (Cell){false, false, t->num, ""};
	if (t->kind == 3 && v->params && t->param <= v->params->n) {
		Field *f = &v->params->f[t->param];
		if (f->type == 1) return (Cell){false, false, f->num, ""};
		if (f->type == 2) return (Cell){!*f->str, true, 0, f->str};
	}
	return (Cell){true, false, 0, ""};
}
static bool test(View *v, const Node *n, const int *row) {
	if (!n) return true;
	if (n->op == N_AND) return test(v, n->a, row) && test(v, n->b, row);
	if (n->op == N_OR) return test(v, n->a, row) || test(v, n->b, row);
	Cell x = cell_of(v, &n->x, row);
	if (n->op == N_ISNULL) return x.null;
	if (n->op == N_NOTNULL) return !x.null;
	Cell y = cell_of(v, &n->y, row);
	int r;
	if (x.null || y.null) { if (x.null && y.null) r = 0; else return !strcmp(n->cmp, "<>"); }
	else if (x.text || y.text) r = strcmp(x.str, y.str);
	else r = x.num < y.num ? -1 : x.num > y.num;
	if (!strcmp(n->cmp, "=")) return !r;
	if (!strcmp(n->cmp, "<>")) return r != 0;
	if (!strcmp(n->cmp, "<")) return r < 0;
	if (!strcmp(n->cmp, ">")) return r > 0;
	if (!strcmp(n->cmp, "<=")) return r <= 0;
	return r >= 0;
}
static View *sorting;
static int row_cmp(const void *a, const void *b) {
	const int *x = a, *y = b;
	for (int i = 0; i < sorting->norder; i++) {
		Term t = {.table = sorting->order_table[i], .col = sorting->order_col[i]};
		Cell p = cell_of(sorting, &t, x), q = cell_of(sorting, &t, y);
		int r = p.text ? strcmp(p.str, q.str) : p.num < q.num ? -1 : p.num > q.num;
		if (r) return r;
	}
	for (int i = 0; i < sorting->nt; i++) if (x[i] != y[i]) return x[i] - y[i];
	return 0;
}
static bool select_rows(View *v) {
	free(v->rows);
	v->rows = NULL; v->nrows = v->next = 0;
	int row[4] = {0}, room = 0;
	long steps = 0;
	for (int i = 0; i < v->nt; i++) if (!v->t[i]->nrows) return true;
	for (;;) {
		if (++steps > 20000000) return false;
		if (test(v, v->where, row)) {
			if (v->nrows == room) { if (room > 1 << 18) return false; v->rows = realloc(v->rows, (size_t)(room = room * 2 + 16) * v->nt * sizeof *v->rows); }
			memcpy(v->rows + (size_t)v->nrows++ * v->nt, row, v->nt * sizeof *row);
		}
		int i = v->nt - 1;
		while (i >= 0 && ++row[i] >= v->t[i]->nrows) row[i--] = 0;
		if (i < 0) break;
	}
	if (v->norder) { sorting = v; qsort(v->rows, v->nrows, v->nt * sizeof *v->rows, row_cmp); }
	return true;
}
static intptr_t cell_value(View *v, MsiTable *t, int col, Cell c, bool *ok) {
	*ok = true;
	uint16_t type = t->cols[col].type;
	if (msicol_binary(type)) return 0;
	if (msicol_text(type)) {
		char n[32];
		if (!c.text && !c.null) { snprintf(n, sizeof n, "%lld", (long long)c.num); c.str = n; }
		return c.null ? 0 : (intptr_t)mdb_intern(v->db->db, c.str);
	}
	if (c.null) return MSI_NULL;
	if (c.text) { char *e; c.num = strtoll(c.str, &e, 10); if (*e) *ok = false; }
	return (intptr_t)(int32_t)c.num;
}
static int find_key(MsiTable *t, const intptr_t *cells) {
	for (int r = 0; r < t->nrows; r++) {
		bool same = true, keys = false;
		for (int c = 0; c < t->ncols && same; c++) {
			if (!(t->cols[c].type & MSICOL_KEY)) continue;
			keys = true;
			if (msicol_text(t->cols[c].type)) same = !strcmp(mdb_s(t, r, c), cells[c] ? (const char *)cells[c] : "");
			else same = t->v[(size_t)r * t->ncols + c] == cells[c];
		}
		if (same && keys) return r;
	}
	return -1;
}
static unsigned execute(View *v, Record *params) {
	record_free(v->params);
	v->params = NULL;
	if (params) {
		v->params = record_new(params->n);
		for (int i = 0; i <= params->n; i++) {
			Field *f = &params->f[i];
			v->params->f[i] = (Field){.type = f->type == 1 || f->type == 2 ? f->type : 0, .num = f->num, .str = f->str ? strdup(f->str) : NULL};
		}
	}
	if (v->nparam && (!v->params || v->params->n < v->nparam)) return E_FAILED;
	MsiTable *t = v->t[0];
	int row[4] = {0};
	if (v->what == 's') return select_rows(v) ? OK : E_FAILED;
	if (v->what == 'i') {
		intptr_t cells[32];
		for (int c = 0; c < t->ncols; c++) cells[c] = msicol_text(t->cols[c].type) || msicol_binary(t->cols[c].type) ? 0 : MSI_NULL;
		for (int i = 0; i < v->nset; i++) {
			bool ok;
			cells[v->set_col[i]] = cell_value(v, t, v->set_col[i], cell_of(v, &v->val[i], row), &ok);
			if (!ok) return E_DATATYPE;
		}
		if (find_key(t, cells) >= 0) return E_FAILED;
		mdb_row_insert(t, cells);
		if (!v->temporary) v->db->dirty = true;
		return OK;
	}
	for (int r = t->nrows - 1; r >= 0; r--) {
		row[0] = r;
		if (!test(v, v->where, row)) continue;
		if (v->what == 'd') mdb_row_delete(t, r);
		else for (int i = 0; i < v->nset; i++) {
			bool ok;
			intptr_t x = cell_value(v, t, v->set_col[i], cell_of(v, &v->val[i], row), &ok);
			if (!ok) return E_DATATYPE;
			t->v[(size_t)r * t->ncols + v->set_col[i]] = x;
		}
		v->db->dirty = true;
	}
	return OK;
}
static Record *fetch(View *v) {
	if (v->what != 's' || v->next >= v->nrows) return NULL;
	const int *row = v->rows + (size_t)v->next++ * v->nt;
	Record *r = record_new(v->ncol);
	if (v->nt == 1) { r->table = v->t[0]; r->row = row[0]; }
	for (int i = 0; i < v->ncol; i++) {
		MsiTable *t = v->t[v->col_table[i]];
		int c = v->col[i], k = row[v->col_table[i]];
		if (k >= t->nrows) continue; // ligne effacee entre-temps
		Field *f = &r->f[i + 1];
		uint16_t type = t->cols[c].type;
		if (msicol_binary(type)) {
			char name[600];
			mdb_stream_name(t, k, name, sizeof name);
			if ((f->stream = mdb_stream(v->db->db, name))) f->type = 3;
		} else if (msicol_text(type)) {
			const char *s = mdb_s(t, k, c);
			if (*s) { f->type = 2; f->str = strdup(s); }
		} else if (mdb_i(t, k, c) != MSI_NULL) { f->type = 1; f->num = mdb_i(t, k, c); }
	}
	return r;
}

// --- textes rendus au programme -------------------------------------------------------------------------------------------
static unsigned give(const char *s, void *out, DWORD *n, bool wide) {
	if (!n) return out ? E_PARAM : OK;
	DWORD len = wide ? (DWORD)u8_to_u16(s, strlen(s), NULL, 0) : (DWORD)strlen(s), room = *n;
	*n = len;
	if (!out) return OK;
	if (wide) {
		wchar16 *t = u16dup(s), *o = out;
		DWORD k = len < room ? len : room ? room - 1 : 0;
		if (room) { memcpy(o, t, k * 2); o[k] = 0; }
		free(t);
	} else if (room) {
		DWORD k = len < room ? len : room - 1;
		memcpy(out, s, k);
		((char *)out)[k] = 0;
	}
	return len < room ? OK : E_MORE;
}
static char *arg(const void *s, bool wide) { return !s ? NULL : wide ? u8dup(s) : strdup(s); }
// Chaque fonction a texte existe en A et W : le corps prend « wide ».
#define AW1(name, T1) static unsigned name##_(const void *a, T1 b, bool wide); \
	W(unsigned, Msi##name##A, const void *a, T1 b) { return name##_(a, b, false); } W(unsigned, Msi##name##W, const void *a, T1 b) { return name##_(a, b, true); } static unsigned name##_(const void *a, T1 b, bool wide)

// --- enregistrements -------------------------------------------------------------------------------------------------------
W(H, MsiCreateRecord, unsigned n) { return n <= 65535 ? add_handle(M_RECORD, record_new(n)) : 0; }
W(unsigned, MsiRecordGetFieldCount, H h) { Record *r = get(h, M_RECORD); return r ? (unsigned)r->n : ~0u; }
static Field *field(H h, unsigned i) { Record *r = get(h, M_RECORD); return r && i <= (unsigned)r->n ? &r->f[i] : NULL; }
W(BOOL, MsiRecordIsNull, H h, unsigned i) { Field *f = field(h, i); return !f || !f->type; }
W(int, MsiRecordGetInteger, H h, unsigned i) {
	Field *f = field(h, i);
	if (f && f->type == 1) return f->num;
	if (f && f->type == 2) { char *e; long long v = strtoll(f->str, &e, 10); if (e != f->str && !*e) return v; }
	return INT32_MIN;
}
static unsigned record_string(H h, unsigned i, void *out, DWORD *n, bool wide) {
	Record *r = get(h, M_RECORD);
	if (!r) return E_HANDLE;
	char num[32];
	Field *f = i <= (unsigned)r->n ? &r->f[i] : NULL;
	const char *s = "";
	if (f && f->type == 2) s = f->str;
	else if (f && f->type == 1) { snprintf(num, sizeof num, "%lld", (long long)f->num); s = num; }
	else if (f && f->type > 2) return E_DATATYPE;
	return give(s, out, n, wide);
}
W(unsigned, MsiRecordGetStringA, H h, unsigned i, char *out, DWORD *n) { return record_string(h, i, out, n, false); }
W(unsigned, MsiRecordGetStringW, H h, unsigned i, wchar16 *out, DWORD *n) { return record_string(h, i, out, n, true); }
W(unsigned, MsiRecordDataSize, H h, unsigned i) {
	Field *f = field(h, i);
	if (!f || !f->type) return 0;
	if (f->type == 1) return 4;
	if (f->type == 2) return strlen(f->str);
	return f->type == 3 ? mst_size(f->stream) : f->size;
}
static void field_set(Field *f) { free(f->str); free(f->data); mst_close(f->stream); *f = (Field){0}; }
W(unsigned, MsiRecordSetInteger, H h, unsigned i, int v) {
	Field *f = field(h, i);
	if (!f) return E_PARAM;
	field_set(f);
	if (v != INT32_MIN) { f->type = 1; f->num = v; }
	return OK;
}
static unsigned record_set(H h, unsigned i, const void *s, bool wide) {
	Field *f = field(h, i);
	if (!f) return E_HANDLE;
	char *u = arg(s, wide);
	field_set(f);
	if (u && *u) { f->type = 2; f->str = u; } else free(u);
	return OK;
}
W(unsigned, MsiRecordSetStringA, H h, unsigned i, const char *s) { return record_set(h, i, s, false); }
W(unsigned, MsiRecordSetStringW, H h, unsigned i, const wchar16 *s) { return record_set(h, i, s, true); }
W(unsigned, MsiRecordClearData, H h) { Record *r = get(h, M_RECORD); if (!r) return E_HANDLE; record_clear(r); return OK; }
W(unsigned, MsiRecordReadStream, H h, unsigned i, char *out, DWORD *n) {
	Field *f = field(h, i);
	if (!f || !n || f->type < 3) return f && n ? E_DATATYPE : E_PARAM;
	uint64_t size = f->type == 3 ? mst_size(f->stream) : f->size;
	if (!out) { *n = size - f->at; return OK; }
	DWORD k = size - f->at < *n ? (DWORD)(size - f->at) : *n;
	if (f->type == 3) { if (mst_read(f->stream, f->at, out, k) != (int64_t)k) return E_FAILED; }
	else memcpy(out, f->data + f->at, k);
	f->at += k;
	*n = k;
	return OK;
}
static unsigned set_stream(H h, unsigned i, const void *path, bool wide) {
	Field *f = field(h, i);
	if (!f) return E_PARAM;
	if (!path) { f->at = 0; return OK; } // retour au debut
	char *u = arg(path, wide), lin[4096];
	win2lin(u, lin, sizeof lin);
	free(u);
	FILE *x = fopen(lin, "re");
	if (!x) return 2;
	field_set(f);
	uint8_t b[65536];
	for (size_t k; f->size < 256u << 20 && (k = fread(b, 1, sizeof b, x)) > 0;) {
		f->data = realloc(f->data, f->size + k);
		memcpy(f->data + f->size, b, k);
		f->size += k;
	}
	fclose(x);
	f->type = 4;
	return OK;
}
W(unsigned, MsiRecordSetStreamA, H h, unsigned i, const char *p) { return set_stream(h, i, p, false); }
W(unsigned, MsiRecordSetStreamW, H h, unsigned i, const wchar16 *p) { return set_stream(h, i, p, true); }

W(unsigned, MsiCloseHandle, H h) {
	pthread_mutex_lock(&hl);
	int type = 0;
	void *p = NULL;
	if (h && h <= (H)nall) { type = all[h - 1].type; p = all[h - 1].p; all[h - 1].type = 0; }
	pthread_mutex_unlock(&hl);
	if (!h) return OK;
	if (type == M_RECORD) record_free(p);
	else if (type == M_VIEW) view_free(p);
	else if (type == M_DB || type == M_SUMMARY || type == M_SESSION) db_unref(p);
	else return E_HANDLE;
	return OK;
}
W(unsigned, MsiCloseAllHandles, void) {
	unsigned n = 0;
	for (H h = 1; h <= (H)nall; h++) if (all[h - 1].type) { w_MsiCloseHandle(h); n++; }
	return n;
}

// --- bases et vues ---------------------------------------------------------------------------------------------------------
static unsigned open_database(const void *path, const void *persist, H *out, bool wide) {
	if (!path || !out) return E_PARAM;
	*out = 0;
	if ((uintptr_t)persist == 3 || (uintptr_t)persist == 4) return 110; // creer une base : non pris en charge
	char *u = arg(path, wide), lin[4096];
	win2lin(u, lin, sizeof lin);
	free(u);
	MsiDb *db = mdb_open(lin);
	if (!db) return access(lin, F_OK) ? 110 : E_INVALID_PACKAGE;
	Db *d = calloc(1, sizeof *d);
	d->db = db; d->owned = true; d->refs = 1;
	*out = add_handle(M_DB, d);
	return OK;
}
W(unsigned, MsiOpenDatabaseA, const char *p, const char *persist, H *out) { return open_database(p, persist, out, false); }
W(unsigned, MsiOpenDatabaseW, const wchar16 *p, const wchar16 *persist, H *out) { return open_database(p, persist, out, true); }
static Db *db_of(H h) {
	Db *d = get(h, M_DB);
	return d ? d : get(h, M_SESSION);
}
static unsigned open_view(H h, const void *sql, H *out, bool wide) {
	Db *d = get(h, M_DB);
	if (!d) return E_HANDLE;
	if (!sql || !out) return E_PARAM;
	*out = 0;
	View *v = calloc(1, sizeof *v);
	v->db = d;
	d->refs++;
	char *u = arg(sql, wide);
	bool ok = strlen(u) < 8192 && parse(v, u);
	if (!ok && getenv("PASSERELLE_DEBUG")) fprintf(stderr, "msi : requete refusee : %s\n", u);
	free(u);
	if (!ok) { view_free(v); return E_BAD_QUERY; }
	*out = add_handle(M_VIEW, v);
	return OK;
}
W(unsigned, MsiDatabaseOpenViewA, H db, const char *sql, H *out) { return open_view(db, sql, out, false); }
W(unsigned, MsiDatabaseOpenViewW, H db, const wchar16 *sql, H *out) { return open_view(db, sql, out, true); }
W(unsigned, MsiViewExecute, H h, H rec) {
	View *v = get(h, M_VIEW);
	if (!v) return E_HANDLE;
	Record *r = rec ? get(rec, M_RECORD) : NULL;
	return rec && !r ? E_HANDLE : execute(v, r);
}
W(unsigned, MsiViewFetch, H h, H *out) {
	View *v = get(h, M_VIEW);
	if (!out) return E_PARAM;
	*out = 0;
	if (!v) return E_HANDLE;
	Record *r = fetch(v);
	if (!r) return E_NOITEMS;
	*out = add_handle(M_RECORD, r);
	return OK;
}
W(unsigned, MsiViewClose, H h) { View *v = get(h, M_VIEW); if (!v) return E_HANDLE; v->next = v->nrows = 0; return OK; }
W(unsigned, MsiViewModify, H h, int mode, H rec) {
	View *v = get(h, M_VIEW);
	Record *r = get(rec, M_RECORD);
	if (!v || !r) return E_HANDLE;
	if (v->what != 's' || v->nt != 1) return E_FAILED;
	MsiTable *t = v->t[0];
	if (mode == 0) return OK; // relire : les enregistrements sont des copies
	if (mode == 6) {
		if (r->table != t || r->row < 0 || r->row >= t->nrows) return E_FAILED;
		mdb_row_delete(t, r->row);
		r->row = -1;
		v->db->dirty = true;
		return OK;
	}
	if (mode != 1 && mode != 2 && mode != 3 && mode != 4 && mode != 7) return E_FAILED;
	intptr_t cells[32];
	for (int c = 0; c < t->ncols; c++) cells[c] = msicol_text(t->cols[c].type) || msicol_binary(t->cols[c].type) ? 0 : MSI_NULL;
	int at = r->table == t && r->row >= 0 && r->row < t->nrows ? r->row : -1;
	if (at >= 0 && (mode == 2 || mode == 4)) memcpy(cells, t->v + (size_t)at * t->ncols, t->ncols * sizeof *cells);
	for (int i = 0; i < v->ncol && i < r->n; i++) {
		Field *f = &r->f[i + 1];
		bool ok;
		Cell c = {f->type == 0, f->type == 2, f->num, f->str ? f->str : ""};
		cells[v->col[i]] = cell_value(v, t, v->col[i], c, &ok);
		if (!ok) return E_DATATYPE;
	}
	int found = find_key(t, cells);
	if (mode == 2) {
		if (at < 0 || (found >= 0 && found != at)) return E_FAILED;
		memcpy(t->v + (size_t)at * t->ncols, cells, t->ncols * sizeof *cells);
	} else if (found >= 0) {
		if (mode == 1 || mode == 7) return E_FAILED;
		if (mode == 4) mdb_row_delete(t, found), mdb_row_insert(t, cells);
		else memcpy(t->v + (size_t)found * t->ncols, cells, t->ncols * sizeof *cells);
	} else mdb_row_insert(t, cells);
	if (mode != 7) v->db->dirty = true;
	return OK;
}
W(unsigned, MsiViewGetColumnInfo, H h, int what, H *out) {
	View *v = get(h, M_VIEW);
	if (!v || !out) return v ? E_PARAM : E_HANDLE;
	Record *r = record_new(v->ncol);
	for (int i = 0; i < v->ncol; i++) {
		MsiCol *c = &v->t[v->col_table[i]]->cols[v->col[i]];
		char t[16];
		if (what == 1) {
			char k = msicol_binary(c->type) ? 'v' : msicol_text(c->type) ? c->type & 0x200 ? 'l' : 's' : 'i';
			if (c->type & MSICOL_NULLABLE) k -= 32;
			snprintf(t, sizeof t, "%c%u", k, msicol_text(c->type) ? c->type & 0xff : msicol_binary(c->type) ? 0 : (c->type & 0xff) <= 2 ? 2 : 4);
		}
		r->f[i + 1] = (Field){.type = 2, .str = strdup(what == 1 ? t : c->name)};
	}
	*out = add_handle(M_RECORD, r);
	return OK;
}
W(unsigned, MsiDatabaseCommit, H h) {
	Db *d = get(h, M_DB);
	if (!d) return E_HANDLE;
	return d->dirty ? E_FAILED : OK; // l'ecriture d'un paquet n'est pas prise en charge
}
static unsigned persistent(H h, const void *name, bool wide) {
	Db *d = get(h, M_DB);
	if (!d || !name) return 3;
	char *u = arg(name, wide);
	unsigned r = mdb_table(d->db, u) ? 1 : 2;
	free(u);
	return r;
}
W(unsigned, MsiDatabaseIsTablePersistentA, H h, const char *n) { return persistent(h, n, false); }
W(unsigned, MsiDatabaseIsTablePersistentW, H h, const wchar16 *n) { return persistent(h, n, true); }
static unsigned primary_keys(H h, const void *name, H *out, bool wide) {
	Db *d = get(h, M_DB);
	if (!d || !name || !out) return d ? E_PARAM : E_HANDLE;
	char *u = arg(name, wide);
	MsiTable *t = mdb_table(d->db, u);
	free(u);
	if (!t) return E_INVALID_TABLE;
	int n = 0;
	for (int c = 0; c < t->ncols; c++) n += !!(t->cols[c].type & MSICOL_KEY);
	Record *r = record_new(n);
	r->f[0] = (Field){.type = 2, .str = strdup(t->name)};
	for (int c = 0, k = 1; c < t->ncols; c++) if (t->cols[c].type & MSICOL_KEY) r->f[k++] = (Field){.type = 2, .str = strdup(t->cols[c].name)};
	*out = add_handle(M_RECORD, r);
	return OK;
}
W(unsigned, MsiDatabaseGetPrimaryKeysA, H h, const char *n, H *out) { return primary_keys(h, n, out, false); }
W(unsigned, MsiDatabaseGetPrimaryKeysW, H h, const wchar16 *n, H *out) { return primary_keys(h, n, out, true); }

// --- resume ----------------------------------------------------------------------------------------------------------------
static unsigned summary_open(H h, const void *path, H *out, bool wide) {
	if (!out) return E_PARAM;
	Db *d;
	if (h) {
		d = db_of(h);
		if (!d) return E_HANDLE;
		d->refs++;
	} else {
		H x;
		unsigned r = open_database(path, NULL, &x, wide);
		if (r) return r;
		d = get(x, M_DB);
		pthread_mutex_lock(&hl);
		all[x - 1].type = 0;
		pthread_mutex_unlock(&hl);
	}
	*out = add_handle(M_SUMMARY, d);
	return OK;
}
W(unsigned, MsiGetSummaryInformationA, H h, const char *p, unsigned n, H *out) { return summary_open(h, p, out, false); }
W(unsigned, MsiGetSummaryInformationW, H h, const wchar16 *p, unsigned n, H *out) { return summary_open(h, p, out, true); }
static unsigned summary_get(H h, unsigned pid, unsigned *type, int *num, void *ft, void *out, DWORD *n, bool wide) {
	Db *d = get(h, M_SUMMARY);
	if (!d) return E_HANDLE;
	int32_t v = 0;
	const char *s = "";
	uint64_t t = 0;
	int k = mdb_summary(d->db, pid, &v, &s, &t);
	if (type) *type = k;
	if ((k == 2 || k == 3) && num) *num = v;
	if (k == 64 && ft) memcpy(ft, &t, 8);
	return k == 30 ? give(s, out, n, wide) : OK;
}
W(unsigned, MsiSummaryInfoGetPropertyA, H h, unsigned pid, unsigned *type, int *num, void *ft, char *out, DWORD *n) { return summary_get(h, pid, type, num, ft, out, n, false); }
W(unsigned, MsiSummaryInfoGetPropertyW, H h, unsigned pid, unsigned *type, int *num, void *ft, wchar16 *out, DWORD *n) { return summary_get(h, pid, type, num, ft, out, n, true); }
W(unsigned, MsiSummaryInfoGetPropertyCount, H h, unsigned *n) {
	Db *d = get(h, M_SUMMARY);
	if (!d || !n) return E_HANDLE;
	*n = 0;
	for (int pid = 1; pid < 20; pid++) { int32_t v; const char *s; uint64_t t; if (mdb_summary(d->db, pid, &v, &s, &t)) (*n)++; }
	return OK;
}

// --- session ---------------------------------------------------------------------------------------------------------------
static H session_handle(Msi *s) {
	Db *d = calloc(1, sizeof *d);
	d->db = s->db; d->session = s; d->refs = 1;
	return add_handle(M_SESSION, d);
}
unsigned long msidll_session_handle(Msi *s) { return session_handle(s); }
void msidll_release(unsigned long h) { w_MsiCloseHandle(h); }
static Msi *session(H h) { Db *d = get(h, M_SESSION); return d ? d->session : NULL; }

W(unsigned, MsiGetPropertyA, H h, const char *name, char *out, DWORD *n) {
	Msi *s = session(h);
	if (!s || !name) return s ? E_PARAM : E_HANDLE;
	return give(msi_prop(s, name), out, n, false);
}
W(unsigned, MsiGetPropertyW, H h, const wchar16 *name, wchar16 *out, DWORD *n) {
	Msi *s = session(h);
	if (!s || !name) return s ? E_PARAM : E_HANDLE;
	char *u = u8dup(name);
	unsigned r = give(msi_prop(s, u), out, n, true);
	free(u);
	return r;
}
static unsigned set_property(H h, const void *name, const void *value_, bool wide) {
	Msi *s = session(h);
	if (!s || !name) return s ? E_PARAM : E_HANDLE;
	char *k = arg(name, wide), *v = arg(value_, wide);
	msi_set_prop(s, k, v);
	free(k); free(v);
	return OK;
}
W(unsigned, MsiSetPropertyA, H h, const char *name, const char *v) { return set_property(h, name, v, false); }
W(unsigned, MsiSetPropertyW, H h, const wchar16 *name, const wchar16 *v) { return set_property(h, name, v, true); }
static int eval(H h, const void *text, bool wide) {
	Msi *s = session(h);
	if (!s) return 3;
	char *u = arg(text, wide);
	int r = msi_condition(s, u);
	free(u);
	return r;
}
W(int, MsiEvaluateConditionA, H h, const char *t) { return eval(h, t, false); }
W(int, MsiEvaluateConditionW, H h, const wchar16 *t) { return eval(h, t, true); }
static char *format_record(Msi *s, Record *r) {
	const char **f = calloc(r->n + 1, sizeof *f);
	char (*num)[24] = calloc(r->n + 1, sizeof *num);
	for (int i = 0; i <= r->n; i++) {
		if (r->f[i].type == 2) f[i] = r->f[i].str;
		else if (r->f[i].type == 1) { snprintf(num[i], 24, "%lld", (long long)r->f[i].num); f[i] = num[i]; }
	}
	char *out;
	if (f[0]) out = msi_format(s, f[0], f, r->n + 1, NULL);
	else { // sans modele : « 1: a 2: b »
		out = strdup("");
		for (int i = 1; i <= r->n; i++) { char *t; if (asprintf(&t, "%s%d: %s ", out, i, f[i] ? f[i] : "") < 0) break; free(out); out = t; }
	}
	free(f); free(num);
	return out;
}
static unsigned format(H h, H rec, void *out, DWORD *n, bool wide) {
	Record *r = get(rec, M_RECORD);
	if (!r) return E_HANDLE;
	Msi *s = session(h);
	Msi none = {0};
	char *t = format_record(s ? s : &none, r);
	unsigned e = give(t, out, n, wide);
	free(t);
	return e;
}
W(unsigned, MsiFormatRecordA, H h, H rec, char *out, DWORD *n) { return format(h, rec, out, n, false); }
W(unsigned, MsiFormatRecordW, H h, H rec, wchar16 *out, DWORD *n) { return format(h, rec, out, n, true); }
W(int, MsiProcessMessage, H h, int type, H rec) {
	Msi *s = session(h);
	Record *r = get(rec, M_RECORD);
	if (!s || !r) return -1;
	unsigned kind = (uint32_t)type >> 24;
	if (kind == 0x0a) return 1; // progression
	char *t = format_record(s, r);
	if (s->log) { fprintf(s->log, "%s\n", t); fflush(s->log); }
	if (kind <= 2 && s->ui >= 3) msi_message(s, type, t);
	else if (getenv("PASSERELLE_DEBUG")) fprintf(stderr, "msi : message : %s\n", t);
	free(t);
	return 1;
}
W(H, MsiGetActiveDatabase, H h) {
	Msi *s = session(h);
	if (!s || s->deferred) return 0;
	Db *d = calloc(1, sizeof *d);
	d->db = s->db; d->refs = 1;
	return add_handle(M_DB, d);
}
W(BOOL, MsiGetMode, H h, int mode) {
	Msi *s = session(h);
	if (!s) return 0;
	if (mode >= 16 && mode <= 18) return s->runmode == mode;
	if (mode == 0) return s->admin;
	if (mode == 2) return *msi_prop(s, "Installed") != 0;
	if (mode == 3) return s->tx != NULL;
	if (mode == 4) return s->log != NULL;
	if (mode == 8) return 1; // des cabinets
	return 0;
}
W(unsigned, MsiSetMode, H h, int mode, BOOL on) { return session(h) ? (mode == 6 || mode == 7 ? OK : 5) : E_HANDLE; }
W(uint16_t, MsiGetLanguage, H h) { Msi *s = session(h); return s ? atoi(msi_prop(s, "ProductLanguage")) : 0; }
static unsigned target_path(H h, const void *dir, void *out, DWORD *n, bool wide, bool source) {
	Msi *s = session(h);
	if (!s || !dir) return s ? E_PARAM : E_HANDLE;
	char *u = arg(dir, wide);
	const char *v = source ? msi_prop(s, "SourceDir") : s->costed ? msi_target_of(s, u) : "";
	unsigned r = *v ? give(v, out, n, wide) : 267;
	free(u);
	return r;
}
W(unsigned, MsiGetTargetPathA, H h, const char *d, char *out, DWORD *n) { return target_path(h, d, out, n, false, false); }
W(unsigned, MsiGetTargetPathW, H h, const wchar16 *d, wchar16 *out, DWORD *n) { return target_path(h, d, out, n, true, false); }
W(unsigned, MsiGetSourcePathA, H h, const char *d, char *out, DWORD *n) { return target_path(h, d, out, n, false, true); }
W(unsigned, MsiGetSourcePathW, H h, const wchar16 *d, wchar16 *out, DWORD *n) { return target_path(h, d, out, n, true, true); }
static unsigned set_target(H h, const void *dir, const void *path, bool wide) {
	Msi *s = session(h);
	if (!s || !dir || !path) return s ? E_PARAM : E_HANDLE;
	char *d = arg(dir, wide), *p = arg(path, wide);
	msi_set_target(s, d, p);
	free(d); free(p);
	return OK;
}
W(unsigned, MsiSetTargetPathA, H h, const char *d, const char *p) { return set_target(h, d, p, false); }
W(unsigned, MsiSetTargetPathW, H h, const wchar16 *d, const wchar16 *p) { return set_target(h, d, p, true); }
// Fonctionnalites et composants : etats de Windows (-1 inconnu, 2 absent, 3 local).
static unsigned state(H h, const void *name, int *installed, int *action, bool wide, bool component, const int *set) {
	Msi *s = session(h);
	if (!s || !name) return s ? E_PARAM : E_HANDLE;
	if (!s->costed) return E_FAILED;
	char *u = arg(name, wide);
	unsigned r = component ? 1607 : 1606;
	for (int i = 0; i < (component ? s->ncomp : s->nfeat); i++) {
		if (strcmp(component ? s->comp[i].name : s->feat[i].name, u)) continue;
		bool *was = component ? &s->comp[i].was : &s->feat[i].was, *on = component ? &s->comp[i].on : &s->feat[i].on;
		if (set) {
			*on = *set == 3 || *set == 4;
			if (component) s->comp[i].off = !*on && *was;
		} else {
			if (installed) *installed = *was ? 3 : 2;
			if (action) *action = *on ? 3 : *was ? 2 : -1;
		}
		r = OK;
	}
	free(u);
	return r;
}
W(unsigned, MsiGetFeatureStateA, H h, const char *n, int *i, int *a) { return state(h, n, i, a, false, false, NULL); }
W(unsigned, MsiGetFeatureStateW, H h, const wchar16 *n, int *i, int *a) { return state(h, n, i, a, true, false, NULL); }
W(unsigned, MsiSetFeatureStateA, H h, const char *n, int v) { return state(h, n, NULL, NULL, false, false, &v); }
W(unsigned, MsiSetFeatureStateW, H h, const wchar16 *n, int v) { return state(h, n, NULL, NULL, true, false, &v); }
W(unsigned, MsiGetComponentStateA, H h, const char *n, int *i, int *a) { return state(h, n, i, a, false, true, NULL); }
W(unsigned, MsiGetComponentStateW, H h, const wchar16 *n, int *i, int *a) { return state(h, n, i, a, true, true, NULL); }
W(unsigned, MsiSetComponentStateA, H h, const char *n, int v) { return state(h, n, NULL, NULL, false, true, &v); }
W(unsigned, MsiSetComponentStateW, H h, const wchar16 *n, int v) { return state(h, n, NULL, NULL, true, true, &v); }
static unsigned do_action(H h, const void *name, bool wide) {
	Msi *s = session(h);
	if (!s || !name) return s ? E_PARAM : E_HANDLE;
	char *u = arg(name, wide);
	unsigned r = msi_do_action(s, u);
	free(u);
	return r == 2726 ? 1626 : r;
}
W(unsigned, MsiDoActionA, H h, const char *n) { return do_action(h, n, false); }
W(unsigned, MsiDoActionW, H h, const wchar16 *n) { return do_action(h, n, true); }

static unsigned open_package(const char *lin, H *out) {
	int err = 0;
	Msi *s = msi_open_session(lin, "", 2, &err);
	if (!s) return err ? err : E_INVALID_PACKAGE;
	s->is_client = true;
	H h = session_handle(s);
	((Db *)get(h, M_SESSION))->owned = true;
	*out = h;
	return OK;
}
static unsigned package(const void *path, H *out, bool wide) {
	if (!path || !out) return E_PARAM;
	*out = 0;
	char *u = arg(path, wide), lin[4096];
	if (*u == '#') { // « #123 » : une base deja ouverte
		Db *d = get(atoi(u + 1), M_DB);
		free(u);
		if (!d) return E_HANDLE;
		MsiTable *t = mdb_table(d->db, "Property");
		return t ? E_FAILED : E_INVALID_PACKAGE;
	}
	win2lin(u, lin, sizeof lin);
	free(u);
	return open_package(lin, out);
}
W(unsigned, MsiOpenPackageA, const char *p, H *out) { return package(p, out, false); }
W(unsigned, MsiOpenPackageW, const wchar16 *p, H *out) { return package(p, out, true); }
W(unsigned, MsiOpenPackageExA, const char *p, DWORD o, H *out) { return package(p, out, false); }
W(unsigned, MsiOpenPackageExW, const wchar16 *p, DWORD o, H *out) { return package(p, out, true); }
static unsigned open_product(const void *code, H *out, bool wide) {
	if (!code || !out) return E_PARAM;
	char *u = arg(code, wide), lin[4096];
	bool ok = msi_cached_package(u, lin, sizeof lin);
	free(u);
	return ok ? open_package(lin, out) : E_UNKNOWN_PRODUCT;
}
W(unsigned, MsiOpenProductA, const char *c, H *out) { return open_product(c, out, false); }
W(unsigned, MsiOpenProductW, const wchar16 *c, H *out) { return open_product(c, out, true); }

// --- produits installes -----------------------------------------------------------------------------------------------------
static char *product_value(const char *code, const char *name) {
	if (strchr(code, '\\') || strlen(code) > 60) return NULL;
	char k[300];
	snprintf(k, sizeof k, MSI_DATA "\\Products\\%s", code);
	return msi_reg_str(2, k, name, 0x100);
}
static bool installed(const char *code) {
	char *p = product_value(code, "LocalPackage");
	free(p);
	return p != NULL;
}
static unsigned product_info(const void *code, const void *prop, void *out, DWORD *n, bool wide) {
	if (!code || !prop || (out && !n)) return E_PARAM;
	char *c = arg(code, wide), *p = arg(prop, wide);
	unsigned r = E_UNKNOWN_PRODUCT;
	static const char *const map[][2] = {{"InstalledProductName", "ProductName"}, {"ProductName", "ProductName"}, {"VersionString", "ProductVersion"}, {"Publisher", "Manufacturer"}, {"InstallLocation", "InstallLocation"},
		{"InstallSource", "InstallSource"}, {"LocalPackage", "LocalPackage"}, {"PackageCode", "PackageCode"}, {"PackageName", "PackageName"}, {"Language", "Language"}};
	if (installed(c)) {
		r = E_UNKNOWN_PROPERTY;
		for (size_t i = 0; i < sizeof map / sizeof *map; i++) if (!strcmp(p, map[i][0])) {
			char *v = product_value(c, map[i][1]);
			r = give(v ? v : "", out, n, wide);
			free(v);
		}
		if (!strcmp(p, "State")) r = give("5", out, n, wide);
		if (!strcmp(p, "AssignmentType")) { char *v = product_value(c, "AllUsers"); r = give(v && *v ? "1" : "0", out, n, wide); free(v); }
		if (!strcmp(p, "Version")) {
			char *v = product_value(c, "ProductVersion"), t[16];
			unsigned a = 0, b = 0, d = 0;
			if (v) sscanf(v, "%u.%u.%u", &a, &b, &d);
			snprintf(t, sizeof t, "%u", (a & 255) << 24 | (b & 255) << 16 | (d & 0xffff));
			r = give(t, out, n, wide);
			free(v);
		}
	}
	free(c); free(p);
	return r;
}
W(unsigned, MsiGetProductInfoA, const char *c, const char *p, char *out, DWORD *n) { return product_info(c, p, out, n, false); }
W(unsigned, MsiGetProductInfoW, const wchar16 *c, const wchar16 *p, wchar16 *out, DWORD *n) { return product_info(c, p, out, n, true); }
W(unsigned, MsiGetProductInfoExA, const char *c, const char *sid, int ctx, const char *p, char *out, DWORD *n) { return product_info(c, p, out, n, false); }
W(unsigned, MsiGetProductInfoExW, const wchar16 *c, const wchar16 *sid, int ctx, const wchar16 *p, wchar16 *out, DWORD *n) { return product_info(c, p, out, n, true); }
static unsigned enum_products(unsigned index, const char *upgrade, void *out, bool wide) {
	if (!out) return E_PARAM;
	char code[64];
	unsigned found = 0;
	for (int k = 0; msi_reg_subkey(2, MSI_DATA "\\Products", k, 0x100, code, sizeof code); k++) {
		if (!installed(code)) continue;
		if (upgrade) {
			char *u = product_value(code, "UpgradeCode");
			bool same = u && !strcasecmp(u, upgrade);
			free(u);
			if (!same) continue;
		}
		if (found++ == index) { DWORD n = 39; return give(code, out, &n, wide); }
	}
	return E_NOITEMS;
}
W(unsigned, MsiEnumProductsA, unsigned i, char *out) { return enum_products(i, NULL, out, false); }
W(unsigned, MsiEnumProductsW, unsigned i, wchar16 *out) { return enum_products(i, NULL, out, true); }
W(unsigned, MsiEnumProductsExA, const char *code, const char *sid, unsigned ctx, unsigned i, char *out, int *context, char *osid, DWORD *n) {
	if (context) *context = 4;
	if (n) { if (osid && *n) *osid = 0; *n = 0; }
	return enum_products(i, NULL, out, false);
}
W(unsigned, MsiEnumProductsExW, const wchar16 *code, const wchar16 *sid, unsigned ctx, unsigned i, wchar16 *out, int *context, wchar16 *osid, DWORD *n) {
	if (context) *context = 4;
	if (n) { if (osid && *n) *osid = 0; *n = 0; }
	return enum_products(i, NULL, out, true);
}
static unsigned related(const void *upgrade, unsigned index, void *out, bool wide) {
	if (!upgrade) return E_PARAM;
	char *u = arg(upgrade, wide);
	unsigned r = enum_products(index, u, out, wide);
	free(u);
	return r;
}
W(unsigned, MsiEnumRelatedProductsA, const char *u, DWORD res, unsigned i, char *out) { return related(u, i, out, false); }
W(unsigned, MsiEnumRelatedProductsW, const wchar16 *u, DWORD res, unsigned i, wchar16 *out) { return related(u, i, out, true); }
static int product_state(const void *a, bool wide) {
	char *c = arg(a, wide);
	int r = !c ? -2 : installed(c) ? 5 : -1;
	free(c);
	return r;
}
W(int, MsiQueryProductStateA, const char *p) { return product_state(p, false); }
W(int, MsiQueryProductStateW, const wchar16 *p) { return product_state(p, true); }
static int component_path(const char *product, const char *comp, void *out, DWORD *n, bool wide) {
	if (!comp || strchr(comp, '\\') || strlen(comp) > 60) return -2;
	char k[300], name[64];
	snprintf(k, sizeof k, MSI_DATA "\\Components\\%s", comp);
	char *v = NULL;
	if (product) v = msi_reg_str(2, k, product, 0x100);
	else {
		for (int i = 0; !v && i < 1; i++) {
			char code[64];
			for (int j = 0; !v && msi_reg_subkey(2, MSI_DATA "\\Products", j, 0x100, code, sizeof code); j++) v = msi_reg_str(2, k, code, 0x100);
		}
		(void)name;
	}
	if (!v) return product && !installed(product) ? -1 : -1;
	// chemin d'un fichier ou d'un dossier, ou « 02:\cle\valeur »
	bool there = true;
	if (v[0] && v[1] == ':') { char lin[4096]; win2lin(v, lin, sizeof lin); there = !access(lin, F_OK); }
	int state = there ? 3 : 2;
	if (n && give(v, out, n, wide) == E_MORE) state = -3;
	free(v);
	return state;
}
static int component_(const void *product, const void *comp, void *out, DWORD *n, bool wide) {
	char *p = arg(product, wide), *c = arg(comp, wide);
	int r = component_path(p, c, out, n, wide);
	free(p); free(c);
	return r;
}
W(int, MsiGetComponentPathA, const char *p, const char *c, char *out, DWORD *n) { return p ? component_(p, c, out, n, false) : -2; }
W(int, MsiGetComponentPathW, const wchar16 *p, const wchar16 *c, wchar16 *out, DWORD *n) { return p ? component_(p, c, out, n, true) : -2; }
W(int, MsiLocateComponentA, const char *c, char *out, DWORD *n) { return component_(NULL, c, out, n, false); }
W(int, MsiLocateComponentW, const wchar16 *c, wchar16 *out, DWORD *n) { return component_(NULL, c, out, n, true); }
static int feature_state(const void *product, const void *feature, bool wide) {
	if (!product || !feature) return -2;
	char *p = arg(product, wide), *f = arg(feature, wide), *list = product_value(p, "Features");
	int r = -1;
	if (list) {
		r = 2;
		size_t n = strlen(f);
		for (const char *c = list; *c;) { size_t l = strcspn(c, ","); if (l == n && !memcmp(c, f, n)) r = 3; c += l + (c[l] != 0); }
	}
	free(p); free(f); free(list);
	return r;
}
W(int, MsiQueryFeatureStateA, const char *p, const char *f) { return feature_state(p, f, false); }
W(int, MsiQueryFeatureStateW, const wchar16 *p, const wchar16 *f) { return feature_state(p, f, true); }
static unsigned enum_features(const void *product, unsigned index, void *feature, void *parent, bool wide) {
	if (!product || !feature) return E_PARAM;
	char *p = arg(product, wide), *list = product_value(p, "Features");
	unsigned r = list ? E_NOITEMS : E_UNKNOWN_PRODUCT, k = 0;
	for (const char *c = list ? list : ""; *c;) {
		size_t l = strcspn(c, ",");
		if (k++ == index) {
			char name[64];
			snprintf(name, sizeof name, "%.*s", (int)l, c);
			DWORD n = 39;
			give(name, feature, &n, wide);
			n = 39;
			if (parent) give("", parent, &n, wide);
			r = OK;
		}
		c += l + (c[l] != 0);
	}
	free(p); free(list);
	return r;
}
W(unsigned, MsiEnumFeaturesA, const char *p, unsigned i, char *f, char *parent) { return enum_features(p, i, f, parent, false); }
W(unsigned, MsiEnumFeaturesW, const wchar16 *p, unsigned i, wchar16 *f, wchar16 *parent) { return enum_features(p, i, f, parent, true); }
static unsigned enum_components(unsigned index, void *out, bool wide) {
	char id[64];
	if (!out) return E_PARAM;
	if (!msi_reg_subkey(2, MSI_DATA "\\Components", index, 0x100, id, sizeof id)) return E_NOITEMS;
	DWORD n = 39;
	return give(id, out, &n, wide);
}
W(unsigned, MsiEnumComponentsA, unsigned i, char *out) { return enum_components(i, out, false); }
W(unsigned, MsiEnumComponentsW, unsigned i, wchar16 *out) { return enum_components(i, out, true); }

// --- installation ------------------------------------------------------------------------------------------------------------
static int ui_level = 3;
W(int, MsiSetInternalUI, int level, void *hwnd) {
	int old = ui_level, v = level & 7;
	if (v) ui_level = v == 1 ? 3 : v;
	return old;
}
W(void *, MsiSetExternalUIA, void *handler, DWORD filter, void *ctx) { return NULL; }
W(void *, MsiSetExternalUIW, void *handler, DWORD filter, void *ctx) { return NULL; }
static unsigned enable_log(DWORD mode, const void *file, bool wide) {
	static char *path;
	free(path);
	path = mode ? arg(file, wide) : NULL;
	msi_set_log(path);
	return OK;
}
W(unsigned, MsiEnableLogA, DWORD mode, const char *f, DWORD attrs) { return enable_log(mode, f, false); }
W(unsigned, MsiEnableLogW, DWORD mode, const wchar16 *f, DWORD attrs) { return enable_log(mode, f, true); }
// Dans ce programme si la taille convient ; sinon par msiexec, qui prend la bonne passerelle.
static unsigned install(const char *what, const char *props, int mode) {
	char lin[4096];
	if (*what == '{') { if (!msi_cached_package(what, lin, sizeof lin)) return E_UNKNOWN_PRODUCT; }
	else win2lin(what, lin, sizeof lin);
	int bits = msi_package_bits(lin);
	if (bits && bits != (int)sizeof(void *) * 8) {
		char *cmd;
		if (asprintf(&cmd, "msiexec /%c \"%s\" /%s %s", mode == 'f' ? 'f' : mode == 'x' ? 'x' : 'i', what, ui_level <= 2 ? "qn" : "qb", props ? props : "") < 0) return E_FAILED;
		HANDLE p = spawn_line(NULL, cmd, NULL, -1, -1);
		free(cmd);
		if (!p) return 1601;
		w_WaitForSingleObject(p, ~0u);
		DWORD code = 1603;
		w_GetExitCodeProcess(p, &code);
		w_CloseHandle(p);
		return code;
	}
	return msi_install(what, props, ui_level > 3 ? 3 : ui_level, mode);
}
static unsigned install_product(const void *package_, const void *line, bool wide) {
	if (!package_) return E_PARAM;
	char *p = arg(package_, wide), *l = arg(line, wide);
	int mode = 'i';
	if (l && strcasestr(l, "ACTION=ADMIN")) mode = 'a';
	else if (l && strcasestr(l, "REMOVE=ALL")) mode = 'x';
	unsigned r = install(p, l, mode);
	free(p); free(l);
	return r;
}
W(unsigned, MsiInstallProductA, const char *p, const char *l) { return install_product(p, l, false); }
W(unsigned, MsiInstallProductW, const wchar16 *p, const wchar16 *l) { return install_product(p, l, true); }
static unsigned configure(const void *code, int state_, const void *line, bool wide) {
	if (!code) return E_PARAM;
	char *c = arg(code, wide), *l = arg(line, wide);
	unsigned r = !installed(c) ? E_UNKNOWN_PRODUCT : install(c, l, state_ == 2 ? 'x' : 'i');
	free(c); free(l);
	return r;
}
W(unsigned, MsiConfigureProductA, const char *c, int level, int state_) { return configure(c, state_, NULL, false); }
W(unsigned, MsiConfigureProductW, const wchar16 *c, int level, int state_) { return configure(c, state_, NULL, true); }
W(unsigned, MsiConfigureProductExA, const char *c, int level, int state_, const char *l) { return configure(c, state_, l, false); }
W(unsigned, MsiConfigureProductExW, const wchar16 *c, int level, int state_, const wchar16 *l) { return configure(c, state_, l, true); }
static unsigned reinstall(const void *code, bool wide) {
	char *c = arg(code, wide);
	unsigned r = !c || !installed(c) ? E_UNKNOWN_PRODUCT : install(c, "REINSTALL=ALL", 'f');
	free(c);
	return r;
}
W(unsigned, MsiReinstallProductA, const char *c, DWORD mode) { return reinstall(c, false); }
W(unsigned, MsiReinstallProductW, const wchar16 *c, DWORD mode) { return reinstall(c, true); }
static unsigned verify(const void *path, bool wide) {
	H h;
	unsigned r = open_database(path, NULL, &h, wide);
	if (!r) w_MsiCloseHandle(h);
	return r;
}
W(unsigned, MsiVerifyPackageA, const char *p) { return verify(p, false); }
W(unsigned, MsiVerifyPackageW, const wchar16 *p) { return verify(p, true); }

// Numeros d'export de msi.dll (bibliotheque d'import msi.lib du SDK) : les programmes lies avec Visual C++ s'en servent.
#define ORD(n, f) ALIAS_AS("msi#" #n, w_##f)
ORD(7, MsiCloseAllHandles) ORD(8, MsiCloseHandle) ORD(15, MsiConfigureProductA) ORD(16, MsiConfigureProductW) ORD(17, MsiCreateRecord) ORD(20, MsiDatabaseCommit)
ORD(25, MsiDatabaseGetPrimaryKeysA) ORD(26, MsiDatabaseGetPrimaryKeysW) ORD(31, MsiDatabaseOpenViewA) ORD(32, MsiDatabaseOpenViewW) ORD(33, MsiDoActionA) ORD(34, MsiDoActionW)
ORD(42, MsiEnumFeaturesA) ORD(43, MsiEnumFeaturesW) ORD(40, MsiEnumComponentsA) ORD(41, MsiEnumComponentsW) ORD(44, MsiEnumProductsA) ORD(45, MsiEnumProductsW) ORD(46, MsiEvaluateConditionA) ORD(47, MsiEvaluateConditionW)
ORD(49, MsiGetActiveDatabase) ORD(50, MsiGetComponentStateA) ORD(51, MsiGetComponentStateW) ORD(57, MsiGetFeatureStateA) ORD(58, MsiGetFeatureStateW) ORD(63, MsiGetLanguage) ORD(64, MsiGetMode)
ORD(67, MsiGetProductInfoA) ORD(70, MsiGetProductInfoW) ORD(73, MsiGetPropertyA) ORD(74, MsiGetPropertyW) ORD(75, MsiGetSourcePathA) ORD(76, MsiGetSourcePathW) ORD(77, MsiGetSummaryInformationA) ORD(78, MsiGetSummaryInformationW)
ORD(79, MsiGetTargetPathA) ORD(80, MsiGetTargetPathW) ORD(87, MsiInstallProductA) ORD(88, MsiInstallProductW) ORD(89, MsiLocateComponentA) ORD(90, MsiLocateComponentW) ORD(91, MsiOpenDatabaseA) ORD(92, MsiOpenDatabaseW)
ORD(93, MsiOpenPackageA) ORD(94, MsiOpenPackageW) ORD(95, MsiOpenProductA) ORD(96, MsiOpenProductW) ORD(103, MsiProcessMessage) ORD(110, MsiQueryFeatureStateA) ORD(111, MsiQueryFeatureStateW) ORD(112, MsiQueryProductStateA) ORD(113, MsiQueryProductStateW)
ORD(114, MsiRecordDataSize) ORD(115, MsiRecordGetFieldCount) ORD(116, MsiRecordGetInteger) ORD(117, MsiRecordGetStringA) ORD(118, MsiRecordGetStringW) ORD(119, MsiRecordIsNull) ORD(120, MsiRecordReadStream) ORD(121, MsiRecordSetInteger)
ORD(122, MsiRecordSetStreamA) ORD(123, MsiRecordSetStreamW) ORD(124, MsiRecordSetStringA) ORD(125, MsiRecordSetStringW) ORD(130, MsiReinstallProductA) ORD(131, MsiReinstallProductW) ORD(134, MsiSetComponentStateA) ORD(135, MsiSetComponentStateW)
ORD(136, MsiSetExternalUIA) ORD(137, MsiSetExternalUIW) ORD(138, MsiSetFeatureStateA) ORD(139, MsiSetFeatureStateW) ORD(141, MsiSetInternalUI) ORD(143, MsiSetMode) ORD(144, MsiSetPropertyA) ORD(145, MsiSetPropertyW) ORD(146, MsiSetTargetPathA) ORD(147, MsiSetTargetPathW)
ORD(148, MsiSummaryInfoGetPropertyA) ORD(149, MsiSummaryInfoGetPropertyCount) ORD(150, MsiSummaryInfoGetPropertyW) ORD(156, MsiVerifyPackageA) ORD(157, MsiVerifyPackageW) ORD(158, MsiViewClose) ORD(159, MsiViewExecute) ORD(160, MsiViewFetch)
ORD(163, MsiViewModify) ORD(164, MsiDatabaseIsTablePersistentA) ORD(165, MsiDatabaseIsTablePersistentW) ORD(166, MsiViewGetColumnInfo) ORD(167, MsiRecordClearData) ORD(168, MsiEnableLogA) ORD(169, MsiEnableLogW)
ORD(170, MsiFormatRecordA) ORD(171, MsiFormatRecordW) ORD(172, MsiGetComponentPathA) ORD(173, MsiGetComponentPathW) ORD(189, MsiConfigureProductExA) ORD(190, MsiConfigureProductExW) ORD(204, MsiEnumRelatedProductsA) ORD(205, MsiEnumRelatedProductsW)
ORD(231, MsiOpenPackageExA) ORD(232, MsiOpenPackageExW) ORD(245, MsiEnumProductsExA) ORD(246, MsiEnumProductsExW) ORD(247, MsiGetProductInfoExA) ORD(248, MsiGetProductInfoExW)
