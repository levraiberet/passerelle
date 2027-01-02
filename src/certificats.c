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

// --- recherche, proprietes et noms ------------------------------------------------------------
long WINAPI w_BCryptHash(void *alg, const uint8_t *secret, DWORD sn, const void *in, DWORD n, uint8_t *out, DWORD on);
static uint32_t cert_hash(int prop, const uint8_t *p, uint32_t n, uint8_t *out) { // 3 : SHA-1, 4 : MD5, 107 : SHA-256
	uint32_t len = prop == 3 ? 20 : prop == 4 ? 16 : 32;
	w_BCryptHash((void *)(uintptr_t)(prop == 3 ? 0x31 : prop == 4 ? 0x21 : 0x41), NULL, 0, p, n, out, len);
	return len;
}
W(BOOL, CertGetCertificateContextProperty, const Context *c, DWORD prop, void *out, DWORD *n) {
	uint8_t h[64];
	uint32_t len = 0;
	if (!c || !n) { SETERR(87); return 0; }
	if (prop == 3 || prop == 4 || prop == 107) len = cert_hash(prop, c->der, c->n, h);
	else if (prop == 20) { // identifiant de la cle : l'extension, sinon l'empreinte de la cle publique
		const Ext *x = ext(c->info, "2.5.29.14");
		if (x && x->value.n >= 2 && x->value.n - 2 <= sizeof h && x->value.p[0] == 4) memcpy(h, x->value.p + 2, len = x->value.n - 2);
		else len = cert_hash(3, c->info->spki.key.p, c->info->spki.key.n, h);
	} else { SETERR(NOT_FOUND); return 0; } // nom convivial, cle privee... : aucun
	if (!out) { *n = len; return 1; }
	if (*n < len) { *n = len; SETERR(234); return 0; }
	memcpy(out, h, len);
	*n = len;
	return 1;
}
// Attributs d'un nom (Name) : appelle f pour chacun, dans l'ordre du certificat.
typedef struct { char oid[48]; char text[256]; } Attr;
static int attrs(const Blob *name, Attr *a, int cap) {
	Der d = {name->p, name->p + name->n}, seq, set, pair, oid, val;
	int t, k = 0;
	Cert *tmp = calloc(1, sizeof *tmp);
	if (der(&d, &t, &seq, NULL) && t == 0x30)
		while (k < cap && der(&seq, &t, &set, NULL) && t == 0x31)
			while (k < cap && der(&set, &t, &pair, NULL) && t == 0x30) {
				if (!der(&pair, &t, &oid, NULL) || t != 6 || !der(&pair, &t, &val, NULL)) break;
				tmp->noid = 0;
				snprintf(a[k].oid, sizeof a[k].oid, "%.47s", oid_text(tmp, oid));
				size_t n = val.end - val.p, o = 0;
				if (t == 0x1e) { // BMPString
					for (size_t i = 0; i + 1 < n && o < 250; i += 2) {
						wchar16 w[2] = {val.p[i] << 8 | val.p[i + 1]};
						o += u16_to_u8(w, 1, a[k].text + o, 4);
					}
				} else { o = n > 255 ? 255 : n; memcpy(a[k].text, val.p, o); }
				a[k].text[o] = 0;
				k++;
			}
	free(tmp);
	return k;
}
static const char *attr(const Attr *a, int n, const char *oid) { for (int i = 0; i < n; i++) if (!strcmp(a[i].oid, oid)) return a[i].text; return NULL; }
static bool alt_name(const Info *i, int tag, char *out, size_t cap) { // subjectAltName : 0x81 courriel, 0x82 DNS
	const Ext *x = ext(i, "2.5.29.17");
	if (!x) return false;
	Der d = {x->value.p, x->value.p + x->value.n}, seq, v;
	int t;
	if (!der(&d, &t, &seq, NULL) || t != 0x30) return false;
	while (der(&seq, &t, &v, NULL)) if (t == tag) { snprintf(out, cap, "%.*s", (int)(v.end - v.p), v.p); return true; }
	return false;
}
static void cert_name(const Context *c, DWORD type, DWORD flags, const void *para, char *out, size_t cap) {
	const Info *i = c->info;
	Attr a[16];
	int n = attrs(flags & 1 ? &i->issuer : &i->subject, a, 16);
	const char *r = NULL;
	char alt[256];
	*out = 0;
	if (type == 4) { // nom a afficher
		static const char *const ordre[] = {"2.5.4.3", "2.5.4.11", "2.5.4.10", "1.2.840.113549.1.9.1"};
		for (int k = 0; k < 4 && !r; k++) r = attr(a, n, ordre[k]);
		if (!r && n) r = a[n - 1].text;
	} else if (type == 1) r = !(flags & 1) && alt_name(i, 0x81, alt, sizeof alt) ? alt : attr(a, n, "1.2.840.113549.1.9.1");
	else if (type == 3) r = para ? attr(a, n, para) : NULL;
	else if (type == 6) r = !(flags & 1) && alt_name(i, 0x82, alt, sizeof alt) ? alt : attr(a, n, "2.5.4.3");
	if (r) snprintf(out, cap, "%s", r);
}
W(DWORD, CertGetNameStringW, const Context *c, DWORD type, DWORD flags, void *para, wchar16 *out, DWORD n) {
	char s[256] = "";
	if (c) cert_name(c, type, flags, para, s, sizeof s);
	int len = u8_to_u16(s, -1, NULL, 0) + 1;
	if (!out || !n) return len;
	wchar16 w[260];
	u8_to_u16(s, -1, w, 260);
	if ((DWORD)len > n) len = n;
	memcpy(out, w, len * 2);
	out[len - 1] = 0;
	return len;
}
W(DWORD, CertGetNameStringA, const Context *c, DWORD type, DWORD flags, void *para, char *out, DWORD n) {
	char s[256] = "";
	if (c) cert_name(c, type, flags, para, s, sizeof s);
	DWORD len = strlen(s) + 1;
	if (!out || !n) return len;
	if (len > n) len = n;
	memcpy(out, s, len);
	out[len - 1] = 0;
	return len;
}
static bool contains(const Context *c, int issuer, const char *want) { // CERT_FIND_*_STR : dans l'un des attributs, sans la casse
	Attr a[16];
	int n = attrs(issuer ? &c->info->issuer : &c->info->subject, a, 16);
	wchar16 *w = u16dup(want);
	bool found = false;
	for (int i = 0; i < n && !found; i++) {
		wchar16 t[256];
		u8_to_u16(a[i].text, -1, t, 256);
		for (int k = 0; t[k] && !found; k++) {
			int j = 0;
			while (w[j] && t[k + j] && nls_upper(w[j]) == nls_upper(t[k + j])) j++;
			found = !w[j];
		}
	}
	free(w);
	return found;
}
static bool same_blob(const Blob *a, const Blob *b) { return a->n == b->n && !memcmp(a->p, b->p, a->n); }
static bool wanted(const Context *c, DWORD type, const void *para) {
	uint8_t h[64];
	switch (type) {
	case 0: return true;                                                       // CERT_FIND_ANY
	case 0x80007: case 0x80004: { char *u = u8dup(para); bool r = contains(c, type == 0x80004, u); free(u); return r; }
	case 0x70007: case 0x70004: return contains(c, type == 0x70004, para);
	case 0x10000: case 0x40000: { const Blob *b = para; int p = type == 0x10000 ? 3 : 4; return b->n == cert_hash(p, c->der, c->n, h) && !memcmp(h, b->p, b->n); }
	case 0x20007: return same_blob(&c->info->subject, para);
	case 0x20004: return same_blob(&c->info->issuer, para);
	case 0xb0000: { const Info *i = para; return same_blob(&c->info->serial, &i->serial) && same_blob(&c->info->issuer, &i->issuer); } // SUBJECT_CERT
	case 0xd0000: { const Context *o = para; return c->n == o->n && !memcmp(c->der, o->der, c->n); } // EXISTING
	}
	return false;
}
W(const void *, CertFindCertificateInStore, void *h, DWORD enc, DWORD flags, DWORD type, const void *para, const void *prev) {
	const void *c = prev;
	while ((c = w_CertEnumCertificatesInStore(h, c))) if (wanted(c, type, para)) return c;
	SETERR(NOT_FOUND);
	return NULL;
}
// Signature d'un programme : Authenticode n'est pas verifie ici. Sans signature, on le dit ; avec, on ne pretend rien.
W(long, WinVerifyTrust, HANDLE wnd, const void *action, const uint8_t *data) {
	if (!data) { SETERR(87); return 0x80070057; }
	size_t p = sizeof(void *);
	uint32_t choice = *(const uint32_t *)(data + (p == 8 ? 32 : 20)), state = *(const uint32_t *)(data + (p == 8 ? 48 : 28));
	if (state == 2) return 0; // WTD_STATEACTION_CLOSE
	long r = 0x800b0001;      // TRUST_E_PROVIDER_UNKNOWN : rien n'est verifie
	const uint8_t *file = *(const uint8_t *const *)(data + (p == 8 ? 40 : 24));
	if (choice == 1 && file) {
		const wchar16 *path = *(const wchar16 *const *)(file + p);
		char l[4096];
		uint8_t hdr[1024];
		if (path) {
			w2lin(path, l, sizeof l);
			int fd = open(l, O_RDONLY | O_CLOEXEC);
			ssize_t n = fd < 0 ? -1 : read(fd, hdr, sizeof hdr);
			uint32_t pe, sign = 1;
			if (n > 64 && hdr[0] == 'M' && hdr[1] == 'Z' && (memcpy(&pe, hdr + 60, 4), pe < (uint32_t)n - 200)) {
				uint16_t magic;
				memcpy(&magic, hdr + pe + 24, 2);
				memcpy(&sign, hdr + pe + 24 + (magic == 0x10b ? 96 : 112) + 4 * 8 + 4, 4);
			}
			if (fd < 0) r = 0x80092003;        // CRYPT_E_FILE_ERROR
			else if (!sign) r = 0x800b0100;    // TRUST_E_NOSIGNATURE
			if (fd >= 0) close(fd);
		}
	}
	SETERR(r);
	return r;
}

// --- base64 et hexadecimal --------------------------------------------------------------------
static DWORD encode(const uint8_t *p, DWORD n, DWORD flags, char *o) { // o NULL : la longueur seulement
	static const char b64[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
	const char *nl = flags & 0x40000000 ? "" : flags & 0x80000000 ? "\n" : "\r\n";
	DWORD k = 0, f = flags & 0xfffffff, col = 0;
#define PUT(c) do { if (o) o[k] = (c); k++; } while (0)
#define PUTS(s) do { for (const char *q = (s); *q; q++) PUT(*q); } while (0)
	if (f == 0) { PUTS("-----BEGIN CERTIFICATE-----"); PUTS(nl); }
	if (f == 0 || f == 1) {
		for (DWORD i = 0; i < n; i += 3) {
			uint32_t v = p[i] << 16 | (i + 1 < n ? p[i + 1] << 8 : 0) | (i + 2 < n ? p[i + 2] : 0);
			PUT(b64[v >> 18]); PUT(b64[v >> 12 & 63]); PUT(i + 1 < n ? b64[v >> 6 & 63] : '='); PUT(i + 2 < n ? b64[v & 63] : '=');
			if ((col += 4) == 64) { PUTS(nl); col = 0; }
		}
		if (col) PUTS(nl);
	} else { // HEXRAW
		for (DWORD i = 0; i < n; i++) { PUT("0123456789abcdef"[p[i] >> 4]); PUT("0123456789abcdef"[p[i] & 15]); }
		PUTS(nl);
	}
	if (f == 0) { PUTS("-----END CERTIFICATE-----"); PUTS(nl); }
	return k;
}
static BOOL to_string(const uint8_t *p, DWORD n, DWORD flags, void *out, DWORD *len, bool wide) {
	DWORD f = flags & 0xfffffff;
	if (!p || !n || !len || (f != 0 && f != 1 && f != 0xc)) { SETERR(87); return 0; }
	DWORD need = encode(p, n, flags, NULL);
	if (!out) { *len = need + 1; return 1; }
	if (*len <= need) { *len = need + 1; SETERR(234); return 0; }
	char *s = malloc(need + 1);
	encode(p, n, flags, s);
	s[need] = 0;
	if (wide) for (DWORD i = 0; i <= need; i++) ((wchar16 *)out)[i] = s[i];
	else memcpy(out, s, need + 1);
	free(s);
	*len = need;
	return 1;
}
W(BOOL, CryptBinaryToStringA, const uint8_t *p, DWORD n, DWORD flags, char *out, DWORD *len) { return to_string(p, n, flags, out, len, false); }
W(BOOL, CryptBinaryToStringW, const uint8_t *p, DWORD n, DWORD flags, wchar16 *out, DWORD *len) { return to_string(p, n, flags, out, len, true); }
static int digit(char c, int base) {
	if (base == 16) return c >= '0' && c <= '9' ? c - '0' : (c | 32) >= 'a' && (c | 32) <= 'f' ? (c | 32) - 'a' + 10 : -1;
	return c >= 'A' && c <= 'Z' ? c - 'A' : c >= 'a' && c <= 'z' ? c - 'a' + 26 : c >= '0' && c <= '9' ? c - '0' + 52 : c == '+' ? 62 : c == '/' ? 63 : -1;
}
static BOOL from_string(const char *s, DWORD flags, uint8_t *out, DWORD *n, DWORD *skip, DWORD *used) {
	DWORD kind = flags, header = 0;
	const char *p = s;
	if (kind == 7 || kind == 6) kind = strstr(s, "-----BEGIN") ? 0 : 1; // ANY, BASE64_ANY
	if (kind == 0) {
		const char *b = strstr(s, "-----BEGIN"), *e = b ? strstr(b + 10, "-----") : NULL;
		if (!e) { SETERR(13); return 0; }
		header = b - s;
		p = e + 5;
	} else if (kind != 1 && kind != 0xc && kind != 4) { SETERR(87); return 0; }
	int base = kind > 1 ? 16 : 64, bits = base == 16 ? 4 : 6;
	uint8_t *r = malloc(strlen(p) + 1);
	uint32_t v = 0, have = 0, k = 0, chars = 0;
	bool pad = false, bad = false;
	for (; *p && *p != '-'; p++) {
		if (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') continue;
		if (base == 64 && *p == '=') { pad = true; chars++; continue; }
		int d = digit(*p, base);
		if (d < 0 || pad) { bad = true; break; }
		v = v << bits | d; have += bits; chars++;
		if (have >= 8) r[k++] = v >> (have -= 8);
	}
	if (bad || (base == 16 && have) || (base == 64 && chars % 4 == 1) || (kind == 0 && strncmp(p, "-----END", 8)) || (base == 64 && *p == '-' && kind != 0)) { free(r); SETERR(13); return 0; } // ERROR_INVALID_DATA
	BOOL ok = 1;
	if (out && *n < k) { SETERR(234); ok = 0; }
	else if (out) memcpy(out, r, k);
	*n = k;
	free(r);
	if (skip) *skip = header;
	if (used) *used = kind;
	return ok;
}
W(BOOL, CryptStringToBinaryA, const char *s, DWORD len, DWORD flags, uint8_t *out, DWORD *n, DWORD *skip, DWORD *used) {
	if (!s || !n) { SETERR(87); return 0; }
	char *c = len ? strndup(s, len) : strdup(s);
	BOOL r = from_string(c, flags, out, n, skip, used);
	free(c);
	return r;
}
W(BOOL, CryptStringToBinaryW, const wchar16 *s, DWORD len, DWORD flags, uint8_t *out, DWORD *n, DWORD *skip, DWORD *used) {
	if (!s || !n) { SETERR(87); return 0; }
	size_t l = len ? len : wlen(s);
	char *c = calloc(l + 1, 1);
	for (size_t i = 0; i < l; i++) c[i] = s[i] < 128 ? s[i] : '?';
	BOOL r = from_string(c, flags, out, n, skip, used);
	free(c);
	return r;
}
