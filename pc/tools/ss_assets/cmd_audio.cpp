#include "audio.hpp"
#include "audio_io.hpp"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <algorithm>

namespace ss {

namespace {

const char* kAudioUsage =
    "usage:\n"
    "  ss_assets audio info FILE...\n"
    "      WAV chunks/format or VAG header, plus what the PC host decodes.\n"
    "  ss_assets audio decode IN.vag OUT.wav\n"
    "      VAG/HE-VAG (mono or interleaved stereo) to 16-bit PCM WAV.\n"
    "  ss_assets audio encode IN.wav OUT.vag [--name NAME]\n"
    "      PS-ADPCM in the retail VAG framing. Nothing in the game plays VAG; this is for tools.\n"
    "  ss_assets audio normalize IN.wav OUT.wav [--rate 44100|48000] [--mono] [--peak DBFS]\n"
    "      Any PCM/float WAV to the retail sample layout: 16-bit PCM at 44.1 or 48 kHz.\n"
    "      The rate is kept when it is already 44100 or 48000, otherwise 48000.\n"
    "      --peak scales the loudest sample to DBFS (for example -1).\n"
    "FILE/IN may be a disk path or an archive path.\n";

bool load(AssetSource& source, const std::string& path, Bytes& out, std::string& err) {
    auto data = source.read(path);
    if (!data) {
        err = "cannot read " + path + (source.error().empty() ? "" : " (" + source.error() + ")");
        return false;
    }
    out = std::move(*data);
    return true;
}

std::string hostSummary(const Bytes& data) {
    AudioMixer mixer;
    const Sample s = mixer.decode(data.data(), data.size());
    if (s.mono.empty()) return "host decodes nothing (silent)";
    float peak = 0;
    for (float v : s.mono) peak = std::max(peak, std::fabs(v));
    char buf[160];
    std::snprintf(buf, sizeof buf, "host decodes %zu mono frames at %d Hz (%.3f s), peak %.1f dBFS", s.mono.size(),
                  s.rate, (double)s.mono.size() / s.rate, peak > 0 ? 20 * std::log10(peak) : -INFINITY);
    return buf;
}

int audioInfo(std::vector<std::string> args) {
    AssetOptions options;
    std::string err;
    if (!takeAssetOptions(args, options, err)) return fail(err);
    if (args.empty() || !rejectUnknownOptions(args)) return fail(std::string("audio info needs FILE\n") + kAudioUsage);
    AssetSource source(options);
    int status = 0;
    for (const auto& path : args) {
        Bytes data;
        if (!load(source, path, data, err)) {
            std::fprintf(stderr, "%s\n", err.c_str());
            status = 1;
            continue;
        }
        WavInfo wav;
        VagInfo vag;
        std::string werr, verr;
        if (parseWav(data.data(), data.size(), wav, nullptr, werr) || wav.format) {
            const size_t frameBytes = (size_t)std::max(1, wav.bits / 8) * std::max(1, wav.channels);
            const size_t frames = wav.dataBytes / frameBytes;
            std::printf("%s: WAV format %d, %d ch, %d Hz, %d-bit, %zu frames (%.3f s)%s%s\n", path.c_str(), wav.format,
                        wav.channels, wav.rate, wav.bits, frames, wav.rate ? (double)frames / wav.rate : 0.0,
                        werr.empty() ? "" : " - ", werr.c_str());
            std::printf("  chunks:");
            for (const auto& [id, len] : wav.chunks) std::printf(" %s(%u)", id.c_str(), len);
            std::printf("\n  data at byte %zu\n", wav.dataOffset);
        } else if (parseVag(data.data(), data.size(), vag, nullptr, verr)) {
            const bool hevag = vag.version == 0x00020001 || vag.version == 0x00030000;
            std::printf("%s: VAG %s, version 0x%08x%s, %d ch, %d Hz, data %u bytes, %zu frame(s)/channel, name \"%s\"\n",
                        path.c_str(), vag.header ? "with header" : "headerless", vag.version,
                        hevag ? " (HE-VAG)" : "", vag.channels, vag.rate, vag.dataSize, vag.frames, vag.name.c_str());
        } else {
            std::printf("%s: not WAV (%s) or VAG (%s)\n", path.c_str(), werr.c_str(), verr.c_str());
            status = 1;
            continue;
        }
        std::printf("  %s\n", hostSummary(data).c_str());
    }
    return status;
}

int audioDecode(std::vector<std::string> args) {
    AssetOptions options;
    std::string err;
    if (!takeAssetOptions(args, options, err)) return fail(err);
    if (args.size() != 2 || !rejectUnknownOptions(args)) return fail(std::string("audio decode needs IN OUT\n") + kAudioUsage);
    AssetSource source(options);
    Bytes data;
    if (!load(source, args[0], data, err)) return fail(err);
    VagInfo info;
    Pcm pcm;
    if (!parseVag(data.data(), data.size(), info, &pcm, err)) return fail(args[0] + ": " + err);
    if (!writeFile(args[1], encodeWav16(pcm), err)) return fail(err);
    std::printf("wrote %s: %zu ch, %d Hz, %zu frames\n", args[1].c_str(), pcm.channels.size(), pcm.rate, pcm.frames());
    return 0;
}

int audioEncode(std::vector<std::string> args) {
    AssetOptions options;
    std::string err;
    if (!takeAssetOptions(args, options, err)) return fail(err);
    auto name = takeOption(args, "--name");
    if (args.size() != 2 || !rejectUnknownOptions(args)) return fail(std::string("audio encode needs IN OUT\n") + kAudioUsage);
    AssetSource source(options);
    Bytes data;
    if (!load(source, args[0], data, err)) return fail(err);
    WavInfo info;
    Pcm pcm;
    if (!parseWav(data.data(), data.size(), info, &pcm, err)) return fail(args[0] + ": " + err);
    if (pcm.channels.size() > 2) return fail("VAG holds mono or stereo; normalize --mono first");
    if (!name) name = fs::path(args[1]).stem().string();
    if (!writeFile(args[1], encodeVag(pcm, *name), err)) return fail(err);
    std::printf("wrote %s: %zu ch, %d Hz, %zu frames\n", args[1].c_str(), pcm.channels.size(), pcm.rate, pcm.frames());
    return 0;
}

int audioNormalize(std::vector<std::string> args) {
    AssetOptions options;
    std::string err;
    if (!takeAssetOptions(args, options, err)) return fail(err);
    const auto rateOpt = takeOption(args, "--rate");
    const auto peakOpt = takeOption(args, "--peak");
    const bool mono = takeFlag(args, "--mono");
    if (args.size() != 2 || !rejectUnknownOptions(args)) return fail(std::string("audio normalize needs IN OUT\n") + kAudioUsage);
    AssetSource source(options);
    Bytes data;
    if (!load(source, args[0], data, err)) return fail(err);
    WavInfo info;
    Pcm pcm;
    if (!parseWav(data.data(), data.size(), info, &pcm, err)) return fail(args[0] + ": " + err);
    int rate = pcm.rate == 44100 || pcm.rate == 48000 ? pcm.rate : 48000;
    if (rateOpt) {
        rate = std::atoi(rateOpt->c_str());
        if (rate != 44100 && rate != 48000) return fail("--rate must be 44100 or 48000");
    }
    if (mono || pcm.channels.size() > 2) {
        if (!mono) std::printf("note: %zu channels downmixed to mono\n", pcm.channels.size());
        pcm = toMono(pcm);
    }
    pcm = resample(pcm, rate);
    float peak = 0;
    for (const auto& ch : pcm.channels)
        for (float v : ch) peak = std::max(peak, std::fabs(v));
    if (peakOpt) {
        const double target = std::pow(10.0, std::atof(peakOpt->c_str()) / 20.0);
        if (target <= 0 || target > 1) return fail("--peak must be at most 0 dBFS");
        if (peak > 0)
            for (auto& ch : pcm.channels)
                for (float& v : ch) v = (float)(v * target / peak);
    } else if (peak > 1.0f) {
        std::printf("note: resampling overshoot (peak %.3f) clipped; pass --peak -1 to scale instead\n", peak);
    }
    if (!writeFile(args[1], encodeWav16(pcm), err)) return fail(err);
    std::printf("wrote %s: %zu ch, %d Hz, 16-bit, %zu frames\n", args[1].c_str(), pcm.channels.size(), pcm.rate,
                pcm.frames());
    return 0;
}

}  // namespace

int cmdAudio(std::vector<std::string> args) {
    if (args.empty()) {
        std::fputs(kAudioUsage, stderr);
        return 1;
    }
    const std::string action = args[0];
    args.erase(args.begin());
    if (action == "info") return audioInfo(args);
    if (action == "decode") return audioDecode(args);
    if (action == "encode") return audioEncode(args);
    if (action == "normalize") return audioNormalize(args);
    return fail("unknown audio action '" + action + "'\n" + kAudioUsage);
}

}  // namespace ss
