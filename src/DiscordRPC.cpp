#include "DiscordRPC.h"

#include <ctime>
#include <sstream>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

namespace fnn {

DiscordRPC::~DiscordRPC() {
    shutdown();
}

void DiscordRPC::init(const std::string& appId) {
    if (initialized_) return;
    initialized_ = true;
    appId_ = appId;
    sessionStartEpoch_ = static_cast<std::int64_t>(std::time(nullptr));
    reconnectCooldown_ = 0.f;
    tryConnect();
}

void DiscordRPC::shutdown() {
    if (!initialized_) return;
    closePipe();
    initialized_ = false;
    connected_ = false;
    handshakeReady_ = false;
    dirty_ = false;
}

std::string DiscordRPC::escapeJson(const std::string& s) {
    std::string out;
    out.reserve(s.size() + 8);
    for (char c : s) {
        if (c == '"') out += "\\\"";
        else if (c == '\\') out += "\\\\";
        else if (c == '\n') out += "\\n";
        else if (c == '\r') out += "\\r";
        else out += c;
    }
    return out;
}

bool DiscordRPC::tryConnect() {
#ifdef _WIN32
    if (connected_) return true;
    if (appId_.empty()) return false;

    for (int i = 0; i < 10; ++i) {
        std::string pipeName = "\\\\.\\pipe\\discord-ipc-" + std::to_string(i);
        HANDLE h = CreateFileA(
            pipeName.c_str(),
            GENERIC_READ | GENERIC_WRITE,
            0,
            nullptr,
            OPEN_EXISTING,
            0,
            nullptr
        );
        if (h != INVALID_HANDLE_VALUE) {
            pipeHandle_ = h;
            connected_ = true;
            handshakeReady_ = false;
            std::ostringstream hs;
            hs << "{\"v\":1,\"client_id\":\"" << escapeJson(appId_) << "\"}";
            if (!sendFrame(0, hs.str())) {
                closePipe();
                return false;
            }
            drainIncoming();
            dirty_ = !lastDetails_.empty() || !lastState_.empty();
            return true;
        }
    }
#endif
    return false;
}

bool DiscordRPC::sendFrame(std::uint32_t opcode, const std::string& jsonPayload) {
#ifdef _WIN32
    if (!connected_ || pipeHandle_ == nullptr || pipeHandle_ == INVALID_HANDLE_VALUE) return false;
    HANDLE h = static_cast<HANDLE>(pipeHandle_);
    std::uint32_t header[2] = {opcode, static_cast<std::uint32_t>(jsonPayload.size())};
    DWORD written = 0;
    if (!WriteFile(h, header, sizeof(header), &written, nullptr) || written != sizeof(header)) {
        closePipe();
        return false;
    }
    if (!jsonPayload.empty()) {
        if (!WriteFile(h, jsonPayload.data(), static_cast<DWORD>(jsonPayload.size()), &written, nullptr) ||
            written != static_cast<DWORD>(jsonPayload.size())) {
            closePipe();
            return false;
        }
    }
    return true;
#else
    (void)opcode;
    (void)jsonPayload;
    return false;
#endif
}

void DiscordRPC::drainIncoming() {
#ifdef _WIN32
    if (!connected_ || pipeHandle_ == nullptr || pipeHandle_ == INVALID_HANDLE_VALUE) return;
    HANDLE h = static_cast<HANDLE>(pipeHandle_);
    DWORD avail = 0;
    while (PeekNamedPipe(h, nullptr, 0, nullptr, &avail, nullptr) && avail >= 8) {
        std::uint32_t hdr[2] = {0, 0};
        DWORD rd = 0;
        if (!ReadFile(h, hdr, 8, &rd, nullptr) || rd != 8) {
            closePipe();
            return;
        }
        std::uint32_t len = hdr[1];
        if (len > 65536) {
            closePipe();
            return;
        }
        if (len > 0) {
            std::string buf(len, '\0');
            if (!ReadFile(h, &buf[0], len, &rd, nullptr) || rd != len) {
                closePipe();
                return;
            }
            if (!handshakeReady_ && buf.find("\"READY\"") != std::string::npos) {
                handshakeReady_ = true;
                if (!lastDetails_.empty() || !lastState_.empty()) {
                    dirty_ = true;
                }
            }
        }
    }
#endif
}

void DiscordRPC::closePipe() {
#ifdef _WIN32
    if (pipeHandle_ != nullptr && pipeHandle_ != INVALID_HANDLE_VALUE) {
        CloseHandle(static_cast<HANDLE>(pipeHandle_));
    }
    pipeHandle_ = nullptr;
#endif
    connected_ = false;
    handshakeReady_ = false;
}

void DiscordRPC::updatePresence(const std::string& details, const std::string& state) {
    if (!initialized_) return;
    if (details == lastDetails_ && state == lastState_) return;
    lastDetails_ = details;
    lastState_ = state;
    dirty_ = true;
}

void DiscordRPC::tick(float dt) {
    if (!initialized_) return;

    if (!connected_) {
        reconnectCooldown_ -= dt;
        if (reconnectCooldown_ <= 0.f) {
            reconnectCooldown_ = 10.f;
            tryConnect();
        }
    }

    if (connected_) {
        drainIncoming();
        if (handshakeReady_ && dirty_) {
            dirty_ = false;
            std::ostringstream js;
#ifdef _WIN32
            DWORD pid = GetCurrentProcessId();
#else
            unsigned long pid = 0;
#endif
            js << "{\"cmd\":\"SET_ACTIVITY\",\"args\":{\"pid\":" << pid << ",\"activity\":{"
               << "\"details\":\"" << escapeJson(lastDetails_) << "\","
               << "\"state\":\"" << escapeJson(lastState_) << "\","
               << "\"timestamps\":{\"start\":" << sessionStartEpoch_ << "},"
               << "\"assets\":{\"large_image\":\"game_logo\",\"large_text\":\"FIVE NIGHTS AT NIGHTMARES\"}"
               << "}},\"nonce\":\"" << (nonceCounter_++) << "\"}";
            sendFrame(1, js.str());
        }
    }
}

} // namespace fnn
