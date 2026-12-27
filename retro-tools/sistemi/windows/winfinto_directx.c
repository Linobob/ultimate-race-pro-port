/* winfinto_directx.c — creazione degli oggetti finti di DirectX (DirectDraw, DirectSound,
 * DirectInput). Gli oggetti nascono con tutti i metodi finti: rispondono 0 ("riuscito") e
 * compaiono nel registro. Il progetto scrive solo i metodi di cui il suo gioco ha bisogno, con
 * WIN(IDirectDraw, SetCooperativeLevel) e simili. DirectPlay (gioco in rete) non c'è.
 * Tutte deboli (WIN_BASE). (retro-tools, licenza MIT)
 */
#include <math.h>
#include <time.h>
#include "winfinto.h"

#define DD_OK 0
#define E_FAIL 0x80004005u

WIN_BASE(DDRAW, DirectDrawCreate)        { M32(a[1]) = win_crea_oggetto("IDirectDraw", 64); return DD_OK; }
WIN_BASE(DDRAW, DirectDrawEnumerateA)
{
    /* una sola scheda video, quella principale: procedura(identificativo, descrizione, nome, contesto) */
    static uint32_t descrizione, nome;
    if (!descrizione) { descrizione = G(win_copia_stringa("Primary Display Driver")); nome = G(win_copia_stringa("display")); }
    win_chiama_guest(a[0], 4, 0, descrizione, nome, a[1]);
    return DD_OK;
}
WIN_BASE(DSOUND, DirectSoundCreate)      { M32(a[1]) = win_crea_oggetto("IDirectSound", 64); return DD_OK; }
WIN_BASE(DINPUT, DirectInputCreateA)     { M32(a[2]) = win_crea_oggetto("IDirectInput", 64); return DD_OK; }
WIN_BASE(DPLAYX, DirectPlayCreate)       { if (a[1]) M32(a[1]) = 0; return E_FAIL; }
WIN_BASE(DPLAYX, DirectPlayEnumerateA)   { return DD_OK; }      /* nessun tipo di collegamento */

/* I metodi che creano altri oggetti: senza di questi il programma userebbe un puntatore nullo. */
WIN_BASE(IDirectDraw, CreatePalette)     { M32(a[3]) = win_crea_oggetto("IDirectDrawPalette", 1024); return DD_OK; }
WIN_BASE(IDirectDraw, CreateClipper)     { M32(a[2]) = win_crea_oggetto("IDirectDrawClipper", 16); return DD_OK; }
WIN_BASE(IDirectDraw2, CreatePalette)    { M32(a[3]) = win_crea_oggetto("IDirectDrawPalette", 1024); return DD_OK; }
WIN_BASE(IDirectDraw2, CreateClipper)    { M32(a[2]) = win_crea_oggetto("IDirectDrawClipper", 16); return DD_OK; }

/* --- una scheda video finta: quanto basta per rispondere alle prime domande ------------------- */
uint32_t win_memoria_video = 8u << 20;          /* 8 MB */

static void descrivi_modo(uint32_t p, uint32_t larghezza, uint32_t altezza, uint32_t bit)
{
    /* DDSURFACEDESC: 108 byte; il formato dei pixel sta a +72, i tipi di superficie a +104 */
    memset(P(p), 0, 108);
    M32(p) = 108;
    M32(p + 4) = 0x2 | 0x4 | 0x8 | 0x1000 | 0x40000;       /* altezza, larghezza, passo, formato, frequenza */
    M32(p + 8) = altezza; M32(p + 12) = larghezza; M32(p + 16) = larghezza * bit / 8;
    M32(p + 24) = 60;
    M32(p + 72) = 32; M32(p + 76) = bit == 8 ? 0x60 : 0x40;  /* RGB (con palette a 8 bit) */
    M32(p + 84) = bit;
    if (bit == 16) { M32(p + 88) = 0xf800; M32(p + 92) = 0x07e0; M32(p + 96) = 0x001f; }
}

static uint32_t elenca_modi(uint32_t *a)
{
    /* oggetto, opzioni, filtro, contesto, procedura(descrizione, contesto): 1 per continuare */
    static const uint32_t modi[][3] = { {640, 480, 8}, {640, 480, 16}, {800, 600, 16}, {1024, 768, 16} };
    uint32_t d = G(win_alloca(108, 1));
    for (unsigned k = 0; k < sizeof modi / sizeof modi[0]; k++) {
        descrivi_modo(d, modi[k][0], modi[k][1], modi[k][2]);
        if (!win_chiama_guest(a[4], 2, d, a[3])) break;
    }
    win_libera(P(d));
    return DD_OK;
}
static uint32_t capacita(uint32_t *a)
{
    /* DDCAPS: si riempie solo il minimo, rispettando la dimensione che il programma dichiara */
    for (int k = 1; k <= 2; k++) {
        uint32_t p = a[k], n = p ? M32(p) : 0;
        if (!p) continue;
        if (n > 4 && n <= 1024) memset(P(p + 4), 0, n - 4);
        if (n >= 68) {
            M32(p + 4) = 0x1 | 0x40 | 0x2000 | 0x400000;   /* 3D, copie fra superfici, riempimento colore, chiave di colore */
            M32(p + 60) = win_memoria_video; M32(p + 64) = win_memoria_video;
        }
    }
    return DD_OK;
}
static uint32_t memoria_video(uint32_t *a)
{
    if (a[2]) M32(a[2]) = win_memoria_video;
    if (a[3]) M32(a[3]) = win_memoria_video;
    return DD_OK;
}
WIN_BASE(IDirectDraw, EnumDisplayModes)    { return elenca_modi(a); }
WIN_BASE(IDirectDraw2, EnumDisplayModes)   { return elenca_modi(a); }
WIN_BASE(IDirectDraw, GetCaps)             { return capacita(a); }
WIN_BASE(IDirectDraw2, GetCaps)            { return capacita(a); }
WIN_BASE(IDirectDraw, GetAvailableVidMem)  { return memoria_video(a); }
WIN_BASE(IDirectDraw2, GetAvailableVidMem) { return memoria_video(a); }

/* --- identificativi delle interfacce (per QueryInterface) -------------------------------------- */
static const struct { uint32_t a; uint16_t b, c; uint8_t d[8]; const char *nome; } guid_noti[] = {
    { 0x6c14db80, 0xa733, 0x11ce, { 0xa5, 0x21, 0x00, 0x20, 0xaf, 0x0b, 0xe5, 0x60 }, "IDirectDraw" },
    { 0xb3a6f3e0, 0x2b43, 0x11cf, { 0xa2, 0xde, 0x00, 0xaa, 0x00, 0xb9, 0x33, 0x56 }, "IDirectDraw2" },
    { 0x6c14db81, 0xa733, 0x11ce, { 0xa5, 0x21, 0x00, 0x20, 0xaf, 0x0b, 0xe5, 0x60 }, "IDirectDrawSurface" },
    { 0x57805885, 0x6eec, 0x11cf, { 0x94, 0x41, 0xa8, 0x23, 0x03, 0xc1, 0x0e, 0x27 }, "IDirectDrawSurface" },   /* 2 */
    { 0xda044e00, 0x69b2, 0x11d0, { 0xa1, 0xd5, 0x00, 0xaa, 0x00, 0xb8, 0xdf, 0xbb }, "IDirectDrawSurface" },   /* 3 */
    { 0x279af1a0, 0x4cd0, 0x11ce, { 0x80, 0x89, 0x08, 0x00, 0x2b, 0x2d, 0x9e, 0x04 }, "IDirectSound" },
    { 0x279af1a1, 0x4cd0, 0x11ce, { 0x80, 0x89, 0x08, 0x00, 0x2b, 0x2d, 0x9e, 0x04 }, "IDirectSoundBuffer" },
    { 0x5944e682, 0xc92e, 0x11cf, { 0xbf, 0xc7, 0x44, 0x45, 0x53, 0x54, 0x00, 0x00 }, "IDirectInputDevice" },   /* 2 */
};
/* Direct3D non è fra questi: a chi lo chiede si risponde che non c'è. */

const char *win_interfaccia_da_guid(const uint8_t *g)
{
    for (unsigned k = 0; k < sizeof guid_noti / sizeof guid_noti[0]; k++)
        if (!memcmp(g, &guid_noti[k].a, 4) && !memcmp(g + 4, &guid_noti[k].b, 2) && !memcmp(g + 6, &guid_noti[k].c, 2)
            && !memcmp(g + 8, guid_noti[k].d, 8)) return guid_noti[k].nome;
    return NULL;
}

/* --- superfici in memoria ------------------------------------------------------------------- */
/* Lo "schermo" è un blocco di memoria: il programma ci disegna, e a ogni scambio di pagina
 * l'immagine si può salvare su file (opzione --fotogrammi) per vedere che cosa mostrerebbe. */
typedef struct { uint32_t larghezza, altezza, bit, passo, pixel, tipi, dietro, chiave, ha_chiave; } superficie;
static uint32_t modo_larghezza = 640, modo_altezza = 480, modo_bit = 16;
static unsigned n_fotogrammi;

static void descrivi_superficie(uint32_t p, superficie *s, int con_pixel)
{
    uint32_t n = M32(p);
    if (n < 108 || n > 256) n = 108;
    memset(P(p), 0, n);
    M32(p) = n;
    M32(p + 4) = 0x1 | 0x2 | 0x4 | 0x8 | 0x1000 | (con_pixel ? 0x800 : 0);
    M32(p + 8) = s->altezza; M32(p + 12) = s->larghezza; M32(p + 16) = s->passo;
    if (con_pixel) M32(p + 36) = s->pixel;
    M32(p + 72) = 32; M32(p + 76) = s->bit == 8 ? 0x60 : 0x40; M32(p + 84) = s->bit;
    if (s->bit == 16) { M32(p + 88) = 0xf800; M32(p + 92) = 0x07e0; M32(p + 96) = 0x001f; }
    if (s->bit >= 24) { M32(p + 88) = 0xff0000; M32(p + 92) = 0x00ff00; M32(p + 96) = 0x0000ff; }
    M32(p + 104) = s->tipi;
}

static uint32_t nuova_superficie(uint32_t larghezza, uint32_t altezza, uint32_t bit, uint32_t tipi)
{
    uint32_t o = win_crea_oggetto("IDirectDrawSurface", 256);
    superficie *s = win_dati_oggetto(o);
    s->larghezza = larghezza; s->altezza = altezza; s->bit = bit; s->tipi = tipi;
    s->passo = larghezza * ((bit + 7) / 8);
    void *pixel = win_alloca(s->passo * altezza + 64, 1);
    if (!pixel) { M32(o + 4) = 0; return 0; }           /* memoria finita: chi chiama risponde con un errore */
    s->pixel = G(pixel);
    return o;
}

/* Quando l'ultimo riferimento se ne va, la memoria dei pixel torna libera (un gioco che ricarica le
 * immagini dei menu a ogni partita ne crea centinaia per volta). L'oggetto resta, piccolo e segnato
 * come vuoto: un Release di troppo non fa danni. Con lo schermo se ne vanno le sue pagine dietro. */
WIN_DEBOLE(win_schermo_dimentica) void win_schermo_dimentica(uint32_t pixel) { (void)pixel; }
static void rilascia_superficie(uint32_t o)
{
    superficie *s = win_dati_oggetto(o);
    if (!M32(o + 4) || --M32(o + 4)) return;
    if (s->pixel) { win_schermo_dimentica(s->pixel); win_libera(P(s->pixel)); s->pixel = 0; }
    if (s->dietro) { uint32_t d = s->dietro; s->dietro = 0; rilascia_superficie(d); }
}
WIN_BASE(IDirectDrawSurface, Release)
{
    rilascia_superficie(a[0]);
    return M32(a[0] + 4);
}

/* Per i progetti: una superficie nostra (per esempio lo schermo di una scheda 3dfx finta). */
uint32_t win_nuova_superficie(uint32_t larghezza, uint32_t altezza, uint32_t bit) { return nuova_superficie(larghezza, altezza, bit, 0); }
uint32_t win_pixel_superficie(uint32_t oggetto) { return ((superficie *)win_dati_oggetto(oggetto))->pixel; }

static uint32_t crea_superficie(uint32_t *a)
{
    /* oggetto, descrizione, dove mettere la superficie, 0 */
    uint32_t d = a[1], cosa = M32(d + 4), tipi = cosa & 1 ? M32(d + 104) : 0;
    int principale = (tipi & 0x200) != 0;
    uint32_t l = principale || !(cosa & 4) ? modo_larghezza : M32(d + 12);
    uint32_t h = principale || !(cosa & 2) ? modo_altezza : M32(d + 8);
    uint32_t bit = (cosa & 0x1000) && M32(d + 84) ? M32(d + 84) : modo_bit;
    if (!l || !h || l > 4096 || h > 4096) return 0x80070057u;          /* argomenti non validi */
    uint32_t o = nuova_superficie(l, h, bit, tipi);
    if (!o) { win_log("superficie %ux%u a %u bit: memoria finita", l, h, bit); return 0x8007000eu; }   /* DDERR_OUTOFMEMORY */
    if ((cosa & 0x20) && M32(d + 20))                                  /* pagine dietro allo schermo */
        ((superficie *)win_dati_oggetto(o))->dietro = nuova_superficie(l, h, bit, (tipi & ~0x200u) | 0x4);
    win_log("superficie %ux%u a %u bit, tipi 0x%x%s", l, h, bit, tipi, principale ? " (lo schermo)" : "");
    M32(a[2]) = o;
    return DD_OK;
}
WIN_BASE(IDirectDraw, CreateSurface)     { return crea_superficie(a); }
WIN_BASE(IDirectDraw2, CreateSurface)    { return crea_superficie(a); }
static uint32_t imposta_modo(uint32_t *a)
{
    modo_larghezza = a[1]; modo_altezza = a[2]; modo_bit = a[3];
    win_log("modo video chiesto: %ux%u a %u bit", a[1], a[2], a[3]);
    return DD_OK;
}
WIN_BASE(IDirectDraw, SetDisplayMode)    { return imposta_modo(a); }
WIN_BASE(IDirectDraw2, SetDisplayMode)   { return imposta_modo(a); }
WIN_BASE(IDirectDraw, SetCooperativeLevel)  { return DD_OK; }
WIN_BASE(IDirectDraw2, SetCooperativeLevel) { return DD_OK; }
WIN_BASE(IDirectDraw, RestoreDisplayMode)   { return DD_OK; }
WIN_BASE(IDirectDraw2, RestoreDisplayMode)  { return DD_OK; }

WIN_BASE(IDirectDrawSurface, GetSurfaceDesc) { descrivi_superficie(a[1], win_dati_oggetto(a[0]), 0); return DD_OK; }
WIN_BASE(IDirectDrawSurface, Lock)
{
    /* oggetto, rettangolo, descrizione, opzioni, 0 */
    superficie *s = win_dati_oggetto(a[0]);
    if (!s->pixel) return 0x887601c2u;                  /* già rilasciata: DDERR_SURFACELOST */
    descrivi_superficie(a[2], s, 1);
    if (a[1]) M32(a[2] + 36) = s->pixel + M32(a[1] + 4) * s->passo + M32(a[1]) * ((s->bit + 7) / 8);
    return DD_OK;
}
WIN_BASE(IDirectDrawSurface, Unlock)
{
    /* chi disegna direttamente sullo schermo non avvisa in altro modo: al massimo 4 immagini al secondo */
    static time_t secondo; static int in_questo;
    superficie *s = win_dati_oggetto(a[0]);
    if (s->tipi & 0x200) {
        time_t ora = time(NULL);
        if (ora != secondo) { secondo = ora; in_questo = 0; }
        win_mostra_superficie(a[0], in_questo++ < 4);
    }
    return DD_OK;
}
WIN_BASE(IDirectDrawSurface, IsLost)     { return DD_OK; }
WIN_BASE(IDirectDrawSurface, Restore)    { return DD_OK; }
WIN_BASE(IDirectDrawSurface, GetPixelFormat)
{
    superficie *s = win_dati_oggetto(a[0]);
    memset(P(a[1]), 0, 32);
    M32(a[1]) = 32; M32(a[1] + 4) = s->bit == 8 ? 0x60 : 0x40; M32(a[1] + 12) = s->bit;
    if (s->bit == 16) { M32(a[1] + 16) = 0xf800; M32(a[1] + 20) = 0x07e0; M32(a[1] + 24) = 0x001f; }
    if (s->bit >= 24) { M32(a[1] + 16) = 0xff0000; M32(a[1] + 20) = 0x00ff00; M32(a[1] + 24) = 0x0000ff; }
    return DD_OK;
}
WIN_BASE(IDirectDrawSurface, GetCaps)    { M32(a[1]) = ((superficie *)win_dati_oggetto(a[0]))->tipi; return DD_OK; }
WIN_BASE(IDirectDrawSurface, GetAttachedSurface)
{
    superficie *s = win_dati_oggetto(a[0]);
    if (!s->dietro) s->dietro = nuova_superficie(s->larghezza, s->altezza, s->bit, (s->tipi & ~0x200u) | 0x4);
    if (!s->dietro) { M32(a[2]) = 0; return 0x8007000eu; }
    M32(s->dietro + 4)++;
    M32(a[2]) = s->dietro;
    return DD_OK;
}

/* Salva l'immagine di una superficie a 16 bit (5-6-5) in un file PPM. */
void win_salva_fotogramma(uint32_t oggetto)
{
    superficie *s = win_dati_oggetto(oggetto);
    char nome[1200];
    if (!win_opz.fotogrammi || s->bit != 16 || n_fotogrammi >= 300) return;
    /* se è uguale a quella di prima non serve salvarla di nuovo */
    static uint32_t ultima_somma;
    uint32_t somma = 0;
    for (uint32_t k = 0; k < s->passo * s->altezza; k += 2) somma = somma * 31 + M16(s->pixel + k);
    if (n_fotogrammi && somma == ultima_somma) return;
    ultima_somma = somma;
    snprintf(nome, sizeof nome, "%s/fotogramma_%04u.ppm", win_opz.fotogrammi, n_fotogrammi++);
    FILE *f = fopen(nome, "wb");
    if (!f) return;
    fprintf(f, "P6\n%u %u\n255\n", s->larghezza, s->altezza);
    for (uint32_t y = 0; y < s->altezza; y++)
        for (uint32_t x = 0; x < s->larghezza; x++) {
            uint16_t c = M16(s->pixel + y * s->passo + x * 2);
            fputc((c >> 11) * 255 / 31, f); fputc(((c >> 5) & 63) * 255 / 63, f); fputc((c & 31) * 255 / 31, f);
        }
    fclose(f);
    win_log("immagine dello schermo salvata in %s", nome);
}
/* Lo schermo vero, se c'è (winfinto_sdl.c): riceve l'immagine da mostrare. */
WIN_DEBOLE(win_schermo_mostra) void win_schermo_mostra(uint32_t pixel, int larghezza, int altezza, int passo, int bit)
{
    (void)pixel; (void)larghezza; (void)altezza; (void)passo; (void)bit;
}
/* Manda una superficie allo schermo e, se salva è vero e c'è --fotogrammi, anche su file. */
void win_mostra_superficie(uint32_t oggetto, int salva)
{
    superficie *s = win_dati_oggetto(oggetto);
    win_schermo_mostra(s->pixel, (int)s->larghezza, (int)s->altezza, (int)s->passo, (int)s->bit);
    if (salva) win_salva_fotogramma(oggetto);
}
WIN_BASE(IDirectDrawSurface, Flip)
{
    /* la pagina dietro diventa lo schermo: si scambiano le due memorie */
    superficie *s = win_dati_oggetto(a[0]);
    if (s->dietro) {
        superficie *d = win_dati_oggetto(s->dietro);
        uint32_t t = s->pixel; s->pixel = d->pixel; d->pixel = t;
    }
    win_mostra_superficie(a[0], 1);
    return DD_OK;
}

/* --- copie fra superfici -------------------------------------------------------------------- */
static uint32_t leggi_pixel(superficie *s, uint32_t x, uint32_t y)
{
    uint32_t p = s->pixel + y * s->passo + x * ((s->bit + 7) / 8);
    return s->bit == 8 ? M8(p) : s->bit == 16 ? M16(p) : s->bit == 24 ? (M32(p) & 0xffffff) : M32(p);
}
static void scrivi_pixel(superficie *s, uint32_t x, uint32_t y, uint32_t c)
{
    uint32_t p = s->pixel + y * s->passo + x * ((s->bit + 7) / 8);
    if (s->bit == 8) M8(p) = (uint8_t)c;
    else if (s->bit == 16) M16(p) = (uint16_t)c;
    else if (s->bit == 24) { M16(p) = (uint16_t)c; M8(p + 2) = (uint8_t)(c >> 16); }
    else M32(p) = c;
}
/* Copia il rettangolo (sx, sy, sl, sh) di `da` nel rettangolo (dx, dy, dl, dh) di `a`, con
 * ingrandimento a punti vicini; se usa_chiave, i pixel del colore chiave restano trasparenti. */
static void copia(superficie *a, int dx, int dy, int dl, int dh, superficie *da, int sx, int sy, int sl, int sh, int usa_chiave)
{
    if (dl <= 0 || dh <= 0 || sl <= 0 || sh <= 0) return;
    for (int y = 0; y < dh; y++) {
        int ty = dy + y, fy = sy + y * sh / dh;
        if (ty < 0 || ty >= (int)a->altezza || fy < 0 || fy >= (int)da->altezza) continue;
        for (int x = 0; x < dl; x++) {
            int tx = dx + x, fx = sx + x * sl / dl;
            if (tx < 0 || tx >= (int)a->larghezza || fx < 0 || fx >= (int)da->larghezza) continue;
            uint32_t c = leggi_pixel(da, (uint32_t)fx, (uint32_t)fy);
            if (!usa_chiave || c != da->chiave) scrivi_pixel(a, (uint32_t)tx, (uint32_t)ty, c);
        }
    }
}
static void rettangolo(uint32_t r, superficie *s, int *x, int *y, int *l, int *h)
{
    if (!r) { *x = 0; *y = 0; *l = (int)s->larghezza; *h = (int)s->altezza; return; }
    *x = (int)M32(r); *y = (int)M32(r + 4); *l = (int)M32(r + 8) - *x; *h = (int)M32(r + 12) - *y;
}
WIN_BASE(IDirectDrawSurface, SetColorKey)
{
    superficie *s = win_dati_oggetto(a[0]);
    s->ha_chiave = a[2] != 0;
    if (a[2]) s->chiave = M32(a[2]);
    return DD_OK;
}
WIN_BASE(IDirectDrawSurface, Blt)
{
    /* destinazione, suo rettangolo, sorgente, suo rettangolo, opzioni, effetti */
    superficie *d = win_dati_oggetto(a[0]);
    int dx, dy, dl, dh, sx, sy, sl, sh;
    rettangolo(a[1], d, &dx, &dy, &dl, &dh);
    if (a[4] & 0x400) {                                        /* riempimento con un colore */
        uint32_t c = a[5] ? M32(a[5] + 80) : 0;
        for (int y = dy; y < dy + dh; y++)
            for (int x = dx; x < dx + dl; x++)
                if (x >= 0 && y >= 0 && x < (int)d->larghezza && y < (int)d->altezza) scrivi_pixel(d, (uint32_t)x, (uint32_t)y, c);
    } else if (a[2] && win_interfaccia_di(a[2])) {
        superficie *s = win_dati_oggetto(a[2]);
        if (s->bit != d->bit) { win_log("copia fra superfici di formato diverso (%u e %u bit): non fatta", s->bit, d->bit); return DD_OK; }
        rettangolo(a[3], s, &sx, &sy, &sl, &sh);
        copia(d, dx, dy, dl, dh, s, sx, sy, sl, sh, (a[4] & 0x8000) && s->ha_chiave);
    }
    if (d->tipi & 0x200) win_mostra_superficie(a[0], 1);
    return DD_OK;
}
WIN_BASE(IDirectDrawSurface, BltFast)
{
    /* destinazione, x, y, sorgente, suo rettangolo, opzioni (1 = con colore chiave) */
    superficie *d = win_dati_oggetto(a[0]);
    if (a[3] && win_interfaccia_di(a[3])) {
        superficie *s = win_dati_oggetto(a[3]);
        int sx, sy, sl, sh;
        if (s->bit != d->bit) { win_log("copia fra superfici di formato diverso (%u e %u bit): non fatta", s->bit, d->bit); return DD_OK; }
        rettangolo(a[4], s, &sx, &sy, &sl, &sh);
        copia(d, (int)a[1], (int)a[2], sl, sh, s, sx, sy, sl, sh, (a[5] & 1) && s->ha_chiave);
    }
    if (d->tipi & 0x200) win_mostra_superficie(a[0], 1);
    return DD_OK;
}
WIN_BASE(IDirectDrawSurface, PageLock)   { return DD_OK; }
WIN_BASE(IDirectDrawSurface, PageUnlock) { return DD_OK; }

/* --- DirectInput: tastiera e joystick ------------------------------------------------------------
 * La tastiera dà lo stato dei tasti (win_tasti_dik); i joystick sono quelli di win_pad[] (riempiti da
 * winfinto_sdl.c), con il formato dei dati che sceglie il programma (SetDataFormat): X, Y = levetta
 * sinistra, Z = grilletti, Rx, Ry = levetta destra, come DirectInput mostra un pad Xbox su Windows. */
#define DIERR_INPUTLOST       0x8007001eu
#define DIERR_NOTFOUND        0x80070002u
#define DIERR_INVALIDPARAM    0x80070057u
#define DIERR_DEVICENOTREG    0x80040154u
#define DI_NOTATTACHED        1u

typedef struct {
    uint32_t tipo;                  /* 0 tastiera, 1 mouse, 2 joystick */
    int pad;                        /* numero in win_pad[] */
    uint32_t formato;               /* DIDATAFORMAT del programma (indirizzo), o 0 */
    int32_t min, max;               /* intervallo degli assi per tutto il dispositivo */
    struct { uint32_t ofs; int32_t min, max, zona; } assi[12];   /* intervalli e zone morte per asse */
    int n_assi;
} dispositivo;

/* Identificativi: i GUID_XAxis... di DirectInput finiscono tutti così, e cambia solo il primo numero. */
static const uint8_t coda_dinput[12] = { 0xf3, 0xc9, 0xcf, 0x11, 0xbf, 0xc7, 0x44, 0x45, 0x53, 0x54, 0x00, 0x00 };
enum { G_X = 0xa36d02e0, G_Y, G_Z, G_RZ, G_CURSORE, G_RX = 0xa36d02f4, G_RY, G_PULSANTE = 0xa36d02f0, G_TASTO, G_POV,
       G_MOUSE = 0x6f1d2b60, G_TASTIERA };
static uint32_t guid_dinput(uint32_t g)        /* il primo numero, se è un GUID di DirectInput; altrimenti 0 */
{
    if (!g || !win_mappato(g, 16)) return 0;
    return memcmp(P(g + 4), coda_dinput, 12) ? 0 : M32(g);
}
/* I joystick hanno identificativi nostri: {7A1D000n-5046-11D0-57494E46494E544F} ("WINFINTO" in coda). */
static void guid_pad(uint32_t dove, int k, int prodotto)
{
    static const uint8_t coda[8] = { 'W', 'I', 'N', 'F', 'I', 'N', 'T', 'O' };
    M32(dove) = (prodotto ? 0x7a1e0000u : 0x7a1d0000u) + (uint32_t)k; M16(dove + 4) = 0x5046; M16(dove + 6) = 0x11d0;
    memcpy(P(dove + 8), coda, 8);
}
static int pad_da_guid(uint32_t g)
{
    static const uint8_t coda[8] = { 'W', 'I', 'N', 'F', 'I', 'N', 'T', 'O' };
    if (!g || !win_mappato(g, 16) || memcmp(P(g + 8), coda, 8) || (M32(g) & 0xfffffff0u) != 0x7a1d0000u) return -1;
    int k = (int)(M32(g) & 15);
    return k < WIN_PAD_MAX ? k : -1;
}

/* DIDEVICEINSTANCEA: dimensione, istanza, prodotto, tipo, nome dell'istanza, nome del prodotto */
static void descrivi_dispositivo(uint32_t p, int tipo, int k)
{
    uint32_t n = M32(p) >= 580 ? 580 : 560;
    memset(P(p), 0, n);
    M32(p) = n;
    if (tipo == 2) {
        guid_pad(p + 4, k, 0); guid_pad(p + 20, k, 1);
        M32(p + 36) = 4 | 5u << 8;                        /* DIDEVTYPE_JOYSTICK, DIDEVTYPEJOYSTICK_GAMEPAD */
        snprintf(S(p + 40), 260, "%s", win_pad[k].nome);
        snprintf(S(p + 300), 260, "%s", win_pad[k].nome);
    } else {
        uint32_t g = tipo == 1 ? G_MOUSE : G_TASTIERA;
        M32(p + 4) = M32(p + 20) = g;
        memcpy(P(p + 8), coda_dinput, 12); memcpy(P(p + 24), coda_dinput, 12);
        M16(p + 8) = M16(p + 24) = 0xd5a0;             /* i due della tastiera e del mouse: {6F1D2B6x-D5A0-11CF-...} */
        M32(p + 36) = tipo == 1 ? 2 : 3;
        snprintf(S(p + 40), 260, tipo == 1 ? "Mouse" : "Keyboard");
        snprintf(S(p + 300), 260, tipo == 1 ? "Mouse" : "Keyboard");
    }
}
static uint32_t guid_tastiera_mouse(uint32_t g)   /* G_MOUSE o G_TASTIERA, o 0 */
{
    if (!g || !win_mappato(g, 16) || (M32(g) != G_MOUSE && M32(g) != G_TASTIERA) || M16(g + 4) != 0xd5a0) return 0;
    return M32(g);
}

/* EnumDevices(tipo, procedura, contesto, opzioni): tipo 0 tutti, 2 mouse, 3 tastiera, 4 joystick */
WIN_BASE(IDirectInput, EnumDevices)
{
    uint32_t tipo = a[1] & 0xff, istanza = G(win_alloca(580, 1));
    win_eventi();
    for (int t = 3; t >= 1; t--) {                    /* tastiera, mouse, poi i joystick */
        if (tipo && tipo != (t == 3 ? 3u : t == 2 ? 2u : 4u)) continue;
        int quanti = t == 1 ? WIN_PAD_MAX : 1;
        for (int k = 0; k < quanti; k++) {
            if (t == 1 && !win_pad[k].collegato) continue;
            M32(istanza) = 580;
            descrivi_dispositivo(istanza, t == 3 ? 0 : t == 2 ? 1 : 2, k);
            if (!win_chiama_guest(a[2], 2, istanza, a[3])) { win_libera(P(istanza)); return DD_OK; }   /* DIENUM_STOP */
        }
    }
    win_libera(P(istanza));
    return DD_OK;
}

WIN_BASE(IDirectInput, GetDeviceStatus)
{
    int k = pad_da_guid(a[1]);
    win_eventi();
    if (k >= 0) return win_pad[k].collegato ? DD_OK : DI_NOTATTACHED;
    return guid_tastiera_mouse(a[1]) ? DD_OK : DIERR_DEVICENOTREG;
}

/* CreateDevice(identificativo, dove, aggregazione) */
WIN_BASE(IDirectInput, CreateDevice)
{
    int k = pad_da_guid(a[1]);
    uint32_t g = guid_tastiera_mouse(a[1]);
    if (k < 0 && !g) {
        win_log("DirectInput: dispositivo sconosciuto: lo tratto come una tastiera");
    }
    if (k >= 0 && !win_pad[k].collegato) { M32(a[2]) = 0; return DIERR_DEVICENOTREG; }
    uint32_t o = win_crea_oggetto("IDirectInputDevice", sizeof(dispositivo));
    dispositivo *d = win_dati_oggetto(o);
    d->tipo = k >= 0 ? 2 : g == G_MOUSE ? 1 : 0;
    d->pad = k < 0 ? 0 : k;
    d->min = 0; d->max = 65535;                       /* come DirectInput per i joystick */
    M32(a[2]) = o;
    return DD_OK;
}

static dispositivo *disp(uint32_t o) { return win_interfaccia_di(o) ? win_dati_oggetto(o) : NULL; }

WIN_BASE(IDirectInputDevice, SetDataFormat)       { dispositivo *d = disp(a[0]); if (d) d->formato = a[1]; return DD_OK; }
WIN_BASE(IDirectInputDevice, SetCooperativeLevel) { return DD_OK; }
WIN_BASE(IDirectInputDevice, Unacquire)           { return DD_OK; }
WIN_BASE(IDirectInputDevice, Acquire)
{
    dispositivo *d = disp(a[0]);
    win_eventi();
    return d && d->tipo == 2 && !win_pad[d->pad].collegato ? DIERR_INPUTLOST : DD_OK;
}
WIN_BASE(IDirectInputDevice, Poll)                { return DD_OK; }

/* L'oggetto del formato dei dati che sta a quella posizione nello stato, o -1. */
static int oggetto_a(dispositivo *d, uint32_t ofs)
{
    if (!d->formato) return -1;
    for (uint32_t i = 0, n = M32(d->formato + 16); i < n && i < 256; i++)
        if (M32(M32(d->formato + 20) + i * M32(d->formato + 4) + 4) == ofs) return (int)i;
    return -1;
}
static int asse_di(dispositivo *d, uint32_t ofs)       /* posto in d->assi per quella posizione, creato se serve */
{
    for (int i = 0; i < d->n_assi; i++) if (d->assi[i].ofs == ofs) return i;
    if (d->n_assi >= 12) return -1;
    d->assi[d->n_assi].ofs = ofs; d->assi[d->n_assi].min = d->min; d->assi[d->n_assi].max = d->max; d->assi[d->n_assi].zona = 0;
    return d->n_assi++;
}

/* SetProperty / GetProperty(proprietà, DIPROPHEADER: dimensione, intestazione, oggetto, come).
 * Si usano l'intervallo (4), la zona morta (5) e la saturazione (6, ignorata) degli assi. */
static uint32_t proprieta(uint32_t *a, int scrivi)
{
    dispositivo *d = disp(a[0]);
    uint32_t prop = a[1], h = a[2];
    if (!d || !h) return DIERR_INVALIDPARAM;
    if (prop != 4 && prop != 5) return scrivi ? DD_OK : DIERR_NOTFOUND;
    uint32_t come = M32(h + 12), obj = M32(h + 8);
    int tutti = come == 0, i = -1;
    if (!tutti) {
        if (come == 1 && oggetto_a(d, obj) < 0 && d->formato) return DIERR_NOTFOUND;
        i = asse_di(d, come == 1 ? obj : 0x80000000u | obj);
        if (i < 0) return DIERR_INVALIDPARAM;
    }
    if (scrivi) {
        if (prop == 4) {
            int32_t mn = (int32_t)M32(h + 16), mx = (int32_t)M32(h + 20);
            if (tutti) { d->min = mn; d->max = mx; for (int k = 0; k < d->n_assi; k++) { d->assi[k].min = mn; d->assi[k].max = mx; } }
            else { d->assi[i].min = mn; d->assi[i].max = mx; }
        } else {
            int32_t z = (int32_t)M32(h + 16);
            if (tutti) for (int k = 0; k < d->n_assi; k++) d->assi[k].zona = z;
            else d->assi[i].zona = z;
        }
    } else if (prop == 4) {
        M32(h + 16) = (uint32_t)(tutti ? d->min : d->assi[i].min);
        M32(h + 20) = (uint32_t)(tutti ? d->max : d->assi[i].max);
    } else M32(h + 16) = (uint32_t)(tutti ? 0 : d->assi[i].zona);
    return DD_OK;
}
WIN_BASE(IDirectInputDevice, SetProperty) { return proprieta(a, 1); }
WIN_BASE(IDirectInputDevice, GetProperty) { return proprieta(a, 0); }

/* DIDEVCAPS: dimensione, opzioni, tipo, assi, pulsanti, croci */
WIN_BASE(IDirectInputDevice, GetCapabilities)
{
    dispositivo *d = disp(a[0]);
    uint32_t p = a[1], n = M32(p) >= 44 ? 44 : 24;
    if (!d) return DIERR_INVALIDPARAM;
    memset(P(p), 0, n);
    M32(p) = n;
    M32(p + 4) = 1;                                   /* DIDC_ATTACHED */
    if (d->tipo == 2) {
        win_pad_stato *s = &win_pad[d->pad];
        M32(p + 8) = 4 | 5u << 8;
        M32(p + 12) = (uint32_t)s->n_assi; M32(p + 16) = (uint32_t)s->n_pulsanti; M32(p + 20) = 1;
        if (!s->collegato) M32(p + 4) = 0;
    } else if (d->tipo == 1) { M32(p + 8) = 2; M32(p + 12) = 3; M32(p + 16) = 3; }
    else { M32(p + 8) = 3; M32(p + 16) = 128; }
    return DD_OK;
}
WIN_BASE(IDirectInputDevice, GetDeviceInfo)
{
    dispositivo *d = disp(a[0]);
    if (!d) return DIERR_INVALIDPARAM;
    descrivi_dispositivo(a[1], (int)d->tipo, d->pad);
    return DD_OK;
}

/* Lo stato di un joystick nel formato del programma (DIDATAFORMAT: dimensione, dimensione di un
 * oggetto, opzioni, byte di dati, numero di oggetti, oggetti; DIOBJECTDATAFORMAT: GUID, posizione,
 * tipo, opzioni). Un oggetto senza GUID prende il prossimo asse o pulsante libero. */
static void stato_joystick(dispositivo *d, uint32_t dove, uint32_t byte)
{
    static const uint32_t ordine_assi[6] = { G_X, G_Y, G_Z, G_RX, G_RY, G_RZ };
    win_pad_stato *s = &win_pad[d->pad];
    uint32_t f = d->formato;
    int prossimo_asse = 0, prossimo_pulsante = 0, prossima_croce = 0;
    if (!f) return;
    for (uint32_t i = 0, n = M32(f + 16); i < n && i < 256; i++) {
        uint32_t o = M32(f + 20) + i * M32(f + 4), g = guid_dinput(M32(o)), ofs = M32(o + 4), tipo = M32(o + 8);
        uint32_t istanza = (tipo >> 8) & 0xffff;
        int quale = istanza == 0xffff ? -1 : (int)istanza;
        if ((tipo & 3) || g == G_X || g == G_Y || g == G_Z || g == G_RX || g == G_RY || g == G_RZ || g == G_CURSORE) {
            int asse = -1;                            /* posto in s->assi: X Y Z R(=Rx) U(=Ry) V(=Rz) */
            for (int k = 0; k < 6; k++) if (g == ordine_assi[k]) asse = k;
            if (g == 0) asse = quale >= 0 ? quale : prossimo_asse++;
            if (ofs + 4 > byte) continue;
            int posto = asse_di(d, ofs);
            int32_t mn = posto >= 0 ? d->assi[posto].min : d->min, mx = posto >= 0 ? d->assi[posto].max : d->max;
            double v = asse >= 0 && asse < 6 && asse < s->n_assi ? s->assi[asse] / 65535.0 : 0.5;
            if (g == G_CURSORE) v = 0;
            if (posto >= 0 && d->assi[posto].zona > 0) {       /* zona morta in decimillesimi */
                double c = v * 2 - 1, z = d->assi[posto].zona / 10000.0;
                c = fabs(c) <= z || z >= 1 ? 0 : (c - (c > 0 ? z : -z)) / (1 - z);
                v = (c + 1) / 2;
            }
            M32(dove + ofs) = (uint32_t)(int32_t)lround(mn + v * ((double)mx - mn));
        } else if ((tipo & 0x0c) || g == G_PULSANTE) {
            int b = quale >= 0 ? quale : prossimo_pulsante++;
            if (ofs < byte) M8(dove + ofs) = b < 32 && (s->pulsanti >> b & 1) ? 0x80 : 0;
        } else if ((tipo & 0x10) || g == G_POV) {
            int croce = quale >= 0 ? quale : prossima_croce++;    /* il pad ne ha una sola */
            if (ofs + 4 <= byte) M32(dove + ofs) = s->pov < 0 || croce > 0 ? 0xffffffffu : (uint32_t)s->pov;
        }
    }
}

WIN_BASE(IDirectInputDevice, GetDeviceState)
{
    /* oggetto, byte, dove: 256 byte = la tastiera, un byte per tasto, 0x80 se premuto */
    dispositivo *d = disp(a[0]);
    win_eventi();
    memset(P(a[2]), 0, a[1]);
    if (d && d->tipo == 2) {
        if (!win_pad[d->pad].collegato) return DIERR_INPUTLOST;
        stato_joystick(d, a[2], a[1]);
        return DD_OK;
    }
    if (a[1] == 256)
        for (int k = 0; k < 256; k++) M8(a[2] + (uint32_t)k) = win_tasti_dik[k] ? 0x80 : 0;
    return DD_OK;
}

/* --- suono ---------------------------------------------------------------------------------- */
/* I buffer stanno nella memoria del programma. win_mescola_suono() li mescola in un'uscita stereo
 * a 16 bit: la chiama chi ha una scheda audio vera (winfinto_sdl.c), da un altro thread. Senza,
 * nessun suono parte mai e GetStatus dice sempre "ha già finito". */
typedef struct {
    uint32_t byte, dati, suona, ciclo, canali, frequenza, bit, frequenza_ora, primario;
    uint32_t musica;                     /* 1: segue il volume della musica (win_suono_musica) */
    uint32_t usi;                        /* dove sta il conto di quanti buffer usano questi dati (i duplicati) */
    int32_t volume, pan;                 /* centesimi di decibel: 0 = pieno, -10000 = muto */
    double posizione;                    /* in campioni, con la parte frazionaria */
} suono;
#define SUONI 512
static uint32_t suoni[SUONI];
int win_suono_vero;
int win_suono_volume = 100;              /* --suono-volume, in percento: i suoni del programma, non la musica */
WIN_DEBOLE(win_suono_blocca) void win_suono_blocca(void) { }
WIN_DEBOLE(win_suono_sblocca) void win_suono_sblocca(void) { }

static uint32_t nuovo_suono(void)
{
    uint32_t o = win_crea_oggetto("IDirectSoundBuffer", sizeof(suono));
    for (int k = 0; k < SUONI; k++)
        if (!suoni[k]) { suoni[k] = o; break; }
    return o;
}
static uint32_t campione_byte(const suono *s) { return s->canali * s->bit / 8; }

/* Il buffer (l'oggetto di DirectSound) è musica: vale --cd-volume invece di --suono-volume. Per i programmi che
 * suonano la musica come un suono qualsiasi; quale sia lo sa solo il progetto. */
void win_suono_musica(uint32_t oggetto, int si) { if (oggetto) ((suono *)win_dati_oggetto(oggetto))->musica = si != 0; }

void win_mescola_suono(int16_t *uscita, int campioni, int frequenza)
{
    static int32_t somma[8192 * 2];
    if (campioni > 8192) campioni = 8192;
    memset(somma, 0, sizeof(int32_t) * 2 * (size_t)campioni);
    for (int k = 0; k < SUONI; k++) {
        if (!suoni[k]) continue;
        suono *s = win_dati_oggetto(suoni[k]);
        uint32_t cb = campione_byte(s), quanti = cb ? s->byte / cb : 0;
        if (!s->suona || s->primario || !quanti || s->volume <= -9000) {
            if (s->suona && quanti && !s->primario) {       /* muto, ma il tempo passa lo stesso */
                s->posizione += (double)campioni * s->frequenza_ora / frequenza;
                if (s->posizione >= quanti) { if (s->ciclo) s->posizione -= quanti * (uint32_t)(s->posizione / quanti); else { s->suona = 0; s->posizione = 0; } }
            }
            continue;
        }
        double passo = (double)s->frequenza_ora / frequenza, v = pow(10.0, s->volume / 2000.0);
        v *= (s->musica ? win_cd_volume : win_suono_volume) / 100.0;
        int32_t sin = (int32_t)(256 * v * (s->pan > 0 ? pow(10.0, -s->pan / 2000.0) : 1.0));
        int32_t des = (int32_t)(256 * v * (s->pan < 0 ? pow(10.0, s->pan / 2000.0) : 1.0));
        for (int i = 0; i < campioni; i++) {
            uint32_t n = (uint32_t)s->posizione;
            if (n >= quanti) {
                if (!s->ciclo) { s->suona = 0; s->posizione = 0; break; }
                s->posizione -= quanti; n = (uint32_t)s->posizione;
                if (n >= quanti) { s->posizione = 0; n = 0; }
            }
            uint32_t p = s->dati + n * cb;
            int32_t l, r;
            if (s->bit == 8) { l = ((int32_t)M8(p) - 128) << 8; r = s->canali > 1 ? ((int32_t)M8(p + 1) - 128) << 8 : l; }
            else { l = (int16_t)M16(p); r = s->canali > 1 ? (int16_t)M16(p + 2) : l; }
            somma[2 * i] += l * sin >> 8; somma[2 * i + 1] += r * des >> 8;
            s->posizione += passo;
        }
    }
    win_cd_mescola(somma, campioni, frequenza);         /* la musica del CD (winfinto_cd.c) */
    for (int i = 0; i < 2 * campioni; i++)
        uscita[i] = (int16_t)(somma[i] > 32767 ? 32767 : somma[i] < -32768 ? -32768 : somma[i]);
}

WIN_BASE(IDirectSound, SetCooperativeLevel) { return DD_OK; }
WIN_BASE(IDirectSound, CreateSoundBuffer)
{
    /* oggetto, descrizione (dimensione, opzioni, byte del buffer, 0, formato), dove metterlo, 0 */
    uint32_t o = nuovo_suono(), f = M32(a[1] + 16);
    suono *s = win_dati_oggetto(o);
    s->primario = M32(a[1] + 4) & 1;
    s->byte = M32(a[1] + 8) ? M32(a[1] + 8) : 65536;           /* il buffer primario non ha dimensione */
    s->dati = G(win_alloca(s->byte + 16, 1));
    s->usi = G(win_alloca(4, 1));
    M32(s->usi) = 1;
    s->canali = f ? M16(f + 2) : 2; s->frequenza = f ? M32(f + 4) : 22050; s->bit = f ? M16(f + 14) : 16;
    if (s->canali < 1 || s->canali > 2) s->canali = 1;
    if (s->bit != 8 && s->bit != 16) s->bit = 16;
    s->frequenza_ora = s->frequenza;
    if (s->bit == 8) memset(P(s->dati), 0x80, s->byte);          /* silenzio, per i campioni a 8 bit */
    M32(a[2]) = o;
    return DD_OK;
}
WIN_BASE(IDirectSound, DuplicateSoundBuffer)
{
    /* oggetto, buffer da copiare, dove mettere il nuovo: stessi dati, stato suo */
    uint32_t o = nuovo_suono();
    suono *s = win_dati_oggetto(o), *da = win_dati_oggetto(a[1]);
    *s = *da;
    s->suona = 0; s->posizione = 0;
    if (s->usi) M32(s->usi)++;
    M32(a[2]) = o;
    return DD_OK;
}
WIN_BASE(IDirectSoundBuffer, Release)
{
    uint32_t n = M32(a[0] + 4) ? --M32(a[0] + 4) : 0;
    if (!n) {
        win_suono_blocca();
        suono *s = win_dati_oggetto(a[0]);
        s->suona = 0;
        for (int k = 0; k < SUONI; k++) if (suoni[k] == a[0]) suoni[k] = 0;
        /* i dati tornano liberi quando se ne va l'ultimo buffer che li usa; l'oggetto resta, vuoto */
        if (s->dati && s->usi && !--M32(s->usi)) { win_libera(P(s->dati)); win_libera(P(s->usi)); }
        s->dati = s->usi = 0;
        win_suono_sblocca();
    }
    return n;
}
WIN_BASE(IDirectSoundBuffer, GetCaps)
{
    suono *s = win_dati_oggetto(a[0]);
    if (M32(a[1]) >= 12) { M32(a[1] + 4) = s->primario; M32(a[1] + 8) = s->byte; }
    return DD_OK;
}
WIN_BASE(IDirectSoundBuffer, GetFormat)
{
    suono *s = win_dati_oggetto(a[0]);
    uint32_t f = a[1];
    if (f && a[2] >= 16) {
        M16(f) = 1; M16(f + 2) = (uint16_t)s->canali; M32(f + 4) = s->frequenza;
        M32(f + 8) = s->frequenza * campione_byte(s); M16(f + 12) = (uint16_t)campione_byte(s); M16(f + 14) = (uint16_t)s->bit;
    }
    if (a[3]) M32(a[3]) = 16;
    return DD_OK;
}
WIN_BASE(IDirectSoundBuffer, SetFormat)
{
    suono *s = win_dati_oggetto(a[0]);
    win_log("formato del suono in uscita chiesto: %u Hz, %u bit, %u canali", M32(a[1] + 4), M16(a[1] + 14), M16(a[1] + 2));
    s->canali = M16(a[1] + 2); s->frequenza = s->frequenza_ora = M32(a[1] + 4); s->bit = M16(a[1] + 14);
    return DD_OK;
}
WIN_BASE(IDirectSoundBuffer, Lock)
{
    /* oggetto, da dove, quanti byte, primo pezzo, sua lunghezza, secondo pezzo, sua lunghezza, opzioni */
    suono *s = win_dati_oggetto(a[0]);
    if (!s->dati) { M32(a[3]) = 0; M32(a[4]) = 0; return 0x88780096u; }               /* già rilasciato: DSERR_BUFFERLOST */
    uint32_t da = a[7] & 2 ? 0 : a[1] % s->byte, n = a[7] & 2 ? s->byte : a[2];      /* 2 = tutto il buffer */
    if (a[7] & 1) da = (uint32_t)s->posizione * campione_byte(s) % s->byte;          /* 1 = da dove sta scrivendo */
    if (n > s->byte) n = s->byte;
    uint32_t primo = n < s->byte - da ? n : s->byte - da;
    M32(a[3]) = s->dati + da; M32(a[4]) = primo;
    if (a[5]) M32(a[5]) = n > primo ? s->dati : 0;
    if (a[6]) M32(a[6]) = n - primo;
    return DD_OK;
}
WIN_BASE(IDirectSoundBuffer, Unlock)     { return DD_OK; }
WIN_BASE(IDirectSoundBuffer, Play)
{
    /* oggetto, 0, priorità, opzioni (1 = a ciclo continuo) */
    suono *s = win_dati_oggetto(a[0]);
    win_suono_blocca();
    s->ciclo = a[3] & 1;
    s->suona = win_suono_vero && !s->primario;       /* senza scheda audio non parte: ha già finito */
    win_suono_sblocca();
    return DD_OK;
}
WIN_BASE(IDirectSoundBuffer, Stop)
{
    win_suono_blocca();
    ((suono *)win_dati_oggetto(a[0]))->suona = 0;
    win_suono_sblocca();
    return DD_OK;
}
WIN_BASE(IDirectSoundBuffer, GetStatus)
{
    suono *s = win_dati_oggetto(a[0]);
    M32(a[1]) = s->suona ? 1 | (s->ciclo ? 4 : 0) : 0;
    return DD_OK;
}
WIN_BASE(IDirectSoundBuffer, GetCurrentPosition)
{
    /* oggetto, dove sta suonando, da dove si può scrivere (un po' più avanti): in byte */
    suono *s = win_dati_oggetto(a[0]);
    uint32_t cb = campione_byte(s), p = (uint32_t)s->posizione * cb % s->byte;
    if (a[1]) M32(a[1]) = p;
    if (a[2]) M32(a[2]) = (p + s->frequenza_ora / 50 * cb) % s->byte;
    return DD_OK;
}
WIN_BASE(IDirectSoundBuffer, SetCurrentPosition)
{
    suono *s = win_dati_oggetto(a[0]);
    win_suono_blocca();
    s->posizione = campione_byte(s) ? a[1] % s->byte / campione_byte(s) : 0;
    win_suono_sblocca();
    return DD_OK;
}
WIN_BASE(IDirectSoundBuffer, SetVolume)    { ((suono *)win_dati_oggetto(a[0]))->volume = (int32_t)a[1]; return DD_OK; }
WIN_BASE(IDirectSoundBuffer, SetPan)       { ((suono *)win_dati_oggetto(a[0]))->pan = (int32_t)a[1]; return DD_OK; }
WIN_BASE(IDirectSoundBuffer, SetFrequency)
{
    suono *s = win_dati_oggetto(a[0]);
    s->frequenza_ora = a[1] ? a[1] : s->frequenza;   /* 0 = quella originale */
    return DD_OK;
}
WIN_BASE(IDirectSoundBuffer, GetVolume)    { M32(a[1]) = (uint32_t)((suono *)win_dati_oggetto(a[0]))->volume; return DD_OK; }
WIN_BASE(IDirectSoundBuffer, GetPan)       { M32(a[1]) = (uint32_t)((suono *)win_dati_oggetto(a[0]))->pan; return DD_OK; }
WIN_BASE(IDirectSoundBuffer, GetFrequency) { M32(a[1]) = ((suono *)win_dati_oggetto(a[0]))->frequenza_ora; return DD_OK; }
