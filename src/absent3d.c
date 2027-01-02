// Passerelle statique et 32 bits : pas de Mesa, donc pas de 3D. Les programmes recoivent les refus prevus par
// Windows (contexte NULL, DXGI_ERROR_UNSUPPORTED...) et passent a leur rendu de secours. La variante dynamique
// (passerelle-gl) remplace ce fichier par glwgl.c et d3d*.c.
#include "glb.h"

#define ABSENT ((int32_t)0x887A0004) // DXGI_ERROR_UNSUPPORTED
static void vide(void **p) { if (p) *p = NULL; }

W(void *, Direct3DCreate9, unsigned v) { return NULL; }
W(int32_t, Direct3DCreate9Ex, unsigned v, void **out) { vide(out); return (int32_t)0x8876086a; } // D3DERR_NOTAVAILABLE
W(int, D3DPERF_BeginEvent, unsigned c, const void *n) { return 0; }
W(int, D3DPERF_EndEvent, void) { return 0; }
W(void, D3DPERF_SetMarker, unsigned c, const void *n) {}
W(void, D3DPERF_SetOptions, unsigned o) {}
W(unsigned, D3DPERF_GetStatus, void) { return 0; }
W(int32_t, D3D11CreateDevice, void *a, int type, void *soft, unsigned flags, const int *levels, unsigned n, unsigned sdk, void **dev, int *level, void **ctx) {
	vide(dev); vide(ctx); if (level) *level = 0;
	return ABSENT;
}
W(int32_t, D3D11CreateDeviceAndSwapChain, void *a, int type, void *soft, unsigned flags, const int *levels, unsigned n, unsigned sdk, const void *desc, void **sc, void **dev, int *level, void **ctx) {
	vide(sc); vide(dev); vide(ctx); if (level) *level = 0;
	return ABSENT;
}
W(int32_t, D3D10CreateDevice, void *a, int type, void *soft, unsigned flags, unsigned sdk, void **dev) { vide(dev); return ABSENT; }
W(int32_t, D3D10CreateDeviceAndSwapChain, void *a, int type, void *soft, unsigned flags, unsigned sdk, const void *desc, void **sc, void **dev) { vide(sc); vide(dev); return ABSENT; }
W(int32_t, D3D10CreateDevice1, void *a, int type, void *soft, unsigned flags, int level, unsigned sdk, void **dev) { vide(dev); return ABSENT; }
W(int32_t, D3D10CreateDeviceAndSwapChain1, void *a, int type, void *soft, unsigned flags, int level, unsigned sdk, const void *desc, void **sc, void **dev) { vide(sc); vide(dev); return ABSENT; }
W(int32_t, CreateDXGIFactory, const void *iid, void **out) { vide(out); return ABSENT; }
ALIAS_AS("CreateDXGIFactory1", w_CreateDXGIFactory)
W(int32_t, CreateDXGIFactory2, unsigned flags, const void *iid, void **out) { vide(out); return ABSENT; }

bool dxgi_surface_infos(void *s, int *w, int *h) { return false; }
bool dxgi_surface_echange(void *s, uint32_t *p, int w, int h, bool lire) { return false; }

int gl_serveur(int sock) { return 126; } // seule la variante dynamique sert de serveur

// --- OpenGL : aucun contexte ; les fonctions GL 1.x existent (analyse, programmes qui n'ont rien verifie) ---
W(int, ChoosePixelFormat, void *d, const void *p) { return 0; }
W(int, DescribePixelFormat, void *d, int i, unsigned n, void *p) { return 0; }
W(int, GetPixelFormat, void *d) { return 0; }
W(BOOL, SetPixelFormat, void *d, int i, const void *p) { SETERR(2000); return 0; }
W(BOOL, SwapBuffers, void *d) { return 0; }
W(void *, wglCreateContext, void *d) { SETERR(2000); return NULL; }
W(void *, wglCreateLayerContext, void *d, int l) { SETERR(2000); return NULL; }
W(BOOL, wglDeleteContext, void *c) { return 0; }
W(BOOL, wglMakeCurrent, void *d, void *c) { return !c; }
W(void *, wglGetCurrentContext, void) { return NULL; }
W(void *, wglGetCurrentDC, void) { return NULL; }
W(void *, wglGetProcAddress, const char *n) { return NULL; }
W(BOOL, wglShareLists, void *a, void *b) { return 0; }
W(BOOL, wglCopyContext, void *a, void *b, unsigned m) { return 0; }
W(BOOL, wglDescribeLayerPlane, void *d, int i, int l, unsigned n, void *p) { return 0; }
W(BOOL, wglRealizeLayerPalette, void *d, int l, BOOL r) { return 0; }
W(BOOL, wglUseFontBitmapsA, void *d, DWORD a, DWORD b, DWORD c) { return 0; }
W(BOOL, wglUseFontBitmapsW, void *d, DWORD a, DWORD b, DWORD c) { return 0; }
W(BOOL, wglSwapBuffers, void *d) { return 0; }
W(BOOL, wglSwapLayerBuffers, void *d, unsigned p) { return 0; }

#pragma GCC diagnostic ignored "-Wunused-parameter"
#define GLB(r, n, p, a) static WINAPI r t_##n p { return (r)0; } EXPORT(#n, t_##n)
#define GLE(r, n, p, a)
#include "glfn.h"
GLB(void, glFlush, (void), ())
GLB(void, glFinish, (void), ())
GLB(void, glViewport, (GLint x, GLint y, GLsizei w, GLsizei h), (x, y, w, h))
