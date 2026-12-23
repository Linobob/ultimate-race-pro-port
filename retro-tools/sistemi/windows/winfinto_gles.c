/* winfinto_gles.c — le parti di OpenGL "vecchio" usate dagli strati SDL, rifatte sopra WebGL 2
 * (OpenGL ES 3.0) per il browser. Vedi winfinto_gles.h. Compilato solo con Emscripten.
 *
 * - glBegin/glEnd: i vertici si raccolgono qui e si disegnano tutti insieme a glEnd con un buffer
 *   (i quadrilateri diventano due triangoli);
 * - shader GLSL 1.20 del progetto: si riscrivono in GLSL ES 1.00 (gl_Vertex, gl_Color,
 *   gl_MultiTexCoord0/1 diventano attributi nostri, con le posizioni fissate prima del link);
 * - senza shader (glUseProgram(0)) si usa uno shader nostro che fa quello che faceva OpenGL fisso:
 *   matrici (glOrtho), colore, texture se GL_TEXTURE_2D è acceso;
 * - glPushAttrib/glPopAttrib salvano gli stati che contano davvero qui.
 * (retro-tools, licenza MIT) */
#ifdef __EMSCRIPTEN__
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "winfinto_gles.h"
#undef glBegin
#undef glEnd
#undef glVertex4f
#undef glColor4f
#undef glMultiTexCoord2f
#undef glMatrixMode
#undef glLoadIdentity
#undef glOrtho
#undef glPushMatrix
#undef glPopMatrix
#undef glPushAttrib
#undef glPopAttrib
#undef glEnable
#undef glDisable
#undef glUseProgram
#undef glCreateShader
#undef glShaderSource
#undef glLinkProgram
#undef glGetIntegerv
#undef glReadPixels
#undef glActiveTexture

void win_log(const char *formato, ...);

typedef struct { float pos[4], col[4], t0[2], t1[2]; } vertice;
enum { A_POS, A_COL, A_T0, A_T1 };

static vertice *vertici;
static int n_vertici, max_vertici;
static GLenum modo_corrente;
static vertice attuale = { { 0, 0, 0, 1 }, { 1, 1, 1, 1 }, { 0, 0 }, { 0, 0 } };
static GLuint vbo, vao, nostro, programma_utente;
static GLint u_mat, u_tex, u_usa_tex;
static GLenum unita_attiva = GL_TEXTURE0;
static int tex2d;

/* --- matrici --------------------------------------------------------------------------------- */
typedef struct { float m[16]; } matrice;
static matrice pila_m[2][16] = { [0][0] = { { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1 } },
                                 [1][0] = { { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1 } } };
static int cima_m[2], quale_m;          /* 0 modelview, 1 projection */

static void per(float *r, const float *a, const float *b)       /* r = a * b, per colonne */
{
    float t[16];
    for (int c = 0; c < 4; c++)
        for (int l = 0; l < 4; l++) {
            float s = 0;
            for (int k = 0; k < 4; k++) s += a[k * 4 + l] * b[c * 4 + k];
            t[c * 4 + l] = s;
        }
    memcpy(r, t, sizeof t);
}

void wgl_MatrixMode(GLenum m) { quale_m = m == GL_PROJECTION; }
void wgl_LoadIdentity(void)
{
    float *m = pila_m[quale_m][cima_m[quale_m]].m;
    memset(m, 0, 16 * sizeof(float));
    m[0] = m[5] = m[10] = m[15] = 1;
}
void wgl_Ortho(double l, double r, double b, double t, double n, double f)
{
    float o[16] = { 0 };
    o[0] = (float)(2 / (r - l)); o[5] = (float)(2 / (t - b)); o[10] = (float)(-2 / (f - n));
    o[12] = (float)(-(r + l) / (r - l)); o[13] = (float)(-(t + b) / (t - b)); o[14] = (float)(-(f + n) / (f - n)); o[15] = 1;
    float *m = pila_m[quale_m][cima_m[quale_m]].m;
    per(m, m, o);
}
void wgl_PushMatrix(void)
{
    if (cima_m[quale_m] >= 15) return;
    pila_m[quale_m][cima_m[quale_m] + 1] = pila_m[quale_m][cima_m[quale_m]];
    cima_m[quale_m]++;
}
void wgl_PopMatrix(void) { if (cima_m[quale_m]) cima_m[quale_m]--; }

/* --- shader ---------------------------------------------------------------------------------- */
static GLenum tipi[4096];

GLuint wgl_CreateShader(GLenum tipo)
{
    GLuint s = glCreateShader(tipo);
    if (s < 4096) tipi[s] = tipo;
    return s;
}

static void sostituisci(char **testo, const char *cosa, const char *con)
{
    size_t lc = strlen(cosa), lr = strlen(con);
    for (char *p = strstr(*testo, cosa); p; p = strstr(p + lr, cosa)) {
        size_t prima = (size_t)(p - *testo), resto = strlen(p + lc);
        char *n = malloc(prima + lr + resto + 1);
        memcpy(n, *testo, prima); memcpy(n + prima, con, lr); memcpy(n + prima + lr, p + lc, resto + 1);
        free(*testo); *testo = n; p = n + prima;
    }
}

void wgl_ShaderSource(GLuint s, GLsizei n, const GLchar *const *testi, const GLint *lunghezze)
{
    size_t tot = 1;
    for (GLsizei k = 0; k < n; k++) tot += lunghezze && lunghezze[k] >= 0 ? (size_t)lunghezze[k] : strlen(testi[k]);
    char *t = malloc(tot);
    t[0] = 0;
    for (GLsizei k = 0; k < n; k++) {
        if (lunghezze && lunghezze[k] >= 0) strncat(t, testi[k], (size_t)lunghezze[k]);
        else strcat(t, testi[k]);
    }
    int vertici_s = s < 4096 && tipi[s] == GL_VERTEX_SHADER;
    sostituisci(&t, "#version 120\n", vertici_s
        ? "#version 100\nprecision highp float; precision highp int;\n"
          "attribute vec4 wv_pos; attribute vec4 wv_col; attribute vec4 wv_t0; attribute vec4 wv_t1;\n"
        : "#version 100\nprecision highp float; precision highp int;\n");
    if (vertici_s) {
        sostituisci(&t, "gl_Vertex", "wv_pos");
        sostituisci(&t, "gl_Color", "wv_col");
        sostituisci(&t, "gl_MultiTexCoord0", "wv_t0");
        sostituisci(&t, "gl_MultiTexCoord1", "wv_t1");
    }
    const GLchar *uno = t;
    glShaderSource(s, 1, &uno, NULL);
    free(t);
}

void wgl_LinkProgram(GLuint p)
{
    glBindAttribLocation(p, A_POS, "wv_pos");
    glBindAttribLocation(p, A_COL, "wv_col");
    glBindAttribLocation(p, A_T0, "wv_t0");
    glBindAttribLocation(p, A_T1, "wv_t1");
    glLinkProgram(p);
    GLint ok = 0;
    glGetProgramiv(p, GL_LINK_STATUS, &ok);
    if (!ok) {
        char log[1024] = "";
        glGetProgramInfoLog(p, sizeof log, NULL, log);
        win_log("WebGL: shader non collegato: %s", log);
    }
}

static GLuint compila(GLenum tipo, const char *testo)
{
    GLuint s = glCreateShader(tipo);
    glShaderSource(s, 1, &testo, NULL);
    glCompileShader(s);
    GLint ok = 0;
    glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) { char log[1024] = ""; glGetShaderInfoLog(s, sizeof log, NULL, log); win_log("WebGL: shader nostro: %s", log); }
    return s;
}

static void prepara(void)
{
    if (nostro) return;
    nostro = glCreateProgram();
    glAttachShader(nostro, compila(GL_VERTEX_SHADER,
        "#version 100\nprecision highp float;\n"
        "attribute vec4 wv_pos; attribute vec4 wv_col; attribute vec4 wv_t0;\n"
        "uniform mat4 wv_mat; varying vec4 col; varying vec2 tc;\n"
        "void main() { gl_Position = wv_mat * wv_pos; col = wv_col; tc = wv_t0.xy; }\n"));
    glAttachShader(nostro, compila(GL_FRAGMENT_SHADER,
        "#version 100\nprecision highp float;\n"
        "uniform sampler2D wv_tex; uniform int wv_usa_tex; varying vec4 col; varying vec2 tc;\n"
        "void main() { gl_FragColor = wv_usa_tex != 0 ? texture2D(wv_tex, tc) * col : col; }\n"));
    wgl_LinkProgram(nostro);
    u_mat = glGetUniformLocation(nostro, "wv_mat");
    u_tex = glGetUniformLocation(nostro, "wv_tex");
    u_usa_tex = glGetUniformLocation(nostro, "wv_usa_tex");
    glGenBuffers(1, &vbo);
    glGenVertexArrays(1, &vao);
    glBindVertexArray(vao);
    glBindBuffer(GL_ARRAY_BUFFER, vbo);
    glEnableVertexAttribArray(A_POS); glVertexAttribPointer(A_POS, 4, GL_FLOAT, GL_FALSE, sizeof(vertice), (void *)0);
    glEnableVertexAttribArray(A_COL); glVertexAttribPointer(A_COL, 4, GL_FLOAT, GL_FALSE, sizeof(vertice), (void *)16);
    glEnableVertexAttribArray(A_T0); glVertexAttribPointer(A_T0, 2, GL_FLOAT, GL_FALSE, sizeof(vertice), (void *)32);
    glEnableVertexAttribArray(A_T1); glVertexAttribPointer(A_T1, 2, GL_FLOAT, GL_FALSE, sizeof(vertice), (void *)40);
}

void wgl_UseProgram(GLuint p) { programma_utente = p; glUseProgram(p); }

void wgl_ActiveTexture(GLenum u) { unita_attiva = u; glActiveTexture(u); }

/* --- glBegin / glEnd ------------------------------------------------------------------------- */
void wgl_Begin(GLenum modo) { modo_corrente = modo; n_vertici = 0; }

static void aggiungi(const vertice *v)
{
    if (n_vertici == max_vertici) {
        max_vertici = max_vertici ? max_vertici * 2 : 1024;
        vertici = realloc(vertici, (size_t)max_vertici * sizeof(vertice));
    }
    vertici[n_vertici++] = *v;
}

void wgl_Vertex4f(float x, float y, float z, float w)
{
    vertice v = attuale;
    v.pos[0] = x; v.pos[1] = y; v.pos[2] = z; v.pos[3] = w;
    if (modo_corrente == GL_QUADS && (n_vertici % 6) == 3) {        /* quarto vertice: chiude due triangoli */
        vertice a = vertici[n_vertici - 3], c = vertici[n_vertici - 1];
        aggiungi(&a); aggiungi(&c);
    }
    aggiungi(&v);
}

void wgl_Color4f(float r, float g, float b, float a) { attuale.col[0] = r; attuale.col[1] = g; attuale.col[2] = b; attuale.col[3] = a; }
void wgl_MultiTexCoord2f(GLenum unita, float s, float t)
{
    float *d = unita == GL_TEXTURE1 ? attuale.t1 : attuale.t0;
    d[0] = s; d[1] = t;
}

void wgl_End(void)
{
    if (!n_vertici) return;
    prepara();                  /* il nostro VAO resta legato: nessun altro ne usa */
    glBindBuffer(GL_ARRAY_BUFFER, vbo);
    glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)n_vertici * (GLsizeiptr)sizeof(vertice), vertici, GL_STREAM_DRAW);
    if (!programma_utente) {
        float m[16];
        per(m, pila_m[1][cima_m[1]].m, pila_m[0][cima_m[0]].m);
        glUseProgram(nostro);
        glUniformMatrix4fv(u_mat, 1, GL_FALSE, m);
        glUniform1i(u_usa_tex, tex2d);
        glUniform1i(u_tex, (GLint)(unita_attiva - GL_TEXTURE0));
    }
    glDrawArrays(modo_corrente == GL_QUADS ? GL_TRIANGLES : modo_corrente, 0, n_vertici - (modo_corrente == GL_QUADS ? n_vertici % 6 : 0));
    if (!programma_utente) glUseProgram(0);
    n_vertici = 0;
}

/* --- stati ----------------------------------------------------------------------------------- */
void wgl_Enable(GLenum cosa)
{
    if (cosa == GL_TEXTURE_2D) tex2d = 1;
    else if (cosa != GL_ALPHA_TEST && cosa != GL_FOG && cosa != GL_MULTISAMPLE) glEnable(cosa);
}
void wgl_Disable(GLenum cosa)
{
    if (cosa == GL_TEXTURE_2D) tex2d = 0;
    else if (cosa != GL_ALPHA_TEST && cosa != GL_FOG && cosa != GL_MULTISAMPLE) glDisable(cosa);
}

void wgl_GetIntegerv(GLenum cosa, GLint *v)
{
    if (cosa == GL_CURRENT_PROGRAM) { *v = (GLint)programma_utente; return; }
    if (cosa == GL_ACTIVE_TEXTURE) { *v = (GLint)unita_attiva; return; }
    glGetIntegerv(cosa, v);
}

typedef struct {
    GLboolean forbice, miscela, profondita, facce, maschera_prof, colori[4];
    int tex;
    GLint scatola[4], vista[4], misc[4], fn_prof;
    GLfloat pulizia[4];
} attributi;
static attributi pila_a[8];
static int cima_a;

void wgl_PushAttrib(GLbitfield bit)
{
    (void)bit;
    if (cima_a >= 8) return;
    attributi *a = &pila_a[cima_a++];
    a->forbice = glIsEnabled(GL_SCISSOR_TEST); a->miscela = glIsEnabled(GL_BLEND);
    a->profondita = glIsEnabled(GL_DEPTH_TEST); a->facce = glIsEnabled(GL_CULL_FACE);
    a->tex = tex2d;
    glGetBooleanv(GL_DEPTH_WRITEMASK, &a->maschera_prof);
    glGetBooleanv(GL_COLOR_WRITEMASK, a->colori);
    glGetIntegerv(GL_SCISSOR_BOX, a->scatola);
    glGetIntegerv(GL_VIEWPORT, a->vista);
    glGetIntegerv(GL_BLEND_SRC_RGB, &a->misc[0]); glGetIntegerv(GL_BLEND_DST_RGB, &a->misc[1]);
    glGetIntegerv(GL_BLEND_SRC_ALPHA, &a->misc[2]); glGetIntegerv(GL_BLEND_DST_ALPHA, &a->misc[3]);
    glGetIntegerv(GL_DEPTH_FUNC, &a->fn_prof);
    glGetFloatv(GL_COLOR_CLEAR_VALUE, a->pulizia);
}

static void stato(GLenum cosa, GLboolean si) { if (si) glEnable(cosa); else glDisable(cosa); }

void wgl_PopAttrib(void)
{
    if (!cima_a) return;
    attributi *a = &pila_a[--cima_a];
    stato(GL_SCISSOR_TEST, a->forbice); stato(GL_BLEND, a->miscela);
    stato(GL_DEPTH_TEST, a->profondita); stato(GL_CULL_FACE, a->facce);
    tex2d = a->tex;
    glDepthMask(a->maschera_prof);
    glColorMask(a->colori[0], a->colori[1], a->colori[2], a->colori[3]);
    glScissor(a->scatola[0], a->scatola[1], a->scatola[2], a->scatola[3]);
    glViewport(a->vista[0], a->vista[1], a->vista[2], a->vista[3]);
    glBlendFuncSeparate((GLenum)a->misc[0], (GLenum)a->misc[1], (GLenum)a->misc[2], (GLenum)a->misc[3]);
    glDepthFunc((GLenum)a->fn_prof);
    glClearColor(a->pulizia[0], a->pulizia[1], a->pulizia[2], a->pulizia[3]);
}

/* WebGL legge sempre in RGBA: per GL_RGB si converte. */
void wgl_ReadPixels(GLint x, GLint y, GLsizei l, GLsizei h, GLenum formato, GLenum tipo, void *p)
{
    if (formato != GL_RGB || tipo != GL_UNSIGNED_BYTE) { glReadPixels(x, y, l, h, formato, tipo, p); return; }
    unsigned char *t = malloc((size_t)l * (size_t)h * 4), *d = p;
    if (!t) return;
    glPixelStorei(GL_PACK_ALIGNMENT, 4);
    glReadPixels(x, y, l, h, GL_RGBA, GL_UNSIGNED_BYTE, t);
    for (size_t k = 0; k < (size_t)l * (size_t)h; k++) { d[3 * k] = t[4 * k]; d[3 * k + 1] = t[4 * k + 1]; d[3 * k + 2] = t[4 * k + 2]; }
    free(t);
}
#endif
