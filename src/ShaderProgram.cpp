#include "ShaderProgram.h"
#include "GLCompat.h"
#include "Platform.h"

#include <SFML/Window/Context.hpp>

#include <cstdint>
#include <fstream>
#include <vector>

namespace fnn {

namespace {
constexpr GLenum kGLVertexShader   = 0x8B31;
constexpr GLenum kGLFragmentShader = 0x8B30;
constexpr GLenum kGLCompileStatus  = 0x8B81;
constexpr GLenum kGLLinkStatus     = 0x8B82;
constexpr GLenum kGLInfoLogLength  = 0x8B84;
constexpr GLenum kGLFramebuffer    = 0x8D40;
constexpr GLenum kGLDepthAttachment = 0x8D00;
constexpr GLenum kGLFramebufferComplete = 0x8CD5;
constexpr GLenum kGLDepthComponent24 = 0x81A6;
constexpr GLenum kGLClampToBorder  = 0x812D;
constexpr GLenum kGLTexture0       = 0x84C0;

using PFN_CreateShader      = GLuint(FNN_GL_API*)(GLenum);
using PFN_ShaderSource      = void(FNN_GL_API*)(GLuint, GLsizei, const char* const*, const GLint*);
using PFN_CompileShader     = void(FNN_GL_API*)(GLuint);
using PFN_GetShaderiv       = void(FNN_GL_API*)(GLuint, GLenum, GLint*);
using PFN_GetShaderInfoLog  = void(FNN_GL_API*)(GLuint, GLsizei, GLsizei*, char*);
using PFN_DeleteShader      = void(FNN_GL_API*)(GLuint);
using PFN_CreateProgram     = GLuint(FNN_GL_API*)();
using PFN_AttachShader      = void(FNN_GL_API*)(GLuint, GLuint);
using PFN_LinkProgram       = void(FNN_GL_API*)(GLuint);
using PFN_GetProgramiv      = void(FNN_GL_API*)(GLuint, GLenum, GLint*);
using PFN_GetProgramInfoLog = void(FNN_GL_API*)(GLuint, GLsizei, GLsizei*, char*);
using PFN_UseProgram        = void(FNN_GL_API*)(GLuint);
using PFN_DeleteProgram     = void(FNN_GL_API*)(GLuint);
using PFN_GetUniformLoc     = GLint(FNN_GL_API*)(GLuint, const char*);
using PFN_Uniform1i         = void(FNN_GL_API*)(GLint, GLint);
using PFN_Uniform1f         = void(FNN_GL_API*)(GLint, GLfloat);
using PFN_Uniform3f         = void(FNN_GL_API*)(GLint, GLfloat, GLfloat, GLfloat);
using PFN_Uniform4f         = void(FNN_GL_API*)(GLint, GLfloat, GLfloat, GLfloat, GLfloat);
using PFN_UniformMatrix4fv  = void(FNN_GL_API*)(GLint, GLsizei, GLboolean, const GLfloat*);
using PFN_GenFramebuffers   = void(FNN_GL_API*)(GLsizei, GLuint*);
using PFN_BindFramebuffer   = void(FNN_GL_API*)(GLenum, GLuint);
using PFN_FramebufferTex2D  = void(FNN_GL_API*)(GLenum, GLenum, GLenum, GLuint, GLint);
using PFN_CheckFramebuffer  = GLenum(FNN_GL_API*)(GLenum);
using PFN_DeleteFramebuffers = void(FNN_GL_API*)(GLsizei, const GLuint*);
using PFN_ActiveTexture     = void(FNN_GL_API*)(GLenum);

unsigned int g_shaderContextEpoch = 1;

bool isValidProc(sf::GlFunctionPointer fn) {
    auto v = reinterpret_cast<std::uintptr_t>(fn);
    return v > 3u && v != static_cast<std::uintptr_t>(-1);
}

struct GLShaderProcs {
    PFN_CreateShader      createShader = nullptr;
    PFN_ShaderSource      shaderSource = nullptr;
    PFN_CompileShader     compileShader = nullptr;
    PFN_GetShaderiv       getShaderiv = nullptr;
    PFN_GetShaderInfoLog  getShaderInfoLog = nullptr;
    PFN_DeleteShader      deleteShader = nullptr;
    PFN_CreateProgram     createProgram = nullptr;
    PFN_AttachShader      attachShader = nullptr;
    PFN_LinkProgram       linkProgram = nullptr;
    PFN_GetProgramiv      getProgramiv = nullptr;
    PFN_GetProgramInfoLog getProgramInfoLog = nullptr;
    PFN_UseProgram        useProgram = nullptr;
    PFN_DeleteProgram     deleteProgram = nullptr;
    PFN_GetUniformLoc     getUniformLocation = nullptr;
    PFN_Uniform1i         uniform1i = nullptr;
    PFN_Uniform1f         uniform1f = nullptr;
    PFN_Uniform3f         uniform3f = nullptr;
    PFN_Uniform4f         uniform4f = nullptr;
    PFN_UniformMatrix4fv  uniformMatrix4fv = nullptr;
    PFN_GenFramebuffers   genFramebuffers = nullptr;
    PFN_BindFramebuffer   bindFramebuffer = nullptr;
    PFN_FramebufferTex2D  framebufferTex2D = nullptr;
    PFN_CheckFramebuffer  checkFramebuffer = nullptr;
    PFN_DeleteFramebuffers deleteFramebuffers = nullptr;
    PFN_ActiveTexture     activeTexture = nullptr;
    unsigned int          epoch = 0;
    bool                  supported = false;
    bool                  fboSupported = false;
};

const GLShaderProcs& getGLShaderProcs() {
    static GLShaderProcs p;
#if defined(FNN_GLES)
    p.epoch = g_shaderContextEpoch;
    p.supported = false;
    p.fboSupported = false;
    return p;
#else
    if (p.epoch != g_shaderContextEpoch) {
        p.epoch = g_shaderContextEpoch;
        auto fCS  = sf::Context::getFunction("glCreateShader");
        auto fSS  = sf::Context::getFunction("glShaderSource");
        auto fCmS = sf::Context::getFunction("glCompileShader");
        auto fGS  = sf::Context::getFunction("glGetShaderiv");
        auto fGSL = sf::Context::getFunction("glGetShaderInfoLog");
        auto fDS  = sf::Context::getFunction("glDeleteShader");
        auto fCP  = sf::Context::getFunction("glCreateProgram");
        auto fAS  = sf::Context::getFunction("glAttachShader");
        auto fLP  = sf::Context::getFunction("glLinkProgram");
        auto fGP  = sf::Context::getFunction("glGetProgramiv");
        auto fGPL = sf::Context::getFunction("glGetProgramInfoLog");
        auto fUP  = sf::Context::getFunction("glUseProgram");
        auto fDP  = sf::Context::getFunction("glDeleteProgram");
        auto fGUL = sf::Context::getFunction("glGetUniformLocation");
        auto fU1i = sf::Context::getFunction("glUniform1i");
        auto fU1f = sf::Context::getFunction("glUniform1f");
        auto fU3f = sf::Context::getFunction("glUniform3f");
        auto fU4f = sf::Context::getFunction("glUniform4f");
        auto fUM4 = sf::Context::getFunction("glUniformMatrix4fv");
        auto fGFB = sf::Context::getFunction("glGenFramebuffers");
        auto fBFB = sf::Context::getFunction("glBindFramebuffer");
        auto fFBT = sf::Context::getFunction("glFramebufferTexture2D");
        auto fCFB = sf::Context::getFunction("glCheckFramebufferStatus");
        auto fDFB = sf::Context::getFunction("glDeleteFramebuffers");
        auto fAT  = sf::Context::getFunction("glActiveTexture");

        if (isValidProc(fCS) && isValidProc(fSS) && isValidProc(fCmS) &&
            isValidProc(fGS) && isValidProc(fDS) && isValidProc(fCP) &&
            isValidProc(fAS) && isValidProc(fLP) && isValidProc(fGP) &&
            isValidProc(fUP) && isValidProc(fDP) && isValidProc(fGUL) &&
            isValidProc(fU1i) && isValidProc(fU1f) && isValidProc(fU3f) &&
            isValidProc(fU4f) && isValidProc(fUM4)) {
            p.createShader      = reinterpret_cast<PFN_CreateShader>(fCS);
            p.shaderSource      = reinterpret_cast<PFN_ShaderSource>(fSS);
            p.compileShader     = reinterpret_cast<PFN_CompileShader>(fCmS);
            p.getShaderiv       = reinterpret_cast<PFN_GetShaderiv>(fGS);
            p.getShaderInfoLog  = isValidProc(fGSL) ? reinterpret_cast<PFN_GetShaderInfoLog>(fGSL) : nullptr;
            p.deleteShader      = reinterpret_cast<PFN_DeleteShader>(fDS);
            p.createProgram     = reinterpret_cast<PFN_CreateProgram>(fCP);
            p.attachShader      = reinterpret_cast<PFN_AttachShader>(fAS);
            p.linkProgram       = reinterpret_cast<PFN_LinkProgram>(fLP);
            p.getProgramiv      = reinterpret_cast<PFN_GetProgramiv>(fGP);
            p.getProgramInfoLog = isValidProc(fGPL) ? reinterpret_cast<PFN_GetProgramInfoLog>(fGPL) : nullptr;
            p.useProgram        = reinterpret_cast<PFN_UseProgram>(fUP);
            p.deleteProgram     = reinterpret_cast<PFN_DeleteProgram>(fDP);
            p.getUniformLocation = reinterpret_cast<PFN_GetUniformLoc>(fGUL);
            p.uniform1i         = reinterpret_cast<PFN_Uniform1i>(fU1i);
            p.uniform1f         = reinterpret_cast<PFN_Uniform1f>(fU1f);
            p.uniform3f         = reinterpret_cast<PFN_Uniform3f>(fU3f);
            p.uniform4f         = reinterpret_cast<PFN_Uniform4f>(fU4f);
            p.uniformMatrix4fv  = reinterpret_cast<PFN_UniformMatrix4fv>(fUM4);
            p.supported = true;
        } else {
            p = GLShaderProcs{};
            p.epoch = g_shaderContextEpoch;
            p.supported = false;
        }

        if (isValidProc(fGFB) && isValidProc(fBFB) && isValidProc(fFBT) &&
            isValidProc(fCFB) && isValidProc(fDFB) && isValidProc(fAT)) {
            p.genFramebuffers    = reinterpret_cast<PFN_GenFramebuffers>(fGFB);
            p.bindFramebuffer    = reinterpret_cast<PFN_BindFramebuffer>(fBFB);
            p.framebufferTex2D   = reinterpret_cast<PFN_FramebufferTex2D>(fFBT);
            p.checkFramebuffer   = reinterpret_cast<PFN_CheckFramebuffer>(fCFB);
            p.deleteFramebuffers = reinterpret_cast<PFN_DeleteFramebuffers>(fDFB);
            p.activeTexture      = reinterpret_cast<PFN_ActiveTexture>(fAT);
            p.fboSupported = true;
        } else {
            p.fboSupported = false;
        }
    }
    return p;
#endif
}

void logShaderError(const char* stage, const std::string& log) {
    std::ofstream out(Platform::savePath("crash_log.txt"), std::ios::app);
    if (out.is_open()) {
        out << "[SHADER] " << stage << ": " << log << "\n";
    }
}
} // namespace

ShaderProgram::~ShaderProgram() {
    release();
}

void ShaderProgram::bumpContextEpoch() {
    ++g_shaderContextEpoch;
}

unsigned int ShaderProgram::getContextEpoch() {
    return g_shaderContextEpoch;
}

void ShaderProgram::release() {
    const auto& glp = getGLShaderProcs();
    if (programId_ != 0 && builtEpoch_ == g_shaderContextEpoch &&
        glp.supported && sf::Context::getActiveContext() != nullptr) {
        glp.deleteProgram(static_cast<GLuint>(programId_));
    }
    programId_ = 0;
    builtEpoch_ = 0;
    attemptedThisEpoch_ = false;
    ready_ = false;
    uniformCache_.clear();
}

bool ShaderProgram::ensureBuilt(const char* vertexSrc, const char* fragmentSrc) {
#if defined(FNN_GLES)
    (void)vertexSrc;
    (void)fragmentSrc;
    builtEpoch_ = g_shaderContextEpoch;
    attemptedThisEpoch_ = true;
    ready_ = false;
    return false;
#else
    if (builtEpoch_ == g_shaderContextEpoch && attemptedThisEpoch_) {
        return ready_;
    }

    release();
    builtEpoch_ = g_shaderContextEpoch;
    attemptedThisEpoch_ = true;

    const auto& glp = getGLShaderProcs();
    if (!glp.supported) return false;

    auto compile = [&](GLenum type, const char* src, const char* tag) -> GLuint {
        GLuint sh = glp.createShader(type);
        if (sh == 0) return 0;
        glp.shaderSource(sh, 1, &src, nullptr);
        glp.compileShader(sh);
        GLint ok = 0;
        glp.getShaderiv(sh, kGLCompileStatus, &ok);
        if (!ok) {
            if (glp.getShaderInfoLog) {
                GLint len = 0;
                glp.getShaderiv(sh, kGLInfoLogLength, &len);
                if (len > 1) {
                    std::vector<char> buf(static_cast<size_t>(len), '\0');
                    glp.getShaderInfoLog(sh, len, nullptr, buf.data());
                    logShaderError(tag, buf.data());
                }
            }
            glp.deleteShader(sh);
            return 0;
        }
        return sh;
    };

    GLuint vs = compile(kGLVertexShader, vertexSrc, "vertex");
    if (vs == 0) return false;
    GLuint fs = compile(kGLFragmentShader, fragmentSrc, "fragment");
    if (fs == 0) {
        glp.deleteShader(vs);
        return false;
    }

    GLuint prog = glp.createProgram();
    glp.attachShader(prog, vs);
    glp.attachShader(prog, fs);
    glp.linkProgram(prog);

    glp.deleteShader(vs);
    glp.deleteShader(fs);

    GLint linked = 0;
    glp.getProgramiv(prog, kGLLinkStatus, &linked);
    if (!linked) {
        if (glp.getProgramInfoLog) {
            GLint len = 0;
            glp.getProgramiv(prog, kGLInfoLogLength, &len);
            if (len > 1) {
                std::vector<char> buf(static_cast<size_t>(len), '\0');
                glp.getProgramInfoLog(prog, len, nullptr, buf.data());
                logShaderError("link", buf.data());
            }
        }
        glp.deleteProgram(prog);
        return false;
    }

    programId_ = static_cast<unsigned int>(prog);
    ready_ = true;
    return true;
#endif
}

void ShaderProgram::bind() const {
    if (!ready_ || programId_ == 0 || builtEpoch_ != g_shaderContextEpoch) return;
    const auto& glp = getGLShaderProcs();
    if (glp.supported) glp.useProgram(static_cast<GLuint>(programId_));
}

void ShaderProgram::unbind() {
#if defined(FNN_GLES)
    return;
#else
    const auto& glp = getGLShaderProcs();
    if (glp.supported) glp.useProgram(0);
#endif
}

int ShaderProgram::getUniformLoc(const char* name) const {
    if (!ready_ || programId_ == 0) return -1;
    auto it = uniformCache_.find(name);
    if (it != uniformCache_.end()) return it->second;
    const auto& glp = getGLShaderProcs();
    if (!glp.supported) return -1;
    int loc = static_cast<int>(glp.getUniformLocation(static_cast<GLuint>(programId_), name));
    uniformCache_.emplace(name, loc);
    return loc;
}

void ShaderProgram::setInt(const char* name, int v) const {
    int loc = getUniformLoc(name);
    if (loc < 0) return;
    getGLShaderProcs().uniform1i(loc, v);
}

void ShaderProgram::setFloat(const char* name, float v) const {
    int loc = getUniformLoc(name);
    if (loc < 0) return;
    getGLShaderProcs().uniform1f(loc, v);
}

void ShaderProgram::setVec3(const char* name, float x, float y, float z) const {
    int loc = getUniformLoc(name);
    if (loc < 0) return;
    getGLShaderProcs().uniform3f(loc, x, y, z);
}

void ShaderProgram::setVec4(const char* name, float x, float y, float z, float w) const {
    int loc = getUniformLoc(name);
    if (loc < 0) return;
    getGLShaderProcs().uniform4f(loc, x, y, z, w);
}

void ShaderProgram::setMat4(const char* name, const float* mat16) const {
    int loc = getUniformLoc(name);
    if (loc < 0 || mat16 == nullptr) return;
    getGLShaderProcs().uniformMatrix4fv(loc, 1, GL_FALSE, mat16);
}

ShadowMap::~ShadowMap() {
    release();
}

void ShadowMap::release() {
    const auto& glp = getGLShaderProcs();
    if (builtEpoch_ == g_shaderContextEpoch && sf::Context::getActiveContext() != nullptr) {
        if (fboId_ != 0 && glp.fboSupported) {
            GLuint id = static_cast<GLuint>(fboId_);
            glp.deleteFramebuffers(1, &id);
        }
        if (depthTexId_ != 0) {
            GLuint tid = static_cast<GLuint>(depthTexId_);
            glDeleteTextures(1, &tid);
        }
    }
    fboId_ = 0;
    depthTexId_ = 0;
    builtEpoch_ = 0;
    resolution_ = 0;
    attemptedThisEpoch_ = false;
    ready_ = false;
}

bool ShadowMap::ensureCreated(int resolution) {
#if defined(FNN_GLES)
    (void)resolution;
    builtEpoch_ = g_shaderContextEpoch;
    attemptedThisEpoch_ = true;
    ready_ = false;
    return false;
#else
    if (builtEpoch_ == g_shaderContextEpoch && attemptedThisEpoch_ && resolution_ == resolution) {
        return ready_;
    }
    release();
    builtEpoch_ = g_shaderContextEpoch;
    resolution_ = resolution;
    attemptedThisEpoch_ = true;

    const auto& glp = getGLShaderProcs();
    if (!glp.fboSupported || resolution < 128) return false;

    GLuint tid = 0;
    glGenTextures(1, &tid);
    if (tid == 0) return false;
    glBindTexture(GL_TEXTURE_2D, tid);
    glTexImage2D(GL_TEXTURE_2D, 0, kGLDepthComponent24, resolution, resolution, 0, GL_DEPTH_COMPONENT, GL_FLOAT, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, kGLClampToBorder);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, kGLClampToBorder);
    const GLfloat border[4] = {1.f, 1.f, 1.f, 1.f};
    glTexParameterfv(GL_TEXTURE_2D, GL_TEXTURE_BORDER_COLOR, border);
    glBindTexture(GL_TEXTURE_2D, 0);

    GLuint fbo = 0;
    glp.genFramebuffers(1, &fbo);
    if (fbo == 0) {
        glDeleteTextures(1, &tid);
        return false;
    }
    glp.bindFramebuffer(kGLFramebuffer, fbo);
    glp.framebufferTex2D(kGLFramebuffer, kGLDepthAttachment, GL_TEXTURE_2D, tid, 0);
    glDrawBuffer(GL_NONE);
    glReadBuffer(GL_NONE);
    GLenum status = glp.checkFramebuffer(kGLFramebuffer);
    glp.bindFramebuffer(kGLFramebuffer, 0);

    if (status != kGLFramebufferComplete) {
        glp.deleteFramebuffers(1, &fbo);
        glDeleteTextures(1, &tid);
        return false;
    }

    fboId_ = static_cast<unsigned int>(fbo);
    depthTexId_ = static_cast<unsigned int>(tid);
    ready_ = true;
    return true;
#endif
}

bool ShadowMap::beginDepthPass() {
    if (!ready_ || fboId_ == 0 || builtEpoch_ != g_shaderContextEpoch) return false;
    const auto& glp = getGLShaderProcs();
    if (!glp.fboSupported) return false;
    glp.bindFramebuffer(kGLFramebuffer, static_cast<GLuint>(fboId_));
    glViewport(0, 0, resolution_, resolution_);
    glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
    glDepthMask(GL_TRUE);
    glEnable(GL_DEPTH_TEST);
    glEnable(GL_POLYGON_OFFSET_FILL);
    glPolygonOffset(2.2f, 4.0f);
    glClear(GL_DEPTH_BUFFER_BIT);
    return true;
}

void ShadowMap::endDepthPass(int restoreW, int restoreH) {
    const auto& glp = getGLShaderProcs();
    glDisable(GL_POLYGON_OFFSET_FILL);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    if (glp.fboSupported) glp.bindFramebuffer(kGLFramebuffer, 0);
    glViewport(0, 0, restoreW, restoreH);
}

void ShadowMap::bindDepthTexture(int textureUnit) const {
    if (!ready_ || depthTexId_ == 0) return;
    const auto& glp = getGLShaderProcs();
    if (!glp.fboSupported) return;
    glp.activeTexture(kGLTexture0 + static_cast<GLenum>(textureUnit));
    glBindTexture(GL_TEXTURE_2D, static_cast<GLuint>(depthTexId_));
    glp.activeTexture(kGLTexture0);
}

void ShadowMap::unbindDepthTexture(int textureUnit) {
    const auto& glp = getGLShaderProcs();
    if (!glp.fboSupported) return;
    glp.activeTexture(kGLTexture0 + static_cast<GLenum>(textureUnit));
    glBindTexture(GL_TEXTURE_2D, 0);
    glp.activeTexture(kGLTexture0);
}

} // namespace fnn
