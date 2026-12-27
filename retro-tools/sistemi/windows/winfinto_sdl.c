/* winfinto_sdl.c — schermo, tastiera, mouse e suono veri per il Windows finto, con SDL2.
 * Facoltativo: si aggiunge con `winfinto.py costruisci --sdl`. Senza, tutto resta in memoria.
 *
 * - Lo schermo: l'immagine che il programma manda alla superficie principale di DirectDraw (o che
 *   un progetto passa a win_mostra_superficie) finisce in una finestra OpenGL ridimensionabile, con
 *   le proporzioni giuste. La stessa finestra la usano gli strati 3D (winfinto_glide.c).
 * - La tastiera e il mouse: diventano messaggi di Windows (WM_KEYDOWN, WM_CHAR, WM_MOUSEMOVE...) e
 *   lo stato che leggono GetAsyncKeyState, GetKeyboardState e DirectInput.
 * - Il suono: i buffer di DirectSound mescolati da win_mescola_suono().
 * Alt+Invio: schermo intero. Chiudere la finestra: WM_CLOSE al programma; la seconda volta si esce.
 * Per provare senza schermo né scheda audio: SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy.
 * (retro-tools, licenza MIT)
 */
#include "winfinto_gl.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "winfinto.h"

#define WM_CLOSE 0x10
#define WM_KEYDOWN 0x100
#define WM_KEYUP 0x101
#define WM_CHAR 0x102
#define WM_MOUSEMOVE 0x200

static SDL_Window *finestra;
static SDL_GLContext contesto;
static GLuint immagine;                  /* texture dello schermo 2D */
static int gioco_l = 640, gioco_h = 480; /* risoluzione del gioco in questo momento */
static double forma_applicata = -1;       /* forma della finestra (win_formato_effettivo) già applicata */
static int in_3d;                        /* uno strato 3D (Glide) sta disegnando: niente schermo 2D */
static int imm_l, imm_h, video_pronto, chiusure, imm_filtro = -1;
static Uint32 ultimo_fotogramma_3d;
static unsigned fotogrammi_3d;
static SDL_AudioDeviceID audio;
static struct { uint32_t pixel; int l, h, passo, bit, c_e; } attesa;    /* immagine non ancora mostrata */
static Uint32 ultima_mostra, ultimi_eventi;

/* Da tasto di SDL a codice di Windows (VK_) e di DirectInput (DIK_). */
static const struct { SDL_Scancode sdl; uint8_t vk, dik; } tasti[] = {
    { SDL_SCANCODE_ESCAPE, 0x1b, 0x01 }, { SDL_SCANCODE_RETURN, 0x0d, 0x1c }, { SDL_SCANCODE_SPACE, 0x20, 0x39 },
    { SDL_SCANCODE_TAB, 0x09, 0x0f }, { SDL_SCANCODE_BACKSPACE, 0x08, 0x0e },
    { SDL_SCANCODE_LSHIFT, 0x10, 0x2a }, { SDL_SCANCODE_RSHIFT, 0x10, 0x36 },
    { SDL_SCANCODE_LCTRL, 0x11, 0x1d }, { SDL_SCANCODE_RCTRL, 0x11, 0x9d },
    { SDL_SCANCODE_LALT, 0x12, 0x38 }, { SDL_SCANCODE_RALT, 0x12, 0xb8 },
    { SDL_SCANCODE_LEFT, 0x25, 0xcb }, { SDL_SCANCODE_UP, 0x26, 0xc8 }, { SDL_SCANCODE_RIGHT, 0x27, 0xcd }, { SDL_SCANCODE_DOWN, 0x28, 0xd0 },
    { SDL_SCANCODE_PAGEUP, 0x21, 0xc9 }, { SDL_SCANCODE_PAGEDOWN, 0x22, 0xd1 }, { SDL_SCANCODE_END, 0x23, 0xcf }, { SDL_SCANCODE_HOME, 0x24, 0xc7 },
    { SDL_SCANCODE_INSERT, 0x2d, 0xd2 }, { SDL_SCANCODE_DELETE, 0x2e, 0xd3 }, { SDL_SCANCODE_CAPSLOCK, 0x14, 0x3a }, { SDL_SCANCODE_PAUSE, 0x13, 0xc5 },
    { SDL_SCANCODE_1, '1', 0x02 }, { SDL_SCANCODE_2, '2', 0x03 }, { SDL_SCANCODE_3, '3', 0x04 }, { SDL_SCANCODE_4, '4', 0x05 }, { SDL_SCANCODE_5, '5', 0x06 },
    { SDL_SCANCODE_6, '6', 0x07 }, { SDL_SCANCODE_7, '7', 0x08 }, { SDL_SCANCODE_8, '8', 0x09 }, { SDL_SCANCODE_9, '9', 0x0a }, { SDL_SCANCODE_0, '0', 0x0b },
    { SDL_SCANCODE_MINUS, 0xbd, 0x0c }, { SDL_SCANCODE_EQUALS, 0xbb, 0x0d },
    { SDL_SCANCODE_Q, 'Q', 0x10 }, { SDL_SCANCODE_W, 'W', 0x11 }, { SDL_SCANCODE_E, 'E', 0x12 }, { SDL_SCANCODE_R, 'R', 0x13 }, { SDL_SCANCODE_T, 'T', 0x14 },
    { SDL_SCANCODE_Y, 'Y', 0x15 }, { SDL_SCANCODE_U, 'U', 0x16 }, { SDL_SCANCODE_I, 'I', 0x17 }, { SDL_SCANCODE_O, 'O', 0x18 }, { SDL_SCANCODE_P, 'P', 0x19 },
    { SDL_SCANCODE_LEFTBRACKET, 0xdb, 0x1a }, { SDL_SCANCODE_RIGHTBRACKET, 0xdd, 0x1b },
    { SDL_SCANCODE_A, 'A', 0x1e }, { SDL_SCANCODE_S, 'S', 0x1f }, { SDL_SCANCODE_D, 'D', 0x20 }, { SDL_SCANCODE_F, 'F', 0x21 }, { SDL_SCANCODE_G, 'G', 0x22 },
    { SDL_SCANCODE_H, 'H', 0x23 }, { SDL_SCANCODE_J, 'J', 0x24 }, { SDL_SCANCODE_K, 'K', 0x25 }, { SDL_SCANCODE_L, 'L', 0x26 },
    { SDL_SCANCODE_SEMICOLON, 0xba, 0x27 }, { SDL_SCANCODE_APOSTROPHE, 0xde, 0x28 }, { SDL_SCANCODE_GRAVE, 0xc0, 0x29 }, { SDL_SCANCODE_BACKSLASH, 0xdc, 0x2b },
    { SDL_SCANCODE_Z, 'Z', 0x2c }, { SDL_SCANCODE_X, 'X', 0x2d }, { SDL_SCANCODE_C, 'C', 0x2e }, { SDL_SCANCODE_V, 'V', 0x2f }, { SDL_SCANCODE_B, 'B', 0x30 },
    { SDL_SCANCODE_N, 'N', 0x31 }, { SDL_SCANCODE_M, 'M', 0x32 }, { SDL_SCANCODE_COMMA, 0xbc, 0x33 }, { SDL_SCANCODE_PERIOD, 0xbe, 0x34 }, { SDL_SCANCODE_SLASH, 0xbf, 0x35 },
    { SDL_SCANCODE_F1, 0x70, 0x3b }, { SDL_SCANCODE_F2, 0x71, 0x3c }, { SDL_SCANCODE_F3, 0x72, 0x3d }, { SDL_SCANCODE_F4, 0x73, 0x3e }, { SDL_SCANCODE_F5, 0x74, 0x3f },
    { SDL_SCANCODE_F6, 0x75, 0x40 }, { SDL_SCANCODE_F7, 0x76, 0x41 }, { SDL_SCANCODE_F8, 0x77, 0x42 }, { SDL_SCANCODE_F9, 0x78, 0x43 }, { SDL_SCANCODE_F10, 0x79, 0x44 },
    { SDL_SCANCODE_F11, 0x7a, 0x57 }, { SDL_SCANCODE_F12, 0x7b, 0x58 },
    { SDL_SCANCODE_KP_0, 0x60, 0x52 }, { SDL_SCANCODE_KP_1, 0x61, 0x4f }, { SDL_SCANCODE_KP_2, 0x62, 0x50 }, { SDL_SCANCODE_KP_3, 0x63, 0x51 },
    { SDL_SCANCODE_KP_4, 0x64, 0x4b }, { SDL_SCANCODE_KP_5, 0x65, 0x4c }, { SDL_SCANCODE_KP_6, 0x66, 0x4d }, { SDL_SCANCODE_KP_7, 0x67, 0x47 },
    { SDL_SCANCODE_KP_8, 0x68, 0x48 }, { SDL_SCANCODE_KP_9, 0x69, 0x49 }, { SDL_SCANCODE_KP_MULTIPLY, 0x6a, 0x37 }, { SDL_SCANCODE_KP_PLUS, 0x6b, 0x4e },
    { SDL_SCANCODE_KP_MINUS, 0x6d, 0x4a }, { SDL_SCANCODE_KP_PERIOD, 0x6e, 0x53 }, { SDL_SCANCODE_KP_DIVIDE, 0x6f, 0xb5 }, { SDL_SCANCODE_KP_ENTER, 0x0d, 0x9c },
};

static void mescola(void *dati, Uint8 *uscita, int byte)
{
    (void)dati;
    win_mescola_suono((int16_t *)uscita, byte / 4, 44100);
}
/* I millisecondi per le cadenze interne (eventi, schermo 2D): con l'orologio finto quelli del programma, così
 * due esecuzioni fanno le stesse cose negli stessi momenti. */
static Uint32 tic(void) { return win_orologio_avanza ? (Uint32)(win_orologio_us() / 1000) : SDL_GetTicks(); }

/* Con l'orologio finto: il suono mescolato (e buttato) per il tempo passato sull'orologio del programma. */
static void suono_con_l_orologio(uint64_t us)
{
    static uint64_t fatti;                          /* campioni già mescolati */
    static int dentro;
    static int16_t buttati[2 * 1024];
    uint64_t dovuti = us * 441 / 10000;
    if (dentro) return;
    dentro = 1;
    while (dovuti - fatti >= 1024) { win_mescola_suono(buttati, 1024, 44100); fatti += 1024; }
    dentro = 0;
}
void win_suono_blocca(void)  { if (audio) SDL_LockAudioDevice(audio); }
void win_suono_sblocca(void) { if (audio) SDL_UnlockAudioDevice(audio); }

/* --- pad e joystick -------------------------------------------------------------------------------
 * Ogni pad o joystick collegato occupa uno dei WIN_PAD_MAX posti che leggono joyGetPosEx & C.
 * Un pad (riconosciuto da SDL come "game controller") diventa un joystick classico:
 *   X, Y = levetta sinistra; Z = grilletti (destro verso 0, sinistro verso 65535);
 *   R, U = levetta destra (orizzontale, verticale);
 *   la Y la muovono i grilletti (destro = su, sinistro = giù) oppure la levetta: --pad-acceleratore;
 *   la croce è il POV e, con la levetta al centro, muove anche X e Y;
 *   pulsanti: 1 A, 2 B, 3 X, 4 Y, 5 LB, 6 RB, 7 Back, 8 Start, 9 levetta sinistra, 10 destra.
 * Un joystick che SDL non conosce come pad (volanti, cloche) passa così com'è: assi, pulsanti, croce. I volanti
 * senza zona morta. Di tutti si tiene anche lo stato vero (assi_veri, tasti_veri), per win_manopola. */
static struct { SDL_Joystick *j; SDL_GameController *c; SDL_JoystickID id; int croce_prima; } pad_aperti[WIN_PAD_MAX];
static uint32_t tasti_nascosti[WIN_PAD_MAX][WIN_TASTI_VERI / 32];      /* come pad_nascosti, per i pulsanti veri... */
static int croce_nascosta[WIN_PAD_MAX];                                 /* ...e per la croce */
/* Pulsanti e croce di ogni pad come li dà SDL (bit 0-9 i pulsanti, 28-31 la croce: su, giù, sinistra,
 * destra), e quelli da nascondere al programma finché non si lasciano: premuti nel menu durante il gioco
 * (A per riprendere non deve arrivare al gioco come "scala marcia"). */
#define PAD_CROCE(n) (1u << (28 + (n)))
static uint32_t pad_grezzi[WIN_PAD_MAX], pad_nascosti[WIN_PAD_MAX];

static int asse_classico(double v)             /* da -1..1 a 0..65535 */
{
    v = v < -1 ? -1 : v > 1 ? 1 : v;
    return (int)((v + 1) * 32767.5);              /* il centro è 32767, come in Windows */
}
static void zona_morta(double *x, double *y)    /* rotonda, e oltre il bordo si riparte da 0 */
{
    double dz = win_pad_zona_morta / 100.0, m = sqrt(*x * *x + *y * *y);
    if (dz >= 1 || m <= dz) { *x = *y = 0; return; }
    double s = m >= 1 ? 1 / m : (m - dz) / (1 - dz) / m;
    *x *= s; *y *= s;
}
static int pov_da(int su, int giu, int sin, int des)
{
    static const int gradi[3][3] = { { 31500, 0, 4500 }, { 27000, -1, 9000 }, { 22500, 18000, 13500 } };
    return gradi[1 + giu - su][1 + des - sin];
}

/* Gli elementi del pad uno per uno (winfinto.h, WIN_PAD_ELEMENTI): g = pulsanti e croce come sopra,
 * grilletti da 0 a 1, levette da -1 a 1 con la zona morta già tolta. */
static void elementi_da(win_pad_stato *p, uint32_t g, double lt, double rt, double sx, double sy, double rx, double ry)
{
    float *e = p->elementi;
    for (int b = 0; b < 10; b++) e[b] = (g >> b) & 1;
    for (int c = 0; c < 4; c++) e[10 + c] = (g & PAD_CROCE(c)) ? 1 : 0;
    e[14] = (float)lt; e[15] = (float)rt;
    e[16] = sx < 0 ? (float)-sx : 0; e[17] = sx > 0 ? (float)sx : 0;
    e[18] = sy < 0 ? (float)-sy : 0; e[19] = sy > 0 ? (float)sy : 0;
    e[20] = rx < 0 ? (float)-rx : 0; e[21] = rx > 0 ? (float)rx : 0;
    e[22] = ry < 0 ? (float)-ry : 0; e[23] = ry > 0 ? (float)ry : 0;
    for (int k = 14; k < WIN_PAD_ELEMENTI; k++) if (e[k] > 1) e[k] = 1;
}

static int croce_di(Uint8 h)
{
    return (h & SDL_HAT_UP ? 1 : 0) | (h & SDL_HAT_DOWN ? 2 : 0) | (h & SDL_HAT_LEFT ? 4 : 0) | (h & SDL_HAT_RIGHT ? 8 : 0);
}
static void tasti_veri(SDL_Joystick *j, uint32_t *tasti, int *croce)
{
    int n = SDL_JoystickNumButtons(j);
    memset(tasti, 0, WIN_TASTI_VERI / 8);
    for (int b = 0; b < n && b < WIN_TASTI_VERI; b++) if (SDL_JoystickGetButton(j, b)) tasti[b / 32] |= 1u << (b % 32);
    *croce = SDL_JoystickNumHats(j) > 0 ? croce_di(SDL_JoystickGetHat(j, 0)) : 0;
}
static void leggi_veri(int k)
{
    win_pad_stato *p = &win_pad[k];
    SDL_Joystick *j = pad_aperti[k].j;
    int n = SDL_JoystickNumAxes(j), prima = p->n_assi_veri;
    p->n_assi_veri = n < 0 ? 0 : n > WIN_ASSI_VERI ? WIN_ASSI_VERI : n;
    for (int a = 0; a < p->n_assi_veri; a++) {
        float v = SDL_JoystickGetAxis(j, a) / 32767.0f;
        if (v < -1) v = -1;
        if (a < prima && !p->asse_mosso[a] && v != p->assi_veri[a]) {
            p->asse_mosso[a] = 1;
            if (fabsf(v - p->assi_veri[a]) > 1) p->asse_saltato[a] = 1;
        }
        p->assi_veri[a] = v;
    }
    n = SDL_JoystickNumButtons(j);
    p->n_tasti_veri = n < 0 ? 0 : n > WIN_TASTI_VERI ? WIN_TASTI_VERI : n;
    tasti_veri(j, p->tasti_veri, &p->croce_vera);
    for (int w = 0; w < WIN_TASTI_VERI / 32; w++) { tasti_nascosti[k][w] &= p->tasti_veri[w]; p->tasti_veri[w] &= ~tasti_nascosti[k][w]; }
    croce_nascosta[k] &= p->croce_vera; p->croce_vera &= ~croce_nascosta[k];
}

static void leggi_pad(int k)
{
    win_pad_stato *p = &win_pad[k];
    leggi_veri(k);
    SDL_GameController *c = pad_aperti[k].c;
    SDL_Joystick *j = pad_aperti[k].j;
    if (c) {
        double lx = SDL_GameControllerGetAxis(c, SDL_CONTROLLER_AXIS_LEFTX) / 32767.0;
        double ly = SDL_GameControllerGetAxis(c, SDL_CONTROLLER_AXIS_LEFTY) / 32767.0;
        double rx = SDL_GameControllerGetAxis(c, SDL_CONTROLLER_AXIS_RIGHTX) / 32767.0;
        double ry = SDL_GameControllerGetAxis(c, SDL_CONTROLLER_AXIS_RIGHTY) / 32767.0;
        double lt = SDL_GameControllerGetAxis(c, SDL_CONTROLLER_AXIS_TRIGGERLEFT) / 32767.0;
        double rt = SDL_GameControllerGetAxis(c, SDL_CONTROLLER_AXIS_TRIGGERRIGHT) / 32767.0;
        static const SDL_GameControllerButton pulsanti[10] = {
            SDL_CONTROLLER_BUTTON_A, SDL_CONTROLLER_BUTTON_B, SDL_CONTROLLER_BUTTON_X, SDL_CONTROLLER_BUTTON_Y,
            SDL_CONTROLLER_BUTTON_LEFTSHOULDER, SDL_CONTROLLER_BUTTON_RIGHTSHOULDER, SDL_CONTROLLER_BUTTON_BACK,
            SDL_CONTROLLER_BUTTON_START, SDL_CONTROLLER_BUTTON_LEFTSTICK, SDL_CONTROLLER_BUTTON_RIGHTSTICK };
        uint32_t g = 0;
        for (int b = 0; b < 10; b++) if (SDL_GameControllerGetButton(c, pulsanti[b])) g |= 1u << b;
        if (SDL_GameControllerGetButton(c, SDL_CONTROLLER_BUTTON_DPAD_UP)) g |= PAD_CROCE(0);
        if (SDL_GameControllerGetButton(c, SDL_CONTROLLER_BUTTON_DPAD_DOWN)) g |= PAD_CROCE(1);
        if (SDL_GameControllerGetButton(c, SDL_CONTROLLER_BUTTON_DPAD_LEFT)) g |= PAD_CROCE(2);
        if (SDL_GameControllerGetButton(c, SDL_CONTROLLER_BUTTON_DPAD_RIGHT)) g |= PAD_CROCE(3);
        pad_grezzi[k] = g;
        pad_nascosti[k] &= g;                       /* lasciato: non è più da nascondere */
        g &= ~pad_nascosti[k];
        int su = !!(g & PAD_CROCE(0)), giu = !!(g & PAD_CROCE(1)), sin = !!(g & PAD_CROCE(2)), des = !!(g & PAD_CROCE(3));
        zona_morta(&lx, &ly);
        zona_morta(&rx, &ry);
        lt = lt < 0.05 ? 0 : lt;
        rt = rt < 0.05 ? 0 : rt;
        if (lx == 0 && ly == 0 && (su | giu | sin | des)) { lx = des - sin; ly = giu - su; }
        /* l'asse Y, che i giochi di guida leggono come acceleratore e freno: dai grilletti (la levetta e la
           croce in su e in giù non fanno niente), dalla levetta, o da tutti e due (--pad-acceleratore) */
        double y = win_pad_acceleratore == 1 ? ly : win_pad_acceleratore == 2 ? ly + lt - rt : lt - rt;
        p->assi[0] = asse_classico(lx);
        p->assi[1] = asse_classico(y);
        p->assi[2] = asse_classico(lt - rt);
        p->assi[3] = asse_classico(rx);
        p->assi[4] = asse_classico(ry);
        p->assi[5] = 32767;
        p->n_assi = 5;
        p->pulsanti = g & 0x3ff;
        p->n_pulsanti = 10;
        p->pov = pov_da(su, giu, sin, des);
        /* gli elementi uno per uno: la croce qui conta solo come croce, le levette solo come levette */
        double sx = SDL_GameControllerGetAxis(c, SDL_CONTROLLER_AXIS_LEFTX) / 32767.0;
        double sy = SDL_GameControllerGetAxis(c, SDL_CONTROLLER_AXIS_LEFTY) / 32767.0;
        zona_morta(&sx, &sy);
        elementi_da(p, g, lt, rt, sx, sy, rx, ry);
    } else {
        int n = SDL_JoystickNumAxes(j);
        double v[6] = { 0 };
        for (int a = 0; a < 6 && a < n; a++) v[a] = SDL_JoystickGetAxis(j, a) / 32767.0;
        if (!p->volante) zona_morta(&v[0], &v[1]);  /* un volante: ogni asse per conto suo, niente zona morta */
        for (int a = 0; a < 6; a++) p->assi[a] = asse_classico(v[a]);
        p->n_assi = n < 2 ? 2 : n > 6 ? 6 : n;
        p->n_pulsanti = SDL_JoystickNumButtons(j) > 32 ? 32 : SDL_JoystickNumButtons(j);
        uint32_t g = 0;
        for (int b = 0; b < p->n_pulsanti && b < 28; b++) if (SDL_JoystickGetButton(j, b)) g |= 1u << b;
        Uint8 h = SDL_JoystickNumHats(j) > 0 ? SDL_JoystickGetHat(j, 0) : 0;
        if (h & SDL_HAT_UP) g |= PAD_CROCE(0);
        if (h & SDL_HAT_DOWN) g |= PAD_CROCE(1);
        if (h & SDL_HAT_LEFT) g |= PAD_CROCE(2);
        if (h & SDL_HAT_RIGHT) g |= PAD_CROCE(3);
        pad_grezzi[k] = g;
        pad_nascosti[k] &= g;
        g &= ~pad_nascosti[k];
        p->pulsanti = g & (PAD_CROCE(0) - 1);
        p->pov = pov_da(!!(g & PAD_CROCE(0)), !!(g & PAD_CROCE(1)), !!(g & PAD_CROCE(2)), !!(g & PAD_CROCE(3)));
        double r2 = v[2], r3 = v[3];
        if (!p->volante) zona_morta(&r2, &r3);
        elementi_da(p, (g & 0x3ff) | (g & (PAD_CROCE(0) | PAD_CROCE(1) | PAD_CROCE(2) | PAD_CROCE(3))), 0, 0, v[0], v[1], r2, r3);
    }
}

static void apri_pad(int indice)
{
    if (win_pad_spento) return;
    SDL_JoystickID id = SDL_JoystickGetDeviceInstanceID(indice);
    int libero = -1;
    for (int k = WIN_PAD_MAX - 1; k >= 0; k--) {
        if (pad_aperti[k].j && pad_aperti[k].id == id) return;      /* già aperto */
        if (!pad_aperti[k].j) libero = k;
    }
    if (libero < 0) return;
    SDL_GameController *c = SDL_IsGameController(indice) ? SDL_GameControllerOpen(indice) : NULL;
    SDL_Joystick *j = c ? SDL_GameControllerGetJoystick(c) : SDL_JoystickOpen(indice);
    if (!j) { win_log("SDL: joystick %d non aperto (%s)", indice, SDL_GetError()); return; }
    pad_aperti[libero].c = c; pad_aperti[libero].j = j; pad_aperti[libero].id = SDL_JoystickInstanceID(j);
    win_pad_stato *p = &win_pad[libero];
    snprintf(p->nome, sizeof p->nome, "%s", c ? SDL_GameControllerName(c) : SDL_JoystickName(j));
    if (!p->nome[0]) snprintf(p->nome, sizeof p->nome, "Joystick");
    unsigned marca = SDL_JoystickGetVendor(j), modello = SDL_JoystickGetProduct(j);
    if (marca || modello) snprintf(p->id, sizeof p->id, "%04x:%04x", marca, modello);
    else SDL_JoystickGetGUIDString(SDL_JoystickGetGUID(j), p->id, sizeof p->id);
    p->volante = SDL_JoystickGetType(j) == SDL_JOYSTICK_TYPE_WHEEL;
    p->n_assi_veri = 0;
    memset(p->asse_mosso, 0, sizeof p->asse_mosso);
    memset(p->asse_saltato, 0, sizeof p->asse_saltato);
    memset(tasti_nascosti[libero], 0, sizeof tasti_nascosti[libero]); croce_nascosta[libero] = 0;
    leggi_pad(libero);
    p->collegato = 1;
    win_log("SDL: %s \"%s\" collegato come joystick %d (%s, %d assi, %d pulsanti)", c ? "pad" : p->volante ? "volante" : "joystick",
            p->nome, libero + 1, p->id, SDL_JoystickNumAxes(j), SDL_JoystickNumButtons(j));
}

/* I menu dal volante: pulsanti e croce di un joystick che non è un pad diventano gli eventi del pad che i menu
 * già conoscono (win_menu_ingressi; senza, croce e pulsanti 1 e 2). Chiamata da SDL per ogni evento raccolto. */
static int SDLCALL menu_dal_volante(void *u, SDL_Event *e)
{
    static const Uint8 PULSANTE[WIN_MENU_INGRESSI] = { SDL_CONTROLLER_BUTTON_DPAD_UP, SDL_CONTROLLER_BUTTON_DPAD_DOWN,
        SDL_CONTROLLER_BUTTON_DPAD_LEFT, SDL_CONTROLLER_BUTTON_DPAD_RIGHT, SDL_CONTROLLER_BUTTON_A, SDL_CONTROLLER_BUTTON_B,
        SDL_CONTROLLER_BUTTON_GUIDE };
    (void)u;
    if (e->type != SDL_JOYBUTTONDOWN && e->type != SDL_JOYHATMOTION) return 0;
    SDL_JoystickID id = e->type == SDL_JOYBUTTONDOWN ? e->jbutton.which : e->jhat.which;
    int k = 0;
    while (k < WIN_PAD_MAX && !(pad_aperti[k].j && pad_aperti[k].id == id)) k++;
    if (k == WIN_PAD_MAX) return 0;
    int premute = 0;                              /* croce: solo le direzioni nuove */
    if (e->type == SDL_JOYHATMOTION) {
        if (e->jhat.hat) return 0;
        int ora = croce_di(e->jhat.value);
        premute = ora & ~pad_aperti[k].croce_prima;
        pad_aperti[k].croce_prima = ora;
    }
    int scelto = 0;                               /* un comando scelto da chi gioca vince su quelli di fabbrica */
    for (int giro = 0; giro < 2 && !scelto; giro++)
    for (int m = 0; m < WIN_MENU_INGRESSI; m++) {
        win_manopola i = win_menu_ingressi[m];
        if (giro) {
            if (i.tipo || m == 6 || pad_aperti[k].c) continue;      /* un pad vero ci pensa SDL */
            i.tipo = m < 4 ? WIN_INGRESSO_CROCE : WIN_INGRESSO_TASTO; i.numero = m < 4 ? m : m - 4;
        } else if (strcmp(i.id, win_pad[k].id)) continue;
        if (e->type == SDL_JOYBUTTONDOWN ? i.tipo != WIN_INGRESSO_TASTO || i.numero != e->jbutton.button
                                         : i.tipo != WIN_INGRESSO_CROCE || !(premute >> i.numero & 1)) continue;
        SDL_Event nuovo;
        SDL_zero(nuovo);
        nuovo.type = SDL_CONTROLLERBUTTONDOWN;
        nuovo.cbutton.which = id; nuovo.cbutton.button = PULSANTE[m]; nuovo.cbutton.state = SDL_PRESSED;
        SDL_PushEvent(&nuovo);
        scelto = 1;
    }
    return 0;
}

static void chiudi_pad(SDL_JoystickID id)
{
    for (int k = 0; k < WIN_PAD_MAX; k++) {
        if (!pad_aperti[k].j || pad_aperti[k].id != id) continue;
        win_log("SDL: joystick %d \"%s\" scollegato", k + 1, win_pad[k].nome);
        if (pad_aperti[k].c) SDL_GameControllerClose(pad_aperti[k].c); else SDL_JoystickClose(pad_aperti[k].j);
        memset(&pad_aperti[k], 0, sizeof pad_aperti[k]);
        win_pad[k].collegato = 0;
    }
}

/* Il pad finto delle prove (--pad-finto): un pad virtuale di SDL mosso da un copione
 *   "SECONDI:COMANDI;SECONDI:COMANDI;..."  con i secondi dall'avvio e i comandi separati da virgole:
 *   lx= ly= rx= ry= (levette, da -1 a 1), lt rt (grilletti, =da 0 a 1, da soli 1),
 *   a b x y lb rb back start ls rs (pulsanti), su giu sinistra destra (croce).
 * Ogni passo vale fino al successivo; un passo vuoto ("20:") lascia tutto. */
#if SDL_VERSION_ATLEAST(2, 24, 0)
static SDL_Joystick *pad_virtuale;
static int passo_finto = -1;

static int comando_finto(const char *c, size_t n, Sint16 assi[6], Uint8 pulsanti[15])
{
    static const char *nomi_assi[6] = { "lx", "ly", "rx", "ry", "lt", "rt" };
    static const struct { const char *nome; SDL_GameControllerButton b; } nomi_puls[] = {
        { "a", SDL_CONTROLLER_BUTTON_A }, { "b", SDL_CONTROLLER_BUTTON_B }, { "x", SDL_CONTROLLER_BUTTON_X },
        { "y", SDL_CONTROLLER_BUTTON_Y }, { "lb", SDL_CONTROLLER_BUTTON_LEFTSHOULDER },
        { "rb", SDL_CONTROLLER_BUTTON_RIGHTSHOULDER }, { "back", SDL_CONTROLLER_BUTTON_BACK },
        { "start", SDL_CONTROLLER_BUTTON_START }, { "guida", SDL_CONTROLLER_BUTTON_GUIDE }, { "ls", SDL_CONTROLLER_BUTTON_LEFTSTICK },
        { "rs", SDL_CONTROLLER_BUTTON_RIGHTSTICK }, { "su", SDL_CONTROLLER_BUTTON_DPAD_UP },
        { "giu", SDL_CONTROLLER_BUTTON_DPAD_DOWN }, { "sinistra", SDL_CONTROLLER_BUTTON_DPAD_LEFT },
        { "destra", SDL_CONTROLLER_BUTTON_DPAD_RIGHT } };
    const char *uguale = memchr(c, '=', n);
    size_t ln = uguale ? (size_t)(uguale - c) : n;
    double v = uguale ? atof(uguale + 1) : 1;
    for (int k = 0; k < 6; k++)
        if (strlen(nomi_assi[k]) == ln && !strncmp(c, nomi_assi[k], ln)) {
            v = v < -1 ? -1 : v > 1 ? 1 : v;
            assi[k] = (Sint16)(v * 32767);
            return 0;
        }
    for (unsigned k = 0; k < sizeof nomi_puls / sizeof nomi_puls[0]; k++)
        if (strlen(nomi_puls[k].nome) == ln && !strncmp(c, nomi_puls[k].nome, ln)) { pulsanti[nomi_puls[k].b] = 1; return 0; }
    return -1;
}

static const char *passo_di(const char *s, double ora, int *numero)
{
    const char *passo = NULL;
    int n = 0;
    *numero = -1;
    for (; s && *s; n++) {                            /* l'ultimo passo già cominciato */
        char *fine;
        double t = strtod(s, &fine);
        if (fine == s || *fine != ':' || t > ora) break;
        passo = fine + 1; *numero = n;
        s = strchr(fine, ';');
        if (s) s++;
    }
    return passo;
}

/* Il volante finto (--volante-finto): 4 assi come molti volanti veri (1 sterzo, 2 frizione, 3 acceleratore, 4 freno;
 * i pedali lasciati stanno a 1 e in fondo a -1), 40 pulsanti e una croce. Stessa forma del copione del pad:
 *   sterzo= (da -1 a 1), gas= freno= frizione= (da 0 a 1, da soli 1), p1 ... p40, su giu sinistra destra.
 * Oppure --volante-finto @FILE: i comandi del momento (senza secondi) si rileggono dal file a ogni giro, per
 * muovere il volante a mano da un altro terminale (echo gas,sterzo=-0.3 > FILE).
 * Gli assi si muovono come una mano o un piede: per tutta la corsa ci mettono 0,4 s. */
static SDL_Joystick *volante_virtuale;
static void muovi_volante_finto(void)
{
    static int passo_volante = -1;
    static float ha[4] = { 0, 1, 1, 1 }, vuole[4] = { 0, 1, 1, 1 };
    static uint32_t prima;
    if (!volante_virtuale) return;
    uint32_t ms = SDL_GetTicks();
    int numero;
    const char *passo;
    if (*win_volante_finto == '@') {              /* dal vivo: i comandi di adesso stanno in un file */
        static char vivo[200], letto[200];
        static int cambi;
        FILE *f = fopen(win_volante_finto + 1, "r");
        size_t n = f ? fread(letto, 1, sizeof letto - 1, f) : 0;
        if (f) fclose(f);
        while (n && (letto[n - 1] == '\n' || letto[n - 1] == ' ')) n--;
        letto[n] = 0;
        if (strcmp(letto, vivo)) { strcpy(vivo, letto); cambi++; }
        passo = vivo; numero = cambi;
    } else passo = passo_di(win_volante_finto, ms / 1000.0, &numero);
    float mossa = (ms - prima) / 200.0f;
    prima = ms;
    if (numero != passo_volante) {
        static const char *const nomi[4] = { "sterzo", "frizione", "gas", "freno" };
        static const char *const direzioni[4] = { "su", "giu", "sinistra", "destra" };
        static const Uint8 cappello[4] = { SDL_HAT_UP, SDL_HAT_DOWN, SDL_HAT_LEFT, SDL_HAT_RIGHT };
        Uint8 pulsanti[40] = { 0 }, croce = 0;
        passo_volante = numero;
        vuole[0] = 0; vuole[1] = vuole[2] = vuole[3] = 1;
        for (const char *c = passo; c && *c && *c != ';';) {
            size_t l = strcspn(c, ",;"), ln = strcspn(c, "=,;");
            int preso = !l;
            double v = c[ln] == '=' ? atof(c + ln + 1) : 1;
            for (int a = 0; a < 4; a++) if (strlen(nomi[a]) == ln && !strncmp(c, nomi[a], ln)) { vuole[a] = (float)(a ? 1 - 2 * v : v); preso = 1; }
            for (int d = 0; d < 4; d++) if (strlen(direzioni[d]) == ln && !strncmp(c, direzioni[d], ln)) { croce |= cappello[d]; preso = 1; }
            int b = !preso && *c == 'p' ? atoi(c + 1) : 0;
            if (b >= 1 && b <= 40) { pulsanti[b - 1] = 1; preso = 1; }
            if (!preso) win_log("--volante-finto: comando sconosciuto \"%.*s\"", (int)l, c);
            c += l;
            if (*c == ',') c++;
        }
        for (int b = 0; b < 40; b++) SDL_JoystickSetVirtualButton(volante_virtuale, b, pulsanti[b]);
        SDL_JoystickSetVirtualHat(volante_virtuale, 0, croce);
        win_log("--volante-finto: passo %d", numero + 1);
    }
    for (int a = 0; a < 4; a++) {
        float d = vuole[a] - ha[a];
        ha[a] += d > mossa ? mossa : d < -mossa ? -mossa : d;
        SDL_JoystickSetVirtualAxis(volante_virtuale, a, (Sint16)(ha[a] * 32767));
    }
}
static void crea_volante_finto(void)
{
    SDL_VirtualJoystickDesc d;
    SDL_zero(d);
    d.version = SDL_VIRTUAL_JOYSTICK_DESC_VERSION;
    d.type = SDL_JOYSTICK_TYPE_WHEEL;
    d.naxes = 4; d.nbuttons = 40; d.nhats = 1;
    d.name = "Volante finto";
    int indice = SDL_JoystickAttachVirtualEx(&d);
    if (indice < 0 || !(volante_virtuale = SDL_JoystickOpen(indice))) { win_log("--volante-finto: non riesco a crearlo (%s)", SDL_GetError()); return; }
    muovi_volante_finto();
    SDL_JoystickUpdate();
}

static void muovi_pad_finto(void)
{
    muovi_volante_finto();
    if (!pad_virtuale) return;
    int numero;
    const char *passo = passo_di(win_pad_finto, SDL_GetTicks() / 1000.0, &numero);
    if (numero == passo_finto) return;
    passo_finto = numero;
    Sint16 assi[6] = { 0, 0, 0, 0, -32768, -32768 };  /* grilletti di SDL virtuali: -32768 = lasciato */
    Uint8 pulsanti[15] = { 0 };
    for (const char *c = passo; c && *c && *c != ';';) {
        size_t l = strcspn(c, ",;");
        if (l && comando_finto(c, l, assi, pulsanti)) win_log("--pad-finto: comando sconosciuto \"%.*s\"", (int)l, c);
        c += l;
        if (*c == ',') c++;
    }
    for (int k = 4; k < 6; k++) if (assi[k] != -32768) assi[k] = (Sint16)(assi[k] * 2 - 32767);
    for (int k = 0; k < 6; k++) SDL_JoystickSetVirtualAxis(pad_virtuale, k, assi[k]);
    for (int k = 0; k < 15; k++) SDL_JoystickSetVirtualButton(pad_virtuale, k, pulsanti[k]);
    win_log("--pad-finto: passo %d", numero + 1);
}

static void crea_pad_finto(void)
{
    SDL_VirtualJoystickDesc d;
    SDL_zero(d);
    d.version = SDL_VIRTUAL_JOYSTICK_DESC_VERSION;
    d.type = SDL_JOYSTICK_TYPE_GAMECONTROLLER;
    d.naxes = 6; d.nbuttons = 15;
    d.axis_mask = 0x3f; d.button_mask = 0x7fff;
    d.name = "Pad finto";
    int indice = SDL_JoystickAttachVirtualEx(&d);
    if (indice < 0 || !(pad_virtuale = SDL_JoystickOpen(indice))) { win_log("--pad-finto: non riesco a crearlo (%s)", SDL_GetError()); return; }
    muovi_pad_finto();
    SDL_JoystickUpdate();
}
#else
static void muovi_pad_finto(void) { }
static void crea_pad_finto(void) { win_log("--pad-finto: serve SDL 2.24 o più recente"); }
static void crea_volante_finto(void) { win_log("--volante-finto: serve SDL 2.24 o più recente"); }
#endif

static int pad_pronti;
static void prepara_pad(void)
{
    if (win_pad_spento) return;
    SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");     /* anche con la finestra dietro */
    if (SDL_InitSubSystem(SDL_INIT_GAMECONTROLLER) != 0) { win_log("SDL: niente joystick (%s)", SDL_GetError()); return; }
    pad_pronti = 1;
    if (win_pad_finto) crea_pad_finto();
    if (win_volante_finto) crea_volante_finto();
    SDL_AddEventWatch(menu_dal_volante, NULL);
    for (int k = 0; k < SDL_NumJoysticks(); k++) apri_pad(k);
}

static void aggiorna_pad(void)
{
    if (!pad_pronti) return;
    muovi_pad_finto();
    for (int k = 0; k < WIN_PAD_MAX; k++) if (pad_aperti[k].j) leggi_pad(k);
}

#ifdef _WIN32
#define WIN_GL_DEFINISCI(tipo, nome) tipo win_##nome;
WIN_GL_FUNZIONI(WIN_GL_DEFINISCI)
int win_gl_carica(void)
{
    int mancano = 0;
#define WIN_GL_PRENDI(tipo, nome) if (!(win_##nome = (tipo)SDL_GL_GetProcAddress(#nome))) { win_log("OpenGL: manca " #nome); mancano++; }
    WIN_GL_FUNZIONI(WIN_GL_PRENDI)
    return mancano;
}
#else
int win_gl_carica(void) { return 0; }
#endif

void win_strato_inizio(void)
{
    SDL_SetMainReady();                           /* il main è il nostro (su Windows niente SDL_main) */
    /* Pad e joystick solo tramite il sistema (evdev su Linux, XInput/DirectInput su Windows): con
     * HIDAPI la SDL apre da sé certi pad (per esempio gli Xbox via USB) e lo stesso pad compare due
     * volte, con quello del sistema muto. Chi vuole HIDAPI: variabile d'ambiente SDL_JOYSTICK_HIDAPI=1. */
    SDL_SetHint(SDL_HINT_JOYSTICK_HIDAPI, "0");
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_EVENTS) == 0) video_pronto = 1;
    else win_log("SDL: niente schermo (%s): si prosegue senza finestra", SDL_GetError());
    prepara_pad();
    const char *orologio = getenv("WINFINTO_OROLOGIO");
    if (orologio && !strcmp(orologio, "finto")) {
        /* orologio finto (winfinto.c): niente scheda audio; il suono avanza con l'orologio del programma, così
         * anche chi aspetta la fine di un suono fa le stesse cose a ogni esecuzione */
        win_suono_vero = 1;
        win_orologio_avanza = suono_con_l_orologio;
        win_log("SDL: orologio finto, il suono segue l'orologio del programma e non si sente");
    } else if (SDL_InitSubSystem(SDL_INIT_AUDIO) == 0) {
        SDL_AudioSpec chiesto = { .freq = 44100, .format = AUDIO_S16SYS, .channels = 2, .samples = 1024, .callback = mescola };
        audio = SDL_OpenAudioDevice(NULL, 0, &chiesto, NULL, 0);
    }
    if (audio) { win_suono_vero = 1; SDL_PauseAudioDevice(audio, 0); }
    else if (win_orologio_avanza) ;
    else win_log("SDL: niente suono (%s)", SDL_GetError());
    atexit(SDL_Quit);
}

/* --- finestra OpenGL, in comune fra schermo 2D e strati 3D ------------------------------------ */
/* --- forma della finestra (--formato) e ritaglio dell'immagine 3D ------------------------------- */
static int rit_x, rit_y, rit_l, rit_h;           /* win_gl_ritaglio: rettangolo che riempie la finestra */
static int rit_sospeso;
void win_gl_ritaglio_sospeso(int si) { rit_sospeso = si; }

double win_formato_effettivo(void)
{
    static double schermo;
    if (win_formato >= 0) return win_formato;
    if (!schermo) {
        SDL_DisplayMode m;
        schermo = video_pronto && !SDL_GetDesktopDisplayMode(0, &m) && m.h > 0 ? (double)m.w / m.h : 4.0 / 3;
        win_log("SDL: schermo %s, formato %.3f", video_pronto ? "trovato" : "assente", schermo);
    }
    return schermo;
}

/* Dimensioni della finestra per un'immagine l x h: con --formato, la stessa altezza e la forma chiesta. */
static void dimensioni(int *l, int *h)
{
    double f = win_formato_effettivo();
    if (win_finestra_l > 0 && win_finestra_h > 0) { *l = win_finestra_l; *h = win_finestra_h; return; }   /* --finestra */
    if (f > 0) *l = (int)(*h * f + 0.5);
}

void win_gl_ritaglio(int x, int y, int l, int h)
{
    if (l != rit_l || h != rit_h || x != rit_x || y != rit_y)
        win_log("SDL: %s", l > 0 ? "solo una parte dell'immagine 3D riempie la finestra" : "immagine 3D intera");
    rit_x = x; rit_y = y; rit_l = l > 0 && h > 0 ? l : 0; rit_h = h;
}

/* --- antialias (--antialias N): la scena 3D si disegna in un'immagine fuori schermo con N campioni
 * per pixel, che a ogni scambio si riduce nella finestra. Non dipende da quello che offre la
 * finestra, e si può cambiare in ogni momento. */
static GLuint aa_fbo, aa_colore, aa_profondita;
static int aa_l, aa_h, aa_campioni, aa_attivo;

static void antialias_prepara(void)
{
    int fl, fh, campioni = win_antialias > 1 ? win_antialias : 0;
#ifdef WINFINTO_GL1
    campioni = 0;                                 /* senza immagini fuori schermo: l'antialias, se c'è, è del driver */
#endif
    SDL_GL_GetDrawableSize(finestra, &fl, &fh);
    if (campioni) {
        GLint massimo = 0;
        glGetIntegerv(GL_MAX_SAMPLES, &massimo);
        if (campioni > massimo) campioni = massimo > 1 ? massimo : 0;
    }
#ifdef __EMSCRIPTEN__
    /* Nel browser l'immagine 3D si fa sempre a parte, anche senza antialias: il browser mostra la
     * tela ogni volta che il programma gli cede il controllo, anche a metà immagine (os_web_respira).
     * La tela si tocca solo alla fine, copiandoci l'immagine finita. Il formato è quello della tela
     * (RGB, senza alfa), come vuole WebGL per copiare da un'immagine con più campioni. */
    const int sempre = 1;
    const GLenum formato = GL_RGB8;
#else
    const int sempre = 0;
    const GLenum formato = GL_RGBA8;
#endif
    if (aa_fbo && campioni == aa_campioni && fl == aa_l && fh == aa_h) return;
    if (!aa_fbo && !sempre && campioni == aa_campioni && fl == aa_l && fh == aa_h) return;
    if (aa_fbo) { glDeleteFramebuffers(1, &aa_fbo); glDeleteRenderbuffers(1, &aa_colore); glDeleteRenderbuffers(1, &aa_profondita); }
    aa_fbo = 0; aa_campioni = campioni; aa_l = fl; aa_h = fh;
    if (!campioni && !sempre) return;
    glGenFramebuffers(1, &aa_fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, aa_fbo);
    glGenRenderbuffers(1, &aa_colore);
    glBindRenderbuffer(GL_RENDERBUFFER, aa_colore);
    glRenderbufferStorageMultisample(GL_RENDERBUFFER, campioni, formato, fl, fh);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, aa_colore);
    glGenRenderbuffers(1, &aa_profondita);
    glBindRenderbuffer(GL_RENDERBUFFER, aa_profondita);
    glRenderbufferStorageMultisample(GL_RENDERBUFFER, campioni, GL_DEPTH_COMPONENT24, fl, fh);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, aa_profondita);
    if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
        win_log("SDL: antialias %dx non disponibile: si va senza", campioni);
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        glDeleteFramebuffers(1, &aa_fbo); aa_fbo = 0;
        return;
    }
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    win_log("SDL: antialias %dx, %dx%d", campioni, fl, fh);
}

/* All'inizio di ogni immagine 3D: si disegna nell'immagine con l'antialias, se c'è. */
static void antialias_inizia(void)
{
    antialias_prepara();
    aa_attivo = aa_fbo != 0;
    glBindFramebuffer(GL_FRAMEBUFFER, aa_fbo);
    if (aa_attivo) glEnable(GL_MULTISAMPLE);
}

/* L'immagine finita va nella finestra (riducendo i campioni). */
static void antialias_finisci(void)
{
    if (!aa_attivo) return;
    glBindFramebuffer(GL_READ_FRAMEBUFFER, aa_fbo);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, 0);
    glPushAttrib(GL_SCISSOR_BIT);
    glDisable(GL_SCISSOR_TEST);
    glBlitFramebuffer(0, 0, aa_l, aa_h, 0, 0, aa_l, aa_h, GL_COLOR_BUFFER_BIT, GL_NEAREST);
    glPopAttrib();
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    aa_attivo = 0;
}

static GLuint programma_nitido;                  /* shader del filtro "nitido" per il 2D */
static GLint u_nitido_dim, u_nitido_scala;

/* Il filtro "nitido": ogni pixel diventa un quadrato intero, e si sfuma solo la riga di confine fra
 * due pixel (come "sharp bilinear"). Niente pixel di larghezza diversa, niente immagine impastata. */
static const char *vs_nitido =
    "#version 120\n"
    "varying vec2 tc;\n"
    "void main() { gl_Position = gl_Vertex; tc = gl_MultiTexCoord0.xy; }\n";
static const char *fs_nitido =
    "#version 120\n"
    "uniform sampler2D tex; uniform vec2 dim, scala; varying vec2 tc;\n"
    "void main() {\n"
    "  vec2 tx = tc * dim, c = fract(tx) - 0.5, r = 0.5 - 0.5 / scala;\n"
    "  gl_FragColor = texture2D(tex, (floor(tx) + (c - clamp(c, -r, r)) * scala + 0.5) / dim);\n"
    "}\n";

static GLuint compila_nitido(void)
{
    GLuint v = glCreateShader(GL_VERTEX_SHADER), f = glCreateShader(GL_FRAGMENT_SHADER), p = glCreateProgram();
    GLint ok = 0;
    glShaderSource(v, 1, &vs_nitido, NULL); glCompileShader(v);
    glShaderSource(f, 1, &fs_nitido, NULL); glCompileShader(f);
    glAttachShader(p, v); glAttachShader(p, f); glLinkProgram(p);
    glGetProgramiv(p, GL_LINK_STATUS, &ok);
    if (!ok) { win_log("SDL: filtro nitido non disponibile: immagini 2D sfumate"); return 0; }
    u_nitido_dim = glGetUniformLocation(p, "dim"); u_nitido_scala = glGetUniformLocation(p, "scala");
    return p;
}

static int prepara_finestra(int l, int h)
{
    if (!video_pronto) return -1;
    if (finestra) return 0;
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
    SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 24);
#ifdef __EMSCRIPTEN__
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);   /* WebGL 2 */
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
#endif
    dimensioni(&l, &h);
    forma_applicata = win_formato_effettivo();
    Uint32 opzioni = SDL_WINDOW_RESIZABLE | SDL_WINDOW_OPENGL | (win_schermo_intero ? SDL_WINDOW_FULLSCREEN_DESKTOP : 0);
    const char *titolo = win_menu_titolo ? win_menu_titolo : win_nome_programma;
    finestra = SDL_CreateWindow(titolo, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, l, h, opzioni);
    if (finestra) contesto = SDL_GL_CreateContext(finestra);
    if (!contesto) { win_log("SDL: finestra OpenGL non creata (%s)", SDL_GetError()); video_pronto = 0; return -1; }
    if (win_gl_carica()) {
        /* senza queste funzioni il programma cadrebbe alla prima immagine: meglio dire perché */
        const char *v = (const char *)glGetString(GL_VERSION), *r = (const char *)glGetString(GL_RENDERER);
        win_errore("il driver OpenGL di questo computer (%s, %s) è troppo vecchio: serve OpenGL 3.0 o più recente.\n"
                   "Aggiorna il driver della scheda video. In una macchina virtuale attiva l'accelerazione 3D,\n"
                   "oppure metti accanto al programma l'opengl32.dll di Mesa (llvmpipe, da mesa-dist-win), che disegna con il processore.",
                   v ? v : "versione sconosciuta", r ? r : "scheda sconosciuta");
    }
    /* sincronia verticale solo se chiesta (--sincronia): prima quella "adattiva", che non dimezza gli fps */
    if (win_sincronia && SDL_GL_SetSwapInterval(-1) != 0) SDL_GL_SetSwapInterval(1);
    if (!win_sincronia) SDL_GL_SetSwapInterval(0);
    win_log("SDL: OpenGL %s (%s)", (const char *)glGetString(GL_VERSION), (const char *)glGetString(GL_RENDERER));
    glGenTextures(1, &immagine);
    imm_l = imm_h = 0; imm_filtro = -1;
    programma_nitido = 0;
    return 0;
}

/* Il rettangolo dove sta l'immagine del gioco, con le bande nere se la finestra ha altre proporzioni.
 * veri = 1: in pixel dell'immagine OpenGL; 0: in coordinate della finestra (quelle del mouse). */
static void area(int veri, int *x, int *y, int *l, int *h)
{
    int fl = gioco_l, fh = gioco_h;
    if (finestra) {
        if (veri) SDL_GL_GetDrawableSize(finestra, &fl, &fh); else SDL_GetWindowSize(finestra, &fl, &fh);
    }
    if (in_3d && rit_l > 0 && !rit_sospeso) {
        /* il ritaglio riempie la finestra con le sue proporzioni; l'immagine intera ci sta attorno */
        double s = (double)fl / rit_l < (double)fh / rit_h ? (double)fl / rit_l : (double)fh / rit_h;
        double ox = (fl - rit_l * s) / 2, oy = (fh - rit_h * s) / 2;    /* il ritaglio, dall'alto */
        *l = (int)(gioco_l * s + 0.5); *h = (int)(gioco_h * s + 0.5);
        *x = (int)(ox - rit_x * s + (ox - rit_x * s < 0 ? -0.5 : 0.5));
        double sopra = oy - rit_y * s;                                  /* bordo alto dell'immagine */
        *y = (int)floor((veri ? fh - sopra - gioco_h * s : sopra) + 0.5);
        return;
    }
    if ((long)fl * gioco_h > (long)fh * gioco_l) { *h = fh; *l = (int)((long)fh * gioco_l / gioco_h); }
    else { *l = fl; *h = (int)((long)fl * gioco_h / gioco_l); }
    *x = (fl - *l) / 2; *y = (fh - *h) / 2;
}

/* La parte visibile dell'immagine 3D, in pixel OpenGL: con il ritaglio, solo quello. */
static void area_visibile(int *x, int *y, int *l, int *h)
{
    area(1, x, y, l, h);
    if (!in_3d || rit_l <= 0 || rit_sospeso) return;
    int fl, fh;
    SDL_GL_GetDrawableSize(finestra, &fl, &fh);
    double s = (double)fl / rit_l < (double)fh / rit_h ? (double)fl / rit_l : (double)fh / rit_h;
    *l = (int)(rit_l * s + 0.5); *h = (int)(rit_h * s + 0.5);
    *x = (fl - *l) / 2; *y = (fh - *h) / 2;
}
void win_gl_visibile(int *x, int *y, int *l, int *h) { area_visibile(x, y, l, h); }

/* win_gl_ritaglio_mouse_intero(1): il programma disegna già i suoi 2D (cursore, pulsanti) schiacciati dentro il
 * ritaglio, e le sue coordinate del mouse restano quelle dell'immagine intera. Allora la parte di finestra che
 * mostra il ritaglio vale per il mouse tutta l'immagine del programma: il cursore disegnato segue quello vero e
 * arriva fino ai bordi. Con 0 (sempre, finora) il mouse segue l'immagine 3D com'è sullo schermo. */
static int rit_mouse_intero;
void win_gl_ritaglio_mouse_intero(int si) { rit_mouse_intero = si; }

static void mouse_nel_gioco(int fx, int fy)
{
    int x, y, l, h;
    if (rit_mouse_intero && in_3d && rit_l > 0 && !rit_sospeso && finestra) {
        int fl, fh;
        SDL_GetWindowSize(finestra, &fl, &fh);
        double s = (double)fl / rit_l < (double)fh / rit_h ? (double)fl / rit_l : (double)fh / rit_h;
        l = (int)(rit_l * s + 0.5); h = (int)(rit_h * s + 0.5);
        x = (fl - l) / 2; y = (fh - h) / 2;
    } else area(0, &x, &y, &l, &h);
    if (l <= 0 || h <= 0) return;
    win_mouse_x = (fx - x) * gioco_l / l; win_mouse_y = (fy - y) * gioco_h / h;
    win_mouse_x = win_mouse_x < 0 ? 0 : win_mouse_x >= gioco_l ? gioco_l - 1 : win_mouse_x;
    win_mouse_y = win_mouse_y < 0 ? 0 : win_mouse_y >= gioco_h ? gioco_h - 1 : win_mouse_y;
}
static void pulisci_bande(void)
{
    int fl, fh;
    SDL_GL_GetDrawableSize(finestra, &fl, &fh);
    glDisable(GL_SCISSOR_TEST);
    glViewport(0, 0, fl, fh);
    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
}

/* --- immagini al secondo: contatore (--mostra-fps), limite (--fps-max), sincronia (--sincronia) --- */
/* Cifre e lettere da 5x7 punti, una riga per byte (bit 4 = colonna di sinistra). */
static const uint8_t caratteri[][7] = {
    { 14, 17, 19, 21, 25, 17, 14 }, { 4, 12, 4, 4, 4, 4, 14 }, { 14, 17, 1, 2, 4, 8, 31 }, { 31, 2, 4, 2, 1, 17, 14 },
    { 2, 6, 10, 18, 31, 2, 2 }, { 31, 16, 30, 1, 1, 17, 14 }, { 6, 8, 16, 30, 17, 17, 14 }, { 31, 1, 2, 4, 8, 8, 8 },
    { 14, 17, 17, 14, 17, 17, 14 }, { 14, 17, 17, 15, 1, 2, 12 },
    { 6, 8, 8, 28, 8, 8, 8 },          /* f */
    { 0, 0, 30, 17, 30, 16, 16 },      /* p */
    { 0, 0, 15, 16, 14, 1, 30 },       /* s */
};
static double fps_ora;                         /* immagini al secondo nell'ultimo secondo */
static unsigned fps_conta, fps_3d_conta;
static Uint64 fps_inizio, prossima_immagine, ultimo_rapporto;

/* --- gamma (--gamma) ------------------------------------------------------------------------------
 * Le schede 3dfx correggevano l'immagine in uscita con una tabella: uscita = ingresso^(1/gamma), con
 * gamma 1,3 se il programma non chiedeva altro (1,7 sulle prime Voodoo). Bianco e nero restano dove
 * sono, i toni scuri si schiariscono. Qui si fa lo stesso sull'immagine 3D finita: la si copia in una
 * texture e la si ridisegna con uno shader. Con gamma 1 non si fa niente. */
static GLuint gamma_programma, gamma_tex;
static GLint u_gamma_esp;
static int gamma_l, gamma_h, gamma_provato;
static const char *fs_gamma =
    "#version 120\n"
    "uniform sampler2D tex; uniform float esp; varying vec2 tc;\n"
    "void main() { gl_FragColor = vec4(pow(texture2D(tex, tc).rgb, vec3(esp)), 1.0); }\n";

static void gamma_applica(void)
{
    if (win_gamma > 0.995 && win_gamma < 1.005) return;
#ifdef WINFINTO_GL1
    return;                                       /* senza shader la gamma la fa lo strato 3D, sui colori */
#endif
    if (!gamma_provato) {
        GLuint v = glCreateShader(GL_VERTEX_SHADER), f = glCreateShader(GL_FRAGMENT_SHADER), p = glCreateProgram();
        GLint ok = 0;
        gamma_provato = 1;
        glShaderSource(v, 1, &vs_nitido, NULL); glCompileShader(v);
        glShaderSource(f, 1, &fs_gamma, NULL); glCompileShader(f);
        glAttachShader(p, v); glAttachShader(p, f); glLinkProgram(p);
        glGetProgramiv(p, GL_LINK_STATUS, &ok);
        if (!ok) { win_log("SDL: gamma non disponibile: l'immagine resta com'e'"); return; }
        gamma_programma = p;
        u_gamma_esp = glGetUniformLocation(p, "esp");
        glGenTextures(1, &gamma_tex);
        win_log("SDL: gamma %.2f sull'immagine 3D", win_gamma);
    }
    if (!gamma_programma) return;
    int fl, fh;
    GLint programma = 0, unita = 0, texture = 0;
    SDL_GL_GetDrawableSize(finestra, &fl, &fh);
    glGetIntegerv(GL_CURRENT_PROGRAM, &programma);
    glGetIntegerv(GL_ACTIVE_TEXTURE, &unita);
    glPushAttrib(GL_ALL_ATTRIB_BITS);
    glActiveTexture(GL_TEXTURE0);
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &texture);
    glBindTexture(GL_TEXTURE_2D, gamma_tex);
    if (fl != gamma_l || fh != gamma_h) {
        glCopyTexImage2D(GL_TEXTURE_2D, 0, GL_RGB, 0, 0, fl, fh, 0);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        gamma_l = fl; gamma_h = fh;
    } else glCopyTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 0, 0, fl, fh);
    glDisable(GL_DEPTH_TEST); glDisable(GL_ALPHA_TEST); glDisable(GL_FOG); glDisable(GL_BLEND);
    glDisable(GL_CULL_FACE); glDisable(GL_SCISSOR_TEST);
    glColorMask(1, 1, 1, 1);
    glViewport(0, 0, fl, fh);
    glUseProgram(gamma_programma);
    glUniform1f(u_gamma_esp, (float)(1.0 / win_gamma));
    glBegin(GL_QUADS);
    glTexCoord2f(0, 0); glVertex2f(-1, -1);
    glTexCoord2f(1, 0); glVertex2f(1, -1);
    glTexCoord2f(1, 1); glVertex2f(1, 1);
    glTexCoord2f(0, 1); glVertex2f(-1, 1);
    glEnd();
    glBindTexture(GL_TEXTURE_2D, (GLuint)texture);
    glPopAttrib();
    glActiveTexture((GLenum)unita);
    glUseProgram((GLuint)programma);
}

static void disegna_fps(void)
{
    char testo[16];
    int fl, fh;
    snprintf(testo, sizeof testo, "%d fps", (int)(fps_ora + 0.5));
    SDL_GL_GetDrawableSize(finestra, &fl, &fh);
    int punto = fh / 240 > 2 ? fh / 240 : 2, x0 = punto * 4, y0 = punto * 4;
    GLint programma = 0, unita = 0;
    glGetIntegerv(GL_CURRENT_PROGRAM, &programma);
    glGetIntegerv(GL_ACTIVE_TEXTURE, &unita);
    glPushAttrib(GL_ALL_ATTRIB_BITS);
    glMatrixMode(GL_PROJECTION); glPushMatrix(); glLoadIdentity(); glOrtho(0, fl, fh, 0, -1, 1);
    glMatrixMode(GL_MODELVIEW); glPushMatrix(); glLoadIdentity();
    glUseProgram(0);
    glActiveTexture(GL_TEXTURE0);
    glDisable(GL_TEXTURE_2D); glDisable(GL_DEPTH_TEST); glDisable(GL_ALPHA_TEST); glDisable(GL_FOG);
    glDisable(GL_CULL_FACE); glDisable(GL_SCISSOR_TEST); glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glDepthMask(GL_TRUE); glColorMask(1, 1, 1, 1);
    glViewport(0, 0, fl, fh);
    int larghezza = (int)strlen(testo) * 6 * punto;
    glBegin(GL_QUADS);
    glColor4f(0, 0, 0, 0.6f);                 /* fondo scuro */
    glVertex2i(x0 - punto * 2, y0 - punto * 2); glVertex2i(x0 + larghezza + punto, y0 - punto * 2);
    glVertex2i(x0 + larghezza + punto, y0 + 9 * punto); glVertex2i(x0 - punto * 2, y0 + 9 * punto);
    glColor4f(1, 1, 0.3f, 1);
    for (int i = 0; testo[i]; i++) {
        int c = testo[i] >= '0' && testo[i] <= '9' ? testo[i] - '0' : testo[i] == 'f' ? 10 : testo[i] == 'p' ? 11 : testo[i] == 's' ? 12 : -1;
        if (c < 0) continue;
        for (int r = 0; r < 7; r++)
            for (int k = 0; k < 5; k++)
                if (caratteri[c][r] >> (4 - k) & 1) {
                    int x = x0 + (i * 6 + k) * punto, y = y0 + r * punto;
                    glVertex2i(x, y); glVertex2i(x + punto, y); glVertex2i(x + punto, y + punto); glVertex2i(x, y + punto);
                }
    }
    glEnd();
    glMatrixMode(GL_PROJECTION); glPopMatrix();
    glMatrixMode(GL_MODELVIEW); glPopMatrix();
    glPopAttrib();
    glActiveTexture((GLenum)unita);
    glUseProgram((GLuint)programma);
}

/* Mostra l'immagine finita: contatore, limite e scambio. tre_d: viene da uno strato 3D. */
static void salva_fotogramma_3d(void);

static void presenta(int tre_d)
{
    if (tre_d) win_immagine_3d();                 /* --fps-finti: l'orologio del programma fa un passo */
    Uint64 frequenza = SDL_GetPerformanceFrequency(), ora = SDL_GetPerformanceCounter();
    if (!fps_inizio) fps_inizio = ultimo_rapporto = ora;
    if (ora - fps_inizio >= frequenza) {
        fps_ora = fps_conta * (double)frequenza / (double)(ora - fps_inizio);
        fps_conta = 0; fps_inizio = ora;
    }
    /* nel registro, ogni 10 secondi di 3D: quante immagini al secondo */
    if (tre_d && ++fps_3d_conta && ora - ultimo_rapporto >= 10 * frequenza) {
        win_log("SDL: 3D a %.0f immagini al secondo%s", fps_3d_conta * (double)frequenza / (double)(ora - ultimo_rapporto),
                win_fps_max > 0 ? " (con il limite)" : "");
        fps_3d_conta = 0; ultimo_rapporto = ora;
    } else if (!tre_d) { fps_3d_conta = 0; ultimo_rapporto = ora; }
    if (win_fps_mostra && tre_d) disegna_fps();
    if (tre_d) { antialias_finisci(); gamma_applica(); salva_fotogramma_3d(); }
    if (win_fps_max > 0 && tre_d) {
        /* aspetta il momento dell'immagine: prima dormendo, l'ultimo millisecondo contando */
        Uint64 periodo = frequenza / (Uint64)win_fps_max;
        if (!prossima_immagine || ora > prossima_immagine + periodo) prossima_immagine = ora;
        while ((ora = SDL_GetPerformanceCounter()) < prossima_immagine) {
            Uint64 resta_ms = (prossima_immagine - ora) * 1000 / frequenza;
            if (resta_ms > 1) SDL_Delay((Uint32)(resta_ms - 1));
        }
        prossima_immagine += periodo;
    }
    SDL_GL_SwapWindow(finestra);
#ifdef __EMSCRIPTEN__
    os_web_fotogramma(tre_d);                     /* il browser mostra l'immagine solo ora */
#endif
    fps_conta++;
    if (tre_d) {                                  /* bande nere pulite anche per l'immagine dopo */
        antialias_inizia();
        glPushAttrib(GL_SCISSOR_BIT | GL_COLOR_BUFFER_BIT);
        glDisable(GL_SCISSOR_TEST);
        glClearColor(0, 0, 0, 1);
        glClear(GL_COLOR_BUFFER_BIT);
        glPopAttrib();
    }
}

int win_gl_inizia3d(int larghezza, int altezza)
{
    if (prepara_finestra(larghezza, altezza)) return -1;
    if (gioco_l != larghezza || gioco_h != altezza) {
        gioco_l = larghezza; gioco_h = altezza;
        if (!(SDL_GetWindowFlags(finestra) & SDL_WINDOW_FULLSCREEN_DESKTOP)) { int l = larghezza, h = altezza; dimensioni(&l, &h); SDL_SetWindowSize(finestra, l, h); }
    }
    in_3d = 1;
    imm_l = imm_h = 0;                    /* al ritorno al 2D la texture va rifatta */
    win_log("SDL: schermo 3D %dx%d", larghezza, altezza);
    antialias_inizia();
    return 0;
}
void win_gl_area(int *x, int *y, int *l, int *h) { area(1, x, y, l, h); }
void (*win_gl_svuota)(void);
void (*win_gl_descrivi)(void);                 /* F11: lo strato 3D scrive nel registro com'è fatta la prossima immagine */
void win_gl_fine3d(void) { in_3d = 0; if (aa_attivo) { glBindFramebuffer(GL_FRAMEBUFFER, 0); aa_attivo = 0; } }

static void salva_fotogramma_3d(void)
{
    /* al massimo uno al secondo, dall'immagine appena finita (prima dello scambio) */
    int x, y, l, h;
    Uint32 ora = SDL_GetTicks();
    char nome[1200];
    if (!win_opz.fotogrammi || fotogrammi_3d >= 300 || ora - ultimo_fotogramma_3d < 1000) return;
    ultimo_fotogramma_3d = ora;
    area_visibile(&x, &y, &l, &h);
    unsigned char *p = malloc((size_t)l * (size_t)h * 3);
    if (!p) return;
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadPixels(x, y, l, h, GL_RGB, GL_UNSIGNED_BYTE, p);
    snprintf(nome, sizeof nome, "%s/3d_%04u.ppm", win_opz.fotogrammi, fotogrammi_3d++);
    FILE *f = fopen(nome, "wb");
    if (f) {
        fprintf(f, "P6\n%d %d\n255\n", l, h);
        for (int r = h - 1; r >= 0; r--) fwrite(p + (size_t)r * (size_t)l * 3, 1, (size_t)l * 3, f);
        fclose(f);
        win_log("immagine 3D salvata in %s", nome);
    }
    free(p);
}
void win_gl_scambia(void)
{
    if (!finestra) return;
    presenta(1);
    win_eventi();
}

static void mostra_ora(void)
{
    if (!video_pronto || !attesa.c_e || in_3d) return;
    attesa.c_e = 0;
    ultima_mostra = tic();
    if (attesa.bit != 16) {
        static int detto;
        if (!detto++) win_log("SDL: schermo a %d bit non ancora mostrato (solo 16)", attesa.bit);
        return;
    }
    if (prepara_finestra(attesa.l, attesa.h)) return;
    if (imm_l != attesa.l || imm_h != attesa.h) {       /* il programma ha cambiato risoluzione */
        imm_l = attesa.l; imm_h = attesa.h;
        if (gioco_l != imm_l || gioco_h != imm_h) {
            gioco_l = imm_l; gioco_h = imm_h;
            if (!(SDL_GetWindowFlags(finestra) & SDL_WINDOW_FULLSCREEN_DESKTOP)) { int l = imm_l, h = imm_h; dimensioni(&l, &h); SDL_SetWindowSize(finestra, l, h); }
            win_log("SDL: schermo %dx%d", imm_l, imm_h);
        }
        glBindTexture(GL_TEXTURE_2D, immagine);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB, imm_l, imm_h, 0, GL_RGB, GL_UNSIGNED_SHORT_5_6_5, NULL);
        imm_filtro = -1;
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    }
    /* stato OpenGL pulito: uno strato 3D può averlo cambiato */
    glUseProgram(0);
    glDisable(GL_DEPTH_TEST); glDisable(GL_BLEND); glDisable(GL_ALPHA_TEST); glDisable(GL_CULL_FACE);
    pulisci_bande();
    int x, y, l, h;
    area(1, &x, &y, &l, &h);
    glViewport(x, y, l, h);
    glActiveTexture(GL_TEXTURE0);
    glEnable(GL_TEXTURE_2D);
    glBindTexture(GL_TEXTURE_2D, immagine);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 2);
    glPixelStorei(GL_UNPACK_ROW_LENGTH, attesa.passo / 2);
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, imm_l, imm_h, GL_RGB, GL_UNSIGNED_SHORT_5_6_5, P(attesa.pixel));
    glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
    if (imm_filtro != win_filtro_2d) {          /* --filtro-2d: pixel, nitido, morbido */
        GLenum f = win_filtro_2d == WIN_FILTRO_PIXEL ? GL_NEAREST : GL_LINEAR;
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, f);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, f);
        imm_filtro = win_filtro_2d;
    }
#ifndef WINFINTO_GL1
    if (win_filtro_2d == WIN_FILTRO_NITIDO && !programma_nitido) programma_nitido = compila_nitido();
#endif
    if (win_filtro_2d == WIN_FILTRO_NITIDO && programma_nitido) {
        glUseProgram(programma_nitido);
        glUniform2f(u_nitido_dim, (float)imm_l, (float)imm_h);
        float sx = (float)(l / imm_l), sy = (float)(h / imm_h);
        glUniform2f(u_nitido_scala, sx < 1 ? 1 : sx, sy < 1 ? 1 : sy);
    }
    glColor4f(1, 1, 1, 1);
    glBegin(GL_QUADS);
    glTexCoord2f(0, 0); glVertex2f(-1, 1);
    glTexCoord2f(1, 0); glVertex2f(1, 1);
    glTexCoord2f(1, 1); glVertex2f(1, -1);
    glTexCoord2f(0, 1); glVertex2f(-1, -1);
    glEnd();
    glDisable(GL_TEXTURE_2D);
    glUseProgram(0);
    presenta(0);
}

void win_schermo_dimentica(uint32_t pixel) { if (attesa.pixel == pixel) { attesa.pixel = 0; attesa.c_e = 0; } }

void win_schermo_mostra(uint32_t pixel, int larghezza, int altezza, int passo, int bit)
{
    attesa.pixel = pixel; attesa.l = larghezza; attesa.h = altezza; attesa.passo = passo; attesa.bit = bit; attesa.c_e = 1;
    /* al massimo un centinaio di immagini al secondo: chi disegna a pezzi chiama molto più spesso.
     * L'ultima non va persa: la mostra win_eventi() appena passato il tempo. */
    if (tic() - ultima_mostra >= 10) mostra_ora();
    win_eventi();
}

static void tasto(SDL_Scancode sc, int giu, int ripetuto)
{
    for (unsigned k = 0; k < sizeof tasti / sizeof tasti[0]; k++) {
        if (tasti[k].sdl != sc) continue;
        uint8_t vk = tasti[k].vk, dik = tasti[k].dik;
        win_tasti_vk[vk] = win_tasti_dik[dik] = (uint8_t)giu;
        if (giu) win_tasti_premuti[vk] = 1;
        if (vk >= 0x10 && vk <= 0x12) {               /* Maiusc, Ctrl, Alt: anche VK_LSHIFT... VK_RMENU */
            int destro = sc == SDL_SCANCODE_RSHIFT || sc == SDL_SCANCODE_RCTRL || sc == SDL_SCANCODE_RALT;
            uint8_t lato = (uint8_t)(0xa0 + (vk - 0x10) * 2 + destro);
            win_tasti_vk[lato] = (uint8_t)giu;
            if (giu) win_tasti_premuti[lato] = 1;
            win_tasti_vk[vk] = win_tasti_vk[0xa0 + (vk - 0x10) * 2] | win_tasti_vk[0xa1 + (vk - 0x10) * 2];
        }
        uint32_t h = win_finestra_principale(), l = 1 | (uint32_t)(dik & 0x7f) << 16 | (dik & 0x80 ? 1u << 24 : 0);
        if (!h) return;
        if (giu) {
            win_accoda_messaggio(h, WM_KEYDOWN, vk, l | (ripetuto ? 1u << 30 : 0));
            /* i tasti che Windows traduce in un carattere anche senza testo */
            if (vk == 0x0d || vk == 0x1b || vk == 0x08 || vk == 0x09) win_accoda_messaggio(h, WM_CHAR, vk, l);
        } else win_accoda_messaggio(h, WM_KEYUP, vk, l | 0xc0000000u);
        return;
    }
}

/* --- menu durante il gioco (Tab, o il tasto Guide del pad) ------------------------------------ */
static int nel_menu;

/* Alt+Invio: schermo intero sì o no. Cambia anche l'impostazione (e il file), così il menu la mostra
 * giusta e, alla chiusura del menu, la finestra resta com'è invece di tornare alla scelta di prima. */
void win_sdl_cambia_schermo_intero(SDL_Window *w)
{
    if (!w) return;
    win_schermo_intero = !(SDL_GetWindowFlags(w) & SDL_WINDOW_FULLSCREEN_DESKTOP);
    SDL_SetWindowFullscreen(w, win_schermo_intero ? SDL_WINDOW_FULLSCREEN_DESKTOP : 0);
    win_imposta("schermo-intero", win_schermo_intero ? "si" : "no");
    win_salva_impostazioni();
    win_log("Alt+Invio: schermo intero %s", win_schermo_intero ? "sì" : "no");
}

/* Ferma il programma, fa `cosa` (il menu, una pagina del progetto) sulla finestra e lo fa ripartire
 * come se il tempo non fosse passato: suono in pausa, OpenGL e tasti rimessi com'erano. Rende quello
 * che rende `cosa`, o -1 se non si può (nel browser, senza finestra, o da dentro un'altra pagina). */
static int suono_acceso;                         /* 1: il suono non va in pausa (le schermate del progetto sono i menu del programma: la musica continua) */
static int fuori_dal_gioco(int (*cosa)(void *), void *dati, const char *nome)
{
    if (nel_menu || !finestra) return -1;
    nel_menu = 1;
    win_log("%s", nome);
    uint64_t inizio = win_orologio_us();
    if (audio && !suono_acceso) SDL_PauseAudioDevice(audio, 1);
    int n_tasti = 0;
    static Uint8 prima[SDL_NUM_SCANCODES];             /* i tasti tenuti quando il menu si apre */
    memcpy(prima, SDL_GetKeyboardState(&n_tasti), n_tasti < SDL_NUM_SCANCODES ? (size_t)n_tasti : sizeof prima);
    uint32_t pad_prima[WIN_PAD_MAX];                /* e i pulsanti del pad */
    memcpy(pad_prima, pad_grezzi, sizeof pad_prima);
    uint32_t tasti_prima[WIN_PAD_MAX][WIN_TASTI_VERI / 32] = { { 0 } };
    int croce_prima[WIN_PAD_MAX] = { 0 };
    for (int k = 0; k < WIN_PAD_MAX; k++) if (pad_aperti[k].j) tasti_veri(pad_aperti[k].j, tasti_prima[k], &croce_prima[k]);
#ifdef __EMSCRIPTEN__
    /* nel browser menu e pagine sono HTML sopra la tela: lo stato di WebGL non si tocca */
    int esito = cosa(dati);
#else
    if (win_gl_svuota) win_gl_svuota();          /* i triangoli raccolti dalla Glide, prima del menu */
    /* lo stato di OpenGL del programma (anche a metà di un'immagine 3D), per rimetterlo dopo */
    GLint programma = 0, fb_disegno = 0, fb_lettura = 0, attiva = 0;
    glGetIntegerv(GL_CURRENT_PROGRAM, &programma);
    glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &fb_disegno);
    glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &fb_lettura);
    glGetIntegerv(GL_ACTIVE_TEXTURE, &attiva);
    glPushAttrib(GL_ALL_ATTRIB_BITS);
    glPushClientAttrib(GL_CLIENT_ALL_ATTRIB_BITS);
    glMatrixMode(GL_TEXTURE); glPushMatrix();
    glMatrixMode(GL_PROJECTION); glPushMatrix();
    glMatrixMode(GL_MODELVIEW); glPushMatrix();
    glActiveTexture(GL_TEXTURE0);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glDisable(GL_MULTISAMPLE);
    int esito = cosa(dati);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, (GLuint)fb_disegno);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, (GLuint)fb_lettura);
    glMatrixMode(GL_TEXTURE); glPopMatrix();
    glMatrixMode(GL_PROJECTION); glPopMatrix();
    glMatrixMode(GL_MODELVIEW); glPopMatrix();
    glPopClientAttrib();
    glPopAttrib();
    glActiveTexture((GLenum)attiva);
    glUseProgram((GLuint)programma);
#endif
    /* i tasti lasciati nel menu si rilasciano; restano premuti quelli tenuti da prima del menu e
     * ancora giù (l'acceleratore, per esempio), non quelli usati nel menu (Esc per chiuderlo) */
    memset(win_tasti_vk, 0, sizeof win_tasti_vk);
    memset(win_tasti_dik, 0, sizeof win_tasti_dik);
    memset(win_tasti_premuti, 0, sizeof win_tasti_premuti);
    win_mouse_tasti = 0;
    SDL_PumpEvents();
    const Uint8 *stato = SDL_GetKeyboardState(NULL);
    for (unsigned k = 0; k < sizeof tasti / sizeof tasti[0]; k++)
        if (stato[tasti[k].sdl] && prima[tasti[k].sdl] && tasti[k].sdl != SDL_SCANCODE_TAB) tasto(tasti[k].sdl, 1, 0);
    SDL_FlushEvents(SDL_KEYDOWN, SDL_KEYUP);
    SDL_FlushEvents(SDL_MOUSEMOTION, SDL_MOUSEWHEEL);
    /* lo stesso per il pad: i pulsanti premuti nel menu (A per riprendere, la croce) il programma
     * non li vede finché non si lasciano; quelli tenuti da prima restano */
    if (pad_pronti) {
        aggiorna_pad();
        for (int k = 0; k < WIN_PAD_MAX; k++) if (pad_aperti[k].j) {
            pad_nascosti[k] |= pad_grezzi[k] & ~pad_prima[k];
            uint32_t ora[WIN_TASTI_VERI / 32]; int croce;
            tasti_veri(pad_aperti[k].j, ora, &croce);
            for (int w = 0; w < WIN_TASTI_VERI / 32; w++) tasti_nascosti[k][w] |= ora[w] & ~tasti_prima[k][w];
            croce_nascosta[k] |= croce & ~croce_prima[k];
            leggi_pad(k);
        }
    }
    for (int k = 0; k < WIN_PAD_MAX; k++)
        if (pad_nascosti[k]) win_log("Pad %d: pulsanti premuti nel menu, nascosti finché non si lasciano: 0x%x", k + 1, (unsigned)pad_nascosti[k]);
    SDL_FlushEvents(SDL_CONTROLLERBUTTONDOWN, SDL_CONTROLLERBUTTONUP);
    attesa.c_e = attesa.pixel != 0;               /* lo schermo 2D si ridisegna */
    imm_l = imm_h = 0;
    if (audio) SDL_PauseAudioDevice(audio, 0);
    win_pausa_us += win_orologio_us() - inizio;   /* per il programma il tempo non è passato */
    nel_menu = 0;
    return esito;
}

static int apri_menu(void *dati)
{
    (void)dati;
    int esci = win_menu_gioco();
    win_salva_impostazioni();
    win_strato_applica();
    if (esci) { win_log("Menu durante il gioco: uscita"); win_fine(0); }
    win_progetto_impostazioni_cambiate();
    return 0;
}
/* Il menu chiesto dal programma o dalla pagina: si apre al prossimo giro degli eventi, come con Tab. */
static volatile int menu_chiesto;
void win_apri_menu(void) { menu_chiesto = 1; }
typedef struct { const char *titolo, *sotto; const char *const *righe; int n_righe; const char *const *pulsanti; int n_pulsanti; } pagina_chiesta;
int win_menu_pagina(const char *titolo, const char *sotto, const char *const *righe, int n_righe, const char *const *pulsanti, int n_pulsanti);
#ifdef __EMSCRIPTEN__
#include <emscripten.h>
int win_web_pagina(const char *titolo, const char *sotto, const char *const *righe, int n_righe, const char *const *pulsanti, int n_pulsanti);
int win_web_ha_pagina(void);
EMSCRIPTEN_KEEPALIVE void web_apri_menu(void) { win_apri_menu(); }
#endif
static int apri_pagina(void *dati)
{
    pagina_chiesta *p = dati;
#ifdef __EMSCRIPTEN__
    return win_web_pagina(p->titolo, p->sotto, p->righe, p->n_righe, p->pulsanti, p->n_pulsanti);
#else
    int r = win_menu_pagina(p->titolo, p->sotto, p->righe, p->n_righe, p->pulsanti, p->n_pulsanti);
    if (r == -2) { win_log("Pagina: finestra chiusa, uscita"); win_fine(0); }
    return r;
#endif
}
/* Tab e Guide aprono il menu; nel browser solo se la pagina sa mostrarlo (HTML), se no Tab va al programma. */
static int menu_possibile(void)
{
#ifdef __EMSCRIPTEN__
    if (!win_web_ha_pagina()) return 0;
#endif
    return win_menu_in_gioco;
}
static void menu_durante_il_gioco(void)
{
    fuori_dal_gioco(apri_menu, NULL, "Menu durante il gioco");
}

int win_menu_schermata(win_schermata *s);
#ifdef __EMSCRIPTEN__
int win_web_schermata(win_schermata *s);
static int web_schermata(void *dati) { return win_web_schermata(dati); }
#else
static int apri_schermata(void *dati)
{
    int r = win_menu_schermata(dati);
    if (r == -2) { win_log("Schermata: finestra chiusa, uscita"); win_fine(0); }
    return r;
}
#endif
int win_schermata_mostra(win_schermata *s)
{
#ifdef __EMSCRIPTEN__
    if (!win_menu_tema || !win_web_ha_pagina()) return -1;
    if (s->ingresso) return s->indietro;         /* nel browser i volanti non si calibrano (per ora) */
    if (nel_menu) return web_schermata(s);       /* dentro il menu (un'azione del progetto): il gioco è già fermo */
    suono_acceso = 1;
    int r = fuori_dal_gioco(web_schermata, s, "Schermata del progetto");
    suono_acceso = 0;
    return r;
#else
    if (!win_menu_tema) return -1;
    if (nel_menu) return apri_schermata(s);      /* dentro il menu (un'azione del progetto): il gioco è già fermo */
    suono_acceso = 1;
    int r = fuori_dal_gioco(apri_schermata, s, "Schermata del progetto");
    suono_acceso = 0;
    return r;
#endif
}

int win_pagina(const char *titolo, const char *sotto, const char *const *righe, int n_righe, const char *const *pulsanti, int n_pulsanti)
{
    pagina_chiesta p = { titolo, sotto, righe, n_righe, pulsanti, n_pulsanti };
    return fuori_dal_gioco(apri_pagina, &p, "Pagina del progetto");
}

void win_eventi(void)
{
    SDL_Event e;
    Uint32 ora;
    if (!video_pronto) return;
    ora = tic();
    if (ora == ultimi_eventi) return;                    /* al massimo una volta al millisecondo */
    ultimi_eventi = ora;
    if (pad_pronti) muovi_pad_finto();               /* il pad finto va avanti anche se il programma non legge il pad */
    if (attesa.c_e && ora - ultima_mostra >= 10) mostra_ora();
    if (menu_chiesto && !nel_menu) { menu_chiesto = 0; if (menu_possibile()) menu_durante_il_gioco(); }
    while (SDL_PollEvent(&e)) {
        uint32_t h = win_finestra_principale();
        switch (e.type) {
        case SDL_QUIT:
            if (chiusure++ || !h) { win_log("Finestra chiusa due volte: esco."); win_fine(0); }
            win_log("Finestra chiusa: mando WM_CLOSE al programma (chiudere di nuovo per uscire comunque)");
            win_accoda_messaggio(h, WM_CLOSE, 0, 0);
            break;
        case SDL_KEYDOWN:
            if (e.key.keysym.scancode == SDL_SCANCODE_RETURN && (e.key.keysym.mod & KMOD_ALT)) {
                if (finestra && !e.key.repeat) win_sdl_cambia_schermo_intero(finestra);
                break;
            }
            if (e.key.keysym.scancode == SDL_SCANCODE_F11 && win_gl_descrivi) {
                if (!e.key.repeat) win_gl_descrivi();
                break;
            }
            if (e.key.keysym.scancode == SDL_SCANCODE_TAB && menu_possibile() && !nel_menu) {
                if (!e.key.repeat) menu_durante_il_gioco();
                break;
            }
            tasto(e.key.keysym.scancode, 1, e.key.repeat);
            break;
        case SDL_CONTROLLERBUTTONDOWN:
            if (e.cbutton.button == SDL_CONTROLLER_BUTTON_GUIDE && menu_possibile() && !nel_menu) menu_durante_il_gioco();
            break;
        case SDL_KEYUP:
            tasto(e.key.keysym.scancode, 0, 0);
            break;
        case SDL_TEXTINPUT:
            for (const unsigned char *p = (const unsigned char *)e.text.text; h && *p; p++) {
                uint32_t c = *p;
                if (c >= 0xc2 && c <= 0xc3 && p[1]) { c = (c & 3) << 6 | (p[1] & 0x3f); p++; }   /* lettere accentate */
                else if (c >= 0x80) continue;
                if (c >= 0x20) win_accoda_messaggio(h, WM_CHAR, c, 1);
            }
            break;
        case SDL_MOUSEMOTION:
            mouse_nel_gioco(e.motion.x, e.motion.y);
            if (h) win_accoda_messaggio(h, WM_MOUSEMOVE, (uint32_t)win_mouse_tasti, (uint32_t)win_mouse_y << 16 | ((uint32_t)win_mouse_x & 0xffff));
            break;
        case SDL_MOUSEBUTTONDOWN:
        case SDL_MOUSEBUTTONUP: {
            /* sinistro 0x201/0x202, destro 0x204/0x205, centrale 0x207/0x208; in wParam i tasti premuti */
            int giu = e.type == SDL_MOUSEBUTTONDOWN;
            int b = e.button.button == SDL_BUTTON_LEFT ? 0 : e.button.button == SDL_BUTTON_RIGHT ? 1 : e.button.button == SDL_BUTTON_MIDDLE ? 2 : -1;
            static const int maschera[3] = { 1, 2, 0x10 };
            if (b < 0) break;
            if (giu) win_mouse_tasti |= maschera[b]; else win_mouse_tasti &= ~maschera[b];
            win_tasti_vk[b == 0 ? 1 : b == 1 ? 2 : 4] = (uint8_t)giu;
            if (giu) win_tasti_premuti[b == 0 ? 1 : b == 1 ? 2 : 4] = 1;
            mouse_nel_gioco(e.button.x, e.button.y);
            if (h) win_accoda_messaggio(h, 0x201u + (uint32_t)b * 3 + (giu ? 0 : 1), (uint32_t)win_mouse_tasti,
                                        (uint32_t)win_mouse_y << 16 | ((uint32_t)win_mouse_x & 0xffff));
            break;
        }
        case SDL_JOYDEVICEADDED:
            apri_pad(e.jdevice.which);
            break;
        case SDL_JOYDEVICEREMOVED:
            chiudi_pad(e.jdevice.which);
            break;
        case SDL_WINDOWEVENT:
            if (e.window.event == SDL_WINDOWEVENT_SIZE_CHANGED || e.window.event == SDL_WINDOWEVENT_EXPOSED) attesa.c_e = attesa.pixel != 0;
            break;
        default:
            break;
        }
    }
    aggiorna_pad();
}

/* Il pad finto delle prove va avanti anche mentre il menu aspetta (per provare il menu con il pad). */
void win_sdl_pad_finto(void) { if (pad_pronti) muovi_pad_finto(); }
void win_sdl_aggiorna_pad(void) { aggiorna_pad(); }

/* --- per il menu iniziale (winfinto_menu.c) ----------------------------------------------------- */
int win_sdl_vk(int scancode)                    /* il codice di Windows (VK_) di un tasto di SDL, 0 se non lo conosciamo */
{
    for (unsigned k = 0; k < sizeof tasti / sizeof tasti[0]; k++) if ((int)tasti[k].sdl == scancode) return tasti[k].vk;
    return 0;
}
SDL_Window *win_sdl_finestra(int larghezza, int altezza)
{
    if (prepara_finestra(larghezza, altezza)) return NULL;
    return finestra;
}

/* Dopo il menu (e a ogni cambio nel menu): sincronia, schermo intero, forma, pad. */
void win_strato_applica(void)
{
    if (finestra) {
        if (win_sincronia) { if (SDL_GL_SetSwapInterval(-1) != 0) SDL_GL_SetSwapInterval(1); }
        else SDL_GL_SetSwapInterval(0);
        int intero = (SDL_GetWindowFlags(finestra) & SDL_WINDOW_FULLSCREEN_DESKTOP) != 0;
        if (intero != win_schermo_intero) SDL_SetWindowFullscreen(finestra, win_schermo_intero ? SDL_WINDOW_FULLSCREEN_DESKTOP : 0);
        /* La misura della finestra si tocca solo se cambia la forma: prima la si rimetteva a ogni voce
         * cambiata, e al primo clic nel menu la finestra (aperta a 800x600 o allargata a mano) tornava
         * alla misura del gioco, più piccola. Uscendo dallo schermo intero SDL rimette da sé la misura
         * che la finestra aveva prima. */
        double forma = win_formato_effettivo();
        if (forma != forma_applicata) {
            int l = gioco_l, h = gioco_h;
            if (!intero && !win_schermo_intero) {
                SDL_GetWindowSize(finestra, &l, &h);              /* stessa altezza, larghezza nuova */
                l = forma > 0 ? (int)(h * forma + 0.5) : (int)((long)h * gioco_l / gioco_h);
            } else dimensioni(&l, &h);                            /* misura per quando si esce */
            SDL_SetWindowSize(finestra, l, h);
        }
        forma_applicata = forma;
        static int fin_l = -1, fin_h = -1;      /* --finestra cambiata dal menu: la finestra prende la misura nuova */
        if (fin_l < 0) { fin_l = win_finestra_l; fin_h = win_finestra_h; }
        if (fin_l != win_finestra_l || fin_h != win_finestra_h) {
            int l = gioco_l, h = gioco_h;
            fin_l = win_finestra_l; fin_h = win_finestra_h;
            dimensioni(&l, &h);
            if (!win_schermo_intero) SDL_SetWindowSize(finestra, l, h);
        }
    }
    if (win_pad_spento) {
        for (int k = 0; k < WIN_PAD_MAX; k++) if (pad_aperti[k].j) chiudi_pad(pad_aperti[k].id);
    } else if (!pad_pronti) prepara_pad();
    else for (int k = 0; k < SDL_NumJoysticks(); k++) apri_pad(k);
}
