#include "Platform.h"

#include <SFML/System/FileInputStream.hpp>
#include <cstdio>
#include <cstdlib>
#include <fstream>

#ifdef __ANDROID__
#include <SFML/System/NativeActivity.hpp>
#include <android/log.h>
#include <android/native_activity.h>
#endif

#ifdef FNN_IOS
#include <CoreFoundation/CoreFoundation.h>
#include <unistd.h>
#include <sys/stat.h>
#endif

namespace fnn {

void initPlatformPaths() {
#ifdef FNN_IOS
    CFBundleRef mainBundle = CFBundleGetMainBundle();
    if (mainBundle) {
        CFURLRef resourcesURL = CFBundleCopyResourcesDirectoryURL(mainBundle);
        if (resourcesURL) {
            char path[4096] = {};
            if (CFURLGetFileSystemRepresentation(resourcesURL, TRUE, reinterpret_cast<UInt8*>(path), sizeof(path))) {
                chdir(path);
            }
            CFRelease(resourcesURL);
        }
    }
#endif
}

std::string getWritablePath(const std::string& filename) {
#ifdef __ANDROID__
    ANativeActivity* activity = sf::getNativeActivity();
    if (activity && activity->internalDataPath) {
        std::string base(activity->internalDataPath);
        if (!base.empty() && base.back() != '/') base.push_back('/');
        return base + filename;
    }
    return "/data/local/tmp/" + filename;
#elif defined(FNN_IOS)
    const char* home = std::getenv("HOME");
    if (home && home[0] != '\0') {
        std::string docs(home);
        if (docs.back() != '/') docs.push_back('/');
        docs += "Documents/";
        mkdir(docs.c_str(), 0755);
        return docs + filename;
    }
    return filename;
#else
    return filename;
#endif
}

void logLine(const std::string& msg) {
#ifdef __ANDROID__
    __android_log_print(ANDROID_LOG_INFO, "FNAF3D", "%s", msg.c_str());
#elif defined(FNN_IOS)
    std::fprintf(stderr, "[FNAF3D] %s\n", msg.c_str());
#endif
    std::ofstream out(getWritablePath("crash_log.txt"), std::ios::app);
    if (out.is_open()) {
        out << msg << "\n";
    }
}

bool readAssetBytes(const std::string& path, std::vector<char>& outBytes) {
    sf::FileInputStream stream;
    if (!stream.open(path)) return false;
    auto szOpt = stream.getSize();
    if (!szOpt.has_value() || *szOpt == 0) {
        outBytes.clear();
        return szOpt.has_value();
    }
    std::size_t sz = static_cast<std::size_t>(*szOpt);
    outBytes.resize(sz);
    std::size_t totalRead = 0;
    while (totalRead < sz) {
        auto r = stream.read(outBytes.data() + totalRead, sz - totalRead);
        if (!r.has_value() || *r == 0) break;
        totalRead += *r;
    }
    outBytes.resize(totalRead);
    return totalRead > 0;
}

bool readAssetText(const std::string& path, std::string& outText) {
    std::vector<char> bytes;
    if (!readAssetBytes(path, bytes)) return false;
    outText.assign(bytes.begin(), bytes.end());
    return true;
}

} // namespace fnn
