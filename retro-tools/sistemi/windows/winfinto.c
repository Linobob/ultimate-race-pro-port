/* winfinto.c — nucleo del Windows finto: caricamento dell'eseguibile, registro delle chiamate,
 * memoria, percorsi dei file, maniglie. Vedi winfinto.h e il README (retro-tools, licenza MIT).
 *
 * Linux x86-64 (o a 32 bit) e Windows a 64 bit (winfinto_win32.c): la memoria del programma sta
 * agli indirizzi originali, sotto i 4 GB. Su Linux va compilato come eseguibile a posizione
 * indipendente (-fPIE -pie), così il nostro codice finisce in alto e lascia libero lo spazio del
 * programma originale; su Windows a 64 bit eseguibile e DLL stanno già sopra i 4 GB.
 * Nel browser (WebAssembly, winfinto_web.c) gli indirizzi sono quelli della memoria lineare, a 32
 * bit: il programma originale occupa la parte bassa, e le zone sono più strette (vedi sotto).
 */
#define _GNU_SOURCE
#define X86_MEM_BASE_SCRIVIBILE     /* qui si sceglie x86_mem_base (memoria spostata) */
#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdlib.h>
#include <strings.h>
#include <sys/stat.h>
#if !defined(_WIN32) && !defined(__EMSCRIPTEN__)
#include <execinfo.h>
#include <sys/mman.h>
#endif
#include <time.h>
#include <unistd.h>
#include "winfinto.h"

#define FINTE        0xf1000000u        /* indirizzi finti delle funzioni di Windows */
#define RITORNO      0xf0f0f0f0u        /* indirizzo di ritorno finto per le chiamate fatte da noi */
#ifdef __EMSCRIPTEN__
/* Nel browser la memoria si paga tutta: zone strette, sotto WEB_FINE_ZONE (il nostro codice C,
 * la sua pila e la sua memoria stanno sopra: winfinto.py --web passa -sGLOBAL_BASE). */
#define ARENA        0x01000000u        /* memoria dinamica del programma: 512 MB (si occupa solo */
#define ARENA_DIM    0x20000000u        /* quella usata; i blocchi liberati si riusano per classe) */
#define STACK        0x21000000u
#define STACK_DIM    0x00200000u
#define MAPPE        0x21400000u        /* file mappati in memoria */
#define MAPPE_FINE   WEB_FINE_ZONE
#else
#define STACK        0x0e000000u
#define STACK_DIM    0x00200000u
#define ARENA        0x10000000u        /* memoria dinamica del programma */
#if UINTPTR_MAX == 0xffffffffu
/* Processo a 32 bit (ARM): tutto sotto 0x40000000, perché sopra stanno il nostro codice (collegato a
 * 0x70000000), le librerie e la pila; va bene anche se il sistema dà ai programmi solo 2 GB. */
#define ARENA_DIM    0x20000000u
#define MAPPE        0x30000000u        /* file mappati in memoria */
#define MAPPE_FINE   0x40000000u
#else
#define ARENA_DIM    0x40000000u
#define MAPPE        0x60000000u        /* file mappati in memoria */
#define MAPPE_FINE   0xe0000000u
#endif
#endif

#ifndef X86_CPU_ESTERNA
x86_cpu X;
#endif
win_opzioni win_opz = { .mostra = 20 };
uint32_t win_base, win_dim_immagine, win_ingresso;
char win_cartella_virtuale[260] = "C:\\GIOCO";
char win_nome_programma[260];

static FILE *registro;
static unsigned long n_chiamate, n_righe;
static uint32_t ultimo_errore;
/* Ultima chiamata a Windows, per i messaggi d'errore: si descrive solo se serve (descriverle tutte
 * costa, e le chiamate sono milioni). */
static const win_importata *ultima_f;
static uint32_t ultima_a[32], ultima_da;
static void descrivi(char *s, size_t n, const win_importata *f, const uint32_t *a);
static int profondita;

/* --- registro ------------------------------------------------------------------------------- */
static void vlog(const char *formato, va_list ap)
{
    if (!registro) registro = stderr;
    fprintf(registro, "%*s", profondita * 2, "");
    vfprintf(registro, formato, ap);
    fputc('\n', registro);
    fflush(registro);                /* se il programma cade di colpo, il registro resta (su Windows è l'unica traccia) */
    n_righe++;
}

void win_log(const char *formato, ...)
{
    va_list ap;
    va_start(ap, formato); vlog(formato, ap); va_end(ap);
}

static void pila(FILE *out)
{
    /* Le funzioni tradotte sono funzioni C con l'indirizzo originale nel nome: la pila delle
     * chiamate del nostro processo è anche quella del programma originale. */
#if defined(_WIN32) || defined(__EMSCRIPTEN__)
    fprintf(out, "Funzioni del programma in corso: (qui non le so elencare; vedi la versione per Linux)\n");
    return;
#else
    void *v[64];
    int n = backtrace(v, 64);
    char **nomi = backtrace_symbols(v, n);
    fprintf(out, "Funzioni del programma in corso (dalla più interna):");
    int trovate = 0;
    for (int k = 0; nomi && k < n; k++) {
        char *p = strstr(nomi[k], "(f_");
        if (p) { fprintf(out, " 0x%.6s", p + 3); trovate++; }
    }
    fprintf(out, trovate ? "\n" : " (nessuna: serve collegare con -rdynamic)\n");
#endif
}

#define EXTRA 1024
static win_importata extra[EXTRA];      /* funzioni registrate a mano e metodi degli oggetti finti */
static int n_extra;
static win_importata *funzione_n(int k) { return k < win_n_importate ? &win_importate[k] : &extra[k - win_n_importate]; }
static const char *separatore(const win_importata *f) { return strchr(f->dll, '.') ? "!" : "::"; }

static void riepilogo(FILE *out)
{
    unsigned vere = 0, finte = 0;
    int tutte = win_n_importate + n_extra;
    for (int k = 0; k < tutte; k++)
        if (funzione_n(k)->chiamate) { if (funzione_n(k)->fn) vere++; else finte++; }
    fprintf(out, "\n=== Riepilogo: %lu chiamate a Windows, %u funzioni diverse (%u nostre, %u finte) ===\n",
            n_chiamate, vere + finte, vere, finte);
    for (int giro = 0; giro < 2; giro++) {
        fprintf(out, giro ? "Con una nostra versione:\n" : "Finte (rispondono 0), da guardare per prime:\n");
        for (int k = 0; k < tutte; k++) {
            win_importata *f = funzione_n(k);
            if (f->chiamate && !f->fn == !giro)
                fprintf(out, "  %8u  %s%s%s\n", f->chiamate, f->dll, separatore(f), f->nome);
        }
    }
}

/* Su Windows un programma senza console non ha dove mostrare i suoi errori: si chiudeva senza dire
 * niente. Lì l'errore che ferma il programma compare anche in una finestra, con il percorso del registro.
 * Non nelle prove automatiche (--secondi, o variabile WINFINTO_SENZA_AVVISI), dove la finestra le fermerebbe. */
static void avvisa(const char *testo)
{
#ifdef _WIN32
    if (win_opz.secondi || getenv("WINFINTO_SENZA_AVVISI")) return;
    char t[4000], titolo[300];
    snprintf(t, sizeof t, "%s%s%s", testo, win_opz.registro ? "\n\nRegistro: " : "", win_opz.registro ? win_opz.registro : "");
    if (t[0] >= 'a' && t[0] <= 'z') t[0] -= 'a' - 'A';
    snprintf(titolo, sizeof titolo, "%s: errore", win_nome_programma[0] ? win_nome_programma : "winfinto");
    os_avviso(titolo, t);
#else
    (void)testo;
#endif
}

/* Un errore prima che il programma parta (memoria, eseguibile, registro): sullo stderr, nel registro
 * se è già aperto, e in una finestra su Windows. */
static void errore_avvio(const char *formato, ...)
{
    char m[2000];
    va_list ap;
    va_start(ap, formato); vsnprintf(m, sizeof m, formato, ap); va_end(ap);
    fprintf(stderr, "Errore: %s\n", m);
    if (registro && registro != stderr) { fprintf(registro, "Errore: %s\n", m); fflush(registro); }
    avvisa(m);
}

void win_fine(int codice)
{
    if (!registro) registro = stderr;
    riepilogo(registro);
    if (registro != stderr) { riepilogo(stderr); fclose(registro); }
    exit(codice);
}

void win_errore(const char *formato, ...)
{
    va_list ap;
    if (!registro) registro = stderr;
    for (int giro = 0; giro < 2; giro++) {
        FILE *out = giro ? stderr : registro;
        if (giro && registro == stderr) break;
        fprintf(out, "\n*** Fermato: ");
        va_start(ap, formato); vfprintf(out, formato, ap); va_end(ap);
        fprintf(out, "\n");
        if (ultima_f) {
            char riga[600];
            descrivi(riga, sizeof riga, ultima_f, ultima_a);
            fprintf(out, "Ultima chiamata a Windows: %s chiamata da 0x%x\n", riga, ultima_da);
        }
        fprintf(out, "EAX=%08x ECX=%08x EDX=%08x EBX=%08x ESP=%08x EBP=%08x ESI=%08x EDI=%08x\n",
                EAX, ECX, EDX, EBX, ESP, EBP, ESI, EDI);
        pila(out);
    }
    char m[2000];
    va_start(ap, formato); vsnprintf(m, sizeof m, formato, ap); va_end(ap);
    avvisa(m);
    win_fine(3);
}

void win_ultimo_errore(uint32_t codice) { ultimo_errore = codice; }
uint32_t win_leggi_ultimo_errore(void) { return ultimo_errore; }

#if defined(_WIN32) || defined(__EMSCRIPTEN__)
static void errore_grave(const char *cosa, uintptr_t indirizzo)
{
    if (OS_BASE && indirizzo - OS_BASE < 0x100000000ull)
        win_errore("%s all'indirizzo 0x%llx del programma", cosa, (unsigned long long)(indirizzo - OS_BASE));
    win_errore("%s all'indirizzo 0x%llx", cosa, (unsigned long long)indirizzo);
}
static void tempo_scaduto(void)
{
    win_errore("passati %d secondi (il programma sta girando, o aspetta qualcosa)", win_opz.secondi);
}
#else
static void segnale(int s, siginfo_t *info, void *contesto)
{
    (void)contesto;
    static int dentro;
    if (dentro++) _exit(4);
    if (s == SIGALRM) win_errore("passati %d secondi (il programma sta girando, o aspetta qualcosa)", win_opz.secondi);
    uintptr_t a = (uintptr_t)info->si_addr;
    const char *cosa = s == SIGSEGV ? "accesso a memoria non valida" : s == SIGFPE ? "errore aritmetico" : "segnale";
    if (OS_BASE && a - OS_BASE < 0x100000000ull) win_errore("%s all'indirizzo 0x%llx del programma", cosa, (unsigned long long)(a - OS_BASE));
    win_errore("%s all'indirizzo 0x%llx", cosa, (unsigned long long)a);
}
#endif

/* --- memoria -------------------------------------------------------------------------------- */
typedef struct { uint32_t ind, dim; } zona;
static zona zone[256];
static int n_zone;
static uint32_t arena_cima = ARENA, pagine_fondo = ARENA + ARENA_DIM, mappe_cima = MAPPE;

static uint32_t l32(const uint8_t *p) { uint32_t v; memcpy(&v, p, 4); return v; }

/* Prenotazioni. Le zone del programma (eseguibile, stack, memoria dinamica, file mappati) si
 * tengono da parte all'avvio, prima di aprire la finestra: il driver della scheda video, quando
 * crea il contesto OpenGL, può prendersi memoria bassa proprio lì. Una zona prenotata non costa
 * memoria vera; si riempie dopo, dentro lo spazio già nostro. */
#define MAX_PRENOTATE 128
static zona prenotate[MAX_PRENOTATE];
static int n_prenotate;

static int prenotata(uint32_t ind, uint32_t dim)
{
    for (int k = 0; k < n_prenotate; k++)
        if (ind >= prenotate[k].ind && (uint64_t)ind + dim <= (uint64_t)prenotate[k].ind + prenotate[k].dim) return 1;
    return 0;
}

static void aggiungi_prenotata(uint32_t ind, uint32_t dim)
{
    if (n_prenotate < MAX_PRENOTATE) { prenotate[n_prenotate].ind = ind; prenotate[n_prenotate].dim = dim; n_prenotate++; }
}

#ifndef _WIN32
#ifndef __EMSCRIPTEN__
/* Chi occupa una zona di memoria (dalle righe di /proc/self/maps). */
static void os_descrivi_memoria(uint32_t ind, uint32_t dim, char *testo, size_t n)
{
    FILE *f = fopen("/proc/self/maps", "r");
    char riga[600];
    size_t k = 0;
    int righe = 0;
    testo[0] = 0;
    if (!f) return;
    while (fgets(riga, sizeof riga, f) && k + 200 < n) {
        unsigned long long a, b;
        if (sscanf(riga, "%llx-%llx", &a, &b) != 2 || b <= OS_BASE + ind || a >= OS_BASE + (unsigned long long)ind + dim) continue;
        if (righe++ == 8) { k += snprintf(testo + k, n - k, "\n  ..."); break; }
        riga[strcspn(riga, "\n")] = 0;
        k += snprintf(testo + k, n - k, "\n  %s", riga);
    }
    fclose(f);
}

/* Un posto libero di dim byte, allineato a 4 GB (per la memoria spostata). */
uint64_t os_trova_spazio(uint64_t dim)
{
    uint64_t piu = dim + 0x100000000ull;
    void *p = mmap(NULL, piu, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
    if (p == MAP_FAILED) return 0;
    munmap(p, piu);
    return ((uint64_t)(uintptr_t)p + 0xffffffffull) & ~0xffffffffull;
}
#endif
#endif

#ifdef X86_MEM_SPOSTATA
/* x86_mem_base: costante per il resto del programma (x86rt.h), si scrive solo qui all'avvio */
uintptr_t x86_mem_base;
#endif

#ifdef X86_MEM_SPOSTATA
/* 1 se la zona agli indirizzi veri (base ancora a zero) è tutta libera. */
static int zona_libera(uint32_t ind, uint32_t dim)
{
#ifdef _WIN32
    return os_zona_libera(ind, dim);
#else
    void *p = mmap(P(ind), dim, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE | MAP_NORESERVE, -1, 0);
    if (p == MAP_FAILED) return 0;
    munmap(p, dim);
    return p == P(ind);
#endif
}
#endif

/* Il messaggio quando una zona non si prenota, con chi la occupa. */
static void zona_occupata(const char *cosa, uint32_t ind, uint32_t dim)
{
    char chi[2000] = "";
#ifndef __EMSCRIPTEN__
    os_descrivi_memoria(ind, dim, chi, sizeof chi);
#endif
    errore_avvio("impossibile tenere da parte la memoria per %s a 0x%x-0x%x (occupata da altro).%s%s",
                 cosa, ind, ind + dim, chi[0] ? "\nLa occupa:" : "", chi);
}

static void prenota_zona(uint32_t ind, uint32_t dim, const char *cosa)
{
#ifdef __EMSCRIPTEN__
    (void)ind; (void)dim; (void)cosa;    /* nel browser la memoria bassa è già tutta del programma */
#else
    if (prenotata(ind, dim) || n_prenotate >= MAX_PRENOTATE) return;
#ifdef _WIN32
    void *p = os_prenota(ind, dim);
#else
    void *p = mmap(P(ind), dim, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE | MAP_NORESERVE, -1, 0);
    if (p == MAP_FAILED) p = NULL;
#endif
    if (p != P(ind)) {
        zona_occupata(cosa, ind, dim);
        exit(2);
    }
    aggiungi_prenotata(ind, dim);
#endif
}

/* Tiene da parte tutte le zone del programma. Se l'eseguibile si legge già, la sua esatta;
 * altrimenti (dati ancora da importare) quella dove stanno quasi tutti i programmi: 0x400000 e su. */
void win_prenota(void)
{
    uint32_t base = 0x00400000u, dim = STACK - 0x00400000u;
    FILE *f = win_opz.programma ? fopen(win_opz.programma, "rb") : NULL;
    int noto = 0;
    if (f) {
        uint8_t t[0x400];
        size_t n = fread(t, 1, sizeof t, f);
        fclose(f);
        uint32_t pe = n > 0x40 ? l32(t + 0x3c) : 0;
        if (n >= 0x200 && t[0] == 'M' && t[1] == 'Z' && pe + 0x60 < n && !memcmp(t + pe, "PE\0\0", 4)) {
            base = l32(t + pe + 24 + 28);
            dim = (l32(t + pe + 24 + 56) + 0xffff) & ~0xffffu;
            noto = 1;
        }
    }
#ifdef X86_MEM_SPOSTATA
    /* Memoria spostata: agli indirizzi originali se le zone principali sono libere (come sempre),
     * altrimenti tutta (4 GB di indirizzi, senza memoria vera) in un posto libero più in alto.
     * WINFINTO_MEMORIA=alta o bassa per sceglierla a mano. */
    const char *scelta = getenv("WINFINTO_MEMORIA");
    int alta;
    if (scelta && !strcmp(scelta, "alta")) alta = 1;
    else if (scelta && !strcmp(scelta, "bassa")) alta = 0;
    else alta = !(zona_libera(base, noto ? dim : 0x600000u) && zona_libera(STACK, STACK_DIM) && zona_libera(ARENA, ARENA_DIM));
    if (alta) {
        x86_mem_base = (uintptr_t)os_trova_spazio(0x100000000ull);
        if (!x86_mem_base) { errore_avvio("non trovo 4 GB di indirizzi liberi per la memoria del programma."); exit(2); }
        win_log("Memoria: agli indirizzi originali c'è già altro, il programma sta a 0x%llx più i suoi indirizzi",
                (unsigned long long)x86_mem_base);
    } else win_log("Memoria: agli indirizzi originali");
#endif
    if (base >= STACK || (uint64_t)base + dim <= STACK) {
        if (noto) prenota_zona(base, dim, "l'eseguibile");
        else {
            /* Eseguibile non ancora noto (dati da importare): solo i pezzi liberi. Sotto Proton, per
             * esempio, qualcosa di Windows sta già lì; se è proprio dove va l'eseguibile, lo dirà
             * mappa() quando l'eseguibile si carica. */
#if defined(_WIN32)
            os_prenota_libere(base, dim, aggiungi_prenotata);
#elif !defined(__EMSCRIPTEN__)
            void *p = mmap(P(base), dim, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE | MAP_NORESERVE, -1, 0);
            if (p == P(base)) aggiungi_prenotata(base, dim);
            else if (p != MAP_FAILED) munmap(p, dim);
#endif
        }
    }
    prenota_zona(STACK, STACK_DIM, "lo stack");
    prenota_zona(ARENA, ARENA_DIM, "la memoria dinamica");
    /* I file mappati: quello che si può (su Windows c'è sempre una pagina di sistema a 0x7ffe0000,
     * e altro può esserci): i pezzi liberi, in ordine di indirizzo. Se non si prenota niente, i file
     * si mappano dove capita dentro la zona, come prima. */
#if defined(_WIN32)
    os_prenota_libere(MAPPE, MAPPE_FINE - MAPPE, aggiungi_prenotata);
#elif defined(__EMSCRIPTEN__)
    (void)aggiungi_prenotata;
#else
    void *p = mmap(P(MAPPE), MAPPE_FINE - MAPPE, PROT_NONE,
                   MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE | MAP_NORESERVE, -1, 0);
    if (p == P(MAPPE)) aggiungi_prenotata(MAPPE, MAPPE_FINE - MAPPE);
    else if (p != MAP_FAILED) munmap(p, MAPPE_FINE - MAPPE);
#endif
}

static void *mappa(uint32_t ind, uint32_t dim, const char *cosa)
{
    int nostra = prenotata(ind, dim);
#if defined(_WIN32)
    void *p = nostra ? os_impegna(ind, dim) : os_riserva(ind, dim);
#elif defined(__EMSCRIPTEN__)
    void *p = os_riserva(ind, dim);
    (void)nostra;
#else
    void *p = mmap(P(ind), dim, PROT_READ | PROT_WRITE,
                   MAP_PRIVATE | MAP_ANONYMOUS | (nostra ? MAP_FIXED : MAP_FIXED_NOREPLACE) | MAP_NORESERVE, -1, 0);
#endif
    if (p != P(ind)) {
        zona_occupata(cosa, ind, dim);
        exit(2);
    }
    return p;
}

static void aggiungi_zona(uint32_t ind, uint32_t dim)
{
    if (n_zone < 256) { zone[n_zone].ind = ind; zone[n_zone].dim = dim; n_zone++; }
}

int win_mappato(uint32_t a, uint32_t n)
{
    uint64_t fine = (uint64_t)a + n;
    if (a >= ARENA && fine <= arena_cima) return 1;
    if (a >= pagine_fondo && fine <= (uint64_t)ARENA + ARENA_DIM) return 1;
    for (int k = 0; k < n_zone; k++)
        if (a >= zone[k].ind && fine <= (uint64_t)zone[k].ind + zone[k].dim) return 1;
    return 0;
}

const char *win_stringa(uint32_t a)
{
    int n = 0;
    if (a < 0x10000 || a == win_base) return NULL;
    for (;; n++) {
        if (!win_mappato(a + n, 1)) return NULL;
        unsigned char c = (unsigned char)S(a)[n];
        if (!c) break;
        if ((c < 32 && c != '\n' && c != '\r' && c != '\t') || n > 300) return NULL;
    }
    return n >= 2 ? S(a) : NULL;
}

/* Blocchi con intestazione di 16 byte, riusati per classe di dimensione. Semplice e prevedibile:
 * gli indirizzi restituiti sono gli stessi a ogni avvio. */
typedef struct blocco { uint32_t chiesti, classe; struct blocco *libero; } blocco;
#define CLASSI 96
static blocco *liberi[CLASSI];

static uint32_t classe_di(uint32_t n, uint32_t *dim)
{
    if (n <= 1024) { uint32_t c = (n + 15) / 16; if (!c) c = 1; *dim = c * 16; return c; }
    uint32_t c = 65, d = 2048;
    while (d < n && c < CLASSI - 1) { d <<= 1; c++; }
    if (d < n) { *dim = (n + 4095) & ~4095u; return 0; }      /* enorme: mai riusato */
    *dim = d;
    return c;
}

void *win_alloca(uint32_t n, int azzera)
{
    uint32_t dim, c = classe_di(n, &dim);
    blocco *b;
    if (c && liberi[c]) {
        b = liberi[c]; liberi[c] = b->libero;
        if (azzera) memset(b + 1, 0, dim);
    } else {
        if ((uint64_t)arena_cima + 16 + dim > pagine_fondo) return NULL;
        b = P(arena_cima);
        arena_cima += 16 + dim;                    /* memoria appena mappata: già a zero */
    }
    b->chiesti = n; b->classe = c; b->libero = NULL;
    return b + 1;
}

void win_libera(void *p)
{
    if (!p) return;
    blocco *b = (blocco *)p - 1;
    if (!b->classe || b->classe >= CLASSI) return;
    b->libero = liberi[b->classe]; liberi[b->classe] = b;
}

uint32_t win_dimensione(void *p) { return p ? ((blocco *)p - 1)->chiesti : 0; }

void *win_rialloca(void *p, uint32_t n, int azzera)
{
    if (!p) return win_alloca(n, azzera);
    blocco *b = (blocco *)p - 1;
    uint32_t dim, vecchi = b->chiesti;
    if (classe_di(n, &dim) == b->classe && b->classe) {
        if (azzera && n > vecchi) memset((char *)p + vecchi, 0, n - vecchi);
        b->chiesti = n;
        return p;
    }
    void *q = win_alloca(n, azzera);
    if (!q) return NULL;
    memcpy(q, p, vecchi < n ? vecchi : n);
    win_libera(p);
    return q;
}

char *win_copia_stringa(const char *s)
{
    char *p = win_alloca((uint32_t)strlen(s) + 1, 0);
    if (p) strcpy(p, s);
    return p;
}

void *win_pagine(uint32_t n)
{
    n = (n + 0xffff) & ~0xffffu;                   /* VirtualAlloc lavora a blocchi di 64 KB */
    if ((uint64_t)pagine_fondo - n < arena_cima) return NULL;
    pagine_fondo -= n;
    return P(pagine_fondo);
}

void *win_mappa_file(int fd, uint64_t posizione, uint32_t n, int scrivibile)
{
    uint32_t dim = (n + 0xffff) & ~0xffffu;
    /* se qui non c'è un pezzo prenotato abbastanza grande, il primo più avanti che lo è */
    if (!prenotata(mappe_cima, dim))
        for (int k = 0; k < n_prenotate; k++) {
            uint32_t inizio = prenotate[k].ind > mappe_cima ? prenotate[k].ind : mappe_cima;
            if (prenotate[k].ind >= MAPPE && (uint64_t)prenotate[k].ind + prenotate[k].dim <= MAPPE_FINE
                && (uint64_t)inizio + dim <= (uint64_t)prenotate[k].ind + prenotate[k].dim) { mappe_cima = inizio; break; }
        }
    if ((uint64_t)mappe_cima + dim > MAPPE_FINE) return NULL;
    /* Copia privata: quello che il programma scrive nella vista non arriva al file. */
#if defined(_WIN32) || defined(__EMSCRIPTEN__)
    void *p = os_mappa_copia(fd, posizione, n, mappe_cima, prenotata(mappe_cima, dim));
#else
    void *p = mmap(P(mappe_cima), n, PROT_READ | PROT_WRITE,
                   MAP_PRIVATE | (prenotata(mappe_cima, dim) ? MAP_FIXED : MAP_FIXED_NOREPLACE), fd, (off_t)posizione);
    if (p == MAP_FAILED) p = NULL;
#endif
    (void)scrivibile;
    if (p != P(mappe_cima)) return NULL;
    aggiungi_zona(mappe_cima, n);
    mappe_cima += dim;
    return p;
}

void win_smappa(void *p)
{
    for (int k = 0; k < n_zone; k++)
        if (zone[k].ind == G(p) && G(p) >= MAPPE) {
#if defined(_WIN32)
            if (prenotata(zone[k].ind, zone[k].dim)) os_disimpegna(p, zone[k].dim); else os_libera(p);
#elif defined(__EMSCRIPTEN__)
            os_libera(p);
#else
            if (prenotata(zone[k].ind, zone[k].dim))      /* torna una zona prenotata, non un buco */
                mmap(p, zone[k].dim, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED | MAP_NORESERVE, -1, 0);
            else munmap(p, zone[k].dim);
#endif
            zone[k] = zone[--n_zone];
            return;
        }
}

/* --- percorsi dei file ---------------------------------------------------------------------- */
typedef struct { char windows[260]; char vera[1024]; char scritture[1024]; int cd; char volume[64]; } montaggio;
static montaggio montaggi[8];
static int n_montaggi;

void win_monta(const char *windows, const char *vera, const char *scritture)
{
    if (n_montaggi >= 8) return;
    montaggio *m = &montaggi[n_montaggi++];
    snprintf(m->windows, sizeof m->windows, "%s", windows);
    size_t n = strlen(m->windows);
    if (n && m->windows[n - 1] == '\\') m->windows[n - 1] = 0;
    snprintf(m->vera, sizeof m->vera, "%s", vera);
    snprintf(m->scritture, sizeof m->scritture, "%s", scritture ? scritture : "");
}

void win_monta_cd(const char *windows, const char *vera, const char *volume)
{
    if (n_montaggi >= 8) return;
    win_monta(windows, vera, NULL);
    montaggi[n_montaggi - 1].cd = 1;
    snprintf(montaggi[n_montaggi - 1].volume, 64, "%s", volume ? volume : "");
}

static montaggio *unita(char lettera)
{
    montaggio *m = NULL;
    for (int k = 0; k < n_montaggi; k++)
        if (toupper((unsigned char)montaggi[k].windows[0]) == toupper((unsigned char)lettera) && (!m || montaggi[k].cd)) m = &montaggi[k];
    return m;
}
int win_tipo_unita(char lettera) { montaggio *m = unita(lettera); return !m ? 0 : m->cd ? 5 : 3; }
const char *win_nome_volume(char lettera) { montaggio *m = unita(lettera); return m ? m->volume : NULL; }

void win_percorso_assoluto(const char *w, char *out, size_t n)
{
    char t[600];
    if (w[0] && w[1] == ':') snprintf(t, sizeof t, "%s", w);
    else if (w[0] == '\\' || w[0] == '/') snprintf(t, sizeof t, "%.2s%s", win_cartella_virtuale, w);
    else snprintf(t, sizeof t, "%s\\%s", win_cartella_virtuale, w);
    /* normalizza: barre, "." e ".." */
    char *parti[64]; int np = 0;
    for (char *p = t; *p; p++) if (*p == '/') *p = '\\';
    char *salva, *pezzo = strtok_r(t + 2, "\\", &salva);
    for (; pezzo; pezzo = strtok_r(NULL, "\\", &salva)) {
        if (!strcmp(pezzo, ".")) continue;
        if (!strcmp(pezzo, "..")) { if (np) np--; continue; }
        if (np < 64) parti[np++] = pezzo;
    }
    size_t k = (size_t)snprintf(out, n, "%c:", toupper((unsigned char)t[0]));
    if (!np) snprintf(out + k, n - k, "\\");
    for (int i = 0; i < np && k < n; i++) k += (size_t)snprintf(out + k, n - k, "\\%s", parti[i]);
}

/* Scende da `radice` lungo `resto` (pezzi separati da \) senza badare a maiuscole e minuscole.
 * Restituisce 1 se tutto il percorso esiste; in `out` c'è comunque il percorso migliore. */
static int scendi(const char *radice, const char *resto, char *out, size_t n)
{
    char t[600];
    int esiste = 1;
    snprintf(t, sizeof t, "%s", resto);
    snprintf(out, n, "%s", radice);
    char *salva, *pezzo = strtok_r(t, "\\", &salva);
    for (; pezzo; pezzo = strtok_r(NULL, "\\", &salva)) {
        char trovato[300] = "";
        DIR *d = esiste ? opendir(out) : NULL;
        if (d) {
            struct dirent *e;
            while ((e = readdir(d)))
                if (!strcasecmp(e->d_name, pezzo)) { snprintf(trovato, sizeof trovato, "%s", e->d_name); break; }
            closedir(d);
        }
        if (!trovato[0]) { esiste = 0; snprintf(trovato, sizeof trovato, "%s", pezzo); }
        size_t k = strlen(out);
        snprintf(out + k, n - k, "/%s", trovato);
    }
    return esiste;
}

static void crea_cartelle(char *percorso)
{
    for (char *p = percorso + 1; *p; p++)
        if (*p == '/') { *p = 0; mkdir(percorso, 0777); *p = '/'; }
}

static void copia_file(const char *da, const char *a)
{
    FILE *i = fopen(da, "rb"), *o = i ? fopen(a, "wb") : NULL;
    char b[65536]; size_t n;
    if (o) while ((n = fread(b, 1, sizeof b, i)) > 0) fwrite(b, 1, n, o);
    if (i) fclose(i);
    if (o) fclose(o);
}

int win_percorso(const char *w, char *vero, size_t n, int per_scrivere)
{
    char ass[600];
    win_percorso_assoluto(w, ass, sizeof ass);
    for (int k = 0; k < n_montaggi; k++) {
        montaggio *m = &montaggi[k];
        size_t l = strlen(m->windows);
        if (strncasecmp(ass, m->windows, l) || (ass[l] && ass[l] != '\\')) continue;
        const char *resto = ass + l;
        char base[1200];
#ifdef __EMSCRIPTEN__
        os_web_file(m->vera, resto);        /* la pagina può mettere ora il file nel file system */
#endif
        int in_base = scendi(m->vera, resto, base, sizeof base);
        if (m->scritture[0]) {
            if (scendi(m->scritture, resto, vero, n)) return 0;
            if (per_scrivere) {
                /* il percorso sotto `scritture` ricalca i nomi veri della cartella del gioco */
                snprintf(vero, n, "%s%s", m->scritture, base + strlen(m->vera));
                crea_cartelle(vero);
                struct stat st;
                if (in_base && !stat(base, &st) && S_ISREG(st.st_mode)) copia_file(base, vero);
                return 0;
            }
        } else if (per_scrivere) return -1;
        snprintf(vero, n, "%s", base);
        return 0;
    }
    return -1;
}

/* --- maniglie ------------------------------------------------------------------------------- */
#define MANIGLIE 1024
static win_maniglia maniglie[MANIGLIE];

uint32_t win_nuova_maniglia(int tipo, int fd, void *dati)
{
    for (int k = 1; k < MANIGLIE; k++)
        if (maniglie[k].tipo == WIN_M_LIBERA) {
            maniglie[k].tipo = tipo; maniglie[k].fd = fd; maniglie[k].dati = dati; maniglie[k].n = 0;
            return 0x100 + (uint32_t)k * 4;
        }
    return 0;
}

win_maniglia *win_maniglia_di(uint32_t h, int tipo)
{
    uint32_t k = (h - 0x100) / 4;
    if (h < 0x104 || (h & 3) || k >= MANIGLIE || maniglie[k].tipo == WIN_M_LIBERA) return NULL;
    if (tipo && maniglie[k].tipo != tipo) return NULL;
    return &maniglie[k];
}

void win_chiudi_maniglia(uint32_t h)
{
    win_maniglia *m = win_maniglia_di(h, 0);
    if (m) m->tipo = WIN_M_LIBERA;
}

/* --- funzioni registrate a mano e sostituzioni ---------------------------------------------- */
static struct { uint32_t ind; void (*fn)(void); } sostituite[64];
static int n_sostituite;

static int stessa_dll(const char *a, const char *b)
{
    size_t la = strcspn(a, "."), lb = strcspn(b, ".");
    const char *ba = strrchr(a, '\\'), *bb = strrchr(b, '\\');
    if (ba) { a = ba + 1; la = strcspn(a, "."); }
    if (bb) { b = bb + 1; lb = strcspn(b, "."); }
    return la == lb && !strncasecmp(a, b, la);
}

uint32_t win_registra(const char *dll, const char *nome, int byte, win_funzione fn)
{
    if (n_extra >= EXTRA) win_errore("troppe funzioni registrate");
    win_importata *f = &extra[n_extra];
    f->dll = dll; f->nome = nome; f->byte = byte; f->fn = fn;
    return FINTE + (uint32_t)(win_n_importate + n_extra++) * 4;
}

uint32_t win_cerca(const char *dll, const char *nome)
{
    for (int k = 0; k < n_extra; k++)
        if (stessa_dll(extra[k].dll, dll) && !strcmp(extra[k].nome, nome))
            return FINTE + (uint32_t)(win_n_importate + k) * 4;
    for (int k = 0; k < win_n_importate; k++)
        if (stessa_dll(win_importate[k].dll, dll) && !strcmp(win_importate[k].nome, nome))
            return FINTE + (uint32_t)k * 4;
    return 0;
}

int win_libreria_presente(const char *dll)
{
    for (int k = 0; k < n_extra; k++)
        if (stessa_dll(extra[k].dll, dll)) return 1;
    return 0;
}

void win_sostituisci(uint32_t indirizzo, void (*fn)(void))
{
    if (n_sostituite < 64) { sostituite[n_sostituite].ind = indirizzo; sostituite[n_sostituite++].fn = fn; }
}

/* --- oggetti finti -------------------------------------------------------------------------- */
/* In memoria del programma: [tabella dei metodi][riferimenti][numero dell'interfaccia][0][dati]. */
static uint32_t tabelle_metodi[64];
static uint32_t generico_AddRef(uint32_t *a) { return ++M32(a[0] + 4); }
static uint32_t generico_Release(uint32_t *a) { return M32(a[0] + 4) ? --M32(a[0] + 4) : 0; }
WIN_DEBOLE(win_interfaccia_da_guid) const char *win_interfaccia_da_guid(const uint8_t *guid) { (void)guid; return NULL; }
static uint32_t generico_QueryInterface(uint32_t *a)
{
    /* oggetto, identificativo dell'interfaccia chiesta, dove mettere il risultato */
    const uint8_t *g = P(a[1]);
    const char *mia = win_interfaccia_di(a[0]), *chiesta = win_interfaccia_da_guid(g);
    win_log("%s: chiesta l'interfaccia {%02x%02x%02x%02x-%02x%02x-%02x%02x-%02x%02x-%02x%02x%02x%02x%02x%02x} = %s",
            mia ? mia : "?", g[3], g[2], g[1], g[0], g[5], g[4], g[7], g[6], g[8], g[9], g[10], g[11], g[12], g[13], g[14], g[15],
            chiesta ? chiesta : "sconosciuta: rispondo che non c'è");
    if (!chiesta) { if (a[2]) M32(a[2]) = 0; return 0x80004002u; }          /* E_NOINTERFACE */
    if (mia && !strcmp(mia, chiesta)) { M32(a[0] + 4)++; M32(a[2]) = a[0]; }
    else M32(a[2]) = win_crea_oggetto(chiesta, win_dimensione(P(a[0])) - 16);
    return 0;
}

uint32_t win_crea_oggetto(const char *interfaccia, uint32_t extra)
{
    int i = 0;
    while (i < win_n_interfacce && strcmp(win_interfacce[i].nome, interfaccia)) i++;
    if (i == win_n_interfacce || i >= 64) win_errore("interfaccia sconosciuta: %s", interfaccia);
    const win_interfaccia *f = &win_interfacce[i];
    if (!tabelle_metodi[i]) {
        static const win_funzione generici[3] = { generico_QueryInterface, generico_AddRef, generico_Release };
        tabelle_metodi[i] = G(win_alloca((uint32_t)f->n * 4, 1));
        for (int k = 0; k < f->n; k++) {
            win_funzione fn = f->metodi[k].fn ? f->metodi[k].fn : k < 3 ? generici[k] : NULL;
            M32(tabelle_metodi[i] + (uint32_t)k * 4) = win_registra(f->nome, f->metodi[k].nome, f->metodi[k].byte, fn);
        }
    }
    uint32_t o = G(win_alloca(16 + extra, 1));
    M32(o) = tabelle_metodi[i]; M32(o + 4) = 1; M32(o + 8) = (uint32_t)i; M32(o + 12) = 0x4f474757;
    return o;
}

void *win_dati_oggetto(uint32_t oggetto) { return P(oggetto + 16); }

const char *win_interfaccia_di(uint32_t oggetto)
{
    if (!win_mappato(oggetto, 16) || M32(oggetto + 12) != 0x4f474757 || M32(oggetto + 8) >= (uint32_t)win_n_interfacce) return NULL;
    return win_interfacce[M32(oggetto + 8)].nome;
}

/* --- chiamate a Windows --------------------------------------------------------------------- */
static void descrivi(char *out, size_t n, const win_importata *f, const uint32_t *a)
{
    int nargs = f->byte >= 0 ? f->byte / 4 : 4;
    size_t k = (size_t)snprintf(out, n, "%s%s%s(", f->dll, separatore(f), f->nome);
    for (int i = 0; i < nargs && k < n - 80; i++) {
        const char *s = win_stringa(a[i]);
        if (s) k += (size_t)snprintf(out + k, n - k, "%s\"%.60s\"", i ? ", " : "", s);
        else if (a[i] < 10) k += (size_t)snprintf(out + k, n - k, "%s%u", i ? ", " : "", a[i]);
        else k += (size_t)snprintf(out + k, n - k, "%s0x%x", i ? ", " : "", a[i]);
    }
    for (char *p = out; *p; p++) if (*p == '\n' || *p == '\r') *p = ' ';
    snprintf(out + k, n - k, f->byte < 0 ? ", ...)" : ")");
}

static void chiama(win_importata *f)
{
    uint32_t *a = P(ESP + 4), ritorno = M32(ESP), r = 0;
    char riga[600];
    n_chiamate++;
    f->chiamate++;
#ifdef __EMSCRIPTEN__
    /* nel browser: chi aspetta qualcosa (un suono che finisca, un tasto) lo fa chiamando Windows
     * in un ciclo; ogni tanto si controlla se è ora di restituire il controllo al browser */
    if (!(n_chiamate & 31)) os_web_respira();
#endif
    if (f->byte == -2)
        win_errore("%s %s: non si sa quanti argomenti ha (per una funzione va aggiunta a win32_argomenti.txt,\n"
                   "per un metodo di DirectX a interfacce_directx.py)", f->dll, f->nome);
    ultima_f = f; ultima_da = ritorno;
    /* gli argomenti per i messaggi d'errore: solo quelli che ha (copiarne sempre 32 pesava, a ogni chiamata) */
    memcpy(ultima_a, a, f->byte >= 0 && (size_t)f->byte < sizeof ultima_a ? (size_t)f->byte : sizeof ultima_a);
    int mostra = !win_opz.zitto && (!win_opz.mostra || f->chiamate <= (unsigned)win_opz.mostra);
    if (mostra) descrivi(riga, sizeof riga, f, a);      /* prima della chiamata: gli argomenti come sono ora */
    unsigned long prima = n_righe;
    if (f->fn) {
        profondita++;
        /* se la funzione scrive nel registro o chiama il programma, la riga va messa prima */
        r = f->fn(a);
        profondita--;
    }
    if (mostra) {
        const char *coda = (win_opz.mostra && f->chiamate == (unsigned)win_opz.mostra) ? "   (da qui in poi non la mostro più)" : "";
        win_log("%s%s = 0x%x   [da 0x%x]%s%s", prima != n_righe ? "^ " : "", riga, r, ritorno,
                f->fn ? "" : "   FINTA", coda);
    }
    ESP += 4 + (f->byte > 0 ? (uint32_t)f->byte : 0);
    EAX = r;
    if (win_opz.limite && n_chiamate >= win_opz.limite)
        win_errore("raggiunto il limite di %lu chiamate a Windows", win_opz.limite);
}

void win_chiama_importata(int n) { chiama(&win_importate[n]); }

/* Destinazione di una chiamata a indirizzo calcolato che il C tradotto non conosce. */
void x86_non_tradotta(uint32_t indirizzo)
{
    for (int k = 0; k < n_sostituite; k++)
        if (sostituite[k].ind == indirizzo) { sostituite[k].fn(); return; }
    uint32_t k = (indirizzo - FINTE) / 4;
    if (indirizzo >= FINTE && !(indirizzo & 3) && k < (uint32_t)(win_n_importate + n_extra)) {
        chiama(k < (uint32_t)win_n_importate ? &win_importate[k] : &extra[k - (uint32_t)win_n_importate]);
        return;
    }
    if (indirizzo >= win_base + 0x1000 && indirizzo < win_base + win_dim_immagine)
        win_errore("la funzione a 0x%x non è stata tradotta.\n"
                   "Se è raggiunta solo tramite un puntatore, aggiungere 0x%x al file degli ingressi\n"
                   "e tradurre di nuovo; se il traduttore non la sa rendere, va scritta a mano.", indirizzo, indirizzo);
    win_errore("chiamata all'indirizzo 0x%x, che non è codice del programma", indirizzo);
}

/* Con `costruisci --controlla-registri`: una funzione del programma è tornata con un registro da
 * conservare cambiato. Una riga nel registro per ogni caso (funzione, ritorno, registri), con i valori
 * della prima volta; un progetto può scriverne una sua versione. Alcune parti della libreria C del
 * programma lo fanno apposta (pezzi di funzione che il chiamante rimette a posto): vanno lette. */
/* Solo con --locali: una chiamata a destinazione calcolata ha lasciato lo stack x87 diverso da come il
 * traduttore aveva dedotto (vedi x86_a_c.py, "stack x87 statico"). */
void x86_x87_sbilanciato(uint32_t indirizzo)
{
    win_errore("stack x87 diverso dal previsto dopo la chiamata a 0x%x (cima %d): la traduzione con --locali ha dedotto male "
               "se la funzione chiamata rende un numero in virgola mobile", indirizzo, X.ftop);
}

WIN_DEBOLE(x86_registri_cambiati)
void x86_registri_cambiati(uint32_t ritorno, uint32_t funzione, uint32_t ebx, uint32_t esi, uint32_t edi, uint32_t ebp)
{
    static struct { uint32_t ritorno, funzione; unsigned quali; } visti[1024];
    static int n_visti;
    unsigned quali = (ebx != EBX) | (esi != ESI) << 1 | (edi != EDI) << 2 | (ebp != EBP) << 3;
    for (int k = 0; k < n_visti; k++)
        if (visti[k].ritorno == ritorno && visti[k].funzione == funzione && visti[k].quali == quali) return;
    if (n_visti == 1024) return;
    visti[n_visti].ritorno = ritorno; visti[n_visti].funzione = funzione; visti[n_visti++].quali = quali;
    win_log("REGISTRI: la funzione 0x%x (ritorno a 0x%x) ha cambiato%s%s%s%s: EBX %x->%x ESI %x->%x EDI %x->%x EBP %x->%x",
            funzione, ritorno, quali & 1 ? " EBX" : "", quali & 2 ? " ESI" : "", quali & 4 ? " EDI" : "", quali & 8 ? " EBP" : "",
            ebx, EBX, esi, ESI, edi, EDI, ebp, EBP);
}

/* La guardia di --controlla-registri (vedi x86rt.h): i quattro byte a x86_guardia non valgono più
 * x86_guardia_valore. Una riga nel registro (le prime 40), con le parole intorno; poi si va avanti con il
 * valore nuovo. Un progetto può scriverne una sua versione. */
uint32_t x86_guardia, x86_guardia_valore;
WIN_DEBOLE(x86_guardia_cambiata)
void x86_guardia_cambiata(uint32_t ritorno, uint32_t funzione, int dopo)
{
    static unsigned righe;
    uint32_t g = x86_guardia;
    if (righe++ < 40) {
        char chi[48];
        if (funzione) snprintf(chi, sizeof chi, "la funzione 0x%x", funzione);
        else snprintf(chi, sizeof chi, "una funzione di Windows");
        win_log("GUARDIA: 0x%x valeva %x e ora vale %x, %s %s (ritorno a 0x%x), ESP %x; intorno: %x %x [%x] %x %x",
                g, x86_guardia_valore, M32(g), dopo ? "dentro" : "prima di chiamare", chi, ritorno, ESP,
                M32(g - 8), M32(g - 4), M32(g), M32(g + 4), M32(g + 8));
    }
    x86_guardia_valore = M32(g);
}

void x86_eccezione(int n)
{
    win_errore("%s", n == 0 ? "divisione per zero" : n == 3 ? "int3 (punto d'arresto nel programma)" : "istruzione non valida o salto fuori tabella");
}

uint32_t win_chiama_guest(uint32_t indirizzo, int n, ...)
{
    uint32_t arg[16], esp = ESP;
    uint32_t ebx = EBX, ebp = EBP, esi = ESI, edi = EDI;
    va_list ap;
    va_start(ap, n);
    for (int k = 0; k < n && k < 16; k++) arg[k] = va_arg(ap, uint32_t);
    va_end(ap);
    for (int k = (n > 16 ? 16 : n) - 1; k >= 0; k--) PUSH32(arg[k]);
    PUSH32(RITORNO);
    x86_chiama(indirizzo);
    uint32_t r = EAX;
    ESP = esp; EBX = ebx; EBP = ebp; ESI = esi; EDI = edi;
    return r;
}

/* --- la macchina che il programma vede (debole: un progetto può cambiarla) -------------------- */
int win_mhz = 300;
int win_fps_mostra, win_fps_max, win_sincronia;      /* usati da winfinto_sdl.c */
double win_formato;
WIN_DEBOLE(win_formato_effettivo) double win_formato_effettivo(void) { return win_formato > 0 ? win_formato : 0; }
WIN_DEBOLE(win_gl_ritaglio) void win_gl_ritaglio(int x, int y, int l, int h) { (void)x; (void)y; (void)l; (void)h; }
WIN_DEBOLE(win_gl_ritaglio_sospeso) void win_gl_ritaglio_sospeso(int si) { (void)si; }
WIN_DEBOLE(win_gl_ritaglio_mouse_intero) void win_gl_ritaglio_mouse_intero(int si) { (void)si; }

/* "16:9", "1.6", "auto", "4:3" -> larghezza/altezza; -1 = auto; 0 se non si capisce */
static double leggi_formato(const char *v)
{
    double l, h;
    if (!strcmp(v, "auto")) return -1;
    if (sscanf(v, "%lf:%lf", &l, &h) == 2 && l > 0 && h > 0) return l / h;
    if (sscanf(v, "%lf", &l) == 1 && l > 0) return l;
    return 0;
}                      /* un Pentium II a 300 MHz, come nel 1998 */

/* L'orologio che vede il programma: quello del sistema meno il tempo passato nel menu durante il
 * gioco (win_pausa_us), così cronometri e animazioni ripartono da dove erano.
 *
 * --fps-finti N (per le prove): finché arrivano immagini 3D l'orologio non segue più quello del
 * sistema ma avanza di 1/N di secondo a ogni immagine (win_immagine_3d), qualunque sia la velocità
 * vera. Il programma crede di girare a N immagini al secondo esatte: si misura come si comporta a
 * 400 fps anche su una macchina che ne fa 30, e due prove uguali danno lo stesso risultato. Senza
 * immagini 3D da mezzo secondo (menu, caricamenti) l'orologio torna a seguire quello del sistema. */
uint64_t win_pausa_us;
int win_fps_finti;
void (*win_orologio_avanza)(uint64_t us);        /* orologio finto: chi deve andare avanti con lui (il suono) */
static uint64_t orologio_inizio, orologio_prima, orologio_passato, orologio_immagine, orologio_resto;

static uint64_t orologio_del_sistema(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint64_t)t.tv_sec * 1000000u + (uint64_t)(t.tv_nsec / 1000);
}

uint64_t win_orologio_us(void)
{
    /* WINFINTO_OROLOGIO=finto (per confrontare due costruzioni dello stesso programma): l'orologio non guarda mai
     * quello vero; avanza di 20 microsecondi a ogni lettura e, con --fps-finti, di un passo a ogni immagine 3D. */
    static int finto = -1;
    if (finto < 0) { const char *e = getenv("WINFINTO_OROLOGIO"); finto = e && !strcmp(e, "finto"); }
    if (finto) {
        orologio_passato += 20;
        if (win_orologio_avanza) win_orologio_avanza(orologio_passato);
        return 1000000u + orologio_passato - win_pausa_us;
    }
    uint64_t ora = orologio_del_sistema();
    if (!orologio_inizio) orologio_inizio = orologio_prima = ora;
    int a_passi = win_fps_finti > 0 && orologio_immagine && ora - orologio_immagine < 500000u;
    if (!a_passi) orologio_passato += ora - orologio_prima;
    orologio_prima = ora;
    return orologio_inizio + orologio_passato - win_pausa_us;
}

/* Un'immagine 3D è finita (la chiama lo strato che la mostra): con --fps-finti l'orologio fa un passo. */
void win_immagine_3d(void)
{
    if (win_fps_finti <= 0) return;
    (void)win_orologio_us();                      /* il tempo passato fuori dal 3D resta quello vero */
    orologio_resto += 1000000u;
    orologio_passato += orologio_resto / (uint64_t)win_fps_finti;
    orologio_resto %= (uint64_t)win_fps_finti;
    orologio_immagine = orologio_del_sistema();
}

WIN_DEBOLE(x86_rdtsc) uint64_t x86_rdtsc(void)
{
    return win_orologio_us() * (uint64_t)win_mhz;
}

WIN_DEBOLE(x86_cpuid) void x86_cpuid(void)
{
    switch (EAX) {
    case 0: EAX = 2; EBX = 0x756e6547; EDX = 0x49656e69; ECX = 0x6c65746e; break;    /* GenuineIntel */
    case 1: EAX = 0x00000633; EBX = 0; ECX = 0; EDX = 0x0080f9ff; break;             /* Pentium II, con MMX */
    default: EAX = EBX = ECX = EDX = 0; break;
    }
}

WIN_DEBOLE(x86_in) uint32_t x86_in(uint16_t porta, int byte)
{
    win_log("lettura dalla porta 0x%x (%d byte): rispondo 0", porta, byte);
    return 0;
}

WIN_DEBOLE(x86_out) void x86_out(uint16_t porta, uint32_t valore, int byte)
{
    win_log("scrittura sulla porta 0x%x (%d byte): 0x%x, ignorata", porta, byte, valore);
}

/* --- caricamento ---------------------------------------------------------------------------- */
static uint16_t l16(const uint8_t *p) { uint16_t v; memcpy(&v, p, 2); return v; }

int win_carica(void)
{
    FILE *f = fopen(win_opz.programma, "rb");
    if (!f) { errore_avvio("non riesco ad aprire %s: %s", win_opz.programma, strerror(errno)); return -1; }
    fseek(f, 0, SEEK_END);
    long dim = ftell(f);
    rewind(f);
    uint8_t *d = malloc((size_t)dim + 16);
    if (!d || fread(d, 1, (size_t)dim, f) != (size_t)dim) { errore_avvio("lettura di %s non riuscita", win_opz.programma); return -1; }
    fclose(f);
    uint32_t pe = dim > 0x40 ? l32(d + 0x3c) : 0;
    if (dim < 0x200 || d[0] != 'M' || d[1] != 'Z' || pe + 0xf8 > (uint32_t)dim || memcmp(d + pe, "PE\0\0", 4)
        || l16(d + pe + 4) != 0x14c || l16(d + pe + 24) != 0x10b) {
        errore_avvio("%s non è un eseguibile Windows a 32 bit (PE per Intel 386).", win_opz.programma);
        return -1;
    }
    int nsez = l16(d + pe + 6);
    uint32_t opz = pe + 24, sez = opz + l16(d + pe + 20);
    win_base = l32(d + opz + 28);
    win_ingresso = win_base + l32(d + opz + 16);
    win_dim_immagine = (l32(d + opz + 56) + 0xfff) & ~0xfffu;
    uint32_t testate = l32(d + opz + 60);

    mappa(win_base, win_dim_immagine, "l'eseguibile");
    aggiungi_zona(win_base, win_dim_immagine);
    memcpy(P(win_base), d, testate < (uint32_t)dim ? testate : (uint32_t)dim);
    for (int k = 0; k < nsez; k++) {
        const uint8_t *s = d + sez + k * 40;
        uint32_t in_memoria = l32(s + 8), ind = l32(s + 12), su_file = l32(s + 16), pos = l32(s + 20);
        if (su_file > in_memoria && in_memoria) su_file = in_memoria;
        if (pos + su_file > (uint32_t)dim || ind + su_file > win_dim_immagine) continue;
        memcpy(P(win_base + ind), d + pos, su_file);
    }
    /* Funzioni importate: ogni casella riceve l'indirizzo finto della funzione. */
    uint32_t imp = l32(d + opz + 104);
    for (uint32_t t = win_base + imp; imp && M32(t + 12); t += 20) {
        const char *dll = S(win_base + M32(t + 12));
        uint32_t nomi = M32(t) ? M32(t) : M32(t + 16), caselle = M32(t + 16);
        for (uint32_t i = 0; M32(win_base + nomi + i * 4); i++) {
            uint32_t v = M32(win_base + nomi + i * 4);
            int trovata = -1;
            for (int k = 0; k < win_n_importate && trovata < 0; k++) {
                win_importata *w = &win_importate[k];
                if (!stessa_dll(w->dll, dll)) continue;
                if (v & 0x80000000u) { if (w->ordinale == (int)(v & 0xffff)) trovata = k; }
                else if (!w->ordinale && !strcmp(w->nome, S(win_base + v + 2))) trovata = k;
            }
            if (trovata < 0) {
                errore_avvio("il file delle importate non corrisponde a questo eseguibile "
                             "(manca una funzione di %s): rifarlo con winfinto.py genera.", dll);
                return -1;
            }
            M32(win_base + caselle + i * 4) = FINTE + (uint32_t)trovata * 4;
        }
    }
    free(d);

    /* Stack, blocco del thread (FS), x87 come lo lascia Windows. */
    mappa(STACK, STACK_DIM, "lo stack");
    aggiungi_zona(STACK, STACK_DIM);
    mappa(ARENA, ARENA_DIM, "la memoria dinamica");
    memset(&X, 0, sizeof X);
    ESP = STACK + STACK_DIM - 0x100;
    uint32_t tib = G(win_alloca(0x1000, 1)), peb = G(win_alloca(0x1000, 1));
    X.fs = tib;
    M32(tib) = 0xffffffffu;                 /* catena dei gestori di eccezioni: vuota */
    M32(tib + 4) = STACK + STACK_DIM;
    M32(tib + 8) = STACK;
    M32(tib + 0x18) = tib;
    M32(tib + 0x20) = 0x1000;               /* numero del processo */
    M32(tib + 0x24) = 0x1004;               /* numero del thread */
    M32(tib + 0x30) = peb;
    M32(peb + 8) = win_base;
    /* Librerie a richiesta: ogni funzione col suo nome e con quello decorato (_nome@byte). */
    for (int k = 0; k < win_n_a_richiesta; k++) {
        const win_importata *w = &win_a_richiesta[k];
        char decorato[160];
        snprintf(decorato, sizeof decorato, "_%s@%d", w->nome, w->byte);
        win_registra(w->dll, w->nome, w->byte, w->fn);
        win_registra(w->dll, win_copia_stringa(decorato), w->byte, w->fn);
    }
    x86_finit();
    x86_fldcw(0x027f);                      /* Windows parte con la precisione a 53 bit */
    return 0;
}

void win_avvia(void)
{
    win_log("Avvio di %s: base 0x%x, ingresso 0x%x", win_nome_programma, win_base, win_ingresso);
    PUSH32(RITORNO);
    x86_chiama(win_ingresso);
    win_log("Il programma è ritornato dall'ingresso con EAX = 0x%x", EAX);
    win_fine((int)EAX);
}

/* --- programma principale (debole: un progetto può scrivere il suo) --------------------------- */
WIN_DEBOLE(win_progetto_inizio) void win_progetto_inizio(void) { }
WIN_DEBOLE(win_strato_inizio) void win_strato_inizio(void) { }

static void uso(const char *nome)
{
    fprintf(stderr,
        "Uso: %s [opzioni] PROGRAMMA.EXE [argomenti per il programma]\n"
        "     %s [opzioni]     (con i dati importati: vedi --dati)\n"
        "Avvia il programma Windows tradotto in C dentro un Windows finto e registra ogni chiamata.\n\n"
        "Dati importati (se il progetto li descrive con win_importa):\n"
        "  --dati DIR        cartella dei dati importati (se manca il programma: ~/.local/share/NOME);\n"
        "                    il programma, il CD, le scritture, la musica e le impostazioni vengono da li'\n"
        "  --importa SORGENTE  importa i dati da una cartella, un CD montato, un'immagine (.iso .bin .cue) o uno .zip ed esce\n"
        "  --prepara         con --importa (o da sola, se i dati ci sono già): per un launcher, senza finestra,\n"
        "                    con righe \"progress 0.4 Testo\" e \"wrong-input game Motivo\" sull'uscita; poi esce\n"
        "  --senza-menu      con i dati importati si parte senza il menu iniziale\n"
        "  --codice FILE     (programmi fatti con winfinto.py costruisci --codice-separato) la libreria con il codice\n"
        "                    tradotto; se manca: WINFINTO_CODICE, poi DATI/codice/tradotto.so (.dll su Windows)\n\n"
        "  --cartella DIR    cartella del gioco (se manca: quella dell'eseguibile)\n"
        "  --scritture DIR   dove mettere i file che il programma scrive (se manca: non può scrivere)\n"
        "  --cd DIR[=NOME]   collega DIR come unità CD D: (NOME = nome del volume)\n"
        "  --fotogrammi DIR  salva in DIR le immagini che il programma manda allo schermo (file .ppm)\n"
        "  --registro FILE   scrive il registro delle chiamate in FILE invece che sullo schermo\n"
        "  --mostra N        mostra ogni funzione al massimo N volte (20; 0 = sempre)\n"
        "  --limite N        si ferma dopo N chiamate a Windows\n"
        "  --secondi S       si ferma dopo S secondi\n"
        "  --mhz N           velocita' del processore che il programma vede (300)\n"
        "  --fps-finti N     per le prove: in 3D l'orologio del programma avanza di 1/N di secondo a ogni\n"
        "                    immagine, qualunque sia la velocita' vera (il programma crede di fare N fps)\n"
        "  --zitto           solo il riepilogo finale\n"
        "  --impostazioni FILE  legge (e con --menu scrive) le impostazioni da FILE: \"chiave = valore\"\n"
        "  --menu            menu delle impostazioni prima di partire (con SDL)\n"
        "  --schermo-intero  parte a schermo intero\n"
        "  --finestra LxA    misura della finestra (per esempio 640x480), qualunque sia lo schermo del programma\n"
        "  --cd-audio PERCORSO  musica del CD: cartella con un WAV per traccia (02.wav...) o file .cue\n"
        "  --cd-volume N     volume della musica del CD, in percento (100)\n"
        "  --suono-volume N  volume degli altri suoni del programma, in percento (100)\n"
        "Finestra (con SDL, winfinto_sdl.c):\n"
        "  --mostra-fps      contatore delle immagini al secondo in alto a sinistra (in 3D)\n"
        "  --fps-max N       al massimo N immagini al secondo in 3D\n"
        "  --sincronia       aspetta la sincronia verticale dello schermo (niente strappi)\n"
        "  --formato F       forma della finestra: auto (quella dello schermo), 16:9, 21:9, 4:3...\n"
        "  --antialias N     antialias con N campioni per pixel (2, 4, 8)\n"
        "  --anisotropico N  filtro anisotropico delle texture 3D (2, 4, 8, 16)\n"
        "  --mipmap          mipmap per le texture 3D (meno sfarfallio in lontananza)\n"
        "  --filtro-2d F     immagini 2D ingrandite: pixel, nitido (pixel interi, bordi sfumati), morbido\n"
        "  --gamma G         gamma dell'immagine 3D, da 0.5 a 3 (1 = niente; le schede 3dfx usavano 1.3)\n"
        "Joystick (con SDL, winfinto_sdl.c):\n"
        "  --pad-zona-morta N        zona morta delle levette, in percento (15)\n"
        "  --pad-acceleratore CHI    chi muove l'asse Y del pad (su = acceleratore, giu' = freno): grilletti\n"
        "                            (predefinito: destro su, sinistro giu'; la levetta in su e giu' non fa niente),\n"
        "                            levetta, insieme\n"
        "  --niente-pad              nessun joystick, anche se ce n'e' uno collegato\n"
        "  --pad-finto COPIONE       pad finto per le prove, es. \"5:a;8:rt,lx=-0.5;12:\" (vedi README)\n"
        "  --volante-finto COPIONE   lo stesso per un volante, es. \"5:gas;8:gas,sterzo=-0.5;12:p1\"\n", nome, nome);
}

int win_schermo_intero;
int win_finestra_l, win_finestra_h;
int win_antialias, win_anisotropico, win_mipmap, win_filtro_2d = WIN_FILTRO_PIXEL;
double win_gamma = 1.0;
static int con_menu, senza_menu, prepara;
#ifdef X86_CPU_ESTERNA
static const char *libreria_scelta;            /* --codice FILE (modo libreria) */
#endif
static const char *percorso_impostazioni, *da_importare;
const char *win_dati;                         /* --dati: cartella dei dati importati, o NULL */

static int si_no(const char *v) { return !v || !strcmp(v, "si") || !strcmp(v, "sì") || !strcmp(v, "1") || !strcmp(v, "yes") || !strcmp(v, "on"); }
static int numero(const char *v, int minimo, int massimo, int *dove)
{
    char *fine;
    long n = v ? strtol(v, &fine, 0) : 0;
    if (!v || *fine || n < minimo || n > massimo) return 2;
    *dove = (int)n;
    return 0;
}

int win_applica_opzione(const char *o, const char *v, int da_file)
{
    /* opzioni che possono stare anche nel file delle impostazioni */
    if (!strcmp(o, "formato")) {
        double f = v && !strcmp(v, "gioco") ? 0 : v ? leggi_formato(v) : -2;
        if (f == -2 || (f == 0 && strcmp(v, "gioco"))) return 2;
        win_formato = f;
        return 0;
    }
    if (!strcmp(o, "schermo-intero")) { win_schermo_intero = si_no(v); return 0; }
    if (!strcmp(o, "finestra")) {               /* LxA: la finestra ha questa misura qualunque sia lo schermo del programma */
        int l = 0, h = 0;
        if (v && !strcmp(v, "auto")) { win_finestra_l = win_finestra_h = 0; return 0; }
        if (!v || sscanf(v, "%dx%d", &l, &h) != 2 || l < 160 || h < 120 || l > 8192 || h > 8192) return 2;
        win_finestra_l = l; win_finestra_h = h;
        return 0;
    }
    if (!strcmp(o, "sincronia")) { win_sincronia = si_no(v); return 0; }
    if (!strcmp(o, "mostra-fps")) { win_fps_mostra = si_no(v); return 0; }
    if (!strcmp(o, "niente-pad")) { win_pad_spento = si_no(v); return 0; }
    if (!strcmp(o, "pad-acceleratore")) {
        if (!strcmp(v, "grilletti")) win_pad_acceleratore = 0;
        else if (!strcmp(v, "levetta")) win_pad_acceleratore = 1;
        else if (!strcmp(v, "insieme")) win_pad_acceleratore = 2;
        else return 2;
        return 0;
    }
    /* il nome di prima (resta nei file di impostazioni già scritti): "si" voleva dire solo la levetta */
    if (!strcmp(o, "pad-grilletti-a-parte")) { if (si_no(v)) win_pad_acceleratore = 1; return 0; }
    if (!strcmp(o, "fps-max")) return numero(v, 0, 1000, &win_fps_max);
    if (!strcmp(o, "fps-finti")) return numero(v, 0, 100000, &win_fps_finti);
    if (!strcmp(o, "antialias")) return numero(v, 0, 16, &win_antialias);
    if (!strcmp(o, "anisotropico")) return numero(v, 0, 16, &win_anisotropico);
    if (!strcmp(o, "mipmap")) { win_mipmap = si_no(v); return 0; }
    if (!strcmp(o, "gamma")) {
        char *fine;
        double g = v ? strtod(v, &fine) : 0;
        if (!v || !*v || *fine || !(g >= 0.5 && g <= 3.0)) return 2;
        win_gamma = g;
        return 0;
    }
    if (!strcmp(o, "filtro-2d")) {
        if (!v) return 2;
        if (!strcmp(v, "pixel")) win_filtro_2d = WIN_FILTRO_PIXEL;
        else if (!strcmp(v, "nitido")) win_filtro_2d = WIN_FILTRO_NITIDO;
        else if (!strcmp(v, "morbido")) win_filtro_2d = WIN_FILTRO_MORBIDO;
        else return 2;
        return 0;
    }
    if (!strcmp(o, "cd-volume")) return numero(v, 0, 400, &win_cd_volume);
    if (!strcmp(o, "suono-volume")) return numero(v, 0, 400, &win_suono_volume);
    if (!strcmp(o, "pad-zona-morta")) return numero(v, 0, 100, &win_pad_zona_morta);
    if (!strcmp(o, "mhz")) { int r = numero(v, 1, 100000, &win_mhz); return r; }
    if (!strcmp(o, "cd-audio")) { if (!v) return 2; win_cd_audio = strdup(v); return 0; }
    if (da_file) return 1;
    /* solo sulla riga di comando */
    if (!strcmp(o, "zitto")) { win_opz.zitto = 1; return 0; }
    if (!strcmp(o, "menu")) { con_menu = 1; return 0; }
    if (!strcmp(o, "prepara")) { prepara = 1; return 0; }
    if (!strcmp(o, "senza-menu")) { senza_menu = 1; return 0; }
    if (!v) return 2;
    if (!strcmp(o, "dati")) { win_dati = v; return 0; }
#ifdef X86_CPU_ESTERNA
    if (!strcmp(o, "codice")) { libreria_scelta = v; return 0; }
#endif
    if (!strcmp(o, "importa")) { da_importare = v; return 0; }
    if (!strcmp(o, "cartella")) win_opz.cartella = v;
    else if (!strcmp(o, "scritture")) win_opz.scritture = v;
    else if (!strcmp(o, "registro")) win_opz.registro = v;
    else if (!strcmp(o, "cd")) win_opz.cd = v;
    else if (!strcmp(o, "fotogrammi")) win_opz.fotogrammi = v;
    else if (!strcmp(o, "mostra")) win_opz.mostra = atoi(v);
    else if (!strcmp(o, "limite")) win_opz.limite = strtoul(v, NULL, 0);
    else if (!strcmp(o, "secondi")) win_opz.secondi = atoi(v);
    else if (!strcmp(o, "pad-finto")) win_pad_finto = v;
    else if (!strcmp(o, "volante-finto")) win_volante_finto = v;
    else if (!strcmp(o, "impostazioni")) percorso_impostazioni = v;
    else return 1;
    return 0;
}

/* Le opzioni senza valore (le altre prendono l'argomento che segue). */
static int senza_valore(const char *o)
{
    static const char *nomi[] = { "zitto", "menu", "prepara", "senza-menu", "schermo-intero", "sincronia", "mostra-fps", "niente-pad", "pad-grilletti-a-parte", "mipmap" };
    for (unsigned k = 0; k < sizeof nomi / sizeof nomi[0]; k++) if (!strcmp(o, nomi[k])) return 1;
    return 0;
}

/* Sotto RecompLauncher il registro sta in DATI/logs/game.log (il launcher mostra il .log più recente
 * quando il gioco cade); i due di prima restano come game-1.log e game-2.log. */
static void registro_del_launcher(const char *dati, char *out, size_t n)
{
    char uno[1200], due[1200];
    snprintf(out, n, "%s/logs", dati);
    mkdir(out, 0777);
    snprintf(out, n, "%s/logs/game.log", dati);
    snprintf(uno, sizeof uno, "%s/logs/game-1.log", dati);
    snprintf(due, sizeof due, "%s/logs/game-2.log", dati);
    remove(due);
    rename(uno, due);
    rename(out, uno);
}

#ifndef _WIN32
__attribute__((weak))            /* su Windows il main non può essere debole (lo cerca il CRT) */
#endif
#ifdef X86_CPU_ESTERNA
/* Modo libreria (winfinto.py costruisci --codice-separato): il codice tradotto non è in questo programma ma in
 * una libreria fatta a parte (winfinto.py codice, di solito sul computer di chi gioca, dalla sua copia
 * del gioco). Si cerca in --codice FILE, poi in WINFINTO_CODICE, poi in DATI/codice/. */
const char *x86_libreria_programma(void *collega);      /* dal ponte generato (x86_a_c.py) */
extern const char *x86_libreria_impronta;
#ifdef _WIN32
#define NOME_LIBRERIA "tradotto.dll"
#else
#define NOME_LIBRERIA "tradotto.so"
#endif
#ifndef _WIN32
#include <dlfcn.h>
#include <sys/wait.h>
void *os_libreria_apri(const char *percorso, char *errore, size_t n)
{
    void *l = dlopen(percorso, RTLD_NOW | RTLD_LOCAL);
    if (!l) snprintf(errore, n, "%s", dlerror());
    return l;
}
void *os_libreria_simbolo(void *l, const char *nome) { return dlsym(l, nome); }
int os_percorso_programma(char *out, size_t n)
{
    ssize_t k = readlink("/proc/self/exe", out, n - 1);
    if (k <= 0) return -1;
    out[k] = 0;
    return 0;
}
/* Avvia un programma (argv, NULL alla fine) e ne dà l'uscita da leggere riga per riga. */
FILE *os_comando(const char *const *argv)
{
    char c[8192];
    size_t l = 0;
    for (int i = 0; argv[i]; i++) {
        if (l + 4 >= sizeof c) return NULL;
        if (i) c[l++] = ' ';
        c[l++] = '\'';
        for (const char *t = argv[i]; *t; t++) {
            if (l + 8 >= sizeof c) return NULL;
            if (*t == '\'') { memcpy(c + l, "'\\''", 4); l += 4; } else c[l++] = *t;
        }
        c[l++] = '\'';
    }
    snprintf(c + l, sizeof c - l, " 2>&1");
    return popen(c, "r");
}
int os_comando_fine(FILE *f) { int r = pclose(f); return r == -1 ? -1 : WIFEXITED(r) ? WEXITSTATUS(r) : -1; }
#define EST_PROGRAMMA ""
#else
int os_percorso_programma(char *out, size_t n);
FILE *os_comando(const char *const *argv);
int os_comando_fine(FILE *f);
#define EST_PROGRAMMA ".exe"
#endif

/* La preparazione del codice: il programma "prepara" (prepara.py di retro-tools, di solito impacchettato
 * con il suo compilatore) nella cartella prepara/ accanto a questo programma, o dove dice WINFINTO_PREPARA.
 * Traduce l'eseguibile importato e compila DATI/codice/tradotto.so|dll; se c'è già, della stessa traduzione,
 * non fa niente. f riceve l'avanzamento (da 0 a 1). Rende 0 se il codice è pronto, 2 se la copia del gioco
 * non va, 1 per gli altri errori; il motivo in msg. */
static int win_prepara_codice(const char *dati, int (*f)(const char *cosa, double frazione, void *u), void *u,
                              char *msg, size_t n)
{
    char p[1200], segno[100] = "";
    msg[0] = 0;
    snprintf(p, sizeof p, "%s/codice/impronta.txt", dati);
    FILE *fi = fopen(p, "r");
    if (fi) { if (!fgets(segno, sizeof segno, fi)) segno[0] = 0; fclose(fi); }
    segno[strcspn(segno, "\r\n")] = 0;
    snprintf(p, sizeof p, "%s/codice/" NOME_LIBRERIA, dati);
    struct stat st;
    if (!strcmp(segno, x86_libreria_impronta) && !stat(p, &st)) { f("Game code ready", 1, u); return 0; }
    static char strumento[1200];
    if (getenv("WINFINTO_PREPARA")) snprintf(strumento, sizeof strumento, "%s", getenv("WINFINTO_PREPARA"));
    else {
        char qui[1100];
        if (os_percorso_programma(qui, sizeof qui)) { snprintf(msg, n, "cannot find where this program is"); return 1; }
        for (char *c = qui; *c; c++) if (*c == '\\') *c = '/';
        char *barra = strrchr(qui, '/');
        if (barra) *barra = 0;
        snprintf(strumento, sizeof strumento, "%s/prepara/prepara" EST_PROGRAMMA, qui);
    }
    if (stat(strumento, &st)) { snprintf(msg, n, "the preparation program is missing (%s)", strumento); return 1; }
    char eseguibile[1100];
    win_eseguibile_importato(dati, eseguibile, sizeof eseguibile);
    const char *argv[] = { strumento, "--dati", dati, "--eseguibile", eseguibile, NULL };
    win_log("Preparazione del codice: %s", strumento);
    f("Preparing the game code", 0, u);
    FILE *c = os_comando(argv);
    if (!c) { snprintf(msg, n, "cannot start %s", strumento); return 1; }
    char riga[1024];
    int sbagliata = 0;
    while (fgets(riga, sizeof riga, c)) {
        riga[strcspn(riga, "\r\n")] = 0;
        double fr;
        int k = 0;
        if (sscanf(riga, "progress %lf %n", &fr, &k) == 1) { f(riga + k, fr, u); continue; }
        if (!strncmp(riga, "wrong-input game ", 17)) { sbagliata = 1; snprintf(msg, n, "%s", riga + 17); continue; }
        if (riga[0]) { snprintf(msg, n, "%s", riga); win_log("Preparazione: %s", riga); }
    }
    int r = os_comando_fine(c);
    win_log("Preparazione del codice: uscita %d%s%s", r, msg[0] ? ", " : "", msg);
    if (r == 0) return 0;
    return sbagliata || r == 2 ? 2 : 1;
}

static int avanzamento_launcher(const char *cosa, double frazione, void *u)
{
    (void)u;
    printf("progress %.2f %s\n", win_prepara_fino + (1 - win_prepara_fino) * frazione, cosa);
    fflush(stdout);
    return 0;
}

static int avanzamento_pagina(const char *cosa, double frazione, void *u)
{
    (void)u;
    return win_pagina_attesa("Preparing the game", cosa, frazione);
}

/* Esce con il codice 10 se la libreria non c'è, 11 se non va con questo programma (da rifare). */
static void win_carica_libreria(void)
{
    static char percorso[1200];
    char errore[512] = "";
    if (libreria_scelta) snprintf(percorso, sizeof percorso, "%s", libreria_scelta);
    else if (getenv("WINFINTO_CODICE")) snprintf(percorso, sizeof percorso, "%s", getenv("WINFINTO_CODICE"));
    else if (win_dati) {
        snprintf(percorso, sizeof percorso, "%s/codice/" NOME_LIBRERIA, win_dati);
        /* senza launcher: se manca, o è di un'altra traduzione, si prepara adesso (con la pagina di attesa) */
        if (win_dati_presenti(win_dati)) {
            char msg[700];
            int r = win_prepara_codice(win_dati, avanzamento_pagina, NULL, msg, sizeof msg);
            if (r) { errore_avvio("the game code could not be prepared: %s", msg); exit(r == 2 ? 12 : 11); }
        }
    }
    else { errore_avvio("manca il codice del gioco (la libreria " NOME_LIBRERIA "): indicarla con --codice FILE."); exit(10); }
    struct stat st;
    if (stat(percorso, &st)) {
        errore_avvio("manca il codice del gioco: %s non c'è. Va preparato dalla tua copia del gioco "
                     "(con il programma di preparazione, o dalla pagina del gioco nel launcher).", percorso);
        exit(10);
    }
    void *l = os_libreria_apri(percorso, errore, sizeof errore);
    if (!l) { errore_avvio("non riesco ad aprire %s: %s. Va preparato di nuovo.", percorso, errore); exit(11); }
    const char *e = x86_libreria_programma(os_libreria_simbolo(l, "x86_libreria_collega"));
    if (e) { errore_avvio("%s: %s. Va preparato di nuovo.", percorso, e); exit(11); }
    win_log("Codice del gioco: %s (impronta %s)", percorso, x86_libreria_impronta);
#ifdef X86_MEM_SPOSTATA
    x86_libreria_base(x86_mem_base);
#endif
}
#endif

int main(int argc, char **argv)
{
#ifdef _WIN32
    _fmode = _O_BINARY;
#endif
    int k = 1, programma_dato = 0;
    /* "--importa=PERCORSO" vale come "--importa PERCORSO" (un launcher può togliere un argomento intero) */
    static char *spezzati[256];
    int n_spezzati = 0, finite = 0;
    for (int i = 0; i < argc && n_spezzati < 253; i++) {
        char *uguale = i && !finite && !strncmp(argv[i], "--", 2) ? strchr(argv[i], '=') : NULL;
        if (i && !finite && argv[i][0] != '-') finite = 1;
        if (uguale) {
            char *nome = strdup(argv[i]);
            nome[uguale - argv[i]] = 0;
            spezzati[n_spezzati++] = nome;
            spezzati[n_spezzati++] = uguale + 1;
        } else {
            spezzati[n_spezzati++] = argv[i];
            if (i && !finite && !strncmp(argv[i], "--", 2) && !senza_valore(argv[i] + 2) && i + 1 < argc) spezzati[n_spezzati++] = argv[++i];
        }
    }
    argc = n_spezzati;
    argv = spezzati;
#ifdef _WIN32
    /* I percorsi di Windows arrivano con le barre rovesciate; qui dentro si usano solo quelle dritte. */
    for (int i = 1; i + 1 < argc; i++)
        if (!strcmp(argv[i], "--dati") || !strcmp(argv[i], "--importa")) {
            argv[i + 1] = strdup(argv[i + 1]);
            for (char *c = argv[i + 1]; *c; c++) if (*c == '\\') *c = '/';
        }
#endif
    /* prima il file delle impostazioni (se c'è), poi le voci, poi la riga di comando che vale di più */
    for (int i = 1; i < argc; i++) {
        if (argv[i][0] != '-') { programma_dato = 1; break; }
        if (!strcmp(argv[i], "--impostazioni") && i + 1 < argc) percorso_impostazioni = argv[i + 1];
        else if (!strcmp(argv[i], "--dati") && i + 1 < argc) win_dati = argv[i + 1];
        else if (!strcmp(argv[i], "-h") || !strcmp(argv[i], "--help")) { uso(argv[0]); return 0; }
        if (strncmp(argv[i], "--", 2) || !senza_valore(argv[i] + 2)) i++;
    }
    win_voci_di_base();
    win_progetto_impostazioni();
    /* Senza programma, se il progetto sa importare i suoi dati: la cartella dei dati */
    if (!programma_dato && !win_dati && win_importa.eseguibile) win_dati = win_cartella_dati();
    static char dati_impostazioni[1100];
    if (win_dati) {
        char tmp[1100];
        snprintf(tmp, sizeof tmp, "%s", win_dati);
        for (char *c = tmp + 1; *c; c++) if (*c == '/') { *c = 0; mkdir(tmp, 0777); *c = '/'; }
        mkdir(tmp, 0777);
        if (!percorso_impostazioni) {     /* se non c'è ancora, lo scriverà il menu */
            snprintf(dati_impostazioni, sizeof dati_impostazioni, "%s/impostazioni.txt", win_dati);
            percorso_impostazioni = dati_impostazioni;
        }
    }
    /* anche un file che non c'è ancora va "letto": così il salvataggio sa dove scrivere */
    if (percorso_impostazioni && win_leggi_impostazioni(percorso_impostazioni))
        fprintf(stderr, "Attenzione: non riesco a leggere %s: %s\n", percorso_impostazioni, strerror(errno));
    for (; k < argc && argv[k][0] == '-'; k++) {
        const char *o = argv[k], *v = k + 1 < argc ? argv[k + 1] : NULL;
        if (strncmp(o, "--", 2)) { fprintf(stderr, "Opzione sconosciuta: %s\n\n", o); uso(argv[0]); return 1; }
        o += 2;
        if (senza_valore(o)) v = NULL;
        else if (!v) { uso(argv[0]); return 1; }
        else k++;
        /* un'opzione che è anche un'impostazione vince sul file (e il menu la mostra) */
        int r = win_applica_opzione(o, v, 1);
        if (r == 0) { win_imposta(o, v ? v : "si"); continue; }
        if (r == 1) r = win_applica_opzione(o, v, 0);
        if (r == 1) { fprintf(stderr, "Opzione sconosciuta: --%s\n\n", o); uso(argv[0]); return 1; }
        if (r == 2) {
            if (!strcmp(o, "formato")) fprintf(stderr, "Formato non valido: %s (esempi: auto, 16:9, 1.6)\n", v);
            else fprintf(stderr, "Valore non valido per --%s: %s\n", o, v ? v : "");
            return 1;
        }
    }
    win_applica_impostazioni();
    const char *launcher = getenv("RECOMPLAUNCHER"), *modo = getenv("RECOMPLAUNCHER_MODE");
    if (launcher && modo && !strcmp(modo, "bigpicture")) win_schermo_intero = 1;
    if (prepara) {
        if (!win_importa.eseguibile) { fprintf(stderr, "Questo programma non descrive i suoi dati da importare (win_importa).\n"); return 1; }
#ifdef X86_CPU_ESTERNA
        /* modo libreria: dopo i dati, il codice del gioco (righe "progress" da win_prepara_fino a 1) */
        const char *d = win_dati ? win_dati : win_cartella_dati();
        static char reg[1100];          /* il registro della preparazione: DATI/logs/preparazione.txt */
        snprintf(reg, sizeof reg, "%s/logs", d);
        mkdir(d, 0777);
        mkdir(reg, 0777);
        snprintf(reg, sizeof reg, "%s/logs/preparazione.txt", d);
        registro = fopen(reg, "w");
        win_prepara_fino = 0.2;
        int r = win_prepara(da_importare, d);
        if (r) return r;
        char msg[700];
        r = win_prepara_codice(d, avanzamento_launcher, NULL, msg, sizeof msg);
        if (r == 2) printf("wrong-input game %s\n", msg);
        else if (r) printf("%s\n", msg);
        fflush(stdout);
        return r;
#else
        return win_prepara(da_importare, win_dati ? win_dati : win_cartella_dati());
#endif
    }
    if (da_importare) {
        if (!win_importa.eseguibile) { fprintf(stderr, "Questo programma non descrive i suoi dati da importare (win_importa).\n"); return 1; }
        return win_importa_riga_di_comando(da_importare, win_dati ? win_dati : win_cartella_dati());
    }
    static char argomenti[1024], cartella[1024], programma[1200], percorso[3][1100];
    if (k < argc) win_opz.programma = argv[k++];
    else if (win_dati && win_importa.eseguibile) {
        win_eseguibile_importato(win_dati, programma, sizeof programma);
        win_opz.programma = programma;
        if (!senza_menu && win_menu_iniziale) con_menu = 1;
        snprintf(percorso[0], sizeof percorso[0], "%s/scritture", win_dati);
        snprintf(percorso[1], sizeof percorso[1], "%s/cd", win_dati);
        snprintf(percorso[2], sizeof percorso[2], "%s/registro.txt", win_dati);
        if (!win_opz.scritture) win_opz.scritture = percorso[0];
        if (!win_opz.cd) win_opz.cd = percorso[1];
        if (!win_opz.registro) {
            if (launcher) registro_del_launcher(win_dati, percorso[2], sizeof percorso[2]);
            win_opz.registro = percorso[2];
        }
    } else { uso(argv[0]); return 1; }
    for (; k < argc; k++) {
        size_t l = strlen(argomenti);
        snprintf(argomenti + l, sizeof argomenti - l, "%s%s", l ? " " : "", argv[k]);
    }
    win_opz.argomenti = argomenti;
    const char *barra = strrchr(win_opz.programma, '/');
    snprintf(win_nome_programma, sizeof win_nome_programma, "%s", barra ? barra + 1 : win_opz.programma);
    if (!win_opz.cartella) {
        if (barra) snprintf(cartella, sizeof cartella, "%.*s", (int)(barra - win_opz.programma), win_opz.programma);
        else strcpy(cartella, ".");
        win_opz.cartella = cartella;
    }
    if (win_opz.registro && !(registro = fopen(win_opz.registro, "w"))) {
        const char *r = win_opz.registro;
        win_opz.registro = NULL;
        errore_avvio("non riesco a scrivere %s: %s", r, strerror(errno));
        return 1;
    }
    if (win_opz.scritture) mkdir(win_opz.scritture, 0777);

    /* le zone del programma, poi finestra e suono; poi, se servono, l'importazione dei dati e il menu */
    win_prenota();
    win_strato_inizio();
    if (win_dati && win_importa.eseguibile && !win_dati_presenti(win_dati)) {
        if (win_pagina_importa(win_dati, 1)) { win_log("Importazione: uscita senza dati"); win_fine(0); }
    }
    while (con_menu) {
        int m = win_menu();
        if (m == 2) { if (win_pagina_importa(win_dati, 0)) { win_log("Importazione: uscita"); win_fine(0); } continue; }
        if (m) { win_log("Menu iniziale: uscita senza giocare"); win_fine(0); }
        win_salva_impostazioni();
        win_strato_applica();
        break;
    }
    if (win_dati && !win_cd_audio) {
        static char musica[1100];
        snprintf(musica, sizeof musica, "%s/musica", win_dati);
        if (win_musica_presente(win_dati)) win_cd_audio = musica;
    }

#ifdef X86_CPU_ESTERNA
    win_carica_libreria();
#endif
    if (win_carica()) return 2;
    win_monta(win_cartella_virtuale, win_opz.cartella, win_opz.scritture);
    if (win_opz.cd) {
        static char cartella_cd[1024];
        snprintf(cartella_cd, sizeof cartella_cd, "%s", win_opz.cd);
        char *uguale = strrchr(cartella_cd, '=');
        if (uguale) *uguale++ = 0;
        win_monta_cd("D:", cartella_cd, uguale);
    }
    if (win_opz.fotogrammi) mkdir(win_opz.fotogrammi, 0777);

    /* Lo stack del programma originale è piccolo, ma le funzioni tradotte usano anche il nostro:
     * per i segnali ne serve uno a parte. */
#if defined(_WIN32) || defined(__EMSCRIPTEN__)
    os_guardiano(errore_grave);
    if (win_opz.secondi) os_sveglia(win_opz.secondi, tempo_scaduto);
#else
    static char pila_segnali[1 << 16];
    stack_t ss = { .ss_sp = pila_segnali, .ss_size = sizeof pila_segnali };
    sigaltstack(&ss, NULL);
    struct sigaction sa = { .sa_sigaction = segnale, .sa_flags = SA_SIGINFO | SA_ONSTACK };
    sigaction(SIGSEGV, &sa, NULL); sigaction(SIGBUS, &sa, NULL);
    sigaction(SIGFPE, &sa, NULL); sigaction(SIGILL, &sa, NULL); sigaction(SIGALRM, &sa, NULL);
    if (win_opz.secondi) alarm((unsigned)win_opz.secondi);
#endif

    win_progetto_inizio();
    win_avvia();
    return 0;
}
