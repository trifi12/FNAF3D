#pragma once

#include <string>
#include <unordered_map>

namespace fnn {

class ShaderProgram {
public:
    ShaderProgram() = default;
    ~ShaderProgram();

    ShaderProgram(const ShaderProgram&) = delete;
    ShaderProgram& operator=(const ShaderProgram&) = delete;

    bool ensureBuilt(const char* vertexSrc, const char* fragmentSrc);
    void release();

    bool isReady() const { return ready_; }
    void bind() const;
    static void unbind();

    void setInt(const char* name, int v) const;
    void setFloat(const char* name, float v) const;
    void setVec3(const char* name, float x, float y, float z) const;
    void setVec4(const char* name, float x, float y, float z, float w) const;
    void setMat4(const char* name, const float* mat16) const;

    static void bumpContextEpoch();
    static unsigned int getContextEpoch();

private:
    unsigned int programId_ = 0;
    unsigned int builtEpoch_ = 0;
    bool attemptedThisEpoch_ = false;
    bool ready_ = false;
    mutable std::unordered_map<std::string, int> uniformCache_;

    int getUniformLoc(const char* name) const;
};

class ShadowMap {
public:
    ShadowMap() = default;
    ~ShadowMap();

    ShadowMap(const ShadowMap&) = delete;
    ShadowMap& operator=(const ShadowMap&) = delete;

    bool ensureCreated(int resolution);
    void release();

    bool isReady() const { return ready_; }
    int getResolution() const { return resolution_; }

    bool beginDepthPass();
    void endDepthPass(int restoreW, int restoreH);
    void bindDepthTexture(int textureUnit = 1) const;
    static void unbindDepthTexture(int textureUnit = 1);

private:
    unsigned int fboId_ = 0;
    unsigned int depthTexId_ = 0;
    unsigned int builtEpoch_ = 0;
    int resolution_ = 0;
    bool attemptedThisEpoch_ = false;
    bool ready_ = false;
};

} // namespace fnn
