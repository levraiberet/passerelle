// DnsQuery : A, AAAA, NS, CNAME, PTR, MX, TXT, SRV, par le resolveur de /etc/resolv.conf (res_send de la bibliotheque C).
#include "noyau.h"
#include <arpa/inet.h>
#include <arpa/nameser.h>
#include <netinet/in.h>
#include <resolv.h>
#include "garde.h"

typedef struct Rec {
	struct Rec *next;
	void *name;
	uint16_t type, len;
	uint32_t flags, ttl, reserved;
	union {
		uint32_t a;
		uint8_t aaaa[16];
		void *host;
		struct { void *name; uint16_t pref, pad; } mx;
		struct { void *name; uint16_t prio, weight, port, pad; } srv;
		struct { uint32_t n; void *s[1]; } txt;
	} d;
} Rec; // DNS_RECORD ; ses textes suivent dans le meme bloc
enum { CS_WIDE = 1, CS_UTF8 = 2, CS_ANSI = 3 };

static void *put(char **at, const char *s, size_t n, int cs) { // un texte dans le bloc, dans le codage demande
	char *r = *at;
	if (cs == CS_WIDE) {
		wchar16 *w = (wchar16 *)r;
		int k = u8_to_u16(s, n, w, n + 1);
		w[k] = 0;
		*at = (char *)(w + k + 1);
	} else {
		memcpy(r, s, n);
		r[n] = 0;
		*at = r + n + 1;
	}
	*at += -(uintptr_t)*at & 7;
	return r;
}
static bool name_at(const ns_msg *msg, const uint8_t *p, char *out, size_t cap) {
	return dn_expand(ns_msg_base(*msg), ns_msg_end(*msg), p, out, cap) >= 0;
}
static Rec *record(const ns_msg *msg, const ns_rr *rr, int section, int cs) {
	const uint8_t *d = ns_rr_rdata(*rr);
	unsigned type = ns_rr_type(*rr), len = ns_rr_rdlen(*rr), nstr = 0;
	char name[NS_MAXDNAME], host[NS_MAXDNAME];
	if (type == 16) for (unsigned i = 0; i < len; i += d[i] + 1u) nstr++;
	size_t cap = sizeof(Rec) + nstr * sizeof(void *) + (strlen(ns_rr_name(*rr)) + NS_MAXDNAME) * 2 + len * 2 + nstr * 16 + 64;
	Rec *r = calloc(1, cap);
	char *at = (char *)r + sizeof(Rec) + nstr * sizeof(void *);
	at += -(uintptr_t)at & 7;
	snprintf(name, sizeof name, "%s", ns_rr_name(*rr));
	r->name = put(&at, name, strlen(name), cs);
	r->type = type;
	r->flags = section | cs << 3;
	r->ttl = ns_rr_ttl(*rr);
	const uint8_t *target = type == 2 || type == 5 || type == 12 ? d : type == 15 && len > 2 ? d + 2 : type == 33 && len > 6 ? d + 6 : NULL;
	void *t = NULL;
	if (target) {
		if (!name_at(msg, target, host, sizeof host)) goto bad;
		t = put(&at, host, strlen(host), cs);
	}
	if (type == 1 && len == 4) { memcpy(&r->d.a, d, 4); r->len = 4; }
	else if (type == 28 && len == 16) { memcpy(r->d.aaaa, d, 16); r->len = 16; }
	else if ((type == 2 || type == 5 || type == 12) && t) { r->d.host = t; r->len = sizeof(void *); }
	else if (type == 15 && t) { r->d.mx.name = t; r->d.mx.pref = d[0] << 8 | d[1]; r->len = sizeof r->d.mx; }
	else if (type == 33 && t) { r->d.srv.name = t; r->d.srv.prio = d[0] << 8 | d[1]; r->d.srv.weight = d[2] << 8 | d[3]; r->d.srv.port = d[4] << 8 | d[5]; r->len = sizeof r->d.srv; }
	else if (type == 16 && nstr) {
		void **s = r->d.txt.s;
		unsigned k = 0;
		for (unsigned i = 0; i < len && k < nstr; i += d[i] + 1u) s[k++] = put(&at, (const char *)d + i + 1, i + 1u + d[i] <= len ? d[i] : len - i - 1, cs);
		r->d.txt.n = k;
		r->len = sizeof(void *) * (k + 1);
	} else goto bad;
	return r;
bad:
	free(r);
	return NULL;
}
static int query(const char *name, uint16_t type, DWORD options, Rec **out, int cs) {
	if (!out) return 87;
	*out = NULL;
	if (!name || !*name || strlen(name) > 253) return 123; // ERROR_INVALID_NAME
	if (options & 0x10) return 9701;                       // cache seul : il n'y en a pas
	unsigned char q[600], a[16384];
	res_init();
	int n = res_mkquery(0, name, 1, type, NULL, 0, NULL, q, sizeof q);
	if (n < 0) return 123;
	n = noms_envoie(q, n, a, sizeof a);
	if (n < 0) return 1460; // ERROR_TIMEOUT
	ns_msg msg;
	if (ns_initparse(a, n > (int)sizeof a ? (int)sizeof a : n, &msg) < 0) return 9502; // DNS_ERROR_BAD_PACKET
	int rc = ns_msg_getflag(msg, ns_f_rcode);
	if (rc) return rc < 6 ? 9000 + rc : 9002;
	Rec **end = out;
	int found = 0;
	static const int sec[][2] = {{ns_s_an, 1}, {ns_s_ns, 2}, {ns_s_ar, 3}};
	for (int s = 0; s < 3; s++) for (int i = 0; i < ns_msg_count(msg, sec[s][0]); i++) {
		ns_rr rr;
		if (ns_parserr(&msg, sec[s][0], i, &rr)) break;
		if (s == 1) continue; // l'autorite ne sert qu'aux reponses vides
		Rec *r = record(&msg, &rr, sec[s][1], cs);
		if (!r) continue;
		if (!s && r->type == type) found++;
		*end = r; end = &r->next;
	}
	if (found) return 0;
	void WINAPI w_DnsRecordListFree(Rec *r, int t);
	w_DnsRecordListFree(*out, 1);
	*out = NULL;
	return 9501; // DNS_INFO_NO_RECORDS
}
W(int, DnsQuery_W, const wchar16 *n, uint16_t type, DWORD o, void *extra, Rec **r, void *reserved) {
	char *s = n ? u8dup(n) : NULL;
	int e = query(s, type, o, r, CS_WIDE);
	free(s);
	return e;
}
W(int, DnsQuery_A, const char *n, uint16_t type, DWORD o, void *extra, Rec **r, void *reserved) { return query(n, type, o, r, CS_ANSI); }
W(int, DnsQuery_UTF8, const char *n, uint16_t type, DWORD o, void *extra, Rec **r, void *reserved) { return query(n, type, o, r, CS_UTF8); }
W(void, DnsRecordListFree, Rec *r, int type) { while (r) { Rec *n = r->next; free(r); r = n; } }
W(void, DnsFree, void *p, int type) { if (type == 1) w_DnsRecordListFree(p, type); else free(p); }
static bool same_name(const char *a, const char *b) {
	size_t na = strlen(a), nb = strlen(b);
	if (na && a[na - 1] == '.') na--;
	if (nb && b[nb - 1] == '.') nb--;
	return na == nb && !strncasecmp(a, b, na);
}
W(BOOL, DnsNameCompare_W, const wchar16 *a, const wchar16 *b) {
	if (!a || !b) return a == b;
	char *x = u8dup(a), *y = u8dup(b);
	BOOL r = same_name(x, y);
	free(x); free(y);
	return r;
}
W(BOOL, DnsNameCompare_A, const char *a, const char *b) { return a && b ? same_name(a, b) : a == b; }
