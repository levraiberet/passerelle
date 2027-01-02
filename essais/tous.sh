#!/bin/sh
# Essais rejouables, sans ecran. Usage : essais/tous.sh <binaire passerelle> [dossier des .exe]
# Les .exe d'essai se construisent avec essais/construire.sh (MinGW).
S=$(realpath "$(dirname "$0")") ESSAIS=$S E3D=${E3D:+$(realpath "$E3D")}
P=$(realpath "$1") E=$(realpath "${2:-$S/bin}")
T=$(mktemp -d); trap 'rm -rf -- "$T"' EXIT; cd "$T" || exit 1
export PASSERELLE_C="$T/c"
export LANG=fr_FR.UTF-8; unset LC_ALL LC_MESSAGES # les sorties attendues sont en francais
ok=0 ko=0
# essai <nom> <code attendu> <motif attendu> -- commande
# verif <nom> -- commande du systeme
verif() {
	n=$1; shift
	if "$@" > out 2>&1; then ok=$((ok+1)); echo "ok   $n"; else ko=$((ko+1)); echo "RATE $n"; head -10 out; fi
}
essai() {
	n=$1 c=$2 m=$3; shift 3
	timeout 30 "$P" "$@" > out 2>&1; r=$?
	if [ $r = "$c" ] && { [ -z "$m" ] || grep -qF -- "$m" out; }; then ok=$((ok+1)); echo "ok   $n"; else ko=$((ko+1)); echo "RATE $n (code $r)"; head -20 out; fi
}
essai "console et arguments" 7 'arg 2 = [deux mots]' "$E/console.exe" un "deux mots"
essai "formats printf" 7 'formats 00042 ab    | 3.142 -5000000000 18000000000 ff Z large 0000' "$E/console.exe"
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
[ ! -f "$E/cmdcrt.exe" ] || essai "system() de Visual C++ (/MT)" 0 "existe=1 system=5 chemin=6" "$E/cmdcrt.exe"
[ ! -f "$E/lance.exe" ] || essai "_spawn, _exec, start, PATH, cmd /k" 0 'fils [par] [start]' "$E/lance.exe"
[ ! -f "$E/reseau.exe" ] || essai "Winsock et tubes nommes" 0 'reponse 13 [quarante-deux]' "$E/reseau.exe"
[ ! -f "$E/delphi.exe" ] || essai "fonctions des programmes Delphi" 0 'delphi : 0 faux' "$E/delphi.exe"
# son et manettes : le son va dans un fichier (PASSERELLE_SON), analyse par son.py ; manettes simulees
if [ -f "$E/son.exe" ] && command -v python3 > /dev/null; then
	export PASSERELLE_MANETTES="$T/aucune"
	PASSERELLE_SON="$T/son.raw" essai "son : codes et structures (comme sous Windows)" 0 'api : 0 faux' "$E/son.exe" api
	for mode in waveout flux playsound wasapi dsound xaudio; do
		rm -f son.raw
		PASSERELLE_SON="$T/son.raw" essai "son : $mode" 0 "$mode : 0 faux" "$E/son.exe" $mode
		if python3 "$ESSAIS/son.py" verifier $mode son.raw > out 2>&1; then ok=$((ok+1)); echo "ok   son : $mode, echantillons"; else ko=$((ko+1)); echo "RATE son : $mode, echantillons"; grep -v ' bon ' out | head -20; fi
	done
	rm -f son.raw
	PASSERELLE_SON="$T/son.raw" essai "son : rien joue, rien ouvert" 0 'rien : 0 faux' "$E/son.exe" rien
	[ ! -e son.raw ] || { ko=$((ko+1)); echo "RATE son : sortie ouverte pour rien"; }
	# un long : 8 octets dans le programme 64 bits, 4 en 32 bits (octet 5 de l'en-tete ELF)
	L=$(( $(od -An -tu1 -j4 -N1 "$P") * 4 ))
	python3 "$ESSAIS/son.py" manette "$T/man" $L & F=$!
	sleep 0.3
	PASSERELLE_MANETTES="$T/man" essai "manettes : XInput, joy, DirectInput" 0 'manettes : 0 faux' "$E/son.exe" manettes
	kill $F 2>/dev/null
	# par le courtier, comme sur BeretOS : la sortie et les manettes sont ouvertes hors du bac
	printf '#!/bin/sh\nexec python3 "%s/son.py" aide "%s/son.raw"\n' "$ESSAIS" "$T" > aide.sh; chmod +x aide.sh
	rm -f son.raw
	PASSERELLE_SON_AIDE="$T/aide.sh" essai "son : par le courtier" 0 'wasapi : 0 faux' "$E/son.exe" wasapi
	sleep 0.3
	if python3 "$ESSAIS/son.py" verifier wasapi son.raw > out 2>&1; then ok=$((ok+1)); echo "ok   son : par le courtier, echantillons"; else ko=$((ko+1)); echo "RATE son : par le courtier, echantillons"; head -20 out; fi
	unset PASSERELLE_MANETTES
fi
# 3D 32 bits contre 64 bits (llvmpipe) : E3D=<.exe de d3d/construire32.cmd>, avec passerelle32 et passerelle-gl a cote de P
if [ -n "${E3D:-}" ]; then
	if sh "$S/d3d/essai32.sh" "$(dirname "$P")" "$E3D" "$T/3d" > out 2>&1; then ok=$((ok+1)); echo "ok   3D 32 bits identique au 64 bits"
	else ko=$((ko+1)); echo "RATE 3D 32 bits"; tail -20 out; fi
fi
[ ! -f "$E/banc_fichiers.exe" ] || essai "fichiers : casse, absents, grands dossiers" 0 'fichiers : 0 faux' "$E/banc_fichiers.exe" 1
[ ! -f "$E/banc_dessin.exe" ] || essai "GDI : copies, melanges, rop comme sous Windows" 0 'dessin : 0 faux' "$E/banc_dessin.exe" 0
[ ! -f "$E/redirection.exe" ] || essai "redirection SysWOW64 (32 bits) et Sysnative" 0 'redirection : 0 faux' "$E/redirection.exe"
# sortie entiere comparee a celle du vrai Windows (essais/<nom>.attendu)
pareil() {
	[ -f "$E/$1.exe" ] || return 0
	timeout 60 "$P" "$E/$1.exe" > out 2> err; r=$?
	tr -d '\r' < out > recu
	if [ $r = 0 ] && cmp -s recu "$S/$1.attendu"; then ok=$((ok+1)); echo "ok   $2"; else ko=$((ko+1)); echo "RATE $2 (code $r)"; diff "$S/$1.attendu" recu | head -20; head -5 err; fi
}
pareil fond "fonctions de fond, shlwapi, WinRT, ecran, C, version"
pareil ntsys "ntdll : tubes de Rust, ReadFileEx, fichier, volume, systeme"
pareil afd "sondage AFD au port d'achevement (tokio, libuv)"
pareil apc "APC, attentes alertables, routines d'achevement"
pareil certs "certificats : recherche, noms, base64, WinVerifyTrust"
pareil webasync "WinINet asynchrone"
pareil invoke "bibliotheques de types : fonctions, Invoke, DispCallFunc, Disp*"
[ ! -f "$E/ajouts.exe" ] || essai "fonctions ajoutees : kernel32, shlwapi, bcrypt AES, GDI, presse-papiers" 0 'ajouts : 0 faux' "$E/ajouts.exe"
[ ! -f "$E/erreurs.exe" ] || essai "textes des erreurs, francais et anglais" 0 'erreurs : 0 faux' "$E/erreurs.exe"
pareil langues "langue de l'utilisateur : francais comme sous Windows"
if [ -f "$E/langues.exe" ]; then
	for l in "en_US.UTF-8 nom=en-US" "C nom=en-US" "de_DE.UTF-8 date=Donnerstag," "ja_JP.UTF-8 lcid=0411" "pt_BR nom=pt-BR" "ru_RU.UTF-8 monnaie=1"; do
		LANG=${l% *} essai "langue de l'utilisateur : LANG=${l% *}" 0 "${l#* }" "$E/langues.exe"
	done
fi
[ -z "$RESEAU_EXTERNE" ] || pareil dns "DnsQuery MX, TXT, SRV (reseau externe)"
# Paquets .msi, cabinets, msi.dll, services (essais/msi, construits par construire.sh)
M=$E/msi; [ -f "$M/essai64.msi" ] || M=$S/bin/msi
for b in 64 32; do
	[ -f "$M/essai$b.msi" ] || continue
	if [ $b = 64 ]; then A=$M/msiapi.exe code='{517AB6E4-1FBA-54B4-A6F2-1803600B74B0}' pf='c/Program Files'; else A=$M/msiapi32.exe code='{8578D1C8-B129-5803-AD76-66CB85A45053}' pf='c/Program Files (x86)'; fi
	essai "msi $b : --analyse" 0 'nom=Essai Beret' --analyse "$M/essai$b.msi"
	essai "msi $b : extraction administrative" 0 '' msiexec /a "$M/essai$b.msi" /qn "TARGETDIR=$T/adm$b"
	verif "msi $b : contenu extrait" test -s "adm$b/Essai Beret/Sous dossier/fichier externe.txt"
	essai "msi $b : installation" 0 '' msiexec /i "$M/essai$b.msi" /qn
	verif "msi $b : actions DLL et EXE" grep -q 'differe=1 retour=0' "$pf/Essai Beret/differe.txt"
	verif "msi $b : service demarre puis arrete" grep -q arrete "$pf/Essai Beret/svc.log"
	essai "msi $b : registre et fonctions msi.dll d'une action" 0 'DeLaDll] = dll Essai Beret faux=0' "$A" reg
	essai "msi $b : msi.dll, etat du produit" 0 'etat=5' "$A" etat "$code"
	essai "msi $b : msi.dll, base et vues" 0 'fichier lisez | lisez.txt|Lisez moi.txt | INSTALLDIR' "$A" base "$M/essai$b.msi"
	essai "msi $b : desinstallation" 0 '' msiexec /x "$code" /qn
	verif "msi $b : fichiers retires" test ! -e "$pf/Essai Beret/app.exe"
	essai "msi $b : plus rien au registre" 0 'Software\BeretEssai : absent' "$A" reg
	essai "msi $b : echec annule" 67 'Echec voulu' msiexec /i "$M/essai$b.msi" /qn ECHEC=19
	verif "msi $b : annulation" test ! -e "$pf/Essai Beret/app.exe"
	rm -rf "$pf/Essai Beret" "adm$b"
done
if [ -f "$M/graines/lzx.cab" ]; then
	for k in lzx mszip; do
		mkdir -p x$k
		essai "cabinet $k : expand" 0 '' expand -F:* "$M/graines/$k.cab" "$T/x$k"
		verif "cabinet $k : contenu" eval "cmp '$M/graines/a.txt' x$k/a.txt && cmp '$M/graines/b.bin' x$k/b.bin && cmp '$M/graines/c.bin' x$k/c.bin"
	done
	essai "schtasks : creation" 0 'enregistr' schtasks /create /tn Essai /tr 'C:\x.exe' /sc daily
	essai "schtasks : lecture" 0 'C:\x.exe' schtasks /query /tn Essai
	essai "sc : service inconnu" 36 '1060' sc query AucunService
fi
# Permissions par programme (droits.c), dans un dossier personnel a part
if [ -f "$E/salut.exe" ] && [ -f "$E/reseau.exe" ]; then
	VRAI=$HOME; export HOME="$T/moi"; mkdir -p "$HOME" "$T/seul/plus"; cp "$E/salut.exe" "$T/seul/"; cp "$E/salut.exe" "$T/seul/plus/"
	essai "permissions : reseau coupe d'office s'il ne peut pas servir" 0 'network	auto	off	unused' --permissions "$T/seul/plus/salut.exe"
	essai "permissions : dans le doute (sous-dossiers), reseau laisse" 0 'network	auto	on	used' --permissions "$T/seul/salut.exe"
	essai "permissions : tourne avec le reseau coupe d'office" 0 'salut' "$T/seul/plus/salut.exe"
	essai "permissions : reseau laisse a qui s'en sert" 0 'network	auto	on	used' --permissions "$E/reseau.exe"
	"$P" --permission network=off "$E/reseau.exe"; "$P" --permission sound=off "$E/reseau.exe"
	essai "permissions : choix garde" 0 'network	off	off	used' --permissions "$E/reseau.exe"
	timeout 30 "$P" "$E/reseau.exe" > out 2>&1 < /dev/null
	if grep -q 'reponse 13' out; then ko=$((ko+1)); echo "RATE permissions : le reseau passe encore"; else ok=$((ok+1)); echo "ok   permissions : reseau vraiment coupe"; fi
	"$P" --permission network=auto "$E/reseau.exe"
	timeout 30 "$P" --no-network "$E/reseau.exe" > out 2>&1 < /dev/null
	if grep -q 'reponse 13' out; then ko=$((ko+1)); echo "RATE --no-network : le reseau passe encore"; else ok=$((ok+1)); echo "ok   --no-network : coupe pour ce lancement"; fi
	essai "permissions : reseau rendu" 0 'reponse 13' "$E/reseau.exe"
	if [ "$(cat "$HOME/.config/passerelle/permissions")" = "$(realpath "$E/reseau.exe")	sound=off" ]; then ok=$((ok+1)); echo "ok   permissions : fichier"; else ko=$((ko+1)); echo "RATE permissions : fichier"; cat "$HOME/.config/passerelle/permissions"; fi
	export HOME="$VRAI"
fi
# Chargeur : sections recopiees page par page, plusieurs DLL (essais/memoire/construire.sh)
[ ! -f "$E/dlls.exe" ] || essai "programme et ses 8 DLL" 0 'salut 4791592' "$E/dlls.exe"
[ ! -f "$E/tas.exe" ] || essai "tas : beaucoup de blocs rendus, contenu intact" 0 'tas : 0 faux' "$E/tas.exe"
echo "$ok reussis, $ko rates"
[ $ko = 0 ]
