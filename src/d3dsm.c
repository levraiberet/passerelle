// Traduction des shaders Direct3D 9 (jeux d'instructions 1.x a 3.0, suite de mots) vers GLSL 4.50.
// Lien sommet-pixel par semantique, sur des emplacements fixes (lv[]) partages avec le pipeline fixe de d3d9.c.
#include "d3d.h"
#include <stdarg.h>

// emplacement d'un attribut de sommet ou d'une interpolation, d'apres l'usage et l'indice
int sm_attribut(int usage, int indice) {
	switch (usage) {
	case 0: case 9: return indice ? 14 : 0; // position
	case 3: return indice ? 15 : 1;         // normale
	case 10: return indice ? 3 : 2;         // couleurs
	case 5: return indice < 8 ? 4 + indice : -1;
	case 1: return 12;
	case 2: return 13;
	case 6: return 14;
	case 7: return 15;
	default: return -1;
	}
}
int sm_interpolation(int usage, int indice) {
	switch (usage) {
	case 10: return indice < 2 ? indice : -1;
	case 5: return indice < 8 ? 2 + indice : -1;
	case 11: return 10;
	case 3: return 11;
	case 6: return 12;
	case 7: return 13;
	case 0: return indice ? 14 : -1;
	default: return -1;
	}
}
typedef struct {
	const uint32_t *t, *fin;
	Texte c, d;
	Shader *s;
	int ver, indent, boucle;
	bool vs, ok;
	uint32_t defs[8];        // constantes definies dans le shader
	float def[256][4];
	int in_usage[16][2];     // ps 3.0 : v# -> usage, indice
	int out_usage[16][2];    // vs 3.0 : o# -> usage, indice
	uint32_t sorties, entrees;
	bool relatif;
} Sm;
typedef struct { int type, num, mask, mod, swz, shift, rel, rel_type, rel_num, rel_comp; } Par;
static const char *const C = "xyzw";

static Par lire(Sm *x, const uint32_t **p, bool dest) {
	Par r = {0};
	if (*p >= x->fin) { x->ok = false; return r; }
	uint32_t a = *(*p)++;
	r.type = (a >> 28 & 7) | (a >> 8 & 0x18);
	r.num = a & 0x7ff;
	if (dest) { r.mask = a >> 16 & 15; r.mod = a >> 20 & 15; r.shift = a >> 24 & 15; }
	else { r.swz = a >> 16 & 255; r.mod = a >> 24 & 15; }
	if (a & 0x2000) {
		r.rel = 1;
		if (x->ver >= 2 && *p < x->fin) {
			uint32_t b = *(*p)++;
			r.rel_type = (b >> 28 & 7) | (b >> 8 & 0x18);
			r.rel_num = b & 0x7ff;
			r.rel_comp = b >> 16 & 3;
		} else { r.rel_type = 3; }
	}
	return r;
}
static void ligne(Sm *x, const char *fmt, ...) {
	char b[1800];
	va_list ap;
	va_start(ap, fmt);
	vsnprintf(b, sizeof b, fmt, ap);
	va_end(ap);
	texte(&x->c, "%*s%s\n", x->indent + 1, "", b);
}
static bool defini(Sm *x, int i) { return i < 256 && x->defs[i / 32] >> (i % 32) & 1; }
static void nom(Sm *x, const Par *r, char *o, size_t n) {
	char rel[40] = "";
	if (r->rel) {
		if (r->rel_type == 15) snprintf(rel, sizeof rel, " + aL");
		else snprintf(rel, sizeof rel, " + a0.%c", C[r->rel_comp]);
	}
	switch (r->type) {
	case 0: snprintf(o, n, "r%d", r->num & 31); break;
	case 1:
		if (r->rel) snprintf(o, n, "v[(%d%s) & 15]", r->num, rel);
		else snprintf(o, n, "v[%d]", r->num & 15);
		break;
	case 2: case 11: case 12: case 13: {
		int i = r->num + (r->type == 2 ? 0 : (r->type - 10) * 2048);
		if (!r->rel && defini(x, i)) snprintf(o, n, "vec4(uintBitsToFloat(uvec4(%uu,%uu,%uu,%uu)))", ((uint32_t *)x->def[i])[0], ((uint32_t *)x->def[i])[1], ((uint32_t *)x->def[i])[2], ((uint32_t *)x->def[i])[3]);
		else if (r->rel) snprintf(o, n, "c[clamp(%d%s, 0, 255)]", i, rel);
		else snprintf(o, n, "c[%d]", i & 255);
		break; }
	case 3:
		if (x->vs) snprintf(o, n, "a0f");
		else snprintf(o, n, "t[%d]", r->num & 7);
		break;
	case 4: snprintf(o, n, r->num == 0 ? "oPos" : r->num == 1 ? "oFog" : "oPts"); break;
	case 5: snprintf(o, n, "lv[%d]", r->num & 1); break;
	case 6:
		if (x->ver >= 3) {
			if (r->rel) snprintf(o, n, "o[(%d%s) & 15]", r->num, rel);
			else snprintf(o, n, "o[%d]", r->num & 15);
		} else snprintf(o, n, "lv[%d]", 2 + (r->num & 7));
		break;
	case 7: snprintf(o, n, "ic[%d]", r->num & 15); break;
	case 8: snprintf(o, n, "cible[%d]", r->num & 3); break;
	case 9: snprintf(o, n, "prof"); break;
	case 10: snprintf(o, n, "s%d", r->num & 15); break;
	case 14: snprintf(o, n, "bc[%d]", r->num & 15); break;
	case 15: snprintf(o, n, "vec4(float(aL))"); break;
	case 17: snprintf(o, n, r->num ? "vFace" : "vPos"); break;
	default: snprintf(o, n, "vec4(0.0)");
	}
}
static void src(Sm *x, const Par *r, char *o, size_t n) {
	char b[200], v[230];
	nom(x, r, b, sizeof b);
	char s[5];
	for (int i = 0; i < 4; i++) s[i] = C[r->swz >> (2 * i) & 3];
	s[4] = 0;
	snprintf(v, sizeof v, "%s.%s", b, s);
	switch (r->mod) {
	case 1: snprintf(o, n, "(-%s)", v); break;
	case 2: snprintf(o, n, "(%s - 0.5)", v); break;
	case 3: snprintf(o, n, "(0.5 - %s)", v); break;
	case 4: snprintf(o, n, "(%s * 2.0 - 1.0)", v); break;
	case 5: snprintf(o, n, "(1.0 - %s * 2.0)", v); break;
	case 6: snprintf(o, n, "(1.0 - %s)", v); break;
	case 7: snprintf(o, n, "(%s * 2.0)", v); break;
	case 8: snprintf(o, n, "(%s * -2.0)", v); break;
	case 9: snprintf(o, n, "(%s / %s.z)", v, b); break;
	case 10: snprintf(o, n, "(%s / %s.w)", v, b); break;
	case 11: snprintf(o, n, "abs(%s)", v); break;
	case 12: snprintf(o, n, "(-abs(%s))", v); break;
	case 13: snprintf(o, n, "(!%s)", v); break;
	default: snprintf(o, n, "%s", v);
	}
}
static void dst(Sm *x, const Par *r, const char *e) {
	char o[200], m[6], v[1500];
	nom(x, r, o, sizeof o);
	int k = 0;
	for (int i = 0; i < 4; i++) if (r->mask >> i & 1) m[k++] = C[i];
	m[k] = 0;
	const char *sh = r->shift == 1 ? " * 2.0" : r->shift == 2 ? " * 4.0" : r->shift == 3 ? " * 8.0" : r->shift == 15 ? " * 0.5" : r->shift == 14 ? " * 0.25" : r->shift == 13 ? " * 0.125" : "";
	if (r->mod & 1) snprintf(v, sizeof v, "clamp(vec4(%s)%s, 0.0, 1.0)", e, sh);
	else snprintf(v, sizeof v, "vec4(%s)%s", e, sh);
	if (r->type == 3 && x->vs) ligne(x, "a0.%s = ivec4(floor(%s + 0.5)).%s;", m, v, m); // mova et mov a0
	else if (r->type == 9) ligne(x, "prof = (%s).x;", v);
	else if (r->type == 4 && r->num) ligne(x, "%s = (%s).x;", o, v);
	else ligne(x, "%s.%s = (%s).%s;", o, m, v, m);
}
static void usage_decl(Sm *x, const Par *r, uint32_t jeton) {
	int u = jeton & 31, i = jeton >> 16 & 15;
	if (r->type == 10) { // echantillonneur
		x->s->paire[x->s->npaire].t = r->num; x->s->paire[x->s->npaire].dim = jeton >> 27 & 15; x->s->npaire++;
		return;
	}
	if (r->type == 1) {
		if (x->vs) {
			int a = sm_attribut(u, i);
			Semantique *s = &x->s->entree[x->s->nentree++];
			s->registre = r->num & 15; s->index = i; s->systeme = u; s->type = a;
		} else { x->in_usage[r->num & 15][0] = u + 1; x->in_usage[r->num & 15][1] = i; }
	} else if (r->type == 6 && x->vs && x->ver >= 3) {
		x->out_usage[r->num & 15][0] = u + 1; x->out_usage[r->num & 15][1] = i;
	}
}
static int echantillon_dim(Sm *x, int s) {
	for (int i = 0; i < x->s->npaire; i++) if (x->s->paire[i].t == s) return x->s->paire[i].dim;
	if (x->s->npaire < 32) { x->s->paire[x->s->npaire].t = s; x->s->paire[x->s->npaire].dim = 2; x->s->npaire++; }
	return 2;
}
static const char *const comparaisons[] = {"", ">", "==", ">=", "<", "!=", "<="};

static bool instruction(Sm *x, uint32_t jeton, const uint32_t *p) {
	int code = jeton & 0xffff, drapeaux = jeton >> 16 & 255;
	Par d = {0}, s[4] = {{0}};
	int ns = 0;
	char a[300], b[300], c[300], e[1400];
	static const uint8_t sans_dst[] = {25, 26, 27, 28, 29, 30, 38, 39, 40, 41, 42, 43, 44, 45, 96};
	bool pas_dst = memchr(sans_dst, code, sizeof sans_dst) != NULL;
	bool predit = jeton >> 28 & 1;
	Par pred = {0};
	if (!pas_dst) d = lire(x, &p, true);
	if (predit) pred = lire(x, &p, false);
	while (p < x->fin && ns < 4) s[ns++] = lire(x, &p, false);
	if (ns > 0) src(x, &s[0], a, sizeof a);
	if (ns > 1) src(x, &s[1], b, sizeof b);
	if (ns > 2) src(x, &s[2], c, sizeof c);
	if (predit) { char q[300]; src(x, &pred, q, sizeof q); ligne(x, "if (any(notEqual(%s, vec4(0.0)))) {", q); x->indent++; }
	#define D(...) do { snprintf(e, sizeof e, __VA_ARGS__); dst(x, &d, e); } while (0)
	switch (code) {
	case 0: break;
	case 1: case 46: D("%s", a); break;
	case 2: D("%s + %s", a, b); break;
	case 3: D("%s - %s", a, b); break;
	case 4: D("%s * %s + %s", a, b, c); break;
	case 5: D("%s * %s", a, b); break;
	case 6: D("vec4(d9_inv((%s).x))", a); break;
	case 7: D("vec4(d9_rsq((%s).x))", a); break;
	case 8: D("vec4(dot((%s).xyz, (%s).xyz))", a, b); break;
	case 9: D("vec4(dot(%s, %s))", a, b); break;
	case 10: D("min(%s, %s)", a, b); break;
	case 11: D("max(%s, %s)", a, b); break;
	case 12: D("vec4(lessThan(%s, %s))", a, b); break;
	case 13: D("vec4(greaterThanEqual(%s, %s))", a, b); break;
	case 14: case 78: D("vec4(exp2((%s).x))", a); break;
	case 15: case 79: D("vec4(d9_log((%s).x))", a); break;
	case 16: D("d9_lit(%s)", a); break;
	case 17: D("vec4(1.0, (%s).y * (%s).y, (%s).z, (%s).w)", a, b, a, b); break;
	case 18: D("mix(%s, %s, %s)", c, b, a); break;
	case 19: D("fract(%s)", a); break;
	case 20: case 21: case 22: case 23: case 24: { // produits par une matrice de constantes
		int lignes = code == 20 || code == 22 ? (code == 20 ? 4 : 4) : code == 21 || code == 23 ? 3 : 2;
		if (code == 22) lignes = 4;
		int larg = code == 20 || code == 21 ? 4 : 3;
		if (code == 22) larg = 3;
		if (code == 21) lignes = 3;
		char v[4][300];
		for (int i = 0; i < 4; i++) {
			if (i < lignes) { Par k = s[1]; k.num += i; char t[260]; src(x, &k, t, sizeof t); snprintf(v[i], sizeof v[i], larg == 4 ? "dot(%s, %s)" : "dot((%s).xyz, (%s).xyz)", a, t); }
			else strcpy(v[i], "0.0");
		}
		D("vec4(%s, %s, %s, %s)", v[0], v[1], v[2], v[3]);
		break; }
	case 27: ligne(x, "for (int n%d = 0, aLs = aL; n%d < ic[%d].x; n%d++) { aL = ic[%d].y + n%d * ic[%d].z;", x->boucle, x->boucle, s[1].num & 15, x->boucle, s[1].num & 15, x->boucle, s[1].num & 15); x->boucle++; x->indent++; break;
	case 29: case 39: x->indent--; ligne(x, "}"); break;
	case 38: ligne(x, "for (int n%d = 0; n%d < ic[%d].x; n%d++) {", x->boucle, x->boucle, s[0].num & 15, x->boucle); x->boucle++; x->indent++; break;
	case 40: ligne(x, "if (%s(%s).x != 0.0) {", "", a); x->indent++; break;
	case 41: ligne(x, "if ((%s).x %s (%s).x) {", a, comparaisons[drapeaux % 7], b); x->indent++; break;
	case 42: x->indent--; ligne(x, "} else {"); x->indent++; break;
	case 43: x->indent--; ligne(x, "}"); break;
	case 44: ligne(x, "break;"); break;
	case 45: ligne(x, "if ((%s).x %s (%s).x) break;", a, comparaisons[drapeaux % 7], b); break;
	case 96: ligne(x, "if ((%s).x != 0.0) break;", a); break;
	case 32: D("vec4(d9_pow((%s).x, (%s).x))", a, b); break;
	case 33: D("vec4(cross((%s).xyz, (%s).xyz), 0.0)", a, b); break;
	case 34: D("sign(%s)", a); break;
	case 35: D("abs(%s)", a); break;
	case 36: D("(%s) * d9_rsq(dot((%s).xyz, (%s).xyz))", a, a, a); break;
	case 37: D("vec4(cos((%s).x), sin((%s).x), 0.0, 0.0)", a, a); break;
	case 65: { // texkill : sur le registre de destination
		nom(x, &d, a, sizeof a);
		ligne(x, "if (any(lessThan(%s.xyz, vec3(0.0)))) discard;", a);
		break; }
	case 66: case 95: case 93: { // texld, texldp, texldb, texldl, texldd
		if (x->ver < 2) { // ps 1.x : la destination designe le stage
			int st = d.num & 7;
			char coord[300] = "";
			if (ns) snprintf(coord, sizeof coord, "%s", a);
			else snprintf(coord, sizeof coord, "lv[%d]", 2 + st);
			echantillon_dim(x, st);
			D("texture(s%d, (%s).xy)", st, coord);
			break;
		}
		int st = s[1].num & 15, dim = echantillon_dim(x, st);
		const char *cc = dim == 3 || dim == 4 ? "xyz" : "xy";
		char sw[5];
		for (int i = 0; i < 4; i++) sw[i] = C[s[1].swz >> (2 * i) & 3];
		sw[4] = 0;
		if (code == 95) D("textureLod(s%d, (%s).%s, (%s).w).%s", st, a, cc, a, sw);
		else if (code == 93) { src(x, &s[3], e, sizeof e); char gy[300]; snprintf(gy, sizeof gy, "%s", e); D("textureGrad(s%d, (%s).%s, (%s).%s, (%s).%s).%s", st, a, cc, c, cc, gy, cc, sw); }
		else if (x->vs) D("textureLod(s%d, (%s).%s, 0.0).%s", st, a, cc, sw);
		else if (drapeaux & 1) D("texture(s%d, (%s).%s / (%s).w).%s", st, a, cc, a, sw);
		else if (drapeaux & 2) D("texture(s%d, (%s).%s, (%s).w).%s", st, a, cc, a, sw);
		else D("texture(s%d, (%s).%s).%s", st, a, cc, sw);
		break; }
	case 64: D("vec4(clamp((%s).xyz, 0.0, 1.0), 1.0)", ns ? a : "t[0]"); break;
	case 80: D("mix(%s, %s, greaterThan(%s, vec4(0.5)))", c, b, a); break;
	case 88: D("mix(%s, %s, greaterThanEqual(%s, vec4(0.0)))", c, b, a); break;
	case 90: D("vec4(dot((%s).xy, (%s).xy) + (%s).x)", a, b, c); break;
	case 91: D("dFdx(%s)", a); break;
	case 92: D("dFdy(%s)", a); break;
	case 94: D("vec4(%s(%s, %s))", drapeaux == 1 ? "greaterThan" : drapeaux == 2 ? "equal" : drapeaux == 3 ? "greaterThanEqual" : drapeaux == 4 ? "lessThan" : drapeaux == 5 ? "notEqual" : "lessThanEqual", a, b); break;
	default:
		fprintf(stderr, "passerelle : instruction de shader Direct3D 9 non traduite (%d)\n", code);
		return false;
	}
	if (predit) { x->indent--; ligne(x, "}"); }
	return x->ok;
}
bool sm_traduit(const uint32_t *code, Shader *h) {
	memset(h, 0, sizeof *h);
	if (!code) return false;
	uint32_t v = code[0];
	if (v >> 16 != 0xfffe && v >> 16 != 0xffff) return false;
	Sm *x = calloc(1, sizeof *x);
	x->s = h; x->ok = true;
	x->vs = v >> 16 == 0xfffe; x->ver = v >> 8 & 255;
	h->type = x->vs;
	const uint32_t *p = code + 1;
	for (int n = 0; x->ok && n < 8192; n++) {
		uint32_t j = *p;
		if (j == 0x0000ffff) break;
		if ((j & 0xffff) == 0xfffe) { p += 1 + (j >> 16 & 0x7fff); continue; }
		int op = j & 0xffff, len = j >> 24 & 15;
		if (x->ver < 2) { // pas de longueur avant le 2.0 : les parametres ont le bit 31
			len = 0;
			if (op == 81) len = 5;
			else if (op == 31) len = 2;
			else while (p[1 + len] & 0x80000000u && len < 8) len++;
		}
		x->t = p + 1; x->fin = p + 1 + len;
		const uint32_t *q = p + 1;
		if (op == 81 || op == 48) { // def, defi
			Par d = lire(x, &q, true);
			int i = d.num & 255;
			if (op == 81) { memcpy(x->def[i], q, 16); x->defs[i / 32] |= 1u << (i % 32); }
			else texte(&x->d, "const ivec4 idef%d = ivec4(int(%uu), int(%uu), int(%uu), int(%uu));\n#define IDEF%d\n", i & 15, q[0], q[1], q[2], q[3], i & 15);
			if (op == 48) ligne(x, "ic[%d] = idef%d;", i & 15, i & 15);
		} else if (op == 47) { Par d = lire(x, &q, true); ligne(x, "bc[%d] = vec4(%u.0);", d.num & 15, q[0] ? 1u : 0u); }
		else if (op == 31) { uint32_t u = *q++; Par d = lire(x, &q, true); usage_decl(x, &d, u); }
		else x->ok &= instruction(x, j, q);
		p += 1 + len;
	}
	if (x->ok) {
		Texte g = {0};
		texte(&g, "#version 450 core\n");
		// les deux etages partagent les noms d'un programme lie : un nom par etage
		texte(&g, "#define c %cc\n#define ic_ %cic\n#define bc_ %cbc\n", x->vs ? 'v' : 'p', x->vs ? 'v' : 'p', x->vs ? 'v' : 'p');
		if (x->vs) for (int i = 0; i < h->npaire; i++) texte(&g, "#define s%d vs%d\n", h->paire[i].t, h->paire[i].t);
		if (x->vs) texte(&g, "layout(std140, binding = 0) uniform CV { vec4 c[256]; };\nlayout(location = 0) out vec4 lv[16];\nuniform vec2 demi;\n");
		else texte(&g, "layout(std140, binding = 14) uniform CP { vec4 c[256]; };\nlayout(location = 0) in vec4 lv[16];\nlayout(location = 0) out vec4 cible[4];\n"
			"uniform int testAlpha; uniform float refAlpha; uniform int brume; uniform vec3 couleurBrume; uniform vec2 borneBrume;\n");
		texte(&g, "uniform ivec4 ic_[16]; uniform int bc_[16];\n");
		static const char *const types[] = {"sampler2D", "sampler2D", "sampler2D", "samplerCube", "sampler3D"};
		for (int i = 0; i < h->npaire; i++) texte(&g, "layout(binding = %d) uniform %s s%d;\n", (x->vs ? 16 : 0) + h->paire[i].t, types[h->paire[i].dim % 5], h->paire[i].t);
		texte(&g, "ivec4 ic[16]; vec4 bc[16]; ivec4 a0 = ivec4(0); vec4 a0f; int aL = 0;\n"
			"float d9_inv(float v) { return v == 0.0 ? 3.402823e38 : 1.0 / v; }\n"
			"float d9_rsq(float v) { return v == 0.0 ? 3.402823e38 : inversesqrt(abs(v)); }\n"
			"float d9_log(float v) { return v == 0.0 ? -3.402823e38 : log2(abs(v)); }\n"
			"float d9_pow(float a, float b) { return b == 0.0 ? 1.0 : pow(abs(a), b); }\n"
			"vec4 d9_lit(vec4 s) { float p = clamp(s.w, -127.9961, 127.9961); return vec4(1.0, max(s.x, 0.0), s.x > 0.0 && s.y > 0.0 ? pow(s.y, p) : 0.0, 1.0); }\n");
		for (int i = 0; i < 32; i++) texte(&g, "vec4 r%d = vec4(0.0);\n", i);
		if (x->vs) texte(&g, "vec4 v[16]; vec4 o[16]; vec4 oPos = vec4(0.0, 0.0, 0.0, 1.0); float oFog = 1.0; float oPts = 1.0;\n");
		else texte(&g, "vec4 v[16]; vec4 t[8]; vec4 vPos; vec4 vFace; float prof;\n");
		texte(&g, "%.*s", (int)x->d.n, x->d.p ? x->d.p : "");
		if (x->vs) for (int i = 0; i < h->nentree; i++) if (h->entree[i].type >= 0) texte(&g, "layout(location = %d) in vec4 ent%d;\n", h->entree[i].type, i);
		bool prof = x->c.p && strstr(x->c.p, "prof = ");
		texte(&g, "void corps() {\n%.*s}\nvoid main() {\n for (int i = 0; i < 16; i++) { ic[i] = ic_[i]; bc[i] = vec4(bc_[i]); }\n", (int)x->c.n, x->c.p ? x->c.p : "");
		if (x->vs) {
			texte(&g, " for (int i = 0; i < 16; i++) { v[i] = vec4(0.0, 0.0, 0.0, 1.0); o[i] = vec4(0.0); lv[i] = vec4(0.0); }\n lv[0] = vec4(1.0);\n");
			for (int i = 0; i < h->nentree; i++) if (h->entree[i].type >= 0) texte(&g, " v[%d] = ent%d;\n", h->entree[i].registre, i);
			texte(&g, " corps();\n");
			if (x->ver >= 3) {
				for (int i = 0; i < 16; i++) {
					int u = x->out_usage[i][0] - 1, n = x->out_usage[i][1];
					if (u < 0) continue;
					if ((u == 0 || u == 9) && !n) texte(&g, " oPos = o[%d];\n", i);
					else if (sm_interpolation(u, n) >= 0) texte(&g, " lv[%d] = o[%d];\n", sm_interpolation(u, n), i);
				}
			} else texte(&g, " lv[0] = clamp(lv[0], 0.0, 1.0); lv[1] = clamp(lv[1], 0.0, 1.0); lv[10] = vec4(oFog);\n");
			texte(&g, " gl_Position = oPos;\n gl_Position.x += demi.x * oPos.w; gl_Position.y -= demi.y * oPos.w;\n gl_PointSize = oPts;\n}\n");
		} else {
			texte(&g, " vPos = vec4(floor(gl_FragCoord.xy), 0.0, 1.0); vFace = vec4(gl_FrontFacing ? 1.0 : -1.0);\n for (int i = 0; i < 16; i++) v[i] = vec4(0.0);\n");
			if (x->ver >= 3) {
				for (int i = 0; i < 16; i++) {
					int u = x->in_usage[i][0] - 1, n = x->in_usage[i][1];
					if (u >= 0 && sm_interpolation(u, n) >= 0) texte(&g, " v[%d] = lv[%d];\n", i, sm_interpolation(u, n));
				}
			} else texte(&g, " v[0] = lv[0]; v[1] = lv[1];\n for (int i = 0; i < 8; i++) t[i] = lv[2 + i];\n");
			texte(&g, " cible[0] = vec4(0.0);\n corps();\n");
			if (x->ver < 2) texte(&g, " cible[0] = r0;\n");
			texte(&g, " %s\n", SM_FIN_PIXEL);
			if (prof) texte(&g, " gl_FragDepth = prof;\n");
			texte(&g, "}\n");
		}
		h->glsl = g.p;
	}
	bool ok = x->ok;
	free(x->c.p); free(x->d.p); free(x);
	return ok;
}
