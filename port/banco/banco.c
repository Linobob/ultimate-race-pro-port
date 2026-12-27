/* banco.c — banco di prova degli avversari (nota 79): il gioco corre da solo una gara contro il computer, senza grafica
 * (port/mister/gl_finta.c) e molto più in fretta del vero (--fps-finti), e scrive dove sono le auto ogni 0,1 s di gara.
 * URP_BANCO_PISTA (1-16), URP_BANCO_SECONDI di gara (300), URP_BANCO_LIVELLO (0 facile, 1, 2), URP_BANCO_GIRI (9),
 * URP_BANCO_PILOTA=0 il giocatore resta fermo (senza: segue la strada del primo avversario), URP_BANCO_USCITA file.
 * Uscita, binaria: "URPB", numero dei punti della linea, i punti (3 double), poi per ogni istante: tempo in ms (int), quante auto
 * (int) e per ogni auto 10 float: indice, tipo (3 giocatore, 6 avversario), metri, x, y, z, vx, vy, vz, timer da fermo. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "winfinto.h"

extern int (*urp_prova_giro)(void);
extern int (*urp_prova_tasto)(uint32_t vk);
extern int (*urp_prova_comando)(int comando, x86_f64 *valore);
extern unsigned long finta_vertici;
uint32_t urp_variabile(const char *nome);
void urp_azione(const char *testo);
int urp_partita(void);

static int numero(const char *nome, int senno) { const char *e = getenv(nome); return e ? atoi(e) : senno; }
#define RIGA(i) (0x7b8140u + (uint32_t)(i) * 0x11eu)
#define AUTO_N  M32(0x7c1860)
#define TEMPO   M32(0x7c1070)

#define PUNTI 20000
static float strada[PUNTI][2];
static int n_strada, vicino, immagini;
static double sterzo, velocita, percorsa;
static void pilota(void)
{
    uint32_t o = M32(0x837320);
    if (!o || AUTO_N < 4) return;
    uint32_t guida = RIGA(AUTO_N > 14 ? 14 : 2) + 0x3f;
    double x = MF64(o + 0x5fc), z = MF64(o + 0x5fc + 16), vx = MF64(o + 0x614), vz = MF64(o + 0x614 + 16);
    static double px, pz; static int c_era;
    if (c_era && hypot(x - px, z - pz) < 50) percorsa += hypot(x - px, z - pz);
    px = x; pz = z; c_era = 1;
    float ax = MF32(guida), az = MF32(guida + 8);
    if (n_strada < PUNTI && (!n_strada || hypot(ax - strada[n_strada - 1][0], az - strada[n_strada - 1][1]) > 1.0)) {
        strada[n_strada][0] = ax; strada[n_strada][1] = az; n_strada++;
    }
    double meglio = 1e30; int j = vicino;
    for (int k = vicino; k < n_strada && k < vicino + 60; k++) {
        double d = hypot(strada[k][0] - x, strada[k][1] - z);
        if (d < meglio) { meglio = d; j = k; }
    }
    vicino = j; velocita = hypot(vx, vz);
    double davanti = fmax(12, velocita * 0.9), d = 0; int k = j;
    while (k + 1 < n_strada && d < davanti) { d += hypot(strada[k + 1][0] - strada[k][0], strada[k + 1][1] - strada[k][1]); k++; }
    sterzo = 0;
    if (velocita > 1 && k > j) {
        double tx = strada[k][0] - x, tz = strada[k][1] - z;
        sterzo = atan2(vx * tz - vz * tx, vx * tx + vz * tz);
    }
}
static int fermo;
static int comando(int c, x86_f64 *valore)
{
    if (urp_partita() != 1) return 0;
    double v = 0;
    if (TEMPO == 0 || (int)TEMPO < 0) v = c == 0 || (c == 2 && immagini / 8 % 2);     /* sinistra + gas: cambio automatico */
    else if (fermo) v = 0;
    else if (c == 0) v = 1;
    else if (c == 2) v = sterzo > 0.05 ? fmin(1, sterzo * 4) : 0;
    else if (c == 3) v = sterzo < -0.05 ? fmin(1, -sterzo * 4) : 0;
    *valore = v;
    return 1;
}

static FILE *uscita;
static void intero(int v) { fwrite(&v, 4, 1, uscita); }
void prova_immagine(void)
{
    static int prossimo; static unsigned long prima;
    if (urp_partita() != 1) return;
    unsigned long v = finta_vertici - prima; prima = finta_vertici;
    if (v < 1000 && !uscita) return;
    immagini++;
    pilota();
    int t = (int)TEMPO;
    if (immagini > 200000) { fprintf(stderr, "La gara non parte (tempo %d)\n", t); _exit(3); }
    if (t <= 0 || t < prossimo) return;
    if (!uscita) {
        uscita = fopen(getenv("URP_BANCO_USCITA") ? getenv("URP_BANCO_USCITA") : "banco.dat", "wb");
        if (!uscita) _exit(4);
        fwrite("URPB", 4, 1, uscita); intero((int)M32(0x54c314)); fwrite(P(M32(0x54c318)), 24, M32(0x54c314), uscita);
    }
    prossimo = t + 100;
    int n = 0;
    for (int i = 0; i < (int)AUTO_N; i++) { int k = M8(RIGA(i) + 0x3d); n += k == 3 || k == 6; }
    intero(t); intero(n);
    for (int i = 0; i < (int)AUTO_N; i++) {
        uint32_t r = RIGA(i); int k = M8(r + 0x3d);
        if (k != 3 && k != 6) continue;
        float f[10] = { (float)i, (float)k, MF32(r + 0x73), MF32(r + 0x3f), MF32(r + 0x43), MF32(r + 0x47), MF32(r + 0x5b), MF32(r + 0x5f), MF32(r + 0x63),
                        MF32(0x838e80u + 4u * (uint32_t)i) };
        fwrite(f, 4, 10, uscita);
    }
    if (t >= numero("URP_BANCO_SECONDI", 300) * 1000) { fclose(uscita); _exit(0); }
}
static void scrivi(const char *nome, uint32_t valore) { uint32_t v = urp_variabile(nome); if (v) M32(v + 0x4c) = valore; }
static int giro(void)
{
    static int fatto;
    if (fatto++) { if (uscita) fclose(uscita); _exit(uscita ? 0 : 5); }           /* gara finita prima del tempo */
    fermo = !numero("URP_BANCO_PILOTA", 1);
    urp_azione("DETECTTRACK");
    scrivi("NUMERO_CIRCUIT", (uint32_t)numero("URP_BANCO_PISTA", 1));
    scrivi("NOMBRE_DE_TOUR", (uint32_t)numero("URP_BANCO_GIRI", 9));
    scrivi("IS_CHECK_POINT", 0);
    scrivi("DIFFICULTY", (uint32_t)numero("URP_BANCO_LIVELLO", 1));
    urp_azione("RUNADVERS");
    urp_azione("PUSHPAGE; RUNGAME OFFLINE");
    return 1;
}
static int tasto(uint32_t vk)                   /* Esc una volta sola: salta il filmato iniziale */
{
    static uint64_t da;
    if (win_menu_in_gioco || vk != 0x1b) return 0;
    uint64_t t = win_orologio_us();
    if (!da) da = t;
    return t - da > 2000000 && t - da < 2400000;
}
__attribute__((constructor)) static void prepara(void) { urp_prova_giro = giro; urp_prova_comando = comando; urp_prova_tasto = tasto; }
