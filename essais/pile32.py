#!/usr/bin/env python3
# Verifie que chaque fonction offerte en 32 bits retire de la pile ce que Windows attend (table ../pop32.h).
# Usage : python3 -I pile32.py <passerelle32 construite avec VARIANTE=sym> <pop32.h>
import re, subprocess, sys

binaire, table = sys.argv[1], sys.argv[2]
attendu = {m[1]: int(m[2]) for m in re.finditer(r'\{"([^"]+)",(\d+)\},', open(table).read())}
fonctions, debut = {}, None
for l in subprocess.run(["objdump", "-d", "--no-show-raw-insn", binaire], capture_output=True, text=True).stdout.splitlines():
    if m := re.match(r"^([0-9a-f]+) <.*>:$", l):
        debut = int(m[1], 16)
        fonctions[debut] = set()
    elif debut is not None and (m := re.match(r"^\s*[0-9a-f]+:\s+ret\b\s*(?:\$0x([0-9a-f]+))?", l)):
        fonctions[debut].add(int(m[1], 16) if m[1] else 0)
faux, inconnus, n = [], [], 0
for l in subprocess.run([binaire, "--table"], capture_output=True, text=True).stdout.splitlines():
    nom, adresse = l.split()
    if "#" in nom:
        continue
    rets = fonctions.get(int(adresse, 16))
    if rets is None:  # donnee exportee (_iob, _fmode...)
        continue
    n += 1
    if nom not in attendu:  # fonctions C propres a ucrt : cdecl
        inconnus.append(nom)
        if rets and rets != {0} and "LongPtr" not in nom:
            faux.append((nom, 0, sorted(rets)))
    elif rets and rets != {attendu[nom]}:
        faux.append((nom, attendu[nom], sorted(rets)))
for nom, a, r in sorted(faux):
    print(f"FAUX {nom} : attendu {a}, compile {r}")
print(f"{n} fonctions, {len(faux)} fausses, {len(inconnus)} absentes de la table : {' '.join(sorted(inconnus))}")
sys.exit(bool(faux))
