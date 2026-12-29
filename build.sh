#!/bin/sh
# Builds dist/passerelle with Docker or Podman. The binaries are static and run on any x86-64 Linux.
# With NATIVE=64 or NATIVE=32, builds inside the current Alpine system instead (used by the containers below).
set -eu
cd "$(dirname "$0")"
ALPINE=${ALPINE:-docker.io/library/alpine:3.25}
if [ -n "${NATIVE:-}" ]; then
	apk add -q build-base linux-headers wayland-dev wayland-static wayland-protocols libffi-dev freetype-dev freetype-static \
		libpng-static zlib-static brotli-static bzip2-static libxkbcommon-dev libxkbcommon-static
	if [ "$NATIVE" = 64 ]; then apk add -q openssl-dev openssl-libs-static py3-fonttools font-jetbrains-mono; fi
	rm -rf /b; cp -r src /b
	MARCH=$([ "$NATIVE" = 64 ] && echo x86-64-v2 || echo pentium4) TLS_STATIQUE=1 SANS_GL=1 sh /b/make.sh
	D=dist/passerelle; mkdir -p $D/polices
	if [ "$NATIVE" = 64 ]; then
		install -m 755 /b/passerelle /b/passerelle-tls $D/
		cp polices/* $D/polices/
		pyftsubset "$(find /usr/share/fonts -name 'JetBrainsMonoNL-Regular.ttf' -o -name 'JetBrainsMono-Regular.ttf' | head -1)" \
			--unicodes="U+20-7E,U+A0-FF,U+152,U+153,U+178,U+2010-2026,U+20AC,U+2190-2193,U+2500-259F" --output-file=$D/polices/mono.ttf
		cp LICENSE README.md $D/
	else install -m 755 /b/passerelle $D/passerelle32; fi
	exit 0
fi
E=$(command -v podman || command -v docker) || { echo "Docker or Podman is required" >&2; exit 1; }
rm -rf dist; mkdir dist
$E run --rm -v "$PWD:/w" -w /w -e NATIVE=64 "$ALPINE" sh build.sh
$E run --rm --platform linux/386 -v "$PWD:/w" -w /w -e NATIVE=32 "$ALPINE" sh build.sh
tar -C dist -czf dist/passerelle-linux-x86_64.tar.gz passerelle
ls -l dist dist/passerelle
