/* avversari.c — la guida degli avversari agli spartitraffico e ai caselli (note 79 e 80).
 *
 * Gli avversari inseguono un punto della linea della pista (0x54c318: un punto per metro) 20-30 m davanti a loro, senza
 * sapere degli ostacoli. In pochi punti la linea, o la traiettoria larga con cui ci arrivano, finisce contro uno
 * spartitraffico, e lì si fermavano a ogni giro. Qui, per loro soltanto, il punto inseguito si sposta di lato in quei
 * tratti (tabella SPOSTA); la linea nella memoria del gioco resta quella: mappa, distanze e "Best Path" non cambiano.
 */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "winfinto.h"

#define LINEA_N M32(0x54c314)
#define LINEA   M32(0x54c318)
#define RIGA(i) (0x7b8140u + (uint32_t)(i) * 0x11eu)
#define RAMPA   40                              /* metri per arrivare allo spostamento pieno, e per tornare */

/* non hypot(): quella delle glibc nuove alzerebbe a 2.35 la versione richiesta dai pacchetti */
static double lungo(double a, double b) { return sqrt(a * a + b * b); }

static int guida_nuova = 1;
/* pista (1-16), dal metro, al metro, di quanto: metri a destra (positivi) o a sinistra di chi corre */
typedef struct { int pista, da, a; float lato; } tratto;
static const tratto SPOSTA[] = {
    { 1, 330, 470, -6 },                        /* West Coast, Day: escono larghi dalla curva */
    { 13, 280, 470, 9 },                        /* West Coast, Storm: lo stesso posto, specchiato */
    { 6, 4540, 4700, 3.5f },                    /* South West, Night: la linea passa sull'ostacolo */
    { 14, 500, 670, 4 },                        /* South West, Storm: lo stesso posto, al contrario e specchiato */
    { 8, 190, 350, -5 },                        /* Dordogne, Night */
    { 12, 190, 350, 5 },                        /* Dordogne, Rainy: lo stesso posto, specchiato */
};
static tratto prova[16];                        /* URP_AVVERSARI_PROVA="da:a:lato;da:a:lato": al posto della tabella */
static int n_prova = -1;

void urp_avversari_applica(void)
{
    const char *v = win_impostazione("guida-avversari");
    guida_nuova = !v || strcmp(v, "originale");
    if (getenv("URP_AVVERSARI")) guida_nuova = strcmp(getenv("URP_AVVERSARI"), "originale") != 0;
}

/* il numero scelto nel menu (o dal campionato), che resta quello anche in gara */
uint32_t urp_variabile(const char *nome);
static int pista(void) { uint32_t v = urp_variabile("NUMERO_CIRCUIT"); return v ? (int)M32(v + 0x4c) : 0; }

static double spostamento(double metro)
{
    if (n_prova < 0) {
        const char *p = getenv("URP_AVVERSARI_PROVA");
        n_prova = 0;
        for (; p && *p && n_prova < 16; p = strchr(p, ';') ? strchr(p, ';') + 1 : NULL)
            if (sscanf(p, "%d:%d:%f", &prova[n_prova].da, &prova[n_prova].a, &prova[n_prova].lato) == 3) n_prova++;
    }
    int qui = pista(), n = n_prova ? n_prova : (int)(sizeof SPOSTA / sizeof SPOSTA[0]);
    const tratto *t = n_prova ? prova : SPOSTA;
    double lunga = LINEA_N, m = fmod(metro, lunga);
    if (m < 0) m += lunga;
    for (int k = 0; k < n; k++) {
        if ((!n_prova && t[k].pista != qui) || m <= t[k].da || m >= t[k].a) continue;
        double entra = (m - t[k].da) / RAMPA, esce = (t[k].a - m) / RAMPA, q = fmin(1, fmin(entra, esce));
        return t[k].lato * q * q * (3 - 2 * q);
    }
    return 0;
}

/* --- la ripartenza ------------------------------------------------------------------------------
 * Un avversario fermo da un attimo ha un timer a 0x838e80 (secondi, a scendere da 4,5): fino a 3 spinge ancora in avanti,
 * fino a 1,5 va indietro, poi riparte verso la stessa linea, e di solito sbatte di nuovo. Qui va indietro subito, più a
 * lungo a ogni urto ripetuto nello stesso posto, e riparte puntando di lato, una volta da una parte e una dall'altra,
 * finché non ha passato l'ostacolo. Se è incastrato (di traverso fra due muri non si muove in nessun verso, e nel gioco
 * del 1998 restava lì fino alla fine), dopo FERMO_MAX secondi torna sulla linea, un po' più indietro. */
#define FERMO_MAX 8
#define TIMER(i) MF32(0x838e80u + 4u * (uint32_t)(i))
#define AUTO_MAX 64
static struct { int volte; double metro, lato, indietro, prima, x, z, fermo; } urto[AUTO_MAX];

static void punto_di_lato(double *punto, double metro, double lato, int da_capo)
{
    int n = (int)LINEA_N, k = (int)floor(metro) % n;
    if (k < 0) k += n;
    uint32_t a = LINEA + 24u * (uint32_t)k, b = LINEA + 24u * (uint32_t)((k + 1) % n);
    double dx = MF64(b) - MF64(a), dz = MF64(b + 16) - MF64(a + 16), h = lungo(dx, dz);
    if (h < 0.01) return;
    if (da_capo) memcpy(punto, P(a), 24);
    punto[0] += lato * dz / h;
    punto[2] -= lato * dx / h;
}

/* quanto l'auto è a destra (positivo) o a sinistra della linea */
static double di_lato(uint32_t riga)
{
    int n = (int)LINEA_N, k = (int)floor(MF32(riga + 0x73)) % n;
    if (k < 0) k += n;
    uint32_t a = LINEA + 24u * (uint32_t)k, b = LINEA + 24u * (uint32_t)((k + 1) % n);
    double dx = MF64(b) - MF64(a), dz = MF64(b + 16) - MF64(a + 16), h = lungo(dx, dz);
    return h < 0.01 ? 0 : ((MF32(riga + 0x3f) - MF64(a)) * dz - (MF32(riga + 0x47) - MF64(a + 16)) * dx) / h;
}

static void rimetti_in_pista(uint32_t i)
{
    uint32_t riga = RIGA(i);
    int n = (int)LINEA_N, quante = (int)M32(0x7c1860);
    double metro = MF32(riga + 0x73), alto = MF32(riga + 0x43) - MF64(LINEA + 24u * (uint32_t)(((int)floor(metro) % n + n) % n) + 8);
    if (!(alto > -3 && alto < 3)) alto = 0.5;
    for (int d = 15; d <= 45; d += 10) {
        double q[3], poi[3];
        punto_di_lato(q, metro - d, spostamento(metro - d), 1);
        punto_di_lato(poi, metro - d + 3, spostamento(metro - d + 3), 1);
        int libero = 1;
        for (int k = 0; k < quante && libero; k++) {
            int tipo = M8(RIGA(k) + 0x3d);
            if (k != (int)i && (tipo == 3 || tipo == 6) && lungo(MF32(RIGA(k) + 0x3f) - q[0], MF32(RIGA(k) + 0x47) - q[2]) < 8) libero = 0;
        }
        if (!libero) continue;
        double verso = atan2(poi[0] - q[0], poi[2] - q[2]);
        MF32(riga + 0x3f) = (float)q[0]; MF32(riga + 0x43) = (float)(q[1] + alto); MF32(riga + 0x47) = (float)q[2];
        MF32(riga + 0x4b) = (float)cos(verso / 2); MF32(riga + 0x4f) = 0; MF32(riga + 0x53) = (float)-sin(verso / 2); MF32(riga + 0x57) = 0;
        MF32(riga + 0x5b) = (float)(5 * sin(verso)); MF32(riga + 0x5f) = 0; MF32(riga + 0x63) = (float)(5 * cos(verso));
        MF32(riga + 0x67) = MF32(riga + 0x6b) = MF32(riga + 0x6f) = 0;
        TIMER(i) = 0; memset(&urto[i], 0, sizeof urto[i]);
        win_log("avversari: l'auto %u era incastrata al metro %.0f: di nuovo sulla linea", i, metro);
        return;
    }
}

/* 0x45ce80 (ECX auto): diverso da 0 se l'auto ha finito la gara, e allora sta ferma apposta */
void f_45ce80(void);
static int arrivata(uint32_t i)
{
    uint32_t a = EAX, c = ECX, d = EDX;
    ECX = i; ESP -= 4; f_45ce80();
    int si = EAX != 0;
    EAX = a; ECX = c; EDX = d;
    return si;
}

/* 0x45f200 (EDX auto, un argomento: il passo in secondi, ret 4; sopra, in pila, il gas per 0x45ef60): decide sterzo, gas (4) e retromarcia (8). */
void f_45f200_originale(void);
void f_45f200(void)
{
    uint32_t i = EDX;
    double passo = MF32(ESP + 4);
    if (!guida_nuova || i >= AUTO_MAX || (int)LINEA_N < 3 || !LINEA) { f_45f200_originale(); return; }
    double metro = MF32(RIGA(i) + 0x73);
    if ((int)M32(0x7c1070) < 8000 || arrivata(i)) memset(&urto[i], 0, sizeof urto[i]);      /* alla partenza e all'arrivo: fermi per forza */
    else {
        double x = MF32(RIGA(i) + 0x3f), z = MF32(RIGA(i) + 0x47);
        if (lungo(x - urto[i].x, z - urto[i].z) > 3) { urto[i].x = x; urto[i].z = z; urto[i].fermo = 0; }
        else if ((urto[i].fermo += passo) > FERMO_MAX) rimetti_in_pista(i);
        /* ripartendo, almeno il gas di un avversario "normal": con quello di "easy" in salita non si muovevano più */
        if (lungo(MF32(RIGA(i) + 0x5b), MF32(RIGA(i) + 0x63)) < 10 && MF32(ESP + 8) < 1.1f) MF32(ESP + 8) = 1.1f;
        /* spinge da 0,7 s (al primo urto; poi 0,3) e non si è mosso: sopra 1 m/s il gioco azzera il timer da sé */
        double soglia = urto[i].volte ? 4.2 : 3.8;
        if (urto[i].indietro <= 0 && TIMER(i) > 3 && TIMER(i) <= soglia && urto[i].prima > soglia) {
            int stesso = urto[i].volte && fabs(metro - urto[i].metro) < 20;
            if (!stesso) { urto[i].volte = 0; urto[i].metro = metro; urto[i].lato = di_lato(RIGA(i)) - spostamento(metro) < 0 ? -1 : 1; }
            int v = ++urto[i].volte;
            urto[i].lato = (urto[i].lato < 0 ? 1 : -1) * (v == 1 ? -5 : v < 4 ? 5 : v < 8 ? 8 : 11);
            urto[i].indietro = fmin(1.0 + 0.5 * v, 3.5);
        }
        if (urto[i].volte && (metro - urto[i].metro > 12 || metro - urto[i].metro < -60)) urto[i].volte = 0;     /* passato */
        if (urto[i].indietro > 0) {
            urto[i].indietro -= passo;
            TIMER(i) = urto[i].indietro > 0 ? 2.5f : 1.4f;
        }
    }
    urto[i].prima = TIMER(i);
    f_45f200_originale();
}

/* 0x45f3f0 (ECX auto, EDX dove mettere il punto, 3 double, un argomento, ret 4): il punto inseguito, a 0x529254 metri. */
void f_45f3f0_originale(void);
void f_45f3f0(void)
{
    uint32_t i = ECX, dove = EDX;
    f_45f3f0_originale();
    if (!guida_nuova || i >= AUTO_MAX || (int)LINEA_N < 3 || !LINEA) return;
    double metro = MF32(RIGA(i) + 0x73);
    double punto[3];
    memcpy(punto, P(dove), 24);
    if (urto[i].volte) punto_di_lato(punto, metro + 12, spostamento(metro + 12) + urto[i].lato, 1);
    else {
        metro += MF32(0x529254u);
        double lato = spostamento(metro);
        if (lato != 0) punto_di_lato(punto, metro, lato, 0);
    }
    memcpy(P(dove), punto, 24);
}
