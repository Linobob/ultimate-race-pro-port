/* winfinto_web.c — quello che nel browser (WebAssembly con Emscripten) sostituisce le parti di
 * Linux del Windows finto: compilato solo con winfinto.py costruisci --web.
 *
 * Memoria. In WebAssembly un puntatore è un indirizzo a 32 bit nella memoria lineare: il programma
 * tradotto usa i suoi indirizzi così come sono. La parte bassa della memoria, fino a WEB_FINE_ZONE,
 * è sua (eseguibile, pila, memoria dinamica, file mappati); il nostro codice C, la sua pila e la
 * sua memoria stanno sopra, perché winfinto.py passa -sGLOBAL_BASE=WEB_FINE_ZONE. Qui si tiene solo
 * l'elenco delle zone date, per non darne due sovrapposte.
 *
 * Tempo. Il browser disegna e risponde ai tasti solo quando il programma gli restituisce il
 * controllo. Il programma tradotto invece ha il suo ciclo infinito: con JSPI (JavaScript Promise
 * Integration) la pila di WebAssembly si sospende in os_web_fotogramma (a ogni immagine finita,
 * fino al fotogramma successivo del browser) e in os_web_respira (quando il programma aspetta
 * leggendo l'orologio o i messaggi). Errori gravi: WebAssembly ferma il programma con un'eccezione
 * JavaScript, che la pagina mostra; qui non c'è altro da fare.
 * (retro-tools, licenza MIT)
 */
#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <unistd.h>
#include <sys/stat.h>
#include "winfinto_os.h"

typedef struct { uint32_t ind, dim; } web_zona;
static web_zona date[256];
static int n_date;

void *os_riserva(uint32_t ind, uint32_t dim)
{
    uint64_t fine = (uint64_t)ind + dim;
    if (ind < 0x10000 || fine > WEB_FINE_ZONE || n_date >= 256) return NULL;
    for (int k = 0; k < n_date; k++)
        if (ind < (uint64_t)date[k].ind + date[k].dim && fine > date[k].ind) return NULL;
    date[n_date].ind = ind; date[n_date].dim = dim; n_date++;
    memset((void *)(uintptr_t)ind, 0, dim);
    return (void *)(uintptr_t)ind;
}

void os_libera(void *p)
{
    for (int k = 0; k < n_date; k++)
        if (date[k].ind == (uint32_t)(uintptr_t)p) { date[k] = date[--n_date]; return; }
}

void *os_mappa_copia(int fd, uint64_t posizione, uint32_t n, uint32_t ind, int prenotata)
{
    (void)prenotata;
    void *p = os_riserva(ind, n);
    if (!p) return NULL;
    if (pread(fd, p, n, (off_t)posizione) < 0) { os_libera(p); return NULL; }
    return p;
}

const uint8_t *os_mappa_lettura(const char *percorso, size_t *n)
{
    int fd = open(percorso, O_RDONLY);
    if (fd < 0) return NULL;
    struct stat st;
    if (fstat(fd, &st) || st.st_size <= 0) { close(fd); return NULL; }
    uint8_t *p = malloc((size_t)st.st_size);
    size_t letti = 0;
    while (p && letti < (size_t)st.st_size) {
        ssize_t r = read(fd, p + letti, (size_t)st.st_size - letti);
        if (r <= 0) { free(p); p = NULL; break; }
        letti += (size_t)r;
    }
    close(fd);
    if (p) *n = (size_t)st.st_size;
    return p;
}

void os_guardiano(void (*f)(const char *cosa, uintptr_t indirizzo)) { (void)f; }

static void (*sveglia_f)(void);
static void suona(void *u) { (void)u; if (sveglia_f) sveglia_f(); }
void os_sveglia(int secondi, void (*f)(void))
{
    sveglia_f = f;
    emscripten_async_call(suona, NULL, secondi * 1000);
}

int os_corrisponde(const char *m, const char *s)
{
    if (!*m) return !*s;
    if (*m == '*') {
        while (m[1] == '*') m++;
        if (!m[1]) return 1;
        for (; *s; s++) if (os_corrisponde(m + 1, s)) return 1;
        return os_corrisponde(m + 1, s);
    }
    if (!*s) return 0;
    if (*m == '?' || tolower((unsigned char)*m) == tolower((unsigned char)*s)) return os_corrisponde(m + 1, s + 1);
    return 0;
}

/* --- restituire il controllo al browser ------------------------------------------------------ */
/* Per la pagina: Module.webFotogrammi conta le immagini mostrate, Module.web3d dice se l'ultima era
 * 3D (cioè, in un gioco, la gara: la pagina ci mostra i comandi sullo schermo). */
EM_ASYNC_JS(void, web_aspetta_fotogramma, (int tre_d), {
    Module.webFotogrammi = (Module.webFotogrammi || 0) + 1;
    if (Module.web3d !== !!tre_d) {
        Module.web3d = !!tre_d;
        if (Module.onWeb3d) Module.onWeb3d(Module.web3d);
    }
    await new Promise(function (fatto) { requestAnimationFrame(function () { fatto(); }); });
});
/* Un giro del ciclo degli eventi senza il ritardo minimo di setTimeout. */
EM_ASYNC_JS(void, web_cedi, (void), {
    if (!Module.webCanale) {
        Module.webCanale = new MessageChannel();
        Module.webAttese = [];
        Module.webCanale.port1.onmessage = function () { var f = Module.webAttese.shift(); if (f) f(); };
    }
    await new Promise(function (fatto) { Module.webAttese.push(fatto); Module.webCanale.port2.postMessage(0); });
});

static double ultima_cessione;

/* Per le prove: millisecondi passati nel programma (senza le attese) da un'immagine all'altra. */
static double lavoro_inizio;
EM_JS(void, web_conta_lavoro, (double ms), { Module.webLavoroMs = (Module.webLavoroMs || 0) + ms; });

/* > 0 mentre la pagina chiama il programma da fuori (le funzioni di una schermata, con la pila principale
 * già sospesa): lì non si può sospendere di nuovo (non è una chiamata "promising"), quindi non si cede. */
int os_web_senza_cedere;

void os_web_fotogramma(int tre_d)
{
    if (os_web_senza_cedere) return;
    if (lavoro_inizio) web_conta_lavoro(emscripten_get_now() - lavoro_inizio);
    web_aspetta_fotogramma(tre_d);
    lavoro_inizio = emscripten_get_now();
    ultima_cessione = emscripten_get_now();
}

/* Se il programma non ha ceduto il controllo da più di 8 ms (sta aspettando qualcosa leggendo
 * l'orologio), lo cede ora: così il browser disegna, legge i tasti e il tempo va avanti. */
void os_web_respira(void)
{
    if (os_web_senza_cedere) return;
    double ora = emscripten_get_now();
    if (ora - ultima_cessione < 8.0) return;
    if (lavoro_inizio) web_conta_lavoro(ora - lavoro_inizio);
    web_cedi();
    lavoro_inizio = emscripten_get_now();
    EM_ASM({ Module.webCessioni = (Module.webCessioni || 0) + 1; });
    ultima_cessione = emscripten_get_now();
}

/* File a richiesta. Prima di cercare un file in una cartella collegata, si chiede alla pagina:
 * Module.webFile(radice, resto) riceve la cartella vera ("/cd/GIOCO") e il resto del percorso alla
 * maniera di Windows ("\\BNK\\PISTA1.BD"). Se quel file lo deve ancora mettere nel file system
 * (Module.FS), restituisce una Promise e il programma aspetta che finisca; altrimenti niente.
 * Cosi' la pagina puo' tenere i dati dove vuole (per esempio nella memoria del browser) e caricare
 * solo quelli che servono, quando servono. Non vale per gli elenchi di cartelle (FindFirstFile). */
EM_JS(int, web_file_chiedi, (const char *radice, const char *resto), {
    if (!Module.webFile) return 0;
    var p = Module.webFile(UTF8ToString(radice), UTF8ToString(resto));
    if (!p || typeof p.then !== 'function') return 0;
    Module.webFileAttesa = p;
    return 1;
});
EM_ASYNC_JS(void, web_file_aspetta, (void), {
    var p = Module.webFileAttesa; Module.webFileAttesa = null;
    try { await p; } catch (e) { err('webFile: ' + e); }
});
void os_web_file(const char *radice, const char *resto)
{
    if (!web_file_chiedi(radice, resto)) return;
    if (lavoro_inizio) web_conta_lavoro(emscripten_get_now() - lavoro_inizio);
    web_file_aspetta();
    lavoro_inizio = ultima_cessione = emscripten_get_now();
}

EM_ASYNC_JS(void, web_aspetta_ms, (int ms), {
    await new Promise(function (fatto) { setTimeout(fatto, ms); });
});
void os_web_dormi(uint32_t ms)
{
    if (ms == 0 || os_web_senza_cedere) { os_web_respira(); return; }
    if (lavoro_inizio) web_conta_lavoro(emscripten_get_now() - lavoro_inizio);
    web_aspetta_ms((int)(ms > 1000 ? 1000 : ms));
    lavoro_inizio = emscripten_get_now();
    ultima_cessione = emscripten_get_now();
}
#endif

#ifdef __EMSCRIPTEN__
/* Per le prove dalla pagina: Module._web_stato(0) e (1) sono il mouse come lo vede il programma. */
extern int win_mouse_x, win_mouse_y, win_mouse_tasti;
EMSCRIPTEN_KEEPALIVE int web_stato(int cosa)
{
    return cosa == 0 ? win_mouse_x : cosa == 1 ? win_mouse_y : win_mouse_tasti;
}
#endif
