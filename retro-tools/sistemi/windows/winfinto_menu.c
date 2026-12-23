/* winfinto_menu.c — il menu iniziale delle impostazioni (opzione --menu), nella finestra SDL.
 *
 * Mostra le voci (win_voci: quelle dello strato e quelle del progetto), ognuna con i suoi valori,
 * e due pulsanti: Play e Quit (il menu è in inglese; le chiavi del file restano quelle italiane). Si usa con la tastiera (frecce, Invio, Esc), con il mouse (clic su
 * una voce = valore dopo, tasto destro = valore prima) e con il pad (croce, A, B, Start).
 * Ogni cambio si applica subito (la forma della finestra, lo schermo intero...); con Gioca le
 * impostazioni vanno nel file (--impostazioni). Il testo usa il carattere bitmap di font/
 * (DejaVu Sans Bold 11, ingrandito), generato da winfinto.py in carattere.c. (retro-tools, licenza MIT)
 */
#include "winfinto_gl.h"
#include <stdlib.h>
#include <string.h>
#include "winfinto.h"

extern const int win_car_altezza, win_car_base;
extern const struct { int8_t avanza, sinistra; uint32_t righe[14]; } win_car_glifi[224];
SDL_Window *win_sdl_finestra(int larghezza, int altezza);
int win_sdl_vk(int scancode);
void win_sdl_cambia_schermo_intero(SDL_Window *w);
void win_sdl_pad_finto(void);
void win_sdl_aggiorna_pad(void);

static float scala;                            /* pixel della finestra per pixel del carattere */

/* Il prossimo carattere di una stringa UTF-8 (solo fino a U+00FF; gli altri diventano '?'). */
static int prossimo(const char **s)
{
    const unsigned char *p = (const unsigned char *)*s;
    int c = *p++;
    if (c >= 0xc0) {
        int n = c >= 0xf0 ? 3 : c >= 0xe0 ? 2 : 1;
        c &= 0x3f >> n;
        while (n-- && (*p & 0xc0) == 0x80) c = c << 6 | (*p++ & 0x3f);
    }
    *s = (const char *)p;
    return c >= 32 && c < 256 ? c : '?';
}

static float larghezza_testo(const char *s)
{
    float l = 0;
    while (*s) l += win_car_glifi[prossimo(&s) - 32].avanza + 1;
    return l * scala;
}

static void testo(float x, float y, const char *s, float r, float g, float b)
{
    glColor3f(r, g, b);
    glBegin(GL_QUADS);
    while (*s) {
        int c = prossimo(&s) - 32;
        float x0 = x + win_car_glifi[c].sinistra * scala;
        for (int riga = 0; riga < win_car_altezza; riga++) {
            uint32_t bit = win_car_glifi[c].righe[riga];
            for (int col = 0; bit; col++, bit >>= 1)
                if (bit & 1) {
                    float px = x0 + col * scala, py = y + riga * scala;
                    glVertex2f(px, py); glVertex2f(px + scala, py); glVertex2f(px + scala, py + scala); glVertex2f(px, py + scala);
                }
        }
        x += (win_car_glifi[c].avanza + 1) * scala;
    }
    glEnd();
}

static void rettangolo(float x, float y, float l, float h, float r, float g, float b)
{
    glColor3f(r, g, b);
    glBegin(GL_QUADS);
    glVertex2f(x, y); glVertex2f(x + l, y); glVertex2f(x + l, y + h); glVertex2f(x, y + h);
    glEnd();
}

/* Il testo di aiuto, spezzato in righe che stanno in `largo` pixel. */
static int a_capo(const char *s, float largo, char righe[][200], int massimo)
{
    int n = 0;
    char riga[200] = "";
    while (*s && n < massimo) {
        const char *fine = strchr(s, ' ');
        size_t l = fine ? (size_t)(fine - s) : strlen(s);
        char prova[200];
        snprintf(prova, sizeof prova, "%s%s%.*s", riga, riga[0] ? " " : "", (int)l, s);
        if (riga[0] && larghezza_testo(prova) > largo) { snprintf(righe[n++], 200, "%s", riga); snprintf(riga, sizeof riga, "%.*s", (int)l, s); }
        else snprintf(riga, sizeof riga, "%s", prova);
        s += l;
        while (*s == ' ') s++;
    }
    if (riga[0] && n < massimo) snprintf(righe[n++], 200, "%s", riga);
    return n;
}

/* Disposizione: titolo, una riga per voce, aiuto, pulsanti. Coordinate in pixel della finestra. */
static int fl, fh;
static float riga_h, alto_voci, x_valori, y_pulsanti, l_pulsante;
static float x_pulsanti[3];
static int n_pulsanti;
static const char *nomi_pulsanti[3];
static int azioni_pulsanti[3];                 /* 0 gioca, 1 esci, 2 importa */
static int in_gioco;                           /* il menu aperto durante il gioco (Tab) */
static int solo_indietro;                      /* aperto dai menu del programma (win_menu_impostazioni): solo "Back" */
const char *win_menu_pausa = "Paused: Tab or Esc to resume. Some changes apply from the next race.";
/* Durante una partita il progetto può avere, al posto di "Quit game", un pulsante che esce solo dalla partita
 * (win_menu_partita dà il nome, o NULL se non se ne sta giocando una; win_menu_esci_partita la chiude). */
const char *(*win_menu_partita)(void);
void (*win_menu_esci_partita)(void);
static const char *partita;

static void metti_pulsanti(void)
{
    n_pulsanti = 0;
    if (solo_indietro) { nomi_pulsanti[n_pulsanti] = "Back"; azioni_pulsanti[n_pulsanti++] = 0; return; }
    nomi_pulsanti[n_pulsanti] = in_gioco ? "Resume" : "Play"; azioni_pulsanti[n_pulsanti++] = 0;
    if (!in_gioco && win_dati && win_importa.eseguibile) { nomi_pulsanti[n_pulsanti] = "Import data"; azioni_pulsanti[n_pulsanti++] = 2; }
    nomi_pulsanti[n_pulsanti] = in_gioco && partita ? partita : in_gioco ? "Quit game" : "Quit"; azioni_pulsanti[n_pulsanti++] = 1;
}

static void disponi(SDL_Window *w)
{
    SDL_GL_GetDrawableSize(w, &fl, &fh);
    int righe = win_n_voci + 8;                       /* titolo, spazi, aiuto (3), pulsanti */
    scala = (float)fh / (righe * 19.0f);
    if (scala > (float)fl / 520) scala = (float)fl / 520;
    if (scala < 1) scala = 1;
    riga_h = 18 * scala;
    alto_voci = 3 * riga_h;
    x_valori = fl * 0.55f;
    y_pulsanti = fh - 2.2f * riga_h;
    l_pulsante = 120 * scala;
    n_pulsanti = 0;
    metti_pulsanti();
    float tutto = n_pulsanti * l_pulsante + (n_pulsanti - 1) * 20 * scala;
    for (int b = 0; b < n_pulsanti; b++) x_pulsanti[b] = (fl - tutto) / 2 + b * (l_pulsante + 20 * scala);
}

static void disegna(SDL_Window *w, int scelta)
{
    disponi(w);
    glViewport(0, 0, fl, fh);
    glMatrixMode(GL_PROJECTION); glLoadIdentity(); glOrtho(0, fl, fh, 0, -1, 1);
    glMatrixMode(GL_MODELVIEW); glLoadIdentity();
    glUseProgram(0);
    glDisable(GL_TEXTURE_2D); glDisable(GL_DEPTH_TEST); glDisable(GL_BLEND); glDisable(GL_SCISSOR_TEST);
    glClearColor(0.08f, 0.09f, 0.11f, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    const char *titolo = win_menu_titolo ? win_menu_titolo : win_nome_programma;
    testo((fl - larghezza_testo(titolo)) / 2, riga_h * 0.8f, titolo, 1, 0.85f, 0.3f);
    if (in_gioco && !solo_indietro) {
        const char *sotto = win_menu_pausa;
        testo((fl - larghezza_testo(sotto)) / 2, riga_h * 1.8f, sotto, 0.6f, 0.65f, 0.7f);
    }
    float margine = 20 * scala;
    for (int k = 0; k < win_n_voci; k++) {
        const win_voce *v = &win_voci[k];
        float y = alto_voci + k * riga_h;
        if (k == scelta) rettangolo(margine * 0.5f, y - 2 * scala, fl - margine, riga_h, 0.18f, 0.22f, 0.32f);
        testo(margine, y, v->etichetta, 0.9f, 0.9f, 0.9f);
        int i = win_voce_scelta(v);
        const char *nome = i >= 0 ? v->nomi[i] : win_impostazione(v->chiave);
        char valore[200];
        snprintf(valore, sizeof valore, "<  %s  >", nome ? nome : "?");
        testo(x_valori, y, valore, k == scelta ? 1.0f : 0.6f, k == scelta ? 0.85f : 0.8f, k == scelta ? 0.3f : 1.0f);
    }
    /* aiuto della voce scelta */
    if (scelta < win_n_voci && win_voci[scelta].aiuto) {
        char righe[3][200];
        int n = a_capo(win_voci[scelta].aiuto, fl - 2 * margine, righe, 3);
        for (int k = 0; k < n; k++) testo(margine, alto_voci + (win_n_voci + 0.5f + k) * riga_h, righe[k], 0.6f, 0.65f, 0.7f);
    }
    for (int b = 0; b < n_pulsanti; b++) {
        int su = scelta == win_n_voci + b;
        rettangolo(x_pulsanti[b], y_pulsanti - 3 * scala, l_pulsante, riga_h + 2 * scala, su ? 0.85f : 0.2f, su ? 0.6f : 0.22f, su ? 0.15f : 0.28f);
        testo(x_pulsanti[b] + (l_pulsante - larghezza_testo(nomi_pulsanti[b])) / 2, y_pulsanti, nomi_pulsanti[b], su ? 0.05f : 0.9f, su ? 0.05f : 0.9f, su ? 0.05f : 0.9f);
    }
    SDL_GL_SwapWindow(w);
}

/* Cambia il valore di una voce di un passo (+1 o -1) e lo applica subito. */
static void cambia(SDL_Window *w, int k, int passo)
{
    const win_voce *v = &win_voci[k];
    int i = win_voce_scelta(v);
    i = i < 0 ? 0 : (i + passo + v->n) % v->n;
    win_imposta(v->chiave, v->valori[i]);
    win_applica_opzione(v->chiave, v->valori[i], 1);
    win_strato_applica();
    win_salva_impostazioni();                    /* subito: vale anche se poi si esce senza giocare */
    (void)w;
}

/* Quale riga sta sotto il punto (in coordinate della finestra, non dei pixel OpenGL). */
static int riga_sotto(SDL_Window *w, int x, int y)
{
    int wl, wh;
    SDL_GetWindowSize(w, &wl, &wh);
    float fx = wl ? x * (float)fl / wl : x, fy = wh ? y * (float)fh / wh : y;
    if (fy >= y_pulsanti - 3 * scala && fy <= y_pulsanti + riga_h) {
        for (int b = 0; b < n_pulsanti; b++)
            if (fx >= x_pulsanti[b] && fx <= x_pulsanti[b] + l_pulsante) return win_n_voci + b;
        return -1;
    }
    int k = (int)((fy - alto_voci + 2 * scala) / riga_h);
    return fy >= alto_voci - 2 * scala && k >= 0 && k < win_n_voci ? k : -1;
}

/* Il clic cade sulla metà sinistra di "<  valore  >" della voce k? (x in coordinate della finestra). Lì si
 * torna indietro; sull'altra metà e sul resto della riga si va avanti, con il tasto destro sempre indietro. */
static int su_freccia_sinistra(SDL_Window *w, int x, int k)
{
    int wl, wh;
    SDL_GetWindowSize(w, &wl, &wh);
    float fx = wl ? x * (float)fl / wl : x;
    const win_voce *v = &win_voci[k];
    int i = win_voce_scelta(v);
    const char *nome = i >= 0 ? v->nomi[i] : win_impostazione(v->chiave);
    char valore[200];
    snprintf(valore, sizeof valore, "<  %s  >", nome ? nome : "?");
    return fx >= x_valori - 12 * scala && fx < x_valori + larghezza_testo(valore) / 2;
}

/* Rimette OpenGL come lo trovano lo schermo 2D e gli strati 3D. */
static int fine(SDL_Window *w, int esito)
{
    glMatrixMode(GL_PROJECTION); glLoadIdentity();
    glMatrixMode(GL_MODELVIEW); glLoadIdentity();
    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    SDL_GL_SwapWindow(w);
    return esito;
}

static int menu(void);
#ifdef __EMSCRIPTEN__

static int web_menu(void);
int win_web_ha_pagina(void);
#endif
int win_menu(void)
{
    in_gioco = 0;
#ifdef __EMSCRIPTEN__
    if (win_web_ha_pagina()) return web_menu();        /* nel browser: il menu lo mostra la pagina (HTML) */
#endif
    return menu();
}
/* Le azioni (win_aggiungi_azione): il menu rende 100 + il numero dell'azione scelta; la si fa girare e il menu
 * si riapre sulla sua riga (riapri_azione). */
static int riapri_azione = -1;
int win_menu_gioco(void)
{
    int r;
    riapri_azione = -1;
    partita = !solo_indietro && win_menu_partita && win_menu_esci_partita ? win_menu_partita() : NULL;
    for (;;) {
        in_gioco = 1;
#ifdef __EMSCRIPTEN__
        r = win_web_ha_pagina() ? web_menu() : menu();
#else
        r = menu();
#endif
        in_gioco = 0;
        if (r < 100 || r - 100 >= win_n_azioni) break;
        riapri_azione = r - 100;
        win_log("Menu: azione \"%s\"", win_azioni[riapri_azione].etichetta);
        if (win_azioni[riapri_azione].funzione) win_azioni[riapri_azione].funzione();
    }
    riapri_azione = -1;
    if (r == 1 && partita) {                     /* esce dalla partita, non dal programma */
        win_log("Menu: \"%s\"", partita);
        partita = NULL;
        win_menu_esci_partita();
        return 0;
    }
    partita = NULL;
    return r >= 100 ? 0 : r;
}
/* Lo stesso menu aperto da un menu del programma, fuori dal gioco vero e proprio: un solo pulsante, "Back"
 * (e Esc), che torna lì. Rende sempre 0. */
int win_menu_impostazioni(void)
{
    solo_indietro = 1;
    win_menu_gioco();
    solo_indietro = 0;
    return 0;
}

/* --- il menu a gruppi (win_menu_tema) -------------------------------------------------------------
 * A sinistra una barra per gruppo, a destra il riquadro con le voci del gruppo scelto, sotto l'aiuto e
 * i pulsanti. Tastiera e pad: su e giù scorrono gruppi, voci e pulsanti; destra, Invio o A su un gruppo
 * entrano nelle sue voci; sinistra e destra su una voce cambiano il valore; Esc o B dalle voci tornano ai
 * gruppi, dai gruppi e dai pulsanti escono. Si parte dal primo gruppo. Mouse: clic su un gruppo
 * per sceglierlo, clic su una voce per cambiarla (sul "<" o col tasto destro: valore prima). */
#define MAX_GRUPPI 12
enum { Z_GRUPPI, Z_VOCI, Z_PULSANTI };
static struct {
    const char *gruppi[MAX_GRUPPI];
    int n_gruppi, attuale;                      /* il gruppo mostrato nel riquadro */
    int voci[WIN_MAX_VOCI], n_voci;             /* le voci del gruppo attuale (indici in win_voci) */
    int azioni[WIN_MAX_AZIONI], n_azioni;       /* e, sotto, le sue azioni (indici in win_azioni): solo durante il gioco */
    int righe_max;                              /* le voci del gruppo più lungo */
    int grande;                                 /* quante volte il testo di barre e titolo rispetto alle righe */
    float u, mx, y0, bar_l, bar_h, passo, px, py, pl, ph, riga, xv, lv, y_aiuto, by, bl, bx[3];
} mg;

static float mg_u_ombra(void) { return mg.u; }

/* Immagini del tema (sfondo e carattere): texture rifatte se il contesto OpenGL cambia. */
static struct {
    void *contesto;
    const uint8_t *di_sfondo, *di_carattere;
    GLuint sfondo, carattere;
    int8_t sin[96], larga[96];                 /* inchiostro di ogni lettera (32-127) nella sua casella */
    int k;                                     /* ingrandimento intero del carattere del tema, 0 = carattere nostro */
} mi;

static GLuint mi_texture(int l, int h, const uint8_t *rgba, int liscia)
{
    GLuint t;
    glGenTextures(1, &t);
    glBindTexture(GL_TEXTURE_2D, t);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, liscia ? GL_LINEAR : GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, liscia ? GL_LINEAR : GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, l, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
    return t;
}

static void mi_prepara(void)
{
    const win_tema *t = win_menu_tema;
    void *c = SDL_GL_GetCurrentContext();
    if (c != mi.contesto) { mi.contesto = c; mi.di_sfondo = mi.di_carattere = NULL; mi.sfondo = mi.carattere = 0; }
    if (t->sfondo.rgba != mi.di_sfondo) {
        if (mi.sfondo) glDeleteTextures(1, &mi.sfondo);
        mi.sfondo = t->sfondo.rgba ? mi_texture(t->sfondo.l, t->sfondo.h, t->sfondo.rgba, 1) : 0;
        mi.di_sfondo = t->sfondo.rgba;
    }
    if (t->carattere.rgba != mi.di_carattere) {
        if (mi.carattere) glDeleteTextures(1, &mi.carattere);
        mi.carattere = 0;
        mi.di_carattere = t->carattere.rgba;
        int cl = t->carattere.casella_l, ch = t->carattere.casella_h, col = t->carattere.colonne;
        if (t->carattere.rgba && cl > 0 && cl < 120 && ch > 0 && col > 0 && col * cl <= t->carattere.l && (95 / col + 1) * ch <= t->carattere.h) {
            mi.carattere = mi_texture(t->carattere.l, t->carattere.h, t->carattere.rgba, 0);
            for (int c2 = 0; c2 < 96; c2++) {
                int sin = cl, des = -1;
                for (int i = 0; i < cl; i++) for (int j = 0; j < ch; j++)
                    if (t->carattere.rgba[((size_t)(c2 / col * ch + j) * (size_t)t->carattere.l + (size_t)(c2 % col * cl + i)) * 4 + 3] > 24) { if (i < sin) sin = i; if (i > des) des = i; }
                mi.sin[c2] = (int8_t)(des < 0 ? 0 : sin); mi.larga[c2] = (int8_t)(des < 0 ? 0 : des - sin + 1);
            }
        }
    }
}

/* Nel menu a gruppi il testo passa da qui: col carattere del tema, se c'è, o con il nostro. `volte` ingrandisce. */
static float mt_alto(int volte) { return mi.k ? (float)(win_menu_tema->carattere.casella_h * mi.k * volte) : win_car_altezza * scala * volte; }
static float mt_largo(const char *s, int volte)
{
    if (!mi.k) { float l = larghezza_testo(s); return l * volte; }
    int l = 0;
    while (*s) { int c = prossimo(&s) - 32; l += c >= 0 && c < 96 && mi.larga[c] ? mi.larga[c] + 1 : win_menu_tema->carattere.casella_l / 2; }
    return (float)(l * mi.k * volte);
}
static void mt_testo(float x, float y, const char *s, const float c[3], int volte)
{
    if (!mi.k) {
        float prima = scala;
        scala *= volte;
        testo(x, y, s, c[0], c[1], c[2]);
        scala = prima;
        return;
    }
    const win_tema *t = win_menu_tema;
    int cl = t->carattere.casella_l, ch = t->carattere.casella_h, col = t->carattere.colonne, k = mi.k * volte;
    float tl = (float)t->carattere.l, th = (float)t->carattere.h;
    x = (float)(int)x; y = (float)(int)y;        /* pixel interi: le lettere restano nitide */
    glEnable(GL_TEXTURE_2D); glBindTexture(GL_TEXTURE_2D, mi.carattere);
    glEnable(GL_BLEND); glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glColor3f(c[0], c[1], c[2]);
    glBegin(GL_QUADS);
    while (*s) {
        int g = prossimo(&s) - 32;
        if (g < 0 || g >= 96 || !mi.larga[g]) { x += (float)(cl / 2 * k); continue; }
        float u0 = (float)(g % col * cl + mi.sin[g]) / tl, u1 = u0 + (float)mi.larga[g] / tl, v0 = (float)(g / col * ch) / th, v1 = v0 + (float)ch / th;
        float l = (float)(mi.larga[g] * k), h = (float)(ch * k);
        glTexCoord2f(u0, v0); glVertex2f(x, y); glTexCoord2f(u1, v0); glVertex2f(x + l, y);
        glTexCoord2f(u1, v1); glVertex2f(x + l, y + h); glTexCoord2f(u0, v1); glVertex2f(x, y + h);
        x += l + (float)k;
    }
    glEnd();
    glDisable(GL_BLEND); glDisable(GL_TEXTURE_2D);
}
static const float NERO[3] = { 0, 0, 0 };
/* testo con l'ombra dura sotto (sullo sfondo a immagine serve per leggerlo) */
static void mt_ombra(float x, float y, const char *s, const float c[3], int volte)
{
    float o = mi.k ? (float)(mi.k * volte) : mg_u_ombra();
    mt_testo(x + o, y + o, s, NERO, volte);
    mt_testo(x, y, s, c, volte);
}

static const char *gruppo_di(const win_voce *v) { return v->gruppo ? v->gruppo : "Game"; }

static void mg_conta(void)
{
    int quante[MAX_GRUPPI] = { 0 };
    mg.n_gruppi = 0;
    for (int k = 0; k < win_n_voci; k++) {
        int g = 0;
        while (g < mg.n_gruppi && strcmp(mg.gruppi[g], gruppo_di(&win_voci[k]))) g++;
        if (g == mg.n_gruppi) { if (g == MAX_GRUPPI) { g--; } else mg.gruppi[mg.n_gruppi++] = gruppo_di(&win_voci[k]); }
        quante[g]++;
    }
    for (int k = 0; in_gioco && k < win_n_azioni; k++) {
        int g = 0;
        while (g < mg.n_gruppi && strcmp(mg.gruppi[g], win_azioni[k].gruppo)) g++;
        if (g == mg.n_gruppi) { if (g == MAX_GRUPPI) { g--; } else mg.gruppi[mg.n_gruppi++] = win_azioni[k].gruppo; }
        quante[g]++;
    }
    if (mg.attuale >= mg.n_gruppi) mg.attuale = 0;
    mg.n_voci = 0; mg.n_azioni = 0; mg.righe_max = 1;
    for (int g = 0; g < mg.n_gruppi; g++) if (quante[g] > mg.righe_max) mg.righe_max = quante[g];
    for (int k = 0; k < win_n_voci; k++)
        if (mg.n_gruppi && !strcmp(gruppo_di(&win_voci[k]), mg.gruppi[mg.attuale])) mg.voci[mg.n_voci++] = k;
    for (int k = 0; in_gioco && k < win_n_azioni; k++)
        if (mg.n_gruppi && !strcmp(win_azioni[k].gruppo, mg.gruppi[mg.attuale])) mg.azioni[mg.n_azioni++] = k;
}
#define MG_RIGHE (mg.n_voci + mg.n_azioni)      /* le righe del riquadro: prima le voci, poi le azioni */

static void mg_disponi(SDL_Window *w)
{
    SDL_GL_GetDrawableSize(w, &fl, &fh);
    mg_conta();
    int righe = mg.righe_max > mg.n_gruppi + 1 ? mg.righe_max : mg.n_gruppi + 1;
    float u = (float)fl / 560, v = (float)fh / (190 + 22 * righe);
    if (v < u) u = v;
    if (u < 1) u = 1;
    mg.u = u; scala = u;
    mg.mx = 16 * u; mg.y0 = 62 * u;
    mg.bar_l = 150 * u; mg.bar_h = 24 * u; mg.passo = 29 * u;
    mg.px = mg.mx + mg.bar_l + 14 * u; mg.py = mg.y0 - 2 * u; mg.pl = fl - mg.px - mg.mx; mg.riga = 22 * u;
    mg.ph = righe * mg.riga + 12 * u;
    mg.lv = mg.pl * 0.46f; mg.xv = mg.px + mg.pl - mg.lv - 8 * u;
    mg.y_aiuto = mg.py + mg.ph + 10 * u;
    mg.by = fh - 40 * u; mg.bl = 120 * u;
    n_pulsanti = 0;
    metti_pulsanti();
    for (int b = 0; b < n_pulsanti; b++) mg.bx[b] = fl - mg.mx - (n_pulsanti - b) * (mg.bl + 10 * u) + 10 * u;
}

static void sfumato(float x, float y, float l, float h, const float alto[3], const float basso[3])
{
    glBegin(GL_QUADS);
    glColor3f(alto[0], alto[1], alto[2]); glVertex2f(x, y); glVertex2f(x + l, y);
    glColor3f(basso[0], basso[1], basso[2]); glVertex2f(x + l, y + h); glVertex2f(x, y + h);
    glEnd();
}

/* a_capo misura col carattere nostro: per quello del tema si cambia la scala per il tempo della misura */
static int mg_a_capo(const char *s, float largo, char righe[][200], int massimo)
{
    float prima = scala;
    if (mi.k) scala = mt_largo("abcdefghij klmnopqrst", 1) / larghezza_testo("abcdefghij klmnopqrst") * scala;
    int n = a_capo(s, largo, righe, massimo);
    scala = prima;
    return n;
}

static void rettangolo_a(float x, float y, float l, float h, const float c[3], float a)
{
    glEnable(GL_BLEND); glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glColor4f(c[0], c[1], c[2], a);
    glBegin(GL_QUADS);
    glVertex2f(x, y); glVertex2f(x + l, y); glVertex2f(x + l, y + h); glVertex2f(x, y + h);
    glEnd();
    glDisable(GL_BLEND);
}

/* una barra: ombra dura, sfumatura attorno al colore, bordo */
static void barra(float x, float y, float l, float h, const float c[3], const float bordo[3], const char *scritta, const float tc[3])
{
    float u = mg.u, alto[3], basso[3];
    for (int k = 0; k < 3; k++) { alto[k] = c[k] + (1 - c[k]) * 0.35f; basso[k] = c[k] * 0.45f; }
    rettangolo(x + 3 * u, y + 3 * u, l, h, 0, 0, 0);
    sfumato(x, y, l, h / 2, alto, c); sfumato(x, y + h / 2, l, h / 2, c, basso);
    float s = 1.5f * u;
    rettangolo(x, y, l, s, bordo[0], bordo[1], bordo[2]); rettangolo(x, y + h - s, l, s, bordo[0], bordo[1], bordo[2]);
    rettangolo(x, y, s, h, bordo[0], bordo[1], bordo[2]); rettangolo(x + l - s, y, s, h, bordo[0], bordo[1], bordo[2]);
    mt_ombra(x + 10 * u, y + (h - mt_alto(mg.grande)) / 2, scritta, tc, mg.grande);
}

static void mg_disegna(SDL_Window *w, int zona, int indice)
{
    const win_tema *t = win_menu_tema;
    mg_disponi(w);
    float u = mg.u;
    /* quello che tocchiamo e che gli strati 3D possono credere fermo: texture legata, unità, miscela */
    GLint legata, unita, misc[4];
    glGetIntegerv(GL_ACTIVE_TEXTURE, &unita);
    glActiveTexture(GL_TEXTURE0);
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &legata);
    glGetIntegerv(GL_BLEND_SRC_RGB, &misc[0]); glGetIntegerv(GL_BLEND_DST_RGB, &misc[1]);
    glGetIntegerv(GL_BLEND_SRC_ALPHA, &misc[2]); glGetIntegerv(GL_BLEND_DST_ALPHA, &misc[3]);
    glViewport(0, 0, fl, fh);
    glMatrixMode(GL_PROJECTION); glLoadIdentity(); glOrtho(0, fl, fh, 0, -1, 1);
    glMatrixMode(GL_MODELVIEW); glLoadIdentity();
    glUseProgram(0);
    glDisable(GL_TEXTURE_2D); glDisable(GL_DEPTH_TEST); glDisable(GL_BLEND); glDisable(GL_SCISSOR_TEST);
    mi_prepara();
    mi.k = 0;
    if (mi.carattere) { mi.k = (int)(u * 0.75f + 0.5f); if (mi.k < 1) mi.k = 1; }
    int grande = mi.k ? 2 : 1;                  /* il carattere del tema è largo: piccolo nelle righe, doppio su barre e titolo */
    mg.grande = grande;
    if (mi.sfondo) {
        /* l'immagine copre la finestra partendo dall'angolo in alto a sinistra: quello che avanza esce a destra o in basso */
        float sl = (float)fl / t->sfondo.l, sh = (float)fh / t->sfondo.h, s = sl > sh ? sl : sh;
        float l = t->sfondo.l * s, h = t->sfondo.h * s;
        glEnable(GL_TEXTURE_2D); glBindTexture(GL_TEXTURE_2D, mi.sfondo);
        glColor3f(1, 1, 1);
        glBegin(GL_QUADS);
        glTexCoord2f(0, 0); glVertex2f(0, 0); glTexCoord2f(1, 0); glVertex2f(l, 0);
        glTexCoord2f(1, 1); glVertex2f(l, h); glTexCoord2f(0, 1); glVertex2f(0, h);
        glEnd();
        glDisable(GL_TEXTURE_2D);
    } else sfumato(0, 0, (float)fl, (float)fh, t->fondo_alto, t->fondo_basso);
    if (t->scacchi)
        for (int j = 0; j < 2; j++) for (int i = 0; fl * 0.42f + i * 6 * u < fl; i++) {
            int chiaro = (i + j) & 1;
            rettangolo(fl * 0.42f + i * 6 * u, j * 6 * u, 6 * u, 6 * u, chiaro ? 0.94f : 0.08f, chiaro ? 0.89f : 0.04f, chiaro ? 0.82f : 0.03f);
        }
    /* titolo: grande, con l'ombra dura */
    const char *titolo = t->scritta_titolo ? t->scritta_titolo : win_menu_titolo ? win_menu_titolo : win_nome_programma;
    mt_testo(mg.mx + 2 * u, 12 * u + 2 * u, titolo, t->ombra, 2 * grande);
    mt_testo(mg.mx, 12 * u, titolo, t->titolo, 2 * grande);
    if (in_gioco && !solo_indietro) {                           /* in basso a sinistra, accanto ai pulsanti */
        char righe[3][200];
        int n = mg_a_capo(win_menu_pausa, mg.bx[0] - mg.mx - 12 * u, righe, 3);
        if (mi.sfondo && n) rettangolo_a(mg.mx - 4 * u, mg.by - 3 * u, mg.bx[0] - mg.mx - 8 * u, n * (mt_alto(1) + 3 * u) + 4 * u, NERO, 0.6f);
        for (int k = 0; k < n; k++) mt_ombra(mg.mx, mg.by + k * (mt_alto(1) + 3 * u), righe[k], t->aiuto, 1);
    }
    /* gruppi */
    for (int g = 0; g < mg.n_gruppi; g++) {
        int qui = g == mg.attuale && zona != Z_PULSANTI, fuoco = zona == Z_GRUPPI && indice == g;    /* sui pulsanti il rosso è solo loro */
        barra(mg.mx, mg.y0 + g * mg.passo, mg.bar_l, mg.bar_h, qui ? t->scelta : t->barra, qui || fuoco ? t->bordo_scelta : t->bordo, mg.gruppi[g], t->testo);
    }
    /* riquadro delle voci (un po' trasparente sopra lo sfondo a immagine) */
    rettangolo(mg.px + 4 * u, mg.py + 4 * u, mg.pl, mg.ph, 0, 0, 0);
    rettangolo(mg.px, mg.py, mg.pl, mg.ph, t->cornice[0], t->cornice[1], t->cornice[2]);
    if (mi.sfondo) { rettangolo(mg.px + 3 * u, mg.py + 3 * u, mg.pl - 6 * u, mg.ph - 6 * u, 0, 0, 0); }
    rettangolo_a(mg.px + 3 * u, mg.py + 3 * u, mg.pl - 6 * u, mg.ph - 6 * u, t->pannello, 1);
    static const float BIANCO[3] = { 1, 1, 1 };
    for (int r = 0; r < mg.n_voci; r++) {
        const win_voce *v = &win_voci[mg.voci[r]];
        float y = mg.py + 6 * u + r * mg.riga, ty = y + (mg.riga - mt_alto(1)) / 2;
        int fuoco = zona == Z_VOCI && indice == r;
        if (fuoco) rettangolo(mg.px + 5 * u, y, mg.pl - 10 * u, mg.riga, t->scelta[0] * 0.55f, t->scelta[1] * 0.55f, t->scelta[2] * 0.55f);
        else if (r) rettangolo(mg.px + 8 * u, y, mg.pl - 16 * u, u * 0.75f, t->cornice[0] * 0.4f, t->cornice[1] * 0.4f, t->cornice[2] * 0.4f);
        mt_testo(mg.px + 12 * u, ty, v->etichetta, t->testo, 1);
        int i = win_voce_scelta(v);
        const char *nome = i >= 0 ? v->nomi[i] : win_impostazione(v->chiave);
        if (!nome) nome = "?";
        mt_testo(mg.xv, ty, "<", t->valore, 1);
        mt_testo(mg.xv + mg.lv - mt_largo(">", 1), ty, ">", t->valore, 1);
        mt_testo(mg.xv + (mg.lv - mt_largo(nome, 1)) / 2, ty, nome, fuoco ? BIANCO : t->valore, 1);
    }
    for (int r = mg.n_voci; r < MG_RIGHE; r++) {                 /* le azioni: la scritta e, a destra, ">" */
        const win_azione *a = &win_azioni[mg.azioni[r - mg.n_voci]];
        float y = mg.py + 6 * u + r * mg.riga, ty = y + (mg.riga - mt_alto(1)) / 2;
        int fuoco = zona == Z_VOCI && indice == r;
        if (fuoco) rettangolo(mg.px + 5 * u, y, mg.pl - 10 * u, mg.riga, t->scelta[0] * 0.55f, t->scelta[1] * 0.55f, t->scelta[2] * 0.55f);
        else if (r) rettangolo(mg.px + 8 * u, y, mg.pl - 16 * u, u * 0.75f, t->cornice[0] * 0.4f, t->cornice[1] * 0.4f, t->cornice[2] * 0.4f);
        mt_testo(mg.px + 12 * u, ty, a->etichetta, fuoco ? BIANCO : t->testo, 1);
        mt_testo(mg.xv + mg.lv - mt_largo(">", 1), ty, ">", fuoco ? BIANCO : t->valore, 1);
    }
    /* aiuto della voce scelta */
    const char *aiuto = zona != Z_VOCI ? NULL : indice < mg.n_voci ? win_voci[mg.voci[indice]].aiuto
                        : indice < MG_RIGHE ? win_azioni[mg.azioni[indice - mg.n_voci]].aiuto : NULL;
    if (aiuto) {
        char righe[4][200];
        int n = mg_a_capo(aiuto, mg.pl - 8 * u, righe, 4);
        if (mi.sfondo && n) rettangolo_a(mg.px, mg.y_aiuto - 3 * u, mg.pl, n * (mt_alto(1) + 3 * u) + 4 * u, NERO, 0.6f);
        for (int k = 0; k < n; k++) mt_ombra(mg.px + 4 * u, mg.y_aiuto + k * (mt_alto(1) + 3 * u), righe[k], t->aiuto, 1);
    }
    for (int b = 0; b < n_pulsanti; b++) {
        int fuoco = zona == Z_PULSANTI && indice == b;
        barra(mg.bx[b], mg.by, mg.bl, mg.bar_h, fuoco ? t->scelta : t->barra, fuoco ? t->bordo_scelta : t->bordo, nomi_pulsanti[b], t->testo);
    }
    glBindTexture(GL_TEXTURE_2D, (GLuint)legata);
    glActiveTexture((GLenum)unita);
    glBlendFuncSeparate((GLenum)misc[0], (GLenum)misc[1], (GLenum)misc[2], (GLenum)misc[3]);
    SDL_GL_SwapWindow(w);
}

/* che cosa sta sotto il punto (coordinate della finestra): zona e indice, o -1; *sinistra = sulla metà
 * sinistra del valore (dal "<" a metà strada verso il ">"): lì si torna indietro */
static int mg_sotto(SDL_Window *w, int x, int y, int *indice, int *sinistra)
{
    int wl, wh;
    SDL_GetWindowSize(w, &wl, &wh);
    float fx = wl ? x * (float)fl / wl : x, fy = wh ? y * (float)fh / wh : y;
    *sinistra = 0;
    if (fx >= mg.mx && fx <= mg.mx + mg.bar_l && fy >= mg.y0) {
        int g = (int)((fy - mg.y0) / mg.passo);
        if (g < mg.n_gruppi && fy - mg.y0 - g * mg.passo <= mg.bar_h) { *indice = g; return Z_GRUPPI; }
    }
    if (fx >= mg.px && fx <= mg.px + mg.pl && fy >= mg.py + 6 * mg.u) {
        int r = (int)((fy - mg.py - 6 * mg.u) / mg.riga);
        if (r < MG_RIGHE) { *indice = r; *sinistra = r < mg.n_voci && fx >= mg.xv - 10 * mg.u && fx < mg.xv + mg.lv / 2; return Z_VOCI; }
    }
    if (fy >= mg.by && fy <= mg.by + mg.bar_h)
        for (int b = 0; b < n_pulsanti; b++) if (fx >= mg.bx[b] && fx <= mg.bx[b] + mg.bl) { *indice = b; return Z_PULSANTI; }
    return -1;
}

static int fine(SDL_Window *w, int esito);
static void cambia(SDL_Window *w, int k, int passo);
static int menu_a_gruppi(void)
{
    SDL_Window *w = win_sdl_finestra(800, 600);
    if (!w) { win_log("Menu: nessuna finestra, si prosegue"); return 0; }
    mg_disponi(w);
    int zona = mg.n_gruppi ? Z_GRUPPI : Z_PULSANTI, indice = 0;   /* si parte dal primo gruppo, in alto a sinistra */
    if (mg.n_gruppi && mg.attuale != 0) { mg.attuale = 0; mg_conta(); }
    if (riapri_azione >= 0 && riapri_azione < win_n_azioni) {    /* di ritorno da un'azione: sulla sua riga */
        for (int g = 0; g < mg.n_gruppi; g++) if (!strcmp(mg.gruppi[g], win_azioni[riapri_azione].gruppo)) mg.attuale = g;
        mg_conta();
        for (int k = 0; k < mg.n_azioni; k++) if (mg.azioni[k] == riapri_azione) { zona = Z_VOCI; indice = mg.n_voci + k; }
    }
    int azione_scelta = -1;
    win_log("Menu%s a gruppi: %d voci in %d gruppi", in_gioco ? " durante il gioco" : " iniziale", win_n_voci, mg.n_gruppi);
    for (;;) {
        w = win_sdl_finestra(800, 600);               /* può essere rifatta (antialias cambiato) */
        if (!w) return 0;
        mg_disegna(w, zona, indice);
        win_sdl_pad_finto();
        SDL_Event e;
        if (!SDL_WaitEventTimeout(&e, 100)) continue;
        do {
            int su = 0, giu = 0, passo = 0, azione = 0;   /* azione: 1 conferma, 2 esci, 3 gioca */
            switch (e.type) {
            case SDL_QUIT: return fine(w, 1);
            case SDL_KEYDOWN:
                switch (e.key.keysym.sym) {
                case SDLK_UP: su = 1; break;
                case SDLK_TAB: if (in_gioco) azione = 3; else giu = 1; break;
                case SDLK_DOWN: giu = 1; break;
                case SDLK_LEFT: passo = -1; break;
                case SDLK_RIGHT: passo = 1; break;
                case SDLK_RETURN: case SDLK_KP_ENTER: case SDLK_SPACE:
                    if (e.key.keysym.sym == SDLK_RETURN && (e.key.keysym.mod & KMOD_ALT)) { win_sdl_cambia_schermo_intero(w); break; }
                    azione = 1; break;
                case SDLK_ESCAPE: azione = 2; break;
                default: break;
                }
                break;
            case SDL_CONTROLLERBUTTONDOWN:
                switch (e.cbutton.button) {
                case SDL_CONTROLLER_BUTTON_DPAD_UP: su = 1; break;
                case SDL_CONTROLLER_BUTTON_DPAD_DOWN: giu = 1; break;
                case SDL_CONTROLLER_BUTTON_DPAD_LEFT: passo = -1; break;
                case SDL_CONTROLLER_BUTTON_DPAD_RIGHT: passo = 1; break;
                case SDL_CONTROLLER_BUTTON_A: azione = 1; break;
                case SDL_CONTROLLER_BUTTON_B: case SDL_CONTROLLER_BUTTON_BACK: azione = 2; break;
                case SDL_CONTROLLER_BUTTON_START: case SDL_CONTROLLER_BUTTON_GUIDE: azione = 3; break;
                default: break;
                }
                break;
            case SDL_MOUSEMOTION: {
                static int visto;                     /* il primo movimento è solo il puntatore che si trova già lì */
                if (!visto++) break;
                int i, s, z = mg_sotto(w, e.motion.x, e.motion.y, &i, &s);
                if (z >= 0) { zona = z; indice = i; }
                break;
            }
            case SDL_MOUSEBUTTONDOWN: {
                int i, s, z = mg_sotto(w, e.button.x, e.button.y, &i, &s);
                if (z < 0) break;
                zona = z; indice = i;
                if (z == Z_GRUPPI) { mg.attuale = i; mg_conta(); }
                else if (z == Z_VOCI && i >= mg.n_voci) azione_scelta = mg.azioni[i - mg.n_voci];
                else if (z == Z_VOCI) cambia(w, mg.voci[i], e.button.button == SDL_BUTTON_RIGHT || s ? -1 : 1);
                else azione = 1;
                break;
            }
            default: break;
            }
            if (su) {
                if (zona == Z_VOCI) { if (indice > 0) indice--; else { zona = Z_GRUPPI; indice = mg.attuale; } }
                else if (zona == Z_GRUPPI) { if (indice > 0) indice--; }
                else { zona = Z_GRUPPI; indice = mg.n_gruppi - 1; }
            }
            if (giu) {
                if (zona == Z_VOCI) { if (indice < MG_RIGHE - 1) indice++; else { zona = Z_PULSANTI; indice = 0; } }
                else if (zona == Z_GRUPPI) { if (indice < mg.n_gruppi - 1) indice++; else { zona = Z_PULSANTI; indice = 0; } }
            }
            if ((su || giu) && zona == Z_GRUPPI) { mg.attuale = indice; mg_conta(); }
            if (passo) {
                if (zona == Z_VOCI && indice >= mg.n_voci) { if (passo > 0) azione_scelta = mg.azioni[indice - mg.n_voci]; }
                else if (zona == Z_VOCI) cambia(w, mg.voci[indice], passo);
                else if (zona == Z_GRUPPI && passo > 0 && MG_RIGHE) { zona = Z_VOCI; indice = 0; }
                else if (zona == Z_PULSANTI) indice = (indice + passo + n_pulsanti) % n_pulsanti;
            }
            if (azione == 2 && zona == Z_VOCI) { zona = Z_GRUPPI; indice = mg.attuale; azione = 0; }   /* indietro: dalle voci ai gruppi */
            int pulsante = -1;
            if (azione == 1) {
                if (zona == Z_GRUPPI) { mg.attuale = indice; mg_conta(); if (MG_RIGHE) { zona = Z_VOCI; indice = 0; } }
                else if (zona == Z_VOCI && indice >= mg.n_voci) azione_scelta = mg.azioni[indice - mg.n_voci];
                else if (zona == Z_VOCI) { if (e.type != SDL_MOUSEBUTTONDOWN) cambia(w, mg.voci[indice], 1); }
                else pulsante = azioni_pulsanti[indice];
            }
            if (azione_scelta >= 0) return fine(w, 100 + azione_scelta);
            if (pulsante == 0 || azione == 3 || (azione == 2 && in_gioco)) {
                win_log(in_gioco ? "Menu: si torna al gioco" : "Menu iniziale: si gioca");
                return fine(w, 0);
            }
            if (pulsante == 2) return fine(w, 2);
            if (pulsante == 1 || azione == 2) return fine(w, 1);
        } while (SDL_PollEvent(&e));
    }
}

/* --- una schermata del progetto (win_schermata) ---------------------------------------------------
 * Stessi pezzi del menu a gruppi: sfondo, titolo, barre, riquadro. A sinistra le barre e, sotto, il riquadro
 * delle scelte; a destra l'immagine; in basso i pulsanti. */
#define SC_PULSANTI 5
static struct {
    float lx, ll, y_barre, y_scelte, ph, ix, iy, il, ih, by, bx[SC_PULSANTI], bw[SC_PULSANTI], y_tab;      /* bw: ogni pulsante è largo quanto la sua scritta */
    GLuint immagine; const uint8_t *di_immagine; int serie; void *contesto;
} sc;

static void sc_disponi(SDL_Window *w, const win_schermata *s)
{
    SDL_GL_GetDrawableSize(w, &fl, &fh);
    int nt = s->n_tabella > s->righe_tabella ? s->n_tabella : s->righe_tabella;
    int righe = s->n_barre + s->n_scelte + 2 + (nt * 17 + 28) / 29;
    if (righe < 8) righe = 8;
    float u = (float)fl / 560, v = (float)fh / (150 + 29 * righe);
    if (v < u) u = v;
    if (u < 1) u = 1;
    mg.u = u; scala = u;
    mg.mx = 16 * u; mg.y0 = 62 * u; mg.bar_h = 24 * u; mg.passo = 29 * u; mg.riga = 22 * u;
    sc.lx = mg.mx;
    sc.ll = s->immagine.rgba ? fl * 0.52f - mg.mx : fl - 2 * mg.mx;
    if (sc.ll > 330 * u) sc.ll = 330 * u;
    sc.y_barre = mg.y0;
    sc.y_scelte = sc.y_barre + s->n_barre * mg.passo + (s->n_barre ? 4 * u : 0);
    sc.ph = s->n_scelte * mg.riga + 12 * u;
    sc.ix = sc.lx + sc.ll + 14 * u; sc.iy = mg.y0; sc.il = fl - sc.ix - mg.mx;
    sc.ih = sc.il * 3 / 4;
    sc.by = fh - 40 * u;
    float posto = sc.by - sc.iy - 38 * u;       /* fino ai pulsanti, con la riga sotto l'immagine */
    if (sc.ih > posto) {                        /* finestre molto larghe: la cornice resta 4:3, più piccola, a destra */
        sc.ih = posto; sc.il = posto * 4 / 3;
        sc.ix = fl - mg.mx - sc.il;
    }
    sc.y_tab = sc.y_scelte + (s->n_scelte ? sc.ph + 12 * u : 0);
}

#define SC_LUCCHETTO 24                         /* il lucchetto sta a questa distanza (in unità) a sinistra del valore */
static void sc_disegna(SDL_Window *w, const win_schermata *s, int fuoco)
{
    const win_tema *t = win_menu_tema;
    sc_disponi(w, s);
    float u = mg.u;
    GLint legata, unita, misc[4];
    glGetIntegerv(GL_ACTIVE_TEXTURE, &unita);
    glActiveTexture(GL_TEXTURE0);
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &legata);
    glGetIntegerv(GL_BLEND_SRC_RGB, &misc[0]); glGetIntegerv(GL_BLEND_DST_RGB, &misc[1]);
    glGetIntegerv(GL_BLEND_SRC_ALPHA, &misc[2]); glGetIntegerv(GL_BLEND_DST_ALPHA, &misc[3]);
    glViewport(0, 0, fl, fh);
    glMatrixMode(GL_PROJECTION); glLoadIdentity(); glOrtho(0, fl, fh, 0, -1, 1);
    glMatrixMode(GL_MODELVIEW); glLoadIdentity();
    glUseProgram(0);
    glDisable(GL_TEXTURE_2D); glDisable(GL_DEPTH_TEST); glDisable(GL_BLEND); glDisable(GL_SCISSOR_TEST);
    mi_prepara();
    mi.k = 0;
    if (mi.carattere) { mi.k = (int)(u * 0.75f + 0.5f); if (mi.k < 1) mi.k = 1; }
    mg.grande = mi.k ? 2 : 1;
    {   /* i pulsanti in basso, da destra: ora che si sa con che carattere si scrive */
        int np = s->n_pulsanti > SC_PULSANTI ? SC_PULSANTI : s->n_pulsanti;
        float x = fl - mg.mx;
        for (int b = np - 1; b >= 0; b--) {
            sc.bw[b] = mt_largo(s->pulsanti[b], mg.grande) + 24 * u;
            float minimo = (np > 4 ? 90 : 110) * u;
            if (sc.bw[b] < minimo) sc.bw[b] = minimo;
            x -= sc.bw[b];
            sc.bx[b] = x;
            x -= 10 * u;
        }
    }
    if (!s->immagine.rgba && !s->n_scelte)      /* senza immagine le barre si allargano fino alla scritta più lunga */
        for (int b = 0; b < s->n_barre; b++) {
            float l = mt_largo(s->barre[b], mg.grande) + 24 * u;
            if (l > fl - 2 * mg.mx) l = fl - 2 * mg.mx;
            if (l > sc.ll) sc.ll = l;
        }
    void *c = SDL_GL_GetCurrentContext();
    if (c != sc.contesto) { sc.contesto = c; sc.immagine = 0; sc.di_immagine = NULL; }
    if (s->immagine.rgba != sc.di_immagine || s->immagine.serie != sc.serie) {
        if (sc.immagine) glDeleteTextures(1, &sc.immagine);
        /* le immagini piccole (disegni a pixel) si ingrandiscono a pixel netti, le altre lisce */
        sc.immagine = s->immagine.rgba ? mi_texture(s->immagine.l, s->immagine.h, s->immagine.rgba, s->immagine.l > 128) : 0;
        sc.di_immagine = s->immagine.rgba; sc.serie = s->immagine.serie;
    }
    if (mi.sfondo) {
        float sl = (float)fl / t->sfondo.l, sh = (float)fh / t->sfondo.h, k = sl > sh ? sl : sh;
        float l = t->sfondo.l * k, h = t->sfondo.h * k;
        glEnable(GL_TEXTURE_2D); glBindTexture(GL_TEXTURE_2D, mi.sfondo);
        glColor3f(1, 1, 1);
        glBegin(GL_QUADS);
        glTexCoord2f(0, 0); glVertex2f(0, 0); glTexCoord2f(1, 0); glVertex2f(l, 0);
        glTexCoord2f(1, 1); glVertex2f(l, h); glTexCoord2f(0, 1); glVertex2f(0, h);
        glEnd();
        glDisable(GL_TEXTURE_2D);
    } else sfumato(0, 0, (float)fl, (float)fh, t->fondo_alto, t->fondo_basso);
    if (t->scacchi)
        for (int j = 0; j < 2; j++) for (int i = 0; fl * 0.42f + i * 6 * u < fl; i++) {
            int chiaro = (i + j) & 1;
            rettangolo(fl * 0.42f + i * 6 * u, j * 6 * u, 6 * u, 6 * u, chiaro ? 0.94f : 0.08f, chiaro ? 0.89f : 0.04f, chiaro ? 0.82f : 0.03f);
        }
    mt_testo(mg.mx + 2 * u, 12 * u + 2 * u, s->titolo, t->ombra, 2 * mg.grande);
    mt_testo(mg.mx, 12 * u, s->titolo, t->titolo, 2 * mg.grande);
    static const float BIANCO[3] = { 1, 1, 1 };
    for (int b = 0; b < s->n_barre; b++) {
        int qui = fuoco == b;
        barra(sc.lx, sc.y_barre + b * mg.passo, sc.ll, mg.bar_h, qui ? t->scelta : t->barra, qui ? t->bordo_scelta : t->bordo, s->barre[b], t->testo);
    }
    if (s->n_scelte) {
        rettangolo(sc.lx + 4 * u, sc.y_scelte + 4 * u, sc.ll, sc.ph, 0, 0, 0);
        rettangolo(sc.lx, sc.y_scelte, sc.ll, sc.ph, t->cornice[0], t->cornice[1], t->cornice[2]);
        rettangolo(sc.lx + 3 * u, sc.y_scelte + 3 * u, sc.ll - 6 * u, sc.ph - 6 * u, t->pannello[0], t->pannello[1], t->pannello[2]);
        float lv = sc.ll * 0.5f, xv = sc.lx + sc.ll - lv - 8 * u;
        for (int r = 0; r < s->n_scelte; r++) {
            const win_scelta *v = &s->scelte[r];
            float y = sc.y_scelte + 6 * u + r * mg.riga, ty = y + (mg.riga - mt_alto(1)) / 2;
            int qui = fuoco == s->n_barre + r;
            if (qui) rettangolo(sc.lx + 5 * u, y, sc.ll - 10 * u, mg.riga, t->scelta[0] * 0.55f, t->scelta[1] * 0.55f, t->scelta[2] * 0.55f);
            else if (r) rettangolo(sc.lx + 8 * u, y, sc.ll - 16 * u, u * 0.75f, t->cornice[0] * 0.4f, t->cornice[1] * 0.4f, t->cornice[2] * 0.4f);
            mt_testo(sc.lx + 12 * u, ty, v->etichetta, t->testo, 1);
            if (v->testo) {     /* un testo da scrivere: in una casella, con il cursore quando ha il fuoco */
                char con[80];
                snprintf(con, sizeof con, "%s%s", v->testo, qui && (SDL_GetTicks() / 400) % 2 == 0 ? "_" : "");
                rettangolo(xv, y + 3 * u, lv, mg.riga - 6 * u, t->pannello[0] * 0.5f, t->pannello[1] * 0.5f, t->pannello[2] * 0.5f);
                mt_testo(xv + 6 * u, ty, con, qui ? BIANCO : t->valore, 1);
                continue;
            }
            const char *nome = v->n > 0 && v->scelto >= 0 && v->scelto < v->n ? v->nomi[v->scelto] : "?";
            int fermo = v->lucchetto == 2;
            float spento[3] = { t->valore[0] * 0.5f, t->valore[1] * 0.5f, t->valore[2] * 0.5f };
            if (v->barra && v->n > 1) {     /* la barra: il fondo e la parte piena */
                float bx = xv + 14 * u, bl = lv - 28 * u, bh = mg.riga - 10 * u, pieno = bl * v->scelto / (float)(v->n - 1);
                const float *c = fermo ? spento : t->scelta;
                rettangolo(bx, y + 5 * u, bl, bh, t->pannello[0] * 0.5f, t->pannello[1] * 0.5f, t->pannello[2] * 0.5f);
                rettangolo(bx, y + 5 * u, pieno, bh, c[0] * 0.8f, c[1] * 0.8f, c[2] * 0.8f);
            }
            if (v->n > 1 && !fermo) {
                mt_testo(xv, ty, "<", t->valore, 1);
                mt_testo(xv + lv - mt_largo(">", 1), ty, ">", t->valore, 1);
            }
            mt_testo(xv + (lv - mt_largo(nome, 1)) / 2, ty, nome, fermo ? spento : qui ? BIANCO : t->valore, 1);
            if (v->lucchetto) {             /* il lucchetto, a sinistra del valore: corpo e arco (aperto: l'arco è alzato e staccato a destra) */
                const float *c = fermo ? BIANCO : spento;
                float lx = xv - SC_LUCCHETTO * u, cy = y + mg.riga / 2, su = fermo ? 0 : 3 * u;
                rettangolo(lx, cy - u, 12 * u, 8 * u, c[0], c[1], c[2]);
                rettangolo(lx + 2 * u, cy - 6 * u - su, 2 * u, 5 * u + su, c[0], c[1], c[2]);
                rettangolo(lx + 2 * u, cy - 7 * u - su, 8 * u, 2 * u, c[0], c[1], c[2]);
                rettangolo(lx + 8 * u, cy - 6 * u - su, 2 * u, fermo ? 5 * u : 3 * u, c[0], c[1], c[2]);
            }
        }
        int r = fuoco - s->n_barre;
        if (r >= 0 && r < s->n_scelte && s->scelte[r].aiuto && !s->n_tabella) {
            char righe[4][200];
            float ya = sc.y_scelte + sc.ph + 10 * u;
            int n = mg_a_capo(s->scelte[r].aiuto, sc.ll - 8 * u, righe, 4);
            if (mi.sfondo && n) rettangolo_a(sc.lx, ya - 3 * u, sc.ll, n * (mt_alto(1) + 3 * u) + 4 * u, NERO, 0.6f);
            for (int k = 0; k < n; k++) mt_ombra(sc.lx + 4 * u, ya + k * (mt_alto(1) + 3 * u), righe[k], t->aiuto, 1);
        }
    }
    if (s->n_tabella > 0) {
        /* la tabella: colonne larghe quanto serve alla scritta più lunga, più il resto diviso in parti uguali */
        enum { COLONNE = 8 };
        float riga = 17 * u, larga = (sc.immagine ? sc.ll : fl - 2 * mg.mx), alta = s->n_tabella * riga + 12 * u, lc[COLONNE] = { 0 };
        int nc = 1;
        for (int r = 0; r < s->n_tabella; r++) {
            const char *p = s->tabella[r];
            for (int c = 0; c < COLONNE && *p; c++) {
                char cella[80]; size_t n = strcspn(p, "\t");
                snprintf(cella, sizeof cella, "%.*s", (int)(n < 79 ? n : 79), p);
                float l = mt_largo(cella, 1);
                if (l > lc[c]) lc[c] = l;
                if (c + 1 > nc) nc = c + 1;
                p += n; if (*p == '\t') p++;
            }
        }
        float somma = 0;
        for (int c = 0; c < nc; c++) somma += lc[c];
        float resto = (larga - 24 * u - somma) / nc;
        if (resto < 4 * u) resto = 4 * u;
        rettangolo(sc.lx + 4 * u, sc.y_tab + 4 * u, larga, alta, 0, 0, 0);
        rettangolo(sc.lx, sc.y_tab, larga, alta, t->cornice[0], t->cornice[1], t->cornice[2]);
        rettangolo(sc.lx + 3 * u, sc.y_tab + 3 * u, larga - 6 * u, alta - 6 * u, t->pannello[0], t->pannello[1], t->pannello[2]);
        int intestazione = 1;
        for (int r = 0; r < s->n_tabella; r++) {
            const char *p = s->tabella[r];
            float y = sc.y_tab + 6 * u + r * riga, x = sc.lx + 12 * u;
            if (!*p) { intestazione = 1; continue; }
            if (intestazione) rettangolo(sc.lx + 5 * u, y, larga - 10 * u, riga, t->cornice[0] * 0.35f, t->cornice[1] * 0.35f, t->cornice[2] * 0.35f);
            else rettangolo(sc.lx + 8 * u, y, larga - 16 * u, u * 0.75f, t->cornice[0] * 0.4f, t->cornice[1] * 0.4f, t->cornice[2] * 0.4f);
            for (int c = 0; c < nc && *p; c++) {
                char cella[80]; size_t n = strcspn(p, "\t");
                snprintf(cella, sizeof cella, "%.*s", (int)(n < 79 ? n : 79), p);
                mt_testo(x, y + (riga - mt_alto(1)) / 2, cella, intestazione ? t->testo : t->valore, 1);
                x += lc[c] + resto;
                p += n; if (*p == '\t') p++;
            }
            intestazione = 0;
        }
    }
    if (sc.immagine) {
        /* la cornice ha sempre la stessa misura (tutto il riquadro, 4:3), così le schermate non si muovono
         * cambiando immagine; l'immagine ci sta dentro intera, con le sue proporzioni, in mezzo, sul nero */
        float pl = sc.il - 12 * u, ph = sc.ih - 12 * u, k = pl / s->immagine.l;
        if (s->immagine.h * k > ph) k = ph / s->immagine.h;
        float x0 = sc.ix + 6 * u, y0 = sc.iy + 6 * u;
        float l = s->immagine.l * k, h = s->immagine.h * k, x = x0 + (pl - l) / 2, y = y0 + (ph - h) / 2;
        rettangolo(x0 - 2 * u, y0 - 2 * u, pl + 8 * u, ph + 8 * u, 0, 0, 0);                 /* l'ombra */
        rettangolo(x0 - 6 * u, y0 - 6 * u, pl + 12 * u, ph + 12 * u, t->cornice[0], t->cornice[1], t->cornice[2]);
        rettangolo(x0 - 3 * u, y0 - 3 * u, pl + 6 * u, ph + 6 * u, 0, 0, 0);
        glEnable(GL_TEXTURE_2D); glBindTexture(GL_TEXTURE_2D, sc.immagine);
        glEnable(GL_BLEND); glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        glColor3f(1, 1, 1);
        glBegin(GL_QUADS);
        glTexCoord2f(0, 0); glVertex2f(x, y); glTexCoord2f(1, 0); glVertex2f(x + l, y);
        glTexCoord2f(1, 1); glVertex2f(x + l, y + h); glTexCoord2f(0, 1); glVertex2f(x, y + h);
        glEnd();
        glDisable(GL_BLEND); glDisable(GL_TEXTURE_2D);
        if (s->sotto_immagine) mt_ombra(sc.ix + (sc.il - mt_largo(s->sotto_immagine, mg.grande)) / 2, y0 + ph + 12 * u, s->sotto_immagine, t->testo, mg.grande);
    }
    if (s->sotto && !s->n_barre && !s->n_scelte && !s->n_tabella && !s->n_pulsanti) {
        /* solo un'istruzione (si aspetta un tasto, un pad, un volante): grande, sotto il titolo, si legge da lontano */
        char righe[6][200];
        float larga = fl - 2 * mg.mx, passo = mt_alto(mg.grande) + 6 * u;
        int n = mg_a_capo(s->sotto, larga / mg.grande, righe, 6);
        if (mi.sfondo && n) rettangolo_a(0, mg.y0 + 14 * u, (float)fl, n * passo + 18 * u, NERO, 0.6f);
        for (int k = 0; k < n; k++) mt_ombra(mg.mx, mg.y0 + 24 * u + k * passo, righe[k], t->testo, mg.grande);
    } else if (s->sotto) {
        char righe[3][200];
        float larga = (s->n_pulsanti ? sc.bx[0] : (float)fl) - mg.mx - 12 * u;
        int n = mg_a_capo(s->sotto, larga, righe, 3);
        if (mi.sfondo && n) rettangolo_a(mg.mx - 4 * u, sc.by - 3 * u, larga + 4 * u, n * (mt_alto(1) + 3 * u) + 4 * u, NERO, 0.6f);
        for (int k = 0; k < n; k++) mt_ombra(mg.mx, sc.by + k * (mt_alto(1) + 3 * u), righe[k], t->aiuto, 1);
    }
    for (int b = 0; b < s->n_pulsanti && b < SC_PULSANTI; b++) {
        int qui = fuoco == s->n_barre + s->n_scelte + b;
        barra(sc.bx[b], sc.by, sc.bw[b], mg.bar_h, qui ? t->scelta : t->barra, qui ? t->bordo_scelta : t->bordo, s->pulsanti[b], t->testo);
    }
    glBindTexture(GL_TEXTURE_2D, (GLuint)legata);
    glActiveTexture((GLenum)unita);
    glBlendFuncSeparate((GLenum)misc[0], (GLenum)misc[1], (GLenum)misc[2], (GLenum)misc[3]);
    SDL_GL_SwapWindow(w);
}

/* che cosa sta sotto il punto: il numero d'ordine (barre, scelte, pulsanti) o -1; *sinistra = 1 sul "<", 2 sul lucchetto */
static int sc_sotto(SDL_Window *w, const win_schermata *s, int x, int y, int *sinistra)
{
    int wl, wh;
    SDL_GetWindowSize(w, &wl, &wh);
    float fx = wl ? x * (float)fl / wl : x, fy = wh ? y * (float)fh / wh : y, u = mg.u;
    *sinistra = 0;
    if (fx >= sc.lx && fx <= sc.lx + sc.ll) {
        if (fy >= sc.y_barre && s->n_barre) {
            int b = (int)((fy - sc.y_barre) / mg.passo);
            if (b < s->n_barre && fy - sc.y_barre - b * mg.passo <= mg.bar_h) return b;
        }
        if (fy >= sc.y_scelte + 6 * u && s->n_scelte) {
            int r = (int)((fy - sc.y_scelte - 6 * u) / mg.riga);
            if (r < s->n_scelte) {
                float lv = sc.ll * 0.5f, xv = sc.lx + sc.ll - lv - 8 * u;
                *sinistra = fx >= xv - 10 * u && fx < xv + lv / 2;      /* metà sinistra del valore: indietro */
                if (s->scelte[r].lucchetto && fx >= xv - (SC_LUCCHETTO + 6) * u && fx < xv - (SC_LUCCHETTO - 16) * u) *sinistra = 2;
                return s->n_barre + r;
            }
        }
    }
    if (fy >= sc.by && fy <= sc.by + mg.bar_h)
        for (int b = 0; b < s->n_pulsanti && b < SC_PULSANTI; b++) if (fx >= sc.bx[b] && fx <= sc.bx[b] + sc.bw[b]) return s->n_barre + s->n_scelte + b;
    return -1;
}

int win_menu_schermata(win_schermata *s)
{
    SDL_Window *w = win_sdl_finestra(800, 600);
    if (!w || !win_menu_tema) return -1;
    int tutti = s->n_barre + s->n_scelte + (s->n_pulsanti > SC_PULSANTI ? SC_PULSANTI : s->n_pulsanti), visto = 0;
    if (tutti < 1 && !s->tasto && !s->pad && !s->ingresso) return -1;
    if (s->ingresso) { win_sdl_aggiorna_pad(); win_manopola_cerca_inizio(); }
    int lasciati = 0;                           /* (s->pad) gli elementi visti lasciati da quando la schermata è aperta */
    int fuoco = s->fuoco >= 0 && s->fuoco < tutti ? s->fuoco : 0;
    win_log("Schermata \"%s\": %d barre, %d scelte, %d pulsanti", s->titolo, s->n_barre, s->n_scelte, s->n_pulsanti);
    for (int r = 0; r < s->n_scelte; r++) if (s->scelte[r].testo) { SDL_StartTextInput(); break; }
    for (;;) {
        w = win_sdl_finestra(800, 600);
        if (!w) return -1;
        if (s->ogni_giro) { win_sdl_aggiorna_pad(); s->ogni_giro(s); }
        sc_disegna(w, s, fuoco);
        win_sdl_pad_finto();
        if (s->ingresso) {      /* aspetta un ingresso di un joystick qualsiasi: niente altro conta, solo Esc */
            win_sdl_aggiorna_pad();
            if (win_manopola_cerca(s->ingresso_cosa, s->ingresso_corsa, SDL_GetTicks(), s->ingresso)) {
                SDL_FlushEvents(SDL_CONTROLLERBUTTONDOWN, SDL_CONTROLLERBUTTONUP);     /* lo stesso pulsante non deve scegliere nella schermata dopo */
                return fine(w, 0);
            }
        }
        if (s->pad) {           /* aspetta un elemento del pad: conta solo se prima lo si è visto lasciato */
            win_sdl_aggiorna_pad();
            for (int k = 0; k < WIN_PAD_ELEMENTI; k++) {
                double v = win_pad_elemento(k);
                if (v < 0.3) lasciati |= 1 << k;
                else if (v > 0.6 && (lasciati >> k & 1)) { *s->pad = k; return fine(w, 0); }
            }
        }
        SDL_Event e;
        if (!SDL_WaitEventTimeout(&e, s->pad || s->ingresso ? 15 : 100)) continue;
        do {
            if (s->ingresso) {
                if (e.type == SDL_QUIT) return fine(w, -2);
                if (e.type == SDL_KEYDOWN && !e.key.repeat && e.key.keysym.sym == SDLK_ESCAPE) return fine(w, s->indietro);
                continue;
            }
            int passo = 0, azione = 0, muovi = 0;      /* azione: 1 conferma, 2 indietro */
            if (s->pad) {       /* il pad serve a scegliere: niente fuoco, niente mouse; Esc o Guide per lasciar stare */
                if (e.type == SDL_QUIT) return fine(w, -2);
                if (e.type == SDL_CONTROLLERBUTTONDOWN && e.cbutton.button == SDL_CONTROLLER_BUTTON_GUIDE) return fine(w, s->indietro);
                if (e.type == SDL_KEYDOWN && !e.key.repeat && e.key.keysym.sym == SDLK_ESCAPE) return fine(w, s->indietro);
                continue;
            }
            win_scelta *scrive = fuoco >= s->n_barre && fuoco < s->n_barre + s->n_scelte && s->scelte[fuoco - s->n_barre].testo
                                 ? &s->scelte[fuoco - s->n_barre] : NULL;      /* la riga col fuoco è un testo */
            if (s->tasto) {     /* aspetta un tasto: niente fuoco, niente mouse */
                if (e.type == SDL_QUIT) return fine(w, -2);
                if (e.type == SDL_CONTROLLERBUTTONDOWN && e.cbutton.button == SDL_CONTROLLER_BUTTON_B) return fine(w, s->indietro);
                if (e.type != SDL_KEYDOWN || e.key.repeat) continue;
                if (e.key.keysym.sym == SDLK_ESCAPE) return fine(w, s->indietro);
                int vk = win_sdl_vk(e.key.keysym.scancode);
                if (!vk) continue;
                *s->tasto = vk;
                return fine(w, 0);
            }
            switch (e.type) {
            case SDL_QUIT: s->fuoco = fuoco; return fine(w, -2);
            case SDL_TEXTINPUT:
                if (!scrive) break;
                for (const char *p = e.text.text; *p; p++) {
                    size_t n = strlen(scrive->testo);
                    if (*p < 0x20 || *p > 0x7e || (int)n >= scrive->testo_max) continue;
                    scrive->testo[n] = *p; scrive->testo[n + 1] = 0;
                    if (s->cambiata) s->cambiata(s, fuoco - s->n_barre);
                }
                break;
            case SDL_KEYDOWN:
                if (scrive) {   /* nel testo: Backspace cancella, Invio passa alla riga dopo, lo spazio è una lettera */
                    SDL_Keycode k = e.key.keysym.sym;
                    if (k == SDLK_BACKSPACE) {
                        size_t n = strlen(scrive->testo);
                        if (n) { scrive->testo[n - 1] = 0; if (s->cambiata) s->cambiata(s, fuoco - s->n_barre); }
                        break;
                    }
                    if ((k == SDLK_RETURN && !(e.key.keysym.mod & KMOD_ALT)) || k == SDLK_KP_ENTER) { muovi = 1; break; }
                    if (k == SDLK_SPACE || k == SDLK_LEFT || k == SDLK_RIGHT) break;
                }
                switch (e.key.keysym.sym) {
                case SDLK_UP: muovi = -1; break;
                case SDLK_DOWN: case SDLK_TAB: muovi = 1; break;
                case SDLK_LEFT: passo = -1; break;
                case SDLK_RIGHT: passo = 1; break;
                case SDLK_RETURN: case SDLK_KP_ENTER: case SDLK_SPACE:
                    if (e.key.keysym.sym == SDLK_RETURN && (e.key.keysym.mod & KMOD_ALT)) { win_sdl_cambia_schermo_intero(w); break; }
                    azione = 1; break;
                case SDLK_ESCAPE: azione = 2; break;
                default: break;
                }
                break;
            case SDL_CONTROLLERBUTTONDOWN:
                switch (e.cbutton.button) {
                case SDL_CONTROLLER_BUTTON_DPAD_UP: muovi = -1; break;
                case SDL_CONTROLLER_BUTTON_DPAD_DOWN: muovi = 1; break;
                case SDL_CONTROLLER_BUTTON_DPAD_LEFT: passo = -1; break;
                case SDL_CONTROLLER_BUTTON_DPAD_RIGHT: passo = 1; break;
                case SDL_CONTROLLER_BUTTON_A: case SDL_CONTROLLER_BUTTON_START: azione = 1; break;
                case SDL_CONTROLLER_BUTTON_B: case SDL_CONTROLLER_BUTTON_BACK: azione = 2; break;
                default: break;
                }
                break;
            case SDL_MOUSEMOTION: {
                if (!visto++) break;                  /* il primo movimento è solo il puntatore che si trova già lì */
                int sin, z = sc_sotto(w, s, e.motion.x, e.motion.y, &sin);
                if (z >= 0) fuoco = z;
                break;
            }
            case SDL_MOUSEBUTTONDOWN: {
                int sin, z = sc_sotto(w, s, e.button.x, e.button.y, &sin);
                if (z < 0) break;
                fuoco = z;
                if (z >= s->n_barre && z < s->n_barre + s->n_scelte) {
                    if (sin == 2) azione = 1;       /* sul lucchetto: come Invio */
                    else if (!s->scelte[z - s->n_barre].testo) passo = e.button.button == SDL_BUTTON_RIGHT || sin ? -1 : 1;
                }
                else azione = 1;
                break;
            }
            default: break;
            }
            if (muovi) fuoco = (fuoco + muovi + tutti) % tutti;
            int r = fuoco - s->n_barre, e_scelta = r >= 0 && r < s->n_scelte;
            if (azione == 1 && e_scelta && s->scelte[r].lucchetto) { if (s->conferma) s->conferma(s, r); passo = 0; azione = 0; }
            if (azione == 1 && e_scelta) { passo = 1; azione = 0; }
            if (e_scelta && (s->scelte[r].testo || s->scelte[r].lucchetto == 2)) passo = 0;
            if (passo && e_scelta && s->scelte[r].n > 1) {
                win_scelta *v = &s->scelte[r];
                int prima = v->scelto;
                if (v->barra) { v->scelto += passo; if (v->scelto < 0) v->scelto = 0; if (v->scelto >= v->n) v->scelto = v->n - 1; }
                else v->scelto = (v->scelto + passo + v->n) % v->n;
                if (s->cambiata && v->scelto != prima) s->cambiata(s, r);
            } else if (passo && fuoco >= s->n_barre + s->n_scelte) {
                int np = tutti - s->n_barre - s->n_scelte, b = fuoco - s->n_barre - s->n_scelte;
                fuoco = s->n_barre + s->n_scelte + (b + passo + np) % np;
            }
            if (azione == 1) { s->fuoco = fuoco; return fine(w, fuoco < s->n_barre ? fuoco : fuoco - s->n_scelte); }
            if (azione == 2 && s->indietro >= 0) { s->fuoco = fuoco; return fine(w, s->indietro); }
        } while (SDL_PollEvent(&e));
    }
}

static int menu(void)
{
    if (win_menu_tema) return menu_a_gruppi();
    SDL_Window *w = win_sdl_finestra(800, 600);
    if (!w) { win_log("Menu iniziale: nessuna finestra, si parte subito"); return 0; }
    disponi(w);
    int scelta = win_n_voci, n = win_n_voci + n_pulsanti;      /* si parte da "Gioca" */
    win_log("Menu%s: %d voci", in_gioco ? " durante il gioco" : " iniziale", win_n_voci);
    for (;;) {
        w = win_sdl_finestra(800, 600);           /* può essere rifatta (antialias cambiato) */
        if (!w) return 0;
        disegna(w, scelta);
        win_sdl_pad_finto();
        SDL_Event e;
        if (!SDL_WaitEventTimeout(&e, 100)) continue;
        do {
            int azione = 0, passo = 0;                /* azione: 1 conferma, 2 esci, 3 gioca */
            switch (e.type) {
            case SDL_QUIT: return fine(w, 1);
            case SDL_KEYDOWN:
                switch (e.key.keysym.sym) {
                case SDLK_UP: scelta = (scelta + n - 1) % n; break;
                case SDLK_TAB:
                    if (in_gioco) { azione = 3; break; }
                    scelta = (scelta + 1) % n; break;
                case SDLK_DOWN: scelta = (scelta + 1) % n; break;
                case SDLK_LEFT: passo = -1; break;
                case SDLK_RIGHT: passo = 1; break;
                case SDLK_RETURN: case SDLK_KP_ENTER: case SDLK_SPACE:
                    if (e.key.keysym.sym == SDLK_RETURN && (e.key.keysym.mod & KMOD_ALT)) {
                        win_sdl_cambia_schermo_intero(w);
                        break;
                    }
                    azione = 1; break;
                case SDLK_ESCAPE: azione = 2; break;
                default: break;
                }
                break;
            case SDL_CONTROLLERBUTTONDOWN:
                switch (e.cbutton.button) {
                case SDL_CONTROLLER_BUTTON_DPAD_UP: scelta = (scelta + n - 1) % n; break;
                case SDL_CONTROLLER_BUTTON_DPAD_DOWN: scelta = (scelta + 1) % n; break;
                case SDL_CONTROLLER_BUTTON_DPAD_LEFT: passo = -1; break;
                case SDL_CONTROLLER_BUTTON_DPAD_RIGHT: passo = 1; break;
                case SDL_CONTROLLER_BUTTON_A: azione = 1; break;
                case SDL_CONTROLLER_BUTTON_B: case SDL_CONTROLLER_BUTTON_BACK: azione = 2; break;
                case SDL_CONTROLLER_BUTTON_START: case SDL_CONTROLLER_BUTTON_GUIDE: azione = 3; break;
                default: break;
                }
                break;
            case SDL_MOUSEMOTION: {
                /* il primo movimento è solo il puntatore che si trova già lì: non sceglie niente */
                static int visto;
                if (!visto++) break;
                int r = riga_sotto(w, e.motion.x, e.motion.y);
                if (r >= 0) scelta = r;
                break;
            }
            case SDL_MOUSEBUTTONDOWN: {
                int r = riga_sotto(w, e.button.x, e.button.y);
                if (r < 0) break;
                scelta = r;
                if (r < win_n_voci) passo = e.button.button == SDL_BUTTON_RIGHT || su_freccia_sinistra(w, e.button.x, r) ? -1 : 1;
                else azione = 1;
                break;
            }
            default: break;
            }
            if (passo && scelta < win_n_voci) cambia(w, scelta, passo);
            if (azione == 1 && scelta < win_n_voci) cambia(w, scelta, 1);
            int pulsante = azione == 1 && scelta >= win_n_voci ? azioni_pulsanti[scelta - win_n_voci] : -1;
            if (pulsante == 0 || azione == 3 || (azione == 2 && in_gioco)) {
                win_log(in_gioco ? "Menu: si torna al gioco" : "Menu iniziale: si gioca");
                return fine(w, 0);
            }
            if (pulsante == 2) return fine(w, 2);
            if (pulsante == 1 || azione == 2) return fine(w, 1);
        } while (SDL_PollEvent(&e));
    }
}

/* --- pagina di importazione dei dati (win_pagina_importa) ----------------------------------------
 * Righe: i dischi trovati da soli (win_cerca_sorgenti), "Browse..." (un piccolo esploratore di
 * cartelle che mostra solo cartelle, immagini .cue .iso .bin .img e .zip), un percorso da scrivere.
 * Si può anche trascinare sulla finestra una cartella o un'immagine. Durante la copia: barra
 * dell'avanzamento, Esc la ferma. */
#include <dirent.h>
#include <strings.h>
#include <sys/stat.h>

#define MAX_TROVATI 8
#define MAX_ELENCO 1024

typedef struct { char nome[256]; int cartella; } voce_elenco;

static struct {
    const char *dati;
    char trovati[MAX_TROVATI][1024];
    int n_trovati;
    char scritto[1024];           /* percorso scritto a mano */
    char messaggio[600];
    int esito;                    /* 0 niente, 1 riuscito, -1 errore */
    /* esploratore */
    int esplora;
    char qui[1024];
    voce_elenco *elenco;
    int n_elenco, primo;
    int file_scelto;              /* l'ultima riga scelta dell'elenco, se è un file (-1 se no) */
    SDL_Window *w;
} pg;

static int e_immagine(const char *n)
{
    static const char *code[] = { ".cue", ".iso", ".bin", ".img", ".zip" };
    size_t l = strlen(n);
    for (int k = 0; k < 5; k++) if (l > 4 && !strcasecmp(n + l - 4, code[k])) return 1;
    return 0;
}

static int confronta_voci(const void *a, const void *b)
{
    const voce_elenco *x = a, *y = b;
    if (!strcmp(x->nome, "..")) return -1;
    if (!strcmp(y->nome, "..")) return 1;
    if (x->cartella != y->cartella) return y->cartella - x->cartella;
    return strcasecmp(x->nome, y->nome);
}

static void leggi_qui(void)
{
    if (!pg.elenco) pg.elenco = malloc(sizeof(voce_elenco) * MAX_ELENCO);
    pg.n_elenco = 0; pg.primo = 0; pg.file_scelto = -1;
#ifdef _WIN32
    if (!pg.qui[0]) {                              /* sopra le radici: le unità */
        for (char l = 'C'; l <= 'Z'; l++) {
            char p[4] = { l, ':', '/', 0 };
            struct stat st;
            if (!stat(p, &st)) { snprintf(pg.elenco[pg.n_elenco].nome, 256, "%c:", l); pg.elenco[pg.n_elenco++].cartella = 1; }
        }
        return;
    }
    if (1) { strcpy(pg.elenco[0].nome, ".."); pg.elenco[0].cartella = 1; pg.n_elenco = 1; }
#else
    if (strcmp(pg.qui, "/")) { strcpy(pg.elenco[0].nome, ".."); pg.elenco[0].cartella = 1; pg.n_elenco = 1; }
#endif
    DIR *d = opendir(pg.qui);
    struct dirent *e;
    while (d && (e = readdir(d)) && pg.n_elenco < MAX_ELENCO) {
        if (e->d_name[0] == '.') continue;
        char p[1300];
        struct stat st;
        size_t lq = strlen(pg.qui);
        snprintf(p, sizeof p, "%s%s%s", pg.qui, lq && pg.qui[lq - 1] == '/' ? "" : "/", e->d_name);
        if (stat(p, &st)) continue;
        int c = S_ISDIR(st.st_mode);
        if (!c && !e_immagine(e->d_name)) continue;
        snprintf(pg.elenco[pg.n_elenco].nome, 256, "%s", e->d_name);
        pg.elenco[pg.n_elenco++].cartella = c;
    }
    if (d) closedir(d);
    qsort(pg.elenco, (size_t)pg.n_elenco, sizeof(voce_elenco), confronta_voci);
}

static void entra(const char *nome)
{
#ifdef _WIN32
    for (char *c = pg.qui; *c; c++) if (*c == '\\') *c = '/';
    if (!pg.qui[0]) { snprintf(pg.qui, sizeof pg.qui, "%s/", nome); leggi_qui(); return; }     /* un'unità */
    if (!strcmp(nome, "..")) {
        size_t l = strlen(pg.qui);
        if (l <= 3 && pg.qui[1] == ':') { pg.qui[0] = 0; leggi_qui(); return; }              /* da C:/ alle unità */
        if (l && pg.qui[l - 1] == '/') pg.qui[--l] = 0;
        char *b = strrchr(pg.qui, '/');
        if (b) b[b - pg.qui == 2 ? 1 : 0] = 0;                                              /* C:/Users -> C:/ */
        leggi_qui();
        return;
    }
#endif
    if (!strcmp(nome, "..")) {
        char *b = strrchr(pg.qui, '/');
        if (b && b != pg.qui) *b = 0; else strcpy(pg.qui, "/");
    } else {
        size_t l = strlen(pg.qui);
        snprintf(pg.qui + l, sizeof pg.qui - l, "%s%s", pg.qui[l - 1] == '/' ? "" : "/", nome);
    }
    leggi_qui();
}

/* Disposizione comune della pagina */
static float p_riga, p_marg, p_y0;
static int p_righe_visibili;
static void disponi_pagina(SDL_Window *w)
{
    SDL_GL_GetDrawableSize(w, &fl, &fh);
    scala = (float)fh / (22 * 19.0f);
    if (scala > (float)fl / 560) scala = (float)fl / 560;
    if (scala < 1) scala = 1;
    p_riga = 18 * scala; p_marg = 20 * scala; p_y0 = 4.4f * p_riga;
    p_righe_visibili = (int)((fh - p_y0 - 5.5f * p_riga) / p_riga);
    if (p_righe_visibili < 3) p_righe_visibili = 3;
    l_pulsante = 150 * scala;
    y_pulsanti = fh - 2.2f * p_riga;
}

static void inizia_disegno(const char *titolo, const char *sotto)
{
    glViewport(0, 0, fl, fh);
    glMatrixMode(GL_PROJECTION); glLoadIdentity(); glOrtho(0, fl, fh, 0, -1, 1);
    glMatrixMode(GL_MODELVIEW); glLoadIdentity();
    glUseProgram(0);
    glDisable(GL_TEXTURE_2D); glDisable(GL_DEPTH_TEST); glDisable(GL_BLEND); glDisable(GL_SCISSOR_TEST);
    glClearColor(0.08f, 0.09f, 0.11f, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    testo((fl - larghezza_testo(titolo)) / 2, p_riga * 0.8f, titolo, 1, 0.85f, 0.3f);
    if (sotto) {
        char righe[2][200];
        int n = a_capo(sotto, fl - 2 * p_marg, righe, 2);
        for (int k = 0; k < n; k++) testo((fl - larghezza_testo(righe[k])) / 2, p_riga * (1.9f + k), righe[k], 0.6f, 0.65f, 0.7f);
    }
}

/* Un testo troppo lungo si accorcia da sinistra ("...fine del percorso"). */
static void testo_largo(float x, float y, const char *s, float largo, float r, float g, float b)
{
    if (larghezza_testo(s) <= largo) { testo(x, y, s, r, g, b); return; }
    char t[1100];
    const char *p = s;
    while (*p) {
        snprintf(t, sizeof t, "...%s", p);
        if (larghezza_testo(t) <= largo) break;
        p++;
        while ((*p & 0xc0) == 0x80) p++;
    }
    testo(x, y, t, r, g, b);
}

static void pulsanti_pagina(const char **nomi, int n, int scelto, int *attivi)
{
    float tutto = n * l_pulsante + (n - 1) * 20 * scala;
    for (int b = 0; b < n; b++) {
        float x = (fl - tutto) / 2 + b * (l_pulsante + 20 * scala);
        int su = scelto == b, spento = attivi && !attivi[b];
        rettangolo(x, y_pulsanti - 3 * scala, l_pulsante, p_riga + 2 * scala, su ? 0.85f : 0.2f, su ? 0.6f : 0.22f, su ? 0.15f : 0.28f);
        float c = spento ? 0.45f : su ? 0.05f : 0.9f;
        testo(x + (l_pulsante - larghezza_testo(nomi[b])) / 2, y_pulsanti, nomi[b], c, c, c);
    }
}

static int pulsante_sotto(int n, float fx, float fy)
{
    if (fy < y_pulsanti - 3 * scala || fy > y_pulsanti + p_riga) return -1;
    float tutto = n * l_pulsante + (n - 1) * 20 * scala;
    for (int b = 0; b < n; b++) {
        float x = (fl - tutto) / 2 + b * (l_pulsante + 20 * scala);
        if (fx >= x && fx <= x + l_pulsante) return b;
    }
    return -1;
}

static void coordinate(SDL_Window *w, int x, int y, float *fx, float *fy)
{
    int wl, wh;
    SDL_GetWindowSize(w, &wl, &wh);
    *fx = wl ? x * (float)fl / wl : x; *fy = wh ? y * (float)fh / wh : y;
}

/* Avanzamento durante la copia: ridisegna e guarda se si preme Esc. */
static int disegna_avanzamento(const char *cosa, double frazione, void *u)
{
    static uint32_t ultimo;
    (void)u;
    uint32_t ora = SDL_GetTicks();
    if (ora - ultimo < 50 && frazione < 1) return 0;
    ultimo = ora;
    SDL_Event e;
    int ferma = 0;
    while (SDL_PollEvent(&e)) {
        if (e.type == SDL_QUIT) ferma = 1;
        if (e.type == SDL_KEYDOWN && e.key.keysym.sym == SDLK_ESCAPE) ferma = 1;
        if (e.type == SDL_CONTROLLERBUTTONDOWN && e.cbutton.button == SDL_CONTROLLER_BUTTON_B) ferma = 1;
    }
    disponi_pagina(pg.w);
    inizia_disegno("Importing game data", "Esc stops the import");
    char t[200];
    snprintf(t, sizeof t, "Copying %s... %d%%", cosa ? cosa : "", (int)(frazione * 100));
    float y = fh / 2.0f - p_riga;
    testo((fl - larghezza_testo(t)) / 2, y, t, 0.9f, 0.9f, 0.9f);
    float l = fl - 4 * p_marg;
    rettangolo(2 * p_marg, y + 1.5f * p_riga, l, p_riga, 0.2f, 0.22f, 0.28f);
    rettangolo(2 * p_marg, y + 1.5f * p_riga, l * (float)(frazione > 1 ? 1 : frazione), p_riga, 0.85f, 0.6f, 0.15f);
    SDL_GL_SwapWindow(pg.w);
    return ferma;
}

int win_pagina_attesa(const char *titolo, const char *cosa, double frazione)
{
    static uint32_t ultimo;
    SDL_Window *w = win_sdl_finestra(800, 600);
    if (!w) return 0;
    uint32_t ora = SDL_GetTicks();
    if (ora - ultimo < 50 && frazione < 1) return 0;
    ultimo = ora;
    SDL_Event e;
    int chiudi = 0;
    while (SDL_PollEvent(&e)) if (e.type == SDL_QUIT) chiudi = 1;
    disponi_pagina(w);
    inizia_disegno(titolo, "This is needed only once");
    char t[200];
    snprintf(t, sizeof t, "%s... %d%%", cosa ? cosa : "", (int)(frazione * 100));
    float y = fh / 2.0f - p_riga;
    testo((fl - larghezza_testo(t)) / 2, y, t, 0.9f, 0.9f, 0.9f);
    float l = fl - 4 * p_marg;
    rettangolo(2 * p_marg, y + 1.5f * p_riga, l, p_riga, 0.2f, 0.22f, 0.28f);
    rettangolo(2 * p_marg, y + 1.5f * p_riga, l * (float)(frazione > 1 ? 1 : frazione), p_riga, 0.85f, 0.6f, 0.15f);
    SDL_GL_SwapWindow(w);
    return chiudi;
}

static void importa(const char *origine)
{
    win_log("Importazione da %s", origine);
    int r = win_importa_da(origine, pg.dati, disegna_avanzamento, NULL, pg.messaggio, sizeof pg.messaggio);
    pg.esito = r ? -1 : 1;
    win_log("Importazione: %s", pg.messaggio);
    pg.esplora = 0;
    pg.n_trovati = win_cerca_sorgenti(pg.trovati, MAX_TROVATI);
}

int win_pagina_importa(const char *dati, int obbligatoria)
{
    SDL_Window *w = win_sdl_finestra(800, 600);
    if (!w) {
        fprintf(stderr, "Mancano i dati del programma in %s. Importali con: --importa CARTELLA_O_IMMAGINE_DEL_CD\n", dati);
        return 1;
    }
    memset(&pg, 0, sizeof pg);
    pg.dati = dati; pg.w = w;
    pg.n_trovati = win_cerca_sorgenti(pg.trovati, MAX_TROVATI);
#ifdef _WIN32
    const char *casa = getenv("USERPROFILE");
#else
    const char *casa = getenv("HOME");
#endif
    snprintf(pg.qui, sizeof pg.qui, "%s", casa ? casa : "/");
    if (!obbligatoria && win_dati_presenti(dati)) {
        snprintf(pg.messaggio, sizeof pg.messaggio, "The game data is already imported%s. Importing again replaces it.",
                 win_musica_presente(dati) ? ", music included" : " (no CD music yet)");
    }
    int scelta = 0;
    SDL_EventState(SDL_DROPFILE, SDL_ENABLE);
    SDL_StartTextInput();
    win_log("Pagina di importazione (%s)", dati);
    for (;;) {
        w = win_sdl_finestra(800, 600);
        pg.w = w;
        disponi_pagina(w);
        int pronti = win_dati_presenti(dati);
        /* righe: trovati, Browse, percorso scritto; poi pulsanti */
        int n_righe = pg.esplora ? pg.n_elenco : pg.n_trovati + 2;
        int n_puls = 2, n = n_righe + n_puls;
        int attivi[2] = { pg.esplora ? 1 : pronti, 1 };
        const char *nomi_p[2];
        if (pg.esplora) { nomi_p[0] = "Use this folder"; nomi_p[1] = "Cancel"; }
        else { nomi_p[0] = obbligatoria ? "Continue" : "Back"; nomi_p[1] = "Quit"; }
        if (!pg.esplora && !obbligatoria) attivi[0] = 1;
        if (scelta >= n) scelta = n - 1;
        if (scelta < 0) scelta = 0;
        /* Nell'esploratore il primo pulsante importa il file evidenziato, se l'ultima riga scelta è un file
         * (un .cue, una .iso, uno zip...), altrimenti la cartella in cui si è: passando al pulsante col
         * mouse o con le frecce la scelta resta quella. */
        if (pg.esplora && scelta < n_righe) pg.file_scelto = pg.elenco[scelta].cartella ? -1 : scelta;
        if (pg.esplora && pg.file_scelto >= pg.n_elenco) pg.file_scelto = -1;
        if (pg.esplora && pg.file_scelto >= 0) nomi_p[0] = "Import this file";
        /* disegno */
        if (pg.esplora) {
            inizia_disegno("Choose the CD, a folder, a disc image or a zip", NULL);
            testo_largo(p_marg, p_riga * 1.9f, pg.qui, fl - 2 * p_marg, 0.6f, 0.65f, 0.7f);
            if (scelta < n_righe) {
                if (scelta < pg.primo) pg.primo = scelta;
                if (scelta >= pg.primo + p_righe_visibili) pg.primo = scelta - p_righe_visibili + 1;
            }
            for (int k = 0; k < p_righe_visibili && pg.primo + k < pg.n_elenco; k++) {
                int i = pg.primo + k;
                float y = p_y0 + k * p_riga;
                if (i == scelta) rettangolo(p_marg * 0.5f, y - 2 * scala, fl - p_marg, p_riga, 0.18f, 0.22f, 0.32f);
                char t[300];
                snprintf(t, sizeof t, "%s%s", pg.elenco[i].nome, pg.elenco[i].cartella && strcmp(pg.elenco[i].nome, "..") ? "/" : "");
                testo_largo(p_marg, y, t, fl - 2 * p_marg, pg.elenco[i].cartella ? 0.9f : 1.0f, pg.elenco[i].cartella ? 0.9f : 0.85f, pg.elenco[i].cartella ? 0.9f : 0.3f);
            }
            if (!pg.n_elenco) testo(p_marg, p_y0, "(empty)", 0.6f, 0.6f, 0.6f);
            testo(p_marg, y_pulsanti - 2 * p_riga, "Enter opens a folder or imports an image. Backspace: up one folder.", 0.6f, 0.65f, 0.7f);
        } else {
            char sotto[300];
            snprintf(sotto, sizeof sotto, "The game files come from your own CD%s%s", win_importa.versione ? ": " : ".", win_importa.versione ? win_importa.versione : "");
            inizia_disegno("Import game data", sotto);
            for (int k = 0; k < n_righe; k++) {
                float y = p_y0 + k * p_riga;
                if (k == scelta) rettangolo(p_marg * 0.5f, y - 2 * scala, fl - p_marg, p_riga, 0.18f, 0.22f, 0.32f);
                char t[1200];
                if (k < pg.n_trovati) snprintf(t, sizeof t, "Import from %s", pg.trovati[k]);
                else if (k == pg.n_trovati) snprintf(t, sizeof t, "Browse for the CD, a folder, a disc image or a zip...");
                else snprintf(t, sizeof t, "Path: %s%s", pg.scritto, k == scelta && (SDL_GetTicks() / 500) % 2 ? "_" : "");
                testo_largo(p_marg, y, t, fl - 2 * p_marg, 0.9f, 0.9f, 0.9f);
            }
            if (!pg.n_trovati)
                testo(p_marg, p_y0 + (n_righe + 0.3f) * p_riga, "No game CD found among the mounted discs.", 0.6f, 0.65f, 0.7f);
            char righe[4][200];
            const char *aiuto = "You can also drop a folder or a .cue, .iso, .bin or .zip file onto this window. "
                                "A BIN/CUE image or the real CD also gives the CD music.";
            int na = a_capo(aiuto, fl - 2 * p_marg, righe, 2);
            float ya = y_pulsanti - 5.2f * p_riga;
            for (int k = 0; k < na; k++) testo(p_marg, ya + k * p_riga, righe[k], 0.6f, 0.65f, 0.7f);
            if (pg.messaggio[0]) {
                int nm = a_capo(pg.messaggio, fl - 2 * p_marg, righe, 2);
                for (int k = 0; k < nm; k++)
                    testo(p_marg, ya + (na + 0.4f + k) * p_riga, righe[k], pg.esito < 0 ? 1.0f : pg.esito > 0 ? 0.5f : 0.8f, pg.esito < 0 ? 0.45f : pg.esito > 0 ? 0.95f : 0.8f, pg.esito < 0 ? 0.4f : pg.esito > 0 ? 0.5f : 0.8f);
            }
        }
        pulsanti_pagina(nomi_p, n_puls, scelta - n_righe, attivi);
        SDL_GL_SwapWindow(w);

        SDL_Event e;
        if (!SDL_WaitEventTimeout(&e, 250)) continue;
        do {
            int attiva = 0, indietro = 0;
            switch (e.type) {
            case SDL_QUIT: SDL_StopTextInput(); return fine(w, 1);
            case SDL_DROPFILE:
                importa(e.drop.file);
                SDL_free(e.drop.file);
                scelta = 0;
                break;
            case SDL_TEXTINPUT:
                if (!pg.esplora) {
                    scelta = pg.n_trovati + 1;                /* scrivendo si va nel campo del percorso */
                    size_t l = strlen(pg.scritto);
                    snprintf(pg.scritto + l, sizeof pg.scritto - l, "%s", e.text.text);
                }
                break;
            case SDL_KEYDOWN:
                switch (e.key.keysym.sym) {
                case SDLK_UP: scelta = (scelta + n - 1) % n; break;
                case SDLK_DOWN: case SDLK_TAB: scelta = (scelta + 1) % n; break;
                case SDLK_PAGEUP: if (pg.esplora) scelta = scelta > p_righe_visibili ? scelta - p_righe_visibili : 0; break;
                case SDLK_PAGEDOWN: if (pg.esplora) scelta = scelta + p_righe_visibili < n_righe ? scelta + p_righe_visibili : n_righe - 1; break;
                case SDLK_RETURN: case SDLK_KP_ENTER:
                    if (e.key.keysym.mod & KMOD_ALT) {
                        win_sdl_cambia_schermo_intero(w);
                        break;
                    }
                    attiva = 1; break;
                case SDLK_BACKSPACE:
                    if (pg.esplora) { entra(".."); scelta = 0; }
                    else if (scelta == pg.n_trovati + 1) {
                        size_t l = strlen(pg.scritto);
                        while (l && (pg.scritto[l - 1] & 0xc0) == 0x80) l--;
                        if (l) pg.scritto[l - 1] = 0;
                    }
                    break;
                case SDLK_v:
                    if ((e.key.keysym.mod & KMOD_CTRL) && SDL_HasClipboardText() && !pg.esplora) {
                        scelta = pg.n_trovati + 1;
                        char *c = SDL_GetClipboardText();
                        size_t l = strlen(pg.scritto);
                        snprintf(pg.scritto + l, sizeof pg.scritto - l, "%s", c);
                        SDL_free(c);
                    }
                    break;
                case SDLK_ESCAPE: indietro = 1; break;
                default: break;
                }
                break;
            case SDL_CONTROLLERBUTTONDOWN:
                switch (e.cbutton.button) {
                case SDL_CONTROLLER_BUTTON_DPAD_UP: scelta = (scelta + n - 1) % n; break;
                case SDL_CONTROLLER_BUTTON_DPAD_DOWN: scelta = (scelta + 1) % n; break;
                case SDL_CONTROLLER_BUTTON_A: attiva = 1; break;
                case SDL_CONTROLLER_BUTTON_B: indietro = 1; break;
                default: break;
                }
                break;
            case SDL_MOUSEWHEEL:
                if (pg.esplora) {
                    pg.primo -= e.wheel.y * 3;
                    if (pg.primo > pg.n_elenco - p_righe_visibili) pg.primo = pg.n_elenco - p_righe_visibili;
                    if (pg.primo < 0) pg.primo = 0;
                    if (scelta < n_righe && (scelta < pg.primo || scelta >= pg.primo + p_righe_visibili)) scelta = pg.primo;
                }
                break;
            case SDL_MOUSEBUTTONDOWN: {
                float fx, fy;
                coordinate(w, e.button.x, e.button.y, &fx, &fy);
                int b = pulsante_sotto(n_puls, fx, fy), r = -1;
                if (b >= 0) r = n_righe + b;
                else if (fy >= p_y0 - 2 * scala) {
                    int k = (int)((fy - p_y0 + 2 * scala) / p_riga);
                    if (pg.esplora) { if (k < p_righe_visibili && pg.primo + k < n_righe) r = pg.primo + k; }
                    else if (k < n_righe) r = k;
                }
                if (r < 0) break;
                /* un clic sceglie; un clic su quella già scelta (o su un pulsante) la apre */
                if (r == scelta || r >= n_righe || (!pg.esplora && r != pg.n_trovati + 1)) attiva = 1;
                scelta = r;
                break;
            }
            default: break;
            }
            if (indietro) {
                if (pg.esplora) { pg.esplora = 0; scelta = pg.n_trovati; }
                else if (!obbligatoria) { SDL_StopTextInput(); return fine(w, 0); }
                else { SDL_StopTextInput(); return fine(w, 1); }
            }
            if (!attiva) continue;
            if (scelta >= n_righe) {                       /* pulsanti */
                int b = scelta - n_righe;
                if (pg.esplora) {
                    if (b == 0 && pg.file_scelto >= 0) {
                        char p[1300];
                        size_t lq = strlen(pg.qui);
                        snprintf(p, sizeof p, "%s%s%s", pg.qui, lq && pg.qui[lq - 1] == '/' ? "" : "/",
                                 pg.elenco[pg.file_scelto].nome);
                        importa(p);
                    } else if (b == 0) importa(pg.qui);
                    else { pg.esplora = 0; scelta = pg.n_trovati; }
                } else if (b == 0) {
                    if (!obbligatoria || win_dati_presenti(dati)) { SDL_StopTextInput(); return fine(w, 0); }
                    pg.esito = -1;
                    snprintf(pg.messaggio, sizeof pg.messaggio, "The game data is not imported yet.");
                } else { SDL_StopTextInput(); return fine(w, 1); }
            } else if (pg.esplora) {
                voce_elenco *v = &pg.elenco[scelta];
                if (v->cartella) { char nome[256]; snprintf(nome, sizeof nome, "%s", v->nome); entra(nome); scelta = 0; }
                else {
                    char p[1300];
                    size_t lq = strlen(pg.qui);
                    snprintf(p, sizeof p, "%s%s%s", pg.qui, lq && pg.qui[lq - 1] == '/' ? "" : "/", v->nome);
                    importa(p);
                }
            } else if (scelta < pg.n_trovati) importa(pg.trovati[scelta]);
            else if (scelta == pg.n_trovati) { pg.esplora = 1; leggi_qui(); scelta = 0; }
            else if (pg.scritto[0]) {
                char p[1100];
                if (pg.scritto[0] == '~' && casa) snprintf(p, sizeof p, "%s%s", casa, pg.scritto + 1);
                else snprintf(p, sizeof p, "%s", pg.scritto);
                importa(p);
            }
            if (pg.esito > 0 && obbligatoria && win_dati_presenti(dati)) scelta = (pg.esplora ? pg.n_elenco : pg.n_trovati + 2);
        } while (SDL_PollEvent(&e));
    }
}

/* --- pagina del progetto (win_pagina) -------------------------------------------------------------
 * Testo in righe e colonne più una fila di pulsanti. La chiama winfinto_sdl.c con il programma fermo.
 * Rende il pulsante scelto, o -2 se la finestra è stata chiusa. */
#define PAGINA_COLONNE 8
static int spezza_colonne(const char *riga, char celle[PAGINA_COLONNE][120])
{
    int n = 0;
    while (n < PAGINA_COLONNE) {
        const char *fine = strchr(riga, '\t');
        size_t l = fine ? (size_t)(fine - riga) : strlen(riga);
        if (l > 119) l = 119;
        memcpy(celle[n], riga, l); celle[n][l] = 0;
        n++;
        if (!fine) break;
        riga = fine + 1;
    }
    return n;
}

int win_menu_pagina(const char *titolo, const char *sotto, const char *const *righe, int n_righe,
                    const char *const *pulsanti, int n_pulsanti)
{
    SDL_Window *w = win_sdl_finestra(800, 600);
    if (!w || n_pulsanti < 1) return -1;
    if (n_pulsanti > 4) n_pulsanti = 4;
    int scelta = 0, visto = 0;
    win_log("Pagina \"%s\": %d righe, %d pulsanti", titolo, n_righe, n_pulsanti);
    for (;;) {
        w = win_sdl_finestra(800, 600);
        if (!w) return -1;
        disponi_pagina(w);
        if (n_pulsanti * l_pulsante + (n_pulsanti - 1) * 20 * scala > fl - 2 * p_marg)       /* stanno tutti */
            l_pulsante = (fl - 2 * p_marg - (n_pulsanti - 1) * 20 * scala) / n_pulsanti;
        inizia_disegno(titolo, sotto);
        /* larghezza di ogni colonna: la cella più larga */
        float largo[PAGINA_COLONNE] = { 0 };
        char celle[PAGINA_COLONNE][120];
        for (int k = 0; k < n_righe; k++) {
            const char *r = righe[k];
            if (*r == '*' || *r == '#') r++;
            int n = spezza_colonne(r, celle);
            if (n < 2) continue;                              /* una riga senza colonne non le allarga */
            for (int c = 0; c < n; c++) { float l = larghezza_testo(celle[c]); if (l > largo[c]) largo[c] = l; }
        }
        float x0 = 2 * p_marg;                                /* tutto allineato a sinistra, un po' rientrato */
        for (int k = 0; k < n_righe; k++) {
            const char *r = righe[k];
            float y = p_y0 + k * p_riga, cr = 0.9f, cg = 0.9f, cb = 0.9f;
            if (y + p_riga > y_pulsanti - 0.6f * p_riga) break;          /* non sopra i pulsanti */
            if (*r == '*') { r++; cr = 1.0f; cg = 0.85f; cb = 0.3f; rettangolo(p_marg * 0.5f, y - 2 * scala, fl - p_marg, p_riga, 0.18f, 0.22f, 0.32f); }
            else if (*r == '#') { r++; cr = 0.6f; cg = 0.65f; cb = 0.7f; }
            int n = spezza_colonne(r, celle);
            if (n < 2) { testo_largo(x0, y, celle[0], fl - x0 - p_marg, cr, cg, cb); continue; }
            float x = x0;
            for (int c = 0; c < n; c++) { testo(x, y, celle[c], cr, cg, cb); x += largo[c] + 16 * scala; }
        }
        pulsanti_pagina((const char **)pulsanti, n_pulsanti, scelta, NULL);
        SDL_GL_SwapWindow(w);
        win_sdl_pad_finto();

        SDL_Event e;
        if (!SDL_WaitEventTimeout(&e, 100)) continue;
        do {
            int conferma = 0;
            switch (e.type) {
            case SDL_QUIT: fine(w, 1); return -2;
            case SDL_KEYDOWN:
                switch (e.key.keysym.sym) {
                case SDLK_LEFT: case SDLK_UP: scelta = (scelta + n_pulsanti - 1) % n_pulsanti; break;
                case SDLK_RIGHT: case SDLK_DOWN: case SDLK_TAB: scelta = (scelta + 1) % n_pulsanti; break;
                case SDLK_RETURN: case SDLK_KP_ENTER: case SDLK_SPACE:
                    if (e.key.keysym.sym == SDLK_RETURN && (e.key.keysym.mod & KMOD_ALT)) { win_sdl_cambia_schermo_intero(w); break; }
                    conferma = 1; break;
                case SDLK_ESCAPE: scelta = n_pulsanti - 1; conferma = 1; break;
                default: break;
                }
                break;
            case SDL_CONTROLLERBUTTONDOWN:
                switch (e.cbutton.button) {
                case SDL_CONTROLLER_BUTTON_DPAD_LEFT: case SDL_CONTROLLER_BUTTON_DPAD_UP: scelta = (scelta + n_pulsanti - 1) % n_pulsanti; break;
                case SDL_CONTROLLER_BUTTON_DPAD_RIGHT: case SDL_CONTROLLER_BUTTON_DPAD_DOWN: scelta = (scelta + 1) % n_pulsanti; break;
                case SDL_CONTROLLER_BUTTON_A: case SDL_CONTROLLER_BUTTON_START: conferma = 1; break;
                case SDL_CONTROLLER_BUTTON_B: case SDL_CONTROLLER_BUTTON_BACK: scelta = n_pulsanti - 1; conferma = 1; break;
                default: break;
                }
                break;
            case SDL_MOUSEMOTION: {
                if (!visto++) break;                          /* il puntatore che si trova già lì non sceglie */
                float fx, fy;
                coordinate(w, e.motion.x, e.motion.y, &fx, &fy);
                int b = pulsante_sotto(n_pulsanti, fx, fy);
                if (b >= 0) scelta = b;
                break;
            }
            case SDL_MOUSEBUTTONDOWN: {
                float fx, fy;
                coordinate(w, e.button.x, e.button.y, &fx, &fy);
                int b = pulsante_sotto(n_pulsanti, fx, fy);
                if (b >= 0) { scelta = b; conferma = 1; }
                break;
            }
            default: break;
            }
            if (conferma) {
                win_log("Pagina \"%s\": scelto \"%s\"", titolo, pulsanti[scelta]);
                return fine(w, scelta);
            }
        } while (SDL_PollEvent(&e));
    }
}

#ifdef __EMSCRIPTEN__
/* --- nel browser: menu e pagine in HTML -----------------------------------------------------------
 * Se la pagina definisce Module.webMenu (e Module.webPagina), il menu delle impostazioni, quello
 * durante il gioco e le pagine del progetto (win_pagina) non si disegnano con OpenGL: si passano alla
 * pagina in JSON, che li mostra sopra la tela con controlli adatti al tocco, e il programma aspetta
 * la risposta (JSPI: la pila di WebAssembly resta sospesa, il tempo del programma è fermo).
 * Ogni valore cambiato arriva con Module._web_imposta(chiave, valore) e vale subito, come nel menu
 * SDL. Vedi web/README.md (menu.js). */
#include <emscripten.h>

EM_JS(int, web_ha_pagina, (void), { return Module.webMenu ? 1 : 0; });
int win_web_ha_pagina(void) { return web_ha_pagina(); }
EM_ASYNC_JS(int, web_chiedi, (int pagina, const char *json), {
    var f = pagina == 2 ? Module.webSchermata : pagina ? Module.webPagina : Module.webMenu;
    if (!f) return -1;
    try { var r = await f(JSON.parse(UTF8ToString(json))); return typeof r === 'number' ? r : -1; }
    catch (e) { err('webMenu: ' + e); return -1; }
});

/* testo JSON in un buffer che cresce */
typedef struct { char *p; size_t n, cap; } web_testo;
static void w_agg(web_testo *t, const char *s, size_t l)
{
    if (t->n + l + 1 > t->cap) { t->cap = (t->n + l + 1) * 2; t->p = realloc(t->p, t->cap); }
    memcpy(t->p + t->n, s, l); t->n += l; t->p[t->n] = 0;
}
static void w_s(web_testo *t, const char *s) { w_agg(t, s, strlen(s)); }
static void w_stringa(web_testo *t, const char *s)
{
    w_s(t, "\"");
    for (; s && *s; s++) {
        char e[8];
        unsigned char c = (unsigned char)*s;
        if (c == '"' || c == '\\') { e[0] = '\\'; e[1] = (char)c; w_agg(t, e, 2); }
        else if (c < 0x20) { snprintf(e, sizeof e, "\\u%04x", c); w_s(t, e); }
        else w_agg(t, (const char *)&c, 1);
    }
    w_s(t, "\"");
}

/* Il tema in JSON: i colori come "#rrggbb", lo sfondo come indirizzo nella memoria (RGBA, l x h). */
static void w_tema(web_testo *tt)
{
    web_testo t = *tt;
    const win_tema *tm = win_menu_tema;
    const struct { const char *nome; const float *c; } colori[] = {
        { "fondo_alto", tm->fondo_alto }, { "fondo_basso", tm->fondo_basso }, { "barra", tm->barra }, { "bordo", tm->bordo },
        { "scelta", tm->scelta }, { "bordo_scelta", tm->bordo_scelta }, { "pannello", tm->pannello }, { "cornice", tm->cornice },
        { "testo", tm->testo }, { "valore", tm->valore }, { "titolo", tm->titolo }, { "ombra", tm->ombra }, { "aiuto", tm->aiuto } };
    w_s(&t, ",\"tema\":{");
    for (size_t k = 0; k < sizeof colori / sizeof colori[0]; k++) {
        char c[64];
        snprintf(c, sizeof c, "%s\"%s\":\"#%02x%02x%02x\"", k ? "," : "", colori[k].nome,
                 (int)(colori[k].c[0] * 255 + 0.5f), (int)(colori[k].c[1] * 255 + 0.5f), (int)(colori[k].c[2] * 255 + 0.5f));
        w_s(&t, c);
    }
    if (tm->sfondo.rgba && tm->sfondo.l > 0 && tm->sfondo.h > 0) {
        char c[96];
        snprintf(c, sizeof c, ",\"sfondo\":{\"p\":%lu,\"l\":%d,\"h\":%d}", (unsigned long)(uintptr_t)tm->sfondo.rgba, tm->sfondo.l, tm->sfondo.h);
        w_s(&t, c);
    }
    if (tm->scritta_titolo) { w_s(&t, ",\"scritta\":"); w_stringa(&t, tm->scritta_titolo); }
    w_s(&t, tm->scacchi ? ",\"scacchi\":true}" : ",\"scacchi\":false}");
    *tt = t;
}

static int web_menu(void)
{
    web_testo t = { 0 };
    w_s(&t, "{\"titolo\":"); w_stringa(&t, win_menu_titolo ? win_menu_titolo : win_nome_programma);
    w_s(&t, in_gioco ? ",\"in_gioco\":true,\"sotto\":" : ",\"in_gioco\":false,\"sotto\":");
    w_stringa(&t, in_gioco && !solo_indietro ? win_menu_pausa : "");
    if (solo_indietro) w_s(&t, ",\"pulsanti\":[\"Back\"]");
    else if (in_gioco) { w_s(&t, ",\"pulsanti\":[\"Resume\","); w_stringa(&t, partita ? partita : "Quit game"); w_s(&t, "]"); }
    else w_s(&t, ",\"pulsanti\":[\"Play\"]");
    w_s(&t, ",\"voci\":[");
    for (int k = 0; k < win_n_voci; k++) {
        const win_voce *v = &win_voci[k];
        const char *ora = win_impostazione(v->chiave);
        int i = win_voce_scelta(v);
        w_s(&t, k ? ",{\"chiave\":" : "{\"chiave\":"); w_stringa(&t, v->chiave);
        w_s(&t, ",\"etichetta\":"); w_stringa(&t, v->etichetta);
        w_s(&t, ",\"aiuto\":"); w_stringa(&t, v->aiuto ? v->aiuto : "");
        if (win_menu_tema) { w_s(&t, ",\"gruppo\":"); w_stringa(&t, gruppo_di(v)); }
        w_s(&t, ",\"valore\":"); w_stringa(&t, i >= 0 ? v->valori[i] : ora ? ora : v->predefinito);
        w_s(&t, ",\"valori\":[");
        for (int j = 0; j < v->n; j++) { if (j) w_s(&t, ","); w_stringa(&t, v->valori[j]); }
        w_s(&t, "],\"nomi\":[");
        for (int j = 0; j < v->n; j++) { if (j) w_s(&t, ","); w_stringa(&t, v->nomi[j] ? v->nomi[j] : v->valori[j]); }
        w_s(&t, "]}");
    }
    w_s(&t, "],\"azioni\":[");                  /* le azioni del progetto: solo durante il gioco */
    for (int k = 0; in_gioco && k < win_n_azioni; k++) {
        w_s(&t, k ? ",{\"gruppo\":" : "{\"gruppo\":"); w_stringa(&t, win_azioni[k].gruppo);
        w_s(&t, ",\"etichetta\":"); w_stringa(&t, win_azioni[k].etichetta);
        w_s(&t, ",\"aiuto\":"); w_stringa(&t, win_azioni[k].aiuto ? win_azioni[k].aiuto : "");
        w_s(&t, "}");
    }
    w_s(&t, "]");
    { char c[32]; snprintf(c, sizeof c, ",\"riapri\":%d", riapri_azione); w_s(&t, c); }
    if (win_menu_tema) w_tema(&t);
    w_s(&t, "}");
    win_log("Menu%s nella pagina: %d voci", in_gioco ? " durante il gioco" : " iniziale", win_n_voci);
    int r = web_chiedi(0, t.p);
    free(t.p);
    if (r < 0) return 0;                         /* la pagina non risponde: si gioca (o si riprende) */
    if (in_gioco) return r >= 100 ? r : r == 1 ? 1 : 0;      /* 100 + n: un'azione (win_menu_gioco) */
    return 0;
}

/* Un valore cambiato nella pagina: come un cambio nel menu SDL (cambia), vale subito e si salva. */
EMSCRIPTEN_KEEPALIVE int web_imposta(const char *chiave, const char *valore)
{
    win_imposta(chiave, valore);
    int r = win_applica_opzione(chiave, valore, 1);
    win_strato_applica();
    win_salva_impostazioni();
    win_log("Pagina: %s = %s", chiave, valore);
    return r;
}

/* win_pagina nel browser (chiamata da winfinto_sdl.c con il programma fermo). */
int win_web_pagina(const char *titolo, const char *sotto, const char *const *righe, int n_righe,
                   const char *const *pulsanti, int n_pulsanti)
{
    if (!win_web_ha_pagina()) return -1;
    web_testo t = { 0 };
    w_s(&t, "{\"titolo\":"); w_stringa(&t, titolo);
    w_s(&t, ",\"sotto\":"); w_stringa(&t, sotto ? sotto : "");
    w_s(&t, ",\"righe\":[");
    for (int k = 0; k < n_righe; k++) { if (k) w_s(&t, ","); w_stringa(&t, righe[k]); }
    w_s(&t, "],\"pulsanti\":[");
    for (int k = 0; k < n_pulsanti; k++) { if (k) w_s(&t, ","); w_stringa(&t, pulsanti[k]); }
    w_s(&t, "]}");
    win_log("Pagina \"%s\" nella pagina web: %d righe, %d pulsanti", titolo, n_righe, n_pulsanti);
    int r = web_chiedi(1, t.p);
    free(t.p);
    if (r >= n_pulsanti) r = n_pulsanti - 1;
    if (r >= 0) win_log("Pagina \"%s\": scelto \"%s\"", titolo, pulsanti[r]);
    return r;
}
/* --- win_schermata nel browser ----------------------------------------------------------------------
 * La schermata passa alla pagina (Module.webSchermata) in JSON; mentre è aperta la pagina chiede di
 * cambiare un valore, scrivere un testo, aprire o chiudere un lucchetto, con le funzioni qui sotto, che
 * chiamano `cambiata` e `conferma` del progetto come la schermata SDL, e poi rilegge lo stato
 * (web_schermata_stato: valori, nomi, lucchetti, tabella, immagine possono cambiare a ogni passo). */
extern int os_web_senza_cedere;                 /* winfinto_web.c */
static win_schermata *web_sc;
static web_testo web_sc_testo;

static void w_numero(web_testo *t, const char *nome, long v)
{
    char c[64];
    snprintf(c, sizeof c, ",\"%s\":%ld", nome, v);
    w_s(t, c);
}
static void w_elenco(web_testo *t, const char *nome, const char *const *v, int n)
{
    w_s(t, ",\""); w_s(t, nome); w_s(t, "\":[");
    for (int k = 0; k < n; k++) { if (k) w_s(t, ","); w_stringa(t, v[k] ? v[k] : ""); }
    w_s(t, "]");
}
static void w_schermata(web_testo *t, const win_schermata *s)
{
    w_s(t, "{\"titolo\":"); w_stringa(t, s->titolo ? s->titolo : "");
    w_s(t, ",\"sotto\":"); w_stringa(t, s->sotto ? s->sotto : "");
    w_elenco(t, "barre", s->barre, s->n_barre);
    w_elenco(t, "pulsanti", s->pulsanti, s->n_pulsanti);
    w_elenco(t, "tabella", s->tabella, s->n_tabella);
    w_s(t, ",\"sotto_immagine\":"); w_stringa(t, s->sotto_immagine ? s->sotto_immagine : "");
    w_s(t, ",\"scelte\":[");
    for (int r = 0; r < s->n_scelte; r++) {
        const win_scelta *v = &s->scelte[r];
        w_s(t, r ? ",{\"etichetta\":" : "{\"etichetta\":"); w_stringa(t, v->etichetta ? v->etichetta : "");
        w_s(t, ",\"aiuto\":"); w_stringa(t, v->aiuto ? v->aiuto : "");
        if (v->testo) { w_s(t, ",\"testo\":"); w_stringa(t, v->testo); w_numero(t, "testo_max", v->testo_max); }
        else w_elenco(t, "nomi", v->nomi, v->n);
        w_numero(t, "scelto", v->scelto);
        w_numero(t, "lucchetto", v->lucchetto);
        w_numero(t, "barra", v->barra);
        w_s(t, "}");
    }
    w_s(t, "]");
    if (s->immagine.rgba && s->immagine.l > 0 && s->immagine.h > 0) {
        char c[128];
        snprintf(c, sizeof c, ",\"immagine\":{\"p\":%lu,\"l\":%d,\"h\":%d,\"serie\":%d}",
                 (unsigned long)(uintptr_t)s->immagine.rgba, s->immagine.l, s->immagine.h, s->immagine.serie);
        w_s(t, c);
    }
    w_s(t, s->tasto ? ",\"tasto\":true" : ",\"tasto\":false");
    w_s(t, s->pad ? ",\"pad\":true" : ",\"pad\":false");
    w_numero(t, "indietro", s->indietro);
    w_numero(t, "fuoco", s->fuoco);
    if (win_menu_tema) w_tema(t);
    w_s(t, "}");
}
EMSCRIPTEN_KEEPALIVE const char *web_schermata_stato(void)
{
    web_sc_testo.n = 0;
    if (!web_sc) return "null";
    w_schermata(&web_sc_testo, web_sc);
    return web_sc_testo.p;
}
/* Un valore nuovo per la scelta r (la pagina lo ha già tenuto nei limiti); rende 1 se è cambiato. */
EMSCRIPTEN_KEEPALIVE int web_schermata_valore(int r, int scelto)
{
    if (!web_sc || r < 0 || r >= web_sc->n_scelte) return 0;
    win_scelta *v = &web_sc->scelte[r];
    if (v->testo || v->lucchetto == 2 || scelto < 0 || scelto >= v->n || scelto == v->scelto) return 0;
    v->scelto = scelto;
    os_web_senza_cedere++;
    if (web_sc->cambiata) web_sc->cambiata(web_sc, r);
    os_web_senza_cedere--;
    return 1;
}
EMSCRIPTEN_KEEPALIVE int web_schermata_testo(int r, const char *testo)
{
    if (!web_sc || r < 0 || r >= web_sc->n_scelte || !web_sc->scelte[r].testo) return 0;
    win_scelta *v = &web_sc->scelte[r];
    int n = 0;
    for (const char *p = testo; *p && n < v->testo_max; p++) if (*p >= 0x20 && *p <= 0x7e) v->testo[n++] = *p;
    v->testo[n] = 0;
    os_web_senza_cedere++;
    if (web_sc->cambiata) web_sc->cambiata(web_sc, r);
    os_web_senza_cedere--;
    return 1;
}
EMSCRIPTEN_KEEPALIVE void web_schermata_conferma(int r)
{
    if (!web_sc || r < 0 || r >= web_sc->n_scelte || !web_sc->scelte[r].lucchetto) return;
    os_web_senza_cedere++;
    if (web_sc->conferma) web_sc->conferma(web_sc, r);
    os_web_senza_cedere--;
}
EMSCRIPTEN_KEEPALIVE void web_schermata_fine(int fuoco, int vk)
{
    if (!web_sc) return;
    web_sc->fuoco = fuoco;
    if (web_sc->tasto && vk > 0) *web_sc->tasto = vk;
    if (web_sc->pad && vk < 0) *web_sc->pad = -vk - 1;     /* l'elemento del pad, scritto come -(n + 1) */
}

/* win_schermata_mostra nel browser (da winfinto_sdl.c, con il programma fermo). */
int win_web_schermata(win_schermata *s)
{
    if (!win_web_ha_pagina() || !win_menu_tema) return -1;
    win_log("Schermata \"%s\" nella pagina web: %d barre, %d scelte, %d pulsanti", s->titolo, s->n_barre, s->n_scelte, s->n_pulsanti);
    win_schermata *prima = web_sc;
    web_sc = s;
    web_testo t = { 0 };
    w_schermata(&t, s);
    int r = web_chiedi(2, t.p);
    free(t.p);
    web_sc = prima;
    return r;
}
#endif
