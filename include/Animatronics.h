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
    IdleOnStage,
    StageCountdown,
    MovementOpportunity,
    DescendingStage,
    SelectingBehavior,
    FreeRoam,
    RightDoorAttack,
    RightDoorWarning,
    RightDoorDefended,
    RightDoorFailed,
    SupportTargetSelection,
    TeleportingToSupport,
    SupportLaugh,
    SupportActivation,
    ReturningToMainRoom,
    Cooldown,
    Jumpscare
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
    bool doorSlamShake = false;
    std::string killerName;
    int killerModelIndex = -1; // 0=Freddy, 1=Bonnie, 2=Chica, 3=Foxy
};

struct ThreatProximityInfo {
    float intensity = 0.f;   // 0..1 smooth proximity + danger intensity
    int closestAnimIdx = -1; // 0=Freddy, 1=Bonnie, 2=Chica, 3=Foxy
    float minDist = 999.f;
};

class AnimatronicManager {
public:
    static constexpr float kFreddyStageCountdownMaxSec = 60.0f;
    static constexpr float kFreddyStageCountdownMinSec = 15.0f;
    static constexpr float kFreddyMainRoomCooldownSec = 4.0f;
    static constexpr float kFreddyOtherCamSlowRate = 0.45f;
    static constexpr float kFreddyMaxFullStallSec = 15.0f;
    static constexpr float kFreddyFatigueStallRate = 0.18f;
    static constexpr float kFreddyMoveAttemptInterval = 5.0f;
    static constexpr float kFreddyFlashlightGraceSec = 3.0f;
    static constexpr float kFlashRepelDuration = 3.0f;
    static constexpr float kChicaAlertWindow = 2.0f;
    static constexpr float kChicaRecoveryDuration = 5.0f;
    static constexpr float kBonnieFlickerDuration = 3.0f;

    static float computeFreddyStageCountdown(int aiLevel) {
        int lvl = std::clamp(aiLevel, 0, 20);
        if (lvl <= 1) return 60.0f;
        if (lvl <= 10) {
            return 60.0f - static_cast<float>(lvl - 1) * (26.0f / 9.0f); // AI 1 -> 60s, AI 10 -> 34s
        }
        return 34.0f - static_cast<float>(lvl - 10) * (19.0f / 10.0f); // AI 10 -> 34s, AI 20 -> 15s
    }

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
                          sf::Vector3f activeCamPos,
                          bool reactiveIdleEnabled,
                          AudioManager& audio,
                          std::mt19937& rng);

    ThreatProximityInfo evaluateProximityThreat(sf::Vector2f point, float maxRange, bool includeStageOne = true) const;

    bool resolvePlayerCollision(sf::Vector2f& playerPos,
                                float playerRadius,
                                const WorldMap& world,
                                int currentHour,
                                std::string& outKillerName,
                                int& outKillerIdx) const;

    void renderAll3D(const sf::Vector3f* cullCamPos = nullptr, float cullCamYawDeg = 0.f, float maxDist = 999.f) const;
    void renderContactShadows(sf::Vector3f lightOrigin, bool lightOn, bool directional) const;
    void renderKillerJumpscare(int idx, float progress, float shakeX, float shakeY) const;
    void renderCustomNightPortrait(int animIdx, float smoothLevel, float elapsed) const;
    void renderExtrasShowcase(int animIdx, float yawDeg, int poseMode, float elapsed) const;
    void renderMenuLurker(int animIdx, float elapsed, float eyeGlow) const;
    void renderGlitchAnimatronic(int animIdx, sf::Vector3f pos, float yawDeg, float elapsed, float walkCycle, float glitchAmp) const;
    void renderCustomPose(int animIdx, sf::Vector3f pos, float yawDeg, const AnimPose& pose) const;
    void applyAnisotropy(float maxAniso) const;
    int getCamOccupancyMask(int camIdx) const;

    BonnieStage getBonnieStage() const { return bonnieStage_; }
    FoxyStage getFoxyStage() const { return foxyStage_; }
    ChicaState getChicaState() const { return chicaState_; }
    FreddyState getFreddyState() const { return freddyState_; }
    bool isChicaReturning() const {
        return chicaState_ == ChicaState::ReturningNotice || chicaState_ == ChicaState::ReturningToKitchen;
    }
    bool isChicaInKitchen() const { return chicaState_ == ChicaState::InKitchen; }
    int getChicaCurrentCamIndex() const;
    bool isFreddyOnStage() const {
        return !freddyOffStage_ &&
               (freddyState_ == FreddyState::Inactive ||
                freddyState_ == FreddyState::IdleOnStage ||
                freddyState_ == FreddyState::StageCountdown ||
                freddyState_ == FreddyState::MovementOpportunity);
    }
    bool isFreddyOffStage() const { return freddyOffStage_; }
    bool isFreddyActive() const {
        return freddyOffStage_ ||
               freddyState_ == FreddyState::DescendingStage ||
               freddyState_ == FreddyState::SelectingBehavior ||
               freddyState_ == FreddyState::FreeRoam ||
               freddyState_ == FreddyState::RightDoorAttack ||
               freddyState_ == FreddyState::RightDoorWarning ||
               freddyState_ == FreddyState::RightDoorDefended ||
               freddyState_ == FreddyState::RightDoorFailed ||
               freddyState_ == FreddyState::SupportTargetSelection ||
               freddyState_ == FreddyState::TeleportingToSupport ||
               freddyState_ == FreddyState::SupportLaugh ||
               freddyState_ == FreddyState::SupportActivation ||
               freddyState_ == FreddyState::ReturningToMainRoom;
    }
    bool isFreddyHunting() const {
        return freddyState_ == FreddyState::FreeRoam ||
               freddyState_ == FreddyState::RightDoorAttack ||
               freddyState_ == FreddyState::RightDoorWarning ||
               freddyState_ == FreddyState::RightDoorFailed;
    }
    // Internal/diagnostic getters (NEVER render stage countdown to UI!)
    float getFreddyStageCountdown() const { return freddyStageCountdown_; }
    float getFreddyMoveAttemptTimer() const { return freddyMoveAttemptTimer_; }
    float getFreddyCooldownTimer() const { return freddyCooldownTimer_; }
    float getFreddyFlashAlertTimer() const { return freddyFlashAlertTimer_; }
    int getFreddySupportTarget() const { return freddySupportTarget_; }
    sf::Vector2f getFreddyPos() const { return freddyPos_; }
    float getFreddyY() const { return freddyY_; }
    sf::Vector2f getFoxyPos() const { return foxyPos_; }
    float getFoxyY() const { return foxyY_; }
    bool isFlashlightFlickering() const {
        return bonnieStage_ == BonnieStage::Stage4_FlickerWarning ||
               chicaState_ == ChicaState::WatchingPlayer ||
               (freddyFlashAlertActive_ && freddyFlashAlertTimer_ > 0.35f);
    }
    bool isOfficeLightFlickering() const { return !powerOutage_ && cupcakeActive_; }
    bool isPowerOutage() const { return powerOutage_; }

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
    struct ReactiveIdleState {
        float watchAccum = 0.f;
        float triggerDelay = 2.4f;
        float activeTimer = 0.f;
        float cooldown = 0.f;
        float blend = 0.f;
        bool active = false;
        float targetHeadYaw = 0.f;
        float targetHeadPitch = 0.f;
        float targetHeadRoll = 0.f;
        float targetShoulder = 0.f;
        float curHeadYaw = 0.f;
        float curHeadPitch = 0.f;
        float curHeadRoll = 0.f;
        float curShoulder = 0.f;
    };
    ReactiveIdleState reactiveIdle_[4];
    bool powerOutage_ = false;
    float elapsedAi_ = 0.f;

    // Single-instance Foxy lifecycle guard
    bool foxyInstanceValid_ = false;
    void transitionFoxyStage(FoxyStage next);
    bool validateSingleFoxyInstance() const;

    // 1. Freddy (AI-scaled Stage Countdown -> Permanent Off-Stage Threat -> Main Room 4s Cooldown + Stage 4 Support)
    FreddyState freddyState_ = FreddyState::IdleOnStage;
    bool freddyOffStage_ = false;
    sf::Vector2f freddyPos_{16.0f, 2.0f};
    sf::Vector2f freddyGoal_{16.0f, 9.7f};
    sf::Vector2f freddyStepStartPos_{16.0f, 2.0f};
    float freddyY_ = 0.48f;
    float freddyYaw_ = 0.f;
    float freddyWalkCycle_ = 0.f;
    float freddyWalkBlend_ = 0.f;
    float freddyChaseBlend_ = 0.f;
    float freddyStageCountdown_ = kFreddyStageCountdownMaxSec;
    float freddyStageStallAccum_ = 0.f;
    float freddyMoveAttemptTimer_ = kFreddyMoveAttemptInterval;
    float freddyDescentT_ = 0.f;
    float freddyBehaviorTimer_ = 0.f;
    float freddyCooldownTimer_ = 0.f;
    float freddyFlashAlertTimer_ = 0.f;
    float freddyFlashOffHoldTimer_ = 0.f;
    bool freddyFlashAlertActive_ = false;
    int freddySupportTarget_ = -1;     // 1=Bonnie, 2=Chica, 3=Foxy
    float freddySupportTimer_ = 0.f;
    int freddyLastBehavior_ = -1;      // 0=RightDoor, 1=Support, 2=FreeRoam
    float freddyLaughAnimTimer_ = 0.f;
    bool freddyJumpscareTriggered_ = false;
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
    float stuckRecoveryTimer_[4] = {0.f, 0.f, 0.f, 0.f};
    sf::Vector2f stuckWindowPos_[4] = {{0.f, 0.f}, {0.f, 0.f}, {0.f, 0.f}, {0.f, 0.f}};
    float stuckWindowTimer_[4] = {0.f, 0.f, 0.f, 0.f};
    SharedAnimState sharedStates_[4];
    AttackReservation attackReservations_[5]; // indexed by AttackZone (0..4)

    // 2. Foxy (Single Persistent Instance: 4-Stage + Curtain Sync + Running + Office Search + Return)
    FoxyStage foxyStage_ = FoxyStage::Stage1_CurtainsClosed;
    float foxyStageTimer_ = 28.f;
    sf::Vector2f foxyPos_{2.85f, 12.9f};
    sf::Vector2f foxyStageTargetPos_{2.85f, 12.9f};
    sf::Vector2f foxyGoal_{11.0f, 28.3f};
    float foxyYaw_ = 90.f;
    float foxyWalkCycle_ = 0.f;
    float foxyWalkBlend_ = 0.f;
    float foxyChaseBlend_ = 0.f;
    float foxyJawOpen_ = 0.f;
    float foxyArmLPitch_ = 2.f;
    float foxyArmRPitch_ = 2.f;
    float foxyArmLElbow_ = 14.f;
    float foxyArmRElbow_ = 14.f;
    float foxyArmLSplay_ = 4.f;
    float foxyArmRSplay_ = 4.f;
    float foxyLegLPitch_ = 0.f;
    float foxyLegRPitch_ = 0.f;
    float foxyLegLKnee_ = 0.f;
    float foxyLegRKnee_ = 0.f;
    float foxyTorsoPitch_ = 6.f;
    float foxyHeadPitch_ = 18.f;
    float foxyHeadYaw_ = -10.f;
    float foxyHeadRoll_ = -3.f;
    float foxyShoulderLift_ = 0.f;
    float foxyEyeGlow_ = 0.08f;
    float foxySpasmCooldown_ = 1.6f;
    float foxySpasmTimer_ = 0.f;
    float foxySpasmHeadYaw_ = 0.f;
    float foxySpasmHeadPitch_ = 0.f;
    float foxySpasmHeadRoll_ = 0.f;
    float foxySpasmTorsoRoll_ = 0.f;
    float foxySpasmArmL_ = 0.f;
    float foxySpasmArmR_ = 0.f;
    float foxySpasmJaw_ = 0.f;
    float foxyY_ = 0.35f;
    float foxyStepT_ = 0.f;
    sf::Vector2f foxyStepStartPos_{4.75f, 12.9f};
    float foxyReturnStuckTimer_ = 0.f;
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

    // 4. Withered Bonnie (4-Stage Backstage Escalating Presence + Power Outage ActiveHunt)
    sf::Vector2f bonniePos_{2.8f, 6.2f};
    sf::Vector2f bonnieStageTargetPos_{2.8f, 6.2f};
    sf::Vector2f bonnieGoal_{15.0f, 28.2f};
    float bonnieYaw_ = 95.f;
    float bonnieWalkCycle_ = 0.f;
    float bonnieWalkBlend_ = 0.f;
    float bonnieChaseBlend_ = 0.f;
    float bonnieTorsoPitch_ = 6.f;
    float bonnieHeadPitch_ = 26.f;
    float bonnieHeadYaw_ = 0.f;
    float bonnieHeadRoll_ = 0.f;
    float bonnieArmLPitch_ = 2.f;
    float bonnieArmRPitch_ = 2.f;
    float bonnieArmRElbow_ = 10.f;
    float bonnieShoulderLift_ = -2.f;
    float bonnieEyeGlow_ = 0.08f;
    float bonnieStageTimer_ = 32.f;
    float bonnieFlickerTimer_ = 0.f;
    BonnieStage bonnieStage_ = BonnieStage::Stage1_HeadDown;

    bool isLitByFlashlight(sf::Vector2f playerPos, float playerYawDeg, sf::Vector2f targetPos, const WorldMap& world, float maxDist = 13.5f) const;
    bool isFaceLitByFlashlight(sf::Vector2f playerPos, float playerYawDeg, float playerPitchDeg, float playerEyeY, sf::Vector2f targetPos, float targetFaceY, const WorldMap& world, float maxDist = 12.0f) const;
    void syncSharedStates(const WorldMap& world);
    void releaseAttackReservations(int selfIdx);
    bool acquireAttackReservation(int selfIdx, AttackZone zone, float durationSec);
    int computeAttackPriority(int selfIdx, AttackZone zone) const;
    bool isTargetEligibleForSupport(int targetIdx) const;
    bool findSupportTeleportSpot(int targetIdx, const WorldMap& world, sf::Vector2f playerPos, sf::Vector2f& outPos) const;
    sf::Vector2f pickValidFreddySpawnChecked(const WorldMap& world, sf::Vector2f playerPos, sf::Vector2f lastSpawn, std::mt19937& rng) const;
    bool recoverIfStuck(int selfIdx, sf::Vector2f& pos, sf::Vector2f& goal, bool wantsMove, float dt, const WorldMap& world, sf::Vector2f playerPos, bool allowTeleport, std::mt19937& rng);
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
