#include "GLESCompat.h"

#if defined(__ANDROID__) || defined(FNN_USE_GLES)

// Undefine wrapper macros inside the implementation file so ::gl* calls invoke
// the real OpenGL ES 1.1 entry points instead of recursing into fnn::gles::*.
#undef glBegin
#undef glEnd
#undef glVertex3f
#undef glNormal3f
#undef glTexCoord2f
#undef glColor3f
#undef glColor4f
#undef glDisableClientState

#include <cstddef>
#include <vector>

namespace fnn::gles {

namespace {
struct CompatVertex {
    float x, y, z;
    float nx, ny, nz;
    float u, v;
    float r, g, b, a;
};

struct State {
    bool active = false;
    GLenum mode = GL_TRIANGLES;
    float nx = 0.f, ny = 1.f, nz = 0.f;
    float u = 0.f, v = 0.f;
    float r = 1.f, g = 1.f, b = 1.f, a = 1.f;
    std::vector<CompatVertex> quadScratch;
    std::vector<CompatVertex> drawVerts;
};

State& state() {
    static State s;
    if (s.drawVerts.capacity() < 512) s.drawVerts.reserve(512);
    if (s.quadScratch.capacity() < 4) s.quadScratch.reserve(4);
    return s;
}
} // namespace

void begin(GLenum mode) {
    auto& s = state();
    s.active = true;
    s.mode = mode;
    s.quadScratch.clear();
    s.drawVerts.clear();
}

void vertex3f(float x, float y, float z) {
    auto& s = state();
    if (!s.active) return;
    CompatVertex v{x, y, z, s.nx, s.ny, s.nz, s.u, s.v, s.r, s.g, s.b, s.a};
    if (s.mode == GL_QUADS) {
        s.quadScratch.push_back(v);
        if (s.quadScratch.size() == 4) {
            s.drawVerts.push_back(s.quadScratch[0]);
            s.drawVerts.push_back(s.quadScratch[1]);
            s.drawVerts.push_back(s.quadScratch[2]);
            s.drawVerts.push_back(s.quadScratch[0]);
            s.drawVerts.push_back(s.quadScratch[2]);
            s.drawVerts.push_back(s.quadScratch[3]);
            s.quadScratch.clear();
        }
    } else {
        s.drawVerts.push_back(v);
    }
}

void normal3f(float nx, float ny, float nz) {
    auto& s = state();
    s.nx = nx;
    s.ny = ny;
    s.nz = nz;
    if (!s.active) {
        ::glNormal3f(nx, ny, nz);
    }
}

void texCoord2f(float u, float v) {
    auto& s = state();
    s.u = u;
    s.v = v;
}

void color3f(float r, float g, float b) {
    color4f(r, g, b, 1.f);
}

void color4f(float r, float g, float b, float a) {
    auto& s = state();
    s.r = r;
    s.g = g;
    s.b = b;
    s.a = a;
    if (!s.active) {
        ::glColor4f(r, g, b, a);
    }
}

void disableClientState(GLenum cap) {
    if (cap == GL_INDEX_ARRAY || cap == GL_EDGE_FLAG_ARRAY) return;
    ::glDisableClientState(cap);
}

void end() {
    auto& s = state();
    if (!s.active) return;
    s.active = false;
    if (s.drawVerts.empty()) return;

    GLenum drawMode = (s.mode == GL_QUADS) ? GL_TRIANGLES : s.mode;
    const auto* base = s.drawVerts.data();
    const GLsizei stride = static_cast<GLsizei>(sizeof(CompatVertex));

    ::glBindBuffer(GL_ARRAY_BUFFER, 0);
    ::glEnableClientState(GL_VERTEX_ARRAY);
    ::glEnableClientState(GL_NORMAL_ARRAY);
    ::glEnableClientState(GL_TEXTURE_COORD_ARRAY);
    ::glEnableClientState(GL_COLOR_ARRAY);

    ::glVertexPointer(3, GL_FLOAT, stride, &base->x);
    ::glNormalPointer(GL_FLOAT, stride, &base->nx);
    ::glTexCoordPointer(2, GL_FLOAT, stride, &base->u);
    ::glColorPointer(4, GL_FLOAT, stride, &base->r);

    ::glDrawArrays(drawMode, 0, static_cast<GLsizei>(s.drawVerts.size()));

    ::glDisableClientState(GL_COLOR_ARRAY);
    ::glDisableClientState(GL_TEXTURE_COORD_ARRAY);
    ::glDisableClientState(GL_NORMAL_ARRAY);
    ::glDisableClientState(GL_VERTEX_ARRAY);
    ::glColor4f(s.r, s.g, s.b, s.a);
}

} // namespace fnn::gles

#endif
