// Vitrine des controles, a regarder a l'ecran (bureau d'essai, jamais sur le PC).
// x86_64-w64-mingw32-gcc -O2 -static -municode -mwindows vitrine.c -o vitrine.exe -lcomctl32 -lcomdlg32 -lgdi32
#define UNICODE
#define _UNICODE
#include <windows.h>
#include <commctrl.h>
#include <commdlg.h>
#include <richedit.h>
#include <stdio.h>
#include "dessin_meta.h"

static HWND list, rich, tip, status;
static COLORREF color = RGB(180, 40, 40);
static HFONT ui, chosen;

static HWND make(HWND p, const wchar_t *cls, const wchar_t *text, DWORD style, int x, int y, int w, int h, int id) {
	HWND c = CreateWindowExW(0, cls, text, WS_CHILD | WS_VISIBLE | style, x, y, w, h, p, (HMENU)(INT_PTR)id, NULL, NULL);
	SendMessageW(c, WM_SETFONT, (WPARAM)ui, 1);
	return c;
}
static void hint(HWND p, HWND c, wchar_t *text) {
	TOOLINFOW t = {sizeof t, TTF_IDISHWND | TTF_SUBCLASS, p, (UINT_PTR)c, {0}, NULL, text, 0, NULL};
	SendMessageW(tip, TTM_ADDTOOLW, 0, (LPARAM)&t);
}
static void create(HWND h) {
	ui = CreateFontW(-12, 0, 0, 0, 400, 0, 0, 0, DEFAULT_CHARSET, 0, 0, 0, 0, L"Segoe UI");
	tip = CreateWindowExW(0, TOOLTIPS_CLASSW, NULL, WS_POPUP, 0, 0, 0, 0, h, NULL, NULL, NULL);
	HWND save = make(h, L"BUTTON", L"Enregistrer sous...", BS_PUSHBUTTON, 8, 8, 120, 26, 90);
	make(h, L"BUTTON", L"Couleur...", BS_PUSHBUTTON, 136, 8, 90, 26, 2);
	make(h, L"BUTTON", L"Police...", BS_PUSHBUTTON, 234, 8, 90, 26, 3);
	make(h, L"BUTTON", L"Par défaut", BS_DEFPUSHBUTTON, 332, 8, 90, 26, 4);
	make(h, L"BUTTON", L"Grisé", WS_DISABLED, 430, 8, 80, 26, 5);
	hint(h, save, L"Choisir un fichier à écrire");
	make(h, L"BUTTON", L"Options", BS_GROUPBOX, 8, 42, 200, 110, 0);
	CheckDlgButton(h, GetDlgCtrlID(make(h, L"BUTTON", L"Case cochée", BS_AUTOCHECKBOX, 20, 62, 120, 20, 10)), BST_CHECKED);
	make(h, L"BUTTON", L"Case vide", BS_AUTOCHECKBOX, 20, 84, 120, 20, 11);
	SendMessageW(make(h, L"BUTTON", L"Choix A", BS_AUTORADIOBUTTON | WS_GROUP, 20, 108, 80, 20, 12), BM_SETCHECK, BST_CHECKED, 0);
	make(h, L"BUTTON", L"Choix B", BS_AUTORADIOBUTTON, 110, 108, 80, 20, 13);
	HWND cb = make(h, L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_VSCROLL, 216, 48, 150, 200, 20);
	for (int i = 0; i < 12; i++) { wchar_t s[32]; swprintf(s, 32, L"Élément %d", i + 1); SendMessageW(cb, CB_ADDSTRING, 0, (LPARAM)s); }
	SendMessageW(cb, CB_SETCURSEL, 0, 0);
	make(h, L"EDIT", L"Texte à modifier", WS_BORDER | ES_AUTOHSCROLL, 216, 80, 150, 22, 21);
	HWND tb = make(h, TRACKBAR_CLASSW, L"", TBS_AUTOTICKS | TBS_TOOLTIPS, 214, 108, 156, 34, 22);
	SendMessageW(tb, TBM_SETRANGE, 1, MAKELPARAM(0, 10));
	SendMessageW(tb, TBM_SETPOS, 1, 3);
	make(h, DATETIMEPICK_CLASSW, L"", DTS_SHORTDATEFORMAT, 376, 48, 140, 24, 23);
	HWND pb = make(h, PROGRESS_CLASSW, L"", 0, 376, 80, 140, 18, 24);
	SendMessageW(pb, PBM_SETPOS, 60, 0);
	HWND lb = make(h, L"LISTBOX", L"", WS_BORDER | WS_VSCROLL | LBS_EXTENDEDSEL, 524, 8, 120, 144, 25);
	for (int i = 0; i < 20; i++) { wchar_t s[32]; swprintf(s, 32, L"Ligne %d", i + 1); SendMessageW(lb, LB_ADDSTRING, 0, (LPARAM)s); }
	list = make(h, WC_LISTVIEWW, L"", WS_BORDER | LVS_REPORT | LVS_EDITLABELS | LVS_SHOWSELALWAYS, 8, 160, 380, 170, 30);
	SendMessageW(list, LVM_SETEXTENDEDLISTVIEWSTYLE, 0, LVS_EX_FULLROWSELECT);
	static const wchar_t *cols[] = {L"Nom", L"Taille", L"Type", L"Commentaire"};
	static const int widths[] = {140, 80, 110, 200};
	for (int i = 0; i < 4; i++) { LVCOLUMNW c = {LVCF_TEXT | LVCF_WIDTH | (i == 1 ? LVCF_FMT : 0), LVCFMT_RIGHT, widths[i], (wchar_t *)cols[i]}; SendMessageW(list, LVM_INSERTCOLUMNW, i, (LPARAM)&c); }
	static const wchar_t *rows[][3] = {{L"photo.jpg", L"420 Ko", L"Image"}, {L"budget.csv", L"12 Ko", L"Tableur"}, {L"notes.txt", L"2 Ko", L"Texte"}, {L"archive.7z", L"9 Mo", L"Archive"}, {L"musique.ogg", L"3 Mo", L"Son"}, {L"lettre.rtf", L"31 Ko", L"Document"}};
	for (int i = 0; i < 6; i++) {
		LVITEMW it = {LVIF_TEXT | LVIF_PARAM, i, 0};
		it.pszText = (wchar_t *)rows[i][0]; it.lParam = i;
		SendMessageW(list, LVM_INSERTITEMW, 0, (LPARAM)&it);
		for (int j = 1; j < 3; j++) { LVITEMW s = {0}; s.iSubItem = j; s.pszText = (wchar_t *)rows[i][j]; SendMessageW(list, LVM_SETITEMTEXTW, i, (LPARAM)&s); }
	}
	HWND tab = make(h, WC_TABCONTROLW, L"", 0, 396, 160, 248, 170, 31);
	static const wchar_t *tabs[] = {L"Général", L"Sécurité", L"Détails"};
	for (int i = 0; i < 3; i++) { TCITEMW t = {TCIF_TEXT, 0, 0, (wchar_t *)tabs[i]}; SendMessageW(tab, TCM_INSERTITEMW, i, (LPARAM)&t); }
	HWND tree = make(h, WC_TREEVIEWW, L"", WS_BORDER | TVS_HASBUTTONS | TVS_HASLINES | TVS_LINESATROOT | TVS_EDITLABELS, 404, 192, 232, 130, 32);
	TVINSERTSTRUCTW t = {0};
	t.hInsertAfter = TVI_LAST; t.item.mask = TVIF_TEXT; t.item.pszText = L"Documents";
	t.hParent = (HTREEITEM)SendMessageW(tree, TVM_INSERTITEMW, 0, (LPARAM)&t);
	HTREEITEM root = t.hParent;
	t.item.pszText = L"Projets"; SendMessageW(tree, TVM_INSERTITEMW, 0, (LPARAM)&t);
	t.item.pszText = L"Images"; SendMessageW(tree, TVM_INSERTITEMW, 0, (LPARAM)&t);
	SendMessageW(tree, TVM_EXPAND, TVE_EXPAND, (LPARAM)root);
	LoadLibraryW(L"msftedit.dll");
	rich = make(h, L"RICHEDIT50W", L"", WS_BORDER | WS_VSCROLL | ES_MULTILINE | ES_AUTOVSCROLL, 8, 338, 380, 180, 40);
	SendMessageW(rich, EM_SETEVENTMASK, 0, ENM_LINK | ENM_CHANGE);
	static const char rtf[] = "{\\rtf1\\ansi{\\fonttbl{\\f0 Segoe UI;}}{\\colortbl;\\red200\\green0\\blue0;\\red0\\green120\\blue0;}\\f0\\fs28 Titre en grand\\par\\fs18 Du \\b gras\\b0 , de l'\\i italique\\i0 , du \\ul souligne\\ulnone , du \\strike barre\\strike0 , du \\cf1 rouge\\cf0  et du \\cf2 vert\\cf0 .\\par Un lien : {\\field{\\*\\fldinst{HYPERLINK \"https://exemple.invalid/\"}}{\\fldrslt{page d'exemple}}} et un long paragraphe qui doit passer a la ligne tout seul quand il atteint le bord droit de la zone.\\par}";
	SETTEXTEX st = {ST_DEFAULT, CP_ACP};
	SendMessageW(rich, EM_SETTEXTEX, (WPARAM)&st, (LPARAM)rtf);
	status = make(h, STATUSCLASSNAMEW, L"Prêt", 0, 0, 0, 0, 0, 50);
}
static void paint(HWND h) {
	PAINTSTRUCT ps;
	HDC d = BeginPaint(h, &ps);
	HBRUSH b = CreateSolidBrush(color);
	// region : anneau
	HRGN a = CreateEllipticRgn(400, 340, 470, 410), c = CreateEllipticRgn(418, 358, 452, 392);
	CombineRgn(a, a, c, RGN_DIFF);
	FillRgn(d, a, b);
	DeleteObject(a); DeleteObject(c);
	TRIVERTEX v[2] = {{480, 340, 0x2000, 0x2000, 0x2000, 0}, {640, 370, 0xe000, 0xe000, 0xe000, 0}};
	GRADIENT_RECT g = {0, 1};
	GdiGradientFill(d, v, 2, &g, 1, GRADIENT_FILL_RECT_H);
	SetBkMode(d, TRANSPARENT);
	HFONT f = CreateFontW(-16, 0, 450, 450, 400, 0, 0, 0, DEFAULT_CHARSET, 0, 0, 0, 0, L"Segoe UI");
	HGDIOBJ old = SelectObject(d, f);
	TextOutW(d, 490, 450, L"Texte penché", 12);
	SelectObject(d, old); DeleteObject(f);
	RECT r = {404, 418, 484, 498};
	HENHMETAFILE e = SetEnhMetaFileBits(sizeof emf, emf);
	PlayEnhMetaFile(d, e, &r);
	DeleteEnhMetaFile(e);
	if (chosen) { old = SelectObject(d, chosen); SetTextColor(d, color); TextOutW(d, 500, 480, L"Police choisie", 14); SelectObject(d, old); }
	DeleteObject(b);
	EndPaint(h, &ps);
}
static LRESULT CALLBACK proc(HWND h, UINT m, WPARAM wp, LPARAM lp) {
	switch (m) {
	case WM_CREATE: create(h); return 0;
	case WM_PAINT: paint(h); return 0;
	case WM_SIZE: SendMessageW(status, WM_SIZE, 0, 0); return 0;
	case WM_COMMAND:
		if (LOWORD(wp) == 90) {
			wchar_t file[MAX_PATH] = L"rapport.txt";
			OPENFILENAMEW o = {sizeof o};
			o.hwndOwner = h; o.lpstrFile = file; o.nMaxFile = MAX_PATH; o.lpstrDefExt = L"txt";
			o.lpstrFilter = L"Texte (*.txt)\0*.txt\0Tous les fichiers\0*.*\0"; o.Flags = OFN_OVERWRITEPROMPT;
			if (GetSaveFileNameW(&o)) {
				HANDLE f = CreateFileW(file, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
				DWORD n;
				BOOL ok = f != INVALID_HANDLE_VALUE && WriteFile(f, "essai\r\n", 7, &n, NULL);
				DWORD err = GetLastError();
				CloseHandle(f);
				wchar_t s[MAX_PATH + 80];
				swprintf(s, MAX_PATH + 80, L"%ls : %ls %lu, attributs %lx", file, ok ? L"écrit" : L"échec", ok ? n : err, GetFileAttributesW(file));
				SetWindowTextW(status, s);
			} else SetWindowTextW(status, L"Annulé");
		} else if (LOWORD(wp) == 2) {
			static COLORREF mine[16];
			CHOOSECOLORW c = {sizeof c, h, NULL, color, mine, CC_RGBINIT | CC_FULLOPEN};
			if (ChooseColorW(&c)) { color = c.rgbResult; InvalidateRect(h, NULL, TRUE); }
		} else if (LOWORD(wp) == 3) {
			static LOGFONTW l = {-16, 0, 0, 0, 400, 0, 0, 0, DEFAULT_CHARSET, 0, 0, 0, 0, L"Segoe UI"};
			CHOOSEFONTW c = {sizeof c};
			c.hwndOwner = h; c.lpLogFont = &l; c.Flags = CF_SCREENFONTS | CF_INITTOLOGFONTSTRUCT | CF_EFFECTS; c.rgbColors = color;
			if (ChooseFontW(&c)) { if (chosen) DeleteObject(chosen); chosen = CreateFontIndirectW(&l); color = c.rgbColors; InvalidateRect(h, NULL, TRUE); }
		}
		return 0;
	case WM_NOTIFY: {
		NMHDR *n = (NMHDR *)lp;
		if (n->idFrom == 30 && n->code == LVN_ENDLABELEDITW) return ((NMLVDISPINFOW *)lp)->item.pszText != NULL;
		if (n->idFrom == 30 && n->code == LVN_COLUMNCLICK) { wchar_t s[64]; swprintf(s, 64, L"Tri sur la colonne %d", ((NMLISTVIEW *)lp)->iSubItem + 1); SetWindowTextW(status, s); }
		if (n->idFrom == 32 && n->code == TVN_ENDLABELEDITW) return ((NMTVDISPINFOW *)lp)->item.pszText != NULL;
		if (n->idFrom == 40 && n->code == EN_LINK && ((ENLINK *)lp)->msg == WM_LBUTTONUP) SetWindowTextW(status, L"Lien cliqué");
		return 0;
	}
	case WM_DESTROY: PostQuitMessage(0); return 0;
	}
	return DefWindowProcW(h, m, wp, lp);
}
int WINAPI wWinMain(HINSTANCE i, HINSTANCE p, PWSTR cmd, int show) {
	INITCOMMONCONTROLSEX ic = {sizeof ic, ICC_WIN95_CLASSES | ICC_DATE_CLASSES};
	InitCommonControlsEx(&ic);
	WNDCLASSW c = {0, proc, 0, 0, i, NULL, LoadCursorW(NULL, IDC_ARROW), (HBRUSH)(COLOR_BTNFACE + 1), NULL, L"Vitrine"};
	RegisterClassW(&c);
	HMENU bar = CreateMenu(), file = CreatePopupMenu();
	AppendMenuW(file, MF_STRING, 90, L"&Enregistrer sous...\tCtrl+S");
	AppendMenuW(file, MF_STRING | MF_CHECKED, 100, L"Option cochée");
	AppendMenuW(file, MF_SEPARATOR, 0, NULL);
	AppendMenuW(file, MF_STRING | MF_GRAYED, 101, L"Grisé");
	AppendMenuW(bar, MF_POPUP, (UINT_PTR)file, L"&Fichier");
	AppendMenuW(bar, MF_STRING, 2, L"&Couleur");
	RECT r = {0, 0, 652, 552};
	AdjustWindowRect(&r, WS_OVERLAPPEDWINDOW, TRUE);
	HWND h = CreateWindowExW(0, L"Vitrine", L"Vitrine", WS_OVERLAPPEDWINDOW, 200, 100, r.right - r.left, r.bottom - r.top, NULL, bar, i, NULL);
	ShowWindow(h, show);
	MSG m;
	while (GetMessageW(&m, NULL, 0, 0) > 0) if (!IsDialogMessageW(h, &m)) { TranslateMessage(&m); DispatchMessageW(&m); }
	return 0;
}
