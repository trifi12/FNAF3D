#pragma once

#include "Animatronics.h"
#include "AudioManager.h"
#include "DiscordRPC.h"
#include "CameraSystem.h"
#include "ObjModel.h"
#include "WorldMap.h"

#include <SFML/Graphics.hpp>
#include <array>
#include <random>
#include <string>
#include <vector>

namespace fnn {

enum class DisplayMode {
    Windowed = 0,
    WindowedFullscreen,
    Fullscreen
};

enum class GraphicsQuality {
    Low = 0,
    Medium,
    High,
    Ultra
};

struct GraphicsSettings {
    GraphicsQuality quality = GraphicsQuality::High;
    int floorReflection = 1; // 0 = OFF, 1 = SOFT, 2 = CRISP
    bool bounceLighting = true;
    bool specularSheen = true;
    bool vsync = true;
    bool showFps = false;
};

enum class Screen {
    MainMenu,
    PreNightIntro,
    NightIntro,
    Settings,
    Tutorial,
    CustomNight,
    Playing,
    Paused,
    Jumpscare,
    GameOver,
    SixAMSequence,
    NightCompleted,
    FinalVictory
};

struct DustMote {
    float x, y, z;
    float vx, vy, vz;
};

class Game {
public:
    Game();
    void run();

private:
    sf::RenderWindow window_;
    sf::View uiView_;
    DisplayMode displayMode_ = DisplayMode::Windowed;
    Screen screen_ = Screen::MainMenu;

    sf::Font font_;
    sf::Font monoFont_;
    bool fontLoaded_ = false;
    bool monoLoaded_ = false;
    sf::Texture menuBgTex_;
    DiscordRPC discordRpc_;
    int fpsValue_ = 0;
    float fpsAccum_ = 0.f;
    int fpsFrames_ = 0;
    sf::Texture staticTex_;

    ObjModel flashlightModel_;
    bool flashlightModelLoaded_ = false;

    AudioManager audio_;
    WorldMap world_;
    CameraSystem cameras_;
    AnimatronicManager animatronics_;
    std::mt19937 rng_;
    std::vector<DustMote> dust_;

    // Player & Survival State (1.75m height -> 1.62m eye)
    sf::Vector2f playerPos_{15.0f, 28.2f};
    float playerYaw_ = 0.f;
    float playerPitch_ = 0.f;
    float eyeHeight_ = 1.62f;
    float headBob_ = 0.f;
    float walkBlend_ = 0.f;
    float mouseSens_ = 0.14f;
    bool mouseLocked_ = false;

    float stamina_ = 100.f;
    float battery_ = 100.f;
    float musicBox_ = 100.f;
    bool flashlightOn_ = true;
    float flashlightCooldown_ = 0.f;
    float flashlightMalfunctionTimer_ = 0.f;
    float flashlightIntensity_ = 1.f;
    float flashlightSwayYaw_ = 0.f;
    float flashlightSwayPitch_ = 0.f;
    sf::Vector3f smoothedBounceHit_{15.f, 1.5f, 24.f};
    float smoothedBounceStr_ = 0.f;
    static constexpr float kSecondsPerHour = 60.0f; // Unified 6-minute night clock (60s per AM)
    static constexpr float kFlashlightDrainPerSec = 0.15f; // ~50% (2 bars) remaining at 4 AM (~340s) if left ON continuously
    static constexpr float kBatteryAutoUseDelay = 1.50f;
    float flashlightBattery_ = 100.f;
    int flashlightPrevBars_ = 4;
    int flashlightDropBarIdx_ = -1;
    float flashlightDropAnimTimer_ = 0.f;
    int reserveBatteries_ = 0;
    int savedReserveBatteries_ = 0;
    bool batteryAutoPending_ = false;
    float batteryAutoDelayTimer_ = 0.f;
    float batteryRestoreAnimTimer_ = 0.f;
    int batteryRestoreBarIdx_ = -1;
    float flashlightSpawnTimer_ = 180.f;
    float freddyRedOverlayAlpha_ = 0.f;
    bool windingMusicBox_ = false;

    // Power Outage & 3-Fuse Restoration
    bool powerOutage_ = false;
    int heldBatteries_ = 0;
    int installedBatteries_ = 0;
    float nightElapsed_ = 0.f;
    bool randomOutageScheduled_ = false;
    bool randomOutageTriggered_ = false;
    float randomOutageTriggerTime_ = 9999.f;

    int currentHour_ = 0; // 0..6 (12 AM .. 6 AM)
    int currentNight_ = 1;
    int highestUnlockedNight_ = 1; // 1..6 (6 = Night 6 unlocked)
    bool night5Completed_ = false;
    bool night6Completed_ = false;
    bool custom2020Completed_ = false;
    GraphicsSettings graphics_;
    bool isCustomNight_ = false;
    CustomDifficulty customDiff_{10, 10, 10, 10};

    // Centralized Night Introduction transition state
    int pendingNight_ = 1;
    bool pendingCustom_ = false;
    float nightIntroTimer_ = 0.f;
    static constexpr float kNightIntroDuration = 3.0f;

    float elapsed_ = 0.f;
    float deleteHoldTimer_ = 0.f;
    float jumpscareTimer_ = 0.f;
    static constexpr float kJumpscareDuration = 1.75f;
    float victoryTimer_ = 0.f;
    static constexpr float kVictoryDuration = 11.0f;
    int killerIdx_ = 0;
    int deathTipCount_ = 0;
    std::string killerName_;
    bool gameOverVoiceActive_ = false;
    int menuIdx_ = 0;
    int settingsRow_ = 0;
    bool draggingSlider_ = false;
    int tutorialPage_ = 0;
    int customRow_ = 0;
    std::string interactPrompt_;

    std::array<sf::FloatRect, 7> mainMenuRects_;
    std::array<sf::FloatRect, 6> sliderRects_;
    sf::FloatRect introGoRect_{{1045.f, 555.f}, {175.f, 110.f}};
    sf::FloatRect tutorialPrevRect_{{95.f, 598.f}, {170.f, 44.f}};
    sf::FloatRect tutorialNextRect_{{1015.f, 598.f}, {170.f, 44.f}};
    std::array<sf::FloatRect, 4> customPortraitRects_;
    std::array<sf::FloatRect, 4> customToggleRects_;
    std::array<sf::FloatRect, 4> customMinusRects_;
    std::array<sf::FloatRect, 4> customPlusRects_;
    std::array<int, 4> customSavedVals_{10, 10, 10, 10};
    std::array<float, 4> customSmoothLevels_{10.f, 10.f, 10.f, 10.f};
    std::array<sf::FloatRect, 5> customPresetRects_;
    int customPresetIdx_ = -1;
    sf::FloatRect customRandomRect_{{670.f, 618.f}, {140.f, 44.f}};
    sf::FloatRect customResetRect_{{824.f, 618.f}, {130.f, 44.f}};
    sf::FloatRect customStartRect_{{974.f, 612.f}, {210.f, 54.f}};

    void loadSave();
    void saveProgress() const;
    void loadGraphicsSettings();
    void saveGraphicsSettings() const;
    void applyGraphicsPreset(GraphicsQuality q);
    void applySyncSettings();
    std::string getGraphicsQualityLabel() const;
    std::string getReflectionLabel() const;
    void applyDisplayMode(DisplayMode mode);
    void setupViewport();
    void setMouseLocked(bool locked);
    void beginNightWithIntro(int night, bool custom = false);
    void startNight(int night, bool custom = false);
    void returnToMainMenu();
    void triggerPowerOutage();
    void triggerShock();
    void unbindSfmlGLState();

    void processEvents();
    void update(float dt);
    void render();
    void render3DWorld(sf::Vector3f camPos, float camYaw, float camPitch, float fovDeg, float lightIntensity, bool cameraLightMode);
    void renderMainMenu();
    void syncDiscordPresence();
    void renderPreNightIntro();
    void renderNightIntro();
    void renderSettings();
    void renderTutorial();
    void renderCustomNight();
    void renderHUD();
    void renderSixAMSequence();
    void renderEndScreen(const std::string& title, const std::string& sub, const std::vector<std::string>& items);
    std::string getDisplayModeLabel() const;
    std::string getDeathTip() const;
    void updateSliderFromMouse(sf::Vector2f uiPos);
};

} // namespace fnn
