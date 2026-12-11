#pragma once

#if defined(__APPLE__)
#include <TargetConditionals.h>
#if defined(TARGET_OS_IPHONE) && TARGET_OS_IPHONE && !defined(FNN_IOS)
#define FNN_IOS 1
#endif
#endif

#if defined(__ANDROID__) || defined(FNN_IOS) || defined(FNN_USE_GLES)

#if defined(FNN_IOS)
#include <OpenGLES/ES1/gl.h>
#include <OpenGLES/ES1/glext.h>
#ifndef glBindBuffer
// OpenGLES/ES1/gl.h already declares glBindBuffer, glDeleteBuffers, glBufferData
#endif
#else
#include <GLES/gl.h>
#include <GLES/glext.h>
#endif

#ifndef GL_QUADS
#define GL_QUADS 0x0007
#endif
#ifndef GL_INDEX_ARRAY
#define GL_INDEX_ARRAY 0x8077
#endif
#ifndef GL_EDGE_FLAG_ARRAY
#define GL_EDGE_FLAG_ARRAY 0x8079
#endif

namespace fnn::gles {

void begin(GLenum mode);
void end();
void vertex3f(float x, float y, float z);
void normal3f(float nx, float ny, float nz);
void texCoord2f(float u, float v);
void color3f(float r, float g, float b);
void color4f(float r, float g, float b, float a);
void disableClientState(GLenum cap);

} // namespace fnn::gles

#define glBegin(mode)            fnn::gles::begin(mode)
#define glEnd()                  fnn::gles::end()
#define glVertex3f(x, y, z)      fnn::gles::vertex3f(x, y, z)
#define glNormal3f(nx, ny, nz)   fnn::gles::normal3f(nx, ny, nz)
#define glTexCoord2f(u, v)       fnn::gles::texCoord2f(u, v)
#define glColor3f(r, g, b)       fnn::gles::color3f(r, g, b)
#define glColor4f(r, g, b, a)    fnn::gles::color4f(r, g, b, a)
#define glFrustum(l, r, b, t, n, f) \
    glFrustumf(static_cast<GLfloat>(l), static_cast<GLfloat>(r), \
               static_cast<GLfloat>(b), static_cast<GLfloat>(t), \
               static_cast<GLfloat>(n), static_cast<GLfloat>(f))
#define glColorMaterial(face, mode) ((void)0)
#define glFogi(pname, param)     glFogf((pname), static_cast<GLfloat>(param))
#define glDisableClientState(cap) fnn::gles::disableClientState(cap)

#else

#ifdef _WIN32
#include <windows.h>
#endif
#include <GL/gl.h>

#endif
