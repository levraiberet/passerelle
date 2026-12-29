#!/bin/sh
# Essais 3D (OpenGL, Direct3D 9 et 11), sur le PC : MinGW-w64 et fxc du SDK Windows. Rien n'est affiche.
set -eu
cd "$(dirname "$0")"
mkdir -p ../bin
FXC=${FXC:-$(ls "/c/Program Files (x86)/Windows Kits/10/bin/"*/x64/fxc.exe | tail -1)}
for f in *.hlsl; do
	[ -f "$f" ] || continue
	n=${f%.hlsl}
	v=5_0
	case $n in *9) v=3_0 ;; t10) v=4_0 ;; esac
	for e in $(grep -oE '\b[vpgc]s(_[a-z0-9]+)?\(' "$f" | tr -d '(' | sort -u); do
		w=$v
		case $e in *_deux) w=2_0 ;; esac
		MSYS2_ARG_CONV_EXCL='*' "$FXC" /nologo /T ${e%%_*}_$w /E $e /Fh ${n}_$e.h /Vn ${n}_$e $f > /dev/null
	done
done
[ -f gl.c ] && x86_64-w64-mingw32-gcc -O2 -s gl.c -o ../bin/gl.exe -lopengl32 -lgdi32
[ ! -f d3d11.c ] || x86_64-w64-mingw32-gcc -O2 -s d3d11.c -o ../bin/d3d11.exe -ld3d11 -ldxgi -ldxguid
[ ! -f d3d9.c ] || x86_64-w64-mingw32-gcc -O2 -s d3d9.c -o ../bin/d3d9.exe -ld3d9
[ ! -f d3d11cs.c ] || x86_64-w64-mingw32-gcc -O2 -s d3d11cs.c -o ../bin/d3d11cs.exe -ld3d11 -ldxguid
[ ! -f d3d10.c ] || x86_64-w64-mingw32-gcc -O2 -s d3d10.c -o ../bin/d3d10.exe -ld3d10 -ldxgi -ldxguid
[ ! -f d2d.c ] || x86_64-w64-mingw32-gcc -O2 -s d2d.c -o ../bin/d2d.exe -ld2d1 -ldwrite -lgdi32 -lole32 -ldxguid
[ ! -f d2d11.cpp ] || x86_64-w64-mingw32-g++ -O2 -s -static -Wno-narrowing d2d11.cpp -o ../bin/d2d11.exe -ld2d1 -ld3d11 -ldxgi -lgdi32 -lole32 -ldxguid
ls -l ../bin/*.exe
