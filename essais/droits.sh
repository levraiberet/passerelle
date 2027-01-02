# Droits reels des processus du bac a sable, en vrai root. Usage : droits.sh <passerelle> <dossier avec salut.exe, dlls.exe et ses DLL (essais/memoire)>
P=$1; cd "$2" || exit 2; T=$(mktemp -d) || exit 2; chmod 755 "$T"; trap 'rm -rf -- "${T:?}"' EXIT; export PASSERELLE_C="$T/c"; mkdir "$T/c"; R=0
dit() { if [ "$1" = 0 ]; then echo "ok   $2"; else echo "RATE $2"; R=1; fi; }
champ() { awk -v c="$2:" '$1==c{print $2}' "/proc/$1/status"; }
B=$(basename "$P"); AVANT=" $(pidof "$B") "
sleep 5 | "$P" dlls.exe attends > "$T/o" 2>&1 &
sleep 2
N=0; F=0; U=0
for p in $(pidof "$B"); do
	case $AVANT in *" $p "*) continue;; esac
	N=$((N+1)); [ "$(champ $p Seccomp)" = 2 ] && [ "$(champ $p NoNewPrivs)" = 1 ] && [ "$(champ $p CapBnd)" = 0000000000000000 ] || F=1
	case $(champ $p Uid):$(champ $p CapEff) in 1000:0000000000000000) U=$((U+1));; 0:0000000000000020) ;; *) F=1;; esac
done
[ $N = 3 ] && [ $U = 1 ] && [ $F = 0 ]; dit $? "le programme sans aucun droit, les deux processus d'attente aussi"
wait; grep -q pret "$T/o"; dit $? "le programme tourne"
mkdir -p "$T/c2/a" "$T/hors"; echo x > "$T/cible"; echo y > "$T/c2/a/f"; ln -s "$T/cible" "$T/c2/a/lien"; ln -s "$T/hors" "$T/c2/dossier"
PASSERELLE_C="$T/c2" "$P" salut.exe > /dev/null; dit $? "code de sortie"
[ "$(stat -c %u "$T/c2/a/f")" = 1000 ] && [ "$(stat -c %u "$T/cible")$(stat -c %u "$T/hors")" = 00 ]; dit $? "C: donne a l'utilisateur sans suivre les liens"
if [ -d /data/beretos ]; then
	ln -s /data/beretos "$T/c3"; ! PASSERELLE_C="$T/c3" "$P" salut.exe > /dev/null 2>&1; dit $? "C: vers un dossier protege : refuse"
fi
exit $R
