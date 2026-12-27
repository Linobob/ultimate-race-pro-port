/* gioco.c — quello che serve solo a Ultim@te Race Pro per il primo avvio nel Windows finto
 * (retro-tools, sistemi/windows/winfinto). Versione di riferimento: eseguibile del CD, 10 marzo 1998.
 */
#include "winfinto.h"
#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#endif

/* --- funzioni che il traduttore non rende, scritte a mano ------------------------------------- */

/* 0x4d4780: "il processore ha l'istruzione CPUID?" (prova a cambiare il bit ID dei flag con
 * pushfd/popfd). Il nostro processore finto ce l'ha: risponde 1 in AX. */
void f_4d4780(void)
{
    ECX = 0x202;            /* i flag letti all'inizio */
    EAX = 0x00200001;       /* differenza dei flag (bit ID) con AX = 1 */
    ESP += 4;
}

/* Dettaglio delle auto in gara. Il gioco semplifica le auto in tre livelli secondo la loro
 * grandezza sullo schermo, con soglie scritte nei dati dell'eseguibile: 400, 625 e 900 (al quadrato,
 * a 0x533588-0x5335b0), pensate per le macchine del 1998. Da vicino le auto avversarie cambiano
 * modello di continuo. Nessuna funzione le cambia durante il gioco (quelle che potrebbero, 0x47bea0
 * e 0x47bee0, non vengono chiamate): qui si portano a 1e8, il valore che il gioco usa per "sempre
 * dettaglio pieno", a meno che la variabile d'ambiente URP_LOD valga "originale"
 * (port/gioca.sh --lod-originale). */
#include <stdlib.h>
#include <string.h>
static double soglie_originali[6];
static int soglie_salvate;

static void dettaglio_auto(void)
{
    if (!soglie_salvate) {                             /* per poterle rimettere dal menu durante il gioco */
        for (uint32_t k = 0; k < 6; k++) soglie_originali[k] = MF64(0x533588u + k * 8);
        soglie_salvate = 1;
    }
    const char *scelta = getenv("URP_LOD");
    if (!scelta) scelta = win_impostazione("dettaglio-auto");
    if (scelta && !strcmp(scelta, "originale")) {
        for (uint32_t k = 0; k < 6; k++) MF64(0x533588u + k * 8) = soglie_originali[k];
        win_log("Dettaglio delle auto: come l'originale");
        return;
    }
    for (uint32_t livello = 1; livello <= 3; livello++) {
        MF64(0x533578u + livello * 16) = 1e8;          /* limite superiore del livello prima */
        MF64(0x533580u + livello * 16) = 1e8;          /* limite inferiore di questo livello */
    }
    win_log("Dettaglio delle auto: sempre pieno");
}

/* Schermi larghi. Il gioco ha un modo "cinemascope" (opzione panoramica, IS_CINEMASCOPE, variabile
 * 0x56cbf8): la vista 3D diventa una fascia alta 3/4 dello schermo (800x450 a 800x600, cioè 16:9),
 * con il cruscotto dentro, e alcuni disegni 2D (fiamme, riflessi del sole...) si schiacciano anche
 * loro di 3/4 (le costanti 0.75 a 0x504994 e 0x5049b8). La stessa larghezza, quindi lo stesso campo
 * visivo in orizzontale. Con una finestra più larga di 4:3 (--formato) qui il modo si accende
 * sempre, la fascia prende la forma della finestra e lo strato 3D mostra solo lei, a tutto schermo. */
static double fascia;                                  /* altezza della fascia / altezza dello schermo; 0 = come il gioco */
static int campo_originale;                            /* URP_CAMPO=originale: la fascia taglia, non allarga */

static void vista_di_nuovo(void);

static void formato_schermo(void)
{
    double f = win_formato_effettivo();
    if (f <= 4.0 / 3 + 0.01) {
        if (fascia) {                                  /* tornato a 4:3 dal menu */
            fascia = 0;
            MF32(0x504994u) = 0.75f;
            MF64(0x5049b8u) = 0.75;
            win_gl_ritaglio(0, 0, 0, 0);
        }
        win_log("Formato: 4:3, come il gioco");
        vista_di_nuovo();
        return;
    }
    fascia = 4.0 / 3 / f;
    const char *campo = getenv("URP_CAMPO");
    if (!campo) campo = win_impostazione("campo-visivo");
    campo_originale = campo && !strcmp(campo, "originale");
    MF32(0x504994u) = (float)fascia;
    MF64(0x5049b8u) = fascia;
    win_log("Formato: %.3f, fascia 3D alta %.3f dello schermo, campo visivo %s", f, fascia,
            campo_originale ? "come il gioco (tagliato in alto e in basso)" : "allargato ai lati");
    vista_di_nuovo();
}

/* Durante le fotografie delle auto (foto_auto.c) le viste sono immagini nostre, non lo schermo: niente fascia
 * né focale allargata, se no l'auto viene piccola e schiacciata su uno schermo largo. */
static int fascia_sospesa;
void urp_fascia_sospesa(int si) { fascia_sospesa = si; }

/* 0x4a0810: imposta la vista (ECX) su larghezza EDX e altezza [primo argomento sullo stack]. La chiamano la
 * preparazione della vista (una volta sola, all'avvio del gioco) e i tasti che rimpiccioliscono o allargano
 * l'immagine; alla fine calcola anche la focale (0x48ae30). Qui si ricordano vista e misure chieste, per
 * rifarla quando la forma cambia dal menu (vista_di_nuovo): se no la parte 3D restava quella dell'avvio. */
static uint32_t vista_schermo, vista_largo, vista_alto;
void f_4a0810_originale(void);
void f_4a0810(void)
{
    uint32_t vista = ECX;
    if (fascia_sospesa) {                              /* la vista intera, senza la fascia del gioco */
        uint32_t prima = M32(0x56cbf8u);
        M32(0x56cbf8u) = 0;
        f_4a0810_originale();
        M32(0x56cbf8u) = prima;
        return;
    }
    vista_schermo = vista; vista_largo = EDX; vista_alto = M32(ESP + 4);
    if (!fascia) {                                     /* 4:3: l'immagine intera, mai il modo panoramico del gioco */
        M32(0x56cbf8u) = 0;
        f_4a0810_originale();
        return;
    }
    int alto = (int)M32(ESP + 4);
    M32(ESP + 4) = (uint32_t)((int)(alto * fascia + 0.5) & ~1);
    M32(0x56cbf8u) = 0;                                /* la fascia la calcoliamo noi */
    f_4a0810_originale();
    M32(0x56cbf8u) = 1;                                /* per i disegni 2D schiacciati */
    int x = (int)M32(vista + 0x24), y = (int)M32(vista + 0x28), l = (int)M32(vista + 0x2c), h = (int)M32(vista + 0x30);
    if (l > 0 && h > 0) win_gl_ritaglio(x, y, l, h);
}

/* La forma è cambiata (menu): la vista dello schermo si rifà con le misure dell'ultima volta, e con lei
 * fascia, ritaglio e focale. Prima della preparazione della vista non c'è niente da rifare. */
static void vista_di_nuovo(void)
{
    if (!vista_schermo || !vista_largo || !vista_alto) return;
    uint32_t r[6] = { EAX, EBX, ECX, EDX, ESI, EDI }, ebp = EBP, esp = ESP;
    ECX = vista_schermo; EDX = vista_largo;
    ESP -= 4; M32(ESP) = vista_alto;
    ESP -= 4;                                          /* il posto del ritorno: la funzione fa ret 4 */
    f_4a0810();
    win_log("Formato: vista 3D rifatta (%ux%u chiesti, %dx%d usati)", vista_largo, vista_alto,
            (int)M32(vista_schermo + 0x2c), (int)M32(vista_schermo + 0x30));
    EAX = r[0]; EBX = r[1]; ECX = r[2]; EDX = r[3]; ESI = r[4]; EDI = r[5]; EBP = ebp; ESP = esp;
}

/* La minimappa sugli schermi larghi (nota 62). Con la fascia il gioco schiaccia in altezza ogni disegno 2D
 * (y * fascia) e la fascia si allarga a tutta la finestra: in proporzione, il cruscotto viene più largo
 * di 1/fascia (4/3 a 16:9). Per le scritte poco male, ma la mappa ruota con l'auto e si deformava a ogni
 * curva (larga quando la pista è di traverso, stretta quando è dritta). Qui la mappa (0x41b6b0, chiamata
 * da 0x41c180) e i punti delle auto (0x41a7d0, da 0x41c64c) si stringono in larghezza di "fascia" attorno
 * al centro della mappa di questa immagine: tornano proporzionati e ruotano rigidi come in 4:3.
 * Argomenti sullo stack (coordinate dello schermo da 640): mappa x1 y1 x2 y2 x3 y3 x4 y4; punto x y largo alto. */
static float minimappa_centro;
static int minimappa_qui(void) { return fascia && !fascia_sospesa && M32(0x56cbf8u); }

void f_41b6b0_originale(void);
void f_41b6b0(void)
{
    if (M32(ESP) == 0x41c185u && minimappa_qui()) {
        float c = 0;
        for (int k = 0; k < 4; k++) c += MF32(ESP + 4 + 8 * k);
        minimappa_centro = c / 4;
        for (int k = 0; k < 4; k++) {
            uint32_t a = ESP + 4 + 8 * k;
            MF32(a) = minimappa_centro + (MF32(a) - minimappa_centro) * (float)fascia;
        }
    }
    f_41b6b0_originale();
}

void f_41a7d0_originale(void);
void f_41a7d0(void)
{
    if (M32(ESP) == 0x41c651u && minimappa_qui()) {
        float x = MF32(ESP + 4), l = MF32(ESP + 12), mezzo = x + l / 2;
        mezzo = minimappa_centro + (mezzo - minimappa_centro) * (float)fascia;
        MF32(ESP + 12) = l * (float)fascia;
        MF32(ESP + 4) = mezzo - l * (float)fascia / 2;
    }
    f_41a7d0_originale();
}

/* 0x48ae30: la focale della vista (ECX) dal campo visivo EDX: larghezza * EDX / 640. Con la fascia,
 * la larghezza è sostituita da quella di una vista 4:3 alta come la fascia: l'angolo verticale resta
 * quello del 4:3 e la vista si allarga ai lati (salvo URP_CAMPO=originale: come il gioco, si taglia
 * in alto e in basso). Gli oggetti fuori dal 4:3 non spariscono: il gioco li scarta con la stessa focale. */
void f_48ae30_originale(void);
void f_48ae30(void)
{
    uint32_t vista = ECX, largo = M32(vista + 0x2c), alto = M32(vista + 0x30);
    int cambia = fascia && !fascia_sospesa && !campo_originale && alto > 0 && largo * 3 > alto * 4;
    if (cambia) M32(vista + 0x2c) = alto * 4 / 3;
    f_48ae30_originale();
    if (cambia) M32(vista + 0x2c) = largo;
}

/* Distanza di disegno (nota 18). Il gioco tiene in 0x5347a8 i metri chiesti (voce "Distance_Affichage"
 * del suo menu: 120, 160 o 200) e a ogni immagine la funzione 0x490f00 ne ricava i metri usati
 * (0x5347ac) e il piano lontano (0x78b464 = metri * 320), senza mai superare il punto dove la nebbia
 * copre il 97% (circa 1750 m con la nebbia normale). A 200 m la nebbia copre appena il 20%: la pista
 * si vede spuntare. Qui la voce "distanza" del nostro menu (o URP_DISTANZA, o gioca.sh --distanza)
 * sostituisce i metri chiesti; con "originale" decide il menu del gioco, come nel 1998.
 * La tabella dei poligoni della gara si crea alla partenza (0x48af30) con (metri + 150) * 10 posti: nasce
 * sempre grande (TABELLA_METRI), così in gara la distanza può scendere e salire subito. */
#define DISTANZA_MASSIMA 2000                          /* oltre il tetto della nebbia: decide lei */
static int distanza_scelta;                            /* metri; 0 = come il gioco */
static uint32_t distanza_del_gioco;                    /* metri chiesti dal menu del gioco, visti alla partenza della gara */

static void distanza_disegno(void)
{
    const char *scelta = getenv("URP_DISTANZA");
    if (!scelta) scelta = win_impostazione("distanza");
    int m = 0;
    if (scelta && !strcmp(scelta, "massima")) m = DISTANZA_MASSIMA;
    else if (scelta && strcmp(scelta, "originale")) m = atoi(scelta);
    if (m < 0 || (m > 0 && m < 120)) m = 120;
    if (m > DISTANZA_MASSIMA) m = DISTANZA_MASSIMA;
    win_log(m ? "Distanza di disegno: %d m" : "Distanza di disegno: come l'originale", m);
    distanza_scelta = m;
    if (!m && distanza_del_gioco) M32(0x5347a8u) = distanza_del_gioco;       /* tornati a "as in 1998" durante una gara */
}

/* 0x48af30: prepara la gara; crea la tabella dei poligoni secondo i metri in 0x5347ac. */
void f_48af30_originale(void);
/* La tabella però non basta contarla sui metri (nota 53): un terzo è dei poligoni trasparenti, e con tanti
 * alberi in vista (Dordogne, schermo largo) a 800 m, cioè 9.500 posti, quel terzo si riempiva: gli ultimi ad
 * arrivare, l'HUD e poi la carrozzeria, restavano fuori. La tabella nasce sempre per TABELLA_METRI (32.500
 * posti, sotto i 32.767), qualunque distanza si scelga, e in gara si può anche salire. */
#define TABELLA_METRI 3100
void f_48af30(void)
{
    uint32_t chiesti = M32(0x5347a8u), usati = M32(0x5347acu);
    distanza_del_gioco = chiesti;
    M32(0x5347a8u) = M32(0x5347acu) = TABELLA_METRI;
    f_48af30_originale();
    M32(0x5347a8u) = distanza_scelta ? (uint32_t)distanza_scelta : chiesti;
    M32(0x5347acu) = distanza_scelta ? (uint32_t)distanza_scelta : usati;
    uint32_t vista = M32(0x56b434u);
    win_log("Poligoni: tabella per %d facce e %d vertici (distanza %d m)", vista ? (int)M32(vista + 0x1c) : -1, vista ? (int)M32(vista + 0x20) : -1, distanza_scelta);
}

/* 0x490f00: a ogni immagine, i metri usati e il piano lontano. Il "dettaglio automatico" del gioco
 * (0x56b4f0) terrebbe i metri fra 150 e 300: con la nostra distanza resta spento per questo conto. */
void f_490f00_originale(void);
void f_490f00(void)
{
    if (!distanza_scelta) { f_490f00_originale(); return; }
    int m = distanza_scelta;
    uint32_t automatico = M32(0x56b4f0u);
    M32(0x5347a8u) = (uint32_t)m;
    M32(0x56b4f0u) = 0;
    f_490f00_originale();
    M32(0x56b4f0u) = automatico;
}

/* 0x48b290 (ECX = faccia): la chiave con cui il gioco ordina i trasparenti dal più lontano, cioè la z media dei vertici
 * (+0xc: vertici da 0x3c, z a +8, il prossimo a +0x38; +0x16 quanti; +0x10 la texture). Tutti i trasparenti scrivono la
 * profondità anche dove non si vedono (test alfa "sempre"), quindi l'ordine conta: un pezzo di sgommata è lungo, la sua
 * media può essere più vicina di un ciuffo d'erba, e allora il ciuffo si disegnava prima e i suoi angoli trasparenti
 * cancellavano la sgommata dietro (nota 70; era così anche nel 1998). Per quello che sta sdraiato sulla strada, le
 * sgommate (texture 0x54d610) e la linea migliore (0x5097c4), qui vale la z del vertice più lontano: se una parte sta
 * dietro a fumo, polvere o erba, si disegna prima di loro. */
void f_48b290_originale(void);
int urp_ordine_1998;                                    /* 1 (URP_ORDINE=originale, o dal debugger): come il gioco, per i confronti */
void f_48b290(void)
{
    static int letto;
    if (!letto) { const char *o = getenv("URP_ORDINE"); letto = 1; if (o && !strcmp(o, "originale")) urp_ordine_1998 = 1; }
    if (urp_ordine_1998) { f_48b290_originale(); return; }
    uint32_t faccia = ECX, texture = M16(faccia + 0x10);
    f_48b290_originale();
    if (texture != (M32(0x54d610u) & 0xffff) && texture != (M32(0x5097c4u) & 0xffff)) return;
    float somma = 0, lontano = 0;
    int n = 0;
    for (uint32_t v = M32(faccia + 0xc); v && n < 64; v = M32(v + 0x38), n++) {
        float z = MF32(v + 8);
        somma += z;
        if (!n || z > lontano) lontano = z;
    }
    if (n) M32(faccia) = (uint32_t)((int)M32(faccia) + (int)(lontano - somma / n + 0.5f));
}

/* 0x48c5b0 (ECX, EDX, un argomento sulla pila; `ret 4`): a ogni immagine fa l'elenco dei pezzi di pista in vista,
 * in una tabella locale di 256 righe da 0x18 byte (0x1800 byte in cima ai suoi 0x1840 di pila), senza contarle.
 * Con le distanze del gioco (200 m al massimo) non si riempie mai; con le nostre, in certi punti (South West, circa
 * a metà giro) sì, e le righe in più finivano sulla pila di chi l'aveva chiamata: registri messi da parte e indirizzi
 * di ritorno di 0x48ef00, del ciclo della gara e oltre (note 26, 45, 46, 47: il gioco si chiudeva in gara o all'uscita).
 * La tabella sta proprio in cima alla pila della funzione, quindi basta lasciarle spazio sopra: la chiamiamo con la
 * pila abbassata di PEZZI_IN_PIU righe. Il resto della funzione usa un puntatore alla fine, non un conto. */
#define PEZZI_IN_PIU 2048
void f_48c5b0_originale(void);
void f_48c5b0(void)
{
    static int massimo = 64;
    uint32_t pila = ESP, argomento = M32(ESP + 4), spazio = PEZZI_IN_PIU * 0x18u;
    ESP = pila - spazio;
    PUSH32(argomento);
    PUSH32(0x48c5b0u);                                  /* al posto dell'indirizzo di ritorno: la riga 256 comincia qui */
    uint32_t tabella = ESP - 0x1800u;                   /* dove la funzione metterà la riga 0 */
    int posti = 256 + PEZZI_IN_PIU, n = 0;
    for (int k = 0; k < posti; k++)                     /* +4 di ogni riga: il puntatore al pezzo, mai 0 */
        if (k != 256) M32(tabella + (uint32_t)k * 0x18u + 4) = 0;
    f_48c5b0_originale();
    while (n < posti && (n == 256 ? M32(tabella + 256 * 0x18u) != 0x48c5b0u : M32(tabella + (uint32_t)n * 0x18u + 4) != 0)) n++;
    if (n >= massimo + 16 || (n == posti && massimo < posti)) {
        massimo = n;
        win_log("Pista: %d pezzi in vista in una immagine (la tabella del gioco ne tiene 256; qui c'e' posto per %d)%s",
                n, posti, n == posti ? ": TROPPI" : "");
    }
    ESP = pila + 8;                                     /* come il suo ret 4 */
}

void campionato_voci(void), campionato_impostazioni(void), campionato_azioni(void);      /* campionato.c */
void urp_menu_voci(void), urp_menu_inizio(void), urp_dettagli_in_gara(void);                /* menu.c */

/* Le voci del gioco nel menu iniziale (gioca.sh lo apre con --menu); i valori stanno in
 * lavoro/scritture-gioco/impostazioni.txt. */
/* Il menu delle impostazioni con i colori dei menu nuovi del gioco (nota 35): fondo ruggine, barre verde
 * acqua, scelta rossa, scritte color pesca come il carattere del gioco. Quando i dati del gioco ci sono,
 * menu.c ci mette lo sfondo e il carattere veri (nota 36). */
win_tema urp_tema = {
    .fondo_alto = { 0.30f, 0.14f, 0.08f }, .fondo_basso = { 0.03f, 0.01f, 0.01f },
    .barra = { 0.17f, 0.33f, 0.31f }, .bordo = { 0.50f, 0.77f, 0.73f },
    .scelta = { 0.78f, 0.06f, 0.18f }, .bordo_scelta = { 1.0f, 0.88f, 0.29f },
    .pannello = { 0.08f, 0.04f, 0.03f }, .cornice = { 0.50f, 0.77f, 0.73f },
    .testo = { 1.0f, 0.84f, 0.66f }, .valore = { 1.0f, 0.70f, 0.28f },
    .titolo = { 0.88f, 0.15f, 0.11f }, .ombra = { 0, 0, 0 }, .aiuto = { 0.85f, 0.78f, 0.71f },
    .scacchi = 1,
};

void urp_comandi(void);                     /* menu.c */
void urp_comandi_menu(void);                /* comandi.c: "Quit Race" */
void urp_comandi_leggi(void);
/* L'etichetta della costruzione (nota 81): la scrive port/etichetta.sh, chiamata dagli script che costruiscono. */
#if defined(__has_include)
#if __has_include("costruzione_generata.h")
#include "costruzione_generata.h"
#endif
#endif
#ifndef URP_COSTRUZIONE
#define URP_COSTRUZIONE "development build"
#endif
static void costruzione_niente(void) { win_log("Costruzione: " URP_COSTRUZIONE); }

void win_progetto_impostazioni(void)
{
    urp_comandi_menu();
    /* la fascia degli schermi larghi: il gioco schiaccia lui cursore e pulsanti dentro la fascia, quindi per il
     * mouse la fascia sullo schermo vale tutto lo schermo del gioco (nota 66) */
    win_gl_ritaglio_mouse_intero(1);
    win_menu_titolo = "Ultim@te Race Pro";
    win_menu_pausa = "Paused: Tab or Esc to resume.";      /* qui tutte le voci valgono subito, anche in gara (nota 70) */
    win_menu_tema = &urp_tema;
    win_menu_iniziale = 0;      /* all'avvio solo l'importazione, se serve: le impostazioni si aprono dal menu principale o con Tab */
    /* I dati vengono dal CD di chi gioca (vedi note/14-importazione.md): l'eseguibile, da cui si
     * leggono le sezioni, deve essere proprio quello del CD per cui vale la traduzione. */
    win_importa = (win_importazione){
        .nome_dati = "ultimate-race-pro",
        .cartella = "ULTIM@TE RACE PRO",
        .eseguibile = "Ultim@te Race Pro.exe",
        .sha1 = "0066faa7d4dd1ec4b1d4b3cfb575b7e6565e5678",
        .versione = "the original CD release (executable of 10 March 1998)",
        .copia = { "BIN", "BNK", "DEC", "Bmps", "inter", "CSIPS.TBS" },
        .richiesti = { "BIN/data.bin", "BNK", "DEC", "inter/CURSORS", "CSIPS.TBS" },
    };
    win_voce_predefinita("formato", "auto");
    win_togli_valore("formato", "gioco");          /* "as the game" è come 4:3 (il gioco è a 800x600) */
    win_voce_predefinita("antialias", "4");
    win_voce_predefinita("anisotropico", "8");
    win_voce_predefinita("mipmap", "si");
    win_voce_predefinita("filtro-2d", "nitido");
    win_voce_predefinita("gamma", "1.3");          /* la gamma delle schede 3dfx: il gioco non la imposta mai (nota 22) */
    win_togli_voce("pad-acceleratore");            /* acceleratore e freno del pad si scelgono fra i comandi (nota 63) */
    win_aggiungi_voce("campo-visivo", "Wide screen view", "largo|originale", "wider at the sides|cropped top and bottom",
                      "largo", "Wider: as much as 4:3 vertically, more at the sides. Cropped: like the game's own panoramic mode.");
    win_aggiungi_voce("dettaglio-auto", "Car detail", "pieno|originale", "always full|as in 1998", "pieno",
                      "As in 1998, the opponents' cars are simplified even up close and keep switching model.");
    win_aggiungi_voce("distanza", "Draw distance", "originale|400|800|massima", "as in 1998|400 m|800 m|maximum", "massima",
                      "As in 1998, the game's own option decides (120 to 200 m) and the track pops in. Maximum: up to where the fog hides everything.");
    win_aggiungi_voce("cd-volume", "Music volume", "0|20|40|60|80|100|120|150|200",
                      "off|20%|40%|60%|80%|100%|120%|150%|200%", "100", "Music of the races, of the menus and of the intro film.");
    win_aggiungi_voce("suono-volume", "Effects volume", "0|20|40|60|80|100|120|150|200",
                      "off|20%|40%|60%|80%|100%|120%|150%|200%", "100", "Engines, tyres, crashes, weather and the sounds of the menus.");
    win_aggiungi_voce("sterzo-pad", "Steering response", "lineare|morbido|molto-morbido", "linear|soft|very soft", "lineare",
                      "Steering with a gamepad stick. Soft: gentler near the centre, still full at the end. Not for keyboard, D-pad and wheel.");
    win_voce_gruppo("sterzo-pad", "Controls");
    win_aggiungi_voce("sterzo-velocita", "Steering speed", "immediata|rapida|media|lenta|molto-lenta", "instant|fast|medium|slow|very slow", "immediata",
                      "How fast the steering can grow when you push a gamepad stick all at once. Slower: the car slides less. Going back to the centre is always instant.");
    win_voce_gruppo("sterzo-velocita", "Controls");
    win_aggiungi_voce("guida-avversari", "Opponents' driving", "corretta|originale", "fixed|as in 1998", "corretta",
                      "As in 1998, the opponents often crash into the road dividers and toll gates of some tracks and stop there. Fixed: they go around them.");
#ifdef URP_MISTER
    /* Sul MiSTer (Pinedra GPU, port/mister): l'ARM regge il gioco com'era nel 1998, e una TV a 15 kHz mostra 640x480 */
    win_voce_predefinita("dettaglio-auto", "originale");
    win_voce_predefinita("distanza", "originale");
    win_aggiungi_voce("finestra", "Resolution", "640x480|800x600", NULL, "640x480",
                      "640x480 is what a 15 kHz TV on the analog output shows, and it is lighter. 800x600 is sharper on HDMI.");
    win_voce_gruppo("finestra", "Display");
#endif
    urp_menu_voci();
    campionato_voci();
    win_voce_gruppo("campo-visivo", "Graphics");
    win_voce_gruppo("dettaglio-auto", "Graphics");
    win_voce_gruppo("distanza", "Graphics");
    /* i comandi del gioco (tipo, sensibilità, tasti): una riga del gruppo Controls che apre la nostra schermata */
    win_aggiungi_azione("Game", "Build: " URP_COSTRUZIONE, "Which version this is: version, variant, state of the code, date. Tell it when you report a problem.", costruzione_niente);
    win_aggiungi_azione("Controls", "Customize Controls", "Keyboard, gamepad and wheel: the keys and buttons of the game, sensitivity, calibration.", urp_comandi);
    campionato_azioni();                        /* gruppo Game: Reset Progress */
}

/* La fisica a passo fisso (fisica.c, nota 25), sempre: quella del 1998, che cambia con gli fps, resta solo
 * per le prove (URP_FISICA=originale). */
void urp_sterzo_applica(void);                  /* comandi.c */
void urp_sterzo_velocita_applica(void);         /* comandi.c */
void urp_avversari_applica(void);               /* avversari.c */
void urp_fisica_scegli(int originale);
static void fisica(void)
{
    const char *scelta = getenv("URP_FISICA");  /* solo per le prove e i confronti: non c'è più una voce nel menu */
    urp_fisica_scegli(scelta && !strcmp(scelta, "originale"));
}

/* Il gioco cerca il file GLIDE2X.DLL prima di usare la Glide (la nostra, su OpenGL): basta un
 * file vuoto fra quelli che scrive. */
#include <stdio.h>
static void glide_presente(void)
{
    if (!win_opz.scritture) return;
    char p[1200];
    snprintf(p, sizeof p, "%s/GLIDE2X.DLL", win_opz.scritture);
    FILE *f = fopen(p, "ab");
    if (f) fclose(f);
}

/* Dopo il menu durante il gioco (Tab): tutto quello che si può cambiare in gara vale subito. */
void win_progetto_impostazioni_cambiate(void)
{
    dettaglio_auto();
    formato_schermo();
    distanza_disegno();
    fisica();
    urp_sterzo_applica();
    urp_sterzo_velocita_applica();
    urp_avversari_applica();
    campionato_impostazioni();
    urp_dettagli_in_gara();
}

void win_progetto_inizio(void)
{
    win_log("Ultim@te Race Pro, costruzione: " URP_COSTRUZIONE);        /* serve nei registri che arrivano da chi prova */
    urp_comandi_leggi();
    const char *forma = win_impostazione("formato");
    if (forma && !strcmp(forma, "gioco")) { win_imposta("formato", "4:3"); win_formato = 4.0 / 3; }   /* voce tolta */
    glide_presente();
    urp_menu_inizio();
    dettaglio_auto();
    formato_schermo();
    distanza_disegno();
    fisica();
    urp_sterzo_applica();
    urp_sterzo_velocita_applica();
    urp_avversari_applica();
    campionato_impostazioni();
}

/* 0x4c9190 (LS_LoadSound: ECX nome del WAV, EDX dove metterlo) carica ogni suono del gioco; rende la sua struttura,
 * con il buffer di DirectSound a +0x3c. La musica dei menu e il filmato iniziale sono WAV come gli altri: qui si
 * segnano come musica, così seguono "Music volume" e non "Effects volume" (nota 78). */
void f_4c9190_originale(void);
void f_4c9190(void)
{
    char nome[260];
    snprintf(nome, sizeof nome, "%s", ECX ? S(ECX) : "");
    f_4c9190_originale();
    for (char *p = nome; *p; p++) if (*p >= 'a' && *p <= 'z') *p -= 32;
    if (!EAX || !M32(EAX + 0x3c) || (!strstr(nome, "MENU1") && !strstr(nome, "INTRO"))) return;
    win_suono_musica(M32(EAX + 0x3c), 1);
    win_log("Suono: %s segue il volume della musica", nome);
}

/* Filmati (nota 67). Il filmato iniziale è il comando LAUNCHINTRO, 0x430540; i titoli di coda all'uscita sono
 * 0x42d180 (ECX = 1 i "WinCredits", 0 gli altri; legge InterExe>Credits>...). Tutte e due tornano a filmato finito o
 * saltato con Esc. Intanto Tab (e il tasto Guide del pad, e la ⚙ della pagina) non aprono il menu, e nel browser la
 * pagina tiene SKIP in vista (Module.onUrpFilmato). */
extern int urp_in_filmato;
static void filmato(int si)
{
    static int menu_prima;
    if (si) { menu_prima = win_menu_in_gioco; win_menu_in_gioco = 0; }
    else win_menu_in_gioco = menu_prima;
    urp_in_filmato = si;                    /* comandi.c: A o Start del pad lo saltano */
    win_log("Filmato %s", si ? "iniziato: niente menu con Tab" : "finito");
#ifdef __EMSCRIPTEN__
    EM_ASM({ if (Module.onUrpFilmato) Module.onUrpFilmato($0); }, si);
#endif
}
void f_430540_originale(void);
void f_430540(void)
{
    filmato(1);
    f_430540_originale();
    filmato(0);
}
void f_42d180_originale(void);
void f_42d180(void)
{
    filmato(1);
    f_42d180_originale();
    filmato(0);
}
