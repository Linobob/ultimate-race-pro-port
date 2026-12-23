#!/usr/bin/env python3
"""Ricognizione di un vecchio gioco Windows a 32 bit, senza eseguirlo: quanto codice c'è, che
cosa chiede a Windows, se il codice si modifica da solo, quali librerie carica a richiesta e
quali metodi DirectX usa. È il primo passo per valutare un port o una ricompilazione.

Uso:
    python3 ricognizione_pe.py GIOCO.EXE
    python3 ricognizione_pe.py GIOCO.EXE --salva-dis gioco.txt       (tiene il disassemblato)
    python3 ricognizione_pe.py GIOCO.EXE --dis gioco.txt --interfacce \\
        --interfaccia "ds:0x590dbc=IDirectInputDevice" --escludi 0x471000-0x475700

Il disassemblato lo produce `objdump` (pacchetto binutils), che deve essere installato; in
alternativa si passa con --dis un file già creato con:
    objdump -d -M intel --no-show-raw-insn GIOCO.EXE > gioco.txt
"""
import argparse
import bisect
import collections
import json
import os
import re
import shutil
import subprocess
import sys
import textwrap

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from pe import PE, ErrorePE, SCRIVIBILE, stampa_info      # noqa: E402
from interfacce_directx import INTERFACCE, nome_metodo    # noqa: E402

RIGA = re.compile(r'^\s*([0-9a-f]+):\s+(\S+)\s*(.*?)\s*$')
REG = r'(e[abcd]x|e[sd]i|ebp)'
MMX = {'movq', 'movd', 'emms', 'paddb', 'paddw', 'paddd', 'psubb', 'psubw', 'psubd', 'pmullw', 'pmulhw',
       'pmaddwd', 'psrlw', 'psrld', 'psrlq', 'psllw', 'pslld', 'psllq', 'psraw', 'psrad', 'punpcklbw',
       'punpcklwd', 'punpckldq', 'punpckhbw', 'punpckhwd', 'punpckhdq', 'packuswb', 'packsswb',
       'packssdw', 'pand', 'pandn', 'por', 'pxor', 'paddusb', 'paddusw', 'psubusb', 'psubusw'}
SCRITTURA = {'mov', 'add', 'sub', 'inc', 'dec', 'xor', 'or', 'and', 'not', 'neg', 'shl', 'shr', 'sar'}
PRIVILEGIATE = {'in', 'out', 'cli', 'sti', 'hlt'}
IDENTIFICATORE = re.compile(r'^[_?A-Za-z][\w@?$]{2,}$')


def leggi_disassemblato(righe, inizio=0, fine=1 << 32):
    """Elenco di (indirizzo, istruzione, operandi) dal testo di objdump (sintassi Intel)."""
    ins = []
    for riga in righe:
        m = RIGA.match(riga)
        if m:
            a = int(m.group(1), 16)
            if inizio <= a < fine:
                ins.append((a, m.group(2), m.group(3)))
    return ins


def disassembla(percorso):
    if not shutil.which('objdump'):
        sys.exit('Non trovo objdump. Installalo (su Linux: sudo apt install binutils) oppure passa con --dis '
                 'un disassemblato già pronto.')
    r = subprocess.run(['objdump', '-d', '-M', 'intel', '--no-show-raw-insn', percorso],
                       capture_output=True, text=True, errors='replace')
    if r.returncode != 0 or not r.stdout:
        sys.exit('objdump non è riuscito a disassemblare %s: %s' % (percorso, r.stderr.strip() or 'nessuna uscita'))
    return r.stdout


def gruppi(valori, distanza):
    """Raggruppa numeri vicini: elenco di (primo, ultimo, quanti)."""
    out = []
    for v in sorted(valori):
        if out and v - out[-1][1] <= distanza:
            out[-1] = (out[-1][0], v, out[-1][2] + 1)
        else:
            out.append((v, v, 1))
    return out


def conteggi(ins):
    """Numeri generali: istruzioni, funzioni chiamate direttamente, tipi di istruzione."""
    c = collections.Counter()
    funzioni = set()
    for a, op, arg in ins:
        if op == 'call':
            m = re.match(r'0x([0-9a-f]+)$', arg)
            if m:
                funzioni.add(int(m.group(1), 16))
            else:
                c['chiamate indirette'] += 1
        elif op == 'jmp' and '*4' in arg:
            c['tabelle di salto'] += 1
        if op.startswith('f') and op != 'fs':
            c['virgola mobile (x87)'] += 1
        elif op in MMX:
            c['MMX'] += 1
        elif op in PRIVILEGIATE:
            c['privilegiate (in/out/cli/sti)'] += 1
        elif op == '(bad)':
            c['non decodificate (dati in mezzo al codice)'] += 1
        elif op in ('pushad', 'popad', 'pusha', 'popa'):
            c['pushad/popad (assembly a mano)'] += 1
        elif op in ('rdtsc', 'cpuid'):
            c[op] += 1
    return len(ins), funzioni, c


def uso_importate(ins, importate):
    """Quante volte il codice cita la casella di ogni funzione importata."""
    uso = collections.Counter()
    for a, op, arg in ins:
        for m in re.finditer(r'0x([0-9a-f]{5,8})', arg):
            v = int(m.group(1), 16)
            if v in importate:
                uso[importate[v]] += 1
    return uso


def scritture_nel_codice(ins, inizio, fine):
    """Istruzioni che scrivono a un indirizzo fisso dentro il codice: (chi scrive, dove, dentro
    un'istruzione?). Se il bersaglio cade in mezzo a un'istruzione il programma sta riscrivendo
    un operando, cioè si modifica da solo."""
    indirizzi = [a for a, _, _ in ins]
    out = []
    for a, op, arg in ins:
        if op not in SCRITTURA:
            continue
        m = re.search(r'(?:ds:|\[)0x([0-9a-f]{5,8})\]?$', arg.split(',')[0].strip())
        if not m:
            continue
        t = int(m.group(1), 16)
        if inizio <= t < fine:
            i = bisect.bisect_right(indirizzi, t) - 1
            out.append((a, t, i >= 0 and indirizzi[i] != t))
    return out


def caricamenti_a_richiesta(ins, pe):
    """Librerie caricate con LoadLibrary e nomi di funzione passati a GetProcAddress."""
    caselle = {v for v, (dll, nome) in pe.importate.items() if nome == 'GetProcAddress'}
    librerie = {}
    funzioni = collections.OrderedDict()
    for a, op, arg in ins:
        for m in re.finditer(r'0x([0-9a-f]{5,8})', arg):
            s = pe.stringa_a(int(m.group(1), 16), 4)
            if s and re.match(r'[\w.\-]+\.(dll|drv|ocx)$', s, re.I):
                librerie.setdefault(s, a)
    statiche = {dll.lower() for dll, _ in pe.importate.values()}
    librerie = {s: a for s, a in librerie.items() if s.lower() not in statiche}
    for i, (a, op, arg) in enumerate(ins):
        if not any('0x%x' % c in arg for c in caselle):
            continue
        for a2, op2, arg2 in ins[i:i + 4000]:           # fino alla fine della funzione
            if op2 == 'int3':
                break
            m = re.match(r'0x([0-9a-f]{5,8})$', arg2) if op2 == 'push' else None
            if m:
                s = pe.stringa_a(int(m.group(1), 16), 3)
                if s and IDENTIFICATORE.match(s) and not s.lower().endswith('.dll'):
                    funzioni.setdefault(s, a2)
    return librerie, funzioni


def chiamate_a_interfacce(ins, escludi=()):
    """Chiamate a metodi di oggetti (COM o classi C++): {sorgente dell'oggetto: {spostamento: [indirizzi]}}.
    Riconosce la forma  mov OGG,<sorgente> ; mov TAB,[OGG] ; call [TAB+n]."""
    per = collections.defaultdict(lambda: collections.defaultdict(list))
    for i, (a, op, arg) in enumerate(ins):
        if op != 'call' or any(lo <= a < hi for lo, hi in escludi):
            continue
        m = re.match(r'DWORD PTR \[' + REG + r'(?:\+0x([0-9a-f]+))?\]$', arg)
        if not m:
            continue
        tab, sposta = m.group(1), int(m.group(2) or '0', 16)
        ogg = sorgente = None
        for a2, op2, arg2 in reversed(ins[max(i - 16, 0):i]):
            if op2 in ('call', 'ret', 'jmp'):
                break
            if ogg is None:
                mm = re.match(tab + r',DWORD PTR \[' + REG + r'\]$', arg2)
                if op2 == 'mov' and mm:
                    ogg = mm.group(1)
            elif op2 == 'mov' and arg2.startswith(ogg + ','):
                sorgente = arg2.split(',', 1)[1].replace('DWORD PTR ', '')
                break
        if ogg is not None:
            per[sorgente or '?'][sposta].append(a)
    return per


def intervallo(testo):
    try:
        lo, hi = testo.split('-')
        return int(lo, 16), int(hi, 16)
    except ValueError:
        raise argparse.ArgumentTypeError('intervallo non valido "%s": scrivi INIZIO-FINE in esadecimale' % testo)


def assegnazione(testo):
    if '=' not in testo:
        raise argparse.ArgumentTypeError('scrivi SORGENTE=INTERFACCIA, per esempio "ds:0x590dbc=IDirectSound"')
    sorgente, nome = testo.rsplit('=', 1)
    if nome not in INTERFACCE:
        raise argparse.ArgumentTypeError('interfaccia sconosciuta "%s"; disponibili: %s' % (nome, ', '.join(INTERFACCE)))
    return sorgente.strip(), nome


def main():
    ap = argparse.ArgumentParser(
        description='Ricognizione di un eseguibile Windows a 32 bit senza eseguirlo: codice, funzioni di '
                    'Windows usate, codice che si modifica da solo, librerie caricate a richiesta, metodi DirectX.')
    ap.add_argument('file', help='eseguibile o DLL da esaminare')
    ap.add_argument('--dis', help='disassemblato già pronto (objdump -d -M intel --no-show-raw-insn)')
    ap.add_argument('--salva-dis', metavar='FILE', help='salva il disassemblato per le volte successive')
    ap.add_argument('--interfacce', action='store_true',
                    help='elenca anche le chiamate a metodi di oggetti, raggruppate per variabile')
    ap.add_argument('--interfaccia', action='append', type=assegnazione, default=[], metavar='SORGENTE=NOME',
                    help='dà un tipo a una sorgente (ripetibile), così i metodi escono con il loro nome')
    ap.add_argument('--escludi', action='append', type=intervallo, default=[], metavar='INIZIO-FINE',
                    help='zona di codice da ignorare nelle interfacce (ripetibile), in esadecimale')
    ap.add_argument('--json', metavar='FILE', help='scrive i risultati anche in un file JSON')
    args = ap.parse_args()

    try:
        pe = PE.apri(args.file)
    except OSError as e:
        sys.exit('Non riesco ad aprire %s: %s' % (args.file, e.strerror))
    except ErrorePE as e:
        sys.exit('%s: %s' % (args.file, e))
    if args.dis:
        try:
            with open(args.dis, errors='replace') as f:
                testo = f.read()
        except OSError as e:
            sys.exit('Non riesco ad aprire %s: %s' % (args.dis, e.strerror))
    else:
        testo = disassembla(args.file)
        if args.salva_dis:
            with open(args.salva_dis, 'w') as f:
                f.write(testo)
    codice = pe.sezioni_di_codice()
    if not codice:
        sys.exit('%s: nessuna sezione di codice' % args.file)
    inizio = min(s.indirizzo for s in codice)
    fine = max(s.indirizzo + s.dimensione for s in codice)
    ins = leggi_disassemblato(testo.split('\n'), inizio, fine)
    if not ins:
        sys.exit('Il disassemblato non contiene istruzioni nella zona del codice (0x%x-0x%x): '
                 'è di un altro file o non è in sintassi Intel?' % (inizio, fine))
    dati = {}

    stampa_info(pe)
    n, funzioni, c = conteggi(ins)
    print('\nCodice: %d istruzioni, %d funzioni chiamate direttamente' % (n, len(funzioni)))
    for nome, quante in c.most_common():
        print('  %-44s %7d  (%.1f%%)' % (nome, quante, 100.0 * quante / n))
    dati['istruzioni'] = n
    dati['funzioni'] = len(funzioni)
    dati['conteggi'] = dict(c)

    uso = uso_importate(ins, pe.importate)
    print('\nFunzioni di Windows usate (riferimenti nel codice):')
    per_dll = collections.defaultdict(list)
    for (dll, nome), quante in uso.items():
        per_dll[dll].append((quante, nome))
    for dll in sorted(per_dll, key=lambda k: -len(per_dll[k])):
        el = sorted(per_dll[dll], reverse=True)
        print('  %s: %d funzioni, %d riferimenti' % (dll, len(el), sum(q for q, _ in el)))
        print('     ' + ', '.join('%s(%d)' % (nm, q) for q, nm in el[:12]) + (' ...' if len(el) > 12 else ''))
    dati['importate'] = {'%s!%s' % k: v for k, v in uso.items()}

    scritture = scritture_nel_codice(ins, inizio, fine)
    dentro = [s for s in scritture if s[2]]
    scrivibile = any(s.permessi & SCRIVIBILE for s in codice)
    print('\nCodice che si modifica da solo:')
    print('  sezione di codice scrivibile: %s' % ('sì' if scrivibile else 'no'))
    print('  scritture a indirizzi fissi dentro il codice: %d, di cui %d in mezzo a un\'istruzione'
          % (len(scritture), len(dentro)))
    for lo, hi, q in gruppi([s[1] for s in dentro], 0x2000):
        print('    zona 0x%x-0x%x: %d operandi riscritti' % (lo, hi, q))
    if scritture and not dentro:
        print('  (nessuna tocca un operando: sono variabili tenute nella sezione del codice)')
    dati['automodifiche'] = [[a, t] for a, t, d in dentro]

    librerie, nomi = caricamenti_a_richiesta(ins, pe)
    print('\nCaricate a richiesta (non compaiono fra le importate):')
    print('  librerie: %s' % (', '.join(sorted(librerie)) or 'nessuna'))
    print('  funzioni cercate per nome: %d' % len(nomi))
    for riga in textwrap.wrap(', '.join(nomi), 100):
        print('     ' + riga)
    dati['librerie_a_richiesta'] = sorted(librerie)
    dati['funzioni_per_nome'] = list(nomi)

    if args.interfacce or args.interfaccia:
        tipi = dict(args.interfaccia)
        per = chiamate_a_interfacce(ins, args.escludi)
        print('\nChiamate a metodi di oggetti, per variabile che contiene l\'oggetto:')
        dati['interfacce'] = {}
        for sorgente in sorted(per, key=lambda k: -sum(len(v) for v in per[k].values())):
            metodi = per[sorgente]
            siti = [a for v in metodi.values() for a in v]
            tipo = tipi.get(sorgente)
            print('  %-20s %3d chiamate  0x%x-0x%x%s' % (sorgente, len(siti), min(siti), max(siti),
                                                       '  ' + tipo if tipo else ''))
            voci = []
            for sposta in sorted(metodi):
                nome = nome_metodo(tipo, sposta) if tipo else '+0x%x' % sposta
                voci.append('%s(%d)' % (nome, len(metodi[sposta])))
            print('     ' + ' '.join(voci))
            dati['interfacce'][sorgente] = {'tipo': tipo, 'metodi': {'0x%x' % k: v for k, v in metodi.items()}}
        print('  Nota: "?" raccoglie gli oggetti di cui non si vede la provenienza; le classi C++ del gioco')
        print('  compaiono qui insieme agli oggetti DirectX (di solito usano solo +0x0 e +0x4).')

    if args.json:
        with open(args.json, 'w') as f:
            json.dump(dati, f, indent=1)
    return 0


if __name__ == '__main__':
    sys.exit(main())
