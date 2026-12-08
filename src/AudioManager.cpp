#include "AudioManager.h"

#include <array>

namespace fnn {

bool AudioManager::loadAll(const std::string& audioDir) {
    const std::array<std::string, 10> names = {
        "cam_switch", "door_slam", "light_buzz", "footsteps",
        "clank_kitchen", "power_down", "jumpscare", "win_chime",
        "freddy_laugh", "foxy_stun"
    };
    bool ok = true;
    for (const auto& name : names) {
        sf::SoundBuffer buf;
        if (buf.loadFromFile(audioDir + "/" + name + ".wav")) {
            buffers_[name] = std::move(buf);
        } else {
            ok = false;
        }
    }
    if (ambient_.openFromFile(audioDir + "/ambient_hum.wav")) {
        ambient_.setLooping(true);
        ambient_.setVolume(28.f);
        ambientLoaded_ = true;
    }
    if (musicBox_.openFromFile(audioDir + "/music_box.wav")) {
        musicBox_.setLooping(true);
        musicBox_.setVolume(0.f);
        musicBoxLoaded_ = true;
    }
    return ok;
}

void AudioManager::play(const std::string& id, float volume, float pitch) {
    if (muted_) return;
    auto it = buffers_.find(id);
    if (it == buffers_.end()) return;

    activeSounds_.remove_if([](const sf::Sound& s) {
        return s.getStatus() == sf::Sound::Status::Stopped;
    });
    if (activeSounds_.size() >= 18) activeSounds_.pop_front();

    activeSounds_.emplace_back(it->second);
    sf::Sound& snd = activeSounds_.back();
    snd.setVolume(volume);
    snd.setPitch(pitch);
    snd.play();
}

void AudioManager::startAmbient() {
    if (ambientLoaded_ && !muted_ && ambient_.getStatus() != sf::Sound::Status::Playing) {
        ambient_.play();
    }
}

void AudioManager::stopAmbient() {
    if (ambientLoaded_ && ambient_.getStatus() == sf::Sound::Status::Playing) {
        ambient_.stop();
    }
}

void AudioManager::startMusicBox() {
    if (musicBoxLoaded_ && !muted_ && musicBox_.getStatus() != sf::Sound::Status::Playing) {
        musicBox_.play();
    }
}

void AudioManager::stopMusicBox() {
    if (musicBoxLoaded_ && musicBox_.getStatus() == sf::Sound::Status::Playing) {
        musicBox_.stop();
    }
}

void AudioManager::setMusicBoxVolume(float vol) {
    if (musicBoxLoaded_) {
        musicBox_.setVolume(muted_ ? 0.f : vol);
    }
}

void AudioManager::setMuted(bool muted) {
    muted_ = muted;
    if (muted_) {
        stopAmbient();
        stopMusicBox();
        for (auto& s : activeSounds_) s.stop();
        activeSounds_.clear();
    } else {
        startAmbient();
    }
}

} // namespace fnn
