// OpenGL : triangle en mode immediat (GL 1.1), puis cube texture (GL 3.3 core, VAO, tampons, shaders, FBO).
#include "commun.h"
#include <GL/gl.h>
#include <GL/glext.h>
#include <GL/wglext.h>
#define F(t, n) static t n;
#define LISTE(X) X(PFNGLGENBUFFERSPROC, glGenBuffers) X(PFNGLBINDBUFFERPROC, glBindBuffer) X(PFNGLBUFFERDATAPROC, glBufferData) \
	X(PFNGLGENVERTEXARRAYSPROC, glGenVertexArrays) X(PFNGLBINDVERTEXARRAYPROC, glBindVertexArray) X(PFNGLVERTEXATTRIBPOINTERPROC, glVertexAttribPointer) \
	X(PFNGLENABLEVERTEXATTRIBARRAYPROC, glEnableVertexAttribArray) X(PFNGLCREATESHADERPROC, glCreateShader) X(PFNGLSHADERSOURCEPROC, glShaderSource) \
	X(PFNGLCOMPILESHADERPROC, glCompileShader) X(PFNGLGETSHADERIVPROC, glGetShaderiv) X(PFNGLGETSHADERINFOLOGPROC, glGetShaderInfoLog) \
	X(PFNGLCREATEPROGRAMPROC, glCreateProgram) X(PFNGLATTACHSHADERPROC, glAttachShader) X(PFNGLLINKPROGRAMPROC, glLinkProgram) \
	X(PFNGLUSEPROGRAMPROC, glUseProgram) X(PFNGLGETUNIFORMLOCATIONPROC, glGetUniformLocation) X(PFNGLUNIFORMMATRIX4FVPROC, glUniformMatrix4fv) \
	X(PFNGLGENFRAMEBUFFERSPROC, glGenFramebuffers) X(PFNGLBINDFRAMEBUFFERPROC, glBindFramebuffer) X(PFNGLGENRENDERBUFFERSPROC, glGenRenderbuffers) \
	X(PFNGLBINDRENDERBUFFERPROC, glBindRenderbuffer) X(PFNGLRENDERBUFFERSTORAGEPROC, glRenderbufferStorage) X(PFNGLFRAMEBUFFERRENDERBUFFERPROC, glFramebufferRenderbuffer) \
	X(PFNGLBLITFRAMEBUFFERPROC, glBlitFramebuffer) X(PFNGLGENERATEMIPMAPPROC, glGenerateMipmap)
LISTE(F)
static unsigned char px[LARG * HAUT * 4];
static void capture(const char *nom) {
	glReadPixels(0, 0, LARG, HAUT, GL_BGRA_EXT, GL_UNSIGNED_BYTE, px);
	ecrit_bmp(nom, px, LARG, HAUT, LARG * 4, 1);
}
static void triangle(void) {
	glClearColor(0.1f, 0.1f, 0.12f, 1);
	glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
	glBegin(GL_TRIANGLES);
	glColor3f(1, 0, 0); glVertex2f(0, 0.8f);
	glColor3f(0, 1, 0); glVertex2f(-0.8f, -0.7f);
	glColor3f(0, 0, 1); glVertex2f(0.8f, -0.7f);
	glEnd();
}
static GLuint shader(GLenum t, const char *s) {
	GLuint o = glCreateShader(t);
	glShaderSource(o, 1, &s, NULL);
	glCompileShader(o);
	GLint ok = 0;
	glGetShaderiv(o, GL_COMPILE_STATUS, &ok);
	if (!ok) { char m[1000]; glGetShaderInfoLog(o, 1000, NULL, m); printf("echec shader : %s\n", m); }
	return o;
}
int main(int argc, char **argv) {
	arguments(argc, argv);
	HWND h = fenetre("Essai OpenGL");
	HDC dc = GetDC(h);
	PIXELFORMATDESCRIPTOR p = {sizeof p, 1, PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER, PFD_TYPE_RGBA, 32};
	p.cDepthBits = 24; p.cStencilBits = 8;
	int f = ChoosePixelFormat(dc, &p);
	if (!f || !SetPixelFormat(dc, f, &p)) { printf("echec format %d\n", f); return 1; }
	HGLRC rc = wglCreateContext(dc);
	if (!rc || !wglMakeCurrent(dc, rc)) { printf("echec contexte\n"); return 1; }
	printf("GL %s | %s\n", (const char *)glGetString(GL_VERSION), (const char *)glGetString(GL_RENDERER));
	#define G(t, n) n = (t)wglGetProcAddress(#n); if (!n) { printf("echec %s\n", #n); return 1; }
	LISTE(G)
	// image hors ecran pour comparer (les fenetres cachees n'ont pas de contenu defini sous Windows)
	GLuint fbo, rb[2];
	glGenFramebuffers(1, &fbo); glBindFramebuffer(GL_FRAMEBUFFER, fbo);
	glGenRenderbuffers(2, rb);
	glBindRenderbuffer(GL_RENDERBUFFER, rb[0]); glRenderbufferStorage(GL_RENDERBUFFER, GL_RGBA8, LARG, HAUT);
	glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, rb[0]);
	glBindRenderbuffer(GL_RENDERBUFFER, rb[1]); glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH24_STENCIL8, LARG, HAUT);
	glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER, rb[1]);
	glViewport(0, 0, LARG, HAUT);
	triangle();
	capture("gl-triangle.bmp");

	// GL 3.3 core
	PFNWGLCREATECONTEXTATTRIBSARBPROC creer = (void *)wglGetProcAddress("wglCreateContextAttribsARB");
	if (!creer) { printf("echec wglCreateContextAttribsARB\n"); return 1; }
	int att[] = {WGL_CONTEXT_MAJOR_VERSION_ARB, 3, WGL_CONTEXT_MINOR_VERSION_ARB, 3, WGL_CONTEXT_PROFILE_MASK_ARB, WGL_CONTEXT_CORE_PROFILE_BIT_ARB, 0};
	HGLRC rc3 = creer(dc, rc, att);
	if (!rc3 || !wglMakeCurrent(dc, rc3)) { printf("echec contexte 3.3\n"); return 1; }
	printf("core %s\n", (const char *)glGetString(GL_VERSION));
	LISTE(G)
	GLuint prog = glCreateProgram();
	glAttachShader(prog, shader(GL_VERTEX_SHADER, "#version 330 core\nlayout(location=0) in vec3 p; layout(location=1) in vec2 t; layout(location=2) in vec4 c;\n"
		"uniform mat4 m; out vec2 uv; out vec4 col; void main() { gl_Position = m * vec4(p, 1); gl_Position.z = gl_Position.z * 2.0 - gl_Position.w; uv = t; col = c; }"));
	glAttachShader(prog, shader(GL_FRAGMENT_SHADER, "#version 330 core\nin vec2 uv; in vec4 col; uniform sampler2D s; out vec4 o; void main() { o = texture(s, uv) * col; }"));
	glLinkProgram(prog);
	Som v[36];
	int n = cube(v);
	GLuint vao, vbo, tex;
	glGenVertexArrays(1, &vao); glBindVertexArray(vao);
	glGenBuffers(1, &vbo); glBindBuffer(GL_ARRAY_BUFFER, vbo); glBufferData(GL_ARRAY_BUFFER, sizeof v, v, GL_STATIC_DRAW);
	glVertexAttribPointer(0, 3, GL_FLOAT, 0, sizeof *v, (void *)0);
	glVertexAttribPointer(1, 2, GL_FLOAT, 0, sizeof *v, (void *)12);
	glVertexAttribPointer(2, 4, GL_UNSIGNED_BYTE, 1, sizeof *v, (void *)20);
	for (int i = 0; i < 3; i++) glEnableVertexAttribArray(i);
	static unsigned char t[64 * 64 * 4];
	damier(t, 64);
	glGenTextures(1, &tex); glBindTexture(GL_TEXTURE_2D, tex);
	glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 64, 64, 0, GL_RGBA, GL_UNSIGNED_BYTE, t);
	glGenerateMipmap(GL_TEXTURE_2D);
	glBindFramebuffer(GL_FRAMEBUFFER, 0);
	GLuint fbo3;
	glGenFramebuffers(1, &fbo3); glBindFramebuffer(GL_FRAMEBUFFER, fbo3); // les FBO ne se partagent pas
	glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, rb[0]);
	glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER, rb[1]);
	glUseProgram(prog);
	glEnable(GL_DEPTH_TEST);
	BOOL (WINAPI *intervalle)(int) = (void *)wglGetProcAddress("wglSwapIntervalEXT");
	if (intervalle) intervalle(synchro);
	DWORD t0 = GetTickCount();
	for (int i = 0; i < images && pompe(); i++) {
		Mat m = mul(mul(mul(rot_y(0.7f + i * 0.02f), rot_x(-0.5f + i * 0.01f)), trans(0, 0, 4.5f)), persp(1.0f, (float)LARG / HAUT, 0.5f, 20));
		glBindFramebuffer(GL_FRAMEBUFFER, fbo3);
		glViewport(0, 0, LARG, HAUT);
		glClearColor(0.1f, 0.1f, 0.12f, 1);
		glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
		glUniformMatrix4fv(glGetUniformLocation(prog, "m"), 1, 0, &m.m[0][0]);
		glDrawArrays(GL_TRIANGLES, 0, n);
		if (!i) capture("gl-cube.bmp");
		glBindFramebuffer(GL_READ_FRAMEBUFFER, fbo3); glBindFramebuffer(GL_DRAW_FRAMEBUFFER, 0);
		glBlitFramebuffer(0, 0, LARG, HAUT, 0, 0, LARG, HAUT, GL_COLOR_BUFFER_BIT, GL_NEAREST);
		SwapBuffers(dc);
	}
	if (images > 1) printf("%d images en %lu ms\n", images, GetTickCount() - t0);
	printf("erreur GL %#x\n", glGetError());
	wglMakeCurrent(NULL, NULL);
	wglDeleteContext(rc3);
	wglDeleteContext(rc);
	return 0;
}
