// Essais du son et des manettes. « api » : codes de retour, structures et formats, sans rien jouer (compare au vrai
// Windows). Les autres modes jouent dans le fichier PASSERELLE_SON, verifie ensuite par son.py (jamais sur un vrai
// Windows : ils feraient du bruit).
#define COBJMACROS
#define CINTERFACE
#define INITGUID
#define DIRECTINPUT_VERSION 0x0800
#define DIRECTSOUND_VERSION 0x0800
#include <windows.h>
#include <mmsystem.h>
#include <mmreg.h>
#include <objbase.h>
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <dsound.h>
#include <xaudio2.h>
#include <xinput.h>
#include <dinput.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const GUID mon_MMDeviceEnumerator = {0xbcde0395, 0xe52f, 0x467c, {0x8e, 0x3d, 0xc4, 0x57, 0x92, 0x91, 0x69, 0x2e}};
static const GUID mon_IMMDeviceEnumerator = {0xa95664d2, 0x9614, 0x4f35, {0xa7, 0x46, 0xde, 0x8d, 0xb6, 0x36, 0x17, 0xe6}};
static const GUID mon_IAudioClient = {0x1cb9ad4c, 0xdbfa, 0x4c32, {0xb1, 0x78, 0xc2, 0xf5, 0x68, 0xa7, 0x03, 0xb2}};
static const GUID mon_IAudioRenderClient = {0xf294acfc, 0x3146, 0x4483, {0xa7, 0xbf, 0xad, 0xdc, 0xa7, 0xc2, 0x60, 0xe2}};
static const GUID mon_IAudioClock = {0xcd63314f, 0x3fba, 0x4a1b, {0x81, 0x2c, 0xef, 0x96, 0x35, 0x87, 0x28, 0xe7}};
static const GUID mon_ISimpleAudioVolume = {0x87ce5498, 0x68d6, 0x44e5, {0x92, 0x15, 0x6d, 0xa4, 0x7e, 0xf8, 0x83, 0xd8}};

// x3daudio.h du SDK exige C++ : les structures de sa documentation
#pragma pack(push, 1)
typedef BYTE X3DAUDIO_HANDLE[20];
typedef struct { float x, y, z; } X3DV;
typedef struct { X3DV OrientFront, OrientTop, Position, Velocity; void *pCone; } X3DAUDIO_LISTENER;
typedef struct { void *pCone; X3DV OrientFront, OrientTop, Position, Velocity; float InnerRadius, InnerRadiusAngle; UINT32 ChannelCount; float ChannelRadius; float *pChannelAzimuths; void *courbes[5]; float CurveDistanceScaler, DopplerScaler; } X3DAUDIO_EMITTER;
typedef struct { float *pMatrixCoefficients, *pDelayTimes; UINT32 SrcChannelCount, DstChannelCount; float LPFDirectCoefficient, LPFReverbCoefficient, ReverbLevel, DopplerFactor, EmitterToListenerAngle, EmitterToListenerDistance, EmitterVelocityComponent, ListenerVelocityComponent; } X3DAUDIO_DSP_SETTINGS;
#pragma pack(pop)
#define X3DAUDIO_CALCULATE_MATRIX 1
#define X3DAUDIO_CALCULATE_DOPPLER 0x20
static int faux;
#define VERIF(c, ...) do { if (!(c)) { faux++; printf("FAUX ligne %d : ", __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)
#define PI 3.14159265358979

static WAVEFORMATEX format(int hz, int ch, int bits, int flt) {
	WAVEFORMATEX f = {flt ? 3 : 1, ch, hz, hz * ch * bits / 8, ch * bits / 8, bits, 0};
	return f;
}
static void sinus16(short *p, int trames, int ch, int hz, double f, double ampl, int de) {
	for (int i = 0; i < trames; i++) for (int c = 0; c < ch; c++) p[i * ch + c] = (short)lround(ampl * 32767 * sin(2 * PI * f * (de + i) / hz));
}

// --- API sans lecture ------------------------------------------------------------------------------------------------
static void api_winmm(void) {
	WAVEFORMATEX f = format(44100, 2, 16, 0);
	unsigned q0 = waveOutOpen(NULL, WAVE_MAPPER, &f, 0, 0, WAVE_FORMAT_QUERY);
	f.wBitsPerSample = 13;
	unsigned q1 = waveOutOpen(NULL, WAVE_MAPPER, &f, 0, 0, WAVE_FORMAT_QUERY);
	f = format(44100, 2, 16, 0);
	unsigned q2 = waveOutOpen(NULL, 99, &f, 0, 0, WAVE_FORMAT_QUERY);
	printf("waveout query %u, mauvais %u, numero %u\n", q0, q1, q2);
	HWAVEOUT h = NULL;
	{ long long r0 = waveOutOpen(&h, WAVE_MAPPER, &f, 0, 0, CALLBACK_NULL); printf("waveout ouvrir %u\n", (unsigned long)r0); }
	static char d[400];
	WAVEHDR w = {d, sizeof d};
	{ long long r0 = waveOutWrite(h, &w, sizeof w); printf("ecrire sans preparer %u\n", (unsigned long)r0); }
	{ long long r0 = waveOutPrepareHeader(h, &w, sizeof w); printf("preparer %u drapeaux %lu\n", (unsigned long)r0, w.dwFlags); }
	MMTIME t = {TIME_BYTES};
	{ long long r0 = waveOutGetPosition(h, &t, sizeof t); printf("position %u type %u valeur %lu\n", (unsigned long)r0, t.wType, t.u.cb); }
	{ long long r0 = waveOutUnprepareHeader(h, &w, sizeof w); printf("liberer %u drapeaux %lu\n", (unsigned long)r0, w.dwFlags); }
	DWORD v = 0;
	{ long long r0 = waveOutGetVolume(h, &v); long long r1 = waveOutPause(h); long long r2 = waveOutRestart(h); long long r3 = waveOutReset(h); printf("volume %u pause %u reprise %u reset %u\n", (unsigned long)r0, (unsigned long)r1, (unsigned long)r2, (unsigned long)r3); }
	{ long long r0 = waveOutClose(h); long long r1 = waveOutClose(h); printf("fermer %u, encore %u\n", (unsigned long)r0, (unsigned long)r1); }
	WAVEOUTCAPSW c;
	{ long long r0 = waveOutGetDevCapsW(0, &c, sizeof c); printf("caps %u taille %u canaux %u\n", (unsigned long)r0, (unsigned)sizeof c, c.wChannels); }
	{ long long r0 = waveInOpen((HWAVEIN *)&h, 99, &f, 0, 0, CALLBACK_NULL); printf("entree : ouvrir sur 99 %u\n", (unsigned long)r0); }
	{ long long r0 = PlaySoundA("c:\\absent-beret.wav", NULL, SND_FILENAME | SND_NODEFAULT | SND_ASYNC); long long r1 = PlaySoundA(NULL, NULL, 0); printf("PlaySound synchrone absent %d\n", PlaySoundA("c:\\absent-beret.wav", NULL, SND_FILENAME | SND_NODEFAULT));
	printf("PlaySound absent %d, arret %d\n", (unsigned long)r0, (unsigned long)r1); }
	{ long long r0 = timeBeginPeriod(1); long long r1 = timeEndPeriod(1); long long r2 = timeBeginPeriod(0); printf("timeBeginPeriod %u %u, periode nulle %u\n", (unsigned long)r0, (unsigned long)r1, (unsigned long)r2); }
	DWORD a = timeGetTime(), b = GetTickCount();
	VERIF(abs((int)(a - b)) < 40, "timeGetTime %lu GetTickCount %lu", a, b);
	printf("tailles WAVEHDR %u JOYINFOEX %u JOYCAPSW %u JOYCAPSA %u WAVEOUTCAPSA %u MIXERCAPSW %u MIXERLINEW %u MIXERLINEA %u MIXERCONTROLW %u MIXERLINECONTROLSW %u MIXERDETAILS %u MMTIME %u\n",
		(unsigned)sizeof(WAVEHDR), (unsigned)sizeof(JOYINFOEX), (unsigned)sizeof(JOYCAPSW), (unsigned)sizeof(JOYCAPSA), (unsigned)sizeof(WAVEOUTCAPSA), (unsigned)sizeof(MIXERCAPSW), (unsigned)sizeof(MIXERLINEW),
		(unsigned)sizeof(MIXERLINEA), (unsigned)sizeof(MIXERCONTROLW), (unsigned)sizeof(MIXERLINECONTROLSW), (unsigned)sizeof(MIXERCONTROLDETAILS), (unsigned)sizeof(MMTIME));
	JOYINFOEX j = {sizeof j, JOY_RETURNALL};
	{ long long r0 = joyGetPosEx(15, &j); long long r1 = joyGetPosEx(16, &j); j.dwSize = 4; long long r2 = joyGetPosEx(0, &j); printf("joy 15 : %u, 16 : %u, petit : %u\n", (unsigned long)r0, (unsigned long)r1, (unsigned long)r2); }
	// mixer : la ligne des haut-parleurs, son volume, sa coupure (rien n'est modifie)
	HMIXER m;
	{ long long r0 = mixerOpen(&m, 0, 0, 0, 0); printf("mixer ouvrir %u\n", (unsigned long)r0); }
	MIXERLINEW l = {sizeof l};
	l.dwComponentType = MIXERLINE_COMPONENTTYPE_DST_SPEAKERS;
	unsigned r = mixerGetLineInfoW((HMIXEROBJ)m, &l, MIXER_GETLINEINFOF_COMPONENTTYPE);
	printf("mixer ligne %u canaux %lu\n", r, l.cChannels);
	MIXERCONTROLW mc = {sizeof mc};
	MIXERLINECONTROLSW lc = {sizeof lc, l.dwLineID, {0}, 1, sizeof mc, &mc};
	lc.dwControlType = MIXERCONTROL_CONTROLTYPE_VOLUME;
	r = mixerGetLineControlsW((HMIXEROBJ)m, &lc, MIXER_GETLINECONTROLSF_ONEBYTYPE);
	printf("mixer volume %u type %08lx bornes %ld %ld\n", r, mc.dwControlType, mc.Bounds.lMinimum, mc.Bounds.lMaximum);
	MIXERCONTROLDETAILS_UNSIGNED u[2] = {{0}, {0}};
	MIXERCONTROLDETAILS det = {sizeof det, mc.dwControlID, 1, {0}, sizeof u[0], u};
	{ long long r0 = mixerGetControlDetailsW((HMIXEROBJ)m, &det, 0); printf("mixer valeur %u %s\n", (unsigned long)r0, u[0].dwValue <= 65535 ? "dans les bornes" : "hors bornes"); }
	mixerClose(m);
}
static void api_wasapi(void) {
	IMMDeviceEnumerator *e = NULL;
	HRESULT r = CoCreateInstance(&mon_MMDeviceEnumerator, NULL, CLSCTX_ALL, &mon_IMMDeviceEnumerator, (void **)&e);
	printf("enumerateur %08lx\n", r);
	if (r) return;
	IMMDevice *d = NULL;
	{ long long r0 = IMMDeviceEnumerator_GetDefaultAudioEndpoint(e, eRender, eConsole, &d); printf("defaut %08lx", (unsigned long)r0); }
	{ long long r0 = IMMDeviceEnumerator_GetDefaultAudioEndpoint(e, eRender, 7, (IMMDevice **)&r); printf(", role faux %08lx\n", (unsigned long)r0); }
	DWORD etat = 0;
	{ long long r0 = IMMDevice_GetState(d, &etat); printf("etat %08lx %lu\n", (unsigned long)r0, etat); }
	IAudioClient *c = NULL;
	{ long long r0 = IMMDevice_Activate(d, &mon_IAudioClient, CLSCTX_ALL, NULL, (void **)&c); printf("activer %08lx\n", (unsigned long)r0); }
	WAVEFORMATEX *mix = NULL;
	{ long long r0 = IAudioClient_GetMixFormat(c, &mix); printf("melange %08lx", (unsigned long)r0); }
	printf(" tag %x ch %u hz %lu bits %u\n", mix->wFormatTag, mix->nChannels, mix->nSamplesPerSec, mix->wBitsPerSample);
	UINT32 n = 0;
	{ long long r0 = IAudioClient_GetBufferSize(c, &n); printf("avant init %08lx\n", (unsigned long)r0); }
	WAVEFORMATEX autre = format(22050, 2, 16, 0), s16 = format(mix->nSamplesPerSec, 2, 16, 0), *proche = NULL;
	{ long long r0 = IAudioClient_IsFormatSupported(c, AUDCLNT_SHAREMODE_SHARED, &autre, &proche); printf("22050 accepte %08lx", (unsigned long)r0); }
	{ CoTaskMemFree(proche); proche = NULL; long long r0 = IAudioClient_IsFormatSupported(c, AUDCLNT_SHAREMODE_SHARED, &s16, &proche); printf(", 16 bits %08lx\n", (unsigned long)r0); }
	{ long long r0 = IAudioClient_Initialize(c, AUDCLNT_SHAREMODE_SHARED, 0, 1000000, 0, &autre, NULL); printf("init 22050 sans conversion %08lx\n", (unsigned long)r0); }
	IAudioClient_Release(c);
	IMMDevice_Activate(d, &mon_IAudioClient, CLSCTX_ALL, NULL, (void **)&c);
	{ long long r0 = IAudioClient_Initialize(c, AUDCLNT_SHAREMODE_SHARED, AUDCLNT_STREAMFLAGS_EVENTCALLBACK, 1000000, 0, mix, NULL); printf("init evenement %08lx\n", (unsigned long)r0); }
	{ long long r0 = IAudioClient_Initialize(c, AUDCLNT_SHAREMODE_SHARED, 0, 1000000, 0, mix, NULL); printf("init deux fois %08lx\n", (unsigned long)r0); }
	IAudioClient_GetBufferSize(c, &n);
	VERIF(n >= mix->nSamplesPerSec / 10 && n < mix->nSamplesPerSec / 5, "tampon de %u trames pour 100 ms", n);
	UINT32 pad = 9;
	{ long long r0 = IAudioClient_GetCurrentPadding(c, &pad); printf("occupation %08lx %u\n", (unsigned long)r0, pad); }
	{ long long r0 = IAudioClient_Start(c); printf("depart sans evenement %08lx\n", (unsigned long)r0); }
	IAudioRenderClient *rc = NULL;
	{ long long r0 = IAudioClient_GetService(c, &mon_IAudioRenderClient, (void **)&rc); printf("service rendu %08lx\n", (unsigned long)r0); }
	BYTE *p;
	{ long long r0 = IAudioRenderClient_GetBuffer(rc, n + 1, &p); printf("trop grand %08lx", (unsigned long)r0); }
	{ long long r0 = IAudioRenderClient_ReleaseBuffer(rc, 10, 0); printf(", relacher sans prendre %08lx", (unsigned long)r0); }
	{ long long r0 = IAudioRenderClient_GetBuffer(rc, 100, &p); printf(", prendre %08lx", (unsigned long)r0); }
	{ long long r0 = IAudioRenderClient_GetBuffer(rc, 100, &p); printf(", deux fois %08lx", (unsigned long)r0); }
	{ long long r0 = IAudioRenderClient_ReleaseBuffer(rc, 101, 0); printf(", trop relacher %08lx", (unsigned long)r0); }
	{ long long r0 = IAudioRenderClient_ReleaseBuffer(rc, 100, AUDCLNT_BUFFERFLAGS_SILENT); printf(", relacher %08lx\n", (unsigned long)r0); }
	IAudioClient_GetCurrentPadding(c, &pad);
	printf("occupation %u\n", pad);
	IAudioClock *k = NULL;
	UINT64 freq = 0, pos = 7;
	{ long long r0 = IAudioClient_GetService(c, &mon_IAudioClock, (void **)&k); printf("horloge %08lx", (unsigned long)r0); }
	{ long long r0 = IAudioClock_GetFrequency(k, &freq); printf(" %08lx %llu", (unsigned long)r0, freq); }
	{ long long r0 = IAudioClock_GetPosition(k, &pos, NULL); printf(" %08lx %llu\n", (unsigned long)r0, pos); }
	ISimpleAudioVolume *v = NULL;
	HRESULT hv = IAudioClient_GetService(c, &mon_ISimpleAudioVolume, (void **)&v);
	printf("volume sans evenement pose %08lx\n", hv);
	HRESULT he = IAudioClient_SetEventHandle(c, CreateEventW(NULL, 0, 0, NULL));
	if (!v) hv = IAudioClient_GetService(c, &mon_ISimpleAudioVolume, (void **)&v);
	printf("evenement %08lx, volume %08lx\n", he, hv);
	if (v) { hv = ISimpleAudioVolume_SetMasterVolume(v, 2, NULL); printf("volume hors bornes %08lx\n", hv); }
	{ long long r0 = IAudioClient_Stop(c); long long r1 = IAudioClient_Reset(c); printf("arret sans depart %08lx, raz %08lx\n", (unsigned long)r0, (unsigned long)r1); }
	IAudioClock_Release(k); if (v) ISimpleAudioVolume_Release(v); IAudioRenderClient_Release(rc); IAudioClient_Release(c);
	CoTaskMemFree(mix);
	IMMDevice_Release(d); IMMDeviceEnumerator_Release(e);
}
static void api_dsound(void) {
	LPDIRECTSOUND8 d = NULL;
	{ long long r0 = DirectSoundCreate8(NULL, &d, NULL); printf("DirectSoundCreate8 %08lx\n", (unsigned long)r0); }
	if (!d) return;
	WAVEFORMATEX f = format(22050, 1, 16, 0);
	DSBUFFERDESC desc = {sizeof desc, DSBCAPS_CTRLVOLUME | DSBCAPS_CTRLPAN | DSBCAPS_CTRLFREQUENCY | DSBCAPS_CTRLPOSITIONNOTIFY, 44100, 0, &f};
	LPDIRECTSOUNDBUFFER b = NULL, b2 = NULL, p = NULL;
	{ long long r0 = IDirectSound8_CreateSoundBuffer(d, &desc, &b, NULL); printf("sans niveau %08lx\n", (unsigned long)r0); }
	{ long long r0 = IDirectSound8_SetCooperativeLevel(d, GetDesktopWindow(), DSSCL_PRIORITY); long long r1 = IDirectSound8_SetCooperativeLevel(d, GetDesktopWindow(), 9); printf("niveau %08lx, faux %08lx\n", (unsigned long)r0, (unsigned long)r1); }
	DSBUFFERDESC prim = {sizeof prim, DSBCAPS_PRIMARYBUFFER};
	{ long long r0 = IDirectSound8_CreateSoundBuffer(d, &prim, &p, NULL); printf("primaire %08lx", (unsigned long)r0); }
	WAVEFORMATEX pf = format(48000, 2, 16, 0);
	{ long long r0 = IDirectSoundBuffer_SetFormat(p, &pf); printf(" format %08lx\n", (unsigned long)r0); }
	{ long long r0 = IDirectSound8_CreateSoundBuffer(d, &desc, &b, NULL); printf("secondaire %08lx\n", (unsigned long)r0); }
	DSBCAPS caps = {sizeof caps};
	{ long long r0 = IDirectSoundBuffer_GetCaps(b, &caps); printf("caps %08lx %lu", (unsigned long)r0, caps.dwBufferBytes); }
	DWORD a = 9, e = 9, etat = 9, freq = 0, n1 = 0, n2 = 0;
	LONG vol = 9, pan = 9;
	{ long long r0 = IDirectSoundBuffer_GetCurrentPosition(b, &a, &e); printf(" position %08lx %lu %lu", (unsigned long)r0, a, e); }
	{ long long r0 = IDirectSoundBuffer_GetStatus(b, &etat); printf(" etat %08lx %lu\n", (unsigned long)r0, etat); }
	{ long long r0 = IDirectSoundBuffer_GetVolume(b, &vol); printf("volume %08lx %ld", (unsigned long)r0, vol); }
	{ long long r0 = IDirectSoundBuffer_GetPan(b, &pan); printf(" pan %08lx %ld", (unsigned long)r0, pan); }
	{ long long r0 = IDirectSoundBuffer_GetFrequency(b, &freq); printf(" frequence %08lx %lu", (unsigned long)r0, freq); }
	{ long long r0 = IDirectSoundBuffer_SetVolume(b, 5); long long r1 = IDirectSoundBuffer_SetFrequency(b, 7); printf(" volume faux %08lx frequence fausse %08lx\n", (unsigned long)r0, (unsigned long)r1); }
	void *p1 = NULL, *p2 = NULL;
	{ long long r0 = IDirectSoundBuffer_Lock(b, 44000, 200, &p1, &n1, &p2, &n2, 0); printf("verrou a cheval %08lx", (unsigned long)r0); }
	printf(" %lu %lu", n1, n2);
	{ long long r0 = IDirectSoundBuffer_Unlock(b, p1, n1, p2, n2); long long r1 = IDirectSoundBuffer_Lock(b, 50000, 10, &p1, &n1, &p2, &n2, 0); printf(" rendre %08lx, hors %08lx\n", (unsigned long)r0, (unsigned long)r1); }
	{ long long r0 = IDirectSoundBuffer_SetCurrentPosition(b, 100); long long r1 = IDirectSoundBuffer_SetCurrentPosition(b, 44100); printf("position %08lx, faux %08lx\n", (unsigned long)r0, (unsigned long)r1); }
	{ long long r0 = IDirectSound8_DuplicateSoundBuffer(d, b, &b2); printf("copie %08lx", (unsigned long)r0); }
	IDirectSoundNotify *nt = NULL;
	{ long long r0 = IDirectSoundBuffer_QueryInterface(b, &IID_IDirectSoundNotify, (void **)&nt); printf(" notifications %08lx\n", (unsigned long)r0); }
	DSBPOSITIONNOTIFY pn = {100000, CreateEventW(NULL, 0, 0, NULL)};
	{ long long r0 = IDirectSoundNotify_SetNotificationPositions(nt, 1, &pn); printf("hors tampon %08lx\n", (unsigned long)r0); }
	LPDIRECTSOUNDCAPTURE cap = NULL;
	(void)cap;
	IDirectSoundNotify_Release(nt);
	if (b2) IDirectSoundBuffer_Release(b2);
	IDirectSoundBuffer_Release(b); IDirectSoundBuffer_Release(p);
	IDirectSound8_Release(d);
}
typedef HRESULT (WINAPI *CreeXA)(IXAudio2 **, UINT32, XAUDIO2_PROCESSOR);
static void api_xaudio(void) {
	HMODULE m = LoadLibraryA("xaudio2_9.dll");
	CreeXA creer = (CreeXA)(void *)GetProcAddress(m, "XAudio2Create");
	IXAudio2 *x = NULL;
	{ long long r0 = creer ? creer(&x, 0, XAUDIO2_DEFAULT_PROCESSOR) : -1; printf("XAudio2Create %08lx\n", (unsigned long)r0); }
	if (!x) return;
	x->lpVtbl->StopEngine(x); // rien ne sera joue
	IXAudio2MasteringVoice *ma = NULL;
	{ long long r0 = x->lpVtbl->CreateMasteringVoice(x, &ma, 2, 48000, 0, NULL, NULL, AudioCategory_GameEffects); printf("maitre %08lx\n", (unsigned long)r0); }
	if (!ma) return;
	XAUDIO2_VOICE_DETAILS d;
	ma->lpVtbl->GetVoiceDetails((void *)ma, &d);
	printf("maitre canaux %u hz %u\n", d.InputChannels, d.InputSampleRate);
	DWORD masque = 0;
	{ long long r0 = ma->lpVtbl->GetChannelMask(ma, &masque); printf("masque %08lx %lx\n", (unsigned long)r0, masque); }
	int canaux[] = {1, 2, 6};
	for (int i = 0; i < 3; i++) {
		WAVEFORMATEX f = format(22050, canaux[i], 16, 0);
		IXAudio2SourceVoice *s = NULL;
		HRESULT r = x->lpVtbl->CreateSourceVoice(x, &s, &f, 0, 2.0f, NULL, NULL, NULL);
		printf("source %d canaux %08lx", canaux[i], r);
		if (r) { printf("\n"); continue; }
		float mat[16] = {0}, v = 9, ratio = 9;
		s->lpVtbl->GetOutputMatrix(s, NULL, canaux[i], 2, mat);
		printf(" matrice");
		for (int k = 0; k < canaux[i] * 2; k++) printf(" %.3f", mat[k]);
		s->lpVtbl->GetVolume(s, &v);
		s->lpVtbl->GetFrequencyRatio(s, &ratio);
		printf(" volume %.1f ratio %.1f", v, ratio);
		s->lpVtbl->SetFrequencyRatio(s, 8, 0);
		s->lpVtbl->GetFrequencyRatio(s, &ratio);
		XAUDIO2_VOICE_STATE e;
		s->lpVtbl->GetState(s, &e, 0);
		printf(" ratio borne %.1f en file %u joues %llu\n", ratio, e.BuffersQueued, e.SamplesPlayed);
		static BYTE son[1200];
		XAUDIO2_BUFFER b = {0, sizeof son, son};
		{ long long r0 = s->lpVtbl->SubmitSourceBuffer(s, &b, NULL); printf("envoi %08lx", (unsigned long)r0); }
		s->lpVtbl->GetState(s, &e, 0);
		printf(" en file %u", e.BuffersQueued);
		{ long long r0 = s->lpVtbl->SetSourceSampleRate(s, 44100); printf(" frequence avec file %08lx", (unsigned long)r0); }
		b.PlayBegin = 5000;
		{ long long r0 = s->lpVtbl->SubmitSourceBuffer(s, &b, NULL); printf(" hors tampon %08lx", (unsigned long)r0); }
		s->lpVtbl->FlushSourceBuffers(s);
		{ long long r0 = s->lpVtbl->SetFilterParameters(s, &(XAUDIO2_FILTER_PARAMETERS){LowPassFilter, 0.5f, 1}, 0); printf(" filtre sans drapeau %08lx\n", (unsigned long)r0); }
		s->lpVtbl->DestroyVoice(s);
	}
	printf("tailles XAUDIO2_BUFFER %u STATE %u DETAILS %u PERF %u\n", (unsigned)sizeof(XAUDIO2_BUFFER), (unsigned)sizeof(XAUDIO2_VOICE_STATE), (unsigned)sizeof(XAUDIO2_VOICE_DETAILS), (unsigned)sizeof(XAUDIO2_PERFORMANCE_DATA));
	ma->lpVtbl->DestroyVoice((void *)ma);
	x->lpVtbl->Release(x);
	// X3DAudio : un emetteur a droite, a deux unites
	typedef HRESULT (__cdecl *Init3D)(UINT32, float, X3DAUDIO_HANDLE);
	typedef void (__cdecl *Calc3D)(const X3DAUDIO_HANDLE, const X3DAUDIO_LISTENER *, const X3DAUDIO_EMITTER *, UINT32, X3DAUDIO_DSP_SETTINGS *);
	Init3D init = (Init3D)(void *)GetProcAddress(m, "X3DAudioInitialize");
	Calc3D calc = (Calc3D)(void *)GetProcAddress(m, "X3DAudioCalculate");
	if (!init || !calc) { printf("X3DAudio absent\n"); return; }
	X3DAUDIO_HANDLE h;
	{ long long r0 = init(3, 343.5f, h); printf("X3DAudio %08lx\n", (unsigned long)r0); }
	X3DAUDIO_LISTENER l = {{0, 0, 1}, {0, 1, 0}, {0, 0, 0}, {0, 0, 0}, NULL};
	X3DAUDIO_EMITTER em = {0};
	em.OrientFront.z = 1; em.OrientTop.y = 1; em.Position.x = 2; em.ChannelCount = 1; em.CurveDistanceScaler = 1; em.DopplerScaler = 1;
	float mat[2] = {0};
	X3DAUDIO_DSP_SETTINGS r = {0};
	r.pMatrixCoefficients = mat; r.SrcChannelCount = 1; r.DstChannelCount = 2;
	calc(h, &l, &em, X3DAUDIO_CALCULATE_MATRIX | X3DAUDIO_CALCULATE_DOPPLER, &r);
	VERIF(mat[1] > 0.4f && mat[0] < 0.05f && fabs(r.EmitterToListenerDistance - 2) < 0.01 && fabs(r.DopplerFactor - 1) < 0.01, "x3d %f %f %f %f", mat[0], mat[1], r.EmitterToListenerDistance, r.DopplerFactor);
}
// XAudio2 2.7 : il n'est plus dans le SDK, ses methodes sont appelees par leur rang.
#define M(o, i, type, ...) ((type (__stdcall *)(__VA_ARGS__))((*(void ***)(o))[i]))
static void api_xaudio27(void) {
	static const GUID clsid = {0x5a508685, 0xa254, 0x4fba, {0x9b, 0x82, 0x9a, 0x24, 0xb0, 0x03, 0x06, 0xaf}};
	static const GUID iid = {0x8bcf1f58, 0x9fe7, 0x4583, {0x8a, 0xc6, 0xe2, 0xad, 0xc4, 0x65, 0xc8, 0xbb}};
	void *x = NULL, *ma = NULL, *s = NULL;
	HRESULT r = CoCreateInstance(&clsid, NULL, CLSCTX_INPROC_SERVER, &iid, &x);
	printf("2.7 creer %08lx\n", r);
	if (r) return;
	r = M(x, 5, HRESULT, void *, UINT32, UINT32)(x, 0, 1);
	printf("2.7 initialiser %08lx\n", r);
	UINT32 n = 0;
	r = M(x, 3, HRESULT, void *, UINT32 *)(x, &n);
	static BYTE details[2000];
	HRESULT r2 = M(x, 4, HRESULT, void *, UINT32, void *)(x, 0, details);
	printf("2.7 peripheriques %08lx %s, details %08lx canaux %u\n", r, n ? "presents" : "aucun", r2, *(WORD *)(details + 1030));
	M(x, 12, void, void *)(x); // StopEngine : rien ne sera joue
	r = M(x, 10, HRESULT, void *, void **, UINT32, UINT32, UINT32, UINT32, void *)(x, &ma, 2, 48000, 0, 0, NULL);
	printf("2.7 maitre %08lx\n", r);
	if (r) return;
	UINT32 d[4] = {9, 9, 9, 9};
	M(ma, 0, void, void *, UINT32 *)(ma, d);
	printf("2.7 details maitre %u %u %u %u\n", d[0], d[1], d[2], d[3]);
	WAVEFORMATEX f = format(22050, 1, 16, 0);
	r = M(x, 8, HRESULT, void *, void **, const WAVEFORMATEX *, UINT32, float, void *, void *, void *)(x, &s, &f, 0, 2.0f, NULL, NULL, NULL);
	printf("2.7 source %08lx\n", r);
	if (r) return;
	static BYTE son[800];
	XAUDIO2_BUFFER b = {0, sizeof son, son};
	XAUDIO2_VOICE_STATE e = {0};
	r = M(s, 21, HRESULT, void *, const XAUDIO2_BUFFER *, void *)(s, &b, NULL);
	M(s, 25, void, void *, XAUDIO2_VOICE_STATE *)(s, &e);
	printf("2.7 envoi %08lx en file %u joues %llu", r, e.BuffersQueued, e.SamplesPlayed);
	float ratio = 0;
	M(s, 26, HRESULT, void *, float, UINT32)(s, 1.5f, 0);
	M(s, 27, void, void *, float *)(s, &ratio);
	r = M(s, 28, HRESULT, void *, UINT32)(s, 44100);
	printf(" ratio %.2f frequence %08lx", ratio, r);
	float v = 9;
	M(s, 12, HRESULT, void *, float, UINT32)(s, 0.25f, 0);
	M(s, 13, void, void *, float *)(s, &v);
	printf(" volume %.2f\n", v);
	M(s, 22, HRESULT, void *)(s);
	M(s, 18, void, void *)(s);
	M(ma, 18, void, void *)(ma);
	ULONG reste = M(x, 2, ULONG, void *)(x);
	printf("2.7 libere %lu\n", reste);
}
typedef DWORD (WINAPI *XState)(DWORD, XINPUT_STATE *);
static void api_entrees(void) {
	HMODULE m = LoadLibraryA("xinput1_4.dll");
	XState etat = (XState)(void *)GetProcAddress(m, "XInputGetState");
	DWORD (WINAPI *vib)(DWORD, XINPUT_VIBRATION *) = (void *)GetProcAddress(m, "XInputSetState");
	DWORD (WINAPI *caps)(DWORD, DWORD, XINPUT_CAPABILITIES *) = (void *)GetProcAddress(m, "XInputGetCapabilities");
	XINPUT_STATE s;
	XINPUT_VIBRATION v = {0, 0};
	XINPUT_CAPABILITIES c;
	{ long long r0 = etat(3, &s); long long r1 = vib(3, &v); long long r2 = caps(3, 0, &c); long long r3 = etat(4, &s); printf("xinput 3 : %lu %lu %lu, 4 : %lu\n", (unsigned long)r0, (unsigned long)r1, (unsigned long)r2, (unsigned long)r3); }
	IDirectInput8W *di = NULL;
	HRESULT (WINAPI *cree)(HINSTANCE, DWORD, REFIID, LPVOID *, LPUNKNOWN) = (void *)GetProcAddress(LoadLibraryA("dinput8.dll"), "DirectInput8Create");
	{ long long r0 = cree(GetModuleHandleW(NULL), DIRECTINPUT_VERSION, &IID_IDirectInput8W, (void **)&di, NULL); long long r1 = cree(GetModuleHandleW(NULL), 0x500, &IID_IDirectInput8W, (void **)&di + 0, NULL); printf("DirectInput8Create %08lx, ancienne version %08lx\n", (unsigned long)r0, (unsigned long)r1); }
	cree(GetModuleHandleW(NULL), DIRECTINPUT_VERSION, &IID_IDirectInput8W, (void **)&di, NULL);
	IDirectInputDevice8W *k = NULL;
	{ long long r0 = IDirectInput8_CreateDevice(di, &GUID_SysKeyboard, &k, NULL); printf("clavier %08lx", (unsigned long)r0); }
	DIDEVCAPS dc = {sizeof dc};
	{ long long r0 = IDirectInputDevice8_GetCapabilities(k, &dc); printf(" caps %08lx type %02lx", (unsigned long)r0, dc.dwDevType & 0xff); }
	BYTE touches[256];
	{ long long r0 = IDirectInputDevice8_GetDeviceState(k, sizeof touches, touches); printf(" avant acquerir %08lx", (unsigned long)r0); }
	{ long long r0 = IDirectInputDevice8_SetDataFormat(k, &c_dfDIKeyboard); printf(" format %08lx", (unsigned long)r0); }
	{ long long r0 = IDirectInputDevice8_SetCooperativeLevel(k, GetDesktopWindow(), DISCL_BACKGROUND | DISCL_NONEXCLUSIVE); printf(" niveau %08lx", (unsigned long)r0); }
	DIPROPDWORD pd = {{sizeof pd, sizeof pd.diph, 0, DIPH_DEVICE}, 16};
	{ long long r0 = IDirectInputDevice8_SetProperty(k, DIPROP_BUFFERSIZE, &pd.diph); printf(" tampon %08lx\n", (unsigned long)r0); }
	{ long long r0 = IDirectInputDevice8_Acquire(k); printf("acquerir %08lx", (unsigned long)r0); }
	{ long long r0 = IDirectInputDevice8_Acquire(k); printf(" deux fois %08lx", (unsigned long)r0); }
	{ long long r0 = IDirectInputDevice8_GetDeviceState(k, sizeof touches, touches); printf(" etat %08lx", (unsigned long)r0); }
	{ long long r0 = IDirectInputDevice8_GetDeviceState(k, 20, touches); printf(" taille fausse %08lx\n", (unsigned long)r0); }
	IDirectInputDevice8_Unacquire(k);
	IDirectInputDevice8_Release(k);
	IDirectInputDevice8W *souris = NULL;
	{ long long r0 = IDirectInput8_CreateDevice(di, &GUID_SysMouse, &souris, NULL); printf("souris %08lx", (unsigned long)r0); }
	{ long long r0 = IDirectInputDevice8_SetDataFormat(souris, &c_dfDIMouse2); printf(" format %08lx", (unsigned long)r0); }
	{ long long r0 = IDirectInputDevice8_Acquire(souris); printf(" acquerir %08lx", (unsigned long)r0); }
	DIMOUSESTATE2 ms;
	{ long long r0 = IDirectInputDevice8_GetDeviceState(souris, sizeof ms, &ms); printf(" etat %08lx\n", (unsigned long)r0); }
	IDirectInputDevice8_Release(souris);
	printf("tailles DIDEVICEINSTANCEW %u DIDEVICEOBJECTINSTANCEW %u DIDEVCAPS %u XINPUT_STATE %u\n", (unsigned)sizeof(DIDEVICEINSTANCEW), (unsigned)sizeof(DIDEVICEOBJECTINSTANCEW), (unsigned)sizeof(DIDEVCAPS), (unsigned)sizeof(XINPUT_STATE));
	IDirectInput8_Release(di);
}

// --- lecture (dans un fichier) -----------------------------------------------------------------------------------------
// waveOut, mono 22050 Hz, 441 Hz a 0,5 : deux tampons de 0,5 s, fin signalee par evenement.
static void joue_waveout(void) {
	WAVEFORMATEX f = format(22050, 1, 16, 0);
	HANDLE ev = CreateEventW(NULL, 0, 0, NULL);
	HWAVEOUT h;
	VERIF(!waveOutOpen(&h, WAVE_MAPPER, &f, (DWORD_PTR)ev, 0, CALLBACK_EVENT), "ouvrir");
	static short d[2][11025];
	WAVEHDR w[2] = {0};
	DWORD t0 = GetTickCount();
	for (int i = 0; i < 2; i++) {
		sinus16(d[i], 11025, 1, 22050, 441, 0.5, i * 11025);
		w[i].lpData = (char *)d[i]; w[i].dwBufferLength = sizeof d[i];
		waveOutPrepareHeader(h, &w[i], sizeof w[i]);
		VERIF(!waveOutWrite(h, &w[i], sizeof w[i]), "ecrire");
	}
	VERIF(waveOutClose(h) == WAVERR_STILLPLAYING, "fermer en lecture");
	while (!(w[1].dwFlags & WHDR_DONE)) WaitForSingleObject(ev, 100);
	DWORD duree = GetTickCount() - t0;
	VERIF(duree > 800 && duree < 1400, "duree %lu ms", duree);
	MMTIME t = {TIME_SAMPLES};
	waveOutGetPosition(h, &t, sizeof t);
	VERIF(t.u.sample == 22050, "position %lu", t.u.sample);
	for (int i = 0; i < 2; i++) waveOutUnprepareHeader(h, &w[i], sizeof w[i]);
	VERIF(!waveOutClose(h), "fermer");
}
// waveOut en flux : rappel par fonction, qui renvoie lui-meme le tampon (4 tampons de 20 ms, 60 tours).
static struct { volatile LONG envoyes, finis, ouvert, ferme; HANDLE fin; short d[4][882]; WAVEHDR w[4]; } flux;
static void CALLBACK au_rappel(HWAVEOUT h, UINT m, DWORD_PTR inst, DWORD_PTR p1, DWORD_PTR p2) {
	if (m == WOM_OPEN) flux.ouvert++;
	if (m == WOM_CLOSE) flux.ferme++;
	if (m != WOM_DONE) return;
	WAVEHDR *w = (WAVEHDR *)p1;
	flux.finis++;
	if (flux.envoyes < 60) {
		sinus16((short *)w->lpData, 441, 2, 44100, 1000, 0.25, flux.envoyes++ * 441);
		waveOutWrite(h, w, sizeof *w);
	} else if (flux.finis == flux.envoyes) SetEvent(flux.fin);
}
static void joue_flux(void) {
	WAVEFORMATEX f = format(44100, 2, 16, 0);
	flux.fin = CreateEventW(NULL, 1, 0, NULL);
	HWAVEOUT h;
	VERIF(!waveOutOpen(&h, WAVE_MAPPER, &f, (DWORD_PTR)au_rappel, 0, CALLBACK_FUNCTION), "ouvrir");
	waveOutPause(h);
	for (int i = 0; i < 4; i++) {
		sinus16(flux.d[i], 441, 2, 44100, 1000, 0.25, flux.envoyes++ * 441);
		flux.w[i].lpData = (char *)flux.d[i]; flux.w[i].dwBufferLength = sizeof flux.d[i];
		waveOutPrepareHeader(h, &flux.w[i], sizeof flux.w[i]);
		waveOutWrite(h, &flux.w[i], sizeof flux.w[i]);
	}
	Sleep(100);
	VERIF(!flux.finis, "en pause : %ld finis", flux.finis);
	waveOutRestart(h);
	VERIF(WaitForSingleObject(flux.fin, 5000) == 0, "fin jamais atteinte (%ld)", flux.finis);
	waveOutReset(h);
	for (int i = 0; i < 4; i++) waveOutUnprepareHeader(h, &flux.w[i], sizeof flux.w[i]);
	waveOutClose(h);
	VERIF(flux.ouvert == 1 && flux.ferme == 1 && flux.finis == 60, "ouvert %ld ferme %ld finis %ld", flux.ouvert, flux.ferme, flux.finis);
}
// PlaySound : un WAV en memoire, 8 bits 11025 Hz, 500 Hz a 0,5, puis le meme en boucle, arrete.
static void joue_playsound(void) {
	static BYTE w[44 + 5512];
	memcpy(w, "RIFF", 4); *(DWORD *)(w + 4) = sizeof w - 8; memcpy(w + 8, "WAVEfmt ", 8); *(DWORD *)(w + 16) = 16;
	WAVEFORMATEX f = format(11025, 1, 8, 0);
	memcpy(w + 20, &f, 16);
	memcpy(w + 36, "data", 4); *(DWORD *)(w + 40) = 5512;
	for (int i = 0; i < 5512; i++) w[44 + i] = (BYTE)lround(128 + 64 * sin(2 * PI * 500 * i / 11025));
	DWORD t0 = GetTickCount();
	VERIF(PlaySoundA((char *)w, NULL, SND_MEMORY | SND_SYNC), "synchrone");
	DWORD duree = GetTickCount() - t0;
	VERIF(duree > 400 && duree < 900, "duree %lu ms", duree);
	VERIF(PlaySoundA((char *)w, NULL, SND_MEMORY | SND_ASYNC | SND_LOOP), "boucle");
	Sleep(100);
	VERIF(!PlaySoundA((char *)w, NULL, SND_MEMORY | SND_ASYNC | SND_NOSTOP), "nostop");
	Sleep(1100);
	VERIF(PlaySoundA(NULL, NULL, 0), "arret");
	// apres une seconde de silence le peripherique a ete rendu : il doit se rouvrir
	Sleep(900);
	FILE *o = fopen("essai-son.wav", "wb");
	fwrite(w, 1, sizeof w, o);
	fclose(o);
	VERIF(PlaySoundW(L"essai-son.wav", NULL, SND_FILENAME | SND_SYNC), "fichier");
}
// WASAPI par evenements : une seconde de 1000 Hz a 0,5 dans le format du melange.
static void joue_wasapi(void) {
	IMMDeviceEnumerator *e;
	IMMDevice *d;
	IAudioClient *c;
	IAudioRenderClient *rc;
	IAudioClock *k;
	WAVEFORMATEX *mix;
	CoCreateInstance(&mon_MMDeviceEnumerator, NULL, CLSCTX_ALL, &mon_IMMDeviceEnumerator, (void **)&e);
	VERIF(!IMMDeviceEnumerator_GetDefaultAudioEndpoint(e, eRender, eConsole, &d), "peripherique");
	IMMDevice_Activate(d, &mon_IAudioClient, CLSCTX_ALL, NULL, (void **)&c);
	IAudioClient_GetMixFormat(c, &mix);
	HANDLE ev = CreateEventW(NULL, 0, 0, NULL);
	VERIF(!IAudioClient_Initialize(c, AUDCLNT_SHAREMODE_SHARED, AUDCLNT_STREAMFLAGS_EVENTCALLBACK, 300000, 0, mix, NULL), "init");
	IAudioClient_SetEventHandle(c, ev);
	IAudioClient_GetService(c, &mon_IAudioRenderClient, (void **)&rc);
	IAudioClient_GetService(c, &mon_IAudioClock, (void **)&k);
	UINT32 taille, pad, total = 48000, fait = 0;
	IAudioClient_GetBufferSize(c, &taille);
	int reveils = 0;
	DWORD t0 = GetTickCount();
	for (int tour = 0; fait < total && tour < 400; tour++) {
		IAudioClient_GetCurrentPadding(c, &pad);
		UINT32 n = taille - pad < total - fait ? taille - pad : total - fait;
		BYTE *p;
		if (n) {
			VERIF(!IAudioRenderClient_GetBuffer(rc, n, &p), "tampon");
			float *s = (float *)p;
			for (UINT32 i = 0; i < n; i++) s[i * 2] = s[i * 2 + 1] = (float)(0.5 * sin(2 * PI * 1000 * (fait + i) / 48000));
			IAudioRenderClient_ReleaseBuffer(rc, n, 0);
			fait += n;
		}
		if (!tour) VERIF(!IAudioClient_Start(c), "depart");
		if (WaitForSingleObject(ev, 500) == 0) reveils++;
	}
	do { Sleep(10); IAudioClient_GetCurrentPadding(c, &pad); } while (pad);
	DWORD duree = GetTickCount() - t0;
	UINT64 pos, freq;
	IAudioClock_GetPosition(k, &pos, NULL);
	IAudioClock_GetFrequency(k, &freq);
	VERIF(fabs((double)pos / freq - 1) < 0.002, "horloge %llu / %llu", pos, freq);
	VERIF(reveils > 30, "%d reveils", reveils);
	VERIF(duree > 850 && duree < 1500, "duree %lu ms", duree);
	IAudioClient_Stop(c);
	IAudioClock_Release(k); IAudioRenderClient_Release(rc); IAudioClient_Release(c); IMMDevice_Release(d); IMMDeviceEnumerator_Release(e);
}
// DirectSound : boucle stereo 44100 (300 Hz a gauche, 900 a droite), -6 dB, notifications ; puis panoramique.
static void joue_dsound(void) {
	LPDIRECTSOUND8 d;
	VERIF(!DirectSoundCreate8(NULL, &d, NULL), "creer");
	IDirectSound8_SetCooperativeLevel(d, GetDesktopWindow(), DSSCL_PRIORITY);
	WAVEFORMATEX f = format(44100, 2, 16, 0);
	int trames = 4410;
	DSBUFFERDESC desc = {sizeof desc, DSBCAPS_CTRLVOLUME | DSBCAPS_CTRLPAN | DSBCAPS_CTRLPOSITIONNOTIFY | DSBCAPS_GETCURRENTPOSITION2, trames * 4, 0, &f};
	LPDIRECTSOUNDBUFFER b;
	VERIF(!IDirectSound8_CreateSoundBuffer(d, &desc, &b, NULL), "tampon");
	short *p;
	DWORD n;
	IDirectSoundBuffer_Lock(b, 0, 0, (void **)&p, &n, NULL, NULL, DSBLOCK_ENTIREBUFFER);
	for (int i = 0; i < trames; i++) { p[i * 2] = (short)lround(16000 * sin(2 * PI * 300 * i / 44100)); p[i * 2 + 1] = (short)lround(16000 * sin(2 * PI * 900 * i / 44100)); }
	IDirectSoundBuffer_Unlock(b, p, n, NULL, 0);
	IDirectSoundBuffer_SetVolume(b, -600);
	IDirectSoundNotify *nt;
	IDirectSoundBuffer_QueryInterface(b, &IID_IDirectSoundNotify, (void **)&nt);
	HANDLE ev[2] = {CreateEventW(NULL, 0, 0, NULL), CreateEventW(NULL, 0, 0, NULL)};
	DSBPOSITIONNOTIFY pn[2] = {{trames * 2, ev[0]}, {(DWORD)DSBPN_OFFSETSTOP, ev[1]}};
	VERIF(!IDirectSoundNotify_SetNotificationPositions(nt, 2, pn), "notifications");
	VERIF(!IDirectSoundBuffer_Play(b, 0, 0, DSBPLAY_LOOPING), "jouer");
	int vus = 0, avance = 0;
	DWORD avant = 0, t0 = GetTickCount();
	while (GetTickCount() - t0 < 1000) {
		if (WaitForSingleObject(ev[0], 20) == 0) vus++;
		DWORD a, e;
		IDirectSoundBuffer_GetCurrentPosition(b, &a, &e);
		if (a != avant) avance++;
		avant = a;
	}
	VERIF(vus >= 8 && vus <= 12, "%d notifications en 1 s", vus);
	VERIF(avance > 20, "position figee (%d)", avance);
	DWORD etat;
	IDirectSoundBuffer_GetStatus(b, &etat);
	VERIF(etat == (DSBSTATUS_PLAYING | DSBSTATUS_LOOPING), "etat %lu", etat);
	VERIF(!IDirectSoundBuffer_Stop(b), "arret");
	VERIF(WaitForSingleObject(ev[1], 100) == 0, "notification d'arret");
	// seconde partie : tout a droite attenue a gauche (pan +2000 : gauche -20 dB)
	Sleep(300);
	IDirectSoundBuffer_SetPan(b, 2000);
	IDirectSoundBuffer_SetVolume(b, 0);
	IDirectSoundBuffer_SetCurrentPosition(b, 0);
	IDirectSoundBuffer_Play(b, 0, 0, DSBPLAY_LOOPING);
	Sleep(500);
	IDirectSoundBuffer_Stop(b);
	IDirectSoundNotify_Release(nt);
	IDirectSoundBuffer_Release(b);
	IDirectSound8_Release(d);
}
// XAudio2 : deux voix (440 Hz mono a 48000, 660 Hz a 32000) dans un sous-mixage a 0,5 ; puis une voix a ratio 2.
static struct { IXAudio2VoiceCallback cb; volatile LONG debut, fin, flux, passes, boucles; HANDLE ev; short *d; IXAudio2SourceVoice *v; int reste; } xr;
static void __stdcall r_passe(IXAudio2VoiceCallback *c, UINT32 n) { xr.passes++; }
static void __stdcall r_rien(IXAudio2VoiceCallback *c) {}
static void __stdcall r_flux(IXAudio2VoiceCallback *c) { xr.flux++; SetEvent(xr.ev); }
static void __stdcall r_debut(IXAudio2VoiceCallback *c, void *ctx) { xr.debut++; }
static void __stdcall r_fin(IXAudio2VoiceCallback *c, void *ctx) {
	xr.fin++;
	if (xr.reste > 0) { // un seul tampon en file : le suivant est envoye d'ici, sans trou
		int i = 20 - xr.reste--;
		XAUDIO2_BUFFER b = {xr.reste ? 0 : XAUDIO2_END_OF_STREAM, 2400 * 2, (BYTE *)(xr.d + i * 2400)};
		xr.v->lpVtbl->SubmitSourceBuffer(xr.v, &b, NULL);
	}
}
static void __stdcall r_boucle(IXAudio2VoiceCallback *c, void *ctx) { xr.boucles++; }
static void __stdcall r_erreur(IXAudio2VoiceCallback *c, void *ctx, HRESULT r) {}
static IXAudio2VoiceCallbackVtbl r_vt = {r_passe, r_rien, r_flux, r_debut, r_fin, r_boucle, r_erreur};
static void joue_xaudio(const char *dll) {
	HMODULE m = LoadLibraryA(dll);
	CreeXA creer = (CreeXA)(void *)GetProcAddress(m, "XAudio2Create");
	IXAudio2 *x;
	VERIF(creer && !creer(&x, 0, XAUDIO2_DEFAULT_PROCESSOR), "creer");
	IXAudio2MasteringVoice *ma;
	VERIF(!x->lpVtbl->CreateMasteringVoice(x, &ma, 0, 0, 0, NULL, NULL, AudioCategory_GameEffects), "maitre");
	IXAudio2SubmixVoice *sm;
	VERIF(!x->lpVtbl->CreateSubmixVoice(x, &sm, 2, 48000, 0, 0, NULL, NULL), "sous-mixage");
	sm->lpVtbl->SetVolume((void *)sm, 0.5f, 0);
	XAUDIO2_SEND_DESCRIPTOR envoi = {0, (IXAudio2Voice *)sm};
	XAUDIO2_VOICE_SENDS envois = {1, &envoi};
	WAVEFORMATEX f1 = format(48000, 1, 16, 0), f2 = format(32000, 1, 16, 0);
	IXAudio2SourceVoice *a, *b;
	x->lpVtbl->CreateSourceVoice(x, &a, &f1, 0, 2.0f, NULL, &envois, NULL);
	x->lpVtbl->CreateSourceVoice(x, &b, &f2, 0, 2.0f, NULL, &envois, NULL);
	static short da[4800], db[3200];
	sinus16(da, 4800, 1, 48000, 440, 0.4, 0);
	sinus16(db, 3200, 1, 32000, 660, 0.4, 0);
	XAUDIO2_BUFFER ta = {0, sizeof da, (BYTE *)da, 0, 0, 0, 0, XAUDIO2_LOOP_INFINITE}, tb = {0, sizeof db, (BYTE *)db, 0, 0, 0, 0, XAUDIO2_LOOP_INFINITE};
	a->lpVtbl->SubmitSourceBuffer(a, &ta, NULL);
	b->lpVtbl->SubmitSourceBuffer(b, &tb, NULL);
	a->lpVtbl->Start(a, 0, 0);
	b->lpVtbl->Start(b, 0, 0);
	Sleep(1000);
	a->lpVtbl->DestroyVoice((void *)a);
	b->lpVtbl->DestroyVoice((void *)b);
	sm->lpVtbl->DestroyVoice((void *)sm);
	Sleep(900);
	// 20 morceaux de 100 ms a 24000 Hz, lus deux fois plus vite : 1 s de 1200 Hz
	WAVEFORMATEX f3 = format(24000, 1, 16, 0);
	static short dc[48000];
	sinus16(dc, 48000, 1, 24000, 600, 0.5, 0);
	xr.cb.lpVtbl = &r_vt; xr.ev = CreateEventW(NULL, 0, 0, NULL); xr.d = dc; xr.reste = 19;
	x->lpVtbl->CreateSourceVoice(x, &xr.v, &f3, 0, 2.0f, &xr.cb, NULL, NULL);
	xr.v->lpVtbl->SetFrequencyRatio(xr.v, 2, 0);
	XAUDIO2_BUFFER tc = {0, 2400 * 2, (BYTE *)dc};
	xr.v->lpVtbl->SubmitSourceBuffer(xr.v, &tc, NULL);
	xr.v->lpVtbl->Start(xr.v, 0, 0);
	VERIF(WaitForSingleObject(xr.ev, 5000) == 0, "fin de flux");
	VERIF(xr.debut == 20 && xr.fin == 20 && xr.flux == 1 && xr.passes > 50, "rappels %ld %ld %ld %ld", xr.debut, xr.fin, xr.flux, xr.passes);
	xr.v->lpVtbl->DestroyVoice((void *)xr.v);
	ma->lpVtbl->DestroyVoice((void *)ma);
	x->lpVtbl->Release(x);
}

// --- manettes (faux /dev/input, alimente par son.py) ------------------------------------------------------------------
static void joue_manettes(void) {
	HMODULE m = LoadLibraryA("xinput1_3.dll");
	XState etat = (XState)(void *)GetProcAddress(m, "XInputGetState");
	DWORD (WINAPI *vib)(DWORD, XINPUT_VIBRATION *) = (void *)GetProcAddress(m, "XInputSetState");
	XINPUT_STATE s;
	DWORD r = 1;
	for (int i = 0; i < 300 && (r || !(s.Gamepad.wButtons & XINPUT_GAMEPAD_A)); i++) { Sleep(10); r = etat(0, &s); }
	printf("manette %lu boutons %04x gachettes %u %u sticks %d %d %d %d\n", r, s.Gamepad.wButtons, s.Gamepad.bLeftTrigger, s.Gamepad.bRightTrigger, s.Gamepad.sThumbLX, s.Gamepad.sThumbLY, s.Gamepad.sThumbRX, s.Gamepad.sThumbRY);
	VERIF(etat(1, &s) == ERROR_DEVICE_NOT_CONNECTED, "seconde manette");
	XINPUT_VIBRATION v = {40000, 1000};
	VERIF(!vib(0, &v), "vibration");
	v.wLeftMotorSpeed = v.wRightMotorSpeed = 0;
	vib(0, &v);
	JOYINFOEX j = {sizeof j, JOY_RETURNALL};
	unsigned q = joyGetPosEx(0, &j);
	printf("joy %u x %lu y %lu z %lu boutons %lx pov %lu\n", q, j.dwXpos, j.dwYpos, j.dwZpos, j.dwButtons, j.dwPOV);
	IDirectInput8W *di;
	HRESULT (WINAPI *cree)(HINSTANCE, DWORD, REFIID, LPVOID *, LPUNKNOWN) = (void *)GetProcAddress(LoadLibraryA("dinput8.dll"), "DirectInput8Create");
	cree(GetModuleHandleW(NULL), DIRECTINPUT_VERSION, &IID_IDirectInput8W, (void **)&di, NULL);
	static GUID g;
	static int vues;
	BOOL CALLBACK voir(const DIDEVICEINSTANCEW *i, void *ctx);
	IDirectInput8_EnumDevices(di, DI8DEVCLASS_GAMECTRL, (void *)voir, &g, DIEDFL_ATTACHEDONLY);
	IDirectInputDevice8W *p = NULL;
	VERIF(!IDirectInput8_CreateDevice(di, &g, &p, NULL), "peripherique DirectInput");
	if (!p) return;
	VERIF(!IDirectInputDevice8_SetDataFormat(p, &c_dfDIJoystick), "format");
	DIPROPRANGE pr = {{sizeof pr, sizeof pr.diph, DIJOFS_X, DIPH_BYOFFSET}, -1000, 1000};
	VERIF(!IDirectInputDevice8_SetProperty(p, DIPROP_RANGE, &pr.diph), "plage");
	VERIF(!IDirectInputDevice8_Acquire(p), "acquerir");
	DIJOYSTATE js;
	IDirectInputDevice8_Poll(p);
	VERIF(!IDirectInputDevice8_GetDeviceState(p, sizeof js, &js), "etat");
	printf("dinput x %ld y %ld z %ld rx %ld ry %ld pov %ld %ld boutons %02x%02x\n", js.lX, js.lY, js.lZ, js.lRx, js.lRy, js.rgdwPOV[0], js.rgdwPOV[1], js.rgbButtons[0], js.rgbButtons[1]);
}
BOOL CALLBACK voir(const DIDEVICEINSTANCEW *i, void *ctx) { *(GUID *)ctx = i->guidInstance; return DIENUM_STOP; }

int main(int argc, char **argv) {
	setvbuf(stdout, NULL, _IONBF, 0);
	CoInitializeEx(NULL, COINIT_MULTITHREADED);
	const char *q = argc > 1 ? argv[1] : "api";
	if (!strcmp(q, "api")) { api_winmm(); api_wasapi(); api_dsound(); api_xaudio(); api_xaudio27(); api_entrees(); }
	else if (!strcmp(q, "waveout")) joue_waveout();
	else if (!strcmp(q, "flux")) joue_flux();
	else if (!strcmp(q, "playsound")) joue_playsound();
	else if (!strcmp(q, "wasapi")) joue_wasapi();
	else if (!strcmp(q, "dsound")) joue_dsound();
	else if (!strcmp(q, "xaudio")) joue_xaudio(argc > 2 ? argv[2] : "xaudio2_9.dll");
	else if (!strcmp(q, "manettes")) joue_manettes();
	else if (!strcmp(q, "rien")) { Sleep(300); } // un programme qui ne joue rien
	printf("%s : %d faux\n", q, faux);
	return faux != 0;
}
