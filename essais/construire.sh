#!/bin/sh
# Sur le PC (MinGW, UCRT) : construit les programmes d'essai dans essais/bin.
# CIBLE=i686 B=bin32 : la meme chose en 32 bits.
cd "$(dirname "$0")" && B=${B:-bin} && mkdir -p "$B" || exit 1
X=${CIBLE:-x86_64}-w64-mingw32 G=$X-gcc
R=$(command -v $X-windres || echo windres)
$G -O2 -static -o $B/console.exe console.c && $G -O2 -static -o $B/fils.exe fils.c && $X-g++ -O2 -static -o $B/excpp.exe excpp.cpp && $G -O2 -o $B/seh.exe seh.c 2>/dev/null && $G -O2 -static -o $B/bac.exe bac.c
$R -c 65001 gui.rc -O coff -o $B/gui.res && $G -O2 -static -mwindows -o $B/gui.exe gui.c $B/gui.res -lcomdlg32 -lcomctl32 && rm $B/gui.res
$G -O2 -static -D_WIN32_WINNT=0x0A00 -o $B/outils.exe outils.c -lcomctl32 -lgdi32 -lole32 -luuid
$G -O2 -static -D_WIN32_WINNT=0x0A00 -o $B/systeme.exe systeme.c -lpsapi && $G -O2 -static -o $B/securite.exe securite.c -ladvapi32 -lbcrypt && $G -O2 -static -o $B/ini.exe ini.c && $G -O2 -static -o $B/interprete.exe cmd.c
$G -O2 -static -D_WIN32_WINNT=0x0A00 -o $B/lance.exe lance.c && $G -O2 -static -D_WIN32_WINNT=0x0A00 -o $B/reseau.exe reseau.c -lws2_32
# HTTPS : contre le serveur local (python3 tls/serveur.py <certs>), certificats de tls/certificats.sh
$G -O2 -static -D_WIN32_WINNT=0x0A00 -o $B/web.exe web.c -lwinhttp && $G -O2 -static -D_WIN32_WINNT=0x0A00 -o $B/webinet.exe webinet.c -lwininet
$G -O2 -static -o $B/delphi.exe delphi.c -lgdi32
$G -O2 -static -o $B/attente.exe attente.c && $G -O2 -static -o $B/fuite.exe fuite.c
$G -O2 -static -o $B/fils2.exe fils2.c -lpsapi && $G -O2 -static -o $B/vitesse.exe vitesse.c
$G -O2 -static -o $B/ntfichiers.exe ntfichiers.c && $G -O2 -static -o $B/chemins.exe chemins.c
# Go, s'il est la : sa bibliotheque standard parle beaucoup a ntdll, ws2_32 et crypt32
! command -v go > /dev/null || (cd go && CGO_ENABLED=0 GOOS=windows GOARCH=$([ "$X" = i686-w64-mingw32 ] && echo 386 || echo amd64) go build -trimpath -o "../$B/go.exe" .)
ls -l "$B"
