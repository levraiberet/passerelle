// Ressources (.rsrc) : chaines, version, icones ; extraction du nom et de l'icone pour le bureau.
#include "passe.h"
#include <zlib.h>

static uint16_t r16(const uint8_t *p) { uint16_t v; memcpy(&v, p, 2); return v; }
static uint32_t r32(const uint8_t *p) { uint32_t v; memcpy(&v, p, 4); return v; }

// Une entree d'un repertoire de ressources. key : entier (< 65536) ou chaine UTF-16 ; NULL : la premiere.
static uint32_t entry(const uint8_t *base, uint32_t size, uint32_t dir, const void *key, bool first) {
	if (dir > size || size - dir < 16) return 0;
	uint32_t n = r16(base + dir + 12) + r16(base + dir + 14);
	if (n > 4096 || size - dir - 16 < n * 8) return 0;
	for (uint32_t i = 0; i < n; i++) {
		const uint8_t *e = base + dir + 16 + 8 * i;
		uint32_t id = r32(e), to = r32(e + 4);
		if (first) return to;
		if ((uintptr_t)key < 0x10000) { if (id == (uint32_t)(uintptr_t)key) return to; }
		else if (id >> 31) {
			uint32_t off = id & 0x7fffffff;
			if (off > size - 2) return 0;
			uint32_t l = r16(base + off);
			if (size - off - 2 < l * 2) return 0;
			const wchar16 *k = key;
			uint32_t j = 0;
			while (j < l && k[j]) { uint16_t a = r16(base + off + 2 + 2 * j), b = k[j]; if (a >= 'a' && a <= 'z') a -= 32; if (b >= 'a' && b <= 'z') b -= 32; if (a != b) break; j++; }
			if (j == l && !k[j]) return to;
		}
	}
	return 0;
}
uint16_t nls_user_lcid(void); // nls.c
const uint8_t *res_find(const Module *m, const void *type, const void *name, uint32_t *size) {
	uint32_t va = m->dir[2].va, len = m->dir[2].size;
	const uint8_t *base = va ? rva(m, va, len) : NULL;
	if (!base) return NULL;
	// "#123" designe l'identifiant 123
	const wchar16 *s = name;
	if ((uintptr_t)name >= 0x10000 && s[0] == '#') { unsigned v = 0; for (int i = 1; s[i] >= '0' && s[i] <= '9'; i++) v = v * 10 + s[i] - '0'; name = (void *)(uintptr_t)v; }
	uint32_t a = entry(base, len, 0, type, false);
	if (!(a >> 31)) return NULL;
	uint32_t b = entry(base, len, a & 0x7fffffff, name, !name);
	if (!(b >> 31)) return NULL;
	uint32_t c = entry(base, len, b & 0x7fffffff, (void *)(uintptr_t)nls_user_lcid(), false);
	if (!c) c = entry(base, len, b & 0x7fffffff, NULL, true);
	if (!c || c >> 31 || c > len || len - c < 16) return NULL;
	uint32_t drva = r32(base + c), dsz = r32(base + c + 4);
	const uint8_t *d = rva(m, drva, dsz);
	if (d && size) *size = dsz;
	return d;
}
const wchar16 *res_string(const Module *m, unsigned id, int *len) {
	uint32_t size;
	const uint8_t *p = res_find(m, (void *)6, (void *)(uintptr_t)(id / 16 + 1), &size), *end;
	if (!p) return NULL;
	end = p + size;
	for (unsigned i = 0; i <= id % 16; i++) {
		if (p + 2 > end) return NULL;
		unsigned l = r16(p);
		if (p + 2 + 2 * l > end) return NULL;
		if (i == id % 16) { *len = l; return l ? (const wchar16 *)(p + 2) : NULL; }
		p += 2 + 2 * l;
	}
	return NULL;
}
// VERSIONINFO : arbre de blocs ; on cherche le bloc dont la cle est "key".
bool res_version(const Module *m, const char *key, char *out, size_t n) {
	uint32_t size;
	const uint8_t *p = res_find(m, (void *)16, (void *)1, &size);
	if (!p || size > 1 << 20) return false;
	size_t kl = strlen(key);
	for (size_t i = 6; i + 2 * kl + 2 < size; i += 2) {
		size_t j = 0;
		while (j < kl && r16(p + i + 2 * j) == (uint8_t)key[j]) j++;
		if (j != kl || r16(p + i + 2 * kl)) continue;
		size_t v = i + 2 * kl + 2;
		while (v + 2 <= size && !r16(p + v)) v += 2;
		wchar16 w[256];
		int k = 0;
		while (k < 255 && v + 2 <= size && r16(p + v)) { w[k++] = r16(p + v); v += 2; }
		u16_to_u8(w, k, out, n - 1);
		out[n - 1] = 0;
		return true;
	}
	return false;
}

// Image DIB d'une icone (hauteur double : couleurs puis masque) vers ARGB.
static uint32_t *dib_icon(const uint8_t *d, uint32_t size, int *w, int *h) {
	if (size < 40 || r32(d) < 40 || r32(d) > 124) return NULL;
	int W = r32(d + 4), H = (int)r32(d + 8) / 2, bpp = r16(d + 14);
	if (W < 1 || H < 1 || W > 512 || H > 512 || r32(d + 16) != 0 || (bpp != 1 && bpp != 4 && bpp != 8 && bpp != 24 && bpp != 32)) return NULL;
	uint32_t colors = bpp <= 8 ? (r32(d + 32) ? r32(d + 32) : 1u << bpp) : 0;
	if (colors > 256) return NULL;
	size_t pal = r32(d), bits = pal + colors * 4, stride = (W * bpp + 31) / 32 * 4, mask = bits + stride * H, mstride = (W + 31) / 32 * 4;
	if (mask > size) return NULL;
	bool hasmask = mask + mstride * H <= size, alpha = false;
	uint32_t *px = calloc(W * H, 4);
	for (int y = 0; y < H; y++) {
		const uint8_t *r = d + bits + stride * (H - 1 - y);
		for (int x = 0; x < W; x++) {
			uint32_t c;
			if (bpp == 32) { c = r32(r + 4 * x); alpha |= c >> 24 != 0; }
			else if (bpp == 24) c = 0xff000000 | r[3 * x] | r[3 * x + 1] << 8 | r[3 * x + 2] << 16;
			else {
				unsigned i = bpp == 8 ? r[x] : bpp == 4 ? (x & 1 ? r[x / 2] & 15 : r[x / 2] >> 4) : r[x / 8] >> (7 - x % 8) & 1;
				c = 0xff000000 | (i < colors ? r32(d + pal + 4 * i) & 0xffffff : 0);
			}
			px[y * W + x] = c;
		}
	}
	if (!alpha) for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) {
		bool clear = hasmask && d[mask + mstride * (H - 1 - y) + x / 8] >> (7 - x % 8) & 1;
		px[y * W + x] = clear ? 0 : px[y * W + x] | 0xff000000;
	}
	*w = W; *h = H;
	return px;
}
// La meilleure image du groupe d'icones pour la taille voulue ; renvoie ses octets bruts.
static const uint8_t *icon_data(const Module *m, const void *name, int want, uint32_t *size) {
	uint32_t gs;
	const uint8_t *g = res_find(m, (void *)14, name, &gs);
	if (!g || gs < 6) return NULL;
	unsigned n = r16(g + 4), best = 0;
	int score = -1;
	if (6 + 14 * n > gs) return NULL;
	for (unsigned i = 0; i < n; i++) {
		const uint8_t *e = g + 6 + 14 * i;
		int w = e[0] ? e[0] : 256, bpp = r16(e + 6);
		int s = (w >= want ? 100000 - (w - want) * 100 : w * 100) + bpp;
		if (s > score) { score = s; best = r16(e + 12); }
	}
	return score < 0 ? NULL : res_find(m, (void *)3, (void *)(uintptr_t)best, size);
}
uint32_t *res_icon(const Module *m, const void *name, int want, int *w, int *h) {
	uint32_t size;
	const uint8_t *d = icon_data(m, name, want, &size);
	return d ? dib_icon(d, size, w, h) : NULL; // les icones PNG (256 px) ne sont pas decodees ici
}
static void chunk(FILE *f, const char *type, const uint8_t *data, uint32_t n) {
	uint8_t b[8] = {n >> 24, n >> 16, n >> 8, n, type[0], type[1], type[2], type[3]};
	fwrite(b, 1, 8, f);
	if (n) fwrite(data, 1, n, f);
	uint32_t c = crc32(crc32(0, b + 4, 4), data, n);
	uint8_t e[4] = {c >> 24, c >> 16, c >> 8, c};
	fwrite(e, 1, 4, f);
}
bool res_icon_png(const Module *m, FILE *f) { // f deja ouvert par l'appelant
	uint32_t size;
	const uint8_t *d = icon_data(m, NULL, 128, &size);
	if (!d) return false;
	int w, h;
	uint32_t *px = NULL;
	bool png = size > 8 && !memcmp(d, "\x89PNG", 4);
	if (!png && !(px = dib_icon(d, size, &w, &h))) return false;
	if (png) fwrite(d, 1, size, f);
	else {
		size_t n = (size_t)(w * 4 + 1) * h;
		uint8_t *raw = malloc(n), *z = malloc(compressBound(n));
		for (int y = 0; y < h; y++) {
			raw[(size_t)(w * 4 + 1) * y] = 0;
			for (int x = 0; x < w; x++) {
				uint32_t c = px[y * w + x];
				uint8_t *o = raw + (size_t)(w * 4 + 1) * y + 1 + 4 * x;
				o[0] = c >> 16; o[1] = c >> 8; o[2] = c; o[3] = c >> 24;
			}
		}
		uLongf zn = compressBound(n);
		compress2(z, &zn, raw, n, 9);
		fwrite("\x89PNG\r\n\x1a\n", 1, 8, f);
		uint8_t ih[13] = {0, 0, w >> 8, w, 0, 0, h >> 8, h, 8, 6, 0, 0, 0};
		chunk(f, "IHDR", ih, 13);
		chunk(f, "IDAT", z, zn);
		chunk(f, "IEND", NULL, 0);
		free(raw); free(z);
	}
	free(px);
	return !fflush(f) && !ferror(f);
}

// --- version.dll : la ressource de version d'un fichier sur disque, sans le charger -------------------------------
static bool get(FILE *f, long at, void *p, size_t n) { return at >= 0 && !fseek(f, at, SEEK_SET) && fread(p, 1, n, f) == n; }
// Copie la ressource VERSION dans out (si assez grand) et rend sa taille, 0 si absente ou fichier douteux.
static uint32_t version_blob(const wchar16 *file, uint8_t *out, uint32_t cap) {
	char path[4096];
	w2lin(file, path, sizeof path);
	FILE *f = fopen(path, "rbe");
	if (!f) return 0;
	uint8_t h[64], c[24], s[40], d[16], e[8];
	uint32_t pe, n = 0, result = 0;
	if (!get(f, 0, h, 64) || h[0] != 'M' || h[1] != 'Z') goto end;
	pe = r32(h + 60);
	if (pe > 1 << 28 || !get(f, pe, c, 24) || memcmp(c, "PE\0\0", 4)) goto end;
	uint32_t opt = r16(c + 20), magic;
	uint8_t m[2];
	if (!get(f, pe + 24, m, 2)) goto end;
	magic = r16(m);
	uint8_t dir[8]; // repertoire 2 : les ressources
	if (!get(f, pe + 24 + (magic == 0x20b ? 128 : 112), dir, 8)) goto end;
	uint32_t va = r32(dir), rva_ = 0, raw = 0, rawsize = 0;
	n = r16(c + 6);
	for (uint32_t i = 0; i < n && i < 96; i++) {
		if (!get(f, pe + 24 + opt + 40 * i, s, 40)) goto end;
		if (va >= r32(s + 12) && va < r32(s + 12) + r32(s + 16)) { rva_ = r32(s + 12); rawsize = r32(s + 16); raw = r32(s + 20); }
	}
	if (!raw || raw > 1u << 30 || rawsize > 1u << 30) goto end;
	uint32_t base = raw + (va - rva_), at = base;
	for (int level = 0; level < 3; level++) { // type 16, puis premier nom, puis premiere langue
		if (!get(f, at, d, 16)) goto end;
		uint32_t count = r16(d + 12) + r16(d + 14), next = 0;
		for (uint32_t i = 0; i < count && i < 4096 && !next; i++) {
			if (!get(f, at + 16 + 8 * i, e, 8)) goto end;
			if (level || r32(e) == 16) next = r32(e + 4);
		}
		if (!next || (level < 2) != (next >> 31)) goto end;
		at = base + (next & 0x7fffffff);
	}
	if (!get(f, at, e, 8)) goto end;
	uint32_t size = r32(e + 4), where = r32(e);
	if (!size || size > 1 << 20 || where < rva_ || where - rva_ > rawsize) goto end;
	if (out && cap >= size && !get(f, raw + (where - rva_), out, size)) goto end;
	result = size;
end:
	fclose(f);
	return result;
}
W(DWORD, GetFileVersionInfoSizeW, const wchar16 *file, DWORD *handle) {
	if (handle) *handle = 0;
	uint32_t n = version_blob(file, NULL, 0);
	if (!n) SETERR(1813);
	return n;
}
W(BOOL, GetFileVersionInfoW, const wchar16 *file, DWORD handle, DWORD len, void *data) {
	(void)handle;
	uint32_t n = version_blob(file, NULL, 0);
	if (!n) { SETERR(1813); return 0; }
	if (!data || len < n) { SETERR(122); return 0; }
	return version_blob(file, data, len) == n;
}
W(DWORD, GetFileVersionInfoSizeExW, DWORD flags, const wchar16 *file, DWORD *handle) { (void)flags; return w_GetFileVersionInfoSizeW(file, handle); }
W(BOOL, GetFileVersionInfoExW, DWORD flags, const wchar16 *file, DWORD handle, DWORD len, void *data) { (void)flags; return w_GetFileVersionInfoW(file, handle, len, data); }
// Bloc : longueur, longueur de la valeur, texte?, cle UTF-16, valeur puis sous-blocs, le tout aligne sur 4.
W(BOOL, VerQueryValueW, const uint8_t *data, const wchar16 *path, void **out, unsigned *len) {
	if (!data || !path) return 0;
	const uint8_t *b = data, *end = data + r16(data);
	while (*path == '\\') path++;
	for (;;) {
		if (end - b < 6) return 0;
		uint32_t blen = r16(b), vlen = r16(b + 2), text = r16(b + 4), k = 6;
		if (blen < 6 || blen > (uint32_t)(end - b)) return 0;
		while (k + 2 <= blen && r16(b + k)) k += 2;
		uint32_t value = (k + 2 + 3) & ~3u, bytes = text ? vlen * 2 : vlen;
		if (value > blen) value = blen;
		if (bytes > blen - value) bytes = blen - value;
		if (!*path) {
			if (out) *out = (void *)(b + value);
			if (len) *len = text ? bytes / 2 : bytes;
			return 1;
		}
		uint32_t seg = 0;
		while (path[seg] && path[seg] != '\\') seg++;
		const uint8_t *child = NULL;
		for (uint32_t at = (value + bytes + 3) & ~3u; at + 6 <= blen; ) {
			uint32_t l = r16(b + at), j = 0;
			if (l < 6 || l > blen - at) break;
			while (j < seg && 6 + 2 * j + 2 <= l) {
				uint16_t a = r16(b + at + 6 + 2 * j), c = path[j];
				if (a >= 'a' && a <= 'z') a -= 32;
				if (c >= 'a' && c <= 'z') c -= 32;
				if (a != c) break;
				j++;
			}
			if (j == seg && 6 + 2 * j + 2 <= l && !r16(b + at + 6 + 2 * j)) { child = b + at; break; }
			at += (l + 3) & ~3u;
		}
		if (!child) return 0;
		b = child;
		path += seg;
		while (*path == '\\') path++;
	}
}
// Les noms des ressources d'un type, un par un (la version A les rend en ANSI).
static int enum_names(void *inst, const void *type, void *proc, intptr_t param, bool wide) {
	const Module *m = inst ? module_at(inst) : exe_module;
	if (!m) return 0;
	uint32_t va = m->dir[2].va, len = m->dir[2].size;
	const uint8_t *base = va ? rva(m, va, len) : NULL;
	if (!base) return 0;
	wchar16 *wt = !wide && (uintptr_t)type >= 0x10000 ? u16dup(type) : NULL;
	uint32_t a = entry(base, len, 0, wt ? (const void *)wt : type, false), dir = a & 0x7fffffff;
	free(wt);
	if (!(a >> 31) || dir > len || len - dir < 16) return 0;
	uint32_t n = r16(base + dir + 12) + r16(base + dir + 14);
	if (n > 4096 || len - dir - 16 < n * 8) return 0;
	for (uint32_t i = 0; i < n; i++) {
		uint32_t id = r32(base + dir + 16 + 8 * i);
		const void *name = (void *)(uintptr_t)id;
		void *own = NULL;
		if (id >> 31) {
			uint32_t off = id & 0x7fffffff;
			if (off > len - 2 || len - off - 2 < 2u * r16(base + off)) continue;
			uint32_t l = r16(base + off);
			wchar16 *w = calloc(l + 1, 2);
			memcpy(w, base + off + 2, 2 * l);
			if (wide) name = own = w;
			else { char *s = calloc(1, 3 * l + 1); u16_to_u8(w, l, s, 3 * l); free(w); name = own = s; }
		}
		int go = ((int (WINAPI *)(void *, const void *, const void *, intptr_t))proc)(inst, type, name, param);
		free(own);
		if (!go) break;
	}
	return 1;
}
W(int, EnumResourceNamesW, void *inst, const wchar16 *type, void *proc, intptr_t param) { return enum_names(inst, type, proc, param, true); }
W(int, EnumResourceNamesA, void *inst, const char *type, void *proc, intptr_t param) { return enum_names(inst, type, proc, param, false); }
