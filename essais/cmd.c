// cmd.exe : system(), _popen, .bat, CreateProcess avec redirections. Sortie a comparer avec Windows.
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void file(const char *name, const char *text) {
	FILE *f = fopen(name, "wb");
	for (; *text; text++) { if (*text == '\n') fputc('\r', f); fputc(*text, f); }
	fclose(f);
}
static void sys(const char *c) {
	printf("--- %s\n", c);
	fflush(stdout);
	int r = system(c);
	printf("=%d\n", r);
}
static const char *main_bat =
	"@echo off\n"
	"echo debut\n"
	"echo.\n"
	"echo   deux espaces  \n"
	"echo a^&b \"c&d\" 100%% fini\n"
	"set NOM=Beret\n"
	"set \"AVEC=val avec espace\"\n"
	"echo %NOM% [%AVEC%] [%INCONNUE%]\n"
	"echo %NOM:~1,3% %NOM:~-2% %NOM:er=ER%\n"
	"set /a X=2+3*4, Y=(X-4)%%3\n"
	"echo %X% %Y%\n"
	"set /a X+=0x10\n"
	"set /a X\n"
	"echo.\n"
	"if \"%NOM%\"==\"Beret\" (echo egal) else (echo different)\n"
	"if /i %NOM%==BERET echo sans casse\n"
	"if not defined RIEN echo pas defini\n"
	"if %X% GTR 9 echo grand\n"
	"if exist fils.bat (\n"
	"  echo existe\n"
	"  set Z=1\n"
	") else echo absent\n"
	"for %%i in (un deux \"trois quatre\") do echo [%%i] [%%~i]\n"
	"for /l %%n in (1,2,7) do @echo n=%%n\n"
	"for /f \"tokens=1,3* delims=;\" %%a in (donnees.txt) do echo %%a+%%b+%%c\n"
	"for /f \"usebackq skip=1\" %%a in (\"donnees.txt\") do echo ligne %%a\n"
	"for /f \"delims=\" %%l in ('echo sortie de commande') do set VU=%%l\n"
	"echo %VU%\n"
	"for %%f in (*.bat) do echo %%~nxf %%~xf\n"
	"set K=avant\n"
	"(set K=apres\n"
	" echo bloc %K%)\n"
	"echo ensuite %K%\n"
	"setlocal enabledelayedexpansion\n"
	"set S=\n"
	"for %%i in (a b c) do set S=!S!%%i\n"
	"echo S=!S!\n"
	"endlocal\n"
	"echo S=[%S%]\n"
	"call :f alpha \"beta gamma\"\n"
	"echo retour %errorlevel% %R%\n"
	"call fils.bat p1 p2\n"
	"echo fils %errorlevel% %DU_FILS%\n"
	"ver >nul && echo ok || echo ko\n"
	"dir absent.xyz >nul 2>&1 || echo echec %errorlevel%\n"
	"echo un> s.txt\n"
	"echo deux >> s.txt\n"
	"type s.txt\n"
	"md sous\\plus\n"
	"copy s.txt sous\\plus\\c.txt >nul\n"
	"ren sous\\plus\\c.txt d.txt\n"
	"if exist sous\\plus\\d.txt echo renomme\n"
	"dir /b sous\\plus\n"
	"move sous\\plus\\d.txt sous\\e.txt >nul\n"
	"dir /b sous\n"
	"del sous\\e.txt\n"
	"if not exist sous\\e.txt echo efface\n"
	"rd /s /q sous\n"
	"if not exist sous echo dossier efface\n"
	"type donnees.txt | findstr /i BLEU\n"
	"type donnees.txt | find /c \";\"\n"
	"(echo zebre&echo abeille&echo mouton) | sort\n"
	"echo abc | findstr /v abc\n"
	"echo code %errorlevel%\n"
	"pushd .\n"
	"md p\n"
	"cd p\n"
	"for %%d in (.) do echo dans %%~nxd\n"
	"popd\n"
	"rd p\n"
	"set /p REP=question <reponse.txt\n"
	"echo.\n"
	"echo %REP%\n"
	"goto :suite\n"
	"echo saute\n"
	":suite\n"
	"echo %~n0 %~x0\n"
	"shift\n"
	"echo %0 %1 %*\n"
	"exit /b 7\n"
	":f\n"
	"echo f: %1 %2 %~2 [%*]\n"
	"set R=fait\n"
	"exit /b 3\n";

int main(void) {
	system("if exist cmdt rd /s /q cmdt");
	CreateDirectoryA("cmdt", NULL);
	SetCurrentDirectoryA("cmdt");
	file("donnees.txt", "rouge;1;vif;tres vif\nbleu;2;ciel;pale et doux\n;commentaire\nvert;3;pomme;acide\n");
	file("reponse.txt", "quarante deux\n");
	file("fils.bat", "@echo off\necho fils %1 %2 %NOM%\nset DU_FILS=oui\nexit /b 5\n");
	file("main.bat", main_bat);
	file("echo.cmd", "echo visible\n@echo muet\n");

	sys("main.bat x y");
	sys("cmd /c exit 3");
	sys("echo bonjour le monde");
	sys("echo a && echo b || echo c");
	sys("exit 1 || echo pas la");
	sys("cd . & echo apres");
	sys("set V=1& echo %V%");
	sys("commandeinexistante 2>nul");
	sys("\"fils.bat\" \"un deux\" trois");
	sys("call fils.bat");
	sys("fils.bat & echo pas affiche");
	sys("echo x | findstr y");
	sys("for %i in (1 2 3) do @echo %i");
	sys("if 1==1 (echo oui) else (echo non)");

	SetEnvironmentVariableA("NOM", "du parent");
	sys("echo %NOM%");
	sys("fils.bat env");

	printf("--- popen\n");
	fflush(stdout);
	FILE *p = _popen("type donnees.txt", "r");
	char line[256];
	int n = 0;
	while (p && fgets(line, sizeof line, p)) printf("%d: %s", ++n, line);
	printf("=%d\n", p ? _pclose(p) : -1);
	fflush(stdout);
	p = _popen("sort", "w");
	fputs("poire\ncoing\nananas\n", p);
	printf("=%d\n", _pclose(p));

	printf("--- CreateProcess\n");
	SECURITY_ATTRIBUTES sa = {sizeof sa, NULL, TRUE};
	HANDLE r, w;
	CreatePipe(&r, &w, &sa, 0);
	SetHandleInformation(r, HANDLE_FLAG_INHERIT, 0);
	STARTUPINFOA si = {sizeof si};
	si.dwFlags = STARTF_USESTDHANDLES;
	si.hStdOutput = w;
	si.hStdError = w;
	PROCESS_INFORMATION pi;
	char cmd[] = "cmd.exe /c \"echo %A% %B% && exit 9\"";
	char env[] = "A=alpha\0B=b e\0SystemRoot=C:\\Windows\0";
	BOOL ok = CreateProcessA(NULL, cmd, NULL, NULL, TRUE, 0, env, NULL, &si, &pi);
	CloseHandle(w);
	DWORD got, code = 0;
	while (ok && ReadFile(r, line, sizeof line - 1, &got, NULL) && got) { line[got] = 0; fputs(line, stdout); }
	if (ok) { WaitForSingleObject(pi.hProcess, INFINITE); GetExitCodeProcess(pi.hProcess, &code); }
	printf("ok=%d code=%lu\n", ok, code);
	sys("echo.cmd > vu.txt");
	sys("findstr /x /c:\"muet\" /c:\"visible\" vu.txt"); // la ligne d'invite cite le dossier courant
	SetCurrentDirectoryA("..");
	system("rd /s /q cmdt");
	return 0;
}
