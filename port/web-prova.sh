#!/bin/sh
# Prova locale della versione per il browser (dopo port/web.sh). Avvia un server sulla porta 8765
# che dà la pagina e, sotto dati/, i file del gioco di gioco/cd/estratto (quelli elencati in
# dati/elenco.txt, che questo script rifà). Si apre dal PC (http://localhost:8765/) o dal telefono
# sulla stessa rete (http://INDIRIZZO-DEL-PC:8765/, l'indirizzo lo dice "hostname -I").
# Uso: port/web-prova.sh [porta]
set -e
QUI=$(cd "$(dirname "$0")/.." && pwd)
OUT=$QUI/lavoro/web
PORTA=${1:-8765}
GIOCO="$QUI/gioco/cd/estratto/ULTIM@TE RACE PRO"
[ -f "$OUT/avvio.wasm" ] || { echo "Manca $OUT/avvio.wasm: prima port/web.sh"; exit 1; }
ln -sfn "$QUI/gioco/cd/estratto" "$OUT/dati"
# i file che servono al gioco (non le DLL, gli installatori e le cartelle per il gioco in rete)
( cd "$GIOCO" && find . -type f | sed 's|^\./||' \
    | grep -v -i -e '\.dll$' -e '^MPLAYER/' -e '^EReg/' -e '^URUNINST' | sort ) > "$QUI/gioco/cd/estratto/elenco.txt"
echo "File del gioco: $(wc -l < "$QUI/gioco/cd/estratto/elenco.txt")"
IP=$(hostname -I 2>/dev/null | cut -d' ' -f1)
echo "Con i file presi da questo PC:   http://localhost:$PORTA/?dati=dati/   dal telefono: http://$IP:$PORTA/?dati=dati/"
echo "Come sul sito (i file si scelgono dalla pagina):   http://localhost:$PORTA/"
echo "(Ctrl+C per fermare)"
cd "$OUT" && exec python3 -m http.server "$PORTA"
