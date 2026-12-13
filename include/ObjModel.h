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
    mutable size_t vboVertexCount = 0;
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
    float armLElbowDeg = 0.f; // anatomical forward elbow flexion (deg >= 0)
    float armRElbowDeg = 0.f;
    float armLTwistDeg = 0.f; // shoulder/forearm pronation twist
    float armRTwistDeg = 0.f;
    float legLPitchDeg = 0.f; // explicit hip pitch offset (e.g., lunge stance)
    float legRPitchDeg = 0.f;
    float legLKneeDeg = 0.f;  // anatomical backward knee flexion (deg >= 0)
    float legRKneeDeg = 0.f;
    float shoulderLiftDeg = 0.f; // subtle shoulder elevation for tense/hostile states
    float idlePhase = 0.f;    // subtle mechanical idle & breathing phase
    float turnBankDeg = 0.f;  // smooth turning body lean & head lead
    float twitchAmp = 0.f;    // small intentional mechanical twitch
    float eyeGlow = 1.0f;     // 0.0 = shut/unlit, 0.01..1.0 = progressive crimson glow inside eye sockets
    float idleScale = 1.0f;   // 0.0 = powered-down stillness, 1.0 = full idle life
    bool hideHead = false;    // True in First-Person player view (hides Hu Tao head/hair; full body on CCTV/Mirror)
    bool hideRightArm = false;// True in First-Person world body pass when camera-space FP gripping arm is rendered
    float crouchDropY = 0.f;  // Anatomical pelvis/hip vertical drop in meters during crouch (feet stay planted at y=0)
    // Secondary motion / damped spring cloth & twin-tail physics (Part 2.2)
    float clothSwingPitchDeg = 0.f; // Front/back inertia tilt of skirt & coat tails
    float clothSwingRollDeg  = 0.f; // Left/right sway from turning & strafing
    float clothFlareScale    = 1.f; // Outward flare during sprint/crouch (prevents leg clipping)
    float clothWaveAmp       = 0.f; // Smooth fabric hem ripple amplitude (settles to 0 at rest)
    float clothTimeSec       = 0.f; // Fabric ripple phase
    float hairSwingPitchDeg  = 0.f; // Back twin-tails secondary motion pitch
    float hairSwingRollDeg   = 0.f; // Back twin-tails secondary motion roll
};

class ObjModel {
public:
    ~ObjModel();

    bool loadFromFile(const std::string& path);
    void render(const AnimatronicPalette& palette,
                const sf::Texture* furTex,
                const AnimPose& pose,
                float scaleXZ = 1.0f,
                float scaleY = 1.0f,
                const ObjModel* rightHandProp = nullptr,
                float rightHandPropScale = 0.90f,
                float rightHandPropPitchDeg = 0.f,
                float rightHandPropYawDeg = 0.f) const;
    void renderProp(float uniformScale = 1.0f) const;
    void renderProp(float scaleX, float scaleY, float scaleZ, bool alphaBlend = false) const;
    void renderClothProp(float scaleX, float scaleY, float scaleZ, float timeSec, float phaseOffset) const;
    void renderFirstPersonRightArm(const ObjModel* flashlightProp,
                                   float flScale,
                                   float walkBob,
                                   float walkBlend,
                                   float swayYaw,
                                   float swayPitch,
                                   float raiseBlend,
                                   float crouchBlend,
                                   float tremorX = 0.f,
                                   float tremorY = 0.f,
                                   float camPitchDeg = 0.f,
                                   float sprintBlend = 0.f,
                                   float elapsedSec = 0.f) const;
    void applyAnisotropy(float maxAniso) const;
    size_t getTriangleCount() const { return triCount_; }
    float getHeight() const { return height_; }
    float getStandingWidth() const { return standingWidth_; }
    float getLegPivotY() const { return legPivotY_; }
    sf::Vector3f getArmRPivot() const { return {armRPivotX_, armRPivotY_, armRPivotZ_}; }
    sf::Vector3f getArmLPivot() const { return {armLPivotX_, armLPivotY_, armLPivotZ_}; }
    static void bumpContextEpoch();
    static void bindWhiteTexture();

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
    bool hasForearmL_ = false;
    float elbowLPivotX_ = 0.f;
    float elbowLPivotY_ = 0.f;
    float elbowLPivotZ_ = 0.f;
    bool hasForearmR_ = false;
    float elbowRPivotX_ = 0.f;
    float elbowRPivotY_ = 0.f;
    float elbowRPivotZ_ = 0.f;
    bool hasShinL_ = false;
    float kneeLPivotX_ = 0.f;
    float kneeLPivotY_ = 0.f;
    float kneeLPivotZ_ = 0.f;
    bool hasShinR_ = false;
    float kneeRPivotX_ = 0.f;
    float kneeRPivotY_ = 0.f;
    float kneeRPivotZ_ = 0.f;
    float headPivotY_ = 1.75f;
    float clothPivotY_ = 1.26f;
    float clothMinY_ = 0.78f;
    float hairPivotY_ = 1.78f;
    sf::Vector3f handRPos_{-0.30f, 0.90f, 0.08f};

    void loadMtlFile(const std::string& mtlPath, const std::string& objDir);
    void ensureBatchVBO(const ObjMaterialBatch& batch) const;
    void releaseVBOs();
};

} // namespace fnn
