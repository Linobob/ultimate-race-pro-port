/* menu.c — i menu del gioco rifatti come il menu delle impostazioni (nota 38).
 *
 * Quando il gioco arriva ai suoi menu (0x434b20, in campionato.c) al posto della sua pagina principale
 * compaiono le nostre schermate, disegnate da retro-tools (win_schermata) con lo stesso stile del menu di
 * Tab: si usano con tastiera, mouse e pad. Scelta la gara, scriviamo pista, giri e opzioni nelle variabili
 * dei menu del gioco e gli facciamo eseguire i suoi comandi, come fa il campionato. Le pagine che non
 * abbiamo ancora rifatto (regolazioni dell'auto, comandi) sono quelle del gioco: le apriamo con il suo
 * comando GoSubPage e, finché è aperta una di quelle, il gioco fa da sé.
 *
 * Niente del gioco sta nel repository: sfondo, carattere, nomi e immagini delle piste si leggono da
 * BIN/data.bin di chi gioca (archivio LIBSYSHEADER1.0).
 * Voce del menu delle impostazioni: "menu-gioco" (nuovi, originali). Nel browser per ora restano gli originali.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <ctype.h>
#include <strings.h>
#include <dirent.h>
#include <sys/stat.h>
#include "winfinto.h"

void f_441530(void), f_432040(void), f_445e50(void), f_4463a0(void), f_433270(void), f_43c490(void);     /* funzioni del gioco */

/* Il percorso vero di un file del gioco, dalla cartella dove è installato: quella attuale non va bene, perché
 * il gioco quando elenca i replay si sposta in REPLAY e ci resta. */
static char installato[260];                    /* win_cartella_virtuale all'avvio: poi segue la cartella attuale */
static int percorso(const char *dentro, char *vero, size_t n, int per_scrivere)
{
    char intero[400];
    if (!installato[0]) snprintf(installato, sizeof installato, "%s", win_cartella_virtuale);
    snprintf(intero, sizeof intero, "%s\\%s", installato, dentro);
    return win_percorso(intero, vero, n, per_scrivere);
}
int urp_percorso(const char *dentro, char *vero, size_t n, int per_scrivere) { return percorso(dentro, vero, n, per_scrivere); }

/* ---- archivio LIBSYSHEADER1.0: 16 byte di firma, quante voci, voci da 0x80 (nome, posizione) ---- */
typedef struct { char nome[0x78]; uint32_t dove, lungo; } voce;
static voce *voci; static int n_voci; static FILE *archivio;

static int apri_archivio(void)
{
    char vero[1200];
    if (percorso("BIN\\DATA.BIN", vero, sizeof vero, 0)) return 0;
    archivio = fopen(vero, "rb");
    if (!archivio) return 0;
    uint8_t t[20];
    if (fread(t, 1, 20, archivio) != 20 || memcmp(t, "LIBSYSHEADER1.0", 15)) return 0;
    n_voci = (int)(t[16] | t[17] << 8 | t[18] << 16 | (uint32_t)t[19] << 24);
    if (n_voci <= 0 || n_voci > 100000) return 0;
    voci = calloc((size_t)n_voci, sizeof *voci);
    fseek(archivio, 0, SEEK_END);
    uint32_t fine = (uint32_t)ftell(archivio);
    fseek(archivio, 20, SEEK_SET);
    for (int i = 0; i < n_voci; i++) {
        uint8_t r[0x80];
        if (fread(r, 1, sizeof r, archivio) != sizeof r) return 0;
        memcpy(voci[i].nome, r, 0x77);
        voci[i].dove = r[0x78] | r[0x79] << 8 | r[0x7a] << 16 | (uint32_t)r[0x7b] << 24;
    }
    for (int i = 0; i < n_voci; i++) {          /* la lunghezza non è scritta: fino al file che segue */
        uint32_t dopo = fine;
        for (int j = 0; j < n_voci; j++)
            if (voci[j].dove > voci[i].dove && voci[j].dove < dopo) dopo = voci[j].dove;
        voci[i].lungo = dopo - voci[i].dove;
    }
    return 1;
}

static uint8_t *leggi(const char *nome, size_t *lungo)
{
    for (int i = 0; i < n_voci; i++) {
        if (strcasecmp(voci[i].nome, nome)) continue;
        uint8_t *b = malloc(voci[i].lungo + 1);
        fseek(archivio, (long)voci[i].dove, SEEK_SET);
        if (fread(b, 1, voci[i].lungo, archivio) != voci[i].lungo) { free(b); return NULL; }
        b[voci[i].lungo] = 0;
        if (lungo) *lungo = voci[i].lungo;
        return b;
    }
    return NULL;
}

/* ---- immagini: RGBA, dall'alto in basso ---- */
typedef struct { int l, h; uint8_t *p; } immagine;

static immagine nuova(int l, int h)
{
    immagine m = { l, h, calloc((size_t)l * (size_t)h, 4) };
    return m;
}

/* TGA non compressa a 24 o 32 bit, come tutte quelle dei menu */
static immagine leggi_tga(const char *nome)
{
    immagine m = { 0, 0, NULL };
    size_t lungo;
    uint8_t *b = leggi(nome, &lungo);
    if (!b) return m;
    int l = b[12] | b[13] << 8, h = b[14] | b[15] << 8, bit = b[16], n = bit / 8;
    size_t inizio = 18u + b[0];
    if (b[2] == 2 && (bit == 24 || bit == 32) && inizio + (size_t)l * (size_t)h * (size_t)n <= lungo) {
        m = nuova(l, h);
        for (int y = 0; y < h; y++) {
            const uint8_t *s = b + inizio + (size_t)((b[17] & 0x20) ? y : h - 1 - y) * (size_t)l * (size_t)n;
            uint8_t *d = m.p + (size_t)y * (size_t)l * 4;
            for (int x = 0; x < l; x++, s += n, d += 4) { d[0] = s[2]; d[1] = s[1]; d[2] = s[0]; d[3] = n == 4 ? s[3] : 255; }
        }
    }
    free(b);
    return m;
}

static const char *testo_del_gioco(const char *testi, const char *nome, const char *senno, char *out, size_t n)
{
    size_t ln = strlen(nome);
    for (const char *p = testi; p && (p = strstr(p, nome)); p += ln) {
        if ((p > testi && (isalnum((unsigned char)p[-1]) || p[-1] == '_')) || isalnum((unsigned char)p[ln]) || p[ln] == '_') continue;
        const char *a = p + ln;
        while (*a == ' ' || *a == '\t') a++;
        if (*a != '"') continue;
        const char *z = strchr(++a, '"');
        if (!z || (size_t)(z - a) >= n || z == a) break;
        memcpy(out, a, (size_t)(z - a)); out[z - a] = 0;
        return out;
    }
    return senno;
}

static void menu_originali(void)
{
    char vero[1200];
    if (!win_opz.scritture || percorso("INTEREXE\\XRACE.INT", vero, sizeof vero, 0)) return;
    if (!strncmp(vero, win_opz.scritture, strlen(win_opz.scritture))) remove(vero);
}

/* 0x42efe0 è il comando "CHINESE" dei menu (ECX = menu; accende un indicatore che nessuno dei due copioni
 * del gioco usa): la nostra barra "Settings" lo chiama, e qui apre il menu delle impostazioni del port,
 * lo stesso di Tab, al prossimo giro degli eventi. */

/* ---- il gioco (campionato.c) ---- */
uint32_t urp_variabile(const char *nome);       /* una variabile dei menu: valore a +0x4c, massimo a +0x54 */
void urp_azione(const char *testo);             /* esegue il testo di un'azione dei menu */
void campionato_apri(void);
void campionato_progressi(void);
void campionato_singola_inizio(void), campionato_singola_fine(int pista, int livello);
#define MENU 0x876718u                          /* oggetto dei menu: pagine aperte a +0x164, pila da +0x64 */

static int nostri = -1;                         /* 1: menu nostri; 0: quelli del gioco; -1: da decidere */
static char *testi;                             /* InterText.Txt: i testi del gioco */

static int leggi_var(const char *nome, int senno)
{
    uint32_t v = urp_variabile(nome);
    return v ? (int)M32(v + 0x4c) : senno;
}
static void scrivi_var(const char *nome, int valore)
{
    uint32_t v = urp_variabile(nome);
    if (v) M32(v + 0x4c) = (uint32_t)valore; else win_log("menu: la variabile %s non c'è", nome);
}

static const char *del_gioco(const char *nome, const char *senno)
{
    /* ogni testo si legge una volta e resta dov'è: chi lo chiede lo tiene per tutta una schermata */
    static struct { const char *nome, *testo; char t[80]; } visti[128];
    static int quanti;
    for (int k = 0; k < quanti; k++) if (visti[k].nome == nome || !strcmp(visti[k].nome, nome)) return visti[k].testo;
    if (quanti == 128) return senno;
    visti[quanti].nome = nome;
    visti[quanti].testo = testo_del_gioco(testi, nome, senno, visti[quanti].t, sizeof visti[0].t);
    return visti[quanti++].testo;
}

/* ---- le piste: NUMERO_CIRCUIT 0 = TRCK101, 1-16 = TRCK001-016, 17 = TRCK051 ---- */
#define PISTE 18
static struct { char nome[96], circuito[64]; immagine figura; int cercata, presente; } piste[PISTE];
static int numero_file(int n) { return n == 0 ? 101 : n == 17 ? 51 : n; }

/* Circuito e versione (nota 51). Le piste 1-16 sono 4 circuiti per 4 versioni, e la versione non cambia solo
 * il tempo: ogni file ha il suo tracciato (girato, specchiato). Nei menu si scelgono su due righe: il circuito
 * (0 Training Track, 1-4, 5 l'arena) e la versione (0-3), con i nomi del menu originale. */
#define CIRCUITI 6
static const char *const TRACCIATI[4] = { "Normal layout", "Reversed layout", "Mirrored + reversed", "Mirrored layout" };
static const char *const NESSUNA[1] = { "-" };
static const char *versioni_n[4];
static int pista_di(int c, int v) { return c <= 0 ? 0 : c >= 5 ? 17 : v * 4 + c; }
static int circuito_di(int n) { return n <= 0 ? 0 : n >= 17 ? 5 : (n - 1) % 4 + 1; }
static int versione_di(int n) { return n <= 0 || n >= 17 ? 0 : (n - 1) / 4; }
static void versioni_prepara(void)
{
    if (versioni_n[0]) return;
    versioni_n[0] = del_gioco("EasyText", "Day Race");
    versioni_n[1] = del_gioco("MediumText", "Night Race");
    versioni_n[2] = del_gioco("HardText", "Rainy Race");
    versioni_n[3] = del_gioco("ExtremeText", "Storm Race");
}

static void pista_leggi(int n)
{
    if (piste[n].cercata) return;
    piste[n].cercata = 1;
    char nome[64], vero[1200];
    snprintf(nome, sizeof nome, "TXT/TRCK%03d.TXT", numero_file(n));
    char *copione = (char *)leggi(nome, NULL), *riga = copione ? strstr(copione, "TRACKNAME:") : NULL;
    if (riga) {
        riga += 10;
        while (*riga == ' ' || *riga == '\t') riga++;
        size_t l = strcspn(riga, "\r\n");
        snprintf(piste[n].circuito, sizeof piste[n].circuito, "%.*s", (int)(l < 60 ? l : 60), riga);
    } else snprintf(piste[n].circuito, sizeof piste[n].circuito, "Track %d", n);
    free(copione);
    snprintf(piste[n].nome, sizeof piste[n].nome, "%s", piste[n].circuito);
    if (n >= 1 && n <= 16) {
        /* il nome del circuito è quello della versione di giorno senza l'ultima parola ("West Coast Easy");
           il nome della pista è circuito e versione ("West Coast - Night Race") */
        int c = circuito_di(n);
        if (n == c) {
            char *spazio = strrchr(piste[n].circuito, ' ');
            if (spazio && spazio > piste[n].circuito && !strchr(spazio + 1, ' ') && strlen(spazio + 1) <= 6) *spazio = 0;
        } else {
            pista_leggi(c);
            snprintf(piste[n].circuito, sizeof piste[n].circuito, "%s", piste[c].circuito);
        }
        versioni_prepara();
        snprintf(piste[n].nome, sizeof piste[n].nome, "%s - %s", piste[n].circuito, versioni_n[versione_di(n)]);
    }
    snprintf(nome, sizeof nome, "INTER/800-600/TRCK%03dC.TGA", numero_file(n));
    piste[n].figura = leggi_tga(nome);
    snprintf(nome, sizeof nome, "BNK\\TRCK%03d.BF", numero_file(n));
    FILE *f = percorso(nome, vero, sizeof vero, 0) ? NULL : fopen(vero, "rb");
    piste[n].presente = f != NULL;
    if (f) fclose(f);
}

/* ---- le auto: nomi nel copione dei menu (_TEXTITEM "CarName_n" "..."), figure in INTER/BMAPS/CARCOLn+1.TGA
 * (64x24), al posto delle quali, se si può, mostriamo le fotografie grandi di foto_auto.c ---- */
#define AUTO_MAX 16
static struct { char nome[40]; immagine figura; int cercata; } automobili[AUTO_MAX];

static void auto_leggi(int n)
{
    static char *copione;
    static int letto;
    if (automobili[n].cercata) return;
    automobili[n].cercata = 1;
    if (!letto) { letto = 1; copione = (char *)leggi("INTEREXE/XRACE.INT", NULL); }
    char chiave[40];
    snprintf(chiave, sizeof chiave, "\"CarName_%d\"", n);
    const char *p = copione ? strstr(copione, chiave) : NULL, *a = p ? strchr(p + strlen(chiave), '"') : NULL, *z = a ? strchr(a + 1, '"') : NULL;
    if (z && z - a - 1 < (int)sizeof automobili[n].nome && !memchr(a, '\n', (size_t)(z - a)))
        snprintf(automobili[n].nome, sizeof automobili[n].nome, "%.*s", (int)(z - a - 1), a + 1);
    else snprintf(automobili[n].nome, sizeof automobili[n].nome, "Car %d", n + 1);
    snprintf(chiave, sizeof chiave, "INTER/BMAPS/CARCOL%d.TGA", n + 1);
    automobili[n].figura = leggi_tga(chiave);
}

static int auto_attuale(void)
{
    int n = leggi_var("NUMERO_VOITURE", 0);
    return n >= 0 && n < AUTO_MAX ? n : 0;
}

int urp_foto_auto(int n, int *l, int *h, const uint8_t **rgba);       /* foto_auto.c (nota 58) */
static void auto_mostra(win_schermata *s, int n)
{
    auto_leggi(n);
    s->immagine.l = automobili[n].figura.l; s->immagine.h = automobili[n].figura.h; s->immagine.rgba = automobili[n].figura.p;
    urp_foto_auto(n, &s->immagine.l, &s->immagine.h, &s->immagine.rgba);     /* la figura grande, se c'è */
    s->immagine.serie++;
    s->sotto_immagine = automobili[n].nome;
}

static void auto_cambiata(win_schermata *s, int scelta) { if (scelta == 0) auto_mostra(s, s->scelte[0].scelto); }

/* ---- le regolazioni dell'auto ----------------------------------------------------------------------
 * Velocità, accelerazione, tenuta e corazza (0-100) di ogni auto stanno nella tabella a 0x855840 (16 byte per
 * auto), che il gioco ricalcola dai dati dell'auto. Si cambiano con i suoi comandi INCCAR.../DECCAR..., che
 * muovono di uno la variabile (CAR_SPEED...) e ribilanciano le altre, tranne quelle bloccate. Le variabili le riempie la pagina del gioco: qui le riempiamo noi dalla tabella prima di ogni comando. */
static const char *const REG_VAR[4] = { "CAR_SPEED", "CAR_ACCELERATE", "CAR_STICK", "CAR_SHIELD" };
static const char *const REG_SU[4] = { "INCCARSPEED", "INCCARACCELERATE", "INCCARSTICK", "INCCARSHIELD" };
static const char *const REG_GIU[4] = { "DECCARSPEED", "DECCARACCELERATE", "DECCARSTICK", "DECCARSHIELD" };
static int reg_ora[4];
static void reg_leggi(win_schermata *s)
{
    uint32_t t = 0x855840 + 16 * (uint32_t)leggi_var("NUMERO_VOITURE", 0);
    for (int k = 0; k < 4; k++) {
        int v = (int)M32(t + 4 * (uint32_t)k);
        reg_ora[k] = v < 0 ? 0 : v > 100 ? 100 : v;
        scrivi_var(REG_VAR[k], reg_ora[k]);
        if (s) s->scelte[k].scelto = reg_ora[k];
    }
}
/* I blocchi: come nella pagina del gioco se ne possono chiudere due su quattro (0x4389a0, l'oggetto "Lock"); stanno
 * in 0x526354 e 0x526358 (0-3 nell'ordine delle righe, -1 = nessuno) e li legge il ribilanciamento (0x4406a0). */
#define BLOCCO_1 0x526354u
#define BLOCCO_2 0x526358u
static void reg_blocchi(win_schermata *s)
{
    for (int k = 0; k < 4; k++) s->scelte[k].lucchetto = M32(BLOCCO_1) == (uint32_t)k || M32(BLOCCO_2) == (uint32_t)k ? 2 : 1;
}
static void reg_conferma(win_schermata *s, int scelta)
{
    if (scelta < 0 || scelta > 3) return;
    uint32_t k = (uint32_t)scelta;
    if (M32(BLOCCO_1) == k) M32(BLOCCO_1) = 0xffffffffu;
    else if (M32(BLOCCO_2) == k) M32(BLOCCO_2) = 0xffffffffu;
    else if (M32(BLOCCO_1) == 0xffffffffu) M32(BLOCCO_1) = k;
    else if (M32(BLOCCO_2) == 0xffffffffu) M32(BLOCCO_2) = k;      /* con due già chiusi non se ne chiude un terzo */
    reg_blocchi(s);
}
static void reg_cambiata(win_schermata *s, int scelta)
{
    if (scelta < 0 || scelta > 3) return;
    int verso = s->scelte[scelta].scelto > reg_ora[scelta] ? 1 : -1;
    for (int passo = 0; passo < 5; passo++) {   /* cinque punti alla volta */
        int prima = reg_ora[scelta];
        reg_leggi(NULL);
        urp_azione(verso > 0 ? REG_SU[scelta] : REG_GIU[scelta]);
        reg_leggi(NULL);
        if (reg_ora[scelta] == prima) break;
    }
    reg_leggi(s);
}
static const char *const *numeri_0_100(void)
{
    static char numeri[101][4];
    static const char *nomi[101];
    if (!nomi[0]) for (int k = 0; k <= 100; k++) { snprintf(numeri[k], sizeof numeri[k], "%d", k); nomi[k] = numeri[k]; }
    return nomi;
}
static void regola_auto(void)
{
    const char *const *nomi = numeri_0_100();
    if (!urp_variabile("CAR_SPEED")) return;
    const char *righe[4] = { del_gioco("Speed_Text", "Speed"), del_gioco("Accel_Text", "Acceleration"), del_gioco("Adher_Text", "Grip"), del_gioco("Resist_Text", "Armor") };
    static const char AIUTO[] = "Left and right change the value: the unlocked ones make up for it, so the car keeps the same total. "
                                "Enter (A on the pad) locks or unlocks this one; two can be locked at most.";
    win_scelta scelte[4];
    for (int k = 0; k < 4; k++) scelte[k] = (win_scelta){ righe[k], AIUTO, nomi, 101, 0, .lucchetto = 1, .barra = 1 };
    for (int k = 0; k < 2; k++) if (M32(BLOCCO_1 + 4 * (uint32_t)k) > 3) M32(BLOCCO_1 + 4 * (uint32_t)k) = 0xffffffffu;
    int a = auto_attuale();
    const char *pulsanti[2] = { "Reset", "Back" };
    win_schermata s = { .titolo = "Tune This Car", .scelte = scelte, .n_scelte = 4, .pulsanti = pulsanti, .n_pulsanti = 2,
                        .cambiata = reg_cambiata, .conferma = reg_conferma, .indietro = 1, .fuoco = 0 };
    auto_mostra(&s, a);
    for (;;) {
        reg_leggi(&s);
        reg_blocchi(&s);
        if (win_schermata_mostra(&s) != 0) break;
        urp_azione("RESETCARS");                /* i valori di fabbrica di quest'auto */
    }
    win_log("menu: auto %d regolata: %d %d %d %d", a, reg_ora[0], reg_ora[1], reg_ora[2], reg_ora[3]);
}

/* ---- i comandi -------------------------------------------------------------------------------------
 * La tabella dei tasti è nell'oggetto CONTROLS della pagina del gioco (creato da 0x439800 quando legge il
 * copione, puntato da +0x168 del menu): tre colonne da 12 codici (joystick a +0xc, tastiera a +0x3c, custom a
 * +0x6c), nell'ordine delle righe qui sotto. I codici sono quelli di Windows (VK_); 0x441530 ne dà il nome.
 * RUNGAME (0x43e430) li porta nel gioco con 0x433270 prima di ogni gara. */
enum { TASTI = 12 };
static const char *const TASTO_TESTO[TASTI] = { "Com_Accelerer_Text", "Com_Freiner_Text", "Com_Tourneg_Text", "Com_Tourned_Text", "Com_Freinm_Text",
    "Com_Vitesses_Text", "Com_Vitessei_Text", "Com_Vue_Text", "Com_Radar_Text", "Com_Phare_Text", "Com_Pause_Text", "Com_Compteurs_Text" };
static const char *const TASTO_SENNO[TASTI] = { "Accelerate", "Brake", "Turn Left", "Turn Right", "Handbrake", "Gear Up", "Gear Down", "View",
    "Radar", "Headlights", "Pause", "Display Meters" };
static const char *tasto_azione(int k) { return del_gioco(TASTO_TESTO[k], TASTO_SENNO[k]); }
static uint32_t tasti_oggetto(void) { return M32(MENU) ? M32(M32(MENU) + 0x168) : 0; }
static const char *tasto_nome(uint32_t codice)
{
    static char nomi[4][40];
    static int quale;
    ECX = codice; ESP -= 4; f_441530();
    char *n = nomi[quale++ & 3];
    snprintf(n, 40, "%.39s", EAX ? S(EAX) : "?");
    return n;
}
static int tasto_valido(uint32_t vk)             /* i tasti a cui il gioco sa dare un nome */
{
    if ((vk >= '0' && vk <= '9') || (vk >= 'A' && vk <= 'Z')) return 1;
    for (uint32_t e = 0x526408; e < 0x5265e8; e += 8) if (M32(e) == vk) return 1;
    return 0;
}
static char com_righe[TASTI + 1][120];
static const char *com_tabella[TASTI + 1];
/* La colonna "Keyboard" è la custom del gioco (+0x6c, solo tasti); la colonna "Gamepad" è nostra (comandi.c):
 * in gara valgono tutte e due insieme. Le colonne joystick e tastiera del gioco non si usano più. */
int urp_pad_di(int k);
void urp_pad_imposta(int k, int e), urp_pad_predefiniti(void);
/* La colonna "Wheel" (nota 69): ingressi calibrati, in comandi.c. Nel browser per ora non c'è. */
win_manopola *urp_volante_di(int k);
void urp_volante_metti(win_manopola *tabella, int quanti, int k, const win_manopola *nuovo), urp_volante_salva(void), urp_volante_azzera(void);
#ifdef __EMSCRIPTEN__
#define COM_VOLANTE ""
#else
#define COM_VOLANTE "\tWheel"
#endif
static void com_riempi(win_schermata *s)
{
    uint32_t o = tasti_oggetto();
    snprintf(com_righe[0], sizeof com_righe[0], "\tKeyboard\tGamepad" COM_VOLANTE);
    for (int k = 0; k < TASTI; k++) {
        char v[24] = "";
#ifndef __EMSCRIPTEN__
        v[0] = '\t'; win_manopola_nome(urp_volante_di(k), v + 1, sizeof v - 1);
#endif
        snprintf(com_righe[k + 1], sizeof com_righe[0], "%s\t%s\t%s%s", tasto_azione(k),
                 o ? tasto_nome(M32(o + 0x6c + 4 * (uint32_t)k)) : "", win_pad_elemento_nome(urp_pad_di(k)), v);
    }
    for (int k = 0; k <= TASTI; k++) com_tabella[k] = com_righe[k];
    s->tabella = com_tabella; s->n_tabella = TASTI + 1;
}
static void tasti_custom(void)
{
    uint32_t o = tasti_oggetto();
    if (!o) return;
    int fuoco = 0;
    for (;;) {
        static char righe[TASTI][80];
        const char *barre[TASTI];
        for (int k = 0; k < TASTI; k++) {
            snprintf(righe[k], sizeof righe[k], "%s: %s", tasto_azione(k), tasto_nome(M32(o + 0x6c + 4 * (uint32_t)k)));
            barre[k] = righe[k];
        }
        const char *pulsanti[2] = { "Defaults", "Back" };
        win_schermata s = { .titolo = "Customize Keyboard", .barre = barre, .n_barre = TASTI, .pulsanti = pulsanti, .n_pulsanti = 2,
                            .indietro = TASTI + 1, .fuoco = fuoco, .sotto = "Choose a command, then press its new key." };
        int r = win_schermata_mostra(&s);
        if (r == TASTI) {       /* la colonna della tastiera del gioco: Freccia su accelera (nel 1998 la "custom" partiva da Maiusc) */
            for (int k = 0; k < TASTI; k++) M32(o + 0x6c + 4 * (uint32_t)k) = M32(o + 0x3c + 4 * (uint32_t)k);
            win_log("menu: tasti custom di fabbrica");
            fuoco = TASTI;
            continue;
        }
        if (r < 0 || r >= TASTI) return;
        fuoco = r;
        char titolo[80], sotto[200];
        int vk = 0;
        snprintf(titolo, sizeof titolo, "%s", tasto_azione(r));
        snprintf(sotto, sizeof sotto, "Press the key for \"%s\" (now %s). Esc leaves it as it is.", tasto_azione(r), tasto_nome(M32(o + 0x6c + 4 * (uint32_t)r)));
        for (;;) {
            win_schermata t = { .titolo = titolo, .sotto = sotto, .tasto = &vk, .indietro = 1 };
            if (win_schermata_mostra(&t) != 0) { vk = 0; break; }
            if (tasto_valido((uint32_t)vk)) break;
            snprintf(sotto, sizeof sotto, "The game cannot use that key. Press another one for \"%s\", or Esc.", tasto_azione(r));
        }
        if (!vk) continue;
        uint32_t prima = M32(o + 0x6c + 4 * (uint32_t)r);
        for (int k = 0; k < TASTI; k++)         /* un tasto per un comando solo: chi lo aveva prende quello vecchio */
            if (k != r && M32(o + 0x6c + 4 * (uint32_t)k) == (uint32_t)vk) M32(o + 0x6c + 4 * (uint32_t)k) = prima;
        M32(o + 0x6c + 4 * (uint32_t)r) = (uint32_t)vk;
        scrivi_var("CONTROLES", 2);             /* come nel gioco: toccando un tasto si passa a "custom" */
        win_log("menu: tasto %d (%s) = 0x%x (%s)", r, TASTO_SENNO[r], vk, tasto_nome((uint32_t)vk));
    }
}
static void tasti_pad(void)
{
    int fuoco = 0;
    for (;;) {
        static char righe[TASTI][80];
        const char *barre[TASTI];
        for (int k = 0; k < TASTI; k++) {
            snprintf(righe[k], sizeof righe[k], "%s: %s", tasto_azione(k), win_pad_elemento_nome(urp_pad_di(k)));
            barre[k] = righe[k];
        }
        const char *pulsanti[2] = { "Defaults", "Back" };
        win_schermata s = { .titolo = "Customize Gamepad", .barre = barre, .n_barre = TASTI, .pulsanti = pulsanti, .n_pulsanti = 2,
                            .indietro = TASTI + 1, .fuoco = fuoco,
                            .sotto = "Choose a command, then press its new button, trigger or stick direction." };
        int r = win_schermata_mostra(&s);
        if (r == TASTI) { urp_pad_predefiniti(); win_log("menu: pad di fabbrica"); fuoco = TASTI; continue; }
        if (r < 0 || r >= TASTI) return;
        fuoco = r;
        char titolo[80], sotto[200];
        int e = -1;
        snprintf(titolo, sizeof titolo, "%s", tasto_azione(r));
        snprintf(sotto, sizeof sotto, "Press the button, trigger or stick direction for \"%s\" (now %s). Esc leaves it as it is.",
                 tasto_azione(r), win_pad_elemento_nome(urp_pad_di(r)));
        win_schermata t = { .titolo = titolo, .sotto = sotto, .pad = &e, .indietro = 1 };
        if (win_schermata_mostra(&t) != 0 || e < 0) continue;
        urp_pad_imposta(r, e);
        win_log("menu: pad, comando %d (%s) = %d (%s)", r, TASTO_SENNO[r], e, win_pad_elemento_nome(e));
    }
}
#ifndef __EMSCRIPTEN__
enum { V_GAS = 0, V_FRENO = 1, V_SINISTRA = 2, V_DESTRA = 3, V_SU = 5, V_GIU = 6 };   /* righe di TASTO_SENNO */
#define CORSA_STERZO 0.12                       /* su 2: con un volante da 900 gradi circa 55 per lato bastano */
#define CORSA_PEDALE 0.5
static char vol_righe[TASTI][80], vol_sotto[200];
static int vol_collegati(void)
{
    int n = 0;
    for (int k = 0; k < WIN_PAD_MAX; k++) n += win_pad[k].collegato;
    return n;
}
static void vol_scrivi(win_schermata *s)         /* le righe, con il valore dal vivo: si vede subito se la calibrazione è giusta */
{
    (void)s;
    for (int k = 0; k < TASTI; k++) {
        const win_manopola *i = urp_volante_di(k);
        char n[24];
        win_manopola_nome(i, n, sizeof n);
        if (i->tipo == WIN_INGRESSO_ASSE) snprintf(vol_righe[k], sizeof vol_righe[k], "%s: %s (%d%%)", tasto_azione(k), n, (int)(win_manopola_valore(i) * 100 + 0.5));
        else snprintf(vol_righe[k], sizeof vol_righe[k], "%s: %s%s", tasto_azione(k), n, win_manopola_valore(i) > 0 ? " (on)" : "");
    }
    snprintf(vol_sotto, sizeof vol_sotto, "%s", vol_collegati() ? "Calibrate first. The percentages move with the wheel and the pedals. Choose a command to change only that one."
                                                               : "No wheel found: connect it, then press Calibrate.");
}
/* Riposo e fondo con un poco di margine: a pedale lasciato 0 pieno, a fondo 1 pieno anche se il pedale balla. */
static void vol_margini(win_manopola *i, int sterzo)
{
    if (i->tipo != WIN_INGRESSO_ASSE) return;
    double corsa = i->a - i->da;
    i->da += corsa * (sterzo ? 0.01 : 0.04);
    i->a -= corsa * (sterzo ? 0.01 : 0.04);
}
static int vol_chiedi(const char *titolo, const char *sotto, int cosa, double corsa, win_manopola *i)
{
    win_schermata t = { .titolo = titolo, .sotto = sotto, .ingresso = i, .ingresso_cosa = cosa, .ingresso_corsa = corsa, .indietro = 1 };
    int r = win_schermata_mostra(&t);
    char n[120];
    win_manopola_scrivi(i, n, sizeof n);
    if (r == 0) win_log("menu: volante, \"%s\": %s", titolo, n);
    return r == 0 && i->tipo;
}
static int vol_stesso_asse(const win_manopola *a, const win_manopola *b) { return a->numero == b->numero && !strcmp(a->id, b->id); }
static int vol_verso(const win_manopola *i) { return i->a > i->da; }
static void vol_calibra(void)
{
    win_manopola sin = { 0 }, des = { 0 }, gas = { 0 }, freno = { 0 }, marcia[2] = { { 0 } };
    static const char ANCORA_DESTRA[] = "That was not the other side of the same wheel. Turn it to the RIGHT, then let it come back to the centre. Esc stops.";
    if (!vol_chiedi("Calibrate: Left (1/6)", "Turn the wheel to the LEFT as far as you want to turn it in a race, then back to the centre. Esc stops.",
                    WIN_CERCA_ASSI, CORSA_STERZO, &sin)) return;
    const char *testo = "Now turn the wheel to the RIGHT, just as far, then back to the centre. Esc stops.";
    do {
        if (!vol_chiedi("Calibrate: Right (2/6)", testo, WIN_CERCA_ASSI, CORSA_STERZO, &des)) return;
        testo = ANCORA_DESTRA;
    } while (!vol_stesso_asse(&sin, &des) || vol_verso(&sin) == vol_verso(&des));
    testo = "Press the ACCELERATOR all the way down, then let it go. Esc stops.";
    do {
        if (!vol_chiedi("Calibrate: Accelerator (3/6)", testo, WIN_CERCA_ASSI, CORSA_PEDALE, &gas)) return;
        testo = "That was the wheel. Press only the ACCELERATOR, all the way down, then let it go. Esc stops.";
    } while (vol_stesso_asse(&gas, &sin));
    testo = "Press the BRAKE all the way down, then let it go. Esc stops.";
    do {
        if (!vol_chiedi("Calibrate: Brake (4/6)", testo, WIN_CERCA_ASSI, CORSA_PEDALE, &freno)) return;
        testo = "That was the wheel or the accelerator. Press only the BRAKE, all the way down, then let it go. Esc stops.";
    } while (vol_stesso_asse(&freno, &sin) || (vol_stesso_asse(&freno, &gas) && vol_verso(&freno) == vol_verso(&gas)));
    vol_chiedi("Calibrate: Gear Up (5/6)", "Press the button or paddle to shift UP. Esc skips it.", WIN_CERCA_TASTI, 0, &marcia[0]);
    vol_chiedi("Calibrate: Gear Down (6/6)", "Press the button or paddle to shift DOWN. Esc skips it.", WIN_CERCA_TASTI, 0, &marcia[1]);
    sin.da = des.da = (sin.da + des.da) / 2;    /* il centro: un volante non torna sempre nello stesso punto */
    vol_margini(&sin, 1); vol_margini(&des, 1); vol_margini(&gas, 0); vol_margini(&freno, 0);
    win_manopola *v = urp_volante_di(0);
    urp_volante_metti(v, TASTI, V_SINISTRA, &sin);
    urp_volante_metti(v, TASTI, V_DESTRA, &des);
    urp_volante_metti(v, TASTI, V_GAS, &gas);
    urp_volante_metti(v, TASTI, V_FRENO, &freno);
    if (marcia[0].tipo) urp_volante_metti(v, TASTI, V_SU, &marcia[0]);
    if (marcia[1].tipo) urp_volante_metti(v, TASTI, V_GIU, &marcia[1]);
    urp_volante_salva();
}
static void vol_menu(void)
{
    static const char *const nomi[WIN_MENU_INGRESSI] = { "Up", "Down", "Left", "Right", "Select", "Back", "Settings" };
    win_manopola nuovi[WIN_MENU_INGRESSI] = { { 0 } };
    for (int k = 0; k < WIN_MENU_INGRESSI; k++) {
        char titolo[60], sotto[160];
        snprintf(titolo, sizeof titolo, "Menu Buttons: %s (%d/%d)", nomi[k], k + 1, WIN_MENU_INGRESSI);
        snprintf(sotto, sizeof sotto, k == 6 ? "Press the wheel button that opens Settings during a race (like Tab). Esc skips it."
                                             : "Press the wheel button for \"%s\" in the menus. Esc skips it.", nomi[k]);
        win_manopola i = { 0 };
        if (vol_chiedi(titolo, sotto, WIN_CERCA_TASTI, 0, &i)) urp_volante_metti(nuovi, WIN_MENU_INGRESSI, k, &i);
    }
    memcpy(win_menu_ingressi, nuovi, sizeof nuovi);     /* i saltati tornano a croce, pulsante 1 e pulsante 2 */
    urp_volante_salva();
}
static void tasti_volante(void)
{
    int fuoco = TASTI;                          /* da Calibrate */
    for (;;) {
        const char *barre[TASTI];
        for (int k = 0; k < TASTI; k++) barre[k] = vol_righe[k];
        const char *pulsanti[4] = { "Calibrate", "Menu Buttons", "Clear", "Back" };
        vol_scrivi(NULL);
        win_schermata s = { .titolo = "Customize Wheel", .barre = barre, .n_barre = TASTI, .pulsanti = pulsanti, .n_pulsanti = 4,
                            .indietro = TASTI + 3, .fuoco = fuoco, .sotto = vol_sotto, .ogni_giro = vol_scrivi };
        int r = win_schermata_mostra(&s);
        if (r < 0 || r >= TASTI + 3) return;
        fuoco = r;
        if (r == TASTI) { vol_calibra(); continue; }
        if (r == TASTI + 1) { vol_menu(); continue; }
        if (r == TASTI + 2) { urp_volante_azzera(); win_log("menu: volante azzerato"); continue; }
        int sterzo = r == V_SINISTRA || r == V_DESTRA;
        char sotto[200];
        snprintf(sotto, sizeof sotto, "Press the wheel button for \"%s\", or push a pedal or lever all the way and let it go. Esc leaves it as it is.", tasto_azione(r));
        win_manopola i = { 0 };
        if (!vol_chiedi(tasto_azione(r), sotto, WIN_CERCA_TASTI | WIN_CERCA_ASSI, sterzo ? CORSA_STERZO : CORSA_PEDALE, &i)) continue;
        vol_margini(&i, sterzo);
        urp_volante_metti(urp_volante_di(0), TASTI, r, &i);
        urp_volante_salva();
    }
}
#endif

static void comandi(void)
{
    uint32_t vc = urp_variabile("CONTROLES"), vs = urp_variabile("CONTROLSENSITIVE");
    if (!vc || !vs) return;
    for (;;) {
        int massimo = (int)M32(vs + 0x54), sens = (int)M32(vs + 0x4c);
        if (massimo < 1 || massimo > 100) massimo = 100;
        win_scelta scelte[1] = {
            { del_gioco("ControlLegend_Text", "Sensitivity"), "How quickly the sticks and triggers of the gamepad respond.", numeri_0_100(),
              massimo + 1, sens >= 0 && sens <= massimo ? sens : 0 },
        };
#ifdef __EMSCRIPTEN__
        const char *pulsanti[] = { "OK", "Keyboard", "Gamepad", "Back" };
#else
        const char *pulsanti[] = { "OK", "Keyboard", "Gamepad", "Wheel", "Back" };
#endif
        int np = (int)(sizeof pulsanti / sizeof pulsanti[0]);
        win_schermata s = { .titolo = del_gioco("Help_Config", "Customize Controls"), .scelte = scelte, .n_scelte = 1,
                            .pulsanti = pulsanti, .n_pulsanti = np, .indietro = np - 1, .fuoco = 0 };
        com_riempi(&s);
        int r = win_schermata_mostra(&s);
        if (r < 0 || r >= np - 1) return;
        M32(vc + 0x4c) = 2; M32(vs + 0x4c) = (uint32_t)scelte[0].scelto;   /* sempre la colonna custom: è la tastiera */
        win_log("menu: comandi, sensibilita' %d su %d", scelte[0].scelto, massimo);
        if (r == 0) return;
        if (r == 1) tasti_custom();
        else if (r == 2) tasti_pad();
#ifndef __EMSCRIPTEN__
        else tasti_volante();
#endif
    }
}

/* "Customize Controls" sta nel menu delle impostazioni (gruppo Controls, win_aggiungi_azione in gioco.c), così
 * si apre anche in gara. Lì siamo dentro una chiamata del gioco a Windows: i registri si rimettono com'erano.
 * Alla fine 0x433270 (quella che RUNGAME chiama prima di una gara) porta comandi e tasti nei parametri del gioco,
 * e 0x43c490 da lì nella tabella dei tasti della gara: valgono subito. */
void urp_comandi(void)
{
    if (nostri <= 0 || !M32(MENU)) return;
    uint32_t r[8] = { EAX, EBX, ECX, EDX, ESI, EDI, EBP, ESP };
    comandi();
    ECX = M32(MENU); ESP -= 4; f_433270();
    /* in gara i tasti stanno già nella tabella della gara (0x8d5800, 13 parole): 0x43c490 (ECX = il blocco dei
       parametri, menu + 0x228) la riempie dalla colonna scelta, come alla partenza */
    ECX = M32(M32(MENU) + 0x228); ESP -= 4; f_43c490();
    EAX = r[0]; EBX = r[1]; ECX = r[2]; EDX = r[3]; ESI = r[4]; EDI = r[5]; EBP = r[6]; ESP = r[7];
}

/* La scelta dell'auto. Rende 1 se bisogna aprire le regolazioni dell'auto. */
static int scegli_auto(void)
{
    uint32_t v = urp_variabile("NUMERO_VOITURE");
    if (!v) return 0;
    int quante = (int)M32(v + 0x54) + 1;
    if (quante < 1 || quante > AUTO_MAX) quante = AUTO_MAX;
    static const char *nomi[AUTO_MAX];
    for (int n = 0; n < quante; n++) { auto_leggi(n); nomi[n] = automobili[n].nome; }
    win_scelta scelta = { "Car", "Tune This Car changes its speed, acceleration, grip and armor.", nomi, quante, auto_attuale() };
    if (scelta.scelto >= quante) scelta.scelto = 0;
    const char *pulsanti[3] = { "OK", "Tune This Car", "Back" };
    win_schermata s = { .titolo = del_gioco("Help_CarChoice", "Choose Car"), .scelte = &scelta, .n_scelte = 1,
                        .pulsanti = pulsanti, .n_pulsanti = 3, .cambiata = auto_cambiata, .indietro = 2, .fuoco = 0 };
    auto_mostra(&s, scelta.scelto);
    int r = win_schermata_mostra(&s);
    if (r != 0 && r != 1) return 0;
    scrivi_var("NUMERO_VOITURE", scelta.scelto);
    win_log("menu: auto %d (%s)", scelta.scelto, automobili[scelta.scelto].nome);
    return r == 1;
}

/* ---- la gara ---- */
static const char *const SI_NO[] = { "off", "on" };
static const char *const LIVELLI[] = { "easy", "normal", "hard" };      /* Difficulty 0, 1, 2 */
static const int GIRI[] = { 1, 2, 3, 4, 5, 6, 8, 10, 15, 20 };
#define N_GIRI ((int)(sizeof GIRI / sizeof GIRI[0]))

/* Per il campionato: nome e figura di una pista (NUMERO_CIRCUIT). */
const char *urp_pista(int n, int *l, int *h, const uint8_t **rgba)
{
    if (n < 0 || n >= PISTE || !archivio) { *l = *h = 0; *rgba = NULL; return ""; }
    pista_leggi(n);
    *l = piste[n].figura.l; *h = piste[n].figura.h; *rgba = piste[n].figura.p;
    return piste[n].nome;
}

/* Le due righe "Track" e "Race" di una schermata (scelte[0] e scelte[1]): quanti circuiti si possono scegliere
 * con `quante` piste, e la riga della versione, che fuori dai quattro circuiti ha un solo valore. */
static const char *circuiti_n[CIRCUITI];
static int versione_tenuta;                     /* la versione scelta, tenuta mentre si passa dalla Training Track */
static int circuiti_prepara(int quante)
{
    int n = quante <= 1 ? 1 : quante > 17 ? 6 : quante > 4 ? 5 : quante;
    for (int c = 0; c < n; c++) { int p = pista_di(c, 0); pista_leggi(p); circuiti_n[c] = piste[p].circuito; }
    versioni_prepara();
    return n;
}
static void due_righe(win_scelta *scelte, int quante, int pista)
{
    /* tutte le piste si leggono adesso: `cambiata` nel browser gira col gioco sospeso e lì non si possono leggere file */
    for (int k = 0; k < quante && k < PISTE; k++) pista_leggi(k);
    int n = circuiti_prepara(quante), c = circuito_di(pista);
    if (c >= n) c = 0, pista = 0;
    versione_tenuta = versione_di(pista);
    scelte[0] = (win_scelta){ "Track", NULL, circuiti_n, n, c };
    scelte[1] = (win_scelta){ "Race", "Each race of a track has its own weather and its own layout.", versioni_n, 4, versione_tenuta };
}
/* Dopo un cambio: sistema la riga della versione e rende la pista (NUMERO_CIRCUIT) scelta. */
static int due_righe_pista(win_scelta *scelte, int scelta)
{
    int c = scelte[0].scelto, libero = c >= 1 && c <= 4;
    if (scelta == 1 && libero) versione_tenuta = scelte[1].scelto;
    scelte[1].nomi = libero ? versioni_n : NESSUNA;
    scelte[1].n = libero ? 4 : 1;
    scelte[1].scelto = libero ? versione_tenuta : 0;
    return pista_di(c, versione_tenuta);
}

static int riga_orario = -1;                    /* la riga "Time Of Day" della schermata della gara, o -1 */
static int orario_tenuto;
static const char *const ORARI[] = { "default", "dawn", "day", "night" };
static void pista_cambiata(win_schermata *s, int scelta)
{
    if (scelta > 1 && scelta != riga_orario) return;
    int n = due_righe_pista(s->scelte, scelta);
    pista_leggi(n);
    s->immagine.l = piste[n].figura.l; s->immagine.h = piste[n].figura.h; s->immagine.rgba = piste[n].figura.p;
    s->immagine.serie++;
    s->sotto_immagine = n >= 1 && n <= 16 ? TRACCIATI[versione_di(n)] : NULL;
    s->sotto = piste[n].presente ? NULL : "The files of this track are missing: it cannot be raced.";
    if (riga_orario >= 0) {
        /* l'ora del giorno si sceglie solo sulla Training Track, come nel gioco: le altre piste hanno la loro */
        win_scelta *o = &s->scelte[riga_orario];
        if (scelta == riga_orario && n == 0) orario_tenuto = o->scelto;
        o->nomi = n == 0 ? ORARI : NESSUNA;
        o->n = n == 0 ? 4 : 1;
        o->scelto = n == 0 ? orario_tenuto : 0;
    }
}

/* La schermata della gara (contro il computer o da soli). Rende 1 se una gara è stata corsa. */
static int fantasma_parti(int pista);
static int gara(int contro)
{
    urp_azione("DETECTTRACK");                  /* come fa la pagina del gioco: l'elenco delle piste */
    uint32_t v = urp_variabile("NUMERO_CIRCUIT");
    if (!v) return 0;
    int quante = (int)M32(v + 0x54) + 1;
    if (quante < 1) quante = 1;
    if (quante > PISTE) quante = PISTE;
    static char giri_t[N_GIRI][8];
    static const char *giri_n[N_GIRI];
    for (int k = 0; k < N_GIRI; k++) { snprintf(giri_t[k], sizeof giri_t[k], "%d", GIRI[k]); giri_n[k] = giri_t[k]; }
    int giri = leggi_var("NOMBRE_DE_TOUR", 3), g = 2;
    for (int k = 0; k < N_GIRI; k++) if (GIRI[k] <= giri) g = k;
    /* il nome di chi guida: nel gioco è una variabile di testo (tipo 2 a +0x48, testo a +0x5c, 15 lettere) */
    static char nome[16];
    uint32_t vn = urp_variabile("PLAYERNAME"), tn = vn && M32(vn + 0x48) == 2 ? M32(vn + 0x5c) : 0;
    if (tn) snprintf(nome, sizeof nome, "%.15s", S(tn));
    static const int ORARIO[] = { 0, 3, 1, 2 };                 /* HORAIRE: 0 libero, VALEUR_AUBE 3, _JOUR 1, _NUIT 2 */
    static int orario_letto;
    if (!orario_letto) {                        /* la prima volta quello salvato dal gioco; poi quello scelto qui */
        orario_letto = 1;
        for (int k = 0; k < 4; k++) if (ORARIO[k] == leggi_var("HORAIRE", 0)) orario_tenuto = k;
    }
    enum { S_PISTA, S_VERSIONE, S_GIRI, S_CONTROLLI, S_LINEA, S_FANTASMA, S_AVVERSARI = S_FANTASMA, S_ORARIO };
    win_scelta scelte[8] = {
        [S_GIRI] = { del_gioco("Number_Of_Laps_Text", "Number Of Laps"), NULL, giri_n, N_GIRI, g },
        [S_CONTROLLI] = { del_gioco("Check_Point_Text", "Check Point"), "With check points you are eliminated if you do not reach the next one in time.", SI_NO, 2, leggi_var("IS_CHECK_POINT", 1) ? 1 : 0 },
        [S_LINEA] = { del_gioco("DotLineText", "Best Path"), "Shows the best line on the road.", SI_NO, 2, win_impostazione_si("linea") },
    };
    due_righe(scelte, quante, leggi_var("NUMERO_CIRCUIT", 0));
    int n_scelte = 5;
    riga_orario = -1;
    if (contro) {
        scelte[n_scelte++] = (win_scelta){ "Opponents", "How good the seven other drivers are.", LIVELLI, 3, leggi_var("DIFFICULTY", 1) };
        if (scelte[S_AVVERSARI].scelto < 0 || scelte[S_AVVERSARI].scelto > 2) scelte[S_AVVERSARI].scelto = 1;
    } else {
        scelte[n_scelte++] = (win_scelta){ del_gioco("GhostCB_Text", "Ghost"), "Race against the ghost of a lap: if this track has saved ghosts the game asks whether to load one.", SI_NO, 2, leggi_var("IS_FANTOME", 0) ? 1 : 0 };
        /* l'orario vale solo da soli e solo sulla Training Track (nota 51): pista_cambiata() riempie la riga */
        riga_orario = n_scelte;
        scelte[n_scelte++] = (win_scelta){ "Time Of Day", "Training Track only: its own light, or always dawn, day or night.", NESSUNA, 1, 0 };
    }
    int s_nome = -1;
    if (tn) { s_nome = n_scelte; scelte[n_scelte++] = (win_scelta){ "Driver", "Your name in the tables of the best drivers: type it here.", NULL, 0, 0, nome, 15 }; }
    const char *pulsanti[2] = { del_gioco("Help_LaunchGame", "Start The Race"), "Back" };
    win_schermata s = { .titolo = contro ? del_gioco("Help_Computer", "Play Vs CPU") : del_gioco("Help_Timer", "Solo Game"),
                        .scelte = scelte, .n_scelte = n_scelte, .pulsanti = pulsanti, .n_pulsanti = 2,
                        .cambiata = pista_cambiata, .indietro = 1, .fuoco = n_scelte };
    pista_cambiata(&s, 0);
    for (;;) {
        int r = win_schermata_mostra(&s);
        if (tn) {                               /* il nome resta anche se si torna indietro; come nel gioco, solo lettere e cifre */
            int k = 0;
            for (const char *c = nome; *c; c++) if (isalnum((unsigned char)*c)) nome[k++] = *c;
            nome[k] = 0;
            if (k) memcpy(S(tn), nome, (size_t)k + 1);
            else snprintf(nome, sizeof nome, "%.15s", S(tn));       /* senza nome il gioco non parte: resta quello di prima */
        }
        if (r != 0) { riga_orario = -1; return 0; }
        int n = pista_di(scelte[S_PISTA].scelto, scelte[S_VERSIONE].scelto);
        if (!piste[n].presente) continue;       /* la riga in basso dice perché */
        scrivi_var("NUMERO_CIRCUIT", n);
        scrivi_var("NOMBRE_DE_TOUR", GIRI[scelte[S_GIRI].scelto]);
        scrivi_var("IS_CHECK_POINT", scelte[S_CONTROLLI].scelto);
        /* la linea è anche una voce di Settings (gruppo Game), che vale pure in campionato e a gara iniziata */
        win_imposta("linea", scelte[S_LINEA].scelto ? "si" : "no");
        win_salva_impostazioni();
        scrivi_var("IS_DOTLINE", scelte[S_LINEA].scelto);
        win_log("menu: gara %s, pista %d (%s), %d giri, guida %s", contro ? "contro il computer" : "da soli", n, piste[n].nome,
                GIRI[scelte[S_GIRI].scelto], tn ? nome : "?");
        if (contro) {
            scrivi_var("DIFFICULTY", scelte[S_AVVERSARI].scelto);
            urp_azione("RUNADVERS");
            campionato_singola_inizio();                    /* per i progressi: si guarda chi vince */
            urp_azione("PUSHPAGE; RUNGAME OFFLINE");        /* ritorna a gara finita */
            campionato_singola_fine(n, scelte[S_AVVERSARI].scelto);
        } else {
            scrivi_var("IS_FANTOME", scelte[S_FANTASMA].scelto);
            int orario = n == 0 ? ORARIO[scelte[S_ORARIO].scelto] : 0;
            scrivi_var("HORAIRE", orario);
            win_log("menu: fantasma %d, orario %d", scelte[S_FANTASMA].scelto, orario);
            urp_azione("RUNCLOCK");
            if (!scelte[S_FANTASMA].scelto) urp_azione("PUSHPAGE; RUNGAME STANDALONE");
            else if (!fantasma_parti(n)) continue;      /* tornati indietro dalla scelta del fantasma */
        }
        riga_orario = -1;
        return 1;
    }
}

/* ---- il menu principale ---- */
enum { M_CONTRO, M_SOLI, M_CAMPIONATO, M_PROGRESSI, M_AUTO, M_RECORD, M_REPLAY, M_IMPOSTAZIONI, M_ESCI, M_QUANTE };

/* ---- i record: la tabella del gioco, letta dalla sua memoria -------------------------------------------
 * Quante piste a 0x55b794, una riga da 0xe3 per pista da 0x86eac0: nome della pista (0x20), poi per i tre tipi
 * di gara (0 da soli, 1 contro il computer, 2 in rete) quanti tempi (+0x20), dove stanno (+0x2c, righe da
 * 0x28) e il migliore di sempre (+0x38, 0x28 l'uno). Un tempo: nome (0x20), data (+0x20: anno 7 bit, mese 4,
 * giorno 5), millisecondi (+0x22), auto (+0x26), posizione (+0x27). */
static char rec_righe[12][140];
static const char *rec_tabella[12];
static void rec_riga(char *dove, size_t lungo, uint32_t r, int tipo)
{
    unsigned data = M16(r + 0x20), ms = M32(r + 0x22), a = M8(r + 0x26);
    char posto[8] = "";
    if (tipo && M8(r + 0x27)) snprintf(posto, sizeof posto, "%d", M8(r + 0x27));
    if (a < AUTO_MAX) auto_leggi((int)a);
    snprintf(dove, lungo, "%.31s\t%s\t%02u/%02u/%02u\t%u' %02u.%02u\"\t%s", S(r), a < AUTO_MAX ? automobili[a].nome : "?",
             data >> 7 & 15, data >> 11, data & 0x7f, ms / 60000, ms / 1000 % 60, ms / 10 % 100, posto);
}
static void rec_cambiata(win_schermata *s, int scelta)
{
    int pista = due_righe_pista(s->scelte, scelta), tipo = s->scelte[2].scelto, n = 0, quante = (int)M32(0x55b794);
    uint32_t e = 0;
    const char *nome = S(0x850100 + 0xa8 * (uint32_t)pista);    /* la tabella delle piste (0x442230): il nome con cui il gioco tiene i record */
    for (int i = 0; i < quante && i < 64; i++) if (!strcmp(S(0x86eac0 + 0xe3 * (uint32_t)i), nome)) e = 0x86eac0 + 0xe3 * (uint32_t)i;
    snprintf(rec_righe[n++], sizeof rec_righe[0], "Name\tCar\tDate\tTime\t%s", tipo ? "Rank" : "");
    int tempi = e ? (int)M32(e + 0x20 + 4 * (uint32_t)tipo) : 0;
    for (int k = 0; k < tempi && k < 8; k++) rec_riga(rec_righe[n++], sizeof rec_righe[0], M32(e + 0x2c + 4 * (uint32_t)tipo) + 0x28 * (uint32_t)k, tipo);
    if (!tempi) snprintf(rec_righe[n++], sizeof rec_righe[0], "no times yet");
    uint32_t migliore = e ? e + 0x38 + 0x28 * (uint32_t)tipo : 0;
    if (migliore && M8(migliore)) {
        rec_righe[n++][0] = 0;
        snprintf(rec_righe[n++], sizeof rec_righe[0], "%s", del_gioco("Best_Score_Ever_Text", "Best Score Ever"));
        rec_riga(rec_righe[n++], sizeof rec_righe[0], migliore, tipo);
    }
    for (int k = 0; k < n; k++) rec_tabella[k] = rec_righe[k];
    s->tabella = rec_tabella; s->n_tabella = n;
}
static void record(void)
{
    uint32_t v = urp_variabile("NUMERO_CIRCUIT");
    if (!v) return;
    int prima = leggi_var("NUMERO_CIRCUIT", 0);
    urp_azione("DETECTTRACK NET");              /* come la pagina del gioco: riempie la tabella delle piste */
    int quante = (int)M32(v + 0x54) + 1;
    if (quante < 1) quante = 1;
    if (quante > PISTE) quante = PISTE;
    win_log("menu: record di %d piste su %d (la prima: \"%s\")", (int)M32(0x55b794), quante, S(0x850100));
    static const char *const TIPI[] = { "Solo Game", "Play Vs CPU", "Multiplayer" };
    static int tipo = 1;
    win_scelta scelte[3];
    due_righe(scelte, quante, prima >= 0 && prima < quante ? prima : 0);
    scelte[2] = (win_scelta){ "Mode", NULL, TIPI, 3, tipo };
    const char *pulsanti[2] = { "Reset", "Back" };
    win_schermata s = { .titolo = "Best Drivers", .scelte = scelte, .n_scelte = 3, .pulsanti = pulsanti, .n_pulsanti = 2,
                        .cambiata = rec_cambiata, .indietro = 1, .fuoco = 0,
                        .righe_tabella = 12 };          /* intestazione, 8 tempi, spazio e il migliore: la pagina non cambia misura */
    for (;;) {
        rec_cambiata(&s, 0);
        int r = win_schermata_mostra(&s);
        tipo = scelte[2].scelto;
        if (r != 0) break;                      /* 0 Reset, 1 Back: le scelte non contano */
        const char *si_no[2] = { "No, keep them", "Yes, delete all the times" };       /* come nel gioco: tutti, di tutte le piste */
        win_schermata c = { .titolo = "Reset Best Drivers", .barre = si_no, .n_barre = 2, .indietro = 0,
                            .sotto = "This deletes the times of every track and every kind of race." };
        if (win_schermata_mostra(&c) == 1) { ECX = M32(MENU); ESP -= 4; f_432040(); win_log("menu: record cancellati"); }
    }
    scrivi_var("NUMERO_CIRCUIT", prima);
}

/* ---- replay e fantasmi: i file REPLAY/*.REP ------------------------------------------------------------
 * In testa: "2.7", da +6 la descrizione (data, ora e pista), a +0x106 il file della pista (TRCK101), a +0x114
 * il tipo (1 replay, 2 fantasma). Il gioco li carica per nome con 0x445e50 (ECX = "Replay>NOME.REP"). */
enum { REP_MAX = 9, REP_TUTTI = 64 };
static struct rep_file { char file[64], cosa[96]; time_t quando; } rep[REP_TUTTI];
static int rep_ordine(const void *a, const void *b)
{
    const struct rep_file *x = a, *y = b;
    return x->quando < y->quando ? 1 : x->quando > y->quando ? -1 : strcmp(x->file, y->file);
}
static int rep_elenco(int tipo, const char *pista)     /* i più recenti in cima; se ne vedono REP_MAX */
{
    char vera[1200], f[1400];
    int n = 0;
    if (percorso("REPLAY", vera, sizeof vera, 1)) return 0;     /* quelli scritti da chi gioca */
    DIR *d = opendir(vera);
    if (!d) { win_log("menu: nessuna cartella %s", vera); return 0; }
    for (struct dirent *v; n < REP_TUTTI && (v = readdir(d)) != NULL; ) {
        size_t l = strlen(v->d_name);
        uint8_t t[0x120];
        struct stat st;
        if (l < 5 || l >= sizeof rep[0].file || strcasecmp(v->d_name + l - 4, ".rep")) continue;
        snprintf(f, sizeof f, "%s/%s", vera, v->d_name);
        FILE *a = fopen(f, "rb");
        size_t letti = a ? fread(t, 1, sizeof t, a) : 0;
        if (a) fclose(a);
        if (letti != sizeof t || memcmp(t, "2.7", 4) || t[0x114] != tipo || stat(f, &st)) continue;
        t[0x105] = 0; t[0x10f] = 0;
        if (pista && strcasecmp((char *)t + 0x106, pista)) continue;
        snprintf(rep[n].file, sizeof rep[n].file, "%s", v->d_name);
        snprintf(rep[n].cosa, sizeof rep[n].cosa, "%.90s", (char *)t + 6);
        rep[n++].quando = st.st_mtime;
    }
    closedir(d);
    win_log("menu: %d file di tipo %d in %s", n, tipo, vera);
    qsort(rep, (size_t)n, sizeof *rep, rep_ordine);
    return n < REP_MAX ? n : REP_MAX;
}
static void rep_carica(const char *file)
{
    static uint32_t dove;
    if (!dove) dove = G(win_alloca(96, 1));
    snprintf(S(dove), 96, "Replay>%s", file);
    ECX = dove; ESP -= 4; f_445e50();
}
static void rep_cancella(const char *file)
{
    char nome[100], vera[1200];
    snprintf(nome, sizeof nome, "REPLAY\\%s", file);
    if (!percorso(nome, vera, sizeof vera, 1)) { remove(vera); win_log("menu: cancellato %s", vera); }
}
/* Sceglie un file dell'elenco: rende l'indice, -1 per tornare indietro, -2 per la prima barra (se c'è). */
static int rep_scegli(const char *titolo, const char *prima, int n, const char *sotto)
{
    const char *barre[REP_MAX + 1];
    int b = 0;
    if (prima) barre[b++] = prima;
    for (int k = 0; k < n; k++) barre[b++] = rep[k].cosa;
    const char *pulsanti[1] = { "Back" };
    win_schermata s = { .titolo = titolo, .barre = barre, .n_barre = b, .pulsanti = pulsanti, .n_pulsanti = 1, .indietro = b, .sotto = sotto };
    int r = win_schermata_mostra(&s);
    if (r < 0 || r >= b) return -1;
    return prima ? r - 1 == -1 ? -2 : r - 1 : r;
}
static int replay(void)                         /* rende 1 se ha fatto vedere un replay */
{
    for (;;) {
        int n = rep_elenco(1, NULL);
        if (!n) {
            const char *pulsanti[1] = { "Back" };
            win_schermata s = { .titolo = "Replays", .pulsanti = pulsanti, .n_pulsanti = 1, .indietro = 0,
                                .sotto = "No replays yet. At the end of a race, F3 saves its replay." };
            win_schermata_mostra(&s);
            return 0;
        }
        int k = rep_scegli("Replays", NULL, n, "At the end of a race, F3 saves its replay. The nine most recent are listed.");
        if (k < 0) return 0;
        const char *che[3] = { "Watch", "Delete", "Back" };
        win_schermata s = { .titolo = "Replay", .barre = che, .n_barre = 3, .indietro = 2, .sotto = rep[k].cosa };
        int r = win_schermata_mostra(&s);
        if (r == 1) { rep_cancella(rep[k].file); continue; }
        if (r != 0) continue;
        win_log("menu: replay %s", rep[k].file);
        /* l'orario scelto per le gare da soli varrebbe anche qui (una gara di giorno rivista di notte): si toglie.
         * Un replay di una gara da soli all'alba o di notte si rivede quindi con la luce della pista. */
        int orario = leggi_var("HORAIRE", 0);
        scrivi_var("HORAIRE", 0);
        rep_carica(rep[k].file);                /* come LAUNCHREPLAY (0x42dee0) */
        M32(0x5646ec) = 1; M32(0x5646f4) = 0; M32(0x5646f0) = 1;
        urp_azione("PUSHPAGE");
        urp_azione("RUNGAME REPLAY");
        M32(0x5646ec) = 0;
        ESP -= 4; f_4463a0();
        scrivi_var("HORAIRE", orario);
        return 1;
    }
}
/* La gara da soli col fantasma, come LAUNCHGHOST (0x42dfe0): con un fantasma salvato della pista o senza. */
static int fantasma_parti(int pista)
{
    char file[16];
    snprintf(file, sizeof file, "TRCK%03d", numero_file(pista));
    int n = rep_elenco(2, file), k = -2;
    if (n) {
        for (;;) {
            k = rep_scegli(del_gioco("GhostCB_Text", "Ghost"), "No ghost: just record mine", n, "Race against a saved ghost of this track, or without one.");
            if (k == -1) return 0;
            if (k < 0) break;
            const char *che[3] = { "Race against it", "Delete", "Back" };
            win_schermata s = { .titolo = del_gioco("GhostCB_Text", "Ghost"), .barre = che, .n_barre = 3, .indietro = 2, .sotto = rep[k].cosa };
            int r = win_schermata_mostra(&s);
            if (r == 0) break;
            if (r == 1) rep_cancella(rep[k].file);
            n = rep_elenco(2, file);
            if (!n) { k = -2; break; }
        }
    }
    win_log("menu: fantasma %s", k >= 0 ? rep[k].file : "nessuno");
    if (k >= 0) rep_carica(rep[k].file); else M32(0x8479a0) = 0;
    M32(0x5646f0) = 0;
    urp_azione("PUSHPAGE");
    M32(0x5646ec) = 1; M32(0x5646f4) = 1; M32(0x5646f8) = 0;       /* 0x42dfa0 */
    urp_azione("RUNGAME STANDALONE");
    M32(0x5646f4) = 0; M32(0x5646ec) = 0;
    return 1;
}

/* I dettagli grafici del gioco (la sua pagina "Display Options") sono voci del menu delle impostazioni, gruppo
 * Graphics: qui si scrivono nelle variabili del gioco, che le legge quando parte la gara. Le altre voci di quella
 * pagina non servono più: distanza e formato li decide il port, scheda e risoluzione non ci sono. */
static const struct { const char *voce, *variabile; } DETTAGLI[] = {
    { "ombre", "DETAIL_OMBRES" }, { "strisciate", "IS_SKIDS" }, { "fumo", "IS_SMOKE" }, { "scintille", "IS_SPARKS" },
    { "particelle", "IS_PARTICLES" }, { "riflessi", "IS_REFLEXION" }, { "linea", "IS_DOTLINE" },
};
static void dettagli_applica(void)
{
    if (nostri <= 0 || !M32(MENU)) return;
    for (unsigned k = 0; k < sizeof DETTAGLI / sizeof *DETTAGLI; k++) {
        const char *scelta = win_impostazione(DETTAGLI[k].voce);
        if (!scelta || !urp_variabile(DETTAGLI[k].variabile)) continue;
        int v = !strcmp(scelta, "si") ? 1 : !strcmp(scelta, "no") ? 0 : atoi(scelta);
        int prima = leggi_var(DETTAGLI[k].variabile, -1);
        if (prima != v) { win_log("menu: %s da %d a %d", DETTAGLI[k].variabile, prima, v); scrivi_var(DETTAGLI[k].variabile, v); }
    }
}

/* Le stesse voci a gara iniziata (nota 70). RUNGAME le passa al gioco una volta sola, come comandi della sua console
 * (0x43c080: "SMOKE 1", "SHADOW LOW"..., eseguiti da 0x4aef40, printf con gli argomenti sulla pila), e il gioco poi le
 * guarda a ogni immagine: basta ridargli i comandi. Tre però decidono anche che cosa si carica alla partenza
 * (0x44c4cc: particelle 0x537cd8, fumo 0x58e2c0, gomme 0x58e2c4) e che cosa si libera alla fine (0x44c72e): lì devono
 * risultare accese sempre, se no accenderle in gara userebbe immagini mai caricate. I due momenti stanno fra
 * 0x40ae80 e 0x408790 (carica) e fra 0x44a1d0 e 0x444760 (libera), funzioni chiamate solo da lì.
 * La linea migliore è caricata sempre (0x4072e0) e si disegna se 0x5097c0 non è 0; nei replay il gioco la spegne. */
int urp_partita(void);                          /* campionato.c: 1 gara, 2 replay */
static const uint32_t CARICATE[3] = { 0x537cd8u, 0x58e2c0u, 0x58e2c4u };
static uint32_t caricate_prima[3];
static int in_pista;                            /* 1 da caricamento finito a gara finita */
void f_4aef40(void);
static void console_del_gioco(uint32_t testo)
{
    x86_cpu prima = X;
    ESP -= 4; M32(ESP) = testo;
    ESP -= 4;                                   /* il posto del ritorno */
    f_4aef40();
    X = prima;
}
static int dettaglio_scelto(const char *voce, int senno)
{
    const char *v = win_impostazione(voce);
    return !v ? senno : !strcmp(v, "si") ? 1 : !strcmp(v, "no") ? 0 : atoi(v);
}
static void dettagli_al_gioco(void)
{
    static const uint32_t OMBRE[3] = { 0x525a08u, 0x525a14u, 0x525a20u };       /* SHADOW NONE, LOW, HIGH */
    static const struct { const char *voce; uint32_t no, si; } C[] = {
        { "scintille", 0x5259f0u, 0x5259fcu }, { "fumo", 0x5259e0u, 0x5259e8u }, { "strisciate", 0x5259d0u, 0x5259d8u },
        { "particelle", 0x5259c0u, 0x5259c8u }, { "riflessi", 0x5259a0u, 0x5259b0u },
    };
    int o = dettaglio_scelto("ombre", 2);
    console_del_gioco(OMBRE[o < 0 || o > 2 ? 2 : o]);
    for (unsigned k = 0; k < sizeof C / sizeof *C; k++) console_del_gioco(dettaglio_scelto(C[k].voce, 1) ? C[k].si : C[k].no);
    if (urp_partita() == 1) M32(0x5097c0u) = (uint32_t)dettaglio_scelto("linea", 0);
    win_log("menu: dettagli in gara: ombre %u, scintille %u, fumo %u, gomme %u, particelle %u, linea %u", M32(0x509ea4u), M32(0x58e2ccu),
            M32(0x58e2c0u), M32(0x58e2c4u), M32(0x537cd8u), M32(0x5097c0u));
}
void urp_dettagli_in_gara(void) { if (nostri > 0 && in_pista) dettagli_al_gioco(); }
static void caricate_tutte(void) { for (int k = 0; k < 3; k++) { caricate_prima[k] = M32(CARICATE[k]); M32(CARICATE[k]) = 1; } }
static void caricate_come_prima(void) { for (int k = 0; k < 3; k++) M32(CARICATE[k]) = caricate_prima[k]; }
void f_40ae80_originale(void);
void f_40ae80(void) { f_40ae80_originale(); caricate_tutte(); }
void f_408790_originale(void);
void f_408790(void)
{
    caricate_come_prima();
    f_408790_originale();
    in_pista = 1;
    urp_dettagli_in_gara();                     /* anche se le voci sono cambiate mentre caricava */
}
void f_44a1d0_originale(void);
void f_44a1d0(void) { in_pista = 0; f_44a1d0_originale(); caricate_tutte(); }
void f_444760_originale(void);
void f_444760(void) { caricate_come_prima(); f_444760_originale(); }

/* Un giro dei nostri menu: ritorna quando deve andare avanti il gioco (una sua pagina aperta, l'uscita). */
static void giro(void)
{
    static int fuoco;
    const char *barre[M_QUANTE] = {
        [M_CONTRO] = del_gioco("Help_Computer", "Play Vs CPU"), [M_SOLI] = del_gioco("Help_Timer", "Solo Game"),
        [M_CAMPIONATO] = "Championship", [M_PROGRESSI] = "Progress", [M_AUTO] = del_gioco("Help_CarChoice", "Choose Car"),
        [M_RECORD] = "Best Drivers", [M_REPLAY] = "Replays",
        [M_IMPOSTAZIONI] = "Settings", [M_ESCI] = "Quit" };
    for (;;) {
        dettagli_applica();
        win_schermata s = { .titolo = "Main Menu", .barre = barre, .n_barre = M_QUANTE, .indietro = -1, .fuoco = fuoco };
        auto_mostra(&s, auto_attuale());         /* a destra l'auto con cui si corre */
        int r = win_schermata_mostra(&s);
        fuoco = s.fuoco;
        switch (r) {
        case M_CONTRO: gara(1); break;
        case M_SOLI: gara(0); break;
        case M_CAMPIONATO: campionato_apri(); break;
        case M_PROGRESSI: campionato_progressi(); break;
        case M_AUTO:
            while (scegli_auto()) regola_auto();
            break;
        case M_RECORD: record(); break;
        case M_REPLAY: replay(); break;
        case M_IMPOSTAZIONI:
            win_menu_impostazioni();            /* fuori dalla gara: solo "Back" */
            win_salva_impostazioni(); win_strato_applica(); win_progetto_impostazioni_cambiate();
            break;
        case M_ESCI: urp_azione("QUIT"); return;
        default:                                /* la schermata non si può mostrare: restano i menu del gioco */
            win_log("menu: le schermate non si possono mostrare, restano i menu del gioco");
            nostri = 0;
            return;
        }
        if (M32(M32(MENU) + 0x164)) return;     /* una gara ha lasciato aperta una pagina del gioco: prima quella */
    }
}

/* Chiamata da 0x434b20 (campionato.c) a ogni giro dei menu del gioco, quando sono pronti e non siamo già
 * dentro una nostra schermata o una gara lanciata da noi. Rende 1 se ha mostrato i nostri menu. */
int (*urp_prova_giro)(void);        /* solo per le prove (port/mister/prova.c): al posto dei menu */
int urp_menu_giro(void)
{
    if (urp_prova_giro) return urp_prova_giro();
    if (nostri <= 0) return 0;
    if (M32(M32(MENU) + 0x164)) {               /* è aperta una pagina del gioco (auto, comandi, record...) */
        /* dopo una gara col fantasma il gioco torna alla sua pagina della pista (pagina attuale a +8, nome a +0xc):
         * qui non serve, si torna ai nostri menu */
        uint32_t pagina = M32(M32(MENU) + 8);
        if (pagina && !strncasecmp(S(pagina + 0xc), "choix_du_circuit", 16)) { win_log("menu: chiudo la pagina %s", S(pagina + 0xc)); urp_azione("RETURN"); }
        return 0;
    }
    giro();
    return 1;
}

void urp_menu_voci(void)
{
    win_aggiungi_voce("menu-gioco", "Game menus", "nuovi|originali", "new|as in 1998", "nuovi",
                      "New: the port's own menus, usable with keyboard, mouse and gamepad. As in 1998: the game's original menus, with the mouse. Takes effect at the next start.");
    static const char DOPO[] = " With the 1998 menus, use the game's own options.";
    static char aiuti[6][200];
    static const struct { const char *voce, *nome, *valori, *nomi, *aiuto; } V[6] = {
        { "ombre", "Shadows", "0|1|2", "off|low|high", "The shadows of the cars: none, only the nearest ones, or more." },
        { "strisciate", "Skid marks", "si|no", "on|off", "Tyre marks on the road." },
        { "fumo", "Smoke", "si|no", "on|off", "Smoke from the tyres." },
        { "scintille", "Sparks", "si|no", "on|off", "Sparks when the cars touch." },
        { "particelle", "Debris and rain", "si|no", "on|off", "Flying debris, and the rain on the wet tracks." },
        { "riflessi", "Reflections", "si|no", "on|off", "Light reflections on the cars." },
    };
    for (int k = 0; k < 6; k++) {
        snprintf(aiuti[k], sizeof aiuti[k], "%s%s", V[k].aiuto, DOPO);
        win_aggiungi_voce(V[k].voce, V[k].nome, V[k].valori, V[k].nomi, k ? "si" : "2", aiuti[k]);
        win_voce_gruppo(V[k].voce, "Graphics");
    }
    static char linea[200];
    snprintf(linea, sizeof linea, "Shows the best line on the road, in every kind of race (not in replays).%s", DOPO);
    win_aggiungi_voce("linea", "Best path", "no|si", "off|on", "no", linea);
}
extern win_tema urp_tema;                       /* gioco.c */
static void tema_con_i_dati(void)
{
    immagine sfondo = leggi_tga("INTER/800-600/MAINBACK.TGA"), car = leggi_tga("INTER/FONTES/INTEROR.TGA");
    if (sfondo.p) { urp_tema.sfondo.l = sfondo.l; urp_tema.sfondo.h = sfondo.h; urp_tema.sfondo.rgba = sfondo.p; }
    if (car.p && car.l >= 320 && car.h >= 33) {
        urp_tema.carattere.l = car.l; urp_tema.carattere.h = car.h; urp_tema.carattere.rgba = car.p;
        urp_tema.carattere.casella_l = 10; urp_tema.carattere.casella_h = 11; urp_tema.carattere.colonne = 32;
        static const float bianco[3] = { 1, 1, 1 }, valore[3] = { 1.0f, 1.0f, 0.55f }, titolo[3] = { 1.0f, 0.30f, 0.25f }, aiuto[3] = { 0.9f, 0.9f, 0.9f };
        memcpy(urp_tema.testo, bianco, sizeof bianco); memcpy(urp_tema.valore, valore, sizeof valore);
        memcpy(urp_tema.titolo, titolo, sizeof titolo); memcpy(urp_tema.aiuto, aiuto, sizeof aiuto);
    }
    if (sfondo.p) urp_tema.scritta_titolo = "Settings";      /* sta nella linguetta dello sfondo */
    win_log("menu delle impostazioni: sfondo %s, carattere %s", sfondo.p ? "del gioco" : "nostro", urp_tema.carattere.rgba ? "del gioco" : "nostro");
}


void urp_menu_inizio(void)
{
    const char *scelta = getenv("URP_MENU");
    if (!scelta) scelta = win_impostazione("menu-gioco");
    menu_originali();                           /* il copione ritoccato delle versioni prima (note 33-37) non serve più */
    if (!apri_archivio()) { win_log("menu: non riesco a leggere BIN/DATA.BIN, restano i menu del gioco"); nostri = 0; return; }
    if (!urp_tema.sfondo.rgba) tema_con_i_dati();
    testi = (char *)leggi("INTEREXE/InterText.Txt", NULL);
    nostri = !(scelta && !strcmp(scelta, "originali"));     /* anche nel browser (nota 49: schermate in HTML) */
    win_log("menu: %s", nostri ? "nostri" : "quelli del gioco");
}
