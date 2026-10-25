// Gangland Reborn - audio: streamed OGG music (data/streams) + WAV/OGG sound effects (data/sound)
#pragma once
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace gl
{

    struct SoundClip
    {
        std::vector<float> samples; // interleaved stereo, 44.1 kHz
    };

    class Audio
    {
    public:
        bool Init();
        void Shutdown();
        // Music loops until replaced. Empty path stops music.
        void PlayMusic(const std::string &vfsPath, float volume = 0.7f);
        const std::string &CurrentMusic() const { return mMusicPath; }
        // Fire-and-forget sound effect. pan -1..1
        void PlaySound(const std::string &vfsPath, float volume = 1.f, float pan = 0.f);
        void SetMasterVolume(float v) { mMaster = v; }

    private:
        const SoundClip *Load(const std::string &path);
        static void Callback(void *ud, unsigned char *stream, int len);
        void Mix(float *out, int frames);

        struct Voice
        {
            const SoundClip *clip;
            size_t pos;
            float gainL, gainR;
        };
        struct Music;
        unsigned int mDevice = 0;
        std::unique_ptr<Music> mMusic;
        std::string mMusicPath;
        std::vector<Voice> mVoices;
        std::unordered_map<std::string, std::unique_ptr<SoundClip>> mClips;
        float mMaster = 1.f;
    };

    Audio &GetAudio();

} // namespace gl
