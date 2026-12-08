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
        {16.0f, 4.8f},  // Show Stage / North Dining
        {8.0f,  9.2f},  // West Dining
        {24.0f, 9.2f},  // East Dining
        {3.5f,  20.2f}, // Playroom
        {32.0f, 4.8f},  // Arcade Room
        {30.5f, 12.8f}, // Restrooms
        {25.5f, 20.5f}, // Kitchen
        {34.5f, 21.5f}, // Storage Warehouse
        {24.8f, 27.2f}, // Party & Maintenance
        {10.3f, 22.0f}, // West Hall
        {19.7f, 22.0f}  // East Hall
    };

    // 1. Freddy Fazbear (Free-Roam + 90-Second Encounter Cycle)
    freddyState_ = FreddyState::Dormant;
    freddyPos_ = {16.0f, 2.0f};
    freddyGoal_ = {16.0f, 9.2f};
    freddyYaw_ = 0.f;
    freddyWalkCycle_ = 0.f;
    freddyPrevSin_ = 0.f;
    freddyCycleTimer_ = 90.0f;
    freddyFaceFlashTimer_ = 0.f;

    // 2. Nightmare Foxy (4-Stage Pirate Cove -> Free-Roam NavMesh)
    foxyStage_ = FoxyStage::Stage1_CurtainsClosed;
    foxyStageTimer_ = std::max(10.f, 18.f - (night - 1) * 2.0f);
    foxyPos_ = {3.1f, 12.9f};
    foxyGoal_ = {16.0f, 9.2f};
    foxyYaw_ = 90.f;
    foxyWalkCycle_ = 0.f;
    foxyPrevSin_ = 0.f;
    foxyStunTimer_ = 0.f;
    foxyChasing_ = false;

    // 3. Nightmare Chica (Kitchen CAM 6 -> NavMesh Free-Roam)
    chicaPos_ = {24.8f, 20.5f};
    chicaGoal_ = {19.7f, 28.3f};
    chicaYaw_ = 0.f;
    chicaWalkCycle_ = 0.f;
    chicaPrevSin_ = 0.f;
    chicaState_ = ChicaState::Sleeping;

    // 4. Withered Bonnie (Backstage CAM 5 4-Stage)
    bonniePos_ = {2.8f, 6.2f};
    bonnieYaw_ = 85.f;
    bonnieWalkCycle_ = 0.f;
    bonniePrevSin_ = 0.f;
    bonnieStage_ = BonnieStage::Stage1_HeadDown;
    bonnieStageTimer_ = std::max(12.f, 24.f - (night - 1) * 2.5f);
}

bool AnimatronicManager::tryShockBonnie(int night) {
    if (bonnieStage_ != BonnieStage::Stage4_ExtremeCloseUp) {
        return false;
    }
    bonnieStage_ = BonnieStage::Stage1_HeadDown;
    bonniePos_ = {2.8f, 6.2f};
    bonnieYaw_ = 85.f;
    bonnieStageTimer_ = std::max(12.f, 24.f - (night - 1) * 2.5f);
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
    // 1. FREDDY FAZBEAR — FREE-ROAM NAVMESH + 90-SECOND CYCLE
    // ---------------------------------------------------------
    if (freddyState_ == FreddyState::Dormant) {
        freddyCycleTimer_ -= dt;
        if (freddyCycleTimer_ <= 0.f) {
            freddyCycleTimer_ = 0.f;
            freddyState_ = FreddyState::Hunting;
            freddyFaceFlashTimer_ = 0.f;
            ev.freddySpawned = true;
            freddyPos_ = pickRandomSpot(roamSpots_, rng, playerPos, 7.5f);
            freddyGoal_ = pickRandomSpot(roamSpots_, rng, freddyPos_, 5.0f);
            freddyYaw_ = yawTowards(freddyPos_, freddyGoal_);
            audio.play3D("freddy_laugh", AudioBus::Animatronic, {freddyPos_.x, 2.6f, freddyPos_.y}, 90.f, 0.92f);
        }
    } else {
        bool seesPlayer = dist2D(freddyPos_, playerPos) < 13.5f &&
                          world.hasLineOfSight(freddyPos_.x, freddyPos_.y, playerPos.x, playerPos.y);
        sf::Vector2f desiredGoal = seesPlayer ? playerPos : freddyGoal_;
        sf::Vector2f nextWp = world.nextNavTarget(freddyPos_, desiredGoal);
        float speed = seesPlayer ? (2.25f + night * 0.12f) : (1.75f + night * 0.08f);
        freddyPos_ = moveTowards(freddyPos_, nextWp, speed, dt, world);
        freddyYaw_ = yawTowards(freddyPos_, nextWp);
        freddyWalkCycle_ += dt * (seesPlayer ? 7.8f : 5.6f);

        float curSin = std::sin(freddyWalkCycle_);
        if (checkFootContact(freddyPrevSin_, curSin)) {
            audio.play3D("step_freddy", AudioBus::Animatronic, {freddyPos_.x, 0.25f, freddyPos_.y}, 92.f, pitchDist(rng));
        }
        freddyPrevSin_ = curSin;

        if (!seesPlayer && dist2D(freddyPos_, freddyGoal_) < 1.2f) {
            freddyGoal_ = pickRandomSpot(roamSpots_, rng, freddyPos_, 6.0f);
        }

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
    // 2. NIGHTMARE FOXY — 4-STAGE PIRATE COVE + FREE-ROAM NAVMESH
    // ---------------------------------------------------------
    if (foxyStage_ != FoxyStage::Stage4_FreeRoam) {
        foxyStageTimer_ -= dt;
        if (foxyStageTimer_ <= 0.f) {
            foxyStageTimer_ = std::max(10.f, 18.f - (night - 1) * 2.0f);
            if (foxyStage_ == FoxyStage::Stage1_CurtainsClosed) {
                foxyStage_ = FoxyStage::Stage2_SlightlyOpen;
                foxyPos_ = {4.35f, 12.9f};
                foxyYaw_ = 90.f;
            } else if (foxyStage_ == FoxyStage::Stage2_SlightlyOpen) {
                foxyStage_ = FoxyStage::Stage3_FullyOpen;
                foxyPos_ = {5.15f, 12.9f};
                foxyYaw_ = 90.f;
            } else if (foxyStage_ == FoxyStage::Stage3_FullyOpen) {
                foxyStage_ = FoxyStage::Stage4_FreeRoam;
                foxyPos_ = {6.8f, 12.9f}; // Steps cleanly out into Dining Area!
                foxyGoal_ = pickRandomSpot(roamSpots_, rng, foxyPos_, 6.0f);
                ev.foxyEscaped = true;
                audio.play3D("step_foxy", AudioBus::Animatronic, {foxyPos_.x, 0.25f, foxyPos_.y}, 95.f, 0.92f);
            }
        }
    } else {
        if (foxyStunTimer_ > 0.f) {
            foxyStunTimer_ = std::max(0.f, foxyStunTimer_ - dt);
        } else {
            bool litFoxy = flashlightOn && isLitByFlashlight(playerPos, playerYawDeg, foxyPos_, world, 13.5f);
            if (litFoxy) {
                foxyStunTimer_ = 5.0f;
                foxyChasing_ = false;
                ev.foxyStunned = true;
                audio.play3D("foxy_stun", AudioBus::Animatronic, {foxyPos_.x, 2.5f, foxyPos_.y}, 92.f, 1.0f);
            } else {
                bool seesPlayer = dist2D(foxyPos_, playerPos) < 14.5f &&
                                  world.hasLineOfSight(foxyPos_.x, foxyPos_.y, playerPos.x, playerPos.y);
                foxyChasing_ = seesPlayer;
                sf::Vector2f desiredGoal = seesPlayer ? playerPos : foxyGoal_;
                sf::Vector2f nextWp = world.nextNavTarget(foxyPos_, desiredGoal);
                // Moderate, reactable chase speed (slower than player sprint 5.45 m/s)
                float speed = seesPlayer ? (2.65f + night * 0.14f) : (2.05f + night * 0.10f);
                foxyPos_ = moveTowards(foxyPos_, nextWp, speed, dt, world);
                foxyYaw_ = yawTowards(foxyPos_, nextWp);
                foxyWalkCycle_ += dt * (seesPlayer ? 9.5f : 7.0f);

                float curSin = std::sin(foxyWalkCycle_);
                if (checkFootContact(foxyPrevSin_, curSin)) {
                    audio.play3D("step_foxy", AudioBus::Animatronic, {foxyPos_.x, 0.25f, foxyPos_.y}, 92.f, pitchDist(rng));
                }
                foxyPrevSin_ = curSin;

                if (!seesPlayer && dist2D(foxyPos_, foxyGoal_) < 1.2f) {
                    foxyGoal_ = pickRandomSpot(roamSpots_, rng, foxyPos_, 6.0f);
                }

                if (dist2D(foxyPos_, playerPos) < 1.40f && world.hasLineOfSight(foxyPos_.x, foxyPos_.y, playerPos.x, playerPos.y)) {
                    ev.killerName = "NIGHTMARE FOXY";
                    ev.killerModelIndex = 3;
                    return ev;
                }
            }
        }
    }

    // ---------------------------------------------------------
    // 3. NIGHTMARE CHICA — KITCHEN CAM 6 + NAVMESH FREE-ROAM
    // ---------------------------------------------------------
    float drainRate = 2.4f + (night - 1) * 0.42f;
    musicBoxLevel = std::max(0.f, musicBoxLevel - drainRate * dt);

    if (chicaState_ == ChicaState::Sleeping) {
        if (musicBoxLevel <= 30.f && musicBoxLevel > 0.f) {
            chicaState_ = ChicaState::Waking;
            audio.play3D("clank_kitchen", AudioBus::Animatronic, {chicaPos_.x, 1.5f, chicaPos_.y}, 75.f, 0.95f);
        } else if (musicBoxLevel <= 0.f) {
            chicaState_ = ChicaState::Active;
            ev.chicaWokeUp = true;
            chicaGoal_ = playerPos;
            audio.play3D("clank_kitchen", AudioBus::Animatronic, {chicaPos_.x, 1.5f, chicaPos_.y}, 95.f, 1.0f);
        }
    } else if (chicaState_ == ChicaState::Waking) {
        if (musicBoxLevel > 45.f) {
            chicaState_ = ChicaState::Sleeping;
        } else if (musicBoxLevel <= 0.f) {
            chicaState_ = ChicaState::Active;
            ev.chicaWokeUp = true;
            chicaGoal_ = playerPos;
            audio.play3D("clank_kitchen", AudioBus::Animatronic, {chicaPos_.x, 1.5f, chicaPos_.y}, 95.f, 1.05f);
        }
    } else {
        bool seesPlayer = dist2D(chicaPos_, playerPos) < 13.5f &&
                          world.hasLineOfSight(chicaPos_.x, chicaPos_.y, playerPos.x, playerPos.y);
        sf::Vector2f desiredGoal = seesPlayer ? playerPos : chicaGoal_;
        sf::Vector2f nextWp = world.nextNavTarget(chicaPos_, desiredGoal);
        float speed = seesPlayer ? (2.35f + night * 0.14f) : (1.80f + night * 0.10f);
        chicaPos_ = moveTowards(chicaPos_, nextWp, speed, dt, world);
        chicaYaw_ = yawTowards(chicaPos_, nextWp);
        chicaWalkCycle_ += dt * (seesPlayer ? 8.8f : 5.8f);

        float curSin = std::sin(chicaWalkCycle_);
        if (checkFootContact(chicaPrevSin_, curSin)) {
            audio.play3D("step_chica", AudioBus::Animatronic, {chicaPos_.x, 0.25f, chicaPos_.y}, 90.f, pitchDist(rng));
        }
        chicaPrevSin_ = curSin;

        if (!seesPlayer && dist2D(chicaPos_, chicaGoal_) < 1.2f) {
            chicaGoal_ = pickRandomSpot(roamSpots_, rng, chicaPos_, 6.0f);
        }

        if (dist2D(chicaPos_, playerPos) < 1.40f && world.hasLineOfSight(chicaPos_.x, chicaPos_.y, playerPos.x, playerPos.y)) {
            ev.killerName = "NIGHTMARE CHICA";
            ev.killerModelIndex = 2;
            return ev;
        }
    }

    // ---------------------------------------------------------
    // 4. WITHERED BONNIE — BACKSTAGE 4-STAGE + IMMEDIATE COLLISION JUMPSCARE
    // ---------------------------------------------------------
    if (bonnieStage_ != BonnieStage::ActiveHunt) {
        bonnieStageTimer_ -= dt;
        if (bonnieStageTimer_ <= 0.f) {
            bonnieStageTimer_ = std::max(12.f, 24.f - (night - 1) * 2.5f);
            ev.bonnieStageChanged = true;
            if (bonnieStage_ == BonnieStage::Stage1_HeadDown) {
                bonnieStage_ = BonnieStage::Stage2_RedEyes;
                bonniePos_ = {2.9f, 6.2f};
                bonnieYaw_ = 82.f;
            } else if (bonnieStage_ == BonnieStage::Stage2_RedEyes) {
                bonnieStage_ = BonnieStage::Stage3_ApproachingDoor;
                bonniePos_ = {3.8f, 6.4f};
                bonnieYaw_ = 80.f;
            } else if (bonnieStage_ == BonnieStage::Stage3_ApproachingDoor) {
                bonnieStage_ = BonnieStage::Stage4_ExtremeCloseUp;
                bonniePos_ = {4.35f, 6.6f};
                bonnieYaw_ = 78.f;
            } else if (bonnieStage_ == BonnieStage::Stage4_ExtremeCloseUp) {
                bonnieStage_ = BonnieStage::ActiveHunt;
                audio.play3D("step_bonnie", AudioBus::Animatronic, {bonniePos_.x, 0.25f, bonniePos_.y}, 92.f, 0.85f);
            }
        }
    } else {
        sf::Vector2f nextWp = world.nextNavTarget(bonniePos_, playerPos);
        float speed = 2.40f + night * 0.14f;
        bonniePos_ = moveTowards(bonniePos_, nextWp, speed, dt, world);
        bonnieYaw_ = yawTowards(bonniePos_, nextWp);
        bonnieWalkCycle_ += dt * 8.6f;

        float curSin = std::sin(bonnieWalkCycle_);
        if (checkFootContact(bonniePrevSin_, curSin)) {
            audio.play3D("step_bonnie", AudioBus::Animatronic, {bonniePos_.x, 0.25f, bonniePos_.y}, 92.f, pitchDist(rng));
        }
        bonniePrevSin_ = curSin;
    }

    // Immediate jumpscare on genuine physical contact with Withered Bonnie at ANY stage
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
        float headPitch = (bonnieStage_ == BonnieStage::Stage1_HeadDown) ? -28.f : 4.f;
        float armPoint = (bonnieStage_ == BonnieStage::Stage4_ExtremeCloseUp) ? -92.f : 0.f;
        glPushMatrix();
        glTranslatef(bonniePos_.x, 0.f, bonniePos_.y);
        glRotatef(bonnieYaw_, 0.f, 1.f, 0.f);
        bonnieModel_.render(palBonnie_, &furBonnie_, bonnieWalkCycle_, bonnieStage_ == BonnieStage::ActiveHunt, headPitch, 0.f, 0.f, 0.f, armPoint);
        glPopMatrix();
    }

    {
        float headPitch = (chicaState_ == ChicaState::Sleeping) ? -32.f : (chicaState_ == ChicaState::Waking ? -12.f : 0.f);
        glPushMatrix();
        glTranslatef(chicaPos_.x, 0.f, chicaPos_.y);
        glRotatef(chicaYaw_, 0.f, 1.f, 0.f);
        chicaModel_.render(palChica_, &furChica_, chicaWalkCycle_, chicaState_ == ChicaState::Active, headPitch);
        glPopMatrix();
    }

    {
        float headPitch = (foxyStage_ == FoxyStage::Stage4_FreeRoam && foxyStunTimer_ > 0.f) ? -35.f : 0.f;
        float jawOpen = (foxyStage_ == FoxyStage::Stage3_FullyOpen) ? 22.f : 0.f;
        bool aggr = (foxyStage_ == FoxyStage::Stage3_FullyOpen) || foxyChasing_;
        glPushMatrix();
        glTranslatef(foxyPos_.x, 0.f, foxyPos_.y);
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
