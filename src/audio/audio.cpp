// audio/audio.cpp - see audio.h
#include "audio/audio.h"

#include "core/log.h"
#include "core/strings.h"
#include "core/vfs.h"

#include <SDL.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>

#define STB_VORBIS_HEADER_ONLY
#define STB_VORBIS_NO_STDIO
#include "stb_vorbis.c"

namespace reborn {

namespace {
constexpr int kSampleRate = 44100;
constexpr int kMaxVoices = 48;
constexpr float kMusicFadeInSeconds = 1.5f;
constexpr int kMusicChunkFrames = 4096;
}  // namespace

Audio& GetAudio() {
    static Audio audio;
    return audio;
}

/// A music file being decoded while it plays, resampled to kSampleRate by stepping through `buffer`.
struct Audio::MusicStream {
    std::vector<uint8_t> file;        // the whole OGG file (stb_vorbis reads from memory)
    stb_vorbis* decoder = nullptr;
    int channels = 2;
    unsigned sampleRate = kSampleRate;
    float fade = 0.f;                 // 0..1, rises during the fade-in
    std::vector<float> buffer;        // decoded chunk, interleaved
    double readPosition = 0;          // position in `buffer`, in frames

    ~MusicStream() {
        if (decoder) stb_vorbis_close(decoder);
    }
};

Audio::Audio() = default;
Audio::~Audio() { Shutdown(); }

bool Audio::Init() {
    if (SDL_InitSubSystem(SDL_INIT_AUDIO) != 0) {
        LogWarn("audio unavailable: %s", SDL_GetError());
        return false;
    }
    SDL_AudioSpec want{}, have{};
    want.freq = kSampleRate;
    want.format = AUDIO_F32SYS;
    want.channels = 2;
    want.samples = 1024;
    want.callback = &Audio::AudioCallback;
    want.userdata = this;
    mDevice = SDL_OpenAudioDevice(nullptr, 0, &want, &have, 0);
    if (!mDevice) {
        LogWarn("audio device: %s", SDL_GetError());
        return false;
    }
    SDL_PauseAudioDevice(mDevice, 0);
    LogInfo("Audio: %d Hz", have.freq);
    return true;
}

void Audio::Shutdown() {
    if (mDevice) SDL_CloseAudioDevice(mDevice);
    mDevice = 0;
    mMusic.reset();
    mVoices.clear();
}

void Audio::SetMusicVolume(float volume) {
    if (mDevice) SDL_LockAudioDevice(mDevice);
    mMusicVolume = std::clamp(volume, 0.f, 1.f);
    if (mDevice) SDL_UnlockAudioDevice(mDevice);
}

void Audio::PlayMusic(const std::string& path) {
    if (!mDevice) return;
    const std::string normalized = Vfs::Normalize(path);
    if (normalized == mMusicPath && mMusic) return;

    std::unique_ptr<MusicStream> stream;
    if (!normalized.empty()) {
        stream = std::make_unique<MusicStream>();
        int error = 0;
        if (!GetVfs().Read(normalized, stream->file)) {
            LogWarn("music not found: %s", normalized.c_str());
            stream.reset();
        } else if (!(stream->decoder = stb_vorbis_open_memory(stream->file.data(), (int)stream->file.size(),
                                                               &error, nullptr))) {
            LogWarn("music decode failed: %s", normalized.c_str());
            stream.reset();
        } else {
            const stb_vorbis_info info = stb_vorbis_get_info(stream->decoder);
            stream->channels = info.channels;
            stream->sampleRate = info.sample_rate;
        }
    }
    SDL_LockAudioDevice(mDevice);
    mMusic = std::move(stream);   // the old stream is destroyed while locked: never mid-decode
    mMusicPath = normalized;
    SDL_UnlockAudioDevice(mDevice);
}

const Audio::Clip* Audio::LoadClip(const std::string& path) {
    const std::string key = Vfs::Normalize(path);
    auto it = mClips.find(key);
    if (it != mClips.end()) return it->second.get();

    std::vector<uint8_t> raw;
    auto clip = std::make_unique<Clip>();
    if (GetVfs().Read(key, raw)) {
        if (EndsWith(key, ".ogg")) {
            int channels = 0, rate = 0;
            short* decoded = nullptr;
            const int frames = stb_vorbis_decode_memory(raw.data(), (int)raw.size(), &channels, &rate, &decoded);
            if (frames > 0 && decoded) {
                // nearest-sample resampling is fine for short effects
                const double step = (double)rate / kSampleRate;
                const size_t outFrames = (size_t)(frames / step);
                clip->samples.resize(outFrames * 2);
                for (size_t i = 0; i < outFrames; ++i) {
                    const size_t src = std::min((size_t)(i * step), (size_t)frames - 1);
                    clip->samples[i * 2] = decoded[src * channels] / 32768.f;
                    clip->samples[i * 2 + 1] = decoded[src * channels + (channels > 1 ? 1 : 0)] / 32768.f;
                }
            }
            std::free(decoded);
        } else {   // WAV, converted by SDL
            SDL_AudioSpec spec;
            Uint8* wav = nullptr;
            Uint32 wavLength = 0;
            SDL_RWops* rw = SDL_RWFromConstMem(raw.data(), (int)raw.size());
            if (SDL_LoadWAV_RW(rw, 1, &spec, &wav, &wavLength)) {
                SDL_AudioCVT cvt;
                if (SDL_BuildAudioCVT(&cvt, spec.format, spec.channels, spec.freq, AUDIO_F32SYS, 2, kSampleRate) >= 0) {
                    cvt.len = (int)wavLength;
                    std::vector<Uint8> work((size_t)wavLength * std::max(1, cvt.len_mult));
                    std::memcpy(work.data(), wav, wavLength);
                    cvt.buf = work.data();
                    if (cvt.needed) SDL_ConvertAudio(&cvt);
                    const size_t bytes = cvt.needed ? (size_t)cvt.len_cvt : wavLength;
                    clip->samples.resize(bytes / sizeof(float));
                    std::memcpy(clip->samples.data(), work.data(), clip->samples.size() * sizeof(float));
                }
                SDL_FreeWAV(wav);
            }
        }
    }
    if (clip->samples.empty()) {
        LogWarn("sound not loaded: %s", key.c_str());
        clip.reset();
    }
    return mClips.emplace(key, std::move(clip)).first->second.get();
}

void Audio::SetSoundVolume(float volume) {
    mSoundVolume = std::clamp(volume, 0.f, 1.f);
}

void Audio::PlaySound(const std::string& path, float volume, float pan) {
    if (!mDevice) return;
    volume *= mSoundVolume;
    const Clip* clip = LoadClip(path);
    if (!clip) return;
    pan = std::clamp(pan, -1.f, 1.f);
    // constant-power panning
    const Voice voice{clip, 0, volume * std::sqrt(0.5f * (1 - pan)), volume * std::sqrt(0.5f * (1 + pan))};
    SDL_LockAudioDevice(mDevice);
    if ((int)mVoices.size() < kMaxVoices) mVoices.push_back(voice);
    SDL_UnlockAudioDevice(mDevice);
}

// ---------------------------------------------------------------------------------- audio thread

void Audio::AudioCallback(void* userData, unsigned char* stream, int length) {
    static_cast<Audio*>(userData)->Mix(reinterpret_cast<float*>(stream), length / (int)(sizeof(float) * 2));
}

void Audio::MixMusic(float* out, int frames) {
    MusicStream& m = *mMusic;
    const double step = (double)m.sampleRate / kSampleRate;
    const int ch = m.channels;
    for (int i = 0; i < frames; ++i) {
        size_t frame = (size_t)m.readPosition;
        if (frame >= m.buffer.size() / ch) {   // decode the next chunk, restart at the end
            m.buffer.assign((size_t)kMusicChunkFrames * ch, 0.f);
            int got = stb_vorbis_get_samples_float_interleaved(m.decoder, ch, m.buffer.data(), (int)m.buffer.size());
            if (got <= 0) {
                stb_vorbis_seek_start(m.decoder);
                got = stb_vorbis_get_samples_float_interleaved(m.decoder, ch, m.buffer.data(), (int)m.buffer.size());
            }
            m.buffer.resize((size_t)std::max(got, 1) * ch);
            m.readPosition -= (double)frame;
            frame = (size_t)m.readPosition;
        }
        const float left = m.buffer[frame * ch];
        const float right = m.buffer[frame * ch + (ch > 1 ? 1 : 0)];
        m.fade = std::min(1.f, m.fade + 1.f / (kSampleRate * kMusicFadeInSeconds));
        const float gain = mMusicVolume * m.fade;
        out[i * 2] += left * gain;
        out[i * 2 + 1] += right * gain;
        m.readPosition += step;
    }
}

void Audio::Mix(float* out, int frames) {
    std::fill(out, out + frames * 2, 0.f);
    if (mMusic && mMusic->decoder) MixMusic(out, frames);

    for (Voice& v : mVoices) {
        const size_t clipFrames = v.clip->samples.size() / 2;
        for (int i = 0; i < frames && v.position < clipFrames; ++i, ++v.position) {
            out[i * 2] += v.clip->samples[v.position * 2] * v.gainLeft;
            out[i * 2 + 1] += v.clip->samples[v.position * 2 + 1] * v.gainRight;
        }
    }
    mVoices.erase(std::remove_if(mVoices.begin(), mVoices.end(),
                                 [](const Voice& v) { return v.position >= v.clip->samples.size() / 2; }),
                  mVoices.end());
    for (int i = 0; i < frames * 2; ++i) out[i] = std::clamp(out[i], -1.f, 1.f);
}

}  // namespace reborn
