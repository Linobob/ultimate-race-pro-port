/* winfinto_gles.h — nel browser (WebGL 2, cioè OpenGL ES 3.0) mancano le parti "vecchie" di OpenGL
 * che gli strati SDL usano: glBegin/glEnd, le matrici, glPushAttrib, gli stati fissi
 * (GL_TEXTURE_2D, GL_ALPHA_TEST...) e gli shader GLSL 1.20 con gl_Vertex. winfinto_gles.c le
 * rifà sopra WebGL 2; qui sotto i loro nomi diventano le nostre funzioni.
 * Incluso da winfinto_gl.h solo con Emscripten. (retro-tools, licenza MIT) */
#ifndef WINFINTO_GLES_H
#define WINFINTO_GLES_H
#include <GLES3/gl3.h>
#include <GLES2/gl2ext.h>

/* Costanti di OpenGL "desktop" che OpenGL ES non ha */
#ifndef GL_QUADS
#define GL_QUADS 0x0007
#endif
#define GL_ALPHA_TEST 0x0BC0
#define GL_FOG 0x0B60
#ifndef GL_MULTISAMPLE
#define GL_MULTISAMPLE 0x809D
#endif
#define GL_PROJECTION 0x1701
#define GL_MODELVIEW 0x1700
#define GL_SCISSOR_BIT 0x00080000
#define GL_ALL_ATTRIB_BITS 0x000fffff
#ifndef GL_MAX_TEXTURE_MAX_ANISOTROPY_EXT
#define GL_MAX_TEXTURE_MAX_ANISOTROPY_EXT 0x84FF
#endif
#ifndef GL_TEXTURE_MAX_ANISOTROPY_EXT
#define GL_TEXTURE_MAX_ANISOTROPY_EXT 0x84FE
#endif
#ifndef GL_DEPTH_COMPONENT24
#define GL_DEPTH_COMPONENT24 0x81A6
#endif

void wgl_Begin(GLenum modo);
void wgl_End(void);
void wgl_Vertex4f(float x, float y, float z, float w);
void wgl_Color4f(float r, float g, float b, float a);
void wgl_MultiTexCoord2f(GLenum unita, float s, float t);
void wgl_MatrixMode(GLenum m);
void wgl_LoadIdentity(void);
void wgl_Ortho(double l, double r, double b, double t, double n, double f);
void wgl_PushMatrix(void);
void wgl_PopMatrix(void);
void wgl_PushAttrib(GLbitfield bit);
void wgl_PopAttrib(void);
void wgl_Enable(GLenum cosa);
void wgl_Disable(GLenum cosa);
void wgl_UseProgram(GLuint p);
void wgl_ActiveTexture(GLenum u);
GLuint wgl_CreateShader(GLenum tipo);
void wgl_ShaderSource(GLuint s, GLsizei n, const GLchar *const *testi, const GLint *lunghezze);
void wgl_LinkProgram(GLuint p);
void wgl_GetIntegerv(GLenum cosa, GLint *v);
void wgl_ReadPixels(GLint x, GLint y, GLsizei l, GLsizei h, GLenum formato, GLenum tipo, void *p);

#define glBegin wgl_Begin
#define glEnd wgl_End
#define glVertex4f wgl_Vertex4f
#define glVertex2f(x, y) wgl_Vertex4f((float)(x), (float)(y), 0.0f, 1.0f)
#define glVertex2i(x, y) wgl_Vertex4f((float)(x), (float)(y), 0.0f, 1.0f)
#define glColor4f wgl_Color4f
#define glColor3f(r, g, b) wgl_Color4f((r), (g), (b), 1.0f)
#define glMultiTexCoord2f wgl_MultiTexCoord2f
#define glTexCoord2f(s, t) wgl_MultiTexCoord2f(GL_TEXTURE0, (s), (t))
#define glMatrixMode wgl_MatrixMode
#define glLoadIdentity wgl_LoadIdentity
#define glOrtho wgl_Ortho
#define glPushMatrix wgl_PushMatrix
#define glPopMatrix wgl_PopMatrix
#define glPushAttrib wgl_PushAttrib
#define glPopAttrib wgl_PopAttrib
#define glEnable wgl_Enable
#define glDisable wgl_Disable
#define glUseProgram wgl_UseProgram
#define glActiveTexture wgl_ActiveTexture
#define glCreateShader wgl_CreateShader
#define glShaderSource wgl_ShaderSource
#define glLinkProgram wgl_LinkProgram
#define glGetIntegerv wgl_GetIntegerv
#define glReadPixels wgl_ReadPixels
#define glClearDepth(d) glClearDepthf((float)(d))
#endif
