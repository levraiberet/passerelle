// Service d'essai : note son demarrage et son arret dans le fichier donne dans la ligne de commande.
#include <windows.h>
#include <stdio.h>
static SERVICE_STATUS_HANDLE sh;
static HANDLE stop;
static char journal[MAX_PATH];
static void note(const char *s) { FILE *f = fopen(journal, "a"); if (f) { fprintf(f, "%s\n", s); fclose(f); } }
static void etat(DWORD s) {
	SERVICE_STATUS st = {SERVICE_WIN32_OWN_PROCESS, s, s == SERVICE_RUNNING ? SERVICE_ACCEPT_STOP : 0, 0, 0, 0, 0};
	SetServiceStatus(sh, &st);
}
static void WINAPI controle(DWORD c) { if (c == SERVICE_CONTROL_STOP) { etat(SERVICE_STOP_PENDING); SetEvent(stop); } }
static void WINAPI principal(DWORD argc, char **argv) {
	(void)argc;
	sh = RegisterServiceCtrlHandlerA(argv[0], controle);
	if (!sh) return;
	stop = CreateEventA(NULL, TRUE, FALSE, NULL);
	note("demarre");
	etat(SERVICE_RUNNING);
	WaitForSingleObject(stop, 60000);
	note("arrete");
	etat(SERVICE_STOPPED);
}
int main(int argc, char **argv) {
	snprintf(journal, sizeof journal, "%s", argc > 1 ? argv[1] : "svc.log");
	SERVICE_TABLE_ENTRYA t[] = {{(char *)"BeretEssaiSvc", principal}, {NULL, NULL}};
	if (!StartServiceCtrlDispatcherA(t)) { printf("pas lance par le gestionnaire : %lu\n", GetLastError()); return 3; }
	return 0;
}
