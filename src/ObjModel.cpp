#include "ObjModel.h"

#ifdef _WIN32
#include <windows.h>
#endif
#include <GL/gl.h>

#include <algorithm>
#include <cmath>
#include <fstream>
#include <sstream>
#include <unordered_map>

namespace fnn {

bool ObjModel::loadFromFile(const std::string& path) {
    std::ifstream in(path);
    if (!in.is_open()) return false;

    std::vector<sf::Vector3f> pos;
    std::vector<sf::Vector2f> uvs;
    std::vector<sf::Vector3f> norms;

    batches_.clear();
    triCount_ = 0;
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
        std::istringstream iss(line);
        std::string tag;
        iss >> tag;
        if (tag == "v") {
            float x, y, z;
            iss >> x >> y >> z;
            pos.push_back({x, y, z});
        } else if (tag == "vt") {
            float u, v;
            iss >> u >> v;
            uvs.push_back({u, v});
        } else if (tag == "vn") {
            float nx, ny, nz;
            iss >> nx >> ny >> nz;
            norms.push_back({nx, ny, nz});
        } else if (tag == "g") {
            iss >> currentPart;
        } else if (tag == "usemtl") {
            iss >> currentMat;
        } else if (tag == "f") {
            auto& batch = getBatch(currentPart, currentMat);
            for (int k = 0; k < 3; ++k) {
                std::string tok;
                iss >> tok;
                int vi = 1, ti = 1, ni = 1;
                std::replace(tok.begin(), tok.end(), '/', ' ');
                std::istringstream tss(tok);
                tss >> vi >> ti >> ni;
                sf::Vector3f p = (vi > 0 && static_cast<size_t>(vi) <= pos.size()) ? pos[vi - 1] : sf::Vector3f{};
                sf::Vector2f uv = (ti > 0 && static_cast<size_t>(ti) <= uvs.size()) ? uvs[ti - 1] : sf::Vector2f{};
                sf::Vector3f n = (ni > 0 && static_cast<size_t>(ni) <= norms.size()) ? norms[ni - 1] : sf::Vector3f{0.f, 1.f, 0.f};
                batch.vertices.push_back({p.x, p.y, p.z, uv.x, uv.y, n.x, n.y, n.z});
            }
            ++triCount_;
        }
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
                      float armRightPitchDeg) const {
    const float noEmit[4] = {0.f, 0.f, 0.f, 1.f};
    const float strideAmp = isChasing ? 36.f : 22.f;
    const float legSwing = std::sin(walkCycle) * strideAmp;
    const float armSwing = std::sin(walkCycle) * (isChasing ? 28.f : 16.f);
    const float headTilt = std::sin(walkCycle * 0.6f) * (isChasing ? 11.f : 4.f) + headRollDeg;

    const bool fogWasEnabled = (glIsEnabled(GL_FOG) == GL_TRUE);

    glPushMatrix();
    // Uniform 1.24x scale -> towering 3.10m - 3.35m massive animatronics!
    glScalef(1.24f, 1.24f, 1.24f);
    if (isChasing) {
        glRotatef(11.f, 1.f, 0.f, 0.f);
    }

    for (const auto& batch : batches_) {
        glPushMatrix();

        if (batch.part == "leg_l") {
            glTranslatef(0.f, 0.92f, 0.f);
            glRotatef(legSwing, 1.f, 0.f, 0.f);
            glTranslatef(0.f, -0.92f, 0.f);
        } else if (batch.part == "leg_r") {
            glTranslatef(0.f, 0.92f, 0.f);
            glRotatef(-legSwing, 1.f, 0.f, 0.f);
            glTranslatef(0.f, -0.92f, 0.f);
        } else if (batch.part == "arm_l") {
            glTranslatef(0.f, 1.68f, 0.f);
            glRotatef(isChasing ? (-68.f - armSwing * 0.6f) : -armSwing, 1.f, 0.f, 0.f);
            glTranslatef(0.f, -1.68f, 0.f);
        } else if (batch.part == "arm_r") {
            glTranslatef(0.f, 1.68f, 0.f);
            float rAngle = (std::abs(armRightPitchDeg) > 0.1f)
                               ? armRightPitchDeg
                               : (isChasing ? (-68.f + armSwing * 0.6f) : armSwing);
            glRotatef(rAngle, 1.f, 0.f, 0.f);
            glTranslatef(0.f, -1.68f, 0.f);
        } else if (batch.part == "head") {
            glTranslatef(0.f, 1.82f, 0.f);
            glRotatef(headYawDeg, 0.f, 1.f, 0.f);
            glRotatef(headPitchDeg, 1.f, 0.f, 0.f);
            glRotatef(headTilt, 0.f, 0.f, 1.f);
            if (batch.material == "teeth" && jawOpenDeg > 0.1f) {
                glTranslatef(0.f, 0.10f, 0.05f);
                glRotatef(jawOpenDeg, 1.f, 0.f, 0.f);
                glTranslatef(0.f, -0.10f, -0.05f);
            }
            glTranslatef(0.f, -1.82f, 0.f);
        }

        bool useTex = false;
        sf::Color c = palette.body;
        bool emissive = false;

        if (batch.material == "body") {
            c = palette.body;
            useTex = (furTex != nullptr);
        } else if (batch.material == "belly") {
            c = palette.belly;
        } else if (batch.material == "metal") {
            c = sf::Color(115, 122, 132);
        } else if (batch.material == "accent") {
            c = palette.accent;
        } else if (batch.material == "teeth") {
            c = sf::Color(235, 228, 212);
        } else if (batch.material == "dark") {
            c = sf::Color(14, 14, 18);
        } else if (batch.material == "eye") {
            c = sf::Color(255, 22, 22);
            emissive = true;
        }

        if (useTex) {
            glEnable(GL_TEXTURE_2D);
            sf::Texture::bind(furTex);
            glColor3f(1.f, 1.f, 1.f);
        } else {
            glDisable(GL_TEXTURE_2D);
            glColor3f(c.r / 255.f, c.g / 255.f, c.b / 255.f);
        }

        if (emissive) {
            if (fogWasEnabled) glDisable(GL_FOG);
            float emit[4] = {1.0f, 0.06f, 0.06f, 1.f};
            glMaterialfv(GL_FRONT_AND_BACK, GL_EMISSION, emit);
        } else {
            if (fogWasEnabled) glEnable(GL_FOG);
            glMaterialfv(GL_FRONT_AND_BACK, GL_EMISSION, noEmit);
        }

        glBegin(GL_TRIANGLES);
        for (const auto& v : batch.vertices) {
            glNormal3f(v.nx, v.ny, v.nz);
            if (useTex) glTexCoord2f(v.u, v.v);
            glVertex3f(v.x, v.y, v.z);
        }
        glEnd();

        glPopMatrix();
    }
    glPopMatrix();

    if (fogWasEnabled) glEnable(GL_FOG);
    glMaterialfv(GL_FRONT_AND_BACK, GL_EMISSION, noEmit);
    glEnable(GL_TEXTURE_2D);
}

} // namespace fnn
