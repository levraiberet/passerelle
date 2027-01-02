// UTF-16 <-> UTF-8 (la page de codes "ANSI" des programmes est UTF-8), chemins Windows <-> Linux, environnement.
#include "passe.h"
#include "vite.h"
#include <dirent.h>

char c_root[512];
char **envv;
int nenv;

size_t wlen(const wchar16 *s) { return v_wcslen(s); }
// n < 0 : jusqu'au zero. cap = 0 : calcule seulement la place. Le zero final est ajoute s'il y a la place, jamais compte.
int u16_to_u8(const wchar16 *in, int n, char *out, int cap) {
	if (n < 0) n = wlen(in);
	int o = 0;
	for (int i = 0; i < n; i++) {
		uint32_t c = in[i];
		if (c < 0x80 && i + 16 <= n && (!cap || o + 16 <= cap)) { // 16 caracteres ASCII d'un coup
			__m128i x = LD(in + i), y = LD(in + i + 8);
			if (_mm_movemask_epi8(_mm_cmpeq_epi16(_mm_and_si128(_mm_or_si128(x, y), _mm_set1_epi16((short)0xff80)), _mm_setzero_si128())) == 0xffff) {
				if (cap) ST(out + o, _mm_packus_epi16(x, y));
				o += 16; i += 15;
				continue;
			}
		}
		if (c >= 0xd800 && c < 0xdc00 && i + 1 < n && in[i + 1] >= 0xdc00 && in[i + 1] < 0xe000) c = 0x10000 + ((c - 0xd800) << 10) + (in[++i] - 0xdc00);
		char b[4];
		int k = 1;
		if (c < 0x80) b[0] = c;
		else if (c < 0x800) { b[0] = 0xc0 | c >> 6; b[1] = 0x80 | (c & 63); k = 2; }
		else if (c < 0x10000) { b[0] = 0xe0 | c >> 12; b[1] = 0x80 | (c >> 6 & 63); b[2] = 0x80 | (c & 63); k = 3; }
		else { b[0] = 0xf0 | c >> 18; b[1] = 0x80 | (c >> 12 & 63); b[2] = 0x80 | (c >> 6 & 63); b[3] = 0x80 | (c & 63); k = 4; }
		if (cap && o + k > cap) break;
		if (cap) memcpy(out + o, b, k);
		o += k;
	}
	if (o < cap) out[o] = 0;
	return o;
}
int u8_to_u16(const char *in, int n, wchar16 *out, int cap) {
	if (n < 0) n = strlen(in);
	const uint8_t *s = (const uint8_t *)in;
	int o = 0;
	for (int i = 0; i < n;) {
		if (s[i] < 0x80 && i + 16 <= n && (!cap || o + 16 <= cap)) {
			__m128i x = LD(s + i);
			if (!_mm_movemask_epi8(x)) {
				if (cap) { ST(out + o, _mm_unpacklo_epi8(x, _mm_setzero_si128())); ST(out + o + 8, _mm_unpackhi_epi8(x, _mm_setzero_si128())); }
				o += 16; i += 16;
				continue;
			}
		}
		uint32_t c = s[i++];
		int k = c >= 0xf0 ? 3 : c >= 0xe0 ? 2 : c >= 0xc0 ? 1 : 0;
		if (k) {
			c &= 0x3f >> k;
			for (; k && i < n && (s[i] & 0xc0) == 0x80; k--) c = c << 6 | (s[i++] & 63);
			if (k) c = 0xfffd;
		} else if (c >= 0x80) c = 0xfffd;
		int need = c >= 0x10000 ? 2 : 1;
		if (cap && o + need > cap) break;
		if (cap) {
			if (need == 1) out[o] = c;
			else { out[o] = 0xd800 + ((c - 0x10000) >> 10); out[o + 1] = 0xdc00 + (c & 0x3ff); }
		}
		o += need;
	}
	if (o < cap) out[o] = 0;
	return o;
}
char *u8dup(const wchar16 *w) {
	if (!w) return NULL;
	int n = u16_to_u8(w, -1, NULL, 0);
	char *s = malloc(n + 1);
	u16_to_u8(w, -1, s, n + 1);
	s[n] = 0;
	return s;
}
wchar16 *u16dup(const char *s) {
	int n = u8_to_u16(s, -1, NULL, 0);
	wchar16 *w = malloc((n + 1) * 2);
	u8_to_u16(s, -1, w, n + 1);
	w[n] = 0;
	return w;
}

// Windows ne distingue pas la casse : on corrige chaque composant qui n'existe pas tel quel.
static void fix_case(char *p) {
	struct stat st;
	if (!lstat(p, &st)) return;
	for (char *a = p + 1; *a;) {
		char *b = strchr(a, '/');
		if (b) *b = 0;
		if (lstat(p, &st)) {
			char save = a[-1];
			a[-1] = 0;
			DIR *d = opendir(a - 1 == p ? "/" : p[0] ? p : ".");
			a[-1] = save;
			struct dirent *e;
			bool ok = false;
			while (d && (e = readdir(d))) if (!strcasecmp(e->d_name, a)) { memcpy(a, e->d_name, strlen(a)); ok = true; break; }
			if (d) closedir(d);
			if (!ok) { if (b) *b = '/'; return; }
		}
		if (!b) return;
		*b = '/';
		a = b + 1;
	}
}
// C:\ -> dossier de l'utilisateur, Z:\ -> racine Linux. Les chemins "/..." existants restent des chemins Linux.
#ifdef __i386__
__thread bool wow_off; // Wow64DisableWow64FsRedirection, fil par fil
// Redirection WOW64 d'un programme 32 bits : System32 est SysWOW64, et Sysnative est le vrai System32.
static bool segment(const char **p, const char *nom) { // *p commence par un separateur puis ce nom entier
	const char *s = *p;
	size_t n = strlen(nom);
	if ((*s != '\\' && *s != '/') || strncasecmp(s + 1, nom, n) || (s[1 + n] && s[1 + n] != '\\' && s[1 + n] != '/')) return false;
	*p = s + 1 + n;
	return true;
}
static const char *wow64(const char *w, char *tmp, size_t n) {
	const char *p = w;
	if (!segment(&p, "Windows")) return w;
	const char *q = p, *to;
	if (segment(&q, "Sysnative")) to = "System32";
	else if (!wow_off && segment(&q, "System32")) {
		const char *r = q; // ces dossiers-la sont communs aux deux
		if (segment(&r, "catroot") || segment(&r, "catroot2") || segment(&r, "driverstore") || segment(&r, "logfiles") || segment(&r, "spool") || (segment(&r, "drivers") && segment(&r, "etc"))) return w;
		to = "SysWOW64";
	} else return w;
	snprintf(tmp, n, "\\Windows\\%s%s", to, q);
	return tmp;
}
#endif
void win2lin(const char *w, char *out, size_t n) {
	if (!strncmp(w, "\\\\?\\", 4) || !strncmp(w, "\\??\\", 4)) w += 4;
	else if (!strncmp(w, "\\\\.\\", 4) && ((w[4] && w[5] == ':') || !strcasecmp(w + 4, "nul") || !strcasecmp(w + 4, "con"))) w += 4;
	const char *root = "";
	if (w[0] && w[1] == ':') {
		if ((w[0] | 32) == 'z') root = "";
		else root = c_root;
		w += 2;
		if (*w != '\\' && *w != '/') { // "C:fichier" : relatif
			if (!*w) w = "/";
			else root = "";
		}
	} else if (w[0] == '\\') root = c_root;
	else if (w[0] == '/') {
		char first[256];
		snprintf(first, sizeof first, "/%.*s", (int)strcspn(w + 1, "/\\"), w + 1);
		if (access(first, F_OK)) root = c_root;
	} else if (!strcasecmp(w, "nul")) w = "/dev/null";
	else if (!strcasecmp(w, "con") || !strcasecmp(w, "conout$") || !strcasecmp(w, "conin$")) w = "/dev/tty";
#ifdef __i386__
	char redirige[4096];
	if (root == c_root) w = wow64(w, redirige, sizeof redirige);
#endif
	snprintf(out, n, "%s%s", root, w);
	for (char *p = out + strlen(root); *p; p++) if (*p == '\\') *p = '/';
	size_t l = strlen(out);
	while (l > 1 && out[l - 1] == '/') out[--l] = 0;
	if (*out) fix_case(out);
}
void w2lin(const wchar16 *w, char *out, size_t n) {
	char t[4096];
	if (u16_to_u8(w, -1, t, sizeof t - 1) >= (int)sizeof t - 1) t[0] = 0;
	t[sizeof t - 1] = 0;
	win2lin(t, out, n);
}
void lin2win(const char *l, char *out, size_t n) {
	size_t r = strlen(c_root);
	if (r && !strncmp(l, c_root, r) && (!l[r] || l[r] == '/')) snprintf(out, n, "C:%s", l[r] ? l + r : "\\");
	else snprintf(out, n, "Z:%s", l);
	for (char *p = out; *p; p++) if (*p == '/') *p = '\\';
}

const char *env_get(const char *k) {
	size_t n = strlen(k);
	for (int i = 0; i < nenv; i++) if (!strncasecmp(envv[i], k, n) && envv[i][n] == '=') return envv[i] + n + 1;
	return NULL;
}
void env_set(const char *k, const char *v) {
	size_t n = strlen(k);
	int i = 0;
	while (i < nenv && !(!strncasecmp(envv[i], k, n) && envv[i][n] == '=')) i++;
	if (!v) {
		if (i < nenv) { memmove(envv + i, envv + i + 1, (--nenv - i) * sizeof *envv); envv[nenv] = NULL; }
		return;
	}
	char *s = malloc(n + strlen(v) + 2);
	sprintf(s, "%s=%s", k, v);
	if (i == nenv) { envv = realloc(envv, (nenv + 2) * sizeof *envv); envv[++nenv] = NULL; }
	envv[i] = s;
}
