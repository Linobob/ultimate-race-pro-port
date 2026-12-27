/* finto.c — il gioco per PC collegato al driver VERO di Pinedra GPU (i suoi sorgenti), con la scheda finta
 * che il driver ha per le sue prove ("emulated device"). Niente finestra: serve a vedere, senza MiSTer, se le
 * nostre chiamate OpenGL 1.x passano dal driver (chiamate non previste, triangoli scartati, strada veloce) e
 * a catturare un'immagine da far disegnare al modello di Pinedra (driver/tools/render_capture.py).
 * Le funzioni SDL_GL_* sostituiscono quelle di SDL (-Wl,--wrap), come in gl_finta.c.
 *   PINEDRA_FINTO_CATTURA=DIR   cattura in DIR l'immagine dopo che compare il file DIR.vai (che viene tolto)
 *   PINEDRA_FINTO_OGNI=N        ...oppure ogni N immagini di gara, in DIR-0001, DIR-0002...   (non usato)
 */
#include <SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "gl_int.h"
#include "dev.h"

unsigned long finta_disegni, finta_vertici, finta_texture;
int finta_impronta_attiva; uint32_t finta_impronta;
void prova_immagine(void);
void *pnd_gl_get_proc(const char *name);

static SDL_Window *finestra;
static int larg = 800, alt = 600, aperto;
static pnd_dev *scheda;
static char cattura[900];

SDL_Window *__real_SDL_CreateWindow(const char *t, int x, int y, int w, int h, Uint32 f);
SDL_Window *__wrap_SDL_CreateWindow(const char *t, int x, int y, int w, int h, Uint32 f)
{
    larg = w; alt = h;
    return finestra = __real_SDL_CreateWindow(t, x, y, w, h, f & ~(Uint32)SDL_WINDOW_OPENGL);
}
static void riepilogo(void)
{
    const pnd_gl_stats *s = pnd_gl_get_stats();
    fprintf(stderr, "pinedra finto: %u immagini, %llu disegni, triangoli %llu dati e %llu alla scheda (%llu tagliati), "
            "%llu pacchetti di stato, %llu texture caricate, %llu chiamate NON PREVISTE dal driver, al massimo %u triangoli e %llu byte di vertici in un'immagine\n",
            s->frame, (unsigned long long)s->draws, (unsigned long long)s->triangles_in, (unsigned long long)s->triangles_out,
            (unsigned long long)s->clipped, (unsigned long long)s->state_packets, (unsigned long long)s->tex_uploads,
            (unsigned long long)s->unsupported, s->tri_frame_max, (unsigned long long)s->vtx_frame_max);
}
SDL_GLContext __wrap_SDL_GL_CreateContext(SDL_Window *w)
{
    (void)w;
    if (!aperto) {
        const char *c = getenv("PINEDRA_FINTO_CATTURA");
        if (c) snprintf(cattura, sizeof cattura, "%s", c);
        scheda = dev_open(1, 0);
        pnd_gl_config cfg = { larg, alt, 1, 1, 4, { 1.0, 1.0 }, NULL, c ? cattura : NULL, 0xFFFFFFFFu, 1, 0, 0, 0, 0, 0 };
        pnd_gl_create(scheda, &cfg);
        aperto = 1;
        atexit(riepilogo);
        fprintf(stderr, "pinedra finto: contesto %dx%d sul driver %s\n", larg, alt, (const char *)glGetString(GL_VERSION));
    }
    return (SDL_GLContext)(uintptr_t)1;
}
SDL_GLContext __wrap_SDL_GL_GetCurrentContext(void) { return (SDL_GLContext)(uintptr_t)aperto; }
SDL_Window *__wrap_SDL_GL_GetCurrentWindow(void) { return finestra; }
int __wrap_SDL_GL_SetSwapInterval(int n) { (void)n; return 0; }
int __wrap_SDL_GL_SetAttribute(SDL_GLattr a, int v) { (void)a; (void)v; return 0; }
SDL_bool __wrap_SDL_GL_ExtensionSupported(const char *e)
{
    const char *t = aperto ? (const char *)glGetString(GL_EXTENSIONS) : NULL, *p = t;
    size_t n = strlen(e);
    while (p && (p = strstr(p, e))) { if ((p == t || p[-1] == ' ') && (p[n] == ' ' || !p[n])) return SDL_TRUE; p += n; }
    return SDL_FALSE;
}
void *__wrap_SDL_GL_GetProcAddress(const char *n) { return pnd_gl_get_proc(n); }
void __wrap_SDL_GL_GetDrawableSize(SDL_Window *w, int *l, int *h) { (void)w; if (l) *l = larg; if (h) *h = alt; }
void __wrap_SDL_GL_SwapWindow(SDL_Window *w)
{
    (void)w;
    if (!aperto) return;
    const pnd_gl_stats *s = pnd_gl_get_stats();
    static uint64_t tri, dis;
    finta_vertici += (unsigned long)(s->triangles_in - tri) * 3; finta_disegni += (unsigned long)(s->draws - dis);
    tri = s->triangles_in; dis = s->draws;
    if (cattura[0]) {
        char vai[1000];
        snprintf(vai, sizeof vai, "%s.vai", cattura);
        if (access(vai, F_OK) == 0) { unlink(vai); g->cfg.capture_frame = g->frame; }
    }
    pnd_gl_swap();
    if (s->frame % 600 == 599) riepilogo();
    prova_immagine();
}
