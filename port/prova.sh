#!/bin/sh
# Avvia il gioco tradotto nel Windows finto e scrive il registro delle chiamate in lavoro/.
# Uso: port/prova.sh [glide|directdraw] [secondi]
#   glide       (predefinito) il gioco trova una scheda 3dfx finta: lavoro/registro-glide.txt
#   directdraw  nessuna scheda 3dfx: il gioco prova DirectDraw e Direct3D: lavoro/registro-directdraw.txt
# Gira senza finestra e senza suono (per giocare: port/gioca.sh).
set -e
QUI=$(cd "$(dirname "$0")/.." && pwd)
MODO=${1:-glide}
SECONDI=${2:-60}
GIOCO="$QUI/gioco/cd/estratto/ULTIM@TE RACE PRO"
SCRITTURE="$QUI/lavoro/scritture-$MODO"
mkdir -p "$SCRITTURE"
# Il gioco cerca il file GLIDE2X.DLL prima di caricarlo: per il modo glide basta un file vuoto nostro.
if [ "$MODO" = glide ]; then : > "$SCRITTURE/GLIDE2X.DLL"; else rm -f "$SCRITTURE/GLIDE2X.DLL"; fi
SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy "$QUI/lavoro/avvio" --secondi "$SECONDI" --mostra 10 --mhz 2000 --limite 20000000 \
    --scritture "$SCRITTURE" --cd "$QUI/gioco/cd/estratto" --fotogrammi "$QUI/lavoro/fotogrammi-$MODO" \
    --registro "$QUI/lavoro/registro-$MODO.txt" "$GIOCO/Ultim@te Race Pro.exe" 2>&1 | tail -40
echo "Registro completo: $QUI/lavoro/registro-$MODO.txt"
