// Son, manettes ou 3D : il faut le savoir avant le bac a sable, donc a chaque lancement. Une seule lecture du fichier cherche
// tous les noms a la fois : un filtre de 32 positions par tour (trois premieres lettres, par tables de quartets), puis la
// comparaison entiere des rares positions retenues. Un mot par passage, octet par octet, prenait 20 ms pour 3 Mo.
#include "noyau.h"
#include "usage.h"
#include <dirent.h>
#include <sys/mman.h>
#ifdef __SSSE3__
#include <immintrin.h>
#endif

typedef struct { const char *mot; int usage, exact; } Motif; // exact : nombre d'octets d'un identifiant ; 0 : un nom, sans casse
static const Motif motif[] = {
	{"opengl32.dll", USAGE_3D, 0}, {"d3d11.dll", USAGE_3D, 0}, {"d3d9.dll", USAGE_3D, 0}, {"dxgi.dll", USAGE_3D, 0}, {"d3d10.dll", USAGE_3D, 0}, {"d3d10_1.dll", USAGE_3D, 0},
	{"waveOut", USAGE_SON, 0}, {"PlaySound", USAGE_SON, 0}, {"dsound", USAGE_SON, 0}, {"xaudio2", USAGE_SON, 0}, {"xinput", USAGE_SON, 0}, {"dinput", USAGE_SON, 0}, {"joyGet", USAGE_SON, 0}, {"mmdevapi", USAGE_SON, 0},
	{"ws2_32", USAGE_RESEAU, 0}, {"wsock32", USAGE_RESEAU, 0}, {"wininet", USAGE_RESEAU, 0}, {"winhttp", USAGE_RESEAU, 0}, {"urlmon", USAGE_RESEAU, 0}, {"dnsapi", USAGE_RESEAU, 0}, {"iphlpapi", USAGE_RESEAU, 0}, {"mswsock", USAGE_RESEAU, 0}, {"libcurl", USAGE_RESEAU, 0}, {"websocket", USAGE_RESEAU, 0}, {"xmlhttp", USAGE_RESEAU, 0}, {"msxml", USAGE_RESEAU, 0}, {"webview2", USAGE_RESEAU, 0}, {"shdocvw", USAGE_RESEAU, 0}, {"ieframe", USAGE_RESEAU, 0}, {"mshtml", USAGE_RESEAU, 0}, {"rasapi32", USAGE_RESEAU, 0}, {"bits.dll", USAGE_RESEAU, 0},
	{"CreateProcess", USAGE_LANCE, 0}, {"ShellExec", USAGE_LANCE, 0}, {"WinExec", USAGE_LANCE, 0}, {"cmd.exe", USAGE_LANCE, 0}, {"_spawn", USAGE_LANCE, 0}, {"_wspawn", USAGE_LANCE, 0}, {"_exec", USAGE_LANCE, 0}, {"_wexec", USAGE_LANCE, 0}, {"_CorExeMain", USAGE_LANCE, 0}, {"_wsystem", USAGE_LANCE, 0}, {"system", USAGE_LANCE, 7}, {"hostfxr", USAGE_LANCE, 0}, {"BSJB", USAGE_LANCE, 4},
	// WASAPI ne s'importe pas : identifiant de MMDeviceEnumerator (et de XAudio2 2.7)
	{"\x95\x03\xde\xbc\x2f\xe5\x7c\x46\x8e\x3d\xc4\x57\x92\x91\x69\x2e", USAGE_SON, 16}, {"\x85\x86\x50\x5a\x54\xa2\xba\x4f\x9b\x82\x9a\x24\xb0\x03\x06\xaf", USAGE_SON, 16},
};
enum { NMOTIFS = sizeof motif / sizeof *motif };

static int ici(const uint8_t *p, size_t reste, int vu) { // ce que dit la position p ; les noms sont en ASCII ou en UTF-16
	for (int m = 0; m < NMOTIFS; m++) {
		const uint8_t *s = (const uint8_t *)motif[m].mot;
		if (vu & motif[m].usage || (p[0] | 32) != (s[0] | 32)) continue;
		size_t l = motif[m].exact, k = 1;
		if (l) { if (reste >= l && !memcmp(p, s, l)) vu |= motif[m].usage; continue; }
		l = strlen(motif[m].mot);
		if (reste >= l) { while (k < l && (p[k] | 32) == (s[k] | 32)) k++; if (k == l) { vu |= motif[m].usage; continue; } }
		if (reste >= 2 * l && !p[1]) { for (k = 1; k < l && (p[2 * k] | 32) == (s[k] | 32) && !p[2 * k + 1]; k++) {} if (k == l) vu |= motif[m].usage; }
	}
	return vu;
}
static int cherche(const uint8_t *p, size_t n, int vu) {
	size_t i = 0;
#ifdef __SSSE3__
	// table[lettre][quartet bas ou haut] : les groupes de motifs possibles (un bit par groupe)
	static uint8_t table[3][2][16] __attribute__((aligned(16)));
	if (!table[0][0][motif[0].mot[0] & 15]) for (int m = 0; m < NMOTIFS; m++) for (int k = 0; k < 3; k++) {
		uint8_t c = (uint8_t)motif[m].mot[k] | 32;
		table[k][0][c & 15] |= 1 << (m & 7); table[k][1][c >> 4] |= 1 << (m & 7);
	}
#ifdef __AVX2__
	typedef __m256i V;
	enum { L = 32 };
	#define TOUS(c) _mm256_set1_epi8(c)
	#define VLIRE(a) _mm256_loadu_si256((const __m256i *)(a))
	#define VET _mm256_and_si256
	#define VOU _mm256_or_si256
	#define VTAB _mm256_shuffle_epi8
	#define VHAUT(v) VET(_mm256_srli_epi16(v, 4), bas)
	#define VNUL(v) _mm256_cmpeq_epi8(v, _mm256_setzero_si256())
	#define VMASQUE(v) (uint32_t)_mm256_movemask_epi8(v)
	#define VTABLE(t) _mm256_broadcastsi128_si256(_mm_load_si128((const __m128i *)(t)))
#else
	typedef __m128i V;
	enum { L = 16 };
	#define TOUS(c) _mm_set1_epi8(c)
	#define VLIRE(a) _mm_loadu_si128((const __m128i *)(a))
	#define VET _mm_and_si128
	#define VOU _mm_or_si128
	#define VTAB _mm_shuffle_epi8
	#define VHAUT(v) VET(_mm_srli_epi16(v, 4), bas)
	#define VNUL(v) _mm_cmpeq_epi8(v, _mm_setzero_si128())
	#define VMASQUE(v) (uint32_t)_mm_movemask_epi8(v)
	#define VTABLE(t) _mm_load_si128((const __m128i *)(t))
#endif
	const V bas = TOUS(15), casse = TOUS(32), b0 = VTABLE(table[0][0]), h0 = VTABLE(table[0][1]), b1 = VTABLE(table[1][0]), h1 = VTABLE(table[1][1]), b2 = VTABLE(table[2][0]), h2 = VTABLE(table[2][1]);
	#define GROUPES(v, b, h) ({ V v_ = VOU(v, casse); VET(VTAB(b, VET(v_, bas)), VTAB(h, VHAUT(v_))); })
	for (; i + L + 4 <= n; i += L) {
		V v1 = VLIRE(p + i + 1), v2 = VLIRE(p + i + 2), g0 = GROUPES(VLIRE(p + i), b0, h0);
		V ascii = VET(GROUPES(v1, b1, h1), GROUPES(v2, b2, h2));
		V large = VET(VET(GROUPES(v2, b1, h1), GROUPES(VLIRE(p + i + 4), b2, h2)), VNUL(v1)); // UTF-16 : une lettre sur deux octets
		uint32_t q = VMASQUE(VNUL(VET(g0, VOU(ascii, large))));
		for (q = ~q & (uint32_t)((1ull << L) - 1); q; q &= q - 1) {
			size_t a = i + __builtin_ctz(q);
			vu = ici(p + a, n - a, vu);
			if (vu == USAGE_TOUT) return vu;
		}
	}
#endif
	for (; i < n; i++) vu = ici(p + i, n - i, vu);
	return vu;
}
// Une section a la fois modifiable et executable : programme compresse ou protege, ses vrais noms sont caches.
static bool compresse(const uint8_t *p, size_t n) {
	uint32_t pe;
	memcpy(&pe, p + 0x3c, 4);
	if (pe > n || n - pe < 24 || memcmp(p + pe, "PE\0", 4)) return true;
	size_t sec = (size_t)pe + 24 + (p[pe + 20] | p[pe + 21] << 8), nsec = p[pe + 6] | p[pe + 7] << 8;
	if (sec + 40 * nsec > n) return true;
	for (size_t i = 0; i < nsec; i++) if ((p[sec + 40 * i + 39] & 0xa0) == 0xa0) return true;
	return false;
}
static int fichier(int dossier, const char *nom, int vu) {
	int fd = openat(dossier, nom, O_RDONLY | O_CLOEXEC | O_NONBLOCK | O_NOCTTY);
	struct stat st;
	if (fd < 0 || fstat(fd, &st) || !S_ISREG(st.st_mode) || st.st_size < 64 || st.st_size > 512 << 20) { if (fd >= 0) close(fd); return vu | USAGE_INCONNU; }
	const uint8_t *p = mmap(NULL, st.st_size, PROT_READ, MAP_PRIVATE, fd, 0);
	close(fd);
	if (p == MAP_FAILED) return vu | USAGE_INCONNU;
	if (compresse(p, st.st_size)) vu |= USAGE_INCONNU;
	vu = cherche(p, st.st_size, vu & USAGE_TOUT) | (vu & USAGE_INCONNU);
	munmap((void *)p, st.st_size);
	return vu;
}
int usage_programme(const char *exe) {
	static int su = -1;
	if (su >= 0) return su;
	su = fichier(AT_FDCWD, exe, 0);
	// les DLL livrees avec le programme (SDL, FMOD, moteurs de jeu)
	char dir[4096];
	snprintf(dir, sizeof dir, "%s", exe);
	char *sl = strrchr(dir, '/');
	DIR *d = sl ? (sl[sl == dir] = 0, opendir(dir)) : NULL;
	int vus = 0;
	for (struct dirent *f; d && (su & USAGE_TOUT) != USAGE_TOUT && vus < 64 && (f = readdir(d));) {
		size_t n = strlen(f->d_name);
		if (f->d_type != DT_REG && *f->d_name != '.') su |= USAGE_INCONNU; // greffons possibles dans un sous-dossier
		if (n > 4 && !strcasecmp(f->d_name + n - 4, ".dll")) { vus++; su = fichier(dirfd(d), f->d_name, su); }
	}
	if (!d || vus == 64) su |= USAGE_INCONNU;
	if (d) closedir(d);
	return su;
}
