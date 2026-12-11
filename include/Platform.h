#pragma once

#include <string>
#include <vector>

namespace fnn {

std::string getWritablePath(const std::string& filename);
void logLine(const std::string& msg);
bool readAssetBytes(const std::string& path, std::vector<char>& outBytes);
bool readAssetText(const std::string& path, std::string& outText);

} // namespace fnn
