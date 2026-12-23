/* winfinto_importa.c — importazione dei dati di un programma dal disco di chi gioca.
 *
 * Il codice tradotto si può distribuire già compilato, ma i dati (l'eseguibile originale, da cui
 * si leggono le sezioni, e i file del gioco) li mette chi gioca, dal suo CD. Qui si copiano in una
 * cartella dei dati (win_cartella_dati(): ~/.local/share/NOME su Linux), con questa disposizione:
 *
 *   DATI/cd/CARTELLA/...     i file del programma, come stanno sul CD (CARTELLA = win_importa.cartella)
 *   DATI/musica/NN.wav       le tracce audio del CD, se c'erano (una per traccia, 44,1 kHz stereo)
 *   DATI/scritture/          i file che il programma scrive
 *   DATI/impostazioni.txt    le impostazioni del menu iniziale
 *
 * Sorgenti accettate da win_importa_da():
 *   - una cartella: il CD montato, una sua copia, o la cartella dove il gioco è installato
 *     (con dentro CARTELLA/ESEGUIBILE, oppure direttamente ESEGUIBILE); maiuscole e minuscole
 *     non contano;
 *   - un'immagine del CD: .iso (2048 byte per settore), .bin/.img grezza (2352, MODE1 o MODE2
 *     forma 1) o .cue con i suoi BIN; nomi lunghi Joliet se ci sono; dalle tracce audio del .cue
 *     vengono le WAV della musica;
 *   - su Linux, il lettore CD vero: la cartella dove è montato (/media/...) per i dati, e
 *     il dispositivo (/dev/sr0) letto direttamente per le tracce audio;
 *   - una cartella con solo WAV numerati (o un .cue di solo audio): importa solo la musica;
 *   - uno .zip con dentro una di queste cose (la cartella del gioco, un .iso, un .cue con i suoi
 *     .bin): si scompatta in DATI/zip-temporaneo, si importa da lì e la cartella si cancella.
 * L'eseguibile si controlla con l'impronta SHA-1 (win_importa.sha1): il codice tradotto vale
 * solo per quella versione. (retro-tools, licenza MIT)
 */
#define _GNU_SOURCE
#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>
#include <limits.h>
#ifdef __linux__
#include <fcntl.h>
#include <sys/ioctl.h>
#include <linux/cdrom.h>
#endif
#include "winfinto.h"

win_importazione win_importa;

#define crea_cartella(p) mkdir(p, 0777)

/* --- piccole cose ---------------------------------------------------------------------------- */

static int errore(char *dove, size_t n, const char *formato, ...)
{
    va_list a;
    va_start(a, formato);
    if (dove && n) vsnprintf(dove, n, formato, a);
    va_end(a);
    return -1;
}

/* Come errore(), ma la copia di chi gioca non c'entra (disco pieno, cartella protetta...): win_prepara()
 * lo distingue, perché un launcher non chieda un'altra copia quando quella data andava bene. */
static int guasto_nostro;
static int guasto(char *dove, size_t n, const char *formato, ...)
{
    va_list a;
    va_start(a, formato);
    if (dove && n) vsnprintf(dove, n, formato, a);
    va_end(a);
    guasto_nostro = 1;
    return -1;
}

static int e_cartella(const char *p) { struct stat s; return !stat(p, &s) && S_ISDIR(s.st_mode); }
static int e_file(const char *p) { struct stat s; return !stat(p, &s) && S_ISREG(s.st_mode); }

static int finisce_con(const char *s, const char *coda)
{
    size_t a = strlen(s), b = strlen(coda);
    return a >= b && !strcasecmp(s + a - b, coda);
}

/* Crea la cartella e quelle sopra. */
static int crea_cartelle(const char *percorso)
{
    char p[1024];
    snprintf(p, sizeof p, "%s", percorso);
    for (char *c = p + 1; *c; c++)
        if (*c == '/') { *c = 0; crea_cartella(p); *c = '/'; }
    return crea_cartella(p) && errno != EEXIST ? -1 : 0;
}

/* Il nome vero (con le sue maiuscole) di `nome` dentro `cartella`, senza badare a maiuscole e
 * minuscole; 0 se c'è. */
static int trova_nome(const char *cartella, const char *nome, char *vero, size_t n)
{
    DIR *d = opendir(cartella);
    if (!d) return -1;
    struct dirent *e;
    int r = -1;
    while ((e = readdir(d)))
        if (!strcasecmp(e->d_name, nome)) { snprintf(vero, n, "%s", e->d_name); r = 0; break; }
    closedir(d);
    return r;
}

/* Risolve un percorso relativo ("A/B/c.exe") dentro `base` senza badare alle maiuscole. */
static int risolvi(const char *base, const char *relativo, char *out, size_t n)
{
    char tmp[1024], pezzo[256], vero[256];
    snprintf(out, n, "%s", base);
    snprintf(tmp, sizeof tmp, "%s", relativo);
    for (char *s = tmp, *f; *s; s = f) {
        f = strchr(s, '/');
        size_t l = f ? (size_t)(f - s) : strlen(s);
        snprintf(pezzo, sizeof pezzo, "%.*s", (int)l, s);
        f = f ? f + 1 : s + l;
        if (!pezzo[0]) continue;
        if (trova_nome(out, pezzo, vero, sizeof vero)) return -1;
        size_t o = strlen(out);
        snprintf(out + o, n - o, "/%s", vero);
    }
    return 0;
}

/* --- SHA-1 ----------------------------------------------------------------------------------- */

typedef struct { uint32_t h[5]; uint64_t n; uint8_t blocco[64]; int usati; } sha1;

static uint32_t ruota(uint32_t x, int k) { return x << k | x >> (32 - k); }

static void sha1_blocco(sha1 *s, const uint8_t *b)
{
    uint32_t w[80], a = s->h[0], bb = s->h[1], c = s->h[2], d = s->h[3], e = s->h[4];
    for (int i = 0; i < 16; i++) w[i] = (uint32_t)b[4 * i] << 24 | b[4 * i + 1] << 16 | b[4 * i + 2] << 8 | b[4 * i + 3];
    for (int i = 16; i < 80; i++) w[i] = ruota(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);
    for (int i = 0; i < 80; i++) {
        uint32_t f, k;
        if (i < 20) { f = (bb & c) | (~bb & d); k = 0x5a827999; }
        else if (i < 40) { f = bb ^ c ^ d; k = 0x6ed9eba1; }
        else if (i < 60) { f = (bb & c) | (bb & d) | (c & d); k = 0x8f1bbcdc; }
        else { f = bb ^ c ^ d; k = 0xca62c1d6; }
        uint32_t t = ruota(a, 5) + f + e + k + w[i];
        e = d; d = c; c = ruota(bb, 30); bb = a; a = t;
    }
    s->h[0] += a; s->h[1] += bb; s->h[2] += c; s->h[3] += d; s->h[4] += e;
}

static void sha1_inizia(sha1 *s)
{
    static const uint32_t h[5] = { 0x67452301, 0xefcdab89, 0x98badcfe, 0x10325476, 0xc3d2e1f0 };
    memcpy(s->h, h, sizeof h);
    s->n = 0; s->usati = 0;
}

static void sha1_aggiungi(sha1 *s, const uint8_t *p, size_t n)
{
    s->n += n;
    while (n) {
        size_t l = 64 - (size_t)s->usati < n ? 64 - (size_t)s->usati : n;
        memcpy(s->blocco + s->usati, p, l);
        s->usati += (int)l; p += l; n -= l;
        if (s->usati == 64) { sha1_blocco(s, s->blocco); s->usati = 0; }
    }
}

static void sha1_fine(sha1 *s, char esa[41])
{
    uint64_t bit = s->n * 8;
    uint8_t uno = 0x80, zero = 0, lun[8];
    sha1_aggiungi(s, &uno, 1);
    while (s->usati != 56) sha1_aggiungi(s, &zero, 1);
    for (int i = 0; i < 8; i++) lun[i] = (uint8_t)(bit >> (56 - 8 * i));
    sha1_aggiungi(s, lun, 8);
    for (int i = 0; i < 20; i++) sprintf(esa + 2 * i, "%02x", (s->h[i / 4] >> (24 - 8 * (i % 4))) & 0xff);
}

/* --- cartella dei dati ----------------------------------------------------------------------- */

const char *win_cartella_dati(void)
{
    static char p[1024];
    const char *launcher = getenv("RECOMPLAUNCHER_DATA");       /* avviati da RecompLauncher: tutto lì */
    if (launcher && launcher[0]) {
        snprintf(p, sizeof p, "%s", launcher);
#ifdef _WIN32
        for (char *c = p; *c; c++) if (*c == '\\') *c = '/';
#endif
        return p;
    }
    const char *nome = win_importa.nome_dati ? win_importa.nome_dati : "winfinto";
#ifdef _WIN32
    const char *base = getenv("APPDATA");
    snprintf(p, sizeof p, "%s/%s", base ? base : ".", nome);
    for (char *c = p; *c; c++) if (*c == '\\') *c = '/';
#else
    const char *xdg = getenv("XDG_DATA_HOME"), *casa = getenv("HOME");
    if (xdg && xdg[0]) snprintf(p, sizeof p, "%s/%s", xdg, nome);
    else snprintf(p, sizeof p, "%s/.local/share/%s", casa ? casa : ".", nome);
#endif
    return p;
}

void win_percorso_dati(const char *dati, const char *dentro, char *out, size_t n)
{
    snprintf(out, n, "%s/%s", dati, dentro);
}

void win_eseguibile_importato(const char *dati, char *out, size_t n)
{
    if (win_importa.cartella && win_importa.cartella[0])
        snprintf(out, n, "%s/cd/%s/%s", dati, win_importa.cartella, win_importa.eseguibile);
    else snprintf(out, n, "%s/cd/%s", dati, win_importa.eseguibile);
}

int win_dati_presenti(const char *dati)
{
    char p[1024];
    win_eseguibile_importato(dati, p, sizeof p);
    if (!e_file(p)) return 0;
    for (int k = 0; k < WIN_IMPORTA_MAX && win_importa.richiesti[k]; k++) {
        char r[1024], dentro[1024];
        snprintf(dentro, sizeof dentro, "cd/%s/%s", win_importa.cartella ? win_importa.cartella : "", win_importa.richiesti[k]);
        win_percorso_dati(dati, dentro, r, sizeof r);
        if (access(r, F_OK)) return 0;
    }
    return 1;
}

int win_musica_presente(const char *dati)
{
    char p[1024];
    win_percorso_dati(dati, "musica", p, sizeof p);
    DIR *d = opendir(p);
    if (!d) return 0;
    struct dirent *e;
    int n = 0;
    while ((e = readdir(d))) if (finisce_con(e->d_name, ".wav")) n++;
    closedir(d);
    return n;
}

/* --- avanzamento ----------------------------------------------------------------------------- */

typedef struct {
    win_avanzamento f;
    void *u;
    uint64_t fatti, totale;
    const char *cosa;
    int fermato;
} avanzamento;

static void avanza(avanzamento *a, uint64_t byte)
{
    a->fatti += byte;
    if (a->f && a->f(a->cosa, a->totale ? (double)a->fatti / (double)a->totale : 0, a->u)) a->fermato = 1;
}

/* --- immagini del CD ------------------------------------------------------------------------- */

#define MAX_FILE_CUE 100
typedef struct {
    int numero, audio;
    int file;                 /* indice in disco.file */
    uint32_t inizio;          /* settore (INDEX 01) dentro il suo file */
    uint32_t settori;         /* quanti */
    int dim_settore;          /* 2352 o 2048 */
} traccia_cue;

typedef struct {
    FILE *f[MAX_FILE_CUE];
    char nomi[MAX_FILE_CUE][1024];
    int n_file;
    traccia_cue tracce[100];
    int n_tracce;
    /* traccia dati */
    FILE *dati;
    uint64_t base;            /* inizio della traccia dati nel suo file */
    int dim_settore, salto;   /* 2048/0 o 2352/16 (MODE1) o 2352/24 (MODE2 forma 1) */
    int joliet;
    uint32_t radice, radice_n;
} disco;

static void chiudi_disco(disco *d)
{
    for (int k = 0; k < d->n_file; k++) if (d->f[k]) fclose(d->f[k]);
    if (d->dati && d->n_file == 0) fclose(d->dati);
    memset(d, 0, sizeof *d);
}

static int leggi_settore(disco *d, uint32_t lba, uint8_t *out)
{
    if (fseeko(d->dati, (off_t)(d->base + (uint64_t)lba * (uint64_t)d->dim_settore + (uint64_t)d->salto), SEEK_SET)) return -1;
    return fread(out, 1, 2048, d->dati) == 2048 ? 0 : -1;
}

static uint32_t le32(const uint8_t *p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }

static uint64_t dimensione(FILE *f)
{
    off_t o = ftello(f);
    fseeko(f, 0, SEEK_END);
    off_t n = ftello(f);
    fseeko(f, o, SEEK_SET);
    return n < 0 ? 0 : (uint64_t)n;
}

/* Riconosce la forma dei settori di un file grezzo dalla prima intestazione. */
static void forma_grezza(disco *d, FILE *f, uint64_t base)
{
    static const uint8_t sync[12] = { 0, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0 };
    uint8_t t[16] = { 0 };
    fseeko(f, (off_t)base, SEEK_SET);
    if (fread(t, 1, 16, f) == 16 && !memcmp(t, sync, 12)) { d->dim_settore = 2352; d->salto = t[15] == 2 ? 24 : 16; }
    else { d->dim_settore = 2048; d->salto = 0; }
}

static uint32_t msf(const char *s)
{
    int m = 0, sec = 0, fr = 0;
    sscanf(s, "%d:%d:%d", &m, &sec, &fr);
    return (uint32_t)((m * 60 + sec) * 75 + fr);
}

static int apri_cue(disco *d, const char *percorso, char *err, size_t n)
{
    FILE *c = fopen(percorso, "r");
    if (!c) return errore(err, n, "Cannot open %s: %s", percorso, strerror(errno));
    char cartella[1024], riga[1200];
    snprintf(cartella, sizeof cartella, "%s", percorso);
    char *b = strrchr(cartella, '/');
    if (b) *b = 0; else strcpy(cartella, ".");
    int file = -1;
    traccia_cue *t = NULL;
    while (fgets(riga, sizeof riga, c)) {
        char *s = riga;
        while (isspace((unsigned char)*s)) s++;
        if (!strncasecmp(s, "FILE", 4)) {
            char *a = strchr(s, '"'), *z = a ? strchr(a + 1, '"') : NULL, nome[1024];
            if (a && z) snprintf(nome, sizeof nome, "%.*s", (int)(z - a - 1), a + 1);
            else { sscanf(s + 4, " %1023s", nome); }
            if (d->n_file >= MAX_FILE_CUE) break;
            file = d->n_file++;
            char *barra = strrchr(nome, '/'), *rov = strrchr(nome, '\\');
            const char *solo = barra > rov ? barra + 1 : rov ? rov + 1 : nome;
            char vero[256];
            if (!trova_nome(cartella, solo, vero, sizeof vero))
                snprintf(d->nomi[file], sizeof d->nomi[file], "%s/%s", cartella, vero);
            else snprintf(d->nomi[file], sizeof d->nomi[file], "%s/%s", cartella, solo);
            d->f[file] = fopen(d->nomi[file], "rb");
            if (!d->f[file]) { fclose(c); return errore(err, n, "The cue sheet names %s, which cannot be opened", d->nomi[file]); }
        } else if (!strncasecmp(s, "TRACK", 5) && file >= 0 && d->n_tracce < 99) {
            t = &d->tracce[d->n_tracce++];
            char tipo[64] = "";
            sscanf(s + 5, "%d %63s", &t->numero, tipo);
            t->file = file;
            t->audio = !strncasecmp(tipo, "AUDIO", 5);
            t->dim_settore = !strcasecmp(tipo, "MODE1/2048") || !strcasecmp(tipo, "MODE2/2048") ? 2048 : 2352;
            t->inizio = 0xffffffffu;
        } else if (!strncasecmp(s, "INDEX", 5) && t) {
            int i = 0; char tempo[32] = "";
            sscanf(s + 5, "%d %31s", &i, tempo);
            if (i == 1) t->inizio = msf(tempo);
            else if (i == 0 && t->inizio == 0xffffffffu) t->inizio = msf(tempo);   /* corretto da INDEX 01 */
        }
    }
    fclose(c);
    if (!d->n_tracce) return errore(err, n, "The cue sheet has no tracks");
    for (int k = 0; k < d->n_tracce; k++) {
        traccia_cue *a = &d->tracce[k];
        if (a->inizio == 0xffffffffu) a->inizio = 0;
        if (k + 1 < d->n_tracce && d->tracce[k + 1].file == a->file) a->settori = d->tracce[k + 1].inizio - a->inizio;
        else a->settori = (uint32_t)(dimensione(d->f[a->file]) / (uint64_t)a->dim_settore) - a->inizio;
    }
    for (int k = 0; k < d->n_tracce; k++)
        if (!d->tracce[k].audio) {
            d->dati = d->f[d->tracce[k].file];
            d->base = (uint64_t)d->tracce[k].inizio * (uint64_t)d->tracce[k].dim_settore;
            forma_grezza(d, d->dati, d->base);
            break;
        }
    return 0;
}

/* Legge i descrittori del volume: radice (Joliet se c'è). 0 se è un disco ISO 9660. */
static int leggi_volume(disco *d)
{
    uint8_t s[2048];
    int trovato = 0;
    for (uint32_t lba = 16; lba < 32 && !leggi_settore(d, lba, s); lba++) {
        if (memcmp(s + 1, "CD001", 5)) break;
        if (s[0] == 255) break;
        if (s[0] == 1 && !trovato) { d->radice = le32(s + 156 + 2); d->radice_n = le32(s + 156 + 10); trovato = 1; }
        if (s[0] == 2 && s[88] == '%' && s[89] == '/' && (s[90] == '@' || s[90] == 'C' || s[90] == 'E')) {
            d->radice = le32(s + 156 + 2); d->radice_n = le32(s + 156 + 10); d->joliet = 1; trovato = 1;
        }
    }
    return trovato ? 0 : -1;
}

static int apri_immagine(disco *d, const char *percorso, char *err, size_t n)
{
    memset(d, 0, sizeof *d);
    if (finisce_con(percorso, ".cue")) {
        if (apri_cue(d, percorso, err, n)) { chiudi_disco(d); return -1; }
    } else {
        /* .bin senza .cue accanto? se c'è un .cue con lo stesso nome, meglio quello (tracce audio) */
        char cue[1024];
        snprintf(cue, sizeof cue, "%s", percorso);
        char *punto = strrchr(cue, '.');
        if (punto && (finisce_con(percorso, ".bin") || finisce_con(percorso, ".img"))) {
            strcpy(punto, ".cue");
            if (e_file(cue)) return apri_immagine(d, cue, err, n);
        }
        d->dati = fopen(percorso, "rb");
        if (!d->dati) return errore(err, n, "Cannot open %s: %s", percorso, strerror(errno));
        forma_grezza(d, d->dati, 0);
    }
    if (d->dati && leggi_volume(d)) { chiudi_disco(d); return errore(err, n, "%s is not a CD image this program can read (no ISO 9660 data track)", percorso); }
    return 0;
}

/* Una voce di una cartella del disco. */
typedef struct { char nome[256]; uint32_t lba, n; int cartella; } voce_disco;

/* Le voci di una cartella del disco (estensione lba, n byte). Restituisce quante. */
static int leggi_cartella_disco(disco *d, uint32_t lba, uint32_t n, voce_disco *v, int massimo)
{
    uint8_t s[2048];
    int k = 0;
    for (uint32_t fatto = 0; fatto < n && k < massimo; fatto += 2048, lba++) {
        if (leggi_settore(d, lba, s)) break;
        for (int p = 0; p < 2048 && k < massimo;) {
            int l = s[p];
            if (!l || p + l > 2048) break;
            int ln = s[p + 32];
            const uint8_t *nm = s + p + 33;
            if (!(ln == 1 && (nm[0] == 0 || nm[0] == 1))) {
                voce_disco *e = &v[k];
                char *o = e->nome;
                if (d->joliet) {
                    for (int i = 0; i + 1 < ln && o - e->nome < 250; i += 2) {
                        unsigned c = (unsigned)nm[i] << 8 | nm[i + 1];
                        if (c < 0x80) *o++ = (char)c;
                        else if (c < 0x800) { *o++ = (char)(0xc0 | c >> 6); *o++ = (char)(0x80 | (c & 0x3f)); }
                        else { *o++ = (char)(0xe0 | c >> 12); *o++ = (char)(0x80 | (c >> 6 & 0x3f)); *o++ = (char)(0x80 | (c & 0x3f)); }
                    }
                } else for (int i = 0; i < ln && i < 250; i++) *o++ = (char)nm[i];
                *o = 0;
                char *pv = strchr(e->nome, ';');
                if (pv) *pv = 0;
                size_t ll = strlen(e->nome);
                if (ll && e->nome[ll - 1] == '.') e->nome[ll - 1] = 0;
                e->lba = le32(s + p + 2);
                e->n = le32(s + p + 10);
                e->cartella = (s[p + 25] & 2) != 0;
                k++;
            }
            p += l;
        }
    }
    return k;
}

/* Trova un percorso ("A/B/c.exe", maiuscole indifferenti) nel disco. */
static int trova_nel_disco(disco *d, const char *percorso, voce_disco *out)
{
    static voce_disco v[2048];
    voce_disco cur = { "", d->radice, d->radice_n, 1 };
    char tmp[1024];
    snprintf(tmp, sizeof tmp, "%s", percorso);
    for (char *pz = strtok(tmp, "/"); pz; pz = strtok(NULL, "/")) {
        if (!cur.cartella) return -1;
        int n = leggi_cartella_disco(d, cur.lba, cur.n, v, 2048), trovato = 0;
        for (int k = 0; k < n; k++) if (!strcasecmp(v[k].nome, pz)) { cur = v[k]; trovato = 1; break; }
        if (!trovato) return -1;
    }
    *out = cur;
    return 0;
}

/* --- copia ----------------------------------------------------------------------------------- */

/* Una "sorgente" sa elencare, misurare e leggere i file relativi alla cartella del programma. */
typedef struct {
    const char *cartella;     /* sorgente cartella: dove sta l'eseguibile */
    disco *d;                 /* sorgente immagine */
} sorgente;

static uint64_t misura(sorgente *s, const char *rel);

static uint64_t misura_cartella_vera(const char *p)
{
    struct stat st;
    if (stat(p, &st)) return 0;
    if (!S_ISDIR(st.st_mode)) return (uint64_t)st.st_size;
    DIR *d = opendir(p);
    if (!d) return 0;
    uint64_t t = 0;
    struct dirent *e;
    while ((e = readdir(d))) {
        if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
        char q[1024];
        snprintf(q, sizeof q, "%s/%s", p, e->d_name);
        t += misura_cartella_vera(q);
    }
    closedir(d);
    return t;
}

static uint64_t misura_disco(disco *d, voce_disco *v)
{
    if (!v->cartella) return v->n;
    static voce_disco el[16][512];
    static int livello;
    if (livello >= 16) return 0;
    voce_disco *e = el[livello++];
    int n = leggi_cartella_disco(d, v->lba, v->n, e, 512);
    uint64_t t = 0;
    for (int k = 0; k < n; k++) t += misura_disco(d, &e[k]);
    livello--;
    return t;
}

static uint64_t misura(sorgente *s, const char *rel)
{
    if (s->cartella) {
        char p[1024];
        return risolvi(s->cartella, rel, p, sizeof p) ? 0 : misura_cartella_vera(p);
    }
    /* il percorso è relativo alla cartella del programma */
    char completo[1200];
    voce_disco v;
    if (win_importa.cartella && win_importa.cartella[0]) snprintf(completo, sizeof completo, "%s/%s", win_importa.cartella, rel);
    else snprintf(completo, sizeof completo, "%s", rel);
    return trova_nel_disco(s->d, completo, &v) ? 0 : misura_disco(s->d, &v);
}

static int copia_file_vero(const char *da, const char *a, avanzamento *av, char *err, size_t n)
{
    FILE *i = fopen(da, "rb");
    if (!i) return errore(err, n, "Cannot read %s: %s", da, strerror(errno));
    FILE *o = fopen(a, "wb");
    if (!o) { fclose(i); return guasto(err, n, "Cannot write %s: %s", a, strerror(errno)); }
    static uint8_t buf[1 << 20];
    size_t l;
    int r = 0;
    while ((l = fread(buf, 1, sizeof buf, i)) > 0) {
        if (fwrite(buf, 1, l, o) != l) { r = guasto(err, n, "Cannot write %s: %s", a, strerror(errno)); break; }
        avanza(av, l);
        if (av->fermato) { r = guasto(err, n, "Import stopped"); break; }
    }
    if (!r && ferror(i)) r = errore(err, n, "Read error on %s (is the disc dirty or scratched?)", da);
    fclose(i);
    if (fclose(o) && !r) r = guasto(err, n, "Cannot write %s: %s", a, strerror(errno));
    return r;
}

static int copia_cartella_vera(const char *da, const char *a, avanzamento *av, char *err, size_t n)
{
    struct stat st;
    if (stat(da, &st)) return errore(err, n, "Cannot read %s: %s", da, strerror(errno));
    if (!S_ISDIR(st.st_mode)) return copia_file_vero(da, a, av, err, n);
    crea_cartelle(a);
    DIR *d = opendir(da);
    if (!d) return errore(err, n, "Cannot read %s: %s", da, strerror(errno));
    struct dirent *e;
    int r = 0;
    while (!r && (e = readdir(d))) {
        if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
        char p[1024], q[1024];
        snprintf(p, sizeof p, "%s/%s", da, e->d_name);
        snprintf(q, sizeof q, "%s/%s", a, e->d_name);
        r = copia_cartella_vera(p, q, av, err, n);
    }
    closedir(d);
    return r;
}

static int copia_disco(disco *d, voce_disco *v, const char *a, avanzamento *av, char *err, size_t n)
{
    if (v->cartella) {
        crea_cartelle(a);
        voce_disco *e = malloc(sizeof(voce_disco) * 1024);
        if (!e) return guasto(err, n, "Out of memory");
        int k = leggi_cartella_disco(d, v->lba, v->n, e, 1024), r = 0;
        for (int i = 0; i < k && !r; i++) {
            char q[1024];
            snprintf(q, sizeof q, "%s/%s", a, e[i].nome);
            r = copia_disco(d, &e[i], q, av, err, n);
        }
        free(e);
        return r;
    }
    FILE *o = fopen(a, "wb");
    if (!o) return guasto(err, n, "Cannot write %s: %s", a, strerror(errno));
    uint8_t s[2048];
    int r = 0;
    for (uint32_t fatto = 0, lba = v->lba; fatto < v->n; fatto += 2048, lba++) {
        if (leggi_settore(d, lba, s)) { r = errore(err, n, "Read error in the disc image at sector %u", lba); break; }
        uint32_t l = v->n - fatto < 2048 ? v->n - fatto : 2048;
        if (fwrite(s, 1, l, o) != l) { r = guasto(err, n, "Cannot write %s: %s", a, strerror(errno)); break; }
        av->fatti += l;
        if ((lba & 63) == 0 || fatto + l >= v->n) avanza(av, 0);
        if (av->fermato) { r = guasto(err, n, "Import stopped"); break; }
    }
    if (fclose(o) && !r) r = guasto(err, n, "Cannot write %s: %s", a, strerror(errno));
    return r;
}

static int copia(sorgente *s, const char *rel, const char *a, avanzamento *av, char *err, size_t n)
{
    if (s->cartella) {
        char p[1024];
        if (risolvi(s->cartella, rel, p, sizeof p)) return errore(err, n, "%s is missing from the source", rel);
        return copia_cartella_vera(p, a, av, err, n);
    }
    char completo[1200];
    voce_disco v;
    if (win_importa.cartella && win_importa.cartella[0]) snprintf(completo, sizeof completo, "%s/%s", win_importa.cartella, rel);
    else snprintf(completo, sizeof completo, "%s", rel);
    if (trova_nel_disco(s->d, completo, &v)) return errore(err, n, "%s is missing from the disc image", rel);
    return copia_disco(s->d, &v, a, av, err, n);
}

/* Impronta dell'eseguibile nella sorgente. */
static int impronta(sorgente *s, char esa[41])
{
    sha1 h;
    sha1_inizia(&h);
    if (s->cartella) {
        char p[1024];
        if (risolvi(s->cartella, win_importa.eseguibile, p, sizeof p)) return -1;
        FILE *f = fopen(p, "rb");
        if (!f) return -1;
        uint8_t b[65536];
        size_t l;
        while ((l = fread(b, 1, sizeof b, f)) > 0) sha1_aggiungi(&h, b, l);
        fclose(f);
    } else {
        char completo[1200];
        voce_disco v;
        if (win_importa.cartella && win_importa.cartella[0]) snprintf(completo, sizeof completo, "%s/%s", win_importa.cartella, win_importa.eseguibile);
        else snprintf(completo, sizeof completo, "%s", win_importa.eseguibile);
        if (trova_nel_disco(s->d, completo, &v)) return -1;
        uint8_t b[2048];
        for (uint32_t f = 0, lba = v.lba; f < v.n; f += 2048, lba++) {
            if (leggi_settore(s->d, lba, b)) return -1;
            sha1_aggiungi(&h, b, v.n - f < 2048 ? v.n - f : 2048);
        }
    }
    sha1_fine(&h, esa);
    return 0;
}

/* --- musica ---------------------------------------------------------------------------------- */

static void testa_wav(uint8_t t[44], uint32_t byte)
{
    memcpy(t, "RIFF", 4);
    uint32_t v[] = { byte + 36 };
    memcpy(t + 4, v, 4);
    memcpy(t + 8, "WAVEfmt ", 8);
    uint32_t a = 16; memcpy(t + 16, &a, 4);
    uint16_t pcm = 1, canali = 2, bit = 16, blocco = 4;
    uint32_t freq = 44100, bs = 44100 * 4;
    memcpy(t + 20, &pcm, 2); memcpy(t + 22, &canali, 2); memcpy(t + 24, &freq, 4);
    memcpy(t + 28, &bs, 4); memcpy(t + 32, &blocco, 2); memcpy(t + 34, &bit, 2);
    memcpy(t + 36, "data", 4); memcpy(t + 40, &byte, 4);
}

/* Le tracce audio di un .cue diventano DATI/musica/NN.wav. Restituisce quante. */
static int musica_da_cue(disco *d, const char *cartella_musica, avanzamento *av, char *err, size_t n)
{
    int fatte = 0;
    for (int k = 0; k < d->n_tracce; k++) {
        traccia_cue *t = &d->tracce[k];
        if (!t->audio || t->dim_settore != 2352) continue;
        crea_cartelle(cartella_musica);
        char p[1024];
        snprintf(p, sizeof p, "%s/%02d.wav", cartella_musica, t->numero);
        FILE *o = fopen(p, "wb");
        if (!o) return guasto(err, n, "Cannot write %s: %s", p, strerror(errno));
        uint8_t testa[44];
        uint32_t byte = t->settori * 2352u;
        testa_wav(testa, byte);
        fwrite(testa, 1, 44, o);
        FILE *f = d->f[t->file];
        fseeko(f, (off_t)((uint64_t)t->inizio * 2352u), SEEK_SET);
        static uint8_t b[2352 * 64];
        for (uint32_t s = 0; s < t->settori; s += 64) {
            uint32_t q = t->settori - s < 64 ? t->settori - s : 64;
            size_t l = fread(b, 1, q * 2352u, f);
            if (l < q * 2352u) memset(b + l, 0, q * 2352u - l);
            fwrite(b, 1, q * 2352u, o);
            avanza(av, q * 2352u);
            if (av->fermato) { fclose(o); return guasto(err, n, "Import stopped"); }
        }
        fclose(o);
        fatte++;
    }
    return fatte;
}

static int numero_nel_nome(const char *s)
{
    int n = -1;
    for (const char *p = s; *p; p++)
        if (isdigit((unsigned char)*p)) { n = atoi(p); while (isdigit((unsigned char)p[1])) p++; }
    return n;
}

/* Una cartella di WAV numerati: si copiano come NN.wav. */
static int musica_da_wav(const char *cartella, const char *cartella_musica, avanzamento *av, char *err, size_t n)
{
    DIR *d = opendir(cartella);
    if (!d) return 0;
    struct dirent *e;
    int fatte = 0;
    while ((e = readdir(d))) {
        if (!finisce_con(e->d_name, ".wav")) continue;
        int num = numero_nel_nome(e->d_name);
        if (num < 1 || num > 99) continue;
        char da[1024], a[1024];
        snprintf(da, sizeof da, "%s/%s", cartella, e->d_name);
        snprintf(a, sizeof a, "%s/%02d.wav", cartella_musica, num);
        crea_cartelle(cartella_musica);
        if (copia_file_vero(da, a, av, err, n)) { closedir(d); return -1; }
        fatte++;
    }
    closedir(d);
    return fatte;
}

#ifdef __linux__
/* Il dispositivo montato in `cartella` (da /proc/mounts), se è un lettore CD. */
static int dispositivo_di(const char *cartella, char *dev, size_t n)
{
    FILE *f = fopen("/proc/mounts", "r");
    if (!f) return -1;
    char d[512], m[1024], vero[PATH_MAX];
    if (!realpath(cartella, vero)) snprintf(vero, sizeof vero, "%s", cartella);
    int r = -1;
    size_t migliore = 0;
    while (fscanf(f, "%511s %1023s %*s %*s %*d %*d", d, m) == 2) {
        /* gli spazi nei punti di montaggio sono scritti come \040 */
        char m2[1024], *o = m2;
        for (const char *p = m; *p && o - m2 < 1020; p++) {
            if (p[0] == '\\' && isdigit((unsigned char)p[1]) && isdigit((unsigned char)p[2]) && isdigit((unsigned char)p[3])) {
                *o++ = (char)((p[1] - '0') * 64 + (p[2] - '0') * 8 + (p[3] - '0')); p += 3;
            } else *o++ = *p;
        }
        *o = 0;
        size_t l = strlen(m2);
        if (!strncmp(vero, m2, l) && (vero[l] == 0 || vero[l] == '/') && l > migliore && !strncmp(d, "/dev/", 5)) {
            snprintf(dev, n, "%s", d); migliore = l; r = 0;
        }
    }
    fclose(f);
    return r;
}

/* Le tracce audio del lettore CD vero. Restituisce quante (0 se non è un CD o non ne ha). */
static int musica_da_lettore(const char *dev, const char *cartella_musica, avanzamento *av, char *err, size_t n)
{
    int fd = open(dev, O_RDONLY | O_NONBLOCK);
    if (fd < 0) return 0;
    struct cdrom_tochdr th;
    if (ioctl(fd, CDROMREADTOCHDR, &th)) { close(fd); return 0; }
    int fatte = 0;
    for (int t = th.cdth_trk0; t <= th.cdth_trk1; t++) {
        struct cdrom_tocentry e = { .cdte_track = (uint8_t)t, .cdte_format = CDROM_LBA };
        struct cdrom_tocentry f = { .cdte_track = (uint8_t)(t < th.cdth_trk1 ? t + 1 : CDROM_LEADOUT), .cdte_format = CDROM_LBA };
        if (ioctl(fd, CDROMREADTOCENTRY, &e) || ioctl(fd, CDROMREADTOCENTRY, &f)) continue;
        if (e.cdte_ctrl & CDROM_DATA_TRACK) continue;
        int inizio = e.cdte_addr.lba, settori = f.cdte_addr.lba - inizio;
        if (settori <= 0) continue;
        crea_cartelle(cartella_musica);
        char p[1024];
        snprintf(p, sizeof p, "%s/%02d.wav", cartella_musica, t);
        FILE *o = fopen(p, "wb");
        if (!o) { close(fd); return guasto(err, n, "Cannot write %s: %s", p, strerror(errno)); }
        uint8_t testa[44];
        testa_wav(testa, (uint32_t)settori * 2352u);
        fwrite(testa, 1, 44, o);
        static uint8_t b[2352 * 25];
        for (int s = 0; s < settori; s += 25) {
            int q = settori - s < 25 ? settori - s : 25;
            struct cdrom_read_audio ra = { .addr_format = CDROM_LBA, .nframes = q, .buf = b };
            ra.addr.lba = inizio + s;
            if (ioctl(fd, CDROMREADAUDIO, &ra)) memset(b, 0, (size_t)q * 2352u);   /* settore illeggibile: silenzio */
            fwrite(b, 1, (size_t)q * 2352u, o);
            avanza(av, (uint64_t)q * 2352u);
            if (av->fermato) { fclose(o); close(fd); return guasto(err, n, "Import stopped"); }
        }
        fclose(o);
        fatte++;
    }
    close(fd);
    return fatte;
}

static uint64_t byte_audio_lettore(const char *dev)
{
    int fd = open(dev, O_RDONLY | O_NONBLOCK);
    if (fd < 0) return 0;
    struct cdrom_tochdr th;
    uint64_t t = 0;
    if (!ioctl(fd, CDROMREADTOCHDR, &th))
        for (int k = th.cdth_trk0; k <= th.cdth_trk1; k++) {
            struct cdrom_tocentry e = { .cdte_track = (uint8_t)k, .cdte_format = CDROM_LBA };
            struct cdrom_tocentry f = { .cdte_track = (uint8_t)(k < th.cdth_trk1 ? k + 1 : CDROM_LEADOUT), .cdte_format = CDROM_LBA };
            if (ioctl(fd, CDROMREADTOCENTRY, &e) || ioctl(fd, CDROMREADTOCENTRY, &f) || (e.cdte_ctrl & CDROM_DATA_TRACK)) continue;
            if (f.cdte_addr.lba > e.cdte_addr.lba) t += (uint64_t)(f.cdte_addr.lba - e.cdte_addr.lba) * 2352u;
        }
    close(fd);
    return t;
}
#endif

/* Cancella una cartella con tutto quello che c'è dentro. */
static void cancella_albero(const char *p)
{
    struct stat st;
    if (stat(p, &st)) return;
    if (S_ISDIR(st.st_mode)) {
        DIR *d = opendir(p);
        struct dirent *e;
        while (d && (e = readdir(d))) {
            if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
            char q[1100];
            snprintf(q, sizeof q, "%s/%s", p, e->d_name);
            cancella_albero(q);
        }
        if (d) closedir(d);
        rmdir(p);
    } else {
#ifdef _WIN32
        chmod(p, 0666);                           /* i file copiati da un CD sono in sola lettura */
#endif
        remove(p);
    }
}

/* --- zip ------------------------------------------------------------------------------------- */
/* Uno zip si scompatta per intero in una cartella temporanea dei dati, e da lì si importa come una
 * cartella (con dentro il gioco, oppure un .iso o un .cue con i suoi .bin). Metodi: 0 (senza
 * compressione) e 8 (deflate, decompresso qui sotto); zip64 sì; niente zip cifrati. */

static uint32_t crc_tabella[256];

static uint32_t crc32_aggiungi(uint32_t crc, const uint8_t *p, size_t n)
{
    if (!crc_tabella[1])
        for (uint32_t i = 0; i < 256; i++) {
            uint32_t c = i;
            for (int k = 0; k < 8; k++) c = c & 1 ? 0xedb88320u ^ (c >> 1) : c >> 1;
            crc_tabella[i] = c;
        }
    crc = ~crc;
    while (n--) crc = crc_tabella[(crc ^ *p++) & 0xff] ^ (crc >> 8);
    return ~crc;
}

/* Quello che esce dal file compresso: una finestra di 64 KB (deflate guarda indietro al massimo
 * 32 KB) che si scrive nel file a ogni giro, con il CRC e l'avanzamento. */
typedef struct {
    FILE *ingresso;
    uint64_t resto;             /* byte compressi ancora da leggere */
    uint8_t buf[65536];
    size_t pos, len;
    uint32_t bit;
    int n_bit, oltre;           /* oltre: zeri dati oltre la fine (i 15 bit letti in anticipo ne chiedono al massimo 2) */
    FILE *uscita;
    uint8_t fin[65536];
    uint32_t p;                 /* byte usciti finora (modulo 2^32: per la finestra basta) */
    uint64_t usciti;
    uint32_t crc;
    avanzamento *av;
    int errore_scrittura;
} zip_flusso;

static void zf_scrivi(zip_flusso *z, size_t da, size_t quanti)
{
    if (!quanti) return;
    if (fwrite(z->fin + da, 1, quanti, z->uscita) != quanti) z->errore_scrittura = 1;
    z->crc = crc32_aggiungi(z->crc, z->fin + da, quanti);
    z->av->fatti += quanti;
    avanza(z->av, 0);
}

static inline void zf_metti(zip_flusso *z, uint8_t b)
{
    z->fin[z->p & 0xffff] = b;
    z->p++;
    z->usciti++;
    if (!(z->p & 0xffff)) zf_scrivi(z, 0, 65536);
}

static int zf_byte(zip_flusso *z)
{
    if (z->pos == z->len) {
        size_t chiedi = z->resto < sizeof z->buf ? (size_t)z->resto : sizeof z->buf;
        z->len = chiedi ? fread(z->buf, 1, chiedi, z->ingresso) : 0;
        z->resto -= z->len;
        z->pos = 0;
        if (!z->len) { z->oltre++; return 0; }
    }
    return z->buf[z->pos++];
}

static inline uint32_t zf_bit(zip_flusso *z, int n)
{
    while (z->n_bit < n) { z->bit |= (uint32_t)zf_byte(z) << z->n_bit; z->n_bit += 8; }
    uint32_t v = z->bit & ((1u << n) - 1);
    z->bit >>= n;
    z->n_bit -= n;
    return v;
}

/* Tabella di Huffman a 15 bit: per ogni sequenza di 15 bit letti (al contrario, come li dà deflate)
 * il simbolo e la lunghezza del suo codice, (simbolo << 4) | lunghezza; 0 = codice che non c'è. */
typedef struct { uint16_t t[1 << 15]; } huffman;

static int huffman_fai(huffman *h, const uint8_t *lunghezze, int n)
{
    int conta[16] = { 0 }, prossimo[16];
    for (int k = 0; k < n; k++) conta[lunghezze[k]]++;
    conta[0] = 0;
    int codice = 0, sinistra = 1;
    for (int l = 1; l < 16; l++) {
        sinistra = (sinistra << 1) - conta[l];
        if (sinistra < 0) return -1;                       /* troppi codici */
        codice = (codice + conta[l - 1]) << 1;
        prossimo[l] = codice;
    }
    memset(h->t, 0, sizeof h->t);
    for (int s = 0; s < n; s++) {
        int l = lunghezze[s];
        if (!l) continue;
        uint32_t c = (uint32_t)prossimo[l]++, r = 0;
        for (int k = 0; k < l; k++) { r = r << 1 | (c & 1); c >>= 1; }
        for (uint32_t j = r; j < (1u << 15); j += 1u << l) h->t[j] = (uint16_t)(s << 4 | l);
    }
    return 0;
}

static int huffman_leggi(zip_flusso *z, const huffman *h)
{
    while (z->n_bit < 15) { z->bit |= (uint32_t)zf_byte(z) << z->n_bit; z->n_bit += 8; }
    uint16_t e = h->t[z->bit & 0x7fff];
    if (!e) return -1;
    z->bit >>= e & 15;
    z->n_bit -= e & 15;
    return e >> 4;
}

static const uint16_t base_lung[29] = { 3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31, 35, 43, 51, 59,
                                        67, 83, 99, 115, 131, 163, 195, 227, 258 };
static const uint8_t extra_lung[29] = { 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0 };
static const uint16_t base_dist[30] = { 1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193, 257, 385, 513, 769,
                                        1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577 };
static const uint8_t extra_dist[30] = { 0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13 };

/* Decomprime un flusso deflate (RFC 1951). 0 se va bene. */
static int inflate(zip_flusso *z)
{
    static huffman lit, dist;
    int ultimo;
    do {
        ultimo = (int)zf_bit(z, 1);
        int tipo = (int)zf_bit(z, 2);
        if (tipo == 0) {                                   /* blocco senza compressione */
            zf_bit(z, z->n_bit & 7);                       /* al byte dopo: i byte interi letti in anticipo restano */
            uint32_t l = zf_bit(z, 16), nl = zf_bit(z, 16);
            if ((l ^ 0xffff) != nl) return -1;
            while (l--) zf_metti(z, (uint8_t)zf_bit(z, 8));
        } else if (tipo == 1 || tipo == 2) {
            uint8_t lung[320];
            if (tipo == 1) {                               /* codici fissi */
                int k = 0;
                for (; k < 144; k++) lung[k] = 8;
                for (; k < 256; k++) lung[k] = 9;
                for (; k < 280; k++) lung[k] = 7;
                for (; k < 288; k++) lung[k] = 8;
                if (huffman_fai(&lit, lung, 288)) return -1;
                for (k = 0; k < 30; k++) lung[k] = 5;
                if (huffman_fai(&dist, lung, 30)) return -1;
            } else {                                       /* codici scritti nel blocco */
                static const uint8_t ordine[19] = { 16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15 };
                int hlit = (int)zf_bit(z, 5) + 257, hdist = (int)zf_bit(z, 5) + 1, hclen = (int)zf_bit(z, 4) + 4;
                uint8_t lc[19] = { 0 };
                for (int k = 0; k < hclen; k++) lc[ordine[k]] = (uint8_t)zf_bit(z, 3);
                if (huffman_fai(&lit, lc, 19)) return -1;
                for (int k = 0; k < hlit + hdist;) {
                    int s = huffman_leggi(z, &lit);
                    if (s < 0) return -1;
                    if (s < 16) { lung[k++] = (uint8_t)s; continue; }
                    int ripeti, valore = 0;
                    if (s == 16) { if (!k) return -1; valore = lung[k - 1]; ripeti = 3 + (int)zf_bit(z, 2); }
                    else if (s == 17) ripeti = 3 + (int)zf_bit(z, 3);
                    else ripeti = 11 + (int)zf_bit(z, 7);
                    if (k + ripeti > hlit + hdist) return -1;
                    while (ripeti--) lung[k++] = (uint8_t)valore;
                }
                if (!lung[256]) return -1;                 /* senza il codice di fine blocco */
                if (huffman_fai(&lit, lung, hlit) || huffman_fai(&dist, lung + hlit, hdist)) return -1;
            }
            for (;;) {
                int s = huffman_leggi(z, &lit);
                if (s < 0) return -1;
                if (s < 256) { zf_metti(z, (uint8_t)s); continue; }
                if (s == 256) break;
                s -= 257;
                if (s >= 29) return -1;
                uint32_t l = base_lung[s] + zf_bit(z, extra_lung[s]);
                int d = huffman_leggi(z, &dist);
                if (d < 0 || d >= 30) return -1;
                uint32_t ds = base_dist[d] + zf_bit(z, extra_dist[d]);
                if (ds > z->usciti) return -1;
                while (l--) zf_metti(z, z->fin[(z->p - ds) & 0xffff]);
            }
        } else return -1;
        if (z->oltre > 2 || z->errore_scrittura || z->av->fermato) return -1;
    } while (!ultimo);
    return 0;
}

static uint16_t le16(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }
static uint64_t le64(const uint8_t *p) { return le32(p) | (uint64_t)le32(p + 4) << 32; }

/* Un nome dentro lo zip diventa un percorso sotto `cartella`; -1 se esce dalla cartella. */
static int nome_sicuro(const char *nome, const char *cartella, char *out, size_t n)
{
    char t[1024];
    snprintf(t, sizeof t, "%s", nome);
    for (char *c = t; *c; c++) if (*c == '\\') *c = '/';
    if (t[0] == '/' || strchr(t, ':')) return -1;
    for (char *s = t; *s;) {
        char *f = strchr(s, '/');
        size_t l = f ? (size_t)(f - s) : strlen(s);
        if (l == 2 && !strncmp(s, "..", 2)) return -1;
        s = f ? f + 1 : s + l;
    }
    if ((size_t)snprintf(out, n, "%s/%s", cartella, t) >= n) return -1;
    return 0;
}

/* Scompatta lo zip in `cartella`. */
static int scompatta_zip(const char *zip, const char *cartella, avanzamento *av, char *err, size_t n)
{
    FILE *f = fopen(zip, "rb");
    if (!f) return errore(err, n, "Cannot open %s: %s", zip, strerror(errno));
    uint64_t dim = dimensione(f);
    /* la fine della cartella centrale: negli ultimi 64 KB + 22 */
    size_t coda = dim < 65557 ? (size_t)dim : 65557;
    uint8_t *c = malloc(coda ? coda : 1);
    if (!c || fseeko(f, (off_t)(dim - coda), SEEK_SET) || fread(c, 1, coda, f) != coda) {
        free(c); fclose(f); return errore(err, n, "Cannot read %s", zip);
    }
    long fine = -1;
    for (long k = (long)coda - 22; k >= 0; k--) if (le32(c + k) == 0x06054b50u) { fine = k; break; }
    if (fine < 0) { free(c); fclose(f); return errore(err, n, "%s is not a zip file (or it is damaged)", zip); }
    uint64_t voci = le16(c + fine + 10), dim_cd = le32(c + fine + 12), pos_cd = le32(c + fine + 16);
    if ((voci == 0xffff || dim_cd == 0xffffffffu || pos_cd == 0xffffffffu) && fine >= 20 && le32(c + fine - 20) == 0x07064b50u) {
        uint64_t pos64 = le64(c + fine - 20 + 8);
        uint8_t z64[56];
        if (fseeko(f, (off_t)pos64, SEEK_SET) || fread(z64, 1, 56, f) != 56 || le32(z64) != 0x06064b50u) {
            free(c); fclose(f); return errore(err, n, "%s: damaged zip64 directory", zip);
        }
        voci = le64(z64 + 32); dim_cd = le64(z64 + 40); pos_cd = le64(z64 + 48);
    }
    free(c);
    if (dim_cd > ((uint64_t)64 << 20) || pos_cd + dim_cd > dim) { fclose(f); return errore(err, n, "%s: damaged zip directory", zip); }
    uint8_t *cd = malloc(dim_cd ? (size_t)dim_cd : 1);
    if (!cd || fseeko(f, (off_t)pos_cd, SEEK_SET) || fread(cd, 1, (size_t)dim_cd, f) != dim_cd) {
        free(cd); fclose(f); return errore(err, n, "Cannot read the directory of %s", zip);
    }
    /* primo giro: controlli e totale; secondo giro: scompattare */
    int r = 0;
    for (int giro = 0; giro < 2 && !r; giro++) {
        size_t q = 0;
        for (uint64_t v = 0; v < voci && !r; v++) {
            if (q + 46 > dim_cd || le32(cd + q) != 0x02014b50u) { r = errore(err, n, "%s: damaged zip directory", zip); break; }
            uint16_t flag = le16(cd + q + 8), metodo = le16(cd + q + 10);
            uint32_t crc = le32(cd + q + 16);
            uint64_t compr = le32(cd + q + 20), vero = le32(cd + q + 24), locale = le32(cd + q + 42);
            uint16_t ln = le16(cd + q + 28), lx = le16(cd + q + 30), lc = le16(cd + q + 32);
            if (q + 46 + ln + lx + lc > dim_cd) { r = errore(err, n, "%s: damaged zip directory", zip); break; }
            char nome[1024];
            snprintf(nome, sizeof nome, "%.*s", (int)(ln < 1023 ? ln : 1023), (const char *)cd + q + 46);
            for (size_t e = q + 46 + ln; e + 4 <= q + 46 + ln + lx;) {          /* zip64: le misure vere */
                uint16_t id = le16(cd + e), l = le16(cd + e + 2);
                if (id == 1) {
                    size_t o = e + 4;
                    if (vero == 0xffffffffu && o + 8 <= e + 4 + l) { vero = le64(cd + o); o += 8; }
                    if (compr == 0xffffffffu && o + 8 <= e + 4 + l) { compr = le64(cd + o); o += 8; }
                    if (locale == 0xffffffffu && o + 8 <= e + 4 + l) { locale = le64(cd + o); }
                }
                e += 4u + l;
            }
            q += 46u + ln + lx + lc;
            char dove[1200];
            if (nome_sicuro(nome, cartella, dove, sizeof dove)) { r = errore(err, n, "%s: unsafe name inside the zip (%s)", zip, nome); break; }
            size_t ld = strlen(dove);
            int e_cart = ld && dove[ld - 1] == '/';
            if (!strncmp(nome, "__MACOSX/", 9)) continue;                     /* doppioni del Mac */
            if (giro == 0) {
                if (e_cart) continue;
                if (flag & 1) { r = errore(err, n, "%s is encrypted: make a zip without a password", zip); break; }
                if (metodo != 0 && metodo != 8)
                    { r = errore(err, n, "%s uses a compression method this program cannot read (%u): make the zip again with normal (deflate) compression", zip, metodo); break; }
                av->totale += vero;
                continue;
            }
            if (e_cart) { dove[ld - 1] = 0; crea_cartelle(dove); continue; }
            char *b = strrchr(dove, '/');
            *b = 0; crea_cartelle(dove); *b = '/';
            uint8_t lh[30];
            if (fseeko(f, (off_t)locale, SEEK_SET) || fread(lh, 1, 30, f) != 30 || le32(lh) != 0x04034b50u
                || fseeko(f, (off_t)(locale + 30 + le16(lh + 26) + le16(lh + 28)), SEEK_SET))
                { r = errore(err, n, "%s: damaged zip (%s)", zip, nome); break; }
            static zip_flusso z;
            memset(&z, 0, sizeof z);
            z.ingresso = f; z.resto = compr; z.av = av;
            z.uscita = fopen(dove, "wb");
            if (!z.uscita) { r = guasto(err, n, "Cannot write %s: %s", dove, strerror(errno)); break; }
            int ok;
            if (metodo == 0) {
                ok = 1;
                while (z.usciti < vero && !z.oltre && !z.errore_scrittura && !av->fermato) zf_metti(&z, (uint8_t)zf_byte(&z));
            } else ok = !inflate(&z);
            zf_scrivi(&z, 0, z.p & 0xffff);                 /* l'ultimo pezzo della finestra */
            if (fclose(z.uscita)) z.errore_scrittura = 1;
            if (av->fermato) r = guasto(err, n, "Import stopped");
            else if (z.errore_scrittura) r = guasto(err, n, "Cannot write %s (is the disk full?)", dove);
            else if (!ok || (metodo == 0 && z.oltre) || z.usciti != vero || z.crc != crc)
                r = errore(err, n, "%s is damaged: %s does not unpack correctly", zip, nome);
        }
    }
    free(cd);
    fclose(f);
    return r;
}

/* --- l'importazione -------------------------------------------------------------------------- */

/* Dentro una cartella: dove sta l'eseguibile (CARTELLA/ESEGUIBILE o ESEGUIBILE). */
static int cartella_del_programma(const char *base, char *out, size_t n)
{
    char p[1024];
    if (win_importa.cartella && win_importa.cartella[0] && !risolvi(base, win_importa.cartella, out, n)) {
        if (!risolvi(out, win_importa.eseguibile, p, sizeof p)) return 0;
    }
    if (!risolvi(base, win_importa.eseguibile, p, sizeof p)) { snprintf(out, n, "%s", base); return 0; }
    return -1;
}

/* Da uno zip: si scompatta in DATI/zip-temporaneo, si scende nelle cartelle che fanno solo da
 * involucro (una sola cartella e nient'altro), poi si importa da lì come da una cartella, e alla
 * fine la cartella temporanea si cancella. */
static int ha_immagine(const char *cartella)
{
    DIR *d = opendir(cartella);
    struct dirent *e;
    int si = 0;
    while (d && (e = readdir(d))) if (finisce_con(e->d_name, ".cue") || finisce_con(e->d_name, ".iso")) si = 1;
    if (d) closedir(d);
    return si;
}

static int unica_cartella(const char *cartella, char *out, size_t n)
{
    DIR *d = opendir(cartella);
    struct dirent *e;
    int cartelle = 0, altro = 0;
    while (d && (e = readdir(d))) {
        if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
        char p[1100];
        snprintf(p, sizeof p, "%s/%s", cartella, e->d_name);
        if (e_cartella(p)) { cartelle++; snprintf(out, n, "%s", p); }
        else altro++;
    }
    if (d) closedir(d);
    return cartelle == 1 && !altro ? 0 : -1;
}

static int importa_da_zip(const char *zip, const char *dati, win_avanzamento f, void *u, char *err, size_t n)
{
    char tmp[1024], base[1024], c[1024];
    snprintf(tmp, sizeof tmp, "%s/zip-temporaneo", dati);
    cancella_albero(tmp);
    if (crea_cartelle(tmp)) return guasto(err, n, "Cannot create %s: %s", tmp, strerror(errno));
    avanzamento av = { .f = f, .u = u, .cosa = "zip" };
    int r = scompatta_zip(zip, tmp, &av, err, n);
    if (!r) {
        snprintf(base, sizeof base, "%s", tmp);
        for (int k = 0; k < 8 && cartella_del_programma(base, c, sizeof c) && !ha_immagine(base); k++) {
            if (unica_cartella(base, c, sizeof c)) break;
            snprintf(base, sizeof base, "%s", c);
        }
        if (cartella_del_programma(base, c, sizeof c) && !ha_immagine(base))
            r = errore(err, n, "The zip contains neither %s%s%s nor a CD image (.iso or .cue with its .bin files)",
                       win_importa.cartella ? win_importa.cartella : "",
                       win_importa.cartella && win_importa.cartella[0] ? "/" : "", win_importa.eseguibile);
        else r = win_importa_da(base, dati, f, u, err, n);
    }
    cancella_albero(tmp);
    return r;
}

int win_importa_da(const char *origine, const char *dati, win_avanzamento f, void *u, char *err, size_t n)
{
    char tmp[1024];
    if (!origine || !origine[0]) return errore(err, n, "No source given");
    snprintf(tmp, sizeof tmp, "%s", origine);
    size_t l = strlen(tmp);
    while (l > 1 && tmp[l - 1] == '/') tmp[--l] = 0;
    if (!strncmp(tmp, "file://", 7)) memmove(tmp, tmp + 7, strlen(tmp + 7) + 1);   /* trascinato da un file manager */
    if (access(tmp, R_OK)) return errore(err, n, "Cannot open %s: %s", tmp, strerror(errno));
    if (finisce_con(tmp, ".zip") && !e_cartella(tmp)) return importa_da_zip(tmp, dati, f, u, err, n);

    avanzamento av = { .f = f, .u = u };
    disco d;
    memset(&d, 0, sizeof d);
    sorgente s = { 0 };
    char cartella[1024] = "", musica[1024], lettore[512] = "";
    win_percorso_dati(dati, "musica", musica, sizeof musica);
    int c_e_gioco = 0, c_e_cue = 0;

    if (e_cartella(tmp)) {
        if (!cartella_del_programma(tmp, cartella, sizeof cartella)) { s.cartella = cartella; c_e_gioco = 1; }
        else {
            /* una cartella con un'immagine dentro (un solo .cue, o .iso) */
            DIR *dd = opendir(tmp);
            struct dirent *e;
            char trovata[1024] = "";
            while (dd && (e = readdir(dd)))
                if (finisce_con(e->d_name, ".cue") || (!trovata[0] && finisce_con(e->d_name, ".iso")))
                    snprintf(trovata, sizeof trovata, "%s/%s", tmp, e->d_name);
            if (dd) closedir(dd);
            if (trovata[0]) return win_importa_da(trovata, dati, f, u, err, n);
        }
#ifdef __linux__
        dispositivo_di(tmp, lettore, sizeof lettore);
        if (lettore[0] && strncmp(lettore, "/dev/sr", 7) && strncmp(lettore, "/dev/cdrom", 10) && strncmp(lettore, "/dev/scd", 8)) lettore[0] = 0;
#endif
    } else {
        if (apri_immagine(&d, tmp, err, n)) return -1;
        c_e_cue = d.n_tracce > 0;
        if (d.dati) {
            s.d = &d;
            char ese[1200];
            voce_disco v;
            if (win_importa.cartella && win_importa.cartella[0]) snprintf(ese, sizeof ese, "%s/%s", win_importa.cartella, win_importa.eseguibile);
            else snprintf(ese, sizeof ese, "%s", win_importa.eseguibile);
            c_e_gioco = !trova_nel_disco(&d, ese, &v);
        }
    }

    int musica_cue = 0;
    for (int k = 0; k < d.n_tracce; k++) if (d.tracce[k].audio) musica_cue = 1;
    int solo_musica = 0;
    if (!c_e_gioco) {
        /* forse solo musica */
        if (musica_cue) solo_musica = 1;
        else if (e_cartella(tmp)) {
            DIR *dd = opendir(tmp);
            struct dirent *e;
            while (dd && (e = readdir(dd))) if (finisce_con(e->d_name, ".wav") && numero_nel_nome(e->d_name) > 0) solo_musica = 1;
            if (dd) closedir(dd);
        }
        if (!solo_musica) {
            chiudi_disco(&d);
            return errore(err, n, "%s does not contain %s%s%s", tmp, win_importa.cartella ? win_importa.cartella : "",
                          win_importa.cartella && win_importa.cartella[0] ? "/" : "", win_importa.eseguibile);
        }
    }

    if (c_e_gioco && win_importa.sha1) {
        char esa[41];
        if (impronta(&s, esa)) { chiudi_disco(&d); return errore(err, n, "Cannot read %s", win_importa.eseguibile); }
        if (strcasecmp(esa, win_importa.sha1)) {
            chiudi_disco(&d);
            return errore(err, n, "This is a different version of %s. Needed: %s.", win_importa.eseguibile,
                          win_importa.versione ? win_importa.versione : "the one this port was made from");
        }
    }

    /* quanto c'è da copiare */
    if (c_e_gioco) {
        av.totale += misura(&s, win_importa.eseguibile);
        for (int k = 0; k < WIN_IMPORTA_MAX && win_importa.copia[k]; k++) av.totale += misura(&s, win_importa.copia[k]);
        for (int k = 0; k < WIN_IMPORTA_MAX && win_importa.richiesti[k]; k++)
            if (!misura(&s, win_importa.richiesti[k])) {
                chiudi_disco(&d);
                return errore(err, n, "%s is missing from the source", win_importa.richiesti[k]);
            }
    }
    for (int k = 0; k < d.n_tracce; k++) if (d.tracce[k].audio) av.totale += (uint64_t)d.tracce[k].settori * 2352u;
#ifdef __linux__
    if (lettore[0]) av.totale += byte_audio_lettore(lettore);
#endif
    if (e_cartella(tmp) && solo_musica) av.totale += misura_cartella_vera(tmp);

    int r = 0;
    if (c_e_gioco) {
        char destinazione[1024], a[1200];
        snprintf(destinazione, sizeof destinazione, "%s/cd%s%s", dati,
                 win_importa.cartella && win_importa.cartella[0] ? "/" : "", win_importa.cartella ? win_importa.cartella : "");
        /* si copia in una cartella nuova e poi si scambia, così un'importazione interrotta non rovina la vecchia */
        char nuova[1100];
        snprintf(nuova, sizeof nuova, "%s.nuova", destinazione);
        cancella_albero(nuova);
        if (crea_cartelle(nuova)) { chiudi_disco(&d); return guasto(err, n, "Cannot create %s: %s", nuova, strerror(errno)); }
        av.cosa = "game files";
        snprintf(a, sizeof a, "%s/%s", nuova, win_importa.eseguibile);
        r = copia(&s, win_importa.eseguibile, a, &av, err, n);
        for (int k = 0; !r && k < WIN_IMPORTA_MAX && win_importa.copia[k]; k++) {
            if (!misura(&s, win_importa.copia[k])) continue;           /* facoltativo e assente */
            snprintf(a, sizeof a, "%s/%s", nuova, win_importa.copia[k]);
            char *b = strrchr(a, '/');
            *b = 0; crea_cartelle(a); *b = '/';
            r = copia(&s, win_importa.copia[k], a, &av, err, n);
        }
        if (!r) {
            char vecchia[1100];
            snprintf(vecchia, sizeof vecchia, "%s.vecchia", destinazione);
            if (e_cartella(destinazione) && rename(destinazione, vecchia)) r = guasto(err, n, "Cannot replace %s: %s", destinazione, strerror(errno));
            else if (rename(nuova, destinazione)) r = guasto(err, n, "Cannot create %s: %s", destinazione, strerror(errno));
            if (!r && e_cartella(vecchia)) cancella_albero(vecchia);
        }
    }
    int brani = 0;
    if (!r) {
        av.cosa = "music";
        if (musica_cue) brani = musica_da_cue(&d, musica, &av, err, n);
#ifdef __linux__
        else if (lettore[0]) brani = musica_da_lettore(lettore, musica, &av, err, n);
#endif
        else if (solo_musica && e_cartella(tmp)) brani = musica_da_wav(tmp, musica, &av, err, n);
        if (brani < 0) r = -1;
    }
    chiudi_disco(&d);
    if (!r && err && n) {
        if (c_e_gioco && brani > 0) snprintf(err, n, "Game files and %d music track%s imported.", brani, brani == 1 ? "" : "s");
        else if (c_e_gioco) snprintf(err, n, "Game files imported. No CD music found%s.", c_e_cue ? " in the cue sheet" : " (import a BIN/CUE image or a folder of WAV tracks to add it)");
        else snprintf(err, n, "%d music track%s imported.", brani, brani == 1 ? "" : "s");
    }
    (void)c_e_cue;
    return r;
}

/* --- ricerca dei dischi ---------------------------------------------------------------------- */

static void aggiungi_se_c_e(const char *p, char sorgenti[][1024], int *k, int massimo)
{
    char c[1024];
    if (*k >= massimo || !win_importa.eseguibile) return;
    if (!cartella_del_programma(p, c, sizeof c)) snprintf(sorgenti[(*k)++], 1024, "%s", p);
}

static void cerca_in(const char *base, char sorgenti[][1024], int *k, int massimo, int profondita)
{
    DIR *d = opendir(base);
    if (!d) return;
    struct dirent *e;
    while ((e = readdir(d)) && *k < massimo) {
        if (e->d_name[0] == '.') continue;
        char p[1024];
        snprintf(p, sizeof p, "%s/%s", base, e->d_name);
        if (!e_cartella(p)) continue;
        aggiungi_se_c_e(p, sorgenti, k, massimo);
        if (profondita > 1) cerca_in(p, sorgenti, k, massimo, profondita - 1);
    }
    closedir(d);
}

int win_cerca_sorgenti(char sorgenti[][1024], int massimo)
{
    int k = 0;
#ifdef _WIN32
    for (char l = 'C'; l <= 'Z' && k < massimo; l++) {
        char p[4] = { l, ':', '/', 0 };
        aggiungi_se_c_e(p, sorgenti, &k, massimo);
    }
#else
    const char *utente = getenv("USER");
    char p[512];
    if (utente) {
        snprintf(p, sizeof p, "/media/%s", utente); cerca_in(p, sorgenti, &k, massimo, 1);
        snprintf(p, sizeof p, "/run/media/%s", utente); cerca_in(p, sorgenti, &k, massimo, 1);
    }
    cerca_in("/media", sorgenti, &k, massimo, 1);
    cerca_in("/mnt", sorgenti, &k, massimo, 1);
#endif
    return k;
}

/* --- da riga di comando: --importa SORGENTE ---------------------------------------------------- */

static int stampa_avanzamento(const char *cosa, double frazione, void *u)
{
    static int ultimo = -1;
    int pc = (int)(frazione * 100);
    (void)u;
    if (pc != ultimo) { fprintf(stderr, "\rImporting %s... %3d%%", cosa ? cosa : "", pc); ultimo = pc; }
    return 0;
}

int win_importa_riga_di_comando(const char *origine, const char *dati)
{
    char msg[600];
    int r = win_importa_da(origine, dati, stampa_avanzamento, NULL, msg, sizeof msg);
    fprintf(stderr, "\r%-60s\r", "");
    fprintf(stderr, "%s%s\n", r ? "Import failed: " : "", msg);
    if (!r) fprintf(stderr, "Data folder: %s\n", dati);
    return r ? 1 : 0;
}

/* --- per un launcher: --prepara [--importa SORGENTE] -------------------------------------------- */

double win_prepara_fino = 1.0;

static int riga_avanzamento(const char *cosa, double frazione, void *u)
{
    int *ultimo = u, pc = (int)(frazione * 100);
    if (pc > 100) pc = 100;
    if (pc != *ultimo) { printf("progress %.2f Copying %s\n", pc / 100.0 * win_prepara_fino, cosa ? cosa : "files"); fflush(stdout); *ultimo = pc; }
    return 0;
}

/* La preparazione che chiede RecompLauncher ("prepare" di recomplauncher.json): nessuna finestra né
 * domanda, righe "progress FRAZIONE TESTO" sull'uscita, "wrong-input game MOTIVO" se la copia non va
 * bene, 0 solo se i dati ci sono. Senza sorgente (dopo un aggiornamento) bastano i dati già importati. */
int win_prepara(const char *origine, const char *dati)
{
    char msg[600] = "";
    int ultimo = -1;
    if (!origine || !origine[0]) {
        if (win_dati_presenti(dati)) { printf("progress %.2f Already imported\n", win_prepara_fino); fflush(stdout); return 0; }
        printf("The game files are not in %s: choose your copy of the game again.\n", dati);
        fflush(stdout);
        return 1;
    }
    printf("progress 0 Checking your copy\n");
    fflush(stdout);
    guasto_nostro = 0;
    if (crea_cartelle(dati)) { printf("Cannot create %s: %s\n", dati, strerror(errno)); fflush(stdout); return 1; }
    int r = win_importa_da(origine, dati, riga_avanzamento, &ultimo, msg, sizeof msg);
    if (!r && !win_dati_presenti(dati)) {
        r = -1;
        snprintf(msg, sizeof msg, "This has only music in it, not the game.");
    }
    for (char *c = msg; *c; c++) if (*c == '\n' || *c == '\r') *c = ' ';
    if (!r) printf("progress %.2f %s\n", win_prepara_fino, msg);
    else if (guasto_nostro) printf("%s\n", msg);
    else printf("wrong-input game %s\n", msg);
    fflush(stdout);
    return !r ? 0 : guasto_nostro ? 1 : 2;
}
