#include "audio.hpp"

#include <SDL3/SDL.h>

#include <algorithm>
#include <cmath>
#include <cstring>

namespace {

uint16_t ru16(const uint8_t* p) { return (uint16_t)(p[0] | (p[1] << 8)); }
uint32_t ru32(const uint8_t* p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }

const double kVagF[5][2] = {
    {0.0, 0.0},
    {60.0 / 64.0, 0.0},
    {115.0 / 64.0, -52.0 / 64.0},
    {98.0 / 64.0, -55.0 / 64.0},
    {122.0 / 64.0, -60.0 / 64.0},
};

Sample decodeWav(const uint8_t* data, size_t size) {
    Sample s;
    if (size < 12 || std::memcmp(data, "RIFF", 4) != 0) return s;
    size_t pos = 12;
    int format = 1, channels = 1, rate = 44100, bits = 16;
    const uint8_t* pcm = nullptr;
    size_t pcmBytes = 0;
    while (pos + 8 <= size) {
        uint32_t len = ru32(data + pos + 4);
        const uint8_t* body = data + pos + 8;
        if (pos + 8 + len > size) break;
        if (std::memcmp(data + pos, "fmt ", 4) == 0 && len >= 16) {
            format = ru16(body);
            channels = ru16(body + 2);
            rate = (int)ru32(body + 4);
            bits = ru16(body + 14);
        } else if (std::memcmp(data + pos, "data", 4) == 0) {
            pcm = body;
            pcmBytes = len;
        }
        pos += 8 + len + (len & 1);
    }
    if (!pcm || channels <= 0) return s;
    s.rate = rate > 0 ? rate : 44100;
    if (format == 1 && bits == 16) {
        size_t frames = pcmBytes / (size_t)(channels * 2);
        s.mono.resize(frames);
        for (size_t i = 0; i < frames; ++i) {
            int sum = 0;
            for (int c = 0; c < channels; ++c) {
                int16_t v = (int16_t)ru16(pcm + (i * channels + c) * 2);
                sum += v;
            }
            s.mono[i] = (float)(sum / channels) / 32768.f;
        }
    } else if (format == 1 && bits == 8) {
        size_t frames = pcmBytes / (size_t)channels;
        s.mono.resize(frames);
        for (size_t i = 0; i < frames; ++i) {
            int sum = 0;
            for (int c = 0; c < channels; ++c) sum += pcm[i * channels + c];
            s.mono[i] = ((sum / channels) - 128) / 128.f;
        }
    } else if (format == 3 && bits == 32) {
        size_t frames = pcmBytes / (size_t)(channels * 4);
        s.mono.resize(frames);
        for (size_t i = 0; i < frames; ++i) {
            float sum = 0;
            for (int c = 0; c < channels; ++c) {
                float v;
                std::memcpy(&v, pcm + (i * channels + c) * 4, 4);
                sum += v;
            }
            s.mono[i] = sum / channels;
        }
    }
    return s;
}

Sample decodeVag(const uint8_t* data, size_t size) {
    Sample s;
    s.rate = 44100;
    size_t pos = 0;
    if (size >= 48 && std::memcmp(data, "VAGp", 4) == 0) {
        uint32_t rate = (uint32_t)data[16] << 24 | (uint32_t)data[17] << 16 | (uint32_t)data[18] << 8 | data[19];
        if (rate > 1000 && rate < 200000) s.rate = (int)rate;
        pos = 48;
    } else if (size >= 16 && std::memcmp(data, "VAGp", 4) != 0 && data[0] == 0) {
        pos = 16;
    }
    double h1 = 0, h2 = 0;
    while (pos + 16 <= size) {
        int shift = data[pos] & 0x0f;
        int pred = (data[pos] >> 4) & 0x0f;
        int flags = data[pos + 1];
        if (pred > 4) pred = 0;
        if (shift > 12) shift = 9;
        for (int i = 0; i < 14; ++i) {
            int byte = data[pos + 2 + i];
            for (int n = 0; n < 2; ++n) {
                int nib = n == 0 ? (byte & 0x0f) : (byte >> 4);
                if (nib & 8) nib -= 16;
                double sample = (double)((nib * 4096) >> shift);
                sample += h1 * kVagF[pred][0] + h2 * kVagF[pred][1];
                h2 = h1;
                h1 = sample;
                s.mono.push_back((float)(sample / 32768.0));
            }
        }
        pos += 16;
        if (flags & 1) break;
    }
    return s;
}

} // namespace

void SDLCALL audioStreamCallback(void* userdata, SDL_AudioStream* stream, int additional, int) {
    static_cast<AudioMixer*>(userdata)->callback(stream, additional);
}

bool AudioMixer::open() {
    SDL_AudioSpec spec{};
    spec.freq = outRate_;
    spec.format = SDL_AUDIO_F32;
    spec.channels = 2;
    stream_ = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, audioStreamCallback, this);
    if (!stream_) return false;
    SDL_ResumeAudioStreamDevice(static_cast<SDL_AudioStream*>(stream_));
    return true;
}

void AudioMixer::close() {
    if (stream_) SDL_DestroyAudioStream(static_cast<SDL_AudioStream*>(stream_));
    stream_ = nullptr;
}

Sample AudioMixer::decode(const uint8_t* data, size_t size) const {
    if (size >= 4 && std::memcmp(data, "RIFF", 4) == 0) return decodeWav(data, size);
    if (size >= 4 && std::memcmp(data, "VAGp", 4) == 0) return decodeVag(data, size);
    if (size >= 64) return decodeVag(data, size);
    return {};
}

int AudioMixer::play(const Sample& sample, double note, float volume, float pan, double gateMs) {
    if (sample.mono.empty()) return 0;
    Voice v;
    v.id = nextId_++;
    v.mono = sample.mono;
    v.rate = sample.rate;
    v.volume = volume;
    v.pan = pan;
    double semis = note - 60.0;
    v.speed = std::pow(2.0, semis / 12.0) * ((double)sample.rate / (double)outRate_);
    if (std::isfinite(gateMs) && gateMs > 0)
        v.gateFrames = (int64_t)std::ceil(gateMs * outRate_ / 1000.0);
    std::lock_guard<std::mutex> lock(mu_);
    voices_.push_back(std::move(v));
    return voices_.back().id;
}

void AudioMixer::setVolume(int id, float volume) {
    std::lock_guard<std::mutex> lock(mu_);
    for (auto& v : voices_)
        if (v.id == id) v.volume = volume;
}
void AudioMixer::setPan(int id, float pan) {
    std::lock_guard<std::mutex> lock(mu_);
    for (auto& v : voices_)
        if (v.id == id) v.pan = pan;
}
void AudioMixer::setPitch(int id, double note) {
    std::lock_guard<std::mutex> lock(mu_);
    for (auto& v : voices_)
        if (v.id == id) v.speed = std::pow(2.0, (note - 60.0) / 12.0) * ((double)v.rate / (double)outRate_);
}
void AudioMixer::setPosition(int id, double milliseconds) {
    if (!std::isfinite(milliseconds)) return;
    std::lock_guard<std::mutex> lock(mu_);
    for (auto& v : voices_)
        if (v.id == id && v.alive)
            v.pos = std::clamp(milliseconds * v.rate / 1000.0, 0.0, (double)v.mono.size());
}
void AudioMixer::setPaused(int id, bool paused) {
    std::lock_guard<std::mutex> lock(mu_);
    for (auto& v : voices_)
        if (v.id == id) v.paused = paused;
}
void AudioMixer::setLoop(int id, bool loop) {
    setLoopCount(id, loop ? -1 : 0);
}
void AudioMixer::setLoopCount(int id, int repeats) {
    std::lock_guard<std::mutex> lock(mu_);
    for (auto& v : voices_)
        if (v.id == id) {
            v.repeats = std::max(-1, repeats);
            v.loop = v.repeats != 0;
        }
}
bool AudioMixer::alive(int id) {
    std::lock_guard<std::mutex> lock(mu_);
    for (auto& v : voices_)
        if (v.id == id && v.alive) return true;
    return false;
}

std::vector<int> AudioMixer::activeVoices() const {
    std::lock_guard<std::mutex> lock(mu_);
    std::vector<int> ids;
    for (const auto& voice : voices_)
        if (voice.alive) ids.push_back(voice.id);
    return ids;
}

bool AudioMixer::isPaused(int id) const {
    std::lock_guard<std::mutex> lock(mu_);
    for (const auto& voice : voices_)
        if (voice.id == id && voice.alive) return voice.paused;
    return false;
}

void AudioMixer::stop(int id) {
    std::lock_guard<std::mutex> lock(mu_);
    for (auto& v : voices_)
        if (v.id == id) v.alive = false;
}
void AudioMixer::stopAll() {
    std::lock_guard<std::mutex> lock(mu_);
    for (auto& v : voices_) v.alive = false;
}
void AudioMixer::setMaster(float volume) {
    std::lock_guard<std::mutex> lock(mu_);
    master_ = volume;
}

float AudioMixer::master() const {
    std::lock_guard<std::mutex> lock(mu_);
    return master_;
}

void AudioMixer::callback(void* stream, int additionalAmount) {
    const int frames = additionalAmount / (int)(sizeof(float) * 2);
    if (frames <= 0) return;
    std::vector<float> buf((size_t)frames * 2, 0.f);
    mix(buf.data(), frames);
    SDL_PutAudioStreamData(static_cast<SDL_AudioStream*>(stream), buf.data(), (int)(buf.size() * sizeof(float)));
}

void AudioMixer::mix(float* buf, int frames) {
    if (!buf || frames <= 0) return;
    std::fill(buf, buf + (size_t)frames * 2, 0.f);
    {
        std::lock_guard<std::mutex> lock(mu_);
        for (auto& v : voices_) {
            if (!v.alive || v.paused || v.mono.empty()) continue;
            float left = master_ * v.volume * std::min(1.f, 1.f - v.pan);
            float right = master_ * v.volume * std::min(1.f, 1.f + v.pan);
            for (int i = 0; i < frames; ++i) {
                while (v.pos >= (double)v.mono.size()) {
                    if (v.loop) {
                        v.pos -= v.mono.size();
                        if (v.repeats > 0) v.loop = --v.repeats != 0;
                    }
                    else {
                        v.alive = false;
                        break;
                    }
                }
                if (!v.alive) break;
                size_t i0 = (size_t)v.pos;
                size_t i1 = i0 + 1;
                if (i1 >= v.mono.size()) i1 = v.loop ? 0 : i0;
                float frac = (float)(v.pos - (double)i0);
                float s = v.mono[i0] * (1.f - frac) + v.mono[i1] * frac;
                buf[(size_t)i * 2] += s * left;
                buf[(size_t)i * 2 + 1] += s * right;
                v.pos += v.speed;
                if (v.gateFrames > 0 && --v.gateFrames == 0) {
                    v.alive = false;
                    break;
                }
            }
        }
        std::vector<Voice> keep;
        for (auto& v : voices_)
            if (v.alive) keep.push_back(std::move(v));
        voices_.swap(keep);
    }
}
