#include "audio_io.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <numbers>
#include <cstddef>

namespace ss {

namespace {
#include "hevag_table.inc"

uint32_t rd32(const uint8_t* p) { return le32(p); }
uint16_t rd16(const uint8_t* p) { return le16(p); }
}  // namespace

bool parseWav(const uint8_t* data, size_t size, WavInfo& info, Pcm* pcm, std::string& err) {
    info = WavInfo{};
    if (size < 12 || std::memcmp(data, "RIFF", 4) != 0 || std::memcmp(data + 8, "WAVE", 4) != 0) {
        err = "not a RIFF/WAVE file";
        return false;
    }
    const uint8_t* body = nullptr;
    bool haveFmt = false;
    for (size_t pos = 12; pos + 8 <= size;) {
        const uint32_t len = rd32(data + pos + 4);
        const std::string id(reinterpret_cast<const char*>(data + pos), 4);
        info.chunks.push_back({id, len});
        const uint8_t* chunk = data + pos + 8;
        const size_t avail = std::min<size_t>(len, size - pos - 8);
        if (id == "fmt " && avail >= 16) {
            info.format = rd16(chunk);
            info.channels = rd16(chunk + 2);
            info.rate = (int)rd32(chunk + 4);
            info.bits = rd16(chunk + 14);
            if (info.format == 0xFFFE && avail >= 40) info.format = rd16(chunk + 24);
            haveFmt = true;
        } else if (id == "data") {
            body = chunk;
            info.dataBytes = avail;
            info.dataOffset = pos + 8;
        }
        pos += 8 + (size_t)len + (len & 1);
    }
    if (!haveFmt || !body) {
        err = haveFmt ? "no data chunk" : "no fmt chunk";
        return false;
    }
    if (info.channels <= 0 || info.rate <= 0) {
        err = "invalid channel count or rate";
        return false;
    }
    const int bytes = info.bits / 8;
    const bool intPcm = info.format == 1 && (info.bits == 8 || info.bits == 16 || info.bits == 24 || info.bits == 32);
    const bool floatPcm = info.format == 3 && (info.bits == 32 || info.bits == 64);
    if (!intPcm && !floatPcm) {
        err = "unsupported encoding (format " + std::to_string(info.format) + ", " + std::to_string(info.bits) +
              "-bit); use PCM 8/16/24/32-bit or float";
        return false;
    }
    if (!pcm) return true;
    pcm->rate = info.rate;
    const size_t frames = info.dataBytes / ((size_t)bytes * info.channels);
    pcm->channels.assign(info.channels, std::vector<float>(frames));
    for (size_t i = 0; i < frames; ++i)
        for (int c = 0; c < info.channels; ++c) {
            const uint8_t* p = body + (i * info.channels + c) * bytes;
            float v = 0;
            if (floatPcm && bytes == 4) {
                std::memcpy(&v, p, 4);
            } else if (floatPcm) {
                double d;
                std::memcpy(&d, p, 8);
                v = (float)d;
            } else if (bytes == 1) {
                v = (p[0] - 128) / 128.f;
            } else if (bytes == 2) {
                v = (int16_t)rd16(p) / 32768.f;
            } else if (bytes == 3) {
                const int32_t s = (int32_t)((uint32_t)p[0] << 8 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 24) >> 8;
                v = s / 8388608.f;
            } else {
                v = (float)((int32_t)rd32(p) / 2147483648.0);
            }
            pcm->channels[c][i] = v;
        }
    return true;
}

Bytes encodeWav16(const Pcm& pcm) {
    const uint16_t channels = (uint16_t)pcm.channels.size();
    const size_t frames = pcm.frames();
    const uint32_t dataBytes = (uint32_t)(frames * channels * 2);
    Bytes out;
    out.insert(out.end(), {'R', 'I', 'F', 'F'});
    putLe32(out, 36 + dataBytes);
    out.insert(out.end(), {'W', 'A', 'V', 'E', 'f', 'm', 't', ' '});
    putLe32(out, 16);
    putLe16(out, 1);
    putLe16(out, channels);
    putLe32(out, (uint32_t)pcm.rate);
    putLe32(out, (uint32_t)pcm.rate * channels * 2);
    putLe16(out, (uint16_t)(channels * 2));
    putLe16(out, 16);
    out.insert(out.end(), {'d', 'a', 't', 'a'});
    putLe32(out, dataBytes);
    for (size_t i = 0; i < frames; ++i)
        for (const auto& ch : pcm.channels) {
            const long v = std::lround(std::clamp(ch[i], -1.f, 1.f) * 32767.f);
            putLe16(out, (uint16_t)(int16_t)v);
        }
    return out;
}

// ---- VAG / HE-VAG

namespace {

struct AdpcmState {
    int32_t h1 = 0, h2 = 0, h3 = 0, h4 = 0;
};

int32_t predict(const AdpcmState& s, int index) {
    const float* k = kHevagCoefs[index];
    return (int32_t)(s.h1 * k[0] + s.h2 * k[1] + s.h3 * k[2] + s.h4 * k[3]);
}

int16_t clamp16(int32_t v) { return (int16_t)std::clamp<int32_t>(v, -32768, 32767); }

int32_t reconstruct(int code, int shift, int32_t prediction) {
    return ((int32_t)(code * 4096) >> shift) + prediction;
}

void push(AdpcmState& s, int32_t v) {
    s.h4 = s.h3;
    s.h3 = s.h2;
    s.h2 = s.h1;
    s.h1 = v;
}

// Decodes one 16-byte frame (HE-VAG; classic VAG is the index 0-4 subset).
void decodeFrame(const uint8_t* f, AdpcmState& s, std::vector<float>& out) {
    int index = (f[0] >> 4) | (f[1] & 0xf0);
    const int shift = f[0] & 0x0f;
    const int flag = f[1] & 0x0f;
    if (index > 127) index = 0;
    for (int i = 0; i < 28; ++i) {
        int32_t sample = 0;
        if (flag < 7) {
            int code = (i & 1) ? (f[2 + i / 2] >> 4) : (f[2 + i / 2] & 0x0f);
            if (code & 8) code -= 16;
            sample = reconstruct(code, shift, predict(s, index));
        }
        out.push_back(clamp16(sample) / 32768.f);
        push(s, sample);
    }
}

}  // namespace

bool parseVag(const uint8_t* data, size_t size, VagInfo& info, Pcm* pcm, std::string& err) {
    info = VagInfo{};
    size_t pos = 0;
    if (size >= 48 && std::memcmp(data, "VAGp", 4) == 0) {
        info.header = true;
        info.version = be32(data + 4);
        info.dataSize = be32(data + 0x0C);
        info.rate = (int)be32(data + 0x10);
        info.channels = data[0x1E] == 2 ? 2 : 1;
        const char* name = reinterpret_cast<const char*>(data + 0x20);
        info.name.assign(name, strnlen(name, 16));
        pos = 48;
        if (info.rate <= 0) {
            err = "invalid sample rate";
            return false;
        }
    } else if (size >= 16 && data[0] == 0) {
        pos = 0;  // headerless: frames from the start, beginning with the zero frame
    } else {
        err = "not a VAG file";
        return false;
    }
    const size_t frameBytes = 16 * (size_t)info.channels;
    info.frames = (size - pos) / frameBytes;
    if (!pcm) return true;
    pcm->rate = info.rate;
    pcm->channels.assign(info.channels, {});
    std::vector<AdpcmState> state(info.channels);
    std::vector<bool> done(info.channels, false);
    for (size_t f = 0; f < info.frames; ++f)
        for (int c = 0; c < info.channels; ++c) {
            const uint8_t* frame = data + pos + f * frameBytes + 16 * c;
            if (done[c]) continue;
            if ((frame[1] & 0x0f) == 7) {  // terminator: no samples
                done[c] = true;
                continue;
            }
            decodeFrame(frame, state[c], pcm->channels[c]);
        }
    size_t frames = 0;
    for (const auto& ch : pcm->channels) frames = std::max(frames, ch.size());
    for (auto& ch : pcm->channels) ch.resize(frames, 0.f);
    return true;
}

namespace {

// Closed-loop search over the classic predictors (0-4) and every shift.
void encodeFrame(const int16_t* x, AdpcmState& s, uint8_t flag, uint8_t* out) {
    double bestErr = INFINITY;
    int bestIndex = 0, bestShift = 12;
    for (int index = 0; index <= 4; ++index)
        for (int shift = 0; shift <= 12; ++shift) {
            AdpcmState t = s;
            double err = 0;
            for (int i = 0; i < 28 && err < bestErr; ++i) {
                const int32_t p = predict(t, index);
                const double step = 4096.0 / (1 << shift);
                const int code = (int)std::clamp<long>(std::lround((x[i] - p) / step), -8, 7);
                const int32_t v = reconstruct(code, shift, p);
                const double e = (double)clamp16(v) - x[i];
                err += e * e;
                push(t, v);
            }
            if (err < bestErr) {
                bestErr = err;
                bestIndex = index;
                bestShift = shift;
            }
        }
    out[0] = (uint8_t)(bestIndex << 4 | bestShift);
    out[1] = flag;
    std::memset(out + 2, 0, 14);
    const double step = 4096.0 / (1 << bestShift);
    for (int i = 0; i < 28; ++i) {
        const int32_t p = predict(s, bestIndex);
        const int code = (int)std::clamp<long>(std::lround((x[i] - p) / step), -8, 7);
        out[2 + i / 2] |= (uint8_t)((code & 0x0f) << ((i & 1) ? 4 : 0));
        push(s, reconstruct(code, bestShift, p));
    }
}

std::vector<uint8_t> encodeChannel(const std::vector<float>& in) {
    std::vector<int16_t> x(in.size());
    for (size_t i = 0; i < in.size(); ++i) x[i] = (int16_t)std::lround(std::clamp(in[i], -1.f, 1.f) * 32767.f);
    const size_t dataFrames = std::max<size_t>(1, (x.size() + 27) / 28);
    x.resize(dataFrames * 28, 0);
    std::vector<uint8_t> out(16, 0);  // leading zero frame
    AdpcmState s;
    for (size_t f = 0; f < dataFrames; ++f) {
        uint8_t frame[16];
        encodeFrame(x.data() + f * 28, s, f + 1 == dataFrames ? 1 : 0, frame);
        out.insert(out.end(), frame, frame + 16);
    }
    out.push_back(0x00);
    out.push_back(0x07);
    out.insert(out.end(), 14, 0x77);
    return out;
}

}  // namespace

Bytes encodeVag(const Pcm& pcm, const std::string& name) {
    std::vector<std::vector<uint8_t>> streams;
    for (const auto& ch : pcm.channels) streams.push_back(encodeChannel(ch));
    Bytes body;
    const size_t frames = streams.empty() ? 0 : streams[0].size() / 16;
    for (size_t f = 0; f < frames; ++f)
        for (const auto& s : streams) body.insert(body.end(), s.begin() + (std::ptrdiff_t)(f * 16), s.begin() + (std::ptrdiff_t)(f * 16 + 16));
    Bytes out;
    out.insert(out.end(), {'V', 'A', 'G', 'p'});
    putBe32(out, 0x00020001);
    putBe32(out, 0);
    putBe32(out, (uint32_t)body.size());
    putBe32(out, (uint32_t)pcm.rate);
    out.insert(out.end(), 10, 0);
    out.push_back(pcm.channels.size() == 2 ? 2 : 0);
    out.push_back(0);
    for (size_t i = 0; i < 16; ++i) out.push_back(i < name.size() ? (uint8_t)name[i] : 0);
    out.insert(out.end(), body.begin(), body.end());
    return out;
}

// ---- conversion

Pcm toMono(const Pcm& in) {
    Pcm out;
    out.rate = in.rate;
    out.channels.assign(1, std::vector<float>(in.frames(), 0.f));
    if (in.channels.empty()) return out;
    for (const auto& ch : in.channels)
        for (size_t i = 0; i < ch.size(); ++i) out.channels[0][i] += ch[i] / (float)in.channels.size();
    return out;
}

Pcm resample(const Pcm& in, int rate) {
    if (rate == in.rate || in.frames() == 0) {
        Pcm out = in;
        out.rate = rate;
        return out;
    }
    constexpr int kHalf = 32;  // taps either side at full bandwidth
    const double ratio = (double)rate / in.rate;
    const double cutoff = std::min(1.0, ratio) * 0.98;
    const double half = kHalf / cutoff;
    const size_t outFrames = (size_t)std::llround(in.frames() * ratio);
    Pcm out;
    out.rate = rate;
    out.channels.assign(in.channels.size(), std::vector<float>(outFrames));
    for (size_t n = 0; n < outFrames; ++n) {
        const double t = n / ratio;
        const long lo = (long)std::ceil(t - half), hi = (long)std::floor(t + half);
        for (size_t c = 0; c < in.channels.size(); ++c) {
            const auto& x = in.channels[c];
            double sum = 0;
            for (long k = std::max(lo, 0L); k <= std::min(hi, (long)x.size() - 1); ++k) {
                const double d = t - k;
                const double a = std::numbers::pi * cutoff * d;
                const double sinc = d == 0 ? 1.0 : std::sin(a) / a;
                const double w = 0.42 + 0.5 * std::cos(std::numbers::pi * d / half) + 0.08 * std::cos(2 * std::numbers::pi * d / half);
                sum += x[k] * sinc * w;
            }
            out.channels[c][n] = (float)(sum * cutoff);
        }
    }
    return out;
}

}  // namespace ss
