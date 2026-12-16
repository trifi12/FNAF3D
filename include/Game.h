#pragma once

#include "Animatronics.h"
#include "AudioManager.h"
#include "DiscordRPC.h"
#include "CameraSystem.h"
#include "ObjModel.h"
#include "ShaderProgram.h"
#include "WorldMap.h"

#include <SFML/Graphics.hpp>
#include <array>
#include <functional>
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
    bool envLightFlicker = true;
    bool dynamicCamInterference = true;
    bool reactiveAnimIdle = true;
    float baseFov = 70.f; // 60..100 deg
    int fpsCapMode = 0;   // 0 = AUTO (VSync/240), 1 = 60 FPS, 2 = 30 FPS
};

enum class Screen {
    Splash,
    MainMenu,
    Chapters,
    PreNightIntro,
    NightIntro,
    Settings,
    Tutorial,
    CustomNight,
    Extras,
    Playing,
    Paused,
    Jumpscare,
    GameOver,
    SixAMSequence,
    Chapter1Ending,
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
    sf::Vector2u lastDrawableSize_{0u, 0u};
    float uiLeft_ = 0.f;
    float uiRight_ = 1280.f;
    float uiTop_ = 0.f;
    float uiBottom_ = 720.f;
    DisplayMode displayMode_ = DisplayMode::Windowed;
    Screen screen_ = Screen::Splash;
    float splashTimer_ = 3.0f;
    static constexpr float kSplashDuration = 3.0f;
    bool settingsFromPause_ = false;
    float shockPendingBlackout_ = 0.f;
    enum class NightClockState {
        NormalGameplay = 0,
        PowerOutage,
        PowerRestored
    };

    struct MenuLightChannel {
        float level = 1.f;
        float timer = 3.f;
        int phase = 0;       // 0=steady, 1=stutter, 2=blackout, 3=snapback
        int burstLeft = 0;
    };

    float menuStaticFlash_ = 0.f;
    float menuLightFlicker_ = 1.f;
    std::array<MenuLightChannel, 3> menuBulbs_{
        MenuLightChannel{0.96f, 2.8f, 0, 0}, // Overhead fluorescent tube
        MenuLightChannel{0.92f, 5.1f, 0, 0}, // Crimson corridor rim light
        MenuLightChannel{0.95f, 3.9f, 0, 0}  // Subtle ambient ballast spill
    };
    int menuLurkerIdx_ = 0;
    float menuLurkerSwapTimer_ = 11.f;
    float menuEyeAlpha_ = 0.f;
    float menuEyeTimer_ = 2.6f;
    bool menuEyesVisible_ = false;
    std::array<float, 8> menuHoverAnim_{0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f};
    std::array<float, 4> envFlickerLevel_{0.f, 0.f, 0.f, 0.f}; // 0=Office, 1=Dining, 2=WestHall, 3=EastHall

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
    sf::Texture vignetteTex_;
    ShaderProgram worldShader_;
    ShadowMap flashlightShadow_;

    ObjModel flashlightModel_;
    bool flashlightModelLoaded_ = false;

    // Hu Tao Player Character + Nightmare Fredbear + Modular Vent Pack + Realistic Forest Trees
    ObjModel hutaoModel_;
    bool hutaoLoaded_ = false;
    ObjModel fredbearModel_;
    bool fredbearLoaded_ = false;
    ObjModel vent4mModel_;
    ObjModel vent2mModel_;
    ObjModel ventCornerModel_;
    ObjModel ventGrateModel_;
    ObjModel ventFanModel_;
    bool ventPackLoaded_ = false;
    std::array<ObjModel, 4> forestTreeModels_; // 0=tree_large_a, 1=tree_large_b, 2=tree_med_a, 3=tree_bush
    std::array<bool, 4> forestTreesLoaded_{false, false, false, false};

    enum class PlayerAnimState {
        Idle = 0,
        Walk,
        Run,
        CrouchEnter,
        CrouchIdle,
        CrouchWalk,
        CrouchExit,
        HoldFlashlight,
        Interact,
        Pickup,
        UseFuse,
        EnterVent,
        VentCrawl,
        ExitVent,
        Captured,
        CinematicReaction
    };
    enum class VentState {
        OutsideVent = 0,
        EnteringVent,
        InsideVent,
        Crawling,
        StoppedInVent,
        ExitingVent
    };
    PlayerAnimState playerAnimState_ = PlayerAnimState::Idle;
    VentState ventState_ = VentState::OutsideVent;
    float playerAnimCycle_ = 0.f;
    float playerActionTimer_ = 0.f;
    float crouchProgress_ = 0.f;     // Unified linear crouch transition progress [0..1] driving BOTH camera & full-body rig
    float playerCrouchBlend_ = 0.f;  // Cubic-eased crouch blend derived directly from crouchProgress_
    float playerFlashAimBlend_ = 1.f;
    float playerMoveSpeed_ = 0.f;
    bool playerMovingNow_ = false;
    bool playerSprintingNow_ = false;
    bool playerCrouchingNow_ = false;
    // Damped spring-physics secondary motion state for Hu Tao skirt/cloth & twin-tails (Part 2.2)
    float clothPitch_ = 0.f;
    float clothPitchVel_ = 0.f;
    float clothRoll_ = 0.f;
    float clothRollVel_ = 0.f;
    float hairPitch_ = 0.f;
    float hairPitchVel_ = 0.f;
    float hairRoll_ = 0.f;
    float hairRollVel_ = 0.f;
    float clothWaveAmp_ = 0.f;
    sf::Vector2f prevAnimPlayerPos_{15.0f, 28.2f};
    float prevAnimPlayerYaw_ = 0.f;
    float playerFlashRaiseBlend_ = 1.f; // Smooth Hand-IK flashlight raise/lower blend (1=ON aimed, 0=OFF relaxed carry)

    AudioManager audio_;
    WorldMap world_;
    CameraSystem cameras_;
    AnimatronicManager animatronics_;
    std::mt19937 rng_;
    std::vector<DustMote> dust_;

    // Player & Survival State (Hu Tao 2.28m taller fuller proportions -> 2.06m standing eye, 1.50m crouch eye)
    static constexpr float kPlayerStandingEyeH = 2.06f;
    static constexpr float kPlayerCrouchEyeH   = 1.50f;
    static constexpr float kPlayerColliderRadius = 0.42f;
    sf::Vector2f playerPos_{15.0f, 28.2f};
    float playerYaw_ = 0.f;
    float playerPitch_ = 0.f;
    float eyeHeight_ = kPlayerStandingEyeH;
    float headBob_ = 0.f;
    float walkBlend_ = 0.f;
    float sprintBlend_ = 0.f;
    bool staminaExhausted_ = false;
    float cameraRoll_ = 0.f;
    float currentFov_ = 70.f;
    float cameraShakeTimer_ = 0.f;
    float cameraShakeAmp_ = 0.f;
    int lastWatchedCamIdx_ = -1;
    int lastWatchedCamMask_ = 0;
    float mouseSens_ = 0.14f;
    float touchSens_ = 0.24f;
    bool mouseLocked_ = false;

    // Multi-Touch Mobile Controls state (iOS + Desktop Touch Preview)
    int touchMoveFinger_ = -1;
    sf::Vector2f touchStickOrigin_{180.f, 540.f};
    sf::Vector2f touchStickVec_{0.f, 0.f};
    int touchLookFinger_ = -1;
    sf::Vector2f touchLookLast_{0.f, 0.f};
    int touchWindFinger_ = -1;
    bool touchCrouchToggled_ = false;
    bool touchRunToggled_ = false;
    float touchBtnScale_ = 1.0f;
    float touchBtnAlpha_ = 0.88f;
    sf::FloatRect touchFlashRect_{{1086.f, 534.f}, {92.f, 92.f}};
    sf::FloatRect touchInteractRect_{{974.f, 488.f}, {96.f, 74.f}};
    sf::FloatRect touchCrouchRect_{{974.f, 574.f}, {96.f, 58.f}};
    sf::FloatRect touchRunRect_{{974.f, 396.f}, {96.f, 74.f}};
    sf::FloatRect touchCamRect_{{1086.f, 444.f}, {92.f, 76.f}};
    sf::FloatRect touchPauseRect_{{1168.f, 22.f}, {66.f, 46.f}};
    sf::FloatRect touchCamCloseRect_{{520.f, 622.f}, {240.f, 54.f}};
    sf::FloatRect endPrimaryBtnRect_{{420.f, 488.f}, {204.f, 48.f}};
    sf::FloatRect endSecondaryBtnRect_{{656.f, 488.f}, {204.f, 48.f}};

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
    bool windingMusicBox_ = false;

    // Power Outage & 3-Fuse Restoration
    bool powerOutage_ = false;
    NightClockState nightClockState_ = NightClockState::NormalGameplay;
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
    int extrasIdx_ = 0;
    int extrasPoseMode_ = 0;  // 0=ACTIVE IDLE, 1=HOSTILE, 2=SHUTDOWN
    int extrasLightMode_ = 0; // 0=CRIMSON, 1=STUDIO, 2=DARK EYES
    float extrasYawDeg_ = 14.f;
    bool extrasDragging_ = false;
    float extrasLastMouseX_ = 0.f;
    bool extrasNight6Hover_ = false;
    int chapterSelIdx_ = 0;
    float chapterLockFlashTimer_ = 0.f;
    int chapterLockFlashIdx_ = -1;
    std::string devSkipBuf_;

    // Chapter 1 Interactive 3D Ending Cutscene (End of Night 5)
    int endingPhase_ = 0; // 0=OfficeBreach, 1=RunToVent, 2=VentCrawl, 3=DarkWoods, 4=Chapter1Complete
    float endingTimer_ = 0.f;
    float endingPhaseTimer_ = 0.f;
    float endingProgress_ = 0.f;
    float endingChaserDist_ = 7.5f;
    float endingYaw_ = 0.f;
    float endingPitch_ = 0.f;
    float endingBob_ = 0.f;
    float endingFlashIntensity_ = 1.f;
    float endingFadeAlpha_ = 0.f;
    bool endingVentBangDone_ = false;
    bool endingWoodsTwigDone_ = false;
    bool endingStalkerFlashDone_ = false;
    bool endingTouchForward_ = false;
    int endingMoveFinger_ = -1;
    int endingLookFinger_ = -1;
    sf::Vector2f endingLookLast_{0.f, 0.f};
    sf::FloatRect endingFlashBtnRect_{{1086.f, 534.f}, {102.f, 84.f}};
    sf::FloatRect endingSkipBtnRect_{{1060.f, 8.f}, {150.f, 42.f}};
    sf::FloatRect endingMenuBtnRect_{{660.f, 412.f}, {220.f, 54.f}};
    bool appSuspendedAudio_ = false;
    bool endingFlashlightOn_ = true;
    int endingBreachCut_ = 0;
    float endingDragZ_ = 0.f;
    float endingFreddyCaptureT_ = 0.f;      // Synchronized Freddy capture & pull sequence timer
    bool endingFredbearGlimpseShown_ = false;
    bool endingFredbearGlimpseGone_ = false;
    float endingFredbearGlimpseTimer_ = 0.f;
    float endingFredbearGlimpseZ_ = -14.5f;
    float endingTeleportFlashTimer_ = 0.f;  // Short horror glitch/blackout blink when Fredbear teleports out & back
    bool endingFredbearTriggered_ = false;  // Single-trigger guard for Nightmare Fredbear Final Cinematic
    bool endingFredbearLaughPlayed_ = false;
    bool endingCompleteTriggered_ = false;  // Single-trigger guard for Chapter 1 Complete
    float endingFredbearTimer_ = 0.f;       // Continuous Fredbear cinematic timeline (0..7.2s)
    float endingCamRollDeg_ = 0.f;          // Smooth camera roll/tilt during Fredbear swipe reaction
    float endingCamLowerY_ = 0.f;           // Smooth camera stagger drop
    float endingVignetteExtra_ = 0.f;       // Progressive darkening/blur vignette on swipe impact
    std::string interactPrompt_;

    std::array<sf::FloatRect, 8> mainMenuRects_;
    std::array<sf::FloatRect, 3> chapterCardRects_;
    sf::FloatRect chaptersBackRect_{{1086.f, 38.f}, {136.f, 36.f}};
    std::array<sf::FloatRect, 5> extrasTabRects_;
    sf::FloatRect extrasPoseRect_{{62.f, 594.f}, {220.f, 38.f}};
    sf::FloatRect extrasLightRect_{{296.f, 594.f}, {235.f, 38.f}};
    sf::FloatRect extrasNight6Rect_{{616.f, 578.f}, {576.f, 54.f}};
    sf::FloatRect extrasBackRect_{{1090.f, 40.f}, {132.f, 36.f}};
    sf::FloatRect pauseResumeRect_{{460.f, 318.f}, {360.f, 44.f}};
    sf::FloatRect pauseSettingsRect_{{460.f, 374.f}, {360.f, 44.f}};
    sf::FloatRect pauseMenuRect_{{460.f, 430.f}, {360.f, 44.f}};
    int pauseHoverIdx_ = -1;
    std::array<sf::FloatRect, 5> sliderRects_;
    std::array<sf::FloatRect, 10> settingsToggleRects_;
    sf::FloatRect settingsBackRect_{{1086.f, 38.f}, {136.f, 36.f}};
    int mobileSettingsTab_ = 0; // 0 = AUDIO & CONTROLS, 1 = GRAPHICS & IMMERSION
    std::array<sf::FloatRect, 2> mobileSettingsTabRects_;
    std::array<sf::FloatRect, 5> mobileSliderRects_;
    std::array<sf::FloatRect, 8> mobileToggleRects_;
    sf::FloatRect mobileBackBtnRect_{{1042.f, 24.f}, {180.f, 52.f}};
    sf::FloatRect introGoRect_{{1045.f, 555.f}, {175.f, 110.f}};
    std::array<sf::FloatRect, 3> tutorialTabRects_;
    sf::FloatRect tutorialBackRect_{{1086.f, 38.f}, {136.f, 36.f}};
    sf::FloatRect tutorialPrevRect_{{62.f, 622.f}, {166.f, 42.f}};
    sf::FloatRect tutorialNextRect_{{1052.f, 622.f}, {166.f, 42.f}};
    sf::FloatRect customBackRect_{{1086.f, 26.f}, {136.f, 36.f}};
    float lockedFlashTimer_ = 0.f;
    int lockedFlashIdx_ = -1;
    std::array<sf::FloatRect, 4> customPortraitRects_;
    std::array<sf::FloatRect, 4> customToggleRects_;
    std::array<sf::FloatRect, 4> customMinusRects_;
    std::array<sf::FloatRect, 4> customPlusRects_;
    std::array<int, 4> customSavedVals_{10, 10, 10, 10};
    std::array<float, 4> customSmoothLevels_{10.f, 10.f, 10.f, 10.f};
    std::array<sf::FloatRect, 5> customPresetRects_;
    int customPresetIdx_ = -1;
    int customHoverPreset_ = -1;
    int customHoverCard_ = -1;
    int customHoverAction_ = -1; // 0=random, 1=reset, 2=start
    sf::FloatRect customRandomRect_{{670.f, 618.f}, {140.f, 44.f}};
    sf::FloatRect customResetRect_{{824.f, 618.f}, {130.f, 44.f}};
    sf::FloatRect customStartRect_{{974.f, 612.f}, {210.f, 54.f}};

    void loadSave();
    void saveProgress() const;
    void loadGraphicsSettings();
    void saveGraphicsSettings() const;
    void applyGraphicsPreset(GraphicsQuality q);
    void applyAnisotropySettings();
    void applySyncSettings();
    void initProceduralVignette();
    void triggerCameraShake(float durationSec, float ampDeg);
    std::string getGraphicsQualityLabel() const;
    std::string getReflectionLabel() const;
    void applyDisplayMode(DisplayMode mode);
    void setupViewport();
    sf::Vector2u getDrawableSize() const;
    sf::Vector2f mapInputToUi(sf::Vector2i pixelPos) const;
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
    void updatePlayerAnimation(float dt, bool moving, bool sprinting, bool crouching);
    AnimPose buildPlayerAnimPose(bool hideHeadForFP) const;
    void renderHuTaoAt(sf::Vector3f worldPos, float modelYawDeg, bool hideHeadForFP, bool withHeldFlashlight, const AnimPose* overridePose = nullptr) const;
    void renderRestroomMirrorPass(sf::Vector3f camPos, bool useFlashlight, bool useShader, bool cameraLightMode, const std::function<void()>& applyLights, const std::function<void(float, bool, const float*)>& bindShader);
    void evaluateVentSpline(float progress01, sf::Vector3f& outPos, float& outPathYawDeg) const;
    void renderSplash();
    void renderMainMenu();
    void renderChapters();
    void syncDiscordPresence();
    void renderPreNightIntro();
    void renderNightIntro();
    void renderSettings();
    void renderTutorial();
    void renderCustomNight();
    void renderExtras();
    void renderHUD();
    void renderSixAMSequence();
    void triggerDevSkipTo6AM();
    void startChapter1Ending();
    void updateChapter1Ending(float dt);
    void renderChapter1Ending();
    void renderEndScreen(const std::string& title, const std::string& sub, const std::vector<std::string>& items);
    std::string getDisplayModeLabel() const;
    std::string getFpsCapLabel() const;
    std::string getDeathTip() const;
    void updateSliderFromMouse(sf::Vector2f uiPos);
    void drawCrtOverlay(std::uint8_t scanAlpha = 36, std::uint8_t vigAlpha = 145);
    void drawFullScreenBg(sf::Color col);
    sf::Text makeCrispText(const sf::Font& font, const std::string& str, unsigned int logicalPx) const;
    bool isMenuItemLocked(int idx) const;
    void updateSafeAreaTouchLayout();
    void resetTouchState();
    void performFlashlightToggle();
    void performCameraToggle();
    void performInteractAction();
    void handleUiPrimaryPress(sf::Vector2f uiPos, bool fromTouch);
    void handleUiPointerMove(sf::Vector2f uiPos, bool fromTouch);
    void handleUiPrimaryRelease();
    void renderTouchControlsHUD();

    std::string lastCrashBanner_;
};

} // namespace fnn
