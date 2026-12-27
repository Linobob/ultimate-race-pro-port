#!/usr/bin/env python3
"""Dice dove e per quanto si fermano gli avversari, dai file di port/banco/banco.c (nota 79).

Uso:  port/banco/banco.py corri DIR [--piste 1,6] [--secondi 300] [--fps 33,29] [--livello 1] [--insieme 2]
      port/banco/banco.py leggi FILE.dat...          una riga per gara e i punti dove si fermano
      port/banco/banco.py punti FILE.dat...          i punti messi insieme per pista (il nome deve cominciare con pNN)

"corri" lancia lavoro/banco/urp-banco (port/banco/costruisci.sh) e lascia DIR/pNN-FPS.dat. FPS diversi danno gare diverse.
"""
import argparse
import collections
import math
import os
import struct
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor

QUI = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
LENTA = 6.0         # m/s: sotto, l'auto conta come ferma
CAMPI = "i tipo m x y z vx vy vz timer"
Auto = collections.namedtuple("Auto", CAMPI)


def leggi(percorso):
    """(linea, [(ms, [Auto])])"""
    b = open(percorso, "rb").read()
    if b[:4] != b"URPB":
        raise SystemExit("%s: non è un file del banco" % percorso)
    n = struct.unpack_from("<i", b, 4)[0]
    linea = [struct.unpack_from("<3d", b, 8 + 24 * k) for k in range(n)]
    p = 8 + 24 * n
    istanti = []
    while p + 8 <= len(b):
        t, q = struct.unpack_from("<2i", b, p)
        p += 8
        if p + 40 * q > len(b):
            break
        istanti.append((t, [Auto(*struct.unpack_from("<10f", b, p + 40 * k)) for k in range(q)]))
        p += 40 * q
    return linea, istanti


def soste(istanti, dopo=8.0):
    """Le soste degli avversari: (auto, inizio in s, secondi da ferma, durata, metri, x, z)."""
    strade = collections.defaultdict(list)
    for t, auto in istanti:
        for a in auto:
            if a.tipo == 6:
                strade[int(a.i)].append((t / 1000, a))
    trovate = []
    for i, s in strade.items():
        ora = None
        for (t, a), (t2, _) in zip(s, s[1:]):
            if t < dopo or math.hypot(a.vx, a.vz) >= LENTA:
                continue
            if ora and t - ora[1] < 3:
                ora[1] = t2
                ora[2] += t2 - t
            else:
                ora = [t, t2, t2 - t, a]
                trovate.append((i, ora))
    return strade, [(i, o[0], o[2], o[1] - o[0], o[3].m, o[3].x, o[3].z) for i, o in trovate if o[2] > 0.3]


def corri(d, piste, secondi, fps, livello, insieme):
    gioco = os.path.join(QUI, "gioco/cd/estratto")
    os.makedirs(d, exist_ok=True)

    def una(cosa):
        p, f = cosa
        nome = os.path.join(d, "p%02d-%d" % (p, f))
        os.makedirs(nome, exist_ok=True)
        open(os.path.join(nome, "GLIDE2X.DLL"), "w").close()
        ambiente = dict(os.environ, URP_BANCO_PISTA=str(p), URP_BANCO_SECONDI=str(secondi), URP_BANCO_USCITA=nome + ".dat",
                        URP_BANCO_LIVELLO=str(livello), URP_DISTANZA="originale", URP_LOD="originale", URP_FOTO_AUTO="no",
                        SDL_VIDEODRIVER="dummy", SDL_AUDIODRIVER="dummy")
        with open(nome + "/uscita.txt", "w") as u:
            r = subprocess.run([os.path.join(QUI, "lavoro/banco/urp-banco"), "--mhz", "2000", "--mostra", "3", "--fps-finti", str(f),
                                "--scritture", nome, "--cd", gioco, "--registro", nome + "/registro.txt",
                                os.path.join(gioco, "ULTIM@TE RACE PRO/Ultim@te Race Pro.exe")],
                               env=ambiente, stdout=u, stderr=subprocess.STDOUT, timeout=1800)
        if r.returncode:
            print("p%02d-%d: uscita %d" % (p, f, r.returncode), file=sys.stderr)
        return nome + ".dat"

    with ThreadPoolExecutor(insieme) as e:
        return [n for n in e.map(una, [(p, f) for f in fps for p in piste]) if os.path.exists(n)]


def stampa(file):
    for f in file:
        linea, istanti = leggi(f)
        strade, s = soste(istanti)
        metri = [v[-1][1].m for v in strade.values()]
        print("%s: %d s, linea %d m, avversari %.0f m in media (%.0f-%.0f), fermi %.1f s in %d soste" % (
            os.path.basename(f), istanti[-1][0] / 1000, len(linea), sum(metri) / len(metri), min(metri), max(metri),
            sum(x[2] for x in s), len(s)))


def punti(file, raggio=25):
    per_pista = collections.defaultdict(list)
    for f in file:
        linea, istanti = leggi(f)
        strade, s = soste(istanti)
        passaggi = sum(v[-1][1].m / len(linea) for v in strade.values())
        per_pista[os.path.basename(f)[:3]].append((len(linea), passaggi, s))
    for p, gare in sorted(per_pista.items()):
        n = gare[0][0]
        gruppi = []
        for q in sorted(((x[4] % n, x) for g in gare for x in g[2]), key=lambda c: c[0]):
            if gruppi and q[0] - gruppi[-1][-1][0] < raggio:
                gruppi[-1].append(q)
            else:
                gruppi.append([q])
        tot = sum(x[2] for g in gare for x in g[2])
        print("%s (%d gare, %.0f passaggi, linea %d m): fermi %.0f s" % (p, len(gare), sum(g[1] for g in gare), n, tot))
        for g in gruppi:
            print("    metro %4.0f: %2d soste, %5.1f s fermi  (x %.0f, z %.0f)" % (
                sum(c[0] for c in g) / len(g), len(g), sum(c[1][2] for c in g), g[0][1][5], g[0][1][6]))


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    s = p.add_subparsers(dest="cosa", required=True)
    c = s.add_parser("corri")
    c.add_argument("dir")
    c.add_argument("--piste", default=",".join(map(str, range(1, 17))))
    c.add_argument("--secondi", type=int, default=300)
    c.add_argument("--fps", default="33")
    c.add_argument("--livello", type=int, default=1)
    c.add_argument("--insieme", type=int, default=2, help="quante gare alla volta")
    for n in ("leggi", "punti"):
        s.add_parser(n).add_argument("file", nargs="+")
    a = p.parse_args()
    if a.cosa == "corri":
        numeri = lambda t: [int(x) for x in t.split(",")]
        file = corri(a.dir, numeri(a.piste), a.secondi, numeri(a.fps), a.livello, a.insieme)
        stampa(file)
        punti(file)
    else:
        (stampa if a.cosa == "leggi" else punti)(a.file)


if __name__ == "__main__":
    main()
