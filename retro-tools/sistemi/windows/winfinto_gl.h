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
