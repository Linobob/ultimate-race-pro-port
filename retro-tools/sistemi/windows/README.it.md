# sistemi/windows — vecchi giochi Windows a 32 bit

*[English](README.md)*

**Stato:** lettura e ricognizione pronte; il Windows finto (`winfinto`) è in corso: con SDL2 e
Glide su OpenGL fa girare Ultim@te Race Pro in una finestra, dal filmato iniziale fino alla gara
in 3D, con mouse, tastiera, pad o joystick, suono e musica del CD; cresce con il port. Nati per quel gioco (Kalisto,
1998), su cui sono stati provati; fuori da lì non sono ancora stati usati.

| Tool | Cosa fa |
|---|---|
| `pe.py` [R][L] | Legge gli eseguibili PE a 32 bit (EXE e DLL): sezioni con permessi, funzioni importate, stringhe con indirizzo. |
| `ricognizione_pe.py` [R] (dip.: objdump) | Ricognizione senza eseguire nulla: quantità di codice, funzioni di Windows usate, codice che si modifica da solo, librerie caricate a richiesta, metodi DirectX. |
| `interfacce_directx.py` [R][L] | Tabelle dei metodi di DirectDraw, DirectSound, DirectInput, DirectPlay, per dare un nome a `call [reg+n]`; numero di argomenti di ogni metodo. |
| `winfinto.py` [R][L] (dip. per `costruisci`: capstone, gcc) | Windows finto per il primo avvio di un programma tradotto in C con `cpu/x86/x86_a_c.py`: genera le funzioni importate, costruisce l'eseguibile di prova. |
| `winfinto.h`, `winfinto.c`, `winfinto_base.c`, `winfinto_finestre.c`, `winfinto_directx.c`, `winfinto_cd.c` | Il Windows finto, in C (solo Linux x86-64). |
| `winfinto_sdl.c` (dip.: SDL2, OpenGL) | Schermo, tastiera, mouse, pad e joystick, suono veri per il Windows finto: `costruisci --sdl`. |
| `winfinto_glide.c` (dip.: SDL2, OpenGL) | Glide 2 (schede 3dfx Voodoo) su OpenGL: `costruisci --glide`. |
| `win32_argomenti.txt`, `glide2x_argomenti.txt` | Quanti byte di argomenti toglie dallo stack ogni funzione: 5.994 di Windows, 131 di Glide 2. |

`pe.py`, `interfacce_directx.py` e `winfinto.py` (tranne il comando `costruisci`) usano solo la
libreria standard di Python 3.
`ricognizione_pe.py` ha bisogno di `objdump` (pacchetto **binutils**; su Linux Mint
`sudo apt install binutils`) per disassemblare, oppure di un disassemblato già pronto (`--dis`).
I file dei giochi non fanno parte del repository.

## A cosa serve

Davanti a un gioco di cui non esistono i sorgenti, prima di decidere come portarlo (wrapper, stesso
codice con grafica e audio sostituiti, ricompilazione statica, decompilazione, motore rifatto) servono
alcune risposte: quanto codice c'è, quante funzioni di Windows vanno sostituite, se ci sono parti che
una traduzione automatica non regge. `ricognizione_pe.py` le dà in un passaggio solo, leggendo il file.

## pe.py

```
python3 pe.py info GIOCO.EXE
python3 pe.py import GIOCO.EXE [--dll DDRAW]
python3 pe.py stringhe GIOCO.EXE [--cerca "glide|\.tga"] [--minimo 5]
```

- `info`: processore, data di compilazione, base, sezioni con dimensione in memoria e su file e
  permessi (`L` leggibile, `S` scrivibile, `E` eseguibile), numero di funzioni importate per libreria.
  Una sezione di codice scrivibile viene segnalata: è il primo indizio di codice che si modifica da solo.
- `import`: ogni funzione importata con l'indirizzo della sua casella (quello che compare nel
  disassemblato in `call DWORD PTR ds:0x...`). Le funzioni importate per numero escono come `#12`.
- `stringhe`: stringhe ASCII con l'indirizzo virtuale, quello che il codice usa per citarle.
  `--cerca` è un'espressione regolare, maiuscole e minuscole indifferenti.

Legge solo PE a 32 bit; con un eseguibile DOS, a 16 bit o a 64 bit si ferma con un messaggio.

Come libreria:
```python
from pe import PE
p = PE.apri('GIOCO.EXE')
for s in p.sezioni: print(s.nome, hex(s.indirizzo), s.dimensione)
p.importate            # {0x8ef424: ('KERNEL32.dll', 'GetProcAddress'), ...}
p.posizione(0x533014)  # da indirizzo virtuale a posizione nel file
p.stringa_a(0x533014)  # 'GLIDE2X.DLL'
```

## ricognizione_pe.py

```
python3 ricognizione_pe.py GIOCO.EXE [--salva-dis gioco.txt]
python3 ricognizione_pe.py GIOCO.EXE --dis gioco.txt --interfacce
python3 ricognizione_pe.py GIOCO.EXE --dis gioco.txt \
    --interfaccia "ds:0x590618=IDirectSound" --interfaccia "[esi+0x14]=IDirectDrawSurface" \
    --escludi 0x471000-0x475700 --json ricognizione.json
```

Opzioni:
- `--salva-dis FILE` tiene il disassemblato (un file di testo grande: decine di MB per 1 MB di codice),
  `--dis FILE` lo riusa le volte dopo senza rifarlo. Il comando equivalente è
  `objdump -d -M intel --no-show-raw-insn GIOCO.EXE > gioco.txt`.
- `--interfacce` aggiunge l'elenco delle chiamate a metodi di oggetti.
- `--interfaccia SORGENTE=NOME` (ripetibile) dichiara di che tipo è l'oggetto tenuto in una variabile,
  così i metodi escono con il loro nome. I nomi disponibili: `python3 interfacce_directx.py`.
- `--escludi INIZIO-FINE` (ripetibile, esadecimale) ignora una zona di codice nell'elenco delle interfacce.
- `--json FILE` scrive gli stessi risultati in JSON.

Che cosa stampa, nell'ordine:

1. **Intestazione e sezioni**, come `pe.py info`.
2. **Codice**: numero di istruzioni e di funzioni (quelle raggiunte da una `call` diretta: quelle chiamate
   solo tramite puntatore non sono contate), poi quante istruzioni sono in virgola mobile x87, MMX,
   privilegiate, non decodificate (dati in mezzo al codice), `pushad/popad` (tipiche dell'assembly
   scritto a mano), e quante chiamate indirette e tabelle di salto ci sono.
3. **Funzioni di Windows usate**: per ogni libreria, quante funzioni e quante volte il codice le cita.
4. **Codice che si modifica da solo**: le istruzioni che scrivono a un indirizzo fisso dentro il codice.
   Se il bersaglio cade *in mezzo* a un'istruzione il programma sta riscrivendo un operando; vengono
   raggruppate per zona. Se cade all'inizio sono solo variabili tenute nella sezione del codice.
5. **Caricate a richiesta**: le librerie nominate nel codice ma assenti dalle importate (`LoadLibrary`),
   e i nomi passati a `GetProcAddress`. L'elenco dei nomi può contenere qualche intruso, perché prende
   tutte le stringhe a forma di nome messe sullo stack nelle funzioni che usano `GetProcAddress`.
6. **Chiamate a metodi di oggetti** (con `--interfacce`): per ogni variabile, gli spostamenti usati e
   quante volte.

### Dare un nome ai metodi DirectX

Gli oggetti DirectX si usano così: `mov eax,[variabile]` / `mov ecx,[eax]` / `call [ecx+0x64]`.
Il tool raggruppa queste chiamate per variabile, ma non sa di che tipo è l'oggetto: va capito guardando
gli spostamenti (per esempio `+0x64` e `+0x80` insieme sono quasi sempre `Lock` e `Unlock` di una
superficie DirectDraw) e la zona di codice, e poi dichiarato con `--interfaccia`.

Limiti:
- la sorgente è il testo dell'operando (`ds:0x590618`, `[esi+0x14]`): due funzioni diverse possono usare
  `[esi+0x14]` per oggetti diversi, quindi i tipi assegnati ai registri vanno controllati caso per caso;
- sotto `?` finiscono le chiamate di cui non si vede da dove arriva l'oggetto (parametri, risultati
  di altre funzioni);
- le classi C++ del gioco hanno la stessa forma e compaiono insieme agli oggetti DirectX;
- i conteggi sono per difetto: vengono viste solo le chiamate con la forma descritta sopra.

## winfinto — far partire il codice tradotto

Dopo aver tradotto in C il codice di un programma ([`cpu/x86/`](../../cpu/x86/)), resta da dargli
un Windows: `winfinto` è un Windows finto fatto per **vedere che cosa chiede il programma**. Ogni
funzione di Windows che il programma chiama viene registrata (nome, argomenti, risultato, indirizzo
da cui arriva la chiamata) e passata a una versione scritta da noi, se c'è; altrimenti risponde 0 e
nel registro compare come `FINTA`. Si parte, si legge dove il programma si ferma, si scrive la
funzione che manca, si riparte. Non è un emulatore: il codice del programma è C compilato, e gira
alla velocità di un programma normale.

```
python3 winfinto.py costruisci GIOCO.EXE [mio1.c mio2.c] -o lavoro [--sdl | --glide] [--ingressi indirizzi.txt] [--libreria NOME]
lavoro/avvio --cartella CARTELLA_DEL_GIOCO --registro registro.txt GIOCO.EXE
```

`costruisci` fa tutto: traduce il programma (ingresso, funzioni chiamate direttamente, probabili
funzioni raggiunte da puntatori, più quelle di `--ingressi`), genera il file delle importate,
compila e collega con i file `winfinto*.c` e con i file C del progetto. In `lavoro/` restano
`tradotto.c`, `importate.c`, `non_tradotte.txt` (le funzioni chiamate che il traduttore non rende) e
l'eseguibile `avvio`. La traduzione viene rifatta solo se cambiano l'eseguibile, gli ingressi o il
traduttore: aggiungere una funzione di Windows costa pochi secondi.

| Comando | Cosa fa |
|---|---|
| `elenco GIOCO.EXE [--sorgenti mio.c ...]` | le funzioni importate, con il numero di argomenti e il file che le realizza (`-` se nessuno) |
| `genera GIOCO.EXE -o importate.c [--libreria NOME]` | solo il file C delle importate |
| `costruisci GIOCO.EXE -o CARTELLA [file.c ...]` | tutto, fino all'eseguibile `avvio`; `--sdl` per schermo e suono veri, `--glide` per la 3dfx su OpenGL, `--senza-puntatori`, `--ottimizza=-O2`; `--controlla-registri` per la diagnosi (vedi sotto); `--gl1` per OpenGL 1.x senza shader (vedi "OpenGL 1.x senza shader"); `--locali` (con `--effetti-x87 FILE`) traduce con registri e stack x87 in variabili locali, da 2 a 3 volte più veloce: vedi "Registri locali" in `cpu/x86` (non va con `--controlla-registri` né con `--codice-separato`); `--sdl-statica SDL2_CONFIG` collega dentro una SDL2 statica; `--windows` compila `avvio.exe` per Windows a 64 bit (con `--risorse FILE.rc` per l'icona). Vedi "Distribuire il programma" |
| `tabella CARTELLA_DEI_DEF` | rifà `win32_argomenti.txt` dai file `.def` di mingw-w64 (`mingw-w64-crt/lib32`) |

Opzioni di `avvio`:

| Opzione | Significato |
|---|---|
| `--cartella DIR` | cartella del gioco, che il programma vede come `C:\GIOCO` (se manca: quella dell'eseguibile) |
| `--scritture DIR` | dove finiscono i file che il programma crea o modifica, e il suo registro di sistema (`registro_windows.txt`); cercata per prima anche in lettura. La cartella del gioco non viene mai toccata. Senza, il programma non può scrivere e le impostazioni si perdono all'uscita |
| `--cd DIR[=NOME]` | collega `DIR` come unità CD `D:`, con quel nome di volume |
| `--fotogrammi DIR` | salva in `DIR` le immagini che il programma manda allo schermo (file `.ppm`, solo quelle diverse dalla precedente, al massimo 300) |
| `--registro FILE` | registro delle chiamate in un file invece che sullo schermo |
| `--mostra N` | ogni funzione compare nel registro al massimo N volte (20; 0 = sempre): senza, un `GetTickCount` chiamato un milione di volte lo riempie |
| `--limite N`, `--secondi S` | si ferma dopo N chiamate a Windows o dopo S secondi |
| `--finestra LxA` | misura fissa della finestra (per esempio `640x480`), qualunque sia lo schermo del programma: l'immagine si adatta. `auto` torna alla misura del programma. Anche come voce `finestra` delle impostazioni |
| `--fps-finti N` | per le prove: in 3D l'orologio del programma avanza di 1/N di secondo a ogni immagine (vedi "Immagini al secondo") |
| `--mhz N` | velocità del processore che il programma vede con `rdtsc` (300, un Pentium II del 1998). Alcuni giochi la misurano all'avvio per stimare le prestazioni o scegliere il dettaglio |
| `--zitto` | solo il riepilogo finale |

Una riga del registro:

```
KERNEL32.dll!CreateFileA("\GIOCO\BIN\DATA.BIN", 0x80000000, 1, 0xe1ff4d0, 3, 0x80, 0) = 0x108   [da 0x4f5dbb]
IDirectDraw2::SetDisplayMode(0x14163230, 0x280, 0x1e0, 0x10, 0, 0) = 0x0   [da 0x4d02b8]   FINTA
```

Gli argomenti che puntano a un testo vengono mostrati come testo. `^` davanti a una riga vuol dire
che le righe rientrate sopra sono successe dentro quella chiamata (messaggi alla finestra, chiamate
di ritorno nel programma). Alla fine c'è il riepilogo: quante volte è stata chiamata ogni funzione,
con le finte per prime. Quando il programma si ferma male (memoria non valida, funzione non
tradotta, tempo scaduto) il messaggio dice l'ultima chiamata a Windows, i registri e **la pila delle
funzioni del programma**, con i loro indirizzi originali: le funzioni tradotte sono funzioni C col
nome `f_indirizzo`, quindi la pila del nostro processo è quella del programma.

**Registri sporchi.** Le funzioni compilate conservano EBX, ESI, EDI ed EBP: chi le chiama ci tiene
valori per tutto il tempo (indirizzi, contatori). Se una funzione scritta a mano, o una tradotta male,
ne lascia uno cambiato, il programma si ferma molto dopo e altrove (per esempio con "chiamata
all'indirizzo 0x85e5, che non è codice del programma"). Per trovarla:

```
python3 winfinto.py costruisci GIOCO.EXE file.c ... -o lavoro --controlla-registri
```

Dopo ogni chiamata a una funzione del programma i quattro registri vengono confrontati con prima, e
ogni caso nuovo finisce nel registro una volta sola:

```
REGISTRI: la funzione 0x401020 (ritorno a 0x40100b) ha cambiato ESI: EBX 0->0 ESI 7->9 EDI 0->0 EBP 0->0
```

Il programma va un po' più lento e la traduzione si rifà (con l'opzione e senza). Qualche caso è
voluto: le librerie C di quegli anni hanno pezzi di funzione che il chiamante rimette a posto (in
Ultim@te Race Pro, `fmod` passa per 0x4fa8f7, che cambia EBX). Un progetto può scrivere una sua
`x86_registri_cambiati()` per saltarli.

**La guardia.** Altre volte i registri tornano giusti e a essere rovinato è un posto della memoria
(per esempio quello dove una funzione ha messo da parte ESI sulla pila): chi lo riprende trova un
valore sbagliato, e nessuna riga `REGISTRI:` dice di chi è la colpa. Con la stessa opzione, una
funzione del progetto può mettere quel posto sotto guardia:

```c
x86_guardia = indirizzo; x86_guardia_valore = M32(indirizzo);   /* 0 in x86_guardia = niente guardia */
```

Prima e dopo ogni chiamata (anche a Windows) i quattro byte vengono confrontati, e il registro dice
la funzione più interna in cui sono cambiati, con le parole intorno:

```
GUARDIA: 0x402000 valeva 2040 e ora vale 9, dentro la funzione 0x401020 (ritorno a 0x401005), ESP ...; intorno: ...
```

"prima di chiamare" invece di "dentro" vuol dire che è cambiato nel corpo della funzione che contiene
quel ritorno, tra una chiamata e l'altra. Senza `--controlla-registri` le due variabili ci sono ma
nessuno le guarda. Un progetto può scrivere una sua `x86_guardia_cambiata()`.

### Scrivere una funzione di Windows

In un file C qualsiasi del progetto, passato a `costruisci`:

```c
#include "winfinto.h"

WIN(ADVAPI32, RegOpenKeyExA)          /* a[0] è il primo argomento, il risultato va in EAX */
{
    win_log("chiave del registro: %s", S(a[1]));
    return 2;                         /* "non trovata" */
}
WIN(IDirectDraw2, WaitForVerticalBlank) { return 0; }    /* metodo di un oggetto: a[0] è l'oggetto */
WIN(GLIDE2X, grBufferSwap)            { return 0; }      /* libreria caricata a richiesta */
void f_4d4780(void) { EAX = 1; ESP += 4; }               /* una funzione del gioco scritta a mano */

void f_4a0810_originale(void);                           /* una funzione tradotta, ritoccata: */
void f_4a0810(void)                                      /* riceve tutte le chiamate, anche quelle */
{                                                        /* dentro il codice tradotto */
    M32(ESP + 4) = 343;                                  /* cambia il primo argomento sullo stack */
    f_4a0810_originale();                                /* la versione tradotta (toglie lei il ritorno) */
}
```

`costruisci` trova da solo le `f_XXXXXX` scritte nei file del progetto: quelle che il traduttore
sa tradurre diventano `f_XXXXXX_originale`, e `f_XXXXXX` un loro sinonimo debole che la versione
del progetto sostituisce (la traduzione si rifà quando l'elenco cambia).

Gli argomenti li toglie dallo stack `winfinto`, secondo le tabelle `*_argomenti.txt` (per le
funzioni) e `interfacce_directx.py` (per i metodi). `P(a)` e `S(a)` trasformano un indirizzo del
programma in un puntatore (la memoria è agli stessi indirizzi), `M32(a)` legge e scrive. Le
funzioni di `winfinto*.c` sono deboli: scriverne una con `WIN` nel progetto sostituisce la nostra.
Altro che serve spesso (tutto in `winfinto.h`): `win_chiama_guest()` per chiamare una funzione del
programma (callback), `win_alloca()` per memoria che il programma può vedere, `win_registra()` per
aggiungere a mano una funzione ottenibile con `GetProcAddress`, `win_crea_oggetto()` per un oggetto
con i metodi di un'interfaccia DirectX, `win_progetto_inizio()` chiamata prima dell'avvio.

### Che cosa c'è già

| File | Contenuto |
|---|---|
| `winfinto.c` | caricamento del PE all'indirizzo originale, caselle delle importate con indirizzi finti, stack e blocco del thread (`FS`), registro, memoria dinamica sotto i 4 GB, percorsi dei file senza distinzione fra maiuscole e minuscole, maniglie, oggetti finti, processore finto (`rdtsc`, `cpuid`: Pentium II a 300 MHz) |
| `winfinto_base.c` | quello che serve al runtime di Visual C++ per arrivare a `WinMain` (versione, riga di comando, ambiente, pagine di codice, heap), tempo, file, ricerca di file, file mappati, unità e volumi, librerie a richiesta, registro di sistema su un file di testo; joystick di WINMM (`joyGetPosEx`, `joyGetDevCapsA`, `joyGetPos`) |
| `winfinto_finestre.c` | finestre senza schermo: classe, creazione con i messaggi iniziali, coda dei messaggi, sveglie (`SetTimer`); stato di tastiera e mouse (fermi, se nessuno li aggiorna); `MessageBoxA` scrive il messaggio nel registro e risponde OK |
| `winfinto_directx.c` | `DirectDrawCreate`, `DirectSoundCreate`, `DirectInputCreateA`; una scheda video finta (modi a 8 e 16 bit, 8 MB); superfici in memoria con `Lock`, `Blt`, `BltFast`, `Flip`, colore chiave; tastiera e joystick di DirectInput (`EnumDevices`, formato dei dati del programma, intervallo e zona morta degli assi); buffer del suono con volume, bilanciamento e frequenza, e il mescolatore che li suona; all'ultimo `Release` i pixel di una superficie e i dati di un suono tornano liberi (un gioco che ricarica le immagini dei menu a ogni partita altrimenti riempie la memoria in poche partite), mentre l'oggetto resta, vuoto: `Lock` risponde che è perso; DirectPlay assente; Direct3D assente |
| `winfinto_impostazioni.c` | impostazioni in un file di testo (`--impostazioni`), voci del menu iniziale dello strato e del progetto |
| `winfinto_menu.c` | facoltativo (`--sdl`): il menu iniziale delle impostazioni (`--menu`) |
| `winfinto_cd.c` | la musica del CD (`mciSendStringA` con `cdaudio`) suonata da file WAV o da un'immagine BIN/CUE (`--cd-audio`) |
| `winfinto_sdl.c` | facoltativo (`--sdl`): la finestra vera, OpenGL, ridimensionabile con le proporzioni giuste. Mostra la superficie principale (16 bit), trasforma tastiera e mouse in messaggi e stato, legge pad e joystick, suona il mescolatore a 44.100 Hz. Alt+Invio: schermo intero. Chiudere la finestra manda `WM_CLOSE`; la seconda volta si esce comunque |

Il programma vede un Windows 98 con il gioco in `C:\GIOCO`, lingua italiana, 64 MB di memoria.

### Glide su OpenGL

Con `costruisci --glide` (comprende `--sdl`; serve anche `libgl-dev`) le funzioni di `GLIDE2X.DLL`
disegnano davvero, con OpenGL 2.1, nella stessa finestra dei menu. La libreria GLIDE2X viene
aggiunta da sola fra quelle caricate a richiesta. Come funziona:

- **Vertici.** Glide riceve coordinate dello schermo e 1/w; a OpenGL si passano moltiplicate per w,
  così texture e nebbia restano corrette in prospettiva. Il vertice è di 60 byte (Glide 2.x, due
  unità texture); `win_glide_tmu = 3` per i programmi compilati con un SDK più vecchio. Il valore
  786432 che alcuni giochi aggiungono a x e y per arrotondarle viene tolto.
- **Profondità.** In modo w (`grDepthBufferMode(2)`) la profondità è 1 − 1/w, crescente con la
  distanza; in modo z il valore 1/z così com'è. Le funzioni di confronto restano quelle del gioco.
- **Colori.** `grColorCombine` e `grAlphaCombine` sono rese da uno shader con le formule della
  scheda (funzione, fattore, locale, altro, inversione); `guColorCombineFunction` e `guAlphaSource`
  vi si appoggiano come nella Glide vera. Test dell'alfa, chiave di colore e nebbia a tabella (64
  valori in funzione di w, con `guFogGenerateExp`) sono nello stesso shader.
- **Texture.** La memoria della scheda è simulata (4 MB): `grTexDownloadMipMap` ci copia i byte,
  `grTexSource` li converte in una texture OpenGL la prima volta e poi la riusa. Formati: 332, 8332,
  565, 1555, 4444, alfa, intensità, alfa-intensità.
- **Scrittura diretta** (`grLfbLock`, per le schermate di caricamento): un buffer riempito con un
  valore di riempimento; allo sblocco i pixel scritti vengono disegnati sopra l'immagine.
- **Triangoli in lotti.** La Glide riceve i poligoni uno per uno; disegnarli uno per uno costava una
  chiamata a OpenGL ciascuno (con 7 auto in vista, in Ultim@te Race Pro, 2.400 per immagine). Qui si
  raccolgono e si disegnano insieme, nello stesso ordine, finché non cambia qualcosa per OpenGL: in
  quel gioco circa 20 disegni per immagine. Per arrivarci: lo stato reimpostato uguale non conta;
  le due fusioni che il gioco alterna a ogni poligono, opaca e "alfa, 1 − alfa", diventano una
  sola (nei poligoni opachi lo shader mette l'alfa a 1); fino a 15 texture restano legate insieme,
  sulle unità 1-15, e ogni vertice dice quale usa. Mipmap e filtro anisotropico restano quelli di
  ogni texture. Nel registro, ogni 5 secondi: "in media N triangoli e M disegni per immagine". Per
  confronto, `WINFINTO_LOTTI=0` nell'ambiente torna a un disegno per poligono.
- **Diagnosi di un'immagine (F11).** Quando un difetto si vede solo sul computer di chi gioca (una scritta o un
  modello che spariscono), con **F11** in 3D la prossima immagine finisce nel registro: una riga "Glide F11" per ogni
  gruppo di poligoni con lo stesso stato e la stessa texture, nell'ordine in cui il programma li manda, con quanti
  sono (e quanti ne toglie il verso delle facce), dove stanno sullo schermo (x, y), a che distanza (w), con che alfa,
  e lo stato (combinazioni di colore e alfa, fusione, test dell'alfa, profondità, nebbia, chiave, costante). Così si
  vede se il pezzo che manca il programma l'ha mandato, e come. Finché la finestra 3D è aperta F11 non arriva al programma.
- **Memoria delle texture, nel registro.** Il programma vede 4 MB, come le schede del tempo; quando ne carica di nuove il registro dice
  ogni 5 secondi "N texture caricate in M immagini, fino a 0x...": tante a ogni immagine vuol dire che la memoria non gli
  basta e le ricarica di continuo. `WINFINTO_TEXTURE_MB=1` (2, 3) nell'ambiente gliene dà meno, per le prove.

Non ci sono ancora: due unità texture insieme (si usa la prima), palette, livelli di mipmap del
gioco (si usa il più grande; con `--mipmap` gli altri li fa OpenGL), lettura dello schermo. Le funzioni di Glide non scritte restano
finte e compaiono nel registro. Con `--fotogrammi` si salva un'immagine 3D al secondo.

### OpenGL 1.x senza shader (`--gl1`)

Con `costruisci --glide --gl1` gli strati grafici usano solo OpenGL 1.x a funzioni fisse: niente shader,
niente immagini fuori schermo. Serve per i driver che hanno solo quello, come quello di
[Pinedra GPU](https://github.com/catallo/pinedra-gpu) sul MiSTer (una scheda 3D nell'FPGA, con il programma
sull'ARM della scheda). Si compila con `-DWINFINTO_GL1`; la parte della Glide che cambia sta in
`winfinto_glide_gl1.h`. Non va con `--web` né con `--windows`.

Che cosa cambia rispetto alla versione con lo shader:

- **Combinazione dei colori.** Le formule della Voodoo diventano un ambiente di texture (`GL_MODULATE`,
  `GL_REPLACE` o `GL_COMBINE`); i termini senza texture si calcolano per vertice. Sono coperti "locale",
  "costante" e "fattore x altro", cioè texture x colore e simili. Il resto si approssima con texture x colore, e
  il registro lo dice ("non previsto senza shader"). Niente chiave di colore, niente `grTexCombine` invertito.
- **Nebbia a tabella.** Passa come coordinata di nebbia per vertice (OpenGL 1.4), interpolata sulla tabella.
- **Gamma (`--gamma`).** Non c'è il passaggio finale: si applica alle texture quando si caricano e ai colori di
  vertici, nebbia e sfondo. Per texture x colore il risultato è lo stesso, nelle fusioni è approssimato.
- **Una texture alla volta, quindi i poligoni si riordinano.** Ogni cambio di texture è un disegno, e i giochi
  del tempo mandavano i poligoni uno per uno nell'ordine della scena: migliaia di disegni per immagine. Qui i
  triangoli si tengono da parte: quelli opachi con la profondità in un "secchio" per texture (fra loro l'ordine
  non conta), gli altri in fila. A fine immagine escono prima i secchi, poi la fila. Su Ultim@te Race Pro i
  disegni scendono da 1.000 a 200 per immagine. I poligoni senza prova di profondità (cielo, cruscotto) fanno
  da confine. `WINFINTO_GL1_ORDINE=0` lascia l'ordine del programma, per confronto.
- **Niente** antialias nostro (se c'è, è del driver), niente filtro "nitido" per il 2D, niente mipmap.

Con l'estensione `GL_PND_window_vertices` (Pinedra) i vertici passano come li dà la Glide: x e y in pixel,
profondità e 1/w, senza matrici. Lì la nebbia si calcola dalla distanza, che è il w della Glide: se la tabella
del programma è un'esponenziale (`guFogGenerateExp`) si usa `GL_EXP` con quella densità, e i disegni restano
sulla strada veloce del driver. Il registro dice quale delle due ("tabella della nebbia esponenziale...").
`WINFINTO_GL1_FINESTRA=0` fa senza l'estensione.

**Sapere che cosa usa un programma.** Con `WINFINTO_GLIDE_STATI=1` (anche senza `--gl1`) il registro elenca ogni
combinazione di stato con cui il programma disegna, una riga la prima volta ("Glide stato N: colore fn 3 fat 1...").
Così si vede subito se un gioco sta dentro i casi coperti.

Provato su PC con Mesa (stessa immagine della versione con lo shader) e, senza MiSTer, con i sorgenti del driver
di Pinedra e la sua scheda finta: zero chiamate non previste, e le immagini catturate (filmato, menu, caricamento,
gara) disegnate dal modello di Pinedra sono giuste. Il progetto di Ultim@te Race Pro ha lo script per rifarlo.

### Schermo e suono veri

Con `costruisci --sdl` (serve SDL2 e OpenGL: `sudo apt install libsdl2-dev libgl-dev`) il
programma gira in una finestra. Gli strati sono separati da pochi agganci deboli, che un progetto può anche riscrivere
per conto suo (un'altra libreria, OpenGL): `win_strato_inizio()` prima dell'avvio,
`win_schermo_mostra()` ogni volta che c'è un'immagine da mostrare, `win_eventi()` chiamata spesso
per raccogliere tastiera e mouse, `win_mescola_suono()` da chiamare dal thread dell'audio. Per
provare senza schermo né scheda audio: `SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy`; per
registrare il suono su file: `SDL_AUDIODRIVER=disk SDL_DISKAUDIOFILE=suono.raw`.

### Impostazioni e menu iniziale

`--impostazioni FILE` legge le impostazioni da un file di testo, una riga `chiave = valore`. Le
chiavi che sono anche opzioni (`formato`, `schermo-intero`, `sincronia`, `fps-max`, `mostra-fps`,
`cd-volume`, `suono-volume`, `cd-audio`, `niente-pad`, `pad-zona-morta`, `pad-acceleratore`, `mhz`) valgono come
l'opzione; le altre sono del progetto, che le legge con `win_impostazione("chiave")`. Vince la riga
di comando, poi il file, poi il valore predefinito.

Con `--menu` (e `--sdl`), prima di partire si apre un menu nella stessa finestra: una riga per voce,
il suo valore da scorrere, una spiegazione, i pulsanti Gioca ed Esci. Tastiera (frecce, Invio,
Esc), mouse (clic sulla metà destra del valore = valore dopo, sulla metà sinistra, dal "<" a metà strada verso il ">", o tasto destro = valore prima; nel browser lo stesso per un tocco sul valore) e pad (croce, A, B, Start). Ogni
cambio vale subito (forma, schermo intero...); con Gioca le impostazioni si scrivono nel file. Il
testo usa il carattere bitmap di `font/` (DejaVu Sans Bold 11), che `costruisci` trasforma in C.

Il progetto aggiunge le sue voci e cambia i predefiniti in `win_progetto_impostazioni()`:

```c
void win_progetto_impostazioni(void)
{
    win_menu_titolo = "Il mio gioco";
    win_voce_predefinita("formato", "auto");
    win_aggiungi_voce("dettaglio", "Dettaglio", "pieno|originale", "sempre pieno|come nel 1998", "pieno",
                      "Spiegazione che compare sotto le voci.");
}
```

**Menu a gruppi, con un tema.** Con `win_menu_tema` (colori dello sfondo, delle barre, del riquadro e delle
scritte: vedi `win_tema` in `winfinto.h`) il menu, iniziale e durante il gioco, mostra a sinistra una barra
per gruppo e a destra le voci del gruppo scelto. Le voci dello strato hanno già il loro gruppo (Display,
Graphics, Sound, Controls); quelle del progetto vanno in "Game", o dove dice `win_voce_gruppo(chiave, gruppo)`.
Senza tema il menu resta l'elenco di sempre. Il tema può portare anche uno **sfondo** e un **carattere** a immagine
(`sfondo`, `carattere`: RGBA in memoria, per esempio letti dai dati del programma quando ci sono; prima il menu usa
sfumatura e carattere suoi) e un titolo suo (`scritta_titolo`). Il carattere a immagine si ingrandisce di un numero
intero di volte, i colori del testo lo moltiplicano (bianco = com'è). Su e giù scorrono gruppi, voci e pulsanti; destra, Invio o A su
un gruppo entrano nelle sue voci; Esc o B dalle voci tornano ai gruppi, dai gruppi escono. Il fuoco parte dal primo gruppo. Nel browser gruppi, colori e sfondo vanno alla pagina (`menu.js`), con lo stesso giro fra gruppi e voci (gruppi a sinistra, voci a destra; uno sopra l'altro su uno schermo stretto); il carattere a immagine no: lì il testo è quello della pagina.

**Azioni.** `win_aggiungi_azione(gruppo, etichetta, aiuto, funzione)` mette in fondo a un gruppo una riga che non è
un valore ma apre qualcosa del progetto (una sua schermata: i comandi del gioco, per esempio). Si vede solo nel menu
durante il gioco (prima il programma non c'è ancora). Scelta la riga (Invio, destra, A, clic o tocco), il menu si
chiude rendendo 100 + il numero dell'azione, `win_menu_gioco` fa girare `funzione` e riapre il menu sulla stessa riga:
niente menu uno dentro l'altro, e nel browser nessuna chiamata che si sospende a metà. Dentro `funzione`,
`win_schermata_mostra` funziona anche se il menu è stato aperto in gara (il gioco è già fermo: non lo ferma di nuovo).
Se il menu è stato aperto a metà di una chiamata del programma a Windows, `funzione` deve lasciare i registri com'erano.

**Dai menu del programma.** `win_menu_impostazioni()` apre lo stesso menu (con le azioni) da una schermata del programma,
fuori dal gioco vero e proprio: un solo pulsante, **Back** (o Esc), che torna lì; niente "Resume" e "Quit game".
`win_togli_valore(chiave, valore)` toglie una scelta che al progetto non serve dall'elenco di una voce (per esempio
"as the game" da "Screen shape"); il file delle impostazioni si legge dopo, quindi un valore tolto ma ancora salvato lo
cambia il progetto in `win_progetto_inizio` con `win_imposta`.

La riga in basso del menu di Tab ("Paused: ... Some changes apply from the next race.") è `win_menu_pausa`: un progetto in
cui tutto vale subito la cambia in `win_progetto_impostazioni()`.

Durante una partita il pulsante "Quit game" del menu di Tab può uscire solo dalla partita: `win_menu_partita()` dà il
nome ("Quit Race") o NULL fuori da una partita, e `win_menu_esci_partita()` la chiude, a menu chiuso (nel browser lo stesso).

**Mouse e ritaglio.** Con `win_gl_ritaglio` solo una parte dell'immagine 3D riempie la finestra, e il mouse la segue com'è sullo
schermo. Se il programma disegna già cursore e pulsanti schiacciati dentro quella parte (il modo panoramico di Ultim@te
Race Pro), `win_gl_ritaglio_mouse_intero(1)`: la parte di finestra del ritaglio vale per il mouse tutta l'immagine del
programma, e il cursore disegnato segue quello vero fino ai bordi.

**Schermate del progetto.** `win_schermata_mostra()` mostra, con lo stesso stile e il programma fermo, una
schermata descritta dal progetto (`win_schermata` in `winfinto.h`): barre da scegliere (un menu), scelte con
i loro valori in un riquadro (‹ valore ›, con una funzione chiamata a ogni cambio), un'immagine a destra,
pulsanti in basso. Con una tabella che cambia lunghezza (`righe_tabella`: spazio per almeno tante righe) la schermata resta della stessa misura. Il riquadro dell'immagine ha sempre la stessa misura (4:3), così la schermata non si sposta quando l'immagine cambia: l'immagine ci sta dentro intera, in mezzo, sul nero. Si ingrandisce a pixel netti se è piccola (fino a 128 di larghezza), liscia se è più grande, sia nel menu SDL sia nella pagina del browser (dove il riquadro è largo 240 pixel). Una scelta può essere invece un testo da scrivere (`testo`, `testo_max`: lettere dalla
tastiera, Backspace cancella, Invio passa alla riga dopo; dal pad non si scrive). Una scelta può avere un lucchetto
(`lucchetto`: 1 aperto, 2 chiuso; da chiuso sinistra e destra non cambiano il valore; Invio, A o un clic sul lucchetto
chiamano `conferma` della schermata, che decide) e una barra sotto il valore (`barra`: piena per scelto/(n-1), e il
valore si ferma agli estremi invece di fare il giro). Con `tasto` la schermata aspetta un tasto e ne rende il codice di Windows (per scegliere i tasti di un gioco).
Con `pad` aspetta un elemento del pad (vedi sotto, "Elementi del pad"): conta solo un elemento visto prima lasciato e poi premuto (il pulsante A con cui si è scelta la riga non vale finché non si lascia); Esc o il tasto Guide lasciano stare. Nel browser lo stesso con il Gamepad API (disposizione "standard").
Sotto le scelte può stare una tabella da leggere (`tabella`: righe con le colonne divise da tabulazioni, la prima fa
da intestazione). Si usa con tastiera, mouse e pad come il menu. Serve a rifare i menu di un gioco: il
progetto mostra le sue schermate, poi scrive le scelte nella memoria del programma e gli fa eseguire le sue
azioni. Il suono del programma non va in pausa (la musica dei suoi menu continua). Rende la barra o il pulsante scelto; -1 se non si può mostrare (senza tema, senza SDL, o nel browser senza `Module.webSchermata`). Nel browser la schermata è HTML (vedi "Schermate in HTML" sotto).

**Senza menu all'avvio.** `win_menu_iniziale = 0` in `win_progetto_impostazioni()`: con `--dati` il menu non
si apre più da solo prima del programma (resta la pagina di importazione, se i dati mancano); si apre con
Tab, con `win_apri_menu()` o con `--menu` (da lì si arriva anche a "Import data").


**Durante il gioco** il menu si apre con **Tab** (o con il tasto Guide del pad), con i pulsanti
"Resume" e "Quit game"; Tab o Start tornano al gioco da ovunque, Esc (o B) dai gruppi o dai pulsanti
(dalle voci di un gruppo torna prima ai gruppi). Il programma è fermo: l'orologio che
vede (`GetTickCount`, `QueryPerformanceCounter`, `rdtsc`, la musica del CD) non va avanti
(`win_pausa_us`, `win_orologio_us()`), il suono è in pausa, lo stato di OpenGL si salva e si
rimette (anche a metà di un'immagine 3D). Dopo il menu restano premuti solo i tasti tenuti già
prima e ancora giù; gli altri si rilasciano. Lo stesso per il pad: i pulsanti e la croce premuti nel
menu (A per "Resume", per esempio) il programma non li vede finché non si lasciano.
Alt+Invio, nel gioco o nel menu, cambia anche la voce "Full screen" (e il file delle impostazioni):
chiuso il menu, la finestra resta com'è. Le voci si applicano subito come nel menu iniziale; poi
si chiama `win_progetto_impostazioni_cambiate()` (facoltativa) perché il progetto riapplichi le
sue. Un progetto il cui gioco usa Tab può spegnerlo: `win_menu_in_gioco = 0`. Un progetto può anche aprirlo da sé con
`win_apri_menu()`, per esempio da una voce dei menu del gioco: si apre al prossimo giro degli eventi, come con Tab. Nel browser il menu
c'è se la pagina sa mostrarlo in HTML (`Module.webMenu`, vedi `web/menu.js`); se no Tab arriva al programma.

**Una pagina del progetto.** `win_pagina(titolo, sotto, righe, n_righe, pulsanti, n_pulsanti)` mostra una
pagina a tutta finestra con il programma fermo, come il menu di Tab (suono in pausa, tempo fermo, OpenGL
e tasti rimessi com'erano): una classifica, una scelta, un avviso. In una riga le colonne si separano
con `\t` e vengono allineate; una riga che comincia con `*` è in evidenza, una con `#` è
un'intestazione. Si usa con tastiera (frecce, Invio, Esc), mouse e pad; rende il numero del pulsante
scelto (Esc e B scelgono l'ultimo), o -1 se la pagina non si può mostrare (senza finestra SDL, o nel
browser senza `Module.webPagina`). Esempio: il campionato di Ultim@te Race Pro (`port/campionato.c` del suo progetto), che la
chiama da dentro una funzione del gioco sostituita.

### Forma dello schermo

`--formato F` dà alla finestra una forma diversa da quella dell'immagine del programma: `auto`
(quella dello schermo), `16:9`, `21:9`, `16:10`, `1.6`... La finestra resta alta come l'immagine
e si allarga; le immagini 2D stanno in mezzo con bande nere ai lati. Per la scena 3D un progetto
può dire, con `win_gl_ritaglio(x, y, l, h)`, quale rettangolo dell'immagine del programma deve
riempire la finestra (per esempio la fascia di un modo "cinemascope" del gioco); le immagini fatte
solo di scrittura diretta nello schermo (schermate di caricamento) restano intere.
`win_formato_effettivo()` dice la forma voluta, con `auto` già risolto.

### Qualità dell'immagine

| Opzione | Effetto |
|---|---|
| `--antialias N` | antialias della scena 3D con N campioni per pixel (2, 4, 8): si disegna in un'immagine fuori schermo, ridotta nella finestra a ogni scambio, quindi non dipende da quello che offre la finestra |
| `--gamma G` | gamma dell'immagine 3D finita, da 0.5 a 3 (1 = niente): `uscita = ingresso^(1/G)`, cioè nero e bianco restano dove sono e i toni scuri si schiariscono. Le schede 3dfx lo facevano in uscita con 1,3 se il programma non chiedeva altro (1,7 sulle prime Voodoo), quindi un gioco Glide che non chiama `grGammaCorrectionValue` senza questa opzione esce più scuro che nel 1998. Si applica solo alle immagini 3D, dopo l'antialias, copiando l'immagine in una texture e ridisegnandola con uno shader; nel menu è la voce "Gamma (3D)" e il progetto può cambiarne il valore di partenza con `win_voce_predefinita("gamma", "1.3")` |
| `--anisotropico N` | filtro anisotropico delle texture di Glide (2-16), se la scheda lo ha |
| `--mipmap` | mipmap fatte da OpenGL per le texture di Glide filtrate (non per quelle con la chiave di colore, che farebbero aloni) |
| `--filtro-2d pixel\|nitido\|morbido` | come si ingrandiscono le immagini 2D e le schermate di scrittura diretta: pixel netti, "nitido" (pixel interi, sfumato solo il confine fra due pixel), sfumato |

Le stesse voci sono nel menu iniziale. Il menu è in inglese; chiavi e valori nel file restano quelli
delle opzioni.

### Immagini al secondo

Il programma va veloce quanto può: lo strato non aspetta la sincronia verticale dello schermo.
Per vedere e cambiare la velocità (valgono per le immagini 3D):

| Opzione | Effetto |
|---|---|
| `--mostra-fps` | contatore delle immagini al secondo in alto a sinistra |
| `--fps-max N` | al massimo N immagini al secondo (attesa precisa, senza far girare a vuoto il processore) |
| `--sincronia` | aspetta la sincronia verticale (prima prova quella "adattiva", che non dimezza gli fps) |

Ogni 10 secondi di 3D il registro scrive quante immagini al secondo ci sono state.

**Provare un programma a fps che la macchina non raggiunge.** Con `--fps-finti N`, finché arrivano
immagini 3D l'orologio del programma (`GetTickCount`, `QueryPerformanceCounter`, `timeGetTime`,
`rdtsc`) non segue più quello del sistema: avanza di 1/N di secondo a ogni immagine. Il programma
crede di girare a N immagini al secondo esatte, anche se quelle vere sono 30 o 300, e due prove
uguali danno lo stesso risultato. Serve a scoprire che cosa cambia in un gioco con gli fps (fisica,
animazioni, attese contate in immagini) su una macchina lenta, senza scheda grafica o sotto Xvfb:

```
lavoro/avvio --glide --fps-finti 400 --scritture lavoro/scritture GIOCO.EXE
```

Il gioco a schermo va più lento o più veloce del vero (a 400 fps finti su una macchina che ne fa 50,
otto volte più lento): si legge il risultato dalla memoria o dal suo cronometro, non a occhio.
Senza immagini 3D da mezzo secondo (menu, caricamenti) l'orologio torna quello del sistema, così i
menu restano usabili. Un progetto che mostra le immagini per conto suo chiama `win_immagine_3d()`
a ogni immagine finita.

**Due prove identiche, bit per bit.** Con `WINFINTO_OROLOGIO=finto` nell'ambiente l'orologio del sistema
non entra più da nessuna parte: quello del programma parte da un valore fisso e avanza di 20
microsecondi a ogni lettura (più 1/N di secondo a immagine con `--fps-finti N`), la data è fissa, il
suono non apre nessun dispositivo e segue quell'orologio, e le attese interne (eventi, immagini 2D) si
contano su quello. Due prove con gli stessi ingressi fanno allora esattamente le stesse cose: si può
confrontare un'impronta della memoria fra due traduzioni dello stesso programma (per esempio con e
senza `--locali`) o fra due processori. `win_orologio_avanza`, se il progetto la imposta, è chiamata a
ogni avanzamento. A schermo non serve a niente: è per le prove senza finestra.

### Pad e joystick

Con `--sdl` i pad e i joystick collegati (fino a 4) diventano joystick di Windows, sia per le
funzioni di WINMM (`joyGetPosEx`) sia per DirectInput. Un pad che SDL riconosce (Xbox,
PlayStation, Switch Pro, 8BitDo e gli altri della sua banca dati) diventa un joystick classico,
come lo mostra Windows:

| Joystick di Windows | Pad |
|---|---|
| X | levetta sinistra; con la levetta al centro, anche la croce |
| Y | grilletto destro = su, sinistro = giù; oppure la levetta (`--pad-acceleratore`) |
| Z | grilletti: destro verso il minimo, sinistro verso il massimo |
| R (Rx), U (Ry) | levetta destra |
| POV | croce |
| pulsanti 1-10 | A, B, X, Y, LB, RB, Back, Start, levetta sinistra premuta, levetta destra premuta |

I grilletti sulla Y servono ai giochi di guida del 1998, che leggono "su" come acceleratore e
"giù" come freno: così si accelera con il grilletto destro e si sterza con la levetta, e la
levetta (o la croce) in su e in giù non fa niente. `--pad-acceleratore levetta` (voce "Accelerate
and brake" del menu) fa il contrario: la Y è della levetta e i grilletti restano solo sulla Z;
`insieme` li somma, come si faceva prima. Un
joystick che SDL non conosce come pad (volanti, cloche) passa così com'è: assi, pulsanti, croce; un volante
anche senza zona morta.
Le levette hanno una zona morta rotonda del 15% (`--pad-zona-morta N`). `--niente-pad` li
nasconde tutti. Il pad va collegato prima di avviare: molti giochi cercano i joystick una volta
sola, all'inizio (se lo si collega dopo, il registro lo segnala).

**Elementi del pad.** Per i giochi in cui ogni comando va assegnato liberamente (come un tasto), ogni
pulsante, grilletto e mezza levetta si legge anche da solo, da 0 a 1: `win_pad_elemento(e)` (il più alto fra i pad
collegati), `win_pad_elemento_nome(e)` ("A", "LT", "Left Stick Left"...), `win_pad_elemento_analogico(e)`.

| Elementi | |
|---|---|
| 0-9 | A, B, X, Y, LB, RB, Back, Start, pressione della levetta sinistra e della destra |
| 10-13 | croce: su, giù, sinistra, destra (qui solo come croce, non come levetta) |
| 14, 15 | LT, RT (da 0 a 1) |
| 16-19 | levetta sinistra: a sinistra, a destra, in su, in giù (con la zona morta) |
| 20-23 | levetta destra, nello stesso ordine |

Un joystick che non è un pad dà i primi 10 pulsanti, la croce e i primi quattro assi come le due levette. I pulsanti
nascosti dopo il menu durante il gioco valgono 0 anche qui finché non si lasciano.

**Volanti, pedaliere, leve (`win_manopola`).** Un pedale lasciato sta a un estremo del suo asse, non al centro come una
levetta: per questi dispositivi il programma usa le manopole. Una `win_manopola` è un asse fra due valori (riposo e
fondo), un pulsante (fino a 128) o una direzione della croce, di un dispositivo riconosciuto da marca e modello USB (o dal
GUID di SDL), non dal posto: volante e pedaliera separati vanno bene.

| Funzione | |
|---|---|
| `win_manopola_valore(m)` | da 0 a 1, ogni asse per conto suo, senza zone morte. Un asse mai mosso vale 0: certi pedali danno un valore falso finché non si toccano |
| `win_manopola_cerca_inizio()`, `win_manopola_cerca(cosa, corsa, ora, &m)` | la calibrazione: un pulsante conta appena premuto, un asse quando è andato lontano almeno `corsa` ed è tornato indietro, così si sanno fondo e riposo |
| `win_manopola_scrivi`, `win_manopola_leggi`, `win_manopola_nome` | una riga da salvare e rileggere; "Axis 3", "Button 5", "Hat Left" |
| `win_pad_a_parte[]` | gli id dei dispositivi usati così: non contano più negli elementi del pad |
| `win_menu_ingressi[]` | i pulsanti per i menu (su, giù, sinistra, destra, conferma, indietro, menu). Senza, un joystick che non è un pad usa croce, pulsante 1 e pulsante 2 |

Una schermata con `ingresso` (e `ingresso_cosa`, `ingresso_corsa`) aspetta una manopola; `ogni_giro` è chiamata prima di
ogni disegno, per mostrare i valori dal vivo. Nel browser per ora le manopole non si calibrano. Niente ritorno di forza.

**Volante finto per le prove**: `--volante-finto COPIONE`, come il pad finto (sotto). Quattro assi (sterzo, frizione,
acceleratore, freno; i pedali lasciati a 1, in fondo a -1), 40 pulsanti, una croce. Comandi: `sterzo=` (da -1 a 1),
`gas frizione freno` (da soli in fondo, o `gas=0.5`), `p1`...`p40`, `su giu sinistra destra`. Con `--volante-finto @FILE` i
comandi del momento, senza secondi, si rileggono dal file: lo si muove da un altro terminale (`echo gas,sterzo=-0.3 > FILE`).

**Pad finto per le prove** (serve SDL 2.24 o più recente): `--pad-finto COPIONE` crea un pad
virtuale mosso da un copione, per provare senza un pad vero e senza schermo:

```
avvio --pad-finto "70:rt;88:rt,lx=-1;95:ly=1;100:" ... PROGRAMMA.EXE
```

Il copione è una serie di passi `SECONDI:COMANDI` separati da `;`, con i secondi dall'avvio; ogni
passo vale fino al successivo, e uno vuoto lascia tutto. I comandi, separati da virgole:
`lx= ly= rx= ry=` (levette, da -1 a 1), `lt rt` (grilletti, da soli premuti a fondo, oppure
`rt=0.5`), `a b x y lb rb back start guida ls rs` (pulsanti; `guida` è il tasto centrale, che apre il
menu durante il gioco), `su giu sinistra destra` (croce). Il copione va avanti anche mentre il menu è aperto.

### Musica del CD

Molti giochi del tempo avevano la musica come tracce audio sul CD e la suonavano con i comandi
testuali di MCI (`mciSendStringA("play cdaudio from ... to ...")`). Con `--cd-audio` il CD audio
c'è, e la musica entra nel mescolatore insieme agli altri suoni:

```
avvio --cd-audio ~/giochi/gioco/audio ... PROGRAMMA.EXE      # cartella con un WAV per traccia
avvio --cd-audio ~/giochi/gioco/disco.cue ... PROGRAMMA.EXE  # immagine BIN/CUE
```

- **Cartella:** un file WAV per traccia; il numero della traccia è l'ultimo numero nel nome
  (`02.wav`, `track02.cdda.wav` come li scrive `cdparanoia -B`, `Gioco (Track 02).wav`). WAV PCM
  a 8 o 16 bit, mono o stereo, qualsiasi frequenza. Le tracce che mancano (di solito la 1, quella
  dei dati) contano come tracce di dati di 2 secondi. Se nella cartella c'è un `.cue`, vale quello.
- **Immagine BIN/CUE:** il `.cue` con i suoi file `BINARY` (settori grezzi da 2352 byte, uno o uno
  per traccia) o `WAVE`; le posizioni sono quelle del disco.
- Altri formati (FLAC, OGG, MP3) si convertono prima: `ffmpeg -i 02.flac 02.wav`.
- `--cd-volume N`: volume in percento (100).
- `--suono-volume N`: volume degli altri suoni del programma (DirectSound), in percento (100). Se il programma suona
  anche la musica con DirectSound, il progetto segna quel buffer con `win_suono_musica(oggetto, 1)`: segue `--cd-volume`.

Comandi: `open` (anche `open x type cdaudio alias y`), `close`, `set` (`time format milliseconds`,
`tmsf`, `msf`; `audio all off/on`), `status` (`number of tracks`, `length`, `position`, `mode`,
`media present`, `ready`, `current track`, `type track`, `time format`, `start position`), `play`
(`from`, `to`), `seek`, `stop`, `pause`, `resume`; con `notify` arriva `MM_MCINOTIFY` alla
finestra. Senza `--cd-audio` il CD audio non c'è (`open` risponde errore 263), come prima.

### Distribuire il programma: dati importati, AppImage, Windows

Il programma tradotto si può dare già compilato, senza i dati del gioco: li importa chi gioca dal
suo disco. Il progetto li descrive in `win_progetto_impostazioni()`:

```c
win_importa = (win_importazione){
    .nome_dati = "mio-gioco",                 /* ~/.local/share/mio-gioco, %APPDATA%\mio-gioco */
    .cartella = "MIO GIOCO",                  /* cartella del programma sul CD ("" = radice) */
    .eseguibile = "GIOCO.EXE",
    .sha1 = "...",                            /* impronta dell'eseguibile per cui vale la traduzione */
    .versione = "the CD release of 1998",     /* per i messaggi (in inglese, come il menu) */
    .copia = { "DATI", "SUONI", "CONFIG.INI" },          /* file e cartelle da copiare */
    .richiesti = { "DATI/GRANDE.BIN", "CONFIG.INI" },    /* senza questi non si parte */
};
```

Se allora si avvia `avvio` senza il nome del programma, tutto viene dalla cartella dei dati
(`--dati DIR` per un'altra): il programma, il CD (`D:`), le scritture, la musica, le impostazioni e
il registro. Se i dati mancano si apre la pagina **Import game data** (con SDL): dischi trovati da
soli, un esploratore di cartelle e immagini, un percorso da scrivere, o una cartella o un'immagine
trascinata sulla finestra. Il menu iniziale ha il pulsante **Import data** per rifarla.

| Sorgente | Cosa si importa |
|---|---|
| cartella (CD montato, sua copia, gioco installato) | i file; su Linux anche le tracce audio, se è il CD vero (`/dev/sr0`) |
| `.iso`, `.bin`/`.img` grezza (2352 byte, MODE1 o MODE2 forma 1), `.cue` | i file (nomi lunghi Joliet se ci sono); dal `.cue` anche le tracce audio |
| `.zip` con dentro la cartella del gioco, un `.iso` o un `.cue` con i suoi `.bin` (anche dentro cartelle che fanno solo da involucro) | si scompatta in `DATI/zip-temporaneo` (deflate o senza compressione, anche zip64; niente zip cifrati), si importa da lì come sopra e la cartella si cancella; ogni file si controlla con il suo CRC |
| cartella di WAV numerate, `.cue` di solo audio | solo la musica |

Prima di aprire la finestra (pagina di importazione, menu) `avvio` **tiene da parte** le zone del
programma: eseguibile, stack, memoria dinamica, file mappati (`win_prenota`). Il driver della scheda
video, creando il contesto OpenGL, può prendersi memoria bassa: senza prenotazione la si trovava
occupata al momento di caricare il gioco. Una zona prenotata non costa memoria vera.

Disposizione: `DATI/cd/CARTELLA/...`, `DATI/musica/NN.wav`, `DATI/scritture/`,
`DATI/impostazioni.txt`, `DATI/registro.txt`. Da riga di comando: `avvio --importa SORGENTE`.

Pacchetti (strumenti in questa cartella):

- **AppImage per Linux.** `sdl2_statica.sh CARTELLA` compila una SDL2 statica (X11, Wayland e audio
  restano caricati a richiesta), `costruisci --sdl-statica CARTELLA/bin/sdl2-config` la collega
  dentro (il programma chiede al sistema solo libc, libm e libGL), e `appimage.py` fa l'AppImage
  (serve appimagetool):

  ```
  python3 appimage.py lavoro/avvio -o Gioco-x86_64.AppImage --nome mio-gioco --titolo "Mio gioco" --icona icona.png
  ```

  Con `--aggiungi FILE` si mettono altri file in cima (licenze, `recomplauncher.json`), e `--tar
  USCITA.tar.gz` scrive anche la stessa cartella in un archivio (si avvia con `AppRun`). Alla fine dice la
  glibc che serve: di norma quella del sistema su cui si compila, ma con `--sdl-statica` su x86-64
  `winfinto_glibc.c` rimpiazza le poche funzioni nuove (sscanf e strtol del C23, fmod, strlcpy...) e
  l'eseguibile parte già con la **glibc 2.34** (Ubuntu 22.04, Mint 21, Debian 12, Steam Deck).
- **Windows a 64 bit.** `costruisci --windows --sdl-statica .../x86_64-w64-mingw32/bin/sdl2-config`
  con mingw-w64 e la SDL2 per mingw (`SDL2-devel-...-mingw.tar.gz`). Il programma tradotto sta agli
  indirizzi originali come su Linux: in un processo Windows a 64 bit l'eseguibile e le DLL stanno sopra
  i 4 GB. Le parti di Linux (mmap, segnali, `fnmatch`) hanno la loro versione in `winfinto_win32.c`; le
  funzioni di OpenGL oltre la 1.1 si chiedono al driver (`winfinto_gl.h`). Il linker di mingw non trova
  una funzione debole da un altro file: `costruisci` scrive `deboli.h`, e restano deboli solo le
  funzioni predefinite che qualcuno sostituisce davvero (macro `WIN_DEBOLE(nome)` e `WIN_BASE`).
  Per provarlo con Wine qui serviva un ambiente pulito (`env -i PATH=/usr/bin:/bin HOME=... wine ...`).
  **Memoria spostata (`--memoria-spostata`).** Di norma il programma vive ai suoi indirizzi originali
  (0x400000 e su). Sotto Proton, prima ancora che il programma parta, lì ci sono già memoria e file di
  sistema (tabelle `.nls`), e non si possono togliere. Con `--memoria-spostata` il C si compila con
  `-DX86_MEM_SPOSTATA` e all'avvio `win_prenota()` sceglie: se le zone principali (eseguibile, stack,
  memoria dinamica) sono libere, la base resta 0 e tutto è come prima; se no, tutta la memoria del
  programma (4 GB di indirizzi, senza memoria vera) va in un posto libero più in alto, allineato a 4 GB.
  Il registro lo dice ("Memoria: agli indirizzi originali" o "...il programma sta a 0x...").
  `WINFINTO_MEMORIA=alta` o `bassa` la sceglie a mano (per le prove). Funziona anche su Linux: per
  esempio sotto valgrind, che carica il nostro eseguibile proprio a quegli indirizzi.
  Costo misurato su Ultim@te Race Pro: codice tradotto il 6% più grande, nessuna differenza misurabile
  in gara (immagini al secondo e tempo di calcolo per immagine) né nel filmato.
  Nel codice: `P()`, `S()`, `G()` e `OS_H()` passano dalla base; il resto del Windows finto non usa mai
  un indirizzo del programma come puntatore senza di loro.
  **Errori su Windows.** Il programma non ha console: prima un errore lo chiudeva senza dire niente e il
  registro restava vuoto (si scriveva tutto solo alla fine). Ora ogni riga del registro si scrive subito,
  e l'errore che ferma il programma compare anche in una finestra, con il percorso del registro (non con
  `--secondi` né con la variabile `WINFINTO_SENZA_AVVISI`, per le prove automatiche). Anche gli errori
  dell'avvio (memoria agli indirizzi del programma occupata, eseguibile illeggibile) vanno nel registro.
  **OpenGL:** serve la 3.0. Con un driver più vecchio (per esempio l'OpenGL 1.1 di Windows in una
  macchina virtuale senza accelerazione 3D) il programma si ferma subito con un messaggio che lo dice;
  in quel caso si può mettere accanto all'eseguibile l'`opengl32.dll` di Mesa (llvmpipe, dal progetto
  mesa-dist-win), che disegna con il processore: dalle versioni recenti servono **due** file, `opengl32.dll`
  e `libgallium_wgl.dll` (della cartella `x64`). Con Wine si prova con `MESA_GL_VERSION_OVERRIDE=1.1`.
  **Memoria occupata.** Se una zona del programma non si prenota, il messaggio dice chi la occupa
  (su Windows: tipo di memoria, libreria o file; su Linux: le righe di `/proc/self/maps`). Quando
  l'eseguibile non è ancora noto (dati da importare) dalla zona 0x400000-0x0e000000 si prenotano solo
  i pezzi liberi: sotto Proton qualcosa sta già lì, e non è detto che sia dove va l'eseguibile.

**RecompLauncher (e altri launcher).** Il programma si prepara e parte senza domande:

- `--dati=DIR --prepara --importa=SORGENTE` importa senza finestra e scrive sull'uscita righe `progress 0.40
  Copying game files`; se la copia non va bene `wrong-input game MOTIVO` e codice 2; se il guasto non è della
  copia (disco pieno...) il messaggio e codice 1. Senza `--importa` controlla solo che i dati ci siano già
  (dopo un aggiornamento): codice 0.
- Ogni opzione si può scrivere anche `--nome=valore`.
- Con la variabile `RECOMPLAUNCHER` il registro va in `DATI/logs/game.log` (più i due di prima) e con
  `RECOMPLAUNCHER_MODE=bigpicture` si parte a schermo intero; `RECOMPLAUNCHER_DATA` è la cartella dei dati
  se manca `--dati`.

Un `recomplauncher.json` completo si fa con `prepare` e `start` che nominano lo stesso programma; le impostazioni
(`impostazioni.txt`) il launcher le sa modificare come `ini` senza sezioni.

### Codice compilato sul PC di chi gioca (modo libreria)

Il programma tradotto contiene il codice del gioco tradotto in C: distribuirlo vuol dire distribuire,
sotto altra forma, il codice di chi ne ha i diritti. Con il **modo libreria** il pacchetto non lo contiene:
il codice si traduce e si compila sul computer di chi gioca, dalla sua copia del gioco, una volta sola
(come fanno altre ricompilazioni, per esempio quelle che usano RecompLauncher).

```
python3 winfinto.py costruisci GIOCO.EXE mio1.c ... -o lavoro --ingressi ingressi.txt --glide --codice-separato
```

lascia in `lavoro/`:

- `avvio`: il programma, **senza** il codice tradotto (il Windows finto, le funzioni del progetto, il ponte);
- `libreria.json`: quello che serve per rifare la libreria altrove (impronta SHA-1 dell'eseguibile, ingressi,
  funzioni riscritte dal progetto, memoria spostata, sistema, l'impronta della traduzione);
- `tradotto.so` (`tradotto.dll` con `--windows`): la libreria fatta qui con gcc (o mingw-w64), per le prove.

`avvio` carica la libreria all'avvio, prima del programma: da `--codice FILE`, dalla variabile `WINFINTO_CODICE`,
oppure da `DATI/codice/` (con i dati importati). Codici d'uscita: 10 libreria che manca, 11 libreria di un'altra
traduzione o che non si apre, 12 copia del gioco sbagliata durante la preparazione.

**Come si parlano programma e libreria.** Solo con due tabelle di indirizzi (vedi `x86_a_c.py`, "Modo
libreria"): le *esterne* (funzioni importate, `x86_eccezione` e le altre di x86rt.h, le funzioni del gioco
che il progetto riscrive) e le *interne* (`x86_chiama`, tutte le funzioni tradotte, le `_originale` di quelle
riscritte). La CPU (`X`) vive nella libreria, che si compila con `-fvisibility=hidden` (accesso diretto, niente
tabelle); il programma la usa tramite un puntatore (`-DX86_CPU_ESTERNA`: `X` diventa `(*x86_X)`). L'ordine
delle tabelle viene dalla traduzione, quindi l'**impronta** (sha1 degli elenchi più le opzioni) deve essere
uguale sui due lati, e anche la misura di `x86_cpu`: se no la libreria non si collega e il programma dice
"va preparato di nuovo". La libreria non ha bisogno di nient'altro: libc e libm su Linux (solo simboli
GLIBC_2.2.5 con zig), la UCRT su Windows. Le librerie di sistema (SDL, OpenGL) restano nel programma.

**La libreria sul PC di chi gioca: `prepara.py`.** Traduce l'eseguibile importato e compila
`DATI/codice/tradotto.so|dll` con zig, in parti compilate in parallelo, scrivendo righe `progress 0.42 Compiling
the game code (3/8)`; `DATI/codice/impronta.txt` si scrive solo alla fine (e si toglie prima di cominciare), e
se c'è già con la stessa impronta non rifà niente. Non si lancia a mano: lo lancia `avvio`, dalla cartella
`prepara/` accanto a sé (o da `WINFINTO_PREPARA`):

- con `--prepara` (RecompLauncher): prima l'importazione dei dati (righe `progress` da 0 a 0,2), poi la
  preparazione del codice (da 0,2 a 1); `wrong-input game ...` se la copia non va; registro in
  `DATI/logs/preparazione.txt`;
- all'avvio normale, se i dati ci sono ma il codice manca o è di un'altra traduzione: pagina **Preparing the
  game** con la barra (`win_pagina_attesa`), poi il gioco parte.

La cartella `prepara/` la mette insieme `cartella_prepara.py`:

```
python3 cartella_prepara.py --congela -o dist                       # prepara.py con PyInstaller (questo sistema)
python3 cartella_prepara.py --sistema linux --descrittore lavoro/libreria.json \
    --prepara dist/prepara --zig $(python3 -c "import ziglang, os; print(os.path.dirname(ziglang.__file__))") \
    -o lavoro/prepara
```

Dentro: il programma impacchettato con PyInstaller (Python, capstone, traduttore: circa 30 MB), zig ridotto
alle parti che servono per quel sistema (glibc o mingw, intestazioni, `std` e `compiler_rt`: circa 230 MB,
70 compressi), `x86/x86rt.h` e `libreria.json`. `prepara/versione.txt` è l'impronta dei sorgenti che decidono la
traduzione (`prepara.py`, `winfinto.py`, `pe.py`, `interfacce_directx.py`, `x86_a_c.py`): una cartella fatta
da sorgenti diversi da quelli di chi impacchetta viene rifiutata. PyInstaller non impacchetta per Windows da
Linux: lo fa il workflow `.github/workflows/prepara-windows.yml` (artefatto `prepara-windows`, a ogni push che
cambia quei sorgenti, o a mano). zig per Windows: il pacchetto `ziglang` di PyPI per `win_amd64`
(`pip download ziglang --platform win_amd64 --only-binary=:all: --no-deps`, poi si scompatta il `.whl`).
Nell'AppImage la cartella va accanto al programma, in `usr/bin/` (`appimage.py --accanto lavoro/prepara`); nello
zip per Windows accanto all'`.exe`.

Prove su Ultim@te Race Pro (nota 68 del progetto), su un computer a 2 processori: traduzione e compilazione
con zig in circa 80 secondi (Linux) e 2 minuti la prima volta su Windows (zig compila anche la sua libreria C);
menu e gara uguali alla versione con il codice dentro, anche con Wine. La libreria Windows fatta con zig
all'inizio sbagliava (DirectDraw rifiutava le superfici): `rintl` della libreria C di zig per Windows non guarda
la parola di controllo dell'x87, e il gioco arrotonda verso lo zero. Ora x86rt.h usa le istruzioni x87
(`frndint`, `fsqrt`, `fscale`, `fprem`) invece della libreria matematica.

I pad si leggono solo tramite il sistema (evdev su Linux): la SDL ha HIDAPI spento, perché con
HIDAPI certi pad (per esempio gli Xbox via USB) comparivano due volte, con quello del sistema muto.
Chi lo vuole: variabile d'ambiente `SDL_JOYSTICK_HIDAPI=1`.

### Nel browser (WebAssembly)

`costruisci --web` compila tutto con Emscripten per il browser: `avvio.js` e `avvio.wasm`, da
caricare in una pagina con una `<canvas id="canvas">` (un esempio è la pagina di prova di
Ultim@te Race Pro, `port/web/index.html` del suo progetto). `--opzione-web=...` passa altre
opzioni al collegamento (per esempio `--opzione-web=--profiling-funcs` per vedere i nomi delle
funzioni nel profilo del browser).

```
python3 winfinto.py costruisci GIOCO.EXE mio.c -o lavoro/web --glide --web
```

Serve Emscripten (provato con la 4.0.0; con emsdk: `./emsdk install 4.0.0 && ./emsdk activate 4.0.0
&& source ./emsdk_env.sh`). La SDL2 è quella di Emscripten (`-sUSE_SDL=2`), che la prima volta la
scarica da GitHub. Il C tradotto si compila con `-O2` (un paio di minuti) e la traduzione è tenuta
a parte da quella per Linux (l'impronta lo sa).

Come funziona:

- **Memoria.** In WebAssembly un puntatore è un indirizzo a 32 bit della memoria lineare: il
  programma tradotto usa i suoi indirizzi come sono. La parte bassa della memoria, fino a
  `WEB_FINE_ZONE` (576 MB, in `winfinto_os.h`), è sua: eseguibile, memoria dinamica (512 MB),
  pila, file mappati. Il nostro codice C, la sua pila e la sua memoria stanno sopra
  (`-sGLOBAL_BASE`). Il browser occupa davvero solo le pagine usate.
- **x87 in double.** In WebAssembly `long double` è a 128 bit calcolato in software, lentissimo:
  `x86rt.h` usa `double` (tipo `x86_fl`), cioè 53 bit di mantissa invece di 64, come un x87
  con la precisione a 53 bit che Windows imposta all'avvio. L'arrotondamento all'intero segue la
  parola di controllo a mano (WebAssembly non cambia modo di arrotondamento).
- **Il ciclo del programma.** Il browser disegna e legge i tasti solo quando il programma gli
  restituisce il controllo. Con JSPI (JavaScript Promise Integration, `-sJSPI`) la pila di
  WebAssembly si sospende: a ogni immagine finita fino al fotogramma successivo del browser
  (`os_web_fotogramma`), e, se il programma lavora da più di 8 ms senza mostrare niente, ogni 32
  chiamate a Windows (`os_web_respira`: chi aspetta un tasto o la fine di un suono lo fa chiamando
  Windows in un ciclo). `Sleep` aspetta davvero, lasciando lavorare il browser.
- **Immagine 3D a parte.** Il browser mostra la tela ogni volta che riprende il controllo, anche a
  metà immagine: l'immagine 3D si fa sempre in un framebuffer a parte (con l'antialias, se
  chiesto) e si copia sulla tela solo quando è finita.
- **OpenGL vecchio su WebGL 2.** `winfinto_gles.c` rifà quello che manca a WebGL 2 (OpenGL ES
  3.0): `glBegin`/`glEnd` (con i quadrilateri), le matrici e `glOrtho`, `glPushAttrib`, gli stati
  fissi (`GL_TEXTURE_2D`...), e riscrive gli shader GLSL 1.20 in GLSL ES 1.00 (`gl_Vertex`,
  `gl_Color`, `gl_MultiTexCoord0/1` diventano attributi). Gli strati SDL non cambiano.
- **File.** Il programma vede il file system di Emscripten: la pagina ci mette i file del gioco
  (`Module.FS`) prima di chiamare `Module.callMain(argomenti)` (il programma non parte da solo:
  `-sINVOKE_RUN=0`).

- **File a richiesta.** Prima di cercare un file in una cartella collegata, il programma chiama
  `Module.webFile(radice, resto)`, se la pagina l'ha definita: `radice` è la cartella vera
  (`/cd/GIOCO`) e `resto` il percorso alla maniera di Windows (`\\BNK\\PISTA1.BD`). Se la pagina
  restituisce una Promise, il programma aspetta: così la pagina scrive il file in `Module.FS` solo
  quando serve, invece di caricare tutti i dati all'avvio. Non vale per gli elenchi di cartelle.
- **La pagina.** In [`web/`](web/README.it.md) ci sono i pezzi per una pagina indipendente: lettura dei
  file dal CD di chi gioca (ISO, BIN/CUE, zip), deposito nel browser, tasti sullo schermo, menu e pagine in HTML.
- **Menu e pagine in HTML.** Se la pagina definisce `Module.webMenu` e `Module.webPagina` (lo fa `web/menu.js`),
  il menu iniziale (`--menu`), quello durante il gioco (Tab, Guide del pad, o `Module._web_apri_menu()` da un
  pulsante della pagina) e le pagine del progetto (`win_pagina`) non si disegnano con WebGL: le voci e le righe
  passano alla pagina in JSON e il programma resta fermo (JSPI) finché non si sceglie un pulsante, con tempo e
  suono fermi come sul PC. Ogni valore cambiato torna con `Module._web_imposta(chiave, valore)`, che lo applica
  e lo salva nel file delle impostazioni. Nel browser non ci sono le voci "Full screen" e "Vertical sync"
  (le decide la pagina).
- **Schermate in HTML.** Se la pagina definisce anche `Module.webSchermata` (lo fa `web/menu.js`), `win_schermata_mostra`
  passa la schermata alla pagina in JSON (barre, scelte, pulsanti, tabella, immagine e sfondo come indirizzi nella memoria,
  RGBA) e il programma resta fermo; la musica continua come sul PC. Mentre è aperta, la pagina chiama
  `_web_schermata_valore(r, n)`, `_web_schermata_testo(r, testo)` e `_web_schermata_conferma(r)`, che chiamano
  `cambiata` e `conferma` del progetto, poi rilegge tutto con `_web_schermata_stato()` (JSON) e rimostra la
  schermata; uscendo, `_web_schermata_fine(fuoco, tasto)`. Quelle funzioni girano con la pila principale sospesa:
  mentre girano `os_web_senza_cedere` impedisce al programma di sospendersi di nuovo (`os_web_respira`,
  `os_web_fotogramma`, `Sleep` tornano subito), perché una chiamata che non è "promising" non può sospendersi.

Per la pagina: `Module.web3d` dice se l'ultima immagine era 3D, e `Module.onWeb3d(si)` viene chiamata quando cambia (per esempio per mostrare i comandi sullo schermo solo in gara). Per le prove: `Module.webFotogrammi` (immagini mostrate), `Module.webLavoroMs`
(millisecondi passati nel programma, senza le attese), `Module._web_stato(0/1/2)` (il mouse come lo
vede il programma: x, y, tasti).

Browser: serve JSPI, cioè Chrome ed Edge dalla 137 (anche su Android), Samsung Internet 30,
Firefox dalla 153; Safari e iOS non ancora.

### Limiti

- ARM a 32 bit (Linux): provato in emulazione con zig e una SDL2 statica; il programma va collegato a un indirizzo fisso alto
  (`-no-pie -Wl,--image-base=0x70000000`), perché la memoria del programma originale sta sotto 0x40000000. `costruisci` non lo fa da solo.
- Linux x86-64, Windows a 64 bit e browser (WebAssembly con JSPI); su Linux il programma va compilato
  a posizione indipendente (`-fPIE -pie`, lo fa `costruisci`), perché l'immagine del gioco occupa i
  suoi indirizzi originali.
- Nel browser: niente pila delle funzioni nei messaggi d'errore, niente pagina di importazione
  (i file li mette la pagina), niente CD vero; l'x87 lavora in double.
- Su Windows: la pila delle funzioni nei messaggi d'errore non c'è; i percorsi con caratteri non
  ASCII probabilmente non funzionano; la musica non si legge dal CD vero (solo BIN/CUE o WAV);
  `--importa` non stampa niente (il programma non ha una finestra di testo).
- Un thread solo: `CreateThread` non c'è, le sezioni critiche non fanno niente.
- Senza `--sdl` niente si vede né si sente: le immagini si salvano su file, il suono non parte.
- La finestra mostra solo schermi a 16 bit; le palette (schermi a 8 bit) non ci sono ancora.
- Il mouse si legge con i messaggi e con `GetCursorPos`; il mouse di DirectInput non c'è.
- Direct3D non c'è; Glide sì (`--glide`), con i limiti scritti sopra.
- Senza `--sdl` nessun joystick risulta collegato (un progetto può riempire `win_pad[]` da sé).
- Niente vibrazione né effetti di forza (`CreateEffect` resta finto).
- Le funzioni con un numero variabile di argomenti (`wsprintfA`) vanno scritte a mano.
- Musica del CD: solo `mciSendStringA` (non `mciSendCommandA`), solo il dispositivo `cdaudio`;
  niente controllo del volume da parte del programma (`auxSetVolume`).

## interfacce_directx.py

```
python3 interfacce_directx.py                       (elenco delle interfacce)
python3 interfacce_directx.py IDirectDrawSurface    (metodi con lo spostamento)
```

Contiene `IDirectDraw` (anche 2), `IDirectDrawSurface` (anche 2 e 3), `IDirectDrawPalette`,
`IDirectDrawClipper`, `IDirectSound`, `IDirectSoundBuffer`, `IDirectInput`, `IDirectInputDevice`
(anche 2), `IDirectPlay` (2 e 3), `IDirect3D`. Le versioni successive di un'interfaccia aggiungono
metodi in fondo, quindi una tabella sola vale per tutte. Mancano le interfacce di Direct3D per il
disegno (device, viewport, execute buffer).

`ARGOMENTI` dà, per le stesse interfacce tranne DirectPlay, il numero di argomenti di ogni metodo
(senza contare l'oggetto): lo usa `winfinto.py`. `IDirectDraw2` ha una voce sua perché
`SetDisplayMode` passa da tre a cinque argomenti.

## Scoperte

**Codice automodificante nei renderer software.** In Ultim@te Race Pro la sezione `.text` è scrivibile
e 233 operandi vengono riscritti, tutti in una zona di circa 9.000 istruzioni: sono i cicli interni
del disegno dei poligoni, dove prima di ogni poligono vengono "stampate" le costanti al posto del
segnaposto `0x12345678`. Cercare quel valore nel disassemblato è un modo rapido per trovare zone simili.

**Renderer caricati a richiesta.** Lo stesso gioco non importa Glide: carica `GLIDE2X.DLL` (3dfx) e
`SGL.DLL` (PowerVR) con `LoadLibrary` e ne cerca le funzioni per nome. L'elenco dei nomi dice
esattamente quali funzioni andrebbero riscritte per sostituire quella libreria.

**Le chiamate di creazione sono poche.** `DirectDrawCreate`, `DirectSoundCreate`, `DirectInputCreateA`
compaiono una volta sola: gli oggetti nascono in un punto e vengono tenuti in variabili globali o in
una struttura, e questo rende praticabile sostituirli.

**Un gioco del 1998 tradotto in C parte davvero.** Ultim@te Race Pro, tradotto con `x86_a_c.py` e
collegato a `winfinto`, supera l'avvio del runtime, crea la finestra, apre il suo archivio dei dati,
riconosce la scheda 3dfx finta, mostra il filmato iniziale e i menu, risponde a mouse e tastiera,
salva le impostazioni ed esce pulito dai titoli di coda: 74 milioni di chiamate a Windows in
mezzo minuto, con 140 funzioni scritte da noi.

**Far girare il programma trova gli errori che il confronto a funzioni isolate non vede.** La
prima immagine JPEG faceva saltare il gioco a un indirizzo senza senso: `call [esp+0x58]` leggeva
la destinazione dopo aver messo sullo stack l'indirizzo di ritorno, cioè dalla casella accanto. Nel
confronto con l'emulatore le chiamate sono finte e l'errore non si vedeva; la pila delle funzioni e
un debugger sul programma tradotto l'hanno trovato in pochi minuti.

**Glide si traduce in OpenGL quasi parola per parola.** Ultim@te Race Pro usa 45 funzioni di
Glide; con lo strato su OpenGL la gara si gioca, con nebbia, trasparenze, cruscotto e mappa, a
più di 80 immagini al secondo anche su un OpenGL solo software (llvmpipe). Le risposte finte di
prima ("riuscito", senza fare niente) bastavano già a far girare tutta la gara al buio: il gioco
non controlla quasi mai quello che Glide restituisce.

**Un joystick finto blocca la gara.** Con `joyGetDevCapsA` e `joyGetPosEx` che rispondevano
"riuscito", il gioco credeva di avere un joystick collegato; ora rispondono "nessun driver" e
"scollegato". Adesso un joystick c'è davvero solo se c'è un pad.

**La fisica di Ultim@te Race Pro dipende dalle immagini al secondo, sopra le 100.** Il cronometro
no: il gioco misura il tempo fra un'immagine e l'altra. Ma la fisica avanza a passi di 10 ms al
massimo, e con passi più corti dà risultati diversi: sopra i 100 fps ogni immagine è un passo solo,
più corto, e l'auto accelera meno (a 165 fps il 15% in meno, a 400 la metà). Con `--fps-max 20` e
30 non si vedeva; l'ha mostrato `--fps-finti`. Il progetto la corregge con passi fissi di 10 ms
(nota 25 del progetto).

**La musica di Ultim@te Race Pro è una traccia sola.** Il gioco apre `cdaudio`, chiede posizione e
lunghezza della traccia 2 e la suona da lì alla fine; per ripeterla mette una sveglia
(`SetTimer`) lunga quanto la traccia, che la fa ripartire, fino a 10.000 volte. Non usa `notify`
e non controlla mai a che punto è: basta che posizione e durata siano coerenti.

**Lo stesso gioco legge il joystick in due modi.** Ultim@te Race Pro chiede a WINMM se c'è un
joystick (`joyGetPosEx`), ma in gara lo legge con DirectInput:
`EnumDevices` per trovarlo, il formato `c_dfDIJoystick`, assi da -1000 a 1000. Con solo WINMM il
joystick risultava collegato ma in gara non succedeva niente. Leggere il formato dei dati che il
programma passa a `SetDataFormat` (invece di supporre `DIJOYSTATE`) fa funzionare anche i
formati fatti a mano.

**Un clic può durare meno di un giro del programma.** Il gioco legge il mouse con `GetCursorPos`
e `GetAsyncKeyState`: se pressione e rilascio arrivano insieme, lo stato "premuto adesso" non lo
vede nessuno. Serve anche il bit basso di `GetAsyncKeyState`, "premuto dall'ultima volta".

**`QueryInterface` decide quanti argomenti ha un metodo.** Il gioco crea `IDirectDraw`, chiede
`IDirectDraw2` e poi chiama `SetDisplayMode` con cinque argomenti: se l'oggetto finto resta il
primo, lo stack si sbilancia di otto byte e il guasto compare molto dopo, come un registro salvato
che torna sbagliato.

**Il codice d'errore di `LoadLibrary` conta.** Per cercare la scheda PowerVR il gioco carica
`SGL.DLL` e considera normale solo l'errore 1157 (`ERROR_DLL_NOT_FOUND`, quello di Windows 9x): con
qualsiasi altro codice (126 sui Windows della famiglia NT) mostra il messaggio "3D Accelerator
Mismatch".

**I menu passano da DirectDraw anche con la scheda 3dfx.** Schermate e filmati vengono disegnati
su superfici di DirectDraw, convertendo i pixel a mano fra superfici a 24 e a 16 bit con `Lock`.

## Dopo la ricognizione

Per la ricompilazione statica (tradurre il codice in C e verificarlo funzione per funzione) vedi
[`cpu/x86/`](../../cpu/x86/), che usa `pe.py` per leggere l'eseguibile.
