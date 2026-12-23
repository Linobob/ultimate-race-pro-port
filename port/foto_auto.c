/* foto_auto.c — le figure grandi delle auto nei nostri menu (nota 58).
 *
 * Nei dati del gioco le auto ci sono solo in piccolo (INTER/BMAPS/CARCOLn.TGA, 64x24, e MISCPICT/CARSPICT.TGA,
 * sedici figure da 64x32). Nella pagina "Choose a car" del 1998 l'auto è invece 3D: una giostra di auto che il
 * gioco disegna da sé, con il suo motore 3D software, in un'immagine a 16 bit (DISPLAYCARCHOICE, 0x440d10).
 * Qui usiamo lo stesso disegno per fare una "fotografia" di ogni auto:
 * - 0x4626c0 (ECX = 16 auto) prepara la scena della giostra e 0x4627f0 la chiude;
 * - 0x495470 (ECX larghezza, EDX altezza; sulla pila bit 16, 8 e un nome; `ret 0xc`) crea un'immagine del gioco
 *   (+0 passo, +4 larghezza, +8 altezza, +0x14 la superficie DirectDraw), 0x4954d0 (ECX) la libera;
 * - 0x462890 (ECX auto, EDX 16; sulla pila 0 e l'immagine; `ret 8`) disegna la giostra nell'immagine, ferma
 *   sull'auto ECX se 0x567574 vale 1; l'auto gira su se stessa di MF64(0x837360) radianti;
 * - 0x462a80 (ECX = l'auto, numero a +1) mette ogni auto al suo posto della giostra: qui, durante la fotografia,
 *   le vicine vanno dove il gioco mette quelle fuori vista (il ramo a 0x462b0a), così resta l'auto sola.
 * Il disegno non cancella l'immagine: la riempiamo di magenta prima e il magenta diventa trasparente.
 * L'immagine è tre volte più grande della figura che teniamo (FOTO_RIDUCI): rimpicciolirla smussa i bordi.
 * Su uno schermo largo gioco.c allarga la vista del gioco (fascia e focale): durante le fotografie no.
 *
 * Le figure si fanno tutte insieme la prima volta che servono (circa un secondo e mezzo qui) e si tengono
 * in foto-auto-N/autoNN.tga, nella cartella cache dei dati importati o (sviluppo) nelle scritture del gioco: le volte dopo si leggono da lì. Se mancano i banchi
 * delle auto (BNK/CAREDI*), o qualcosa non va, i menu tornano alle figure piccole del gioco.
 * URP_FOTO_AUTO=no: niente fotografie (le figure piccole, come prima).
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <sys/stat.h>
#include <time.h>
#include "winfinto.h"

void f_4626c0(void), f_4627f0(void), f_462890(void), f_495470(void), f_4954d0(void), f_4a3080(void);
void f_47c040(void), f_461080(void), f_4810c0(void), f_481140(void);
int urp_percorso(const char *dentro, char *vero, size_t n, int per_scrivere);      /* menu.c */
void urp_fascia_sospesa(int si);                                                   /* gioco.c */

#define AUTO 16
#define FOTO_VERSIONE 1                 /* cambiarla se cambia il modo di farle: le vecchie si rifanno */
#define FOTO_L 3060                     /* l'immagine in cui il gioco disegna (la sua pagina usa 510x280) */
#define FOTO_H 1680
#define FOTO_RIDUCI 3                   /* la figura tenuta è FOTO_RIDUCI volte più piccola */
#define FOTO_ANGOLO 2.3                 /* radianti: l'auto vista di tre quarti, dal davanti a sinistra */
#define MAGENTA 0xf81fu                 /* il fondo, in RGB 565 */

static struct { int l, h; uint8_t *rgba; } foto[AUTO];
static int stato;                       /* 0 da provare, 1 pronte, -1 non si possono fare */
static int sola = -1;                   /* durante una fotografia: l'unica auto della giostra */

/* 0x462a80 durante una fotografia: le auto diverse da `sola` lontanissime, come quelle fuori dalla giostra
 * (0x462b0a: posizione (0, 0, -100000) passata a 0x461080 come double, poi 0x4810c0 e 0x481140). */
void f_462a80_originale(void);
void f_462a80(void)
{
    uint32_t a = ECX;
    if (sola < 0 || (int8_t)M8(a + 1) == sola) { f_462a80_originale(); return; }
    ECX = a; ESP -= 4; f_47c040();
    uint32_t q = EAX;
    static const uint32_t ARGOMENTI[12] = { 0, 0, 0, 0, 0xc0f86a00u, 0, 0, 0, 0, 0, 0, 0 };
    for (int k = 0; k < 12; k++) PUSH32(ARGOMENTI[k]);
    EDX = q; ECX = 0; ESP -= 4; f_461080();
    ECX = a; ESP -= 4; f_4810c0();
    ECX = a; ESP -= 4; f_481140();
    ESP += 4;                                   /* il suo ret */
}

/* Una fotografia dell'auto n in un'immagine del gioco l x h; rende i suoi pixel a 16 bit (da liberare) o NULL. */
static uint16_t *fotografa(int n, int l, int h)
{
    PUSH32(0x5263acu);                          /* "CarView Bmap in DA_Cars": il nome che le dà il gioco */
    PUSH32(8); PUSH32(16);
    ECX = (uint32_t)l; EDX = (uint32_t)h; ESP -= 4; f_495470();
    uint32_t imm = EAX;
    if (!imm || M32(imm + 4) != (uint32_t)l || M32(imm + 8) != (uint32_t)h || !M32(imm + 0x14)) return NULL;
    uint32_t passo = M32(imm);
    uint8_t *pixel = P(win_pixel_superficie(M32(imm + 0x14)));
    for (int y = 0; y < h; y++) for (int x = 0; x < l; x++) ((uint16_t *)(pixel + (size_t)y * passo))[x] = MAGENTA;
    ESP -= 4; f_4a3080(); ESP -= 4; f_4a3080();  /* il giro di 0x462890 fa girare l'auto del tempo passato: quasi 0 */
    M32(0x567574) = 1;                          /* la giostra subito ferma sull'auto n */
    MF64(0x837360) = FOTO_ANGOLO;
    sola = n;
    PUSH32(imm); PUSH32(0);
    ECX = (uint32_t)n; EDX = AUTO; ESP -= 4; f_462890();
    sola = -1;
    uint16_t *copia = malloc((size_t)l * (size_t)h * 2);
    if (copia) for (int y = 0; y < h; y++) memcpy(copia + (size_t)y * (size_t)l, pixel + (size_t)y * passo, (size_t)l * 2);
    ECX = imm; ESP -= 4; f_4954d0();
    return copia;
}

/* Dai pixel a 16 bit col fondo magenta alla figura RGBA ritagliata e rimpicciolita (media dei pixel, con l'alfa). */
static int rimpicciolisci(const uint16_t *s, int l, int h, int n)
{
    int x0 = l, y0 = h, x1 = -1, y1 = -1;
    for (int y = 0; y < h; y++) for (int x = 0; x < l; x++)
        if (s[(size_t)y * (size_t)l + (size_t)x] != MAGENTA) {
            if (x < x0) x0 = x;
            if (x > x1) x1 = x;
            if (y < y0) y0 = y;
            if (y > y1) y1 = y;
        }
    if (x1 < 0) return 0;                       /* niente auto */
    int r = FOTO_RIDUCI, bordo = r;             /* un pixel trasparente attorno */
    x0 -= bordo; y0 -= bordo; x1 += bordo; y1 += bordo;
    int fl = (x1 - x0 + r) / r, fh = (y1 - y0 + r) / r;
    uint8_t *d = calloc((size_t)fl * (size_t)fh, 4);
    if (!d) return 0;
    for (int fy = 0; fy < fh; fy++) for (int fx = 0; fx < fl; fx++) {
        unsigned sr = 0, sg = 0, sb = 0, sa = 0;
        for (int j = 0; j < r; j++) for (int i = 0; i < r; i++) {
            int x = x0 + fx * r + i, y = y0 + fy * r + j;
            if (x < 0 || y < 0 || x >= l || y >= h) continue;
            uint16_t c = s[(size_t)y * (size_t)l + (size_t)x];
            if (c == MAGENTA) continue;
            sr += (c >> 11) * 255u / 31u; sg += ((c >> 5) & 63u) * 255u / 63u; sb += (c & 31u) * 255u / 31u; sa++;
        }
        uint8_t *p = d + ((size_t)fy * (size_t)fl + (size_t)fx) * 4;
        if (sa) { p[0] = (uint8_t)(sr / sa); p[1] = (uint8_t)(sg / sa); p[2] = (uint8_t)(sb / sa); p[3] = (uint8_t)(sa * 255u / (unsigned)(r * r)); }
    }
    foto[n].l = fl; foto[n].h = fh; foto[n].rgba = d;
    return 1;
}

/* ---- le figure fatte, nelle scritture: TGA a 32 bit compressa (RLE), dall'alto in basso ---- */
static void nome_file(int n, char *nome, size_t k)
{
    /* con i dati importati stanno in DATI/cache: RecompLauncher non la mette nelle copie dei salvataggi */
    if (win_dati) {
        char c[1100];
        snprintf(c, sizeof c, "%s/cache", win_dati);
        mkdir(c, 0777);
        snprintf(nome, k, "%s/foto-auto-%d/auto%02d.tga", c, FOTO_VERSIONE, n + 1);
        return;
    }
    snprintf(nome, k, "%s/foto-auto-%d/auto%02d.tga", win_opz.scritture, FOTO_VERSIONE, n + 1);
}

static void salva(int n)
{
    char nome[1200];
    if (!win_opz.scritture || !foto[n].rgba) return;
    nome_file(n, nome, sizeof nome);
    char *barra = strrchr(nome, '/');
    *barra = 0; mkdir(nome, 0755); *barra = '/';
    FILE *f = fopen(nome, "wb");
    if (!f) return;
    uint8_t t[18] = { 0, 0, 10 };
    t[12] = (uint8_t)foto[n].l; t[13] = (uint8_t)(foto[n].l >> 8); t[14] = (uint8_t)foto[n].h; t[15] = (uint8_t)(foto[n].h >> 8);
    t[16] = 32; t[17] = 0x28;                   /* 8 bit di alfa, dall'alto */
    fwrite(t, 1, sizeof t, f);
    for (int y = 0; y < foto[n].h; y++) {       /* i pacchetti non passano da una riga all'altra */
        const uint8_t *r = foto[n].rgba + (size_t)y * (size_t)foto[n].l * 4;
        for (int x = 0; x < foto[n].l;) {
            int k = 1;
            while (x + k < foto[n].l && k < 128 && !memcmp(r + (size_t)(x + k) * 4, r + (size_t)x * 4, 4)) k++;
            if (k > 1) {
                const uint8_t *p = r + (size_t)x * 4;
                uint8_t q[5] = { (uint8_t)(0x80 | (k - 1)), p[2], p[1], p[0], p[3] };
                fwrite(q, 1, 5, f);
            } else {                            /* pixel diversi di fila, fino al prossimo uguale */
                while (x + k < foto[n].l && k < 128 && (x + k + 1 >= foto[n].l || memcmp(r + (size_t)(x + k) * 4, r + (size_t)(x + k + 1) * 4, 4))) k++;
                fputc(k - 1, f);
                for (int i = 0; i < k; i++) { const uint8_t *p = r + (size_t)(x + i) * 4; uint8_t q[4] = { p[2], p[1], p[0], p[3] }; fwrite(q, 1, 4, f); }
            }
            x += k;
        }
    }
    fclose(f);
}

static int carica(int n)
{
    char nome[1200];
    if (!win_opz.scritture) return 0;
    nome_file(n, nome, sizeof nome);
    FILE *f = fopen(nome, "rb");
    if (!f) return 0;
    uint8_t t[18];
    int ok = fread(t, 1, sizeof t, f) == sizeof t && t[2] == 10 && t[16] == 32 && (t[17] & 0x20);
    int l = t[12] | t[13] << 8, h = t[14] | t[15] << 8;
    uint8_t *d = ok && l > 0 && h > 0 && l <= 4096 && h <= 4096 ? malloc((size_t)l * (size_t)h * 4) : NULL;
    size_t i = 0, tot = (size_t)l * (size_t)h;
    if (d) fseek(f, 18 + t[0], SEEK_SET);
    while (d && i < tot) {
        int c = fgetc(f), k = (c & 127) + 1;
        if (c < 0 || i + (size_t)k > tot) break;
        uint8_t q[4];
        for (int j = 0; j < k; j++, i++) {
            if ((j == 0 || !(c & 128)) && fread(q, 1, 4, f) != 4) { k = -1; break; }
            uint8_t *p = d + i * 4; p[0] = q[2]; p[1] = q[1]; p[2] = q[0]; p[3] = q[3];
        }
        if (k < 0) break;
    }
    fclose(f);
    if (!d || i < tot) { free(d); return 0; }
    foto[n].l = l; foto[n].h = h; foto[n].rgba = d;
    return 1;
}

static double ora_ms(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (double)t.tv_sec * 1e3 + (double)t.tv_nsec / 1e6;
}

static int banchi_delle_auto(void)
{
    static const char *const FILE_[] = { "BNK\\CAREDI.BF", "BNK\\CAREDI.BD", "BNK\\CAREDI.BP", "BNK\\CAREDI.BV",
                                         "BNK\\CAREDI1.BF", "BNK\\CAREDI1.BD", "BNK\\CAREDI1.BP", "BNK\\CAREDI1.BV" };
    char vero[1200];
    for (unsigned k = 0; k < sizeof FILE_ / sizeof *FILE_; k++) {
        FILE *f = urp_percorso(FILE_[k], vero, sizeof vero, 0) ? NULL : fopen(vero, "rb");
        if (!f) { win_log("Foto delle auto: manca %s, restano le figure piccole", FILE_[k]); return 0; }
        fclose(f);
    }
    return 1;
}

/* Tutte le figure: quelle già fatte dalle scritture, le altre dal gioco (si fanno insieme: preparare e chiudere
 * la scena costa più di una fotografia). Da chiamare dentro i nostri menu, a pagine del gioco chiuse. */
static void prepara(void)
{
    const char *scelta = getenv("URP_FOTO_AUTO");
    if (scelta && !strcmp(scelta, "no")) { stato = -1; return; }
    int mancano = 0;
    for (int n = 0; n < AUTO; n++) if (!carica(n)) mancano++;
    if (!mancano) { stato = 1; win_log("Foto delle auto: lette da foto-auto-%d", FOTO_VERSIONE); return; }
    if (!banchi_delle_auto()) { stato = -1; return; }
    double t0 = ora_ms();
    uint32_t ebx = EBX, esi = ESI, edi = EDI, ebp = EBP;
    urp_fascia_sospesa(1);
    ECX = AUTO; ESP -= 4; f_4626c0();
    uint16_t *prova = fotografa(0, 64, 32);     /* la prima dopo la preparazione esce vuota */
    free(prova);
    int fatte = 0;
    for (int n = 0; n < AUTO; n++) {
        if (foto[n].rgba) continue;
        uint16_t *s = fotografa(n, FOTO_L, FOTO_H);
        if (s && rimpicciolisci(s, FOTO_L, FOTO_H, n)) { salva(n); fatte++; }
        free(s);
    }
    ESP -= 4; f_4627f0();
    urp_fascia_sospesa(0);
    EBX = ebx; ESI = esi; EDI = edi; EBP = ebp;
    win_log("Foto delle auto: %d fatte in %.0f ms (%dx%d), in foto-auto-%d", fatte, ora_ms() - t0,
            foto[0].l, foto[0].h, FOTO_VERSIONE);
    stato = 1;
}

/* La figura grande dell'auto n (RGBA, dall'alto in basso), o 0 se non c'è: allora si usa quella piccola. */
int urp_foto_auto(int n, int *l, int *h, const uint8_t **rgba)
{
    if (n < 0 || n >= AUTO) return 0;
    if (!stato) prepara();
    if (stato < 0 || !foto[n].rgba) return 0;
    *l = foto[n].l; *h = foto[n].h; *rgba = foto[n].rgba;
    return 1;
}
