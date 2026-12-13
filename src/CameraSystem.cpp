#include "CameraSystem.h"
#include "Platform.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>

namespace fnn {

namespace {
constexpr float kPi = 3.14159265359f;
}

CamNode CameraSystem::makeCam(const std::string& code,
                              const std::string& name,
                              sf::Vector3f pos,
                              sf::Vector3f target,
                              sf::FloatRect btn,
                              bool hasLight) {
    float dx = target.x - pos.x;
    float dy = target.y - pos.y;
    float dz = target.z - pos.z;
    float horiz = std::max(0.01f, std::hypot(dx, dz));
    float yawDeg = std::atan2(dx, -dz) * (180.f / kPi);
    float pitchDeg = std::atan2(dy, horiz) * (180.f / kPi);
    return {code, name, pos, yawDeg, pitchDeg, btn, hasLight};
}

void CameraSystem::init(const std::string& textureDir) {
    if (staticTex_.loadFromFile(textureDir + "/static_noise.png")) {
        staticTex_.setRepeated(true);
    }

    nodes_[static_cast<size_t>(CamId::CAM_1A)] = makeCam("CAM 1A", "SHOW STAGE",       {16.0f, 3.65f, 6.6f},  {16.0f, 1.3f, 2.0f},  {{1035.f, 412.f}, {54.f, 24.f}}, true);
    nodes_[static_cast<size_t>(CamId::CAM_1B)] = makeCam("CAM 1B", "DINING AREA",      {6.8f,  3.75f, 4.4f},  {16.5f, 1.0f, 10.5f}, {{1020.f, 442.f}, {54.f, 24.f}}, true);
    // CAM 1C mounted high INSIDE Pirate Cove booth looking sharply downward at Foxy (claustrophobic surveillance angle)
    nodes_[static_cast<size_t>(CamId::CAM_1C)] = makeCam("CAM 1C", "PIRATE COVE",      {5.35f,  4.22f, 10.95f}, {3.45f, 1.55f, 12.95f}, {{962.f,  474.f}, {54.f, 24.f}}, true);
    nodes_[static_cast<size_t>(CamId::CAM_2A)] = makeCam("CAM 2A", "WEST HALL",        {10.3f, 3.55f, 17.4f}, {10.3f, 1.1f, 25.0f}, {{1000.f, 540.f}, {54.f, 24.f}}, true);
    nodes_[static_cast<size_t>(CamId::CAM_2B)] = makeCam("CAM 2B", "WEST HALL CORNER", {10.3f, 3.45f, 31.8f}, {10.3f, 1.2f, 24.5f}, {{1000.f, 570.f}, {54.f, 24.f}}, false);
    nodes_[static_cast<size_t>(CamId::CAM_3)]  = makeCam("CAM 3",  "SUPPLY CLOSET",    {7.8f,  3.45f, 25.2f}, {5.4f,  1.0f, 28.0f}, {{932.f,  552.f}, {50.f, 24.f}}, false);
    nodes_[static_cast<size_t>(CamId::CAM_4A)] = makeCam("CAM 4A", "EAST HALL",        {19.7f, 3.55f, 17.4f}, {19.7f, 1.1f, 25.0f}, {{1088.f, 540.f}, {54.f, 24.f}}, true);
    nodes_[static_cast<size_t>(CamId::CAM_4B)] = makeCam("CAM 4B", "EAST HALL CORNER", {19.7f, 3.45f, 31.8f}, {19.7f, 1.2f, 24.5f}, {{1088.f, 570.f}, {54.f, 24.f}}, false);
    nodes_[static_cast<size_t>(CamId::CAM_5)]  = makeCam("CAM 5",  "BACKSTAGE",        {5.2f,  3.25f, 6.8f},  {2.9f,  1.5f, 5.8f},  {{928.f,  442.f}, {50.f, 24.f}}, true);
    nodes_[static_cast<size_t>(CamId::CAM_6)]  = makeCam("CAM 6",  "KITCHEN",          {28.8f, 3.60f, 17.5f}, {24.8f, 1.2f, 21.0f}, {{1152.f, 514.f}, {50.f, 24.f}}, true);
    nodes_[static_cast<size_t>(CamId::CAM_7)]  = makeCam("CAM 7",  "RESTROOMS",        {27.2f, 3.65f, 16.5f}, {32.5f, 1.1f, 11.8f}, {{1152.f, 474.f}, {50.f, 24.f}}, true);
    nodes_[static_cast<size_t>(CamId::CAM_8)]  = makeCam("CAM 8",  "ARCADE ROOM",      {27.2f, 3.65f, 7.8f},  {32.5f, 1.2f, 2.5f},  {{1152.f, 438.f}, {50.f, 24.f}}, true);
    nodes_[static_cast<size_t>(CamId::CAM_9)]  = makeCam("CAM 9",  "PLAYROOM",         {5.5f,  3.65f, 24.0f}, {2.4f,  1.0f, 19.5f}, {{928.f,  506.f}, {50.f, 24.f}}, true);
    nodes_[static_cast<size_t>(CamId::CAM_10)] = makeCam("CAM 10", "WAREHOUSE",        {30.5f, 3.65f, 26.8f}, {36.0f, 1.2f, 21.0f}, {{1188.f, 552.f}, {56.f, 24.f}}, true);
    nodes_[static_cast<size_t>(CamId::CAM_11)] = makeCam("CAM 11", "PARTY & MAINT.",   {22.2f, 3.65f, 31.8f}, {26.2f, 1.1f, 27.5f}, {{1152.f, 586.f}, {56.f, 24.f}}, true);
}

void CameraSystem::reset() {
    open_ = false;
    flashlightOn_ = false;
    blackoutTimer_ = 0.f;
    currentCam_ = CamId::CAM_1A;
    switchStaticTimer_ = 0.f;
    interferenceTimer_ = 0.f;
    dynamicInterference_ = 0.f;
    targetDynamicInterference_ = 0.f;
    dynamicInterfAnimIdx_ = -1;
    dynamicGlitchTimer_ = 0.f;
    dynamicGlitchCooldown_ = 1.2f;
    panPhase_ = 0.f;
    staticScroll_ = 0.f;
    recBlink_ = 0.f;
    flashPulse_ = 0.f;
    shockFlashTimer_ = 0.f;
}

void CameraSystem::toggle() {
    if (blackoutTimer_ > 0.f) return;
    open_ = !open_;
    flashlightOn_ = false;
    switchStaticTimer_ = 0.25f;
}

void CameraSystem::close() {
    open_ = false;
    flashlightOn_ = false;
}

void CameraSystem::triggerBlackout(float durationSec) {
    open_ = false;
    flashlightOn_ = false;
    shockFlashTimer_ = 0.f;
    blackoutTimer_ = durationSec;
}

void CameraSystem::triggerShockFlash(float durationSec) {
    shockFlashTimer_ = std::max(shockFlashTimer_, durationSec);
}

void CameraSystem::triggerInterference(float durationSec) {
    if (!isOpen()) return;
    interferenceTimer_ = std::max(interferenceTimer_, durationSec);
}

void CameraSystem::setDynamicInterference(float level, int closestAnimIdx) {
    targetDynamicInterference_ = std::clamp(level, 0.f, 1.f);
    dynamicInterfAnimIdx_ = closestAnimIdx;
}

float CameraSystem::getAnimatedYaw() const {
    const auto& cur = getCurrentNode();
    // Subtle motorized FNAF-style CCTV pan (tighter on Backstage & Kitchen so Bonnie/Chica never leave frame)
    float amp = (currentCam_ == CamId::CAM_5 || currentCam_ == CamId::CAM_6 || currentCam_ == CamId::CAM_1C) ? 2.8f
              : (currentCam_ == CamId::CAM_3) ? 4.5f
                                              : 8.5f;
    float wave = std::clamp(std::sin(panPhase_) * 1.32f, -1.f, 1.f);
    // Tiny subtle horizontal camera signal jitter during brief dynamic interference spikes (<= 0.35 deg)
    float jitter = (dynamicGlitchTimer_ > 0.f && dynamicInterference_ > 0.25f)
                 ? (std::sin(recBlink_ * 73.f) * 0.32f * dynamicInterference_) : 0.f;
    return cur.yawDeg + wave * amp + jitter;
}

void CameraSystem::selectCamera(CamId cam) {
    if (cam == currentCam_ || blackoutTimer_ > 0.f) return;
    currentCam_ = cam;
    flashlightOn_ = false;
    switchStaticTimer_ = 0.25f;
}

void CameraSystem::toggleFlashlight() {
    if (!isOpen()) return;
    if (!getCurrentNode().hasFlashlight) {
        flashlightOn_ = false;
        return;
    }
    flashlightOn_ = !flashlightOn_;
    flashPulse_ = 0.18f;
}

void CameraSystem::setFlashlight(bool on) {
    flashlightOn_ = (isOpen() && getCurrentNode().hasFlashlight && on);
}

bool CameraSystem::isFlashlightOn() const {
    return isOpen() && flashlightOn_ && getCurrentNode().hasFlashlight;
}

bool CameraSystem::isWindButtonHit(const sf::Vector2f& uiPos) const {
    if (!isOpen() || currentCam_ != CamId::CAM_6) return false;
    float pad = Platform::isTouchControlsEnabled() ? 10.f : 0.f;
    sf::FloatRect r({windBtnRect_.position.x - pad, windBtnRect_.position.y - pad},
                    {windBtnRect_.size.x + pad * 2.f, windBtnRect_.size.y + pad * 2.f});
    return r.contains(uiPos);
}

bool CameraSystem::isReverseButtonHit(const sf::Vector2f& uiPos) const {
    if (!isOpen() || currentCam_ != CamId::CAM_6) return false;
    float pad = Platform::isTouchControlsEnabled() ? 10.f : 0.f;
    sf::FloatRect r({reverseBtnRect_.position.x - pad, reverseBtnRect_.position.y - pad},
                    {reverseBtnRect_.size.x + pad * 2.f, reverseBtnRect_.size.y + pad * 2.f});
    return r.contains(uiPos);
}

bool CameraSystem::handleClick(const sf::Vector2f& uiPos, bool& shockTriggered, bool& reverseBoxTriggered) {
    shockTriggered = false;
    reverseBoxTriggered = false;
    if (!isOpen()) return false;

    const float pad = Platform::isTouchControlsEnabled() ? 8.f : 0.f;
    auto hit = [&](const sf::FloatRect& base) {
        return sf::FloatRect({base.position.x - pad, base.position.y - pad},
                             {base.size.x + pad * 2.f, base.size.y + pad * 2.f}).contains(uiPos);
    };

    if (currentCam_ == CamId::CAM_5 && hit(shockBtnRect_)) {
        shockTriggered = true;
        return true;
    }
    if (currentCam_ == CamId::CAM_6 && hit(reverseBtnRect_)) {
        reverseBoxTriggered = true;
        return true;
    }
    if (getCurrentNode().hasFlashlight && hit(flashBtnRect_)) {
        toggleFlashlight();
        return true;
    }
    for (size_t i = 0; i < nodes_.size(); ++i) {
        if (hit(nodes_[i].mapBtn)) {
            selectCamera(static_cast<CamId>(i));
            return true;
        }
    }
    return false;
}

void CameraSystem::update(float dt) {
    recBlink_ += dt;
    panPhase_ += dt * 0.34f;
    if (shockFlashTimer_ > 0.f) {
        shockFlashTimer_ = std::max(0.f, shockFlashTimer_ - dt);
    }
    if (blackoutTimer_ > 0.f) {
        blackoutTimer_ = std::max(0.f, blackoutTimer_ - dt);
        open_ = false;
        flashlightOn_ = false;
        return;
    }
    if (!open_) {
        dynamicInterference_ = 0.f;
        targetDynamicInterference_ = 0.f;
        dynamicGlitchTimer_ = 0.f;
        return;
    }
    switchStaticTimer_ = std::max(0.f, switchStaticTimer_ - dt);
    interferenceTimer_ = std::max(0.f, interferenceTimer_ - dt);
    flashPulse_ = std::max(0.f, flashPulse_ - dt);
    float rate = (targetDynamicInterference_ > dynamicInterference_) ? 3.5f : 2.6f;
    dynamicInterference_ += (targetDynamicInterference_ - dynamicInterference_) * std::min(1.f, dt * rate);
    if (dynamicInterference_ < 0.01f && targetDynamicInterference_ <= 0.01f) dynamicInterference_ = 0.f;

    // Intermittent, subtle horizontal interference pulses (never continuous irritating strobing)
    if (dynamicInterference_ > 0.14f) {
        if (dynamicGlitchTimer_ > 0.f) {
            dynamicGlitchTimer_ = std::max(0.f, dynamicGlitchTimer_ - dt);
        } else {
            dynamicGlitchCooldown_ -= dt;
            if (dynamicGlitchCooldown_ <= 0.f) {
                dynamicGlitchTimer_ = 0.07f + dynamicInterference_ * 0.08f;
                float baseCd = 2.25f - dynamicInterference_ * 1.25f; // ~1.0s..2.1s between brief pulses
                float jitter = static_cast<float>(std::rand() % 100) * 0.006f;
                dynamicGlitchCooldown_ = std::max(0.75f, baseCd + jitter);
            }
        }
    } else {
        dynamicGlitchTimer_ = 0.f;
        dynamicGlitchCooldown_ = 1.0f;
    }

    staticScroll_ += dt * 260.f;
    if (staticScroll_ > 720.f) staticScroll_ -= 720.f;
}

void CameraSystem::renderOverlay(sf::RenderTarget& target,
                                 const sf::Font& font,
                                 float musicBoxLevel,
                                 bool windingActive,
                                 bool reverseBoxActive,
                                 bool chicaInKitchen,
                                 bool chicaReturning,
                                 int chicaCamIdx,
                                 BonnieStage bonnieStage,
                                 bool leftDoorClosed,
                                 bool rightDoorClosed) const {
    if (!isOpen()) return;

    const auto& cur = getCurrentNode();
    const auto& curView = target.getView();
    const sf::Vector2f viewSz = curView.getSize();
    const sf::Vector2f viewPos = curView.getCenter() - viewSz * 0.5f;
    const bool chicaStaticBlocked = chicaReturning && !chicaInKitchen &&
        (currentCam_ == CamId::CAM_6 || static_cast<int>(currentCam_) == chicaCamIdx);

    if (chicaStaticBlocked) {
        sf::RectangleShape darkBg(viewSz);
        darkBg.setPosition(viewPos);
        darkBg.setFillColor(sf::Color(14, 16, 18, 245));
        target.draw(darkBg);
    } else {
        // Subtle CCTV color grade: eerie cold night-vision slate when cam light OFF, stark wash when ON
        sf::RectangleShape tint(viewSz);
        tint.setPosition(viewPos);
        tint.setFillColor(isFlashlightOn() ? sf::Color(220, 236, 255, 14) : sf::Color(12, 26, 20, 32));
        target.draw(tint);
    }

    if (staticTex_.getSize().x > 0 && staticTex_.getSize().y > 0) {
        sf::Sprite noise(staticTex_);
        noise.setScale({(viewSz.x + 96.f) / static_cast<float>(staticTex_.getSize().x),
                        (viewSz.y + 96.f) / static_cast<float>(staticTex_.getSize().y)});
        noise.setPosition({viewPos.x + static_cast<float>((std::rand() % 48) - 48),
                           viewPos.y + static_cast<float>((std::rand() % 48) - 48)});
        int baseNorm = isFlashlightOn() ? 22 : 52;
        // Subtle proximity-driven static boost (strictly capped so animatronics always remain clearly visible)
        int dynBoost = static_cast<int>(dynamicInterference_ * 42.f)
                     + (dynamicGlitchTimer_ > 0.f ? static_cast<int>(dynamicInterference_ * 22.f) : 0);
        int normalAlpha = std::min(108, baseNorm + dynBoost);
        std::uint8_t baseAlpha = chicaStaticBlocked ? 215
                               : (switchStaticTimer_ > 0.f ? 190
                               : (interferenceTimer_ > 0.f ? 150
                               : static_cast<std::uint8_t>(normalAlpha)));
        noise.setColor(sf::Color(255, 255, 255, baseAlpha));
        target.draw(noise);
    }

    // Brief horizontal CCTV interference bars on camera switch, room motion, or proximity interference pulse
    if (!chicaStaticBlocked && (interferenceTimer_ > 0.f || switchStaticTimer_ > 0.f)) {
        for (int b = 0; b < 4; ++b) {
            float gy = viewPos.y + static_cast<float>((std::rand() % 680) + 20);
            float gh = static_cast<float>(6 + (std::rand() % 22));
            sf::RectangleShape bar({viewSz.x, gh});
            bar.setPosition({viewPos.x, gy});
            bar.setFillColor(sf::Color(215, 230, 222, static_cast<std::uint8_t>(40 + (std::rand() % 75))));
            target.draw(bar);
        }
    } else if (!chicaStaticBlocked && dynamicGlitchTimer_ > 0.f && dynamicInterference_ > 0.14f) {
        int barCount = (dynamicInterference_ > 0.60f) ? 3 : 2;
        for (int b = 0; b < barCount; ++b) {
            float gy = viewPos.y + static_cast<float>((std::rand() % 640) + 40);
            float gh = static_cast<float>(3 + (std::rand() % 9));
            sf::RectangleShape bar({viewSz.x, gh});
            bar.setPosition({viewPos.x, gy});
            std::uint8_t a = static_cast<std::uint8_t>(std::clamp(22.f + dynamicInterference_ * 44.f, 18.f, 68.f));
            // Subtle character tint: Bonnie/Freddy slight cold/crimson edge, never obscuring scene
            sf::Color barCol = (dynamicInterfAnimIdx_ == 0 || dynamicInterfAnimIdx_ == 1)
                             ? sf::Color(220, 195, 200, a)
                             : sf::Color(205, 225, 215, a);
            bar.setFillColor(barCol);
            target.draw(bar);
        }
        // Subtle brief exposure dip (<= 22 alpha) for authentic CCTV electromagnetic interference
        sf::RectangleShape dip(viewSz);
        dip.setPosition(viewPos);
        dip.setFillColor(sf::Color(8, 12, 10, static_cast<std::uint8_t>(dynamicInterference_ * 22.f)));
        target.draw(dip);
    }

    if (chicaStaticBlocked) {
        int dotCount = 1 + (static_cast<int>(recBlink_ * 2.2f) % 3);
        std::string dots(static_cast<size_t>(dotCount), '.');
        sf::Text sigTxt(font, "SIGNAL INTERRUPTED" + dots, 32);
        sigTxt.setFillColor(sf::Color(235, 235, 240));
        sf::FloatRect sb = sigTxt.getLocalBounds();
        sigTxt.setPosition({(1280.f - sb.size.x) * 0.5f - sb.position.x, 326.f});
        target.draw(sigTxt);

        sf::Text subTxt(font, "AUDIO RECALL ACTIVE" + dots, 16);
        subTxt.setFillColor(sf::Color(185, 190, 200));
        sf::FloatRect subB = subTxt.getLocalBounds();
        subTxt.setPosition({(1280.f - subB.size.x) * 0.5f - subB.position.x, 374.f});
        target.draw(subTxt);
    }

    sf::RectangleShape roll({viewSz.x, 24.f});
    roll.setPosition({viewPos.x, viewPos.y + std::fmod(staticScroll_, std::max(1.f, viewSz.y))});
    roll.setFillColor(sf::Color(220, 235, 225, 20));
    target.draw(roll);

    {
        const int lineCount = static_cast<int>(std::ceil(viewSz.y / 4.f)) + 1;
        sf::VertexArray scanLines(sf::PrimitiveType::Lines, static_cast<size_t>(lineCount * 2));
        const sf::Color scanCol(0, 0, 0, 38);
        for (int i = 0; i < lineCount; ++i) {
            float y = viewPos.y + static_cast<float>(i * 4);
            scanLines[static_cast<size_t>(i * 2)].position = {viewPos.x, y};
            scanLines[static_cast<size_t>(i * 2)].color = scanCol;
            scanLines[static_cast<size_t>(i * 2 + 1)].position = {viewPos.x + viewSz.x, y};
            scanLines[static_cast<size_t>(i * 2 + 1)].color = scanCol;
        }
        target.draw(scanLines);
    }

    sf::RectangleShape border({std::max(100.f, viewSz.x - 40.f), std::max(100.f, viewSz.y - 40.f)});
    border.setPosition({viewPos.x + 20.f, viewPos.y + 20.f});
    border.setFillColor(sf::Color::Transparent);
    border.setOutlineThickness(3.f);
    border.setOutlineColor(sf::Color(180, 200, 190, 155));
    target.draw(border);

    if (static_cast<int>(recBlink_ * 2.f) % 2 == 0) {
        sf::CircleShape dot(9.f);
        dot.setFillColor(sf::Color(230, 40, 45));
        dot.setPosition({44.f, 42.f});
        target.draw(dot);
    }
    sf::Text title(font, "REC   " + cur.code + " - " + cur.name, 20);
    title.setFillColor(sf::Color(230, 245, 235));
    title.setPosition({72.f, 38.f});
    target.draw(title);

    // Subtle CCTV Signal Strength indicator beside REC header
    {
        int bars = chicaStaticBlocked ? 1
                 : (interferenceTimer_ > 0.f || dynamicInterference_ > 0.72f ? 2
                 : (dynamicInterference_ > 0.34f ? 3 : 4));
        for (int b = 0; b < 4; ++b) {
            float bh = 6.f + static_cast<float>(b) * 3.5f;
            sf::RectangleShape sig({4.f, bh});
            sig.setPosition({44.f + static_cast<float>(b) * 7.f, 80.f - bh});
            bool activeBar = (b < bars);
            sig.setFillColor(activeBar ? (bars <= 2 ? sf::Color(235, 110, 85, 210) : sf::Color(165, 235, 185, 200))
                                       : sf::Color(70, 80, 75, 120));
            target.draw(sig);
        }
    }

    // Bonnie Stage Indicator (ONLY shown when viewing Bonnie's camera CAM 5)
    if (currentCam_ == CamId::CAM_5) {
        int stNum = 1;
        sf::Color borderCol(145, 160, 175);
        sf::Color textCol(215, 225, 235);
        sf::Color bgCol(14, 18, 24, 215);
        if (bonnieStage == BonnieStage::Stage2_RedEyes) {
            stNum = 2;
            borderCol = sf::Color(215, 175, 70);
            textCol = sf::Color(245, 215, 120);
            bgCol = sf::Color(26, 22, 14, 220);
        } else if (bonnieStage == BonnieStage::Stage3_ApproachingDoor) {
            stNum = 3;
            borderCol = sf::Color(235, 115, 45);
            textCol = sf::Color(255, 165, 95);
            bgCol = sf::Color(34, 18, 12, 225);
        } else if (bonnieStage == BonnieStage::Stage4_ExtremeCloseUp ||
                   bonnieStage == BonnieStage::Stage4_FlickerWarning ||
                   bonnieStage == BonnieStage::ActiveHunt) {
            stNum = 4;
            bool pulse = (static_cast<int>(recBlink_ * 6.f) % 2) == 0;
            borderCol = pulse ? sf::Color(245, 55, 55) : sf::Color(185, 30, 30);
            textCol = sf::Color(255, 95, 95);
            bgCol = sf::Color(44, 10, 12, 235);
        }

        sf::RectangleShape bInd({268.f, 44.f});
        bInd.setPosition({972.f, 36.f});
        bInd.setFillColor(bgCol);
        bInd.setOutlineThickness(2.f);
        bInd.setOutlineColor(borderCol);
        target.draw(bInd);

        sf::Text bLbl(font, "BONNIE :  STAGE " + std::to_string(stNum), 16);
        bLbl.setFillColor(textCol);
        sf::FloatRect bb = bLbl.getLocalBounds();
        bLbl.setPosition({972.f + (268.f - bb.size.x) * 0.5f, 48.f});
        target.draw(bLbl);

        // Flashing warning triangle (!) beside Bonnie's CAM 5 indicator ONLY at Stage 4
        const bool bonnieAtStage4 = (bonnieStage == BonnieStage::Stage4_ExtremeCloseUp ||
                                     bonnieStage == BonnieStage::Stage4_FlickerWarning);
        if (bonnieAtStage4 && (static_cast<int>(recBlink_ * 7.f) % 2) == 0) {
            sf::ConvexShape tri(3);
            tri.setPoint(0, {944.f, 41.f});
            tri.setPoint(1, {926.f, 74.f});
            tri.setPoint(2, {962.f, 74.f});
            tri.setFillColor(sf::Color(245, 195, 35, 240));
            tri.setOutlineThickness(2.f);
            tri.setOutlineColor(sf::Color(255, 70, 55));
            target.draw(tri);

            sf::Text excl(font, "!", 20);
            excl.setFillColor(sf::Color(20, 12, 12));
            sf::FloatRect eb = excl.getLocalBounds();
            excl.setPosition({944.f - eb.size.x * 0.5f - eb.position.x, 48.f});
            target.draw(excl);
        }
    }

    if (currentCam_ == CamId::CAM_5) {
        sf::RectangleShape sbtn(shockBtnRect_.size);
        sbtn.setPosition(shockBtnRect_.position);
        sbtn.setFillColor(sf::Color(90, 30, 30, 220));
        sbtn.setOutlineThickness(2.f);
        sbtn.setOutlineColor(sf::Color(185, 115, 115));
        target.draw(sbtn);

        const bool isTouch = Platform::isTouchControlsEnabled();
        sf::Text slbl(font, isTouch ? "SHOCK BONNIE" : "[X] SHOCK BONNIE", isTouch ? 18 : 15);
        slbl.setFillColor(sf::Color::White);
        sf::FloatRect sb = slbl.getLocalBounds();
        slbl.setPosition({shockBtnRect_.position.x + (shockBtnRect_.size.x - sb.size.x) * 0.5f - sb.position.x,
                          shockBtnRect_.position.y + (shockBtnRect_.size.y - sb.size.y) * 0.5f - sb.position.y});
        target.draw(slbl);
    }

    if (cur.hasFlashlight) {
        bool fl = isFlashlightOn();
        sf::RectangleShape fbtn(flashBtnRect_.size);
        fbtn.setPosition(flashBtnRect_.position);
        fbtn.setFillColor(fl ? sf::Color(220, 210, 115, 220) : sf::Color(26, 30, 38, 215));
        fbtn.setOutlineThickness(2.f);
        fbtn.setOutlineColor(fl ? sf::Color(255, 250, 200) : sf::Color(155, 165, 175));
        target.draw(fbtn);

        const bool isTouch = Platform::isTouchControlsEnabled();
        std::string fStr = isTouch ? (fl ? "CAM LIGHT: ON" : "CAM LIGHT: OFF")
                                   : (fl ? "[F] FLASHLIGHT: ON" : "[F] FLASHLIGHT: OFF");
        sf::Text flbl(font, fStr, isTouch ? 17 : 14);
        flbl.setFillColor(fl ? sf::Color(18, 18, 22) : sf::Color(230, 235, 240));
        sf::FloatRect fb = flbl.getLocalBounds();
        flbl.setPosition({flashBtnRect_.position.x + (flashBtnRect_.size.x - fb.size.x) * 0.5f - fb.position.x,
                          flashBtnRect_.position.y + (flashBtnRect_.size.y - fb.size.y) * 0.5f - fb.position.y});
        target.draw(flbl);
    }

    // FNAF 2-Style Music Box Winding Interface on CAM 6 (matching image_dd7f9c.png)
    if (currentCam_ == CamId::CAM_6) {
        sf::RectangleShape wPanel(windBtnRect_.size);
        wPanel.setPosition(windBtnRect_.position);
        wPanel.setFillColor(windingActive ? sf::Color(65, 95, 145, 235) : sf::Color(35, 42, 60, 225));
        wPanel.setOutlineThickness(2.5f);
        wPanel.setOutlineColor(sf::Color(235, 240, 245));
        target.draw(wPanel);

        // Circular progress gauge on the left
        float cx = windBtnRect_.position.x + 38.f;
        float cy = windBtnRect_.position.y + 38.f;
        sf::CircleShape ringBg(24.f);
        ringBg.setOrigin({24.f, 24.f});
        ringBg.setPosition({cx, cy});
        ringBg.setFillColor(sf::Color(15, 18, 24));
        ringBg.setOutlineThickness(3.f);
        ringBg.setOutlineColor(sf::Color(180, 190, 205));
        target.draw(ringBg);

        float frac = std::clamp(musicBoxLevel / 100.f, 0.f, 1.f);
        int segs = static_cast<int>(std::round(frac * 24.f));
        if (segs > 0) {
            sf::VertexArray fan(sf::PrimitiveType::TriangleFan, static_cast<size_t>(segs + 2));
            sf::Color fillCol = (musicBoxLevel < 25.f) ? sf::Color(235, 55, 55) : sf::Color(245, 245, 245);
            fan[0].position = {cx, cy};
            fan[0].color = fillCol;
            for (int i = 0; i <= segs; ++i) {
                float a = -kPi * 0.5f + (static_cast<float>(i) / 24.f) * (2.f * kPi);
                fan[static_cast<size_t>(i + 1)].position = {cx + std::cos(a) * 20.f, cy + std::sin(a) * 20.f};
                fan[static_cast<size_t>(i + 1)].color = fillCol;
            }
            target.draw(fan);
        }

        sf::Text wTitle(font, "Wind Up\nMusic Box", 17);
        wTitle.setFillColor(sf::Color::White);
        wTitle.setPosition({windBtnRect_.position.x + 76.f, windBtnRect_.position.y + 10.f});
        target.draw(wTitle);

        sf::Text wSub(font, Platform::isTouchControlsEnabled() ? "TAP & HOLD TO WIND" : "click & hold  [or hold R]", 13);
        wSub.setFillColor(windingActive ? sf::Color(160, 255, 175) : sf::Color(215, 225, 235));
        wSub.setPosition({windBtnRect_.position.x + 76.f, windBtnRect_.position.y + 58.f});
        target.draw(wSub);

        // Linear Progress Bar below
        sf::RectangleShape barBg({windBtnRect_.size.x, 12.f});
        barBg.setPosition({windBtnRect_.position.x, windBtnRect_.position.y + windBtnRect_.size.y + 6.f});
        barBg.setFillColor(sf::Color(18, 20, 26, 225));
        barBg.setOutlineThickness(1.5f);
        barBg.setOutlineColor(sf::Color(180, 190, 205));
        target.draw(barBg);

        sf::RectangleShape barFill({(windBtnRect_.size.x - 4.f) * frac, 8.f});
        barFill.setPosition({windBtnRect_.position.x + 2.f, windBtnRect_.position.y + windBtnRect_.size.y + 8.f});
        barFill.setFillColor(musicBoxLevel < 25.f ? sf::Color(235, 55, 55) : sf::Color(115, 220, 130));
        target.draw(barFill);

        // Dedicated REVERSE MUSIC BOX button (Recalls Chica back to Kitchen)
        sf::RectangleShape rBtn(reverseBtnRect_.size);
        rBtn.setPosition(reverseBtnRect_.position);
        if (reverseBoxActive) {
            rBtn.setFillColor(sf::Color(110, 42, 135, 235));
            rBtn.setOutlineColor(sf::Color(235, 165, 255));
        } else if (chicaInKitchen) {
            rBtn.setFillColor(sf::Color(28, 30, 38, 200));
            rBtn.setOutlineColor(sf::Color(105, 110, 125));
        } else {
            rBtn.setFillColor(sf::Color(68, 28, 86, 225));
            rBtn.setOutlineColor(sf::Color(210, 135, 235));
        }
        rBtn.setOutlineThickness(2.f);
        target.draw(rBtn);

        std::string rTitleStr = reverseBoxActive ? "RECALLING CHICA..."
                              : (Platform::isTouchControlsEnabled() ? "REVERSE MUSIC BOX" : "[V] REVERSE MUSIC BOX");
        std::string rSubStr = reverseBoxActive ? "Reversed audio active - returning to Kitchen"
                            : (chicaInKitchen ? "Chica is inside the Kitchen" : "Recall Chica back to Kitchen");
        sf::Text rTitle(font, rTitleStr, 15);
        rTitle.setFillColor(chicaInKitchen && !reverseBoxActive ? sf::Color(150, 155, 165) : sf::Color::White);
        rTitle.setPosition({reverseBtnRect_.position.x + 14.f, reverseBtnRect_.position.y + 7.f});
        target.draw(rTitle);

        sf::Text rSub(font, rSubStr, 11);
        rSub.setFillColor(reverseBoxActive ? sf::Color(235, 195, 255) : sf::Color(190, 195, 210));
        rSub.setPosition({reverseBtnRect_.position.x + 14.f, reverseBtnRect_.position.y + 31.f});
        target.draw(rSub);
    }

    // Compact Camera Map + Live Office Door Status Indicators (Left / Right)
    sf::RectangleShape mapBg({335.f, 240.f});
    mapBg.setPosition({915.f, 402.f});
    mapBg.setFillColor(sf::Color(10, 12, 16, 198));
    mapBg.setOutlineThickness(1.5f);
    mapBg.setOutlineColor(sf::Color(120, 135, 145));
    target.draw(mapBg);

    // Office box + Left/Right Blast Door status LEDs at bottom-center of mini-map
    {
        sf::RectangleShape offBox({62.f, 34.f});
        offBox.setPosition({1040.f, 600.f});
        offBox.setFillColor(sf::Color(18, 22, 28, 230));
        offBox.setOutlineThickness(1.5f);
        offBox.setOutlineColor(sf::Color(115, 130, 145));
        target.draw(offBox);

        sf::Text offLbl(font, "YOU", 10);
        offLbl.setFillColor(sf::Color(200, 212, 222));
        sf::FloatRect ob = offLbl.getLocalBounds();
        offLbl.setPosition({1040.f + (62.f - ob.size.x) * 0.5f - ob.position.x,
                            600.f + (34.f - ob.size.y) * 0.5f - ob.position.y});
        target.draw(offLbl);

        // Left Door strip (Crimson = LOCKED, Dim Emerald = OPEN)
        sf::RectangleShape lDoor({7.f, 34.f});
        lDoor.setPosition({1031.f, 600.f});
        lDoor.setFillColor(leftDoorClosed ? sf::Color(235, 42, 48, 245) : sf::Color(52, 168, 95, 165));
        target.draw(lDoor);

        // Right Door strip (Crimson = LOCKED, Dim Emerald = OPEN)
        sf::RectangleShape rDoor({7.f, 34.f});
        rDoor.setPosition({1104.f, 600.f});
        rDoor.setFillColor(rightDoorClosed ? sf::Color(235, 42, 48, 245) : sf::Color(52, 168, 95, 165));
        target.draw(rDoor);

        sf::Text lTag(font, leftDoorClosed ? "L:LOCK" : "L:OPEN", 9);
        lTag.setFillColor(leftDoorClosed ? sf::Color(255, 95, 95) : sf::Color(135, 205, 155));
        lTag.setPosition({984.f, 612.f});
        target.draw(lTag);

        sf::Text rTag(font, rightDoorClosed ? "R:LOCK" : "R:OPEN", 9);
        rTag.setFillColor(rightDoorClosed ? sf::Color(255, 95, 95) : sf::Color(135, 205, 155));
        rTag.setPosition({1116.f, 612.f});
        target.draw(rTag);
    }

    for (size_t i = 0; i < nodes_.size(); ++i) {
        bool sel = (static_cast<CamId>(i) == currentCam_);
        const auto& r = nodes_[i].mapBtn;
        sf::RectangleShape btn(r.size);
        btn.setPosition(r.position);
        btn.setFillColor(sel ? sf::Color(85, 165, 55) : sf::Color(34, 38, 44));
        btn.setOutlineThickness(1.5f);
        btn.setOutlineColor(sel ? sf::Color(210, 255, 195) : sf::Color(150, 160, 170));
        target.draw(btn);

        sf::Text lbl(font, nodes_[i].code, 10);
        lbl.setFillColor(sf::Color::White);
        sf::FloatRect lb = lbl.getLocalBounds();
        lbl.setPosition({r.position.x + (r.size.x - lb.size.x) * 0.5f - lb.position.x,
                         r.position.y + (r.size.y - lb.size.y) * 0.5f - lb.position.y});
        target.draw(lbl);
    }

    if (flashPulse_ > 0.f) {
        sf::RectangleShape pulse(viewSz);
        pulse.setPosition(viewPos);
        pulse.setFillColor(sf::Color(255, 255, 235, static_cast<std::uint8_t>((flashPulse_ / 0.18f) * 38.f)));
        target.draw(pulse);
    }

    // Electric-blue high-voltage arc flash when shocking Bonnie on CAM 5
    if (shockFlashTimer_ > 0.f) {
        float s = std::clamp(shockFlashTimer_ / 0.22f, 0.f, 1.f);
        sf::RectangleShape arcBg(viewSz);
        arcBg.setPosition(viewPos);
        arcBg.setFillColor(sf::Color(115, 225, 255, static_cast<std::uint8_t>(s * 175.f)));
        target.draw(arcBg);

        for (int b = 0; b < 5; ++b) {
            sf::VertexArray bolt(sf::PrimitiveType::LineStrip, 10);
            float bx = viewPos.x + viewSz.x * (0.16f + static_cast<float>(b) * 0.17f) + static_cast<float>((std::rand() % 60) - 30);
            for (int k = 0; k < 10; ++k) {
                float by = viewPos.y + (static_cast<float>(k) / 9.f) * viewSz.y;
                float jx = static_cast<float>((std::rand() % 72) - 36);
                bolt[static_cast<size_t>(k)].position = {bx + jx, by};
                bolt[static_cast<size_t>(k)].color = sf::Color(225, 250, 255, static_cast<std::uint8_t>(s * 245.f));
            }
            target.draw(bolt);
        }
    }
}

} // namespace fnn
