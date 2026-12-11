#include "Game.h"
#include "GLESCompat.h"
#include "Platform.h"

#ifdef _WIN32
#include <windows.h>
#define FNN_GL_API APIENTRY
#else
#define FNN_GL_API
#endif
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
    fnn::logLine(std::string("[STAGE] ") + stage);
}

void checkGLError(const char* where) {
#if defined(__ANDROID__) || defined(FNN_USE_GLES)
    for (GLenum err = glGetError(); err != GL_NO_ERROR; err = glGetError()) {
        std::ostringstream oss;
        oss << "[GL_ERROR] " << where << " err=0x" << std::hex << err;
        fnn::logLine(oss.str());
    }
#else
    (void)where;
#endif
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
    applyDisplayMode(DisplayMode::Windowed);
#ifdef FNN_IOS
    window_.clear(sf::Color::Black);
    window_.display();
    while (const auto ev = window_.pollEvent()) {}
#endif

    fontLoaded_ = font_.openFromFile("assets/fonts/DejaVuSans-Bold.ttf");
    if (!fontLoaded_) fontLoaded_ = font_.openFromFile("assets/fonts/DejaVuSans.ttf");
    monoLoaded_ = monoFont_.openFromFile("assets/fonts/DejaVuSansMono-Bold.ttf");
    if (!monoLoaded_) monoLoaded_ = monoFont_.openFromFile("assets/fonts/DejaVuSansMono.ttf");
    if (fontLoaded_) font_.setSmooth(true);
    if (monoLoaded_) monoFont_.setSmooth(true);
    if (fontLoaded_ && !monoLoaded_) {
        monoFont_ = font_;
        monoLoaded_ = true;
    } else if (monoLoaded_ && !fontLoaded_) {
        font_ = monoFont_;
        fontLoaded_ = true;
    }

#ifndef FNN_MOBILE
    {
        sf::Image appIcon;
        if (appIcon.loadFromFile("assets/textures/app_icon.png")) window_.setIcon(appIcon);
    }
#endif
    if (menuBgTex_.loadFromFile("assets/textures/menu_bg.png")) {
        menuBgTex_.setSmooth(true);
    }
    discordRpc_.init();
    if (staticTex_.loadFromFile("assets/textures/static_noise.png")) {
        staticTex_.setRepeated(true);
        staticTex_.setSmooth(true);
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
        float y = 195.f + static_cast<float>(i) * 76.f;
        customMinusRects_[i] = sf::FloatRect({650.f, y}, {44.f, 38.f});
        customPlusRects_[i] = sf::FloatRect({820.f, y}, {44.f, 38.f});
    }

    logStage("Game::ready (Splash)");
    splashTimer_ = 0.f;
    screen_ = Screen::Splash;
}

void Game::loadSave() {
    highestUnlockedNight_ = 1;
    night5Completed_ = false;
    night6Completed_ = false;
    custom2020Completed_ = false;
    reserveBatteries_ = 0;
    std::ifstream in(fnn::getWritablePath("save_progress.dat"));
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
        reserveBatteries_ = std::clamp(savedReserves, 0, 99);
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
    std::ofstream out(fnn::getWritablePath("save_progress.dat"));
    out << std::clamp(highestUnlockedNight_, 1, 6) << " "
        << (night6Completed_ ? 1 : 0) << " "
        << std::clamp(reserveBatteries_, 0, 99) << " "
        << (night5Completed_ ? 1 : 0) << " "
        << (custom2020Completed_ ? 1 : 0) << "\n";
}

bool Game::isUltraSupported() const {
    auto dm = sf::VideoMode::getDesktopMode();
    return dm.size.x >= 1920u || dm.size.y >= 1080u;
}

void Game::loadGraphicsSettings() {
    applyGraphicsPreset(GraphicsQuality::High);
    std::ifstream in(fnn::getWritablePath("save_graphics.dat"));
    if (!in.is_open()) return;
    std::string first;
    if (!(in >> first)) return;
    if (first == "V2") {
        int q = 2, refl = 1, bounce = 1, spec = 1, vs = 1, sf = 0, rs = 100;
        if (in >> q) {
            int maxQ = isUltraSupported() ? 3 : 2;
            graphics_.quality = static_cast<GraphicsQuality>(std::clamp(q, 0, maxQ));
        }
        if (in >> refl) graphics_.floorReflection = std::clamp(refl, 0, 2);
        if (in >> bounce) graphics_.bounceLighting = (bounce == 1);
        if (in >> spec) graphics_.specularSheen = (spec == 1);
        if (in >> vs) graphics_.vsync = (vs == 1);
        if (in >> sf) graphics_.showFps = (sf == 1);
        if (in >> rs) {
            if (rs <= 60) graphics_.renderScalePct = 50;
            else if (rs <= 85) graphics_.renderScalePct = 75;
            else graphics_.renderScalePct = 100;
        }
    } else {
        // Upgrade old V1 defaults to HD High/100% once
        saveGraphicsSettings();
    }
}

void Game::saveGraphicsSettings() const {
    std::ofstream out(fnn::getWritablePath("save_graphics.dat"));
    out << "V2 "
        << static_cast<int>(graphics_.quality) << " "
        << std::clamp(graphics_.floorReflection, 0, 2) << " "
        << (graphics_.bounceLighting ? 1 : 0) << " "
        << (graphics_.specularSheen ? 1 : 0) << " "
        << (graphics_.vsync ? 1 : 0) << " "
        << (graphics_.showFps ? 1 : 0) << " "
        << graphics_.renderScalePct << "\n";
}

void Game::applySyncSettings() {
    window_.setVerticalSyncEnabled(graphics_.vsync);
    window_.setFramerateLimit(graphics_.vsync ? 0u : 240u);
}

void Game::applyGraphicsPreset(GraphicsQuality q) {
    if (q == GraphicsQuality::Ultra && !isUltraSupported()) {
        q = GraphicsQuality::High;
    }
    graphics_.quality = q;
    switch (q) {
        case GraphicsQuality::Low:
            graphics_.floorReflection = 0;
            graphics_.bounceLighting = false;
            graphics_.specularSheen = false;
            graphics_.renderScalePct = 50;
            break;
        case GraphicsQuality::Medium:
            graphics_.floorReflection = 1;
            graphics_.bounceLighting = false;
            graphics_.specularSheen = true;
            graphics_.renderScalePct = 75;
            break;
        case GraphicsQuality::High:
            graphics_.floorReflection = 1;
            graphics_.bounceLighting = true;
            graphics_.specularSheen = true;
            graphics_.renderScalePct = 100;
            break;
        case GraphicsQuality::Ultra:
            graphics_.floorReflection = 2;
            graphics_.bounceLighting = true;
            graphics_.specularSheen = true;
            graphics_.renderScalePct = 100;
            break;
    }
}

std::string Game::getGraphicsQualityLabel() const {
    switch (graphics_.quality) {
        case GraphicsQuality::Low: return "PERFORMANCE";
        case GraphicsQuality::Medium: return "BALANCED";
        case GraphicsQuality::High: return "HIGH (HD)";
        case GraphicsQuality::Ultra: return "ULTRA (RETINA)";
    }
    return "HIGH (HD)";
}

std::string Game::getRenderScaleLabel() const {
    if (graphics_.renderScalePct == 50) return "50% (PERFORMANCE)";
    if (graphics_.renderScalePct == 75) return "75% (BALANCED)";
    return "100% (NATIVE HD)";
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
#ifdef FNN_IOS
    ctx.stencilBits = 0;
#else
    ctx.stencilBits = 8;
#endif
#ifdef FNN_MOBILE
    ctx.antiAliasingLevel = 0;
    window_.create(sf::VideoMode::getDesktopMode(), "FIVE NIGHTS AT NIGHTMARES", sf::Style::Default, sf::State::Fullscreen, ctx);
#else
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
    {
        sf::Image appIcon;
        if (appIcon.loadFromFile("assets/textures/app_icon.png")) window_.setIcon(appIcon);
    }
#endif
    ObjModel::bumpContextEpoch();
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
#ifndef FNN_MOBILE
    window_.setMouseCursorGrabbed(locked);
    window_.setMouseCursorVisible(!locked);
    if (locked) {
        auto c = sf::Vector2i(static_cast<int>(window_.getSize().x / 2), static_cast<int>(window_.getSize().y / 2));
        sf::Mouse::setPosition(c, window_);
    }
#endif
}

void Game::unbindSfmlGLState() {
    (void)window_.setActive(true);
#if !defined(__ANDROID__) && !defined(FNN_USE_GLES)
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
#else
    glBindBuffer(GL_ARRAY_BUFFER, 0);
#endif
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

void Game::enterPause() {
    if (screen_ != Screen::Playing) return;
    screen_ = Screen::Paused;
    touchJoyId_ = -1;
    touchLookId_ = -1;
    touchSprintId_ = -1;
    touchMoveVec_ = {0.f, 0.f};
    touchSprint_ = false;
    audio_.pauseGameplayAudio();
    setMouseLocked(false);
}

void Game::resumeFromPause() {
    if (screen_ != Screen::Paused) return;
    screen_ = Screen::Playing;
    audio_.resumeGameplayAudio();
    setMouseLocked(!cameras_.isOpen());
}

void Game::returnToMainMenu() {
    freddyRedOverlayAlpha_ = 0.f;
    audio_.stopLoopingEntitySounds();
    audio_.stopCameraAmbience();
    audio_.stopDoorSounds();
    audio_.stopJumpscare();
    audio_.stopVoiceLine();
    gameOverVoiceActive_ = false;
    gameOverPressedBtn_ = -1;
    gameOverActionLocked_ = false;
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
    finishNightSetup();
}

void Game::finishNightSetup() {
    logStage("Game::finishNightSetup");

    playerPos_ = world_.getPlayerSpawn();
    playerYaw_ = 0.f;
    playerPitch_ = 0.f;
    touchJoyId_ = -1;
    touchLookId_ = -1;
    touchSprintId_ = -1;
    touchMoveVec_ = {0.f, 0.f};
    touchSprint_ = false;
    touchCrouch_ = false;
    eyeHeight_ = 1.62f;
    headBob_ = 0.f;
    walkBlend_ = 0.f;
    stamina_ = 100.f;
    battery_ = 100.f;
    musicBox_ = 100.f;
    flashlightOn_ = true;
    flashlightCooldown_ = 0.f;
    flashlightMalfunctionTimer_ = 0.f;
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
                    beginNightWithIntro(6, true);
                }
            } else if (screen_ == Screen::Settings) {
                auto& s = audio_.settings();
                float* ptrs[6] = {&s.master, &s.ambience, &s.music, &s.sfx, &s.animatronic, &s.musicBox};
                if (kp->code == sf::Keyboard::Key::Escape) {
                    audio_.saveSettings();
                    saveGraphicsSettings();
                    screen_ = Screen::MainMenu;
                } else if (kp->code == sf::Keyboard::Key::Up || kp->code == sf::Keyboard::Key::W) {
                    settingsRow_ = (settingsRow_ + 13) % 14;
                } else if (kp->code == sf::Keyboard::Key::Down || kp->code == sf::Keyboard::Key::S) {
                    settingsRow_ = (settingsRow_ + 1) % 14;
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
                    } else if (settingsRow_ == 8) {
                        int maxQ = isUltraSupported() ? 4 : 3;
                        int nextQ = (static_cast<int>(graphics_.quality) + maxQ - 1) % maxQ;
                        applyGraphicsPreset(static_cast<GraphicsQuality>(nextQ));
                        saveGraphicsSettings();
                    } else if (settingsRow_ == 9) {
                        graphics_.renderScalePct = (graphics_.renderScalePct == 100) ? 75 : (graphics_.renderScalePct == 75 ? 50 : 100);
                        saveGraphicsSettings();
                    } else if (settingsRow_ == 10) {
                        graphics_.floorReflection = (graphics_.floorReflection + 2) % 3;
                        saveGraphicsSettings();
                    } else if (settingsRow_ == 11) {
                        graphics_.bounceLighting = !graphics_.bounceLighting;
                        saveGraphicsSettings();
                    } else if (settingsRow_ == 12) {
                        graphics_.vsync = !graphics_.vsync;
                        applySyncSettings();
                        saveGraphicsSettings();
                    } else if (settingsRow_ == 13) {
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
                    } else if (settingsRow_ == 8) {
                        int maxQ = isUltraSupported() ? 4 : 3;
                        int nextQ = (static_cast<int>(graphics_.quality) + 1) % maxQ;
                        applyGraphicsPreset(static_cast<GraphicsQuality>(nextQ));
                        saveGraphicsSettings();
                    } else if (settingsRow_ == 9) {
                        graphics_.renderScalePct = (graphics_.renderScalePct == 50) ? 75 : (graphics_.renderScalePct == 75 ? 100 : 50);
                        saveGraphicsSettings();
                    } else if (settingsRow_ == 10) {
                        graphics_.floorReflection = (graphics_.floorReflection + 1) % 3;
                        saveGraphicsSettings();
                    } else if (settingsRow_ == 11) {
                        graphics_.bounceLighting = !graphics_.bounceLighting;
                        saveGraphicsSettings();
                    } else if (settingsRow_ == 12) {
                        graphics_.vsync = !graphics_.vsync;
                        applySyncSettings();
                        saveGraphicsSettings();
                    } else if (settingsRow_ == 13) {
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
                    enterPause();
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
                                    saveProgress();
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
                    resumeFromPause();
                } else if (kp->code == sf::Keyboard::Key::Q) {
                    returnToMainMenu();
                }
            } else if (screen_ == Screen::GameOver) {
                if (!gameOverActionLocked_) {
                    if (kp->code == sf::Keyboard::Key::Enter || kp->code == sf::Keyboard::Key::R) {
                        gameOverActionLocked_ = true;
                        audio_.stopVoiceLine();
                        audio_.stopJumpscare();
                        beginNightWithIntro(currentNight_, isCustomNight_);
                    } else if (kp->code == sf::Keyboard::Key::Escape) {
                        gameOverActionLocked_ = true;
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

#ifndef FNN_MOBILE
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
                    int* vals[4] = {&customDiff_.freddy, &customDiff_.bonnie, &customDiff_.chica, &customDiff_.foxy};
                    for (size_t i = 0; i < 4; ++i) {
                        if (customMinusRects_[i].contains(uiPos)) {
                            customRow_ = static_cast<int>(i);
                            *vals[i] = std::max(0, *vals[i] - 1);
                        } else if (customPlusRects_[i].contains(uiPos)) {
                            customRow_ = static_cast<int>(i);
                            *vals[i] = std::min(20, *vals[i] + 1);
                        }
                    }
                    if (customStartRect_.contains(uiPos)) {
                        beginNightWithIntro(6, true);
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
                    if (!hitSlider) {
                        if (uiPos.y >= 420.f && uiPos.y <= 454.f) {
                            settingsRow_ = 6;
                            applyDisplayMode(static_cast<DisplayMode>((static_cast<int>(displayMode_) + 1) % 3));
                        } else if (uiPos.y >= 494.f && uiPos.y <= 528.f) {
                            settingsRow_ = 8;
                            applyGraphicsPreset(static_cast<GraphicsQuality>((static_cast<int>(graphics_.quality) + 1) % 4));
                            saveGraphicsSettings();
                        } else if (uiPos.y >= 531.f && uiPos.y <= 565.f) {
                            settingsRow_ = 9;
                            graphics_.floorReflection = (graphics_.floorReflection + 1) % 3;
                            saveGraphicsSettings();
                        } else if (uiPos.y >= 568.f && uiPos.y <= 602.f) {
                            settingsRow_ = 10;
                            graphics_.bounceLighting = !graphics_.bounceLighting;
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
                sf::Vector2f uiPos = window_.mapPixelToCoords(mr->position, uiView_);
                if (screen_ != Screen::Playing) {
                    handlePrimaryRelease(uiPos);
                }
            }
        }

        if (const auto* mm = event->getIf<sf::Event::MouseMoved>()) {
            if (screen_ == Screen::Settings && draggingSlider_) {
                sf::Vector2f uiPos = window_.mapPixelToCoords(mm->position, uiView_);
                updateSliderFromMouse(uiPos);
            }
        }
#endif

        if (event->is<sf::Event::FocusLost>()) {
            touchJoyId_ = -1;
            touchLookId_ = -1;
            touchSprintId_ = -1;
            touchMoveVec_ = {0.f, 0.f};
            touchSprint_ = false;
            draggingSlider_ = false;
            if (screen_ == Screen::Playing) {
                enterPause();
            }
        }
        if (event->is<sf::Event::FocusGained>()) {
            (void)window_.setActive(true);
            setupViewport();
            ObjModel::bumpContextEpoch();
            window_.resetGLStates();
        }

        if (const auto* tb = event->getIf<sf::Event::TouchBegan>()) {
            sf::Vector2f uiPos = window_.mapPixelToCoords(tb->position, uiView_);
            if (screen_ == Screen::Playing) {
                if (btnPauseRect_.contains(uiPos)) {
                    enterPause();
                } else if (cameras_.isOpen()) {
                    if (btnCamCloseRect_.contains(uiPos)) {
                        triggerCameraToggleAction();
                    } else if (btnCamLightRect_.contains(uiPos)) {
                        triggerFlashlightAction();
                    } else {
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
                    }
                } else {
                    if (btnLightRect_.contains(uiPos)) {
                        triggerFlashlightAction();
                    } else if (btnCamRect_.contains(uiPos)) {
                        triggerCameraToggleAction();
                    } else if (btnUseRect_.contains(uiPos)) {
                        triggerInteractAction();
                    } else if (btnCrouchRect_.contains(uiPos)) {
                        touchCrouch_ = !touchCrouch_;
                        if (touchCrouch_) {
                            touchSprint_ = false;
                            touchSprintId_ = -1;
                        }
                    } else if (btnSprintRect_.contains(uiPos)) {
                        touchSprintId_ = static_cast<int>(tb->finger);
                        touchSprint_ = true;
                        touchCrouch_ = false;
                    } else if (uiPos.x < 500.f && uiPos.y > 160.f && touchJoyId_ == -1) {
                        touchJoyId_ = static_cast<int>(tb->finger);
                        touchJoyOrigin_ = {std::clamp(uiPos.x, 115.f, 250.f), std::clamp(uiPos.y, 440.f, 590.f)};
                        touchJoyPos_ = touchJoyOrigin_;
                        touchMoveVec_ = {0.f, 0.f};
                    } else if (uiPos.x >= 500.f && touchLookId_ == -1) {
                        touchLookId_ = static_cast<int>(tb->finger);
                        touchLookLast_ = uiPos;
                    }
                }
            } else {
                handlePrimaryPress(uiPos);
            }
        }

        if (const auto* tm = event->getIf<sf::Event::TouchMoved>()) {
            sf::Vector2f uiPos = window_.mapPixelToCoords(tm->position, uiView_);
            int fid = static_cast<int>(tm->finger);
            if (screen_ == Screen::Settings && draggingSlider_) {
                updateSliderFromMouse(uiPos);
            } else if (screen_ == Screen::Playing && !cameras_.isOpen()) {
                if (fid == touchJoyId_) {
                    sf::Vector2f d = uiPos - touchJoyOrigin_;
                    float maxR = 75.f;
                    float len = std::hypot(d.x, d.y);
                    if (len > maxR && len > 0.001f) {
                        d *= (maxR / len);
                    }
                    touchJoyPos_ = touchJoyOrigin_ + d;
                    touchMoveVec_ = {d.x / maxR, -d.y / maxR};
                } else if (fid == touchLookId_) {
                    sf::Vector2f d = uiPos - touchLookLast_;
                    touchLookLast_ = uiPos;
                    if (std::isfinite(d.x) && std::isfinite(d.y)) {
                        float sens = mouseSens_ * 1.15f;
                        playerYaw_ += std::clamp(d.x, -120.f, 120.f) * sens;
                        if (playerYaw_ > 180.f) playerYaw_ -= 360.f;
                        if (playerYaw_ < -180.f) playerYaw_ += 360.f;
                        playerPitch_ = std::clamp(playerPitch_ - std::clamp(d.y, -120.f, 120.f) * sens, -65.f, 65.f);
                    }
                } else if (fid == touchSprintId_) {
                    sf::FloatRect hit({btnSprintRect_.position.x - 18.f, btnSprintRect_.position.y - 18.f},
                                      {btnSprintRect_.size.x + 36.f, btnSprintRect_.size.y + 36.f});
                    if (!hit.contains(uiPos)) {
                        touchSprint_ = false;
                        touchSprintId_ = -1;
                    }
                }
            }
        }

        if (const auto* te = event->getIf<sf::Event::TouchEnded>()) {
            sf::Vector2f uiPos = window_.mapPixelToCoords(te->position, uiView_);
            if (screen_ != Screen::Playing) {
                handlePrimaryRelease(uiPos);
            }
            int fid = static_cast<int>(te->finger);
            if (fid == touchJoyId_) {
                touchJoyId_ = -1;
                touchMoveVec_ = {0.f, 0.f};
            }
            if (fid == touchLookId_) {
                touchLookId_ = -1;
            }
            if (fid == touchSprintId_) {
                touchSprintId_ = -1;
                touchSprint_ = false;
            }
            draggingSlider_ = false;
        }
    }
}

void Game::update(float dt) {
    if (screen_ != Screen::Paused) {
        elapsed_ += dt;
        audio_.update(dt);
        flashlightCooldown_ = std::max(0.f, flashlightCooldown_ - dt);
        flashlightMalfunctionTimer_ = std::max(0.f, flashlightMalfunctionTimer_ - dt);
    }

    if (screen_ == Screen::Splash) {
        splashTimer_ += dt;
        if (splashTimer_ >= kSplashDuration) {
            screen_ = Screen::MainMenu;
            audio_.startMenuMusic();
        }
        return;
    }

    if (screen_ == Screen::MainMenu || screen_ == Screen::PreNightIntro ||
        screen_ == Screen::Settings || screen_ == Screen::Tutorial ||
        screen_ == Screen::CustomNight) {
        audio_.ensureMenuMusicPlaying();
    }

    if (screen_ == Screen::MainMenu) {
#ifndef FNN_MOBILE
        sf::Vector2f uiPos = window_.mapPixelToCoords(sf::Mouse::getPosition(window_), uiView_);
        for (size_t i = 0; i < mainMenuRects_.size(); ++i) {
            if (mainMenuRects_[i].contains(uiPos)) {
                menuIdx_ = static_cast<int>(i);
            }
        }
#endif
        if (sf::Keyboard::isKeyPressed(sf::Keyboard::Key::Delete)) {
            deleteHoldTimer_ += dt;
            if (deleteHoldTimer_ >= 1.2f) {
                highestUnlockedNight_ = 1;
                night5Completed_ = false;
                night6Completed_ = false;
                custom2020Completed_ = false;
                reserveBatteries_ = 0;
                saveProgress();
                deleteHoldTimer_ = 0.f;
            }
        } else {
            deleteHoldTimer_ = 0.f;
        }
        return;
    }

    if (screen_ == Screen::NightIntro) {
        nightIntroTimer_ -= dt;
        if (nightIntroTimer_ <= 0.f) {
            loadingStep_ = 0;
            loadingPercent_ = 5;
            loadingStageText_ = "PREPARING NIGHT...";
            screen_ = Screen::LoadingNight;
        }
        return;
    }

    if (screen_ == Screen::LoadingNight) {
        (void)window_.setActive(true);
        switch (loadingStep_) {
            case 0:
                logStage("LoadingStep 0: buildFNAF1Pizzeria");
                isCustomNight_ = pendingCustom_;
                currentNight_ = std::clamp(pendingNight_, 1, 6);
                world_.buildFNAF1Pizzeria();
                world_.clearBatteries();
                world_.clearFlashlightBatteries();
                loadingPercent_ = 15;
                loadingStageText_ = "BUILDING MAP...";
                break;
            case 1:
                logStage("LoadingStep 1: reset AI & cameras");
                cameras_.reset();
                animatronics_.reset(currentNight_, isCustomNight_ ? &customDiff_ : nullptr);
                loadingPercent_ = 28;
                loadingStageText_ = "INITIALIZING AI...";
                break;
            case 2:
                logStage("LoadingStep 2: prewarmFloorCeilingGpu");
                world_.prewarmFloorCeilingGpu();
                loadingPercent_ = 42;
                loadingStageText_ = "PREPARING FLOOR & CEILING...";
                break;
            case 3:
                logStage("LoadingStep 3: prewarmBoxesGpu");
                world_.prewarmBoxesGpu();
                loadingPercent_ = 56;
                loadingStageText_ = "PREPARING WALLS...";
                break;
            case 4:
                logStage("LoadingStep 4: prewarmPropsGpu");
                world_.prewarmPropsGpu();
                if (flashlightModelLoaded_) flashlightModel_.prewarmGpu();
                loadingPercent_ = 66;
                loadingStageText_ = "LOADING PROPS...";
                break;
            case 5:
                logStage("LoadingStep 5: prewarm Freddy");
                animatronics_.prewarmModelGpu(0);
                loadingPercent_ = 75;
                loadingStageText_ = "LOADING FREDDY...";
                break;
            case 6:
                logStage("LoadingStep 6: prewarm Bonnie");
                animatronics_.prewarmModelGpu(1);
                loadingPercent_ = 84;
                loadingStageText_ = "LOADING BONNIE...";
                break;
            case 7:
                logStage("LoadingStep 7: prewarm Chica & Foxy");
                animatronics_.prewarmModelGpu(2);
                animatronics_.prewarmModelGpu(3);
                animatronics_.prewarmModelGpu(4);
                loadingPercent_ = 93;
                loadingStageText_ = "LOADING CHICA & FOXY...";
                break;
            case 8:
                logStage("LoadingStep 8: finishNightSetup");
                finishNightSetup();
                screen_ = Screen::LoadingNight;
                loadingPercent_ = 97;
                loadingStageText_ = "STARTING AUDIO...";
                break;
            case 9:
                logStage("LoadingStep 9: ready");
                loadingPercent_ = 100;
                loadingStageText_ = "ENTERING OFFICE...";
                break;
            case 10:
                logStage("LoadingStep 10: GL states");
                window_.pushGLStates();
                unbindSfmlGLState();
                glViewport(0, 0, static_cast<GLsizei>(window_.getSize().x), static_cast<GLsizei>(window_.getSize().y));
                glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
                glMatrixMode(GL_PROJECTION);
                glLoadIdentity();
                setPerspective(70.f, static_cast<float>(window_.getSize().x) / std::max(1u, window_.getSize().y), 0.1f, 55.f);
                glMatrixMode(GL_MODELVIEW);
                glLoadIdentity();
                unbindSfmlGLState();
                window_.popGLStates();
                window_.resetGLStates();
                window_.setView(uiView_);
                checkGLError("LoadingStep 10");
                loadingStageText_ = "GL STATES OK...";
                break;
            case 11:
                logStage("LoadingStep 11: test triangle (no light)");
                window_.pushGLStates();
                unbindSfmlGLState();
                glEnable(GL_DEPTH_TEST);
                glDisable(GL_TEXTURE_2D);
                glBegin(GL_TRIANGLES);
                glColor4f(1.f, 1.f, 1.f, 1.f);
                glVertex3f(0.f, 0.f, -2.f);
                glVertex3f(0.1f, 0.f, -2.f);
                glVertex3f(0.f, 0.1f, -2.f);
                glEnd();
                glDisable(GL_DEPTH_TEST);
                unbindSfmlGLState();
                window_.popGLStates();
                window_.resetGLStates();
                window_.setView(uiView_);
                checkGLError("LoadingStep 11");
                loadingStageText_ = "TEST TRIANGLE OK...";
                break;
            case 12:
                logStage("LoadingStep 12: test lighting");
                window_.pushGLStates();
                unbindSfmlGLState();
                glEnable(GL_DEPTH_TEST);
                glEnable(GL_LIGHTING);
                glEnable(GL_LIGHT0);
                glBegin(GL_TRIANGLES);
                glNormal3f(0.f, 0.f, 1.f);
                glVertex3f(0.f, 0.f, -2.f);
                glVertex3f(0.1f, 0.f, -2.f);
                glVertex3f(0.f, 0.1f, -2.f);
                glEnd();
                glDisable(GL_LIGHTING);
                glDisable(GL_LIGHT0);
                glDisable(GL_DEPTH_TEST);
                unbindSfmlGLState();
                window_.popGLStates();
                window_.resetGLStates();
                window_.setView(uiView_);
                checkGLError("LoadingStep 12");
                loadingStageText_ = "LIGHTING OK...";
                break;
            case 13:
                logStage("LoadingStep 13: flashlight");
                window_.pushGLStates();
                unbindSfmlGLState();
                glEnable(GL_DEPTH_TEST);
                glEnable(GL_TEXTURE_2D);
                glEnable(GL_LIGHTING);
                glEnable(GL_LIGHT0);
                if (flashlightModelLoaded_) flashlightModel_.renderProp(1.0f);
                glDisable(GL_LIGHTING);
                glDisable(GL_LIGHT0);
                glDisable(GL_DEPTH_TEST);
                glBindTexture(GL_TEXTURE_2D, 0);
                unbindSfmlGLState();
                window_.popGLStates();
                window_.resetGLStates();
                window_.setView(uiView_);
                checkGLError("LoadingStep 13");
                loadingStageText_ = "FLASHLIGHT OK...";
                break;
            case 14:
                logStage("LoadingStep 14: floor");
                window_.pushGLStates();
                unbindSfmlGLState();
                glEnable(GL_DEPTH_TEST);
                glEnable(GL_TEXTURE_2D);
                world_.renderFloorOnly(1.0f);
                glDisable(GL_DEPTH_TEST);
                glBindTexture(GL_TEXTURE_2D, 0);
                unbindSfmlGLState();
                window_.popGLStates();
                window_.resetGLStates();
                window_.setView(uiView_);
                checkGLError("LoadingStep 14");
                loadingStageText_ = "FLOOR OK...";
                break;
            case 15:
                logStage("LoadingStep 15: 3D world");
                window_.pushGLStates();
                unbindSfmlGLState();
                glEnable(GL_DEPTH_TEST);
                glEnable(GL_TEXTURE_2D);
                glEnable(GL_LIGHTING);
                glEnable(GL_LIGHT0);
                world_.render3D(0.f, 100.f, true, false, 0, false);
                glDisable(GL_LIGHTING);
                glDisable(GL_LIGHT0);
                glDisable(GL_DEPTH_TEST);
                glBindTexture(GL_TEXTURE_2D, 0);
                unbindSfmlGLState();
                window_.popGLStates();
                window_.resetGLStates();
                window_.setView(uiView_);
                checkGLError("LoadingStep 15");
                loadingStageText_ = "3D WORLD OK...";
                break;
            case 16:
                logStage("LoadingStep 16: animatronics");
                window_.pushGLStates();
                unbindSfmlGLState();
                glEnable(GL_DEPTH_TEST);
                glEnable(GL_TEXTURE_2D);
                glEnable(GL_LIGHTING);
                glEnable(GL_LIGHT0);
                animatronics_.renderAll3D({playerPos_.x, playerPos_.y}, playerYaw_);
                glDisable(GL_LIGHTING);
                glDisable(GL_LIGHT0);
                glDisable(GL_DEPTH_TEST);
                glBindTexture(GL_TEXTURE_2D, 0);
                unbindSfmlGLState();
                window_.popGLStates();
                window_.resetGLStates();
                window_.setView(uiView_);
                checkGLError("LoadingStep 16");
                loadingStageText_ = "ANIMATRONICS OK...";
                break;
            case 17:
                logStage("LoadingStep 17: Screen::Playing");
                screen_ = Screen::Playing;
                return;
        }
        ++loadingStep_;
        return;
    }

    if (screen_ == Screen::Jumpscare) {
        audio_.updatePlayerFootsteps(false, false, false, false);
        jumpscareTimer_ -= dt;
        if (jumpscareTimer_ <= 0.f) {
            audio_.stopLoopingEntitySounds();
            audio_.stopCameraAmbience();
            audio_.stopDoorSounds();
            audio_.stopMusicBox();
            audio_.stopAmbient();
            audio_.setPowerOutageAudioMode(false);
            audio_.startJumpscareFadeOut(0.95f);
            gameOverPressedBtn_ = -1;
            gameOverActionLocked_ = false;
            screen_ = Screen::GameOver;
            setMouseLocked(false);
            gameOverVoiceActive_ = audio_.playVoiceLine(killerIdx_);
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

#ifndef FNN_MOBILE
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
#endif

    nightElapsed_ += dt;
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
        bool crouch = touchCrouch_ ||
                      sf::Keyboard::isKeyPressed(sf::Keyboard::Key::LControl) ||
                      sf::Keyboard::isKeyPressed(sf::Keyboard::Key::C);
        playerCrouching = crouch;
#ifdef FNN_MOBILE
        bool sprint = !crouch && touchSprint_ && stamina_ > 5.f;
#else
        bool sprint = !crouch && (touchSprint_ || sf::Keyboard::isKeyPressed(sf::Keyboard::Key::LShift)) && stamina_ > 5.f;
#endif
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
        if (std::abs(touchMoveVec_.x) > 0.12f || std::abs(touchMoveVec_.y) > 0.12f) {
            mx += fx * touchMoveVec_.y + rx * touchMoveVec_.x;
            mz += fz * touchMoveVec_.y + rz * touchMoveVec_.x;
        }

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
#ifndef FNN_MOBILE
            sf::Vector2f uiPos = window_.mapPixelToCoords(sf::Mouse::getPosition(window_), uiView_);
            bool mouseWind = sf::Mouse::isButtonPressed(sf::Mouse::Button::Left) && cameras_.isWindButtonHit(uiPos);
#else
            bool mouseWind = false;
#endif
            bool touchWind = false;
            for (unsigned int ti = 0; ti < 5; ++ti) {
                if (sf::Touch::isDown(ti)) {
                    sf::Vector2f tp = window_.mapPixelToCoords(sf::Touch::getPosition(ti, window_), uiView_);
                    if (cameras_.isWindButtonHit(tp)) { touchWind = true; break; }
                }
            }
            bool keyWind = sf::Keyboard::isKeyPressed(sf::Keyboard::Key::R);
            if (mouseWind || touchWind || keyWind) {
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
                #ifdef FNN_MOBILE
                interactPrompt_ = "TAP USE: PICK UP BATTERY (" + fb.roomName + ")";
#else
                interactPrompt_ = "[E] PICK UP FLASHLIGHT BATTERY (" + fb.roomName + ")";
#endif
                break;
            }
        }
    }
    if (interactPrompt_.empty() && powerOutage_) {
        for (const auto& b : world_.getBatteries()) {
            if (!b.collected && heldBatteries_ < 3 &&
                std::hypot(playerPos_.x - b.x, playerPos_.y - b.z) < 2.6f) {
                #ifdef FNN_MOBILE
                interactPrompt_ = "TAP USE: PICK UP FUSE (" + b.roomName + ")";
#else
                interactPrompt_ = "[E] PICK UP FUSE (" + b.roomName + ")";
#endif
                break;
            }
        }
        if (interactPrompt_.empty() && installedBatteries_ < 3) {
            sf::Vector2f fb = world_.getFuseBoxPos();
            if (std::hypot(playerPos_.x - fb.x, playerPos_.y - fb.y) < 2.9f) {
                if (heldBatteries_ >= 3) {
                    #ifdef FNN_MOBILE
                    interactPrompt_ = "TAP USE: INSTALL 3 FUSES & RESTORE POWER";
#else
                    interactPrompt_ = "[E] INSTALL ALL 3 FUSES & RESTORE POWER";
#endif
                } else {
                    interactPrompt_ = "NEED ALL 3 FUSES TO RESTORE POWER (" + std::to_string(heldBatteries_) + "/3)";
                }
            }
        }
    } else if (!cameras_.isOpen()) {
        const auto& doors = world_.getDoors();
        for (size_t i = 0; i < doors.size(); ++i) {
            sf::Vector3f ppos = world_.getDoorPanelPos(i);
            if (std::hypot(playerPos_.x - ppos.x, playerPos_.y - ppos.z) <= 1.85f) {
                if (doors[i].state == DoorState::Closing) {
                    interactPrompt_ = doors[i].sideName + " CLOSING...";
                } else if (doors[i].state == DoorState::Opening) {
                    interactPrompt_ = doors[i].sideName + " OPENING...";
                } else {
                    #ifdef FNN_MOBILE
                    interactPrompt_ = std::string("TAP USE: ") + (doors[i].state == DoorState::Closed ? "OPEN " : "CLOSE ") + doors[i].sideName;
#else
                    interactPrompt_ = std::string("[E] ") + (doors[i].state == DoorState::Closed ? "OPEN " : "CLOSE ") + doors[i].sideName;
#endif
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
                    saveProgress();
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

    AIUpdateEvents ev = animatronics_.update(
        dt,
        currentNight_,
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

    if (ev.freddyRewardedHour) {
        currentHour_ += 1;
    }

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

void Game::render3DWorld(sf::Vector3f camPos, float camYaw, float camPitch, float fovDeg, bool useFlashlight, bool cameraLightMode) {
    static bool s_logged3D = false;
    if (!s_logged3D) { logStage("Game::render3DWorld(first)"); s_logged3D = true; }

    auto winSz = window_.getSize();
    bool useScaledRT = (graphics_.renderScalePct < 100);
    if (useScaledRT) {
        unsigned int rtW = std::max(320u, (winSz.x * static_cast<unsigned int>(graphics_.renderScalePct)) / 100u);
        unsigned int rtH = std::max(180u, (winSz.y * static_cast<unsigned int>(graphics_.renderScalePct)) / 100u);
        if (worldRT_.getSize().x != rtW || worldRT_.getSize().y != rtH) {
            sf::ContextSettings rtCtx;
            rtCtx.depthBits = 24;
            rtCtx.stencilBits = 0;
            rtCtx.antiAliasingLevel = 0;
            if (!worldRT_.resize({rtW, rtH}, rtCtx)) {
                useScaledRT = false;
            } else {
                worldRT_.setSmooth(true);
            }
        }
        if (useScaledRT && worldRT_.setActive(true)) {
            render3DSceneBody(rtW, rtH, camPos, camYaw, camPitch, fovDeg, useFlashlight, cameraLightMode);
            worldRT_.display();
            (void)window_.setActive(true);
            window_.resetGLStates();
            window_.setView(uiView_);
            sf::Sprite rtSprite(worldRT_.getTexture());
            rtSprite.setScale({1280.f / static_cast<float>(rtW), 720.f / static_cast<float>(rtH)});
            window_.draw(rtSprite);
            return;
        }
        (void)window_.setActive(true);
    }

    window_.pushGLStates();
    unbindSfmlGLState();
    render3DSceneBody(winSz.x, winSz.y, camPos, camYaw, camPitch, fovDeg, useFlashlight, cameraLightMode);
    unbindSfmlGLState();
    window_.popGLStates();
    window_.resetGLStates();
    window_.setView(uiView_);
}

void Game::render3DSceneBody(unsigned int targetW, unsigned int targetH, sf::Vector3f camPos, float camYaw, float camPitch, float fovDeg, bool useFlashlight, bool cameraLightMode) {
    sf::Vector2u sz{targetW, targetH};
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

    glDisable(GL_BLEND);
    glDisable(GL_CULL_FACE);
    glDisable(GL_ALPHA_TEST);
    glDisable(GL_SCISSOR_TEST);
    glFrontFace(GL_CCW);
    glColor4f(1.f, 1.f, 1.f, 1.f);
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
    float fogDens = powerOutage_ ? 0.185f : (cameraLightMode ? (useFlashlight ? 0.052f : 0.115f) : (useFlashlight ? 0.105f : 0.145f));
    glFogf(GL_FOG_DENSITY, fogDens);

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
        glLightf(GL_LIGHT1, GL_SPOT_CUTOFF, cameraLightMode ? 33.0f : 27.5f);
        glLightf(GL_LIGHT1, GL_SPOT_EXPONENT, cameraLightMode ? 14.0f : 22.0f);
        glLightf(GL_LIGHT1, GL_CONSTANT_ATTENUATION, 0.28f);
        glLightf(GL_LIGHT1, GL_LINEAR_ATTENUATION, cameraLightMode ? 0.030f : 0.052f);
        glLightf(GL_LIGHT1, GL_QUADRATIC_ATTENUATION, cameraLightMode ? 0.007f : 0.013f);
    } else {
        glDisable(GL_LIGHT1);
    }

    // Ray-Style Indirect Bounce Light (GL_LIGHT2) from flashlight impact point
    bool bounceActive = false;
    sf::Vector3f bounceHit{0.f, 0.f, 0.f};
    if (useFlashlight && graphics_.bounceLighting) {
        float yr = camYaw * (3.14159265f / 180.f);
        float pr = camPitch * (3.14159265f / 180.f);
        sf::Vector3f rayDir{std::sin(yr) * std::cos(pr), std::sin(pr), -std::cos(yr) * std::cos(pr)};
        bounceActive = world_.raycastHit(camPos, rayDir, 15.0f, bounceHit);
    }

    static bool s_loggedSteps = false;
    if (!s_loggedSteps) logStage("render3DWorld::flashlight");
    if (!cameraLightMode && flashlightModelLoaded_) {
        float bobY = std::sin(headBob_) * 0.008f * walkBlend_;
        glPushMatrix();
        glTranslatef(0.22f, -0.18f + bobY, -0.36f);
        glRotatef(172.f, 0.f, 1.f, 0.f);
        glRotatef(-6.f, 1.f, 0.f, 0.f);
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
            float str = (graphics_.quality == GraphicsQuality::Ultra) ? 0.56f : 0.40f;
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
    GLint stencilBits = 0;
    glGetIntegerv(GL_STENCIL_BITS, &stencilBits);
    if (graphics_.floorReflection > 0 && stencilBits > 0) {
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
        animatronics_.renderAll3D({camPos.x, camPos.z}, camYaw);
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
        animatronics_.renderAll3D({camPos.x, camPos.z}, camYaw);
    } else {
        applyWorldBounceLight();
        world_.render3D(elapsed_, musicBox_, useFlashlight, powerOutage_, installedBatteries_, true);
        if (!s_loggedSteps) logStage("render3DWorld::animatronics");
        animatronics_.renderAll3D({camPos.x, camPos.z}, camYaw);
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
    glDisable(GL_LIGHT2);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_STENCIL_TEST);
    glDisable(GL_COLOR_MATERIAL);
    glDisable(GL_NORMALIZE);
    glDisableClientState(GL_NORMAL_ARRAY);
    glColor4f(1.f, 1.f, 1.f, 1.f);
    glBindTexture(GL_TEXTURE_2D, 0);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();
}

void Game::render() {
    window_.clear(sf::Color(5, 5, 8));

    if (screen_ == Screen::Splash) {
        renderSplash();
    } else if (screen_ == Screen::MainMenu) {
        renderMainMenu();
    } else if (screen_ == Screen::PreNightIntro) {
        renderPreNightIntro();
    } else if (screen_ == Screen::NightIntro) {
        renderNightIntro();
    } else if (screen_ == Screen::LoadingNight) {
        renderLoadingNight();
    } else if (screen_ == Screen::Settings) {
        renderSettings();
    } else if (screen_ == Screen::Tutorial) {
        renderTutorial();
    } else if (screen_ == Screen::CustomNight) {
        renderCustomNight();
    } else if (screen_ == Screen::Playing || screen_ == Screen::Paused) {
        if (cameras_.isOpen()) {
            const auto& node = cameras_.getCurrentNode();
            render3DWorld(node.pos, node.yawDeg, node.pitchDeg, 68.f, cameras_.isFlashlightOn(), true);
            if (fontLoaded_) {
                cameras_.renderOverlay(window_, font_, musicBox_, windingMusicBox_, audio_.isReverseMusicBoxActive(), animatronics_.isChicaInKitchen(), animatronics_.isChicaReturning(), animatronics_.getChicaCurrentCamIndex(), animatronics_.getBonnieStage());
            }
        } else {
            float bobY = std::sin(headBob_) * 0.032f * walkBlend_;
            float bobX = std::cos(headBob_ * 0.5f) * 0.018f * walkBlend_;
            float rad = playerYaw_ * (kPi / 180.f);
            float sx = std::cos(rad) * bobX;
            float sz = std::sin(rad) * bobX;
            bool flickerLit = true;
            if (flashlightMalfunctionTimer_ > 0.f) {
                flickerLit = (std::sin(elapsed_ * 55.f) + std::cos(elapsed_ * 83.f)) > 0.05f;
            } else if (animatronics_.isFlashlightFlickering()) {
                flickerLit = (std::sin(elapsed_ * 42.f) + std::cos(elapsed_ * 67.f)) > -0.15f;
            } else if (animatronics_.isOfficeLightFlickering()) {
                flickerLit = (std::sin(elapsed_ * 48.f) * std::cos(elapsed_ * 71.f)) > -0.1f;
            }
            bool useLight = flashlightOn_ && flickerLit;
            render3DWorld({playerPos_.x + sx, eyeHeight_ + bobY, playerPos_.y + sz}, playerYaw_, playerPitch_, 70.f, useLight, false);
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

            #ifdef FNN_MOBILE
            auto drawPauseBtn = [&](const sf::FloatRect& r, const std::string& lbl, sf::Color fill, sf::Color border, sf::Color txtCol) {
                sf::RectangleShape box(r.size);
                box.setPosition(r.position);
                box.setFillColor(fill);
                box.setOutlineThickness(2.f);
                box.setOutlineColor(border);
                window_.draw(box);
                sf::Text tx(font_, lbl, 22);
                tx.setFillColor(txtCol);
                sf::FloatRect tb = tx.getLocalBounds();
                tx.setPosition({r.position.x + (r.size.x - tb.size.x) * 0.5f - tb.position.x,
                                r.position.y + (r.size.y - tb.size.y) * 0.5f - tb.position.y});
                window_.draw(tx);
            };
            drawPauseBtn(btnPauseResumeRect_, "RESUME", sf::Color(24, 62, 34, 235), sf::Color(125, 235, 145), sf::Color(230, 255, 235));
            drawPauseBtn(btnPauseMenuRect_, "MAIN MENU", sf::Color(68, 22, 26, 235), sf::Color(235, 125, 130), sf::Color(255, 230, 230));
            sf::Text pSub(monoFont_, "GAME & AUDIO PAUSED  |  TAP AN OPTION", 17);
            sf::FloatRect psb = pSub.getLocalBounds();
            pSub.setPosition({(1280.f - psb.size.x) * 0.5f - psb.position.x, 325.f});
#else
            sf::Text pSub(monoFont_, "[ESC] RESUME    |    [Q] RETURN TO MAIN MENU    |    [F11] DISPLAY MODE", 18);
            pSub.setPosition({260.f, 330.f});
#endif
            pSub.setFillColor(sf::Color(190, 195, 205));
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
        renderGameOverScreen();
    } else if (screen_ == Screen::NightCompleted) {
#ifdef FNN_MOBILE
        renderEndScreen("6:00 AM", "NIGHT " + std::to_string(currentNight_) + " SURVIVED",
                        {"TAP HERE: PROCEED TO NIGHT " + std::to_string(currentNight_ + 1), "TAP HERE: MAIN MENU"});
#else
        renderEndScreen("6:00 AM", "NIGHT " + std::to_string(currentNight_) + " SURVIVED",
                        {"[ENTER / SPACE]  PROCEED TO NIGHT " + std::to_string(currentNight_ + 1), "[ESC]            MAIN MENU"});
#endif
    } else if (screen_ == Screen::FinalVictory) {
        std::string title = isCustomNight_ ? "6:00 AM - CUSTOM NIGHT CLEARED!" :
                            (currentNight_ == 6 ? "6:00 AM - NIGHT 6 CLEARED!" : "6:00 AM - ALL 5 NIGHTS CLEARED!");
        std::string sub = (currentNight_ == 5 && !isCustomNight_) ? "NIGHT 6 UNLOCKED!" :
                          (currentNight_ == 6 && !isCustomNight_ ? "CUSTOM NIGHT UNLOCKED!" : "YOU SURVIVED FIVE NIGHTS AT NIGHTMARES");
#ifdef FNN_MOBILE
        renderEndScreen(title, sub, {"PUBLISHED BY TREETIFY", "TAP ANYWHERE: RETURN TO MAIN MENU"});
#else
        renderEndScreen(title, sub, {"PUBLISHED BY TREETIFY", "[ENTER / ESC]  RETURN TO MAIN MENU"});
#endif
    }

    if (graphics_.showFps && monoLoaded_) {
        window_.setView(uiView_);
        sf::Text fpsTxt(monoFont_, "FPS: " + std::to_string(fpsValue_), 14);
        fpsTxt.setFillColor(fpsValue_ >= 55 ? sf::Color(165, 235, 165, 220) : sf::Color(245, 200, 110, 220));
        sf::FloatRect fb = fpsTxt.getLocalBounds();
        float fy = (screen_ == Screen::Playing) ? 88.f : 16.f;
        fpsTxt.setPosition({1244.f - fb.size.x - fb.position.x, fy});
        window_.draw(fpsTxt);
    }

    window_.display();
}

void Game::renderSplash() {
    window_.setView(uiView_);
    sf::RectangleShape bg({1280.f, 720.f});
    bg.setFillColor(sf::Color(0, 0, 0));
    window_.draw(bg);
    if (!fontLoaded_) return;

    float alphaStudio = 0.f;
    float alphaCopy = 0.f;
    if (splashTimer_ >= 0.35f && splashTimer_ < 1.05f) {
        alphaStudio = (splashTimer_ - 0.35f) / 0.70f;
    } else if (splashTimer_ >= 1.05f && splashTimer_ < 2.70f) {
        alphaStudio = 1.f;
    } else if (splashTimer_ >= 2.70f && splashTimer_ < kSplashDuration) {
        alphaStudio = 1.f - (splashTimer_ - 2.70f) / (kSplashDuration - 2.70f);
    }

    if (splashTimer_ >= 0.75f && splashTimer_ < 1.35f) {
        alphaCopy = (splashTimer_ - 0.75f) / 0.60f;
    } else if (splashTimer_ >= 1.35f && splashTimer_ < 2.70f) {
        alphaCopy = 1.f;
    } else if (splashTimer_ >= 2.70f && splashTimer_ < kSplashDuration) {
        alphaCopy = 1.f - (splashTimer_ - 2.70f) / (kSplashDuration - 2.70f);
    }

    auto aByte = [](float a) -> std::uint8_t {
        return static_cast<std::uint8_t>(std::clamp(a, 0.f, 1.f) * 255.f);
    };

    if (alphaStudio > 0.005f) {
        sf::Text studioTxt(font_, "TREETIFY STUDIOS", 52);
        studioTxt.setFillColor(sf::Color(255, 255, 255, aByte(alphaStudio)));
        sf::FloatRect sb = studioTxt.getLocalBounds();
        studioTxt.setPosition({(1280.f - sb.size.x) * 0.5f - sb.position.x,
                               315.f - sb.size.y * 0.5f - sb.position.y});
        window_.draw(studioTxt);
    }
    if (alphaCopy > 0.005f) {
        sf::Text copyTxt(monoLoaded_ ? monoFont_ : font_, "(c) 2026 TREETIFY STUDIOS. ALL RIGHTS RESERVED.", 16);
        copyTxt.setFillColor(sf::Color(215, 215, 215, aByte(alphaCopy)));
        sf::FloatRect cb = copyTxt.getLocalBounds();
        copyTxt.setPosition({(1280.f - cb.size.x) * 0.5f - cb.position.x,
                             384.f - cb.position.y * 0.5f - cb.position.y});
        window_.draw(copyTxt);
    }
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

    int dots = (static_cast<int>(elapsed_ * 3.f) % 3) + 1;
    sf::Text loadTxt(monoFont_, "LOADING" + std::string(static_cast<size_t>(dots), '.'), 20);
    loadTxt.setFillColor(sf::Color(195, 200, 210));
    loadTxt.setPosition({1090.f, 665.f});
    window_.draw(loadTxt);
}

void Game::renderLoadingNight() {
    window_.setView(uiView_);
    sf::RectangleShape bg({1280.f, 720.f});
    bg.setFillColor(sf::Color(0, 0, 0));
    window_.draw(bg);
    if (!fontLoaded_) return;

    int dots = (static_cast<int>(elapsed_ * 3.f) % 3) + 1;
    std::string pctStr = "LOADING " + std::to_string(loadingPercent_) + "%" + std::string(static_cast<size_t>(dots), '.');
    sf::Text pctTxt(monoFont_, pctStr, 32);
    pctTxt.setFillColor(sf::Color(242, 244, 248));
    sf::FloatRect pb = pctTxt.getLocalBounds();
    pctTxt.setPosition({(1280.f - pb.size.x) * 0.5f, 300.f});
    window_.draw(pctTxt);

    const float barW = 460.f;
    const float barH = 22.f;
    const float barX = (1280.f - barW) * 0.5f;
    const float barY = 360.f;
    sf::RectangleShape track({barW, barH});
    track.setPosition({barX, barY});
    track.setFillColor(sf::Color(18, 20, 26));
    track.setOutlineThickness(2.f);
    track.setOutlineColor(sf::Color(160, 170, 185));
    window_.draw(track);

    float frac = std::clamp(static_cast<float>(loadingPercent_) / 100.f, 0.f, 1.f);
    if (frac > 0.f) {
        sf::RectangleShape fill({(barW - 6.f) * frac, barH - 6.f});
        fill.setPosition({barX + 3.f, barY + 3.f});
        fill.setFillColor(sf::Color(210, 48, 48));
        window_.draw(fill);
    }

    if (!loadingStageText_.empty()) {
        sf::Text stTxt(monoFont_, loadingStageText_, 16);
        stTxt.setFillColor(sf::Color(170, 178, 190));
        sf::FloatRect sb = stTxt.getLocalBounds();
        stTxt.setPosition({(1280.f - sb.size.x) * 0.5f, 402.f});
        window_.draw(stTxt);
    }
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

    sf::Text ver(monoFont_, "vBETA3", 16);
    ver.setStyle(sf::Text::Bold);
    ver.setFillColor(sf::Color(225, 225, 232));
    ver.setPosition({28.f, 682.f});
    window_.draw(ver);

#ifndef FNN_MOBILE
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
#endif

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

#ifdef FNN_MOBILE
    #ifdef FNN_IOS
    sf::Text hdr(font_, "IPHONE / IPAD TOUCH CONTROLS", 26);
#else
    sf::Text hdr(font_, "MOBILE TOUCH CONTROLS", 26);
#endif
    hdr.setFillColor(sf::Color(245, 225, 225));
    hdr.setPosition({180.f, 24.f});
    window_.draw(hdr);

    // Back button in top-left safe area
    {
        sf::RectangleShape b(btnBackRect_.size);
        b.setPosition(btnBackRect_.position);
        b.setFillColor(sf::Color(26, 22, 30, 220));
        b.setOutlineThickness(1.5f);
        b.setOutlineColor(sf::Color(150, 140, 160));
        window_.draw(b);
        sf::Text bt(monoFont_, "< BACK", 16);
        bt.setFillColor(sf::Color(235, 230, 235));
        bt.setPosition({btnBackRect_.position.x + 22.f, btnBackRect_.position.y + 10.f});
        window_.draw(bt);
    }

    struct ControlGuideItem {
        std::string title;
        std::string desc;
        sf::Color accent;
        int iconType; // 0=Joy, 1=Swipe, 2=Run, 3=Crouch, 4=Light, 5=Door, 6=Cam, 7=Pause
    };
    const std::array<ControlGuideItem, 8> items = {{
        {"MOVEMENT", "Left Joystick: Move around", sf::Color(235, 190, 55), 0},
        {"LOOK AROUND", "Swipe right side to look", sf::Color(175, 195, 230), 1},
        {"RUN", "Hold Joystick + Hold RUN (Right)", sf::Color(85, 215, 125), 2},
        {"CROUCH", "Tap CROUCH (Bottom-Left) to stealth", sf::Color(220, 165, 65), 3},
        {"FLASHLIGHT", "Tap LIGHT to toggle ON / OFF", sf::Color(240, 215, 75), 4},
        {"USE / DOOR", "Near Door/Item: Tap USE / DOOR", sf::Color(75, 195, 225), 5},
        {"CAMERAS", "Tap CAMERAS -> Map -> CLOSE CAM", sf::Color(135, 165, 230), 6},
        {"PAUSE", "Tap PAUSE to freeze game & audio", sf::Color(215, 125, 130), 7}
    }};

    for (size_t i = 0; i < items.size(); ++i) {
        size_t col = i / 4;
        size_t row = i % 4;
        float cx = (col == 0) ? 68.f : 660.f;
        float cy = 78.f + static_cast<float>(row) * 72.f;

        sf::RectangleShape card({556.f, 62.f});
        card.setPosition({cx, cy});
        card.setFillColor(sf::Color(16, 14, 20, 230));
        card.setOutlineThickness(1.5f);
        card.setOutlineColor(sf::Color(65, 55, 70));
        window_.draw(card);

        // Mini icon badge
        sf::RectangleShape badge({44.f, 44.f});
        badge.setPosition({cx + 10.f, cy + 9.f});
        badge.setFillColor(sf::Color(26, 26, 36));
        badge.setOutlineThickness(1.5f);
        badge.setOutlineColor(items[i].accent);
        window_.draw(badge);

        float ix = cx + 32.f;
        float iy = cy + 31.f;
        sf::Color ic = items[i].accent;
        if (items[i].iconType == 0) {
            sf::CircleShape r(13.f); r.setOrigin({13.f, 13.f}); r.setPosition({ix, iy});
            r.setFillColor(sf::Color::Transparent); r.setOutlineThickness(2.f); r.setOutlineColor(ic);
            window_.draw(r);
            sf::CircleShape k(5.f); k.setOrigin({5.f, 5.f}); k.setPosition({ix, iy}); k.setFillColor(ic);
            window_.draw(k);
        } else if (items[i].iconType == 1) {
            sf::RectangleShape line({22.f, 3.f}); line.setOrigin({11.f, 1.5f}); line.setPosition({ix, iy});
            line.setFillColor(ic); window_.draw(line);
            sf::CircleShape d1(4.f); d1.setOrigin({4.f, 4.f}); d1.setPosition({ix - 10.f, iy}); d1.setFillColor(ic); window_.draw(d1);
            sf::CircleShape d2(4.f); d2.setOrigin({4.f, 4.f}); d2.setPosition({ix + 10.f, iy}); d2.setFillColor(ic); window_.draw(d2);
        } else if (items[i].iconType == 2) {
            sf::CircleShape h(4.f); h.setOrigin({4.f, 4.f}); h.setPosition({ix + 4.f, iy - 11.f}); h.setFillColor(ic); window_.draw(h);
            sf::RectangleShape b({3.f, 14.f}); b.setOrigin({1.5f, 0.f}); b.setPosition({ix + 2.f, iy - 7.f});
            b.setRotation(sf::degrees(20.f)); b.setFillColor(ic); window_.draw(b);
            sf::RectangleShape l({14.f, 3.f}); l.setOrigin({7.f, 1.5f}); l.setPosition({ix, iy + 9.f});
            l.setRotation(sf::degrees(-18.f)); l.setFillColor(ic); window_.draw(l);
        } else if (items[i].iconType == 3) {
            sf::CircleShape h(4.f); h.setOrigin({4.f, 4.f}); h.setPosition({ix + 2.f, iy - 5.f}); h.setFillColor(ic); window_.draw(h);
            sf::RectangleShape b({12.f, 4.f}); b.setOrigin({6.f, 2.f}); b.setPosition({ix - 1.f, iy + 3.f});
            b.setRotation(sf::degrees(22.f)); b.setFillColor(ic); window_.draw(b);
            sf::RectangleShape l({14.f, 3.f}); l.setOrigin({7.f, 1.5f}); l.setPosition({ix, iy + 11.f});
            l.setFillColor(ic); window_.draw(l);
        } else if (items[i].iconType == 4) {
            sf::CircleShape bulb(7.f); bulb.setOrigin({7.f, 7.f}); bulb.setPosition({ix, iy - 3.f}); bulb.setFillColor(ic); window_.draw(bulb);
            sf::RectangleShape base({8.f, 8.f}); base.setPosition({ix - 4.f, iy + 4.f}); base.setFillColor(ic); window_.draw(base);
        } else if (items[i].iconType == 5) {
            sf::RectangleShape dr({16.f, 24.f}); dr.setOrigin({8.f, 12.f}); dr.setPosition({ix, iy});
            dr.setFillColor(sf::Color::Transparent); dr.setOutlineThickness(2.f); dr.setOutlineColor(ic); window_.draw(dr);
            sf::CircleShape knob(2.5f); knob.setOrigin({2.5f, 2.5f}); knob.setPosition({ix + 4.f, iy}); knob.setFillColor(ic); window_.draw(knob);
        } else if (items[i].iconType == 6) {
            sf::RectangleShape cam({20.f, 14.f}); cam.setOrigin({10.f, 7.f}); cam.setPosition({ix - 2.f, iy});
            cam.setFillColor(sf::Color::Transparent); cam.setOutlineThickness(2.f); cam.setOutlineColor(ic); window_.draw(cam);
            sf::CircleShape rec(3.f); rec.setOrigin({3.f, 3.f}); rec.setPosition({ix + 4.f, iy - 2.f}); rec.setFillColor(sf::Color(235, 70, 70)); window_.draw(rec);
        } else {
            sf::RectangleShape p1({5.f, 18.f}); p1.setPosition({ix - 7.f, iy - 9.f}); p1.setFillColor(ic); window_.draw(p1);
            sf::RectangleShape p2({5.f, 18.f}); p2.setPosition({ix + 2.f, iy - 9.f}); p2.setFillColor(ic); window_.draw(p2);
        }

        sf::Text secT(font_, items[i].title, 15);
        secT.setFillColor(items[i].accent);
        secT.setPosition({cx + 66.f, cy + 8.f});
        window_.draw(secT);

        sf::Text descT(monoFont_, items[i].desc, 14);
        descT.setFillColor(sf::Color(235, 238, 245));
        descT.setPosition({cx + 66.f, cy + 31.f});
        window_.draw(descT);
    }

    // Synchronized landscape phone touch layout diagram (1:1 mapped from actual HUD rects)
    const float px = 210.f, py = 382.f, pw = 576.f, ph = 306.f;
    sf::RectangleShape phone({pw, ph});
    phone.setPosition({px, py});
    phone.setFillColor(sf::Color(14, 16, 22));
    phone.setOutlineThickness(2.5f);
    phone.setOutlineColor(sf::Color(145, 155, 170));
    window_.draw(phone);

    auto mapRect = [&](const sf::FloatRect& r) -> sf::FloatRect {
        float sx = pw / 1280.f;
        float sy = ph / 720.f;
        return sf::FloatRect({px + r.position.x * sx, py + r.position.y * sy}, {r.size.x * sx, r.size.y * sy});
    };

    // Joystick at exact normalized position (145, 545)
    {
        sf::Vector2f jc{px + 145.f * (pw / 1280.f), py + 545.f * (ph / 720.f)};
        float jr = 75.f * (pw / 1280.f);
        sf::CircleShape joyRing(jr);
        joyRing.setOrigin({jr, jr});
        joyRing.setPosition(jc);
        joyRing.setFillColor(sf::Color(35, 42, 55));
        joyRing.setOutlineThickness(2.f);
        joyRing.setOutlineColor(sf::Color(235, 190, 55));
        window_.draw(joyRing);

        sf::CircleShape joyKnob(jr * 0.42f);
        joyKnob.setOrigin({jr * 0.42f, jr * 0.42f});
        joyKnob.setPosition(jc);
        joyKnob.setFillColor(sf::Color(235, 190, 55));
        window_.draw(joyKnob);
    }

    auto drawTouchTag = [&](const sf::FloatRect& srcRect, const std::string& lbl, sf::Color col) {
        sf::FloatRect mr = mapRect(srcRect);
        sf::RectangleShape r(mr.size);
        r.setPosition(mr.position);
        r.setFillColor(col);
        r.setOutlineThickness(1.5f);
        r.setOutlineColor(sf::Color(225, 230, 240));
        window_.draw(r);
        sf::Text tx(monoFont_, lbl, 10);
        tx.setFillColor(sf::Color(250, 250, 255));
        sf::FloatRect tb = tx.getLocalBounds();
        tx.setPosition({mr.position.x + (mr.size.x - tb.size.x) * 0.5f - tb.position.x,
                        mr.position.y + (mr.size.y - tb.size.y) * 0.5f - tb.position.y});
        window_.draw(tx);
    };

    drawTouchTag(btnPauseRect_, "PAUSE", sf::Color(40, 45, 58));
    drawTouchTag(btnCrouchRect_, "CROUCH", sf::Color(130, 95, 30));
    drawTouchTag(btnSprintRect_, "RUN", sf::Color(40, 115, 68));
    drawTouchTag(btnUseRect_, "USE/DOOR", sf::Color(30, 115, 140));
    drawTouchTag(btnCamRect_, "CAMERAS", sf::Color(45, 55, 78));
    drawTouchTag(btnLightRect_, "LIGHT", sf::Color(150, 130, 35));

    sf::Text swipeTxt(monoFont_, "< SWIPE RIGHT AREA TO LOOK >", 13);
    swipeTxt.setFillColor(sf::Color(195, 210, 230));
    sf::FloatRect swb = swipeTxt.getLocalBounds();
    swipeTxt.setPosition({px + pw * 0.50f - swb.size.x * 0.5f, py + ph * 0.45f});
    window_.draw(swipeTxt);
#else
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
        "1 - 9, 0 - Quick Switch Cameras",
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
    drawKey(kx + 414.f, ky, 34.f, 34.f, "0", false);
    drawKey(kx + 454.f, ky, 68.f, 34.f, "BKSP", false);

    drawKey(kx, ky + 42.f, 52.f, 36.f, "TAB", true);
    const std::array<std::pair<std::string, bool>, 10> r1 = {{
        {"Q", true}, {"W", true}, {"E", true}, {"R", true}, {"T", true},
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
#endif

    sf::RectangleShape goBtn(introGoRect_.size);
    goBtn.setPosition(introGoRect_.position);
    goBtn.setFillColor(introGoPressed_ ? sf::Color(85, 185, 55) : sf::Color(55, 135, 35));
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

#ifndef FNN_MOBILE
    {
        bool sel = (settingsRow_ == 6);
        sf::Text dm(monoFont_, std::string(sel ? "> " : "  ") + "DISPLAY MODE [F11]  :  " + getDisplayModeLabel(), 17);
        dm.setFillColor(sel ? sf::Color(255, 210, 120) : sf::Color(205, 200, 205));
        dm.setPosition({95.f, 402.f});
        window_.draw(dm);
    }
#endif
    {
        bool sel = (settingsRow_ == 7);
        std::ostringstream ss;
        ss << std::fixed << std::setprecision(2) << mouseSens_;
        #ifdef FNN_MOBILE
        sf::Text ms(monoFont_, std::string(sel ? "> " : "  ") + "TOUCH SENSITIVITY   :  " + ss.str(), 17);
#else
        sf::Text ms(monoFont_, std::string(sel ? "> " : "  ") + "MOUSE SENSITIVITY   :  " + ss.str(), 17);
#endif
        ms.setFillColor(sel ? sf::Color(255, 210, 120) : sf::Color(205, 200, 205));
        ms.setPosition({95.f, 432.f});
        window_.draw(ms);
    }
    {
        bool sel = (settingsRow_ == 8);
        sf::Text gq(monoFont_, std::string(sel ? "> " : "  ") + "GRAPHICS QUALITY    :  " + getGraphicsQualityLabel(), 17);
        gq.setFillColor(sel ? sf::Color(255, 210, 120) : sf::Color(205, 200, 205));
        gq.setPosition({95.f, 462.f});
        window_.draw(gq);
    }
    {
        bool sel = (settingsRow_ == 9);
        sf::Text rr(monoFont_, std::string(sel ? "> " : "  ") + "RENDER RESOLUTION   :  " + getRenderScaleLabel(), 17);
        rr.setFillColor(sel ? sf::Color(255, 210, 120) : sf::Color(205, 200, 205));
        rr.setPosition({95.f, 492.f});
        window_.draw(rr);
    }
    {
        bool sel = (settingsRow_ == 10);
        sf::Text rf(monoFont_, std::string(sel ? "> " : "  ") + "FLOOR REFLECTION    :  " + getReflectionLabel(), 17);
        rf.setFillColor(sel ? sf::Color(255, 210, 120) : sf::Color(205, 200, 205));
        rf.setPosition({95.f, 522.f});
        window_.draw(rf);
    }
    {
        bool sel = (settingsRow_ == 11);
        sf::Text bl(monoFont_, std::string(sel ? "> " : "  ") + "RAY BOUNCE LIGHT    :  " + (graphics_.bounceLighting ? "ON" : "OFF"), 17);
        bl.setFillColor(sel ? sf::Color(255, 210, 120) : sf::Color(205, 200, 205));
        bl.setPosition({95.f, 552.f});
        window_.draw(bl);
    }
    {
        bool sel = (settingsRow_ == 12);
        sf::Text vs(monoFont_, std::string(sel ? "> " : "  ") + "V-SYNC              :  " + (graphics_.vsync ? "ON" : "OFF"), 17);
        vs.setFillColor(sel ? sf::Color(255, 210, 120) : sf::Color(205, 200, 205));
        vs.setPosition({95.f, 582.f});
        window_.draw(vs);
    }
    {
        bool sel = (settingsRow_ == 13);
        sf::Text fc(monoFont_, std::string(sel ? "> " : "  ") + "FPS COUNTER         :  " + (graphics_.showFps ? "ON" : "OFF"), 17);
        fc.setFillColor(sel ? sf::Color(255, 210, 120) : sf::Color(205, 200, 205));
        fc.setPosition({95.f, 612.f});
        window_.draw(fc);
    }

    {
        sf::RectangleShape b({btnBackRect_.size.x, btnBackRect_.size.y});
        b.setPosition(btnBackRect_.position);
        b.setFillColor(sf::Color(26, 22, 30, 220));
        b.setOutlineThickness(1.5f);
        b.setOutlineColor(sf::Color(150, 140, 160));
        window_.draw(b);
        sf::Text bt(monoFont_, "< BACK", 16);
        bt.setFillColor(sf::Color(235, 230, 235));
        bt.setPosition({btnBackRect_.position.x + 22.f, btnBackRect_.position.y + 10.f});
        window_.draw(bt);
    }
    #ifdef FNN_MOBILE
    sf::Text hint(monoFont_, "DRAG SLIDERS OR TAP OPTIONS TO ADJUST   |   TAP < BACK TO SAVE", 16);
#else
    sf::Text hint(monoFont_, "[UP/DOWN] SELECT   |   [LEFT/RIGHT or DRAG SLIDER] ADJUST   |   [ESC] SAVE & BACK", 16);
#endif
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

    {
        sf::RectangleShape b({btnBackRect_.size.x, btnBackRect_.size.y});
        b.setPosition(btnBackRect_.position);
        b.setFillColor(sf::Color(26, 22, 30, 220));
        b.setOutlineThickness(1.5f);
        b.setOutlineColor(sf::Color(150, 140, 160));
        window_.draw(b);
        sf::Text bt(monoFont_, "< BACK", 16);
        bt.setFillColor(sf::Color(235, 230, 235));
        bt.setPosition({btnBackRect_.position.x + 22.f, btnBackRect_.position.y + 10.f});
        window_.draw(bt);
    }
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
#ifdef FNN_MOBILE
        body =
            "- Doors (tap USE / DOOR near a door button) and CAMERAS consume Power.\n"
            "- Flashlight (LIGHT button) uses a 4-bar battery. Spare batteries spawn every 3m.\n"
            "- If Office Power reaches 0% (or a rare outage occurs), Doors open & Cameras fail,\n"
            "  and ALL FOUR animatronics patrol in Hunt Mode. Tap CROUCH to stay hidden;\n"
            "  if an animatronic spots your flashlight, tap LIGHT to turn it OFF within 2.0s!\n"
            "- To restore power during a Blackout:\n"
            "  1. Explore the pizzeria and tap USE / DOOR near all 3 glowing Fuses.\n"
            "  2. Bring all 3 Fuses to the Fuse Box in the Power Room and tap USE / DOOR.";
#else
        body =
            "- Doors (press [E] near a door's wall button) and Cameras ([SPACE]) consume Power.\n"
            "- Flashlight ([F]) uses a 4-bar battery (100%). Spare batteries spawn every 3m ([E]).\n"
            "- If Office Power reaches 0% (or a rare outage occurs), Doors open & Cameras fail,\n"
            "  and ALL FOUR animatronics patrol slowly in Hunt Mode. Crouch ([C]) to stay hidden;\n"
            "  if an animatronic spots your flashlight, turn it OFF within 2.0 seconds!\n"
            "- To restore power during a Blackout:\n"
            "  1. Explore the pizzeria to collect all 3 Fuses ([E] near glowing fuses).\n"
            "  2. Bring all 3 Fuses to the Fuse Box in the Power Room and press [E].";
#endif
    } else if (tutorialPage_ == 1) {
        heading = "NIGHTMARE FREDDY  &  WITHERED BONNIE";
#ifdef FNN_MOBILE
        body =
            "- NIGHTMARE FREDDY:\n"
            "  Hunts every 85 seconds and may lurk behind you. Listen for Freddles audio.\n"
            "  Shine your flashlight directly onto his face for 3.0 seconds until he twitches\n"
            "  and retreats - successfully repelling him advances the clock by +1 Hour.\n\n"
            "- WITHERED BONNIE:\n"
            "  Progresses through 4 stages in Backstage (CAM 5). When he reaches Stage 4 and\n"
            "  your flashlight begins flickering, open CAMERAS, select CAM 5 and tap SHOCK BONNIE.\n"
            "  Warning: Shocking him too early triggers an immediate jumpscare.";
#else
        body =
            "- NIGHTMARE FREDDY:\n"
            "  Hunts every 85 seconds and may lurk behind you. Listen for Freddles audio.\n"
            "  Shine your flashlight directly onto his face for 3.0 seconds until he twitches\n"
            "  and retreats - successfully repelling him advances the clock by +1 Hour.\n\n"
            "- WITHERED BONNIE:\n"
            "  Progresses through 4 stages in Backstage (CAM 5). When he reaches Stage 4 and\n"
            "  your flashlight begins flickering, switch to CAM 5 and press [X] or click SHOCK.\n"
            "  Warning: Shocking him too early triggers an immediate jumpscare.";
#endif
    } else {
        heading = "NIGHTMARE CHICA  &  NIGHTMARE FOXY";
#ifdef FNN_MOBILE
        body =
            "- NIGHTMARE CHICA:\n"
            "  Tap & hold Wind Up Music Box on CAM 6 or tap REVERSE MUSIC BOX to recall her.\n"
            "  Chica roams the pizzeria. If you shine your flashlight on her, you have 2.0s to\n"
            "  tap LIGHT off before she charges! Do not rely on the Right Door against Chica.\n\n"
            "- NIGHTMARE FOXY:\n"
            "  Opens Pirate Cove curtains (CAM 1C) across 3 stages, then sprints down the West Hall.\n"
            "  Tap USE / DOOR at the Left Door panel before he arrives! If he slips inside,\n"
            "  shine your flashlight on him for 3.0s to repel him (costs 25% of current power).";
#else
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
#endif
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

    #ifdef FNN_MOBILE
    sf::Text nav(monoFont_, "TAP PREV / NEXT TO SWITCH PAGE   |   TAP < BACK FOR MENU", 16);
#else
    sf::Text nav(monoFont_, "[LEFT / RIGHT] SWITCH PAGE   |   [ESC] BACK TO MAIN MENU", 16);
#endif
    nav.setFillColor(sf::Color(180, 170, 175));
    sf::FloatRect nb = nav.getLocalBounds();
    nav.setPosition({(1280.f - nb.size.x) * 0.5f - nb.position.x, 610.f});
    window_.draw(nav);
}

void Game::renderCustomNight() {
    window_.setView(uiView_);
    sf::RectangleShape bg({1280.f, 720.f});
    bg.setFillColor(sf::Color(10, 6, 10));
    window_.draw(bg);
    if (!fontLoaded_) return;

    sf::Text title(font_, "CUSTOM NIGHT  |  CONFIGURE AI DIFFICULTY (0 - 20)", 34);
    title.setFillColor(sf::Color(245, 225, 225));
    title.setPosition({130.f, 68.f});
    window_.draw(title);

    const std::array<std::string, 4> names = {
        "NIGHTMARE FREDDY", "WITHERED BONNIE", "NIGHTMARE CHICA", "NIGHTMARE FOXY"
    };
    const std::array<int, 4> vals = {
        customDiff_.freddy, customDiff_.bonnie, customDiff_.chica, customDiff_.foxy
    };

    for (size_t i = 0; i < 4; ++i) {
        bool sel = (customRow_ == static_cast<int>(i));
        float y = 195.f + static_cast<float>(i) * 76.f;

        sf::Text nm(font_, (sel ? "> " : "  ") + names[i], 24);
        nm.setFillColor(sel ? sf::Color(255, 210, 120) : sf::Color(220, 215, 225));
        nm.setPosition({155.f, y + 4.f});
        window_.draw(nm);

        sf::RectangleShape mBtn(customMinusRects_[i].size);
        mBtn.setPosition(customMinusRects_[i].position);
        mBtn.setFillColor(sf::Color(35, 22, 26));
        mBtn.setOutlineThickness(1.5f);
        mBtn.setOutlineColor(sf::Color(170, 75, 75));
        window_.draw(mBtn);
        sf::Text mTxt(font_, "-", 26);
        mTxt.setFillColor(sf::Color(245, 245, 245));
        mTxt.setPosition({customMinusRects_[i].position.x + 16.f, y + 2.f});
        window_.draw(mTxt);

        sf::Text vTxt(monoFont_, std::to_string(vals[i]), 24);
        vTxt.setFillColor(sf::Color(255, 235, 160));
        sf::FloatRect vb = vTxt.getLocalBounds();
        vTxt.setPosition({758.f - vb.size.x * 0.5f, y + 5.f});
        window_.draw(vTxt);

        sf::RectangleShape pBtn(customPlusRects_[i].size);
        pBtn.setPosition(customPlusRects_[i].position);
        pBtn.setFillColor(sf::Color(35, 22, 26));
        pBtn.setOutlineThickness(1.5f);
        pBtn.setOutlineColor(sf::Color(170, 75, 75));
        window_.draw(pBtn);
        sf::Text pTxt(font_, "+", 24);
        pTxt.setFillColor(sf::Color(245, 245, 245));
        pTxt.setPosition({customPlusRects_[i].position.x + 14.f, y + 3.f});
        window_.draw(pTxt);

        sf::RectangleShape barBg({220.f, 14.f});
        barBg.setPosition({900.f, y + 12.f});
        barBg.setFillColor(sf::Color(28, 20, 24));
        barBg.setOutlineThickness(1.f);
        barBg.setOutlineColor(sf::Color(90, 70, 75));
        window_.draw(barBg);

        sf::RectangleShape barFill({220.f * (static_cast<float>(vals[i]) / 20.f), 14.f});
        barFill.setPosition({900.f, y + 12.f});
        barFill.setFillColor(vals[i] >= 15 ? sf::Color(235, 55, 55) : sf::Color(210, 145, 65));
        window_.draw(barFill);
    }

    sf::RectangleShape sBtn(customStartRect_.size);
    sBtn.setPosition(customStartRect_.position);
    sBtn.setFillColor(sf::Color(145, 28, 28));
    sBtn.setOutlineThickness(2.f);
    sBtn.setOutlineColor(sf::Color(255, 110, 110));
    window_.draw(sBtn);

    sf::Text sTxt(font_, "START NIGHT", 24);
    sTxt.setFillColor(sf::Color(255, 255, 255));
    sf::FloatRect sb = sTxt.getLocalBounds();
    sTxt.setPosition({customStartRect_.position.x + (customStartRect_.size.x - sb.size.x) * 0.5f,
                      customStartRect_.position.y + 10.f});
    window_.draw(sTxt);

    #ifdef FNN_MOBILE
    sf::Text hint(monoFont_, "TAP - / + TO ADJUST DIFFICULTY   |   TAP START NIGHT   |   TAP < BACK", 15);
#else
    sf::Text hint(monoFont_, "[UP/DOWN] SELECT   |   [LEFT/RIGHT or +/-] ADJUST   |   [ENTER] START   |   [ESC] BACK", 15);
#endif
    hint.setFillColor(sf::Color(175, 165, 170));
    hint.setPosition({155.f, 650.f});
    window_.draw(hint);
}

void Game::renderHUD() {
    window_.setView(uiView_);
    if (!fontLoaded_) return;

    if (!cameras_.isOpen()) {
        sf::RectangleShape clockBg({176.f, 70.f});
        clockBg.setPosition({1064.f, 20.f});
        clockBg.setFillColor(sf::Color(8, 10, 14, 185));
        clockBg.setOutlineThickness(1.f);
        clockBg.setOutlineColor(sf::Color(90, 100, 115, 160));
        window_.draw(clockBg);

        std::string hrStr = (currentHour_ == 0) ? "12 AM" : (std::to_string(currentHour_) + " AM");
        sf::Text timeTxt(font_, hrStr, 30);
        timeTxt.setFillColor(sf::Color(242, 246, 248));
        sf::FloatRect tb = timeTxt.getLocalBounds();
        timeTxt.setPosition({1226.f - tb.size.x - tb.position.x, 24.f});
        window_.draw(timeTxt);

        std::string nightLabel = isCustomNight_ ? "CUSTOM NIGHT" : ("NIGHT " + std::to_string(currentNight_));
        sf::Text nightTxt(monoFont_, nightLabel, 17);
        nightTxt.setFillColor(sf::Color(205, 212, 222));
        sf::FloatRect nb = nightTxt.getLocalBounds();
        nightTxt.setPosition({1226.f - nb.size.x - nb.position.x, 62.f});
        window_.draw(nightTxt);
    }

    std::ostringstream ss;
    if (powerOutage_) {
        ss << "POWER OUTAGE!  |  FUSES HELD: " << heldBatteries_ << "/3"
           << "  |  STAMINA: " << static_cast<int>(stamina_) << "%";
    } else {
        ss << "POWER: " << static_cast<int>(battery_)
           << "%  |  STAMINA: " << static_cast<int>(stamina_) << "%";
        if (animatronics_.getFreddyState() == FreddyState::Hunting) {
            ss << "  |  FREDDY: HUNTING";
        } else {
            ss << "  |  FREDDY IN: " << static_cast<int>(std::ceil(animatronics_.getFreddyCycleTimer())) << "s";
        }

    }

    sf::RectangleShape hudBg({860.f, 30.f});
    hudBg.setPosition({36.f, 672.f});
    hudBg.setFillColor(sf::Color(8, 10, 14, 185));
    window_.draw(hudBg);

    sf::Text hudTxt(monoFont_, ss.str(), 13);
    hudTxt.setFillColor(powerOutage_ ? sf::Color(255, 85, 85) : sf::Color(215, 225, 220));
    hudTxt.setPosition({44.f, 679.f});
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
            const float bx = 36.f;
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

#ifndef FNN_MOBILE
        if (!mouseLocked_) {
            sf::Text ml(monoFont_, "CURSOR UNLOCKED - PRESS [L] OR [TAB] TO LOCK AIM", 14);
            ml.setFillColor(sf::Color(255, 185, 95));
            ml.setPosition({24.f, 22.f});
            window_.draw(ml);
        }
#endif
    }
#ifdef FNN_MOBILE
    renderTouchHUD();
#endif
}

std::string Game::getDeathTip() const {
    static const std::array<std::array<const char*, 3>, 4> kTips = {{
        {{
            "TIP: Listen for Freddles audio - Freddy often lurks behind you.",
            "TIP: Shine your flashlight directly onto Freddy's face for 3.0s to repel him.",
            "TIP: Repelling Nightmare Freddy advances the clock by +1 Hour."
        }},
        {{
            "TIP: Monitor Bonnie's Stage Indicator on the security camera feed (Stage 1 to 4).",
            #ifdef FNN_MOBILE
            "TIP: Shock Bonnie on CAM 5 only when he reaches Stage 4 and your light flickers.",
#else
            "TIP: Shock Bonnie on CAM 5 [X] only when he reaches Stage 4 and your light flickers.",
#endif
            "TIP: Shocking Bonnie too early on Stages 1-3 triggers an instant jumpscare."
        }},
        {{
            "TIP: Turn OFF your flashlight within 2.0s if you shine it on Chica while she roams.",
            #ifdef FNN_MOBILE
            "TIP: Use REVERSE MUSIC BOX on CAM 6 to recall Chica back to the Kitchen.",
#else
            "TIP: Use REVERSE MUSIC BOX [V] on CAM 6 to recall Chica back to the Kitchen.",
#endif
            "TIP: Do not rely on the Right Door against Chica - her Cupcake can slip inside."
        }},
        {{
            "TIP: Watch Pirate Cove (CAM 1C) - when curtains open fully, Foxy is about to sprint.",
            #ifdef FNN_MOBILE
            "TIP: Close the Left Door at the door panel before Nightmare Foxy reaches the Office.",
#else
            "TIP: Shut the Left Door [E] at the door panel before Nightmare Foxy reaches the Office.",
#endif
            "TIP: If Foxy enters the Office, shine your flashlight on him for 3.0s (costs 25% power)."
        }}
    }};
    if (killerIdx_ == 4) {
        #ifdef FNN_MOBILE
        return "TIP: Close the Left Door if Nightmare Cupcake slips out of the Dining Area!";
#else
        return "TIP: Close the Left Door [E] if Nightmare Cupcake slips out of the Dining Area!";
#endif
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
        case Screen::LoadingNight:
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

void Game::renderGameOverScreen() {
    window_.setView(uiView_);
    sf::RectangleShape bg({1280.f, 720.f});
    bg.setFillColor(sf::Color(8, 5, 7));
    window_.draw(bg);
    if (!fontLoaded_) return;

    sf::Text title(font_, "GAME OVER", 54);
    title.setFillColor(sf::Color(240, 65, 65));
    sf::FloatRect tb = title.getLocalBounds();
    title.setPosition({(1280.f - tb.size.x) * 0.5f - tb.position.x, 145.f});
    window_.draw(title);

    std::string subStr = "KILLED BY " + killerName_ +
                         (isCustomNight_ ? " (CUSTOM NIGHT)" : (" ON NIGHT " + std::to_string(currentNight_)));
    sf::Text sub(monoFont_, subStr, 20);
    sub.setFillColor(sf::Color(230, 195, 115));
    sf::FloatRect sb = sub.getLocalBounds();
    sub.setPosition({(1280.f - sb.size.x) * 0.5f - sb.position.x, 225.f});
    window_.draw(sub);

    sf::Text tip(monoFont_, getDeathTip(), 18);
    tip.setFillColor(sf::Color(195, 200, 215));
    sf::FloatRect tipB = tip.getLocalBounds();
    tip.setPosition({(1280.f - tipB.size.x) * 0.5f - tipB.position.x, 315.f});
    window_.draw(tip);

    auto drawActionBtn = [&](const sf::FloatRect& r, const std::string& label, bool pressed, bool disabled,
                             sf::Color normalFill, sf::Color pressFill, sf::Color border) {
        sf::RectangleShape box(r.size);
        box.setPosition(r.position);
        box.setFillColor(disabled ? sf::Color(25, 25, 28) : (pressed ? pressFill : normalFill));
        box.setOutlineThickness(2.5f);
        box.setOutlineColor(disabled ? sf::Color(85, 85, 95) : border);
        window_.draw(box);

        sf::Text txt(font_, label, 26);
        txt.setFillColor(disabled ? sf::Color(120, 120, 130) : sf::Color(250, 250, 255));
        sf::FloatRect b = txt.getLocalBounds();
        txt.setPosition({r.position.x + (r.size.x - b.size.x) * 0.5f - b.position.x,
                         r.position.y + (r.size.y - b.size.y) * 0.5f - b.position.y});
        window_.draw(txt);
    };

    drawActionBtn(btnGameOverRetryRect_, "[ RETRY ]", (gameOverPressedBtn_ == 0), gameOverActionLocked_,
                  sf::Color(32, 85, 44, 240), sf::Color(55, 135, 72, 255), sf::Color(135, 235, 155));
    drawActionBtn(btnGameOverMenuRect_, "[ MAIN MENU ]", (gameOverPressedBtn_ == 1), gameOverActionLocked_,
                  sf::Color(85, 28, 32, 240), sf::Color(135, 48, 54, 255), sf::Color(235, 135, 140));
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


void Game::triggerFlashlightAction() {
    if (flashlightCooldown_ > 0.f) return;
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

void Game::triggerCameraToggleAction() {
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
        touchJoyId_ = -1;
        touchLookId_ = -1;
        touchMoveVec_ = {0.f, 0.f};
        setMouseLocked(!cameras_.isOpen());
    }
}

void Game::triggerInteractAction() {
    bool acted = false;
    if (!cameras_.isOpen()) {
        for (auto& fb : world_.getFlashlightBatteries()) {
            if (!fb.collected && std::hypot(playerPos_.x - fb.x, playerPos_.y - fb.z) < 2.5f) {
                fb.collected = true;
                int curBars = (flashlightBattery_ <= 0.1f) ? 0
                            : std::clamp(static_cast<int>(std::ceil(flashlightBattery_ / 25.f)), 1, 4);
                if (curBars >= 4) {
                    ++reserveBatteries_;
                    saveProgress();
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
            if (!b.collected && heldBatteries_ < 3 && std::hypot(playerPos_.x - b.x, playerPos_.y - b.z) < 2.6f) {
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
}

void Game::handlePrimaryPress(sf::Vector2f uiPos) {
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
            introGoPressed_ = true;
        } else if (btnBackRect_.contains(uiPos)) {
            introGoPressed_ = false;
            screen_ = Screen::MainMenu;
        }
    } else if (screen_ == Screen::Tutorial) {
        if (btnBackRect_.contains(uiPos)) {
            screen_ = Screen::MainMenu;
        } else if (tutorialPage_ > 0 && tutorialPrevRect_.contains(uiPos)) {
            --tutorialPage_;
        } else if (tutorialPage_ < 2 && tutorialNextRect_.contains(uiPos)) {
            ++tutorialPage_;
        }
    } else if (screen_ == Screen::CustomNight) {
        if (btnBackRect_.contains(uiPos)) {
            screen_ = Screen::MainMenu;
            return;
        }
        int* vals[4] = {&customDiff_.freddy, &customDiff_.bonnie, &customDiff_.chica, &customDiff_.foxy};
        for (size_t i = 0; i < 4; ++i) {
            if (customMinusRects_[i].contains(uiPos)) {
                customRow_ = static_cast<int>(i);
                *vals[i] = std::max(0, *vals[i] - 1);
            } else if (customPlusRects_[i].contains(uiPos)) {
                customRow_ = static_cast<int>(i);
                *vals[i] = std::min(20, *vals[i] + 1);
            }
        }
        if (customStartRect_.contains(uiPos)) {
            beginNightWithIntro(6, true);
        }
    } else if (screen_ == Screen::Settings) {
        if (btnBackRect_.contains(uiPos)) {
            saveGraphicsSettings();
            screen_ = Screen::MainMenu;
            return;
        }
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
        if (!hitSlider) {
#ifndef FNN_MOBILE
            if (uiPos.y >= 398.f && uiPos.y <= 427.f) {
                settingsRow_ = 6;
                applyDisplayMode(static_cast<DisplayMode>((static_cast<int>(displayMode_) + 1) % 3));
#else
            if (false) {
#endif
            } else if (uiPos.y >= 428.f && uiPos.y <= 457.f) {
                settingsRow_ = 7;
                mouseSens_ += 0.04f;
                if (mouseSens_ > 0.30f) mouseSens_ = 0.06f;
                audio_.saveSettings();
            } else if (uiPos.y >= 458.f && uiPos.y <= 487.f) {
                settingsRow_ = 8;
                int maxQ = isUltraSupported() ? 4 : 3;
                applyGraphicsPreset(static_cast<GraphicsQuality>((static_cast<int>(graphics_.quality) + 1) % maxQ));
                saveGraphicsSettings();
            } else if (uiPos.y >= 488.f && uiPos.y <= 517.f) {
                settingsRow_ = 9;
                graphics_.renderScalePct = (graphics_.renderScalePct == 50) ? 75 : (graphics_.renderScalePct == 75 ? 100 : 50);
                saveGraphicsSettings();
            } else if (uiPos.y >= 518.f && uiPos.y <= 547.f) {
                settingsRow_ = 10;
                graphics_.floorReflection = (graphics_.floorReflection + 1) % 3;
                saveGraphicsSettings();
            } else if (uiPos.y >= 548.f && uiPos.y <= 577.f) {
                settingsRow_ = 11;
                graphics_.bounceLighting = !graphics_.bounceLighting;
                saveGraphicsSettings();
            } else if (uiPos.y >= 578.f && uiPos.y <= 607.f) {
                settingsRow_ = 12;
                graphics_.vsync = !graphics_.vsync;
                applySyncSettings();
                saveGraphicsSettings();
            } else if (uiPos.y >= 608.f && uiPos.y <= 640.f) {
                settingsRow_ = 13;
                graphics_.showFps = !graphics_.showFps;
                saveGraphicsSettings();
            }
        }
    } else if (screen_ == Screen::Paused) {
        if (btnPauseResumeRect_.contains(uiPos)) {
            resumeFromPause();
        } else if (btnPauseMenuRect_.contains(uiPos)) {
            returnToMainMenu();
        }
    } else if (screen_ == Screen::GameOver) {
        if (!gameOverActionLocked_) {
            if (btnGameOverRetryRect_.contains(uiPos)) {
                gameOverPressedBtn_ = 0;
            } else if (btnGameOverMenuRect_.contains(uiPos)) {
                gameOverPressedBtn_ = 1;
            } else {
                gameOverPressedBtn_ = -1;
            }
        }
    } else if (screen_ == Screen::NightCompleted) {
        sf::FloatRect item0({360.f, 375.f}, {560.f, 38.f});
        sf::FloatRect item1({360.f, 415.f}, {560.f, 38.f});
        if (item0.contains(uiPos)) {
            beginNightWithIntro(currentNight_ + 1, false);
        } else if (item1.contains(uiPos)) {
            returnToMainMenu();
        }
    } else if (screen_ == Screen::FinalVictory) {
        returnToMainMenu();
    }
}

void Game::handlePrimaryRelease(sf::Vector2f uiPos) {
    if (screen_ == Screen::PreNightIntro) {
        if (introGoPressed_ && introGoRect_.contains(uiPos)) {
            introGoPressed_ = false;
            beginNightWithIntro(1, false);
        }
        introGoPressed_ = false;
    } else if (screen_ == Screen::GameOver) {
        if (!gameOverActionLocked_) {
            if (gameOverPressedBtn_ == 0 && btnGameOverRetryRect_.contains(uiPos)) {
                gameOverActionLocked_ = true;
                gameOverPressedBtn_ = -1;
                audio_.stopVoiceLine();
                audio_.stopJumpscare();
                beginNightWithIntro(currentNight_, isCustomNight_);
                return;
            } else if (gameOverPressedBtn_ == 1 && btnGameOverMenuRect_.contains(uiPos)) {
                gameOverActionLocked_ = true;
                gameOverPressedBtn_ = -1;
                returnToMainMenu();
                return;
            }
        }
        gameOverPressedBtn_ = -1;
    }
}

void Game::renderTouchHUD() {
    if (!fontLoaded_) return;
    auto drawBtn = [&](const sf::FloatRect& r, const std::string& label, sf::Color fill, sf::Color outline) {
        sf::RectangleShape box(r.size);
        box.setPosition(r.position);
        box.setFillColor(fill);
        box.setOutlineThickness(2.f);
        box.setOutlineColor(outline);
        window_.draw(box);

        sf::Text txt(monoFont_, label, 15);
        txt.setFillColor(sf::Color(245, 245, 250));
        sf::FloatRect b = txt.getLocalBounds();
        txt.setPosition({
            r.position.x + (r.size.x - b.size.x) * 0.5f - b.position.x,
            r.position.y + (r.size.y - b.size.y) * 0.5f - b.position.y
        });
        window_.draw(txt);
    };

    drawBtn(btnPauseRect_, "PAUSE", sf::Color(15, 18, 24, 190), sf::Color(140, 150, 165, 200));

    if (cameras_.isOpen()) {
        drawBtn(btnCamLightRect_, cameras_.isFlashlightOn() ? "LIGHT ON" : "LIGHT",
                cameras_.isFlashlightOn() ? sf::Color(145, 130, 35, 210) : sf::Color(18, 22, 28, 195),
                sf::Color(220, 210, 130, 220));
        drawBtn(btnCamCloseRect_, "CLOSE CAM", sf::Color(85, 24, 24, 215), sf::Color(235, 120, 120, 230));
        return;
    }

    // Virtual Joystick
    {
        sf::Vector2f center = (touchJoyId_ >= 0) ? touchJoyOrigin_ : sf::Vector2f{145.f, 545.f};
        sf::Vector2f knob = (touchJoyId_ >= 0) ? touchJoyPos_ : center;
        sf::CircleShape ring(75.f);
        ring.setOrigin({75.f, 75.f});
        ring.setPosition(center);
        ring.setFillColor(sf::Color(16, 20, 28, 110));
        ring.setOutlineThickness(2.f);
        ring.setOutlineColor(sf::Color(175, 185, 205, 150));
        window_.draw(ring);

        sf::CircleShape stick(30.f);
        stick.setOrigin({30.f, 30.f});
        stick.setPosition(knob);
        stick.setFillColor(sf::Color(210, 220, 235, 165));
        window_.draw(stick);
    }

    // Stick-figure Running Button (Right side above USE/DOOR, Hold to Run)
    {
        bool joyMoving = (std::abs(touchMoveVec_.x) > 0.12f || std::abs(touchMoveVec_.y) > 0.12f);
        bool activelyRunning = touchSprint_ && joyMoving && !touchCrouch_ && stamina_ > 5.f;
        sf::RectangleShape sBox(btnSprintRect_.size);
        sBox.setPosition(btnSprintRect_.position);
        sBox.setFillColor(activelyRunning ? sf::Color(42, 130, 74, 230)
                        : (touchSprint_ ? sf::Color(35, 85, 58, 215) : sf::Color(18, 22, 28, 185)));
        sBox.setOutlineThickness(2.f);
        sBox.setOutlineColor(activelyRunning ? sf::Color(150, 255, 175, 245)
                           : (touchSprint_ ? sf::Color(125, 215, 150, 225) : sf::Color(160, 180, 195, 195)));
        window_.draw(sBox);

        const float cx = btnSprintRect_.position.x + btnSprintRect_.size.x * 0.5f;
        const float cy = btnSprintRect_.position.y + btnSprintRect_.size.y * 0.44f;
        const sf::Color figCol = touchSprint_ ? sf::Color(255, 255, 255) : sf::Color(225, 232, 240);

        auto drawSeg = [&](sf::Vector2f a, sf::Vector2f b, float thick) {
            sf::Vector2f d = b - a;
            float len = std::hypot(d.x, d.y);
            if (len < 0.5f) return;
            sf::RectangleShape seg({len, thick});
            seg.setOrigin({0.f, thick * 0.5f});
            seg.setPosition(a);
            seg.setRotation(sf::radians(std::atan2(d.y, d.x)));
            seg.setFillColor(figCol);
            window_.draw(seg);
        };

        // Head
        sf::CircleShape head(6.5f);
        head.setOrigin({6.5f, 6.5f});
        head.setPosition({cx + 7.f, cy - 17.f});
        head.setFillColor(figCol);
        window_.draw(head);

        // Leaning torso
        sf::Vector2f neck{cx + 4.f, cy - 10.f};
        sf::Vector2f hip{cx - 4.f, cy + 5.f};
        drawSeg(neck, hip, 3.6f);

        // Forward & trailing arms
        drawSeg(neck, {cx + 14.f, cy - 4.f}, 2.8f);
        drawSeg({cx + 14.f, cy - 4.f}, {cx + 19.f, cy - 11.f}, 2.6f);
        drawSeg(neck, {cx - 8.f, cy - 2.f}, 2.8f);
        drawSeg({cx - 8.f, cy - 2.f}, {cx - 14.f, cy + 5.f}, 2.6f);

        // Striding legs
        drawSeg(hip, {cx + 8.f, cy + 12.f}, 3.2f);
        drawSeg({cx + 8.f, cy + 12.f}, {cx + 15.f, cy + 23.f}, 3.0f);
        drawSeg(hip, {cx - 12.f, cy + 15.f}, 3.2f);
        drawSeg({cx - 12.f, cy + 15.f}, {cx - 21.f, cy + 21.f}, 3.0f);

        sf::Text rLbl(monoFont_, activelyRunning ? "RUNNING" : (touchSprint_ ? "PRESSED" : "RUN"), 11);
        rLbl.setFillColor(figCol);
        sf::FloatRect rb = rLbl.getLocalBounds();
        rLbl.setPosition({cx - rb.size.x * 0.5f - rb.position.x,
                          btnSprintRect_.position.y + btnSprintRect_.size.y - 18.f});
        window_.draw(rLbl);
    }
    // Crouch Button with crouching figure icon (Bottom-left next to Joystick)
    {
        sf::RectangleShape cBox(btnCrouchRect_.size);
        cBox.setPosition(btnCrouchRect_.position);
        cBox.setFillColor(touchCrouch_ ? sf::Color(145, 102, 30, 225) : sf::Color(18, 22, 28, 185));
        cBox.setOutlineThickness(2.f);
        cBox.setOutlineColor(touchCrouch_ ? sf::Color(255, 215, 115, 240) : sf::Color(185, 165, 125, 190));
        window_.draw(cBox);

        const float cx = btnCrouchRect_.position.x + btnCrouchRect_.size.x * 0.5f;
        const float cy = btnCrouchRect_.position.y + btnCrouchRect_.size.y * 0.42f;
        const sf::Color cCol = touchCrouch_ ? sf::Color(255, 248, 225) : sf::Color(225, 220, 205);

        auto drawCSeg = [&](sf::Vector2f a, sf::Vector2f b, float thick) {
            sf::Vector2f d = b - a;
            float len = std::hypot(d.x, d.y);
            if (len < 0.5f) return;
            sf::RectangleShape seg({len, thick});
            seg.setOrigin({0.f, thick * 0.5f});
            seg.setPosition(a);
            seg.setRotation(sf::radians(std::atan2(d.y, d.x)));
            seg.setFillColor(cCol);
            window_.draw(seg);
        };

        sf::CircleShape cHead(5.5f);
        cHead.setOrigin({5.5f, 5.5f});
        cHead.setPosition({cx + 4.f, cy - 11.f});
        cHead.setFillColor(cCol);
        window_.draw(cHead);
        drawCSeg({cx + 2.f, cy - 6.f}, {cx - 6.f, cy + 5.f}, 3.4f);   // hunched back
        drawCSeg({cx - 6.f, cy + 5.f}, {cx + 7.f, cy + 9.f}, 3.2f);   // bent thigh
        drawCSeg({cx + 7.f, cy + 9.f}, {cx + 4.f, cy + 20.f}, 3.0f);  // lower leg
        drawCSeg({cx + 1.f, cy - 2.f}, {cx + 10.f, cy + 4.f}, 2.6f);  // forward arm

        sf::Text cLbl(monoFont_, touchCrouch_ ? "CROUCHING" : "CROUCH", 11);
        cLbl.setFillColor(cCol);
        sf::FloatRect cb = cLbl.getLocalBounds();
        cLbl.setPosition({cx - cb.size.x * 0.5f - cb.position.x,
                          btnCrouchRect_.position.y + btnCrouchRect_.size.y - 18.f});
        window_.draw(cLbl);
    }

    bool canUse = !interactPrompt_.empty();
    drawBtn(btnUseRect_, "USE / DOOR",
            canUse ? sf::Color(30, 115, 140, 220) : sf::Color(18, 22, 28, 180),
            canUse ? sf::Color(120, 235, 255, 240) : sf::Color(135, 145, 160, 180));
    drawBtn(btnCamRect_, "CAMERAS", sf::Color(22, 28, 38, 195), sf::Color(165, 180, 210, 210));
    drawBtn(btnLightRect_, flashlightOn_ ? "LIGHT ON" : "LIGHT",
            flashlightOn_ ? sf::Color(150, 130, 35, 215) : sf::Color(18, 22, 28, 195),
            flashlightOn_ ? sf::Color(255, 235, 120, 235) : sf::Color(165, 175, 190, 200));
}

} // namespace fnn
