#pragma once

#include "Animatronics.h"
#include <SFML/Graphics.hpp>
#include <array>
#include <string>

namespace fnn {

enum class CamId {
    CAM_1A = 0, // Show Stage
    CAM_1B,     // Dining Area
    CAM_1C,     // Pirate Cove
    CAM_2A,     // West Hall
    CAM_2B,     // West Hall Corner
    CAM_3,      // Supply Closet
    CAM_4A,     // East Hall
    CAM_4B,     // East Hall Corner
    CAM_5,      // Backstage (Withered Bonnie)
    CAM_6,      // Kitchen & Music Box (FNAF 2 Wind-Up + Reverse Recall)
    CAM_7,      // Expanded Restrooms
    CAM_8,      // Arcade Room
    CAM_9,      // Children's Playroom
    CAM_10,     // Storage Warehouse
    CAM_11,     // Party & Maintenance Room
    Count
};

struct CamNode {
    std::string code;
    std::string name;
    sf::Vector3f pos;
    float yawDeg;
    float pitchDeg;
    sf::FloatRect mapBtn;
    bool hasFlashlight;
};

class CameraSystem {
public:
    void init(const std::string& textureDir);
    void reset();
    void toggle();
    void close();
    void selectCamera(CamId cam);
    bool handleClick(const sf::Vector2f& uiPos, bool& shockTriggered, bool& reverseBoxTriggered);
    bool isWindButtonHit(const sf::Vector2f& uiPos) const;
    bool isReverseButtonHit(const sf::Vector2f& uiPos) const;
    void update(float dt);

    void triggerBlackout(float durationSec = 2.0f);
    void triggerShockFlash(float durationSec = 0.22f);
    void triggerInterference(float durationSec = 0.35f);
    void setDynamicInterference(float level, int closestAnimIdx = -1);
    float getDynamicInterference() const { return dynamicInterference_; }
    bool isBlackedOut() const { return blackoutTimer_ > 0.f; }
    float getBlackoutTimer() const { return blackoutTimer_; }
    float getAnimatedYaw() const;

    void toggleFlashlight();
    void setFlashlight(bool on);
    bool isFlashlightOn() const;

    bool isOpen() const { return open_ && blackoutTimer_ <= 0.f; }
    CamId getCurrentCam() const { return currentCam_; }
    const CamNode& getCurrentNode() const { return nodes_[static_cast<size_t>(currentCam_)]; }

    void renderOverlay(sf::RenderTarget& target,
                       const sf::Font& font,
                       float musicBoxLevel,
                       bool windingActive,
                       bool reverseBoxActive,
                       bool chicaInKitchen,
                       bool chicaReturning,
                       int chicaCamIdx,
                       BonnieStage bonnieStage,
                       bool leftDoorClosed,
                       bool rightDoorClosed) const;

private:
    bool open_ = false;
    bool flashlightOn_ = false;
    CamId currentCam_ = CamId::CAM_1A;
    float switchStaticTimer_ = 0.f;
    float interferenceTimer_ = 0.f;
    float dynamicInterference_ = 0.f;
    float targetDynamicInterference_ = 0.f;
    int dynamicInterfAnimIdx_ = -1;
    float dynamicGlitchTimer_ = 0.f;
    float dynamicGlitchCooldown_ = 1.2f;
    float panPhase_ = 0.f;
    float staticScroll_ = 0.f;
    float recBlink_ = 0.f;
    float flashPulse_ = 0.f;
    float shockFlashTimer_ = 0.f;
    float blackoutTimer_ = 0.f;

    sf::Texture staticTex_;
    sf::FloatRect flashBtnRect_{{44.f, 92.f}, {226.f, 36.f}};
    sf::FloatRect shockBtnRect_{{44.f, 136.f}, {226.f, 38.f}};
    sf::FloatRect windBtnRect_{{44.f, 472.f}, {280.f, 84.f}};
    sf::FloatRect reverseBtnRect_{{44.f, 586.f}, {280.f, 54.f}};
    std::array<CamNode, static_cast<size_t>(CamId::Count)> nodes_;

    static CamNode makeCam(const std::string& code, const std::string& name, sf::Vector3f pos, sf::Vector3f target, sf::FloatRect btn, bool hasLight);
};

} // namespace fnn
