#!/usr/bin/env python3
# Memoire et temps de demarrage de programmes lances par la passerelle, en texte "flame graph  (a;b;c valeur, en Kio).
#   memoire.py [-n 1,10] [-m pss|sale|toutes] [-t essais] passerelle nom=programme.exe[:argument] ...
# L'argument par defaut est "attends" : le programme dit "pret" puis attend. -t mesure aussi le temps (ms, mediane).
# pss : part proportionnelle ; sale : Private_Dirty, la memoire qui n'appartient qu'a cette instance et ne se recharge pas.
# Chaque mesure est limitee a --limite secondes (60 par defaut).
# Les fenetres demandent un compositeur (WAYLAND_DISPLAY) : voir outils/memoire-bureau.sh.
import argparse, collections, os, re, signal, statistics, struct, subprocess, sys, time

P = 4096
def vmas(pid):
    v = None
    for l in open(f"/proc/{pid}/smaps"):
        m = re.match(r"([0-9a-f]+)-([0-9a-f]+) (\S+) \S+ \S+ (\d+) *(.*)", l)
        if m:
            if v: yield v
            v = {"a": int(m[1], 16), "b": int(m[2], 16), "p": m[3], "ino": int(m[4]), "nom": m[5].strip(), "Pss": 0, "Private_Dirty": 0, "Rss": 0}
        else:
            k, _, r = l.partition(":")
            if k in ("Pss", "Private_Dirty", "Rss"): v[k] = int(r.split()[0])
    if v: yield v

def sections_elf(path): # [(debut, fin, nom)] des sections chargees
    with open(path, "rb") as f:
        h = f.read(64)
        c64 = h[4] == 2
        shoff = struct.unpack_from("<Q" if c64 else "<I", h, 40 if c64 else 32)[0]
        esz, n, si = struct.unpack_from("<3H", h, 58 if c64 else 46)
        f.seek(shoff); t = f.read(esz * n)
        def sh(i): return struct.unpack_from("<IIQQQQ" if c64 else "<6I", t, i * esz)
        f.seek(sh(si)[4]); noms = f.read(sh(si)[5])
        out = []
        for i in range(n):
            nm, typ, flags, addr, off, size = sh(i)
            if flags & 2 and size and not (flags & 0x400 and typ == 8): out.append((addr, addr + size, noms[nm:noms.index(0, nm)].decode()))
        return out

def sections_pe(mem, base): # None si ce n'est pas une image Windows
    try:
        mem.seek(base); h = mem.read(P)
        if h[:2] != b"MZ": return None
        pe = struct.unpack_from("<I", h, 60)[0]
        if pe > P - 264 or h[pe:pe + 4] != b"PE\0\0": return None
        n, optsz = struct.unpack_from("<H", h, pe + 6)[0], struct.unpack_from("<H", h, pe + 20)[0]
        size = struct.unpack_from("<I", h, pe + 24 + 56)[0]
        out = [(base, base + P, "entetes")]
        for i in range(n):
            o = pe + 24 + optsz + 40 * i
            nom = h[o:o + 8].rstrip(b"\0").decode("latin1")
            vs, va = struct.unpack_from("<II", h, o + 8)
            if vs: out.append((base + va, base + va + (vs + P - 1) // P * P, nom))
        return out, size
    except (OSError, struct.error, ValueError): return None

def arbre(pid):
    out = [pid]
    for p in out:
        try:
            for t in os.listdir(f"/proc/{p}/task"): out += [int(x) for x in open(f"/proc/{p}/task/{t}/children").read().split()]
        except OSError: pass
    return out

def nom_module(mem, base, secs): # nom donne par la table des exports ; sinon "programme 
    try:
        mem.seek(base); h = mem.read(P); pe = struct.unpack_from("<I", h, 60)[0]
        opt = pe + 24
        exp = struct.unpack_from("<I", h, opt + (96 if struct.unpack_from("<H", h, opt)[0] == 0x10b else 112))[0]
        if exp:
            mem.seek(base + exp + 12); rva = struct.unpack("<I", mem.read(4))[0]
            mem.seek(base + rva); return mem.read(64).split(b"\0")[0].decode("latin1")
    except (OSError, struct.error): pass
    return "programme"

def analyse(pid, metrique, piles):
    champ = "Pss" if metrique == "pss" else "Private_Dirty"
    zones = list(vmas(pid))
    exe = os.readlink(f"/proc/{pid}/exe")
    elf = sections_elf(f"/proc/{pid}/exe")
    mem = open(f"/proc/{pid}/mem", "rb", 0)
    pm = open(f"/proc/{pid}/pagemap", "rb", 0)
    pes, vues = [], 0
    for v in zones:
        if "r" not in v["p"] or v["a"] < vues or v["nom"].startswith("[v"): continue
        r = sections_pe(mem, v["a"])
        if r: pes.append((v["a"], v["a"] + r[1], nom_module(mem, v["a"], r[0]), r[0])); vues = v["a"] + r[1]
    fixes = [(a, b, ("passerelle", n)) for a, b, n in elf] if exe.split("/")[-1].startswith("passerelle") else []
    for a, b, mod, secs in pes: fixes += [(x, y, ("image windows", mod, n)) for x, y, n in secs]
    total = collections.Counter()
    avant = None
    for v in zones:
        if not v[champ]: avant = v; continue
        pm.seek(v["a"] // P * 8)
        raw = pm.read((v["b"] - v["a"]) // P * 8)
        poids = collections.Counter()
        for i in range(len(raw) // 8):
            e = struct.unpack_from("<Q", raw, i * 8)[0]
            if not e >> 63 & 1: continue
            if metrique == "sale" and (e >> 61 & 1 or not e >> 56 & 1): continue
            ad = v["a"] + i * P
            cle = next((c for x, y, c in fixes if ad < y and ad + P > x), None)
            if not cle:
                n = v["nom"]
                if any(a <= ad < b for a, b, _, _ in pes): cle = ("image windows", "entre les sections")
                elif n == "[heap]": cle = ("tas", "musl brk")
                elif n == "[stack]": cle = ("pile", "fil initial")
                elif n.startswith("/memfd:"): cle = ("memoire partagee", n[7:].replace(" (deleted)", ""))
                elif n.startswith("/"): cle = ("fichier projete", n.split("/")[-1])
                elif n: cle = ("noyau", n)
                elif "x" in v["p"]: cle = ("talons et code fabrique",)
                elif ad >= 0x7ffe0000 and ad < 0x7fff0000: cle = ("donnees partagees de Windows",)
                elif avant and avant["p"].startswith("---") and avant["b"] == v["a"] and avant["b"] - avant["a"] <= 0x10000: cle = ("pile", "fils")
                else: cle = ("anonyme", "tas, TLS, TEB")
            poids[cle] += 1
        s = sum(poids.values())
        for c, k in poids.items(): total[c] += v[champ] * k / s
        if not s: total[("reste",)] += v[champ]
        avant = v
    status = open(f"/proc/{pid}/status").read()
    total[("noyau du processus", "tables de pages")] += int(re.search(r"VmPTE:\s*(\d+)", status)[1]) if metrique == "sale" else 0
    return total

def lance(passerelle, exe, arg, env):
    return subprocess.Popen([passerelle, exe] + ([arg] if arg else []), stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, env=env)

def memoire(a, nom, exe, arg, n, entree):
    procs = []
    signal.alarm(a.limite) # un programme qui ne dit jamais pret ne bloque pas la mesure : arret, et les instances sont tuees
    try:
        procs += [lance(a.passerelle, exe, arg, os.environ) for _ in range(n)]
        for p in procs:
            if entree: p.stdin.write(entree.encode() + b"\n"); p.stdin.flush()
            while True:
                l = p.stdout.readline()
                if not l: sys.exit(f"{nom} : le programme s'est arrete sans dire pret (code {p.wait()})")
                if l.strip() == b"pret": break
        time.sleep(a.repos)
        res = {}
        for m in (["pss", "sale"] if a.m == "toutes" else [a.m]):
            t = collections.Counter()
            for p in procs:
                for pid in arbre(p.pid): t.update(analyse(pid, m, None))
            res[m] = t
        return res
    finally:
        signal.alarm(0)
        for p in procs: p.kill(); p.wait()

def temps(a, exe, arg):
    d = []
    for _ in range(a.t):
        t = time.perf_counter()
        p = lance(a.passerelle, exe, arg, os.environ)
        p.communicate(timeout=20)
        d.append((time.perf_counter() - t) * 1000)
        if p.returncode not in (0,): sys.exit(f"{exe} : code {p.returncode}")
    d.sort()
    return statistics.median(d), d[len(d) // 10]

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("-n", default="1,10"); ap.add_argument("-m", default="toutes", choices=["pss", "sale", "toutes"])
    ap.add_argument("-t", type=int, default=0); ap.add_argument("--repos", type=float, default=0.3)
    ap.add_argument("--limite", type=int, default=60, help="secondes au plus pour une mesure")
    ap.add_argument("passerelle"); ap.add_argument("programmes", nargs="+")
    a = ap.parse_args()
    def trop_long(*_): sys.exit(f"mesure arretee apres {a.limite} s (le programme n'a pas dit pret ?)")
    signal.signal(signal.SIGALRM, trop_long)
    for spec in a.programmes:
        nom, _, exe = spec.rpartition("=")
        exe, _, arg = exe.partition(":")
        arg, _, entree = arg.partition(":") # programme ordinaire : ":-batch:.print pret" ecrit la ligne sur son entree
        nom = nom or os.path.basename(exe)
        exe = os.path.abspath(exe)
        if a.t:
            med, bas = temps(a, exe, arg if entree else "")
            print(f"temps_ms;{nom};mediane {med:.2f}"); print(f"temps_ms;{nom};decile {bas:.2f}")
        for n in [int(x) for x in a.n.split(",") if x]:
            for m, t in memoire(a, nom, exe, arg or ("" if entree else "attends"), n, entree).items():
                for c, v in sorted(t.items(), key=lambda x: -x[1]):
                    if v >= 0.5: print(";".join([m, nom, f"x{n}"] + list(c)) + f" {v:.0f}")
                print(f"{m};{nom};x{n} total {sum(t.values()):.0f}", file=sys.stderr)
        sys.stdout.flush()
main()
