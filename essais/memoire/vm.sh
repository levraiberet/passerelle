#!/bin/sh
# Essais qui demandent le vrai root (images partagees, cache_pe.c) : un noyau BeretOS dans QEMU, sans disque ni reseau.
# Usage : vm.sh <bzImage> <racine avec busybox musl> <dossier passerelle + passerelle32> <dossier des .exe> <script>
# Le dossier des .exe est vu sous /t dans la machine ; le script y tourne en root. Binaires construits avec MARCH=x86-64.
set -eu
R=$(mktemp -d); trap 'rm -rf -- "${R:?}" "$R.cpio.gz"' EXIT
mkdir -p $R/bin $R/lib $R/proc $R/sys $R/dev $R/tmp $R/run $R/data $R/t
cp "$2/bin/busybox" $R/bin/; cp "$2/lib/ld-musl-x86_64.so.1" $R/lib/; ln -s busybox $R/bin/sh
cp "$3/passerelle" "$3/passerelle32" $R/bin/; cp -r "$4"/. $R/t/; cp "$5" $R/essai
chmod -R a+rX $R # mktemp cree le dossier ferme
cat > $R/init <<'I'
#!/bin/sh
/bin/busybox --install -s /bin
mount -t proc p /proc; mount -t sysfs s /sys; mount -t devtmpfs d /dev; mkdir -p /dev/shm
mount -t tmpfs t /dev/shm; mount -t tmpfs t /tmp; mount -t tmpfs r /run
echo ==DEBUT; cd /t; PASSERELLE_C=/data/windows sh /essai; echo ==FIN; poweroff -f
I
chmod 755 $R/init
(cd $R && find . | cpio -o -H newc -R 0:0 2>/dev/null | gzip -1) > $R.cpio.gz
timeout 300 qemu-system-x86_64 -m 1024 -smp 4 -cpu max -kernel "$1" -initrd $R.cpio.gz -append "console=ttyS0 rdinit=/init quiet panic=1" -nographic -no-reboot 2>&1 | tr -d '\r' | sed -n '/==DEBUT/,/==FIN/p'
