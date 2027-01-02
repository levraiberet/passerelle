// Lit un cabinet ou la base d'un paquet, tout entier et sans rien ecrire : sert a essais/abime.py (ASan).
#include "cab.c"
#define r16 base_r16
#define r32 base_r32
#define munmap(p, n) free(p) // le harnais lit dans un tampon, pas dans une projection
#include "msibase.c"
typedef struct { const uint8_t *p; size_t n; } Mem;
static int64_t mem_read(void *h, uint64_t off, void *b, uint32_t n) {
	Mem *m = h;
	if (off > m->n) return 0;
	if (n > m->n - off) n = m->n - off;
	memcpy(b, m->p + off, n);
	return n;
}
static Mem M;
static uint64_t total;
static bool j_open(CabJob *j, const char *name, const char *disk, const CabInfo *from, CabIn *in) {
	if (from) return false;
	*in = (CabIn){&M, mem_read, NULL};
	return true;
}
static int j_file(CabJob *j, const CabFile *f) {
	char out[600];
	chemin_sur(f->name, out, sizeof out);
	return f->size < 1 << 26 && total < 1 << 27;
}
static bool j_write(CabJob *j, const void *d, uint32_t n) { total += n; volatile uint8_t c = n ? ((const uint8_t *)d)[n - 1] : 0; (void)c; return total < 1 << 28; }
static bool j_done(CabJob *j, const CabFile *f, bool ok) { return true; }
int main(int argc, char **argv) {
	FILE *f = fopen(argv[1], "rb");
	if (!f) return 2;
	fseek(f, 0, SEEK_END); size_t n = ftell(f); rewind(f);
	uint8_t *b = malloc(n ? n : 1);
	if (fread(b, 1, n, f) != n) return 2;
	fclose(f);
	if (n >= 4 && !memcmp(b, "MSCF", 4)) {
		M = (Mem){b, n};
		CabJob j = {.open = j_open, .file = j_file, .write = j_write, .done = j_done, .all = true};
		int r = cab_run(&j, "x.cab");
		if (argc > 2) printf("cabinet : code %d, %llu octets\n", r, (unsigned long long)total);
		free(b);
		return 0;
	}
	MsiDb *db = mdb_memory(b, n); // la base libere b, meme quand elle refuse le fichier
	if (!db) { if (n < 512) free(b); return 0; }
	const char *noms[4096];
	int vu = 0;
	for (MsiTable *t = db->tables; t && vu < 4096; t = t->next) noms[vu++] = t->name;
	for (int i = 0; i < vu; i++) {
		MsiTable *t = mdb_table(db, noms[i]);
		if (!t) continue;
		for (int r = 0; r < t->nrows; r++) for (int c = 0; c < t->ncols; c++) {
			if (msicol_text(t->cols[c].type)) total += strlen(mdb_s(t, r, c));
			if (!msicol_binary(t->cols[c].type) || !t->v[(size_t)r * t->ncols + c]) continue;
			char name[256];
			mdb_stream_name(t, r, name, sizeof name);
			MsiStream *s = mdb_stream(db, name);
			if (!s) continue;
			uint8_t x[4096];
			for (uint64_t off = 0; off < mst_size(s) && off < 1 << 24;) {
				int64_t got = mst_read(s, off, x, sizeof x);
				if (got <= 0) break;
				off += got;
			}
			mst_close(s);
		}
	}
	int32_t num; const char *str; uint64_t ft;
	for (int pid = 0; pid < 24; pid++) if (mdb_summary(db, pid, &num, &str, &ft) == 30 && str) total += strlen(str);
	if (argc > 2) printf("paquet : %d tables, %llu caracteres\n", vu, (unsigned long long)total);
	mdb_close(db);
	return 0;
}
