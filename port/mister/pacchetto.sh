#!/bin/sh
# Il pacchetto della prova per il MiSTer: i due programmi senza simboli, lo script e le istruzioni.
# Prima: sh port/mister/costruisci.sh urp-prova-simboli  e  sh port/mister/costruisci.sh --thumb urp-prova-t-simboli
# (le copie con i simboli restano in lavoro/mister/ per port/mister/profilo.py).
set -e
QUI=$(cd "$(dirname "$0")/../.." && pwd); M="$QUI/lavoro/mister"; D="$M/pacchetto"
STRIP=${STRIP:-arm-linux-gnueabihf-objcopy}
rm -rf "$D"; mkdir -p "$D/urp-prova" "$D/Scripts"
for n in urp-prova urp-prova-t; do
    [ -f "$M/$n-simboli" ] || { echo "Manca $M/$n-simboli"; exit 1; }
    $STRIP -g "$M/$n-simboli" "$D/urp-prova/$n"
done
cp "$QUI/port/mister/urp_prova.sh" "$D/Scripts/"
cat > "$D/LEGGIMI.txt" <<'F'
Ultim@te Race Pro - prova di velocita' sul MiSTer, n. 2

Se hai gia' fatto la prova n. 1 il gioco e' gia' sulla scheda: copia solo
     urp-prova/urp-prova     ->  /media/fat/urp-prova/urp-prova      (al posto del vecchio)
     urp-prova/urp-prova-t   ->  /media/fat/urp-prova/urp-prova-t    (nuovo)
     Scripts/urp_prova.sh    ->  /media/fat/Scripts/urp_prova.sh     (al posto del vecchio)

Se parti da zero, in piu' copia la cartella del gioco "ULTIM@TE RACE PRO" (sul PC:
~/repos/ultimate-race-pro/gioco/cd/estratto/ULTIM@TE RACE PRO) dentro /media/fat/urp-prova

Sul MiSTer: menu, Scripts, urp_prova. Tre gare da 50 secondi, in tutto 5 minuti circa.
Non si vede il gioco: solo testo. E' normale.
Alla fine riprendi /media/fat/urp-prova/esito.txt: serve per la diagnosi.

Per togliere tutto: cancella /media/fat/urp-prova e /media/fat/Scripts/urp_prova.sh
F
rm -f "$M/Ultimate_Race_Pro-prova-MiSTer-2.zip"
(cd "$D" && zip -qr "$M/Ultimate_Race_Pro-prova-MiSTer-2.zip" LEGGIMI.txt urp-prova Scripts)
echo "Pronto: $M/Ultimate_Race_Pro-prova-MiSTer-2.zip"
