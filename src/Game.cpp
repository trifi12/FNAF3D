#include "Game.h"

#ifdef _WIN32
#include <windows.h>
#define FNN_GL_API APIENTRY
#else
#define FNN_GL_API
#endif
#include <GL/gl.h>
#include <SFML/Window/Context.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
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

void logStage(const char* stage) {
    std::ofstream out("crash_log.txt", std::ios::app);
    if (out.is_open()) {
        out << "[STAGE] " << stage << "\n";
    }
}

bool isValidGLProc(sf::GlFunctionPointer fn) {
    auto v = reinterpret_cast<std::uintptr_t>(fn);
    return v > 3u && v != static_cast<std::uintptr_t>(-1);
}
} // namespace

Game::Game()
    : rng_(std::random_device{}()) {
    logStage("Game::loadSave");
    loadSave();
    loadGraphicsSettings();
    logStage("Game::applyDisplayMode");
    applyDisplayMode(displayMode_);

    fontLoaded_ = font_.openFromFile("assets/fonts/DejaVuSans-Bold.ttf");
    if (!fontLoaded_) fontLoaded_ = font_.openFromFile("assets/fonts/DejaVuSans.ttf");
    monoLoaded_ = monoFont_.openFromFile("assets/fonts/DejaVuSansMono-Bold.ttf");
    if (!monoLoaded_) monoLoaded_ = monoFont_.openFromFile("assets/fonts/DejaVuSansMono.ttf");
    if (fontLoaded_ && !monoLoaded_) {
        monoFont_ = font_;
        monoLoaded_ = true;
    } else if (monoLoaded_ && !fontLoaded_) {
        font_ = monoFont_;
        fontLoaded_ = true;
    }

    {
        sf::Image appIcon;
        if (appIcon.loadFromFile("assets/textures/app_icon.png")) window_.setIcon(appIcon);
    }
    (void)menuBgTex_.loadFromFile("assets/textures/menu_bg.png");
    discordRpc_.init();
    if (staticTex_.loadFromFile("assets/textures/static_noise.png")) {
        staticTex_.setRepeated(true);
    }

    logStage("Game::loadAudio");
    audio_.loadAll("assets/audio");
    world_.loadTextures("assets/textures");
    world_.loadPropModels("assets/models");
    world_.buildFNAF1Pizzeria();
    cameras_.init("assets/textures");
    logStage("Game::loadModels");
    animatronics_.loadModelsAndTextures("assets/models", "assets/textures");
    flashlightModelLoaded_ = flashlightModel_.loadFromFile("assets/models/flashlight.obj");

    std::uniform_real_distribution<float> rx(2.f, 39.f), ry(0.4f, 3.6f), rz(1.f, 37.f), rv(-0.08f, 0.08f);
    for (int i = 0; i < 180; ++i) {
        dust_.push_back({rx(rng_), ry(rng_), rz(rng_), rv(rng_), rv(rng_) * 0.4f, rv(rng_)});
    }

    for (size_t i = 0; i < mainMenuRects_.size(); ++i) {
        mainMenuRects_[i] = sf::FloatRect({450.f, 295.f + static_cast<float>(i) * 44.f}, {380.f, 38.f});
    }
    for (size_t i = 0; i < sliderRects_.size(); ++i) {
        sliderRects_[i] = sf::FloatRect({440.f, 145.f + static_cast<float>(i) * 44.f}, {380.f, 26.f});
    }
    for (size_t i = 0; i < 4; ++i) {
        float colX = 96.f + static_cast<float>(i) * 284.f;
        customPortraitRects_[i] = sf::FloatRect({colX, 184.f}, {236.f, 248.f});
        customToggleRects_[i]   = sf::FloatRect({colX, 184.f}, {236.f, 248.f}); // Click portrait to toggle ON/OFF
        customMinusRects_[i]    = sf::FloatRect({colX + 26.f, 480.f}, {48.f, 44.f});
        customPlusRects_[i]     = sf::FloatRect({colX + 162.f, 480.f}, {48.f, 44.f});
    }
    for (size_t i = 0; i < 5; ++i) {
        customPresetRects_[i] = sf::FloatRect({96.f + static_cast<float>(i) * 220.f, 84.f}, {208.f, 40.f});
    }

    logStage("Game::ready");
    audio_.startMenuMusic();
}

void Game::loadSave() {
    highestUnlockedNight_ = 1;
    night5Completed_ = false;
    night6Completed_ = false;
    custom2020Completed_ = false;
    savedReserveBatteries_ = 0;
    reserveBatteries_ = 0;
    std::ifstream in("save_progress.dat");
    if (!in.is_open()) return;

    int unlocked = 1;
    int n6Done = 0;
    int savedReserves = 0;
    int n5Done = 0;
    int c20Done = 0;
    if (!(in >> unlocked) || unlocked < 1 || unlocked > 6) {
        in.close();
        saveProgress();
        return;
    }
    highestUnlockedNight_ = std::clamp(unlocked, 1, 6);
    if (in >> n6Done) {
        night6Completed_ = (n6Done == 1);
    }
    if (in >> savedReserves) {
        savedReserveBatteries_ = std::clamp(savedReserves, 0, 99);
        reserveBatteries_ = savedReserveBatteries_;
    }
    if (in >> n5Done) {
        night5Completed_ = (n5Done == 1);
    } else if (highestUnlockedNight_ >= 6) {
        night5Completed_ = true;
    }
    if (in >> c20Done) {
        custom2020Completed_ = (c20Done == 1);
    }
}

void Game::saveProgress() const {
    std::ofstream out("save_progress.dat");
    out << std::clamp(highestUnlockedNight_, 1, 6) << " "
        << (night6Completed_ ? 1 : 0) << " "
        << std::clamp(savedReserveBatteries_, 0, 99) << " "
        << (night5Completed_ ? 1 : 0) << " "
        << (custom2020Completed_ ? 1 : 0) << "\n";
}

void Game::loadGraphicsSettings() {
    applyGraphicsPreset(GraphicsQuality::High);
    std::ifstream in("save_graphics.dat");
    if (!in.is_open()) return;
    int q = 2, refl = 1, bounce = 1, spec = 1, vs = 1, sf = 0, dm = 0;
    float sens = 0.14f;
    if (in >> q) {
        graphics_.quality = static_cast<GraphicsQuality>(std::clamp(q, 0, 3));
    }
    if (in >> refl) {
        graphics_.floorReflection = std::clamp(refl, 0, 2);
    }
    if (in >> bounce) {
        graphics_.bounceLighting = (bounce == 1);
    }
    if (in >> spec) {
        graphics_.specularSheen = (spec == 1);
    }
    if (in >> vs) {
        graphics_.vsync = (vs == 1);
    }
    if (in >> sf) {
        graphics_.showFps = (sf == 1);
    }
    if (in >> dm) {
        displayMode_ = static_cast<DisplayMode>(std::clamp(dm, 0, 2));
    }
    if (in >> sens) {
        mouseSens_ = std::clamp(sens, 0.05f, 0.40f);
    }
}

void Game::saveGraphicsSettings() const {
    std::ofstream out("save_graphics.dat");
    out << static_cast<int>(graphics_.quality) << " "
        << std::clamp(graphics_.floorReflection, 0, 2) << " "
        << (graphics_.bounceLighting ? 1 : 0) << " "
        << (graphics_.specularSheen ? 1 : 0) << " "
        << (graphics_.vsync ? 1 : 0) << " "
        << (graphics_.showFps ? 1 : 0) << " "
        << static_cast<int>(displayMode_) << " "
        << mouseSens_ << "\n";
}

void Game::applySyncSettings() {
    window_.setVerticalSyncEnabled(graphics_.vsync);
    window_.setFramerateLimit(graphics_.vsync ? 0u : 240u);
}

void Game::applyGraphicsPreset(GraphicsQuality q) {
    graphics_.quality = q;
    switch (q) {
        case GraphicsQuality::Low:
            graphics_.floorReflection = 0;
            graphics_.bounceLighting = false;
            graphics_.specularSheen = false;
            break;
        case GraphicsQuality::Medium:
            graphics_.floorReflection = 1;
            graphics_.bounceLighting = false;
            graphics_.specularSheen = true;
            break;
        case GraphicsQuality::High:
            graphics_.floorReflection = 1;
            graphics_.bounceLighting = true;
            graphics_.specularSheen = true;
            break;
        case GraphicsQuality::Ultra:
            graphics_.floorReflection = 2;
            graphics_.bounceLighting = true;
            graphics_.specularSheen = true;
            break;
    }
}

std::string Game::getGraphicsQualityLabel() const {
    switch (graphics_.quality) {
        case GraphicsQuality::Low: return "LOW";
        case GraphicsQuality::Medium: return "MEDIUM";
        case GraphicsQuality::High: return "HIGH (RT-STYLE)";
        case GraphicsQuality::Ultra: return "ULTRA (RT-STYLE)";
    }
    return "HIGH";
}

std::string Game::getReflectionLabel() const {
    if (graphics_.floorReflection == 0) return "OFF";
    if (graphics_.floorReflection == 1) return "SOFT";
    return "CRISP";
}

void Game::applyDisplayMode(DisplayMode mode) {
    displayMode_ = mode;
    sf::ContextSettings ctx;
    ctx.depthBits = 24;
    ctx.stencilBits = 8;
    ctx.antiAliasingLevel = 4;

    if (mode == DisplayMode::Windowed) {
        window_.create(sf::VideoMode({1280u, 720u}), "FIVE NIGHTS AT NIGHTMARES", sf::Style::Default, sf::State::Windowed, ctx);
    } else if (mode == DisplayMode::WindowedFullscreen) {
        auto desktop = sf::VideoMode::getDesktopMode();
        window_.create(desktop, "FIVE NIGHTS AT NIGHTMARES", sf::Style::None, sf::State::Windowed, ctx);
    } else {
        auto desktop = sf::VideoMode::getDesktopMode();
        window_.create(desktop, "FIVE NIGHTS AT NIGHTMARES", sf::Style::Default, sf::State::Fullscreen, ctx);
    }

    ObjModel::bumpContextEpoch();
    {
        sf::Image appIcon;
        if (appIcon.loadFromFile("assets/textures/app_icon.png")) window_.setIcon(appIcon);
    }
    applySyncSettings();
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

void Game::unbindSfmlGLState() {
    (void)window_.setActive(true);
    using PFN_BindVAO = void(FNN_GL_API*)(GLuint);
    using PFN_BindBuf = void(FNN_GL_API*)(unsigned int, GLuint);
    using PFN_UseProg = void(FNN_GL_API*)(GLuint);
    using PFN_DisableVAA = void(FNN_GL_API*)(GLuint);

    auto fVAO  = sf::Context::getFunction("glBindVertexArray");
    auto fBuf  = sf::Context::getFunction("glBindBuffer");
    auto fProg = sf::Context::getFunction("glUseProgram");
    auto fDisVAA = sf::Context::getFunction("glDisableVertexAttribArray");

    if (isValidGLProc(fProg)) reinterpret_cast<PFN_UseProg>(fProg)(0);
    if (isValidGLProc(fVAO))  reinterpret_cast<PFN_BindVAO>(fVAO)(0);
    if (isValidGLProc(fBuf)) {
        auto pBindBuf = reinterpret_cast<PFN_BindBuf>(fBuf);
        pBindBuf(0x8892u, 0); // GL_ARRAY_BUFFER
        pBindBuf(0x8893u, 0); // GL_ELEMENT_ARRAY_BUFFER
    }
    if (isValidGLProc(fDisVAA)) {
        auto pDis = reinterpret_cast<PFN_DisableVAA>(fDisVAA);
        for (GLuint i = 0; i < 8; ++i) pDis(i);
    }
    glDisableClientState(GL_VERTEX_ARRAY);
    glDisableClientState(GL_NORMAL_ARRAY);
    glDisableClientState(GL_TEXTURE_COORD_ARRAY);
    glDisableClientState(GL_COLOR_ARRAY);
    glDisableClientState(GL_INDEX_ARRAY);
    glDisableClientState(GL_EDGE_FLAG_ARRAY);
}

std::string Game::getDisplayModeLabel() const {
    if (displayMode_ == DisplayMode::Windowed) return "WINDOWED (1280x720)";
    if (displayMode_ == DisplayMode::WindowedFullscreen) return "WINDOWED FULLSCREEN";
    return "FULLSCREEN";
}

void Game::returnToMainMenu() {
    freddyRedOverlayAlpha_ = 0.f;
    reserveBatteries_ = savedReserveBatteries_; // Restore persisted campaign reserves on abort/menu return
    audio_.setPaused(false);
    audio_.stopLoopingEntitySounds();
    audio_.stopCameraAmbience();
    audio_.stopDoorSounds();
    audio_.stopJumpscare();
    audio_.stopVoiceLine();
    gameOverVoiceActive_ = false;
    audio_.stopMusicBox();
    audio_.stopAmbient();
    audio_.setPowerOutageAudioMode(false);
    audio_.startMenuMusic();
    screen_ = Screen::MainMenu;
    setMouseLocked(false);
}

void Game::beginNightWithIntro(int night, bool custom) {
    if (screen_ == Screen::NightIntro) return;
    pendingNight_ = std::clamp(night, 1, 6);
    pendingCustom_ = custom;
    nightIntroTimer_ = kNightIntroDuration;

    audio_.stopLoopingEntitySounds();
    audio_.stopJumpscare();
    audio_.stopMusicBox();
    audio_.stopAmbient();
    audio_.setPowerOutageAudioMode(false);
    audio_.stopMenuMusic();

    screen_ = Screen::NightIntro;
    setMouseLocked(false);
}

void Game::startNight(int night, bool custom) {
    logStage("Game::startNight");
    isCustomNight_ = custom;
    currentNight_ = std::clamp(night, 1, 6);
    world_.buildFNAF1Pizzeria();
    world_.clearBatteries();
    world_.clearFlashlightBatteries();
    cameras_.reset();
    animatronics_.reset(currentNight_, isCustomNight_ ? &customDiff_ : nullptr);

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
    flashlightCooldown_ = 0.f;
    flashlightMalfunctionTimer_ = 0.f;
    flashlightIntensity_ = 1.f;
    flashlightSwayYaw_ = 0.f;
    flashlightSwayPitch_ = 0.f;
    smoothedBounceStr_ = 0.f;
    // Separate live flashlight charge (always 100%) from persistent campaign reserves
    reserveBatteries_ = isCustomNight_ ? 0 : savedReserveBatteries_;
    flashlightBattery_ = 100.f;
    flashlightPrevBars_ = 4;
    flashlightDropBarIdx_ = -1;
    flashlightDropAnimTimer_ = 0.f;
    batteryAutoPending_ = false;
    batteryAutoDelayTimer_ = 0.f;
    batteryRestoreAnimTimer_ = 0.f;
    batteryRestoreBarIdx_ = -1;
    flashlightSpawnTimer_ = 180.f;
    gameOverVoiceActive_ = false;
    freddyRedOverlayAlpha_ = 0.f;
    windingMusicBox_ = false;
    powerOutage_ = false;
    heldBatteries_ = 0;
    installedBatteries_ = 0;
    currentHour_ = 0;
    nightElapsed_ = 0.f;

    // Centralized per-night random Power Outage probability (max 1 random outage per night)
    static constexpr float kPowerOutageNightProb[6] = {0.06f, 0.12f, 0.18f, 0.25f, 0.34f, 0.42f};
    float prob = kPowerOutageNightProb[std::clamp(currentNight_, 1, 6) - 1];
    std::uniform_real_distribution<float> u01(0.f, 1.f);
    randomOutageTriggered_ = false;
    randomOutageScheduled_ = (u01(rng_) < prob);
    if (randomOutageScheduled_) {
        std::uniform_real_distribution<float> tDist(95.f, 245.f);
        randomOutageTriggerTime_ = tDist(rng_);
    } else {
        randomOutageTriggerTime_ = 9999.f;
    }

    screen_ = Screen::Playing;
    audio_.setPaused(false);
    audio_.stopLoopingEntitySounds();
    audio_.stopCameraAmbience();
    audio_.stopDoorSounds();
    audio_.stopMenuMusic();
    audio_.stopJumpscare();
    audio_.stopVoiceLine();
    audio_.setPowerOutageAudioMode(false);
    audio_.startAmbient();
    auto mb = world_.getMusicBoxPos();
    audio_.startMusicBox({mb.x, 1.0f, mb.y}, currentNight_);
    setMouseLocked(true);
}

void Game::triggerPowerOutage() {
    if (powerOutage_) return;
    powerOutage_ = true;
    heldBatteries_ = 0;
    installedBatteries_ = 0;
    world_.spawnOutageFuses(rng_);
    cameras_.close();
    audio_.stopCameraAmbience();
    audio_.stopDoorSounds();
    for (auto& d : world_.getDoors()) {
        d.closed = false;
        d.state = DoorState::Open;
    }
    audio_.setPowerOutageAudioMode(true);
    animatronics_.setPowerOutage(true, currentNight_);
    setMouseLocked(true);
}

void Game::triggerShock() {
    if (powerOutage_ || cameras_.isBlackedOut()) return;
    if (animatronics_.tryShockBonnie(currentNight_)) {
        audio_.play("shock", AudioBus::SFX, 95.f, 1.0f);
        cameras_.triggerBlackout(2.0f); // Exact 2.0-second real camera blackout
        audio_.setCameraAmbienceActive(false);
        setMouseLocked(true);
    } else {
        // Shocking at Stage 1, 2, or 3 fails and immediately triggers Withered Bonnie's jumpscare!
        freddyRedOverlayAlpha_ = 0.f;
        killerIdx_ = 1;
        killerName_ = "WITHERED BONNIE";
        ++deathTipCount_;
        jumpscareTimer_ = kJumpscareDuration;
        screen_ = Screen::Jumpscare;
        cameras_.close();
        audio_.stopCameraAmbience();
        audio_.stopDoorSounds();
        audio_.stopLoopingEntitySounds();
        audio_.stopMusicBox();
        audio_.stopAmbient();
        audio_.playJumpscare();
        setMouseLocked(false);
    }
}

void Game::run() {
    sf::Clock clock;
    while (window_.isOpen()) {
        float rawDt = clock.restart().asSeconds();
        fpsAccum_ += rawDt;
        ++fpsFrames_;
        if (fpsAccum_ >= 0.25f) {
            fpsValue_ = static_cast<int>(std::round(static_cast<float>(fpsFrames_) / fpsAccum_));
            fpsAccum_ = 0.f;
            fpsFrames_ = 0;
        }
        float dt = std::min(0.05f, rawDt);
        processEvents();
        update(dt);
        syncDiscordPresence();
        discordRpc_.tick(dt);
        render();
    }
    discordRpc_.shutdown();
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
                saveGraphicsSettings();
                continue;
            }

            if (screen_ == Screen::MainMenu) {
                if (kp->code == sf::Keyboard::Key::Up || kp->code == sf::Keyboard::Key::W) {
                    menuIdx_ = (menuIdx_ + 6) % 7;
                } else if (kp->code == sf::Keyboard::Key::Down || kp->code == sf::Keyboard::Key::S) {
                    menuIdx_ = (menuIdx_ + 1) % 7;
                } else if (kp->code == sf::Keyboard::Key::Enter || kp->code == sf::Keyboard::Key::Space) {
                    if (menuIdx_ == 0) {
                        screen_ = Screen::PreNightIntro;
                    } else if (menuIdx_ == 1) {
                        beginNightWithIntro(std::min(5, highestUnlockedNight_), false);
                    } else if (menuIdx_ == 2) {
                        if (highestUnlockedNight_ >= 6) beginNightWithIntro(6, false);
                    } else if (menuIdx_ == 3) {
                        if (night6Completed_) screen_ = Screen::CustomNight;
                    } else if (menuIdx_ == 4) {
                        tutorialPage_ = 0;
                        screen_ = Screen::Tutorial;
                    } else if (menuIdx_ == 5) {
                        screen_ = Screen::Settings;
                    } else if (menuIdx_ == 6) {
                        window_.close();
                    }
                }
            } else if (screen_ == Screen::PreNightIntro) {
                if (kp->code == sf::Keyboard::Key::Enter || kp->code == sf::Keyboard::Key::Space) {
                    beginNightWithIntro(1, false);
                } else if (kp->code == sf::Keyboard::Key::Escape) {
                    screen_ = Screen::MainMenu;
                }
            } else if (screen_ == Screen::NightIntro) {
                if (kp->code == sf::Keyboard::Key::Escape) {
                    returnToMainMenu();
                }
            } else if (screen_ == Screen::CustomNight) {
                int* vals[4] = {&customDiff_.freddy, &customDiff_.bonnie, &customDiff_.chica, &customDiff_.foxy};
                if (kp->code == sf::Keyboard::Key::Escape) {
                    screen_ = Screen::MainMenu;
                } else if (kp->code == sf::Keyboard::Key::Up || kp->code == sf::Keyboard::Key::W) {
                    customRow_ = (customRow_ + 3) % 4;
                } else if (kp->code == sf::Keyboard::Key::Down || kp->code == sf::Keyboard::Key::S) {
                    customRow_ = (customRow_ + 1) % 4;
                } else if (kp->code == sf::Keyboard::Key::Left || kp->code == sf::Keyboard::Key::A) {
                    *vals[customRow_] = std::max(0, *vals[customRow_] - 1);
                } else if (kp->code == sf::Keyboard::Key::Right || kp->code == sf::Keyboard::Key::D) {
                    *vals[customRow_] = std::min(20, *vals[customRow_] + 1);
                } else if (kp->code == sf::Keyboard::Key::Enter || kp->code == sf::Keyboard::Key::Space) {
                    if (customDiff_.freddy + customDiff_.bonnie + customDiff_.chica + customDiff_.foxy > 0) {
                        beginNightWithIntro(6, true);
                    }
                }
            } else if (screen_ == Screen::Settings) {
                auto& s = audio_.settings();
                float* ptrs[6] = {&s.master, &s.ambience, &s.music, &s.sfx, &s.animatronic, &s.musicBox};
                if (kp->code == sf::Keyboard::Key::Escape) {
                    audio_.saveSettings();
                    saveGraphicsSettings();
                    screen_ = Screen::MainMenu;
                } else if (kp->code == sf::Keyboard::Key::Up || kp->code == sf::Keyboard::Key::W) {
                    settingsRow_ = (settingsRow_ + 12) % 13;
                } else if (kp->code == sf::Keyboard::Key::Down || kp->code == sf::Keyboard::Key::S) {
                    settingsRow_ = (settingsRow_ + 1) % 13;
                } else if (kp->code == sf::Keyboard::Key::Left || kp->code == sf::Keyboard::Key::A) {
                    if (settingsRow_ < 6) {
                        *ptrs[settingsRow_] = std::max(0.f, *ptrs[settingsRow_] - 5.f);
                        audio_.applyVolumes();
                        audio_.saveSettings();
                    } else if (settingsRow_ == 6) {
                        int next = (static_cast<int>(displayMode_) + 2) % 3;
                        applyDisplayMode(static_cast<DisplayMode>(next));
                    } else if (settingsRow_ == 7) {
                        mouseSens_ = std::max(0.05f, mouseSens_ - 0.02f);
                        saveGraphicsSettings();
                    } else if (settingsRow_ == 8) {
                        int nextQ = (static_cast<int>(graphics_.quality) + 3) % 4;
                        applyGraphicsPreset(static_cast<GraphicsQuality>(nextQ));
                        saveGraphicsSettings();
                    } else if (settingsRow_ == 9) {
                        graphics_.floorReflection = (graphics_.floorReflection + 2) % 3;
                        saveGraphicsSettings();
                    } else if (settingsRow_ == 10) {
                        graphics_.bounceLighting = !graphics_.bounceLighting;
                        saveGraphicsSettings();
                    } else if (settingsRow_ == 11) {
                        graphics_.vsync = !graphics_.vsync;
                        applySyncSettings();
                        saveGraphicsSettings();
                    } else if (settingsRow_ == 12) {
                        graphics_.showFps = !graphics_.showFps;
                        saveGraphicsSettings();
                    }
                } else if (kp->code == sf::Keyboard::Key::Right || kp->code == sf::Keyboard::Key::D || kp->code == sf::Keyboard::Key::Enter) {
                    if (settingsRow_ < 6 && kp->code != sf::Keyboard::Key::Enter) {
                        *ptrs[settingsRow_] = std::min(100.f, *ptrs[settingsRow_] + 5.f);
                        audio_.applyVolumes();
                        audio_.saveSettings();
                    } else if (settingsRow_ == 6) {
                        int next = (static_cast<int>(displayMode_) + 1) % 3;
                        applyDisplayMode(static_cast<DisplayMode>(next));
                    } else if (settingsRow_ == 7 && kp->code != sf::Keyboard::Key::Enter) {
                        mouseSens_ = std::min(0.40f, mouseSens_ + 0.02f);
                        saveGraphicsSettings();
                    } else if (settingsRow_ == 8) {
                        int nextQ = (static_cast<int>(graphics_.quality) + 1) % 4;
                        applyGraphicsPreset(static_cast<GraphicsQuality>(nextQ));
                        saveGraphicsSettings();
                    } else if (settingsRow_ == 9) {
                        graphics_.floorReflection = (graphics_.floorReflection + 1) % 3;
                        saveGraphicsSettings();
                    } else if (settingsRow_ == 10) {
                        graphics_.bounceLighting = !graphics_.bounceLighting;
                        saveGraphicsSettings();
                    } else if (settingsRow_ == 11) {
                        graphics_.vsync = !graphics_.vsync;
                        applySyncSettings();
                        saveGraphicsSettings();
                    } else if (settingsRow_ == 12) {
                        graphics_.showFps = !graphics_.showFps;
                        saveGraphicsSettings();
                    }
                }
            } else if (screen_ == Screen::Tutorial) {
                if (kp->code == sf::Keyboard::Key::Escape) {
                    screen_ = Screen::MainMenu;
                } else if (kp->code == sf::Keyboard::Key::Left || kp->code == sf::Keyboard::Key::A) {
                    if (tutorialPage_ > 0) --tutorialPage_;
                } else if (kp->code == sf::Keyboard::Key::Right || kp->code == sf::Keyboard::Key::D) {
                    if (tutorialPage_ < 2) ++tutorialPage_;
                }
            } else if (screen_ == Screen::Playing) {
                if (kp->code == sf::Keyboard::Key::Escape) {
                    screen_ = Screen::Paused;
                    audio_.setPaused(true);
                    setMouseLocked(false);
                } else if (kp->code == sf::Keyboard::Key::L || kp->code == sf::Keyboard::Key::Tab) {
                    setMouseLocked(!mouseLocked_);
                } else if (kp->code == sf::Keyboard::Key::F) {
                    if (flashlightCooldown_ <= 0.f) {
                        if (cameras_.isOpen()) {
                            if (!powerOutage_ && battery_ > 0.5f) {
                                bool wasCamLight = cameras_.isFlashlightOn();
                                cameras_.toggleFlashlight();
                                bool nowCamLight = cameras_.isFlashlightOn();
                                if (wasCamLight != nowCamLight) {
                                    flashlightCooldown_ = 0.22f;
                                    audio_.playFlashlightToggle(nowCamLight, 80.f);
                                }
                            }
                        } else {
                            if (!flashlightOn_ && flashlightBattery_ <= 0.5f) {
                                flashlightCooldown_ = 0.22f;
                                audio_.playFlashlightToggle(false, 65.f);
                            } else if (!(flashlightOn_ && flashlightMalfunctionTimer_ > 0.f)) {
                                flashlightOn_ = !flashlightOn_;
                                flashlightCooldown_ = 0.22f;
                                audio_.playFlashlightToggle(flashlightOn_, 85.f);
                                if (flashlightOn_) {
                                    std::uniform_real_distribution<float> dist(0.f, 1.f);
                                    if (dist(rng_) < 0.12f) {
                                        flashlightMalfunctionTimer_ = 0.65f;
                                    }
                                }
                            }
                        }
                    }
                } else if (kp->code == sf::Keyboard::Key::Space) {
                    if (powerOutage_ || cameras_.isBlackedOut()) {
                        audio_.play("cam_switch", AudioBus::SFX, 45.f, 0.7f);
                    } else {
                        bool wasOpen = cameras_.isOpen();
                        bool wasCamLight = cameras_.isFlashlightOn();
                        cameras_.toggle();
                        if (wasOpen && wasCamLight && !cameras_.isFlashlightOn()) {
                            audio_.playFlashlightToggle(false, 75.f);
                        }
                        audio_.play(wasOpen ? "cam_close" : "cam_open", AudioBus::SFX, 82.f, 1.0f);
                        audio_.setCameraAmbienceActive(cameras_.isOpen());
                        setMouseLocked(!cameras_.isOpen());
                    }
                } else if (kp->code == sf::Keyboard::Key::X) {
                    if (!powerOutage_ && cameras_.isOpen() && cameras_.getCurrentCam() == CamId::CAM_5) {
                        triggerShock();
                    }
                } else if (kp->code == sf::Keyboard::Key::V) {
                    if (!powerOutage_ && cameras_.isOpen() && cameras_.getCurrentCam() == CamId::CAM_6) {
                        if (animatronics_.triggerReverseMusicBox(audio_)) {
                            audio_.play("cam_switch", AudioBus::SFX, 65.f, 0.78f);
                        }
                    }
                } else if (kp->code == sf::Keyboard::Key::E) {
                    bool acted = false;
                    if (!cameras_.isOpen()) {
                        for (auto& fb : world_.getFlashlightBatteries()) {
                            if (!fb.collected &&
                                std::hypot(playerPos_.x - fb.x, playerPos_.y - fb.z) < 2.5f) {
                                fb.collected = true;
                                int curBars = (flashlightBattery_ <= 0.1f) ? 0
                                            : std::clamp(static_cast<int>(std::ceil(flashlightBattery_ / 25.f)), 1, 4);
                                if (curBars >= 4) {
                                    ++reserveBatteries_;
                                } else {
                                    flashlightBattery_ = 100.f;
                                    flashlightPrevBars_ = 4;
                                    flashlightDropBarIdx_ = -1;
                                    flashlightDropAnimTimer_ = 0.f;
                                    batteryAutoPending_ = false;
                                    batteryRestoreBarIdx_ = std::clamp(curBars, 0, 3);
                                    batteryRestoreAnimTimer_ = 0.65f;
                                }
                                audio_.play("cam_switch", AudioBus::SFX, 78.f, 1.45f);
                                acted = true;
                                break;
                            }
                        }
                    }
                    if (!acted && powerOutage_) {
                        for (auto& b : world_.getBatteries()) {
                            if (!b.collected && heldBatteries_ < 3 &&
                                std::hypot(playerPos_.x - b.x, playerPos_.y - b.z) < 2.6f) {
                                b.collected = true;
                                ++heldBatteries_;
                                audio_.play("cam_switch", AudioBus::SFX, 75.f, 1.35f);
                                acted = true;
                                break;
                            }
                        }
                        if (!acted && heldBatteries_ >= 3 && installedBatteries_ < 3) {
                            sf::Vector2f fb = world_.getFuseBoxPos();
                            if (std::hypot(playerPos_.x - fb.x, playerPos_.y - fb.y) < 2.9f) {
                                heldBatteries_ = 0;
                                installedBatteries_ = 3;
                                world_.clearBatteries();
                                powerOutage_ = false;
                                battery_ = 100.f;
                                audio_.setPowerOutageAudioMode(false);
                                animatronics_.setPowerOutage(false, currentNight_);
                                audio_.play("light_buzz", AudioBus::SFX, 95.f, 1.25f);
                                acted = true;
                            }
                        }
                    }

                    if (!acted && !powerOutage_ && !cameras_.isOpen()) {
                        float bestD = 1.85f;
                        int bestIdx = -1;
                        auto& doors = world_.getDoors();
                        for (size_t i = 0; i < doors.size(); ++i) {
                            sf::Vector3f ppos = world_.getDoorPanelPos(i);
                            float dist = std::hypot(playerPos_.x - ppos.x, playerPos_.y - ppos.z);
                            if (dist < bestD) {
                                bestD = dist;
                                bestIdx = static_cast<int>(i);
                            }
                        }
                        if (bestIdx >= 0) {
                            size_t dIdx = static_cast<size_t>(bestIdx);
                            auto& d = doors[dIdx];
                            if (d.state == DoorState::Open && battery_ > 1.f) {
                                d.state = DoorState::Closing;
                                d.closed = true;
                                audio_.startDoorCloseSound(dIdx, {d.x, 1.5f, d.z});
                            } else if (d.state == DoorState::Closed) {
                                d.state = DoorState::Opening;
                                audio_.startDoorOpenSound(dIdx, {d.x, 1.5f, d.z});
                            }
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
                        CamId prevCam = cameras_.getCurrentCam();
                        bool wasCamLight = cameras_.isFlashlightOn();
                        cameras_.selectCamera(static_cast<CamId>(idx));
                        if (wasCamLight && !cameras_.isFlashlightOn()) {
                            audio_.playFlashlightToggle(false, 75.f);
                        }
                        if (cameras_.getCurrentCam() != prevCam) {
                            audio_.playCamSwitch();
                        }
                    }
                }
            } else if (screen_ == Screen::Paused) {
                if (kp->code == sf::Keyboard::Key::Escape) {
                    screen_ = Screen::Playing;
                    audio_.setPaused(false);
                    setMouseLocked(!cameras_.isOpen());
                } else if (kp->code == sf::Keyboard::Key::Q) {
                    returnToMainMenu();
                }
            } else if (screen_ == Screen::GameOver) {
                if (!gameOverVoiceActive_) {
                    if (kp->code == sf::Keyboard::Key::Enter || kp->code == sf::Keyboard::Key::R) {
                        beginNightWithIntro(currentNight_, isCustomNight_);
                    } else if (kp->code == sf::Keyboard::Key::Escape) {
                        returnToMainMenu();
                    }
                }
            } else if (screen_ == Screen::NightCompleted) {
                if (kp->code == sf::Keyboard::Key::Enter || kp->code == sf::Keyboard::Key::Space) {
                    beginNightWithIntro(currentNight_ + 1, false);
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
                            if (i == 0) screen_ = Screen::PreNightIntro;
                            else if (i == 1) beginNightWithIntro(std::min(5, highestUnlockedNight_), false);
                            else if (i == 2 && highestUnlockedNight_ >= 6) beginNightWithIntro(6, false);
                            else if (i == 3 && night6Completed_) screen_ = Screen::CustomNight;
                            else if (i == 4) { tutorialPage_ = 0; screen_ = Screen::Tutorial; }
                            else if (i == 5) screen_ = Screen::Settings;
                            else if (i == 6) window_.close();
                            break;
                        }
                    }
                } else if (screen_ == Screen::PreNightIntro) {
                    if (introGoRect_.contains(uiPos)) {
                        beginNightWithIntro(1, false);
                    }
                } else if (screen_ == Screen::Tutorial) {
                    if (tutorialPage_ > 0 && tutorialPrevRect_.contains(uiPos)) {
                        --tutorialPage_;
                    } else if (tutorialPage_ < 2 && tutorialNextRect_.contains(uiPos)) {
                        ++tutorialPage_;
                    }
                } else if (screen_ == Screen::CustomNight) {
                    static constexpr std::array<std::array<int, 4>, 5> kCustomPresets = {{
                        {{12, 12,  0,  0}}, // Nightmare Duo
                        {{ 0,  8, 16, 10}}, // Ladies' Night
                        {{10,  0, 14, 18}}, // Hallway Rush
                        {{16, 16, 12,  0}}, // Silent Stalkers
                        {{20, 20, 20, 20}}  // All-Out 20/20/20/20
                    }};
                    int* vals[4] = {&customDiff_.freddy, &customDiff_.bonnie, &customDiff_.chica, &customDiff_.foxy};
                    for (size_t p = 0; p < 5; ++p) {
                        if (customPresetRects_[p].contains(uiPos)) {
                            customPresetIdx_ = static_cast<int>(p);
                            for (size_t k = 0; k < 4; ++k) {
                                *vals[k] = kCustomPresets[p][k];
                                if (*vals[k] > 0) customSavedVals_[k] = *vals[k];
                            }
                            audio_.play("cam_switch", AudioBus::SFX, 55.f, 1.15f);
                        }
                    }
                    for (size_t i = 0; i < 4; ++i) {
                        if (customToggleRects_[i].contains(uiPos)) {
                            customRow_ = static_cast<int>(i);
                            customPresetIdx_ = -1;
                            if (*vals[i] > 0) {
                                customSavedVals_[i] = *vals[i];
                                *vals[i] = 0;
                            } else {
                                *vals[i] = std::clamp(customSavedVals_[i], 1, 20);
                            }
                        } else if (customMinusRects_[i].contains(uiPos)) {
                            customRow_ = static_cast<int>(i);
                            customPresetIdx_ = -1;
                            *vals[i] = std::max(0, *vals[i] - 1);
                            if (*vals[i] > 0) customSavedVals_[i] = *vals[i];
                        } else if (customPlusRects_[i].contains(uiPos)) {
                            customRow_ = static_cast<int>(i);
                            customPresetIdx_ = -1;
                            *vals[i] = std::min(20, *vals[i] + 1);
                            if (*vals[i] > 0) customSavedVals_[i] = *vals[i];
                        }
                    }
                    if (customRandomRect_.contains(uiPos)) {
                        std::uniform_int_distribution<int> d(0, 20);
                        int sum = 0;
                        for (size_t i = 0; i < 4; ++i) {
                            *vals[i] = d(rng_);
                            sum += *vals[i];
                            if (*vals[i] > 0) customSavedVals_[i] = *vals[i];
                        }
                        if (sum == 0) *vals[0] = 5;
                        customPresetIdx_ = -1;
                        audio_.play("cam_switch", AudioBus::SFX, 55.f, 1.25f);
                    } else if (customResetRect_.contains(uiPos)) {
                        for (size_t i = 0; i < 4; ++i) {
                            *vals[i] = 0;
                        }
                        customPresetIdx_ = -1;
                        audio_.play("cam_switch", AudioBus::SFX, 55.f, 0.95f);
                    } else if (customStartRect_.contains(uiPos)) {
                        int total = customDiff_.freddy + customDiff_.bonnie + customDiff_.chica + customDiff_.foxy;
                        if (total > 0) {
                            beginNightWithIntro(6, true);
                        } else {
                            audio_.play("cam_switch", AudioBus::SFX, 45.f, 0.65f);
                        }
                    }
                } else if (screen_ == Screen::Settings) {
                    bool hitSlider = false;
                    for (size_t i = 0; i < sliderRects_.size(); ++i) {
                        sf::FloatRect hit({sliderRects_[i].position.x - 10.f, sliderRects_[i].position.y - 8.f},
                                          {sliderRects_[i].size.x + 20.f, sliderRects_[i].size.y + 16.f});
                        if (hit.contains(uiPos)) {
                            settingsRow_ = static_cast<int>(i);
                            draggingSlider_ = true;
                            updateSliderFromMouse(uiPos);
                            hitSlider = true;
                            break;
                        }
                    }
                    if (!hitSlider && uiPos.x >= 80.f && uiPos.x <= 1120.f) {
                        if (uiPos.y >= 402.f && uiPos.y < 436.f) {
                            settingsRow_ = 6;
                            applyDisplayMode(static_cast<DisplayMode>((static_cast<int>(displayMode_) + 1) % 3));
                            saveGraphicsSettings();
                        } else if (uiPos.y >= 436.f && uiPos.y < 470.f) {
                            settingsRow_ = 7;
                            mouseSens_ = (uiPos.x < 430.f) ? std::max(0.05f, mouseSens_ - 0.02f)
                                                           : std::min(0.40f, mouseSens_ + 0.02f);
                            saveGraphicsSettings();
                        } else if (uiPos.y >= 470.f && uiPos.y < 504.f) {
                            settingsRow_ = 8;
                            applyGraphicsPreset(static_cast<GraphicsQuality>((static_cast<int>(graphics_.quality) + 1) % 4));
                            saveGraphicsSettings();
                        } else if (uiPos.y >= 504.f && uiPos.y < 538.f) {
                            settingsRow_ = 9;
                            graphics_.floorReflection = (graphics_.floorReflection + 1) % 3;
                            saveGraphicsSettings();
                        } else if (uiPos.y >= 538.f && uiPos.y < 572.f) {
                            settingsRow_ = 10;
                            graphics_.bounceLighting = !graphics_.bounceLighting;
                            saveGraphicsSettings();
                        } else if (uiPos.y >= 572.f && uiPos.y < 606.f) {
                            settingsRow_ = 11;
                            graphics_.vsync = !graphics_.vsync;
                            applySyncSettings();
                            saveGraphicsSettings();
                        } else if (uiPos.y >= 606.f && uiPos.y <= 642.f) {
                            settingsRow_ = 12;
                            graphics_.showFps = !graphics_.showFps;
                            saveGraphicsSettings();
                        }
                    }
                } else if (screen_ == Screen::Playing && cameras_.isOpen()) {
                    bool shockReq = false;
                    bool reverseReq = false;
                    bool wasCamLight = cameras_.isFlashlightOn();
                    CamId prevCam = cameras_.getCurrentCam();
                    if (cameras_.handleClick(uiPos, shockReq, reverseReq)) {
                        if (shockReq) {
                            triggerShock();
                        } else if (reverseReq) {
                            if (animatronics_.triggerReverseMusicBox(audio_)) {
                                audio_.play("cam_switch", AudioBus::SFX, 65.f, 0.78f);
                            }
                        } else {
                            bool nowCamLight = cameras_.isFlashlightOn();
                            if (wasCamLight != nowCamLight) {
                                audio_.playFlashlightToggle(nowCamLight, 80.f);
                            }
                            if (cameras_.getCurrentCam() != prevCam) {
                                audio_.playCamSwitch();
                            }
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
    audio_.update(dt);
    flashlightCooldown_ = std::max(0.f, flashlightCooldown_ - dt);
    flashlightMalfunctionTimer_ = std::max(0.f, flashlightMalfunctionTimer_ - dt);

    if (screen_ == Screen::MainMenu || screen_ == Screen::PreNightIntro ||
        screen_ == Screen::Settings || screen_ == Screen::Tutorial ||
        screen_ == Screen::CustomNight) {
        audio_.ensureMenuMusicPlaying();
    }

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
                night5Completed_ = false;
                night6Completed_ = false;
                custom2020Completed_ = false;
                savedReserveBatteries_ = 0;
                reserveBatteries_ = 0;
                saveProgress();
                deleteHoldTimer_ = 0.f;
            }
        } else {
            deleteHoldTimer_ = 0.f;
        }
        return;
    }

    if (screen_ == Screen::CustomNight) {
        const int targetVals[4] = {customDiff_.freddy, customDiff_.bonnie, customDiff_.chica, customDiff_.foxy};
        float lerpA = std::min(1.f, dt * 6.5f);
        for (size_t i = 0; i < 4; ++i) {
            customSmoothLevels_[i] += (static_cast<float>(targetVals[i]) - customSmoothLevels_[i]) * lerpA;
        }
        return;
    }

    if (screen_ == Screen::NightIntro) {
        nightIntroTimer_ -= dt;
        if (nightIntroTimer_ <= 0.f) {
            startNight(pendingNight_, pendingCustom_);
        }
        return;
    }

    if (screen_ == Screen::Jumpscare) {
        audio_.updatePlayerFootsteps(false, false, false, false);
        jumpscareTimer_ -= dt;
        if (jumpscareTimer_ <= 0.f) {
            audio_.startJumpscareFadeOut(1.35f);
            screen_ = Screen::GameOver;
            setMouseLocked(false);
            std::uniform_real_distribution<float> voiceRoll(0.f, 1.f);
            if (voiceRoll(rng_) < 0.20f) {
                gameOverVoiceActive_ = audio_.playVoiceLine(killerIdx_);
            } else {
                gameOverVoiceActive_ = false;
            }
        }
        return;
    }

    if (screen_ == Screen::GameOver) {
        audio_.updatePlayerFootsteps(false, false, false, false);
        if (gameOverVoiceActive_ && !audio_.isVoiceLinePlaying()) {
            gameOverVoiceActive_ = false;
        }
        return;
    }

    if (screen_ == Screen::SixAMSequence) {
        victoryTimer_ += dt;
        if (victoryTimer_ >= kVictoryDuration) {
            if (isCustomNight_ || currentNight_ >= 5) {
                screen_ = Screen::FinalVictory;
            } else {
                screen_ = Screen::NightCompleted;
            }
        }
        return;
    }

    if (screen_ != Screen::Playing) {
        audio_.updatePlayerFootsteps(false, false, false, false);
        return;
    }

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
            float dyaw = static_cast<float>(delta.x) * mouseSens_;
            float dpitch = -static_cast<float>(delta.y) * mouseSens_;
            playerYaw_ += dyaw;
            playerPitch_ = std::clamp(playerPitch_ + dpitch, -78.f, 78.f);
            flashlightSwayYaw_   = std::clamp(flashlightSwayYaw_   - dyaw   * 0.22f, -5.5f, 5.5f);
            flashlightSwayPitch_ = std::clamp(flashlightSwayPitch_ - dpitch * 0.22f, -4.5f, 4.5f);
            sf::Mouse::setPosition(center, window_);
        }
    }

    // Unified 6-minute night clock (60s per AM: 12 AM -> 6 AM). Completely frozen when paused.
    nightElapsed_ += dt;
    currentHour_ = std::min(6, static_cast<int>(nightElapsed_ / kSecondsPerHour));
    flashlightDropAnimTimer_ = std::max(0.f, flashlightDropAnimTimer_ - dt);
    batteryRestoreAnimTimer_ = std::max(0.f, batteryRestoreAnimTimer_ - dt);

    // Periodic 180s Flashlight Battery spawn (active gameplay only; never resets on camera toggle)
    flashlightSpawnTimer_ -= dt;
    if (flashlightSpawnTimer_ <= 0.f) {
        world_.spawnFlashlightBattery(rng_, playerPos_, playerYaw_);
        flashlightSpawnTimer_ = 180.f;
    }

    bool moving = false;
    bool playerCrouching = false;
    bool playerSprinting = false;
    windingMusicBox_ = false;

    if (!cameras_.isOpen()) {
        bool crouch = sf::Keyboard::isKeyPressed(sf::Keyboard::Key::LControl) ||
                      sf::Keyboard::isKeyPressed(sf::Keyboard::Key::C);
        playerCrouching = crouch;
        bool sprint = !crouch && sf::Keyboard::isKeyPressed(sf::Keyboard::Key::LShift) && stamina_ > 5.f;
        playerSprinting = sprint;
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

        float targetBlend = moving ? 1.0f : 0.0f;
        walkBlend_ += (targetBlend - walkBlend_) * std::min(1.f, dt * 9.0f);

        if (sprint && moving) {
            stamina_ = std::max(0.f, stamina_ - 20.f * dt);
        } else {
            stamina_ = std::min(100.f, stamina_ + 15.f * dt);
        }
    } else {
        walkBlend_ = 0.f;
        if (!powerOutage_ && cameras_.getCurrentCam() == CamId::CAM_6) {
            sf::Vector2f uiPos = window_.mapPixelToCoords(sf::Mouse::getPosition(window_), uiView_);
            bool mouseWind = sf::Mouse::isButtonPressed(sf::Mouse::Button::Left) && cameras_.isWindButtonHit(uiPos);
            bool keyWind = sf::Keyboard::isKeyPressed(sf::Keyboard::Key::R);
            if (mouseWind || keyWind) {
                windingMusicBox_ = true;
                musicBox_ = std::min(100.f, musicBox_ + 36.f * dt);
            }
        }
    }

    audio_.setListener({playerPos_.x, eyeHeight_, playerPos_.y}, playerYaw_);
    audio_.updatePlayerFootsteps(!cameras_.isOpen(), moving && !cameras_.isOpen() && mouseLocked_, playerSprinting, playerCrouching);

    interactPrompt_.clear();
    if (!cameras_.isOpen()) {
        for (const auto& fb : world_.getFlashlightBatteries()) {
            if (!fb.collected && std::hypot(playerPos_.x - fb.x, playerPos_.y - fb.z) < 2.5f) {
                interactPrompt_ = "[E] PICK UP FLASHLIGHT BATTERY (" + fb.roomName + ")";
                break;
            }
        }
    }
    if (interactPrompt_.empty() && powerOutage_) {
        for (const auto& b : world_.getBatteries()) {
            if (!b.collected && heldBatteries_ < 3 &&
                std::hypot(playerPos_.x - b.x, playerPos_.y - b.z) < 2.6f) {
                interactPrompt_ = "[E] PICK UP FUSE (" + b.roomName + ")";
                break;
            }
        }
        if (interactPrompt_.empty() && installedBatteries_ < 3) {
            sf::Vector2f fb = world_.getFuseBoxPos();
            if (std::hypot(playerPos_.x - fb.x, playerPos_.y - fb.y) < 2.9f) {
                if (heldBatteries_ >= 3) {
                    interactPrompt_ = "[E] INSTALL ALL 3 FUSES & RESTORE POWER";
                } else {
                    interactPrompt_ = "NEED ALL 3 FUSES TO RESTORE POWER (" + std::to_string(heldBatteries_) + "/3)";
                }
            }
        }
    } else if (!powerOutage_ && !cameras_.isOpen()) {
        const auto& doors = world_.getDoors();
        for (size_t i = 0; i < doors.size(); ++i) {
            sf::Vector3f ppos = world_.getDoorPanelPos(i);
            if (std::hypot(playerPos_.x - ppos.x, playerPos_.y - ppos.z) <= 1.85f) {
                if (doors[i].state == DoorState::Closing) {
                    interactPrompt_ = doors[i].sideName + " CLOSING...";
                } else if (doors[i].state == DoorState::Opening) {
                    interactPrompt_ = doors[i].sideName + " OPENING...";
                } else {
                    interactPrompt_ = std::string("[E] ") + (doors[i].state == DoorState::Closed ? "OPEN " : "CLOSE ") + doors[i].sideName;
                }
                break;
            }
        }
    }

    if (!powerOutage_) {
        float drain = 0.05f;
        if (cameras_.isOpen()) {
            drain += 0.26f;
            if (cameras_.isFlashlightOn()) drain += 0.58f;
        }
        for (auto& d : world_.getDoors()) {
            if (d.closed) drain += 0.62f;
        }
        battery_ = std::max(0.f, battery_ - drain * dt);
        if (battery_ <= 0.f) {
            triggerPowerOutage();
        } else if (randomOutageScheduled_ && !randomOutageTriggered_ &&
                   nightElapsed_ >= randomOutageTriggerTime_) {
            randomOutageTriggered_ = true;
            triggerPowerOutage();
        }
    }

    world_.update(dt, static_cast<int>(animatronics_.getFoxyStage()), audio_.isDoorSoundPlaying(0), audio_.isDoorSoundPlaying(1));
    cameras_.update(dt);

    // Music Box audio is audible ONLY when security cameras are open AND CAM 6 is selected
    bool musicBoxAudible = !powerOutage_ && cameras_.isOpen() &&
                           (cameras_.getCurrentCam() == CamId::CAM_6) &&
                           (musicBox_ > 0.f);
    audio_.setMusicBoxActive(musicBoxAudible);

    // Drain Flashlight battery ONLY when Flashlight is ON during active gameplay (outside cameras)
    if (flashlightOn_ && !cameras_.isOpen()) {
        flashlightBattery_ = std::max(0.f, flashlightBattery_ - kFlashlightDrainPerSec * dt);
        int curBars = (flashlightBattery_ <= 0.1f) ? 0 : std::clamp(static_cast<int>(std::ceil(flashlightBattery_ / 25.f)), 1, 4);
        if (curBars < flashlightPrevBars_) {
            flashlightDropBarIdx_ = curBars;
            flashlightDropAnimTimer_ = 0.65f;
        }
        flashlightPrevBars_ = curBars;
        if (flashlightBattery_ <= 0.f) {
            flashlightBattery_ = 0.f;
            flashlightOn_ = false;
            audio_.playFlashlightToggle(false, 80.f);
        }
    }

    // Battery Reserve Inventory auto-use: when below full (<4 bars) and reserve > 0, wait 1.5s then flash white & restore 1 bar
    {
        int curBarsNow = (flashlightBattery_ <= 0.1f) ? 0
                       : std::clamp(static_cast<int>(std::ceil(flashlightBattery_ / 25.f)), 1, 4);
        if (reserveBatteries_ > 0 && curBarsNow < 4 && !batteryAutoPending_ && batteryRestoreAnimTimer_ <= 0.f) {
            batteryAutoPending_ = true;
            batteryAutoDelayTimer_ = kBatteryAutoUseDelay;
        }
        if (batteryAutoPending_) {
            batteryAutoDelayTimer_ -= dt;
            if (batteryAutoDelayTimer_ <= 0.f) {
                batteryAutoPending_ = false;
                if (reserveBatteries_ > 0 && flashlightBattery_ < 100.f) {
                    int oldBars = (flashlightBattery_ <= 0.1f) ? 0
                                : std::clamp(static_cast<int>(std::ceil(flashlightBattery_ / 25.f)), 1, 4);
                    --reserveBatteries_;
                    flashlightBattery_ = std::min(100.f, flashlightBattery_ + 25.0f);
                    int newBars = std::clamp(static_cast<int>(std::ceil(flashlightBattery_ / 25.f)), 1, 4);
                    flashlightPrevBars_ = newBars;
                    batteryRestoreBarIdx_ = std::clamp(oldBars, 0, 3);
                    batteryRestoreAnimTimer_ = 0.65f;
                    audio_.play("cam_switch", AudioBus::SFX, 70.f, 1.55f);
                }
            }
        }
    }

    bool effectiveFlashlight = false;
    if (flashlightOn_ && flashlightBattery_ > 0.f && !cameras_.isOpen()) {
        effectiveFlashlight = true;
        if (flashlightMalfunctionTimer_ > 0.f) {
            effectiveFlashlight = (std::sin(elapsed_ * 55.f) + std::cos(elapsed_ * 83.f)) > 0.05f;
        }
    }

    // Smooth flashlight beam intensity & hand sway spring-return
    {
        float swayDecay = std::min(1.f, dt * 11.5f);
        flashlightSwayYaw_   += (0.f - flashlightSwayYaw_)   * swayDecay;
        flashlightSwayPitch_ += (0.f - flashlightSwayPitch_) * swayDecay;

        float targetIntensity = (flashlightOn_ && flashlightBattery_ > 0.f && !cameras_.isOpen()) ? 1.0f : 0.0f;
        if (targetIntensity > 0.f) {
            if (animatronics_.isFreddyFailureWarning()) {
                // Internal 10s failure warning: erratic dimming & continuous unstable flickering (NO UI countdown)
                float prog = animatronics_.getFreddyWarningProgress();
                float erratic = 0.5f + 0.5f * std::sin(elapsed_ * (46.f + prog * 28.f)) * std::cos(elapsed_ * (31.f + prog * 19.f));
                float dimCeil = std::max(0.28f, 0.92f - prog * 0.58f);
                targetIntensity = (0.06f + 0.94f * erratic) * dimCeil;
            } else if (flashlightMalfunctionTimer_ > 0.f) {
                float w = 0.5f + 0.5f * std::sin(elapsed_ * 42.f) * std::cos(elapsed_ * 27.f);
                targetIntensity = 0.22f + 0.78f * w;
            } else if (animatronics_.isFlashlightFlickering()) {
                float w = 0.5f + 0.5f * std::sin(elapsed_ * 34.f + std::cos(elapsed_ * 19.f));
                targetIntensity = 0.28f + 0.72f * w;
            } else if (animatronics_.isOfficeLightFlickering()) {
                float w = 0.5f + 0.5f * std::sin(elapsed_ * 38.f) * std::cos(elapsed_ * 23.f);
                targetIntensity = 0.35f + 0.65f * w;
            }
        }
        float rampRate = (targetIntensity > flashlightIntensity_) ? 16.0f : 12.5f;
        flashlightIntensity_ += (targetIntensity - flashlightIntensity_) * std::min(1.f, dt * rampRate);
        if (flashlightIntensity_ < 0.004f && targetIntensity == 0.f) flashlightIntensity_ = 0.f;
    }

    AIUpdateEvents ev = animatronics_.update(
        dt,
        currentNight_,
        currentHour_,
        world_,
        playerPos_,
        playerYaw_,
        playerPitch_,
        eyeHeight_,
        effectiveFlashlight,
        playerCrouching,
        musicBox_,
        cameras_.isOpen(),
        static_cast<int>(cameras_.getCurrentCam()),
        audio_,
        rng_
    );

    const auto& dir = animatronics_.getDirector();
    const bool freddyUrgent = animatronics_.isFreddyFailureWarning();
    float hbIntensity = dir.getHeartbeatIntensity();
    float brIntensity = dir.getBreathingIntensity();
    if (freddyUrgent) {
        float prog = animatronics_.getFreddyWarningProgress();
        hbIntensity = std::max(hbIntensity, 0.78f + prog * 0.22f);
        brIntensity = std::max(brIntensity, 0.85f + prog * 0.15f);
    }
    audio_.updateHeartbeat(hbIntensity, true, freddyUrgent);
    audio_.updateTenseBreathing(brIntensity, !cameras_.isOpen() || freddyUrgent, dt, freddyUrgent);

    // Smooth horror red overlay while shining flashlight on Freddy
    {
        float targetRed = 0.f;
        if (!powerOutage_ && !cameras_.isOpen() && animatronics_.isFreddyBeingFlashed()) {
            float prog = std::clamp(animatronics_.getFreddyFlashProgress(), 0.f, 1.f);
            targetRed = 0.08f + 0.34f * prog;
        }
        float rate = (targetRed > freddyRedOverlayAlpha_) ? 5.5f : 2.0f;
        freddyRedOverlayAlpha_ += (targetRed - freddyRedOverlayAlpha_) * std::min(1.f, dt * rate);
        if (freddyRedOverlayAlpha_ < 0.002f && targetRed == 0.f) {
            freddyRedOverlayAlpha_ = 0.f;
        }
    }
    if (ev.foxyRepelledCost25 && !powerOutage_) {
        battery_ = std::max(0.f, battery_ * 0.75f);
        if (battery_ <= 0.f) {
            triggerPowerOutage();
        }
    }

    if (ev.killerModelIndex < 0 && !(powerOutage_ && playerCrouching)) {
        std::string touchName;
        int touchIdx = -1;
        if (animatronics_.resolvePlayerCollision(playerPos_, 0.36f, world_, touchName, touchIdx)) {
            ev.killerName = touchName;
            ev.killerModelIndex = touchIdx;
        }
    }

    if (ev.killerModelIndex >= 0) {
        freddyRedOverlayAlpha_ = 0.f;
        killerIdx_ = ev.killerModelIndex;
        killerName_ = ev.killerName;
        ++deathTipCount_;
        jumpscareTimer_ = kJumpscareDuration;
        screen_ = Screen::Jumpscare;
        cameras_.close();
        audio_.stopCameraAmbience();
        audio_.stopDoorSounds();
        audio_.stopLoopingEntitySounds();
        audio_.stopMusicBox();
        audio_.stopAmbient();
        audio_.playJumpscare();
        setMouseLocked(false);
        return;
    }

    if (currentHour_ >= 6) {
        audio_.stopCameraAmbience();
        audio_.stopDoorSounds();
        audio_.stopLoopingEntitySounds();
        audio_.stopMusicBox();
        audio_.stopAmbient();
        audio_.setPowerOutageAudioMode(false);
        audio_.play("win_chime", AudioBus::SFX, 95.f, 1.0f);
        if (!isCustomNight_) {
            if (currentNight_ == 5) {
                night5Completed_ = true;
            }
            if (currentNight_ < 6) {
                highestUnlockedNight_ = std::max(highestUnlockedNight_, currentNight_ + 1);
            } else if (currentNight_ == 6) {
                night6Completed_ = true;
            }
            savedReserveBatteries_ = std::clamp(reserveBatteries_, 0, 99);
            saveProgress();
        } else {
            if (customDiff_.freddy == 20 && customDiff_.bonnie == 20 &&
                customDiff_.chica == 20 && customDiff_.foxy == 20) {
                custom2020Completed_ = true;
                saveProgress();
            }
        }
        victoryTimer_ = 0.f;
        screen_ = Screen::SixAMSequence;
        setMouseLocked(false);
    }
}

void Game::render3DWorld(sf::Vector3f camPos, float camYaw, float camPitch, float fovDeg, float lightIntensity, bool cameraLightMode) {
    static bool s_logged3D = false;
    if (!s_logged3D) { logStage("Game::render3DWorld(first)"); s_logged3D = true; }
    window_.pushGLStates();
    unbindSfmlGLState();

    auto sz = window_.getSize();
    glViewport(0, 0, static_cast<GLsizei>(sz.x), static_cast<GLsizei>(sz.y));
    if (powerOutage_) {
        glClearColor(0.001f, 0.001f, 0.002f, 1.f);
    } else {
        glClearColor(0.004f, 0.004f, 0.007f, 1.f);
    }
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);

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

    if (graphics_.specularSheen) {
        GLfloat specMat[] = {0.36f, 0.36f, 0.40f, 1.f};
        glMaterialfv(GL_FRONT_AND_BACK, GL_SPECULAR, specMat);
        glMaterialf(GL_FRONT_AND_BACK, GL_SHININESS, 36.f);
    } else {
        GLfloat noSpec[] = {0.f, 0.f, 0.f, 1.f};
        glMaterialfv(GL_FRONT_AND_BACK, GL_SPECULAR, noSpec);
        glMaterialf(GL_FRONT_AND_BACK, GL_SHININESS, 0.f);
    }

    if (powerOutage_) {
        GLfloat globalAmb[] = {0.005f, 0.005f, 0.008f, 1.f};
        glLightModelfv(GL_LIGHT_MODEL_AMBIENT, globalAmb);
        GLfloat dimDiff[] = {0.010f, 0.010f, 0.015f, 1.f};
        GLfloat dimSpec[] = {0.f, 0.f, 0.f, 1.f};
        glLightfv(GL_LIGHT0, GL_DIFFUSE, dimDiff);
        glLightfv(GL_LIGHT0, GL_SPECULAR, dimSpec);
    } else {
        GLfloat globalAmb[] = {0.012f, 0.012f, 0.018f, 1.f};
        glLightModelfv(GL_LIGHT_MODEL_AMBIENT, globalAmb);
        GLfloat dimDiff[] = {0.024f, 0.024f, 0.032f, 1.f};
        GLfloat dimSpec[] = {0.f, 0.f, 0.f, 1.f};
        glLightfv(GL_LIGHT0, GL_DIFFUSE, dimDiff);
        glLightfv(GL_LIGHT0, GL_SPECULAR, dimSpec);
    }

    glEnable(GL_FOG);
    GLfloat fogColor[] = {0.004f, 0.004f, 0.008f, 1.f};
    glFogfv(GL_FOG_COLOR, fogColor);
    glFogi(GL_FOG_MODE, GL_EXP2);
    const float li = std::clamp(lightIntensity, 0.f, 1.f);
    const bool useFlashlight = (li > 0.01f);
    float fogDens = powerOutage_ ? (0.185f - 0.025f * li)
                  : (cameraLightMode ? (0.115f - 0.063f * li) : (0.145f - 0.040f * li));
    glFogf(GL_FOG_DENSITY, fogDens);

    float swayYawRad = cameraLightMode ? 0.f : (flashlightSwayYaw_ * 0.45f * (kPi / 180.f));
    float swayPitchRad = cameraLightMode ? 0.f : (flashlightSwayPitch_ * 0.45f * (kPi / 180.f));
    float breathX = cameraLightMode ? 0.f : (std::cos(elapsed_ * 1.4f) * 0.006f);
    float breathY = cameraLightMode ? 0.f : (std::sin(elapsed_ * 2.1f) * 0.005f);

    if (useFlashlight) {
        glEnable(GL_LIGHT1);
        GLfloat flPos[] = {0.14f + breathX, -0.10f + breathY, 0.f, 1.f};
        GLfloat flDir[] = {std::sin(swayYawRad), std::sin(swayPitchRad), -std::cos(swayYawRad) * std::cos(swayPitchRad)};
        GLfloat flDiff[] = {(cameraLightMode ? 1.15f : 1.28f) * li,
                            (cameraLightMode ? 1.18f : 1.18f) * li,
                            (cameraLightMode ? 1.25f : 0.98f) * li, 1.f};
        GLfloat flSpec[] = {0.9f * li, 0.9f * li, 0.85f * li, 1.f};
        glLightfv(GL_LIGHT1, GL_POSITION, flPos);
        glLightfv(GL_LIGHT1, GL_SPOT_DIRECTION, flDir);
        glLightfv(GL_LIGHT1, GL_DIFFUSE, flDiff);
        glLightfv(GL_LIGHT1, GL_SPECULAR, flSpec);
        glLightf(GL_LIGHT1, GL_SPOT_CUTOFF, cameraLightMode ? 34.0f : 31.0f);
        glLightf(GL_LIGHT1, GL_SPOT_EXPONENT, cameraLightMode ? 12.0f : 15.5f);
        glLightf(GL_LIGHT1, GL_CONSTANT_ATTENUATION, 0.28f);
        glLightf(GL_LIGHT1, GL_LINEAR_ATTENUATION, cameraLightMode ? 0.030f : 0.048f);
        glLightf(GL_LIGHT1, GL_QUADRATIC_ATTENUATION, cameraLightMode ? 0.007f : 0.011f);
    } else {
        glDisable(GL_LIGHT1);
    }

    // Smooth Ray-Style Indirect Bounce Light (GL_LIGHT2) from flashlight impact point
    bool bounceActive = false;
    sf::Vector3f bounceHit{0.f, 0.f, 0.f};
    if (useFlashlight && graphics_.bounceLighting) {
        float yr = (camYaw + (cameraLightMode ? 0.f : flashlightSwayYaw_ * 0.45f)) * (3.14159265f / 180.f);
        float pr = (camPitch + (cameraLightMode ? 0.f : flashlightSwayPitch_ * 0.45f)) * (3.14159265f / 180.f);
        sf::Vector3f rayDir{std::sin(yr) * std::cos(pr), std::sin(pr), -std::cos(yr) * std::cos(pr)};
        if (world_.raycastHit(camPos, rayDir, 15.0f, bounceHit)) {
            if (!cameraLightMode) {
                if (smoothedBounceStr_ < 0.01f) smoothedBounceHit_ = bounceHit;
                smoothedBounceHit_.x += (bounceHit.x - smoothedBounceHit_.x) * 0.24f;
                smoothedBounceHit_.y += (bounceHit.y - smoothedBounceHit_.y) * 0.24f;
                smoothedBounceHit_.z += (bounceHit.z - smoothedBounceHit_.z) * 0.24f;
                bounceHit = smoothedBounceHit_;
            }
            bounceActive = true;
        }
    }
    if (!cameraLightMode) {
        float targetBStr = bounceActive ? li : 0.f;
        smoothedBounceStr_ += (targetBStr - smoothedBounceStr_) * 0.22f;
        if (smoothedBounceStr_ > 0.01f) {
            bounceActive = true;
            bounceHit = smoothedBounceHit_;
        }
    }

    static bool s_loggedSteps = false;
    if (!s_loggedSteps) logStage("render3DWorld::flashlight");
    if (!cameraLightMode && flashlightModelLoaded_) {
        float bobY = std::sin(headBob_) * 0.008f * walkBlend_ + breathY * 0.8f;
        float bobX = std::cos(headBob_ * 0.5f) * 0.006f * walkBlend_ + breathX * 0.8f;
        glPushMatrix();
        glTranslatef(0.22f + bobX, -0.18f + bobY, -0.36f);
        glRotatef(172.f + flashlightSwayYaw_, 0.f, 1.f, 0.f);
        glRotatef(-6.f + flashlightSwayPitch_, 1.f, 0.f, 0.f);
        flashlightModel_.renderProp(1.0f);
        glPopMatrix();
    }

    glRotatef(-camPitch, 1.f, 0.f, 0.f);
    glRotatef(camYaw, 0.f, 1.f, 0.f);
    glTranslatef(-camPos.x, -camPos.y, -camPos.z);

    // Position GL_LIGHT0 in true world space (prevents camera-space wall glare when Flashlight is OFF)
    {
        GLfloat dimPos[] = {15.0f, 3.8f, 18.0f, 1.f};
        glLightfv(GL_LIGHT0, GL_POSITION, dimPos);
    }

    auto applyWorldBounceLight = [&]() {
        if (bounceActive) {
            glEnable(GL_LIGHT2);
            float baseStr = (graphics_.quality == GraphicsQuality::Ultra) ? 0.56f : 0.40f;
            float str = baseStr * (cameraLightMode ? li : smoothedBounceStr_);
            GLfloat bPos[] = {bounceHit.x, bounceHit.y, bounceHit.z, 1.f};
            GLfloat bDiff[] = {str, str * 0.93f, str * 0.80f, 1.f};
            GLfloat bSpec[] = {str * 0.45f, str * 0.42f, str * 0.36f, 1.f};
            glLightfv(GL_LIGHT2, GL_POSITION, bPos);
            glLightfv(GL_LIGHT2, GL_DIFFUSE, bDiff);
            glLightfv(GL_LIGHT2, GL_SPECULAR, bSpec);
            glLightf(GL_LIGHT2, GL_CONSTANT_ATTENUATION, 0.55f);
            glLightf(GL_LIGHT2, GL_LINEAR_ATTENUATION, 0.16f);
            glLightf(GL_LIGHT2, GL_QUADRATIC_ATTENUATION, 0.045f);
        } else {
            glDisable(GL_LIGHT2);
        }
    };

    if (!s_loggedSteps) logStage("render3DWorld::world");
    if (graphics_.floorReflection > 0) {
        // 1. Mark floor pixels in stencil buffer
        glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
        glDepthMask(GL_FALSE);
        glEnable(GL_STENCIL_TEST);
        glStencilFunc(GL_ALWAYS, 1, 0xFF);
        glStencilOp(GL_KEEP, GL_KEEP, GL_REPLACE);
        world_.renderFloorOnly(1.0f);
        glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
        glDepthMask(GL_TRUE);

        // 2. Render mirrored reflection across y=0 inside floor stencil
        glStencilFunc(GL_EQUAL, 1, 0xFF);
        glStencilOp(GL_KEEP, GL_KEEP, GL_KEEP);
        glPushMatrix();
        glScalef(1.f, -1.f, 1.f);
        glFrontFace(GL_CW);
        applyWorldBounceLight();
        world_.render3D(elapsed_, musicBox_, useFlashlight, powerOutage_, installedBatteries_, false);
        animatronics_.renderAll3D();
        glFrontFace(GL_CCW);
        glPopMatrix();
        glDisable(GL_STENCIL_TEST);

        // 3. Blend waxed floor tiles over reflection
        glEnable(GL_BLEND);
        glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        float floorAlpha = (graphics_.floorReflection >= 2) ? 0.62f : 0.78f;
        applyWorldBounceLight();
        world_.renderFloorOnly(floorAlpha);
        glDisable(GL_BLEND);

        // 4. Render normal upright scene above floor
        world_.render3D(elapsed_, musicBox_, useFlashlight, powerOutage_, installedBatteries_, false);
        if (!s_loggedSteps) logStage("render3DWorld::animatronics");
        animatronics_.renderAll3D();
    } else {
        applyWorldBounceLight();
        world_.render3D(elapsed_, musicBox_, useFlashlight, powerOutage_, installedBatteries_, true);
        if (!s_loggedSteps) logStage("render3DWorld::animatronics");
        animatronics_.renderAll3D();
    }
    glDisable(GL_LIGHT2);
    if (!s_loggedSteps) { logStage("render3DWorld::done"); s_loggedSteps = true; }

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
    glDisable(GL_COLOR_MATERIAL);
    glBindTexture(GL_TEXTURE_2D, 0);
    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();
    unbindSfmlGLState();
    window_.popGLStates();
    window_.resetGLStates();
    window_.setView(uiView_);
}

void Game::render() {
    window_.clear(sf::Color(5, 5, 8));

    if (screen_ == Screen::MainMenu) {
        renderMainMenu();
    } else if (screen_ == Screen::PreNightIntro) {
        renderPreNightIntro();
    } else if (screen_ == Screen::NightIntro) {
        renderNightIntro();
    } else if (screen_ == Screen::Settings) {
        renderSettings();
    } else if (screen_ == Screen::Tutorial) {
        renderTutorial();
    } else if (screen_ == Screen::CustomNight) {
        renderCustomNight();
    } else if (screen_ == Screen::Playing || screen_ == Screen::Paused) {
        if (cameras_.isOpen()) {
            const auto& node = cameras_.getCurrentNode();
            render3DWorld(node.pos, node.yawDeg, node.pitchDeg, 68.f, cameras_.isFlashlightOn() ? 1.0f : 0.0f, true);
            if (fontLoaded_) {
                cameras_.renderOverlay(window_, font_, musicBox_, windingMusicBox_, audio_.isReverseMusicBoxActive(), animatronics_.isChicaInKitchen(), animatronics_.isChicaReturning(), animatronics_.getChicaCurrentCamIndex(), animatronics_.getBonnieStage());
            }
        } else {
            float bobY = std::sin(headBob_) * 0.032f * walkBlend_;
            float bobX = std::cos(headBob_ * 0.5f) * 0.018f * walkBlend_;
            float rad = playerYaw_ * (kPi / 180.f);
            float sx = std::cos(rad) * bobX;
            float sz = std::sin(rad) * bobX;
            render3DWorld({playerPos_.x + sx, eyeHeight_ + bobY, playerPos_.y + sz}, playerYaw_, playerPitch_, 70.f, flashlightIntensity_, false);
            float vig = animatronics_.getDirector().getVignetteIntensity();
            if (vig > 0.02f) {
                window_.setView(uiView_);
                std::uint8_t va = static_cast<std::uint8_t>(std::clamp(vig * 155.f, 0.f, 155.f));
                sf::RectangleShape topV({1280.f, 88.f}); topV.setPosition({0.f, 0.f}); topV.setFillColor(sf::Color(4, 2, 4, va)); window_.draw(topV);
                sf::RectangleShape botV({1280.f, 88.f}); botV.setPosition({0.f, 632.f}); botV.setFillColor(sf::Color(4, 2, 4, va)); window_.draw(botV);
                sf::RectangleShape lftV({82.f, 544.f}); lftV.setPosition({0.f, 88.f}); lftV.setFillColor(sf::Color(4, 2, 4, static_cast<std::uint8_t>(va * 0.85f))); window_.draw(lftV);
                sf::RectangleShape rgtV({82.f, 544.f}); rgtV.setPosition({1198.f, 88.f}); rgtV.setFillColor(sf::Color(4, 2, 4, static_cast<std::uint8_t>(va * 0.85f))); window_.draw(rgtV);
            }
            if (freddyRedOverlayAlpha_ > 0.002f) {
                window_.setView(uiView_);
                sf::RectangleShape redOverlay({1280.f, 720.f});
                redOverlay.setFillColor(sf::Color(165, 10, 14, static_cast<std::uint8_t>(std::clamp(freddyRedOverlayAlpha_, 0.f, 0.50f) * 255.f)));
                window_.draw(redOverlay);
            }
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
        window_.pushGLStates();
        unbindSfmlGLState();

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
        unbindSfmlGLState();
        window_.popGLStates();
        window_.resetGLStates();
        window_.setView(uiView_);
    } else if (screen_ == Screen::SixAMSequence) {
        renderSixAMSequence();
    } else if (screen_ == Screen::GameOver) {
        int mins = static_cast<int>(nightElapsed_) / 60;
        int secs = static_cast<int>(nightElapsed_) % 60;
        std::ostringstream sumSs;
        std::string hrLbl = (currentHour_ == 0) ? "12 AM" : (std::to_string(currentHour_) + " AM");
        sumSs << "SURVIVED: " << mins << "m " << std::setw(2) << std::setfill('0') << secs
              << "s (" << hrLbl << ")   |   POWER: " << static_cast<int>(battery_) << "%";
        std::vector<std::string> goItems = {sumSs.str(), getDeathTip()};
        if (!gameOverVoiceActive_) {
            goItems.push_back("");
            goItems.push_back("[ENTER / R]  RETRY");
            goItems.push_back("[ESC]        MAIN MENU");
        }
        renderEndScreen("GAME OVER",
                        "KILLED BY " + killerName_ + (isCustomNight_ ? " (CUSTOM NIGHT)" : (" ON NIGHT " + std::to_string(currentNight_))),
                        goItems);
    } else if (screen_ == Screen::NightCompleted) {
        renderEndScreen("6:00 AM", "NIGHT " + std::to_string(currentNight_) + " SURVIVED",
                        {"[ENTER / SPACE]  PROCEED TO NIGHT " + std::to_string(currentNight_ + 1), "[ESC]            MAIN MENU"});
    } else if (screen_ == Screen::FinalVictory) {
        std::string title = isCustomNight_ ? "6:00 AM - CUSTOM NIGHT CLEARED!" :
                            (currentNight_ == 6 ? "6:00 AM - NIGHT 6 CLEARED!" : "6:00 AM - ALL 5 NIGHTS CLEARED!");
        std::string sub = (currentNight_ == 5 && !isCustomNight_) ? "NIGHT 6 UNLOCKED!" :
                          (currentNight_ == 6 && !isCustomNight_ ? "CUSTOM NIGHT UNLOCKED!" : "YOU SURVIVED FIVE NIGHTS AT NIGHTMARES");
        renderEndScreen(title, sub, {"PUBLISHED BY TREETIFY", "[ENTER / ESC]  RETURN TO MAIN MENU"});
    }

    if (graphics_.showFps && monoLoaded_) {
        window_.setView(uiView_);
        sf::Text fpsTxt(monoFont_, "FPS: " + std::to_string(fpsValue_), 14);
        fpsTxt.setFillColor(fpsValue_ >= 55 ? sf::Color(165, 235, 165, 220) : sf::Color(245, 200, 110, 220));
        sf::FloatRect fb = fpsTxt.getLocalBounds();
        float fy = (screen_ == Screen::Playing) ? 94.f : ((screen_ == Screen::MainMenu) ? 44.f : 16.f);
        fpsTxt.setPosition({1244.f - fb.size.x - fb.position.x, fy});
        window_.draw(fpsTxt);
    }

    window_.display();
}

void Game::renderNightIntro() {
    window_.setView(uiView_);
    sf::RectangleShape bg({1280.f, 720.f});
    bg.setFillColor(sf::Color(0, 0, 0));
    window_.draw(bg);
    if (!fontLoaded_) return;

    float t = kNightIntroDuration - nightIntroTimer_;
    float alpha = 1.f;
    if (t < 0.50f) alpha = t / 0.50f;
    else if (t > 2.30f) alpha = std::max(0.f, (kNightIntroDuration - t) / 0.70f);
    std::uint8_t a = static_cast<std::uint8_t>(std::clamp(alpha, 0.f, 1.f) * 255.f);

    sf::Text timeTxt(monoFont_, "12:00 AM", 42);
    timeTxt.setFillColor(sf::Color(245, 245, 245, a));
    sf::FloatRect tb = timeTxt.getLocalBounds();
    timeTxt.setPosition({(1280.f - tb.size.x) * 0.5f, 275.f});
    window_.draw(timeTxt);

    std::string nightLabel = pendingCustom_ ? "CUSTOM NIGHT" : ("NIGHT " + std::to_string(pendingNight_));
    sf::Text nightTxt(monoFont_, nightLabel, 46);
    nightTxt.setFillColor(sf::Color(245, 245, 245, a));
    sf::FloatRect nb = nightTxt.getLocalBounds();
    nightTxt.setPosition({(1280.f - nb.size.x) * 0.5f, 345.f});
    window_.draw(nightTxt);
}

void Game::renderSixAMSequence() {
    window_.setView(uiView_);
    sf::RectangleShape bg({1280.f, 720.f});
    bg.setFillColor(sf::Color(0, 0, 0));
    window_.draw(bg);
    if (!fontLoaded_) return;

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

    if (victoryTimer_ < 4.4f) window_.draw(t5);
    if (victoryTimer_ >= 2.2f) window_.draw(t6);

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
    if (menuBgTex_.getSize().x > 0 && menuBgTex_.getSize().y > 0) {
        sf::Sprite bg(menuBgTex_);
        bg.setScale({1280.f / static_cast<float>(menuBgTex_.getSize().x), 720.f / static_cast<float>(menuBgTex_.getSize().y)});
        window_.draw(bg);
    }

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

    // Main Menu 3-Star Award Display (Night 5, Night 6, Custom Night 20/20/20/20)
    {
        auto drawStar = [&](sf::Vector2f center, float outerR, bool earned) {
            constexpr float kPi = 3.14159265f;
            float innerR = outerR * 0.42f;
            sf::ConvexShape star(10);
            for (int k = 0; k < 10; ++k) {
                float r = (k % 2 == 0) ? outerR : innerR;
                float ang = -kPi * 0.5f + static_cast<float>(k) * (kPi / 5.f);
                star.setPoint(static_cast<size_t>(k), {center.x + std::cos(ang) * r, center.y + std::sin(ang) * r});
            }
            if (earned) {
                star.setFillColor(sf::Color(250, 250, 255));
                star.setOutlineThickness(1.5f);
                star.setOutlineColor(sf::Color(255, 225, 165));
            } else {
                star.setFillColor(sf::Color(25, 15, 18, 95));
                star.setOutlineThickness(1.2f);
                star.setOutlineColor(sf::Color(115, 45, 45, 130));
            }
            window_.draw(star);
        };
        drawStar({582.f, 248.f}, 18.f, night5Completed_);
        drawStar({640.f, 248.f}, 18.f, night6Completed_);
        drawStar({698.f, 248.f}, 18.f, custom2020Completed_);
    }

    const std::array<std::string, 7> labels = {
        "NEW GAME",
        "CONTINUE  (NIGHT " + std::to_string(std::min(5, highestUnlockedNight_)) + ")",
        highestUnlockedNight_ >= 6 ? "NIGHT 6" : "NIGHT 6  [LOCKED]",
        night6Completed_ ? "CUSTOM NIGHT" : "CUSTOM NIGHT  [LOCKED]",
        "TUTORIAL",
        "SETTINGS",
        "QUIT"
    };
    for (size_t i = 0; i < labels.size(); ++i) {
        bool sel = (static_cast<int>(i) == menuIdx_);
        bool locked = (i == 2 && highestUnlockedNight_ < 6) || (i == 3 && !night6Completed_);
        sf::Text item(font_, (sel ? "> " : "  ") + labels[i], 26);
        if (locked) {
            item.setFillColor(sel ? sf::Color(120, 70, 70) : sf::Color(90, 45, 45));
        } else {
            item.setFillColor(sel ? sf::Color(255, 55, 55) : sf::Color(185, 28, 28));
        }
        sf::FloatRect ib = item.getLocalBounds();
        item.setPosition({(1280.f - ib.size.x) * 0.5f, 296.f + static_cast<float>(i) * 44.f});
        window_.draw(item);
    }

    sf::Text ver(monoFont_, "vBETA5", 16);
    ver.setStyle(sf::Text::Bold);
    ver.setFillColor(sf::Color(225, 225, 232));
    ver.setPosition({28.f, 682.f});
    window_.draw(ver);

    sf::Text dispTag(monoFont_, "[F11] " + getDisplayModeLabel(), 14);
    dispTag.setFillColor(sf::Color(165, 165, 175, 190));
    sf::FloatRect dtb = dispTag.getLocalBounds();
    dispTag.setPosition({1252.f - dtb.size.x, 22.f});
    window_.draw(dispTag);

    sf::Text delHint(monoFont_, deleteHoldTimer_ > 0.f ? "ERASING SAVE DATA..." : "Hold DELETE to erase save data", 14);
    delHint.setFillColor(sf::Color(195, 45, 45));
    sf::FloatRect db = delHint.getLocalBounds();
    delHint.setPosition({(1280.f - db.size.x) * 0.5f, 684.f});
    window_.draw(delHint);

    sf::Text pub(monoFont_, "Copyright (c) 2015-2026 treetify", 14);
    pub.setFillColor(sf::Color(205, 205, 212));
    sf::FloatRect pb = pub.getLocalBounds();
    pub.setPosition({1254.f - pb.size.x, 684.f});
    window_.draw(pub);
}

void Game::renderPreNightIntro() {
    window_.setView(uiView_);
    sf::RectangleShape bg({1280.f, 720.f});
    bg.setFillColor(sf::Color(0, 0, 0));
    window_.draw(bg);
    if (!fontLoaded_) return;

    const std::array<std::string, 6> leftCol = {
        "W / A / S / D - Move",
        "SHIFT - Sprint",
        "C / CTRL - Crouch",
        "E - Doors (Panel) / Pick Up Battery & Fuse",
        "F - Flashlight ON / OFF",
        "MOUSE - Look Around"
    };
    const std::array<std::string, 6> rightCol = {
        "SPACE - Monitor / Cameras",
        "X - Shock Bonnie (CAM 5)",
        "R / V - Wind / Reverse Music Box (CAM 6)",
        "1-9, 0 / CLICK MAP - Switch Cameras (CAM 1A-11)",
        "L / TAB - Lock / Unlock Aim",
        "ESC - Pause / Return to Menu"
    };

    for (size_t i = 0; i < leftCol.size(); ++i) {
        sf::Text t(font_, leftCol[i], 21);
        t.setFillColor(sf::Color(245, 245, 245));
        t.setPosition({120.f, 72.f + static_cast<float>(i) * 40.f});
        window_.draw(t);
    }
    for (size_t i = 0; i < rightCol.size(); ++i) {
        sf::Text t(font_, rightCol[i], 21);
        t.setFillColor(sf::Color(245, 245, 245));
        t.setPosition({710.f, 72.f + static_cast<float>(i) * 40.f});
        window_.draw(t);
    }

    const float kx = 365.f;
    const float ky = 420.f;
    sf::RectangleShape kbFrame({550.f, 225.f});
    kbFrame.setPosition({kx - 14.f, ky - 14.f});
    kbFrame.setFillColor(sf::Color(18, 18, 22));
    kbFrame.setOutlineThickness(2.f);
    kbFrame.setOutlineColor(sf::Color(120, 120, 130));
    window_.draw(kbFrame);

    auto drawKey = [&](float x, float y, float w, float h, const std::string& label, bool active) {
        sf::RectangleShape key({w, h});
        key.setPosition({x, y});
        key.setFillColor(active ? sf::Color(235, 190, 55) : sf::Color(35, 35, 40));
        key.setOutlineThickness(1.5f);
        key.setOutlineColor(active ? sf::Color(255, 235, 135) : sf::Color(110, 110, 120));
        window_.draw(key);

        sf::Text kt(monoFont_, label, label.size() > 2 ? 10u : 13u);
        kt.setFillColor(active ? sf::Color(20, 16, 10) : sf::Color(225, 225, 230));
        sf::FloatRect kb = kt.getLocalBounds();
        kt.setPosition({x + (w - kb.size.x) * 0.5f, y + (h - kb.size.y) * 0.5f - 3.f});
        window_.draw(kt);
    };

    drawKey(kx, ky, 46.f, 34.f, "ESC", true);
    for (int i = 1; i <= 9; ++i) {
        drawKey(kx + 54.f + static_cast<float>(i - 1) * 40.f, ky, 34.f, 34.f, std::to_string(i), true);
    }
    drawKey(kx + 414.f, ky, 34.f, 34.f, "0", true);
    drawKey(kx + 454.f, ky, 68.f, 34.f, "BKSP", false);

    drawKey(kx, ky + 42.f, 52.f, 36.f, "TAB", true);
    const std::array<std::pair<std::string, bool>, 10> r1 = {{
        {"Q", false}, {"W", true}, {"E", true}, {"R", true}, {"T", false},
        {"Y", false}, {"U", false}, {"I", false}, {"O", false}, {"P", false}
    }};
    for (size_t i = 0; i < r1.size(); ++i) {
        drawKey(kx + 58.f + static_cast<float>(i) * 42.f, ky + 42.f, 36.f, 36.f, r1[i].first, r1[i].second);
    }

    drawKey(kx, ky + 84.f, 64.f, 36.f, "CAPS", false);
    const std::array<std::pair<std::string, bool>, 9> r2 = {{
        {"A", true}, {"S", true}, {"D", true}, {"F", true}, {"G", false},
        {"H", false}, {"J", false}, {"K", false}, {"L", true}
    }};
    for (size_t i = 0; i < r2.size(); ++i) {
        drawKey(kx + 70.f + static_cast<float>(i) * 42.f, ky + 84.f, 36.f, 36.f, r2[i].first, r2[i].second);
    }

    drawKey(kx, ky + 126.f, 82.f, 36.f, "SHIFT", true);
    const std::array<std::pair<std::string, bool>, 7> r3 = {{
        {"Z", false}, {"X", true}, {"C", true}, {"V", true}, {"B", false}, {"N", false}, {"M", false}
    }};
    for (size_t i = 0; i < r3.size(); ++i) {
        drawKey(kx + 88.f + static_cast<float>(i) * 42.f, ky + 126.f, 36.f, 36.f, r3[i].first, r3[i].second);
    }

    drawKey(kx, ky + 168.f, 58.f, 34.f, "CTRL", true);
    drawKey(kx + 64.f, ky + 168.f, 48.f, 34.f, "ALT", false);
    drawKey(kx + 118.f, ky + 168.f, 250.f, 34.f, "SPACE", true);

    sf::RectangleShape goBtn(introGoRect_.size);
    goBtn.setPosition(introGoRect_.position);
    goBtn.setFillColor(sf::Color(55, 135, 35));
    goBtn.setOutlineThickness(2.5f);
    goBtn.setOutlineColor(sf::Color(225, 245, 220));
    window_.draw(goBtn);

    sf::Text goTxt(font_, "GO !", 44);
    goTxt.setFillColor(sf::Color(255, 255, 255));
    sf::FloatRect gb = goTxt.getLocalBounds();
    goTxt.setPosition({introGoRect_.position.x + (introGoRect_.size.x - gb.size.x) * 0.5f,
                       introGoRect_.position.y + (introGoRect_.size.y - gb.size.y) * 0.5f - 8.f});
    window_.draw(goTxt);
}

void Game::renderSettings() {
    window_.setView(uiView_);
    sf::RectangleShape bg({1280.f, 720.f});
    bg.setFillColor(sf::Color(12, 6, 8));
    window_.draw(bg);
    if (!fontLoaded_) return;

    sf::Text title(font_, "SETTINGS  |  AUDIO, DISPLAY & GRAPHICS", 36);
    title.setFillColor(sf::Color(240, 220, 220));
    title.setPosition({95.f, 52.f});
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
        float y = 145.f + static_cast<float>(i) * 44.f;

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
        sf::Text dm(monoFont_, std::string(sel ? "> " : "  ") + "DISPLAY MODE [F11]  :  " + getDisplayModeLabel(), 17);
        dm.setFillColor(sel ? sf::Color(255, 210, 120) : sf::Color(205, 200, 205));
        dm.setPosition({95.f, 408.f});
        window_.draw(dm);
    }
    {
        bool sel = (settingsRow_ == 7);
        std::ostringstream ss;
        ss << std::fixed << std::setprecision(2) << mouseSens_;
        sf::Text ms(monoFont_, std::string(sel ? "> " : "  ") + "MOUSE SENSITIVITY   :  " + ss.str(), 17);
        ms.setFillColor(sel ? sf::Color(255, 210, 120) : sf::Color(205, 200, 205));
        ms.setPosition({95.f, 442.f});
        window_.draw(ms);
    }
    {
        bool sel = (settingsRow_ == 8);
        sf::Text gq(monoFont_, std::string(sel ? "> " : "  ") + "GRAPHICS QUALITY    :  " + getGraphicsQualityLabel(), 17);
        gq.setFillColor(sel ? sf::Color(255, 210, 120) : sf::Color(205, 200, 205));
        gq.setPosition({95.f, 476.f});
        window_.draw(gq);
    }
    {
        bool sel = (settingsRow_ == 9);
        sf::Text rf(monoFont_, std::string(sel ? "> " : "  ") + "FLOOR REFLECTION    :  " + getReflectionLabel(), 17);
        rf.setFillColor(sel ? sf::Color(255, 210, 120) : sf::Color(205, 200, 205));
        rf.setPosition({95.f, 510.f});
        window_.draw(rf);
    }
    {
        bool sel = (settingsRow_ == 10);
        sf::Text bl(monoFont_, std::string(sel ? "> " : "  ") + "RAY BOUNCE LIGHT    :  " + (graphics_.bounceLighting ? "ON" : "OFF"), 17);
        bl.setFillColor(sel ? sf::Color(255, 210, 120) : sf::Color(205, 200, 205));
        bl.setPosition({95.f, 544.f});
        window_.draw(bl);
    }
    {
        bool sel = (settingsRow_ == 11);
        sf::Text vs(monoFont_, std::string(sel ? "> " : "  ") + "V-SYNC              :  " + (graphics_.vsync ? "ON" : "OFF"), 17);
        vs.setFillColor(sel ? sf::Color(255, 210, 120) : sf::Color(205, 200, 205));
        vs.setPosition({95.f, 578.f});
        window_.draw(vs);
    }
    {
        bool sel = (settingsRow_ == 12);
        sf::Text fc(monoFont_, std::string(sel ? "> " : "  ") + "FPS COUNTER         :  " + (graphics_.showFps ? "ON" : "OFF"), 17);
        fc.setFillColor(sel ? sf::Color(255, 210, 120) : sf::Color(205, 200, 205));
        fc.setPosition({95.f, 612.f});
        window_.draw(fc);
    }

    sf::Text hint(monoFont_, "[UP/DOWN] SELECT   |   [LEFT/RIGHT or DRAG SLIDER] ADJUST   |   [ESC] SAVE & BACK", 16);
    hint.setFillColor(sf::Color(170, 160, 165));
    hint.setPosition({95.f, 660.f});
    window_.draw(hint);
}

void Game::renderTutorial() {
    window_.setView(uiView_);
    sf::RectangleShape bg({1280.f, 720.f});
    bg.setFillColor(sf::Color(10, 8, 12));
    window_.draw(bg);
    if (!fontLoaded_) return;

    sf::Text title(font_, "SURVIVAL TUTORIAL  |  PAGE " + std::to_string(tutorialPage_ + 1) + "/3", 36);
    title.setFillColor(sf::Color(240, 220, 220));
    title.setPosition({95.f, 62.f});
    window_.draw(title);

    sf::RectangleShape card({1090.f, 430.f});
    card.setPosition({95.f, 135.f});
    card.setFillColor(sf::Color(20, 14, 18));
    card.setOutlineThickness(2.f);
    card.setOutlineColor(sf::Color(145, 55, 55));
    window_.draw(card);

    std::string heading;
    std::string body;
    if (tutorialPage_ == 0) {
        heading = "POWER, FLASHLIGHT & BLACKOUT RECOVERY";
        body =
            "- Doors (press [E] near a door's wall button) and Cameras ([SPACE]) consume Power.\n"
            "- Flashlight ([F]) uses a 4-bar battery (100%). Spare batteries spawn every 3m ([E]).\n"
            "- If Office Power reaches 0% (or a rare outage occurs), Doors open & Cameras fail,\n"
            "  and ALL FOUR animatronics patrol slowly in Hunt Mode. Crouch ([C]) to stay hidden;\n"
            "  if an animatronic spots your flashlight, turn it OFF within 2.0 seconds!\n"
            "- To restore power during a Blackout:\n"
            "  1. Explore the pizzeria to collect all 3 Fuses ([E] near glowing fuses).\n"
            "  2. Bring all 3 Fuses to the Fuse Box in the Power Room and press [E].";
    } else if (tutorialPage_ == 1) {
        heading = "NIGHTMARE FREDDY  &  WITHERED BONNIE";
        body =
            "- NIGHTMARE FREDDY:\n"
            "  Hunts unpredictably across the pizzeria each AM using multiple tactics\n"
            "  (doors, stalking, flanking, or ambushes). Listen for Freddles audio and shine\n"
            "  your flashlight onto his face for 3.0s before your flashlight begins to fail.\n\n"
            "- WITHERED BONNIE:\n"
            "  Progresses through 4 stages in Backstage (CAM 5). When he reaches Stage 4 and\n"
            "  your flashlight begins flickering, switch to CAM 5 and press [X] or click SHOCK.\n"
            "  Warning: Shocking him too early triggers an immediate jumpscare.";
    } else {
        heading = "NIGHTMARE CHICA  &  NIGHTMARE FOXY";
        body =
            "- NIGHTMARE CHICA:\n"
            "  Wind the Music Box on CAM 6 ([R]) or use [V] REVERSE MUSIC BOX to recall her.\n"
            "  Chica roams the pizzeria. If you shine your flashlight on her, you have 2.0s to\n"
            "  turn it off before she charges! Closing the Right Door against her triggers a\n"
            "  Cupcake escape inside the Office - do not rely on the Right Door to block Chica.\n\n"
            "- NIGHTMARE FOXY:\n"
            "  Opens Pirate Cove curtains (CAM 1C) across 3 stages, then sprints down the West Hall.\n"
            "  Shut the Left Door ([E] at the door button) before he arrives! If he slips inside,\n"
            "  shine your flashlight on him for 3.0s to repel him (costs 25% of current power).";
    }

    sf::Text hTxt(font_, heading, 25);
    hTxt.setFillColor(sf::Color(255, 95, 95));
    hTxt.setPosition({128.f, 165.f});
    window_.draw(hTxt);

    sf::Text bTxt(monoFont_, body, 17);
    bTxt.setLineSpacing(1.42f);
    bTxt.setFillColor(sf::Color(225, 222, 228));
    bTxt.setPosition({128.f, 225.f});
    window_.draw(bTxt);

    auto drawTutorialBtn = [&](const sf::FloatRect& r, const std::string& label, bool enabled) {
        sf::RectangleShape btn(r.size);
        btn.setPosition(r.position);
        btn.setFillColor(enabled ? sf::Color(38, 22, 26) : sf::Color(18, 16, 20));
        btn.setOutlineThickness(2.f);
        btn.setOutlineColor(enabled ? sf::Color(200, 85, 85) : sf::Color(65, 60, 70));
        window_.draw(btn);

        sf::Text lbl(monoFont_, label, 18);
        lbl.setFillColor(enabled ? sf::Color(245, 235, 235) : sf::Color(95, 90, 100));
        sf::FloatRect lb = lbl.getLocalBounds();
        lbl.setPosition({r.position.x + (r.size.x - lb.size.x) * 0.5f - lb.position.x,
                         r.position.y + (r.size.y - lb.size.y) * 0.5f - lb.position.y});
        window_.draw(lbl);
    };
    drawTutorialBtn(tutorialPrevRect_, "<  PREV", tutorialPage_ > 0);
    drawTutorialBtn(tutorialNextRect_, "NEXT  >", tutorialPage_ < 2);

    sf::Text nav(monoFont_, "[LEFT / RIGHT] SWITCH PAGE   |   [ESC] BACK TO MAIN MENU", 16);
    nav.setFillColor(sf::Color(180, 170, 175));
    sf::FloatRect nb = nav.getLocalBounds();
    nav.setPosition({(1280.f - nb.size.x) * 0.5f - nb.position.x, 610.f});
    window_.draw(nav);
}

void Game::renderCustomNight() {
    window_.setView(uiView_);
    sf::RectangleShape bg({1280.f, 720.f});
    bg.setFillColor(sf::Color(4, 4, 6));
    window_.draw(bg);
    if (!fontLoaded_) return;

    // Classic centered horror title matching reference layout
    sf::Text title(monoFont_, "Customize Night", 42);
    title.setStyle(sf::Text::Bold);
    title.setFillColor(sf::Color(242, 242, 246));
    sf::FloatRect tbTitle = title.getLocalBounds();
    title.setPosition({(1280.f - tbTitle.size.x) * 0.5f - tbTitle.position.x, 22.f});
    window_.draw(title);

    // Compact Presets bar below title
    const std::array<std::string, 5> presetNames = {
        "NIGHTMARE DUO", "LADIES' NIGHT", "HALLWAY RUSH", "SILENT STALKERS", "ALL-OUT 20/20"
    };
    const std::array<std::string, 5> presetSub = {
        "12/12/0/0", "0/8/16/10", "10/0/14/18", "16/16/12/0", "20/20/20/20"
    };
    for (size_t p = 0; p < 5; ++p) {
        bool activeP = (customPresetIdx_ == static_cast<int>(p));
        sf::RectangleShape pb(customPresetRects_[p].size);
        pb.setPosition(customPresetRects_[p].position);
        pb.setFillColor(activeP ? sf::Color(92, 18, 22) : sf::Color(16, 14, 18));
        pb.setOutlineThickness(activeP ? 2.f : 1.f);
        pb.setOutlineColor(activeP ? sf::Color(235, 100, 95) : sf::Color(85, 65, 70));
        window_.draw(pb);

        sf::Text pt(monoFont_, presetNames[p], 12);
        pt.setFillColor(activeP ? sf::Color(255, 240, 210) : sf::Color(210, 208, 215));
        sf::FloatRect ptb = pt.getLocalBounds();
        pt.setPosition({customPresetRects_[p].position.x + (customPresetRects_[p].size.x - ptb.size.x) * 0.5f - ptb.position.x,
                        customPresetRects_[p].position.y + 4.f});
        window_.draw(pt);

        sf::Text ps(monoFont_, presetSub[p], 11);
        ps.setFillColor(sf::Color(150, 145, 155));
        sf::FloatRect psb = ps.getLocalBounds();
        ps.setPosition({customPresetRects_[p].position.x + (customPresetRects_[p].size.x - psb.size.x) * 0.5f - psb.position.x,
                        customPresetRects_[p].position.y + 21.f});
        window_.draw(ps);
    }

    const std::array<std::string, 4> names = {"Freddy", "Bonnie", "Chica", "Foxy"};
    const std::array<int, 4> vals = {customDiff_.freddy, customDiff_.bonnie, customDiff_.chica, customDiff_.foxy};

    // Draw character names & portrait backdrops before 3D OpenGL pass
    for (size_t i = 0; i < 4; ++i) {
        const auto& r = customPortraitRects_[i];
        sf::Text nm(monoFont_, names[i], 28);
        nm.setStyle(sf::Text::Bold);
        nm.setFillColor(vals[i] == 0 ? sf::Color(135, 130, 140) : sf::Color(242, 242, 248));
        sf::FloatRect nb = nm.getLocalBounds();
        nm.setPosition({r.position.x + (r.size.x - nb.size.x) * 0.5f - nb.position.x, 144.f});
        window_.draw(nm);

        sf::RectangleShape cardBg(r.size);
        cardBg.setPosition(r.position);
        cardBg.setFillColor(sf::Color(12, 10, 14));
        window_.draw(cardBg);
    }

    // Render live 3D animatronic models inside the 4 portrait viewports reacting to AI Level (0..20)
    window_.pushGLStates();
    glEnable(GL_DEPTH_TEST);
    glEnable(GL_SCISSOR_TEST);
    glEnable(GL_LIGHTING);
    glEnable(GL_COLOR_MATERIAL);
    glColorMaterial(GL_FRONT_AND_BACK, GL_AMBIENT_AND_DIFFUSE);
    glEnable(GL_LIGHT0);
    glEnable(GL_LIGHT1);
    glDisable(GL_FOG);
    glShadeModel(GL_SMOOTH);

    const sf::Vector2u winSz = window_.getSize();
    for (size_t i = 0; i < 4; ++i) {
        const auto& r = customPortraitRects_[i];
        sf::Vector2i pMin = window_.mapCoordsToPixel(r.position, uiView_);
        sf::Vector2i pMax = window_.mapCoordsToPixel({r.position.x + r.size.x, r.position.y + r.size.y}, uiView_);
        int vx = std::max(0, pMin.x);
        int vw = std::max(1, pMax.x - pMin.x);
        int vh = std::max(1, pMax.y - pMin.y);
        int vy = std::max(0, static_cast<int>(winSz.y) - pMax.y);

        glViewport(vx, vy, vw, vh);
        glScissor(vx, vy, vw, vh);

        float threat = std::clamp(customSmoothLevels_[i] / 20.f, 0.f, 1.f);
        glClearColor(0.035f + threat * 0.055f, 0.025f, 0.035f, 1.f);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

        glMatrixMode(GL_PROJECTION);
        glLoadIdentity();
        setPerspective(38.0f, static_cast<float>(vw) / static_cast<float>(vh), 0.1f, 20.0f);

        glMatrixMode(GL_MODELVIEW);
        glLoadIdentity();
        glTranslatef(0.f, -0.05f, -1.32f);

        GLfloat globAmb[] = {0.16f + threat * 0.06f, 0.14f, 0.16f, 1.f};
        glLightModelfv(GL_LIGHT_MODEL_AMBIENT, globAmb);

        GLfloat keyPos[]  = {0.8f, 1.2f, 2.2f, 0.f};
        GLfloat keyDiff[] = {0.72f + threat * 0.14f, 0.68f, 0.66f, 1.f};
        GLfloat keySpec[] = {0.25f, 0.24f, 0.24f, 1.f};
        glLightfv(GL_LIGHT0, GL_POSITION, keyPos);
        glLightfv(GL_LIGHT0, GL_DIFFUSE, keyDiff);
        glLightfv(GL_LIGHT0, GL_SPECULAR, keySpec);

        GLfloat rimPos[]  = {-1.4f, 0.6f, -0.8f, 0.f};
        GLfloat rimDiff[] = {0.22f + threat * 0.72f, 0.06f, 0.07f, 1.f};
        GLfloat rimSpec[] = {0.1f, 0.02f, 0.02f, 1.f};
        glLightfv(GL_LIGHT1, GL_POSITION, rimPos);
        glLightfv(GL_LIGHT1, GL_DIFFUSE, rimDiff);
        glLightfv(GL_LIGHT1, GL_SPECULAR, rimSpec);

        animatronics_.renderCustomNightPortrait(static_cast<int>(i), customSmoothLevels_[i], elapsed_);
    }

    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_LIGHT1);
    glDisable(GL_LIGHT0);
    glDisable(GL_LIGHTING);
    glDisable(GL_DEPTH_TEST);
    glViewport(0, 0, static_cast<GLsizei>(winSz.x), static_cast<GLsizei>(winSz.y));
    window_.popGLStates();

    // Draw crisp portrait borders & A.I. Level < N > controls below each portrait
    window_.setView(uiView_);
    for (size_t i = 0; i < 4; ++i) {
        const auto& r = customPortraitRects_[i];
        bool sel = (customRow_ == static_cast<int>(i));
        int v = vals[i];
        float threat = static_cast<float>(v) / 20.f;

        sf::RectangleShape border(r.size);
        border.setPosition(r.position);
        border.setFillColor(sf::Color::Transparent);
        border.setOutlineThickness(sel ? 2.5f : 1.5f);
        border.setOutlineColor(sel ? sf::Color(255, 195, 110)
                                   : sf::Color(static_cast<std::uint8_t>(95 + threat * 145),
                                               static_cast<std::uint8_t>(85 - threat * 45),
                                               static_cast<std::uint8_t>(95 - threat * 50)));
        window_.draw(border);

        sf::Text aiLbl(monoFont_, "A.I. Level", 21);
        aiLbl.setFillColor(sf::Color(228, 228, 232));
        sf::FloatRect alb = aiLbl.getLocalBounds();
        aiLbl.setPosition({r.position.x + (r.size.x - alb.size.x) * 0.5f - alb.position.x, 444.f});
        window_.draw(aiLbl);

        sf::RectangleShape mBtn(customMinusRects_[i].size);
        mBtn.setPosition(customMinusRects_[i].position);
        mBtn.setFillColor(sf::Color(30, 30, 34));
        mBtn.setOutlineThickness(1.5f);
        mBtn.setOutlineColor(sf::Color(145, 145, 155));
        window_.draw(mBtn);
        sf::Text mTxt(monoFont_, "<", 26);
        mTxt.setStyle(sf::Text::Bold);
        mTxt.setFillColor(sf::Color(245, 245, 248));
        sf::FloatRect mb = mTxt.getLocalBounds();
        mTxt.setPosition({customMinusRects_[i].position.x + (customMinusRects_[i].size.x - mb.size.x) * 0.5f - mb.position.x,
                          customMinusRects_[i].position.y + (customMinusRects_[i].size.y - mb.size.y) * 0.5f - mb.position.y - 2.f});
        window_.draw(mTxt);

        sf::Text vTxt(monoFont_, std::to_string(v), 34);
        vTxt.setStyle(sf::Text::Bold);
        vTxt.setFillColor(v == 0 ? sf::Color(150, 150, 160) : (v >= 16 ? sf::Color(255, 85, 80) : sf::Color(248, 248, 250)));
        sf::FloatRect vb = vTxt.getLocalBounds();
        vTxt.setPosition({r.position.x + (r.size.x - vb.size.x) * 0.5f - vb.position.x, 480.f});
        window_.draw(vTxt);

        sf::RectangleShape pBtn(customPlusRects_[i].size);
        pBtn.setPosition(customPlusRects_[i].position);
        pBtn.setFillColor(sf::Color(30, 30, 34));
        pBtn.setOutlineThickness(1.5f);
        pBtn.setOutlineColor(sf::Color(145, 145, 155));
        window_.draw(pBtn);
        sf::Text pTxt(monoFont_, ">", 26);
        pTxt.setStyle(sf::Text::Bold);
        pTxt.setFillColor(sf::Color(245, 245, 248));
        sf::FloatRect pb = pTxt.getLocalBounds();
        pTxt.setPosition({customPlusRects_[i].position.x + (customPlusRects_[i].size.x - pb.size.x) * 0.5f - pb.position.x,
                          customPlusRects_[i].position.y + (customPlusRects_[i].size.y - pb.size.y) * 0.5f - pb.position.y - 2.f});
        window_.draw(pTxt);

        const char* tier = (v == 0) ? "INACTIVE"
                         : (v <= 5) ? "VERY EASY"
                         : (v <= 10) ? "MODERATE"
                         : (v <= 15) ? "HARD"
                         : (v <= 19) ? "HOSTILE" : "MAX THREAT";
        sf::Text tLbl(monoFont_, tier, 13);
        tLbl.setFillColor(v == 0 ? sf::Color(105, 105, 115) : (v >= 16 ? sf::Color(235, 90, 85) : sf::Color(175, 170, 180)));
        sf::FloatRect tlb = tLbl.getLocalBounds();
        tLbl.setPosition({r.position.x + (r.size.x - tlb.size.x) * 0.5f - tlb.position.x, 536.f});
        window_.draw(tLbl);
    }

    // Bottom-left difficulty legend (matching classic FNAF reference)
    sf::Text legend(monoFont_, "(0)off  (1-5)easy  (6-10)med  (11-15)hard  (16-20)extreme", 15);
    legend.setFillColor(sf::Color(215, 215, 222));
    legend.setPosition({96.f, 628.f});
    window_.draw(legend);

    // Bottom-right RANDOM, RESET, and classic READY button
    int totalDiff = vals[0] + vals[1] + vals[2] + vals[3];
    bool canStart = (totalDiff > 0);

    auto drawActionBtn = [&](const sf::FloatRect& r, const std::string& label, sf::Color fill, sf::Color outline, unsigned int sz) {
        sf::RectangleShape b(r.size);
        b.setPosition(r.position);
        b.setFillColor(fill);
        b.setOutlineThickness(2.f);
        b.setOutlineColor(outline);
        window_.draw(b);
        sf::Text t(monoFont_, label, sz);
        t.setStyle(sf::Text::Bold);
        t.setFillColor(sf::Color(246, 246, 250));
        sf::FloatRect tb = t.getLocalBounds();
        t.setPosition({r.position.x + (r.size.x - tb.size.x) * 0.5f - tb.position.x,
                       r.position.y + (r.size.y - tb.size.y) * 0.5f - tb.position.y - 2.f});
        window_.draw(t);
    };

    drawActionBtn(customRandomRect_, "RANDOM", sf::Color(32, 28, 44), sf::Color(135, 125, 175), 16);
    drawActionBtn(customResetRect_,  "RESET",  sf::Color(36, 26, 28), sf::Color(145, 110, 115), 16);
    drawActionBtn(customStartRect_,
                  canStart ? "READY" : "SET AI > 0",
                  canStart ? sf::Color(95, 95, 102) : sf::Color(34, 30, 34),
                  canStart ? sf::Color(230, 230, 236) : sf::Color(90, 80, 85),
                  canStart ? 28u : 17u);

    sf::Text hint(monoFont_, "[CLICK PORTRAIT] ON/OFF  |  [LEFT/RIGHT or </>] ADJUST  |  [ENTER] READY  |  [ESC] BACK", 13);
    hint.setFillColor(sf::Color(135, 130, 140));
    hint.setPosition({96.f, 680.f});
    window_.draw(hint);
}

void Game::renderHUD() {
    window_.setView(uiView_);
    if (!fontLoaded_) return;

    if (!cameras_.isOpen()) {
        sf::RectangleShape clockBg({176.f, 70.f});
        clockBg.setPosition({1082.f, 18.f});
        clockBg.setFillColor(sf::Color(8, 10, 14, 185));
        clockBg.setOutlineThickness(1.f);
        clockBg.setOutlineColor(sf::Color(90, 100, 115, 160));
        window_.draw(clockBg);

        std::string hrStr = (currentHour_ == 0) ? "12 AM" : (std::to_string(currentHour_) + " AM");
        sf::Text timeTxt(font_, hrStr, 30);
        timeTxt.setFillColor(sf::Color(242, 246, 248));
        sf::FloatRect tb = timeTxt.getLocalBounds();
        timeTxt.setPosition({1244.f - tb.size.x - tb.position.x, 22.f});
        window_.draw(timeTxt);

        std::string nightLabel = isCustomNight_ ? "CUSTOM NIGHT" : ("NIGHT " + std::to_string(currentNight_));
        sf::Text nightTxt(monoFont_, nightLabel, 17);
        nightTxt.setFillColor(sf::Color(205, 212, 222));
        sf::FloatRect nb = nightTxt.getLocalBounds();
        nightTxt.setPosition({1244.f - nb.size.x - nb.position.x, 60.f});
        window_.draw(nightTxt);
    }

    std::ostringstream ss;
    if (powerOutage_) {
        ss << "POWER OUTAGE!  |  FUSES HELD: " << heldBatteries_ << "/3"
           << "  |  STAMINA: " << static_cast<int>(stamina_) << "%";
    } else {
        ss << "POWER: " << static_cast<int>(battery_)
           << "%  |  STAMINA: " << static_cast<int>(stamina_) << "%";

    }

    sf::RectangleShape hudBg({920.f, 30.f});
    hudBg.setPosition({24.f, 674.f});
    hudBg.setFillColor(sf::Color(8, 10, 14, 185));
    window_.draw(hudBg);

    sf::Text hudTxt(monoFont_, ss.str(), 13);
    hudTxt.setFillColor(powerOutage_ ? sf::Color(255, 85, 85) : sf::Color(215, 225, 220));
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

        // 4-Bar Flashlight Battery Indicator (top-left corner with safe margin)
        {
            const float bx = 24.f;
            const float by = mouseLocked_ ? 22.f : 54.f;
            const float bw = 92.f;
            const float bh = 36.f;

            sf::RectangleShape body({bw, bh});
            body.setPosition({bx, by});
            body.setFillColor(sf::Color(8, 10, 14, 185));
            body.setOutlineThickness(2.5f);
            body.setOutlineColor(sf::Color(240, 242, 246));
            window_.draw(body);

            sf::RectangleShape cap({8.f, 16.f});
            cap.setPosition({bx + bw + 2.5f, by + (bh - 16.f) * 0.5f});
            cap.setFillColor(sf::Color::Transparent);
            cap.setOutlineThickness(2.5f);
            cap.setOutlineColor(sf::Color(240, 242, 246));
            window_.draw(cap);

            int curBars = (flashlightBattery_ <= 0.1f) ? 0
                        : std::clamp(static_cast<int>(std::ceil(flashlightBattery_ / 25.f)), 1, 4);

            const float pad = 5.f;
            const float gap = 3.5f;
            const float segW = (bw - pad * 2.f - gap * 3.f) / 4.f;
            const float segH = bh - pad * 2.f;

            for (int i = 0; i < 4; ++i) {
                bool drawBar = false;
                sf::Color col(242, 244, 248);

                if (i == batteryRestoreBarIdx_ && batteryRestoreAnimTimer_ > 0.f) {
                    drawBar = true;
                    bool flashWhite = (static_cast<int>(batteryRestoreAnimTimer_ * 18.f) % 2) == 0;
                    col = flashWhite ? sf::Color(255, 255, 255) : sf::Color(195, 235, 255);
                } else if (i < curBars) {
                    drawBar = true;
                    if (curBars == 1 && i == 0) {
                        bool pulseOn = (std::sin(elapsed_ * 14.f) > -0.35f);
                        col = pulseOn ? sf::Color(225, 38, 38) : sf::Color(150, 25, 25);
                    }
                } else if (i == flashlightDropBarIdx_ && flashlightDropAnimTimer_ > 0.f) {
                    bool flickerOn = (static_cast<int>(flashlightDropAnimTimer_ * 22.f) % 2) == 0;
                    if (flickerOn) {
                        drawBar = true;
                        col = (i == 0) ? sf::Color(240, 42, 42) : sf::Color(255, 255, 255);
                    }
                }

                if (drawBar) {
                    sf::RectangleShape seg({segW, segH});
                    seg.setPosition({bx + pad + static_cast<float>(i) * (segW + gap), by + pad});
                    seg.setFillColor(col);
                    window_.draw(seg);
                }
            }

            if (monoLoaded_) {
                std::string invStr = "RESERVE: " + std::to_string(reserveBatteries_) +
                                     (batteryAutoPending_ ? " (CHARGING...)" : "");
                sf::Text invTxt(monoFont_, invStr, 13);
                invTxt.setFillColor(reserveBatteries_ > 0 ? sf::Color(220, 240, 255) : sf::Color(155, 160, 170));
                invTxt.setPosition({bx, by + bh + 6.f});
                window_.draw(invTxt);
            }
        }

        if (!mouseLocked_) {
            sf::Text ml(monoFont_, "CURSOR UNLOCKED - PRESS [L] OR [TAB] TO LOCK AIM", 14);
            ml.setFillColor(sf::Color(255, 185, 95));
            ml.setPosition({24.f, 22.f});
            window_.draw(ml);
        }
    }
}

std::string Game::getDeathTip() const {
    static const std::array<std::array<const char*, 3>, 4> kTips = {{
        {{
            "TIP: Listen for Freddles audio - Freddy often lurks behind you.",
            "TIP: Shine your flashlight directly onto Freddy's face for 3.0s to repel him.",
            "TIP: If your flashlight flickers violently during a Freddy hunt, you are out of time."
        }},
        {{
            "TIP: Monitor Bonnie's Stage Indicator on the security camera feed (Stage 1 to 4).",
            "TIP: Shock Bonnie on CAM 5 [X] only when he reaches Stage 4 and your light flickers.",
            "TIP: Shocking Bonnie too early on Stages 1-3 triggers an instant jumpscare."
        }},
        {{
            "TIP: Turn OFF your flashlight within 2.0s if you shine it on Chica while she roams.",
            "TIP: Use REVERSE MUSIC BOX [V] on CAM 6 to recall Chica back to the Kitchen.",
            "TIP: Do not rely on the Right Door against Chica - her Cupcake can slip inside."
        }},
        {{
            "TIP: Watch Pirate Cove (CAM 1C) - when curtains open fully, Foxy is about to sprint.",
            "TIP: Shut the Left Door [E] at the door panel before Nightmare Foxy reaches the Office.",
            "TIP: If Foxy enters the Office, shine your flashlight on him for 3.0s (costs 25% power)."
        }}
    }};
    if (killerIdx_ == 4) {
        return "TIP: Close the Left Door [E] if Nightmare Cupcake slips out of the Dining Area!";
    }
    int who = std::clamp(killerIdx_, 0, 3);
    int idx = std::max(0, deathTipCount_ - 1) % 3;
    return kTips[static_cast<size_t>(who)][static_cast<size_t>(idx)];
}

void Game::syncDiscordPresence() {
    std::string details = "FIVE NIGHTS AT NIGHTMARES";
    std::string state = "In Main Menu";
    switch (screen_) {
        case Screen::MainMenu:
        case Screen::Tutorial:
        case Screen::Settings:
            state = "In Main Menu";
            break;
        case Screen::CustomNight:
            state = "Configuring Custom Night";
            break;
        case Screen::Paused:
            state = isCustomNight_ ? "Paused (Custom Night)" : ("Paused (Night " + std::to_string(currentNight_) + ")");
            break;
        case Screen::PreNightIntro:
        case Screen::NightIntro:
        case Screen::Playing:
        case Screen::Jumpscare:
            state = isCustomNight_ ? "Playing Custom Night" : ("Playing Night " + std::to_string(currentNight_));
            break;
        case Screen::GameOver:
            state = "Game Over";
            break;
        case Screen::SixAMSequence:
        case Screen::NightCompleted:
        case Screen::FinalVictory:
            state = isCustomNight_ ? "Victory - Custom Night" : ("Victory - Night " + std::to_string(currentNight_));
            break;
    }
    discordRpc_.updatePresence(details, state);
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
