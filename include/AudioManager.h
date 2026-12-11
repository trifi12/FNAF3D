#pragma once

#include <SFML/Audio.hpp>
#include <SFML/System/Vector3.hpp>
#include <array>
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
    float ambience = 70.f;     // Clear horror ambience
    float music = 65.f;        // Menu Music
    float sfx = 80.f;          // Doors, cameras, flashlight, footsteps
    float animatronic = 90.f;  // Animatronic footsteps, cues, voice lines
    float musicBox = 40.f;     // Audible without drowning warning cues
};

class AudioManager {
public:
    bool loadAll(const std::string& audioDir);
    void loadSettings(const std::string& path = "save_settings.dat");
    void saveSettings(const std::string& path = "save_settings.dat") const;

    void setListener(sf::Vector3f pos, float yawDeg);
    void play(const std::string& id, AudioBus bus = AudioBus::SFX, float baseVolume = 85.f, float pitch = 1.f);
    void play3D(const std::string& id, AudioBus bus, sf::Vector3f worldPos, float baseVolume = 90.f, float pitch = 1.f);
    void playFlashlightToggle(bool turnedOn, float baseVolume = 90.f);
    void playCamSwitch();
    bool startDoorCloseSound(size_t doorIdx, sf::Vector3f pos);
    bool startDoorOpenSound(size_t doorIdx, sf::Vector3f pos);
    bool isDoorSoundPlaying(size_t doorIdx) const;
    void stopDoorSounds();
    void setCameraAmbienceActive(bool active);
    void stopCameraAmbience();
    void playJumpscare();
    void startJumpscareFadeOut(float durationSec = 1.35f);
    void stopJumpscare();
    void update(float dt);

    void updateFreddlesAudio(bool active, sf::Vector3f freddyPos, float distToPlayer);
    void setFoxyRunningAudio(bool running, sf::Vector3f foxyPos);
    void updatePlayerFootsteps(bool activeGameplay, bool moving, bool sprinting, bool crouching);
    void updateAnimatronicWalkAudio(int idx, bool active, bool moving, bool running, sf::Vector3f pos);
    bool playVoiceLine(int killerIdx);
    bool isVoiceLinePlaying() const;
    void stopVoiceLine();
    void setPowerOutageAudioMode(bool out);
    void stopLoopingEntitySounds();

    void pauseGameplayAudio();
    void resumeGameplayAudio();
    bool isGameplayAudioPaused() const { return gameplayPaused_; }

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
    std::optional<sf::Sound> freddlesSound_;
    std::optional<sf::Sound> foxyRunSound_;
    std::optional<sf::Sound> camSwitchSound_;
    std::array<std::optional<sf::Sound>, 2> doorSounds_;
    std::optional<sf::Sound> playerFootstepSound_;
    std::array<std::optional<sf::Sound>, 4> animWalkSounds_;
    std::optional<sf::Sound> voiceLineSound_;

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
    bool gameplayPaused_ = false;
    bool jumpscareFading_ = false;
    float jumpscareFadeTimer_ = 0.f;
    float jumpscareFadeDuration_ = 1.35f;
    float jumpscareFadeStartVol_ = 0.f;

    struct PausedAudioState {
        bool ambient = false;
        bool musicBox = false;
        bool musicBoxReverse = false;
        bool camAmbience = false;
        bool freddles = false;
        bool foxyRun = false;
        bool camSwitch = false;
        bool playerFootstep = false;
        std::array<bool, 2> doors{false, false};
        std::array<bool, 4> animWalks{false, false, false, false};
    } pausedState_;

    AudioSettings settings_;

    float effectiveVolume(AudioBus bus, float baseVolume) const;
};

} // namespace fnn
