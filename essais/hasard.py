#!/usr/bin/env python3
# Fichiers abimes au hasard sur --analyse : ni plantage ni attente. Usage : python3 -I hasard.py <passerelle> <nombre> <exe...>
import os, random, shutil, subprocess, sys, tempfile
from concurrent.futures import ThreadPoolExecutor

P, N, seeds = os.path.abspath(sys.argv[1]), int(sys.argv[2]), [open(f, "rb").read() for f in sys.argv[3:]]
T = tempfile.mkdtemp()

def abime(r):
    d = bytearray(r.choice(seeds))
    mode = r.randrange(5)
    if mode == 0:  # tronque
        return d[: r.randrange(len(d))]
    if mode == 1:  # pur hasard derriere « MZ »
        return b"MZ" + r.randbytes(r.randrange(4096))
    zones = [(0, 4096)]
    if mode >= 3:  # tables : imports, ressources... au-dela des en-tetes
        a = r.randrange(len(d))
        zones = [(a & ~4095, 8192), (len(d) * 3 // 4, len(d) // 4)]
    for _ in range(r.choice((1, 2, 4, 16, 200))):
        a, n = r.choice(zones)
        o = min(len(d) - 4, a + r.randrange(n))
        d[o : o + 4] = r.choice((b"\xff\xff\xff\xff", b"\0\0\0\0", b"\0\0\0\x80", b"\xf0\xff\xff\x7f", r.randbytes(4)))
    return d

def un(i):
    f, png = f"{T}/{i}.exe", f"{T}/{i}.png"
    with open(f, "wb") as o:
        o.write(abime(random.Random(i)))
    try:
        c = subprocess.run([P, "--analyse", f, png], capture_output=True, timeout=15).returncode
    except subprocess.TimeoutExpired:
        c = "attente"
    bad = c not in (0, 1)
    if not bad:
        os.remove(f)
    if os.path.exists(png):
        os.remove(png)
    return (i, c) if bad else None

with ThreadPoolExecutor(os.cpu_count()) as ex:
    bad = [x for x in ex.map(un, range(N)) if x]
print(f"{N} fichiers, {len(bad)} anomalies", bad[:20], T if bad else "")
if not bad:
    shutil.rmtree(T)
sys.exit(bool(bad))
