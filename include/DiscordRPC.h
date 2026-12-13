#pragma once

#include <cstdint>
#include <string>

namespace fnn {

// Replace with your Discord Developer Portal Application ID if different.
// Rich Presence Art Asset key expected in Developer Portal: "game_logo"
constexpr const char* kDiscordApplicationId = "1580667413198807236";

class DiscordRPC {
public:
    DiscordRPC() = default;
    ~DiscordRPC();

    DiscordRPC(const DiscordRPC&) = delete;
    DiscordRPC& operator=(const DiscordRPC&) = delete;

    void init(const std::string& appId = kDiscordApplicationId);
    void updatePresence(const std::string& details, const std::string& state);
    void tick(float dt);
    void shutdown();

    bool isConnected() const { return connected_; }

private:
    std::string appId_;
    std::string lastDetails_;
    std::string lastState_;
    bool initialized_ = false;
    bool connected_ = false;
    bool handshakeReady_ = false;
    bool dirty_ = false;
    float reconnectCooldown_ = 0.f;
    float handshakeWaitSec_ = 0.f;
    std::int64_t sessionStartEpoch_ = 0;
    std::uint64_t nonceCounter_ = 1;

#ifdef _WIN32
    void* pipeHandle_ = nullptr; // HANDLE (INVALID_HANDLE_VALUE when closed)
#endif

    bool tryConnect();
    bool sendFrame(std::uint32_t opcode, const std::string& jsonPayload);
    void drainIncoming();
    void closePipe();
    static std::string escapeJson(const std::string& s);
};

} // namespace fnn
