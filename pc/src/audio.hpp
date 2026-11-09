#pragma once

#include <cstdint>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

struct Sample {
    int rate = 44100;
    std::vector<float> mono;
};

struct Voice {
    int id = 0;
    std::vector<float> mono;
    int rate = 44100;
    double pos = 0;
    double speed = 1;
    float volume = 1;
    float pan = 0;
    bool loop = false;
    bool paused = false;
    bool alive = true;
};

class AudioMixer {
public:
    bool open();
    void close();
    void callback(void* stream, int additionalAmount);
    void mix(float* stereo, int frames);
    Sample decode(const uint8_t* data, size_t size) const;
    int play(const Sample& sample, double note, float volume, float pan);
    void setVolume(int id, float volume);
    void setPan(int id, float pan);
    void setPitch(int id, double note);
    void setPaused(int id, bool paused);
    void setLoop(int id, bool loop);
    void stop(int id);
    void stopAll();
    bool alive(int id);
    void setMaster(float volume);
    float master() const;

private:
    void* stream_ = nullptr;
    mutable std::mutex mu_;
    std::vector<Voice> voices_;
    int nextId_ = 1;
    float master_ = 1;
    int outRate_ = 48000;
};
