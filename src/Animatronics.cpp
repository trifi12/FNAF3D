#include "Animatronics.h"
#include "AudioManager.h"
#include "WorldMap.h"

#ifdef _WIN32
#include <windows.h>
#endif
#include <GL/gl.h>

#include <algorithm>
#include <cmath>

namespace fnn {

namespace {
constexpr float kPi = 3.14159265359f;

float dist2D(sf::Vector2f a, sf::Vector2f b) {
    float dx = a.x - b.x;
    float dy = a.y - b.y;
    return std::sqrt(dx * dx + dy * dy);
}

float yawTowards(sf::Vector2f from, sf::Vector2f to) {
    return std::atan2(to.x - from.x, to.y - from.y) * (180.f / kPi);
}

sf::Vector2f moveTowards(sf::Vector2f pos, sf::Vector2f target, float speed, float dt, const WorldMap& world) {
    float dx = target.x - pos.x;
    float dz = target.y - pos.y;
    float len = std::sqrt(dx * dx + dz * dz);
    if (len < 0.05f) return pos;
    float step = std::min(len, speed * dt);
    pos.x += (dx / len) * step;
    pos.y += (dz / len) * step;
    world.resolveCollision(pos.x, pos.y, 0.50f);
    return pos;
}

bool checkFootContact(float prevSin, float curSin) {
    return (prevSin < 0.f && curSin >= 0.f) || (prevSin > 0.f && curSin <= 0.f);
}

sf::Vector2f pickRandomSpot(const std::vector<sf::Vector2f>& spots, std::mt19937& rng, sf::Vector2f avoid, float minDist) {
    if (spots.empty()) return avoid;
    std::uniform_int_distribution<size_t> dist(0, spots.size() - 1);
    sf::Vector2f s = spots[dist(rng)];
    for (int i = 0; i < 6 && dist2D(s, avoid) < minDist; ++i) {
        s = spots[dist(rng)];
    }
    return s;
}
} // namespace

bool AnimatronicManager::loadModelsAndTextures(const std::string& modelDir, const std::string& texDir) {
    bool ok = true;
    ok &= freddyModel_.loadFromFile(modelDir + "/freddy.obj");
    ok &= bonnieModel_.loadFromFile(modelDir + "/withered_bonnie.obj");
    ok &= chicaModel_.loadFromFile(modelDir + "/chica.obj");
    ok &= foxyModel_.loadFromFile(modelDir + "/foxy.obj");

    ok &= furFreddy_.loadFromFile(texDir + "/fur_freddy.png");
    ok &= furBonnie_.loadFromFile(texDir + "/fur_bonnie.png");
    ok &= furChica_.loadFromFile(texDir + "/fur_chica.png");
    ok &= furFoxy_.loadFromFile(texDir + "/fur_foxy.png");
    return ok;
}

void AnimatronicManager::reset(int night) {
    roamSpots_ = {
        {16.0f, 4.8f},  {8.0f,  9.2f},  {24.0f, 9.2f},
        {3.5f,  20.2f}, {32.0f, 4.8f},  {30.5f, 12.8f},
        {25.5f, 20.5f}, {34.5f, 21.5f}, {24.8f, 27.2f},
        {10.3f, 22.0f}, {19.7f, 22.0f}
    };

    kitchenSpots_ = {
        {24.5f, 18.8f},
        {27.2f, 18.8f},
        {27.4f, 20.8f},
        {24.2f, 20.6f}
    };

    // 1. Freddy Fazbear (Active Free-Roam + 90s Cycle)
    freddyState_ = FreddyState::Dormant;
    freddyPos_ = {16.0f, 2.0f};
    freddyGoal_ = {16.0f, 9.2f};
    freddyYaw_ = 0.f;
    freddyWalkCycle_ = 0.f;
    freddyPrevSin_ = 0.f;
    freddyCycleTimer_ = 90.0f;
    freddyFaceFlashTimer_ = 0.f;

    // 2. Nightmare Foxy (Slower 4-Stage Pirate Cove -> Left Door Attack)
    foxyStage_ = FoxyStage::Stage1_CurtainsClosed;
    foxyStageTimer_ = std::max(16.f, 26.f - (night - 1) * 2.2f);
    foxyPos_ = {2.85f, 12.9f};
    foxyY_ = 0.35f; // Standing on the Pirate Cove wooden stage
    foxyStepT_ = 0.f;
    foxyYaw_ = 90.f;
    foxyWalkCycle_ = 0.f;
    foxyPrevSin_ = 0.f;
    foxyStunTimer_ = 0.f;
    foxyBlockedOnce_ = false;

    // 3. Nightmare Chica (Kitchen Animations + 5s Recovery Window)
    chicaPos_ = {25.2f, 19.6f};
    chicaGoal_ = {27.2f, 19.0f};
    chicaYaw_ = 0.f;
    chicaWalkCycle_ = 0.f;
    chicaPrevSin_ = 0.f;
    chicaIdleTimer_ = 2.5f;
    chicaLookYaw_ = 0.f;
    chicaLookPitch_ = 0.f;
    chicaMovingInKitchen_ = false;
    chicaRecoveryTimer_ = 0.f;
    chicaState_ = ChicaState::InKitchen;

    // 4. Withered Bonnie (Slower 4-Stage + Stage 4 Timeout + 3s Flicker Warning)
    bonniePos_ = {2.8f, 6.2f};
    bonnieYaw_ = 85.f;
    bonnieWalkCycle_ = 0.f;
    bonniePrevSin_ = 0.f;
    bonnieStage_ = BonnieStage::Stage1_HeadDown;
    bonnieStageTimer_ = std::max(18.f, 32.f - (night - 1) * 2.8f);
    bonnieFlickerTimer_ = 0.f;
}

bool AnimatronicManager::tryShockBonnie(int night) {
    // Valid ONLY at Stage 4 (including during the 3-second flicker warning window)
    if (bonnieStage_ != BonnieStage::Stage4_ExtremeCloseUp &&
        bonnieStage_ != BonnieStage::Stage4_FlickerWarning) {
        return false;
    }
    bonnieStage_ = BonnieStage::Stage1_HeadDown;
    bonniePos_ = {2.8f, 6.2f};
    bonnieYaw_ = 85.f;
    bonnieStageTimer_ = std::max(18.f, 32.f - (night - 1) * 2.8f);
    bonnieFlickerTimer_ = 0.f;
    return true;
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
    if (dot < 0.92f) return false;
    return world.hasLineOfSight(playerPos.x, playerPos.y, targetPos.x, targetPos.y);
}

AIUpdateEvents AnimatronicManager::update(float dt,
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
                                          std::mt19937& rng) {
    AIUpdateEvents ev;
    (void)cameraOpen;
    (void)currentCamIdx;
    std::uniform_real_distribution<float> pitchDist(0.92f, 1.08f);

    // ---------------------------------------------------------
    // 1. FREDDY FAZBEAR - ACTIVE FREE-ROAM + 90-SECOND CYCLE
    // ---------------------------------------------------------
    if (freddyState_ == FreddyState::Dormant) {
        freddyCycleTimer_ -= dt;
        if (freddyCycleTimer_ <= 0.f) {
            freddyCycleTimer_ = 0.f;
            freddyState_ = FreddyState::Hunting;
            freddyFaceFlashTimer_ = 0.f;
            ev.freddySpawned = true;
            freddyPos_ = pickRandomSpot(roamSpots_, rng, playerPos, 8.0f);
            freddyGoal_ = playerPos;
            freddyYaw_ = yawTowards(freddyPos_, freddyGoal_);
            audio.play3D("freddy_laugh", AudioBus::Animatronic, {freddyPos_.x, 2.6f, freddyPos_.y}, 90.f, 0.92f);
        }
    } else {
        bool seesPlayer = dist2D(freddyPos_, playerPos) < 15.0f &&
                          world.hasLineOfSight(freddyPos_.x, freddyPos_.y, playerPos.x, playerPos.y);
        if (seesPlayer) {
            freddyGoal_ = playerPos;
        } else if (dist2D(freddyPos_, freddyGoal_) < 1.3f) {
            // Actively search towards player's side or random rooms
            std::uniform_int_distribution<int> coin(0, 2);
            freddyGoal_ = (coin(rng) == 0) ? playerPos : pickRandomSpot(roamSpots_, rng, freddyPos_, 5.5f);
        }

        sf::Vector2f nextWp = world.nextNavTarget(freddyPos_, freddyGoal_);
        float speed = seesPlayer ? (2.35f + night * 0.12f) : (1.85f + night * 0.08f);
        freddyPos_ = moveTowards(freddyPos_, nextWp, speed, dt, world);
        freddyYaw_ = yawTowards(freddyPos_, nextWp);
        freddyWalkCycle_ += dt * (seesPlayer ? 8.0f : 5.8f);

        float curSin = std::sin(freddyWalkCycle_);
        if (checkFootContact(freddyPrevSin_, curSin)) {
            audio.play3D("step_freddy", AudioBus::Animatronic, {freddyPos_.x, 0.25f, freddyPos_.y}, 92.f, pitchDist(rng));
        }
        freddyPrevSin_ = curSin;

        if (flashlightOn && isFaceLitByFlashlight(playerPos, playerYawDeg, playerPitchDeg, playerEyeHeight, freddyPos_, 2.62f, world, 12.0f)) {
            freddyFaceFlashTimer_ += dt;
            if (freddyFaceFlashTimer_ >= 0.40f) {
                freddyFaceFlashTimer_ = 0.f;
                freddyState_ = FreddyState::Dormant;
                freddyCycleTimer_ = 90.0f;
                ev.freddyRewardedHour = true;
                audio.play3D("freddy_laugh", AudioBus::Animatronic, {freddyPos_.x, 2.6f, freddyPos_.y}, 85.f, 1.08f);
            }
        } else {
            freddyFaceFlashTimer_ = std::max(0.f, freddyFaceFlashTimer_ - dt * 1.6f);
        }

        if (freddyState_ == FreddyState::Hunting &&
            dist2D(freddyPos_, playerPos) < 1.38f &&
            world.hasLineOfSight(freddyPos_.x, freddyPos_.y, playerPos.x, playerPos.y)) {
            ev.killerName = "NIGHTMARE FREDDY";
            ev.killerModelIndex = 0;
            return ev;
        }
    }

    // ---------------------------------------------------------
    // 2. NIGHTMARE FOXY - SLOWER 4-STAGE + LEFT DOOR ATTACK + RETURN
    // ---------------------------------------------------------
    if (foxyStage_ == FoxyStage::Stage1_CurtainsClosed ||
        foxyStage_ == FoxyStage::Stage2_SlightlyOpen ||
        foxyStage_ == FoxyStage::Stage3_FullyOpen) {
        foxyStageTimer_ -= dt;
        if (foxyStageTimer_ <= 0.f) {
            std::uniform_real_distribution<float> jitter(-2.0f, 3.0f);
            if (foxyStage_ == FoxyStage::Stage1_CurtainsClosed) {
                foxyStage_ = FoxyStage::Stage2_SlightlyOpen;
                foxyPos_ = {3.45f, 12.9f};
                foxyY_ = 0.35f;
                foxyStageTimer_ = std::max(14.f, 22.f - (night - 1) * 1.8f + jitter(rng));
            } else if (foxyStage_ == FoxyStage::Stage2_SlightlyOpen) {
                foxyStage_ = FoxyStage::Stage3_FullyOpen;
                foxyPos_ = {4.55f, 12.9f};
                foxyY_ = 0.0f;
                foxyStageTimer_ = std::max(12.f, 18.f - (night - 1) * 1.5f + jitter(rng));
            } else if (foxyStage_ == FoxyStage::Stage3_FullyOpen) {
                foxyStage_ = FoxyStage::Stage4_AttackLeftDoor;
                foxyPos_ = {6.8f, 12.9f};
                foxyY_ = 0.0f;
                foxyBlockedOnce_ = false;
                ev.foxyEscaped = true;
                audio.play3D("step_foxy", AudioBus::Animatronic, {foxyPos_.x, 0.25f, foxyPos_.y}, 95.f, 0.92f);
            }
            foxyYaw_ = 90.f;
        }
    } else if (foxyStage_ == FoxyStage::Stage4_AttackLeftDoor) {
        if (foxyStunTimer_ > 0.f) {
            foxyStunTimer_ = std::max(0.f, foxyStunTimer_ - dt);
        } else {
            // Separate stun mechanic: aiming flashlight at Foxy interrupts him for 5.0s
            if (flashlightOn && isLitByFlashlight(playerPos, playerYawDeg, foxyPos_, world, 13.5f)) {
                foxyStunTimer_ = kFoxyStunDuration;
                ev.foxyStunned = true;
                audio.play3D("foxy_stun", AudioBus::Animatronic, {foxyPos_.x, 2.5f, foxyPos_.y}, 92.f, 1.0f);
            } else {
                // Primary attack route leads directly to the Left Office Door ({10.8f, 28.3f} -> {14.2f, 28.3f})
                const auto& doors = world.getDoors();
                bool leftDoorClosed = (!doors.empty() && doors[0].closed);
                sf::Vector2f attackTarget = (foxyPos_.x > 11.8f && std::abs(foxyPos_.y - 28.3f) < 2.2f)
                                                ? playerPos
                                                : sf::Vector2f{11.0f, 28.3f};
                if (dist2D(foxyPos_, {11.0f, 28.3f}) < 0.85f && !leftDoorClosed) {
                    attackTarget = playerPos;
                }

                // Check Left Door Defense
                if (leftDoorClosed && !foxyBlockedOnce_ &&
                    foxyPos_.x >= 10.2f && foxyPos_.x <= 11.9f && std::abs(foxyPos_.y - 28.3f) < 1.8f) {
                    foxyBlockedOnce_ = true;
                    foxyStage_ = FoxyStage::ReturningToCove;
                    ev.foxyBlockedAtDoor = true;
                    audio.play3D("door_slam", AudioBus::Animatronic, {doors[0].x, 1.5f, doors[0].z}, 95.f, 0.85f);
                } else {
                    sf::Vector2f nextWp = world.nextNavTarget(foxyPos_, attackTarget);
                    float speed = 2.85f + night * 0.14f;
                    foxyPos_ = moveTowards(foxyPos_, nextWp, speed, dt, world);
                    foxyYaw_ = yawTowards(foxyPos_, nextWp);
                    foxyWalkCycle_ += dt * 9.8f;

                    float curSin = std::sin(foxyWalkCycle_);
                    if (checkFootContact(foxyPrevSin_, curSin)) {
                        audio.play3D("step_foxy", AudioBus::Animatronic, {foxyPos_.x, 0.25f, foxyPos_.y}, 92.f, pitchDist(rng));
                    }
                    foxyPrevSin_ = curSin;

                    if (dist2D(foxyPos_, playerPos) < 1.40f && world.hasLineOfSight(foxyPos_.x, foxyPos_.y, playerPos.x, playerPos.y)) {
                        ev.killerName = "NIGHTMARE FOXY";
                        ev.killerModelIndex = 3;
                        return ev;
                    }
                }
            }
        }
    } else if (foxyStage_ == FoxyStage::ReturningToCove) {
        // Walk to the front edge of the Pirate Cove wooden stage (clear of stage collider x=3.9)
        sf::Vector2f stageApproach{4.55f, 12.9f};
        sf::Vector2f nextWp = world.nextNavTarget(foxyPos_, stageApproach);
        foxyPos_ = moveTowards(foxyPos_, nextWp, 3.1f, dt, world);
        foxyYaw_ = yawTowards(foxyPos_, nextWp);
        foxyWalkCycle_ += dt * 8.2f;

        float curSin = std::sin(foxyWalkCycle_);
        if (checkFootContact(foxyPrevSin_, curSin)) {
            audio.play3D("step_foxy", AudioBus::Animatronic, {foxyPos_.x, 0.25f, foxyPos_.y}, 80.f, pitchDist(rng));
        }
        foxyPrevSin_ = curSin;

        if (dist2D(foxyPos_, stageApproach) < 0.70f) {
            foxyStage_ = FoxyStage::SteppingOntoStage;
            foxyStepT_ = 0.f;
        }
    } else if (foxyStage_ == FoxyStage::SteppingOntoStage) {
        // Animated step-up onto the 0.35m wooden stage, turn around, and close curtains -> Stage 1
        foxyStepT_ = std::min(1.f, foxyStepT_ + dt / 1.15f);
        float s = foxyStepT_ * foxyStepT_ * (3.f - 2.f * foxyStepT_);
        foxyPos_.x = 4.55f + (2.85f - 4.55f) * s;
        foxyPos_.y = 12.9f;
        foxyY_ = 0.35f * s + std::sin(foxyStepT_ * kPi) * 0.12f;
        foxyWalkCycle_ += dt * 7.5f;
        // Turn smoothly from facing West (-90 deg) to facing East (+90 deg)
        foxyYaw_ = -90.f + 180.f * s;

        float curSin = std::sin(foxyWalkCycle_);
        if (checkFootContact(foxyPrevSin_, curSin)) {
            audio.play3D("step_foxy", AudioBus::Animatronic, {foxyPos_.x, foxyY_ + 0.25f, foxyPos_.y}, 75.f, pitchDist(rng));
        }
        foxyPrevSin_ = curSin;

        if (foxyStepT_ >= 1.f) {
            foxyStage_ = FoxyStage::Stage1_CurtainsClosed;
            foxyPos_ = {2.85f, 12.9f};
            foxyY_ = 0.35f;
            foxyYaw_ = 90.f;
            foxyStageTimer_ = std::max(16.f, 26.f - (night - 1) * 2.2f);
            foxyBlockedOnce_ = false;
        }
    }

    // ---------------------------------------------------------
    // 3. NIGHTMARE CHICA - KITCHEN ANIMATIONS + 5s RECOVERY WINDOW
    // ---------------------------------------------------------
    float drainRate = 2.25f + (night - 1) * 0.38f;
    musicBoxLevel = std::max(0.f, musicBoxLevel - drainRate * dt);

    if (chicaState_ == ChicaState::InKitchen) {
        if (musicBoxLevel <= 0.f) {
            chicaState_ = ChicaState::RecoveryWindow;
            chicaRecoveryTimer_ = kChicaRecoveryDuration; // Exact 5-second recovery window
            ev.chicaWokeUp = true;
            audio.play3D("clank_kitchen", AudioBus::Animatronic, {chicaPos_.x, 1.5f, chicaPos_.y}, 95.f, 1.0f);
        } else {
            // Randomized believable kitchen activities
            if (chicaMovingInKitchen_) {
                chicaPos_ = moveTowards(chicaPos_, chicaGoal_, 1.05f, dt, world);
                chicaYaw_ = yawTowards(chicaPos_, chicaGoal_);
                chicaWalkCycle_ += dt * 4.5f;
                chicaLookYaw_ = 0.f;
                chicaLookPitch_ = -5.f;
                float curSin = std::sin(chicaWalkCycle_);
                if (checkFootContact(chicaPrevSin_, curSin)) {
                    audio.play3D("step_chica", AudioBus::Animatronic, {chicaPos_.x, 0.25f, chicaPos_.y}, 68.f, pitchDist(rng));
                }
                chicaPrevSin_ = curSin;

                if (dist2D(chicaPos_, chicaGoal_) < 0.45f) {
                    chicaMovingInKitchen_ = false;
                    std::uniform_real_distribution<float> pauseD(2.0f, 4.5f);
                    chicaIdleTimer_ = pauseD(rng);
                    audio.play3D("clank_kitchen", AudioBus::Animatronic, {chicaPos_.x, 1.4f, chicaPos_.y}, 55.f, pitchDist(rng));
                }
            } else {
                chicaIdleTimer_ -= dt;
                chicaLookYaw_ = std::sin(chicaIdleTimer_ * 1.9f) * 26.f;
                chicaLookPitch_ = -14.f + std::cos(chicaIdleTimer_ * 2.4f) * 8.f;
                if (chicaIdleTimer_ <= 0.f) {
                    std::uniform_int_distribution<int> act(0, 2);
                    if (act(rng) == 0) {
                        chicaIdleTimer_ = 2.5f; // Briefly stay & inspect again
                    } else {
                        chicaGoal_ = pickRandomSpot(kitchenSpots_, rng, chicaPos_, 1.5f);
                        chicaMovingInKitchen_ = true;
                    }
                }
            }
        }
    } else if (chicaState_ == ChicaState::RecoveryWindow) {
        chicaLookYaw_ = 0.f;
        chicaLookPitch_ = 0.f;
        if (musicBoxLevel > 8.f) {
            // Player reactivated Music Box within 5 seconds -> Chica returns smoothly to Kitchen!
            chicaState_ = ChicaState::ReturningToKitchen;
            ev.chicaRecovered = true;
        } else {
            chicaRecoveryTimer_ -= dt;
            // Chica exits Kitchen and starts approaching player during the 5s window
            sf::Vector2f nextWp = world.nextNavTarget(chicaPos_, playerPos);
            chicaPos_ = moveTowards(chicaPos_, nextWp, 1.95f + night * 0.10f, dt, world);
            chicaYaw_ = yawTowards(chicaPos_, nextWp);
            chicaWalkCycle_ += dt * 7.2f;

            float curSin = std::sin(chicaWalkCycle_);
            if (checkFootContact(chicaPrevSin_, curSin)) {
                audio.play3D("step_chica", AudioBus::Animatronic, {chicaPos_.x, 0.25f, chicaPos_.y}, 90.f, pitchDist(rng));
            }
            chicaPrevSin_ = curSin;

            if (chicaRecoveryTimer_ <= 0.f) {
                chicaRecoveryTimer_ = 0.f;
                chicaState_ = ChicaState::Hunting; // Recovery window missed!
            }
        }
    } else if (chicaState_ == ChicaState::ReturningToKitchen) {
        sf::Vector2f home{25.2f, 19.6f};
        sf::Vector2f nextWp = world.nextNavTarget(chicaPos_, home);
        chicaPos_ = moveTowards(chicaPos_, nextWp, 2.2f, dt, world);
        chicaYaw_ = yawTowards(chicaPos_, nextWp);
        chicaWalkCycle_ += dt * 7.0f;

        if (dist2D(chicaPos_, home) < 0.9f) {
            chicaState_ = ChicaState::InKitchen;
            chicaMovingInKitchen_ = false;
            chicaIdleTimer_ = 2.0f;
        }
    } else if (chicaState_ == ChicaState::Hunting) {
        chicaLookYaw_ = 0.f;
        chicaLookPitch_ = 0.f;
        sf::Vector2f nextWp = world.nextNavTarget(chicaPos_, playerPos);
        float speed = 2.45f + night * 0.14f;
        chicaPos_ = moveTowards(chicaPos_, nextWp, speed, dt, world);
        chicaYaw_ = yawTowards(chicaPos_, nextWp);
        chicaWalkCycle_ += dt * 8.8f;

        float curSin = std::sin(chicaWalkCycle_);
        if (checkFootContact(chicaPrevSin_, curSin)) {
            audio.play3D("step_chica", AudioBus::Animatronic, {chicaPos_.x, 0.25f, chicaPos_.y}, 92.f, pitchDist(rng));
        }
        chicaPrevSin_ = curSin;

        if (dist2D(chicaPos_, playerPos) < 1.40f && world.hasLineOfSight(chicaPos_.x, chicaPos_.y, playerPos.x, playerPos.y)) {
            ev.killerName = "NIGHTMARE CHICA";
            ev.killerModelIndex = 2;
            return ev;
        }
    }

    // ---------------------------------------------------------
    // 4. WITHERED BONNIE - SLOWER 4-STAGE + STAGE 4 TIMEOUT + 3s FLICKER
    // ---------------------------------------------------------
    if (bonnieStage_ == BonnieStage::Stage1_HeadDown ||
        bonnieStage_ == BonnieStage::Stage2_RedEyes ||
        bonnieStage_ == BonnieStage::Stage3_ApproachingDoor) {
        bonnieStageTimer_ -= dt;
        if (bonnieStageTimer_ <= 0.f) {
            std::uniform_real_distribution<float> jitter(-2.0f, 4.0f);
            ev.bonnieStageChanged = true;
            if (bonnieStage_ == BonnieStage::Stage1_HeadDown) {
                bonnieStage_ = BonnieStage::Stage2_RedEyes;
                bonniePos_ = {2.9f, 6.2f};
                bonnieYaw_ = 82.f;
                bonnieStageTimer_ = std::max(16.f, 28.f - (night - 1) * 2.4f + jitter(rng));
            } else if (bonnieStage_ == BonnieStage::Stage2_RedEyes) {
                bonnieStage_ = BonnieStage::Stage3_ApproachingDoor;
                bonniePos_ = {3.8f, 6.4f};
                bonnieYaw_ = 80.f;
                bonnieStageTimer_ = std::max(14.f, 24.f - (night - 1) * 2.2f + jitter(rng));
            } else if (bonnieStage_ == BonnieStage::Stage3_ApproachingDoor) {
                bonnieStage_ = BonnieStage::Stage4_ExtremeCloseUp;
                bonniePos_ = {4.35f, 6.6f};
                bonnieYaw_ = 78.f;
                bonnieStageTimer_ = std::max(10.f, 16.f - (night - 1) * 1.2f); // Stage 4 response window
            }
        }
    } else if (bonnieStage_ == BonnieStage::Stage4_ExtremeCloseUp) {
        bonnieStageTimer_ -= dt;
        if (bonnieStageTimer_ <= 0.f) {
            bonnieStage_ = BonnieStage::Stage4_FlickerWarning;
            bonnieFlickerTimer_ = kBonnieFlickerDuration; // Exact 3.0-second final flicker warning
            ev.bonnieFlickerStarted = true;
        }
    } else if (bonnieStage_ == BonnieStage::Stage4_FlickerWarning) {
        bonnieFlickerTimer_ -= dt;
        if (bonnieFlickerTimer_ <= 0.f) {
            bonnieFlickerTimer_ = 0.f;
            ev.killerName = "WITHERED BONNIE";
            ev.killerModelIndex = 1;
            return ev;
        }
    }

    // Immediate jumpscare on genuine physical contact with Withered Bonnie
    if (dist2D(bonniePos_, playerPos) < 1.25f && world.hasLineOfSight(bonniePos_.x, bonniePos_.y, playerPos.x, playerPos.y)) {
        ev.killerName = "WITHERED BONNIE";
        ev.killerModelIndex = 1;
        return ev;
    }

    return ev;
}

void AnimatronicManager::renderAll3D() const {
    if (freddyState_ == FreddyState::Hunting) {
        glPushMatrix();
        glTranslatef(freddyPos_.x, 0.f, freddyPos_.y);
        glRotatef(freddyYaw_, 0.f, 1.f, 0.f);
        freddyModel_.render(palFreddy_, &furFreddy_, freddyWalkCycle_, true, 0.f);
        glPopMatrix();
    }

    {
        bool bonnieS4 = (bonnieStage_ == BonnieStage::Stage4_ExtremeCloseUp ||
                         bonnieStage_ == BonnieStage::Stage4_FlickerWarning);
        float headPitch = (bonnieStage_ == BonnieStage::Stage1_HeadDown) ? -28.f : 4.f;
        float armPoint = bonnieS4 ? -92.f : 0.f;
        glPushMatrix();
        glTranslatef(bonniePos_.x, 0.f, bonniePos_.y);
        glRotatef(bonnieYaw_, 0.f, 1.f, 0.f);
        bonnieModel_.render(palBonnie_, &furBonnie_, bonnieWalkCycle_, bonnieStage_ == BonnieStage::ActiveHunt, headPitch, 0.f, 0.f, 0.f, armPoint);
        glPopMatrix();
    }

    {
        bool chicaHunt = (chicaState_ == ChicaState::RecoveryWindow || chicaState_ == ChicaState::Hunting);
        float headPitch = (chicaState_ == ChicaState::InKitchen) ? chicaLookPitch_ : 0.f;
        float headYaw = (chicaState_ == ChicaState::InKitchen) ? chicaLookYaw_ : 0.f;
        glPushMatrix();
        glTranslatef(chicaPos_.x, 0.f, chicaPos_.y);
        glRotatef(chicaYaw_, 0.f, 1.f, 0.f);
        chicaModel_.render(palChica_, &furChica_, chicaWalkCycle_, chicaHunt, headPitch, 0.f, headYaw);
        glPopMatrix();
    }

    {
        bool foxyAttack = (foxyStage_ == FoxyStage::Stage4_AttackLeftDoor);
        float headPitch = (foxyAttack && foxyStunTimer_ > 0.f) ? -35.f : 0.f;
        float jawOpen = (foxyStage_ == FoxyStage::Stage3_FullyOpen) ? 22.f : 0.f;
        bool aggr = (foxyStage_ == FoxyStage::Stage3_FullyOpen) || (foxyAttack && foxyStunTimer_ <= 0.f);
        glPushMatrix();
        glTranslatef(foxyPos_.x, foxyY_, foxyPos_.y);
        glRotatef(foxyYaw_, 0.f, 1.f, 0.f);
        foxyModel_.render(palFoxy_, &furFoxy_, foxyWalkCycle_, aggr, headPitch, jawOpen);
        glPopMatrix();
    }
}

void AnimatronicManager::renderKillerJumpscare(int idx, float progress, float shakeX, float shakeY) const {
    float lungeT = std::min(1.f, progress / 0.13f);
    float easeLunge = 1.f - (1.f - lungeT) * (1.f - lungeT);
    float zPos = -3.10f + easeLunge * 2.02f;

    float t = progress * 1.75f;
    float headPitch = 0.f, headYaw = 0.f, headRoll = 0.f, jawOpen = 0.f, armCycle = 0.f;
    float yOffset = -2.42f;

    if (idx == 0) {
        jawOpen = 14.f + 12.f * std::abs(std::sin(t * 24.f));
        headYaw = std::sin(t * 28.f) * 14.f;
        headRoll = std::cos(t * 22.f) * 9.f;
        headPitch = -4.f + std::sin(t * 18.f) * 8.f;
        armCycle = t * 14.f;
    } else if (idx == 1) {
        jawOpen = 16.f + 10.f * std::abs(std::sin(t * 32.f));
        headRoll = -16.f + std::sin(t * 26.f) * 15.f;
        headYaw = std::cos(t * 20.f) * 11.f;
        armCycle = t * 12.f;
        yOffset = -2.48f;
    } else if (idx == 2) {
        jawOpen = 18.f + 14.f * std::abs(std::sin(t * 30.f));
        headPitch = -8.f + std::sin(t * 34.f) * 14.f;
        headRoll = std::sin(t * 19.f) * 7.f;
        armCycle = t * 13.f;
        yOffset = -2.38f;
    } else {
        jawOpen = 20.f + 13.f * std::abs(std::sin(t * 36.f));
        headRoll = 12.f * std::sin(t * 29.f);
        headYaw = -8.f + 16.f * std::cos(t * 25.f);
        headPitch = 5.f + 10.f * std::sin(t * 31.f);
        armCycle = t * 16.f;
        yOffset = -2.52f;
    }

    glPushMatrix();
    glTranslatef(shakeX * 0.055f, yOffset + shakeY * 0.055f, zPos);
    if (idx == 0) {
        freddyModel_.render(palFreddy_, &furFreddy_, armCycle, true, headPitch, jawOpen, headYaw, headRoll);
    } else if (idx == 1) {
        bonnieModel_.render(palBonnie_, &furBonnie_, armCycle, true, headPitch, jawOpen, headYaw, headRoll);
    } else if (idx == 2) {
        chicaModel_.render(palChica_, &furChica_, armCycle, true, headPitch, jawOpen, headYaw, headRoll);
    } else {
        foxyModel_.render(palFoxy_, &furFoxy_, armCycle, true, headPitch, jawOpen, headYaw, headRoll);
    }
    glPopMatrix();
}

} // namespace fnn
