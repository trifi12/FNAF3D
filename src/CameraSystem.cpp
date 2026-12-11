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
        staticTex_.setSmooth(true);
    }

#ifdef FNN_MOBILE
    nodes_[static_cast<size_t>(CamId::CAM_1A)] = makeCam("CAM 1A", "SHOW STAGE",       {16.0f, 3.65f, 6.6f},  {16.0f, 1.3f, 2.0f},  {{950.f,  294.f}, {86.f, 44.f}}, true);
    nodes_[static_cast<size_t>(CamId::CAM_1B)] = makeCam("CAM 1B", "DINING AREA",      {6.8f,  3.75f, 4.4f},  {16.5f, 1.0f, 10.5f}, {{950.f,  352.f}, {86.f, 44.f}}, true);
    nodes_[static_cast<size_t>(CamId::CAM_1C)] = makeCam("CAM 1C", "PIRATE COVE",      {7.4f,  3.35f, 12.9f}, {3.6f,  1.4f, 12.9f}, {{854.f,  410.f}, {86.f, 44.f}}, true);
    nodes_[static_cast<size_t>(CamId::CAM_2A)] = makeCam("CAM 2A", "WEST HALL",        {10.3f, 3.55f, 17.4f}, {10.3f, 1.1f, 25.0f}, {{896.f,  526.f}, {86.f, 44.f}}, true);
    nodes_[static_cast<size_t>(CamId::CAM_2B)] = makeCam("CAM 2B", "WEST HALL CORNER", {10.3f, 3.45f, 31.8f}, {10.3f, 1.2f, 24.5f}, {{896.f,  584.f}, {86.f, 44.f}}, false);
    nodes_[static_cast<size_t>(CamId::CAM_3)]  = makeCam("CAM 3",  "SUPPLY CLOSET",    {7.8f,  3.45f, 25.2f}, {5.4f,  1.0f, 28.0f}, {{758.f,  526.f}, {86.f, 44.f}}, false);
    nodes_[static_cast<size_t>(CamId::CAM_4A)] = makeCam("CAM 4A", "EAST HALL",        {19.7f, 3.55f, 17.4f}, {19.7f, 1.1f, 25.0f}, {{1014.f, 526.f}, {86.f, 44.f}}, true);
    nodes_[static_cast<size_t>(CamId::CAM_4B)] = makeCam("CAM 4B", "EAST HALL CORNER", {19.7f, 3.45f, 31.8f}, {19.7f, 1.2f, 24.5f}, {{1014.f, 584.f}, {86.f, 44.f}}, false);
    nodes_[static_cast<size_t>(CamId::CAM_5)]  = makeCam("CAM 5",  "BACKSTAGE",        {5.2f,  3.25f, 6.8f},  {2.9f,  1.5f, 5.8f},  {{758.f,  352.f}, {86.f, 44.f}}, true);
    nodes_[static_cast<size_t>(CamId::CAM_6)]  = makeCam("CAM 6",  "KITCHEN",          {28.8f, 3.60f, 17.5f}, {24.8f, 1.2f, 21.0f}, {{1146.f, 410.f}, {86.f, 44.f}}, true);
    nodes_[static_cast<size_t>(CamId::CAM_7)]  = makeCam("CAM 7",  "RESTROOMS",        {27.2f, 3.65f, 16.5f}, {32.5f, 1.1f, 11.8f}, {{1146.f, 352.f}, {86.f, 44.f}}, true);
    nodes_[static_cast<size_t>(CamId::CAM_8)]  = makeCam("CAM 8",  "ARCADE ROOM",      {27.2f, 3.65f, 7.8f},  {32.5f, 1.2f, 2.5f},  {{1146.f, 294.f}, {86.f, 44.f}}, true);
    nodes_[static_cast<size_t>(CamId::CAM_9)]  = makeCam("CAM 9",  "PLAYROOM",         {5.5f,  3.65f, 24.0f}, {2.4f,  1.0f, 19.5f}, {{758.f,  468.f}, {86.f, 44.f}}, true);
    nodes_[static_cast<size_t>(CamId::CAM_10)] = makeCam("CAM 10", "WAREHOUSE",        {30.5f, 3.65f, 26.8f}, {36.0f, 1.2f, 21.0f}, {{1146.f, 468.f}, {86.f, 44.f}}, true);
    nodes_[static_cast<size_t>(CamId::CAM_11)] = makeCam("CAM 11", "PARTY & MAINT.",   {22.2f, 3.65f, 31.8f}, {26.2f, 1.1f, 27.5f}, {{1146.f, 584.f}, {86.f, 44.f}}, true);
#else
    nodes_[static_cast<size_t>(CamId::CAM_1A)] = makeCam("CAM 1A", "SHOW STAGE",       {16.0f, 3.65f, 6.6f},  {16.0f, 1.3f, 2.0f},  {{1035.f, 412.f}, {54.f, 24.f}}, true);
    nodes_[static_cast<size_t>(CamId::CAM_1B)] = makeCam("CAM 1B", "DINING AREA",      {6.8f,  3.75f, 4.4f},  {16.5f, 1.0f, 10.5f}, {{1020.f, 442.f}, {54.f, 24.f}}, true);
    nodes_[static_cast<size_t>(CamId::CAM_1C)] = makeCam("CAM 1C", "PIRATE COVE",      {7.4f,  3.35f, 12.9f}, {3.6f,  1.4f, 12.9f}, {{962.f,  474.f}, {54.f, 24.f}}, true);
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
#endif
}

void CameraSystem::reset() {
    open_ = false;
    flashlightOn_ = false;
    blackoutTimer_ = 0.f;
    currentCam_ = CamId::CAM_1A;
    switchStaticTimer_ = 0.f;
    staticScroll_ = 0.f;
    recBlink_ = 0.f;
    flashPulse_ = 0.f;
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
    blackoutTimer_ = durationSec;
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
    return isOpen() && currentCam_ == CamId::CAM_6 && windBtnRect_.contains(uiPos);
}

bool CameraSystem::isReverseButtonHit(const sf::Vector2f& uiPos) const {
    return isOpen() && currentCam_ == CamId::CAM_6 && reverseBtnRect_.contains(uiPos);
}

bool CameraSystem::handleClick(const sf::Vector2f& uiPos, bool& shockTriggered, bool& reverseBoxTriggered) {
    shockTriggered = false;
    reverseBoxTriggered = false;
    if (!isOpen()) return false;

    if (currentCam_ == CamId::CAM_5 && shockBtnRect_.contains(uiPos)) {
        shockTriggered = true;
        return true;
    }
    if (currentCam_ == CamId::CAM_6 && reverseBtnRect_.contains(uiPos)) {
        reverseBoxTriggered = true;
        return true;
    }
    if (getCurrentNode().hasFlashlight && flashBtnRect_.contains(uiPos)) {
        toggleFlashlight();
        return true;
    }
    for (size_t i = 0; i < nodes_.size(); ++i) {
        if (nodes_[i].mapBtn.contains(uiPos)) {
            selectCamera(static_cast<CamId>(i));
            return true;
        }
    }
    return false;
}

void CameraSystem::update(float dt) {
    recBlink_ += dt;
    if (blackoutTimer_ > 0.f) {
        blackoutTimer_ = std::max(0.f, blackoutTimer_ - dt);
        open_ = false;
        flashlightOn_ = false;
        return;
    }
    if (!open_) return;
    switchStaticTimer_ = std::max(0.f, switchStaticTimer_ - dt);
    flashPulse_ = std::max(0.f, flashPulse_ - dt);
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
                                 BonnieStage bonnieStage) const {
    if (!isOpen()) return;

    const auto& cur = getCurrentNode();
    const bool chicaStaticBlocked = chicaReturning && !chicaInKitchen &&
        (currentCam_ == CamId::CAM_6 || static_cast<int>(currentCam_) == chicaCamIdx);

    if (chicaStaticBlocked) {
        sf::RectangleShape darkBg({1280.f, 720.f});
        darkBg.setFillColor(sf::Color(14, 16, 18, 245));
        target.draw(darkBg);
    }

    if (staticTex_.getSize().x > 0 && staticTex_.getSize().y > 0) {
        sf::Sprite noise(staticTex_);
        noise.setScale({2.1f, 2.1f});
        noise.setPosition({static_cast<float>((std::rand() % 48) - 24), static_cast<float>((std::rand() % 48) - 24)});
        std::uint8_t noiseAlpha = chicaStaticBlocked ? 215 : (switchStaticTimer_ > 0.f ? 190 : (isFlashlightOn() ? 22 : 52));
        noise.setColor(sf::Color(255, 255, 255, noiseAlpha));
        target.draw(noise);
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

    sf::RectangleShape roll({1280.f, 24.f});
    roll.setPosition({0.f, staticScroll_});
    roll.setFillColor(sf::Color(220, 235, 225, 20));
    target.draw(roll);

    {
        sf::VertexArray scanLines(sf::PrimitiveType::Lines, 360);
        const sf::Color scanCol(0, 0, 0, 38);
        for (int i = 0; i < 180; ++i) {
            float y = static_cast<float>(i * 4);
            scanLines[static_cast<size_t>(i * 2)].position = {0.f, y};
            scanLines[static_cast<size_t>(i * 2)].color = scanCol;
            scanLines[static_cast<size_t>(i * 2 + 1)].position = {1280.f, y};
            scanLines[static_cast<size_t>(i * 2 + 1)].color = scanCol;
        }
        target.draw(scanLines);
    }

    sf::RectangleShape border({1240.f, 680.f});
    border.setPosition({20.f, 20.f});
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

        #ifdef FNN_MOBILE
        sf::Text slbl(font, "SHOCK BONNIE", 22);
        sf::FloatRect slb = slbl.getLocalBounds();
        slbl.setFillColor(sf::Color::White);
        slbl.setPosition({shockBtnRect_.position.x + (shockBtnRect_.size.x - slb.size.x) * 0.5f - slb.position.x,
                          shockBtnRect_.position.y + (shockBtnRect_.size.y - slb.size.y) * 0.5f - slb.position.y});
#else
        sf::Text slbl(font, "[X] SHOCK BONNIE", 15);
        slbl.setFillColor(sf::Color::White);
        slbl.setPosition({shockBtnRect_.position.x + 28.f, shockBtnRect_.position.y + 9.f});
#endif
        target.draw(slbl);
    }

#ifndef FNN_MOBILE
    if (cur.hasFlashlight) {
        bool fl = isFlashlightOn();
        sf::RectangleShape fbtn(flashBtnRect_.size);
        fbtn.setPosition(flashBtnRect_.position);
        fbtn.setFillColor(fl ? sf::Color(220, 210, 115, 220) : sf::Color(26, 30, 38, 215));
        fbtn.setOutlineThickness(2.f);
        fbtn.setOutlineColor(fl ? sf::Color(255, 250, 200) : sf::Color(155, 165, 175));
        target.draw(fbtn);

        sf::Text flbl(font, fl ? "[F] FLASHLIGHT: ON" : "[F] FLASHLIGHT: OFF", 14);
        flbl.setFillColor(fl ? sf::Color(18, 18, 22) : sf::Color(230, 235, 240));
        flbl.setPosition({flashBtnRect_.position.x + 14.f, flashBtnRect_.position.y + 9.f});
        target.draw(flbl);
    }
#endif

    // FNAF 2-Style Music Box Winding Interface on CAM 6 (matching image_dd7f9c.png)
    if (currentCam_ == CamId::CAM_6) {
        sf::RectangleShape wPanel(windBtnRect_.size);
        wPanel.setPosition(windBtnRect_.position);
        wPanel.setFillColor(windingActive ? sf::Color(65, 95, 145, 235) : sf::Color(35, 42, 60, 225));
        wPanel.setOutlineThickness(2.5f);
        wPanel.setOutlineColor(sf::Color(235, 240, 245));
        target.draw(wPanel);

        // Circular progress gauge on the left
#ifdef FNN_MOBILE
        float cx = windBtnRect_.position.x + 52.f;
        float cy = windBtnRect_.position.y + windBtnRect_.size.y * 0.5f;
        float rOuter = 34.f;
        float rInner = 28.f;
#else
        float cx = windBtnRect_.position.x + 38.f;
        float cy = windBtnRect_.position.y + 38.f;
        float rOuter = 24.f;
        float rInner = 20.f;
#endif
        sf::CircleShape ringBg(rOuter);
        ringBg.setOrigin({rOuter, rOuter});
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
                fan[static_cast<size_t>(i + 1)].position = {cx + std::cos(a) * rInner, cy + std::sin(a) * rInner};
                fan[static_cast<size_t>(i + 1)].color = fillCol;
            }
            target.draw(fan);
        }

#ifdef FNN_MOBILE
        sf::Text wTitle(font, "Wind Up\nMusic Box", 22);
        wTitle.setFillColor(sf::Color::White);
        wTitle.setPosition({windBtnRect_.position.x + 104.f, windBtnRect_.position.y + 14.f});
        target.draw(wTitle);
        sf::Text wSub(font, "TAP & HOLD TO WIND", 14);
        wSub.setFillColor(windingActive ? sf::Color(160, 255, 175) : sf::Color(215, 225, 235));
        wSub.setPosition({windBtnRect_.position.x + 104.f, windBtnRect_.position.y + 82.f});
        target.draw(wSub);
#else
        sf::Text wTitle(font, "Wind Up\nMusic Box", 17);
        wTitle.setFillColor(sf::Color::White);
        wTitle.setPosition({windBtnRect_.position.x + 76.f, windBtnRect_.position.y + 10.f});
        target.draw(wTitle);
        sf::Text wSub(font, "click & hold  [or hold R]", 12);
        wSub.setFillColor(windingActive ? sf::Color(160, 255, 175) : sf::Color(215, 225, 235));
        wSub.setPosition({windBtnRect_.position.x + 76.f, windBtnRect_.position.y + 58.f});
        target.draw(wSub);
#endif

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

        #ifdef FNN_MOBILE
        std::string rTitleStr = reverseBoxActive ? "RECALLING CHICA..." : "REVERSE MUSIC BOX";
#else
        std::string rTitleStr = reverseBoxActive ? "RECALLING CHICA..." : "[V] REVERSE MUSIC BOX";
#endif
        std::string rSubStr = reverseBoxActive ? "Reversed audio active - returning to Kitchen"
                            : (chicaInKitchen ? "Chica is inside the Kitchen" : "Recall Chica back to Kitchen");
#ifdef FNN_MOBILE
        sf::Text rTitle(font, rTitleStr, 20);
        rTitle.setFillColor(chicaInKitchen && !reverseBoxActive ? sf::Color(150, 155, 165) : sf::Color::White);
        rTitle.setPosition({reverseBtnRect_.position.x + 18.f, reverseBtnRect_.position.y + 12.f});
        target.draw(rTitle);

        sf::Text rSub(font, rSubStr, 14);
        rSub.setFillColor(reverseBoxActive ? sf::Color(235, 195, 255) : sf::Color(190, 195, 210));
        rSub.setPosition({reverseBtnRect_.position.x + 18.f, reverseBtnRect_.position.y + 46.f});
        target.draw(rSub);
#else
        sf::Text rTitle(font, rTitleStr, 15);
        rTitle.setFillColor(chicaInKitchen && !reverseBoxActive ? sf::Color(150, 155, 165) : sf::Color::White);
        rTitle.setPosition({reverseBtnRect_.position.x + 14.f, reverseBtnRect_.position.y + 7.f});
        target.draw(rTitle);

        sf::Text rSub(font, rSubStr, 11);
        rSub.setFillColor(reverseBoxActive ? sf::Color(235, 195, 255) : sf::Color(190, 195, 210));
        rSub.setPosition({reverseBtnRect_.position.x + 14.f, reverseBtnRect_.position.y + 31.f});
        target.draw(rSub);
#endif
    }

    // Camera Map
#ifdef FNN_MOBILE
    sf::RectangleShape mapBg({506.f, 368.f});
    mapBg.setPosition({742.f, 278.f});
#else
    sf::RectangleShape mapBg({335.f, 240.f});
    mapBg.setPosition({915.f, 402.f});
#endif
    mapBg.setFillColor(sf::Color(10, 12, 16, 198));
    mapBg.setOutlineThickness(1.5f);
    mapBg.setOutlineColor(sf::Color(120, 135, 145));
    target.draw(mapBg);

    for (size_t i = 0; i < nodes_.size(); ++i) {
        bool sel = (static_cast<CamId>(i) == currentCam_);
        const auto& r = nodes_[i].mapBtn;
        sf::RectangleShape btn(r.size);
        btn.setPosition(r.position);
        btn.setFillColor(sel ? sf::Color(85, 165, 55) : sf::Color(34, 38, 44));
        btn.setOutlineThickness(1.5f);
        btn.setOutlineColor(sel ? sf::Color(210, 255, 195) : sf::Color(150, 160, 170));
        target.draw(btn);

#ifdef FNN_MOBILE
        sf::Text lbl(font, nodes_[i].code, 14);
        lbl.setFillColor(sf::Color::White);
        sf::FloatRect lb = lbl.getLocalBounds();
        lbl.setPosition({r.position.x + (r.size.x - lb.size.x) * 0.5f - lb.position.x,
                         r.position.y + (r.size.y - lb.size.y) * 0.5f - lb.position.y});
#else
        sf::Text lbl(font, nodes_[i].code, 10);
        lbl.setFillColor(sf::Color::White);
        sf::FloatRect lb = lbl.getLocalBounds();
        lbl.setPosition({r.position.x + (r.size.x - lb.size.x) * 0.5f, r.position.y + 5.f});
#endif
        target.draw(lbl);
    }

    if (flashPulse_ > 0.f) {
        sf::RectangleShape pulse({1280.f, 720.f});
        pulse.setFillColor(sf::Color(255, 255, 235, static_cast<std::uint8_t>((flashPulse_ / 0.18f) * 38.f)));
        target.draw(pulse);
    }
}

} // namespace fnn
