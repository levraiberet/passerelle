#!/usr/bin/env python3
# Essais du son et des manettes (cote Linux). Usage :
#   son.py verifier <mode> <fichier>   analyse le son brut ecrit par PASSERELLE_SON (s16le stereo 48000)
#   son.py aide <fichier> --son        fausse sortie (PASSERELLE_SON_AIDE) : lit le tube au rythme d'une carte son
#   son.py manette <dossier> <octets>  fausse manette : un tube eventN, alimente puis garde ouvert (octets : 8 ou 4, un long)
import array, math, os, struct, sys, time

HZ = 48000
def lire(chemin):
    a = array.array('h')
    o = open(chemin, 'rb').read()
    a.frombytes(o[:len(o) // 4 * 4])
    return a[0::2], a[1::2]

def niveau(v, f):  # amplitude (pleine echelle = 1) de la frequence f, fenetre de Hann
    n = len(v)
    c = s = 0.0
    for i, x in enumerate(v):
        h = 0.5 - 0.5 * math.cos(2 * math.pi * i / n)
        a = 2 * math.pi * f * i / HZ
        c += x * h * math.cos(a)
        s += x * h * math.sin(a)
    return math.hypot(c, s) * 4 / n / 32768

def bornes(v, seuil=200):  # premiere et derniere trame audible
    d = next((i for i, x in enumerate(v) if abs(x) > seuil), None)
    if d is None: return 0, 0
    f = next(i for i in range(len(v) - 1, -1, -1) if abs(v[i]) > seuil)
    return d, f + 1

def trou(v, d, f):  # plus long silence (en trames) a l'interieur de [d, f]
    pire = n = 0
    for i in range(d, f):
        n = n + 1 if abs(v[i]) < 40 else 0
        pire = max(pire, n)
    return pire

def saut(v, d, f):  # plus grand ecart entre deux trames voisines : un craquement le depasse
    return max((abs(v[i + 1] - v[i]) for i in range(d, f - 1)), default=0) / 32768

faux = 0
def verif(cond, texte):
    global faux
    print(('  bon  ' if cond else '  FAUX ') + texte)
    if not cond: faux += 1

def ton(v, debut, duree, freqs, nom, autres=()):  # dans [debut, debut+duree] (s) : les frequences et leurs amplitudes
    m = v[int(debut * HZ):int((debut + duree) * HZ)]
    if len(m) < duree * HZ * 0.9:
        verif(False, f'{nom} : trop court ({len(m)} trames)')
        return
    for f, a in freqs:
        x = niveau(m, f)
        verif(abs(x - a) <= 0.03 * a + 0.002, f'{nom} : {f} Hz a {x:.4f} (attendu {a:.4f})')
    for f in autres:
        x = niveau(m, f)
        verif(x < 0.004, f'{nom} : rien a {f} Hz ({x:.4f})')

def continu(v, d, f, fmax, amp, nom):
    t = trou(v, d, f)
    verif(t < 24, f'{nom} : pas de trou (silence le plus long : {t} trames)')
    limite = 2 * math.pi * fmax / HZ * amp * 1.15 + 0.01
    s = saut(v, d + 48, f - 48)
    verif(s <= limite, f'{nom} : pas de craquement (ecart {s:.4f} <= {limite:.4f})')

def verifier(mode, chemin):
    g, dr = lire(chemin)
    d, f = bornes(g)
    duree = (f - d) / HZ
    print(f'{mode} : {len(g) / HZ:.2f} s ecrites, son de {d / HZ:.3f} a {f / HZ:.3f} s')
    s = d / HZ
    if mode == 'waveout':  # 1 s de 441 Hz a 0,5 (22050 mono)
        verif(0.97 < duree < 1.03, f'duree {duree:.3f} s')
        for c, n in ((g, 'gauche'), (dr, 'droite')): ton(c, s + 0.1, 0.8, [(441, 0.5)], n, [882, 1000])
        continu(g, d, f, 441, 0.5, 'waveout')
    elif mode == 'flux':  # 60 tampons de 10 ms de 1000 Hz a 0,25 (44100 stereo)
        verif(0.58 < duree < 0.63, f'duree {duree:.3f} s')
        ton(g, s + 0.05, 0.5, [(1000, 0.25)], 'gauche', [441, 3000])
        continu(g, d, f, 1000, 0.25, 'flux')
    elif mode == 'playsound':  # 0,5 s, boucle de 1,2 s, 0,5 s : 500 Hz a 0,5 (8 bits 11025)
        ton(g, s + 0.05, 0.4, [(500, 0.5)], 'synchrone')
        continu(g, d, d + int(0.49 * HZ), 500, 0.5, 'synchrone')
        total = sum(1 for i in range(0, len(g) - 480, 480) if max(map(abs, g[i:i + 480])) > 200) / 100
        verif(1.9 < total < 2.5, f'{total:.2f} s de son en tout')
    elif mode == 'wasapi':  # 1 s de 1000 Hz a 0,5, sans conversion
        verif(0.99 < duree < 1.01, f'duree {duree:.3f} s')
        ton(g, s + 0.05, 0.9, [(1000, 0.5)], 'gauche', [2000])
        ton(dr, s + 0.05, 0.9, [(1000, 0.5)], 'droite')
        continu(g, d, f, 1000, 0.5, 'wasapi')
    elif mode == 'dsound':  # 300/900 Hz a -6 dB en boucle 1 s ; puis pan +2000, volume 0
        a = 16000 / 32768
        ton(g, s + 0.1, 0.8, [(300, a * 10 ** -0.3)], 'gauche', [900])
        ton(dr, s + 0.1, 0.8, [(900, a * 10 ** -0.3)], 'droite', [300])
        continu(g, d, d + int(0.95 * HZ), 300, a * 0.51, 'boucle gauche')
        continu(dr, d, d + int(0.95 * HZ), 900, a * 0.51, 'boucle droite')
        d2, f2 = bornes(g[:f], 200)[0], f
        ton(g, f / HZ - 0.4, 0.3, [(300, a * 0.1)], 'pan gauche')
        ton(dr, f / HZ - 0.4, 0.3, [(900, a)], 'pan droite')
    elif mode == 'xaudio':  # 440 + 660 Hz dans un sous-mixage a 0,5 ; puis 1200 Hz (ratio 2) a 0,5
        ton(g, s + 0.1, 0.8, [(440, 0.2), (660, 0.2)], 'sous-mixage gauche', [1200, 880])
        ton(dr, s + 0.1, 0.8, [(440, 0.2), (660, 0.2)], 'sous-mixage droite')
        continu(g, d, d + int(0.95 * HZ), 660, 0.4, 'deux voix')
        d2 = next((i for i in range(d + int(1.2 * HZ), len(g)) if abs(g[i]) > 200), len(g))
        verif(0.97 < (f - d2) / HZ < 1.03, f'ratio 2 : duree {(f - d2) / HZ:.3f} s')
        ton(g, d2 / HZ + 0.1, 0.8, [(1200, 0.5)], 'ratio 2', [600, 440])
        continu(g, d2, f, 1200, 0.5, '20 morceaux enchaines')
    else:
        verif(False, 'mode inconnu')
    print(f'{mode} son : {faux} faux')
    return faux != 0

def manette(dossier, long_):
    os.makedirs(dossier, exist_ok=True)
    p = os.path.join(dossier, 'event0')
    if not os.path.exists(p): os.mkfifo(p)
    fd = os.open(p, os.O_RDWR)
    fmt = '<qqHHi' if long_ == 8 else '<iiHHi'
    ev = lambda t, c, v: os.write(fd, struct.pack(fmt, 0, 0, t, c, v))
    axe = lambda c, v: ev(3, c, v)
    axe(0, 16384); axe(1, -32768); axe(3, -16384); axe(4, 8192)  # X Y RX RY
    axe(2, 255); axe(5, 128)                                     # gachettes
    axe(16, 1); axe(17, -1)                                      # croix : droite, haut
    ev(1, 0x13b, 1); ev(1, 0x130, 1)                             # START puis A, en dernier : le programme l'attend
    ev(0, 0, 0)
    time.sleep(20)

def aide(chemin):
    with open(chemin, 'ab') as o:
        quand = time.monotonic()
        while True:
            b = os.read(0, 1920)  # 10 ms
            if not b: return
            o.write(b)
            quand = max(quand + len(b) / 192000, time.monotonic() - 0.02)
            time.sleep(max(0, quand - time.monotonic()))

if __name__ == '__main__':
    if sys.argv[1] == 'aide': aide(sys.argv[2])
    elif sys.argv[1] == 'manette': manette(sys.argv[2], int(sys.argv[3]))
    else: sys.exit(verifier(sys.argv[2], sys.argv[3]))
