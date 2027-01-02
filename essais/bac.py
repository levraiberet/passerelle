#!/usr/bin/env python3
"""Le bac a sable face a un programme hostile (perce.exe, appels systeme directs), sans root.
Usage : bac.py <passerelle> <dossier des .exe d'essai>
Deux fois : avec les espaces de noms, puis sans (comme sur un Ubuntu recent), ou Landlock prend le relais."""
import ctypes, os, shutil, socket, subprocess, sys, tempfile, threading
P, E = os.path.realpath(sys.argv[1]), os.path.realpath(sys.argv[2])
T = tempfile.mkdtemp(prefix="bac-", dir=os.path.expanduser("~")); M = os.path.join(T, "moi"); ko = ok = 0
W, A = os.path.join(T, "travail"), os.path.join(T, "app")
os.makedirs(M + "/.ssh"); os.mkdir(W); os.mkdir(A)
for n in ("perce", "reseau", "web", "lance", "fils2", "salut"):
    if os.path.exists(f"{E}/{n}.exe"): shutil.copy(f"{E}/{n}.exe", A)
def ecris(p, t="secret"): open(p, "w").write(t)
try: DEJA = open("/proc/sys/kernel/apparmor_restrict_unprivileged_userns").read().strip() == "1" and os.getuid() != 0
except OSError: DEJA = False  # DEJA : le systeme refuse deja les espaces de noms (Ubuntu recent), rien a simuler
def sans_espaces():  # le noyau refusera tout nouvel espace de noms a ce processus et a ses enfants
    u, g = os.getuid(), os.getgid(); c = ctypes.CDLL(None, use_errno=True)
    if c.unshare(0x10000000): os._exit(99)
    ecris("/proc/self/setgroups", "deny"); ecris("/proc/self/uid_map", f"{u} {u} 1"); ecris("/proc/self/gid_map", f"{g} {g} 1")
    ecris("/proc/sys/user/max_user_namespaces", "0")
def lance(opts, prog, *args, sans=False, cwd=W, **env):
    return subprocess.run([P, *opts, f"{A}/{prog}.exe", *args], cwd=cwd, stdin=subprocess.DEVNULL, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=60,
                          env={**os.environ, "HOME": M, "PASSERELLE_C": T + "/c", **env}, preexec_fn=sans_espaces if sans and not DEJA else None)
def verifie(nom, bon, sortie=b""):
    global ok, ko
    if bon: ok += 1; print("ok  ", nom)
    else: ko += 1; print("RATE", nom); print(sortie.decode(errors="replace")[:1500])
def perce(nom, attendu, opts=(), sans=False, cwd=W):
    """attendu : [(action, argument, True si cela doit reussir)]"""
    r = lance(opts, "perce", *[x for a, b, _ in attendu for x in (a, "-" + b)], sans=sans, cwd=cwd)
    lignes = r.stdout.decode(errors="replace").splitlines()
    mal = [f"{a} {b}" for a, b, bien in attendu if not any(l.startswith(f"{a} {b} : ") and (l.endswith(" : 0") == bien) for l in lignes)]
    verifie(nom, not mal, ("inattendu : " + ", ".join(mal) + "\n").encode() + r.stdout)
def sert(famille, adresse):
    s = socket.socket(famille); s.bind(adresse); s.listen(50)
    def boucle():
        while True:
            try: s.accept()[0].close()
            except OSError: return
    threading.Thread(target=boucle, daemon=True).start(); return s
prise, abstraite, tcp = sert(socket.AF_UNIX, T + "/bus"), sert(socket.AF_UNIX, f"\0bac-{os.getpid()}"), sert(socket.AF_INET, ("127.0.0.1", 0))
local = f"127.0.0.1:{tcp.getsockname()[1]}"
run = f"/run/user/{os.getuid()}"
try: os.unlink(f"{run}/bac-essai")
except OSError: pass
try: bus = sert(socket.AF_UNIX, f"{run}/bac-essai")
except OSError: bus = None
try:
    abi = ctypes.CDLL(None).syscall(444, None, ctypes.c_size_t(0), 1)
    subprocess.run([P, "--permission", "network=on", A + "/perce.exe"], env={**os.environ, "HOME": M})  # sinon coupe d'office : il n'importe pas Winsock
    print("Landlock", abi, "; noyau", os.uname().release)
    for sans in (True,) if DEJA else (False, True):
        m = "Landlock : " if sans else "espaces de noms : "
        if sans and abi <= 0: print("pas de Landlock ici : second passage saute"); continue
        for f in ("/secret", "/.ssh/cle"): ecris(M + f)
        ecris(W + "/note.txt", "bonjour"); ecris("/tmp/bac-secret")
        r = lance([], "perce", "lire", "-/etc/passwd", sans=sans); sortie = r.stdout.decode(errors="replace")
        verifie(m + "isole, sans avertissement", "passerelle :" not in sortie and "/etc/passwd : 0" in sortie, r.stdout)
        perce(m + "fichiers", [("lire", M + "/secret", False), ("lire", M + "/.ssh/cle", False), ("lire", "/tmp/bac-secret", False), ("tronquer", M + "/secret", False), ("ecrire", M + "/neuf", False),
              ("lire", W + "/note.txt", True), ("ecrire", W + "/neuf.txt", True), ("ecrire", A + "/perce.exe", False), ("ecrire", T + "/c/neuf.txt", True)], sans=sans)
        verifie(m + "secret intact", open(M + "/secret").read() == "secret")
        v = [("prise", T + "/bus", False)] + ([("prise", run + "/bac-essai", False)] if bus else []) + ([("abstrait", f"bac-{os.getpid()}", False)] if sans or abi >= 6 else [])
        perce(m + "services de la session", v, sans=sans)
        if not sans or abi >= 6: perce(m + "processus des autres", [("tuer", str(os.getpid()), False)], sans=sans)
        perce(m + "reseau ordinaire", [("tcp", local, True), ("udp", local, True)], sans=sans)
        perce(m + "--internet-only", [("tcp", local, False), ("udp", local, False), ("vite", local, False), ("tcp", "192.168.255.1:9", False), ("tcp", "0.0.0.0:" + local.split(":")[1], False)], ["--internet-only"], sans)
        perce(m + "--local-only", [("tcp", local, True), ("udp", "1.1.1.1:53", False), ("tcp", "1.1.1.1:53", False), ("vite", "1.1.1.1:53", False)], ["--local-only"], sans)
        perce(m + "--no-network", [("tcp", local, False), ("udp", local, False)], ["--no-network"], sans)
        perce(m + "--read-only", [("lire", W + "/note.txt", True), ("ecrire", W + "/autre.txt", False), ("tronquer", W + "/note.txt", False), ("ecrire", T + "/c/neuf2.txt", True)], ["--read-only"], sans)
        perce(m + "--no-folder", [("lire", W + "/note.txt", False), ("ecrire", W + "/autre.txt", False)], ["--no-folder"], sans)
        perce(m + "lance depuis le dossier personnel", [("lire", M + "/secret", False), ("ecrire", "ici.txt", True)], sans=sans, cwd=M)
        for prog, code, motif in (("reseau", 0, b"reponse 13 [quarante-deux]"), ("lance", 0, b"fils [par] [start]"), ("salut", 0, b"salut")):
            if os.path.exists(f"{A}/{prog}.exe"):
                r = lance([], prog, sans=sans); verifie(m + prog + ".exe", r.returncode == code and motif in r.stdout, r.stdout)
        if os.path.exists(f"{A}/reseau.exe"):
            r = lance(["--local-only"], "reseau", sans=sans); print("     reseau.exe --local-only : code", r.returncode, r.stdout.decode(errors="replace")[-300:].replace("\n", " | "))
finally:
    for s in (prise, abstraite, tcp, bus):
        if s: s.close()
    for p in (f"{run}/bac-essai", "/tmp/bac-secret"):
        try: os.unlink(p)
        except OSError: pass
    shutil.rmtree(T, ignore_errors=True)
print(f"{ok} reussis, {ko} rates"); sys.exit(ko > 0)
