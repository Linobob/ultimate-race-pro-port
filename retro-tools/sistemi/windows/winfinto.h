/* winfinto.h — un Windows finto per far partire il C prodotto da cpu/x86/x86_a_c.py
 * (retro-tools, licenza MIT).
 *
 * Il programma originale viene caricato agli stessi indirizzi, le caselle delle funzioni
 * importate vengono riempite con indirizzi finti, e ogni chiamata a Windows finisce in
 * win_chiama_importata(), che la registra e la passa a una funzione C scritta da noi, se c'è.
 *
 * Una funzione di Windows si scrive così (in un file .c qualsiasi del progetto):
 *
 *     WIN(KERNEL32, GetTickCount)   { return 1234; }
 *     WIN(USER32, MessageBoxA)      { win_log("messaggio: %s", S(a[1])); return 1; }
 *
 * `a` punta agli argomenti sullo stack originale: a[0] è il primo. Il valore restituito va in EAX.
 * Gli argomenti li toglie dallo stack win_chiama_importata(), secondo win32_argomenti.txt.
 * Le funzioni senza una WIN(...) rispondono 0 e nel registro compaiono segnate come finte.
 */
#ifndef WINFINTO_H
#define WINFINTO_H
#include <stdio.h>
#include <stdarg.h>
#include "x86rt.h"
#include "winfinto_os.h"

/* Da indirizzo del programma originale a puntatore, e ritorno. Di norma la memoria è agli stessi
 * indirizzi; compilando con -DX86_MEM_SPOSTATA sta a x86_mem_base più l'indirizzo. */
#define P(a)  ((void *)X86_MEM(a))
#define S(a)  ((char *)X86_MEM(a))
#define G(p)  ((uint32_t)((uintptr_t)(p) - X86_MEM(0)))

typedef uint32_t (*win_funzione)(uint32_t *a);

typedef struct {
    const char *dll;        /* "KERNEL32.dll" */
    const char *nome;       /* "GetVersion"; per le importate per numero il nome dato dalla tabella */
    int ordinale;           /* numero, se importata per numero; altrimenti 0 */
    int byte;               /* byte di argomenti tolti dallo stack; -1 convenzione C; -2 non si sa */
    win_funzione fn;        /* la nostra versione, o NULL */
    unsigned chiamate;      /* quante volte è stata chiamata */
} win_importata;

/* Scritte da winfinto.py nel file delle importate. */
extern win_importata win_importate[];
extern int win_n_importate;
extern const win_importata win_a_richiesta[];   /* librerie caricate a richiesta (--libreria) */
extern const int win_n_a_richiesta;

#define WIN(dll, nome)      uint32_t win_##dll##_##nome(uint32_t *a __attribute__((unused)))
/* Come WIN, ma debole: la usano le funzioni di base di winfinto_base.c, così un progetto può
 * sostituirne una scrivendo la sua con WIN. */
#define WIN_BASE(dll, nome) WIN_DEBOLE(win_##dll##_##nome) WIN(dll, nome)

/* Funzione predefinita che altri file possono sostituire. Su Linux è "debole". Su Windows il
 * linker di mingw non trova una funzione debole da un altro file se nessuno la sostituisce:
 * winfinto.py scrive deboli.h con WIN_DEBOLE_nome vuoto (funzione normale) o debole, secondo che
 * il progetto o gli strati la sostituiscano. */
#ifdef _WIN32
#define WIN_DEBOLE(nome) WIN_DEBOLE_I(nome)
#define WIN_DEBOLE_I(nome) WIN_DEBOLE_##nome
#else
#define WIN_DEBOLE(nome) __attribute__((weak))
#endif

/* --- avvio ---------------------------------------------------------------------------------- */
typedef struct {
    const char *programma;      /* percorso dell'eseguibile sul nostro sistema */
    const char *cartella;       /* cartella del gioco sul nostro sistema (se NULL: quella dell'eseguibile) */
    const char *scritture;      /* dove finiscono i file che il programma scrive (se NULL: non può scrivere) */
    const char *argomenti;      /* argomenti del programma (riga di comando di Windows), o NULL */
    const char *registro;       /* file del registro delle chiamate, o NULL per lo schermo */
    const char *cd;             /* cartella da collegare come unità CD D:, con "=NOME" del volume in coda, o NULL */
    const char *fotogrammi;     /* cartella dove salvare le immagini mandate allo schermo, o NULL */
    int mostra;                 /* quante volte mostrare la stessa funzione nel registro (0 = sempre) */
    unsigned long limite;       /* fermarsi dopo tante chiamate a Windows (0 = mai) */
    int secondi;                /* fermarsi dopo tanti secondi (0 = mai) */
    int zitto;                  /* niente registro delle chiamate, solo il riepilogo */
} win_opzioni;

extern win_opzioni win_opz;
extern uint32_t win_base, win_dim_immagine, win_ingresso;   /* dell'eseguibile caricato */
extern char win_cartella_virtuale[260];   /* dove "è installato" il programma: C:\GIOCO */
extern char win_nome_programma[260];      /* nome dell'eseguibile, senza cartella */
extern int win_mhz;                       /* velocità del processore finto (300): la usa rdtsc */

int  win_carica(void);                    /* mappa l'eseguibile e prepara stack e blocco del thread */
void win_avvia(void);                     /* chiama l'ingresso del programma; non ritorna */
void win_fine(int codice) __attribute__((noreturn));   /* riepilogo e uscita */
void win_progetto_inizio(void);           /* facoltativa, del progetto: chiamata dopo win_carica() */

/* --- chiamate ------------------------------------------------------------------------------- */
void win_chiama_importata(int n);
/* Chiama una funzione del programma originale (callback) con n argomenti a 32 bit, convenzione
 * stdcall o C; restituisce EAX. */
uint32_t win_chiama_guest(uint32_t indirizzo, int n, ...);
/* Aggiunge una funzione che il programma può ottenere con GetProcAddress (librerie caricate a
 * richiesta). Restituisce l'indirizzo finto. byte come in win_importata. */
uint32_t win_registra(const char *dll, const char *nome, int byte, win_funzione fn);
uint32_t win_cerca(const char *dll, const char *nome);        /* indirizzo finto, o 0 */
int win_libreria_presente(const char *dll);                   /* 1 se qualche funzione registrata è sua */
/* Sostituisce una funzione del programma con una nostra (per quelle che il traduttore non rende). */
void win_sostituisci(uint32_t indirizzo, void (*fn)(void));

/* --- oggetti finti (interfacce COM di DirectX) ---------------------------------------------- */
typedef struct { const char *nome; int byte; win_funzione fn; } win_metodo;
typedef struct { const char *nome; const win_metodo *metodi; int n; } win_interfaccia;
extern const win_interfaccia win_interfacce[];      /* scritte da winfinto.py */
extern const int win_n_interfacce;
/* Crea un oggetto di quell'interfaccia ("IDirectDraw"...) con `extra` byte di dati nostri.
 * I metodi sono le funzioni scritte con WIN(IDirectDraw, CreateSurface): a[0] è l'oggetto, a[1]
 * il primo argomento. Quelli non scritti rispondono 0 (riuscito) e nel registro sono FINTI;
 * AddRef e Release contano i riferimenti; QueryInterface crea un oggetto dell'interfaccia chiesta
 * se win_interfaccia_da_guid() la riconosce (winfinto_directx.c), altrimenti risponde che non c'è. */
uint32_t win_crea_oggetto(const char *interfaccia, uint32_t extra);
void *win_dati_oggetto(uint32_t oggetto);           /* i byte `extra` */
const char *win_interfaccia_di(uint32_t oggetto);   /* nome dell'interfaccia, o NULL */
const char *win_interfaccia_da_guid(const uint8_t *guid);   /* da identificativo a nome, o NULL */

uint32_t win_nuova_superficie(uint32_t larghezza, uint32_t altezza, uint32_t bit);   /* superficie in memoria */
uint32_t win_pixel_superficie(uint32_t superficie);   /* indirizzo dei suoi pixel */
void win_mostra_superficie(uint32_t superficie, int salva);   /* allo schermo vero, se c'è, e su file se salva */
void win_schermo_mostra(uint32_t pixel, int larghezza, int altezza, int passo, int bit);   /* lo schermo vero */
void win_schermo_dimentica(uint32_t pixel);         /* quei pixel non ci sono più: lo schermo vero non li rilegga */
void win_salva_fotogramma(uint32_t superficie);     /* immagine di una superficie a 16 bit, in --fotogrammi */

/* --- registro ------------------------------------------------------------------------------- */
void win_log(const char *formato, ...) __attribute__((format(printf, 1, 2)));
void win_errore(const char *formato, ...) __attribute__((format(printf, 1, 2), noreturn));
void win_ultimo_errore(uint32_t codice);                      /* quello che legge GetLastError */
uint32_t win_leggi_ultimo_errore(void);

/* --- memoria -------------------------------------------------------------------------------- */
void *win_alloca(uint32_t n, int azzera);     /* memoria sotto i 4 GB, visibile al programma */
void  win_libera(void *p);
uint32_t win_dimensione(void *p);
void *win_rialloca(void *p, uint32_t n, int azzera);
void *win_pagine(uint32_t n);                 /* blocco di pagine azzerate (VirtualAlloc) */
void *win_mappa_file(int fd, uint64_t posizione, uint32_t n, int scrivibile);
void  win_smappa(void *p);
int   win_mappato(uint32_t a, uint32_t n);    /* 1 se [a, a+n) è memoria del programma */
const char *win_stringa(uint32_t a);          /* la stringa a quell'indirizzo, o NULL se non lo è */
char *win_copia_stringa(const char *s);

/* --- file ----------------------------------------------------------------------------------- */
/* Collega una cartella di Windows ("C:\\GIOCO") a una cartella vera. I file aperti in scrittura
 * vanno in `scritture` (se non è NULL), che viene cercata per prima anche in lettura: la cartella
 * del gioco non viene mai toccata. */
void win_monta(const char *windows, const char *vera, const char *scritture);
/* Come win_monta, ma l'unità risulta un CD con quel nome di volume (sola lettura). */
void win_monta_cd(const char *windows, const char *vera, const char *volume);
int win_tipo_unita(char lettera);             /* 0 non c'è, 3 disco fisso, 5 CD (come GetDriveTypeA) */
const char *win_nome_volume(char lettera);    /* nome del volume, o NULL se l'unità non c'è */
/* Da percorso di Windows a percorso vero; maiuscole e minuscole non contano. per_scrivere: 1 se il
 * file verrà creato o modificato. Restituisce 0 se va bene, -1 se il percorso non è collegato o
 * non si può scrivere. */
int win_percorso(const char *windows, char *vero, size_t n, int per_scrivere);
void win_percorso_assoluto(const char *windows, char *assoluto, size_t n);

/* --- finestre senza schermo (winfinto_finestre.c) ------------------------------------------- */
extern int win_schermo_larghezza, win_schermo_altezza, win_schermo_bit;    /* 640, 480, 16 */
void win_accoda_messaggio(uint32_t finestra, uint32_t messaggio, uint32_t w, uint32_t l);
uint32_t win_manda_messaggio(uint32_t finestra, uint32_t messaggio, uint32_t w, uint32_t l);
uint32_t win_finestra_principale(void);
extern uint8_t win_tasti_vk[256], win_tasti_dik[256];      /* tasti premuti: codici VK_ e DIK_ */
extern uint8_t win_tasti_premuti[256];                     /* premuti dall'ultima GetAsyncKeyState */
extern int win_mouse_x, win_mouse_y, win_mouse_tasti;
void win_eventi(void);                        /* raccoglie gli eventi della finestra vera, se c'è */

/* --- joystick di WINMM (winfinto_base.c), riempiti da winfinto_sdl.c --------------------------- */
#define WIN_PAD_MAX 4
#define WIN_ASSI_VERI 16
#define WIN_TASTI_VERI 128
typedef struct {
    int collegato;
    char nome[32];
    int assi[6];            /* X Y Z R U V, da 0 a 65535 (32767 al centro) */
    int n_assi;
    uint32_t pulsanti;      /* bit 0 = pulsante 1 */
    int n_pulsanti;
    int pov;                /* croce: -1 al centro, altrimenti centesimi di grado (0 su, 9000 destra) */
    float elementi[24];     /* ogni pulsante, grilletto e mezza levetta da solo, da 0 a 1: vedi WIN_PAD_ELEMENTI */
    /* Lo stesso joystick com'è davvero, senza zone morte né assi accoppiati (volanti e pedaliere: vedi win_manopola) */
    char id[40];            /* "046d:c24f" (marca e modello USB), o il GUID di SDL se non li dà: senza spazi */
    int volante;            /* 1: SDL lo riconosce come volante */
    int n_assi_veri;
    float assi_veri[WIN_ASSI_VERI];        /* da -1 a 1 */
    uint8_t asse_mosso[WIN_ASSI_VERI];     /* 0 finché l'asse non si è mai mosso: certi pedali fermi danno un valore falso */
    uint8_t asse_saltato[WIN_ASSI_VERI];   /* 1: la prima mossa è stata un salto (il valore di prima era falso) */
    int n_tasti_veri;
    uint32_t tasti_veri[WIN_TASTI_VERI / 32];
    int croce_vera;         /* bit 0 su, 1 giù, 2 sinistra, 3 destra */
} win_pad_stato;
/* Gli elementi di un pad, uno per uno, per i comandi da assegnare liberamente (come i tasti della tastiera):
 *   0-9 A B X Y LB RB Back Start, pressione della levetta sinistra e della destra (come i pulsanti 1-10);
 *   10-13 croce su, giù, sinistra, destra; 14 LT, 15 RT;
 *   16-19 levetta sinistra a sinistra, a destra, in su, in giù; 20-23 lo stesso per la levetta destra.
 * Un joystick che non è un pad dà i primi 10 pulsanti, la croce e i primi quattro assi come le due levette.
 * Le levette hanno già la zona morta; i pulsanti tenuti nel menu durante il gioco valgono 0 finché non si lasciano. */
#define WIN_PAD_ELEMENTI 24
double win_pad_elemento(int e);                 /* il valore più alto fra i pad collegati, da 0 a 1 (0 se e < 0) */
const char *win_pad_elemento_nome(int e);       /* "A", "LT", "Left Stick Left"... ("-" se e < 0) */
int win_pad_elemento_analogico(int e);          /* 1 per grilletti e levette, che vanno da 0 a 1 per gradi */

/* Un ingresso di un joystick qualsiasi (volante, pedaliera, leva del cambio, scatola di pulsanti), per i comandi
 * calibrati da chi gioca: un asse fra due suoi valori, un pulsante o una direzione della croce. Ogni asse conta
 * per conto suo, senza le zone morte delle levette. Il dispositivo si riconosce da `id`, non dal posto. */
enum { WIN_INGRESSO_NIENTE, WIN_INGRESSO_ASSE, WIN_INGRESSO_TASTO, WIN_INGRESSO_CROCE };
typedef struct {
    int tipo, numero;                           /* numero da 0; per la croce 0 su, 1 giù, 2 sinistra, 3 destra */
    double da, a;                               /* asse: il valore che conta 0 (a riposo) e quello che conta 1 (in fondo) */
    char id[40];
} win_manopola;
double win_manopola_valore(const win_manopola *i);                      /* da 0 a 1; 0 se il dispositivo non c'è */
void win_manopola_nome(const win_manopola *i, char *dove, size_t n);    /* "Axis 3", "Button 5", "Hat Left", "-" */
void win_manopola_scrivi(const win_manopola *i, char *dove, size_t n);  /* una riga di testo da salvare... */
int win_manopola_leggi(const char *testo, win_manopola *i);             /* ...e da rileggere: 0 se è giusta */
/* La ricerca: chi gioca muove un comando e la ricerca dice quale. Un pulsante conta appena premuto (se prima era
 * lasciato); un asse quando è andato lontano almeno `corsa` (la corsa intera è 2) ed è tornato indietro: così si
 * sanno sia il fondo sia il riposo, dovunque stiano. `cosa`: somma di WIN_CERCA_*. Rende 1 quando ha trovato. */
enum { WIN_CERCA_TASTI = 1, WIN_CERCA_ASSI = 2 };
void win_manopola_cerca_inizio(void);
int win_manopola_cerca(int cosa, double corsa, uint32_t ora_ms, win_manopola *trovato);
/* I dispositivi usati con win_manopola non valgono più come pad (win_pad_elemento): i loro assi non sono levette. */
extern char win_pad_a_parte[WIN_PAD_MAX][40];
/* I menu dal volante: su, giù, sinistra, destra, conferma, indietro, menu (come il tasto Guide). Solo pulsanti e
 * croce. Per i posti vuoti un joystick che non è un pad usa croce, pulsante 1 (conferma) e 2 (indietro). */
#define WIN_MENU_INGRESSI 7
extern win_manopola win_menu_ingressi[WIN_MENU_INGRESSI];
extern win_pad_stato win_pad[WIN_PAD_MAX];
extern int win_pad_zona_morta;          /* in percento (15): sotto, la levetta conta come al centro */
extern int win_pad_acceleratore;        /* chi muove l'asse Y (su = acceleratore, giù = freno): 0 i grilletti, 1 la levetta, 2 tutti e due */
extern int win_pad_spento;              /* 1: nessun joystick, anche se ce n'è uno collegato */
extern const char *win_pad_finto;       /* copione di un pad finto per le prove, o NULL */
extern const char *win_volante_finto;   /* lo stesso per un volante con tre pedali */

/* --- forma dello schermo (winfinto_sdl.c) ------------------------------------------------------ */
/* --formato: 0 = la finestra ha la forma dell'immagine del programma (predefinito); > 0 = larghezza
 * diviso altezza voluta (16:9 = 1,777...); < 0 = quella dello schermo ("auto"). */
extern double win_formato;
double win_formato_effettivo(void);           /* larghezza/altezza voluta, risolto "auto"; 0 = nessuna */
/* Solo questo rettangolo dell'immagine 3D (in coordinate del programma) riempie la finestra, con le
 * stesse proporzioni; il resto resta fuori. l = 0: tutta l'immagine, come sempre. */
void win_gl_ritaglio(int x, int y, int l, int h);
void win_gl_ritaglio_sospeso(int si);          /* 1: per ora l'immagine intera (schermate fatte a mano) */
void win_gl_ritaglio_mouse_intero(int si);      /* 1: il ritaglio sullo schermo vale per il mouse l'immagine intera (2D già schiacciati dal programma) */

/* --- impostazioni e menu iniziale (winfinto_impostazioni.c, winfinto_menu.c) ------------------ */
#define WIN_MAX_VOCI 32
#define WIN_MAX_VALORI 16
typedef struct {
    const char *chiave, *etichetta, *aiuto, *predefinito;
    const char *valori[WIN_MAX_VALORI], *nomi[WIN_MAX_VALORI];   /* valore nel file, nome nel menu */
    int n;
    const char *gruppo;         /* il gruppo nel menu a gruppi (win_voce_gruppo), o NULL */
} win_voce;
extern win_voce win_voci[WIN_MAX_VOCI];
extern int win_n_voci;
extern const char *win_menu_titolo;           /* titolo del menu (se NULL: il nome del programma) */
extern const char *win_menu_pausa;            /* la riga del menu aperto durante il gioco (Tab): il progetto può cambiarla, per
                                                 esempio se tutte le sue voci valgono subito */
extern int win_finestra_l, win_finestra_h;    /* --finestra LxA: misura fissa della finestra (0 = quella dello schermo del programma) */
extern int win_schermo_intero;                /* --schermo-intero: la finestra parte a schermo intero */
const char *win_impostazione(const char *chiave);              /* valore, o NULL */
int  win_impostazione_si(const char *chiave);                  /* 1 se vale "si" */
void win_imposta(const char *chiave, const char *valore);
/* Una voce del menu: valori "a|b|c" come si scrivono nel file, nomi "A|B|C" come si vedono (o NULL). */
void win_aggiungi_voce(const char *chiave, const char *etichetta, const char *valori, const char *nomi,
                       const char *predefinito, const char *aiuto);
void win_voce_predefinita(const char *chiave, const char *valore);
void win_togli_valore(const char *chiave, const char *valore);   /* toglie una scelta dall'elenco della voce */
void win_voce_gruppo(const char *chiave, const char *gruppo);   /* in quale gruppo del menu sta la voce */
/* Una riga del menu a gruppi che non è un valore ma apre qualcosa del progetto (una sua schermata): sta in
 * fondo al suo gruppo, solo nel menu durante il gioco (prima il programma non c'è ancora). Scelta, il menu si
 * chiude, `funzione` gira (può mostrare schermate con win_schermata_mostra) e il menu si riapre lì. */
#define WIN_MAX_AZIONI 8
typedef struct { const char *gruppo, *etichetta, *aiuto; void (*funzione)(void); } win_azione;
extern win_azione win_azioni[WIN_MAX_AZIONI];
extern int win_n_azioni;
void win_aggiungi_azione(const char *gruppo, const char *etichetta, const char *aiuto, void (*funzione)(void));
/* Il menu a gruppi: con un tema il menu (iniziale e durante il gioco) mostra i gruppi a sinistra come
 * barre e, a destra, le voci del gruppo scelto. Le voci dello strato hanno già il loro gruppo (Display,
 * Graphics, Sound, Controls); quelle del progetto senza gruppo vanno in "Game". Colori: rosso, verde, blu
 * da 0 a 1. Senza tema (NULL) il menu resta l'elenco di sempre. Nel browser gruppi e colori vanno alla pagina. */
typedef struct {
    float fondo_alto[3], fondo_basso[3];        /* lo sfondo, sfumato dall'alto in basso */
    float barra[3], bordo[3];                   /* barre dei gruppi e pulsanti */
    float scelta[3], bordo_scelta[3];           /* la barra scelta */
    float pannello[3], cornice[3];              /* il riquadro delle voci */
    float testo[3], valore[3], titolo[3], ombra[3], aiuto[3];
    int scacchi;                                /* 1: fascia a scacchi in alto */
    /* Facoltativi, per esempio presi dai dati del programma quando ci sono (prima il menu usa colori e carattere suoi).
     * Immagini RGBA, dall'alto in basso; il progetto le tiene in memoria finché il tema è in uso. */
    struct { int l, h; const uint8_t *rgba; } sfondo;      /* copre la finestra dall'angolo in alto a sinistra, al posto della sfumatura */
    struct { int l, h; const uint8_t *rgba; int casella_l, casella_h, colonne; } carattere;
                                                /* foglio di lettere dal codice 32, `colonne` caselle per riga; la larghezza di una
                                                 * lettera è quella del suo inchiostro. I colori del testo lo moltiplicano
                                                 * (bianco = com'è). Si ingrandisce di un numero intero di volte. */
    const char *scritta_titolo;                 /* il titolo del menu a gruppi (NULL: win_menu_titolo) */
} win_tema;
extern const win_tema *win_menu_tema;
/* Una schermata del progetto nello stile del menu a gruppi (serve win_menu_tema), con il programma fermo:
 * barre da scegliere (un menu), scelte con i loro valori (‹ valore ›) in un riquadro, un'immagine a destra,
 * pulsanti in basso. Tastiera, mouse e pad come nel menu. win_schermata_mostra rende: l'indice della barra
 * scelta (0...n_barre-1); n_barre + indice per un pulsante in basso; `indietro` con Esc o B (se >= 0);
 * -1 se non si può mostrare (senza tema o senza finestra SDL, o nel browser); -2 finestra chiusa. */
typedef struct {
    const char *etichetta, *aiuto;
    const char *const *nomi; int n;             /* i valori */
    int scelto;                                 /* quello attuale: lo cambia la schermata */
    char *testo; int testo_max;                 /* se testo != NULL la riga è un testo da scrivere (ASCII, al massimo
                                                   testo_max caratteri più lo zero) e nomi/n/scelto non contano */
    int lucchetto;                              /* 0 niente; 1 un lucchetto aperto accanto al valore; 2 chiuso: sinistra e
                                                   destra non cambiano il valore. Invio, A o un clic sul lucchetto chiamano
                                                   `conferma` della schermata, che decide se aprirlo o chiuderlo */
    int barra;                                  /* 1: sotto il valore una barra piena per scelto/(n-1), e il valore non fa
                                                   il giro (si ferma al primo e all'ultimo) */
} win_scelta;
typedef struct win_schermata {
    const char *titolo, *sotto;                 /* sotto: una riga in basso a sinistra (o NULL) */
    const char *const *barre; int n_barre;
    win_scelta *scelte; int n_scelte;
    const char *const *pulsanti; int n_pulsanti;
    struct { int l, h; const uint8_t *rgba; int serie; } immagine;   /* RGBA dall'alto in basso; `serie` cambia quando cambia il contenuto */
    const char *const *tabella; int n_tabella;  /* righe da leggere sotto le scelte, a tutta larghezza: le colonne sono
                                                   divise da '\t', la prima riga fa da intestazione; una riga vuota ("")
                                                   lascia uno spazio, e la riga dopo è di nuovo un'intestazione */
    int righe_tabella;                          /* spazio per almeno tante righe di tabella (0: quante ce ne sono): con una
                                                   tabella che cambia lunghezza la schermata resta della stessa misura */
    const char *sotto_immagine;                 /* una riga sotto l'immagine (o NULL) */
    int *tasto;                                 /* se != NULL la schermata aspetta un tasto della tastiera: ne scrive qui
                                                   il codice di Windows (VK_) e rende 0; con Esc (o B del pad) rende
                                                   `indietro`. Può non avere barre, scelte o pulsanti: basta `sotto` */
    int *pad;                                   /* se != NULL la schermata aspetta un elemento del pad (WIN_PAD_ELEMENTI):
                                                   ne scrive qui il numero e rende 0; vale solo un elemento lasciato e poi
                                                   premuto. Con Esc (o il tasto Guide del pad) rende `indietro` */
    win_manopola *ingresso;                     /* se != NULL la schermata aspetta un ingresso di un joystick qualsiasi
                                                   (win_manopola_cerca con i due valori qui sotto) e rende 0; con Esc
                                                   della tastiera rende `indietro`. Nel browser rende subito `indietro` */
    int ingresso_cosa; double ingresso_corsa;
    void (*ogni_giro)(struct win_schermata *s); /* prima di ogni disegno (o NULL): per scritte che cambiano da sole */
    void (*cambiata)(struct win_schermata *s, int scelta);           /* dopo ogni cambio di valore (o NULL) */
    void (*conferma)(struct win_schermata *s, int scelta);           /* Invio, A o clic sul lucchetto su una scelta con
                                                                        `lucchetto` (senza: Invio = valore dopo) */
    int indietro;                               /* che cosa rende Esc (o -1: niente) */
    int fuoco;                                  /* da dove si parte e dove si era all'uscita: barre, poi scelte, poi pulsanti */
} win_schermata;
int win_schermata_mostra(win_schermata *s);
extern int win_menu_iniziale;                 /* 0: con --dati il menu non si apre da solo prima del programma (solo con --menu) */
void win_togli_voce(const char *chiave);
int  win_voce_scelta(const win_voce *v);                       /* indice del valore attuale, o -1 */
void win_voci_di_base(void);
int  win_leggi_impostazioni(const char *percorso);
int  win_salva_impostazioni(void);
void win_applica_impostazioni(void);
/* Un'opzione dello strato per nome ("formato", "sincronia"...); valore NULL = opzione senza valore
 * accesa. da_file: solo quelle che hanno senso in un file. 0 = fatto, 1 = non è un'opzione, 2 = valore sbagliato. */
int  win_applica_opzione(const char *nome, const char *valore, int da_file);
void win_progetto_impostazioni(void);         /* facoltativa, del progetto: aggiunge le sue voci */
int  win_menu(void);                          /* il menu iniziale (--menu): 0 = gioca, 1 = esci, 2 = importa */
void win_strato_applica(void);                /* lo strato rilegge le impostazioni cambiate dal menu */

/* --- qualità dell'immagine (winfinto_sdl.c, winfinto_glide.c) ----------------------------------- */
enum { WIN_FILTRO_PIXEL, WIN_FILTRO_NITIDO, WIN_FILTRO_MORBIDO };
extern double win_gamma;                      /* gamma dell'immagine 3D finita (1 = niente): --gamma */
extern int win_antialias;                     /* campioni per pixel dell'antialias (0 = niente) */
extern int win_anisotropico;                  /* filtro anisotropico delle texture 3D (0 = niente) */
extern int win_mipmap;                        /* 1: mipmap per le texture 3D filtrate */
extern int win_filtro_2d;                     /* come si ingrandiscono le immagini 2D: WIN_FILTRO_... */

/* --- immagini al secondo (winfinto_sdl.c) ------------------------------------------------------ */
extern int win_fps_mostra;                    /* 1: contatore degli fps in alto a sinistra (in 3D) */
extern int win_fps_max;                       /* limite delle immagini al secondo in 3D (0 = nessuno) */
extern int win_sincronia;                     /* 1: aspetta la sincronia verticale dello schermo */

/* --- OpenGL (winfinto_sdl.c), per gli strati 3D come winfinto_glide.c ------------------------- */
int  win_gl_inizia3d(int larghezza, int altezza);   /* finestra OpenGL pronta e corrente; 0 se va */
void win_gl_area(int *x, int *y, int *l, int *h);   /* dove sta l'immagine del gioco, in pixel OpenGL */
void win_gl_visibile(int *x, int *y, int *l, int *h); /* la parte che si vede (con win_gl_ritaglio), in pixel OpenGL */
void win_gl_scambia(void);                          /* mostra l'immagine finita (e la salva, con --fotogrammi) */
void win_gl_fine3d(void);                           /* torna allo schermo 2D */
extern void (*win_gl_svuota)(void);                 /* lo strato 3D disegna quello che ha raccolto (o NULL) */
extern void (*win_gl_descrivi)(void);               /* F11: lo strato 3D descrive nel registro la prossima immagine (o NULL) */
void win_strato_inizio(void);                 /* facoltativa, di chi dà schermo e suono veri: prima dell'avvio */

/* --- suono (winfinto_directx.c) ------------------------------------------------------------- */
extern int win_suono_vero;                    /* 1 se qualcuno chiama win_mescola_suono() */
void win_mescola_suono(int16_t *uscita, int campioni, int frequenza);    /* stereo, 16 bit */
extern int win_suono_volume;                  /* in percento (100): i suoni del programma, non la musica */
void win_suono_musica(uint32_t oggetto, int si);   /* quel buffer di DirectSound segue win_cd_volume */
void win_suono_blocca(void);                  /* attorno alle modifiche fatte mentre l'altro thread mescola */
void win_suono_sblocca(void);

/* --- musica del CD (winfinto_cd.c) ------------------------------------------------------------ */
extern const char *win_cd_audio;              /* cartella con un WAV per traccia, o file .cue; NULL: nessun CD audio */
extern int win_cd_volume;                     /* in percento (100) */
void win_cd_mescola(int32_t *somma, int campioni, int frequenza);   /* aggiunge la musica (stereo) */
void win_cd_controlla(void);                  /* tempo e avvisi MM_MCINOTIFY: chiamata da PeekMessageA */

/* --- importazione dei dati dal disco di chi gioca (winfinto_importa.c) --------------------------- */
#define WIN_IMPORTA_MAX 32
typedef struct {
    const char *nome_dati;      /* nome della cartella dei dati dell'utente ("ultimate-race-pro") */
    const char *cartella;       /* cartella del programma sul CD ("ULTIM@TE RACE PRO"), "" o NULL = radice */
    const char *eseguibile;     /* l'eseguibile, dentro quella cartella */
    const char *sha1;           /* la sua impronta (la versione per cui vale la traduzione), o NULL */
    const char *versione;       /* come si descrive quella versione nei messaggi */
    const char *copia[WIN_IMPORTA_MAX];      /* file e cartelle da copiare (relativi alla cartella); NULL in fondo */
    const char *richiesti[WIN_IMPORTA_MAX];  /* quelli senza i quali non si parte */
} win_importazione;
extern win_importazione win_importa;
extern const char *win_dati;                  /* --dati: la cartella dei dati importati, o NULL */          /* il progetto la riempie in win_progetto_impostazioni() */
/* Avanzamento: cosa si sta copiando, frazione fatta; restituire 1 per fermare. */
typedef int (*win_avanzamento)(const char *cosa, double frazione, void *u);
const char *win_cartella_dati(void);          /* ~/.local/share/NOME (Linux), %APPDATA%/NOME (Windows) */
void win_percorso_dati(const char *dati, const char *dentro, char *out, size_t n);
void win_eseguibile_importato(const char *dati, char *out, size_t n);
int  win_dati_presenti(const char *dati);     /* 1 se l'eseguibile e i file richiesti ci sono */
int  win_musica_presente(const char *dati);   /* quante tracce WAV in DATI/musica */
/* Importa da una cartella, un CD montato o un'immagine (.iso, .bin, .cue). 0 = fatto; in msg
 * l'esito o l'errore, in inglese, da mostrare a chi gioca. */
int  win_importa_da(const char *origine, const char *dati, win_avanzamento f, void *u, char *msg, size_t n);
int  win_cerca_sorgenti(char sorgenti[][1024], int massimo);   /* dischi montati che contengono il programma */
int  win_importa_riga_di_comando(const char *origine, const char *dati);
int  win_prepara(const char *origine, const char *dati);     /* --prepara: per RecompLauncher, senza finestra */
int  win_pagina_importa(const char *dati, int obbligatoria);  /* nella finestra: 0 = dati pronti, 1 = esci */
/* Pagina di attesa con la barra dell'avanzamento (lavori lunghi fuori dal programma, per esempio la
 * preparazione del codice nel modo libreria): da richiamare a ogni passo; rende 1 se si chiude la finestra. */
int  win_pagina_attesa(const char *titolo, const char *cosa, double frazione);
extern double win_prepara_fino;   /* --prepara: le righe "progress" dell'importazione vanno da 0 a questo */
void win_prenota(void);
/* --- tempo e menu durante il gioco ---------------------------------------------------------- */
extern uint64_t win_pausa_us;                 /* tempo passato nel menu durante il gioco */
extern void (*win_orologio_avanza)(uint64_t us);   /* con WINFINTO_OROLOGIO=finto: chiamata a ogni passo dell'orologio */
uint64_t win_orologio_us(void);               /* l'orologio del programma (fermo durante il menu) */
extern int win_fps_finti;                     /* --fps-finti: in 3D l'orologio avanza di 1/N s a immagine (0 = no) */
void win_immagine_3d(void);                   /* un'immagine 3D è finita: con --fps-finti l'orologio fa un passo */
extern int win_menu_in_gioco;                 /* 1: Tab e il tasto Guide del pad aprono il menu (predefinito) */
/* Una pagina del progetto a tutta finestra, con il programma fermo come nel menu di Tab (una classifica,
 * una scelta...): titolo, riga sotto (o NULL), righe di testo e pulsanti. In una riga le colonne si
 * separano con '\t' e vengono allineate; una riga che comincia con '*' è in evidenza, una con '#' è
 * un'intestazione. Si usa con tastiera, mouse e pad. Rende il numero del pulsante scelto (Esc e B
 * scelgono l'ultimo), o -1 se la pagina non si può mostrare (senza finestra SDL, nel browser). */
int win_pagina(const char *titolo, const char *sotto, const char *const *righe, int n_righe,
               const char *const *pulsanti, int n_pulsanti);
int  win_menu_gioco(void);                    /* il menu durante il gioco: 0 = riprendi, 1 = esci */
int  win_menu_impostazioni(void);             /* lo stesso, aperto da un menu del programma: solo "Back" */
/* Al posto di "Quit game", durante una partita: win_menu_partita() dà il nome del pulsante ("Quit Race") o NULL se
 * non se ne sta giocando una; scelto, il menu si chiude e gira win_menu_esci_partita() (il programma continua). */
extern const char *(*win_menu_partita)(void);
extern void (*win_menu_esci_partita)(void);
void win_apri_menu(void);                     /* chiede il menu durante il gioco, come Tab: si apre al prossimo giro degli eventi */
void win_progetto_impostazioni_cambiate(void); /* facoltativa, del progetto: dopo il menu durante il gioco */                       /* tiene da parte le zone del programma (prima della finestra) */

/* --- maniglie (HANDLE) ---------------------------------------------------------------------- */
enum { WIN_M_LIBERA, WIN_M_FILE, WIN_M_RICERCA, WIN_M_MAPPA, WIN_M_HEAP, WIN_M_ALTRO };
typedef struct { int tipo; int fd; void *dati; uint32_t n; } win_maniglia;
uint32_t win_nuova_maniglia(int tipo, int fd, void *dati);
win_maniglia *win_maniglia_di(uint32_t h, int tipo);          /* NULL se non è di quel tipo */
void win_chiudi_maniglia(uint32_t h);

#endif
