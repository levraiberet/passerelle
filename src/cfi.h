// Inclus par seh.c : traverser NOS cadres (code C de la passerelle) pendant un deroulement x64, grace a leurs tables
// DWARF (.eh_frame). Une exception lancee par un rappel du programme (comparateur de qsort, procedure de fenetre,
// streambuf maison) remonte ainsi jusqu'a son appelant.
#include <elf.h>
#include <sys/auxv.h>
static const uint8_t *eh_hdr;
__attribute__((constructor)) static void eh_init(void) {
	const Elf64_Phdr *p = (const Elf64_Phdr *)getauxval(AT_PHDR);
	for (unsigned long i = 0; p && i < getauxval(AT_PHNUM); i++) if (p[i].p_type == PT_GNU_EH_FRAME) eh_hdr = (const uint8_t *)p[i].p_vaddr;
}
static uint64_t uleb(const uint8_t **p) { uint64_t v = 0; int s = 0; uint8_t b; do { b = *(*p)++; v |= (uint64_t)(b & 127) << s; s += 7; } while (b & 128); return v; }
static int64_t sleb(const uint8_t **p) { uint64_t v = 0; int s = 0; uint8_t b; do { b = *(*p)++; v |= (uint64_t)(b & 127) << s; s += 7; } while (b & 128); if (s < 64 && b & 64) v |= ~0ull << s; return v; }
static const int dwreg[16] = {0, 2, 1, 3, 6, 7, 5, 4, 8, 9, 10, 11, 12, 13, 14, 15}; // numero DWARF -> indice de CONTEXT
// expressions des piles realignees : « registre + decalage », puis lecture eventuelle
static bool eh_expr(const uint8_t *p, const Context *c, uint64_t *out) {
	const uint8_t *end = p;
	uint64_t n = uleb(&p), v = 0;
	for (end = p + n; p < end;) {
		uint8_t op = *p++;
		if (op >= 0x70 && op <= 0x7f) v = c->r[dwreg[op - 0x70]] + sleb(&p);
		else if (op == 0x06) v = *(uint64_t *)v;
		else return false;
	}
	*out = v;
	return true;
}
typedef struct { int cfa_reg; int64_t cfa_off; const uint8_t *cfa_expr; struct { uint8_t how; int64_t v; const uint8_t *e; } r[33]; } Cfa;
enum { R_SAME, R_OFFSET, R_REG, R_EXPR, R_UNDEF };
static bool eh_run(const uint8_t *p, const uint8_t *end, uint64_t loc, uint64_t pc, uint64_t ca, int64_t da, Cfa *s, const Cfa *init) {
	Cfa stack[4];
	int depth = 0;
#define SET(reg, h, val) do { uint64_t g_ = reg; if (g_ < 33) { s->r[g_].how = h; s->r[g_].v = val; } } while (0)
	while (p < end && loc <= pc) {
		uint8_t op = *p++;
		uint64_t a;
		if (op >= 0xc0) { a = op & 63; if (a < 33) s->r[a] = init->r[a]; continue; }
		if (op >= 0x80) { a = uleb(&p); SET(op & 63, R_OFFSET, (int64_t)a * da); continue; }
		if (op >= 0x40) { loc += (op & 63) * ca; continue; }
		switch (op) {
		case 0x00: break;
		case 0x02: loc += *p++ * ca; break;
		case 0x03: loc += (p[0] | p[1] << 8) * ca; p += 2; break;
		case 0x04: loc += ((uint32_t)p[3] << 24 | p[2] << 16 | p[1] << 8 | p[0]) * ca; p += 4; break;
		case 0x05: a = uleb(&p); SET(a, R_OFFSET, (int64_t)uleb(&p) * da); break;
		case 0x06: a = uleb(&p); if (a < 33) s->r[a] = init->r[a]; break;
		case 0x07: SET(uleb(&p), R_UNDEF, 0); break;
		case 0x08: SET(uleb(&p), R_SAME, 0); break;
		case 0x09: a = uleb(&p); SET(a, R_REG, uleb(&p)); break;
		case 0x0a: if (depth == 4) return false; stack[depth++] = *s; break;
		case 0x0b: if (!depth) return false; *s = stack[--depth]; break;
		case 0x0c: s->cfa_reg = uleb(&p); s->cfa_off = uleb(&p); s->cfa_expr = NULL; break;
		case 0x0d: s->cfa_reg = uleb(&p); s->cfa_expr = NULL; break;
		case 0x0e: s->cfa_off = uleb(&p); break;
		case 0x0f: s->cfa_expr = p; a = uleb(&p); p += a; break;
		case 0x10: a = uleb(&p); if (a < 33) { s->r[a].how = R_EXPR; s->r[a].e = p; } { uint64_t n = uleb(&p); p += n; } break;
		case 0x11: a = uleb(&p); SET(a, R_OFFSET, sleb(&p) * da); break;
		case 0x12: s->cfa_reg = uleb(&p); s->cfa_off = sleb(&p) * da; s->cfa_expr = NULL; break;
		case 0x13: s->cfa_off = sleb(&p) * da; break;
		case 0x2e: uleb(&p); break;
		default: return false;
		}
	}
#undef SET
	return true;
}
// Remonte d'un cadre de la passerelle. Faux si nos tables ne le decrivent pas (libc, assembleur).
static bool cfi_step(Context *c) {
	const uint8_t *h = eh_hdr;
	if (!h || h[0] != 1 || h[2] != 0x03 || h[3] != 0x3b) return false;
	uint64_t pc = c->rip - 1; // « rip » est une adresse de retour
	const int32_t *t = (const int32_t *)(h + 12);
	int lo = 0, hi = (int)*(const uint32_t *)(h + 8) - 1, at = -1;
	while (lo <= hi) {
		int m = (lo + hi) / 2;
		if ((uint64_t)(h + t[2 * m]) <= pc) { at = m; lo = m + 1; } else hi = m - 1;
	}
	if (at < 0) return false;
	const uint8_t *f = h + t[2 * at + 1], *cie = f + 4 - *(const uint32_t *)(f + 4);
	const uint8_t *p = cie + 8, *cie_end = cie + 4 + *(const uint32_t *)cie, *fde_end = f + 4 + *(const uint32_t *)f;
	int ver = *p++;
	const char *aug = (const char *)p;
	p += strlen(aug) + 1;
	uint64_t ca = uleb(&p);
	int64_t da = sleb(&p);
	if (ver == 1) p++;
	else uleb(&p);
	int enc = 0;
	if (aug[0] == 'z') {
		uint64_t n = uleb(&p);
		const uint8_t *next = p + n;
		for (const char *a = aug + 1; *a; a++) {
			if (*a == 'R') enc = *p++;
			else if (*a == 'L') p++;
			else if (*a != 'S') return false;
		}
		p = next;
	}
	if (enc != 0x1b) return false;
	const uint8_t *q = f + 8;
	uint64_t start = (uint64_t)(q + *(const int32_t *)q), range = *(const uint32_t *)(q + 4);
	if (pc < start || pc >= start + range) return false;
	q += 8;
	if (aug[0] == 'z') { uint64_t n = uleb(&q); q += n; }
	Cfa s = {0}, init;
	if (!eh_run(p, cie_end, start, ~0ull, ca, da, &s, &s)) return false;
	init = s;
	if (!eh_run(q, fde_end, start, pc, ca, da, &s, &init)) return false;
	uint64_t cfa;
	if (s.cfa_expr) { if (!eh_expr(s.cfa_expr, c, &cfa)) return false; }
	else if (s.cfa_reg < 16) cfa = c->r[dwreg[s.cfa_reg]] + s.cfa_off;
	else return false;
	if (s.r[16].how == R_UNDEF) return false;
	Context n = *c;
	for (int r = 0; r < 33; r++) {
		uint64_t a;
		if (s.r[r].how == R_OFFSET) a = cfa + s.r[r].v;
		else if (s.r[r].how == R_EXPR) { if (!eh_expr(s.r[r].e, c, &a)) return false; }
		else { if (s.r[r].how == R_REG && r < 16 && s.r[r].v < 16) n.r[dwreg[r]] = c->r[dwreg[s.r[r].v]]; continue; }
		if (r < 16) n.r[dwreg[r]] = *(uint64_t *)a;
		else if (r == 16) n.rip = *(uint64_t *)a;
		else memcpy(n.flt + 160 + 16 * (r - 17), (const void *)a, 16);
	}
	n.r[RSP] = cfa;
	*c = n;
	return true;
}
