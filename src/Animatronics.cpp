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
    world.resolveCollision(pos.x, pos.y, 0.42f);
    return pos;
}

bool checkFootContact(float prevSin, float curSin) {
    return (prevSin < 0.f && curSin >= 0.f) || (prevSin > 0.f && curSin <= 0.f);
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
    // 1. Freddy Fazbear (Synchronized 90-Second Cycle)
    freddyState_ = FreddyState::Dormant;
    freddyPos_ = {13.0f, 1.80f};
    freddyYaw_ = 0.f;
    freddyWalkCycle_ = 0.f;
    freddyPrevSin_ = 0.f;
    freddyCycleTimer_ = 90.0f; // First encounter after 90s
    freddyFaceFlashTimer_ = 0.f;
    freddySpots_ = {
        {7.0f, 4.3f},   {19.0f, 4.3f},  {13.0f, 7.6f},
        {7.0f, 11.2f},  {19.0f, 11.2f}, {22.4f, 7.4f},
        {8.5f, 14.5f},  {15.1f, 14.5f}, {5.85f, 17.5f}
    };
    freddyPatrol_ = {
        {13.0f, 7.6f}, {8.5f, 13.5f}, {8.5f, 20.8f},
        {11.8f, 20.8f}, {15.1f, 20.8f}, {15.1f, 13.5f}
    };
    freddyIdx_ = 0;

    // 2. Nightmare Foxy (Flashlight 5-second Stun)
    foxyPos_ = {2.85f, 10.10f};
    foxyYaw_ = 90.f;
    foxyWalkCycle_ = 0.f;
    foxyPrevSin_ = 0.f;
    foxyStunTimer_ = 0.f;
    foxyChasing_ = false;
    foxyPatrol_ = {
        {5.4f, 10.1f}, {7.5f, 11.5f}, {8.5f, 13.8f},
        {8.5f, 20.8f}, {11.8f, 20.8f}, {15.1f, 20.8f},
        {15.1f, 13.8f}, {13.0f, 7.6f}
    };
    foxyIdx_ = 0;

    // 3. Nightmare Chica (Music Box in Kitchen CAM 6)
    chicaPos_ = {19.30f, 14.90f};
    chicaYaw_ = 180.f;
    chicaWalkCycle_ = 0.f;
    chicaPrevSin_ = 0.f;
    chicaState_ = ChicaState::Sleeping;
    chicaPatrol_ = {
        {19.3f, 13.0f}, {19.3f, 11.2f}, {15.1f, 13.5f},
        {15.1f, 17.5f}, {15.1f, 20.8f}, {11.8f, 20.8f}
    };
    chicaIdx_ = 0;

    // 4. Withered Bonnie (Unstoppable 4-Stage Progression in Backstage CAM 5)
    bonniePos_ = {2.78f, 4.55f};
    bonnieYaw_ = 82.f;
    bonnieWalkCycle_ = 0.f;
    bonniePrevSin_ = 0.f;
    bonnieStage_ = BonnieStage::Stage1_HeadDown;
    bonnieStageTimer_ = std::max(12.f, 24.f - (night - 1) * 2.5f);
    bonniePatrol_ = {
        {4.8f, 5.25f}, {6.4f, 7.6f}, {8.5f, 13.5f},
        {8.5f, 18.0f}, {8.5f, 20.8f}, {11.8f, 20.8f}
    };
    bonnieIdx_ = 0;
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
    if (dot < 0.88f) return false;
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
    // Tight 3D cone specifically aimed at Freddy's face (~21 degrees)
    if (dot < 0.93f) return false;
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
    // 1. FREDDY FAZBEAR — SYNCHRONIZED 90-SECOND HUNT CYCLE
    // ---------------------------------------------------------
    if (freddyState_ == FreddyState::Dormant) {
        freddyCycleTimer_ -= dt;
        if (freddyCycleTimer_ <= 0.f) {
            freddyCycleTimer_ = 0.f;
            freddyState_ = FreddyState::Hunting;
            freddyFaceFlashTimer_ = 0.f;
            ev.freddySpawned = true;

            if (!freddySpots_.empty()) {
                std::uniform_int_distribution<size_t> dist(0, freddySpots_.size() - 1);
                sf::Vector2f nextSpot = freddySpots_[dist(rng)];
                for (int tries = 0; tries < 6 && dist2D(nextSpot, playerPos) < 5.0f; ++tries) {
                    nextSpot = freddySpots_[dist(rng)];
                }
                freddyPos_ = nextSpot;
                freddyYaw_ = yawTowards(freddyPos_, playerPos);
                audio.play3D("freddy_laugh", AudioBus::Animatronic, {freddyPos_.x, 2.1f, freddyPos_.y}, 90.f, 0.92f);
            }
        }
    } else {
        // Freddy is actively hunting and trackable on cameras
        bool seesPlayer = dist2D(freddyPos_, playerPos) < 12.0f &&
                          world.hasLineOfSight(freddyPos_.x, freddyPos_.y, playerPos.x, playerPos.y);
        sf::Vector2f target = seesPlayer ? playerPos : freddyPatrol_[freddyIdx_];
        float speed = seesPlayer ? (1.85f + night * 0.12f) : (1.35f + night * 0.08f);
        freddyPos_ = moveTowards(freddyPos_, target, speed, dt, world);
        freddyYaw_ = yawTowards(freddyPos_, target);
        freddyWalkCycle_ += dt * (seesPlayer ? 7.5f : 5.2f);
        float curSin = std::sin(freddyWalkCycle_);
        if (checkFootContact(freddyPrevSin_, curSin)) {
            audio.play3D("step_freddy", AudioBus::Animatronic, {freddyPos_.x, 0.25f, freddyPos_.y}, 92.f, pitchDist(rng));
        }
        freddyPrevSin_ = curSin;

        if (!seesPlayer && dist2D(freddyPos_, target) < 0.7f) {
            freddyIdx_ = (freddyIdx_ + 1) % freddyPatrol_.size();
        }

        // Strict face-targeted flashlight check (+1 hour ONCE per encounter, then vanish for 90s)
        if (flashlightOn && isFaceLitByFlashlight(playerPos, playerYawDeg, playerPitchDeg, playerEyeHeight, freddyPos_, 2.15f, world, 10.0f)) {
            freddyFaceFlashTimer_ += dt;
            if (freddyFaceFlashTimer_ >= 0.42f) {
                freddyFaceFlashTimer_ = 0.f;
                freddyState_ = FreddyState::Dormant;
                freddyCycleTimer_ = 90.0f; // Synchronized next 90s interval
                ev.freddyRewardedHour = true;
                audio.play3D("freddy_laugh", AudioBus::Animatronic, {freddyPos_.x, 2.1f, freddyPos_.y}, 85.f, 1.08f);
            }
        } else {
            freddyFaceFlashTimer_ = std::max(0.f, freddyFaceFlashTimer_ - dt * 1.6f);
        }

        if (freddyState_ == FreddyState::Hunting &&
            dist2D(freddyPos_, playerPos) < 1.18f &&
            world.hasLineOfSight(freddyPos_.x, freddyPos_.y, playerPos.x, playerPos.y)) {
            ev.killerName = "NIGHTMARE FREDDY";
            ev.killerModelIndex = 0;
            return ev;
        }
    }

    // ---------------------------------------------------------
    // 2. NIGHTMARE FOXY — FLASHLIGHT 5-SECOND STUN
    // ---------------------------------------------------------
    if (foxyStunTimer_ > 0.f) {
        foxyStunTimer_ = std::max(0.f, foxyStunTimer_ - dt);
    } else {
        bool litFoxy = flashlightOn && isLitByFlashlight(playerPos, playerYawDeg, foxyPos_, world, 11.0f);
        if (litFoxy) {
            foxyStunTimer_ = 5.0f; // Exact 5-second stun
            foxyChasing_ = false;
            ev.foxyStunned = true;
            audio.play3D("foxy_stun", AudioBus::Animatronic, {foxyPos_.x, 2.0f, foxyPos_.y}, 92.f, 1.0f);
        } else {
            bool seesPlayer = dist2D(foxyPos_, playerPos) < 12.5f &&
                              world.hasLineOfSight(foxyPos_.x, foxyPos_.y, playerPos.x, playerPos.y);
            foxyChasing_ = seesPlayer;
            sf::Vector2f target = seesPlayer ? playerPos : foxyPatrol_[foxyIdx_];
            float speed = seesPlayer ? (2.55f + night * 0.16f) : (1.70f + night * 0.11f);
            foxyPos_ = moveTowards(foxyPos_, target, speed, dt, world);
            foxyYaw_ = yawTowards(foxyPos_, target);
            foxyWalkCycle_ += dt * (seesPlayer ? 11.5f : 7.2f);
            float curSin = std::sin(foxyWalkCycle_);
            if (checkFootContact(foxyPrevSin_, curSin)) {
                audio.play3D("step_foxy", AudioBus::Animatronic, {foxyPos_.x, 0.25f, foxyPos_.y}, 92.f, pitchDist(rng));
            }
            foxyPrevSin_ = curSin;

            if (!seesPlayer && dist2D(foxyPos_, target) < 0.7f) {
                foxyIdx_ = (foxyIdx_ + 1) % foxyPatrol_.size();
            }

            if (dist2D(foxyPos_, playerPos) < 1.25f && world.hasLineOfSight(foxyPos_.x, foxyPos_.y, playerPos.x, playerPos.y)) {
                ev.killerName = "NIGHTMARE FOXY";
                ev.killerModelIndex = 3;
                return ev;
            }
        }
    }

    // ---------------------------------------------------------
    // 3. NIGHTMARE CHICA — KITCHEN MUSIC BOX SYSTEM
    // ---------------------------------------------------------
    float drainRate = 2.5f + (night - 1) * 0.42f;
    musicBoxLevel = std::max(0.f, musicBoxLevel - drainRate * dt);

    if (chicaState_ == ChicaState::Sleeping) {
        if (musicBoxLevel <= 30.f && musicBoxLevel > 0.f) {
            chicaState_ = ChicaState::Waking;
            audio.play3D("clank_kitchen", AudioBus::Animatronic, {chicaPos_.x, 1.5f, chicaPos_.y}, 75.f, 0.95f);
        } else if (musicBoxLevel <= 0.f) {
            chicaState_ = ChicaState::Active;
            ev.chicaWokeUp = true;
            audio.play3D("clank_kitchen", AudioBus::Animatronic, {chicaPos_.x, 1.5f, chicaPos_.y}, 95.f, 1.0f);
        }
    } else if (chicaState_ == ChicaState::Waking) {
        if (musicBoxLevel > 45.f) {
            chicaState_ = ChicaState::Sleeping;
        } else if (musicBoxLevel <= 0.f) {
            chicaState_ = ChicaState::Active;
            ev.chicaWokeUp = true;
            audio.play3D("clank_kitchen", AudioBus::Animatronic, {chicaPos_.x, 1.5f, chicaPos_.y}, 95.f, 1.05f);
        }
    } else {
        bool seesPlayer = dist2D(chicaPos_, playerPos) < 11.5f &&
                          world.hasLineOfSight(chicaPos_.x, chicaPos_.y, playerPos.x, playerPos.y);
        sf::Vector2f target = seesPlayer ? playerPos : chicaPatrol_[chicaIdx_];
        float speed = seesPlayer ? (2.20f + night * 0.14f) : (1.50f + night * 0.10f);
        chicaPos_ = moveTowards(chicaPos_, target, speed, dt, world);
        chicaYaw_ = yawTowards(chicaPos_, target);
        chicaWalkCycle_ += dt * (seesPlayer ? 9.0f : 5.8f);
        float curSin = std::sin(chicaWalkCycle_);
        if (checkFootContact(chicaPrevSin_, curSin)) {
            audio.play3D("step_chica", AudioBus::Animatronic, {chicaPos_.x, 0.25f, chicaPos_.y}, 90.f, pitchDist(rng));
        }
        chicaPrevSin_ = curSin;

        if (!seesPlayer && dist2D(chicaPos_, target) < 0.7f) {
            chicaIdx_ = (chicaIdx_ + 1) % chicaPatrol_.size();
        }

        if (dist2D(chicaPos_, playerPos) < 1.25f && world.hasLineOfSight(chicaPos_.x, chicaPos_.y, playerPos.x, playerPos.y)) {
            ev.killerName = "NIGHTMARE CHICA";
            ev.killerModelIndex = 2;
            return ev;
        }
    }

    // ---------------------------------------------------------
    // 4. WITHERED BONNIE — UNSTOPPABLE 4-STAGE PROGRESSION
    // ---------------------------------------------------------
    if (bonnieStage_ != BonnieStage::ActiveHunt) {
        bonnieStageTimer_ -= dt;
        if (bonnieStageTimer_ <= 0.f) {
            bonnieStageTimer_ = std::max(12.f, 24.f - (night - 1) * 2.5f);
            ev.bonnieStageChanged = true;
            if (bonnieStage_ == BonnieStage::Stage1_HeadDown) {
                bonnieStage_ = BonnieStage::Stage2_RedEyes;
                bonniePos_ = {2.78f, 4.55f};
                bonnieYaw_ = 78.f;
            } else if (bonnieStage_ == BonnieStage::Stage2_RedEyes) {
                bonnieStage_ = BonnieStage::Stage3_ApproachingDoor;
                bonniePos_ = {3.55f, 4.95f};
                bonnieYaw_ = 78.f;
            } else if (bonnieStage_ == BonnieStage::Stage3_ApproachingDoor) {
                bonnieStage_ = BonnieStage::Stage4_ExtremeCloseUp;
                bonniePos_ = {3.95f, 5.10f};
                bonnieYaw_ = 78.f;
            } else if (bonnieStage_ == BonnieStage::Stage4_ExtremeCloseUp) {
                bonnieStage_ = BonnieStage::ActiveHunt;
                audio.play3D("step_bonnie", AudioBus::Animatronic, {bonniePos_.x, 0.25f, bonniePos_.y}, 92.f, 0.85f);
            }
        }
    } else {
        bool seesPlayer = dist2D(bonniePos_, playerPos) < 11.5f &&
                          world.hasLineOfSight(bonniePos_.x, bonniePos_.y, playerPos.x, playerPos.y);
        sf::Vector2f target = seesPlayer ? playerPos : bonniePatrol_[bonnieIdx_];
        float speed = seesPlayer ? (2.25f + night * 0.14f) : (1.60f + night * 0.10f);
        bonniePos_ = moveTowards(bonniePos_, target, speed, dt, world);
        bonnieYaw_ = yawTowards(bonniePos_, target);
        bonnieWalkCycle_ += dt * (seesPlayer ? 9.2f : 6.0f);
        float curSin = std::sin(bonnieWalkCycle_);
        if (checkFootContact(bonniePrevSin_, curSin)) {
            audio.play3D("step_bonnie", AudioBus::Animatronic, {bonniePos_.x, 0.25f, bonniePos_.y}, 92.f, pitchDist(rng));
        }
        bonniePrevSin_ = curSin;

        if (!seesPlayer && dist2D(bonniePos_, target) < 0.7f) {
            bonnieIdx_ = (bonnieIdx_ + 1) % bonniePatrol_.size();
        }

        if (dist2D(bonniePos_, playerPos) < 1.25f && world.hasLineOfSight(bonniePos_.x, bonniePos_.y, playerPos.x, playerPos.y)) {
            ev.killerName = "WITHERED BONNIE";
            ev.killerModelIndex = 1;
            return ev;
        }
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
        glPushMatrix();
        glTranslatef(bonniePos_.x, 0.f, bonniePos_.y);
        glRotatef(bonnieYaw_, 0.f, 1.f, 0.f);
        bonnieModel_.render(palBonnie_, &furBonnie_, bonnieWalkCycle_, bonnieStage_ == BonnieStage::ActiveHunt, headPitch);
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
        float headPitch = (foxyStunTimer_ > 0.f) ? -35.f : 0.f;
        glPushMatrix();
        glTranslatef(foxyPos_.x, 0.f, foxyPos_.y);
        glRotatef(foxyYaw_, 0.f, 1.f, 0.f);
        foxyModel_.render(palFoxy_, &furFoxy_, foxyWalkCycle_, foxyChasing_, headPitch);
        glPopMatrix();
    }
}

void AnimatronicManager::renderKillerJumpscare(int idx, float progress, float shakeX, float shakeY) const {
    // Rapid forward lunge from -2.9m to extreme close-up (-0.90m) matching Nightmare Foxy framing
    float lungeT = std::min(1.f, progress / 0.13f);
    float easeLunge = 1.f - (1.f - lungeT) * (1.f - lungeT);
    float zPos = -2.85f + easeLunge * 1.97f; // Stops at -0.88m: face fills screen!

    float t = progress * 1.75f;
    float headPitch = 0.f, headYaw = 0.f, headRoll = 0.f, jawOpen = 0.f, armCycle = 0.f;
    float yOffset = -1.96f;

    if (idx == 0) { // Nightmare Freddy: heavy slamming roar + violent side-to-side thrash
        jawOpen = 14.f + 12.f * std::abs(std::sin(t * 24.f));
        headYaw = std::sin(t * 28.f) * 14.f;
        headRoll = std::cos(t * 22.f) * 9.f;
        headPitch = -4.f + std::sin(t * 18.f) * 8.f;
        armCycle = t * 14.f;
    } else if (idx == 1) { // Withered Bonnie: eerie tilted head + jittering jaw + lunging reach
        jawOpen = 16.f + 10.f * std::abs(std::sin(t * 32.f));
        headRoll = -16.f + std::sin(t * 26.f) * 15.f;
        headYaw = std::cos(t * 20.f) * 11.f;
        armCycle = t * 12.f;
        yOffset = -2.02f;
    } else if (idx == 2) { // Nightmare Chica: wide gaping jaw chomps + rapid pecking head snap
        jawOpen = 18.f + 14.f * std::abs(std::sin(t * 30.f));
        headPitch = -8.f + std::sin(t * 34.f) * 14.f;
        headRoll = std::sin(t * 19.f) * 7.f;
        armCycle = t * 13.f;
        yOffset = -1.92f;
    } else { // Nightmare Foxy: lightning lunge + wide snapping snout + aggressive diagonal tilt
        jawOpen = 20.f + 13.f * std::abs(std::sin(t * 36.f));
        headRoll = 12.f * std::sin(t * 29.f);
        headYaw = -8.f + 16.f * std::cos(t * 25.f);
        headPitch = 5.f + 10.f * std::sin(t * 31.f);
        armCycle = t * 16.f;
        yOffset = -2.05f;
    }

    glPushMatrix();
    glTranslatef(shakeX * 0.055f, yOffset + shakeY * 0.055f, zPos);
    glRotatef(180.f, 0.f, 1.f, 0.f);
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
