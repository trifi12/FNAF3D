#include "AIDirector.h"

#include <algorithm>
#include <cmath>

namespace fnn {

AIDirector::AIDirector()
    : rng_(std::random_device{}()) {
    resetForNight(1, nullptr);
}

void AIDirector::setDebugSeed(std::uint32_t seed) {
    useDebugSeed_ = true;
    debugSeed_ = seed;
    rng_.seed(seed);
}

void AIDirector::clearDebugSeed() {
    useDebugSeed_ = false;
    rng_.seed(std::random_device{}());
}

NightAIConfig AIDirector::buildNightConfig(int night, const std::array<int, 4>* customLevels) {
    NightAIConfig cfg{};
    if (customLevels != nullptr) {
        int sumLevels = 0;
        int activeCount = 0;
        for (int i = 0; i < 4; ++i) {
            cfg.aiLevels[static_cast<size_t>(i)] = std::clamp((*customLevels)[static_cast<size_t>(i)], 0, 20);
            cfg.activationHour[static_cast<size_t>(i)] = (cfg.aiLevels[static_cast<size_t>(i)] > 0) ? 0 : 99;
            if (cfg.aiLevels[static_cast<size_t>(i)] > 0) {
                sumLevels += cfg.aiLevels[static_cast<size_t>(i)];
                ++activeCount;
            }
        }
        float avg = (activeCount > 0) ? (static_cast<float>(sumLevels) / static_cast<float>(activeCount)) : 0.f;
        cfg.maxSimultaneousThreats = (sumLevels >= 55) ? 3 : ((sumLevels >= 22) ? 2 : 1);
        cfg.cooldownScale = std::clamp(1.30f - (avg / 20.f) * 0.58f, 0.70f, 1.35f);
        cfg.opportunityScale = std::clamp(0.72f + (avg / 20.f) * 0.54f, 0.65f, 1.28f);
        cfg.antiSyncWindowSec = std::clamp(7.0f - (avg / 20.f) * 3.8f, 3.0f, 7.5f);
        return cfg;
    }

    int n = std::clamp(night, 1, 6);
    switch (n) {
        case 1:
            // Night 1 — Learning Night: Freddy INACTIVE (0 all night), Bonnie 3->6, Chica 2->4, Foxy 0
            cfg.aiLevels       = {0, 3, 2, 0};
            cfg.activationHour = {99, 1, 2, 99};
            cfg.maxSimultaneousThreats = 1;
            cfg.cooldownScale = 1.48f;
            cfg.opportunityScale = 0.58f;
            cfg.antiSyncWindowSec = 9.0f;
            break;
        case 2:
            // Night 2 — Introduction of Pressure: Freddy INACTIVE (0 all night; wakes on Night 3!), Bonnie 5->8, Chica 4->7, Foxy 2->4
            cfg.aiLevels       = {0, 5, 4, 2};
            cfg.activationHour = {99, 0, 1, 3};
            cfg.maxSimultaneousThreats = 2;
            cfg.cooldownScale = 1.18f;
            cfg.opportunityScale = 0.76f;
            cfg.antiSyncWindowSec = 7.2f;
            break;
        case 3:
            // Night 3 — Multiple Threats (escalates at 2/3/4 AM up to 11/12/11/10)
            cfg.aiLevels       = {7, 8, 7, 6};
            cfg.activationHour = {1, 0, 0, 1};
            cfg.maxSimultaneousThreats = 2;
            cfg.cooldownScale = 1.00f;
            cfg.opportunityScale = 0.92f;
            cfg.antiSyncWindowSec = 5.6f;
            break;
        case 4:
            // Night 4 — High Pressure (escalates at 2/3/4 AM up to 16/15/15/15)
            cfg.aiLevels       = {10, 11, 10, 10};
            cfg.activationHour = {0, 0, 0, 0};
            cfg.maxSimultaneousThreats = 3;
            cfg.cooldownScale = 0.87f;
            cfg.opportunityScale = 1.04f;
            cfg.antiSyncWindowSec = 4.4f;
            break;
        case 5:
            // Night 5 — Extreme Difficulty (escalates at 2/3/4 AM up to 19/19/19/19)
            cfg.aiLevels       = {13, 14, 13, 13};
            cfg.activationHour = {0, 0, 0, 0};
            cfg.maxSimultaneousThreats = 3;
            cfg.cooldownScale = 0.78f;
            cfg.opportunityScale = 1.15f;
            cfg.antiSyncWindowSec = 3.5f;
            break;
        default:
            // Night 6 — Final Challenge (escalates at 2 AM -> 18/19/18/18, 3 AM -> 20/20/20/20)
            cfg.aiLevels       = {16, 17, 16, 16};
            cfg.activationHour = {0, 0, 0, 0};
            cfg.maxSimultaneousThreats = 3;
            cfg.cooldownScale = 0.72f;
            cfg.opportunityScale = 1.24f;
            cfg.antiSyncWindowSec = 3.0f;
            break;
    }
    return cfg;
}

int AIDirector::getHourlyAIBoost(int night, int animIdx, int currentHour) {
    if (animIdx < 0 || animIdx >= 4) return 0;
    int h = std::clamp(currentHour, 0, 5);
    int n = std::clamp(night, 1, 6);
    int boost = 0;
    switch (n) {
        case 1:
            if (animIdx == 1) { if (h >= 2) boost += 1; if (h >= 3) boost += 1; if (h >= 4) boost += 1; }      // Bonnie: 3 -> 4 -> 5 -> 6
            else if (animIdx == 2) { if (h >= 3) boost += 1; if (h >= 4) boost += 1; }                         // Chica: 2 -> 3 -> 4
            break;
        case 2:
            if (animIdx == 1) { if (h >= 2) boost += 1; if (h >= 3) boost += 1; if (h >= 4) boost += 1; }      // Bonnie: 5 -> 6 -> 7 -> 8
            else if (animIdx == 2) { if (h >= 2) boost += 1; if (h >= 3) boost += 1; if (h >= 4) boost += 1; } // Chica: 4 -> 5 -> 6 -> 7
            else if (animIdx == 3) { if (h >= 4) boost += 2; }                                                  // Foxy: 2 -> 4
            break;
        case 3:
            if (animIdx == 0) { if (h >= 2) boost += 1; if (h >= 3) boost += 2; if (h >= 4) boost += 1; } // Freddy: 7 -> 8 -> 10 -> 11
            else if (animIdx == 1) { if (h >= 2) boost += 1; if (h >= 3) boost += 1; if (h >= 4) boost += 2; } // Bonnie: 8 -> 9 -> 10 -> 12
            else if (animIdx == 2) { if (h >= 2) boost += 1; if (h >= 3) boost += 1; if (h >= 4) boost += 2; } // Chica: 7 -> 8 -> 9 -> 11
            else if (animIdx == 3) { if (h >= 2) boost += 1; if (h >= 3) boost += 2; if (h >= 4) boost += 1; } // Foxy: 6 -> 7 -> 9 -> 10
            break;
        case 4:
            if (animIdx == 0) { if (h >= 2) boost += 2; if (h >= 3) boost += 2; if (h >= 4) boost += 2; } // Freddy: 10 -> 12 -> 14 -> 16
            else if (animIdx == 1) { if (h >= 2) boost += 1; if (h >= 3) boost += 2; if (h >= 4) boost += 1; } // Bonnie: 11 -> 12 -> 14 -> 15
            else if (animIdx == 2) { if (h >= 2) boost += 1; if (h >= 3) boost += 2; if (h >= 4) boost += 2; } // Chica: 10 -> 11 -> 13 -> 15
            else if (animIdx == 3) { if (h >= 2) boost += 1; if (h >= 3) boost += 2; if (h >= 4) boost += 2; } // Foxy: 10 -> 11 -> 13 -> 15
            break;
        case 5:
            if (animIdx == 0) { if (h >= 2) boost += 2; if (h >= 3) boost += 2; if (h >= 4) boost += 2; } // Freddy: 13 -> 15 -> 17 -> 19
            else if (animIdx == 1) { if (h >= 2) boost += 2; if (h >= 3) boost += 2; if (h >= 4) boost += 1; } // Bonnie: 14 -> 16 -> 18 -> 19
            else if (animIdx == 2) { if (h >= 2) boost += 2; if (h >= 3) boost += 2; if (h >= 4) boost += 2; } // Chica: 13 -> 15 -> 17 -> 19
            else if (animIdx == 3) { if (h >= 2) boost += 2; if (h >= 3) boost += 2; if (h >= 4) boost += 2; } // Foxy: 13 -> 15 -> 17 -> 19
            break;
        default:
            // Night 6: +2 at 2 AM, +4 at 3 AM (reaches full 20/20/20/20 from 3 AM onward)
            if (h >= 2) boost += 2;
            if (h >= 3) boost += 2;
            break;
    }
    return boost;
}

void AIDirector::applyHourlyEscalation(int currentHour) {
    if (isCustom_) return; // Custom Night strictly preserves player-chosen AI 0..20
    int h = std::clamp(currentHour, 0, 5);
    if (h == lastAppliedHour_) return;
    lastAppliedHour_ = h;
    for (int i = 0; i < 4; ++i) {
        size_t idx = static_cast<size_t>(i);
        if (baseAiLevels_[idx] <= 0) {
            config_.aiLevels[idx] = 0;
            continue;
        }
        int boosted = std::clamp(baseAiLevels_[idx] + getHourlyAIBoost(currentNight_, i, h), 0, 20);
        if (config_.aiLevels[idx] != boosted) {
            config_.aiLevels[idx] = boosted;
            configureSlotBounds(i);
        }
    }
}

float AIDirector::randomRange(float lo, float hi) {
    if (hi <= lo) return lo;
    std::uniform_real_distribution<float> dist(lo, hi);
    return dist(rng_);
}

void AIDirector::configureSlotBounds(int idx) {
    if (idx < 0 || idx >= 4) return;
    int lvl = config_.aiLevels[static_cast<size_t>(idx)];
    float norm = static_cast<float>(lvl) / 20.f;
    auto& slot = slots_[static_cast<size_t>(idx)];

    // Deliberately distinct base cooldown ranges per animatronic to prevent rhythmic synchronization
    switch (idx) {
        case 0: // Freddy (lurk / stalk evaluation intervals)
            slot.minCooldown = (18.f - norm * 7.5f) * config_.cooldownScale;
            slot.maxCooldown = (34.f - norm * 13.0f) * config_.cooldownScale;
            break;
        case 1: // Bonnie (Backstage stage progression)
            slot.minCooldown = (11.5f - norm * 5.2f) * config_.cooldownScale;
            slot.maxCooldown = (25.5f - norm * 11.0f) * config_.cooldownScale;
            break;
        case 2: // Chica (Kitchen roam & patrol opportunity)
            slot.minCooldown = (13.0f - norm * 5.6f) * config_.cooldownScale;
            slot.maxCooldown = (27.5f - norm * 11.5f) * config_.cooldownScale;
            break;
        case 3: // Foxy (Pirate Cove curtains progression)
            slot.minCooldown = (10.5f - norm * 4.8f) * config_.cooldownScale;
            slot.maxCooldown = (24.0f - norm * 10.5f) * config_.cooldownScale;
            break;
    }
    slot.minCooldown = std::max(4.5f, slot.minCooldown);
    slot.maxCooldown = std::max(slot.minCooldown + 3.5f, slot.maxCooldown);
}

void AIDirector::resetForNight(int night, const std::array<int, 4>* customLevels) {
    currentNight_ = std::clamp(night, 1, 6);
    isCustom_ = (customLevels != nullptr);
    if (useDebugSeed_) {
        rng_.seed(debugSeed_);
    } else {
        rng_.seed(std::random_device{}());
    }

    config_ = buildNightConfig(currentNight_, customLevels);
    baseAiLevels_ = config_.aiLevels;
    lastAppliedHour_ = 0;
    globalStaggerTimer_ = 0.f;
    lastMajorEventIdx_ = -1;

    tensionPhase_ = TensionPhase::Calm;
    phaseTimer_ = 0.f;
    reliefCooldown_ = 0.f;
    tensionLevel_ = 0.f;
    heartbeatIntensity_ = 0.f;
    breathingIntensity_ = 0.f;
    vignetteIntensity_ = 0.f;
    prevActiveThreats_ = 0;

    // Stagger initial timers with distinct per-character phase offsets + random jitter
    static constexpr float kInitialPhaseOffset[4] = {11.0f, 3.0f, 7.5f, 15.0f};
    for (int i = 0; i < 4; ++i) {
        auto& s = slots_[static_cast<size_t>(i)];
        s = MovementSlot{};
        configureSlotBounds(i);
        s.timer = kInitialPhaseOffset[i] * config_.cooldownScale + randomRange(s.minCooldown * 0.55f, s.maxCooldown * 1.10f);
    }
}

bool AIDirector::isAnimatronicActive(int idx, int currentHour) const {
    if (idx < 0 || idx >= 4) return false;
    size_t i = static_cast<size_t>(idx);
    if (config_.aiLevels[i] <= 0) return false;
    return currentHour >= config_.activationHour[i];
}

int AIDirector::getEffectiveLevel(int idx) const {
    if (idx < 0 || idx >= 4) return 0;
    return config_.aiLevels[static_cast<size_t>(idx)];
}

void AIDirector::scheduleCooldown(int idx, float minSec, float maxSec) {
    if (idx < 0 || idx >= 4) return;
    auto& s = slots_[static_cast<size_t>(idx)];
    s.timer = randomRange(std::max(1.5f, minSec), std::max(minSec + 1.0f, maxSec));
}

void AIDirector::notifyMajorEvent(int idx) {
    lastMajorEventIdx_ = idx;
    globalStaggerTimer_ = config_.antiSyncWindowSec * randomRange(0.85f, 1.25f);
}

void AIDirector::update(float dt,
                        int currentHour,
                        float nearestAnimDist,
                        int activeHighThreats,
                        bool powerOutage,
                        bool playerCrouching,
                        bool cameraOpen) {
    (void)cameraOpen;
    applyHourlyEscalation(currentHour);
    if (globalStaggerTimer_ > 0.f) {
        globalStaggerTimer_ = std::max(0.f, globalStaggerTimer_ - dt);
    }
    if (reliefCooldown_ > 0.f) {
        reliefCooldown_ = std::max(0.f, reliefCooldown_ - dt);
    }

    phaseTimer_ += dt;

    // Compute raw danger signal (0..1) from real gameplay state
    float proxDanger = 1.f - std::clamp((nearestAnimDist - 1.8f) / 10.5f, 0.f, 1.f);
    float threatSignal = std::clamp(static_cast<float>(activeHighThreats) * 0.34f, 0.f, 0.85f);
    float nightBias = (static_cast<float>(currentNight_ - 1) / 5.f) * 0.10f + (static_cast<float>(currentHour) / 5.f) * 0.08f;
    float outageBoost = powerOutage ? (playerCrouching ? 0.32f : 0.45f) : 0.f;

    float rawDanger = std::clamp(std::max(proxDanger, threatSignal) + outageBoost + nightBias * 0.5f, 0.f, 1.f);

    // 6-phase Dynamic Tension state machine with intentional BriefRelief silence
    switch (tensionPhase_) {
        case TensionPhase::Calm:
            if (rawDanger >= 0.62f) {
                tensionPhase_ = TensionPhase::HighThreat;
                phaseTimer_ = 0.f;
            } else if (rawDanger >= 0.24f || phaseTimer_ >= 24.f) {
                tensionPhase_ = TensionPhase::Suspicion;
                phaseTimer_ = 0.f;
            }
            break;

        case TensionPhase::Suspicion:
            if (rawDanger >= 0.62f) {
                tensionPhase_ = TensionPhase::HighThreat;
                phaseTimer_ = 0.f;
            } else if (rawDanger >= 0.40f) {
                tensionPhase_ = TensionPhase::RisingTension;
                phaseTimer_ = 0.f;
            } else if (rawDanger < 0.14f && phaseTimer_ >= 16.f) {
                tensionPhase_ = TensionPhase::Calm;
                phaseTimer_ = 0.f;
            }
            break;

        case TensionPhase::RisingTension:
            if (rawDanger >= 0.64f) {
                tensionPhase_ = TensionPhase::HighThreat;
                phaseTimer_ = 0.f;
            } else if (rawDanger < 0.22f && phaseTimer_ >= 10.f) {
                tensionPhase_ = TensionPhase::BriefRelief;
                phaseTimer_ = 0.f;
                reliefCooldown_ = randomRange(7.5f, 13.0f);
            }
            break;

        case TensionPhase::HighThreat:
            if (rawDanger < 0.35f && activeHighThreats < prevActiveThreats_) {
                // Danger just passed -> intentional quiet relief window
                tensionPhase_ = TensionPhase::BriefRelief;
                phaseTimer_ = 0.f;
                reliefCooldown_ = randomRange(8.0f, 14.0f);
            } else if (rawDanger < 0.30f && phaseTimer_ >= 6.f) {
                tensionPhase_ = TensionPhase::BriefRelief;
                phaseTimer_ = 0.f;
                reliefCooldown_ = randomRange(6.5f, 11.5f);
            }
            break;

        case TensionPhase::BriefRelief:
            if (rawDanger >= 0.72f) {
                tensionPhase_ = TensionPhase::HighThreat;
                phaseTimer_ = 0.f;
            } else if (reliefCooldown_ <= 0.f) {
                tensionPhase_ = (rawDanger >= 0.28f) ? TensionPhase::RenewedPressure : TensionPhase::Calm;
                phaseTimer_ = 0.f;
            }
            break;

        case TensionPhase::RenewedPressure:
            if (rawDanger >= 0.60f) {
                tensionPhase_ = TensionPhase::HighThreat;
                phaseTimer_ = 0.f;
            } else if (phaseTimer_ >= 14.f) {
                tensionPhase_ = (rawDanger >= 0.32f) ? TensionPhase::RisingTension : TensionPhase::Suspicion;
                phaseTimer_ = 0.f;
            }
            break;
    }

    prevActiveThreats_ = activeHighThreats;

    // Smooth target tension, heartbeat, breathing & subtle screen vignette
    float phaseFloor = 0.f;
    switch (tensionPhase_) {
        case TensionPhase::Calm:            phaseFloor = 0.00f; break;
        case TensionPhase::Suspicion:       phaseFloor = 0.18f; break;
        case TensionPhase::RisingTension:   phaseFloor = 0.42f; break;
        case TensionPhase::HighThreat:      phaseFloor = 0.72f; break;
        case TensionPhase::BriefRelief:     phaseFloor = 0.05f; break;
        case TensionPhase::RenewedPressure: phaseFloor = 0.48f; break;
    }

    float targetTension = (tensionPhase_ == TensionPhase::BriefRelief)
                        ? std::min(rawDanger * 0.5f, 0.25f)
                        : std::clamp(std::max(rawDanger, phaseFloor * 0.85f), 0.f, 1.f);

    float riseRate = (targetTension > tensionLevel_) ? 2.4f : 0.95f;
    tensionLevel_ += (targetTension - tensionLevel_) * std::min(1.f, dt * riseRate);

    // Heartbeat: silent/very subtle when calm, rises clearly with proximity + HighThreat
    float targetHb = 0.f;
    if (tensionPhase_ != TensionPhase::Calm && tensionPhase_ != TensionPhase::BriefRelief) {
        float proxWeight = 1.f - std::clamp((nearestAnimDist - 1.5f) / 8.0f, 0.f, 1.f);
        targetHb = std::clamp(proxWeight * 0.78f + std::max(0.f, tensionLevel_ - 0.38f) * 0.55f, 0.f, 1.f);
    } else if (nearestAnimDist < 4.5f) {
        targetHb = std::clamp((4.5f - nearestAnimDist) / 4.5f * 0.55f, 0.f, 0.55f);
    }
    heartbeatIntensity_ += (targetHb - heartbeatIntensity_) * std::min(1.f, dt * 2.2f);

    // Breathing: moderate-to-high tension, gently suppressed during BriefRelief so silence breathes
    float targetBreath = 0.f;
    if (tensionPhase_ == TensionPhase::RisingTension ||
        tensionPhase_ == TensionPhase::HighThreat ||
        tensionPhase_ == TensionPhase::RenewedPressure) {
        targetBreath = std::clamp((tensionLevel_ - 0.30f) / 0.70f, 0.f, 1.f);
    }
    breathingIntensity_ += (targetBreath - breathingIntensity_) * std::min(1.f, dt * 1.4f);

    // Subtle horror vignette when danger is genuinely close
    float targetVig = std::clamp((heartbeatIntensity_ - 0.20f) * 0.85f, 0.f, 0.65f);
    vignetteIntensity_ += (targetVig - vignetteIntensity_) * std::min(1.f, dt * 2.0f);
}

bool AIDirector::evaluateOpportunity(int idx, float dt, const OpportunityContext& ctx) {
    if (!isAnimatronicActive(idx, ctx.currentHour)) return false;

    auto& slot = slots_[static_cast<size_t>(idx)];
    slot.timeSinceLastMove += dt;

    // Gentle pacing modulation from Dynamic Tension (never breaks rules or forces simultaneous jumps)
    float paceMult = 1.0f;
    if (tensionPhase_ == TensionPhase::BriefRelief) paceMult = 0.68f;
    else if (tensionPhase_ == TensionPhase::RenewedPressure) paceMult = 1.12f;

    slot.timer -= dt * paceMult;
    if (slot.timer > 0.f) return false;

    ++slot.totalOpportunities;

    // Anti-synchronization & Threat Budget guard for high-threat escalations
    if (ctx.isHighThreatAction) {
        if (ctx.activeHighThreats >= config_.maxSimultaneousThreats) {
            // Budget full: defer with randomized short stagger so animatronics naturally desync
            slot.timer = randomRange(4.8f, 9.2f) * config_.cooldownScale;
            return false;
        }
        if (globalStaggerTimer_ > 0.f && lastMajorEventIdx_ != idx) {
            // Another animatronic just escalated: stagger this one to prevent synchronized rush
            slot.timer = globalStaggerTimer_ + randomRange(2.4f, 6.2f);
            return false;
        }
    }

    // Controlled-randomness probability calculation considering all 10 gameplay factors
    int lvl = config_.aiLevels[static_cast<size_t>(idx)];
    float baseProb = (0.18f + (static_cast<float>(lvl) / 20.f) * 0.58f) * config_.opportunityScale;
    float hourBonus = static_cast<float>(std::clamp(ctx.currentHour, 0, 5)) * 0.035f;
    float pityBonus = std::min(0.28f, static_cast<float>(slot.failedRolls) * 0.075f);
    float waitBonus = std::min(0.14f, slot.timeSinceLastMove / 95.f * 0.14f);

    float prob = (baseProb + hourBonus + pityBonus + waitBonus) * ctx.stateWeight;

    // Spatial & gameplay awareness modifiers
    if (ctx.crowdedNearby) prob *= 0.72f;
    if (ctx.cameraWatched) prob *= 0.68f;
    if (ctx.doorClosed && ctx.distToOffice < 6.5f) prob *= 0.78f;
    if (tensionPhase_ == TensionPhase::BriefRelief && ctx.isHighThreatAction) prob *= 0.55f;

    prob = std::clamp(prob, 0.08f, 0.92f);

    std::uniform_real_distribution<float> roll(0.f, 1.f);
    if (roll(rng_) <= prob) {
        slot.timeSinceLastMove = 0.f;
        slot.failedRolls = 0;
        ++slot.totalMoves;
        // Randomized next cooldown with slight per-character jitter
        slot.timer = randomRange(slot.minCooldown, slot.maxCooldown);
        if (ctx.isHighThreatAction) {
            notifyMajorEvent(idx);
        }
        return true;
    }

    // Opportunity declined -> animatronic observes / waits before next check
    ++slot.failedRolls;
    slot.timer = randomRange(slot.minCooldown * 0.45f, slot.maxCooldown * 0.72f);
    return false;
}

const char* AIDirector::getTensionPhaseName() const {
    switch (tensionPhase_) {
        case TensionPhase::Calm:            return "CALM";
        case TensionPhase::Suspicion:       return "SUSPICION";
        case TensionPhase::RisingTension:   return "RISING TENSION";
        case TensionPhase::HighThreat:      return "HIGH THREAT";
        case TensionPhase::BriefRelief:     return "BRIEF RELIEF";
        case TensionPhase::RenewedPressure: return "RENEWED PRESSURE";
    }
    return "CALM";
}

} // namespace fnn
