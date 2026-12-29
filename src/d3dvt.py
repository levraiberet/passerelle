#!/usr/bin/env python3
# Ecrit d3dvt.h : pour chaque interface, ses methodes dans l'ordre de la table (noms et nombre d'arguments, lus dans les
# en-tetes du SDK Windows ; aucune ligne d'en-tete n'est reprise). python3 d3dvt.py "…/Windows Kits/10/Include/<v>" > d3dvt.h
import re, sys, glob
ITF = '''ID3D11Device ID3D11Device1 ID3D11DeviceContext ID3D11DeviceContext1 ID3D11Buffer ID3D11Texture1D ID3D11Texture2D ID3D11Texture3D
ID3D11ShaderResourceView ID3D11RenderTargetView ID3D11DepthStencilView ID3D11UnorderedAccessView ID3D11VertexShader
ID3D11InputLayout ID3D11SamplerState ID3D11BlendState ID3D11RasterizerState ID3D11DepthStencilState ID3D11Query ID3D10Blob
IDXGIFactory2 IDXGIAdapter1 IDXGIOutput IDXGIDevice1 IDXGISwapChain1 IDXGISurface1
IDirect3D9 IDirect3DDevice9 IDirect3DVertexBuffer9 IDirect3DIndexBuffer9 IDirect3DTexture9 IDirect3DCubeTexture9 IDirect3DSurface9
IDirect3DSwapChain9 IDirect3DVertexDeclaration9 IDirect3DVertexShader9 IDirect3DPixelShader9 IDirect3DStateBlock9 IDirect3DQuery9
ID3D10Device1 ID3D10Buffer ID3D10Texture1D ID3D10Texture2D ID3D10Texture3D ID3D10ShaderResourceView1 ID3D10RenderTargetView
ID3D10DepthStencilView ID3D10VertexShader ID3D10InputLayout ID3D10SamplerState ID3D10BlendState1 ID3D10RasterizerState
ID3D10DepthStencilState ID3D10Query'''.split()
src = ''
for f in ('um/d3d11.h', 'um/d3d11_1.h', 'um/d3dcommon.h', 'shared/dxgi.h', 'shared/dxgi1_2.h', 'shared/d3d9.h', 'um/d3d10.h', 'um/d3d10_1.h'):
    src += open(sys.argv[1] + '/' + f, encoding='utf-8', errors='replace').read()
src = re.sub(r'/\*.*?\*/', '', src, flags=re.S)
src = re.sub(r'//[^\n]*', '', src)
def sans_annotations(p):
    while True:
        n = re.sub(r'\b_[A-Za-z]+(?:_[A-Za-z]+)*_(?:\((?:[^()]|\([^()]*\))*\))?|\b(?:__in|__out|__inout|__in_opt|__out_opt|__deref_out|CONST)\b(?:\((?:[^()]|\([^()]*\))*\))?', ' ', p)
        if n == p:
            return p
        p = n
def methodes(nom):
    m = re.search(r'typedef struct %sVtbl\s*\{(.*?)\}\s*%sVtbl\s*;' % (nom, nom), src, re.S)
    if m:  # forme C produite par MIDL
        for x in re.finditer(r'\(\s*STDMETHODCALLTYPE\s*\*\s*(\w+)\s*\)\s*\((.*?)\)\s*;', m.group(1), re.S):
            p = sans_annotations(x.group(2))
            yield x.group(1), p.count(',') + 1
        return
    m = re.search(r'DECLARE_INTERFACE_\(\s*%s\s*,\s*\w+\s*\)\s*\{(.*?)\n\};' % nom, src, re.S)  # d3d9.h
    for x in re.finditer(r'STDMETHOD(?:_\(\s*[\w ]+\*?\s*,\s*(\w+)\)|\((\w+)\))\s*\((.*?)\)\s*PURE', m.group(1), re.S):
        p = sans_annotations(x.group(3)).replace('THIS_', '').strip()
        yield x.group(1) or x.group(2), 1 if p == 'THIS' else p.count(',') + 2
print('// Genere par d3dvt.py, ne pas modifier. V(interface, methode, nombre d\'arguments, this compris)')
for i in ITF:
    l = list(methodes(i))
    assert l, i
    print('#ifdef VT_%s' % i)
    for m, n in l:
        print('V(%s, %s, %d)' % (i, m, n))
    print('#endif')
