#!/usr/bin/env python3
"""Compare signature.c a une implementation independante (Python) et a openssl. Usage : signature.py <dossier passerelle>"""
import hashlib, os, random, subprocess, sys, tempfile
src = sys.argv[1]; T = tempfile.mkdtemp(); exe = T + "/s"
subprocess.check_call(["gcc", "-O2", "-Wall", "-Wextra", "-fsanitize=address,undefined", "-fno-sanitize-recover", "-DESSAI", "-o", exe, src + "/signature.c"])
p = 2**256 - 2**224 + 2**192 + 2**96 - 1; n = 0xffffffff00000000ffffffffffffffffbce6faada7179e84f3b9cac2fc632551
b = 0x5ac635d8aa3a93e7b3ebbd55769886bc651d06b0cc53b0f63bce3c3e27d2604b
G = (0x6b17d1f2e12c4247f8bce6e563a440f277037d812deb33a0f4a13945d898c296, 0x4fe342e2fe1a7f9b8ee7eb4a7c0f9e162bce33576b315ececbb6406837bf51f5)
def add(A, B):
    if not A: return B
    if not B: return A
    if A[0] == B[0]:
        if (A[1] + B[1]) % p == 0: return None
        l = (3 * A[0]**2 - 3) * pow(2 * A[1], -1, p)
    else: l = (B[1] - A[1]) * pow(B[0] - A[0], -1, p)
    x = (l * l - A[0] - B[0]) % p
    return x, (l * (A[0] - x) - A[1]) % p
def mul(k, A):
    R = None
    while k:
        if k & 1: R = add(R, A)
        A = add(A, A); k >>= 1
    return R
def verif(Q, h, r, s):
    if Q[0] >= p or Q[1] >= p or (Q[1]**2 - Q[0]**3 + 3 * Q[0] - b) % p: return "cle"
    if not (0 < r < n and 0 < s < n): return "non"
    w = pow(s, -1, n); R = add(mul(h * w % n, G), mul(r * w % n, Q))
    return "oui" if R and R[0] % n == r else "non"
def signe(d, h, k):
    r = mul(k, G)[0] % n; return r, pow(k, -1, n) * (h + r * d) % n
cas = []
R = random.Random(1)
def ajoute(Q, h, r, s, attendu=None):
    v = verif(Q, h, r, s); assert attendu in (None, v), (attendu, v)
    cas.append(("%064x%064x %064x %064x%064x" % (Q[0], Q[1], h, r, s), v))
for _ in range(300):
    d, k, h = R.randrange(1, n), R.randrange(1, n), R.getrandbits(256); Q = mul(d, G); r, s = signe(d, h, k)
    ajoute(Q, h, r, s, "oui"); ajoute(Q, h, r, n - s, "oui")
    ajoute(Q, h ^ 1 << R.randrange(256), r, s); ajoute(Q, h, r ^ 1 << R.randrange(256), s); ajoute(Q, h, r, s ^ 1 << R.randrange(256)); ajoute((Q[0], Q[1] ^ 1 << R.randrange(256)), h, r, s)
# bords : petits scalaires (sommes de points egaux, opposes, infini), 0, n, p, empreintes extremes
for d in (1, 2, 3, n - 1, n - 2):
    Q = mul(d, G)
    for h in (0, 1, 2, n - 1, n, n + 1, 2**256 - 1):
        for k in (1, 2, 3, n - 1): r, s = signe(d, h, k); ajoute(Q, h, r, s)
        for r in (0, 1, G[0] % n, n - 1, n, n + 1, 2**256 - 1):
            for s in (0, 1, 2, n - 1, n, 2**256 - 1): ajoute(Q, h, r, s)
        r = G[0] % n; ajoute(Q, -r * d % n, r, 5, "non")  # u1 G + u2 Q = infini
ajoute((0, 0), 1, 1, 1, "cle"); ajoute((p, 0), 1, 1, 1, "cle"); ajoute((G[0], p - G[1]), 5, *signe(n - 1, 5, 77), "oui")
# x du point entre n et p : r doit etre compare apres reduction
x = n
while True:
    y = pow((x**3 - 3 * x + b) % p, (p + 1) // 4, p)
    if (y * y - x**3 + 3 * x - b) % p == 0: break
    x += 1
A = (x, y); r = x - n  # R = A impose : Q = r^-1 (s A - h G)
if r:
    s, h = 12345, 678; m = mul(h, G); Q = mul(pow(r, -1, n), add(mul(s, A), (m[0], p - m[1]))); ajoute(Q, h, r, s, "oui")
# openssl
for i in range(20):
    k, m, sg = T + "/k", T + "/m", T + "/g"; open(m, "wb").write(os.urandom(50 + i))
    subprocess.check_call(["openssl", "ecparam", "-name", "prime256v1", "-genkey", "-noout", "-out", k]); subprocess.check_call(["openssl", "dgst", "-sha256", "-sign", k, "-out", sg, m])
    q = subprocess.run(["openssl", "ec", "-in", k, "-pubout", "-outform", "DER"], capture_output=True).stdout[-64:]
    D = open(sg, "rb").read(); lr = D[3]; r = int.from_bytes(D[4:4 + lr], "big"); s = int.from_bytes(D[6 + lr:], "big")
    ajoute((int.from_bytes(q[:32], "big"), int.from_bytes(q[32:], "big")), int(hashlib.sha256(open(m, "rb").read()).hexdigest(), 16), r, s, "oui")
o = subprocess.run([exe], input="\n".join(c for c, _ in cas), capture_output=True, text=True); lu = o.stdout.split()
ko = [(c, v, l) for (c, v), l in zip(cas, lu) if v != l]
print(o.stderr[:800], f"{len(cas)} cas ({sum(v == 'oui' for _, v in cas)} bons), {len(ko)} faux"); [print(k) for k in ko[:5]]
sys.exit(bool(ko) or len(lu) != len(cas))
