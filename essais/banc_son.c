// Banc du melange : 24 tampons DirectSound en 16 bits 22050 Hz mono et 8 en 44100 Hz stereo, en boucle, pendant « secondes » ; affiche
// le temps processeur pris par seconde de son. Le son est du bruit a tres bas niveau : sous la passerelle, PASSERELLE_SON=/dev/null.
#define COBJMACROS
#include <initguid.h>
#include <windows.h>
#include <mmsystem.h>
#include <dsound.h>
#include <stdio.h>
#include <stdlib.h>
static double cpu(void) { FILETIME c, e, k, u; GetProcessTimes(GetCurrentProcess(), &c, &e, &k, &u); return (((unsigned long long)k.dwHighDateTime << 32 | k.dwLowDateTime) + ((unsigned long long)u.dwHighDateTime << 32 | u.dwLowDateTime)) / 1e4; }
int main(int argc, char **argv) {
	int secondes = argc > 1 ? atoi(argv[1]) : 5;
	LPDIRECTSOUND8 d;
	if (DirectSoundCreate8(NULL, &d, NULL)) { puts("pas de son"); return 1; }
	IDirectSound8_SetCooperativeLevel(d, GetDesktopWindow(), DSSCL_PRIORITY);
	LPDIRECTSOUNDBUFFER b[32];
	for (int i = 0; i < 32; i++) {
		int hz = i < 24 ? 22050 : 44100, ch = i < 24 ? 1 : 2;
		WAVEFORMATEX f = {WAVE_FORMAT_PCM, (WORD)ch, (DWORD)hz, (DWORD)hz * 2 * ch, (WORD)(2 * ch), 16, 0};
		DSBUFFERDESC desc = {sizeof desc, DSBCAPS_CTRLVOLUME | DSBCAPS_CTRLPAN, (DWORD)hz * 2 * ch, 0, &f};
		void *p1, *p2;
		DWORD n1, n2;
		if (IDirectSound8_CreateSoundBuffer(d, &desc, &b[i], NULL) || IDirectSoundBuffer_Lock(b[i], 0, desc.dwBufferBytes, &p1, &n1, &p2, &n2, 0)) { puts("tampon refuse"); return 1; }
		for (DWORD k = 0; k < n1 / 2; k++) ((short *)p1)[k] = (short)((k * 2654435761u >> 24) % 5 - 2);
		IDirectSoundBuffer_Unlock(b[i], p1, n1, p2, n2);
		IDirectSoundBuffer_SetVolume(b[i], -2000);
		IDirectSoundBuffer_Play(b[i], 0, 0, DSBPLAY_LOOPING);
	}
	Sleep(300);
	double c0 = cpu();
	DWORD t0 = GetTickCount();
	Sleep(secondes * 1000);
	printf("32 tampons : %.2f ms de processeur par seconde de son\n", (cpu() - c0) * 1000 / (GetTickCount() - t0));
	return 0;
}
