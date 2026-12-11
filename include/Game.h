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
    Low = 0,     // Performance
    Medium,      // Balanced
    High,        // High
    Ultra        // Ultra (if supported)
};

struct GraphicsSettings {
    GraphicsQuality quality = GraphicsQuality::High;
    int renderScalePct = 100; // 50, 75, 100
    int floorReflection = 1;  // 0 = OFF, 1 = SOFT, 2 = CRISP
    bool bounceLighting = true;
    bool specularSheen = true;
    bool vsync = true;
    bool showFps = false;
};

enum class Screen {
    Splash,
    MainMenu,
    PreNightIntro,
    NightIntro,
    LoadingNight,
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
    sf::RenderTexture worldRT_;
    DisplayMode displayMode_ = DisplayMode::Windowed;
    Screen screen_ = Screen::Splash;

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
    static constexpr float kFlashlightDrainPerSec = 0.15f;
    static constexpr float kBatteryAutoUseDelay = 1.50f;
    float flashlightBattery_ = 100.f;
    int flashlightPrevBars_ = 4;
    int flashlightDropBarIdx_ = -1;
    float flashlightDropAnimTimer_ = 0.f;
    int reserveBatteries_ = 0;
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
    int highestUnlockedNight_ = 1;
    bool night5Completed_ = false;
    bool night6Completed_ = false;
    bool custom2020Completed_ = false;
    GraphicsSettings graphics_;
    bool isCustomNight_ = false;
    CustomDifficulty customDiff_{10, 10, 10, 10};

    // Centralized Night Introduction & Splash state
    float splashTimer_ = 0.f;
    static constexpr float kSplashDuration = 3.4f;
    int pendingNight_ = 1;
    bool pendingCustom_ = false;
    float nightIntroTimer_ = 0.f;
    int loadingStep_ = 0;
    int loadingPercent_ = 0;
    std::string loadingStageText_;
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
    int gameOverPressedBtn_ = -1;
    bool gameOverActionLocked_ = false;
    int menuIdx_ = 0;
    int settingsRow_ = 0;
    bool draggingSlider_ = false;
    bool introGoPressed_ = false;
    int tutorialPage_ = 0;
    int customRow_ = 0;
    std::string interactPrompt_;

    std::array<sf::FloatRect, 7> mainMenuRects_;
    std::array<sf::FloatRect, 6> sliderRects_;
    sf::FloatRect introGoRect_{{1030.f, 560.f}, {190.f, 100.f}};
    sf::FloatRect tutorialPrevRect_{{95.f, 598.f}, {170.f, 44.f}};
    sf::FloatRect tutorialNextRect_{{1015.f, 598.f}, {170.f, 44.f}};
    std::array<sf::FloatRect, 4> customMinusRects_;
    std::array<sf::FloatRect, 4> customPlusRects_;
    sf::FloatRect customStartRect_{{490.f, 560.f}, {300.f, 52.f}};

    // Game Over & Pause touch/mouse buttons (zero overlap, 1-to-1 hitboxes)
    sf::FloatRect btnGameOverRetryRect_{{250.f, 470.f}, {340.f, 86.f}};
    sf::FloatRect btnGameOverMenuRect_{{690.f, 470.f}, {340.f, 86.f}};
    sf::FloatRect btnPauseResumeRect_{{380.f, 380.f}, {230.f, 68.f}};
    sf::FloatRect btnPauseMenuRect_{{670.f, 380.f}, {230.f, 68.f}};

    // Mobile Touch controls (all kept within 1280x720 safe area, zero overlap)
    int touchJoyId_ = -1;
    sf::Vector2f touchJoyOrigin_{145.f, 545.f};
    sf::Vector2f touchJoyPos_{145.f, 545.f};
    sf::Vector2f touchMoveVec_{0.f, 0.f};
    int touchLookId_ = -1;
    sf::Vector2f touchLookLast_{0.f, 0.f};
    int touchSprintId_ = -1;
    bool touchCrouch_ = false;
    bool touchSprint_ = false;
    sf::FloatRect btnPauseRect_{{586.f, 24.f}, {108.f, 40.f}};
    sf::FloatRect btnCrouchRect_{{274.f, 502.f}, {108.f, 86.f}};
    sf::FloatRect btnSprintRect_{{1104.f, 224.f}, {116.f, 92.f}};
    sf::FloatRect btnUseRect_{{1094.f, 344.f}, {132.f, 60.f}};
    sf::FloatRect btnCamRect_{{1094.f, 422.f}, {132.f, 60.f}};
    sf::FloatRect btnLightRect_{{1094.f, 500.f}, {132.f, 60.f}};
    sf::FloatRect btnCamLightRect_{{534.f, 474.f}, {184.f, 74.f}};
    sf::FloatRect btnCamCloseRect_{{534.f, 566.f}, {184.f, 74.f}};
    sf::FloatRect btnBackRect_{{36.f, 24.f}, {116.f, 42.f}};

    void triggerFlashlightAction();
    void triggerCameraToggleAction();
    void triggerInteractAction();
    void handlePrimaryPress(sf::Vector2f uiPos);
    void handlePrimaryRelease(sf::Vector2f uiPos);
    void enterPause();
    void resumeFromPause();
    void renderTouchHUD();

    void loadSave();
    void saveProgress() const;
    void loadGraphicsSettings();
    void saveGraphicsSettings() const;
    void applyGraphicsPreset(GraphicsQuality q);
    void applySyncSettings();
    bool isUltraSupported() const;
    std::string getGraphicsQualityLabel() const;
    std::string getRenderScaleLabel() const;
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
    void renderSplash();
    void render3DWorld(sf::Vector3f camPos, float camYaw, float camPitch, float fovDeg, bool useFlashlight, bool cameraLightMode);
    void render3DSceneBody(unsigned int targetW, unsigned int targetH, sf::Vector3f camPos, float camYaw, float camPitch, float fovDeg, bool useFlashlight, bool cameraLightMode);
    void renderMainMenu();
    void syncDiscordPresence();
    void renderPreNightIntro();
    void renderNightIntro();
    void renderLoadingNight();
    void finishNightSetup();
    void renderSettings();
    void renderTutorial();
    void renderCustomNight();
    void renderHUD();
    void renderSixAMSequence();
    void renderGameOverScreen();
    void renderEndScreen(const std::string& title, const std::string& sub, const std::vector<std::string>& items);
    std::string getDisplayModeLabel() const;
    std::string getDeathTip() const;
    void updateSliderFromMouse(sf::Vector2f uiPos);
};

} // namespace fnn
