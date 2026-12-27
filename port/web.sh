#!/bin/sh
# Costruisce la versione per il browser (note 29-32).
# Traduce l'eseguibile del CD, compila con Emscripten e lascia la pagina in lavoro/web/:
# la pagina e pagina-web.zip (da pubblicare su un sito https). Per provarla: port/web-prova.sh.
# Uso: port/web.sh   (serve emcc nel PATH, o in EMCC; retro-tools accanto, o in RETRO_TOOLS)
set -e
QUI=$(cd "$(dirname "$0")/.." && pwd)
if [ -d "$QUI/retro-tools" ]; then RT=${RETRO_TOOLS:-$QUI/retro-tools}; else RT=${RETRO_TOOLS:-$QUI/../retro-tools}; fi
PY=${PYTHON:-python3}
OUT=$QUI/lavoro/web
mkdir -p "$OUT"
sh "$QUI/port/etichetta.sh" web
"$PY" "$RT/sistemi/windows/winfinto.py" costruisci \
    "$QUI/gioco/cd/estratto/ULTIM@TE RACE PRO/Ultim@te Race Pro.exe" "$QUI"/port/*.c \
    -o "$OUT" --ingressi "$QUI/port/ingressi.txt" --glide --web
cp "$QUI"/port/web/* "$OUT/"
cp "$QUI/lavoro/costruzioni/web/BUILD.txt" "$OUT/"
cp "$RT"/sistemi/windows/web/*.js "$OUT/"        # tasti sullo schermo, menu, lettura delle immagini del CD, deposito
sed -i "s/^var VERSIONE = .*/var VERSIONE = '$(date +%Y%m%d-%H%M%S)';/" "$OUT/sw.js"
# la pagina da pubblicare: solo questi file (niente dati del gioco)
( cd "$OUT" && rm -f pagina-web.zip && zip -q pagina-web.zip BUILD.txt index.html sw.js manifest.json icona-192.png icona-512.png \
    immagini.js deposito.js tocco.js menu.js avvio.js avvio.wasm )
echo "Pronto: $OUT/index.html"
