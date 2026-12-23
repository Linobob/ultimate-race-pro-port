#!/bin/sh
# Avvia il gioco tradotto in una finestra, con tastiera, mouse, pad e suono (servono SDL2 e OpenGL).
# Uso: port/gioca.sh [--menu] [--lod-originale] [--campo-originale] [--distanza N] [opzioni di avvio]   es.: port/gioca.sh --formato 4:3
# Le impostazioni (salvate in lavoro/scritture-gioco/impostazioni.txt) si aprono dalla barra "Settings"
# del menu principale o con Tab;
#   --menu            il menu delle impostazioni anche prima del gioco
#   --lod-originale    le auto avversarie si semplificano a distanza come nel 1998 (senza: dettaglio pieno)
#   --distanza N       distanza di disegno in metri, oppure originale o massima (senza: quella del menu)
#   --campo-originale  su schermi larghi la vista si taglia in alto e in basso, come il modo panoramico
#                      del gioco (senza: si allarga ai lati)
# Le opzioni scritte qui valgono più del menu (e il menu le salva). Forma: --formato 4:3 per il gioco com'era.
# Pad: collegarlo prima di avviare e scegliere la colonna joystick nel menu dei comandi; opzioni
#   --pad-zona-morta N, --pad-grilletti-a-parte, --niente-pad (vedi note/08-comandi-e-pad.md).
# Musica del CD: vedi note/09-musica.md. Fps: --mostra-fps, --fps-max N, --sincronia (note/10-velocita.md).
# Alt+Invio: schermo intero. Le impostazioni e i file che il gioco scrive vanno in lavoro/scritture-gioco/.
# Il registro delle chiamate a Windows va in lavoro/registro-gioco.txt.
set -e
QUI=$(cd "$(dirname "$0")/.." && pwd)
GIOCO="$QUI/gioco/cd/estratto/ULTIM@TE RACE PRO"
SCRITTURE="$QUI/lavoro/scritture-gioco"
while :; do
    case "$1" in
        --lod-originale) export URP_LOD=originale; shift ;;
        --campo-originale) export URP_CAMPO=originale; shift ;;
        --distanza) export URP_DISTANZA="$2"; shift 2 ;;
        --subito) shift ;;                          # non serve più: il menu non si apre da solo
        *) break ;;
    esac
done
mkdir -p "$SCRITTURE"
: > "$SCRITTURE/GLIDE2X.DLL"      # il gioco cerca questo file prima di caricare la Glide: basta un file vuoto nostro
# Musica: le tracce del CD in gioco/cd/audio/ (un WAV per traccia, o un .cue con i BIN), oppure dove dice URP_CD_AUDIO
CD_AUDIO=${URP_CD_AUDIO:-$QUI/gioco/cd/audio}
if [ -e "$CD_AUDIO" ]; then set -- --cd-audio "$CD_AUDIO" "$@"; fi
# --mhz: il processore che il gioco vede; serve solo alla stima degli fps nelle opzioni
exec "$QUI/lavoro/avvio" --mostra 5 --mhz 2000 --impostazioni "$SCRITTURE/impostazioni.txt" --scritture "$SCRITTURE" --cd "$QUI/gioco/cd/estratto" \
    --registro "$QUI/lavoro/registro-gioco.txt" "$@" "$GIOCO/Ultim@te Race Pro.exe"
