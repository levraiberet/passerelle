// Objets nommes entre deux programmes, liste des processus, surveillance de dossiers, flux, ports serie.
// La sortie doit etre la meme sous Windows et sous passerelle. Se lance dans un dossier vide.
#include <windows.h>
#include <stdio.h>
#include <tlhelp32.h>
#include <psapi.h>

#define OK(x) printf("%-46s %s\n", #x, (x) ? "oui" : "non")
#define V(x) printf("%-46s %ld\n", #x, (long)(x))

static int child(void) {
	HANDLE go = OpenEventA(EVENT_ALL_ACCESS, FALSE, "essai-beret-go"), fait = OpenEventW(EVENT_ALL_ACCESS, FALSE, L"essai-beret-fait");
	HANDLE mu = OpenMutexA(MUTEX_ALL_ACCESS, FALSE, "essai-beret-mu"), se = OpenSemaphoreA(SEMAPHORE_ALL_ACCESS, FALSE, "essai-beret-se");
	HANDLE map = OpenFileMappingA(FILE_MAP_ALL_ACCESS, FALSE, "essai-beret-map");
	if (!go || !fait || !mu || !se || !map) return 10;
	char *p = MapViewOfFile(map, FILE_MAP_ALL_ACCESS, 0, 0, 0);
	if (!p) return 11;
	DWORD r = WaitForSingleObject(mu, 0); // tenu par le pere
	if (WaitForSingleObject(go, 5000) != 0) return 12;
	strcat(p, " et le fils");
	ReleaseSemaphore(se, 2, NULL);
	SetEvent(fait);
	DWORD r2 = WaitForSingleObject(mu, 5000); // le pere le rend : on le prend et on finit sans le rendre
	return r == WAIT_TIMEOUT && r2 == WAIT_OBJECT_0 ? 7 : 13;
}
int main(int argc, char **argv) {
	setvbuf(stdout, NULL, _IONBF, 0);
	if (argc > 1 && !strcmp(argv[1], "fils")) return child();
	HANDLE go = CreateEventA(NULL, TRUE, FALSE, "essai-beret-go"), fait = CreateEventA(NULL, FALSE, FALSE, "essai-beret-fait");
	V(GetLastError());
	HANDLE again = CreateEventA(NULL, FALSE, TRUE, "essai-beret-go");
	V(GetLastError());
	OK(again != NULL);
	V(WaitForSingleObject(again, 0)); // l'etat initial du second appel est ignore
	CloseHandle(again);
	HANDLE mu = CreateMutexA(NULL, TRUE, "essai-beret-mu"), se = CreateSemaphoreA(NULL, 0, 4, "essai-beret-se");
	OK(mu && se);
	OK(CreateMutexA(NULL, FALSE, "essai-beret-go") == NULL);
	V(GetLastError());
	OK(OpenEventA(EVENT_ALL_ACCESS, FALSE, "essai-beret-absent") == NULL);
	V(GetLastError());
	OK(OpenFileMappingA(FILE_MAP_ALL_ACCESS, FALSE, "essai-beret-absent") == NULL);
	V(GetLastError());
	HANDLE map = CreateFileMappingA(INVALID_HANDLE_VALUE, NULL, PAGE_READWRITE, 0, 65536, "essai-beret-map");
	V(GetLastError());
	char *p = MapViewOfFile(map, FILE_MAP_ALL_ACCESS, 0, 0, 0);
	strcpy(p, "le pere");

	char cmd[600], self[520];
	GetModuleFileNameA(NULL, self, sizeof self);
	snprintf(cmd, sizeof cmd, "\"%s\" fils", self);
	STARTUPINFOA si = {sizeof si};
	PROCESS_INFORMATION pi;
	OK(CreateProcessA(NULL, cmd, NULL, NULL, TRUE, 0, NULL, NULL, &si, &pi));
	V(WaitForSingleObject(pi.hProcess, 300));

	// liste des processus
	HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
	PROCESSENTRY32 pe = {sizeof pe};
	int moi = 0, fils = 0;
	const char *nom = strrchr(self, '\\') + 1;
	for (BOOL b = Process32First(snap, &pe); b; b = Process32Next(snap, &pe)) {
		if (pe.th32ProcessID == GetCurrentProcessId()) moi = !_stricmp(pe.szExeFile, nom);
		if (pe.th32ProcessID == pi.dwProcessId) fils = !_stricmp(pe.szExeFile, nom) && pe.th32ParentProcessID == GetCurrentProcessId();
	}
	V(GetLastError());
	CloseHandle(snap);
	OK(moi); OK(fils);
	snap = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE, 0);
	MODULEENTRY32W me = {sizeof me};
	OK(Module32FirstW(snap, &me));
	printf("premier module : %ls\n", me.szModule);
	CloseHandle(snap);
	char q[520];
	DWORD qn = sizeof q;
	OK(QueryFullProcessImageNameA(GetCurrentProcess(), 0, q, &qn) && !_stricmp(q, self));
	OK(GetModuleBaseNameA(GetCurrentProcess(), NULL, q, sizeof q) && !_stricmp(q, nom));
	PROCESS_MEMORY_COUNTERS mc;
	OK(GetProcessMemoryInfo(GetCurrentProcess(), &mc, sizeof mc) && mc.WorkingSetSize > 100000);

	ReleaseMutex(mu);
	Sleep(50);
	SetEvent(go);
	V(WaitForSingleObject(fait, 5000));
	V(WaitForSingleObject(pi.hProcess, 5000));
	DWORD code;
	GetExitCodeProcess(pi.hProcess, &code);
	V(code);
	printf("memoire partagee : %s\n", p);
	V(WaitForSingleObject(se, 0)); V(WaitForSingleObject(se, 0)); V(WaitForSingleObject(se, 0));
	V(WaitForSingleObject(mu, 1000)); // abandonne par le fils : 128
	OK(ReleaseMutex(mu));
	OK(!ReleaseMutex(mu));
	V(GetLastError());
	CloseHandle(mu); CloseHandle(se); CloseHandle(go); CloseHandle(fait);
	UnmapViewOfFile(p); CloseHandle(map);
	OK(OpenFileMappingA(FILE_MAP_ALL_ACCESS, FALSE, "essai-beret-map") == NULL);

	// travaux : les processus sont tues a la fermeture
	HANDLE job = CreateJobObjectA(NULL, NULL);
	JOBOBJECT_EXTENDED_LIMIT_INFORMATION li = {0};
	li.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
	OK(job && SetInformationJobObject(job, JobObjectExtendedLimitInformation, &li, sizeof li));

	// surveillance de dossiers
	CreateDirectoryA("vu", NULL);
	HANDLE ch = FindFirstChangeNotificationA("vu", FALSE, FILE_NOTIFY_CHANGE_FILE_NAME);
	OK(ch != INVALID_HANDLE_VALUE);
	V(WaitForSingleObject(ch, 50));
	HANDLE f = CreateFileA("vu\\a.txt", GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
	CloseHandle(f);
	V(WaitForSingleObject(ch, 2000));
	OK(FindNextChangeNotification(ch));
	V(WaitForSingleObject(ch, 50));
	OK(FindCloseChangeNotification(ch));
	HANDLE dir = CreateFileA("vu", FILE_LIST_DIRECTORY, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OVERLAPPED, NULL);
	OVERLAPPED ov = {0};
	ov.hEvent = CreateEventA(NULL, TRUE, FALSE, NULL);
	static DWORD buf[1024];
	OK(ReadDirectoryChangesW(dir, buf, sizeof buf, TRUE, FILE_NOTIFY_CHANGE_FILE_NAME | FILE_NOTIFY_CHANGE_DIR_NAME, NULL, &ov, NULL));
	V(WaitForSingleObject(ov.hEvent, 50));
	CreateDirectoryA("vu\\sous", NULL);
	V(WaitForSingleObject(ov.hEvent, 2000));
	DWORD got = 0;
	OK(GetOverlappedResult(dir, &ov, &got, FALSE) && got > 0);
	FILE_NOTIFY_INFORMATION *fi = (void *)buf;
	printf("action %lu : %.*ls\n", fi->Action, (int)(fi->FileNameLength / 2), fi->FileName);
	CloseHandle(dir);

	// flux, deplacement, tube
	WIN32_FIND_STREAM_DATA sd;
	HANDLE st = FindFirstStreamW(L"vu\\a.txt", FindStreamInfoStandard, &sd, 0);
	OK(st != INVALID_HANDLE_VALUE);
	printf("flux %ls %lld\n", sd.cStreamName, sd.StreamSize.QuadPart);
	OK(!FindNextStreamW(st, &sd));
	V(GetLastError());
	FindClose(st);
	OK(MoveFileWithProgressA("vu\\a.txt", "vu\\b.txt", NULL, NULL, 0));
	OK(GetFileAttributesA("vu\\b.txt") != INVALID_FILE_ATTRIBUTES);
	HANDLE r, w;
	CreatePipe(&r, &w, NULL, 0);
	BY_HANDLE_FILE_INFORMATION bi;
	DWORD ecrit;
	WriteFile(w, "abcd", 4, &ecrit, NULL);
	OK(GetFileInformationByHandle(r, &bi));
	printf("tube : attributs %lx taille %lu liens %lu\n", bi.dwFileAttributes, bi.nFileSizeLow, bi.nNumberOfLinks);

	// port serie
	OK(CreateFileA("\\\\.\\COM19", GENERIC_READ, 0, NULL, OPEN_EXISTING, 0, NULL) == INVALID_HANDLE_VALUE);
	V(GetLastError());
	DCB dcb;
	OK(!GetCommState(r, &dcb));

	// volumes
	char v[64];
	OK(GetVolumeNameForVolumeMountPointA("C:\\", v, sizeof v) && !strncmp(v, "\\\\?\\Volume{", 11));
	wchar_t vp[64];
	OK(GetVolumePathNameW(L"C:\\Windows\\System32", vp, 64));
	printf("volume : %ls\n", vp);
	DeleteFileA("vu\\b.txt"); RemoveDirectoryA("vu\\sous"); RemoveDirectoryA("vu");
	printf("fin\n");
	return 0;
}
