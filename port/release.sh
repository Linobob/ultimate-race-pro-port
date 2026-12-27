#!/bin/sh
# Prepara i file di una release in lavoro/release/: li costruisce, li controlla e dà loro il nome con la
# versione. I pacchetti sono quelli "compila" (nota 68): senza il codice del gioco tradotto. NON pubblica niente. La versione sta in pubblico/VERSIONE (es. 0.9.0).
# Uso: port/release.sh [--gia-costruiti]   (dalla cartella del progetto; con l'opzione usa i pacchetti in lavoro/)
# Servono le stesse cose di port/appimage.sh e port/windows.sh con --codice-separato (anche prepara.exe per Windows). Come si pubblica: note/64-release.md.
set -e
QUI=$(cd "$(dirname "$0")/.." && pwd)
PY=${PYTHON:-python3}
export URP_RELEASE=1      # port/etichetta.sh: versione senza "-dev"
V=$(cat "$QUI/pubblico/VERSIONE")
R=$QUI/lavoro/release
if [ "$1" != --gia-costruiti ]; then
    "$QUI/port/appimage.sh" --codice-separato
    "$QUI/port/windows.sh" --codice-separato
fi
rm -rf "$R"; mkdir -p "$R"
cp "$QUI/lavoro/Ultimate_Race_Pro-compila-x86_64.AppImage" "$R/Ultimate_Race_Pro-v$V-Linux-x64.AppImage"
cp "$QUI/lavoro/Ultimate_Race_Pro-compila-Linux-x64.tar.gz" "$R/Ultimate_Race_Pro-v$V-Linux-x64.tar.gz"
cp "$QUI/lavoro/Ultimate_Race_Pro-compila-windows-x64.zip" "$R/Ultimate_Race_Pro-v$V-Windows-x64.zip"
"$PY" "$QUI/port/controlla_release.py" "$R"
echo "Pronti in $R (niente è stato pubblicato)."
