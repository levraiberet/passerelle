@echo off
rem Essais 3D en 32 et 64 bits avec les Build Tools de Visual C++, memes sources et meme compilateur, pour comparer les
rem images. Usage : construire32.cmd <dossier des en-tetes Khronos (GL\glext.h, KHR\khrplatform.h)> <dossier de sortie>
setlocal
cd /d "%~dp0"
set H=%~f1
set S=%~f2
set V=%ProgramFiles(x86)%\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build
for %%a in (32 64) do (
	if not exist "%S%\%%a" mkdir "%S%\%%a"
	setlocal
	call "%V%\vcvars%%a.bat" >nul
	for %%f in (gl gl32 d3d9 d3d11 d3d11cs d3d10) do if exist %%f.c cl /nologo /O2 /MT /I"%H%" %%f.c /Fo"%S%\%%a\\" /Fe"%S%\%%a\%%f.exe" /link opengl32.lib gdi32.lib user32.lib d3d9.lib d3d11.lib d3d10.lib dxgi.lib dxguid.lib
	del "%S%\%%a\*.obj"
	endlocal
)
