/* winfinto_glide.c — Glide 2 (schede 3dfx Voodoo) su OpenGL, per il Windows finto.
 * Si aggiunge con `winfinto.py costruisci --glide` (che porta con sé --sdl e la libreria GLIDE2X).
 *
 * Il programma chiama le funzioni di GLIDE2X.DLL come su Windows; qui diventano disegno OpenGL 2.1
 * nella stessa finestra di winfinto_sdl.c:
 * - vertici in coordinate dello schermo con 1/w: si passano a OpenGL moltiplicati per w, così
 *   texture e nebbia restano corrette in prospettiva;
 * - la combinazione dei colori (grColorCombine, grAlphaCombine, e le gu... che ci si appoggiano)
 *   è fatta da un piccolo shader, con le stesse formule della scheda;
 * - la memoria delle texture della scheda è simulata (4 MB): grTexDownloadMipMap ci copia i byte,
 *   grTexSource li converte in una texture OpenGL la prima volta che servono;
 * - nebbia a tabella (64 valori in funzione di w), test dell'alfa, chiave di colore, profondità
 *   in w o in z, scrittura diretta nello schermo (grLfbLock).
 * - i triangoli si raccolgono in lotti e si disegnano insieme (vedi lotto_prepara).
 * Manca: due unità texture insieme (si usa solo la prima), palette (P_8), lettura dello schermo,
 * antialias. Le funzioni non scritte qui restano finte e compaiono nel registro.
 * Tutte deboli (WIN_BASE): un progetto può sostituirle una per una. (retro-tools, licenza MIT)
 */
#include "winfinto_gl.h"
#include <math.h>
#include <stdlib.h>
#include "winfinto.h"

static float aniso_max;                        /* 0 se la scheda non ha il filtro anisotropico */

/* Unità texture per vertice con cui è stato compilato il programma: 2 nelle Glide 2.x per
 * Voodoo (vertice di 60 byte), 3 in qualche SDK più vecchio (72 byte). */
int win_glide_tmu = 2;

#define MEMORIA_TEXTURE (4u << 20)
#define SNAP 786432.0f                 /* 3 << 18: alcuni giochi lo aggiungono a x e y per arrotondarle */

static int aperta, larg = 640, alt = 480, origine_basso, formato_colore;
static GLuint programma;
static uint8_t memoria_tex[MEMORIA_TEXTURE];
static void lotto_svuota(void);
static int max_slot = 1, n_slot;                /* texture legate insieme sulle unità 1..max_slot */

/* --- stato di Glide ------------------------------------------------------------------------- */
typedef struct {
    int c_fn, c_fat, c_loc, c_alt, c_inv;      /* grColorCombine */
    int a_fn, a_fat, a_loc, a_alt, a_inv;      /* grAlphaCombine */
    int t_rgb, t_alfa, t_inv_rgb, t_inv_alfa;  /* grTexCombine della prima unità: 0 zero, 1 texel */
    uint32_t costante;                         /* grConstantColorValue */
    int test_fn; uint32_t test_rif;            /* grAlphaTestFunction, grAlphaTestReferenceValue */
    int blend[4];                              /* grAlphaBlendFunction */
    int prof_modo, prof_fn, prof_maschera;     /* grDepthBufferMode, Function, Mask */
    int nebbia_modo; uint32_t nebbia_colore;   /* grFogMode, grFogColorValue */
    uint8_t nebbia[64];                        /* grFogTable */
    int chiave_on; uint32_t chiave;            /* grChromakeyMode, grChromakeyValue */
    int clamp_s, clamp_t, filtro_min, filtro_mag, mipmap;
    int cull;
    int clip[4];                               /* grClipWindow */
    uint32_t tex_ind; uint32_t tex_info[4];    /* grTexSource: indirizzo e GrTexInfo (senza i dati) */
} stato_glide;
static stato_glide st;
static int triangoli;                          /* nell'immagine in corso c'è già della scena 3D */
static int sporco = 1;                         /* 1: il programma ha reimpostato lo stato (magari uguale);
                                                  2: OpenGL è stato toccato da altro: va ricaricato comunque */
static stato_glide applicato;                  /* lo stato com'era l'ultima volta che è andato in OpenGL */
static int area_applicata[8];                  /* e l'area della finestra di allora */

static void stato_iniziale(void)
{
    memset(&st, 0, sizeof st);
    st.c_fn = 1; st.c_loc = 0;                 /* colore dei vertici */
    st.a_fn = 1; st.a_loc = 0;
    st.t_rgb = st.t_alfa = 1;
    st.costante = 0xffffffffu;
    st.test_fn = 7;
    st.blend[0] = 4; st.blend[1] = 0; st.blend[2] = 4; st.blend[3] = 0;
    st.prof_fn = 1; st.prof_maschera = 1;
    st.filtro_min = st.filtro_mag = 1;
    st.clip[2] = larg; st.clip[3] = alt;
    st.tex_ind = 0xffffffffu;
    sporco = 1;
}

/* Colore a 32 bit nel formato scelto con grSstWinOpen, in rosso, verde, blu, alfa da 0 a 1. */
static void colore(uint32_t c, float *v)
{
    uint32_t a, r, g, b;
    switch (formato_colore) {
    case 1:  a = c >> 24; b = c >> 16 & 255; g = c >> 8 & 255; r = c & 255; break;    /* ABGR */
    case 2:  r = c >> 24; g = c >> 16 & 255; b = c >> 8 & 255; a = c & 255; break;    /* RGBA */
    case 3:  b = c >> 24; g = c >> 16 & 255; r = c >> 8 & 255; a = c & 255; break;    /* BGRA */
    default: a = c >> 24; r = c >> 16 & 255; g = c >> 8 & 255; b = c & 255; break;    /* ARGB */
    }
    v[0] = r / 255.0f; v[1] = g / 255.0f; v[2] = b / 255.0f; v[3] = a / 255.0f;
}

#ifndef WINFINTO_GL1
/* --- shader --------------------------------------------------------------------------------- */
static const char *vs =
    "#version 120\n"
    "varying vec4 col; varying vec2 tc; varying float neb, opaco;\n"
    "varying float slot;\n"
    "void main() { gl_Position = gl_Vertex; col = gl_Color; tc = gl_MultiTexCoord0.xy; neb = gl_MultiTexCoord1.x;\n"
    "  float y = floor(gl_MultiTexCoord1.y + 0.5); opaco = mod(y, 2.0); slot = floor(y / 2.0 + 0.25); }\n";
/* Le formule di combinazione della Voodoo: risultato = funzione(fattore, locale, altro). */
static const char *fs =
    "#version 120\n"
    "uniform sampler2D tex; uniform int lfb, lfb_nitido; uniform vec2 lfb_dim, lfb_scala;\n"
    "uniform sampler2D texs[15];\n"
    "uniform int c_fn, c_fat, c_loc, c_alt, c_inv, a_fn, a_fat, a_loc, a_alt, a_inv;\n"
    "uniform int t_rgb, t_alfa, t_inv_rgb, t_inv_alfa;\n"
    "uniform vec4 costante; uniform int test_fn; uniform float test_rif;\n"
    "uniform int nebbia_on; uniform vec3 nebbia_col; uniform int chiave_on; uniform vec3 chiave;\n"
    "varying vec4 col; varying vec2 tc; varying float neb, opaco, slot;\n"
    /* la texture del vertice: una delle 15 legate insieme (indice costante, come vuole GLSL ES) */
    "vec4 prendi(float s, vec2 uv) {\n"
    "  if (s < 8.5) { if (s < 4.5) { if (s < 2.5) { if (s < 1.5) return texture2D(texs[0], uv); return texture2D(texs[1], uv); }\n"
    "                                if (s < 3.5) return texture2D(texs[2], uv); return texture2D(texs[3], uv); }\n"
    "                 if (s < 6.5) { if (s < 5.5) return texture2D(texs[4], uv); return texture2D(texs[5], uv); }\n"
    "                 if (s < 7.5) return texture2D(texs[6], uv); return texture2D(texs[7], uv); }\n"
    "  if (s < 12.5) { if (s < 10.5) { if (s < 9.5) return texture2D(texs[8], uv); return texture2D(texs[9], uv); }\n"
    "                  if (s < 11.5) return texture2D(texs[10], uv); return texture2D(texs[11], uv); }\n"
    "  if (s < 14.5) { if (s < 13.5) return texture2D(texs[12], uv); return texture2D(texs[13], uv); }\n"
    "  return texture2D(texs[14], uv); }\n"
    "vec4 scegli(int s, vec4 tx) { if (s == 1) return tx; if (s == 2) return costante; return col; }\n"
    "vec4 scegli_loc(int s) { if (s == 1) return costante; return col; }\n"
    "vec3 fattore3(int f, vec3 lo, float la, float aa, float ta, vec3 tr) {\n"
    "  if (f == 1) return lo; if (f == 2) return vec3(aa); if (f == 3) return vec3(la); if (f == 4) return vec3(ta);\n"
    "  if (f == 5) return tr; if (f == 8) return vec3(1.0); if (f == 9) return 1.0 - lo; if (f == 10) return vec3(1.0 - aa);\n"
    "  if (f == 11) return vec3(1.0 - la); if (f == 12) return vec3(1.0 - ta); return vec3(0.0); }\n"
    "vec3 funzione3(int fn, vec3 f, vec3 lo, float la, vec3 al) {\n"
    "  if (fn == 0) return vec3(0.0); if (fn == 1) return lo; if (fn == 2) return vec3(la);\n"
    "  if (fn == 3) return f * al; if (fn == 4) return f * al + lo; if (fn == 5) return f * al + la;\n"
    "  if (fn == 6) return f * (al - lo); if (fn == 7) return f * (al - lo) + lo; if (fn == 8) return f * (al - lo) + la;\n"
    "  if (fn == 9) return f * (-lo) + lo; if (fn == 16) return f * (-lo) + la; return lo; }\n"
    "bool confronta(int fn, float a, float b) {\n"
    "  if (fn == 0) return false; if (fn == 1) return a < b; if (fn == 2) return a == b; if (fn == 3) return a <= b;\n"
    "  if (fn == 4) return a > b; if (fn == 5) return a != b; if (fn == 6) return a >= b; return true; }\n"
    "void main() {\n"
    "  vec4 tx = vec4(1.0);\n"
    "  if (lfb != 0) {\n"
    "    vec2 uv = tc;\n"
    "    if (lfb_nitido != 0) {\n"
    "      vec2 tx = tc * lfb_dim, c = fract(tx) - 0.5, r = 0.5 - 0.5 / lfb_scala;\n"
    "      uv = (floor(tx) + (c - clamp(c, -r, r)) * lfb_scala + 0.5) / lfb_dim; }\n"
    "    vec4 t = texture2D(tex, uv);\n"
    "    if (t.a < 0.5) discard; gl_FragColor = vec4(t.rgb, 1.0); return;\n"
    "  }\n"
    "  if (slot > 0.5) {\n"
    "    vec4 t = prendi(slot, tc);\n"
    "    tx.rgb = t_rgb != 0 ? t.rgb : vec3(0.0); tx.a = t_alfa != 0 ? t.a : 0.0;\n"
    "    if (t_inv_rgb != 0) tx.rgb = 1.0 - tx.rgb; if (t_inv_alfa != 0) tx.a = 1.0 - tx.a;\n"
    "  }\n"
    "  vec4 lo = scegli_loc(c_loc), al = scegli(c_alt, tx);\n"
    "  float la = scegli_loc(a_loc).a, aa = scegli(a_alt, tx).a;\n"
    "  vec3 rgb = funzione3(c_fn, fattore3(c_fat, lo.rgb, la, aa, tx.a, tx.rgb), lo.rgb, la, al.rgb);\n"
    "  if (c_inv != 0) rgb = 1.0 - rgb;\n"
    "  float fa = fattore3(a_fat, vec3(la), la, aa, tx.a, tx.rgb).x;\n"
    "  float alfa = funzione3(a_fn, vec3(fa), vec3(la), la, vec3(aa)).x;\n"
    "  if (a_inv != 0) alfa = 1.0 - alfa;\n"
    "  rgb = clamp(rgb, 0.0, 1.0); alfa = clamp(alfa, 0.0, 1.0);\n"
    "  if (chiave_on != 0 && all(lessThan(abs(rgb - chiave), vec3(0.6 / 255.0)))) discard;\n"
    "  if (!confronta(test_fn, floor(alfa * 255.0 + 0.5), test_rif)) discard;\n"
    "  if (nebbia_on != 0) rgb = mix(rgb, nebbia_col, clamp(neb, 0.0, 1.0));\n"
    "  gl_FragColor = vec4(rgb, opaco > 0.5 ? 1.0 : alfa);\n"
    "}\n";

static GLint u_lfb_nitido, u_lfb_dim, u_lfb_scala;
static GLint u_lfb, u_c[5], u_a[5], u_t[4], u_costante, u_test_fn, u_test_rif, u_neb_on, u_neb_col, u_chiave_on, u_chiave;

static GLuint compila(GLenum tipo, const char *testo)
{
    GLuint s = glCreateShader(tipo);
    GLint ok;
    glShaderSource(s, 1, &testo, NULL);
    glCompileShader(s);
    glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char err[2000];
        glGetShaderInfoLog(s, sizeof err, NULL, err);
        win_errore("Glide: lo shader non si compila:\n%s", err);
    }
    return s;
}

static void prepara_shader(void)
{
    static const char *nc[5] = { "c_fn", "c_fat", "c_loc", "c_alt", "c_inv" }, *na[5] = { "a_fn", "a_fat", "a_loc", "a_alt", "a_inv" };
    static const char *nt[4] = { "t_rgb", "t_alfa", "t_inv_rgb", "t_inv_alfa" };
    if (programma) return;
    programma = glCreateProgram();
    glAttachShader(programma, compila(GL_VERTEX_SHADER, vs));
    glAttachShader(programma, compila(GL_FRAGMENT_SHADER, fs));
    glLinkProgram(programma);
    for (int k = 0; k < 5; k++) { u_c[k] = glGetUniformLocation(programma, nc[k]); u_a[k] = glGetUniformLocation(programma, na[k]); }
    for (int k = 0; k < 4; k++) u_t[k] = glGetUniformLocation(programma, nt[k]);
    u_lfb = glGetUniformLocation(programma, "lfb");
    u_lfb_nitido = glGetUniformLocation(programma, "lfb_nitido");
    u_lfb_dim = glGetUniformLocation(programma, "lfb_dim"); u_lfb_scala = glGetUniformLocation(programma, "lfb_scala");
    if (SDL_GL_ExtensionSupported("GL_EXT_texture_filter_anisotropic") || SDL_GL_ExtensionSupported("GL_ARB_texture_filter_anisotropic"))
        glGetFloatv(GL_MAX_TEXTURE_MAX_ANISOTROPY_EXT, &aniso_max);
    win_log("Glide: mipmap %s, filtro anisotropico %dx (al massimo %.0fx), immagini 2D %s", win_mipmap ? "sì" : "no",
            win_anisotropico, aniso_max, win_filtro_2d == WIN_FILTRO_PIXEL ? "a pixel" : win_filtro_2d == WIN_FILTRO_NITIDO ? "nitide" : "sfumate");
    u_costante = glGetUniformLocation(programma, "costante");
    u_test_fn = glGetUniformLocation(programma, "test_fn"); u_test_rif = glGetUniformLocation(programma, "test_rif");
    u_neb_on = glGetUniformLocation(programma, "nebbia_on"); u_neb_col = glGetUniformLocation(programma, "nebbia_col");
    u_chiave_on = glGetUniformLocation(programma, "chiave_on"); u_chiave = glGetUniformLocation(programma, "chiave");
    glUseProgram(programma);
    glUniform1i(glGetUniformLocation(programma, "tex"), 0);
    /* le texture dei triangoli stanno sulle unità 1-15 (la 0 è per la scrittura diretta nello schermo) */
    GLint unita = 0;
    glGetIntegerv(GL_MAX_TEXTURE_IMAGE_UNITS, &unita);
    max_slot = unita - 1 < 15 ? unita - 1 : 15;
    if (max_slot < 1) max_slot = 1;
    for (int k = 0; k < 15; k++) {
        char nome[16];
        snprintf(nome, sizeof nome, "texs[%d]", k);
        glUniform1i(glGetUniformLocation(programma, nome), 1 + (k < max_slot ? k : 0));
    }
    win_log("Glide: %d texture legate insieme", max_slot);
}
#endif

/* --- texture -------------------------------------------------------------------------------- */
/* LOD 0 = 256 pixel ... 8 = 1; proporzioni 0 = 8x1 ... 3 = 1x1 ... 6 = 1x8. */
static void misure(int lod, int aspetto, int *l, int *h)
{
    int lato = 256 >> lod, r = aspetto <= 3 ? 1 << (3 - aspetto) : 1 << (aspetto - 3);
    if (aspetto <= 3) { *l = lato; *h = lato / r; } else { *h = lato; *l = lato / r; }
    if (*l < 1) *l = 1;
    if (*h < 1) *h = 1;
}
static int byte_per_texel(int formato) { return formato >= 8 ? 2 : 1; }
static uint32_t byte_della_catena(uint32_t piccolo, uint32_t grande, uint32_t aspetto, uint32_t formato)
{
    uint32_t n = 0;
    for (uint32_t lod = grande; lod <= piccolo && lod <= 8; lod++) {
        int l, h;
        misure((int)lod, (int)aspetto, &l, &h);
        n += (uint32_t)(l * h * byte_per_texel((int)formato));
    }
    return n;
}

/* Da un texel di Glide a rosso, verde, blu, alfa a 8 bit. */
static uint32_t texel(int formato, const uint8_t *p)
{
    uint32_t v = byte_per_texel(formato) == 2 ? (uint32_t)(p[0] | p[1] << 8) : p[0], r, g, b, a = 255;
    switch (formato) {
    case 0x0: r = (v >> 5 & 7) * 255 / 7; g = (v >> 2 & 7) * 255 / 7; b = (v & 3) * 85; break;            /* RGB 332 */
    case 0x2: r = g = b = a = v; break;                                                                  /* alfa 8 */
    case 0x4: a = (v >> 4) * 17; r = g = b = (v & 15) * 17; break;                                       /* alfa-intensità 44 */
    case 0x8: a = v >> 8; r = (v >> 5 & 7) * 255 / 7; g = (v >> 2 & 7) * 255 / 7; b = (v & 3) * 85; break;  /* ARGB 8332 */
    case 0xa: r = (v >> 11) * 255 / 31; g = (v >> 5 & 63) * 255 / 63; b = (v & 31) * 255 / 31; break;   /* RGB 565 */
    case 0xb: a = v >> 15 ? 255 : 0; r = (v >> 10 & 31) * 255 / 31; g = (v >> 5 & 31) * 255 / 31; b = (v & 31) * 255 / 31; break;  /* ARGB 1555 */
    case 0xc: a = (v >> 12) * 17; r = (v >> 8 & 15) * 17; g = (v >> 4 & 15) * 17; b = (v & 15) * 17; break;  /* ARGB 4444 */
    case 0xd: a = v >> 8; r = g = b = v & 255; break;                                                    /* alfa-intensità 88 */
    case 0xe: a = v >> 8; r = g = b = v & 255; break;                                                    /* AP 88: senza palette */
    default: r = g = b = v & 255; break;                                                                 /* intensità 8, palette */
    }
    return r | g << 8 | b << 16 | a << 24;
}

typedef struct { uint32_t ind, fine, info[4]; GLuint gl; int l, h; float scala_s, scala_t; int cs, ct, fmin, fmag, slot; } texture;
#ifdef WINFINTO_GL1
static void gl1_texture_nuova(texture *t, uint32_t *rgba);
static texture *gl1_legata;                     /* la texture legata ora (una sola unità) */
#endif
#define TEXTURE 4096
static texture tex[TEXTURE];
static int n_tex;
static texture *attiva;

static void scarta_texture(uint32_t da, uint32_t a)
{
    n_slot = 0;                                 /* le texture si spostano nell'elenco: si rilegano */
#ifdef WINFINTO_GL1
    gl1_legata = NULL;
#endif
    for (int k = 0; k < n_tex; k++) tex[k].slot = 0;
    for (int k = 0; k < n_tex; k++)
        if (tex[k].ind < a && tex[k].fine > da) {
            if (attiva == &tex[k]) attiva = NULL;
            glDeleteTextures(1, &tex[k].gl);
            tex[k] = tex[--n_tex];
            if (attiva == &tex[n_tex]) attiva = &tex[k];
            k--;
        }
}

static texture *trova_texture(uint32_t ind, const uint32_t *info)
{
    for (int k = 0; k < n_tex; k++)
        if (tex[k].ind == ind && !memcmp(tex[k].info, info, sizeof tex[k].info)) return &tex[k];
    uint32_t n = byte_della_catena(info[0], info[1], info[2], info[3]);
    if ((uint64_t)ind + n > MEMORIA_TEXTURE || info[1] > 8 || info[2] > 6) return NULL;
    if (n_tex == TEXTURE) { lotto_svuota(); scarta_texture(0, MEMORIA_TEXTURE); }
    glActiveTexture(GL_TEXTURE0);              /* una texture nuova si prepara sull'unità 0 */
    texture *t = &tex[n_tex++];
    memset(t, 0, sizeof *t);
    t->ind = ind; t->fine = ind + n; memcpy(t->info, info, sizeof t->info);
    misure((int)info[1], (int)info[2], &t->l, &t->h);
    int lato = t->l > t->h ? t->l : t->h;
    t->scala_s = 1.0f / (256.0f * t->l / lato); t->scala_t = 1.0f / (256.0f * t->h / lato);
    /* si usa solo il livello più grande */
    uint32_t *rgba = malloc((size_t)t->l * (size_t)t->h * 4);
    int bpt = byte_per_texel((int)info[3]);
    for (int i = 0; i < t->l * t->h; i++) rgba[i] = texel((int)info[3], memoria_tex + ind + (uint32_t)(i * bpt));
    glGenTextures(1, &t->gl);
    glBindTexture(GL_TEXTURE_2D, t->gl);
#ifdef WINFINTO_GL1
    gl1_texture_nuova(t, rgba);
    free(rgba);
    return t;
#endif
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, t->l, t->h, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
    free(rgba);
    /* migliorie facoltative (--mipmap, --anisotropico): i livelli più piccoli li fa OpenGL */
    if (win_mipmap) glGenerateMipmap(GL_TEXTURE_2D);
    if (win_anisotropico > 1 && aniso_max > 1)
        glTexParameterf(GL_TEXTURE_2D, GL_TEXTURE_MAX_ANISOTROPY_EXT, win_anisotropico < aniso_max ? (float)win_anisotropico : aniso_max);
    t->cs = t->ct = t->fmin = t->fmag = -1;
    return t;
}

/* --- stato in OpenGL ------------------------------------------------------------------------ */
static const GLenum confronti[8] = { GL_NEVER, GL_LESS, GL_EQUAL, GL_LEQUAL, GL_GREATER, GL_NOTEQUAL, GL_GEQUAL, GL_ALWAYS };
static GLenum fattore_blend(int f, int sorgente)
{
    switch (f) {
    case 0: return GL_ZERO;
    case 1: return GL_SRC_ALPHA;
    case 2: return sorgente ? GL_DST_COLOR : GL_SRC_COLOR;
    case 3: return GL_ONE;                          /* alfa dello schermo: la Voodoo non ce l'ha */
    case 4: return GL_ONE;
    case 5: return GL_ONE_MINUS_SRC_ALPHA;
    case 6: return sorgente ? GL_ONE_MINUS_DST_COLOR : GL_ONE_MINUS_SRC_COLOR;
    case 7: return GL_ZERO;
    case 15: return sorgente ? GL_SRC_ALPHA_SATURATE : GL_ONE;
    default: return GL_ONE;
    }
}

#ifndef WINFINTO_GL1
/* Il gioco passa di continuo fra "opaco" (fusione 1, 0) e "trasparente secondo l'alfa" (alfa, 1 - alfa),
 * spesso a ogni poligono. Per OpenGL diventano una sola fusione, (alfa, 1 - alfa): nei poligoni opachi
 * lo shader mette l'alfa a 1 (vert_gl.opaco), e colore x 1 + schermo x 0 è lo stesso colore. Così il
 * cambio non interrompe il lotto. L'alfa dello schermo cambia, ma la Voodoo non ce l'ha e non si legge. */
static int fusione_unica(const int *b)
{
    return b[2] == 4 && b[3] == 0 && ((b[0] == 4 && b[1] == 0) || (b[0] == 1 && b[1] == 5));
}
static void normalizza(stato_glide *s)
{
    if (fusione_unica(s->blend)) { s->blend[0] = 1; s->blend[1] = 5; }
}

static void applica_stato(int con_texture)
{
    if (sporco) {
        float c[4];
        int x, y, l, h;
        sporco = 0;
        applicato = st;
        normalizza(&applicato);
        win_gl_area(&area_applicata[0], &area_applicata[1], &area_applicata[2], &area_applicata[3]);
        win_gl_visibile(&area_applicata[4], &area_applicata[5], &area_applicata[6], &area_applicata[7]);
        glUseProgram(programma);
        for (int k = 0; k < 5; k++) {
            glUniform1i(u_c[k], (&st.c_fn)[k]);
            glUniform1i(u_a[k], (&st.a_fn)[k]);
        }
        for (int k = 0; k < 4; k++) glUniform1i(u_t[k], (&st.t_rgb)[k]);
        colore(st.costante, c); glUniform4fv(u_costante, 1, c);
        glUniform1i(u_test_fn, st.test_fn); glUniform1f(u_test_rif, (float)(st.test_rif & 255));
        colore(st.nebbia_colore, c); glUniform3fv(u_neb_col, 1, c);
        glUniform1i(u_neb_on, (st.nebbia_modo & 0xff) != 0);
        colore(st.chiave, c); glUniform3fv(u_chiave, 1, c);
        glUniform1i(u_chiave_on, st.chiave_on);
        glUniform1i(u_lfb, 0);
        if (fusione_unica(st.blend)) {
            glEnable(GL_BLEND);
            glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ZERO);
        } else if (st.blend[0] == 4 && st.blend[1] == 0) glDisable(GL_BLEND);
        else {
            glEnable(GL_BLEND);
            glBlendFuncSeparate(fattore_blend(st.blend[0], 1), fattore_blend(st.blend[1], 0),
                                fattore_blend(st.blend[2], 1), fattore_blend(st.blend[3], 0));
        }
        if (st.prof_modo) { glEnable(GL_DEPTH_TEST); glDepthFunc(confronti[st.prof_fn & 7]); }
        else glDisable(GL_DEPTH_TEST);
        glDepthMask(st.prof_maschera ? GL_TRUE : GL_FALSE);
        win_gl_area(&x, &y, &l, &h);
        glViewport(x, y, l, h);
        glEnable(GL_SCISSOR_TEST);
        int cx0 = st.clip[0], cy0 = st.clip[1], cx1 = st.clip[2], cy1 = st.clip[3];
        if (!origine_basso) { int t = alt - cy1; cy1 = alt - cy0; cy0 = t; }
        {   /* il ritaglio della finestra (win_gl_ritaglio) taglia anche lui */
            int sx = x + cx0 * l / larg, sy = y + cy0 * h / alt, sx1 = sx + (cx1 - cx0) * l / larg, sy1 = sy + (cy1 - cy0) * h / alt;
            int vx, vy, vl, vh;
            win_gl_visibile(&vx, &vy, &vl, &vh);
            if (sx < vx) sx = vx;
            if (sy < vy) sy = vy;
            if (sx1 > vx + vl) sx1 = vx + vl;
            if (sy1 > vy + vh) sy1 = vy + vh;
            glScissor(sx, sy, sx1 > sx ? sx1 - sx : 0, sy1 > sy ? sy1 - sy : 0);
        }
    }
    (void)con_texture;
}

#endif

/* --- vertici -------------------------------------------------------------------------------- */
static float w_nebbia[65];
static float nebbia_di(float w)
{
    /* la tabella ha 64 valori a w = 2^(3 + i/4) / (8 - i%4) circa; in mezzo si interpola */
    if (w <= w_nebbia[0]) return st.nebbia[0] / 255.0f;
    if (!(w < w_nebbia[63])) return st.nebbia[63] / 255.0f;
    int da = 1, a = 63;                         /* il primo i con w < w_nebbia[i]: la tabella cresce */
    while (da < a) {
        int m = (da + a) / 2;
        if (w < w_nebbia[m]) a = m; else da = m + 1;
    }
    float f = (w - w_nebbia[da - 1]) / (w_nebbia[da] - w_nebbia[da - 1]);
    return (st.nebbia[da - 1] + f * (st.nebbia[da] - st.nebbia[da - 1])) / 255.0f;
}

/* Un vertice pronto per OpenGL. I triangoli si raccolgono in un lotto e si disegnano tutti insieme
 * (lotto_svuota) quando cambia qualcosa che conta per OpenGL: stato, texture, o prima di cancellare,
 * mostrare l'immagine, scrivere nello schermo. La Glide riceve i triangoli uno per uno: disegnarli
 * uno per uno costava una chiamata di disegno ciascuno, e con molte auto in vista erano migliaia
 * per immagine. L'ordine dei triangoli non cambia, quindi l'immagine resta la stessa. */
#ifdef WINFINTO_GL1
typedef struct { float pos[4]; uint8_t col[4]; float t0[2], neb; } vert_gl;      /* come lo vuole glDrawArrays */
#define SEGNA_SLOT(q, slot) ((void)(slot))
#else
typedef struct { float t0[2], neb, opaco, col[4], pos[4]; } vert_gl;
#define SEGNA_SLOT(q, slot) ((q).opaco += 2.0f * (float)(slot))

static void emetti(const vert_gl *q)
{
    glMultiTexCoord2f(GL_TEXTURE0, q->t0[0], q->t0[1]);
    glMultiTexCoord2f(GL_TEXTURE1, q->neb, q->opaco);
    glColor4f(q->col[0], q->col[1], q->col[2], q->col[3]);
    glVertex4f(q->pos[0], q->pos[1], q->pos[2], q->pos[3]);
}

static void vertice(uint32_t v, vert_gl *q)
{
    float x = MF32(v), y = MF32(v + 4), r = MF32(v + 12), g = MF32(v + 16), b = MF32(v + 20);
    float ooz = MF32(v + 24), a = MF32(v + 28), oow = MF32(v + 32);
    float sow = MF32(v + 36), tow = MF32(v + 40), oow0 = MF32(v + 44);
    if (x > SNAP / 2) x -= SNAP;
    if (y > SNAP / 2) y -= SNAP;
    if (!(oow > 1e-12f)) oow = 1e-12f;
    float w = 1.0f / oow, d;
    if (st.prof_modo == 2 || st.prof_modo == 4) d = 1.0f - (oow < 1.0f ? oow : 1.0f);      /* in w: lontano = 1 */
    else d = ooz / 65535.0f;                                                                 /* in z: il valore così com'è */
    if (d < 0) d = 0;
    if (d > 1) d = 1;
    float neb = 0;
    if ((st.nebbia_modo & 0xff) == 1) neb = a / 255.0f;
    else if ((st.nebbia_modo & 0xff) == 2) neb = nebbia_di(w);
    else if ((st.nebbia_modo & 0xff) == 3) neb = ooz / 65535.0f;
    q->t0[0] = q->t0[1] = 0;
    if (attiva) {
        if (!(oow0 > 1e-12f)) oow0 = oow;
        q->t0[0] = sow / oow0 * attiva->scala_s; q->t0[1] = tow / oow0 * attiva->scala_t;
    }
    q->neb = neb;
    q->opaco = st.blend[0] == 4 && st.blend[1] == 0;
    q->col[0] = r / 255.0f; q->col[1] = g / 255.0f; q->col[2] = b / 255.0f; q->col[3] = a / 255.0f;
    float xn = 2.0f * x / larg - 1.0f, yn = 2.0f * y / alt - 1.0f;
    if (!origine_basso) yn = -yn;
    q->pos[0] = xn * w; q->pos[1] = yn * w; q->pos[2] = (2.0f * d - 1.0f) * w; q->pos[3] = w;
}

#endif

static int dimensione_vertice(void) { return 36 + 12 * win_glide_tmu; }

static int scartato(uint32_t v0, uint32_t v1, uint32_t v2)
{
    if (!st.cull) return 0;
    float a = (MF32(v1) - MF32(v0)) * (MF32(v2 + 4) - MF32(v0 + 4)) - (MF32(v2) - MF32(v0)) * (MF32(v1 + 4) - MF32(v0 + 4));
    return st.cull == 1 ? a < 0 : a > 0;
}

/* --- la descrizione di un'immagine (F11) ------------------------------------------------------
 * Per capire un difetto che si vede solo sul computer di chi gioca: con F11 la prossima immagine finisce nel
 * registro, una riga per ogni gruppo di poligoni con lo stesso stato e la stessa texture, nell'ordine in cui il
 * programma li manda: quanti, dove sullo schermo, a che distanza, con che alfa, e lo stato. Così si vede se un
 * pezzo che manca (una scritta, un modello) il programma l'ha mandato o no, e con che stato. */
static int descrivi_fase;                       /* 0 no; 1 chiesta, comincia alla prossima immagine; 2 in corso */
static struct {
    int n, scartati, gruppi;
    float x0, x1, y0, y1, w0, w1, a0, a1;
    stato_glide stato; uint32_t tex_ind; int con_texture, tl, th;
} dz;
static void descrivi_chiedi(void) { if (!descrivi_fase) descrivi_fase = 1; }
static void descrivi_riga(void)
{
    if (!dz.n && !dz.scartati) return;
    const stato_glide *s = &dz.stato;
    char tex[48] = "senza texture";
    if (dz.con_texture) snprintf(tex, sizeof tex, "texture 0x%x %dx%d", dz.tex_ind, dz.tl, dz.th);
    win_log("Glide F11 %3d: %4d poligoni (+%d scartati), x %.0f..%.0f y %.0f..%.0f, w %.2f..%.2f, alfa %.0f..%.0f, %s; "
            "colore %d/%d/%d/%d, alfa %d/%d/%d/%d, fusione %d,%d, test %d rif %u, profondita' %d/%d/%d, nebbia 0x%x, chiave %d, costante 0x%08x",
            ++dz.gruppi, dz.n, dz.scartati, dz.x0, dz.x1, dz.y0, dz.y1, dz.w0, dz.w1, dz.a0, dz.a1, tex,
            s->c_fn, s->c_fat, s->c_loc, s->c_alt, s->a_fn, s->a_fat, s->a_loc, s->a_alt, s->blend[0], s->blend[1],
            s->test_fn, s->test_rif, s->prof_modo, s->prof_fn, s->prof_maschera, (unsigned)s->nebbia_modo, s->chiave_on, s->costante);
    dz.n = dz.scartati = 0;
}
/* un poligono mandato dal programma (scartato = 1 se lo toglie il nostro verso delle facce) */
static void descrivi_poligono(int n, const uint32_t *v, int scartato_)
{
    uint32_t ind = attiva ? attiva->ind : 0;
    if ((dz.n || dz.scartati) && (memcmp(&dz.stato, &st, sizeof st) || dz.tex_ind != ind || dz.con_texture != (attiva != NULL))) descrivi_riga();
    if (!dz.n && !dz.scartati) {
        dz.stato = st; dz.tex_ind = ind; dz.con_texture = attiva != NULL; dz.tl = attiva ? attiva->l : 0; dz.th = attiva ? attiva->h : 0;
        dz.x0 = dz.y0 = dz.w0 = dz.a0 = 1e30f; dz.x1 = dz.y1 = dz.w1 = dz.a1 = -1e30f;
    }
    if (scartato_) dz.scartati++; else dz.n++;
    for (int k = 0; k < n; k++) {
        float x = MF32(v[k]), y = MF32(v[k] + 4), a = MF32(v[k] + 28), oow = MF32(v[k] + 32), w = oow > 1e-12f ? 1.0f / oow : 1e12f;
        if (x > SNAP / 2) x -= SNAP;
        if (y > SNAP / 2) y -= SNAP;
        if (x < dz.x0) dz.x0 = x;
        if (x > dz.x1) dz.x1 = x;
        if (y < dz.y0) dz.y0 = y;
        if (y > dz.y1) dz.y1 = y;
        if (w < dz.w0) dz.w0 = w;
        if (w > dz.w1) dz.w1 = w;
        if (a < dz.a0) dz.a0 = a;
        if (a > dz.a1) dz.a1 = a;
    }
}
/* a ogni immagine finita */
static void descrivi_immagine(void)
{
    if (descrivi_fase == 2) { descrivi_riga(); win_log("Glide F11: fine dell'immagine (%d gruppi)", dz.gruppi); descrivi_fase = 0; }
    else if (descrivi_fase == 1) {
        memset(&dz, 0, sizeof dz);
        descrivi_fase = 2;
        win_log("Glide F11: l'immagine che segue, un gruppo di poligoni per riga (colore e alfa: funzione/fattore/locale/altro)");
    }
}

/* --- il lotto ------------------------------------------------------------------------------- */
static vert_gl *lotto;
static int n_lotto, max_lotto;
#ifndef WINFINTO_GL1
static texture *slot_tex[16];                  /* quale texture sta su ogni unità */
#endif
static unsigned conta_disegni, conta_triangoli, conta_immagini;      /* per il registro */

#ifndef WINFINTO_GL1
/* Disegna i triangoli raccolti (lo stato OpenGL è già quello giusto: applica_stato è stato
 * chiamato per il primo, e da allora niente è cambiato). */
static void lotto_svuota(void)
{
    if (!n_lotto) return;
    glBegin(GL_TRIANGLES);
    for (int k = 0; k < n_lotto; k++) emetti(&lotto[k]);
    glEnd();
    conta_disegni++;
    n_lotto = 0;
}

#endif
#ifndef WINFINTO_GL1
static void lotto_aggiungi(const vert_gl *q)
{
    if (n_lotto == max_lotto) {
        max_lotto = max_lotto ? max_lotto * 2 : 4096;
        lotto = realloc(lotto, (size_t)max_lotto * sizeof *lotto);
        if (!lotto) win_errore("Glide: memoria finita per i triangoli");
    }
    lotto[n_lotto++] = *q;
}

#endif
static int texture_serve(void)
{
    return attiva && (st.c_alt == 1 || st.a_alt == 1 || st.c_fat == 4 || st.c_fat == 12 || st.a_fat == 4 || st.a_fat == 12);
}

#ifdef WINFINTO_GL1
#include "winfinto_glide_gl1.h"      /* stato, vertici e lotto per OpenGL 1.x senza shader */
#else
/* La texture per i prossimi triangoli: già legata, o legata su un'unità libera. Se le unità sono
 * finite, si disegna quello che c'è e si ricomincia. Ritorna l'unità (1..15). */
static int slot_per(texture *t)
{
    int fmin = st.filtro_min ? (win_mipmap && !st.chiave_on ? 2 : 1) : 0;
    int cambia = t->cs != st.clamp_s || t->ct != st.clamp_t || t->fmin != fmin || t->fmag != st.filtro_mag;
    int legata = t->slot && t->slot <= n_slot && slot_tex[t->slot] == t;
    if (legata && !cambia) return t->slot;
    if (legata) lotto_svuota();           /* i triangoli raccolti la usano così com'è */
    else {
        if (n_slot >= max_slot) { lotto_svuota(); n_slot = 0; }
        t->slot = ++n_slot;
        slot_tex[t->slot] = t;
    }
    glActiveTexture(GL_TEXTURE0 + (GLenum)t->slot);
    glBindTexture(GL_TEXTURE_2D, t->gl);
    if (cambia) {
        t->cs = st.clamp_s; t->ct = st.clamp_t;
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, st.clamp_s ? GL_CLAMP_TO_EDGE : GL_REPEAT);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, st.clamp_t ? GL_CLAMP_TO_EDGE : GL_REPEAT);
        /* con le mipmap: solo se il gioco filtra (bilineare) e non usa la chiave di colore, che con i
         * colori mescolati dei livelli piccoli lascerebbe aloni */
        t->fmin = fmin; t->fmag = st.filtro_mag;
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, fmin == 2 ? GL_LINEAR_MIPMAP_LINEAR : fmin ? GL_LINEAR : GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, st.filtro_mag ? GL_LINEAR : GL_NEAREST);
    }
    glActiveTexture(GL_TEXTURE0);
    return t->slot;
}

/* Prima di un triangolo: se dall'ultimo è cambiato qualcosa che OpenGL deve sapere, si disegna
 * quello che c'è e si applica il nuovo stato. Ritorna l'unità della texture (0 = senza texture). */
static int lotto_prepara(void)
{
    static int senza_lotti = -1;                /* WINFINTO_LOTTI=0: un disegno per triangolo, come prima (per confronto) */
    if (senza_lotti < 0) { const char *e = getenv("WINFINTO_LOTTI"); senza_lotti = e && !strcmp(e, "0"); }
    if (senza_lotti) lotto_svuota();
    stato_glide ora = st;
    normalizza(&ora);
    if (sporco == 1 && n_lotto && !memcmp(&ora, &applicato, sizeof ora)) {
        /* il gioco ha reimpostato valori uguali (lo fa a ogni poligono): per OpenGL non cambia niente,
         * purché anche la finestra sia la stessa */
        int ar[8];
        win_gl_area(&ar[0], &ar[1], &ar[2], &ar[3]);
        win_gl_visibile(&ar[4], &ar[5], &ar[6], &ar[7]);
        if (!memcmp(ar, area_applicata, sizeof ar)) sporco = 0;
    }
    if (sporco) {
        lotto_svuota();
        if (sporco == 2) n_slot = 0;            /* OpenGL toccato da altro: le texture si rilegano */
        applica_stato(1);
    }
    return texture_serve() ? slot_per(attiva) : 0;
}

#endif

/* WINFINTO_GLIDE_STATI=1: il registro elenca ogni combinazione di stato con cui il programma disegna
 * (una riga la prima volta che compare). Serve a sapere che cosa una Glide ridotta deve saper fare. */
static void elenca_stato(void)
{
    static int chiesto = -1, n_visti;
    static int visti[256][20];
    if (chiesto < 0) chiesto = getenv("WINFINTO_GLIDE_STATI") != NULL;
    if (!chiesto) return;
    int s[20] = { st.c_fn, st.c_fat, st.c_loc, st.c_alt, st.c_inv, st.a_fn, st.a_fat, st.a_loc, st.a_alt, st.a_inv,
                  attiva ? st.t_rgb + 2 * st.t_alfa + 4 * st.t_inv_rgb + 8 * st.t_inv_alfa : -1,
                  st.test_fn, st.test_fn == 7 ? 0 : (int)(st.test_rif & 255), st.blend[0], st.blend[1],
                  st.prof_modo, st.prof_modo ? st.prof_fn : 0, st.prof_maschera, st.nebbia_modo & 0xff, st.chiave_on };
    for (int k = 0; k < n_visti; k++) if (!memcmp(visti[k], s, sizeof s)) return;
    if (n_visti == 256) return;
    memcpy(visti[n_visti++], s, sizeof s);
    win_log("Glide stato %d: colore fn %d fat %d loc %d alt %d inv %d, alfa fn %d fat %d loc %d alt %d inv %d, texture %d, "
            "prova alfa %d rif %d, fusione %d %d, profondita' %d fn %d scrive %d, nebbia %d, chiave %d\n", n_visti,
            s[0], s[1], s[2], s[3], s[4], s[5], s[6], s[7], s[8], s[9], s[10], s[11], s[12], s[13], s[14], s[15], s[16], s[17], s[18], s[19]);
}

static void disegna(GLenum tipo, int n, const uint32_t *v)
{
    vert_gl q[64];
    if (!aperta || n < 1) return;
    elenca_stato();
    int via = n >= 3 && scartato(v[0], v[1], v[2]);
    if (descrivi_fase == 2) descrivi_poligono(n, v, via);
    if (via) return;
    triangoli = 1;
    if (n > 64) n = 64;
    if (tipo == GL_TRIANGLES || tipo == GL_TRIANGLE_FAN) {
        if (n < 3) return;
        int slot = lotto_prepara();
        for (int k = 0; k < n; k++) { vertice(v[k], &q[k]); SEGNA_SLOT(q[k], slot); }
        for (int k = 1; k + 1 < n; k++) {             /* un ventaglio diventa triangoli 0, k, k+1 */
            lotto_aggiungi(&q[0]); lotto_aggiungi(&q[k]); lotto_aggiungi(&q[k + 1]);
            conta_triangoli++;
        }
        return;
    }
    /* linee e punti (rari): subito, come prima */
    int slot = lotto_prepara();
    lotto_svuota();
    for (int k = 0; k < n; k++) { vertice(v[k], &q[k]); SEGNA_SLOT(q[k], slot); }
#ifdef WINFINTO_GL1
    gl1_disegna(tipo, q, n);
#else
    glBegin(tipo);
    for (int k = 0; k < n; k++) emetti(&q[k]);
    glEnd();
#endif
    conta_disegni++;
}

/* La memoria delle texture che il programma vede: 4 MB come le schede del tempo; WINFINTO_TEXTURE_MB=1...4 per le prove. */
static uint32_t tetto_tex(void)
{
    static uint32_t tetto;
    if (!tetto) {
        const char *e = getenv("WINFINTO_TEXTURE_MB");
        int mb = e ? atoi(e) : 4;
        tetto = mb >= 1 && mb <= 4 ? (uint32_t)mb << 20 : MEMORIA_TEXTURE;
    }
    return tetto;
}
static uint32_t conta_caricate, cima_tex;
/* Ogni tanto nel registro: quanti triangoli e quanti disegni per immagine. */
static void conta_immagine(void)
{
    static uint32_t inizio;
    uint32_t ora = SDL_GetTicks();
    conta_immagini++;
    if (!inizio) inizio = ora;
    if (ora - inizio >= 5000 && conta_triangoli) {
        if (conta_caricate)                     /* texture caricate nella scheda: tante a ogni immagine = la memoria non basta */
            win_log("Glide: %u texture caricate in %u immagini, fino a 0x%x di 0x%x", conta_caricate, conta_immagini, cima_tex, tetto_tex());
        conta_caricate = 0;
        win_log("Glide: in media %u triangoli e %u disegni per immagine (%u immagini)",
                conta_triangoli / conta_immagini, conta_disegni / conta_immagini, conta_immagini);
        conta_triangoli = conta_disegni = conta_immagini = 0;
        inizio = ora;
    }
}

/* --- funzioni di Glide ---------------------------------------------------------------------- */
#ifdef WINFINTO_GL1
#define GL1_LASCIA() gl1_lascia()
#else
#define GL1_LASCIA() ((void)0)
#endif
#define GLIDE(nome) WIN_BASE(GLIDE2X, nome)

GLIDE(grGlideInit)            { return 0; }
GLIDE(grSstSelect)            { return 0; }
GLIDE(grSstQueryHardware)
{
    /* GrHwConfiguration: una scheda Voodoo Graphics con 4 MB per lo schermo e un'unità texture da 2 MB */
    uint32_t p = a[0];
    memset(P(p), 0, 96);
    M32(p) = 1; M32(p + 4) = 0; M32(p + 8) = 4; M32(p + 12) = 2; M32(p + 16) = 1; M32(p + 20) = 0;
    M32(p + 24) = 1; M32(p + 28) = 2;
    return 1;
}
GLIDE(grSstWinOpen)
{
    /* finestra, risoluzione, frequenza, formato del colore, origine, pagine, buffer ausiliari */
    static const int ris[16][2] = { {320, 200}, {320, 240}, {400, 256}, {512, 384}, {640, 200}, {640, 350}, {640, 400},
                                    {640, 480}, {800, 600}, {960, 720}, {856, 480}, {512, 256}, {1024, 768},
                                    {1280, 1024}, {1600, 1200}, {400, 300} };
    if (a[1] < 16) { larg = ris[a[1]][0]; alt = ris[a[1]][1]; }
    formato_colore = (int)(a[3] & 3);
    origine_basso = a[4] == 1;
    win_log("Glide: schermo %dx%d, colori in formato %d, origine %s", larg, alt, formato_colore, origine_basso ? "in basso" : "in alto");
    if (win_gl_inizia3d(larg, alt)) { win_log("Glide: niente OpenGL, si prosegue senza disegnare"); aperta = 0; return 1; }
    prepara_shader();
#ifdef WINFINTO_GL1
    win_gl_svuota = gl1_lascia;
#else
    win_gl_svuota = lotto_svuota;
#endif
    win_gl_descrivi = descrivi_chiedi;
    for (int i = 0; i < 64; i++) w_nebbia[i] = (float)(pow(2.0, 3.0 + (double)(i >> 2)) / (8 - (i & 3)));
    stato_iniziale();
    aperta = 1;
    glClearColor(0, 0, 0, 1); glClearDepth(1.0); glDisable(GL_SCISSOR_TEST);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    return 1;
}
static void chiudi(void)
{
    if (!aperta) return;
    lotto_svuota();
#ifdef WINFINTO_GL1
    gl1_lascia();
#endif
    aperta = 0;
    glUseProgram(0);
    glDisable(GL_SCISSOR_TEST); glDisable(GL_DEPTH_TEST); glDisable(GL_BLEND);
    win_gl_fine3d();
}
GLIDE(grSstWinClose)          { chiudi(); return 0; }
GLIDE(grGlideShutdown)        { chiudi(); return 0; }
GLIDE(grHints)                { return 0; }

GLIDE(grBufferClear)
{
    /* colore, alfa, profondità */
    float c[4];
    if (!aperta) return 0;
    lotto_svuota();
    applica_stato(0);
    colore(a[0], c);
#ifdef WINFINTO_GL1
    for (int k = 0; k < 3; k++) c[k] = gl1_gamma[(int)(c[k] * 255.0f + 0.5f)] / 255.0f;
#endif
    glClearColor(c[0], c[1], c[2], 1.0f);
    glClearDepth(st.prof_modo == 2 || st.prof_modo == 4 ? 1.0 : (a[2] & 0xffff) / 65535.0);
    glClear(GL_COLOR_BUFFER_BIT | (st.prof_maschera ? GL_DEPTH_BUFFER_BIT : 0));
    return 0;
}
GLIDE(grBufferSwap)           { if (aperta) { GL1_LASCIA(); lotto_svuota(); conta_immagine(); descrivi_immagine(); win_gl_scambia(); } triangoli = 0; n_slot = 0; sporco = 2; return 0; }

GLIDE(grDrawPolygon)
{
    /* quanti vertici, elenco degli indici, vettore dei vertici */
    uint32_t v[64];
    int n = (int)a[0] < 64 ? (int)a[0] : 64;
    for (int k = 0; k < n; k++) v[k] = a[2] + M32(a[1] + 4 * (uint32_t)k) * (uint32_t)dimensione_vertice();
    disegna(GL_TRIANGLE_FAN, n, v);
    return 0;
}
GLIDE(grDrawPlanarPolygon)    { return win_GLIDE2X_grDrawPolygon(a); }
GLIDE(grAADrawPolygon)        { return win_GLIDE2X_grDrawPolygon(a); }
GLIDE(grDrawPolygonVertexList)
{
    uint32_t v[64];
    int n = (int)a[0] < 64 ? (int)a[0] : 64;
    for (int k = 0; k < n; k++) v[k] = a[1] + (uint32_t)(k * dimensione_vertice());
    disegna(GL_TRIANGLE_FAN, n, v);
    return 0;
}
GLIDE(grDrawPlanarPolygonVertexList) { return win_GLIDE2X_grDrawPolygonVertexList(a); }
GLIDE(grDrawTriangle)         { uint32_t v[3] = { a[0], a[1], a[2] }; disegna(GL_TRIANGLES, 3, v); return 0; }
GLIDE(grAADrawTriangle)       { uint32_t v[3] = { a[0], a[1], a[2] }; disegna(GL_TRIANGLES, 3, v); return 0; }
GLIDE(grDrawLine)             { uint32_t v[2] = { a[0], a[1] }; disegna(GL_LINES, 2, v); return 0; }
GLIDE(grAADrawLine)           { uint32_t v[2] = { a[0], a[1] }; disegna(GL_LINES, 2, v); return 0; }
GLIDE(grDrawPoint)            { uint32_t v[1] = { a[0] }; disegna(GL_POINTS, 1, v); return 0; }
GLIDE(grAADrawPoint)          { uint32_t v[1] = { a[0] }; disegna(GL_POINTS, 1, v); return 0; }

/* combinazione dei colori */
GLIDE(grColorCombine)         { st.c_fn = (int)a[0]; st.c_fat = (int)a[1]; st.c_loc = (int)a[2]; st.c_alt = (int)a[3]; st.c_inv = a[4] != 0; sporco = 1; return 0; }
GLIDE(grAlphaCombine)         { st.a_fn = (int)a[0]; st.a_fat = (int)a[1]; st.a_loc = (int)a[2]; st.a_alt = (int)a[3]; st.a_inv = a[4] != 0; sporco = 1; return 0; }
GLIDE(grConstantColorValue)   { st.costante = a[0]; sporco = 1; return 0; }
GLIDE(guColorCombineFunction)
{
    /* come la Glide vera: ogni modo pronto è una chiamata a grColorCombine */
    static const int8_t tab[17][5] = {
        { 0, 0, 0, 2, 0 }, { 1, 0, 1, 0, 0 }, { 1, 0, 0, 0, 0 }, { 1, 0, 0, 0, 0 },   /* zero, costante, vertici, vertici */
        { 3, 8, 0, 1, 0 }, { 3, 1, 1, 1, 0 }, { 3, 1, 0, 1, 0 }, { 3, 1, 0, 1, 0 },   /* texture, x costante, x vertici, x vertici */
        { 5, 1, 0, 1, 0 }, { 3, 3, 0, 1, 0 }, { 4, 3, 0, 1, 0 }, { 4, 8, 0, 1, 0 },   /* x vertici + alfa, x alfa, x alfa + vertici, + vertici */
        { 6, 8, 0, 1, 0 }, { 7, 4, 0, 2, 0 }, { 5, 1, 0, 1, 0 }, { 4, 3, 0, 1, 0 },   /* - vertici, fusione, speculare A e B */
        { 0, 0, 0, 2, 1 } };                                                          /* uno */
    if (a[0] < 17) { st.c_fn = tab[a[0]][0]; st.c_fat = tab[a[0]][1]; st.c_loc = tab[a[0]][2]; st.c_alt = tab[a[0]][3]; st.c_inv = tab[a[0]][4]; sporco = 1; }
    return 0;
}
GLIDE(guAlphaSource)
{
    /* 0 alfa costante, 1 dei vertici, 2 della texture, 3 texture per vertici */
    static const int8_t tab[4][4] = { { 1, 0, 1, 0 }, { 1, 0, 0, 0 }, { 3, 8, 0, 1 }, { 3, 1, 0, 1 } };
    if (a[0] < 4) { st.a_fn = tab[a[0]][0]; st.a_fat = tab[a[0]][1]; st.a_loc = tab[a[0]][2]; st.a_alt = tab[a[0]][3]; st.a_inv = 0; sporco = 1; }
    return 0;
}
GLIDE(grTexCombine)
{
    /* unità, funzione e fattore per colore e alfa, inversioni: con una sola unità conta solo se il
     * risultato è il texel (funzioni "locale") o zero */
    if (a[0] == 0) {
        st.t_rgb = a[1] != 0; st.t_alfa = a[3] != 0;
        st.t_inv_rgb = a[5] != 0; st.t_inv_alfa = a[6] != 0;
        sporco = 1;
    }
    return 0;
}
GLIDE(guTexCombineFunction)
{
    /* 0 zero, 1 decal, 2 altro, 3-8 varianti col texel, 9 uno */
    if (a[0] == 0) {
        st.t_rgb = st.t_alfa = a[1] != 0 && a[1] != 2 && a[1] != 9;
        st.t_inv_rgb = st.t_inv_alfa = a[1] == 9;
        sporco = 1;
    }
    return 0;
}

/* test, fusione, profondità */
GLIDE(grAlphaTestFunction)    { st.test_fn = (int)(a[0] & 7); sporco = 1; return 0; }
GLIDE(grAlphaTestReferenceValue) { st.test_rif = a[0]; sporco = 1; return 0; }
GLIDE(grAlphaBlendFunction)   { for (int k = 0; k < 4; k++) st.blend[k] = (int)a[k]; sporco = 1; return 0; }
GLIDE(grDepthBufferMode)      { st.prof_modo = (int)a[0]; sporco = 1; return 0; }
GLIDE(grDepthBufferFunction)  { st.prof_fn = (int)(a[0] & 7); sporco = 1; return 0; }
GLIDE(grDepthMask)            { st.prof_maschera = a[0] != 0; sporco = 1; return 0; }
GLIDE(grDepthBiasLevel)       { return 0; }
GLIDE(grCullMode)             { st.cull = (int)a[0]; return 0; }
GLIDE(grClipWindow)           { st.clip[0] = (int)a[0]; st.clip[1] = (int)a[1]; st.clip[2] = (int)a[2]; st.clip[3] = (int)a[3]; sporco = 1; return 0; }
GLIDE(grChromakeyMode)        { st.chiave_on = a[0] != 0; sporco = 1; return 0; }
GLIDE(grChromakeyValue)       { st.chiave = a[0]; sporco = 1; return 0; }
GLIDE(grColorMask)            { lotto_svuota(); glColorMask(a[0] != 0, a[0] != 0, a[0] != 0, GL_TRUE); return 0; }
GLIDE(grGammaCorrectionValue) { return 0; }
GLIDE(grDitherMode)           { return 0; }

/* nebbia */
GLIDE(grFogMode)              { if (st.nebbia_modo != (int)a[0]) { st.nebbia_modo = (int)a[0]; sporco = 1; } return 0; }
GLIDE(grFogColorValue)        { if (st.nebbia_colore != a[0]) { st.nebbia_colore = a[0]; sporco = 1; } return 0; }
GLIDE(grFogTable)             { memcpy(st.nebbia, P(a[0]), 64); return 0; }
GLIDE(guFogTableIndexToW)     { float f = (float)(pow(2.0, 3.0 + (double)(a[0] >> 2)) / (8 - (a[0] & 3))); uint32_t r; memcpy(&r, &f, 4); return r; }
GLIDE(guFogGenerateExp)
{
    /* tabella, densità: nebbia = 1 - e^(-densità * w) */
    float dens;
    memcpy(&dens, &a[1], 4);
    for (int i = 0; i < 64; i++) {
        double w = pow(2.0, 3.0 + (double)(i >> 2)) / (8 - (i & 3)), f = 1.0 - exp(-dens * w);
        M8(a[0] + (uint32_t)i) = (uint8_t)(f * 255.0 + 0.5);
    }
    return 0;
}
GLIDE(guFogGenerateExp2)
{
    float dens;
    memcpy(&dens, &a[1], 4);
    for (int i = 0; i < 64; i++) {
        double w = pow(2.0, 3.0 + (double)(i >> 2)) / (8 - (i & 3)), f = 1.0 - exp(-(dens * w) * (dens * w));
        M8(a[0] + (uint32_t)i) = (uint8_t)(f * 255.0 + 0.5);
    }
    return 0;
}

/* texture */
GLIDE(grTexMinAddress)        { return 0; }
GLIDE(grTexMaxAddress)        { return tetto_tex() - 8; }
GLIDE(grTexCalcMemRequired)   { return (byte_della_catena(a[0], a[1], a[2], a[3]) + 7) & ~7u; }
GLIDE(grTexTextureMemRequired)
{
    /* opzioni (pari, dispari, tutti), GrTexInfo */
    return (byte_della_catena(M32(a[1]), M32(a[1] + 4), M32(a[1] + 8), M32(a[1] + 12)) + 7) & ~7u;
}
GLIDE(grTexDownloadMipMap)
{
    /* unità, indirizzo, livelli pari o dispari, GrTexInfo {piccolo, grande, proporzioni, formato, dati} */
    uint32_t n = byte_della_catena(M32(a[3]), M32(a[3] + 4), M32(a[3] + 8), M32(a[3] + 12));
    if ((uint64_t)a[1] + n > MEMORIA_TEXTURE) { win_log("Glide: texture fuori dalla memoria (0x%x, %u byte)", a[1], n); return 0; }
    lotto_svuota();                             /* il lotto può usare una texture che sta per sparire */
    conta_caricate++;
    if (a[1] + n > cima_tex) cima_tex = a[1] + n;
    memcpy(memoria_tex + a[1], P(M32(a[3] + 16)), n);
    scarta_texture(a[1], a[1] + n);
    return 0;
}
GLIDE(grTexDownloadMipMapLevel)
{
    /* unità, indirizzo, questo livello, il più grande, proporzioni, formato, pari o dispari, dati */
    uint32_t pos = 0, n;
    int l, h;
    for (uint32_t lod = a[3]; lod < a[2]; lod++) { misure((int)lod, (int)a[4], &l, &h); pos += (uint32_t)(l * h * byte_per_texel((int)a[5])); }
    misure((int)a[2], (int)a[4], &l, &h);
    n = (uint32_t)(l * h * byte_per_texel((int)a[5]));
    if ((uint64_t)a[1] + pos + n > MEMORIA_TEXTURE) return 0;
    lotto_svuota();
    memcpy(memoria_tex + a[1] + pos, P(a[7]), n);
    scarta_texture(a[1] + pos, a[1] + pos + n);
    return 0;
}
GLIDE(grTexSource)
{
    /* unità, indirizzo, pari o dispari, GrTexInfo */
    uint32_t info[4] = { M32(a[3]), M32(a[3] + 4), M32(a[3] + 8), M32(a[3] + 12) };
    if (a[0] != 0) return 0;
    if (attiva && attiva->ind == a[1] && attiva->info[0] == info[0] && attiva->info[1] == info[1]
        && attiva->info[2] == info[2] && attiva->info[3] == info[3]) return 0;
    attiva = trova_texture(a[1], info);
    return 0;
}
GLIDE(grTexClampMode)         { if (a[0] == 0) { st.clamp_s = a[1] != 0; st.clamp_t = a[2] != 0; } return 0; }
GLIDE(grTexFilterMode)        { if (a[0] == 0) { st.filtro_min = a[1] != 0; st.filtro_mag = a[2] != 0; } return 0; }
GLIDE(grTexMipMapMode)        { if (a[0] == 0) st.mipmap = (int)a[1]; return 0; }
GLIDE(grTexLodBiasValue)      { return 0; }
GLIDE(grTexDetailControl)     { return 0; }

/* stato salvato e rimesso: in memoria nostra, nel buffer del programma solo il numero */
static stato_glide salvati[64];
GLIDE(grGlideGetState)
{
    static int n;
    int k = n++ % 64;
    salvati[k] = st;
    M32(a[0]) = 0x534c4700u + (uint32_t)k;     /* "GLS" e il numero */
    return 0;
}
GLIDE(grGlideSetState)
{
    uint32_t v = M32(a[0]);
    if ((v & 0xffffff00u) == 0x534c4700u) { st = salvati[v & 63]; attiva = NULL; sporco = 1; }
    return 0;
}

/* scrittura diretta nello schermo: un buffer nostro, disegnato sopra all'immagine allo sblocco */
static uint16_t *lfb;
static GLuint lfb_tex;
#define LFB_VUOTO 0x0821                       /* valore messo dove il programma non scrive */
GLIDE(grLfbLock)
{
    /* tipo (1 = scrittura), buffer, modo di scrittura, origine, con la catena dei pixel, informazioni */
    uint32_t p = a[5];
    if (!lfb) lfb = win_alloca(1600 * 1200 * 2, 0);
    if (a[0] & 1) for (int k = 0; k < larg * alt; k++) lfb[k] = LFB_VUOTO;
    M32(p + 4) = G(lfb);
    M32(p + 8) = (uint32_t)larg * 2;
    M32(p + 12) = a[2] == 0xff ? 0 : a[2];      /* qualsiasi formato: 565 */
    M32(p + 16) = a[3];
    return 1;
}
GLIDE(grLfbUnlock)
{
    if (!aperta || !(a[0] & 1) || !lfb) return 1;
    lotto_svuota();
    /* da 565 a RGBA: i pixel non scritti diventano trasparenti */
    static uint32_t *rgba;
    if (!rgba) rgba = malloc(1600 * 1200 * 4);
    int scritti = 0;
    for (int k = 0; k < larg * alt; k++) {
        uint16_t v = lfb[k];
        if (v == LFB_VUOTO) { rgba[k] = 0; continue; }
        scritti++;
        rgba[k] = ((v >> 11) * 255 / 31) | ((v >> 5 & 63) * 255 / 63) << 8 | ((v & 31) * 255 / 31) << 16 | 0xff000000u;
    }
    if (!scritti) return 1;
    if (!lfb_tex) glGenTextures(1, &lfb_tex);
    glBindTexture(GL_TEXTURE_2D, lfb_tex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, larg, alt, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
    GLenum filtro = win_filtro_2d == WIN_FILTRO_PIXEL ? GL_NEAREST : GL_LINEAR;   /* come le immagini 2D */
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, filtro);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, filtro);
    /* un'immagine fatta solo di scrittura diretta (le schermate di caricamento) si mostra intera,
     * anche se c'è un ritaglio (win_gl_ritaglio): quello vale per la scena 3D */
    if (!triangoli) { win_gl_ritaglio_sospeso(1); sporco = 2; }
#ifdef WINFINTO_GL1
    gl1_lfb(lfb_tex);
    win_gl_ritaglio_sospeso(0);
    return 1;
#endif
    applica_stato(0);
    glUniform1i(u_lfb, 1);
    {   /* "nitido": i pixel si ingrandiscono interi e si sfumano solo i bordi */
        int vx, vy, vl, vh;
        win_gl_area(&vx, &vy, &vl, &vh);
        float sx = (float)(vl / larg), sy = (float)(vh / alt);
        glUniform1i(u_lfb_nitido, win_filtro_2d == WIN_FILTRO_NITIDO);
        glUniform2f(u_lfb_dim, (float)larg, (float)alt);
        glUniform2f(u_lfb_scala, sx < 1 ? 1 : sx, sy < 1 ? 1 : sy);
    }
    glDisable(GL_DEPTH_TEST); glDisable(GL_BLEND);
    float y0 = origine_basso ? -1.0f : 1.0f;
    glBegin(GL_QUADS);
    glMultiTexCoord2f(GL_TEXTURE0, 0, 0); glVertex2f(-1, y0);
    glMultiTexCoord2f(GL_TEXTURE0, 1, 0); glVertex2f(1, y0);
    glMultiTexCoord2f(GL_TEXTURE0, 1, 1); glVertex2f(1, -y0);
    glMultiTexCoord2f(GL_TEXTURE0, 0, 1); glVertex2f(-1, -y0);
    glEnd();
    sporco = 2;                                 /* rimette la texture e il resto */
    win_gl_ritaglio_sospeso(0);
    glUseProgram(programma);
    glUniform1i(u_lfb, 0);
    return 1;
}
