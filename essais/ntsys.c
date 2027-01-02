// ntdll comme Rust et libuv : tubes anonymes par NtCreateNamedPipeFile, fils relie par eux (ReadFileEx), lecture vide,
// renseignements sur un fichier, un volume, le systeme et le processus. La sortie est celle du vrai Windows.
#include <windows.h>
#include <winternl.h>
#include <stdio.h>

typedef NTSTATUS (NTAPI *CreatePipeFile)(HANDLE *, ULONG, OBJECT_ATTRIBUTES *, IO_STATUS_BLOCK *, ULONG, ULONG, ULONG, ULONG, ULONG, ULONG, ULONG, ULONG, ULONG, LARGE_INTEGER *);
typedef NTSTATUS (NTAPI *Open)(HANDLE *, ULONG, OBJECT_ATTRIBUTES *, IO_STATUS_BLOCK *, ULONG, ULONG);
typedef NTSTATUS (NTAPI *Query)(HANDLE, IO_STATUS_BLOCK *, void *, ULONG, int);
typedef NTSTATUS (NTAPI *QuerySys)(int, void *, ULONG, ULONG *);
typedef NTSTATUS (NTAPI *QueryProc)(HANDLE, int, void *, ULONG, ULONG *);
typedef ULONG (NTAPI *ToDos)(NTSTATUS);
static CreatePipeFile create_pipe;
static Open open_file;

#define V(x) printf("%-46s %lu\n", #x, (unsigned long)(x))

static HANDLE open_rel(HANDLE root, const wchar_t *name, ULONG access, ULONG share, ULONG opt, HANDLE inherit) {
	UNICODE_STRING n = {(USHORT)(wcslen(name) * 2), (USHORT)(wcslen(name) * 2), (wchar_t *)name};
	OBJECT_ATTRIBUTES a;
	InitializeObjectAttributes(&a, &n, OBJ_CASE_INSENSITIVE | (inherit ? OBJ_INHERIT : 0), root, NULL);
	IO_STATUS_BLOCK io;
	HANDLE h = 0;
	return open_file(&h, access, &a, &io, share, opt) ? 0 : h;
}
// Comme la bibliotheque de Rust : ours est superpose, theirs synchrone et herite. read : nous lisons.
static int anon_pipe(HANDLE *ours, HANDLE *theirs, int read) {
	static HANDLE device;
	if (!device) device = open_rel(0, L"\\??\\PIPE\\", GENERIC_READ | SYNCHRONIZE, 3, 0x20, 0);
	UNICODE_STRING empty = {0, 0, NULL};
	OBJECT_ATTRIBUTES a;
	InitializeObjectAttributes(&a, &empty, OBJ_CASE_INSENSITIVE, device, NULL);
	IO_STATUS_BLOCK io;
	LARGE_INTEGER t;
	t.QuadPart = -500000;
	ULONG access = SYNCHRONIZE | (read ? GENERIC_READ | FILE_WRITE_ATTRIBUTES : GENERIC_WRITE | FILE_READ_ATTRIBUTES);
	if (create_pipe(ours, access, &a, &io, read ? FILE_SHARE_WRITE : FILE_SHARE_READ, 2, 0, 0, 0, 0, 1, 4096, 4096, &t)) return 0;
	*theirs = open_rel(*ours, L"", SYNCHRONIZE | (read ? GENERIC_WRITE | FILE_READ_ATTRIBUTES : GENERIC_READ), 0, 0x20 | 0x40, (HANDLE)1);
	return *theirs != 0;
}
static DWORD got, err;
static int ended;
static void CALLBACK done(DWORD e, DWORD n, OVERLAPPED *o) { err = e; got = n; ended = 1; }

int main(int argc, char **argv) {
	setvbuf(stdout, NULL, _IONBF, 0);
	if (argc > 1) { // le fils : rend en majuscules ce qu'il lit
		char c;
		DWORD n;
		while (ReadFile(GetStdHandle(STD_INPUT_HANDLE), &c, 1, &n, NULL) && n) { c = toupper(c); WriteFile(GetStdHandle(STD_OUTPUT_HANDLE), &c, 1, &n, NULL); }
		return 7;
	}
	HMODULE nt = GetModuleHandleA("ntdll.dll");
	create_pipe = (CreatePipeFile)GetProcAddress(nt, "NtCreateNamedPipeFile");
	open_file = (Open)GetProcAddress(nt, "NtOpenFile");
	Query volume = (Query)GetProcAddress(nt, "NtQueryVolumeInformationFile"), file = (Query)GetProcAddress(nt, "NtQueryInformationFile");
	QuerySys sys = (QuerySys)GetProcAddress(nt, "NtQuerySystemInformation");
	QueryProc proc = (QueryProc)GetProcAddress(nt, "NtQueryInformationProcess");
	ToDos dos = (ToDos)GetProcAddress(nt, "RtlNtStatusToDosError");

	HANDLE in_ours, in_theirs, out_ours, out_theirs;
	V(anon_pipe(&in_ours, &in_theirs, 0));
	V(anon_pipe(&out_ours, &out_theirs, 1));
	V(GetFileType(out_ours));
	SetHandleInformation(in_theirs, HANDLE_FLAG_INHERIT, HANDLE_FLAG_INHERIT);
	SetHandleInformation(out_theirs, HANDLE_FLAG_INHERIT, HANDLE_FLAG_INHERIT);
	STARTUPINFOA si = {.cb = sizeof si, .dwFlags = STARTF_USESTDHANDLES, .hStdInput = in_theirs, .hStdOutput = out_theirs, .hStdError = GetStdHandle(STD_ERROR_HANDLE)};
	PROCESS_INFORMATION pi;
	char self[MAX_PATH], line[MAX_PATH + 16];
	GetModuleFileNameA(NULL, self, MAX_PATH);
	snprintf(line, sizeof line, "\"%s\" fils", self);
	V(CreateProcessA(NULL, line, NULL, NULL, TRUE, 0, NULL, NULL, &si, &pi));
	CloseHandle(in_theirs);
	CloseHandle(out_theirs);

	// lecture posee avant que le fils n'ecrive, finie par une routine d'achevement
	char buf[64] = "";
	OVERLAPPED ov = {0}, ow = {0};
	V(ReadFileEx(out_ours, buf, sizeof buf, &ov, done));
	V(SleepEx(50, TRUE));
	V(WriteFileEx(in_ours, "bonjour", 7, &ow, done));
	while (!buf[6]) {
		if (ended && got && !buf[0]) ended = 0;
		DWORD r = SleepEx(5000, TRUE);
		if (r != WAIT_IO_COMPLETION) break;
		if (buf[0] && !buf[6]) { // le reste en une seconde lecture
			size_t at = strlen(buf);
			memset(&ov, 0, sizeof ov);
			ReadFileEx(out_ours, buf + at, sizeof buf - 1 - at, &ov, done);
		}
	}
	printf("%-46s %s\n", "reponse du fils", buf);
	CloseHandle(in_ours);
	V(WaitForSingleObject(pi.hProcess, 5000));
	DWORD code = 0;
	GetExitCodeProcess(pi.hProcess, &code);
	V(code);
	memset(&ov, 0, sizeof ov);
	ended = 0;
	if (ReadFileEx(out_ours, buf, sizeof buf, &ov, done)) { SleepEx(5000, TRUE); V(err); } // tube casse
	else V(GetLastError());

	// fichier, volume, systeme, processus
	IO_STATUS_BLOCK io;
	HANDLE f = CreateFileA("ntsys.tmp", GENERIC_READ | GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
	DWORD w;
	WriteFile(f, "123456789", 9, &w, NULL);
	static union { unsigned char b[2048]; long long align; } u;
	unsigned char *b = u.b;
	V(file(f, &io, b, sizeof u.b, 18) >= 0x80000000u);
	V(*(long long *)(b + 48));
	V(b[61]);
	V(*(DWORD *)(b + 96) > 0);
	V((ULONG)file(f, &io, b, 104, 18) == 0x80000005u);
	V(file(f, &io, b, 4, 8));
	V((*(DWORD *)b & 3));
	V(volume(f, &io, b, sizeof u.b, 4));
	V(*(DWORD *)b);
	V(volume(f, &io, b, sizeof u.b, 1));
	V(volume(f, &io, b, sizeof u.b, 3));
	V(*(DWORD *)(b + 16) * *(DWORD *)(b + 20) >= 512);
	V(volume(f, &io, b, sizeof u.b, 5));
	V(volume(f, &io, b, sizeof u.b, 7));
	CloseHandle(f);
	DeleteFileA("ntsys.tmp");
	SYSTEM_INFO info;
	GetSystemInfo(&info);
	ULONG len = 0;
	V(sys(0, b, sizeof(SYSTEM_BASIC_INFORMATION), &len));
	V(len == sizeof(SYSTEM_BASIC_INFORMATION));
	V(((SYSTEM_BASIC_INFORMATION *)b)->NumberOfProcessors == (char)info.dwNumberOfProcessors);
	V(sys(8, b, info.dwNumberOfProcessors * 48, &len));
	V(len == info.dwNumberOfProcessors * 48);
	uintptr_t basic[6];
	V(proc(GetCurrentProcess(), 0, basic, sizeof basic, &len));
	V(basic[4] == GetCurrentProcessId());
	V(basic[5] != 0);
	V(dos((NTSTATUS)0xc007006d));
	V(dos((NTSTATUS)0xc000014b));
	// une lecture vide d'un tube attend des octets sans les prendre
	HANDLE r, s;
	V(CreatePipe(&r, &s, NULL, 0));
	WriteFile(s, "x", 1, &w, NULL);
	V(ReadFile(r, b, 0, &w, NULL));
	DWORD avail = 0;
	PeekNamedPipe(r, NULL, 0, NULL, &avail, NULL);
	V(avail);
	return 0;
}
