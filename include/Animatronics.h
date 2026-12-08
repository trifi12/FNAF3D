#pragma once

#include "ObjModel.h"
#include <SFML/Graphics.hpp>
#include <random>
#include <string>
#include <vector>

namespace fnn {

class WorldMap;
class AudioManager;

enum class BonnieStage {
    Stage1_HeadDown = 1,
    Stage2_RedEyes = 2,
    Stage3_ApproachingDoor = 3,
    Stage4_ExtremeCloseUp = 4,
    ActiveHunt = 5
};

enum class ChicaState {
    Sleeping,
    Waking,
    Active
};

struct AIUpdateEvents {
    bool freddyRewardedHour = false;
    bool foxyStunned = false;
    bool chicaWokeUp = false;
    bool bonnieStageChanged = false;
    std::string killerName;
    int killerModelIndex = -1; // 0=Freddy, 1=Bonnie, 2=Chica, 3=Foxy
};

class AnimatronicManager {
public:
    bool loadModelsAndTextures(const std::string& modelDir, const std::string& texDir);
    void reset(int night);

    AIUpdateEvents update(float dt,
                          int night,
                          const WorldMap& world,
                          sf::Vector2f playerPos,
                          float playerYawDeg,
                          bool flashlightOn,
                          float& musicBoxLevel,
                          bool cameraOpen,
                          int currentCamIdx,
                          AudioManager& audio,
                          std::mt19937& rng);

    void renderAll3D() const;
    void renderKillerJumpscare(int idx, float shakeX, float shakeY) const;

    BonnieStage getBonnieStage() const { return bonnieStage_; }
    ChicaState getChicaState() const { return chicaState_; }
    sf::Vector2f getFreddyPos() const { return freddyPos_; }
    bool isFoxyStunned() const { return foxyStunTimer_ > 0.f; }
    float getFoxyStunTimer() const { return foxyStunTimer_; }

private:
    ObjModel freddyModel_, bonnieModel_, chicaModel_, foxyModel_;
    sf::Texture furFreddy_, furBonnie_, furChica_, furFoxy_;

    AnimatronicPalette palFreddy_{{86, 50, 28}, {145, 98, 62}, {22, 22, 26}, {255, 165, 45}};
    AnimatronicPalette palBonnie_{{62, 54, 122}, {108, 100, 165}, {170, 32, 38}, {255, 25, 25}};
    AnimatronicPalette palChica_{{168, 142, 34}, {205, 182, 85}, {225, 115, 25}, {255, 45, 45}};
    AnimatronicPalette palFoxy_{{132, 36, 32}, {175, 95, 80}, {140, 145, 155}, {255, 215, 55}};

    // 1. Freddy (One-Minute Hunt)
    sf::Vector2f freddyPos_{13.0f, 1.8f};
    float freddyYaw_ = 0.f;
    float freddyRelocateTimer_ = 60.f;
    float freddyFlashTimer_ = 0.f;
    std::vector<sf::Vector2f> freddySpots_;

    // 2. Foxy (5-Second Stun)
    sf::Vector2f foxyPos_{2.77f, 10.1f};
    float foxyYaw_ = 90.f;
    float foxyWalkCycle_ = 0.f;
    float foxyStunTimer_ = 0.f;
    float foxyStepTimer_ = 0.f;
    bool foxyChasing_ = false;
    std::vector<sf::Vector2f> foxyPatrol_;
    size_t foxyIdx_ = 0;

    // 3. Chica (Music Box in Kitchen)
    sf::Vector2f chicaPos_{19.3f, 15.2f};
    float chicaYaw_ = 180.f;
    float chicaWalkCycle_ = 0.f;
    float chicaStepTimer_ = 0.f;
    ChicaState chicaState_ = ChicaState::Sleeping;
    std::vector<sf::Vector2f> chicaPatrol_;
    size_t chicaIdx_ = 0;

    // 4. Withered Bonnie (4-Stage Progression in Backstage CAM 5)
    sf::Vector2f bonniePos_{2.78f, 4.2f};
    float bonnieYaw_ = 90.f;
    float bonnieWalkCycle_ = 0.f;
    float bonnieStepTimer_ = 0.f;
    float bonnieStageTimer_ = 18.f;
    BonnieStage bonnieStage_ = BonnieStage::Stage1_HeadDown;
    std::vector<sf::Vector2f> bonniePatrol_;
    size_t bonnieIdx_ = 0;

    bool isLitByFlashlight(sf::Vector2f playerPos, float playerYawDeg, sf::Vector2f targetPos, const WorldMap& world, float maxDist = 11.5f) const;
};

} // namespace fnn
