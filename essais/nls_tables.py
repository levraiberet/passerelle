# Fabrique ../nlstab.h : decompositions et classes Unicode (module unicodedata de Python), pages de codes (codecs de
# Python) et reglages des langues releves sur Windows (sortie de langue.c). Usage : python -I nls_tables.py langue64.attendu
import sys, os, re, unicodedata as u
out = ['// Fabrique par essais/nls_tables.py (Unicode %s) : ne pas modifier a la main.' % u.unidata_version]
dec, pool = [], []
for c in range(0x80, 0x30000):
    if 0xAC00 <= c <= 0xD7A3 or 0xD800 <= c <= 0xDFFF:
        continue
    d = u.decomposition(chr(c))
    if not d:
        continue
    p = d.split()
    compat = p[0].startswith('<')
    s = ''.join(chr(int(x, 16)) for x in (p[1:] if compat else p))
    comp = not compat and len(s) == 2 and u.normalize('NFC', s) == chr(c)
    b = s.encode('utf-16-le')
    w = [b[i] | b[i + 1] << 8 for i in range(0, len(b), 2)]
    dec.append((c, len(pool), len(w), (1 if compat else 0) | (2 if comp else 0)))
    pool += w
out.append('static const struct { uint32_t c; uint16_t at; uint8_t n, f; } udec[] = {%s};' % ','.join('{0x%x,%d,%d,%d}' % e for e in dec))
out.append('static const uint16_t upool[] = {%s};' % ','.join('0x%x' % x for x in pool))
r = []
for c in range(0x30000):
    k = u.combining(chr(c))
    mn = u.category(chr(c)) in ('Mn', 'Me')
    if not k and not mn:
        continue
    if r and r[-1][1] == c - 1 and r[-1][2] == k:
        r[-1][1] = c
    else:
        r.append([c, c, k])
out.append('static const struct { uint32_t a, b; uint8_t k; } ucc[] = {%s}; // marques : classe de combinaison' % ','.join('{0x%x,0x%x,%d}' % tuple(e) for e in r))
pages = [437, 850, 852, 855, 857, 858, 860, 861, 862, 863, 865, 866, 869, 874, 1250, 1251, 1252, 1253, 1254, 1255, 1256, 1257, 1258, 10000, 20866, 28591, 28592, 28595, 28597, 28599, 28605]
names = {10000: 'mac_roman', 20866: 'koi8_r', 28591: 'latin_1', 28592: 'iso8859_2', 28595: 'iso8859_5', 28597: 'iso8859_7', 28599: 'iso8859_9', 28605: 'iso8859_15'}
tabs = []
for p in pages:
    t = []
    for b in range(128, 256):
        if sys.platform == 'win32':  # les octets sans caractere different d'un systeme a l'autre : on suit Windows
            import ctypes
            w = ctypes.create_unicode_buffer(4)
            if ctypes.windll.kernel32.MultiByteToWideChar(p, 0, bytes([b]), 1, w, 4) == 1:
                t.append(ord(w.value[0]))
                continue
        try:
            t.append(ord(bytes([b]).decode(names.get(p, 'cp%d' % p))))
        except UnicodeDecodeError:
            t.append(b)
    tabs.append('{%d,{%s}}' % (p, ','.join('0x%x' % x for x in t)))
out.append('static const struct { unsigned cp; uint16_t h[128]; } upages[] = {%s};' % ','.join(tabs))
# reglages des langues : blocs « === nom » de la sortie de Windows ; jours et mois viennent de langue.c
blocs, cur = {}, None
for line in open(sys.argv[1], encoding='ascii').read().split('\n'):
    line = line.rstrip('\r')
    if line.startswith('=== '):
        cur = blocs.setdefault(line[4:], {})
    m = re.match(r'info ([0-9A-F]+) = (\d+) (.*)$', line)
    if m and cur is not None:
        cur[int(m.group(1), 16)] = re.sub(r'\{([0-9A-F]{4})\}', lambda x: chr(int(x.group(1), 16)), m.group(3)) if int(m.group(2)) > 0 else ''
def c_str(s):
    r = ''.join(ch if 32 <= ord(ch) < 127 and ch not in '"\\' else ''.join('\\%03o' % x for x in ch.encode('utf-8')) for ch in s)
    return '"%s"' % r
keys = sorted(k for k in blocs['fr-FR'] if not 0x2a <= k <= 0x4f and k != 0x58)
order = ['fr-FR', 'en-US', 'en-GB', 'de-DE', 'es-ES', 'it-IT', '']
out.append('#define NLOC %d' % len(order))
out.append('static const struct { uint16_t type; const char *v[NLOC]; } uinfo[] = {%s};' % ',\n'.join('{0x%x,{%s}}' % (k, ','.join(c_str(blocs[n][k]) for n in order)) for k in keys))
open(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'nlstab.h'), 'w', newline='\n').write('\n'.join(out) + '\n')
