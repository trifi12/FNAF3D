#pragma once

#include "Platform.h"

#ifndef GLES_SILENCE_DEPRECATION
    #define GLES_SILENCE_DEPRECATION 1
#endif
#include <OpenGLES/ES1/gl.h>
#include <OpenGLES/ES1/glext.h>
#define FNN_GL_API

#include <cmath>
#include <cstdint>

namespace fnn::glc {

inline void color3f(float r, float g, float b) {
    glColor4f(r, g, b, 1.f);
}

inline void color4f(float r, float g, float b, float a) {
    glColor4f(r, g, b, a);
}

inline void frustum(float left, float right, float bottom, float top, float nearVal, float farVal) {
    glFrustumf(left, right, bottom, top, nearVal, farVal);
}

inline void clearDepth(float d) {
    glClearDepthf(d);
}

inline void depthRange(float nearVal, float farVal) {
    glDepthRangef(nearVal, farVal);
}

inline void clipPlane0(float a, float b, float c, float d) {
    const GLfloat eq[4] = {a, b, c, d};
    glClipPlanef(GL_CLIP_PLANE0, eq);
}

inline void setPerspective(float fovDeg, float aspect, float nearZ, float farZ) {
    constexpr float kPiLocal = 3.14159265358979323846f;
    float top = nearZ * std::tan(fovDeg * 0.5f * kPiLocal / 180.f);
    float right = top * aspect;
    frustum(-right, right, -top, top, nearZ, farZ);
}

inline void drawTexturedQuad(float nx, float ny, float nz,
                             float x0, float y0, float z0, float u0, float v0,
                             float x1, float y1, float z1, float u1, float v1,
                             float x2, float y2, float z2, float u2, float v2,
                             float x3, float y3, float z3, float u3, float v3) {
    const float pos[18] = {
        x0, y0, z0,  x1, y1, z1,  x2, y2, z2,
        x0, y0, z0,  x2, y2, z2,  x3, y3, z3
    };
    const float uv[12] = {
        u0, v0,  u1, v1,  u2, v2,
        u0, v0,  u2, v2,  u3, v3
    };
    const float nrm[18] = {
        nx, ny, nz,  nx, ny, nz,  nx, ny, nz,
        nx, ny, nz,  nx, ny, nz,  nx, ny, nz
    };
    glDisableClientState(GL_COLOR_ARRAY);
    glEnableClientState(GL_VERTEX_ARRAY);
    glEnableClientState(GL_NORMAL_ARRAY);
    glEnableClientState(GL_TEXTURE_COORD_ARRAY);
    glVertexPointer(3, GL_FLOAT, 0, pos);
    glNormalPointer(GL_FLOAT, 0, nrm);
    glTexCoordPointer(2, GL_FLOAT, 0, uv);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    glDisableClientState(GL_TEXTURE_COORD_ARRAY);
    glDisableClientState(GL_NORMAL_ARRAY);
    glDisableClientState(GL_VERTEX_ARRAY);
}

inline void drawSolidQuad(float nx, float ny, float nz,
                          float x0, float y0, float z0,
                          float x1, float y1, float z1,
                          float x2, float y2, float z2,
                          float x3, float y3, float z3) {
    const float pos[18] = {
        x0, y0, z0,  x1, y1, z1,  x2, y2, z2,
        x0, y0, z0,  x2, y2, z2,  x3, y3, z3
    };
    const float nrm[18] = {
        nx, ny, nz,  nx, ny, nz,  nx, ny, nz,
        nx, ny, nz,  nx, ny, nz,  nx, ny, nz
    };
    glDisableClientState(GL_COLOR_ARRAY);
    glDisableClientState(GL_TEXTURE_COORD_ARRAY);
    glEnableClientState(GL_VERTEX_ARRAY);
    glEnableClientState(GL_NORMAL_ARRAY);
    glVertexPointer(3, GL_FLOAT, 0, pos);
    glNormalPointer(GL_FLOAT, 0, nrm);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    glDisableClientState(GL_NORMAL_ARRAY);
    glDisableClientState(GL_VERTEX_ARRAY);
}

inline void drawSolidBox(float x, float y, float z, float sx, float sy, float sz) {
    const float x2 = x + sx, y2 = y + sy, z2 = z + sz;
    drawSolidQuad(0.f, 0.f,  1.f, x,  y,  z2, x2, y,  z2, x2, y2, z2, x,  y2, z2);
    drawSolidQuad(0.f, 0.f, -1.f, x2, y,  z,  x,  y,  z,  x,  y2, z,  x2, y2, z);
    drawSolidQuad(-1.f, 0.f, 0.f, x,  y,  z,  x,  y,  z2, x,  y2, z2, x,  y2, z);
    drawSolidQuad( 1.f, 0.f, 0.f, x2, y,  z2, x2, y,  z,  x2, y2, z,  x2, y2, z2);
    drawSolidQuad(0.f,  1.f, 0.f, x,  y2, z2, x2, y2, z2, x2, y2, z,  x,  y2, z);
    drawSolidQuad(0.f, -1.f, 0.f, x,  y,  z,  x2, y,  z,  x2, y,  z2, x,  y,  z2);
}

inline void drawTexturedBox(float x, float y, float z, float sx, float sy, float sz,
                            float uScale = 1.f, float vScale = 1.f) {
    const float x2 = x + sx, y2 = y + sy, z2 = z + sz;
    const float ux = sx * uScale;
    const float uz = sz * uScale;
    const float vy = sy * vScale;
    drawTexturedQuad(0.f, 0.f,  1.f, x,  y,  z2, 0.f, vy,  x2, y,  z2, ux, vy,  x2, y2, z2, ux, 0.f, x,  y2, z2, 0.f, 0.f);
    drawTexturedQuad(0.f, 0.f, -1.f, x2, y,  z,  0.f, vy,  x,  y,  z,  ux, vy,  x,  y2, z,  ux, 0.f, x2, y2, z,  0.f, 0.f);
    drawTexturedQuad(-1.f, 0.f, 0.f, x,  y,  z,  0.f, vy,  x,  y,  z2, uz, vy,  x,  y2, z2, uz, 0.f, x,  y2, z,  0.f, 0.f);
    drawTexturedQuad( 1.f, 0.f, 0.f, x2, y,  z2, 0.f, vy,  x2, y,  z,  uz, vy,  x2, y2, z,  uz, 0.f, x2, y2, z2, 0.f, 0.f);
    drawTexturedQuad(0.f,  1.f, 0.f, x,  y2, z2, 0.f, uz,  x2, y2, z2, ux, uz,  x2, y2, z,  ux, 0.f, x,  y2, z,  0.f, 0.f);
    drawTexturedQuad(0.f, -1.f, 0.f, x,  y,  z,  0.f, uz,  x2, y,  z,  ux, uz,  x2, y,  z2, ux, 0.f, x,  y,  z2, 0.f, 0.f);
}

inline void drawSolidSphereApprox(float radius, int slices = 10, int stacks = 7) {
    constexpr float kPiL = 3.14159265358979323846f;
    float verts[10 * 7 * 6 * 3];
    float norms[10 * 7 * 6 * 3];
    int n = 0;
    const int sL = (slices > 10) ? 10 : slices;
    const int sT = (stacks > 7) ? 7 : stacks;
    for (int i = 0; i < sT; ++i) {
        float phi0 = -kPiL * 0.5f + kPiL * static_cast<float>(i) / static_cast<float>(sT);
        float phi1 = -kPiL * 0.5f + kPiL * static_cast<float>(i + 1) / static_cast<float>(sT);
        float y0 = std::sin(phi0), c0 = std::cos(phi0);
        float y1 = std::sin(phi1), c1 = std::cos(phi1);
        for (int j = 0; j < sL; ++j) {
            float th0 = 2.f * kPiL * static_cast<float>(j) / static_cast<float>(sL);
            float th1 = 2.f * kPiL * static_cast<float>(j + 1) / static_cast<float>(sL);
            float nx00 = c0 * std::cos(th0), nz00 = c0 * std::sin(th0);
            float nx10 = c0 * std::cos(th1), nz10 = c0 * std::sin(th1);
            float nx01 = c1 * std::cos(th0), nz01 = c1 * std::sin(th0);
            float nx11 = c1 * std::cos(th1), nz11 = c1 * std::sin(th1);
            auto pushV = [&](float nx, float ny, float nz) {
                norms[n * 3 + 0] = nx;
                norms[n * 3 + 1] = ny;
                norms[n * 3 + 2] = nz;
                verts[n * 3 + 0] = nx * radius;
                verts[n * 3 + 1] = ny * radius;
                verts[n * 3 + 2] = nz * radius;
                ++n;
            };
            pushV(nx00, y0, nz00);
            pushV(nx10, y0, nz10);
            pushV(nx11, y1, nz11);
            pushV(nx00, y0, nz00);
            pushV(nx11, y1, nz11);
            pushV(nx01, y1, nz01);
        }
    }
    glDisableClientState(GL_COLOR_ARRAY);
    glDisableClientState(GL_TEXTURE_COORD_ARRAY);
    glEnableClientState(GL_VERTEX_ARRAY);
    glEnableClientState(GL_NORMAL_ARRAY);
    glVertexPointer(3, GL_FLOAT, 0, verts);
    glNormalPointer(GL_FLOAT, 0, norms);
    glDrawArrays(GL_TRIANGLES, 0, n);
    glDisableClientState(GL_NORMAL_ARRAY);
    glDisableClientState(GL_VERTEX_ARRAY);
}

} // namespace fnn::glc
