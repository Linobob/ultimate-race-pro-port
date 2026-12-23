/* rete.c — una rete sotto il ciclo della gara (note 26 e 45).
 *
 * Due volte il gioco si è fermato in gara nel ciclo 0x44cb10 con il registro ESI sporco: una delle funzioni che
 * il ciclo chiama a ogni immagine è tornata senza rimetterlo a posto, e non sappiamo ancora quale. Qui le
 * funzioni chiamate dal ciclo, e quelle chiamate dalla più grossa (0x48ef00, tutta l'immagine), passano per un
 * controllo: all'uscita EBX, ESI, EDI, EBP e la pila devono essere come all'entrata. Se non lo sono lo si scrive
 * nel registro (una riga "RETE:" per funzione, con il conto) e li si rimette, come avrebbe fatto la funzione
 * originale: la gara continua, e la riga dice dove guardare. Sono chiamate fatte una volta per immagine: non
 * costano niente. L'elenco è fatto da una macchina (le chiamate dirette dentro quelle funzioni).
 * Nota 46: il registro dell'utente dice che i registri tornano giusti e che è la pila a essere riscritta (il posto
 * dove 0x48ef00 mette da parte ESI, e più su quelli di chi l'ha chiamata). Quindi: la pila sopra 0x48ef00 si copia
 * prima dell'immagine e si rimette dopo, e quel posto di ESI va sotto guardia (x86_guardia di retro-tools: con
 * --controlla-registri lo si guarda a ogni chiamata e il registro dice la funzione che ci scrive).
 * Indirizzi: eseguibile del CD, 10 marzo 1998.
 */
#include <stdio.h>
#include <stdlib.h>
#include "winfinto.h"

/* La guardia (nota 46): la rete ha visto che 0x48ef00 torna con ESI sporco senza che nessuna delle funzioni che
 * chiama lasci un registro cambiato. Quindi qualcuno scrive nella pila sopra il posto dove 0x48ef00 tiene il suo
 * ESI (push ecx, push esi: 8 byte sotto l'entrata). Qui si guarda quel posto prima e dopo ogni funzione chiamata
 * da 0x48ef00: chi lo cambia finisce nel registro ("GUARDIA:"), con che cosa ci ha scritto. */
static uint32_t guardia, guardia_valore;
static int dentro_48ef00, guardia_pronta;
static unsigned guardia_righe;
static void guardia_controlla(uint32_t indirizzo, const char *quando)
{
    if (M32(guardia) == guardia_valore) return;
    if (guardia_righe++ < 40)
        win_log("GUARDIA: il posto di ESI di 0x48ef00 (%x) vale %x invece di %x %s 0x%x; intorno: %x %x [%x] %x %x %x",
                guardia, M32(guardia), guardia_valore, quando, indirizzo,
                M32(guardia - 8), M32(guardia - 4), M32(guardia), M32(guardia + 4), M32(guardia + 8), M32(guardia + 12));
    guardia_valore = M32(guardia);              /* così si vede anche chi lo cambia dopo */
}

#define SOPRA 64                                 /* parole da 4 byte: 0x100 byte, fin dentro 0x4a92c0 */
static void rete(void (*originale)(void), uint32_t indirizzo, int livello, int argomenti, unsigned *volte)
{
    uint32_t b = EBX, s = ESI, d = EDI, p = EBP, pila = ESP;
    int e_48ef00 = indirizzo == 0x48ef00u, guarda = livello == 3 && dentro_48ef00;
    if (e_48ef00) {                              /* dove finirà il suo push esi */
        dentro_48ef00 = 1; guardia = pila - 8; guardia_valore = s;
        x86_guardia = guardia; x86_guardia_valore = s;      /* con --controlla-registri: a ogni chiamata */
    }
    if (guarda && !guardia_pronta) { guardia_pronta = 1; guardia_valore = M32(guardia); }
    else if (guarda) guardia_controlla(indirizzo, "prima di");
    /* la pila sopra 0x48ef00 (i posti dei registri di chi l'ha chiamata, fino al ciclo della gara): nel registro
     * del 8 dicembre anche quelli erano rovinati, e il gioco si è chiuso uscendo dalla gara */
    static uint32_t sopra[SOPRA];
    static unsigned sopra_righe;
    if (e_48ef00) for (int k = 0; k < SOPRA; k++) sopra[k] = M32(pila + 4 * (uint32_t)k);
    originale();
    if (e_48ef00)
        for (int k = 0; k < SOPRA; k++) {
            uint32_t dove = pila + 4 * (uint32_t)k;
            if (M32(dove) == sopra[k]) continue;
            if (sopra_righe++ < 60)
                win_log("RETE: la pila sopra 0x48ef00 e' cambiata durante l'immagine: %x (+0x%x) %x->%x: rimessa a posto",
                        dove, 4 * k, sopra[k], M32(dove));
            M32(dove) = sopra[k];
        }
    /* per provare la guardia: URP_RETE_PROVA=2 scrive in quel posto una volta ogni 500 passaggi da 0x4a24b0 */
    static int prova_g = -1, passaggi_g;
    if (prova_g < 0) prova_g = getenv("URP_RETE_PROVA") && atoi(getenv("URP_RETE_PROVA")) == 2;
    if (prova_g && indirizzo == 0x4a24b0u && dentro_48ef00 && ++passaggi_g % 500 == 0) { M32(guardia) = 0x85e9; M32(guardia + 0x30) = 0x85e9; }
    if (guarda) guardia_controlla(indirizzo, "dentro");
    if (e_48ef00) { dentro_48ef00 = 0; guardia_pronta = 0; x86_guardia = 0; }
    /* per provare la rete: URP_RETE_PROVA=1 sporca ESI una volta ogni 500 passaggi da 0x4a3080 */
    static int prova = -1, passaggi;
    if (prova < 0) prova = getenv("URP_RETE_PROVA") && atoi(getenv("URP_RETE_PROVA")) == 1;
    if (prova && indirizzo == 0x4a3080u && ++passaggi % 500 == 0) ESI = 0x85f9;
    uint32_t attesa = pila + 4 + (uint32_t)(argomenti > 0 ? argomenti : 0);
    int pila_storta = argomenti >= 0 && ESP != attesa;
    if (b == EBX && s == ESI && d == EDI && p == EBP && !pila_storta) return;
    if ((*volte)++ < 5 || *volte % 1000 == 0)
        win_log("RETE: la funzione 0x%x (livello %d) e' tornata con EBX %x->%x ESI %x->%x EDI %x->%x EBP %x->%x pila %x (attesa %x), volta %u: rimessi a posto",
                indirizzo, livello, b, EBX, s, ESI, d, EDI, p, EBP, ESP, attesa, *volte);
    EBX = b; ESI = s; EDI = d; EBP = p;
    if (pila_storta) ESP = attesa;
}

/* livello 1: chiamate dal ciclo della gara; 2: dentro 0x44c920; 3: dentro 0x48ef00.
 * L'ultimo numero sono i byte che la funzione toglie dalla pila tornando (ret N); -1 = non si sa, e la pila
 * non si guarda. Le definizioni sono scritte per esteso (niente macro) perché il traduttore le cerca nel testo
 * per sapere di quali funzioni tenere l'originale. */
void f_44c810_originale(void);
void f_44c810(void)
{ static unsigned volte; rete(f_44c810_originale, 0x44c810u, 1, 0, &volte); }
void f_44c920_originale(void);
void f_44c920(void)
{ static unsigned volte; rete(f_44c920_originale, 0x44c920u, 1, 0, &volte); }
void f_44cac0_originale(void);
void f_44cac0(void)
{ static unsigned volte; rete(f_44cac0_originale, 0x44cac0u, 1, 0, &volte); }
void f_44ca60_originale(void);
void f_44ca60(void)
{ static unsigned volte; rete(f_44ca60_originale, 0x44ca60u, 1, 0, &volte); }
void f_4065a0_originale(void);
void f_4065a0(void)
{ static unsigned volte; rete(f_4065a0_originale, 0x4065a0u, 2, 12, &volte); }
void f_4a3080_originale(void);
void f_4a3080(void)
{ static unsigned volte; rete(f_4a3080_originale, 0x4a3080u, 2, 0, &volte); }
void f_48ef00_originale(void);
void f_48ef00(void)
{ static unsigned volte; rete(f_48ef00_originale, 0x48ef00u, 2, 0, &volte); }
void f_465ce0_originale(void);
void f_465ce0(void)
{ static unsigned volte; rete(f_465ce0_originale, 0x465ce0u, 2, 0, &volte); }
void f_465db0_originale(void);
void f_465db0(void)
{ static unsigned volte; rete(f_465db0_originale, 0x465db0u, 2, 0, &volte); }
void f_429110_originale(void);
void f_429110(void)
{ static unsigned volte; rete(f_429110_originale, 0x429110u, 2, 0, &volte); }
void f_4013c0_originale(void);
void f_4013c0(void)
{ static unsigned volte; rete(f_4013c0_originale, 0x4013c0u, 3, 0, &volte); }
void f_401be0_originale(void);
void f_401be0(void)
{ static unsigned volte; rete(f_401be0_originale, 0x401be0u, 3, 0, &volte); }
void f_402f10_originale(void);
void f_402f10(void)
{ static unsigned volte; rete(f_402f10_originale, 0x402f10u, 3, 0, &volte); }
void f_402fe0_originale(void);
void f_402fe0(void)
{ static unsigned volte; rete(f_402fe0_originale, 0x402fe0u, 3, 0, &volte); }
void f_403410_originale(void);
void f_403410(void)
{ static unsigned volte; rete(f_403410_originale, 0x403410u, 3, 0, &volte); }
void f_403610_originale(void);
void f_403610(void)
{ static unsigned volte; rete(f_403610_originale, 0x403610u, 3, 0, &volte); }
void f_404810_originale(void);
void f_404810(void)
{ static unsigned volte; rete(f_404810_originale, 0x404810u, 3, 0, &volte); }
void f_404f00_originale(void);
void f_404f00(void)
{ static unsigned volte; rete(f_404f00_originale, 0x404f00u, 3, 0, &volte); }
void f_406a10_originale(void);
void f_406a10(void)
{ static unsigned volte; rete(f_406a10_originale, 0x406a10u, 3, -1, &volte); }
void f_407280_originale(void);
void f_407280(void)
{ static unsigned volte; rete(f_407280_originale, 0x407280u, 3, 0, &volte); }
void f_407370_originale(void);
void f_407370(void)
{ static unsigned volte; rete(f_407370_originale, 0x407370u, 3, -1, &volte); }
void f_409be0_originale(void);
void f_409be0(void)
{ static unsigned volte; rete(f_409be0_originale, 0x409be0u, 3, -1, &volte); }
void f_40a7c0_originale(void);
void f_40a7c0(void)
{ static unsigned volte; rete(f_40a7c0_originale, 0x40a7c0u, 3, -1, &volte); }
void f_414f40_originale(void);
void f_414f40(void)
{ static unsigned volte; rete(f_414f40_originale, 0x414f40u, 3, 0, &volte); }
void f_414fa0_originale(void);
void f_414fa0(void)
{ static unsigned volte; rete(f_414fa0_originale, 0x414fa0u, 3, 0, &volte); }
void f_416c30_originale(void);
void f_416c30(void)
{ static unsigned volte; rete(f_416c30_originale, 0x416c30u, 3, 0, &volte); }
void f_417340_originale(void);
void f_417340(void)
{ static unsigned volte; rete(f_417340_originale, 0x417340u, 3, 0, &volte); }
void f_418370_originale(void);
void f_418370(void)
{ static unsigned volte; rete(f_418370_originale, 0x418370u, 3, 0, &volte); }
void f_4189e0_originale(void);
void f_4189e0(void)
{ static unsigned volte; rete(f_4189e0_originale, 0x4189e0u, 3, 0, &volte); }
void f_41bcf0_originale(void);
void f_41bcf0(void)
{ static unsigned volte; rete(f_41bcf0_originale, 0x41bcf0u, 3, 0, &volte); }
void f_41c850_originale(void);
void f_41c850(void)
{ static unsigned volte; rete(f_41c850_originale, 0x41c850u, 3, 0, &volte); }
void f_41dbb0_originale(void);
void f_41dbb0(void)
{ static unsigned volte; rete(f_41dbb0_originale, 0x41dbb0u, 3, -1, &volte); }
void f_41e010_originale(void);
void f_41e010(void)
{ static unsigned volte; rete(f_41e010_originale, 0x41e010u, 3, 0, &volte); }
void f_420650_originale(void);
void f_420650(void)
{ static unsigned volte; rete(f_420650_originale, 0x420650u, 3, -1, &volte); }
void f_420bf0_originale(void);
void f_420bf0(void)
{ static unsigned volte; rete(f_420bf0_originale, 0x420bf0u, 3, 0, &volte); }
void f_422d70_originale(void);
void f_422d70(void)
{ static unsigned volte; rete(f_422d70_originale, 0x422d70u, 3, 0, &volte); }
void f_423020_originale(void);
void f_423020(void)
{ static unsigned volte; rete(f_423020_originale, 0x423020u, 3, 0, &volte); }
void f_4233e0_originale(void);
void f_4233e0(void)
{ static unsigned volte; rete(f_4233e0_originale, 0x4233e0u, 3, 0, &volte); }
void f_423620_originale(void);
void f_423620(void)
{ static unsigned volte; rete(f_423620_originale, 0x423620u, 3, 0, &volte); }
void f_4250d0_originale(void);
void f_4250d0(void)
{ static unsigned volte; rete(f_4250d0_originale, 0x4250d0u, 3, 0, &volte); }
void f_4455e0_originale(void);
void f_4455e0(void)
{ static unsigned volte; rete(f_4455e0_originale, 0x4455e0u, 3, 0, &volte); }
void f_445600_originale(void);
void f_445600(void)
{ static unsigned volte; rete(f_445600_originale, 0x445600u, 3, 0, &volte); }
void f_445810_originale(void);
void f_445810(void)
{ static unsigned volte; rete(f_445810_originale, 0x445810u, 3, 0, &volte); }
void f_4458f0_originale(void);
void f_4458f0(void)
{ static unsigned volte; rete(f_4458f0_originale, 0x4458f0u, 3, 0, &volte); }
void f_449900_originale(void);
void f_449900(void)
{ static unsigned volte; rete(f_449900_originale, 0x449900u, 3, 0, &volte); }
void f_449ae0_originale(void);
void f_449ae0(void)
{ static unsigned volte; rete(f_449ae0_originale, 0x449ae0u, 3, 0, &volte); }
void f_44b210_originale(void);
void f_44b210(void)
{ static unsigned volte; rete(f_44b210_originale, 0x44b210u, 3, 0, &volte); }
void f_44b4c0_originale(void);
void f_44b4c0(void)
{ static unsigned volte; rete(f_44b4c0_originale, 0x44b4c0u, 3, 0, &volte); }
void f_44bb90_originale(void);
void f_44bb90(void)
{ static unsigned volte; rete(f_44bb90_originale, 0x44bb90u, 3, 0, &volte); }
void f_44bd40_originale(void);
void f_44bd40(void)
{ static unsigned volte; rete(f_44bd40_originale, 0x44bd40u, 3, 0, &volte); }
void f_44c0c0_originale(void);
void f_44c0c0(void)
{ static unsigned volte; rete(f_44c0c0_originale, 0x44c0c0u, 3, 0, &volte); }
void f_44fe00_originale(void);
void f_44fe00(void)
{ static unsigned volte; rete(f_44fe00_originale, 0x44fe00u, 3, 0, &volte); }
void f_450900_originale(void);
void f_450900(void)
{ static unsigned volte; rete(f_450900_originale, 0x450900u, 3, 0, &volte); }
void f_47e660_originale(void);
void f_47e660(void)
{ static unsigned volte; rete(f_47e660_originale, 0x47e660u, 3, 0, &volte); }
void f_47ec40_originale(void);
void f_47ec40(void)
{ static unsigned volte; rete(f_47ec40_originale, 0x47ec40u, 3, 0, &volte); }
void f_47eda0_originale(void);
void f_47eda0(void)
{ static unsigned volte; rete(f_47eda0_originale, 0x47eda0u, 3, -1, &volte); }
void f_47edc0_originale(void);
void f_47edc0(void)
{ static unsigned volte; rete(f_47edc0_originale, 0x47edc0u, 3, 0, &volte); }
void f_483820_originale(void);
void f_483820(void)
{ static unsigned volte; rete(f_483820_originale, 0x483820u, 3, 0, &volte); }
void f_4880f0_originale(void);
void f_4880f0(void)
{ static unsigned volte; rete(f_4880f0_originale, 0x4880f0u, 3, 0, &volte); }
void f_48c420_originale(void);
void f_48c420(void)
{ static unsigned volte; rete(f_48c420_originale, 0x48c420u, 3, 16, &volte); }
void f_48ce30_originale(void);
void f_48ce30(void)
{ static unsigned volte; rete(f_48ce30_originale, 0x48ce30u, 3, -1, &volte); }
void f_48e190_originale(void);
void f_48e190(void)
{ static unsigned volte; rete(f_48e190_originale, 0x48e190u, 3, 0, &volte); }
void f_48e1f0_originale(void);
void f_48e1f0(void)
{ static unsigned volte; rete(f_48e1f0_originale, 0x48e1f0u, 3, 0, &volte); }
void f_48e210_originale(void);
void f_48e210(void)
{ static unsigned volte; rete(f_48e210_originale, 0x48e210u, 3, 0, &volte); }
void f_48e810_originale(void);
void f_48e810(void)
{ static unsigned volte; rete(f_48e810_originale, 0x48e810u, 3, 0, &volte); }
void f_48e850_originale(void);
void f_48e850(void)
{ static unsigned volte; rete(f_48e850_originale, 0x48e850u, 3, 0, &volte); }
void f_48e910_originale(void);
void f_48e910(void)
{ static unsigned volte; rete(f_48e910_originale, 0x48e910u, 3, 0, &volte); }
void f_48e930_originale(void);
void f_48e930(void)
{ static unsigned volte; rete(f_48e930_originale, 0x48e930u, 3, 0, &volte); }
void f_48f2b0_originale(void);
void f_48f2b0(void)
{ static unsigned volte; rete(f_48f2b0_originale, 0x48f2b0u, 3, 0, &volte); }
void f_490c60_originale(void);
void f_490c60(void)
{ static unsigned volte; rete(f_490c60_originale, 0x490c60u, 3, 0, &volte); }
void f_490dd0_originale(void);
void f_490dd0(void)
{ static unsigned volte; rete(f_490dd0_originale, 0x490dd0u, 3, -1, &volte); }
void f_490de0_originale(void);
void f_490de0(void)
{ static unsigned volte; rete(f_490de0_originale, 0x490de0u, 3, 0, &volte); }
void f_490ee0_originale(void);
void f_490ee0(void)
{ static unsigned volte; rete(f_490ee0_originale, 0x490ee0u, 3, 0, &volte); }
void f_495500_originale(void);
void f_495500(void)
{ static unsigned volte; rete(f_495500_originale, 0x495500u, 3, 0, &volte); }
void f_495e10_originale(void);
void f_495e10(void)
{ static unsigned volte; rete(f_495e10_originale, 0x495e10u, 3, 0, &volte); }
void f_4a24b0_originale(void);
void f_4a24b0(void)
{ static unsigned volte; rete(f_4a24b0_originale, 0x4a24b0u, 3, 0, &volte); }
void f_4a9150_originale(void);
void f_4a9150(void)
{ static unsigned volte; rete(f_4a9150_originale, 0x4a9150u, 3, 0, &volte); }
void f_4c9130_originale(void);
int urp_tasto_finto(uint32_t vk);               /* comandi.c: "Quit Race" */
void f_4c9130(void)
{
    if (urp_tasto_finto(ECX)) { EAX = 1; ESP += 4; return; }      /* il tasto è "premuto": come il ret della funzione */
    static unsigned volte; rete(f_4c9130_originale, 0x4c9130u, 3, 0, &volte);
}
void f_4e3600_originale(void);
void f_4e3600(void)
{ static unsigned volte; rete(f_4e3600_originale, 0x4e3600u, 3, 0, &volte); }
