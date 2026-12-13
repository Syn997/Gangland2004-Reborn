// SPDX-License-Identifier: GPL-3.0-or-later
// =====================================================================================================
//  audio/audio.h - Music streaming and sound effects
// =====================================================================================================
//  * Music: one OGG stream at a time (data/streams/*.ogg), decoded on the fly, looped; a new one fades in, cuts in
//    or cross-fades with the old one (MusicChange).
//  * Sounds: WAV or OGG clips (data/sound/...), decoded once into memory and mixed in software.
//
//  Everything is mixed to 44.1 kHz stereo float in the SDL audio callback (audio thread); the
//  public functions lock the device while they touch shared state.
//
//      GetAudio().PlayMusic("data/streams/theme.ogg");
//      GetAudio().PlaySound("data/sound/ui/click.wav", 0.5f);
//
//  Sounds in the world follow the original's sound manager (gangland.exe 0x50a620, milestone 9D.13): FMOD 3D
//  sounds heard from the point on the ground the camera looks at (0x5bc4d0 -> FSOUND_3D_Listener_SetAttributes),
//  full volume up to the sample's minimum distance and minimum / distance beyond it (FMOD's rolloff 1; the samples
//  keep FMOD's default minimum of 1 m unless the game sets another, 0x609370); a sound with the "cull" flag is not
//  started more than 20 m from that point (0x50a740, 20.0 at 0x66e788); the same sample does not start again
//  within its kind's interval (0x50a9a0, set in 0x50a450). Loops (car engines) move and change pitch while they
//  play (FSOUND_3D_SetAttributes / FSOUND_SetFrequency).
// =====================================================================================================
#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace reborn {

/// How a new music stream replaces the one playing (PlayMusic).
enum class MusicChange {
    FadeIn,      // Reborn's menus: the old stream stops, the new one fades in over 1.5 s
    Cut,         // the original's stream call (0x6087e0) with "cross-fade" 0: every stream stops, the new one starts
                 // at full volume (the battle and game-over music, 0x5af9c4 / 0x5afae8)
    CrossFade,   // with "cross-fade" 1 (the day / night music, 0x5afa3e / 0x5afac7): the old stream fades out while
                 // the new one fades in, linearly over 4 s (0x608670: (now - start) x volume x 0.25); with nothing
                 // playing the new one starts at full volume
};

/// The original's sound kinds (the third argument of 0x50a620) and the time before the same sample may start again.
enum class SoundKind {
    Door = 0,      // doors opening and closing
    Attack = 1,    // shots, blows, cries, ricochets, explosions: 0.1 s
    Speech = 2,    // what the men say
    Ui = 3,        // flat, not placed (0.05 s)
    Engine = 4,    // car engines
    Wreck = 5,     // car crashes and burning cars: 1 s
};

class Audio {
public:
    static constexpr float kCullDistance = 20.f;   // metres (0x66e788)

    Audio();
    ~Audio();

    /// Opens the default output device. Without one the game runs silently.
    bool Init();
    void Shutdown();

    /// Starts a looping music stream. Same path again = no restart. Empty path = silence.
    /// `keepCurrent`: the stream playing now is put aside where it is (the battle music, App::UpdateMusic); a later
    /// PlayMusic of that path goes on from there instead of from the start. `change`: how the new stream comes in.
    void PlayMusic(const std::string& vfsPath, bool keepCurrent = false, MusicChange change = MusicChange::FadeIn);
    const std::string& CurrentMusic() const { return mMusicPath; }
    void SetMusicVolume(float volume);
    float MusicVolume() const { return mMusicVolume; }

    /// Volume of all sound effects (0..1), applied when a sound starts.
    void SetSoundVolume(float volume);
    float SoundVolume() const { return mSoundVolume; }

    /// Fire-and-forget sound effect; pan from -1 (left) to 1 (right). `voiceId`: if given, a handle for StopSound
    /// (0 when nothing started).
    void PlaySound(const std::string& vfsPath, float volume = 1.f, float pan = 0.f, int* voiceId = nullptr);

    /// Where the sounds are heard from: the point the camera looks at, and the camera's yaw (radians around Y, as
    /// render/scene/camera.h) for left and right.
    void SetListener(float x, float y, float z, float yaw);
    /// A sound at a point of the world (the original's 0x50a620). `minDistance`: full volume up to here. `cull`: not
    /// started further than kCullDistance from the listener. False if it was not started. `voiceId`: if given, a
    /// handle for StopSound (0 when nothing started).
    bool PlaySoundAt(const std::string& vfsPath, float x, float y, float z, SoundKind kind, float minDistance = 1.f,
                     bool cull = true, float volume = 1.f, int* voiceId = nullptr);
    /// Stops a sound started with a handle (PlaySound / PlaySoundAt `voiceId`, StartLoop) if it still plays.
    void StopSound(int id);
    /// A looping sound at a point (an engine); 0 if it was not started (too far, or the sample is missing).
    int StartLoop(const std::string& vfsPath, float x, float y, float z, SoundKind kind, float minDistance = 1.f,
                  bool cull = true, float volume = 1.f);
    /// Moves a loop and sets its playback rate in Hz (FSOUND_SetFrequency; the sample's own rate plays it as it is).
    void MoveLoop(int id, float x, float y, float z, float frequency);
    void StopLoop(int id);
    void StopAllLoops();
    int RunningLoops() const;

    /// Milestone G.10: the sound of rain, 0 (none) .. 1 (a downpour), made here (the original has none): a hiss of
    /// filtered noise, single drops pattering left and right and a low rush in heavy rain. Fades to a new level
    /// over about half a second; follows the effects volume.
    void SetRain(float level);
    float RainLevel() const { return mRainTarget; }

    /// Milestone Q.6 (Reborn's own; FMOD 3 had no geometry here): how much a sound at (x, z) is hidden from the
    /// listener at (lx, lz) by buildings, 0 (free) .. 1 (behind a whole building). A hidden sound is quieter and
    /// muffled (a low-pass). `owner` lets the one who set it take it away again (ClearOcclusion), nobody else.
    using Occlusion = std::function<float(float x, float z, float lx, float lz)>;
    void SetOcclusion(const void* owner, Occlusion occlusion);
    void ClearOcclusion(const void* owner);

    /// What the world's sounds did (tests: the counts are kept without an audio device too).
    struct Stats {
        int played = 0, tooFar = 0, tooSoon = 0, loopsStarted = 0;
        int muffled = 0;   // Q.6: started behind buildings (occlusion over a quarter)
    };
    const Stats& GetStats() const { return mStats; }

private:
    struct Clip {
        std::vector<float> samples;   // interleaved stereo at kSampleRate
        int sourceRate = 44100;       // the file's own rate (a loop's frequency is relative to it)
    };
    struct Voice {
        const Clip* clip;
        double position;              // in frames
        float gainLeft, gainRight;
        float step = 1.f;             // frames per output frame (pitch)
        int id = 0;                   // the handle (loops, and sounds started with a voiceId)
        bool loop = false;
        bool placed = false;          // in the world: the gains follow the listener
        float x = 0, y = 0, z = 0, minDistance = 1.f, volume = 1.f;
        float muffle = 0;             // Q.6: 0 .. 1, the share of the low-passed signal (behind buildings)
        float low[4] = {0, 0, 0, 0};  // the low-pass: two stages, left and right
    };
    void Place(Voice& voice) const;   // the gains of a voice in the world, from the listener
    bool Allowed(const Clip* clip, float x, float y, float z, SoundKind kind, bool cull);
    struct MusicStream;

    const Clip* LoadClip(const std::string& vfsPath);
    static void AudioCallback(void* userData, unsigned char* stream, int length);
    void Mix(float* out, int frames);   // runs on the audio thread
    void MixMusic(MusicStream& m, float* out, int frames);
    void MixRain(float* out, int frames);   // milestone G.10, audio thread
    struct RainSound {
        uint32_t noise = 0x2545f491u;
        float level = 0;                       // follows mRainTarget
        float hissL = 0, hissR = 0, lowL = 0, lowR = 0, rushL = 0, rushR = 0;
        struct Drop {
            float amplitude = 0, decay = 0, pan = 0, tone = 0, phase = 0, colour = 0;
        };
        Drop drops[24];
    };
    RainSound mRain;
    float mRainTarget = 0;

    unsigned int mDevice = 0;
    std::unique_ptr<MusicStream> mMusic;
    std::string mMusicPath;
    std::unique_ptr<MusicStream> mFadingMusic;   // the old stream of a cross-fade, fading out
    std::unique_ptr<MusicStream> mKeptMusic;   // put aside by PlayMusic(..., true); only the main thread touches it
    std::string mKeptMusicPath;
    float mMusicVolume = 0.7f;
    float mSoundVolume = 1.f;
    Occlusion mOcclusion;
    const void* mOcclusionOwner = nullptr;
    std::vector<Voice> mVoices;
    std::unordered_map<std::string, std::unique_ptr<Clip>> mClips;   // null entry = known missing
    float mListenerX = 0, mListenerY = 0, mListenerZ = 0, mRightX = 1, mRightZ = 0;
    std::unordered_map<const Clip*, unsigned> mLastStart;   // SDL ticks
    int mNextLoopId = 1;
    Stats mStats;
};

/// The engine-wide audio instance.
Audio& GetAudio();

}  // namespace reborn
