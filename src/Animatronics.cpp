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
    sf::Vector2f steered = world.steerAroundObstacles(pos, target, 0.62f);
    float dx = steered.x - pos.x;
    float dz = steered.y - pos.y;
    float len = std::sqrt(dx * dx + dz * dz);
    if (len < 0.04f) return pos;
    float step = std::min(len, speed * dt);
    pos.x += (dx / len) * step;
    pos.y += (dz / len) * step;
    world.resolveCollision(pos.x, pos.y, 0.62f);
    return pos;
}

bool checkFootContact(float prevSin, float curSin) {
    return (prevSin < 0.f && curSin >= 0.f) || (prevSin > 0.f && curSin <= 0.f);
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

sf::Vector2f pickLurkBehindSpot(const WorldMap& world, sf::Vector2f playerPos, float playerYawDeg, std::mt19937& rng) {
    float rad = playerYawDeg * (kPi / 180.f);
    float fx = std::sin(rad), fz = -std::cos(rad);
    std::vector<sf::Vector2f> candidates;
    for (const auto& node : world.getNavNodes()) {
        float d = dist2D(node.pos, playerPos);
        if (d < 4.5f || d > 13.5f) continue;
        float tx = (node.pos.x - playerPos.x) / d;
        float tz = (node.pos.y - playerPos.y) / d;
        if (fx * tx + fz * tz < -0.20f) {
            candidates.push_back(node.pos);
        }
    }
    if (candidates.empty()) return {16.0f, 9.2f};
    std::uniform_int_distribution<size_t> dist(0, candidates.size() - 1);
    return candidates[dist(rng)];
}
} // namespace

bool AnimatronicManager::loadModelsAndTextures(const std::string& modelDir, const std::string& texDir) {
    bool ok = true;
    ok &= freddyModel_.loadFromFile(modelDir + "/freddy.obj");
    ok &= bonnieModel_.loadFromFile(modelDir + "/withered_bonnie.obj");
    ok &= chicaModel_.loadFromFile(modelDir + "/chica.obj");
    ok &= foxyModel_.loadFromFile(modelDir + "/foxy.obj");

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
        activeDiff_.freddy = std::clamp(customDiff->freddy, 0, 20);
        activeDiff_.bonnie = std::clamp(customDiff->bonnie, 0, 20);
        activeDiff_.chica  = std::clamp(customDiff->chica, 0, 20);
        activeDiff_.foxy   = std::clamp(customDiff->foxy, 0, 20);
    } else {
        // Calibrated Night 1 -> Night 6 progression
        switch (std::clamp(night, 1, 6)) {
            case 1: activeDiff_ = {5,  2,  2,  2}; break;
            case 2: activeDiff_ = {7,  7,  4,  4}; break;
            case 3: activeDiff_ = {9,  8,  7,  9}; break;
            case 4: activeDiff_ = {12, 12, 12, 12}; break;
            case 5: activeDiff_ = {16, 16, 16, 16}; break;
            default: activeDiff_ = {18, 19, 19, 19}; break;
        }
    }

    roamSpots_ = {
        {16.0f, 4.8f},  {8.0f,  9.2f},  {24.0f, 9.2f},
        {3.5f,  20.2f}, {32.0f, 4.8f},  {30.5f, 12.8f},
        {25.5f, 20.5f}, {34.5f, 21.5f}, {24.8f, 27.2f},
        {10.3f, 22.0f}, {19.7f, 22.0f}, {10.3f, 28.3f},
        {19.7f, 28.3f}, {15.0f, 34.5f}
    };

    kitchenSpots_ = {
        {24.5f, 18.8f},
        {27.2f, 18.8f},
        {27.4f, 20.8f},
        {24.2f, 20.6f}
    };

    // 1. Freddy (85s Cycle)
    freddyState_ = FreddyState::Dormant;
    freddyPos_ = {16.0f, 2.0f};
    freddyGoal_ = {16.0f, 9.2f};
    freddyYaw_ = 0.f;
    freddyWalkCycle_ = 0.f;
    freddyPrevSin_ = 0.f;
    freddyCycleTimer_ = kFreddyInterval;
    freddyFaceFlashTimer_ = 0.f;
    freddyTwitching_ = false;

    // 2. Foxy (4-Stage Pirate Cove)
    foxyStage_ = FoxyStage::Stage1_CurtainsClosed;
    float fScale = (activeDiff_.foxy == 0) ? 9999.f : std::max(10.f, 42.f - activeDiff_.foxy * 1.45f);
    foxyStageTimer_ = fScale;
    foxyPos_ = {2.85f, 12.9f};
    foxyGoal_ = {11.0f, 28.3f};
    foxyY_ = 0.35f;
    foxyStepT_ = 0.f;
    foxyYaw_ = 90.f;
    foxyWalkCycle_ = 0.f;
    foxyPrevSin_ = 0.f;
    foxyFlashTimer_ = 0.f;
    foxyBlockedOnce_ = false;

    // 3. Chica (Kitchen + Free-Roam + Cupcake)
    chicaPos_ = {25.2f, 19.6f};
    chicaGoal_ = {27.2f, 19.0f};
    chicaYaw_ = 0.f;
    chicaWalkCycle_ = 0.f;
    chicaPrevSin_ = 0.f;
    chicaIdleTimer_ = 2.5f;
    chicaRoamTimer_ = (activeDiff_.chica == 0) ? 9999.f : std::max(10.f, 44.f - activeDiff_.chica * 1.55f);
    chicaAlertTimer_ = 0.f;
    chicaLookYaw_ = 0.f;
    chicaLookPitch_ = 0.f;
    chicaMovingInKitchen_ = false;
    chicaRecoveryTimer_ = 0.f;
    chicaState_ = ChicaState::InKitchen;
    cupcakeActive_ = false;
    cupcakeTriggered_ = false;
    cupcakeTimer_ = 0.f;
    cupcakePos_ = {18.0f, 28.3f};

    // 4. Bonnie (4-Stage Backstage)
    bonniePos_ = {2.8f, 6.2f};
    bonnieGoal_ = {15.0f, 28.2f};
    bonnieYaw_ = 85.f;
    bonnieWalkCycle_ = 0.f;
    bonniePrevSin_ = 0.f;
    bonnieStage_ = BonnieStage::Stage1_HeadDown;
    bonnieStageTimer_ = (activeDiff_.bonnie == 0) ? 9999.f : std::max(12.f, 46.f - activeDiff_.bonnie * 1.55f);
    bonnieFlickerTimer_ = 0.f;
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

void AnimatronicManager::setPowerOutage(bool out, int night) {
    (void)night;
    if (powerOutage_ == out) return;
    powerOutage_ = out;

    if (out) {
        // Power Outage overrides ALL normal schedules: all 4 animatronics enter Hunt Mode immediately!
        if (freddyState_ == FreddyState::Dormant) {
            freddyState_ = FreddyState::Hunting;
            freddyPos_ = {16.0f, 9.2f};
            freddyGoal_ = {15.0f, 28.2f};
            freddyFaceFlashTimer_ = 0.f;
            freddyTwitching_ = false;
        }
        bonnieStage_ = BonnieStage::ActiveHunt;
        bonnieFlickerTimer_ = 0.f;
        if (bonniePos_.x < 5.0f && bonniePos_.y < 9.0f) {
            bonniePos_ = {6.8f, 6.6f}; // Exit Backstage doorway cleanly
        }
        chicaState_ = ChicaState::Hunting;
        chicaAlertTimer_ = 0.f;
        if (foxyStage_ != FoxyStage::Stage4_AttackLeftDoor &&
            foxyStage_ != FoxyStage::Stage4_OfficeSearch) {
            foxyStage_ = FoxyStage::Stage4_AttackLeftDoor;
            foxyPos_ = {6.8f, 12.9f};
            foxyY_ = 0.0f;
            foxyFlashTimer_ = 0.f;
            foxyBlockedOnce_ = false;
        }
    } else {
        // Controlled Power Restoration -> reset animatronics to specified states
        freddyState_ = FreddyState::Dormant;
        freddyPos_ = {16.0f, 2.0f};
        freddyCycleTimer_ = kFreddyInterval;
        freddyFaceFlashTimer_ = 0.f;
        freddyTwitching_ = false;

        bonnieStage_ = BonnieStage::Stage1_HeadDown;
        bonniePos_ = {2.8f, 6.2f};
        bonnieYaw_ = 85.f;
        bonnieStageTimer_ = (activeDiff_.bonnie == 0) ? 9999.f : std::max(12.f, 46.f - activeDiff_.bonnie * 1.55f);
        bonnieFlickerTimer_ = 0.f;

        chicaState_ = ChicaState::ReturningToKitchen;
        chicaAlertTimer_ = 0.f;
        chicaRoamTimer_ = (activeDiff_.chica == 0) ? 9999.f : std::max(10.f, 44.f - activeDiff_.chica * 1.55f);
        cupcakeActive_ = false;
        cupcakeTriggered_ = false;

        foxyStage_ = FoxyStage::ReturningToCove;
        foxyFlashTimer_ = 0.f;
        foxyBlockedOnce_ = false;
    }
}

void AnimatronicManager::separateAnimatronics(const WorldMap& world) {
    sf::Vector2f* pts[4] = {&freddyPos_, &bonniePos_, &chicaPos_, &foxyPos_};
    bool active[4] = {
        freddyState_ == FreddyState::Hunting,
        bonnieStage_ == BonnieStage::ActiveHunt,
        chicaState_ != ChicaState::InKitchen,
        foxyStage_ == FoxyStage::Stage4_AttackLeftDoor || foxyStage_ == FoxyStage::Stage4_OfficeSearch || foxyStage_ == FoxyStage::ReturningToCove
    };
    const float minSep = 1.22f;
    for (int i = 0; i < 4; ++i) {
        if (!active[i]) continue;
        for (int j = i + 1; j < 4; ++j) {
            if (!active[j]) continue;
            float dx = pts[j]->x - pts[i]->x;
            float dz = pts[j]->y - pts[i]->y;
            float d = std::sqrt(dx * dx + dz * dz);
            if (d < minSep && d > 1e-4f) {
                float push = (minSep - d) * 0.5f;
                pts[i]->x -= (dx / d) * push;
                pts[i]->y -= (dz / d) * push;
                pts[j]->x += (dx / d) * push;
                pts[j]->y += (dz / d) * push;
                world.resolveCollision(pts[i]->x, pts[i]->y, 0.62f);
                world.resolveCollision(pts[j]->x, pts[j]->y, 0.62f);
            }
        }
    }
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
    elapsedAi_ += dt;
    std::uniform_real_distribution<float> pitchDist(0.92f, 1.08f);

    // ---------------------------------------------------------
    // 1. FREDDY - 85s CYCLE, LURKING, 3s FACE FLASH & FREDDLES 3D AUDIO
    // ---------------------------------------------------------
    if (activeDiff_.freddy > 0 || powerOutage_) {
        if (freddyState_ == FreddyState::Dormant) {
            freddyCycleTimer_ -= dt;
            if (freddyCycleTimer_ <= 0.f) {
                freddyCycleTimer_ = 0.f;
                freddyState_ = FreddyState::Hunting;
                freddyFaceFlashTimer_ = 0.f;
                freddyTwitching_ = false;
                std::uniform_int_distribution<int> lurkCoin(0, 9);
                freddyPos_ = (lurkCoin(rng) < 4)
                                 ? pickLurkBehindSpot(world, playerPos, playerYawDeg, rng)
                                 : pickRandomSpot(roamSpots_, rng, playerPos, 8.0f);
                freddyGoal_ = playerPos;
                freddyYaw_ = yawTowards(freddyPos_, freddyGoal_);
                audio.play3D("freddy_laugh", AudioBus::Animatronic, {freddyPos_.x, 2.0f, freddyPos_.y}, 90.f, 0.92f);
            }
        } else {
            bool faceLit = flashlightOn && isFaceLitByFlashlight(playerPos, playerYawDeg, playerPitchDeg, playerEyeHeight, freddyPos_, 2.05f, world, 12.5f);

            if (faceLit && !powerOutage_) {
                // Freddy stops moving and performs mechanical twitching for 3 continuous seconds
                freddyTwitching_ = true;
                freddyYaw_ = yawTowards(freddyPos_, playerPos);
                freddyFaceFlashTimer_ += dt;
                if (freddyFaceFlashTimer_ >= kFlashRepelDuration) {
                    freddyFaceFlashTimer_ = 0.f;
                    freddyTwitching_ = false;
                    freddyState_ = FreddyState::Dormant;
                    freddyCycleTimer_ = kFreddyInterval;
                    ev.freddyRewardedHour = true;
                    audio.play3D("freddy_laugh", AudioBus::Animatronic, {freddyPos_.x, 2.0f, freddyPos_.y}, 85.f, 1.08f);
                }
            } else {
                freddyTwitching_ = false;
                freddyFaceFlashTimer_ = 0.f; // Reset if flashlight stops before 3s

                bool seesPlayer = dist2D(freddyPos_, playerPos) < 15.0f &&
                                  world.hasLineOfSight(freddyPos_.x, freddyPos_.y, playerPos.x, playerPos.y);
                if (seesPlayer || powerOutage_) {
                    freddyGoal_ = playerPos;
                } else if (dist2D(freddyPos_, freddyGoal_) < 1.3f) {
                    std::uniform_int_distribution<int> coin(0, 3);
                    if (coin(rng) == 0) freddyGoal_ = pickLurkBehindSpot(world, playerPos, playerYawDeg, rng);
                    else if (coin(rng) == 1) freddyGoal_ = playerPos;
                    else freddyGoal_ = pickRandomSpot(roamSpots_, rng, freddyPos_, 5.5f);
                }

                sf::Vector2f nextWp = world.nextNavTarget(freddyPos_, freddyGoal_);
                float dScale = static_cast<float>(activeDiff_.freddy) * 0.04f;
                float speed = (seesPlayer || powerOutage_) ? (2.35f + dScale) : (1.90f + dScale * 0.7f);
                freddyPos_ = moveTowards(freddyPos_, nextWp, speed, dt, world);
                freddyYaw_ = yawTowards(freddyPos_, nextWp);
                freddyWalkCycle_ += dt * (seesPlayer ? 8.0f : 5.8f);

                float curSin = std::sin(freddyWalkCycle_);
                if (checkFootContact(freddyPrevSin_, curSin)) {
                    audio.play3D("step_freddy", AudioBus::Animatronic, {freddyPos_.x, 0.25f, freddyPos_.y}, 92.f, pitchDist(rng));
                }
                freddyPrevSin_ = curSin;
            }

            if (freddyState_ == FreddyState::Hunting &&
                dist2D(freddyPos_, playerPos) < 1.38f &&
                world.hasLineOfSight(freddyPos_.x, freddyPos_.y, playerPos.x, playerPos.y)) {
                ev.killerName = "NIGHTMARE FREDDY";
                ev.killerModelIndex = 0;
                return ev;
            }
        }
    }
    audio.updateFreddlesAudio(freddyState_ == FreddyState::Hunting, {freddyPos_.x, 1.6f, freddyPos_.y}, dist2D(freddyPos_, playerPos));

    // ---------------------------------------------------------
    // 2. FOXY - 4-STAGE + RUNNING SOUND + OFFICE SEARCH + 3s FLASH (-25% POWER)
    // ---------------------------------------------------------
    bool foxyIsRunning = false;
    if (activeDiff_.foxy > 0 || powerOutage_) {
        if (foxyStage_ == FoxyStage::Stage1_CurtainsClosed ||
            foxyStage_ == FoxyStage::Stage2_SlightlyOpen ||
            foxyStage_ == FoxyStage::Stage3_FullyOpen) {
            foxyStageTimer_ -= dt;
            if (foxyStageTimer_ <= 0.f) {
                std::uniform_real_distribution<float> jitter(-1.5f, 2.5f);
                float baseT = std::max(8.f, 36.f - activeDiff_.foxy * 1.25f);
                if (foxyStage_ == FoxyStage::Stage1_CurtainsClosed) {
                    foxyStage_ = FoxyStage::Stage2_SlightlyOpen;
                    foxyPos_ = {3.45f, 12.9f};
                    foxyY_ = 0.35f;
                    foxyStageTimer_ = baseT * 0.85f + jitter(rng);
                } else if (foxyStage_ == FoxyStage::Stage2_SlightlyOpen) {
                    foxyStage_ = FoxyStage::Stage3_FullyOpen;
                    foxyPos_ = {4.55f, 12.9f};
                    foxyY_ = 0.0f;
                    foxyStageTimer_ = baseT * 0.75f + jitter(rng);
                } else if (foxyStage_ == FoxyStage::Stage3_FullyOpen) {
                    foxyStage_ = FoxyStage::Stage4_AttackLeftDoor;
                    foxyPos_ = {6.8f, 12.9f};
                    foxyY_ = 0.0f;
                    foxyFlashTimer_ = 0.f;
                    foxyBlockedOnce_ = false;
                }
                foxyYaw_ = 90.f;
            }
        } else if (foxyStage_ == FoxyStage::Stage4_AttackLeftDoor) {
            const auto& doors = world.getDoors();
            bool leftDoorClosed = (!doors.empty() && doors[0].closed && !powerOutage_);

            if (leftDoorClosed && !foxyBlockedOnce_ &&
                foxyPos_.x >= 10.2f && foxyPos_.x <= 12.2f && std::abs(foxyPos_.y - 28.3f) < 2.0f) {
                foxyBlockedOnce_ = true;
                foxyStage_ = FoxyStage::ReturningToCove;
                audio.play3D("door_slam", AudioBus::Animatronic, {doors[0].x, 1.5f, doors[0].z}, 95.f, 0.85f);
            } else if (!leftDoorClosed && foxyPos_.x >= 12.2f && std::abs(foxyPos_.y - 28.3f) < 2.8f) {
                // Reached office & player might not be inside -> enter Office Search / Hunt!
                foxyStage_ = FoxyStage::Stage4_OfficeSearch;
                foxyGoal_ = playerPos;
                foxyFlashTimer_ = 0.f;
            } else {
                sf::Vector2f target = powerOutage_ ? playerPos : sf::Vector2f{11.5f, 28.3f};
                if (!leftDoorClosed && dist2D(foxyPos_, {11.5f, 28.3f}) < 1.1f) {
                    target = {13.0f, 28.3f};
                }
                sf::Vector2f nextWp = world.nextNavTarget(foxyPos_, target);
                float runSpeed = 4.45f + activeDiff_.foxy * 0.06f;
                foxyPos_ = moveTowards(foxyPos_, nextWp, runSpeed, dt, world);
                foxyYaw_ = yawTowards(foxyPos_, nextWp);
                foxyWalkCycle_ += dt * 13.5f;
                foxyIsRunning = true;

                if (dist2D(foxyPos_, playerPos) < 1.38f && world.hasLineOfSight(foxyPos_.x, foxyPos_.y, playerPos.x, playerPos.y)) {
                    audio.setFoxyRunningAudio(false, {0.f, 0.f, 0.f});
                    ev.killerName = "NIGHTMARE FOXY";
                    ev.killerModelIndex = 3;
                    return ev;
                }
            }
        } else if (foxyStage_ == FoxyStage::Stage4_OfficeSearch) {
            // Foxy searches for the player like Freddy; 3s continuous flashlight repels him at 25% power cost!
            bool lit = flashlightOn && isLitByFlashlight(playerPos, playerYawDeg, foxyPos_, world, 13.0f);
            if (lit && !powerOutage_) {
                foxyFlashTimer_ += dt;
                foxyYaw_ = yawTowards(foxyPos_, playerPos);
                if (foxyFlashTimer_ >= kFlashRepelDuration) {
                    foxyFlashTimer_ = 0.f;
                    foxyStage_ = FoxyStage::ReturningToCove;
                    ev.foxyRepelledCost25 = true;
                    audio.play3D("foxy_stun", AudioBus::Animatronic, {foxyPos_.x, 1.8f, foxyPos_.y}, 92.f, 1.0f);
                }
            } else {
                foxyFlashTimer_ = 0.f;
                bool seesPlayer = dist2D(foxyPos_, playerPos) < 14.0f &&
                                  world.hasLineOfSight(foxyPos_.x, foxyPos_.y, playerPos.x, playerPos.y);
                if (seesPlayer || powerOutage_) {
                    foxyGoal_ = playerPos;
                } else if (dist2D(foxyPos_, foxyGoal_) < 1.2f) {
                    foxyGoal_ = pickRandomSpot(roamSpots_, rng, foxyPos_, 4.5f);
                }
                sf::Vector2f nextWp = world.nextNavTarget(foxyPos_, foxyGoal_);
                float searchSpeed = seesPlayer ? 3.25f : 2.35f;
                foxyPos_ = moveTowards(foxyPos_, nextWp, searchSpeed, dt, world);
                foxyYaw_ = yawTowards(foxyPos_, nextWp);
                foxyWalkCycle_ += dt * 8.2f;

                float curSin = std::sin(foxyWalkCycle_);
                if (checkFootContact(foxyPrevSin_, curSin)) {
                    audio.play3D("step_foxy", AudioBus::Animatronic, {foxyPos_.x, 0.25f, foxyPos_.y}, 90.f, pitchDist(rng));
                }
                foxyPrevSin_ = curSin;
            }

            if (dist2D(foxyPos_, playerPos) < 1.38f && world.hasLineOfSight(foxyPos_.x, foxyPos_.y, playerPos.x, playerPos.y)) {
                ev.killerName = "NIGHTMARE FOXY";
                ev.killerModelIndex = 3;
                return ev;
            }
        } else if (foxyStage_ == FoxyStage::ReturningToCove) {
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
            foxyStepT_ = std::min(1.f, foxyStepT_ + dt / 1.15f);
            float s = foxyStepT_ * foxyStepT_ * (3.f - 2.f * foxyStepT_);
            foxyPos_.x = 4.55f + (2.85f - 4.55f) * s;
            foxyPos_.y = 12.9f;
            foxyY_ = 0.35f * s + std::sin(foxyStepT_ * kPi) * 0.12f;
            foxyWalkCycle_ += dt * 7.5f;
            foxyYaw_ = -90.f + 180.f * s;

            if (foxyStepT_ >= 1.f) {
                foxyStage_ = FoxyStage::Stage1_CurtainsClosed;
                foxyPos_ = {2.85f, 12.9f};
                foxyY_ = 0.35f;
                foxyYaw_ = 90.f;
                foxyStageTimer_ = (activeDiff_.foxy == 0) ? 9999.f : std::max(10.f, 42.f - activeDiff_.foxy * 1.45f);
                foxyBlockedOnce_ = false;
            }
        }
    }
    audio.setFoxyRunningAudio(foxyIsRunning, {foxyPos_.x, 1.0f, foxyPos_.y});

    // ---------------------------------------------------------
    // 3. CHICA - FREE-ROAM, FLASHLIGHT ALERT (2s), PURSUIT & RIGHT DOOR CUPCAKE
    // ---------------------------------------------------------
    if (!powerOutage_ && (activeDiff_.chica > 0)) {
        // Music box drain calibrated by night (Night 1: 0.65x .. Night 5: 1.30x)
        static const float kNightDrainMult[6] = {0.65f, 0.80f, 1.00f, 1.15f, 1.30f, 1.42f};
        float mult = kNightDrainMult[std::clamp(night, 1, 6) - 1];
        float diffFactor = 0.65f + (static_cast<float>(activeDiff_.chica) / 20.f) * 0.75f;
        float drainRate = 2.0f * mult * ((night >= 1 && night <= 6) ? 1.0f : diffFactor);
        if (night <= 6 && activeDiff_.chica != 10) {
            drainRate *= (0.75f + static_cast<float>(activeDiff_.chica) / 40.f);
        }
        musicBoxLevel = std::max(0.f, musicBoxLevel - drainRate * dt);
    }

    if (cupcakeActive_) {
        cupcakeTimer_ -= dt;
        float t = 1.f - std::clamp(cupcakeTimer_ / 2.6f, 0.f, 1.f);
        cupcakePos_.x = 18.0f + (12.2f - 18.0f) * t;
        cupcakePos_.y = 28.3f + std::sin(t * kPi * 3.f) * 0.35f;
        if (cupcakeTimer_ <= 0.f) {
            cupcakeActive_ = false;
            ev.killerName = "NIGHTMARE CHICA";
            ev.killerModelIndex = 2;
            return ev;
        }
    }

    if (activeDiff_.chica > 0 || powerOutage_) {
        // Right Door Cupcake check when Chica approaches Right Office Door
        if (!powerOutage_ && !cupcakeTriggered_ &&
            (chicaState_ == ChicaState::Roaming || chicaState_ == ChicaState::Hunting || chicaState_ == ChicaState::AggressivePursuit)) {
            const auto& doors = world.getDoors();
            if (doors.size() >= 2 && doors[1].closed &&
                chicaPos_.x >= 17.6f && chicaPos_.x <= 20.5f && std::abs(chicaPos_.y - 28.3f) < 2.2f) {
                cupcakeTriggered_ = true;
                cupcakeActive_ = true;
                cupcakeTimer_ = 2.6f;
                cupcakePos_ = {18.0f, 28.3f};
                ev.cupcakeWarning = true;
                audio.play3D("door_slam", AudioBus::Animatronic, {doors[1].x, 1.5f, doors[1].z}, 95.f, 0.90f);
            }
        }

        if (chicaState_ == ChicaState::InKitchen) {
            if (musicBoxLevel <= 0.f) {
                chicaState_ = ChicaState::RecoveryWindow;
                chicaRecoveryTimer_ = kChicaRecoveryDuration;
                audio.play3D("clank_kitchen", AudioBus::Animatronic, {chicaPos_.x, 1.5f, chicaPos_.y}, 95.f, 1.0f);
            } else {
                chicaRoamTimer_ -= dt;
                if (chicaRoamTimer_ <= 0.f) {
                    // Chica leaves the kitchen to roam the entire pizzeria!
                    chicaState_ = ChicaState::Roaming;
                    chicaGoal_ = pickRandomSpot(roamSpots_, rng, chicaPos_, 5.0f);
                    chicaRoamTimer_ = std::max(14.f, 36.f - activeDiff_.chica * 1.1f);
                } else if (chicaMovingInKitchen_) {
                    chicaPos_ = moveTowards(chicaPos_, chicaGoal_, 1.05f, dt, world);
                    chicaYaw_ = yawTowards(chicaPos_, chicaGoal_);
                    chicaWalkCycle_ += dt * 4.5f;
                    if (dist2D(chicaPos_, chicaGoal_) < 0.45f) {
                        chicaMovingInKitchen_ = false;
                        chicaIdleTimer_ = 2.6f;
                        audio.play3D("clank_kitchen", AudioBus::Animatronic, {chicaPos_.x, 1.4f, chicaPos_.y}, 55.f, pitchDist(rng));
                    }
                } else {
                    chicaIdleTimer_ -= dt;
                    chicaLookYaw_ = std::sin(chicaIdleTimer_ * 1.9f) * 24.f;
                    chicaLookPitch_ = -12.f + std::cos(chicaIdleTimer_ * 2.4f) * 7.f;
                    if (chicaIdleTimer_ <= 0.f) {
                        chicaGoal_ = pickRandomSpot(kitchenSpots_, rng, chicaPos_, 1.4f);
                        chicaMovingInKitchen_ = true;
                    }
                }
            }
        } else if (chicaState_ == ChicaState::Roaming) {
            chicaLookYaw_ = 0.f;
            chicaLookPitch_ = 0.f;

            // NOTE: Shining flashlight NEVER teleports Chica! Instead it alerts her (2s to turn off).
            if (flashlightOn && isLitByFlashlight(playerPos, playerYawDeg, chicaPos_, world, 13.5f)) {
                chicaState_ = ChicaState::Alerted;
                chicaAlertTimer_ = 0.f;
            } else if (musicBoxLevel <= 0.f) {
                chicaState_ = ChicaState::RecoveryWindow;
                chicaRecoveryTimer_ = kChicaRecoveryDuration;
            } else {
                if (dist2D(chicaPos_, chicaGoal_) < 1.2f) {
                    std::uniform_int_distribution<int> officeCoin(0, 3);
                    chicaGoal_ = (officeCoin(rng) == 0)
                                     ? sf::Vector2f{19.4f, 28.3f} // Approaches office from East Hall!
                                     : pickRandomSpot(roamSpots_, rng, chicaPos_, 5.0f);
                }
                sf::Vector2f nextWp = world.nextNavTarget(chicaPos_, chicaGoal_);
                float speed = 1.75f + activeDiff_.chica * 0.045f;
                chicaPos_ = moveTowards(chicaPos_, nextWp, speed, dt, world);
                chicaYaw_ = yawTowards(chicaPos_, nextWp);
                chicaWalkCycle_ += dt * 6.2f;

                float curSin = std::sin(chicaWalkCycle_);
                if (checkFootContact(chicaPrevSin_, curSin)) {
                    audio.play3D("step_chica", AudioBus::Animatronic, {chicaPos_.x, 0.25f, chicaPos_.y}, 80.f, pitchDist(rng));
                }
                chicaPrevSin_ = curSin;
            }
        } else if (chicaState_ == ChicaState::Alerted) {
            // Chica turns to face the player's flashlight. Player has 2.0s to turn OFF flashlight!
            chicaYaw_ = yawTowards(chicaPos_, playerPos);
            bool stillLit = flashlightOn && isLitByFlashlight(playerPos, playerYawDeg, chicaPos_, world, 14.5f);
            if (!stillLit) {
                chicaAlertTimer_ = std::max(0.f, chicaAlertTimer_ - dt * 2.5f);
                if (chicaAlertTimer_ <= 0.01f) {
                    // Returned safely to roaming (preserving exact world position!)
                    chicaState_ = ChicaState::Roaming;
                }
            } else {
                chicaAlertTimer_ += dt;
                if (chicaAlertTimer_ >= kChicaAlertWindow) {
                    // Failed to turn off flashlight in 2s -> Unstoppable Aggressive Pursuit!
                    chicaState_ = ChicaState::AggressivePursuit;
                    audio.play3D("clank_kitchen", AudioBus::Animatronic, {chicaPos_.x, 1.5f, chicaPos_.y}, 100.f, 0.85f);
                }
            }
        } else if (chicaState_ == ChicaState::AggressivePursuit) {
            // Significantly faster than player sprint (5.45f -> 5.85f), unstoppable by flashlight!
            sf::Vector2f nextWp = world.nextNavTarget(chicaPos_, playerPos);
            chicaPos_ = moveTowards(chicaPos_, nextWp, 5.85f, dt, world);
            chicaYaw_ = yawTowards(chicaPos_, nextWp);
            chicaWalkCycle_ += dt * 14.5f;

            float curSin = std::sin(chicaWalkCycle_);
            if (checkFootContact(chicaPrevSin_, curSin)) {
                audio.play3D("step_chica", AudioBus::Animatronic, {chicaPos_.x, 0.25f, chicaPos_.y}, 98.f, pitchDist(rng));
            }
            chicaPrevSin_ = curSin;
        } else if (chicaState_ == ChicaState::RecoveryWindow) {
            if (musicBoxLevel > 8.f) {
                chicaState_ = ChicaState::ReturningToKitchen;
            } else {
                chicaRecoveryTimer_ -= dt;
                sf::Vector2f nextWp = world.nextNavTarget(chicaPos_, playerPos);
                chicaPos_ = moveTowards(chicaPos_, nextWp, 2.0f + night * 0.1f, dt, world);
                chicaYaw_ = yawTowards(chicaPos_, nextWp);
                chicaWalkCycle_ += dt * 7.2f;
                if (chicaRecoveryTimer_ <= 0.f) {
                    chicaState_ = ChicaState::Hunting;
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
            sf::Vector2f nextWp = world.nextNavTarget(chicaPos_, playerPos);
            float speed = 2.50f + activeDiff_.chica * 0.055f;
            chicaPos_ = moveTowards(chicaPos_, nextWp, speed, dt, world);
            chicaYaw_ = yawTowards(chicaPos_, nextWp);
            chicaWalkCycle_ += dt * 9.0f;

            float curSin = std::sin(chicaWalkCycle_);
            if (checkFootContact(chicaPrevSin_, curSin)) {
                audio.play3D("step_chica", AudioBus::Animatronic, {chicaPos_.x, 0.25f, chicaPos_.y}, 92.f, pitchDist(rng));
            }
            chicaPrevSin_ = curSin;
        }

        if (chicaState_ != ChicaState::InKitchen &&
            dist2D(chicaPos_, playerPos) < 1.38f &&
            world.hasLineOfSight(chicaPos_.x, chicaPos_.y, playerPos.x, playerPos.y)) {
            ev.killerName = "NIGHTMARE CHICA";
            ev.killerModelIndex = 2;
            return ev;
        }
    }

    // ---------------------------------------------------------
    // 4. WITHERED BONNIE - 4-STAGE BACKSTAGE OR POWER OUTAGE HUNT
    // ---------------------------------------------------------
    if (activeDiff_.bonnie > 0 || powerOutage_) {
        if (bonnieStage_ == BonnieStage::ActiveHunt) {
            sf::Vector2f nextWp = world.nextNavTarget(bonniePos_, playerPos);
            float speed = 2.55f + activeDiff_.bonnie * 0.05f;
            bonniePos_ = moveTowards(bonniePos_, nextWp, speed, dt, world);
            bonnieYaw_ = yawTowards(bonniePos_, nextWp);
            bonnieWalkCycle_ += dt * 8.6f;

            float curSin = std::sin(bonnieWalkCycle_);
            if (checkFootContact(bonniePrevSin_, curSin)) {
                audio.play3D("step_bonnie", AudioBus::Animatronic, {bonniePos_.x, 0.25f, bonniePos_.y}, 92.f, pitchDist(rng));
            }
            bonniePrevSin_ = curSin;
        } else if (bonnieStage_ == BonnieStage::Stage1_HeadDown ||
                   bonnieStage_ == BonnieStage::Stage2_RedEyes ||
                   bonnieStage_ == BonnieStage::Stage3_ApproachingDoor) {
            bonnieStageTimer_ -= dt;
            if (bonnieStageTimer_ <= 0.f) {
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

        if (dist2D(bonniePos_, playerPos) < 1.38f && world.hasLineOfSight(bonniePos_.x, bonniePos_.y, playerPos.x, playerPos.y)) {
            ev.killerName = "WITHERED BONNIE";
            ev.killerModelIndex = 1;
            return ev;
        }
    }

    separateAnimatronics(world);
    return ev;
}

void AnimatronicManager::renderAll3D() const {
    const float freddyScale = 2.30f / std::max(0.1f, freddyModel_.getHeight());
    const float bonnieScale = 2.25f / std::max(0.1f, bonnieModel_.getHeight());
    const float chicaScale  = 2.20f / std::max(0.1f, chicaModel_.getHeight());
    const float foxyScale   = 2.35f / std::max(0.1f, foxyModel_.getHeight());

    if (freddyState_ == FreddyState::Hunting) {
        float twitchYaw = freddyTwitching_ ? (std::sin(elapsedAi_ * 45.f) * 14.f) : 0.f;
        float twitchPitch = freddyTwitching_ ? (std::cos(elapsedAi_ * 55.f) * 10.f) : 0.f;
        float twitchRoll = freddyTwitching_ ? (std::sin(elapsedAi_ * 38.f) * 12.f) : 0.f;
        glPushMatrix();
        glTranslatef(freddyPos_.x, 0.f, freddyPos_.y);
        glRotatef(freddyYaw_, 0.f, 1.f, 0.f);
        freddyModel_.render(palFreddy_, &furFreddy_, freddyWalkCycle_, !freddyTwitching_, twitchPitch, 0.f, twitchYaw, twitchRoll, 0.f, freddyScale);
        glPopMatrix();
    }

    {
        bool bonnieS4 = (bonnieStage_ == BonnieStage::Stage4_ExtremeCloseUp ||
                         bonnieStage_ == BonnieStage::Stage4_FlickerWarning);
        float headPitch = (bonnieStage_ == BonnieStage::Stage1_HeadDown) ? -22.f : 4.f;
        float armPoint = bonnieS4 ? -82.f : 0.f;
        glPushMatrix();
        glTranslatef(bonniePos_.x, 0.f, bonniePos_.y);
        glRotatef(bonnieYaw_, 0.f, 1.f, 0.f);
        bonnieModel_.render(palBonnie_, &furBonnie_, bonnieWalkCycle_, bonnieStage_ == BonnieStage::ActiveHunt, headPitch, 0.f, 0.f, 0.f, armPoint, bonnieScale);
        glPopMatrix();
    }

    {
        bool chicaHunt = (chicaState_ == ChicaState::RecoveryWindow || chicaState_ == ChicaState::Hunting || chicaState_ == ChicaState::AggressivePursuit);
        float headPitch = (chicaState_ == ChicaState::InKitchen) ? chicaLookPitch_ : 0.f;
        float headYaw = (chicaState_ == ChicaState::InKitchen) ? chicaLookYaw_ : 0.f;
        glPushMatrix();
        glTranslatef(chicaPos_.x, 0.f, chicaPos_.y);
        glRotatef(chicaYaw_, 0.f, 1.f, 0.f);
        chicaModel_.render(palChica_, &furChica_, chicaWalkCycle_, chicaHunt, headPitch, 0.f, headYaw, 0.f, 0.f, chicaScale);
        glPopMatrix();
    }

    {
        bool foxyAttack = (foxyStage_ == FoxyStage::Stage4_AttackLeftDoor || foxyStage_ == FoxyStage::Stage4_OfficeSearch);
        float jawOpen = (foxyStage_ == FoxyStage::Stage3_FullyOpen || foxyAttack) ? 24.f : 0.f;
        bool aggr = (foxyStage_ == FoxyStage::Stage3_FullyOpen) || foxyAttack;
        glPushMatrix();
        glTranslatef(foxyPos_.x, foxyY_, foxyPos_.y);
        glRotatef(foxyYaw_, 0.f, 1.f, 0.f);
        foxyModel_.render(palFoxy_, &furFoxy_, foxyWalkCycle_, aggr, 0.f, jawOpen, 0.f, 0.f, 0.f, foxyScale);
        glPopMatrix();
    }

    // Animated Cupcake moving across office when Right Door blocks Chica
    if (cupcakeActive_) {
        glDisable(GL_TEXTURE_2D);
        float emitC[4] = {0.95f, 0.35f, 0.45f, 1.f};
        glMaterialfv(GL_FRONT, GL_EMISSION, emitC);
        glColor3f(0.92f, 0.42f, 0.55f);
        float cy = 1.15f + std::abs(std::sin(elapsedAi_ * 14.f)) * 0.25f;
        glPushMatrix();
        glTranslatef(cupcakePos_.x, cy, cupcakePos_.y);
        glBegin(GL_QUADS);
        glVertex3f(-0.14f, -0.14f, 0.14f); glVertex3f(0.14f, -0.14f, 0.14f);
        glVertex3f(0.14f, 0.14f, 0.14f);  glVertex3f(-0.14f, 0.14f, 0.14f);
        glVertex3f(-0.14f, -0.14f, -0.14f); glVertex3f(0.14f, -0.14f, -0.14f);
        glVertex3f(0.14f, 0.14f, -0.14f);  glVertex3f(-0.14f, 0.14f, -0.14f);
        glEnd();
        glPopMatrix();
        float zero[4] = {0.f, 0.f, 0.f, 1.f};
        glMaterialfv(GL_FRONT, GL_EMISSION, zero);
        glEnable(GL_TEXTURE_2D);
    }
}

void AnimatronicManager::renderKillerJumpscare(int idx, float progress, float shakeX, float shakeY) const {
    const float freddyScale = 2.30f / std::max(0.1f, freddyModel_.getHeight());
    const float bonnieScale = 2.25f / std::max(0.1f, bonnieModel_.getHeight());
    const float chicaScale  = 2.20f / std::max(0.1f, chicaModel_.getHeight());
    const float foxyScale   = 2.35f / std::max(0.1f, foxyModel_.getHeight());

    float lungeT = std::min(1.f, progress / 0.14f);
    float easeLunge = 1.f - (1.f - lungeT) * (1.f - lungeT);
    float zPos = -2.55f + easeLunge * 1.43f; // Final Z = -1.12m: frames full face, eyes & jaw cleanly without clipping

    float t = progress * 1.75f;
    float headPitch = 0.f, headYaw = 0.f, headRoll = 0.f, jawOpen = 26.f, armCycle = 0.f;
    float yOffset = -2.00f;

    if (idx == 0) {
        yOffset = -2.00f; // Freddy 2.30m -> face center ~2.00m
        headPitch = std::sin(t * 36.f) * 10.f;
        headYaw = std::cos(t * 28.f) * 9.f;
        headRoll = std::sin(t * 22.f) * 7.f;
        armCycle = t * 22.f;
    } else if (idx == 1) {
        yOffset = -1.92f; // Bonnie 2.25m -> face/eyes center ~1.92m
        headPitch = std::sin(t * 40.f) * 10.f;
        headYaw = std::cos(t * 26.f) * 8.f;
        headRoll = std::cos(t * 32.f) * 8.f;
        armCycle = t * 24.f;
    } else if (idx == 2) {
        yOffset = -1.91f; // Chica 2.20m -> face center ~1.91m
        headPitch = -4.f + std::sin(t * 38.f) * 10.f;
        headYaw = std::sin(t * 26.f) * 9.f;
        armCycle = t * 20.f;
    } else {
        yOffset = -2.04f; // Foxy 2.35m -> face center ~2.04m
        zPos = -2.65f + easeLunge * 1.50f;
        headPitch = std::sin(t * 44.f) * 11.f;
        headYaw = std::cos(t * 30.f) * 9.f;
        armCycle = t * 26.f;
    }

    glPushMatrix();
    glTranslatef(shakeX * 0.16f, yOffset + shakeY * 0.14f, zPos);

    if (idx == 0) freddyModel_.render(palFreddy_, &furFreddy_, armCycle, false, headPitch, jawOpen, headYaw, headRoll, 0.f, freddyScale);
    else if (idx == 1) bonnieModel_.render(palBonnie_, &furBonnie_, armCycle, false, headPitch, jawOpen, headYaw, headRoll, -65.f, bonnieScale);
    else if (idx == 2) chicaModel_.render(palChica_, &furChica_, armCycle, false, headPitch, jawOpen, headYaw, headRoll, 0.f, chicaScale);
    else foxyModel_.render(palFoxy_, &furFoxy_, armCycle, false, headPitch, jawOpen, headYaw, headRoll, 0.f, foxyScale);

    glPopMatrix();
}

} // namespace fnn
