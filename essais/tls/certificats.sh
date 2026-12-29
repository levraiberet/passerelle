#!/bin/sh
# Autorite et certificats d'essai, jetables. Usage : sh certificats.sh <dossier>
set -eu
mkdir -p "$1" && cd "$1"
: > index; echo 01 > serie
cat > ca.cnf <<C
[ca]
default_ca=a
[a]
database=index
serial=serie
new_certs_dir=.
default_md=sha256
policy=p
unique_subject=no
copy_extensions=none
[p]
commonName=supplied
C
openssl req -x509 -newkey rsa:2048 -nodes -keyout ac.cle -out ac.pem -days 3650 -subj "/CN=Autorite d essai" -addext "basicConstraints=critical,CA:TRUE" -addext "keyUsage=critical,keyCertSign,cRLSign" 2>/dev/null
emet() { # nom, sujets, debut, fin
	printf 'subjectAltName=%s\nbasicConstraints=CA:FALSE\nextendedKeyUsage=serverAuth\n' "$2" > "$1.ext"
	openssl req -newkey rsa:2048 -nodes -keyout "$1.cle" -out "$1.csr" -subj "/CN=$1" 2>/dev/null
	openssl ca -batch -config ca.cnf -cert ac.pem -keyfile ac.cle -in "$1.csr" -out "$1.pem" -notext -startdate "$3" -enddate "$4" -extfile "$1.ext" 2>/dev/null
}
emet bon DNS:localhost,IP:127.0.0.1 20250101000000Z 20350101000000Z
emet nom DNS:autre.essai 20250101000000Z 20350101000000Z
emet expire DNS:localhost,IP:127.0.0.1 20200101000000Z 20210101000000Z
openssl req -x509 -newkey rsa:2048 -nodes -keyout seul.cle -out seul.pem -days 3650 -subj "/CN=seul" -addext "subjectAltName=DNS:localhost,IP:127.0.0.1" 2>/dev/null
rm -f ./*.csr ./*.ext
ls
