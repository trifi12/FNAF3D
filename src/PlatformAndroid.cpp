#include "Platform.h"

#if defined(FNN_ANDROID)

#include <SFML/System/NativeActivity.hpp>
#include <android/asset_manager.h>
#include <android/log.h>
#include <android/native_activity.h>
#include <jni.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

namespace fnn {

namespace {
std::string g_internalDataDir;

ANativeActivity* getActivity() {
    return sf::getNativeActivity();
}

std::string normalizeAssetPath(const std::string& path) {
    std::string out = path;
    std::replace(out.begin(), out.end(), '\\', '/');
    // Split into segments and resolve "." and ".." (critical for APK AAssetManager which does not resolve "../textures/...")
    std::vector<std::string> segs;
    size_t start = 0;
    while (start <= out.size()) {
        size_t slash = out.find('/', start);
        std::string tok = (slash == std::string::npos) ? out.substr(start) : out.substr(start, slash - start);
        if (tok == "..") {
            if (!segs.empty()) segs.pop_back();
        } else if (!tok.empty() && tok != ".") {
            segs.push_back(std::move(tok));
        }
        if (slash == std::string::npos) break;
        start = slash + 1;
    }
    // Gradle packages ../../assets directly into the APK assets/ root, so strip leading "assets"
    if (!segs.empty() && segs.front() == "assets") {
        segs.erase(segs.begin());
    }
    std::string clean;
    for (size_t i = 0; i < segs.size(); ++i) {
        if (i > 0) clean.push_back('/');
        clean += segs[i];
    }
    return clean;
}

class ScopedJniEnv {
public:
    ScopedJniEnv() {
        ANativeActivity* act = getActivity();
        if (!act || !act->vm) return;
        vm_ = act->vm;
        jint st = vm_->GetEnv(reinterpret_cast<void**>(&env_), JNI_VERSION_1_6);
        if (st == JNI_EDETACHED) {
            if (vm_->AttachCurrentThread(&env_, nullptr) == JNI_OK) {
                attached_ = true;
            } else {
                env_ = nullptr;
            }
        } else if (st != JNI_OK) {
            env_ = nullptr;
        }
    }

    ~ScopedJniEnv() {
        if (attached_ && vm_) {
            vm_->DetachCurrentThread();
        }
    }

    JNIEnv* get() const { return env_; }

private:
    JavaVM* vm_ = nullptr;
    JNIEnv* env_ = nullptr;
    bool attached_ = false;
};

void ensureDataDirResolved() {
    if (!g_internalDataDir.empty()) return;
    ANativeActivity* act = getActivity();
    if (act != nullptr) {
        if (act->internalDataPath != nullptr && act->internalDataPath[0] != '\0') {
            g_internalDataDir = act->internalDataPath;
        } else if (act->externalDataPath != nullptr && act->externalDataPath[0] != '\0') {
            g_internalDataDir = act->externalDataPath;
        }
    }
    if (!g_internalDataDir.empty()) {
        std::error_code ec;
        std::filesystem::create_directories(g_internalDataDir, ec);
    }
}

void callVoidActivityMethod(const char* methodName) {
    ANativeActivity* act = getActivity();
    if (!act || !act->clazz) return;
    ScopedJniEnv jni;
    JNIEnv* env = jni.get();
    if (!env) return;
    jclass cls = env->GetObjectClass(act->clazz);
    if (!cls) return;
    jmethodID mid = env->GetMethodID(cls, methodName, "()V");
    if (mid) {
        env->CallVoidMethod(act->clazz, mid);
    }
    if (env->ExceptionCheck()) env->ExceptionClear();
    env->DeleteLocalRef(cls);
}
} // namespace

void Platform::initialize() {
    ensureDataDirResolved();
    initAudioSession();
    setIdleTimerDisabled(true);
    configureNativeWindow();
    logMessage("BOOT", "Android Platform initialized, saveDir=" + g_internalDataDir);
}

void Platform::initAudioSession() {
    callVoidActivityMethod("requestAudioFocus");
}

bool Platform::isIOS() {
    return false;
}

bool Platform::isAndroid() {
    return true;
}

bool Platform::isMobile() {
    return true;
}

bool Platform::isTouchControlsEnabled() {
    return true;
}

void Platform::setDesktopTouchPreview(bool /*enabled*/) {
    // Always enabled on Android
}

std::string Platform::assetPath(const std::string& relativePath) {
    // SFML 3 on Android resolves relative paths directly via AAssetManager inside APK assets/
    return normalizeAssetPath(relativePath);
}

bool Platform::readAssetFile(const std::string& path, std::string& outBytes) {
    outBytes.clear();
    // If an absolute filesystem path was passed, read via std::ifstream
    if (!path.empty() && path[0] == '/') {
        std::ifstream in(path, std::ios::binary);
        if (!in.is_open()) return false;
        std::ostringstream ss;
        ss << in.rdbuf();
        outBytes = ss.str();
        return true;
    }

    ANativeActivity* act = getActivity();
    if (!act || !act->assetManager) return false;

    const std::string rel = normalizeAssetPath(path);
    AAsset* asset = AAssetManager_open(act->assetManager, rel.c_str(), AASSET_MODE_BUFFER);
    if (!asset) {
        logMessage("ASSET", "Failed to open APK asset: " + rel);
        return false;
    }

    const off_t len = AAsset_getLength(asset);
    if (len > 0) {
        outBytes.resize(static_cast<size_t>(len));
        size_t totalRead = 0;
        while (totalRead < static_cast<size_t>(len)) {
            int n = AAsset_read(asset, outBytes.data() + totalRead, static_cast<size_t>(len) - totalRead);
            if (n <= 0) break;
            totalRead += static_cast<size_t>(n);
        }
        outBytes.resize(totalRead);
    }
    AAsset_close(asset);
    return !outBytes.empty();
}

std::string Platform::savePath(const std::string& filename) {
    ensureDataDirResolved();
    if (filename.empty() || filename[0] == '/') return filename;
    if (g_internalDataDir.empty()) return filename;
    return g_internalDataDir + "/" + filename;
}

SafeAreaInsets Platform::getSafeAreaInsets() {
    SafeAreaInsets out{};
    ANativeActivity* act = getActivity();
    if (!act || !act->clazz) return out;
    ScopedJniEnv jni;
    JNIEnv* env = jni.get();
    if (!env) return out;

    jclass cls = env->GetObjectClass(act->clazz);
    if (!cls) return out;
    jmethodID mid = env->GetMethodID(cls, "getSafeAreaInsetsNormalized", "()[F");
    if (mid) {
        auto arr = static_cast<jfloatArray>(env->CallObjectMethod(act->clazz, mid));
        if (arr && env->GetArrayLength(arr) >= 4) {
            jfloat vals[4] = {0.f, 0.f, 0.f, 0.f};
            env->GetFloatArrayRegion(arr, 0, 4, vals);
            out.left   = std::clamp(vals[0], 0.f, 0.12f);
            out.right  = std::clamp(vals[1], 0.f, 0.12f);
            out.top    = std::clamp(vals[2], 0.f, 0.12f);
            out.bottom = std::clamp(vals[3], 0.f, 0.12f);
        }
        if (arr) env->DeleteLocalRef(arr);
    }
    if (env->ExceptionCheck()) env->ExceptionClear();
    env->DeleteLocalRef(cls);
    return out;
}

void Platform::triggerHaptic(HapticKind kind) {
    ANativeActivity* act = getActivity();
    if (!act || !act->clazz) return;
    ScopedJniEnv jni;
    JNIEnv* env = jni.get();
    if (!env) return;

    jclass cls = env->GetObjectClass(act->clazz);
    if (!cls) return;
    jmethodID mid = env->GetMethodID(cls, "triggerHaptic", "(I)V");
    if (mid) {
        env->CallVoidMethod(act->clazz, mid, static_cast<jint>(kind));
    }
    if (env->ExceptionCheck()) env->ExceptionClear();
    env->DeleteLocalRef(cls);
}

void Platform::setIdleTimerDisabled(bool disabled) {
    ANativeActivity* act = getActivity();
    if (!act || !act->clazz) return;
    ScopedJniEnv jni;
    JNIEnv* env = jni.get();
    if (!env) return;

    jclass cls = env->GetObjectClass(act->clazz);
    if (!cls) return;
    jmethodID mid = env->GetMethodID(cls, "setKeepScreenOn", "(Z)V");
    if (mid) {
        env->CallVoidMethod(act->clazz, mid, disabled ? JNI_TRUE : JNI_FALSE);
    }
    if (env->ExceptionCheck()) env->ExceptionClear();
    env->DeleteLocalRef(cls);
}

void Platform::configureNativeWindow() {
    callVoidActivityMethod("configureImmersiveWindow");
}

float Platform::getDisplayScale() {
    ANativeActivity* act = getActivity();
    if (!act || !act->clazz) return 2.0f;
    ScopedJniEnv jni;
    JNIEnv* env = jni.get();
    if (!env) return 2.0f;

    float density = 2.0f;
    jclass cls = env->GetObjectClass(act->clazz);
    if (cls) {
        jmethodID mid = env->GetMethodID(cls, "getDisplayDensity", "()F");
        if (mid) {
            density = std::max(1.0f, static_cast<float>(env->CallFloatMethod(act->clazz, mid)));
        }
        if (env->ExceptionCheck()) env->ExceptionClear();
        env->DeleteLocalRef(cls);
    }
    return density;
}

bool Platform::getBackingPixelSize(unsigned int& outW, unsigned int& outH) {
    ANativeActivity* act = getActivity();
    if (!act || !act->clazz) return false;
    ScopedJniEnv jni;
    JNIEnv* env = jni.get();
    if (!env) return false;

    bool ok = false;
    jclass cls = env->GetObjectClass(act->clazz);
    if (cls) {
        jmethodID mid = env->GetMethodID(cls, "getRealDisplaySize", "()[I");
        if (mid) {
            auto arr = static_cast<jintArray>(env->CallObjectMethod(act->clazz, mid));
            if (arr && env->GetArrayLength(arr) >= 2) {
                jint vals[2] = {0, 0};
                env->GetIntArrayRegion(arr, 0, 2, vals);
                if (vals[0] > 0 && vals[1] > 0) {
                    outW = static_cast<unsigned int>(std::max(vals[0], vals[1]));
                    outH = static_cast<unsigned int>(std::min(vals[0], vals[1]));
                    ok = true;
                }
            }
            if (arr) env->DeleteLocalRef(arr);
        }
        if (env->ExceptionCheck()) env->ExceptionClear();
        env->DeleteLocalRef(cls);
    }
    return ok;
}

bool Platform::isBackingScaleSynced() {
    return true;
}

void Platform::logMessage(const std::string& tag, const std::string& message) {
    __android_log_print(ANDROID_LOG_INFO, "FNAN", "[%s] %s", tag.c_str(), message.c_str());
    std::ofstream out(savePath("crash_log.txt"), std::ios::app);
    if (out.is_open()) {
        out << "[" << tag << "] " << message << "\n";
    }
}

} // namespace fnn

#endif // defined(FNN_ANDROID)
