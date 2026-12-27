#!/bin/sh
# L'etichetta di una costruzione (nota 81): da quale stato del codice viene un pacchetto.
# Uso: port/etichetta.sh VARIANTE     (linux, windows, web, mister; la chiamano gli script che costruiscono)
# Scrive:
#   port/costruzione_generata.h         per port/gioco.c (prima riga del registro, voce "Build" in Settings); non va in git
#   lavoro/costruzioni/VARIANTE/BUILD.txt   da mettere nel pacchetto; lo legge anche port/stato_costruzioni.py
# Con URP_RELEASE=1 (port/release.sh) la versione è quella di pubblico/VERSIONE; altrimenti ha "-dev" in coda.
set -e
QUI=$(cd "$(dirname "$0")/.." && pwd)
if [ -d "$QUI/retro-tools" ]; then RT=${RETRO_TOOLS:-$QUI/retro-tools}; else RT=${RETRO_TOOLS:-$QUI/../retro-tools}; fi
VAR=${1:?manca la variante: linux, windows, web, mister}
V=$(cat "$QUI/pubblico/VERSIONE"); [ -n "$URP_RELEASE" ] || V="$V-dev"
stato() {      # commit corto, con "+" se i file seguiti da git sono cambiati
    c=$(git -C "$1" rev-parse --short HEAD 2>/dev/null || echo "?")
    [ -z "$(git -C "$1" status --porcelain --untracked-files=no 2>/dev/null)" ] || c="$c+"
    echo "$c"
}
G=$(stato "$QUI"); R=$(stato "$RT"); RAMO=$(git -C "$RT" rev-parse --abbrev-ref HEAD 2>/dev/null || echo "?")
D=$(date -u +%Y-%m-%d)
TESTO="$V $VAR $G (retro-tools $R) $D"
printf '/* generato da port/etichetta.sh: non va in git */\n#define URP_COSTRUZIONE "%s"\n' "$TESTO" > "$QUI/port/costruzione_generata.h"
mkdir -p "$QUI/lavoro/costruzioni/$VAR"
cat > "$QUI/lavoro/costruzioni/$VAR/BUILD.txt" <<F
Ultim@te Race Pro - build $TESTO
version:      $V
variant:      $VAR
game code:    $G
retro-tools:  $R ($RAMO)
built on:     $D
A "+" after a commit means the build had changes not yet committed.
F
echo "Etichetta: $TESTO"
