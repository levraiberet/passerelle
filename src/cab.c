// cabinet.dll : lecture des cabinets (sans compression, MSZIP, LZX ; Quantum est refuse), interface FDI,
// SetupIterateCabinet et « expand ». Chaque taille et decalage du fichier est controle.
#include "cab.h"
#include <ctype.h>
#include <zlib.h>

static uint16_t r16(const uint8_t *p) { return p[0] | p[1] << 8; }
static uint32_t r32(const uint8_t *p) { return r16(p) | (uint32_t)r16(p + 2) << 16; }

// --- en-tete et liste des fichiers ------------------------------------------------------------------------------------
typedef struct { uint32_t data; uint16_t nblocks, type; } Folder;
typedef struct Cab {
	CabIn in;
	CabInfo info;
	Folder *fo;
	uint32_t files_at;
	uint8_t data_res;
} Cab;

static bool get(const CabIn *in, uint64_t off, void *b, uint32_t n) { return in->read(in->h, off, b, n) == (int64_t)n; }
static bool get_str(const CabIn *in, uint32_t *at, char *out) { // chaine terminee, 255 octets au plus
	for (int i = 0; i < 256; i++) {
		if (!get(in, (*at)++, out + i, 1)) return false;
		if (!out[i]) return true;
	}
	return false;
}
static int header(Cab *c) {
	uint8_t h[36], x[4];
	if (!get(&c->in, 0, h, 36) || memcmp(h, "MSCF", 4)) return CABE_NOTCAB;
	if (h[25] != 1) return CABE_VERSION;
	CabInfo *i = &c->info;
	*i = (CabInfo){.size = r32(h + 8), .folders = r16(h + 26), .files = r16(h + 28), .flags = r16(h + 30), .set = r16(h + 32), .index = r16(h + 34)};
	c->files_at = r32(h + 16);
	uint32_t at = 36, folder_res = 0;
	c->data_res = 0;
	if (i->flags & 4) {
		if (!get(&c->in, at, x, 4)) return CABE_CORRUPT;
		uint32_t n = r16(x);
		folder_res = x[2]; c->data_res = x[3];
		if (n > 60000) return CABE_CORRUPT;
		at += 4 + n;
	}
	if (i->flags & 1 && (!get_str(&c->in, &at, i->prev) || !get_str(&c->in, &at, i->prevdisk))) return CABE_CORRUPT;
	if (i->flags & 2 && (!get_str(&c->in, &at, i->next) || !get_str(&c->in, &at, i->nextdisk))) return CABE_CORRUPT;
	free(c->fo);
	c->fo = calloc(i->folders + 1, sizeof *c->fo);
	for (int k = 0; k < i->folders; k++, at += 8 + folder_res) {
		uint8_t f[8];
		if (!get(&c->in, at, f, 8)) return CABE_CORRUPT;
		c->fo[k] = (Folder){r32(f), r16(f + 4), r16(f + 6)};
	}
	return CABE_OK;
}
static void cab_close(Cab *c) {
	if (c->in.close) c->in.close(c->in.h);
	free(c->fo);
	memset(c, 0, sizeof *c);
}
bool cab_probe(const CabIn *in, CabInfo *i) {
	Cab c = {.in = *in};
	int r = header(&c);
	if (!r) *i = c.info;
	free(c.fo);
	return !r;
}
static int64_t file_read(void *h, uint64_t off, void *b, uint32_t n) { return pread((int)(intptr_t)h, b, n, off); }
static void file_close(void *h) { close((int)(intptr_t)h); }
bool cab_open_file(const char *lin, CabIn *in) {
	int fd = open(lin, O_RDONLY | O_CLOEXEC | O_NONBLOCK);
	struct stat st;
	if (fd >= 0 && (fstat(fd, &st) || !S_ISREG(st.st_mode))) { close(fd); fd = -1; }
	if (fd < 0) return false;
	*in = (CabIn){(void *)(intptr_t)fd, file_read, file_close};
	return true;
}

// --- LZX ----------------------------------------------------------------------------------------------------------------
// D'apres la description publique du format. Une « trame » de 32 Ko decompresses = un bloc CFDATA.
enum { LZX_MAIN = 256 + 50 * 8, LZX_LEN = 249 };
typedef struct { uint16_t *tab; int bits; uint8_t *len; } Huff;
typedef struct {
	uint8_t *win;
	uint32_t wsize, wpos, r[3], left, e8size, frame, slots;
	int type, block_len;
	bool started, pad;
	uint8_t mlen[LZX_MAIN], llen[LZX_LEN], alen[8], plen[20];
	uint16_t mtab[1 << 16], ltab[1 << 16], atab[1 << 7], ptab[1 << 15];
	const uint8_t *in, *end;
	uint32_t bits;
	int nbits, starved;
} Lzx;

static void ensure(Lzx *z, int n) { // au moins n <= 17 bits disponibles, poids forts d'abord ; des zeros apres la fin
	while (z->nbits < n) {
		uint32_t w = 0;
		if (z->end - z->in >= 2) { w = r16(z->in); z->in += 2; }
		else { if (z->end > z->in) w = *z->in++; z->starved++; }
		z->bits |= w << (16 - z->nbits);
		z->nbits += 16;
	}
}
static uint32_t take(Lzx *z, int n) {
	if (!n) return 0;
	if (n > 16) { uint32_t hi = take(z, n - 16); return hi << 16 | take(z, 16); }
	ensure(z, n);
	uint32_t v = z->bits >> (32 - n);
	z->bits <<= n; z->nbits -= n;
	return v;
}
// Table complete indexee par les « bits » prochains bits ; entree 0 : code absent.
static bool build(Huff h, int n) {
	uint32_t at = 0, size = 1u << h.bits;
	memset(h.tab, 0, size * sizeof *h.tab);
	for (int l = 1; l <= h.bits; l++)
		for (int s = 0; s < n; s++) {
			if (h.len[s] != l) continue;
			uint32_t span = size >> l;
			if (at + span > size) return false; // code sur-rempli
			for (uint32_t k = 0; k < span; k++) h.tab[at++] = s + 1;
		}
	for (int s = 0; s < n; s++) if (h.len[s] > h.bits) return false;
	return true;
}
static int decode(Lzx *z, Huff h) {
	ensure(z, h.bits);
	int s = h.tab[z->bits >> (32 - h.bits)] - 1;
	if (s < 0) return -1;
	int l = h.len[s];
	z->bits <<= l; z->nbits -= l;
	return s;
}
static bool lengths(Lzx *z, uint8_t *len, int from, int to) { // longueurs codees par un « pre-arbre »
	Huff p = {z->ptab, 15, z->plen};
	for (int i = 0; i < 20; i++) z->plen[i] = take(z, 4);
	if (!build(p, 20)) return false;
	for (int i = from; i < to;) {
		int s = decode(z, p), run = 1, v = 0;
		if (s < 0 || z->starved > 4) return false;
		if (s == 17) run = 4 + take(z, 4);
		else if (s == 18) run = 20 + take(z, 5);
		else if (s == 19) {
			run = 4 + take(z, 1);
			s = decode(z, p);
			if (s < 0 || s > 16) return false;
			v = (len[i] - s + 17) % 17;
		} else v = (len[i] - s + 17) % 17;
		while (run-- && i < to) len[i++] = v;
	}
	return true;
}
static bool block_header(Lzx *z) {
	z->type = take(z, 3);
	uint32_t hi = take(z, 16);
	z->left = z->block_len = hi << 8 | take(z, 8);
	if (!z->left || z->starved > 4) return false;
	if (z->type == 3) { // non compresse : 1 a 16 bits de remplissage, puis R0, R1, R2
		ensure(z, 16);
		if (z->nbits > 16) z->in -= 2;
		z->bits = 0; z->nbits = 0;
		if (z->end - z->in < 12) return false;
		for (int i = 0; i < 3; i++, z->in += 4) z->r[i] = r32(z->in);
		return true;
	}
	if (z->type != 1 && z->type != 2) return false;
	if (z->type == 2) {
		for (int i = 0; i < 8; i++) z->alen[i] = take(z, 3);
		if (!build((Huff){z->atab, 7, z->alen}, 8)) return false;
	}
	return lengths(z, z->mlen, 0, 256) && lengths(z, z->mlen, 256, 256 + z->slots * 8) && build((Huff){z->mtab, 16, z->mlen}, 256 + z->slots * 8)
		&& lengths(z, z->llen, 0, LZX_LEN) && build((Huff){z->ltab, 16, z->llen}, LZX_LEN);
}
static bool lzx_frame(Lzx *z, const uint8_t *in, uint32_t n, uint8_t *out, uint32_t want) {
	z->in = in; z->end = in + n; z->bits = 0; z->nbits = 0; z->starved = 0;
	if (z->pad && n) { z->in++; z->pad = false; }
	if (!z->started) {
		z->started = true;
		if (take(z, 1)) { uint32_t hi = take(z, 16); z->e8size = hi << 16 | take(z, 16); }
	}
	uint32_t mask = z->wsize - 1, start = z->wpos, done = 0;
	while (done < want) {
		if (!z->left && !block_header(z)) return false;
		uint32_t run = want - done < z->left ? want - done : z->left;
		if (z->type == 3) {
			if ((uint32_t)(z->end - z->in) < run) return false;
			for (uint32_t i = 0; i < run; i++) z->win[(z->wpos + i) & mask] = z->in[i];
			z->in += run; z->wpos += run; done += run; z->left -= run;
			if (!z->left && z->block_len & 1) { if (z->in < z->end) z->in++; else z->pad = true; }
			continue;
		}
		uint32_t goal = done + run;
		while (done < goal) {
			int s = decode(z, (Huff){z->mtab, 16, z->mlen});
			if (s < 0 || z->starved > 4) return false;
			if (s < 256) { z->win[z->wpos++ & mask] = s; done++; z->left--; continue; }
			s -= 256;
			uint32_t len = s & 7, slot = s >> 3, off;
			if (len == 7) {
				int x = decode(z, (Huff){z->ltab, 16, z->llen});
				if (x < 0) return false;
				len += x;
			}
			len += 2;
			if (slot == 0) off = z->r[0];
			else if (slot == 1) { off = z->r[1]; z->r[1] = z->r[0]; z->r[0] = off; }
			else if (slot == 2) { off = z->r[2]; z->r[2] = z->r[0]; z->r[0] = off; }
			else {
				uint32_t extra = slot < 4 ? 0 : slot < 36 ? slot / 2 - 1 : 17;
				uint32_t base = slot < 4 ? slot : slot < 36 ? (2u + (slot & 1)) << (slot / 2 - 1) : (slot - 34) << 17;
				if (z->type == 2 && extra >= 3) {
					off = base + (take(z, extra - 3) << 3) - 2;
					int a = decode(z, (Huff){z->atab, 7, z->alen});
					if (a < 0) return false;
					off += a;
				} else off = base + take(z, extra) - 2;
				z->r[2] = z->r[1]; z->r[1] = z->r[0]; z->r[0] = off;
			}
			if (len > goal - done || !off || off > z->wsize) return false; // une reference ne depasse ni le bloc ni la trame
			for (uint32_t i = 0; i < len; i++, z->wpos++) z->win[z->wpos & mask] = z->win[(z->wpos - off) & mask];
			done += len; z->left -= len;
		}
	}
	for (uint32_t i = 0; i < want; i++) out[i] = z->win[(start + i) & mask];
	// Les appels x86 (E8) ont ete rendus absolus par le compresseur : on les remet relatifs.
	if (z->e8size && z->frame < 32768 && want > 10) {
		int32_t at = z->frame * 32768, size = z->e8size;
		for (uint32_t i = 0; i < want - 10;) {
			if (out[i] != 0xe8) { i++; continue; }
			int32_t cur = at + i, v = r32(out + i + 1);
			if (v >= -cur && v < size) { uint32_t rel = v >= 0 ? (uint32_t)v - cur : (uint32_t)v + size; memcpy(out + i + 1, &rel, 4); }
			i += 5;
		}
	}
	z->frame++;
	return true;
}

// --- blocs d'un dossier, d'un cabinet au suivant ----------------------------------------------------------------------
typedef struct {
	CabJob *job;
	Cab *cab;          // cabinet courant du dossier (le premier n'est pas a nous)
	Cab other;         // un suivant, ouvert pour ce dossier
	uint32_t at, block, nblocks;
	uint16_t type;
	uint32_t pos;      // octets decompresses avant le bloc en cours
	uint32_t n;        // octets du bloc en cours
	uint8_t in[2 * 39000], out[32768], dict[32768];
	uint32_t ndict;
	z_stream zs;
	bool zinit;
	Lzx *lzx;
} Dec;

static int checksum_ok(const uint8_t *h, const uint8_t *res, uint32_t nres, const uint8_t *d, uint32_t n) {
	uint32_t want = r32(h), s = 0;
	if (!want) return 1;
	const uint8_t *p = d;
	for (uint32_t k = n / 4; k; k--, p += 4) s ^= r32(p);
	uint32_t t = 0;
	switch (n & 3) {
	case 3: t |= (uint32_t)*p++ << 16; // fall through
	case 2: t |= (uint32_t)*p++ << 8;  // fall through
	case 1: t |= *p;
	}
	s ^= t;
	s ^= r32(h + 4);
	for (uint32_t k = 0; k + 4 <= nres; k += 4) s ^= r32(res + k);
	return s == want;
}
static int next_cabinet(Dec *d) {
	CabInfo from = d->cab->info;
	if (!(from.flags & 2)) return CABE_CORRUPT;
	CabIn in;
	if (!d->job->open || !d->job->open(d->job, from.next, from.nextdisk, &from, &in)) return CABE_NOTFOUND;
	Cab c = {.in = in};
	int r = header(&c);
	if (!r && (c.info.set != from.set || c.info.index != (uint16_t)(from.index + 1) || !c.info.folders)) r = CABE_WRONG;
	if (r) { cab_close(&c); return r; }
	cab_close(&d->other);
	d->other = c;
	d->cab = &d->other;
	d->at = c.fo[0].data; d->block = 0; d->nblocks = c.fo[0].nblocks;
	return c.fo[0].type == d->type ? CABE_OK : CABE_CORRUPT;
}
static int next_block(Dec *d, bool continued) {
	uint32_t got = 0, un = 0;
	d->pos += d->n; d->n = 0;
	for (int parts = 0; !un; parts++) {
		if (parts > 64) return CABE_CORRUPT;
		while (d->block >= d->nblocks) {
			if (!continued) return CABE_CORRUPT;
			int r = next_cabinet(d);
			if (r) return r;
		}
		uint8_t h[8], res[256];
		if (!get(&d->cab->in, d->at, h, 8) || !get(&d->cab->in, d->at + 8, res, d->cab->data_res)) return CABE_CORRUPT;
		uint32_t cb = r16(h + 4);
		un = r16(h + 6);
		if (cb > 38912 || un > 32768 || got + cb > sizeof d->in) return CABE_CORRUPT;
		if (!get(&d->cab->in, d->at + 8 + d->cab->data_res, d->in + got, cb)) return CABE_CORRUPT;
		if (!checksum_ok(h, res, d->cab->data_res, d->in + got, cb)) return CABE_CORRUPT;
		got += cb;
		d->at += 8 + d->cab->data_res + cb;
		d->block++;
	}
	switch (d->type & 15) {
	case 0:
		if (got != un) return CABE_CORRUPT;
		memcpy(d->out, d->in, un);
		break;
	case 1: // MSZIP : « CK » puis deflate brut, le bloc precedent servant de dictionnaire
		if (got < 2 || d->in[0] != 'C' || d->in[1] != 'K') return CABE_MDI;
		if (!d->zinit) { if (inflateInit2(&d->zs, -15) != Z_OK) return CABE_ALLOC; d->zinit = true; }
		if (inflateReset(&d->zs) != Z_OK || (d->ndict && inflateSetDictionary(&d->zs, d->dict, d->ndict) != Z_OK)) return CABE_MDI;
		d->zs.next_in = d->in + 2; d->zs.avail_in = got - 2;
		d->zs.next_out = d->out; d->zs.avail_out = un;
		int r = inflate(&d->zs, Z_FINISH);
		if ((r != Z_STREAM_END && r != Z_OK && r != Z_BUF_ERROR) || d->zs.avail_out) return CABE_MDI;
		memcpy(d->dict, d->out, un); d->ndict = un;
		break;
	case 3:
		if (!lzx_frame(d->lzx, d->in, got, d->out, un)) return CABE_MDI;
		break;
	}
	d->n = un;
	return CABE_OK;
}
static void dec_end(Dec *d) {
	if (!d) return;
	if (d->zinit) inflateEnd(&d->zs);
	if (d->lzx) { free(d->lzx->win); free(d->lzx); }
	cab_close(&d->other);
	free(d);
}
static int dec_start(Dec **out, CabJob *job, Cab *cab, int folder) {
	dec_end(*out);
	*out = NULL;
	Folder f = cab->fo[folder];
	int type = f.type & 15, wbits = f.type >> 8 & 31;
	if (type != 0 && type != 1 && type != 3) return CABE_COMPR; // Quantum compris
	Dec *d = calloc(1, sizeof *d);
	if (!d) return CABE_ALLOC;
	*out = d;
	d->job = job; d->cab = cab; d->at = f.data; d->nblocks = f.nblocks; d->type = f.type;
	if (type == 3) {
		if (wbits < 15 || wbits > 21) return CABE_COMPR;
		static const uint8_t slots[] = {30, 32, 34, 36, 38, 42, 50};
		Lzx *z = d->lzx = calloc(1, sizeof *z);
		if (!z || !(z->win = calloc(1, 1u << wbits))) return CABE_ALLOC;
		z->wsize = 1u << wbits; z->slots = slots[wbits - 15];
		z->r[0] = z->r[1] = z->r[2] = 1;
	}
	return CABE_OK;
}

// --- parcours ------------------------------------------------------------------------------------------------------------
static void utf8_name(const uint8_t *in, bool utf, char *out, size_t n) { // sans le drapeau : page 1252
	static const uint16_t hi[32] = {0x20ac, 0x81, 0x201a, 0x192, 0x201e, 0x2026, 0x2020, 0x2021, 0x2c6, 0x2030, 0x160, 0x2039, 0x152, 0x8d, 0x17d, 0x8f, 0x90, 0x2018, 0x2019, 0x201c, 0x201d, 0x2022, 0x2013, 0x2014, 0x2dc, 0x2122, 0x161, 0x203a, 0x153, 0x9d, 0x17e, 0x178};
	size_t o = 0;
	for (; *in && o + 4 < n; in++) {
		unsigned c = *in;
		if (utf || c < 128) { out[o++] = c; continue; }
		if (c < 160) c = hi[c - 128];
		if (c < 0x800) out[o++] = 0xc0 | c >> 6;
		else { out[o++] = 0xe0 | c >> 12; out[o++] = 0x80 | (c >> 6 & 63); }
		out[o++] = 0x80 | (c & 63);
	}
	out[o] = 0;
}
static int one_cabinet(CabJob *j, Cab *c) {
	uint32_t at = c->files_at;
	Dec *d = NULL;
	int cur = -1, err = CABE_OK;
	char raw[256], name[768];
	if (j->info) j->info(j, &c->info);
	for (int k = 0; k < c->info.files && !err; k++) {
		uint8_t h[16];
		if (!get(&c->in, at, h, 16)) { err = CABE_CORRUPT; break; }
		at += 16;
		if (!get_str(&c->in, &at, raw)) { err = CABE_CORRUPT; break; }
		CabFile f = {name, r32(h), r16(h + 10), r16(h + 12), r16(h + 14), r16(h + 8)};
		utf8_name((uint8_t *)raw, f.attribs & 0x80, name, sizeof name);
		uint32_t start = r32(h + 4);
		if (f.folder == 0xfffd || f.folder == 0xffff) { // commence dans le cabinet precedent
			if (j->partial && !j->partial(j, &f)) err = CABE_ABORT;
			continue;
		}
		bool cont = f.folder == 0xfffe;
		int folder = cont ? c->info.folders - 1 : f.folder;
		if (folder < 0 || folder >= c->info.folders || f.size > 0x7fff8000u || start > 0x7fff8000u - f.size) { err = CABE_CORRUPT; break; }
		// un dossier est continue si un de ses fichiers le dit ; le dernier d'un cabinet chaine l'est peut-etre
		bool spans = c->info.flags & 2 && folder == c->info.folders - 1;
		int want = j->file(j, &f);
		if (want < 0) { err = CABE_ABORT; break; }
		if (!want) continue;
		if (folder != cur || !d || start < d->pos) { cur = folder; err = dec_start(&d, j, c, folder); }
		uint32_t done = 0;
		while (!err && done < f.size) {
			uint32_t p = start + done;
			if (p < d->pos + d->n) {
				uint32_t o = p - d->pos, n = d->n - o;
				if (n > f.size - done) n = f.size - done;
				if (!j->write(j, d->out + o, n)) err = CABE_TARGET;
				done += n;
			} else err = next_block(d, spans);
		}
		if (!j->done(j, &f, !err) && !err) err = CABE_ABORT;
	}
	dec_end(d);
	return err;
}
int cab_run(CabJob *j, const char *first) {
	CabInfo from = {0};
	char name[256], disk[256] = "";
	snprintf(name, sizeof name, "%s", first);
	for (int n = 0; n < 1000; n++) {
		Cab c = {0};
		if (!j->open(j, name, disk, n ? &from : NULL, &c.in)) return CABE_NOTFOUND;
		int r = header(&c);
		if (!r && n && (c.info.set != from.set || c.info.index != (uint16_t)(from.index + 1))) r = CABE_WRONG;
		if (!r) r = one_cabinet(j, &c);
		from = c.info;
		cab_close(&c);
		if (r || !j->all || !(from.flags & 2)) return r;
		snprintf(name, sizeof name, "%s", from.next);
		snprintf(disk, sizeof disk, "%s", from.nextdisk);
	}
	return CABE_CORRUPT;
}

// --- chemins -------------------------------------------------------------------------------------------------------------
bool chemin_sur(const char *name, char *out, size_t n) {
	size_t o = 0;
	while (*name) {
		size_t l = strcspn(name, "\\/");
		if (l == 2 && name[0] == '.' && name[1] == '.') return false;
		if (l && !(l == 1 && name[0] == '.')) {
			for (size_t i = 0; i < l; i++) if ((unsigned char)name[i] < 32 || strchr(":*?\"<>|", name[i])) return false;
			size_t t = l; // Windows ignore points et espaces de fin : « .. » suivi d'espaces resterait « .. »
			while (t && (name[t - 1] == '.' || name[t - 1] == ' ')) t--;
			if (!t || o + l + 2 > n) return false;
			if (o) out[o++] = '\\';
			memcpy(out + o, name, l);
			o += l;
		}
		name += l + (name[l] != 0);
	}
	if (n) out[o] = 0;
	return o != 0;
}
void cab_mkparents(char *lin) {
	for (char *s = strchr(lin + 1, '/'); s; s = strchr(s + 1, '/')) { *s = 0; mkdir(lin, 0755); *s = '/'; }
}

#ifndef CAB_SEUL // le harnais des fichiers abimes (essais/abime.c) ne prend que la lecture
// --- cabinet.dll : FDI -----------------------------------------------------------------------------------------------------
typedef struct { int oper, type; BOOL error; } Erf;
typedef struct {
	CRTAPI void *(*alloc)(uint32_t);
	CRTAPI void (*free_)(void *);
	CRTAPI intptr_t (*open_)(const char *, int, int);
	CRTAPI unsigned (*read_)(intptr_t, void *, unsigned);
	CRTAPI unsigned (*write_)(intptr_t, void *, unsigned);
	CRTAPI int (*close_)(intptr_t);
	CRTAPI int (*seek_)(intptr_t, int32_t, int);
	Erf *erf;
	uint32_t magic;
} Fdi;
#define FDI_MAGIC 0x69644621u
#ifdef __i386__
#pragma pack(push, 4)
#endif
typedef struct { int32_t cb; char *psz1, *psz2, *psz3; void *pv; intptr_t hf; uint16_t date, time, attribs, set, cabinet, folder; int fdie; } Notify;
#ifdef __i386__
#pragma pack(pop)
#endif
typedef CRTAPI intptr_t (*NotifyFn)(int, Notify *);
typedef struct { CabJob job; Fdi *f; NotifyFn fn; void *user; const char *path; intptr_t hf; char name[800], path2[256], disk[256]; int err; } FdiRun;

typedef struct { Fdi *f; intptr_t hf; } FdiFile;
static int64_t fdi_read(void *h, uint64_t off, void *b, uint32_t n) {
	FdiFile *x = h;
	if (off > 0x7fffffff || x->f->seek_(x->hf, (int32_t)off, 0) != (int)off) return -1;
	uint32_t got = 0;
	while (got < n) {
		unsigned r = x->f->read_(x->hf, (char *)b + got, n - got);
		if (!r || r == (unsigned)-1 || r > n - got) break;
		got += r;
	}
	return got;
}
static void fdi_close(void *h) { FdiFile *x = h; x->f->close_(x->hf); free(x); }
static bool fdi_input(Fdi *f, const char *path, CabIn *in) {
	intptr_t hf = f->open_(path, 0x8000, 0x80); // _O_BINARY | _O_RDONLY, _S_IREAD
	if (hf == -1) return false;
	FdiFile *x = malloc(sizeof *x);
	*x = (FdiFile){f, hf};
	*in = (CabIn){x, fdi_read, fdi_close};
	return true;
}
static bool fdi_open(CabJob *j, const char *name, const char *disk, const CabInfo *from, CabIn *in) {
	FdiRun *r = (FdiRun *)j;
	char full[600];
	if (from) { // l'application est prevenue : elle peut changer le dossier
		snprintf(r->name, sizeof r->name, "%s", name);
		snprintf(r->disk, sizeof r->disk, "%s", disk);
		snprintf(r->path2, sizeof r->path2, "%s", r->path);
		Notify n = {.psz1 = r->name, .psz2 = r->disk, .psz3 = r->path2, .pv = r->user, .set = from->set, .cabinet = from->index + 1};
		if (r->fn(4, &n) == -1) { r->err = CABE_ABORT; return false; }
		r->path2[sizeof r->path2 - 1] = 0;
		snprintf(full, sizeof full, "%s%s", r->path2, name);
	} else snprintf(full, sizeof full, "%s%s", r->path, name);
	return fdi_input(r->f, full, in);
}
static void fdi_info(CabJob *j, const CabInfo *i) {
	FdiRun *r = (FdiRun *)j;
	CabInfo x = *i;
	snprintf(r->path2, sizeof r->path2, "%s", r->path);
	Notify n = {.psz1 = x.next, .psz2 = x.nextdisk, .psz3 = r->path2, .pv = r->user, .set = i->set, .cabinet = i->index};
	if (r->fn(0, &n) == -1) r->err = CABE_ABORT;
}
static Notify fdi_note(FdiRun *r, const CabFile *f) {
	snprintf(r->name, sizeof r->name, "%s", f->name);
	return (Notify){.cb = f->size, .psz1 = r->name, .pv = r->user, .date = f->date, .time = f->time, .attribs = f->attribs, .folder = f->folder};
}
static int fdi_file(CabJob *j, const CabFile *f) {
	FdiRun *r = (FdiRun *)j;
	if (r->err) return -1;
	Notify n = fdi_note(r, f);
	intptr_t h = r->fn(2, &n);
	if (h == -1) return -1;
	r->hf = h;
	return h != 0;
}
static bool fdi_partial(CabJob *j, const CabFile *f) {
	FdiRun *r = (FdiRun *)j;
	Notify n = fdi_note(r, f);
	n.psz2 = n.psz3 = r->disk;
	return r->fn(1, &n) != -1;
}
static bool fdi_write(CabJob *j, const void *d, uint32_t n) {
	FdiRun *r = (FdiRun *)j;
	return r->f->write_(r->hf, (void *)d, n) == n;
}
static bool fdi_done(CabJob *j, const CabFile *f, bool ok) {
	FdiRun *r = (FdiRun *)j;
	if (!ok) { r->f->close_(r->hf); return true; }
	Notify n = fdi_note(r, f);
	n.cb = !!(f->attribs & 0x40);
	n.hf = r->hf;
	return r->fn(3, &n) > 0;
}
static bool fdi_check(Fdi *f) { return f && f->magic == FDI_MAGIC; }
static BOOL fdi_fail(Fdi *f, int err) {
	if (f->erf) { f->erf->oper = err; f->erf->type = 0; f->erf->error = 1; }
	return 0;
}
CDECL_W(void *, FDICreate, void *alloc, void *free_, void *open_, void *read_, void *write_, void *close_, void *seek_, int cpu, Erf *erf) {
	if (!alloc || !free_ || !open_ || !read_ || !write_ || !close_ || !seek_) return NULL;
	Fdi *f = calloc(1, sizeof *f);
	*f = (Fdi){alloc, free_, open_, read_, write_, close_, seek_, erf, FDI_MAGIC};
	if (erf) *erf = (Erf){0};
	return f;
}
CDECL_W(BOOL, FDIDestroy, Fdi *f) {
	if (!fdi_check(f)) return 0;
	f->magic = 0;
	free(f);
	return 1;
}
CDECL_W(BOOL, FDIIsCabinet, Fdi *f, intptr_t hf, void *info) {
	if (!fdi_check(f)) return 0;
	FdiFile x = {f, hf};
	CabIn in = {&x, fdi_read, NULL};
	CabInfo i;
	if (!cab_probe(&in, &i)) return 0;
	if (info) {
		struct { int32_t cb; uint16_t folders, files, set, index; BOOL reserve, prev, next; } o = {i.size, i.folders, i.files, i.set, i.index, !!(i.flags & 4), !!(i.flags & 1), !!(i.flags & 2)};
		memcpy(info, &o, sizeof o);
	}
	return 1;
}
CDECL_W(BOOL, FDICopy, Fdi *f, const char *cabinet, const char *path, int flags, NotifyFn fn, void *decrypt, void *user) {
	if (!fdi_check(f) || !cabinet || !fn) return 0;
	FdiRun *r = calloc(1, sizeof *r);
	r->job = (CabJob){.open = fdi_open, .info = fdi_info, .file = fdi_file, .partial = fdi_partial, .write = fdi_write, .done = fdi_done};
	r->f = f; r->fn = fn; r->user = user; r->path = path ? path : "";
	int err = cab_run(&r->job, cabinet);
	if (r->err) err = r->err;
	free(r);
	if (f->erf) *f->erf = (Erf){0};
	return err ? fdi_fail(f, err) : 1;
}
CDECL_W(BOOL, FDITruncateCabinet, Fdi *f, char *name, uint16_t folder) { return fdi_check(f) ? fdi_fail(f, CABE_ABORT) : 0; }

// --- extraction dans un dossier ------------------------------------------------------------------------------------------
typedef struct {
	CabJob job;
	char dir[4096];   // dossier Linux des cabinets, avec « / »
	const char *first; // chemin du premier
	int fd;
	char path[4096];  // fichier en cours
} Disk;
static bool disk_open(CabJob *j, const char *name, const char *disk, const CabInfo *from, CabIn *in) {
	Disk *d = (Disk *)j;
	if (!from) return cab_open_file(d->first, in);
	if (strpbrk(name, "/\\") || !strcmp(name, "..")) return false;
	char p[4400];
	snprintf(p, sizeof p, "%s%s", d->dir, name);
	if (cab_open_file(p, in)) return true;
	char w[4400], l[4400]; // sans tenir compte de la casse
	lin2win(p, w, sizeof w);
	win2lin(w, l, sizeof l);
	return cab_open_file(l, in);
}
static void disk_init(Disk *d, const char *lin) {
	d->first = lin; d->fd = -1;
	snprintf(d->dir, sizeof d->dir, "%s", lin);
	char *s = strrchr(d->dir, '/');
	if (s) s[1] = 0; else strcpy(d->dir, "./");
	d->job.open = disk_open;
	d->job.all = true;
}
static bool disk_write(CabJob *j, const void *p, uint32_t n) { return write(((Disk *)j)->fd, p, n) == (ssize_t)n; }
static void dos_time(int fd, uint16_t date, uint16_t time) {
	int y = 1980 + (date >> 9), m = date >> 5 & 15, day = date & 31;
	if (!m || m > 12 || !day) return;
	y -= m <= 2;
	int64_t era = y / 400, yoe = y - era * 400, doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + day - 1;
	int64_t secs = (era * 146097 + yoe * 365 + yoe / 4 - yoe / 100 + doy - 719468) * 86400 + (time >> 11) * 3600 + (time >> 5 & 63) * 60 + (time & 31) * 2;
	struct timespec t[2] = {{secs, 0}, {secs, 0}};
	futimens(fd, t);
}
static bool disk_done(CabJob *j, const CabFile *f, bool ok) {
	Disk *d = (Disk *)j;
	if (d->fd < 0) return ok;
	if (ok) dos_time(d->fd, f->date, f->time);
	close(d->fd);
	d->fd = -1;
	if (!ok) unlink(d->path);
	return true;
}
static bool disk_create(Disk *d, const char *win) {
	win2lin(win, d->path, sizeof d->path);
	cab_mkparents(d->path);
	d->fd = open(d->path, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC | O_NOFOLLOW, 0644);
	return d->fd >= 0;
}

// setupapi : SetupIterateCabinet
typedef struct { const void *name; DWORD size, error; uint16_t date, time, attribs; uint8_t target[260 * 2]; } InCabinet;
typedef struct { const void *target, *source; unsigned error; DWORD flags; } FilePaths;
typedef unsigned (WINAPI *IterFn)(void *, unsigned, uintptr_t, uintptr_t);
typedef struct { Disk d; IterFn fn; void *ctx; bool wide; const void *cab; char target[1200]; bool stop; } Iter;
static int iter_file(CabJob *j, const CabFile *f) {
	Iter *it = (Iter *)j;
	InCabinet info = {.size = f->size, .date = f->date, .time = f->time, .attribs = f->attribs};
	wchar16 *wname = it->wide ? u16dup(f->name) : NULL;
	info.name = it->wide ? (const void *)wname : f->name;
	unsigned op = it->fn(it->ctx, 0x11, (uintptr_t)&info, (uintptr_t)it->cab);
	free(wname);
	if (op == 2) return 0;
	if (op != 1) { it->stop = true; return -1; }
	if (it->wide) { info.target[518] = info.target[519] = 0; u16_to_u8((wchar16 *)info.target, -1, it->target, sizeof it->target); }
	else snprintf(it->target, sizeof it->target, "%.259s", (char *)info.target);
	if (!disk_create(&it->d, it->target)) { it->stop = true; return -1; }
	return 1;
}
static bool iter_done(CabJob *j, const CabFile *f, bool ok) {
	Iter *it = (Iter *)j;
	disk_done(j, f, ok);
	FilePaths p = {0};
	wchar16 *a = NULL;
	if (it->wide) { a = u16dup(it->target); p.target = a; p.source = it->cab; }
	else { p.target = it->target; p.source = it->cab; }
	p.error = ok ? 0 : 13;
	unsigned r = it->fn(it->ctx, 0x13, (uintptr_t)&p, 0);
	free(a);
	return r == 0;
}
static BOOL iterate(const char *cab, const void *orig, void *fn, void *ctx, bool wide) {
	char lin[4096];
	win2lin(cab, lin, sizeof lin);
	Iter *it = calloc(1, sizeof *it);
	disk_init(&it->d, lin);
	it->d.job.file = iter_file; it->d.job.write = disk_write; it->d.job.done = iter_done;
	it->fn = fn; it->ctx = ctx; it->wide = wide; it->cab = orig;
	int r = cab_run(&it->d.job, cab);
	bool stop = it->stop;
	free(it);
	if (r) { SETERR(stop ? 1223 : r == CABE_NOTFOUND ? 2 : 13); return 0; }
	return 1;
}
W(BOOL, SetupIterateCabinetA, const char *cab, DWORD reserved, void *fn, void *ctx) { return cab && fn ? iterate(cab, cab, fn, ctx, false) : (SETERR(87), 0); }
W(BOOL, SetupIterateCabinetW, const wchar16 *cab, DWORD reserved, void *fn, void *ctx) {
	if (!cab || !fn) { SETERR(87); return 0; }
	char *u = u8dup(cab);
	BOOL r = iterate(u, cab, fn, ctx, true);
	free(u);
	return r;
}

// --- expand.exe ---------------------------------------------------------------------------------------------------------------
static bool match(const char *pat, const char *s) {
	if (*pat == '*') return match(pat + 1, s) || (*s && match(pat, s + 1));
	if (!*s) return !*pat;
	return (*pat == '?' || tolower((unsigned char)*pat) == tolower((unsigned char)*s)) && match(pat + 1, s + 1);
}
typedef struct { Disk d; const char *pattern, *dest; bool list, one; int count; } Expand;
static int expand_file(CabJob *j, const CabFile *f) {
	Expand *x = (Expand *)j;
	const char *base = strrchr(f->name, '\\');
	if (!match(x->pattern, x->list ? f->name : base ? base + 1 : f->name) && !match(x->pattern, f->name)) return 0;
	if (x->list) { printf("%s\n", f->name); x->count++; return 0; }
	char rel[1024], full[2400];
	if (!chemin_sur(f->name, rel, sizeof rel)) { printf("Nom refusé : %s\n", f->name); return 0; }
	if (x->one) snprintf(full, sizeof full, "%s", x->dest);
	else snprintf(full, sizeof full, "%s\\%s", x->dest, rel);
	if (!disk_create(&x->d, full)) { printf("Écriture impossible : %s\n", full); return -1; }
	x->count++;
	return 1;
}
ALIAS_AS("cabinet#20", w_FDICreate)
ALIAS_AS("cabinet#21", w_FDIIsCabinet)
ALIAS_AS("cabinet#22", w_FDICopy)
ALIAS_AS("cabinet#23", w_FDIDestroy)
ALIAS_AS("cabinet#24", w_FDITruncateCabinet)

int expand_main(int argc, char **argv) {
	const char *src = NULL, *dst = NULL, *pat = NULL;
	bool list = false;
	for (int i = 0; i < argc; i++) {
		const char *a = argv[i];
		if (!strncasecmp(a, "-F:", 3) || !strncasecmp(a, "/F:", 3)) pat = a + 3;
		else if (!strcasecmp(a, "-D") || !strcasecmp(a, "/D")) list = true;
		else if (!strcasecmp(a, "-R") || !strcasecmp(a, "/R") || !strcasecmp(a, "-I") || !strcasecmp(a, "/I")) continue;
		else if (!src) src = a;
		else dst = a;
	}
	if (!src || (!list && !dst)) { printf("usage : expand [-D] [-F:motif] source.cab destination\n"); return 1; }
	char lin[4096], dl[4096];
	win2lin(src, lin, sizeof lin);
	Expand *x = calloc(1, sizeof *x);
	disk_init(&x->d, lin);
	x->d.job.file = expand_file; x->d.job.write = disk_write; x->d.job.done = disk_done;
	x->pattern = pat ? pat : "*"; x->dest = dst ? dst : ""; x->list = list;
	struct stat st;
	if (dst) { win2lin(dst, dl, sizeof dl); x->one = !pat && !(!stat(dl, &st) && S_ISDIR(st.st_mode)); }
	CabIn in;
	CabInfo info;
	if (x->one && cab_open_file(lin, &in)) { if (cab_probe(&in, &info) && info.files > 1) { printf("Précisez les fichiers à extraire avec -F:.\n"); x->dest = NULL; } in.close(in.h); }
	int r = x->dest ? cab_run(&x->d.job, src) : CABE_ABORT, count = x->count;
	free(x);
	if (r) { if (r != CABE_ABORT) printf("%s : cabinet illisible (erreur %d).\n", src, r); return 1; }
	printf("%d fichier(s).\n", count);
	return count ? 0 : 1;
}
#endif
