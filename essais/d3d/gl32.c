// OpenGL : ce que le serveur 3D des programmes 32 bits doit transporter (tableaux en memoire du programme, tampons
// projetes, alignements de pixels, requetes, fils, gros volumes). La sortie est la meme en 32 et 64 bits.
// « mesure » : cout des appels et cadence.
#include "commun.h"
#include <GL/gl.h>
#include <GL/glext.h>
#include <GL/wglext.h>
#include <process.h>
#define LISTE(X) X(PFNGLGENBUFFERSPROC, glGenBuffers) X(PFNGLBINDBUFFERPROC, glBindBuffer) X(PFNGLBUFFERDATAPROC, glBufferData) \
	X(PFNGLDELETEBUFFERSPROC, glDeleteBuffers) X(PFNGLMAPBUFFERPROC, glMapBuffer) X(PFNGLMAPBUFFERRANGEPROC, glMapBufferRange) X(PFNGLUNMAPBUFFERPROC, glUnmapBuffer) \
	X(PFNGLFLUSHMAPPEDBUFFERRANGEPROC, glFlushMappedBufferRange) X(PFNGLGETBUFFERSUBDATAPROC, glGetBufferSubData) X(PFNGLGETBUFFERPOINTERVPROC, glGetBufferPointerv) \
	X(PFNGLCREATESHADERPROC, glCreateShader) X(PFNGLSHADERSOURCEPROC, glShaderSource) X(PFNGLCOMPILESHADERPROC, glCompileShader) X(PFNGLGETSHADERIVPROC, glGetShaderiv) \
	X(PFNGLGETSHADERINFOLOGPROC, glGetShaderInfoLog) X(PFNGLCREATEPROGRAMPROC, glCreateProgram) X(PFNGLATTACHSHADERPROC, glAttachShader) X(PFNGLLINKPROGRAMPROC, glLinkProgram) \
	X(PFNGLGETPROGRAMIVPROC, glGetProgramiv) X(PFNGLUSEPROGRAMPROC, glUseProgram) X(PFNGLGETUNIFORMLOCATIONPROC, glGetUniformLocation) X(PFNGLGETATTRIBLOCATIONPROC, glGetAttribLocation) \
	X(PFNGLUNIFORM4FVPROC, glUniform4fv) X(PFNGLUNIFORM1IPROC, glUniform1i) X(PFNGLGETUNIFORMFVPROC, glGetUniformfv) X(PFNGLGETUNIFORMIVPROC, glGetUniformiv) \
	X(PFNGLGETACTIVEUNIFORMPROC, glGetActiveUniform) X(PFNGLGETUNIFORMINDICESPROC, glGetUniformIndices) \
	X(PFNGLVERTEXATTRIBPOINTERPROC, glVertexAttribPointer) X(PFNGLENABLEVERTEXATTRIBARRAYPROC, glEnableVertexAttribArray) X(PFNGLDISABLEVERTEXATTRIBARRAYPROC, glDisableVertexAttribArray) \
	X(PFNGLDRAWARRAYSINSTANCEDPROC, glDrawArraysInstanced) X(PFNGLVERTEXATTRIBDIVISORPROC, glVertexAttribDivisor) X(PFNGLMULTIDRAWARRAYSPROC, glMultiDrawArrays) \
	X(PFNGLMULTIDRAWELEMENTSPROC, glMultiDrawElements) X(PFNGLDRAWELEMENTSBASEVERTEXPROC, glDrawElementsBaseVertex) \
	X(PFNGLFENCESYNCPROC, glFenceSync) X(PFNGLCLIENTWAITSYNCPROC, glClientWaitSync) X(PFNGLDELETESYNCPROC, glDeleteSync) X(PFNGLGETSTRINGIPROC, glGetStringi) \
	X(PFNGLGENQUERIESPROC, glGenQueries) X(PFNGLBEGINQUERYPROC, glBeginQuery) X(PFNGLENDQUERYPROC, glEndQuery) X(PFNGLGETQUERYOBJECTUIVPROC, glGetQueryObjectuiv)
#define F(t, n) static t n;
LISTE(F)
static unsigned char px[LARG * HAUT * 4];
static unsigned somme(const void *p, size_t n) {
	unsigned h = 2166136261u;
	for (size_t i = 0; i < n; i++) h = (h ^ ((const unsigned char *)p)[i]) * 16777619u;
	return h;
}
static void image(const char *nom) {
	glReadPixels(0, 0, LARG, HAUT, GL_BGRA_EXT, GL_UNSIGNED_BYTE, px);
	printf("image %s %08x, erreur %#x\n", nom, somme(px, sizeof px), glGetError());
}
static void efface(void) { glClearColor(0.1f, 0.1f, 0.12f, 1); glClear(GL_COLOR_BUFFER_BIT); }

// --- tableaux en memoire du programme (OpenGL 1.1) -------------------------------------------------
typedef struct { float x, y; unsigned char c[4]; float u, v; } V2;
static V2 v2[64];
static void grille(void) {
	for (int i = 0; i < 64; i++) {
		int x = i % 8, y = i / 8;
		v2[i] = (V2){-0.9f + x * 0.25f, -0.9f + y * 0.25f, {(unsigned char)(x * 36), (unsigned char)(y * 36), 128, 255}, x / 7.f, y / 7.f};
	}
}
static void tableaux(void) {
	static unsigned short q[7 * 7 * 6];
	static unsigned int qi[7 * 7 * 6];
	int n = 0;
	for (int y = 0; y < 7; y++) for (int x = 0; x < 7; x++) {
		int a = y * 8 + x;
		int t[6] = {a, a + 1, a + 9, a, a + 9, a + 8};
		for (int k = 0; k < 6; k++, n++) q[n] = t[k], qi[n] = t[k];
	}
	glEnableClientState(GL_VERTEX_ARRAY);
	glEnableClientState(GL_COLOR_ARRAY);
	glVertexPointer(2, GL_FLOAT, sizeof(V2), &v2[0].x);
	glColorPointer(4, GL_UNSIGNED_BYTE, sizeof(V2), v2[0].c);
	efface(); glDrawElements(GL_TRIANGLES, n, GL_UNSIGNED_SHORT, q); image("indices du programme");
	efface(); glDrawArrays(GL_TRIANGLE_STRIP, 8, 24); image("premier sommet non nul");
	efface(); glBegin(GL_TRIANGLES); for (int i = 0; i < 60; i++) glArrayElement(q[i]); glEnd(); image("glArrayElement");
	GLuint ib;
	glGenBuffers(1, &ib); glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, ib); glBufferData(GL_ELEMENT_ARRAY_BUFFER, sizeof qi, qi, GL_STATIC_DRAW);
	efface(); glDrawElements(GL_TRIANGLES, n - 30, GL_UNSIGNED_INT, (void *)(30 * 4)); image("indices dans un tampon");
	glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0); glDeleteBuffers(1, &ib);
	GLsizei nb[2] = {30, 30}; const void *deb[2] = {q, q + 120};
	efface(); glMultiDrawElements(GL_TRIANGLES, nb, GL_UNSIGNED_SHORT, deb, 2); image("glMultiDrawElements");
	GLint prem[2] = {0, 32}; GLsizei nb2[2] = {12, 12};
	efface(); glMultiDrawArrays(GL_TRIANGLE_STRIP, prem, nb2, 2); image("glMultiDrawArrays");
	efface(); glDrawElementsBaseVertex(GL_TRIANGLES, 60, GL_UNSIGNED_SHORT, q, 16); image("sommet de base");
	void *p = NULL;
	glGetPointerv(GL_COLOR_ARRAY_POINTER, &p);
	printf("pointeur de couleur %d\n", p == v2[0].c);
	glPushClientAttrib(GL_CLIENT_VERTEX_ARRAY_BIT);
	glDisableClientState(GL_COLOR_ARRAY);
	glColor3f(1, 1, 0);
	efface(); glDrawElements(GL_TRIANGLES, n, GL_UNSIGNED_SHORT, q); image("sans couleurs");
	glPopClientAttrib();
	efface(); glDrawElements(GL_TRIANGLES, n, GL_UNSIGNED_SHORT, q); image("apres glPopClientAttrib");
	glDisableClientState(GL_COLOR_ARRAY);
	static float inter[4][6] = {{1, 0, 0, -0.8f, -0.8f, 0}, {0, 1, 0, 0.8f, -0.8f, 0}, {0, 0, 1, 0.8f, 0.8f, 0}, {1, 1, 1, -0.8f, 0.8f, 0}};
	glInterleavedArrays(GL_C3F_V3F, 0, inter);
	efface(); glDrawArrays(GL_QUADS, 0, 4); image("glInterleavedArrays");
	GLuint liste = glGenLists(1);
	glNewList(liste, GL_COMPILE); glDrawArrays(GL_QUADS, 0, 4); glEndList();
	memset(inter, 0, sizeof inter);
	efface(); glCallList(liste); image("liste d'affichage");
	glDeleteLists(liste, 1);
	glDisableClientState(GL_COLOR_ARRAY);
	glDisableClientState(GL_VERTEX_ARRAY);
}

// --- pixels ------------------------------------------------------------------------------------
static void pixels(void) {
	static unsigned char t[100 * 80 * 3], lu[100 * 80 * 4];
	for (int i = 0; i < (int)sizeof t; i++) t[i] = i * 7 + i / 300;
	GLuint tex;
	glGenTextures(1, &tex); glBindTexture(GL_TEXTURE_2D, tex);
	glPixelStorei(GL_UNPACK_ROW_LENGTH, 100); glPixelStorei(GL_UNPACK_SKIP_ROWS, 5); glPixelStorei(GL_UNPACK_SKIP_PIXELS, 3); glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
	glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 61, 47, 0, GL_RGB, GL_UNSIGNED_BYTE, t);
	glTexSubImage2D(GL_TEXTURE_2D, 0, 10, 10, 20, 20, GL_BGR_EXT, GL_UNSIGNED_BYTE, t + 3000);
	glPixelStorei(GL_UNPACK_ROW_LENGTH, 0); glPixelStorei(GL_UNPACK_SKIP_ROWS, 0); glPixelStorei(GL_UNPACK_SKIP_PIXELS, 0); glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
	GLint w = 0, h = 0;
	glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_WIDTH, &w);
	glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_HEIGHT, &h);
	memset(lu, 0xCC, sizeof lu);
	glGetTexImage(GL_TEXTURE_2D, 0, GL_RGB, GL_UNSIGNED_BYTE, lu);
	printf("texture %dx%d %08x\n", w, h, somme(lu, sizeof lu));
	memset(lu, 0xCC, sizeof lu);
	glPixelStorei(GL_PACK_ROW_LENGTH, 90); glPixelStorei(GL_PACK_SKIP_PIXELS, 7); glPixelStorei(GL_PACK_SKIP_ROWS, 2);
	glGetTexImage(GL_TEXTURE_2D, 0, GL_RGBA, GL_UNSIGNED_BYTE, lu);
	glPixelStorei(GL_PACK_ROW_LENGTH, 0); glPixelStorei(GL_PACK_SKIP_PIXELS, 0); glPixelStorei(GL_PACK_SKIP_ROWS, 0);
	printf("texture avec marges %08x\n", somme(lu, sizeof lu));
	glEnable(GL_TEXTURE_2D);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
	float bord[4] = {0.5f, 0.25f, 1, 1}, br[4] = {0};
	glTexParameterfv(GL_TEXTURE_2D, GL_TEXTURE_BORDER_COLOR, bord);
	glGetTexParameterfv(GL_TEXTURE_2D, GL_TEXTURE_BORDER_COLOR, br);
	printf("bord %.2f %.2f %.2f %.2f\n", br[0], br[1], br[2], br[3]);
	efface(); glColor3f(1, 1, 1);
	glBegin(GL_QUADS); glTexCoord2f(0, 0); glVertex2f(-1, -1); glTexCoord2f(1, 0); glVertex2f(1, -1); glTexCoord2f(1, 1); glVertex2f(1, 1); glTexCoord2f(0, 1); glVertex2f(-1, 1); glEnd();
	image("texture dessinee");
	glDisable(GL_TEXTURE_2D);
	// PBO dans les deux sens
	GLuint pbo[2];
	glGenBuffers(2, pbo);
	glBindBuffer(GL_PIXEL_UNPACK_BUFFER, pbo[0]); glBufferData(GL_PIXEL_UNPACK_BUFFER, sizeof t, t, GL_STREAM_DRAW);
	glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB8, 64, 64, 0, GL_RGB, GL_UNSIGNED_BYTE, (void *)1200);
	glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
	glBindBuffer(GL_PIXEL_PACK_BUFFER, pbo[1]); glBufferData(GL_PIXEL_PACK_BUFFER, 64 * 64 * 4, NULL, GL_STREAM_READ);
	glGetTexImage(GL_TEXTURE_2D, 0, GL_RGBA, GL_UNSIGNED_BYTE, (void *)0);
	const void *m = glMapBuffer(GL_PIXEL_PACK_BUFFER, GL_READ_ONLY);
	printf("PBO %08x\n", m ? somme(m, 64 * 64 * 4) : 0);
	glUnmapBuffer(GL_PIXEL_PACK_BUFFER);
	glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);
	glDeleteBuffers(2, pbo);
	glDeleteTextures(1, &tex);
}

// --- tampons projetes, gros volumes --------------------------------------------------------------
static void tampons(void) {
	enum { N = 3 << 20 };
	unsigned char *g = malloc(N), *r = malloc(N);
	for (int i = 0; i < N; i++) g[i] = i * 31 + (i >> 11);
	GLuint b;
	glGenBuffers(1, &b); glBindBuffer(GL_ARRAY_BUFFER, b);
	glBufferData(GL_ARRAY_BUFFER, N, g, GL_DYNAMIC_DRAW);
	glGetBufferSubData(GL_ARRAY_BUFFER, 0, N, r);
	printf("3 Mo aller-retour %d\n", !memcmp(g, r, N));
	unsigned char *m = glMapBuffer(GL_ARRAY_BUFFER, GL_READ_WRITE);
	void *mp = NULL;
	glGetBufferPointerv(GL_ARRAY_BUFFER, GL_BUFFER_MAP_POINTER, &mp);
	printf("projection %d, pointeur %d, aligne %d\n", m && !memcmp(m, g, N), mp == m, !((uintptr_t)m & 63));
	m[12345] ^= 0xFF; g[12345] ^= 0xFF;
	glUnmapBuffer(GL_ARRAY_BUFFER);
	m = glMapBufferRange(GL_ARRAY_BUFFER, 1000, 5000, GL_MAP_WRITE_BIT);
	m[17] = 99; g[1017] = 99; // ecriture partielle : le reste doit rester
	glUnmapBuffer(GL_ARRAY_BUFFER);
	m = glMapBufferRange(GL_ARRAY_BUFFER, 200000, 4096, GL_MAP_WRITE_BIT | GL_MAP_FLUSH_EXPLICIT_BIT | GL_MAP_INVALIDATE_RANGE_BIT);
	memset(m, 7, 4096); memset(g + 200100, 7, 50);
	glFlushMappedBufferRange(GL_ARRAY_BUFFER, 100, 50);
	glUnmapBuffer(GL_ARRAY_BUFFER);
	glGetBufferSubData(GL_ARRAY_BUFFER, 0, N, r);
	int dif = -1;
	for (int i = 0; i < N; i++) if (g[i] != r[i] && (i < 200000 || i >= 204096 || (i >= 200100 && i < 200150))) { dif = i; break; }
	printf("apres ecritures %d, erreur %#x\n", dif, glGetError());
	glBindBuffer(GL_ARRAY_BUFFER, 0);
	glDeleteBuffers(1, &b);
	free(g); free(r);
	// des milliers de commandes : l'anneau fait plusieurs tours
	efface();
	glBegin(GL_POINTS);
	for (int i = 0; i < 200000; i++) { glColor3ub(i, i >> 8, 90); glVertex2f((i % 320) / 160.f - 1 + 0.003f, (i / 320 % 240) / 120.f - 1 + 0.004f); }
	glEnd();
	image("200000 points immediats");
}

// --- programmes, uniformes, attributs -------------------------------------------------------------
static void programmes(void) {
	const char *vs[3] = {"#version 120\n", "attribute vec2 p; attribute vec4 c; attribute float d; varying vec4 col;", " void main() { gl_Position = vec4(p.x + d, p.y, 0, 1); col = c; }"};
	const char *fs = "#version 120\nuniform vec4 teinte[3]; uniform int choix; uniform mat2 m; varying vec4 col; void main() { gl_FragColor = col * teinte[choix] * vec4(m[0][0], m[1][1], 1, 1); }";
	GLuint v = glCreateShader(GL_VERTEX_SHADER), f = glCreateShader(GL_FRAGMENT_SHADER), p = glCreateProgram();
	glShaderSource(v, 3, vs, NULL); glCompileShader(v);
	glShaderSource(f, 1, &fs, NULL); glCompileShader(f);
	glAttachShader(p, v); glAttachShader(p, f); glLinkProgram(p);
	GLint ok = 0, nu = 0;
	glGetProgramiv(p, GL_LINK_STATUS, &ok);
	glGetProgramiv(p, GL_ACTIVE_UNIFORMS, &nu);
	printf("programme %d, %d uniformes\n", ok, nu);
	for (int i = 0; i < nu; i++) {
		char nom[64] = ""; GLint taille = 0; GLenum type = 0; GLsizei l = 0; GLuint k = 0;
		glGetActiveUniform(p, i, sizeof nom, &l, &taille, &type, nom);
		const char *pn = nom;
		glGetUniformIndices(p, 1, &pn, &k);
		printf("  %s x%d type %#x lieu %d indice %u\n", nom, taille, type, glGetUniformLocation(p, nom) >= 0, k);
	}
	static const float t[12] = {1, 0, 0, 1, 0.25f, 1, 0.5f, 1, 0, 0, 1, 1};
	glUseProgram(p);
	glUniform4fv(glGetUniformLocation(p, "teinte"), 3, t);
	glUniform1i(glGetUniformLocation(p, "choix"), 1);
	float lu[5] = {-1, -1, -1, -1, -1}, mat[4] = {0};
	GLint ch = 0;
	glGetUniformfv(p, glGetUniformLocation(p, "teinte[1]"), lu);
	glGetUniformiv(p, glGetUniformLocation(p, "choix"), &ch);
	glGetUniformfv(p, glGetUniformLocation(p, "m"), mat);
	printf("lus %.2f %.2f %.2f %.2f / %.0f, choix %d, m %.0f %.0f\n", lu[0], lu[1], lu[2], lu[3], lu[4], ch, mat[0], mat[3]);
	static const float un[4] = {1, 0, 0, 1};
	(void)un;
	GLint ap = glGetAttribLocation(p, "p"), ac = glGetAttribLocation(p, "c"), ad = glGetAttribLocation(p, "d");
	printf("attributs %d\n", ap >= 0 && ac >= 0 && ad >= 0);
	// la matrice nulle est mise a l'unite
	typedef void (APIENTRY *Um2)(GLint, GLsizei, GLboolean, const GLfloat *);
	static const float id[4] = {1, 0, 0, 1};
	((Um2)wglGetProcAddress("glUniformMatrix2fv"))(glGetUniformLocation(p, "m"), 1, 0, id);
	static const float decal[2] = {-0.05f, 0.05f};
	glEnableVertexAttribArray(ap); glEnableVertexAttribArray(ac); glEnableVertexAttribArray(ad);
	glVertexAttribPointer(ap, 2, GL_FLOAT, 0, sizeof(V2), &v2[0].x);
	glVertexAttribPointer(ac, 4, GL_UNSIGNED_BYTE, 1, sizeof(V2), v2[0].c);
	glVertexAttribPointer(ad, 1, GL_FLOAT, 0, 0, decal);
	glVertexAttribDivisor(ad, 1);
	efface(); glDrawArraysInstanced(GL_TRIANGLE_STRIP, 0, 32, 2); image("attributs du programme, instances");
	glVertexAttribDivisor(ad, 0);
	glDisableVertexAttribArray(ap); glDisableVertexAttribArray(ac); glDisableVertexAttribArray(ad);
	glUseProgram(0);
}

// --- requetes, selection, fils ------------------------------------------------------------------
static HDC dc2;
static HGLRC rc2;
static GLuint partagee;
static unsigned __stdcall charge(void *a) {
	if (!wglMakeCurrent(dc2, rc2)) return 1;
	static unsigned char t[16 * 16 * 4];
	for (int i = 0; i < (int)sizeof t; i++) t[i] = i;
	glGenTextures(1, &partagee);
	glBindTexture(GL_TEXTURE_2D, partagee);
	glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 16, 16, 0, GL_RGBA, GL_UNSIGNED_BYTE, t);
	glFinish();
	wglMakeCurrent(NULL, NULL);
	return 0;
}
static void divers(HDC dc, HGLRC rc) {
	float mv[16];
	glMatrixMode(GL_MODELVIEW); glLoadIdentity(); glTranslatef(1, 2, 3);
	glGetFloatv(GL_MODELVIEW_MATRIX, mv);
	glLoadIdentity();
	GLint vp[4];
	glGetIntegerv(GL_VIEWPORT, vp);
	printf("matrice %.0f %.0f %.0f, vue %d %d %d %d\n", mv[12], mv[13], mv[14], vp[0], vp[1], vp[2], vp[3]);
	glEnable(0x1234);
	unsigned e1 = glGetError(), e2 = glGetError();
	printf("erreur voulue %#x puis %#x\n", e1, e2);
	static unsigned sel[64];
	glSelectBuffer(64, sel);
	glRenderMode(GL_SELECT);
	glInitNames(); glPushName(0);
	glLoadName(42);
	glBegin(GL_TRIANGLES); glVertex2f(0, 0); glVertex2f(0.5f, 0); glVertex2f(0, 0.5f); glEnd();
	GLint touches = glRenderMode(GL_RENDER);
	printf("selection %d, nom %u\n", touches, sel[3]);
	GLuint q, vus = 0;
	glGenQueries(1, &q);
	glBeginQuery(GL_SAMPLES_PASSED, q);
	glRectf(-0.5f, -0.5f, 0.5f, 0.5f);
	glEndQuery(GL_SAMPLES_PASSED);
	glGetQueryObjectuiv(q, GL_QUERY_RESULT, &vus);
	printf("pixels vus %u\n", vus);
	GLsync s = glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
	GLenum att = glClientWaitSync(s, GL_SYNC_FLUSH_COMMANDS_BIT, 1000000000);
	printf("barriere %d\n", s && (att == GL_ALREADY_SIGNALED || att == GL_CONDITION_SATISFIED));
	glDeleteSync(s);
	GLint ne = 0;
	glGetIntegerv(GL_NUM_EXTENSIONS, &ne);
	const char *tout = (const char *)glGetString(GL_EXTENSIONS);
	printf("extensions %d %d\n", ne > 100 && glGetStringi(GL_EXTENSIONS, ne - 1) != NULL, tout && strstr(tout, "GL_ARB_vertex_buffer_object") != NULL);
	// un second fil charge une texture dans un contexte partage
	dc2 = dc;
	rc2 = wglCreateContext(dc);
	wglShareLists(rc, rc2);
	HANDLE h = (HANDLE)_beginthreadex(NULL, 0, charge, NULL, 0, NULL);
	WaitForSingleObject(h, INFINITE);
	DWORD code = 9;
	GetExitCodeThread(h, &code);
	CloseHandle(h);
	static unsigned char lu[16 * 16 * 4];
	glBindTexture(GL_TEXTURE_2D, partagee);
	glGetTexImage(GL_TEXTURE_2D, 0, GL_RGBA, GL_UNSIGNED_BYTE, lu);
	printf("texture d'un autre fil %lu %d %d\n", code, lu[5], lu[1000]);
	wglDeleteContext(rc2);
}

// --- mesures ------------------------------------------------------------------------------------
static double ms(void) {
	LARGE_INTEGER f, t;
	QueryPerformanceFrequency(&f); QueryPerformanceCounter(&t);
	return t.QuadPart * 1000.0 / f.QuadPart;
}
static void mesures(HDC dc, GLuint fbo) {
	#define MESURE(nom, n, ...) do { glFinish(); double d = ms(); for (int i = 0; i < n; i++) { __VA_ARGS__; } glFinish(); printf("cout %s : %.1f ns\n", nom, (ms() - d) * 1e6 / n); fflush(stdout); } while (0)
	MESURE("glColor4f (sans attente)", 2000000, glColor4f(0.5f, 0.5f, 0.5f, 1));
	MESURE("glBindTexture (sans attente)", 1000000, glBindTexture(GL_TEXTURE_2D, 0));
	static const float u[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
	MESURE("glLoadMatrixf (64 octets)", 500000, glLoadMatrixf(u));
	MESURE("glGetError (attente)", 20000, glGetError());
	GLint v;
	MESURE("glGetIntegerv (attente)", 20000, glGetIntegerv(GL_CULL_FACE_MODE, &v));
	GLuint b;
	glGenBuffers(1, &b); glBindBuffer(GL_ARRAY_BUFFER, b); glBufferData(GL_ARRAY_BUFFER, 65536, NULL, GL_STREAM_DRAW);
	static unsigned char bloc[4096];
	MESURE("glBufferData 4 Kio", 20000, glBufferData(GL_ARRAY_BUFFER, sizeof bloc, bloc, GL_STREAM_DRAW));
	MESURE("glMapBufferRange 4 Kio invalide", 10000, void *m = glMapBufferRange(GL_ARRAY_BUFFER, 0, 4096, GL_MAP_WRITE_BIT | GL_MAP_INVALIDATE_BUFFER_BIT); if (m) memcpy(m, bloc, 4096); glUnmapBuffer(GL_ARRAY_BUFFER));
	glBindBuffer(GL_ARRAY_BUFFER, 0); glDeleteBuffers(1, &b);
	glEnableClientState(GL_VERTEX_ARRAY);
	glVertexPointer(2, GL_FLOAT, sizeof(V2), &v2[0].x);
	MESURE("glDrawArrays 64 sommets du programme", 20000, glDrawArrays(GL_POINTS, 0, 64));
	glDisableClientState(GL_VERTEX_ARRAY);
	// cadence : des images legeres et des images de 2000 petits dessins
	typedef void (APIENTRY *Bf)(GLenum, GLuint);
	BOOL (WINAPI *intervalle)(int) = (void *)wglGetProcAddress("wglSwapIntervalEXT");
	if (intervalle) intervalle(0);
	((Bf)wglGetProcAddress("glBindFramebuffer"))(GL_FRAMEBUFFER, 0);
	HWND h = WindowFromDC(dc);
	for (int lourd = 0; lourd < 3; lourd++) {
		int n = 0;
		if (lourd == 2) { // grande image : le cout de la recopie vers la fenetre
			RECT r = {0, 0, 1920, 1080};
			AdjustWindowRect(&r, WS_OVERLAPPEDWINDOW, 0);
			SetWindowPos(h, NULL, 0, 0, r.right - r.left, r.bottom - r.top, SWP_NOMOVE | SWP_NOZORDER);
			pompe();
			glViewport(0, 0, 1920, 1080);
		}
		double d = ms();
		while (ms() - d < 4000 && pompe()) {
			efface();
			for (int k = 0; k < (lourd == 1 ? 2000 : 1); k++) {
				glPushMatrix();
				glTranslatef((k % 40) / 25.f - 0.8f, (k / 40) / 30.f - 0.8f, 0);
				glColor3f((k % 7) / 7.f, (k % 5) / 5.f, 1);
				glBegin(GL_TRIANGLES); glVertex2f(0, 0.05f); glVertex2f(-0.03f, 0); glVertex2f(0.03f, 0); glEnd();
				glPopMatrix();
			}
			SwapBuffers(dc);
			glGetError();
			n++;
		}
		static const char *const noms[3] = {"image simple 320x240", "2000 dessins 320x240", "image simple 1920x1080"};
		printf("cadence %s : %.1f images/s (%.2f ms)\n", noms[lourd], n * 1000.0 / (ms() - d), (ms() - d) / n);
	}
}

int main(int argc, char **argv) {
	arguments(argc, argv);
	int mesure = argc > 1 && !strcmp(argv[1], "mesure");
	HWND h = fenetre("Essai OpenGL 32 bits");
	HDC dc = GetDC(h);
	PIXELFORMATDESCRIPTOR p = {sizeof p, 1, PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER, PFD_TYPE_RGBA, 32};
	p.cDepthBits = 24; p.cStencilBits = 8;
	int f = ChoosePixelFormat(dc, &p);
	if (!f || !SetPixelFormat(dc, f, &p)) { printf("echec format %d\n", f); return 1; }
	HGLRC rc = wglCreateContext(dc);
	if (!rc || !wglMakeCurrent(dc, rc)) { printf("echec contexte\n"); return 1; }
	#define G(t, n) n = (t)wglGetProcAddress(#n); if (!n) { printf("echec %s\n", #n); return 1; }
	LISTE(G)
	typedef void (APIENTRY *Gen)(GLsizei, GLuint *);
	typedef void (APIENTRY *Bind)(GLenum, GLuint);
	typedef void (APIENTRY *Sto)(GLenum, GLenum, GLsizei, GLsizei);
	typedef void (APIENTRY *Att)(GLenum, GLenum, GLenum, GLuint);
	GLuint fbo, rb;
	((Gen)wglGetProcAddress("glGenFramebuffers"))(1, &fbo);
	((Bind)wglGetProcAddress("glBindFramebuffer"))(GL_FRAMEBUFFER, fbo);
	((Gen)wglGetProcAddress("glGenRenderbuffers"))(1, &rb);
	((Bind)wglGetProcAddress("glBindRenderbuffer"))(GL_RENDERBUFFER, rb);
	((Sto)wglGetProcAddress("glRenderbufferStorage"))(GL_RENDERBUFFER, GL_RGBA8, LARG, HAUT);
	((Att)wglGetProcAddress("glFramebufferRenderbuffer"))(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, rb);
	glViewport(0, 0, LARG, HAUT);
	grille();
	if (mesure) { mesures(dc, fbo); return 0; }
	tableaux();
	pixels();
	tampons();
	programmes();
	divers(dc, rc);
	printf("fin, erreur %#x\n", glGetError());
	wglMakeCurrent(NULL, NULL);
	wglDeleteContext(rc);
	return 0;
}
