#include "bci.hpp"
#include "palette.hpp"

#include "fsa.hpp"
#include "vfs.hpp"

#include <cstdio>
#include <cstring>
#include <algorithm>
#include <cstdlib>

namespace ss {

namespace {

const char* kFsaUsage =
    "usage:\n"
    "  ss_assets fsa info FILE\n"
    "  ss_assets fsa export FILE OUTDIR [--scheme N [--pair ROLE]] [--fill RRGGBB --outline RRGGBB]\n"
    "      Writes one role-indexed PNG per frame (2·W × H, palette index = role 0-15)\n"
    "      and frames.json. The default palette is the authoring template;\n"
    "      --scheme/--fill choose a preview palette. Indices are the same either way.\n"
    "  ss_assets fsa import DIR OUT.fsa|OUT.bci\n"
    "      Rebuilds the container from DIR/frames.json and the frame PNGs.\n"
    "  ss_assets fsa roundtrip [FILE...] [--all]\n"
    "      Re-encodes containers and compares bytes; --all checks every FSA in the archives.\n"
    "FILE may be a disk path or an archive path such as PS3_Platformer/.../x.fsa.\n";

std::string frameFileName(size_t index, const std::string& name) {
    std::string stem = name;
    if (endsWith(lower(stem), ".bci") || endsWith(lower(stem), ".png")) stem.resize(stem.size() - 4);
    for (auto& c : stem)
        if (c == '/' || c == '\\' || c == ':' || (unsigned char)c < 0x20) c = '_';
    std::string prefix = std::to_string(index);
    if (prefix.size() < 3) prefix.insert(0, 3 - prefix.size(), '0');
    return prefix + "_" + stem + ".png";
}

bool resolvePreviewPalette(std::vector<std::string>& args, AssetSource& source, Palette16& palette,
                           std::string& label, std::string& err) {
    palette = authoringPalette();
    label = "authoring";
    const auto scheme = takeOption(args, "--scheme");
    const auto pair = takeOption(args, "--pair");
    const auto fill = takeOption(args, "--fill");
    const auto outline = takeOption(args, "--outline");
    const auto colours = takeOption(args, "--colours");
    if (fill || outline) {
        std::array<uint8_t, 3> f{}, o{};
        if (!fill || !outline || !parseHexColour(*fill, f) || !parseHexColour(*outline, o)) {
            err = "--fill and --outline need RRGGBB colours";
            return false;
        }
        palette = rampPalette(f, o);
        label = "fill " + *fill + ", outline " + *outline;
        return true;
    }
    if (!scheme) return true;
    ColourTable table;
    if (!loadColours(source, colours.value_or("Platformer/colours.dat"), table, err)) return false;
    const int id = std::atoi(scheme->c_str());
    const std::string role = pair.value_or("creature");
    const Rgbf* f = table.role(id, role + "_fill");
    const Rgbf* o = table.role(id, role + "_out");
    if (!f || !o) {
        err = "scheme " + *scheme + " has no " + role + "_fill/" + role + "_out";
        return false;
    }
    palette = rampPalette(colourBytes(*f), colourBytes(*o));
    label = "scheme " + *scheme + " " + role;
    return true;
}

int fsaInfo(std::vector<std::string> args) {
    AssetOptions options;
    std::string err;
    if (!takeAssetOptions(args, options, err)) return fail(err);
    if (args.size() != 1 || !rejectUnknownOptions(args)) return fail(std::string("fsa info needs FILE\n") + kFsaUsage);
    AssetSource source(options);
    auto data = source.read(args[0]);
    if (!data) return fail("cannot read " + args[0]);
    Container c;
    if (!parseContainer(*data, c, err)) return fail(args[0] + ": " + err);
    std::printf("%s: %s, %zu frame(s), %zu bytes\n", args[0].c_str(), c.loneBci ? "BCI image" : "FSA container",
                c.frames.size(), data->size());
    if (!c.loneBci) {
        std::printf("  header word 0x04: 0x%08x%s\n", c.word4, c.word4 == 0x00800001 ? " (retail)" : "");
        if (!c.headerTail.empty()) std::printf("  non-zero header bytes 0x0c-0x3f\n");
        if (!c.trailer.empty()) std::printf("  %zu trailing byte(s) after the frames\n", c.trailer.size());
        if (!c.contiguous) std::printf("  frame blobs are not contiguous\n");
    }
    for (size_t i = 0; i < c.frames.size(); ++i) {
        const auto& f = c.frames[i];
        if (!f.bci) {
            Image img;
            std::string perr;
            const bool png = decodePng(f.blob.data(), f.blob.size(), img, perr);
            std::printf("  %3zu %-40s png %dx%d %s, %zu bytes\n", i, f.name.c_str(), img.width, img.height,
                        png ? (img.indexed ? "indexed" : "rgba") : "(undecodable)", f.blob.size());
            continue;
        }
        std::printf("  %3zu %-40s bci %dx%d px (W=%u H=%u) %s count=%u%s%s\n", i, f.name.c_str(), f.pixelWidth(),
                    f.rows, f.stride, f.rows, (f.flags & 1) ? "rle" : "raw", f.count,
                    f.data.size() != f.imageBytes() ? " (extra bytes)" : "", f.reserved ? " reserved!=0" : "");
    }
    return 0;
}

int fsaExport(std::vector<std::string> args) {
    AssetOptions options;
    std::string err;
    if (!takeAssetOptions(args, options, err)) return fail(err);
    AssetSource source(options);
    Palette16 palette;
    std::string label;
    if (!resolvePreviewPalette(args, source, palette, label, err)) return fail(err);
    if (args.size() != 2 || !rejectUnknownOptions(args)) return fail(std::string("fsa export needs FILE OUTDIR\n") + kFsaUsage);
    auto data = source.read(args[0]);
    if (!data) return fail("cannot read " + args[0] + (source.error().empty() ? "" : " (" + source.error() + ")"));
    Container c;
    if (!parseContainer(*data, c, err)) return fail(args[0] + ": " + err);
    const fs::path out = args[1];
    Json side = Json::object();
    side.set("format", Json::of("ss_assets.fsa"));
    side.set("version", Json::of(1));
    side.set("source", Json::of(args[0]));
    side.set("container", Json::of(c.loneBci ? "bci" : "fsa"));
    side.set("palette", Json::of(label));
    if (!c.loneBci) {
        char word[16];
        std::snprintf(word, sizeof word, "%08x", c.word4);
        side.set("word4", Json::of(std::string(word)));
        if (!c.headerTail.empty()) side.set("headerTail", Json::of(hexEncode(c.headerTail.data(), c.headerTail.size())));
        if (!c.trailer.empty()) side.set("trailer", Json::of(hexEncode(c.trailer.data(), c.trailer.size())));
    }
    Json frames = Json::array();
    for (size_t i = 0; i < c.frames.size(); ++i) {
        const auto& f = c.frames[i];
        Json fj = Json::object();
        const std::string file = frameFileName(i, f.name);
        fj.set("file", Json::of(file));
        fj.set("name", Json::of(f.name));
        if (!f.nameField.empty()) fj.set("nameField", Json::of(hexEncode(f.nameField.data(), f.nameField.size())));
        if (f.reserved) fj.set("reserved", Json::of(f.reserved));
        if (f.bci) {
            fj.set("kind", Json::of("bci"));
            fj.set("width", Json::of(f.pixelWidth()));
            fj.set("height", Json::of((int)f.rows));
            fj.set("flags", Json::of(f.flags));
            fj.set("count", Json::of(f.count));
            if (f.data.size() > f.imageBytes())
                fj.set("extra", Json::of(hexEncode(f.data.data() + f.imageBytes(), f.data.size() - f.imageBytes())));
            if (f.data.size() < f.imageBytes()) fj.set("shortBy", Json::of((int64_t)(f.imageBytes() - f.data.size())));
            if (!f.rleTail.empty()) fj.set("rleTail", Json::of(hexEncode(f.rleTail.data(), f.rleTail.size())));
            if (!writePng(out / file, frameRoleImage(f, palette), err)) return fail(err);
        } else {
            fj.set("kind", Json::of("png"));
            if (!writeFile(out / file, f.blob, err)) return fail(err);
        }
        frames.push(std::move(fj));
    }
    side.set("frames", std::move(frames));
    if (!writeFile(out / "frames.json", dumpJson(side), err)) return fail(err);
    std::printf("exported %zu frame(s) to %s (%s palette)\n", c.frames.size(), out.c_str(), label.c_str());
    return 0;
}

bool hexField(const Json& j, const char* key, Bytes& out, std::string& err) {
    out.clear();
    const Json* v = j.find(key);
    if (!v) return true;
    if (!v->isString() || !hexDecode(v->text, out)) {
        err = std::string("bad hex in '") + key + "'";
        return false;
    }
    return true;
}

int fsaImport(std::vector<std::string> args) {
    if (args.size() != 2 || !rejectUnknownOptions(args)) return fail(std::string("fsa import needs DIR OUT\n") + kFsaUsage);
    const fs::path dir = args[0];
    std::string err;
    auto sideText = readFile(dir / "frames.json");
    if (!sideText) return fail("cannot read " + (dir / "frames.json").string());
    Json side;
    if (!parseJson(std::string_view(reinterpret_cast<const char*>(sideText->data()), sideText->size()), side, err))
        return fail("frames.json: " + err);
    const Json* framesJson = side.find("frames");
    if (!framesJson || !framesJson->isArray() || framesJson->items.empty()) return fail("frames.json has no frames");
    Container c;
    c.loneBci = side.find("container") && side.find("container")->str() == "bci";
    if (endsWith(lower(args[1]), ".bci")) c.loneBci = true;
    if (const Json* w = side.find("word4")) c.word4 = (uint32_t)std::strtoul(w->str("00800001").c_str(), nullptr, 16);
    if (!hexField(side, "headerTail", c.headerTail, err) || !hexField(side, "trailer", c.trailer, err))
        return fail("frames.json: " + err);
    for (size_t i = 0; i < framesJson->items.size(); ++i) {
        const Json& fj = framesJson->items[i];
        ContainerFrame f;
        f.name = fj.find("name") ? fj.find("name")->str() : "";
        const std::string file = fj.find("file") ? fj.find("file")->str() : "";
        const std::string where = "frame " + std::to_string(i) + " (" + file + ")";
        if (f.name.empty() || file.empty()) return fail(where + ": needs name and file");
        if (f.name.size() > 115) return fail(where + ": name longer than 115 bytes");
        if (!hexField(fj, "nameField", f.nameField, err)) return fail(where + ": " + err);
        if (const Json* r = fj.find("reserved")) f.reserved = (uint32_t)r->integer();
        auto bytes = readFile(dir / file);
        if (!bytes) return fail("cannot read " + (dir / file).string());
        const std::string kind = fj.find("kind") ? fj.find("kind")->str() : "bci";
        if (kind == "png") {
            f.blob = std::move(*bytes);
            c.frames.push_back(std::move(f));
            continue;
        }
        Image img;
        if (!decodePng(bytes->data(), bytes->size(), img, err)) return fail(where + ": " + err);
        if (!img.indexed) {
            // Accept RGBA art drawn with the exact role colours of the authoring or exported palette.
            Image idx;
            idx.indexed = true;
            idx.width = img.width;
            idx.height = img.height;
            idx.pixels.resize((size_t)img.width * img.height);
            const Palette16 roles = authoringPalette();
            for (size_t p = 0; p < idx.pixels.size(); ++p) {
                const uint8_t* px = img.pixels.data() + p * 4;
                int found = px[3] == 0 ? 0 : -1;
                for (int r = 1; r < 16 && found < 0; ++r)
                    if (px[0] == roles[r][0] && px[1] == roles[r][1] && px[2] == roles[r][2]) found = r;
                if (found < 0) {
                    char msg[128];
                    std::snprintf(msg, sizeof msg, ": pixel (%zu,%zu) colour %02x%02x%02x is not an authoring role colour",
                                  p % img.width, p / img.width, px[0], px[1], px[2]);
                    return fail(where + msg + "; save the frame as an indexed PNG");
                }
                idx.pixels[p] = (uint8_t)found;
            }
            img = std::move(idx);
        }
        Bytes extra;
        if (!hexField(fj, "extra", extra, err) || !hexField(fj, "rleTail", f.rleTail, err)) return fail(where + ": " + err);
        f.flags = fj.find("flags") ? (uint32_t)fj.find("flags")->integer(1) : 1;
        if (!setFrameFromRoleImage(f, img, err)) return fail(where + ": " + err);
        const Json* w = fj.find("width");
        const Json* h = fj.find("height");
        const Json* count = fj.find("count");
        const bool sameSize = w && h && w->integer() == img.width && h->integer() == img.height;
        if (const Json* s = fj.find("shortBy"); s && sameSize)
            f.data.resize(f.data.size() - std::min<size_t>(f.data.size(), (size_t)s->integer()));
        f.data.insert(f.data.end(), extra.begin(), extra.end());
        f.count = (uint32_t)f.data.size();
        if (count && sameSize) f.count = (uint32_t)count->integer();
        c.frames.push_back(std::move(f));
    }
    if (c.loneBci && (c.frames.size() != 1 || !c.frames[0].bci)) return fail("a .bci file holds exactly one BCI frame");
    const Bytes out = encodeContainer(c);
    if (!writeFile(args[1], out, err)) return fail(err);
    std::printf("wrote %s: %zu frame(s), %zu bytes\n", args[1].c_str(), c.frames.size(), out.size());
    return 0;
}

struct RoundtripStats {
    size_t files = 0, frames = 0, exact = 0, failed = 0, unreadable = 0, decoderMismatch = 0;
};

void roundtripOne(const std::string& path, const Bytes& data, RoundtripStats& st, bool verbose) {
    ++st.files;
    Container c;
    std::string err;
    if (!parseContainer(data, c, err)) {
        ++st.unreadable;
        std::printf("UNREADABLE %s: %s\n", path.c_str(), err.c_str());
        return;
    }
    st.frames += c.frames.size();
    const Bytes again = encodeContainer(c);
    if (again == data) {
        ++st.exact;
    } else {
        ++st.failed;
        size_t at = 0;
        while (at < again.size() && at < data.size() && again[at] == data[at]) ++at;
        std::printf("DIFFERS %s: first difference at byte %zu (%zu vs %zu bytes)\n", path.c_str(), at, again.size(),
                    data.size());
    }
    if (c.loneBci) return;
    // Cross-check the host decoder (pc/src/fsa.cpp), which the game uses.
    const FsaFile host = parseFsa(data.data(), data.size());
    for (size_t i = 0; i < c.frames.size() && i < host.frames.size(); ++i) {
        const auto& f = c.frames[i];
        if (!f.bci) continue;
        const auto& h = host.frames[i];
        const size_t n = f.imageBytes();
        const bool same = h.index.size() == n && f.data.size() >= n && std::equal(h.index.begin(), h.index.end(), f.data.begin());
        if (!same) {
            ++st.decoderMismatch;
            if (verbose)
                std::printf("HOST-DECODER %s frame %zu (%s): host %zu bytes, tool %zu\n", path.c_str(), i, f.name.c_str(),
                            h.index.size(), n);
        }
    }
}

int fsaRoundtrip(std::vector<std::string> args) {
    AssetOptions options;
    std::string err;
    if (!takeAssetOptions(args, options, err)) return fail(err);
    const bool all = takeFlag(args, "--all");
    const bool quiet = takeFlag(args, "--quiet");
    if ((!all && args.empty()) || !rejectUnknownOptions(args)) return fail(std::string("fsa roundtrip needs FILE... or --all\n") + kFsaUsage);
    AssetSource source(options);
    RoundtripStats st;
    for (const auto& path : args) {
        auto data = source.read(path);
        if (!data) return fail("cannot read " + path);
        roundtripOne(path, *data, st, !quiet);
    }
    if (all) {
        Vfs* vfs = source.vfs();
        if (!vfs) return fail(source.error());
        for (const auto& path : vfs->list()) {
            if (!endsWith(lower(path), ".fsa")) continue;
            auto data = vfs->read(path);
            if (!data) {
                ++st.unreadable;
                std::printf("UNREADABLE %s\n", path.c_str());
                continue;
            }
            roundtripOne(path, *data, st, !quiet);
        }
    }
    std::printf("%zu file(s), %zu frame(s): %zu byte-exact, %zu differ, %zu unreadable; %zu frame(s) differ from the host decoder\n",
                st.files, st.frames, st.exact, st.failed, st.unreadable, st.decoderMismatch);
    return st.failed || st.unreadable ? 1 : 0;
}

}  // namespace

int cmdFsa(std::vector<std::string> args) {
    if (args.empty()) {
        std::fputs(kFsaUsage, stderr);
        return 1;
    }
    const std::string action = args[0];
    args.erase(args.begin());
    if (action == "info") return fsaInfo(args);
    if (action == "export") return fsaExport(args);
    if (action == "import") return fsaImport(args);
    if (action == "roundtrip") return fsaRoundtrip(args);
    return fail("unknown fsa action '" + action + "'\n" + kFsaUsage);
}

}  // namespace ss
