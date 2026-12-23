/* fisica.c — la fisica di gara a passo fisso (nota 25).
 *
 * 0x47f930 (ECX = tabella delle auto, EDX = quante) fa avanzare la fisica di tutte le auto per il
 * tempo passato dall'ultima immagine (millisecondi interi a 0x78600c), a passi di 10 ms al massimo:
 * a 30 immagini al secondo fa 10 + 10 + 10 + 3 ms. La fisica però non dà lo stesso risultato con
 * passi diversi: più il passo è corto, meno l'auto accelera e prima perde aderenza. Sopra le 100
 * immagini al secondo ogni immagine è un passo solo, più corto di 10 ms, e l'auto cambia: a 400 fps
 * accelera la metà.
 *
 * Qui la funzione è riscritta uguale all'originale, salvo una cosa: il tempo si accumula e la fisica
 * avanza solo a passi interi di 10 ms, quelli per cui il gioco era regolato; il resto passa
 * all'immagine dopo. Perché il movimento resti fluido a ogni fps, dopo i passi le auto vengono
 * portate avanti del resto solo per essere disegnate (vedi "la posizione da disegnare").
 * Prima di ogni passo il gioco dice a ogni auto di quanto il suo stato è indietro rispetto
 * all'immagine (+0x35 della riga, in secondi, negativo), e alla fine 0: serve alle auto degli altri
 * computer in rete, che qui non ci sono; resta com'era.
 *
 * URP_FISICA=originale (gioca.sh --fisica-originale, voce "fisica" del menu) lascia il gioco com'era.
 */
#include "winfinto.h"
#include <stdlib.h>
#include <string.h>

#define TEMPO_IMMAGINE 0x78600cu      /* millisecondi dall'ultima immagine */
#define RIGA 0x11eu                   /* passo della tabella delle auto */
#define PASSO_MS 10

void f_47f930_originale(void);
void f_45a500(void); void f_45cf80(void); void f_482780(void); void f_466200(void);
void f_45f9b0(void); void f_47e570(void); void f_480f40(void); void f_466270(void);
void f_45a4b0(void); void f_4815b0(void);

static int fisica_originale = -1;     /* -1: non ancora scelta */
static int resto_ms;                  /* tempo non ancora dato alla fisica */

/* Il gioco conta il tempo in millisecondi interi: a 165 immagini al secondo un'immagine dura 6 o 7 ms,
 * a 400 ne dura 2 o 3, e il movimento disegnato ne risente. Per la sola posizione da disegnare si
 * tiene qui anche la parte di millisecondo che il gioco ha scartato (fra 0 e 1). */
static uint64_t orologio_prima;
static double frazione_ms;
static double frazione_di_millisecondo(int ms)
{
    uint64_t ora = win_orologio_us();
    if (orologio_prima && ms > 0) frazione_ms += (double)(ora - orologio_prima) / 1000.0 - ms;
    orologio_prima = ora;
    if (!(frazione_ms > -0.5 && frazione_ms < 1.5)) frazione_ms = 0.5;   /* pausa, immagine scartata */
    return frazione_ms < 0 ? 0 : frazione_ms > 1 ? 1 : frazione_ms;
}

/* La voce "fisica" del menu (o URP_FISICA, o gioca.sh --fisica-originale): la chiama gioco.c
 * all'avvio e quando le impostazioni cambiano. */
void urp_fisica_scegli(int originale)
{
    if (fisica_originale == originale) return;
    fisica_originale = originale;
    resto_ms = 0; orologio_prima = 0; frazione_ms = 0;
}

/* Come una call: il ritorno finto lo toglie la funzione. Le funzioni del gioco conservano EBX, ESI,
 * EDI ed EBP: qui lo si controlla e li si rimette, come faceva l'originale all'uscita; se uno è
 * cambiato, x86_registri_cambiati() di retro-tools lo scrive nel registro (riga "REGISTRI:"). */
static void chiama_a(void (*f)(void), uint32_t indirizzo)
{
    uint32_t b = EBX, s = ESI, d = EDI, p = EBP;
    ESP -= 4; M32(ESP) = 0;
    f();
    if (b != EBX || s != ESI || d != EDI || p != EBP) {
        x86_registri_cambiati(0x47f930u, indirizzo, b, s, d, p);
        EBX = b; ESI = s; EDI = d; EBP = p;
    }
}
#define chiama(n) chiama_a(f_##n, 0x##n##u)
static void spingi(uint32_t v) { ESP -= 4; M32(ESP) = v; }
static void spingi_f(float v) { uint32_t b; memcpy(&b, &v, 4); spingi(b); }

/* A tutte le auto: lo stato che avete è indietro di -ritardo secondi rispetto all'immagine. */
static void segna_ritardo(uint32_t tabella, int quante, float ritardo)
{
    for (int k = 0; k < quante; k++) {
        uint32_t riga = tabella + (uint32_t)k * RIGA;
        ECX = (uint32_t)k; chiama(47e570);
        if (EAX && M8(riga + 0x3d) != 8) { spingi_f(ritardo); ECX = riga; chiama(480f40); }
    }
}

/* --- la posizione da disegnare ----------------------------------------------------------------
 * Le auto si disegnano dov'è la fisica: il gioco, dopo 0x47f930, ricava da ogni oggetto della fisica
 * la riga dell'auto, la telecamera e il resto. Con il passo fisso la fisica è indietro rispetto
 * all'immagine di un resto fra 0 e 10 ms, diverso a ogni immagine: disegnata così, l'auto (e la
 * telecamera che la segue) andrebbe a scatti. Dopo i passi, quindi, la posizione e l'orientamento
 * di ogni auto avanzano del resto, con la velocità e la rotazione che l'auto ha (come fa la fisica
 * stessa: p + v t, R (I + t W)); prima dei passi dell'immagine dopo tornano quelli veri.
 * Oggetto della fisica (tabella a 0x837320, quanti a 0x537d10): posizione a +0x5fc (3 double),
 * velocità a +0x614, orientamento a +0x62c (matrice 3x3), rotazione a +0x674 (assi dell'auto). */
#define OGGETTI 0x837320u
#define QUANTI_OGGETTI 0x537d10u
#define AUTO_MAX 64
static struct { uint32_t oggetto; double vera[3 + 9], messa[3 + 9]; } disegno[AUTO_MAX];

static void posa_vera(void)
{
    for (int k = 0; k < AUTO_MAX; k++) {
        uint32_t o = disegno[k].oggetto;
        if (!o) continue;
        disegno[k].oggetto = 0;
        if (k >= (int)M32(QUANTI_OGGETTI) || M32(OGGETTI + 4 * (uint32_t)k) != o) continue;
        /* solo quello che è rimasto come l'abbiamo lasciato: se il gioco ha spostato l'auto
         * (rimessa in pista, nuova gara), vale quello che ha scritto lui */
        if (!memcmp(P(o + 0x5fc), disegno[k].messa, 24)) memcpy(P(o + 0x5fc), disegno[k].vera, 24);
        if (!memcmp(P(o + 0x62c), disegno[k].messa + 3, 72)) memcpy(P(o + 0x62c), disegno[k].vera + 3, 72);
    }
}

static void posa_da_disegnare(double avanti)
{
    int quanti = (int)M32(QUANTI_OGGETTI);
    if (avanti <= 0) return;
    for (int k = 0; k < quanti && k < AUTO_MAX; k++) {
        uint32_t o = M32(OGGETTI + 4 * (uint32_t)k);
        if (!o) continue;
        double p[3], v[3], r[9], w[3], *vera = disegno[k].vera, *messa = disegno[k].messa;
        memcpy(p, P(o + 0x5fc), 24); memcpy(v, P(o + 0x614), 24);
        memcpy(r, P(o + 0x62c), 72); memcpy(w, P(o + 0x674), 24);
        memcpy(vera, p, 24); memcpy(vera + 3, r, 72);
        for (int i = 0; i < 3; i++) messa[i] = p[i] + avanti * v[i];
        for (int i = 0; i < 3; i++) {             /* R (I + t W), W = matrice del prodotto vettore per w */
            const double *a = r + 3 * i;
            messa[3 + 3 * i + 0] = a[0] + avanti * (a[1] * w[2] - a[2] * w[1]);
            messa[3 + 3 * i + 1] = a[1] + avanti * (a[2] * w[0] - a[0] * w[2]);
            messa[3 + 3 * i + 2] = a[2] + avanti * (a[0] * w[1] - a[1] * w[0]);
        }
        int sensata = 1;
        for (int i = 0; i < 12; i++) if (!(messa[i] > -1e9 && messa[i] < 1e9)) sensata = 0;
        if (!sensata) continue;
        memcpy(P(o + 0x5fc), messa, 24); memcpy(P(o + 0x62c), messa + 3, 72);
        disegno[k].oggetto = o;
    }
}

/* Gli avversari non hanno un oggetto della fisica: il loro stato è la riga stessa (posizione a +0x3f,
 * 3 float; orientamento a +0x4b, quaternione w x y z; velocità a +0x5b; rotazione a +0x67), che un
 * passo fa avanzare. Per loro avanza del resto la riga, e torna quella vera prima dei passi dopo.
 * Fra le due cose il gioco la rilegge dal suo stesso pacchetto di rete, arrotondata: la si riconosce
 * perché è rimasta vicina a quella lasciata qui. */
#define RIGHE_MAX 64
static struct { int vale; float vera[7], messa[7]; } riga_disegno[RIGHE_MAX];

static void righe_vere(uint32_t tabella, int quante)
{
    for (int k = 0; k < RIGHE_MAX; k++) {
        if (!riga_disegno[k].vale) continue;
        riga_disegno[k].vale = 0;
        uint32_t riga = tabella + (uint32_t)k * RIGA;
        if (k >= quante || M8(riga + 0x3d) != 6 || !M32(riga + 8)) continue;
        float ora[7]; int vicina = 1;
        memcpy(ora, P(riga + 0x3f), 28);
        for (int i = 0; i < 7; i++) {
            float d = ora[i] - riga_disegno[k].messa[i];
            if (!(d > -0.05f && d < 0.05f)) vicina = 0;
        }
        if (vicina) memcpy(P(riga + 0x3f), riga_disegno[k].vera, 28);
    }
}

static void righe_da_disegnare(uint32_t tabella, int quante, float avanti)
{
    if (avanti <= 0) return;
    for (int k = 0; k < quante && k < RIGHE_MAX; k++) {
        uint32_t riga = tabella + (uint32_t)k * RIGA;
        if (M8(riga + 0x3d) != 6 || !M32(riga + 8)) continue;
        float *vera = riga_disegno[k].vera, *messa = riga_disegno[k].messa, v[3], w[3];
        memcpy(vera, P(riga + 0x3f), 28); memcpy(v, P(riga + 0x5b), 12); memcpy(w, P(riga + 0x67), 12);
        for (int i = 0; i < 3; i++) messa[i] = vera[i] + avanti * v[i];
        float a = w[0] * avanti * 0.5f, b = w[1] * avanti * 0.5f, c = w[2] * avanti * 0.5f;
        const float *q = vera + 3;                /* q (1 + t/2 w): la rotazione negli assi dell'auto */
        messa[3] = q[0] - q[1] * a - q[2] * b - q[3] * c;
        messa[4] = q[1] + q[0] * a + q[2] * c - q[3] * b;
        messa[5] = q[2] + q[0] * b - q[1] * c + q[3] * a;
        messa[6] = q[3] + q[0] * c + q[1] * b - q[2] * a;
        float n = messa[3] * messa[3] + messa[4] * messa[4] + messa[5] * messa[5] + messa[6] * messa[6];
        int sensata = n > 0.5f && n < 2.0f;
        for (int i = 0; i < 3; i++) if (!(messa[i] > -1e9f && messa[i] < 1e9f)) sensata = 0;
        if (!sensata) continue;
        n = 1.0f / __builtin_sqrtf(n);
        for (int i = 3; i < 7; i++) messa[i] *= n;
        memcpy(P(riga + 0x3f), messa, 28);
        riga_disegno[k].vale = 1;
    }
}

void f_47f930(void)
{
    uint32_t tabella = ECX;
    int quante = (int)EDX, ms = (int)M32(TEMPO_IMMAGINE);
    posa_vera();                      /* le auto tornano dov'è la fisica (anche se la scelta è appena cambiata) */
    righe_vere(tabella, quante);
    if (fisica_originale < 0) {
        const char *v = getenv("URP_FISICA");
        fisica_originale = v && !strcmp(v, "originale");
    }
    if (fisica_originale) { f_47f930_originale(); return; }

    double frazione = frazione_di_millisecondo(ms);
    if (ms == 0) { ECX = 0; chiama(45a500); chiama(45cf80); }

    int giocatore = -1;               /* l'auto di chi gioca, se è in gara */
    for (int k = 0; k < quante && giocatore < 0; k++) {
        uint32_t riga = tabella + (uint32_t)k * RIGA;
        if (M32(riga + 8) && M8(riga + 0x3d) == 3) {
            ECX = riga; chiama(482780);
            if (EAX) giocatore = k;
        }
    }
    uint32_t riga_giocatore = tabella + (uint32_t)giocatore * RIGA;
    if (giocatore >= 0) { ECX = riga_giocatore; chiama(466200); }

    int totale = resto_ms + ms;
    if (totale > 1000) totale = 1000;         /* il gioco scarta già le immagini più lunghe di un secondo */
    int passi = totale / PASSO_MS;
    const float passo = PASSO_MS * 0.001f;
    for (int p = 0; p < passi; p++) {
        spingi_f(passo); ECX = (uint32_t)giocatore; chiama(45f9b0);
        segna_ritardo(tabella, quante, -(float)(totale - p * PASSO_MS) * 0.001f);
        if (giocatore >= 0) {
            spingi_f(passo); ECX = riga_giocatore; chiama(466270);
            spingi_f(passo); ECX = riga_giocatore; chiama(45a4b0);
            spingi((uint32_t)giocatore); EDX = (uint32_t)quante; ECX = tabella; chiama(4815b0);
        }
    }
    resto_ms = totale - passi * PASSO_MS;
    segna_ritardo(tabella, quante, 0.0f);     /* come l'originale: le auto si disegnano all'istante dell'immagine */
    ECX = 0; chiama(45a500); chiama(45cf80);
    double avanti = (resto_ms + frazione) * 0.001;
    posa_da_disegnare(avanti);
    righe_da_disegnare(tabella, quante, (float)avanti);
    ESP += 4;                                 /* il ritorno di questa chiamata */
}
