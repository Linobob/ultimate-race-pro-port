# font: bitmap fonts

*[Italiano](README.it.md)*

**Status:** ready. DejaVu Sans Bold at 11 pixels, with ASCII, Latin-1, Latin-2 and typographic signs (329 characters).
The settings menu of the Windows compatibility layer uses it ([`sistemi/windows/`](../sistemi/windows/)).

The fonts are **text files**: you can read them and touch them up in any editor, and git shows exactly which pixel
changed. The tools that use them need only standard Python; only making a font from a TrueType file needs Pillow.
Commands, options and the words in the file format are in Italian, explained here.

## Format

```
nome DejaVu Sans Bold 11 (bitmap)
licenza ...
altezza 14            rows in each glyph
linea_base 11         row of the baseline, counting from the top

glifo U+00E8 è avanzamento 7 sinistra 0
.......
.##....
...#...
.......
.####..
##..##.
...
```

`nome` is the name, `licenza` the license, `altezza` the height, `linea_base` the baseline. The `glifo` (glyph) line is
followed by exactly `altezza` rows: `#` = pixel on, `.` = off.
- `avanzamento` (advance): how many pixels the pen moves after the character (the tools then add the spacing, usually
  1 pixel);
- `sinistra` (left): how far the drawing is shifted from the pen (it can be -1, for example in "j").

The drawing can be wider than the advance (letters that stick out).

## font.py: using a font

```
python3 font.py info FONT
python3 font.py anteprima FONT "Sample text" sample.png [--scala 3] [--bordo]
python3 font.py mancanti FONT TEXT_FILE
```

| Command | What it does |
|---|---|
| `info` | name, height, baseline, number of characters, license |
| `anteprima` (preview) | draws the text to a PNG (enlarged `--scala` times; `--bordo` adds a black outline) |
| `mancanti` (missing) | lists the characters of a text file (UTF-8) that the font doesn't have |

Example: `python3 font.py mancanti dejavu-sans-bold-11.txt text.txt`

From Python:

```python
from font import Font
F = Font('dejavu-sans-bold-11.txt')
F.larghezza('Déjà vu')              # width in pixels (spacing 1)
F.a_capo(text, 270)                 # lines that fit in 270 pixels
F.carattere('ŵ')                    # glyph, or the letter without the accent, or '?'
```

Characters that the font doesn't have are replaced by the same letter without the accent, if there is one, otherwise by `?`.

## crea_da_ttf.py: making a font from a TrueType file (needs Pillow)

```
python3 crea_da_ttf.py FILE.ttf SIZE OUTPUT.txt [--insiemi ascii,latin1,latin2,tipografici]
                       [--nome "..."] [--licenza "..."]
```

Draws every character at the given size without antialiasing. The sets for `--insiemi` are `ascii`, `latin1`, `latin2`,
`greco` (Greek), `cirillico` (Cyrillic) and `tipografici` (typographic signs). `--nome` and `--licenza` set the name and the
license text. You can touch up the result by hand.

The font in this repository was made like this:

```
python3 crea_da_ttf.py /usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf 11 dejavu-sans-bold-11.txt \
        --nome "DejaVu Sans Bold 11 (bitmap)" --licenza "derivato da DejaVu Sans Bold: ..."
```

Mind the license of the font you start from: it goes in [`LICENZE.md`](LICENZE.md).

## Design choices

- 11 pixels (14-pixel lines) with a 1-pixel black outline: readable on a 320×240 screen, even on a TV and on light
  backgrounds. 10 pixels was tried too: more compact, but harder to read.
- Variable width: a 270-pixel line holds about 40-45 characters (the 3DO's system font, fixed-width and uppercase only,
  held 29).
