#include "Animatronics.h"
#include "AudioManager.h"
#include "GLCompat.h"
#include "Platform.h"
#include "WorldMap.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <fstream>
#include <iostream>

namespace fnn {

namespace {
constexpr float kPi = 3.14159265359f;
constexpr float kAnimCollisionRadius = 0.74f;
constexpr float kAnimKillDist = 1.58f;

// Part 5: Towering menacing proportions (~3.48m-3.68m tall, +1.20m..+1.40m above 2.28m Hu Tao)
// Strictly clears 3.90m blast doors and 4.50m ceilings (even on 0.48m Show Stage & 0.35m Pirate Cove!)
constexpr float kFreddyTargetH = 3.62f;
constexpr float kFreddyTargetW = 1.62f;
constexpr float kBonnieTargetH = 3.54f;
constexpr float kBonnieTargetW = 1.58f;
constexpr float kChicaTargetH  = 3.48f;
constexpr float kChicaTargetW  = 1.66f;
constexpr float kFoxyTargetH   = 3.68f;
constexpr float kFoxyTargetW   = 1.56f;

std::atomic<int> g_activeFoxyManagers{0};

float dist2D(sf::Vector2f a, sf::Vector2f b) {
    float dx = a.x - b.x;
    float dy = a.y - b.y;
    return std::sqrt(dx * dx + dy * dy);
}

float yawTowards(sf::Vector2f from, sf::Vector2f to) {
    return std::atan2(to.x - from.x, to.y - from.y) * (180.f / kPi);
}

float normalizeAngleDeg(float deg) {
    while (deg > 180.f) deg -= 360.f;
    while (deg < -180.f) deg += 360.f;
    return deg;
}

float turnTowardsAngle(float currentDeg, float targetDeg, float maxStepDeg) {
    float diff = normalizeAngleDeg(targetDeg - currentDeg);
    if (std::abs(diff) <= maxStepDeg) return normalizeAngleDeg(targetDeg);
    return normalizeAngleDeg(currentDeg + (diff > 0.f ? maxStepDeg : -maxStepDeg));
}

float approach(float cur, float target, float rate, float dt) {
    return cur + (target - cur) * std::min(1.f, dt * rate);
}

void computeModelScales(const ObjModel& model, float targetH, float targetW, float& outXZ, float& outY) {
    outY = targetH / std::max(0.1f, model.getHeight());
    outXZ = std::max(outY, targetW / std::max(0.25f, model.getStandingWidth()));
}

sf::Vector2f moveTowards(sf::Vector2f pos, sf::Vector2f target, float speed, float dt, const WorldMap& world) {
    sf::Vector2f steered = world.steerAroundObstacles(pos, target, kAnimCollisionRadius);
    float dx = steered.x - pos.x;
    float dz = steered.y - pos.y;
    float len = std::sqrt(dx * dx + dz * dz);
    if (len < 0.04f) return pos;
    float totalStep = std::min(len, speed * dt);
    // Swept sub-stepping (max 0.11m per step) prevents fast animatronics from EVER tunneling through 0.30m walls or closed doors!
    int steps = std::max(1, static_cast<int>(std::ceil(totalStep / 0.11f)));
    float subStep = totalStep / static_cast<float>(steps);
    float dirX = dx / len;
    float dirZ = dz / len;
    for (int s = 0; s < steps; ++s) {
        pos.x += dirX * subStep;
        pos.y += dirZ * subStep;
        world.resolveCollision(pos.x, pos.y, kAnimCollisionRadius);
    }
    return pos;
}

sf::Vector2f pickRandomSpot(const std::vector<sf::Vector2f>& spots, std::mt19937& rng, sf::Vector2f avoid, float minDist) {
    if (spots.empty()) return avoid;
    std::uniform_int_distribution<size_t> dist(0, spots.size() - 1);
    sf::Vector2f s = spots[dist(rng)];
    for (int i = 0; i < 8 && dist2D(s, avoid) < minDist; ++i) {
        s = spots[dist(rng)];
    }
    return s;
}

} // namespace

AnimatronicManager::AnimatronicManager() {
    int count = ++g_activeFoxyManagers;
    if (count == 1) {
        foxyInstanceValid_ = true;
    } else {
        foxyInstanceValid_ = false;
        std::ofstream err(Platform::savePath("crash_log.txt"), std::ios::app);
        if (err.is_open()) {
            err << "[ERROR] Duplicate Foxy lifecycle controller detected (count=" << count
                << "). Blocking duplicate instance from gameplay.\n";
        }
        std::cerr << "[ERROR] Duplicate Foxy lifecycle controller detected! Blocking duplicate.\n";
    }
}

AnimatronicManager::~AnimatronicManager() {
    --g_activeFoxyManagers;
}

bool AnimatronicManager::validateSingleFoxyInstance() const {
    if (!foxyInstanceValid_ || g_activeFoxyManagers.load() != 1) {
        static bool loggedDup = false;
        if (!loggedDup) {
            loggedDup = true;
            std::ofstream err(Platform::savePath("crash_log.txt"), std::ios::app);
            if (err.is_open()) {
                err << "[ERROR] Foxy duplicate-instance validation failed (active="
                    << g_activeFoxyManagers.load() << "). Duplicate prevented.\n";
            }
        }
        return false;
    }
    return true;
}

void AnimatronicManager::transitionFoxyStage(FoxyStage next) {
    if (!validateSingleFoxyInstance()) return;
    foxyStage_ = next;
}

bool AnimatronicManager::loadModelsAndTextures(const std::string& modelDir, const std::string& texDir) {
    bool ok = true;
    ok &= freddyModel_.loadFromFile(modelDir + "/freddy.obj");
    ok &= bonnieModel_.loadFromFile(modelDir + "/withered_bonnie.obj");
    ok &= chicaModel_.loadFromFile(modelDir + "/chica.obj");
    ok &= foxyModel_.loadFromFile(modelDir + "/foxy.obj");
    cupcakeModelLoaded_ = cupcakeModel_.loadFromFile(modelDir + "/nightmare_cupcake.obj");


    for (const auto& texPair : {std::pair<sf::Texture*, const char*>{&furFreddy_, "/fur_freddy.png"},
                          std::pair<sf::Texture*, const char*>{&furBonnie_, "/fur_bonnie.png"},
                          std::pair<sf::Texture*, const char*>{&furChica_,  "/fur_chica.png"},
                          std::pair<sf::Texture*, const char*>{&furFoxy_,   "/fur_foxy.png"}}) {
        if (texPair.first->loadFromFile(texDir + texPair.second)) {
            texPair.first->setSmooth(true);
            (void)texPair.first->generateMipmap();
        }
    }
    return ok;
}

void AnimatronicManager::reset(int night, const CustomDifficulty* customDiff) {
    powerOutage_ = false;
    elapsedAi_ = 0.f;

    if (customDiff != nullptr) {
        std::array<int, 4> cLvls = {
            std::clamp(customDiff->freddy, 0, 20),
            std::clamp(customDiff->bonnie, 0, 20),
            std::clamp(customDiff->chica,  0, 20),
            std::clamp(customDiff->foxy,   0, 20)
        };
        director_.resetForNight(night, &cLvls);
    } else {
        director_.resetForNight(night, nullptr);
    }
    const auto& dCfg = director_.getConfig();
    activeDiff_.freddy = dCfg.aiLevels[0];
    activeDiff_.bonnie = dCfg.aiLevels[1];
    activeDiff_.chica  = dCfg.aiLevels[2];
    activeDiff_.foxy   = dCfg.aiLevels[3];
    for (int i = 0; i < 4; ++i) {
        turnBank_[i] = 0.f;
        idleTwitch_[i] = 0.f;
        twitchCooldown_[i] = 5.f + static_cast<float>(i) * 2.3f;
        reactiveIdle_[i] = ReactiveIdleState{};
        reactiveIdle_[i].triggerDelay = 2.0f + static_cast<float>(i) * 0.45f;
    }

    roamSpots_ = {
        {16.0f, 4.7f},  {7.3f,  9.7f},  {12.9f, 9.7f},  {19.1f, 9.7f}, {24.6f, 9.7f},
        {4.75f, 20.2f}, {32.0f, 4.8f},  {30.5f, 12.8f},
        {25.5f, 20.5f}, {34.5f, 21.5f}, {23.0f, 26.6f},
        {10.3f, 22.0f}, {19.7f, 22.0f}, {10.3f, 28.3f},
        {19.7f, 28.3f}, {15.0f, 34.5f}
    };

    kitchenSpots_ = {
        {24.5f, 18.8f},
        {27.2f, 18.8f},
        {27.4f, 20.8f},
        {24.2f, 20.6f}
    };

    // 1. Freddy (AI-Scaled Stage Countdown -> Permanent Off-Stage Threat -> Main Room 4s Cooldown + Stage 4 Support)
    freddyState_ = (activeDiff_.freddy > 0) ? FreddyState::IdleOnStage : FreddyState::Inactive;
    freddyOffStage_ = false;
    freddyPos_ = {16.0f, 2.0f};
    freddyGoal_ = {16.0f, 9.7f};
    freddyStepStartPos_ = {16.0f, 2.0f};
    freddyY_ = 0.48f;
    freddyYaw_ = 0.f;
    freddyWalkCycle_ = 0.f;
    freddyWalkBlend_ = 0.f;
    freddyChaseBlend_ = 0.f;
    freddyStageCountdown_ = computeFreddyStageCountdown(activeDiff_.freddy);
    freddyStageStallAccum_ = 0.f;
    freddyMoveAttemptTimer_ = kFreddyMoveAttemptInterval;
    freddyDescentT_ = 0.f;
    freddyBehaviorTimer_ = 0.f;
    freddyCooldownTimer_ = 0.f;
    freddyFlashAlertTimer_ = 0.f;
    freddyFlashOffHoldTimer_ = 0.f;
    freddyFlashAlertActive_ = false;
    freddySupportTarget_ = -1;
    freddySupportTimer_ = 0.f;
    freddyLastBehavior_ = -1;
    freddyLaughAnimTimer_ = 0.f;
    freddyJumpscareTriggered_ = false;
    freddyStuckTimer_ = 0.f;
    foxyStuckTimer_ = 0.f;
    chicaStuckTimer_ = 0.f;
    bonnieStuckTimer_ = 0.f;
    for (int i = 0; i < 4; ++i) {
        unstickTeleportTimer_[i] = 0.f;
        stuckRecoveryTimer_[i] = 0.f;
        crowdWaitTimer_[i] = 0.f;
        stuckWindowTimer_[i] = 0.f;
        stuckWindowPos_[i] = {0.f, 0.f};
        sharedStates_[i] = SharedAnimState{};
        sharedStates_[i].id = i;
    }
    for (int z = 0; z < 5; ++z) attackReservations_[z] = AttackReservation{};
    cupcakeActive_ = false;
    cupcakeTriggered_ = false;
    cupcakeEnteredOffice_ = false;
    cupcakeTimer_ = 0.f;
    cupcakeYaw_ = 0.f;
    cupcakePos_ = {16.0f, 10.2f};

    // 2. Foxy (Single Persistent Instance - Pirate Cove)
    releaseAttackReservations(3);
    transitionFoxyStage(FoxyStage::Stage1_CurtainsClosed);
    float fScale = (activeDiff_.foxy == 0) ? 9999.f : std::max(10.f, 42.f - activeDiff_.foxy * 1.45f);
    foxyStageTimer_ = fScale;
    foxyPos_ = {2.85f, 12.9f};
    foxyStageTargetPos_ = {2.85f, 12.9f};
    foxyGoal_ = {11.0f, 28.3f};
    foxyY_ = 0.35f;
    foxyStepT_ = 0.f;
    foxyStepStartPos_ = {4.75f, 12.9f};
    foxyReturnStuckTimer_ = 0.f;
    foxyYaw_ = 90.f;
    foxyWalkCycle_ = 0.f;
    foxyWalkBlend_ = 0.f;
    foxyChaseBlend_ = 0.f;
    foxyJawOpen_ = 2.f;
    foxyArmLPitch_ = 2.f;
    foxyArmRPitch_ = 2.f;
    foxyArmLElbow_ = 14.f;
    foxyArmRElbow_ = 14.f;
    foxyArmLSplay_ = 4.f;
    foxyArmRSplay_ = 4.f;
    foxyLegLPitch_ = 0.f;
    foxyLegRPitch_ = 0.f;
    foxyLegLKnee_ = 0.f;
    foxyLegRKnee_ = 0.f;
    foxyTorsoPitch_ = 6.f;
    foxyHeadPitch_ = 18.f;
    foxyHeadYaw_ = -10.f;
    foxyHeadRoll_ = -3.f;
    foxyShoulderLift_ = 0.f;
    foxyEyeGlow_ = 0.08f;
    foxySpasmCooldown_ = 1.6f;
    foxySpasmTimer_ = 0.f;
    foxySpasmHeadYaw_ = 0.f;
    foxySpasmHeadPitch_ = 0.f;
    foxySpasmHeadRoll_ = 0.f;
    foxySpasmTorsoRoll_ = 0.f;
    foxySpasmArmL_ = 0.f;
    foxySpasmArmR_ = 0.f;
    foxySpasmJaw_ = 0.f;
    foxyFlashTimer_ = 0.f;
    foxyBlockedOnce_ = false;

    // 3. Chica (Kitchen Shutdown + Smooth Activation + Free-Roam + Reverse Music Box + Cupcake)
    bool chicaActiveAtStart = director_.isAnimatronicActive(2, 0);
    chicaActiveBlend_ = chicaActiveAtStart ? 1.0f : 0.0f;
    chicaPos_ = chicaActiveAtStart ? sf::Vector2f{25.2f, 19.6f} : sf::Vector2f{27.2f, 20.6f};
    chicaGoal_ = {27.2f, 19.0f};
    chicaYaw_ = chicaActiveAtStart ? 0.f : 225.f;
    chicaWalkCycle_ = 0.f;
    chicaWalkBlend_ = 0.f;
    chicaChaseBlend_ = 0.f;
    chicaArmRaise_ = -8.f;
    chicaIdleTimer_ = 2.5f;
    chicaRoamTimer_ = (activeDiff_.chica == 0) ? 9999.f : std::max(10.f, 44.f - activeDiff_.chica * 1.55f);
    chicaAlertTimer_ = 0.f;
    chicaWatchTimer_ = 0.f;
    chicaNoticeTimer_ = 0.f;
    chicaLookYaw_ = 0.f;
    chicaLookPitch_ = 0.f;
    chicaMovingInKitchen_ = false;
    chicaRecoveryTimer_ = 0.f;
    chicaState_ = ChicaState::InKitchen;
    cupcakeActive_ = false;
    cupcakeTriggered_ = false;
    cupcakeEnteredOffice_ = false;
    cupcakeTimer_ = 0.f;
    cupcakeCooldown_ = 0.f;
    cupcakePos_ = {18.0f, 28.3f};

    // 4. Bonnie (4-Stage Backstage)
    bonniePos_ = {2.8f, 6.2f};
    bonnieStageTargetPos_ = {2.8f, 6.2f};
    bonnieGoal_ = {15.0f, 28.2f};
    bonnieYaw_ = 95.f;
    bonnieWalkCycle_ = 0.f;
    bonnieWalkBlend_ = 0.f;
    bonnieChaseBlend_ = 0.f;
    bonnieTorsoPitch_ = 6.f;
    bonnieHeadPitch_ = 26.f;
    bonnieHeadYaw_ = 0.f;
    bonnieHeadRoll_ = 0.f;
    bonnieArmLPitch_ = 2.f;
    bonnieArmRPitch_ = 2.f;
    bonnieArmRElbow_ = 10.f;
    bonnieShoulderLift_ = -2.f;
    bonnieEyeGlow_ = 0.08f;
    bonnieStage_ = BonnieStage::Stage1_HeadDown;
    bonnieStageTimer_ = (activeDiff_.bonnie == 0) ? 9999.f : std::max(12.f, 46.f - activeDiff_.bonnie * 1.55f);
    director_.scheduleCooldown(1, 14.f, 26.f);
    bonnieFlickerTimer_ = 0.f;
    for (int i = 0; i < 4; ++i) {
        huntFlashReactTimer_[i] = 0.f;
        crowdWaitTimer_[i] = 0.f;
        crowdDodgeDir_[i] = (i % 2 == 0) ? 1 : -1;
    }
    huntPatrolGoal_[0] = {16.0f, 9.2f};
    huntPatrolGoal_[1] = {9.8f, 10.5f};
    huntPatrolGoal_[2] = {22.0f, 10.5f};
    huntPatrolGoal_[3] = {10.3f, 20.5f};
}

bool AnimatronicManager::tryShockBonnie(int night) {
    (void)night;
    if (bonnieStage_ != BonnieStage::Stage4_ExtremeCloseUp &&
        bonnieStage_ != BonnieStage::Stage4_FlickerWarning) {
        return false;
    }
    bonnieStage_ = BonnieStage::Stage1_HeadDown;
    bonniePos_ = {2.8f, 6.2f};
    bonnieStageTargetPos_ = {2.8f, 6.2f};
    bonnieYaw_ = 95.f;
    bonnieTorsoPitch_ = 6.f;
    bonnieHeadPitch_ = 26.f;
    bonnieHeadYaw_ = 0.f;
    bonnieHeadRoll_ = 0.f;
    bonnieArmLPitch_ = 2.f;
    bonnieArmRPitch_ = 2.f;
    bonnieArmRElbow_ = 10.f;
    bonnieShoulderLift_ = -2.f;
    bonnieEyeGlow_ = 0.08f;
    bonnieStageTimer_ = (activeDiff_.bonnie == 0) ? 9999.f : std::max(12.f, 46.f - activeDiff_.bonnie * 1.55f);
    bonnieFlickerTimer_ = 0.f;
    return true;
}

bool AnimatronicManager::triggerReverseMusicBox(AudioManager& audio) {
    if (powerOutage_) return false;
    if (chicaState_ == ChicaState::InKitchen) return false;
    if (chicaState_ == ChicaState::ReturningNotice || chicaState_ == ChicaState::ReturningToKitchen) {
        audio.setReverseMusicBoxActive(true);
        return true;
    }

    chicaState_ = ChicaState::ReturningNotice;
    chicaNoticeTimer_ = 1.15f;
    chicaAlertTimer_ = 0.f;
    chicaRecoveryTimer_ = 0.f;
    cupcakeTriggered_ = false;
    audio.setReverseMusicBoxActive(true);
    return true;
}

void AnimatronicManager::setPowerOutage(bool out, int night) {
    (void)night;
    if (powerOutage_ == out) return;
    powerOutage_ = out;

    if (out) {
        // Priority rule: Power Outage / Hunt Mode immediately cancels any active/pending Cupcake or Freddy support/alert
        cupcakeActive_ = false;
        cupcakeTriggered_ = false;
        cupcakeEnteredOffice_ = false;
        cupcakeTimer_ = 0.f;
        cupcakeCooldown_ = 15.f;
        freddyFlashAlertActive_ = false;
        freddyFlashAlertTimer_ = 0.f;
        freddyFlashOffHoldTimer_ = 0.f;
        freddySupportTarget_ = -1;
        freddySupportTimer_ = 0.f;
        freddyLaughAnimTimer_ = 0.f;
        chicaActiveBlend_ = 1.0f;

        // Ground Freddy cleanly off Show Stage if he was still standing on Stage
        freddyOffStage_ = true;
        freddyY_ = 0.0f;
        if (freddyPos_.y < 4.0f) {
            freddyPos_ = {16.0f, 4.7f};
        }
        freddyState_ = FreddyState::FreeRoam;
        freddyGoal_ = {15.0f, 28.2f};
        // Ensure Foxy steps down onto floor inside Pirate Cove so he exits cleanly once curtains open (never clips closed curtains)
        foxyY_ = 0.0f;
        if (foxyPos_.x < 4.9f && foxyPos_.y >= 10.f && foxyPos_.y <= 16.f) {
            foxyPos_ = {4.95f, 12.9f};
            foxyStageTargetPos_ = foxyPos_;
        }
        huntPatrolGoal_[0] = {16.0f, 4.7f};
        huntPatrolGoal_[1] = {7.3f, 9.7f};
        huntPatrolGoal_[2] = {24.6f, 9.7f};
        huntPatrolGoal_[3] = {10.3f, 22.0f};
        bonnieStage_ = BonnieStage::ActiveHunt;
        bonnieFlickerTimer_ = 0.f;
        if (bonniePos_.x < 5.0f && bonniePos_.y < 9.0f) {
            bonniePos_ = {6.8f, 6.6f};
            bonnieStageTargetPos_ = bonniePos_;
        }
        chicaState_ = ChicaState::Hunting;
        chicaAlertTimer_ = 0.f;
        chicaNoticeTimer_ = 0.f;
        if (validateSingleFoxyInstance() &&
            foxyStage_ != FoxyStage::Stage4_AttackLeftDoor &&
            foxyStage_ != FoxyStage::Stage4_OfficeSearch) {
            transitionFoxyStage(FoxyStage::Stage4_OfficeSearch);
            foxyY_ = 0.0f;
            foxyFlashTimer_ = 0.f;
            foxyBlockedOnce_ = false;
        }
        for (int i = 0; i < 4; ++i) {
            huntFlashReactTimer_[i] = 0.f;
        }
        huntPatrolGoal_[0] = {16.0f, 9.2f};
        huntPatrolGoal_[1] = {9.8f, 10.5f};
        huntPatrolGoal_[2] = {22.0f, 10.5f};
        huntPatrolGoal_[3] = {10.3f, 20.5f};
    } else {
        for (int i = 0; i < 4; ++i) {
            huntFlashReactTimer_[i] = 0.f;
        }
        releaseAttackReservations(0);
        freddyStageCountdown_ = computeFreddyStageCountdown(activeDiff_.freddy);
        freddyStageStallAccum_ = 0.f;
        freddyMoveAttemptTimer_ = kFreddyMoveAttemptInterval;
        freddyDescentT_ = 0.f;
        freddyFlashAlertActive_ = false;
        freddyFlashAlertTimer_ = 0.f;
        freddyFlashOffHoldTimer_ = 0.f;
        freddySupportTarget_ = -1;
        freddySupportTimer_ = 0.f;
        freddyLaughAnimTimer_ = 0.f;
        freddyJumpscareTriggered_ = false;
        if (activeDiff_.freddy > 0) {
            // Freddy stays permanently off-stage as a Main Room threat with 4s cooldown before Movement Opportunity
            freddyOffStage_ = true;
            freddyPos_ = {16.0f, 9.7f};
            freddyGoal_ = {16.0f, 9.7f};
            freddyY_ = 0.0f;
            freddyYaw_ = 0.f;
            freddyState_ = FreddyState::Cooldown;
            freddyCooldownTimer_ = kFreddyMainRoomCooldownSec;
        } else {
            freddyOffStage_ = false;
            freddyPos_ = {16.0f, 2.0f};
            freddyGoal_ = {16.0f, 9.7f};
            freddyY_ = 0.48f;
            freddyYaw_ = 0.f;
            freddyState_ = FreddyState::Inactive;
            freddyCooldownTimer_ = 0.f;
        }

        bonnieStage_ = BonnieStage::Stage1_HeadDown;
        bonniePos_ = {2.8f, 6.2f};
        bonnieStageTargetPos_ = {2.8f, 6.2f};
        bonnieYaw_ = 95.f;
        bonnieStageTimer_ = (activeDiff_.bonnie == 0) ? 9999.f : std::max(12.f, 46.f - activeDiff_.bonnie * 1.55f);
        bonnieFlickerTimer_ = 0.f;

        chicaState_ = ChicaState::ReturningToKitchen;
        chicaAlertTimer_ = 0.f;
        chicaNoticeTimer_ = 0.f;
        chicaRoamTimer_ = (activeDiff_.chica == 0) ? 9999.f : std::max(10.f, 44.f - activeDiff_.chica * 1.55f);
        cupcakeActive_ = false;
        cupcakeTriggered_ = false;

        if (validateSingleFoxyInstance()) {
            releaseAttackReservations(3);
            transitionFoxyStage(FoxyStage::ReturningToCove);
            foxyGoal_ = {4.75f, 12.9f};
            foxyY_ = 0.0f;
            foxyFlashTimer_ = 0.f;
            foxyBlockedOnce_ = false;
            foxyStuckTimer_ = 0.f;
            foxyReturnStuckTimer_ = 0.f;
            stuckWindowTimer_[3] = 0.f;
            stuckRecoveryTimer_[3] = 0.f;
            crowdWaitTimer_[3] = 0.f;
        }
    }
}

void AnimatronicManager::syncSharedStates(const WorldMap& world) {
    const sf::Vector2f posArr[4] = {freddyPos_, bonniePos_, chicaPos_, foxyPos_};
    const sf::Vector2f goalArr[4] = {
        freddyGoal_,
        (bonnieStage_ == BonnieStage::ActiveHunt || powerOutage_) ? huntPatrolGoal_[1] : bonnieGoal_,
        powerOutage_ ? huntPatrolGoal_[2] : chicaGoal_,
        powerOutage_ ? huntPatrolGoal_[3] : foxyGoal_
    };
    const float yawArr[4] = {freddyYaw_, bonnieYaw_, chicaYaw_, foxyYaw_};
    const bool activeArr[4] = {
        isFreddyActive() || powerOutage_,
        bonnieStage_ == BonnieStage::ActiveHunt || powerOutage_,
        chicaState_ != ChicaState::InKitchen || powerOutage_,
        validateSingleFoxyInstance() && (foxyStage_ != FoxyStage::Stage1_CurtainsClosed || powerOutage_)
    };
    const bool runningArr[4] = {
        isFreddyHunting() && !freddyFlashAlertActive_,
        bonnieStage_ == BonnieStage::ActiveHunt,
        chicaState_ == ChicaState::AggressivePursuit || chicaState_ == ChicaState::Hunting,
        foxyStage_ == FoxyStage::Stage4_AttackLeftDoor
    };

    for (int i = 0; i < 4; ++i) {
        auto& s = sharedStates_[i];
        sf::Vector2f prev = s.pos;
        s.id = i;
        s.active = activeArr[i];
        s.pos = posArr[i];
        s.vel = posArr[i] - prev;
        s.goal = goalArr[i];
        s.yawDeg = yawArr[i];
        s.currentRoom = world.getRoomName(posArr[i]);
        s.isRunning = runningArr[i];
        s.isMoving = s.active && (std::hypot(s.vel.x, s.vel.y) > 0.001f);
        s.isPreparingAttack = (i == 0 && (freddyState_ == FreddyState::DescendingStage || freddyState_ == FreddyState::SupportLaugh)) ||
                              (i == 3 && (foxyStage_ == FoxyStage::Stage3_FullyOpen || foxyStage_ == FoxyStage::Stage4_FinalReady)) ||
                              (i == 2 && (chicaState_ == ChicaState::Alerted || chicaState_ == ChicaState::WatchingPlayer)) ||
                              (i == 1 && bonnieStage_ == BonnieStage::Stage4_ExtremeCloseUp);
        s.isAttacking = (i == 0 && isFreddyHunting()) ||
                        (i == 1 && bonnieStage_ == BonnieStage::ActiveHunt) ||
                        (i == 2 && (chicaState_ == ChicaState::AggressivePursuit || chicaState_ == ChicaState::Hunting || chicaState_ == ChicaState::RecoveryWindow)) ||
                        (i == 3 && (foxyStage_ == FoxyStage::Stage4_AttackLeftDoor || foxyStage_ == FoxyStage::Stage4_OfficeSearch));

        if (i == 3 && (foxyStage_ == FoxyStage::Stage4_AttackLeftDoor || foxyStage_ == FoxyStage::Stage4_FinalReady)) {
            s.attackZone = AttackZone::LeftDoor;
        } else if (i == 0 && (freddyState_ == FreddyState::RightDoorAttack || freddyState_ == FreddyState::RightDoorWarning)) {
            s.attackZone = AttackZone::RightDoor;
        } else if (s.isAttacking) {
            if (s.goal.x < 12.2f && s.goal.y >= 24.0f) s.attackZone = AttackZone::LeftDoor;
            else if (s.goal.x > 17.8f && s.goal.y >= 24.0f) s.attackZone = AttackZone::RightDoor;
            else if (s.currentRoom == "Power Room" || s.goal.y >= 32.5f) s.attackZone = AttackZone::PowerRoom;
            else s.attackZone = AttackZone::Office;
        } else {
            s.attackZone = AttackZone::None;
        }
        s.priorityScore = computeAttackPriority(i, s.attackZone);
    }
}

int AnimatronicManager::computeAttackPriority(int selfIdx, AttackZone zone) const {
    int score = 0;
    // Explicit priority rule: Foxy ALWAYS beats Chica at Left Door / West Hall approach
    if (zone == AttackZone::LeftDoor) {
        if (selfIdx == 3) score += 2000;
        else if (selfIdx == 2) score -= 500;
    }
    int zIdx = static_cast<int>(zone);
    if (zIdx >= 0 && zIdx < 5 && attackReservations_[zIdx].holderIdx == selfIdx &&
        attackReservations_[zIdx].expiresAt > elapsedAi_) {
        score += 300;
    }
    if (sharedStates_[selfIdx].isAttacking) score += 150;
    sf::Vector2f zonePt{15.0f, 28.3f};
    if (zone == AttackZone::LeftDoor) zonePt = {11.5f, 28.3f};
    else if (zone == AttackZone::RightDoor) zonePt = {18.5f, 28.3f};
    float dist = dist2D(sharedStates_[selfIdx].pos, zonePt);
    score += static_cast<int>(std::max(0.f, 35.f - dist) * 10.f);
    // Deterministic tie-breaker: Foxy(3) > Freddy(0) > Bonnie(1) > Chica(2)
    static constexpr int kTie[4] = {3, 2, 1, 4};
    score += kTie[std::clamp(selfIdx, 0, 3)];
    return score;
}

void AnimatronicManager::releaseAttackReservations(int selfIdx) {
    for (int z = 0; z < 5; ++z) {
        if (attackReservations_[z].holderIdx == selfIdx) {
            attackReservations_[z].holderIdx = -1;
            attackReservations_[z].expiresAt = 0.f;
        }
    }
}

bool AnimatronicManager::acquireAttackReservation(int selfIdx, AttackZone zone, float durationSec) {
    int zIdx = static_cast<int>(zone);
    if (zIdx <= 0 || zIdx >= 5) return true;
    auto& res = attackReservations_[zIdx];

    // Expire stale reservation or inactive holder
    if (res.holderIdx >= 0) {
        if (res.expiresAt <= elapsedAi_ || !sharedStates_[res.holderIdx].active) {
            res.holderIdx = -1;
        }
    }

    if (res.holderIdx == -1 || res.holderIdx == selfIdx) {
        res.holderIdx = selfIdx;
        if (res.acquiredAt <= 0.f) res.acquiredAt = elapsedAi_;
        res.expiresAt = elapsedAi_ + durationSec;
        return true;
    }

    // Strict override: Foxy always takes LeftDoor from anyone else (especially Chica)
    if (zone == AttackZone::LeftDoor && selfIdx == 3 && res.holderIdx != 3) {
        res.holderIdx = selfIdx;
        res.acquiredAt = elapsedAi_;
        res.expiresAt = elapsedAi_ + durationSec;
        return true;
    }

    int myPrio = computeAttackPriority(selfIdx, zone);
    int holderPrio = computeAttackPriority(res.holderIdx, zone);
    if (myPrio > holderPrio + 250) {
        res.holderIdx = selfIdx;
        res.acquiredAt = elapsedAi_;
        res.expiresAt = elapsedAi_ + durationSec;
        return true;
    }
    return false;
}

bool AnimatronicManager::isTargetEligibleForSupport(int targetIdx) const {
    if (targetIdx == 1) {
        // Bonnie eligible whenever below Stage 4 (Freddy boosts directly to Stage 4!)
        return activeDiff_.bonnie > 0 &&
               (bonnieStage_ == BonnieStage::Stage1_HeadDown ||
                bonnieStage_ == BonnieStage::Stage2_RedEyes ||
                bonnieStage_ == BonnieStage::Stage3_ApproachingDoor);
    }
    if (targetIdx == 2) {
        return activeDiff_.chica > 0 &&
               chicaState_ == ChicaState::InKitchen;
    }
    if (targetIdx == 3) {
        // Foxy eligible whenever below Stage 4 (Freddy boosts directly to Stage 4!)
        return activeDiff_.foxy > 0 &&
               validateSingleFoxyInstance() &&
               (foxyStage_ == FoxyStage::Stage1_CurtainsClosed ||
                foxyStage_ == FoxyStage::Stage2_SlightlyOpen ||
                foxyStage_ == FoxyStage::Stage3_FullyOpen);
    }
    return false;
}

bool AnimatronicManager::findSupportTeleportSpot(int targetIdx,
                                                 const WorldMap& world,
                                                 sf::Vector2f playerPos,
                                                 sf::Vector2f& outPos) const {
    std::vector<sf::Vector2f> candidates;
    sf::Vector2f targetPos{16.0f, 10.0f};
    if (targetIdx == 1) {
        // Bonnie (Backstage): outside Backstage doorway / West Dining facing into Backstage
        targetPos = bonniePos_;
        candidates = {{7.3f, 6.6f}, {7.3f, 9.7f}, {5.85f, 6.6f}, {9.4f, 6.6f}};
    } else if (targetIdx == 2) {
        // Chica (Kitchen): Kitchen doorway / East Dining approach (clear of counters & Chica)
        targetPos = chicaPos_;
        candidates = {{24.5f, 17.5f}, {24.5f, 15.1f}, {25.5f, 20.5f}, {24.6f, 9.7f}};
    } else if (targetIdx == 3) {
        // Foxy (Pirate Cove): STRICTLY outside closed Pirate Cove curtains (x >= 6.4)
        targetPos = foxyPos_;
        candidates = {{6.8f, 12.9f}, {7.3f, 9.7f}, {7.2f, 15.2f}, {8.4f, 12.9f}};
    } else {
        return false;
    }

    const sf::Vector2f peers[4] = {freddyPos_, bonniePos_, chicaPos_, foxyPos_};
    for (int pass = 0; pass < 2; ++pass) {
        float minPlayerDist = (pass == 0) ? 5.2f : 3.0f;
        for (const auto& c : candidates) {
            if (!world.isPositionClear(c, kAnimCollisionRadius)) continue;
            // Never teleport inside Security Office
            if (c.x >= 11.4f && c.x <= 18.6f && c.y >= 24.4f && c.y <= 32.2f) continue;
            // Never teleport inside closed Pirate Cove
            if (targetIdx == 3 && c.x < 6.4f) continue;
            // Never overlap target or block target's exit path
            if (dist2D(c, targetPos) < 2.15f) continue;
            // Never teleport right on top of player
            if (dist2D(c, playerPos) < minPlayerDist) continue;
            bool overlapsOther = false;
            for (int j = 1; j < 4; ++j) {
                if (j == targetIdx) continue;
                if (dist2D(c, peers[j]) < 1.90f) {
                    overlapsOther = true;
                    break;
                }
            }
            if (overlapsOther) continue;
            outPos = c;
            return true;
        }
    }
    return false;
}

sf::Vector2f AnimatronicManager::pickValidFreddySpawnChecked(const WorldMap& world,
                                                             sf::Vector2f playerPos,
                                                             sf::Vector2f lastSpawn,
                                                             std::mt19937& rng) const {
    const sf::Vector2f officeCenter = world.getOfficeCenter();
    const sf::Vector2f peers[4] = {freddyPos_, bonniePos_, chicaPos_, foxyPos_};
    const bool peerActive[4] = {
        isFreddyActive(),
        true,
        true,
        validateSingleFoxyInstance()
    };

    std::vector<sf::Vector2f> candidates;
    for (const auto& node : world.getNavNodes()) {
        sf::Vector2f p = node.pos;
        if (p.x >= 11.2f && p.x <= 18.8f && p.y >= 24.2f && p.y <= 32.5f) continue;
        if (dist2D(p, officeCenter) < 12.0f) continue;
        if (dist2D(p, playerPos) < 11.5f) continue;
        if (!world.isPositionClear(p, kAnimCollisionRadius)) continue;
        if (world.hasLineOfSight(playerPos.x, playerPos.y, p.x, p.y)) continue;

        // Verify surrounding mobility (at least 3 clear 0.95m escape directions)
        int clearDirs = 0;
        for (int k = 0; k < 8; ++k) {
            float ang = k * (kPi * 0.25f);
            sf::Vector2f probe{p.x + std::cos(ang) * 0.95f, p.y + std::sin(ang) * 0.95f};
            if (world.hasClearPath(p.x, p.y, probe.x, probe.y, kAnimCollisionRadius * 0.90f)) {
                ++clearDirs;
            }
        }
        if (clearDirs < 3) continue;

        // Verify actual NavMesh neighbor connectivity AND reachable path out toward Office
        bool hasClearNeighbor = false;
        for (int nb : node.neighbors) {
            const auto& nPos = world.getNavNodes()[static_cast<size_t>(nb)].pos;
            if (world.hasClearPath(p.x, p.y, nPos.x, nPos.y, kAnimCollisionRadius * 0.90f)) {
                hasClearNeighbor = true;
                break;
            }
        }
        if (!hasClearNeighbor) continue;
        sf::Vector2f firstStep = world.nextNavTarget(p, officeCenter, kAnimCollisionRadius);
        if (dist2D(p, firstStep) < 0.25f) continue;

        std::string candRoom = world.getRoomName(p);
        bool isMainRoom = (candRoom == "Dining Area");
        bool roomBlocked = false;

        for (int j = 1; j < 4; ++j) {
            if (!peerActive[j]) continue;
            float d = dist2D(p, peers[j]);
            std::string peerRoom = world.getRoomName(peers[j]);

            if (isMainRoom) {
                // Exception for Main Room (Dining Area): allowed if safe separation (>= 4.5m)
                if (d < 4.5f) {
                    roomBlocked = true;
                    break;
                }
                if (dist2D(p, sharedStates_[j].goal) < 3.0f) {
                    roomBlocked = true;
                    break;
                }
            } else {
                // Non-Main Room: forbid if another animatronic occupies the room or is nearby
                if (peerRoom == candRoom || d < 4.5f) {
                    roomBlocked = true;
                    break;
                }
                // Forbid if an active attacker's route/target passes through this room
                if (sharedStates_[j].isAttacking &&
                    (world.getRoomName(sharedStates_[j].goal) == candRoom ||
                     (j == 3 && foxyStage_ == FoxyStage::Stage4_AttackLeftDoor && candRoom == "West Hall"))) {
                    roomBlocked = true;
                    break;
                }
            }
        }
        if (!roomBlocked) candidates.push_back(p);
    }

    if (candidates.size() > 1) {
        std::vector<sf::Vector2f> nonRepeat;
        for (const auto& c : candidates) {
            if (dist2D(c, lastSpawn) > 2.5f) nonRepeat.push_back(c);
        }
        if (!nonRepeat.empty()) candidates = std::move(nonRepeat);
    }

    if (candidates.empty()) {
        // Safe Dining Area fallback with clearance check
        const sf::Vector2f fallbacks[3] = {{12.9f, 5.0f}, {19.1f, 5.0f}, {16.0f, 4.7f}};
        for (const auto& fb : fallbacks) {
            bool ok = world.isPositionClear(fb, kAnimCollisionRadius);
            for (int j = 1; j < 4 && ok; ++j) {
                if (dist2D(fb, peers[j]) < 2.8f) ok = false;
            }
            if (ok) return fb;
        }
        return {12.9f, 5.0f};
    }
    std::uniform_int_distribution<size_t> dist(0, candidates.size() - 1);
    return candidates[dist(rng)];
}

bool AnimatronicManager::recoverIfStuck(int selfIdx,
                                        sf::Vector2f& pos,
                                        sf::Vector2f& goal,
                                        bool wantsMove,
                                        float dt,
                                        const WorldMap& world,
                                        sf::Vector2f playerPos,
                                        bool allowTeleport,
                                        std::mt19937& rng) {
    if (!wantsMove) {
        stuckWindowTimer_[selfIdx] = 0.f;
        stuckWindowPos_[selfIdx] = pos;
        stuckRecoveryTimer_[selfIdx] = 0.f;
        return false;
    }

    if (stuckWindowTimer_[selfIdx] <= 0.f) {
        stuckWindowPos_[selfIdx] = pos;
    }
    stuckWindowTimer_[selfIdx] += dt;

    if (stuckWindowTimer_[selfIdx] >= 0.75f) {
        float netMoved = dist2D(pos, stuckWindowPos_[selfIdx]);
        stuckWindowTimer_[selfIdx] = 0.f;
        stuckWindowPos_[selfIdx] = pos;

        if (netMoved < 0.18f) {
            // Stuck or oscillating! Back out toward nearest clear NavNode & pick alternate waypoint
            crowdDodgeDir_[selfIdx] = -crowdDodgeDir_[selfIdx];
            int nid = world.nearestNavNode(pos, kAnimCollisionRadius);
            const auto& nodes = world.getNavNodes();
            if (nid >= 0 && nid < static_cast<int>(nodes.size())) {
                pos = moveTowards(pos, nodes[nid].pos, 0.45f, 1.0f, world);
            }
            if (allowTeleport) {
                goal = pickDispersedSpot(selfIdx, pos, world, rng, 4.5f);
                stuckRecoveryTimer_[selfIdx] += 0.75f;
                if (stuckRecoveryTimer_[selfIdx] >= 4.5f) {
                    bool visibleToPlayer = world.hasLineOfSight(pos.x, pos.y, playerPos.x, playerPos.y) &&
                                           dist2D(pos, playerPos) < 12.0f;
                    if (!visibleToPlayer) {
                        stuckRecoveryTimer_[selfIdx] = 0.f;
                        pos = pickValidFreddySpawnChecked(world, playerPos, pos, rng);
                        goal = pickDispersedSpot(selfIdx, pos, world, rng, 5.0f);
                    }
                }
            }
            return true;
        } else {
            stuckRecoveryTimer_[selfIdx] = 0.f;
        }
    }
    return false;
}

void AnimatronicManager::separateAnimatronics(const WorldMap& world) {
    sf::Vector2f* pts[4] = {&freddyPos_, &bonniePos_, &chicaPos_, &foxyPos_};
    bool active[4] = {
        isFreddyActive() || powerOutage_,
        bonnieStage_ == BonnieStage::ActiveHunt || powerOutage_,
        chicaState_ != ChicaState::InKitchen || powerOutage_,
        validateSingleFoxyInstance() &&
            (foxyStage_ == FoxyStage::Stage4_AttackLeftDoor ||
             foxyStage_ == FoxyStage::Stage4_OfficeSearch ||
             foxyStage_ == FoxyStage::ReturningToCove ||
             powerOutage_)
    };
    const float minSep = 1.62f;
    for (int i = 0; i < 4; ++i) {
        if (!active[i]) continue;
        for (int j = i + 1; j < 4; ++j) {
            if (!active[j]) continue;
            float dx = pts[j]->x - pts[i]->x;
            float dz = pts[j]->y - pts[i]->y;
            float d = std::sqrt(dx * dx + dz * dz);
            if (d < minSep && d > 1e-4f) {
                float push = (minSep - d) * 0.38f;
                pts[i]->x -= (dx / d) * push;
                pts[i]->y -= (dz / d) * push;
                pts[j]->x += (dx / d) * push;
                pts[j]->y += (dz / d) * push;
                world.resolveCollision(pts[i]->x, pts[i]->y, kAnimCollisionRadius);
                world.resolveCollision(pts[j]->x, pts[j]->y, kAnimCollisionRadius);
            }
        }
    }
}

sf::Vector2f AnimatronicManager::pickDispersedSpot(int selfIdx,
                                                   sf::Vector2f curPos,
                                                   const WorldMap& world,
                                                   std::mt19937& rng,
                                                   float minSelfDist) const {
    if (roamSpots_.empty()) return curPos;
    const sf::Vector2f peers[4] = {freddyPos_, bonniePos_, chicaPos_, foxyPos_};
    const bool peerActive[4] = {
        isFreddyActive(),
        bonnieStage_ == BonnieStage::ActiveHunt || powerOutage_,
        chicaState_ != ChicaState::InKitchen || powerOutage_,
        validateSingleFoxyInstance() && (foxyStage_ != FoxyStage::Stage1_CurtainsClosed || powerOutage_)
    };
    const sf::Vector2f sectorAnchor[4] = {
        {16.0f, 8.0f},  // Freddy: Center/Stage
        {7.5f,  20.0f}, // Bonnie: West side
        {26.0f, 18.0f}, // Chica: East side
        {32.0f, 8.0f}   // Foxy: Arcade/Warehouse
    };

    std::uniform_real_distribution<float> jitter(0.f, 2.8f);
    sf::Vector2f best = roamSpots_[0];
    float bestScore = -1e9f;

    for (const auto& cand : roamSpots_) {
        if (dist2D(cand, curPos) < minSelfDist) continue;
        float rx = cand.x, rz = cand.y;
        world.resolveCollision(rx, rz, kAnimCollisionRadius);
        if (std::hypot(rx - cand.x, rz - cand.y) > 0.08f) continue;

        float minPeerDist = 25.0f;
        int crowdCount = 0;
        for (int j = 0; j < 4; ++j) {
            if (j == selfIdx || !peerActive[j]) continue;
            float d = dist2D(cand, peers[j]);
            minPeerDist = std::min(minPeerDist, d);
            if (d < 5.5f) ++crowdCount;
        }

        float sectorDist = dist2D(cand, sectorAnchor[std::clamp(selfIdx, 0, 3)]);
        float sectorBonus = std::max(0.f, 18.f - sectorDist) * 0.25f;
        float score = std::min(minPeerDist, 14.0f) * 1.8f
                    - static_cast<float>(crowdCount) * 14.0f
                    + sectorBonus
                    + jitter(rng);
        if (score > bestScore) {
            bestScore = score;
            best = cand;
        }
    }
    return best;
}

bool AnimatronicManager::moveWithCrowdAvoidance(int selfIdx,
                                                sf::Vector2f& pos,
                                                float& yaw,
                                                sf::Vector2f nextWp,
                                                float speed,
                                                float dt,
                                                const WorldMap& world,
                                                std::mt19937& rng,
                                                bool allowRepickGoal,
                                                sf::Vector2f* outGoal,
                                                bool isMandatoryGoal) {
    const sf::Vector2f peers[4] = {freddyPos_, bonniePos_, chicaPos_, foxyPos_};
    const bool peerActive[4] = {
        isFreddyActive(),
        bonnieStage_ == BonnieStage::ActiveHunt || powerOutage_,
        chicaState_ != ChicaState::InKitchen || powerOutage_,
        validateSingleFoxyInstance() &&
            (foxyStage_ == FoxyStage::Stage4_AttackLeftDoor ||
             foxyStage_ == FoxyStage::Stage4_OfficeSearch ||
             foxyStage_ == FoxyStage::ReturningToCove ||
             powerOutage_)
    };

    float dx = nextWp.x - pos.x;
    float dz = nextWp.y - pos.y;
    float distToWp = std::sqrt(dx * dx + dz * dz);
    if (distToWp < 0.04f) return false;
    float dirX = dx / distToWp;
    float dirZ = dz / distToWp;
    float baseAng = std::atan2(dirZ, dirX);

    int blockingIdx = -1;
    float blockingDist = 2.15f;
    for (int j = 0; j < 4; ++j) {
        if (j == selfIdx || !peerActive[j]) continue;
        float px = peers[j].x - pos.x;
        float pz = peers[j].y - pos.y;
        float pd = std::sqrt(px * px + pz * pz);
        if (pd >= blockingDist || pd < 1e-4f) continue;
        float dot = (px * dirX + pz * dirZ) / pd;
        if (dot > 0.30f || pd < 1.75f) {
            blockingDist = pd;
            blockingIdx = j;
        }
    }

    if (blockingIdx >= 0) {
        int s = crowdDodgeDir_[selfIdx];
        const float angles[6] = {
            s * 0.72f, -s * 0.72f,
            s * 1.32f, -s * 1.32f,
            s * 1.85f, -s * 1.85f
        };
        sf::Vector2f chosenTarget = pos;
        bool foundSidestep = false;

        for (float off : angles) {
            float ang = baseAng + off;
            float tx = pos.x + std::cos(ang) * 1.45f;
            float tz = pos.y + std::sin(ang) * 1.45f;
            if (!world.hasClearPath(pos.x, pos.y, tx, tz, kAnimCollisionRadius)) continue;
            if (dist2D({tx, tz}, peers[blockingIdx]) > blockingDist + 0.15f) {
                chosenTarget = {tx, tz};
                foundSidestep = true;
                break;
            }
        }

        if (foundSidestep) {
            crowdWaitTimer_[selfIdx] = std::max(0.f, crowdWaitTimer_[selfIdx] - dt);
            sf::Vector2f prev = pos;
            pos = moveTowards(pos, chosenTarget, speed * 0.88f, dt, world);
            float moved = dist2D(prev, pos);
            if (moved > 0.002f) {
                yaw = turnTowardsAngle(yaw, yawTowards(prev, pos), 185.f * dt);
                return true;
            }
        }

        // Narrow corridor fallback: lower-priority animatronic yields (backs up or re-routes)
        bool peerHasHigherPriority = (sharedStates_[blockingIdx].priorityScore > sharedStates_[selfIdx].priorityScore) ||
                                     (sharedStates_[blockingIdx].isAttacking && !isMandatoryGoal);
        bool shouldYield = (!isMandatoryGoal && (peerHasHigherPriority || blockingDist < 1.85f)) ||
                           (isMandatoryGoal && peerHasHigherPriority && blockingDist < 1.95f);
        if (shouldYield) {
            crowdWaitTimer_[selfIdx] += dt;
            if (blockingDist < 1.68f) {
                float bx = pos.x - dirX * (speed * 0.65f * dt);
                float bz = pos.y - dirZ * (speed * 0.65f * dt);
                world.resolveCollision(bx, bz, kAnimCollisionRadius);
                if (dist2D({bx, bz}, peers[blockingIdx]) > blockingDist) {
                    pos = {bx, bz};
                }
            }
            if (allowRepickGoal && outGoal != nullptr && crowdWaitTimer_[selfIdx] > 1.15f) {
                crowdWaitTimer_[selfIdx] = 0.f;
                crowdDodgeDir_[selfIdx] = -crowdDodgeDir_[selfIdx];
                *outGoal = pickDispersedSpot(selfIdx, pos, world, rng, 4.5f);
            }
            return false;
        }
    }

    crowdWaitTimer_[selfIdx] = std::max(0.f, crowdWaitTimer_[selfIdx] - dt);
    sf::Vector2f prev = pos;
    pos = moveTowards(pos, nextWp, speed, dt, world);
    float moved = dist2D(prev, pos);
    if (moved > 0.002f) {
        yaw = turnTowardsAngle(yaw, yawTowards(prev, pos), 195.f * dt);
        return true;
    }
    return false;
}

bool AnimatronicManager::isLitByFlashlight(sf::Vector2f playerPos,
                                           float playerYawDeg,
                                           sf::Vector2f targetPos,
                                           const WorldMap& world,
                                           float maxDist) const {
    float d = dist2D(playerPos, targetPos);
    if (d > maxDist || d < 0.25f) return false;
    float rad = playerYawDeg * (kPi / 180.f);
    float fx = std::sin(rad);
    float fz = -std::cos(rad);
    float tx = (targetPos.x - playerPos.x) / d;
    float tz = (targetPos.y - playerPos.y) / d;
    float dot = fx * tx + fz * tz;
    if (dot < 0.87f) return false;
    return world.hasLineOfSight(playerPos.x, playerPos.y, targetPos.x, targetPos.y);
}

bool AnimatronicManager::isFaceLitByFlashlight(sf::Vector2f playerPos,
                                               float playerYawDeg,
                                               float playerPitchDeg,
                                               float playerEyeY,
                                               sf::Vector2f targetPos,
                                               float targetFaceY,
                                               const WorldMap& world,
                                               float maxDist) const {
    float dx = targetPos.x - playerPos.x;
    float dy = targetFaceY - playerEyeY;
    float dz = targetPos.y - playerPos.y;
    float d3 = std::sqrt(dx * dx + dy * dy + dz * dz);
    if (d3 > maxDist || d3 < 0.35f) return false;

    float yr = playerYawDeg * (kPi / 180.f);
    float pr = playerPitchDeg * (kPi / 180.f);
    float fx = std::sin(yr) * std::cos(pr);
    float fy = std::sin(pr);
    float fz = -std::cos(yr) * std::cos(pr);

    float dot = (fx * dx + fy * dy + fz * dz) / d3;
    if (dot < 0.90f) return false;
    return world.hasLineOfSight(playerPos.x, playerPos.y, targetPos.x, targetPos.y);
}

int AnimatronicManager::getChicaCurrentCamIndex() const {
    if (chicaPos_.x >= 21.3f && chicaPos_.x <= 29.6f && chicaPos_.y >= 16.7f && chicaPos_.y <= 24.2f) return 9; // CAM_6 Kitchen
    if (chicaPos_.x <= 5.8f && chicaPos_.y >= 10.2f && chicaPos_.y <= 16.0f) return 2; // CAM_1C Pirate Cove
    if (chicaPos_.x <= 6.1f && chicaPos_.y >= 16.6f && chicaPos_.y <= 25.0f) return 12; // CAM_9 Playroom
    if (chicaPos_.x >= 26.2f && chicaPos_.y <= 8.6f) return 11; // CAM_8 Arcade
    if (chicaPos_.x >= 26.2f && chicaPos_.y >= 9.0f && chicaPos_.y <= 17.3f) return 10; // CAM_7 Restrooms
    if (chicaPos_.x >= 29.7f && chicaPos_.y >= 17.3f) return 13; // CAM_10 Warehouse
    if (chicaPos_.x >= 21.4f && chicaPos_.y >= 24.6f) return 14; // CAM_11 Party & Maint
    if (chicaPos_.x >= 8.5f && chicaPos_.x <= 12.1f && chicaPos_.y >= 16.8f) {
        return (chicaPos_.y >= 24.0f) ? 4 : 3; // CAM_2B : CAM_2A
    }
    if (chicaPos_.x >= 17.9f && chicaPos_.x <= 21.5f && chicaPos_.y >= 16.8f) {
        return (chicaPos_.y >= 24.0f) ? 7 : 6; // CAM_4B : CAM_4A
    }
    if (chicaPos_.x >= 4.2f && chicaPos_.x <= 8.6f && chicaPos_.y >= 24.3f) return 5; // CAM_3 Supply Closet
    if (chicaPos_.y <= 3.6f) return 0; // CAM_1A Show Stage
    return 1; // CAM_1B Dining Area
}

AIUpdateEvents AnimatronicManager::update(float dt,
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
                                          std::mt19937& rng) {
    AIUpdateEvents ev;
    elapsedAi_ += dt;
    syncSharedStates(world);
    std::uniform_real_distribution<float> pitchDist(0.92f, 1.08f);

    if (powerOutage_) {
        audio.setReverseMusicBoxActive(false);
        audio.setFoxyRunningAudio(false, {0.f, 0.f, 0.f});
        audio.updateFreddlesAudio(false, {freddyPos_.x, 2.2f, freddyPos_.y}, dist2D(freddyPos_, playerPos));
        audio.stopFreddyLaugh();

        const float detectRange = 9.2f;
        const float kMinPlayerSep = 1.05f;
        const char* names[4] = {"NIGHTMARE FREDDY", "WITHERED BONNIE", "NIGHTMARE CHICA", "NIGHTMARE FOXY"};
        sf::Vector2f* positions[4] = {&freddyPos_, &bonniePos_, &chicaPos_, &foxyPos_};
        float* yaws[4] = {&freddyYaw_, &bonnieYaw_, &chicaYaw_, &foxyYaw_};
        float* cycles[4] = {&freddyWalkCycle_, &bonnieWalkCycle_, &chicaWalkCycle_, &foxyWalkCycle_};
        float* walkBlends[4] = {&freddyWalkBlend_, &bonnieWalkBlend_, &chicaWalkBlend_, &foxyWalkBlend_};
        float* chaseBlends[4] = {&freddyChaseBlend_, &bonnieChaseBlend_, &chicaChaseBlend_, &foxyChaseBlend_};
        float* stuckTimers[4] = {&freddyStuckTimer_, &bonnieStuckTimer_, &chicaStuckTimer_, &foxyStuckTimer_};
        const float patrolSpeeds[4] = {1.62f, 1.58f, 1.54f, 1.72f};

        for (int i = 0; i < 4; ++i) {
            sf::Vector2f& pos = *positions[i];
            float& yaw = *yaws[i];
            float dPlayer = dist2D(pos, playerPos);
            bool hasLos = !playerCrouching && (dPlayer <= detectRange) &&
                          world.hasLineOfSight(pos.x, pos.y, playerPos.x, playerPos.y);

            if (playerCrouching || !flashlightOn) {
                huntFlashReactTimer_[i] = 0.f;
            } else if (hasLos || huntFlashReactTimer_[i] > 0.f) {
                // Standing player with flashlight ON: 2.0s reaction window
                huntFlashReactTimer_[i] += dt;
                yaw = turnTowardsAngle(yaw, yawTowards(pos, playerPos), 210.f * dt);
                *walkBlends[i] = approach(*walkBlends[i], 0.f, 7.0f, dt);
                *chaseBlends[i] = approach(*chaseBlends[i], 0.f, 6.0f, dt);
                audio.updateAnimatronicWalkAudio(i, true, false, false, {pos.x, 1.4f, pos.y});
                if (huntFlashReactTimer_[i] >= 2.0f) {
                    ev.killerName = names[i];
                    ev.killerModelIndex = i;
                    return ev;
                }
                continue;
            }

            if (dist2D(pos, huntPatrolGoal_[i]) < 1.35f) {
                huntPatrolGoal_[i] = pickDispersedSpot(i, pos, world, rng, 5.0f);
            }
            // If player is crouched/hidden directly in front of this animatronic, reroute away instead of pushing in place
            if (dPlayer < 2.25f) {
                sf::Vector2f toPlayer{playerPos.x - pos.x, playerPos.y - pos.y};
                sf::Vector2f toGoal{huntPatrolGoal_[i].x - pos.x, huntPatrolGoal_[i].y - pos.y};
                float dp = (toPlayer.x * toGoal.x + toPlayer.y * toGoal.y);
                if (dp > 0.f || dPlayer < 1.35f || dist2D(huntPatrolGoal_[i], playerPos) < 3.5f) {
                    sf::Vector2f reroute = pickDispersedSpot(i, pos, world, rng, 5.5f);
                    if (dist2D(reroute, playerPos) > 3.5f) {
                        huntPatrolGoal_[i] = reroute;
                    }
                }
            }
            sf::Vector2f nextWp = world.nextNavTarget(pos, huntPatrolGoal_[i], kAnimCollisionRadius);
            sf::Vector2f prevPos = pos;
            bool movedOk = moveWithCrowdAvoidance(i, pos, yaw, nextWp, patrolSpeeds[i], dt, world, rng, true, &huntPatrolGoal_[i], false);

            // Keep tight physical clearance from player without creating a hallway-blocking forcefield
            float postDist = dist2D(pos, playerPos);
            if (postDist < kMinPlayerSep && postDist > 1e-4f) {
                float push = kMinPlayerSep - postDist;
                pos.x += ((pos.x - playerPos.x) / postDist) * push;
                pos.y += ((pos.y - playerPos.y) / postDist) * push;
                world.resolveCollision(pos.x, pos.y, kAnimCollisionRadius);
            }

            bool oscStuck = recoverIfStuck(i, pos, huntPatrolGoal_[i], true, dt, world, playerPos, true, rng);
            if (oscStuck && dist2D(huntPatrolGoal_[i], playerPos) < 3.5f) {
                sf::Vector2f reroute = pickDispersedSpot(i, pos, world, rng, 5.5f);
                if (dist2D(reroute, playerPos) > 3.5f) {
                    huntPatrolGoal_[i] = reroute;
                }
            }
            float moved = dist2D(prevPos, pos);
            float actualSpeed = moved / std::max(dt, 1e-4f);
            bool actuallyMoved = movedOk && !oscStuck && (actualSpeed > 0.25f);
            if (actuallyMoved) {
                *cycles[i] += moved * 2.8f;
                *stuckTimers[i] = 0.f;
                *walkBlends[i] = approach(*walkBlends[i], 1.f, 6.5f, dt);
            } else {
                *stuckTimers[i] += dt;
                *walkBlends[i] = approach(*walkBlends[i], 0.f, 6.5f, dt);
                if (*stuckTimers[i] > 0.75f) {
                    *stuckTimers[i] = 0.f;
                    crowdDodgeDir_[i] = -crowdDodgeDir_[i];
                    huntPatrolGoal_[i] = pickDispersedSpot(i, pos, world, rng, 5.0f);
                }
            }
            *chaseBlends[i] = approach(*chaseBlends[i], 0.f, 6.0f, dt);
            audio.updateAnimatronicWalkAudio(i, true, actuallyMoved, false, {pos.x, 1.4f, pos.y});
        }

        separateAnimatronics(world);
        return ev;
    }

    sf::Vector2f prePos[4] = {freddyPos_, bonniePos_, chicaPos_, foxyPos_};
    const auto& worldDoors = world.getDoors();
    bool leftDoorClosedNow  = (!worldDoors.empty() && worldDoors[0].closed && !powerOutage_);
    bool rightDoorClosedNow = (worldDoors.size() > 1 && worldDoors[1].closed && !powerOutage_);

    int activeHighThreats = 0;
    if (isFreddyActive()) ++activeHighThreats;
    if (bonnieStage_ == BonnieStage::Stage4_ExtremeCloseUp ||
        bonnieStage_ == BonnieStage::Stage4_FlickerWarning ||
        bonnieStage_ == BonnieStage::ActiveHunt) ++activeHighThreats;
    if (chicaState_ == ChicaState::AggressivePursuit ||
        chicaState_ == ChicaState::Hunting ||
        chicaState_ == ChicaState::Alerted) ++activeHighThreats;
    if (foxyStage_ == FoxyStage::Stage4_FinalReady ||
        foxyStage_ == FoxyStage::Stage4_AttackLeftDoor ||
        foxyStage_ == FoxyStage::Stage4_OfficeSearch) ++activeHighThreats;

    float nearestActiveDist = 99.f;
    sf::Vector2f nearestBreathPos{15.f, 20.f};
    bool hasBreathSource = false;
    auto considerThreatPos = [&](bool isAct, sf::Vector2f p) {
        if (!isAct) return;
        float d = dist2D(p, playerPos);
        if (d < nearestActiveDist) {
            nearestActiveDist = d;
            nearestBreathPos = p;
            hasBreathSource = true;
        }
    };
    considerThreatPos(isFreddyActive(), freddyPos_);
    considerThreatPos(bonnieStage_ == BonnieStage::ActiveHunt || bonnieStage_ == BonnieStage::Stage4_ExtremeCloseUp || bonnieStage_ == BonnieStage::Stage4_FlickerWarning, bonniePos_);
    considerThreatPos(chicaState_ != ChicaState::InKitchen || director_.isAnimatronicActive(2, currentHour), chicaPos_);
    considerThreatPos(foxyStage_ == FoxyStage::Stage4_AttackLeftDoor || foxyStage_ == FoxyStage::Stage4_OfficeSearch, foxyPos_);

    director_.update(dt, currentHour, nearestActiveDist, activeHighThreats, powerOutage_, playerCrouching, cameraOpen);
    // Sync dynamic hourly-escalated AI levels from AIDirector (Custom Night stays strictly fixed)
    {
        int prevFreddyAi = activeDiff_.freddy;
        activeDiff_.freddy = director_.getEffectiveLevel(0);
        activeDiff_.bonnie = director_.getEffectiveLevel(1);
        activeDiff_.chica  = director_.getEffectiveLevel(2);
        activeDiff_.foxy   = director_.getEffectiveLevel(3);
        if (activeDiff_.freddy > prevFreddyAi && freddyState_ == FreddyState::StageCountdown) {
            float newCap = computeFreddyStageCountdown(activeDiff_.freddy);
            if (freddyStageCountdown_ > newCap) {
                freddyStageCountdown_ = newCap;
            }
        }
    }
    audio.updateAnimatronicBreathing3D(hasBreathSource && nearestActiveDist < 7.2f, {nearestBreathPos.x, 1.65f, nearestBreathPos.y}, nearestActiveDist);

    // ---------------------------------------------------------
    // 1. FREDDY - MAIN STAGE COUNTDOWN, CAMERA STALL, RIGHT DOOR ATTACK, SUPPORT & FREE ROAM
    // ---------------------------------------------------------
    (void)playerPitchDeg;
    (void)playerEyeHeight;
    bool freddyMoving = false;
    bool freddyFreddlesActive = false;
    if (freddyLaughAnimTimer_ > 0.f) {
        freddyLaughAnimTimer_ = std::max(0.f, freddyLaughAnimTimer_ - dt);
    }

    const sf::Vector2f kMainStagePos{16.0f, 2.0f};
    const sf::Vector2f kMainStageFront{16.0f, 4.7f};
    const sf::Vector2f kRightDoorSpot{18.55f, 28.30f};
    const float freddyAiNorm = static_cast<float>(std::clamp(activeDiff_.freddy, 0, 20)) / 20.f;
    const bool playerInOffice = (playerPos.x >= 11.9f && playerPos.x <= 18.1f &&
                                 playerPos.y >= 24.6f && playerPos.y <= 31.9f);

    // 3-Second Flashlight Defense Rule when encountering Freddy outside Security Office
    // Anti-exploit: slow decay (-0.35/s) prevents infinite flashlight-flicker resets.
    auto processFreddyFlashlightRule = [&](bool& outKilled) -> bool {
        outKilled = false;
        float dPlayer = dist2D(freddyPos_, playerPos);
        bool hasLos = !playerInOffice && (dPlayer < 12.5f) &&
                      world.hasLineOfSight(freddyPos_.x, freddyPos_.y, playerPos.x, playerPos.y);
        if (hasLos && flashlightOn) {
            freddyFlashAlertActive_ = true;
            freddyFlashOffHoldTimer_ = 0.f;
            freddyFlashAlertTimer_ += dt;
            freddyYaw_ = turnTowardsAngle(freddyYaw_, yawTowards(freddyPos_, playerPos), 235.f * dt);
            if (freddyFlashAlertTimer_ >= kFreddyFlashlightGraceSec && !freddyJumpscareTriggered_) {
                freddyJumpscareTriggered_ = true;
                freddyState_ = FreddyState::Jumpscare;
                audio.updateFreddlesAudio(false, {freddyPos_.x, 2.2f, freddyPos_.y}, dPlayer);
                audio.stopFreddyLaugh();
                ev.killerName = "NIGHTMARE FREDDY";
                ev.killerModelIndex = 0;
                outKilled = true;
            }
            return true;
        }
        if (freddyFlashAlertActive_) {
            freddyFlashAlertTimer_ = std::max(0.f, freddyFlashAlertTimer_ - 0.35f * dt);
            freddyFlashOffHoldTimer_ += dt;
            freddyYaw_ = turnTowardsAngle(freddyYaw_, yawTowards(freddyPos_, playerPos), 120.f * dt);
            if (freddyFlashOffHoldTimer_ >= 1.45f || (!hasLos && freddyFlashAlertTimer_ <= 0.01f)) {
                freddyFlashAlertActive_ = false;
                freddyFlashAlertTimer_ = 0.f;
                freddyFlashOffHoldTimer_ = 0.f;
                if (freddyState_ == FreddyState::FreeRoam) {
                    freddyGoal_ = pickDispersedSpot(0, playerPos, world, rng, 7.5f);
                }
                return false;
            }
            return true;
        }
        freddyFlashAlertTimer_ = std::max(0.f, freddyFlashAlertTimer_ - 0.50f * dt);
        return false;
    };

    auto targetPosForSupport = [&](int tIdx) -> sf::Vector2f {
        if (tIdx == 1) return bonniePos_;
        if (tIdx == 2) return chicaPos_;
        if (tIdx == 3) return foxyPos_;
        return {16.0f, 10.0f};
    };

    auto pickMainRoomSpot = [&]() -> sf::Vector2f {
        static const std::array<sf::Vector2f, 4> kMainRoomAnchors = {{
            {16.0f, 9.7f}, {12.9f, 9.7f}, {19.1f, 9.7f}, {16.0f, 4.7f}
        }};
        const sf::Vector2f peers[3] = {bonniePos_, chicaPos_, foxyPos_};
        sf::Vector2f best = kMainRoomAnchors[0];
        float bestScore = -1e9f;
        std::uniform_real_distribution<float> jitter(0.f, 1.8f);
        for (const auto& c : kMainRoomAnchors) {
            if (!world.isPositionClear(c, kAnimCollisionRadius)) continue;
            float minPeer = 20.f;
            for (const auto& p : peers) minPeer = std::min(minPeer, dist2D(c, p));
            float score = std::min(minPeer, 10.f) + jitter(rng);
            if (score > bestScore) {
                bestScore = score;
                best = c;
            }
        }
        return best;
    };

    auto beginFreddyReturnToMainRoom = [&]() {
        releaseAttackReservations(0);
        freddySupportTarget_ = -1;
        freddyFlashAlertActive_ = false;
        freddyFlashAlertTimer_ = 0.f;
        freddyFlashOffHoldTimer_ = 0.f;
        freddyOffStage_ = true;
        freddyY_ = 0.0f;
        freddyState_ = FreddyState::ReturningToMainRoom;
        freddyGoal_ = pickMainRoomSpot();
        freddyBehaviorTimer_ = 24.0f;
        freddyStuckTimer_ = 0.f;
    };

    if (activeDiff_.freddy <= 0) {
        // AI Level 0: Freddy remains peacefully on Main Stage — no countdown, no descent, no support, no attack
        freddyState_ = FreddyState::Inactive;
        freddyOffStage_ = false;
        freddyPos_ = kMainStagePos;
        freddyY_ = 0.48f;
        freddyYaw_ = turnTowardsAngle(freddyYaw_, 0.f, 90.f * dt);
        freddyStageCountdown_ = computeFreddyStageCountdown(0);
        freddyStageStallAccum_ = 0.f;
        freddyMoveAttemptTimer_ = kFreddyMoveAttemptInterval;
        freddyFlashAlertActive_ = false;
        freddyFlashAlertTimer_ = 0.f;
    } else if (freddyState_ == FreddyState::Inactive || freddyState_ == FreddyState::IdleOnStage) {
        freddyOffStage_ = false;
        freddyPos_ = kMainStagePos;
        freddyY_ = 0.48f;
        freddyYaw_ = turnTowardsAngle(freddyYaw_, 0.f, 90.f * dt);
        if (director_.isAnimatronicActive(0, currentHour)) {
            freddyState_ = FreddyState::StageCountdown;
            freddyStageCountdown_ = computeFreddyStageCountdown(activeDiff_.freddy);
            freddyStageStallAccum_ = 0.f;
            freddyMoveAttemptTimer_ = kFreddyMoveAttemptInterval;
        } else {
            freddyState_ = FreddyState::IdleOnStage;
        }
    } else if (freddyState_ == FreddyState::StageCountdown) {
        // Hidden internal AI-scaled stage countdown (AI 1 -> 60s, AI 10 -> 34s, AI 20 -> 15s; ZERO UI display)
        freddyPos_ = kMainStagePos;
        freddyY_ = 0.48f;
        freddyYaw_ = turnTowardsAngle(freddyYaw_, 0.f, 90.f * dt);

        const bool watchingMainStage = cameraOpen && (currentCamIdx == 0);
        float timerRate = 1.0f;
        if (watchingMainStage) {
            if (freddyStageStallAccum_ < kFreddyMaxFullStallSec) {
                freddyStageStallAccum_ += dt;
                timerRate = 0.0f; // Complete pause while actively watching Freddy on CAM 1A
            } else {
                timerRate = kFreddyFatigueStallRate; // Anti-infinite-stall fatigue
            }
        } else if (cameraOpen) {
            freddyStageStallAccum_ = std::max(0.f, freddyStageStallAccum_ - dt * 0.65f);
            timerRate = kFreddyOtherCamSlowRate; // Slowed while watching other cameras
        } else {
            freddyStageStallAccum_ = std::max(0.f, freddyStageStallAccum_ - dt);
            timerRate = 1.0f; // Normal speed when camera monitor is closed
        }

        freddyStageCountdown_ = std::max(0.f, freddyStageCountdown_ - dt * timerRate);
        if (freddyStageCountdown_ <= 0.f) {
            freddyState_ = FreddyState::MovementOpportunity;
            freddyMoveAttemptTimer_ = kFreddyMoveAttemptInterval;
        }
    } else if (freddyState_ == FreddyState::MovementOpportunity) {
        // Dual-phase Movement Opportunity:
        // - Before first descent (!freddyOffStage_): waits on Show Stage, rolls every 5s -> DescendingStage
        // - After descent (freddyOffStage_): prowls Main Room, rolls after 4s cooldown (then every 5s) -> SelectingBehavior
        if (!freddyOffStage_) {
            freddyPos_ = kMainStagePos;
            freddyY_ = 0.48f;
            freddyYaw_ = turnTowardsAngle(freddyYaw_, 0.f, 90.f * dt);
        } else {
            freddyY_ = 0.0f;
            bool flashKilled = false;
            bool flashHolding = processFreddyFlashlightRule(flashKilled);
            if (flashKilled) return ev;
            if (!flashHolding) {
                freddyYaw_ = turnTowardsAngle(freddyYaw_, 0.f, 90.f * dt);
            }
        }

        freddyMoveAttemptTimer_ -= dt;
        if (freddyMoveAttemptTimer_ <= 0.f) {
            freddyMoveAttemptTimer_ += kFreddyMoveAttemptInterval;
            float nightMult = 0.72f + 0.08f * static_cast<float>(std::clamp(night, 1, 6));
            float successProb = std::clamp((0.08f + freddyAiNorm * 0.56f) * nightMult, 0.08f, 0.78f);
            std::uniform_real_distribution<float> u01(0.f, 1.f);
            if (u01(rng) <= successProb) {
                if (!freddyOffStage_) {
                    freddyState_ = FreddyState::DescendingStage;
                    freddyDescentT_ = 0.f;
                    freddyStepStartPos_ = freddyPos_;
                    freddyJumpscareTriggered_ = false;
                } else {
                    freddyState_ = FreddyState::SelectingBehavior;
                }
            }
        }
    } else if (freddyState_ == FreddyState::DescendingStage) {
        // Weighted physical step-down from Show Stage (y=0.48 -> 0.00); once down, Freddy stays off-stage permanently!
        constexpr float kDescentDur = 1.55f;
        sf::Vector2f prevPos = freddyPos_;
        freddyDescentT_ = std::min(1.0f, freddyDescentT_ + dt / kDescentDur);
        float t = freddyDescentT_;
        float smoothZ = kMainStagePos.y + (kMainStageFront.y - kMainStagePos.y) * t;
        float smoothX = kMainStagePos.x + std::sin(t * kPi) * 0.58f;
        freddyPos_ = {smoothX, smoothZ};

        if (t <= 0.45f) {
            freddyY_ = 0.48f;
        } else if (t >= 0.75f) {
            freddyY_ = 0.0f;
        } else {
            float u = (t - 0.45f) / 0.30f;
            float s = u * u * (3.f - 2.f * u);
            freddyY_ = 0.48f * (1.f - s);
        }

        float moved = dist2D(prevPos, freddyPos_);
        if (moved > 0.001f) {
            freddyYaw_ = turnTowardsAngle(freddyYaw_, yawTowards(prevPos, freddyPos_), 180.f * dt);
            freddyWalkCycle_ += moved * 3.1f;
            freddyMoving = true;
        }

        if (freddyDescentT_ >= 1.0f) {
            freddyPos_ = kMainStageFront;
            freddyY_ = 0.0f;
            freddyOffStage_ = true; // Permanently off-stage for this night!
            world.resolveCollision(freddyPos_.x, freddyPos_.y, kAnimCollisionRadius);
            audio.playFreddyLaugh3D({freddyPos_.x, 2.65f, freddyPos_.y}, 0.98f);
            freddyLaughAnimTimer_ = 2.6f;
            director_.notifyMajorEvent(0);
            freddyState_ = FreddyState::SelectingBehavior;
        }
    } else if (freddyState_ == FreddyState::SelectingBehavior) {
        // Permanent off-stage threat freely chooses ONE behavior: Right Door Attack, Support (Stage 4), or Free Roam
        freddyY_ = 0.0f;
        freddyOffStage_ = true;
        int eligibleCount = 0;
        for (int id : {1, 2, 3}) {
            if (isTargetEligibleForSupport(id)) ++eligibleCount;
        }

        float wRightDoor = (1.15f + freddyAiNorm * 0.55f) * (rightDoorClosedNow ? 0.58f : 1.0f) * (playerInOffice ? 1.12f : 0.65f);
        float wSupport   = (eligibleCount > 0) ? (1.20f + static_cast<float>(eligibleCount) * 0.16f) : 0.f;
        float wFreeRoam  = 0.90f + (playerInOffice ? 0.f : 0.65f);

        // Controlled unpredictability: penalize repeating the exact same mode back-to-back
        if (freddyLastBehavior_ == 0) wRightDoor *= 0.42f;
        else if (freddyLastBehavior_ == 1) wSupport *= 0.42f;
        else if (freddyLastBehavior_ == 2) wFreeRoam *= 0.42f;

        float totalW = wRightDoor + wSupport + wFreeRoam;
        std::uniform_real_distribution<float> pick(0.f, totalW);
        float r = pick(rng);

        freddyFlashAlertActive_ = false;
        freddyFlashAlertTimer_ = 0.f;
        freddyFlashOffHoldTimer_ = 0.f;

        if ((r -= wRightDoor) <= 0.f) {
            freddyLastBehavior_ = 0;
            freddyState_ = FreddyState::RightDoorAttack;
            freddyGoal_ = kRightDoorSpot;
            freddyBehaviorTimer_ = 28.0f;
            freddyStuckTimer_ = 0.f;
        } else if (wSupport > 0.f && (r -= wSupport) <= 0.f) {
            freddyLastBehavior_ = 1;
            freddyState_ = FreddyState::SupportTargetSelection;
        } else {
            freddyLastBehavior_ = 2;
            freddyState_ = FreddyState::FreeRoam;
            freddyGoal_ = pickDispersedSpot(0, freddyPos_, world, rng, 5.5f);
            std::uniform_real_distribution<float> roamDur(15.0f, 23.0f);
            freddyBehaviorTimer_ = roamDur(rng);
            freddyStuckTimer_ = 0.f;
        }
    } else if (freddyState_ == FreddyState::RightDoorAttack || freddyState_ == FreddyState::RightDoorWarning) {
        freddyY_ = 0.0f;
        acquireAttackReservation(0, AttackZone::RightDoor, 14.0f);
        freddyBehaviorTimer_ -= dt;

        bool flashKilled = false;
        bool flashHolding = processFreddyFlashlightRule(flashKilled);
        if (flashKilled) return ev;

        float dDoor = dist2D(freddyPos_, kRightDoorSpot);
        if (dDoor < 11.5f) {
            freddyState_ = FreddyState::RightDoorWarning;
            freddyFreddlesActive = true;
        }

        if (!flashHolding) {
            const bool atRightDoor = (dDoor <= 1.65f) ||
                                     (freddyPos_.x >= 17.5f && freddyPos_.x <= 20.6f && std::abs(freddyPos_.y - 28.3f) < 1.85f);
            if (atRightDoor) {
                if (rightDoorClosedNow) {
                    releaseAttackReservations(0);
                    freddyFreddlesActive = false;
                    freddyState_ = FreddyState::RightDoorDefended;
                    freddyBehaviorTimer_ = 1.25f;
                    ev.doorSlamShake = true;
                    if (worldDoors.size() > 1) {
                        audio.play3D("door_slam", AudioBus::Animatronic, {worldDoors[1].x, 1.8f, worldDoors[1].z}, 96.f, 0.82f);
                    }
                } else {
                    freddyState_ = FreddyState::RightDoorFailed;
                    freddyBehaviorTimer_ = 3.2f;
                    freddyGoal_ = playerInOffice ? playerPos : sf::Vector2f{15.5f, 28.3f};
                    freddyFreddlesActive = true;
                }
            } else if (freddyBehaviorTimer_ <= 0.f) {
                freddyFreddlesActive = false;
                beginFreddyReturnToMainRoom();
            } else {
                freddyGoal_ = kRightDoorSpot;
                sf::Vector2f nextWp = world.nextNavTarget(freddyPos_, freddyGoal_, kAnimCollisionRadius);
                float speed = 2.15f + freddyAiNorm * 0.95f;
                sf::Vector2f prevPos = freddyPos_;
                bool movedOk = moveWithCrowdAvoidance(0, freddyPos_, freddyYaw_, nextWp, speed, dt, world, rng, false, &freddyGoal_, true);
                float moved = dist2D(prevPos, freddyPos_);
                if (movedOk && moved > 0.002f) {
                    freddyWalkCycle_ += moved * 2.95f;
                    freddyMoving = true;
                    freddyStuckTimer_ = 0.f;
                } else {
                    freddyStuckTimer_ += dt;
                    if (freddyStuckTimer_ > 1.2f) {
                        freddyStuckTimer_ = 0.f;
                        recoverIfStuck(0, freddyPos_, freddyGoal_, true, dt, world, playerPos, false, rng);
                    }
                }
            }
        }
    } else if (freddyState_ == FreddyState::RightDoorDefended) {
        freddyY_ = 0.0f;
        freddyYaw_ = turnTowardsAngle(freddyYaw_, -90.f, 180.f * dt);
        freddyBehaviorTimer_ -= dt;
        if (freddyBehaviorTimer_ <= 0.f) {
            // After completing a Right Door attack attempt, return to Main Room -> 4s cooldown -> Movement Opportunity
            beginFreddyReturnToMainRoom();
        }
    } else if (freddyState_ == FreddyState::RightDoorFailed) {
        freddyY_ = 0.0f;
        freddyFreddlesActive = true;
        // Last-moment fair defense if Right Door closes before Freddy crosses threshold
        if (rightDoorClosedNow && freddyPos_.x > 17.75f) {
            releaseAttackReservations(0);
            freddyFreddlesActive = false;
            freddyState_ = FreddyState::RightDoorDefended;
            freddyBehaviorTimer_ = 1.25f;
            ev.doorSlamShake = true;
            if (worldDoors.size() > 1) {
                audio.play3D("door_slam", AudioBus::Animatronic, {worldDoors[1].x, 1.8f, worldDoors[1].z}, 96.f, 0.82f);
            }
        } else {
            freddyGoal_ = playerInOffice ? playerPos : sf::Vector2f{15.5f, 28.3f};
            sf::Vector2f nextWp = world.nextNavTarget(freddyPos_, freddyGoal_, kAnimCollisionRadius);
            float speed = 2.65f + freddyAiNorm * 0.85f;
            sf::Vector2f prevPos = freddyPos_;
            bool movedOk = moveWithCrowdAvoidance(0, freddyPos_, freddyYaw_, nextWp, speed, dt, world, rng, false, &freddyGoal_, true);
            float moved = dist2D(prevPos, freddyPos_);
            if (movedOk && moved > 0.002f) {
                freddyWalkCycle_ += moved * 3.0f;
                freddyMoving = true;
            }

            if (playerInOffice &&
                !freddyJumpscareTriggered_ &&
                (freddyPos_.x <= 17.45f || dist2D(freddyPos_, playerPos) < 2.25f)) {
                freddyJumpscareTriggered_ = true;
                freddyState_ = FreddyState::Jumpscare;
                audio.updateFreddlesAudio(false, {freddyPos_.x, 2.2f, freddyPos_.y}, dist2D(freddyPos_, playerPos));
                audio.stopFreddyLaugh();
                ev.killerName = "NIGHTMARE FREDDY";
                ev.killerModelIndex = 0;
                return ev;
            }

            if (!playerInOffice) {
                freddyBehaviorTimer_ -= dt;
                if (freddyBehaviorTimer_ <= 0.f) {
                    freddyFreddlesActive = false;
                    beginFreddyReturnToMainRoom();
                }
            }
        }
    } else if (freddyState_ == FreddyState::SupportTargetSelection) {
        freddyY_ = 0.0f;
        std::vector<int> eligible;
        for (int id : {1, 2, 3}) {
            if (isTargetEligibleForSupport(id)) eligible.push_back(id);
        }
        if (eligible.empty()) {
            // All targets already at Stage 4 / Chica roaming -> never teleport or loop, switch cleanly!
            freddyLastBehavior_ = 0;
            freddyState_ = FreddyState::RightDoorAttack;
            freddyGoal_ = kRightDoorSpot;
            freddyBehaviorTimer_ = 26.0f;
            freddyStuckTimer_ = 0.f;
        } else {
            std::uniform_int_distribution<size_t> pickT(0, eligible.size() - 1);
            freddySupportTarget_ = eligible[pickT(rng)];
            freddyState_ = FreddyState::TeleportingToSupport;
        }
    } else if (freddyState_ == FreddyState::TeleportingToSupport) {
        freddyY_ = 0.0f;
        sf::Vector2f tpSpot{};
        if (!isTargetEligibleForSupport(freddySupportTarget_) ||
            !findSupportTeleportSpot(freddySupportTarget_, world, playerPos, tpSpot)) {
            // Target already hit Stage 4 or no safe teleport spot exists -> cancel cleanly
            freddySupportTarget_ = -1;
            freddyLastBehavior_ = 2;
            freddyState_ = FreddyState::FreeRoam;
            freddyGoal_ = pickDispersedSpot(0, freddyPos_, world, rng, 5.5f);
            freddyBehaviorTimer_ = 16.0f;
        } else {
            freddyPos_ = tpSpot;
            freddyY_ = 0.0f;
            freddyYaw_ = yawTowards(freddyPos_, targetPosForSupport(freddySupportTarget_));
            audio.updateFreddlesAudio(false, {freddyPos_.x, 2.2f, freddyPos_.y}, dist2D(freddyPos_, playerPos));
            audio.playFreddyLaugh3D({freddyPos_.x, 2.65f, freddyPos_.y}, 0.96f);
            freddySupportTimer_ = 3.1f;
            freddyLaughAnimTimer_ = 3.1f;
            freddyState_ = FreddyState::SupportLaugh;
        }
    } else if (freddyState_ == FreddyState::SupportLaugh) {
        freddyY_ = 0.0f;
        audio.updateFreddyLaughPos({freddyPos_.x, 2.65f, freddyPos_.y});

        bool flashKilled = false;
        bool flashHolding = processFreddyFlashlightRule(flashKilled);
        if (flashKilled) return ev;

        if (!flashHolding) {
            freddyYaw_ = turnTowardsAngle(freddyYaw_, yawTowards(freddyPos_, targetPosForSupport(freddySupportTarget_)), 140.f * dt);
        }
        freddySupportTimer_ -= dt;
        if (freddySupportTimer_ <= 0.f) {
            freddyState_ = FreddyState::SupportActivation;
        }
    } else if (freddyState_ == FreddyState::SupportActivation) {
        freddyY_ = 0.0f;
        // Re-verify target eligibility so we NEVER trigger duplicate Stage 4 or re-release Chica
        if (freddySupportTarget_ == 1 && isTargetEligibleForSupport(1)) {
            // Push Bonnie directly to Stage 4 (Extreme Close-Up) ready for CAM 5 Shock!
            bonnieStage_ = BonnieStage::Stage4_ExtremeCloseUp;
            bonnieStageTargetPos_ = {4.28f, 6.58f};
            bonnieStageTimer_ = std::max(8.f, 18.f - activeDiff_.bonnie * 0.45f);
        } else if (freddySupportTarget_ == 2 && isTargetEligibleForSupport(2)) {
            // Smoothly release Chica from Kitchen into Roaming while keeping Music Box intact
            chicaActiveBlend_ = 1.0f;
            chicaState_ = ChicaState::Roaming;
            chicaGoal_ = pickDispersedSpot(2, chicaPos_, world, rng, 5.5f);
            chicaRoamTimer_ = 28.f;
            chicaAlertTimer_ = 0.f;
            chicaWatchTimer_ = 0.f;
        } else if (freddySupportTarget_ == 3 && isTargetEligibleForSupport(3)) {
            // Push Foxy directly to Stage 4 (Final Ready); curtains open smoothly via WorldMap::update (never clips!)
            transitionFoxyStage(FoxyStage::Stage4_FinalReady);
            foxyStageTargetPos_ = {5.12f, 12.9f};
            foxyStageTimer_ = std::max(5.5f, 14.f - activeDiff_.foxy * 0.35f);
        }
        beginFreddyReturnToMainRoom();
    } else if (freddyState_ == FreddyState::FreeRoam) {
        freddyY_ = 0.0f;
        bool flashKilled = false;
        bool flashHolding = processFreddyFlashlightRule(flashKilled);
        if (flashKilled) return ev;

        if (!flashHolding) {
            freddyBehaviorTimer_ -= dt;
            if (freddyBehaviorTimer_ <= 0.f) {
                beginFreddyReturnToMainRoom();
            } else {
                if (dist2D(freddyPos_, freddyGoal_) < 1.35f) {
                    freddyGoal_ = pickDispersedSpot(0, freddyPos_, world, rng, 5.5f);
                }
                sf::Vector2f nextWp = world.nextNavTarget(freddyPos_, freddyGoal_, kAnimCollisionRadius);
                float speed = 1.85f + freddyAiNorm * 0.62f;
                sf::Vector2f prevPos = freddyPos_;
                bool movedOk = moveWithCrowdAvoidance(0, freddyPos_, freddyYaw_, nextWp, speed, dt, world, rng, true, &freddyGoal_, false);
                float moved = dist2D(prevPos, freddyPos_);
                if (movedOk && moved > 0.002f) {
                    freddyWalkCycle_ += moved * 2.85f;
                    freddyMoving = true;
                    freddyStuckTimer_ = 0.f;
                } else {
                    freddyStuckTimer_ += dt;
                    if (freddyStuckTimer_ > 0.90f) {
                        freddyStuckTimer_ = 0.f;
                        freddyGoal_ = pickDispersedSpot(0, freddyPos_, world, rng, 4.5f);
                    }
                }
            }
        }
    } else if (freddyState_ == FreddyState::ReturningToMainRoom) {
        freddyY_ = 0.0f;
        bool flashKilled = false;
        bool flashHolding = processFreddyFlashlightRule(flashKilled);
        if (flashKilled) return ev;

        if (!flashHolding) {
            freddyBehaviorTimer_ -= dt;
            const bool arrivedMainRoom = (dist2D(freddyPos_, freddyGoal_) < 1.15f) ||
                                         (world.getRoomName(freddyPos_) == "Dining Area" && dist2D(freddyPos_, freddyGoal_) < 2.2f);
            if (arrivedMainRoom) {
                freddyState_ = FreddyState::Cooldown;
                freddyCooldownTimer_ = kFreddyMainRoomCooldownSec; // Wait exact 4.0s in Main Room before Movement Opportunity
            } else if (freddyBehaviorTimer_ <= 0.f &&
                       !(cameraOpen && currentCamIdx == 1) &&
                       !world.hasLineOfSight(freddyPos_.x, freddyPos_.y, playerPos.x, playerPos.y)) {
                freddyPos_ = pickMainRoomSpot();
                freddyY_ = 0.0f;
                freddyState_ = FreddyState::Cooldown;
                freddyCooldownTimer_ = kFreddyMainRoomCooldownSec;
            } else {
                sf::Vector2f nextWp = world.nextNavTarget(freddyPos_, freddyGoal_, kAnimCollisionRadius);
                float speed = 2.05f + freddyAiNorm * 0.65f;
                sf::Vector2f prevPos = freddyPos_;
                bool movedOk = moveWithCrowdAvoidance(0, freddyPos_, freddyYaw_, nextWp, speed, dt, world, rng, false, &freddyGoal_, true);
                float moved = dist2D(prevPos, freddyPos_);
                if (movedOk && moved > 0.002f) {
                    freddyWalkCycle_ += moved * 2.9f;
                    freddyMoving = true;
                }
            }
        }
    } else if (freddyState_ == FreddyState::Cooldown) {
        // Wait 4.0s in Main Room (Dining Area), then immediately open Movement Opportunity!
        freddyY_ = 0.0f;
        bool flashKilled = false;
        bool flashHolding = processFreddyFlashlightRule(flashKilled);
        if (flashKilled) return ev;

        if (!flashHolding) {
            freddyYaw_ = turnTowardsAngle(freddyYaw_, 0.f, 95.f * dt);
            freddyCooldownTimer_ -= dt;
            if (freddyCooldownTimer_ <= 0.f) {
                freddyCooldownTimer_ = 0.f;
                freddyState_ = FreddyState::MovementOpportunity;
                freddyMoveAttemptTimer_ = 0.f; // Trigger first Movement Opportunity right at 4.0s!
            }
        }
    }

    freddyWalkBlend_ = approach(freddyWalkBlend_, freddyMoving ? 1.f : 0.f, 7.0f, dt);
    freddyChaseBlend_ = approach(freddyChaseBlend_,
        (freddyState_ == FreddyState::RightDoorAttack ||
         freddyState_ == FreddyState::RightDoorWarning ||
         freddyState_ == FreddyState::RightDoorFailed) ? 1.f : 0.f, 5.5f, dt);
    audio.updateFreddlesAudio(freddyFreddlesActive, {freddyPos_.x, 2.2f, freddyPos_.y}, dist2D(freddyPos_, playerPos));

    // ---------------------------------------------------------
    // 2. FOXY - SINGLE PERSISTENT INSTANCE CONTROLLER
    // ---------------------------------------------------------
    bool foxyIsRunning = false;
    bool foxyMoving = false;
    const bool foxyReturningHome = (foxyStage_ == FoxyStage::ReturningToCove ||
                                    foxyStage_ == FoxyStage::SteppingOntoStage);
    if (validateSingleFoxyInstance() &&
        (director_.isAnimatronicActive(3, currentHour) || powerOutage_ || foxyReturningHome ||
         foxyStage_ != FoxyStage::Stage1_CurtainsClosed)) {
        if (foxyStage_ == FoxyStage::Stage1_CurtainsClosed ||
            foxyStage_ == FoxyStage::Stage2_SlightlyOpen ||
            foxyStage_ == FoxyStage::Stage3_FullyOpen ||
            foxyStage_ == FoxyStage::Stage4_FinalReady) {
            OpportunityContext fxCtx;
            fxCtx.currentHour = currentHour;
            fxCtx.distToOffice = dist2D(foxyPos_, world.getOfficeCenter());
            fxCtx.crowdedNearby = (dist2D(foxyPos_, chicaPos_) < 6.0f || dist2D(foxyPos_, freddyPos_) < 6.0f);
            fxCtx.cameraWatched = cameraOpen && (currentCamIdx == 2); // CAM 1C Pirate Cove
            fxCtx.doorClosed = leftDoorClosedNow;
            fxCtx.isHighThreatAction = (foxyStage_ == FoxyStage::Stage3_FullyOpen || foxyStage_ == FoxyStage::Stage4_FinalReady);
            fxCtx.activeHighThreats = activeHighThreats;
            fxCtx.stateWeight = (foxyStage_ == FoxyStage::Stage4_FinalReady) ? 1.20f : 0.95f;
            if (director_.evaluateOpportunity(3, dt, fxCtx)) {
                std::uniform_real_distribution<float> jitter(-1.5f, 2.0f);
                float baseT = std::max(7.f, 32.f - activeDiff_.foxy * 1.10f);
                if (foxyStage_ == FoxyStage::Stage1_CurtainsClosed) {
                    transitionFoxyStage(FoxyStage::Stage2_SlightlyOpen);
                    foxyStageTargetPos_ = {3.35f, 12.9f}; // Planted cleanly on Pirate Cove stage planks (x in 1.7..3.9)
                    foxyStageTimer_ = baseT * 0.80f + jitter(rng);
                } else if (foxyStage_ == FoxyStage::Stage2_SlightlyOpen) {
                    transitionFoxyStage(FoxyStage::Stage3_FullyOpen);
                    foxyStageTargetPos_ = {4.42f, 12.9f}; // Stepped cleanly onto Pirate Cove floor just past 3.90 stage lip
                    foxyStageTimer_ = baseT * 0.70f + jitter(rng);
                } else if (foxyStage_ == FoxyStage::Stage3_FullyOpen) {
                    transitionFoxyStage(FoxyStage::Stage4_FinalReady);
                    foxyStageTargetPos_ = {4.98f, 12.9f}; // Grounded solidly on floor, coiled to bolt
                    foxyStageTimer_ = std::max(4.5f, baseT * 0.45f);
                } else if (foxyStage_ == FoxyStage::Stage4_FinalReady) {
                    // Only launch sprint when Pirate Cove curtains are physically passable (never clip curtains!)
                    if (world.isCurtainPassable()) {
                        transitionFoxyStage(FoxyStage::Stage4_AttackLeftDoor);
                        foxyY_ = 0.0f;
                        foxyFlashTimer_ = 0.f;
                        foxyBlockedOnce_ = false;
                    }
                }
            }

            // Smooth stage-to-stage movement inside Pirate Cove:
            // Do NOT collide against the solid wooden stage box (x=1.7..3.9) while Foxy is standing ON top of it!
            // Keep Foxy clamped inside Pirate Cove inner bounds (x=2.2..5.15, z=11.4..14.4) with exact ground elevation.
            float stageDist = dist2D(foxyPos_, foxyStageTargetPos_);
            if (stageDist > 0.025f) {
                float stepSpd = (foxyStage_ == FoxyStage::Stage4_FinalReady) ? 1.45f : 1.15f;
                sf::Vector2f prevF = foxyPos_;
                float step = std::min(stageDist, stepSpd * dt);
                foxyPos_.x += ((foxyStageTargetPos_.x - foxyPos_.x) / stageDist) * step;
                foxyPos_.y += ((foxyStageTargetPos_.y - foxyPos_.y) / stageDist) * step;
                foxyPos_.x = std::clamp(foxyPos_.x, 2.20f, 5.15f);
                foxyPos_.y = std::clamp(foxyPos_.y, 11.45f, 14.35f);
                if (foxyPos_.x >= 4.50f) {
                    world.resolveCollision(foxyPos_.x, foxyPos_.y, 0.54f);
                }
                float moved = dist2D(prevF, foxyPos_);
                if (moved > 0.001f) {
                    foxyWalkCycle_ += moved * 3.1f;
                    foxyMoving = true;
                }
            }
            foxyYaw_ = turnTowardsAngle(foxyYaw_, 90.f, 140.f * dt);
        } else if (foxyStage_ == FoxyStage::Stage4_AttackLeftDoor) {
            acquireAttackReservation(3, AttackZone::LeftDoor, 12.0f);
            const auto& doors = world.getDoors();
            bool leftDoorClosed = (!doors.empty() && doors[0].closed && !powerOutage_);

            if (leftDoorClosed && !foxyBlockedOnce_ &&
                foxyPos_.x >= 10.1f && foxyPos_.x <= 12.2f && std::abs(foxyPos_.y - 28.3f) < 2.2f) {
                foxyBlockedOnce_ = true;
                releaseAttackReservations(3);
                transitionFoxyStage(FoxyStage::ReturningToCove);
                ev.doorSlamShake = true;
                audio.play3D("door_slam", AudioBus::Animatronic, {doors[0].x, 1.8f, doors[0].z}, 95.f, 0.85f);
            } else if (!leftDoorClosed && foxyPos_.x >= 12.2f && std::abs(foxyPos_.y - 28.3f) < 2.8f) {
                releaseAttackReservations(3);
                acquireAttackReservation(3, AttackZone::Office, 10.0f);
                transitionFoxyStage(FoxyStage::Stage4_OfficeSearch);
                foxyGoal_ = playerPos;
                foxyFlashTimer_ = 0.f;
            } else if (foxyPos_.x < 5.75f && !world.isCurtainPassable()) {
                // Hold coiled lunge stance inside cove until curtain panels clear the exit
                foxyYaw_ = turnTowardsAngle(foxyYaw_, 90.f, 180.f * dt);
            } else {
                sf::Vector2f target = powerOutage_ ? playerPos : sf::Vector2f{11.5f, 28.3f};
                if (!leftDoorClosed && dist2D(foxyPos_, {11.5f, 28.3f}) < 1.2f) {
                    target = {13.0f, 28.3f};
                }
                foxyGoal_ = target;
                sf::Vector2f nextWp = (foxyPos_.x < 6.45f && std::abs(foxyPos_.y - 12.9f) < 1.6f)
                                    ? sf::Vector2f{6.9f, 12.9f}
                                    : world.nextNavTarget(foxyPos_, target, kAnimCollisionRadius);
                float runSpeed = 4.45f + activeDiff_.foxy * 0.06f;
                sf::Vector2f prevFoxy = foxyPos_;
                moveWithCrowdAvoidance(3, foxyPos_, foxyYaw_, nextWp, runSpeed, dt, world, rng, false, &foxyGoal_, true);
                float foxyMoved = dist2D(prevFoxy, foxyPos_);
                foxyWalkCycle_ += (foxyMoved > 0.002f) ? (foxyMoved * 2.85f) : 0.f;
                foxyIsRunning = (foxyMoved > 0.002f);
                foxyMoving = (foxyMoved > 0.002f);

                if (dist2D(foxyPos_, playerPos) < kAnimKillDist &&
                    world.hasLineOfSight(foxyPos_.x, foxyPos_.y, playerPos.x, playerPos.y)) {
                    audio.setFoxyRunningAudio(false, {0.f, 0.f, 0.f});
                    ev.killerName = "NIGHTMARE FOXY";
                    ev.killerModelIndex = 3;
                    return ev;
                }
            }
        } else if (foxyStage_ == FoxyStage::Stage4_OfficeSearch) {
            bool lit = flashlightOn && isLitByFlashlight(playerPos, playerYawDeg, foxyPos_, world, 13.0f);
            if (lit && !powerOutage_) {
                foxyFlashTimer_ += dt;
                foxyYaw_ = turnTowardsAngle(foxyYaw_, yawTowards(foxyPos_, playerPos), 240.f * dt);
                if (foxyFlashTimer_ >= kFlashRepelDuration) {
                    foxyFlashTimer_ = 0.f;
                    releaseAttackReservations(3);
                    transitionFoxyStage(FoxyStage::ReturningToCove);
                    ev.foxyRepelledCost25 = true;
                    audio.play3D("foxy_stun", AudioBus::Animatronic, {foxyPos_.x, 2.2f, foxyPos_.y}, 92.f, 1.0f);
                }
            } else if (foxyPos_.x < 5.75f && !world.isCurtainPassable()) {
                foxyYaw_ = turnTowardsAngle(foxyYaw_, 90.f, 180.f * dt);
            } else {
                foxyFlashTimer_ = 0.f;
                foxyMoving = true;
                bool seesPlayer = dist2D(foxyPos_, playerPos) < 14.0f &&
                                  world.hasLineOfSight(foxyPos_.x, foxyPos_.y, playerPos.x, playerPos.y);
                if (seesPlayer || powerOutage_) {
                    foxyGoal_ = playerPos;
                } else if (dist2D(foxyPos_, foxyGoal_) < 1.2f) {
                    foxyGoal_ = pickDispersedSpot(3, foxyPos_, world, rng, 4.5f);
                }
                sf::Vector2f nextWp = (foxyPos_.x < 6.45f && std::abs(foxyPos_.y - 12.9f) < 1.6f)
                                    ? sf::Vector2f{6.9f, 12.9f}
                                    : world.nextNavTarget(foxyPos_, foxyGoal_, kAnimCollisionRadius);
                float searchSpeed = seesPlayer ? 3.25f : 2.35f;
                sf::Vector2f prevFoxy = foxyPos_;
                bool movedOk = moveWithCrowdAvoidance(3, foxyPos_, foxyYaw_, nextWp, searchSpeed, dt, world, rng, !seesPlayer, &foxyGoal_, seesPlayer);
                float foxyMoved = dist2D(prevFoxy, foxyPos_);
                foxyMoving = movedOk && (foxyMoved > 0.002f);
                foxyWalkCycle_ += foxyMoving ? (foxyMoved * 2.9f) : 0.f;
            }

            if (dist2D(foxyPos_, playerPos) < kAnimKillDist &&
                world.hasLineOfSight(foxyPos_.x, foxyPos_.y, playerPos.x, playerPos.y)) {
                ev.killerName = "NIGHTMARE FOXY";
                ev.killerModelIndex = 3;
                return ev;
            }
        } else if (foxyStage_ == FoxyStage::ReturningToCove) {
            // Walk all the way back to Pirate Cove (runs even if Foxy's normal hour/AI is inactive!)
            foxyY_ = approach(foxyY_, 0.0f, 4.0f, dt);
            const sf::Vector2f stageApproach{4.75f, 12.9f}; // Cleanly clear of stage box (x=3.90 + r=0.74 = 4.64)
            foxyGoal_ = stageApproach;

            const bool insideCove = (foxyPos_.x <= 5.15f && foxyPos_.y >= 10.7f && foxyPos_.y <= 15.1f);
            if (insideCove || dist2D(foxyPos_, stageApproach) < 0.92f) {
                foxyStepStartPos_ = foxyPos_;
                transitionFoxyStage(FoxyStage::SteppingOntoStage);
                foxyStepT_ = 0.f;
                foxyReturnStuckTimer_ = 0.f;
            } else if (foxyPos_.x >= 5.55f && foxyPos_.x <= 7.05f &&
                       std::abs(foxyPos_.y - 12.9f) < 1.85f && !world.isCurtainPassable()) {
                // Wait briefly at Pirate Cove entrance while curtain opens (never clip closed curtains!)
                foxyYaw_ = turnTowardsAngle(foxyYaw_, 270.f, 180.f * dt);
            } else {
                sf::Vector2f nextWp;
                if (foxyPos_.x < 7.05f && std::abs(foxyPos_.y - 12.9f) < 1.05f && world.isCurtainPassable()) {
                    // Direct clean entry through the open Pirate Cove curtains to stageApproach
                    nextWp = (foxyPos_.x > 5.75f) ? sf::Vector2f{5.65f, 12.9f} : stageApproach;
                } else {
                    nextWp = world.nextNavTarget(foxyPos_, stageApproach, kAnimCollisionRadius);
                }

                sf::Vector2f prevFoxy = foxyPos_;
                bool movedOk = moveWithCrowdAvoidance(3, foxyPos_, foxyYaw_, nextWp, 3.35f, dt, world, rng, false, &foxyGoal_, true);
                float foxyMoved = dist2D(prevFoxy, foxyPos_);
                foxyMoving = movedOk && (foxyMoved > 0.002f);
                foxyWalkCycle_ += foxyMoving ? (foxyMoved * 2.9f) : 0.f;
                recoverIfStuck(3, foxyPos_, foxyGoal_, true, dt, world, playerPos, false, rng);

                if (foxyMoved > 0.008f) {
                    foxyReturnStuckTimer_ = 0.f;
                } else {
                    foxyReturnStuckTimer_ += dt;
                    // Fallback if Foxy gets trapped (e.g. player closes both Office doors on him after Power Outage)
                    bool seenClose = world.hasLineOfSight(foxyPos_.x, foxyPos_.y, playerPos.x, playerPos.y) &&
                                     dist2D(foxyPos_, playerPos) < 9.0f;
                    if ((foxyReturnStuckTimer_ >= 5.0f && !seenClose) || foxyReturnStuckTimer_ >= 9.5f) {
                        foxyPos_ = stageApproach;
                        foxyStepStartPos_ = stageApproach;
                        foxyReturnStuckTimer_ = 0.f;
                        transitionFoxyStage(FoxyStage::SteppingOntoStage);
                        foxyStepT_ = 0.f;
                    }
                }
            }
        } else if (foxyStage_ == FoxyStage::SteppingOntoStage) {
            foxyStepT_ = std::min(1.f, foxyStepT_ + dt / 1.15f);
            float s = foxyStepT_ * foxyStepT_ * (3.f - 2.f * foxyStepT_);
            foxyPos_.x = foxyStepStartPos_.x + (2.85f - foxyStepStartPos_.x) * s;
            foxyPos_.y = foxyStepStartPos_.y + (12.9f - foxyStepStartPos_.y) * s;
            foxyY_ = 0.35f * s + std::sin(foxyStepT_ * kPi) * 0.12f;
            foxyWalkCycle_ += dt * 7.5f;
            foxyYaw_ = -90.f + 180.f * s;
            foxyMoving = true;

            if (foxyStepT_ >= 1.f) {
                releaseAttackReservations(3);
                transitionFoxyStage(FoxyStage::Stage1_CurtainsClosed);
                foxyPos_ = {2.85f, 12.9f};
                foxyStageTargetPos_ = {2.85f, 12.9f};
                foxyY_ = 0.35f;
                foxyYaw_ = 90.f;
                foxyStageTimer_ = (activeDiff_.foxy == 0) ? 9999.f : std::max(10.f, 42.f - activeDiff_.foxy * 1.45f);
                foxyBlockedOnce_ = false;
                foxyReturnStuckTimer_ = 0.f;
            }
        }
    }

    // Expressive Foxy Stage 1..4 & Running Pose Controller (smoothly interpolated, zero snapping)
    float targetFoxyJaw = 18.f;
    float targetFoxyArmL = -10.f, targetFoxyArmR = -10.f;
    float targetFoxyElbowL = 18.f, targetFoxyElbowR = 18.f;
    float targetFoxySplayL = 4.f, targetFoxySplayR = 4.f;
    float targetFoxyLegLP = 0.f, targetFoxyLegRP = 0.f;
    float targetFoxyKneeL = 0.f, targetFoxyKneeR = 0.f;
    float targetFoxyTorsoP = 6.f, targetFoxyHeadP = 0.f, targetFoxyHeadY = 0.f, targetFoxyHeadR = 0.f;
    float targetFoxyShoulder = 0.f;
    float targetFoxyEye = 0.85f;
    float targetFoxyPoseBlend = foxyMoving ? 1.f : 0.f;

    // Intense randomized procedural Foxy spasm/twitch controller (scales sharply in Stages 3 & 4!)
    {
        float spasmIntensity = 0.f;
        float cdMin = 3.5f, cdMax = 7.0f;
        if (foxyStage_ == FoxyStage::Stage1_CurtainsClosed) {
            spasmIntensity = 0.14f; cdMin = 3.5f; cdMax = 7.0f;
        } else if (foxyStage_ == FoxyStage::Stage2_SlightlyOpen) {
            spasmIntensity = 0.42f; cdMin = 1.5f; cdMax = 3.4f;
        } else if (foxyStage_ == FoxyStage::Stage3_FullyOpen) {
            spasmIntensity = 0.92f; cdMin = 0.42f; cdMax = 1.30f;
        } else if (foxyStage_ == FoxyStage::Stage4_FinalReady) {
            spasmIntensity = 1.25f; cdMin = 0.16f; cdMax = 0.58f;
        } else if (foxyStage_ == FoxyStage::Stage4_AttackLeftDoor || foxyStage_ == FoxyStage::Stage4_OfficeSearch) {
            spasmIntensity = 0.55f; cdMin = 0.55f; cdMax = 1.45f;
        }

        if (foxySpasmTimer_ > 0.f) {
            foxySpasmTimer_ = std::max(0.f, foxySpasmTimer_ - dt);
        } else {
            foxySpasmHeadYaw_   = approach(foxySpasmHeadYaw_,   0.f, 24.f, dt);
            foxySpasmHeadPitch_ = approach(foxySpasmHeadPitch_, 0.f, 24.f, dt);
            foxySpasmHeadRoll_  = approach(foxySpasmHeadRoll_,  0.f, 24.f, dt);
            foxySpasmTorsoRoll_ = approach(foxySpasmTorsoRoll_, 0.f, 22.f, dt);
            foxySpasmArmL_      = approach(foxySpasmArmL_,      0.f, 22.f, dt);
            foxySpasmArmR_      = approach(foxySpasmArmR_,      0.f, 22.f, dt);
            foxySpasmJaw_       = approach(foxySpasmJaw_,       0.f, 22.f, dt);

            if (spasmIntensity > 0.05f) {
                foxySpasmCooldown_ -= dt;
                if (foxySpasmCooldown_ <= 0.f) {
                    std::uniform_real_distribution<float> u11(-1.f, 1.f);
                    std::uniform_real_distribution<float> u01(0.f, 1.f);
                    std::uniform_real_distribution<float> cdDist(cdMin, cdMax);
                    foxySpasmTimer_ = 0.06f + u01(rng) * (foxyStage_ == FoxyStage::Stage4_FinalReady ? 0.14f : 0.10f);
                    foxySpasmCooldown_ = cdDist(rng);
                    foxySpasmHeadYaw_   = u11(rng) * 20.f * spasmIntensity;
                    foxySpasmHeadPitch_ = u11(rng) * 14.f * spasmIntensity;
                    foxySpasmHeadRoll_  = u11(rng) * 18.f * spasmIntensity;
                    foxySpasmTorsoRoll_ = u11(rng) * 7.5f * spasmIntensity;
                    foxySpasmArmL_      = u11(rng) * 18.f * spasmIntensity;
                    foxySpasmArmR_      = u11(rng) * 20.f * spasmIntensity;
                    foxySpasmJaw_       = u01(rng) * 18.f * spasmIntensity;
                }
            }
        }
    }

    if (foxyStage_ == FoxyStage::Stage1_CurtainsClosed) {
        // STAGE 1 - RESTING / HIDDEN: quiet hunched lurking behind closed curtains
        foxyY_ = approach(foxyY_, 0.35f, 1.5f, dt);
        float idleBreath = std::sin(elapsedAi_ * 1.15f);
        targetFoxyJaw = 2.f + std::max(0.f, idleBreath) * 1.5f;
        targetFoxyArmL = 2.f + idleBreath * 1.5f;
        targetFoxyArmR = 2.f - idleBreath * 1.5f;
        targetFoxyElbowL = 14.f + idleBreath * 2.f;
        targetFoxyElbowR = 14.f - idleBreath * 2.f;
        targetFoxySplayL = 6.f;
        targetFoxySplayR = 6.f;
        targetFoxyTorsoP = 7.f + idleBreath * 1.2f;
        targetFoxyHeadP = 20.f + idleBreath * 1.8f;
        targetFoxyHeadY = -8.f + std::sin(elapsedAi_ * 0.55f) * 3.0f;
        targetFoxyHeadR = -3.f;
        targetFoxyShoulder = -2.f;
        targetFoxyEye = 0.08f;
    } else if (foxyStage_ == FoxyStage::Stage2_SlightlyOpen) {
        // STAGE 2 - PEEKING & STARING UP INTO BOOTH CAMERA: head craned up toward high inside-cove CAM 1C, hook gripping curtain
        foxyY_ = approach(foxyY_, 0.35f, 1.8f, dt);
        float watch = std::sin(elapsedAi_ * 1.65f);
        targetFoxyJaw = 12.f + std::abs(watch) * 4.f;
        targetFoxyArmL = -30.f + watch * 4.f;
        targetFoxyArmR = -22.f - watch * 3.f;
        targetFoxyElbowL = 38.f + watch * 4.f;
        targetFoxyElbowR = 32.f;
        targetFoxySplayL = 0.f;
        targetFoxySplayR = 2.f;
        targetFoxyTorsoP = 6.f + watch * 1.8f;
        targetFoxyHeadP = -21.f + std::cos(elapsedAi_ * 1.2f) * 2.5f; // Craning sharply upward into ceiling booth camera!
        targetFoxyHeadY = 24.f + std::sin(elapsedAi_ * 0.85f) * 5.5f;
        targetFoxyHeadR = 13.f + watch * 2.5f;
        targetFoxyShoulder = 4.f;
        targetFoxyEye = 0.54f;
    } else if (foxyStage_ == FoxyStage::Stage3_FullyOpen) {
        // STAGE 3 - STEPPING DOWN OFF STAGE & GRIPPING CURTAIN: exact ground-synced height (0.35m on planks -> 0.00m on floor)
        float targetY3 = (foxyPos_.x <= 3.85f) ? 0.35f
                       : (foxyPos_.x >= 4.22f) ? 0.0f
                       : (0.35f * (1.f - ((foxyPos_.x - 3.85f) / 0.37f)));
        foxyY_ = approach(foxyY_, targetY3, 8.0f, dt);
        float pullWave = std::sin(elapsedAi_ * 2.2f);
        float curtainProg = std::clamp(world.getCurtainOpenAnim() / 0.68f, 0.f, 1.f);
        targetFoxyJaw = 22.f + std::abs(pullWave) * 4.f;
        targetFoxyArmL = -48.f + pullWave * 5.0f; // Reaching out gripping curtain fold
        targetFoxyArmR = -38.f - pullWave * 4.5f; // Hook arm raised tense
        targetFoxyElbowL = 50.f + pullWave * 5.f;
        targetFoxyElbowR = 46.f - pullWave * 4.f;
        targetFoxySplayL = -10.f - curtainProg * 14.f;
        targetFoxySplayR = -8.f - curtainProg * 10.f;
        targetFoxyLegLP = -34.f; // Left foot stepping down forward off stage platform!
        targetFoxyLegRP = 18.f;  // Right foot anchored back on stage edge
        targetFoxyKneeL = 36.f;
        targetFoxyKneeR = 14.f;
        targetFoxyTorsoP = 19.f + pullWave * 2.0f;
        targetFoxyHeadP = -18.f; // Piercing upward stare into booth camera from aggressive lean
        targetFoxyHeadY = 16.f + pullWave * 5.f;
        targetFoxyHeadR = -11.f;
        targetFoxyShoulder = 8.f;
        targetFoxyEye = 0.88f;
    } else if (foxyStage_ == FoxyStage::Stage4_FinalReady) {
        // STAGE 4 - STEPPED OFF & COILED TO SPRINT: violent twitching sprinter launch stance right below booth camera
        foxyY_ = approach(foxyY_, 0.0f, 3.2f, dt);
        float tensePulse = std::sin(elapsedAi_ * 7.2f);
        targetFoxyJaw = 32.f + std::abs(tensePulse) * 5.f;
        targetFoxyArmL = -56.f + tensePulse * 4.5f;
        targetFoxyArmR = -52.f - tensePulse * 4.5f;
        targetFoxyElbowL = 56.f;
        targetFoxyElbowR = 60.f;
        targetFoxySplayL = -8.f;
        targetFoxySplayR = -8.f;
        targetFoxyLegLP = -28.f; // Deep sprinter forward leg planted on floor
        targetFoxyLegRP = 26.f;  // Rear push-off leg
        targetFoxyKneeL = 32.f;
        targetFoxyKneeR = 24.f;
        targetFoxyTorsoP = 26.f + tensePulse * 2.8f;
        targetFoxyHeadP = -22.f; // Looking straight up into booth camera while coiled low
        targetFoxyHeadY = 10.f + std::sin(elapsedAi_ * 5.0f) * 5.5f;
        targetFoxyHeadR = 9.f;
        targetFoxyShoulder = 11.f;
        targetFoxyEye = 1.0f;
    } else if (foxyStage_ == FoxyStage::Stage4_AttackLeftDoor) {
        // RUNNING: aggressive forward lean + strong pumping bent elbows
        foxyY_ = approach(foxyY_, 0.0f, 4.0f, dt);
        targetFoxyJaw = 30.f;
        targetFoxyArmL = -24.f;
        targetFoxyArmR = -28.f;
        targetFoxyElbowL = 44.f;
        targetFoxyElbowR = 48.f;
        targetFoxyTorsoP = 14.f;
        targetFoxyHeadP = -8.f;
        targetFoxyShoulder = 6.f;
        targetFoxyEye = 1.0f;
    }

    foxyWalkBlend_ = approach(foxyWalkBlend_, targetFoxyPoseBlend, 6.0f, dt);
    foxyChaseBlend_ = approach(foxyChaseBlend_, (foxyStage_ == FoxyStage::Stage4_AttackLeftDoor || foxyStage_ == FoxyStage::Stage4_OfficeSearch) ? 1.f : 0.f, 6.0f, dt);
    foxyJawOpen_ = approach(foxyJawOpen_, targetFoxyJaw, 5.5f, dt);
    foxyArmLPitch_ = approach(foxyArmLPitch_, targetFoxyArmL, 5.5f, dt);
    foxyArmRPitch_ = approach(foxyArmRPitch_, targetFoxyArmR, 5.5f, dt);
    foxyArmLElbow_ = approach(foxyArmLElbow_, targetFoxyElbowL, 5.5f, dt);
    foxyArmRElbow_ = approach(foxyArmRElbow_, targetFoxyElbowR, 5.5f, dt);
    foxyArmLSplay_ = approach(foxyArmLSplay_, targetFoxySplayL, 5.0f, dt);
    foxyArmRSplay_ = approach(foxyArmRSplay_, targetFoxySplayR, 5.0f, dt);
    foxyLegLPitch_ = approach(foxyLegLPitch_, targetFoxyLegLP, 5.0f, dt);
    foxyLegRPitch_ = approach(foxyLegRPitch_, targetFoxyLegRP, 5.0f, dt);
    foxyLegLKnee_ = approach(foxyLegLKnee_, targetFoxyKneeL, 5.0f, dt);
    foxyLegRKnee_ = approach(foxyLegRKnee_, targetFoxyKneeR, 5.0f, dt);
    foxyTorsoPitch_ = approach(foxyTorsoPitch_, targetFoxyTorsoP, 5.5f, dt);
    foxyHeadPitch_ = approach(foxyHeadPitch_, targetFoxyHeadP, 5.5f, dt);
    foxyHeadYaw_ = approach(foxyHeadYaw_, targetFoxyHeadY, 5.5f, dt);
    foxyHeadRoll_ = approach(foxyHeadRoll_, targetFoxyHeadR, 5.5f, dt);
    foxyShoulderLift_ = approach(foxyShoulderLift_, targetFoxyShoulder, 5.0f, dt);
    foxyEyeGlow_ = approach(foxyEyeGlow_, targetFoxyEye, 4.5f, dt);
    audio.setFoxyRunningAudio(foxyIsRunning, {foxyPos_.x, 1.4f, foxyPos_.y});

    // ---------------------------------------------------------
    // 3. CHICA - FREE-ROAM, ALERT (2s), PURSUIT, REVERSE MUSIC BOX RETURN & CUPCAKE
    // ---------------------------------------------------------
    if (!powerOutage_ && director_.isAnimatronicActive(2, currentHour)) {
        static const float kNightDrainMult[6] = {0.65f, 0.80f, 1.00f, 1.15f, 1.30f, 1.42f};
        float mult = kNightDrainMult[std::clamp(night, 1, 6) - 1];
        float diffFactor = 0.65f + (static_cast<float>(activeDiff_.chica) / 20.f) * 0.75f;
        float drainRate = 2.0f * mult * ((night >= 1 && night <= 6) ? 1.0f : diffFactor);
        if (night <= 6 && activeDiff_.chica != 10) {
            drainRate *= (0.75f + static_cast<float>(activeDiff_.chica) / 40.f);
        }
        musicBoxLevel = std::max(0.f, musicBoxLevel - drainRate * dt);
    }

    if (powerOutage_) {
        // Event priority: Power Outage / Hunt Mode cancels any lingering Cupcake immediately
        cupcakeActive_ = false;
        cupcakeEnteredOffice_ = false;
        cupcakeTimer_ = 0.f;
    } else if (cupcakeCooldown_ > 0.f && !cupcakeActive_) {
        cupcakeCooldown_ = std::max(0.f, cupcakeCooldown_ - dt);
    }

    if (cupcakeActive_ && !powerOutage_) {
        cupcakeTimer_ -= dt;
        const auto& doors = world.getDoors();
        bool leftDoorClosed = (!doors.empty() && doors[0].closed && !powerOutage_);
        sf::Vector2f leftDoorOuter{11.45f, 28.30f};

        if (!cupcakeEnteredOffice_ && dist2D(cupcakePos_, leftDoorOuter) < 0.85f) {
            if (leftDoorClosed) {
                cupcakeActive_ = false;
                ev.doorSlamShake = true;
                audio.play3D("door_slam", AudioBus::Animatronic, {doors[0].x, 1.6f, doors[0].z}, 92.f, 1.15f);
            } else {
                cupcakeEnteredOffice_ = true;
            }
        }

        if (cupcakeActive_) {
            sf::Vector2f cGoal = cupcakeEnteredOffice_ ? playerPos : leftDoorOuter;
            sf::Vector2f nextWp = world.nextNavTarget(cupcakePos_, cGoal, 0.35f);
            sf::Vector2f steered = world.steerAroundObstacles(cupcakePos_, nextWp, 0.35f);
            float dx = steered.x - cupcakePos_.x;
            float dz = steered.y - cupcakePos_.y;
            float len = std::hypot(dx, dz);
            if (len > 0.03f) {
                float step = std::min(len, 3.45f * dt);
                cupcakePos_.x += (dx / len) * step;
                cupcakePos_.y += (dz / len) * step;
                world.resolveCollision(cupcakePos_.x, cupcakePos_.y, 0.35f);
                cupcakeYaw_ = turnTowardsAngle(cupcakeYaw_, yawTowards(cupcakePos_, steered), 320.f * dt);
            }
            if (dist2D(cupcakePos_, playerPos) < 1.35f &&
                world.hasLineOfSight(cupcakePos_.x, cupcakePos_.y, playerPos.x, playerPos.y)) {
                cupcakeActive_ = false;
                ev.killerName = "NIGHTMARE CUPCAKE";
                ev.killerModelIndex = 4;
                return ev;
            }
            if (cupcakeTimer_ <= 0.f) {
                cupcakeActive_ = false;
            }
        }
    }

    bool chicaMoving = false;
    bool chicaChasing = false;
    float targetChicaArm = -8.f;
    const bool chicaShouldBeActive = director_.isAnimatronicActive(2, currentHour) || powerOutage_;
    if (chicaShouldBeActive) {
        chicaActiveBlend_ = std::min(1.0f, chicaActiveBlend_ + dt * 0.34f); // ~3s smooth awakening
        if (chicaActiveBlend_ < 0.92f && !powerOutage_) {
            chicaLookYaw_ = approach(chicaLookYaw_, 0.f, 4.f, dt);
            chicaLookPitch_ = approach(chicaLookPitch_, 0.f, 4.f, dt);
        }
    } else {
        chicaActiveBlend_ = std::max(0.0f, chicaActiveBlend_ - dt * 0.50f);
        chicaState_ = ChicaState::InKitchen;
        chicaMovingInKitchen_ = false;
        chicaPos_ = {27.2f, 20.6f};
        chicaYaw_ = 225.f;
        chicaLookYaw_ = approach(chicaLookYaw_, 0.f, 4.f, dt);
        chicaLookPitch_ = approach(chicaLookPitch_, 0.f, 6.f, dt);
        targetChicaArm = 4.f;
    }

    if (chicaShouldBeActive && (chicaActiveBlend_ >= 0.92f || powerOutage_)) {
        if (!powerOutage_ && !cupcakeTriggered_ && !cupcakeActive_ && cupcakeCooldown_ <= 0.f &&
            (chicaState_ == ChicaState::Roaming || chicaState_ == ChicaState::Hunting || chicaState_ == ChicaState::AggressivePursuit)) {
            const auto& doors = world.getDoors();
            if (doors.size() >= 2 && doors[1].closed &&
                chicaPos_.x >= 17.6f && chicaPos_.x <= 20.5f && std::abs(chicaPos_.y - 28.3f) < 2.2f) {
                cupcakeTriggered_ = true;
                cupcakeActive_ = true;
                cupcakeEnteredOffice_ = false;
                cupcakeTimer_ = 28.0f;
                cupcakeCooldown_ = 22.0f;

                // Spawn 1 Cupcake at a valid collision-free spot in Main Room (Dining Area)
                static const std::array<sf::Vector2f, 4> kDiningSpots = {{
                    {13.2f, 9.8f}, {16.0f, 10.2f}, {18.8f, 9.8f}, {12.8f, 14.2f}
                }};
                sf::Vector2f chosen = kDiningSpots[1];
                for (const auto& cand : kDiningSpots) {
                    float rx = cand.x, rz = cand.y;
                    world.resolveCollision(rx, rz, 0.38f);
                    if (std::hypot(rx - cand.x, rz - cand.y) < 0.05f) {
                        chosen = cand;
                        break;
                    }
                }
                cupcakePos_ = chosen;
                cupcakeYaw_ = yawTowards(cupcakePos_, {11.45f, 28.30f});
                ev.cupcakeWarning = true;
                ev.doorSlamShake = true;
                audio.play3D("door_slam", AudioBus::Animatronic, {doors[1].x, 1.8f, doors[1].z}, 95.f, 0.90f);
            }
        }

        if (chicaState_ == ChicaState::InKitchen) {
            audio.setReverseMusicBoxActive(false);
            bool playerNearKitchen = !playerCrouching && flashlightOn &&
                                     dist2D(chicaPos_, playerPos) < 6.8f &&
                                     world.hasLineOfSight(chicaPos_.x, chicaPos_.y, playerPos.x, playerPos.y);
            if (musicBoxLevel <= 0.f) {
                chicaState_ = ChicaState::RecoveryWindow;
                chicaRecoveryTimer_ = kChicaRecoveryDuration;
                audio.play3D("clank_kitchen", AudioBus::Animatronic, {chicaPos_.x, 1.8f, chicaPos_.y}, 95.f, 1.0f);
            } else if (playerNearKitchen) {
                chicaState_ = ChicaState::WatchingPlayer;
                chicaWatchTimer_ = 0.f;
                chicaMovingInKitchen_ = false;
            } else {
                OpportunityContext cCtx;
                cCtx.currentHour = currentHour;
                cCtx.distToOffice = dist2D(chicaPos_, world.getOfficeCenter());
                cCtx.crowdedNearby = (dist2D(chicaPos_, freddyPos_) < 6.0f);
                cCtx.cameraWatched = cameraOpen && (currentCamIdx == 9); // CAM 6 Kitchen
                cCtx.doorClosed = rightDoorClosedNow;
                cCtx.isHighThreatAction = false;
                cCtx.activeHighThreats = activeHighThreats;
                cCtx.stateWeight = (musicBoxLevel < 40.f) ? 1.20f : 0.90f;
                if (director_.evaluateOpportunity(2, dt, cCtx)) {
                    chicaState_ = ChicaState::Roaming;
                    chicaGoal_ = pickRandomSpot(roamSpots_, rng, chicaPos_, 5.0f);
                    chicaRoamTimer_ = std::max(14.f, 36.f - activeDiff_.chica * 1.1f);
                } else if (chicaMovingInKitchen_) {
                    sf::Vector2f prevKitchen = chicaPos_;
                    chicaPos_ = moveTowards(chicaPos_, chicaGoal_, 1.05f, dt, world);
                    float movedK = dist2D(prevKitchen, chicaPos_);
                    chicaMoving = (movedK > 0.002f);
                    chicaYaw_ = turnTowardsAngle(chicaYaw_, yawTowards(chicaPos_, chicaGoal_), 155.f * dt);
                    chicaWalkCycle_ += chicaMoving ? (movedK * 3.1f) : 0.f;
                    if (dist2D(chicaPos_, chicaGoal_) < 0.55f) {
                        chicaMovingInKitchen_ = false;
                        chicaIdleTimer_ = 2.6f;
                        audio.play3D("clank_kitchen", AudioBus::Animatronic, {chicaPos_.x, 1.6f, chicaPos_.y}, 55.f, pitchDist(rng));
                    }
                } else {
                    chicaIdleTimer_ -= dt;
                    chicaLookYaw_ = std::sin(chicaIdleTimer_ * 1.9f) * 24.f;
                    chicaLookPitch_ = -10.f + std::cos(chicaIdleTimer_ * 2.4f) * 7.f;
                    if (chicaIdleTimer_ <= 0.f) {
                        chicaGoal_ = pickRandomSpot(kitchenSpots_, rng, chicaPos_, 1.4f);
                        chicaMovingInKitchen_ = true;
                    }
                }
            }
        } else if (chicaState_ == ChicaState::WatchingPlayer) {
            chicaMoving = false;
            chicaYaw_ = turnTowardsAngle(chicaYaw_, yawTowards(chicaPos_, playerPos), 200.f * dt);
            chicaLookYaw_ = approach(chicaLookYaw_, 0.f, 8.f, dt);
            chicaLookPitch_ = approach(chicaLookPitch_, -4.f, 8.f, dt);
            targetChicaArm = -24.f;
            if (playerCrouching || !flashlightOn) {
                chicaWatchTimer_ = 0.f;
                chicaState_ = ChicaState::InKitchen;
            } else {
                chicaWatchTimer_ += dt;
                if (chicaWatchTimer_ >= 4.0f) {
                    chicaWatchTimer_ = 0.f;
                    chicaState_ = ChicaState::AggressivePursuit;
                }
            }
        } else if (chicaState_ == ChicaState::Roaming) {
            chicaLookYaw_ = approach(chicaLookYaw_, std::sin(elapsedAi_ * 1.1f) * 14.f, 4.f, dt);
            chicaLookPitch_ = approach(chicaLookPitch_, -3.f, 4.f, dt);
            targetChicaArm = -14.f;

            if (flashlightOn && isLitByFlashlight(playerPos, playerYawDeg, chicaPos_, world, 13.5f)) {
                chicaState_ = ChicaState::Alerted;
                chicaAlertTimer_ = 0.f;
            } else if (musicBoxLevel <= 0.f) {
                chicaState_ = ChicaState::RecoveryWindow;
                chicaRecoveryTimer_ = kChicaRecoveryDuration;
            } else {
                chicaMoving = true;
                if (dist2D(chicaPos_, chicaGoal_) < 1.2f) {
                    std::uniform_int_distribution<int> officeCoin(0, 3);
                    chicaGoal_ = (officeCoin(rng) == 0)
                                     ? sf::Vector2f{19.4f, 28.3f}
                                     : pickDispersedSpot(2, chicaPos_, world, rng, 5.0f);
                    if ((foxyStage_ == FoxyStage::Stage4_AttackLeftDoor || foxyStage_ == FoxyStage::Stage4_FinalReady) &&
                        chicaGoal_.x < 13.0f && chicaGoal_.y > 17.0f) {
                        chicaGoal_ = {19.4f, 28.3f};
                    }
                }
                sf::Vector2f nextWp = world.nextNavTarget(chicaPos_, chicaGoal_, kAnimCollisionRadius);
                float speed = 1.75f + activeDiff_.chica * 0.045f;
                sf::Vector2f prevPos = chicaPos_;
                bool movedOk = moveWithCrowdAvoidance(2, chicaPos_, chicaYaw_, nextWp, speed, dt, world, rng, true, &chicaGoal_, false);
                float moved = dist2D(prevPos, chicaPos_);
                if (movedOk && moved > 0.003f) {
                    chicaWalkCycle_ += moved * 2.9f;
                    chicaStuckTimer_ = 0.f;
                } else {
                    chicaStuckTimer_ += dt;
                    if (chicaStuckTimer_ > 0.85f) {
                        chicaStuckTimer_ = 0.f;
                        chicaGoal_ = pickDispersedSpot(2, chicaPos_, world, rng, 4.5f);
                    }
                }
            }
        } else if (chicaState_ == ChicaState::Alerted) {
            chicaYaw_ = turnTowardsAngle(chicaYaw_, yawTowards(chicaPos_, playerPos), 220.f * dt);
            chicaLookYaw_ = approach(chicaLookYaw_, 0.f, 8.f, dt);
            chicaLookPitch_ = approach(chicaLookPitch_, -5.f, 8.f, dt);
            targetChicaArm = -34.f;
            bool stillLit = flashlightOn && isLitByFlashlight(playerPos, playerYawDeg, chicaPos_, world, 14.5f);
            if (!stillLit) {
                chicaAlertTimer_ = std::max(0.f, chicaAlertTimer_ - dt * 2.5f);
                if (chicaAlertTimer_ <= 0.01f) {
                    chicaState_ = ChicaState::Roaming;
                }
            } else {
                chicaAlertTimer_ += dt;
                if (chicaAlertTimer_ >= kChicaAlertWindow) {
                    chicaState_ = ChicaState::AggressivePursuit;
                    audio.play3D("clank_kitchen", AudioBus::Animatronic, {chicaPos_.x, 1.8f, chicaPos_.y}, 100.f, 0.85f);
                }
            }
        } else if (chicaState_ == ChicaState::AggressivePursuit) {
            chicaMoving = true;
            chicaChasing = true;
            chicaLookYaw_ = approach(chicaLookYaw_, 0.f, 8.f, dt);
            chicaLookPitch_ = approach(chicaLookPitch_, 0.f, 8.f, dt);
            targetChicaArm = -22.f;

            bool foxyPriorityLeft = (foxyStage_ == FoxyStage::Stage4_FinalReady ||
                                     foxyStage_ == FoxyStage::Stage4_AttackLeftDoor ||
                                     (attackReservations_[static_cast<int>(AttackZone::LeftDoor)].holderIdx == 3 &&
                                      attackReservations_[static_cast<int>(AttackZone::LeftDoor)].expiresAt > elapsedAi_));
            sf::Vector2f pursuitTarget = playerPos;
            bool inWestHall = (world.getRoomName(chicaPos_) == "West Hall");
            if (foxyPriorityLeft && (inWestHall || chicaPos_.x < 13.5f)) {
                // Foxy has strict priority on Left Door / West Hall: Chica yields & flanks via East Hall / Dining Area
                pursuitTarget = inWestHall ? sf::Vector2f{12.9f, 15.1f} : sf::Vector2f{19.4f, 28.3f};
            } else if (!acquireAttackReservation(2, (chicaPos_.x < 15.0f) ? AttackZone::LeftDoor : AttackZone::RightDoor, 6.0f)) {
                pursuitTarget = sf::Vector2f{19.7f, 22.0f};
            }
            chicaGoal_ = pursuitTarget;
            sf::Vector2f nextWp = world.nextNavTarget(chicaPos_, pursuitTarget, kAnimCollisionRadius);
            sf::Vector2f prevChica = chicaPos_;
            bool movedOk = moveWithCrowdAvoidance(2, chicaPos_, chicaYaw_, nextWp, 5.45f, dt, world, rng, false, &chicaGoal_, !foxyPriorityLeft);
            float moved = dist2D(prevChica, chicaPos_);
            chicaMoving = movedOk && (moved > 0.002f);
            chicaWalkCycle_ += chicaMoving ? (moved * 2.85f) : 0.f;
            if (!chicaMoving) {
                recoverIfStuck(2, chicaPos_, chicaGoal_, true, dt, world, playerPos, true, rng);
            }
        } else if (chicaState_ == ChicaState::RecoveryWindow) {
            if (musicBoxLevel > 8.f) {
                chicaState_ = ChicaState::ReturningNotice;
                chicaNoticeTimer_ = 0.85f;
            } else {
                chicaChasing = true;
                chicaRecoveryTimer_ -= dt;
                chicaGoal_ = playerPos;
                sf::Vector2f nextWp = world.nextNavTarget(chicaPos_, playerPos, kAnimCollisionRadius);
                sf::Vector2f prevChica = chicaPos_;
                bool movedOk = moveWithCrowdAvoidance(2, chicaPos_, chicaYaw_, nextWp, 2.0f + night * 0.1f, dt, world, rng, false, &chicaGoal_, true);
                float moved = dist2D(prevChica, chicaPos_);
                chicaMoving = movedOk && (moved > 0.002f);
                chicaWalkCycle_ += chicaMoving ? (moved * 2.9f) : 0.f;
                if (chicaRecoveryTimer_ <= 0.f) {
                    chicaState_ = ChicaState::Hunting;
                }
            }
        } else if (chicaState_ == ChicaState::ReturningNotice) {
            // Dedicated returning transition: pause -> turn head toward Kitchen -> smooth body turn (no 180 snap!)
            audio.setReverseMusicBoxActive(true);
            chicaNoticeTimer_ = std::max(0.f, chicaNoticeTimer_ - dt);
            sf::Vector2f home{25.2f, 19.6f};
            sf::Vector2f nextWp = world.nextNavTarget(chicaPos_, home, kAnimCollisionRadius);
            float targetYaw = yawTowards(chicaPos_, nextWp);
            float headDelta = std::clamp(normalizeAngleDeg(targetYaw - chicaYaw_), -55.f, 55.f);
            targetChicaArm = -10.f;

            if (chicaNoticeTimer_ > 0.78f) {
                // Phase 1: Notice signal & head turns toward Kitchen first
                chicaLookYaw_ = approach(chicaLookYaw_, headDelta, 10.f, dt);
                chicaLookPitch_ = approach(chicaLookPitch_, -6.f, 8.f, dt);
            } else {
                // Phase 2: Smooth body rotation toward Kitchen while head aligns forward
                chicaYaw_ = turnTowardsAngle(chicaYaw_, targetYaw, 155.f * dt);
                chicaLookYaw_ = approach(chicaLookYaw_, 0.f, 7.f, dt);
                chicaLookPitch_ = approach(chicaLookPitch_, 0.f, 7.f, dt);
            }

            if (chicaNoticeTimer_ <= 0.f && std::abs(normalizeAngleDeg(targetYaw - chicaYaw_)) < 22.f) {
                chicaState_ = ChicaState::ReturningToKitchen;
            }
        } else if (chicaState_ == ChicaState::ReturningToKitchen) {
            audio.setReverseMusicBoxActive(!powerOutage_);
            chicaMoving = true;
            chicaLookYaw_ = approach(chicaLookYaw_, 0.f, 6.f, dt);
            chicaLookPitch_ = approach(chicaLookPitch_, 0.f, 6.f, dt);
            targetChicaArm = -10.f;

            releaseAttackReservations(2);
            sf::Vector2f home{25.2f, 19.6f};
            sf::Vector2f nextWp = world.nextNavTarget(chicaPos_, home, kAnimCollisionRadius);
            sf::Vector2f prevChica = chicaPos_;
            bool movedOk = moveWithCrowdAvoidance(2, chicaPos_, chicaYaw_, nextWp, 2.35f, dt, world, rng, false, &chicaGoal_, true);
            float moved = dist2D(prevChica, chicaPos_);
            chicaMoving = movedOk && (moved > 0.002f);
            chicaWalkCycle_ += chicaMoving ? (moved * 2.9f) : 0.f;
            recoverIfStuck(2, chicaPos_, chicaGoal_, true, dt, world, playerPos, false, rng);

            if (dist2D(chicaPos_, home) < 0.95f) {
                chicaState_ = ChicaState::InKitchen;
                chicaMovingInKitchen_ = false;
                chicaIdleTimer_ = 2.0f;
                chicaRoamTimer_ = std::max(14.f, 38.f - activeDiff_.chica * 1.15f);
                musicBoxLevel = std::max(musicBoxLevel, 35.f);
                cupcakeTriggered_ = false;
                audio.setReverseMusicBoxActive(false);
            }
        } else if (chicaState_ == ChicaState::Hunting) {
            chicaMoving = true;
            chicaChasing = true;
            chicaLookYaw_ = approach(chicaLookYaw_, 0.f, 8.f, dt);
            chicaLookPitch_ = approach(chicaLookPitch_, 0.f, 8.f, dt);
            bool foxyPriorityLeft = (foxyStage_ == FoxyStage::Stage4_FinalReady ||
                                     foxyStage_ == FoxyStage::Stage4_AttackLeftDoor);
            sf::Vector2f huntTarget = playerPos;
            if (foxyPriorityLeft && (world.getRoomName(chicaPos_) == "West Hall" || chicaPos_.x < 13.5f)) {
                huntTarget = {19.4f, 28.3f}; // Flank Right Door instead of blocking Foxy
            }
            chicaGoal_ = huntTarget;
            sf::Vector2f nextWp = world.nextNavTarget(chicaPos_, huntTarget, kAnimCollisionRadius);
            float speed = 2.50f + activeDiff_.chica * 0.055f;
            sf::Vector2f prevChica = chicaPos_;
            bool movedOk = moveWithCrowdAvoidance(2, chicaPos_, chicaYaw_, nextWp, speed, dt, world, rng, false, &chicaGoal_, false);
            float moved = dist2D(prevChica, chicaPos_);
            chicaMoving = movedOk && (moved > 0.002f);
            chicaWalkCycle_ += chicaMoving ? (moved * 2.9f) : 0.f;
            recoverIfStuck(2, chicaPos_, chicaGoal_, true, dt, world, playerPos, true, rng);
        }

        if (chicaState_ != ChicaState::InKitchen &&
            chicaState_ != ChicaState::WatchingPlayer &&
            chicaState_ != ChicaState::ReturningNotice &&
            chicaState_ != ChicaState::ReturningToKitchen &&
            dist2D(chicaPos_, playerPos) < kAnimKillDist &&
            world.hasLineOfSight(chicaPos_.x, chicaPos_.y, playerPos.x, playerPos.y)) {
            ev.killerName = "NIGHTMARE CHICA";
            ev.killerModelIndex = 2;
            return ev;
        }
    }
    chicaWalkBlend_ = approach(chicaWalkBlend_, chicaMoving ? 1.f : 0.f, 6.5f, dt);
    chicaChaseBlend_ = approach(chicaChaseBlend_, chicaChasing ? 1.f : 0.f, 5.5f, dt);
    chicaArmRaise_ = approach(chicaArmRaise_, targetChicaArm, 6.0f, dt);

    // ---------------------------------------------------------
    // 4. WITHERED BONNIE - 4-STAGE ESCALATING BACKSTAGE PRESENCE OR POWER OUTAGE HUNT
    // ---------------------------------------------------------
    bool bonnieMoving = false;
    if (director_.isAnimatronicActive(1, currentHour) || powerOutage_) {
        if (bonnieStage_ == BonnieStage::ActiveHunt) {
            bonnieGoal_ = playerPos;
            sf::Vector2f nextWp = world.nextNavTarget(bonniePos_, playerPos, kAnimCollisionRadius);
            float speed = 2.55f + activeDiff_.bonnie * 0.05f;
            sf::Vector2f prevBonnie = bonniePos_;
            bool movedOk = moveWithCrowdAvoidance(1, bonniePos_, bonnieYaw_, nextWp, speed, dt, world, rng, false, &bonnieGoal_, true);
            float moved = dist2D(prevBonnie, bonniePos_);
            bonnieMoving = movedOk && (moved > 0.002f);
            bonnieWalkCycle_ += bonnieMoving ? (moved * 2.95f) : 0.f;
            recoverIfStuck(1, bonniePos_, bonnieGoal_, true, dt, world, playerPos, true, rng);
        } else if (bonnieStage_ == BonnieStage::Stage1_HeadDown ||
                   bonnieStage_ == BonnieStage::Stage2_RedEyes ||
                   bonnieStage_ == BonnieStage::Stage3_ApproachingDoor) {
            OpportunityContext bCtx;
            bCtx.currentHour = currentHour;
            bCtx.distToOffice = dist2D(bonniePos_, world.getOfficeCenter());
            bCtx.crowdedNearby = false;
            bCtx.cameraWatched = cameraOpen && (currentCamIdx == 8); // CAM 5 Backstage
            bCtx.doorClosed = leftDoorClosedNow;
            bCtx.isHighThreatAction = (bonnieStage_ == BonnieStage::Stage3_ApproachingDoor);
            bCtx.activeHighThreats = activeHighThreats;
            bCtx.stateWeight = (bonnieStage_ == BonnieStage::Stage1_HeadDown) ? 0.92f : 1.0f;
            if (director_.evaluateOpportunity(1, dt, bCtx)) {
                std::uniform_real_distribution<float> jitter(-2.0f, 3.0f);
                float baseT = std::max(10.f, 42.f - activeDiff_.bonnie * 1.45f);
                if (bonnieStage_ == BonnieStage::Stage1_HeadDown) {
                    bonnieStage_ = BonnieStage::Stage2_RedEyes;
                    bonnieStageTargetPos_ = {2.95f, 6.25f};
                    bonnieStageTimer_ = baseT * 0.90f + jitter(rng);
                } else if (bonnieStage_ == BonnieStage::Stage2_RedEyes) {
                    bonnieStage_ = BonnieStage::Stage3_ApproachingDoor;
                    bonnieStageTargetPos_ = {3.75f, 6.42f};
                    bonnieStageTimer_ = baseT * 0.80f + jitter(rng);
                } else if (bonnieStage_ == BonnieStage::Stage3_ApproachingDoor) {
                    bonnieStage_ = BonnieStage::Stage4_ExtremeCloseUp;
                    bonnieStageTargetPos_ = {4.28f, 6.58f};
                    bonnieStageTimer_ = std::max(8.f, 18.f - activeDiff_.bonnie * 0.45f);
                }
            }
        } else if (bonnieStage_ == BonnieStage::Stage4_ExtremeCloseUp) {
            bonnieStageTimer_ -= dt;
            if (bonnieStageTimer_ <= 0.f) {
                bonnieStage_ = BonnieStage::Stage4_FlickerWarning;
                bonnieFlickerTimer_ = kBonnieFlickerDuration;
            }
        } else if (bonnieStage_ == BonnieStage::Stage4_FlickerWarning) {
            bonnieFlickerTimer_ -= dt;
            if (bonnieFlickerTimer_ <= 0.f) {
                ev.killerName = "WITHERED BONNIE";
                ev.killerModelIndex = 1;
                return ev;
            }
        }

        // Smooth stage-to-stage walk & orientation inside Backstage (never snaps or teleports!)
        if (bonnieStage_ != BonnieStage::ActiveHunt) {
            float bDist = dist2D(bonniePos_, bonnieStageTargetPos_);
            if (bDist > 0.02f) {
                sf::Vector2f prevB = bonniePos_;
                float step = std::min(bDist, 1.15f * dt);
                bonniePos_.x += ((bonnieStageTargetPos_.x - bonniePos_.x) / bDist) * step;
                bonniePos_.y += ((bonnieStageTargetPos_.y - bonniePos_.y) / bDist) * step;
                world.resolveCollision(bonniePos_.x, bonniePos_.y, 0.56f);
                float moved = dist2D(prevB, bonniePos_);
                if (moved > 0.001f) {
                    bonnieWalkCycle_ += moved * 3.1f;
                    bonnieMoving = true;
                }
            }
            float desiredYaw = (bonnieStage_ == BonnieStage::Stage1_HeadDown) ? 95.f
                             : (bonnieStage_ == BonnieStage::Stage2_RedEyes)  ? 76.f
                             : (bonnieStage_ == BonnieStage::Stage3_ApproachingDoor) ? 75.f
                                                                                     : 77.f;
            bonnieYaw_ = turnTowardsAngle(bonnieYaw_, desiredYaw, 85.f * dt);
        }

        if (dist2D(bonniePos_, playerPos) < kAnimKillDist &&
            world.hasLineOfSight(bonniePos_.x, bonniePos_.y, playerPos.x, playerPos.y)) {
            ev.killerName = "WITHERED BONNIE";
            ev.killerModelIndex = 1;
            return ev;
        }
    }

    // Bonnie Stage 1..4 escalating body language (smooth transitions, zero teleport/snap)
    float targetBonnieTorsoP = 6.f;
    float targetBonnieHeadP = 26.f;
    float targetBonnieHeadY = 0.f;
    float targetBonnieHeadR = 0.f;
    float targetBonnieArmL = 2.f;
    float targetBonnieArmR = 2.f;
    float targetBonnieArmRElbow = 10.f;
    float targetBonnieShoulder = -2.f;
    float targetBonnieEye = 0.08f;

    if (bonnieStage_ == BonnieStage::Stage1_HeadDown) {
        // STAGE 1 - DORMANT: bowed head, slumped shoulders, relaxed limp arm, dim unfocussed eyes
        targetBonnieTorsoP = 6.f;
        targetBonnieHeadP = 26.f;
        targetBonnieHeadY = -5.f;
        targetBonnieHeadR = 2.f;
        targetBonnieArmL = 2.f;
        targetBonnieArmR = 2.f;
        targetBonnieArmRElbow = 10.f;
        targetBonnieShoulder = -2.f;
        targetBonnieEye = 0.08f;
    } else if (bonnieStage_ == BonnieStage::Stage2_RedEyes) {
        // STAGE 2 - AWARENESS: head rises toward CAM 5, eerie tilt, shoulders wake, crimson eyes ignite
        targetBonnieTorsoP = 0.f;
        targetBonnieHeadP = -8.f; // Looking directly up into CAM 5 lens
        targetBonnieHeadY = std::sin(elapsedAi_ * 0.75f) * 4.5f;
        targetBonnieHeadR = 9.f;
        targetBonnieArmL = -4.f;
        targetBonnieArmR = -12.f;
        targetBonnieArmRElbow = 20.f;
        targetBonnieShoulder = 3.f;
        targetBonnieEye = 0.52f;
    } else if (bonnieStage_ == BonnieStage::Stage3_ApproachingDoor) {
        // STAGE 3 - THREATENING: stepping closer, tense raised shoulders, predatory glare, arm tensing
        targetBonnieTorsoP = 7.f;
        targetBonnieHeadP = -12.f;
        targetBonnieHeadY = std::sin(elapsedAi_ * 1.4f) * 3.0f;
        targetBonnieHeadR = -8.f;
        targetBonnieArmL = -16.f;
        targetBonnieArmR = -32.f;
        targetBonnieArmRElbow = 36.f;
        targetBonnieShoulder = 7.f;
        targetBonnieEye = 0.82f;
    } else if (bonnieStage_ == BonnieStage::Stage4_ExtremeCloseUp ||
               bonnieStage_ == BonnieStage::Stage4_FlickerWarning) {
        // STAGE 4 - HOSTILE / MURDEROUS INTENT: looming forward, tilted predator brow stare, arm reaching
        bool warning = (bonnieStage_ == BonnieStage::Stage4_FlickerWarning);
        targetBonnieTorsoP = warning ? 16.f : 13.f;
        targetBonnieHeadP = warning ? -11.f : -9.f;
        targetBonnieHeadY = std::sin(elapsedAi_ * (warning ? 9.5f : 2.1f)) * (warning ? 5.5f : 2.2f);
        targetBonnieHeadR = warning ? -15.f : -12.f;
        targetBonnieArmL = -24.f;
        targetBonnieArmR = warning ? -68.f : -58.f;
        targetBonnieArmRElbow = warning ? 44.f : 38.f;
        targetBonnieShoulder = 10.f;
        targetBonnieEye = 1.0f;
    } else {
        // ActiveHunt
        targetBonnieTorsoP = 8.f;
        targetBonnieHeadP = 0.f;
        targetBonnieHeadY = 0.f;
        targetBonnieHeadR = -5.f;
        targetBonnieArmL = -16.f;
        targetBonnieArmR = -26.f;
        targetBonnieArmRElbow = 38.f;
        targetBonnieShoulder = 5.f;
        targetBonnieEye = 1.0f;
    }

    bonnieWalkBlend_ = approach(bonnieWalkBlend_, bonnieMoving ? 1.f : 0.f, 7.0f, dt);
    bonnieChaseBlend_ = approach(bonnieChaseBlend_, (bonnieStage_ == BonnieStage::ActiveHunt) ? 1.f : 0.f, 5.5f, dt);
    bonnieTorsoPitch_ = approach(bonnieTorsoPitch_, targetBonnieTorsoP, 4.2f, dt);
    bonnieHeadPitch_ = approach(bonnieHeadPitch_, targetBonnieHeadP, 4.6f, dt);
    bonnieHeadYaw_ = approach(bonnieHeadYaw_, targetBonnieHeadY, 5.0f, dt);
    bonnieHeadRoll_ = approach(bonnieHeadRoll_, targetBonnieHeadR, 4.6f, dt);
    bonnieArmLPitch_ = approach(bonnieArmLPitch_, targetBonnieArmL, 4.5f, dt);
    bonnieArmRPitch_ = approach(bonnieArmRPitch_, targetBonnieArmR, 4.8f, dt);
    bonnieArmRElbow_ = approach(bonnieArmRElbow_, targetBonnieArmRElbow, 4.8f, dt);
    bonnieShoulderLift_ = approach(bonnieShoulderLift_, targetBonnieShoulder, 4.5f, dt);
    bonnieEyeGlow_ = approach(bonnieEyeGlow_, targetBonnieEye, 4.0f, dt);

    separateAnimatronics(world);

    // Sync heavy_walking 3D audio and run prolonged-stuck recovery for all 4 animatronics
    {
        sf::Vector2f* posPtr[4] = {&freddyPos_, &bonniePos_, &chicaPos_, &foxyPos_};
        const bool activeArr[4] = {
            isFreddyActive(),
            true,
            true,
            validateSingleFoxyInstance()
        };
        const bool wantsMoveArr[4] = {freddyMoving, bonnieMoving, chicaMoving, foxyMoving};
        const bool isRunArr[4] = {
            freddyState_ == FreddyState::RightDoorAttack ||
                freddyState_ == FreddyState::RightDoorWarning ||
                freddyState_ == FreddyState::RightDoorFailed,
            bonnieStage_ == BonnieStage::ActiveHunt,
            chicaChasing,
            foxyIsRunning
        };
        const bool canTeleportArr[4] = {
            false, // Freddy's own state machine manages stage descent, support teleport & return cleanly
            bonnieStage_ == BonnieStage::ActiveHunt,
            chicaState_ == ChicaState::Roaming || chicaState_ == ChicaState::Hunting, // Never teleport during ReturningToKitchen!
            foxyStage_ == FoxyStage::ReturningToCove
        };
        float curYawArr[4] = {freddyYaw_, bonnieYaw_, chicaYaw_, foxyYaw_};

        for (int i = 0; i < 4; ++i) {
            float actualMoved = dist2D(prePos[i], *posPtr[i]);
            float actualSpeed = actualMoved / std::max(dt, 1e-4f);
            bool trulyMoving = activeArr[i] && wantsMoveArr[i] && (actualSpeed > 0.22f);
            if (activeArr[i] && wantsMoveArr[i] && actualSpeed <= 0.22f) {
                unstickTeleportTimer_[i] += dt;
                if (canTeleportArr[i] && unstickTeleportTimer_[i] > 4.5f) {
                    bool visibleToPlayer = world.hasLineOfSight(posPtr[i]->x, posPtr[i]->y, playerPos.x, playerPos.y) &&
                                           dist2D(*posPtr[i], playerPos) < 12.0f;
                    if (!visibleToPlayer) {
                        unstickTeleportTimer_[i] = 0.f;
                        *posPtr[i] = pickValidFreddySpawnChecked(world, playerPos, *posPtr[i], rng);
                    }
                }
            } else {
                unstickTeleportTimer_[i] = 0.f;
            }
            // Restore clean original heavy_walking.wav (avoid stacking heavy_walking over Foxy's dedicated foxy_running.wav)
            bool playHeavyWalk = trulyMoving && !(i == 3 && foxyIsRunning);
            audio.updateAnimatronicWalkAudio(i, activeArr[i], playHeavyWalk, isRunArr[i], {posPtr[i]->x, 1.4f, posPtr[i]->y});

            // Smooth turning bank & subtle intentional mechanical idle twitches
            float dyaw = curYawArr[i] - prevYaw_[i];
            while (dyaw > 180.f) dyaw -= 360.f;
            while (dyaw < -180.f) dyaw += 360.f;
            float targetBank = std::clamp(dyaw / std::max(dt, 1e-3f) * 0.045f, -9.f, 9.f);
            turnBank_[i] += (targetBank - turnBank_[i]) * std::min(1.f, dt * 8.0f);
            prevYaw_[i] = curYawArr[i];

            twitchCooldown_[i] -= dt;
            if (twitchCooldown_[i] <= 0.f) {
                idleTwitch_[i] = 1.0f;
                std::uniform_real_distribution<float> twDist(5.5f, 13.5f);
                twitchCooldown_[i] = twDist(rng);
            } else {
                idleTwitch_[i] = std::max(0.f, idleTwitch_[i] - dt * 4.2f);
            }
        }

        // Reactive Animatronic Idle (CCTV awareness with random probability, smooth blend, strict Chica shutdown guard)
        int camMask = cameraOpen ? getCamOccupancyMask(currentCamIdx) : 0;
        const bool eligibleReactive[4] = {
            // Freddy: stationary on Main Stage (CAM 1A), Main Room Cooldown/Opportunity (CAM 1B), SupportLaugh or FreeRoam pause
            !freddyMoving && !freddyFlashAlertActive_ &&
                (isFreddyOnStage() || freddyState_ == FreddyState::Cooldown ||
                 freddyState_ == FreddyState::MovementOpportunity ||
                 freddyState_ == FreddyState::SupportLaugh || freddyState_ == FreddyState::FreeRoam),
            // Bonnie: Backstage Stages 1..4 (stationary), never overrides ActiveHunt
            bonnieStage_ != BonnieStage::ActiveHunt && !bonnieMoving,
            // Chica: ONLY when fully activated (NEVER breaks inactive shutdown pose in Kitchen!)
            director_.isAnimatronicActive(2, currentHour) && chicaActiveBlend_ >= 0.96f &&
                !chicaMoving && chicaState_ == ChicaState::InKitchen,
            // Foxy: Pirate Cove Observing / Curtain Interaction stages (keeps stage system intact)
            validateSingleFoxyInstance() && !foxyMoving &&
                (foxyStage_ == FoxyStage::Stage2_SlightlyOpen || foxyStage_ == FoxyStage::Stage3_FullyOpen)
        };
        const float eyeHeights[4] = {2.85f + freddyY_, 2.75f, 2.70f, 2.85f + foxyY_};

        for (int i = 0; i < 4; ++i) {
            auto& ri = reactiveIdle_[i];
            if (ri.cooldown > 0.f) ri.cooldown = std::max(0.f, ri.cooldown - dt);

            bool watchedNow = reactiveIdleEnabled && cameraOpen && !powerOutage_ &&
                              eligibleReactive[i] && ((camMask & (1 << i)) != 0);

            if (!watchedNow) {
                ri.watchAccum = 0.f;
                ri.active = false;
                ri.activeTimer = 0.f;
                ri.blend = approach(ri.blend, 0.f, 3.6f, dt);
            } else {
                if (ri.active) {
                    ri.activeTimer -= dt;
                    // Continuously compute subtle clamped look angles toward active CCTV lens
                    sf::Vector2f cam2D{activeCamPos.x, activeCamPos.z};
                    float desiredWorldYaw = yawTowards(*posPtr[i], cam2D);
                    float relYaw = normalizeAngleDeg(desiredWorldYaw - curYawArr[i]);
                    float camDist2D = std::max(0.8f, dist2D(*posPtr[i], cam2D));
                    float elevDeg = std::atan2(activeCamPos.y - eyeHeights[i], camDist2D) * (180.f / kPi);
                    // Negative headPitchDeg = look UP toward ceiling CCTV camera
                    float relPitch = std::clamp(-elevDeg * 0.72f, -15.f, 12.f);

                    if (i == 0) {
                        // Freddy: slow heavy deliberate head turn & eerie slight tilt
                        ri.targetHeadYaw = std::clamp(relYaw, -38.f, 38.f);
                        ri.targetHeadPitch = std::clamp(relPitch, -12.f, 8.f);
                        ri.targetHeadRoll = (relYaw >= 0.f ? 7.5f : -7.5f);
                        ri.targetShoulder = 3.5f;
                    } else if (i == 1) {
                        // Bonnie: lifts head directly at CAM 5, stronger menace on Stage 3/4
                        float dangerScale = (bonnieStage_ == BonnieStage::Stage1_HeadDown) ? 0.55f
                                          : (bonnieStage_ == BonnieStage::Stage2_RedEyes)  ? 0.80f : 1.15f;
                        ri.targetHeadYaw = std::clamp(relYaw, -34.f, 34.f);
                        ri.targetHeadPitch = std::clamp(relPitch - 4.f * dangerScale, -16.f, 4.f);
                        ri.targetHeadRoll = (bonnieStage_ >= BonnieStage::Stage3_ApproachingDoor ? -10.f : 7.f) * dangerScale;
                        ri.targetShoulder = 4.0f * dangerScale;
                    } else if (i == 2) {
                        // Active Chica: subtle unsettling glance toward Kitchen camera
                        ri.targetHeadYaw = std::clamp(relYaw, -36.f, 36.f);
                        ri.targetHeadPitch = std::clamp(relPitch, -12.f, 6.f);
                        ri.targetHeadRoll = 6.5f;
                        ri.targetShoulder = 2.5f;
                    } else {
                        // Foxy: peers intently toward CAM 1C from Pirate Cove
                        ri.targetHeadYaw = std::clamp(relYaw, -30.f, 30.f);
                        ri.targetHeadPitch = std::clamp(relPitch - 3.f, -14.f, 6.f);
                        ri.targetHeadRoll = (foxyStage_ == FoxyStage::Stage3_FullyOpen) ? -8.5f : 7.0f;
                        ri.targetShoulder = 3.5f;
                    }

                    ri.blend = approach(ri.blend, 1.f, (i == 0 ? 1.45f : 1.95f), dt);
                    if (ri.activeTimer <= 0.f) {
                        ri.active = false;
                        std::uniform_real_distribution<float> cdDist(6.5f, 14.5f);
                        ri.cooldown = cdDist(rng);
                        std::uniform_real_distribution<float> delDist(1.8f, 4.2f);
                        ri.triggerDelay = delDist(rng);
                        ri.watchAccum = 0.f;
                    }
                } else {
                    ri.blend = approach(ri.blend, 0.f, 2.4f, dt);
                    if (ri.cooldown <= 0.f) {
                        ri.watchAccum += dt;
                        if (ri.watchAccum >= ri.triggerDelay) {
                            ri.watchAccum = 0.f;
                            std::uniform_real_distribution<float> u01(0.f, 1.f);
                            // Natural non-deterministic probability (~50-60%)
                            float chance = (i == 1 && bonnieStage_ >= BonnieStage::Stage3_ApproachingDoor) ? 0.65f : 0.52f;
                            if (u01(rng) <= chance) {
                                ri.active = true;
                                std::uniform_real_distribution<float> durDist(2.8f, 5.2f);
                                ri.activeTimer = durDist(rng);
                            } else {
                                std::uniform_real_distribution<float> cdDist(4.0f, 8.5f);
                                ri.cooldown = cdDist(rng);
                                std::uniform_real_distribution<float> delDist(1.8f, 4.0f);
                                ri.triggerDelay = delDist(rng);
                            }
                        }
                    }
                }
            }

            float lerpRate = (i == 0) ? 2.1f : 2.8f;
            ri.curHeadYaw   = approach(ri.curHeadYaw,   ri.active ? ri.targetHeadYaw   : 0.f, lerpRate, dt);
            ri.curHeadPitch = approach(ri.curHeadPitch, ri.active ? ri.targetHeadPitch : 0.f, lerpRate, dt);
            ri.curHeadRoll  = approach(ri.curHeadRoll,  ri.active ? ri.targetHeadRoll  : 0.f, lerpRate, dt);
            ri.curShoulder  = approach(ri.curShoulder,  ri.active ? ri.targetShoulder  : 0.f, lerpRate, dt);
        }
    }

    return ev;
}

ThreatProximityInfo AnimatronicManager::evaluateProximityThreat(sf::Vector2f point, float maxRange, bool includeStageOne) const {
    ThreatProximityInfo out;
    if (maxRange <= 0.1f) return out;

    struct Entry {
        int idx;
        sf::Vector2f pos;
        float weight;
        float charMult;
    };

    float freddyW = 0.f;
    if (powerOutage_ || freddyState_ == FreddyState::RightDoorWarning || freddyState_ == FreddyState::RightDoorFailed) {
        freddyW = 1.0f;
    } else if (freddyState_ == FreddyState::RightDoorAttack || freddyState_ == FreddyState::FreeRoam ||
               freddyState_ == FreddyState::SupportLaugh) {
        freddyW = 0.90f;
    } else if (freddyState_ == FreddyState::DescendingStage || freddyState_ == FreddyState::ReturningToMainRoom ||
               freddyState_ == FreddyState::RightDoorDefended || (freddyOffStage_ && (freddyState_ == FreddyState::Cooldown || freddyState_ == FreddyState::MovementOpportunity))) {
        freddyW = 0.65f;
    } else if (includeStageOne) {
        freddyW = (freddyState_ == FreddyState::StageCountdown || freddyState_ == FreddyState::MovementOpportunity) ? 0.16f : 0.08f;
    }
    float bonnieW = 0.f;
    if (powerOutage_ || bonnieStage_ == BonnieStage::ActiveHunt) bonnieW = 1.0f;
    else if (bonnieStage_ == BonnieStage::Stage4_ExtremeCloseUp || bonnieStage_ == BonnieStage::Stage4_FlickerWarning) bonnieW = 1.0f;
    else if (bonnieStage_ == BonnieStage::Stage3_ApproachingDoor) bonnieW = 0.72f;
    else if (bonnieStage_ == BonnieStage::Stage2_RedEyes) bonnieW = 0.42f;
    else if (includeStageOne) bonnieW = 0.12f;

    float chicaW = 0.f;
    if (powerOutage_ || chicaActiveBlend_ >= 0.85f) {
        if (chicaState_ == ChicaState::AggressivePursuit || chicaState_ == ChicaState::Hunting || chicaState_ == ChicaState::Alerted)
            chicaW = 1.0f;
        else if (chicaState_ == ChicaState::Roaming || chicaState_ == ChicaState::RecoveryWindow || chicaState_ == ChicaState::WatchingPlayer)
            chicaW = 0.78f;
        else if (chicaState_ == ChicaState::InKitchen)
            chicaW = 0.45f;
        else
            chicaW = 0.55f;
    }

    float foxyW = 0.f;
    if (validateSingleFoxyInstance()) {
        if (powerOutage_ || foxyStage_ == FoxyStage::Stage4_AttackLeftDoor ||
            foxyStage_ == FoxyStage::Stage4_OfficeSearch || foxyStage_ == FoxyStage::Stage4_FinalReady)
            foxyW = 1.0f;
        else if (foxyStage_ == FoxyStage::Stage3_FullyOpen) foxyW = 0.75f;
        else if (foxyStage_ == FoxyStage::Stage2_SlightlyOpen) foxyW = 0.40f;
        else if (foxyStage_ == FoxyStage::ReturningToCove) foxyW = 0.55f;
        else if (includeStageOne) foxyW = 0.10f;
    }

    const Entry entries[4] = {
        {0, freddyPos_, freddyW, 1.05f},
        {1, bonniePos_, bonnieW, 0.95f},
        {2, chicaPos_,  chicaW,  0.85f},
        {3, foxyPos_,   foxyW,   1.00f}
    };

    float primary = 0.f;
    float secondary = 0.f;
    for (const auto& e : entries) {
        if (e.weight <= 0.01f) continue;
        float d = dist2D(e.pos, point);
        if (d >= maxRange) continue;
        float prox = 1.f - (d / maxRange);
        float smoothProx = prox * prox * (3.f - 2.f * prox); // Smoothstep
        float contrib = std::clamp(smoothProx * e.weight * e.charMult, 0.f, 1.f);
        if (contrib > primary) {
            secondary = std::max(secondary, primary);
            primary = contrib;
            out.closestAnimIdx = e.idx;
            out.minDist = d;
        } else if (contrib > secondary) {
            secondary = contrib;
        }
    }
    // Cap combined influence so multiple nearby animatronics never create harsh/excessive effects
    out.intensity = std::clamp(primary + secondary * 0.15f, 0.f, 1.f);
    return out;
}

bool AnimatronicManager::resolvePlayerCollision(sf::Vector2f& playerPos,
                                                float playerRadius,
                                                const WorldMap& world,
                                                int currentHour,
                                                std::string& outKillerName,
                                                int& outKillerIdx) const {
    const float kAnimPhysicalRadius = 0.52f;
    const float minSep = kAnimPhysicalRadius + playerRadius;

    const bool bonnieLethal = powerOutage_ || director_.isAnimatronicActive(1, currentHour);
    const bool chicaLethal  = powerOutage_ ||
        (director_.isAnimatronicActive(2, currentHour) &&
         chicaActiveBlend_ >= 0.92f &&
         chicaState_ != ChicaState::InKitchen &&
         chicaState_ != ChicaState::WatchingPlayer &&
         chicaState_ != ChicaState::ReturningNotice &&
         chicaState_ != ChicaState::ReturningToKitchen);
    const bool foxyLethal   = powerOutage_ ||
        (validateSingleFoxyInstance() &&
         director_.isAnimatronicActive(3, currentHour) &&
         (foxyStage_ == FoxyStage::Stage4_AttackLeftDoor ||
          foxyStage_ == FoxyStage::Stage4_OfficeSearch));

    struct Entry {
        bool solid;
        bool lethal;
        sf::Vector2f pos;
        const char* name;
        int idx;
    };
    const bool freddyLethal = powerOutage_ ||
        freddyState_ == FreddyState::RightDoorAttack ||
        freddyState_ == FreddyState::RightDoorWarning ||
        freddyState_ == FreddyState::RightDoorFailed;
    const Entry entries[4] = {
        {true, freddyLethal, freddyPos_, "NIGHTMARE FREDDY", 0},
        {true, bonnieLethal, bonniePos_, "WITHERED BONNIE", 1},
        {true, chicaLethal, chicaPos_, "NIGHTMARE CHICA", 2},
        {validateSingleFoxyInstance(), foxyLethal, foxyPos_, "NIGHTMARE FOXY", 3}
    };

    bool killed = false;
    for (const auto& e : entries) {
        if (!e.solid) continue;
        float dx = playerPos.x - e.pos.x;
        float dz = playerPos.y - e.pos.y;
        float d = std::sqrt(dx * dx + dz * dz);
        if (d < minSep) {
            if (d > 1e-4f) {
                playerPos.x = e.pos.x + (dx / d) * minSep;
                playerPos.y = e.pos.y + (dz / d) * minSep;
            } else {
                playerPos.x += minSep;
            }
            world.resolveCollision(playerPos.x, playerPos.y, playerRadius);
            if (e.lethal && !killed) {
                outKillerName = e.name;
                outKillerIdx = e.idx;
                killed = true;
            }
        }
    }
    return killed;
}

void AnimatronicManager::applyAnisotropy(float maxAniso) const {
    freddyModel_.applyAnisotropy(maxAniso);
    bonnieModel_.applyAnisotropy(maxAniso);
    chicaModel_.applyAnisotropy(maxAniso);
    foxyModel_.applyAnisotropy(maxAniso);
    cupcakeModel_.applyAnisotropy(maxAniso);
}

int AnimatronicManager::getCamOccupancyMask(int camIdx) const {
    auto posToCam = [](sf::Vector2f p) -> int {
        if (p.x >= 21.3f && p.x <= 29.6f && p.y >= 16.7f && p.y <= 24.2f) return 9;  // CAM_6 Kitchen
        if (p.x <= 5.8f  && p.y >= 3.2f  && p.y <= 9.8f)  return 8;                  // CAM_5 Backstage
        if (p.x <= 5.8f  && p.y >= 10.2f && p.y <= 16.0f) return 2;                  // CAM_1C Pirate Cove
        if (p.x <= 6.1f  && p.y >= 16.6f && p.y <= 25.0f) return 12;                 // CAM_9 Playroom
        if (p.x >= 26.2f && p.y <= 8.6f)                  return 11;                 // CAM_8 Arcade
        if (p.x >= 26.2f && p.y >= 9.0f  && p.y <= 17.3f) return 10;                 // CAM_7 Restrooms
        if (p.x >= 29.7f && p.y >= 17.3f)                 return 13;                 // CAM_10 Warehouse
        if (p.x >= 21.4f && p.y >= 24.6f)                 return 14;                 // CAM_11 Party & Maint
        if (p.x >= 8.5f  && p.x <= 12.1f && p.y >= 16.8f) return (p.y >= 24.0f) ? 4 : 3;
        if (p.x >= 17.9f && p.x <= 21.5f && p.y >= 16.8f) return (p.y >= 24.0f) ? 7 : 6;
        if (p.x >= 4.2f  && p.x <= 8.6f  && p.y >= 24.3f) return 5;                  // CAM_3 Supply Closet
        if (p.y <= 3.6f)                                  return 0;                  // CAM_1A Show Stage
        return 1;                                                                     // CAM_1B Dining Area
    };
    int mask = 0;
    if (posToCam(freddyPos_) == camIdx) mask |= (1 << 0);
    if (posToCam(bonniePos_) == camIdx) mask |= (1 << 1);
    if (posToCam(chicaPos_) == camIdx) mask |= (1 << 2);
    if (validateSingleFoxyInstance() && posToCam(foxyPos_) == camIdx) mask |= (1 << 3);
    if (cupcakeActive_ && posToCam(cupcakePos_) == camIdx) mask |= (1 << 4);
    return mask;
}

void AnimatronicManager::renderContactShadows(sf::Vector3f lightOrigin, bool lightOn, bool directional) const {
    auto drawBlob = [&](float cx, float cy, float cz, float radius, float opacity) {
        float dirX = 0.f, dirZ = 0.f;
        float stretch = 1.0f;
        if (directional && lightOn) {
            float dx = cx - lightOrigin.x;
            float dz = cz - lightOrigin.z;
            float d = std::hypot(dx, dz);
            if (d > 0.35f && d < 14.0f) {
                dirX = dx / d;
                dirZ = dz / d;
                float prox = 1.f - std::clamp((d - 1.5f) / 12.5f, 0.f, 1.f);
                stretch = 1.0f + prox * 0.72f;
                cx += dirX * (radius * 0.28f * prox);
                cz += dirZ * (radius * 0.28f * prox);
            }
        }
        float perpX = -dirZ;
        float perpZ = dirX;
        if (std::abs(dirX) < 1e-4f && std::abs(dirZ) < 1e-4f) {
            dirX = 1.f; dirZ = 0.f; perpX = 0.f; perpZ = 1.f;
        }
        constexpr int segs = 20;
        const float y = cy + 0.008f;
        float vPos[(segs + 2) * 3];
        float vCol[(segs + 2) * 4];
        vPos[0] = cx; vPos[1] = y; vPos[2] = cz;
        vCol[0] = 0.f; vCol[1] = 0.f; vCol[2] = 0.f; vCol[3] = opacity;
        for (int i = 0; i <= segs; ++i) {
            float a = static_cast<float>(i) * (2.f * kPi / static_cast<float>(segs));
            float lx = std::cos(a) * radius * stretch;
            float lz = std::sin(a) * radius;
            int idx = i + 1;
            vPos[idx * 3 + 0] = cx + dirX * lx + perpX * lz;
            vPos[idx * 3 + 1] = y;
            vPos[idx * 3 + 2] = cz + dirZ * lx + perpZ * lz;
            vCol[idx * 4 + 0] = 0.f;
            vCol[idx * 4 + 1] = 0.f;
            vCol[idx * 4 + 2] = 0.f;
            vCol[idx * 4 + 3] = 0.f;
        }
        glDisableClientState(GL_TEXTURE_COORD_ARRAY);
        glDisableClientState(GL_NORMAL_ARRAY);
        glEnableClientState(GL_VERTEX_ARRAY);
        glEnableClientState(GL_COLOR_ARRAY);
        glVertexPointer(3, GL_FLOAT, 0, vPos);
        glColorPointer(4, GL_FLOAT, 0, vCol);
        glDrawArrays(GL_TRIANGLE_FAN, 0, segs + 2);
        glDisableClientState(GL_COLOR_ARRAY);
        glDisableClientState(GL_VERTEX_ARRAY);
    };

    glDisable(GL_LIGHTING);
    glDisable(GL_TEXTURE_2D);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glDepthMask(GL_FALSE);

    drawBlob(freddyPos_.x, freddyY_, freddyPos_.y, 0.92f, 0.68f);
    drawBlob(bonniePos_.x, 0.f, bonniePos_.y, 0.88f, 0.66f);
    drawBlob(chicaPos_.x, 0.f, chicaPos_.y, 0.90f, 0.66f);
    if (validateSingleFoxyInstance()) drawBlob(foxyPos_.x, foxyY_, foxyPos_.y, 0.88f, 0.64f);
    if (cupcakeActive_) drawBlob(cupcakePos_.x, 0.f, cupcakePos_.y, 0.36f, 0.56f);

    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);
    glColor4f(1.f, 1.f, 1.f, 1.f);
    glEnable(GL_TEXTURE_2D);
    glEnable(GL_LIGHTING);
}

void AnimatronicManager::renderAll3D(const sf::Vector3f* cullCamPos, float cullCamYawDeg, float maxDist) const {
    float freddyXZ, freddyY, bonnieXZ, bonnieY, chicaXZ, chicaY, foxyXZ, foxyY;
    computeModelScales(freddyModel_, kFreddyTargetH, kFreddyTargetW, freddyXZ, freddyY);
    computeModelScales(bonnieModel_, kBonnieTargetH, kBonnieTargetW, bonnieXZ, bonnieY);
    computeModelScales(chicaModel_,  kChicaTargetH,  kChicaTargetW,  chicaXZ,  chicaY);
    computeModelScales(foxyModel_,   kFoxyTargetH,   kFoxyTargetW,   foxyXZ,   foxyY);

    const float maxDist2 = maxDist * maxDist;
    const float camYawRad = cullCamYawDeg * (3.14159265359f / 180.f);
    const float camFwdX = std::sin(camYawRad);
    const float camFwdZ = -std::cos(camYawRad);
    auto shouldRenderAnim = [&](sf::Vector2f pos) -> bool {
        if (cullCamPos == nullptr) return true;
        float dx = pos.x - cullCamPos->x;
        float dz = pos.y - cullCamPos->z;
        float d2 = dx * dx + dz * dz;
        if (d2 > maxDist2) return false;
        if (d2 > 20.25f) { // > 4.5m away: skip animatronics far behind the camera
            float invD = 1.f / std::sqrt(d2);
            float dot = (dx * invD) * camFwdX + (dz * invD) * camFwdZ;
            if (dot < -0.35f) return false;
        }
        return true;
    };

    if (shouldRenderAnim(freddyPos_)) {
        const bool onStage = isFreddyOnStage();
        const bool laughing = (freddyState_ == FreddyState::SupportLaugh) || (freddyLaughAnimTimer_ > 0.f);
        const bool dormantStage = (freddyState_ == FreddyState::Inactive || freddyState_ == FreddyState::IdleOnStage);
        AnimPose p;
        p.walkCycle = freddyWalkCycle_;
        p.walkBlend = freddyWalkBlend_;
        p.chaseBlend = freddyChaseBlend_;
        p.idlePhase = elapsedAi_;
        p.idleScale = dormantStage ? 0.52f : (onStage ? 0.82f : 1.0f);
        p.turnBankDeg = turnBank_[0];
        p.twitchAmp = freddyFlashAlertActive_
                    ? std::clamp(0.35f + (freddyFlashAlertTimer_ / kFreddyFlashlightGraceSec) * 0.65f, 0.35f, 1.0f)
                    : (dormantStage ? idleTwitch_[0] * 0.25f : idleTwitch_[0]);
        p.eyeGlow = (freddyFlashAlertActive_ || freddyState_ == FreddyState::RightDoorWarning ||
                     freddyState_ == FreddyState::RightDoorFailed || laughing)
                  ? 1.0f
                  : (dormantStage ? 0.28f
                  : (freddyState_ == FreddyState::StageCountdown ? 0.56f
                  : (freddyState_ == FreddyState::MovementOpportunity ? 0.84f
                  : (0.76f + 0.20f * freddyChaseBlend_))));

        if (onStage) {
            // Living Main Stage idle: subtle shoulder/arm breathing & slight eerie head scan
            p.armLPitchDeg = -6.f + std::sin(elapsedAi_ * 1.15f) * 2.4f;
            p.armRPitchDeg = -18.f - std::sin(elapsedAi_ * 1.15f) * 2.4f; // Mic hand slightly poised
            p.armLElbowDeg = 14.f + std::sin(elapsedAi_ * 0.9f) * 2.0f;
            p.armRElbowDeg = 28.f + std::cos(elapsedAi_ * 0.9f) * 2.5f;
            p.armLSplayDeg = 4.f;
            p.armRSplayDeg = 4.f;
            p.torsoPitchDeg = dormantStage ? 2.5f : 0.f;
            p.torsoRollDeg = std::sin(elapsedAi_ * 0.85f) * 1.3f;
        } else {
            p.armLPitchDeg = -14.f + std::sin(elapsedAi_ * 2.1f) * 3.5f;
            p.armRPitchDeg = -14.f - std::sin(elapsedAi_ * 2.1f) * 3.5f;
            p.armLElbowDeg = 18.f + freddyChaseBlend_ * 14.f;
            p.armRElbowDeg = 18.f + freddyChaseBlend_ * 14.f;
            p.armLSplayDeg = 4.f + std::cos(elapsedAi_ * 1.7f) * 1.8f;
            p.armRSplayDeg = 4.f - std::cos(elapsedAi_ * 1.7f) * 1.8f;
            p.torsoPitchDeg = (freddyState_ == FreddyState::DescendingStage) ? 6.0f : (freddyChaseBlend_ * 7.0f);
            p.torsoRollDeg = std::sin(elapsedAi_ * 1.4f) * 1.6f * (1.f - freddyWalkBlend_);
        }

        if (freddyFlashAlertActive_) {
            // Tense warning glare while player shines flashlight on Freddy (3-second window)
            float alertT = std::clamp(freddyFlashAlertTimer_ / kFreddyFlashlightGraceSec, 0.f, 1.f);
            p.headYawDeg = std::sin(elapsedAi_ * 26.f) * (3.0f + alertT * 6.5f);
            p.headPitchDeg = -4.f + std::cos(elapsedAi_ * 32.f) * (2.0f + alertT * 4.5f);
            p.headRollDeg = -8.f + std::sin(elapsedAi_ * 21.f) * (3.0f + alertT * 5.0f);
            p.jawOpenDeg = 6.f + alertT * 18.f;
            p.shoulderLiftDeg = 3.f + alertT * 5.f;
        } else if (laughing) {
            // Deep unsettling laugh animation (jaw & head cadence synced with 3D laugh)
            float laughPulse = 0.5f + 0.5f * std::sin(elapsedAi_ * 14.5f);
            p.jawOpenDeg = 8.f + laughPulse * 16.f;
            p.headPitchDeg = -6.f - laughPulse * 4.5f;
            p.headRollDeg = 8.5f * std::sin(elapsedAi_ * 2.4f);
            p.headYawDeg = std::sin(elapsedAi_ * 1.8f) * 6.f;
            p.shoulderLiftDeg = 3.0f + laughPulse * 2.5f;
        } else {
            float rb = reactiveIdle_[0].blend * (1.f - freddyWalkBlend_);
            float baseHeadYaw = std::sin(elapsedAi_ * (onStage ? 0.65f : 1.1f)) * (onStage ? 7.0f : 5.0f) * (1.f - freddyWalkBlend_);
            float baseHeadPitch = dormantStage ? 8.0f : (onStage ? std::sin(elapsedAi_ * 0.45f) * 2.5f : 0.f);
            p.headYawDeg = std::clamp(baseHeadYaw * (1.f - rb) + reactiveIdle_[0].curHeadYaw * rb, -44.f, 44.f);
            p.headPitchDeg = std::clamp(baseHeadPitch * (1.f - rb) + reactiveIdle_[0].curHeadPitch * rb, -16.f, 16.f);
            p.headRollDeg = std::clamp(reactiveIdle_[0].curHeadRoll * rb, -16.f, 16.f);
            p.shoulderLiftDeg = std::clamp(reactiveIdle_[0].curShoulder * rb, -4.f, 10.f);
        }

        glPushMatrix();
        glTranslatef(freddyPos_.x, freddyY_, freddyPos_.y);
        glRotatef(freddyYaw_, 0.f, 1.f, 0.f);
        freddyModel_.render(palFreddy_, &furFreddy_, p, freddyXZ, freddyY);
        glPopMatrix();
    }

    if (shouldRenderAnim(bonniePos_)) {
        bool bonnieHostile = (bonnieStage_ == BonnieStage::Stage4_ExtremeCloseUp ||
                              bonnieStage_ == BonnieStage::Stage4_FlickerWarning);
        float bonnieStageTwitch = (bonnieStage_ == BonnieStage::Stage1_HeadDown) ? 0.f
                                : (bonnieStage_ == BonnieStage::Stage2_RedEyes)  ? idleTwitch_[1] * 0.45f
                                : (bonnieStage_ == BonnieStage::Stage3_ApproachingDoor) ? std::max(idleTwitch_[1] * 0.85f, 0.14f)
                                : (bonnieStage_ == BonnieStage::Stage4_FlickerWarning) ? 0.95f
                                : std::max(idleTwitch_[1], 0.30f);
        AnimPose p;
        p.walkCycle = bonnieWalkCycle_;
        p.walkBlend = bonnieWalkBlend_;
        p.chaseBlend = bonnieChaseBlend_;
        p.idlePhase = elapsedAi_ + 1.7f;
        p.idleScale = (bonnieStage_ == BonnieStage::Stage1_HeadDown) ? 0.25f
                    : (bonnieStage_ == BonnieStage::Stage2_RedEyes)  ? 0.65f : 1.0f;
        p.turnBankDeg = turnBank_[1];
        p.twitchAmp = bonnieStageTwitch;
        p.eyeGlow = bonnieEyeGlow_;
        float rb = reactiveIdle_[1].blend * (1.f - bonnieWalkBlend_);
        p.torsoPitchDeg = bonnieTorsoPitch_;
        p.headPitchDeg = std::clamp(bonnieHeadPitch_ * (1.f - rb * 0.72f) + reactiveIdle_[1].curHeadPitch * rb, -18.f, 32.f);
        p.headYawDeg = std::clamp(bonnieHeadYaw_ * (1.f - rb) + reactiveIdle_[1].curHeadYaw * rb, -44.f, 44.f);
        p.headRollDeg = std::clamp(bonnieHeadRoll_ + reactiveIdle_[1].curHeadRoll * rb * 0.65f, -18.f, 18.f);
        p.shoulderLiftDeg = std::clamp(bonnieShoulderLift_ + reactiveIdle_[1].curShoulder * rb, -4.f, 12.f);
        p.armLPitchDeg = bonnieArmLPitch_ + std::sin(elapsedAi_ * 1.6f) * (bonnieHostile ? 2.5f : 1.5f);
        p.armRPitchDeg = bonnieArmRPitch_ - std::sin(elapsedAi_ * 1.9f) * (bonnieHostile ? 3.2f : 1.8f);
        p.armRElbowDeg = bonnieArmRElbow_;
        p.armRTwistDeg = bonnieHostile ? -14.f : 0.f;
        glPushMatrix();
        glTranslatef(bonniePos_.x, 0.f, bonniePos_.y);
        glRotatef(bonnieYaw_, 0.f, 1.f, 0.f);
        bonnieModel_.render(palBonnie_, &furBonnie_, p, bonnieXZ, bonnieY);
        glPopMatrix();
    }

    if (shouldRenderAnim(chicaPos_)) {
        // Chica 5-phase smooth shutdown <-> activation pose (straight-down relaxed arms when inactive!)
        float act = std::clamp(chicaActiveBlend_, 0.f, 1.f);
        float eyePhase  = std::clamp(act / 0.35f, 0.f, 1.f);
        float headPhase = std::clamp((act - 0.18f) / 0.54f, 0.f, 1.f);
        float armPhase  = std::clamp((act - 0.42f) / 0.58f, 0.f, 1.f);
        float smoothHead = headPhase * headPhase * (3.f - 2.f * headPhase);
        float smoothArm  = armPhase * armPhase * (3.f - 2.f * armPhase);
        float wakeServoTwitch = (act > 0.22f && act < 0.72f)
                              ? (std::sin((act - 0.22f) / 0.50f * kPi) * 0.45f) : 0.f;

        AnimPose p;
        p.walkCycle = chicaWalkCycle_;
        p.walkBlend = chicaWalkBlend_ * smoothArm;
        p.chaseBlend = chicaChaseBlend_ * smoothArm;
        p.idlePhase = elapsedAi_ + 3.1f;
        p.idleScale = 0.02f + 0.98f * smoothArm; // Powered-down stillness when inactive
        p.turnBankDeg = turnBank_[2] * smoothArm;
        p.twitchAmp = std::max(idleTwitch_[2] * smoothArm, wakeServoTwitch);
        p.eyeGlow = eyePhase;                                               // Eyes closed/off when shutdown -> open smoothly first
        float rb = (act >= 0.96f) ? (reactiveIdle_[2].blend * (1.f - chicaWalkBlend_)) : 0.f;
        p.torsoPitchDeg = (1.f - smoothHead) * 8.5f;                        // Slight forward neck/torso slump when shutdown
        p.headPitchDeg = std::clamp(chicaLookPitch_ * smoothHead + (1.f - smoothHead) * 34.0f + reactiveIdle_[2].curHeadPitch * rb, -16.f, 34.f);
        p.headYawDeg = std::clamp(chicaLookYaw_ * smoothHead * (1.f - rb) + reactiveIdle_[2].curHeadYaw * rb, -44.f, 44.f);
        p.headRollDeg = std::clamp(reactiveIdle_[2].curHeadRoll * rb, -14.f, 14.f);
        p.shoulderLiftDeg = std::clamp(reactiveIdle_[2].curShoulder * rb, -4.f, 10.f);
        p.armLPitchDeg = chicaArmRaise_ * smoothArm + (1.f - smoothArm) * 2.0f;
        p.armRPitchDeg = chicaArmRaise_ * smoothArm + (1.f - smoothArm) * 2.0f;
        // Shutdown: +11 deg => arms hang STRAIGHT DOWN naturally along sides (no outward splay!)
        // Active: smoothly blends to signature -8 deg active arm pose
        float splayBlend = 11.0f * (1.f - smoothArm) + (-8.0f) * smoothArm;
        p.armLSplayDeg = splayBlend;
        p.armRSplayDeg = splayBlend;
        p.armLElbowDeg = 10.f * (1.f - smoothArm) + (14.f + chicaChaseBlend_ * 12.f) * smoothArm;
        p.armRElbowDeg = 10.f * (1.f - smoothArm) + (14.f + chicaChaseBlend_ * 12.f) * smoothArm;
        p.torsoRollDeg = std::sin(elapsedAi_ * 1.6f) * 1.5f * (1.f - chicaWalkBlend_) * smoothArm;
        glPushMatrix();
        glTranslatef(chicaPos_.x, 0.f, chicaPos_.y);
        glRotatef(chicaYaw_, 0.f, 1.f, 0.f);
        chicaModel_.render(palChica_, &furChica_, p, chicaXZ, chicaY);
        glPopMatrix();
    }

    if (validateSingleFoxyInstance() && shouldRenderAnim(foxyPos_)) {
        AnimPose p;
        p.walkCycle = foxyWalkCycle_;
        p.walkBlend = foxyWalkBlend_;
        p.chaseBlend = foxyChaseBlend_;
        p.idlePhase = elapsedAi_ + 4.9f;
        p.idleScale = (foxyStage_ == FoxyStage::Stage1_CurtainsClosed) ? 0.35f : 1.0f;
        p.turnBankDeg = turnBank_[3];
        p.twitchAmp = (foxyStage_ == FoxyStage::Stage1_CurtainsClosed) ? 0.08f
                    : (foxyStage_ == FoxyStage::Stage2_SlightlyOpen)   ? std::max(idleTwitch_[3], 0.25f)
                    : (foxyStage_ == FoxyStage::Stage3_FullyOpen)      ? std::max(idleTwitch_[3], 0.72f)
                    : (foxyStage_ == FoxyStage::Stage4_FinalReady)     ? 1.15f
                    : std::max(idleTwitch_[3], 0.45f);
        p.eyeGlow = foxyEyeGlow_;
        p.jawOpenDeg = foxyJawOpen_ + foxySpasmJaw_;
        p.armLPitchDeg = foxyArmLPitch_ + foxySpasmArmL_;
        p.armRPitchDeg = foxyArmRPitch_ + foxySpasmArmR_;
        p.armLElbowDeg = foxyArmLElbow_;
        p.armRElbowDeg = foxyArmRElbow_;
        p.armLSplayDeg = foxyArmLSplay_;
        p.armRSplayDeg = foxyArmRSplay_;
        p.legLPitchDeg = foxyLegLPitch_;
        p.legRPitchDeg = foxyLegRPitch_;
        p.legLKneeDeg = foxyLegLKnee_;
        p.legRKneeDeg = foxyLegRKnee_;
        float rb = reactiveIdle_[3].blend * (1.f - foxyWalkBlend_);
        p.torsoPitchDeg = foxyTorsoPitch_;
        p.torsoRollDeg = foxySpasmTorsoRoll_;
        p.headPitchDeg = std::clamp(foxyHeadPitch_ * (1.f - rb * 0.5f) + reactiveIdle_[3].curHeadPitch * rb + foxySpasmHeadPitch_, -28.f, 28.f);
        p.headYawDeg = std::clamp(foxyHeadYaw_ * (1.f - rb) + reactiveIdle_[3].curHeadYaw * rb + foxySpasmHeadYaw_, -46.f, 46.f);
        p.headRollDeg = std::clamp(foxyHeadRoll_ + reactiveIdle_[3].curHeadRoll * rb * 0.6f + foxySpasmHeadRoll_, -26.f, 26.f);
        p.shoulderLiftDeg = std::clamp(foxyShoulderLift_ + reactiveIdle_[3].curShoulder * rb, -4.f, 12.f);
        glPushMatrix();
        glTranslatef(foxyPos_.x, foxyY_, foxyPos_.y);
        glRotatef(foxyYaw_, 0.f, 1.f, 0.f);
        foxyModel_.render(palFoxy_, &furFoxy_, p, foxyXZ, foxyY);
        glPopMatrix();
    }

    if (cupcakeActive_) {
        float bounceY = std::abs(std::sin(elapsedAi_ * 12.f)) * 0.22f;
        glPushMatrix();
        glTranslatef(cupcakePos_.x, bounceY, cupcakePos_.y);
        glRotatef(cupcakeYaw_, 0.f, 1.f, 0.f);
        if (cupcakeModelLoaded_) {
            cupcakeModel_.renderProp(1.05f);
        } else {
            glDisable(GL_TEXTURE_2D);
            glc::color3f(0.92f, 0.42f, 0.55f);
            glc::drawSolidQuad(0.f, 0.f, 1.f,
                               -0.14f, 0.0f, 0.14f,
                                0.14f, 0.0f, 0.14f,
                                0.14f, 0.4f, 0.14f,
                               -0.14f, 0.4f, 0.14f);
            glEnable(GL_TEXTURE_2D);
        }
        glPopMatrix();
    }
}

void AnimatronicManager::renderKillerJumpscare(int idx, float progress, float shakeX, float shakeY) const {
    float freddyXZ, freddyY, bonnieXZ, bonnieY, chicaXZ, chicaY, foxyXZ, foxyY;
    computeModelScales(freddyModel_, kFreddyTargetH, kFreddyTargetW, freddyXZ, freddyY);
    computeModelScales(bonnieModel_, kBonnieTargetH, kBonnieTargetW, bonnieXZ, bonnieY);
    computeModelScales(chicaModel_,  kChicaTargetH,  kChicaTargetW,  chicaXZ,  chicaY);
    computeModelScales(foxyModel_,   kFoxyTargetH,   kFoxyTargetW,   foxyXZ,   foxyY);

    float lungeT = std::min(1.f, progress / 0.14f);
    float easeLunge = 1.f - (1.f - lungeT) * (1.f - lungeT);
    float zPos = -3.55f + easeLunge * 1.90f; // Final Z = -1.65m for 3.48m-3.68m towering models

    float t = progress * 1.75f;
    AnimPose p;
    p.walkBlend = 1.f;
    p.chaseBlend = 0.5f;
    p.jawOpenDeg = 28.f;
    p.armLPitchDeg = -50.f;
    p.armRPitchDeg = -50.f;

    float yOffset = -3.14f;
    if (idx == 0) {
        yOffset = -3.14f; // Freddy 3.62m -> face center ~3.14m
        p.headPitchDeg = std::sin(t * 36.f) * 10.f;
        p.headYawDeg = std::cos(t * 28.f) * 9.f;
        p.headRollDeg = std::sin(t * 22.f) * 7.f;
        p.walkCycle = t * 22.f;
    } else if (idx == 1) {
        yOffset = -3.03f; // Bonnie 3.54m -> face center ~3.03m
        p.headPitchDeg = std::sin(t * 40.f) * 10.f;
        p.headYawDeg = std::cos(t * 26.f) * 8.f;
        p.headRollDeg = std::cos(t * 32.f) * 8.f;
        p.walkCycle = t * 24.f;
        p.armRPitchDeg = -70.f;
    } else if (idx == 2) {
        yOffset = -3.00f; // Chica 3.48m -> face center ~3.00m
        p.headPitchDeg = -4.f + std::sin(t * 38.f) * 10.f;
        p.headYawDeg = std::sin(t * 26.f) * 9.f;
        p.walkCycle = t * 20.f;
    } else {
        yOffset = -3.20f; // Foxy 3.68m -> face center ~3.20m
        zPos = -3.65f + easeLunge * 1.95f;
        p.headPitchDeg = std::sin(t * 44.f) * 11.f;
        p.headYawDeg = std::cos(t * 30.f) * 9.f;
        p.walkCycle = t * 26.f;
    }

    glPushMatrix();
    glTranslatef(shakeX * 0.18f, yOffset + shakeY * 0.15f, zPos);

    if (idx == 4) {
        glPopMatrix();
        glPushMatrix();
        float cZ = -2.20f + easeLunge * 1.15f;
        glTranslatef(shakeX * 0.14f, -0.58f + shakeY * 0.12f, cZ);
        glRotatef(std::sin(t * 42.f) * 8.f, 0.f, 1.f, 0.f);
        glRotatef(std::cos(t * 34.f) * 6.f, 1.f, 0.f, 0.f);
        if (cupcakeModelLoaded_) {
            cupcakeModel_.renderProp(1.55f);
        }
        glPopMatrix();
        return;
    }

    if (idx == 0) freddyModel_.render(palFreddy_, &furFreddy_, p, freddyXZ, freddyY);
    else if (idx == 1) bonnieModel_.render(palBonnie_, &furBonnie_, p, bonnieXZ, bonnieY);
    else if (idx == 2) chicaModel_.render(palChica_, &furChica_, p, chicaXZ, chicaY);
    else foxyModel_.render(palFoxy_, &furFoxy_, p, foxyXZ, foxyY);

    glPopMatrix();
}

void AnimatronicManager::renderCustomNightPortrait(int animIdx, float smoothLevel, float elapsed) const {
    float lvl = std::clamp(smoothLevel, 0.f, 20.f);
    float norm = lvl / 20.f; // 0.0 .. 1.0

    const ObjModel* model = &freddyModel_;
    const sf::Texture* fur = &furFreddy_;
    AnimatronicPalette pal = palFreddy_;
    float targetH = kFreddyTargetH, targetW = kFreddyTargetW;
    float armSplay = 3.f;
    if (animIdx == 1) {
        model = &bonnieModel_; fur = &furBonnie_; pal = palBonnie_;
        targetH = kBonnieTargetH; targetW = kBonnieTargetW;
        armSplay = 2.f;
    } else if (animIdx == 2) {
        model = &chicaModel_; fur = &furChica_; pal = palChica_;
        targetH = kChicaTargetH; targetW = kChicaTargetW;
        armSplay = -8.f;
    } else if (animIdx == 3) {
        model = &foxyModel_; fur = &furFoxy_; pal = palFoxy_;
        targetH = kFoxyTargetH; targetW = kFoxyTargetW;
        armSplay = 4.f;
    }

    float sx, sy;
    computeModelScales(*model, targetH, targetW, sx, sy);

    // Smooth visual tiers across AI 0..20:
    // 0: Sleeping/Shutdown | 1-5: Awakening | 6-10: Alert | 11-15: Aggressive | 16-19: Hostile | 20: Max Threat
    float wake = std::clamp(lvl / 4.5f, 0.f, 1.f);
    float aggro = std::clamp((lvl - 5.f) / 10.f, 0.f, 1.f);
    float hostile = std::clamp((lvl - 14.f) / 6.f, 0.f, 1.f);

    AnimPose p;
    p.idlePhase = elapsed + static_cast<float>(animIdx) * 1.85f;
    p.idleScale = 0.06f + 0.45f * wake + 0.49f * aggro;
    p.eyeGlow = (lvl < 0.15f) ? 0.f : std::clamp(0.14f + norm * 0.86f, 0.f, 1.f);

    float sleepDroopHead = (1.f - wake) * 30.f;
    float sleepDroopTorso = (1.f - wake) * 9.f;
    float aggroLean = aggro * 5.5f + hostile * 4.5f;
    float headTrackYaw = std::sin(elapsed * (0.7f + norm * 1.1f) + static_cast<float>(animIdx) * 2.1f) * (10.f * wake * (1.f - hostile * 0.65f));
    float hostileTilt = (animIdx % 2 == 0 ? 1.f : -1.f) * (aggro * 5.f + hostile * 6.5f);

    p.torsoPitchDeg = sleepDroopTorso + aggroLean;
    p.torsoYawDeg = std::sin(elapsed * 0.55f + static_cast<float>(animIdx)) * 3.5f * wake;
    p.headPitchDeg = sleepDroopHead - aggro * 6.5f - hostile * 4.0f;
    p.headYawDeg = headTrackYaw;
    p.headRollDeg = hostileTilt;
    p.jawOpenDeg = hostile * 14.f + aggro * 4.f;
    p.armLPitchDeg = (1.f - wake) * 2.f - aggro * 12.f - hostile * 10.f;
    p.armRPitchDeg = (1.f - wake) * 2.f - aggro * 12.f - hostile * 10.f;
    float finalSplay = (animIdx == 2) ? (11.f * (1.f - wake) + armSplay * wake) : armSplay;
    p.armLSplayDeg = finalSplay;
    p.armRSplayDeg = finalSplay;
    p.armLElbowDeg = 10.f + aggro * 16.f + hostile * 14.f;
    p.armRElbowDeg = 10.f + aggro * 16.f + hostile * 14.f;
    p.shoulderLiftDeg = aggro * 4.f + hostile * 5.f;

    float twitchPulse = std::sin(elapsed * (11.f + animIdx * 2.3f)) * std::cos(elapsed * (17.f + animIdx * 1.7f));
    p.twitchAmp = (twitchPulse > 0.72f) ? (aggro * 0.35f + hostile * 0.85f) : 0.f;

    // Per-character portrait framing (matched to scaled 3.48m-3.68m OBJ head/ear/hat bounds)
    // Centers full head + hat/ears + upper chest cleanly without clipping top or off-center X/Z
    float centerX = 0.00f;
    float centerY = 3.07f;
    float centerZ = 0.01f;
    float camDist = 2.18f;
    if (animIdx == 1) {
        centerX = -0.32f;
        centerY = 2.94f;
        centerZ = 0.58f;
        camDist = 2.42f;
    } else if (animIdx == 2) {
        centerX = 0.00f;
        centerY = 2.96f;
        centerZ = 0.01f;
        camDist = 2.15f;
    } else if (animIdx == 3) {
        centerX = -0.04f;
        centerY = 3.12f;
        centerZ = 0.04f;
        camDist = 2.28f;
    }

    glPushMatrix();
    glTranslatef(-centerX, -centerY, -centerZ - camDist);
    model->render(pal, fur, p, sx, sy);
    glPopMatrix();
}

void AnimatronicManager::renderExtrasShowcase(int animIdx, float yawDeg, int poseMode, float elapsed) const {
    if (animIdx == 4) {
        // Nightmare Cupcake full 360 turntable showcase
        glPushMatrix();
        glTranslatef(0.f, -0.35f + std::sin(elapsed * 2.2f) * 0.05f, -1.65f);
        glRotatef(yawDeg, 0.f, 1.f, 0.f);
        if (cupcakeModelLoaded_) {
            cupcakeModel_.renderProp(1.45f);
        }
        glPopMatrix();
        return;
    }

    const ObjModel* model = &freddyModel_;
    const sf::Texture* fur = &furFreddy_;
    AnimatronicPalette pal = palFreddy_;
    float targetH = kFreddyTargetH, targetW = kFreddyTargetW;
    float activeSplay = 3.f;
    if (animIdx == 1) {
        model = &bonnieModel_; fur = &furBonnie_; pal = palBonnie_;
        targetH = kBonnieTargetH; targetW = kBonnieTargetW;
        activeSplay = 2.f;
    } else if (animIdx == 2) {
        model = &chicaModel_; fur = &furChica_; pal = palChica_;
        targetH = kChicaTargetH; targetW = kChicaTargetW;
        activeSplay = -8.f;
    } else if (animIdx == 3) {
        model = &foxyModel_; fur = &furFoxy_; pal = palFoxy_;
        targetH = kFoxyTargetH; targetW = kFoxyTargetW;
        activeSplay = 4.f;
    }

    float sx, sy;
    computeModelScales(*model, targetH, targetW, sx, sy);

    AnimPose p;
    p.idlePhase = elapsed + static_cast<float>(animIdx) * 1.4f;
    if (poseMode == 2) {
        // SHUTDOWN POSE
        p.idleScale = 0.03f;
        p.eyeGlow = 0.f;
        p.torsoPitchDeg = 8.5f;
        p.headPitchDeg = 33.f;
        p.armLPitchDeg = 2.f;
        p.armRPitchDeg = 2.f;
        p.armLSplayDeg = (animIdx == 2) ? 11.f : 6.f;
        p.armRSplayDeg = (animIdx == 2) ? 11.f : 6.f;
        p.armLElbowDeg = 10.f;
        p.armRElbowDeg = 10.f;
    } else if (poseMode == 1) {
        // HOSTILE / HUNT POSE
        p.idleScale = 1.0f;
        p.eyeGlow = 1.0f;
        p.torsoPitchDeg = 11.f;
        p.headPitchDeg = -8.f;
        p.headRollDeg = (animIdx % 2 == 0) ? 10.f : -11.f;
        p.jawOpenDeg = 22.f;
        p.armLPitchDeg = -34.f;
        p.armRPitchDeg = (animIdx == 1) ? -58.f : -36.f;
        p.armLSplayDeg = activeSplay;
        p.armRSplayDeg = activeSplay;
        p.armLElbowDeg = 42.f;
        p.armRElbowDeg = 46.f;
        p.shoulderLiftDeg = 8.f;
        float tp = std::sin(elapsed * 13.f) * std::cos(elapsed * 19.f);
        p.twitchAmp = (tp > 0.72f) ? 0.85f : 0.15f;
    } else {
        // ACTIVE IDLE POSE
        p.idleScale = 0.85f;
        p.eyeGlow = 0.75f;
        p.headYawDeg = std::sin(elapsed * 0.7f) * 9.f;
        p.headRollDeg = std::sin(elapsed * 0.45f) * 4.f;
        p.armLPitchDeg = -10.f;
        p.armRPitchDeg = -10.f;
        p.armLSplayDeg = activeSplay;
        p.armRSplayDeg = activeSplay;
        p.armLElbowDeg = 18.f;
        p.armRElbowDeg = 18.f;
    }

    float centerX = (animIdx == 1) ? -0.24f : 0.f;
    float centerZ = (animIdx == 1) ? 0.34f : 0.f;
    glPushMatrix();
    glTranslatef(0.f, -1.89f, -4.78f);
    glRotatef(yawDeg, 0.f, 1.f, 0.f);
    glTranslatef(-centerX, 0.f, -centerZ);
    model->render(pal, fur, p, sx, sy);
    glPopMatrix();
}

void AnimatronicManager::renderMenuLurker(int animIdx, float elapsed, float eyeGlow) const {
    int idx = std::clamp(animIdx, 0, 3);
    const ObjModel* model = (idx == 0) ? &freddyModel_
                          : (idx == 1) ? &bonnieModel_
                          : (idx == 2) ? &chicaModel_ : &foxyModel_;
    const sf::Texture* fur = (idx == 0) ? &furFreddy_
                           : (idx == 1) ? &furBonnie_
                           : (idx == 2) ? &furChica_ : &furFoxy_;
    AnimatronicPalette pal = (idx == 0) ? palFreddy_
                           : (idx == 1) ? palBonnie_
                           : (idx == 2) ? palChica_ : palFoxy_;
    float targetH = (idx == 0) ? kFreddyTargetH : (idx == 1) ? kBonnieTargetH : (idx == 2) ? kChicaTargetH : kFoxyTargetH;
    float targetW = (idx == 0) ? kFreddyTargetW : (idx == 1) ? kBonnieTargetW : (idx == 2) ? kChicaTargetW : kFoxyTargetW;
    float sx, sy;
    computeModelScales(*model, targetH, targetW, sx, sy);

    AnimPose p;
    p.idlePhase = elapsed * 0.85f;
    p.idleScale = 0.65f;
    p.eyeGlow = std::clamp(eyeGlow, 0.f, 1.f);
    p.torsoPitchDeg = 6.f;
    p.headYawDeg = -14.f + std::sin(elapsed * 0.45f) * 7.f;
    p.headPitchDeg = -3.f + std::cos(elapsed * 0.6f) * 3.f;
    p.headRollDeg = -8.f + std::sin(elapsed * 0.35f) * 3.5f;
    p.armLPitchDeg = -14.f;
    p.armRPitchDeg = -22.f;
    p.armLElbowDeg = 28.f;
    p.armRElbowDeg = 34.f;
    p.shoulderLiftDeg = 5.f;
    float twitch = std::sin(elapsed * 19.f) * std::cos(elapsed * 29.f);
    p.twitchAmp = (twitch > 0.84f) ? 0.95f : 0.f;

    float cx = (idx == 1) ? -0.29f : 0.f;
    float cz = (idx == 1) ? 0.46f : 0.f;
    glPushMatrix();
    glTranslatef(1.04f, -2.76f, -2.82f);
    glRotatef(-20.f + std::sin(elapsed * 0.28f) * 5.f, 0.f, 1.f, 0.f);
    glTranslatef(-cx, 0.f, -cz);
    model->render(pal, fur, p, sx, sy);
    glPopMatrix();
}

void AnimatronicManager::renderGlitchAnimatronic(int animIdx, sf::Vector3f pos, float yawDeg, float elapsed, float walkCycle, float glitchAmp) const {
    int idx = std::clamp(animIdx, 0, 3);
    const ObjModel* model = (idx == 0) ? &freddyModel_
                          : (idx == 1) ? &bonnieModel_
                          : (idx == 2) ? &chicaModel_ : &foxyModel_;
    const sf::Texture* fur = (idx == 0) ? &furFreddy_
                           : (idx == 1) ? &furBonnie_
                           : (idx == 2) ? &furChica_ : &furFoxy_;
    AnimatronicPalette pal = (idx == 0) ? palFreddy_
                           : (idx == 1) ? palBonnie_
                           : (idx == 2) ? palChica_ : palFoxy_;
    float targetH = (idx == 0) ? kFreddyTargetH : (idx == 1) ? kBonnieTargetH : (idx == 2) ? kChicaTargetH : kFoxyTargetH;
    float targetW = (idx == 0) ? kFreddyTargetW : (idx == 1) ? kBonnieTargetW : (idx == 2) ? kChicaTargetW : kFoxyTargetW;
    float sx, sy;
    computeModelScales(*model, targetH, targetW, sx, sy);

    float ph = elapsed + static_cast<float>(idx) * 1.7f;
    float g = std::clamp(glitchAmp, 0.f, 1.0f);
    // Clean weighted sprint/chase pose: keep ObjModel's natural stride & arm swing intact (no wild flailing or teleport jitter!)
    AnimPose p;
    p.walkCycle = walkCycle;
    p.walkBlend = (walkCycle > 0.01f) ? 1.f : 0.f;
    p.chaseBlend = 0.85f;
    p.idlePhase = ph;
    p.idleScale = 0.85f;
    p.eyeGlow = 1.0f;
    // Controlled eerie head spasm bursts rather than chaotic continuous vibration
    float burst = (std::sin(ph * 11.f) * std::cos(ph * 17.f) > 0.72f) ? 1.f : 0.f;
    p.twitchAmp = 0.22f * g + 0.55f * burst * g;
    p.jawOpenDeg = 10.f + 10.f * std::abs(std::sin(ph * 6.5f));
    p.torsoPitchDeg = 8.f;
    p.torsoRollDeg = 0.f;
    p.headYawDeg = std::sin(ph * 14.f) * 8.f * burst * g;
    p.headPitchDeg = -4.f + std::cos(ph * 16.f) * 5.f * burst * g;
    p.headRollDeg = ((idx % 2 == 0) ? -6.f : 6.f) + std::sin(ph * 13.f) * 7.f * burst * g;
    p.armLPitchDeg = -14.f;
    p.armRPitchDeg = -14.f;
    p.armLElbowDeg = 28.f;
    p.armRElbowDeg = 30.f;
    p.armLSplayDeg = (idx == 2) ? -8.f : 4.f;
    p.armRSplayDeg = (idx == 2) ? -8.f : 4.f;
    p.shoulderLiftDeg = 4.f;

    glPushMatrix();
    glTranslatef(pos.x, pos.y, pos.z);
    glRotatef(yawDeg, 0.f, 1.f, 0.f);
    model->render(pal, fur, p, sx, sy);
    glPopMatrix();
}

void AnimatronicManager::renderCustomPose(int animIdx, sf::Vector3f pos, float yawDeg, const AnimPose& pose) const {
    int idx = std::clamp(animIdx, 0, 3);
    const ObjModel* model = (idx == 0) ? &freddyModel_
                          : (idx == 1) ? &bonnieModel_
                          : (idx == 2) ? &chicaModel_ : &foxyModel_;
    const sf::Texture* fur = (idx == 0) ? &furFreddy_
                           : (idx == 1) ? &furBonnie_
                           : (idx == 2) ? &furChica_ : &furFoxy_;
    AnimatronicPalette pal = (idx == 0) ? palFreddy_
                           : (idx == 1) ? palBonnie_
                           : (idx == 2) ? palChica_ : palFoxy_;
    float targetH = (idx == 0) ? kFreddyTargetH : (idx == 1) ? kBonnieTargetH : (idx == 2) ? kChicaTargetH : kFoxyTargetH;
    float targetW = (idx == 0) ? kFreddyTargetW : (idx == 1) ? kBonnieTargetW : (idx == 2) ? kChicaTargetW : kFoxyTargetW;
    float sx, sy;
    computeModelScales(*model, targetH, targetW, sx, sy);

    glPushMatrix();
    glTranslatef(pos.x, pos.y, pos.z);
    glRotatef(yawDeg, 0.f, 1.f, 0.f);
    model->render(pal, fur, pose, sx, sy);
    glPopMatrix();
}

} // namespace fnn
