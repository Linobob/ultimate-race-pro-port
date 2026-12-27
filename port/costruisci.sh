#!/bin/sh
# Traduce l'eseguibile del CD, compila e collega il programma di prova in lavoro/avvio.
# Uso: port/costruisci.sh [opzioni di winfinto.py costruisci]   (retro-tools accanto, o in RETRO_TOOLS)
# Per la diagnosi dei registri sporchi (nota 26): port/costruisci.sh --controlla-registri
set -e
QUI=$(cd "$(dirname "$0")/.." && pwd)
if [ -d "$QUI/retro-tools" ]; then RT=${RETRO_TOOLS:-$QUI/retro-tools}; else RT=${RETRO_TOOLS:-$QUI/../retro-tools}; fi
PY=${PYTHON:-python3}
sh "$QUI/port/etichetta.sh" "${URP_VARIANTE:-linux}"
"$PY" "$RT/sistemi/windows/winfinto.py" costruisci \
    "$QUI/gioco/cd/estratto/ULTIM@TE RACE PRO/Ultim@te Race Pro.exe" "$QUI"/port/*.c \
    -o "$QUI/lavoro" --ingressi "$QUI/port/ingressi.txt" --glide "$@"
