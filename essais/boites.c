// IFileOpenDialog, IFileSaveDialog et choix d'un dossier, affiches pour de vrai : essai dans le bureau d'essai
// (boites.txt) ; a ne pas lancer sur un PC en cours d'usage.
#define COBJMACROS
#include <windows.h>
#include <shobjidl.h>
#include <stdio.h>
#pragma comment(lib, "ole32")
#pragma comment(lib, "shell32")

static void show(const char *what, REFCLSID cls, REFIID iid, DWORD more) {
	IFileDialog *d;
	HRESULT r = CoCreateInstance(cls, 0, CLSCTX_INPROC_SERVER, iid, (void **)&d);
	printf("%s cree %08lx\n", what, r);
	if (r) return;
	static const COMDLG_FILTERSPEC f[] = {{L"Textes", L"*.txt"}, {L"Tous les fichiers", L"*.*"}};
	DWORD o = 0;
	IFileDialog_GetOptions(d, &o);
	IFileDialog_SetOptions(d, o | more);
	if (!(more & FOS_PICKFOLDERS)) { IFileDialog_SetFileTypes(d, 2, f); IFileDialog_SetDefaultExtension(d, L"txt"); }
	IFileDialog_SetTitle(d, L"Essai des boites");
	IShellItem *dir;
	if (!SHCreateItemFromParsingName(L"C:\\Users\\beret\\Documents\\boites", 0, &IID_IShellItem, (void **)&dir)) { IFileDialog_SetFolder(d, dir); IShellItem_Release(dir); }
	r = IFileDialog_Show(d, 0);
	printf("%s affiche %08lx\n", what, r);
	IShellItem *it;
	if (!r && !IFileDialog_GetResult(d, &it)) {
		PWSTR p = 0;
		IShellItem_GetDisplayName(it, SIGDN_FILESYSPATH, &p);
		printf("%s choix %ls\n", what, p ? p : L"?");
		CoTaskMemFree(p);
		IShellItem_Release(it);
	}
	IFileDialog_Release(d);
}
int main(void) {
	setvbuf(stdout, 0, _IONBF, 0);
	CoInitialize(0);
	CreateDirectoryW(L"C:\\Users\\beret\\Documents\\boites", 0);
	CreateDirectoryW(L"C:\\Users\\beret\\Documents\\boites\\Dossier", 0);
	CloseHandle(CreateFileW(L"C:\\Users\\beret\\Documents\\boites\\note.txt", GENERIC_WRITE, 0, 0, CREATE_ALWAYS, 0, 0));
	show("ouvrir", &CLSID_FileOpenDialog, &IID_IFileOpenDialog, 0);
	show("enregistrer", &CLSID_FileSaveDialog, &IID_IFileSaveDialog, 0);
	show("dossier", &CLSID_FileOpenDialog, &IID_IFileOpenDialog, FOS_PICKFOLDERS);
	show("annuler", &CLSID_FileOpenDialog, &IID_IFileOpenDialog, 0);
	printf("fin\n");
	return 0;
}
