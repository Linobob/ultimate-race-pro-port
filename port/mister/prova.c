/* prova.c — prova di velocità sul MiSTer (nota 72): il gioco parte da solo in una gara contro il computer, un pilota
 * automatico segue la strada di un avversario, e per ogni secondo di gara si scrive quanto dura un'immagine.
 * Niente grafica (gl_finta.c): il tempo misurato è quello del processore.
 * URP_PROVA_SECONDI (60) secondi di gara, URP_PROVA_PISTA (1), URP_PROVA_ESITO file del risultato, URP_PROVA_NOME titolo. */
#define _GNU_SOURCE
#include <math.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/time.h>
#include <time.h>
#include <ucontext.h>
#include <unistd.h>
#include "winfinto.h"

extern int (*urp_prova_giro)(void);
extern int (*urp_prova_tasto)(uint32_t vk);
extern int (*urp_prova_comando)(int comando, x86_f64 *valore);
extern unsigned long finta_disegni, finta_vertici, finta_texture;
uint32_t urp_variabile(const char *nome);
void urp_azione(const char *testo);
int urp_partita(void);

static double ora(clockid_t c) { struct timespec t; clock_gettime(c, &t); return t.tv_sec * 1e3 + t.tv_nsec / 1e6; }
static int numero(const char *nome, int senno) { const char *e = getenv(nome); return e ? atoi(e) : senno; }

static double gara_da, gara_da_gioco;           /* ms: prima immagine 3D della gara (orologio vero e del gioco) */
/* --- pilota ------------------------------------------------------------------------------------- */
#define AUTO_N   M32(0x7c1860)
#define AUTO(i)  (0x7b8140u + (uint32_t)(i) * 0x11eu + 0x3fu)
#define PUNTI 8192
static float strada[PUNTI][2];
static int n_strada, vicino, guida_da;          /* guida_da: riga dell'auto seguita */
static double sterzo, percorsa, velocita;
static double fermo_da, manovra_fino, fermo_in_tutto;   /* ms dell'orologio del gioco: per liberarsi dopo un urto */
static int manovre;
static void pilota(void)
{
    uint32_t o = M32(0x837320);
    if (!o || AUTO_N < 4) return;
    guida_da = AUTO_N > 14 ? 14 : 2;
    double x = MF64(o + 0x5fc), z = MF64(o + 0x5fc + 16), vx = MF64(o + 0x614), vz = MF64(o + 0x614 + 16);
    static double px, pz; static int c_era;
    if (c_era) { double d = hypot(x - px, z - pz); if (d < 50) percorsa += d; }
    px = x; pz = z; c_era = 1;
    float ax = MF32(AUTO(guida_da)), az = MF32(AUTO(guida_da) + 8);
    if (n_strada < PUNTI && (!n_strada || hypot(ax - strada[n_strada - 1][0], az - strada[n_strada - 1][1]) > 1.0)) {
        strada[n_strada][0] = ax; strada[n_strada][1] = az; n_strada++;
    }
    double meglio = 1e30; int j = vicino;
    for (int k = vicino; k < n_strada && k < vicino + 60; k++) {
        double d = hypot(strada[k][0] - x, strada[k][1] - z);
        if (d < meglio) { meglio = d; j = k; }
    }
    if (meglio > 25) {                          /* persa la strada (un urto, un testacoda): il punto più vicino fra tutti, da lì in avanti */
        for (int k = vicino; k < n_strada; k++) {
            double d = hypot(strada[k][0] - x, strada[k][1] - z);
            if (d < meglio) { meglio = d; j = k; }
        }
    }
    vicino = j;
    if (getenv("URP_PROVA_TRACCIA")) {
        static int conta;
        if (conta++ % 30 == 0) fprintf(stderr, "   t %.1f vel %.1f punto %d/%d a %.1f m, sterzo %.2f, manovre %d, marcia %d\n",
                                       win_orologio_us() / 1e6 - gara_da_gioco / 1e3, hypot(vx, vz), vicino, n_strada, meglio, sterzo, manovre, (int)M32(o + 0x4b0));
    }
    double vel = hypot(vx, vz), davanti = fmax(12, vel * 0.9), d = 0;
    velocita = vel;
    int k = j;
    while (k + 1 < n_strada && d < davanti) { d += hypot(strada[k + 1][0] - strada[k][0], strada[k + 1][1] - strada[k][1]); k++; }
    sterzo = 0;
    if (vel > 1 && k > j) {
        double tx = strada[k][0] - x, tz = strada[k][1] - z;
        sterzo = atan2(vx * tz - vz * tx, vx * tx + vz * tz);
    }
}
static int comando(int c, x86_f64 *valore)
{
    if (urp_partita() != 1) return 0;
    double t = gara_da ? win_orologio_us() / 1e3 - gara_da_gioco : 0, v = 0;     /* l'orologio del gioco: con --fps-finti la prova si ripete uguale */
    static double urto = -1;
    if (urto < 0) urto = numero("URP_PROVA_URTO", 0) * 1000.0;      /* per provare la manovra: a quel secondo, contro il bordo */
    if (t < 6000 && percorsa < 3) v = c == 0 || (c == 2 && ((long)t / 500) % 2);    /* sinistra + gas: cambio automatico */
    else if (urto > 0 && t > urto && t < urto + 2500) v = c == 0 || c == 3;
    else {
        /* fermo contro qualcosa da più di 2 secondi: 2,5 secondi di retromarcia sterzando al contrario */
        if (velocita > 3 || t < manovra_fino) fermo_da = t;
        else if (t - fermo_da > 2000) { manovra_fino = t + 2500; manovre++; }
        if (t < manovra_fino) {                     /* prima la marcia giù a colpetti (fino alla retromarcia), poi gas */
            double m = manovra_fino - t;            /* da 2500 a 0 */
            if (c == 5) v = m > 1700 && ((long)m / 100) % 2;
            else if (c == 0) v = m <= 1700;
            else if (c == 2) v = (manovre & 1) != 0;
            else if (c == 3) v = (manovre & 1) == 0;
        }
        else if (t < manovra_fino + 800) {          /* poi la marcia su, e si riparte */
            double m = manovra_fino + 800 - t;
            if (c == 4) v = ((long)m / 100) % 2;
        }
        else if (c == 0) v = 1;                     /* acceleratore */
        else if (c == 2) v = sterzo > 0.05 ? fmin(1, sterzo * 4) : 0;
        else if (c == 3) v = sterzo < -0.05 ? fmin(1, -sterzo * 4) : 0;
    }
    *valore = v;
    return 1;
}

/* --- campioni del contatore di programma (dove passa il tempo) ----------------------------------- */
#define CAMPIONI 200000
static uint32_t campione[CAMPIONI];
static volatile int n_campioni;
static void preleva(int s, siginfo_t *i, void *u)
{
    (void)s; (void)i;
    if (n_campioni >= CAMPIONI) return;
    ucontext_t *c = u;
#if defined(__arm__)
    campione[n_campioni++] = (uint32_t)c->uc_mcontext.arm_pc & ~15u;      /* a blocchi di 16 byte: il file resta piccolo */
#elif defined(__x86_64__)
    campione[n_campioni++] = (uint32_t)c->uc_mcontext.gregs[REG_RIP] & ~15u;
#endif
}
static int per_numero(const void *a, const void *b) { uint32_t x = *(const uint32_t *)a, y = *(const uint32_t *)b; return x < y ? -1 : x > y; }

/* --- misura --------------------------------------------------------------------------------------- */
#define IMMAGINI 60000
static float durata[IMMAGINI], processore[IMMAGINI], andatura[IMMAGINI];
static unsigned dis[IMMAGINI], ver[IMMAGINI];
static int n_immagini;
static FILE *esito;
static void copia_righe(const char *file, const char *const *quali)
{
    FILE *f = fopen(file, "r"); char r[200];
    if (!f) return;
    while (fgets(r, sizeof r, f)) for (int k = 0; quali[k]; k++) if (!strncmp(r, quali[k], strlen(quali[k]))) fprintf(esito, "  %s", r);
    fclose(f);
}
static int per_float(const void *a, const void *b) { float x = *(const float *)a, y = *(const float *)b; return x < y ? -1 : x > y; }
static void fine(void)
{
    struct itimerval no = { { 0, 0 }, { 0, 0 } };
    setitimer(ITIMER_PROF, &no, NULL);
    const char *nome = getenv("URP_PROVA_ESITO");
    esito = nome ? fopen(nome, "w") : NULL;
    if (!esito) esito = stdout;
    const char *titolo = getenv("URP_PROVA_NOME");
    fprintf(esito, "=== %s ===\n", titolo ? titolo : "prova");
    double tot = 0, cpu = 0;
    static float ord[IMMAGINI];
    for (int k = 0; k < n_immagini; k++) { tot += durata[k]; cpu += processore[k]; ord[k] = durata[k]; }
    if (n_immagini) {
        qsort(ord, (size_t)n_immagini, sizeof ord[0], per_float);
        fprintf(esito, "immagini %d in %.1f s, strada fatta %.0f m\n", n_immagini, tot / 1000, percorsa);
        fprintf(esito, "ms per immagine: media %.1f (processore %.1f), mediana %.1f, 95%% sotto %.1f, peggiore %.1f\n",
                tot / n_immagini, cpu / n_immagini, ord[n_immagini / 2], ord[n_immagini * 95 / 100], ord[n_immagini - 1]);
        fprintf(esito, "fps medi senza grafica: %.1f\n", 1000.0 * n_immagini / tot);
        /* quello che conta: le immagini con l'auto in corsa (da ferma contro un bordo c'è poco da calcolare) */
        int q = 0; double corsa = 0, ferma = 0;
        for (int k = 0; k < n_immagini; k++) if (andatura[k] > 5) { ord[q++] = durata[k]; corsa += durata[k]; } else ferma += durata[k];
        if (q) {
            qsort(ord, (size_t)q, sizeof ord[0], per_float);
            fprintf(esito, "IN CORSA (oltre 5 m/s): %d immagini, media %.1f ms, mediana %.1f, 95%% sotto %.1f; ferma o quasi per %.1f s, manovre %d\n",
                    q, corsa / q, ord[q / 2], ord[q * 95 / 100], ferma / 1000, manovre);
        }
    }
    {   /* lo stato alla fine: con --fps-finti e URP_PROVA_IMMAGINI due programmi giusti danno la stessa impronta */
        uint32_t h = 2166136261u, o = M32(0x837320);
        for (uint32_t a = 0x7b8140u; a < 0x7b8140u + 16 * 0x11eu; a++) h = (h ^ M8(a)) * 16777619u;
        for (uint32_t a = o + 0x5fc; o && a < o + 0x5fc + 0x90; a++) h = (h ^ M8(a)) * 16777619u;
        extern uint32_t finta_impronta;
        fprintf(esito, "impronta dello stato %08x e dei disegni %08x, posizione %.6f %.6f %.6f\n", h, finta_impronta,
                o ? MF64(o + 0x5fc) : 0, o ? MF64(o + 0x604) : 0, o ? MF64(o + 0x60c) : 0);
    }
    fprintf(esito, "secondo: ms medi, ms peggiore, disegni, vertici per immagine, km/h\n");
    double t = 0, somma = 0, peggio = 0, d = 0, v = 0, km = 0; int q = 0, s = 0;
    for (int k = 0; k < n_immagini; k++) {
        t += durata[k]; somma += durata[k]; d += dis[k]; v += ver[k]; km += andatura[k] * 3.6; q++;
        if (durata[k] > peggio) peggio = durata[k];
        if (t >= 1000) { fprintf(esito, "  %2d: %6.1f %6.1f %5.0f %6.0f %4.0f\n", ++s, somma / q, peggio, d / q, v / q, km / q); t = somma = peggio = d = v = km = 0; q = 0; }
    }
    static const char *const MEM[] = { "VmPeak", "VmHWM", "VmRSS", "RssAnon", "RssFile", "RssShmem", NULL };
    static const char *const TOT[] = { "MemTotal", "MemFree", "MemAvailable", "SwapTotal", NULL };
    fprintf(esito, "memoria\n");
    copia_righe("/proc/self/status", MEM); copia_righe("/proc/meminfo", TOT);
    extern char __executable_start[];           /* su x86 l'eseguibile e' spostato: serve a profilo.py */
#ifdef __x86_64__
    fprintf(esito, "base %x\n", (uint32_t)(uintptr_t)__executable_start);
#endif
    if (getenv("URP_PROVA_SENZA_CAMPIONI")) n_campioni = 0;
    fprintf(esito, "campioni %d (indirizzo quanti)\n", n_campioni);
    qsort(campione, (size_t)n_campioni, sizeof campione[0], per_numero);
    for (int k = 0; k < n_campioni; ) { int j = k; while (j < n_campioni && campione[j] == campione[k]) j++; fprintf(esito, "%x %d\n", campione[k], j - k); k = j; }
    fclose(esito);
    _exit(0);
}

void prova_immagine(void)
{
    static double prima, prima_cpu; static unsigned long pd, pv;
    static int secondi, detto, quante;
    if (urp_partita() != 1) { prima = 0; return; }
    unsigned long nd = finta_disegni - pd, nv = finta_vertici - pv;
    if (gara_da && nv < 100) return;            /* non un'immagine della gara: lo schermo 2D rimostrato (dipende dall'orologio vero) */
    pd = finta_disegni; pv = finta_vertici;
    if (!gara_da) {
        if (nv < 1000) return;                  /* ancora le schermate di caricamento */
        secondi = numero("URP_PROVA_SECONDI", 60);
        gara_da = ora(CLOCK_MONOTONIC); gara_da_gioco = win_orologio_us() / 1e3;
        quante = numero("URP_PROVA_IMMAGINI", 0);
        { extern uint32_t finta_impronta; finta_impronta = 2166136261u; }   /* solo i disegni della gara */
        struct sigaction sa = { .sa_sigaction = preleva, .sa_flags = SA_SIGINFO | SA_ONSTACK | SA_RESTART };
        sigaction(SIGPROF, &sa, NULL);
        struct itimerval ogni = { { 0, 2000 }, { 0, 2000 } };
        setitimer(ITIMER_PROF, &ogni, NULL);
        fprintf(stderr, "Gara partita, misuro per %d secondi...\n", secondi);
    }
    pilota();
    double t = ora(CLOCK_MONOTONIC), c = ora(CLOCK_THREAD_CPUTIME_ID);
    if (prima && n_immagini < IMMAGINI) {
        durata[n_immagini] = (float)(t - prima); processore[n_immagini] = (float)(c - prima_cpu);
        dis[n_immagini] = (unsigned)nd; ver[n_immagini] = (unsigned)nv; andatura[n_immagini] = (float)velocita; n_immagini++;
    }
    prima = t; prima_cpu = c;
    int s = (int)((t - gara_da) / 1000);
    if (s / 10 > detto) { detto = s / 10; fprintf(stderr, "  %d s, %.0f m\n", s, percorsa); }
    if (quante ? n_immagini >= quante : s >= secondi) fine();
}

static void scrivi(const char *nome, uint32_t valore) { uint32_t v = urp_variabile(nome); if (v) M32(v + 0x4c) = valore; }
static int giro(void)
{
    static int fatto;
    if (fatto++) { fprintf(stderr, "La gara e' finita prima del tempo.\n"); fine(); }
    fprintf(stderr, "Menu pronto, carico la pista...\n");
    urp_azione("DETECTTRACK");
    scrivi("NUMERO_CIRCUIT", (uint32_t)numero("URP_PROVA_PISTA", 1));
    scrivi("NOMBRE_DE_TOUR", 5);
    scrivi("IS_CHECK_POINT", 0);
    scrivi("DIFFICULTY", 1);
    urp_azione("RUNADVERS");
    urp_azione("PUSHPAGE; RUNGAME OFFLINE");
    return 1;
}
/* Esc una volta sola, a filmato iniziale avviato (il menu con Tab è spento solo nei filmati) */
static int tasto(uint32_t vk)
{
    static double da;
    if (win_menu_in_gioco || vk != 0x1b) return 0;
    double t = win_orologio_us() / 1e3;           /* l'orologio del programma: con quello finto la prova si ripete uguale */
    if (!da) da = t;
    return t - da > 2000 && t - da < 2400;
}
extern int finta_impronta_attiva;
__attribute__((constructor)) static void prepara(void) {
    const char *e = getenv("WINFINTO_OROLOGIO");
    finta_impronta_attiva = e && !strcmp(e, "finto");
    e = getenv("URP_PROVA_SOLO_ESC");                /* 1: solo il salto del filmato, poi i menu veri; 2: niente (per guardarli) */
    if (!e || e[0] != '2') urp_prova_tasto = tasto;
    if (e) return;       /* solo il salto del filmato: poi i menu veri (per guardarli) */
    urp_prova_giro = giro; urp_prova_comando = comando; }
