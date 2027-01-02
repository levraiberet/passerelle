// Base graphique (glbase.c) : EGL/Mesa charge a l'execution, contextes hors ecran, et presentation d'une image
// dans la fenetre d'un programme. Commune a opengl32 (glwgl.c) et a Direct3D (d3d*.c).
#pragma once
#include "wnd.h"

typedef unsigned int GLenum, GLuint, GLbitfield, GLhandleARB;
typedef unsigned char GLboolean, GLubyte;
typedef signed char GLbyte;
typedef short GLshort;
typedef unsigned short GLushort;
typedef int GLint, GLsizei, GLclampx;
typedef float GLfloat, GLclampf;
typedef double GLdouble, GLclampd;
typedef void GLvoid, *GLeglImageOES;
typedef char GLchar, GLcharARB;
typedef intptr_t GLintptr, GLsizeiptr, GLintptrARB, GLsizeiptrARB;
typedef int64_t GLint64;
typedef uint64_t GLuint64, GLuint64EXT;
typedef struct __GLsync *GLsync;
#include "glcst.h"

#define GLB(r, n, p, a) typedef r (*pfn_##n) p;
#define GLE GLB
#include "glfn.h"
#undef GLB
#undef GLE
// a la main dans glwgl.c (MAIN de glfn.py) mais utiles aussi en interne
typedef void (*pfn_glFlush)(void);
typedef void (*pfn_glFinish)(void);
typedef void (*pfn_glViewport)(GLint, GLint, GLsizei, GLsizei);
#define GLB(r, n, p, a) I_##n,
#define GLE GLB
enum {
#include "glfn.h"
	I_glFlush, I_glFinish, I_glViewport, GL_NFN };
#undef GLB
#undef GLE
extern void *gl_fp[GL_NFN];
#define G(n) ((pfn_##n)gl_fp[I_##n])

typedef void *EGLContext, *EGLSurface;
typedef struct { uint8_t alpha, depth, stencil, samples; bool dbl; } PixFmt;
struct wl_buffer;
typedef struct { struct wl_buffer *b; uint32_t *px; size_t len; void *bo, *image; GLuint rb, fbo; EGLContext ctx; bool busy; } Tampon;
// Image lue pour le processeur : FBO a la taille de la fenetre et de reduction du multi-echantillon (32 bits : un numero).
typedef struct { Tampon scene, resolu; int sw, sh, sc_w, sc_h; uint32_t id; } Lecture;
#ifdef __i386__
void gl32_lit(uint32_t vue, GLuint fbo, GLenum tampon, int sw, int sh, int w, int h, bool flip, void *px); // gl32_client.c
void gl32_lit_fin(uint32_t vue);
#else
void lecture_ecran(Lecture *l, GLuint fbo, GLenum tampon, int sw, int sh, int w, int h, bool flip, void *px);
void lecture_fin(Lecture *l);
bool gl_sym_present(int i);
#endif
bool gl_charge(void); // EGL et les fonctions GL ; faux si Mesa est absent
void *gl_sym(const char *name);
EGLContext gl_contexte(const PixFmt *f, int major, int minor, int profil, int drapeaux, EGLContext partage); // major 0 : compatible, le plus haut
void gl_contexte_fin(EGLContext c);
EGLSurface gl_tampon(const PixFmt *f, int w, int h);
void gl_tampon_fin(EGLSurface s);
bool gl_courant(EGLSurface s, EGLContext c);
EGLContext gl_contexte_courant(void);
// Montre dans la fenetre h l'image lue de fbo/tampon (sw x sh) ; flip : origine GL en bas. intervalle : images de 60 Hz a attendre.
void vue_presente(HWND h, GLuint fbo, GLenum tampon, int sw, int sh, bool flip, int intervalle);
void gl_relais(char **argv, const char *exe); // main.c : bascule vers la variante dynamique si le programme dessine en 3D
