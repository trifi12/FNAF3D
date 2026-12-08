#pragma once

#include <SFML/Audio.hpp>
#include <list>
#include <string>
#include <unordered_map>

namespace fnn {

class AudioManager {
public:
    bool loadAll(const std::string& audioDir);
    void play(const std::string& id, float volume = 85.f, float pitch = 1.f);
    void startAmbient();
    void stopAmbient();
    void startMusicBox();
    void stopMusicBox();
    void setMusicBoxVolume(float vol);
    void setMuted(bool muted);
    bool isMuted() const { return muted_; }

private:
    std::unordered_map<std::string, sf::SoundBuffer> buffers_;
    std::list<sf::Sound> activeSounds_;
    sf::Music ambient_;
    sf::Music musicBox_;
    bool ambientLoaded_ = false;
    bool musicBoxLoaded_ = false;
    bool muted_ = false;
};

} // namespace fnn
