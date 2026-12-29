// Fichiers .ini (GetPrivateProfile...) : relus a chaque appel, reecrits en entier. UTF-16 accepte et garde.
// Un nom sans dossier designe C:\Windows, comme sous Windows.
#include "noyau.h"
#include <ctype.h>

static void ini_path(const char *file, char *out, size_t n) {
	char t[4096];
	if (!file) file = "win.ini";
	if (!strpbrk(file, "\\/:")) { snprintf(t, sizeof t, "C:\\Windows\\%s", file); file = t; }
	win2lin(file, out, n);
}
static char *ini_load(const char *path, bool *wide) {
	*wide = false;
	FILE *f = fopen(path, "rbe");
	if (!f) return strdup("");
	char *t = calloc(1, (1 << 20) + 4);
	size_t n = fread(t, 1, 1 << 20, f);
	fclose(f);
	if (n >= 2 && (uint8_t)t[0] == 0xff && (uint8_t)t[1] == 0xfe) {
		char *u = calloc(1, 3 << 20);
		u16_to_u8((wchar16 *)(t + 2), (n - 2) / 2, u, (3 << 20) - 1);
		free(t);
		*wide = true;
		return u;
	}
	return t;
}
static char *trim(char *s) {
	while (*s == ' ' || *s == '\t') s++;
	char *e = s + strlen(s);
	while (e > s && (e[-1] == ' ' || e[-1] == '\t' || e[-1] == '\r')) *--e = 0;
	return s;
}
// Liste de chaines separees par des zeros, terminee par un zero de plus.
typedef struct { char *p; size_t n, cap; } List;
static void put(List *l, const char *s) {
	size_t k = strlen(s) + 1;
	if (l->n + k + 1 > l->cap) { l->cap = (l->n + k) * 2 + 64; l->p = realloc(l->p, l->cap); }
	memcpy(l->p + l->n, s, k);
	l->n += k;
	l->p[l->n] = 0;
}
enum { VALUE, KEYS, SECTIONS, SECTION };
// Cherche dans le fichier. Faux si la valeur (ou la section) est absente.
static bool ini_read(const char *file, const char *sec, const char *key, int what, List *out) {
	char p[4096];
	ini_path(file, p, sizeof p);
	bool wide, in = false, found = false;
	char *t = ini_load(p, &wide), *save = NULL;
	char *start = !strncmp(t, "\xef\xbb\xbf", 3) ? t + 3 : t;
	for (char *line = strtok_r(start, "\n", &save); line; line = strtok_r(NULL, "\n", &save)) {
		char *l = trim(line);
		if (*l == '[') {
			if (in && what != SECTIONS) break;
			char *c = strchr(l, ']');
			if (c) *c = 0;
			if (what == SECTIONS) { put(out, l + 1); found = true; continue; }
			in = !strcasecmp(l + 1, sec);
			if (in && what != VALUE) found = true;
		} else if (in && *l && *l != ';') {
			char *eq = strchr(l, '=');
			if (what == SECTION) {
				if (eq) {
					*eq = 0;
					char *k = trim(l), *v = trim(eq + 1), *j = malloc(strlen(k) + strlen(v) + 2);
					sprintf(j, "%s=%s", k, v);
					put(out, j);
					free(j);
				} else put(out, l);
			} else if (eq) {
				*eq = 0;
				char *name = trim(l), *val = trim(eq + 1);
				if (what == KEYS) put(out, name);
				else if (!strcasecmp(name, key)) {
					size_t v = strlen(val);
					if (v > 1 && (*val == '"' || *val == '\'') && val[v - 1] == *val) { val[v - 1] = 0; val++; }
					put(out, val);
					found = true;
					break;
				}
			}
		}
	}
	free(t);
	return found;
}
// Valeur ou liste, en UTF-8 ; renvoie dans out une liste (un seul element pour une valeur).
static int ini_get(const char *sec, const char *key, const char *def, const char *file, List *out) {
	int what = !sec ? SECTIONS : !key ? KEYS : VALUE;
	if (!ini_read(file, sec, key, what, out) && what == VALUE) {
		char *d = strdup(def ? def : "");
		for (size_t n = strlen(d); n && d[n - 1] == ' ';) d[--n] = 0;
		put(out, d);
		free(d);
	}
	if (!out->p) { out->p = calloc(2, 1); out->cap = 2; }
	return what;
}
static DWORD give_w(const List *l, wchar16 *out, DWORD n, bool list) {
	if (!out || !n) return 0;
	size_t bytes = list ? l->n : strlen(l->p);
	wchar16 *w = malloc((bytes + 2) * 2);
	int len = bytes ? u8_to_u16(l->p, bytes, w, bytes + 1) : 0;
	DWORD r;
	if (!list) {
		if ((DWORD)len >= n) len = n - 1;
		memcpy(out, w, len * 2);
		out[len] = 0;
		r = len;
	} else if ((DWORD)len < n) { // liste : tous les elements avec leur zero, puis un zero de plus
		memcpy(out, w, len * 2);
		out[len] = 0;
		if (!len && n > 1) out[1] = 0;
		r = len;
	} else { // trop court : deux zeros a la fin
		if (n >= 2) { memcpy(out, w, (n - 2) * 2); out[n - 2] = out[n - 1] = 0; r = n - 2; }
		else { out[0] = 0; r = 0; }
	}
	free(w);
	return r;
}
static DWORD give_a(const List *l, char *out, DWORD n, bool list) {
	if (!out || !n) return 0;
	size_t len = list ? l->n : strlen(l->p);
	if (!list) {
		if (len >= n) len = n - 1;
		memcpy(out, l->p, len);
		out[len] = 0;
		return len;
	}
	if (len < n) {
		memcpy(out, l->p, len);
		out[len] = 0;
		if (!len && n > 1) out[1] = 0;
		return len;
	}
	if (n < 2) { out[0] = 0; return 0; }
	memcpy(out, l->p, n - 2);
	out[n - 2] = out[n - 1] = 0;
	return n - 2;
}
W(DWORD, GetPrivateProfileStringW, const wchar16 *sec, const wchar16 *key, const wchar16 *def, wchar16 *out, DWORD n, const wchar16 *file) {
	char *s = u8dup(sec), *k = u8dup(key), *d = u8dup(def), *f = u8dup(file);
	List l = {0};
	int what = ini_get(s, k, d, f, &l);
	DWORD r = give_w(&l, out, n, what != VALUE);
	free(l.p); free(s); free(k); free(d); free(f);
	return r;
}
W(DWORD, GetPrivateProfileStringA, const char *sec, const char *key, const char *def, char *out, DWORD n, const char *file) {
	List l = {0};
	int what = ini_get(sec, key, def, file, &l);
	DWORD r = give_a(&l, out, n, what != VALUE);
	free(l.p);
	return r;
}
static unsigned ini_int(const char *sec, const char *key, int def, const char *file) {
	List l = {0};
	if (!sec || !key || !ini_read(file, sec, key, VALUE, &l)) { free(l.p); return def; }
	const char *p = l.p;
	bool neg = *p == '-';
	if (*p == '-' || *p == '+') p++;
	unsigned v = 0;
	if (p[0] == '0' && (p[1] | 32) == 'x') v = strtoul(p + 2, NULL, 16);
	else while (isdigit((uint8_t)*p)) v = v * 10 + *p++ - '0';
	free(l.p);
	return neg ? 0u - v : v;
}
W(unsigned, GetPrivateProfileIntW, const wchar16 *sec, const wchar16 *key, int def, const wchar16 *file) {
	char *s = u8dup(sec), *k = u8dup(key), *f = u8dup(file);
	unsigned r = ini_int(s, k, def, f);
	free(s); free(k); free(f);
	return r;
}
W(unsigned, GetPrivateProfileIntA, const char *sec, const char *key, int def, const char *file) { return ini_int(sec, key, def, file); }
W(DWORD, GetPrivateProfileSectionW, const wchar16 *sec, wchar16 *out, DWORD n, const wchar16 *file) {
	char *s = u8dup(sec), *f = u8dup(file);
	List l = {0};
	ini_read(f, s ? s : "", NULL, SECTION, &l);
	if (!l.p) l.p = calloc(2, 1);
	DWORD r = give_w(&l, out, n, true);
	free(l.p); free(s); free(f);
	return r;
}
W(DWORD, GetPrivateProfileSectionA, const char *sec, char *out, DWORD n, const char *file) {
	List l = {0};
	ini_read(file, sec ? sec : "", NULL, SECTION, &l);
	if (!l.p) l.p = calloc(2, 1);
	DWORD r = give_a(&l, out, n, true);
	free(l.p);
	return r;
}
W(DWORD, GetPrivateProfileSectionNamesW, wchar16 *out, DWORD n, const wchar16 *file) { return w_GetPrivateProfileStringW(NULL, NULL, NULL, out, n, file); }
W(DWORD, GetPrivateProfileSectionNamesA, char *out, DWORD n, const char *file) { return w_GetPrivateProfileStringA(NULL, NULL, NULL, out, n, file); }
W(unsigned, GetProfileIntW, const wchar16 *sec, const wchar16 *key, int def) { return w_GetPrivateProfileIntW(sec, key, def, NULL); }
W(unsigned, GetProfileIntA, const char *sec, const char *key, int def) { return ini_int(sec, key, def, NULL); }
W(DWORD, GetProfileStringW, const wchar16 *sec, const wchar16 *key, const wchar16 *def, wchar16 *out, DWORD n) { return w_GetPrivateProfileStringW(sec, key, def, out, n, NULL); }
W(DWORD, GetProfileStringA, const char *sec, const char *key, const char *def, char *out, DWORD n) { return w_GetPrivateProfileStringA(sec, key, def, out, n, NULL); }

// Ecriture : cle nulle = la section entiere ; valeur nulle = la cle. section_body remplace tout le contenu.
static BOOL ini_write(const char *sec, const char *key, const char *val, const char *body, const char *file) {
	if (!sec) return 1;
	char p[4096], *out = NULL;
	ini_path(file, p, sizeof p);
	bool wide, in = false, done = false, seen = false;
	char *t = ini_load(p, &wide);
	size_t size = 0;
	FILE *m = open_memstream(&out, &size);
	for (char *l = t, *next; *l; l = next) {
		char *e = strchr(l, '\n');
		next = e ? e + 1 : l + strlen(l);
		char *copy = strndup(l, next - l), *c = copy;
		c[strcspn(c, "\r\n")] = 0;
		c = trim(c);
		bool drop = false;
		if (*c == '[') {
			if (in && !done && key && val) fprintf(m, "%s=%s\r\n", key, val);
			if (in) done = true;
			char *q = strchr(c, ']');
			if (q) *q = 0;
			in = !seen && !strcasecmp(c + 1, sec);
			if (in) seen = true;
			drop = in && !key && !body;
			if (in && body) {
				fwrite(l, 1, next - l, m);
				if (!e) fputs("\r\n", m);
				for (const char *b = body; *b; b += strlen(b) + 1) fprintf(m, "%s\r\n", b);
				done = true;
				drop = true;
			}
		} else if (in) {
			char *eq = strchr(c, '=');
			if (!key) drop = true;
			else if (eq) {
				*eq = 0;
				char *old = trim(c);
				if (!done && !strcasecmp(old, key)) {
					drop = true;
					if (val) fprintf(m, "%s=%s\r\n", old, val); // le nom garde sa casse
					done = true;
				}
			}
		}
		if (!drop) fwrite(l, 1, next - l, m);
		free(copy);
	}
	if (!done && ((key && val) || body)) {
		if (size || ftell(m) > 0) { fflush(m); if (size && out[size - 1] != '\n') fputs("\r\n", m); }
		if (!seen) fprintf(m, "[%s]\r\n", sec);
		if (body) for (const char *b = body; *b; b += strlen(b) + 1) fprintf(m, "%s\r\n", b);
		else fprintf(m, "%s=%s\r\n", key, val);
	}
	fclose(m);
	FILE *f = fopen(p, "wbe");
	BOOL ok = f != NULL;
	if (f && wide) {
		wchar16 *u = u16dup(out);
		fwrite("\xff\xfe", 1, 2, f);
		fwrite(u, 2, wlen(u), f);
		free(u);
	} else if (f) fwrite(out, 1, size, f);
	if (f) fclose(f); else set_errno_last();
	free(out); free(t);
	return ok;
}
W(BOOL, WritePrivateProfileStringA, const char *sec, const char *key, const char *val, const char *file) { return ini_write(sec, key, val, NULL, file); }
W(BOOL, WritePrivateProfileStringW, const wchar16 *sec, const wchar16 *key, const wchar16 *val, const wchar16 *file) {
	char *s = u8dup(sec), *k = u8dup(key), *v = u8dup(val), *f = u8dup(file);
	BOOL r = ini_write(s, k, v, NULL, f);
	free(s); free(k); free(v); free(f);
	return r;
}
W(BOOL, WritePrivateProfileSectionA, const char *sec, const char *body, const char *file) { return ini_write(sec, NULL, NULL, body, file); }
W(BOOL, WritePrivateProfileSectionW, const wchar16 *sec, const wchar16 *body, const wchar16 *file) {
	char *s = u8dup(sec), *f = u8dup(file);
	List l = {0};
	for (const wchar16 *p = body; p && *p; p += wlen(p) + 1) { char *x = u8dup(p); put(&l, x); free(x); }
	BOOL r = ini_write(s, NULL, NULL, body ? (l.p ? l.p : "") : NULL, f);
	free(l.p); free(s); free(f);
	return r;
}
W(BOOL, WriteProfileStringA, const char *sec, const char *key, const char *val) { return ini_write(sec, key, val, NULL, NULL); }
W(BOOL, WriteProfileStringW, const wchar16 *sec, const wchar16 *key, const wchar16 *val) { return w_WritePrivateProfileStringW(sec, key, val, NULL); }
