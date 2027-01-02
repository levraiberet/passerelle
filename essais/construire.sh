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
$G -O2 -static -D_WIN32_WINNT=0x0A00 -o $B/web.exe web.c -lwinhttp && $G -O2 -static -D_WIN32_WINNT=0x0A00 -o $B/webinet.exe webinet.c -lwininet && $G -O2 -static -o $B/webasync.exe webasync.c -lwininet -lws2_32
# sortie comparee a celle de Windows (essais/<nom>.attendu)
$R fond.rc -O coff -o $B/fond.res && $G -O2 -static -o $B/fond.exe fond.c $B/fond.res -lversion -lshlwapi -lole32 -lwinspool -lgdi32 -luserenv -lruntimeobject && rm $B/fond.res
$G -O2 -static -o $B/apc.exe apc.c -lws2_32 && $G -O2 -static -o $B/certs.exe certs.c -lcrypt32 -lwintrust && $G -O2 -static -o $B/dns.exe dns.c -ldnsapi -lws2_32 && $G -O2 -static -o $B/redirection.exe redirection.c
$R $([ "$X" = i686-w64-mingw32 ] && echo -DBITS32) -I . invoke.rc -O coff -o $B/invoke.res && $G -O2 -static -o $B/invoke.exe invoke.c $B/invoke.res -loleaut32 -lole32 -luuid && rm $B/invoke.res
$G -O2 -static -o $B/ntsys.exe ntsys.c && $G -O2 -static -o $B/afd.exe afd.c -lws2_32
$G -O2 -static -o $B/delphi.exe delphi.c -lgdi32
$G -O2 -static -o $B/ajouts.exe ajouts.c -lbcrypt -lshlwapi -lcomctl32 -lgdi32 -ladvapi32 && $G -O2 -static -o $B/erreurs.exe erreurs.c && $G -O2 -static -o $B/langues.exe langues.c
$G -O2 -static -o $B/attente.exe attente.c && $G -O2 -static -o $B/fuite.exe fuite.c && $G -O2 -static -o $B/perce.exe perce.c
$G -O2 -static -o $B/fils2.exe fils2.c -lpsapi && $G -O2 -static -o $B/vitesse.exe vitesse.c
$G -O2 -static -o $B/ntfichiers.exe ntfichiers.c && $G -O2 -static -o $B/chemins.exe chemins.c
$G -O2 -static -o $B/banc_fichiers.exe banc_fichiers.c
$G -O2 -static -o $B/banc_dessin.exe banc_dessin.c -lgdi32 -lmsimg32
$G -O2 -static -o $B/banc_d2d.exe banc_d2d.c -ld2d1 -ldwrite -lgdi32 -lole32 -ldxguid
$G -O2 -static -o $B/banc_son.exe banc_son.c -ldsound -ldxguid -lole32
$G -O2 -static -o $B/son.exe son.c -lwinmm -lole32 -ldsound -ldinput8 -ldxguid -luuid
# Go, s'il est la : sa bibliotheque standard parle beaucoup a ntdll, ws2_32 et crypt32
! command -v go > /dev/null || (cd go && CGO_ENABLED=0 GOOS=windows GOARCH=$([ "$X" = i686-w64-mingw32 ] && echo 386 || echo amd64) go build -trimpath -o "../$B/go.exe" .)
# Paquets d'essai (.msi et .cab, avec makecab et msi.dll de Windows) ; variante 32 bits si MSVC est la
if [ "$X" = x86_64-w64-mingw32 ] && command -v cygpath > /dev/null; then
	mkdir -p $B/msi && $G -O2 -static -s -o $B/msi/caexe.exe msi/caexe.c && $G -O2 -static -s -shared -o $B/msi/ca.dll msi/ca.c -lmsi && $G -O2 -static -s -o $B/msi/svc.exe msi/svc.c -ladvapi32 &&
	$G -O2 -static -s -o $B/msi/msiapi.exe msiapi.c -lmsi -ladvapi32 && { (cd msi && cmd //c '.\x86.cmd' "$(cygpath -w "../$B/msi")") || echo "pas de MSVC : paquet 32 bits absent"; python msi/fab.py $B/msi; }
fi
ls -l "$B"
