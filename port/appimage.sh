#!/bin/sh
# Costruisce l'AppImage del gioco tradotto da distribuire: lavoro/Ultimate_Race_Pro-x86_64.AppImage.
# Dentro c'è solo il codice tradotto e il Windows finto: i dati li importa chi gioca dal suo CD
# (al primo avvio si apre la pagina di importazione; vedi note/14-importazione.md).
# Accanto lascia la stessa cartella in Ultimate_Race_Pro-Linux-x64.tar.gz (si avvia con AppRun).
# Uso: port/appimage.sh [--codice-separato]   (dalla cartella del progetto; retro-tools accanto, o in RETRO_TOOLS)
# --codice-separato (nota 68): il pacchetto NON contiene il codice del gioco tradotto; lo prepara al primo
# avvio (o nel "prepare" di RecompLauncher) dalla copia di chi gioca, con la cartella prepara/ accanto al
# programma (programma di preparazione + zig). Nomi: lavoro/Ultimate_Race_Pro-compila-*. Serve PyInstaller
# (pip install pyinstaller) e zig: quello del pacchetto ziglang di pip, o la cartella in ZIG_LINUX.
# La prima volta compila una SDL2 statica in lavoro/sdl2-statica (qualche minuto; vedi
# retro-tools/sistemi/windows/sdl2_statica.sh per i pacchetti che servono) e scarica appimagetool.
set -e
QUI=$(cd "$(dirname "$0")/.." && pwd)
if [ -d "$QUI/retro-tools" ]; then RT=${RETRO_TOOLS:-$QUI/retro-tools}; else RT=${RETRO_TOOLS:-$QUI/../retro-tools}; fi
PY=${PYTHON:-python3}
SDL=$QUI/lavoro/sdl2-statica
SEPARATO=
NOME=Ultimate_Race_Pro
if [ "$1" = --codice-separato ]; then SEPARATO=--codice-separato; NOME=Ultimate_Race_Pro-compila; shift; fi
"$RT/sistemi/windows/sdl2_statica.sh" "$SDL"
STRUMENTO=${APPIMAGETOOL:-$QUI/lavoro/appimagetool}
if [ ! -x "$STRUMENTO" ]; then
    curl -fsSL -o "$STRUMENTO" https://github.com/AppImage/appimagetool/releases/download/continuous/appimagetool-x86_64.AppImage
    chmod +x "$STRUMENTO"
fi
sh "$QUI/port/etichetta.sh" linux
"$PY" "$RT/sistemi/windows/winfinto.py" costruisci \
    "$QUI/gioco/cd/estratto/ULTIM@TE RACE PRO/Ultim@te Race Pro.exe" "$QUI"/port/*.c \
    -o "$QUI/lavoro/pacchetto" --ingressi "$QUI/port/ingressi.txt" --glide --sdl-statica "$SDL/bin/sdl2-config" $SEPARATO "$@"
ACCANTO=
if [ -n "$SEPARATO" ]; then
    # il programma di preparazione si rifà sempre: deve tradurre come il traduttore che ha fatto questo programma
    rm -rf "$QUI/lavoro/prepara-linux"
    "$PY" "$RT/sistemi/windows/cartella_prepara.py" --congela -o "$QUI/lavoro/prepara-linux"
    ZIG=${ZIG_LINUX:-$("$PY" -c "import ziglang, os; print(os.path.dirname(ziglang.__file__))")}
    "$PY" "$RT/sistemi/windows/cartella_prepara.py" --sistema linux --descrittore "$QUI/lavoro/pacchetto/libreria.json" \
        --prepara "$QUI/lavoro/prepara-linux/prepara" --zig "$ZIG" -o "$QUI/lavoro/pacchetto/prepara"
    ACCANTO="--accanto $QUI/lavoro/pacchetto/prepara"
fi
convert -background none "$QUI/port/icona.svg" -resize 256x256 "$QUI/lavoro/pacchetto/icona.png"
# recomplauncher.json: quello di pubblico/ è per i pacchetti che compilano; senza, si toglie la riga del codice
"$PY" "$QUI/port/json_launcher.py" "$QUI/pubblico/recomplauncher.json" "$QUI/lavoro/pacchetto/recomplauncher.json" $SEPARATO
"$PY" "$RT/sistemi/windows/appimage.py" "$QUI/lavoro/pacchetto/avvio" -o "$QUI/lavoro/$NOME-x86_64.AppImage" $ACCANTO \
    --nome ultimate-race-pro --titolo "Ultim@te Race Pro" --icona "$QUI/lavoro/pacchetto/icona.png" \
    --commento "Ultim@te Race Pro (1998) for modern systems; needs the original CD" --appimagetool "$STRUMENTO" \
    --aggiungi "$QUI/lavoro/pacchetto/recomplauncher.json" --aggiungi "$QUI/pubblico/README.txt" --aggiungi "$QUI/pubblico/THIRD-PARTY.txt" --aggiungi "$QUI/lavoro/costruzioni/linux/BUILD.txt" \
    --tar "$QUI/lavoro/$NOME-Linux-x64.tar.gz"
