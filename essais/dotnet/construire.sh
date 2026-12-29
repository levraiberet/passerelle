#!/bin/sh
# Sur le PC Windows (Git Bash) : compile les programmes d'essai et note la sortie du vrai Windows, a comparer
# avec « passerelle » (seule difference attendue : Environment.NewLine). Aucune fenetre n'est ouverte.
# Usage : construire.sh <dossier de sortie>
set -eu
cd "$(dirname "$0")"
B=$1; mkdir -p "$B"
C=/c/Windows/Microsoft.NET/Framework64/v4.0.30319/csc.exe
for p in console:console:anycpu:exe console:console32:x86:exe gui:gui:anycpu:winexe pinvoke:pinvoke:anycpu:exe chemins:chemins:anycpu:exe registre:registre:anycpu:exe; do
	IFS=: read -r s o a t <<X
$p
X
	MSYS2_ARG_CONV_EXCL='*' $C /nologo /codepage:65001 /platform:$a /target:$t /r:System.Xml.Linq.dll /r:System.Windows.Forms.dll /r:System.Drawing.dll "/out:$(cygpath -w "$B/$o.exe")" $s.cs
done
(cd "$B" && echo saisie | ./console.exe code "deux mots" é > win-console.txt) || true
for p in chemins registre; do (cd "$B" && ./$p.exe > win-$p.txt) || true; done
# .NET 8 (riche.cs) : « dotnet build », hors ligne
T=$B/src-riche; mkdir -p "$T"; cp riche.cs "$T/"
printf '<Project Sdk="Microsoft.NET.Sdk"><PropertyGroup><OutputType>Exe</OutputType><TargetFramework>net8.0</TargetFramework></PropertyGroup></Project>' > "$T/riche.csproj"
(cd "$T" && DOTNET_CLI_TELEMETRY_OPTOUT=1 dotnet build -c Release -o "$(cygpath -w "$B/riche")" --source "$(cygpath -w "$T")" >/dev/null)
(cd "$B/riche" && ./riche.exe > ../win-riche.txt) || true
