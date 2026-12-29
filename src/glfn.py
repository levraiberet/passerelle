#!/usr/bin/env python3
# Ecrit glfn.h (passe-plats OpenGL) et glcst.h (constantes) a partir des en-tetes de Khronos/Mesa :
# python3 glfn.py dossier/include > glfn.h
# F(retour, nom, (parametres), (arguments)) ; GLB : GL 1.x (exportees par opengl32), GLE : le reste (wglGetProcAddress).
import glob, os, re, sys
# ecrites a la main dans glwgl.c
MAIN = {'glFlush', 'glFinish', 'glViewport', 'glDebugMessageCallback', 'glDebugMessageCallbackARB', 'glDebugMessageCallbackKHR', 'glDebugMessageCallbackAMD'}
def protos(path, keep):
    src = re.sub(r'/\*.*?\*/', '', open(path, encoding='utf-8').read(), flags=re.S)
    section = ''
    for m in re.finditer(r'^#ifndef (GL_\w+)\s*$|^GLAPI\s+(.*?)\s*(?:GL)?APIENTRY\s+(gl\w+)\s*\((.*?)\)\s*;', src, re.M | re.S):
        if m.group(1):
            section = m.group(1)
            continue
        ret, name, params = ' '.join(m.group(2).split()), m.group(3), ' '.join(m.group(4).split())
        if name in MAIN or not keep(section):
            continue
        if re.search(r'GLvdpau|_cl_|GLeglClient|GLVULKAN|struct ', params + ret):
            continue
        if params in ('void', ''):
            yield ret, name, 'void', ''
            continue
        ps, args = [], []
        for i, p in enumerate(params.split(',')):
            p = p.strip()
            x = re.match(r'^(.*?[\s\*])(\w+)\s*(\[[^\]]*\])?$', p)
            if x and x.group(2) not in ('const', 'void') and not x.group(2).startswith('GL'):
                t, n, a = x.group(1).strip(), x.group(2), x.group(3) or ''
            else:
                t, n, a = p, 'a%d' % i, ''
            ps.append('%s %s%s' % (t, n, a))
            args.append(n)
        yield ret, name, ', '.join(ps), ', '.join(args)
inc = sys.argv[1]
here = os.path.dirname(os.path.abspath(__file__))
# glcst.h : seulement les constantes GL_ citees par nos sources
used = set()
for f in glob.glob(here + '/gl*.[ch]') + glob.glob(here + '/d3d*.[ch]'):
    if not f.endswith(('glfn.h', 'glcst.h')):
        used |= set(re.findall(r'\bGL_[A-Z0-9_]+\b', open(f, encoding='utf-8').read()))
vals = {}
for f in ('GL/gl.h', 'GL/glext.h', 'GL/glcorearb.h'):
    for n, v in re.findall(r'^#define\s+(GL_\w+)\s+(0x[0-9A-Fa-f]+\w*|\d+)\b', open('%s/%s' % (inc, f), encoding='utf-8').read(), re.M):
        vals.setdefault(n, v)
with open(here + '/glcst.h', 'w', newline='\n') as o:
    o.write('// Genere par glfn.py, ne pas modifier.\n')
    for n in sorted(used):
        if n in vals:
            o.write('#define %s %s\n' % (n, vals[n]))
seen = set()
print('// Genere par glfn.py, ne pas modifier.')
for macro, file, keep in (('GLB', 'GL/gl.h', lambda s: True), ('GLE', 'GL/glext.h', lambda s: re.match(r'GL_(VERSION|ARB|EXT|KHR)_', s))):
    for ret, name, ps, args in protos('%s/%s' % (inc, file), keep):
        if name not in seen:
            seen.add(name)
            print('%s(%s, %s, (%s), (%s))' % (macro, ret, name, ps, args))
