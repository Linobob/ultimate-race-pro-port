#!/usr/bin/env python3
"""Legge dal gioco in esecuzione (lavoro/avvio) lo stato della gara: variabili del menu,
fase, classifica dal vivo e tabella degli arrivi. Serve all'indagine sul campionato (nota 20).

Uso:  port/stato_gara.py                 stampa tutto
      port/stato_gara.py --imposta NOME VALORE   scrive una variabile del menu (es. NUMERO_CIRCUIT 2)
      port/stato_gara.py --condizioni 3          in gara, passa subito a notte e tempesta

Solo Linux: legge /proc/PID/mem, dove la memoria del gioco sta agli indirizzi originali.
"""
import argparse
import struct
import subprocess
import sys

INTERFACCIA = 0x876718      # puntatore all'oggetto dell'interfaccia; [0] = prima variabile
ENTITA = 0x7b8140           # tabella delle entità della gara, passo 0x11e
PASSO_ENTITA = 0x11E
NUMERO_ENTITA = 0x7c1860
CLASSIFICA = 0x836b80       # posizione dal vivo, un intero per entità
OROLOGIO = 0x7c1070         # tempo di gara in millesimi
ARRIVI = 0x83e200           # tabella degli arrivi: 16 righe da 0x40
FASI = (0x567118, 0x567114)  # tabella e indice della fase: 6 attesa del cambio, 15 gara, 18-20 fine
PISTE = 0x850100            # tabella delle piste, passo 0xa8, nome all'inizio
METEO = 0x5096e4            # tipo di condizioni, letto a ogni immagine: 0 giorno, 1 pioggia, 2 notte, 3 tempesta
NOMI_METEO = {0: "giorno", 1: "pioggia", 2: "notte", 3: "tempesta", 4: "arena", -1: "orari della pista"}
TIPO = {3: "giocatore", 6: "avversario"}


class Gioco:
    def __init__(self, pid=None):
        if pid is None:
            out = subprocess.run(["pgrep", "-f", "lavoro/avvio"], capture_output=True, text=True).stdout.split()
            if not out:
                sys.exit("Il gioco non è in esecuzione (lavoro/avvio).")
            pid = int(out[0])
        self.f = open("/proc/%d/mem" % pid, "r+b", buffering=0)

    def leggi(self, indirizzo, quanti):
        self.f.seek(indirizzo)
        return self.f.read(quanti)

    def i32(self, indirizzo):
        return struct.unpack("<i", self.leggi(indirizzo, 4))[0]

    def u32(self, indirizzo):
        return struct.unpack("<I", self.leggi(indirizzo, 4))[0]

    def testo(self, indirizzo, quanti=64):
        return self.leggi(indirizzo, quanti).split(b"\0")[0].decode("latin1")

    def variabili(self):
        """Le variabili del menu: lista concatenata, nome a +8, valore a +0x4c, successiva a +4."""
        nodo = self.u32(self.u32(INTERFACCIA))
        trovate = {}
        while nodo and len(trovate) < 2000:
            trovate[self.testo(nodo + 8)] = (nodo, self.i32(nodo + 0x4C))
            nodo = self.u32(nodo + 4)
        return trovate

    def imposta(self, nome, valore):
        nodo = self.variabili()[nome.upper()][0]
        self.f.seek(nodo + 0x4C)
        self.f.write(struct.pack("<i", valore))

    def fase(self):
        tabella = self.u32(FASI[0])
        return self.i32(tabella + 4 * self.i32(FASI[1])) if tabella else -1

    def auto(self):
        """Le auto in gara: (indice, nome, tipo, posizione, metri percorsi, bit di stato)."""
        elenco = []
        for i in range(min(self.i32(NUMERO_ENTITA), 40)):
            b = self.leggi(ENTITA + i * PASSO_ENTITA, PASSO_ENTITA)
            if b[0x3D] in TIPO:
                nome = b[0x0C:0x2C].split(b"\0")[0].decode("latin1")
                elenco.append((i, nome[3:] if nome.startswith("Car") else nome, TIPO[b[0x3D]],
                               self.i32(CLASSIFICA + 4 * i), struct.unpack_from("<f", b, 0x73)[0], b[0x81] & 0xC0))
        return elenco

    def arrivi(self):
        """La tabella degli arrivi: (nome, tempo in ms, giro migliore in ms, arrivato, eliminato)."""
        righe = []
        for i in range(16):
            b = self.leggi(ARRIVI + i * 0x40, 0x40)
            nome = b[0x14:0x34].split(b"\0")[0].decode("latin1")
            if nome:
                tempo, migliore = struct.unpack_from("<ii", b, 4)
                eliminato = struct.unpack_from("<d", b, 0x0C)[0] != 0.0
                righe.append((nome, tempo, migliore, struct.unpack_from("<i", b, 0x38)[0] != 0, eliminato))
        return righe

    def piste(self):
        nomi = []
        for i in range(32):
            nome = self.testo(PISTE + i * 0xA8, 16)
            if not nome:
                break
            nomi.append(nome)
        return nomi


def tempo(ms):
    return "%d:%02d:%02d" % (ms // 60000, ms // 1000 % 60, ms // 10 % 100)


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--pid", type=int, help="processo del gioco (senza: il primo lavoro/avvio)")
    p.add_argument("--imposta", nargs=2, metavar=("NOME", "VALORE"), help="scrive una variabile del menu")
    p.add_argument("--condizioni", type=int, choices=(0, 1, 2, 3), help="cambia subito le condizioni: 0 giorno, 1 pioggia, 2 notte, 3 tempesta")
    a = p.parse_args()
    g = Gioco(a.pid)
    if a.condizioni is not None:
        g.f.seek(METEO)
        g.f.write(struct.pack("<i", a.condizioni))
    if a.imposta:
        g.imposta(a.imposta[0], int(a.imposta[1]))
    v = g.variabili()
    print("Fase: %d   orologio: %s" % (g.fase(), tempo(g.i32(OROLOGIO))))
    print("Condizioni: %s" % NOMI_METEO.get(g.i32(METEO), "?"))
    print("Piste: " + " ".join("%d=%s" % (i, n) for i, n in enumerate(g.piste())))
    print("Variabili: " + ", ".join("%s=%d" % (n, v[n][1]) for n in
                                    ("NUMERO_CIRCUIT", "NOMBRE_DE_TOUR", "DIFFICULTY", "HORAIRE",
                                     "IS_CHECK_POINT", "NUMERO_VOITURE") if n in v))
    print("Auto in gara:")
    for i, nome, tipo, pos, metri, bit in sorted(g.auto(), key=lambda x: x[3]):
        print("  %d  %-12s %-10s %7.0f m  stato 0x%02x" % (pos, nome, tipo, metri, bit))
    print("Arrivi:")
    for nome, t, migliore, arrivato, eliminato in g.arrivi():
        stato = "eliminato" if eliminato else tempo(t) if arrivato else "in gara (riga vecchia)"
        print("  %-16s %s" % (nome, stato))


if __name__ == "__main__":
    main()
