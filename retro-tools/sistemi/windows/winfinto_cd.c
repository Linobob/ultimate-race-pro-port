/* winfinto_cd.c — la musica del CD (MCI "cdaudio", mciSendStringA) suonata da file.
 *
 * I giochi del tempo mettevano la musica come tracce audio sul CD e la suonavano con comandi
 * testuali: "open cdaudio", "play cdaudio from 2 to 3", "status cdaudio length track 2"...
 * Qui il "CD" è una cartella o un'immagine (opzione --cd-audio):
 *   - una cartella con un file WAV per traccia; il numero della traccia è l'ultimo numero nel nome
 *     ("02.wav", "Track 02.wav", "Gioco (Track 2).wav");
 *   - un file .cue (anche dentro la cartella) con i suoi BIN (settori grezzi da 2352 byte) o WAV.
 * Le tracce che mancano (di solito la 1, quella dei dati) contano come tracce di dati.
 * La musica si aggiunge al mescolatore di DirectSound (win_mescola_suono), quindi si sente solo
 * con uno strato audio vero (winfinto_sdl.c); senza, il tempo passa lo stesso.
 * Comandi: open, close, set (time format milliseconds/tmsf/msf, audio all on/off, door),
 * status (number of tracks, length, position, mode, media present, ready, current track,
 * type track, time format, start position), play (from, to), seek, stop, pause, resume;
 * "notify" manda MM_MCINOTIFY alla finestra. (retro-tools, licenza MIT)
 */
#define _GNU_SOURCE
#include <ctype.h>
#include <dirent.h>
#include <fcntl.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#ifndef _WIN32
#include <sys/mman.h>
#endif
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#include "winfinto.h"

const char *win_cd_audio;                     /* --cd-audio: cartella o file .cue, o NULL */
int win_cd_volume = 100;                      /* --cd-volume, in percento */

#define MAX_TRACCE 99
#define MM_MCINOTIFY 0x3b9
#define MCIERR_UNRECOGNIZED_COMMAND 261
#define MCIERR_INVALID_DEVICE_NAME 263
#define MCIERR_OUTOFRANGE 282
#define MCIERR_MISSING_PARAMETER 273

typedef struct {
    int c_e, audio;
    const uint8_t *dati;                      /* campioni (dentro un file mappato in memoria) */
    uint32_t campioni;                        /* quanti, per canale */
    int canali, bit, frequenza;
    uint32_t inizio_ms, durata_ms;            /* sul disco finto */
} traccia;

static traccia tracce[MAX_TRACCE + 1];        /* tracce[1] ... tracce[n_tracce] */
static int n_tracce, pronto;

static struct {
    int aperto, formato, muto;                /* formato: 0 millisecondi, 1 tmsf, 2 msf */
    int suona, in_pausa;
    double ora_ms, fine_ms;                   /* posizione sul disco e dove fermarsi */
    uint32_t avvisa;                          /* finestra da avvisare alla fine (notify), o 0 */
    int finito;                               /* la musica è arrivata in fondo: avviso da mandare */
    uint64_t ultimo;                          /* per far passare il tempo senza scheda audio */
} cd;

/* --- lettura dei file ------------------------------------------------------------------------ */
static const uint8_t *mappa(const char *percorso, size_t *n)
{
#if defined(_WIN32) || defined(__EMSCRIPTEN__)
    return os_mappa_lettura(percorso, n);
#endif
    int fd = open(percorso, O_RDONLY);
    struct stat st;
    if (fd < 0) return NULL;
    if (fstat(fd, &st) || st.st_size <= 0) { close(fd); return NULL; }
#ifdef _WIN32
    void *p = NULL;
#else
    void *p = mmap(NULL, (size_t)st.st_size, PROT_READ, MAP_PRIVATE, fd, 0);
    if (p == MAP_FAILED) p = NULL;
#endif
    close(fd);
    if (!p) return NULL;
    *n = (size_t)st.st_size;
    return p;
}

static uint32_t le32(const uint8_t *p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }
static uint16_t le16(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }

/* WAV PCM a 8 o 16 bit, mono o stereo: riempie dati/campioni/formato. 0 se va. */
static int leggi_wav(const char *percorso, traccia *t)
{
    size_t n;
    const uint8_t *f = mappa(percorso, &n), *dati = NULL;
    uint32_t byte = 0;
    if (!f) { win_log("CD audio: non riesco a leggere %s", percorso); return -1; }
    if (n < 12 || memcmp(f, "RIFF", 4) || memcmp(f + 8, "WAVE", 4)) { win_log("CD audio: %s non è un file WAV", percorso); return -1; }
    t->canali = 0;
    for (size_t p = 12; p + 8 <= n;) {
        uint32_t l = le32(f + p + 4);
        if (!memcmp(f + p, "fmt ", 4) && l >= 16 && p + 8 + 16 <= n) {
            uint16_t tipo = le16(f + p + 8);
            t->canali = le16(f + p + 10); t->frequenza = (int)le32(f + p + 12); t->bit = le16(f + p + 22);
            if ((tipo != 1 && tipo != 0xfffe) || t->canali < 1 || t->canali > 2 || (t->bit != 8 && t->bit != 16) || t->frequenza <= 0) {
                win_log("CD audio: %s: formato non gestito (tipo %u, %d canali, %d bit): serve PCM a 8 o 16 bit, mono o stereo",
                        percorso, tipo, t->canali, t->bit);
                return -1;
            }
        } else if (!memcmp(f + p, "data", 4)) {
            dati = f + p + 8;
            byte = (uint32_t)(p + 8 + l > n ? n - p - 8 : l);
        }
        p += 8 + (size_t)l + (l & 1);
    }
    if (!t->canali || !dati) { win_log("CD audio: %s: mancano le parti fmt o data", percorso); return -1; }
    t->dati = dati;
    t->campioni = byte / (uint32_t)(t->canali * t->bit / 8);
    return 0;
}

/* L'ultimo numero nel nome del file: il numero della traccia. 0 se non c'è. */
static int numero_nel_nome(const char *nome)
{
    int numero = 0;
    for (const char *p = nome; *p; p++)
        if (isdigit((unsigned char)*p) && (p == nome || !isdigit((unsigned char)p[-1]))) numero = atoi(p);
    return numero;
}

static int finisce_con(const char *s, const char *coda)
{
    size_t a = strlen(s), b = strlen(coda);
    return a >= b && !strcasecmp(s + a - b, coda);
}

/* Un file .cue: FILE "x" BINARY|WAVE, TRACK nn AUDIO|MODE..., INDEX 00/01 mm:ss:ff. */
static int leggi_cue(const char *percorso)
{
    FILE *f = fopen(percorso, "r");
    char riga[1024], cartella[1024], file[2048] = "";
    if (!f) { win_log("CD audio: non riesco a leggere %s", percorso); return -1; }
    snprintf(cartella, sizeof cartella, "%s", percorso);
    char *barra = strrchr(cartella, '/');
    if (barra) barra[1] = 0; else strcpy(cartella, "./");
    /* per ogni traccia: in quale file, dove comincia (settori), dove comincia la pausa prima */
    struct { int file, audio; long inizio, pausa; } t[MAX_TRACCE + 1];
    struct { const uint8_t *dati; size_t byte; long settori, base; int wav; traccia formato; } files[MAX_TRACCE + 1];
    int n_file = 0, corrente = 0;
    memset(t, 0, sizeof t);
    while (fgets(riga, sizeof riga, f)) {
        char *p = riga;
        while (isspace((unsigned char)*p)) p++;
        if (!strncasecmp(p, "FILE", 4) && n_file < MAX_TRACCE) {
            char *a = strchr(p, '"'), *b = a ? strchr(a + 1, '"') : NULL;
            if (!a || !b) continue;
            *b = 0;
            snprintf(file, sizeof file, "%s%s", a[1] == '/' ? "" : cartella, a + 1);
            int wav = strcasestr(b + 1, "WAVE") != NULL;
            memset(&files[n_file], 0, sizeof files[n_file]);
            files[n_file].wav = wav;
            if (wav) {
                if (leggi_wav(file, &files[n_file].formato)) { fclose(f); return -1; }
                files[n_file].dati = files[n_file].formato.dati;
                files[n_file].byte = (size_t)files[n_file].formato.campioni * 4;   /* il CD: stereo, 16 bit */
            } else if (!(files[n_file].dati = mappa(file, &files[n_file].byte))) {
                win_log("CD audio: non riesco a leggere %s (citato da %s)", file, percorso);
                fclose(f); return -1;
            }
            files[n_file].settori = (long)(files[n_file].byte / 2352);
            files[n_file].base = n_file ? files[n_file - 1].base + files[n_file - 1].settori : 0;
            n_file++;
        } else if (!strncasecmp(p, "TRACK", 5) && n_file) {
            int numero = atoi(p + 5);
            if (numero < 1 || numero > MAX_TRACCE) continue;
            corrente = numero;
            t[numero].file = n_file; t[numero].audio = strcasestr(p, "AUDIO") != NULL;
            t[numero].inizio = t[numero].pausa = -1;
        } else if (!strncasecmp(p, "INDEX", 5) && corrente) {
            int indice, m, s, fr;
            if (sscanf(p + 5, "%d %d:%d:%d", &indice, &m, &s, &fr) != 4) continue;
            long settore = ((long)m * 60 + s) * 75 + fr;
            if (indice == 1) t[corrente].inizio = settore; else if (indice == 0) t[corrente].pausa = settore;
        }
    }
    fclose(f);
    for (int k = 1; k <= MAX_TRACCE; k++) {
        if (!t[k].file || t[k].inizio < 0) continue;
        int fi = t[k].file - 1;
        long fine = files[fi].settori;                /* fino alla traccia dopo nello stesso file */
        for (int j = k + 1; j <= MAX_TRACCE; j++)
            if (t[j].file == t[k].file && t[j].inizio >= 0) { fine = t[j].pausa >= 0 ? t[j].pausa : t[j].inizio; break; }
        if (fine < t[k].inizio) fine = t[k].inizio;
        traccia *tr = &tracce[k];
        memset(tr, 0, sizeof *tr);
        tr->c_e = 1; tr->audio = t[k].audio;
        tr->inizio_ms = (uint32_t)((files[fi].base + t[k].inizio) * 1000 / 75);
        tr->durata_ms = (uint32_t)((fine - t[k].inizio) * 1000 / 75);
        if (tr->audio) {
            tr->canali = 2; tr->bit = 16; tr->frequenza = 44100;
            if (files[fi].wav) { tr->canali = files[fi].formato.canali; tr->bit = files[fi].formato.bit; tr->frequenza = files[fi].formato.frequenza; }
            uint32_t per_settore = files[fi].wav ? (uint32_t)tr->frequenza / 75 : 588;
            tr->dati = files[fi].dati + (size_t)t[k].inizio * per_settore * (uint32_t)(tr->canali * tr->bit / 8);
            tr->campioni = (uint32_t)(fine - t[k].inizio) * per_settore;
        }
        if (k > n_tracce) n_tracce = k;
    }
    return n_tracce ? 0 : -1;
}

/* Una cartella: un .cue, se c'è; altrimenti i WAV con il numero della traccia nel nome. */
static int leggi_cartella(const char *percorso)
{
    DIR *d = opendir(percorso);
    struct dirent *e;
    char file[2048];
    if (!d) { win_log("CD audio: %s non è né una cartella né un file .cue", percorso); return -1; }
    while ((e = readdir(d)))
        if (finisce_con(e->d_name, ".cue")) {
            snprintf(file, sizeof file, "%s/%s", percorso, e->d_name);
            closedir(d);
            return leggi_cue(file);
        }
    rewinddir(d);
    while ((e = readdir(d))) {
        int numero = numero_nel_nome(e->d_name);
        if (!finisce_con(e->d_name, ".wav") || numero < 1 || numero > MAX_TRACCE) continue;
        snprintf(file, sizeof file, "%s/%s", percorso, e->d_name);
        traccia t;
        memset(&t, 0, sizeof t);
        if (leggi_wav(file, &t)) continue;
        if (tracce[numero].c_e) { win_log("CD audio: due file per la traccia %d: tengo il primo", numero); continue; }
        t.c_e = t.audio = 1;
        tracce[numero] = t;
        if (numero > n_tracce) n_tracce = numero;
    }
    closedir(d);
    /* il disco finto: le tracce una dopo l'altra; quelle che mancano sono tracce di dati di 2 secondi */
    uint32_t ms = 0;
    for (int k = 1; k <= n_tracce; k++) {
        traccia *t = &tracce[k];
        if (!t->c_e) { t->c_e = 1; t->durata_ms = 2000; }
        else t->durata_ms = (uint32_t)((uint64_t)t->campioni * 1000 / (uint32_t)t->frequenza);
        t->inizio_ms = ms;
        ms += t->durata_ms;
    }
    return n_tracce ? 0 : -1;
}

static int prepara(void)
{
    if (pronto) return pronto > 0;
    pronto = -1;
    if (!win_cd_audio) return 0;
    struct stat st;
    int r = !stat(win_cd_audio, &st) && S_ISDIR(st.st_mode) ? leggi_cartella(win_cd_audio) : leggi_cue(win_cd_audio);
    if (r) { win_log("CD audio: nessuna traccia audio trovata in %s", win_cd_audio); n_tracce = 0; return 0; }
    int audio = 0;
    for (int k = 1; k <= n_tracce; k++) audio += tracce[k].audio;
    win_log("CD audio: %d tracce, di cui %d audio, da %s", n_tracce, audio, win_cd_audio);
    for (int k = 1; k <= n_tracce; k++)
        if (tracce[k].audio)
            win_log("  traccia %2d: %u:%02u, %d Hz, %d canali, %d bit", k, tracce[k].durata_ms / 60000,
                    tracce[k].durata_ms / 1000 % 60, tracce[k].frequenza, tracce[k].canali, tracce[k].bit);
    pronto = 1;
    return 1;
}

/* --- il lettore -------------------------------------------------------------------------------- */
static double fine_disco(void) { return n_tracce ? tracce[n_tracce].inizio_ms + tracce[n_tracce].durata_ms : 0; }
static int traccia_a(double ms)
{
    for (int k = 1; k <= n_tracce; k++)
        if (ms >= tracce[k].inizio_ms && ms < (double)tracce[k].inizio_ms + tracce[k].durata_ms) return k;
    return 0;
}

/* Aggiunge la musica a `somma` (stereo, int32). Dal thread dell'audio, con win_suono_blocca() attorno ai cambi. */
void win_cd_mescola(int32_t *somma, int campioni, int frequenza)
{
    if (!cd.suona || cd.in_pausa) return;
    int32_t volume = cd.muto ? 0 : win_cd_volume * 256 / 100;
    double passo = 1000.0 / frequenza;
    int k = traccia_a(cd.ora_ms);
    for (int i = 0; i < campioni; i++, cd.ora_ms += passo) {
        if (cd.ora_ms >= cd.fine_ms) { cd.suona = 0; cd.finito = 1; return; }
        traccia *t = &tracce[k];
        if (!k || cd.ora_ms >= (double)t->inizio_ms + t->durata_ms) { k = traccia_a(cd.ora_ms); t = &tracce[k]; }
        if (!k || !t->audio) continue;
        uint32_t n = (uint32_t)((cd.ora_ms - t->inizio_ms) * t->frequenza / 1000.0);
        if (n >= t->campioni) continue;
        const uint8_t *p = t->dati + (size_t)n * (uint32_t)(t->canali * t->bit / 8);
        int32_t l, r;
        if (t->bit == 8) { l = ((int32_t)p[0] - 128) << 8; r = t->canali > 1 ? ((int32_t)p[1] - 128) << 8 : l; }
        else { l = (int16_t)le16(p); r = t->canali > 1 ? (int16_t)le16(p + 2) : l; }
        somma[2 * i] += l * volume >> 8;
        somma[2 * i + 1] += r * volume >> 8;
    }
}

static uint64_t adesso_ms(void)
{
    return win_orologio_us() / 1000;
}

/* Chiamata spesso (da PeekMessageA): senza scheda audio fa passare il tempo; manda gli avvisi. */
void win_cd_controlla(void)
{
    uint64_t ora = adesso_ms();
    win_suono_blocca();
    if (!win_suono_vero && cd.suona && !cd.in_pausa) {
        cd.ora_ms += (double)(ora - cd.ultimo);
        if (cd.ora_ms >= cd.fine_ms) { cd.ora_ms = cd.fine_ms; cd.suona = 0; cd.finito = 1; }
    }
    cd.ultimo = ora;
    int avviso = cd.finito && cd.avvisa;
    uint32_t finestra = cd.avvisa;
    if (cd.finito) { cd.finito = 0; cd.avvisa = 0; }
    win_suono_sblocca();
    if (avviso) win_accoda_messaggio(finestra, MM_MCINOTIFY, 1, 1);          /* MCI_NOTIFY_SUCCESSFUL */
}

/* --- i comandi --------------------------------------------------------------------------------- */
static void rispondi(uint32_t dove, uint32_t spazio, const char *testo)
{
    if (dove && spazio) snprintf(S(dove), spazio, "%s", testo);
}

/* Da tempo scritto nel formato in uso a millisecondi sul disco; -1 se non va. */
static double leggi_tempo(const char *s)
{
    int v[4] = { 0 }, n = 0;
    for (const char *p = s; *p && n < 4; n++) {
        if (!isdigit((unsigned char)*p)) return -1;
        v[n] = atoi(p);
        while (isdigit((unsigned char)*p)) p++;
        if (*p == ':') p++; else if (*p) return -1;
    }
    if (!n) return -1;
    if (cd.formato == 0) return v[0];
    if (cd.formato == 2) return ((double)v[0] * 60 + v[1]) * 1000 + v[2] * 1000.0 / 75;
    if (v[0] < 1 || v[0] > n_tracce) return -1;                                   /* tmsf */
    return tracce[v[0]].inizio_ms + ((double)v[1] * 60 + v[2]) * 1000 + v[3] * 1000.0 / 75;
}

static void scrivi_tempo(char *s, size_t n, double ms, int durata)
{
    if (cd.formato == 0) { snprintf(s, n, "%lu", (unsigned long)(ms + 0.5)); return; }
    int traccia = 0;
    if (cd.formato == 1 && !durata && (traccia = traccia_a(ms)) > 0) ms -= tracce[traccia].inizio_ms;
    unsigned long fotogrammi = (unsigned long)(ms * 75 / 1000 + 0.5);
    if (cd.formato == 1 && !durata) snprintf(s, n, "%02d:%02lu:%02lu:%02lu", traccia, fotogrammi / 4500, fotogrammi / 75 % 60, fotogrammi % 75);
    else snprintf(s, n, "%02lu:%02lu:%02lu", fotogrammi / 4500, fotogrammi / 75 % 60, fotogrammi % 75);
}

/* L'avviso che sostituisce quello di prima: MCI_NOTIFY_ABORTED (4) a chi aspettava ancora. */
static void interrompi_avviso(void)
{
    if (cd.avvisa) win_accoda_messaggio(cd.avvisa, MM_MCINOTIFY, 4, 1);
    cd.avvisa = 0;
}

static uint32_t comando(char **p, int n, uint32_t risposta, uint32_t spazio, uint32_t finestra)
{
    char testo[64];
    const char *c = p[0];
    int avvisa = 0;
    for (int i = 2; i < n; i++) if (!strcmp(p[i], "notify")) avvisa = 1;

    if (!strcmp(c, "open")) { cd.aperto = 1; rispondi(risposta, spazio, "1"); }
    else if (!strcmp(c, "close")) { interrompi_avviso(); cd.suona = 0; cd.aperto = 0; }
    else if (!strcmp(c, "set")) {
        for (int i = 2; i < n; i++) {
            if (!strcmp(p[i], "format") && i + 1 < n) {
                const char *f = p[++i];
                cd.formato = !strcmp(f, "tmsf") ? 1 : !strcmp(f, "msf") ? 2 : !strcmp(f, "milliseconds") || !strcmp(f, "ms") ? 0 : -1;
                if (cd.formato < 0) { cd.formato = 0; return MCIERR_OUTOFRANGE; }
            } else if (!strcmp(p[i], "audio") && i + 2 < n) {
                cd.muto = !strcmp(p[i + 2], "off");
                i += 2;
            }
        }
    } else if (!strcmp(c, "status")) {
        const char *cosa = n > 2 ? p[2] : "";
        int t = 0;
        for (int i = 2; i + 1 < n; i++) if (!strcmp(p[i], "track")) t = atoi(p[i + 1]);
        if (t && (t < 1 || t > n_tracce)) return MCIERR_OUTOFRANGE;
        if (!strcmp(cosa, "number")) snprintf(testo, sizeof testo, "%d", n_tracce);
        else if (!strcmp(cosa, "length")) scrivi_tempo(testo, sizeof testo, t ? tracce[t].durata_ms : fine_disco(), 1);
        else if (!strcmp(cosa, "position")) scrivi_tempo(testo, sizeof testo, t ? tracce[t].inizio_ms : cd.ora_ms, 0);
        else if (!strcmp(cosa, "start")) scrivi_tempo(testo, sizeof testo, tracce[1].inizio_ms, 0);
        else if (!strcmp(cosa, "mode")) snprintf(testo, sizeof testo, "%s", cd.suona ? (cd.in_pausa ? "paused" : "playing") : "stopped");
        else if (!strcmp(cosa, "media") || !strcmp(cosa, "ready")) snprintf(testo, sizeof testo, "true");
        else if (!strcmp(cosa, "current")) snprintf(testo, sizeof testo, "%d", traccia_a(cd.ora_ms) ? traccia_a(cd.ora_ms) : 1);
        else if (!strcmp(cosa, "type")) { if (!t) return MCIERR_MISSING_PARAMETER; snprintf(testo, sizeof testo, "%s", tracce[t].audio ? "audio" : "other"); }
        else if (!strcmp(cosa, "time")) snprintf(testo, sizeof testo, "%s", cd.formato == 1 ? "tmsf" : cd.formato == 2 ? "msf" : "milliseconds");
        else return MCIERR_UNRECOGNIZED_COMMAND;
        rispondi(risposta, spazio, testo);
    } else if (!strcmp(c, "play") || !strcmp(c, "seek")) {
        double da = cd.ora_ms, a = fine_disco();
        for (int i = 2; i + 1 < n; i++) {
            if (!strcmp(p[i], "from") || (!strcmp(p[i], "to") && !strcmp(c, "seek"))) {
                if (!strcmp(p[i + 1], "start")) da = tracce[1].inizio_ms;
                else if (!strcmp(p[i + 1], "end")) da = fine_disco();
                else if ((da = leggi_tempo(p[i + 1])) < 0) return MCIERR_OUTOFRANGE;
                i++;
            } else if (!strcmp(p[i], "to")) {
                if ((a = leggi_tempo(p[i + 1])) < 0) return MCIERR_OUTOFRANGE;
                i++;
            }
        }
        if (cd.formato == 1) {                         /* "to 3" in tmsf: fino all'inizio della traccia 3 */
            for (int i = 2; i + 1 < n; i++)
                if (!strcmp(p[i], "to") && !strchr(p[i + 1], ':') && strcmp(c, "seek")) {
                    int t = atoi(p[i + 1]);
                    a = t > n_tracce ? fine_disco() : tracce[t].inizio_ms;
                }
        }
        if (da > fine_disco() || a > fine_disco() + 1000) return MCIERR_OUTOFRANGE;
        interrompi_avviso();
        cd.ora_ms = da;
        if (!strcmp(c, "seek")) { cd.suona = 0; }
        else {
            cd.fine_ms = a; cd.suona = da < a; cd.in_pausa = 0; cd.finito = !cd.suona;
            if (avvisa) cd.avvisa = finestra;
            if (!cd.suona && avvisa) cd.finito = 1;
            avvisa = 0;                               /* l'avviso arriva alla fine */
            win_log("CD audio: suono dalla traccia %d (%.0f ms) fino a %.0f ms", traccia_a(da), da, a);
        }
    } else if (!strcmp(c, "stop")) { interrompi_avviso(); cd.suona = 0; cd.in_pausa = 0; }
    else if (!strcmp(c, "pause")) { if (cd.suona) cd.in_pausa = 1; }
    else if (!strcmp(c, "resume")) { cd.in_pausa = 0; }
    else return MCIERR_UNRECOGNIZED_COMMAND;
    if (avvisa && finestra) win_accoda_messaggio(finestra, MM_MCINOTIFY, 1, 1);
    return 0;
}

/* mciSendStringA(comando, risposta, spazio per la risposta, finestra da avvisare) */
WIN_BASE(WINMM, mciSendStringA)
{
    const char *s = win_stringa(a[0]);
    char copia[512], *parole[32];
    int n = 0;
    if (a[1] && a[2]) M8(a[1]) = 0;
    if (!s) return MCIERR_UNRECOGNIZED_COMMAND;
    snprintf(copia, sizeof copia, "%s", s);
    for (char *p = copia; *p; p++) *p = (char)tolower((unsigned char)*p);
    for (char *p = strtok(copia, " \t"); p && n < 32; p = strtok(NULL, " \t")) parole[n++] = p;
    if (n < 2) return MCIERR_UNRECOGNIZED_COMMAND;
    /* il dispositivo: "cdaudio", o un nome qualsiasi aperto con "type cdaudio" (lo accettiamo sempre) */
    int e_cd = !strcmp(parole[1], "cdaudio");
    for (int i = 2; i + 1 < n; i++) if (!strcmp(parole[i], "type") && !strcmp(parole[i + 1], "cdaudio")) e_cd = 1;
    if (!strcmp(parole[0], "open") && !e_cd) return MCIERR_INVALID_DEVICE_NAME;   /* video, MIDI, wave: non ci sono */
    if (!prepara()) return MCIERR_INVALID_DEVICE_NAME;                          /* nessun lettore CD audio */
    win_suono_blocca();
    uint32_t r = comando(parole, n, a[1], a[2], a[3]);
    win_suono_sblocca();
    return r;
}
