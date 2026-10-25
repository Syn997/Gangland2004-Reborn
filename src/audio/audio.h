// =====================================================================================================
//  audio/audio.h - Music streaming and sound effects
// =====================================================================================================
//  * Music: one OGG stream at a time (data/streams/*.ogg), decoded on the fly, looped, faded in.
//  * Sounds: WAV or OGG clips (data/sound/...), decoded once into memory and mixed in software.
//
//  Everything is mixed to 44.1 kHz stereo float in the SDL audio callback (audio thread); the
//  public functions lock the device while they touch shared state.
//
//      GetAudio().PlayMusic("data/streams/theme.ogg");
//      GetAudio().PlaySound("data/sound/ui/click.wav", 0.5f);
// =====================================================================================================
#pragma once

#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace reborn {

class Audio {
public:
    Audio();
    ~Audio();

    /// Opens the default output device. Without one the game runs silently.
    bool Init();
    void Shutdown();

    /// Starts a looping music stream. Same path again = no restart. Empty path = silence.
    void PlayMusic(const std::string& vfsPath);
    const std::string& CurrentMusic() const { return mMusicPath; }
    void SetMusicVolume(float volume);
    float MusicVolume() const { return mMusicVolume; }

    /// Volume of all sound effects (0..1), applied when a sound starts.
    void SetSoundVolume(float volume);
    float SoundVolume() const { return mSoundVolume; }

    /// Fire-and-forget sound effect; pan from -1 (left) to 1 (right).
    void PlaySound(const std::string& vfsPath, float volume = 1.f, float pan = 0.f);

private:
    struct Clip {
        std::vector<float> samples;   // interleaved stereo at kSampleRate
    };
    struct Voice {
        const Clip* clip;
        size_t position;              // in frames
        float gainLeft, gainRight;
    };
    struct MusicStream;

    const Clip* LoadClip(const std::string& vfsPath);
    static void AudioCallback(void* userData, unsigned char* stream, int length);
    void Mix(float* out, int frames);   // runs on the audio thread
    void MixMusic(float* out, int frames);

    unsigned int mDevice = 0;
    std::unique_ptr<MusicStream> mMusic;
    std::string mMusicPath;
    float mMusicVolume = 0.7f;
    float mSoundVolume = 1.f;
    std::vector<Voice> mVoices;
    std::unordered_map<std::string, std::unique_ptr<Clip>> mClips;   // null entry = known missing
};

/// The engine-wide audio instance.
Audio& GetAudio();

}  // namespace reborn
