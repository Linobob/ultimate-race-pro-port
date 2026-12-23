# A game's page in the browser

*[Italiano](README.it.md)*

Four JavaScript files, with no dependencies, for the page that hosts a program built with `winfinto.py costruisci --web`
(see "In the browser" in the [compatibility layer's README](../README.md)). They are for making a **self-contained** page:
players open it on their phone, choose the files of their CD once, and play with buttons on the screen. The page of
Ultim@te Race Pro is a complete example (`port/web/index.html` in its project). Names in the code are in Italian; each one
is explained here.

| File | What it does |
|---|---|
| `immagini.js` ("images") | Reads the game's files from what the player chooses: a CD image (`.iso`, or `.bin` with or without a `.cue`), a `.zip`, a folder |
| `deposito.js` ("storage") | Keeps the files in the browser (the site's private storage, OPFS), so they are chosen only once |
| `tocco.js` ("touch") | On-screen buttons that press keyboard keys |
| `menu.js` | The program's settings menu, in-game menu, pages (`win_pagina`) and screens (`win_schermata`), in HTML |

## immagini.js

```js
var r = await Immagini.daFile(input.files);   // the Files chosen with <input type="file" multiple>
// r.tipo (kind): 'iso' | 'bin' | 'zip' | 'cartella' (folder)
// r.voci (entries): [{ percorso (path): 'GAME/BIN/DATA.BIN', dimensione (size), blob }]   (or pezzi instead of blob)
// r.audio: the CD's audio tracks, only with the .cue: [{ traccia (track): 2, percorso: '02.wav', dimensione, blob }]
var exe = Immagini.trova(r.voci, 'Game.exe');          // find: ignores case and folders
var hash = await Immagini.sha1(await Immagini.tutto(exe));   // tutto: the whole file
```

- ISO 9660, with the long Joliet names when there are any (otherwise the short names, without `;1`).
- BIN with raw 2352-byte sectors, mode 1 and mode 2; without a `.cue` only the data track is read.
- With the `.cue` (chosen together with its `.bin` files) the audio tracks become WAV files (`02.wav`...), in the form that
  `--cd-audio` expects.
- Zip files stored or compressed with deflate (needs `DecompressionStream`: Chrome 103, Firefox 113); no zip64.
- It copies nothing: an entry has a `blob` (a slice of the chosen file) or `pezzi` ("pieces"), a function that gives an async
  generator of `Uint8Array` (for raw BINs and compressed zips).
- `Immagini.sha1` uses `crypto.subtle` where it exists, and its own version on http pages.

## deposito.js

```js
var d = await Deposito.apri('name-of-the-game');                      // open
await d.importa(voci, function (done, total, path) { ... });          // entries as above
var list = await d.elenco();              // [{ percorso, dimensione }], empty if there is nothing
var b = await d.blob('bin/data.bin');     // ignores case; null if missing
await d.svuota();                         // empty it
```

- `d.persistente` says whether the files stay between visits. That needs a secure page (https or localhost); otherwise they
  stay in memory while the page is open.
- An interrupted import doesn't leave a half-filled storage: the list is written only at the end.
- It asks the browser not to delete the data (`navigator.storage.persist`).

To give the files to the program without loading them all into memory, the page defines `Module.webFile` (files on demand,
see the compatibility layer's README): when the program looks for a file, the page takes it from the storage and writes it to
`Module.FS`.

## tocco.js

```js
Tocco.crea({ quando: '3d', pulsanti: [
  { nome: 'left',  testo: '&#9664;', tasti: ['ArrowLeft'],  gruppo: 'steering', dove: { left: 3,  bottom: 4, w: 19, h: 26 } },
  { nome: 'right', testo: '&#9654;', tasti: ['ArrowRight'], gruppo: 'steering', dove: { left: 24, bottom: 4, w: 19, h: 26 } },
  { nome: 'gas',   testo: 'GAS',     tasti: ['ShiftLeft'],  dove: { right: 3, bottom: 4, w: 19, h: 36 } }
] });
```

`pulsanti` are the buttons; for each one `nome` is its name and `testo` its label.

- `tasti` (keys): the key codes (`KeyboardEvent.code`) held down while the button is pressed. Besides arrows, letters,
  digits and F1–F12, the numeric keypad works too (`Numpad0`–`Numpad9`): SDL recognizes those from `keyCode` 96–105, which
  helps with games that use the keypad as a joystick.
- `dove` (where): position and size, in hundredths of the short side of the part of the screen that is really visible (not
  `vmin`, which on iPhone would count the part under the browser's bars too), clear of the notch and rounded corners
  (`safe-area-inset`; the page needs `viewport-fit=cover`).
- `gruppo` (group): a finger can slide from one button to another of the same group.
- `quando` (when; for all of them, in `crea`, or for one button): `'3d'` shows it only while the program draws in 3D
  (`Module.onWeb3d`), `'2d'` only when it doesn't, `'sempre'` always.
- `nascosto: true` (hidden): the button doesn't show until the page calls `vedi(nome, true)` on the object returned by
  `Tocco.crea` (for example F1 and F2 only after Esc).
- `premuto: function (nome)` (pressed): called at every press.
- Even a very short tap keeps the key down for 120 ms: games read the keys once per frame and would miss it otherwise.
- `mostra` (show): `'auto'` (default), `'si'` (always) or `'no'` (never); `t.modo(...)` changes it at any time, for example
  from a menu item. `'auto'` shows the buttons on devices whose main pointer is a finger (`pointer: coarse`) and, on the
  others, from the first real touch of the screen. `navigator.maxTouchPoints` isn't enough, because many PCs report it even
  without a touch screen (the buttons used to appear on desktops). `?tocco=1` and `?tocco=0` in the address win over
  everything.
- `crea` always returns the object `{ radice, rilascia, vedi, modo, attivi }` (root, release, show, mode, active), even
  when the buttons aren't showing yet.
- Several fingers work at once. Keys are released if the page goes to the background.

## menu.js

```js
var menu = Menu.crea({
  vociPagina: [{ chiave: 'tocco', etichetta: 'On-screen buttons', valori: ['auto', 'si', 'no'],
                 nomi: ['automatic', 'always', 'never'], valore: 'auto', cambia: function (v) { keys.modo(v); } }],
  prima: function () { /* the menu opens: for example, hide the on-screen buttons */ },
  dopo: function () { /* it closes */ }
});
menu.apri();      // from a button on the page: the in-game menu
```

- If the program has a theme (`win_menu_tema`), each item arrives with its `gruppo` (group) and the data has a `tema` (theme:
  `#rrggbb` colors, `scacchi` for a checkered strip, `sfondo` for a background image in the program's memory, `scritta` for the
  title). The menu uses those colors and that background. If there is more than one group, groups go on the left and the
  items of the chosen group on the right (one above the other below 560 pixels of width), like the PC's grouped menu. Focus
  starts on the first group; Enter, right, A or a tap go into the items; Esc or B go back to the groups, and from the groups
  they leave the menu. `vociPagina` (the page's own items) become one more group, `titoloPagina`.
- `dati.azioni` (actions: group, label, help): the program's actions (`win_aggiungi_azione`), a row with › at the end of the
  group. When one is chosen the menu closes with 100 + its number. `dati.riapri` (reopen: an action's number, or -1) opens the
  menu already inside that group, on that row.
- `Module.webSchermata(dati)`: one of the program's screens (`win_schermata`), with bars (large buttons), choices with
  ‹ value › (with a bar, a padlock 🔓/🔒, or a text field), a picture on the right, a table, and buttons at the bottom. Every
  change goes to the program (`_web_schermata_valore`, `_testo`, `_conferma`), which does its own sums; then the page reads
  the state again and redraws the screen. With `tasto` (key) it waits for a key (and passes its Windows code, from
  `KeyboardEvent.code`) and shows a "Back" button. It returns what the SDL screen returns: the bar, `n_barre` + the button, or
  `indietro` (back). `HEAPU8` has to be among the exported methods (`winfinto.py --web` adds it).
- On a short screen (a phone held sideways, below 500 pixels) rows and buttons get tighter.
- With the mouse, a row is selected by passing over it, but only when the mouse moves: a row redrawn under a still pointer
  doesn't take the selection.
- It defines `Module.webMenu` and `Module.webPagina`: the compatibility layer uses them instead of the menu and pages drawn
  with OpenGL (see "In the browser" in its README). The page passes `--menu` and `--impostazioni FILE` to the program as on the
  PC; keep that file in a folder saved in the browser (IDBFS).
- Each item is a row with `‹` and `›` (a tap on the value goes forward); its name shows the explanation. The buttons are
  always at the bottom of the window, even on a phone held sideways.
- `vociPagina`: items that concern only the page, at the end of the menu under `titoloPagina`; the page keeps the value
  (`cambia(v)`, "change").
- Keyboard: arrows, Enter, Esc (resumes during the game; on a page it chooses the last button), Tab resumes. Gamepad (Gamepad
  API): D-pad or stick, A, B, Start. Keys used in the menu don't reach the program.
- Pages (`win_pagina`): rows with columns separated by tabs, `*` for a highlighted row, `#` for a header; a row without columns
  doesn't widen the others.

## Tests

`immagini.js` and `deposito.js` are tested with Node (zip, CUE, hash, and ISO and BIN with `pycdlib`). The tests are in the
author's tools repository, not in this one.
