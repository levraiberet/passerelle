// Mesure de memoire : une fenetre simple avec du texte, un bouton et un champ.
// fenetre [attends | reduite] : dit « pret » une fois peinte (puis reduite), et sort sans argument.
#include <windows.h>
#include <stdio.h>
#include <string.h>
static const char *mode = "";
static LRESULT CALLBACK proc(HWND h, UINT m, WPARAM w, LPARAM l) {
	if (m == WM_PAINT) {
		PAINTSTRUCT p; HDC d = BeginPaint(h, &p);
		TextOutA(d, 20, 20, "Bonjour : le texte d'une fenetre simple 0123456789", 50);
		EndPaint(h, &p);
		return 0;
	}
	if (m == WM_DESTROY) { PostQuitMessage(0); return 0; }
	return DefWindowProcA(h, m, w, l);
}
int main(int argc, char **argv) {
	if (argc > 1) mode = argv[1];
	WNDCLASSA c = {0};
	c.lpfnWndProc = proc; c.hInstance = GetModuleHandleA(NULL); c.lpszClassName = "memoire";
	c.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1); c.hCursor = LoadCursorA(NULL, (LPCSTR)IDC_ARROW);
	RegisterClassA(&c);
	HWND h = CreateWindowExA(0, "memoire", "Fenetre simple", WS_OVERLAPPEDWINDOW, 100, 100, 800, 600, NULL, NULL, c.hInstance, NULL);
	CreateWindowExA(0, "BUTTON", "Valider", WS_CHILD | WS_VISIBLE, 20, 60, 120, 30, h, (HMENU)1, c.hInstance, NULL);
	CreateWindowExA(0, "EDIT", "un champ", WS_CHILD | WS_VISIBLE | WS_BORDER, 20, 100, 300, 26, h, (HMENU)2, c.hInstance, NULL);
	ShowWindow(h, SW_SHOW); UpdateWindow(h);
	MSG msg;
	while (PeekMessageA(&msg, NULL, 0, 0, PM_REMOVE)) { TranslateMessage(&msg); DispatchMessageA(&msg); }
	if (!*mode) return 0;
	if (!strcmp(mode, "reduite")) {
		ShowWindow(h, SW_MINIMIZE);
		while (PeekMessageA(&msg, NULL, 0, 0, PM_REMOVE)) { TranslateMessage(&msg); DispatchMessageA(&msg); }
	}
	puts("pret"); fflush(stdout);
	while (GetMessageA(&msg, NULL, 0, 0) > 0) { TranslateMessage(&msg); DispatchMessageA(&msg); }
	return 0;
}
