#!/bin/sh
# Essai graphique a lancer SUR LE mini PC (en root, bureau ouvert), apres construire.sh sur le PC et copie de essais/bin :
#   sh machine.sh [dossier des .exe] ; PASSERELLE=<chemin> pour une autre passerelle que celle du systeme.
# Chaque programme dessine 600 images dans sa fenetre, au rythme de l'ecran puis sans l'attendre. Rien n'est installe.
D=$(cd "${1:-$(dirname "$0")}" && pwd) P=${PASSERELLE:-passerelle} W=${ESSAI_DIR:-/data/Téléchargements/essai3d}
mkdir -p "$W" && chmod 777 "$W" || exit 1
cp "$D/gl.exe" "$D/d3d9.exe" "$D/d3d11.exe" "$D/d3d10.exe" "$D/d2d.exe" "$W/" || exit 1
cd "$W" || exit 1
for n in gl d3d9 d3d11 d3d10 d2d; do
	for mode in synchro libre; do
		PASSERELLE_DEBUG=1 timeout 90 "$P" "$W/$n.exe" montre images=600 $mode > "$n-$mode.log" 2>&1 &
		fin=$! memoire=0 ticks=0
		while kill -0 $fin 2>/dev/null; do
			m=0 t=0
			for p in $(pgrep -f "$n.exe montre"); do
				v=$(awk '/^Pss:/{print $2}' /proc/$p/smaps_rollup 2>/dev/null); m=$((m + ${v:-0}))
				v=$(awk '{print $14 + $15}' /proc/$p/stat 2>/dev/null); t=$((t + ${v:-0}))
			done
			[ $m -gt $memoire ] && memoire=$m
			[ $t -gt $ticks ] && ticks=$t
			sleep 0.2
		done
		wait $fin; code=$?
		ms=$(sed -n 's/^600 images en \([0-9]*\) ms.*/\1/p' "$n-$mode.log")
		ips=$([ -n "$ms" ] && [ "$ms" -gt 0 ] && echo $((600000 / ms)))
		echo "$n $mode : code $code, ${ips:-?} images/s (${ms:-?} ms), memoire $((memoire / 1024)) Mo, processeur $((ticks * 10)) ms"
		grep -h -m3 -E "^puce|^GL |image vers le bureau|echec|faute|non faite|refuse|incompatibles" "$n-$mode.log" | sed 's/^/    /'
	done
done
echo "journaux : $W"
