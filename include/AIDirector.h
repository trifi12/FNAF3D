#pragma once

#include <array>
#include <cstdint>
#include <random>
#include <string>

namespace fnn {

enum class TensionPhase {
    Calm = 0,
    Suspicion,
    RisingTension,
    HighThreat,
    BriefRelief,
    RenewedPressure
};

struct NightAIConfig {
    std::array<int, 4> aiLevels;         // 0=Freddy, 1=Bonnie, 2=Chica, 3=Foxy (0..20)
    std::array<int, 4> activationHour;   // 0..5 = AM hour to wake up; >=6 = inactive
    int maxSimultaneousThreats = 2;      // Threat budget cap
    float cooldownScale = 1.0f;          // Higher = slower pace (Night 1)
    float opportunityScale = 1.0f;       // Probability multiplier
    float antiSyncWindowSec = 5.5f;      // Min stagger between major threat escalations
};

struct OpportunityContext {
    int currentHour = 0;                 // 0..5 (12 AM .. 5 AM)
    float distToOffice = 15.f;
    bool crowdedNearby = false;          // Another animatronic is in same/adjacent room
    bool cameraWatched = false;          // Player is currently watching this animatronic's cam
    bool doorClosed = false;             // Relevant office door is currently closed
    bool isHighThreatAction = false;     // Escalating to Stage 4, Attack, or Freddy Hunt spawn
    int activeHighThreats = 0;           // Current count of animatronics in high-threat state
    float stateWeight = 1.0f;            // State-specific multiplier (e.g., 0.7..1.3)
};

struct MovementSlot {
    float timer = 15.f;
    float minCooldown = 8.f;
    float maxCooldown = 24.f;
    float timeSinceLastMove = 0.f;
    int failedRolls = 0;
    int totalOpportunities = 0;
    int totalMoves = 0;
};

class AIDirector {
public:
    AIDirector();

    void setDebugSeed(std::uint32_t seed);
    void clearDebugSeed();

    void resetForNight(int night, const std::array<int, 4>* customLevels = nullptr);

    void update(float dt,
                int currentHour,
                float nearestAnimDist,
                int activeHighThreats,
                bool powerOutage,
                bool playerCrouching,
                bool cameraOpen);

    bool isAnimatronicActive(int idx, int currentHour) const;
    int getEffectiveLevel(int idx) const;

    // Evaluates an individual movement opportunity for animatronic idx (0..3).
    // Returns true ONLY when the slot timer expires AND controlled-randomness + anti-sync allow action.
    bool evaluateOpportunity(int idx, float dt, const OpportunityContext& ctx);

    // Manually resets an animatronic's cooldown (e.g. right after being repelled, shocked, or returning)
    void scheduleCooldown(int idx, float minSec, float maxSec);

    // Notify director that a major threat event happened (triggers anti-sync stagger window)
    void notifyMajorEvent(int idx);

    TensionPhase getTensionPhase() const { return tensionPhase_; }
    const char* getTensionPhaseName() const;
    float getTensionLevel() const { return tensionLevel_; }
    float getHeartbeatIntensity() const { return heartbeatIntensity_; }
    float getBreathingIntensity() const { return breathingIntensity_; }
    float getVignetteIntensity() const { return vignetteIntensity_; }
    bool isInReliefSilence() const { return tensionPhase_ == TensionPhase::BriefRelief || tensionPhase_ == TensionPhase::Calm; }

    const NightAIConfig& getConfig() const { return config_; }
    const MovementSlot& getSlot(int idx) const { return slots_[static_cast<size_t>(idx)]; }
    int getLastEscalator() const { return lastMajorEventIdx_; }

    static NightAIConfig buildNightConfig(int night, const std::array<int, 4>* customLevels = nullptr);
    static int getHourlyAIBoost(int night, int animIdx, int currentHour);

private:
    NightAIConfig config_{};
    std::array<int, 4> baseAiLevels_{};
    int lastAppliedHour_ = 0;
    std::array<MovementSlot, 4> slots_{};
    std::mt19937 rng_;
    bool useDebugSeed_ = false;
    std::uint32_t debugSeed_ = 1337u;

    int currentNight_ = 1;
    bool isCustom_ = false;

    // Anti-synchronization & threat pacing
    float globalStaggerTimer_ = 0.f;
    int lastMajorEventIdx_ = -1;

    // Dynamic Tension state
    TensionPhase tensionPhase_ = TensionPhase::Calm;
    float phaseTimer_ = 0.f;
    float reliefCooldown_ = 0.f;
    float tensionLevel_ = 0.f;
    float heartbeatIntensity_ = 0.f;
    float breathingIntensity_ = 0.f;
    float vignetteIntensity_ = 0.f;
    int prevActiveThreats_ = 0;

    float randomRange(float lo, float hi);
    void configureSlotBounds(int idx);
    void applyHourlyEscalation(int currentHour);
};

} // namespace fnn
