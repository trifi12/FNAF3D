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
    // 1. Freddy Fazbear (The One-Minute Hunt)
    freddyPos_ = {13.0f, 1.80f};
    freddyYaw_ = 0.f;
    freddyRelocateTimer_ = std::max(38.f, 60.f - (night - 1) * 4.f);
    freddyFlashTimer_ = 0.f;
    freddySpots_ = {
        {7.0f, 4.3f},   {19.0f, 4.3f},  {13.0f, 7.6f},
        {7.0f, 11.2f},  {19.0f, 11.2f}, {22.4f, 7.4f},
        {8.5f, 14.5f},  {8.5f, 20.8f},  {15.1f, 14.5f},
        {15.1f, 20.8f}, {5.85f, 17.5f}
    };

    // 2. Nightmare Foxy (Flashlight 5-second Stun)
    foxyPos_ = {2.85f, 10.10f};
    foxyYaw_ = 90.f;
    foxyWalkCycle_ = 0.f;
    foxyStunTimer_ = 0.f;
    foxyStepTimer_ = 0.f;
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
    chicaStepTimer_ = 0.f;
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
    bonnieStepTimer_ = 0.f;
    bonnieStage_ = BonnieStage::Stage1_HeadDown;
    bonnieStageTimer_ = std::max(11.f, 22.f - (night - 1) * 2.5f);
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

AIUpdateEvents AnimatronicManager::update(float dt,
                                          int night,
                                          const WorldMap& world,
                                          sf::Vector2f playerPos,
                                          float playerYawDeg,
                                          bool flashlightOn,
                                          float& musicBoxLevel,
                                          bool cameraOpen,
                                          int currentCamIdx,
                                          AudioManager& audio,
                                          std::mt19937& rng) {
    AIUpdateEvents ev;
    (void)cameraOpen;
    (void)currentCamIdx;

    // ---------------------------------------------------------
    // 1. FREDDY FAZBEAR — THE ONE-MINUTE HUNT (+1 Hour on Face Flash)
    // ---------------------------------------------------------
    freddyRelocateTimer_ -= dt;
    if (freddyRelocateTimer_ <= 0.f) {
        freddyRelocateTimer_ = std::max(38.f, 60.f - (night - 1) * 4.f);
        if (!freddySpots_.empty()) {
            std::uniform_int_distribution<size_t> dist(0, freddySpots_.size() - 1);
            sf::Vector2f nextSpot = freddySpots_[dist(rng)];
            if (dist2D(nextSpot, playerPos) < 2.2f) {
                nextSpot = freddySpots_[(dist(rng) + 1) % freddySpots_.size()];
            }
            freddyPos_ = nextSpot;
            freddyYaw_ = yawTowards(freddyPos_, playerPos);
            audio.play("freddy_laugh", 78.f, 0.92f);
        }
    }

    if (flashlightOn && isLitByFlashlight(playerPos, playerYawDeg, freddyPos_, world, 10.5f)) {
        freddyFlashTimer_ += dt;
        if (freddyFlashTimer_ >= 0.45f) {
            freddyFlashTimer_ = 0.f;
            ev.freddyRewardedHour = true;
            audio.play("freddy_laugh", 92.f, 1.05f);
            // Relocate Freddy immediately after rewarding +1 hour
            if (!freddySpots_.empty()) {
                std::uniform_int_distribution<size_t> dist(0, freddySpots_.size() - 1);
                freddyPos_ = freddySpots_[dist(rng)];
                freddyRelocateTimer_ = std::max(38.f, 60.f - (night - 1) * 4.f);
            }
        }
    } else {
        freddyFlashTimer_ = std::max(0.f, freddyFlashTimer_ - dt * 1.5f);
    }

    if (dist2D(freddyPos_, playerPos) < 1.15f && world.hasLineOfSight(freddyPos_.x, freddyPos_.y, playerPos.x, playerPos.y)) {
        ev.killerName = "NIGHTMARE FREDDY";
        ev.killerModelIndex = 0;
        return ev;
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
            audio.play("foxy_stun", 90.f, 1.0f);
        } else {
            bool seesPlayer = dist2D(foxyPos_, playerPos) < 12.5f &&
                              world.hasLineOfSight(foxyPos_.x, foxyPos_.y, playerPos.x, playerPos.y);
            foxyChasing_ = seesPlayer;
            sf::Vector2f target = seesPlayer ? playerPos : foxyPatrol_[foxyIdx_];
            float speed = seesPlayer ? (2.65f + night * 0.18f) : (1.75f + night * 0.12f);
            foxyPos_ = moveTowards(foxyPos_, target, speed, dt, world);
            foxyYaw_ = yawTowards(foxyPos_, target);
            foxyWalkCycle_ += dt * (seesPlayer ? 12.f : 7.5f);

            if (!seesPlayer && dist2D(foxyPos_, target) < 0.7f) {
                foxyIdx_ = (foxyIdx_ + 1) % foxyPatrol_.size();
            }

            foxyStepTimer_ -= dt;
            if (foxyStepTimer_ <= 0.f) {
                foxyStepTimer_ = seesPlayer ? 0.34f : 0.65f;
                float d = dist2D(foxyPos_, playerPos);
                if (d < 14.f) {
                    audio.play("footsteps", std::max(15.f, 85.f - d * 5.2f), seesPlayer ? 1.15f : 0.95f);
                }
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
    float drainRate = 2.6f + (night - 1) * 0.45f;
    musicBoxLevel = std::max(0.f, musicBoxLevel - drainRate * dt);

    if (chicaState_ == ChicaState::Sleeping) {
        if (musicBoxLevel <= 30.f && musicBoxLevel > 0.f) {
            chicaState_ = ChicaState::Waking;
            audio.play("clank_kitchen", 70.f, 0.95f);
        } else if (musicBoxLevel <= 0.f) {
            chicaState_ = ChicaState::Active;
            ev.chicaWokeUp = true;
            audio.play("clank_kitchen", 95.f, 1.0f);
        }
    } else if (chicaState_ == ChicaState::Waking) {
        if (musicBoxLevel > 45.f) {
            chicaState_ = ChicaState::Sleeping;
        } else if (musicBoxLevel <= 0.f) {
            chicaState_ = ChicaState::Active;
            ev.chicaWokeUp = true;
            audio.play("clank_kitchen", 95.f, 1.05f);
        }
    } else {
        // Active hunt
        bool seesPlayer = dist2D(chicaPos_, playerPos) < 11.5f &&
                          world.hasLineOfSight(chicaPos_.x, chicaPos_.y, playerPos.x, playerPos.y);
        sf::Vector2f target = seesPlayer ? playerPos : chicaPatrol_[chicaIdx_];
        float speed = seesPlayer ? (2.25f + night * 0.14f) : (1.55f + night * 0.10f);
        chicaPos_ = moveTowards(chicaPos_, target, speed, dt, world);
        chicaYaw_ = yawTowards(chicaPos_, target);
        chicaWalkCycle_ += dt * (seesPlayer ? 9.5f : 6.0f);

        if (!seesPlayer && dist2D(chicaPos_, target) < 0.7f) {
            chicaIdx_ = (chicaIdx_ + 1) % chicaPatrol_.size();
        }

        chicaStepTimer_ -= dt;
        if (chicaStepTimer_ <= 0.f) {
            chicaStepTimer_ = 0.58f;
            float d = dist2D(chicaPos_, playerPos);
            if (d < 13.f) {
                audio.play("footsteps", std::max(12.f, 75.f - d * 5.0f), 0.85f);
            }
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
            bonnieStageTimer_ = std::max(11.f, 22.f - (night - 1) * 2.5f);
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
                audio.play("footsteps", 85.f, 0.72f);
            }
        }
    } else {
        bool seesPlayer = dist2D(bonniePos_, playerPos) < 11.5f &&
                          world.hasLineOfSight(bonniePos_.x, bonniePos_.y, playerPos.x, playerPos.y);
        sf::Vector2f target = seesPlayer ? playerPos : bonniePatrol_[bonnieIdx_];
        float speed = seesPlayer ? (2.30f + night * 0.14f) : (1.65f + night * 0.10f);
        bonniePos_ = moveTowards(bonniePos_, target, speed, dt, world);
        bonnieYaw_ = yawTowards(bonniePos_, target);
        bonnieWalkCycle_ += dt * (seesPlayer ? 9.5f : 6.2f);

        if (!seesPlayer && dist2D(bonniePos_, target) < 0.7f) {
            bonnieIdx_ = (bonnieIdx_ + 1) % bonniePatrol_.size();
        }

        bonnieStepTimer_ -= dt;
        if (bonnieStepTimer_ <= 0.f) {
            bonnieStepTimer_ = 0.52f;
            float d = dist2D(bonniePos_, playerPos);
            if (d < 13.f) {
                audio.play("footsteps", std::max(14.f, 78.f - d * 5.0f), 0.78f);
            }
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
    // Freddy (on Show Stage platform y=0.45 if still at initial spot, else y=0.0)
    {
        float freddyY = (freddyPos_.y < 2.6f && freddyPos_.x > 9.4f && freddyPos_.x < 16.6f) ? 0.45f : 0.f;
        glPushMatrix();
        glTranslatef(freddyPos_.x, freddyY, freddyPos_.y);
        glRotatef(freddyYaw_, 0.f, 1.f, 0.f);
        freddyModel_.render(palFreddy_, &furFreddy_, 0.f, false, 0.f);
        glPopMatrix();
    }

    // Withered Bonnie (Stage 1 lowers head -28 deg; Stage 2-4 raises head to stare at CAM 5)
    {
        float headPitch = (bonnieStage_ == BonnieStage::Stage1_HeadDown) ? -28.f : 4.f;
        glPushMatrix();
        glTranslatef(bonniePos_.x, 0.f, bonniePos_.y);
        glRotatef(bonnieYaw_, 0.f, 1.f, 0.f);
        bonnieModel_.render(palBonnie_, &furBonnie_, bonnieWalkCycle_, bonnieStage_ == BonnieStage::ActiveHunt, headPitch);
        glPopMatrix();
    }

    // Nightmare Chica (Head lowered while sleeping in Kitchen)
    {
        float headPitch = (chicaState_ == ChicaState::Sleeping) ? -32.f : (chicaState_ == ChicaState::Waking ? -12.f : 0.f);
        glPushMatrix();
        glTranslatef(chicaPos_.x, 0.f, chicaPos_.y);
        glRotatef(chicaYaw_, 0.f, 1.f, 0.f);
        chicaModel_.render(palChica_, &furChica_, chicaWalkCycle_, chicaState_ == ChicaState::Active, headPitch);
        glPopMatrix();
    }

    // Nightmare Foxy (Head slumped when stunned for 5s)
    {
        float headPitch = (foxyStunTimer_ > 0.f) ? -35.f : 0.f;
        glPushMatrix();
        glTranslatef(foxyPos_.x, 0.f, foxyPos_.y);
        glRotatef(foxyYaw_, 0.f, 1.f, 0.f);
        foxyModel_.render(palFoxy_, &furFoxy_, foxyWalkCycle_, foxyChasing_, headPitch);
        glPopMatrix();
    }
}

void AnimatronicManager::renderKillerJumpscare(int idx, float shakeX, float shakeY) const {
    glPushMatrix();
    glTranslatef(shakeX * 0.08f, -1.65f + shakeY * 0.08f, -1.55f);
    glRotatef(180.f + shakeX * 3.f, 0.f, 1.f, 0.f);
    if (idx == 0) {
        freddyModel_.render(palFreddy_, &furFreddy_, 0.f, true, 0.f);
    } else if (idx == 1) {
        bonnieModel_.render(palBonnie_, &furBonnie_, 0.f, true, 0.f);
    } else if (idx == 2) {
        chicaModel_.render(palChica_, &furChica_, 0.f, true, 0.f);
    } else {
        foxyModel_.render(palFoxy_, &furFoxy_, 0.f, true, 0.f);
    }
    glPopMatrix();
}

} // namespace fnn
