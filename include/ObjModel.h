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

struct AnimPose {
    float walkCycle = 0.f;
    float walkBlend = 0.f;    // 0 = idle breathing, 1 = full stride
    float chaseBlend = 0.f;   // 0 = normal upright, 1 = aggressive forward lean + raised arms
    float torsoYawDeg = 0.f;
    float torsoPitchDeg = 0.f;
    float torsoRollDeg = 0.f;
    float headPitchDeg = 0.f;
    float headYawDeg = 0.f;
    float headRollDeg = 0.f;
    float jawOpenDeg = 0.f;
    float armLPitchDeg = 0.f; // explicit pose offset (added to stride)
    float armRPitchDeg = 0.f;
    float armLSplayDeg = 0.f; // extra outward splay
    float armRSplayDeg = 0.f;
    float idlePhase = 0.f;    // subtle mechanical idle & breathing phase
    float turnBankDeg = 0.f;  // smooth turning body lean & head lead
    float twitchAmp = 0.f;    // small intentional mechanical twitch
    float eyeGlow = 1.0f;     // 0.0 = shut/unlit, 0.01..1.0 = progressive crimson glow inside eye sockets
    float idleScale = 1.0f;   // 0.0 = powered-down stillness, 1.0 = full idle life
};

class ObjModel {
public:
    ~ObjModel();

    bool loadFromFile(const std::string& path);
    void render(const AnimatronicPalette& palette,
                const sf::Texture* furTex,
                const AnimPose& pose,
                float scaleXZ = 1.0f,
                float scaleY = 1.0f) const;
    void renderProp(float uniformScale = 1.0f) const;
    size_t getTriangleCount() const { return triCount_; }
    float getHeight() const { return height_; }
    float getStandingWidth() const { return standingWidth_; }
    static void bumpContextEpoch();

private:
    std::vector<ObjMaterialBatch> batches_;
    std::unordered_map<std::string, ObjMtlInfo> materials_;
    size_t triCount_ = 0;
    float height_ = 2.15f;
    float standingWidth_ = 0.95f;
    float legPivotY_ = 0.95f;
    float armPivotY_ = 1.60f;
    float armLPivotX_ = 0.25f;
    float armLPivotY_ = 1.48f;
    float armLPivotZ_ = 0.f;
    float armLSocketOffsetX_ = 0.f;
    float armRPivotX_ = -0.25f;
    float armRPivotY_ = 1.48f;
    float armRPivotZ_ = 0.f;
    float armRSocketOffsetX_ = 0.f;
    bool armLTpose_ = false;
    bool armRTpose_ = false;
    float headPivotY_ = 1.75f;

    void loadMtlFile(const std::string& mtlPath, const std::string& objDir);
    void ensureBatchVBO(const ObjMaterialBatch& batch) const;
    void releaseVBOs();
};

} // namespace fnn
