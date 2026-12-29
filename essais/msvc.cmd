@echo off
rem Visual C++ (Build Tools) : le meme essai avec chaque format d'exceptions, bibliotheque C dans une DLL (md) ou incluse (mt).
cd /d "%~dp0"
if not exist bin\msvc mkdir bin\msvc
set V=%ProgramFiles(x86)%\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build
setlocal & call "%V%\vcvars64.bat" >nul
cl /nologo /O2 /EHsc /MD msvc.cpp /Fobin\msvc\ /Febin\msvc\md64-4.exe
cl /nologo /O2 /EHsc /MD /d2FH4- msvc.cpp /Fobin\msvc\ /Febin\msvc\md64-3.exe
cl /nologo /Od /EHa /MD msvc.cpp /Fobin\msvc\ /Febin\msvc\md64-lent.exe
cl /nologo /O2 /EHsc /MT msvc.cpp /Fobin\msvc\ /Febin\msvc\mt64.exe
cl /nologo /O2 /EHsc /MD /std:c++20 msvcp-flux.cpp /Fobin\msvc\ /Febin\msvc\cpp64-flux.exe
cl /nologo /O2 /EHsc /MD /std:c++20 msvcp-exc.cpp /Fobin\msvc\ /Febin\msvc\cpp64-exc.exe
cl /nologo /O2 /EHsc /MD /std:c++20 msvcp-fils.cpp /Fobin\msvc\ /Febin\msvc\cpp64-fils.exe
cl /nologo /O2 /EHsc /MD /std:c++20 msvcp-divers.cpp /Fobin\msvc\ /Febin\msvc\cpp64-divers.exe
cl /nologo /O2 /EHsc /MD /std:c++20 msvcp-texte.cpp /Fobin\msvc\ /Febin\msvc\cpp64-texte.exe
cl /nologo /O2 /EHsc /MD /std:c++20 msvcp-langue.cpp /Fobin\msvc\ /Febin\msvc\cpp64-langue.exe
cl /nologo /O2 /EHsc /MD /std:c++20 msvcp-facettes.cpp /Fobin\msvc\ /Febin\msvc\cpp64-facettes.exe
cl /nologo /O2 /EHs /MD /std:c++20 msvcp-rappel.cpp /Fobin\msvc\ /Febin\msvc\cpp64-rappel.exe user32.lib
endlocal
setlocal & call "%V%\vcvars32.bat" >nul
cl /nologo /O2 /EHsc /MD msvc.cpp /Fobin\msvc\ /Febin\msvc\md32.exe
cl /nologo /O2 /EHsc /MT msvc.cpp /Fobin\msvc\ /Febin\msvc\mt32.exe
cl /nologo /O2 /EHsc /MD /std:c++20 msvcp-flux.cpp /Fobin\msvc\ /Febin\msvc\cpp32-flux.exe
cl /nologo /O2 /EHsc /MD /std:c++20 msvcp-exc.cpp /Fobin\msvc\ /Febin\msvc\cpp32-exc.exe
cl /nologo /O2 /EHsc /MD /std:c++20 msvcp-fils.cpp /Fobin\msvc\ /Febin\msvc\cpp32-fils.exe
cl /nologo /O2 /EHsc /MD /std:c++20 msvcp-divers.cpp /Fobin\msvc\ /Febin\msvc\cpp32-divers.exe
cl /nologo /O2 /EHsc /MD /std:c++20 msvcp-texte.cpp /Fobin\msvc\ /Febin\msvc\cpp32-texte.exe
cl /nologo /O2 /EHsc /MD /std:c++20 msvcp-langue.cpp /Fobin\msvc\ /Febin\msvc\cpp32-langue.exe
cl /nologo /O2 /EHsc /MD /std:c++20 msvcp-facettes.cpp /Fobin\msvc\ /Febin\msvc\cpp32-facettes.exe
cl /nologo /O2 /EHs /MD /std:c++20 msvcp-rappel.cpp /Fobin\msvc\ /Febin\msvc\cpp32-rappel.exe user32.lib
endlocal
del bin\msvc\*.obj
rem sortie attendue : celle du vrai Windows (dans un dossier jetable, les essais creent des fichiers)
if not exist bin\msvc\tmp mkdir bin\msvc\tmp
pushd bin\msvc\tmp
for %%f in (..\cpp*.exe) do %%f < ..\..\..\msvcp.entree > ..\%%~nf.attendu 2>nul
popd
rmdir /s /q bin\msvc\tmp
