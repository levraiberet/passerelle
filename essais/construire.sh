#!/bin/sh
# Sur le PC (MinGW, UCRT) : construit les programmes d'essai dans essais/bin.
cd "$(dirname "$0")" && mkdir -p bin || exit 1
G=x86_64-w64-mingw32-gcc
$G -O2 -static -o bin/console.exe console.c && $G -O2 -static -o bin/fils.exe fils.c && x86_64-w64-mingw32-g++ -O2 -static -o bin/excpp.exe excpp.cpp && $G -O2 -o bin/seh.exe seh.c 2>/dev/null && $G -O2 -static -o bin/bac.exe bac.c
windres -c 65001 gui.rc -O coff -o bin/gui.res && $G -O2 -static -mwindows -o bin/gui.exe gui.c bin/gui.res -lcomdlg32 -lcomctl32 && rm bin/gui.res
$G -O2 -static -D_WIN32_WINNT=0x0A00 -o bin/outils.exe outils.c -lcomctl32 -lgdi32 -lole32 -luuid
$G -O2 -static -D_WIN32_WINNT=0x0A00 -o bin/systeme.exe systeme.c -lpsapi && $G -O2 -static -o bin/securite.exe securite.c -ladvapi32 -lbcrypt && $G -O2 -static -o bin/ini.exe ini.c && $G -O2 -static -o bin/interprete.exe cmd.c
$G -O2 -static -D_WIN32_WINNT=0x0A00 -o bin/lance.exe lance.c && $G -O2 -static -D_WIN32_WINNT=0x0A00 -o bin/reseau.exe reseau.c -lws2_32
# HTTPS : contre le serveur local (python3 tls/serveur.py <certs>), certificats de tls/certificats.sh
$G -O2 -static -D_WIN32_WINNT=0x0A00 -o bin/web.exe web.c -lwinhttp && $G -O2 -static -D_WIN32_WINNT=0x0A00 -o bin/webinet.exe webinet.c -lwininet
$G -O2 -static -o bin/delphi.exe delphi.c -lgdi32
$G -O2 -static -o bin/attente.exe attente.c && $G -O2 -static -o bin/fuite.exe fuite.c
ls -l bin
