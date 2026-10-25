#include "audio/audio.h"
#include "core/log.h"
#include "core/vfs.h"
#include <SDL.h>
#include <algorithm>
#include <cmath>
#include <cstring>

extern "C"
{
    typedef struct stb_vorbis stb_vorbis;
    typedef struct
    {
        unsigned int sample_rate;
        int channels;
        unsigned int setup_memory_required, setup_temp_memory_required, temp_memory_required;
        int max_frame_size;
    } stb_vorbis_info;
    stb_vorbis *stb_vorbis_open_memory(const unsigned char *data, int len, int *error, const void *alloc);
    stb_vorbis_info stb_vorbis_get_info(stb_vorbis *f);
    int stb_vorbis_get_samples_float_interleaved(stb_vorbis *f, int channels, float *buffer, int num_floats);
    int stb_vorbis_seek_start(stb_vorbis *f);
    void stb_vorbis_close(stb_vorbis *f);
    int stb_vorbis_decode_memory(const unsigned char *mem, int len, int *channels, int *sample_rate, short **output);
}

namespace gl
{

    Audio &GetAudio()
    {
        static Audio a;
        return a;
    }

    static const int kRate = 44100;

    struct Audio::Music
    {
        std::vector<uint8_t> data;
        stb_vorbis *v = nullptr;
        int channels = 2;
        unsigned rate = kRate;
        float volume = 0.7f;
        float fade = 0.f; // fades in
        std::vector<float> buf;
        double srcPos = 0; // resampling position within buf (in frames)
        ~Music()
        {
            if (v)
                stb_vorbis_close(v);
        }
    };

    bool Audio::Init()
    {
        if (SDL_InitSubSystem(SDL_INIT_AUDIO) != 0)
        {
            LogError("audio unavailable: %s", SDL_GetError());
            return false;
        }
        SDL_AudioSpec want{}, have{};
        want.freq = kRate;
        want.format = AUDIO_F32SYS;
        want.channels = 2;
        want.samples = 1024;
        want.callback = &Audio::Callback;
        want.userdata = this;
        mDevice = SDL_OpenAudioDevice(nullptr, 0, &want, &have, 0);
        if (!mDevice)
        {
            LogError("audio device: %s", SDL_GetError());
            return false;
        }
        SDL_PauseAudioDevice(mDevice, 0);
        LogInfo("Audio: %d Hz", have.freq);
        return true;
    }

    void Audio::Shutdown()
    {
        if (mDevice)
            SDL_CloseAudioDevice(mDevice);
        mDevice = 0;
        mMusic.reset();
    }

    void Audio::PlayMusic(const std::string &path, float volume)
    {
        if (!mDevice)
            return;
        std::string p = Vfs::Normalize(path);
        if (p == mMusicPath && mMusic)
            return;
        auto m = std::make_unique<Music>();
        if (!p.empty())
        {
            if (!GetVfs().Read(p, m->data))
            {
                LogWarn("music not found: %s", p.c_str());
                m.reset();
            }
            else
            {
                int err = 0;
                m->v = stb_vorbis_open_memory(m->data.data(), (int)m->data.size(), &err, nullptr);
                if (!m->v)
                {
                    LogWarn("music decode failed: %s", p.c_str());
                    m.reset();
                }
                else
                {
                    auto info = stb_vorbis_get_info(m->v);
                    m->channels = info.channels;
                    m->rate = info.sample_rate;
                    m->volume = volume;
                }
            }
        }
        else
            m.reset();
        SDL_LockAudioDevice(mDevice);
        mMusic = std::move(m);
        mMusicPath = p;
        SDL_UnlockAudioDevice(mDevice);
    }

    const SoundClip *Audio::Load(const std::string &path)
    {
        std::string p = Vfs::Normalize(path);
        auto it = mClips.find(p);
        if (it != mClips.end())
            return it->second.get();
        std::vector<uint8_t> raw;
        std::unique_ptr<SoundClip> clip;
        if (GetVfs().Read(p, raw))
        {
            clip = std::make_unique<SoundClip>();
            if (p.size() > 4 && p.compare(p.size() - 4, 4, ".ogg") == 0)
            {
                int ch = 0, rate = 0;
                short *out = nullptr;
                int n = stb_vorbis_decode_memory(raw.data(), (int)raw.size(), &ch, &rate, &out);
                if (n > 0 && out)
                {
                    double step = (double)rate / kRate;
                    size_t frames = (size_t)(n / step);
                    clip->samples.resize(frames * 2);
                    for (size_t i = 0; i < frames; ++i)
                    {
                        size_t s = std::min((size_t)(i * step), (size_t)n - 1);
                        float l = out[s * ch] / 32768.f, r = out[s * ch + (ch > 1 ? 1 : 0)] / 32768.f;
                        clip->samples[i * 2] = l;
                        clip->samples[i * 2 + 1] = r;
                    }
                }
                free(out);
            }
            else
            {
                SDL_AudioSpec spec;
                Uint8 *buf = nullptr;
                Uint32 len = 0;
                SDL_RWops *rw = SDL_RWFromConstMem(raw.data(), (int)raw.size());
                if (SDL_LoadWAV_RW(rw, 1, &spec, &buf, &len))
                {
                    SDL_AudioCVT cvt;
                    if (SDL_BuildAudioCVT(&cvt, spec.format, spec.channels, spec.freq, AUDIO_F32SYS, 2, kRate) >= 0)
                    {
                        cvt.len = (int)len;
                        std::vector<Uint8> work((size_t)len * (cvt.len_mult > 0 ? cvt.len_mult : 1));
                        memcpy(work.data(), buf, len);
                        cvt.buf = work.data();
                        if (cvt.needed)
                            SDL_ConvertAudio(&cvt);
                        size_t outBytes = cvt.needed ? (size_t)cvt.len_cvt : len;
                        clip->samples.resize(outBytes / sizeof(float));
                        memcpy(clip->samples.data(), work.data(), clip->samples.size() * sizeof(float));
                    }
                    SDL_FreeWAV(buf);
                }
            }
            if (clip->samples.empty())
                clip.reset();
        }
        if (!clip)
            LogWarn("sound not loaded: %s", p.c_str());
        const SoundClip *r = clip.get();
        mClips[p] = std::move(clip);
        return r;
    }

    void Audio::PlaySound(const std::string &path, float volume, float pan)
    {
        if (!mDevice)
            return;
        const SoundClip *c = Load(path);
        if (!c)
            return;
        pan = std::clamp(pan, -1.f, 1.f);
        Voice v{c, 0, volume * std::sqrt(0.5f * (1 - pan)), volume * std::sqrt(0.5f * (1 + pan))};
        SDL_LockAudioDevice(mDevice);
        if (mVoices.size() < 48)
            mVoices.push_back(v);
        SDL_UnlockAudioDevice(mDevice);
    }

    void Audio::Callback(void *ud, unsigned char *stream, int len)
    {
        ((Audio *)ud)->Mix((float *)stream, len / (int)(sizeof(float) * 2));
    }

    void Audio::Mix(float *out, int frames)
    {
        std::fill(out, out + frames * 2, 0.f);
        if (mMusic && mMusic->v)
        {
            Music &m = *mMusic;
            double step = (double)m.rate / kRate;
            for (int i = 0; i < frames; ++i)
            {
                size_t f = (size_t)m.srcPos;
                if (f >= m.buf.size() / m.channels)
                {
                    // refill
                    m.buf.assign(4096 * m.channels, 0.f);
                    int got = stb_vorbis_get_samples_float_interleaved(m.v, m.channels, m.buf.data(), (int)m.buf.size());
                    if (got <= 0)
                    {
                        stb_vorbis_seek_start(m.v);
                        got = stb_vorbis_get_samples_float_interleaved(m.v, m.channels, m.buf.data(), (int)m.buf.size());
                    }
                    m.buf.resize((size_t)std::max(got, 1) * m.channels);
                    m.srcPos -= f;
                    f = (size_t)m.srcPos;
                }
                float l = m.buf[f * m.channels], r = m.buf[f * m.channels + (m.channels > 1 ? 1 : 0)];
                m.fade = std::min(1.f, m.fade + 1.f / (kRate * 1.5f));
                float g = m.volume * m.fade;
                out[i * 2] += l * g;
                out[i * 2 + 1] += r * g;
                m.srcPos += step;
            }
        }
        for (auto &v : mVoices)
        {
            size_t n = v.clip->samples.size() / 2;
            for (int i = 0; i < frames && v.pos < n; ++i, ++v.pos)
            {
                out[i * 2] += v.clip->samples[v.pos * 2] * v.gainL;
                out[i * 2 + 1] += v.clip->samples[v.pos * 2 + 1] * v.gainR;
            }
        }
        mVoices.erase(std::remove_if(mVoices.begin(), mVoices.end(), [](const Voice &v)
                                     { return v.pos >= v.clip->samples.size() / 2; }),
                      mVoices.end());
        for (int i = 0; i < frames * 2; ++i)
            out[i] = std::clamp(out[i] * mMaster, -1.f, 1.f);
    }

} // namespace gl
