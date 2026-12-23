#!/usr/bin/env python3
"""Crea un font bitmap (formato testo di font.py) da un font TrueType/OpenType.

Tool "da laboratorio": richiede Pillow (pip install pillow). Il font che produce invece
si usa con font.py, che ha bisogno solo di Python standard.

Ogni carattere viene disegnato senza antialias (pixel accesi o spenti) alla dimensione
indicata; il risultato si può poi ritoccare a mano nel file di testo.

Esempio:
  python3 crea_da_ttf.py /usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf 11 \\
          dejavu-sans-bold-11.txt --nome "DejaVu Sans Bold 11" --licenza "vedi LICENZE.md"
"""
import argparse
import sys

INSIEMI = {
    'ascii': [chr(c) for c in range(0x20, 0x7f)],
    'latin1': [chr(c) for c in range(0xa0, 0x100)],
    'latin2': [chr(c) for c in range(0x100, 0x180)],          # Latin Extended-A
    'greco': [chr(c) for c in range(0x384, 0x3cf)],
    'cirillico': [chr(c) for c in range(0x400, 0x460)],
    'tipografici': list('‘’‚“”„…–—•€™'),
}


def crea(percorso_ttf, dimensione, insiemi, nome, licenza):
    try:
        from PIL import Image, ImageDraw, ImageFont
    except ImportError:
        sys.exit('ERRORE: serve Pillow (pip install pillow) per leggere i font TrueType.')
    f = ImageFont.truetype(percorso_ttf, dimensione)
    asc, desc = f.getmetrics()
    altezza = asc + desc
    caratteri = []
    for ins in insiemi:
        caratteri += INSIEMI[ins]
    righe = ['# font bitmap per font.py',
             'nome %s' % nome,
             'licenza %s' % licenza,
             'altezza %d' % altezza,
             'linea_base %d' % asc,
             '']
    n = 0
    for ch in caratteri:
        if ch != ' ' and not f.getmask(ch).getbbox():
            continue                                    # il font non ha questo carattere
        avanz = int(round(f.getlength(ch)))
        im = Image.new('1', (avanz + 8, altezza + 4), 0)
        d = ImageDraw.Draw(im)
        d.fontmode = '1'
        d.text((2, 2), ch, font=f, fill=1)
        px = im.load()
        # colonne con pixel accesi (il disegno puo' uscire un po' dall'avanzamento)
        col = [x for x in range(im.width) if any(px[x, y] for y in range(im.height))]
        sx = min(col + [2])
        ex = max(col + [1 + avanz]) + 1
        sinistra = sx - 2                                 # spostamento del disegno rispetto alla penna
        righe.append('glifo U+%04X %s avanzamento %d sinistra %d' % (ord(ch), ch if ch.isprintable() and ch != ' ' else '-', avanz, sinistra))
        for y in range(2, 2 + altezza):
            righe.append(''.join('#' if px[x, y] else '.' for x in range(sx, ex)))
        righe.append('')
        n += 1
    return '\n'.join(righe), n, altezza


def main():
    ap = argparse.ArgumentParser(description='Crea un font bitmap (formato testo) da un font TrueType. Richiede Pillow.')
    ap.add_argument('ttf', help='file .ttf o .otf')
    ap.add_argument('dimensione', type=int, help='dimensione in pixel (es. 11)')
    ap.add_argument('uscita', help='file di testo da scrivere')
    ap.add_argument('--insiemi', default='ascii,latin1,latin2,tipografici',
                    help='gruppi di caratteri, separati da virgola: %s (predefinito: ascii,latin1,latin2,tipografici)'
                    % ', '.join(INSIEMI))
    ap.add_argument('--nome', default='', help='nome del font da scrivere nel file')
    ap.add_argument('--licenza', default='', help='licenza del font originale (una riga)')
    a = ap.parse_args()
    ins = [x.strip() for x in a.insiemi.split(',') if x.strip()]
    for x in ins:
        if x not in INSIEMI:
            ap.error('insieme sconosciuto: %s' % x)
    testo, n, h = crea(a.ttf, a.dimensione, ins, a.nome or a.ttf, a.licenza)
    with open(a.uscita, 'w', encoding='utf-8') as f:
        f.write(testo)
    print('%s: %d caratteri, altezza %d pixel' % (a.uscita, n, h))


if __name__ == '__main__':
    main()
