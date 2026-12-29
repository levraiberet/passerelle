@echo off
rem Visual C++ (Build Tools) : essais COM, dossiers, registre, fils et langues, en 64 et 32 bits, et la sortie du vrai Windows.
rem Usage : com.cmd [essai...]   (par defaut tous ceux qui existent) ; sorties dans bin\com\<essai><bits>.attendu
cd /d "%~dp0"
if not exist bin\com\tmp mkdir bin\com\tmp
set V=%ProgramFiles(x86)%\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build
set L=%*
if "%L%"=="" set L=com dossiers registre pool langue wow stock
for %%b in (64 32) do (
setlocal
call "%V%\vcvars%%b.bat" >nul
for %%n in (%L%) do if exist %%n.c cl /nologo /O2 /MT /utf-8 /W0 %%n.c /Fobin\com\ /Febin\com\%%n%%b.exe >nul || cl /nologo /O2 /MT /utf-8 /W0 %%n.c /Fobin\com\ /Febin\com\%%n%%b.exe
if exist stock.idl midl /nologo /tlb bin\com\stock.tlb /h bin\com\tmp\stock.h /iid bin\com\tmp\stock_i.c /proxy bin\com\tmp\p.c /dlldata bin\com\tmp\d.c stock.idl >nul
if exist comsrv.c cl /nologo /O2 /MT /utf-8 /W0 /LD comsrv.c /Fobin\com\ /Febin\com\comsrv%%b.dll >nul
endlocal
)
del /q bin\com\*.obj bin\com\*.lib bin\com\*.exp 2>nul
pushd bin\com\tmp
for %%n in (%L%) do for %%b in (64 32) do if exist ..\%%n%%b.exe ..\%%n%%b.exe > ..\%%n%%b.attendu
popd
rmdir /s /q bin\com\tmp
