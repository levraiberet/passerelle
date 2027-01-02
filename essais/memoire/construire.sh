#!/bin/sh
# Programmes des mesures de memoire. Usage : construire.sh <dossier>   (CIBLE=i686 pour le 32 bits, MinGW)
set -eu
E=$(cd "$(dirname "$0")" && pwd); mkdir -p "$1"; S=$(cd "$1" && pwd)
X=${CIBLE:-x86_64}-w64-mingw32; G=${CC:-$X-gcc}
$G -O2 -o "$S/salut.exe" "$E/salut.c"
$G -O2 -o "$S/tas.exe" "$E/tas.c" -lpsapi
$G -O2 -o "$S/fenetre.exe" "$E/fenetre.c" -lgdi32 -luser32
for n in 7 6 5 4 3 2 1 0; do
	L=; [ $n = 7 ] || L="$S/dll$((n+1)).dll"
	$G -O2 -shared -s -DNUMERO=$n -DSUIVANTE=$((n+1)) -o "$S/dll$n.dll" "$E/mdll.c" $L
done
$G -O2 -o "$S/dlls.exe" "$E/dlls.c" "$S/dll0.dll"
