// Traduction des shaders Direct3D 10/11 (conteneur DXBC, jeu d'instructions SM4/SM5) vers GLSL 4.50.
// Les registres sont des vec4 ; les instructions entieres passent par floatBitsToInt. La profondeur 0..1 et l'origine
// en haut viennent de glClipControl (d3d11.c) : rien a corriger dans le code.
#include "d3d.h"
#include <stdarg.h>

void texte(Texte *t, const char *fmt, ...) {
	va_list ap;
	for (;;) {
		va_start(ap, fmt);
		int n = vsnprintf(t->p ? t->p + t->n : NULL, t->p ? t->cap - t->n : 0, fmt, ap);
		va_end(ap);
		if (t->p && (size_t)n < t->cap - t->n) { t->n += n; return; }
		t->cap = (t->cap + n + 256) * 2;
		t->p = realloc(t->p, t->cap);
	}
}
GLuint gl_compile(GLenum type, const char *src) {
	GLuint o = G(glCreateShader)(type);
	G(glShaderSource)(o, 1, &src, NULL);
	G(glCompileShader)(o);
	GLint ok = 0;
	G(glGetShaderiv)(o, GL_COMPILE_STATUS, &ok);
	if (!ok) {
		char m[2000];
		G(glGetShaderInfoLog)(o, sizeof m, NULL, m);
		fprintf(stderr, "passerelle : shader refuse par le pilote : %s\n", m);
		if (getenv("PASSERELLE_DEBUG")) fprintf(stderr, "%s\n", src);
	}
	if (getenv("PASSERELLE_SHADERS")) fprintf(stderr, "----\n%s\n", src);
	return o;
}
GLuint gl_lie(GLuint vs, GLuint ps) { return gl_lie3(vs, 0, ps); }
GLuint gl_lie3(GLuint vs, GLuint gs, GLuint ps) {
	GLuint p = G(glCreateProgram)();
	G(glAttachShader)(p, vs);
	if (gs) G(glAttachShader)(p, gs);
	if (ps) G(glAttachShader)(p, ps);
	G(glLinkProgram)(p);
	GLint ok = 0;
	G(glGetProgramiv)(p, GL_LINK_STATUS, &ok);
	if (!ok) {
		char m[2000];
		G(glGetProgramInfoLog)(p, sizeof m, NULL, m);
		fprintf(stderr, "passerelle : shaders incompatibles : %s\n", m);
	}
	return p;
}
void shader_libere(Shader *s) { free(s->glsl); s->glsl = NULL; }

// --- conteneur -----------------------------------------------------------------------------
static uint32_t u32(const uint8_t *p) { uint32_t v; memcpy(&v, p, 4); return v; }
static int signature(const uint8_t *c, uint32_t n, Semantique *o, int pas) { // ISGN/OSGN (pas 24), OSG5 (28, numero de flux devant) ou ISG1/OSG1 (32)
	if (n < 8) return 0;
	uint32_t nb = u32(c);
	int k = 0;
	for (uint32_t i = 0; i < nb && i < 32; i++) {
		const uint8_t *e = c + 8 + i * pas + (pas > 24 ? 4 : 0);
		if ((size_t)(e - c) + 20 > n) break;
		uint32_t nom = u32(e);
		if (nom >= n) break;
		snprintf(o[k].nom, sizeof o[k].nom, "%.*s", (int)strnlen((const char *)c + nom, n - nom), (const char *)c + nom);
		o[k].index = u32(e + 4); o[k].systeme = u32(e + 8); o[k].type = u32(e + 12); o[k].registre = u32(e + 16); o[k].masque = e[20];
		k++;
	}
	return k;
}

// --- operandes -------------------------------------------------------------------------------
typedef struct Op Op;
struct Op {
	int type, ncomp, mode, mask, swz[4], dim, neg, abs;
	uint32_t imm[4];
	struct { uint32_t n; Op *rel; } idx[3];
};
typedef struct {
	const uint32_t *t, *fin;
	Texte d, c;       // declarations, corps
	Shader *s;
	Op pool[64];
	int npool, indent, ntemps, ndecl;
	uint8_t res_dim[128], res_type[128], samp_cmp[16]; // res_dim 11 : tampon brut, 12 : structure
	uint32_t res_pas[128], uav_pas[8], tgsm_pas[64];
	uint8_t uav_genre[8], uav_dim[8], uav_type[8];     // genre 1 image, 2 brut, 3 structure
	int gs_entree, gs_sortie, gs_max, gs_instances;
	bool sortie_position, profondeur, ok;
	int sortie_sys[32], entree_sys[32];
} Tr;
enum { R_TEMP = 0, R_INPUT, R_OUTPUT, R_XTEMP, R_IMM32, R_IMM64, R_SAMPLER, R_RESOURCE, R_CB, R_ICB, R_LABEL, R_PRIMID, R_ODEPTH, R_NULL,
	R_UAV = 30, R_TGSM, R_FIL, R_GROUPE, R_DANS_GROUPE, R_RANG = 36 };
// etage : liaisons des tampons constants et des textures, differentes pour qu'un programme les reunisse
static int base_cb(int type) { return type == 0 ? 14 : type == 2 ? 28 : 0; }
static int base_tex(int type) { return type == 1 ? 16 : type == 2 ? 48 : 0; }

static bool lire_op(Tr *x, const uint32_t **p, Op *o) {
	const uint32_t *t = *p;
	if (t >= x->fin) return false;
	uint32_t a = *t++;
	memset(o, 0, sizeof *o);
	o->ncomp = a & 3; o->mode = a >> 2 & 3; o->type = a >> 12 & 255; o->dim = a >> 20 & 3;
	if (o->ncomp == 2) {
		if (o->mode == 0) o->mask = a >> 4 & 15;
		else if (o->mode == 1) for (int i = 0; i < 4; i++) o->swz[i] = a >> (4 + 2 * i) & 3;
		else for (int i = 0; i < 4; i++) o->swz[i] = a >> 4 & 3;
	} else o->mask = 1;
	if (a >> 31) {
		uint32_t e = a;
		do {
			if (t >= x->fin) return false;
			e = *t++;
			if ((e & 63) == 1) { o->neg = e >> 6 & 1; o->abs = e >> 7 & 1; }
		} while (e >> 31);
	}
	if (o->type == R_IMM32) {
		int n = o->ncomp == 2 ? 4 : 1;
		if (t + n > x->fin) return false;
		for (int i = 0; i < 4; i++) o->imm[i] = t[n == 1 ? 0 : i];
		t += n;
	}
	for (int i = 0; i < o->dim; i++) {
		int r = a >> (22 + 3 * i) & 7;
		if (r == 0 || r == 3) { if (t >= x->fin) return false; o->idx[i].n = *t++; }
		if (r == 1 || r == 4) { if (t + 2 > x->fin) return false; o->idx[i].n = t[1]; t += 2; }
		if (r >= 2) {
			if (x->npool >= 64) return false;
			o->idx[i].rel = &x->pool[x->npool++];
			*p = t;
			if (!lire_op(x, p, o->idx[i].rel)) return false;
			t = *p;
		}
	}
	*p = t;
	return true;
}
static const char *const XYZW = "xyzw";
static void indice(Tr *x, const Op *o, int i, char *out, size_t n) {
	const Op *r = o->idx[i].rel;
	if (!r) { snprintf(out, n, "%u", o->idx[i].n); return; }
	char base[64];
	if (r->type == R_XTEMP) snprintf(base, sizeof base, "x%u[%u]", r->idx[0].n, r->idx[1].n);
	else snprintf(base, sizeof base, "r%u", r->idx[0].n);
	snprintf(out, n, "floatBitsToInt(%s).%c + %u", base, XYZW[r->swz[0]], o->idx[i].n);
}
static void nom_registre(Tr *x, const Op *o, char *out, size_t n) {
	char a[128];
	switch (o->type) {
	case R_TEMP: snprintf(out, n, "r%u", o->idx[0].n); break;
	case R_INPUT:
		if (o->dim == 2 && x->s->type == 2) { char k[64]; indice(x, o, 0, k, sizeof k); indice(x, o, 1, a, sizeof a); snprintf(out, n, "v[%.40s][%.60s]", k, a); break; }
		if (o->dim == 2) indice(x, o, 1, a, sizeof a); else indice(x, o, 0, a, sizeof a);
		snprintf(out, n, "v[%s]", a);
		break;
	case R_FIL: snprintf(out, n, "idFil"); break;
	case R_GROUPE: snprintf(out, n, "idGroupe"); break;
	case R_DANS_GROUPE: snprintf(out, n, "idLocal"); break;
	case R_RANG: snprintf(out, n, "idRang"); break;
	case R_PRIMID: snprintf(out, n, "idPrim"); break;
	case R_OUTPUT: indice(x, o, 0, a, sizeof a); snprintf(out, n, "o[%s]", a); break;
	case R_XTEMP: indice(x, o, 1, a, sizeof a); snprintf(out, n, "x%u[%s]", o->idx[0].n, a); break;
	case R_CB: indice(x, o, 1, a, sizeof a); snprintf(out, n, "%ccb%u[%s]", "pvg..c"[x->s->type], o->idx[0].n & 15, a); break;
	case R_ICB: indice(x, o, 0, a, sizeof a); snprintf(out, n, "icb[%s]", a); break;
	case R_ODEPTH: snprintf(out, n, "prof"); break;
	default: snprintf(out, n, "vec4(0.0)"); x->ok = false;
	}
}
// Valeur d'une source, en vec4/ivec4/uvec4 ('f', 'i', 'u').
static void src(Tr *x, const Op *o, char type, char *out, size_t n) {
	char v[220];
	if (o->type == R_IMM32) {
		uint32_t c[4];
		for (int i = 0; i < 4; i++) c[i] = o->imm[o->ncomp == 2 && o->mode == 1 ? o->swz[i] : i];
		if (type == 'f') snprintf(v, sizeof v, "uintBitsToFloat(uvec4(%uu,%uu,%uu,%uu))", c[0], c[1], c[2], c[3]);
		else if (type == 'i') snprintf(v, sizeof v, "ivec4(int(%uu),int(%uu),int(%uu),int(%uu))", c[0], c[1], c[2], c[3]);
		else snprintf(v, sizeof v, "uvec4(%uu,%uu,%uu,%uu)", c[0], c[1], c[2], c[3]);
	} else {
		char r[180], s[6];
		nom_registre(x, o, r, sizeof r);
		for (int i = 0; i < 4; i++) s[i] = XYZW[o->ncomp != 2 ? 0 : o->mode == 0 ? i : o->swz[i]];
		s[4] = 0;
		if (o->type == R_ODEPTH || o->type == R_RANG || o->type == R_PRIMID) strcpy(s, "xxxx");
		const char *conv = type == 'i' ? "floatBitsToInt" : type == 'u' ? "floatBitsToUint" : "";
		snprintf(v, sizeof v, "%s(%s.%s)", conv, r, s);
	}
	if (o->abs && type != 'u') { char w[240]; snprintf(w, sizeof w, "abs(%s)", v); snprintf(v, sizeof v, "%.219s", w); }
	if (o->neg) snprintf(out, n, "(-%s)", v);
	else snprintf(out, n, "%s", v);
}
static void ligne(Tr *x, const char *fmt, ...) {
	char b[2000];
	va_list ap;
	va_start(ap, fmt);
	vsnprintf(b, sizeof b, fmt, ap);
	va_end(ap);
	texte(&x->c, "%*s%s\n", x->indent + 1, "", b);
}
// Range l'expression (vec4 du type donne) dans la destination, selon son masque.
static void dst(Tr *x, const Op *o, char type, const char *expr, bool sat) {
	if (o->type == R_NULL) return;
	char r[180], m[6], v[1500];
	nom_registre(x, o, r, sizeof r);
	int k = 0;
	for (int i = 0; i < 4; i++) if (o->mask >> i & 1) m[k++] = XYZW[i];
	m[k] = 0;
	if (type == 'i') snprintf(v, sizeof v, "intBitsToFloat(%s)", expr);
	else if (type == 'u') snprintf(v, sizeof v, "uintBitsToFloat(%s)", expr);
	else if (sat) snprintf(v, sizeof v, "clamp(%s, 0.0, 1.0)", expr);
	else snprintf(v, sizeof v, "vec4(%s)", expr);
	if (o->type == R_ODEPTH) ligne(x, "prof.x = (%s).x;", v);
	else ligne(x, "%s.%s = (%s).%s;", r, m, v, m);
}

static int paire(Tr *x, int t, int s, bool cmp) {
	Shader *h = x->s;
	for (int i = 0; i < h->npaire; i++) if (h->paire[i].t == t && h->paire[i].s == s && h->paire[i].comparaison == cmp) return i;
	if (h->npaire == 32) return 0;
	int i = h->npaire++;
	h->paire[i].t = t; h->paire[i].s = s; h->paire[i].comparaison = cmp; h->paire[i].dim = x->res_dim[t & 127];
	return i;
}
static const char *echantillonneur(Tr *x, int t, bool cmp, char *out) {
	static const char *const d[] = {"2D", "Buffer", "1D", "2D", "2DMS", "3D", "Cube", "1DArray", "2DArray", "2DMSArray", "CubeArray"};
	int k = x->res_type[t & 127];
	snprintf(out, 32, "%ssampler%s%s", k == 3 ? "i" : k == 4 ? "u" : "", d[x->res_dim[t & 127] % 11], cmp ? "Shadow" : "");
	return out;
}
static const char *coords(int dim) { // composantes d'adresse selon la forme de la texture
	switch (dim) { case 2: return "x"; case 5: case 6: case 8: case 10: return "xyz"; case 7: return "xy"; default: return "xy"; }
}

// --- tampons bruts et structures, memoire de groupe, images ----------------------------------------------
static const char *memoire(Tr *x, const Op *o, char *out) {
	int n = o->idx[0].n;
	if (o->type == R_TGSM) snprintf(out, 16, "g%d", n & 63);
	else if (o->type == R_UAV) { snprintf(out, 16, "u%d", n & 7); if (x->uav_genre[n & 7] != 1) x->s->uav_tampons |= 1u << (n & 7); }
	else { snprintf(out, 16, "t%d", n & 127); x->s->srv_tampons |= 1u << (n & 31); }
	return out;
}
static uint32_t pas_memoire(Tr *x, const Op *o) { int n = o->idx[0].n; return o->type == R_TGSM ? x->tgsm_pas[n & 63] : o->type == R_UAV ? x->uav_pas[n & 7] : x->res_pas[n & 127]; }
// rang du mot de 4 octets : adresse.x octets (brut), ou adresse.x * pas + adresse.y / decalage (structure)
static void rang(Tr *x, const Op *mem, const Op *adr, const Op *dec, char *out, size_t n) {
	char a[300], b[300];
	uint32_t pas = pas_memoire(x, mem);
	src(x, adr, 'i', a, sizeof a);
	if (!pas) snprintf(out, n, "(((%s).x) >> 2)", a);
	else if (dec) { src(x, dec, 'i', b, sizeof b); snprintf(out, n, "((((%s).x) * %d + ((%s).x)) >> 2)", a, (int)pas, b); }
	else snprintf(out, n, "((((%s).x) * %d + ((%s).y)) >> 2)", a, (int)pas, a);
}
static const char *coords_image(int dim) { return dim == 1 || dim == 2 ? "(%s).x" : dim == 3 || dim == 7 ? "(%s).xy" : "(%s).xyz"; }
static void charge_mem(Tr *x, const Op *o, const Op *adr, const Op *dec, const Op *s, bool sat) {
	char m[16], r[700], e[1400];
	memoire(x, s, m);
	rang(x, s, adr, dec, r, sizeof r);
	size_t n = snprintf(e, sizeof e, "uvec4(");
	for (int i = 0; i < 4; i++) {
		if (o->mask >> i & 1) n += snprintf(e + n, sizeof e - n, "%s[%.300s + %d]", m, r, s->swz[i]);
		else n += snprintf(e + n, sizeof e - n, "0u");
		n += snprintf(e + n, sizeof e - n, i < 3 ? ", " : ")");
	}
	dst(x, o, 'u', e, sat);
}
static void range_mem(Tr *x, const Op *d, const Op *adr, const Op *dec, const Op *v) {
	char m[16], r[700], a[300];
	memoire(x, d, m);
	rang(x, d, adr, dec, r, sizeof r);
	src(x, v, 'u', a, sizeof a);
	ligne(x, "{ int ad = %s; uvec4 va = %s;", r, a);
	for (int i = 0; i < 4; i++) if (d->mask >> i & 1) ligne(x, " %s[ad + %d] = va.%c;", m, i, XYZW[i]);
	ligne(x, "}");
}
// atomiques : ret (ancienne valeur) facultatif ; op : nom GLSL sans « atomic », "imax"/"imin" : boucle signee
static void atomique(Tr *x, const Op *ret, const Op *mem, const Op *adr, const Op *cmp, const Op *val, const char *op) {
	char m[16], a[300], v[300], c[300], cible[900], e[1200];
	int u = mem->idx[0].n & 7;
	bool image = mem->type == R_UAV && x->uav_genre[u] == 1, signe = op[0] == 'i';
	src(x, val, image && x->uav_type[u] == 3 ? 'i' : 'u', v, sizeof v);
	if (cmp) src(x, cmp, image && x->uav_type[u] == 3 ? 'i' : 'u', c, sizeof c);
	memoire(x, mem, m);
	const char *nom = signe ? op + 1 : op;
	if (image) {
		x->s->uav_lue[u] = x->uav_type[u] == 3 ? 'i' : 'u';
		char p[400];
		src(x, adr, 'i', a, sizeof a);
		snprintf(p, sizeof p, coords_image(x->uav_dim[u]), a);
		if (cmp) snprintf(e, sizeof e, "imageAtomicCompSwap(%s, %s, (%s).x, (%s).x)", m, p, c, v);
		else snprintf(e, sizeof e, "imageAtomic%s(%s, %s, (%s).x)", nom, m, p, v);
	} else {
		char r[700];
		rang(x, mem, adr, NULL, r, sizeof r);
		snprintf(cible, sizeof cible, "%s[%s]", m, r);
		if (cmp) snprintf(e, sizeof e, "atomicCompSwap(%s, (%s).x, (%s).x)", cible, c, v);
		else if (signe && strcmp(nom, "Add")) { // min/max signes sur un mot non signe
			ligne(x, "{ uint av, ap; do { av = %s; ap = uint(%s(int(av), int((%s).x))); } while (atomicCompSwap(%s, av, ap) != av);", cible, nom[1] == 'a' ? "max" : "min", v, cible);
			if (ret) dst(x, ret, 'u', "uvec4(av)", false);
			ligne(x, "}");
			return;
		} else snprintf(e, sizeof e, "atomic%s(%s, (%s).x)", nom, cible, v);
	}
	if (ret) { char f[1300]; bool i = image && x->uav_type[u] == 3; snprintf(f, sizeof f, "%svec4(%s)", i ? "i" : "u", e); dst(x, ret, i ? 'i' : 'u', f, false); }
	else ligne(x, "%s;", e);
}

// --- instructions --------------------------------------------------------------------------------
static bool instruction(Tr *x, uint32_t tok, const uint32_t *p, const uint32_t *fin, const int8_t *off) {
	int code = tok & 0x7ff;
	bool sat = tok >> 13 & 1, nz = tok >> 18 & 1;
	Op o[6];
	int n = 0;
	x->npool = 0;
	while (p < fin && n < 6) if (!lire_op(x, &p, &o[n++])) return false;
	char a[300], b[300], c[300], d[300], e[1400];
	#define F(i, v) src(x, &o[i], 'f', v, sizeof v)
	#define I(i, v) src(x, &o[i], 'i', v, sizeof v)
	#define U(i, v) src(x, &o[i], 'u', v, sizeof v)
	#define D(type, ...) do { snprintf(e, sizeof e, __VA_ARGS__); dst(x, &o[0], type, e, sat); } while (0)
	#define BIN(T, type, fmt) do { T(1, a); T(2, b); D(type, fmt, a, b); } while (0)
	#define UN(T, type, fmt) do { T(1, a); D(type, fmt, a); } while (0)
	#define CMP(T, fn) do { T(1, a); T(2, b); D('u', "uvec4(" fn "(%s, %s)) * 0xffffffffu", a, b); } while (0)
	#define COND (U(0, a), nz ? "!=" : "==")
	switch (code) {
	case 0: BIN(F, 'f', "%s + %s"); break;
	case 1: BIN(U, 'u', "%s & %s"); break;
	case 2: ligne(x, "break;"); break;
	case 3: ligne(x, "if ((%s).x %s 0u) break;", a, COND); break;
	case 6: ligne(x, "case %d:", (int)o[0].imm[0]); break;
	case 7: ligne(x, "continue;"); break;
	case 8: ligne(x, "if ((%s).x %s 0u) continue;", a, COND); break;
	case 10: ligne(x, "default:"); break;
	case 11: case 122: case 123: UN(F, 'f', code == 123 ? "dFdxFine(%s)" : code == 122 ? "dFdxCoarse(%s)" : "dFdx(%s)"); break;
	case 12: case 124: case 125: UN(F, 'f', code == 125 ? "dFdyFine(%s)" : code == 124 ? "dFdyCoarse(%s)" : "dFdy(%s)"); break;
	case 13: ligne(x, "if ((%s).x %s 0u) discard;", a, COND); break;
	case 14: BIN(F, 'f', "%s / %s"); break;
	case 15: F(1, a); F(2, b); D('f', "vec4(dot((%s).xy, (%s).xy))", a, b); break;
	case 16: F(1, a); F(2, b); D('f', "vec4(dot((%s).xyz, (%s).xyz))", a, b); break;
	case 17: BIN(F, 'f', "vec4(dot(%s, %s))"); break;
	case 18: x->indent--; ligne(x, "} else {"); x->indent++; break;
	case 21: case 22: x->indent--; ligne(x, "}"); break;
	case 23: x->indent--; ligne(x, "}"); break;
	case 24: CMP(F, "equal"); break;
	case 25: UN(F, 'f', "exp2(%s)"); break;
	case 26: UN(F, 'f', "fract(%s)"); break;
	case 27: UN(F, 'i', "ivec4(%s)"); break;
	case 28: UN(F, 'u', "uvec4(max(%s, 0.0))"); break;
	case 29: CMP(F, "greaterThanEqual"); break;
	case 30: BIN(I, 'i', "%s + %s"); break;
	case 31: ligne(x, "if ((%s).x %s 0u) {", a, COND); x->indent++; break;
	case 32: CMP(I, "equal"); break;
	case 33: CMP(I, "greaterThanEqual"); break;
	case 34: CMP(I, "lessThan"); break;
	case 35: I(1, a); I(2, b); I(3, c); D('i', "%s * %s + %s", a, b, c); break;
	case 36: BIN(I, 'i', "max(%s, %s)"); break;
	case 37: BIN(I, 'i', "min(%s, %s)"); break;
	case 38: case 81: { // imul/umul : poids fort, poids faible
		if (code == 38) { I(2, a); I(3, b); } else { U(2, a); U(3, b); }
		ligne(x, "{ %s ha, lb; %cmulExtended(%s, %s, ha, lb);", code == 38 ? "ivec4" : "uvec4", code == 38 ? 'i' : 'u', a, b);
		dst(x, &o[0], code == 38 ? 'i' : 'u', "ha", false);
		dst(x, &o[1], code == 38 ? 'i' : 'u', "lb", false);
		ligne(x, "}");
		break; }
	case 39: CMP(I, "notEqual"); break;
	case 40: UN(I, 'i', "-(%s)"); break;
	case 41: I(1, a); U(2, b); D('i', "%s << (%s & 31u)", a, b); break;
	case 42: I(1, a); U(2, b); D('i', "%s >> (%s & 31u)", a, b); break;
	case 43: UN(I, 'f', "vec4(%s)"); break;
	case 45: case 46: { // ld, ld_ms : lecture directe d'un texel
		I(1, a);
		int t = o[2].idx[0].n, u = paire(x, t, 255, false), dim = x->res_dim[t & 127];
		for (int i = 0; i < 4; i++) d[i] = XYZW[o[2].swz[i]];
		d[4] = 0;
		if (dim == 1) snprintf(e, sizeof e, "texelFetch(s%d, (%s).x)", u, a);
		else if (dim == 4) { I(3, b); snprintf(e, sizeof e, "texelFetch(s%d, (%s).xy, (%s).x)", u, a, b); }
		else {
			const char *cc = dim == 2 ? "x" : dim == 5 || dim == 8 ? "xyz" : "xy";
			snprintf(c, sizeof c, "(%s).%s", a, cc);
			if (off[0] || off[1]) { snprintf(b, sizeof b, "%s + ivec%d(%d,%d%s)", c, (int)strlen(cc) < 2 ? 2 : (int)strlen(cc), off[0], off[1], strlen(cc) == 3 ? ",0" : ""); if (dim != 2) strcpy(c, b); }
			snprintf(e, sizeof e, "texelFetch(s%d, %s, (%s).w)", u, c, a);
		}
		char f[1500];
		snprintf(f, sizeof f, "(%s).%s", e, d);
		int k = x->res_type[t & 127];
		dst(x, &o[0], k == 3 ? 'i' : k == 4 ? 'u' : 'f', f, sat);
		break; }
	case 47: UN(F, 'f', "log2(%s)"); break;
	case 48: ligne(x, "while (true) {"); x->indent++; break;
	case 49: CMP(F, "lessThan"); break;
	case 50: F(1, a); F(2, b); F(3, c); D('f', "%s * %s + %s", a, b, c); break;
	case 51: BIN(F, 'f', "min(%s, %s)"); break;
	case 52: BIN(F, 'f', "max(%s, %s)"); break;
	case 54: UN(F, 'f', "%s"); break;
	case 55: U(1, a); F(2, b); F(3, c); D('f', "mix(%s, %s, notEqual(%s, uvec4(0u)))", c, b, a); break;
	case 56: BIN(F, 'f', "%s * %s"); break;
	case 57: CMP(F, "notEqual"); break;
	case 58: break;
	case 59: UN(U, 'u', "~(%s)"); break;
	case 60: BIN(U, 'u', "%s | %s"); break;
	case 61: { // resinfo
		int t = o[2].idx[0].n, u = paire(x, t, 255, false), dim = x->res_dim[t & 127];
		I(1, a);
		const char *sz = dim == 2 ? "ivec4(textureSize(s%d, (%s).x), 0, 0, textureQueryLevels(s%d))" :
			dim == 5 || dim == 8 ? "ivec4(textureSize(s%d, (%s).x), textureQueryLevels(s%d))" : "ivec4(textureSize(s%d, (%s).x), 0, textureQueryLevels(s%d))";
		snprintf(b, sizeof b, sz, u, a, u);
		int mode = tok >> 11 & 3;
		for (int i = 0; i < 4; i++) d[i] = XYZW[o[2].swz[i]];
		d[4] = 0;
		if (mode == 2) { snprintf(e, sizeof e, "(%s).%s", b, d); dst(x, &o[0], 'i', e, false); }
		else { D('f', "(%s(%s)).%s", mode == 1 ? "1.0 / vec4" : "vec4", b, d); }
		break; }
	case 62: ligne(x, x->s->type < 2 ? "sortir(); return;" : "return;"); break;
	case 63: ligne(x, x->s->type < 2 ? "if ((%s).x %s 0u) { sortir(); return; }" : "if ((%s).x %s 0u) return;", a, COND); break;
	case 9: case 118: ligne(x, "EndPrimitive();"); break;
	case 19: case 117: ligne(x, "sortir(); EmitVertex();"); break;
	case 20: case 119: ligne(x, "sortir(); EmitVertex(); EndPrimitive();"); break;
	case 121: { // bufinfo
		int t = o[1].idx[0].n;
		char m[16];
		bool brut = o[1].type == R_UAV ? x->uav_genre[t & 7] != 1 : x->res_dim[t & 127] >= 11;
		if (brut) { memoire(x, &o[1], m); uint32_t pas = pas_memoire(x, &o[1]); snprintf(e, sizeof e, "uvec4(uint(%s.length()) * 4u / %uu)", m, pas ? pas : 1); }
		else if (o[1].type == R_UAV) { x->s->uav_images |= 1u << (t & 7); snprintf(e, sizeof e, "uvec4(imageSize(u%d))", t & 7); }
		else snprintf(e, sizeof e, "uvec4(textureSize(s%d))", paire(x, t, 255, false));
		dst(x, &o[0], 'u', e, false);
		break; }
	case 163: case 164: { // ld_uav_typed, store_uav_typed
		int k = code == 163 ? 2 : 0, u = o[k].idx[0].n & 7, type = x->uav_type[u];
		char p[400];
		I(1, a);
		snprintf(p, sizeof p, coords_image(x->uav_dim[u]), a);
		x->s->uav_images |= 1u << u;
		if (code == 163) {
			x->s->uav_lue[u] = type == 3 ? 'i' : type == 4 ? 'u' : 'f';
			for (int i = 0; i < 4; i++) d[i] = XYZW[o[2].swz[i]];
			d[4] = 0;
			snprintf(e, sizeof e, "(imageLoad(u%d, %s)).%s", u, p, d);
			dst(x, &o[0], type == 3 ? 'i' : type == 4 ? 'u' : 'f', e, false);
		} else {
			src(x, &o[2], type == 3 ? 'i' : type == 4 ? 'u' : 'f', b, sizeof b);
			ligne(x, "imageStore(u%d, %s, %s);", u, p, b);
		}
		break; }
	case 165: charge_mem(x, &o[0], &o[1], NULL, &o[2], sat); break;
	case 166: range_mem(x, &o[0], &o[1], NULL, &o[2]); break;
	case 167: charge_mem(x, &o[0], &o[1], &o[2], &o[3], sat); break;
	case 168: range_mem(x, &o[0], &o[1], &o[2], &o[3]); break;
	case 169: case 170: case 171: case 173: case 174: case 175: case 176: case 177: {
		static const char *const op[] = {"And", "Or", "Xor", "", "Add", "iMax", "iMin", "Max", "Min"};
		atomique(x, NULL, &o[0], &o[1], NULL, &o[2], op[code - 169]);
		break; }
	case 172: atomique(x, NULL, &o[0], &o[1], &o[2], &o[3], ""); break;
	case 180: case 181: case 182: case 183: case 184: case 186: case 187: case 188: case 189: {
		static const char *const op[] = {"Add", "And", "Or", "Xor", "Exchange", "", "iMax", "iMin", "Max", "Min"};
		atomique(x, &o[0], &o[1], &o[2], NULL, &o[3], op[code - 180]);
		break; }
	case 185: atomique(x, &o[0], &o[1], &o[2], &o[3], &o[4], ""); break;
	case 190: { // sync : memoire puis barriere des fils
		int f = tok >> 11 & 15;
		if (f & 2) ligne(x, "memoryBarrierShared();");
		if (f & 12) ligne(x, "memoryBarrier();");
		if (f & 1) ligne(x, "barrier();");
		break; }
	case 64: UN(F, 'f', "roundEven(%s)"); break;
	case 65: UN(F, 'f', "floor(%s)"); break;
	case 66: UN(F, 'f', "ceil(%s)"); break;
	case 67: UN(F, 'f', "trunc(%s)"); break;
	case 68: UN(F, 'f', "inversesqrt(%s)"); break;
	case 69: case 70: case 71: case 72: case 73: case 74: case 109: case 126: { // sample*, gather4*
		F(1, a);
		int t = o[2].idx[0].n, s = o[3].idx[0].n & 15, dim = x->res_dim[t & 127];
		bool cmp = code == 70 || code == 71 || code == 126;
		int u = paire(x, t, s, cmp);
		const char *cc = coords(dim);
		snprintf(b, sizeof b, "(%s).%s", a, cc);
		if ((off[0] || off[1]) && (dim == 3 || dim == 8)) { // decalage en texels
			snprintf(c, sizeof c, "%s + vec%d(vec2(%d,%d) / vec2(textureSize(s%d, 0).xy)%s)", b, dim == 8 ? 3 : 2, off[0], off[1], u, dim == 8 ? ", 0.0" : "");
			strcpy(b, c);
		}
		if (cmp) {
			F(4, c);
			int nc = strlen(cc);
			if (dim == 10) snprintf(e, sizeof e, "vec4(texture(s%d, %s, (%s).x))", u, b, c);
			else snprintf(d, sizeof d, "vec%d(%s, (%s).x)", nc + 1, b, c);
			if (dim != 10) {
				if (code == 126) snprintf(e, sizeof e, "textureGather(s%d, %s, (%s).x)", u, b, c);
				else if (code == 71) snprintf(e, sizeof e, dim == 3 || dim == 2 ? "vec4(textureLod(s%d, %s, 0.0))" : "vec4(texture(s%d, %s))", u, d);
				else snprintf(e, sizeof e, "vec4(texture(s%d, %s))", u, d);
			}
		} else if (code == 72) { F(4, c); snprintf(e, sizeof e, "textureLod(s%d, %s, (%s).x)", u, b, c); }
		else if (code == 73) { F(4, c); F(5, d); snprintf(e, sizeof e, "textureGrad(s%d, %s, (%s).%s, (%s).%s)", u, b, c, dim == 5 || dim == 6 ? "xyz" : dim == 2 ? "x" : "xy", d, dim == 5 || dim == 6 ? "xyz" : dim == 2 ? "x" : "xy"); }
		else if (code == 74) { F(4, c); snprintf(e, sizeof e, x->s->type ? "textureLod(s%d, %s, 0.0 * (%s).x)" : "texture(s%d, %s, (%s).x)", u, b, c); }
		else if (code == 109) snprintf(e, sizeof e, "textureGather(s%d, %s, %d)", u, b, o[3].swz[0]);
		else snprintf(e, sizeof e, x->s->type ? "textureLod(s%d, %s, 0.0)" : "texture(s%d, %s)", u, b);
		char f[1500], sw[5];
		for (int i = 0; i < 4; i++) sw[i] = XYZW[o[2].swz[i]];
		sw[4] = 0;
		snprintf(f, sizeof f, "(%s).%s", e, sw);
		int k = x->res_type[t & 127];
		dst(x, &o[0], cmp ? 'f' : k == 3 ? 'i' : k == 4 ? 'u' : 'f', f, sat);
		break; }
	case 75: UN(F, 'f', "sqrt(%s)"); break;
	case 76: I(0, a); ligne(x, "switch ((%s).x) {", a); x->indent++; break;
	case 77: // sincos : sinus, cosinus
		F(2, a);
		ligne(x, "{ vec4 an = %s;", a);
		dst(x, &o[0], 'f', "sin(an)", sat);
		dst(x, &o[1], 'f', "cos(an)", sat);
		ligne(x, "}");
		break;
	case 78: // udiv : quotient, reste
		U(2, a); U(3, b);
		ligne(x, "{ uvec4 nu = %s, de = %s, z = uvec4(equal(de, uvec4(0u))) * 0xffffffffu;", a, b);
		dst(x, &o[0], 'u', "(nu / max(de, uvec4(1u))) | z", false);
		dst(x, &o[1], 'u', "(nu % max(de, uvec4(1u))) | z", false);
		ligne(x, "}");
		break;
	case 79: CMP(U, "lessThan"); break;
	case 80: CMP(U, "greaterThanEqual"); break;
	case 82: U(1, a); U(2, b); U(3, c); D('u', "%s * %s + %s", a, b, c); break;
	case 83: BIN(U, 'u', "max(%s, %s)"); break;
	case 84: BIN(U, 'u', "min(%s, %s)"); break;
	case 85: BIN(U, 'u', "%s >> (%s & 31u)"); break;
	case 86: UN(U, 'f', "vec4(%s)"); break;
	case 87: BIN(U, 'u', "%s ^ %s"); break;
	case 129: UN(F, 'f', "1.0 / (%s)"); break;
	case 130: F(1, a); D('u', "uvec4(packHalf2x16(vec2((%s).x, 0.0)), packHalf2x16(vec2((%s).y, 0.0)), packHalf2x16(vec2((%s).z, 0.0)), packHalf2x16(vec2((%s).w, 0.0)))", a, a, a, a); break;
	case 131: U(1, a); D('f', "vec4(unpackHalf2x16((%s).x).x, unpackHalf2x16((%s).y).x, unpackHalf2x16((%s).z).x, unpackHalf2x16((%s).w).x)", a, a, a, a); break;
	case 134: UN(U, 'u', "uvec4(bitCount(%s))"); break;
	case 135: UN(U, 'i', "mix(31 - findMSB(%1$s), ivec4(-1), equal(findMSB(%1$s), ivec4(-1)))"); break;
	case 136: UN(U, 'i', "findLSB(%s)"); break;
	case 138: case 139: { // ubfe, ibfe : largeur, decalage, source
		const char *f = "bitfieldExtract(%s, %s, %s)";
		U(1, a); U(2, b);
		if (code == 139) I(3, c); else U(3, c);
		ligne(x, "{ uvec4 w = %s & 31u, q = %s & 31u; %s v3 = %s;", a, b, code == 139 ? "ivec4" : "uvec4", c);
		snprintf(e, sizeof e, "%svec4(", code == 139 ? "i" : "u");
		for (int i = 0; i < 4; i++) { snprintf(d, sizeof d, f, i == 0 ? "v3.x" : i == 1 ? "v3.y" : i == 2 ? "v3.z" : "v3.w", i == 0 ? "int(q.x)" : i == 1 ? "int(q.y)" : i == 2 ? "int(q.z)" : "int(q.w)", i == 0 ? "int(w.x)" : i == 1 ? "int(w.y)" : i == 2 ? "int(w.z)" : "int(w.w)"); strcat(e, d); if (i < 3) strcat(e, ", "); }
		strcat(e, ")");
		dst(x, &o[0], code == 139 ? 'i' : 'u', e, false);
		ligne(x, "}");
		break; }
	case 141: UN(U, 'u', "bitfieldReverse(%s)"); break;
	default:
		fprintf(stderr, "passerelle : instruction de shader Direct3D non traduite (%d)\n", code);
		return false;
	}
	return x->ok;
}

// --- declarations et assemblage ------------------------------------------------------------------
static bool declaration(Tr *x, uint32_t tok, const uint32_t *p, const uint32_t *fin) {
	int code = tok & 0x7ff;
	Op o;
	x->npool = 0;
	Shader *s = x->s;
	switch (code) {
	case 88: { // dcl_resource
		if (!lire_op(x, &p, &o) || p >= fin) return false;
		int t = o.idx[0].n & 127;
		x->res_dim[t] = tok >> 11 & 31;
		x->res_type[t] = *p & 15;
		return true; }
	case 89: // dcl_constantbuffer
		if (!lire_op(x, &p, &o)) return false;
		if (o.idx[0].n < 16) s->cb[o.idx[0].n] = o.idx[1].n ? imin(o.idx[1].n, 4096) : 4096;
		return true;
	case 90: // dcl_sampler
		if (!lire_op(x, &p, &o)) return false;
		if (o.idx[0].n < 16) x->samp_cmp[o.idx[0].n] = (tok >> 11 & 15) == 1;
		return true;
	case 98: case 99: case 100: // dcl_input_ps*
		if (!lire_op(x, &p, &o)) return false;
		if (o.idx[0].n < 32) x->entree_sys[o.idx[0].n] |= (tok >> 11 & 15) << 8 | (p < fin ? *p & 255 : 0);
		return true;
	case 95: case 96: case 97:
		if (!lire_op(x, &p, &o)) return false;
		if (o.type == R_INPUT && o.dim == 1 && o.idx[0].n < 32 && code != 95 && p < fin) x->entree_sys[o.idx[0].n] |= *p & 255;
		return true;
	case 101: case 102: case 103:
		if (!lire_op(x, &p, &o)) return false;
		if (o.type == R_ODEPTH) x->profondeur = true;
		else if (code != 101 && o.idx[0].n < 32 && p < fin) x->sortie_sys[o.idx[0].n] = *p & 255;
		return true;
	case 104: x->ntemps = p < fin ? imin(*p, 4096) : 0; return true;
	case 92: x->gs_sortie = tok >> 11 & 127; return true;
	case 93: x->gs_entree = tok >> 11 & 63; return true;
	case 94: x->gs_max = p < fin ? imin(*p, 1024) : 0; return true;
	case 206: x->gs_instances = p < fin ? *p : 0; return true;
	case 143: return true; // dcl_stream
	case 155: // dcl_thread_group
		if (p + 3 > fin) return false;
		texte(&x->d, "layout(local_size_x = %u, local_size_y = %u, local_size_z = %u) in;\n", p[0], p[1], p[2]);
		return true;
	case 156: case 157: case 158: { // dcl_uav_*
		if (!lire_op(x, &p, &o)) return false;
		int u = o.idx[0].n & 7;
		x->uav_genre[u] = code - 155;
		if (code == 156) { x->uav_dim[u] = tok >> 11 & 31; x->uav_type[u] = p < fin ? *p & 15 : 5; }
		if (code == 158) x->uav_pas[u] = p < fin ? *p : 4;
		return true; }
	case 159: case 160: { // dcl_tgsm : brut (octets) ou structure (pas, nombre)
		if (!lire_op(x, &p, &o) || p >= fin) return false;
		int g = o.idx[0].n & 63;
		uint64_t mots = code == 159 ? p[0] / 4 : p + 2 <= fin ? (uint64_t)p[0] * p[1] / 4 : 0;
		if (code == 160) x->tgsm_pas[g] = p[0];
		if (!mots || mots > 1u << 20) return false;
		texte(&x->d, "shared uint g%d[%u];\n", g, (unsigned)mots);
		return true; }
	case 161: case 162: { // dcl_resource_raw / structured
		if (!lire_op(x, &p, &o)) return false;
		int t = o.idx[0].n & 127;
		x->res_dim[t] = code - 150;
		if (code == 162) x->res_pas[t] = p < fin ? *p : 4;
		return true; }
	case 105: // dcl_indexableTemp : numero, taille, composantes
		if (p + 2 > fin) return false;
		texte(&x->d, "vec4 x%u[%u];\n", p[0], imin(p[1], 4096));
		return true;
	case 106: if (tok >> 11 & 4) texte(&x->d, "#define TOT 1\n"); return true; // drapeaux globaux
	default:
		if (code >= 88 && code <= 106) return true;
		fprintf(stderr, "passerelle : declaration de shader Direct3D non prise en charge (%d)\n", code);
		return false;
	}
}
static void icb(Tr *x, const uint32_t *p, uint32_t n) {
	texte(&x->d, "const vec4 icb[%u] = vec4[](", n / 4);
	for (uint32_t i = 0; i + 3 < n; i += 4) texte(&x->d, "%suintBitsToFloat(uvec4(%uu,%uu,%uu,%uu))", i ? "," : "", p[i], p[i + 1], p[i + 2], p[i + 3]);
	texte(&x->d, ");\n");
}
static void assemble(Tr *x) {
	Shader *s = x->s;
	Texte g = {0};
	bool vs = s->type == 1, ps = s->type == 0, gs = s->type == 2, cs = s->type == 5;
	char e_ = "pvg..c"[s->type];
	texte(&g, "#version 450 core\n#extension GL_ARB_shader_draw_parameters : enable\n");
	if (ps) texte(&g, "layout(location = 0) out vec4 cible[8];\n");
	int sommets = 0;
	if (gs) {
		static const char *const entree[] = {"", "points", "lines", "triangles", "", "", "lines_adjacency", "triangles_adjacency"};
		static const int nb[] = {0, 1, 2, 3, 0, 0, 4, 6};
		int k = x->gs_entree < 8 ? x->gs_entree : 0;
		sommets = nb[k];
		if (!sommets) { k = 3; sommets = 3; }
		texte(&g, "layout(%s) in;\n", entree[k]);
		if (x->gs_instances > 1) texte(&g, "layout(invocations = %d) in;\n", x->gs_instances);
		texte(&g, "layout(%s, max_vertices = %d) out;\n", x->gs_sortie == 1 ? "points" : x->gs_sortie == 3 ? "line_strip" : "triangle_strip", x->gs_max ? x->gs_max : 1);
	}
	for (int i = 0; i < 16; i++) if (s->cb[i]) texte(&g, "layout(std140, binding = %d) uniform CB%d%c { vec4 %ccb%d[%d]; };\n", base_cb(s->type) + i, i, e_, e_, i, s->cb[i]);
	for (int i = 0; i < s->npaire; i++) {
		char t[32];
		texte(&g, "layout(binding = %d) uniform %s s%d;\n", base_tex(s->type) + i, echantillonneur(x, s->paire[i].t, s->paire[i].comparaison, t), i);
	}
	for (int u = 0; u < 8; u++) {
		if (s->uav_tampons >> u & 1) texte(&g, "layout(std430, binding = %d) coherent buffer U%d { uint u%d[]; };\n", u, u, u);
		if (!(s->uav_images >> u & 1) && !(x->uav_genre[u] == 1 && s->uav_lue[u])) continue;
		s->uav_images |= 1u << u;
		static const char *const forme[] = {"2D", "Buffer", "1D", "2D", "2DMS", "3D", "Cube", "1DArray", "2DArray"};
		const char *t = x->uav_type[u] == 3 ? "i" : x->uav_type[u] == 4 ? "u" : "";
		char l = s->uav_lue[u];
		texte(&g, "layout(%sbinding = %d) %suniform %simage%s u%d;\n", !l ? "" : l == 'i' ? "r32i, " : l == 'u' ? "r32ui, " : "r32f, ", u, l ? "coherent " : "writeonly ", t, forme[x->uav_dim[u] % 9], u);
	}
	for (int t = 0; t < 24; t++) if (s->srv_tampons >> t & 1) texte(&g, "layout(std430, binding = %d) readonly buffer T%d { uint t%d[]; };\n", 8 + t, t, t);
	if (cs) texte(&g, "vec4 idFil, idGroupe, idLocal, idRang;\n");
	if (gs) texte(&g, "vec4 idPrim;\n");
	// entrees : attributs du sommet, ou sorties du sommet a la meme position pour le pixel
	uint32_t vus = 0, plats = 0;
	for (int i = 0; i < s->nentree; i++) {
		const Semantique *e = &s->entree[i];
		int r = e->registre;
		if (r < 0 || r >= 32 || vus >> r & 1 || e->systeme) continue;
		vus |= 1u << r;
		if (vs) {
			texte(&g, "layout(location = %d) in %s a%d;\n", r, e->type == 1 ? "uvec4" : e->type == 2 ? "ivec4" : "vec4", r);
			s->entrees_vs_lues |= 1u << r;
		} else if (gs) texte(&g, "layout(location = %d) in vec4 a%d[];\n", r, r);
		else if (ps) {
			int mode = x->entree_sys[r] >> 8;
			bool plat = mode == 1 || e->type != 3;
			texte(&g, "layout(location = %d) %s%sin vec4 a%d;\n", r, plat ? "flat " : "", mode == 4 || mode == 5 || mode == 7 ? "noperspective " : "", r);
			if (plat) plats |= 1u << r;
		}
	}
	for (int i = 0; (vs || gs) && i < s->nsortie; i++) {
		const Semantique *e = &s->sortie[i];
		if (e->registre < 0 || e->registre >= 32 || e->systeme) continue;
		bool deja = false;
		for (int k = 0; k < i; k++) deja |= s->sortie[k].registre == e->registre && !s->sortie[k].systeme;
		// « flat » doit etre dit des deux cotes : les sorties entieres le sont toujours
		if (!deja) texte(&g, "layout(location = %d) %sout vec4 b%d;\n", e->registre, e->type != 3 ? "flat " : "", e->registre);
	}
	if (gs) texte(&g, "vec4 v[%d][32];\n", sommets); else texte(&g, "vec4 v[32];\n");
	texte(&g, "vec4 o[32];\nvec4 prof;\n");
	for (int i = 0; i < x->ntemps; i++) texte(&g, "vec4 r%d;\n", i);
	texte(&g, "%.*s", (int)x->d.n, x->d.p ? x->d.p : "");
	texte(&g, "void sortir() {\n");
	if (vs || gs) {
		for (int i = 0; i < s->nsortie; i++) {
			const Semantique *e = &s->sortie[i];
			int r = e->registre;
			if (r < 0 || r >= 32) continue;
			if (e->systeme == 1) texte(&g, " gl_Position = o[%d];\n", r);
			else if (gs && (e->systeme == 4 || e->systeme == 5 || e->systeme == 7)) texte(&g, " %s = floatBitsToInt(o[%d].x);\n", e->systeme == 4 ? "gl_Layer" : e->systeme == 5 ? "gl_ViewportIndex" : "gl_PrimitiveID", r);
			else if (!e->systeme) texte(&g, " b%d = o[%d];\n", r, r);
		}
	} else if (ps) {
		for (int i = 0; i < s->nsortie; i++) {
			int r = s->sortie[i].registre;
			if (r >= 0 && r < 8) texte(&g, " cible[%d] = o[%d];\n", r, r);
		}
		if (x->profondeur) texte(&g, " gl_FragDepth = prof.x;\n");
	}
	texte(&g, "}\nvoid corps() {\n");
	texte(&g, "%.*s", (int)x->c.n, x->c.p ? x->c.p : "");
	texte(&g, "}\nvoid main() {\n");
	if (cs) texte(&g, " idFil = uintBitsToFloat(uvec4(gl_GlobalInvocationID, 0u)); idGroupe = uintBitsToFloat(uvec4(gl_WorkGroupID, 0u));\n"
		" idLocal = uintBitsToFloat(uvec4(gl_LocalInvocationID, 0u)); idRang = uintBitsToFloat(uvec4(gl_LocalInvocationIndex));\n");
	if (gs) texte(&g, " idPrim = uintBitsToFloat(uvec4(uint(gl_PrimitiveIDIn)));\n");
	for (int i = 0; gs && i < s->nentree; i++) {
		const Semantique *e = &s->entree[i];
		int r = e->registre;
		if (r < 0 || r >= 32) continue;
		for (int k = 0; k < sommets; k++) {
			if (e->systeme == 1) texte(&g, " v[%d][%d] = gl_in[%d].gl_Position;\n", k, r, k);
			else if (!e->systeme) texte(&g, " v[%d][%d] = a%d[%d];\n", k, r, r, k);
		}
	}
	for (int i = 0; !gs && !cs && i < s->nentree; i++) {
		const Semantique *e = &s->entree[i];
		int r = e->registre;
		if (r < 0 || r >= 32) continue;
		char sw[5];
		int k = 0;
		for (int c = 0; c < 4; c++) if (e->masque >> c & 1) sw[k++] = XYZW[c];
		sw[k] = 0;
		if (e->systeme == 1 && !vs) texte(&g, " v[%d] = vec4(gl_FragCoord.xyz, 1.0 / gl_FragCoord.w);\n", r);
		else if (e->systeme == 6) texte(&g, " v[%d].%s = vec4(uintBitsToFloat(uint(gl_VertexID - gl_BaseVertexARB))).%s;\n", r, sw, sw);
		else if (e->systeme == 8) texte(&g, " v[%d].%s = vec4(uintBitsToFloat(uint(gl_InstanceID))).%s;\n", r, sw, sw);
		else if (e->systeme == 9) texte(&g, " v[%d].%s = vec4(uintBitsToFloat(gl_FrontFacing ? 0xffffffffu : 0u)).%s;\n", r, sw, sw);
		else if (!e->systeme && vs) texte(&g, " v[%d] = %s(a%d);\n", r, e->type == 1 ? "uintBitsToFloat" : e->type == 2 ? "intBitsToFloat" : "vec4", r);
		else if (!e->systeme) texte(&g, " v[%d] = a%d;\n", r, r);
	}
	texte(&g, s->type < 2 ? " corps();\n sortir();\n}\n" : " corps();\n}\n");
	s->glsl = g.p;
}
bool dxbc_traduit(const void *code, size_t taille, Shader *s) {
	const uint8_t *f = code;
	memset(s, 0, sizeof *s);
	if (taille < 32 || memcmp(f, "DXBC", 4) || u32(f + 24) > taille) return false;
	uint32_t total = u32(f + 24), n = u32(f + 28);
	const uint8_t *prog = NULL;
	uint32_t prog_n = 0;
	for (uint32_t i = 0; i < n && i < 32 && 32 + 4 * i + 4 <= total; i++) {
		uint32_t at = u32(f + 32 + 4 * i);
		if (at + 8 > total || at + 8 < at) return false;
		const uint8_t *c = f + at;
		uint32_t sz = u32(c + 4);
		if (sz > total - at - 8) return false;
		if (!memcmp(c, "SHDR", 4) || !memcmp(c, "SHEX", 4)) { prog = c + 8; prog_n = sz / 4; }
		else if (!memcmp(c, "ISGN", 4)) s->nentree = signature(c + 8, sz, s->entree, 24);
		else if (!memcmp(c, "ISG1", 4)) s->nentree = signature(c + 8, sz, s->entree, 32);
		else if (!memcmp(c, "OSGN", 4)) s->nsortie = signature(c + 8, sz, s->sortie, 24);
		else if (!memcmp(c, "OSG5", 4)) s->nsortie = signature(c + 8, sz, s->sortie, 28);
		else if (!memcmp(c, "OSG1", 4)) s->nsortie = signature(c + 8, sz, s->sortie, 32);
	}
	if (!prog || prog_n < 2) return false;
	uint32_t *t = malloc(prog_n * 4);
	memcpy(t, prog, prog_n * 4);
	Tr *x = calloc(1, sizeof *x);
	x->s = s; x->ok = true;
	s->type = t[0] >> 16;
	bool ok = s->type == 0 || s->type == 1 || s->type == 2 || s->type == 5;
	if (!ok) fprintf(stderr, "passerelle : shaders de tessellation non pris en charge\n");
	uint32_t len = t[1] < prog_n ? t[1] : prog_n;
	for (uint32_t i = 2; ok && i < len;) {
		uint32_t tok = t[i], op = tok & 0x7ff, l = tok >> 24 & 127;
		if (op == 53) { // donnees : tampon constant integre
			l = i + 1 < len ? t[i + 1] : 0;
			if (l < 2 || l > len - i) { ok = false; break; }
			if ((tok >> 11) == 3) icb(x, t + i + 2, l - 2);
			i += l;
			continue;
		}
		if (!l || l > len - i) { ok = false; break; }
		const uint32_t *p = t + i + 1, *fin = t + i + l;
		x->fin = fin;
		int8_t off[3] = {0, 0, 0};
		uint32_t e = tok;
		while (e >> 31 && p < fin) { // codes etendus : decalage de texels
			e = *p++;
			if ((e & 63) == 1) for (int k = 0; k < 3; k++) { int v = e >> (9 + 4 * k) & 15; off[k] = v > 7 ? v - 16 : v; }
		}
		ok = (op >= 88 && op <= 106) || (op >= 143 && op <= 162) || op == 206 ? declaration(x, tok, p, fin) : instruction(x, tok, p, fin, off);
		i += l;
	}
	if (ok) assemble(x);
	free(x->d.p); free(x->c.p); free(x); free(t);
	return ok;
}
