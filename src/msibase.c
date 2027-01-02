// Lecture d'un paquet MSI : fichier compose (MS-CFB) projete en memoire, reserve de chaines, tables rangees
// par colonnes. Le fichier vient d'Internet : chaque numero de secteur, taille et indice est controle.
#include "msibase.h"

static uint16_t r16(const uint8_t *p) { return p[0] | p[1] << 8; }
static uint32_t r32(const uint8_t *p) { return r16(p) | (uint32_t)r16(p + 2) << 16; }

typedef struct { char *name; uint32_t start; uint64_t size; } Ent;
struct MsiDb {
	const uint8_t *f;
	size_t n;
	uint32_t shift, *fat, nfat, *mini, nmini, cutoff;
	uint32_t *root; // secteurs du mini-flux
	uint32_t nroot;
	Ent *ent;
	int nent;
	char **str;
	uint32_t nstr;
	bool wide_ref; // references de chaines sur 3 octets
	int codepage;
	MsiTable *tables;
	char **extra;
	int nextra;
};
struct MsiStream { MsiDb *db; uint32_t *sec, nsec, unit; uint64_t size; bool mini; };

static const uint8_t *sector(const MsiDb *db, uint32_t i) {
	uint64_t at = ((uint64_t)i + 1) << db->shift;
	return at + (1u << db->shift) <= db->n ? db->f + at : NULL;
}
// Numeros des secteurs d'une chaine ; max : nombre attendu, ou borne.
static uint32_t *chain(const uint32_t *fat, uint32_t nfat, uint32_t start, uint32_t max, uint32_t *count) {
	uint32_t *out = NULL, n = 0, room = 0;
	for (uint32_t s = start; s < nfat && n < max; s = fat[s]) {
		if (n == room) out = realloc(out, (room = room * 2 + 16) * sizeof *out);
		out[n++] = s;
	}
	*count = n;
	return out ? out : malloc(4);
}
static uint32_t *table32(MsiDb *db, const uint32_t *sec, uint32_t n, uint32_t *count) { // secteurs lus comme entiers
	uint32_t per = (1u << db->shift) / 4, *out = malloc(((size_t)n * per + 1) * 4), k = 0;
	for (uint32_t i = 0; i < n; i++) {
		const uint8_t *p = sector(db, sec[i]);
		if (!p) break;
		for (uint32_t j = 0; j < per; j++) out[k++] = r32(p + 4 * j);
	}
	*count = k;
	return out;
}

MsiStream *mdb_stream(MsiDb *db, const char *name) {
	int i = 0;
	while (i < db->nent && strcmp(db->ent[i].name, name)) i++;
	if (i == db->nent) return NULL;
	Ent *e = &db->ent[i];
	MsiStream *s = calloc(1, sizeof *s);
	s->db = db; s->size = e->size;
	s->mini = e->size < db->cutoff;
	s->unit = s->mini ? 64 : 1u << db->shift;
	uint64_t need = (e->size + s->unit - 1) / s->unit;
	if (need > db->n / 64 + 1) { free(s); return NULL; }
	s->sec = chain(s->mini ? db->mini : db->fat, s->mini ? db->nmini : db->nfat, e->start, need, &s->nsec);
	if (s->nsec < need) { mst_close(s); return NULL; }
	return s;
}
uint64_t mst_size(const MsiStream *s) { return s->size; }
int64_t mst_read(MsiStream *s, uint64_t off, void *b, uint32_t n) {
	if (off >= s->size) return 0;
	if (n > s->size - off) n = s->size - off;
	uint32_t done = 0;
	while (done < n) {
		uint64_t at = off + done;
		uint32_t i = at / s->unit, o = at % s->unit, k = s->unit - o;
		if (k > n - done) k = n - done;
		const uint8_t *p = NULL;
		if (!s->mini) p = sector(s->db, s->sec[i]);
		else {
			uint64_t m = (uint64_t)s->sec[i] * 64;
			uint32_t big = m >> s->db->shift;
			if (big < s->db->nroot && (p = sector(s->db, s->db->root[big]))) p += m & ((1u << s->db->shift) - 1);
		}
		if (!p) return -1;
		memcpy((char *)b + done, p + o, k);
		done += k;
	}
	return done;
}
void mst_close(MsiStream *s) { if (s) { free(s->sec); free(s); } }
static uint8_t *stream_all(MsiDb *db, const char *name, size_t *n) {
	MsiStream *s = mdb_stream(db, name);
	*n = 0;
	if (!s || s->size > 64u << 20) { mst_close(s); return NULL; }
	uint8_t *b = malloc(s->size + 1);
	if (mst_read(s, 0, b, s->size) != (int64_t)s->size) { free(b); b = NULL; } else *n = s->size;
	mst_close(s);
	return b;
}

// Les noms des flux d'un MSI tassent deux caracteres dans un : on les remet en clair, « ! » devant les tables.
static void entry_name(const uint8_t *e, int len, char *out) {
	static const char a[] = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz._";
	int o = 0;
	for (int i = 0; i + 1 < len; i += 2) {
		uint32_t c = r16(e + i);
		if (c >= 0x3800 && c < 0x4800) { c -= 0x3800; out[o++] = a[c & 63]; out[o++] = a[c >> 6]; }
		else if (c >= 0x4800 && c < 0x4840) out[o++] = a[c - 0x4800];
		else if (c == 0x4840) out[o++] = '!';
		else if (c < 0x80) out[o++] = c;
		else if (c < 0x800) { out[o++] = 0xc0 | c >> 6; out[o++] = 0x80 | (c & 63); }
		else { out[o++] = 0xe0 | c >> 12; out[o++] = 0x80 | (c >> 6 & 63); out[o++] = 0x80 | (c & 63); }
	}
	out[o] = 0;
}
static bool directory(MsiDb *db, uint32_t first) {
	uint32_t nsec, *sec = chain(db->fat, db->nfat, first, db->n >> db->shift, &nsec);
	uint32_t per = (1u << db->shift) / 128;
	uint64_t total = (uint64_t)nsec * per;
	if (!nsec || total > 1u << 20) { free(sec); return false; }
	#define ENTRY(i) (sector(db, sec[(i) / per]) ? sector(db, sec[(i) / per]) + (i) % per * 128 : NULL)
	const uint8_t *root = ENTRY(0);
	if (!root) { free(sec); return false; }
	db->root = chain(db->fat, db->nfat, r32(root + 116), db->n >> db->shift, &db->nroot);
	// les enfants de la racine forment un arbre ; une pile et des marques evitent cycles et profondeur
	uint8_t *seen = calloc(total, 1);
	uint32_t *stack = malloc((total * 2 + 2) * 4), top = 0;
	stack[top++] = r32(root + 76);
	db->ent = calloc(total, sizeof *db->ent);
	while (top) {
		uint32_t i = stack[--top];
		if (i >= total || seen[i]) continue;
		seen[i] = 1;
		const uint8_t *e = ENTRY(i);
		if (!e) continue;
		stack[top++] = r32(e + 68);
		stack[top++] = r32(e + 72);
		int len = r16(e + 64);
		if (e[66] != 2 || len < 2 || len > 64) continue;
		char name[200];
		entry_name(e, len - 2, name);
		db->ent[db->nent++] = (Ent){strdup(name), r32(e + 116), r32(e + 120)};
	}
	free(seen); free(stack); free(sec);
	return true;
	#undef ENTRY
}
static bool container(MsiDb *db) {
	const uint8_t *h = db->f;
	static const uint8_t magic[8] = {0xd0, 0xcf, 0x11, 0xe0, 0xa1, 0xb1, 0x1a, 0xe1};
	if (db->n < 512 || memcmp(h, magic, 8)) return false;
	db->shift = r16(h + 30);
	db->cutoff = r32(h + 56);
	if ((db->shift != 9 && db->shift != 12) || r16(h + 32) != 6 || db->cutoff != 4096) return false;
	uint32_t nfs = r32(h + 44), max = (db->n >> db->shift) + 1;
	if (!nfs || nfs > max) return false;
	uint32_t *fs = malloc(((size_t)nfs + 1) * 4), k = 0;
	for (int i = 0; i < 109 && k < nfs; i++) fs[k++] = r32(h + 76 + 4 * i);
	uint32_t per = (1u << db->shift) / 4;
	for (uint32_t s = r32(h + 68), hops = 0; k < nfs && hops < max; hops++) {
		const uint8_t *p = sector(db, s);
		if (!p) break;
		for (uint32_t i = 0; i < per - 1 && k < nfs; i++) fs[k++] = r32(p + 4 * i);
		s = r32(p + 4 * (per - 1));
	}
	db->fat = table32(db, fs, k, &db->nfat);
	free(fs);
	uint32_t nm, *ms = chain(db->fat, db->nfat, r32(h + 60), max, &nm);
	db->mini = table32(db, ms, nm, &db->nmini);
	free(ms);
	return directory(db, r32(h + 48));
}

// --- chaines -------------------------------------------------------------------------------------------------------------
static char *to_utf8(const uint8_t *s, size_t n, int cp) {
	static const uint16_t hi[32] = {0x20ac, 0x81, 0x201a, 0x192, 0x201e, 0x2026, 0x2020, 0x2021, 0x2c6, 0x2030, 0x160, 0x2039, 0x152, 0x8d, 0x17d, 0x8f, 0x90, 0x2018, 0x2019, 0x201c, 0x201d, 0x2022, 0x2013, 0x2014, 0x2dc, 0x2122, 0x161, 0x203a, 0x153, 0x9d, 0x17e, 0x178};
	char *out = malloc(n * 3 + 1), *o = out;
	for (size_t i = 0; i < n; i++) {
		unsigned c = s[i];
		if (cp == 65001 || c < 128) { *o++ = c; continue; }
		if (c < 160) c = hi[c - 128]; // les autres pages se lisent comme la 1252
		if (c < 0x800) *o++ = 0xc0 | c >> 6;
		else { *o++ = 0xe0 | c >> 12; *o++ = 0x80 | (c >> 6 & 63); }
		*o++ = 0x80 | (c & 63);
	}
	*o = 0;
	return out;
}
static bool strings(MsiDb *db) {
	size_t np, nd;
	uint8_t *pool = stream_all(db, "!_StringPool", &np), *data = stream_all(db, "!_StringData", &nd);
	bool ok = pool && (data || !nd) && np >= 4 && np / 4 < 1 << 22;
	if (ok) {
		db->codepage = r16(pool);
		db->wide_ref = r16(pool + 2) & 0x8000;
		db->str = calloc(np / 4 + 1, sizeof *db->str);
		db->str[0] = strdup("");
		size_t at = 0;
		uint32_t id = 1;
		for (size_t i = 4; i + 4 <= np; i += 4, id++) {
			uint32_t len = r16(pool + i), refs = r16(pool + i + 2);
			if (!len && refs && i + 8 <= np) { i += 4; len = r16(pool + i) | (uint32_t)r16(pool + i + 2) << 16; } // chaine de plus de 64 Ko
			if (len > nd - at) { ok = false; break; }
			db->str[id] = to_utf8(data + at, len, db->codepage);
			at += len;
		}
		db->nstr = id;
	}
	free(pool); free(data);
	return ok;
}
const char *mdb_intern(MsiDb *db, const char *s) {
	if (!s || !*s) return NULL;
	db->extra = realloc(db->extra, (db->nextra + 1) * sizeof *db->extra);
	return db->extra[db->nextra++] = strdup(s);
}

// --- tables --------------------------------------------------------------------------------------------------------------
static MsiTable *find(MsiDb *db, const char *name) {
	for (MsiTable *t = db->tables; t; t = t->next) if (!strcmp(t->name, name)) return t;
	return NULL;
}
static const char *pool_str(const MsiDb *db, uint32_t id) { return id && id < db->nstr && *db->str[id] ? db->str[id] : NULL; }
static bool schema(MsiDb *db) {
	size_t n;
	uint8_t *b = stream_all(db, "!_Columns", &n);
	if (!b) return false;
	int ref = db->wide_ref ? 3 : 2;
	size_t row = 2 * ref + 4, rows = n / row;
	for (size_t i = 0; i < rows; i++) {
		uint32_t tid = 0, nid = 0;
		memcpy(&tid, b + i * ref, ref);
		memcpy(&nid, b + rows * (ref + 2) + i * ref, ref);
		int num = r16(b + rows * ref + i * 2) - 0x8000;
		uint16_t type = r16(b + rows * (2 * ref + 2) + i * 2) - 0x8000;
		const char *tn = pool_str(db, tid), *cn = pool_str(db, nid);
		if (!tn || !cn || num < 1 || num > 32) continue;
		MsiTable *t = find(db, tn);
		if (!t) {
			t = calloc(1, sizeof *t);
			t->name = tn;
			t->cols = calloc(32, sizeof *t->cols);
			t->next = db->tables;
			db->tables = t;
		}
		t->cols[num - 1] = (MsiCol){cn, type};
		if (num > t->ncols) t->ncols = num;
	}
	for (MsiTable *t = db->tables; t; t = t->next) for (int c = 0; c < t->ncols; c++) if (!t->cols[c].name) t->cols[c] = (MsiCol){"?", 0x0502};
	free(b);
	return true;
}
static int width(const MsiDb *db, uint16_t type) {
	return msicol_binary(type) ? 2 : type & MSICOL_STRING ? db->wide_ref ? 3 : 2 : (type & 0xff) <= 2 ? 2 : 4;
}
MsiTable *mdb_table(MsiDb *db, const char *name) {
	MsiTable *t = find(db, name);
	if (!t || t->loaded) return t;
	t->loaded = true;
	char sn[300];
	snprintf(sn, sizeof sn, "!%s", name);
	size_t n;
	uint8_t *b = stream_all(db, sn, &n);
	size_t row = 0;
	for (int c = 0; c < t->ncols; c++) row += width(db, t->cols[c].type);
	size_t rows = b && row ? n / row : 0;
	if (rows > 1 << 20 || rows * t->ncols > 1 << 22) rows = 0;
	t->v = calloc(rows * t->ncols + 1, sizeof *t->v);
	t->nrows = t->room = rows;
	const uint8_t *col = b;
	for (int c = 0; c < t->ncols; c++) {
		uint16_t type = t->cols[c].type;
		int w = width(db, type);
		for (size_t i = 0; i < rows; i++) {
			uint32_t x = 0;
			memcpy(&x, col + i * w, w);
			intptr_t *v = &t->v[i * t->ncols + c];
			if (msicol_binary(type)) *v = x != 0;
			else if (type & MSICOL_STRING) *v = (intptr_t)pool_str(db, x);
			else if (!x) *v = MSI_NULL;
			else *v = w == 2 ? (int32_t)x - 0x8000 : (int32_t)(x ^ 0x80000000u);
		}
		col += rows * w;
	}
	free(b);
	return t;
}
int mdb_col(const MsiTable *t, const char *col) {
	for (int c = 0; t && c < t->ncols; c++) if (!strcmp(t->cols[c].name, col)) return c;
	return -1;
}
const char *mdb_s(const MsiTable *t, int row, int col) {
	if (!t || row < 0 || row >= t->nrows || col < 0 || !msicol_text(t->cols[col].type)) return "";
	const char *s = (const char *)t->v[row * t->ncols + col];
	return s ? s : "";
}
intptr_t mdb_i(const MsiTable *t, int row, int col) {
	if (!t || row < 0 || row >= t->nrows || col < 0 || t->cols[col].type & MSICOL_STRING) return MSI_NULL;
	return t->v[row * t->ncols + col];
}
void mdb_stream_name(const MsiTable *t, int row, char *out, size_t n) {
	size_t o = snprintf(out, n, "%s", t->name);
	for (int c = 0; c < t->ncols && o < n; c++) {
		if (!(t->cols[c].type & MSICOL_KEY)) continue;
		if (msicol_text(t->cols[c].type)) o += snprintf(out + o, n - o, ".%s", mdb_s(t, row, c));
		else o += snprintf(out + o, n - o, ".%ld", (long)mdb_i(t, row, c));
	}
}
void mdb_row_insert(MsiTable *t, const intptr_t *cells) {
	if (t->nrows == t->room) t->v = realloc(t->v, (size_t)(t->room = t->room * 2 + 8) * t->ncols * sizeof *t->v);
	memcpy(t->v + (size_t)t->nrows++ * t->ncols, cells, t->ncols * sizeof *cells);
	t->changed = true;
}
void mdb_row_delete(MsiTable *t, int row) {
	if (row < 0 || row >= t->nrows) return;
	memmove(t->v + (size_t)row * t->ncols, t->v + (size_t)(row + 1) * t->ncols, (size_t)(t->nrows - row - 1) * t->ncols * sizeof *t->v);
	t->nrows--;
	t->changed = true;
}

int mdb_summary(MsiDb *db, int pid, int32_t *num, const char **str, uint64_t *ft) {
	size_t n;
	uint8_t *b = stream_all(db, "\005SummaryInformation", &n);
	int type = 0;
	if (b && n >= 56 && r16(b) == 0xfffe) {
		uint32_t at = r32(b + 44);
		if (at <= n - 8) {
			uint32_t count = r32(b + at + 4);
			for (uint32_t i = 0; i < count && i < 64 && at + 16 + 8 * i <= n; i++) {
				if (r32(b + at + 8 + 8 * i) != (uint32_t)pid) continue;
				uint64_t v = (uint64_t)at + r32(b + at + 12 + 8 * i);
				if (v + 8 > n) break;
				type = r16(b + v);
				if (type == 2 && num) *num = (int16_t)r16(b + v + 4);
				else if (type == 3 && num) *num = r32(b + v + 4);
				else if (type == 30) {
					uint32_t len = r32(b + v + 4);
					if (len > n - v - 8) { type = 0; break; }
					char *s = to_utf8(b + v + 8, strnlen((char *)b + v + 8, len), db->codepage);
					if (str) *str = mdb_intern(db, s);
					if (str && !*str) *str = "";
					free(s);
				} else if (type == 64 && v + 12 <= n && ft) memcpy(ft, b + v + 4, 8);
				break;
			}
		}
	}
	free(b);
	return type;
}

MsiDb *mdb_open(const char *lin) {
	int fd = open(lin, O_RDONLY | O_CLOEXEC | O_NONBLOCK);
	struct stat st;
	if (fd < 0 || fstat(fd, &st) || !S_ISREG(st.st_mode) || st.st_size < 512 || st.st_size > (off_t)1 << 31) { if (fd >= 0) close(fd); return NULL; }
	void *f = mmap(NULL, st.st_size, PROT_READ, MAP_PRIVATE, fd, 0);
	close(fd);
	return f == MAP_FAILED ? NULL : mdb_memory(f, st.st_size);
}
MsiDb *mdb_memory(const void *f, size_t n) {
	if (n < 512) return NULL;
	MsiDb *db = calloc(1, sizeof *db);
	db->f = f; db->n = n;
	if (container(db) && strings(db) && schema(db)) return db;
	mdb_close(db);
	return NULL;
}
void mdb_close(MsiDb *db) {
	if (!db) return;
	for (MsiTable *t = db->tables, *n; t; t = n) { n = t->next; free(t->cols); free(t->v); free(t); }
	for (uint32_t i = 0; i < db->nstr; i++) free(db->str[i]);
	for (int i = 0; i < db->nextra; i++) free(db->extra[i]);
	for (int i = 0; i < db->nent; i++) free(db->ent[i].name);
	free(db->str); free(db->extra); free(db->ent); free(db->fat); free(db->mini); free(db->root);
	munmap((void *)db->f, db->n);
	free(db);
}
