#pragma once

#include "common.hpp"

namespace ss {

// Planar float PCM in [-1, 1].
struct Pcm {
    int rate = 44100;
    std::vector<std::vector<float>> channels;
    size_t frames() const { return channels.empty() ? 0 : channels[0].size(); }
};

struct WavInfo {
    int format = 0;  // 1 PCM, 3 float (extensible files report their subformat)
    int channels = 0;
    int rate = 0;
    int bits = 0;
    size_t dataBytes = 0;
    size_t dataOffset = 0;
    std::vector<std::pair<std::string, uint32_t>> chunks;  // id, length, in file order
};

bool parseWav(const uint8_t* data, size_t size, WavInfo& info, Pcm* pcm, std::string& err);
// 16-bit PCM, `fmt ` + `data` (the layout the host and retail decoders read).
Bytes encodeWav16(const Pcm& pcm);

struct VagInfo {
    bool header = false;  // false: headerless stream
    uint32_t version = 0;
    uint32_t dataSize = 0;
    int rate = 44100;
    int channels = 1;
    std::string name;
    size_t frames = 0;  // 16-byte frames per channel, including the leading zero frame
};
bool parseVag(const uint8_t* data, size_t size, VagInfo& info, Pcm* pcm, std::string& err);
// Retail framing: zero frame, data frames (last flagged 0x01), terminator; stereo interleaves frames.
Bytes encodeVag(const Pcm& pcm, const std::string& name);

// Windowed-sinc resampling; also downmixes when `channels` is 1.
Pcm resample(const Pcm& in, int rate);
Pcm toMono(const Pcm& in);

}  // namespace ss
