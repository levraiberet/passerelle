#!/bin/sh
# Programmes d'essai 32 bits, avec un MinGW i686. Usage : CC=i686-w64-mingw32-gcc CXX=... WINDRES=... sh construire32.sh <dossier>
set -eu
E=$(cd "$(dirname "$0")" && pwd) S=$(realpath "$1")
mkdir -p "$S"
F="-D_WIN32_WINNT=0x0A00 -O2 -static"
for p in console fils bac; do ${CC:-i686-w64-mingw32-gcc} $F "$E/$p.c" -o "$S/$p.exe"; done
${CXX:-i686-w64-mingw32-g++} $F "$E/excpp.cpp" -o "$S/excpp.exe"
${CC:-i686-w64-mingw32-gcc} $F "$E/seh32.c" -o "$S/seh.exe"
${CC:-i686-w64-mingw32-gcc} $F "$E/bac32.c" -o "$S/bac32.exe"
${CC:-i686-w64-mingw32-gcc} $F "$E/outils.c" -o "$S/outils.exe" -lcomctl32 -lgdi32 -lole32 -luuid
${WINDRES:-i686-w64-mingw32-windres} -c 65001 -I "$E" "$E/gui.rc" -O coff -o "$S/gui.res"
${CC:-i686-w64-mingw32-gcc} $F -mwindows "$E/gui.c" "$S/gui.res" -o "$S/gui.exe" -lcomdlg32 -lcomctl32
rm "$S/gui.res"
${CC:-i686-w64-mingw32-gcc} $F "$E/systeme.c" -o "$S/systeme.exe" -lpsapi
${CC:-i686-w64-mingw32-gcc} $F "$E/securite.c" -o "$S/securite.exe" -ladvapi32 -lbcrypt
${CC:-i686-w64-mingw32-gcc} $F "$E/ini.c" -o "$S/ini.exe"
${CC:-i686-w64-mingw32-gcc} $F "$E/cmd.c" -o "$S/interprete.exe"
${CC:-i686-w64-mingw32-gcc} $F "$E/lance.c" -o "$S/lance.exe"
${CC:-i686-w64-mingw32-gcc} $F "$E/reseau.c" -o "$S/reseau.exe" -lws2_32
${CC:-i686-w64-mingw32-gcc} $F "$E/web.c" -o "$S/web.exe" -lwinhttp
${CC:-i686-w64-mingw32-gcc} $F "$E/webinet.c" -o "$S/webinet.exe" -lwininet
${CC:-i686-w64-mingw32-gcc} $F "$E/son.c" -o "$S/son.exe" -lwinmm -lole32 -ldsound -ldinput8 -ldxguid -luuid
# sortie comparee a celle de Windows (essais/<nom>.attendu)
${WINDRES:-i686-w64-mingw32-windres} "$E/fond.rc" -O coff -o "$S/fond.res"
${CC:-i686-w64-mingw32-gcc} $F "$E/fond.c" "$S/fond.res" -o "$S/fond.exe" -lversion -lshlwapi -lole32 -lwinspool -lgdi32 -luserenv -lruntimeobject
rm "$S/fond.res"
${CC:-i686-w64-mingw32-gcc} $F "$E/ntsys.c" -o "$S/ntsys.exe"
${CC:-i686-w64-mingw32-gcc} $F "$E/afd.c" -o "$S/afd.exe" -lws2_32
${CC:-i686-w64-mingw32-gcc} $F "$E/apc.c" -o "$S/apc.exe" -lws2_32
${CC:-i686-w64-mingw32-gcc} $F "$E/certs.c" -o "$S/certs.exe" -lcrypt32 -lwintrust
${CC:-i686-w64-mingw32-gcc} $F "$E/dns.c" -o "$S/dns.exe" -ldnsapi -lws2_32
${CC:-i686-w64-mingw32-gcc} $F "$E/redirection.c" -o "$S/redirection.exe"
${CC:-i686-w64-mingw32-gcc} $F "$E/webasync.c" -o "$S/webasync.exe" -lwininet -lws2_32
${WINDRES:-i686-w64-mingw32-windres} -DBITS32 -I "$E" "$E/invoke.rc" -O coff -o "$S/invoke.res"
${CC:-i686-w64-mingw32-gcc} $F "$E/invoke.c" "$S/invoke.res" -o "$S/invoke.exe" -loleaut32 -lole32 -luuid
rm "$S/invoke.res"
${CC:-i686-w64-mingw32-gcc} $F "$E/ajouts.c" -o "$S/ajouts.exe" -lbcrypt -lshlwapi -lcomctl32 -lgdi32 -ladvapi32
for p in erreurs langues; do ${CC:-i686-w64-mingw32-gcc} $F "$E/$p.c" -o "$S/$p.exe"; done
