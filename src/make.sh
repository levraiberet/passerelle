# Compile la passerelle dans une racine ou un conteneur Alpine. MARCH, VARIANTE ; TLS_STATIQUE et SANS_GL : version a distribuer.
set -e
mkdir -p /tmp
cd "$(dirname "$0")"
X=/usr/share/wayland-protocols/stable/xdg-shell/xdg-shell.xml
wayland-scanner private-code $X xdg-shell-proto.c
wayland-scanner client-header $X xdg-shell-client.h
P=/usr/share/wayland-protocols
for x in unstable/xdg-decoration/xdg-decoration-unstable-v1:xdg-decoration staging/cursor-shape/cursor-shape-v1:cursor-shape stable/tablet/tablet-v2:tablet stable/linux-dmabuf/linux-dmabuf-v1:linux-dmabuf; do
	wayland-scanner private-code $P/${x%%:*}.xml ${x#*:}-proto.c
	wayland-scanner client-header $P/${x%%:*}.xml ${x#*:}-client.h
done
F="-O2 -march=$MARCH" L=-s
case ${VARIANTE:-} in
asan) F="-O1 -g -march=$MARCH -fsanitize=undefined -fno-sanitize-recover=undefined -fsanitize-undefined-trap-on-error" L= ;;
sym) F="-O2 -g -march=$MARCH" L= ;;
esac
F="$F -std=gnu17 -fno-pie -fno-strict-aliasing -Wall -Wextra -Wno-unused-parameter -Wno-misleading-indentation -Wno-format-truncation -Wno-cast-function-type -I/usr/include/freetype2"
# 32 bits : pas d'appel terminal, pour que chaque fonction Windows garde son « ret N » (verifie par essais/pile32.py)
[ "$(gcc -dumpmachine | cut -c1)" = i ] && F="$F -fno-optimize-sibling-calls -D_FILE_OFFSET_BITS=64"
gcc -O2 -o range-index outils/index.c
ls *.c | xargs -P 8 -I{} gcc -c $F {}
# chemins de Windows dans le moteur .NET (64 bits) : bibliothèque rangee dans la passerelle, posee au lancement
if [ "$(gcc -dumpmachine | cut -c1)" != i ]; then
	gcc -shared -fPIC -O2 -s -march=$MARCH -Wall -Wextra -o chemins.so preload/chemins.c -ldl
	printf '.section .rodata\n.global chemins_so, chemins_so_fin\nchemins_so: .incbin "chemins.so"\nchemins_so_fin:\n.section .note.GNU-stack,"",@progbits\n' > chemins_bin.S
	gcc -c chemins_bin.S
	# TLS de WinHTTP et WinINet : programme a part, lie a la libssl du systeme, commun aux deux tailles
	gcc -O2 -s -march=$MARCH -Wall -Wextra -Wno-unused-parameter -o passerelle-tls tls/aide.c ${TLS_STATIQUE:+-static} -lssl -lcrypto -pthread
fi
B="-l:libwayland-client.a -l:libffi.a -l:libfreetype.a -l:libpng16.a -l:libz.a -l:libbz2.a -l:libbrotlidec.a -l:libbrotlicommon.a -l:libxkbcommon.a"
# La 3D (gl*, d3d*) ne sert qu'a la variante dynamique ; la statique n'en garde que les refus (absent3d.c)
# 32 bits : la 3D passe par un serveur 64 bits (gl32_*.c), la statique la contient donc
HORS='^(gl|d3d|linux-dmabuf)'
[ "$(gcc -dumpmachine | cut -c1)" != i ] || HORS='^absent3d'
gcc -static -no-pie $L -Wl,--eh-frame-hdr -o passerelle $(ls *.o | grep -vE "$HORS") $B -lm -pthread
./range-index passerelle
# 64 bits : les memes objets lies en dynamique (seule la libc), pour charger Mesa dans les logiciels du SSD (glbase.c)
[ "$(gcc -dumpmachine | cut -c1)" = i ] || [ -n "${SANS_GL:-}" ] || gcc -no-pie $L -Wl,--eh-frame-hdr -o passerelle-gl $(ls *.o | grep -v ^absent3d) $B -lm -pthread
[ ! -f passerelle-gl ] || ./range-index passerelle-gl
