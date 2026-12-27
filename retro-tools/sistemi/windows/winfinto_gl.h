/* winfinto_gl.h — OpenGL per gli strati SDL (winfinto_sdl.c, winfinto_glide.c, winfinto_menu.c).
 * Su Linux le funzioni oltre OpenGL 1.1 si collegano direttamente; su Windows opengl32.dll ha solo
 * la 1.1 e le altre vanno chieste al driver dopo aver creato il contesto: win_gl_carica() le
 * prende con SDL_GL_GetProcAddress, e qui sotto i loro nomi diventano i puntatori.
 * (retro-tools, licenza MIT) */
#ifndef WINFINTO_GL_H
#define WINFINTO_GL_H
#include <SDL.h>
#ifdef __EMSCRIPTEN__
#include "winfinto_gles.h"         /* nel browser: WebGL 2, con le parti vecchie rifatte da noi */
#else
#ifndef _WIN32
#define GL_GLEXT_PROTOTYPES
#endif
#include <SDL_opengl.h>
#endif

int win_gl_carica(void);       /* 0 se tutte le funzioni ci sono (su Linux non fa niente) */

#ifdef WINFINTO_GL1
/* OpenGL 1.x senza shader (`winfinto.py costruisci --gl1`): per i driver a funzioni fisse, come quello di
 * Pinedra GPU sul MiSTer. Shader e immagini fuori schermo non ci sono: i loro nomi diventano funzioni
 * vuote che rispondono "non riuscito", così gli strati SDL prendono da soli la strada senza
 * (niente antialias nostro, niente filtro "nitido", gamma fatta dalla Glide). */
static inline GLuint win_gl1_zero(void) { return 0; }
static inline void win_gl1_esito(GLint *v) { if (v) *v = 0; }
static inline void win_gl1_testo(GLsizei n, GLsizei *l, char *t) { if (n > 0 && t) t[0] = 0; if (l) *l = 0; }
#define glCreateShader(tipo) win_gl1_zero()
#define glCreateProgram() win_gl1_zero()
#define glShaderSource(s, n, testi, lunghezze) ((void)0)
#define glCompileShader(s) ((void)0)
#define glAttachShader(p, s) ((void)0)
#define glLinkProgram(p) ((void)0)
#define glUseProgram(p) ((void)(p))
#define glGetShaderiv(s, cosa, v) win_gl1_esito(v)
#define glGetProgramiv(p, cosa, v) win_gl1_esito(v)
#define glGetShaderInfoLog(s, n, l, t) win_gl1_testo(n, l, t)
#define glGetUniformLocation(p, nome) (-1)
#define glUniform1i(u, v) ((void)0)
#define glUniform1f(u, v) ((void)0)
#define glUniform2f(u, a, b) ((void)0)
#define glUniform3fv(u, n, v) ((void)0)
#define glUniform4fv(u, n, v) ((void)0)
#define glGenFramebuffers(n, v) ((void)0)
#define glDeleteFramebuffers(n, v) ((void)0)
#define glBindFramebuffer(dove, f) ((void)0)
#define glGenRenderbuffers(n, v) ((void)0)
#define glDeleteRenderbuffers(n, v) ((void)0)
#define glBindRenderbuffer(dove, r) ((void)0)
#define glRenderbufferStorageMultisample(dove, n, formato, l, h) ((void)0)
#define glFramebufferRenderbuffer(dove, attacco, tipo, r) ((void)0)
#define glCheckFramebufferStatus(dove) 0
#define glBlitFramebuffer(a, b, c, d, e, f, g, h, i, j) ((void)0)
#endif

#ifdef _WIN32
typedef void (APIENTRY *win_pfn_multitexcoord2f)(GLenum, GLfloat, GLfloat);
#define WIN_GL_FUNZIONI(X) \
    X(PFNGLACTIVETEXTUREPROC, glActiveTexture) X(PFNGLATTACHSHADERPROC, glAttachShader) \
    X(PFNGLBINDFRAMEBUFFERPROC, glBindFramebuffer) X(PFNGLBINDRENDERBUFFERPROC, glBindRenderbuffer) \
    X(PFNGLBLENDFUNCSEPARATEPROC, glBlendFuncSeparate) X(PFNGLBLITFRAMEBUFFERPROC, glBlitFramebuffer) \
    X(PFNGLCHECKFRAMEBUFFERSTATUSPROC, glCheckFramebufferStatus) X(PFNGLCOMPILESHADERPROC, glCompileShader) \
    X(PFNGLCREATEPROGRAMPROC, glCreateProgram) X(PFNGLCREATESHADERPROC, glCreateShader) \
    X(PFNGLDELETEFRAMEBUFFERSPROC, glDeleteFramebuffers) X(PFNGLDELETERENDERBUFFERSPROC, glDeleteRenderbuffers) \
    X(PFNGLFRAMEBUFFERRENDERBUFFERPROC, glFramebufferRenderbuffer) X(PFNGLGENFRAMEBUFFERSPROC, glGenFramebuffers) \
    X(PFNGLGENRENDERBUFFERSPROC, glGenRenderbuffers) X(PFNGLGENERATEMIPMAPPROC, glGenerateMipmap) \
    X(PFNGLGETPROGRAMIVPROC, glGetProgramiv) X(PFNGLGETSHADERINFOLOGPROC, glGetShaderInfoLog) \
    X(PFNGLGETSHADERIVPROC, glGetShaderiv) X(PFNGLGETUNIFORMLOCATIONPROC, glGetUniformLocation) \
    X(PFNGLLINKPROGRAMPROC, glLinkProgram) X(win_pfn_multitexcoord2f, glMultiTexCoord2f) \
    X(PFNGLRENDERBUFFERSTORAGEMULTISAMPLEPROC, glRenderbufferStorageMultisample) X(PFNGLSHADERSOURCEPROC, glShaderSource) \
    X(PFNGLUNIFORM1FPROC, glUniform1f) X(PFNGLUNIFORM1IPROC, glUniform1i) X(PFNGLUNIFORM2FPROC, glUniform2f) \
    X(PFNGLUNIFORM3FVPROC, glUniform3fv) X(PFNGLUNIFORM4FVPROC, glUniform4fv) X(PFNGLUSEPROGRAMPROC, glUseProgram)
#define WIN_GL_DICHIARA(tipo, nome) extern tipo win_##nome;
WIN_GL_FUNZIONI(WIN_GL_DICHIARA)
#define glActiveTexture win_glActiveTexture
#define glAttachShader win_glAttachShader
#define glBindFramebuffer win_glBindFramebuffer
#define glBindRenderbuffer win_glBindRenderbuffer
#define glBlendFuncSeparate win_glBlendFuncSeparate
#define glBlitFramebuffer win_glBlitFramebuffer
#define glCheckFramebufferStatus win_glCheckFramebufferStatus
#define glCompileShader win_glCompileShader
#define glCreateProgram win_glCreateProgram
#define glCreateShader win_glCreateShader
#define glDeleteFramebuffers win_glDeleteFramebuffers
#define glDeleteRenderbuffers win_glDeleteRenderbuffers
#define glFramebufferRenderbuffer win_glFramebufferRenderbuffer
#define glGenFramebuffers win_glGenFramebuffers
#define glGenRenderbuffers win_glGenRenderbuffers
#define glGenerateMipmap win_glGenerateMipmap
#define glGetProgramiv win_glGetProgramiv
#define glGetShaderInfoLog win_glGetShaderInfoLog
#define glGetShaderiv win_glGetShaderiv
#define glGetUniformLocation win_glGetUniformLocation
#define glLinkProgram win_glLinkProgram
#define glMultiTexCoord2f win_glMultiTexCoord2f
#define glRenderbufferStorageMultisample win_glRenderbufferStorageMultisample
#define glShaderSource win_glShaderSource
#define glUniform1f win_glUniform1f
#define glUniform1i win_glUniform1i
#define glUniform2f win_glUniform2f
#define glUniform3fv win_glUniform3fv
#define glUniform4fv win_glUniform4fv
#define glUseProgram win_glUseProgram
#endif
#endif
