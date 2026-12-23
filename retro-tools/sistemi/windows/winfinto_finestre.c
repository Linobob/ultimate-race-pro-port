/* winfinto_finestre.c — finestre senza schermo: quanto basta perché un programma registri la sua
 * classe, crei la finestra principale, riceva i primi messaggi e faccia girare il suo ciclo.
 * Non disegna niente e non legge tastiera né mouse: serve a vedere che cosa fa il programma dopo.
 * Tutte deboli (WIN_BASE): un progetto può sostituirle una per una con WIN(...).
 * (retro-tools, licenza MIT)
 */
#define _GNU_SOURCE
#include <stdlib.h>
#include <strings.h>
#include <time.h>
#include "winfinto.h"

#define WM_CREATE 0x01
#define WM_DESTROY 0x02
#define WM_SIZE 0x05
#define WM_ACTIVATE 0x06
#define WM_SETFOCUS 0x07
#define WM_QUIT 0x12
#define WM_SHOWWINDOW 0x18
#define WM_ACTIVATEAPP 0x1c
#define WM_NCCREATE 0x81
#define WM_TIMER 0x113

int win_schermo_larghezza = 640, win_schermo_altezza = 480, win_schermo_bit = 16;

/* Tastiera e mouse: li aggiorna chi ha una finestra vera (winfinto_sdl.c); senza, restano fermi.
 * win_tasti_vk è indicizzata con i codici dei tasti di Windows (VK_...), win_tasti_dik con quelli
 * di DirectInput (DIK_..., i codici della tastiera dei PC). */
uint8_t win_tasti_vk[256], win_tasti_dik[256];
uint8_t win_tasti_premuti[256];          /* premuto almeno una volta dall'ultima GetAsyncKeyState (codici VK_) */
int win_mouse_x = 320, win_mouse_y = 240, win_mouse_tasti;
/* Chiamata spesso (a ogni PeekMessageA, a ogni lettura della tastiera): chi ha una finestra vera
 * la usa per raccogliere gli eventi e metterli in coda. */
WIN_DEBOLE(win_eventi) void win_eventi(void) { }

typedef struct { char nome[64]; uint32_t procedura, extra; } classe;
typedef struct { int usata; uint32_t procedura, stile, x, y, cx, cy, dati[8], visibile; char titolo[128]; char classe[64]; } finestra;
typedef struct { uint32_t finestra, messaggio, w, l; } messaggio;
typedef struct { uint32_t finestra, numero, ogni, procedura; uint64_t prossimo; } sveglia;

static classe classi[32];
static int n_classi;
static finestra finestre[32];
static messaggio coda[256];
static int coda_testa, coda_n;
static sveglia sveglie[16];

#define HWND(k) (0x00010000u + (uint32_t)(k) * 4)
static finestra *finestra_di(uint32_t h)
{
    uint32_t k = (h - 0x10000u) / 4;
    return (h >= 0x10000u && k < 32 && finestre[k].usata) ? &finestre[k] : NULL;
}

static uint64_t millisecondi(void)
{
    return win_orologio_us() / 1000;
}

/* Mette un messaggio in coda: lo consegnerà PeekMessageA. Utile anche ai progetti. */
void win_accoda_messaggio(uint32_t h, uint32_t m, uint32_t w, uint32_t l)
{
    if (coda_n >= 256) return;
    coda[(coda_testa + coda_n++) % 256] = (messaggio){ h, m, w, l };
}

/* Consegna subito un messaggio alla procedura della finestra. */
uint32_t win_manda_messaggio(uint32_t h, uint32_t m, uint32_t w, uint32_t l)
{
    finestra *f = finestra_di(h);
    if (!f || !f->procedura) return 0;
    win_log("messaggio 0x%x alla finestra 0x%x (procedura 0x%x), w=0x%x l=0x%x", m, h, f->procedura, w, l);
    return win_chiama_guest(f->procedura, 4, h, m, w, l);
}

uint32_t win_finestra_principale(void) { return finestre[0].usata ? HWND(0) : 0; }

WIN_BASE(USER32, LoadIconA)             { return 0x00020001; }
WIN_BASE(USER32, LoadCursorA)           { return 0x00020002; }
WIN_BASE(USER32, LoadCursorFromFileA)   { return 0x00020003; }
WIN_BASE(USER32, RegisterClassA)
{
    if (n_classi >= 32) return 0;
    classe *c = &classi[n_classi];
    c->procedura = M32(a[0] + 4);
    c->extra = M32(a[0] + 12);
    snprintf(c->nome, sizeof c->nome, "%s", win_stringa(M32(a[0] + 36)) ? S(M32(a[0] + 36)) : "?");
    win_log("classe di finestra \"%s\": procedura dei messaggi a 0x%x", c->nome, c->procedura);
    return 0xc000u + (uint32_t)n_classi++;
}
WIN_BASE(USER32, CreateWindowExA)
{
    /* stile esteso, classe, titolo, stile, x, y, larghezza, altezza, madre, menu, programma, parametro */
    const char *nome = win_stringa(a[1]);
    classe *c = NULL;
    for (int k = 0; k < n_classi; k++)
        if ((nome && !strcasecmp(classi[k].nome, nome)) || a[1] == 0xc000u + (uint32_t)k) c = &classi[k];
    if (!c) { win_log("finestra di una classe non registrata"); return 0; }
    int k = 0;
    while (k < 32 && finestre[k].usata) k++;
    if (k == 32) return 0;
    finestra *f = &finestre[k];
    memset(f, 0, sizeof *f);
    f->usata = 1; f->procedura = c->procedura; f->stile = a[3];
    f->x = a[4]; f->y = a[5]; f->cx = a[6]; f->cy = a[7];
    snprintf(f->classe, sizeof f->classe, "%s", c->nome);
    if (win_stringa(a[2])) snprintf(f->titolo, sizeof f->titolo, "%s", S(a[2]));
    uint32_t h = HWND(k), cs = G(win_alloca(48, 1));
    M32(cs) = a[11]; M32(cs + 4) = a[10]; M32(cs + 8) = a[9]; M32(cs + 12) = a[8];
    M32(cs + 16) = a[7]; M32(cs + 20) = a[6]; M32(cs + 24) = a[5]; M32(cs + 28) = a[4];
    M32(cs + 32) = a[3]; M32(cs + 36) = a[2]; M32(cs + 40) = a[1]; M32(cs + 44) = a[0];
    if (!win_manda_messaggio(h, WM_NCCREATE, 0, cs) || win_manda_messaggio(h, WM_CREATE, 0, cs) == 0xffffffffu) {
        win_log("la procedura della finestra ha rifiutato la creazione");
        f->usata = 0; win_libera(P(cs));
        return 0;
    }
    win_libera(P(cs));
    return h;
}
WIN_BASE(USER32, DefWindowProcA)        { return a[1] == WM_NCCREATE; }
WIN_BASE(USER32, ShowWindow)
{
    finestra *f = finestra_di(a[0]);
    if (!f) return 0;
    uint32_t prima = f->visibile;
    f->visibile = a[1] != 0;
    if (f->visibile && !prima) {                     /* la finestra compare e diventa quella attiva */
        win_accoda_messaggio(a[0], WM_SHOWWINDOW, 1, 0);
        win_accoda_messaggio(a[0], WM_ACTIVATEAPP, 1, 0);
        win_accoda_messaggio(a[0], WM_ACTIVATE, 1, 0);
        win_accoda_messaggio(a[0], WM_SETFOCUS, 0, 0);
        win_accoda_messaggio(a[0], WM_SIZE, 0, (f->cy << 16) | (f->cx & 0xffff));
    }
    return prima;
}
WIN_BASE(USER32, UpdateWindow)          { return 1; }
WIN_BASE(USER32, SetWindowPos)
{
    finestra *f = finestra_di(a[0]);
    if (f && !(a[6] & 2)) { f->x = a[2]; f->y = a[3]; }
    if (f && !(a[6] & 1)) { f->cx = a[4]; f->cy = a[5]; }
    return 1;
}
WIN_BASE(USER32, SetWindowTextA)
{
    finestra *f = finestra_di(a[0]);
    if (f && win_stringa(a[1])) snprintf(f->titolo, sizeof f->titolo, "%s", S(a[1]));
    return 1;
}
WIN_BASE(USER32, GetWindowTextA)
{
    finestra *f = finestra_di(a[0]);
    if (!f || !a[2]) return 0;
    snprintf(S(a[1]), a[2], "%s", f->titolo);
    return (uint32_t)strlen(S(a[1]));
}
WIN_BASE(USER32, GetClassNameA)
{
    finestra *f = finestra_di(a[0]);
    if (!f || !a[2]) return 0;
    snprintf(S(a[1]), a[2], "%s", f->classe);
    return (uint32_t)strlen(S(a[1]));
}
WIN_BASE(USER32, SetWindowLongA)
{
    finestra *f = finestra_di(a[0]);
    uint32_t prima = 0;
    if (!f) return 0;
    if ((int32_t)a[1] == -4) { prima = f->procedura; f->procedura = a[2]; }          /* GWL_WNDPROC */
    else if ((int32_t)a[1] == -16) { prima = f->stile; f->stile = a[2]; }            /* GWL_STYLE */
    else if (a[1] < 32) { prima = f->dati[a[1] / 4]; f->dati[a[1] / 4] = a[2]; }
    return prima;
}
WIN_BASE(USER32, SetClassLongA)         { return 0; }
WIN_BASE(USER32, DestroyWindow)
{
    finestra *f = finestra_di(a[0]);
    if (!f) return 0;
    win_manda_messaggio(a[0], WM_DESTROY, 0, 0);
    f->usata = 0;
    return 1;
}
WIN_BASE(USER32, EnumWindows)           { return 1; }      /* nessun'altra finestra sul sistema */
WIN_BASE(USER32, RegisterWindowMessageA) { static uint32_t n = 0xc100; return n++; }

/* --- ciclo dei messaggi ---------------------------------------------------------------------- */
WIN_BASE(USER32, PeekMessageA)
{
    /* messaggio, finestra, minimo, massimo, togliere dalla coda */
    WIN_RESPIRA();
    win_eventi();
    win_cd_controlla();
    uint64_t ora = millisecondi();
    for (int k = 0; k < 16; k++)
        if (sveglie[k].ogni && ora >= sveglie[k].prossimo && coda_n < 200) {
            sveglie[k].prossimo = ora + sveglie[k].ogni;
            win_accoda_messaggio(sveglie[k].finestra, WM_TIMER, sveglie[k].numero, sveglie[k].procedura);
        }
    if (!coda_n) return 0;
    messaggio *m = &coda[coda_testa];
    uint32_t p = a[0];
    M32(p) = m->finestra; M32(p + 4) = m->messaggio; M32(p + 8) = m->w; M32(p + 12) = m->l;
    M32(p + 16) = (uint32_t)ora; M32(p + 20) = 0; M32(p + 24) = 0;
    if (a[4] & 1) { coda_testa = (coda_testa + 1) % 256; coda_n--; }
    return 1;
}
WIN_BASE(USER32, TranslateMessage)      { return 0; }
WIN_BASE(USER32, TranslateAcceleratorA) { return 0; }
WIN_BASE(USER32, DispatchMessageA)
{
    uint32_t p = a[0];
    if (M32(p + 4) == WM_TIMER && M32(p + 12))       /* sveglia con una sua procedura */
        return win_chiama_guest(M32(p + 12), 4, M32(p), WM_TIMER, M32(p + 8), (uint32_t)millisecondi());
    return win_manda_messaggio(M32(p), M32(p + 4), M32(p + 8), M32(p + 12));
}
WIN_BASE(USER32, PostQuitMessage)       { win_accoda_messaggio(0, WM_QUIT, a[0], 0); return 0; }
WIN_BASE(USER32, SetTimer)
{
    for (int k = 0; k < 16; k++)
        if (!sveglie[k].ogni || (sveglie[k].finestra == a[0] && sveglie[k].numero == a[1])) {
            sveglie[k] = (sveglia){ a[0], a[1] ? a[1] : (uint32_t)k + 1, a[2] ? a[2] : 1, a[3], millisecondi() + a[2] };
            return sveglie[k].numero;
        }
    return 0;
}
WIN_BASE(USER32, KillTimer)
{
    for (int k = 0; k < 16; k++)
        if (sveglie[k].ogni && sveglie[k].finestra == a[0] && sveglie[k].numero == a[1]) { sveglie[k].ogni = 0; return 1; }
    return 0;
}

/* --- schermo, mouse, tastiera: tutto fermo --------------------------------------------------- */
WIN_BASE(USER32, GetSystemMetrics)
{
    switch (a[0]) {
    case 0: return (uint32_t)win_schermo_larghezza;  /* SM_CXSCREEN */
    case 1: return (uint32_t)win_schermo_altezza;    /* SM_CYSCREEN */
    case 19: return 1;                               /* SM_MOUSEPRESENT */
    case 43: return 2;                               /* SM_CMOUSEBUTTONS */
    default: return 0;
    }
}
WIN_BASE(USER32, GetDC)                 { return 0x00030001; }
WIN_BASE(USER32, ReleaseDC)             { return 1; }
WIN_BASE(GDI32, GetDeviceCaps)
{
    switch (a[1]) {
    case 8: return (uint32_t)win_schermo_larghezza;  /* HORZRES */
    case 10: return (uint32_t)win_schermo_altezza;   /* VERTRES */
    case 12: return (uint32_t)win_schermo_bit;       /* BITSPIXEL */
    case 14: return 1;                               /* PLANES */
    default: return 0;
    }
}
WIN_BASE(GDI32, GetSystemPaletteEntries) { return 0; }
WIN_BASE(GDI32, CreateRectRgn)          { return 0x00030002; }
WIN_BASE(GDI32, DeleteObject)           { return 1; }
WIN_BASE(USER32, ShowCursor)            { static int n; n += a[0] ? 1 : -1; return (uint32_t)n; }
WIN_BASE(USER32, SetCursorPos)          { return 1; }
WIN_BASE(USER32, GetCursorPos)          { win_eventi(); M32(a[0]) = (uint32_t)win_mouse_x; M32(a[0] + 4) = (uint32_t)win_mouse_y; return 1; }
WIN_BASE(USER32, ClientToScreen)        { return 1; }
WIN_BASE(USER32, ScreenToClient)        { return 1; }
WIN_BASE(USER32, GetAsyncKeyState)
{
    /* bit alto: premuto adesso; bit basso: premuto da quando è stato chiesto l'ultima volta */
    win_eventi();
    if (a[0] >= 256) return 0;
    uint32_t r = (win_tasti_vk[a[0]] ? 0x8000u : 0) | win_tasti_premuti[a[0]];
    win_tasti_premuti[a[0]] = 0;
    return r;
}
WIN_BASE(USER32, GetKeyboardState)
{
    win_eventi();
    for (int k = 0; k < 256; k++) M8(a[0] + (uint32_t)k) = win_tasti_vk[k] ? 0x80 : 0;
    return 1;
}
WIN_BASE(USER32, InvalidateRgn)         { return 1; }
WIN_BASE(USER32, ValidateRgn)           { return 1; }
WIN_BASE(USER32, GetUpdateRect)         { return 0; }
WIN_BASE(USER32, GetUpdateRgn)          { return 1; }      /* NULLREGION */
WIN_BASE(USER32, CreateAcceleratorTableA) { return 0x00020004; }
WIN_BASE(USER32, DestroyAcceleratorTable) { return 1; }
WIN_BASE(USER32, MessageBeep)           { return 1; }
WIN_BASE(USER32, MessageBoxA)
{
    win_log("*** FINESTRA DI MESSAGGIO \"%s\": %s", win_stringa(a[2]) ? S(a[2]) : "", win_stringa(a[1]) ? S(a[1]) : "");
    return 1;                                        /* come se si premesse OK */
}
