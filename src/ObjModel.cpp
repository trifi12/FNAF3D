#include "ObjModel.h"
#include "GLESCompat.h"
#include "Platform.h"

#ifdef _WIN32
#define FNN_GL_API APIENTRY
#else
#define FNN_GL_API
#endif
#include <SFML/Window/Context.hpp>
#include <cstring>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <fstream>
#include <sstream>

namespace fnn {

namespace {
constexpr unsigned int kGLArrayBuffer = 0x8892u;
constexpr unsigned int kGLStaticDraw  = 0x88E4u;

using PFN_GenBuffers    = void(FNN_GL_API*)(GLsizei, GLuint*);
using PFN_BindBuffer    = void(FNN_GL_API*)(unsigned int, GLuint);
using PFN_BufferData    = void(FNN_GL_API*)(unsigned int, std::ptrdiff_t, const void*, unsigned int);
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
#if defined(__ANDROID__) || defined(FNN_USE_GLES)
        // Use client-side vertex arrays on Android GLES 1.1 to avoid GLES1-on-GLES2 VBO driver hangs
        procs.genBuffers    = nullptr;
        procs.bindBuffer    = nullptr;
        procs.bufferData    = nullptr;
        procs.deleteBuffers = nullptr;
        procs.supported = false;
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

void ObjModel::prewarmGpu() const {
    for (const auto& batch : batches_) {
        ensureBatchVBO(batch);
    }
}

void ObjModel::ensureBatchVBO(const ObjMaterialBatch& batch) const {
    if (batch.vboEpoch == g_glContextEpoch || batch.vertices.empty()) return;
    batch.vboEpoch = g_glContextEpoch;
    batch.vboId = 0;
    const auto& glp = getGLBufferProcs();
    if (!glp.supported) return;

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
        } else {
            glp.deleteBuffers(1, &id);
            batch.vboId = 0;
        }
    }
}

void ObjModel::loadMtlFile(const std::string& mtlPath, const std::string& objDir) {
    std::string mtlText;
    if (!fnn::readAssetText(mtlPath, mtlText)) return;
    std::istringstream in(mtlText);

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
            std::string fullPath = objDir + "/" + texRel;
            if (materials_[curMat].texture.loadFromFile(fullPath)) {
                materials_[curMat].texture.setSmooth(true);
                (void)materials_[curMat].texture.generateMipmap();
                materials_[curMat].hasTexture = true;
            }
        }
    }
}

bool ObjModel::loadFromFile(const std::string& path) {
    releaseVBOs();

    // Fast path: pre-baked binary mesh (.fnnm) for instant mobile loading
    if (path.size() > 4 && path.compare(path.size() - 4, 4, ".obj") == 0) {
        std::string binPath = path.substr(0, path.size() - 4) + ".fnnm";
        std::vector<char> bin;
        if (fnn::readAssetBytes(binPath, bin) && bin.size() >= 64 &&
            std::memcmp(bin.data(), "FNNM", 4) == 0) {
            size_t off = 4;
            auto readVal = [&](auto& v) -> bool {
                if (off + sizeof(v) > bin.size()) return false;
                std::memcpy(&v, bin.data() + off, sizeof(v));
                off += sizeof(v);
                return true;
            };
            auto readStr = [&](std::string& s) -> bool {
                std::uint32_t len = 0;
                if (!readVal(len) || off + len > bin.size()) return false;
                s.assign(bin.data() + off, len);
                off += len;
                return true;
            };

            std::uint32_t version = 0, matCount = 0, batchCount = 0;
            std::uint64_t triCnt64 = 0;
            std::uint8_t tposeL = 0, tposeR = 0;
            bool ok = readVal(version) && version == 1 &&
                      readVal(triCnt64) &&
                      readVal(height_) && readVal(standingWidth_) &&
                      readVal(legPivotY_) && readVal(armPivotY_) &&
                      readVal(armLPivotX_) && readVal(armLPivotY_) && readVal(armLPivotZ_) && readVal(armLSocketOffsetX_) &&
                      readVal(armRPivotX_) && readVal(armRPivotY_) && readVal(armRPivotZ_) && readVal(armRSocketOffsetX_) &&
                      readVal(tposeL) && readVal(tposeR) && readVal(headPivotY_) &&
                      readVal(matCount) && readVal(batchCount);
            if (ok) {
                armLTpose_ = (tposeL != 0);
                armRTpose_ = (tposeR != 0);
                triCount_ = static_cast<size_t>(triCnt64);
                materials_.clear();
                batches_.clear();
                for (std::uint32_t i = 0; i < matCount && ok; ++i) {
                    std::string mname, texPath;
                    std::uint8_t r = 200, g = 200, b = 200, hasTex = 0;
                    ok = readStr(mname) && readVal(r) && readVal(g) && readVal(b) && readVal(hasTex) && readStr(texPath);
                    if (!ok) break;
                    auto& m = materials_[mname];
                    m.diffuse = sf::Color(r, g, b);
                    if (hasTex && !texPath.empty()) {
                        if (m.texture.loadFromFile(texPath)) {
                            m.texture.setSmooth(true);
                            (void)m.texture.generateMipmap();
                            m.hasTexture = true;
                        }
                    }
                }
                batches_.reserve(batchCount);
                for (std::uint32_t i = 0; i < batchCount && ok; ++i) {
                    ObjMaterialBatch batch;
                    std::uint32_t vcnt = 0;
                    ok = readStr(batch.part) && readStr(batch.material) && readVal(vcnt);
                    if (!ok) break;
                    size_t bytesNeeded = static_cast<size_t>(vcnt) * sizeof(ObjVertex);
                    if (off + bytesNeeded > bin.size()) { ok = false; break; }
                    batch.vertices.resize(vcnt);
                    if (bytesNeeded > 0) {
                        std::memcpy(batch.vertices.data(), bin.data() + off, bytesNeeded);
                        off += bytesNeeded;
                    }
                    batches_.push_back(std::move(batch));
                }
                if (ok && triCount_ > 0) return true;
            }
        }
    }

    std::string objText;
    if (!fnn::readAssetText(path, objText)) return false;
    std::istringstream in(objText);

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
    float coreMinX = 1e9f, coreMaxX = -1e9f;

    std::unordered_map<std::string, size_t> batchMap;
    std::string currentPart = "torso";
    std::string currentMat = "body";

    auto getBatch = [&](const std::string& part, const std::string& mat) -> ObjMaterialBatch& {
        std::string key = part + "|" + mat;
        auto it = batchMap.find(key);
        if (it == batchMap.end()) {
            size_t idx = batches_.size();
            batches_.push_back({part, mat, {}, 0, 0});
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
            auto& batch = getBatch(currentPart, currentMat);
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
                batch.vertices.push_back({vp.x, vp.y, vp.z, uv.x, uv.y, n.x, n.y, n.z});

                if (currentPart == "head") {
                    minHeadY = std::min(minHeadY, vp.y);
                    maxHeadY = std::max(maxHeadY, vp.y);
                    coreMinX = std::min(coreMinX, vp.x);
                    coreMaxX = std::max(coreMaxX, vp.x);
                } else if (currentPart == "arm_l") {
                    maxArmY = std::max(maxArmY, vp.y);
                    armLMinX = std::min(armLMinX, vp.x);
                    armLMaxX = std::max(armLMaxX, vp.x);
                    armLMinY = std::min(armLMinY, vp.y);
                    armLMaxY = std::max(armLMaxY, vp.y);
                } else if (currentPart == "arm_r") {
                    maxArmY = std::max(maxArmY, vp.y);
                    armRMinX = std::min(armRMinX, vp.x);
                    armRMaxX = std::max(armRMaxX, vp.x);
                    armRMinY = std::min(armRMinY, vp.y);
                    armRMaxY = std::max(armRMaxY, vp.y);
                } else {
                    if (currentPart == "leg_l" || currentPart == "leg_r") {
                        maxLegY = std::max(maxLegY, vp.y);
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

    if (maxY > minY) {
        height_ = maxY - minY;
    }
    legPivotY_ = (maxLegY > 0.f) ? (maxLegY - height_ * 0.045f) : (height_ * 0.44f);
    armPivotY_ = (maxArmY > 0.f) ? (maxArmY - height_ * 0.055f) : (height_ * 0.72f);
    headPivotY_ = (maxHeadY > minHeadY) ? (minHeadY + height_ * 0.035f) : (height_ * 0.80f);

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
        for (const auto& b : batches_) {
            if (b.part != "arm_r") continue;
            for (const auto& v : b.vertices) {
                if (v.x >= armRMaxX - 0.14f && v.y >= armRMaxY - 0.18f) {
                    sumY += v.y;
                    sumZ += v.z;
                    ++cnt;
                }
            }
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

    return triCount_ > 0;
}

void ObjModel::render(const AnimatronicPalette& palette,
                      const sf::Texture* furTex,
                      const AnimPose& pose,
                      float scaleXZ,
                      float scaleY) const {
    const float noEmit[4] = {0.f, 0.f, 0.f, 1.f};
    const auto& glp = getGLBufferProcs();

    // Heavy mechanical robotic gait: weighty stride, body sway, and torso counter-twist
    float steppedCycle = std::floor(pose.walkCycle * 4.0f) / 4.0f * 0.25f + pose.walkCycle * 0.75f;
    float strideAmp = 23.f + pose.chaseBlend * 14.f;
    float legSwing = std::sin(steppedCycle) * strideAmp * pose.walkBlend;
    float armSwing = std::sin(steppedCycle) * (16.f + pose.chaseBlend * 13.f) * pose.walkBlend;
    float hipSwayRoll = std::sin(steppedCycle) * (2.4f + pose.chaseBlend * 1.8f) * pose.walkBlend;
    float hipTwistYaw = std::cos(steppedCycle) * (3.5f + pose.chaseBlend * 2.5f) * pose.walkBlend;
    float headTilt = std::sin(steppedCycle * 0.7f) * (3.0f + pose.chaseBlend * 4.5f) * pose.walkBlend + pose.headRollDeg;

    const bool fogWasEnabled = (glIsEnabled(GL_FOG) == GL_TRUE);
    const bool normalizeWasEnabled = (glIsEnabled(GL_NORMALIZE) == GL_TRUE);
    if (!normalizeWasEnabled) glEnable(GL_NORMALIZE);

    glPushMatrix();
    glScalef(scaleXZ, scaleY, scaleXZ);

    float totalYaw = pose.torsoYawDeg + hipTwistYaw;
    float totalPitch = pose.torsoPitchDeg + pose.chaseBlend * 7.5f;
    float totalRoll = pose.torsoRollDeg + hipSwayRoll;
    if (std::abs(totalYaw) > 0.05f) glRotatef(totalYaw, 0.f, 1.f, 0.f);
    if (std::abs(totalPitch) > 0.05f) glRotatef(totalPitch, 1.f, 0.f, 0.f);
    if (std::abs(totalRoll) > 0.05f) glRotatef(totalRoll, 0.f, 0.f, 1.f);

    glDisableClientState(GL_COLOR_ARRAY);
    glDisableClientState(GL_INDEX_ARRAY);
    glDisableClientState(GL_EDGE_FLAG_ARRAY);
    glEnableClientState(GL_VERTEX_ARRAY);
    glEnableClientState(GL_NORMAL_ARRAY);
    glEnableClientState(GL_TEXTURE_COORD_ARRAY);

    for (const auto& batch : batches_) {
        if (batch.vertices.empty()) continue;
        ensureBatchVBO(batch);

        glPushMatrix();

        if (batch.part == "leg_l") {
            glTranslatef(0.f, legPivotY_, 0.f);
            glRotatef(legSwing, 1.f, 0.f, 0.f);
            glTranslatef(0.f, -legPivotY_, 0.f);
        } else if (batch.part == "leg_r") {
            glTranslatef(0.f, legPivotY_, 0.f);
            glRotatef(-legSwing, 1.f, 0.f, 0.f);
            glTranslatef(0.f, -legPivotY_, 0.f);
        } else if (batch.part == "arm_l") {
            // Multi-axis shoulder/arm articulation (pitch + outward flare + pronation twist)
            float baseDropZ = armLTpose_ ? -74.f : 0.f;
            float splayWave = (std::sin(steppedCycle * 0.5f) * 3.5f + std::cos(steppedCycle) * 2.2f) * pose.walkBlend;
            float splayZ = baseDropZ - pose.armLSplayDeg + splayWave;
            float swingX = -armSwing + pose.armLPitchDeg - pose.chaseBlend * 48.f;
            float twistY = std::sin(steppedCycle) * (8.0f + pose.chaseBlend * 5.0f) * pose.walkBlend;
            glTranslatef(armLPivotX_ + armLSocketOffsetX_, armLPivotY_, armLPivotZ_);
            glRotatef(swingX, 1.f, 0.f, 0.f);
            glRotatef(twistY, 0.f, 1.f, 0.f);
            glRotatef(splayZ, 0.f, 0.f, 1.f);
            glTranslatef(-armLPivotX_, -armLPivotY_, -armLPivotZ_);
        } else if (batch.part == "arm_r") {
            float baseDropZ = armRTpose_ ? 74.f : 0.f;
            float splayWave = (std::sin(steppedCycle * 0.5f + 1.57f) * 3.5f + std::cos(steppedCycle) * 2.2f) * pose.walkBlend;
            float splayZ = baseDropZ + pose.armRSplayDeg - splayWave;
            float swingX = armSwing + pose.armRPitchDeg - pose.chaseBlend * 48.f;
            float twistY = -std::sin(steppedCycle) * (8.0f + pose.chaseBlend * 5.0f) * pose.walkBlend;
            glTranslatef(armRPivotX_ + armRSocketOffsetX_, armRPivotY_, armRPivotZ_);
            glRotatef(swingX, 1.f, 0.f, 0.f);
            glRotatef(twistY, 0.f, 1.f, 0.f);
            glRotatef(splayZ, 0.f, 0.f, 1.f);
            glTranslatef(-armRPivotX_, -armRPivotY_, -armRPivotZ_);
        } else if (batch.part == "head") {
            glTranslatef(0.f, headPivotY_, 0.f);
            glRotatef(pose.headYawDeg, 0.f, 1.f, 0.f);
            glRotatef(pose.headPitchDeg, 1.f, 0.f, 0.f);
            glRotatef(headTilt, 0.f, 0.f, 1.f);
            if (pose.jawOpenDeg > 0.1f) {
                glRotatef(std::sin(pose.jawOpenDeg * 0.25f) * 2.5f, 1.f, 0.f, 0.f);
            }
            glTranslatef(0.f, -headPivotY_, 0.f);
        }

        auto mtlIt = materials_.find(batch.material);
        if (mtlIt != materials_.end()) {
            if (mtlIt->second.hasTexture) {
                glEnable(GL_TEXTURE_2D);
                sf::Texture::bind(&mtlIt->second.texture);
                glColor3f(1.f, 1.f, 1.f);
            } else {
                glDisable(GL_TEXTURE_2D);
                const sf::Color& c = mtlIt->second.diffuse;
                glColor3f(c.r / 255.f, c.g / 255.f, c.b / 255.f);
            }
        } else {
            sf::Color c = palette.body;
            if (batch.material == "body" && furTex != nullptr) {
                glEnable(GL_TEXTURE_2D);
                sf::Texture::bind(furTex);
                glColor3f(1.f, 1.f, 1.f);
            } else {
                glDisable(GL_TEXTURE_2D);
                glColor3f(c.r / 255.f, c.g / 255.f, c.b / 255.f);
            }
        }

        if (fogWasEnabled) glEnable(GL_FOG);
        bool isRedEyeMat = (batch.material == "mat_eye" || batch.material == "mat_6" ||
                            (mtlIt != materials_.end() && !mtlIt->second.hasTexture &&
                             mtlIt->second.diffuse.r > 200 && mtlIt->second.diffuse.g < 45 &&
                             mtlIt->second.diffuse.b < 45));
        if (isRedEyeMat) {
            if (palette.eye.r > 100) {
                float eyeEmit[4] = {palette.eye.r / 255.f * 1.25f, palette.eye.g / 255.f * 0.18f, palette.eye.b / 255.f * 0.18f, 1.f};
                if (fogWasEnabled) glDisable(GL_FOG);
                glMaterialfv(GL_FRONT_AND_BACK, GL_EMISSION, eyeEmit);
                glColor3f(palette.eye.r / 255.f, palette.eye.g / 255.f, palette.eye.b / 255.f);
            } else {
                glMaterialfv(GL_FRONT_AND_BACK, GL_EMISSION, noEmit);
                glColor3f(palette.eye.r / 255.f, palette.eye.g / 255.f, palette.eye.b / 255.f);
            }
        } else {
            glMaterialfv(GL_FRONT_AND_BACK, GL_EMISSION, noEmit);
        }

        if (batch.vboId != 0 && glp.supported) {
            glp.bindBuffer(kGLArrayBuffer, static_cast<GLuint>(batch.vboId));
            glVertexPointer(3, GL_FLOAT, sizeof(ObjVertex), reinterpret_cast<const void*>(offsetof(ObjVertex, x)));
            glTexCoordPointer(2, GL_FLOAT, sizeof(ObjVertex), reinterpret_cast<const void*>(offsetof(ObjVertex, u)));
            glNormalPointer(GL_FLOAT, sizeof(ObjVertex), reinterpret_cast<const void*>(offsetof(ObjVertex, nx)));
            glDrawArrays(GL_TRIANGLES, 0, static_cast<GLsizei>(batch.vertices.size()));
            glp.bindBuffer(kGLArrayBuffer, 0);
        } else {
            const auto* ptr = batch.vertices.data();
            glVertexPointer(3, GL_FLOAT, sizeof(ObjVertex), &ptr->x);
            glTexCoordPointer(2, GL_FLOAT, sizeof(ObjVertex), &ptr->u);
            glNormalPointer(GL_FLOAT, sizeof(ObjVertex), &ptr->nx);
            glDrawArrays(GL_TRIANGLES, 0, static_cast<GLsizei>(batch.vertices.size()));
        }

        glPopMatrix();
    }

    if (glp.supported) glp.bindBuffer(kGLArrayBuffer, 0);
    glDisableClientState(GL_TEXTURE_COORD_ARRAY);
    glDisableClientState(GL_NORMAL_ARRAY);
    glDisableClientState(GL_VERTEX_ARRAY);
    glPopMatrix();

    if (!normalizeWasEnabled) glDisable(GL_NORMALIZE);
    if (fogWasEnabled) glEnable(GL_FOG);
    glMaterialfv(GL_FRONT_AND_BACK, GL_EMISSION, noEmit);
    glEnable(GL_TEXTURE_2D);
}

void ObjModel::renderProp(float uniformScale) const {
    const auto& glp = getGLBufferProcs();

    glPushMatrix();
    glScalef(uniformScale, uniformScale, uniformScale);

    glDisableClientState(GL_COLOR_ARRAY);
    glDisableClientState(GL_INDEX_ARRAY);
    glDisableClientState(GL_EDGE_FLAG_ARRAY);
    glEnableClientState(GL_VERTEX_ARRAY);
    glEnableClientState(GL_NORMAL_ARRAY);
    glEnableClientState(GL_TEXTURE_COORD_ARRAY);

    for (const auto& batch : batches_) {
        if (batch.vertices.empty()) continue;
        ensureBatchVBO(batch);

        auto mtlIt = materials_.find(batch.material);
        if (mtlIt != materials_.end() && mtlIt->second.hasTexture) {
            glEnable(GL_TEXTURE_2D);
            sf::Texture::bind(&mtlIt->second.texture);
            glColor3f(1.f, 1.f, 1.f);
        } else if (mtlIt != materials_.end()) {
            glDisable(GL_TEXTURE_2D);
            const sf::Color& c = mtlIt->second.diffuse;
            glColor3f(c.r / 255.f, c.g / 255.f, c.b / 255.f);
        } else {
            glDisable(GL_TEXTURE_2D);
            glColor3f(0.75f, 0.75f, 0.75f);
        }

        if (batch.vboId != 0 && glp.supported) {
            glp.bindBuffer(kGLArrayBuffer, static_cast<GLuint>(batch.vboId));
            glVertexPointer(3, GL_FLOAT, sizeof(ObjVertex), reinterpret_cast<const void*>(offsetof(ObjVertex, x)));
            glTexCoordPointer(2, GL_FLOAT, sizeof(ObjVertex), reinterpret_cast<const void*>(offsetof(ObjVertex, u)));
            glNormalPointer(GL_FLOAT, sizeof(ObjVertex), reinterpret_cast<const void*>(offsetof(ObjVertex, nx)));
            glDrawArrays(GL_TRIANGLES, 0, static_cast<GLsizei>(batch.vertices.size()));
            glp.bindBuffer(kGLArrayBuffer, 0);
        } else {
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
    glEnable(GL_TEXTURE_2D);
}

} // namespace fnn
