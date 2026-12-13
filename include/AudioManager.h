#pragma once

#include <SFML/Audio.hpp>
#include <SFML/System/Vector3.hpp>
#include <array>
#include <cstdint>
#include <list>
#include <optional>
#include <string>
#include <unordered_map>

namespace fnn {

enum class AudioBus {
    Ambience = 0,
    Music,
    SFX,
    Animatronic,
    MusicBox
};

struct AudioSettings {
    float master = 100.f;      // 0..100
    float music = 42.f;        // 0..100 (Menu & Music Box)
    float sfxAmbience = 65.f;  // 0..100 (SFX, Ambience & Animatronics)
};

class AudioManager {
public:
    bool loadAll(const std::string& audioDir);
    void loadSettings(const std::string& path = "save_settings.dat");
    void saveSettings(const std::string& path = "save_settings.dat") const;

    void setListener(sf::Vector3f pos, float yawDeg);
    void play(const std::string& id, AudioBus bus = AudioBus::SFX, float baseVolume = 85.f, float pitch = 1.f);
    void play3D(const std::string& id, AudioBus bus, sf::Vector3f worldPos, float baseVolume = 90.f, float pitch = 1.f);
    void playFlashlightToggle(bool turnedOn, float baseVolume = 85.f);
    void playCamSwitch();
    void playMenuHover(int buttonId);
    void playMenuClick();
    void playMenuLocked();
    void playMenuLightSpark(float intensity = 0.7f);
    void resetMenuHoverTracking();
    bool startDoorCloseSound(size_t doorIdx, sf::Vector3f pos);
    bool startDoorOpenSound(size_t doorIdx, sf::Vector3f pos);
    bool isDoorSoundPlaying(size_t doorIdx) const;
    void stopDoorSounds();
    void setCameraAmbienceActive(bool active);
    void stopCameraAmbience();
    void playJumpscare();
    void startJumpscareFadeOut(float durationSec = 1.35f);
    void stopJumpscare();
    void playWinChime();
    void distortWinChime(float progress01, float elapsed);
    void stopWinChime();
    void update(float dt);

    void updateFreddlesAudio(bool active, sf::Vector3f freddyPos, float distToPlayer);
    void playFreddyLaugh3D(sf::Vector3f worldPos, float pitch = 1.0f);
    void updateFreddyLaughPos(sf::Vector3f worldPos);
    bool isFreddyLaughPlaying() const;
    void stopFreddyLaugh();
    void playFredbearLaugh3D(sf::Vector3f worldPos, float pitch = 1.0f);
    void updateFredbearLaughPos(sf::Vector3f worldPos);
    bool isFredbearLaughPlaying() const;
    void stopFredbearLaugh();
    void updateVentCrawlAudio(bool inVent, bool crawling);
    void stopVentCrawlAudio();
    void setForestAmbienceActive(bool active);
    void stopForestAmbience();
    void setFoxyRunningAudio(bool running, sf::Vector3f foxyPos);
    void updatePlayerFootsteps(bool activeGameplay, bool moving, bool sprinting, bool crouching);
    void updateAnimatronicWalkAudio(int idx, bool active, bool moving, bool running, sf::Vector3f pos);
    bool playVoiceLine(int killerIdx);
    bool isVoiceLinePlaying() const;
    void stopVoiceLine();
    void setPowerOutageAudioMode(bool out);
    void stopLoopingEntitySounds();
    void updateHeartbeat(float intensity, bool active, bool urgentAttack = false);
    void updateTenseBreathing(float tension, bool active, float dt, bool urgentWarning = false);
    void updateAnimatronicBreathing3D(bool active, sf::Vector3f pos, float distToPlayer);
    void setPaused(bool paused);

    void startMenuMusic();
    void ensureMenuMusicPlaying();
    void stopMenuMusic();
    void startAmbient();
    void stopAmbient();
    void startMusicBox(sf::Vector3f pos, int night);
    void stopMusicBox();
    void setMusicBoxActive(bool audible);
    void setReverseMusicBoxActive(bool active);
    bool isReverseMusicBoxActive() const { return musicBoxReverseActive_; }

    void setMuted(bool muted);
    bool isMuted() const { return muted_; }

    AudioSettings& settings() { return settings_; }
    const AudioSettings& settings() const { return settings_; }
    void applyVolumes();

private:
    std::unordered_map<std::string, sf::SoundBuffer> buffers_;
    std::list<sf::Sound> activeSounds_;
    std::optional<sf::Sound> jumpscareSound_;
    std::optional<sf::Sound> winChimeSound_;
    std::optional<sf::Sound> freddlesSound_;
    std::optional<sf::Sound> freddyLaughSound_;
    std::optional<sf::Sound> fredbearLaughSound_;
    std::optional<sf::Sound> ventCrawlSound_;
    std::optional<sf::Sound> forestAmbienceSound_;
    std::optional<sf::Sound> foxyRunSound_;
    std::optional<sf::Sound> camSwitchSound_;
    std::optional<sf::Sound> uiHoverSound_;
    std::optional<sf::Sound> uiFeedbackSound_;
    std::optional<sf::Sound> menuSparkSound_;
    float hoverDebounceTimer_ = 0.f;
    int lastHoverButtonId_ = -1;
    float lastDt_ = 1.f / 60.f;
    std::array<std::optional<sf::Sound>, 2> doorSounds_;
    std::optional<sf::Sound> playerFootstepSound_;
    std::array<std::optional<sf::Sound>, 4> animWalkSounds_;
    std::optional<sf::Sound> voiceLineSound_;
    std::optional<sf::Sound> heartbeatSound_;
    std::optional<sf::Sound> tenseBreathSound_;
    std::optional<sf::Sound> animBreathSound_;
    float breathCooldown_ = 3.5f;
    float breathBurstTimer_ = 0.f;
    bool paused_ = false;
    std::uint32_t pausedSoundMask_ = 0u;
    std::uint32_t pausedMusicMask_ = 0u;

    sf::Music menuMusic_;
    sf::Music ambient_;
    sf::Music musicBox_;
    sf::Music musicBoxReverse_;
    sf::Music camAmbience_;
    bool menuMusicLoaded_ = false;
    bool ambientLoaded_ = false;
    bool musicBoxLoaded_ = false;
    bool musicBoxReverseLoaded_ = false;
    bool camAmbienceLoaded_ = false;
    bool camAmbienceActive_ = false;
    bool musicBoxAudible_ = false;
    bool musicBoxReverseActive_ = false;
    bool powerOutageMode_ = false;
    bool muted_ = false;
    bool jumpscareFading_ = false;
    float jumpscareFadeTimer_ = 0.f;
    float jumpscareFadeDuration_ = 1.35f;
    float jumpscareFadeStartVol_ = 0.f;

    AudioSettings settings_;

    int countActiveVoices() const;
    float effectiveVolume(AudioBus bus, float baseVolume) const;
    void rampSoundToTarget(std::optional<sf::Sound>& snd, float targetVol, float rampRate, bool pauseInsteadOfStop = false);
    void buildProceduralUiBuffers();
};

} // namespace fnn
