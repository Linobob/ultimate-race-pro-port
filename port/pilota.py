#!/usr/bin/env python3
"""Pilota per le prove: registra il percorso degli avversari in una gara contro il computer e poi lo fa seguire
al giocatore, per arrivare in un punto della pista senza guidare a mano (nota 48). Solo Linux, col gioco
(lavoro/avvio) in esecuzione su uno schermo dove xdotool manda i tasti (DISPLAY, se manca :77).

Uso:  port/pilota.py registra FILE SECONDI          in Play Vs CPU, dal via: le posizioni di tutte le auto, 20 al secondo
      port/pilota.py guida FILE SECONDI [SEGNO [AUTO]]   in gara, col tasto dell'acceleratore tenuto premuto da chi lancia:
                                                    segue con le frecce il percorso dell'auto AUTO (righe pari; 14 parte
                                                    davanti), SEGNO 1 o -1 se sterza al contrario

Legge /proc/PID/mem: tabella delle auto a 0x7b8140 (posizione a +0x3f, tre float), giocatore nell'oggetto della
fisica [0x837320] (posizione +0x5fc e velocita' +0x614, tre double). Non rimedia a un'uscita di pista.
"""
import sys, struct, subprocess, time, json, math, os
os.environ.setdefault('DISPLAY', ':77')
if len(sys.argv) < 4 or sys.argv[1] not in ('registra', 'guida'):
    sys.exit(__doc__)
pid = int(subprocess.run(['pgrep', '-f', 'lavoro/avvio'], capture_output=True, text=True).stdout.split()[0])
mem = open('/proc/%d/mem' % pid, 'rb', buffering=0)
def rd(a, n): mem.seek(a); return mem.read(n)
def u32(a): return struct.unpack('<I', rd(a, 4))[0]
def f3(a): return struct.unpack('<3f', rd(a, 12))
ENTITA, PASSO, N = 0x7b8140, 0x11e, 0x7c1860
def tasto(az, k): subprocess.run(['xdotool', az, k])
modo, file, secondi = sys.argv[1], sys.argv[2], float(sys.argv[3])
if modo == 'registra':
    righe = []; t0 = time.time()
    while time.time() - t0 < secondi:
        n = u32(N)
        righe.append([f3(ENTITA + i * PASSO + 0x3f) for i in range(min(n, 16))])
        time.sleep(0.05)
    json.dump(righe, open(file, 'w'))
    for i in range(len(righe[0])):
        a, b = righe[0][i], righe[-1][i]
        print(i, [round(x, 1) for x in a], [round(x, 1) for x in b])
else:
    segno = float(sys.argv[4]) if len(sys.argv) > 4 else 1
    quale = int(sys.argv[5]) if len(sys.argv) > 5 else 0
    righe = json.load(open(file))
    perc = [r[quale] for r in righe if len(r) > quale]
    # asse verticale: quello che cambia meno
    var = [max(p[k] for p in perc) - min(p[k] for p in perc) for k in range(3)]
    su = var.index(min(var)); a, b = [k for k in range(3) if k != su]
    pts = [(p[a], p[b]) for p in perc]
    # toglie i punti fermi all'inizio
    pp = [pts[0]]
    for p in pts[1:]:
        if math.hypot(p[0] - pp[-1][0], p[1] - pp[-1][1]) > 0.5: pp.append(p)
    pts = pp
    print('assi', a, b, 'punti', len(pts), 'da', pts[0], 'a', pts[-1], flush=True)
    giu = None; t0 = time.time(); i0 = 0; ultimo = 0
    while time.time() - t0 < secondi:
        o = u32(0x837320)
        P = struct.unpack('<3d', rd(o + 0x5fc, 24)); V = struct.unpack('<3d', rd(o + 0x614, 24))
        p = (P[a], P[b]); v = (V[a], V[b]); vel = math.hypot(*v)
        # il punto più vicino, cercando in avanti
        j = min(range(i0, min(len(pts), i0 + 80)), key=lambda k: math.hypot(pts[k][0] - p[0], pts[k][1] - p[1]))
        i0 = j
        d = 0; k = j
        avanti = max(12.0, vel * 0.9)
        while k + 1 < len(pts) and d < avanti:
            d += math.hypot(pts[k + 1][0] - pts[k][0], pts[k + 1][1] - pts[k][1]); k += 1
        t = (pts[k][0] - p[0], pts[k][1] - p[1])
        err = 0
        if vel > 1:
            err = segno * math.atan2(v[0] * t[1] - v[1] * t[0], v[0] * t[0] + v[1] * t[1])
        vuole = 'Left' if err > 0.06 else 'Right' if err < -0.06 else None
        if vuole != giu:
            if giu: tasto('keyup', giu)
            if vuole: tasto('keydown', vuole)
            giu = vuole
        if time.time() - ultimo > 0.5:
            ultimo = time.time()
            print('%.1f p=(%.0f,%.0f) vel=%.1f j=%d/%d dist=%.1f err=%.2f %s' % (time.time() - t0, p[0], p[1], vel, j, len(pts),
                  math.hypot(pts[j][0] - p[0], pts[j][1] - p[1]), err, giu), flush=True)
        if j >= len(pts) - 3: break
        time.sleep(0.03)
    if giu: tasto('keyup', giu)
