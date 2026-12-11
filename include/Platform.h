#pragma once

#ifdef __APPLE__
#include <TargetConditionals.h>
#if defined(TARGET_OS_IPHONE) && TARGET_OS_IPHONE && !defined(FNN_IOS)
#define FNN_IOS 1
#endif
#endif

#if defined(__ANDROID__) || defined(FNN_IOS)
#define FNN_MOBILE 1
#endif

#include <string>
#include <vector>

namespace fnn {

void initPlatformPaths();
std::string getWritablePath(const std::string& filename);
void logLine(const std::string& msg);
bool readAssetBytes(const std::string& path, std::vector<char>& outBytes);
bool readAssetText(const std::string& path, std::string& outText);

} // namespace fnn
