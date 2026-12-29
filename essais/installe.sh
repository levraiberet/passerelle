#!/bin/sh
# Installe puis desinstalle NSIS (et Inno Setup s'il est donne) en silence, dans un C: neuf.
# Usage : unshare -Urpf --mount-proc sh essais/installe.sh <passerelle32> <nsis-3.11-setup.exe> [innosetup-6.4.3.exe]
P=$(realpath "$1") E=$(realpath "$2") I=${3:+$(realpath "$3")}
T=$(mktemp -d); trap 'rm -rf -- "$T"' EXIT; cd "$T" || exit 1
export PASSERELLE_C="$T/c" WAYLAND_DISPLAY=aucun
ko=0
voir() { if eval "$2"; then echo "ok   $1"; else echo "RATE $1"; ko=1; fi; }
timeout 40 "$P" "$E" /S
voir "programme installe" '[ -s "$T/c/Program Files (x86)/NSIS/NSIS.exe" ]'
voir "raccourci du menu Demarrer" '[ -s "$T/c/Users/beret/AppData/Roaming/Microsoft/Windows/Start Menu/Programs/NSIS.lnk" ]'
timeout 20 "$P" "$T/c/Program Files (x86)/NSIS/uninst-nsis.exe" /S
for _ in 1 2 3 4 5 6 7 8 9 10; do [ -e "$T/c/Program Files (x86)/NSIS" ] || break; sleep 1; done # la copie du desinstalleur finit seule
voir "desinstallation complete, dossiers compris" '[ ! -e "$T/c/Program Files (x86)/NSIS" ]'
voir "raccourci retire" '[ ! -e "$T/c/Users/beret/AppData/Roaming/Microsoft/Windows/Start Menu/Programs/NSIS.lnk" ]'
voir "effacement remis au redemarrage" 'grep -q "Un.exe" "$T/c/Windows/a-effacer"'
echo "un autre demarrage" > "$T/c/Windows/demarrage"
timeout 20 "$P" "$E" /S
voir "fait au premier lancement apres redemarrage" '[ ! -e "$T/c/Windows/a-effacer" ]'
if [ -n "$I" ]; then # son desinstalleur est en deux processus, qui se parlent par un message de fenetre
	timeout 60 "$P" "$I" /VERYSILENT /SUPPRESSMSGBOXES /NORESTART >/dev/null 2>&1
	voir "Inno Setup installe, six raccourcis" '[ "$(find "$T/c/Users" "$T/c/ProgramData" -name "*.lnk" | grep -c "Inno Setup 6")" = 6 ]'
	timeout 25 "$P" "$T/c/Program Files (x86)/Inno Setup 6/unins000.exe" /VERYSILENT /SUPPRESSMSGBOXES >/dev/null 2>&1; r=$?
	sleep 3
	voir "Inno Setup desinstalle sans rester bloque" '[ $r = 0 ] && [ ! -e "$T/c/Program Files (x86)/Inno Setup 6" ]'
	voir "raccourcis Inno Setup retires" '! find "$T/c/Users" "$T/c/ProgramData" -name "*.lnk" | grep -q "Inno Setup 6"'
fi
exit $ko
