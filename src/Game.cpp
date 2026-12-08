#include "Game.h"

#ifdef _WIN32
#include <windows.h>
#endif
#include <GL/gl.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <iomanip>
#include <sstream>

namespace fnn {

namespace {
constexpr float kPi = 3.14159265359f;

void setPerspective(float fovDeg, float aspect, float zNear, float zFar) {
    float fH = std::tan(fovDeg * kPi / 360.f) * zNear;
    float fW = fH * aspect;
    glFrustum(-fW, fW, -fH, fH, zNear, zFar);
}
} // namespace

Game::Game()
    : rng_(std::random_device{}()) {
    loadSave();
    applyDisplayMode(DisplayMode::Windowed);

    fontLoaded_ = font_.openFromFile("assets/fonts/DejaVuSans-Bold.ttf");
    if (!fontLoaded_) fontLoaded_ = font_.openFromFile("assets/fonts/DejaVuSans.ttf");
    monoLoaded_ = monoFont_.openFromFile("assets/fonts/DejaVuSansMono-Bold.ttf");
    if (!monoLoaded_) monoLoaded_ = monoFont_.openFromFile("assets/fonts/DejaVuSansMono.ttf");

    (void)menuBgTex_.loadFromFile("assets/textures/menu_bg.png");
    if (staticTex_.loadFromFile("assets/textures/static_noise.png")) {
        staticTex_.setRepeated(true);
    }

    audio_.loadAll("assets/audio");
    world_.loadTextures("assets/textures");
    world_.buildFNAF1Pizzeria();
    cameras_.init("assets/textures");
    animatronics_.loadModelsAndTextures("assets/models", "assets/textures");

    std::uniform_real_distribution<float> rx(2.f, 39.f), ry(0.4f, 3.6f), rz(1.f, 31.f), rv(-0.08f, 0.08f);
    for (int i = 0; i < 180; ++i) {
        dust_.push_back({rx(rng_), ry(rng_), rz(rng_), rv(rng_), rv(rng_) * 0.4f, rv(rng_)});
    }

    // Centered dark-red menu buttons matching image_552f63.jpg
    for (size_t i = 0; i < mainMenuRects_.size(); ++i) {
        mainMenuRects_[i] = sf::FloatRect({490.f, 325.f + static_cast<float>(i) * 44.f}, {300.f, 38.f});
    }
    for (size_t i = 0; i < sliderRects_.size(); ++i) {
        sliderRects_[i] = sf::FloatRect({440.f, 165.f + static_cast<float>(i) * 52.f}, {380.f, 28.f});
    }

    audio_.startMenuMusic();
}

void Game::loadSave() {
    std::ifstream in("save_progress.dat");
    if (in >> highestUnlockedNight_) {
        highestUnlockedNight_ = std::clamp(highestUnlockedNight_, 1, 5);
    } else {
        highestUnlockedNight_ = 1;
    }
}

void Game::saveProgress() const {
    std::ofstream out("save_progress.dat");
    out << std::clamp(highestUnlockedNight_, 1, 5) << "\n";
}

void Game::applyDisplayMode(DisplayMode mode) {
    displayMode_ = mode;
    sf::ContextSettings ctx;
    ctx.depthBits = 24;
    ctx.stencilBits = 8;
    ctx.antiAliasingLevel = 2;

    if (mode == DisplayMode::Windowed) {
        window_.create(sf::VideoMode({1280u, 720u}), "FIVE NIGHTS AT NIGHTMARES", sf::Style::Default, sf::State::Windowed, ctx);
    } else if (mode == DisplayMode::WindowedFullscreen) {
        auto desktop = sf::VideoMode::getDesktopMode();
        window_.create(desktop, "FIVE NIGHTS AT NIGHTMARES", sf::Style::None, sf::State::Windowed, ctx);
    } else {
        auto desktop = sf::VideoMode::getDesktopMode();
        window_.create(desktop, "FIVE NIGHTS AT NIGHTMARES", sf::Style::Default, sf::State::Fullscreen, ctx);
    }

    window_.setVerticalSyncEnabled(true);
    window_.setKeyRepeatEnabled(false);
    setupViewport();
    setMouseLocked(screen_ == Screen::Playing && !cameras_.isOpen() && mouseLocked_);
}

void Game::setupViewport() {
    auto sz = window_.getSize();
    float winRatio = static_cast<float>(sz.x) / std::max(1u, sz.y);
    float targetRatio = 16.f / 9.f;
    sf::FloatRect vp({0.f, 0.f}, {1.f, 1.f});
    if (winRatio > targetRatio) {
        float w = targetRatio / winRatio;
        vp = sf::FloatRect({(1.f - w) * 0.5f, 0.f}, {w, 1.f});
    } else {
        float h = winRatio / targetRatio;
        vp = sf::FloatRect({0.f, (1.f - h) * 0.5f}, {1.f, h});
    }
    uiView_ = sf::View(sf::FloatRect({0.f, 0.f}, {1280.f, 720.f}));
    uiView_.setViewport(vp);
    window_.setView(uiView_);
}

void Game::setMouseLocked(bool locked) {
    mouseLocked_ = locked;
    window_.setMouseCursorGrabbed(locked);
    window_.setMouseCursorVisible(!locked);
    if (locked) {
        auto c = sf::Vector2i(static_cast<int>(window_.getSize().x / 2), static_cast<int>(window_.getSize().y / 2));
        sf::Mouse::setPosition(c, window_);
    }
}

std::string Game::getDisplayModeLabel() const {
    if (displayMode_ == DisplayMode::Windowed) return "WINDOWED (1280x720)";
    if (displayMode_ == DisplayMode::WindowedFullscreen) return "WINDOWED FULLSCREEN";
    return "FULLSCREEN";
}

void Game::returnToMainMenu() {
    audio_.stopJumpscare();
    audio_.stopMusicBox();
    audio_.stopAmbient();
    audio_.startMenuMusic();
    screen_ = Screen::MainMenu;
    setMouseLocked(false);
}

void Game::startNight(int night) {
    currentNight_ = std::clamp(night, 1, 5);
    world_.buildFNAF1Pizzeria();
    cameras_.reset();
    animatronics_.reset(currentNight_);

    playerPos_ = world_.getPlayerSpawn();
    playerYaw_ = 0.f;
    playerPitch_ = 0.f;
    eyeHeight_ = 1.62f;
    headBob_ = 0.f;
    walkBlend_ = 0.f;
    stamina_ = 100.f;
    battery_ = 100.f;
    musicBox_ = 100.f;
    flashlightOn_ = true;
    carryingFuse_ = false;
    currentHour_ = 0;
    bannerText_ = "NIGHT " + std::to_string(currentNight_) + "  |  12:00 AM  -  FREDDY ARRIVES IN 90s";
    bannerTimer_ = 4.5f;

    screen_ = Screen::Playing;
    audio_.stopMenuMusic();
    audio_.stopJumpscare();
    audio_.startAmbient();
    auto mb = world_.getMusicBoxPos();
    audio_.startMusicBox({mb.x, 1.0f, mb.y}, currentNight_);
    setMouseLocked(true);
}

void Game::triggerShock() {
    if (cameras_.isBlackedOut()) return;
    if (animatronics_.tryShockBonnie(currentNight_)) {
        audio_.play("shock", AudioBus::SFX, 95.f, 1.0f);
        cameras_.triggerBlackout(2.0f); // Exact 2.0-second real camera blackout
        bannerText_ = "BONNIE SHOCKED! CAMERA SYSTEM REBOOTING (2.0s)...";
        bannerTimer_ = 2.4f;
        setMouseLocked(true);
    } else {
        // Shocking at Stage 1, 2, or 3 fails and immediately triggers Withered Bonnie's jumpscare!
        killerIdx_ = 1;
        killerName_ = "WITHERED BONNIE";
        jumpscareTimer_ = kJumpscareDuration;
        screen_ = Screen::Jumpscare;
        cameras_.close();
        audio_.stopMusicBox();
        audio_.playJumpscare();
        setMouseLocked(false);
    }
}

void Game::run() {
    sf::Clock clock;
    while (window_.isOpen()) {
        float dt = std::min(0.05f, clock.restart().asSeconds());
        processEvents();
        update(dt);
        render();
    }
}

void Game::updateSliderFromMouse(sf::Vector2f uiPos) {
    auto& s = audio_.settings();
    float* ptrs[6] = {&s.master, &s.ambience, &s.music, &s.sfx, &s.animatronic, &s.musicBox};
    if (settingsRow_ >= 0 && settingsRow_ < 6) {
        const auto& r = sliderRects_[static_cast<size_t>(settingsRow_)];
        float pct = std::clamp((uiPos.x - r.position.x) / r.size.x, 0.f, 1.f) * 100.f;
        *ptrs[settingsRow_] = std::round(pct);
        audio_.applyVolumes();
        audio_.saveSettings();
    }
}

void Game::processEvents() {
    while (const std::optional event = window_.pollEvent()) {
        if (event->is<sf::Event::Closed>()) {
            audio_.saveSettings();
            window_.close();
            return;
        }
        if (event->is<sf::Event::Resized>()) {
            setupViewport();
        }

        if (const auto* kp = event->getIf<sf::Event::KeyPressed>()) {
            if (kp->code == sf::Keyboard::Key::F11) {
                int next = (static_cast<int>(displayMode_) + 1) % 3;
                applyDisplayMode(static_cast<DisplayMode>(next));
                continue;
            }

            if (screen_ == Screen::MainMenu) {
                if (kp->code == sf::Keyboard::Key::Up || kp->code == sf::Keyboard::Key::W) {
                    menuIdx_ = (menuIdx_ + 4) % 5;
                } else if (kp->code == sf::Keyboard::Key::Down || kp->code == sf::Keyboard::Key::S) {
                    menuIdx_ = (menuIdx_ + 1) % 5;
                } else if (kp->code == sf::Keyboard::Key::Enter || kp->code == sf::Keyboard::Key::Space) {
                    if (menuIdx_ == 0) startNight(1);
                    else if (menuIdx_ == 1) startNight(highestUnlockedNight_);
                    else if (menuIdx_ == 2) screen_ = Screen::Settings;
                    else if (menuIdx_ == 3) screen_ = Screen::Extras;
                    else if (menuIdx_ == 4) window_.close();
                }
            } else if (screen_ == Screen::Settings) {
                auto& s = audio_.settings();
                float* ptrs[6] = {&s.master, &s.ambience, &s.music, &s.sfx, &s.animatronic, &s.musicBox};
                if (kp->code == sf::Keyboard::Key::Escape) {
                    audio_.saveSettings();
                    screen_ = Screen::MainMenu;
                } else if (kp->code == sf::Keyboard::Key::Up || kp->code == sf::Keyboard::Key::W) {
                    settingsRow_ = (settingsRow_ + 7) % 8;
                } else if (kp->code == sf::Keyboard::Key::Down || kp->code == sf::Keyboard::Key::S) {
                    settingsRow_ = (settingsRow_ + 1) % 8;
                } else if (kp->code == sf::Keyboard::Key::Left || kp->code == sf::Keyboard::Key::A) {
                    if (settingsRow_ < 6) {
                        *ptrs[settingsRow_] = std::max(0.f, *ptrs[settingsRow_] - 5.f);
                        audio_.applyVolumes();
                        audio_.saveSettings();
                    } else if (settingsRow_ == 6) {
                        int next = (static_cast<int>(displayMode_) + 2) % 3;
                        applyDisplayMode(static_cast<DisplayMode>(next));
                    } else {
                        mouseSens_ = std::max(0.05f, mouseSens_ - 0.02f);
                    }
                } else if (kp->code == sf::Keyboard::Key::Right || kp->code == sf::Keyboard::Key::D) {
                    if (settingsRow_ < 6) {
                        *ptrs[settingsRow_] = std::min(100.f, *ptrs[settingsRow_] + 5.f);
                        audio_.applyVolumes();
                        audio_.saveSettings();
                    } else if (settingsRow_ == 6) {
                        int next = (static_cast<int>(displayMode_) + 1) % 3;
                        applyDisplayMode(static_cast<DisplayMode>(next));
                    } else {
                        mouseSens_ = std::min(0.40f, mouseSens_ + 0.02f);
                    }
                }
            } else if (screen_ == Screen::Extras) {
                if (kp->code == sf::Keyboard::Key::Escape) {
                    screen_ = Screen::MainMenu;
                } else if (kp->code == sf::Keyboard::Key::Left || kp->code == sf::Keyboard::Key::A) {
                    extrasIdx_ = (extrasIdx_ + 3) % 4;
                } else if (kp->code == sf::Keyboard::Key::Right || kp->code == sf::Keyboard::Key::D) {
                    extrasIdx_ = (extrasIdx_ + 1) % 4;
                }
            } else if (screen_ == Screen::Playing) {
                if (kp->code == sf::Keyboard::Key::Escape) {
                    screen_ = Screen::Paused;
                    setMouseLocked(false);
                } else if (kp->code == sf::Keyboard::Key::L || kp->code == sf::Keyboard::Key::Tab) {
                    setMouseLocked(!mouseLocked_);
                } else if (kp->code == sf::Keyboard::Key::F) {
                    if (cameras_.isOpen()) {
                        if (battery_ > 0.5f) {
                            cameras_.toggleFlashlight();
                            audio_.play("light_buzz", AudioBus::SFX, 55.f, cameras_.isFlashlightOn() ? 1.15f : 0.85f);
                        }
                    } else if (battery_ > 0.5f) {
                        flashlightOn_ = !flashlightOn_;
                        audio_.play("light_buzz", AudioBus::SFX, 60.f, flashlightOn_ ? 1.1f : 0.85f);
                    }
                } else if (kp->code == sf::Keyboard::Key::Space) {
                    if (cameras_.isBlackedOut()) {
                        audio_.play("light_buzz", AudioBus::SFX, 45.f, 0.7f);
                    } else {
                        bool wasOpen = cameras_.isOpen();
                        cameras_.toggle();
                        audio_.play(wasOpen ? "cam_close" : "cam_open", AudioBus::SFX, 82.f, 1.0f);
                        setMouseLocked(!cameras_.isOpen());
                    }
                } else if (kp->code == sf::Keyboard::Key::X) {
                    if (cameras_.isOpen() && cameras_.getCurrentCam() == CamId::CAM_5) {
                        triggerShock();
                    }
                } else if (kp->code == sf::Keyboard::Key::Q || kp->code == sf::Keyboard::Key::T) {
                    // Independent Left Door [Q] and Right Door [T] controls inside/near Security Office
                    auto& doors = world_.getDoors();
                    size_t idx = (kp->code == sf::Keyboard::Key::Q) ? 0u : 1u;
                    if (idx < doors.size()) {
                        float officeDist = std::hypot(playerPos_.x - world_.getOfficeCenter().x,
                                                      playerPos_.y - world_.getOfficeCenter().y);
                        if (officeDist < 5.2f && (battery_ > 1.f || doors[idx].closed)) {
                            doors[idx].closed = !doors[idx].closed;
                            audio_.play3D("door_slam", AudioBus::SFX, {doors[idx].x, 1.5f, doors[idx].z}, 85.f, 1.0f);
                        }
                    }
                } else if (kp->code == sf::Keyboard::Key::E) {
                    bool acted = false;
                    // Toggle closest Blast Door within reach
                    float bestD = 3.1f;
                    int bestIdx = -1;
                    auto& doors = world_.getDoors();
                    for (size_t i = 0; i < doors.size(); ++i) {
                        float dist = std::hypot(playerPos_.x - doors[i].x, playerPos_.y - doors[i].z);
                        if (dist < bestD) {
                            bestD = dist;
                            bestIdx = static_cast<int>(i);
                        }
                    }
                    if (bestIdx >= 0) {
                        auto& d = doors[static_cast<size_t>(bestIdx)];
                        if (battery_ > 1.f || d.closed) {
                            d.closed = !d.closed;
                            audio_.play3D("door_slam", AudioBus::SFX, {d.x, 1.5f, d.z}, 85.f, 1.0f);
                            acted = true;
                        }
                    }
                    if (!acted && !carryingFuse_) {
                        for (auto& f : world_.getFuses()) {
                            if (!f.collected && std::hypot(playerPos_.x - f.x, playerPos_.y - f.z) < 2.6f) {
                                f.collected = true;
                                f.respawnTimer = 45.f;
                                carryingFuse_ = true;
                                bannerText_ = "FUSE COLLECTED (" + f.roomName + ") - RETURN TO OFFICE POWER BOX";
                                bannerTimer_ = 3.2f;
                                audio_.play("cam_switch", AudioBus::SFX, 70.f, 1.35f);
                                acted = true;
                                break;
                            }
                        }
                    }
                } else if (kp->code == sf::Keyboard::Key::M) {
                    if (!cameras_.isOpen() && carryingFuse_) {
                        sf::Vector2f fb = world_.getFuseBoxPos();
                        if (std::hypot(playerPos_.x - fb.x, playerPos_.y - fb.y) < 2.8f) {
                            carryingFuse_ = false;
                            battery_ = std::min(100.f, battery_ + 45.f);
                            bannerText_ = "POWER RESTORED (+45% BATTERY)";
                            bannerTimer_ = 2.8f;
                            audio_.play("light_buzz", AudioBus::SFX, 85.f, 1.2f);
                        }
                    }
                } else if (cameras_.isOpen()) {
                    int idx = -1;
                    if (kp->code >= sf::Keyboard::Key::Num1 && kp->code <= sf::Keyboard::Key::Num9) {
                        idx = static_cast<int>(kp->code) - static_cast<int>(sf::Keyboard::Key::Num1);
                    } else if (kp->code == sf::Keyboard::Key::Num0) {
                        idx = 9;
                    }
                    if (idx >= 0 && idx < static_cast<int>(CamId::Count)) {
                        cameras_.selectCamera(static_cast<CamId>(idx));
                        audio_.play("cam_switch", AudioBus::SFX, 55.f, 1.0f);
                    }
                }
            } else if (screen_ == Screen::Paused) {
                if (kp->code == sf::Keyboard::Key::Escape) {
                    screen_ = Screen::Playing;
                    setMouseLocked(!cameras_.isOpen());
                } else if (kp->code == sf::Keyboard::Key::Q) {
                    returnToMainMenu();
                }
            } else if (screen_ == Screen::GameOver) {
                if (kp->code == sf::Keyboard::Key::Enter || kp->code == sf::Keyboard::Key::R) {
                    startNight(currentNight_);
                } else if (kp->code == sf::Keyboard::Key::Escape) {
                    returnToMainMenu();
                }
            } else if (screen_ == Screen::NightCompleted) {
                if (kp->code == sf::Keyboard::Key::Enter || kp->code == sf::Keyboard::Key::Space) {
                    startNight(currentNight_ + 1);
                } else if (kp->code == sf::Keyboard::Key::Escape) {
                    returnToMainMenu();
                }
            } else if (screen_ == Screen::FinalVictory) {
                if (kp->code == sf::Keyboard::Key::Enter || kp->code == sf::Keyboard::Key::Escape) {
                    returnToMainMenu();
                }
            }
        }

        if (const auto* mb = event->getIf<sf::Event::MouseButtonPressed>()) {
            if (mb->button == sf::Mouse::Button::Left) {
                sf::Vector2f uiPos = window_.mapPixelToCoords(mb->position, uiView_);
                if (screen_ == Screen::MainMenu) {
                    for (size_t i = 0; i < mainMenuRects_.size(); ++i) {
                        if (mainMenuRects_[i].contains(uiPos)) {
                            menuIdx_ = static_cast<int>(i);
                            if (i == 0) startNight(1);
                            else if (i == 1) startNight(highestUnlockedNight_);
                            else if (i == 2) screen_ = Screen::Settings;
                            else if (i == 3) screen_ = Screen::Extras;
                            else if (i == 4) window_.close();
                            break;
                        }
                    }
                } else if (screen_ == Screen::Settings) {
                    for (size_t i = 0; i < sliderRects_.size(); ++i) {
                        sf::FloatRect hit({sliderRects_[i].position.x - 10.f, sliderRects_[i].position.y - 8.f},
                                          {sliderRects_[i].size.x + 20.f, sliderRects_[i].size.y + 16.f});
                        if (hit.contains(uiPos)) {
                            settingsRow_ = static_cast<int>(i);
                            draggingSlider_ = true;
                            updateSliderFromMouse(uiPos);
                            break;
                        }
                    }
                } else if (screen_ == Screen::Playing && cameras_.isOpen()) {
                    bool shockReq = false;
                    if (cameras_.handleClick(uiPos, static_cast<int>(animatronics_.getBonnieStage()), shockReq)) {
                        if (shockReq) {
                            triggerShock();
                        } else {
                            audio_.play("cam_switch", AudioBus::SFX, 55.f, 1.0f);
                        }
                    }
                } else if (screen_ == Screen::Playing && !cameras_.isOpen() && !mouseLocked_) {
                    if (uiPos.y < 650.f) {
                        setMouseLocked(true);
                    }
                }
            }
        }

        if (const auto* mr = event->getIf<sf::Event::MouseButtonReleased>()) {
            if (mr->button == sf::Mouse::Button::Left) {
                draggingSlider_ = false;
            }
        }

        if (const auto* mm = event->getIf<sf::Event::MouseMoved>()) {
            if (screen_ == Screen::Settings && draggingSlider_) {
                sf::Vector2f uiPos = window_.mapPixelToCoords(mm->position, uiView_);
                updateSliderFromMouse(uiPos);
            }
        }
    }
}

void Game::update(float dt) {
    elapsed_ += dt;
    bannerTimer_ = std::max(0.f, bannerTimer_ - dt);

    if (screen_ == Screen::MainMenu) {
        sf::Vector2f uiPos = window_.mapPixelToCoords(sf::Mouse::getPosition(window_), uiView_);
        for (size_t i = 0; i < mainMenuRects_.size(); ++i) {
            if (mainMenuRects_[i].contains(uiPos)) {
                menuIdx_ = static_cast<int>(i);
            }
        }
        if (sf::Keyboard::isKeyPressed(sf::Keyboard::Key::Delete)) {
            deleteHoldTimer_ += dt;
            if (deleteHoldTimer_ >= 1.2f) {
                highestUnlockedNight_ = 1;
                saveProgress();
                deleteHoldTimer_ = 0.f;
            }
        } else {
            deleteHoldTimer_ = 0.f;
        }
        return;
    }

    if (screen_ == Screen::Jumpscare) {
        jumpscareTimer_ -= dt;
        if (jumpscareTimer_ <= 0.f) {
            audio_.stopJumpscare();
            screen_ = Screen::GameOver;
            setMouseLocked(false);
        }
        return;
    }

    if (screen_ == Screen::SixAMSequence) {
        victoryTimer_ += dt;
        if (victoryTimer_ >= kVictoryDuration) {
            screen_ = (currentNight_ >= 5) ? Screen::FinalVictory : Screen::NightCompleted;
        }
        return;
    }

    if (screen_ != Screen::Playing) return;

    for (auto& m : dust_) {
        m.x += m.vx * dt;
        m.y += m.vy * dt;
        m.z += m.vz * dt;
        if (m.y < 0.2f) m.y = 3.7f;
        if (m.y > 3.8f) m.y = 0.3f;
    }

    if (mouseLocked_ && !cameras_.isOpen() && window_.hasFocus()) {
        sf::Vector2i center(static_cast<int>(window_.getSize().x / 2), static_cast<int>(window_.getSize().y / 2));
        sf::Vector2i mpos = sf::Mouse::getPosition(window_);
        sf::Vector2i delta = mpos - center;
        if (delta.x != 0 || delta.y != 0) {
            playerYaw_ += static_cast<float>(delta.x) * mouseSens_;
            playerPitch_ = std::clamp(playerPitch_ - static_cast<float>(delta.y) * mouseSens_, -78.f, 78.f);
            sf::Mouse::setPosition(center, window_);
        }
    }

    bool moving = false;
    if (!cameras_.isOpen()) {
        bool crouch = sf::Keyboard::isKeyPressed(sf::Keyboard::Key::LControl) ||
                      sf::Keyboard::isKeyPressed(sf::Keyboard::Key::C);
        bool sprint = !crouch && sf::Keyboard::isKeyPressed(sf::Keyboard::Key::LShift) && stamina_ > 5.f;
        float targetEye = crouch ? 0.95f : 1.62f;
        eyeHeight_ += (targetEye - eyeHeight_) * std::min(1.f, dt * 10.f);

        float rad = playerYaw_ * (kPi / 180.f);
        float fx = std::sin(rad), fz = -std::cos(rad);
        float rx = std::cos(rad), rz = std::sin(rad);

        float mx = 0.f, mz = 0.f;
        if (sf::Keyboard::isKeyPressed(sf::Keyboard::Key::W)) { mx += fx; mz += fz; }
        if (sf::Keyboard::isKeyPressed(sf::Keyboard::Key::S)) { mx -= fx; mz -= fz; }
        if (sf::Keyboard::isKeyPressed(sf::Keyboard::Key::D)) { mx += rx; mz += rz; }
        if (sf::Keyboard::isKeyPressed(sf::Keyboard::Key::A)) { mx -= rx; mz -= rz; }

        float mlen = std::hypot(mx, mz);
        if (mlen > 0.01f) {
            moving = true;
            mx /= mlen;
            mz /= mlen;
            float speed = crouch ? 2.05f : (sprint ? 5.45f : 3.45f);
            playerPos_.x += mx * speed * dt;
            playerPos_.y += mz * speed * dt;
            world_.resolveCollision(playerPos_.x, playerPos_.y, 0.36f);
            headBob_ += dt * (crouch ? 6.2f : (sprint ? 12.2f : 8.4f));
        }

        // Smooth transition between idle (0.0) and walking (1.0)
        float targetBlend = moving ? 1.0f : 0.0f;
        walkBlend_ += (targetBlend - walkBlend_) * std::min(1.f, dt * 9.0f);

        if (sprint && moving) {
            stamina_ = std::max(0.f, stamina_ - 20.f * dt);
        } else {
            stamina_ = std::min(100.f, stamina_ + 15.f * dt);
        }

        if (sf::Keyboard::isKeyPressed(sf::Keyboard::Key::R)) {
            sf::Vector2f mb = world_.getMusicBoxPos();
            if (std::hypot(playerPos_.x - mb.x, playerPos_.y - mb.y) < 3.0f) {
                musicBox_ = std::min(100.f, musicBox_ + 36.f * dt);
            }
        }
    } else {
        walkBlend_ = 0.f;
    }

    audio_.setListener({playerPos_.x, eyeHeight_, playerPos_.y}, playerYaw_);

    interactPrompt_.clear();
    if (!carryingFuse_) {
        for (const auto& f : world_.getFuses()) {
            if (!f.collected && std::hypot(playerPos_.x - f.x, playerPos_.y - f.z) < 2.6f) {
                interactPrompt_ = "[E] PICK UP FUSE (" + f.roomName + ")";
                break;
            }
        }
    } else {
        sf::Vector2f fb = world_.getFuseBoxPos();
        if (std::hypot(playerPos_.x - fb.x, playerPos_.y - fb.y) < 2.8f) {
            interactPrompt_ = "PRESS M TO INSERT FUSE";
        }
    }

    // Rebalanced Power Consumption (lasts noticeably longer while keeping management relevant)
    float drain = 0.05f;
    if (flashlightOn_ && !cameras_.isOpen()) drain += 0.48f;
    if (cameras_.isOpen()) {
        drain += 0.26f;
        if (cameras_.isFlashlightOn()) drain += 0.58f;
    }
    for (auto& d : world_.getDoors()) {
        if (d.closed) drain += 0.62f;
    }
    battery_ = std::max(0.f, battery_ - drain * dt);
    if (battery_ <= 0.f) {
        if (flashlightOn_ || cameras_.isOpen()) {
            audio_.play("power_down", AudioBus::SFX, 85.f, 1.0f);
        }
        flashlightOn_ = false;
        cameras_.close();
        for (auto& d : world_.getDoors()) {
            d.closed = false;
        }
    }

    world_.update(dt, static_cast<int>(animatronics_.getFoxyStage()));
    cameras_.update(dt);
    audio_.setMusicBoxActive(musicBox_ > 5.f);

    AIUpdateEvents ev = animatronics_.update(
        dt,
        currentNight_,
        world_,
        playerPos_,
        playerYaw_,
        playerPitch_,
        eyeHeight_,
        flashlightOn_ && !cameras_.isOpen(),
        musicBox_,
        cameras_.isOpen(),
        static_cast<int>(cameras_.getCurrentCam()),
        audio_,
        rng_
    );

    if (ev.freddySpawned) {
        bannerText_ = "FREDDY HAS ENTERED THE PIZZERIA! SHINE LIGHT ON HIS FACE!";
        bannerTimer_ = 3.6f;
    }
    if (ev.freddyRewardedHour) {
        currentHour_ += 1;
        bannerText_ = "FREDDY DEFEATED! +1 HOUR (NEXT ENCOUNTER IN 90s)";
        bannerTimer_ = 3.5f;
    }
    if (ev.foxyStunned) {
        bannerText_ = "FOXY STUNNED FOR 5.0 SECONDS!";
        bannerTimer_ = 2.4f;
    }
    if (ev.foxyEscaped) {
        bannerText_ = "FOXY HAS LEFT PIRATE COVE! WATCH THE LEFT DOOR!";
        bannerTimer_ = 3.2f;
    }
    if (ev.foxyBlockedAtDoor) {
        bannerText_ = "FOXY BLOCKED AT LEFT DOOR - RETURNING TO PIRATE COVE!";
        bannerTimer_ = 3.0f;
    }
    if (ev.chicaWokeUp) {
        bannerText_ = "MUSIC BOX EMPTY! WIND IT IN 5.0 SECONDS OR CHICA HUNTS!";
        bannerTimer_ = 3.6f;
    }
    if (ev.chicaRecovered) {
        bannerText_ = "MUSIC BOX RESTORED - CHICA RETURNING TO KITCHEN!";
        bannerTimer_ = 2.6f;
    }
    if (ev.bonnieFlickerStarted) {
        bannerText_ = "DANGER: BONNIE IMMINENT - SHOCK CAM 5 WITHIN 3.0 SECONDS!";
        bannerTimer_ = 3.0f;
    }

    if (ev.killerModelIndex >= 0) {
        killerIdx_ = ev.killerModelIndex;
        killerName_ = ev.killerName;
        jumpscareTimer_ = kJumpscareDuration;
        screen_ = Screen::Jumpscare;
        cameras_.close();
        audio_.stopMusicBox();
        audio_.playJumpscare();
        setMouseLocked(false);
        return;
    }

    if (currentHour_ >= 6) {
        audio_.stopMusicBox();
        audio_.stopAmbient();
        audio_.play("win_chime", AudioBus::SFX, 95.f, 1.0f); // Plays exact 6 AM video audio once
        highestUnlockedNight_ = std::max(highestUnlockedNight_, std::min(5, currentNight_ + 1));
        saveProgress();
        victoryTimer_ = 0.f;
        screen_ = Screen::SixAMSequence;
        setMouseLocked(false);
    }
}

void Game::render3DWorld(sf::Vector3f camPos, float camYaw, float camPitch, float fovDeg, bool useFlashlight, bool cameraLightMode) {
    auto sz = window_.getSize();
    glViewport(0, 0, static_cast<GLsizei>(sz.x), static_cast<GLsizei>(sz.y));
    glClearColor(0.004f, 0.004f, 0.007f, 1.f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    setPerspective(fovDeg, static_cast<float>(sz.x) / std::max(1u, sz.y), 0.1f, 55.f);

    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();

    glEnable(GL_DEPTH_TEST);
    glEnable(GL_TEXTURE_2D);
    glEnable(GL_LIGHTING);
    glEnable(GL_LIGHT0);
    glEnable(GL_COLOR_MATERIAL);
    glColorMaterial(GL_FRONT_AND_BACK, GL_AMBIENT_AND_DIFFUSE);

    GLfloat globalAmb[] = {0.018f, 0.018f, 0.025f, 1.f};
    glLightModelfv(GL_LIGHT_MODEL_AMBIENT, globalAmb);

    GLfloat dimDiff[] = {0.045f, 0.045f, 0.055f, 1.f};
    GLfloat dimPos[] = {16.f, 3.8f, 13.f, 1.f};
    glLightfv(GL_LIGHT0, GL_DIFFUSE, dimDiff);
    glLightfv(GL_LIGHT0, GL_POSITION, dimPos);

    glEnable(GL_FOG);
    GLfloat fogColor[] = {0.005f, 0.005f, 0.009f, 1.f};
    glFogfv(GL_FOG_COLOR, fogColor);
    glFogi(GL_FOG_MODE, GL_EXP2);
    glFogf(GL_FOG_DENSITY, cameraLightMode ? (useFlashlight ? 0.052f : 0.115f) : (useFlashlight ? 0.105f : 0.145f));

    if (useFlashlight) {
        glEnable(GL_LIGHT1);
        GLfloat flPos[] = {0.14f, -0.10f, 0.f, 1.f};
        GLfloat flDir[] = {0.f, 0.f, -1.f};
        GLfloat flDiff[] = {cameraLightMode ? 1.15f : 1.25f, cameraLightMode ? 1.18f : 1.15f, cameraLightMode ? 1.25f : 0.96f, 1.f};
        GLfloat flSpec[] = {0.9f, 0.9f, 0.85f, 1.f};
        glLightfv(GL_LIGHT1, GL_POSITION, flPos);
        glLightfv(GL_LIGHT1, GL_SPOT_DIRECTION, flDir);
        glLightfv(GL_LIGHT1, GL_DIFFUSE, flDiff);
        glLightfv(GL_LIGHT1, GL_SPECULAR, flSpec);
        glLightf(GL_LIGHT1, GL_SPOT_CUTOFF, cameraLightMode ? 32.0f : 25.0f);
        glLightf(GL_LIGHT1, GL_SPOT_EXPONENT, cameraLightMode ? 10.0f : 15.0f);
        glLightf(GL_LIGHT1, GL_CONSTANT_ATTENUATION, 0.25f);
        glLightf(GL_LIGHT1, GL_LINEAR_ATTENUATION, cameraLightMode ? 0.032f : 0.055f);
        glLightf(GL_LIGHT1, GL_QUADRATIC_ATTENUATION, cameraLightMode ? 0.008f : 0.015f);
    } else {
        glDisable(GL_LIGHT1);
    }

    // First-person flashlight body silhouette in bottom-right view space (matching image_553a41.png)
    if (!cameraLightMode && useFlashlight) {
        glDisable(GL_TEXTURE_2D);
        glPushMatrix();
        glTranslatef(0.24f, -0.20f, -0.45f);
        glRotatef(-12.f, 0.f, 1.f, 0.f);
        glRotatef(6.f, 1.f, 0.f, 0.f);
        glColor3f(0.14f, 0.14f, 0.16f);
        glBegin(GL_QUADS);
        // Handle barrel
        glVertex3f(-0.025f, -0.025f, 0.f); glVertex3f(0.025f, -0.025f, 0.f);
        glVertex3f(0.025f, 0.025f, 0.f);   glVertex3f(-0.025f, 0.025f, 0.f);
        glVertex3f(-0.025f, 0.025f, 0.f);  glVertex3f(0.025f, 0.025f, 0.f);
        glVertex3f(0.032f, 0.032f, -0.18f); glVertex3f(-0.032f, 0.032f, -0.18f);
        glEnd();
        glPopMatrix();
        glEnable(GL_TEXTURE_2D);
    }

    glRotatef(-camPitch, 1.f, 0.f, 0.f);
    glRotatef(camYaw, 0.f, 1.f, 0.f);
    glTranslatef(-camPos.x, -camPos.y, -camPos.z);

    world_.render3D(elapsed_, musicBox_, useFlashlight);
    animatronics_.renderAll3D();

    glDisable(GL_TEXTURE_2D);
    glDisable(GL_LIGHTING);
    glPointSize(2.0f);
    glBegin(GL_POINTS);
    glColor4f(0.65f, 0.65f, 0.70f, 0.35f);
    for (const auto& m : dust_) {
        glVertex3f(m.x, m.y, m.z);
    }
    glEnd();

    glDisable(GL_FOG);
    glDisable(GL_LIGHTING);
    glDisable(GL_LIGHT0);
    glDisable(GL_LIGHT1);
    glDisable(GL_DEPTH_TEST);
    glBindTexture(GL_TEXTURE_2D, 0);
    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();
    window_.resetGLStates();
    window_.setView(uiView_);
}

void Game::render() {
    window_.clear(sf::Color(5, 5, 8));

    if (screen_ == Screen::MainMenu) {
        renderMainMenu();
    } else if (screen_ == Screen::Settings) {
        renderSettings();
    } else if (screen_ == Screen::Extras) {
        renderExtras();
    } else if (screen_ == Screen::Playing || screen_ == Screen::Paused) {
        if (cameras_.isOpen()) {
            const auto& node = cameras_.getCurrentNode();
            render3DWorld(node.pos, node.yawDeg, node.pitchDeg, 68.f, cameras_.isFlashlightOn(), true);
            if (fontLoaded_) {
                cameras_.renderOverlay(window_, font_, static_cast<float>(animatronics_.getBonnieStage()));
            }
        } else {
            float bobY = std::sin(headBob_) * 0.032f * walkBlend_;
            float bobX = std::cos(headBob_ * 0.5f) * 0.018f * walkBlend_;
            float rad = playerYaw_ * (kPi / 180.f);
            float sx = std::cos(rad) * bobX;
            float sz = std::sin(rad) * bobX;
            bool flickerLit = true;
            if (animatronics_.isFlashlightFlickering()) {
                flickerLit = (std::sin(elapsed_ * 42.f) + std::cos(elapsed_ * 67.f)) > -0.15f;
            }
            render3DWorld({playerPos_.x + sx, eyeHeight_ + bobY, playerPos_.y + sz}, playerYaw_, playerPitch_, 70.f, flashlightOn_ && flickerLit, false);
        }
        renderHUD();

        if (cameras_.isBlackedOut() && fontLoaded_) {
            sf::RectangleShape blk({1280.f, 720.f});
            blk.setFillColor(sf::Color(0, 0, 0, 248));
            window_.draw(blk);
            std::ostringstream bs;
            bs << "CAMERA SYSTEM BLACKOUT  -  REBOOTING " << std::fixed << std::setprecision(1) << cameras_.getBlackoutTimer() << "s";
            sf::Text bTxt(monoFont_, bs.str(), 22);
            bTxt.setFillColor(sf::Color(225, 65, 65));
            sf::FloatRect bb = bTxt.getLocalBounds();
            bTxt.setPosition({(1280.f - bb.size.x) * 0.5f, 340.f});
            window_.draw(bTxt);
        }

        if (screen_ == Screen::Paused && fontLoaded_) {
            sf::RectangleShape dim({1280.f, 720.f});
            dim.setFillColor(sf::Color(0, 0, 0, 175));
            window_.draw(dim);

            sf::Text pTitle(font_, "PAUSED", 46);
            pTitle.setFillColor(sf::Color(240, 240, 245));
            pTitle.setPosition({540.f, 240.f});
            window_.draw(pTitle);

            sf::Text pSub(monoFont_, "[ESC] RESUME    |    [Q] RETURN TO MAIN MENU    |    [F11] DISPLAY MODE", 18);
            pSub.setFillColor(sf::Color(190, 195, 205));
            pSub.setPosition({260.f, 330.f});
            window_.draw(pSub);
        }
    } else if (screen_ == Screen::Jumpscare) {
        auto sz = window_.getSize();
        glViewport(0, 0, static_cast<GLsizei>(sz.x), static_cast<GLsizei>(sz.y));
        glClearColor(0.02f, 0.0f, 0.0f, 1.f);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        glMatrixMode(GL_PROJECTION);
        glLoadIdentity();
        setPerspective(66.f, static_cast<float>(sz.x) / std::max(1u, sz.y), 0.08f, 20.f);
        glMatrixMode(GL_MODELVIEW);
        glLoadIdentity();
        glEnable(GL_DEPTH_TEST);
        glEnable(GL_TEXTURE_2D);
        glEnable(GL_LIGHTING);
        glEnable(GL_LIGHT0);
        GLfloat scLight[] = {1.0f, 0.55f, 0.48f, 1.f};
        GLfloat pos[] = {0.f, 0.35f, 1.2f, 1.f};
        glLightfv(GL_LIGHT0, GL_DIFFUSE, scLight);
        glLightfv(GL_LIGHT0, GL_POSITION, pos);

        float progress = 1.f - std::clamp(jumpscareTimer_ / kJumpscareDuration, 0.f, 1.f);
        float sx = static_cast<float>((std::rand() % 100) - 50) * 0.02f;
        float sy = static_cast<float>((std::rand() % 100) - 50) * 0.02f;
        animatronics_.renderKillerJumpscare(killerIdx_, progress, sx, sy);

        glDisable(GL_LIGHTING);
        glDisable(GL_LIGHT0);
        glDisable(GL_DEPTH_TEST);
        glBindTexture(GL_TEXTURE_2D, 0);
        glMatrixMode(GL_PROJECTION);
        glLoadIdentity();
        glMatrixMode(GL_MODELVIEW);
        glLoadIdentity();
        window_.resetGLStates();
        window_.setView(uiView_);
    } else if (screen_ == Screen::SixAMSequence) {
        renderSixAMSequence();
    } else if (screen_ == Screen::GameOver) {
        renderEndScreen("GAME OVER", "KILLED BY " + killerName_ + " ON NIGHT " + std::to_string(currentNight_),
                        {"[ENTER / R]  RETRY NIGHT " + std::to_string(currentNight_), "[ESC]        MAIN MENU"});
    } else if (screen_ == Screen::NightCompleted) {
        renderEndScreen("6:00 AM", "NIGHT " + std::to_string(currentNight_) + " SURVIVED",
                        {"[ENTER / SPACE]  PROCEED TO NIGHT " + std::to_string(currentNight_ + 1), "[ESC]            MAIN MENU"});
    } else if (screen_ == Screen::FinalVictory) {
        renderEndScreen("6:00 AM - ALL 5 NIGHTS CLEARED!", "YOU SURVIVED FIVE NIGHTS AT NIGHTMARES",
                        {"PUBLISHED BY TREETIFY", "[ENTER / ESC]  RETURN TO MAIN MENU"});
    }

    window_.display();
}

void Game::renderSixAMSequence() {
    window_.setView(uiView_);
    sf::RectangleShape bg({1280.f, 720.f});
    bg.setFillColor(sf::Color(0, 0, 0));
    window_.draw(bg);
    if (!fontLoaded_) return;

    // Recreate [Five Nights at Freddy's] - 6 AM.mp4 timing:
    // 0.0-0.4s: fade in, 0.4-2.2s: "5 AM", 2.2-4.4s: "5" scrolls up & "6" scrolls up into place, 4.4-9.2s: "6 AM", 9.2-11.0s: fade out
    float alpha = 1.f;
    if (victoryTimer_ < 0.4f) alpha = victoryTimer_ / 0.4f;
    else if (victoryTimer_ > 9.2f) alpha = std::max(0.f, 1.f - (victoryTimer_ - 9.2f) / 1.8f);
    std::uint8_t a = static_cast<std::uint8_t>(std::clamp(alpha, 0.f, 1.f) * 255.f);

    float scrollT = std::clamp((victoryTimer_ - 2.2f) / 2.2f, 0.f, 1.f);
    float smoothT = scrollT * scrollT * (3.f - 2.f * scrollT);
    float digitOffset = smoothT * 96.f;

    const float baseY = 310.f;
    const float digitX = 535.f;
    const float amX = 615.f;

    sf::Text t5(monoFont_, "5", 76);
    t5.setFillColor(sf::Color(255, 255, 255, a));
    t5.setPosition({digitX, baseY - digitOffset});

    sf::Text t6(monoFont_, "6", 76);
    t6.setFillColor(sf::Color(255, 255, 255, a));
    t6.setPosition({digitX, baseY + 96.f - digitOffset});

    // Draw "5" and "6" clipped inside a 96px slot
    if (victoryTimer_ < 4.4f) window_.draw(t5);
    if (victoryTimer_ >= 2.2f) window_.draw(t6);

    // Top & bottom black masks so scrolling digit appears cleanly inside the slot (as in the FNAF 6 AM video)
    sf::RectangleShape maskTop({140.f, 120.f});
    maskTop.setPosition({digitX - 20.f, baseY - 115.f});
    maskTop.setFillColor(sf::Color(0, 0, 0));
    window_.draw(maskTop);

    sf::RectangleShape maskBot({140.f, 120.f});
    maskBot.setPosition({digitX - 20.f, baseY + 92.f});
    maskBot.setFillColor(sf::Color(0, 0, 0));
    window_.draw(maskBot);

    sf::Text tAm(monoFont_, "AM", 76);
    tAm.setFillColor(sf::Color(255, 255, 255, a));
    tAm.setPosition({amX, baseY});
    window_.draw(tAm);
}

void Game::renderMainMenu() {
    window_.setView(uiView_);
    sf::Sprite bg(menuBgTex_);
    bg.setScale({1280.f / std::max(1u, menuBgTex_.getSize().x), 720.f / std::max(1u, menuBgTex_.getSize().y)});
    window_.draw(bg);

    // Subtle red CRT scanlines matching image_552f63.jpg
    for (int y = 0; y < 720; y += 6) {
        sf::RectangleShape scan({1280.f, 1.5f});
        scan.setPosition({0.f, static_cast<float>(y)});
        scan.setFillColor(sf::Color(0, 0, 0, 55));
        window_.draw(scan);
    }

    float barY = std::fmod(elapsed_ * 65.f, 720.f);
    sf::RectangleShape bar({1280.f, 3.f});
    bar.setPosition({0.f, barY});
    bar.setFillColor(sf::Color(220, 25, 25, 85));
    window_.draw(bar);

    if (!fontLoaded_) return;

    const std::array<std::string, 5> labels = {
        "NEW GAME",
        "CONTINUE  " + std::to_string(highestUnlockedNight_),
        "SETTINGS",
        "EXTRAS",
        "QUIT"
    };
    for (size_t i = 0; i < labels.size(); ++i) {
        bool sel = (static_cast<int>(i) == menuIdx_);
        sf::Text item(font_, (sel ? "> " : "  ") + labels[i], 28);
        item.setFillColor(sel ? sf::Color(255, 55, 55) : sf::Color(185, 28, 28));
        sf::FloatRect ib = item.getLocalBounds();
        item.setPosition({(1280.f - ib.size.x) * 0.5f, 326.f + static_cast<float>(i) * 44.f});
        window_.draw(item);
    }

    sf::Text demo(monoFont_, "FNAF 3D  |  [F11] " + getDisplayModeLabel(), 15);
    demo.setFillColor(sf::Color(210, 35, 35));
    demo.setPosition({28.f, 682.f});
    window_.draw(demo);

    sf::Text delHint(monoFont_, deleteHoldTimer_ > 0.f ? "ERASING SAVE DATA..." : "Press and hold DELETE to erase all data.", 14);
    delHint.setFillColor(sf::Color(195, 35, 35));
    sf::FloatRect db = delHint.getLocalBounds();
    delHint.setPosition({(1280.f - db.size.x) * 0.5f, 684.f});
    window_.draw(delHint);

    sf::Text pub(monoFont_, "v 1.0   Copyright (c) 2015-2025 treetify", 14);
    pub.setFillColor(sf::Color(205, 35, 35));
    sf::FloatRect pb = pub.getLocalBounds();
    pub.setPosition({1254.f - pb.size.x, 684.f});
    window_.draw(pub);
}

void Game::renderSettings() {
    window_.setView(uiView_);
    sf::RectangleShape bg({1280.f, 720.f});
    bg.setFillColor(sf::Color(12, 6, 8));
    window_.draw(bg);
    if (!fontLoaded_) return;

    sf::Text title(font_, "SETTINGS  |  AUDIO MIXER & DISPLAY", 38);
    title.setFillColor(sf::Color(240, 220, 220));
    title.setPosition({95.f, 60.f});
    window_.draw(title);

    const auto& s = audio_.settings();
    const std::array<std::pair<std::string, float>, 6> buses = {{
        {"1. MASTER VOLUME", s.master},
        {"2. BACKGROUND AMBIENCE", s.ambience},
        {"3. MUSIC VOLUME", s.music},
        {"4. SOUND EFFECTS", s.sfx},
        {"5. ANIMATRONIC AUDIO", s.animatronic},
        {"6. MUSIC BOX VOLUME", s.musicBox}
    }};

    for (size_t i = 0; i < buses.size(); ++i) {
        bool sel = (settingsRow_ == static_cast<int>(i));
        float y = 165.f + static_cast<float>(i) * 52.f;

        sf::Text lbl(monoFont_, (sel ? "> " : "  ") + buses[i].first, 18);
        lbl.setFillColor(sel ? sf::Color(255, 210, 120) : sf::Color(205, 200, 205));
        lbl.setPosition({95.f, y + 2.f});
        window_.draw(lbl);

        const auto& r = sliderRects_[i];
        sf::RectangleShape track({r.size.x, 12.f});
        track.setPosition({r.position.x, r.position.y + 8.f});
        track.setFillColor(sf::Color(35, 25, 28));
        track.setOutlineThickness(1.5f);
        track.setOutlineColor(sel ? sf::Color(240, 195, 110) : sf::Color(95, 75, 80));
        window_.draw(track);

        float fillW = r.size.x * (std::clamp(buses[i].second, 0.f, 100.f) / 100.f);
        sf::RectangleShape fill({fillW, 12.f});
        fill.setPosition({r.position.x, r.position.y + 8.f});
        fill.setFillColor(buses[i].second <= 0.1f ? sf::Color(155, 45, 45) : sf::Color(205, 65, 65));
        window_.draw(fill);

        sf::CircleShape knob(9.f);
        knob.setOrigin({9.f, 9.f});
        knob.setPosition({r.position.x + fillW, r.position.y + 14.f});
        knob.setFillColor(sel ? sf::Color(255, 235, 180) : sf::Color(225, 220, 220));
        window_.draw(knob);

        sf::Text pct(monoFont_, std::to_string(static_cast<int>(buses[i].second)) + "%", 18);
        pct.setFillColor(buses[i].second <= 0.1f ? sf::Color(235, 85, 85) : sf::Color(235, 235, 240));
        pct.setPosition({r.position.x + r.size.x + 24.f, y + 2.f});
        window_.draw(pct);
    }

    {
        bool sel = (settingsRow_ == 6);
        sf::Text dm(monoFont_, std::string(sel ? "> " : "  ") + "DISPLAY MODE [F11]  :  " + getDisplayModeLabel(), 18);
        dm.setFillColor(sel ? sf::Color(255, 210, 120) : sf::Color(205, 200, 205));
        dm.setPosition({95.f, 495.f});
        window_.draw(dm);
    }
    {
        bool sel = (settingsRow_ == 7);
        std::ostringstream ss;
        ss << std::fixed << std::setprecision(2) << mouseSens_;
        sf::Text ms(monoFont_, std::string(sel ? "> " : "  ") + "MOUSE SENSITIVITY   :  " + ss.str(), 18);
        ms.setFillColor(sel ? sf::Color(255, 210, 120) : sf::Color(205, 200, 205));
        ms.setPosition({95.f, 535.f});
        window_.draw(ms);
    }

    sf::Text hint(monoFont_, "[UP/DOWN] SELECT   |   [LEFT/RIGHT or DRAG SLIDER] ADJUST   |   [ESC] SAVE & BACK", 16);
    hint.setFillColor(sf::Color(170, 160, 165));
    hint.setPosition({95.f, 645.f});
    window_.draw(hint);
}

void Game::renderExtras() {
    window_.setView(uiView_);
    sf::RectangleShape bg({1280.f, 720.f});
    bg.setFillColor(sf::Color(12, 6, 8));
    window_.draw(bg);
    if (!fontLoaded_) return;

    sf::Text title(font_, "EXTRAS  |  ANIMATRONIC FILES & CREDITS", 36);
    title.setFillColor(sf::Color(240, 220, 220));
    title.setPosition({95.f, 70.f});
    window_.draw(title);

    struct Bio { std::string name; std::string height; std::string mech; };
    const std::array<Bio, 4> bios = {{
        {"NIGHTMARE FREDDY", "3.16 m", "SYNCHRONIZED 90s HUNT: Spawns every 90 seconds. Locate him and shine your flashlight directly on his face to defeat him and advance +1 Hour."},
        {"WITHERED BONNIE (FNAF 2)", "3.28 m", "4-STAGE PROGRESSION + SHOCK: Advances in Backstage (CAM 5). At Stage 4 he points at the camera-press [X] or click SHOCK to reset him (2s cam blackout)."},
        {"NIGHTMARE CHICA & CUPCAKE", "3.10 m", "MUSIC BOX MECHANIC: Sleeps in the Kitchen (CAM 6). Hold [R] at the Office Music Box to keep her asleep; if neglected, she wakes and hunts."},
        {"NIGHTMARE FOXY", "3.35 m", "4-STAGE PIRATE COVE & FREE-ROAM: Gradually opens Pirate Cove curtains (CAM 1C) across 3 stages, then escapes at Stage 4 to roam the pizzeria. Shine your flashlight at him to stun for 5.0 seconds."}
    }};

    const auto& b = bios[static_cast<size_t>(extrasIdx_)];
    sf::RectangleShape card({1080.f, 250.f});
    card.setPosition({95.f, 155.f});
    card.setFillColor(sf::Color(22, 12, 14));
    card.setOutlineThickness(2.f);
    card.setOutlineColor(sf::Color(145, 55, 55));
    window_.draw(card);

    sf::Text bName(font_, b.name + "   (" + b.height + ")", 28);
    bName.setFillColor(sf::Color(255, 95, 95));
    bName.setPosition({125.f, 185.f});
    window_.draw(bName);

    auto wrapText = [](const std::string& input, size_t maxCols) {
        std::istringstream iss(input);
        std::string word, line, out;
        while (iss >> word) {
            if (line.empty()) {
                line = word;
            } else if (line.size() + 1 + word.size() <= maxCols) {
                line += " " + word;
            } else {
                out += line + "\n";
                line = word;
            }
        }
        if (!line.empty()) out += line;
        return out;
    };

    sf::Text bMech(monoFont_, wrapText(b.mech, 78), 18);
    bMech.setLineSpacing(1.38f);
    bMech.setFillColor(sf::Color(225, 220, 225));
    bMech.setPosition({125.f, 245.f});
    window_.draw(bMech);

    sf::Text nav(monoFont_, "[LEFT / RIGHT] SWITCH CHARACTER (" + std::to_string(extrasIdx_ + 1) + "/4)    |    [ESC] BACK", 17);
    nav.setFillColor(sf::Color(175, 165, 170));
    nav.setPosition({95.f, 435.f});
    window_.draw(nav);

    sf::Text about(monoFont_, "CREATED BY: TREETIFY\nFIVE NIGHTS AT NIGHTMARES - C++17 / SFML 3 / OpenGL 3D", 19);
    about.setLineSpacing(1.45f);
    about.setFillColor(sf::Color(215, 185, 185));
    about.setPosition({95.f, 535.f});
    window_.draw(about);
}

void Game::renderHUD() {
    window_.setView(uiView_);
    if (!fontLoaded_) return;

    std::string hrStr = (currentHour_ == 0) ? "12 AM" : (std::to_string(currentHour_) + " AM");
    sf::Text timeTxt(font_, hrStr, 30);
    timeTxt.setFillColor(sf::Color(240, 245, 245));
    timeTxt.setPosition({1140.f, 26.f});
    window_.draw(timeTxt);

    sf::Text nightTxt(monoFont_, "NIGHT " + std::to_string(currentNight_), 17);
    nightTxt.setFillColor(sf::Color(200, 205, 215));
    nightTxt.setPosition({1140.f, 64.f});
    window_.draw(nightTxt);

    if (!cameras_.isOpen()) {
        sf::RectangleShape ctrlBg({1065.f, 30.f});
        ctrlBg.setPosition({24.f, 22.f});
        ctrlBg.setFillColor(sf::Color(8, 10, 14, 175));
        ctrlBg.setOutlineThickness(1.f);
        ctrlBg.setOutlineColor(sf::Color(70, 75, 90, 180));
        window_.draw(ctrlBg);

        std::string ctrlLine = "[WASD] Move | [SHIFT] Sprint | [C] Crouch | [F] Light | [Q] Left Door | [T] Right Door | [E] Fuse | [M] Insert Fuse | [R] Music Box | [SPACE] Cams | [L] Cursor";
        sf::Text ctrlTxt(monoFont_, ctrlLine, 11);
        ctrlTxt.setFillColor(sf::Color(215, 220, 230));
        ctrlTxt.setPosition({34.f, 30.f});
        window_.draw(ctrlTxt);
    } else {
        sf::RectangleShape ctrlBg({690.f, 28.f});
        ctrlBg.setPosition({44.f, 636.f});
        ctrlBg.setFillColor(sf::Color(8, 10, 14, 190));
        ctrlBg.setOutlineThickness(1.f);
        ctrlBg.setOutlineColor(sf::Color(90, 105, 115));
        window_.draw(ctrlBg);

        sf::Text ctrlTxt(monoFont_, "[CLICK MAP / 1-9] Switch Cam  |  [F] Cam Light  |  [X] Shock Bonnie (Stage 4)  |  [SPACE] Close", 12);
        ctrlTxt.setFillColor(sf::Color(220, 235, 225));
        ctrlTxt.setPosition({54.f, 643.f});
        window_.draw(ctrlTxt);
    }

    std::ostringstream ss;
    ss << "POWER: " << static_cast<int>(battery_) << "%  |  MUSIC BOX: " << static_cast<int>(musicBox_)
       << "%  |  STAMINA: " << static_cast<int>(stamina_) << "%";
    if (animatronics_.getFreddyState() == FreddyState::Hunting) {
        ss << "  |  FREDDY: HUNTING";
    } else {
        ss << "  |  FREDDY IN: " << static_cast<int>(std::ceil(animatronics_.getFreddyCycleTimer())) << "s";
    }
    const auto& doors = world_.getDoors();
    if (doors.size() >= 2) {
        ss << "  |  L-DOOR:" << (doors[0].closed ? "SHUT" : "OPEN")
           << " R-DOOR:" << (doors[1].closed ? "SHUT" : "OPEN");
    }
    if (carryingFuse_) ss << "  |  [FUSE]";

    sf::RectangleShape hudBg({1060.f, 30.f});
    hudBg.setPosition({24.f, 674.f});
    hudBg.setFillColor(sf::Color(8, 10, 14, 185));
    window_.draw(hudBg);

    sf::Text hudTxt(monoFont_, ss.str(), 13);
    hudTxt.setFillColor(musicBox_ < 30.f ? sf::Color(255, 95, 95) : sf::Color(215, 225, 220));
    hudTxt.setPosition({32.f, 681.f});
    window_.draw(hudTxt);

    if (!cameras_.isOpen()) {
        sf::CircleShape dot(3.f);
        dot.setFillColor(sf::Color(255, 255, 255, 160));
        dot.setPosition({637.f, 357.f});
        window_.draw(dot);

        if (!interactPrompt_.empty()) {
            sf::Text pr(monoFont_, interactPrompt_, 16);
            pr.setFillColor(sf::Color(235, 240, 245));
            sf::FloatRect pb = pr.getLocalBounds();
            sf::RectangleShape pill({pb.size.x + 28.f, 32.f});
            pill.setPosition({(1280.f - pill.getSize().x) * 0.5f, 412.f});
            pill.setFillColor(sf::Color(10, 12, 16, 200));
            pill.setOutlineThickness(1.f);
            pill.setOutlineColor(sf::Color(150, 160, 175));
            window_.draw(pill);
            pr.setPosition({(1280.f - pb.size.x) * 0.5f, 418.f});
            window_.draw(pr);
        }

        if (!mouseLocked_) {
            sf::Text ml(monoFont_, "CURSOR UNLOCKED - PRESS [L] OR [TAB] TO LOCK AIM", 14);
            ml.setFillColor(sf::Color(255, 185, 95));
            ml.setPosition({28.f, 60.f});
            window_.draw(ml);
        }
    }

    if (bannerTimer_ > 0.f) {
        sf::Text bt(monoFont_, bannerText_, 17);
        bt.setFillColor(sf::Color(255, 225, 120));
        sf::FloatRect bb = bt.getLocalBounds();
        sf::RectangleShape bbg({bb.size.x + 28.f, 32.f});
        bbg.setPosition({(1280.f - bbg.getSize().x) * 0.5f, 92.f});
        bbg.setFillColor(sf::Color(10, 12, 16, 205));
        window_.draw(bbg);
        bt.setPosition({(1280.f - bb.size.x) * 0.5f, 98.f});
        window_.draw(bt);
    }
}

void Game::renderEndScreen(const std::string& title, const std::string& sub, const std::vector<std::string>& items) {
    window_.setView(uiView_);
    sf::RectangleShape bg({1280.f, 720.f});
    bg.setFillColor(sf::Color(8, 6, 8));
    window_.draw(bg);
    if (!fontLoaded_) return;

    sf::Text t(font_, title, 48);
    t.setFillColor(sf::Color(245, 245, 250));
    sf::FloatRect tb = t.getLocalBounds();
    t.setPosition({(1280.f - tb.size.x) * 0.5f, 210.f});
    window_.draw(t);

    sf::Text s(monoFont_, sub, 20);
    s.setFillColor(sf::Color(220, 190, 120));
    sf::FloatRect sb = s.getLocalBounds();
    s.setPosition({(1280.f - sb.size.x) * 0.5f, 285.f});
    window_.draw(s);

    for (size_t i = 0; i < items.size(); ++i) {
        sf::Text it(monoFont_, items[i], 19);
        it.setFillColor(sf::Color(190, 195, 210));
        sf::FloatRect ib = it.getLocalBounds();
        it.setPosition({(1280.f - ib.size.x) * 0.5f, 385.f + static_cast<float>(i) * 40.f});
        window_.draw(it);
    }
}

} // namespace fnn
