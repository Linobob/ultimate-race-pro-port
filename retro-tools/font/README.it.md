# font — font bitmap

*[English](README.md)*

**Stato:** pronto. Font DejaVu Sans Bold 11 pixel con ASCII, Latin-1, Latin-2 e segni tipografici
(329 caratteri). Usato dalla routine di testo del 3DO.

I font sono **file di testo**: si leggono e si ritoccano a mano con un editor qualsiasi, e su git si
vede esattamente quale pixel è cambiato. Gli strumenti per usarli richiedono solo Python standard;
solo la creazione da un font TrueType richiede Pillow.

## Formato

```
nome DejaVu Sans Bold 11 (bitmap)
licenza ...
altezza 14            righe di ogni glifo
linea_base 11         riga della linea di base, contando dall'alto

glifo U+00E8 è avanzamento 7 sinistra 0
.......
.##....
...#...
.......
.####..
##..##.
...
```

Dopo la riga `glifo` vengono esattamente `altezza` righe: `#` = pixel acceso, `.` = spento.
- `avanzamento`: di quanti pixel si sposta la penna dopo il carattere (gli strumenti aggiungono poi
  la spaziatura, di solito 1 pixel);
- `sinistra`: di quanto il disegno è spostato rispetto alla penna (può essere -1, per esempio nella "j").

Il disegno può essere più largo dell'avanzamento (lettere che "sporgono").

## font.py — usare un font

```
python3 font.py info FONT
python3 font.py anteprima FONT "Testo di prova" prova.png [--scala 3] [--bordo]
python3 font.py mancanti FONT FILE_DI_TESTO
```

| Comando | Cosa fa |
|---|---|
| `info` | nome, altezza, linea di base, numero di caratteri, licenza |
| `anteprima` | disegna il testo in un PNG (ingrandito `--scala` volte; `--bordo` aggiunge il contorno nero) |
| `mancanti` | elenca i caratteri di un file di testo (UTF-8) che il font non ha |

Esempio: `python3 font.py mancanti dejavu-sans-bold-11.txt ../../nighttrap/lingue/de/disco1.json`

Da Python:

```python
from font import Font
F = Font('dejavu-sans-bold-11.txt')
F.larghezza('Già fatto')            # pixel (spaziatura 1)
F.a_capo(testo, 270)                # righe che stanno in 270 pixel
F.carattere('ŵ')                    # glifo, o la lettera senza accento, o '?'
```

I caratteri che il font non ha vengono sostituiti dalla stessa lettera senza accento (se c'è),
altrimenti da `?`.

## crea_da_ttf.py — creare un font da un TrueType (richiede Pillow)

```
python3 crea_da_ttf.py FILE.ttf DIMENSIONE USCITA.txt [--insiemi ascii,latin1,latin2,tipografici]
                       [--nome "..."] [--licenza "..."]
```

Disegna ogni carattere alla dimensione indicata senza antialias. Insiemi disponibili: `ascii`, `latin1`,
`latin2`, `greco`, `cirillico`, `tipografici`. Il font creato si può ritoccare a mano.

Il font del repository è stato creato così:

```
python3 crea_da_ttf.py /usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf 11 dejavu-sans-bold-11.txt \
        --nome "DejaVu Sans Bold 11 (bitmap)" --licenza "derivato da DejaVu Sans Bold: ..."
```

Attenzione alla licenza del font di partenza: va scritta in [`LICENZE.md`](LICENZE.md).

## Scelte

- 11 pixel (righe da 14) con bordo nero di 1 pixel: su uno schermo 320×240 è leggibile anche sul
  televisore e su sfondi chiari. Provato a 10 pixel: più compatto ma meno leggibile.
- Larghezza variabile: in una riga di 270 pixel stanno circa 40-45 caratteri (il font di sistema del 3DO,
  a larghezza fissa e solo maiuscolo, ne faceva 29).

## font_a_c.py — usare un font da un programma C

```
python3 font_a_c.py FONT.txt USCITA.h [--nome font_c] [--insiemi ascii,latin1]
```

Scrive un file `.h` con il font pronto da includere in un programma C, senza altre librerie: serve a menu
e messaggi dei port (lo usa [`port/menu`](../port/menu/)). Solo Python standard.

| Opzione | Significato |
|---|---|
| `--nome` | nome della variabile C (predefinito `font_c`) |
| `--insiemi` | gruppi di caratteri da tenere (`ascii`, `latin1`, `latin2`, `greco`, `cirillico`, `tipografici`); senza, tutti quelli del font |

Il file definisce `static const FontC NOME`:

| Campo | Contenuto |
|---|---|
| `altezza`, `linea_base` | come nel font di testo |
| `n`, `glifi` | i glifi in ordine di codice Unicode (per la ricerca binaria): `codice`, `avanzamento`, `sinistra`, `larghezza`, `prima_riga` |
| `righe` | una parola a 32 bit per riga di glifo; il bit 31 è il punto più a sinistra |

Esempio, il font del menu: `python3 font_a_c.py dejavu-sans-bold-11.txt ../port/menu/font_menu.h --nome font_menu --insiemi ascii,latin1`

Limite: glifi larghi al massimo 32 punti.
