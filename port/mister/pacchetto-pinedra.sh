#!/bin/sh
# Il pacchetto del gioco per il MiSTer con la grafica di Pinedra GPU (nota 74): quello che va sulla scheda.
# Uso: port/mister/pacchetto-pinedra.sh SDK
#   SDK   la cartella dell'SDK di Pinedra scompattato (pinedra-sdk-N.N.N): da lì vengono il core e le librerie,
#         che devono essere della stessa versione.
# Prima: sh port/mister/costruisci.sh --thumb --pinedra SDK urp-simboli
# Il pacchetto rispecchia /media/fat: urp/ (programma, core, librerie, avvio) e Scripts/urp_setup.sh.
# I dati del gioco non ci sono: restano dove li ha messi chi gioca (vedi run.sh).
set -e
QUI=$(cd "$(dirname "$0")/../.." && pwd); M="$QUI/lavoro/mister"; D="$M/pacchetto-pinedra"
SDK=${1:?manca la cartella dell SDK di Pinedra}
STRIP=${STRIP:-arm-linux-gnueabihf-objcopy}
NOME="Ultimate Race Pro"                # il nome del core per MiSTer (al massimo 19 caratteri)
[ -f "$M/urp-simboli" ] || { echo "Manca $M/urp-simboli"; exit 1; }
rm -rf "$D"; mkdir -p "$D/urp/core" "$D/urp/lib" "$D/Scripts"
$STRIP -g "$M/urp-simboli" "$D/urp/urp"
cp "$SDK/core/Pinedra SDK.rbf" "$D/urp/core/$NOME.rbf"
cp "$SDK"/lib/libGL.so.1 "$SDK"/lib/libSDL2-2.0.so.0 "$SDK"/lib/segv_report.so "$D/urp/lib/"
cp "$SDK/standalone/launcher.sh" "$D/urp/"
NOME240="Ultimate Race 240p"              # lo stesso gioco, ma 640x480 mostrato come 240p sulle TV a 15 kHz
NOME1G="Ultimate Race 1GHz"               # il processore a 1000 MHz invece di 800 (nota 77): non tutte le schede reggono
NOME1G240="Ultimate 240p 1GHz"
printf '%s|run.sh\n%s|run240.sh\n%s|run1g.sh\n%s|run240-1g.sh\n' "$NOME" "$NOME240" "$NOME1G" "$NOME1G240" > "$D/urp/launcher.txt"
printf '#!/bin/sh\n# Come run.sh, con il processore a 1000 MHz finche il gioco gira (lo fa il driver di Pinedra, che all uscita rimette 800).\n# Se la scheda non regge, il MiSTer si blocca: spegnere, riaccendere e usare la voce normale.\nexport PND_CPU_MHZ=1000\nexec "$(dirname "$0")/run.sh"\n' > "$D/urp/run1g.sh"
printf '#!/bin/sh\n# 240p e processore a 1000 MHz insieme.\nexport PND_240P=1\nexport PND_CPU_MHZ=1000\nexec "$(dirname "$0")/run.sh"\n' > "$D/urp/run240-1g.sh"
printf '#!/bin/sh\n# Come run.sh, con 640x480 mostrato in 240p (una riga ogni due, senza sfarfallio) sulle TV a 15 kHz.\nexport PND_240P=1\nexec "$(dirname "$0")/run.sh"\n' > "$D/urp/run240.sh"
cp "$SDK/VERSIONS" "$D/urp/PINEDRA-VERSIONS.txt"
[ ! -f "$QUI/lavoro/costruzioni/mister/BUILD.txt" ] || cp "$QUI/lavoro/costruzioni/mister/BUILD.txt" "$D/urp/BUILD.txt"
cat > "$D/urp/run.sh" <<'F'
#!/bin/sh
# Avviato dal launcher di Pinedra quando MiSTer carica il core "Ultimate Race Pro".
cd "$(dirname "$0")" || exit 1
export LD_LIBRARY_PATH="$PWD/lib"
export LD_PRELOAD="$PWD/lib/segv_report.so"     # se il programma cade, dice dove
# i dati del gioco: la cartella "ULTIM@TE RACE PRO" qui accanto, o quella della prova di velocità
CD=$PWD
[ -d "$CD/ULTIM@TE RACE PRO" ] || CD=/media/fat/urp-prova
if [ ! -f "$CD/ULTIM@TE RACE PRO/Ultim@te Race Pro.exe" ]; then
    echo "Manca la cartella del gioco: copia 'ULTIM@TE RACE PRO' in $PWD" > "$PWD/uscita.txt"
    exit 1
fi
S=$PWD/scritture
mkdir -p "$S"
: > "$S/GLIDE2X.DLL"                            # il gioco cerca questo file prima di caricare la Glide
# distanza di disegno, dettaglio delle auto e risoluzione (640x480 o 800x600) si scelgono in Settings
export PND_MODE=640x480                         # lo schermo che SDL vede
export PND_HUD=${PND_HUD:-1}                    # in alto: immagini al secondo e tempi (Alt + Stamp lo toglie)
export PND_STATS=${PND_STATS:-600}              # in uscita.txt: dove va il tempo, ogni 600 immagini
# la frequenza vera del processore, letta a gioco avviato (cpu.txt): serve a confrontare i tempi di 800 e 1000 MHz
F=/sys/devices/system/cpu/cpu0/cpufreq/cpuinfo_cur_freq
echo "chiesti ${PND_CPU_MHZ:-800} MHz" > "$PWD/cpu.txt"
( sleep 40; echo "dopo 40 s: $(cat $F 2>/dev/null || echo sconosciuta) kHz" >> "$PWD/cpu.txt" ) &
exec ./urp --mhz 2000 --mostra 3 --impostazioni "$S/impostazioni.txt" --scritture "$S" --cd "$CD" \
    --registro "$PWD/registro.txt" "$CD/ULTIM@TE RACE PRO/Ultim@te Race Pro.exe" > "$PWD/uscita.txt" 2>&1
F
sed -e 's|^PORT_DIR=.*|PORT_DIR=/media/fat/urp|' -e "s|^CORE=.*|CORE=\"urp/core/$NOME\"|" \
    -e 's|^MENU_DIR=.*|MENU_DIR="/media/fat/_Other"|' -e "s|^SHORTCUTS=.*|SHORTCUTS=(\"$NOME\|$NOME\" \"$NOME240\|$NOME240\" \"$NOME1G\|$NOME1G\" \"$NOME1G240\|$NOME1G240\")|" \
    "$SDK/standalone/setup.sh" > "$D/Scripts/urp_setup.sh"
chmod +x "$D/urp/run1g.sh" "$D/urp/run240-1g.sh" "$D/urp/run240.sh" "$D/urp/run.sh" "$D/urp/launcher.sh" "$D/urp/urp" "$D/Scripts/urp_setup.sh"
cat > "$D/LEGGIMI.txt" <<'F'
Ultim@te Race Pro sul MiSTer con Pinedra GPU - prova n. 5: pulsanti del pad, volume, avversari

Novita': A o Start saltano i filmati; a gara finita A = F1 (avanti), X = F2 (di nuovo), Y = F3 (salva).
In Settings: Effects volume, Steering response, Opponents' driving. Il file urp/BUILD.txt dice che versione e'.

Se hai gia' installato la prova di prima:
1. Copia la cartella urp sopra /media/fat/urp (sostituendo i file) e Scripts/urp_setup.sh
   sopra /media/fat/Scripts/urp_setup.sh.
2. Sul MiSTer: menu, Scripts, urp_setup (solo se non l'hai gia' fatto per le voci a 1 GHz).

Nel menu del MiSTer, in Other, ora ci sono quattro voci:
     Ultimate Race Pro     640x480 (480i sulle TV a 15 kHz), processore a 800 MHz
     Ultimate Race 240p    lo stesso, mostrato in 240p
     Ultimate Race 1GHz    come la prima, con il processore a 1000 MHz
     Ultimate 240p 1GHz    come la seconda, con il processore a 1000 MHz

Le voci a 1 GHz sono un overclock: serve un MiSTer aggiornato (kernel 6.18 o dopo) e un buon
raffreddamento (dissipatore e ventola). Non tutte le schede reggono: se il MiSTer si blocca,
spegni, riaccendi e usa le voci normali. All'uscita dal gioco il processore torna a 800 MHz.

L'uscita analogica (F12, Video, "Analog video": 15 kHz, "Save settings") va scelta una volta
per ciascuna voce. La risoluzione si cambia nel gioco: Settings, Display, Resolution.

Dopo la prova riprendi da /media/fat/urp, per la diagnosi: registro.txt, uscita.txt e cpu.txt
(meglio una coppia per la voce normale e una per quella a 1 GHz, stessa pista).
Se non parte: /tmp/pnd-launcher-*.log (va preso prima di spegnere il MiSTer).

Per togliere tutto: da ssh "/media/fat/Scripts/urp_setup.sh --off", poi cancella /media/fat/urp
e /media/fat/Scripts/urp_setup.sh. I dati del gioco stanno in /media/fat/urp-prova.

Il core (urp/core) e le librerie (urp/lib) sono di Pinedra GPU, cosi' come escono dal suo SDK
(versioni in urp/PINEDRA-VERSIONS.txt): github.com/catallo/pinedra-gpu
Il core e' sotto GPL-3.0, il driver e le librerie sotto LGPL-3.0.
F
rm -f "$M/Ultimate_Race_Pro-MiSTer-Pinedra.zip"
(cd "$D" && zip -qr "$M/Ultimate_Race_Pro-MiSTer-Pinedra.zip" LEGGIMI.txt urp Scripts)
echo "Pronto: $M/Ultimate_Race_Pro-MiSTer-Pinedra.zip"
