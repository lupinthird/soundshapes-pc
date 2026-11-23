#include "audio.hpp"

#include <chrono>
#include <cmath>
#include <cstdio>
#include <numbers>
#include <thread>

bool slickerContract() {
    AudioMixer mixer;
    auto source = std::make_shared<Sample>();
    source->rate = 48000;
    source->mono.resize(480);
    for (size_t i = 0; i < source->mono.size(); ++i) source->mono[i] = (float)i / 1000;
    const int reserved = mixer.spawnSlicker(source, 100, 0, 1, 12);
    float output[2]{};
    mixer.mix(output, 1);
    if (!reserved || !mixer.alive(reserved) || mixer.activeVoices() != std::vector<int>{reserved} ||
        mixer.voiceLength(reserved) != 0 || mixer.voiceVolume(reserved) != 0 ||
        output[0] != 0 || output[1] != 0 || mixer.playSlicker(0, 100, 0, 1) != 0) return false;
    mixer.setPaused(reserved, true);
    if (mixer.isPaused(reserved) || mixer.playSlicker(reserved, 100, 0, 1) != reserved ||
        mixer.voiceLength(reserved) != 100000) return false;
    mixer.mix(output, 1);
    if (std::abs(output[0] - 0.096f) > 0.0001f) return false;
    if (mixer.playSlicker(reserved, 1, -1, 0.5f) != reserved) return false;
    std::vector<float> gated(100 * 2);
    mixer.setLoopCount(reserved, 0);
    mixer.mix(gated.data(), 100);
    if (std::abs(gated[0] - 0.048f) > 0.0001f || gated[1] != 0 ||
        gated[94] == 0 || gated[96] != 0 || mixer.alive(reserved)) return false;
    const int ordinary = mixer.play(*source, 60, 1, 0);
    if (mixer.playSlicker(ordinary, 10, 0, 1) != 0) return false;
    mixer.stopAll();
    mixer.mix(output, 1);
    const int expiring = mixer.spawnSlicker(source, 100, 0, 1, 0);
    mixer.updatePitchBends(1999);
    if (!mixer.alive(expiring)) return false;
    mixer.updatePitchBends(1);
    if (mixer.alive(expiring) || mixer.playSlicker(expiring, 100, 0, 1)) return false;
    const int streaming = mixer.spawnSlicker(source, 20, 0, 1, 0);
    if (!streaming || mixer.playSlicker(streaming, 0, 0, 1) != streaming) return false;
    mixer.setLoopCount(streaming, 0);
    std::vector<float> cycles(1000 * 2);
    mixer.mix(cycles.data(), 1000);
    if (!mixer.alive(streaming) || std::abs(cycles[960] - cycles[0]) > 0.0001f) return false;
    mixer.setPosition(streaming, 20000);
    mixer.mix(output, 1);
    if (mixer.alive(streaming)) return false;
    for (int i = 0; i < 520; ++i) {
        const int id = mixer.spawnSlicker(source, 100, 0, 1, 0);
        if (!id) return false;
        mixer.stop(id);
    }
    if (!mixer.activeVoices().empty() ||
        mixer.spawnSlicker(source, 100, 0, 0, 0) ||
        mixer.spawnSlicker(source, 100, 100000, 1, 0)) return false;
    for (size_t i = 0; i < AudioMixer::kMaxSlickers; ++i)
        if (!mixer.spawnSlicker(source, 100, 0, 1, 0)) return false;
    if (mixer.slickerVoices() != 7 || mixer.spawnSlicker(source, 100, 0, 1, 0)) return false;
    mixer.stopAll();
    if (mixer.slickerVoices() != 0) return false;

    source->mono.resize(48000);
    for (size_t i = 0; i < source->mono.size(); ++i) {
        const double frequency = i < 24000 ? 440 : 1000;
        source->mono[i] = (float)(0.25 * std::sin(2 * std::numbers::pi * frequency * i / 48000));
    }
    const auto checkStretch = [&](double note, double factor, size_t first, size_t second,
                                  int firstCrossings, int secondCrossings) {
        const int id = mixer.spawnSlicker(source, 400, note, factor, 0);
        if (!id) return false;
        // Rendering streams on a worker; it starts empty and finishes without further calls.
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(30);
        while (!mixer.slickerRendered(id)) {
            if (std::chrono::steady_clock::now() > deadline) return false;
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        if (mixer.playSlicker(id, 3000, 0, 1) != id) return false;
        const size_t frames = second + 4800;
        std::vector<float> pcm(frames * 2);
        mixer.mix(pcm.data(), (int)frames);
        auto crossings = [&](size_t start) {
            int count = 0;
            for (size_t i = start + 1; i < start + 4800; ++i) {
                if (!std::isfinite(pcm[i * 2])) return -1000;
                if (pcm[(i - 1) * 2] <= 0 && pcm[i * 2] > 0) ++count;
            }
            return count;
        };
        const bool good = std::abs(crossings(first) - firstCrossings) <= 2 &&
                          std::abs(crossings(second) - secondCrossings) <= 2;
        mixer.stop(id);
        mixer.mix(output, 1);
        return good;
    };
    return checkStretch(12, 2, 36000, 60000, 88, 200) &&
           checkStretch(0, 0.5, 6000, 15600, 44, 100);
}

int main() {
    AudioMixer mixer;
    Sample sample;
    if (mixer.play(sample, 60, 1, 0) != 0 || mixer.alive(0) || mixer.voiceLength(0) != 0 ||
        mixer.voiceVolume(0) != 0) {
        std::fputs("invalid voice contract failed\n", stderr);
        return 1;
    }
    sample.rate = 48000;
    sample.mono.assign(4801, 1.0f);
    const int voice = mixer.play(sample, 60, 1, 0);
    if (mixer.voiceLength(voice) != 100 || mixer.voiceVolume(voice) != 1) return 1;
    mixer.setVolume(voice, 0.25f);
    if (mixer.voiceVolume(voice) != 0.25f) return 1;
    mixer.setMaster(0);
    if (mixer.voiceVolume(voice) != 0) return 1;
    mixer.setMaster(-1);
    if (mixer.voiceVolume(voice) != 0) return 1;
    mixer.setMaster(1);
    mixer.setVolume(voice, 1);
    mixer.setPitch(voice, 72);
    mixer.setLoopCount(voice, 1);
    if (mixer.voiceLength(voice) != 100) return 1;
    float stereo[2];
    const auto check = [&](float pan, float left, float right) {
        mixer.setPan(voice, pan);
        mixer.mix(stereo, 1);
        return std::abs(stereo[0] - left) < 0.0001f &&
               std::abs(stereo[1] - right) < 0.0001f;
    };
    if (!voice || !check(-1, 1, 0) || !check(0.5f, 0.5f, 1) ||
        !check(2, 0, 1) || !check(-2, 1, 0) || !check(0, 1, 1)) {
        std::fputs("voice pan contract failed\n", stderr);
        return 1;
    }
    mixer.stop(voice);
    if (mixer.voiceLength(voice) != 0 || mixer.voiceVolume(voice) != 0) return 1;
    sample.rate = 44100;
    sample.mono.assign(11025, 1.0f);
    const int gated = mixer.play(sample, 60, 1, 0, 1000.0 / 48000);
    if (mixer.voiceLength(gated) != 250) return 1;
    mixer.mix(stereo, 1);
    if (mixer.voiceLength(gated) != 0) return 1;
    AudioMixer bendMixer;
    sample.rate = 48000;
    sample.mono.resize(128);
    for (size_t i = 0; i < sample.mono.size(); ++i) sample.mono[i] = (float)i / 1000;
    const int bent = bendMixer.play(sample, 60, 1, 0);
    auto pitchIs = [&](float expected) {
        float output[4];
        bendMixer.setPosition(bent, 0);
        bendMixer.mix(output, 2);
        return std::abs(output[2] * 1000 - expected) < 0.0001f;
    };
    bendMixer.setPitchBend(bent, 72, 100);
    if (!pitchIs(1)) return 1;
    bendMixer.updatePitchBends(25);
    if (!pitchIs(1.25f)) return 1;
    bendMixer.updatePitchBends(25);
    if (!pitchIs(1.5f)) return 1;
    bendMixer.setPaused(bent, true);
    bendMixer.updatePitchBends(50);
    bendMixer.setPaused(bent, false);
    if (!pitchIs(2)) return 1;
    bendMixer.setPitch(bent, 60);
    bendMixer.updatePitchBends(25);
    if (!pitchIs(1.25f)) return 1;
    bendMixer.setPitchBend(bent, 48, 0);
    if (!pitchIs(1.25f)) return 1;
    bendMixer.updatePitchBends(25);
    if (!pitchIs(0.5f)) return 1;
    bendMixer.setPitchBend(bent, 48, 0);
    bendMixer.updatePitchBends(25);
    bendMixer.setPitch(bent, 60);
    bendMixer.updatePitchBends(25);
    if (!pitchIs(0.5f)) return 1;
    bendMixer.stop(bent);
    bendMixer.setPitchBend(bent, 72, 100);
    bendMixer.updatePitchBends(25);
    const int fast = bendMixer.play(sample, 60, 1, 0);
    bendMixer.setLoop(fast, true);
    bendMixer.setPitchBend(fast, 9000, 0);
    bendMixer.updatePitchBends(25);
    float fastOutput[6];
    bendMixer.mix(fastOutput, 3);
    if (!bendMixer.alive(fast) || !std::isfinite(fastOutput[4])) return 1;
    AudioMixer speedMixer;
    const int speedVoice = speedMixer.play(sample, 60, 1, 0);
    speedMixer.setSpeed(speedVoice, 2, 100);
    speedMixer.updatePitchBends(25);
    float speedOutput[4];
    speedMixer.mix(speedOutput, 2);
    if (std::abs(speedMixer.voiceSpeed(speedVoice) - 1.25f) > 0.0001f ||
        std::abs(speedOutput[2] * 1000 - 1.25f) > 0.0001f) return 1;
    speedMixer.setSpeed(speedVoice, 0.5);
    speedMixer.setPosition(speedVoice, 0);
    speedMixer.mix(speedOutput, 2);
    if (std::abs(speedMixer.voiceSpeed(speedVoice) - 0.5f) > 0.0001f ||
        std::abs(speedOutput[2] * 1000 - 0.5f) > 0.0001f) return 1;
    AudioMixer fadeMixer;
    sample.mono.assign(256, 1);
    const int fading = fadeMixer.play(sample, 60, 0.8f, 0);
    fadeMixer.setLoop(fading, true);
    fadeMixer.fadeOut(fading, 100);
    fadeMixer.updateFades(25);
    fadeMixer.mix(stereo, 1);
    if (std::abs(stereo[0] - 0.6f) > 0.0001f ||
        std::abs(fadeMixer.voiceVolume(fading) - 0.6f) > 0.0001f) return 1;
    fadeMixer.setPaused(fading, true);
    fadeMixer.updateFades(25);
    fadeMixer.setPaused(fading, false);
    fadeMixer.mix(stereo, 1);
    if (std::abs(stereo[0] - 0.4f) > 0.0001f) return 1;
    fadeMixer.setVolume(fading, 0.4f);
    fadeMixer.mix(stereo, 1);
    if (std::abs(stereo[0] - 0.4f) > 0.0001f) return 1;
    fadeMixer.updateFades(25);
    fadeMixer.mix(stereo, 1);
    if (std::abs(stereo[0] - 0.1f) > 0.0001f) return 1;
    fadeMixer.fadeOut(fading, 100);
    fadeMixer.updateFades(25);
    fadeMixer.mix(stereo, 1);
    if (std::abs(stereo[0] - 0.3f) > 0.0001f) return 1;
    fadeMixer.fadeOut(fading, -1);
    fadeMixer.updateFades(100);
    fadeMixer.mix(stereo, 1);
    if (!fadeMixer.alive(fading) || std::abs(stereo[0] - 0.3f) > 0.0001f) return 1;
    fadeMixer.fadeOut(fading, 0);
    fadeMixer.updateFades(25);
    fadeMixer.mix(stereo, 1);
    if (!fadeMixer.alive(fading) || stereo[0] != 0) return 1;
    fadeMixer.updateFades(25);
    if (fadeMixer.alive(fading)) return 1;
    fadeMixer.mix(stereo, 1);
    if (stereo[0] != 0) return 1;
    if (!slickerContract()) {
        std::fputs("slicker preparation/playback contract failed\n", stderr);
        return 1;
    }
    return 0;
}
