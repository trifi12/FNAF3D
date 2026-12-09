#pragma once

#include <SFML/Graphics.hpp>
#include <string>
#include <unordered_map>
#include <vector>

namespace fnn {

struct ObjVertex {
    float x, y, z;
    float u, v;
    float nx, ny, nz;
};

struct ObjMaterialBatch {
    std::string part;
    std::string material;
    std::vector<ObjVertex> vertices;
    mutable unsigned int vboId = 0;
    mutable unsigned int vboEpoch = 0;
};

struct ObjMtlInfo {
    sf::Color diffuse{200, 200, 200};
    sf::Texture texture;
    bool hasTexture = false;
};

struct AnimatronicPalette {
    sf::Color body{86, 50, 28};
    sf::Color belly{145, 98, 62};
    sf::Color accent{30, 30, 35};
    sf::Color eye{255, 22, 22};
};

class ObjModel {
public:
    ~ObjModel();

    bool loadFromFile(const std::string& path);
    void render(const AnimatronicPalette& palette,
                const sf::Texture* furTex = nullptr,
                float walkCycle = 0.f,
                bool isChasing = false,
                float headPitchDeg = 0.f,
                float jawOpenDeg = 0.f,
                float headYawDeg = 0.f,
                float headRollDeg = 0.f,
                float armRightPitchDeg = 0.f,
                float uniformScale = 1.0f) const;
    void renderProp(float uniformScale = 1.0f) const;
    size_t getTriangleCount() const { return triCount_; }
    float getHeight() const { return height_; }

private:
    std::vector<ObjMaterialBatch> batches_;
    std::unordered_map<std::string, ObjMtlInfo> materials_;
    size_t triCount_ = 0;
    float height_ = 2.15f;
    float legPivotY_ = 0.95f;
    float armPivotY_ = 1.60f;
    float headPivotY_ = 1.75f;

    void loadMtlFile(const std::string& mtlPath, const std::string& objDir);
    void ensureBatchVBO(const ObjMaterialBatch& batch) const;
    static void bumpContextEpoch();
    void releaseVBOs();
};

} // namespace fnn
