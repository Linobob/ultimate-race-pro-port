#!/bin/bash
# Ultim@te Race Pro: prova di velocita' sul MiSTer (note 72 e 73). Si lancia dal menu Scripts.
# Non tocca niente del MiSTer: legge /media/fat/urp-prova e scrive li' esito.txt.
Q=${URP_CARTELLA:-/media/fat/urp-prova}
S=${URP_SCRITTURE:-/tmp/urp-prova}
SEC=${URP_PROVA_SECONDI:-50}
echo "Ultim@te Race Pro - prova di velocita' n. 2"
[ -f "$Q/urp-prova" ] || { echo "Manca $Q/urp-prova"; exit 1; }
EXE=$(find "$Q" -iname 'Ultim@te Race Pro.exe' 2>/dev/null | head -n 1)
[ -n "$EXE" ] || { echo "Non trovo il gioco: copia la cartella"; echo "'ULTIM@TE RACE PRO' dentro $Q"; exit 1; }
G=$(dirname "$EXE"); CD=$(dirname "$G")
# il gioco cerca sul "CD" una cartella con questo nome preciso
[ "$(basename "$G" | tr a-z A-Z)" = "ULTIM@TE RACE PRO" ] || { echo "La cartella del gioco si deve chiamare"; echo "'ULTIM@TE RACE PRO' (ora: $G)"; exit 1; }
for f in BIN/data.bin BNK/TRCK001.BF BNK/TRCK001.BP BNK/CAREDI.BF DEC/TRCK001.DCR CSIPS.TBS; do
    [ -f "$G/$f" ] || { echo "Nella cartella del gioco manca $f"; exit 1; }
done
chmod +x "$Q"/urp-prova* 2>/dev/null
export SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy URP_PROVA_SECONDI=$SEC
ulimit -f 20480        # mai piu' di 20 MB per file: /tmp sta nella memoria del MiSTer
PRIMA=
command -v taskset >/dev/null && PRIMA="taskset 3"
command -v nice >/dev/null && PRIMA="nice -n -20 $PRIMA"
E="$Q/esito.txt"
{ echo "prova n. 2"; echo "data $(date)"; uname -a; grep -m3 -i 'model name\|bogomips\|hardware' /proc/cpuinfo
  cat /sys/devices/system/cpu/cpu0/cpufreq/scaling_cur_freq 2>/dev/null; cat /proc/loadavg; free 2>/dev/null; } > "$E"
una() {     # nome, programma, distanza, dettaglio auto, campioni (si/no)
    [ -f "$Q/$2" ] || return
    echo; echo "$1"
    export URP_PROVA_NOME="$1" URP_DISTANZA=$3 URP_LOD=$4 URP_PROVA_ESITO="$S/uno.txt"
    if [ "$5" = si ]; then unset URP_PROVA_SENZA_CAMPIONI; else export URP_PROVA_SENZA_CAMPIONI=1; fi
    rm -rf "$S"; mkdir -p "$S"
    $PRIMA "$Q/$2" --secondi $((SEC + 240)) --mhz 2000 --mostra 3 --impostazioni "$S/impostazioni.txt" --scritture "$S" --cd "$CD" \
        --registro "$S/registro.txt" "$EXE" 2> >(tee "$S/errori.txt" >&2)
    if [ -f "$S/uno.txt" ]; then
        cat "$S/uno.txt" >> "$E"; grep -m1 'IN CORSA' "$S/uno.txt" | cut -c1-62
    else
        { echo "=== $1 ==="; echo "NON RIUSCITA"; cat "$S/errori.txt"; tail -n 60 "$S/registro.txt"; dmesg 2>/dev/null | tail -n 5; } >> "$E"
        echo "Non riuscita: i dettagli sono in esito.txt"
    fi
}
una "1 - come nel 1998" urp-prova originale originale si
una "2 - come nel 1998, codice Thumb" urp-prova-t originale originale no
una "3 - come il port sul PC" urp-prova massima pieno no
sync
echo; echo "Finito. Mandami il file $E"
