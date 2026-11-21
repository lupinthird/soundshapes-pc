#include "audio.hpp"

#include <SDL3/SDL.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>

namespace {

void recordMaximum(std::atomic<uint64_t>& target, uint64_t value) {
    uint64_t previous = target.load(std::memory_order_relaxed);
    while (previous < value &&
           !target.compare_exchange_weak(previous, value, std::memory_order_relaxed)) {}
}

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
    return play(std::make_shared<const Sample>(sample), note, volume, pan, gateMs);
}

void AudioMixer::send(const Command& command) {
    // Without a device, drain on the game thread. With a live device only
    // the callback consumes commands, so producer bursts cannot interrupt PCM.
    while (!commands_.push(command)) {
        if (!stream_ && !consuming_.exchange(true, std::memory_order_acquire)) {
            drainCommands();
            consuming_.store(false, std::memory_order_release);
        } else {
            SDL_Delay(0);
        }
        reclaim();
    }
}

void AudioMixer::reclaim() const {
    int id = 0;
    while (const_cast<SpscRing<int, kMaxVoices * 2>&>(retired_).pop(id)) tracked_.erase(id);
}

int AudioMixer::play(std::shared_ptr<const Sample> sample, double note, float volume, float pan, double gateMs) {
    if (!sample || sample->mono.empty()) return 0;
    reclaim();
    if (tracked_.size() >= kMaxVoices) return 0;
    Command c;
    c.op = Op::Play;
    c.id = nextId_++;
    c.sample = sample.get();
    c.value = std::pow(2.0, (note - 60.0) / 12.0) * ((double)sample->rate / (double)outRate_);
    c.volume = volume;
    c.pan = pan;
    if (std::isfinite(gateMs) && gateMs > 0)
        c.gateFrames = (int64_t)std::ceil(gateMs * outRate_ / 1000.0);
    tracked_[c.id] = Tracked{std::move(sample), true, false, volume};
    send(c);
    return c.id;
}

void AudioMixer::setVolume(int id, float volume) {
    reclaim();
    auto found = tracked_.find(id);
    if (found != tracked_.end() && found->second.alive) found->second.volume = volume;
    Command c; c.op = Op::Volume; c.id = id; c.volume = volume; send(c);
}
void AudioMixer::setPan(int id, float pan) {
    Command c; c.op = Op::Pan; c.id = id; c.pan = std::clamp(pan, -1.0f, 1.0f); send(c);
}
void AudioMixer::setPitch(int id, double note) {
    Command c; c.op = Op::Pitch; c.id = id; c.value = std::pow(2.0, (note - 60.0) / 12.0); send(c);
}
void AudioMixer::setPosition(int id, double milliseconds) {
    if (!std::isfinite(milliseconds)) return;
    Command c; c.op = Op::Position; c.id = id; c.value = milliseconds; send(c);
}
void AudioMixer::setPaused(int id, bool paused) {
    reclaim();
    auto found = tracked_.find(id);
    if (found != tracked_.end() && found->second.alive) found->second.paused = paused;
    Command c; c.op = Op::Paused; c.id = id; c.count = paused; send(c);
}
void AudioMixer::setLoop(int id, bool loop) {
    setLoopCount(id, loop ? -1 : 0);
}
void AudioMixer::setLoopCount(int id, int repeats) {
    Command c; c.op = Op::LoopCount; c.id = id; c.count = std::max(-1, repeats); send(c);
}
bool AudioMixer::alive(int id) {
    reclaim();
    auto found = tracked_.find(id);
    return found != tracked_.end() && found->second.alive;
}

int AudioMixer::voiceLength(int id) const {
    reclaim();
    const auto found = tracked_.find(id);
    if (found == tracked_.end() || !found->second.alive || found->second.sample->rate <= 0) return 0;
    const auto& sample = *found->second.sample;
    return (int)((uint64_t)sample.mono.size() * 1000 / (unsigned)sample.rate);
}

float AudioMixer::voiceVolume(int id) const {
    reclaim();
    const auto found = tracked_.find(id);
    return found == tracked_.end() || !found->second.alive || masterMirror_ <= 0 ? 0 : found->second.volume;
}

std::vector<int> AudioMixer::activeVoices() const {
    reclaim();
    std::vector<int> ids;
    for (const auto& [id, voice] : tracked_)
        if (voice.alive) ids.push_back(id);
    return ids;
}

bool AudioMixer::isPaused(int id) const {
    reclaim();
    auto found = tracked_.find(id);
    return found != tracked_.end() && found->second.alive && found->second.paused;
}

void AudioMixer::stop(int id) {
    auto found = tracked_.find(id);
    if (found != tracked_.end()) found->second.alive = false;
    Command c; c.op = Op::Stop; c.id = id; send(c);
}
void AudioMixer::stopAll() {
    for (auto& [id, voice] : tracked_) voice.alive = false;
    Command c; c.op = Op::StopAll; send(c);
}
void AudioMixer::setMaster(float volume) {
    masterMirror_ = volume;
    Command c; c.op = Op::Master; c.volume = volume; send(c);
}

float AudioMixer::master() const {
    return masterMirror_;
}

void AudioMixer::setProfiling(bool enabled) {
    profiling_.store(enabled, std::memory_order_relaxed);
}

AudioMixer::Profile AudioMixer::takeProfile() {
    return {
        callbacks_.exchange(0, std::memory_order_relaxed),
        callbackMaxNS_.exchange(0, std::memory_order_relaxed),
        mixMaxNS_.exchange(0, std::memory_order_relaxed),
        commandsMax_.exchange(0, std::memory_order_relaxed),
        budgetOverruns_.exchange(0, std::memory_order_relaxed),
        peakVoices_.exchange(0, std::memory_order_relaxed),
        skipped_.exchange(0, std::memory_order_relaxed)
    };
}

void AudioMixer::callback(void* stream, int additionalAmount) {
    int frames = additionalAmount / (int)(sizeof(float) * 2);
    const bool profiling = profiling_.load(std::memory_order_relaxed);
    const uint64_t start = profiling ? SDL_GetTicksNS() : 0;
    const uint64_t budget = frames > 0 ? (uint64_t)frames * 1000000000ULL / outRate_ : 0;
    std::array<float, 1024 * 2> buf;
    // A direct mix() call (selftests only) owns the voices; emit silence rather than wait.
    const bool owned = !consuming_.exchange(true, std::memory_order_acquire);
    if (!owned) skipped_.fetch_add(1, std::memory_order_relaxed);
    while (frames > 0) {
        const int chunk = std::min(frames, 1024);
        if (owned) mixLocked(buf.data(), chunk);
        else std::fill(buf.begin(), buf.begin() + chunk * 2, 0.f);
        SDL_PutAudioStreamData(static_cast<SDL_AudioStream*>(stream), buf.data(), chunk * (int)(sizeof(float) * 2));
        frames -= chunk;
    }
    if (owned) consuming_.store(false, std::memory_order_release);
    if (profiling && budget) {
        const uint64_t elapsed = SDL_GetTicksNS() - start;
        callbacks_.fetch_add(1, std::memory_order_relaxed);
        recordMaximum(callbackMaxNS_, elapsed);
        if (elapsed > budget) budgetOverruns_.fetch_add(1, std::memory_order_relaxed);
    }
}

void AudioMixer::mix(float* buf, int frames) {
    while (consuming_.exchange(true, std::memory_order_acquire)) SDL_Delay(0);
    mixLocked(buf, frames);
    consuming_.store(false, std::memory_order_release);
}

void AudioMixer::retire(Voice& voice) {
    voice.alive = false;
    // Capacity is twice the voice table, and the game thread never tracks more
    // than kMaxVoices ids, so this cannot fail.
    retired_.push(voice.id);
}

void AudioMixer::compact() {
    size_t kept = 0;
    for (size_t n = 0; n < voiceCount_; ++n)
        if (voices_[n].alive) {
            if (kept != n) voices_[kept] = voices_[n];
            ++kept;
        }
    voiceCount_ = kept;
}

uint64_t AudioMixer::drainCommands() {
    uint64_t applied = 0;
    Command command;
    while (commands_.pop(command)) {
        apply(command);
        ++applied;
    }
    return applied;
}

void AudioMixer::apply(const Command& c) {
    if (c.op == Op::Play) {
        if (voiceCount_ == kMaxVoices) compact();
        Voice& v = voices_[voiceCount_++];
        v = Voice{};
        v.id = c.id;
        v.sample = c.sample;
        v.rate = c.sample->rate;
        v.speed = c.value;
        v.volume = c.volume;
        v.pan = c.pan;
        v.gateFrames = c.gateFrames;
        return;
    }
    if (c.op == Op::Master) { master_ = c.volume; return; }
    if (c.op == Op::StopAll) {
        for (size_t i = 0; i < voiceCount_; ++i)
            if (voices_[i].alive) retire(voices_[i]);
        return;
    }
    for (size_t i = 0; i < voiceCount_; ++i) {
        Voice& v = voices_[i];
        if (v.id != c.id) continue;
        if (!v.alive) return;
        switch (c.op) {
        case Op::Volume: v.volume = c.volume; break;
        case Op::Pan: v.pan = c.pan; break;
        case Op::Pitch: v.speed = c.value * ((double)v.rate / (double)outRate_); break;
        case Op::Position:
            v.pos = std::clamp(c.value * v.rate / 1000.0, 0.0, (double)v.sample->mono.size());
            break;
        case Op::Paused: v.paused = c.count != 0; break;
        case Op::LoopCount: v.repeats = c.count; v.loop = v.repeats != 0; break;
        case Op::Stop: retire(v); break;
        default: break;
        }
        return;
    }
}

void AudioMixer::mixLocked(float* buf, int frames) {
    if (!buf || frames <= 0) return;
    std::fill(buf, buf + (size_t)frames * 2, 0.f);
    const bool profiling = profiling_.load(std::memory_order_relaxed);
    const uint64_t start = profiling ? SDL_GetTicksNS() : 0;
    const uint64_t applied = drainCommands();
    if (profiling) {
        recordMaximum(commandsMax_, applied);
        recordMaximum(peakVoices_, voiceCount_);
    }
    for (size_t n = 0; n < voiceCount_; ++n) {
        Voice& v = voices_[n];
        if (!v.alive || v.paused) continue;
        const auto& mono = v.sample->mono;
        float left = master_ * v.volume * std::min(1.f, 1.f - v.pan);
        float right = master_ * v.volume * std::min(1.f, 1.f + v.pan);
        for (int i = 0; i < frames; ++i) {
            while (v.pos >= (double)mono.size()) {
                if (v.loop) {
                    v.pos -= mono.size();
                    if (v.repeats > 0) v.loop = --v.repeats != 0;
                }
                else {
                    retire(v);
                    break;
                }
            }
            if (!v.alive) break;
            size_t i0 = (size_t)v.pos;
            size_t i1 = i0 + 1;
            if (i1 >= mono.size()) i1 = v.loop ? 0 : i0;
            float frac = (float)(v.pos - (double)i0);
            float s = mono[i0] * (1.f - frac) + mono[i1] * frac;
            buf[(size_t)i * 2] += s * left;
            buf[(size_t)i * 2 + 1] += s * right;
            v.pos += v.speed;
            if (v.gateFrames > 0 && --v.gateFrames == 0) {
                retire(v);
                break;
            }
        }
    }
    compact();
    if (profiling) recordMaximum(mixMaxNS_, SDL_GetTicksNS() - start);
}
