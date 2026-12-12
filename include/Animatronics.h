#pragma once

#include "AIDirector.h"
#include "ObjModel.h"
#include <SFML/Graphics.hpp>
#include <algorithm>
#include <random>
#include <string>
#include <vector>

namespace fnn {

class WorldMap;
class AudioManager;

struct CustomDifficulty {
    int freddy = 10;
    int bonnie = 10;
    int chica = 10;
    int foxy = 10;
};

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
    Stage3_FullyOpen = 3, // Preparing Pose in Pirate Cove
    Stage4_FinalReady = 4, // Final Pose in Pirate Cove before sprint
    Stage4_AttackLeftDoor = 5,
    Stage4_OfficeSearch = 6,
    ReturningToCove = 7,
    SteppingOntoStage = 8
};

enum class ChicaState {
    InKitchen,
    WatchingPlayer,
    Roaming,
    Alerted,
    AggressivePursuit,
    RecoveryWindow,
    ReturningNotice,
    ReturningToKitchen,
    Hunting
};

enum class FreddyState {
    Inactive,
    Spawning,
    Roaming,
    Stalking,
    ApproachingLeft,
    ApproachingRight,
    Waiting,
    FailureWarning,
    Jumpscare,
    EncounterResolved
};

enum class FreddyTactic {
    LeftDoorApproach = 0,
    RightDoorApproach,
    RoamingHunt,
    Stalking,
    IndirectApproach,
    WaitingAmbush
};

enum class AttackZone {
    None = 0,
    LeftDoor,
    RightDoor,
    Office,
    PowerRoom
};

struct SharedAnimState {
    int id = 0; // 0=Freddy, 1=Bonnie, 2=Chica, 3=Foxy
    bool active = false;
    sf::Vector2f pos{0.f, 0.f};
    sf::Vector2f vel{0.f, 0.f};
    sf::Vector2f goal{0.f, 0.f};
    sf::Vector2f nextWp{0.f, 0.f};
    float speed = 0.f;
    float yawDeg = 0.f;
    std::string currentRoom;
    bool isMoving = false;
    bool isRunning = false;
    bool isPreparingAttack = false;
    bool isAttacking = false;
    AttackZone attackZone = AttackZone::None;
    float attackStartTime = 0.f;
    int priorityScore = 0;
};

struct AttackReservation {
    int holderIdx = -1;
    float acquiredAt = 0.f;
    float expiresAt = 0.f;
};

struct AIUpdateEvents {
    bool foxyRepelledCost25 = false;
    bool cupcakeWarning = false;
    std::string killerName;
    int killerModelIndex = -1; // 0=Freddy, 1=Bonnie, 2=Chica, 3=Foxy
};

class AnimatronicManager {
public:
    static constexpr float kFreddyDefenseWindow = 60.0f;
    static constexpr float kFreddyFailCountdown = 10.0f;
    static constexpr float kFreddyFaceFlashMaxDist = 5.2f;
    static constexpr float kFlashRepelDuration = 3.0f;
    static constexpr float kChicaAlertWindow = 2.0f;
    static constexpr float kChicaRecoveryDuration = 5.0f;
    static constexpr float kBonnieFlickerDuration = 3.0f;

    AnimatronicManager();
    ~AnimatronicManager();

    bool loadModelsAndTextures(const std::string& modelDir, const std::string& texDir);
    void reset(int night, const CustomDifficulty* customDiff = nullptr);
    bool tryShockBonnie(int night);
    bool triggerReverseMusicBox(AudioManager& audio);
    void setPowerOutage(bool out, int night);

    AIUpdateEvents update(float dt,
                          int night,
                          int currentHour,
                          const WorldMap& world,
                          sf::Vector2f playerPos,
                          float playerYawDeg,
                          float playerPitchDeg,
                          float playerEyeHeight,
                          bool flashlightOn,
                          bool playerCrouching,
                          float& musicBoxLevel,
                          bool cameraOpen,
                          int currentCamIdx,
                          AudioManager& audio,
                          std::mt19937& rng);

    bool resolvePlayerCollision(sf::Vector2f& playerPos,
                                float playerRadius,
                                const WorldMap& world,
                                std::string& outKillerName,
                                int& outKillerIdx) const;

    void renderAll3D() const;
    void renderKillerJumpscare(int idx, float progress, float shakeX, float shakeY) const;
    void renderCustomNightPortrait(int animIdx, float smoothLevel, float elapsed) const;

    BonnieStage getBonnieStage() const { return bonnieStage_; }
    FoxyStage getFoxyStage() const { return foxyStage_; }
    ChicaState getChicaState() const { return chicaState_; }
    FreddyState getFreddyState() const { return freddyState_; }
    bool isChicaReturning() const {
        return chicaState_ == ChicaState::ReturningNotice || chicaState_ == ChicaState::ReturningToKitchen;
    }
    bool isChicaInKitchen() const { return chicaState_ == ChicaState::InKitchen; }
    int getChicaCurrentCamIndex() const;
    bool isFreddyActive() const {
        return freddyState_ == FreddyState::Spawning ||
               freddyState_ == FreddyState::Roaming ||
               freddyState_ == FreddyState::Stalking ||
               freddyState_ == FreddyState::ApproachingLeft ||
               freddyState_ == FreddyState::ApproachingRight ||
               freddyState_ == FreddyState::Waiting ||
               freddyState_ == FreddyState::FailureWarning;
    }
    bool isFreddyFailureWarning() const { return freddyState_ == FreddyState::FailureWarning; }
    float getFreddyWarningProgress() const {
        if (freddyState_ != FreddyState::FailureWarning) return 0.f;
        return std::clamp((kFreddyFailCountdown - freddyFailCountdown_) / kFreddyFailCountdown, 0.f, 1.f);
    }
    bool isFlashlightFlickering() const {
        return bonnieStage_ == BonnieStage::Stage4_FlickerWarning ||
               chicaState_ == ChicaState::WatchingPlayer ||
               freddyState_ == FreddyState::FailureWarning;
    }
    bool isOfficeLightFlickering() const { return !powerOutage_ && cupcakeActive_; }
    bool isPowerOutage() const { return powerOutage_; }

    float getFreddyFlashProgress() const { return freddyFaceFlashTimer_ / kFlashRepelDuration; }
    bool isFreddyBeingFlashed() const {
        return freddyTwitching_ && isFreddyActive() && freddyState_ != FreddyState::FailureWarning;
    }
    float getFoxyFlashProgress() const { return foxyFlashTimer_ / kFlashRepelDuration; }
    float getChicaAlertTimer() const { return chicaAlertTimer_; }
    const AIDirector& getDirector() const { return director_; }
    AIDirector& getDirector() { return director_; }

private:
    ObjModel freddyModel_, bonnieModel_, chicaModel_, foxyModel_, cupcakeModel_;
    bool cupcakeModelLoaded_ = false;
    sf::Texture furFreddy_, furBonnie_, furChica_, furFoxy_;

    AnimatronicPalette palFreddy_{{86, 50, 28}, {145, 98, 62}, {22, 22, 26}, {255, 22, 22}};
    AnimatronicPalette palBonnie_{{62, 54, 122}, {108, 100, 165}, {170, 32, 38}, {255, 22, 22}};
    AnimatronicPalette palChica_{{168, 142, 34}, {205, 182, 85}, {225, 115, 25}, {255, 22, 22}};
    AnimatronicPalette palFoxy_{{132, 36, 32}, {175, 95, 80}, {140, 145, 155}, {255, 22, 22}};

    AIDirector director_;
    CustomDifficulty activeDiff_{};
    float prevYaw_[4] = {0.f, 85.f, 0.f, 90.f};
    float turnBank_[4] = {0.f, 0.f, 0.f, 0.f};
    float idleTwitch_[4] = {0.f, 0.f, 0.f, 0.f};
    float twitchCooldown_[4] = {6.f, 9.f, 7.5f, 11.f};
    bool powerOutage_ = false;
    float elapsedAi_ = 0.f;

    // Single-instance Foxy lifecycle guard
    bool foxyInstanceValid_ = false;
    void transitionFoxyStage(FoxyStage next);
    bool validateSingleFoxyInstance() const;

    // 1. Freddy (AM Encounter Rework + 6 Tactics + 60s Defense Window + 10s Internal Failure Warning)
    FreddyState freddyState_ = FreddyState::Inactive;
    FreddyTactic freddyTactic_ = FreddyTactic::RoamingHunt;
    sf::Vector2f freddyPos_{16.0f, 2.0f};
    sf::Vector2f freddyGoal_{16.0f, 9.2f};
    sf::Vector2f freddyFlankMidpoint_{16.0f, 14.0f};
    bool freddyFlankReached_ = false;
    float freddyYaw_ = 0.f;
    float freddyWalkCycle_ = 0.f;
    float freddyWalkBlend_ = 0.f;
    float freddyChaseBlend_ = 0.f;
    float freddyDefenseTimer_ = 0.f;
    float freddyFailCountdown_ = 0.f;
    float freddyTacticTimer_ = 0.f;
    float freddyWaitTimer_ = 0.f;
    float freddyResolvedCooldown_ = 0.f;
    int freddyLastTriggeredHour_ = -1;
    bool freddyPendingEncounter_ = false;
    bool freddyJumpscareTriggered_ = false;
    float freddyFaceFlashTimer_ = 0.f;
    bool freddyTwitching_ = false;
    sf::Vector2f lastFreddySpawn_{0.f, 0.f};
    float freddyStuckTimer_ = 0.f;
    float foxyStuckTimer_ = 0.f;
    float chicaStuckTimer_ = 0.f;
    float bonnieStuckTimer_ = 0.f;
    std::vector<sf::Vector2f> roamSpots_;
    float huntFlashReactTimer_[4] = {0.f, 0.f, 0.f, 0.f};
    sf::Vector2f huntPatrolGoal_[4] = {{16.f, 9.2f}, {9.8f, 10.5f}, {22.f, 10.5f}, {10.3f, 20.5f}};
    float crowdWaitTimer_[4] = {0.f, 0.f, 0.f, 0.f};
    int crowdDodgeDir_[4] = {1, -1, 1, -1};
    float unstickTeleportTimer_[4] = {0.f, 0.f, 0.f, 0.f};
    sf::Vector2f stuckWindowPos_[4] = {{0.f, 0.f}, {0.f, 0.f}, {0.f, 0.f}, {0.f, 0.f}};
    float stuckWindowTimer_[4] = {0.f, 0.f, 0.f, 0.f};
    SharedAnimState sharedStates_[4];
    AttackReservation attackReservations_[5]; // indexed by AttackZone (0..4)

    // 2. Foxy (Single Persistent Instance: 4-Stage + Running + Office Search + Return)
    FoxyStage foxyStage_ = FoxyStage::Stage1_CurtainsClosed;
    float foxyStageTimer_ = 28.f;
    sf::Vector2f foxyPos_{3.1f, 12.9f};
    sf::Vector2f foxyGoal_{11.0f, 28.3f};
    float foxyYaw_ = 90.f;
    float foxyWalkCycle_ = 0.f;
    float foxyWalkBlend_ = 0.f;
    float foxyChaseBlend_ = 0.f;
    float foxyJawOpen_ = 0.f;
    float foxyArmLPitch_ = -6.f;
    float foxyArmRPitch_ = -6.f;
    float foxyTorsoPitch_ = 8.f;
    float foxyHeadPitch_ = -22.f;
    float foxyHeadYaw_ = -14.f;
    float foxyHeadRoll_ = 0.f;
    float foxyY_ = 0.35f;
    float foxyStepT_ = 0.f;
    float foxyFlashTimer_ = 0.f;
    bool foxyBlockedOnce_ = false;

    // 3. Chica (Free-Roam + Alert 2s + Pursuit + Reverse Music Box Return + Right Door Cupcake)
    sf::Vector2f chicaPos_{24.8f, 19.8f};
    sf::Vector2f chicaGoal_{25.0f, 19.5f};
    float chicaYaw_ = 0.f;
    float chicaWalkCycle_ = 0.f;
    float chicaWalkBlend_ = 0.f;
    float chicaChaseBlend_ = 0.f;
    float chicaArmRaise_ = -8.f;
    float chicaIdleTimer_ = 2.0f;
    float chicaRoamTimer_ = 14.0f;
    float chicaAlertTimer_ = 0.f;
    float chicaWatchTimer_ = 0.f;
    float chicaNoticeTimer_ = 0.f;
    float chicaLookYaw_ = 0.f;
    float chicaLookPitch_ = 0.f;
    bool chicaMovingInKitchen_ = false;
    float chicaRecoveryTimer_ = 0.f;
    float chicaActiveBlend_ = 0.f; // 0.0 = shutdown in Kitchen corner, 1.0 = fully active
    ChicaState chicaState_ = ChicaState::InKitchen;
    std::vector<sf::Vector2f> kitchenSpots_;

    // Cupcake sequence when Right Door blocks Chica
    bool cupcakeActive_ = false;
    bool cupcakeTriggered_ = false;
    bool cupcakeEnteredOffice_ = false;
    float cupcakeTimer_ = 0.f;
    float cupcakeCooldown_ = 0.f;
    float cupcakeYaw_ = 0.f;
    sf::Vector2f cupcakePos_{16.0f, 10.2f};

    // 4. Withered Bonnie (4-Stage Backstage + Power Outage ActiveHunt)
    sf::Vector2f bonniePos_{2.8f, 6.2f};
    sf::Vector2f bonnieGoal_{15.0f, 28.2f};
    float bonnieYaw_ = 85.f;
    float bonnieWalkCycle_ = 0.f;
    float bonnieWalkBlend_ = 0.f;
    float bonnieChaseBlend_ = 0.f;
    float bonnieHeadPitch_ = -24.f;
    float bonnieArmRPitch_ = -6.f;
    float bonnieStageTimer_ = 32.f;
    float bonnieFlickerTimer_ = 0.f;
    BonnieStage bonnieStage_ = BonnieStage::Stage1_HeadDown;

    bool isLitByFlashlight(sf::Vector2f playerPos, float playerYawDeg, sf::Vector2f targetPos, const WorldMap& world, float maxDist = 13.5f) const;
    bool isFaceLitByFlashlight(sf::Vector2f playerPos, float playerYawDeg, float playerPitchDeg, float playerEyeY, sf::Vector2f targetPos, float targetFaceY, const WorldMap& world, float maxDist = 12.0f) const;
    void syncSharedStates(const WorldMap& world);
    void releaseAttackReservations(int selfIdx);
    bool acquireAttackReservation(int selfIdx, AttackZone zone, float durationSec);
    int computeAttackPriority(int selfIdx, AttackZone zone) const;
    sf::Vector2f pickValidFreddySpawnChecked(const WorldMap& world, sf::Vector2f playerPos, sf::Vector2f lastSpawn, std::mt19937& rng) const;
    bool recoverIfStuck(int selfIdx, sf::Vector2f& pos, sf::Vector2f& goal, bool wantsMove, float dt, const WorldMap& world, std::mt19937& rng);
    void separateAnimatronics(const WorldMap& world);
    sf::Vector2f pickDispersedSpot(int selfIdx, sf::Vector2f curPos, const WorldMap& world, std::mt19937& rng, float minSelfDist) const;
    bool moveWithCrowdAvoidance(int selfIdx,
                                sf::Vector2f& pos,
                                float& yaw,
                                sf::Vector2f nextWp,
                                float speed,
                                float dt,
                                const WorldMap& world,
                                std::mt19937& rng,
                                bool allowRepickGoal,
                                sf::Vector2f* outGoal,
                                bool isMandatoryGoal);
};

} // namespace fnn
