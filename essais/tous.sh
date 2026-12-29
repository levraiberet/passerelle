#!/bin/sh
# Essais rejouables, sans ecran. Usage : essais/tous.sh <binaire passerelle> [dossier des .exe]
# Les .exe d'essai se construisent avec essais/construire.sh (MinGW).
P=$(realpath "$1") E=$(realpath "${2:-$(dirname "$0")/bin}")
T=$(mktemp -d); trap 'rm -rf -- "$T"' EXIT; cd "$T" || exit 1
export PASSERELLE_C="$T/c"
ok=0 ko=0
# essai <nom> <code attendu> <motif attendu> -- commande
essai() {
	n=$1 c=$2 m=$3; shift 3
	timeout 30 "$P" "$@" > out 2>&1; r=$?
	if [ $r = "$c" ] && grep -qF -- "$m" out; then ok=$((ok+1)); echo "ok   $n"; else ko=$((ko+1)); echo "RATE $n (code $r)"; head -20 out; fi
}
essai "console et arguments" 7 'arg 2 = [deux mots]' "$E/console.exe" un "deux mots"
essai "formats printf" 7 'formats 00042 ab    | 3.142 -5000000000 18000000000 ff Z large é 0000' "$E/console.exe"
essai "nombres a virgule (x87 sur 53 bits)" 7 'x87 : 10 3.142 0.10000000000000001' "$E/console.exe"
essai "fichiers, casse, recherche" 7 'trouve A.BIN (10 o)' "$E/console.exe"
essai "memoire virtuelle" 7 'memoire: ancien=4 protection=2' "$E/console.exe"
essai "fils et synchronisation" 0 'compte=880000 attente=0 somme=72' "$E/fils.exe"
essai "exceptions C++" 0 'garde 12.5' "$E/excpp.exe"
essai "exceptions C++ dans un fil" 0 'rattrape dans le fil' "$E/excpp.exe"
essai "SEH : filtre vectoriel" 0 'faute rattrapee' "$E/seh.exe"
essai "SEH : __try/__except" 0 '__except : 100 sur 100' "$E/seh.exe"
[ ! -f "$E/outils.exe" ] || essai "barre d'outils, images, PNG, messages entre programmes" 0 'outils : 0 faux' "$E/outils.exe"
essai "faute non rattrapee" 5 'acces memoire interdit' "$E/seh.exe" x
[ ! -f "$E/interprete.exe" ] || essai "cmd.exe : .bat, popen, redirections" 0 'retour 3 fait' "$E/interprete.exe"
[ ! -f "$E/interprete.exe" ] || essai "cmd.exe : environnement et code du fils" 0 'ok=1 code=9' "$E/interprete.exe"
[ ! -f "$E/lance.exe" ] || essai "_spawn, _exec, start, PATH, cmd /k" 0 'fils [par] [start]' "$E/lance.exe"
[ ! -f "$E/reseau.exe" ] || essai "Winsock et tubes nommes" 0 'reponse 13 [quarante-deux]' "$E/reseau.exe"
[ ! -f "$E/delphi.exe" ] || essai "fonctions des programmes Delphi" 0 'delphi : 0 faux' "$E/delphi.exe"
echo "$ok reussis, $ko rates"
[ $ko = 0 ]
