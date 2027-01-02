#!/usr/bin/env python3
# Ecrit gl32_gen.h a partir de glfn.h : les talons 32 bits (gl32_client.c) et le decodage 64 bits (gl32_serveur.c)
# de chaque fonction OpenGL. « python3 gl32.py » ; « python3 gl32.py liste » montre les fonctions non relayees.
import os, re, sys
here = os.path.dirname(os.path.abspath(__file__))

fns = [('void', 'glFlush', []), ('void', 'glFinish', []),
       ('void', 'glViewport', [('GLint', 'x'), ('GLint', 'y'), ('GLsizei', 'w'), ('GLsizei', 'h')])]
for l in open(here + '/glfn.h', encoding='utf-8').read().splitlines():
    m = re.match(r'GL[BE]\((.*?), (gl\w+), \((.*)\), \((.*)\)\)$', l)
    if not m:
        continue
    ret, name, ps, _ = m.groups()
    params = []
    if ps != 'void':
        for p in ps.split(', '):
            x = re.match(r'^(.*?)\s*\b(\w+)(\[[^\]]*\])?$', p)
            t, n = x.group(1), x.group(2)
            if x.group(3):
                t += ' *'
            params.append((t.strip(), n))
    fns.append((ret, name, params))

WIDE = {'GLintptr', 'GLsizeiptr', 'GLintptrARB', 'GLsizeiptrARB'}  # taille d'un pointeur : 64 bits sur le fil
def scalar(t):
    return '*' not in t and t not in ('GLsync',) and 'PROC' not in t
def elem(t):  # type pointe
    return t.replace('const', '').replace('*', '').strip()
def is_in(t):
    return t.startswith('const') or ' const' in t

# --- regles : nom -> {parametre : (genre, longueur en octets)} ------------------------------------
# genres : 'in', 'io' (aller et retour), 'out' (retour seul), 'off' (toujours un decalage dans un tampon)
# La longueur est une expression C evaluee par le client ; DEC(expr) : decalage quand un tampon est lie.
VEC = re.compile(r'^gl(Vertex|Normal|Color|SecondaryColor|TexCoord|MultiTexCoord|RasterPos|WindowPos|EvalCoord|FogCoord|Index|EdgeFlag|VertexAttrib|VertexAttribI|VertexAttribL)(P?)([1234]?)(N?)(b|s|i|f|d|ub|us|ui|h|i64|ui64)?v(ARB|EXT|NV)?$')
UNI = re.compile(r'^gl(Program)?Uniform([1234])(f|i|ui|d|i64|ui64)v(ARB|EXT)?$')
MAT = re.compile(r'^gl(Program)?UniformMatrix([234])(x([234]))?[fd]v(ARB|EXT)?$')
PNAME = re.compile(r'^gl(Get)?(Light|LightModel|Material|Fog|TexEnv|TexGen|TexParameter|SamplerParameter|TextureParameter|PointParameter|TexLevelParameter|TextureLevelParameter|ColorTableParameter|ConvolutionParameter)(I?)(i|f|d|ui|x)v(ARB|EXT)?$')
GETV = re.compile(r'^glGet(Booleanv|Integerv|Floatv|Doublev|Integer64v|Booleani_v|Integeri_v|Integer64i_v|Floati_v|Doublei_v)(ARB|EXT)?$')
# requetes « objet, pname, reponse »
GETOBJ = re.compile(r'^glGet(Shader|Program|Query|QueryObject|QueryIndexed|Buffer|NamedBuffer|Framebuffer|NamedFramebuffer|Renderbuffer|NamedRenderbuffer|FramebufferAttachment|NamedFramebufferAttachment|ProgramPipeline|ProgramStage|ActiveUniformBlock|ActiveAtomicCounterBuffer|ActiveSubroutineUniform|ProgramInterface|VertexArray|VertexArrayIndexed|VertexArrayIndexed64|TransformFeedback|TransformFeedbacki|TransformFeedbacki64|ObjectParameter|UniformSubroutine|VertexAttrib|VertexAttribI|VertexAttribL|HistogramParameter|MinmaxParameter)(Parameter)?(iv|i64v|ui64v|uiv|fv|dv|_v|64iv)(ARB|EXT)?$')
def base(n):
    return re.sub(r'(ARB|EXT)$', '', n)
def rules(ret, name, params):
    p = dict((n, t) for t, n in params)
    ptr = [(t, n) for t, n in params if not scalar(t) and t != 'GLsync']
    b = base(name)
    r = {}
    def one(n, kind, ex):
        r[n] = (kind, ex)
    def all_(ex, kind=None):
        for t, n in ptr:
            r[n] = (kind or ('in' if is_in(t) else 'io'), ex % {'n': n})
    m = VEC.match(name)
    if m:
        k = 1 if m.group(2) else int(m.group(3) or 1)
        all_('%d * sizeof *%%(n)s' % k)
        return r
    m = UNI.match(name)
    if m:
        all_('(size_t)count * %s * sizeof *%%(n)s' % m.group(2))
        return r
    m = MAT.match(name)
    if m:
        all_('(size_t)count * %d * sizeof *%%(n)s' % (int(m.group(2)) * int(m.group(4) or m.group(2))))
        return r
    if PNAME.match(name) or (GETOBJ.match(name) and 'pname' in p):
        all_('n_pname(pname) * sizeof *%(n)s')
        return r
    if GETV.match(name):
        k = 'pname' if 'pname' in p else 'target'
        all_('n_get(%s) * sizeof *%%(n)s' % k)
        return r
    if re.match(r'gl(Mult|Load)(Transpose)?Matrix[fd]', name):
        all_('16 * sizeof *%(n)s')
        return r
    if re.match(r'glRect[dfis]v', name):
        all_('2 * sizeof *%(n)s')
        return r
    if b in ('glClipPlane', 'glGetClipPlane', 'glViewportIndexedfv', 'glScissorIndexedv') or re.match(r'glProgram(Env|Local)Parameter4[fd]v|glGetProgram(Env|Local)Parameter[fd]v', name):
        all_('4 * sizeof *%(n)s')
        return r
    if b in ('glViewportArrayv', 'glScissorArrayv'):
        all_('(size_t)count * 4 * sizeof *%(n)s')
        return r
    if b in ('glDepthRangeArrayv',):
        all_('(size_t)count * 2 * sizeof *%(n)s')
        return r
    # n noms d'objets
    if re.match(r'gl(Delete|Gen|Create)', name) and len(ptr) == 1 and ret == 'void' and ('n' in p or b in ('glGenSamplers', 'glDeleteSamplers')):
        all_('(size_t)%s * sizeof *%%(n)s' % ('n' if 'n' in p else 'count'))
        return r
    if b == 'glGetSynciv':
        one('length', 'io', '4'); one('values', 'io', '(size_t)count * 4')
        return r
    if b in ('glPrioritizeTextures', 'glAreTexturesResident'):
        all_('(size_t)n * sizeof *%(n)s')
        return r
    for fn, cnt in (('glDrawBuffers', 'n'), ('glNamedFramebufferDrawBuffers', 'n'), ('glBindBuffersBase', 'count'), ('glBindTextures', 'count'),
                    ('glBindSamplers', 'count'), ('glBindImageTextures', 'count'), ('glInvalidateFramebuffer', 'numAttachments'),
                    ('glInvalidateSubFramebuffer', 'numAttachments'), ('glInvalidateNamedFramebufferData', 'numAttachments'),
                    ('glInvalidateNamedFramebufferSubData', 'numAttachments'), ('glUniformSubroutinesuiv', 'count'),
                    ('glDebugMessageControl', 'count'), ('glMultiDrawArrays', 'drawcount'), ('glMultiDrawArrays', 'primcount')):
        if b == fn and cnt in p:
            all_('(size_t)%s * sizeof *%%(n)s' % cnt)
            return r
    if re.match(r'glClear(NamedFramebuffer)?(Buffer)?(Named)?.*(iv|uiv|fv)$', name) and 'drawbuffer' in p:
        all_('(buffer == GL_COLOR ? 4 : 1) * sizeof *%(n)s')
        return r
    if b == 'glCallLists':
        all_('(size_t)n * n_liste(type)')
        return r
    if b in ('glPixelMapfv', 'glPixelMapuiv', 'glPixelMapusv'):
        all_('(size_t)mapsize * sizeof *%(n)s')
        return r
    if b in ('glMap1f', 'glMap1d'):
        all_('(size_t)((order - 1) * stride + n_map(target)) * sizeof *%(n)s')
        return r
    if b in ('glMap2f', 'glMap2d'):
        all_('(size_t)((uorder - 1) * ustride + (vorder - 1) * vstride + n_map(target)) * sizeof *%(n)s')
        return r
    if b == 'glGetShaderPrecisionFormat':
        one('range', 'io', '8'); one('precision', 'io', '4')
        return r
    if b == 'glGetMultisamplefv':
        all_('8')
        return r
    if b == 'glPatchParameterfv':
        all_('(pname == 0x8E74 ? 4 : 2) * sizeof(float)')
        return r
    if b in ('glGetInternalformativ', 'glGetInternalformati64v'):
        all_('(size_t)count * sizeof *%(n)s')
        return r
    # pixels
    img = None
    mm = re.match(r'gl(Tex|Texture)(Sub)?Image([123])D$', b)
    if mm or b == 'glDrawPixels':
        d = int(mm.group(3)) if mm else 2
        dims = ['width', 'height' if d > 1 else '1', 'depth' if d > 2 else '1']
        all_('DEC_U(img_len(&C->unpack, %s, %s, %s, format, type, %d))' % (dims[0], dims[1], dims[2], d > 2), 'in')
        return r
    if b in ('glBitmap',):
        all_('DEC_U(img_len(&C->unpack, width, height, 1, GL_COLOR_INDEX, GL_BITMAP, 0))')
        return r
    if b == 'glPolygonStipple':
        all_('DEC_U(img_len(&C->unpack, 32, 32, 1, GL_COLOR_INDEX, GL_BITMAP, 0))')
        return r
    if b == 'glGetPolygonStipple':
        all_('DEC_P(img_len(&C->pack, 32, 32, 1, GL_COLOR_INDEX, GL_BITMAP, 0))', 'io')
        return r
    if re.match(r'glCompressed(Tex|Texture)(Sub)?Image', b):
        all_('DEC_U((size_t)imageSize)')
        return r
    if b == 'glReadPixels':
        all_('DEC_P(img_len(&C->pack, width, height, 1, format, type, 0))', 'pack')
        return r
    if b in ('glReadnPixels',):
        all_('DEC_P((size_t)bufSize)', 'io')
        return r
    if b == 'glGetTexImage':
        all_('DEC_P(tex_len(target, level, format, type))', 'pack')
        return r
    if b == 'glGetCompressedTexImage':
        all_('DEC_P(tex_compresse(target, %s))' % ('lod' if 'lod' in p else 'level'), 'out')
        return r
    if 'bufSize' in p and b in ('glGetnTexImage', 'glGetnCompressedTexImage', 'glGetCompressedTextureImage', 'glGetCompressedTextureSubImage', 'glGetTextureImage', 'glGetTextureSubImage'):
        all_('DEC_P((size_t)bufSize)', 'io')
        return r
    if b in ('glClearTexImage', 'glClearTexSubImage', 'glClearBufferData', 'glClearBufferSubData', 'glClearNamedBufferData', 'glClearNamedBufferSubData'):
        all_('n_pixel(format, type)')
        return r
    # tampons
    if b in ('glBufferData', 'glBufferSubData', 'glNamedBufferData', 'glNamedBufferSubData', 'glBufferStorage', 'glNamedBufferStorage'):
        all_('(size_t)size')
        return r
    if b in ('glGetBufferSubData', 'glGetNamedBufferSubData'):
        all_('(size_t)size', 'out')
        return r
    # dessins : indices dans un tampon (decalage) ou en memoire du programme
    if re.match(r'glDraw(Range)?Elements', b) and 'indices' in p:
        all_('DEC_E((size_t)count * n_type(type))', 'in')
        return r
    if 'indirect' in p:
        all_('0', 'off')
        return r
    # chaines
    if b in ('glShaderBinary',):
        one('shaders', 'in', '(size_t)count * 4'); one('binary', 'in', '(size_t)length')
        return r
    if b == 'glProgramBinary':
        all_('(size_t)length')
        return r
    if b == 'glGetProgramBinary':
        one('length', 'io', '4'); one('binaryFormat', 'io', '4'); one('binary', 'io', '(size_t)bufSize')
        return r
    if b == 'glProgramString':
        all_('(size_t)len')
        return r
    if b == 'glGetActiveUniformsiv':
        one('uniformIndices', 'in', '(size_t)uniformCount * 4'); one('params', 'io', '(size_t)uniformCount * 4')
        return r
    if b in ('glGetAttachedShaders', 'glGetAttachedObjects'):
        one('count', 'io', '4'); one('shaders' if 'shaders' in p else 'obj', 'io', '(size_t)maxCount * 4')
        return r
    chaine = [(t, n) for t, n in ptr if elem(t) in ('GLchar', 'GLcharARB')]
    # reponses texte « bufSize, longueur, ..., tampon »
    size = next((s for s in ('bufSize', 'maxLength') if s in p), None)
    if ret == 'void' and size and len(chaine) == 1 and not is_in(chaine[0][0]) and b != 'glGetDebugMessageLog':
        for t, n in ptr:
            if (t, n) == chaine[0]:
                one(n, 'io', '(size_t)%s' % size)
            elif elem(t) in ('GLsizei', 'GLint', 'GLenum'):
                one(n, 'io', '4')
            elif name == 'glGetProgramResourceiv':
                return None
            else:
                return None
        return r
    if b == 'glGetProgramResourceiv':
        one('props', 'in', '(size_t)propCount * 4'); one('length', 'io', '4'); one('params', 'io', '(size_t)count * 4')
        return r
    if chaine and len(chaine) == len(ptr) and all(is_in(t) and t.count('*') == 1 for t, n in ptr):
        lg = next((s for s in ('length', 'len') if s in p), None)
        for t, n in ptr:
            if lg and b in ('glDebugMessageInsert', 'glPushDebugGroup', 'glObjectLabel'):
                one(n, 'in', '(%s < 0 ? strlen(%s) + 1 : (size_t)%s)' % (lg, n, lg))
            elif lg or any(s in p for s in ('namelen', 'stringlen')):
                return None
            else:
                one(n, 'in', 'strlen(%s) + 1' % n)
        return r
    return None

# ecrites a la main dans gl32_client.c (avec ou sans le talon ordinaire)
MAIN_SEULE = re.compile(r'^gl(GetString|GetStringi|ShaderSource(ARB)?|CreateShaderProgramv|TransformFeedbackVaryings(EXT)?|GetUniformIndices|'
    r'Map(Named)?Buffer(Range)?(ARB|EXT)?|Unmap(Named)?Buffer(ARB|EXT)?|FlushMapped(Named)?BufferRange(ARB|EXT)?|Get(Named)?BufferPointerv(ARB|EXT)?|'
    r'GetUniform(f|i|ui|d)v(ARB)?|GetPointerv(EXT)?|GetVertexAttribPointerv(ARB)?|(Vertex|Normal|Color|SecondaryColor|FogCoord|Index|EdgeFlag|TexCoord)Pointer|'
    r'VertexAttrib(I|L)?Pointer(ARB)?|InterleavedArrays|MultiDrawElements(BaseVertex)?(EXT)?|FeedbackBuffer|SelectBuffer)$')
# talon ordinaire, appele par une fonction a la main (etat suivi par le client)
MAIN_AUTOUR = ['glFlush', 'glFinish', 'glRenderMode', 'glGetError', 'glPixelStorei', 'glPixelStoref', 'glGetIntegerv', 'glLinkProgram', 'glLinkProgramARB', 'glDeleteProgram',
    'glProgramBinary', 'glGetUniformLocation', 'glGetUniformLocationARB', 'glGetAttribLocation', 'glGetAttribLocationARB',
    'glBindBuffer', 'glBindBufferARB', 'glBindBufferBase', 'glBindBufferBaseEXT', 'glBindBufferRange', 'glBindBufferRangeEXT',
    'glDeleteBuffers', 'glDeleteBuffersARB', 'glBindVertexArray', 'glDeleteVertexArrays', 'glVertexArrayElementBuffer',
    'glPushClientAttrib', 'glPopClientAttrib', 'glClientActiveTexture', 'glClientActiveTextureARB',
    'glEnableClientState', 'glDisableClientState', 'glEnableVertexAttribArray', 'glDisableVertexAttribArray',
    'glEnableVertexAttribArrayARB', 'glDisableVertexAttribArrayARB', 'glVertexAttribDivisor', 'glVertexAttribDivisorARB',
    'glArrayElement', 'glDrawArrays', 'glDrawArraysEXT', 'glDrawArraysInstanced', 'glDrawArraysInstancedARB', 'glDrawArraysInstancedEXT',
    'glDrawArraysInstancedBaseInstance', 'glMultiDrawArrays', 'glMultiDrawArraysEXT',
    'glDrawElements', 'glDrawRangeElements', 'glDrawRangeElementsEXT', 'glDrawElementsBaseVertex', 'glDrawRangeElementsBaseVertex',
    'glDrawElementsInstanced', 'glDrawElementsInstancedARB', 'glDrawElementsInstancedEXT', 'glDrawElementsInstancedBaseVertex',
    'glDrawElementsInstancedBaseInstance', 'glDrawElementsInstancedBaseVertexBaseInstance']

structs, client, server, table, refuse = [], [], [], [], []
done = set()
for ret, name, params in fns:
    if name in done:
        continue
    done.add(name)
    if MAIN_SEULE.match(name):
        table.append((name, 'm_' + name))
        continue
    ptr = [(t, n) for t, n in params if not scalar(t) and t != 'GLsync']
    r = rules(ret, name, params) if ptr else {}
    bad = (r is None or any(n not in r for t, n in ptr) or any(t.count('*') > 1 for t, n in ptr) or
           any((not scalar(t) and elem(t) in WIDE | {'GLsync'} and t != 'GLsync') or 'PROC' in t for t, n in params) or '*' in ret or 'void *' == ret)
    if bad:
        refuse.append(name)
        continue
    sync = ret != 'void' or any(k in ('io', 'out', 'pack') for k, _ in r.values())
    fields = []
    if ret != 'void':
        fields.append('uint64_t ret;')
    for t, n in params:
        if t == 'GLsync':
            fields.append('uint32_t %s;' % n)
        elif scalar(t):
            fields.append('%s %s;' % ('int64_t' if t in WIDE else t, n))
        else:
            fields.append('uint32_t l_%s;' % n)
    if not fields:
        fields = ['char vide[0];']
    structs.append('typedef struct __attribute__((packed)) { %s } A_%s;' % (' '.join(fields), name))
    decl = ', '.join('%s %s' % (t, n) for t, n in params) or 'void'
    # client
    c = ['static %s c_%s(%s) {' % (ret, name, decl)]
    size = ['AL(sizeof(A_%s))' % name]
    for t, n in ptr:
        k, ex = r[n]
        if k == 'off':
            c.append('\tuint32_t l_%s = DECALAGE;' % n)
        else:
            c.append('\tuint32_t l_%s = %s ? LONG(%s) : NUL;' % (n, n, ex) if not ex.startswith('DEC_') else
                     '\tuint32_t l_%s = %s;' % (n, ex.replace('(', '(%s, ' % n, 1) if False else '%s' % ex))
            if ex.startswith('DEC_'):
                mac = ex[:5]
                c[-1] = '\tuint32_t l_%s = %s(%s, %s);' % (n, mac, n, ex[6:-1])
        size.append('PLACE(l_%s)' % n)
    total = ' + '.join(size)
    has = ret != 'void' or params
    c.append('\t%sgl32_cmd(I_%s, %s);' % ('uint8_t *d_ = ' if has else '', name, total))
    if has:
        c.append('\tA_%s *a_ = (A_%s *)d_;' % (name, name))
    for t, n in params:
        if t == 'GLsync':
            c.append('\ta_->%s = (uint32_t)(uintptr_t)%s;' % (n, n))
        elif scalar(t):
            c.append('\ta_->%s = %s;' % (n, n))
    if ptr:
        c.append('\tuint8_t *b_ = d_ + AL(sizeof *a_);')
        for t, n in ptr:
            k = r[n][0]
            cp = 'COPIE' if k in ('in', 'io') else 'COPIE_PACK' if k == 'pack' else 'OFFSET' if k == 'off' else 'VIDE'
            c.append('\ta_->l_%s = l_%s; %s(b_, %s, l_%s);' % (n, n, cp, n, n))
    if sync:
        c.append('\tgl32_sync();')
        if ptr:
            c.append('\tb_ = d_ + AL(sizeof *a_);')
            for t, n in ptr:
                if r[n][0] in ('io', 'out', 'pack'):
                    c.append('\t%s(b_, %s, l_%s);' % ('RETOUR_PACK' if r[n][0] == 'pack' else 'RETOUR', n, n))
                else:
                    c.append('\tb_ += PLACE(l_%s);' % n)
        if ret != 'void':
            c.append('\treturn (%s)%sa_->ret;' % (ret, '(uintptr_t)' if ret == 'GLsync' else ''))
    else:
        c.append('\tgl32_fin();')
    c.append('}')
    client.append('\n'.join(c))
    # serveur
    s = ['case I_%s: {' % name]
    if params or ret != 'void':
        s.append('\tA_%s *a = (A_%s *)d;' % (name, name))
    if ptr:
        s.append('\tuint8_t *b = d + AL(sizeof *a);')
        for t, n in ptr:
            s.append('\tvoid *p_%s = PTR(b, a->l_%s);' % (n, n))
    args = []
    for t, n in params:
        if t == 'GLsync':
            args.append('sync_de(a->%s)' % n)
        elif scalar(t):
            args.append('(%s)a->%s' % (t, n))
        else:
            args.append('p_%s' % n)
    call = 'G(%s)(%s)' % (name, ', '.join(args))
    if ret == 'GLsync':
        s.append('\ta->ret = sync_garde(%s);' % call)
    elif ret != 'void':
        s.append('\ta->ret = (uint64_t)%s;' % call)
    else:
        s.append('\t%s;' % call)
    if name == 'glDeleteSync':
        s.append('\tsync_oublie(a->sync);')
    s.append('} break;')
    server.append('\n'.join(s))
    table.append((name, 'm_' + name if name in MAIN_AUTOUR else 'c_' + name))

missing = [n for n in MAIN_AUTOUR if n not in dict(table)]
assert not missing, missing
if sys.argv[1:] == ['liste']:
    print(len(table), 'relayees ;', len(refuse), 'refusees :', ' '.join(refuse))
    sys.exit()
with open(here + '/gl32_gen.h', 'w', newline='\n') as o:
    o.write('// Genere par gl32.py, ne pas modifier. %d fonctions relayees, %d refusees.\n' % (len(table), len(refuse)))
    o.write('#ifdef GL32_TYPES\n' + '\n'.join(structs) + '\n#endif')
    o.write('\n#ifdef GL32_CLIENT\n' + '\n'.join('static %s;' % c.split(' {')[0][7:] for c in client) + '\n' + '\n'.join(client))
    o.write('\n#endif\n#ifdef GL32_TABLE\n' + '\n'.join('[I_%s] = (void *)%s,' % t for t in table))
    o.write('\n#endif\n#ifdef GL32_SERVEUR\n' + '\n'.join(server) + '\n#endif\n')
print(len(table), 'relayees,', len(refuse), 'refusees')
