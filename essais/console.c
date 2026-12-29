// Essai console : C standard, fichiers, memoire, chaines larges, environnement.
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>
#include <wchar.h>
static int cmp(const void *a, const void *b) { return *(const int *)a - *(const int *)b; }
int main(int argc, char **argv) {
	printf("bonjour %s, %d argument(s)\n", "BeretOS", argc - 1);
	for (int i = 1; i < argc; i++) printf("arg %d = [%s]\n", i, argv[i]);
	printf("formats %05d %-6s| %.3f %lld %I64u %x %c %ls %p\n", 42, "ab", 3.14159, -5000000000ll, 18000000000ull, 255, 'Z', L"large", (void *)0x1234);
	long l = -1; printf("long=%ld taille=%zu\n", l, sizeof l);
	int t[1000]; for (int i = 0; i < 1000; i++) t[i] = (i * 7919) % 1000;
	qsort(t, 1000, sizeof *t, cmp); printf("tri %d %d %d\n", t[0], t[500], t[999]);
	FILE *f = fopen("essai.txt", "w"); fprintf(f, "ligne un\nligne deux\n"); fclose(f);
	f = fopen("essai.txt", "r"); char b[64]; while (fgets(b, sizeof b, f)) printf("lu: %s", b); fclose(f);
	CreateDirectoryW(L"C:\\Users\\beret\\Documents\\été", NULL);
	HANDLE h = CreateFileW(L"C:\\Users\\beret\\Documents\\été\\A.BIN", GENERIC_WRITE, 0, 0, CREATE_ALWAYS, 0, 0);
	DWORD n; WriteFile(h, "0123456789", 10, &n, 0); CloseHandle(h);
	// La page de code ANSI est 1252 sur un Windows courant, UTF-8 (65001) dans la passerelle : le nom est converti, pas ecrit en dur.
	char na[MAX_PATH]; WideCharToMultiByte(CP_ACP, 0, L"c:\\users\\BERET\\documents\\été\\a.bin", -1, na, sizeof na, 0, 0);
	h = CreateFileA(na, GENERIC_READ, 0, 0, OPEN_EXISTING, 0, 0);
	printf("casse ignoree: %s, taille %lu\n", h != INVALID_HANDLE_VALUE ? "oui" : "non", GetFileSize(h, 0));
	SetFilePointer(h, 4, 0, FILE_BEGIN); char r[8] = {0}; ReadFile(h, r, 3, &n, 0); printf("lu a 4: %s\n", r); CloseHandle(h);
	WIN32_FIND_DATAW fd; HANDLE s = FindFirstFileW(L"C:\\Users\\beret\\Documents\\été\\*.bin", &fd);
	if (s != INVALID_HANDLE_VALUE) { do printf("trouve %ls (%lu o)\n", fd.cFileName, fd.nFileSizeLow); while (FindNextFileW(s, &fd)); FindClose(s); }
	char p[MAX_PATH]; GetModuleFileNameA(0, p, sizeof p); printf("exe: %s\n", strrchr(p, '\\') + 1);
	GetFullPathNameA("..\\x\\.\\y.txt", sizeof p, p, 0); printf("chemin complet ok: %s\n", strstr(p, "\\x\\y.txt") ? "oui" : p);
	printf("env USERPROFILE sous C:\\Users : %s\n", strncmp(getenv("USERPROFILE"), "C:\\Users\\", 9) ? "non" : "oui");
	void *m = VirtualAlloc(0, 1 << 20, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE); memset(m, 7, 1 << 20);
	DWORD old; VirtualProtect(m, 4096, PAGE_READONLY, &old); MEMORY_BASIC_INFORMATION mi; VirtualQuery(m, &mi, sizeof mi);
	printf("memoire: ancien=%lx protection=%lx\n", old, mi.Protect); VirtualFree(m, 0, MEM_RELEASE);
	SYSTEMTIME st; GetLocalTime(&st); printf("annee %d\n", st.wYear);
	int v; char mot[16]; sscanf("42 pommes", "%d %15s", &v, mot); printf("sscanf %d %s\n", v, mot);
	// En 32 bits, les programmes MSVC laissent le x87 sur 53 bits : la msvcrt de la passerelle doit rester juste.
#ifdef __i386__
	{ unsigned short cw = 0x27f; __asm__ volatile("fldcw %0" :: "m"(cw)); }
#endif
	HMODULE crt = LoadLibraryA("msvcrt.dll");
	int (*sp)(char *, const char *, ...) = (void *)GetProcAddress(crt, "sprintf");
	double (*arrondi)(double) = (void *)GetProcAddress(crt, "round"), (*lire)(const char *) = (void *)GetProcAddress(crt, "atof");
	if (!arrondi) arrondi = round; // absente de la msvcrt de Windows
	char x[128];
	sp(x, "%.0f %.3f %.17g", arrondi(9.5), lire("3.14159"), lire("0.1"));
	printf("x87 : %s\n", x);
	return 7;
}
