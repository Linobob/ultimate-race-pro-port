#!/bin/sh
# Costruisce la versione Windows a 64 bit del gioco tradotto, da distribuire:
# lavoro/Ultimate_Race_Pro-windows-x64.zip con dentro "Ultimate Race Pro.exe".
# Come per l'AppImage, i dati li importa chi gioca dal suo CD (vedi note/14-importazione.md).
# Uso: port/windows.sh [--codice-separato]   (dalla cartella del progetto; retro-tools accanto, o in RETRO_TOOLS)
# --codice-separato (nota 68): senza il codice del gioco tradotto, con la cartella prepara/ (prepara.exe + zig)
# che lo prepara sul PC di chi gioca; lavoro/Ultimate_Race_Pro-compila-windows-x64.zip. prepara.exe si fa su
# Windows (workflow "prepara per Windows" di retro-tools): l'artefatto prepara-windows va scompattato in
# lavoro/prepara-windows/prepara/ (o dove dice PREPARA_WINDOWS). zig per Windows: dal pacchetto ziglang di pip.
# Servono mingw-w64 (sudo apt install mingw-w64) e ImageMagick per l'icona; la prima volta scarica
# la SDL2 per mingw in lavoro/sdl2-mingw. Per provarla su Linux: wine (vedi note/14).
set -e
QUI=$(cd "$(dirname "$0")/.." && pwd)
if [ -d "$QUI/retro-tools" ]; then RT=${RETRO_TOOLS:-$QUI/retro-tools}; else RT=${RETRO_TOOLS:-$QUI/../retro-tools}; fi
PY=${PYTHON:-python3}
SDL_VERSIONE=${SDL2_VERSIONE:-2.30.12}
SDL=$QUI/lavoro/sdl2-mingw/SDL2-$SDL_VERSIONE/x86_64-w64-mingw32
SEPARATO=
NOME=Ultimate_Race_Pro-windows-x64
if [ "$1" = --codice-separato ]; then SEPARATO=--codice-separato; NOME=Ultimate_Race_Pro-compila-windows-x64; shift; fi
if [ ! -x "$SDL/bin/sdl2-config" ]; then
    mkdir -p "$QUI/lavoro/sdl2-mingw"
    curl -fsSL https://github.com/libsdl-org/SDL/releases/download/release-$SDL_VERSIONE/SDL2-devel-$SDL_VERSIONE-mingw.tar.gz \
        | tar xz -C "$QUI/lavoro/sdl2-mingw"
fi
OUT=$QUI/lavoro/windows
mkdir -p "$OUT"
convert -background none "$QUI/port/icona.svg" -define icon:auto-resize=256,64,48,32,16 "$OUT/icona.ico"
# il manifesto chiede a Windows (10 1903 o più nuovo) i percorsi in UTF-8: senza, le cartelle con
# lettere accentate (un utente "Niccolò") non si aprono
cp "$QUI/port/manifesto.xml" "$OUT/manifesto.xml"
printf '1 ICON "icona.ico"\n1 24 "manifesto.xml"\n' > "$OUT/risorse.rc"
sh "$QUI/port/etichetta.sh" windows
( cd "$OUT" && "$PY" "$RT/sistemi/windows/winfinto.py" costruisci \
    "$QUI/gioco/cd/estratto/ULTIM@TE RACE PRO/Ultim@te Race Pro.exe" "$QUI"/port/*.c \
    -o "$OUT" --ingressi "$QUI/port/ingressi.txt" --glide --windows --memoria-spostata --risorse risorse.rc --sdl-statica "$SDL/bin/sdl2-config" $SEPARATO )
x86_64-w64-mingw32-strip -o "$OUT/Ultimate Race Pro.exe" "$OUT/avvio.exe"
rm -rf "$OUT/prepara"
if [ -n "$SEPARATO" ]; then
    PREPARA_WIN=${PREPARA_WINDOWS:-$QUI/lavoro/prepara-windows/prepara}
    if [ ! -f "$PREPARA_WIN/prepara.exe" ]; then
        echo "Manca prepara.exe per Windows in $PREPARA_WIN: scompatta lì l'artefatto prepara-windows del workflow di retro-tools." >&2
        exit 1
    fi
    ZIGW=${ZIG_WINDOWS:-$QUI/lavoro/zig-windows}
    if [ ! -f "$ZIGW/ziglang/zig.exe" ]; then
        V=$("$PY" -c "import importlib.metadata as m; print(m.version('ziglang'))")
        rm -rf "$ZIGW"; mkdir -p "$ZIGW"
        "$PY" -m pip download "ziglang==$V" --platform win_amd64 --only-binary=:all: --no-deps -d "$ZIGW" -q
        "$PY" -c "import zipfile, glob, sys; zipfile.ZipFile(glob.glob(sys.argv[1] + '/ziglang-*.whl')[0]).extractall(sys.argv[1])" "$ZIGW"
    fi
    "$PY" "$RT/sistemi/windows/cartella_prepara.py" --sistema windows --descrittore "$OUT/libreria.json" \
        --prepara "$PREPARA_WIN" --zig "$ZIGW/ziglang" -o "$OUT/prepara"
fi
"$PY" "$QUI/port/json_launcher.py" "$QUI/pubblico/recomplauncher.json" "$OUT/recomplauncher.json" $SEPARATO
"$PY" -c "import os, sys, zipfile
z = zipfile.ZipFile(sys.argv[1], 'w', zipfile.ZIP_DEFLATED)
for f in sys.argv[2:]:
    if os.path.isdir(f):
        for c, _, fs in os.walk(f):
            for g in fs: z.write(os.path.join(c, g), os.path.relpath(os.path.join(c, g), os.path.dirname(f)))
    elif os.path.exists(f): z.write(f, os.path.basename(f))
z.close()" "$QUI/lavoro/$NOME.zip" "$OUT/Ultimate Race Pro.exe" "$OUT/prepara" \
    "$OUT/recomplauncher.json" "$QUI/pubblico/README.txt" "$QUI/pubblico/THIRD-PARTY.txt" "$QUI/lavoro/costruzioni/windows/BUILD.txt"
echo "Pronto: $QUI/lavoro/$NOME.zip"
