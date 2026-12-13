// SPDX-License-Identifier: GPL-3.0-or-later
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
constexpr float kMusicFadeInSeconds = 1.5f;      // MusicChange::FadeIn
constexpr float kMusicCrossFadeSeconds = 4.f;    // MusicChange::CrossFade: 0x608670, the factor 0.25 at 0x66f290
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
    float fade = 0.f;                 // 0..1, the stream's share of the music volume
    float fadeStep = 0.f;             // added to `fade` per output frame (negative: fading out, then silent)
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
    mFadingMusic.reset();
    mKeptMusic.reset();
    mVoices.clear();
}

void Audio::SetMusicVolume(float volume) {
    if (mDevice) SDL_LockAudioDevice(mDevice);
    mMusicVolume = std::clamp(volume, 0.f, 1.f);
    if (mDevice) SDL_UnlockAudioDevice(mDevice);
}

void Audio::PlayMusic(const std::string& path, bool keepCurrent, MusicChange change) {
    if (!mDevice) return;
    const std::string normalized = Vfs::Normalize(path);
    if (normalized == mMusicPath && mMusic) return;

    std::unique_ptr<MusicStream> stream, kept, oldFading;
    std::string keptPath;
    if (keepCurrent && mMusic) {   // put the current stream aside (swapped under the lock below)
        keptPath = mMusicPath;
    } else if (!normalized.empty() && normalized == mKeptMusicPath && mKeptMusic) {   // back to the one put aside
        stream = std::move(mKeptMusic);
        mKeptMusicPath.clear();
    }
    if (!stream && !normalized.empty()) {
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
    // a cross-fade with nothing playing starts at full volume (0x608864: no stream in the slot, no fade)
    const bool crossFade = change == MusicChange::CrossFade && mMusic && mMusic->decoder && mMusic->fade > 0.f;
    if (stream) {
        if (change == MusicChange::Cut || (change == MusicChange::CrossFade && !crossFade)) {
            stream->fade = 1.f;
            stream->fadeStep = 0.f;
        } else {
            stream->fade = 0.f;
            stream->fadeStep =
                1.f / (kSampleRate * (crossFade ? kMusicCrossFadeSeconds : kMusicFadeInSeconds));
        }
    }
    if (!keptPath.empty()) kept = std::move(mMusic);
    oldFading = std::move(mFadingMusic);   // the original has two slots: a new stream closes the one fading out
    if (crossFade && !kept) {
        mFadingMusic = std::move(mMusic);
        mFadingMusic->fadeStep = -1.f / (kSampleRate * kMusicCrossFadeSeconds);
    }
    mMusic = std::move(stream);   // old streams are destroyed while locked: never mid-decode
    mMusicPath = normalized;
    oldFading.reset();
    SDL_UnlockAudioDevice(mDevice);
    if (!keptPath.empty()) {   // the audio thread no longer sees it
        mKeptMusic = std::move(kept);
        mKeptMusicPath = keptPath;
    } else if (!keepCurrent && normalized != mKeptMusicPath) {   // another track: what was put aside is not needed
        mKeptMusic.reset();
        mKeptMusicPath.clear();
    }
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
                clip->sourceRate = rate;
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
                clip->sourceRate = spec.freq;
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

void Audio::SetRain(float level) {
    level = std::clamp(level, 0.f, 1.f);
    if (level == mRainTarget) return;
    if (mDevice) SDL_LockAudioDevice(mDevice);
    mRainTarget = level;
    if (mDevice) SDL_UnlockAudioDevice(mDevice);
}

// Rain from noise (milestone G.10): white noise through a band (about 200 Hz - 5 kHz) is the hiss of many far drops;
// near drops are short decaying ticks of filtered noise with a faint tone, each placed left or right; heavy rain adds
// a low rush. Left and right use their own noise, so it sounds wide.
void Audio::MixRain(float* out, int frames) {
    RainSound& r = mRain;
    if (mRainTarget <= 0 && r.level < 1e-4f) {
        r.level = 0;
        return;
    }
    auto white = [&r]() {
        r.noise ^= r.noise << 13;
        r.noise ^= r.noise >> 17;
        r.noise ^= r.noise << 5;
        return (float)(int32_t)r.noise * (1.f / 2147483648.f);
    };
    const float volume = mSoundVolume;
    for (int i = 0; i < frames; ++i) {
        r.level += (mRainTarget - r.level) * 0.00005f;   // ~0.5 s
        const float level = r.level;
        const float nl = white(), nr = white();
        r.hissL += 0.45f * (nl - r.hissL);
        r.hissR += 0.45f * (nr - r.hissR);
        r.lowL += 0.03f * (r.hissL - r.lowL);
        r.lowR += 0.03f * (r.hissR - r.lowR);
        r.rushL += 0.004f * (nl - r.rushL);
        r.rushR += 0.004f * (nr - r.rushR);
        float left = (r.hissL - r.lowL) * 0.18f * level + r.rushL * 0.7f * level * level;
        float right = (r.hissR - r.lowR) * 0.18f * level + r.rushR * 0.7f * level * level;
        // a new near drop now and then (up to ~500 a second in a downpour)
        if ((r.noise & 0xffff) < (uint32_t)(level * 750.f)) {
            for (RainSound::Drop& d : r.drops)
                if (d.amplitude < 1e-3f) {
                    const float a = 0.5f + 0.5f * white(), b = 0.5f + 0.5f * white();
                    d.amplitude = (0.022f + 0.075f * a * a) * (0.4f + 0.6f * level);
                    d.decay = 0.9975f - 0.004f * b;         // 2 - 9 ms
                    d.pan = white();
                    d.tone = 0.18f + 0.25f * a;              // 1.3 - 3 kHz
                    d.phase = 0;
                    d.colour = 0;
                    break;
                }
        }
        for (RainSound::Drop& d : r.drops) {
            if (d.amplitude < 1e-3f) continue;
            d.colour += 0.3f * (white() - d.colour);
            d.phase += d.tone;
            const float tick = d.amplitude * (0.6f * d.colour + 0.4f * std::sin(d.phase));
            left += tick * (0.5f - 0.5f * d.pan);
            right += tick * (0.5f + 0.5f * d.pan);
            d.amplitude *= d.decay;
        }
        out[i * 2] += left * volume;
        out[i * 2 + 1] += right * volume;
    }
}

void Audio::SetSoundVolume(float volume) {
    mSoundVolume = std::clamp(volume, 0.f, 1.f);
}

void Audio::PlaySound(const std::string& path, float volume, float pan, int* voiceId) {
    if (voiceId) *voiceId = 0;
    if (!mDevice) return;
    volume *= mSoundVolume;
    const Clip* clip = LoadClip(path);
    if (!clip) return;
    pan = std::clamp(pan, -1.f, 1.f);
    // constant-power panning
    Voice voice{clip, 0, volume * std::sqrt(0.5f * (1 - pan)), volume * std::sqrt(0.5f * (1 + pan))};
    if (voiceId) *voiceId = voice.id = mNextLoopId++;
    ++mStats.played;
    SDL_LockAudioDevice(mDevice);
    if ((int)mVoices.size() < kMaxVoices) mVoices.push_back(voice);
    SDL_UnlockAudioDevice(mDevice);
}

// ------------------------------------------------------------------------------- sounds in the world

namespace {
// 0x50a450: the time before the same sample may start again, by kind (doubles at +0x48)
constexpr float kRepeatSeconds[] = {0.f, 0.1f, 0.f, 0.05f, 0.f, 1.f};
}  // namespace

void Audio::SetListener(float x, float y, float z, float yaw) {
    if (mDevice) SDL_LockAudioDevice(mDevice);
    mListenerX = x;
    mListenerY = y;
    mListenerZ = z;
    mRightX = std::cos(yaw);   // the screen's right on the ground (Camera::Pan)
    mRightZ = -std::sin(yaw);
    for (Voice& v : mVoices)
        if (v.placed) Place(v);
    if (mDevice) SDL_UnlockAudioDevice(mDevice);
}

void Audio::SetOcclusion(const void* owner, Occlusion occlusion) {
    if (mDevice) SDL_LockAudioDevice(mDevice);
    mOcclusion = std::move(occlusion);
    mOcclusionOwner = owner;
    if (mDevice) SDL_UnlockAudioDevice(mDevice);
}

void Audio::ClearOcclusion(const void* owner) {
    if (owner != mOcclusionOwner) return;
    SetOcclusion(nullptr, nullptr);
}

void Audio::Place(Voice& v) const {
    const float dx = v.x - mListenerX, dy = v.y - mListenerY, dz = v.z - mListenerZ;
    const float distance = std::sqrt(dx * dx + dy * dy + dz * dz);
    // FMOD 3's rolloff: full volume inside the minimum distance, then minimum / distance
    float gain = v.volume * mSoundVolume * std::min(1.f, v.minDistance / std::max(distance, 1e-3f));
    // Q.6: behind buildings a sound is half as loud and muffled
    const float hidden = mOcclusion ? std::clamp(mOcclusion(v.x, v.z, mListenerX, mListenerZ), 0.f, 1.f) : 0.f;
    gain *= 1.f - 0.5f * hidden;
    v.muffle = hidden;
    const float pan = distance > 1e-3f ? std::clamp((dx * mRightX + dz * mRightZ) / distance, -1.f, 1.f) : 0.f;
    v.gainLeft = gain * std::sqrt(0.5f * (1 - pan));
    v.gainRight = gain * std::sqrt(0.5f * (1 + pan));
}

bool Audio::Allowed(const Clip* clip, float x, float, float z, SoundKind kind, bool cull) {
    if (cull) {   // 0x50a740: measured on the ground plane from where the camera looks
        const float dx = x - mListenerX, dz = z - mListenerZ;
        if (dx * dx + dz * dz > kCullDistance * kCullDistance) {
            if (kind != SoundKind::Engine) ++mStats.tooFar;   // engines try every frame: not counted
            return false;
        }
    }
    const float repeat = kRepeatSeconds[(int)kind];
    const unsigned now = SDL_GetTicks();
    if (repeat > 0) {
        auto it = mLastStart.find(clip);
        if (it != mLastStart.end() && (float)(now - it->second) < repeat * 1000.f) {
            ++mStats.tooSoon;
            return false;
        }
    }
    mLastStart[clip] = now;
    return true;
}

bool Audio::PlaySoundAt(const std::string& path, float x, float y, float z, SoundKind kind, float minDistance, bool cull,
                        float volume, int* voiceId) {
    if (voiceId) *voiceId = 0;
    const Clip* clip = LoadClip(path);
    if (!clip || !Allowed(clip, x, y, z, kind, cull)) return false;
    ++mStats.played;
    if (mOcclusion && mOcclusion(x, z, mListenerX, mListenerZ) > 0.25f) ++mStats.muffled;
    if (!mDevice) return true;
    Voice voice{clip, 0, 0, 0};
    voice.placed = true;
    voice.x = x;
    voice.y = y;
    voice.z = z;
    voice.minDistance = minDistance;
    voice.volume = volume;
    if (voiceId) *voiceId = voice.id = mNextLoopId++;
    SDL_LockAudioDevice(mDevice);
    Place(voice);
    if ((int)mVoices.size() < kMaxVoices) mVoices.push_back(voice);
    SDL_UnlockAudioDevice(mDevice);
    return true;
}

int Audio::StartLoop(const std::string& path, float x, float y, float z, SoundKind kind, float minDistance, bool cull,
                     float volume) {
    const Clip* clip = LoadClip(path);
    if (!clip || !Allowed(clip, x, y, z, kind, cull)) return 0;
    ++mStats.loopsStarted;
    Voice voice{clip, 0, 0, 0};
    voice.id = mNextLoopId++;
    voice.loop = true;
    voice.placed = true;
    voice.x = x;
    voice.y = y;
    voice.z = z;
    voice.minDistance = minDistance;
    voice.volume = volume;
    // without a device the loop is still kept (tests count them); it is just never mixed
    if (mDevice) SDL_LockAudioDevice(mDevice);
    Place(voice);
    if ((int)mVoices.size() < kMaxVoices) mVoices.push_back(voice);
    else voice.id = 0;
    if (mDevice) SDL_UnlockAudioDevice(mDevice);
    return voice.id;
}

void Audio::MoveLoop(int id, float x, float y, float z, float frequency) {
    if (!id) return;
    if (mDevice) SDL_LockAudioDevice(mDevice);
    for (Voice& v : mVoices)
        if (v.id == id) {
            v.x = x;
            v.y = y;
            v.z = z;
            v.step = std::clamp(frequency / (float)std::max(1, v.clip->sourceRate), 0.05f, 4.f);
            Place(v);
            break;
        }
    if (mDevice) SDL_UnlockAudioDevice(mDevice);
}

void Audio::StopLoop(int id) { StopSound(id); }

void Audio::StopSound(int id) {
    if (!id) return;
    if (mDevice) SDL_LockAudioDevice(mDevice);
    mVoices.erase(std::remove_if(mVoices.begin(), mVoices.end(), [id](const Voice& v) { return v.id == id; }),
                  mVoices.end());
    if (mDevice) SDL_UnlockAudioDevice(mDevice);
}

void Audio::StopAllLoops() {
    if (mDevice) SDL_LockAudioDevice(mDevice);
    mVoices.erase(std::remove_if(mVoices.begin(), mVoices.end(), [](const Voice& v) { return v.loop; }), mVoices.end());
    if (mDevice) SDL_UnlockAudioDevice(mDevice);
}

int Audio::RunningLoops() const {
    int n = 0;
    for (const Voice& v : mVoices) n += v.loop ? 1 : 0;
    return n;
}

// ---------------------------------------------------------------------------------- audio thread

void Audio::AudioCallback(void* userData, unsigned char* stream, int length) {
    static_cast<Audio*>(userData)->Mix(reinterpret_cast<float*>(stream), length / (int)(sizeof(float) * 2));
}

void Audio::MixMusic(MusicStream& m, float* out, int frames) {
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
        m.fade = std::clamp(m.fade + m.fadeStep, 0.f, 1.f);
        if (m.fade <= 0.f && m.fadeStep < 0.f) return;   // faded out: silent until the next PlayMusic drops it
        const float gain = mMusicVolume * m.fade;
        out[i * 2] += left * gain;
        out[i * 2 + 1] += right * gain;
        m.readPosition += step;
    }
}

void Audio::Mix(float* out, int frames) {
    std::fill(out, out + frames * 2, 0.f);
    if (mMusic && mMusic->decoder) MixMusic(*mMusic, out, frames);
    if (mFadingMusic && mFadingMusic->decoder && mFadingMusic->fade > 0.f) MixMusic(*mFadingMusic, out, frames);
    MixRain(out, frames);

    for (Voice& v : mVoices) {
        const std::vector<float>& s = v.clip->samples;
        const size_t clipFrames = s.size() / 2;
        if (clipFrames == 0) continue;
        if (v.step == 1.f && !v.loop && v.muffle <= 0) {   // the common case: one sample per frame
            size_t p = (size_t)v.position;
            for (int i = 0; i < frames && p < clipFrames; ++i, ++p) {
                out[i * 2] += s[p * 2] * v.gainLeft;
                out[i * 2 + 1] += s[p * 2 + 1] * v.gainRight;
            }
            v.position = (double)p;
            continue;
        }
        // a low-pass near 800 Hz (two one-pole stages at 44.1 kHz) for a sound behind buildings
        constexpr float kLowPass = 0.107f;
        for (int i = 0; i < frames; ++i) {   // pitched, looping or muffled: linear interpolation
            if (v.position >= (double)clipFrames) {
                if (!v.loop) break;
                v.position -= (double)clipFrames;
            }
            const size_t a = (size_t)v.position, b = a + 1 < clipFrames ? a + 1 : (v.loop ? 0 : a);
            const float t = (float)(v.position - (double)a);
            float left = s[a * 2] + (s[b * 2] - s[a * 2]) * t;
            float right = s[a * 2 + 1] + (s[b * 2 + 1] - s[a * 2 + 1]) * t;
            if (v.muffle > 0) {
                v.low[0] += (left - v.low[0]) * kLowPass;
                v.low[1] += (v.low[0] - v.low[1]) * kLowPass;
                v.low[2] += (right - v.low[2]) * kLowPass;
                v.low[3] += (v.low[2] - v.low[3]) * kLowPass;
                left += (v.low[1] - left) * v.muffle;
                right += (v.low[3] - right) * v.muffle;
            }
            out[i * 2] += left * v.gainLeft;
            out[i * 2 + 1] += right * v.gainRight;
            v.position += v.step;
        }
    }
    mVoices.erase(std::remove_if(mVoices.begin(), mVoices.end(),
                                 [](const Voice& v) { return !v.loop && v.position >= v.clip->samples.size() / 2; }),
                  mVoices.end());
    for (int i = 0; i < frames * 2; ++i) out[i] = std::clamp(out[i], -1.f, 1.f);
}

}  // namespace reborn
