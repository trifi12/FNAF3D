#include "ObjModel.h"

#ifdef _WIN32
#include <windows.h>
#endif
#include <GL/gl.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <sstream>

namespace fnn {

namespace {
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

void ObjModel::loadMtlFile(const std::string& mtlPath, const std::string& objDir) {
    std::ifstream in(mtlPath);
    if (!in.is_open()) return;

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
                materials_[curMat].hasTexture = true;
            }
        }
    }
}

bool ObjModel::loadFromFile(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in.is_open()) return false;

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

    std::unordered_map<std::string, size_t> batchMap;
    std::string currentPart = "torso";
    std::string currentMat = "body";

    auto getBatch = [&](const std::string& part, const std::string& mat) -> ObjMaterialBatch& {
        std::string key = part + "|" + mat;
        auto it = batchMap.find(key);
        if (it == batchMap.end()) {
            size_t idx = batches_.size();
            batches_.push_back({part, mat, {}});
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
    return triCount_ > 0;
}

void ObjModel::render(const AnimatronicPalette& palette,
                      const sf::Texture* furTex,
                      float walkCycle,
                      bool isChasing,
                      float headPitchDeg,
                      float jawOpenDeg,
                      float headYawDeg,
                      float headRollDeg,
                      float armRightPitchDeg,
                      float uniformScale) const {
    const float noEmit[4] = {0.f, 0.f, 0.f, 1.f};

    // Rigid, heavy mechanical robotic gait quantization
    float steppedCycle = std::floor(walkCycle * 3.5f) / 3.5f * 0.35f + walkCycle * 0.65f;
    const float strideAmp = isChasing ? 32.f : 19.f;
    const float legSwing = std::sin(steppedCycle) * strideAmp;
    const float armSwing = std::sin(steppedCycle) * (isChasing ? 24.f : 13.f);
    const float headTilt = std::sin(steppedCycle * 0.7f) * (isChasing ? 9.f : 3.5f) + headRollDeg;

    const float legPivotY = height_ * 0.44f;
    const float armPivotY = height_ * 0.76f;
    const float headPivotY = height_ * 0.83f;

    const bool fogWasEnabled = (glIsEnabled(GL_FOG) == GL_TRUE);

    glPushMatrix();
    glScalef(uniformScale, uniformScale, uniformScale);
    if (isChasing) {
        glRotatef(8.f, 1.f, 0.f, 0.f);
    }

    glEnableClientState(GL_VERTEX_ARRAY);
    glEnableClientState(GL_NORMAL_ARRAY);
    glEnableClientState(GL_TEXTURE_COORD_ARRAY);

    for (const auto& batch : batches_) {
        if (batch.vertices.empty()) continue;
        glPushMatrix();

        if (batch.part == "leg_l") {
            glTranslatef(0.f, legPivotY, 0.f);
            glRotatef(legSwing, 1.f, 0.f, 0.f);
            glTranslatef(0.f, -legPivotY, 0.f);
        } else if (batch.part == "leg_r") {
            glTranslatef(0.f, legPivotY, 0.f);
            glRotatef(-legSwing, 1.f, 0.f, 0.f);
            glTranslatef(0.f, -legPivotY, 0.f);
        } else if (batch.part == "arm_l") {
            glTranslatef(0.f, armPivotY, 0.f);
            glRotatef(isChasing ? (-56.f - armSwing * 0.55f) : -armSwing, 1.f, 0.f, 0.f);
            glTranslatef(0.f, -armPivotY, 0.f);
        } else if (batch.part == "arm_r") {
            glTranslatef(0.f, armPivotY, 0.f);
            float rAngle = (std::abs(armRightPitchDeg) > 0.1f)
                               ? armRightPitchDeg
                               : (isChasing ? (-56.f + armSwing * 0.55f) : armSwing);
            glRotatef(rAngle, 1.f, 0.f, 0.f);
            glTranslatef(0.f, -armPivotY, 0.f);
        } else if (batch.part == "head") {
            glTranslatef(0.f, headPivotY, 0.f);
            glRotatef(headYawDeg, 0.f, 1.f, 0.f);
            glRotatef(headPitchDeg, 1.f, 0.f, 0.f);
            glRotatef(headTilt, 0.f, 0.f, 1.f);
            if (jawOpenDeg > 0.1f) {
                // Subtle mechanical jaw shudder
                glRotatef(std::sin(jawOpenDeg * 0.25f) * 2.5f, 1.f, 0.f, 0.f);
            }
            glTranslatef(0.f, -headPivotY, 0.f);
        }

        auto mtlIt = materials_.find(batch.material);
        bool useTex = false;
        if (mtlIt != materials_.end()) {
            if (mtlIt->second.hasTexture) {
                glEnable(GL_TEXTURE_2D);
                sf::Texture::bind(&mtlIt->second.texture);
                glColor3f(1.f, 1.f, 1.f);
                useTex = true;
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
                useTex = true;
            } else {
                glDisable(GL_TEXTURE_2D);
                glColor3f(c.r / 255.f, c.g / 255.f, c.b / 255.f);
            }
        }
        (void)useTex;

        if (fogWasEnabled) glEnable(GL_FOG);
        glMaterialfv(GL_FRONT_AND_BACK, GL_EMISSION, noEmit);

        const auto* ptr = batch.vertices.data();
        glVertexPointer(3, GL_FLOAT, sizeof(ObjVertex), &ptr->x);
        glTexCoordPointer(2, GL_FLOAT, sizeof(ObjVertex), &ptr->u);
        glNormalPointer(GL_FLOAT, sizeof(ObjVertex), &ptr->nx);
        glDrawArrays(GL_TRIANGLES, 0, static_cast<GLsizei>(batch.vertices.size()));

        glPopMatrix();
    }

    glDisableClientState(GL_TEXTURE_COORD_ARRAY);
    glDisableClientState(GL_NORMAL_ARRAY);
    glDisableClientState(GL_VERTEX_ARRAY);
    glPopMatrix();

    if (fogWasEnabled) glEnable(GL_FOG);
    glMaterialfv(GL_FRONT_AND_BACK, GL_EMISSION, noEmit);
    glEnable(GL_TEXTURE_2D);
}

void ObjModel::renderProp(float uniformScale) const {
    glPushMatrix();
    glScalef(uniformScale, uniformScale, uniformScale);

    glEnableClientState(GL_VERTEX_ARRAY);
    glEnableClientState(GL_NORMAL_ARRAY);
    glEnableClientState(GL_TEXTURE_COORD_ARRAY);

    for (const auto& batch : batches_) {
        if (batch.vertices.empty()) continue;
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

        const auto* ptr = batch.vertices.data();
        glVertexPointer(3, GL_FLOAT, sizeof(ObjVertex), &ptr->x);
        glTexCoordPointer(2, GL_FLOAT, sizeof(ObjVertex), &ptr->u);
        glNormalPointer(GL_FLOAT, sizeof(ObjVertex), &ptr->nx);
        glDrawArrays(GL_TRIANGLES, 0, static_cast<GLsizei>(batch.vertices.size()));
    }

    glDisableClientState(GL_TEXTURE_COORD_ARRAY);
    glDisableClientState(GL_NORMAL_ARRAY);
    glDisableClientState(GL_VERTEX_ARRAY);
    glPopMatrix();
    glEnable(GL_TEXTURE_2D);
}

} // namespace fnn
