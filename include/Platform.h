#pragma once

#include <string>

#if defined(__APPLE__)
#include <TargetConditionals.h>
#if defined(TARGET_OS_IOS) && TARGET_OS_IOS
#define FNN_IOS 1
#endif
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

    // Configure AVAudioSession on iOS (Playback / SoloAmbient + interruption handling)
    static void initAudioSession();

    // True when running natively on iOS (or when Touch Preview mode is toggled on desktop)
    static bool isIOS();
    static bool isTouchControlsEnabled();
    static void setDesktopTouchPreview(bool enabled);

    // Resolve read-only asset path (App Bundle resource dir on iOS, relative on desktop)
    static std::string assetPath(const std::string& relativePath);

    // Resolve writable save/config path (Documents/ sandbox on iOS, working dir on desktop)
    static std::string savePath(const std::string& filename);

    // Safe area insets for iPhone Notch / Dynamic Island / Home Indicator
    static SafeAreaInsets getSafeAreaInsets();

    // Trigger iOS UIImpactFeedbackGenerator / UINotificationFeedbackGenerator haptics
    static void triggerHaptic(HapticKind kind);

    // Hide/dim iOS home indicator & keep screen awake during active survival nights
    static void setIdleTimerDisabled(bool disabled);

    // Enforce Retina nativeScale, full-screen edge-to-edge layout, hidden status bar & auto-hidden home bar on iOS
    static void configureNativeWindow();

    // Native backing pixel scale factor (e.g. 2.0 or 3.0 on iPhone Retina, 1.0 on standard desktop)
    static float getDisplayScale();

    // True backing framebuffer pixel dimensions on iOS (e.g. 2556x1179 on iPhone 3x Retina)
    static bool getBackingPixelSize(unsigned int& outW, unsigned int& outH);

    // True once SFAppDelegate.backingScaleFactor has been synchronized to nativeScale on iOS
    static bool isBackingScaleSynced();
};

} // namespace fnn
