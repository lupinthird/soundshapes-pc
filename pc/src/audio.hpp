#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <map>
#include <string>
#include <vector>

struct Sample {
    int rate = 44100;
    std::vector<float> mono;
    // Set while a time-stretch worker is still filling `mono`: frames below this count are final.
    std::shared_ptr<const std::atomic<size_t>> streamed;
};

struct Voice {
    int id = 0;
    uint32_t generation = 0;
    const Sample* sample = nullptr;
    int rate = 44100;
    double pos = 0;
    double speed = 1;
    double timeline = 0;
    double virtualFrames = 0;
    int64_t gateFrames = -1;
    float volume = 1;
    float pan = 0;
    bool loop = false;
    int repeats = 0;
    bool paused = false;
    bool alive = true;
};

// Wait-free single-producer/single-consumer ring.
template <class T, size_t N>
class SpscRing {
    static_assert((N & (N - 1)) == 0, "ring size must be a power of two");
public:
    bool push(const T& value) {
        const size_t head = head_.load(std::memory_order_relaxed);
        if (head - tail_.load(std::memory_order_acquire) == N) return false;
        items_[head & (N - 1)] = value;
        head_.store(head + 1, std::memory_order_release);
        return true;
    }
    bool pop(T& value) {
        const size_t tail = tail_.load(std::memory_order_relaxed);
        if (tail == head_.load(std::memory_order_acquire)) return false;
        value = items_[tail & (N - 1)];
        tail_.store(tail + 1, std::memory_order_release);
        return true;
    }
private:
    std::array<T, N> items_{};
    alignas(64) std::atomic<size_t> head_{0};
    alignas(64) std::atomic<size_t> tail_{0};
};

// The audio thread owns all mixing state. Game-thread calls enqueue commands and
// keep sample lifetimes, so the callback never locks, allocates or frees memory.
class AudioMixer {
public:
    static constexpr size_t kMaxVoices = 512;
    static constexpr size_t kMaxSlickers = 7;

    struct Profile {
        uint64_t callbacks = 0;
        uint64_t callbackMaxNS = 0;
        uint64_t mixMaxNS = 0;
        uint64_t commandsMax = 0;
        uint64_t budgetOverruns = 0;
        uint64_t peakVoices = 0;
        uint64_t skippedCallbacks = 0;
    };

    bool open();
    void close();
    void callback(void* stream, int additionalAmount);
    void mix(float* stereo, int frames);
    Sample decode(const uint8_t* data, size_t size) const;
    int play(const Sample& sample, double note, float volume, float pan, double gateMs = 0);
    int play(std::shared_ptr<const Sample> sample, double note, float volume, float pan, double gateMs = 0);
    int spawnSlicker(std::shared_ptr<const Sample> sample, double gateMs, double noteOffset,
                     double timeFactor, uint32_t positionMs);
    int playSlicker(int id, double gateMs, float pan, float volume);
    int slickerVoices() const;
    // True once a spawned slicker's time-stretch worker has finished every frame.
    bool slickerRendered(int id) const;
    void setVolume(int id, float volume);
    void setPan(int id, float pan);
    void setPitch(int id, double note);
    void setPitchBend(int id, double note, float durationMs);
    void setSpeed(int id, double speed, float durationMs = 0);
    float voiceSpeed(int id) const;
    void updatePitchBends(float dtMs);
    void fadeOut(int id, float durationMs);
    void updateFades(float dtMs);
    void setPosition(int id, double milliseconds);
    void setPaused(int id, bool paused);
    void setLoop(int id, bool loop);
    void setLoopCount(int id, int repeats);
    void stop(int id);
    void stopAll();
    bool alive(int id);
    int voiceLength(int id) const;
    float voiceVolume(int id) const;
    std::vector<int> activeVoices() const;
    bool isPaused(int id) const;
    void setMaster(float volume);
    float master() const;
    void setProfiling(bool enabled);
    Profile takeProfile();

private:
    enum class Op : uint8_t { Play, Volume, Pan, Pitch, Position, Paused, LoopCount, Stop, StopAll, Master };
    struct Command {
        Op op = Op::Stop;
        int id = 0;
        uint32_t generation = 0;
        const Sample* sample = nullptr;
        double value = 0;
        double virtualFrames = 0;
        int64_t gateFrames = -1;
        float volume = 0;
        float pan = 0;
        int count = 0;
    };
    struct Tracked {
        std::shared_ptr<const Sample> sample;
        bool alive = true;
        bool paused = false;
        bool slicker = false;
        bool prepared = false;
        float preparationMs = 2000;
        double virtualFrames = 0;
        uint32_t generation = 0;
        float volume = 1;
        float outputVolume = 1;
        double pitch = 1;
        double bendTarget = 1;
        double bendSlope = 0;
        bool bending = false;
        float fadeFactor = 1;
        float fadeDurationMs = -1;
    };

    void send(const Command& command);
    void reclaim() const;
    void mixLocked(float* stereo, int frames);
    void apply(const Command& command);
    void retire(Voice& voice);
    void compact();
    uint64_t drainCommands();

    void* stream_ = nullptr;
    int outRate_ = 48000;
    std::atomic<bool> consuming_{false};
    SpscRing<Command, 16384> commands_;
    struct Retirement {
        int id = 0;
        uint32_t generation = 0;
    };
    SpscRing<Retirement, kMaxVoices * 2> retired_;

    // Game-thread mirror.
    mutable std::map<int, Tracked> tracked_;
    int nextId_ = 1;
    float masterMirror_ = 1;

    // Audio-thread state.
    std::array<Voice, kMaxVoices> voices_{};
    size_t voiceCount_ = 0;
    float master_ = 1;

    std::atomic<bool> profiling_{false};
    std::atomic<uint64_t> callbacks_{0}, callbackMaxNS_{0}, mixMaxNS_{0};
    std::atomic<uint64_t> commandsMax_{0}, budgetOverruns_{0}, peakVoices_{0}, skipped_{0};
};
