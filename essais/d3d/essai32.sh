#!/bin/sh
# La 3D des programmes 32 bits comparee au 64 bits, sans ecran ni carte graphique (llvmpipe).
# Usage : essai32.sh <dossier des binaires> <dossier des .exe (32/ et 64/, voir construire32.cmd)> [dossier de travail]
#   binaires : passerelle32, passerelle-gl et, si present, compositeur (images affichees dans la fenetre).
# Mesa vient des logiciels : MESA=<racine Alpine avec Mesa> (defaut ~/beretos/atelier/racine, lue seulement).
# Compositeur, dans la racine de build.sh, avec les sources de ce dossier :
#   X=/usr/share/wayland-protocols/stable/xdg-shell/xdg-shell.xml
#   wayland-scanner server-header $X xdg-shell-serveur.h ; wayland-scanner private-code $X xdg-shell-code.c
#   gcc -static -O2 -s -o compositeur compositeur.c xdg-shell-code.c -lwayland-server -lffi
set -eu
B=$(realpath "$1") E=$(realpath "$2") T=${3:-$(mktemp -d)} MESA=${MESA:-$HOME/beretos/atelier/racine}
mkdir -p "$T/w" && T=$(realpath "$T")
cp "$B/passerelle32" "$B/passerelle-gl" "$T/w/"
[ ! -f "$B/compositeur" ] || cp "$B/compositeur" "$T/w/"
[ ! -f "$B/ui.ttf" ] || cp "$B/ui.ttf" "$T/w/"
cp -r "$E/32" "$E/64" "$T/w/"
cat > "$T/w/dedans.sh" <<'FIN'
export PASSERELLE_C=/tmp/c BUREAU_DATA=/essai
ok=0 ko=0
bon() { ok=$((ok+1)); echo "ok   $1"; }
rate() { ko=$((ko+1)); echo "RATE $1"; }
garde() { grep -vE "GetProc|ExitProcess|MESA|police|Wayland|Failed to create|bureau d.essai" "$1"; }
# lance <dossier> <32|64> <programme> [arguments]
lance() {
	d=$1 b=$2 n=$3; shift 3
	mkdir -p /essai/$d && cd /essai/$d || return 1
	if [ $b = 64 ]; then export PASSERELLE_GL=/essai/passerelle-gl; p=/essai/passerelle-gl; else unset PASSERELLE_GL; p=/essai/passerelle32; fi
	if [ -n "${BUREAU:-}" ]; then timeout 100 /essai/compositeur . $p /essai/$b/$n.exe "$@" > log 2>&1
	else timeout 100 $p /essai/$b/$n.exe "$@" > log 2>&1; fi
}
for n in gl d3d9 d3d10 d3d11 d3d11cs gl32; do
	[ -f 32/$n.exe ] || continue
	lance r/${n}64 64 $n; c64=$?
	lance r/${n}32 32 $n; c32=$?
	cd /essai/r
	dif=$(for f in ${n}64/*.bmp; do [ -f "$f" ] && { cmp -s $f ${n}32/${f#*/} || echo ${f#*/}; }; done)
	garde ${n}64/log > a; garde ${n}32/log > b
	if [ $c64 = 0 ] && [ $c32 = 0 ] && cmp -s a b && [ -z "$dif" ]; then bon "$n : sortie et images identiques en 32 et 64 bits"
	else rate "$n (code $c64/$c32) $dif"; diff a b | head -10; fi
	cd /essai
done
if [ -x compositeur ]; then # images montrees dans la fenetre : sous-surface, puis toile (fenetre a menus)
	export BUREAU=1
	for a in "" menu; do
		lance f/gl64$a 64 gl montre images=20 libre $a; c64=$?
		lance f/gl32$a 32 gl montre images=20 libre $a; c32=$?
		cd /essai/f
		v=vue; [ -z "$a" ] || v=fenetre
		if [ $c64 = 0 ] && [ $c32 = 0 ] && cmp -s gl64$a/$v.bmp gl32$a/$v.bmp; then bon "image montree ($v) identique"; else rate "image montree ($v) (code $c64/$c32)"; fi
		grep -h "bureau d" gl64$a/log gl32$a/log
		cd /essai
	done
	unset BUREAU
fi
# sans serveur 3D : les memes refus qu'avant, pas de plantage
mkdir -p r/sans && cd r/sans
PASSERELLE_GL=non timeout 60 /essai/passerelle32 /essai/32/gl.exe > log 2>&1
if [ $? = 1 ] && grep -q "echec contexte" log; then bon "sans serveur 3D : contexte refuse"; else rate "sans serveur 3D"; head -5 log; fi
cd /essai
echo "$ok reussis, $ko rates"
[ $ko = 0 ]
FIN
unshare -Urmpf --mount-proc sh -c '
R=$1/racine A=$2
mkdir -p $R && mount -t tmpfs none $R && cd $R && mkdir usr etc proc dev sys tmp essai data root run
mount --rbind $A/usr usr; mount --rbind $A/etc etc; mount --rbind /proc proc; mount --rbind /dev dev; mount --rbind /sys sys
for l in bin lib sbin lib64; do if [ -L $A/$l ]; then ln -s $(readlink $A/$l) $l; elif [ -d $A/$l ]; then mkdir $l; mount --rbind $A/$l $l; fi; done
mount --bind $1/w essai
exec chroot $R /bin/sh -c "cd /essai && sh dedans.sh"
' sh "$T" "$MESA"
