#!/usr/bin/env python3
"""Converte un font bitmap in formato testo (vedi font.py) in un file .h da includere in un programma C.

Serve ai port e ai programmi in C che devono scrivere del testo senza dipendere da altre librerie
(menu, messaggi, sottotitoli). Solo Python standard.

Uso:
  python3 font_a_c.py FONT.txt USCITA.h [--nome font_menu] [--insiemi ascii,latin1]

Il file creato definisce una variabile `static const FontC NOME` con:
  altezza, linea_base       righe di ogni glifo e riga della linea di base
  n, glifi                  i glifi in ordine di codice Unicode (per la ricerca binaria); ognuno ha
                            codice, avanzamento, sinistra, larghezza e l'indice della sua prima riga
  righe                     una parola a 32 bit per riga di glifo: il bit 31 è il punto più a sinistra

Il tipo FontC è definito nello stesso file (una volta sola, anche includendo più font).
Glifi più larghi di 32 punti non sono ammessi.
"""
import argparse
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from font import Font

INSIEMI = {
    'ascii': [(0x20, 0x7E)],
    'latin1': [(0xA0, 0xFF)],
    'latin2': [(0x100, 0x17F)],
    'greco': [(0x370, 0x3FF)],
    'cirillico': [(0x400, 0x4FF)],
    'tipografici': [(0x2000, 0x206F), (0x20A0, 0x20CF), (0x2100, 0x214F)],
}

TIPO = """#ifndef FONT_C_DEFINITO
#define FONT_C_DEFINITO
#include <stdint.h>
typedef struct { uint32_t codice; int8_t avanzamento, sinistra; uint8_t larghezza; uint16_t prima_riga; } FontCGlifo;
typedef struct { int altezza, linea_base, n; const FontCGlifo *glifi; const uint32_t *righe; } FontC;
#endif
"""


def converti(font, nome, insiemi=None, origine=''):
    """Restituisce il testo del file .h. insiemi: elenco di nomi di INSIEMI, o None per tutti i glifi."""
    if insiemi is None:
        codici = sorted(font.glifi)
    else:
        zone = [z for i in insiemi for z in INSIEMI[i]]
        codici = sorted(c for c in font.glifi if any(a <= c <= b for a, b in zone))
    if not codici:
        raise ValueError('nessun glifo da convertire')
    righe, glifi = [], []
    for c in codici:
        g = font.glifi[c]
        if g.larghezza > 32:
            raise ValueError('glifo U+%04X largo %d punti: il massimo è 32' % (c, g.larghezza))
        if len(righe) > 0xFFFF:
            raise ValueError('troppi glifi: scegliere meno insiemi con --insiemi')
        glifi.append('    { 0x%04X, %d, %d, %d, %d },' % (c, g.avanz, g.sinistra, g.larghezza, len(righe)))
        for r in g.righe:
            v = 0
            for x, p in enumerate(r):
                if p == '#':
                    v |= 1 << (31 - x)
            righe.append(v)
    t = ['/* Font "%s" in C: generato da font_a_c.py%s, non modificare a mano.' % (font.nome, ' da ' + origine if origine else '')]
    if font.licenza:
        t.append(' * Licenza: %s' % font.licenza)
    t.append(' * %d glifi, altezza %d, linea di base %d. */' % (len(codici), font.altezza, font.linea_base))
    t.append(TIPO)
    t.append('static const uint32_t %s_righe[] = {' % nome)
    for i in range(0, len(righe), 8):
        t.append('    ' + ' '.join('0x%08X,' % v for v in righe[i:i + 8]))
    t.append('};')
    t.append('static const FontCGlifo %s_glifi[] = {' % nome)
    t.extend(glifi)
    t.append('};')
    t.append('static const FontC %s = { %d, %d, %d, %s_glifi, %s_righe };' % (nome, font.altezza, font.linea_base, len(codici), nome, nome))
    return '\n'.join(t) + '\n'


def main():
    ap = argparse.ArgumentParser(description='Converte un font bitmap in formato testo in un file .h per il C. Solo Python standard.')
    ap.add_argument('font', help='font in formato testo (vedi font.py)')
    ap.add_argument('uscita', help='file .h da scrivere')
    ap.add_argument('--nome', default='font_c', help='nome della variabile C (predefinito: font_c)')
    ap.add_argument('--insiemi', help='gruppi di caratteri da tenere, separati da virgola: %s (predefinito: tutti quelli del font)' % ', '.join(INSIEMI))
    a = ap.parse_args()
    if not a.nome.isidentifier():
        sys.exit('errore: --nome deve essere un nome valido in C, non "%s"' % a.nome)
    insiemi = None
    if a.insiemi:
        insiemi = [i.strip() for i in a.insiemi.split(',')]
        for i in insiemi:
            if i not in INSIEMI:
                sys.exit('errore: insieme sconosciuto "%s" (disponibili: %s)' % (i, ', '.join(INSIEMI)))
    try:
        font = Font(a.font)
        testo = converti(font, a.nome, insiemi, os.path.basename(a.font))
    except (OSError, ValueError) as e:
        sys.exit('errore: %s' % e)
    with open(a.uscita, 'w', encoding='utf-8') as f:
        f.write(testo)
    print('%s: scritto (%d glifi)' % (a.uscita, testo.count('\n    { 0x')))


if __name__ == '__main__':
    main()
