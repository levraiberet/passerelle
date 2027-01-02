#!/usr/bin/env python3
# Cabinets et paquets abimes au hasard : ni plantage ni attente. Deux passes : les lecteurs seuls avec ASan
# (abime.c, compile ici avec le gcc du systeme), puis la passerelle entiere (« --analyse », « msiexec /a », « expand »).
# Usage : python3 -I abime.py <passerelle ou -> <nombre> <graine.cab|graine.msi ...>
# Sans les en-tetes de zlib : ABIME_Z="-idirafter <racine Alpine>/usr/include /usr/lib/x86_64-linux-gnu/libz.so.1"
import os, random, shutil, struct, subprocess, sys, tempfile
from concurrent.futures import ThreadPoolExecutor

P = None if sys.argv[1] == "-" else os.path.abspath(sys.argv[1])
N, files = int(sys.argv[2]), sys.argv[3:]
seeds = [(f.rsplit(".", 1)[-1], open(f, "rb").read()) for f in files]
E = os.path.dirname(os.path.abspath(__file__))
T = tempfile.mkdtemp(dir=".")
T = os.path.abspath(T)

# le harnais : les sources dans un dossier a part, avec un « noyau.h » reduit au strict necessaire
H = os.path.join(T, "harnais"); os.mkdir(H)
for f in ("cab.c", "cab.h", "msibase.c", "msibase.h"):
    shutil.copy(os.path.join(E, "..", f), H)
shutil.copy(os.path.join(E, "abime.c"), H)
open(os.path.join(H, "noyau.h"), "w").write("".join(f"#include <{x}>\n" for x in "stdint.h stdbool.h stddef.h stdlib.h stdio.h string.h strings.h fcntl.h unistd.h sys/stat.h sys/mman.h".split()))
subprocess.run(["gcc", "-g", "-O1", "-std=gnu17", "-D_GNU_SOURCE", "-DCAB_SEUL", "-fsanitize=address,undefined", "-fno-sanitize-recover=all", "-w", "-o", "abime", "abime.c"] + os.environ.get("ABIME_Z", "-lz").split(), cwd=H, check=True)
A = os.path.join(H, "abime")
for f in files:  # les graines intactes doivent etre lues jusqu'au bout, sinon l'essai ne prouve rien
    print(os.path.basename(f), subprocess.run([A, os.path.abspath(f), "dire"], capture_output=True, text=True, check=True).stdout.strip())

def sans_sommes(d):  # sommes de controle a zero (= non verifiees) pour atteindre les decompresseurs
    try:
        n, flags = struct.unpack_from("<H", d, 26)[0], struct.unpack_from("<H", d, 30)[0]
        if flags:
            return
        for k in range(n):
            at, blocks = struct.unpack_from("<IH", d, 36 + 8 * k)
            for _ in range(blocks):
                d[at:at + 4] = b"\0\0\0\0"
                at += 8 + struct.unpack_from("<H", d, at + 4)[0]
    except struct.error:
        pass

def abime(r, kind, seed):
    d = bytearray(seed)
    if kind == "cab" and r.randrange(5):
        sans_sommes(d)
    mode = r.randrange(6)
    if mode == 0:  # tronque
        return d[: r.randrange(len(d))]
    if mode == 1:  # pur hasard derriere la signature
        return d[: r.choice((4, 8, 36, 64, 512))] + r.randbytes(r.randrange(8192))
    zone = (0, len(d))
    if mode == 2:  # en-tetes
        zone = (0, 128 if kind == "cab" else 1024)
    for _ in range(r.choice((1, 1, 2, 4, 16, 200))):
        o = max(0, min(len(d) - 4, zone[0] + r.randrange(zone[1])))
        if mode == 3:
            d[o] ^= 1 << r.randrange(8)
        else:
            d[o : o + 4] = r.choice((b"\xff\xff\xff\xff", b"\0\0\0\0", b"\0\0\0\x80", b"\xf0\xff\xff\x7f", b"\x01\0\0\0", r.randbytes(4)))
    return d

def lance(cmd, limite, env=None):
    try:
        p = subprocess.run(cmd, capture_output=True, timeout=limite, env=env, stdin=subprocess.DEVNULL)
    except subprocess.TimeoutExpired:
        return "attente", b""
    return p.returncode, p.stderr

def un(i):
    r = random.Random(i)
    kind, seed = seeds[i % len(seeds)]
    d = f"{T}/{i}"; os.mkdir(d)
    f = f"{d}/x.{kind}"
    open(f, "wb").write(abime(r, kind, seed))
    c, err = lance([A, f], 30)
    bad = ("lecteur", c, err[:1500].decode(errors="replace")) if c != 0 else None
    if not bad and P:  # puis la passerelle entiere : extraction, installation, retrait
        env = dict(os.environ, PASSERELLE_C=f"{d}/c")
        cmds = [["expand", "-F:*", f, f"{d}/out"]] if kind == "cab" else [["--analyse", f], ["msiexec", "/a", f, "/qn", f"TARGETDIR={d}/out"], ["msiexec", "/i", f, "/qn"], ["msiexec", "/x", f, "/qn"]]
        if kind == "cab":
            os.mkdir(f"{d}/out")
        for a in cmds:
            c, err = lance([P] + a, 60, env)
            # 0 : reussi ; le reste est un code d'erreur de Windows (modulo 256) ; un signal est negatif ou >= 128+4
            if c == "attente" or c < 0 or c in (132, 134, 135, 136, 137, 139):
                bad = (a[0], c, err[-600:].decode(errors="replace"))
    if not bad:
        shutil.rmtree(d, ignore_errors=True)
    return (i, bad) if bad else None

with ThreadPoolExecutor(min(6, os.cpu_count())) as ex:
    bad = [x for x in ex.map(un, range(N)) if x]
print(f"{N} fichiers abimes, {len(bad)} anomalies" + (f" (gardes dans {T})" if bad else ""))
for i, (qui, c, err) in bad[:6]:
    print(i, qui, c, err)
if not bad:
    shutil.rmtree(T, ignore_errors=True)
sys.exit(bool(bad))
