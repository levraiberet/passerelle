#!/usr/bin/env python3
# Ecrit d2dvt.h : pour chaque interface Direct2D/DirectWrite, ses methodes dans l'ordre de la table (heritees comprises)
# et le nombre de cases de pile de 4 octets apres « this » (pour les talons stdcall). Lit les en-tetes du SDK Windows,
# n'en reprend aucune ligne. python3 d2dvt.py "…/Windows Kits/10/Include/<v>" > d2dvt.h
import re, sys
ITF = '''ID2D1Factory1 ID2D1HwndRenderTarget ID2D1DCRenderTarget ID2D1BitmapRenderTarget ID2D1Bitmap1 ID2D1SolidColorBrush ID2D1LinearGradientBrush
ID2D1RadialGradientBrush ID2D1BitmapBrush1 ID2D1GradientStopCollection1 ID2D1StrokeStyle ID2D1RectangleGeometry ID2D1RoundedRectangleGeometry ID2D1EllipseGeometry
ID2D1PathGeometry ID2D1TransformedGeometry ID2D1GeometryGroup ID2D1GeometrySink ID2D1Layer ID2D1DrawingStateBlock ID2D1Device ID2D1DeviceContext ID2D1Image ID2D1Effect IDWriteFactory IDWriteTextFormat IDWriteTextLayout
IDWriteFontCollection IDWriteFontFamily IDWriteFont IDWriteFontFace IDWriteLocalizedStrings IDWriteInlineObject IDWriteRenderingParams IDWriteTypography IDWriteGdiInterop'''.split()
src = ''
for f in ('um/d2d1.h', 'um/d2d1_1.h', 'um/dwrite.h'):
    src += open(sys.argv[1] + '/' + f, encoding='utf-8', errors='replace').read()
src = re.sub(r'/\*.*?\*/', '', src, flags=re.S)
src = re.sub(r'//[^\n]*', '', src)
def nettoie(p): # retire annotations (_In_, _Out_writes_(n)... parentheses comprises) et const
    p = re.sub(r'"[^"]*"', '', p)
    while True:
        m = re.search(r'\b_[A-Za-z]+(?:_[A-Za-z]+)*_(?![A-Za-z0-9])|\b(?:CONST|const)\b', p)
        if not m:
            return p
        i = m.end()
        k = i + len(p[i:]) - len(p[i:].lstrip())
        if p[k:k + 1] == '(':
            i, prof = k + 1, 1
            while prof:
                prof += {'(': 1, ')': -1}.get(p[i], 0)
                i += 1
        p = p[:m.start()] + ' ' + p[i:]
# types passes ou rendus par valeur qui prennent deux cases, et ceux rendus par adresse cachee
DEUX = {'D2D1_POINT_2F', 'D2D1_SIZE_F', 'D2D1_SIZE_U', 'D2D1_POINT_2U', 'D2D_POINT_2F', 'D2D_SIZE_F', 'D2D_SIZE_U', 'D2D1_TAG', 'UINT64', 'DOUBLE', 'LONGLONG', 'DWRITE_TEXT_RANGE'}
RENDUS = {'D2D1_SIZE_F', 'D2D1_SIZE_U', 'D2D1_PIXEL_FORMAT', 'D2D1_COLOR_F', 'D2D_SIZE_F', 'D2D_SIZE_U', 'D2D1_POINT_2F', 'D2D_POINT_2F'}
decl = {}
for m in re.finditer(r'\binterface\s+(?:DX_DECLARE_INTERFACE|DWRITE_DECLARE_INTERFACE|DECLSPEC_UUID)\s*\([^)]*\)\s*(?:DECLSPEC_NOVTABLE\s+)?(\w+)\s*:\s*public\s+(\w+)\s*\{(.*?)\n\};', src, re.S):
    nom, base, corps = m.groups()
    l = []
    for x in re.finditer(r'STDMETHOD(?:_\(\s*([\w ]+?\*?)\s*,\s*(\w+)\s*\)|\(\s*(\w+)\s*\))\s*\(', corps):
        ret, m1, m2 = x.groups()
        i, prof = x.end(), 1
        while prof:  # parametres, parentheses des annotations comprises
            prof += {'(': 1, ')': -1}.get(corps[i], 0)
            i += 1
        if not re.match(r'\s*(?:CONST\s*)?PURE', corps[i:]):
            continue
        params = corps[x.end():i - 1]
        n = 1 if (ret or '').strip() in RENDUS else 0
        p = nettoie(params).strip()
        if p and p != 'void':
            for a in p.split(','):
                mots = a.split()
                n += 1 if '*' in a or '&' in a or '[' in a else 2 if mots and mots[0] in DEUX else 1
        l.append((m1 or m2, n))
    decl[nom] = (base, l)
def methodes(nom):
    if nom == 'IUnknown':
        return [('QueryInterface', 2), ('AddRef', 0), ('Release', 0)]
    base, l = decl[nom]
    return methodes(base) + l
print('// Genere par d2dvt.py, ne pas modifier. V(interface, methode, cases de pile apres this)')
for i in ITF:
    print('#ifdef VT_%s' % i)
    vus = set()
    for m, n in methodes(i):
        while m in vus:
            m += '_'
        vus.add(m)
        print('V(%s, %s, %d)' % (i, m, n))
    print('#endif')
