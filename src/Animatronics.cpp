#include "Animatronics.h"
#include "AudioManager.h"
#include "WorldMap.h"

#ifdef _WIN32
#include <windows.h>
#endif
#include <GL/gl.h>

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

// Target > 3.0m massive dimensions
constexpr float kFreddyTargetH = 3.30f;
constexpr float kFreddyTargetW = 1.45f;
constexpr float kBonnieTargetH = 3.20f;
constexpr float kBonnieTargetW = 1.40f;
constexpr float kChicaTargetH  = 3.15f;
constexpr float kChicaTargetW  = 1.50f;
constexpr float kFoxyTargetH   = 3.35f;
constexpr float kFoxyTargetW   = 1.40f;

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
    float step = std::min(len, speed * dt);
    pos.x += (dx / len) * step;
    pos.y += (dz / len) * step;
    world.resolveCollision(pos.x, pos.y, kAnimCollisionRadius);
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
        std::ofstream err("crash_log.txt", std::ios::app);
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
            std::ofstream err("crash_log.txt", std::ios::app);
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


    (void)furFreddy_.loadFromFile(texDir + "/fur_freddy.png");
    (void)furBonnie_.loadFromFile(texDir + "/fur_bonnie.png");
    (void)furChica_.loadFromFile(texDir + "/fur_chica.png");
    (void)furFoxy_.loadFromFile(texDir + "/fur_foxy.png");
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

    // 1. Freddy (AM Encounter Rework + 6 Tactics + 60s Defense + 10s Internal Warning)
    freddyState_ = FreddyState::Inactive;
    freddyTactic_ = FreddyTactic::RoamingHunt;
    freddyPos_ = {16.0f, 2.0f};
    freddyGoal_ = {16.0f, 9.2f};
    freddyFlankMidpoint_ = {16.0f, 14.0f};
    freddyFlankReached_ = false;
    freddyYaw_ = 0.f;
    freddyWalkCycle_ = 0.f;
    freddyWalkBlend_ = 0.f;
    freddyChaseBlend_ = 0.f;
    freddyDefenseTimer_ = 0.f;
    freddyFailCountdown_ = 0.f;
    freddyTacticTimer_ = 0.f;
    freddyWaitTimer_ = 0.f;
    freddyResolvedCooldown_ = 0.f;
    freddyLastTriggeredHour_ = -1;
    freddyPendingEncounter_ = false;
    freddyJumpscareTriggered_ = false;
    freddyFaceFlashTimer_ = 0.f;
    freddyTwitching_ = false;
    lastFreddySpawn_ = {0.f, 0.f};
    freddyStuckTimer_ = 0.f;
    foxyStuckTimer_ = 0.f;
    chicaStuckTimer_ = 0.f;
    bonnieStuckTimer_ = 0.f;
    for (int i = 0; i < 4; ++i) {
        unstickTeleportTimer_[i] = 0.f;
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
    foxyGoal_ = {11.0f, 28.3f};
    foxyY_ = 0.35f;
    foxyStepT_ = 0.f;
    foxyYaw_ = 90.f;
    foxyWalkCycle_ = 0.f;
    foxyWalkBlend_ = 0.f;
    foxyChaseBlend_ = 0.f;
    foxyJawOpen_ = 0.f;
    foxyArmLPitch_ = -6.f;
    foxyArmRPitch_ = -6.f;
    foxyTorsoPitch_ = 8.f;
    foxyHeadPitch_ = -22.f;
    foxyHeadYaw_ = -14.f;
    foxyHeadRoll_ = 0.f;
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
    bonnieGoal_ = {15.0f, 28.2f};
    bonnieYaw_ = 85.f;
    bonnieWalkCycle_ = 0.f;
    bonnieWalkBlend_ = 0.f;
    bonnieChaseBlend_ = 0.f;
    bonnieHeadPitch_ = -24.f;
    bonnieArmRPitch_ = -6.f;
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
    bonnieYaw_ = 85.f;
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
        // Priority rule: Power Outage / Hunt Mode immediately cancels any active/pending Cupcake or Freddy failure warning
        cupcakeActive_ = false;
        cupcakeTriggered_ = false;
        cupcakeEnteredOffice_ = false;
        cupcakeTimer_ = 0.f;
        cupcakeCooldown_ = 15.f;
        freddyFailCountdown_ = 0.f;
        freddyPendingEncounter_ = false;
        chicaActiveBlend_ = 1.0f;

        if (!isFreddyActive()) {
            freddyState_ = FreddyState::Roaming;
            freddyTactic_ = FreddyTactic::RoamingHunt;
            freddyPos_ = {16.0f, 9.2f};
            freddyGoal_ = {15.0f, 28.2f};
            freddyFaceFlashTimer_ = 0.f;
            freddyTwitching_ = false;
            freddyDefenseTimer_ = kFreddyDefenseWindow;
        } else if (freddyState_ == FreddyState::FailureWarning) {
            freddyState_ = FreddyState::Roaming;
        }
        // Ensure Foxy steps down onto floor and can patrol the whole pizzeria
        foxyY_ = 0.0f;
        if (foxyPos_.x < 5.9f && foxyPos_.y >= 10.f && foxyPos_.y <= 16.f) {
            foxyPos_ = {6.8f, 12.9f};
        }
        huntPatrolGoal_[0] = {16.0f, 4.7f};
        huntPatrolGoal_[1] = {7.3f, 9.7f};
        huntPatrolGoal_[2] = {24.6f, 9.7f};
        huntPatrolGoal_[3] = {10.3f, 22.0f};
        bonnieStage_ = BonnieStage::ActiveHunt;
        bonnieFlickerTimer_ = 0.f;
        if (bonniePos_.x < 5.0f && bonniePos_.y < 9.0f) {
            bonniePos_ = {6.8f, 6.6f};
        }
        chicaState_ = ChicaState::Hunting;
        chicaAlertTimer_ = 0.f;
        chicaNoticeTimer_ = 0.f;
        if (validateSingleFoxyInstance() &&
            foxyStage_ != FoxyStage::Stage4_AttackLeftDoor &&
            foxyStage_ != FoxyStage::Stage4_OfficeSearch) {
            transitionFoxyStage(FoxyStage::Stage4_OfficeSearch);
            foxyPos_ = {6.8f, 12.9f};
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
        freddyState_ = FreddyState::Inactive;
        freddyPos_ = {16.0f, 2.0f};
        freddyDefenseTimer_ = 0.f;
        freddyFailCountdown_ = 0.f;
        freddyFaceFlashTimer_ = 0.f;
        freddyTwitching_ = false;

        bonnieStage_ = BonnieStage::Stage1_HeadDown;
        bonniePos_ = {2.8f, 6.2f};
        bonnieYaw_ = 85.f;
        bonnieStageTimer_ = (activeDiff_.bonnie == 0) ? 9999.f : std::max(12.f, 46.f - activeDiff_.bonnie * 1.55f);
        bonnieFlickerTimer_ = 0.f;

        chicaState_ = ChicaState::ReturningToKitchen;
        chicaAlertTimer_ = 0.f;
        chicaNoticeTimer_ = 0.f;
        chicaRoamTimer_ = (activeDiff_.chica == 0) ? 9999.f : std::max(10.f, 44.f - activeDiff_.chica * 1.55f);
        cupcakeActive_ = false;
        cupcakeTriggered_ = false;

        if (validateSingleFoxyInstance()) {
            transitionFoxyStage(FoxyStage::ReturningToCove);
            foxyFlashTimer_ = 0.f;
            foxyBlockedOnce_ = false;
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
        isFreddyActive() && !freddyTwitching_,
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
        s.isPreparingAttack = (i == 3 && (foxyStage_ == FoxyStage::Stage3_FullyOpen || foxyStage_ == FoxyStage::Stage4_FinalReady)) ||
                              (i == 2 && (chicaState_ == ChicaState::Alerted || chicaState_ == ChicaState::WatchingPlayer)) ||
                              (i == 1 && bonnieStage_ == BonnieStage::Stage4_ExtremeCloseUp);
        s.isAttacking = (i == 0 && isFreddyActive()) ||
                        (i == 1 && bonnieStage_ == BonnieStage::ActiveHunt) ||
                        (i == 2 && (chicaState_ == ChicaState::AggressivePursuit || chicaState_ == ChicaState::Hunting || chicaState_ == ChicaState::RecoveryWindow)) ||
                        (i == 3 && (foxyStage_ == FoxyStage::Stage4_AttackLeftDoor || foxyStage_ == FoxyStage::Stage4_OfficeSearch));

        if (i == 3 && (foxyStage_ == FoxyStage::Stage4_AttackLeftDoor || foxyStage_ == FoxyStage::Stage4_FinalReady)) {
            s.attackZone = AttackZone::LeftDoor;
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
                                        std::mt19937& rng) {
    if (!wantsMove) {
        stuckWindowTimer_[selfIdx] = 0.f;
        stuckWindowPos_[selfIdx] = pos;
        unstickTeleportTimer_[selfIdx] = 0.f;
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
            goal = pickDispersedSpot(selfIdx, pos, world, rng, 4.5f);
            unstickTeleportTimer_[selfIdx] += 0.75f;
            if (unstickTeleportTimer_[selfIdx] >= 4.5f) {
                unstickTeleportTimer_[selfIdx] = 0.f;
                pos = pickValidFreddySpawnChecked(world, {15.0f, 28.2f}, pos, rng);
                goal = pickDispersedSpot(selfIdx, pos, world, rng, 5.0f);
            }
            return true;
        } else {
            unstickTeleportTimer_[selfIdx] = 0.f;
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
                                          AudioManager& audio,
                                          std::mt19937& rng) {
    AIUpdateEvents ev;
    (void)cameraOpen;
    (void)currentCamIdx;
    elapsedAi_ += dt;
    syncSharedStates(world);
    std::uniform_real_distribution<float> pitchDist(0.92f, 1.08f);

    if (powerOutage_) {
        audio.setReverseMusicBoxActive(false);
        audio.setFoxyRunningAudio(false, {0.f, 0.f, 0.f});
        audio.updateFreddlesAudio(false, {freddyPos_.x, 2.2f, freddyPos_.y}, dist2D(freddyPos_, playerPos));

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

            bool oscStuck = recoverIfStuck(i, pos, huntPatrolGoal_[i], true, dt, world, rng);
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
    audio.updateAnimatronicBreathing3D(hasBreathSource && nearestActiveDist < 7.2f, {nearestBreathPos.x, 1.65f, nearestBreathPos.y}, nearestActiveDist);

    // ---------------------------------------------------------
    // 1. FREDDY - AM ENCOUNTER SYSTEM, 6 HUNTING TACTICS, 60s DEFENSE & 10s INTERNAL WARNING
    // ---------------------------------------------------------
    bool freddyMoving = false;
    auto selectFreddyTactic = [&](bool allowWait) {
        const sf::Vector2f leftDoorSpot{11.45f, 28.30f};
        const sf::Vector2f rightDoorSpot{18.55f, 28.30f};
        float wLeft     = leftDoorClosedNow ? 0.25f : 1.35f;
        float wRight    = rightDoorClosedNow ? 0.25f : 1.35f;
        float wRoam     = 1.15f;
        float wStalk    = 1.25f + (cameraOpen ? 0.35f : 0.f);
        float wIndirect = 1.10f;
        float wWait     = allowWait ? (0.85f + (activeDiff_.freddy < 12 ? 0.25f : 0.f)) : 0.f;

        if (foxyStage_ == FoxyStage::Stage4_AttackLeftDoor) wLeft *= 0.30f;
        if (chicaState_ == ChicaState::AggressivePursuit || chicaState_ == ChicaState::Hunting) wRight *= 0.45f;

        float totalW = wLeft + wRight + wRoam + wStalk + wIndirect + wWait;
        std::uniform_real_distribution<float> pick(0.f, totalW);
        float r = pick(rng);
        std::uniform_real_distribution<float> tDur(9.5f, 17.5f);
        freddyTacticTimer_ = tDur(rng);
        freddyFlankReached_ = false;

        if ((r -= wLeft) <= 0.f) {
            freddyTactic_ = FreddyTactic::LeftDoorApproach;
            freddyState_ = FreddyState::ApproachingLeft;
            freddyGoal_ = leftDoorSpot;
        } else if ((r -= wRight) <= 0.f) {
            freddyTactic_ = FreddyTactic::RightDoorApproach;
            freddyState_ = FreddyState::ApproachingRight;
            freddyGoal_ = rightDoorSpot;
        } else if ((r -= wRoam) <= 0.f) {
            freddyTactic_ = FreddyTactic::RoamingHunt;
            freddyState_ = FreddyState::Roaming;
            freddyGoal_ = pickDispersedSpot(0, freddyPos_, world, rng, 5.5f);
        } else if ((r -= wStalk) <= 0.f) {
            freddyTactic_ = FreddyTactic::Stalking;
            freddyState_ = FreddyState::Stalking;
            freddyGoal_ = pickDispersedSpot(0, freddyPos_, world, rng, 4.0f);
            freddyWaitTimer_ = 0.f;
        } else if ((r -= wIndirect) <= 0.f) {
            freddyTactic_ = FreddyTactic::IndirectApproach;
            static const std::array<sf::Vector2f, 4> kFlanks = {{{7.3f, 9.7f}, {24.6f, 9.7f}, {10.3f, 22.0f}, {19.7f, 22.0f}}};
            std::uniform_int_distribution<size_t> fi(0, kFlanks.size() - 1);
            freddyFlankMidpoint_ = kFlanks[fi(rng)];
            freddyGoal_ = freddyFlankMidpoint_;
            freddyState_ = (leftDoorClosedNow && !rightDoorClosedNow) ? FreddyState::ApproachingRight : FreddyState::ApproachingLeft;
        } else {
            freddyTactic_ = FreddyTactic::WaitingAmbush;
            freddyState_ = FreddyState::Waiting;
            std::uniform_real_distribution<float> wDur(5.5f, 11.0f);
            freddyWaitTimer_ = wDur(rng);
            freddyGoal_ = freddyPos_;
        }
    };

    if (director_.isAnimatronicActive(0, currentHour) || powerOutage_) {
        // Trigger a single-instance Freddy encounter opportunity on each new AM (1 AM..5 AM)
        if (!powerOutage_ && currentHour >= 1 && currentHour <= 5 && currentHour > freddyLastTriggeredHour_) {
            freddyLastTriggeredHour_ = currentHour;
            float spawnChance = std::clamp(0.45f + static_cast<float>(activeDiff_.freddy) * 0.032f +
                                           static_cast<float>(currentHour) * 0.06f, 0.45f, 0.96f);
            std::uniform_real_distribution<float> u01(0.f, 1.f);
            if (u01(rng) <= spawnChance) {
                if (freddyState_ == FreddyState::Inactive) {
                    freddyState_ = FreddyState::Spawning;
                } else if (isFreddyActive() || freddyState_ == FreddyState::EncounterResolved) {
                    freddyPendingEncounter_ = true;
                }
            }
        }

        if (freddyState_ == FreddyState::EncounterResolved) {
            freddyResolvedCooldown_ -= dt;
            if (freddyResolvedCooldown_ <= 0.f) {
                freddyState_ = FreddyState::Inactive;
                freddyPos_ = {16.0f, 2.0f};
            }
        } else if (freddyState_ == FreddyState::Inactive) {
            if (freddyPendingEncounter_ && !powerOutage_) {
                OpportunityContext fCtx;
                fCtx.currentHour = currentHour;
                fCtx.distToOffice = 18.f;
                fCtx.isHighThreatAction = true;
                fCtx.activeHighThreats = activeHighThreats;
                fCtx.stateWeight = 1.15f;
                if (director_.evaluateOpportunity(0, dt, fCtx)) {
                    freddyPendingEncounter_ = false;
                    freddyState_ = FreddyState::Spawning;
                }
            }
        } else if (freddyState_ == FreddyState::Spawning) {
            freddyFaceFlashTimer_ = 0.f;
            freddyTwitching_ = false;
            freddyStuckTimer_ = 0.f;
            freddyDefenseTimer_ = kFreddyDefenseWindow;
            freddyFailCountdown_ = 0.f;
            freddyJumpscareTriggered_ = false;
            freddyPos_ = pickValidFreddySpawnChecked(world, playerPos, lastFreddySpawn_, rng);
            lastFreddySpawn_ = freddyPos_;
            selectFreddyTactic(false);
            freddyYaw_ = yawTowards(freddyPos_, freddyGoal_);
            director_.notifyMajorEvent(0);
            audio.play3D("freddy_laugh", AudioBus::Animatronic, {freddyPos_.x, 2.8f, freddyPos_.y}, 90.f, 0.92f);
        } else if (freddyState_ == FreddyState::FailureWarning) {
            // Internal 10-second countdown after the 60s defense window expires (NO UI display)
            freddyTwitching_ = false;
            freddyFaceFlashTimer_ = 0.f;
            freddyFailCountdown_ -= dt;
            freddyMoving = true;
            freddyGoal_ = playerPos;
            sf::Vector2f nextWp = world.nextNavTarget(freddyPos_, freddyGoal_, kAnimCollisionRadius);
            float speed = 2.55f + static_cast<float>(activeDiff_.freddy) * 0.045f;
            sf::Vector2f prevPos = freddyPos_;
            bool movedOk = moveWithCrowdAvoidance(0, freddyPos_, freddyYaw_, nextWp, speed, dt, world, rng, false, &freddyGoal_, true);
            float moved = dist2D(prevPos, freddyPos_);
            if (movedOk && moved > 0.003f) freddyWalkCycle_ += moved * 2.9f;

            if (freddyFailCountdown_ <= 0.f && !freddyJumpscareTriggered_) {
                freddyJumpscareTriggered_ = true;
                freddyState_ = FreddyState::Jumpscare;
                ev.killerName = "NIGHTMARE FREDDY";
                ev.killerModelIndex = 0;
                return ev;
            }
        } else if (isFreddyActive()) {
            // Active 60-second defense window (internal only; never displayed on UI)
            if (!powerOutage_) {
                freddyDefenseTimer_ -= dt;
                if (freddyDefenseTimer_ <= 0.f) {
                    freddyDefenseTimer_ = 0.f;
                    freddyFailCountdown_ = kFreddyFailCountdown;
                    freddyState_ = FreddyState::FailureWarning;
                    freddyTwitching_ = false;
                    freddyFaceFlashTimer_ = 0.f;
                    audio.play3D("freddy_laugh", AudioBus::Animatronic, {freddyPos_.x, 2.8f, freddyPos_.y}, 95.f, 0.80f);
                }
            }

            if (freddyState_ != FreddyState::FailureWarning) {
                bool faceLit = flashlightOn && isFaceLitByFlashlight(playerPos, playerYawDeg, playerPitchDeg, playerEyeHeight, freddyPos_, 2.90f, world, kFreddyFaceFlashMaxDist);

                if (faceLit && !powerOutage_) {
                    freddyTwitching_ = true;
                    freddyStuckTimer_ = 0.f;
                    freddyYaw_ = turnTowardsAngle(freddyYaw_, yawTowards(freddyPos_, playerPos), 240.f * dt);
                    freddyFaceFlashTimer_ += dt;
                    if (freddyFaceFlashTimer_ >= kFlashRepelDuration) {
                        // Encounter resolved cleanly — NO +1 Hour reward!
                        freddyFaceFlashTimer_ = 0.f;
                        freddyTwitching_ = false;
                        freddyDefenseTimer_ = 0.f;
                        freddyFailCountdown_ = 0.f;
                        freddyState_ = FreddyState::EncounterResolved;
                        freddyResolvedCooldown_ = 1.5f;
                        releaseAttackReservations(0);
                        director_.scheduleCooldown(0, 14.f, 24.f);
                        audio.play3D("freddy_laugh", AudioBus::Animatronic, {freddyPos_.x, 2.8f, freddyPos_.y}, 85.f, 1.08f);
                    }
                } else {
                    freddyTwitching_ = false;
                    freddyFaceFlashTimer_ = 0.f;

                    bool seesPlayer = dist2D(freddyPos_, playerPos) < 13.5f &&
                                      world.hasClearPath(freddyPos_.x, freddyPos_.y, playerPos.x, playerPos.y, kAnimCollisionRadius);
                    if (powerOutage_) {
                        freddyGoal_ = playerPos;
                        freddyMoving = true;
                    } else if (freddyState_ == FreddyState::Waiting) {
                        freddyWaitTimer_ -= dt;
                        freddyMoving = false;
                        freddyYaw_ = turnTowardsAngle(freddyYaw_, yawTowards(freddyPos_, playerPos), 90.f * dt);
                        if (freddyWaitTimer_ <= 0.f || seesPlayer) {
                            selectFreddyTactic(false);
                        }
                    } else {
                        freddyMoving = true;
                        freddyTacticTimer_ -= dt;
                        if (freddyTactic_ == FreddyTactic::IndirectApproach && !freddyFlankReached_) {
                            freddyGoal_ = freddyFlankMidpoint_;
                            if (dist2D(freddyPos_, freddyFlankMidpoint_) < 1.5f) {
                                freddyFlankReached_ = true;
                                freddyGoal_ = (freddyState_ == FreddyState::ApproachingRight)
                                            ? sf::Vector2f{18.55f, 28.30f} : sf::Vector2f{11.45f, 28.30f};
                            }
                        } else if (freddyState_ == FreddyState::ApproachingLeft) {
                            if (leftDoorClosedNow && dist2D(freddyPos_, {11.45f, 28.30f}) < 3.2f) {
                                selectFreddyTactic(true);
                            } else {
                                freddyGoal_ = seesPlayer ? playerPos : sf::Vector2f{11.45f, 28.30f};
                            }
                        } else if (freddyState_ == FreddyState::ApproachingRight) {
                            if (rightDoorClosedNow && dist2D(freddyPos_, {18.55f, 28.30f}) < 3.2f) {
                                selectFreddyTactic(true);
                            } else {
                                freddyGoal_ = seesPlayer ? playerPos : sf::Vector2f{18.55f, 28.30f};
                            }
                        } else if (freddyState_ == FreddyState::Stalking) {
                            if (freddyWaitTimer_ > 0.f) {
                                freddyWaitTimer_ -= dt;
                                freddyMoving = false;
                                freddyYaw_ = turnTowardsAngle(freddyYaw_, yawTowards(freddyPos_, playerPos), 120.f * dt);
                            } else if (dist2D(freddyPos_, freddyGoal_) < 1.5f) {
                                freddyWaitTimer_ = 2.8f;
                                freddyGoal_ = pickDispersedSpot(0, freddyPos_, world, rng, 4.5f);
                            }
                        } else {
                            if (seesPlayer) {
                                freddyGoal_ = playerPos;
                            } else if (dist2D(freddyPos_, freddyGoal_) < 1.4f) {
                                freddyGoal_ = pickDispersedSpot(0, freddyPos_, world, rng, 5.5f);
                            }
                        }

                        if (freddyTacticTimer_ <= 0.f && !seesPlayer) {
                            OpportunityContext tCtx;
                            tCtx.currentHour = currentHour;
                            tCtx.distToOffice = dist2D(freddyPos_, world.getOfficeCenter());
                            tCtx.cameraWatched = cameraOpen && (currentCamIdx == 0);
                            tCtx.doorClosed = leftDoorClosedNow || rightDoorClosedNow;
                            tCtx.stateWeight = 1.0f;
                            if (director_.evaluateOpportunity(0, dt, tCtx) || freddyTacticTimer_ < -4.f) {
                                selectFreddyTactic(true);
                            }
                        }
                    }

                    if (freddyMoving) {
                        sf::Vector2f nextWp = world.nextNavTarget(freddyPos_, freddyGoal_, kAnimCollisionRadius);
                        float dScale = static_cast<float>(activeDiff_.freddy) * 0.04f;
                        float baseSpd = (freddyState_ == FreddyState::Stalking) ? 1.55f
                                      : (seesPlayer || powerOutage_ ? 2.35f : 1.95f);
                        float speed = baseSpd + dScale * (freddyState_ == FreddyState::Stalking ? 0.55f : 0.85f);
                        sf::Vector2f prevPos = freddyPos_;
                        bool movedOk = moveWithCrowdAvoidance(0, freddyPos_, freddyYaw_, nextWp, speed, dt, world, rng, !seesPlayer, &freddyGoal_, seesPlayer);
                        float moved = dist2D(prevPos, freddyPos_);
                        if (movedOk && moved > 0.003f) {
                            freddyWalkCycle_ += moved * 2.9f;
                            freddyStuckTimer_ = 0.f;
                        } else {
                            freddyStuckTimer_ += dt;
                            if (freddyStuckTimer_ > 0.85f) {
                                freddyStuckTimer_ = 0.f;
                                freddyGoal_ = pickDispersedSpot(0, freddyPos_, world, rng, 4.5f);
                            }
                        }
                    }
                }

                if (isFreddyActive() &&
                    !freddyJumpscareTriggered_ &&
                    dist2D(freddyPos_, playerPos) < kAnimKillDist &&
                    world.hasLineOfSight(freddyPos_.x, freddyPos_.y, playerPos.x, playerPos.y)) {
                    freddyJumpscareTriggered_ = true;
                    freddyState_ = FreddyState::Jumpscare;
                    ev.killerName = "NIGHTMARE FREDDY";
                    ev.killerModelIndex = 0;
                    return ev;
                }
            }
        }
    }
    freddyWalkBlend_ = approach(freddyWalkBlend_, freddyMoving ? 1.f : 0.f, 7.0f, dt);
    freddyChaseBlend_ = approach(freddyChaseBlend_, (isFreddyActive() && !freddyTwitching_) ? 1.f : 0.f, 5.5f, dt);
    audio.updateFreddlesAudio(isFreddyActive(), {freddyPos_.x, 2.2f, freddyPos_.y}, dist2D(freddyPos_, playerPos));

    // ---------------------------------------------------------
    // 2. FOXY - SINGLE PERSISTENT INSTANCE CONTROLLER
    // ---------------------------------------------------------
    bool foxyIsRunning = false;
    bool foxyMoving = false;
    if (validateSingleFoxyInstance() && (director_.isAnimatronicActive(3, currentHour) || powerOutage_)) {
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
                    foxyPos_ = {3.45f, 12.9f};
                    foxyY_ = 0.28f;
                    foxyStageTimer_ = baseT * 0.80f + jitter(rng);
                } else if (foxyStage_ == FoxyStage::Stage2_SlightlyOpen) {
                    transitionFoxyStage(FoxyStage::Stage3_FullyOpen);
                    foxyPos_ = {5.15f, 12.9f};
                    foxyStageTimer_ = baseT * 0.70f + jitter(rng);
                } else if (foxyStage_ == FoxyStage::Stage3_FullyOpen) {
                    transitionFoxyStage(FoxyStage::Stage4_FinalReady);
                    foxyPos_ = {5.35f, 12.9f};
                    foxyY_ = 0.0f;
                    foxyStageTimer_ = std::max(4.5f, baseT * 0.45f);
                } else if (foxyStage_ == FoxyStage::Stage4_FinalReady) {
                    transitionFoxyStage(FoxyStage::Stage4_AttackLeftDoor);
                    foxyPos_ = {6.8f, 12.9f};
                    foxyY_ = 0.0f;
                    foxyFlashTimer_ = 0.f;
                    foxyBlockedOnce_ = false;
                }
                foxyYaw_ = 90.f;
            }
        } else if (foxyStage_ == FoxyStage::Stage4_AttackLeftDoor) {
            acquireAttackReservation(3, AttackZone::LeftDoor, 12.0f);
            const auto& doors = world.getDoors();
            bool leftDoorClosed = (!doors.empty() && doors[0].closed && !powerOutage_);

            if (leftDoorClosed && !foxyBlockedOnce_ &&
                foxyPos_.x >= 10.1f && foxyPos_.x <= 12.2f && std::abs(foxyPos_.y - 28.3f) < 2.2f) {
                foxyBlockedOnce_ = true;
                releaseAttackReservations(3);
                transitionFoxyStage(FoxyStage::ReturningToCove);
                audio.play3D("door_slam", AudioBus::Animatronic, {doors[0].x, 1.8f, doors[0].z}, 95.f, 0.85f);
            } else if (!leftDoorClosed && foxyPos_.x >= 12.2f && std::abs(foxyPos_.y - 28.3f) < 2.8f) {
                releaseAttackReservations(3);
                acquireAttackReservation(3, AttackZone::Office, 10.0f);
                transitionFoxyStage(FoxyStage::Stage4_OfficeSearch);
                foxyGoal_ = playerPos;
                foxyFlashTimer_ = 0.f;
            } else {
                sf::Vector2f target = powerOutage_ ? playerPos : sf::Vector2f{11.5f, 28.3f};
                if (!leftDoorClosed && dist2D(foxyPos_, {11.5f, 28.3f}) < 1.2f) {
                    target = {13.0f, 28.3f};
                }
                foxyGoal_ = target;
                sf::Vector2f nextWp = world.nextNavTarget(foxyPos_, target, kAnimCollisionRadius);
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
                sf::Vector2f nextWp = world.nextNavTarget(foxyPos_, foxyGoal_, kAnimCollisionRadius);
                float searchSpeed = seesPlayer ? 3.25f : 2.35f;
                moveWithCrowdAvoidance(3, foxyPos_, foxyYaw_, nextWp, searchSpeed, dt, world, rng, !seesPlayer, &foxyGoal_, seesPlayer);
                foxyWalkCycle_ += dt * 8.2f;
            }

            if (dist2D(foxyPos_, playerPos) < kAnimKillDist &&
                world.hasLineOfSight(foxyPos_.x, foxyPos_.y, playerPos.x, playerPos.y)) {
                ev.killerName = "NIGHTMARE FOXY";
                ev.killerModelIndex = 3;
                return ev;
            }
        } else if (foxyStage_ == FoxyStage::ReturningToCove) {
            sf::Vector2f stageApproach{4.55f, 12.9f};
            foxyGoal_ = stageApproach;
            sf::Vector2f nextWp = world.nextNavTarget(foxyPos_, stageApproach, kAnimCollisionRadius);
            moveWithCrowdAvoidance(3, foxyPos_, foxyYaw_, nextWp, 3.1f, dt, world, rng, false, &foxyGoal_, false);
            foxyWalkCycle_ += dt * 8.2f;
            foxyMoving = true;

            if (dist2D(foxyPos_, stageApproach) < 0.85f) {
                transitionFoxyStage(FoxyStage::SteppingOntoStage);
                foxyStepT_ = 0.f;
            }
        } else if (foxyStage_ == FoxyStage::SteppingOntoStage) {
            foxyStepT_ = std::min(1.f, foxyStepT_ + dt / 1.15f);
            float s = foxyStepT_ * foxyStepT_ * (3.f - 2.f * foxyStepT_);
            foxyPos_.x = 4.55f + (2.85f - 4.55f) * s;
            foxyPos_.y = 12.9f;
            foxyY_ = 0.35f * s + std::sin(foxyStepT_ * kPi) * 0.12f;
            foxyWalkCycle_ += dt * 7.5f;
            foxyYaw_ = -90.f + 180.f * s;
            foxyMoving = true;

            if (foxyStepT_ >= 1.f) {
                releaseAttackReservations(3);
                transitionFoxyStage(FoxyStage::Stage1_CurtainsClosed);
                foxyPos_ = {2.85f, 12.9f};
                foxyY_ = 0.35f;
                foxyYaw_ = 90.f;
                foxyStageTimer_ = (activeDiff_.foxy == 0) ? 9999.f : std::max(10.f, 42.f - activeDiff_.foxy * 1.45f);
                foxyBlockedOnce_ = false;
            }
        }
    }
    float targetFoxyJaw = 24.f;
    float targetFoxyArmL = -12.f, targetFoxyArmR = -12.f;
    float targetFoxyTorsoP = 0.f, targetFoxyHeadP = 0.f, targetFoxyHeadY = 0.f, targetFoxyHeadR = 0.f;
    float targetFoxyPoseBlend = foxyMoving ? 1.f : 0.f;

    if (foxyStage_ == FoxyStage::Stage1_CurtainsClosed) {
        foxyY_ = approach(foxyY_, 0.35f, 1.5f, dt);
        float idleBreath = std::sin(elapsedAi_ * 1.4f);
        targetFoxyJaw = 2.f + std::max(0.f, idleBreath) * 2.f;
        targetFoxyArmL = -6.f + idleBreath * 2.5f;
        targetFoxyArmR = -6.f - idleBreath * 2.0f;
        targetFoxyTorsoP = 7.f + idleBreath * 1.6f;
        targetFoxyHeadP = -18.f + idleBreath * 2.5f;
        targetFoxyHeadY = -12.f + std::sin(elapsedAi_ * 0.7f) * 4.5f;
        targetFoxyHeadR = -4.f;
    } else if (foxyStage_ == FoxyStage::Stage2_SlightlyOpen) {
        foxyY_ = approach(foxyY_, 0.25f, 1.5f, dt);
        float watch = std::sin(elapsedAi_ * 1.8f);
        targetFoxyJaw = 10.f + std::abs(watch) * 3.f;
        targetFoxyArmL = -18.f + watch * 3.5f;
        targetFoxyArmR = -10.f - watch * 2.5f;
        targetFoxyTorsoP = -2.f + watch * 1.5f;
        targetFoxyHeadP = 5.f;
        targetFoxyHeadY = 12.f + std::sin(elapsedAi_ * 0.9f) * 6.5f;
        targetFoxyHeadR = 8.f;
    } else if (foxyStage_ == FoxyStage::Stage3_FullyOpen) {
        // Step smoothly down off Pirate Cove stage onto the pizzeria floor (y = 0.0)
        foxyY_ = approach(foxyY_, 0.0f, 1.8f, dt);
        float stepIdle = std::sin(elapsedAi_ * 2.6f);
        targetFoxyJaw = 20.f;
        targetFoxyArmL = -30.f + stepIdle * 4.f;
        targetFoxyArmR = 18.f - stepIdle * 4.f;
        targetFoxyTorsoP = 14.f + stepIdle * 1.8f;
        targetFoxyHeadP = -5.f;
        targetFoxyHeadY = stepIdle * 5.f;
        targetFoxyHeadR = -5.f;
        targetFoxyPoseBlend = (foxyY_ > 0.02f) ? 0.55f : 0.25f;
        foxyWalkCycle_ = (foxyY_ > 0.02f) ? (foxyWalkCycle_ + dt * 5.5f) : 0.85f;
    } else if (foxyStage_ == FoxyStage::Stage4_FinalReady) {
        foxyY_ = approach(foxyY_, 0.0f, 3.0f, dt);
        targetFoxyJaw = 30.f;
        targetFoxyArmL = -48.f; targetFoxyArmR = -42.f;
        targetFoxyTorsoP = 22.f + std::sin(elapsedAi_ * 6.5f) * 2.0f;
        targetFoxyHeadP = 10.f;
        targetFoxyHeadY = std::sin(elapsedAi_ * 4.5f) * 4.5f;
        targetFoxyHeadR = 4.f;
        targetFoxyPoseBlend = 0.55f;
        foxyWalkCycle_ = 1.35f;
    }

    foxyWalkBlend_ = approach(foxyWalkBlend_, targetFoxyPoseBlend, 6.0f, dt);
    foxyChaseBlend_ = approach(foxyChaseBlend_, (foxyStage_ == FoxyStage::Stage4_AttackLeftDoor || foxyStage_ == FoxyStage::Stage4_OfficeSearch) ? 1.f : 0.f, 6.0f, dt);
    foxyJawOpen_ = approach(foxyJawOpen_, targetFoxyJaw, 5.5f, dt);
    foxyArmLPitch_ = approach(foxyArmLPitch_, targetFoxyArmL, 5.5f, dt);
    foxyArmRPitch_ = approach(foxyArmRPitch_, targetFoxyArmR, 5.5f, dt);
    foxyTorsoPitch_ = approach(foxyTorsoPitch_, targetFoxyTorsoP, 5.5f, dt);
    foxyHeadPitch_ = approach(foxyHeadPitch_, targetFoxyHeadP, 5.5f, dt);
    foxyHeadYaw_ = approach(foxyHeadYaw_, targetFoxyHeadY, 5.5f, dt);
    foxyHeadRoll_ = approach(foxyHeadRoll_, targetFoxyHeadR, 5.5f, dt);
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
    } else {
        chicaActiveBlend_ = std::max(0.0f, chicaActiveBlend_ - dt * 0.50f);
        chicaState_ = ChicaState::InKitchen;
        chicaMovingInKitchen_ = false;
        chicaPos_ = {27.2f, 20.6f};
        chicaYaw_ = 225.f;
        chicaLookYaw_ = approach(chicaLookYaw_, 0.f, 4.f, dt);
        chicaLookPitch_ = approach(chicaLookPitch_, 32.f, 18.f, dt);
        chicaArmRaise_ = approach(chicaArmRaise_, 4.f, 12.f, dt);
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
                    chicaMoving = true;
                    chicaPos_ = moveTowards(chicaPos_, chicaGoal_, 1.05f, dt, world);
                    chicaYaw_ = turnTowardsAngle(chicaYaw_, yawTowards(chicaPos_, chicaGoal_), 155.f * dt);
                    chicaWalkCycle_ += dt * 4.5f;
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
                    audio.play3D("clank_kitchen", AudioBus::Animatronic, {chicaPos_.x, 1.8f, chicaPos_.y}, 100.f, 0.85f);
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
            chicaWalkCycle_ += chicaMoving ? (dt * 14.0f) : 0.f;
            if (!chicaMoving) {
                recoverIfStuck(2, chicaPos_, chicaGoal_, true, dt, world, rng);
            }
        } else if (chicaState_ == ChicaState::RecoveryWindow) {
            if (musicBoxLevel > 8.f) {
                chicaState_ = ChicaState::ReturningNotice;
                chicaNoticeTimer_ = 0.85f;
            } else {
                chicaMoving = true;
                chicaChasing = true;
                chicaRecoveryTimer_ -= dt;
                chicaGoal_ = playerPos;
                sf::Vector2f nextWp = world.nextNavTarget(chicaPos_, playerPos, kAnimCollisionRadius);
                moveWithCrowdAvoidance(2, chicaPos_, chicaYaw_, nextWp, 2.0f + night * 0.1f, dt, world, rng, false, &chicaGoal_, true);
                chicaWalkCycle_ += dt * 7.2f;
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
            chicaWalkCycle_ += chicaMoving ? (dt * 7.0f) : 0.f;
            recoverIfStuck(2, chicaPos_, chicaGoal_, true, dt, world, rng);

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
            chicaWalkCycle_ += chicaMoving ? (dt * 9.0f) : 0.f;
            recoverIfStuck(2, chicaPos_, chicaGoal_, true, dt, world, rng);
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
    // 4. WITHERED BONNIE - 4-STAGE BACKSTAGE OR POWER OUTAGE HUNT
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
            recoverIfStuck(1, bonniePos_, bonnieGoal_, true, dt, world, rng);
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
                    bonniePos_ = {2.9f, 6.2f};
                    bonnieYaw_ = 82.f;
                    bonnieStageTimer_ = baseT * 0.90f + jitter(rng);
                } else if (bonnieStage_ == BonnieStage::Stage2_RedEyes) {
                    bonnieStage_ = BonnieStage::Stage3_ApproachingDoor;
                    bonniePos_ = {3.8f, 6.4f};
                    bonnieYaw_ = 80.f;
                    bonnieStageTimer_ = baseT * 0.80f + jitter(rng);
                } else if (bonnieStage_ == BonnieStage::Stage3_ApproachingDoor) {
                    bonnieStage_ = BonnieStage::Stage4_ExtremeCloseUp;
                    bonniePos_ = {4.35f, 6.6f};
                    bonnieYaw_ = 78.f;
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

        if (dist2D(bonniePos_, playerPos) < kAnimKillDist &&
            world.hasLineOfSight(bonniePos_.x, bonniePos_.y, playerPos.x, playerPos.y)) {
            ev.killerName = "WITHERED BONNIE";
            ev.killerModelIndex = 1;
            return ev;
        }
    }
    bool bonnieS4 = (bonnieStage_ == BonnieStage::Stage4_ExtremeCloseUp ||
                     bonnieStage_ == BonnieStage::Stage4_FlickerWarning);
    float targetBonnieHead = (bonnieStage_ == BonnieStage::Stage1_HeadDown) ? -24.f : 4.f;
    float targetBonnieArmR = bonnieS4 ? -76.f : -6.f;
    bonnieWalkBlend_ = approach(bonnieWalkBlend_, bonnieMoving ? 1.f : 0.f, 7.0f, dt);
    bonnieChaseBlend_ = approach(bonnieChaseBlend_, (bonnieStage_ == BonnieStage::ActiveHunt) ? 1.f : 0.f, 5.5f, dt);
    bonnieHeadPitch_ = approach(bonnieHeadPitch_, targetBonnieHead, 6.0f, dt);
    bonnieArmRPitch_ = approach(bonnieArmRPitch_, targetBonnieArmR, 6.0f, dt);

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
            isFreddyActive(),
            bonnieStage_ == BonnieStage::ActiveHunt,
            chicaChasing,
            foxyIsRunning
        };
        const bool canTeleportArr[4] = {
            isFreddyActive() && !freddyTwitching_,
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
            audio.updateAnimatronicWalkAudio(i, activeArr[i], trulyMoving, isRunArr[i], {posPtr[i]->x, 1.4f, posPtr[i]->y});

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
    }

    return ev;
}

bool AnimatronicManager::resolvePlayerCollision(sf::Vector2f& playerPos,
                                                float playerRadius,
                                                const WorldMap& world,
                                                std::string& outKillerName,
                                                int& outKillerIdx) const {
    const float kAnimPhysicalRadius = 0.52f;
    const float minSep = kAnimPhysicalRadius + playerRadius;

    struct Entry {
        bool active;
        sf::Vector2f pos;
        const char* name;
        int idx;
    };
    const Entry entries[4] = {
        {isFreddyActive(), freddyPos_, "NIGHTMARE FREDDY", 0},
        {true, bonniePos_, "WITHERED BONNIE", 1},
        {true, chicaPos_, "NIGHTMARE CHICA", 2},
        {validateSingleFoxyInstance(), foxyPos_, "NIGHTMARE FOXY", 3}
    };

    bool touched = false;
    for (const auto& e : entries) {
        if (!e.active) continue;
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
            outKillerName = e.name;
            outKillerIdx = e.idx;
            touched = true;
        }
    }
    return touched;
}

void AnimatronicManager::renderAll3D() const {
    float freddyXZ, freddyY, bonnieXZ, bonnieY, chicaXZ, chicaY, foxyXZ, foxyY;
    computeModelScales(freddyModel_, kFreddyTargetH, kFreddyTargetW, freddyXZ, freddyY);
    computeModelScales(bonnieModel_, kBonnieTargetH, kBonnieTargetW, bonnieXZ, bonnieY);
    computeModelScales(chicaModel_,  kChicaTargetH,  kChicaTargetW,  chicaXZ,  chicaY);
    computeModelScales(foxyModel_,   kFoxyTargetH,   kFoxyTargetW,   foxyXZ,   foxyY);

    if (isFreddyActive()) {
        AnimPose p;
        p.walkCycle = freddyWalkCycle_;
        p.walkBlend = freddyWalkBlend_;
        p.chaseBlend = freddyChaseBlend_;
        p.idlePhase = elapsedAi_;
        p.turnBankDeg = turnBank_[0];
        p.twitchAmp = freddyTwitching_ ? 0.f : idleTwitch_[0];
        p.armLPitchDeg = -16.f + std::sin(elapsedAi_ * 2.1f) * 4.f;
        p.armRPitchDeg = -16.f - std::sin(elapsedAi_ * 2.1f) * 4.f;
        p.armLSplayDeg = 3.f + std::cos(elapsedAi_ * 1.7f) * 2.f;
        p.armRSplayDeg = 3.f - std::cos(elapsedAi_ * 1.7f) * 2.f;
        p.torsoPitchDeg = freddyChaseBlend_ * 4.5f;
        if (freddyTwitching_) {
            p.headYawDeg = std::sin(elapsedAi_ * 45.f) * 14.f;
            p.headPitchDeg = std::cos(elapsedAi_ * 55.f) * 10.f;
            p.headRollDeg = std::sin(elapsedAi_ * 38.f) * 12.f;
        } else {
            p.torsoRollDeg = std::sin(elapsedAi_ * 1.4f) * 1.6f * (1.f - freddyWalkBlend_);
            p.headYawDeg = std::sin(elapsedAi_ * 1.1f) * 5.f * (1.f - freddyWalkBlend_);
        }
        glPushMatrix();
        glTranslatef(freddyPos_.x, 0.f, freddyPos_.y);
        glRotatef(freddyYaw_, 0.f, 1.f, 0.f);
        freddyModel_.render(palFreddy_, &furFreddy_, p, freddyXZ, freddyY);
        glPopMatrix();
    }

    {
        AnimPose p;
        p.walkCycle = bonnieWalkCycle_;
        p.walkBlend = bonnieWalkBlend_;
        p.chaseBlend = bonnieChaseBlend_;
        p.idlePhase = elapsedAi_ + 1.7f;
        p.turnBankDeg = turnBank_[1];
        p.twitchAmp = idleTwitch_[1];
        p.headPitchDeg = bonnieHeadPitch_;
        p.armLPitchDeg = -6.f + std::sin(elapsedAi_ * 1.9f) * 3.5f;
        p.armRPitchDeg = bonnieArmRPitch_ - std::sin(elapsedAi_ * 1.9f) * 3.0f;
        p.headRollDeg = (bonnieStage_ == BonnieStage::Stage2_RedEyes) ? 6.f
                      : (bonnieStage_ == BonnieStage::Stage3_ApproachingDoor) ? -7.f : 0.f;
        p.torsoPitchDeg = (bonnieStage_ == BonnieStage::Stage3_ApproachingDoor) ? 4.f : 0.f;
        glPushMatrix();
        glTranslatef(bonniePos_.x, 0.f, bonniePos_.y);
        glRotatef(bonnieYaw_, 0.f, 1.f, 0.f);
        bonnieModel_.render(palBonnie_, &furBonnie_, p, bonnieXZ, bonnieY);
        glPopMatrix();
    }

    {
        float act = std::clamp(chicaActiveBlend_, 0.f, 1.f);
        float shut = 1.f - act;
        AnimPose p;
        p.walkCycle = chicaWalkCycle_;
        p.walkBlend = chicaWalkBlend_ * act;
        p.chaseBlend = chicaChaseBlend_ * act;
        p.idlePhase = elapsedAi_ + 3.1f;
        p.idleScale = 0.08f + 0.92f * act; // Almost completely still when powered down
        p.turnBankDeg = turnBank_[2] * act;
        p.twitchAmp = idleTwitch_[2] * act;
        p.eyeGlow = std::clamp((act - 0.15f) / 0.85f, 0.f, 1.f); // Eyes closed/off at 0, smoothly open & glow on wake
        p.torsoPitchDeg = shut * 8.5f;                           // Subtle forward neck/torso slump when shutdown
        p.headPitchDeg = chicaLookPitch_ * act + shut * 32.0f;   // Head drooped down in shutdown corner
        p.headYawDeg = chicaLookYaw_ * act;
        p.armLPitchDeg = chicaArmRaise_ * act + shut * 4.0f;
        p.armRPitchDeg = chicaArmRaise_ * act + shut * 4.0f;
        p.armLSplayDeg = -8.f; // Relaxed ~24 deg outward hang from torso (natural gap, not tucked)
        p.armRSplayDeg = -8.f;
        p.torsoRollDeg = std::sin(elapsedAi_ * 1.6f) * 1.5f * (1.f - chicaWalkBlend_) * act;
        glPushMatrix();
        glTranslatef(chicaPos_.x, 0.f, chicaPos_.y);
        glRotatef(chicaYaw_, 0.f, 1.f, 0.f);
        chicaModel_.render(palChica_, &furChica_, p, chicaXZ, chicaY);
        glPopMatrix();
    }

    if (validateSingleFoxyInstance()) {
        AnimPose p;
        p.walkCycle = foxyWalkCycle_;
        p.walkBlend = foxyWalkBlend_;
        p.chaseBlend = foxyChaseBlend_;
        p.idlePhase = elapsedAi_ + 4.9f;
        p.turnBankDeg = turnBank_[3];
        p.twitchAmp = (foxyStage_ == FoxyStage::Stage1_CurtainsClosed) ? 0.f : idleTwitch_[3];
        p.jawOpenDeg = foxyJawOpen_;
        p.armLPitchDeg = foxyArmLPitch_;
        p.armRPitchDeg = foxyArmRPitch_;
        p.torsoPitchDeg = foxyTorsoPitch_;
        p.headPitchDeg = foxyHeadPitch_;
        p.headYawDeg = foxyHeadYaw_;
        p.headRollDeg = foxyHeadRoll_;
        p.armLSplayDeg = 4.f;
        p.armRSplayDeg = 4.f;
        AnimatronicPalette foxyPal = palFoxy_;
        if (foxyStage_ == FoxyStage::Stage1_CurtainsClosed) {
            foxyPal.eye = sf::Color(35, 10, 10); // Dormant eyes in Stage 1
        }
        glPushMatrix();
        glTranslatef(foxyPos_.x, foxyY_, foxyPos_.y);
        glRotatef(foxyYaw_, 0.f, 1.f, 0.f);
        foxyModel_.render(foxyPal, &furFoxy_, p, foxyXZ, foxyY);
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
            glColor3f(0.92f, 0.42f, 0.55f);
            glBegin(GL_QUADS);
            glVertex3f(-0.14f, 0.0f, 0.14f); glVertex3f(0.14f, 0.0f, 0.14f);
            glVertex3f(0.14f, 0.4f, 0.14f);  glVertex3f(-0.14f, 0.4f, 0.14f);
            glEnd();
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
    float zPos = -3.25f + easeLunge * 1.75f; // Final Z = -1.50m for 3.15m-3.35m models

    float t = progress * 1.75f;
    AnimPose p;
    p.walkBlend = 1.f;
    p.chaseBlend = 0.5f;
    p.jawOpenDeg = 28.f;
    p.armLPitchDeg = -50.f;
    p.armRPitchDeg = -50.f;

    float yOffset = -2.86f;
    if (idx == 0) {
        yOffset = -2.86f; // Freddy 3.30m -> face center ~2.86m
        p.headPitchDeg = std::sin(t * 36.f) * 10.f;
        p.headYawDeg = std::cos(t * 28.f) * 9.f;
        p.headRollDeg = std::sin(t * 22.f) * 7.f;
        p.walkCycle = t * 22.f;
    } else if (idx == 1) {
        yOffset = -2.74f; // Bonnie 3.20m -> face center ~2.74m
        p.headPitchDeg = std::sin(t * 40.f) * 10.f;
        p.headYawDeg = std::cos(t * 26.f) * 8.f;
        p.headRollDeg = std::cos(t * 32.f) * 8.f;
        p.walkCycle = t * 24.f;
        p.armRPitchDeg = -70.f;
    } else if (idx == 2) {
        yOffset = -2.72f; // Chica 3.15m -> face center ~2.72m
        p.headPitchDeg = -4.f + std::sin(t * 38.f) * 10.f;
        p.headYawDeg = std::sin(t * 26.f) * 9.f;
        p.walkCycle = t * 20.f;
    } else {
        yOffset = -2.92f; // Foxy 3.35m -> face center ~2.92m
        zPos = -3.35f + easeLunge * 1.80f;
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
    p.armLPitchDeg = (1.f - wake) * 4.f - aggro * 12.f - hostile * 10.f;
    p.armRPitchDeg = (1.f - wake) * 4.f - aggro * 12.f - hostile * 10.f;
    p.armLSplayDeg = armSplay;
    p.armRSplayDeg = armSplay;

    float twitchPulse = std::sin(elapsed * (11.f + animIdx * 2.3f)) * std::cos(elapsed * (17.f + animIdx * 1.7f));
    p.twitchAmp = (twitchPulse > 0.72f) ? (aggro * 0.35f + hostile * 0.85f) : 0.f;

    glPushMatrix();
    glTranslatef(0.f, -targetH * 0.76f, 0.f);
    model->render(pal, fur, p, sx, sy);
    glPopMatrix();
}

} // namespace fnn
