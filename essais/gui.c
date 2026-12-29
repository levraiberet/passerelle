// Essai des fenetres : menu, controles, dessin GDI, minuterie, dialogue des ressources, boite de message.
#include <windows.h>
#include <stdio.h>
static HWND champ, liste, combo, case_, etat;
static int tics;
static void dire(const char *s) { SetWindowTextA(etat, s); printf("etat: %s\n", s); fflush(stdout); }
static INT_PTR CALLBACK reglages(HWND h, UINT m, WPARAM w, LPARAM l) {
	static char *nom;
	if (m == WM_INITDIALOG) { nom = (char *)l; SetDlgItemTextA(h, 201, nom); CheckRadioButton(h, 203, 204, 203); return TRUE; }
	if (m == WM_COMMAND && LOWORD(w) == IDOK) { GetDlgItemTextA(h, 201, nom, 128); EndDialog(h, 1 + IsDlgButtonChecked(h, 204)); return TRUE; }
	if (m == WM_COMMAND && LOWORD(w) == IDCANCEL) { EndDialog(h, 0); return TRUE; }
	return FALSE;
}
static void dessin(HWND h) {
	PAINTSTRUCT ps;
	HDC d = BeginPaint(h, &ps);
	HBRUSH b = CreateSolidBrush(RGB(230, 90, 60));
	HGDIOBJ vb = SelectObject(d, b);
	Rectangle(d, 300, 20, 380, 80);
	Ellipse(d, 390, 20, 450, 80);
	HPEN p = CreatePen(PS_SOLID, 3, RGB(40, 90, 200));
	SelectObject(d, p);
	MoveToEx(d, 300, 100, NULL); LineTo(d, 450, 130);
	POINT tri[3] = {{470, 80}, {500, 20}, {530, 80}};
	Polygon(d, tri, 3);
	SelectObject(d, vb);
	HFONT f = CreateFontA(-20, 0, 0, 0, FW_BOLD, 0, 0, 0, 0, 0, 0, 0, 0, "Segoe UI");
	SelectObject(d, f);
	SetBkMode(d, TRANSPARENT);
	SetTextColor(d, RGB(20, 110, 60));
	char t[64];
	snprintf(t, sizeof t, "GDI : minuterie %d", tics);
	TextOutA(d, 300, 145, t, strlen(t));
	BITMAPINFO bi = {{sizeof(BITMAPINFOHEADER), 64, -64, 1, 32}};
	static DWORD px[64 * 64];
	for (int i = 0; i < 64 * 64; i++) px[i] = (i % 64 * 4) << 16 | (i / 64 * 4) << 8 | 90;
	HDC m = CreateCompatibleDC(d);
	void *bits;
	HBITMAP dib = CreateDIBSection(d, &bi, DIB_RGB_COLORS, &bits, NULL, 0);
	memcpy(bits, px, sizeof px);
	SelectObject(m, dib);
	BitBlt(d, 470, 100, 64, 64, m, 0, 0, SRCCOPY);
	DeleteDC(m); DeleteObject(dib); DeleteObject(f); DeleteObject(p); DeleteObject(b);
	EndPaint(h, &ps);
}
static LRESULT CALLBACK proc(HWND h, UINT m, WPARAM w, LPARAM l) {
	static char nom[128] = "Béret";
	switch (m) {
	case WM_CREATE: {
		HINSTANCE i = GetModuleHandleA(NULL);
		CreateWindowA("STATIC", "Ajouter à la liste :", WS_CHILD | WS_VISIBLE, 16, 16, 200, 20, h, NULL, i, NULL);
		champ = CreateWindowExA(WS_EX_CLIENTEDGE, "EDIT", "", WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL, 16, 40, 180, 26, h, (HMENU)1, i, NULL);
		CreateWindowA("BUTTON", "Ajouter", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_DEFPUSHBUTTON, 204, 39, 80, 28, h, (HMENU)2, i, NULL);
		liste = CreateWindowExA(WS_EX_CLIENTEDGE, "LISTBOX", "", WS_CHILD | WS_VISIBLE | WS_VSCROLL | LBS_NOTIFY | WS_TABSTOP, 16, 76, 268, 120, h, (HMENU)3, i, NULL);
		combo = CreateWindowA("COMBOBOX", "", WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST | WS_TABSTOP, 16, 208, 180, 200, h, (HMENU)4, i, NULL);
		case_ = CreateWindowA("BUTTON", "&Majuscules", WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX | WS_TABSTOP, 204, 210, 120, 22, h, (HMENU)5, i, NULL);
		CreateWindowA("BUTTON", "Réglages...", WS_CHILD | WS_VISIBLE | WS_TABSTOP, 16, 248, 120, 30, h, (HMENU)6, i, NULL);
		CreateWindowA("BUTTON", "Message", WS_CHILD | WS_VISIBLE | WS_TABSTOP, 144, 248, 100, 30, h, (HMENU)7, i, NULL);
		HWND prog = CreateWindowA("msctls_progress32", "", WS_CHILD | WS_VISIBLE, 300, 190, 230, 14, h, (HMENU)8, i, NULL);
		SendMessageA(prog, 0x402, 65, 0);
		etat = CreateWindowA("msctls_statusbar32", "Prêt", WS_CHILD | WS_VISIBLE, 0, 0, 0, 0, h, (HMENU)9, i, NULL);
		for (int k = 0; k < 3; k++) SendMessageA(liste, LB_ADDSTRING, 0, (LPARAM)(const char *[]){"premier", "deuxième", "troisième"}[k]);
		for (int k = 0; k < 3; k++) SendMessageW(combo, CB_ADDSTRING, 0, (LPARAM)(const WCHAR *[]){L"Rouge", L"Vert", L"Bleu"}[k]);
		SendMessageA(combo, CB_SETCURSEL, 0, 0);
		SetTimer(h, 1, 200, NULL);
		return 0;
	}
	case WM_SIZE: SendMessageA(etat, WM_SIZE, 0, 0); return 0;
	case WM_TIMER: if (++tics <= 5) { RECT r = {300, 145, 540, 175}; InvalidateRect(h, &r, TRUE); } else KillTimer(h, 1); return 0;
	case WM_PAINT: dessin(h); return 0;
	case WM_COMMAND:
		switch (LOWORD(w)) {
		case 2: {
			char t[128];
			GetWindowTextA(champ, t, sizeof t);
			if (!*t) return 0;
			if (SendMessageA(case_, BM_GETCHECK, 0, 0)) CharUpperA(t);
			int n = SendMessageA(liste, LB_ADDSTRING, 0, (LPARAM)t);
			SendMessageA(liste, LB_SETCURSEL, n, 0);
			SetWindowTextA(champ, "");
			char m2[200];
			snprintf(m2, sizeof m2, "ajouté : %s (%d éléments)", t, (int)SendMessageA(liste, LB_GETCOUNT, 0, 0));
			dire(m2);
			return 0;
		}
		case 3: if (HIWORD(w) == LBN_SELCHANGE) { char t[128], m2[200]; SendMessageA(liste, LB_GETTEXT, SendMessageA(liste, LB_GETCURSEL, 0, 0), (LPARAM)t); snprintf(m2, sizeof m2, "choisi : %s", t); dire(m2); } return 0;
		case 4: if (HIWORD(w) == CBN_SELCHANGE) { char t[64], m2[100]; GetWindowTextA(combo, t, sizeof t); snprintf(m2, sizeof m2, "couleur : %s", t); dire(m2); } return 0;
		case 6: { INT_PTR r = DialogBoxParamA(GetModuleHandleA(NULL), MAKEINTRESOURCEA(2), h, reglages, (LPARAM)nom); char m2[200]; snprintf(m2, sizeof m2, "dialogue : %d, nom %s", (int)r, nom); dire(m2); return 0; }
		case 7: { int r = MessageBoxW(h, L"Voulez-vous garder les modifications ?", L"Question", MB_YESNOCANCEL | MB_ICONQUESTION); char m2[64]; snprintf(m2, sizeof m2, "réponse : %d", r); dire(m2); return 0; }
		case 101: case 102: {
			char f[MAX_PATH] = "";
			OPENFILENAMEA o = {sizeof o, h};
			o.lpstrFilter = "Textes\0*.txt\0Tous\0*.*\0"; o.lpstrFile = f; o.nMaxFile = sizeof f;
			BOOL ok = LOWORD(w) == 101 ? GetOpenFileNameA(&o) : GetSaveFileNameA(&o);
			char m2[400];
			snprintf(m2, sizeof m2, "fichier : %s", ok ? f : "(annulé)");
			dire(m2);
			return 0;
		}
		case 103: DestroyWindow(h); return 0;
		case 104: MessageBoxA(h, "Essai des fenêtres de la passerelle.", "À propos", MB_OK); return 0;
		}
		return 0;
	case WM_DESTROY: PostQuitMessage(0); return 0;
	}
	return DefWindowProcA(h, m, w, l);
}
int WINAPI WinMain(HINSTANCE i, HINSTANCE prev, LPSTR cmd, int show) {
	WNDCLASSA c = {.lpfnWndProc = proc, .hInstance = i, .hCursor = LoadCursor(NULL, IDC_ARROW), .hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1), .lpszClassName = "essai", .lpszMenuName = MAKEINTRESOURCEA(1)};
	RegisterClassA(&c);
	char titre[64];
	LoadStringA(i, 1, titre, sizeof titre);
	RECT r = {0, 0, 556, 318};
	AdjustWindowRect(&r, WS_OVERLAPPEDWINDOW, TRUE);
	HWND h = CreateWindowA("essai", titre, WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT, r.right - r.left, r.bottom - r.top, NULL, NULL, i, NULL);
	ShowWindow(h, show);
	SetFocus(champ);
	HACCEL a = LoadAcceleratorsA(i, MAKEINTRESOURCEA(1));
	MSG m;
	while (GetMessageA(&m, NULL, 0, 0) > 0)
		if (!TranslateAcceleratorA(h, a, &m) && !IsDialogMessageA(h, &m)) { TranslateMessage(&m); DispatchMessageA(&m); }
	printf("fin %d\n", (int)m.wParam);
	return 0;
}
