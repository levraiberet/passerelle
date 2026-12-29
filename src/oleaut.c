// oleaut32 : BSTR, VARIANT, SAFEARRAY, dates, informations d'erreur. Les conversions suivent la langue de
// l'utilisateur (francais), comme VariantChangeType sous Windows.
#include "com.h"
#include <math.h>
#include <stddef.h>
#include <time.h>

#define DISP_E_TYPEMISMATCH HR(0x80020005)
#define DISP_E_BADVARTYPE HR(0x80020008)
#define DISP_E_OVERFLOW HR(0x8002000a)
#define DISP_E_BADINDEX HR(0x8002000b)

// --- BSTR : longueur en octets devant le texte -----------------------------------------------------------------------
static wchar16 *bstr(const void *s, uint32_t bytes) {
	if (bytes > 1 << 28) return NULL;
	uint8_t *p = malloc(4 + bytes + 2 + 2);
	if (!p) return NULL;
	memcpy(p, &bytes, 4);
	if (s) memcpy(p + 4, s, bytes); else memset(p + 4, 0, bytes);
	memset(p + 4 + bytes, 0, 4);
	return (wchar16 *)(p + 4);
}
static uint32_t bstr_bytes(const wchar16 *b) { uint32_t n = 0; if (b) memcpy(&n, (const uint8_t *)b - 4, 4); return n; }
static wchar16 *bstr_dup(const wchar16 *b) { return b ? bstr(b, bstr_bytes(b)) : NULL; }
static wchar16 *bstr_utf8(const char *s) { wchar16 *u = u16dup(s), *b = bstr(u, wlen(u) * 2); free(u); return b; }
W(wchar16 *, SysAllocString, const wchar16 *s) { return s ? bstr(s, wlen(s) * 2) : NULL; }
W(wchar16 *, SysAllocStringLen, const wchar16 *s, uint32_t n) { return n < 1 << 27 ? bstr(s, n * 2) : NULL; }
W(wchar16 *, SysAllocStringByteLen, const char *s, uint32_t n) { return bstr(s, n); }
W(void, SysFreeString, wchar16 *b) { if (b) free((uint8_t *)b - 4); }
W(uint32_t, SysStringLen, const wchar16 *b) { return bstr_bytes(b) / 2; }
W(uint32_t, SysStringByteLen, const wchar16 *b) { return bstr_bytes(b); }
W(long, SysReAllocStringLen, wchar16 **b, const wchar16 *s, uint32_t n) {
	if (n >= 1 << 27) return 0;
	wchar16 *r = bstr(NULL, n * 2);
	if (!r) return 0;
	const wchar16 *src = s ? s : NULL;
	if (src) memmove(r, src, n * 2);
	w_SysFreeString(*b);
	*b = r;
	return 1;
}
W(long, SysReAllocString, wchar16 **b, const wchar16 *s) {
	wchar16 *r = w_SysAllocString(s);
	if (s && !r) return 0;
	w_SysFreeString(*b);
	*b = r;
	return 1;
}
W(long, SysAddRefString, wchar16 *b) { return S_OK; }
W(void, SysReleaseString, wchar16 *b) {}
W(long, VarBstrCat, const wchar16 *a, const wchar16 *b, wchar16 **out) {
	uint32_t na = bstr_bytes(a), nb = bstr_bytes(b);
	if (!(*out = bstr(NULL, na + nb))) return E_MEMORY;
	if (a) memcpy(*out, a, na);
	if (b) memcpy((uint8_t *)*out + na, b, nb);
	return S_OK;
}
WINAPI int w_CompareStringW(DWORD loc, DWORD f, const wchar16 *a, int na, const wchar16 *b, int nb);
W(long, VarBstrCmp, const wchar16 *a, const wchar16 *b, DWORD lcid, DWORD flags) { // 0 moins, 1 egal, 2 plus
	static const wchar16 none[1];
	int r = w_CompareStringW(lcid, flags, a ? a : none, bstr_bytes(a) / 2, b ? b : none, bstr_bytes(b) / 2);
	return r ? r - 1 : E_INVALID;
}

// --- dates : jours depuis le 30/12/1899 ; avant cette date la fraction compte quand meme vers l'avant ------------------
typedef struct { uint16_t y, m, dow, d, h, min, s, ms; } SysTime;
static double date_of(const SysTime *t) {
	struct tm m = {.tm_year = t->y - 1900, .tm_mon = t->m - 1, .tm_mday = t->d};
	double days = floor(timegm(&m) / 86400.0) + 25569, frac = (t->h * 3600 + t->min * 60 + t->s) / 86400.0;
	return days < 0 ? days - frac : days + frac;
}
static bool time_of(double d, SysTime *t) {
	if (!(d > -657435.0 && d < 2958466.0)) return false;
	double days = trunc(d), frac = fabs(d - days);
	long long sec = llround(frac * 86400);
	if (sec >= 86400) { sec = 0; days += d < 0 ? -1 : 1; }
	time_t x = ((long long)days - 25569) * 86400 + sec;
	struct tm m;
	gmtime_r(&x, &m);
	*t = (SysTime){m.tm_year + 1900, m.tm_mon + 1, m.tm_wday, m.tm_mday, m.tm_hour, m.tm_min, m.tm_sec, 0};
	return true;
}
W(int, SystemTimeToVariantTime, const SysTime *t, double *d) {
	PRECIS;
	if (!t || !d || t->m < 1 || t->m > 12 || t->d < 1 || t->d > 31 || t->h > 23 || t->min > 59 || t->s > 59 || t->y > 9999) return 0;
	SysTime v = *t;
	if (v.y < 100) v.y += v.y < 30 ? 2000 : 1900;
	*d = date_of(&v);
	return 1;
}
W(int, VariantTimeToSystemTime, double d, SysTime *t) { return t && time_of(d, t); }
W(int, VariantTimeToDosDateTime, double d, uint16_t *date, uint16_t *tm) {
	SysTime s;
	if (!time_of(d, &s) || s.y < 1980 || s.y > 2107) return 0;
	*date = (s.y - 1980) << 9 | s.m << 5 | s.d;
	*tm = s.h << 11 | s.min << 5 | s.s / 2;
	return 1;
}
W(int, DosDateTimeToVariantTime, uint16_t date, uint16_t tm, double *d) {
	SysTime s = {1980 + (date >> 9), date >> 5 & 15, 0, date & 31, tm >> 11, tm >> 5 & 63, (tm & 31) * 2, 0};
	return w_SystemTimeToVariantTime(&s, d);
}

// --- VARIANT ---------------------------------------------------------------------------------------------------------
typedef struct { uint16_t vt, r1, r2, r3; union { wchar16 *s; int64_t i; uint64_t u; double d; float f; void *p; void *rec[2]; } u; } Variant; // 16 ou 24 octets
typedef struct { uint16_t dims, features; uint32_t elem, locks; uint8_t *data; struct { uint32_t n; int32_t low; } bound[]; } SafeArray;
WINAPI long w_SafeArrayCopy(const SafeArray *a, SafeArray **out);
WINAPI long w_SafeArrayDestroy(SafeArray *a);
W(void, VariantInit, Variant *v) { v->vt = 0; }
W(long, VariantClear, Variant *v) {
	if (!v) return E_INVALID;
	if (!(v->vt & 0x4000)) {
		if (v->vt & 0x2000) { long r = w_SafeArrayDestroy(v->u.p); if (r) return r; }
		else if (v->vt == 8) w_SysFreeString(v->u.s);
		else if (v->vt == 9 || v->vt == 13) unk_release(v->u.p);
	}
	memset(v, 0, sizeof *v);
	return S_OK;
}
W(long, VariantCopy, Variant *d, const Variant *s) {
	if (d == s) return S_OK;
	long r = w_VariantClear(d);
	if (r) return r;
	*d = *s;
	if (s->vt & 0x4000) return S_OK;
	if (s->vt & 0x2000) { d->u.p = NULL; if (s->u.p && (r = w_SafeArrayCopy(s->u.p, (SafeArray **)&d->u.p))) d->vt = 0; return r; }
	if (s->vt == 8 && s->u.s) d->u.s = bstr_dup(s->u.s);
	else if (s->vt == 9 || s->vt == 13) unk_addref(s->u.p);
	return S_OK;
}
static uint32_t vt_size(uint32_t vt) {
	static const uint8_t size[] = {0, 0, 2, 4, 4, 8, 8, 8, 0, 0, 4, 2, 0, 0, 16, 0, 1, 1, 2, 4, 8, 8, 4, 4};
	return vt == 8 || vt == 9 || vt == 13 ? sizeof(void *) : vt == 12 ? sizeof(Variant) : vt < sizeof size ? size[vt] : 0;
}
// La valeur designee par un VARIANT BYREF, sans copie.
static long deref(const Variant *s, Variant *t) {
	*t = *s;
	if (!(s->vt & 0x4000)) return S_OK;
	uint32_t vt = s->vt & ~0x4000;
	if (!s->u.p) return E_INVALID;
	if (vt == 12) { *t = *(const Variant *)s->u.p; return t->vt == (12 | 0x4000) ? E_INVALID : S_OK; }
	uint32_t n = vt & 0x2000 ? sizeof(void *) : vt_size(vt);
	if (!n) return DISP_E_BADVARTYPE;
	memset(t, 0, sizeof *t);
	if (vt == 14) memcpy(t, s->u.p, 16); else memcpy(&t->u, s->u.p, n);
	t->vt = vt;
	return S_OK;
}
W(long, VariantCopyInd, Variant *d, const Variant *s) {
	Variant t;
	long r = deref(s, &t);
	if (r) return r;
	if (d == s) { // la valeur designee prend la place du pointeur
		Variant c = {0};
		r = w_VariantCopy(&c, &t);
		if (!r) *d = c;
		return r;
	}
	return w_VariantCopy(d, &t);
}
// Nombre lu dans un texte : espaces autour, signe, milliers, virgule, exposant, &H et &O.
static bool number_of(const wchar16 *w, long double *out, bool french) {
	char t[128];
	int n = 0;
	while (w && (*w == ' ' || *w == '\t')) w++;
	for (; w && *w && n < 127; w++) {
		uint32_t c = *w;
		if (french && (c == 0x202f || c == 0xa0 || (c == ' ' && w[1] >= '0' && w[1] <= '9'))) continue; // milliers
		if (french && c == ',') c = '.';
		else if (french && c == '.') return false;
		else if (!french && c == ',') continue;
		if (c > 127) return false;
		t[n++] = c;
	}
	while (n && (t[n - 1] == ' ' || t[n - 1] == '\t')) n--;
	t[n] = 0;
	if (!n) return false;
	char *end;
	if (t[0] == '&') {
		int base = (t[1] | 32) == 'h' ? 16 : (t[1] | 32) == 'o' ? 8 : 0;
		if (!base || !t[2]) return false;
		*out = (int32_t)strtoul(t + 2, &end, base);
		return !*end;
	}
	for (char *c = t; *c; c++) if (!strchr("0123456789.+-eE", *c)) return false;
	*out = strtold(t, &end);
	return !*end;
}
static bool date_text(const wchar16 *w, double *out, bool month_first) {
	char t[64];
	int n = w ? u16_to_u8(w, -1, t, sizeof t - 1) : 0;
	t[n > 0 ? n : 0] = 0;
	int a = 0, b = 0, c = 0, h = 0, m = 0, s = 0;
	SysTime x = {0};
	if (sscanf(t, "%d/%d/%d %d:%d:%d", &a, &b, &c, &h, &m, &s) >= 3) x = month_first ? (SysTime){c < 100 ? c + (c < 30 ? 2000 : 1900) : c, a, 0, b, h, m, s, 0} : (SysTime){c < 100 ? c + (c < 30 ? 2000 : 1900) : c, b, 0, a, h, m, s, 0};
	else if (sscanf(t, "%d-%d-%d %d:%d:%d", &a, &b, &c, &h, &m, &s) >= 3) x = (SysTime){a, b, 0, c, h, m, s, 0};
	else return false;
	if (x.m < 1 || x.m > 12 || x.d < 1 || x.d > 31 || x.h > 23 || x.min > 59 || x.s > 59 || x.y < 100 || x.y > 9999) return false;
	*out = date_of(&x);
	return true;
}
// Ecriture d'un nombre a la francaise : virgule, 15 chiffres (7 pour un float).
static void real_text(double v, int digits, char *t, size_t n) {
	snprintf(t, n, "%.*G", digits, v);
	char *e = strchr(t, 'E');
	if (e && atoi(e + 1) < 0) { // petit nombre : ecrit en entier s'il tient
		char m[32];
		snprintf(m, sizeof m, "%.*E", digits - 1, v);
		int sig = digits;
		for (char *c = strchr(m, 'E') - 1; c > m && *c == '0'; c--) sig--;
		int decimals = sig - 1 - atoi(e + 1);
		if (decimals <= digits) snprintf(t, n, "%.*f", decimals, v);
	}
	char *c = strchr(t, '.');
	if (c) *c = ',';
}
static void date_string(double d, char *t, size_t n) {
	SysTime s;
	if (!time_of(d, &s)) { *t = 0; return; }
	bool clock = s.h || s.min || s.s, day = trunc(d) != 0;
	int k = day ? snprintf(t, n, "%02d/%02d/%04d", s.d, s.m, s.y) : 0;
	if (clock) snprintf(t + k, n - k, "%s%02d:%02d:%02d", k ? " " : "", s.h, s.min, s.s);
	else if (!day) snprintf(t, n, "00:00:00");
}
static long change(Variant *d, const Variant *source, uint32_t flags, uint32_t lcid, uint32_t vt) {
	PRECIS;
	Variant s;
	long r = deref(source, &s);
	if (r) return r;
	bool french = !lcid || lcid == 0x400 || lcid == 0x800 || (lcid & 0x3ff) == 0x0c;
	Variant out = {0};
	out.vt = vt;
	if (s.vt == vt) { if (d == source && !(source->vt & 0x4000)) return S_OK; Variant c = {0}; r = w_VariantCopy(&c, &s); if (!r) { w_VariantClear(d); *d = c; } return r; }
	long double v = 0;
	bool integer = false; // v tient un entier exact
	switch (s.vt) {
	case 0: integer = true; break;
	case 2: v = (int16_t)s.u.i; integer = true; break;
	case 3: case 22: v = (int32_t)s.u.i; integer = true; break;
	case 4: v = s.u.f; break;
	case 5: case 7: v = s.u.d; break;
	case 6: v = s.u.i / 10000.0L; break;
	case 10: v = (int32_t)s.u.i; integer = true; if (vt != 3 && vt != 19 && vt != 8) return DISP_E_TYPEMISMATCH; break;
	case 11: v = (int16_t)s.u.i; integer = true; break;
	case 16: v = (int8_t)s.u.i; integer = true; break;
	case 17: v = (uint8_t)s.u.i; integer = true; break;
	case 18: v = (uint16_t)s.u.i; integer = true; break;
	case 19: case 23: v = (uint32_t)s.u.i; integer = true; break;
	case 20: v = s.u.i; integer = true; break;
	case 21: v = s.u.u; integer = true; break;
	case 8:
		if (vt == 11) {
			char t[16] = "";
			if (s.u.s && bstr_bytes(s.u.s) < 20) u16_to_u8(s.u.s, -1, t, sizeof t - 1);
			if (!strcasecmp(t, "true") || !strcasecmp(t, "#TRUE#")) { v = -1; break; }
			if (!strcasecmp(t, "false") || !strcasecmp(t, "#FALSE#")) { v = 0; break; }
		}
		if (vt == 7) {
			double x;
			if (date_text(s.u.s, &x, lcid == 0x409)) { v = x; break; }
		}
		if (!number_of(s.u.s, &v, french)) return DISP_E_TYPEMISMATCH;
		break;
	case 9: case 13:
		if (vt != 13 && vt != 9) return DISP_E_TYPEMISMATCH;
		if (s.u.p) {
			Guid iid = {vt == 9 ? 0x00020400 : 0, 0, 0, {0xc0, 0, 0, 0, 0, 0, 0, 0x46}};
			if (VT(s.u.p, 0, long, void *, const void *, void **)(s.u.p, &iid, &out.u.p)) return DISP_E_TYPEMISMATCH;
		}
		w_VariantClear(d);
		*d = out;
		return S_OK;
	case 1: return DISP_E_TYPEMISMATCH;
	default: return DISP_E_TYPEMISMATCH;
	}
	static const struct { uint8_t vt; long double lo, hi; } range[] = {{2, -32768, 32767}, {3, -2147483648.0L, 2147483647}, {22, -2147483648.0L, 2147483647}, {16, -128, 127}, {17, 0, 255}, {18, 0, 65535},
		{19, 0, 4294967295.0L}, {23, 0, 4294967295.0L}, {20, -9223372036854775808.0L, 9223372036854775807.0L}, {21, 0, 18446744073709551615.0L}};
	for (size_t i = 0; i < sizeof range / sizeof *range; i++) if (range[i].vt == vt) {
		long double x = integer ? v : rintl(v); // arrondi « au pair », comme Windows
		if (!(x >= range[i].lo && x <= range[i].hi)) return DISP_E_OVERFLOW;
		if (vt == 21) out.u.u = x; else out.u.i = x;
		goto done;
	}
	switch (vt) {
	case 0: case 1: break;
	case 4: if (fabsl(v) > 3.402823466e38L) return DISP_E_OVERFLOW; out.u.f = v; break;
	case 5: out.u.d = v; break;
	case 7: if (!(v > -657435.0L && v < 2958466.0L)) return DISP_E_OVERFLOW; out.u.d = v; break;
	case 6: {
		long double x = rintl(v * 10000);
		if (!(x >= -9223372036854775808.0L && x <= 9223372036854775807.0L)) return DISP_E_OVERFLOW;
		out.u.i = x;
		break;
	}
	case 11: out.u.i = v ? 0xffff : 0; break;
	case 8: {
		char t[64];
		if (s.vt == 0) *t = 0;
		else if (s.vt == 7) date_string(s.u.d, t, sizeof t);
		else if (s.vt == 11) snprintf(t, sizeof t, "%s", flags & 2 ? v ? "True" : "False" : v ? "-1" : "0"); // VARIANT_ALPHABOOL
		else if (s.vt == 4) real_text(s.u.f, 7, t, sizeof t);
		else if (s.vt == 5) real_text(s.u.d, 15, t, sizeof t);
		else if (s.vt == 6) {
			long long a = s.u.i < 0 ? -s.u.i : s.u.i;
			int k = snprintf(t, sizeof t, "%s%lld", s.u.i < 0 ? "-" : "", a / 10000);
			if (a % 10000) { k += snprintf(t + k, sizeof t - k, ",%04lld", a % 10000); while (t[k - 1] == '0') t[--k] = 0; }
		} else if (s.vt == 21) snprintf(t, sizeof t, "%llu", (unsigned long long)s.u.u);
		else snprintf(t, sizeof t, "%lld", (long long)v);
		if (!french) { // autre langue : point decimal, date et heure a sa facon
			SysTime x;
			if (s.vt == 7 && time_of(s.u.d, &x)) nls_date_string(lcid, &x, trunc(s.u.d) != 0, x.h || x.min || x.s || trunc(s.u.d) == 0, t, sizeof t);
			else if (s.vt >= 4 && s.vt <= 6 && (lcid & 0x3ff) != 0x07 && (lcid & 0x3ff) != 0x0a && (lcid & 0x3ff) != 0x10) for (char *c = t; *c; c++) if (*c == ',') *c = '.';
		}
		if (!(out.u.s = bstr_utf8(t))) return E_MEMORY;
		break;
	}
	default: return DISP_E_TYPEMISMATCH;
	}
done:
	w_VariantClear(d);
	*d = out;
	return S_OK;
}
W(long, VariantChangeType, Variant *d, const Variant *s, uint16_t flags, uint16_t vt) { return change(d, s, flags, 0, vt); }
W(long, VariantChangeTypeEx, Variant *d, const Variant *s, DWORD lcid, uint16_t flags, uint16_t vt) { return change(d, s, flags, lcid, vt); }
// Raccourcis Var...From... : meme moteur.
static long from_str(const wchar16 *s, DWORD lcid, uint32_t vt, void *out, size_t n) {
	if (!s) return DISP_E_TYPEMISMATCH;
	wchar16 *b = w_SysAllocString(s);
	Variant v = {0};
	v.vt = 8; v.u.s = b;
	Variant d = {0};
	long r = change(&d, &v, 0, lcid, vt);
	if (!r) memcpy(out, &d.u, n);
	w_SysFreeString(b);
	return r;
}
W(long, VarI4FromStr, const wchar16 *s, DWORD lcid, DWORD f, int32_t *out) { return from_str(s, lcid, 3, out, 4); }
W(long, VarUI4FromStr, const wchar16 *s, DWORD lcid, DWORD f, uint32_t *out) { return from_str(s, lcid, 19, out, 4); }
W(long, VarR8FromStr, const wchar16 *s, DWORD lcid, DWORD f, double *out) { return from_str(s, lcid, 5, out, 8); }
W(long, VarCyFromStr, const wchar16 *s, DWORD lcid, DWORD f, int64_t *out) { return from_str(s, lcid, 6, out, 8); }
W(long, VarBoolFromStr, const wchar16 *s, DWORD lcid, DWORD f, int16_t *out) { return from_str(s, lcid, 11, out, 2); }
W(long, VarDateFromStr, const wchar16 *s, DWORD lcid, DWORD f, double *out) { return from_str(s, lcid, 7, out, 8); }
static long to_str(Variant *v, DWORD lcid, DWORD flags, wchar16 **out) {
	Variant d = {0};
	long r = change(&d, v, flags, lcid, 8);
	*out = r ? NULL : d.u.s;
	return r;
}
W(long, VarBstrFromI4, int32_t x, DWORD lcid, DWORD f, wchar16 **out) { Variant v = {.vt = 3}; v.u.i = x; return to_str(&v, lcid, f, out); }
W(long, VarBstrFromUI4, uint32_t x, DWORD lcid, DWORD f, wchar16 **out) { Variant v = {.vt = 19}; v.u.i = x; return to_str(&v, lcid, f, out); }
W(long, VarBstrFromI8, int64_t x, DWORD lcid, DWORD f, wchar16 **out) { Variant v = {.vt = 20}; v.u.i = x; return to_str(&v, lcid, f, out); }
W(long, VarBstrFromR8, double x, DWORD lcid, DWORD f, wchar16 **out) { Variant v = {.vt = 5}; v.u.d = x; return to_str(&v, lcid, f, out); }
W(long, VarBstrFromDate, double x, DWORD lcid, DWORD f, wchar16 **out) { Variant v = {.vt = 7}; v.u.d = x; return to_str(&v, lcid, f, out); }
W(long, VarBstrFromBool, int16_t x, DWORD lcid, DWORD f, wchar16 **out) { Variant v = {.vt = 11}; v.u.i = x; return to_str(&v, lcid, f, out); }

// --- SAFEARRAY : le type est garde juste devant la structure ; dimensions rangees a l'envers -----------------------------
#define FADF_AUTO 1
#define FADF_STATIC 2
#define FADF_EMBEDDED 4
#define FADF_FIXEDSIZE 0x10
#define FADF_HAVEIID 0x40
#define FADF_HAVEVARTYPE 0x80
#define FADF_BSTR 0x100
#define FADF_UNKNOWN 0x200
#define FADF_DISPATCH 0x400
#define FADF_VARIANT 0x800
static uint32_t safe_vt(const SafeArray *a) { uint32_t v = 0; if (a->features & FADF_HAVEVARTYPE) memcpy(&v, (const uint8_t *)a - 4, 4); return v; }
static size_t count(const SafeArray *a) {
	size_t n = a->dims ? 1 : 0;
	for (int i = 0; i < a->dims; i++) n *= a->bound[i].n;
	return n;
}
static uint16_t features_of(uint32_t vt) { return vt == 8 ? FADF_BSTR : vt == 12 ? FADF_VARIANT : vt == 13 ? FADF_UNKNOWN : vt == 9 ? FADF_DISPATCH : 0; }
static SafeArray *descriptor(uint32_t dims) {
	if (!dims || dims > 60) return NULL;
	uint8_t *p = calloc(1, 8 + sizeof(SafeArray) + dims * 8);
	if (!p) return NULL;
	SafeArray *a = (SafeArray *)(p + 8);
	a->dims = dims;
	return a;
}
W(long, SafeArrayAllocDescriptor, uint32_t dims, SafeArray **out) { return (*out = descriptor(dims)) ? S_OK : E_INVALID; }
W(long, SafeArrayAllocDescriptorEx, uint16_t vt, uint32_t dims, SafeArray **out) {
	SafeArray *a = *out = descriptor(dims);
	if (!a) return E_INVALID;
	uint32_t v = vt;
	memcpy((uint8_t *)a - 4, &v, 4);
	a->elem = vt_size(vt);
	a->features = FADF_HAVEVARTYPE | features_of(vt);
	return S_OK;
}
W(long, SafeArrayAllocData, SafeArray *a) {
	if (!a || !a->elem) return E_INVALID;
	uint64_t total = count(a) * (uint64_t)a->elem;
	if (total > 1u << 28) return E_MEMORY;
	a->data = calloc(1, total ? total : 1);
	return a->data ? S_OK : E_MEMORY;
}
W(SafeArray *, SafeArrayCreate, uint16_t vt, uint32_t dims, const uint32_t *b) {
	SafeArray *a;
	if (!vt_size(vt) || !b || w_SafeArrayAllocDescriptorEx(vt, dims, &a)) return NULL;
	uint64_t total = 1;
	for (uint32_t i = 0; i < dims; i++) {
		a->bound[dims - 1 - i].n = b[2 * i]; a->bound[dims - 1 - i].low = (int32_t)b[2 * i + 1];
		total *= b[2 * i];
		if (total > 1 << 24) { free((uint8_t *)a - 8); return NULL; }
	}
	if (w_SafeArrayAllocData(a)) { free((uint8_t *)a - 8); return NULL; }
	return a;
}
W(SafeArray *, SafeArrayCreateEx, uint16_t vt, uint32_t dims, const uint32_t *b, void *extra) { return w_SafeArrayCreate(vt, dims, b); }
W(SafeArray *, SafeArrayCreateVector, uint16_t vt, int32_t low, uint32_t n) {
	uint32_t b[2] = {n, (uint32_t)low};
	SafeArray *a = w_SafeArrayCreate(vt, 1, b);
	if (a) a->features |= 0x2000; // FADF_CREATEVECTOR
	return a;
}
W(SafeArray *, SafeArrayCreateVectorEx, uint16_t vt, int32_t low, uint32_t n, void *extra) { return w_SafeArrayCreateVector(vt, low, n); }
static void release_items(SafeArray *a, size_t n) {
	if (!a->data) return;
	for (size_t i = 0; i < n; i++) {
		uint8_t *p = a->data + i * a->elem;
		if (a->features & FADF_BSTR) w_SysFreeString(*(wchar16 **)p);
		else if (a->features & (FADF_UNKNOWN | FADF_DISPATCH)) unk_release(*(void **)p);
		else if (a->features & FADF_VARIANT) w_VariantClear((Variant *)p);
		else break;
	}
}
W(long, SafeArrayDestroyData, SafeArray *a) {
	if (!a) return S_OK;
	if (a->locks) return HR(0x8002000d); // DISP_E_ARRAYISLOCKED
	release_items(a, count(a));
	if (a->features & (FADF_AUTO | FADF_STATIC | FADF_EMBEDDED | FADF_FIXEDSIZE)) { if (a->data) memset(a->data, 0, count(a) * a->elem); return S_OK; }
	free(a->data);
	a->data = NULL;
	return S_OK;
}
W(long, SafeArrayDestroyDescriptor, SafeArray *a) {
	if (!a) return S_OK;
	if (a->locks) return HR(0x8002000d);
	free((uint8_t *)a - 8);
	return S_OK;
}
W(long, SafeArrayDestroy, SafeArray *a) {
	long r = w_SafeArrayDestroyData(a);
	return r ? r : w_SafeArrayDestroyDescriptor(a);
}
static long copy_items(const SafeArray *a, SafeArray *to) {
	size_t n = count(a);
	for (size_t i = 0; i < n; i++) {
		const uint8_t *p = a->data + i * a->elem;
		uint8_t *q = to->data + i * a->elem;
		if (a->features & FADF_BSTR) { w_SysFreeString(*(wchar16 **)q); *(wchar16 **)q = bstr_dup(*(wchar16 *const *)p); }
		else if (a->features & (FADF_UNKNOWN | FADF_DISPATCH)) { unk_addref(*(void *const *)p); unk_release(*(void **)q); *(void **)q = *(void *const *)p; }
		else if (a->features & FADF_VARIANT) w_VariantCopy((Variant *)q, (const Variant *)p);
		else { memcpy(q, p, (n - i) * a->elem); break; }
	}
	return S_OK;
}
W(long, SafeArrayCopy, const SafeArray *a, SafeArray **out) {
	if (!out) return E_INVALID;
	*out = NULL;
	if (!a) return S_OK;
	SafeArray *c = descriptor(a->dims);
	if (!c) return E_MEMORY;
	memcpy((uint8_t *)c - 4, (const uint8_t *)a - 4, 4);
	c->elem = a->elem;
	c->features = a->features & ~(FADF_AUTO | FADF_STATIC | FADF_EMBEDDED | FADF_FIXEDSIZE | 0x2000);
	memcpy(c->bound, a->bound, a->dims * 8);
	if (w_SafeArrayAllocData(c)) return E_MEMORY;
	*out = c;
	return a->data ? copy_items(a, c) : S_OK;
}
W(long, SafeArrayCopyData, const SafeArray *a, SafeArray *to) {
	if (!a || !to || a->dims != to->dims || a->elem != to->elem || memcmp(a->bound, to->bound, a->dims * 8)) return E_INVALID;
	return copy_items(a, to);
}
W(long, SafeArrayRedim, SafeArray *a, const uint32_t *b) { // seule la derniere dimension (la premiere rangee) change
	if (!a || !b || !a->dims || a->features & FADF_FIXEDSIZE) return E_INVALID;
	if (a->locks) return HR(0x8002000d);
	size_t old = count(a), rest = a->bound[0].n ? old / a->bound[0].n : 0;
	if (!a->bound[0].n) { rest = 1; for (int i = 1; i < a->dims; i++) rest *= a->bound[i].n; }
	uint64_t n = (uint64_t)b[0] * rest;
	if (n * a->elem > 1u << 28) return E_MEMORY;
	for (size_t i = n; i < old; i++) {
		uint8_t *p = a->data + i * a->elem;
		if (a->features & FADF_BSTR) w_SysFreeString(*(wchar16 **)p);
		else if (a->features & (FADF_UNKNOWN | FADF_DISPATCH)) unk_release(*(void **)p);
		else if (a->features & FADF_VARIANT) w_VariantClear((Variant *)p);
	}
	uint8_t *d = realloc(a->data, n ? n * a->elem : 1);
	if (!d) return E_MEMORY;
	if (n > old) memset(d + old * a->elem, 0, (n - old) * a->elem);
	a->data = d;
	a->bound[0].n = b[0]; a->bound[0].low = (int32_t)b[1];
	return S_OK;
}
W(uint32_t, SafeArrayGetDim, const SafeArray *a) { return a ? a->dims : 0; }
W(uint32_t, SafeArrayGetElemsize, const SafeArray *a) { return a ? a->elem : 0; }
W(long, SafeArrayGetVartype, const SafeArray *a, uint16_t *vt) {
	if (!a || !vt) return E_INVALID;
	*vt = safe_vt(a);
	return *vt ? S_OK : E_INVALID;
}
W(long, SafeArrayLock, SafeArray *a) { if (!a) return E_INVALID; a->locks++; return S_OK; }
W(long, SafeArrayUnlock, SafeArray *a) { if (!a) return E_INVALID; if (!a->locks) return E_UNEXPECTED; a->locks--; return S_OK; }
W(long, SafeArrayAccessData, SafeArray *a, void **out) { if (!a || !out) return E_INVALID; a->locks++; *out = a->data; return S_OK; }
W(long, SafeArrayUnaccessData, SafeArray *a) { return w_SafeArrayUnlock(a); }
W(long, SafeArrayPtrOfIndex, SafeArray *a, const int32_t *idx, void **out) {
	if (!a || !idx || !out || !a->data) return E_INVALID;
	size_t off = 0, mul = 1;
	for (int i = 0; i < a->dims; i++) {
		uint32_t n = a->bound[a->dims - 1 - i].n, k = (uint32_t)(idx[i] - a->bound[a->dims - 1 - i].low);
		if (k >= n) return DISP_E_BADINDEX;
		off += k * mul;
		mul *= n;
	}
	*out = a->data + off * a->elem;
	return S_OK;
}
W(long, SafeArrayGetElement, SafeArray *a, const int32_t *idx, void *v) {
	void *p;
	long r = w_SafeArrayPtrOfIndex(a, idx, &p);
	if (r) return r;
	if (a->features & FADF_BSTR) *(wchar16 **)v = bstr_dup(*(wchar16 **)p);
	else if (a->features & FADF_VARIANT) { w_VariantInit(v); return w_VariantCopy(v, p); }
	else if (a->features & (FADF_UNKNOWN | FADF_DISPATCH)) unk_addref(*(void **)v = *(void **)p);
	else memcpy(v, p, a->elem);
	return S_OK;
}
W(long, SafeArrayPutElement, SafeArray *a, const int32_t *idx, void *v) {
	void *p;
	long r = w_SafeArrayPtrOfIndex(a, idx, &p);
	if (r) return r;
	if (a->features & FADF_BSTR) { wchar16 *c = bstr_dup(v); w_SysFreeString(*(wchar16 **)p); *(wchar16 **)p = c; } // v est la chaine elle-meme
	else if (a->features & (FADF_UNKNOWN | FADF_DISPATCH)) { unk_addref(v); unk_release(*(void **)p); *(void **)p = v; }
	else if (a->features & FADF_VARIANT) return w_VariantCopy(p, v);
	else memcpy(p, v, a->elem);
	return S_OK;
}
W(long, SafeArrayGetLBound, const SafeArray *a, uint32_t dim, int32_t *out) {
	if (!a || !out) return E_INVALID;
	if (!dim || dim > a->dims) return DISP_E_BADINDEX;
	*out = a->bound[a->dims - dim].low;
	return S_OK;
}
W(long, SafeArrayGetUBound, const SafeArray *a, uint32_t dim, int32_t *out) {
	if (!a || !out) return E_INVALID;
	if (!dim || dim > a->dims) return DISP_E_BADINDEX;
	*out = a->bound[a->dims - dim].low + a->bound[a->dims - dim].n - 1;
	return S_OK;
}

// --- IErrorInfo : par fil --------------------------------------------------------------------------------------------
typedef struct { const void *const *info, *const *create; _Atomic int refs; Guid guid; wchar16 *source, *desc, *help; DWORD context; } ErrorInfo;
static __thread void *last_error;
static long ei_query_(ErrorInfo *e, const void *iid, void **out) {
	*out = guid_ole(iid, 0) || guid_eq(iid, &(Guid){0x1cf2b120, 0x547d, 0x101b, {0x8e, 0x65, 8, 0, 0x2b, 0x2b, 0xd1, 0x19}}) ? (void *)&e->info
		: guid_eq(iid, &(Guid){0x22f03340, 0x547d, 0x101b, {0x8e, 0x65, 8, 0, 0x2b, 0x2b, 0xd1, 0x19}}) ? (void *)&e->create : NULL;
	if (!*out) return E_NOINTERFACE;
	e->refs++;
	return S_OK;
}
static uint32_t ei_release_(ErrorInfo *e) {
	int r = --e->refs;
	if (!r) { w_SysFreeString(e->source); w_SysFreeString(e->desc); w_SysFreeString(e->help); free(e); }
	return r;
}
static WINAPI long ei_query(ErrorInfo *e, const void *iid, void **out) { return ei_query_(e, iid, out); }
static WINAPI uint32_t ei_addref(ErrorInfo *e) { return ++e->refs; }
static WINAPI uint32_t ei_release(ErrorInfo *e) { return ei_release_(e); }
static WINAPI long ei_guid(ErrorInfo *e, Guid *g) { *g = e->guid; return S_OK; }
static WINAPI long ei_source(ErrorInfo *e, wchar16 **s) { *s = bstr_dup(e->source); return S_OK; }
static WINAPI long ei_desc(ErrorInfo *e, wchar16 **s) { *s = bstr_dup(e->desc); return S_OK; }
static WINAPI long ei_help(ErrorInfo *e, wchar16 **s) { *s = bstr_dup(e->help); return S_OK; }
static WINAPI long ei_context(ErrorInfo *e, DWORD *c) { *c = e->context; return S_OK; }
#define OFC(p) ((ErrorInfo *)((char *)(p) - offsetof(ErrorInfo, create)))
static WINAPI long ec_query(void *p, const void *iid, void **out) { return ei_query_(OFC(p), iid, out); }
static WINAPI uint32_t ec_addref(void *p) { return ++OFC(p)->refs; }
static WINAPI uint32_t ec_release(void *p) { return ei_release_(OFC(p)); }
static WINAPI long ec_guid(void *p, const Guid *g) { OFC(p)->guid = *g; return S_OK; }
static void set_text(wchar16 **to, const wchar16 *s) { w_SysFreeString(*to); *to = w_SysAllocString(s); }
static WINAPI long ec_source(void *p, const wchar16 *s) { set_text(&OFC(p)->source, s); return S_OK; }
static WINAPI long ec_desc(void *p, const wchar16 *s) { set_text(&OFC(p)->desc, s); return S_OK; }
static WINAPI long ec_help(void *p, const wchar16 *s) { set_text(&OFC(p)->help, s); return S_OK; }
static WINAPI long ec_context(void *p, DWORD c) { OFC(p)->context = c; return S_OK; }
W(long, CreateErrorInfo, void **out) {
	static const void *const iv[] = {(void *)ei_query, (void *)ei_addref, (void *)ei_release, (void *)ei_guid, (void *)ei_source, (void *)ei_desc, (void *)ei_help, (void *)ei_context};
	static const void *const cv[] = {(void *)ec_query, (void *)ec_addref, (void *)ec_release, (void *)ec_guid, (void *)ec_source, (void *)ec_desc, (void *)ec_help, (void *)ec_context};
	ErrorInfo *e = calloc(1, sizeof *e);
	e->info = iv; e->create = cv; e->refs = 1;
	*out = &e->create;
	return S_OK;
}
W(long, SetErrorInfo, DWORD reserved, void *info) {
	unk_addref(info);
	unk_release(last_error);
	last_error = info;
	return S_OK;
}
W(long, GetErrorInfo, DWORD reserved, void **out) {
	*out = last_error;
	last_error = NULL;
	return *out ? S_OK : S_FALSE;
}
// Les programmes importent oleaut32 par numero.
#define ORD(n, f) ALIAS_AS("oleaut32#" #n, w_##f)
ORD(2, SysAllocString) ORD(3, SysReAllocString) ORD(4, SysAllocStringLen) ORD(5, SysReAllocStringLen) ORD(6, SysFreeString) ORD(7, SysStringLen)
ORD(8, VariantInit) ORD(9, VariantClear) ORD(10, VariantCopy) ORD(11, VariantCopyInd) ORD(12, VariantChangeType) ORD(13, VariantTimeToDosDateTime) ORD(14, DosDateTimeToVariantTime)
ORD(15, SafeArrayCreate) ORD(16, SafeArrayDestroy) ORD(17, SafeArrayGetDim) ORD(18, SafeArrayGetElemsize) ORD(19, SafeArrayGetUBound) ORD(20, SafeArrayGetLBound)
ORD(21, SafeArrayLock) ORD(22, SafeArrayUnlock) ORD(23, SafeArrayAccessData) ORD(24, SafeArrayUnaccessData) ORD(25, SafeArrayGetElement) ORD(26, SafeArrayPutElement) ORD(27, SafeArrayCopy)
ORD(36, SafeArrayAllocDescriptor) ORD(37, SafeArrayAllocData) ORD(38, SafeArrayDestroyDescriptor) ORD(39, SafeArrayDestroyData) ORD(40, SafeArrayRedim) ORD(41, SafeArrayAllocDescriptorEx)
ORD(42, SafeArrayCreateEx) ORD(43, SafeArrayCreateVectorEx) ORD(77, SafeArrayGetVartype) ORD(94, VarDateFromStr) ORD(104, VarCyFromStr) ORD(147, VariantChangeTypeEx) ORD(148, SafeArrayPtrOfIndex)
ORD(64, VarI4FromStr) ORD(84, VarR8FromStr) ORD(125, VarBoolFromStr) ORD(277, VarUI4FromStr) ORD(110, VarBstrFromI4) ORD(112, VarBstrFromR8) ORD(114, VarBstrFromDate) ORD(116, VarBstrFromBool)
ORD(149, SysStringByteLen) ORD(150, SysAllocStringByteLen)
ORD(184, SystemTimeToVariantTime) ORD(185, VariantTimeToSystemTime) ORD(200, GetErrorInfo) ORD(201, SetErrorInfo) ORD(202, CreateErrorInfo)
ORD(313, VarBstrCat) ORD(314, VarBstrCmp) ORD(411, SafeArrayCreateVector) ORD(412, SafeArrayCopyData)
