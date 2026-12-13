#include "Platform.h"

#if !defined(FNN_IOS)

#include <filesystem>

namespace fnn {

namespace {
bool g_desktopTouchPreview = false;
}

void Platform::initialize() {
    // Desktop working directory is configured in main.cpp
}

void Platform::initAudioSession() {
    // No-op on desktop; SFML Audio / miniaudio handles WASAPI/CoreAudio/PulseAudio directly
}

bool Platform::isIOS() {
    return false;
}

bool Platform::isTouchControlsEnabled() {
    return g_desktopTouchPreview;
}

void Platform::setDesktopTouchPreview(bool enabled) {
    g_desktopTouchPreview = enabled;
}

std::string Platform::assetPath(const std::string& relativePath) {
    return relativePath;
}

std::string Platform::savePath(const std::string& filename) {
    return filename;
}

SafeAreaInsets Platform::getSafeAreaInsets() {
    if (g_desktopTouchPreview) {
        // Simulate subtle modern iPhone landscape safe area when previewing touch HUD on desktop
        return {0.035f, 0.035f, 0.01f, 0.03f};
    }
    return {0.f, 0.f, 0.f, 0.f};
}

void Platform::triggerHaptic(HapticKind /*kind*/) {
    // Desktop has no UIImpactFeedbackGenerator
}

void Platform::setIdleTimerDisabled(bool /*disabled*/) {
    // No-op on desktop
}

void Platform::configureNativeWindow() {
    // Desktop windowing handled in Game::applyDisplayMode
}

float Platform::getDisplayScale() {
    return 1.0f;
}

bool Platform::getBackingPixelSize(unsigned int& /*outW*/, unsigned int& /*outH*/) {
    return false;
}

bool Platform::isBackingScaleSynced() {
    return false;
}

} // namespace fnn

#endif // !defined(FNN_IOS)
