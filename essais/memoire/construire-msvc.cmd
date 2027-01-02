@echo off
rem Programmes des mesures de memoire avec Visual C++. Usage : construire-msvc.cmd x86|x64 dossier
setlocal
set SRC=%~dp0
call "C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvarsall.bat" %1 >nul || exit /b 1
if not exist "%~2" mkdir "%~2"
cd /d "%~2"
cl /nologo /O2 /MT "%SRC%salut.c" >nul || exit /b 1
cl /nologo /O2 /MT "%SRC%tas.c" psapi.lib >nul || exit /b 1
cl /nologo /O2 /MT "%SRC%fenetre.c" user32.lib gdi32.lib >nul || exit /b 1
for %%n in (7 6 5 4 3 2 1 0) do call :dll %%n || exit /b 1
cl /nologo /O2 /MT "%SRC%dlls.c" dll0.lib >nul || exit /b 1
del *.obj *.exp
exit /b 0
:dll
set /a S=%1+1
set LIBS=
if %1 LSS 7 set LIBS=dll%S%.lib
cl /nologo /O2 /MT /LD /DNUMERO=%1 /DSUIVANTE=%S% /Fodll%1.obj "%SRC%mdll.c" /link /OUT:dll%1.dll %LIBS% >nul || exit /b 1
exit /b 0
