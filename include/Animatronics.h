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
    Stage4_FlickerWarning = 5,
    ActiveHunt = 6
};

enum class FoxyStage {
    Stage1_CurtainsClosed = 1,
    Stage2_SlightlyOpen = 2,
    Stage3_FullyOpen = 3,
    Stage4_AttackLeftDoor = 4,
    ReturningToCove = 5,
    SteppingOntoStage = 6
};

enum class ChicaState {
    InKitchen,
    RecoveryWindow,
    ReturningToKitchen,
    Hunting
};

enum class FreddyState {
    Dormant,
    Hunting
};

struct AIUpdateEvents {
    bool freddySpawned = false;
    bool freddyRewardedHour = false;
    bool foxyStunned = false;
    bool foxyEscaped = false;
    bool foxyBlockedAtDoor = false;
    bool chicaWokeUp = false;
    bool chicaRecovered = false;
    bool bonnieStageChanged = false;
    bool bonnieFlickerStarted = false;
    std::string killerName;
    int killerModelIndex = -1; // 0=Freddy, 1=Bonnie, 2=Chica, 3=Foxy
};

class AnimatronicManager {
public:
    static constexpr float kFoxyStunDuration = 5.0f;
    static constexpr float kChicaRecoveryDuration = 5.0f;
    static constexpr float kBonnieFlickerDuration = 3.0f;

    bool loadModelsAndTextures(const std::string& modelDir, const std::string& texDir);
    void reset(int night);
    bool tryShockBonnie(int night);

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
    FoxyStage getFoxyStage() const { return foxyStage_; }
    ChicaState getChicaState() const { return chicaState_; }
    float getChicaRecoveryTimer() const { return chicaRecoveryTimer_; }
    FreddyState getFreddyState() const { return freddyState_; }
    float getFreddyCycleTimer() const { return freddyCycleTimer_; }
    bool isFlashlightFlickering() const { return bonnieStage_ == BonnieStage::Stage4_FlickerWarning; }
    bool isFoxyStunned() const { return foxyStunTimer_ > 0.f; }
    float getFoxyStunTimer() const { return foxyStunTimer_; }

private:
    ObjModel freddyModel_, bonnieModel_, chicaModel_, foxyModel_;
    sf::Texture furFreddy_, furBonnie_, furChica_, furFoxy_;

    AnimatronicPalette palFreddy_{{86, 50, 28}, {145, 98, 62}, {22, 22, 26}, {255, 22, 22}};
    AnimatronicPalette palBonnie_{{62, 54, 122}, {108, 100, 165}, {170, 32, 38}, {255, 22, 22}};
    AnimatronicPalette palChica_{{168, 142, 34}, {205, 182, 85}, {225, 115, 25}, {255, 22, 22}};
    AnimatronicPalette palFoxy_{{132, 36, 32}, {175, 95, 80}, {140, 145, 155}, {255, 22, 22}};

    // 1. Freddy (Free-Roam + 90s Cycle)
    FreddyState freddyState_ = FreddyState::Dormant;
    sf::Vector2f freddyPos_{16.0f, 2.0f};
    sf::Vector2f freddyGoal_{16.0f, 9.2f};
    float freddyYaw_ = 0.f;
    float freddyWalkCycle_ = 0.f;
    float freddyPrevSin_ = 0.f;
    float freddyCycleTimer_ = 90.0f;
    float freddyFaceFlashTimer_ = 0.f;
    std::vector<sf::Vector2f> roamSpots_;

    // 2. Foxy (4-Stage + Left Door Attack + Return to Cove)
    FoxyStage foxyStage_ = FoxyStage::Stage1_CurtainsClosed;
    float foxyStageTimer_ = 24.f;
    sf::Vector2f foxyPos_{3.1f, 12.9f};
    float foxyYaw_ = 90.f;
    float foxyWalkCycle_ = 0.f;
    float foxyPrevSin_ = 0.f;
    float foxyY_ = 0.35f;
    float foxyStepT_ = 0.f;
    float foxyStunTimer_ = 0.f;
    bool foxyBlockedOnce_ = false;

    // 3. Chica (Kitchen Animations + 5s Recovery Window)
    sf::Vector2f chicaPos_{24.8f, 19.8f};
    sf::Vector2f chicaGoal_{25.0f, 19.5f};
    float chicaYaw_ = 0.f;
    float chicaWalkCycle_ = 0.f;
    float chicaPrevSin_ = 0.f;
    float chicaIdleTimer_ = 2.0f;
    float chicaLookYaw_ = 0.f;
    float chicaLookPitch_ = 0.f;
    bool chicaMovingInKitchen_ = false;
    float chicaRecoveryTimer_ = 0.f;
    ChicaState chicaState_ = ChicaState::InKitchen;
    std::vector<sf::Vector2f> kitchenSpots_;

    // 4. Withered Bonnie (Slower 4-Stage + Stage 4 Timeout + 3s Flicker Warning)
    sf::Vector2f bonniePos_{2.8f, 6.2f};
    float bonnieYaw_ = 85.f;
    float bonnieWalkCycle_ = 0.f;
    float bonniePrevSin_ = 0.f;
    float bonnieStageTimer_ = 32.f;
    float bonnieFlickerTimer_ = 0.f;
    BonnieStage bonnieStage_ = BonnieStage::Stage1_HeadDown;

    bool isLitByFlashlight(sf::Vector2f playerPos, float playerYawDeg, sf::Vector2f targetPos, const WorldMap& world, float maxDist = 13.5f) const;
    bool isFaceLitByFlashlight(sf::Vector2f playerPos, float playerYawDeg, float playerPitchDeg, float playerEyeY, sf::Vector2f targetPos, float targetFaceY, const WorldMap& world, float maxDist = 12.0f) const;
};

} // namespace fnn
