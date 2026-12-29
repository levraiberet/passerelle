#!/bin/sh
# Compare, octet pour octet, la sortie des essais Visual C++ avec celle du vrai Windows. Usage : msvc.sh <passerelle> [dossier]  (msvc.cmd les construit)
P=$(realpath "$1") E=$(realpath "${2:-$(dirname "$0")/bin/msvc}") T=$(mktemp -d); trap 'rm -rf -- "${T:?}"' EXIT
export PASSERELLE_C="$T/c"
I=$(realpath "$(dirname "$0")/msvcp.entree") # entree des essais msvcp
for f in "$E"/*.exe; do
	n=$(basename "$f" .exe)
	( mkdir "$T/$n.d"; cd "$T/$n.d" || exit; timeout 40 "$P" "$f" < "$I" > "$T/$n.brut" 2> "$T/$n.err"; r=$?;
	if [ $r = 0 ] && cmp -s "$T/$n.brut" "$E/$n.attendu"; then echo "ok   $n"; else echo "RATE $n (code $r)"; diff "$T/$n.brut" "$E/$n.attendu" | head -8; head -5 "$T/$n.err"; fi ) > "$T/$n.res" &
done
wait
cat "$T"/*.res; ! grep -q RATE "$T"/*.res
