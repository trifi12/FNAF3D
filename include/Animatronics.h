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

enum class FreddyState {
    Dormant,
    Hunting
};

struct AIUpdateEvents {
    bool freddySpawned = false;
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
                          float playerPitchDeg,
                          float playerEyeHeight,
                          bool flashlightOn,
                          float& musicBoxLevel,
                          bool cameraOpen,
                          int currentCamIdx,
                          AudioManager& audio,
                          std::mt19937& rng);

    void renderAll3D() const;
    void renderKillerJumpscare(int idx, float progress, float shakeX, float shakeY) const;

    BonnieStage getBonnieStage() const { return bonnieStage_; }
    ChicaState getChicaState() const { return chicaState_; }
    FreddyState getFreddyState() const { return freddyState_; }
    float getFreddyCycleTimer() const { return freddyCycleTimer_; }
    sf::Vector2f getFreddyPos() const { return freddyPos_; }
    bool isFoxyStunned() const { return foxyStunTimer_ > 0.f; }
    float getFoxyStunTimer() const { return foxyStunTimer_; }

private:
    ObjModel freddyModel_, bonnieModel_, chicaModel_, foxyModel_;
    sf::Texture furFreddy_, furBonnie_, furChica_, furFoxy_;

    // All animatronics feature glowing crimson-red eyes
    AnimatronicPalette palFreddy_{{86, 50, 28}, {145, 98, 62}, {22, 22, 26}, {255, 22, 22}};
    AnimatronicPalette palBonnie_{{62, 54, 122}, {108, 100, 165}, {170, 32, 38}, {255, 22, 22}};
    AnimatronicPalette palChica_{{168, 142, 34}, {205, 182, 85}, {225, 115, 25}, {255, 22, 22}};
    AnimatronicPalette palFoxy_{{132, 36, 32}, {175, 95, 80}, {140, 145, 155}, {255, 22, 22}};

    // 1. Freddy Fazbear (Synchronized 90-Second Cycle)
    FreddyState freddyState_ = FreddyState::Dormant;
    sf::Vector2f freddyPos_{13.0f, 1.8f};
    float freddyYaw_ = 0.f;
    float freddyWalkCycle_ = 0.f;
    float freddyPrevSin_ = 0.f;
    float freddyCycleTimer_ = 90.0f;
    float freddyFaceFlashTimer_ = 0.f;
    std::vector<sf::Vector2f> freddySpots_;
    std::vector<sf::Vector2f> freddyPatrol_;
    size_t freddyIdx_ = 0;

    // 2. Nightmare Foxy (5-Second Stun)
    sf::Vector2f foxyPos_{2.85f, 10.1f};
    float foxyYaw_ = 90.f;
    float foxyWalkCycle_ = 0.f;
    float foxyPrevSin_ = 0.f;
    float foxyStunTimer_ = 0.f;
    bool foxyChasing_ = false;
    std::vector<sf::Vector2f> foxyPatrol_;
    size_t foxyIdx_ = 0;

    // 3. Nightmare Chica (Music Box in Kitchen)
    sf::Vector2f chicaPos_{19.3f, 14.9f};
    float chicaYaw_ = 180.f;
    float chicaWalkCycle_ = 0.f;
    float chicaPrevSin_ = 0.f;
    ChicaState chicaState_ = ChicaState::Sleeping;
    std::vector<sf::Vector2f> chicaPatrol_;
    size_t chicaIdx_ = 0;

    // 4. Withered Bonnie (4-Stage Progression in Backstage CAM 5)
    sf::Vector2f bonniePos_{2.78f, 4.55f};
    float bonnieYaw_ = 82.f;
    float bonnieWalkCycle_ = 0.f;
    float bonniePrevSin_ = 0.f;
    float bonnieStageTimer_ = 18.f;
    BonnieStage bonnieStage_ = BonnieStage::Stage1_HeadDown;
    std::vector<sf::Vector2f> bonniePatrol_;
    size_t bonnieIdx_ = 0;

    bool isLitByFlashlight(sf::Vector2f playerPos, float playerYawDeg, sf::Vector2f targetPos, const WorldMap& world, float maxDist = 11.5f) const;
    bool isFaceLitByFlashlight(sf::Vector2f playerPos, float playerYawDeg, float playerPitchDeg, float playerEyeY, sf::Vector2f targetPos, float targetFaceY, const WorldMap& world, float maxDist = 10.0f) const;
};

} // namespace fnn
