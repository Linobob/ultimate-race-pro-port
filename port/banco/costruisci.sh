#!/bin/sh
# Banco di prova degli avversari: lavoro/banco/urp-banco (Linux, senza grafica). Dopo port/costruisci.sh. Vedi banco.py.
set -e
QUI=$(cd "$(dirname "$0")/../.." && pwd); RT=${RETRO_TOOLS:-$QUI/../retro-tools}
W="$RT/sistemi/windows"; L="$QUI/lavoro"; M="$L/banco"
mkdir -p "$M"
AVVOLTE=
for f in SDL_CreateWindow SDL_GL_CreateContext SDL_GL_GetCurrentContext SDL_GL_SetSwapInterval SDL_GL_SetAttribute \
         SDL_GL_ExtensionSupported SDL_GL_GetDrawableSize SDL_GL_SwapWindow; do AVVOLTE="$AVVOLTE -Wl,--wrap=$f"; done
${CC:-gcc} -O2 -g -fPIE -frounding-math -fno-strict-aliasing -w -rdynamic -I"$RT/cpu/x86" -I"$W" $(sdl2-config --cflags) $AVVOLTE "$L/tradotto.o" \
    "$W/winfinto.c" "$W/winfinto_base.c" "$W/winfinto_cd.c" "$W/winfinto_directx.c" "$W/winfinto_finestre.c" "$W/winfinto_importa.c" \
    "$W/winfinto_impostazioni.c" "$W/winfinto_sdl.c" "$W/winfinto_menu.c" "$W/winfinto_glide.c" "$L/importate.c" "$L/carattere.c" \
    "$QUI"/port/*.c "$QUI/port/mister/gl_finta.c" "$QUI/port/banco/banco.c" $(sdl2-config --libs) -lm -lpthread -ldl -o "$M/urp-banco"
echo "Pronto: $M/urp-banco"
