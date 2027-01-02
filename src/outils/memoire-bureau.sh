#!/bin/sh
# Lance une commande a cote d'un bureau BeretOS sans ecran (pour les mesures avec fenetres), dans la racine de compilation.
# Usage : memoire-bureau.sh <racine sdk> <dossier partage> commande...
# Le tout est arrete apres LIMITE secondes (600 par defaut), bureau et programmes compris.
# La racine doit avoir le bureau compile (bureau/build.sh) ; le dossier partage est vu sous /m dans la commande.
set -eu
SDK=$1 D=$(realpath "$2"); shift 2
cp "$SDK/src/icones.bin" "$SDK/polices/"
mkdir -p "$SDK/m" "$SDK/proc" "$SDK/dev" "$SDK/mnt"
exec timeout -k 5 "${LIMITE:-600}" unshare -Urmpf --mount-proc --kill-child --map-root-user sh -ec '
	S=$1 D=$2; shift 2
	mount --rbind "$S" "$S"
	mount --bind "$D" "$S/m"; mount --rbind /proc "$S/proc"; mount --rbind /dev "$S/dev"; mount -t tmpfs -o size=512m,mode=1777 m "$S/dev/shm"; mkdir -p "$S/run"; mount -t tmpfs run "$S/run"
	cd "$S"; pivot_root . mnt; umount -l /mnt; cd /  # pas un chroot : la passerelle doit pouvoir creer ses espaces de noms
	exec /bin/sh -c "
		mkdir -p /dev/shm/w /run/mesure  # le bac cache /dev/shm : la prise Wayland est ailleurs
		export BUREAU_DATA=/polices BUREAU_SOCK=/dev/shm/w/s BUREAU_CONF=/dev/shm/w/conf BUREAU_ECRAN=/dev/shm/w/e BUREAU_WL=/run/mesure/wayland-0
		/src/beretos-bureau --essai > /dev/shm/w/log 2>&1 &
		B=\$!; i=0; while [ ! -S /run/mesure/wayland-0 ] && [ \$i -lt 100 ]; do sleep 0.05; i=\$((i+1)); done
		export WAYLAND_DISPLAY=\$BUREAU_WL PASSERELLE_C=/tmp/passerelle-mesure HOME=/tmp
		cd /m; \"\$@\"; r=\$?; kill \$B; exit \$r" sh "$@"
' _ "$SDK" "$D" "$@"
