/* winfinto_impostazioni.c — impostazioni del Windows finto e voci del menu iniziale.
 *
 * Le impostazioni sono coppie chiave = valore, tenute in un file di testo (--impostazioni FILE).
 * Una chiave che è anche un'opzione dello strato ("formato", "fps-max", "sincronia"...) vale come
 * l'opzione; le altre sono del progetto, che le legge con win_impostazione(). Chi vince:
 * la riga di comando, poi il file, poi il valore predefinito della voce.
 * Le voci (win_voce) sono quello che il menu iniziale mostra (winfinto_menu.c, con --menu):
 * lo strato registra le sue, il progetto aggiunge le sue in win_progetto_impostazioni().
 * (retro-tools, licenza MIT)
 */
#include <ctype.h>
#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include "winfinto.h"

#define MAX_COPPIE 96
static struct { char chiave[40], valore[200]; int dal_file; } coppie[MAX_COPPIE];
static int n_coppie;
static const char *file_impostazioni;

win_voce win_voci[WIN_MAX_VOCI];
int win_n_voci;
const char *win_menu_titolo;

const char *win_impostazione(const char *chiave)
{
    for (int k = 0; k < n_coppie; k++) if (!strcmp(coppie[k].chiave, chiave)) return coppie[k].valore;
    return NULL;
}

void win_imposta(const char *chiave, const char *valore)
{
    int k = 0;
    while (k < n_coppie && strcmp(coppie[k].chiave, chiave)) k++;
    if (k == n_coppie) {
        if (n_coppie >= MAX_COPPIE) return;
        snprintf(coppie[k].chiave, sizeof coppie[k].chiave, "%s", chiave);
        n_coppie++;
    }
    snprintf(coppie[k].valore, sizeof coppie[k].valore, "%s", valore ? valore : "");
}

int win_impostazione_si(const char *chiave)
{
    const char *v = win_impostazione(chiave);
    return v && (!strcmp(v, "si") || !strcmp(v, "sì") || !strcmp(v, "1") || !strcmp(v, "yes") || !strcmp(v, "on"));
}

/* --- voci del menu ---------------------------------------------------------------------------- */
static int voce_di(const char *chiave)
{
    for (int k = 0; k < win_n_voci; k++) if (!strcmp(win_voci[k].chiave, chiave)) return k;
    return -1;
}

void win_aggiungi_voce(const char *chiave, const char *etichetta, const char *valori, const char *nomi,
                       const char *predefinito, const char *aiuto)
{
    int k = voce_di(chiave);
    if (k < 0) {
        if (win_n_voci >= WIN_MAX_VOCI) return;
        k = win_n_voci++;
        memset(&win_voci[k], 0, sizeof win_voci[k]);
    }
    win_voce *v = &win_voci[k];
    const char *gruppo = v->gruppo;                          /* una voce ridefinita resta nel suo gruppo */
    memset(v, 0, sizeof *v);
    v->gruppo = gruppo;
    v->chiave = chiave; v->etichetta = etichetta; v->aiuto = aiuto;
    /* "a|b|c": una copia spezzata */
    char *copia = strdup(valori), *nomi_copia = nomi ? strdup(nomi) : NULL;
    for (char *p = strtok(copia, "|"); p && v->n < WIN_MAX_VALORI; p = strtok(NULL, "|")) v->valori[v->n++] = p;
    int j = 0;
    if (nomi_copia) for (char *p = strtok(nomi_copia, "|"); p && j < v->n; p = strtok(NULL, "|")) v->nomi[j++] = p;
    for (; j < v->n; j++) v->nomi[j] = v->valori[j];
    v->predefinito = predefinito ? predefinito : v->valori[0];
}

void win_voce_predefinita(const char *chiave, const char *valore)
{
    int k = voce_di(chiave);
    if (k >= 0) win_voci[k].predefinito = strdup(valore);
}

void win_voce_gruppo(const char *chiave, const char *gruppo)
{
    int k = voce_di(chiave);
    if (k >= 0) win_voci[k].gruppo = gruppo;
}

win_azione win_azioni[WIN_MAX_AZIONI];
int win_n_azioni;
void win_aggiungi_azione(const char *gruppo, const char *etichetta, const char *aiuto, void (*funzione)(void))
{
    for (int k = 0; k < win_n_azioni; k++)
        if (!strcmp(win_azioni[k].etichetta, etichetta)) { win_azioni[k] = (win_azione){ gruppo, etichetta, aiuto, funzione }; return; }
    if (win_n_azioni < WIN_MAX_AZIONI) win_azioni[win_n_azioni++] = (win_azione){ gruppo, etichetta, aiuto, funzione };
}

const win_tema *win_menu_tema;
int win_menu_iniziale = 1;

void win_togli_voce(const char *chiave)
{
    int k = voce_di(chiave);
    if (k < 0) return;
    memmove(&win_voci[k], &win_voci[k + 1], sizeof win_voci[0] * (size_t)(win_n_voci - k - 1));
    win_n_voci--;
}

/* Toglie un valore dall'elenco di una voce (per un progetto a cui non serve). Se era quello predefinito, il
 * predefinito diventa il primo rimasto. Il file delle impostazioni si legge dopo win_progetto_impostazioni():
 * un valore tolto ma ancora salvato lì il progetto lo cambia più tardi (win_progetto_inizio), con win_imposta. */
void win_togli_valore(const char *chiave, const char *valore)
{
    int k = voce_di(chiave);
    if (k < 0) return;
    win_voce *v = &win_voci[k];
    for (int i = 0; i < v->n; i++) {
        if (strcmp(v->valori[i], valore)) continue;
        memmove(&v->valori[i], &v->valori[i + 1], sizeof v->valori[0] * (size_t)(v->n - i - 1));
        memmove(&v->nomi[i], &v->nomi[i + 1], sizeof v->nomi[0] * (size_t)(v->n - i - 1));
        v->n--;
        if (v->predefinito && !strcmp(v->predefinito, valore) && v->n) v->predefinito = v->valori[0];
        return;
    }
}

/* Quale valore della voce è quello attuale (indice), o -1 se è uno fuori elenco. */
int win_voce_scelta(const win_voce *v)
{
    const char *attuale = win_impostazione(v->chiave);
    if (!attuale) attuale = v->predefinito;
    for (int k = 0; k < v->n; k++) if (!strcmp(v->valori[k], attuale)) return k;
    return -1;
}

/* Le voci dello strato. Quelle che contano solo con SDL ci sono lo stesso: senza menu non si vedono. */
void win_voci_di_base(void)
{
    /* Il menu è in inglese; chiavi e valori nel file restano quelli delle opzioni. */
    win_aggiungi_voce("formato", "Screen shape", "gioco|auto|4:3|16:10|16:9|21:9|32:9",
                      "as the game|match monitor|4:3|16:10|16:9|21:9|32:9", "gioco",
                      "Shape of the window and of the full screen. \"Match monitor\" adapts by itself.");
#ifndef __EMSCRIPTEN__              /* nel browser schermo intero e sincronia li decide la pagina */
    win_aggiungi_voce("schermo-intero", "Full screen", "no|si", "off|on", "no",
                      "Start in full screen. While playing, Alt+Enter switches.");
    win_aggiungi_voce("sincronia", "Vertical sync", "no|si", "off|on", "no",
                      "Wait for the monitor at every frame: no tearing, frame rate up to the monitor refresh rate.");
#endif
    win_aggiungi_voce("fps-max", "Frame rate limit", "0|30|60|75|120|144|165|240",
                      "none|30|60|75|120|144|165|240", "0", "Highest number of frames per second in 3D.");
    win_aggiungi_voce("mostra-fps", "Frame rate counter", "no|si", "off|on", "no",
                      "Show the frames per second in the top left corner while in 3D.");
    win_aggiungi_voce("antialias", "Antialiasing", "0|2|4|8", "off|2x|4x|8x", "0",
                      "Smooth the edges of 3D objects. Higher values cost more to the graphics card.");
    win_aggiungi_voce("anisotropico", "Anisotropic filtering", "0|2|4|8|16", "off|2x|4x|8x|16x", "0",
                      "Sharper road and walls in the distance.");
    win_aggiungi_voce("mipmap", "Mipmaps", "no|si", "off|on", "no",
                      "Less shimmering of distant textures.");
    win_aggiungi_voce("gamma", "Gamma (3D)", "1.0|1.1|1.2|1.3|1.5|1.7|2.0",
                      "off|1.1|1.2|1.3 (3dfx cards)|1.5|1.7 (first Voodoo)|2.0", "1.0",
                      "Brightens the dark tones of the 3D picture, as the 3dfx cards did. Off shows the picture as the game draws it.");
    win_aggiungi_voce("filtro-2d", "2D scaling", "pixel|nitido|morbido", "blocky|sharp|smooth", "pixel",
                      "How menus and loading screens are enlarged: blocky pixels, sharp (even pixels with soft edges) or smooth.");
    win_aggiungi_voce("cd-volume", "CD music volume", "0|20|40|60|80|100|120|150|200",
                      "off|20%|40%|60%|80%|100%|120%|150%|200%", "100", "Volume of the CD audio tracks (if present).");
    win_aggiungi_voce("suono-volume", "Effects volume", "0|20|40|60|80|100|120|150|200",
                      "off|20%|40%|60%|80%|100%|120%|150%|200%", "100", "Volume of the game's sounds. The music has its own.");
    win_aggiungi_voce("niente-pad", "Gamepads and joysticks", "no|si", "used|ignored", "no",
                      "Whether the game sees the connected gamepads and joysticks.");
    win_aggiungi_voce("pad-zona-morta", "Stick dead zone", "0|5|10|15|20|25|30|40",
                      "0%|5%|10%|15%|20%|25%|30%|40%", "15",
                      "How far a stick can move before it counts. Raise it if the gamepad \"moves by itself\".");
    win_aggiungi_voce("pad-acceleratore", "Accelerate and brake", "grilletti|levetta", "triggers|stick", "grilletti",
                      "Gamepad: with the triggers (right accelerates, left brakes; stick up and down do nothing) or with the stick up and down.");
    static const char *const gruppi[][2] = {
        { "formato", "Display" }, { "schermo-intero", "Display" }, { "sincronia", "Display" }, { "fps-max", "Display" }, { "mostra-fps", "Display" },
        { "antialias", "Graphics" }, { "anisotropico", "Graphics" }, { "mipmap", "Graphics" }, { "gamma", "Graphics" }, { "filtro-2d", "Graphics" },
        { "cd-volume", "Sound" }, { "suono-volume", "Sound" }, { "niente-pad", "Controls" }, { "pad-zona-morta", "Controls" }, { "pad-acceleratore", "Controls" } };
    for (size_t k = 0; k < sizeof gruppi / sizeof gruppi[0]; k++) win_voce_gruppo(gruppi[k][0], gruppi[k][1]);
}

/* --- file ------------------------------------------------------------------------------------- */
static void pulisci(char *s)
{
    char *p = s;
    while (isspace((unsigned char)*p)) p++;
    memmove(s, p, strlen(p) + 1);
    size_t n = strlen(s);
    while (n && isspace((unsigned char)s[n - 1])) s[--n] = 0;
}

/* Legge il file: le coppie vanno nell'archivio; 0 se va (anche se il file non c'è ancora). */
int win_leggi_impostazioni(const char *percorso)
{
    char riga[300];
    file_impostazioni = percorso;
    FILE *f = fopen(percorso, "r");
    if (!f) return errno == ENOENT ? 0 : -1;
    while (fgets(riga, sizeof riga, f)) {
        char *uguale = strchr(riga, '=');
        if (riga[0] == '#' || !uguale) continue;
        *uguale = 0;
        char chiave[200], valore[300];
        snprintf(chiave, sizeof chiave, "%s", riga);
        snprintf(valore, sizeof valore, "%s", uguale + 1);
        pulisci(chiave); pulisci(valore);
        if (chiave[0]) {
            win_imposta(chiave, valore);
            for (int k = 0; k < n_coppie; k++) if (!strcmp(coppie[k].chiave, chiave)) coppie[k].dal_file = 1;
        }
    }
    fclose(f);
    return 0;
}

int win_salva_impostazioni(void)
{
    if (!file_impostazioni) return 0;
    FILE *f = fopen(file_impostazioni, "w");
    if (!f) { win_log("Impostazioni: non riesco a scrivere %s: %s", file_impostazioni, strerror(errno)); return -1; }
    fprintf(f, "# %s settings, written by the start menu. They can be edited by hand too:\n"
               "# one \"key = value\" line each; options given on the command line take precedence.\n",
            win_menu_titolo ? win_menu_titolo : win_nome_programma);
    for (int k = 0; k < win_n_voci; k++) {
        const char *v = win_impostazione(win_voci[k].chiave);
        fprintf(f, "%s = %s\n", win_voci[k].chiave, v ? v : win_voci[k].predefinito);
    }
    for (int k = 0; k < n_coppie; k++)          /* righe del file che non sono voci: restano */
        if (voce_di(coppie[k].chiave) < 0 && coppie[k].dal_file) fprintf(f, "%s = %s\n", coppie[k].chiave, coppie[k].valore);
    fclose(f);
    win_log("Impostazioni salvate in %s", file_impostazioni);
    return 0;
}

/* Ogni voce senza valore prende il suo predefinito; poi tutte le impostazioni che sono opzioni
 * dello strato si applicano. */
void win_applica_impostazioni(void)
{
    for (int k = 0; k < win_n_voci; k++)
        if (!win_impostazione(win_voci[k].chiave)) win_imposta(win_voci[k].chiave, win_voci[k].predefinito);
    for (int k = 0; k < n_coppie; k++) {
        int r = win_applica_opzione(coppie[k].chiave, coppie[k].valore, 1);
        if (r == 2) win_log("Impostazioni: valore non valido per %s: \"%s\"", coppie[k].chiave, coppie[k].valore);
    }
}

/* Senza SDL (winfinto_menu.c) il menu non c'è: si gioca subito. */
WIN_DEBOLE(win_menu) int win_menu(void) { win_log("Menu iniziale: serve lo strato SDL (costruisci --sdl)"); return 0; }
WIN_DEBOLE(win_strato_applica) void win_strato_applica(void) { }
WIN_DEBOLE(win_apri_menu) void win_apri_menu(void) { win_log("Menu durante il gioco: serve lo strato SDL (costruisci --sdl)"); }
WIN_DEBOLE(win_schermata_mostra) int win_schermata_mostra(win_schermata *s) { win_log("Schermata \"%s\": serve lo strato SDL", s->titolo); return -1; }
WIN_DEBOLE(win_pagina) int win_pagina(const char *titolo, const char *sotto, const char *const *righe, int n_righe,
                                      const char *const *pulsanti, int n_pulsanti)
{
    (void)sotto; (void)righe; (void)n_righe; (void)pulsanti; (void)n_pulsanti;
    win_log("Pagina \"%s\": serve lo strato SDL", titolo);
    return -1;
}
WIN_DEBOLE(win_progetto_impostazioni) void win_progetto_impostazioni(void) { }
WIN_DEBOLE(win_progetto_impostazioni_cambiate) void win_progetto_impostazioni_cambiate(void) { }
/* Nel browser il menu durante il gioco c'è solo se la pagina lo mostra in HTML (Module.webMenu):
 * senza, Tab arriva al programma. */
int win_menu_in_gioco = 1;
WIN_DEBOLE(win_pagina_attesa) int win_pagina_attesa(const char *titolo, const char *cosa, double frazione)
{
    fprintf(stderr, "\r%s: %s %d%%   ", titolo, cosa ? cosa : "", (int)(frazione * 100));
    if (frazione >= 1) fprintf(stderr, "\n");
    return 0;
}

WIN_DEBOLE(win_pagina_importa) int win_pagina_importa(const char *dati, int obbligatoria)
{
    (void)obbligatoria;
    fprintf(stderr, "Mancano i dati del programma in %s. Importali con: --importa CARTELLA_O_IMMAGINE_DEL_CD\n", dati);
    return 1;
}
