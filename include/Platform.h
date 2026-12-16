#pragma once

#include <string>

#if defined(__APPLE__)
#include <TargetConditionals.h>
#if defined(TARGET_OS_IOS) && TARGET_OS_IOS
#define FNN_IOS 1
#endif
#endif

#if defined(__ANDROID__)
#define FNN_ANDROID 1
#endif

#if defined(FNN_IOS) || defined(FNN_ANDROID)
#define FNN_MOBILE 1
#define FNN_GLES 1
#endif

namespace fnn {

struct SafeAreaInsets {
    // Normalized fractions of the viewport [0..0.25]
    float left = 0.f;
    float right = 0.f;
    float top = 0.f;
    float bottom = 0.f;
};

enum class HapticKind {
    Light = 0,     // UI tap, flashlight click, camera switch
    Medium,        // Blast door slam, battery/fuse pickup
    Heavy,         // Bonnie shock, warning pulse
    Jumpscare      // Intense multi-pulse horror feedback
};

class Platform {
public:
    // Called once at startup before creating the window or loading audio/assets
    static void initialize();

    // Configure audio session / audio focus (AVAudioSession on iOS, AudioManager on Android)
    static void initAudioSession();

    // Platform queries
    static bool isIOS();
    static bool isAndroid();
    static bool isMobile();
    static bool isTouchControlsEnabled();
    static void setDesktopTouchPreview(bool enabled);

    // Resolve read-only asset path (App Bundle on iOS, APK relative path on Android, relative on desktop)
    static std::string assetPath(const std::string& relativePath);

    // Read an asset file into memory (uses AAssetManager on Android, std::ifstream on iOS/desktop)
    static bool readAssetFile(const std::string& path, std::string& outBytes);

    // Resolve writable save/config path (Documents/ on iOS, internalDataPath on Android, working dir on desktop)
    static std::string savePath(const std::string& filename);

    // Safe area insets for Notch / Dynamic Island / Punch-hole camera / Navigation bar
    static SafeAreaInsets getSafeAreaInsets();

    // Trigger platform haptics (UIImpactFeedbackGenerator on iOS, VibrationEffect on Android)
    static void triggerHaptic(HapticKind kind);

    // Keep screen awake during active survival nights
    static void setIdleTimerDisabled(bool disabled);

    // Enforce native fullscreen, edge-to-edge layout, cutout mode & hidden system bars on mobile
    static void configureNativeWindow();

    // Native display density / backing scale factor
    static float getDisplayScale();

    // True backing framebuffer pixel dimensions on mobile
    static bool getBackingPixelSize(unsigned int& outW, unsigned int& outH);

    // True once backing scale has been synchronized with the native view
    static bool isBackingScaleSynced();

    // Diagnostic logging (logcat on Android + crash_log.txt)
    static void logMessage(const std::string& tag, const std::string& message);

    // Async-signal-safe crash breadcrumb & last crash summary (Android)
    static void setCrashStage(const char* stage);
    static std::string consumeLastCrashSummary();
};

} // namespace fnn
