#include "CameraSystem.h"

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
    // Match Game::render3DWorld: yaw=0 looks along -Z, +pitch looks UP, -pitch looks DOWN
    float yawDeg = std::atan2(dx, -dz) * (180.f / kPi);
    float pitchDeg = std::atan2(dy, horiz) * (180.f / kPi);
    return {code, name, pos, yawDeg, pitchDeg, btn, hasLight};
}

void CameraSystem::init(const std::string& textureDir) {
    if (staticTex_.loadFromFile(textureDir + "/static_noise.png")) {
        staticTex_.setRepeated(true);
    }
    warningLoaded_ = warningTex_.loadFromFile(textureDir + "/warning_icon.png");

    // Compact bottom-right map: x=915..1250 (335px), y=405..650 (245px)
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

bool CameraSystem::handleClick(const sf::Vector2f& uiPos, int bonnieStage, bool& shockTriggered) {
    shockTriggered = false;
    if (!isOpen()) return false;

    if (currentCam_ == CamId::CAM_5 && shockBtnRect_.contains(uiPos)) {
        shockTriggered = true;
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
    (void)bonnieStage;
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

void CameraSystem::renderOverlay(sf::RenderTarget& target, const sf::Font& font, float bonnieStage) const {
    if (!isOpen()) return;

    const auto& cur = getCurrentNode();

    sf::Sprite noise(staticTex_);
    noise.setScale({2.1f, 2.1f});
    noise.setPosition({static_cast<float>((std::rand() % 48) - 24), static_cast<float>((std::rand() % 48) - 24)});
    std::uint8_t noiseAlpha = switchStaticTimer_ > 0.f ? 190 : (isFlashlightOn() ? 22 : 52);
    noise.setColor(sf::Color(255, 255, 255, noiseAlpha));
    target.draw(noise);

    sf::RectangleShape roll({1280.f, 24.f});
    roll.setPosition({0.f, staticScroll_});
    roll.setFillColor(sf::Color(220, 235, 225, 20));
    target.draw(roll);

    for (int y = 0; y < 720; y += 4) {
        sf::RectangleShape scan({1280.f, 1.f});
        scan.setPosition({0.f, static_cast<float>(y)});
        scan.setFillColor(sf::Color(0, 0, 0, 38));
        target.draw(scan);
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

    int rawStg = static_cast<int>(bonnieStage);
    int stg = (rawStg == 5) ? 4 : std::min(4, rawStg);
    if (currentCam_ == CamId::CAM_5) {
        sf::Text bWarn(font, "BACKSTAGE ANOMALY: STAGE " + std::to_string(std::min(4, stg)) + " / 4", 15);
        bWarn.setFillColor(stg >= 3 ? sf::Color(255, 85, 85) : sf::Color(235, 200, 110));
        bWarn.setPosition({44.f, 74.f});
        target.draw(bWarn);

        // Shock button is visible on CAM 5 (succeeds ONLY at Stage 4; fails & triggers jumpscare at Stage 1-3!)
        sf::RectangleShape sbtn(shockBtnRect_.size);
        sbtn.setPosition(shockBtnRect_.position);
        sbtn.setFillColor(stg == 4 ? sf::Color(185, 35, 35, 230) : sf::Color(65, 35, 35, 200));
        sbtn.setOutlineThickness(2.f);
        sbtn.setOutlineColor(stg == 4 ? sf::Color(255, 210, 110) : sf::Color(135, 85, 85));
        target.draw(sbtn);

        sf::Text slbl(font, "[X] SHOCK BONNIE", 15);
        slbl.setFillColor(sf::Color::White);
        slbl.setPosition({shockBtnRect_.position.x + 28.f, shockBtnRect_.position.y + 9.f});
        target.draw(slbl);
    }

    // Silent blinking triangular warning icon when Bonnie reaches Stage 4 (non-obstructing, above map)
    if (stg == 4 && warningLoaded_ && (static_cast<int>(recBlink_ * 3.5f) % 2 == 0)) {
        sf::Sprite wSpr(warningTex_);
        wSpr.setScale({0.42f, 0.42f});
        wSpr.setPosition({1190.f, 342.f});
        target.draw(wSpr);
    }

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

    // Compact Camera Map (335x240) so active camera feed stays large & clear
    sf::RectangleShape mapBg({335.f, 240.f});
    mapBg.setPosition({915.f, 402.f});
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

        sf::Text lbl(font, nodes_[i].code, 10);
        lbl.setFillColor(sf::Color::White);
        lbl.setPosition({r.position.x + 5.f, r.position.y + 5.f});
        target.draw(lbl);
    }

    sf::RectangleShape youBox({38.f, 20.f});
    youBox.setPosition({1052.f, 606.f});
    youBox.setFillColor(sf::Color(45, 75, 125));
    youBox.setOutlineThickness(1.f);
    youBox.setOutlineColor(sf::Color::White);
    target.draw(youBox);
    sf::Text youTxt(font, "YOU", 10);
    youTxt.setFillColor(sf::Color::White);
    youTxt.setPosition({1060.f, 610.f});
    target.draw(youTxt);
}

} // namespace fnn
