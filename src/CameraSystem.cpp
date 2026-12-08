#include "CameraSystem.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>

namespace fnn {

void CameraSystem::init(const std::string& textureDir) {
    if (staticTex_.loadFromFile(textureDir + "/static_noise.png")) {
        staticTex_.setRepeated(true);
    }

    // Exact 3D Camera coordinates matching WorldMap room positions + FNAF 2-style selective camera flashlight
    nodes_[static_cast<size_t>(CamId::CAM_1A)] = {"CAM 1A", "SHOW STAGE",       {13.0f, 2.75f, 5.2f},   0.f,  10.f, {{935.f, 320.f}, {64.f, 32.f}}, true};
    nodes_[static_cast<size_t>(CamId::CAM_1B)] = {"CAM 1B", "DINING AREA",      {5.4f,  2.85f, 3.6f},  135.f, 16.f, {{915.f, 370.f}, {64.f, 32.f}}, true};
    nodes_[static_cast<size_t>(CamId::CAM_1C)] = {"CAM 1C", "PIRATE COVE",      {4.4f,  2.55f, 10.2f}, 270.f,  8.f, {{875.f, 440.f}, {64.f, 32.f}}, true};
    nodes_[static_cast<size_t>(CamId::CAM_2A)] = {"CAM 2A", "WEST HALL",        {8.5f,  2.75f, 13.5f}, 180.f, 12.f, {{935.f, 530.f}, {64.f, 32.f}}, true};
    nodes_[static_cast<size_t>(CamId::CAM_2B)] = {"CAM 2B", "WEST HALL CORNER", {8.5f,  2.65f, 22.1f},   0.f, 10.f, {{935.f, 575.f}, {64.f, 32.f}}, false};
    nodes_[static_cast<size_t>(CamId::CAM_3)]  = {"CAM 3",  "SUPPLY CLOSET",    {6.5f,  2.65f, 15.6f}, 235.f, 15.f, {{855.f, 520.f}, {64.f, 32.f}}, false};
    nodes_[static_cast<size_t>(CamId::CAM_4A)] = {"CAM 4A", "EAST HALL",        {15.1f, 2.75f, 13.5f}, 180.f, 12.f, {{1055.f, 530.f}, {64.f, 32.f}}, true};
    nodes_[static_cast<size_t>(CamId::CAM_4B)] = {"CAM 4B", "EAST HALL CORNER", {15.1f, 2.65f, 22.1f},   0.f, 10.f, {{1055.f, 575.f}, {64.f, 32.f}}, false};
    nodes_[static_cast<size_t>(CamId::CAM_5)]  = {"CAM 5",  "BACKSTAGE",        {4.25f, 2.35f, 5.15f}, 258.f,  6.f, {{815.f, 385.f}, {64.f, 32.f}}, true};
    nodes_[static_cast<size_t>(CamId::CAM_6)]  = {"CAM 6",  "KITCHEN [AUDIO]",  {19.3f, 2.70f, 13.2f}, 180.f, 14.f, {{1145.f, 505.f}, {64.f, 32.f}}, false};
    nodes_[static_cast<size_t>(CamId::CAM_7)]  = {"CAM 7",  "RESTROOMS",        {22.4f, 2.75f, 4.0f},  180.f, 14.f, {{1145.f, 385.f}, {64.f, 32.f}}, true};
}

void CameraSystem::reset() {
    open_ = false;
    flashlightOn_ = false;
    currentCam_ = CamId::CAM_1A;
    switchStaticTimer_ = 0.f;
    staticScroll_ = 0.f;
    recBlink_ = 0.f;
    flashPulse_ = 0.f;
}

void CameraSystem::toggle() {
    open_ = !open_;
    flashlightOn_ = false;
    switchStaticTimer_ = 0.28f;
}

void CameraSystem::close() {
    open_ = false;
    flashlightOn_ = false;
}

void CameraSystem::selectCamera(CamId cam) {
    if (cam == currentCam_) return;
    currentCam_ = cam;
    flashlightOn_ = false; // Immediate turn off on switch
    switchStaticTimer_ = 0.28f;
}

void CameraSystem::toggleFlashlight() {
    if (!open_) return;
    if (!getCurrentNode().hasFlashlight) {
        flashlightOn_ = false;
        return;
    }
    flashlightOn_ = !flashlightOn_;
    flashPulse_ = 0.18f;
}

void CameraSystem::setFlashlight(bool on) {
    flashlightOn_ = (open_ && getCurrentNode().hasFlashlight && on);
}

bool CameraSystem::isFlashlightOn() const {
    return open_ && flashlightOn_ && getCurrentNode().hasFlashlight;
}

bool CameraSystem::handleClick(const sf::Vector2f& uiPos) {
    if (!open_) return false;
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
    if (!open_) return;
    switchStaticTimer_ = std::max(0.f, switchStaticTimer_ - dt);
    flashPulse_ = std::max(0.f, flashPulse_ - dt);
    staticScroll_ += dt * 260.f;
    if (staticScroll_ > 720.f) staticScroll_ -= 720.f;
    recBlink_ += dt;
}

void CameraSystem::renderOverlay(sf::RenderTarget& target, const sf::Font& font, float bonnieStage) const {
    if (!open_) return;

    const auto& cur = getCurrentNode();

    // Kitchen CAM 6 is Audio Only as in FNAF 1
    if (currentCam_ == CamId::CAM_6) {
        sf::RectangleShape blk({1280.f, 720.f});
        blk.setFillColor(sf::Color(8, 10, 12, 245));
        target.draw(blk);
        sf::Text msg(font, "- CAMERA DISABLED / AUDIO ONLY -", 24);
        msg.setFillColor(sf::Color(210, 215, 220));
        sf::FloatRect mb = msg.getLocalBounds();
        msg.setPosition({(1280.f - mb.size.x) * 0.5f, 320.f});
        target.draw(msg);
    } else if (isFlashlightOn()) {
        // Subtle cool-white camera light bloom + initial flash pulse
        sf::CircleShape glow(320.f);
        glow.setOrigin({320.f, 320.f});
        glow.setPosition({640.f, 350.f});
        std::uint8_t a = static_cast<std::uint8_t>(flashPulse_ > 0.f ? 52 : 24);
        glow.setFillColor(sf::Color(225, 240, 255, a));
        target.draw(glow);
    }

    // Subtle CRT static & scanlines
    sf::Sprite noise(staticTex_);
    noise.setScale({2.1f, 2.1f});
    noise.setPosition({static_cast<float>((std::rand() % 48) - 24), static_cast<float>((std::rand() % 48) - 24)});
    std::uint8_t noiseAlpha = switchStaticTimer_ > 0.f ? 210 : (isFlashlightOn() ? 32 : 58);
    noise.setColor(sf::Color(255, 255, 255, noiseAlpha));
    target.draw(noise);

    sf::RectangleShape roll({1280.f, 26.f});
    roll.setPosition({0.f, staticScroll_});
    roll.setFillColor(sf::Color(220, 235, 225, 24));
    target.draw(roll);

    for (int y = 0; y < 720; y += 4) {
        sf::RectangleShape scan({1280.f, 1.f});
        scan.setPosition({0.f, static_cast<float>(y)});
        scan.setFillColor(sf::Color(0, 0, 0, 42));
        target.draw(scan);
    }

    sf::RectangleShape border({1240.f, 680.f});
    border.setPosition({20.f, 20.f});
    border.setFillColor(sf::Color::Transparent);
    border.setOutlineThickness(3.f);
    border.setOutlineColor(sf::Color(180, 200, 190, 160));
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

    if (currentCam_ == CamId::CAM_5) {
        int stg = static_cast<int>(bonnieStage);
        sf::Text bWarn(font, "BACKSTAGE ANOMALY: STAGE " + std::to_string(std::min(4, stg)) + " / 4", 15);
        bWarn.setFillColor(stg >= 3 ? sf::Color(255, 85, 85) : sf::Color(235, 200, 110));
        bWarn.setPosition({44.f, 74.f});
        target.draw(bWarn);
    }

    // FNAF 2-Style Camera Flashlight Button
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
    } else {
        sf::RectangleShape fbtn(flashBtnRect_.size);
        fbtn.setPosition(flashBtnRect_.position);
        fbtn.setFillColor(sf::Color(20, 20, 24, 150));
        fbtn.setOutlineThickness(1.f);
        fbtn.setOutlineColor(sf::Color(85, 90, 100));
        target.draw(fbtn);

        sf::Text flbl(font, "FLASHLIGHT: UNAVAILABLE", 13);
        flbl.setFillColor(sf::Color(135, 140, 150));
        flbl.setPosition({flashBtnRect_.position.x + 12.f, flashBtnRect_.position.y + 10.f});
        target.draw(flbl);
    }

    // FNAF 1 Floorplan Map Panel (bottom-right)
    sf::RectangleShape mapBg({425.f, 325.f});
    mapBg.setPosition({800.f, 305.f});
    mapBg.setFillColor(sf::Color(10, 12, 16, 205));
    mapBg.setOutlineThickness(1.5f);
    mapBg.setOutlineColor(sf::Color(120, 135, 145));
    target.draw(mapBg);

    for (size_t i = 0; i < nodes_.size(); ++i) {
        bool sel = (static_cast<CamId>(i) == currentCam_);
        const auto& r = nodes_[i].mapBtn;
        sf::RectangleShape btn(r.size);
        btn.setPosition(r.position);
        btn.setFillColor(sel ? sf::Color(85, 165, 55) : sf::Color(34, 38, 44));
        btn.setOutlineThickness(2.f);
        btn.setOutlineColor(sel ? sf::Color(210, 255, 195) : sf::Color(150, 160, 170));
        target.draw(btn);

        sf::Text lbl(font, nodes_[i].code, 12);
        lbl.setFillColor(sf::Color::White);
        lbl.setPosition({r.position.x + 8.f, r.position.y + 8.f});
        target.draw(lbl);
    }

    sf::RectangleShape youBox({44.f, 24.f});
    youBox.setPosition({1002.f, 580.f});
    youBox.setFillColor(sf::Color(45, 75, 125));
    youBox.setOutlineThickness(1.5f);
    youBox.setOutlineColor(sf::Color::White);
    target.draw(youBox);
    sf::Text youTxt(font, "YOU", 11);
    youTxt.setFillColor(sf::Color::White);
    youTxt.setPosition({1012.f, 585.f});
    target.draw(youTxt);
}

} // namespace fnn
