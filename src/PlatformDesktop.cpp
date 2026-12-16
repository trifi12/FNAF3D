#include "Platform.h"

#if !defined(FNN_IOS) && !defined(FNN_ANDROID)

#include <fstream>
#include <sstream>

namespace fnn {

namespace {
bool g_desktopTouchPreview = false;
}

void Platform::initialize() {
    // Desktop requires no special OS session bootstrap
}

void Platform::initAudioSession() {
    // Desktop OpenAL/miniaudio initializes directly
}

bool Platform::isIOS() {
    return false;
}

bool Platform::isAndroid() {
    return false;
}

bool Platform::isMobile() {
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

bool Platform::readAssetFile(const std::string& path, std::string& outBytes) {
    outBytes.clear();
    std::ifstream in(path, std::ios::binary);
    if (!in.is_open()) return false;
    std::ostringstream ss;
    ss << in.rdbuf();
    outBytes = ss.str();
    return true;
}

std::string Platform::savePath(const std::string& filename) {
    return filename;
}

SafeAreaInsets Platform::getSafeAreaInsets() {
    SafeAreaInsets out{};
    if (g_desktopTouchPreview) {
        out.left = 0.03f;
        out.right = 0.03f;
        out.bottom = 0.03f;
    }
    return out;
}

void Platform::triggerHaptic(HapticKind /*kind*/) {
    // No haptic motor on desktop
}

void Platform::setIdleTimerDisabled(bool /*disabled*/) {
    // Managed by OS on desktop
}

void Platform::configureNativeWindow() {
    // Managed by SFML window creation on desktop
}

float Platform::getDisplayScale() {
    return 1.0f;
}

bool Platform::getBackingPixelSize(unsigned int& /*outW*/, unsigned int& /*outH*/) {
    return false;
}

bool Platform::isBackingScaleSynced() {
    return true;
}

void Platform::logMessage(const std::string& tag, const std::string& message) {
    std::ofstream out(savePath("crash_log.txt"), std::ios::app);
    if (out.is_open()) {
        out << "[" << tag << "] " << message << "\n";
    }
}

void Platform::setCrashStage(const char* /*stage*/) {
}

std::string Platform::consumeLastCrashSummary() {
    return {};
}

} // namespace fnn

#endif // !defined(FNN_IOS) && !defined(FNN_ANDROID)
