#include "AudioManager.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <fstream>

namespace fnn {

namespace {
constexpr float kPi = 3.14159265359f;
}

bool AudioManager::loadAll(const std::string& audioDir) {
    const std::array<std::string, 17> names = {
        "cam_switch", "cam_open", "cam_close", "shock",
        "door_slam", "light_buzz", "footsteps",
        "step_freddy", "step_bonnie", "step_chica", "step_foxy",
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

    if (menuMusic_.openFromFile(audioDir + "/menu_music.ogg")) {
        menuMusic_.setLooping(true);
        menuMusicLoaded_ = true;
    }
    if (ambient_.openFromFile(audioDir + "/ambient_fnaf4.ogg")) {
        ambient_.setLooping(true);
        ambientLoaded_ = true;
    } else if (ambient_.openFromFile(audioDir + "/ambient_hum.wav")) {
        ambient_.setLooping(true);
        ambientLoaded_ = true;
    }

    // Mono OGG from Once Upon a December Anastasia [Music Box].mp3
    if (musicBox_.openFromFile(audioDir + "/music_box.ogg")) {
        musicBox_.setLooping(true);
        musicBox_.setRelativeToListener(false);
        musicBox_.setMinDistance(3.2f);
        musicBox_.setAttenuation(0.75f);
        musicBoxLoaded_ = true;
    } else if (musicBox_.openFromFile(audioDir + "/music_box.wav")) {
        musicBox_.setLooping(true);
        musicBox_.setRelativeToListener(false);
        musicBox_.setMinDistance(3.2f);
        musicBox_.setAttenuation(0.75f);
        musicBoxLoaded_ = true;
    }

    loadSettings();
    applyVolumes();
    return ok;
}

void AudioManager::loadSettings(const std::string& path) {
    std::ifstream in(path);
    if (!in.is_open()) return;
    float m, a, mu, sf, an, mb;
    if (in >> m >> a >> mu >> sf >> an >> mb) {
        settings_.master = std::clamp(m, 0.f, 100.f);
        settings_.ambience = std::clamp(a, 0.f, 100.f);
        settings_.music = std::clamp(mu, 0.f, 100.f);
        settings_.sfx = std::clamp(sf, 0.f, 100.f);
        settings_.animatronic = std::clamp(an, 0.f, 100.f);
        settings_.musicBox = std::clamp(mb, 0.f, 100.f);
    }
}

void AudioManager::saveSettings(const std::string& path) const {
    std::ofstream out(path);
    out << settings_.master << " "
        << settings_.ambience << " "
        << settings_.music << " "
        << settings_.sfx << " "
        << settings_.animatronic << " "
        << settings_.musicBox << "\n";
}

float AudioManager::effectiveVolume(AudioBus bus, float baseVolume) const {
    if (muted_) return 0.f;
    float busPct = 100.f;
    switch (bus) {
        case AudioBus::Ambience:    busPct = settings_.ambience; break;
        case AudioBus::Music:       busPct = settings_.music; break;
        case AudioBus::SFX:         busPct = settings_.sfx; break;
        case AudioBus::Animatronic: busPct = settings_.animatronic; break;
        case AudioBus::MusicBox:    busPct = settings_.musicBox; break;
    }
    if (settings_.master <= 0.01f || busPct <= 0.01f) return 0.f;
    return std::clamp(baseVolume * (settings_.master / 100.f) * (busPct / 100.f), 0.f, 100.f);
}

void AudioManager::applyVolumes() {
    if (menuMusicLoaded_) {
        menuMusic_.setVolume(effectiveVolume(AudioBus::Music, 100.f));
    }
    if (ambientLoaded_) {
        ambient_.setVolume(effectiveVolume(AudioBus::Ambience, 100.f));
    }
    if (musicBoxLoaded_) {
        musicBox_.setVolume(musicBoxAudible_ ? effectiveVolume(AudioBus::MusicBox, 100.f) : 0.f);
    }
}

void AudioManager::setListener(sf::Vector3f pos, float yawDeg) {
    float rad = yawDeg * (kPi / 180.f);
    sf::Listener::setPosition(pos);
    sf::Listener::setDirection({std::sin(rad), 0.f, -std::cos(rad)});
    sf::Listener::setUpVector({0.f, 1.f, 0.f});
}

void AudioManager::play(const std::string& id, AudioBus bus, float baseVolume, float pitch) {
    float vol = effectiveVolume(bus, baseVolume);
    if (vol <= 0.01f) return;
    auto it = buffers_.find(id);
    if (it == buffers_.end()) return;

    activeSounds_.remove_if([](const sf::Sound& s) {
        return s.getStatus() == sf::Sound::Status::Stopped;
    });
    if (activeSounds_.size() >= 22) activeSounds_.pop_front();

    activeSounds_.emplace_back(it->second);
    sf::Sound& snd = activeSounds_.back();
    snd.setRelativeToListener(true);
    snd.setPosition({0.f, 0.f, 0.f});
    snd.setVolume(vol);
    snd.setPitch(pitch);
    snd.play();
}

void AudioManager::play3D(const std::string& id, AudioBus bus, sf::Vector3f worldPos, float baseVolume, float pitch) {
    float vol = effectiveVolume(bus, baseVolume);
    if (vol <= 0.01f) return;
    auto it = buffers_.find(id);
    if (it == buffers_.end()) return;

    activeSounds_.remove_if([](const sf::Sound& s) {
        return s.getStatus() == sf::Sound::Status::Stopped;
    });
    if (activeSounds_.size() >= 22) activeSounds_.pop_front();

    activeSounds_.emplace_back(it->second);
    sf::Sound& snd = activeSounds_.back();
    snd.setRelativeToListener(false);
    snd.setPosition(worldPos);
    snd.setMinDistance(2.8f);
    snd.setAttenuation(1.05f);
    snd.setVolume(vol);
    snd.setPitch(pitch);
    snd.play();
}

void AudioManager::playJumpscare() {
    if (jumpscareSound_ && jumpscareSound_->getStatus() == sf::Sound::Status::Playing) {
        return;
    }
    auto it = buffers_.find("jumpscare");
    if (it == buffers_.end()) return;
    float vol = effectiveVolume(AudioBus::SFX, 100.f);
    if (settings_.master > 0.01f && settings_.sfx > 0.01f && !muted_) {
        vol = std::clamp(85.f * (settings_.master / 100.f) * std::max(0.45f, settings_.sfx / 100.f), 0.f, 100.f);
    }
    if (vol <= 0.01f) return;
    jumpscareSound_.emplace(it->second);
    jumpscareSound_->setRelativeToListener(true);
    jumpscareSound_->setVolume(vol);
    jumpscareSound_->play();
}

void AudioManager::stopJumpscare() {
    if (jumpscareSound_) {
        jumpscareSound_->stop();
        jumpscareSound_.reset();
    }
}

void AudioManager::startMenuMusic() {
    applyVolumes();
    if (menuMusicLoaded_ && !muted_ && menuMusic_.getStatus() != sf::Sound::Status::Playing) {
        menuMusic_.play();
    }
}

void AudioManager::stopMenuMusic() {
    if (menuMusicLoaded_ && menuMusic_.getStatus() == sf::Sound::Status::Playing) {
        menuMusic_.stop();
    }
}

void AudioManager::startAmbient() {
    applyVolumes();
    if (ambientLoaded_ && !muted_ && ambient_.getStatus() != sf::Sound::Status::Playing) {
        ambient_.play();
    }
}

void AudioManager::stopAmbient() {
    if (ambientLoaded_ && ambient_.getStatus() == sf::Sound::Status::Playing) {
        ambient_.stop();
    }
}

void AudioManager::startMusicBox(sf::Vector3f pos, int night) {
    if (!musicBoxLoaded_) return;
    // Prevent duplicate restarts if already playing cleanly
    musicBox_.stop();
    musicBox_.setPosition(pos);
    // Gradual subtle speed progression: Night 1 = 1.10x -> Night 5 = 1.26x
    float speed = 1.10f + static_cast<float>(std::clamp(night, 1, 5) - 1) * 0.04f;
    musicBox_.setPitch(speed);
    applyVolumes();
    if (!muted_) {
        musicBox_.play();
    }
}

void AudioManager::stopMusicBox() {
    if (musicBoxLoaded_ && musicBox_.getStatus() == sf::Sound::Status::Playing) {
        musicBox_.stop();
    }
}

void AudioManager::setMusicBoxActive(bool audible) {
    if (musicBoxAudible_ == audible) return;
    musicBoxAudible_ = audible;
    if (musicBoxLoaded_) {
        musicBox_.setVolume(musicBoxAudible_ ? effectiveVolume(AudioBus::MusicBox, 100.f) : 0.f);
    }
}

void AudioManager::setMuted(bool muted) {
    muted_ = muted;
    applyVolumes();
    if (muted_) {
        stopMenuMusic();
        stopAmbient();
        stopMusicBox();
        stopJumpscare();
        for (auto& s : activeSounds_) s.stop();
        activeSounds_.clear();
    }
}

} // namespace fnn
