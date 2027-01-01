// Cout des fonctions Windows les plus appelees, en nanosecondes par appel (le meilleur de 5 passes).
// Le meme .exe se lance sous Windows et avec la passerelle. Importe msvcrt par pointeur : sinon GCC remplace l'appel par son propre code.
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static LARGE_INTEGER F;
static double now(void) { LARGE_INTEGER t; QueryPerformanceCounter(&t); return t.QuadPart * 1e9 / F.QuadPart; }
#define MESURE(nom, n, ...) do { double best = 1e30; for (int p_ = 0; p_ < 5; p_++) { double a_ = now(); for (int i = 0; i < (n); i++) { __VA_ARGS__; } double d_ = (now() - a_) / (n); if (d_ < best) best = d_; } printf("%-28s %9.1f ns\n", nom, best); fflush(stdout); } while (0)
#define PRENDS(t, n) __typeof__(t) n = (__typeof__(t))(void *)GetProcAddress(crt, #n + 2)
int main(void) {
	QueryPerformanceFrequency(&F);
	HMODULE crt = LoadLibraryA("msvcrt.dll");
	PRENDS(void *(*)(void *, const void *, size_t), p_memcpy); PRENDS(void *(*)(void *, int, size_t), p_memset);
	PRENDS(size_t (*)(const char *), p_strlen); PRENDS(int (*)(const char *, const char *), p_strcmp);
	PRENDS(void *(*)(size_t), p_malloc); PRENDS(void (*)(void *), p_free); PRENDS(int (*)(char *, const char *, ...), p_sprintf);
	PRENDS(size_t (*)(const wchar_t *), p_wcslen); PRENDS(int (*)(const char *), p_atoi); PRENDS(int (*)(int), p_toupper);
	PRENDS(int (*)(const char *, const char *), p__stricmp); PRENDS(const void *(*)(const void *, int, size_t), p_memchr);
	static char a[1 << 16], b[1 << 16], s[400]; static wchar_t w[400], w2[400];
	memset(s, 'x', 200); for (int i = 0; i < 200; i++) w[i] = L'x';
	volatile size_t v = 0;
	MESURE("memcpy 32", 2000000, p_memcpy(a, b, 32)); MESURE("memcpy 4096", 500000, p_memcpy(a, b, 4096)); MESURE("memcpy 65536", 50000, p_memcpy(a, b, 65536));
	MESURE("memset 4096", 500000, p_memset(a, 1, 4096)); MESURE("memchr 4096", 200000, v += (size_t)p_memchr(b, 7, 4096));
	MESURE("strlen 200", 2000000, v += p_strlen(s)); MESURE("strcmp 200", 1000000, v += p_strcmp(s, s + 0)); MESURE("_stricmp 200", 200000, v += p__stricmp(s, s));
	MESURE("wcslen 200", 1000000, v += p_wcslen(w)); MESURE("lstrlenW 200", 500000, v += lstrlenW(w));
	MESURE("toupper", 2000000, v += p_toupper('a')); MESURE("atoi", 1000000, v += p_atoi("12345"));
	MESURE("malloc+free 64", 1000000, p_free(p_malloc(64)));
	HANDLE h = GetProcessHeap();
	MESURE("HeapAlloc+Free 64", 1000000, HeapFree(h, 0, HeapAlloc(h, 0, 64))); MESURE("HeapAlloc+Free 4096 zero", 300000, HeapFree(h, 0, HeapAlloc(h, 8, 4096)));
	MESURE("VirtualAlloc+Free 64K", 20000, void *p = VirtualAlloc(0, 65536, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE); *(char *)p = 1; VirtualFree(p, 0, MEM_RELEASE));
	MESURE("sprintf", 300000, p_sprintf(a, "%d %s %08x", i, "abc", i)); MESURE("sprintf double", 200000, p_sprintf(a, "%.6f", i * 0.37));
	MESURE("utf8->utf16 200", 200000, MultiByteToWideChar(CP_UTF8, 0, s, 200, w2, 400)); MESURE("utf16->utf8 200", 200000, WideCharToMultiByte(CP_UTF8, 0, w, 200, a, 400, 0, 0));
	CRITICAL_SECTION c; InitializeCriticalSection(&c);
	MESURE("section critique", 2000000, EnterCriticalSection(&c); LeaveCriticalSection(&c));
	SRWLOCK l = SRWLOCK_INIT; MESURE("SRWLock", 2000000, AcquireSRWLockExclusive(&l); ReleaseSRWLockExclusive(&l));
	DWORD t = TlsAlloc(); MESURE("TlsSet+Get", 2000000, TlsSetValue(t, (void *)(size_t)i); v += (size_t)TlsGetValue(t));
	MESURE("GetLastError", 2000000, SetLastError(i); v += GetLastError()); MESURE("GetTickCount64", 2000000, v += GetTickCount64()); MESURE("QueryPerformanceCounter", 1000000, LARGE_INTEGER q; QueryPerformanceCounter(&q));
	MESURE("GetSystemTimeAsFileTime", 1000000, FILETIME q; GetSystemTimeAsFileTime(&q)); MESURE("GetCurrentThreadId", 2000000, v += GetCurrentThreadId());
	HANDLE e = CreateEventA(0, TRUE, TRUE, 0);
	MESURE("SetEvent+Wait pret", 300000, SetEvent(e); WaitForSingleObject(e, 0)); MESURE("CreateEvent+Close", 200000, CloseHandle(CreateEventA(0, 0, 0, 0)));
	MESURE("GetProcAddress", 200000, v += (size_t)GetProcAddress(crt, "strlen")); MESURE("GetModuleHandleW", 200000, v += (size_t)GetModuleHandleW(L"kernel32.dll"));
	MESURE("GetEnvironmentVariableA", 100000, GetEnvironmentVariableA("PATH", a, 60000));
	HANDLE f = CreateFileA("vitesse.tmp", GENERIC_READ | GENERIC_WRITE, 0, 0, CREATE_ALWAYS, 0, 0); DWORD n; WriteFile(f, b, 65536, &n, 0);
	MESURE("WriteFile 64", 100000, if (!(i & 1023)) SetFilePointer(f, 0, 0, 0); WriteFile(f, a, 64, &n, 0)); MESURE("ReadFile 64", 100000, if (!(i & 1023)) SetFilePointer(f, 0, 0, 0); ReadFile(f, a, 64, &n, 0));
	MESURE("SetFilePointer", 200000, SetFilePointer(f, i & 4095, 0, 0)); CloseHandle(f);
	MESURE("CreateFile+Close", 10000, CloseHandle(CreateFileA("vitesse.tmp", GENERIC_READ, 1, 0, OPEN_EXISTING, 0, 0)));
	MESURE("GetFileAttributesA", 20000, v += GetFileAttributesA("vitesse.tmp")); MESURE("GetFileAttributesA absent", 20000, v += GetFileAttributesA("absent.tmp"));
	MESURE("FindFirstFile", 5000, WIN32_FIND_DATAA d; HANDLE x = FindFirstFileA("vitesse.*", &d); FindClose(x));
	DeleteFileA("vitesse.tmp");
	MESURE("CreateThread+join", 2000, HANDLE x = CreateThread(0, 65536, (LPTHREAD_START_ROUTINE)(void *)GetCurrentThreadId, 0, 0, 0); WaitForSingleObject(x, INFINITE); CloseHandle(x));
	return 0;
}
