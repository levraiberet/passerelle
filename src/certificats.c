// crypt32 : certificats, magasins et verification de chaine. La verification se fait dans passerelle-tls, avec la libssl
// et les autorites du systeme. Sans sa reponse, ou au moindre doute, la chaine est refusee.
#include "noyau.h"
#include "tls/protocole.h"
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <time.h>
bool tls_certificats(int fd, const char *host, TlsReponse *a); // http.c

typedef struct { uint32_t n; const uint8_t *p; } Blob;
typedef struct { const char *oid; Blob param; } Algo;
typedef struct { uint32_t n; const uint8_t *p; uint32_t unused; } Bits;
typedef struct { const char *oid; BOOL critical; Blob value; } Ext;
typedef struct {
	uint32_t version; Blob serial; Algo sign; Blob issuer; uint32_t from[2], to[2]; Blob subject;
	struct { Algo algo; Bits key; } spki; Bits issuer_id, subject_id; uint32_t next; Ext *ext;
} Info;
typedef struct { uint32_t encoding; uint8_t *der; uint32_t n; Info *info; void *store; } Context;
typedef struct Store Store;
typedef struct Cert { Context c; Info info; Ext ext[32]; char oids[40][64]; int noid, refs; Store *in; struct Cert *next; } Cert;
struct Store { uint32_t magic; int refs; Cert *first, **end; };
enum { MAGIC = 0x50614365, NOT_FOUND = 0x80092004, BAD_ENCODE = 0x80092002 };
static pthread_mutex_t m = PTHREAD_MUTEX_INITIALIZER;

// --- lecture du DER ---------------------------------------------------------------------------
typedef struct { const uint8_t *p, *end; } Der;
static bool der(Der *d, int *tag, Der *in, Blob *whole) { // element suivant ; in : son contenu
	const uint8_t *s = d->p;
	if (d->end - s < 2) return false;
	*tag = *s++;
	size_t n = *s++;
	if (n > 127) {
		int k = n & 127;
		if (!k || k > 4 || d->end - s < k) return false;
		for (n = 0; k--;) n = n << 8 | *s++;
	}
	if (n > (size_t)(d->end - s)) return false;
	*in = (Der){s, s + n};
	if (whole) *whole = (Blob){s + n - d->p, d->p};
	d->p = s + n;
	return true;
}
static const char *oid_text(Cert *c, Der d) {
	if (c->noid == 40) return "";
	char *o = c->oids[c->noid++];
	size_t at = 0;
	uint64_t v = 0;
	bool first = true;
	for (; d.p < d.end && at < 50; d.p++) {
		v = v << 7 | (*d.p & 127);
		if (*d.p & 128) continue;
		if (first) { int a = v < 40 ? 0 : v < 80 ? 1 : 2; at += snprintf(o + at, 64 - at, "%d.%u", a, (unsigned)(v - a * 40)); first = false; }
		else at += snprintf(o + at, 64 - at, ".%llu", (unsigned long long)v);
		v = 0;
	}
	return o;
}
static bool algo(Cert *c, Der *d, Algo *a) {
	int t;
	Der seq, oid;
	if (!der(d, &t, &seq, NULL) || t != 0x30 || !der(&seq, &t, &oid, NULL) || t != 6) return false;
	a->oid = oid_text(c, oid);
	a->param = (Blob){seq.end - seq.p, seq.p};
	return true;
}
static bool date(Der *d, uint32_t out[2]) {
	int t, y, v[5] = {0};
	Der s;
	char b[16] = "";
	if (!der(d, &t, &s, NULL) || (t != 0x17 && t != 0x18)) return false;
	size_t n = s.end - s.p, k = t == 0x17 ? 2 : 4;
	if (n < k + 8 || n > 15) return false;
	memcpy(b, s.p, n);
	for (size_t i = 0; i < k + 8; i++) if (b[i] < '0' || b[i] > '9') return false;
	y = 0;
	for (size_t i = 0; i < k; i++) y = y * 10 + b[i] - '0';
	if (k == 2) y += y < 50 ? 2000 : 1900;
	for (int i = 0; i < 5; i++) if (b[k + 2 * i] >= '0' && b[k + 2 * i] <= '9') v[i] = (b[k + 2 * i] - '0') * 10 + b[k + 2 * i + 1] - '0';
	struct tm tm = {.tm_year = y - 1900, .tm_mon = v[0] - 1, .tm_mday = v[1], .tm_hour = v[2], .tm_min = v[3], .tm_sec = v[4]};
	uint64_t f = filetime_of(timegm(&tm), 0);
	memcpy(out, &f, 8);
	return true;
}
static bool bits(Der in, Bits *b) { if (in.p >= in.end) return false; *b = (Bits){in.end - in.p - 1, in.p + 1, *in.p}; return true; }
static bool parse(Cert *c) {
	Info *i = &c->info;
	Der d = {c->c.der, c->c.der + c->c.n}, cert, tbs, in;
	Blob b;
	int t;
	if (!der(&d, &t, &cert, NULL) || t != 0x30 || !der(&cert, &t, &tbs, NULL) || t != 0x30) return false;
	if (!der(&tbs, &t, &in, NULL)) return false;
	if (t == 0xa0) { // version
		Der v;
		if (!der(&in, &t, &v, NULL) || t != 2 || v.end - v.p != 1) return false;
		i->version = *v.p;
		if (!der(&tbs, &t, &in, NULL)) return false;
	}
	if (t != 2) return false;
	uint8_t *serial = malloc(in.end - in.p + 1); // Windows le donne a l'envers
	i->serial = (Blob){in.end - in.p, serial};
	for (uint32_t k = 0; k < i->serial.n; k++) serial[k] = in.end[-1 - (int)k];
	while (i->serial.n > 1 && !serial[i->serial.n - 1]) i->serial.n--;
	if (!algo(c, &tbs, &i->sign) || !der(&tbs, &t, &in, &i->issuer) || t != 0x30) return false;
	if (!der(&tbs, &t, &in, NULL) || t != 0x30 || !date(&in, i->from) || !date(&in, i->to)) return false;
	if (!der(&tbs, &t, &in, &i->subject) || t != 0x30) return false;
	if (!der(&tbs, &t, &in, NULL) || t != 0x30) return false;
	Der key;
	if (!algo(c, &in, &i->spki.algo) || !der(&in, &t, &key, NULL) || t != 3 || !bits(key, &i->spki.key)) return false;
	while (der(&tbs, &t, &in, &b)) {
		if (t == 0x81) bits(in, &i->issuer_id);
		if (t == 0x82) bits(in, &i->subject_id);
		Der list, e, o, v;
		if (t != 0xa3 || !der(&in, &t, &list, NULL)) continue;
		while (i->next < 32 && der(&list, &t, &e, NULL)) {
			Ext *x = &c->ext[i->next];
			if (!der(&e, &t, &o, NULL) || t != 6 || !der(&e, &t, &v, NULL)) return false;
			x->critical = 0;
			if (t == 1) { x->critical = v.p < v.end && *v.p; if (!der(&e, &t, &v, NULL)) return false; }
			if (t != 4) return false;
			x->oid = oid_text(c, o);
			x->value = (Blob){v.end - v.p, v.p};
			i->next++;
		}
	}
	i->ext = c->ext;
	return true;
}
static void cert_free(Cert *c) { free((void *)c->info.serial.p); free(c->c.der); free(c); }
static Cert *cert_new(const uint8_t *p, uint32_t n) {
	if (!p || !n || n > 1 << 20) return NULL;
	Cert *c = calloc(1, sizeof *c);
	c->c = (Context){1, malloc(n), n, &c->info, NULL};
	memcpy(c->c.der, p, n);
	c->refs = 1;
	if (!parse(c)) { cert_free(c); return NULL; }
	return c;
}

// --- magasins ---------------------------------------------------------------------------------
// Un magasin vit tant qu'il est ouvert ou qu'un de ses certificats est tenu par le programme.
static Store *store_of(void *h) { Store *s = h; return (uintptr_t)h > 65535 && s->magic == MAGIC ? s : NULL; }
static void store_drop(Store *s) { // sous le verrou
	if (--s->refs > 0) return;
	for (Cert *c = s->first, *n; c; c = n) { n = c->next; cert_free(c); }
	s->magic = 0;
	free(s);
}
static Cert *store_put(Store *s, const uint8_t *p, uint32_t n) { // sous le verrou ; rendu sans reference
	Cert *c = cert_new(p, n);
	if (!c) return NULL;
	c->refs = 0; c->in = s; c->c.store = s;
	*s->end = c; s->end = &c->next;
	return c;
}
static void *hold(Cert *c) { c->refs++; if (c->in) c->in->refs++; return &c->c; }
static Store *store_new(void) { Store *s = calloc(1, sizeof *s); s->magic = MAGIC; s->refs = 1; s->end = &s->first; return s; }
static void load_pem(Store *s, const char *path) {
	int fd = path ? open(path, O_RDONLY | O_CLOEXEC) : -1;
	struct stat st;
	if (fd < 0) return;
	if (!fstat(fd, &st) && st.st_size > 0 && st.st_size < 16 << 20) {
		char *t = malloc(st.st_size + 1);
		ssize_t n = read(fd, t, st.st_size);
		t[n > 0 ? n : 0] = 0;
		uint8_t *d = malloc(st.st_size);
		for (char *p = t; (p = strstr(p, "-----BEGIN CERTIFICATE-----"));) {
			uint32_t v = 0, k = 0, len = 0;
			for (p += 27; *p && *p != '-'; p++) {
				int c = *p >= 'A' && *p <= 'Z' ? *p - 'A' : *p >= 'a' && *p <= 'z' ? *p - 'a' + 26 : *p >= '0' && *p <= '9' ? *p - '0' + 52 : *p == '+' ? 62 : *p == '/' ? 63 : -1;
				if (c < 0) continue;
				v = v << 6 | c;
				if (++k % 4) { if (k % 4 > 1) d[len++] = v >> (k % 4 == 2 ? 4 : 2); } else d[len++] = v;
			}
			store_put(s, d, len);
		}
		free(d);
		free(t);
	}
	close(fd);
}
static void *open_system(const char *name) {
	const char *n = strrchr(name, '\\'); // "ordinateur\ROOT"
	Store *s = store_new();
	if (!strcasecmp(n ? n + 1 : name, "ROOT")) { load_pem(s, "/etc/ssl/certs/ca-certificates.crt"); load_pem(s, getenv("PASSERELLE_CA")); }
	return s;
}
W(void *, CertOpenSystemStoreA, void *h, const char *n) { return n ? open_system(n) : NULL; }
W(void *, CertOpenSystemStoreW, void *h, const wchar16 *n) { if (!n) return NULL; char *u = u8dup(n); void *s = open_system(u); free(u); return s; }
W(void *, CertOpenStore, const char *p, DWORD e, void *h, DWORD f, const void *arg) {
	uintptr_t k = (uintptr_t)p;
	if (k == 2 || (k > 65535 && !strcasecmp(p, "Memory"))) return store_new();
	if (k == 9 || k == 13) return w_CertOpenSystemStoreA(NULL, arg);
	if (k == 10 || k == 14 || (k > 65535 && (!strcasecmp(p, "System") || !strcasecmp(p, "SystemRegistry")))) return w_CertOpenSystemStoreW(NULL, arg);
	SETERR(2);
	return NULL;
}
W(BOOL, CertCloseStore, void *h, DWORD f) {
	Store *s = store_of(h);
	if (!s) return !h;
	pthread_mutex_lock(&m);
	store_drop(s);
	pthread_mutex_unlock(&m);
	return 1;
}
W(void *, CertDuplicateStore, void *h) { Store *s = store_of(h); if (s) { pthread_mutex_lock(&m); s->refs++; pthread_mutex_unlock(&m); } return h; }
W(const void *, CertCreateCertificateContext, DWORD e, const uint8_t *p, DWORD n) {
	Cert *c = cert_new(p, n);
	if (!c) { SETERR(BAD_ENCODE); return NULL; }
	return &c->c;
}
W(const void *, CertDuplicateCertificateContext, const void *p) { if (p) { pthread_mutex_lock(&m); hold((Cert *)p); pthread_mutex_unlock(&m); } return p; }
W(BOOL, CertFreeCertificateContext, const void *p) {
	Cert *c = (Cert *)p;
	if (!c) return 1;
	pthread_mutex_lock(&m);
	c->refs--;
	if (c->in) store_drop(c->in); else if (c->refs <= 0) cert_free(c);
	pthread_mutex_unlock(&m);
	return 1;
}
static BOOL add_der(void *h, const uint8_t *p, DWORD n, DWORD how, const void **out) {
	Store *s = store_of(h);
	if (!s && h) { SETERR(6); return 0; }
	if (!s) { const void *c = w_CertCreateCertificateContext(1, p, n); if (out) *out = c; else w_CertFreeCertificateContext(c); return c != NULL; }
	pthread_mutex_lock(&m);
	Cert *c = s->first;
	if (how == 4) c = NULL; // CERT_STORE_ADD_ALWAYS
	while (c && !(c->c.n == n && !memcmp(c->c.der, p, n))) c = c->next;
	if (c && how == 1) { pthread_mutex_unlock(&m); SETERR(0x80092005); return 0; } // ADD_NEW : deja la
	if (!c) c = store_put(s, p, n);
	if (c && out) *out = hold(c);
	pthread_mutex_unlock(&m);
	if (!c) SETERR(BAD_ENCODE);
	return c != NULL;
}
W(BOOL, CertAddCertificateContextToStore, void *h, const Context *c, DWORD how, const void **out) { if (!c) { SETERR(87); return 0; } return add_der(h, c->der, c->n, how, out); }
W(BOOL, CertAddEncodedCertificateToStore, void *h, DWORD e, const uint8_t *p, DWORD n, DWORD how, const void **out) { return add_der(h, p, n, how, out); }
W(const void *, CertEnumCertificatesInStore, void *h, const void *prev) {
	Store *s = store_of(h);
	const void *r = NULL;
	if (s) {
		pthread_mutex_lock(&m);
		Cert *c = prev ? ((Cert *)prev)->next : s->first;
		if (c) r = hold(c);
		pthread_mutex_unlock(&m);
	}
	w_CertFreeCertificateContext(prev);
	if (!r) SETERR(NOT_FOUND);
	return r;
}
static const Ext *ext(const Info *i, const char *oid) { for (uint32_t k = 0; i && k < i->next; k++) if (!strcmp(i->ext[k].oid, oid)) return &i->ext[k]; return NULL; }
W(const void *, CertFindExtension, const char *oid, DWORD n, const Ext *e) { for (DWORD i = 0; i < n; i++) if (!strcmp(e[i].oid, oid)) return &e[i]; return NULL; }
W(BOOL, CertGetIntendedKeyUsage, DWORD e, const Info *i, uint8_t *u, DWORD n) {
	const Ext *x = ext(i, "2.5.29.15");
	Der d, in;
	int t;
	SETERR(0);
	if (!x) return 0;
	d = (Der){x->value.p, x->value.p + x->value.n};
	if (!der(&d, &t, &in, NULL) || t != 3 || in.p >= in.end) { SETERR(BAD_ENCODE); return 0; }
	memset(u, 0, n);
	memcpy(u, in.p + 1, n < (size_t)(in.end - in.p - 1) ? n : (size_t)(in.end - in.p - 1));
	return 1;
}
W(BOOL, CertGetEnhancedKeyUsage, const Context *c, DWORD f, uint8_t *u, DWORD *n) {
	typedef struct { uint32_t n; char **oid; } Usage;
	const Ext *x = ext(c->info, "2.5.29.37");
	Cert *tmp = calloc(1, sizeof *tmp); // pour le texte des identifiants
	const char *o[40];
	uint32_t k = 0, need = sizeof(Usage);
	int t;
	Der d, seq, in;
	if (x) {
		d = (Der){x->value.p, x->value.p + x->value.n};
		if (der(&d, &t, &seq, NULL) && t == 0x30) while (k < 40 && der(&seq, &t, &in, NULL) && t == 6) { o[k] = oid_text(tmp, in); need += sizeof(char *) + strlen(o[k++]) + 1; }
	}
	BOOL ok = 1;
	if (u && *n < need) { SETERR(234); ok = 0; }
	else if (u) {
		Usage *r = (Usage *)u;
		char *s = (char *)((char **)(r + 1) + k);
		*r = (Usage){k, k ? (char **)(r + 1) : NULL};
		for (uint32_t i = 0; i < k; i++) { r->oid[i] = s; s = stpcpy(s, o[i]) + 1; }
		SETERR(x ? 0 : NOT_FOUND); // absent : bon pour tous les usages
	}
	*n = need;
	free(tmp);
	return ok;
}
W(DWORD, CertGetNameStringA, void *c, DWORD t, DWORD f, void *p, char *out, DWORD n) { if (out && n) *out = 0; return 1; }

// --- verification -----------------------------------------------------------------------------
typedef struct { uint32_t error, info; } Trust;
typedef struct { uint32_t size; const Context *cert; Trust trust; void *revocation, *issuance, *application; const wchar16 *more; } Element;
typedef struct { uint32_t size; Trust trust; uint32_t n; Element **e; void *list; BOOL fresh; uint32_t time; } Simple;
typedef struct { uint32_t size; Trust trust; uint32_t n; Simple **chain; uint32_t nlow; void **low; BOOL fresh; uint32_t time, flags; uint8_t id[16]; } Chain;
typedef struct { Chain c; Simple s, *ps; Element e[CERT_MAX], *pe[CERT_MAX]; int refs; } ChainBox;
typedef struct { uint32_t type; struct { uint32_t n; const char **oid; } usage; } Match;
typedef struct { uint32_t size; Match usage; } Para;
enum { T_TIME = 1, T_USAGE = 0x10, T_ROOT = 0x20, T_REVOCATION = 0x40, T_PARTIAL = 0x10000, T_OFFLINE = 0x1000000 };

static bool put_all(int fd, const void *p, size_t n) { return write(fd, p, n) == (ssize_t)n; }
static bool put_cert(int fd, const Context *c) { return put_all(fd, &c->n, 4) && put_all(fd, c->der, c->n); }
W(BOOL, CertGetCertificateChain, void *engine, const Context *leaf, const uint64_t *when, void *extra, const Para *para, DWORD flags, void *rsv, void **out) {
	if (out) *out = NULL;
	if (!leaf || !out) { SETERR(87); return 0; }
	int fd = memfd_create("certificats", MFD_CLOEXEC);
	if (fd < 0) { SETERR(8); return 0; }
	CertDemande q = {.quand = when ? (int64_t)(*when / 10000000) - 11644473600ll : time(NULL), .n = 1};
	static const char *const known[] = {"1.3.6.1.5.5.7.3.1", "1.3.6.1.5.5.7.3.2", "1.3.6.1.5.5.7.3.3", "1.3.6.1.5.5.7.3.4", "1.3.6.1.5.5.7.3.8"};
	if (para && para->size >= sizeof *para) for (uint32_t i = 0; i < para->usage.usage.n; i++) {
		uint32_t bit = CERT_INCONNU;
		for (int k = 0; k < 5; k++) if (!strcmp(para->usage.usage.oid[i], known[k])) bit = 1u << k;
		q.usages |= bit;
	}
	if (para && para->size >= sizeof *para && para->usage.type == 0) q.usages |= CERT_TOUS; // il les faut tous
	bool ok = put_all(fd, &q, sizeof q) && put_cert(fd, leaf);
	pthread_mutex_lock(&m);
	Store *s[2] = {store_of(extra), store_of(leaf->store)};
	for (int k = 0; k < 2 && ok; k++) if (s[k] && (!k || s[1] != s[0]))
		for (Cert *c = s[k]->first; c && ok; c = c->next) if (q.n < CERT_MAX && !(c->c.n == leaf->n && !memcmp(c->c.der, leaf->der, leaf->n))) { ok = put_cert(fd, &c->c); q.n++; }
	pthread_mutex_unlock(&m);
	ok = ok && pwrite(fd, &q, sizeof q, 0) == sizeof q;
	TlsReponse a;
	if (!ok || !tls_certificats(fd, NULL, &a) || (a.etat != TLS_OK && a.etat != TLS_CERTIFICAT) || (a.etat == TLS_CERTIFICAT) != (a.certificat != 0)) {
		close(fd);
		SETERR(0x80096001); // TRUST_E_SYSTEM_ERROR : rien n'a pu etre verifie
		return 0;
	}
	ChainBox *b = calloc(1, sizeof *b);
	uint32_t n = 0, len;
	lseek(fd, 0, SEEK_SET);
	if (read(fd, &n, 4) != 4 || n > CERT_MAX) n = 0;
	for (uint32_t i = 0; i < n; i++) {
		uint8_t *d = NULL;
		Cert *c = NULL;
		if (read(fd, &len, 4) == 4 && len <= 1 << 20 && (d = malloc(len + 1)) && read(fd, d, len) == (ssize_t)len) c = cert_new(d, len);
		free(d);
		if (!c) break;
		b->e[i] = (Element){.size = sizeof(Element), .cert = &c->c};
		b->pe[i] = &b->e[i];
		b->s.n++;
	}
	close(fd);
	uint32_t err = a.certificat;
	if (b->s.n != n || !n) err |= T_PARTIAL;
	if (flags & 0x70000000) err |= T_REVOCATION | T_OFFLINE; // demande, mais la revocation n'est pas consultee
	if (!b->s.n) { // refusee sans chaine : au moins le certificat presente
		Cert *c = cert_new(leaf->der, leaf->n);
		if (c) { b->e[0] = (Element){.size = sizeof(Element), .cert = &c->c}; b->pe[0] = &b->e[0]; b->s.n = 1; }
	}
	if (b->s.n) b->e[0].trust.error = err;
	b->s.size = sizeof b->s; b->s.trust.error = err; b->s.e = b->pe;
	b->ps = &b->s;
	b->c = (Chain){.size = sizeof b->c, .trust = {err, 0x100}, .n = 1, .chain = &b->ps, .flags = flags};
	b->refs = 1;
	*out = &b->c;
	return 1;
}
W(void, CertFreeCertificateChain, void *p) {
	ChainBox *b = p;
	if (!b || __atomic_sub_fetch(&b->refs, 1, __ATOMIC_ACQ_REL)) return;
	for (uint32_t i = 0; i < b->s.n; i++) w_CertFreeCertificateContext(b->e[i].cert);
	free(b);
}
W(void *, CertDuplicateCertificateChain, void *p) { if (p) __atomic_add_fetch(&((ChainBox *)p)->refs, 1, __ATOMIC_ACQ_REL); return p; }
W(BOOL, CertVerifyCertificateChainPolicy, const char *policy, const Chain *c, const void *ppara, void *pstatus) {
	const struct { uint32_t size, flags; const void *extra; } *para = ppara;
	struct { uint32_t size, error; int32_t chain, element; void *extra; } *st = pstatus;
	const struct { uint32_t size, type, checks; const wchar16 *name; } *ssl = NULL;
	uintptr_t k = (uintptr_t)policy;
	if (!c || !st || (k != 1 && k != 4)) { SETERR(2); return 0; } // BASE et SSL seulement
	uint32_t f = para ? para->flags : 0, e = c->trust.error, skip = 0, r = 0;
	if (k == 4 && para) ssl = para->extra;
	uint32_t checks = ssl && ssl->size >= sizeof *ssl ? ssl->checks : 0;
	if (f & 1 || checks & BAD_DATE) skip |= T_TIME;
	if (f & 0x10 || checks & BAD_CA) skip |= T_ROOT | T_PARTIAL;
	if (f & 0x20 || checks & BAD_USAGE) skip |= T_USAGE;
	if ((f & 0xf00) == 0xf00 || checks & 0x80) skip |= T_REVOCATION | T_OFFLINE;
	e &= ~skip;
	if (e & ~(T_TIME | T_USAGE | T_ROOT | T_PARTIAL | T_REVOCATION | T_OFFLINE)) r = e & 8 ? 0x80096004 : 0x800b010a;
	else if (e & T_ROOT) r = 0x800b0109;
	else if (e & T_PARTIAL) r = 0x800b010a;
	else if (e & T_TIME) r = 0x800b0101;
	else if (e & T_USAGE) r = 0x800b0110;
	else if (e) r = 0x80092013;
	if (!r && ssl && ssl->size >= sizeof *ssl && ssl->type == 2 && ssl->name && !(checks & BAD_CN) && !(f & 0x40)) {
		r = 0x800b010f; // CERT_E_CN_NO_MATCH, sauf preuve du contraire
		char *host = u8dup(ssl->name);
		int fd = memfd_create("certificat", MFD_CLOEXEC);
		CertDemande q = {.n = 1};
		TlsReponse a;
		if (*host && fd >= 0 && c->n && c->chain[0]->n && put_all(fd, &q, sizeof q) && put_cert(fd, c->chain[0]->e[0]->cert) && tls_certificats(fd, host, &a) && a.etat == TLS_OK && !a.certificat) r = 0;
		if (fd >= 0) close(fd);
		free(host);
	}
	st->error = r;
	st->chain = r ? 0 : -1; st->element = r ? 0 : -1;
	return 1;
}
