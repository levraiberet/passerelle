// Dossiers du shell : une seule table pour SHGetKnownFolderPath, SHGetFolderPath, le registre (Shell Folders) et
// les variables d'environnement, pour qu'ils disent tous la meme chose.
#include "com.h"

#define U "C:\\Users\\beret"
#define AD U "\\AppData\\Roaming"
#define LA U "\\AppData\\Local"
#define PD "C:\\ProgramData"
#define PUB "C:\\Users\\Public"
#define MS "\\Microsoft\\Windows"
#define PF "C:\\Program Files"
// Un programme 32 bits est sur un Windows 64 bits (WOW64) : « ProgramFiles » y designe « Program Files (x86) », et les
// dossiers propres aux 64 bits n'existent pas pour lui.
#define PF86 PF " (x86)"
#define SYS86 "C:\\Windows\\SysWOW64"
#define OWN (sizeof(void *) == 8 ? PF : PF86) // celui du programme

typedef struct { const char *id; int csidl; const char *path, *reg; } Folder; // path NULL : selon la taille du programme
enum { F_OWN = 1, F_X64, F_COMMON, F_COMMONX64 };
static const Folder folders[] = {
	{"B4BFCC3A-DB2C-424C-B029-7FE99A87C641", 0x10, U "\\Desktop", "Desktop"},
	{"FDD39AD0-238F-46AF-ADB4-6C85480369C7", 0x05, U "\\Documents", "Personal"},
	{"374DE290-123F-4565-9164-39C4925E467B", -1, U "\\Downloads", "{374DE290-123F-4565-9164-39C4925E467B}"},
	{"33E28130-4E1E-4676-835A-98395C3BC3BB", 0x27, U "\\Pictures", "My Pictures"},
	{"4BD8D571-6D19-48D3-BE97-422220080E43", 0x0d, U "\\Music", "My Music"},
	{"18989B1D-99B5-455B-841C-AB7C74E4DDFC", 0x0e, U "\\Videos", "My Video"},
	{"5E6C858F-0E22-4760-9AFE-EA3317B67173", 0x28, U, NULL},
	{"3EB685DB-65F9-4CF6-A03A-E3EF65729F3D", 0x1a, AD, "AppData"},
	{"F1B32785-6FBA-4FCF-9D55-7B8E7F157091", 0x1c, LA, "Local AppData"},
	{"A520A1A4-1780-4FF6-BD18-167343C5AF16", -1, U "\\AppData\\LocalLow", NULL},
	{"62AB5D82-FDC1-4DC3-A9DD-070D1D495D97", 0x23, PD, "Common AppData"},
	{"DFDF76A2-C82A-4D63-906A-5644AC457385", -1, PUB, NULL},
	{"C4AA340D-F20F-4863-AFEF-F87EF2E6BA25", 0x19, PUB "\\Desktop", "Common Desktop"},
	{"ED4824AF-DCE4-45A8-81E2-FC7965083634", 0x2e, PUB "\\Documents", "Common Documents"},
	{"F38BF404-1D43-42F2-9305-67DE0B28FC23", 0x24, "C:\\Windows", NULL},
	{"1AC14E77-02E7-4E5D-B744-2EB1AE5198B7", 0x25, "C:\\Windows\\System32", NULL},
	{"D65231B0-B2F1-4857-A4CE-A8E7C6EA7D27", 0x29, SYS86, NULL},
	{"FD228CB7-AE11-4AE3-864C-16F3910AB8FE", 0x14, "C:\\Windows\\Fonts", "Fonts"},
	{"905E63B6-C1BF-494E-B29C-65B732D3D21A", 0x26, (char *)F_OWN, NULL},
	{"7C5A40EF-A0FB-4BFC-874A-C0F2E0B9FA8E", 0x2a, PF86, NULL},
	{"6D809377-6AF0-444B-8957-A3773F02200E", -1, (char *)F_X64, NULL},
	{"F7F1ED05-9F6D-47A2-AAAE-29D317C6F066", 0x2b, (char *)F_COMMON, NULL},
	{"DE974D24-D9C6-4D3E-BF91-F4455120B917", 0x2c, PF86 "\\Common Files", NULL},
	{"6365D5A7-0F0D-45E5-87F6-0DA56B6A4F7D", -1, (char *)F_COMMONX64, NULL},
	{"A77F5D77-2E2B-44C3-A6A2-ABA601054A51", 0x02, AD MS "\\Start Menu\\Programs", "Programs"},
	{"625B53C3-AB48-4EC1-BA1F-A1EF4146FC19", 0x0b, AD MS "\\Start Menu", "Start Menu"},
	{"B97D20BB-F46A-4C97-BA10-5E3608430854", 0x07, AD MS "\\Start Menu\\Programs\\Startup", "Startup"},
	{"0139D44E-6AFE-49F2-8690-3DAFCAE6FFB8", 0x17, PD MS "\\Start Menu\\Programs", "Common Programs"},
	{"A4115719-D62E-491D-AA7C-E74B8BE3B067", 0x16, PD MS "\\Start Menu", "Common Start Menu"},
	{"82A5EA35-D9CD-47C5-9629-E15D2F714E6E", 0x18, PD MS "\\Start Menu\\Programs\\Startup", "Common Startup"},
	{"8983036C-27C0-404B-8F08-102D10DCFD74", 0x09, AD MS "\\SendTo", "SendTo"},
	{"AE50C081-EBD2-438A-8655-8A092E34987A", 0x08, AD MS "\\Recent", "Recent"},
	{"1777F761-68AD-4D8A-87BD-30B759FA33DD", 0x06, U "\\Favorites", "Favorites"},
	{"A63293E8-664E-48DB-A079-DF759E0509F7", 0x15, AD MS "\\Templates", "Templates"},
	{"D9DC8A3B-B784-432E-A781-5A1130A75963", 0x22, LA MS "\\History", "History"},
	{"352481E8-33BE-4251-BA85-6007CAEDCF9D", 0x20, LA MS "\\INetCache", "Cache"},
	{"2B0F765D-C0E9-4171-908E-08A611B84FF6", 0x21, LA MS "\\INetCookies", "Cookies"},
	{"4C5C32FF-BB9D-43B0-B5B4-2D72E54EAAA4", -1, U "\\Saved Games", NULL},
	{"5CD7AEE2-2219-4A67-B85D-6C9CE15660CB", -1, LA "\\Programs", NULL},
	{"52A4F021-7B75-48A9-9F6B-4B87A210BC8F", -1, AD "\\Microsoft\\Internet Explorer\\Quick Launch", NULL},
};
#define NFOLDERS (sizeof folders / sizeof *folders)
static const char *folder_path(const Folder *f) {
	uintptr_t k = (uintptr_t)f->path;
	switch (k) {
	case F_OWN: return OWN;
	case F_X64: return sizeof(void *) == 8 ? PF : NULL;
	case F_COMMON: return sizeof(void *) == 8 ? PF "\\Common Files" : PF86 "\\Common Files";
	case F_COMMONX64: return sizeof(void *) == 8 ? PF "\\Common Files" : NULL;
	}
	return f->path;
}
// Ces dossiers existent toujours sous Windows : on les cree au premier besoin.
static void make(const char *win) {
	char lin[2048];
	win2lin(win, lin, sizeof lin);
	if (!access(lin, F_OK)) return;
	for (char *c = lin + strlen(c_root) + 1; (c = strchr(c, '/')); c++) { *c = 0; mkdir(lin, 0755); *c = '/'; }
	mkdir(lin, 0755);
}
static const Folder *by_id(const void *id) {
	char t[40];
	if (!id) return NULL;
	guid_text(id, t);
	for (size_t i = 0; i < NFOLDERS; i++) if (!strncasecmp(t + 1, folders[i].id, 36)) return &folders[i];
	return NULL;
}
static const char *by_csidl(int c) {
	c &= 0xff;
	if (!c) c = 0x10; // le bureau « virtuel » a le meme chemin
	for (size_t i = 0; i < NFOLDERS; i++) if (folders[i].csidl == c) return folder_path(&folders[i]);
	return NULL;
}
static wchar16 *co_wide(const char *s) {
	int n = u8_to_u16(s, -1, NULL, 0) + 1;
	wchar16 *w = heap_alloc(n * 2, true);
	u8_to_u16(s, -1, w, n);
	return w;
}
W(long, SHGetKnownFolderPath, const void *id, DWORD flags, HANDLE token, wchar16 **out) {
	if (!out) return E_INVALID;
	const Folder *f = by_id(id);
	*out = NULL;
	if (!f || !folder_path(f)) return HR(0x80070002);
	if (!(flags & 0x4000)) make(folder_path(f)); // KF_FLAG_DONT_VERIFY
	*out = co_wide(folder_path(f));
	return S_OK;
}
W(long, SHGetKnownFolderIDList, const void *id, DWORD flags, HANDLE token, wchar16 **out) { return w_SHGetKnownFolderPath(id, flags, token, out); } // nos PIDL sont des chemins
W(long, SHGetFolderPathW, HANDLE w, int c, HANDLE token, DWORD flags, wchar16 *out) {
	const char *p = by_csidl(c);
	if (!out) return E_INVALID;
	*out = 0;
	if (!p) return E_INVALID;
	make(p);
	u8_to_u16(p, -1, out, 260);
	return S_OK;
}
W(long, SHGetFolderPathA, HANDLE w, int c, HANDLE token, DWORD flags, char *out) {
	const char *p = by_csidl(c);
	if (!out) return E_INVALID;
	*out = 0;
	if (!p) return E_INVALID;
	make(p);
	strcpy(out, p);
	return S_OK;
}
W(long, SHGetFolderPathAndSubDirW, HANDLE w, int c, HANDLE token, DWORD flags, const wchar16 *sub, wchar16 *out) {
	long r = w_SHGetFolderPathW(w, c, token, flags, out);
	if (r || !sub || !*sub) return r;
	size_t n = wlen(out), m = wlen(sub);
	if (n + m + 2 > 260) return HR(0x800700ce);
	out[n++] = '\\';
	memcpy(out + n, sub, (m + 1) * 2);
	char *u = u8dup(out);
	if (c & 0x8000) make(u); // CSIDL_FLAG_CREATE
	else {
		char lin[2048];
		win2lin(u, lin, sizeof lin);
		if (access(lin, F_OK)) { *out = 0; r = HR(0x80070003); }
	}
	free(u);
	return r;
}
W(BOOL, SHGetSpecialFolderPathW, HANDLE w, wchar16 *out, int c, BOOL create) { return !w_SHGetFolderPathW(w, c, NULL, 0, out); }
W(BOOL, SHGetSpecialFolderPathA, HANDLE w, char *out, int c, BOOL create) { return !w_SHGetFolderPathA(w, c, NULL, 0, out); }
ALIAS_AS("shell32#175", w_SHGetSpecialFolderPathW)
W(BOOL, GetAllUsersProfileDirectoryW, wchar16 *out, DWORD *n) {
	DWORD need = sizeof PD;
	if (!n) return 0;
	if (!out || *n < need) { *n = need; SETERR(122); return 0; }
	u8_to_u16(PD, -1, out, *n);
	*n = need;
	return 1;
}
void folders_registry(void (*def)(const char *, const char *, const char *)) {
	for (size_t i = 0; i < NFOLDERS; i++) {
		const Folder *f = &folders[i];
		if (!f->reg) continue;
		const char *p = folder_path(f);
		bool common = !strncmp(f->reg, "Common", 6);
		char k[200], rel[300];
		snprintf(k, sizeof k, "%s\\Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\Shell Folders", common ? "HKLM" : "HKCU");
		def(k, f->reg, p);
		snprintf(k, sizeof k, "%s\\Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\User Shell Folders", common ? "HKLM" : "HKCU");
		if (!common && !strncmp(p, U, sizeof U - 1)) snprintf(rel, sizeof rel, "%%USERPROFILE%%%s", p + sizeof U - 1);
		else if (common && !strncmp(p, PD, sizeof PD - 1)) snprintf(rel, sizeof rel, "%%ProgramData%%%s", p + sizeof PD - 1);
		else snprintf(rel, sizeof rel, "%s", p);
		def(k, f->reg, rel);
	}
}
// Variables que Windows donne a tout programme, en plus de celles de noyau_init. « inherited » : environnement recu du
// programme pere, qu'on ne change que pour ce qui depend de la taille (un fils 32 bits d'un programme 64 bits, et l'inverse).
void env_folders(bool inherited) {
	bool wow = sizeof(void *) == 4;
	if (inherited) {
		const char *a = env_get("PROCESSOR_ARCHITECTURE");
		if (!a || !strcmp(a, "x86") == wow) return;
	} else {
		static const char *const vars[][2] = {{"ALLUSERSPROFILE", PD}, {"PUBLIC", PUB}, {"ProgramW6432", PF}, {"CommonProgramW6432", PF "\\Common Files"}, {"ProgramFiles(x86)", PF86},
			{"CommonProgramFiles(x86)", PF86 "\\Common Files"}, {"PATHEXT", ".COM;.EXE;.BAT;.CMD;.VBS;.VBE;.JS;.JSE;.WSF;.WSH;.MSC"}, {"LOGONSERVER", "\\\\BERETOS"}, {"SESSIONNAME", "Console"}, {"USERDOMAIN", "BERETOS"}, {"PROCESSOR_LEVEL", "6"}};
		for (size_t i = 0; i < sizeof vars / sizeof *vars; i++) env_set(vars[i][0], vars[i][1]);
	}
	env_set("ProgramFiles", OWN);
	env_set("CommonProgramFiles", wow ? PF86 "\\Common Files" : PF "\\Common Files");
	env_set("PROCESSOR_ARCHITECTURE", wow ? "x86" : "AMD64");
	env_set("PROCESSOR_ARCHITEW6432", wow ? "AMD64" : NULL);
}
W(unsigned, GetSystemWow64DirectoryW, wchar16 *b, unsigned n) { return out_w(SYS86, b, n); }
W(unsigned, GetSystemWow64DirectoryA, char *b, unsigned n) { return out_a(SYS86, b, n); }
ALIAS(GetSystemWow64Directory2W, w_GetSystemWow64DirectoryW)

// mpr : aucun lecteur ni partage reseau
W(DWORD, WNetOpenEnumW, DWORD scope, DWORD type, DWORD usage, void *res, HANDLE *h) { (void)scope; (void)type; (void)usage; (void)res; (void)h; return 1222; } // ERROR_NO_NETWORK
W(DWORD, WNetEnumResourceW, HANDLE h, DWORD *n, void *buf, DWORD *size) { (void)h; (void)n; (void)buf; (void)size; return 6; }
W(DWORD, WNetCloseEnum, HANDLE h) { (void)h; return 6; }
W(DWORD, WNetGetConnectionW, const wchar16 *local, wchar16 *remote, DWORD *n) { (void)local; (void)remote; (void)n; return 2250; } // ERROR_NOT_CONNECTED
W(DWORD, WNetGetUniversalNameW, const wchar16 *path, DWORD level, void *buf, DWORD *size) { (void)path; (void)level; (void)buf; (void)size; return 2250; }
