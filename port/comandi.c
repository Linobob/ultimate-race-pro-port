/* Comandi in gara: tastiera e pad insieme (nota 63).
 *
 * Il gioco tiene tre colonne di comandi (joystick, tastiera, custom) e ne usa una sola: 0x43c490 copia la
 * colonna scelta (CONTROLES, a +0x1e del blocco dei parametri) nella tabella della gara 0x8d5800 (13 codici), e a
 * ogni immagine 0x4a21a0 chiede a 0x4a1d20 il valore di ogni comando (ECX = comando, EDX = double da 0 a 1, in pila
 * l'indirizzo di un flag: 1 se il valore viene da un joystick). Un codice è un tasto (VK_) oppure, con il byte basso
 * a 0xff, un asse o un pulsante del joystick: un codice solo per comando, quindi o la tastiera o il pad.
 *
 * Qui la tabella della gara è sempre la colonna custom, che diventa "Keyboard" (solo tasti), e il pad ha una
 * colonna nostra, "Gamepad": un elemento di win_pad_elemento (retro-tools) per comando, salvato in
 * comandi-pad.txt accanto alle impostazioni. 0x4a1d20 rende il più alto dei due valori: tutti e due attivi.
 *
 * I comandi del gioco (0x4a1d20) e quelli del menu (l'ordine delle righe nella pagina dei comandi e dell'oggetto
 * CONTROLS) non hanno lo stesso ordine: 0x433270 copia la riga k del menu nel comando DEL_MENU[k]. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "winfinto.h"

enum { COMANDI = 12 };
static const int DEL_MENU[COMANDI] = { 0, 1, 2, 3, 6, 4, 5, 7, 10, 9, 12, 11 };
/* accelera RT, frena LT, sterzo con la levetta sinistra, freno a mano X, marcia su B, giù A, vista Y,
   radar RB, fari LB, pausa Start, strumenti Back */
static const int PREDEFINITI[COMANDI] = { 15, 14, 16, 17, 2, 1, 0, 3, 5, 4, 7, 6 };
static int pad_di[COMANDI], letti;
/* Il volante (nota 69): un win_manopola di retro-tools per comando, calibrato da chi gioca ("Customize Wheel"), e i
 * pulsanti per i menu (win_menu_ingressi). In comandi-volante.txt. Senza la curva della sensibilità: è lineare, e
 * quanto girare lo decide la calibrazione. */
static win_manopola volante_di[COMANDI];

static const char *file_pad(void)
{
    static char p[1024];
    if (!win_opz.scritture) return NULL;
    snprintf(p, sizeof p, "%s/comandi-pad.txt", win_opz.scritture);
    return p;
}
static const char *file_volante(void)
{
    static char p[1024];
    if (!win_opz.scritture) return NULL;
    snprintf(p, sizeof p, "%s/comandi-volante.txt", win_opz.scritture);
    return p;
}
/* I dispositivi del volante non sono più pad: un pedale lasciato sembrerebbe una levetta tenuta in fondo. */
static void volante_a_parte(void)
{
    int n = 0;
    memset(win_pad_a_parte, 0, sizeof win_pad_a_parte);
    for (int k = 0; k < COMANDI; k++) {
        if (!volante_di[k].tipo) continue;
        int c = 0;
        while (c < n && strcmp(win_pad_a_parte[c], volante_di[k].id)) c++;
        if (c == n && n < WIN_PAD_MAX) snprintf(win_pad_a_parte[n++], sizeof win_pad_a_parte[0], "%s", volante_di[k].id);
    }
}
static void leggi_volante(void)
{
    const char *p = file_volante();
    FILE *f = p ? fopen(p, "r") : NULL;
    if (!f) return;
    char riga[160];
    while (fgets(riga, sizeof riga, f)) {
        int k, da = 0;
        win_manopola i;
        if (sscanf(riga, "comando%d = %n", &k, &da) == 1 && da && k >= 0 && k < COMANDI) {
            if (!win_manopola_leggi(riga + da, &i)) volante_di[k] = i;
        } else if (sscanf(riga, "menu%d = %n", &k, &da) == 1 && da && k >= 0 && k < WIN_MENU_INGRESSI) {
            if (!win_manopola_leggi(riga + da, &i)) win_menu_ingressi[k] = i;
        }
    }
    fclose(f);
    volante_a_parte();
}
void urp_volante_salva(void)
{
    volante_a_parte();
    const char *p = file_volante();
    FILE *f = p ? fopen(p, "w") : NULL;
    if (!f) { win_log("comandi: %s non scritto", p ? p : "(niente cartella delle scritture)"); return; }
    char t[120];
    fprintf(f, "# volante: comandi (righe della pagina dei comandi) e pulsanti dei menu (su, giu, sinistra, destra, conferma, indietro, menu)\n");
    for (int k = 0; k < COMANDI; k++) { win_manopola_scrivi(&volante_di[k], t, sizeof t); fprintf(f, "comando%d = %s\n", k, t); }
    for (int k = 0; k < WIN_MENU_INGRESSI; k++) { win_manopola_scrivi(&win_menu_ingressi[k], t, sizeof t); fprintf(f, "menu%d = %s\n", k, t); }
    fclose(f);
}
static void leggi(void)
{
    if (letti) return;
    letti = 1;
    leggi_volante();
    memcpy(pad_di, PREDEFINITI, sizeof pad_di);
    const char *p = file_pad();
    FILE *f = p ? fopen(p, "r") : NULL;
    if (!f) return;
    char riga[128];
    while (fgets(riga, sizeof riga, f)) {
        int k, e;
        if (sscanf(riga, "comando%d = %d", &k, &e) == 2 && k >= 0 && k < COMANDI && e >= -1 && e < WIN_PAD_ELEMENTI) pad_di[k] = e;
    }
    fclose(f);
}
static void salva(void)
{
    const char *p = file_pad();
    FILE *f = p ? fopen(p, "w") : NULL;
    if (!f) { win_log("comandi: %s non scritto", p ? p : "(niente cartella delle scritture)"); return; }
    fprintf(f, "# elementi del pad per i comandi (righe della pagina dei comandi): numeri di win_pad_elemento, -1 nessuno\n");
    for (int k = 0; k < COMANDI; k++) fprintf(f, "comando%d = %d\n", k, pad_di[k]);
    fclose(f);
}

win_manopola *urp_volante_di(int k) { leggi(); return &volante_di[k]; }
/* Un ingresso per un comando solo, come per i tasti: chi lo aveva prende quello vecchio. */
static int stesso(const win_manopola *a, const win_manopola *b)
{
    return a->tipo && a->tipo == b->tipo && a->numero == b->numero && !strcmp(a->id, b->id)
        && (a->tipo != WIN_INGRESSO_ASSE || (a->a > a->da) == (b->a > b->da));
}
void urp_volante_metti(win_manopola *tabella, int quanti, int k, const win_manopola *nuovo)
{
    win_manopola prima = tabella[k];
    for (int j = 0; j < quanti; j++) if (j != k && stesso(&tabella[j], nuovo)) tabella[j] = prima;
    tabella[k] = *nuovo;
}
void urp_volante_azzera(void)
{
    leggi();
    memset(volante_di, 0, sizeof volante_di);
    memset(win_menu_ingressi, 0, sizeof win_menu_ingressi);
    urp_volante_salva();
}

int urp_pad_di(int k) { leggi(); return k >= 0 && k < COMANDI ? pad_di[k] : -1; }
void urp_pad_imposta(int k, int e)
{
    leggi();
    if (k < 0 || k >= COMANDI) return;
    int prima = pad_di[k];
    for (int j = 0; j < COMANDI; j++)       /* un elemento per un comando solo: chi lo aveva prende quello vecchio */
        if (j != k && pad_di[j] == e) pad_di[j] = prima;
    pad_di[k] = e;
    salva();
}
void urp_pad_predefiniti(void) { leggi(); memcpy(pad_di, PREDEFINITI, sizeof pad_di); salva(); }

/* 0x43baa0: le impostazioni di fabbrica, solo se nel registro non ce ne sono; alla fine le salva con 0x43c010 (ECX =
 * GeneralParameters). La colonna custom del 1998 accelera con Maiusc (+0x17e = 0x10): qui, per chi parte da zero, con
 * Freccia su. Si cambia prima che le salvi, se no al secondo avvio tornerebbe Maiusc. */
static int di_fabbrica;
void f_43baa0_originale(void);
void f_43baa0(void) { di_fabbrica = 1; f_43baa0_originale(); di_fabbrica = 0; }
void f_43c010_originale(void);
void f_43c010(void)
{
    if (di_fabbrica) M32(ECX + 0x17eu) = 0x26;
    f_43c010_originale();
}

/* 0x43c490: sempre la colonna custom (la tastiera); il pad lo aggiungiamo noi in 0x4a1d20. */
void f_43c490_originale(void);
void f_43c490(void)
{
    if (M32(ECX + 0x1e) != 2) { win_log("comandi: colonna %u -> 2 (tastiera; il pad e' a parte)", M32(ECX + 0x1e)); M32(ECX + 0x1e) = 2; }
    f_43c490_originale();
}

/* Il valore di un comando: il più alto fra il tasto e l'elemento del pad. La croce, se non è assegnata ad
 * altro, vale anche come la levetta sinistra (com'era col joystick). Levette e grilletti passano per la
 * curva della sensibilità del gioco (esponente a 0x537ae0, calcolato da 0x4a1e10), come gli assi del joystick. */
/* "Steering response" (Settings, Controls; nota 78): una curva in più solo per lo sterzo con una levetta, dopo
 * quella della sensibilità. L'esponente schiaccia il centro e lascia intatto il fondo corsa: 1 = come prima. */
static double curva_sterzo = 1;
void urp_sterzo_applica(void)
{
    const char *v = win_impostazione("sterzo-pad");
    curva_sterzo = v && !strcmp(v, "molto-morbido") ? 2.0 : v && !strcmp(v, "morbido") ? 1.5 : 1.0;
}

/* "Steering speed" (Settings, Controls; nota 82): quanto in fretta può CRESCERE lo sterzo dato da una levetta.
 * Con i tasti il gioco porta le ruote verso il fondo corsa un po' alla volta (0x4599f0: a ogni passo della fisica
 * un pezzo di ciò che manca, costante di tempo (1 + angolo) / MF64(0x537ae8), circa 0,2-0,3 s); con un asse invece
 * a ogni passo fa subito un quarto della strada, cioè in tre centesimi di secondo le ruote sono dove dice la
 * levetta. Buttata a fondo di colpo, l'auto si trova lo sterzo tutto girato e slitta. Qui il valore dato al gioco
 * (sinistra e destra insieme, da -1 a 1) sale al massimo di 1/secondi al secondo; scendere verso il centro e
 * cambiare lato sono immediati. 0 = nessun limite, com'era. */
static double sterzo_secondi;                   /* dal centro al fondo corsa */
static double sterzo_chiesto[2];                /* sinistra, destra: l'ultimo valore della levetta, già con le curve */
static double sterzo_dato;                      /* quello che arriva al gioco: negativo a sinistra */
static uint64_t sterzo_quando;
static void sterzo_avanza(void)
{
    double chiesto = sterzo_chiesto[1] - sterzo_chiesto[0];
    uint64_t ora = win_orologio_us();
    /* l'orologio del programma nei menu corre e poi torna indietro: mai un salto, né all'indietro */
    double passato = ora > sterzo_quando ? (double)(ora - sterzo_quando) / 1e6 : 0;
    if (passato > 0.1) passato = 0.1;
    sterzo_quando = ora;
    if (sterzo_secondi <= 0) { sterzo_dato = chiesto; return; }
    if (chiesto == 0 || (chiesto > 0) != (sterzo_dato > 0)) sterzo_dato = 0;        /* al centro, o dall'altra parte */
    if (fabs(chiesto) <= fabs(sterzo_dato)) { sterzo_dato = chiesto; return; }      /* si torna indietro subito */
    double passo = passato / sterzo_secondi;
    if (chiesto > 0) { sterzo_dato += passo; if (sterzo_dato > chiesto) sterzo_dato = chiesto; }
    else { sterzo_dato -= passo; if (sterzo_dato < chiesto) sterzo_dato = chiesto; }
}

void urp_sterzo_velocita_applica(void)
{
    static const struct { const char *nome; double secondi; } V[] = {
        { "rapida", 0.15 }, { "media", 0.3 }, { "lenta", 0.5 }, { "molto-lenta", 0.8 },
    };
    const char *v = win_impostazione("sterzo-velocita"), *prova = getenv("URP_STERZO_SECONDI");
    sterzo_secondi = 0;
    for (size_t k = 0; v && k < sizeof V / sizeof V[0]; k++) if (!strcmp(v, V[k].nome)) sterzo_secondi = V[k].secondi;
    if (prova) sterzo_secondi = atof(prova);    /* solo per le prove */
}

int (*urp_prova_comando)(int comando, x86_f64 *valore);     /* solo per le prove (port/mister/prova.c): guida da sola */
void f_4a1d20_originale(void);
void f_4a1d20(void)
{
    uint32_t comando = ECX, valore = EDX, flag = M32(ESP + 4);
    static int prova = -1;
    if (prova < 0) prova = getenv("URP_COMANDI_PROVA") != NULL;
    f_4a1d20_originale();
    if (urp_prova_comando && urp_prova_comando((int)comando, &MF64(valore))) { M32(flag) = 0; return; }
    if (prova && MF64(valore) > 0) win_log("comandi: comando %u, tastiera = %.2f (flag %u)", comando, MF64(valore), M32(flag));
    leggi();
    int k = 0;
    while (k < COMANDI && DEL_MENU[k] != (int)comando) k++;
    if (k == COMANDI) return;
    double w = win_manopola_valore(&volante_di[k]);
    if (w > MF64(valore)) { MF64(valore) = w; M32(flag) = volante_di[k].tipo == WIN_INGRESSO_ASSE; }
    if (prova && w > 0) win_log("comandi: comando %u (riga %d), volante = %.2f", comando, k, w);
    if (pad_di[k] < 0) return;
    int e = pad_di[k];
    double v = win_pad_elemento(e);
    if (win_pad_elemento_analogico(e) && v > 0) {
        double esp = MF64(0x537ae0u);
        if (esp > 0.05 && esp < 20) v = pow(v, esp);
        if (e >= 16 && (k == 2 || k == 3)) v = pow(v, curva_sterzo);
    }
    int analogico = win_pad_elemento_analogico(e) && v > 0;
    if (e >= 16 && e <= 19) {
        /* Un pad senza levette può arrivare con la croce al posto della levetta sinistra, sempre a fondo corsa (sul
         * MiSTer la croce di quei pad muove la levetta, e il driver la toglie dalla croce). Come levetta sarebbe uno
         * sterzo tutto o niente; come tasto passa per la sensibilità della tastiera del gioco. Finché la levetta
         * non si è mai vista a metà corsa, il fondo corsa vale quindi come un tasto. */
        static int a_meta;
        double grezzo = win_pad_elemento(e);
        if (grezzo > 0.08 && grezzo < 0.92) a_meta = 1;
        if (!a_meta && grezzo >= 0.92) { v = 1.0; analogico = 0; }
    }
    if (e >= 16 && e <= 19) {               /* levetta sinistra: anche la croce, se libera */
        static const int CROCE[4] = { 12, 13, 10, 11 };
        int c = CROCE[e - 16], libera = 1;
        for (int j = 0; j < COMANDI; j++) if (pad_di[j] == c) libera = 0;
        if (libera && win_pad_elemento(c) > v) { v = win_pad_elemento(c); analogico = 0; }
    }
    if (k == 2 || k == 3) {                     /* sterzo: una levetta non lo fa crescere più in fretta di così */
        double chiesto = v;
        sterzo_chiesto[k - 2] = analogico && e >= 16 ? v : 0;
        sterzo_avanza();
        if (analogico && e >= 16) v = k == 2 ? (sterzo_dato < 0 ? -sterzo_dato : 0) : (sterzo_dato > 0 ? sterzo_dato : 0);
        if (prova && chiesto != v) win_log("comandi: comando %u, sterzo chiesto %.2f, dato %.2f", comando, chiesto, v);
    }
    if (v > MF64(valore)) { MF64(valore) = v; M32(flag) = (uint32_t)analogico; }
    if (prova && v > 0) win_log("comandi: comando %u (riga %d), pad %s = %.2f (%s)", comando, k, win_pad_elemento_nome(e), v, analogico ? "levetta" : "come un tasto");
}

/* --- "Quit Race" nel menu di Tab (nota 66) -------------------------------------------------------------------
 * Durante una gara (o un replay) il pulsante "Quit game" del menu diventa "Quit Race" ("Quit Replay"): esce solo
 * da lì, come fa chi gioca con Esc e poi F1 nella pausa del gioco. Qui si fa lo stesso: chiuso il menu, quando il
 * gioco chiede lo stato di un tasto (0x4c9130, ECX = codice VK_, vedi rete.c) riceve "premuto" per Esc per un
 * attimo, poi, dopo una pausa, per F1. Così passa per la sua strada normale (fine della gara, classifica...).
 * Quale gara sia in corso lo dice campionato.c (urp_partita: 1 gara, 2 replay, attorno a RUNGAME). */
int urp_partita(void);
static uint64_t finti_da;                       /* orologio del programma all'inizio della sequenza (0 = niente) */
static const struct { int vk; unsigned da, a; } FINTI[] = {   /* millisecondi dall'inizio */
    { 0x1b, 50, 250 },                          /* Esc: la pausa */
    { 0x70, 650, 850 },                         /* F1: esci */
};

static const char *partita_nome(void)
{
    int p = urp_partita();
    return p == 2 ? "Quit Replay" : p == 1 ? "Quit Race" : NULL;
}
static int finti_chiesti;                       /* il menu l'ha chiesto: si parte alla prima domanda del gioco */
/* L'orologio del programma dentro il menu corre e alla chiusura torna indietro del tempo passato lì: l'inizio
 * della sequenza si prende dopo, alla prima domanda del gioco su un tasto. */
static void esci_partita(void) { finti_chiesti = 1; win_log("comandi: esco dalla gara (Esc, poi F1)"); }

/* --- Pulsanti fissi del pad dove il gioco vuole la tastiera (nota 81) ------------------------------------------
 * Nei filmati (inizio e titoli di coda; urp_in_filmato, gioco.c) A o Start valgono Esc: li saltano.
 * A gara finita (classifica o "Time Over": la fase del gioco, [[0x567118] + 4 * [0x567114]], vale 18, 19 o 20;
 * i tasti li chiede 0x44add0, la stessa della pausa, dove invece il pad non deve valere) A vale F1 (avanti),
 * X vale F2 (di nuovo, o contro il fantasma), Y vale F3 (salva replay o fantasma).
 * Un pulsante tenuto premuto da prima non conta (A può essere l'acceleratore, o il "Quit" appena scelto):
 * prima i quattro pulsanti devono essersi visti tutti rilasciati da quando il gioco ha iniziato a chiedere. */
int urp_in_filmato;
static int fine_gara(void)
{
    if (urp_partita() != 1) return 0;
    uint32_t tabella = M32(0x567118u), indice = M32(0x567114u);
    if (!tabella || indice > 64) return 0;
    uint32_t fase = M32(tabella + 4 * indice);
    return fase >= 18 && fase <= 20;
}
static int pad_fisso(uint32_t vk)
{
    static int armati; static uint64_t ultima;
    int urp_fine_gara = !urp_in_filmato && fine_gara();
    if (!urp_in_filmato && !urp_fine_gara) return 0;
    uint64_t ora = win_orologio_us();
    if (ora - ultima > 700000) armati = 0;                  /* il gioco ricomincia a chiedere: un filmato o una fine gara nuovi */
    ultima = ora;
    int a = win_pad_elemento(0) >= 0.5, x = win_pad_elemento(2) >= 0.5, y = win_pad_elemento(3) >= 0.5, s = win_pad_elemento(7) >= 0.5;
    if (!armati) { if (!a && !x && !y && !s) armati = 1; return 0; }
    int si = urp_in_filmato ? vk == 0x1b && (a || s) : (vk == 0x70 && a) || (vk == 0x71 && x) || (vk == 0x72 && y);
    if (si) { static uint64_t detto; if (ora - detto > 1000000) { detto = ora; win_log("comandi: pad, %s", urp_in_filmato ? "salto il filmato" : vk == 0x70 ? "A = F1" : vk == 0x71 ? "X = F2" : "Y = F3"); } }
    return si;
}

/* 1 se il tasto vk va dato per premuto adesso */
int (*urp_prova_tasto)(uint32_t vk);            /* solo per le prove (port/mister/prova.c) */
int urp_tasto_finto(uint32_t vk)
{
    if (urp_prova_tasto && urp_prova_tasto(vk)) return 1;
    if (pad_fisso(vk)) return 1;
    if (finti_chiesti) { finti_chiesti = 0; finti_da = win_orologio_us(); if (!finti_da) finti_da = 1; }
    if (!finti_da) return 0;
    uint64_t ms = (win_orologio_us() - finti_da) / 1000;
    if (ms > 2000 || !urp_partita()) { finti_da = 0; return 0; }
    for (size_t k = 0; k < sizeof FINTI / sizeof FINTI[0]; k++)
        if ((uint32_t)FINTI[k].vk == vk && ms >= FINTI[k].da && ms < FINTI[k].a) return 1;
    return 0;
}

void urp_comandi_leggi(void) { leggi(); }        /* all'avvio: i pulsanti del volante servono già nel menu principale */
void urp_comandi_menu(void)
{
    win_menu_partita = partita_nome;
    win_menu_esci_partita = esci_partita;
}
