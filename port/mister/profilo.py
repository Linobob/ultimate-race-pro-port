#!/usr/bin/env python3
"""Dai campioni di prova.c (esito*.txt) alle funzioni: dove passa il tempo sul processore.
Uso: port/mister/profilo.py ESITO PROGRAMMA [quante]    PROGRAMMA: lo stesso eseguibile, con i simboli (lavoro/mister/urp-prova)"""
import sys, subprocess, bisect, collections
if len(sys.argv) < 3: sys.exit(__doc__)
quante = int(sys.argv[3]) if len(sys.argv) > 3 else 30
simboli = sorted((int(r[0], 16), r[2]) for r in (l.split() for l in subprocess.run(['nm', sys.argv[2]], capture_output=True, text=True).stdout.splitlines())
                 if len(r) == 3 and r[1] in 'tTwW' and not r[2].startswith('$'))
ind = [s[0] for s in simboli]
conta, dentro = collections.Counter(), False
def stampa(titolo):
    tot = sum(conta.values())
    if not tot: return
    print('==', titolo, '-', tot, 'campioni')
    gruppi = collections.Counter()
    for n, c in conta.items(): gruppi['gioco tradotto' if n.startswith('f_') else 'librerie di sistema' if n == '?' else 'codice nostro (Windows finto, Glide, SDL)'] += c
    for g, c in gruppi.most_common(): print('  %5.1f%%  %s' % (100 * c / tot, g))
    print('  --')
    for n, c in conta.most_common(quante): print('  %5.1f%%  %s' % (100 * c / tot, n))
base = 0
titolo = ''
for l in open(sys.argv[1]):
    if l.startswith('==='): stampa(titolo); conta.clear(); titolo = l.strip(' =\n'); dentro = False
    elif l.startswith('base '): base = int(l.split()[1], 16)
    elif l.startswith('campioni'): dentro = True
    elif dentro:
        a, c = l.split(); a = ((int(a, 16) - base) & 0xffffffff) + 8; k = bisect.bisect(ind, a) - 1      # il mezzo del blocco di 16 byte
        ok = 0 <= k and a < ind[-1] + 0x10000
        conta[simboli[k][1] if ok else '?'] += int(c)
stampa(titolo)
