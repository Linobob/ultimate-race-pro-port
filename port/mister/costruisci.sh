#!/bin/sh
# Compila la prova di velocità per il MiSTer (ARM a 32 bit, glibc 2.31): lavoro/mister/urp-prova.
# Uso: port/mister/costruisci.sh [--senza-locali] [--thumb] [--pinedra SDK] [nome]
#   --senza-locali  la traduzione di prima, con i registri nella variabile globale (per i confronti)
#   --thumb         codice Thumb-2 invece che ARM (più corto)
#   --pinedra SDK   il gioco vero, con la grafica di Pinedra GPU: SDK è la cartella dell'SDK scompattato
#                   (pinedra-sdk-N.N.N, da github.com/catallo/pinedra-gpu/releases). Senza: la prova di velocità
#                   senza grafica (note 72 e 73), che vuole SDL_ARM
#   nome            nome del programma (predefinito urp-prova; con --pinedra urp)
# Serve zig (pip install ziglang) e una SDL2 statica per ARM, in SDL_ARM (la cartella con include/ e lib/).
# Traduce da sé (winfinto.py costruisci --locali), in lavoro/mister/pc o lavoro/mister/pc-senza.
set -e
QUI=$(cd "$(dirname "$0")/../.." && pwd)
RT=${RETRO_TOOLS:-$QUI/../retro-tools}
W="$RT/sistemi/windows"; M="$QUI/lavoro/mister"
PY=${PYTHON:-python3}
LOCALI="--locali --effetti-x87 $QUI/port/effetti_x87.txt"; T=pc; MODO=; SIGLA=arm; NOME=; SDK=
while [ $# -gt 0 ]; do
    case "$1" in
        --senza-locali) LOCALI=; T=pc-senza ;;
        --thumb) MODO=+thumb_mode; SIGLA=thumb ;;
        --pinedra) SDK=$2; shift ;;
        *) NOME=$1 ;;
    esac
    shift
done
L="$M/$T"; mkdir -p "$L"
if [ -n "$SDK" ]; then
    [ -f "$SDK/lib/libGL.so.1" ] || { echo "In $SDK non c'è lib/libGL.so.1: non è l'SDK di Pinedra scompattato"; exit 1; }
    NOME=${NOME:-urp}
else
    SDL_ARM=${SDL_ARM:?manca SDL_ARM: la cartella di una SDL2 statica per ARM}
    NOME=${NOME:-urp-prova}
fi
sh "$QUI/port/etichetta.sh" mister
# la traduzione (e un programma per questo computer, che qui non serve)
"$PY" "$W/winfinto.py" costruisci "$QUI/gioco/cd/estratto/ULTIM@TE RACE PRO/Ultim@te Race Pro.exe" "$QUI"/port/*.c \
    -o "$L" --ingressi "$QUI/port/ingressi.txt" --glide $LOCALI
CC="$PY -m ziglang cc -target arm-linux-gnueabihf.2.31 -mcpu=cortex_a9"
OPZ="-O2 -g -fno-strict-aliasing -fno-sanitize=all -w -Wno-implicit-function-declaration -D_FILE_OFFSET_BITS=64 -fno-pie -I$RT/cpu/x86 -I$W"
O="$L/tradotto-$SIGLA.o"
if [ ! -e "$O" ] || [ "$L/tradotto.c" -nt "$O" ] || [ "$RT/cpu/x86/x86rt.h" -nt "$O" ]; then
    echo "Compilo il codice tradotto per ARM (qualche minuto)..."
    $CC$MODO $OPZ ${OPZ_TRADOTTO:--fomit-frame-pointer} -c "$L/tradotto.c" -o "$O"
fi
BASE="$W/winfinto.c $W/winfinto_base.c $W/winfinto_cd.c $W/winfinto_directx.c $W/winfinto_finestre.c $W/winfinto_importa.c
    $W/winfinto_impostazioni.c $W/winfinto_sdl.c $W/winfinto_menu.c $W/winfinto_glide.c $L/importate.c $L/carattere.c"
if [ -n "$SDK" ]; then
    # il gioco vero: OpenGL 1.x senza shader (WINFINTO_GL1), SDL2 e libGL dell'SDK, da portare accanto al programma
    $CC $OPZ -DWINFINTO_GL1 -DURP_MISTER -I"$SDK/include/SDL2" -no-pie -rdynamic -Wl,--image-base=0x70000000 "$O" $BASE "$QUI"/port/*.c \
        -L"$SDK/lib" -lSDL2 -lGL -lm -lpthread -ldl -lrt -o "$M/$NOME"
    echo "Pronto: $M/$NOME"
    exit 0
fi
AVVOLTE=
for f in SDL_CreateWindow SDL_GL_CreateContext SDL_GL_GetCurrentContext SDL_GL_SetSwapInterval SDL_GL_SetAttribute \
         SDL_GL_ExtensionSupported SDL_GL_GetDrawableSize SDL_GL_SwapWindow; do AVVOLTE="$AVVOLTE -Wl,--wrap=$f"; done
# indirizzo fisso in alto: sotto 0x40000000 sta la memoria del gioco
$CC $OPZ -I"$SDL_ARM/include/SDL2" -no-pie -rdynamic -Wl,--image-base=0x70000000 $AVVOLTE "$O" $BASE \
    "$QUI"/port/*.c "$QUI"/port/mister/*.c "$SDL_ARM/lib/libSDL2.a" -lm -lpthread -ldl -lrt -o "$M/$NOME"
echo "Pronto: $M/$NOME"
