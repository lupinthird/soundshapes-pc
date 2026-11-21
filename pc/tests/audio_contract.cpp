#include "audio.hpp"

#include <cmath>
#include <cstdio>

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
    return 0;
}
