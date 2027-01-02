@echo off
rem Programmes d'essai des paquets en 32 bits avec MSVC : x86.cmd <dossier de sortie>
call "C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvarsamd64_x86.bat" >nul || exit /b 1
cd /d "%~dp0"
cl /nologo /O2 /MT /LD /Fo"%~1\\" /Fe"%~1\ca32.dll" ca.c msi.lib || exit /b 1
cl /nologo /O2 /MT /Fo"%~1\\" /Fe"%~1\caexe32.exe" caexe.c || exit /b 1
cl /nologo /O2 /MT /Fo"%~1\\" /Fe"%~1\svc32.exe" svc.c advapi32.lib || exit /b 1
cl /nologo /O2 /MT /Fo"%~1\\" /Fe"%~1\msiapi32.exe" ..\msiapi.c msi.lib advapi32.lib || exit /b 1
del "%~1\*.obj" "%~1\*.lib" "%~1\*.exp" 2>nul
