#include "AudioManager.h"
#include "Platform.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <fstream>

namespace fnn {

namespace {
constexpr float kPi = 3.14159265359f;
constexpr float kMasterHeadroom = 0.74f; // Prevents summed multi-source clipping past [-1.0, 1.0]

// Apply 6ms cosine fade-in and 8ms cosine fade-out in-memory so abrupt WAV edges never pop/click
void declickSoundBuffer(sf::SoundBuffer& buf) {
    const unsigned int sr = buf.getSampleRate();
    const unsigned int ch = buf.getChannelCount();
    const std::size_t count = buf.getSampleCount();
    if (sr == 0 || ch == 0 || count < ch * 8u) return;

    const std::size_t frames = count / ch;
    const std::size_t fadeInFrames  = std::min<std::size_t>(frames / 4u, static_cast<std::size_t>(sr * 0.006f));
    const std::size_t fadeOutFrames = std::min<std::size_t>(frames / 4u, static_cast<std::size_t>(sr * 0.008f));
    if (fadeInFrames < 4u && fadeOutFrames < 4u) return;

    std::vector<std::int16_t> copy(buf.getSamples(), buf.getSamples() + count);
    for (std::size_t f = 0; f < fadeInFrames; ++f) {
        float t = static_cast<float>(f) / static_cast<float>(fadeInFrames);
        float w = 0.5f - 0.5f * std::cos(kPi * t);
        for (unsigned int c = 0; c < ch; ++c) {
            copy[f * ch + c] = static_cast<std::int16_t>(std::round(static_cast<float>(copy[f * ch + c]) * w));
        }
    }
    for (std::size_t f = 0; f < fadeOutFrames; ++f) {
        std::size_t idx = frames - 1u - f;
        float t = static_cast<float>(f) / static_cast<float>(fadeOutFrames);
        float w = 0.5f - 0.5f * std::cos(kPi * t);
        for (unsigned int c = 0; c < ch; ++c) {
            copy[idx * ch + c] = static_cast<std::int16_t>(std::round(static_cast<float>(copy[idx * ch + c]) * w));
        }
    }
    sf::SoundBuffer clean;
    if (clean.loadFromSamples(copy.data(), copy.size(), ch, sr, buf.getChannelMap())) {
        buf = std::move(clean);
    }
}
} // namespace

void AudioManager::buildProceduralUiBuffers() {
    constexpr unsigned int kSR = 44100u;
    auto makeTone = [&](const std::string& key, float durSec, auto genSample) {
        std::size_t n = static_cast<std::size_t>(kSR * durSec);
        std::vector<std::int16_t> samples(n, 0);
        for (std::size_t i = 0; i < n; ++i) {
            float t = static_cast<float>(i) / static_cast<float>(kSR);
            float u = static_cast<float>(i) / static_cast<float>(std::max<std::size_t>(1u, n - 1u));
            float env = std::min(1.f, u / 0.08f) * (1.f - u) * (1.f - u);
            float v = std::clamp(genSample(t, u) * env, -0.95f, 0.95f);
            samples[i] = static_cast<std::int16_t>(v * 32767.f);
        }
        sf::SoundBuffer buf;
        if (buf.loadFromSamples(samples.data(), samples.size(), 1u, kSR, {sf::SoundChannel::Mono})) {
            declickSoundBuffer(buf);
            buffers_[key] = std::move(buf);
        }
    };

    // Crisp 32ms retro digital hover tick (debounced, zero harsh ringing)
    makeTone("ui_hover", 0.032f, [](float t, float u) {
        float f = 820.f - u * 260.f;
        float s = std::sin(2.f * kPi * f * t);
        float tri = (2.f / kPi) * std::asin(s);
        return (s * 0.55f + tri * 0.35f) * 0.28f;
    });
    // Classic retro / Clickteam horror UI select blip (64ms snappy pitch-stepped electronic blip)
    makeTone("ui_click", 0.064f, [](float t, float u) {
        // Two-stage crisp Clickteam frequency step: bright 980Hz attack -> crisp 1340Hz chime tail
        float f = (u < 0.24f) ? 980.f : 1340.f;
        float s1 = std::sin(2.f * kPi * f * t);
        float sq = std::tanh(s1 * 2.2f); // soft-clipped retro square character without digital aliasing
        float s2 = std::sin(2.f * kPi * (f * 2.0f) * t);
        float decay = std::exp(-u * 3.8f);
        return (sq * 0.52f + s1 * 0.30f + s2 * 0.14f) * decay * 0.50f;
    });
    // Muted low-frequency 95ms locked/denied feedback thud
    makeTone("ui_locked", 0.095f, [](float t, float u) {
        float f = 148.f - u * 48.f;
        return (std::sin(2.f * kPi * f * t) * 0.72f + std::sin(2.f * kPi * (f * 1.48f) * t) * 0.28f) * 0.38f;
    });
    // Subtle 58ms fluorescent starter crackle for Main Menu electrical flicker (very quiet, atmospheric)
    makeTone("ui_menu_spark", 0.058f, [](float t, float u) {
        float buzz = std::sin(2.f * kPi * 120.f * t) * 0.40f + std::sin(2.f * kPi * 360.f * t) * 0.25f;
        float crackle = std::sin(2.f * kPi * (1850.f + 920.f * std::sin(t * 240.f)) * t) * 0.35f;
        return (buzz + crackle) * std::exp(-u * 4.5f) * 0.24f;
    });
}

bool AudioManager::loadAll(const std::string& audioDir) {
    const std::array<std::string, 22> names = {
        "cam_switch", "cam_open", "cam_close", "shock",
        "door_slam", "door_close", "light_buzz", "footsteps",
        "clank_kitchen", "power_down", "jumpscare", "win_chime",
        "freddy_laugh", "fredbear_laugh", "vent_crawl", "forest_night",
        "foxy_stun", "freddles", "power_outage", "foxy_running",
        "flashlight_on", "flashlight_off"
    };
    bool ok = true;
    for (const auto& name : names) {
        sf::SoundBuffer buf;
        if (buf.loadFromFile(audioDir + "/" + name + ".wav")) {
            declickSoundBuffer(buf);
            buffers_[name] = std::move(buf);
        } else {
            ok = false;
        }
    }

    if (menuMusic_.openFromFile(audioDir + "/menu_music.ogg")) {
        menuMusic_.setLooping(true);
        menuMusic_.setRelativeToListener(true);
        // Trim exact 1143ms leading silence measured in menu_music.ogg for 100% gapless native looping
        sf::Time dur = menuMusic_.getDuration();
        if (dur > sf::milliseconds(2000)) {
            menuMusic_.setLoopPoints({sf::milliseconds(1150), dur - sf::milliseconds(1180)});
        }
        menuMusicLoaded_ = true;
    }
    if (ambient_.openFromFile(audioDir + "/ambient_fnaf4.ogg")) {
        ambient_.setLooping(true);
        ambient_.setRelativeToListener(true);
        sf::Time dur = ambient_.getDuration();
        if (dur > sf::milliseconds(2000)) {
            ambient_.setLoopPoints({sf::milliseconds(40), dur - sf::milliseconds(80)});
        }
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
        // Trim 3870ms silent tail in music_box.ogg for seamless looping
        sf::Time dur = musicBox_.getDuration();
        if (dur > sf::milliseconds(5000)) {
            musicBox_.setLoopPoints({sf::milliseconds(70), dur - sf::milliseconds(3960)});
        }
        musicBoxLoaded_ = true;
    } else if (musicBox_.openFromFile(audioDir + "/music_box.wav")) {
        musicBox_.setLooping(true);
        musicBox_.setRelativeToListener(true);
        musicBox_.setPosition({0.f, 0.f, 0.f});
        musicBoxLoaded_ = true;
    }

    // Optional door_open.wav
    {
        sf::SoundBuffer openBuf;
        if (openBuf.loadFromFile(audioDir + "/door_open.wav")) {
            declickSoundBuffer(openBuf);
            buffers_["door_open"] = std::move(openBuf);
        }
    }

    // Player footsteps, original animatronic heavy walking, breathing/heartbeat, and killer voice lines
    for (const char* extra : {"player_footsteps", "heavy_walking",
                              "voice_freddy", "voice_chica", "voice_bonnie", "heartbeat", "breathing"}) {
        sf::SoundBuffer eb;
        if (eb.loadFromFile(audioDir + "/" + extra + ".wav")) {
            declickSoundBuffer(eb);
            buffers_[extra] = std::move(eb);
        }
    }

    buildProceduralUiBuffers();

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
    std::ifstream in(Platform::savePath(path));
    if (!in.is_open()) return;
    std::vector<float> vals;
    float v = 0.f;
    while (in >> v && vals.size() < 8) vals.push_back(v);
    if (vals.size() == 3) {
        settings_.master = std::clamp(vals[0], 0.f, 100.f);
        settings_.music = std::clamp(vals[1], 0.f, 100.f);
        settings_.sfxAmbience = std::clamp(vals[2], 0.f, 100.f);
    } else if (vals.size() >= 6) {
        // Smooth migration from legacy 6-slider save_settings.dat
        settings_.master = std::clamp(vals[0], 0.f, 100.f);
        settings_.music = std::clamp(vals[2], 0.f, 100.f);
        float avgSfx = (vals[1] + vals[3] + vals[4]) / 3.f;
        settings_.sfxAmbience = std::clamp(avgSfx, 0.f, 100.f);
    }
}

void AudioManager::saveSettings(const std::string& path) const {
    std::ofstream out(Platform::savePath(path));
    out << settings_.master << " "
        << settings_.music << " "
        << settings_.sfxAmbience << "\n";
}

int AudioManager::countActiveVoices() const {
    int count = 0;
    for (const auto& s : activeSounds_) {
        if (s.getStatus() == sf::Sound::Status::Playing) ++count;
    }
    auto addOpt = [&](const std::optional<sf::Sound>& s) {
        if (s && s->getStatus() == sf::Sound::Status::Playing) ++count;
    };
    addOpt(freddlesSound_);
    addOpt(freddyLaughSound_);
    addOpt(foxyRunSound_);
    addOpt(playerFootstepSound_);
    addOpt(heartbeatSound_);
    addOpt(tenseBreathSound_);
    addOpt(animBreathSound_);
    addOpt(fredbearLaughSound_);
    addOpt(ventCrawlSound_);
    addOpt(forestAmbienceSound_);
    for (const auto& s : animWalkSounds_) addOpt(s);
    for (const auto& s : doorSounds_) addOpt(s);
    return count;
}

float AudioManager::effectiveVolume(AudioBus bus, float baseVolume) const {
    if (muted_) return 0.f;
    float busPct = 100.f;
    float busBalance = 1.0f;
    switch (bus) {
        case AudioBus::Music:
            busPct = settings_.music;
            busBalance = 0.92f;
            break;
        case AudioBus::Ambience:
            busPct = settings_.sfxAmbience;
            busBalance = 0.68f;
            break;
        case AudioBus::SFX:
            busPct = settings_.sfxAmbience;
            busBalance = 0.80f;
            break;
        case AudioBus::Animatronic:
            busPct = settings_.sfxAmbience;
            busBalance = 0.95f;
            break;
        case AudioBus::MusicBox:
            busPct = settings_.sfxAmbience;
            busBalance = 0.30f; // Crisp yet subtle beneath ambience
            break;
    }
    if (settings_.master <= 0.01f || busPct <= 0.01f) return 0.f;
    // Soft dynamic limiter scales down gently when many 3D sounds overlap (prevents clipping/crackling)
    int activeV = countActiveVoices();
    float limiter = (bus == AudioBus::Music) ? 1.0f
                  : (1.0f / std::sqrt(1.0f + static_cast<float>(std::max(0, activeV - 2)) * 0.14f));
    float vol = baseVolume * (settings_.master / 100.f) * (busPct / 100.f) * busBalance * kMasterHeadroom * limiter;
    return std::clamp(vol, 0.f, 92.f);
}

void AudioManager::rampSoundToTarget(std::optional<sf::Sound>& snd, float targetVol, float rampRate, bool pauseInsteadOfStop) {
    if (!snd) return;
    float step = std::min(1.f, std::max(0.001f, lastDt_) * rampRate);
    bool isPlaying = (snd->getStatus() == sf::Sound::Status::Playing);
    if (targetVol > 0.25f) {
        if (!isPlaying) {
            snd->setVolume(0.f);
            snd->play();
        }
        float cur = snd->getVolume();
        snd->setVolume(cur + (targetVol - cur) * step);
    } else if (isPlaying) {
        float cur = snd->getVolume();
        float next = cur + (0.f - cur) * step;
        if (next <= 0.22f) {
            snd->setVolume(0.f);
            if (pauseInsteadOfStop) snd->pause();
            else snd->stop();
        } else {
            snd->setVolume(next);
        }
    }
}

void AudioManager::applyVolumes() {
    if (menuMusicLoaded_) {
        // Dedicated Main Menu music gain: prominent & eerie right on entry without clipping,
        // strictly honoring Master & Music sliders while leaving gameplay/ambience/SFX unchanged
        float menuVol = 0.f;
        if (!muted_ && settings_.master > 0.01f && settings_.music > 0.01f) {
            float m = settings_.master / 100.f;
            float mu = std::pow(settings_.music / 100.f, 0.70f);
            menuVol = std::clamp(95.f * m * mu, 0.f, 95.f);
        }
        menuMusic_.setVolume(menuVol);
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
        rampSoundToTarget(freddlesSound_, 0.f, 22.f);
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
        freddlesSound_->setVolume(0.f);
    }

    float proximity = 1.f - std::clamp((distToPlayer - 2.0f) / 20.0f, 0.f, 1.f);
    float baseVol = 14.f + proximity * 82.f;
    float vol = effectiveVolume(AudioBus::Animatronic, baseVol);

    freddlesSound_->setPosition(freddyPos);
    rampSoundToTarget(freddlesSound_, vol, 18.f);
}

void AudioManager::playFreddyLaugh3D(sf::Vector3f worldPos, float pitch) {
    if (muted_ || paused_) return;
    auto it = buffers_.find("freddy_laugh");
    if (it == buffers_.end()) return;
    if (!freddyLaughSound_) {
        freddyLaughSound_.emplace(it->second);
        freddyLaughSound_->setLooping(false);
        freddyLaughSound_->setRelativeToListener(false);
        freddyLaughSound_->setMinDistance(4.2f);
        freddyLaughSound_->setAttenuation(0.58f);
    } else {
        freddyLaughSound_->stop();
    }
    freddyLaughSound_->setPosition(worldPos);
    freddyLaughSound_->setPitch(pitch);
    freddyLaughSound_->setVolume(effectiveVolume(AudioBus::Animatronic, 96.f));
    freddyLaughSound_->play();
}

void AudioManager::updateFreddyLaughPos(sf::Vector3f worldPos) {
    if (freddyLaughSound_ && freddyLaughSound_->getStatus() == sf::Sound::Status::Playing) {
        freddyLaughSound_->setPosition(worldPos);
    }
}

bool AudioManager::isFreddyLaughPlaying() const {
    return freddyLaughSound_ && freddyLaughSound_->getStatus() == sf::Sound::Status::Playing;
}

void AudioManager::stopFreddyLaugh() {
    if (freddyLaughSound_) {
        freddyLaughSound_->stop();
    }
}

void AudioManager::setFoxyRunningAudio(bool running, sf::Vector3f foxyPos) {
    if (!running || muted_) {
        rampSoundToTarget(foxyRunSound_, 0.f, 24.f);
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
        foxyRunSound_->setVolume(0.f);
    }
    foxyRunSound_->setPosition(foxyPos);
    float vol = effectiveVolume(AudioBus::Animatronic, 92.f);
    rampSoundToTarget(foxyRunSound_, vol, 22.f);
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
        rampSoundToTarget(playerFootstepSound_, 0.f, 26.f);
        return;
    }
    auto it = buffers_.find("player_footsteps");
    if (it == buffers_.end()) return;
    if (!playerFootstepSound_) {
        playerFootstepSound_.emplace(it->second);
        playerFootstepSound_->setLooping(true);
        playerFootstepSound_->setRelativeToListener(true);
        playerFootstepSound_->setPosition({0.f, 0.f, 0.f});
        playerFootstepSound_->setVolume(0.f);
    }
    float baseVol = crouching ? 38.f : (sprinting ? 84.f : 70.f);
    float pitch   = crouching ? 0.80f : (sprinting ? 1.24f : 1.00f);
    float vol = effectiveVolume(AudioBus::SFX, baseVol);
    playerFootstepSound_->setPitch(pitch);
    rampSoundToTarget(playerFootstepSound_, vol, 26.f);
}

void AudioManager::updateAnimatronicWalkAudio(int idx, bool active, bool moving, bool running, sf::Vector3f pos) {
    if (idx < 0 || idx >= 4) return;
    auto& snd = animWalkSounds_[static_cast<size_t>(idx)];
    if (!active || !moving || muted_) {
        rampSoundToTarget(snd, 0.f, 22.f);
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
        snd->setVolume(0.f);
    }
    float baseVol = running ? 92.f : 78.f;
    float pitch   = running ? 1.24f : 0.94f;
    float vol = effectiveVolume(AudioBus::Animatronic, baseVol);
    snd->setPosition(pos);
    snd->setPitch(pitch);
    rampSoundToTarget(snd, vol, 20.f);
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
    if (freddyLaughSound_) freddyLaughSound_->stop();
    if (fredbearLaughSound_) fredbearLaughSound_->stop();
    if (ventCrawlSound_) ventCrawlSound_->stop();
    if (forestAmbienceSound_) forestAmbienceSound_->stop();
    if (foxyRunSound_) foxyRunSound_->stop();
    if (playerFootstepSound_) playerFootstepSound_->stop();
    if (heartbeatSound_) heartbeatSound_->stop();
    if (tenseBreathSound_) tenseBreathSound_->stop();
    if (animBreathSound_) animBreathSound_->stop();
    breathBurstTimer_ = 0.f;
    breathCooldown_ = 3.5f;
    for (auto& s : animWalkSounds_) {
        if (s) s->stop();
    }
}

void AudioManager::updateHeartbeat(float intensity, bool active, bool urgentAttack) {
    float clamped = std::clamp(intensity, 0.f, 1.f);
    if (urgentAttack) clamped = std::max(clamped, 0.80f);
    if (!active || muted_ || paused_ || clamped < 0.04f) {
        rampSoundToTarget(heartbeatSound_, 0.f, 14.f);
        return;
    }
    auto it = buffers_.find("heartbeat");
    if (it == buffers_.end()) return;
    if (!heartbeatSound_) {
        heartbeatSound_.emplace(it->second);
        heartbeatSound_->setLooping(true);
        heartbeatSound_->setRelativeToListener(true);
        heartbeatSound_->setPosition({0.f, 0.f, 0.f});
        heartbeatSound_->setVolume(0.f);
    }
    float baseVol = 14.f + clamped * 54.f + (urgentAttack ? 8.f : 0.f);
    float vol = effectiveVolume(AudioBus::Ambience, std::min(76.f, baseVol));
    float pitch = 0.84f + clamped * 0.56f + (urgentAttack ? 0.08f : 0.f);
    heartbeatSound_->setPitch(std::min(1.48f, pitch));
    rampSoundToTarget(heartbeatSound_, vol, 14.f);
}

void AudioManager::updateTenseBreathing(float tension, bool active, float dt, bool urgentWarning) {
    float effTension = urgentWarning ? std::max(tension, 0.88f) : tension;
    if (!active || muted_ || paused_ || effTension < 0.22f) {
        breathBurstTimer_ = 0.f;
        rampSoundToTarget(tenseBreathSound_, 0.f, 14.f);
        return;
    }
    auto it = buffers_.find("breathing");
    if (it == buffers_.end()) return;
    if (!tenseBreathSound_) {
        tenseBreathSound_.emplace(it->second);
        tenseBreathSound_->setLooping(true);
        tenseBreathSound_->setRelativeToListener(true);
        tenseBreathSound_->setPosition({0.f, 0.f, 0.f});
        tenseBreathSound_->setVolume(0.f);
    }

    bool animBreathPlaying = (animBreathSound_ && animBreathSound_->getStatus() == sf::Sound::Status::Playing);
    float duck = animBreathPlaying ? 0.58f : 1.0f;

    float t = std::clamp((effTension - 0.22f) / 0.78f, 0.f, 1.f);
    if (urgentWarning) {
        float baseVol = (48.f + t * 24.f) * duck;
        float vol = effectiveVolume(AudioBus::Ambience, baseVol);
        tenseBreathSound_->setPitch(1.04f + t * 0.08f);
        rampSoundToTarget(tenseBreathSound_, vol, 16.f, true);
        return;
    }

    if (breathBurstTimer_ > 0.f) {
        breathBurstTimer_ -= dt;
        float env = std::min(1.f, breathBurstTimer_ / 0.75f);
        float baseVol = (26.f + t * 38.f) * env * duck;
        float vol = effectiveVolume(AudioBus::Ambience, baseVol);
        rampSoundToTarget(tenseBreathSound_, vol, 16.f, true);
        if (breathBurstTimer_ <= 0.f) {
            breathCooldown_ = std::max(2.6f, 8.6f - t * 5.2f) + static_cast<float>((static_cast<int>(t * 1000.f) % 23)) * 0.11f;
        }
    } else {
        rampSoundToTarget(tenseBreathSound_, 0.f, 16.f, true);
        breathCooldown_ -= dt;
        if (breathCooldown_ <= 0.f) {
            breathBurstTimer_ = 3.2f + t * 2.6f;
            float pitch = 0.95f + t * 0.11f;
            tenseBreathSound_->setPitch(pitch);
        }
    }
}

void AudioManager::updateAnimatronicBreathing3D(bool active, sf::Vector3f pos, float distToPlayer) {
    if (!active || muted_ || paused_ || distToPlayer > 7.8f) {
        rampSoundToTarget(animBreathSound_, 0.f, 16.f);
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
        animBreathSound_->setVolume(0.f);
    }
    float prox = 1.f - std::clamp((distToPlayer - 1.4f) / 6.4f, 0.f, 1.f);
    float vol = effectiveVolume(AudioBus::Animatronic, 26.f + prox * 50.f);
    animBreathSound_->setPosition(pos);
    animBreathSound_->setPitch(0.84f);
    rampSoundToTarget(animBreathSound_, vol, 16.f);
}

void AudioManager::setPaused(bool paused) {
    if (paused_ == paused) return;
    paused_ = paused;
    auto toggleMusic = [&](sf::Music& m, bool loaded, std::uint32_t bit, bool shouldBePlaying) {
        if (!loaded) return;
        if (paused_) {
            if (m.getStatus() == sf::Sound::Status::Playing) {
                m.pause();
                pausedMusicMask_ |= bit;
            }
        } else if ((pausedMusicMask_ & bit) != 0u && shouldBePlaying && !muted_) {
            if (m.getStatus() == sf::Sound::Status::Paused) m.play();
        }
    };
    auto toggleOptSound = [&](std::optional<sf::Sound>& s, std::uint32_t bit) {
        if (!s) return;
        if (paused_) {
            if (s->getStatus() == sf::Sound::Status::Playing) {
                s->pause();
                pausedSoundMask_ |= bit;
            }
        } else if ((pausedSoundMask_ & bit) != 0u && !muted_) {
            if (s->getStatus() == sf::Sound::Status::Paused) s->play();
        }
    };

    if (paused_) {
        pausedMusicMask_ = 0u;
        pausedSoundMask_ = 0u;
    }

    toggleMusic(ambient_, ambientLoaded_, 1u << 0, true);
    toggleMusic(musicBox_, musicBoxLoaded_, 1u << 1, musicBoxAudible_ && !musicBoxReverseActive_ && !powerOutageMode_);
    toggleMusic(musicBoxReverse_, musicBoxReverseLoaded_, 1u << 2, musicBoxReverseActive_ && !powerOutageMode_);
    toggleMusic(camAmbience_, camAmbienceLoaded_, 1u << 3, camAmbienceActive_ && !powerOutageMode_);
    toggleMusic(menuMusic_, menuMusicLoaded_, 1u << 4, true);

    toggleOptSound(freddlesSound_, 1u << 0);
    toggleOptSound(foxyRunSound_, 1u << 1);
    toggleOptSound(playerFootstepSound_, 1u << 2);
    toggleOptSound(heartbeatSound_, 1u << 3);
    toggleOptSound(tenseBreathSound_, 1u << 4);
    toggleOptSound(animBreathSound_, 1u << 5);
    toggleOptSound(camSwitchSound_, 1u << 6);
    for (size_t i = 0; i < doorSounds_.size(); ++i) toggleOptSound(doorSounds_[i], 1u << (7u + i));
    for (size_t i = 0; i < animWalkSounds_.size(); ++i) toggleOptSound(animWalkSounds_[i], 1u << (9u + i));
    toggleOptSound(freddyLaughSound_, 1u << 13);
    toggleOptSound(fredbearLaughSound_, 1u << 14);
    toggleOptSound(ventCrawlSound_, 1u << 15);
    toggleOptSound(forestAmbienceSound_, 1u << 16);

    for (auto& s : activeSounds_) {
        if (paused_) {
            if (s.getStatus() == sf::Sound::Status::Playing) s.pause();
        } else if (!muted_) {
            if (s.getStatus() == sf::Sound::Status::Paused) s.play();
        }
    }

    if (!paused_) {
        pausedMusicMask_ = 0u;
        pausedSoundMask_ = 0u;
    }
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
    if (!camSwitchSound_) {
        camSwitchSound_.emplace(it->second);
        camSwitchSound_->setRelativeToListener(true);
        camSwitchSound_->setPosition({0.f, 0.f, 0.f});
    } else {
        camSwitchSound_->stop();
    }
    camSwitchSound_->setVolume(vol);
    camSwitchSound_->play();
}

void AudioManager::playMenuHover(int buttonId) {
    if (muted_ || buttonId == lastHoverButtonId_ || hoverDebounceTimer_ > 0.f) return;
    lastHoverButtonId_ = buttonId;
    hoverDebounceTimer_ = 0.055f; // 55ms strict debounce prevents rapid-hover audio glitching
    auto it = buffers_.find("ui_hover");
    if (it == buffers_.end()) return;
    float vol = effectiveVolume(AudioBus::SFX, 78.f);
    if (vol <= 0.1f) return;
    if (!uiHoverSound_) {
        uiHoverSound_.emplace(it->second);
        uiHoverSound_->setRelativeToListener(true);
        uiHoverSound_->setPosition({0.f, 0.f, 0.f});
    } else {
        uiHoverSound_->setVolume(0.f);
        uiHoverSound_->stop();
    }
    uiHoverSound_->setVolume(vol);
    uiHoverSound_->play();
}

void AudioManager::playMenuClick() {
    if (muted_) return;
    auto it = buffers_.find("ui_click");
    if (it == buffers_.end()) return;
    float vol = effectiveVolume(AudioBus::SFX, 84.f);
    if (vol <= 0.1f) return;
    if (!uiFeedbackSound_) {
        uiFeedbackSound_.emplace(it->second);
        uiFeedbackSound_->setRelativeToListener(true);
        uiFeedbackSound_->setPosition({0.f, 0.f, 0.f});
    } else {
        uiFeedbackSound_->setVolume(0.f);
        uiFeedbackSound_->stop();
        uiFeedbackSound_->setBuffer(it->second);
    }
    uiFeedbackSound_->setVolume(vol);
    uiFeedbackSound_->play();
}

void AudioManager::playMenuLocked() {
    if (muted_ || hoverDebounceTimer_ > 0.f) return;
    hoverDebounceTimer_ = 0.08f;
    auto it = buffers_.find("ui_locked");
    if (it == buffers_.end()) return;
    float vol = effectiveVolume(AudioBus::SFX, 82.f);
    if (vol <= 0.1f) return;
    if (!uiFeedbackSound_) {
        uiFeedbackSound_.emplace(it->second);
        uiFeedbackSound_->setRelativeToListener(true);
        uiFeedbackSound_->setPosition({0.f, 0.f, 0.f});
    } else {
        uiFeedbackSound_->setVolume(0.f);
        uiFeedbackSound_->stop();
        uiFeedbackSound_->setBuffer(it->second);
    }
    uiFeedbackSound_->setVolume(vol);
    uiFeedbackSound_->play();
}

void AudioManager::playMenuLightSpark(float intensity) {
    if (muted_) return;
    auto it = buffers_.find("ui_menu_spark");
    if (it == buffers_.end()) return;
    float vol = effectiveVolume(AudioBus::SFX, std::clamp(intensity, 0.2f, 1.0f) * 30.f);
    if (vol <= 0.1f) return;
    if (!menuSparkSound_) {
        menuSparkSound_.emplace(it->second);
        menuSparkSound_->setRelativeToListener(true);
        menuSparkSound_->setPosition({0.f, 0.f, 0.f});
    } else if (menuSparkSound_->getStatus() == sf::Sound::Status::Playing) {
        return; // Never stack overlapping electrical sparks
    }
    menuSparkSound_->setPitch(0.88f + static_cast<float>(std::rand() % 25) * 0.01f);
    menuSparkSound_->setVolume(vol);
    menuSparkSound_->play();
}

void AudioManager::resetMenuHoverTracking() {
    lastHoverButtonId_ = -1;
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
    // Unified door open/close audio: both doors use the exact same door_close clip
    return startDoorCloseSound(doorIdx, pos);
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
    float vol = effectiveVolume(AudioBus::SFX, 96.f);
    if (settings_.master > 0.01f && settings_.sfxAmbience > 0.01f && !muted_) {
        vol = std::clamp(82.f * (settings_.master / 100.f) * std::max(0.45f, settings_.sfxAmbience / 100.f) * kMasterHeadroom, 0.f, 88.f);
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

void AudioManager::playWinChime() {
    if (muted_) return;
    auto it = buffers_.find("win_chime");
    if (it == buffers_.end()) return;
    if (!winChimeSound_) {
        winChimeSound_.emplace(it->second);
        winChimeSound_->setRelativeToListener(true);
        winChimeSound_->setPosition({0.f, 0.f, 0.f});
        winChimeSound_->setLooping(false);
    } else {
        winChimeSound_->stop();
    }
    winChimeSound_->setPitch(1.0f);
    winChimeSound_->setVolume(effectiveVolume(AudioBus::SFX, 100.f));
    winChimeSound_->play();
}

void AudioManager::distortWinChime(float progress01, float elapsed) {
    if (!winChimeSound_ || winChimeSound_->getStatus() != sf::Sound::Status::Playing) return;
    float p = std::clamp(progress01, 0.f, 1.f);
    // Tape-drag pitch drop + harsh wobble glitch for Night 5 6:00 AM malfunction!
    float wobble = std::sin(elapsed * 54.f) * (0.08f + 0.14f * p);
    float pitch = std::clamp(1.0f - p * 0.66f + wobble, 0.22f, 1.15f);
    float stutter = (std::sin(elapsed * 44.f) > -0.35f) ? 1.0f : 0.32f;
    winChimeSound_->setPitch(pitch);
    winChimeSound_->setVolume(effectiveVolume(AudioBus::SFX, 100.f * stutter));
}

void AudioManager::stopWinChime() {
    if (winChimeSound_) winChimeSound_->stop();
}

void AudioManager::playFredbearLaugh3D(sf::Vector3f worldPos, float pitch) {
    if (muted_ || paused_) return;
    auto it = buffers_.find("fredbear_laugh");
    if (it == buffers_.end()) return;
    if (!fredbearLaughSound_) {
        fredbearLaughSound_.emplace(it->second);
        fredbearLaughSound_->setLooping(false);
        fredbearLaughSound_->setRelativeToListener(false);
        fredbearLaughSound_->setMinDistance(4.5f);
        fredbearLaughSound_->setAttenuation(0.45f);
    } else {
        fredbearLaughSound_->stop();
    }
    fredbearLaughSound_->setPosition(worldPos);
    fredbearLaughSound_->setPitch(std::clamp(pitch, 0.72f, 1.18f));
    fredbearLaughSound_->setVolume(effectiveVolume(AudioBus::Animatronic, 100.f));
    fredbearLaughSound_->play();
}

void AudioManager::updateFredbearLaughPos(sf::Vector3f worldPos) {
    if (fredbearLaughSound_ && fredbearLaughSound_->getStatus() == sf::Sound::Status::Playing) {
        fredbearLaughSound_->setPosition(worldPos);
    }
}

bool AudioManager::isFredbearLaughPlaying() const {
    return fredbearLaughSound_ && fredbearLaughSound_->getStatus() == sf::Sound::Status::Playing;
}

void AudioManager::stopFredbearLaugh() {
    if (fredbearLaughSound_) fredbearLaughSound_->stop();
}

void AudioManager::updateVentCrawlAudio(bool inVent, bool crawling) {
    if (!inVent || !crawling || muted_ || paused_) {
        rampSoundToTarget(ventCrawlSound_, 0.f, inVent ? 18.f : 26.f, inVent);
        return;
    }
    auto it = buffers_.find("vent_crawl");
    if (it == buffers_.end()) return;
    if (!ventCrawlSound_) {
        ventCrawlSound_.emplace(it->second);
        ventCrawlSound_->setLooping(true);
        ventCrawlSound_->setRelativeToListener(true);
        ventCrawlSound_->setPosition({0.f, 0.f, 0.f});
        ventCrawlSound_->setVolume(0.f);
    }
    ventCrawlSound_->setPitch(1.0f);
    rampSoundToTarget(ventCrawlSound_, effectiveVolume(AudioBus::SFX, 86.f), 20.f);
}

void AudioManager::stopVentCrawlAudio() {
    if (ventCrawlSound_) ventCrawlSound_->stop();
}

void AudioManager::setForestAmbienceActive(bool active) {
    if (!active || muted_ || paused_) {
        rampSoundToTarget(forestAmbienceSound_, 0.f, 6.f);
        return;
    }
    auto it = buffers_.find("forest_night");
    if (it == buffers_.end()) return;
    if (!forestAmbienceSound_) {
        forestAmbienceSound_.emplace(it->second);
        forestAmbienceSound_->setLooping(true);
        forestAmbienceSound_->setRelativeToListener(true);
        forestAmbienceSound_->setPosition({0.f, 0.f, 0.f});
        forestAmbienceSound_->setVolume(0.f);
    }
    forestAmbienceSound_->setPitch(1.0f);
    rampSoundToTarget(forestAmbienceSound_, effectiveVolume(AudioBus::Ambience, 72.f), 4.5f);
}

void AudioManager::stopForestAmbience() {
    if (forestAmbienceSound_) forestAmbienceSound_->stop();
}

void AudioManager::update(float dt) {
    lastDt_ = std::clamp(dt, 0.001f, 0.05f);
    if (hoverDebounceTimer_ > 0.f) {
        hoverDebounceTimer_ = std::max(0.f, hoverDebounceTimer_ - lastDt_);
    }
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
        if (menuMusic_.getDuration() > sf::milliseconds(2000)) {
            menuMusic_.setPlayingOffset(sf::milliseconds(1150)); // Skip leading silence immediately
        }
        menuMusic_.play();
    }
}

void AudioManager::ensureMenuMusicPlaying() {
    if (!menuMusicLoaded_ || muted_) return;
    float vol = effectiveVolume(AudioBus::Music, 100.f);
    menuMusic_.setVolume(vol);
    // Native gapless looping handles repeats automatically; only kick off if completely stopped
    if (vol > 0.01f && menuMusic_.getStatus() == sf::Sound::Status::Stopped) {
        if (menuMusic_.getDuration() > sf::milliseconds(2000)) {
            menuMusic_.setPlayingOffset(sf::milliseconds(1150));
        }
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
