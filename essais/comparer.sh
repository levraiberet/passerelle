#!/bin/bash
# Compare la passerelle au vrai Windows, 64 et 32 bits.
#   sous Windows (Git Bash) : comparer.sh lancer <dossier des .exe> <sortie>
#   sous Linux              : PASSERELLE=<binaire> comparer.sh lancer <dossier des .exe> <sortie>
#   ensuite                 : comparer.sh diff <sortie Windows> <sortie Linux>
# console.exe demande que C:\\Users\\beret\\Documents existe sous Windows. seh.exe n'y est pas : il sort d'un filtre par longjmp.
# Les programmes ecrivent ce qu'ils constatent ; seules les mesures de temps et les identifiants sont retires avant la comparaison.
unset NoDefaultCurrentDirectoryInExePath # posee par certains terminaux : cmd.exe ne lance plus les .bat du dossier
W=; [ ! -d /c/Windows/System32 ] || W=/c/Windows/System32: # find et sort de Windows, pas ceux de Git Bash
LISTE="${LISTE:-console fils excpp attente systeme securite ini interprete lance reseau delphi ntfichiers chemins go}"
case $1 in
lancer)
	E=$(cd "$2" && pwd); mkdir -p "$3"; S=$(cd "$3" && pwd)
	for n in $LISTE; do
		[ -f "$E/$n.exe" ] || continue
		( T=$(mktemp -d); cp "$E/$n.exe" "$T/"; cd "$T" || exit 1
		PATH=$W$PATH /usr/bin/timeout 60 ${PASSERELLE:+"$PASSERELLE"} "./$n.exe" un "deux mots" < /dev/null 2> /dev/null | tr -d '\r' > "$S/$n.txt"; echo "code ${PIPESTATUS[0]}" >> "$S/$n.txt"
		cd /; rm -rf -- "$T" ) &
	done
	wait ;;
diff)
	ko=0
	for f in "$2"/*.txt; do
		n=$(basename "$f")
		if d=$(diff <(grep -av "aller-retour" "$f") <(grep -av "aller-retour" "$3/$n")); then echo "identique  $n ($(wc -l < "$f") lignes)"; else ko=$((ko + 1)); echo "DIFFERENT  $n"; head -${LIGNES:-12} <<< "$d"; fi
	done
	echo "$ko differents"; [ $ko = 0 ] ;;
*) sed -n 2,6p "$0"; exit 2 ;;
esac
