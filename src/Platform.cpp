#include "Platform.h"

#include <SFML/System/FileInputStream.hpp>
#include <fstream>

#ifdef __ANDROID__
#include <SFML/System/NativeActivity.hpp>
#include <android/log.h>
#include <android/native_activity.h>
#endif

namespace fnn {

std::string getWritablePath(const std::string& filename) {
#ifdef __ANDROID__
    ANativeActivity* activity = sf::getNativeActivity();
    if (activity && activity->internalDataPath) {
        std::string base(activity->internalDataPath);
        if (!base.empty() && base.back() != '/') base.push_back('/');
        return base + filename;
    }
    return "/data/local/tmp/" + filename;
#else
    return filename;
#endif
}

void logLine(const std::string& msg) {
#ifdef __ANDROID__
    __android_log_print(ANDROID_LOG_INFO, "FNAF3D", "%s", msg.c_str());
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
