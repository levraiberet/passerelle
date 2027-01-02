#!/usr/bin/env python3
# Classe les fonctions Windows absentes de la passerelle par nombre de programmes qui les demandent.
# Lit seulement les tables d'imports (en-tetes et repertoire des imports) ; n'execute rien, ne copie rien.
# Usage : python3 -I manques.py <offertes64> <offertes32> <dossier ou fichier>... [--outils liste.exe,...] [--min N] [--dll]
#   <offertes64>, <offertes32> : sorties de « passerelle --table » et « passerelle32 --table » (l'adresse est ignoree)
# Un « programme » est un sous-dossier direct d'un dossier donne (ou un fichier .exe pose a sa racine) : la sortie
# ne contient que des noms de fonctions, de DLL de Windows et des nombres, jamais le nom d'un programme.
import os, struct, sys, collections

def imports(chemin):
    """(bits, [(dll, nom ou '#ordinal')]) ; None si ce n'est pas un programme PE natif x86."""
    with open(chemin, "rb") as f:
        def lire(pos, n):
            f.seek(pos)
            b = f.read(n)
            if len(b) != n:
                raise ValueError
            return b
        if lire(0, 2) != b"MZ":
            return None
        pe = struct.unpack("<I", lire(0x3c, 4))[0]
        if lire(pe, 4) != b"PE\0\0":
            return None
        machine, nsec, optsz = struct.unpack("<HH12xH", lire(pe + 4, 18))
        opt = lire(pe + 24, optsz)
        magic = struct.unpack_from("<H", opt)[0]
        if machine not in (0x14c, 0x8664) or magic not in (0x10b, 0x20b):
            return None
        od = 96 if magic == 0x10b else 112
        ndir = struct.unpack_from("<I", opt, od - 4)[0]
        if ndir > 14 and len(opt) >= od + 15 * 8 and struct.unpack_from("<I", opt, od + 14 * 8)[0]:
            return None  # .NET : un autre chemin dans la passerelle
        secs = []
        for i in range(min(nsec, 96)):
            vs, va, rs, rp = struct.unpack("<IIII", lire(pe + 24 + optsz + 40 * i + 8, 16))
            secs.append((va, max(vs, rs), rp, rs))
        def pos(rva):
            for va, vs, rp, rs in secs:
                if va <= rva < va + vs and rva - va < rs:
                    return rp + rva - va
            raise ValueError
        def chaine(rva):
            f.seek(pos(rva))
            b = f.read(256)
            return b[:b.index(0)].decode("ascii")
        res = []
        taille = 4 if magic == 0x10b else 8
        if ndir > 1:
            d = struct.unpack_from("<I", opt, od + 8)[0]
            for n in range(512 if d else 0):
                oft, nom, ft = struct.unpack("<I8xII", lire(pos(d + 20 * n), 20))
                if not nom or not ft:
                    break
                dll = chaine(nom).lower()
                t = oft or ft
                for i in range(16384):
                    v = int.from_bytes(lire(pos(t + i * taille), taille), "little")
                    if not v:
                        break
                    res.append((dll, "#%d" % (v & 0xffff) if v >> (taille * 8 - 1) else chaine(v + 2)))
        return (32 if magic == 0x10b else 64), res

def programmes(racines, outils):
    """Liste de listes de fichiers : un element par programme."""
    for r in racines:
        if os.path.isfile(r):
            yield [r]
            continue
        entrees = sorted(os.scandir(r), key=lambda e: e.name.lower())
        if outils:  # dossier d'outils (System32) : chaque outil cite est un programme
            for e in entrees:
                if e.is_file() and e.name.lower() in outils:
                    yield [e.path]
            continue
        for e in entrees:
            if e.is_dir(follow_symlinks=False):
                yield [os.path.join(d, n) for d, _, ns in os.walk(e.path) for n in ns if n.lower().endswith((".exe", ".dll"))]
            elif e.name.lower().endswith(".exe"):
                yield [e.path]

def main():
    a = sys.argv[1:]
    outils, mini, par_dll = set(), 2, False
    if "--outils" in a:
        i = a.index("--outils"); outils = set(a[i + 1].lower().split(",")); del a[i:i + 2]
    if "--min" in a:
        i = a.index("--min"); mini = int(a[i + 1]); del a[i:i + 2]
    if "--dll" in a:
        a.remove("--dll"); par_dll = True
    offertes = {b: {l.split()[0] for l in open(f, encoding="ascii") if l.strip()} for b, f in ((64, a[0]), (32, a[1]))}
    systeme = os.path.join(os.environ.get("SystemRoot", r"C:\Windows"), "System32")
    dll_windows = {n.lower() for n in os.listdir(systeme) if n.lower().endswith((".dll", ".drv"))} if os.path.isdir(systeme) else set()
    dll_windows.add("comctl32.dll")
    demandes, dll_de = collections.Counter(), {}
    nprog = nfich = ncomplets = 0
    for fichiers in programmes(a[2:], outils):
        livrees = {os.path.basename(f).lower() for f in fichiers}
        manque, lu, demande = set(), False, False
        for f in fichiers:
            try:
                r = imports(f)
            except (OSError, ValueError, struct.error, UnicodeDecodeError):
                continue
            if not r:
                continue
            nfich += 1; lu = True
            for dll, nom in r[1]:
                # une DLL livree avec le programme est la sienne ; les autres sont a Windows si System32 les a
                if dll in livrees or not (dll.startswith(("api-ms-", "ext-ms-")) or dll in dll_windows):
                    continue
                if nom.startswith("#"):
                    nom = dll.rsplit(".", 1)[0] + nom
                demande = True
                if nom not in offertes[r[0]]:
                    manque.add(nom)
                    if not dll.startswith(("api-ms-", "ext-ms-")):
                        dll_de[nom] = dll.rsplit(".", 1)[0]
                    else:
                        dll_de.setdefault(nom, "api-ms")
        if lu and demande:
            nprog += 1; ncomplets += not manque
            demandes.update(manque)
    print("# %d programmes, %d fichiers lus, %d sans aucune absente, %d fonctions absentes distinctes" % (nprog, nfich, ncomplets, len(demandes)))
    if par_dll:
        d = collections.defaultdict(lambda: [0, 0])
        for nom, n in demandes.items():
            d[dll_de[nom]][0] += 1; d[dll_de[nom]][1] += n
        for k, (f, n) in sorted(d.items(), key=lambda x: -x[1][1]):
            print("%-24s %5d fonctions %6d demandes" % (k, f, n))
        return
    for nom, n in sorted(demandes.items(), key=lambda x: (-x[1], dll_de[x[0]], x[0])):
        if n >= mini:
            print("%4d %s %s" % (n, dll_de[nom], nom))

main()
