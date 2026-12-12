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
    const std::array<std::string, 19> names = {
        "cam_switch", "cam_open", "cam_close", "shock",
        "door_slam", "door_close", "light_buzz", "footsteps",
        "clank_kitchen", "power_down", "jumpscare", "win_chime",
        "freddy_laugh", "foxy_stun",
        "freddles", "power_outage", "foxy_running",
        "flashlight_on", "flashlight_off"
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
        menuMusic_.setRelativeToListener(true);
        menuMusicLoaded_ = true;
    }
    if (ambient_.openFromFile(audioDir + "/ambient_fnaf4.ogg")) {
        ambient_.setLooping(true);
        ambient_.setRelativeToListener(true);
        ambientLoaded_ = true;
    } else if (ambient_.openFromFile(audioDir + "/ambient_hum.wav")) {
        ambient_.setLooping(true);
        ambient_.setRelativeToListener(true);
        ambientLoaded_ = true;
    }

    if (musicBox_.openFromFile(audioDir + "/music_box.ogg")) {
        musicBox_.setLooping(true);
        musicBox_.setRelativeToListener(true);
        musicBox_.setPosition({0.f, 0.f, 0.f});
        musicBoxLoaded_ = true;
    } else if (musicBox_.openFromFile(audioDir + "/music_box.wav")) {
        musicBox_.setLooping(true);
        musicBox_.setRelativeToListener(true);
        musicBox_.setPosition({0.f, 0.f, 0.f});
        musicBoxLoaded_ = true;
    }

    // Optional door_open.wav (only loaded if user provides Door Opening audio)
    {
        sf::SoundBuffer openBuf;
        if (openBuf.loadFromFile(audioDir + "/door_open.wav")) {
            buffers_["door_open"] = std::move(openBuf);
        }
    }

    // Player footsteps, animatronic heavy walking, and killer voice lines
    for (const char* extra : {"player_footsteps", "heavy_walking", "voice_freddy", "voice_chica", "voice_bonnie", "heartbeat", "breathing"}) {
        sf::SoundBuffer eb;
        if (eb.loadFromFile(audioDir + "/" + extra + ".wav")) {
            buffers_[extra] = std::move(eb);
        }
    }

    if (musicBoxReverse_.openFromFile(audioDir + "/music_box_reverse.wav")) {
        musicBoxReverse_.setLooping(true);
        musicBoxReverse_.setRelativeToListener(true);
        musicBoxReverse_.setPosition({0.f, 0.f, 0.f});
        musicBoxReverseLoaded_ = true;
    }

    if (camAmbience_.openFromFile(audioDir + "/cam_ambience.wav")) {
        camAmbience_.setLooping(true);
        camAmbience_.setRelativeToListener(true);
        camAmbience_.setPosition({0.f, 0.f, 0.f});
        camAmbienceLoaded_ = true;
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
        float ambBase = powerOutageMode_ ? 115.f : 72.f;
        ambient_.setVolume(effectiveVolume(AudioBus::Ambience, ambBase));
    }
    if (musicBoxLoaded_) {
        bool audible = musicBoxAudible_ && !musicBoxReverseActive_ && !powerOutageMode_;
        musicBox_.setVolume(audible ? effectiveVolume(AudioBus::MusicBox, 100.f) : 0.f);
    }
    if (musicBoxReverseLoaded_) {
        bool revAudible = musicBoxReverseActive_ && !powerOutageMode_;
        musicBoxReverse_.setVolume(revAudible ? effectiveVolume(AudioBus::MusicBox, 118.f) : 0.f);
    }
    if (camAmbienceLoaded_) {
        bool camAud = camAmbienceActive_ && !powerOutageMode_;
        camAmbience_.setVolume(camAud ? effectiveVolume(AudioBus::Ambience, 42.f) : 0.f);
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

void AudioManager::updateFreddlesAudio(bool active, sf::Vector3f freddyPos, float distToPlayer) {
    if (!active || muted_) {
        if (freddlesSound_ && freddlesSound_->getStatus() == sf::Sound::Status::Playing) {
            freddlesSound_->stop();
        }
        return;
    }
    auto it = buffers_.find("freddles");
    if (it == buffers_.end()) return;

    if (!freddlesSound_) {
        freddlesSound_.emplace(it->second);
        freddlesSound_->setLooping(true);
        freddlesSound_->setRelativeToListener(false);
        freddlesSound_->setMinDistance(3.0f);
        freddlesSound_->setAttenuation(0.85f);
    }

    float proximity = 1.f - std::clamp((distToPlayer - 2.0f) / 20.0f, 0.f, 1.f);
    float baseVol = 14.f + proximity * 82.f;
    float vol = effectiveVolume(AudioBus::Animatronic, baseVol);

    freddlesSound_->setPosition(freddyPos);
    freddlesSound_->setVolume(vol);
    if (vol > 0.2f && freddlesSound_->getStatus() != sf::Sound::Status::Playing) {
        freddlesSound_->play();
    } else if (vol <= 0.2f && freddlesSound_->getStatus() == sf::Sound::Status::Playing) {
        freddlesSound_->stop();
    }
}

void AudioManager::setFoxyRunningAudio(bool running, sf::Vector3f foxyPos) {
    if (!running || muted_) {
        if (foxyRunSound_ && foxyRunSound_->getStatus() == sf::Sound::Status::Playing) {
            foxyRunSound_->stop();
        }
        return;
    }
    auto it = buffers_.find("foxy_running");
    if (it == buffers_.end()) return;

    if (!foxyRunSound_) {
        foxyRunSound_.emplace(it->second);
        foxyRunSound_->setLooping(true);
        foxyRunSound_->setRelativeToListener(false);
        foxyRunSound_->setMinDistance(3.2f);
        foxyRunSound_->setAttenuation(0.70f);
    }
    foxyRunSound_->setPosition(foxyPos);
    float vol = effectiveVolume(AudioBus::Animatronic, 96.f);
    foxyRunSound_->setVolume(vol);
    if (vol > 0.2f && foxyRunSound_->getStatus() != sf::Sound::Status::Playing) {
        foxyRunSound_->play();
    }
}

void AudioManager::setPowerOutageAudioMode(bool out) {
    if (powerOutageMode_ == out) return;
    powerOutageMode_ = out;
    if (out) {
        play("power_outage", AudioBus::SFX, 95.f, 1.0f);
        if (musicBoxLoaded_ && musicBox_.getStatus() == sf::Sound::Status::Playing) {
            musicBox_.pause();
        }
        musicBoxReverseActive_ = false;
        if (musicBoxReverseLoaded_ && musicBoxReverse_.getStatus() == sf::Sound::Status::Playing) {
            musicBoxReverse_.stop();
        }
    }
    applyVolumes();
}

void AudioManager::updatePlayerFootsteps(bool activeGameplay, bool moving, bool sprinting, bool crouching) {
    if (!activeGameplay || !moving || muted_) {
        if (playerFootstepSound_ && playerFootstepSound_->getStatus() == sf::Sound::Status::Playing) {
            playerFootstepSound_->stop();
        }
        return;
    }
    auto it = buffers_.find("player_footsteps");
    if (it == buffers_.end()) return;
    if (!playerFootstepSound_) {
        playerFootstepSound_.emplace(it->second);
        playerFootstepSound_->setLooping(true);
        playerFootstepSound_->setRelativeToListener(true);
        playerFootstepSound_->setPosition({0.f, 0.f, 0.f});
    }
    float baseVol = crouching ? 38.f : (sprinting ? 86.f : 72.f);
    float pitch   = crouching ? 0.80f : (sprinting ? 1.24f : 1.00f);
    float vol = effectiveVolume(AudioBus::SFX, baseVol);
    playerFootstepSound_->setPitch(pitch);
    playerFootstepSound_->setVolume(vol);
    if (vol > 0.2f && playerFootstepSound_->getStatus() != sf::Sound::Status::Playing) {
        playerFootstepSound_->play();
    } else if (vol <= 0.2f && playerFootstepSound_->getStatus() == sf::Sound::Status::Playing) {
        playerFootstepSound_->stop();
    }
}

void AudioManager::updateAnimatronicWalkAudio(int idx, bool active, bool moving, bool running, sf::Vector3f pos) {
    if (idx < 0 || idx >= 4) return;
    auto& snd = animWalkSounds_[static_cast<size_t>(idx)];
    if (!active || !moving || muted_) {
        if (snd && snd->getStatus() == sf::Sound::Status::Playing) {
            snd->stop();
        }
        return;
    }
    auto it = buffers_.find("heavy_walking");
    if (it == buffers_.end()) return;
    if (!snd) {
        snd.emplace(it->second);
        snd->setLooping(true);
        snd->setRelativeToListener(false);
        snd->setMinDistance(4.5f);
        snd->setAttenuation(0.50f);
    }
    float baseVol = running ? 112.f : 92.f;
    float pitch   = running ? 1.24f : 0.94f;
    float vol = effectiveVolume(AudioBus::Animatronic, baseVol);
    snd->setPosition(pos);
    snd->setPitch(pitch);
    snd->setVolume(vol);
    if (vol > 0.2f && snd->getStatus() != sf::Sound::Status::Playing) {
        snd->play();
    } else if (vol <= 0.2f && snd->getStatus() == sf::Sound::Status::Playing) {
        snd->stop();
    }
}

bool AudioManager::playVoiceLine(int killerIdx) {
    stopVoiceLine();
    if (muted_) return false;
    const char* key = (killerIdx == 0) ? "voice_freddy"
                    : (killerIdx == 1) ? "voice_bonnie"
                    : (killerIdx == 2) ? "voice_chica"
                                       : nullptr;
    if (key == nullptr) return false; // Foxy (3) & Cupcake (4) have no voice line
    auto it = buffers_.find(key);
    if (it == buffers_.end()) return false;
    float vol = effectiveVolume(AudioBus::Animatronic, 96.f);
    if (vol <= 0.2f) return false;
    voiceLineSound_.emplace(it->second);
    voiceLineSound_->setRelativeToListener(true);
    voiceLineSound_->setPosition({0.f, 0.f, 0.f});
    voiceLineSound_->setVolume(vol);
    voiceLineSound_->play();
    return true;
}

bool AudioManager::isVoiceLinePlaying() const {
    return voiceLineSound_ && voiceLineSound_->getStatus() == sf::Sound::Status::Playing;
}

void AudioManager::stopVoiceLine() {
    if (voiceLineSound_) {
        voiceLineSound_->stop();
        voiceLineSound_.reset();
    }
}

void AudioManager::stopLoopingEntitySounds() {
    if (freddlesSound_) freddlesSound_->stop();
    if (foxyRunSound_) foxyRunSound_->stop();
    if (playerFootstepSound_) playerFootstepSound_->stop();
    if (heartbeatSound_) heartbeatSound_->stop();
    if (tenseBreathSound_) tenseBreathSound_->stop();
    if (animBreathSound_) animBreathSound_->stop();
    breathBurstTimer_ = 0.f;
    for (auto& s : animWalkSounds_) {
        if (s) s->stop();
    }
}

void AudioManager::updateHeartbeat(float intensity, bool active, bool urgentAttack) {
    float clamped = std::clamp(intensity, 0.f, 1.f);
    if (urgentAttack) clamped = std::max(clamped, 0.80f);
    if (!active || muted_ || paused_ || clamped < 0.04f) {
        if (heartbeatSound_ && heartbeatSound_->getStatus() == sf::Sound::Status::Playing) {
            heartbeatSound_->stop();
        }
        return;
    }
    auto it = buffers_.find("heartbeat");
    if (it == buffers_.end()) return;
    if (!heartbeatSound_) {
        heartbeatSound_.emplace(it->second);
        heartbeatSound_->setLooping(true);
        heartbeatSound_->setRelativeToListener(true);
        heartbeatSound_->setPosition({0.f, 0.f, 0.f});
    }
    // Smooth three-tier dynamic curve: subtle at low danger, crisp & urgent during attack/warning (never harsh)
    float baseVol = 14.f + clamped * 56.f + (urgentAttack ? 8.f : 0.f);
    float vol = effectiveVolume(AudioBus::Ambience, std::min(78.f, baseVol));
    float pitch = 0.84f + clamped * 0.56f + (urgentAttack ? 0.08f : 0.f);
    heartbeatSound_->setVolume(vol);
    heartbeatSound_->setPitch(std::min(1.48f, pitch));
    if (vol > 0.25f && heartbeatSound_->getStatus() != sf::Sound::Status::Playing) {
        heartbeatSound_->play();
    } else if (vol <= 0.25f && heartbeatSound_->getStatus() == sf::Sound::Status::Playing) {
        heartbeatSound_->stop();
    }
}

void AudioManager::updateTenseBreathing(float tension, bool active, float dt, bool urgentWarning) {
    float effTension = urgentWarning ? std::max(tension, 0.88f) : tension;
    if (!active || muted_ || paused_ || effTension < 0.22f) {
        breathBurstTimer_ = 0.f;
        if (tenseBreathSound_ && tenseBreathSound_->getStatus() == sf::Sound::Status::Playing) {
            tenseBreathSound_->stop();
        }
        return;
    }
    auto it = buffers_.find("breathing");
    if (it == buffers_.end()) return;
    if (!tenseBreathSound_) {
        tenseBreathSound_.emplace(it->second);
        tenseBreathSound_->setLooping(true);
        tenseBreathSound_->setRelativeToListener(true);
        tenseBreathSound_->setPosition({0.f, 0.f, 0.f});
    }

    // Duck player tense breathing slightly if 3D animatronic breathing is already loud nearby (prevents muddying)
    bool animBreathPlaying = (animBreathSound_ && animBreathSound_->getStatus() == sf::Sound::Status::Playing);
    float duck = animBreathPlaying ? 0.58f : 1.0f;

    float t = std::clamp((effTension - 0.22f) / 0.78f, 0.f, 1.f);
    if (urgentWarning) {
        // Continuous clearer anxious breathing during Freddy 10s failure warning
        float baseVol = (48.f + t * 24.f) * duck;
        float vol = effectiveVolume(AudioBus::Ambience, baseVol);
        tenseBreathSound_->setPitch(1.04f + t * 0.08f);
        tenseBreathSound_->setVolume(vol);
        if (vol > 0.25f && tenseBreathSound_->getStatus() != sf::Sound::Status::Playing) {
            tenseBreathSound_->play();
        }
        return;
    }

    if (breathBurstTimer_ > 0.f) {
        breathBurstTimer_ -= dt;
        // Smooth fade-out tail on each natural breathing phrase
        float env = std::min(1.f, breathBurstTimer_ / 0.75f);
        float baseVol = (26.f + t * 38.f) * env * duck;
        float vol = effectiveVolume(AudioBus::Ambience, baseVol);
        tenseBreathSound_->setVolume(vol);
        if (breathBurstTimer_ <= 0.f && tenseBreathSound_->getStatus() == sf::Sound::Status::Playing) {
            tenseBreathSound_->pause();
            // Natural non-mechanical pause between breathing waves
            breathCooldown_ = std::max(2.6f, 8.6f - t * 5.2f) + static_cast<float>((static_cast<int>(t * 1000.f) % 23)) * 0.11f;
        }
    } else {
        breathCooldown_ -= dt;
        if (breathCooldown_ <= 0.f) {
            breathBurstTimer_ = 3.2f + t * 2.6f;
            float pitch = 0.95f + t * 0.11f;
            tenseBreathSound_->setPitch(pitch);
            tenseBreathSound_->setVolume(effectiveVolume(AudioBus::Ambience, (26.f + t * 38.f) * duck));
            if (tenseBreathSound_->getStatus() != sf::Sound::Status::Playing) {
                tenseBreathSound_->play();
            }
        }
    }
}

void AudioManager::updateAnimatronicBreathing3D(bool active, sf::Vector3f pos, float distToPlayer) {
    if (!active || muted_ || paused_ || distToPlayer > 7.8f) {
        if (animBreathSound_ && animBreathSound_->getStatus() == sf::Sound::Status::Playing) {
            animBreathSound_->stop();
        }
        return;
    }
    auto it = buffers_.find("breathing");
    if (it == buffers_.end()) return;
    if (!animBreathSound_) {
        animBreathSound_.emplace(it->second);
        animBreathSound_->setLooping(true);
        animBreathSound_->setRelativeToListener(false);
        animBreathSound_->setMinDistance(2.6f);
        animBreathSound_->setAttenuation(1.15f);
    }
    float prox = 1.f - std::clamp((distToPlayer - 1.4f) / 6.4f, 0.f, 1.f);
    float vol = effectiveVolume(AudioBus::Animatronic, 26.f + prox * 52.f);
    animBreathSound_->setPosition(pos);
    animBreathSound_->setPitch(0.84f); // Deeper, heavier mechanical animatronic rasp
    animBreathSound_->setVolume(vol);
    if (vol > 0.25f && animBreathSound_->getStatus() != sf::Sound::Status::Playing) {
        animBreathSound_->play();
    } else if (vol <= 0.25f && animBreathSound_->getStatus() == sf::Sound::Status::Playing) {
        animBreathSound_->stop();
    }
}

void AudioManager::setPaused(bool paused) {
    if (paused_ == paused) return;
    paused_ = paused;
    auto toggleMusic = [&](sf::Music& m, bool loaded, bool shouldBePlaying) {
        if (!loaded) return;
        if (paused_) {
            if (m.getStatus() == sf::Sound::Status::Playing) m.pause();
        } else if (shouldBePlaying && !muted_) {
            if (m.getStatus() == sf::Sound::Status::Paused) m.play();
        }
    };
    auto toggleOptSound = [&](std::optional<sf::Sound>& s) {
        if (!s) return;
        if (paused_) {
            if (s->getStatus() == sf::Sound::Status::Playing) s->pause();
        } else if (!muted_) {
            if (s->getStatus() == sf::Sound::Status::Paused) s->play();
        }
    };

    toggleMusic(ambient_, ambientLoaded_, true);
    toggleMusic(musicBox_, musicBoxLoaded_, musicBoxAudible_ && !musicBoxReverseActive_ && !powerOutageMode_);
    toggleMusic(musicBoxReverse_, musicBoxReverseLoaded_, musicBoxReverseActive_ && !powerOutageMode_);
    toggleMusic(camAmbience_, camAmbienceLoaded_, camAmbienceActive_ && !powerOutageMode_);

    toggleOptSound(freddlesSound_);
    toggleOptSound(foxyRunSound_);
    toggleOptSound(playerFootstepSound_);
    toggleOptSound(heartbeatSound_);
    toggleOptSound(tenseBreathSound_);
    toggleOptSound(animBreathSound_);
    for (auto& ds : doorSounds_) toggleOptSound(ds);
    for (auto& aw : animWalkSounds_) toggleOptSound(aw);
}

void AudioManager::playFlashlightToggle(bool turnedOn, float baseVolume) {
    play(turnedOn ? "flashlight_on" : "flashlight_off", AudioBus::SFX, baseVolume, 1.0f);
}

void AudioManager::playCamSwitch() {
    if (muted_) return;
    float vol = effectiveVolume(AudioBus::SFX, 88.f);
    if (vol <= 0.01f) return;
    auto it = buffers_.find("cam_switch");
    if (it == buffers_.end()) return;
    if (camSwitchSound_ && camSwitchSound_->getStatus() == sf::Sound::Status::Playing) {
        camSwitchSound_->stop();
    }
    camSwitchSound_.emplace(it->second);
    camSwitchSound_->setRelativeToListener(true);
    camSwitchSound_->setPosition({0.f, 0.f, 0.f});
    camSwitchSound_->setVolume(vol);
    camSwitchSound_->play();
}

bool AudioManager::startDoorCloseSound(size_t doorIdx, sf::Vector3f pos) {
    if (doorIdx >= doorSounds_.size() || muted_) return false;
    auto it = buffers_.find("door_close");
    if (it == buffers_.end()) return false;
    float vol = effectiveVolume(AudioBus::SFX, 92.f);
    if (vol <= 0.01f) return false;
    if (doorSounds_[doorIdx] && doorSounds_[doorIdx]->getStatus() == sf::Sound::Status::Playing) {
        doorSounds_[doorIdx]->stop();
    }
    doorSounds_[doorIdx].emplace(it->second);
    doorSounds_[doorIdx]->setRelativeToListener(false);
    doorSounds_[doorIdx]->setPosition(pos);
    doorSounds_[doorIdx]->setMinDistance(2.8f);
    doorSounds_[doorIdx]->setAttenuation(1.05f);
    doorSounds_[doorIdx]->setVolume(vol);
    doorSounds_[doorIdx]->play();
    return true;
}

bool AudioManager::startDoorOpenSound(size_t doorIdx, sf::Vector3f pos) {
    if (doorIdx >= doorSounds_.size() || muted_) return false;
    auto it = buffers_.find("door_close");
    if (it == buffers_.end()) return false;
    float vol = effectiveVolume(AudioBus::SFX, 92.f);
    if (vol <= 0.01f) return false;
    if (doorSounds_[doorIdx] && doorSounds_[doorIdx]->getStatus() == sf::Sound::Status::Playing) {
        doorSounds_[doorIdx]->stop();
    }
    doorSounds_[doorIdx].emplace(it->second);
    doorSounds_[doorIdx]->setRelativeToListener(false);
    doorSounds_[doorIdx]->setPosition(pos);
    doorSounds_[doorIdx]->setMinDistance(2.8f);
    doorSounds_[doorIdx]->setAttenuation(1.05f);
    doorSounds_[doorIdx]->setVolume(vol);
    doorSounds_[doorIdx]->play();
    return true;
}

bool AudioManager::isDoorSoundPlaying(size_t doorIdx) const {
    if (doorIdx >= doorSounds_.size()) return false;
    return doorSounds_[doorIdx] && doorSounds_[doorIdx]->getStatus() == sf::Sound::Status::Playing;
}

void AudioManager::stopDoorSounds() {
    for (auto& ds : doorSounds_) {
        if (ds) {
            ds->stop();
            ds.reset();
        }
    }
}

void AudioManager::setCameraAmbienceActive(bool active) {
    if (!camAmbienceLoaded_) return;
    bool shouldPlay = active && !powerOutageMode_ && !muted_;
    camAmbienceActive_ = shouldPlay;
    applyVolumes();
    if (shouldPlay) {
        if (camAmbience_.getStatus() != sf::Sound::Status::Playing) {
            camAmbience_.play(); // Resumes from exact paused playback position!
        }
    } else {
        if (camAmbience_.getStatus() == sf::Sound::Status::Playing) {
            camAmbience_.pause(); // Preserves exact playback position!
        }
    }
}

void AudioManager::stopCameraAmbience() {
    camAmbienceActive_ = false;
    if (camAmbienceLoaded_ && camAmbience_.getStatus() != sf::Sound::Status::Stopped) {
        camAmbience_.stop();
    }
}

void AudioManager::playJumpscare() {
    if (jumpscareSound_ && jumpscareSound_->getStatus() == sf::Sound::Status::Playing) {
        return;
    }
    jumpscareFading_ = false;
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

void AudioManager::startJumpscareFadeOut(float durationSec) {
    if (!jumpscareSound_ || jumpscareSound_->getStatus() != sf::Sound::Status::Playing) {
        stopJumpscare();
        return;
    }
    jumpscareFading_ = true;
    jumpscareFadeTimer_ = 0.f;
    jumpscareFadeDuration_ = std::max(0.15f, durationSec);
    jumpscareFadeStartVol_ = jumpscareSound_->getVolume();
}

void AudioManager::stopJumpscare() {
    jumpscareFading_ = false;
    if (jumpscareSound_) {
        jumpscareSound_->stop();
        jumpscareSound_.reset();
    }
}

void AudioManager::update(float dt) {
    if (jumpscareFading_) {
        if (!jumpscareSound_ || jumpscareSound_->getStatus() == sf::Sound::Status::Stopped) {
            stopJumpscare();
        } else {
            jumpscareFadeTimer_ += dt;
            float t = std::clamp(jumpscareFadeTimer_ / jumpscareFadeDuration_, 0.f, 1.f);
            float factor = (1.f - t) * (1.f - t);
            float v = jumpscareFadeStartVol_ * factor;
            jumpscareSound_->setVolume(v);
            if (t >= 1.f || v <= 0.05f) {
                stopJumpscare();
            }
        }
    }
    activeSounds_.remove_if([](const sf::Sound& s) {
        return s.getStatus() == sf::Sound::Status::Stopped;
    });
}

void AudioManager::startMenuMusic() {
    applyVolumes();
    if (menuMusicLoaded_ && !muted_ && menuMusic_.getStatus() != sf::Sound::Status::Playing) {
        menuMusic_.play();
    }
}

void AudioManager::ensureMenuMusicPlaying() {
    if (!menuMusicLoaded_ || muted_) return;
    float vol = effectiveVolume(AudioBus::Music, 100.f);
    menuMusic_.setVolume(vol);
    if (vol > 0.01f && menuMusic_.getStatus() != sf::Sound::Status::Playing) {
        menuMusic_.play();
    }
}

void AudioManager::stopMenuMusic() {
    if (menuMusicLoaded_ && menuMusic_.getStatus() != sf::Sound::Status::Stopped) {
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
    if (ambientLoaded_ && ambient_.getStatus() != sf::Sound::Status::Stopped) {
        ambient_.stop();
    }
}

void AudioManager::startMusicBox(sf::Vector3f pos, int night) {
    (void)pos;
    if (!musicBoxLoaded_) return;
    musicBox_.stop();
    musicBox_.setRelativeToListener(true);
    musicBox_.setPosition({0.f, 0.f, 0.f});
    float speed = 1.10f + static_cast<float>(std::clamp(night, 1, 6) - 1) * 0.035f;
    musicBox_.setPitch(speed);
    musicBoxAudible_ = false;
    applyVolumes();
}

void AudioManager::stopMusicBox() {
    musicBoxAudible_ = false;
    musicBoxReverseActive_ = false;
    if (musicBoxLoaded_ && musicBox_.getStatus() != sf::Sound::Status::Stopped) {
        musicBox_.stop();
    }
    if (musicBoxReverseLoaded_ && musicBoxReverse_.getStatus() != sf::Sound::Status::Stopped) {
        musicBoxReverse_.stop();
    }
}

void AudioManager::setMusicBoxActive(bool audible) {
    if (!musicBoxLoaded_) return;
    bool shouldPlay = audible && !musicBoxReverseActive_ && !powerOutageMode_ && !muted_;
    if (musicBoxAudible_ == shouldPlay) {
        if (shouldPlay && musicBox_.getStatus() != sf::Sound::Status::Playing) {
            musicBox_.play();
        }
        return;
    }
    musicBoxAudible_ = shouldPlay;
    applyVolumes();
    if (shouldPlay) {
        if (musicBox_.getStatus() != sf::Sound::Status::Playing) {
            musicBox_.play();
        }
    } else {
        if (musicBox_.getStatus() == sf::Sound::Status::Playing) {
            musicBox_.pause();
        }
    }
}

void AudioManager::setReverseMusicBoxActive(bool active) {
    bool shouldPlay = active && !powerOutageMode_ && !muted_;
    if (musicBoxReverseActive_ == shouldPlay) {
        if (shouldPlay && musicBoxReverseLoaded_ && musicBoxReverse_.getStatus() != sf::Sound::Status::Playing) {
            musicBoxReverse_.play();
        }
        return;
    }
    musicBoxReverseActive_ = shouldPlay;
    if (shouldPlay && musicBoxLoaded_ && musicBox_.getStatus() == sf::Sound::Status::Playing) {
        musicBox_.pause();
    }
    applyVolumes();
    if (musicBoxReverseLoaded_) {
        if (shouldPlay) {
            if (musicBoxReverse_.getStatus() != sf::Sound::Status::Playing) {
                musicBoxReverse_.play();
            }
        } else {
            if (musicBoxReverse_.getStatus() != sf::Sound::Status::Stopped) {
                musicBoxReverse_.stop();
            }
        }
    }
}

void AudioManager::setMuted(bool muted) {
    muted_ = muted;
    applyVolumes();
    if (muted_) {
        stopMenuMusic();
        stopAmbient();
        stopMusicBox();
        stopCameraAmbience();
        stopDoorSounds();
        if (camSwitchSound_) camSwitchSound_->stop();
        stopJumpscare();
        stopVoiceLine();
        stopLoopingEntitySounds();
        for (auto& s : activeSounds_) s.stop();
        activeSounds_.clear();
    }
}

} // namespace fnn
