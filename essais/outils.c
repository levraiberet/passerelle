// Barre d'outils, listes d'images, decodeur PNG et messages entre programmes. Sans ecran ; code 0 si tout est bon.
#define COBJMACROS
#define UNICODE
#include <windows.h>
#include <commctrl.h>
#include <wincodec.h>
#include <stdio.h>
#include <string.h>
static int bad;
#define VOIR(c) do { if (!(c)) { printf("FAUX l.%d : %s\n", __LINE__, #c); bad++; } } while (0)
static const GUID id_fabrique = {0xcacaf262, 0x9370, 0x4615, {0xa1, 0x3b, 0x9f, 0x55, 0x39, 0xda, 0x4c, 0x0a}}, id_ifabrique = {0xec5ec8a9, 0xc395, 0x4314, {0x9c, 0x77, 0x54, 0xd7, 0xa9, 0x35, 0xff, 0x70}},
	pbgra = {0x6fddc324, 0x4e03, 0x4bfe, {0xb1, 0x85, 0x3d, 0x77, 0x76, 0x8d, 0xc9, 0x10}};
// 2 x 1 : rouge opaque, bleu a moitie transparent
static const unsigned char png[] = {137, 80, 78, 71, 13, 10, 26, 10, 0, 0, 0, 13, 73, 72, 68, 82, 0, 0, 0, 2, 0, 0, 0, 1, 8, 6, 0, 0, 0, 244, 34, 127, 138, 0, 0, 0, 14, 73, 68, 65, 84, 120, 156, 99, 248, 207, 192, 0, 66, 13, 0, 15, 122, 3, 126, 119, 233, 127, 151, 0, 0, 0, 0, 73, 69, 78, 68, 174, 66, 96, 130};
static int commande, changes;
static int CALLBACK compare(LPARAM a, LPARAM b, LPARAM x) { return a < b ? -1 : a > b; }
static LRESULT CALLBACK proc(HWND h, UINT m, WPARAM w, LPARAM l) {
	if (m == WM_COMMAND) { commande = LOWORD(w); return 0; }
	if (m == WM_NOTIFY) {
		const NMHDR *n = (const NMHDR *)l;
		if (n->code == LVN_ITEMCHANGED) changes++;
		if (n->code == LVN_GETDISPINFOW || n->code == LVN_GETDISPINFOA) { NMLVDISPINFOW *d = (NMLVDISPINFOW *)l; if (d->item.mask & LVIF_TEXT) { if (n->code == LVN_GETDISPINFOW) wsprintfW(d->item.pszText, L"%d", d->item.iItem + 1000 * d->item.iSubItem); else wsprintfA((char *)d->item.pszText, "%d", d->item.iItem + 1000 * d->item.iSubItem); } }
		return 0;
	}
	if (m == WM_USER + 5) return (LRESULT)(w * 2 + l);
	if (m == WM_COPYDATA) { const COPYDATASTRUCT *c = (const COPYDATASTRUCT *)l; return c->dwData == 77 && c->cbData == 6 && !memcmp(c->lpData, "salut", 6) ? 4321 : 1; }
	if (m == WM_USER + 6) { PostQuitMessage((int)w); return 0; }
	return DefWindowProcW(h, m, w, l);
}
static HWND fenetre(void) {
	WNDCLASSW c = {0};
	c.lpfnWndProc = proc; c.hInstance = GetModuleHandleW(NULL); c.lpszClassName = L"essai";
	RegisterClassW(&c);
	return CreateWindowExW(0, L"essai", L"essai", WS_OVERLAPPEDWINDOW, 0, 0, 400, 300, NULL, NULL, c.hInstance, NULL);
}
int main(int argc, char **argv) {
	setvbuf(stdout, NULL, _IONBF, 0);
	if (argc > 1) { // le second programme : interroge la fenetre du premier
		HWND h = (HWND)(ULONG_PTR)strtoull(argv[1], NULL, 10);
		COPYDATASTRUCT c = {77, 6, "salut"};
		int r = SendMessageW(h, WM_USER + 5, 20, 2) == 42 ? 0 : 1;
		if (SendMessageW(h, WM_COPYDATA, 0, (LPARAM)&c) != 4321) r |= 2;
		if (SendMessageW(h, WM_USER + 5, 0, -3) != -3) r |= 4;
		PostMessageW(h, WM_USER + 6, r, 0);
		return 0;
	}
	InitCommonControls();
	HWND w = fenetre(), t = CreateWindowExW(0, TOOLBARCLASSNAMEW, L"", WS_CHILD | WS_VISIBLE | TBSTYLE_FLAT, 0, 0, 0, 0, w, (HMENU)9, NULL, NULL);
	VOIR(w && t);
	HDC s = GetDC(NULL), d = CreateCompatibleDC(s);
	HBITMAP b = CreateCompatibleBitmap(s, 32, 16);
	HGDIOBJ old = SelectObject(d, b);
	RECT r = {0, 0, 32, 16}, m = {16, 0, 32, 16};
	HBRUSH rouge = CreateSolidBrush(RGB(255, 0, 0)), rose = CreateSolidBrush(RGB(255, 0, 255));
	FillRect(d, &r, rouge);
	FillRect(d, &m, rose);
	SelectObject(d, old);
	HIMAGELIST l = ImageList_Create(16, 16, ILC_COLOR24 | ILC_MASK, 2, 2);
	VOIR(ImageList_AddMasked(l, b, RGB(255, 0, 255)) == 0 && ImageList_GetImageCount(l) == 2);
	int cx, cy;
	VOIR(ImageList_GetIconSize(l, &cx, &cy) && cx == 16 && cy == 16);
	HBITMAP o = CreateCompatibleBitmap(s, 32, 16);
	SelectObject(d, o);
	FillRect(d, &r, (HBRUSH)GetStockObject(WHITE_BRUSH));
	VOIR(ImageList_Draw(l, 0, d, 0, 0, ILD_NORMAL) && ImageList_Draw(l, 1, d, 16, 0, ILD_NORMAL) && !ImageList_Draw(l, 2, d, 0, 0, ILD_NORMAL));
	VOIR(GetPixel(d, 5, 5) == RGB(255, 0, 0) && GetPixel(d, 20, 5) == RGB(255, 255, 255));
	VOIR(ImageList_Remove(l, 0) && ImageList_GetImageCount(l) == 1);

	TBBUTTON k[4] = {{0, 101, TBSTATE_ENABLED, BTNS_BUTTON, {0}, 11, -1}, {0, 0, 0, BTNS_SEP, {0}, 0, -1}, {0, 102, TBSTATE_ENABLED, BTNS_CHECKGROUP, {0}, 12, -1}, {0, 103, TBSTATE_ENABLED | TBSTATE_CHECKED, BTNS_CHECKGROUP, {0}, 13, (INT_PTR)L"Trois"}};
	SendMessageW(t, TB_BUTTONSTRUCTSIZE, sizeof *k, 0);
	SendMessageW(t, TB_SETIMAGELIST, 0, (LPARAM)l);
	VOIR(SendMessageW(t, TB_ADDBUTTONSW, 4, (LPARAM)k) && SendMessageW(t, TB_BUTTONCOUNT, 0, 0) == 4);
	TBBUTTON g;
	VOIR(SendMessageW(t, TB_GETBUTTON, 3, (LPARAM)&g) && g.idCommand == 103 && g.dwData == 13);
	wchar_t txt[20] = L"";
	VOIR(SendMessageW(t, TB_GETBUTTONTEXTW, 103, (LPARAM)txt) == 5 && !wcscmp(txt, L"Trois"));
	SendMessageW(t, TB_CHECKBUTTON, 102, TRUE);
	VOIR(SendMessageW(t, TB_ISBUTTONCHECKED, 102, 0) && !SendMessageW(t, TB_ISBUTTONCHECKED, 103, 0));
	SendMessageW(t, TB_AUTOSIZE, 0, 0);
	RECT q;
	VOIR(SendMessageW(t, TB_GETRECT, 101, (LPARAM)&q) && q.right > q.left && q.bottom > q.top);
	LPARAM au = MAKELPARAM((q.left + q.right) / 2, (q.top + q.bottom) / 2);
	SendMessageW(t, WM_LBUTTONDOWN, 0, au); SendMessageW(t, WM_LBUTTONUP, 0, au);
	VOIR(commande == 101);
	commande = 0;
	SendMessageW(t, TB_ENABLEBUTTON, 101, FALSE);
	SendMessageW(t, WM_LBUTTONDOWN, 0, au); SendMessageW(t, WM_LBUTTONUP, 0, au);
	VOIR(commande == 0);
	TBBUTTONINFOW in = {sizeof in, TBIF_IMAGE | TBIF_LPARAM};
	VOIR(SendMessageW(t, TB_GETBUTTONINFOW, 102, (LPARAM)&in) == 2 && in.lParam == 12);

	// liste detaillee
	HWND v = CreateWindowExW(0, WC_LISTVIEWW, L"", WS_CHILD | WS_VISIBLE | LVS_REPORT, 0, 0, 300, 200, w, (HMENU)10, NULL, NULL);
	VOIR(v != NULL);
	LVCOLUMNW co = {LVCF_TEXT | LVCF_WIDTH | LVCF_FMT, LVCFMT_LEFT, 120, L"Nom"};
	VOIR(SendMessageW(v, LVM_INSERTCOLUMNW, 0, (LPARAM)&co) == 0);
	co.pszText = L"Taille"; co.cx = 80; co.fmt = LVCFMT_RIGHT;
	VOIR(SendMessageW(v, LVM_INSERTCOLUMNW, 1, (LPARAM)&co) == 1);
	static wchar_t *noms[] = {L"poire", L"abricot", L"citron"};
	for (int i = 0; i < 3; i++) {
		LVITEMW it = {LVIF_TEXT | LVIF_PARAM, i, 0, 0, 0, noms[i], 0, 0, noms[i][0]};
		VOIR(SendMessageW(v, LVM_INSERTITEMW, 0, (LPARAM)&it) == i);
		it.iSubItem = 1; it.pszText = L"12 Ko";
		VOIR(SendMessageW(v, LVM_SETITEMTEXTW, i, (LPARAM)&it));
	}
	VOIR(SendMessageW(v, LVM_GETITEMCOUNT, 0, 0) == 3);
	VOIR(SendMessageW(v, LVM_SORTITEMS, 0, (LPARAM)compare));
	wchar_t lu[20] = L"";
	LVITEMW gi = {0};
	gi.pszText = lu; gi.cchTextMax = 20;
	VOIR(SendMessageW(v, LVM_GETITEMTEXTW, 0, (LPARAM)&gi) == 7 && !wcscmp(lu, L"abricot"));
	gi.iSubItem = 1;
	VOIR(SendMessageW(v, LVM_GETITEMTEXTW, 2, (LPARAM)&gi) == 5 && !wcscmp(lu, L"12 Ko"));
	gi.iSubItem = 0; gi.cchTextMax = 4;
	VOIR(SendMessageW(v, LVM_GETITEMTEXTW, 1, (LPARAM)&gi) == 3 && !wcscmp(lu, L"cit"));
	LVITEMW etat = {0};
	etat.state = etat.stateMask = LVIS_SELECTED | LVIS_FOCUSED;
	changes = 0;
	VOIR(SendMessageW(v, LVM_SETITEMSTATE, 1, (LPARAM)&etat) && changes > 0);
	VOIR(SendMessageW(v, LVM_GETNEXTITEM, -1, LVNI_SELECTED) == 1 && SendMessageW(v, LVM_GETNEXTITEM, 1, LVNI_SELECTED) == -1 && SendMessageW(v, LVM_GETSELECTEDCOUNT, 0, 0) == 1);
	LVFINDINFOW fi = {LVFI_STRING, L"POIRE"};
	VOIR(SendMessageW(v, LVM_FINDITEMW, -1, (LPARAM)&fi) == 2);
	fi.flags = LVFI_PARAM; fi.lParam = 'c';
	VOIR(SendMessageW(v, LVM_FINDITEMW, -1, (LPARAM)&fi) == 1);
	VOIR(SendMessageW(v, LVM_GETCOLUMNWIDTH, 1, 0) == 80 && SendMessageW(v, LVM_SETCOLUMNWIDTH, 1, 60) && SendMessageW(v, LVM_GETCOLUMNWIDTH, 1, 0) == 60);
	SendMessageW(v, LVM_SETEXTENDEDLISTVIEWSTYLE, 0, LVS_EX_CHECKBOXES);
	VOIR(ListView_GetCheckState(v, 0) == 0);
	ListView_SetCheckState(v, 0, TRUE);
	VOIR(ListView_GetCheckState(v, 0) == 1);
	RECT lr = {LVIR_BOUNDS, 0, 0, 0};
	VOIR(SendMessageW(v, LVM_GETITEMRECT, 1, (LPARAM)&lr) && lr.bottom > lr.top && lr.right - lr.left == 180);
	LVHITTESTINFO ht = {{130, (lr.top + lr.bottom) / 2}};
	VOIR(SendMessageW(v, LVM_SUBITEMHITTEST, 0, (LPARAM)&ht) == 1 && ht.iSubItem == 1);
	VOIR(SendMessageW(v, LVM_DELETEITEM, 0, 0) && SendMessageW(v, LVM_GETITEMCOUNT, 0, 0) == 2 && SendMessageW(v, LVM_GETNEXTITEM, -1, LVNI_SELECTED) == 0);
	VOIR(SendMessageW(v, LVM_DELETECOLUMN, 1, 0) && SendMessageW(v, LVM_DELETEALLITEMS, 0, 0) && SendMessageW(v, LVM_GETITEMCOUNT, 0, 0) == 0);
	HWND vi = CreateWindowExW(0, WC_LISTVIEWW, L"", WS_CHILD | LVS_REPORT | LVS_OWNERDATA, 0, 0, 300, 200, w, (HMENU)11, NULL, NULL);
	SendMessageW(vi, LVM_INSERTCOLUMNW, 0, (LPARAM)&co);
	SendMessageW(vi, LVM_SETITEMCOUNT, 5000, 0);
	gi.cchTextMax = 20;
	VOIR(SendMessageW(vi, LVM_GETITEMCOUNT, 0, 0) == 5000 && SendMessageW(vi, LVM_GETITEMTEXTW, 4321, (LPARAM)&gi) == 4 && !wcscmp(lu, L"4321"));

	// nom demande au programme : les colonnes jamais remplies se demandent aussi (7-Zip)
	HWND vc = CreateWindowExW(0, WC_LISTVIEWW, L"", WS_CHILD | LVS_REPORT, 0, 0, 300, 200, w, (HMENU)12, NULL, NULL);
	SendMessageW(vc, LVM_INSERTCOLUMNW, 0, (LPARAM)&co);
	SendMessageW(vc, LVM_INSERTCOLUMNW, 1, (LPARAM)&co);
	LVITEMW rappel = {LVIF_TEXT, 0, 0, 0, 0, LPSTR_TEXTCALLBACKW};
	VOIR(SendMessageW(vc, LVM_INSERTITEMW, 0, (LPARAM)&rappel) == 0);
	gi.iSubItem = 1; gi.cchTextMax = 20;
	VOIR(SendMessageW(vc, LVM_GETITEMTEXTW, 0, (LPARAM)&gi) == 4 && !wcscmp(lu, L"1000"));
	gi.iSubItem = 0;
	HWND entete = (HWND)SendMessageW(vc, LVM_GETHEADER, 0, 0);
	VOIR(entete && SendMessageW(entete, HDM_GETITEMCOUNT, 0, 0) == 2);

	// a l'insertion, l'etat vaut meme sans stateMask
	LVITEMW choisi = {LVIF_TEXT | LVIF_STATE, 1, 0, LVIS_SELECTED, 0, L"z"};
	VOIR(SendMessageW(vc, LVM_INSERTITEMW, 0, (LPARAM)&choisi) == 1 && SendMessageW(vc, LVM_GETITEMSTATE, 1, LVIS_SELECTED) == LVIS_SELECTED);
	// onglets
	HWND ong = CreateWindowExW(0, WC_TABCONTROLW, L"", WS_CHILD, 0, 0, 300, 200, w, (HMENU)13, NULL, NULL);
	TCITEMW ti = {TCIF_TEXT | TCIF_PARAM, 0, 0, L"Un", 0, -1, 7};
	VOIR(ong && SendMessageW(ong, TCM_INSERTITEMW, 0, (LPARAM)&ti) == 0);
	ti.pszText = L"Deux"; ti.lParam = 8;
	VOIR(SendMessageW(ong, TCM_INSERTITEMW, 1, (LPARAM)&ti) == 1 && SendMessageW(ong, TCM_GETITEMCOUNT, 0, 0) == 2 && SendMessageW(ong, TCM_GETCURSEL, 0, 0) == 0);
	VOIR(SendMessageW(ong, TCM_SETCURSEL, 1, 0) == 0 && SendMessageW(ong, TCM_GETCURSEL, 0, 0) == 1);
	TCITEMW tl = {TCIF_TEXT | TCIF_PARAM, 0, 0, lu, 20};
	VOIR(SendMessageW(ong, TCM_GETITEMW, 1, (LPARAM)&tl) && !wcscmp(tl.pszText, L"Deux") && tl.lParam == 8);
	RECT page = {0, 0, 300, 200};
	SendMessageW(ong, TCM_ADJUSTRECT, FALSE, (LPARAM)&page);
	VOIR(page.top > 10 && page.left >= 0 && page.right <= 300 && page.bottom <= 200);
	// bouton tournant et curseur
	HWND ud = CreateWindowExW(0, UPDOWN_CLASSW, L"", WS_CHILD, 0, 0, 20, 30, w, (HMENU)14, NULL, NULL);
	SendMessageW(ud, UDM_SETRANGE32, 5, 50);
	int bas = 0, haut = 0;
	SendMessageW(ud, UDM_GETRANGE32, (WPARAM)&bas, (LPARAM)&haut);
	SendMessageW(ud, UDM_SETPOS32, 0, 99);
	VOIR(bas == 5 && haut == 50 && SendMessageW(ud, UDM_GETPOS32, 0, 0) == 50);
	HWND tr = CreateWindowExW(0, TRACKBAR_CLASSW, L"", WS_CHILD, 0, 0, 200, 30, w, (HMENU)15, NULL, NULL);
	SendMessageW(tr, TBM_SETRANGE, TRUE, MAKELPARAM(10, 90));
	SendMessageW(tr, TBM_SETPOS, TRUE, 200);
	VOIR(SendMessageW(tr, TBM_GETPOS, 0, 0) == 90 && SendMessageW(tr, TBM_GETRANGEMIN, 0, 0) == 10 && SendMessageW(tr, TBM_GETRANGEMAX, 0, 0) == 90);
	// liste deroulante a images
	HWND ce = CreateWindowExW(0, WC_COMBOBOXEXW, L"", WS_CHILD | CBS_DROPDOWNLIST, 0, 0, 200, 100, w, (HMENU)16, NULL, NULL);
	COMBOBOXEXITEMW ci = {CBEIF_TEXT | CBEIF_LPARAM, 0, L"alpha", 0, 0, 0, 0, 0, 3};
	VOIR(ce && SendMessageW(ce, CBEM_INSERTITEMW, 0, (LPARAM)&ci) == 0 && SendMessageW(ce, CB_GETCOUNT, 0, 0) == 1);
	COMBOBOXEXITEMW cl = {CBEIF_TEXT | CBEIF_LPARAM, 0, lu, 20};
	VOIR(SendMessageW(ce, CBEM_GETITEMW, 0, (LPARAM)&cl) && !wcscmp(cl.pszText, L"alpha") && cl.lParam == 3);
	// menus, texte, ligne de commande
	HMENU mn = CreatePopupMenu();
	AppendMenuW(mn, MF_STRING, 21, L"a");
	AppendMenuW(mn, MF_STRING, 22, L"b");
	VOIR(GetMenuDefaultItem(mn, FALSE, 0) == (UINT)-1 && SetMenuDefaultItem(mn, 22, FALSE) && GetMenuDefaultItem(mn, FALSE, 0) == 22 && GetMenuDefaultItem(mn, TRUE, 0) == 1);
	const char *ab = "abc";
	VOIR(CharPrevExA(CP_ACP, ab, ab + 2, 0) == ab + 1 && CharPrevExA(CP_ACP, ab, ab, 0) == ab);
	DWORD large = GetTabbedTextExtentA(d, "a\tb", 3, 0, NULL), court = GetTabbedTextExtentA(d, "ab", 2, 0, NULL);
	VOIR(LOWORD(large) > LOWORD(court) && HIWORD(large) == HIWORD(court));
	HMODULE shl = LoadLibraryW(L"shlwapi.dll"); // sans -lshlwapi
	wchar_t *(WINAPI *args)(const wchar_t *) = (void *)GetProcAddress(shl, "PathGetArgsW");
	BOOL (WINAPI *deguiller)(wchar_t *) = (void *)GetProcAddress(shl, "PathUnquoteSpacesW");
	VOIR(args && deguiller && !wcscmp(args(L"\"a b\" c d"), L"c d") && !*args(L"seul"));
	wchar_t guil[] = L"\"x y\"";
	if (deguiller) deguiller(guil);
	VOIR(!wcscmp(guil, L"x y") && !IsHungAppWindow(w));

	CoInitialize(NULL);
	IWICImagingFactory *f = NULL;
	IWICStream *st = NULL;
	IWICBitmapDecoder *dec = NULL;
	IWICBitmapFrameDecode *fr = NULL;
	IWICFormatConverter *cv = NULL;
	VOIR(CoCreateInstance(&id_fabrique, NULL, CLSCTX_INPROC_SERVER, &id_ifabrique, (void **)&f) == S_OK && f);
	if (f) {
		GUID rien = {0};
		VOIR(IWICImagingFactory_CreateStream(f, &st) == S_OK && IWICStream_InitializeFromMemory(st, (BYTE *)png, sizeof png) == S_OK);
		VOIR(IWICImagingFactory_CreateDecoderFromStream(f, (IStream *)st, &rien, WICDecodeMetadataCacheOnDemand, &dec) == S_OK);
		UINT x = 0, y = 0, n = 0;
		VOIR(dec && IWICBitmapDecoder_GetFrameCount(dec, &n) == S_OK && n == 1 && IWICBitmapDecoder_GetFrame(dec, 0, &fr) == S_OK && IWICBitmapFrameDecode_GetSize(fr, &x, &y) == S_OK && x == 2 && y == 1);
		VOIR(IWICImagingFactory_CreateFormatConverter(f, &cv) == S_OK && IWICFormatConverter_Initialize(cv, (IWICBitmapSource *)fr, &pbgra, WICBitmapDitherTypeNone, NULL, 0.5, WICBitmapPaletteTypeCustom) == S_OK);
		DWORD px[2] = {0};
		VOIR(IWICFormatConverter_CopyPixels(cv, NULL, 8, 8, (BYTE *)px) == S_OK && px[0] == 0xffff0000 && px[1] == 0x80000080);
		VOIR(IWICFormatConverter_CopyPixels(cv, NULL, 4, 8, (BYTE *)px) != S_OK);
		IWICFormatConverter_Release(cv); IWICBitmapFrameDecode_Release(fr); IWICBitmapDecoder_Release(dec); IWICStream_Release(st);
		dec = NULL; fr = NULL; st = NULL;
		// image tronquee : Windows la rend en partie, nous la refusons ; dans les deux cas, pas de plantage
		VOIR(IWICImagingFactory_CreateStream(f, &st) == S_OK && IWICStream_InitializeFromMemory(st, (BYTE *)png, 45) == S_OK);
		if (IWICImagingFactory_CreateDecoderFromStream(f, (IStream *)st, &rien, WICDecodeMetadataCacheOnDemand, &dec) == S_OK && IWICBitmapDecoder_GetFrame(dec, 0, &fr) == S_OK) IWICBitmapFrameDecode_CopyPixels(fr, NULL, 8, 8, (BYTE *)px);
		IWICStream_Release(st);
	}
	wchar_t moi[MAX_PATH], ligne[2 * MAX_PATH];
	GetModuleFileNameW(NULL, moi, MAX_PATH);
	wsprintfW(ligne, L"\"%s\" %u", moi, (unsigned)(ULONG_PTR)w);
	STARTUPINFOW si = {sizeof si};
	PROCESS_INFORMATION pi;
	VOIR(CreateProcessW(NULL, ligne, NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi));
	SetTimer(w, 1, 8000, NULL);
	MSG e;
	int ret = 99;
	while (GetMessageW(&e, NULL, 0, 0) > 0) { if (e.message == WM_TIMER) break; DispatchMessageW(&e); }
	if (e.message == WM_QUIT) ret = (int)e.wParam;
	VOIR(ret == 0);
	printf("outils : %d faux\n", bad);
	return bad;
}
