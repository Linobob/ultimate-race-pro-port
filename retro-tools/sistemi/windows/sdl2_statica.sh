#!/bin/sh
# Compila una SDL2 statica da collegare dentro i programmi da distribuire (winfinto.py costruisci
# --sdl-statica). X11, Wayland, PulseAudio, PipeWire e ALSA restano caricati a richiesta: il
# programma finito dipende solo da libc, libm e libGL.
# Uso: sdl2_statica.sh CARTELLA      (lascia CARTELLA/bin/sdl2-config; ci vuole qualche minuto)
# Servono git, cmake, gcc e le intestazioni dei sistemi grafici e audio; su Debian, Ubuntu e Mint:
#   sudo apt install git cmake libx11-dev libxext-dev libxrandr-dev libxcursor-dev libxi-dev libxss-dev \
#        libwayland-dev libxkbcommon-dev wayland-protocols libdecor-0-dev libpulse-dev libasound2-dev \
#        libpipewire-0.3-dev libudev-dev libdbus-1-dev libgl-dev libegl-dev
# (retro-tools, licenza MIT)
set -e
if [ -z "$1" ] || [ "$1" = -h ] || [ "$1" = --help ]; then sed -n '2,10p' "$0" | sed 's/^# \{0,1\}//'; exit 0; fi
DOVE=$(mkdir -p "$1" && cd "$1" && pwd)
VERSIONE=${SDL2_VERSIONE:-release-2.30.x}
if [ -x "$DOVE/bin/sdl2-config" ]; then echo "SDL2 statica già pronta: $DOVE/bin/sdl2-config"; exit 0; fi
[ -d "$DOVE/sorgenti" ] || git clone -q --depth 1 -b "$VERSIONE" https://github.com/libsdl-org/SDL.git "$DOVE/sorgenti"
cmake -S "$DOVE/sorgenti" -B "$DOVE/costruzione" -DCMAKE_BUILD_TYPE=Release -DSDL_SHARED=OFF -DSDL_STATIC=ON \
    -DSDL_STATIC_PIC=ON -DSDL_TEST=OFF -DCMAKE_INSTALL_PREFIX="$DOVE" > "$DOVE/cmake.txt"
cmake --build "$DOVE/costruzione" -j"$(nproc 2>/dev/null || echo 2)" > "$DOVE/costruzione.txt"
cmake --install "$DOVE/costruzione" > /dev/null
echo "SDL2 statica pronta: $DOVE/bin/sdl2-config"
