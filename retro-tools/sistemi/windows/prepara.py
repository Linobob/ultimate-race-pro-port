#!/usr/bin/env python3
"""Prepara il codice di un gioco ricompilato sul computer di chi gioca (modo libreria di winfinto.py).

Un programma costruito con `winfinto.py costruisci --codice-separato` non contiene il codice del gioco:
lo carica all'avvio da una libreria (tradotto.so su Linux, tradotto.dll su Windows) che si fa a
partire dalla copia del gioco di chi gioca. Questo programma fa proprio quella libreria: legge
l'eseguibile del gioco già importato, lo traduce in C (cpu/x86/x86_a_c.py) e lo compila con il
compilatore che si porta dietro (zig), in DATI/codice/.

Di solito non si lancia a mano: lo lancia il programma del gioco, con --prepara (per un launcher
come RecompLauncher) o al primo avvio dopo l'importazione dei dati, e ne legge le righe:
    progress 0.42 Compiling the game code (3/8)
    wrong-input game the game executable is not the expected version

Uso:
    prepara.py --dati DATI --eseguibile DATI/cd/.../GIOCO.EXE
               [--descrittore libreria.json] [--zig ZIG | --compilatore "gcc"] [--intestazioni CARTELLA]

Senza --descrittore, --zig e --intestazioni cerca accanto a sé: libreria.json, zig/zig (zig/zig.exe)
e x86/x86rt.h. Se la libreria c'è già ed è della stessa traduzione (DATI/codice/impronta.txt) non
rifà niente.

Esce con 0 se la libreria è pronta, 2 se la copia del gioco non è quella attesa, 1 per gli altri
errori (con il motivo sull'ultima riga).

Dipendenze: Python 3 e capstone (pip install capstone); un compilatore C (zig, gcc o clang). Per
distribuirlo senza Python si impacchetta con PyInstaller (vedi README, "Modo libreria").
Licenza MIT (retro-tools).
"""
import argparse
import json
import os
import shlex
import shutil
import sys

if getattr(sys, 'frozen', False):           # impacchettato con PyInstaller
    QUI = os.path.dirname(os.path.abspath(sys.executable))
else:
    QUI = os.path.dirname(os.path.abspath(__file__))
    sys.path.insert(0, QUI)
    sys.path.insert(0, os.path.join(QUI, '..', '..', 'cpu', 'x86'))

import winfinto  # noqa: E402


def riga(testo):
    print(testo, flush=True)


try:                                        # il launcher legge l'uscita in UTF-8 (anche su Windows)
    sys.stdout.reconfigure(encoding='utf-8', errors='replace')
except (AttributeError, ValueError):
    pass


def accanto(*nomi):
    return os.path.join(QUI, *nomi)


def trova_zig():
    for nome in ('zig.exe', 'zig'):
        p = accanto('zig', nome)
        if os.path.isfile(p):
            return p
    return shutil.which('zig')


def prepara(dati, eseguibile, descrittore=None, compilatore=None, intestazioni=None):
    descrittore = descrittore or accanto('libreria.json')
    with open(descrittore) as f:
        d = json.load(f)
    codice = os.path.join(dati, 'codice')
    nome = winfinto.NOME_LIBRERIA[d['sistema']]
    libreria = os.path.join(codice, nome)
    segno = os.path.join(codice, 'impronta.txt')
    if os.path.isfile(libreria) and os.path.isfile(segno):
        with open(segno) as f:
            if f.read().strip() == d['impronta']:
                riga('progress 1 Game code already prepared')
                return 0
    if not os.path.isfile(eseguibile):
        riga('wrong-input game the game executable is missing (%s)' % os.path.basename(eseguibile))
        return 2
    if compilatore is None:
        zig = trova_zig()
        if not zig:
            riga('The C compiler (zig) is missing next to the preparation program.')
            return 1
        compilatore = [zig, 'cc']
    if intestazioni is None:
        intestazioni = accanto('x86') if os.path.isfile(accanto('x86', 'x86rt.h')) else None
    os.makedirs(codice, exist_ok=True)
    if os.path.exists(segno):           # tolto prima di cominciare: una preparazione interrotta non sembra finita
        os.remove(segno)
    costruzione = os.path.join(codice, 'costruzione')
    shutil.rmtree(costruzione, ignore_errors=True)
    # zig tiene la sua cache nella casa di chi gioca; qui la mettiamo nei dati. Quella "globale" (la
    # libreria C di zig, compilata la prima volta: su Windows un paio di minuti) resta per le volte dopo;
    # l'altra (gli oggetti del gioco) si cancella con la costruzione.
    os.environ.setdefault('ZIG_GLOBAL_CACHE_DIR', os.path.join(codice, 'cache-zig'))
    os.environ.setdefault('ZIG_LOCAL_CACHE_DIR', os.path.join(costruzione, 'cache-zig'))
    ultimo = [-1]

    def avanza(frazione, testo):
        pc = int(frazione * 100)
        if pc != ultimo[0]:
            ultimo[0] = pc
            riga('progress %.2f %s' % (frazione, testo))
    try:
        winfinto.costruisci_libreria(eseguibile, d, libreria, compilatore, costruzione, dice=lambda t: None,
                                     avanzamento=avanza, intestazioni=intestazioni)
    except winfinto.ErroreCopia as e:
        riga('wrong-input game %s' % e)
        return 2
    except (OSError, winfinto.ErroreWinfinto, ValueError) as e:
        testo = ' '.join(str(e).split())
        riga('Preparing the game code failed. Details: %s' % testo[-600:])
        riga('Please report this to the developers, with the log of this setup step.')
        return 1
    finally:
        shutil.rmtree(costruzione, ignore_errors=True)
    for f in os.listdir(codice):            # zig per Windows lascia anche i simboli di debug (.pdb)
        if f.endswith('.pdb'):
            os.remove(os.path.join(codice, f))
    with open(segno, 'w') as f:
        f.write(d['impronta'] + '\n')
    riga('progress 1 Game code ready')
    return 0


def main():
    ap = argparse.ArgumentParser(description='Prepara il codice di un gioco ricompilato (modo libreria di winfinto.py) '
                                             'dalla copia del gioco di chi gioca: traduce e compila DATI/codice/tradotto.so|dll.')
    ap.add_argument('--dati', required=True, help='la cartella dei dati del gioco (dove sono stati importati)')
    ap.add_argument('--eseguibile', required=True, help="l'eseguibile del gioco importato")
    ap.add_argument('--descrittore', help='libreria.json (se manca: accanto a questo programma)')
    ap.add_argument('--compilatore', help='compilatore C al posto di zig, per esempio "gcc"')
    ap.add_argument('--zig', help='percorso di zig (se manca: zig/ accanto a questo programma, poi nel PATH)')
    ap.add_argument('--intestazioni', help='cartella con x86rt.h (se manca: x86/ accanto a questo programma)')
    a = ap.parse_args()
    compilatore = shlex.split(a.compilatore) if a.compilatore else ([a.zig, 'cc'] if a.zig else None)
    try:
        return prepara(a.dati, a.eseguibile, a.descrittore, compilatore, a.intestazioni)
    except (OSError, ValueError, KeyError) as e:
        riga('Preparing the game code failed: %s' % e)
        return 1


if __name__ == '__main__':
    sys.exit(main())
