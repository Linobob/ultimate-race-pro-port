# cpu/x86 — da x86 a 32 bit a C (ricompilazione statica)

*[English](README.md)*

Strumenti per portare su sistemi moderni il codice di vecchi programmi x86 a 32 bit di cui non
esistono i sorgenti: il codice macchina viene tradotto in C istruzione per istruzione, e la
traduzione viene verificata contro l'originale senza mai avviare il programma.

**Stato:** prototipo. Nato per il port di Ultim@te Race Pro (Kalisto, 1998, Visual C++), su cui è
stato provato; fuori da quel gioco non è ancora stato usato. Legge eseguibili Windows PE tramite
[`sistemi/windows/pe.py`](../../sistemi/windows/).

| Tool | Cosa fa |
|---|---|
| `x86_a_c.py` [R][L] (dip.: capstone) | Traduce funzioni x86 a 32 bit in C; conta quante funzioni di un eseguibile sa tradurre e perché le altre no. |
| `confronta_x86.py` [R][L] (dip.: capstone, unicorn, gcc; Linux x86-64) | Verifica la traduzione: esegue ogni funzione originale in un emulatore e il C compilato con gli stessi ingressi, e confronta registri, x87 e memoria. |
| `x86rt.h` | Il supporto che il C prodotto include: registri, memoria, stack, x87. |

Installazione delle dipendenze (Linux Mint): `pip install capstone unicorn` e `sudo apt install gcc`.
I file dei giochi non fanno parte del repository.

## Come è fatto il C prodotto

```c
void f_401010(void)
{
    unsigned zf = 0;
    /* 401010: xor eax, eax */
    { uint32_t a = EAX, b = EAX; uint32_t r = a ^ b; EAX = r; }
    /* 401012: mov ecx, dword ptr [esp + 4] */
    ECX = M32(ESP + 0x4u);
L_401016:
    /* 401016: add eax, ecx */
    { uint32_t a = EAX, b = ECX; uint32_t r = a + b; EAX = r; }
    /* 401018: dec ecx */
    { uint32_t a = ECX; uint32_t r = a - 1; zf = r == 0; ECX = r; }
    /* 401019: jne 0x401016 */
    if (!zf) goto L_401016;
    /* 40101b: ret 4 */
    { ESP += 8; return; }
}
```

- Una funzione C senza argomenti per ogni funzione originale, con l'indirizzo nel nome.
- **Registri** in una variabile globale (`X`), con i nomi di sempre (`EAX`, `AX`, `AL`, `AH`...).
- **Stack originale** nella memoria del programma, mosso da `ESP` come nell'originale: gli argomenti
  si passano con `PUSH32`, la `call` mette sullo stack lo stesso indirizzo di ritorno dell'originale,
  `ret n` toglie gli stessi byte. Il contenuto dello stack resta identico byte per byte.
- **Memoria agli indirizzi originali**: `M32(a)` usa l'indirizzo così com'è. Funziona compilando a
  32 bit, oppure a 64 bit mappando l'immagine del programma al suo indirizzo (sotto i 4 GB); per
  metterla altrove basta ridefinire `X86_MEM` (vedi `x86rt.h`), oppure compilare con `-DX86_MEM_SPOSTATA`:
  allora ogni indirizzo è `x86_mem_base` più l'indirizzo originale, con la base scelta all'avvio dal
  programma (dichiarata costante per il codice tradotto, così il compilatore non la rilegge; il file che
  la sceglie definisce `X86_MEM_BASE_SCRIVIBILE`).
- **Flag** come variabili locali, calcolati solo dove un'istruzione successiva li legge (analisi dei
  flag vivi sul grafo dei salti): nell'esempio sopra `add` non ne calcola nessuno.
- **x87** con uno stack di otto registri di tipo `x86_fl` e la parola di controllo. `x86_fl` è
  `long double`: su processori x86 è l'x87 vero, quindi precisione e arrotondamento sono quelli
  dell'originale. In WebAssembly e su ARM a 32 bit (o definendo `X86_FL_DOUBLE`) è `double`, perché lì `long double`
  è a 128 bit in software: 53 bit di mantissa, l'arrotondamento all'intero fatto a mano secondo la
  parola di controllo, i numeri a 80 bit in memoria convertiti. Con l'x87 vero l'arrotondamento
  all'intero, la radice, `fscale` e `fprem` sono le istruzioni x87 stesse (`asm volatile`), non la
  libreria matematica: quella di zig per Windows, per esempio, calcola `rintl` in software senza
  guardare la parola di controllo, e un gioco che arrotonda verso lo zero sbagliava i conti.
- **Salti** come `goto`, tabelle di salto (`switch` di Visual C++, anche a due livelli) come `switch`.
- **Chiamate**: dirette `f_xxxxxx()`, alle funzioni importate `imp_DLL_Nome()`, a destinazione
  calcolata `x86_chiama(indirizzo)`, salti in coda `f_xxxxxx(); return;`.
- Ogni istruzione originale resta come commento sopra la sua traduzione.

Chi usa il C prodotto deve fornire: `x86_cpu X;`, `x86_non_tradotta()`, `x86_eccezione()`, le
funzioni `imp_...` (lo strato che sostituisce Windows) e la memoria del programma. Tutto questo
c'è già in [`sistemi/windows/`](../../sistemi/windows/): `winfinto.py costruisci` traduce, compila
e collega in un colpo solo.
Opzioni di gcc consigliate: `-frounding-math -fno-strict-aliasing`.

**Modo libreria** (`scrivi_libreria()`, `scrivi_ponte_programma()`, `elenchi_libreria()`): il codice tradotto in
una libreria condivisa a parte, che il programma carica all'avvio e che si può compilare altrove, anche con un
altro compilatore (per esempio con zig sul computer di chi gioca, dalla sua copia del gioco). I due lati si
parlano con due tabelle di indirizzi; un'impronta degli elenchi controlla che vengano dalla stessa traduzione.
Lo usa `winfinto.py costruisci --codice-separato` (vedi [`sistemi/windows/`](../../sistemi/windows/README.it.md),
"Codice compilato sul PC di chi gioca"). Verificato su Ultim@te Race Pro anche il C compilato con clang/zig
(`CC="zig cc" confronta_x86.py ...`): zero funzioni diverse su un campione di 400.

## x86_a_c.py

```
python3 x86_a_c.py traduci GIOCO.EXE 0x401000 0x402340 [--chiusura] [-o tradotto.c]
python3 x86_a_c.py traduci GIOCO.EXE --tutte --puntatori --segnaposto [--ingressi altri.txt] -o tradotto.c
python3 x86_a_c.py statistiche GIOCO.EXE [--json numeri.json]
python3 x86_a_c.py funzioni GIOCO.EXE
```

| Comando | Cosa fa |
|---|---|
| `traduci` | Traduce le funzioni agli indirizzi dati (esadecimali). `--chiusura` aggiunge a catena le funzioni che chiamano. `-o` sceglie il file C; senza, il C esce sullo schermo. |
| `statistiche` | Prova a tradurre tutte le funzioni chiamate direttamente e dice quante riescono e, per le altre, il motivo con un indirizzo d'esempio. |
| `funzioni` | Elenca le destinazioni delle `call` dirette e quante volte sono chiamate. |

`--escludi DA-A` (ripetibile, esadecimale) segna una zona di codice da non tradurre.

Per tradurre un programma intero (`traduci`):

| Opzione | Significato |
|---|---|
| `--tutte` | parte dall'ingresso del programma e da tutte le funzioni chiamate direttamente, e segue le chiamate |
| `--puntatori` | aggiunge le probabili funzioni raggiunte solo tramite puntatore (tabelle di funzioni, callback, procedure di finestra): indirizzi di codice citati come immediati di `push` e `mov` o come parole nelle sezioni di dati, dove può cominciare una funzione. È una stima per eccesso: un indirizzo in più produce solo una funzione C mai chiamata |
| `--ingressi FILE` | altri indirizzi d'ingresso, uno per riga in esadecimale (`#` per i commenti): quelli che la ricerca automatica non trova |
| `--segnaposto` | ogni funzione chiamata ma non tradotta riceve una definizione debole che chiama `x86_non_tradotta()`: il programma si collega lo stesso, e la funzione si può scrivere a mano con lo stesso nome (`void f_4d4780(void) { ... }`) |
| `--controlla-registri` | dopo ogni chiamata a una funzione del programma controlla che EBX, ESI, EDI ed EBP siano tornati come prima, e se no chiama `x86_registri_cambiati(ritorno, funzione, ebx, esi, edi, ebp)` con i valori di prima (da scrivere; il Windows finto ne ha una che scrive nel registro). Per la diagnosi: trova la funzione che lascia un registro sporco, quando il programma si ferma molto dopo, in un punto che non c'entra. Con la stessa opzione c'è la guardia: messo un indirizzo in `x86_guardia` e il suo contenuto in `x86_guardia_valore` (variabili da definire, come `x86_guardia_cambiata(ritorno, funzione, dopo)`; il Windows finto le ha), prima e dopo ogni chiamata si guarda se quei quattro byte sono cambiati: trova chi scrive dove non deve |
| (`scrivi_c(..., sostituibili=...)`) | le funzioni indicate si chiamano `f_XXXXXX_originale` e `f_XXXXXX` diventa un loro sinonimo debole: un progetto la riscrive e può chiamare dentro la tradotta (lo usa `winfinto.py costruisci` per le `f_XXXXXX` scritte nei file del progetto) |

Il passo successivo, far partire il C prodotto, è in [`sistemi/windows/`](../../sistemi/windows/)
(`winfinto.py`).

Una funzione non viene tradotta, con un messaggio che dice dove e perché, quando contiene:

- un'istruzione non ancora resa (`int`, `pushfd`, `enter`, registri di segmento diversi da FS);
- due letture diverse degli stessi byte (istruzioni sovrapposte): l'ingresso dato non era l'inizio
  di una funzione;
- **codice che si modifica da solo** (riconosciuto dalle scritture a indirizzo fisso dentro la
  sezione del codice), salvo il caso più comune: se altro codice riscrive solo lo spostamento di un
  operando in memoria o un valore immediato (i `0x12345678` dei cicli di disegno, riempiti con gli
  indirizzi delle tabelle), il C legge quel numero dalla memoria quando gira, per esempio
  `M16(ESI + M32(0x46eab2u))`. Restano non tradotte le riscritture di codici operativi, destinazioni
  di salti e chiamate, conteggi degli scorrimenti, `push` e `ret`;
- byte che non sono istruzioni.

`fxam` e le istruzioni dell'ambiente x87 (`fnstenv`, `fldenv`, `fnsave`, `frstor`) sono rese
nel formato a 32 bit; la parola delle etichette dei registri non è tenuta (si scrive "tutti validi"
e in lettura si ignora), che basta al runtime C di Visual C++. Le funzioni che salvano l'ambiente
sono `non verificabile`: l'ambiente scritto non è quello di un x87 vero.

`rdtsc`, `cpuid`, `in` e `out` vengono tradotte in chiamate a `x86_rdtsc()`, `x86_cpuid()`,
`x86_in()` e `x86_out()`, che deve fornire chi usa il C prodotto: la risposta dipende dalla macchina
che si vuole far vedere al programma (il Windows finto di `sistemi/windows/` dà un Pentium II a
300 MHz). Le funzioni che le contengono non si possono confrontare con l'emulatore:
`confronta_x86.py` le segna `non verificabile`.

Limiti noti: i flag non passano da una funzione all'altra (dopo una `call` valgono zero); host
little-endian; le eccezioni x87 restano sempre mascherate; il confine delle funzioni è dedotto dai
salti, quindi una funzione che finisce con la chiamata a una funzione che non ritorna può
"proseguire" nei byte seguenti.

Come libreria:
```python
from x86_a_c import Traduttore, PE, scrivi_c
tr = Traduttore(PE.apri('GIOCO.EXE'))
f, c = tr.traduci(0x401000)        # f.istr, f.chiamate, f.importate, f.x87...; c = testo C
fatte, fallite = tr.traduci_tutte([0x401000], chiusura=True)
open('tradotto.c', 'w').write(scrivi_c(fatte))
```

### Registri locali (`--locali`)

Di norma i registri stanno nella variabile globale `X`: è semplice, ma il compilatore deve rileggerli
dopo ogni scrittura in memoria, perché non può sapere se quella scrittura li ha toccati, e lo stack
x87 è un vettore con l'indice calcolato a ogni accesso. Sui processori lenti si paga caro. Con
`--locali` (`Traduttore.locali = True` e `scrivi_c(..., locali=True)`) il C cambia così:

- **Registri in variabili della funzione** (`x86_La`, `x86_Lc`...; i nomi `EAX`, `AL`... diventano
  quelle). Con `X` si scambiano solo prima e dopo ogni chiamata e all'uscita, e solo i registri che
  servono: quelli scritti dopo l'ultimo scambio vanno in `X`, quelli letti più avanti si riprendono.
  Fra una funzione e l'altra lo stato sta in `X` come sempre, quindi le funzioni scritte a mano e il
  resto del programma non cambiano.
- **Stack x87 statico.** Nel codice compilato la profondità dello stack x87 in ogni punto è fissa: i
  valori che la funzione ci mette diventano variabili (`x86_F1` il primo, `x86_F2` il secondo...). Serve
  sapere di quanto ogni chiamata sposta lo stack (0, +1 se rende un numero in virgola mobile, negativo
  per gli aiuti come `_ftol`): si calcola dalla funzione chiamata. Per le chiamate a destinazione
  calcolata si deduce da quello che il codice fa dopo, e il C controlla che sia andata così: se no
  chiama `x86_x87_sbilanciato(indirizzo)`, da fornire come le altre. Le funzioni che non si prestano
  (usano valori messi da chi le chiama, `fnsave`, `fptan`...) restano come senza `--locali`.
- **Funzioni minuscole in linea**: poche istruzioni che copiano valori e poi `ret` (tipicamente le
  conversioni in intero `fistp` + `mov` + `ret`, chiamate centinaia di volte).
- **Chiamate indirette** con una tabella a dispersione invece di uno `switch`.

`--effetti-x87 FILE` (`Traduttore.effetti_noti`) dice l'effetto delle funzioni che il traduttore non
capisce da solo, di solito pezzi in assembly della libreria C del programma: una riga per funzione,
`0x4f3a0a -1   # _CIfmod`. Se ne manca una il programma si ferma al controllo qui sopra e dice quale
chiamata guardare. `Traduttore.non_in_linea` è l'insieme delle funzioni da chiamare sempre (quelle
che un progetto riscrive).

Senza `--locali` il C prodotto è identico, byte per byte, a quello di prima.

Su Ultim@te Race Pro (4.330 funzioni, 878 con x87 di cui 826 con lo stack statico; 71 funzioni
minuscole in linea, una in 795 punti): il codice compilato cala del 30 % e una gara senza grafica
gira da 2 a 3 volte più veloce su x86-64; su ARM a 32 bit vedi le note del progetto.

## confronta_x86.py

```
python3 confronta_x86.py GIOCO.EXE 0x401000 0x402340 [--prove 100]
python3 confronta_x86.py GIOCO.EXE --tutte --isolate [--massimo 500] [--json esiti.json]
```

Per ogni funzione genera ingressi a caso (registri, argomenti sullo stack, tre numeri sullo stack
x87, una zona di memoria piena di interi, numeri in virgola mobile e puntatori a se stessa), esegue
l'originale in Unicorn e la traduzione compilata, e confronta: gli otto registri, il flag di
direzione, lo stack x87 bit per bit, e ogni byte di memoria cambiato (dati del programma, memoria di
prova, stack). Gli ingressi con cui l'originale non arriva in fondo (accesso a memoria non mappata,
più di 200.000 istruzioni) vengono scartati e sostituiti.

| Opzione | Significato |
|---|---|
| `--tutte` | tutte le funzioni chiamate direttamente; `--massimo N` ne prende N sparse |
| `--isolate` | prova ogni funzione da sola (vedi sotto) |
| `--locali` | confronta la traduzione con i registri locali con quella normale (vedi sotto); `--effetti-x87 FILE` come per `x86_a_c.py` |
| `--prove N` | casi di prova per funzione (100) |
| `--seme N` | seme dei numeri casuali (1): stesso seme, stessi casi |
| `--bss-a-zero` | lascia a zero i dati non inizializzati (di norma vengono riempiti di valori di prova, altrimenti quasi ogni funzione si ferma su un puntatore nullo) |
| `--ottimizza=-O2` | ottimizzazione di gcc per la traduzione (`-O1`) |
| `--cartella C` | conserva in `C` il C prodotto, il banco di prova e i casi |
| `--json F` | esiti in JSON |

Due modi:

- **normale**: la funzione gira insieme a tutte quelle che chiama, tradotte anch'esse. Verifica anche
  il passaggio degli argomenti e il bilanciamento dello stack fra funzioni. Non si può usare se nella
  catena c'è una funzione non tradotta, una chiamata a Windows o una chiamata a destinazione calcolata.
- **`--isolate`**: la funzione gira da sola; ogni chiamata verso l'esterno (altre funzioni, Windows,
  puntatori a funzione) viene sostituita, nell'emulatore e nel C, dalla stessa risposta finta (valori
  di prova nei registri, argomenti tolti dallo stack come farebbe la funzione vera se è nota).
  Copre quasi tutte le funzioni, ma non dice nulla sulle funzioni chiamate.

Esiti: `uguale`, `diversa` (con il primo valore che non torna), `nessun caso valido` (nessun
ingresso a caso porta l'originale fino in fondo: la funzione resta non verificata),
`non verificabile` (con il motivo). Il codice d'uscita è 1 se c'è almeno una `diversa`.

Per avere un confronto esatto il banco compila la traduzione con `-DX86_COME_QEMU`, che fa imitare a
`x86rt.h` due approssimazioni dell'emulatore (Unicorn deriva da QEMU 5): le funzioni trascendenti
calcolate in `double`, e i bit delle eccezioni x87 nella parola di stato ridotti alla sola divisione
per zero. Nel programma finale quell'opzione non va usata: lì si usano le istruzioni vere.

### Verificare i registri locali

```
python3 confronta_x86.py GIOCO.EXE --tutte --locali [--effetti-x87 effetti.txt] [--prove 30]
```

La traduzione normale è il riferimento, già verificato con l'emulatore; `--locali` le mette accanto
quella con i registri locali, tutte e due compilate, e le prova con gli stessi ingressi, una funzione
alla volta come con `--isolate`. Senza emulatore basta un quarto d'ora per un eseguibile intero.

- Le chiamate verso l'esterno ricevono la stessa risposta finta nei due programmi, che sposta anche lo
  stack x87 come farebbe la funzione vera (se no il codice dopo la chiamata non avrebbe senso).
- Dei registri x87 contano solo quelli occupati: sopra la cima la traduzione normale lascia i valori
  intermedi, quella con i locali no.
- Un ingresso con cui il riferimento si ferma non conta. Se il riferimento si ferma su un indirizzo
  sbagliato e i locali no, non è un errore: con i registri locali il compilatore toglie le letture in
  memoria il cui valore non serve.
- Le funzioni minuscole qui restano chiamate (la risposta finta le sostituisce): l'inserimento in
  linea si verifica facendo girare il programma intero, vedi `WINFINTO_OROLOGIO=finto` in
  `sistemi/windows`.

## Risultati su Ultim@te Race Pro

Prova del 2 dicembre 2026 su `ULTIM@TE RACE PRO.EXE` (versione rip inglese, 357.500 istruzioni circa).

**Traduzione** (`statistiche`):

| | |
|---|---|
| Funzioni chiamate direttamente | 3.435 |
| Tradotte per intero | 3.415 (99,4%) |
| Istruzioni distinte tradotte | 258.701 (il 72% dell'eseguibile), di cui 38.930 x87 |
| Con chiamate a Windows / a destinazione calcolata | 153 / 405 |
| Con funzioni trascendenti | 80 |

Le 20 non tradotte: 6 del renderer software (codice che si modifica da solo), 5 con salvataggio
dell'ambiente x87 o `fxam` (runtime C), 4 con `cpuid` o `rdtsc`, le altre 5 con `enter`, `pushfd`,
`pushaw`, `out`, `int`. Il 28% di istruzioni che manca è codice mai chiamato con una `call` diretta:
funzioni raggiunte solo da puntatori (tabelle, callback, il renderer software agganciato per
tabella), più riempimento e tabelle dentro il codice.

**Verifica** (`confronta_x86.py --tutte`, 25 casi per funzione, gcc `-O1`):

| | isolate | con le chiamate vere |
|---|---|---|
| Uguali all'originale | 2.917 | 1.084 |
| Diverse | 0 | 0 |
| Nessun caso valido | 494 | 157 |
| Non verificabili | 24 | 2.194 |
| Casi confrontati | 57.397 | 20.593 |
| Istruzioni nelle funzioni uguali | 209.059 | 120.537 (contate per catena) |

Verificate in almeno uno dei due modi: 2.938 funzioni su 3.435. Fra le uguali ce ne sono 74 con
funzioni trascendenti. Una controprova su 200 funzioni con `-O2` e un altro seme dà lo stesso esito.

Restano scoperte: le 494 senza casi validi (49.462 istruzioni: funzioni che con ingressi a caso
finiscono sempre su memoria non mappata o in cicli lunghissimi, molte perché chiamano Windows con
argomenti che la risposta finta non toglie dallo stack) e tutto il codice raggiunto solo da puntatori.
Nel modo normale 1.844 funzioni non sono verificabili perché nella loro catena c'è una chiamata a
Windows (spesso solo `malloc` e simili del runtime C).

**Aggiornamento sull'eseguibile del CD** (10 marzo 1998): con `rdtsc`, `cpuid`, `in`/`out`,
`pushaw`, `fxam` e l'ambiente x87 le funzioni tradotte sono 3.433 su 3.442 (99,7%); `--tutte --puntatori` ne scrive 4.319
(885 raggiunte solo da puntatori; 319.802 istruzioni, circa il 90% del codice) in un C da 24 MB che gcc `-O1` compila in poco più di un minuto.
Il programma così tradotto parte davvero: vedi `sistemi/windows/`.

## Cose scoperte facendolo

- Il confronto in emulazione ha trovato da solo l'unico errore di struttura del traduttore: le
  funzioni con un pezzo di codice a indirizzi più bassi dell'ingresso partivano dal pezzo sbagliato.
- Le funzioni trascendenti (`fsin`, `fcos`, `fpatan`, `fyl2x`, `f2xm1`...) sono il punto in cui un
  port può scostarsi dall'originale negli ultimi bit: l'emulatore le approssima, e fuori da x86
  la libreria matematica dà risultati leggermente diversi dall'x87. Su x86 `x86rt.h` usa le
  istruzioni originali.
- Il runtime di Visual C++ imposta la precisione dell'x87 a 53 bit; Direct3D di norma la abbassa a
  24. Il C prodotto rispetta la parola di controllo caricata dal programma (`fldcw`), quindi basta
  che lo strato che sostituisce DirectX faccia quello che faceva l'originale.
- `fnstsw ax` lascia in `AL` i bit delle eccezioni accumulate; il codice di solito guarda solo `AH`,
  ma il valore resta nel registro. Su x86 la traduzione li legge dall'x87 vero.
- **`call [esp+n]`.** La destinazione di una chiamata indiretta va letta prima di mettere sullo
  stack l'indirizzo di ritorno: fatto dopo, `call [esp+0x58]` legge la casella accanto (una ventina di casi
  nell'eseguibile, uno nel decodificatore JPEG). Il confronto a funzioni isolate non lo vedeva,
  perché lì le chiamate sono finte: l'ha trovato il gioco tradotto, girando.
- **NaN segnalanti.** Caricando da memoria un NaN segnalante (`fld dword`), un x87 vero lo rende
  "quieto" (`0x7f800001` diventa `0x7fc00001`); Unicorn, che deriva da QEMU 5, lo lascia com'è. Una
  sola funzione su 3.442 dava per questo un esito `diversa` che non era un errore della traduzione
  (il NaN nasceva a metà funzione, da due scritture sovrapposte nella memoria di prova). Il
  confronto ora tollera questa sola differenza: un byte di memoria che cambia per il bit "quieto"
  di un NaN, con l'esponente uguale da tutte e due le parti.
- Alcune funzioni del runtime C usano `fs:[0]` (gestione delle eccezioni di Windows): `X.fs` deve
  puntare a un blocco del thread finto.
