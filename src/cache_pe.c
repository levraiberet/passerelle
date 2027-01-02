// Images de programmes mises en page une fois et partagees entre les instances (seulement quand la passerelle part en root).
// Un fichier Windows aligne ses sections sur 512 octets : elles ne se projettent pas, chaque instance en gardait sa copie
// (3 Mo de code pour sqlite3). Ici le lanceur, encore root, fait mettre le fichier en page dans un fichier en memoire a lui
// (/run/passerelle-images, 0700), que le chargeur projette ensuite en copie a l'ecriture. Surete :
// - le programme Windows (utilisateur sans droits) ne peut ni ecrire ces fichiers ni les remplacer ;
// - la mise en page du fichier non fiable se fait dans un processus fils en seccomp strict : aucun appel systeme possible ;
// - seuls les fichiers lisibles de tous sont prepares (un lien vers un fichier de root ne le devient pas) ;
// - la cle est l'identite du fichier (disque, inode, taille, dates) : une image ne sert que pour le fichier dont elle vient ;
// - l'image est effacee quand sa derniere instance se termine (verrou partage tenu par chaque lanceur).
// Une instance seule n'y gagne rien : la premiere se contente de dire qu'elle tourne (marque ".vu"), l'image n'est faite
// qu'a partir de la deuxieme, et un programme lance une seule fois ne coute ni temps ni memoire de plus.
#include "passe.h"
#include <dirent.h>
#include <linux/seccomp.h>
#include <sys/file.h>
#include <sys/prctl.h>
#include <sys/random.h>
#include <sys/resource.h>
#include <sys/syscall.h>
#include <sys/wait.h>

#define DOSSIER "/run/passerelle-images"
enum { MAXI = 32, NDLL = 60 };
static const uint32_t GROS = 256 << 20;
// Apres l'image, une page : l'image vaut-elle d'etre projetee, l'adresse pour laquelle elle est deja relogee (0 : celle du
// fichier), et les DLL qu'elle demande (on ne prepare que celles-la).
typedef struct { uint32_t utile; uint64_t base; char dll[NDLL][64]; } Fiche;
_Static_assert(sizeof(Fiche) <= 4096, "une page");
static struct { char nom[96]; int verrou, fd; dev_t dev; ino_t ino; } img[MAXI];
static int nimg, dir = -1, marque = -1;
static char nom_marque[100];
// Les DLL relogeables recoivent une adresse tiree au sort, une fois par image : les instances la partagent (comme Windows),
// et les pages de pointeurs restent communes meme quand toutes les DLL demandent la meme adresse (Visual C++).
static uint64_t prochaine;

static uint32_t le32(const uint8_t *p) { uint32_t v; memcpy(&v, p, 4); return v; }
static uint16_t le16(const uint8_t *p) { uint16_t v; memcpy(&v, p, 2); return v; }
// Dans le fils enferme : uniquement des lectures et ecritures en memoire. Rend 0 si la fiche (et l'image) est faite.
static int mettre_en_page(const uint8_t *f, size_t fsz, uint8_t *d, uint32_t taille, uint64_t base) {
	uint32_t pe = le32(f + 0x3c);
	if (pe > fsz || fsz - pe < 24 + 112 + 16) return 1;
	const uint8_t *coff = f + pe + 4, *opt = coff + 20;
	uint32_t nsec = le16(coff + 2), optsz = le16(coff + 16), salign = le32(opt + 32), hsize = le32(opt + 60);
	size_t sec = (size_t)pe + 24 + optsz;
	if (le32(f + pe) != 0x4550 || salign < 4096 || salign > 1u << 24 || salign & (salign - 1) || !nsec || nsec > 96 || hsize > taille || sec + nsec * 40 > fsz) return 1;
	Fiche *fiche = (Fiche *)(d + taille);
	uint32_t fin = (hsize + salign - 1) & ~(salign - 1);
	int utile = 0;
	for (uint32_t i = 0; i < nsec; i++) {
		const uint8_t *s = f + sec + 40 * i;
		uint32_t vs = le32(s + 8), va = le32(s + 12), rs = le32(s + 16), rp = le32(s + 20);
		if (!vs) vs = rs;
		if (va < fin || va & (salign - 1) || va > taille || vs > taille - va) return 1;
		fin = va + ((vs + salign - 1) & ~(salign - 1));
		if (rs > vs) rs = vs;
		if (!rp) rs = 0;
		if (rs && (rp > fsz || rs > fsz - rp)) return 1;
		if (rs >= 16384 && rp & 4095) utile = 1;
	}
	// Les DLL demandees : la table des imports donne des adresses dans l'image, retrouvees dans le fichier par les sections.
	uint32_t od = le16(opt) == 0x10b ? 96 : 112, imports = optsz >= od + 16 && le32(opt + od - 4) > 1 ? le32(opt + od + 8) : 0;
	#define PLACE(rva, n) ({ const uint8_t *r_ = NULL; for (uint32_t k = 0; k < nsec; k++) { const uint8_t *s = f + sec + 40 * k; uint32_t va = le32(s + 12), rs = le32(s + 16), rp = le32(s + 20); \
		if (rp && (rva) >= va && (rva) - va < rs && rs - ((rva) - va) >= (n) && rp <= fsz && rs <= fsz - rp) { r_ = f + rp + ((rva) - va); break; } } r_; })
	for (int i = 0; imports && i < NDLL; i++) {
		const uint8_t *e = PLACE(imports + 20 * i, 20);
		if (!e || !le32(e + 12)) break;
		const uint8_t *nom = PLACE(le32(e + 12), 1);
		for (int k = 0; nom && k < 63 && nom + k < f + fsz && nom[k]; k++) fiche->dll[i][k] = nom[k];
	}
	// DLL qui accepte d'etre deplacee (comme l'ASLR de Windows) : relogee ici, une fois pour toutes les instances.
	bool pe64 = le16(opt) == 0x20b;
	uint32_t relocs = od == (pe64 ? 112 : 96) && optsz >= od + 48 && le32(opt + od - 4) > 5 ? le32(opt + od + 40) : 0, relocs_n = relocs ? le32(opt + od + 44) : 0;
	if (base && (!(le16(coff + 18) & 0x2000) || !(le16(opt + 70) & 0x40) || !relocs || relocs > taille || relocs_n > taille - relocs)) base = 0;
	if (base) utile = 1;
	fiche->utile = utile;
	for (uint32_t i = 0; utile && i < nsec; i++) {
		const uint8_t *s = f + sec + 40 * i;
		uint32_t vs = le32(s + 8), va = le32(s + 12), rs = le32(s + 16), rp = le32(s + 20);
		if (!vs) vs = rs;
		if (rs > vs) rs = vs;
		if (!rp) rs = 0;
		for (uint32_t o = 0; o < rs; o += 4096) { // les pages nulles restent des trous : elles ne coutent rien
			uint32_t n = rs - o < 4096 ? rs - o : 4096;
			const uint8_t *p = f + rp + o;
			if (p[0] || memcmp(p, p + 1, n - 1)) memcpy(d + va + o, p, n);
		}
	}
	if (!base) return 0;
	uint64_t pref = pe64 ? le32(opt + 24) | (uint64_t)le32(opt + 28) << 32 : le32(opt + 28), delta = base - pref;
	for (uint32_t p = relocs, bout = relocs + relocs_n; p + 8 <= bout;) {
		uint32_t page = le32(d + p), n = le32(d + p + 4);
		if (!n) break;
		if (n < 8 || n > bout - p) return 1;
		for (uint32_t i = 8; i + 2 <= n; i += 2) {
			uint16_t e = le16(d + p + i);
			int type = e >> 12;
			uint64_t a = (uint64_t)page + (e & 0xfff);
			if (!type) continue;
			// Hors des octets d'une section (en-tetes, donnees a zero) : le chargeur ne le prendrait pas de l'image, on s'en passe.
			bool dedans = false;
			for (uint32_t k = 0; !dedans && k < nsec; k++) {
				const uint8_t *s = f + sec + 40 * k;
				uint32_t vs = le32(s + 8), va = le32(s + 12), rs = le32(s + 16);
				if (!vs) vs = rs;
				if (rs > vs) rs = vs;
				dedans = le32(s + 20) && rs && a >= va && a + (type == 10 ? 8 : 4) <= va + (((uint64_t)rs + 4095) & ~4095u);
			}
			if (!dedans) return 1;
			if (type == 10 && a + 8 <= taille) { uint64_t v; memcpy(&v, d + a, 8); v += delta; memcpy(d + a, &v, 8); }
			else if (type == 3 && a + 4 <= taille) { uint32_t v = le32(d + a) + (uint32_t)delta; memcpy(d + a, &v, 4); }
			else return 1;
		}
		p += n;
	}
	fiche->base = base;
	return 0;
}
static bool fabriquer(int src, size_t fsz, uint32_t taille, const char *nom) {
	if (!prochaine) {
		uint32_t r = 0;
		if (getrandom(&r, sizeof r, 0) != sizeof r) r = getpid();
		prochaine = sizeof(void *) == 8 ? 0x600000000000ull + ((uint64_t)(r & 0xffffff) << 16) : 0x60000000u + ((r & 0x7ff) << 16);
	}
	uint64_t base = prochaine;
	int tmp = openat(dir, ".", O_TMPFILE | O_RDWR | O_CLOEXEC, 0400);
	if (tmp < 0) return false;
	const uint8_t *f = MAP_FAILED;
	uint8_t *d = MAP_FAILED;
	bool ok = false;
	if (!ftruncate(tmp, taille + 4096)) {
		f = mmap(NULL, fsz, PROT_READ, MAP_PRIVATE, src, 0);
		d = mmap(NULL, taille + 4096, PROT_READ | PROT_WRITE, MAP_SHARED, tmp, 0);
	}
	if (f != MAP_FAILED && d != MAP_FAILED) {
		pid_t p = fork();
		if (!p) {
			prctl(PR_SET_PDEATHSIG, SIGKILL);
			setrlimit(RLIMIT_CPU, &(struct rlimit){3, 3}); // un fichier piege ne retient pas le lanceur
			syscall(SYS_close_range, 0u, ~0u, 0u); // rien a lire ni a ecrire ailleurs que dans les deux projections
			if (prctl(PR_SET_SECCOMP, SECCOMP_MODE_STRICT)) syscall(SYS_exit_group, 3);
			syscall(SYS_exit, mettre_en_page(f, fsz, d, taille, base)); // exit seul est permis, pas exit_group
		}
		int st = -1;
		while (p > 0 && waitpid(p, &st, 0) < 0 && errno == EINTR) {}
		ok = p > 0 && WIFEXITED(st) && !WEXITSTATUS(st);
		if (ok) prochaine += ((uint64_t)taille + 0x1ffff) & ~(uint64_t)0xffff;
	}
	if (f != MAP_FAILED) munmap((void *)f, fsz);
	if (d != MAP_FAILED) munmap(d, taille + 4096);
	if (ok) {
		char chemin[40];
		snprintf(chemin, sizeof chemin, "/proc/self/fd/%d", tmp);
		ok = !linkat(AT_FDCWD, chemin, dir, nom, AT_SYMLINK_FOLLOW) || errno == EEXIST;
	}
	close(tmp);
	return ok;
}
static void effacer_si_libre(const char *nom, int fd) { // fd : verrou deja tenu, ou -1
	int f = fd >= 0 ? fd : openat(dir, nom, O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
	if (f < 0) return;
	if (!flock(f, LOCK_EX | LOCK_NB)) unlinkat(dir, nom, 0);
	if (fd < 0) close(f);
}
static void balayer(void) { // images laissees par un lanceur tue
	DIR *d = fdopendir(openat(dir, ".", O_RDONLY | O_DIRECTORY | O_CLOEXEC));
	if (!d) return;
	for (struct dirent *e; (e = readdir(d));) if (e->d_name[0] != '.') effacer_si_libre(e->d_name, -1);
	closedir(d);
}
static void cle(const struct stat *st, char *nom, size_t n) {
	snprintf(nom, n, "%llx-%llx-%llx-%llx.%lx-%llx.%lx", (unsigned long long)st->st_dev, (unsigned long long)st->st_ino, (unsigned long long)st->st_size,
		(unsigned long long)st->st_mtim.tv_sec, st->st_mtim.tv_nsec, (unsigned long long)st->st_ctim.tv_sec, st->st_ctim.tv_nsec);
}
// Vrai si une autre instance de ce programme tourne deja. Dans tous les cas, dit que celle-ci tourne.
static bool pas_seul(const char *exe) {
	struct stat st;
	char nom[96];
	if (stat(exe, &st)) return false;
	cle(&st, nom, sizeof nom);
	snprintf(nom_marque, sizeof nom_marque, "%s.vu", nom);
	marque = openat(dir, nom_marque, O_RDONLY | O_CREAT | O_CLOEXEC | O_NOFOLLOW, 0400);
	if (marque < 0) return false;
	bool autre = flock(marque, LOCK_EX | LOCK_NB) != 0;
	if (flock(marque, LOCK_SH)) autre = false;
	return autre;
}
// Prepare un fichier ; remplit la fiche. Faux : rien de fait.
static bool preparer(const char *chemin, size_t *total, Fiche *fiche) {
	bool ok = false;
	if (nimg == MAXI) return false;
	int src = open(chemin, O_RDONLY | O_CLOEXEC | O_NONBLOCK);
	struct stat st;
	uint8_t h[64], o[60];
	if (src < 0 || fstat(src, &st) || !S_ISREG(st.st_mode) || !(st.st_mode & S_IROTH) || st.st_size < 1024 || st.st_size > GROS) goto fin;
	if (pread(src, h, 64, 0) != 64 || h[0] != 'M' || h[1] != 'Z' || le32(h + 0x3c) > 1u << 20 ||
		pread(src, o, 60, le32(h + 0x3c) + 24) != 60) goto fin;
	uint32_t taille = (le32(o + 56) + 4095) & ~4095u; // SizeOfImage : verifie a nouveau par le fils
	if (!taille || taille > GROS || *total + taille > 2u * GROS) goto fin;
	for (int i = 0; i < nimg; i++) if (img[i].dev == st.st_dev && img[i].ino == st.st_ino) goto fin;
	char nom[96];
	cle(&st, nom, sizeof nom);
	int v = openat(dir, nom, O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
	if (v < 0) {
		balayer();
		if (fabriquer(src, st.st_size, taille, nom)) v = openat(dir, nom, O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
	}
	struct stat a;
	if (v >= 0 && (flock(v, LOCK_SH) || fstat(v, &a) || a.st_uid || a.st_mode & 077 || a.st_size != (off_t)taille + 4096 || pread(v, fiche, sizeof *fiche, taille) != sizeof *fiche)) { close(v); v = -1; }
	if (v >= 0) {
		snprintf(img[nimg].nom, sizeof img[nimg].nom, "%s", nom);
		img[nimg].verrou = v; img[nimg].fd = -1; img[nimg].dev = st.st_dev; img[nimg++].ino = st.st_ino;
		*total += taille;
		ok = true;
	}
fin:
	if (src >= 0) close(src);
	return ok;
}
// Appele par le lanceur, root, avant de creer le processus du programme (bac.c).
void img_prepare(const char *exe) {
	if (getenv("PASSERELLE_SANS_IMAGES")) return;
	struct stat st;
	if (mkdir(DOSSIER, 0700) && errno != EEXIST) return;
	dir = open(DOSSIER, O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW);
	if (dir < 0 || fstat(dir, &st) || st.st_uid || st.st_mode & 077) return; // pas a nous : on s'en passe
	size_t total = 0;
	char d[4096], p[4400], file[NDLL][64];
	snprintf(d, sizeof d, "%s", exe);
	char *sl = strrchr(d, '/');
	if (!sl || sl == d) return;
	*sl = 0;
	// L'exe, puis de proche en proche les DLL qu'il demande et qui sont livrees a cote de lui (comme le chargeur).
	int n = 0, fait = 0;
	Fiche fiche;
	if (!pas_seul(exe)) return;
	if (!preparer(exe, &total, &fiche)) return;
	for (;;) {
		for (int i = 0; i < NDLL && n < NDLL; i++) {
			fiche.dll[i][63] = 0;
			if (!*fiche.dll[i] || strchr(fiche.dll[i], '/') || strchr(fiche.dll[i], '\\') || is_system_dll(fiche.dll[i])) continue;
			int k = 0;
			while (k < n && strcasecmp(file[k], fiche.dll[i])) k++;
			if (k == n) strcpy(file[n++], fiche.dll[i]);
		}
		bool trouve = false;
		while (!trouve && fait < n) {
			const char *nom = file[fait++];
			DIR *r = opendir(d);
			if (!r) return;
			for (struct dirent *e; !trouve && (e = readdir(r));) if (!strcasecmp(e->d_name, nom)) {
				snprintf(p, sizeof p, "%s/%s", d, e->d_name);
				trouve = preparer(p, &total, &fiche);
			}
			closedir(r);
		}
		if (!trouve) return;
	}
}
// Dans le processus du programme, apres la fermeture des descripteurs herites et avant de quitter root.
void img_ouvre(void) {
	if (!nimg) return;
	int d = open(DOSSIER, O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW);
	for (int i = 0; i < nimg; i++) img[i].fd = d < 0 ? -1 : openat(d, img[i].nom, O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
	if (d >= 0) close(d);
}
// Image toute prete pour ce fichier ouvert (chargeur), ou -1.
int img_pour(int src, uint32_t taille, uint64_t *base) {
	struct stat st, a;
	if (!nimg || fstat(src, &st)) return -1;
	for (int i = 0; i < nimg; i++)
		if (img[i].dev == st.st_dev && img[i].ino == st.st_ino && img[i].fd >= 0 && !fstat(img[i].fd, &a) && a.st_size == (off_t)taille + 4096) {
			Fiche f;
			if (pread(img[i].fd, &f, sizeof f, taille) != sizeof f || !f.utile) return -1;
			*base = f.base;
			return img[i].fd;
		}
	return -1;
}
void img_ferme(void) { // avant la premiere instruction du programme : il n'herite d'aucun de ces descripteurs
	for (int i = 0; i < nimg; i++) if (img[i].fd >= 0) close(img[i].fd);
	nimg = 0;
}
// Le lanceur, quand le programme est fini : la derniere instance efface l'image.
void img_rend(void) {
	for (int i = 0; i < nimg; i++) effacer_si_libre(img[i].nom, img[i].verrou);
	if (marque >= 0) effacer_si_libre(nom_marque, marque);
}
