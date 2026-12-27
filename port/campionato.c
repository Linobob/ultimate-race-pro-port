/* campionato.c — un campionato a punti, che il gioco non ha (note 20, 21 e 24).
 *
 * Con la voce "Championship" del nostro menu accesa, quando il gioco arriva ai suoi menu compare una
 * pagina nostra: calendario, classifica e "Start race". La gara è quella del gioco: scriviamo pista e
 * giri nelle variabili del suo menu e gli facciamo eseguire le azioni dei suoi pulsanti ("Play vs CPU"
 * e la bandiera a scacchi). Quando torna ai menu leggiamo l'ordine d'arrivo dalla sua memoria, diamo i
 * punti e salviamo tutto in campionato.txt, accanto alle impostazioni.
 * Indirizzi e strutture: eseguibile del CD, 10 marzo 1998.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "winfinto.h"

#define AUTO 8                                  /* il giocatore (0) e le sette squadre del gioco (1-7) */
#define GARE 8                                  /* al massimo, per coppa */
#define COPPE 4
static const int punti_per_posizione[AUTO] = { 10, 8, 6, 5, 4, 3, 2, 1 };
static const char *const squadre[AUTO - 1] = {  /* "Opponent 0"..."Opponent 6", tabella a 0x521028 */
    "EQUIPE ULTIMATE", "TEAM FENRIS", "DUST DEVIL", "HARBINGER 6", "ROCINANTE RACER", "DELTA PRIMER", "KALISTO SPECIAL" };
static const char *const circuiti[4] = { "West Coast", "South West", "Middle West", "Dordogne" };
static const char *const condizioni[4] = { "day", "rain", "night", "storm" };   /* 0x5096e4 */
/* La versione è il file (nota 51): 0 Day, tracciato normale; 1 Night, al contrario; 2 Rainy, specchiato e al
 * contrario; 3 Storm, specchiato. Il tempo è quello della versione, come nella gara singola. */
static const char *const VERSIONE[4] = { "Day", "Night", "Rainy", "Storm" };
static const char *const TRACCIATO[4] = { "normal", "reversed", "mirr.+rev.", "mirrored" };
static const int TEMPO_DI[4] = { 0, 2, 1, 3 };  /* versione -> condizioni a 0x5096e4 */
static const char *const LIVELLI[3] = { "easy", "normal", "hard" };    /* DIFFICULTY 0, 1, 2 */

/* Le coppe (nota 55): calendari fissi, difficoltà crescente, tutte aperte da subito (nota 70).
 * Le piste sono NUMERO_CIRCUIT: 1 + circuito + 4 * versione (TRCK001...TRCK016). */
static const struct coppa {
    const char *nome;
    int difficolta, n;
    int pista[GARE];
} COPPA[COPPE] = {
    { "Rookie Cup",   0, 3, { 1, 2, 4 } },                              /* di giorno, tracciati normali */
    { "Night Series", 1, 4, { 5, 6, 7, 8 } },                           /* di notte, al contrario */
    { "Rain Masters", 2, 4, { 9, 10, 11, 12 } },                        /* pioggia, specchiate e al contrario */
    { "Ultim@te Cup", 2, 8, { 13, 10, 7, 4, 5, 14, 11, 16 } },          /* tutti i circuiti e le versioni, finale nella tempesta */
};
static int circuito(int numero) { return (numero - 1) & 3; }
static int versione(int numero) { return ((numero - 1) >> 2) & 3; }
#define PISTE_TUTTE 17                         /* NUMERO_CIRCUIT 0-16: la Training Track e i 16 file */

/* memoria del gioco */
#define MENU            0x876718u               /* oggetto dei menu; [0] = prima variabile */
#define ENTITA          0x7b8140u               /* tabella delle entità della gara, righe da 0x11e */
#define N_ENTITA        0x7c1860u
#define POSIZIONI       0x836b80u               /* posizione dal vivo, un intero per entità */
#define ARRIVI          0x83e200u               /* 16 righe da 0x40, vedi nota 20 */
#define CONDIZIONI      0x5096e4u
void f_435110(void);                            /* esegue il testo di un'azione dei menu: ECX menu, EDX testo */
/* La pagina è di retro-tools (pull request n. 25): con un retro-tools più vecchio il campionato resta spento. */
int win_pagina(const char *titolo, const char *sotto, const char *const *righe, int n_righe,
               const char *const *pulsanti, int n_pulsanti) __attribute__((weak));

static struct {
    int coppa;                                  /* quella scelta nella pagina */
    struct {
        int gara;                               /* gare già corse */
        int punti[AUTO], ultima[AUTO];          /* ultima: posizione nell'ultima gara (1-8), 0 = ritirato */
        int migliore;                           /* il miglior posto finale del giocatore (0: mai finita) */
    } k[COPPE];
    char giocatore[32];
    int giri;                                   /* giri di ogni gara (2, 3, 4, 6): si scelgono nella pagina */
    int vinta[PISTE_TUTTE];                     /* gare singole contro il computer vinte: livello più alto + 1 (0: mai) */
} c;
#define C (c.k[c.coppa])
#define CC (COPPA[c.coppa])
static int attivo, in_gara, singola;            /* singola: una gara di Play Vs CPU, solo per sapere chi vince */
static char messaggio[160];

/* --- file ---------------------------------------------------------------------------------------- */
static const char *percorso(void)
{
    static char p[1200];
    if (!win_opz.scritture) return NULL;
    snprintf(p, sizeof p, "%s/campionato.txt", win_opz.scritture);
    return p;
}

static void salva(void)
{
    const char *p = percorso();
    FILE *f = p ? fopen(p, "w") : NULL;
    if (!f) { if (p) win_log("Campionato: non riesco a scrivere %s", p); return; }
    fprintf(f, "# Ultim@te Race Pro championships, written by the game\ncoppa = %d\ngiocatore = %s\ngiri = %d\n", c.coppa, c.giocatore, c.giri);
    for (int k = 0; k < PISTE_TUTTE; k++) if (c.vinta[k]) fprintf(f, "vinta%d = %d\n", k, c.vinta[k]);
    for (int k = 0; k < COPPE; k++) {
        fprintf(f, "coppa%d = %d %d\n", k, c.k[k].gara, c.k[k].migliore);
        for (int a = 0; a < AUTO; a++) fprintf(f, "coppa%d_punti%d = %d %d\n", k, a, c.k[k].punti[a], c.k[k].ultima[a]);
    }
    fclose(f);
}

/* I giri di ogni gara: quelli scelti nella pagina, o 3. */
static const int GIRI[4] = { 2, 3, 4, 6 };
static int giri_scelti(void)
{
    for (int k = 0; k < 4; k++) if (GIRI[k] == c.giri) return c.giri;
    return 3;
}

/* Ricomincia la coppa scelta (la classifica torna a zero; il miglior posto resta). */
static void nuovo(void)
{
    int migliore = C.migliore;
    memset(&C, 0, sizeof C);
    C.migliore = migliore;
    win_log("Campionato: %s da capo", CC.nome);
    salva();
}

static void carica(void)
{
    const char *p = percorso();
    FILE *f = p ? fopen(p, "r") : NULL;
    char riga[200];
    memset(&c, 0, sizeof c);
    strcpy(c.giocatore, "PLAYER");
    c.giri = 3;
    if (!f) { win_log("Campionato: nessun %s, si parte dalla %s", p ? p : "file", COPPA[0].nome); return; }
    int nuovo_formato = 0;
    while (fgets(riga, sizeof riga, f)) {
        int k, n, a, b;
        char nome[32];
        if (sscanf(riga, "coppa%d_punti%d = %d %d", &k, &n, &a, &b) == 4) {
            if (k >= 0 && k < COPPE && n >= 0 && n < AUTO) { c.k[k].punti[n] = a; c.k[k].ultima[n] = b; }
        } else if (sscanf(riga, "coppa%d = %d %d", &k, &a, &b) == 3) {
            if (k >= 0 && k < COPPE) { c.k[k].gara = a < 0 ? 0 : a > COPPA[k].n ? COPPA[k].n : a; c.k[k].migliore = b; }
        } else if (sscanf(riga, "vinta%d = %d", &k, &a) == 2) {
            if (k >= 0 && k < PISTE_TUTTE && a >= 0 && a <= 3) c.vinta[k] = a;
        } else if (sscanf(riga, "coppa = %d", &a) == 1) { c.coppa = a >= 0 && a < COPPE ? a : 0; nuovo_formato = 1; }
        else if (sscanf(riga, "giri = %d", &a) == 1) c.giri = a;
        else if (sscanf(riga, "giocatore = %31[^\n]", nome) == 1) strcpy(c.giocatore, nome);
    }
    fclose(f);
    if (!nuovo_formato) {       /* il campionato a caso di prima delle coppe: si riparte dalla prima */
        int giri = c.giri;
        memset(c.k, 0, sizeof c.k); memset(c.vinta, 0, sizeof c.vinta); c.coppa = 0; c.giri = giri;
        win_log("Campionato: %s è del campionato di prima, si parte dalla %s", p, COPPA[0].nome);
        return;
    }
    win_log("Campionato: ripreso da %s, %s, %d gare corse su %d", p, CC.nome, C.gara, CC.n);
}

/* --- il gioco ------------------------------------------------------------------------------------ */
/* Una variabile dei menu del gioco: lista concatenata, nome (maiuscolo) a +8, valore a +0x4c,
 * massimo a +0x54, successiva a +4. */
static uint32_t variabile(const char *nome)
{
    uint32_t menu = M32(MENU), nodo = menu ? M32(menu) : 0;
    for (int k = 0; nodo && k < 2000; k++, nodo = M32(nodo + 4))
        if (!strcmp(S(nodo + 8), nome)) return nodo;
    return 0;
}

static int partita;                             /* durante RUNGAME: 1 una gara, 2 un replay (per "Quit Race") */
int urp_partita(void) { return partita; }

static void azione(const char *testo)
{
    int prima = partita;
    if (strstr(testo, "RUNGAME")) partita = strstr(testo, "REPLAY") ? 2 : 1;
    static uint32_t dove;
    if (!dove) dove = G(win_alloca(64, 1));
    snprintf(S(dove), 64, "%s", testo);
    ECX = M32(MENU); EDX = dove;
    ESP -= 4;                                   /* il posto dell'indirizzo di ritorno, che la funzione toglie */
    f_435110();
    partita = prima;
}

/* per menu.c */
uint32_t urp_variabile(const char *nome) { return variabile(nome); }
void urp_azione(const char *testo) { azione(testo); }

/* Chi è un'auto della tabella delle entità: 0 il giocatore, 1-7 le squadre, -1 altro. */
static int chi_e(uint32_t e)
{
    int tipo = M8(e + 0x3d);
    const char *nome = S(e + 0xc);
    if (tipo == 3) return 0;
    if (tipo != 6) return -1;
    const char *cifra = nome + strlen(nome);
    while (cifra > nome && cifra[-1] >= '0' && cifra[-1] <= '9') cifra--;
    int n = *cifra ? atoi(cifra) : -1;
    return n >= 0 && n < AUTO - 1 ? n + 1 : -1;
}

/* A ogni immagine della gara: stato (bit 0xc0 a +0x81: 0xc0 arrivata, 0x80 eliminata) e posizione
 * dal vivo di ogni auto. Tornati ai menu la tabella delle entità non vale più. */
static struct { int viste; int stato[AUTO], posizione[AUTO]; } foto;
static void fotografa(void)
{
    int n = (int)M32(N_ENTITA), viste = 0, stato[AUTO] = { 0 }, posizione[AUTO] = { 0 }, occupate = 0;
    if (n < 2 || n > 64) return;
    for (int i = 0; i < n; i++) {
        uint32_t e = ENTITA + (uint32_t)i * 0x11e;
        int chi = chi_e(e);
        if (chi < 0) continue;
        stato[chi] = M8(e + 0x81) & 0xc0;
        posizione[chi] = (int)M32(POSIZIONI + 4 * (uint32_t)i);
        if (posizione[chi] >= 1 && posizione[chi] <= AUTO) occupate |= 1 << (posizione[chi] - 1);
        viste++;
    }
    /* vale solo una fotografia sensata: tutte le auto, ognuna con la sua posizione da 1 a 8
     * (mentre il gioco smonta la gara la tabella non lo è più) */
    if (viste != AUTO || occupate != (1 << AUTO) - 1) return;
    memcpy(foto.stato, stato, sizeof stato);
    memcpy(foto.posizione, posizione, sizeof posizione);
    foto.viste = viste;
    for (int i = 0; i < n; i++) {
        uint32_t e = ENTITA + (uint32_t)i * 0x11e;
        if (chi_e(e) != 0) continue;
        const char *nome = S(e + 0xc);
        if (!strncmp(nome, "Car", 3)) nome += 3;
        if (*nome) snprintf(c.giocatore, sizeof c.giocatore, "%s", nome);
    }
}

/* 0x406070: a ogni immagine della gara, la luce secondo le condizioni (0x406220, subito dopo, fa la
 * pioggia). In campionato le condizioni sono quelle della versione della pista, come nella gara singola. */
void f_406070_originale(void);
void f_406070(void)
{
    if (in_gara) {
        M32(CONDIZIONI) = (uint32_t)TEMPO_DI[versione(CC.pista[C.gara])];
        fotografa();
    } else if (singola) fotografa();
    f_406070_originale();
}

/* La classifica: chi ha più punti, a pari punti chi è andato meglio nell'ultima gara. */
static void classifica(int ordine[AUTO])
{
    for (int k = 0; k < AUTO; k++) ordine[k] = k;
    for (int a = 0; a < AUTO; a++)
        for (int b = a + 1; b < AUTO; b++) {
            int x = ordine[a], y = ordine[b];
            int ux = C.ultima[x] ? C.ultima[x] : 9, uy = C.ultima[y] ? C.ultima[y] : 9;
            if (C.punti[y] > C.punti[x] || (C.punti[y] == C.punti[x] && uy < ux)) { ordine[a] = y; ordine[b] = x; }
        }
}
static int posto_del_giocatore(void)
{
    int ordine[AUTO];
    classifica(ordine);
    for (int k = 0; k < AUTO; k++) if (ordine[k] == 0) return k + 1;
    return AUTO;
}
static const char *ordinale(int n) { static const char *o[] = { "1st", "2nd", "3rd", "4th", "5th", "6th", "7th", "8th" }; return n >= 1 && n <= 8 ? o[n - 1] : "-"; }

/* Chi ha finito la gara, in ordine di tempo, dalla tabella degli arrivi (gli eliminati no): ordine[] e messo[]
 * con 0 = giocatore, 1-7 = squadre. Rende quanti sono. */
static int arrivati(int ordine[AUTO], int messo[AUTO])
{
    int n = 0;
    uint32_t tempi[AUTO];
    for (int r = 0; r < 16; r++) {
        uint32_t riga = ARRIVI + (uint32_t)r * 0x40;
        const char *nome = S(riga + 0x14);
        if (!*nome || !M32(riga + 0x38) || MF64(riga + 0xc) != 0.0) continue;        /* non arrivato, o eliminato */
        int chi = 0;
        for (int k = 0; k < AUTO - 1; k++) if (!strcmp(nome, squadre[k])) chi = k + 1;
        if (messo[chi] || n >= AUTO) continue;
        uint32_t t = M32(riga + 4);
        int dove = n++;
        while (dove > 0 && tempi[dove - 1] > t) { ordine[dove] = ordine[dove - 1]; tempi[dove] = tempi[dove - 1]; dove--; }
        ordine[dove] = chi; tempi[dove] = t; messo[chi] = 1;
    }
    return n;
}

/* Prima di una gara: la tabella degli arrivi si svuota (solo i nomi), così dopo vale solo quella gara. */
static void svuota_arrivi(void)
{
    for (int r = 0; r < 16; r++) M8(ARRIVI + (uint32_t)r * 0x40 + 0x14) = 0;
}

/* Corre la gara in programma. Rende 1 se vale (il giocatore è arrivato o è stato eliminato). */
static int corri(void)
{
    uint32_t pista = variabile("NUMERO_CIRCUIT"), giri = variabile("NOMBRE_DE_TOUR"), livello = variabile("DIFFICULTY");
    if (!pista || !giri) { snprintf(messaggio, sizeof messaggio, "The game menus are not ready yet."); return 0; }
    const char *scelti = getenv("URP_CAMPIONATO_GIRI");
    int n_giri = scelti ? atoi(scelti) : giri_scelti();
    if (n_giri < 1 || n_giri > 99) n_giri = 3;
    int numero = CC.pista[C.gara];                                       /* TRCK001...TRCK016 */
    if (getenv("URP_CAMPIONATO_PROVA")) numero = 0;                      /* per le prove: la Training Track, che si finisce a gas aperto */
    win_log("Campionato: %s, gara %d di %d, pista %d (%s, %s), avversari %s, %d giri", CC.nome, C.gara + 1, CC.n, numero,
            circuiti[circuito(CC.pista[C.gara])], VERSIONE[versione(CC.pista[C.gara])], LIVELLI[CC.difficolta], n_giri);

    azione("RUNADVERS");                        /* quello che fa "Play vs CPU": senza, niente avversari */
    uint32_t pista_prima = M32(pista + 0x4c), massimo_prima = M32(pista + 0x54), giri_prima = M32(giri + 0x4c);
    uint32_t livello_prima = livello ? M32(livello + 0x4c) : 0;
    M32(pista + 0x54) = 17;                     /* il massimo sono le piste sbloccate: qui valgono tutte */
    M32(pista + 0x4c) = (uint32_t)numero;
    M32(giri + 0x4c) = (uint32_t)n_giri;
    if (livello) M32(livello + 0x4c) = (uint32_t)CC.difficolta;          /* la difficoltà è della coppa */
    /* nelle coppe niente eliminazione a tempo ai controlli ("Time Over"): la gara si corre fino al traguardo.
     * URP_CAMPIONATO_CONTROLLI=1 la lascia, per le prove che finiscono la gara stando fermi. */
    uint32_t controlli = variabile("IS_CHECK_POINT"), controlli_prima = controlli ? M32(controlli + 0x4c) : 0;
    if (controlli && !getenv("URP_CAMPIONATO_CONTROLLI")) M32(controlli + 0x4c) = 0;
    memset(&foto, 0, sizeof foto);
    svuota_arrivi();
    in_gara = 1;
    azione("PUSHPAGE; RUNGAME OFFLINE");        /* la bandiera a scacchi: ritorna a gara finita */
    in_gara = 0;
    pista = variabile("NUMERO_CIRCUIT"); giri = variabile("NOMBRE_DE_TOUR"); livello = variabile("DIFFICULTY");
    if (pista) { M32(pista + 0x4c) = pista_prima; M32(pista + 0x54) = massimo_prima; }
    if (giri) M32(giri + 0x4c) = giri_prima;
    if (livello) M32(livello + 0x4c) = livello_prima;                    /* quella della gara singola resta com'era */
    controlli = variabile("IS_CHECK_POINT");
    if (controlli) M32(controlli + 0x4c) = controlli_prima;              /* la scelta di Play Vs CPU resta com'era */

    /* l'ordine d'arrivo: prima chi ha finito, per tempo (tabella degli arrivi)... */
    int ordine[AUTO], messo[AUTO] = { 0 };
    int n = arrivati(ordine, messo);
    int eliminato = !messo[0] && foto.stato[0] == 0x80;
    win_log("Campionato: tornati dalla gara; arrivati %d, auto viste %d, giocatore %s", n, foto.viste,
            messo[0] ? "arrivato" : eliminato ? "eliminato" : "non arrivato");
    if (!messo[0] && !eliminato) {
        snprintf(messaggio, sizeof messaggio, "Race not finished: it does not count. You can run it again.");
        return 0;
    }
    /* ...poi gli avversari ancora in pista, nell'ordine in cui erano */
    for (;;) {
        int meglio = -1;
        for (int k = 1; k < AUTO; k++)
            if (!messo[k] && (meglio < 0 || foto.posizione[k] < foto.posizione[meglio])) meglio = k;
        if (meglio < 0) break;
        ordine[n++] = meglio; messo[meglio] = 1;
    }
    for (int k = 0; k < n; k++) {
        C.punti[ordine[k]] += punti_per_posizione[k]; C.ultima[ordine[k]] = k + 1;
        win_log("Campionato: %d. %s", k + 1, ordine[k] ? squadre[ordine[k] - 1] : c.giocatore);
    }
    if (eliminato) C.ultima[0] = 0;             /* ritirato: nessun punto */
    C.gara++;
    messaggio[0] = 0;
    if (C.gara >= CC.n) {                       /* coppa finita: il posto del giocatore */
        int posto = posto_del_giocatore();
        if (!C.migliore || posto < C.migliore) C.migliore = posto;
        win_log("Campionato: %s finita, giocatore %s (meglio di sempre %s)", CC.nome, ordinale(posto), ordinale(C.migliore));
    }
    salva();
    return 1;
}

/* --- le pagine ----------------------------------------------------------------------------------- */
static void descrivi(int k, char *testo, size_t quanto)
{
    int p = CC.pista[k];
    snprintf(testo, quanto, "%s, %s Race (%s)", circuiti[circuito(p)], VERSIONE[versione(p)], TRACCIATO[versione(p)]);
}

/* La pagina come le altre schermate dei menu nuovi (nota 44): la riga "Cup" sceglie la coppa (ognuna ha la sua
 * classifica), sotto calendario e classifica in tabella, a destra la figura della prossima pista. Si rifà tutta a
 * ogni cambio di coppa (`cambiata`). Rende come pagina(), o -1 se le schermate non ci sono. */
const char *urp_pista(int n, int *l, int *h, const uint8_t **rgba);     /* menu.c */
static char s_testi[24][160], s_sotto[240], s_nomi_coppe[COPPE][48];
static const char *s_righe[24], *s_coppe[COPPE], *s_pulsanti[3];
static void prepara(win_schermata *s)
{
    int n = 0, ordine[AUTO];
    int finita = C.gara >= CC.n;
    for (int k = 0; k < COPPE; k++) {
        const char *segno = c.k[k].migliore == 1 ? " - won" : "";
        snprintf(s_nomi_coppe[k], sizeof s_nomi_coppe[k], "%s%s", COPPA[k].nome, segno);
        s_coppe[k] = s_nomi_coppe[k];
    }
    snprintf(s_testi[n++], 160, "#\tCircuit\tRace\tLayout");
    for (int k = 0; k < CC.n; k++) {            /* fatta: "ok"; la prossima: "> n" (una colonna in più usciva dal riquadro) */
        int p = CC.pista[k];
        char numero[8];
        if (k < C.gara) snprintf(numero, sizeof numero, "ok");
        else snprintf(numero, sizeof numero, k == C.gara ? "> %d" : "%d", k + 1);
        snprintf(s_testi[n++], 160, "%s\t%s\t%s\t%s", numero, circuiti[circuito(p)], VERSIONE[versione(p)], TRACCIATO[versione(p)]);
    }
    s_testi[n++][0] = 0;
    classifica(ordine);
    snprintf(s_testi[n++], 160, "\tDriver\tLast race\tPoints");
    for (int k = 0; k < AUTO; k++) {
        int chi = ordine[k];
        snprintf(s_testi[n++], 160, "%d\t%s%s\t%s\t%d", k + 1, chi ? "" : "> ", chi ? squadre[chi - 1] : c.giocatore,
                 C.gara == 0 ? "" : C.ultima[chi] ? ordinale(C.ultima[chi]) : "out", C.punti[chi]);
    }
    for (int k = 0; k < n; k++) s_righe[k] = s_testi[k];
    s->tabella = s_righe; s->n_tabella = n;

    char migliore[64] = "";
    if (C.migliore) snprintf(migliore, sizeof migliore, " Best result: %s.", ordinale(C.migliore));
    if (messaggio[0]) snprintf(s_sotto, sizeof s_sotto, "%s", messaggio);
    else if (finita) {
        int primo = ordine[0];
        snprintf(s_sotto, sizeof s_sotto, "Final standings. The champion: %s.%s", primo ? squadre[primo - 1] : c.giocatore, migliore);
    } else if (C.gara == 0)
        snprintf(s_sotto, sizeof s_sotto, "%d races, opponents %s. Points 10-8-6-5-4-3-2-1.%s",
                 CC.n, LIVELLI[CC.difficolta], migliore);
    else snprintf(s_sotto, sizeof s_sotto, "Race %d of %d, opponents %s.%s", C.gara + 1, CC.n, LIVELLI[CC.difficolta], migliore);
    s->sotto = s_sotto;

    s_pulsanti[0] = finita ? "New Championship" : "Start The Race";
    s_pulsanti[1] = "Restart";
    s_pulsanti[2] = "Back";
    s->pulsanti = s_pulsanti; s->n_pulsanti = 3; s->indietro = 2;               /* Esc = Back */

    int p = CC.pista[finita ? CC.n - 1 : C.gara];         /* la figura della prossima pista (o dell'ultima) */
    urp_pista(p, &s->immagine.l, &s->immagine.h, &s->immagine.rgba);
    /* niente riga sotto la figura: con tre pulsanti finirebbe sotto di loro, e la tabella segna la prossima con ">" */
    s->immagine.serie = 1 + p + 32 * c.coppa;
}

static win_scelta s_scelte[2];
static void cambiata(win_schermata *s, int scelta)
{
    if (scelta == 0 && s_scelte[0].scelto != c.coppa) { c.coppa = s_scelte[0].scelto; messaggio[0] = 0; salva(); }
    if (scelta == 1 && GIRI[s_scelte[1].scelto & 3] != c.giri) { c.giri = GIRI[s_scelte[1].scelto & 3]; salva(); }
    prepara(s);
}

static int schermata(void)
{
    static const char *const NOMI_GIRI[4] = { "2", "3", "4", "6" };
    int quale = 1;
    for (int k = 0; k < 4; k++) if (GIRI[k] == giri_scelti()) quale = k;
    /* tutte le figure si leggono adesso: `cambiata` nel browser gira col gioco sospeso e lì non si leggono file */
    for (int k = 0; k < COPPE; k++)
        for (int g = 0; g < COPPA[k].n; g++) { int l, h; const uint8_t *q; urp_pista(COPPA[k].pista[g], &l, &h, &q); }
    win_schermata s = { .titolo = "Championship" };
    for (int k = 0; k < COPPE; k++)             /* la misura della coppa più lunga: la schermata non cambia passando dall'una all'altra */
        if (COPPA[k].n + AUTO + 3 > s.righe_tabella) s.righe_tabella = COPPA[k].n + AUTO + 3;
    s_scelte[0] = (win_scelta){ "Cup", "Each cup has its own calendar, opponents and standings.",
                                s_coppe, COPPE, c.coppa };
    s_scelte[1] = (win_scelta){ "Laps", "Laps of each championship race. Rain and night come after two minutes of racing, as in the game.",
                                NOMI_GIRI, 4, quale };
    s.scelte = s_scelte; s.n_scelte = 2;
    s.cambiata = cambiata;
    prepara(&s);
    s.fuoco = 2;                                /* il fuoco parte dal primo pulsante */
    int r = win_schermata_mostra(&s);
    if (r == -1) return -1;
    if (r < 0 || r == 2) return 2;
    if (r == 0) {
        if (C.gara >= CC.n) { nuovo(); messaggio[0] = 0; return 3; }
        return 0;
    }
    if (C.gara == 0) return 3;                  /* niente da ricominciare */
    /* a coppa iniziata, ricominciare butta via la classifica: si chiede */
    static const char *const SI_NO[] = { "No, keep this championship", "Yes, start again" };
    win_schermata chiedi = { .titolo = "Restart", .barre = SI_NO, .n_barre = 2, .indietro = 0, .sotto = "The standings of this cup start again from zero." };
    return win_schermata_mostra(&chiedi) == 1 ? 1 : 3;
}

/* Mostra la pagina del campionato. Rende 0 "corri", 1 "da capo", 2 "torna al gioco", 3 "di nuovo la pagina". */
static int pagina(void)
{
    int nuova = schermata();
    if (nuova >= 0) return nuova;
    if (!win_pagina) return 2;
    /* senza schermate (retro-tools vecchio): la pagina semplice, coppa scelta */
    static char testi[16][160];
    const char *righe[16];
    char sotto[200], gara[120];
    int n = 0;
    if (C.gara < CC.n) { descrivi(C.gara, gara, sizeof gara); snprintf(sotto, sizeof sotto, "%s, race %d of %d: %s", CC.nome, C.gara + 1, CC.n, gara); }
    else snprintf(sotto, sizeof sotto, "%s: final standings", CC.nome);
    int ordine[AUTO];
    classifica(ordine);
    snprintf(testi[n++], 160, "#\tDriver\tLast race\tPoints");
    for (int k = 0; k < AUTO; k++) {
        int chi = ordine[k];
        snprintf(testi[n++], 160, "%s%d\t%s\t%s\t%d", chi ? "" : "*", k + 1, chi ? squadre[chi - 1] : c.giocatore,
                 C.ultima[chi] ? ordinale(C.ultima[chi]) : "-", C.punti[chi]);
    }
    if (messaggio[0]) { snprintf(testi[n++], 160, " "); snprintf(testi[n++], 160, "%s", messaggio); }
    for (int k = 0; k < n; k++) righe[k] = testi[k];
    static const char *const p[] = { "Start race", "New championship", "Back to the game" };
    int r = win_pagina("Championship", sotto, righe, n, p, 3);
    if (r == 0 && C.gara >= CC.n) return 1;
    return r == 0 ? 0 : r == 1 ? 1 : 2;
}

static void caricato(void)
{
    static int fatto;
    if (!fatto) { fatto = 1; srand((unsigned)time(NULL)); carica(); }
}
static void avanti(void)
{
    caricato();
    for (;;) {
        int scelta = pagina();
        if (scelta == 1) { nuovo(); messaggio[0] = 0; continue; }
        if (scelta == 3) continue;              /* ci ha ripensato */
        if (scelta == 2) { attivo = 0; win_log("Campionato: si torna al gioco"); return; }
        corri();
    }
}

/* 0x434b20: un giro dei menu del gioco. Da qui partono le pagine del campionato; durante una gara
 * lanciata da noi il gioco ripassa di qui (le sue pagine in gara): quelle restano sue. */
int urp_menu_giro(void);                        /* menu.c */
void f_434b20_originale(void);
void f_434b20(void)
{
    static int dentro, giri;
    if (!dentro && M32(MENU) && ++giri > 20 && variabile("NUMERO_CIRCUIT")) {
        x86_cpu prima = X;
        dentro = 1;
        if (!urp_menu_giro() && attivo) avanti();       /* i menu nostri hanno la voce "Championship": la pagina non compare da sola */
        dentro = 0;
        X = prima;
    }
    f_434b20_originale();
}

/* Dalla voce "Championship" dei menu nostri. */
void campionato_apri(void)
{
    attivo = 1;
    avanti();
}

/* --- impostazioni -------------------------------------------------------------------------------- */
void campionato_voci(void)
{
    /* nessuna voce: il campionato ha la sua barra nel menu principale e i giri si scelgono nella sua pagina
       (anche nel browser, dalla nota 49) */
}

/* All'avvio e dopo il menu di Tab: accendere la voce fa (ri)comparire la pagina. */
void campionato_impostazioni(void)
{
    /* la voce non c'è più: un "campionato = si" rimasto nel file non conta */
}

/* --- progressi (nota 56) ------------------------------------------------------------------------- */
/* Per menu.c, attorno a una gara di Play Vs CPU: prima si comincia a guardare le posizioni, dopo si vede se il
 * giocatore è arrivato primo (stato 0xc0, posizione 1 nell'ultima fotografia sensata) e si segna la vittoria. */
void campionato_singola_inizio(void)
{
    caricato();
    memset(&foto, 0, sizeof foto);
    svuota_arrivi();
    singola = 1;
}
/* Vinta = il giocatore è il primo nella tabella degli arrivi. (Non dalla fotografia: l'ultima sensata è di prima
 * del traguardo, quando il giocatore non risulta ancora arrivato.) */
void campionato_singola_fine(int pista, int livello)
{
    singola = 0;
    int ordine[AUTO], messo[AUTO] = { 0 };
    int n = arrivati(ordine, messo);
    int vinta = n > 0 && ordine[0] == 0;
    win_log("Progressi: gara singola pista %d, avversari %d: %s (arrivati %d, primo %s)", pista, livello,
            vinta ? "vinta" : "non vinta", n, n == 0 ? "nessuno" : ordine[0] ? squadre[ordine[0] - 1] : "il giocatore");
    if (!vinta || pista < 0 || pista >= PISTE_TUTTE || livello < 0 || livello > 2) return;
    if (c.vinta[pista] < livello + 1) { c.vinta[pista] = livello + 1; salva(); }
}

/* La schermata dei progressi: gare singole vinte (il livello più alto) e coppe. */
void campionato_progressi(void)
{
    caricato();
    static char testi[20][160];
    static const char *righe[20];
    static char sotto[200];
    int n = 0, singole = 0, coppe = 0;
    snprintf(testi[n++], 160, "Single races\tDay\tNight\tRainy\tStorm");
    for (int ci = 0; ci < 4; ci++) {
        char *t = testi[n++];
        int l = snprintf(t, 160, "%s", circuiti[ci]);
        for (int v = 0; v < 4; v++) {
            int w = c.vinta[1 + ci + 4 * v];
            singole += w != 0;
            l += snprintf(t + l, 160 - l, "\t%s", w ? LIVELLI[w - 1] : "-");
        }
    }
    singole += c.vinta[0] != 0;
    snprintf(testi[n++], 160, "Training Track\t%s\t\t\t", c.vinta[0] ? LIVELLI[c.vinta[0] - 1] : "-");
    testi[n++][0] = 0;
    snprintf(testi[n++], 160, "Championships\tRaces\tOpponents\tBest");
    for (int k = 0; k < COPPE; k++) {
        int m = c.k[k].migliore;
        coppe += m == 1;
        snprintf(testi[n++], 160, "%s\t%d\t%s\t%s", COPPA[k].nome, COPPA[k].n, LIVELLI[COPPA[k].difficolta],
                 m == 1 ? "won" : m ? ordinale(m) : c.k[k].gara ? "racing" : "-");
    }
    for (int k = 0; k < n; k++) righe[k] = testi[k];
    snprintf(sotto, sizeof sotto, "Single races won: %d of %d. Cups won: %d of %d. Single races count when you beat the computer.",
             singole, PISTE_TUTTE, coppe, COPPE);
    static const char *const P[] = { "Back" };
    win_schermata s = { .titolo = "Progress", .tabella = righe, .n_tabella = n, .sotto = sotto,
                        .pulsanti = P, .n_pulsanti = 1, .indietro = 0 };
    win_schermata_mostra(&s);
}

/* Settings, gruppo Game: ricominciare da zero. */
static void avviso(const char *titolo, const char *testo)
{
    static const char *const OK[] = { "OK" };
    win_schermata s = { .titolo = titolo, .sotto = testo, .pulsanti = OK, .n_pulsanti = 1, .indietro = 0 };
    win_schermata_mostra(&s);
}
static const char AZ_CHIUSO[] = "Locked", AZ_COME[] = "This cannot be undone. To unlock the button, set \"Your progress\" to \"reset\".";
static const char *az_pulsanti[2] = { AZ_CHIUSO, "Back" };
static void az_cambiata(win_schermata *s, int scelta)
{
    int si = s->scelte[0].scelto == 1;
    (void)scelta;
    az_pulsanti[0] = si ? "Reset Everything" : AZ_CHIUSO;
    s->sotto = si ? "This cannot be undone. All your wins and cups will be lost." : AZ_COME;
}
static void azzera(void)
{
    caricato();
    if (in_gara) { avviso("Reset Progress", "Not during a championship race: finish it or quit it first."); return; }
    static const char *const SI_NO[] = { "No, keep everything", "Yes, reset" };
    win_schermata chiedi = { .titolo = "Reset Progress", .barre = SI_NO, .n_barre = 2, .indietro = 0,
                             .sotto = "Single race wins, all cups and their standings start again from zero." };
    if (win_schermata_mostra(&chiedi) != 1) return;
    /* la seconda domanda non si passa premendo lo stesso tasto due volte: si parte da "Back", e il pulsante che
     * azzera vale solo dopo aver spostato la riga su "reset" (va bene anche col pad, niente da scrivere) */
    static const char *const TIENI[] = { "keep", "reset" };
    win_scelta riga = { "Your progress", "Left and right, or a click, to change it.", TIENI, 2, 0 };
    az_pulsanti[0] = AZ_CHIUSO;
    win_schermata sicuro = { .titolo = "Are you sure?", .scelte = &riga, .n_scelte = 1, .pulsanti = az_pulsanti, .n_pulsanti = 2,
                             .cambiata = az_cambiata, .indietro = 1, .fuoco = 2, .sotto = AZ_COME };
    for (;;) {
        int r = win_schermata_mostra(&sicuro);
        if (r != 0) { win_log("Progressi: azzeramento annullato"); return; }
        if (riga.scelto == 1) break;
        sicuro.fuoco = 0;                       /* premuto da chiuso: il fuoco va alla riga da cambiare */
    }
    memset(c.k, 0, sizeof c.k);
    memset(c.vinta, 0, sizeof c.vinta);
    c.coppa = 0;
    messaggio[0] = 0;
    salva();
    win_log("Progressi: azzerati");
    avviso("Reset Progress", "Done: everything starts again from zero.");
}
void campionato_azioni(void)
{
    win_aggiungi_azione("Game", "Reset Progress", "Single race wins, cups and standings start again from zero.", azzera);
}

