// Manettes : les peripheriques evdev de Linux, lus au moment ou le programme les demande (aucun fil), et les API
// XInput (1.1 a 1.4, 9.1.0) et joy* de winmm. DirectInput est dans dinput.c.
// PASSERELLE_MANETTES : un faux /dev/input pour les essais (des tubes nommes eventN qui rendent des input_event).
#include "son.h"
#include "manettes.h"
#include <dirent.h>
#include <linux/input.h>
#include <poll.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <time.h>

// input_event tel que le noyau l'ecrit : en 32 bits, la struct timeval de musl (temps sur 64 bits) ne convient pas.
typedef struct { long sec, usec; uint16_t type, code; int32_t value; } Evenement;
#define OCTETS(n) (((n) + 7) / 8)
static bool bit(const uint8_t *b, int n) { return b[n / 8] >> (n % 8) & 1; }
static const char *dossier(void) { const char *e = getenv("PASSERELLE_MANETTES"); return e ? e : "/dev/input"; }
// Une manette, jamais un clavier, une souris ni un pave tactile.
static bool est_manette(int fd) {
	uint8_t ev[OCTETS(EV_CNT)] = {0}, k[OCTETS(KEY_CNT)] = {0};
	if (ioctl(fd, EVIOCGBIT(0, sizeof ev), ev) < 0) return getenv("PASSERELLE_MANETTES") != NULL; // faux peripherique
	if (!bit(ev, EV_KEY) || !bit(ev, EV_ABS) || ioctl(fd, EVIOCGBIT(EV_KEY, sizeof k), k) < 0) return false;
	if (bit(k, KEY_A) || bit(k, KEY_SPACE) || bit(k, KEY_ENTER) || bit(k, BTN_LEFT) || bit(k, BTN_TOUCH)) return false;
	return bit(k, BTN_GAMEPAD) || bit(k, BTN_JOYSTICK);
}
static int ouvrir(int *fds, int max) {
	DIR *d = opendir(dossier());
	int n = 0;
	for (struct dirent *e; d && n < max && (e = readdir(d));) {
		if (strncmp(e->d_name, "event", 5) || strchr(e->d_name, '.')) continue;
		char p[600];
		snprintf(p, sizeof p, "%s/%s", dossier(), e->d_name);
		int fd = open(p, O_RDWR | O_NONBLOCK | O_CLOEXEC);
		if (fd < 0) fd = open(p, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
		if (fd < 0) continue;
		if (est_manette(fd)) fds[n++] = fd; else close(fd);
	}
	if (d) closedir(d);
	return n;
}
#define MAXFD 8
void manettes_envoyer(int prise) {
	int fds[MAXFD], n = ouvrir(fds, MAXFD);
	char c[CMSG_SPACE(sizeof fds)] = {0}, q = n;
	struct iovec io = {&q, 1};
	struct msghdr m = {.msg_iov = &io, .msg_iovlen = 1};
	if (n) {
		m.msg_control = c; m.msg_controllen = CMSG_SPACE(n * sizeof(int));
		struct cmsghdr *h = CMSG_FIRSTHDR(&m);
		h->cmsg_level = SOL_SOCKET; h->cmsg_type = SCM_RIGHTS; h->cmsg_len = CMSG_LEN(n * sizeof(int));
		memcpy(CMSG_DATA(h), fds, n * sizeof(int));
	}
	sendmsg(prise, &m, MSG_NOSIGNAL);
	for (int i = 0; i < n; i++) close(fds[i]);
}
static int demander(int *fds) { // au courtier s'il est la, sinon directement
	if (courtier_fd() < 0) return ouvrir(fds, MAXFD);
	int s[2], n = 0;
	if (socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0, s)) return 0;
	struct pollfd p = {s[0], POLLIN, 0};
	if (courtier_envoie('M', s[1])) {
		close(s[1]);
		char c[CMSG_SPACE(MAXFD * sizeof(int))], q;
		struct iovec io = {&q, 1};
		struct msghdr m = {.msg_iov = &io, .msg_iovlen = 1, .msg_control = c, .msg_controllen = sizeof c};
		if (poll(&p, 1, 500) > 0 && recvmsg(s[0], &m, MSG_CMSG_CLOEXEC) == 1) {
			struct cmsghdr *h = CMSG_FIRSTHDR(&m);
			if (h && h->cmsg_type == SCM_RIGHTS) { n = (h->cmsg_len - CMSG_LEN(0)) / sizeof(int); memcpy(fds, CMSG_DATA(h), n * sizeof(int)); }
		}
	} else close(s[1]);
	close(s[0]);
	return n;
}

typedef struct {
	Manette m;
	int fd, ff;                    // effet de vibration, -1 : aucun
	uint64_t dev, ino;
	bool sony, z_droit;            // croix de boutons de PlayStation ; Z et RZ sont le stick droit
	struct { int min, max; } axe[ABS_HAT0Y + 1];
} Pad;
static Pad pads[MANETTES];
static pthread_mutex_t pm = PTHREAD_MUTEX_INITIALIZER;

static int16_t stick(const Pad *p, int code, int v) {
	int min = p->axe[code].min, max = p->axe[code].max;
	if (max <= min) return 0;
	int64_t r = (int64_t)(v - min) * 65535 / (max - min) - 32768;
	return r > 32767 ? 32767 : r < -32768 ? -32768 : r;
}
static uint8_t gachette(const Pad *p, int code, int v) {
	int min = p->axe[code].min, max = p->axe[code].max;
	if (max <= min) return 0;
	int r = (v - min) * 255 / (max - min);
	return r > 255 ? 255 : r < 0 ? 0 : r;
}
static void axe(Pad *p, int code, int v) {
	Manette *m = &p->m;
	switch (code) {
	case ABS_X: m->lx = stick(p, code, v); break;
	case ABS_Y: m->ly = ~stick(p, code, v); break;
	case ABS_RX: m->rx = stick(p, code, v); break;
	case ABS_RY: m->ry = ~stick(p, code, v); break;
	case ABS_Z: if (p->z_droit) m->rx = stick(p, code, v); else m->lt = gachette(p, code, v); break;
	case ABS_RZ: if (p->z_droit) m->ry = ~stick(p, code, v); else m->rt = gachette(p, code, v); break;
	case ABS_BRAKE: if (p->z_droit) m->lt = gachette(p, code, v); break;
	case ABS_GAS: if (p->z_droit) m->rt = gachette(p, code, v); break;
	case ABS_HAT0X: m->boutons = (m->boutons & ~0xc) | (v < 0 ? 4 : v > 0 ? 8 : 0); break;
	case ABS_HAT0Y: m->boutons = (m->boutons & ~3) | (v < 0 ? 1 : v > 0 ? 2 : 0); break;
	}
}
static void bouton(Pad *p, int code, bool on) {
	uint16_t b = 0;
	switch (code) {
	case BTN_SOUTH: b = 0x1000; break;
	case BTN_EAST: b = 0x2000; break;
	case BTN_NORTH: b = p->sony ? 0x8000 : 0x4000; break; // xpad nomme BTN_X la touche de gauche
	case BTN_WEST: b = p->sony ? 0x4000 : 0x8000; break;
	case BTN_TL: b = 0x100; break;
	case BTN_TR: b = 0x200; break;
	case BTN_SELECT: b = 0x20; break;
	case BTN_START: b = 0x10; break;
	case BTN_MODE: b = 0x400; break;
	case BTN_THUMBL: b = 0x40; break;
	case BTN_THUMBR: b = 0x80; break;
	case BTN_DPAD_UP: b = 1; break;
	case BTN_DPAD_DOWN: b = 2; break;
	case BTN_DPAD_LEFT: b = 4; break;
	case BTN_DPAD_RIGHT: b = 8; break;
	case BTN_TL2: if (!p->axe[ABS_Z].max || p->z_droit) p->m.lt = on ? 255 : 0; return;
	case BTN_TR2: if (!p->axe[ABS_RZ].max || p->z_droit) p->m.rt = on ? 255 : 0; return;
	}
	if (on) p->m.boutons |= b; else p->m.boutons &= ~b;
}
static void initialiser(Pad *p, int fd) {
	memset(p, 0, sizeof *p);
	p->fd = fd; p->ff = -1; p->m.la = true; p->m.paquet = 1;
	struct stat st;
	if (!fstat(fd, &st)) p->dev = st.st_rdev, p->ino = st.st_ino;
	struct input_id id = {0};
	if (ioctl(fd, EVIOCGID, &id) < 0) id.vendor = 0x045e, id.product = 0x028e; // faux : une manette Xbox 360
	p->m.vendeur = id.vendor; p->m.produit = id.product;
	p->sony = id.vendor == 0x054c;
	if (ioctl(fd, EVIOCGNAME(sizeof p->m.nom - 1), p->m.nom) < 0) strcpy(p->m.nom, "Controller (Xbox 360)");
	uint8_t a[OCTETS(ABS_CNT)] = {0};
	bool vrai = ioctl(fd, EVIOCGBIT(EV_ABS, sizeof a), a) >= 0;
	p->z_droit = vrai && !bit(a, ABS_RX) && bit(a, ABS_Z) && bit(a, ABS_RZ);
	static const int codes[] = {ABS_X, ABS_Y, ABS_Z, ABS_RX, ABS_RY, ABS_RZ, ABS_GAS, ABS_BRAKE, ABS_HAT0X, ABS_HAT0Y};
	for (int i = 0; i < 10; i++) {
		int c = codes[i];
		struct input_absinfo info;
		if (vrai) {
			if (!bit(a, c) || ioctl(fd, EVIOCGABS(c), &info)) continue;
			p->axe[c].min = info.minimum; p->axe[c].max = info.maximum;
			axe(p, c, info.value);
		} else {
			bool g = c == ABS_Z || c == ABS_RZ || c == ABS_GAS || c == ABS_BRAKE;
			p->axe[c].min = g ? 0 : c >= ABS_HAT0X ? -1 : -32768;
			p->axe[c].max = g ? 255 : c >= ABS_HAT0X ? 1 : 32767;
		}
	}
	uint8_t k[OCTETS(KEY_CNT)] = {0};
	if (ioctl(fd, EVIOCGKEY(sizeof k), k) >= 0) for (int c = BTN_JOYSTICK; c <= BTN_DPAD_RIGHT; c++) if (c < KEY_CNT && bit(k, c)) bouton(p, c, true);
}
static void lire(Pad *p) {
	Evenement e[32];
	for (;;) {
		ssize_t n = read(p->fd, e, sizeof e);
		if (n < 0 && errno == ENODEV) { close(p->fd); p->m.la = false; return; }
		if (n < (ssize_t)sizeof *e) return;
		for (size_t i = 0; i < n / sizeof *e; i++) {
			Manette avant = p->m;
			if (e[i].type == EV_ABS && e[i].code <= ABS_HAT0Y) axe(p, e[i].code, e[i].value);
			else if (e[i].type == EV_KEY) bouton(p, e[i].code, e[i].value != 0);
			if (memcmp(&avant, &p->m, sizeof avant)) p->m.paquet++;
		}
	}
}
static void chercher(void) { // au plus une fois par seconde
	static time_t dernier;
	struct timespec t;
	clock_gettime(CLOCK_MONOTONIC, &t);
	if (dernier && t.tv_sec == dernier) return;
	dernier = t.tv_sec ? t.tv_sec : 1;
	int fds[MAXFD], n = demander(fds);
	for (int i = 0; i < n; i++) {
		struct stat st;
		bool connu = fstat(fds[i], &st) != 0;
		for (int k = 0; k < MANETTES; k++) connu |= pads[k].m.la && pads[k].ino == st.st_ino && pads[k].dev == st.st_rdev;
		int k = 0;
		while (k < MANETTES && pads[k].m.la) k++;
		if (connu || k == MANETTES) { close(fds[i]); continue; }
		initialiser(&pads[k], fds[i]);
	}
}
const Manette *manette(int i) {
	if (i < 0 || i >= MANETTES) return NULL;
	pthread_mutex_lock(&pm);
	for (int k = 0; k < MANETTES; k++) if (pads[k].m.la) lire(&pads[k]);
	chercher();
	if (pads[i].m.la) lire(&pads[i]);
	pthread_mutex_unlock(&pm);
	return &pads[i].m;
}
bool manette_vibre(int i, uint16_t fort, uint16_t faible) {
	const Manette *m = manette(i);
	if (!m || !m->la) return false;
	pthread_mutex_lock(&pm);
	Pad *p = &pads[i];
	if (getenv("PASSERELLE_MANETTES")) { // essais : on note ce qui serait envoye
		char lien[64], chemin[600];
		snprintf(lien, sizeof lien, "/proc/self/fd/%d", p->fd);
		ssize_t n = readlink(lien, chemin, sizeof chemin - 4);
		if (n > 0) {
			strcpy(chemin + n, ".ff");
			int fd = open(chemin, O_WRONLY | O_CREAT | O_APPEND | O_CLOEXEC, 0644);
			if (fd >= 0) { dprintf(fd, "%u %u\n", fort, faible); close(fd); }
		}
	}
	struct ff_effect e = {.type = FF_RUMBLE, .id = p->ff, .replay = {.length = 0xffff}, .u.rumble = {fort, faible}};
	if (ioctl(p->fd, EVIOCSFF, &e) >= 0) { // sans moteur, Windows reussit aussi
		p->ff = e.id;
		Evenement jouer = {.type = EV_FF, .code = e.id, .value = fort || faible};
		if (write(p->fd, &jouer, sizeof jouer) < 0) {}
	}
	pthread_mutex_unlock(&pm);
	return true;
}

// --- XInput --------------------------------------------------------------------------------------------------------
typedef struct { uint16_t boutons; uint8_t lt, rt; int16_t lx, ly, rx, ry; } Gamepad;
typedef struct { uint32_t paquet; Gamepad g; } XState;
typedef struct { uint16_t gauche, droite; } XVibration;
typedef struct { uint8_t type, sous_type; uint16_t drapeaux; Gamepad g; XVibration v; } XCaps;
#define ABSENTE 1167  // ERROR_DEVICE_NOT_CONNECTED
#define MAUVAIS 160   // ERROR_BAD_ARGUMENTS
static bool x_coupe; // XInputEnable(FALSE)
static uint32_t x_etat(uint32_t i, XState *s, bool guide) {
	if (i >= 4 || !s) return MAUVAIS;
	const Manette *m = manette(i);
	memset(s, 0, sizeof *s);
	if (!m->la) return ABSENTE;
	s->paquet = m->paquet;
	if (!x_coupe) s->g = (Gamepad){guide ? m->boutons : m->boutons & ~0x400, m->lt, m->rt, m->lx, m->ly, m->rx, m->ry};
	return 0;
}
W(uint32_t, XInputGetState, uint32_t i, XState *s) { return x_etat(i, s, false); }
static WINAPI uint32_t x_etat_ex(uint32_t i, XState *s) { return x_etat(i, s, true); } // ordinal 100 : avec la touche Guide
W(uint32_t, XInputSetState, uint32_t i, const XVibration *v) {
	if (i >= 4 || !v) return MAUVAIS;
	return manette_vibre(i, x_coupe ? 0 : v->gauche, x_coupe ? 0 : v->droite) ? 0 : ABSENTE;
}
W(uint32_t, XInputGetCapabilities, uint32_t i, uint32_t drapeaux, XCaps *c) {
	if (i >= 4 || !c || drapeaux > 1) return MAUVAIS;
	memset(c, 0, sizeof *c);
	if (!manette(i)->la) return ABSENTE;
	*c = (XCaps){1, 1, 0, {0xf3ff, 255, 255, -64, -64, -64, -64}, {255, 255}};
	return 0;
}
W(void, XInputEnable, BOOL on) {
	x_coupe = !on;
	if (!on) for (int i = 0; i < MANETTES; i++) if (pads[i].m.la) manette_vibre(i, 0, 0);
}
W(uint32_t, XInputGetBatteryInformation, uint32_t i, uint8_t genre, uint8_t *info) {
	if (i >= 4 || !info) return MAUVAIS;
	if (!manette(i)->la) { info[0] = info[1] = 0; return ABSENTE; }
	info[0] = 0xff; info[1] = 0; // type inconnu : on ne le sait pas
	return 0;
}
W(uint32_t, XInputGetKeystroke, uint32_t i, uint32_t reserve, void *k) {
	if (i >= 4 && i != 255) return MAUVAIS;
	if (i < 4 && !manette(i)->la) return ABSENTE;
	return 4306; // ERROR_EMPTY
}
W(uint32_t, XInputGetDSoundAudioDeviceGuids, uint32_t i, Guid *sortie, Guid *entree) {
	if (i >= 4 || !sortie || !entree) return MAUVAIS;
	memset(sortie, 0, 16); memset(entree, 0, 16);
	return manette(i)->la ? 0 : ABSENTE;
}
W(uint32_t, XInputGetAudioDeviceIds, uint32_t i, wchar16 *sortie, uint32_t *ns, wchar16 *entree, uint32_t *ne) {
	if (i >= 4) return MAUVAIS;
	if (sortie && ns && *ns) *sortie = 0;
	if (entree && ne && *ne) *entree = 0;
	if (ns) *ns = 0;
	if (ne) *ne = 0;
	return manette(i)->la ? 0 : ABSENTE;
}
#define ORD(dll) ALIAS_AS(dll "#2", w_XInputGetState) ALIAS_AS(dll "#3", w_XInputSetState) ALIAS_AS(dll "#4", w_XInputGetCapabilities) \
	ALIAS_AS(dll "#5", w_XInputEnable) ALIAS_AS(dll "#7", w_XInputGetBatteryInformation) ALIAS_AS(dll "#8", w_XInputGetKeystroke) ALIAS_AS(dll "#100", x_etat_ex)
ORD("xinput1_1") ORD("xinput1_2") ORD("xinput1_3") ORD("xinput1_4") ORD("xinput9_1_0")

// --- joy* de winmm ---------------------------------------------------------------------------------------------------
typedef struct { uint32_t taille, drapeaux, x, y, z, r, u, v, boutons, numero, pov, res1, res2; } JoyEx;
static uint32_t joy_pov(uint16_t b) {
	static const uint16_t v[16] = {0xffff, 0, 18000, 0xffff, 27000, 31500, 22500, 27000, 9000, 4500, 13500, 9000, 0xffff, 0, 18000, 0xffff};
	return v[b & 15];
}
static uint32_t joy_boutons(uint16_t b) { // A B X Y LB RB retour depart stick gauche stick droit
	static const uint16_t m[10] = {0x1000, 0x2000, 0x4000, 0x8000, 0x100, 0x200, 0x20, 0x10, 0x40, 0x80};
	uint32_t r = 0;
	for (int i = 0; i < 10; i++) if (b & m[i]) r |= 1u << i;
	return r;
}
W(unsigned, joyGetNumDevs, void) { return 16; }
W(unsigned, joyGetPosEx, unsigned id, JoyEx *j) {
	if (id >= 16) return 165; // JOYERR_PARMS
	if (!j || j->taille < sizeof *j) return 165; // constate
	const Manette *m = manette(id);
	if (!m || !m->la) return 165; // constate sur Windows sans manette (la doc dit JOYERR_UNPLUGGED)
	j->x = m->lx + 32768; j->y = 32767 - m->ly; j->z = 32767 + (m->lt - m->rt) * 128;
	j->r = 32767 - m->ry; j->u = m->rx + 32768; j->v = 0;
	j->boutons = joy_boutons(m->boutons);
	j->numero = __builtin_popcount(j->boutons);
	j->pov = joy_pov(m->boutons);
	return 0;
}
typedef struct { uint32_t x, y, z, boutons; } JoyInfo;
W(unsigned, joyGetPos, unsigned id, JoyInfo *j) {
	JoyEx e = {.taille = sizeof e};
	unsigned r = j ? w_joyGetPosEx(id, &e) : 165;
	if (!r) *j = (JoyInfo){e.x, e.y, e.z, e.boutons & 15};
	return r;
}
static unsigned joy_caps(uintptr_t id, void *p, unsigned n, bool large) {
	if (!p || id >= 16) return 165;
	const Manette *m = manette(id);
	if (!m || !m->la) return 167;
	uint8_t c[728] = {0};
	unsigned car = large ? 2 : 1, total = 4 + 32 * car + 19 * 4 + 32 * car + 260 * car;
	memcpy(c, &m->vendeur, 2); memcpy(c + 2, &m->produit, 2);
	if (large) u8_to_u16(m->nom, -1, (wchar16 *)(c + 4), 32); else snprintf((char *)c + 4, 32, "%s", m->nom);
	uint32_t v[19] = {0, 65535, 0, 65535, 0, 65535, 10, 10, 1000, 0, 65535, 0, 65535, 0, 0, 0x01 | 0x02 | 0x04 | 0x10 | 0x20, 6, 5, 32};
	memcpy(c + 4 + 32 * car, v, sizeof v);
	memcpy(p, c, n < total ? n : total);
	return 0;
}
W(unsigned, joyGetDevCapsW, uintptr_t id, void *p, unsigned n) { return joy_caps(id, p, n, true); }
W(unsigned, joyGetDevCapsA, uintptr_t id, void *p, unsigned n) { return joy_caps(id, p, n, false); }
W(unsigned, joyGetThreshold, unsigned id, unsigned *s) { if (s) *s = 0; return id < 16 && s ? 0 : 165; }
