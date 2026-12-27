/* winfinto_glide_gl1.h — la parte di winfinto_glide.c che cambia con OpenGL 1.x senza shader
 * (WINFINTO_GL1, `winfinto.py costruisci --gl1`): stato, vertici e lotto. Incluso solo da lì.
 *
 * Serve dove gli shader non ci sono: un driver OpenGL 1.x a funzioni fisse, per esempio quello di
 * Pinedra GPU sul MiSTer. Che cosa cambia rispetto alla versione con lo shader:
 * - la combinazione dei colori della Voodoo diventa un ambiente di texture (GL_MODULATE, GL_REPLACE
 *   o GL_COMBINE). I termini senza texture si calcolano qui per vertice e passano come colore del
 *   vertice. Si coprono i casi "costante", "locale", "fattore x altro"; il resto si approssima con
 *   texture x colore e il registro lo dice una volta;
 * - una texture legata alla volta: il lotto si interrompe a ogni cambio di texture o di stato
 *   (con lo shader se ne legano 15 insieme);
 * - la nebbia a tabella passa come coordinata di nebbia (GL_FOG_COORDINATE, lineare da 0 a 1);
 * - la gamma (--gamma) non ha un passaggio finale: si applica alle texture quando si caricano, ai
 *   colori dei vertici, della nebbia e dello sfondo. Per texture x colore è lo stesso risultato,
 *   nelle fusioni è un'approssimazione;
 * - niente chiave di colore, niente texture invertite (grTexCombine), niente filtro "nitido".
 *
 * Con l'estensione GL_PND_window_vertices (Pinedra) i vertici passano come sono: x e y in pixel
 * della finestra, profondità e 1/w, senza matrici. La nebbia lì si calcola dalla distanza 1/(1/w),
 * cioè dal w della Glide: se la tabella del programma è un'esponenziale (guFogGenerateExp) si usa
 * GL_EXP con quella densità e i disegni restano sulla strada veloce del driver; con una tabella
 * qualsiasi si torna alla coordinata di nebbia. WINFINTO_GL1_FINESTRA=0 fa senza l'estensione.
 * (retro-tools, licenza MIT) */

#ifndef GL_WINDOW_VERTICES_PND
#define GL_WINDOW_VERTICES_PND 0x1D105
#endif
#define GL1_ORIGINE_BASSO 0x8CA1
#define GL1_ORIGINE_ALTO 0x8CA2

static int gl1_finestra;                        /* c'è GL_PND_window_vertices, e si usa */
static void (APIENTRY *gl1_origine)(GLenum);
static uint8_t gl1_gamma[256];                  /* da un colore al colore con la gamma */
static double gl1_gamma_di = -1;
static int gl1_neb_exp;                         /* la tabella della nebbia è 1 - e^(-densità * w) */
static float gl1_neb_densita;
static float gl1_x0, gl1_y0, gl1_sx, gl1_sy;    /* dal pixel del gioco al pixel della finestra */
static int gl1_serve, gl1_con_tex = -1;         /* i prossimi triangoli vogliono la texture; lo stato applicato ce l'ha */
static int gl1_neb_coord;                       /* la nebbia passa come coordinata (se no dalla distanza) */
static int gl1_acceso;                          /* vettori e vertici di finestra sono attivi */
static const vert_gl *gl1_puntati;              /* il vettore dato a OpenGL l'ultima volta */
enum { P_TUTTO, P_FATTORE, P_ALTRO, P_UNO, P_VERTICE };
static int gl1_p_rgb, gl1_p_alfa, gl1_p_diretto;    /* che cosa va nel colore del vertice */
static float gl1_cost[4];                       /* grConstantColorValue */
static int gl1_alfa_piena;                      /* poligono opaco disegnato con la fusione accesa: alfa dei vertici a 1 */
static unsigned gl1_c_tex, gl1_c_tex_opachi, gl1_c_stato, gl1_c_fusione;   /* lotti interrotti: per la texture, per lo stato, per la sola fusione */

static void gl1_tabella_gamma(void)
{
    double g = win_gamma > 0.2 && win_gamma < 5 ? win_gamma : 1;
    gl1_gamma_di = win_gamma;
    for (int k = 0; k < 256; k++) gl1_gamma[k] = (uint8_t)(255.0 * pow(k / 255.0, 1.0 / g) + 0.5);
}

static void gl1_texture_nuova(texture *t, uint32_t *rgba)
{
    /* i filtri PRIMA dell'immagine: senza mipmap un driver può mandarla dritta alla scheda */
    t->cs = st.clamp_s; t->ct = st.clamp_t; t->fmin = st.filtro_min != 0; t->fmag = st.filtro_mag;
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, t->fmin ? GL_LINEAR : GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, t->fmag ? GL_LINEAR : GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, t->cs ? GL_CLAMP_TO_EDGE : GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, t->ct ? GL_CLAMP_TO_EDGE : GL_REPEAT);
    if (gl1_gamma_di != win_gamma) gl1_tabella_gamma();
    if (gl1_gamma[128] != 128) {
        uint8_t *p = (uint8_t *)rgba;
        for (int i = 0; i < t->l * t->h; i++, p += 4) { p[0] = gl1_gamma[p[0]]; p[1] = gl1_gamma[p[1]]; p[2] = gl1_gamma[p[2]]; }
    }
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, t->l, t->h, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
    gl1_legata = t;                             /* è rimasta legata lei */
}

static void prepara_shader(void)
{
    static int fatto;
    if (fatto++) return;
    gl1_tabella_gamma();
    const char *e = getenv("WINFINTO_GL1_FINESTRA");
    if (!(e && e[0] == '0') && SDL_GL_ExtensionSupported("GL_PND_window_vertices")) {
        gl1_origine = (void (APIENTRY *)(GLenum))SDL_GL_GetProcAddress("glWindowOriginPND");
        gl1_finestra = gl1_origine != NULL;
    }
    win_log("Glide: OpenGL 1.x senza shader (%s), vertici %s", (const char *)glGetString(GL_RENDERER),
            gl1_finestra ? "di finestra (GL_PND_window_vertices)" : "moltiplicati per w");
}

/* La tabella della nebbia è un'esponenziale? Si cerca la densità dai valori di mezzo e si guarda lo scarto. */
static void gl1_nebbia_misura(void)
{
    double somma = 0; int n = 0, scarto = 0;
    for (int i = 0; i < 64; i++)
        if (st.nebbia[i] >= 16 && st.nebbia[i] <= 240) { somma += -log(1.0 - st.nebbia[i] / 255.0) / w_nebbia[i]; n++; }
    gl1_neb_exp = 0;
    if (n < 4) return;
    double d = somma / n;
    for (int i = 0; i < 64; i++) {
        int v = (int)(255.0 * (1.0 - exp(-d * w_nebbia[i])) + 0.5), s = v > st.nebbia[i] ? v - st.nebbia[i] : st.nebbia[i] - v;
        if (s > scarto) scarto = s;
    }
    gl1_neb_exp = scarto <= 4;
    gl1_neb_densita = (float)d;
    static float detta = -1;
    if (detta != gl1_neb_densita) {
        detta = gl1_neb_densita;
        win_log("Glide: tabella della nebbia %s (densita' %g, scarto massimo %d su 255)",
                gl1_neb_exp ? "esponenziale" : "non esponenziale: coordinata di nebbia", d, scarto);
    }
}

/* Le formule della Voodoo, per i termini che non toccano la texture (quella qui vale 1). */
static float gl1_fat(int f, float lo, float la, float aa)
{
    switch (f) {
    case 1: return lo; case 2: return aa; case 3: return la; case 4: case 5: case 8: return 1.0f;
    case 9: return 1.0f - lo; case 10: return 1.0f - aa; case 11: return 1.0f - la; default: return 0.0f;
    }
}
static float gl1_fn(int fn, float f, float lo, float la, float al)
{
    switch (fn) {
    case 0: return 0.0f; case 1: return lo; case 2: return la; case 3: return f * al; case 4: return f * al + lo;
    case 5: return f * al + la; case 6: return f * (al - lo); case 7: return f * (al - lo) + lo;
    case 8: return f * (al - lo) + la; case 9: return f * -lo + lo; case 16: return f * -lo + la; default: return lo;
    }
}
static const float gl1_uno[4] = { 1, 1, 1, 1 };
/* Dal colore del vertice (0-1) al colore da dare a OpenGL: quello che l'ambiente di texture si aspetta. */
static void gl1_primario(const float *it, float *out)
{
    const float *lo = st.c_loc == 1 ? gl1_cost : it;
    const float *al = st.c_alt == 2 ? gl1_cost : st.c_alt == 1 ? gl1_uno : it;
    float la = (st.a_loc == 1 ? gl1_cost : it)[3], aa = (st.a_alt == 2 ? gl1_cost : st.a_alt == 1 ? gl1_uno : it)[3];
    for (int k = 0; k < 3; k++) {
        float v;
        switch (gl1_p_rgb) {
        case P_TUTTO: v = gl1_fn(st.c_fn, gl1_fat(st.c_fat, lo[k], la, aa), lo[k], la, al[k]); if (st.c_inv) v = 1.0f - v; break;
        case P_FATTORE: v = gl1_fat(st.c_fat, lo[k], la, aa); break;
        case P_ALTRO: v = al[k]; break;
        case P_VERTICE: v = it[k]; break;
        default: v = 1.0f; break;
        }
        out[k] = v;
    }
    switch (gl1_p_alfa) {
    case P_TUTTO: out[3] = gl1_fn(st.a_fn, gl1_fat(st.a_fat, la, la, aa), la, la, aa); if (st.a_inv) out[3] = 1.0f - out[3]; break;
    case P_FATTORE: out[3] = gl1_fat(st.a_fat, la, la, aa); break;
    case P_ALTRO: out[3] = aa; break;
    case P_VERTICE: out[3] = it[3]; break;
    default: out[3] = 1.0f; break;
    }
}

static void gl1_non_previsto(const char *cosa)
{
    static int quante;
    if (quante++ < 12)
        win_log("Glide (OpenGL 1.x): %s non previsto senza shader (colore fn %d fat %d loc %d alt %d inv %d, alfa fn %d fat %d loc %d alt %d inv %d, "
                "texture %d%d%d%d): si approssima", cosa, st.c_fn, st.c_fat, st.c_loc, st.c_alt, st.c_inv, st.a_fn, st.a_fat, st.a_loc, st.a_alt, st.a_inv,
                st.t_rgb, st.t_alfa, st.t_inv_rgb, st.t_inv_alfa);
}

/* L'ambiente di texture per la combinazione di adesso (st), e che cosa mettere nel colore dei vertici.
 * Non tocca OpenGL: i triangoli si convertono quando arrivano e si disegnano dopo (vedi "il lotto"). */
static struct { GLint modo, s0, o0, s1, o1, amodo, as0, ao0, as1, ao1; int semplice; } gl1_amb;
static void gl1_classifica(int con_texture)
{
    colore(st.costante, gl1_cost);
    gl1_p_rgb = gl1_p_alfa = P_TUTTO;
    int modo_neb = st.nebbia_modo & 0xff;
    if (modo_neb == 2) gl1_nebbia_misura();
    gl1_neb_coord = modo_neb && !(modo_neb == 2 && gl1_neb_exp && gl1_finestra);
    if (con_texture) {
        /* che cosa dipende dalla texture: il fattore, l'"altro" */
        int usa_f = st.c_fn >= 3, usa_al = st.c_fn >= 3 && st.c_fn <= 8;
        int f_tex = usa_f && (st.c_fat == 4 || st.c_fat == 5 || st.c_fat == 12 || ((st.c_fat == 2 || st.c_fat == 10) && st.a_alt == 1));
        int al_tex = usa_al && st.c_alt == 1;
        int a_usa_f = st.a_fn >= 3, a_usa_al = st.a_fn >= 3 && st.a_fn <= 8;
        int af_tex = a_usa_f && (st.a_fat == 4 || st.a_fat == 12 || ((st.a_fat == 2 || st.a_fat == 10) && st.a_alt == 1));
        int aal_tex = a_usa_al && st.a_alt == 1;
        GLint modo = GL_REPLACE, s0 = GL_PRIMARY_COLOR, o0 = GL_SRC_COLOR, s1 = GL_PRIMARY_COLOR, o1 = GL_SRC_COLOR;
        GLint amodo = GL_REPLACE, as0 = GL_PRIMARY_COLOR, ao0 = GL_SRC_ALPHA, as1 = GL_PRIMARY_COLOR, ao1 = GL_SRC_ALPHA;
        if (st.t_rgb != 1 || st.t_alfa != 1 || st.t_inv_rgb || st.t_inv_alfa) gl1_non_previsto("grTexCombine");
        if (st.chiave_on) gl1_non_previsto("la chiave di colore");
        if (f_tex || al_tex) {
            GLint of = st.c_fat == 5 ? GL_SRC_COLOR : st.c_fat == 12 || st.c_fat == 10 ? GL_ONE_MINUS_SRC_ALPHA : GL_SRC_ALPHA;
            if (st.c_fn != 3 || st.c_inv) {
                gl1_non_previsto("la combinazione del colore");
                modo = GL_MODULATE; s0 = GL_TEXTURE; gl1_p_rgb = P_VERTICE;
            } else if (al_tex && !f_tex) {
                s0 = GL_TEXTURE;
                if (st.c_fat == 8) gl1_p_rgb = P_UNO;
                else { modo = GL_MODULATE; gl1_p_rgb = P_FATTORE; }
            } else if (!al_tex) { modo = GL_MODULATE; s0 = GL_TEXTURE; o0 = of; gl1_p_rgb = P_ALTRO; }
            else { modo = GL_MODULATE; s0 = GL_TEXTURE; s1 = GL_TEXTURE; o1 = of; gl1_p_rgb = P_UNO; }
        }
        if (af_tex || aal_tex) {
            GLint of = st.a_fat == 12 || st.a_fat == 10 ? GL_ONE_MINUS_SRC_ALPHA : GL_SRC_ALPHA;
            if (st.a_fn != 3 || st.a_inv) {
                gl1_non_previsto("la combinazione dell'alfa");
                amodo = GL_MODULATE; as0 = GL_TEXTURE; gl1_p_alfa = P_VERTICE;
            } else if (aal_tex && !af_tex) {
                as0 = GL_TEXTURE;
                if (st.a_fat == 8) gl1_p_alfa = P_UNO;
                else { amodo = GL_MODULATE; gl1_p_alfa = P_FATTORE; }
            } else if (!aal_tex) { amodo = GL_MODULATE; as0 = GL_TEXTURE; ao0 = of; gl1_p_alfa = P_ALTRO; }
            else { amodo = GL_MODULATE; as0 = GL_TEXTURE; as1 = GL_TEXTURE; ao1 = of; gl1_p_alfa = P_UNO; }
        }
        gl1_amb.modo = modo; gl1_amb.s0 = s0; gl1_amb.o0 = o0; gl1_amb.s1 = s1; gl1_amb.o1 = o1;
        gl1_amb.amodo = amodo; gl1_amb.as0 = as0; gl1_amb.ao0 = ao0; gl1_amb.as1 = as1; gl1_amb.ao1 = ao1;
        /* il caso di tutti i giorni: texture x colore */
        gl1_amb.semplice = modo == GL_MODULATE && amodo == GL_MODULATE && s0 == GL_TEXTURE && as0 == GL_TEXTURE && o0 == GL_SRC_COLOR
                           && ao0 == GL_SRC_ALPHA && s1 == GL_PRIMARY_COLOR && as1 == GL_PRIMARY_COLOR;
    }
    /* il colore del vertice passa com'è? (il caso di tutti i giorni: niente conti per vertice) */
    int rgb_dir = gl1_p_rgb == P_VERTICE || (gl1_p_rgb == P_FATTORE && st.c_fat == 1 && st.c_loc == 0)
                  || (gl1_p_rgb == P_TUTTO && st.c_fn == 1 && st.c_loc == 0 && !st.c_inv) || (gl1_p_rgb == P_ALTRO && st.c_alt == 0);
    int alfa_dir = gl1_p_alfa == P_VERTICE || (gl1_p_alfa == P_FATTORE && (st.a_fat == 1 || st.a_fat == 3) && st.a_loc == 0)
                   || (gl1_p_alfa == P_TUTTO && st.a_fn == 1 && st.a_loc == 0 && !st.a_inv) || (gl1_p_alfa == P_ALTRO && st.a_alt == 0);
    gl1_p_diretto = rgb_dir && alfa_dir;
}
static void gl1_ambiente(int con_texture)
{
    gl1_classifica(con_texture);
    if (!con_texture) { glDisable(GL_TEXTURE_2D); return; }
    glEnable(GL_TEXTURE_2D);
    if (gl1_amb.semplice) glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
    else {
        glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_COMBINE);
        glTexEnvi(GL_TEXTURE_ENV, GL_COMBINE_RGB, gl1_amb.modo);
        glTexEnvi(GL_TEXTURE_ENV, GL_SOURCE0_RGB, gl1_amb.s0); glTexEnvi(GL_TEXTURE_ENV, GL_OPERAND0_RGB, gl1_amb.o0);
        glTexEnvi(GL_TEXTURE_ENV, GL_SOURCE1_RGB, gl1_amb.s1); glTexEnvi(GL_TEXTURE_ENV, GL_OPERAND1_RGB, gl1_amb.o1);
        glTexEnvi(GL_TEXTURE_ENV, GL_COMBINE_ALPHA, gl1_amb.amodo);
        glTexEnvi(GL_TEXTURE_ENV, GL_SOURCE0_ALPHA, gl1_amb.as0); glTexEnvi(GL_TEXTURE_ENV, GL_OPERAND0_ALPHA, gl1_amb.ao0);
        glTexEnvi(GL_TEXTURE_ENV, GL_SOURCE1_ALPHA, gl1_amb.as1); glTexEnvi(GL_TEXTURE_ENV, GL_OPERAND1_ALPHA, gl1_amb.ao1);
    }
}

/* Vettori e vertici di finestra spenti: prima che disegni qualcun altro (menu, immagini 2D, contatore). */
static void gl1_spegni(void)
{
    if (!gl1_acceso) return;
    gl1_acceso = 0;
    glDisableClientState(GL_VERTEX_ARRAY); glDisableClientState(GL_COLOR_ARRAY);
    glDisableClientState(GL_TEXTURE_COORD_ARRAY); glDisableClientState(GL_FOG_COORDINATE_ARRAY);
    if (gl1_finestra) glDisable(GL_WINDOW_VERTICES_PND);
    glDisable(GL_FOG); glDisable(GL_ALPHA_TEST);
    gl1_puntati = NULL;
}

/* Lo stato di adesso (st, e attiva se con_texture) va in OpenGL. Si salta quello che è già così. */
static int gl1_estraneo = 1;                    /* OpenGL è stato toccato da altri: si rimette tutto */
static void gl1_applica(int con_texture)
{
    float c[4];
    int x, y, l, h, ar[8];
    win_gl_area(&ar[0], &ar[1], &ar[2], &ar[3]);
    win_gl_visibile(&ar[4], &ar[5], &ar[6], &ar[7]);
    if (!gl1_estraneo && con_texture == gl1_con_tex && !memcmp(&st, &applicato, sizeof st) && !memcmp(ar, area_applicata, sizeof ar)) {
        gl1_classifica(con_texture);            /* i conti per vertice seguono lo stato anche senza chiamate */
        return;
    }
    if (gl1_estraneo) { gl1_legata = NULL; gl1_puntati = NULL; gl1_acceso = 0; gl1_estraneo = 0; }
    applicato = st;
    gl1_con_tex = con_texture;
    memcpy(area_applicata, ar, sizeof ar);
    glUseProgram(0);
    glActiveTexture(GL_TEXTURE0);
    if (!gl1_acceso) {
        gl1_acceso = 1;
        glMatrixMode(GL_TEXTURE); glLoadIdentity();
        glMatrixMode(GL_PROJECTION); glLoadIdentity();
        glMatrixMode(GL_MODELVIEW); glLoadIdentity();
        glEnableClientState(GL_VERTEX_ARRAY); glEnableClientState(GL_COLOR_ARRAY);
        glDisable(GL_CULL_FACE); glDisable(GL_LIGHTING);
        glShadeModel(GL_SMOOTH);
        glColorMask(1, 1, 1, 1);
        if (gl1_finestra) {
            glEnable(GL_WINDOW_VERTICES_PND);
            gl1_origine(origine_basso ? GL1_ORIGINE_BASSO : GL1_ORIGINE_ALTO);
        }
    }
    gl1_ambiente(con_texture);
    if (con_texture) glEnableClientState(GL_TEXTURE_COORD_ARRAY); else glDisableClientState(GL_TEXTURE_COORD_ARRAY);
    if (st.test_fn == 7) glDisable(GL_ALPHA_TEST);
    else { glEnable(GL_ALPHA_TEST); glAlphaFunc(confronti[st.test_fn & 7], (float)(st.test_rif & 255) / 255.0f); }
    if (st.blend[0] == 4 && st.blend[1] == 0) glDisable(GL_BLEND);
    else { glEnable(GL_BLEND); glBlendFunc(fattore_blend(st.blend[0], 1), fattore_blend(st.blend[1], 0)); }
    if (st.prof_modo) { glEnable(GL_DEPTH_TEST); glDepthFunc(confronti[st.prof_fn & 7]); }
    else glDisable(GL_DEPTH_TEST);
    glDepthMask(st.prof_maschera ? GL_TRUE : GL_FALSE);
    /* nebbia */
    if (!(st.nebbia_modo & 0xff)) glDisable(GL_FOG);
    else {
        colore(st.nebbia_colore, c);
        for (int k = 0; k < 3; k++) c[k] = gl1_gamma[(int)(c[k] * 255.0f + 0.5f)] / 255.0f;
        c[3] = 1;
        glEnable(GL_FOG);
        glFogfv(GL_FOG_COLOR, c);
        if (!gl1_neb_coord) {
            glFogi(GL_FOG_COORDINATE_SOURCE, GL_FRAGMENT_DEPTH);
            glFogi(GL_FOG_MODE, GL_EXP);
            glFogf(GL_FOG_DENSITY, gl1_neb_densita);
        } else {
            glFogi(GL_FOG_COORDINATE_SOURCE, GL_FOG_COORDINATE);
            glFogi(GL_FOG_MODE, GL_LINEAR);
            glFogf(GL_FOG_START, 0.0f); glFogf(GL_FOG_END, 1.0f);
        }
    }
    if (gl1_neb_coord) glEnableClientState(GL_FOG_COORDINATE_ARRAY); else glDisableClientState(GL_FOG_COORDINATE_ARRAY);
    /* finestra e ritaglio */
    x = ar[0]; y = ar[1]; l = ar[2]; h = ar[3];
    glViewport(x, y, l, h);
    glEnable(GL_SCISSOR_TEST);
    int cx0 = st.clip[0], cy0 = st.clip[1], cx1 = st.clip[2], cy1 = st.clip[3];
    if (!origine_basso) { int t = alt - cy1; cy1 = alt - cy0; cy0 = t; }
    int sx = x + cx0 * l / larg, sy = y + cy0 * h / alt, sx1 = sx + (cx1 - cx0) * l / larg, sy1 = sy + (cy1 - cy0) * h / alt;
    if (sx < ar[4]) sx = ar[4];
    if (sy < ar[5]) sy = ar[5];
    if (sx1 > ar[4] + ar[6]) sx1 = ar[4] + ar[6];
    if (sy1 > ar[5] + ar[7]) sy1 = ar[5] + ar[7];
    glScissor(sx, sy, sx1 > sx ? sx1 - sx : 0, sy1 > sy ? sy1 - sy : 0);
}
/* per grBufferClear e simili: lo stato di adesso, subito */
static void applica_stato(int con_texture) { gl1_applica(con_texture && texture_serve()); sporco = 1; }

/* Dal pixel del gioco al pixel della finestra (per i vertici di finestra): cambia solo con la finestra. */
static void gl1_misura_finestra(void)
{
    int x, y, l, h, fl, fh;
    win_gl_area(&x, &y, &l, &h);
    SDL_GL_GetDrawableSize(SDL_GL_GetCurrentWindow(), &fl, &fh);
    gl1_sx = (float)l / (float)larg; gl1_sy = (float)h / (float)alt;
    gl1_x0 = (float)x; gl1_y0 = origine_basso ? (float)y : (float)(fh - (y + h));
}

static inline uint8_t gl1_byte(float v) { return v <= 0.0f ? 0 : v >= 255.0f ? 255 : (uint8_t)(v + 0.5f); }

static void vertice(uint32_t v, vert_gl *q)
{
    float x = MF32(v), y = MF32(v + 4), r = MF32(v + 12), g = MF32(v + 16), b = MF32(v + 20);
    float ooz = MF32(v + 24), a = MF32(v + 28), oow = MF32(v + 32);
    if (x > SNAP / 2) x -= SNAP;
    if (y > SNAP / 2) y -= SNAP;
    if (!(oow > 1e-12f)) oow = 1e-12f;
    float d;
    if (st.prof_modo == 2 || st.prof_modo == 4) d = 1.0f - (oow < 1.0f ? oow : 1.0f);      /* in w: lontano = 1 */
    else d = ooz / 65535.0f;                                                                 /* in z: il valore così com'è */
    if (d < 0) d = 0;
    if (d > 1) d = 1;
    q->neb = 0;
    if (gl1_neb_coord) {
        int modo = st.nebbia_modo & 0xff;
        q->neb = modo == 1 ? a / 255.0f : modo == 2 ? nebbia_di(1.0f / oow) : ooz / 65535.0f;
    }
    q->t0[0] = q->t0[1] = 0;
    if (gl1_serve) {
        float oow0 = MF32(v + 44);
        if (!(oow0 > 1e-12f)) oow0 = oow;
        q->t0[0] = MF32(v + 36) / oow0 * attiva->scala_s; q->t0[1] = MF32(v + 40) / oow0 * attiva->scala_t;
    }
    if (gl1_p_diretto) {
        q->col[0] = gl1_gamma[gl1_byte(r)]; q->col[1] = gl1_gamma[gl1_byte(g)]; q->col[2] = gl1_gamma[gl1_byte(b)]; q->col[3] = gl1_alfa_piena ? 255 : gl1_byte(a);
    } else {
        float it[4] = { r / 255.0f, g / 255.0f, b / 255.0f, a / 255.0f }, p[4];
        gl1_primario(it, p);
        q->col[0] = gl1_gamma[gl1_byte(p[0] * 255.0f)]; q->col[1] = gl1_gamma[gl1_byte(p[1] * 255.0f)];
        q->col[2] = gl1_gamma[gl1_byte(p[2] * 255.0f)]; q->col[3] = gl1_alfa_piena ? 255 : gl1_byte(p[3] * 255.0f);
    }
    if (gl1_finestra) {
        q->pos[0] = gl1_x0 + x * gl1_sx; q->pos[1] = gl1_y0 + y * gl1_sy; q->pos[2] = d; q->pos[3] = oow;
    } else {
        float w = 1.0f / oow, xn = 2.0f * x / larg - 1.0f, yn = 2.0f * y / alt - 1.0f;
        if (!origine_basso) yn = -yn;
        q->pos[0] = xn * w; q->pos[1] = yn * w; q->pos[2] = (2.0f * d - 1.0f) * w; q->pos[3] = w;
    }
}

static void gl1_punta(const vert_gl *q)
{
    if (gl1_puntati == q) return;
    gl1_puntati = q;
    glVertexPointer(4, GL_FLOAT, sizeof *q, q->pos);
    glColorPointer(4, GL_UNSIGNED_BYTE, sizeof *q, q->col);
    glTexCoordPointer(2, GL_FLOAT, sizeof *q, q->t0);
    glFogCoordPointer(GL_FLOAT, sizeof *q, &q->neb);
}

/* --- il lotto --------------------------------------------------------------------------------
 * Con una texture legata alla volta ogni cambio di texture è un disegno, e i giochi del tempo mandavano
 * i poligoni uno per uno nell'ordine della scena, non per texture: un disegno per poligono, migliaia per
 * immagine. Qui i triangoli non si disegnano quando arrivano. Si tengono in due gruppi:
 * - i "secchi": i poligoni opachi con la profondità (prova e scrittura), uno per texture. Fra loro
 *   l'ordine non conta (decide la profondità), quindi ogni texture si disegna una volta sola;
 * - i "tratti": tutti gli altri (trasparenti, ritagliati dall'alfa), nell'ordine in cui arrivano.
 * Quando serve (fine dell'immagine, cancellazione, un poligono senza profondità) escono prima i secchi e
 * poi i tratti. Un poligono opaco finisce così disegnato prima di un trasparente arrivato prima di lui:
 * se gli sta davanti il risultato è lo stesso, se gli sta dietro ora si vede attraverso (prima restava
 * nascosto). I poligoni senza prova di profondità (cielo, cruscotto) fanno da confine: niente li scavalca.
 * WINFINTO_GL1_ORDINE=0: niente secchi, tutto nell'ordine del programma (per confronto). */
typedef struct { texture *tex; vert_gl *v; int n, max; } gl1_secchio;
typedef struct { stato_glide st; texture *tex; int serve, primo, n; } gl1_tratto;
#define GL1_SECCHI 1024
static gl1_secchio gl1_secchi[GL1_SECCHI];
static int gl1_n_secchi, gl1_nei_secchi;        /* secchi in uso, vertici in tutto */
static stato_glide gl1_secchi_st;               /* lo stato dei poligoni nei secchi (uno solo) */
static int gl1_secchi_serve;
static gl1_tratto *gl1_tratti;
static int gl1_n_tratti, gl1_max_tratti;
static vert_gl *gl1_fuori;                      /* tutto in fila, per il disegno */
static int gl1_max_fuori;
static gl1_secchio *gl1_dove;                   /* dove va il prossimo triangolo: un secchio, o NULL = i tratti */
static int gl1_senza_prof = -1;                 /* l'ultimo poligono era senza prova di profondità */
static int gl1_ordine = -1;

static void gl1_lega(texture *t, const stato_glide *s)
{
    int fmin = s->filtro_min != 0;
    int cambia = t->cs != s->clamp_s || t->ct != s->clamp_t || t->fmin != fmin || t->fmag != s->filtro_mag;
    if (t != gl1_legata) { glBindTexture(GL_TEXTURE_2D, t->gl); gl1_legata = t; }
    if (cambia) {
        t->cs = s->clamp_s; t->ct = s->clamp_t; t->fmin = fmin; t->fmag = s->filtro_mag;
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, s->clamp_s ? GL_CLAMP_TO_EDGE : GL_REPEAT);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, s->clamp_t ? GL_CLAMP_TO_EDGE : GL_REPEAT);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, fmin ? GL_LINEAR : GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, s->filtro_mag ? GL_LINEAR : GL_NEAREST);
    }
}

/* Disegna tutto quello che è stato raccolto: i secchi, poi i tratti. */
static void lotto_svuota(void)
{
    if (!gl1_nei_secchi && !n_lotto) return;
    int tutti = gl1_nei_secchi + n_lotto, k = 0;
    if (tutti > gl1_max_fuori) {
        gl1_max_fuori = tutti + tutti / 2 + 3072;
        gl1_fuori = realloc(gl1_fuori, (size_t)gl1_max_fuori * sizeof *gl1_fuori);
        if (!gl1_fuori) win_errore("Glide: memoria finita per i triangoli");
        gl1_puntati = NULL;
    }
    stato_glide tenuto = st;
    texture *era = attiva;
    int primo_vettori = 1;
    for (int i = 0; i < gl1_n_secchi; i++) {
        gl1_secchio *b = &gl1_secchi[i];
        if (!b->n) continue;
        memcpy(gl1_fuori + k, b->v, (size_t)b->n * sizeof *b->v);
        st = gl1_secchi_st; attiva = b->tex;
        gl1_applica(gl1_secchi_serve);
        if (primo_vettori) { gl1_punta(gl1_fuori); primo_vettori = 0; }
        if (gl1_secchi_serve) gl1_lega(b->tex, &st);
        glDrawArrays(GL_TRIANGLES, k, b->n);
        conta_disegni++;
        k += b->n; b->n = 0;
    }
    if (n_lotto) memcpy(gl1_fuori + k, lotto, (size_t)n_lotto * sizeof *lotto);
    for (int i = 0; i < gl1_n_tratti; i++) {
        gl1_tratto *tr = &gl1_tratti[i];
        st = tr->st; attiva = tr->tex;
        gl1_applica(tr->serve);
        if (primo_vettori) { gl1_punta(gl1_fuori); primo_vettori = 0; }
        if (tr->serve) gl1_lega(tr->tex, &st);
        glDrawArrays(GL_TRIANGLES, k + tr->primo, tr->n);
        conta_disegni++;
    }
    st = tenuto; attiva = era;
    gl1_n_secchi = gl1_nei_secchi = gl1_n_tratti = n_lotto = 0;
    sporco = 1;                                 /* i conti per vertice tornano allo stato del programma */
}

static void lotto_aggiungi(const vert_gl *q)
{
    gl1_secchio *b = gl1_dove;
    if (b) {
        if (b->n == b->max) {
            b->max = b->max ? b->max * 2 : 96;
            b->v = realloc(b->v, (size_t)b->max * sizeof *b->v);
            if (!b->v) win_errore("Glide: memoria finita per i triangoli");
        }
        b->v[b->n++] = *q;
        gl1_nei_secchi++;
        return;
    }
    if (n_lotto == max_lotto) {
        max_lotto = max_lotto ? max_lotto * 2 : 4096;
        lotto = realloc(lotto, (size_t)max_lotto * sizeof *lotto);
        if (!lotto) win_errore("Glide: memoria finita per i triangoli");
    }
    lotto[n_lotto++] = *q;
    gl1_tratti[gl1_n_tratti - 1].n++;
}

/* Prima che disegni qualcun altro: i triangoli raccolti escono e OpenGL torna "normale". */
static void gl1_lascia(void)
{
    lotto_svuota();
    gl1_spegni();
    gl1_estraneo = 1;
    gl1_con_tex = -1;
    if (gl1_gamma_di != win_gamma) {            /* gamma cambiata dal menu: le texture si rifanno */
        uint32_t ind = attiva ? attiva->ind : 0, info[4] = { 0, 0, 0, 0 };
        int c_era = attiva != NULL;
        if (attiva) memcpy(info, attiva->info, sizeof info);
        gl1_tabella_gamma();
        scarta_texture(0, MEMORIA_TEXTURE);
        if (c_era) attiva = trova_texture(ind, info);
    }
}

/* Un poligono opaco (fusione 1, 0) fra poligoni trasparenti (alfa, 1 - alfa) con la stessa texture e lo stesso
 * stato: se il suo alfa finale può valere 1 (texture senza alfa, o nessuna; alfa dei vertici messo a 1 da noi),
 * con la fusione accesa viene lo stesso colore, e resta nel tratto dei trasparenti. */
static int gl1_opaco_come_trasparente(const stato_glide *di_prima)
{
    if (!(st.blend[0] == 4 && st.blend[1] == 0 && di_prima->blend[0] == 1 && di_prima->blend[1] == 5)) return 0;
    if (gl1_serve) {
        int f = (int)attiva->info[3];
        if (f != 0x0 && f != 0x1 && f != 0x3 && f != 0xa) return 0;      /* formati con l'alfa */
        if (st.a_fn != 3 && st.a_fn != 1) return 0;                      /* alfa = fattore x altro, o locale */
    }
    return st.test_fn == 7 || st.test_fn == 6 || st.test_fn == 4 || st.test_fn == 3 || st.test_fn == 5;   /* un alfa di 1 passa la prova */
}

/* Prima di un poligono: decide dove vanno i suoi triangoli e prepara i conti per vertice.
 * Ritorna 1 se il poligono ha la texture. */
static int lotto_prepara(void)
{
    if (gl1_ordine < 0) { const char *e = getenv("WINFINTO_GL1_ORDINE"); gl1_ordine = !(e && e[0] == '0'); }
    int serve = texture_serve(), senza_prof = !st.prof_modo;
    if (senza_prof != gl1_senza_prof) { lotto_svuota(); gl1_senza_prof = senza_prof; }    /* confine: niente lo scavalca */
    if (!gl1_nei_secchi && !n_lotto) gl1_misura_finestra();
    if (sporco || serve != gl1_serve) {
        gl1_serve = serve;
        gl1_classifica(serve);
        sporco = 0;
    }
    gl1_alfa_piena = 0;
    gl1_dove = NULL;
    texture *t = serve ? attiva : NULL;
    if (gl1_ordine && !senza_prof && st.prof_maschera && (st.prof_fn == 1 || st.prof_fn == 3) && st.blend[0] == 4 && st.blend[1] == 0
        && st.test_fn == 7 && (!gl1_nei_secchi || (serve == gl1_secchi_serve && !memcmp(&st, &gl1_secchi_st, sizeof st)))) {
        if (!gl1_nei_secchi) { gl1_secchi_st = st; gl1_secchi_serve = serve; gl1_n_secchi = 0; }
        int i = t ? t->slot - 1 : 0;
        if (!(i >= 0 && i < gl1_n_secchi && gl1_secchi[i].tex == t)) {
            for (i = 0; i < gl1_n_secchi && gl1_secchi[i].tex != t; i++) ;
            if (i == gl1_n_secchi && i < GL1_SECCHI) { gl1_secchi[i].tex = t; gl1_secchi[i].n = 0; gl1_n_secchi++; }
            if (t) t->slot = i + 1;
        }
        if (i < GL1_SECCHI) { gl1_dove = &gl1_secchi[i]; return serve; }
    }
    /* un tratto: quello di prima, se texture e stato sono gli stessi */
    gl1_tratto *tr = gl1_n_tratti ? &gl1_tratti[gl1_n_tratti - 1] : NULL;
    if (tr && tr->tex == t && tr->serve == serve) {
        if (!memcmp(&st, &tr->st, sizeof st)) return serve;
        if (gl1_opaco_come_trasparente(&tr->st)) {
            stato_glide s = st;
            s.blend[0] = 1; s.blend[1] = 5;
            if (!memcmp(&s, &tr->st, sizeof s)) { gl1_alfa_piena = 1; return serve; }
        }
    }
    if (gl1_n_tratti == gl1_max_tratti) {
        gl1_max_tratti = gl1_max_tratti ? gl1_max_tratti * 2 : 1024;
        gl1_tratti = realloc(gl1_tratti, (size_t)gl1_max_tratti * sizeof *gl1_tratti);
        if (!gl1_tratti) win_errore("Glide: memoria finita per i triangoli");
    }
    tr = &gl1_tratti[gl1_n_tratti++];
    tr->st = st; tr->tex = t; tr->serve = serve; tr->primo = n_lotto; tr->n = 0;
    return serve;
}

/* Linee e punti (rari): subito, dopo tutto il resto. */
static void gl1_disegna(GLenum tipo, const vert_gl *q, int n)
{
    gl1_applica(gl1_serve);
    if (gl1_serve) gl1_lega(attiva, &st);
    gl1_punta(q);
    glDrawArrays(tipo, 0, n);
    gl1_puntati = NULL;
    sporco = 1;
}

/* L'immagine scritta direttamente nello schermo (grLfbUnlock), sopra a quello che c'è: i pixel non scritti
 * hanno alfa 0 e la prova dell'alfa li salta. */
static void gl1_lfb(GLuint tex)
{
    int x, y, l, h;
    gl1_lascia();
    glUseProgram(0);
    win_gl_area(&x, &y, &l, &h);
    glViewport(x, y, l, h);
    glDisable(GL_SCISSOR_TEST); glDisable(GL_DEPTH_TEST); glDisable(GL_BLEND); glDisable(GL_FOG);
    glMatrixMode(GL_TEXTURE); glLoadIdentity();
    glMatrixMode(GL_PROJECTION); glLoadIdentity();
    glMatrixMode(GL_MODELVIEW); glLoadIdentity();
    glEnable(GL_TEXTURE_2D);
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_REPLACE);
    glEnable(GL_ALPHA_TEST); glAlphaFunc(GL_GEQUAL, 0.5f);
    glColor4f(1, 1, 1, 1);
    float y0 = origine_basso ? -1.0f : 1.0f;
    glBegin(GL_QUADS);
    glTexCoord2f(0, 0); glVertex2f(-1, y0);
    glTexCoord2f(1, 0); glVertex2f(1, y0);
    glTexCoord2f(1, 1); glVertex2f(1, -y0);
    glTexCoord2f(0, 1); glVertex2f(-1, -y0);
    glEnd();
    glDisable(GL_ALPHA_TEST);
    glDisable(GL_TEXTURE_2D);
}
