/* gl_finta.c — OpenGL e finestra che non disegnano niente (prova sul MiSTer, nota 72).
 * Servono a misurare quanto pesa sull'ARM tutto il resto: il gioco tradotto, il Windows finto e la nostra Glide.
 * Contano i disegni e i vertici. Le funzioni SDL_GL_* sostituiscono quelle di SDL (-Wl,--wrap). */
#define GL_GLEXT_PROTOTYPES
#include <SDL.h>
#include <SDL_opengl.h>
#include <string.h>
#include <stdint.h>

unsigned long finta_disegni, finta_vertici, finta_texture;
void prova_immagine(void);                      /* prova.c: un'immagine finita */

const GLubyte * APIENTRY glGetString(GLenum n) { (void)n; return (const GLubyte *)"3.0 finta (niente disegno)"; }
static GLuint prossimo = 1;
static void numeri(GLsizei n, GLuint *v) { for (int k = 0; k < n; k++) v[k] = prossimo++; }
void APIENTRY glGenTextures(GLsizei n, GLuint *v) { numeri(n, v); }
void APIENTRY glGenFramebuffers(GLsizei n, GLuint *v) { numeri(n, v); }
void APIENTRY glGenRenderbuffers(GLsizei n, GLuint *v) { numeri(n, v); }
GLuint APIENTRY glCreateShader(GLenum t) { (void)t; return prossimo++; }
GLuint APIENTRY glCreateProgram(void) { return prossimo++; }
GLint APIENTRY glGetUniformLocation(GLuint p, const GLchar *n) { (void)p; (void)n; return 0; }
void APIENTRY glGetShaderiv(GLuint s, GLenum c, GLint *v) { (void)s; (void)c; *v = 1; }
void APIENTRY glGetProgramiv(GLuint s, GLenum c, GLint *v) { (void)s; (void)c; *v = 1; }
void APIENTRY glGetIntegerv(GLenum c, GLint *v)
{
    *v = c == GL_MAX_TEXTURE_SIZE ? 2048 : c == GL_MAX_TEXTURE_IMAGE_UNITS ? 16 : 0;
    if (c == GL_VIEWPORT || c == GL_SCISSOR_BOX) { v[0] = v[1] = 0; v[2] = 640; v[3] = 480; }
}
void APIENTRY glGetFloatv(GLenum c, GLfloat *v) { (void)c; *v = 0; }
GLenum APIENTRY glCheckFramebufferStatus(GLenum t) { (void)t; return GL_FRAMEBUFFER_COMPLETE; }
void APIENTRY glBegin(GLenum t) { (void)t; }
void APIENTRY glEnd(void) { finta_disegni++; }
/* un vertice va almeno scritto da qualche parte: lo si tiene, perché il compilatore non butti via il calcolo */
volatile GLfloat finta_ultimo[4];
/* Per confrontare due costruzioni (prova.c, con l'orologio finto): un'impronta di tutto quello che si manda a disegnare. */
int finta_impronta_attiva;
uint32_t finta_impronta = 2166136261u;
static void impronta(const GLfloat *v, int n)
{
    for (int k = 0; k < n; k++) { uint32_t b; memcpy(&b, &v[k], 4); finta_impronta = (finta_impronta ^ b) * 16777619u; }
}
void APIENTRY glVertex4f(GLfloat x, GLfloat y, GLfloat z, GLfloat w)
{
    finta_ultimo[0] = x; finta_ultimo[1] = y; finta_ultimo[2] = z; finta_ultimo[3] = w; finta_vertici++;
    if (finta_impronta_attiva) { GLfloat v[4] = { x, y, z, w }; impronta(v, 4); }
}
void APIENTRY glColor4f(GLfloat r, GLfloat g, GLfloat b, GLfloat a) { if (finta_impronta_attiva) { GLfloat v[4] = { r, g, b, a }; impronta(v, 4); } }
void APIENTRY glMultiTexCoord2f(GLenum u, GLfloat s, GLfloat q) { (void)u; if (finta_impronta_attiva) { GLfloat v[2] = { s, q }; impronta(v, 2); } }
void APIENTRY glActiveTexture(GLenum texture) { (void)texture; }
void APIENTRY glAttachShader(GLuint program, GLuint shader) { (void)program; (void)shader; }
void APIENTRY glBindFramebuffer(GLenum target, GLuint framebuffer) { (void)target; (void)framebuffer; }
void APIENTRY glBindRenderbuffer(GLenum target, GLuint renderbuffer) { (void)target; (void)renderbuffer; }
void APIENTRY glBindTexture(GLenum target, GLuint texture) { (void)target; (void)texture; }
void APIENTRY glBlendFunc(GLenum sfactor, GLenum dfactor) { (void)sfactor; (void)dfactor; }
void APIENTRY glBlendFuncSeparate(GLenum sfactorRGB, GLenum dfactorRGB, GLenum sfactorAlpha, GLenum dfactorAlpha) { (void)sfactorRGB; (void)dfactorRGB; (void)sfactorAlpha; (void)dfactorAlpha; }
void APIENTRY glBlitFramebuffer(GLint srcX0, GLint srcY0, GLint srcX1, GLint srcY1, GLint dstX0, GLint dstY0, GLint dstX1, GLint dstY1, GLbitfield mask, GLenum filter) { (void)srcX0; (void)srcY0; (void)srcX1; (void)srcY1; (void)dstX0; (void)dstY0; (void)dstX1; (void)dstY1; (void)mask; (void)filter; }
void APIENTRY glClear(GLbitfield mask) { (void)mask; }
void APIENTRY glClearColor(GLclampf red, GLclampf green, GLclampf blue, GLclampf alpha) { (void)red; (void)green; (void)blue; (void)alpha; }
void APIENTRY glClearDepth(GLclampd depth) { (void)depth; }
void APIENTRY glColor3f(GLfloat red, GLfloat green, GLfloat blue) { (void)red; (void)green; (void)blue; }
void APIENTRY glColorMask(GLboolean red, GLboolean green, GLboolean blue, GLboolean alpha) { (void)red; (void)green; (void)blue; (void)alpha; }
void APIENTRY glCompileShader(GLuint shader) { (void)shader; }
void APIENTRY glCopyTexImage2D(GLenum target, GLint level, GLenum internalformat, GLint x, GLint y, GLsizei width, GLsizei height, GLint border) { (void)target; (void)level; (void)internalformat; (void)x; (void)y; (void)width; (void)height; (void)border; }
void APIENTRY glCopyTexSubImage2D(GLenum target, GLint level, GLint xoffset, GLint yoffset, GLint x, GLint y, GLsizei width, GLsizei height) { (void)target; (void)level; (void)xoffset; (void)yoffset; (void)x; (void)y; (void)width; (void)height; }
void APIENTRY glDeleteFramebuffers(GLsizei n, const GLuint *framebuffers) { (void)n; (void)framebuffers; }
void APIENTRY glDeleteRenderbuffers(GLsizei n, const GLuint *renderbuffers) { (void)n; (void)renderbuffers; }
void APIENTRY glDeleteTextures(GLsizei n, const GLuint *textures) { (void)n; (void)textures; }
void APIENTRY glDepthFunc(GLenum func) { (void)func; }
void APIENTRY glDepthMask(GLboolean flag) { (void)flag; }
void APIENTRY glDisable(GLenum cap) { (void)cap; }
void APIENTRY glEnable(GLenum cap) { (void)cap; }
void APIENTRY glFramebufferRenderbuffer(GLenum target, GLenum attachment, GLenum renderbuffertarget, GLuint renderbuffer) { (void)target; (void)attachment; (void)renderbuffertarget; (void)renderbuffer; }
void APIENTRY glGenerateMipmap(GLenum target) { (void)target; }
void APIENTRY glGetShaderInfoLog(GLuint shader, GLsizei bufSize, GLsizei *length, GLchar *infoLog) { (void)shader; (void)bufSize; (void)length; (void)infoLog; }
void APIENTRY glLinkProgram(GLuint program) { (void)program; }
void APIENTRY glLoadIdentity(void) {  }
void APIENTRY glMatrixMode(GLenum mode) { (void)mode; }
void APIENTRY glOrtho(GLdouble left, GLdouble right, GLdouble bottom, GLdouble top, GLdouble near_val, GLdouble far_val) { (void)left; (void)right; (void)bottom; (void)top; (void)near_val; (void)far_val; }
void APIENTRY glPixelStorei(GLenum pname, GLint param) { (void)pname; (void)param; }
void APIENTRY glPopAttrib(void) {  }
void APIENTRY glPopClientAttrib(void) {  }
void APIENTRY glPopMatrix(void) {  }
void APIENTRY glPushAttrib(GLbitfield mask) { (void)mask; }
void APIENTRY glPushClientAttrib(GLbitfield mask) { (void)mask; }
void APIENTRY glPushMatrix(void) {  }
void APIENTRY glReadPixels(GLint x, GLint y, GLsizei width, GLsizei height, GLenum format, GLenum type, GLvoid *pixels) { (void)x; (void)y; (void)width; (void)height; (void)format; (void)type; (void)pixels; }
void APIENTRY glRenderbufferStorageMultisample(GLenum target, GLsizei samples, GLenum internalformat, GLsizei width, GLsizei height) { (void)target; (void)samples; (void)internalformat; (void)width; (void)height; }
void APIENTRY glScissor(GLint x, GLint y, GLsizei width, GLsizei height) { (void)x; (void)y; (void)width; (void)height; }
void APIENTRY glShaderSource(GLuint shader, GLsizei count, const GLchar *const*string, const GLint *length) { (void)shader; (void)count; (void)string; (void)length; }
void APIENTRY glTexCoord2f(GLfloat s, GLfloat t) { (void)s; (void)t; }
void APIENTRY glTexImage2D(GLenum target, GLint level, GLint internalFormat, GLsizei width, GLsizei height, GLint border, GLenum format, GLenum type, const GLvoid *pixels) { (void)target; (void)level; (void)internalFormat; (void)width; (void)height; (void)border; (void)format; (void)type; (void)pixels; }
void APIENTRY glTexParameterf(GLenum target, GLenum pname, GLfloat param) { (void)target; (void)pname; (void)param; }
void APIENTRY glTexParameteri(GLenum target, GLenum pname, GLint param) { (void)target; (void)pname; (void)param; }
void APIENTRY glTexSubImage2D(GLenum target, GLint level, GLint xoffset, GLint yoffset, GLsizei width, GLsizei height, GLenum format, GLenum type, const GLvoid *pixels) { (void)target; (void)level; (void)xoffset; (void)yoffset; (void)width; (void)height; (void)format; (void)type; (void)pixels; }
void APIENTRY glUniform1f(GLint location, GLfloat v0) { (void)location; (void)v0; }
void APIENTRY glUniform1i(GLint location, GLint v0) { (void)location; (void)v0; }
void APIENTRY glUniform2f(GLint location, GLfloat v0, GLfloat v1) { (void)location; (void)v0; (void)v1; }
void APIENTRY glUniform3fv(GLint location, GLsizei count, const GLfloat *value) { (void)location; (void)count; (void)value; }
void APIENTRY glUniform4fv(GLint location, GLsizei count, const GLfloat *value) { (void)location; (void)count; (void)value; }
void APIENTRY glUseProgram(GLuint program) { (void)program; }
void APIENTRY glVertex2f(GLfloat x, GLfloat y) { (void)x; (void)y; }
void APIENTRY glVertex2i(GLint x, GLint y) { (void)x; (void)y; }
void APIENTRY glViewport(GLint x, GLint y, GLsizei width, GLsizei height) { (void)x; (void)y; (void)width; (void)height; }

/* la finestra: quella "dummy" di SDL, senza OpenGL */
SDL_Window *__real_SDL_CreateWindow(const char *t, int x, int y, int l, int h, Uint32 o);
SDL_Window *__wrap_SDL_CreateWindow(const char *t, int x, int y, int l, int h, Uint32 o) { return __real_SDL_CreateWindow(t, x, y, l, h, o & ~(Uint32)SDL_WINDOW_OPENGL); }
static int un_contesto;
SDL_GLContext __wrap_SDL_GL_CreateContext(SDL_Window *w) { (void)w; return &un_contesto; }
SDL_GLContext __wrap_SDL_GL_GetCurrentContext(void) { return &un_contesto; }
int __wrap_SDL_GL_SetSwapInterval(int n) { (void)n; return 0; }
int __wrap_SDL_GL_SetAttribute(SDL_GLattr a, int v) { (void)a; (void)v; return 0; }
SDL_bool __wrap_SDL_GL_ExtensionSupported(const char *e) { (void)e; return SDL_FALSE; }
void __wrap_SDL_GL_GetDrawableSize(SDL_Window *w, int *l, int *h) { SDL_GetWindowSize(w, l, h); }
void __wrap_SDL_GL_SwapWindow(SDL_Window *w) { (void)w; prova_immagine(); }
