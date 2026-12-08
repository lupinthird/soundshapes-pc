#include "audio.hpp"

#include <SDL3/SDL.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <cstring>
#include <limits>
#include <numbers>
#include <thread>
#include <utility>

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

void slickerFFT(std::array<std::complex<double>, 2048>& values, bool inverse) {
    for (size_t i = 1, j = 0; i < values.size(); ++i) {
        size_t bit = values.size() / 2;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) std::swap(values[i], values[j]);
    }
    for (size_t width = 2; width <= values.size(); width *= 2) {
        const auto step = std::polar(1.0, (inverse ? 2 : -2) * std::numbers::pi / width);
        for (size_t begin = 0; begin < values.size(); begin += width) {
            std::complex<double> phase = 1;
            for (size_t i = 0; i < width / 2; ++i, phase *= step) {
                const auto a = values[begin + i];
                const auto b = values[begin + i + width / 2] * phase;
                values[begin + i] = a + b;
                values[begin + i + width / 2] = a - b;
            }
        }
    }
    if (inverse) for (auto& value : values) value /= values.size();
}

// Phase-vocoder fallback, not a bit-exact implementation of retail Dirac. The PS3 streams Dirac
// on an SPU after spawnSoundSlicker (Main.gm spawns a step early "to allow time for dirac to spin
// up"), so the render runs on a worker and publishes finalized frames progressively.
struct SlickerJob {
    std::vector<float> input;
    double stretch = 1;
    size_t hop = 1;
};

bool planSlicker(const Sample& source, double noteOffset, double timeFactor, uint32_t positionMs,
                 Sample& output, SlickerJob& job) {
    output = Sample{};
    output.rate = 48000;
    const double pitch = std::pow(2.0, noteOffset / 12.0);
    const double outputFrames = source.mono.size() * (48000.0 / source.rate) * timeFactor;
    const double inputFrames = source.mono.size() * (48000.0 / source.rate) / pitch;
    // Bound working memory; the PS3 uses a streaming SPU implementation.
    constexpr double maxFrames = 48000 * 120;
    if (source.rate <= 0 || source.mono.empty() || !std::isfinite(pitch) || pitch <= 0 ||
        !std::isfinite(timeFactor) || timeFactor <= 0 ||
        !std::isfinite(outputFrames) || outputFrames < 1 || outputFrames > maxFrames ||
        !std::isfinite(inputFrames) || inputFrames < 1 || inputFrames > maxFrames) return false;
    const uint64_t lengthMs = source.mono.size() * 1000ULL / source.rate;
    if (!lengthMs) return false;
    const size_t start = (size_t)((positionMs % lengthMs) * source.rate * 0.001f);
    job.input.assign((size_t)std::llround(inputFrames), 0.0f);
    const double speed = pitch * source.rate / 48000.0;
    for (size_t i = 0; i < job.input.size(); ++i) {
        const double position = std::fmod(start + i * speed, (double)source.mono.size());
        const size_t first = (size_t)position;
        const size_t second = (first + 1) % source.mono.size();
        job.input[i] = source.mono[first] + (source.mono[second] - source.mono[first]) * (position - first);
    }
    output.mono.resize((size_t)std::llround(outputFrames));
    job.stretch = (double)output.mono.size() / job.input.size();
    if (std::abs(job.stretch - 1) < 1e-12) {
        output.mono = std::move(job.input);
        job.input.clear();
        return true;
    }
    job.hop = (size_t)std::max(1.0, std::min(256.0, 256.0 / job.stretch));
    if ((output.mono.size() + 2048 / 2) / (job.hop * job.stretch) > 90000) {
        output.mono.clear();
        return false;
    }
    return true;
}

// Fills `out` (already sized) and advances `ready` as frames become final. Returns early when
// `abandoned` reports that nobody can play the result any more.
template <class Abandoned>
void renderSlicker(const SlickerJob& job, float* out, size_t outSize, std::atomic<size_t>* ready,
                   Abandoned abandoned) {
    constexpr size_t windowSize = 2048;
    const auto& input = job.input;
    const size_t hop = job.hop;
    const double synthesisHop = hop * job.stretch;
    std::array<double, windowSize> window{};
    std::array<double, windowSize / 2 + 1> previous{}, phase{};
    std::array<std::complex<double>, windowSize> spectrum{};
    std::vector<double> sum(outSize), weights(outSize);
    for (size_t i = 0; i < windowSize; ++i)
        window[i] = 0.5 - 0.5 * std::cos(2 * std::numbers::pi * i / windowSize);
    size_t finalized = 0;
    auto finalize = [&](size_t limit) {
        limit = std::min(limit, outSize);
        if (limit <= finalized) return;
        for (size_t i = finalized; i < limit; ++i)
            out[i] = weights[i] > 1e-8 ? (float)(sum[i] / weights[i]) : 0;
        finalized = limit;
        if (ready) ready->store(finalized, std::memory_order_release);
    };
    for (size_t frame = 0; frame * synthesisHop < outSize + windowSize / 2; ++frame) {
        if ((frame & 15) == 0 && abandoned()) return;
        for (size_t i = 0; i < windowSize; ++i) {
            const int64_t index = (int64_t)(frame * hop + i) - (int64_t)windowSize / 2;
            const int64_t length = (int64_t)input.size();
            const int64_t wrapped = (index % length + length) % length;
            spectrum[i] = input[(size_t)wrapped] * window[i];
        }
        slickerFFT(spectrum, false);
        for (size_t bin = 0; bin <= windowSize / 2; ++bin) {
            const double angle = std::arg(spectrum[bin]);
            const double omega = 2 * std::numbers::pi * bin / windowSize;
            if (frame == 0) phase[bin] = angle;
            else phase[bin] += (omega + std::remainder(angle - previous[bin] - omega * hop,
                                                       2 * std::numbers::pi) / hop) * synthesisHop;
            previous[bin] = angle;
            spectrum[bin] = std::polar(std::abs(spectrum[bin]), phase[bin]);
            if (bin > 0 && bin < windowSize / 2) spectrum[windowSize - bin] = std::conj(spectrum[bin]);
        }
        slickerFFT(spectrum, true);
        for (size_t i = 0; i < windowSize; ++i) {
            const double position = frame * synthesisHop + i - windowSize / 2.0;
            const int64_t index = (int64_t)std::floor(position);
            const double fraction = position - index;
            for (int j = 0; j < 2; ++j) {
                if (index + j < 0 || (uint64_t)(index + j) >= sum.size()) continue;
                const double weight = j ? fraction : 1 - fraction;
                sum[(size_t)(index + j)] += spectrum[i].real() * window[i] * weight;
                weights[(size_t)(index + j)] += window[i] * window[i] * weight;
            }
        }
        // Later frames only touch outputs at or beyond their (floored) start position.
        const double nextStart = (frame + 1) * synthesisHop - windowSize / 2.0;
        if (nextStart > 0) finalize((size_t)std::floor(nextStart));
    }
    finalize(outSize);
}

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
    Retirement retired;
    while (const_cast<SpscRing<Retirement, kMaxVoices * 2>&>(retired_).pop(retired)) {
        const auto found = tracked_.find(retired.id);
        if (found != tracked_.end() && found->second.generation == retired.generation) tracked_.erase(found);
    }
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
    const double pitch = std::pow(2.0, (note - 60.0) / 12.0);
    Tracked tracked;
    tracked.sample = std::move(sample);
    tracked.volume = tracked.outputVolume = volume;
    tracked.pitch = pitch;
    tracked_[c.id] = std::move(tracked);
    send(c);
    return c.id;
}

int AudioMixer::spawnSlicker(std::shared_ptr<const Sample> sample, double gateMs, double noteOffset,
                           double timeFactor, uint32_t positionMs) {
    reclaim();
    if (!sample || tracked_.size() >= kMaxVoices || slickerVoices() >= (int)kMaxSlickers ||
        !std::isfinite(gateMs) ||
        gateMs <= 0 || gateMs * 1000 > std::numeric_limits<int>::max()) return 0;
    auto rendered = std::make_shared<Sample>();
    auto job = std::make_shared<SlickerJob>();
    if (!planSlicker(*sample, noteOffset, timeFactor, positionMs, *rendered, *job) || rendered->mono.empty()) return 0;
    if (!job->input.empty()) {
        auto ready = std::make_shared<std::atomic<size_t>>(0);
        rendered->streamed = ready;
        std::weak_ptr<Sample> owner = rendered;
        float* out = rendered->mono.data();
        const size_t outSize = rendered->mono.size();
        // The worker keeps only a weak reference: once the voice is reclaimed it stops early.
        std::thread([job, ready, owner, out, outSize] {
            auto keep = owner.lock();
            if (!keep) return;
            renderSlicker(*job, out, outSize, ready.get(), [&] { return keep.use_count() <= 1; });
        }).detach();
    }
    std::shared_ptr<const Sample> prepared = std::move(rendered);
    const int id = nextId_++;
    Tracked voice;
    voice.sample = std::move(prepared);
    voice.slicker = voice.prepared = true;
    voice.volume = voice.outputVolume = 0;
    voice.virtualFrames = std::trunc((float)gateMs * 48000.0f);
    if (voice.virtualFrames <= 0) return 0;
    tracked_[id] = std::move(voice);
    return id;
}

int AudioMixer::slickerVoices() const {
    reclaim();
    int count = 0;
    for (const auto& [id, voice] : tracked_)
        if (voice.alive && voice.slicker) ++count;
    return count;
}

bool AudioMixer::slickerRendered(int id) const {
    reclaim();
    const auto found = tracked_.find(id);
    if (found == tracked_.end() || !found->second.alive || !found->second.slicker) return false;
    const Sample& sample = *found->second.sample;
    return !sample.streamed || sample.streamed->load(std::memory_order_acquire) >= sample.mono.size();
}

int AudioMixer::playSlicker(int id, double gateMs, float pan, float volume) {
    reclaim();
    auto found = tracked_.find(id);
    if (found == tracked_.end() || !found->second.alive || !found->second.slicker ||
        !std::isfinite(gateMs) || !std::isfinite(pan) || !std::isfinite(volume)) return 0;
    Tracked& voice = found->second;
    voice.prepared = voice.paused = false;
    voice.volume = voice.outputVolume = std::max(0.0f, volume);
    voice.pitch = 1;
    voice.bending = false;
    voice.fadeFactor = 1;
    voice.fadeDurationMs = -1;
    Command command;
    command.op = Op::Play;
    command.id = id;
    command.generation = ++voice.generation;
    command.sample = voice.sample.get();
    command.value = 1;
    command.volume = voice.volume;
    command.pan = std::clamp(pan, -1.0f, 1.0f);
    command.virtualFrames = voice.virtualFrames;
    if (gateMs > 0 && gateMs < (double)std::numeric_limits<int64_t>::max() / outRate_ * 1000)
        command.gateFrames = (int64_t)std::ceil(gateMs * outRate_ / 1000);
    send(command);
    return id;
}

void AudioMixer::setVolume(int id, float volume) {
    reclaim();
    auto found = tracked_.find(id);
    if (found != tracked_.end() && found->second.alive)
        found->second.volume = found->second.outputVolume = volume;
    Command c; c.op = Op::Volume; c.id = id; c.volume = volume; send(c);
}
void AudioMixer::setPan(int id, float pan) {
    Command c; c.op = Op::Pan; c.id = id; c.pan = std::clamp(pan, -1.0f, 1.0f); send(c);
}
void AudioMixer::setPitch(int id, double note) {
    const double pitch = std::pow(2.0, (note - 60.0) / 12.0);
    if (!std::isfinite(pitch)) return;
    reclaim();
    auto found = tracked_.find(id);
    if (found != tracked_.end() && found->second.alive) found->second.pitch = pitch;
    Command c; c.op = Op::Pitch; c.id = id; c.value = pitch; send(c);
}
void AudioMixer::setPitchBend(int id, double note, float durationMs) {
    const double target = std::pow(2.0, (note - 60.0) / 12.0);
    if (!std::isfinite(target) || !std::isfinite(durationMs)) return;
    reclaim();
    auto found = tracked_.find(id);
    if (found == tracked_.end() || !found->second.alive) return;
    Tracked& voice = found->second;
    voice.bendTarget = target;
    const double difference = target - voice.pitch;
    voice.bendSlope = durationMs == 0 ?
        (difference == 0 ? std::numeric_limits<double>::quiet_NaN() :
         std::copysign(std::numeric_limits<double>::infinity(), difference)) :
        difference / durationMs;
    voice.bending = true;
}
void AudioMixer::setSpeed(int id, double speed, float durationMs) {
    if (!std::isfinite(speed) || !std::isfinite(durationMs) || speed <= 0.01) return;
    reclaim();
    auto found = tracked_.find(id);
    if (found == tracked_.end() || !found->second.alive) return;
    Tracked& voice = found->second;
    if (durationMs == 0) {
        voice.pitch = speed;
        Command command; command.op = Op::Pitch; command.id = id; command.value = speed; send(command);
    } else {
        voice.bendTarget = speed;
        voice.bendSlope = (speed - voice.pitch) / durationMs;
        voice.bending = true;
    }
}
float AudioMixer::voiceSpeed(int id) const {
    reclaim();
    const auto found = tracked_.find(id);
    return found == tracked_.end() || !found->second.alive ? 0.0f : (float)found->second.pitch;
}
void AudioMixer::updatePitchBends(float dtMs) {
    if (!std::isfinite(dtMs) || dtMs <= 0) return;
    reclaim();
    for (auto it = tracked_.begin(); it != tracked_.end();) {
        if (it->second.prepared && (it->second.preparationMs -= dtMs) <= 0) it = tracked_.erase(it);
        else ++it;
    }
    std::array<Command, kMaxVoices> changes{};
    size_t count = 0;
    for (auto& [id, voice] : tracked_) {
        if (!voice.alive || !voice.bending || voice.bendSlope == 0) continue;
        const double step = voice.bendSlope * dtMs;
        const double remaining = voice.bendTarget - voice.pitch;
        voice.pitch = !(std::abs(step) < std::abs(remaining)) ? voice.bendTarget : voice.pitch + step;
        if (!std::isfinite(voice.pitch)) continue;
        Command& command = changes[count++];
        command.op = Op::Pitch;
        command.id = id;
        command.value = std::max(voice.pitch, 0.0);
    }
    for (size_t i = 0; i < count; ++i) send(changes[i]);
}
void AudioMixer::fadeOut(int id, float durationMs) {
    if (!std::isfinite(durationMs)) return;
    reclaim();
    auto found = tracked_.find(id);
    if (found == tracked_.end() || !found->second.alive) return;
    found->second.fadeFactor = 1;
    found->second.fadeDurationMs = durationMs;
}
void AudioMixer::updateFades(float dtMs) {
    if (!std::isfinite(dtMs) || dtMs <= 0) return;
    reclaim();
    std::array<Command, kMaxVoices> changes{};
    size_t count = 0;
    for (auto& [id, voice] : tracked_) {
        if (!voice.alive || voice.fadeDurationMs < 0) continue;
        Command& command = changes[count++];
        command.id = id;
        if (voice.fadeFactor <= 0) {
            voice.alive = false;
            command.op = Op::Stop;
        } else {
            voice.fadeFactor = voice.fadeDurationMs == 0 ? 0 :
                std::max(0.0f, voice.fadeFactor - dtMs / voice.fadeDurationMs);
            voice.outputVolume = voice.volume * voice.fadeFactor;
            command.op = Op::Volume;
            command.volume = voice.outputVolume;
        }
    }
    for (size_t i = 0; i < count; ++i) send(changes[i]);
}
void AudioMixer::setPosition(int id, double milliseconds) {
    if (!std::isfinite(milliseconds)) return;
    Command c; c.op = Op::Position; c.id = id; c.value = milliseconds; send(c);
}
void AudioMixer::setPaused(int id, bool paused) {
    reclaim();
    auto found = tracked_.find(id);
    if (found != tracked_.end() && found->second.alive && !found->second.prepared) found->second.paused = paused;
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
    if (found == tracked_.end() || !found->second.alive || found->second.prepared ||
        found->second.sample->rate <= 0) return 0;
    if (found->second.slicker) return (int)(found->second.virtualFrames * 1000 / 48000);
    const auto& sample = *found->second.sample;
    return (int)((uint64_t)sample.mono.size() * 1000 / (unsigned)sample.rate);
}

float AudioMixer::voiceVolume(int id) const {
    reclaim();
    const auto found = tracked_.find(id);
    return found == tracked_.end() || !found->second.alive || found->second.prepared ||
        masterMirror_ <= 0 ? 0 : found->second.outputVolume;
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
    if (found != tracked_.end() && found->second.prepared) {
        tracked_.erase(found);
        return;
    }
    if (found != tracked_.end()) found->second.alive = false;
    Command c; c.op = Op::Stop; c.id = id; send(c);
}
void AudioMixer::stopAll() {
    for (auto it = tracked_.begin(); it != tracked_.end();) {
        if (it->second.prepared) it = tracked_.erase(it);
        else ++it;
    }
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
    // A direct mix() call owns the voices; emit silence rather than wait.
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
    retired_.push({voice.id, voice.generation});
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
        Voice* target = nullptr;
        for (size_t i = 0; i < voiceCount_; ++i) {
            if (voices_[i].id == c.id) {
                target = &voices_[i];
                break;
            }
        }
        if (!target) {
            if (voiceCount_ == kMaxVoices) compact();
            if (voiceCount_ == kMaxVoices) return;
            target = &voices_[voiceCount_++];
        }
        Voice& v = *target;
        v = Voice{};
        v.id = c.id;
        v.generation = c.generation;
        v.sample = c.sample;
        v.rate = c.sample->rate;
        v.speed = c.value;
        v.volume = c.volume;
        v.pan = c.pan;
        v.gateFrames = c.gateFrames;
        v.virtualFrames = c.virtualFrames;
        v.loop = c.virtualFrames > 0;
        v.repeats = c.virtualFrames > 0 ? -1 : 0;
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
            v.timeline = std::clamp(c.value * v.rate / 1000.0, 0.0,
                                   v.virtualFrames > 0 ? v.virtualFrames : (double)v.sample->mono.size());
            v.pos = v.virtualFrames > 0 ? std::fmod(v.timeline, (double)v.sample->mono.size()) : v.timeline;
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
        const size_t ready = v.sample->streamed ? v.sample->streamed->load(std::memory_order_acquire) : mono.size();
        float left = master_ * v.volume * std::min(1.f, 1.f - v.pan);
        float right = master_ * v.volume * std::min(1.f, 1.f + v.pan);
        for (int i = 0; i < frames; ++i) {
            if (!std::isfinite(v.pos)) {
                retire(v);
                break;
            }
            if (v.virtualFrames > 0 && v.timeline >= v.virtualFrames) {
                const double wraps = std::floor(v.timeline / v.virtualFrames);
                if (!v.loop || (v.repeats > 0 && wraps > v.repeats)) {
                    retire(v);
                    break;
                }
                if (v.repeats > 0) {
                    v.repeats -= (int)wraps;
                    v.loop = v.repeats != 0;
                }
                v.timeline = std::fmod(v.timeline, v.virtualFrames);
            }
            if (v.pos >= (double)mono.size()) {
                if (!v.loop && v.virtualFrames == 0) {
                    retire(v);
                    break;
                }
                const double wraps = std::floor(v.pos / mono.size());
                if (v.repeats > 0 && v.virtualFrames == 0) {
                    if (wraps > v.repeats) {
                        retire(v);
                        break;
                    }
                    v.repeats -= (int)wraps;
                    v.loop = v.repeats != 0;
                }
                v.pos = std::fmod(v.pos, (double)mono.size());
            }
            if (!v.alive) break;
            size_t i0 = (size_t)v.pos;
            size_t i1 = i0 + 1;
            if (i1 >= mono.size()) i1 = v.loop || v.virtualFrames > 0 ? 0 : i0;
            float frac = (float)(v.pos - (double)i0);
            // A streamed time-stretch that has not caught up yet underruns to silence.
            float s = i0 < ready && i1 < ready ? mono[i0] * (1.f - frac) + mono[i1] * frac : 0.f;
            buf[(size_t)i * 2] += s * left;
            buf[(size_t)i * 2 + 1] += s * right;
            v.pos += v.speed;
            v.timeline += v.speed;
            if (v.gateFrames > 0 && --v.gateFrames == 0) {
                retire(v);
                break;
            }
        }
    }
    compact();
    if (profiling) recordMaximum(mixMaxNS_, SDL_GetTicksNS() - start);
}
