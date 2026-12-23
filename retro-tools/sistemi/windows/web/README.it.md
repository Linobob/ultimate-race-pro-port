# La pagina di un gioco nel browser

*[English](README.md)*

Quattro file JavaScript, senza dipendenze, per la pagina che ospita un programma costruito con
`winfinto.py costruisci --web` (vedi il [README del Windows finto](../README.it.md), "Nel browser").
Servono a fare una pagina **indipendente**: chi gioca la apre dal telefono, sceglie una volta i
file del suo CD e gioca con i tasti sullo schermo. Un esempio completo è la pagina di Ultim@te
Race Pro (`port/web/index.html` del suo progetto).

| File | Cosa fa |
|---|---|
| `immagini.js` | Legge i file del gioco da quello che viene scelto: immagine del CD (`.iso`, oppure `.bin` con o senza `.cue`), `.zip`, cartella |
| `deposito.js` | Tiene i file nel browser (memoria privata del sito, OPFS), così si scelgono una volta sola |
| `tocco.js` | Tasti sullo schermo che premono i tasti della tastiera |
| `menu.js` | Il menu delle impostazioni, quello durante il gioco, le pagine (`win_pagina`) e le schermate (`win_schermata`) del programma in HTML |

## immagini.js

```js
var r = await Immagini.daFile(input.files);   // i File scelti da <input type="file" multiple>
// r.tipo: 'iso' | 'bin' | 'zip' | 'cartella'
// r.voci: [{ percorso: 'GIOCO/BIN/DATA.BIN', dimensione, blob }]   (oppure pezzi al posto di blob)
// r.audio: tracce audio del CD, solo con il .cue: [{ traccia: 2, percorso: '02.wav', dimensione, blob }]
var exe = Immagini.trova(r.voci, 'Gioco.exe');          // senza badare a maiuscole e cartelle
var impronta = await Immagini.sha1(await Immagini.tutto(exe));
```

- ISO 9660, con i nomi lunghi Joliet quando ci sono (altrimenti i nomi corti, senza `;1`).
- BIN a settori grezzi da 2352 byte, modo 1 e modo 2; senza `.cue` si legge solo la traccia dei dati.
- Con il `.cue` (scelto insieme ai suoi `.bin`) le tracce audio diventano file WAV (`02.wav`...),
  nella forma che vuole `--cd-audio`.
- Zip senza compressione o con deflate (serve `DecompressionStream`: Chrome 103, Firefox 113); niente zip64.
- Non copia niente: una voce ha `blob` (un pezzo del file scelto) oppure `pezzi`, una funzione che dà
  un generatore asincrono di `Uint8Array` (per i BIN grezzi e gli zip compressi).
- `Immagini.sha1` usa `crypto.subtle` dove c'è e una versione propria nelle pagine http.

## deposito.js

```js
var d = await Deposito.apri('nome-del-gioco');
await d.importa(voci, function (fatti, totale, percorso) { ... });   // voci come sopra
var elenco = await d.elenco();            // [{ percorso, dimensione }], vuoto se non c'è niente
var b = await d.blob('bin/data.bin');     // senza badare alle maiuscole; null se manca
await d.svuota();
```

- `d.persistente` dice se i file restano fra una visita e l'altra. Serve una pagina sicura (https o
  localhost); altrimenti restano in memoria finché la pagina è aperta.
- Un'importazione interrotta non lascia un deposito a metà: l'elenco si scrive solo alla fine.
- Il deposito chiede al browser di non cancellare i dati (`navigator.storage.persist`).

Per darli al programma senza caricarli tutti in memoria, la pagina definisce `Module.webFile`
(file a richiesta, vedi il README del Windows finto): quando il programma cerca un file, la pagina lo
prende dal deposito e lo scrive in `Module.FS`.

## tocco.js

```js
Tocco.crea({ quando: '3d', pulsanti: [
  { nome: 'sinistra', testo: '&#9664;', tasti: ['ArrowLeft'],  gruppo: 'sterzo', dove: { left: 3,  bottom: 4, w: 19, h: 26 } },
  { nome: 'destra',   testo: '&#9654;', tasti: ['ArrowRight'], gruppo: 'sterzo', dove: { left: 24, bottom: 4, w: 19, h: 26 } },
  { nome: 'gas',      testo: 'GAS',     tasti: ['ShiftLeft'],  dove: { right: 3, bottom: 4, w: 19, h: 36 } }
] });
```

- `tasti`: i codici dei tasti (`KeyboardEvent.code`) tenuti premuti finché il pulsante è premuto.
  Oltre a frecce, lettere, cifre e F1–F12 vanno anche quelli del tastierino numerico (`Numpad0`–`Numpad9`),
  che SDL riconosce dal `keyCode` 96–105: utili per i giochi che lo usano come joystick.
- `dove`: posizione e misura in centesimi del lato corto della parte di schermo che si vede davvero
  (non `vmin`: su iPhone conterebbe anche la parte sotto le barre del browser), fuori da tacca e
  angoli arrotondati (`safe-area-inset`; la pagina deve avere `viewport-fit=cover`).
- `gruppo`: fra i pulsanti dello stesso gruppo si passa facendo scorrere il dito.
- `quando` (di tutti, in `crea`, o di un pulsante solo): `'3d'` si vede solo mentre il programma
  disegna in 3D (`Module.onWeb3d`), `'2d'` solo quando non lo fa, `'sempre'`.
- `nascosto: true`: il pulsante non si vede finché la pagina non chiama `vedi(nome, true)`
  sull'oggetto restituito da `Tocco.crea` (per esempio F1 e F2 solo dopo Esc).
- `premuto: function (nome)`: chiamata a ogni pressione.
- Un tocco brevissimo tiene comunque il tasto premuto per 120 ms: i giochi leggono i tasti a ogni
  immagine e altrimenti non lo vedrebbero.
- `mostra`: `'auto'` (predefinito), `'si'` (sempre) o `'no'` (mai); `t.modo(...)` lo cambia in ogni
  momento (per esempio da una voce del menu). `'auto'` li mostra sui dispositivi il cui puntatore
  principale è il dito (`pointer: coarse`) e, sugli altri, dal primo tocco vero sullo schermo: non
  basta `navigator.maxTouchPoints`, che molti PC dichiarano anche senza schermo tattile (prima i
  tasti uscivano sul desktop). `?tocco=1` e `?tocco=0` nell'indirizzo valgono più di tutto.
- `crea` rende sempre l'oggetto `{ radice, rilascia, vedi, modo, attivi }`, anche quando per ora i
  tasti non si vedono.

## menu.js

```js
var menu = Menu.crea({
  vociPagina: [{ chiave: 'tocco', etichetta: 'On-screen buttons', valori: ['auto', 'si', 'no'],
                 nomi: ['automatic', 'always', 'never'], valore: 'auto', cambia: function (v) { tasti.modo(v); } }],
  prima: function () { /* il menu si apre: per esempio nascondere i tasti sullo schermo */ },
  dopo: function () { /* si chiude */ }
});
menu.apri();      // da un pulsante della pagina: il menu durante il gioco
```

- Se il programma ha un tema (`win_menu_tema`), ogni voce arriva con il suo `gruppo` e i dati con `tema`
  (colori `#rrggbb`, `scacchi`, `sfondo` come immagine nella memoria del programma, `scritta` per il titolo):
  il menu prende quei colori e quello sfondo, e se i gruppi sono più d'uno li mette a sinistra e le voci del
  gruppo scelto a destra (uno sopra l'altro sotto i 560 pixel di larghezza), come il menu a gruppi del PC:
  si parte dal primo gruppo, Invio, destra, A o un tocco entrano nelle voci, Esc o B tornano ai gruppi e dai
  gruppi escono. Le `vociPagina` diventano un gruppo in più, `titoloPagina`.
- `dati.azioni` (gruppo, etichetta, aiuto): le azioni del programma (`win_aggiungi_azione`), una riga con › in fondo
  al gruppo; scelta, il menu si chiude con 100 + il suo numero. `dati.riapri` (il numero di un'azione, o -1): il menu
  si apre già dentro quel gruppo, su quella riga.
- `Module.webSchermata(dati)`: una schermata del programma (`win_schermata`): barre (pulsanti grandi), scelte
  con ‹ valore › (con barra, lucchetto 🔓/🔒, o un campo di testo), immagine a destra, tabella, pulsanti in fondo.
  Ogni cambio va al programma (`_web_schermata_valore`, `_testo`, `_conferma`), che fa i suoi conti; poi la
  pagina rilegge lo stato e rimostra la schermata. Con `tasto` aspetta un tasto della tastiera (ne passa il
  codice di Windows, da `KeyboardEvent.code`) e mostra un pulsante "Back". Rende come la schermata SDL: la
  barra, `n_barre` + il pulsante, o `indietro`. Serve `HEAPU8` fra i metodi esportati (lo mette `winfinto.py --web`).
- Su uno schermo basso (telefono in orizzontale, sotto i 500 pixel) righe e pulsanti si stringono.
- Col mouse una riga si sceglie passandoci sopra (solo muovendolo: una riga rifatta sotto il puntatore fermo non
  si prende la scelta).
- Definisce `Module.webMenu` e `Module.webPagina`: il Windows finto li usa al posto del menu e delle
  pagine disegnati con OpenGL (vedi "Nel browser" nel README del Windows finto). La pagina passa
  `--menu` e `--impostazioni FILE` al programma come sul PC; il file conviene tenerlo in una cartella
  salvata nel browser (IDBFS).
- Ogni voce è una riga con `‹` e `›` (e un tocco sul valore va avanti); il nome mostra la spiegazione.
  I pulsanti stanno sempre in fondo alla finestra, anche su un telefono in orizzontale.
- `vociPagina`: voci che riguardano solo la pagina, in fondo al menu sotto `titoloPagina`; il valore lo
  tiene la pagina (`cambia(v)`).
- Tastiera: frecce, Invio, Esc (nel gioco riprende; in una pagina sceglie l'ultimo pulsante), Tab
  riprende. Pad (API Gamepad): croce o levetta, A, B, Start. I tasti usati nel menu non arrivano al
  programma.
- Pagine (`win_pagina`): righe con colonne separate da tab, `*` in evidenza, `#` intestazione; una riga
  senza colonne non allarga le altre.
- `mostra`: `'auto'` (predefinito: solo sui dispositivi col tocco), `true`, `false`. Nell'indirizzo
  `?tocco=1` li mostra comunque e `?tocco=0` li toglie.
- Più dita insieme; i tasti si rilasciano se la pagina va in secondo piano.

## Prove

`test/test_tool.py` (classe `TestPaginaWeb`) prova `immagini.js` e `deposito.js` con Node: zip, CUE,
impronta, e ISO e BIN se c'è `pycdlib` (`pip install pycdlib`).
