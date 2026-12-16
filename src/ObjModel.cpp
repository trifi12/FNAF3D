#include "ObjModel.h"
#include "GLCompat.h"

#include <SFML/Window/Context.hpp>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <sstream>

namespace fnn {

namespace {
constexpr unsigned int kGLArrayBuffer = 0x8892u;
constexpr unsigned int kGLStaticDraw  = 0x88E4u;
constexpr GLenum kGLTextureMaxAnisotropyExt = 0x84FE;
constexpr GLenum kGLMaxTextureMaxAnisotropyExt = 0x84FF;

using PFN_GenBuffers    = void(FNN_GL_API*)(GLsizei, GLuint*);
#if defined(FNN_GLES)
using PFN_BindBuffer    = void(FNN_GL_API*)(GLenum, GLuint);
using PFN_BufferData    = void(FNN_GL_API*)(GLenum, GLsizeiptr, const GLvoid*, GLenum);
#else
using PFN_BindBuffer    = void(FNN_GL_API*)(unsigned int, GLuint);
using PFN_BufferData    = void(FNN_GL_API*)(unsigned int, std::ptrdiff_t, const void*, unsigned int);
#endif
using PFN_DeleteBuffers = void(FNN_GL_API*)(GLsizei, const GLuint*);

unsigned int g_glContextEpoch = 1;

bool isValidGLProc(sf::GlFunctionPointer fn) {
    auto v = reinterpret_cast<std::uintptr_t>(fn);
    return v > 3u && v != static_cast<std::uintptr_t>(-1);
}

struct GLBufferProcs {
    PFN_GenBuffers    genBuffers = nullptr;
    PFN_BindBuffer    bindBuffer = nullptr;
    PFN_BufferData    bufferData = nullptr;
    PFN_DeleteBuffers deleteBuffers = nullptr;
    unsigned int      epoch = 0;
    bool              supported = false;
};

const GLBufferProcs& getGLBufferProcs() {
    static GLBufferProcs procs;
    if (procs.epoch != g_glContextEpoch) {
        procs.epoch = g_glContextEpoch;
#if defined(FNN_GLES)
        procs.genBuffers    = &glGenBuffers;
        procs.bindBuffer    = &glBindBuffer;
        procs.bufferData    = &glBufferData;
        procs.deleteBuffers = &glDeleteBuffers;
        procs.supported     = true;
#else
        auto fGen = sf::Context::getFunction("glGenBuffers");
        auto fBind = sf::Context::getFunction("glBindBuffer");
        auto fData = sf::Context::getFunction("glBufferData");
        auto fDel = sf::Context::getFunction("glDeleteBuffers");
        if (isValidGLProc(fGen) && isValidGLProc(fBind) && isValidGLProc(fData) && isValidGLProc(fDel)) {
            procs.genBuffers    = reinterpret_cast<PFN_GenBuffers>(fGen);
            procs.bindBuffer    = reinterpret_cast<PFN_BindBuffer>(fBind);
            procs.bufferData    = reinterpret_cast<PFN_BufferData>(fData);
            procs.deleteBuffers = reinterpret_cast<PFN_DeleteBuffers>(fDel);
            procs.supported = true;
        } else {
            procs.genBuffers = nullptr;
            procs.bindBuffer = nullptr;
            procs.bufferData = nullptr;
            procs.deleteBuffers = nullptr;
            procs.supported = false;
        }
#endif
    }
    return procs;
}

std::string dirOf(const std::string& path) {
    size_t pos = path.find_last_of("/\\");
    return (pos == std::string::npos) ? "." : path.substr(0, pos);
}

#if defined(FNN_MOBILE)
bool loadTextureCappedMobile(sf::Texture& tex, const std::string& path, unsigned int maxDim) {
    sf::Image img;
    if (!img.loadFromFile(path)) return false;
    while (img.getSize().x > maxDim || img.getSize().y > maxDim) {
        const auto sz = img.getSize();
        const unsigned int nw = std::max(1u, sz.x / 2u);
        const unsigned int nh = std::max(1u, sz.y / 2u);
        const std::uint8_t* src = img.getPixelsPtr();
        std::vector<std::uint8_t> dst(static_cast<size_t>(nw) * nh * 4u);
        for (unsigned int y = 0; y < nh; ++y) {
            const unsigned int sy0 = y * 2u;
            const unsigned int sy1 = std::min(sz.y - 1u, sy0 + 1u);
            const std::uint8_t* row0 = src + static_cast<size_t>(sy0) * sz.x * 4u;
            const std::uint8_t* row1 = src + static_cast<size_t>(sy1) * sz.x * 4u;
            std::uint8_t* outRow = dst.data() + static_cast<size_t>(y) * nw * 4u;
            for (unsigned int x = 0; x < nw; ++x) {
                const unsigned int sx0 = x * 2u;
                const unsigned int sx1 = std::min(sz.x - 1u, sx0 + 1u);
                const std::uint8_t* p00 = row0 + static_cast<size_t>(sx0) * 4u;
                const std::uint8_t* p10 = row0 + static_cast<size_t>(sx1) * 4u;
                const std::uint8_t* p01 = row1 + static_cast<size_t>(sx0) * 4u;
                const std::uint8_t* p11 = row1 + static_cast<size_t>(sx1) * 4u;
                outRow[x * 4u + 0u] = static_cast<std::uint8_t>((p00[0] + p10[0] + p01[0] + p11[0] + 2u) >> 2);
                outRow[x * 4u + 1u] = static_cast<std::uint8_t>((p00[1] + p10[1] + p01[1] + p11[1] + 2u) >> 2);
                outRow[x * 4u + 2u] = static_cast<std::uint8_t>((p00[2] + p10[2] + p01[2] + p11[2] + 2u) >> 2);
                outRow[x * 4u + 3u] = static_cast<std::uint8_t>((p00[3] + p10[3] + p01[3] + p11[3] + 2u) >> 2);
            }
        }
        img = sf::Image(sf::Vector2u{nw, nh}, dst.data());
    }
    return tex.loadFromImage(img);
}
#endif

std::string trimLeft(const std::string& s) {
    size_t i = 0;
    while (i < s.size() && (s[i] == ' ' || s[i] == '\t' || s[i] == '\r')) ++i;
    return s.substr(i);
}
} // namespace

ObjModel::~ObjModel() {
    releaseVBOs();
}

void ObjModel::bumpContextEpoch() {
    ++g_glContextEpoch;
}

void ObjModel::bindWhiteTexture() {
    static sf::Texture s_white;
    static bool s_ready = false;
    if (!s_ready) {
        sf::Image img({1u, 1u}, sf::Color::White);
        s_ready = s_white.loadFromImage(img);
    }
    if (s_ready) {
        sf::Texture::bind(&s_white);
    }
}

void ObjModel::applyAnisotropy(float maxAniso) const {
    if (sf::Context::getActiveContext() == nullptr) return;
    const char* exts = reinterpret_cast<const char*>(glGetString(GL_EXTENSIONS));
    if (exts == nullptr || std::strstr(exts, "GL_EXT_texture_filter_anisotropic") == nullptr) return;
    GLfloat hwMax = 1.f;
    glGetFloatv(kGLMaxTextureMaxAnisotropyExt, &hwMax);
    float clamped = std::clamp(maxAniso, 1.f, std::max(1.f, static_cast<float>(hwMax)));
    for (const auto& kv : materials_) {
        if (kv.second.hasTexture && kv.second.texture.getSize().x > 0) {
            sf::Texture::bind(&kv.second.texture);
            glTexParameterf(GL_TEXTURE_2D, kGLTextureMaxAnisotropyExt, clamped);
        }
    }
    sf::Texture::bind(nullptr);
}

void ObjModel::releaseVBOs() {
    const auto& glp = getGLBufferProcs();
    if (glp.supported && sf::Context::getActiveContext() != nullptr) {
        for (auto& b : batches_) {
            if (b.vboId != 0 && b.vboEpoch == g_glContextEpoch) {
                GLuint id = static_cast<GLuint>(b.vboId);
                glp.deleteBuffers(1, &id);
            }
            b.vboId = 0;
            b.vboEpoch = 0;
        }
    } else {
        for (auto& b : batches_) {
            b.vboId = 0;
            b.vboEpoch = 0;
        }
    }
}

void ObjModel::ensureBatchVBO(const ObjMaterialBatch& batch) const {
    if (batch.vboEpoch == g_glContextEpoch || batch.vertices.empty()) return;
    batch.vboEpoch = g_glContextEpoch;
    batch.vboId = 0;
    batch.vboVertexCount = batch.vertices.size();
    const auto& glp = getGLBufferProcs();
    if (!glp.supported) return;

    while (glGetError() != GL_NO_ERROR) {}
    GLuint id = 0;
    glp.genBuffers(1, &id);
    if (id != 0) {
        glp.bindBuffer(kGLArrayBuffer, id);
        glp.bufferData(kGLArrayBuffer,
                       static_cast<std::ptrdiff_t>(batch.vertices.size() * sizeof(ObjVertex)),
                       batch.vertices.data(),
                       kGLStaticDraw);
        glp.bindBuffer(kGLArrayBuffer, 0);
        if (glGetError() == GL_NO_ERROR) {
            batch.vboId = static_cast<unsigned int>(id);
#if defined(FNN_ANDROID)
            // Release ALL duplicate CPU vertex arrays on Android once uploaded to GPU VBO (cloth uses static VBO on Android)
            {
                auto& mutVerts = const_cast<std::vector<ObjVertex>&>(batch.vertices);
                mutVerts.clear();
                mutVerts.shrink_to_fit();
            }
#elif defined(FNN_MOBILE)
            // Release duplicate CPU vertex array on iOS once uploaded to static GPU VBO
            if (batch.part != "cloth" && batch.material != "tbl_cloth") {
                auto& mutVerts = const_cast<std::vector<ObjVertex>&>(batch.vertices);
                mutVerts.clear();
                mutVerts.shrink_to_fit();
            }
#endif
        } else {
            glp.deleteBuffers(1, &id);
            batch.vboId = 0;
        }
    }
}

void ObjModel::loadMtlFile(const std::string& mtlPath, const std::string& objDir) {
    std::string mtlBytes;
    if (!Platform::readAssetFile(mtlPath, mtlBytes)) return;
    std::istringstream in(mtlBytes);

    std::string line;
    std::string curMat;
    while (std::getline(in, line)) {
        std::string t = trimLeft(line);
        if (t.empty() || t[0] == '#') continue;
        std::istringstream iss(t);
        std::string tag;
        iss >> tag;
        if (tag == "newmtl") {
            iss >> curMat;
            materials_[curMat];
        } else if (tag == "Kd" && !curMat.empty()) {
            float r = 0.8f, g = 0.8f, b = 0.8f;
            iss >> r >> g >> b;
            materials_[curMat].diffuse = sf::Color(
                static_cast<std::uint8_t>(std::clamp(r * 255.f, 0.f, 255.f)),
                static_cast<std::uint8_t>(std::clamp(g * 255.f, 0.f, 255.f)),
                static_cast<std::uint8_t>(std::clamp(b * 255.f, 0.f, 255.f))
            );
        } else if (tag == "map_Kd" && !curMat.empty()) {
            std::string texRel;
            std::getline(iss, texRel);
            texRel = trimLeft(texRel);
            if (!texRel.empty() && texRel.back() == '\r') texRel.pop_back();
            std::string fullPath = Platform::assetPath(objDir + "/" + texRel);
#if defined(FNN_MOBILE)
            const bool isHeroTex = (fullPath.find("hutao") != std::string::npos ||
                                    fullPath.find("freddy") != std::string::npos ||
                                    fullPath.find("bonnie") != std::string::npos ||
                                    fullPath.find("chica") != std::string::npos ||
                                    fullPath.find("foxy") != std::string::npos ||
                                    fullPath.find("flashlight") != std::string::npos ||
                                    fullPath.find("fredbear") != std::string::npos ||
                                    fullPath.find("kuromi") != std::string::npos);
#if defined(FNN_ANDROID)
            // Tighter VRAM cap on Android (512px hero, 256px props) for smooth FPS & zero OOM on low-end phones
            const unsigned int mobileCap = isHeroTex ? 512u : 256u;
#else
            const unsigned int mobileCap = isHeroTex ? 1024u : 512u;
#endif
            if (loadTextureCappedMobile(materials_[curMat].texture, fullPath, mobileCap)) {
#else
            if (materials_[curMat].texture.loadFromFile(fullPath)) {
#endif
                materials_[curMat].texture.setRepeated(true);
                materials_[curMat].texture.setSmooth(true);
                (void)materials_[curMat].texture.generateMipmap();
                materials_[curMat].hasTexture = true;
            }
        }
    }
}

bool ObjModel::loadFromFile(const std::string& path) {
    releaseVBOs();

    std::string objBytes;
    if (!Platform::readAssetFile(path, objBytes)) return false;
    std::istringstream in(objBytes);

    std::string objDir = dirOf(path);

    std::vector<sf::Vector3f> pos;
    std::vector<sf::Vector2f> uvs;
    std::vector<sf::Vector3f> norms;
    pos.reserve(32768);
    uvs.reserve(32768);
    norms.reserve(32768);

    batches_.clear();
    materials_.clear();
    triCount_ = 0;
    float minY = 1e9f, maxY = -1e9f;

    float minHeadY = 1e9f, maxHeadY = -1e9f;
    float maxArmY = -1e9f;
    float maxLegY = -1e9f;

    float armLMinX = 1e9f, armLMaxX = -1e9f, armLMinY = 1e9f, armLMaxY = -1e9f;
    float armRMinX = 1e9f, armRMaxX = -1e9f, armRMinY = 1e9f, armRMaxY = -1e9f;
    float legLMinY = 1e9f, legLMaxY = -1e9f, legRMinY = 1e9f, legRMaxY = -1e9f;
    float coreMinX = 1e9f, coreMaxX = -1e9f;
    float clothMinY = 1e9f, clothMaxY = -1e9f;
    float hairMaxY = -1e9f;

    std::unordered_map<std::string, size_t> batchMap;
    std::string currentPart = "torso";
    std::string currentMat = "body";
    const bool isWitheredBonnie = (path.find("withered_bonnie") != std::string::npos);

    auto getBatch = [&](const std::string& part, const std::string& mat) -> ObjMaterialBatch& {
        std::string key = part + "|" + mat;
        auto it = batchMap.find(key);
        if (it == batchMap.end()) {
            size_t idx = batches_.size();
            batches_.push_back({part, mat, {}, 0, 0, 0});
            batchMap[key] = idx;
            return batches_[idx];
        }
        return batches_[it->second];
    };

    std::string line;
    while (std::getline(in, line)) {
        if (line.empty() || line[0] == '#') continue;
        const char* p = line.c_str();
        while (*p == ' ' || *p == '\t') ++p;
        if (*p == '\0' || *p == '#') continue;

        if (p[0] == 'v' && p[1] == ' ') {
            char* end = nullptr;
            float x = std::strtof(p + 2, &end);
            float y = std::strtof(end, &end);
            float z = std::strtof(end, &end);
            pos.push_back({x, y, z});
            minY = std::min(minY, y);
            maxY = std::max(maxY, y);
        } else if (p[0] == 'v' && p[1] == 't' && p[2] == ' ') {
            char* end = nullptr;
            float u = std::strtof(p + 3, &end);
            float v = std::strtof(end, &end);
            uvs.push_back({u, v});
        } else if (p[0] == 'v' && p[1] == 'n' && p[2] == ' ') {
            char* end = nullptr;
            float nx = std::strtof(p + 3, &end);
            float ny = std::strtof(end, &end);
            float nz = std::strtof(end, &end);
            norms.push_back({nx, ny, nz});
        } else if (p[0] == 'f' && p[1] == ' ') {
            // Root-cause Bonnie Bowtie rig fix: mat_10 (red bowtie) was wrongly grouped in arm_l in the source OBJ.
            // Re-parent it to torso so it stays anchored to Bonnie's upper chest/collar across ALL animations & never skews arm_l pivot!
            const std::string effectivePart = (isWitheredBonnie && currentMat == "mat_10") ? "torso" : currentPart;
            auto& batch = getBatch(effectivePart, currentMat);
            const char* cur = p + 2;
            for (int k = 0; k < 3; ++k) {
                while (*cur == ' ' || *cur == '\t') ++cur;
                char* end = nullptr;
                long vi = std::strtol(cur, &end, 10);
                long ti = 1, ni = 1;
                if (*end == '/') {
                    cur = end + 1;
                    if (*cur != '/') {
                        ti = std::strtol(cur, &end, 10);
                    } else {
                        end = const_cast<char*>(cur);
                    }
                    if (*end == '/') {
                        cur = end + 1;
                        ni = std::strtol(cur, &end, 10);
                    }
                }
                cur = end;
                sf::Vector3f vp = (vi > 0 && static_cast<size_t>(vi) <= pos.size()) ? pos[vi - 1] : sf::Vector3f{};
                sf::Vector2f uv = (ti > 0 && static_cast<size_t>(ti) <= uvs.size()) ? uvs[ti - 1] : sf::Vector2f{};
                sf::Vector3f n = (ni > 0 && static_cast<size_t>(ni) <= norms.size()) ? norms[ni - 1] : sf::Vector3f{0.f, 1.f, 0.f};
                if (isWitheredBonnie && effectivePart == "head") {
                    // Subtle +0.042 lift seats Bonnie's head naturally on his collarbone (clears bowtie without exposing a long neck!)
                    vp.y += 0.042f;
                    maxY = std::max(maxY, vp.y);
                }
                batch.vertices.push_back({vp.x, vp.y, vp.z, uv.x, uv.y, n.x, n.y, n.z});

                if (effectivePart == "head") {
                    minHeadY = std::min(minHeadY, vp.y);
                    maxHeadY = std::max(maxHeadY, vp.y);
                    coreMinX = std::min(coreMinX, vp.x);
                    coreMaxX = std::max(coreMaxX, vp.x);
                } else if (effectivePart == "torso") {
                    coreMinX = std::min(coreMinX, vp.x);
                    coreMaxX = std::max(coreMaxX, vp.x);
                } else if (effectivePart == "cloth") {
                    clothMinY = std::min(clothMinY, vp.y);
                    clothMaxY = std::max(clothMaxY, vp.y);
                } else if (effectivePart == "hair_back") {
                    hairMaxY = std::max(hairMaxY, vp.y);
                } else if (effectivePart == "arm_l") {
                    maxArmY = std::max(maxArmY, vp.y);
                    armLMinX = std::min(armLMinX, vp.x);
                    armLMaxX = std::max(armLMaxX, vp.x);
                    armLMinY = std::min(armLMinY, vp.y);
                    armLMaxY = std::max(armLMaxY, vp.y);
                } else if (effectivePart == "arm_r") {
                    maxArmY = std::max(maxArmY, vp.y);
                    armRMinX = std::min(armRMinX, vp.x);
                    armRMaxX = std::max(armRMaxX, vp.x);
                    armRMinY = std::min(armRMinY, vp.y);
                    armRMaxY = std::max(armRMaxY, vp.y);
                } else {
                    if (effectivePart == "leg_l") {
                        maxLegY = std::max(maxLegY, vp.y);
                        legLMinY = std::min(legLMinY, vp.y);
                        legLMaxY = std::max(legLMaxY, vp.y);
                    } else if (effectivePart == "leg_r") {
                        maxLegY = std::max(maxLegY, vp.y);
                        legRMinY = std::min(legRMinY, vp.y);
                        legRMaxY = std::max(legRMaxY, vp.y);
                    }
                    coreMinX = std::min(coreMinX, vp.x);
                    coreMaxX = std::max(coreMaxX, vp.x);
                }
            }
            ++triCount_;
        } else if (p[0] == 'g' && p[1] == ' ') {
            std::istringstream iss(p + 2);
            iss >> currentPart;
        } else if (line.rfind("usemtl ", 0) == 0) {
            std::istringstream iss(line.substr(7));
            iss >> currentMat;
        } else if (line.rfind("mtllib ", 0) == 0) {
            std::string mtlName = trimLeft(line.substr(7));
            if (!mtlName.empty() && mtlName.back() == '\r') mtlName.pop_back();
            loadMtlFile(objDir + "/" + mtlName, objDir);
        }
    }

    // Seat Bonnie's red bowtie (mat_10) flush on upper chest collar (above buttons, cleanly clear of raised lower jaw)
    if (isWitheredBonnie) {
        for (auto& b : batches_) {
            if (b.material == "mat_10" && !b.vertices.empty()) {
                float cx = 0.f, cy = 0.f, cz = 0.f;
                for (const auto& v : b.vertices) {
                    cx += v.x; cy += v.y; cz += v.z;
                }
                const float invN = 1.f / static_cast<float>(b.vertices.size());
                cx *= invN; cy *= invN; cz *= invN;
                constexpr float kBowScale = 0.84f;
                for (auto& v : b.vertices) {
                    v.x = cx + (v.x - cx) * kBowScale + 0.022f;
                    v.y = cy + (v.y - cy) * kBowScale - 0.072f;
                    v.z = cz + (v.z - cz) * kBowScale + 0.025f;
                }
            }
        }
    }

    if (maxY > minY) {
        height_ = maxY - minY;
    }
    legPivotY_ = (maxLegY > 0.f) ? (maxLegY - height_ * 0.045f) : (height_ * 0.44f);
    armPivotY_ = (maxArmY > 0.f) ? (maxArmY - height_ * 0.055f) : (height_ * 0.72f);
    headPivotY_ = (maxHeadY > minHeadY) ? (minHeadY + height_ * 0.035f) : (height_ * 0.80f);
    clothPivotY_ = (clothMaxY > clothMinY) ? (clothMaxY - 0.04f) : (height_ * 0.62f);
    clothMinY_   = (clothMaxY > clothMinY) ? clothMinY : (height_ * 0.40f);
    hairPivotY_  = (hairMaxY > 0.f) ? (hairMaxY - 0.08f) : (height_ * 0.88f);

    float armLSpanX = (armLMaxX > armLMinX) ? (armLMaxX - armLMinX) : 0.f;
    float armLSpanY = (armLMaxY > armLMinY) ? (armLMaxY - armLMinY) : 0.f;
    armLTpose_ = (armLSpanX > armLSpanY * 1.05f) && (armLMaxX > 0.35f);
    armLSocketOffsetX_ = 0.f;
    armLPivotZ_ = 0.f;
    if (armLMaxX > armLMinX) {
        float sumY = 0.f, sumZ = 0.f;
        int cnt = 0;
        for (const auto& b : batches_) {
            if (b.part != "arm_l") continue;
            for (const auto& v : b.vertices) {
                if (v.x <= armLMinX + 0.14f && v.y >= armLMaxY - 0.18f) {
                    sumY += v.y;
                    sumZ += v.z;
                    ++cnt;
                }
            }
        }
        armLPivotX_ = armLMinX + std::min(0.055f, armLSpanX * 0.06f);
        armLPivotY_ = (cnt > 0) ? (sumY / static_cast<float>(cnt))
                                : (armLTpose_ ? (armLMaxY - 0.10f) : (armLMaxY - height_ * 0.05f));
        armLPivotZ_ = (cnt > 0) ? (sumZ / static_cast<float>(cnt)) : 0.f;
        if (armLTpose_ && coreMaxX > coreMinX) {
            float targetSocketX = coreMaxX - 0.022f;
            armLSocketOffsetX_ = std::min(0.f, targetSocketX - armLPivotX_);
        }
    } else {
        armLPivotX_ = 0.25f;
        armLPivotY_ = armPivotY_;
    }

    float armRSpanX = (armRMaxX > armRMinX) ? (armRMaxX - armRMinX) : 0.f;
    float armRSpanY = (armRMaxY > armRMinY) ? (armRMaxY - armRMinY) : 0.f;
    armRTpose_ = (armRSpanX > armRSpanY * 1.05f) && (armRMinX < -0.35f);
    armRSocketOffsetX_ = 0.f;
    armRPivotZ_ = 0.f;
    if (armRMaxX > armRMinX) {
        float sumY = 0.f, sumZ = 0.f;
        int cnt = 0;
        float hMinX = 1e9f, hMaxX = -1e9f;
        float hMinY = 1e9f, hMaxY = -1e9f;
        float hMinZ = 1e9f, hMaxZ = -1e9f;
        int hCnt = 0;
        for (const auto& b : batches_) {
            if (b.part != "arm_r") continue;
            for (const auto& v : b.vertices) {
                if (v.x >= armRMaxX - 0.14f && v.y >= armRMaxY - 0.18f) {
                    sumY += v.y;
                    sumZ += v.z;
                    ++cnt;
                }
                bool isHand = armRTpose_ ? (v.x <= armRMinX + armRSpanX * 0.12f)
                                         : (v.y <= armRMinY + armRSpanY * 0.12f);
                if (isHand) {
                    hMinX = std::min(hMinX, v.x);
                    hMaxX = std::max(hMaxX, v.x);
                    hMinY = std::min(hMinY, v.y);
                    hMaxY = std::max(hMaxY, v.y);
                    hMinZ = std::min(hMinZ, v.z);
                    hMaxZ = std::max(hMaxZ, v.z);
                    ++hCnt;
                }
            }
        }
        if (hCnt > 0) {
            // Exact geometric center of the smooth 3-joint articulated C-grip cavity (0.1mm precision)
            handRPos_ = {0.5f * (hMinX + hMaxX) + 0.0162f,
                         0.5f * (hMinY + hMaxY) + 0.0047f,
                         0.5f * (hMinZ + hMaxZ) - 0.0155f};
        }
        armRPivotX_ = armRMaxX - std::min(0.055f, armRSpanX * 0.06f);
        armRPivotY_ = (cnt > 0) ? (sumY / static_cast<float>(cnt))
                                : (armRTpose_ ? (armRMaxY - 0.10f) : (armRMaxY - height_ * 0.05f));
        armRPivotZ_ = (cnt > 0) ? (sumZ / static_cast<float>(cnt)) : 0.f;
        if (armRTpose_ && coreMaxX > coreMinX) {
            float targetSocketX = coreMinX + 0.022f;
            armRSocketOffsetX_ = std::max(0.f, targetSocketX - armRPivotX_);
        }
    } else {
        armRPivotX_ = -0.25f;
        armRPivotY_ = armPivotY_;
    }

    float coreW = (coreMaxX > coreMinX) ? (coreMaxX - coreMinX) : 0.72f;
    // Standing width with arms lowered at sides (torso + upper arm clearance)
    standingWidth_ = std::max(0.75f, coreW + 0.24f);

    // Sub-articulate arms (elbow) and legs (knee) into hierarchical child batches for natural bending
    hasForearmL_ = false;
    hasForearmR_ = false;
    hasShinL_ = false;
    hasShinR_ = false;

    const bool splitArmL = armLTpose_ || (!armLTpose_ && armLSpanY >= 0.72f);
    const bool splitArmR = armRTpose_ || (!armRTpose_ && armRSpanY >= 0.72f);
    const bool splitLegL = (legLMaxY > legLMinY) && ((legLMaxY - legLMinY) >= 0.65f);
    const bool splitLegR = (legRMaxY > legRMinY) && ((legRMaxY - legRMinY) >= 0.65f);

    if (splitArmL) {
        if (armLTpose_) {
            elbowLPivotX_ = armLMinX + armLSpanX * 0.48f;
            float sY = 0.f, sZ = 0.f; int c = 0;
            for (const auto& b : batches_) {
                if (b.part != "arm_l") continue;
                for (const auto& v : b.vertices) {
                    if (std::abs(v.x - elbowLPivotX_) <= 0.08f) { sY += v.y; sZ += v.z; ++c; }
                }
            }
            elbowLPivotY_ = (c > 0) ? (sY / static_cast<float>(c)) : armLPivotY_;
            elbowLPivotZ_ = (c > 0) ? (sZ / static_cast<float>(c)) : armLPivotZ_;
        } else {
            elbowLPivotY_ = armLMaxY - armLSpanY * 0.46f;
            float sX = 0.f, sZ = 0.f; int c = 0;
            for (const auto& b : batches_) {
                if (b.part != "arm_l") continue;
                for (const auto& v : b.vertices) {
                    if (std::abs(v.y - elbowLPivotY_) <= 0.08f) { sX += v.x; sZ += v.z; ++c; }
                }
            }
            elbowLPivotX_ = (c > 0) ? (sX / static_cast<float>(c)) : armLPivotX_;
            elbowLPivotZ_ = (c > 0) ? (sZ / static_cast<float>(c)) : armLPivotZ_;
        }
        hasForearmL_ = true;
    }

    if (splitArmR) {
        if (armRTpose_) {
            elbowRPivotX_ = armRMaxX - armRSpanX * 0.48f;
            float sY = 0.f, sZ = 0.f; int c = 0;
            for (const auto& b : batches_) {
                if (b.part != "arm_r") continue;
                for (const auto& v : b.vertices) {
                    if (std::abs(v.x - elbowRPivotX_) <= 0.08f) { sY += v.y; sZ += v.z; ++c; }
                }
            }
            elbowRPivotY_ = (c > 0) ? (sY / static_cast<float>(c)) : armRPivotY_;
            elbowRPivotZ_ = (c > 0) ? (sZ / static_cast<float>(c)) : armRPivotZ_;
        } else {
            elbowRPivotY_ = armRMaxY - armRSpanY * 0.46f;
            float sX = 0.f, sZ = 0.f; int c = 0;
            for (const auto& b : batches_) {
                if (b.part != "arm_r") continue;
                for (const auto& v : b.vertices) {
                    if (std::abs(v.y - elbowRPivotY_) <= 0.08f) { sX += v.x; sZ += v.z; ++c; }
                }
            }
            elbowRPivotX_ = (c > 0) ? (sX / static_cast<float>(c)) : armRPivotX_;
            elbowRPivotZ_ = (c > 0) ? (sZ / static_cast<float>(c)) : armRPivotZ_;
        }
        hasForearmR_ = true;
    }

    if (splitLegL) {
        kneeLPivotY_ = legLMaxY - (legLMaxY - legLMinY) * 0.48f;
        float sX = 0.f, sZ = 0.f; int c = 0;
        for (const auto& b : batches_) {
            if (b.part != "leg_l") continue;
            for (const auto& v : b.vertices) {
                if (std::abs(v.y - kneeLPivotY_) <= 0.08f) { sX += v.x; sZ += v.z; ++c; }
            }
        }
        kneeLPivotX_ = (c > 0) ? (sX / static_cast<float>(c)) : 0.14f;
        kneeLPivotZ_ = (c > 0) ? (sZ / static_cast<float>(c)) : 0.f;
        hasShinL_ = true;
    }

    if (splitLegR) {
        kneeRPivotY_ = legRMaxY - (legRMaxY - legRMinY) * 0.48f;
        float sX = 0.f, sZ = 0.f; int c = 0;
        for (const auto& b : batches_) {
            if (b.part != "leg_r") continue;
            for (const auto& v : b.vertices) {
                if (std::abs(v.y - kneeRPivotY_) <= 0.08f) { sX += v.x; sZ += v.z; ++c; }
            }
        }
        kneeRPivotX_ = (c > 0) ? (sX / static_cast<float>(c)) : -0.14f;
        kneeRPivotZ_ = (c > 0) ? (sZ / static_cast<float>(c)) : 0.f;
        hasShinR_ = true;
    }

    if (hasForearmL_ || hasForearmR_ || hasShinL_ || hasShinR_) {
        std::vector<ObjMaterialBatch> splitBatches;
        splitBatches.reserve(batches_.size() + 12);
        for (auto& b : batches_) {
            bool doSplit = (b.part == "arm_l" && hasForearmL_) ||
                           (b.part == "arm_r" && hasForearmR_) ||
                           (b.part == "leg_l" && hasShinL_) ||
                           (b.part == "leg_r" && hasShinR_);
            if (!doSplit || b.vertices.size() < 3) {
                splitBatches.push_back(std::move(b));
                continue;
            }
            std::string childPart = (b.part == "arm_l") ? "forearm_l"
                                  : (b.part == "arm_r") ? "forearm_r"
                                  : (b.part == "leg_l") ? "shin_l" : "shin_r";
            ObjMaterialBatch upper{b.part, b.material, {}, 0, 0};
            ObjMaterialBatch lower{childPart, b.material, {}, 0, 0};
            upper.vertices.reserve(b.vertices.size() / 2 + 32);
            lower.vertices.reserve(b.vertices.size() / 2 + 32);

            for (size_t i = 0; i + 2 < b.vertices.size(); i += 3) {
                const auto& v0 = b.vertices[i];
                const auto& v1 = b.vertices[i + 1];
                const auto& v2 = b.vertices[i + 2];
                float cx = (v0.x + v1.x + v2.x) * (1.f / 3.f);
                float cy = (v0.y + v1.y + v2.y) * (1.f / 3.f);
                bool isChild = false;
                if (b.part == "arm_l") {
                    isChild = armLTpose_ ? (cx > elbowLPivotX_) : (cy < elbowLPivotY_);
                } else if (b.part == "arm_r") {
                    isChild = armRTpose_ ? (cx < elbowRPivotX_) : (cy < elbowRPivotY_);
                } else if (b.part == "leg_l") {
                    isChild = (cy < kneeLPivotY_);
                } else if (b.part == "leg_r") {
                    isChild = (cy < kneeRPivotY_);
                }
                auto& dst = isChild ? lower.vertices : upper.vertices;
                dst.push_back(v0);
                dst.push_back(v1);
                dst.push_back(v2);
            }
            if (!upper.vertices.empty()) splitBatches.push_back(std::move(upper));
            if (!lower.vertices.empty()) splitBatches.push_back(std::move(lower));
        }
        batches_ = std::move(splitBatches);
    }

    return triCount_ > 0;
}

void ObjModel::render(const AnimatronicPalette& palette,
                      const sf::Texture* furTex,
                      const AnimPose& pose,
                      float scaleXZ,
                      float scaleY,
                      const ObjModel* rightHandProp,
                      float rightHandPropScale,
                      float rightHandPropPitchDeg,
                      float rightHandPropYawDeg) const {
    const float noEmit[4] = {0.f, 0.f, 0.f, 1.f};
    const auto& glp = getGLBufferProcs();

    // Heavy mechanical robotic gait: weighty foot-plant, articulated elbow/knee flexion,
    // delayed joint follow-through & controlled idle life
    const float walkW = std::clamp(pose.walkBlend, 0.f, 1.f);
    const float chaseW = std::clamp(pose.chaseBlend, 0.f, 1.f);
    const float idleWeight = (1.f - walkW) * std::clamp(pose.idleScale, 0.f, 1.f);

    // Subtle mechanical detent (servo stepping) blended smoothly with organic momentum
    float steppedCycle = std::floor(pose.walkCycle * 8.0f) / 8.0f * 0.11f + pose.walkCycle * 0.89f;
    float armPhase = steppedCycle - 0.26f;   // natural shoulder/arm delay behind hip stride
    float headPhase = steppedCycle - 0.44f;  // subtle head inertia behind torso

    float strideAmp = 22.f + chaseW * 16.f;
    float legSwing = std::sin(steppedCycle) * strideAmp * walkW;
    float armSwing = std::sin(armPhase) * (16.5f + chaseW * 16.5f) * walkW;
    float hipSwayRoll = std::sin(steppedCycle) * (2.4f + chaseW * 1.5f) * walkW;
    float hipTwistYaw = std::cos(steppedCycle) * (3.8f + chaseW * 2.8f) * walkW;

    // Knee flexion: bends smoothly during forward swing pass-through, straightens firmly on foot-plant
    // (leg_l swings forward when cos(steppedCycle) < 0; leg_r when cos(steppedCycle) > 0)
    float legLSwingLift = std::max(0.f, -std::cos(steppedCycle));
    float legRSwingLift = std::max(0.f,  std::cos(steppedCycle));
    float kneeWalkAmp = 24.f + chaseW * 24.f;
    float dynKneeL = std::clamp(legLSwingLift * kneeWalkAmp * walkW + pose.legLKneeDeg, 0.f, 130.f);
    float dynKneeR = std::clamp(legRSwingLift * kneeWalkAmp * walkW + pose.legRKneeDeg, 0.f, 130.f);

    // Elbow flexion: natural relaxed bend while walking, stronger pumping bend while running (never stiff rods!)
    float armLFwd = std::max(0.f, std::sin(armPhase));
    float armRFwd = std::max(0.f, -std::sin(armPhase));
    float baseWalkElbow = (15.f + chaseW * 32.f) * walkW;
    float pumpElbowL = armLFwd * (12.f + chaseW * 18.f) * walkW;
    float pumpElbowR = armRFwd * (12.f + chaseW * 18.f) * walkW;
    float idleElbow = 8.f * idleWeight;
    float dynElbowL = std::clamp(baseWalkElbow + pumpElbowL + idleElbow + pose.armLElbowDeg, 0.f, 78.f);
    float dynElbowR = std::clamp(baseWalkElbow + pumpElbowR + idleElbow + pose.armRElbowDeg, 0.f, 78.f);

    // Weighty vertical stride cadence + analytical toe ground-clearance lift so swinging/lunging feet
    // NEVER sink below y = 0.0 during Idle, Walk, Run, Crouch, Stage Poses, Attack, or Retreat!
    float plantPhase = std::abs(std::cos(steppedCycle)); // 1.0 at mid-swing, 0.0 at heavy foot-plant
    float stepBobY = std::pow(plantPhase, 1.35f) * (0.022f + chaseW * 0.020f) * walkW;

    // Anatomical full-body crouch hip drop: compute exact foot height from bent thigh + shin so shoes stay pinned on y = 0.0!
    float effCrouchDropY = std::max(0.f, pose.crouchDropY);
    if (effCrouchDropY > 0.001f && hasShinL_ && hasShinR_) {
        constexpr float kDegToRad = 3.14159265f / 180.f;
        const float thighLen = std::max(0.15f, legPivotY_ - kneeLPivotY_);
        const float shinLen  = std::max(0.15f, kneeLPivotY_);
        const float hipLRad  = (legSwing * 0.55f + pose.legLPitchDeg) * kDegToRad;
        const float hipRRad  = (-legSwing * 0.55f + pose.legRPitchDeg) * kDegToRad;
        const float reachL   = thighLen * std::cos(hipLRad) + shinLen * std::cos(hipLRad + dynKneeL * kDegToRad);
        const float reachR   = thighLen * std::cos(hipRRad) + shinLen * std::cos(hipRRad + dynKneeR * kDegToRad);
        const float maxReach = std::max(reachL, reachR);
        // Keep lowest planted foot right at y = 0.0 (never sinking under the floor tiles, never floating!)
        effCrouchDropY = std::clamp(legPivotY_ - maxReach, 0.f, std::max(0.f, legPivotY_ - 0.22f));
        stepBobY *= 0.55f;
    } else {
        float maxToeDipDeg = std::max(std::abs(legSwing + pose.legLPitchDeg),
                                      std::abs(-legSwing + pose.legRPitchDeg));
        float toeClearanceY = std::sin(std::min(maxToeDipDeg, 55.f) * (3.14159265f / 180.f)) * 0.065f;
        stepBobY = std::max(stepBobY, toeClearanceY);
    }

    float idleBreathPitch = std::sin(pose.idlePhase * 1.45f) * 1.30f * idleWeight;
    float idleSwayRoll = std::sin(pose.idlePhase * 0.85f) * 1.05f * idleWeight;
    float idleHeadMicroYaw = std::sin(pose.idlePhase * 0.62f) * 3.6f * idleWeight;
    float idleHeadMicroPitch = std::cos(pose.idlePhase * 1.15f) * 1.5f * idleWeight;
    float twitchRoll = std::sin(pose.idlePhase * 37.f) * pose.twitchAmp * 5.2f;
    float twitchYaw = std::cos(pose.idlePhase * 29.f) * pose.twitchAmp * 4.0f;
    float twitchArm = std::sin(pose.idlePhase * 43.f) * pose.twitchAmp * 3.8f;

    float headTilt = std::sin(headPhase * 0.7f) * (2.6f + chaseW * 3.8f) * walkW
                   + pose.headRollDeg + twitchRoll + pose.turnBankDeg * 0.35f;

    const bool fogWasEnabled = (glIsEnabled(GL_FOG) == GL_TRUE);
    const bool normalizeWasEnabled = (glIsEnabled(GL_NORMALIZE) == GL_TRUE);
    if (!normalizeWasEnabled) glEnable(GL_NORMALIZE);

    glPushMatrix();
    if (std::abs(stepBobY) > 0.0004f) glTranslatef(0.f, stepBobY, 0.f);
    glScalef(scaleXZ, scaleY, scaleXZ);

    // Root only receives yaw; torso pitch & roll pivot cleanly around hips (legPivotY_) on UPPER BODY ONLY
    // so forward-leaning poses (like Foxy Stage 3/4 & sprinting) NEVER plunge feet below the floor!
    float totalYaw = pose.torsoYawDeg + hipTwistYaw;
    float totalPitch = pose.torsoPitchDeg + chaseW * 8.5f + idleBreathPitch;
    float totalRoll = pose.torsoRollDeg + hipSwayRoll + idleSwayRoll + pose.turnBankDeg * 0.45f;
    if (std::abs(totalYaw) > 0.05f) glRotatef(totalYaw, 0.f, 1.f, 0.f);

    auto applyUpperBodyLean = [&]() {
        if (effCrouchDropY > 0.0005f) {
            glTranslatef(0.f, -effCrouchDropY, 0.f);
        }
        if (std::abs(totalPitch) > 0.05f || std::abs(totalRoll) > 0.05f) {
            glTranslatef(0.f, legPivotY_, 0.f);
            if (std::abs(totalPitch) > 0.05f) glRotatef(totalPitch, 1.f, 0.f, 0.f);
            if (std::abs(totalRoll) > 0.05f) glRotatef(totalRoll, 0.f, 0.f, 1.f);
            glTranslatef(0.f, -legPivotY_, 0.f);
        }
    };

    const float shoulderLiftY = std::clamp(pose.shoulderLiftDeg, -6.f, 12.f) * 0.0045f
                              + std::sin(pose.idlePhase * 1.45f) * 0.006f * idleWeight;
    const float legSwingScale = (effCrouchDropY > 0.05f) ? 0.55f : 1.0f;

    auto applyLegL = [&]() {
        if (effCrouchDropY > 0.0005f) glTranslatef(0.f, -effCrouchDropY, 0.f);
        glTranslatef(0.f, legPivotY_, 0.f);
        glRotatef(legSwing * legSwingScale + pose.legLPitchDeg, 1.f, 0.f, 0.f);
        glTranslatef(0.f, -legPivotY_, 0.f);
    };
    auto applyLegR = [&]() {
        if (effCrouchDropY > 0.0005f) glTranslatef(0.f, -effCrouchDropY, 0.f);
        glTranslatef(0.f, legPivotY_, 0.f);
        glRotatef(-legSwing * legSwingScale + pose.legRPitchDeg, 1.f, 0.f, 0.f);
        glTranslatef(0.f, -legPivotY_, 0.f);
    };
    auto applyArmL = [&]() {
        float baseDropZ = armLTpose_ ? -74.f : 0.f;
        float splayWave = (std::sin(armPhase * 0.5f) * 3.0f + std::cos(armPhase) * 1.8f) * walkW
                        + std::sin(pose.idlePhase * 1.1f) * 1.2f * idleWeight;
        float splayZ = baseDropZ - pose.armLSplayDeg + splayWave;
        float swingX = -armSwing + pose.armLPitchDeg - chaseW * 34.f + twitchArm * 0.6f;
        float twistY = std::sin(steppedCycle) * (7.5f + chaseW * 5.0f) * walkW + pose.armLTwistDeg;
        glTranslatef(armLPivotX_ + armLSocketOffsetX_, armLPivotY_ + shoulderLiftY, armLPivotZ_);
        glRotatef(swingX, 1.f, 0.f, 0.f);
        glRotatef(twistY, 0.f, 1.f, 0.f);
        glRotatef(splayZ, 0.f, 0.f, 1.f);
        glTranslatef(-armLPivotX_, -armLPivotY_, -armLPivotZ_);
    };
    auto applyArmR = [&]() {
        float baseDropZ = armRTpose_ ? 74.f : 0.f;
        float splayWave = (std::sin(armPhase * 0.5f + 1.57f) * 3.0f + std::cos(armPhase) * 1.8f) * walkW
                        + std::sin(pose.idlePhase * 1.1f + 1.2f) * 1.2f * idleWeight;
        float splayZ = baseDropZ + pose.armRSplayDeg - splayWave;
        float swingX = armSwing + pose.armRPitchDeg - chaseW * 34.f - twitchArm * 0.6f;
        float twistY = -std::sin(steppedCycle) * (7.5f + chaseW * 5.0f) * walkW + pose.armRTwistDeg;
        glTranslatef(armRPivotX_ + armRSocketOffsetX_, armRPivotY_ + shoulderLiftY, armRPivotZ_);
        glRotatef(swingX, 1.f, 0.f, 0.f);
        glRotatef(twistY, 0.f, 1.f, 0.f);
        glRotatef(splayZ, 0.f, 0.f, 1.f);
        glTranslatef(-armRPivotX_, -armRPivotY_, -armRPivotZ_);
    };

    glDisableClientState(GL_COLOR_ARRAY);
#if !defined(FNN_GLES)
    glDisableClientState(GL_INDEX_ARRAY);
    glDisableClientState(GL_EDGE_FLAG_ARRAY);
#endif
    glEnableClientState(GL_VERTEX_ARRAY);
    glEnableClientState(GL_NORMAL_ARRAY);
    glEnableClientState(GL_TEXTURE_COORD_ARRAY);

    for (const auto& batch : batches_) {
        const size_t vCount = (batch.vboId != 0 && batch.vboVertexCount > 0) ? batch.vboVertexCount : batch.vertices.size();
        if (vCount == 0) continue;
        if (pose.hideHead && (batch.part == "head" || batch.part == "hair_back" || batch.part == "neck_collar")) continue;
        if (pose.hideRightArm && (batch.part == "arm_r" || batch.part == "forearm_r")) continue;
        ensureBatchVBO(batch);

        glPushMatrix();

        const bool isDynamicCloth = (batch.part == "cloth");
        const bool isDynamicHair  = (batch.part == "hair_back");

        if (batch.part == "leg_l") {
            applyLegL();
        } else if (batch.part == "shin_l") {
            applyLegL();
            if (hasShinL_ && dynKneeL > 0.1f) {
                glTranslatef(kneeLPivotX_, kneeLPivotY_, kneeLPivotZ_);
                glRotatef(dynKneeL, 1.f, 0.f, 0.f);
                glTranslatef(-kneeLPivotX_, -kneeLPivotY_, -kneeLPivotZ_);
            }
        } else if (batch.part == "leg_r") {
            applyLegR();
        } else if (batch.part == "shin_r") {
            applyLegR();
            if (hasShinR_ && dynKneeR > 0.1f) {
                glTranslatef(kneeRPivotX_, kneeRPivotY_, kneeRPivotZ_);
                glRotatef(dynKneeR, 1.f, 0.f, 0.f);
                glTranslatef(-kneeRPivotX_, -kneeRPivotY_, -kneeRPivotZ_);
            }
        } else if (batch.part == "arm_l") {
            applyUpperBodyLean();
            applyArmL();
        } else if (batch.part == "forearm_l") {
            applyUpperBodyLean();
            applyArmL();
            if (hasForearmL_ && dynElbowL > 0.1f) {
                glTranslatef(elbowLPivotX_, elbowLPivotY_, elbowLPivotZ_);
                if (armLTpose_) glRotatef(-dynElbowL, 0.f, 1.f, 0.f);
                else            glRotatef(-dynElbowL, 1.f, 0.f, 0.f);
                glTranslatef(-elbowLPivotX_, -elbowLPivotY_, -elbowLPivotZ_);
            }
        } else if (batch.part == "arm_r") {
            applyUpperBodyLean();
            applyArmR();
        } else if (batch.part == "forearm_r") {
            applyUpperBodyLean();
            applyArmR();
            if (hasForearmR_ && dynElbowR > 0.1f) {
                glTranslatef(elbowRPivotX_, elbowRPivotY_, elbowRPivotZ_);
                if (armRTpose_) glRotatef(dynElbowR, 0.f, 1.f, 0.f);
                else            glRotatef(-dynElbowR, 1.f, 0.f, 0.f);
                glTranslatef(-elbowRPivotX_, -elbowRPivotY_, -elbowRPivotZ_);
            }
        } else if (batch.part == "head" || isDynamicHair) {
            applyUpperBodyLean();
            glTranslatef(0.f, headPivotY_, 0.f);
            float headCounterYaw = -hipTwistYaw * 0.45f + pose.turnBankDeg * 0.55f + idleHeadMicroYaw + twitchYaw;
            glRotatef(pose.headYawDeg + headCounterYaw, 0.f, 1.f, 0.f);
            glRotatef(pose.headPitchDeg + idleHeadMicroPitch, 1.f, 0.f, 0.f);
            glRotatef(headTilt, 0.f, 0.f, 1.f);
            if (pose.jawOpenDeg > 0.1f && !isDynamicHair) {
                glRotatef(std::sin(pose.jawOpenDeg * 0.25f) * 2.5f, 1.f, 0.f, 0.f);
            }
            glTranslatef(0.f, -headPivotY_, 0.f);
            if (isDynamicHair && (std::abs(pose.hairSwingPitchDeg) > 0.05f || std::abs(pose.hairSwingRollDeg) > 0.05f)) {
                glTranslatef(0.f, hairPivotY_, -0.06f);
                glRotatef(std::clamp(pose.hairSwingPitchDeg, -22.f, 26.f), 1.f, 0.f, 0.f);
                glRotatef(std::clamp(pose.hairSwingRollDeg, -20.f, 20.f), 0.f, 0.f, 1.f);
                glTranslatef(0.f, -hairPivotY_, 0.06f);
            }
        } else if (isDynamicCloth) {
            applyUpperBodyLean();
            glTranslatef(0.f, clothPivotY_, 0.f);
            if (std::abs(pose.clothSwingPitchDeg) > 0.05f) {
                glRotatef(std::clamp(pose.clothSwingPitchDeg, -18.f, 22.f), 1.f, 0.f, 0.f);
            }
            if (std::abs(pose.clothSwingRollDeg) > 0.05f) {
                glRotatef(std::clamp(pose.clothSwingRollDeg, -16.f, 16.f), 0.f, 0.f, 1.f);
            }
            float flare = std::clamp(pose.clothFlareScale, 0.96f, 1.15f);
            if (std::abs(flare - 1.f) > 0.002f) {
                glScalef(flare, 1.f, flare);
            }
            glTranslatef(0.f, -clothPivotY_, 0.f);
        } else {
            applyUpperBodyLean();
        }

        auto mtlIt = materials_.find(batch.material);
        if (mtlIt != materials_.end()) {
            if (mtlIt->second.hasTexture) {
                glEnable(GL_TEXTURE_2D);
                sf::Texture::bind(&mtlIt->second.texture);
                glc::color3f(1.f, 1.f, 1.f);
            } else {
                glDisable(GL_TEXTURE_2D);
                bindWhiteTexture();
                const sf::Color& c = mtlIt->second.diffuse;
                glc::color3f(c.r / 255.f, c.g / 255.f, c.b / 255.f);
            }
        } else {
            sf::Color c = palette.body;
            if (batch.material == "body" && furTex != nullptr) {
                glEnable(GL_TEXTURE_2D);
                sf::Texture::bind(furTex);
                glc::color3f(1.f, 1.f, 1.f);
            } else {
                glDisable(GL_TEXTURE_2D);
                bindWhiteTexture();
                glc::color3f(c.r / 255.f, c.g / 255.f, c.b / 255.f);
            }
        }

        if (fogWasEnabled) glEnable(GL_FOG);
        bool isRedEyeMat = (batch.material == "mat_eye" || batch.material == "mat_6" ||
                            (mtlIt != materials_.end() && !mtlIt->second.hasTexture &&
                             mtlIt->second.diffuse.r > 200 && mtlIt->second.diffuse.g < 45 &&
                             mtlIt->second.diffuse.b < 45));
        if (isRedEyeMat) {
            float glow = std::clamp(pose.eyeGlow, 0.f, 1.f);
            if (glow > 0.02f && palette.eye.r > 100) {
                // Deep focused crimson glow strictly inside eye sockets (no glowing-orb blowout or face bleed)
                float emitR = (0.08f + glow * 0.84f) * (palette.eye.r / 255.f);
                float emitG = (0.004f + glow * 0.045f) * (palette.eye.g / 255.f);
                float emitB = (0.004f + glow * 0.032f) * (palette.eye.b / 255.f);
                float eyeEmit[4] = {emitR, emitG, emitB, 1.f};
                if (fogWasEnabled) glDisable(GL_FOG);
                glMaterialfv(GL_FRONT_AND_BACK, GL_EMISSION, eyeEmit);
                float colScale = 0.14f + 0.56f * glow;
                glc::color3f((palette.eye.r / 255.f) * colScale,
                             (palette.eye.g / 255.f) * colScale,
                             (palette.eye.b / 255.f) * colScale);
            } else {
                // Shut / powered-down unlit sockets
                glMaterialfv(GL_FRONT_AND_BACK, GL_EMISSION, noEmit);
                glc::color3f(0.035f, 0.020f, 0.022f);
            }
        } else {
            glMaterialfv(GL_FRONT_AND_BACK, GL_EMISSION, noEmit);
        }

#if defined(FNN_ANDROID)
        if (false && isDynamicCloth && !batch.vertices.empty() && pose.clothWaveAmp > 0.004f) {
#else
        if (isDynamicCloth && !batch.vertices.empty() && pose.clothWaveAmp > 0.004f) {
#endif
            static thread_local std::vector<ObjVertex> clothVerts;
            clothVerts = batch.vertices;
            const float invSpan = 1.f / std::max(0.18f, clothPivotY_ - clothMinY_);
            const float tPhase = pose.clothTimeSec;
            const float amp = std::min(0.032f, pose.clothWaveAmp);
            for (auto& v : clothVerts) {
                float drop = std::clamp((clothPivotY_ - v.y) * invSpan, 0.f, 1.f);
                float w = drop * drop;
                if (w > 0.002f) {
                    float ang = std::atan2(v.x, v.z);
                    float rip = std::sin(ang * 3.f + tPhase * 5.2f) * 0.65f
                              + std::cos(ang * 2.f - tPhase * 3.6f) * 0.35f;
                    float radial = amp * w * rip;
                    float r2 = std::hypot(v.x, v.z);
                    if (r2 > 0.02f) {
                        v.x += (v.x / r2) * radial;
                        v.z += (v.z / r2) * radial;
                    }
                    v.y += std::abs(radial) * 0.22f;
                }
            }
            if (glp.supported) glp.bindBuffer(kGLArrayBuffer, 0);
            const auto* ptr = clothVerts.data();
            glVertexPointer(3, GL_FLOAT, sizeof(ObjVertex), &ptr->x);
            glTexCoordPointer(2, GL_FLOAT, sizeof(ObjVertex), &ptr->u);
            glNormalPointer(GL_FLOAT, sizeof(ObjVertex), &ptr->nx);
            glDrawArrays(GL_TRIANGLES, 0, static_cast<GLsizei>(clothVerts.size()));
        } else if (batch.vboId != 0 && glp.supported) {
            glp.bindBuffer(kGLArrayBuffer, static_cast<GLuint>(batch.vboId));
            glVertexPointer(3, GL_FLOAT, sizeof(ObjVertex), reinterpret_cast<const void*>(offsetof(ObjVertex, x)));
            glTexCoordPointer(2, GL_FLOAT, sizeof(ObjVertex), reinterpret_cast<const void*>(offsetof(ObjVertex, u)));
            glNormalPointer(GL_FLOAT, sizeof(ObjVertex), reinterpret_cast<const void*>(offsetof(ObjVertex, nx)));
            glDrawArrays(GL_TRIANGLES, 0, static_cast<GLsizei>(batch.vboVertexCount > 0 ? batch.vboVertexCount : batch.vertices.size()));
            glp.bindBuffer(kGLArrayBuffer, 0);
        } else if (!batch.vertices.empty()) {
            const auto* ptr = batch.vertices.data();
            glVertexPointer(3, GL_FLOAT, sizeof(ObjVertex), &ptr->x);
            glTexCoordPointer(2, GL_FLOAT, sizeof(ObjVertex), &ptr->u);
            glNormalPointer(GL_FLOAT, sizeof(ObjVertex), &ptr->nx);
            glDrawArrays(GL_TRIANGLES, 0, static_cast<GLsizei>(batch.vertices.size()));
        }

        glPopMatrix();
    }

    // Part 3: Real Hand-to-Flashlight Attachment rendered INSIDE the exact right forearm/hand hierarchy!
    // Physically locks the 3D flashlight into Hu Tao's actual right palm across FP, Mirror, and CCTV!
    if (rightHandProp != nullptr) {
        if (glp.supported) glp.bindBuffer(kGLArrayBuffer, 0);
        glDisableClientState(GL_TEXTURE_COORD_ARRAY);
        glDisableClientState(GL_NORMAL_ARRAY);
        glDisableClientState(GL_VERTEX_ARRAY);
        glMaterialfv(GL_FRONT_AND_BACK, GL_EMISSION, noEmit);
        glPushMatrix();
        applyUpperBodyLean();
        applyArmR();
        if (hasForearmR_ && dynElbowR > 0.1f) {
            glTranslatef(elbowRPivotX_, elbowRPivotY_, elbowRPivotZ_);
            if (armRTpose_) glRotatef(dynElbowR, 0.f, 1.f, 0.f);
            else            glRotatef(-dynElbowR, 1.f, 0.f, 0.f);
            glTranslatef(-elbowRPivotX_, -elbowRPivotY_, -elbowRPivotZ_);
        }
        // Place flashlight identically inside Hu Tao's smooth 3-joint C-grip via exact inverse M_fp^-1 (1:1 match across FP, CCTV & Mirror!)
        const float flS = rightHandPropScale * 0.80f;
        glTranslatef(handRPos_.x, handRPos_.y, handRPos_.z);
        glRotatef(42.f, 1.f, 0.f, 0.f);
        glRotatef(180.f, 0.f, 1.f, 0.f);
        glRotatef(146.f, 0.f, 0.f, 1.f);
        glRotatef(rightHandPropYawDeg * 0.25f, 0.f, 1.f, 0.f);
        glRotatef(rightHandPropPitchDeg * 0.25f, 1.f, 0.f, 0.f);
        glTranslatef(0.f, -0.040f * flS, -0.036f * flS);
        glRotatef(180.f, 0.f, 1.f, 0.f);
        rightHandProp->renderProp(flS);
        glPopMatrix();
    } else {
        if (glp.supported) glp.bindBuffer(kGLArrayBuffer, 0);
        glDisableClientState(GL_TEXTURE_COORD_ARRAY);
        glDisableClientState(GL_NORMAL_ARRAY);
        glDisableClientState(GL_VERTEX_ARRAY);
    }
    glPopMatrix();

    if (!normalizeWasEnabled) glDisable(GL_NORMALIZE);
    if (fogWasEnabled) glEnable(GL_FOG);
    glMaterialfv(GL_FRONT_AND_BACK, GL_EMISSION, noEmit);
    glEnable(GL_TEXTURE_2D);
}

void ObjModel::renderProp(float uniformScale) const {
    renderProp(uniformScale, uniformScale, uniformScale, false);
}

void ObjModel::renderProp(float scaleX, float scaleY, float scaleZ, bool alphaBlend) const {
    const auto& glp = getGLBufferProcs();
    const bool needNorm = (std::abs(scaleX - 1.f) > 0.001f || std::abs(scaleY - 1.f) > 0.001f || std::abs(scaleZ - 1.f) > 0.001f);
    const GLboolean normWas = glIsEnabled(GL_NORMALIZE);
    if (needNorm && !normWas) glEnable(GL_NORMALIZE);

    const GLboolean blendWas = glIsEnabled(GL_BLEND);
    if (alphaBlend) {
        glEnable(GL_BLEND);
        glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        glDepthMask(GL_FALSE);
    }

    glPushMatrix();
    glScalef(scaleX, scaleY, scaleZ);

    glDisableClientState(GL_COLOR_ARRAY);
#if !defined(FNN_GLES)
    glDisableClientState(GL_INDEX_ARRAY);
    glDisableClientState(GL_EDGE_FLAG_ARRAY);
#endif
    glEnableClientState(GL_VERTEX_ARRAY);
    glEnableClientState(GL_NORMAL_ARRAY);
    glEnableClientState(GL_TEXTURE_COORD_ARRAY);

    for (const auto& batch : batches_) {
        const size_t vCount = (batch.vboId != 0 && batch.vboVertexCount > 0) ? batch.vboVertexCount : batch.vertices.size();
        if (vCount == 0) continue;
        ensureBatchVBO(batch);

        const bool isLeafCutout = (batch.part == "leaves");
        if (isLeafCutout) {
            glEnable(GL_ALPHA_TEST);
            glAlphaFunc(GL_GREATER, 0.36f);
        }

        auto mtlIt = materials_.find(batch.material);
        if (mtlIt != materials_.end() && mtlIt->second.hasTexture) {
            glEnable(GL_TEXTURE_2D);
            sf::Texture::bind(&mtlIt->second.texture);
            glc::color3f(1.f, 1.f, 1.f);
        } else if (mtlIt != materials_.end()) {
            glDisable(GL_TEXTURE_2D);
            bindWhiteTexture();
            const sf::Color& c = mtlIt->second.diffuse;
            glc::color3f(c.r / 255.f, c.g / 255.f, c.b / 255.f);
        } else {
            glDisable(GL_TEXTURE_2D);
            bindWhiteTexture();
            glc::color3f(0.75f, 0.75f, 0.75f);
        }

        if (batch.vboId != 0 && glp.supported) {
            glp.bindBuffer(kGLArrayBuffer, static_cast<GLuint>(batch.vboId));
            glVertexPointer(3, GL_FLOAT, sizeof(ObjVertex), reinterpret_cast<const void*>(offsetof(ObjVertex, x)));
            glTexCoordPointer(2, GL_FLOAT, sizeof(ObjVertex), reinterpret_cast<const void*>(offsetof(ObjVertex, u)));
            glNormalPointer(GL_FLOAT, sizeof(ObjVertex), reinterpret_cast<const void*>(offsetof(ObjVertex, nx)));
            glDrawArrays(GL_TRIANGLES, 0, static_cast<GLsizei>(batch.vboVertexCount > 0 ? batch.vboVertexCount : batch.vertices.size()));
            glp.bindBuffer(kGLArrayBuffer, 0);
        } else if (!batch.vertices.empty()) {
            const auto* ptr = batch.vertices.data();
            glVertexPointer(3, GL_FLOAT, sizeof(ObjVertex), &ptr->x);
            glTexCoordPointer(2, GL_FLOAT, sizeof(ObjVertex), &ptr->u);
            glNormalPointer(GL_FLOAT, sizeof(ObjVertex), &ptr->nx);
            glDrawArrays(GL_TRIANGLES, 0, static_cast<GLsizei>(batch.vertices.size()));
        }
        if (isLeafCutout) {
            glDisable(GL_ALPHA_TEST);
        }
    }

    if (glp.supported) glp.bindBuffer(kGLArrayBuffer, 0);
    glDisableClientState(GL_TEXTURE_COORD_ARRAY);
    glDisableClientState(GL_NORMAL_ARRAY);
    glDisableClientState(GL_VERTEX_ARRAY);
    glPopMatrix();
    if (alphaBlend) {
        glDepthMask(GL_TRUE);
        if (!blendWas) glDisable(GL_BLEND);
    }
    if (needNorm && !normWas) glDisable(GL_NORMALIZE);
    glEnable(GL_TEXTURE_2D);
}

void ObjModel::renderClothProp(float scaleX, float scaleY, float scaleZ, float timeSec, float phaseOffset) const {
    const auto& glp = getGLBufferProcs();
    const bool needNorm = (std::abs(scaleX - 1.f) > 1e-4f || std::abs(scaleY - 1.f) > 1e-4f || std::abs(scaleZ - 1.f) > 1e-4f);
    const GLboolean normWas = glIsEnabled(GL_NORMALIZE);
    if (needNorm && !normWas) glEnable(GL_NORMALIZE);

    glPushMatrix();
    glScalef(scaleX, scaleY, scaleZ);

    glDisableClientState(GL_COLOR_ARRAY);
#if !defined(FNN_GLES)
    glDisableClientState(GL_INDEX_ARRAY);
    glDisableClientState(GL_EDGE_FLAG_ARRAY);
#endif
    glEnableClientState(GL_VERTEX_ARRAY);
    glEnableClientState(GL_NORMAL_ARRAY);
    glEnableClientState(GL_TEXTURE_COORD_ARRAY);

    static thread_local std::vector<ObjVertex> animVerts;

    for (const auto& batch : batches_) {
        const size_t vCount = (batch.vboId != 0 && batch.vboVertexCount > 0) ? batch.vboVertexCount : batch.vertices.size();
        if (vCount == 0) continue;

        auto mtlIt = materials_.find(batch.material);
        if (mtlIt != materials_.end() && mtlIt->second.hasTexture) {
            glEnable(GL_TEXTURE_2D);
            sf::Texture::bind(&mtlIt->second.texture);
            glc::color3f(1.f, 1.f, 1.f);
        } else if (mtlIt != materials_.end()) {
            glDisable(GL_TEXTURE_2D);
            bindWhiteTexture();
            const sf::Color& c = mtlIt->second.diffuse;
            glc::color3f(c.r / 255.f, c.g / 255.f, c.b / 255.f);
        } else {
            glDisable(GL_TEXTURE_2D);
            bindWhiteTexture();
            glc::color3f(0.75f, 0.75f, 0.75f);
        }

        if (batch.material == "tbl_cloth" && !batch.vertices.empty()) {
            // Soft matte cloth breeze animation: tabletop (y >= 0.81) stays 100% locked solid so plates/cups never shift,
            // while hanging skirt & draped corners sway organically like a gentle indoor AC breeze!
            animVerts.resize(batch.vertices.size());
            const float t1 = timeSec * 1.45f + phaseOffset;
            const float t2 = timeSec * 2.15f + phaseOffset * 1.7f;
            for (size_t i = 0; i < batch.vertices.size(); ++i) {
                ObjVertex v = batch.vertices[i];
                if (v.y < 0.81f) {
                    float drape = std::clamp((0.81f - v.y) / 0.55f, 0.f, 1.f);
                    float w = drape * drape; // Smooth quadratic hang flexibility
                    float waveX = std::sin(t1 + v.z * 2.4f + v.x * 1.3f) * 0.015f
                                + std::cos(t2 + v.x * 3.1f) * 0.006f;
                    float waveZ = std::cos(t1 * 0.85f + v.x * 2.2f - v.z * 1.6f) * 0.015f
                                + std::sin(t2 * 0.90f + v.z * 2.9f) * 0.006f;
                    v.x += waveX * w;
                    v.z += waveZ * w;
                    v.y += std::abs(waveX + waveZ) * 0.22f * w;
                }
                animVerts[i] = v;
            }
            if (glp.supported) glp.bindBuffer(kGLArrayBuffer, 0);
            const auto* ptr = animVerts.data();
            glVertexPointer(3, GL_FLOAT, sizeof(ObjVertex), &ptr->x);
            glTexCoordPointer(2, GL_FLOAT, sizeof(ObjVertex), &ptr->u);
            glNormalPointer(GL_FLOAT, sizeof(ObjVertex), &ptr->nx);
            glDrawArrays(GL_TRIANGLES, 0, static_cast<GLsizei>(animVerts.size()));
        } else {
            ensureBatchVBO(batch);
            if (batch.vboId != 0 && glp.supported) {
                glp.bindBuffer(kGLArrayBuffer, static_cast<GLuint>(batch.vboId));
                glVertexPointer(3, GL_FLOAT, sizeof(ObjVertex), reinterpret_cast<const void*>(offsetof(ObjVertex, x)));
                glTexCoordPointer(2, GL_FLOAT, sizeof(ObjVertex), reinterpret_cast<const void*>(offsetof(ObjVertex, u)));
                glNormalPointer(GL_FLOAT, sizeof(ObjVertex), reinterpret_cast<const void*>(offsetof(ObjVertex, nx)));
                glDrawArrays(GL_TRIANGLES, 0, static_cast<GLsizei>(batch.vboVertexCount > 0 ? batch.vboVertexCount : batch.vertices.size()));
                glp.bindBuffer(kGLArrayBuffer, 0);
            } else if (!batch.vertices.empty()) {
                const auto* ptr = batch.vertices.data();
                glVertexPointer(3, GL_FLOAT, sizeof(ObjVertex), &ptr->x);
                glTexCoordPointer(2, GL_FLOAT, sizeof(ObjVertex), &ptr->u);
                glNormalPointer(GL_FLOAT, sizeof(ObjVertex), &ptr->nx);
                glDrawArrays(GL_TRIANGLES, 0, static_cast<GLsizei>(batch.vertices.size()));
            }
        }
    }

    if (glp.supported) glp.bindBuffer(kGLArrayBuffer, 0);
    glDisableClientState(GL_TEXTURE_COORD_ARRAY);
    glDisableClientState(GL_NORMAL_ARRAY);
    glDisableClientState(GL_VERTEX_ARRAY);
    glPopMatrix();
    if (needNorm && !normWas) glDisable(GL_NORMALIZE);
    glEnable(GL_TEXTURE_2D);
}

void ObjModel::renderFirstPersonRightArm(const ObjModel* flashlightProp,
                                         float flScale,
                                         float walkBob,
                                         float walkBlend,
                                         float swayYaw,
                                         float swayPitch,
                                         float raiseBlend,
                                         float crouchBlend,
                                         float tremorX,
                                         float tremorY,
                                         float camPitchDeg,
                                         float sprintBlend,
                                         float elapsedSec) const {
    const auto& glp = getGLBufferProcs();
    const float raise = std::clamp(raiseBlend, 0.f, 1.f);
    const float crouch = std::clamp(crouchBlend, 0.f, 1.f);
    const float wb = std::clamp(walkBlend, 0.f, 1.f);
    const float sp = std::clamp(sprintBlend, 0.f, 1.f);
    const float idleW = 1.f - wb;

    // Living organic motion across Idle, Walk, Run, Crouch & Vent:
    // - Idle: soft calm breathing drift so hand never looks frozen
    // - Walk / Run: smooth rhythmic stride carry & athletic sprint tuck
    // - Crouch: lower, steadier stealth hold
    // - Look up/down: subtle ergonomic wrist settle while flashlight beam stays 100% locked to crosshair!
    const float breathX = std::cos(elapsedSec * 0.95f) * 0.0020f * idleW;
    const float breathY = std::sin(elapsedSec * 1.65f) * 0.0030f * idleW;
    const float strideScale = (1.f - 0.35f * crouch) * (1.f + 0.35f * sp);
    const float bobX = std::cos(walkBob * 0.5f) * 0.0095f * wb * strideScale;
    const float bobY = std::sin(walkBob) * 0.0110f * wb * strideScale;
    const float pitchComp = std::clamp(camPitchDeg, -55.f, 55.f) * 0.00022f;

    const float posX = 0.195f + (1.f - raise) * 0.055f - crouch * 0.014f - sp * 0.016f + bobX + breathX + tremorX;
    const float posY = -0.165f - (1.f - raise) * 0.145f - crouch * 0.018f - sp * 0.012f + pitchComp + bobY + breathY + tremorY;
    const float posZ = -0.415f + (1.f - raise) * 0.042f + crouch * 0.014f + sp * 0.018f;

    const float pitchDeg = -4.0f - (1.f - raise) * 24.f - crouch * 2.5f - sp * 5.0f + swayPitch * 0.62f + std::clamp(camPitchDeg, -55.f, 55.f) * 0.04f;
    const float yawDeg   =  6.0f - (1.f - raise) * 10.f + sp * 4.0f + swayYaw * 0.72f;
    const float rollDeg  = (-3.0f - sp * 3.5f) * wb * std::cos(walkBob * 0.5f) - (1.f - raise) * 7.5f + std::sin(elapsedSec * 0.85f) * 0.85f * idleW;

    const GLboolean normWas = glIsEnabled(GL_NORMALIZE);
    if (!normWas) glEnable(GL_NORMALIZE);

    glPushMatrix();
    glTranslatef(posX, posY, posZ);
    glRotatef(yawDeg, 0.f, 1.f, 0.f);
    glRotatef(pitchDeg, 1.f, 0.f, 0.f);
    glRotatef(rollDeg, 0.f, 0.f, 1.f);

    // 1. Render actual 3D Flashlight nested snugly INSIDE Hu Tao's smooth 3-joint articulated fingers!
    const float flS = flScale * 0.80f;
    if (flashlightProp != nullptr) {
        glPushMatrix();
        glTranslatef(0.f, -0.040f * flS, -0.036f * flS);
        glRotatef(180.f, 0.f, 1.f, 0.f);
        flashlightProp->renderProp(flS);
        glPopMatrix();
    }

    // 2. Render Hu Tao's REAL high-res smooth 3-joint right hand, red bracelet & extended forearm at UNIFIED 1.0x scale!
    glPushMatrix();
    glRotatef(-146.f, 0.f, 0.f, 1.f);
    glRotatef(180.f, 0.f, 1.f, 0.f);
    glRotatef(-42.f, 1.f, 0.f, 0.f);
    glTranslatef(-handRPos_.x, -handRPos_.y, -handRPos_.z);

    glDisableClientState(GL_COLOR_ARRAY);
#if !defined(FNN_GLES)
    glDisableClientState(GL_INDEX_ARRAY);
    glDisableClientState(GL_EDGE_FLAG_ARRAY);
#endif
    glEnableClientState(GL_VERTEX_ARRAY);
    glEnableClientState(GL_NORMAL_ARRAY);
    glEnableClientState(GL_TEXTURE_COORD_ARRAY);

    for (const auto& batch : batches_) {
        const size_t vCount = (batch.vboId != 0 && batch.vboVertexCount > 0) ? batch.vboVertexCount : batch.vertices.size();
        if (vCount == 0) continue;
        if (batch.part != "arm_r" && batch.part != "forearm_r") continue;
        ensureBatchVBO(batch);

        auto mtlIt = materials_.find(batch.material);
        if (mtlIt != materials_.end() && mtlIt->second.hasTexture) {
            glEnable(GL_TEXTURE_2D);
            sf::Texture::bind(&mtlIt->second.texture);
            glc::color3f(1.f, 1.f, 1.f);
        } else if (mtlIt != materials_.end()) {
            glDisable(GL_TEXTURE_2D);
            bindWhiteTexture();
            const sf::Color& c = mtlIt->second.diffuse;
            glc::color3f(c.r / 255.f, c.g / 255.f, c.b / 255.f);
        } else {
            glDisable(GL_TEXTURE_2D);
            bindWhiteTexture();
            glc::color3f(0.88f, 0.80f, 0.75f);
        }

        if (batch.vboId != 0 && glp.supported) {
            glp.bindBuffer(kGLArrayBuffer, static_cast<GLuint>(batch.vboId));
            glVertexPointer(3, GL_FLOAT, sizeof(ObjVertex), reinterpret_cast<const void*>(offsetof(ObjVertex, x)));
            glTexCoordPointer(2, GL_FLOAT, sizeof(ObjVertex), reinterpret_cast<const void*>(offsetof(ObjVertex, u)));
            glNormalPointer(GL_FLOAT, sizeof(ObjVertex), reinterpret_cast<const void*>(offsetof(ObjVertex, nx)));
            glDrawArrays(GL_TRIANGLES, 0, static_cast<GLsizei>(batch.vboVertexCount > 0 ? batch.vboVertexCount : batch.vertices.size()));
            glp.bindBuffer(kGLArrayBuffer, 0);
        } else if (!batch.vertices.empty()) {
            const auto* ptr = batch.vertices.data();
            glVertexPointer(3, GL_FLOAT, sizeof(ObjVertex), &ptr->x);
            glTexCoordPointer(2, GL_FLOAT, sizeof(ObjVertex), &ptr->u);
            glNormalPointer(GL_FLOAT, sizeof(ObjVertex), &ptr->nx);
            glDrawArrays(GL_TRIANGLES, 0, static_cast<GLsizei>(batch.vertices.size()));
        }
    }

    if (glp.supported) glp.bindBuffer(kGLArrayBuffer, 0);
    glDisableClientState(GL_TEXTURE_COORD_ARRAY);
    glDisableClientState(GL_NORMAL_ARRAY);
    glDisableClientState(GL_VERTEX_ARRAY);
    glPopMatrix();

    glPopMatrix();
    if (!normWas) glDisable(GL_NORMALIZE);
    glEnable(GL_TEXTURE_2D);
}

} // namespace fnn
