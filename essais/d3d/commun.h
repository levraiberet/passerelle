// Commun aux essais 3D : fenetre (cachee sauf « montre »), image BGRA ecrite en BMP 32 bits.
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include <string.h>
#define LARG 320
#define HAUT 240
static int montre, images = 1, barre, synchro = 1; // barre : fenetre avec une barre de menus ; synchro : attendre l'ecran
static HWND fenetre(const char *titre) {
	WNDCLASSA c = {.style = CS_OWNDC, .lpfnWndProc = DefWindowProcA, .hInstance = GetModuleHandleA(NULL), .hCursor = LoadCursor(NULL, IDC_ARROW), .lpszClassName = "essai3d"};
	RegisterClassA(&c);
	RECT r = {0, 0, LARG, HAUT};
	HMENU menu = NULL;
	if (barre) {
		menu = CreateMenu();
		HMENU f = CreatePopupMenu();
		AppendMenuA(f, MF_STRING, 1, "Ouvrir...\tCtrl+O");
		AppendMenuA(f, MF_STRING, 2, "Enregistrer");
		AppendMenuA(f, MF_SEPARATOR, 0, NULL);
		AppendMenuA(f, MF_STRING, 3, "Quitter");
		AppendMenuA(menu, MF_POPUP, (UINT_PTR)f, "&Fichier");
		AppendMenuA(menu, MF_STRING, 4, "Affichage");
		AppendMenuA(menu, MF_STRING, 5, "Aide");
	}
	AdjustWindowRect(&r, WS_OVERLAPPEDWINDOW, barre);
	HWND h = CreateWindowA("essai3d", titre, WS_OVERLAPPEDWINDOW, 100, 100, r.right - r.left, r.bottom - r.top, NULL, menu, c.hInstance, NULL);
	if (montre) { ShowWindow(h, SW_SHOW); UpdateWindow(h); }
	return h;
}
static int pompe(void) {
	MSG m;
	while (PeekMessageA(&m, NULL, 0, 0, PM_REMOVE)) {
		if (m.message == WM_QUIT) return 0;
		TranslateMessage(&m);
		DispatchMessageA(&m);
	}
	return 1;
}
// px : BGRA ; bas : la premiere ligne est celle du bas (OpenGL)
static void ecrit_bmp(const char *nom, const void *px, int w, int h, int pas, int bas) {
	BITMAPFILEHEADER f = {0x4d42, 54 + w * h * 4, 0, 0, 54};
	BITMAPINFOHEADER i = {40, w, -h, 1, 32, BI_RGB, w * h * 4, 0, 0, 0, 0};
	FILE *o = fopen(nom, "wb");
	if (!o) { printf("echec : %s\n", nom); return; }
	fwrite(&f, sizeof f, 1, o); fwrite(&i, sizeof i, 1, o);
	for (int y = 0; y < h; y++) fwrite((const char *)px + (size_t)(bas ? h - 1 - y : y) * pas, 4, w, o);
	fclose(o);
}
static void arguments(int argc, char **argv) {
	for (int i = 1; i < argc; i++) {
		if (!strcmp(argv[i], "montre")) montre = 1;
		else if (!strcmp(argv[i], "menu")) barre = 1;
		else if (!strcmp(argv[i], "libre")) synchro = 0;
		else if (!strncmp(argv[i], "images=", 7)) images = atoi(argv[i] + 7);
	}
}
// Matrices 4x4 rangees par lignes (vecteur ligne a gauche, comme Direct3D)
typedef struct { float m[4][4]; } Mat;
static Mat mul(Mat a, Mat b) { Mat r; for (int i = 0; i < 4; i++) for (int j = 0; j < 4; j++) { r.m[i][j] = 0; for (int k = 0; k < 4; k++) r.m[i][j] += a.m[i][k] * b.m[k][j]; } return r; }
static Mat rot_y(float a) { Mat r = {{{cosf(a), 0, -sinf(a), 0}, {0, 1, 0, 0}, {sinf(a), 0, cosf(a), 0}, {0, 0, 0, 1}}}; return r; }
static Mat rot_x(float a) { Mat r = {{{1, 0, 0, 0}, {0, cosf(a), sinf(a), 0}, {0, -sinf(a), cosf(a), 0}, {0, 0, 0, 1}}}; return r; }
static Mat trans(float x, float y, float z) { Mat r = {{{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}, {x, y, z, 1}}}; return r; }
static Mat persp(float fovy, float aspect, float zn, float zf) { // main gauche, profondeur 0..1 (D3DXMatrixPerspectiveFovLH)
	float y = 1 / tanf(fovy / 2);
	Mat r = {{{y / aspect, 0, 0, 0}, {0, y, 0, 0}, {0, 0, zf / (zf - zn), 1}, {0, 0, -zn * zf / (zf - zn), 0}}};
	return r;
}
// Cube : 6 faces, position, coordonnees de texture, couleur de face
typedef struct { float x, y, z, u, v; unsigned char c[4]; } Som;
static int cube(Som *s) {
	static const float f[6][4][3] = {
		{{-1, 1, -1}, {1, 1, -1}, {1, -1, -1}, {-1, -1, -1}}, {{1, 1, -1}, {1, 1, 1}, {1, -1, 1}, {1, -1, -1}},
		{{1, 1, 1}, {-1, 1, 1}, {-1, -1, 1}, {1, -1, 1}}, {{-1, 1, 1}, {-1, 1, -1}, {-1, -1, -1}, {-1, -1, 1}},
		{{-1, 1, 1}, {1, 1, 1}, {1, 1, -1}, {-1, 1, -1}}, {{-1, -1, -1}, {1, -1, -1}, {1, -1, 1}, {-1, -1, 1}}};
	static const unsigned char col[6][4] = {{255, 255, 255, 255}, {255, 190, 120, 255}, {150, 220, 255, 255}, {190, 255, 150, 255}, {255, 160, 200, 255}, {200, 200, 200, 255}};
	static const int q[6] = {0, 1, 2, 0, 2, 3};
	static const float uv[4][2] = {{0, 0}, {1, 0}, {1, 1}, {0, 1}};
	int n = 0;
	for (int i = 0; i < 6; i++) for (int k = 0; k < 6; k++, n++) {
		int a = q[k];
		s[n] = (Som){f[i][a][0], f[i][a][1], f[i][a][2], uv[a][0], uv[a][1], {col[i][0], col[i][1], col[i][2], col[i][3]}};
	}
	return n;
}
static void damier(unsigned char *t, int n) { // BGRA = RGBA ici : gris clair et gris fonce, coin repere
	for (int y = 0; y < n; y++) for (int x = 0; x < n; x++) {
		unsigned char v = ((x * 8 / n) + (y * 8 / n)) & 1 ? 90 : 230, *p = t + (y * n + x) * 4;
		p[0] = p[1] = p[2] = v; p[3] = 255;
		if (x < n / 4 && y < n / 4) p[0] = p[1] = 40;
	}
}
