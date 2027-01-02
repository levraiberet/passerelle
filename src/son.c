// Melangeur commun : 48 kHz stereo flottant, un fil seulement pendant qu'un programme joue, sortie rendue apres
// une demi-seconde de silence. Sorties : fichier (PASSERELLE_SON, s16le stereo 48 kHz), alsa-lib (variante
// dynamique et programme d'aide, memes reglages que le bureau : volume, dmix, son vers le PC), ou « non ».
#include "son.h"
#include <dlfcn.h>
#include <grp.h>
#include <poll.h>
#include <signal.h>
#include <sys/auxv.h>
#include <sys/prctl.h>
#include <time.h>

float son_volume_maitre[2] = {1, 1};
bool son_muet;

// --- formats -------------------------------------------------------------------------------------------------------
bool son_format(const void *w, SonFmt *f) {
	const uint8_t *p = w;
	if (!p) return false;
	uint16_t tag, ch, align, bits, extra = 0;
	uint32_t rate;
	memcpy(&tag, p, 2); memcpy(&ch, p + 2, 2); memcpy(&rate, p + 4, 4); memcpy(&align, p + 12, 2); memcpy(&bits, p + 14, 2);
	uint32_t masque = ch == 1 ? 4 : ch == 2 ? 3 : 0;
	if (tag != 1) memcpy(&extra, p + 16, 2);
	if (tag == 0xfffe) { // WAVEFORMATEXTENSIBLE : le sous-format commence par l'ancien numero
		if (extra < 22) return false;
		memcpy(&masque, p + 20, 4);
		uint32_t sous;
		memcpy(&sous, p + 24, 4);
		if (memcmp(p + 28, "\x00\x00\x10\x00\x80\x00\x00\xaa\x00\x38\x9b\x71", 12)) return false;
		tag = sous;
	}
	bool flt = tag == 3;
	if ((tag != 1 && tag != 3) || !ch || ch > SON_CANAUX || rate < 100 || rate > 384000) return false;
	if (flt ? bits != 32 : bits != 8 && bits != 16 && bits != 24 && bits != 32) return false;
	if (align != ch * bits / 8) return false;
	*f = (SonFmt){rate, ch, bits, bits / 8u, align, masque, flt};
	return true;
}
float son_ech(const SonFmt *f, const uint8_t *p) {
	if (f->flottant) { float v; memcpy(&v, p, 4); return v == v ? v : 0; }
	switch (f->bits) {
	case 8: return (p[0] - 128) / 128.0f;
	case 16: { int16_t v; memcpy(&v, p, 2); return v / 32768.0f; }
	case 24: return (int32_t)((uint32_t)p[0] << 8 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 24) / 2147483648.0f;
	default: { int32_t v; memcpy(&v, p, 4); return v / 2147483648.0f; }
	}
}
void son_trame(const SonFmt *f, const uint8_t *p, float *lr) {
	if (f->ch == 2) { lr[0] = son_ech(f, p); lr[1] = son_ech(f, p + f->octets); return; }
	if (f->ch == 1) { lr[0] = lr[1] = son_ech(f, p); return; }
	// plus de deux canaux : avant gauche et droit, le centre et les arrieres attenues (ordre de Windows)
	uint32_t m = f->masque ? f->masque : f->ch == 4 ? 0x33 : f->ch == 6 ? 0x3f : f->ch == 8 ? 0x63f : (1u << f->ch) - 1;
	lr[0] = lr[1] = 0;
	for (uint32_t bit = 0, c = 0; c < f->ch && bit < 18; bit++) {
		if (!(m & 1u << bit)) continue;
		float v = son_ech(f, p + c++ * f->octets);
		if (bit == 0) lr[0] += v;
		else if (bit == 1) lr[1] += v;
		else if (bit == 2 || bit == 8) lr[0] += 0.708f * v, lr[1] += 0.708f * v; // centre
		else if (bit == 3) {} // caisson
		else if (bit == 4 || bit == 6 || bit == 9) lr[0] += 0.708f * v;
		else lr[1] += 0.708f * v;
	}
}
int son_reech(Reech *r, double pas, int ch, SonSuivant suivant, void *ctx, float *out, int n) {
	int i = 0;
	size_t t = ch * sizeof(float);
	while (i < n) {
		while (r->n < 2 && suivant(ctx, r->n ? r->suite : r->cur)) r->n++;
		if (!r->n) break;
		if (r->frac >= 1) {
			if (r->n == 2) memcpy(r->cur, r->suite, t);
			r->n--;
			r->frac -= 1;
			continue;
		}
		const float *b = r->n == 2 ? r->suite : r->cur;
		float f = r->frac;
		for (int c = 0; c < ch; c++) out[i * ch + c] = r->cur[c] + (b[c] - r->cur[c]) * f;
		r->frac += pas;
		i++;
	}
	return i;
}

// --- sorties -------------------------------------------------------------------------------------------------------
enum { S_RIEN, S_FICHIER, S_ALSA, S_TUBE };
static int sorte = -1;
typedef struct {
	int (*open)(void **, const char *, int, int);
	int (*params)(void *, int, int, unsigned, unsigned, int, unsigned);
	long (*writei)(void *, const void *, unsigned long);
	int (*recover)(void *, int, int);
	int (*drain)(void *);
	int (*close)(void *);
} Alsa;
static Alsa al;
static bool alsa_charge(void) {
	static int etat;
	if (etat) return etat > 0;
	etat = -1;
	if (!getauxval(AT_BASE)) return false; // binaire statique : pas de dlopen
	void *h = dlopen("libasound.so.2", RTLD_NOW | RTLD_LOCAL);
	if (!h) return false;
	al.open = (int (*)(void **, const char *, int, int))dlsym(h, "snd_pcm_open");
	al.params = (int (*)(void *, int, int, unsigned, unsigned, int, unsigned))dlsym(h, "snd_pcm_set_params");
	al.writei = (long (*)(void *, const void *, unsigned long))dlsym(h, "snd_pcm_writei");
	al.recover = (int (*)(void *, int, int))dlsym(h, "snd_pcm_recover");
	al.drain = (int (*)(void *))dlsym(h, "snd_pcm_drain");
	al.close = (int (*)(void *))dlsym(h, "snd_pcm_close");
	if (al.open && al.params && al.writei && al.recover && al.drain && al.close) etat = 1;
	return etat > 0;
}
static void *alsa_ouvre(void) {
	const char *nom = getenv("PASSERELLE_PCM");
	void *p = NULL;
	if (al.open(&p, nom ? nom : "default", 0, 0) < 0) return NULL;
	if (al.params(p, 2, 3, 2, SON_HZ, 1, 50000) < 0) { al.close(p); return NULL; } // S16_LE entrelace, 50 ms
	return p;
}
static bool alsa_ecrit(void *p, const int16_t *s, int n) {
	while (n > 0) {
		long k = al.writei(p, s, n);
		if (k < 0) { if (al.recover(p, k, 1) < 0) return false; continue; }
		s += k * 2; n -= k;
	}
	return true;
}
static bool carte(void) { // une carte son est la
	for (int i = 0; i < 8; i++) { char p[32]; snprintf(p, sizeof p, "/dev/snd/controlC%d", i); if (!access(p, F_OK)) return true; }
	return false;
}
static int choisir(void) {
	if (sorte >= 0) return sorte;
	const char *e = getenv("PASSERELLE_SON");
	if (e) return sorte = !*e || !strcmp(e, "non") ? S_RIEN : strcmp(e, "alsa") ? S_FICHIER : alsa_charge() ? S_ALSA : S_RIEN;
	if (alsa_charge() && carte()) return sorte = S_ALSA;
	if (courtier_fd() >= 0 && getenv("PASSERELLE_COURTIER_SON") && (carte() || getenv("PASSERELLE_SON_AIDE"))) return sorte = S_TUBE;
	return sorte = S_RIEN;
}
bool son_disponible(void) { return choisir() != S_RIEN; }
int son_latence(void) { return choisir() == S_FICHIER ? 0 : 3360; } // 70 ms : tampons d'alsa et du tube

// --- le fil qui melange --------------------------------------------------------------------------------------------
static pthread_mutex_t verrou, rappels;
static pthread_once_t une_fois = PTHREAD_ONCE_INIT;
static void prepare(void) {
	pthread_mutexattr_t a;
	pthread_mutexattr_init(&a);
	pthread_mutexattr_settype(&a, PTHREAD_MUTEX_RECURSIVE);
	pthread_mutex_init(&verrou, &a);
	pthread_mutex_init(&rappels, &a);
}
void son_verrou(void) { pthread_once(&une_fois, prepare); pthread_mutex_lock(&verrou); }
void son_deverrou(void) { pthread_mutex_unlock(&verrou); }
static Source *sources;
static bool tourne;
void son_ajouter(Source *s) {
	if (s->liee) return;
	s->liee = true;
	s->next = sources;
	sources = s;
}
static void balayer(void) { // retire les sources mortes ; seul le melangeur, ou personne d'autre ne parcourt
	for (Source **p = &sources; *p;) {
		Source *s = *p;
		if (s->mort) { *p = s->next; if (s->liberer) s->liberer(s); } else p = &s->next;
	}
}
void son_retirer(Source *s) {
	s->mort = true;
	if (!s->liee) { if (s->liberer) s->liberer(s); return; }
	if (!tourne) balayer();
}
typedef struct { SonRappel f; void *objet; uintptr_t a, b; } Note;
static Note *notes;
static int nnotes, cap_notes;
void son_apres(SonRappel f, void *objet, uintptr_t a, uintptr_t b) {
	if (nnotes == cap_notes) {
		Note *n = realloc(notes, (cap_notes + 64) * sizeof *n);
		if (!n) return;
		notes = n; cap_notes += 64;
	}
	notes[nnotes++] = (Note){f, objet, a, b};
}
int son_en_attente(void) { return nnotes; }
void son_livrer(void) {
	while (nnotes) {
		Note lot[32];
		int n = nnotes < 32 ? nnotes : 32;
		memcpy(lot, notes, n * sizeof *lot);
		memmove(notes, notes + n, (nnotes - n) * sizeof *notes);
		nnotes -= n;
		son_deverrou();
		pthread_mutex_lock(&rappels);
		for (int i = 0; i < n; i++) lot[i].f(lot[i].objet, lot[i].a, lot[i].b);
		pthread_mutex_unlock(&rappels);
		son_verrou();
	}
}
void son_attendre_rappels(void) { pthread_once(&une_fois, prepare); pthread_mutex_lock(&rappels); pthread_mutex_unlock(&rappels); }

static uint64_t ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1000000000ull + t.tv_nsec; }
static DWORD WINAPI melange(void *arg) {
	sigset_t tube;
	sigemptyset(&tube);
	sigaddset(&tube, SIGPIPE); // sortie disparue : une erreur, pas la mort du programme
	pthread_sigmask(SIG_BLOCK, &tube, NULL);
	int type = choisir(), fd = -1;
	void *pcm = NULL;
	if (type == S_FICHIER) fd = open(getenv("PASSERELLE_SON"), O_WRONLY | O_CREAT | O_APPEND | O_CLOEXEC, 0644);
	else if (type == S_ALSA) pcm = alsa_ouvre();
	else if (type == S_TUBE) {
		int t[2];
		if (!pipe2(t, O_CLOEXEC)) {
			fcntl(t[1], F_SETPIPE_SZ, 4096); // le moins de retard possible
			if (courtier_envoie('S', t[0])) fd = t[1]; else close(t[1]);
			close(t[0]);
		}
	}
	bool sortie = fd >= 0 || pcm; // sans sortie (occupee, refusee) : le temps passe quand meme, le programme avance
	uint64_t quand = ms();
	int calme = 0;
	for (;;) {
		static float mix[SON_BLOC * 2];
		static int16_t s16[SON_BLOC * 2];
		son_verrou();
		balayer();
		bool actif = false;
		for (Source *s = sources; s; s = s->next) if (!s->mort && s->actif(s)) { actif = true; if (s->avant) s->avant(s); }
		son_livrer();
		calme = actif ? 0 : calme + 1;
		if (calme >= 50) break; // une demi-seconde sans rien : le fil s'arrete, verrou tenu
		memset(mix, 0, sizeof mix);
		for (Source *s = sources; s; s = s->next) if (!s->mort && s->actif(s)) s->rendre(s, mix);
		son_livrer();
		float g = son_muet ? 0 : son_volume_maitre[0], d = son_muet ? 0 : son_volume_maitre[1];
		son_deverrou();
		for (int i = 0; i < SON_BLOC * 2; i++) {
			float v = mix[i] * (i & 1 ? d : g) * 32768.0f;
			s16[i] = v > 32767 ? 32767 : v < -32768 ? -32768 : (int)(v + (v < 0 ? -0.5f : 0.5f));
		}
		bool rythme = !sortie || type == S_FICHIER; // sinon c'est la sortie qui donne la cadence
		if (pcm && !alsa_ecrit(pcm, s16, SON_BLOC)) { al.close(pcm); pcm = NULL; sortie = false; quand = ms(); }
		else if (fd >= 0) {
			const char *p = (const char *)s16;
			for (size_t reste = sizeof s16; reste;) {
				ssize_t k = write(fd, p, reste);
				if (k <= 0 && errno != EINTR) { close(fd); fd = -1; sortie = false; quand = ms(); break; }
				if (k > 0) p += k, reste -= k;
			}
		}
		if (rythme) {
			quand += SON_BLOC * 1000000000ull / SON_HZ;
			struct timespec t = {quand / 1000000000, quand % 1000000000};
			while (clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &t, NULL) == EINTR) {}
		}
	}
	// le peripherique est rendu avant de dire que le fil dort : jamais deux sorties a la fois
	if (pcm) { al.drain(pcm); al.close(pcm); }
	if (fd >= 0) close(fd);
	tourne = false;
	son_deverrou();
	return 0;
}
void son_demarrer(void) {
	son_verrou();
	bool lancer = !tourne && son_disponible();
	if (lancer) tourne = true;
	son_deverrou();
	if (!lancer) return;
	extern WINAPI BOOL w_CloseHandle(HANDLE);
	HANDLE h = thread_create(0, (void *)melange, NULL, 0, NULL);
	if (h) w_CloseHandle(h);
	else { son_verrou(); tourne = false; son_deverrou(); }
}

// --- programme d'aide : lance par le courtier dans les logiciels du SSD, hors du bac du programme --------------------
void son_aide(void) {
	// les peripheriques son sont ouverts a tous (bureau/son.c) : aucun droit a garder (refus possible aux essais seulement)
	if (!geteuid() && (setgroups(0, NULL) || setresgid(1000, 1000, 1000) || setresuid(1000, 1000, 1000)) && errno != EINVAL && errno != EPERM) _exit(1);
	prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0);
	if (!alsa_charge()) _exit(1);
	static int16_t b[SON_BLOC * 2];
	void *pcm = NULL;
	size_t eu = 0;
	for (;;) {
		struct pollfd p = {0, POLLIN, 0};
		int r = poll(&p, 1, pcm ? 500 : -1);
		if (r == 0) { al.drain(pcm); al.close(pcm); pcm = NULL; continue; } // plus rien : peripherique rendu
		if (r < 0) continue;
		ssize_t k = read(0, (char *)b + eu, sizeof b - eu);
		if (k <= 0) break;
		eu += k;
		if (!pcm && !(pcm = alsa_ouvre())) _exit(1);
		size_t trames = eu / 4;
		if (trames && !alsa_ecrit(pcm, b, trames)) _exit(1);
		memmove(b, (char *)b + trames * 4, eu - trames * 4);
		eu -= trames * 4;
	}
	if (pcm) { al.drain(pcm); al.close(pcm); }
	_exit(0);
}

bool guid_est(const void *a, const char *t) {
	Guid g;
	unsigned d[11];
	if (sscanf(t, "%8x-%4x-%4x-%2x%2x-%2x%2x%2x%2x%2x%2x", d, d + 1, d + 2, d + 3, d + 4, d + 5, d + 6, d + 7, d + 8, d + 9, d + 10) != 11) return false;
	g.a = d[0]; g.b = d[1]; g.c = d[2];
	for (int i = 0; i < 8; i++) g.d[i] = d[3 + i];
	return a && guid_eq(a, &g);
}

long com_demande(void *o, const void *iid, void **out, const char *const *iids) {
	if (!out) return E_POINTER;
	*out = NULL;
	if (!iid) return E_INVALID;
	bool ok = guid_ole(iid, 0);
	for (; !ok && *iids; iids++) ok = guid_est(iid, *iids);
	if (!ok) return E_NOINTERFACE;
	unk_addref(o);
	*out = o;
	return S_OK;
}
bool son_classe(const Guid *clsid, const void *iid, void **out, long *r) {
	static const struct { const char *id; long (*creer)(const Guid *, const void *, void **); } t[] = {
		{"bcde0395-e52f-467c-8e3d-c4579291692e", wasapi_classe}, // MMDeviceEnumerator
		{"47d4d946-62e8-11cf-93bc-444553540000", dsound_classe},
		{"3901cc3f-84b5-4fa4-ba35-aa8172b8a09b", dsound_classe},
		{"b0210780-89cd-11d0-af08-00a0c925cd16", dsound_classe}, // enregistrement : refuse
		{"b0210781-89cd-11d0-af08-00a0c925cd16", dsound_classe}, // idem
		{"5a508685-a254-4fba-9b82-9a24b00306af", xaudio_classe}, // XAudio2 2.7
		{"db05ea35-0329-4d4b-a53a-6dead03d3852", xaudio_classe},
		{"25f229a0-9d2e-4c74-9e1e-43f3adaf3c8d", dinput_classe}, // DirectInput8W
		{"25e609e4-b259-11cf-bfc7-444553540000", dinput_classe}, // DirectInput8
	};
	for (size_t i = 0; i < sizeof t / sizeof *t; i++) if (guid_est(clsid, t[i].id)) { *r = t[i].creer(clsid, iid, out); return true; }
	return false;
}
