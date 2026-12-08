// Generates PC-host instrument packs in an --assets overlay directory.
// See pc/docs/formats/instrument-pack.md for the contract implemented here.
#include "audio_io.hpp"
#include "common.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <regex>
#include <set>
#include <system_error>

namespace ss {

namespace {

const char* kInstrumentUsage =
    "usage:\n"
    "  ss_assets instrument new OVERLAY NAME --kind KIND --samples PATH... [options]\n"
    "      KIND: bass kick snare percussion shortmelody longmelody textural chord\n"
    "      PATH: a folder of <Note>[s]<Octave>V<Vel>.wav files, or such files;\n"
    "            a single file of any name with --root NOTE (for example C4).\n"
    "    --label TEXT       toolbox label (default NAME)\n"
    "    --section TEXT     toolbox section on the Notes page (default \"Mod Sounds\")\n"
    "    --musician TEXT    optional \"Music by\" line for the section\n"
    "    --icon PNG         toolbox icon, any size (default: the Hills<Kind> retail icon)\n"
    "    --mixer-from TYPE  copy mixer.dat settings of TYPE (default Platformer_EntityPacks_Hills<Kind>)\n"
    "    --volume V         override min/max volume (0..1)\n"
    "    --gate STEPS       override gate length in sequencer steps (0 = play to the end)\n"
    "    --fixed-pitch | --pitched   drum-style C-major mapping (default: kick only)\n"
    "    --rate 44100|48000 sample rate for converted samples (default: keep 44.1/48 kHz, else 48 kHz)\n"
    "    --force            replace an existing instrument of the same NAME\n"
    "  ss_assets instrument menu OVERLAY\n"
    "      Regenerate the overlay's editor menu from its Platformer/EntityPacks/Mods/*.gm.\n"
    "  ss_assets instrument list OVERLAY\n"
    "Run the result with: gm_run --assets OVERLAY\n";

constexpr const char* kModsDir = "Platformer/EntityPacks/Mods";
constexpr const char* kMenuAdditions = "Platformer/Mods/MenuAdditions.gm";
constexpr const char* kAddedAll = "Platformer/EntityMenuContents_AddedAll.gm";
constexpr const char* kMenuMarker = "// --- ss_assets mod menu";
constexpr const char* kMenuTag = "// ss_assets-menu:";

struct Kind {
    const char* key;
    const char* base;  // Base<base>Plant.gm
    const char* soundDirName;
    bool fixedPitch;
};
const Kind kKinds[] = {
    {"bass", "Bass", "bass", false},
    {"kick", "Kick", "kick", true},
    {"snare", "Snare", "snare", false},
    {"percussion", "Percussion", "perc", false},
    {"shortmelody", "ShortMelody", "short", false},
    {"longmelody", "LongMelody", "long", false},
    {"textural", "Textural", "texture", false},
    {"chord", "Chord", "chord", false},
};

struct MixerChannel {
    int id = 0;
    double values[6] = {0, 0, 0, 0, 1, 1};  // gateSteps gateStepsRand minPan maxPan minVol maxVol
};
const char* kMixerFields[6] = {"gateSteps", "gateStepsRand", "minPan", "maxPan", "minVol", "maxVol"};

// Extracts `key="..."` attributes in order from one tag.
std::string attr(const std::string& tag, const std::string& name) {
    const std::string needle = name + "=\"";
    const size_t at = tag.find(needle);
    if (at == std::string::npos) return {};
    const size_t start = at + needle.size();
    const size_t end = tag.find('"', start);
    return end == std::string::npos ? std::string() : tag.substr(start, end - start);
}

// Reads one entity's channels from the two-level mixer.dat XML.
std::vector<MixerChannel> mixerFor(const std::string& xml, const std::string& type) {
    std::vector<MixerChannel> out;
    const std::string open = "<tableElement key=\"" + type + "\">";
    size_t pos = xml.find(open);
    if (pos == std::string::npos) return out;
    pos += open.size();
    int depth = 1;
    MixerChannel* current = nullptr;
    while (depth > 0) {
        const size_t lt = xml.find('<', pos);
        if (lt == std::string::npos) break;
        const size_t gt = xml.find('>', lt);
        if (gt == std::string::npos) break;
        const std::string tag = xml.substr(lt, gt - lt + 1);
        pos = gt + 1;
        if (startsWith(tag, "</tableElement")) {
            --depth;
            current = nullptr;
        } else if (startsWith(tag, "<tableElement")) {
            ++depth;
            const std::string key = attr(tag, "key");
            char* end = nullptr;
            const long id = std::strtol(key.c_str(), &end, 10);
            if (depth == 2 && !key.empty() && end && !*end) {
                out.push_back({});
                out.back().id = (int)id;
                current = &out.back();
            }
        } else if (startsWith(tag, "<element") && current) {
            const std::string key = attr(tag, "key");
            for (int i = 0; i < 6; ++i)
                if (key == kMixerFields[i]) current->values[i] = std::atof(attr(tag, "value").c_str());
        }
    }
    return out;
}

// Accepts <Note>[s|#]<Octave>V<Vel>, any case; returns the canonical spelling.
std::optional<std::string> canonicalSampleName(const std::string& stem) {
    static const std::regex re("^([A-Ga-g])([sS#]?)([0-7])[vV]([1-9][0-9]*)$");
    std::smatch m;
    if (!std::regex_match(stem, m, re)) return std::nullopt;
    const char note = (char)std::toupper((unsigned char)m[1].str()[0]);
    const bool sharp = m[2].length() > 0;
    if (sharp && (note == 'E' || note == 'B')) return std::nullopt;
    return std::string(1, note) + (sharp ? "s" : "") + m[3].str() + "V" + m[4].str();
}

std::optional<std::string> canonicalRoot(const std::string& root) {
    auto name = canonicalSampleName(root + "V1");
    if (!name) return std::nullopt;
    return name->substr(0, name->size() - 2);
}

bool validName(const std::string& s) {
    if (s.empty() || !std::isalpha((unsigned char)s[0])) return false;
    return std::all_of(s.begin(), s.end(), [](unsigned char c) { return std::isalnum(c); });
}

// GameMonkey string literal contents.
bool validText(const std::string& s) {
    return !s.empty() && std::none_of(s.begin(), s.end(), [](unsigned char c) {
        return c == '"' || c == '\\' || c < 0x20;
    });
}

std::string fmt(double v) {
    char buf[32];
    std::snprintf(buf, sizeof buf, "%.6f", v);
    return buf;
}

Image toRgba(const Image& in) {
    if (!in.indexed) return in;
    Image out;
    out.width = in.width;
    out.height = in.height;
    out.pixels.resize((size_t)in.width * in.height * 4);
    for (size_t i = 0; i < (size_t)in.width * in.height; ++i) {
        const uint8_t idx = in.pixels[i];
        const auto c = idx < in.palette.size() ? in.palette[idx] : std::array<uint8_t, 4>{0, 0, 0, 0};
        std::copy(c.begin(), c.end(), out.pixels.begin() + i * 4);
    }
    return out;
}

// Area-weighted resize with premultiplied alpha.
Image resizeRgba(const Image& src, int w, int h) {
    Image out;
    out.width = w;
    out.height = h;
    out.pixels.assign((size_t)w * h * 4, 0);
    const double sx = (double)src.width / w, sy = (double)src.height / h;
    for (int y = 0; y < h; ++y) {
        const double y0 = y * sy, y1 = (y + 1) * sy;
        for (int x = 0; x < w; ++x) {
            const double x0 = x * sx, x1 = (x + 1) * sx;
            double acc[4] = {0, 0, 0, 0}, area = 0;
            for (int py = (int)y0; py < std::min(src.height, (int)std::ceil(y1)); ++py) {
                const double wy = std::min<double>(py + 1, y1) - std::max<double>(py, y0);
                for (int px = (int)x0; px < std::min(src.width, (int)std::ceil(x1)); ++px) {
                    const double wgt = wy * (std::min<double>(px + 1, x1) - std::max<double>(px, x0));
                    if (wgt <= 0) continue;
                    const uint8_t* p = &src.pixels[((size_t)py * src.width + px) * 4];
                    const double a = p[3] / 255.0;
                    for (int c = 0; c < 3; ++c) acc[c] += p[c] * a * wgt;
                    acc[3] += a * wgt;
                    area += wgt;
                }
            }
            uint8_t* d = &out.pixels[((size_t)y * w + x) * 4];
            if (area <= 0 || acc[3] <= 0) continue;
            for (int c = 0; c < 3; ++c) d[c] = (uint8_t)std::lround(std::clamp(acc[c] / acc[3], 0.0, 255.0));
            d[3] = (uint8_t)std::lround(std::clamp(acc[3] / area * 255.0, 0.0, 255.0));
        }
    }
    return out;
}

std::string modTypeName(const std::string& name) { return "Platformer_EntityPacks_Mods_" + name; }

struct MenuEntry {
    std::string type, label, section, musician;
};

// Parses the generator's `// ss_assets-menu: key="value" ...` header line.
std::optional<MenuEntry> readMenuTag(const fs::path& script) {
    auto data = readFile(script);
    if (!data) return std::nullopt;
    const std::string text(data->begin(), data->end());
    const size_t at = text.find(kMenuTag);
    if (at == std::string::npos) return std::nullopt;
    const std::string line = text.substr(at, text.find('\n', at) - at);
    MenuEntry e;
    e.type = attr(line, "type");
    e.label = attr(line, "label");
    e.section = attr(line, "section");
    e.musician = attr(line, "musician");
    if (e.type.empty() || e.label.empty() || e.section.empty()) return std::nullopt;
    return e;
}

std::vector<MenuEntry> scanMods(const fs::path& overlay) {
    std::vector<MenuEntry> entries;
    std::error_code ec;
    const fs::path dir = overlay / kModsDir;
    if (!fs::is_directory(dir, ec)) return entries;
    std::vector<fs::path> scripts;
    for (const auto& e : fs::directory_iterator(dir, ec))
        if (e.is_regular_file() && e.path().extension() == ".gm") scripts.push_back(e.path());
    std::sort(scripts.begin(), scripts.end());
    for (const auto& s : scripts)
        if (auto e = readMenuTag(s)) entries.push_back(*e);
    return entries;
}

// The overlay menu file is the retail AddedAll script plus one loadScript line,
// so retail menu content is never copied into anything but the user's overlay.
int writeMenu(const fs::path& overlay, const AssetOptions& archiveOptions) {
    std::string err;
    const auto entries = scanMods(overlay);
    std::error_code ec;
    if (entries.empty()) {
        fs::remove(overlay / kMenuAdditions, ec);
        fs::remove(overlay / kAddedAll, ec);
        std::printf("no mod instruments in %s; removed the overlay menu\n", overlay.string().c_str());
        return 0;
    }
    AssetOptions noOverlay = archiveOptions;
    noOverlay.assetDirs.clear();
    AssetSource archives(noOverlay);
    auto retail = archives.readMounted(kAddedAll);
    if (!retail) return fail(std::string("cannot read retail ") + kAddedAll + ": " + archives.error());
    std::string text(retail->begin(), retail->end());
    if (const size_t at = text.find(kMenuMarker); at != std::string::npos) text.resize(at);
    if (!text.empty() && text.back() != '\n') text += '\n';
    text += std::string(kMenuMarker) + " (generated; regenerate with `ss_assets instrument menu`)\n";
    text += "GameMonkeyScript.loadScript(\"" + std::string(kMenuAdditions) + "\");\n";

    std::vector<std::string> sections;
    for (const auto& e : entries)
        if (std::find(sections.begin(), sections.end(), e.section) == sections.end()) sections.push_back(e.section);
    std::string gm =
        "// Generated by ss_assets instrument menu from Platformer/EntityPacks/Mods/*.gm.\n"
        "// Loaded at the end of the overlay's EntityMenuContents_AddedAll.gm, which has just\n"
        "// redefined the retail getEntityMenu, so re-running it never wraps twice.\n"
        "global SSMOD_RetailGetEntityMenu = getEntityMenu;\n"
        "global getEntityMenu = function() {\n"
        "    local menu = SSMOD_RetailGetEntityMenu();\n"
        "    local notes = menu.pages[0];\n";
    for (const auto& section : sections) {
        std::string musician;
        for (const auto& e : entries)
            if (e.section == section && !e.musician.empty()) musician = e.musician;
        gm += "    notes.sections[tableCount(notes.sections)] = {\n";
        gm += "        sectionName = \"" + section + "\",\n";
        gm += "        albumName = \"" + section + "\",\n";
        if (!musician.empty()) gm += "        musicianName = { _(\"Music by %1\"), \"" + musician + "\" },\n";
        gm += "        items = {\n";
        for (const auto& e : entries)
            if (e.section == section)
                gm += "            { label = \"" + e.label + "\", type = \"createEntity\", entityType = \"" + e.type +
                      "\", useMultiColourIcon = 1 },\n";
        gm += "        },\n    };\n";
    }
    gm += "    return menu;\n};\n";
    if (!writeFile(overlay / kAddedAll, text, err) || !writeFile(overlay / kMenuAdditions, gm, err)) return fail(err);
    std::printf("menu: %zu instrument(s) in %zu section(s)\n", entries.size(), sections.size());
    return 0;
}

std::string generateScript(const std::string& type, const Kind& kind, const std::string& soundDir,
                           const MenuEntry& menu, const std::string& reference,
                           const std::vector<MixerChannel>& mixer, bool fixedPitch) {
    std::string s;
    s += "// Generated by ss_assets instrument new; edit freely.\n";
    s += std::string(kMenuTag) + " type=\"" + type + "\" label=\"" + menu.label + "\" section=\"" + menu.section +
         "\"";
    if (!menu.musician.empty()) s += " musician=\"" + menu.musician + "\"";
    s += "\n\n";
    s += "GameMonkeyScript.loadScript(\"Platformer/EntityPacks/Base" + std::string(kind.base) + "Plant.gm\");\n\n";
    s += "global " + type + "_GetSoundPreview = function() {\n";
    s += "    return Platformer_EntityPacks_BaseNotePlant_GetSoundPreview({\n";
    s += "        constructor = function() {\n";
    s += "            this.setEntityType(\"" + type + "\");\n";
    s += "            this.setSoundFile(GetSoundPath() + \"" + soundDir + "\");\n";
    s += "        },\n    });\n};\n\n";
    s += "global " + type + " = function(_e) {\n";
    s += "    local retval = Platformer_EntityPacks_Base" + std::string(kind.base) + "Plant(_e);\n";
    s += "    retval.specificConstructor = function() {\n";
    s += "        this.soundFileDirName = \"" + std::string(kind.soundDirName) + "\";\n";
    s += "        this.instrumentPath = GetSoundPath() + \"" + soundDir + "\";\n";
    s += "    };\n";
    if (fixedPitch) s += "    retval.isIgnoringPitch = function() { return true; };\n";
    s += "    return retval;\n};\n\n";
    s += "// Mixer settings";
    s += reference.empty() ? ":\n" : " (from " + reference + " in Platformer/mixer.dat):\n";
    s += "// channel 0 is gameplay, 99 the editor preview; values are\n";
    s += "// gateSteps, gateStepsRand, minPan, maxPan, minVol, maxVol.\n";
    for (const auto& ch : mixer) {
        s += "ENTITYBASE_SetMixerData(MIXER_AUTO_ID_START + ENTITY_GetType(\"" + type + "\"), " +
             std::to_string(ch.id);
        for (double v : ch.values) s += ", " + fmt(v);
        s += ");\n";
    }
    if (!reference.empty()) {
        s += "\n// Count the block in the level performance meter like " + reference + ".\n";
        s += "if (?ENTITY_COSTS && ?ENTITY_COSTS[\"" + reference + "\"]) {\n";
        s += "    ENTITY_COSTS[\"" + type + "\"] = ENTITY_COSTS[\"" + reference + "\"];\n}\n";
        s += "if (?GLOBAL_ENTITY_COSTS && ?GLOBAL_ENTITY_COSTS[\"" + reference + "\"]) {\n";
        s += "    GLOBAL_ENTITY_COSTS[\"" + type + "\"] = GLOBAL_ENTITY_COSTS[\"" + reference + "\"];\n}\n";
    }
    return s;
}

int instrumentNew(std::vector<std::string> args) {
    AssetOptions options;
    std::string err;
    if (!takeAssetOptions(args, options, err)) return fail(err);
    const auto kindOpt = takeOption(args, "--kind");
    auto samples = takeOptions(args, "--samples");
    const auto rootOpt = takeOption(args, "--root");
    const auto labelOpt = takeOption(args, "--label");
    const auto sectionOpt = takeOption(args, "--section");
    const auto musicianOpt = takeOption(args, "--musician");
    const auto iconOpt = takeOption(args, "--icon");
    const auto mixerFromOpt = takeOption(args, "--mixer-from");
    const auto volumeOpt = takeOption(args, "--volume");
    const auto gateOpt = takeOption(args, "--gate");
    const auto rateOpt = takeOption(args, "--rate");
    const bool fixedFlag = takeFlag(args, "--fixed-pitch");
    const bool pitchedFlag = takeFlag(args, "--pitched");
    const bool force = takeFlag(args, "--force");
    // Further sample paths may follow --samples as plain arguments.
    while (args.size() > 2) {
        samples.push_back(args.back());
        args.pop_back();
    }
    if (args.size() != 2 || !rejectUnknownOptions(args))
        return fail(std::string("instrument new needs OVERLAY NAME\n") + kInstrumentUsage);
    const fs::path overlay = args[0];
    const std::string name = args[1];
    if (!validName(name)) return fail("NAME must be letters and digits, starting with a letter: " + name);
    if (!kindOpt) return fail(std::string("--kind is required\n") + kInstrumentUsage);
    const Kind* kind = nullptr;
    for (const auto& k : kKinds)
        if (lower(*kindOpt) == k.key) kind = &k;
    if (!kind) return fail("unknown --kind " + *kindOpt);
    if (samples.empty()) return fail("--samples is required");
    if (fixedFlag && pitchedFlag) return fail("--fixed-pitch and --pitched are exclusive");
    const bool fixedPitch = fixedFlag || (!pitchedFlag && kind->fixedPitch);
    int rate = 0;
    if (rateOpt) {
        rate = std::atoi(rateOpt->c_str());
        if (rate != 44100 && rate != 48000) return fail("--rate must be 44100 or 48000");
    }
    MenuEntry menu;
    menu.type = modTypeName(name);
    menu.label = labelOpt.value_or(name);
    menu.section = sectionOpt.value_or("Mod Sounds");
    menu.musician = musicianOpt.value_or("");
    if (!validText(menu.label) || !validText(menu.section) || (musicianOpt && !validText(menu.musician)))
        return fail("--label/--section/--musician must be non-empty without quotes, backslashes or control characters");

    // Collect sample files and their canonical names.
    std::vector<fs::path> files;
    std::error_code ec;
    for (const auto& s : samples) {
        if (fs::is_directory(s, ec)) {
            std::vector<fs::path> found;
            for (const auto& e : fs::directory_iterator(s, ec))
                if (e.is_regular_file() && lower(e.path().extension().string()) == ".wav" &&
                    e.path().filename().string()[0] != '.')
                    found.push_back(e.path());
            std::sort(found.begin(), found.end());
            files.insert(files.end(), found.begin(), found.end());
        } else if (fs::is_regular_file(s, ec)) {
            files.push_back(s);
        } else {
            return fail("no such sample file or folder: " + s);
        }
    }
    if (files.empty()) return fail("no .wav samples found");
    std::map<std::string, fs::path> named;
    if (rootOpt) {
        if (files.size() != 1) return fail("--root takes exactly one sample file");
        auto root = canonicalRoot(*rootOpt);
        if (!root) return fail("--root must be a note such as C4 or Fs3: " + *rootOpt);
        named[*root + "V1"] = files[0];
    } else {
        for (const auto& f : files) {
            auto canon = canonicalSampleName(f.stem().string());
            if (!canon)
                return fail(f.string() + ": name must be <Note>[s]<Octave>V<Vel>.wav (for example C4V1.wav, Fs2V1.wav); "
                                         "or pass one file with --root NOTE");
            if (!named.emplace(*canon, f).second) return fail("two samples map to " + *canon + ".wav");
        }
    }
    // Every root needs every velocity layer up to the highest one present.
    std::map<std::string, std::set<int>> layers;
    int maxVel = 0;
    for (const auto& [canon, path] : named) {
        const size_t v = canon.rfind('V');
        const int vel = std::atoi(canon.c_str() + v + 1);
        layers[canon.substr(0, v)].insert(vel);
        maxVel = std::max(maxVel, vel);
    }
    for (const auto& [root, vels] : layers)
        for (int v = 1; v <= maxVel; ++v)
            if (!vels.count(v))
                return fail("root " + root + " lacks velocity layer V" + std::to_string(v) +
                            " (every root needs V1..V" + std::to_string(maxVel) + ")");

    const std::string type = menu.type;
    const std::string soundDir = "multisampled/mods_" + lower(name);
    const fs::path scriptPath = overlay / kModsDir / (name + ".gm");
    const fs::path sampleDir = overlay / "Platformer/sounds" / soundDir;
    if (fs::exists(scriptPath, ec) && !force) return fail(scriptPath.string() + " exists; pass --force to replace it");

    // Convert samples before touching the overlay, so a bad input leaves it unchanged.
    std::map<std::string, Bytes> converted;
    for (const auto& [canon, path] : named) {
        auto data = readFile(path);
        if (!data) return fail("cannot read " + path.string());
        WavInfo info;
        Pcm pcm;
        if (!parseWav(data->data(), data->size(), info, &pcm, err)) return fail(path.string() + ": " + err);
        if (pcm.frames() == 0) return fail(path.string() + ": no audio");
        if (pcm.channels.size() > 2) pcm = toMono(pcm);
        const int target = rate ? rate : (pcm.rate == 44100 || pcm.rate == 48000 ? pcm.rate : 48000);
        pcm = resample(pcm, target);
        converted[canon] = encodeWav16(pcm);
        std::printf("  %s <- %s (%zu ch, %d Hz, %.3f s)\n", (canon + ".wav").c_str(), path.filename().string().c_str(),
                    pcm.channels.size(), pcm.rate, (double)pcm.frames() / pcm.rate);
    }

    // Mixer settings from a retail type, then explicit overrides.
    AssetOptions noOverlay = options;
    noOverlay.assetDirs.clear();
    AssetSource archives(noOverlay);
    const std::string reference = mixerFromOpt.value_or("Platformer_EntityPacks_Hills" + std::string(kind->base));
    std::vector<MixerChannel> mixer;
    std::string mixerRef;
    if (auto dat = archives.readMounted("Platformer/mixer.dat")) {
        mixer = mixerFor(std::string(dat->begin(), dat->end()), reference);
        if (!mixer.empty()) mixerRef = reference;
    } else if (mixerFromOpt) {
        return fail("cannot read Platformer/mixer.dat: " + archives.error());
    }
    if (mixer.empty()) {
        if (mixerFromOpt) return fail("no mixer.dat entry for " + reference);
        std::printf("note: no mixer.dat entry for %s; using volume 0.6\n", reference.c_str());
        MixerChannel ch;
        ch.values[4] = ch.values[5] = 0.6;
        mixer.push_back(ch);
    }
    if (std::none_of(mixer.begin(), mixer.end(), [](const MixerChannel& c) { return c.id == 0; })) {
        MixerChannel ch = mixer.front();
        ch.id = 0;
        mixer.insert(mixer.begin(), ch);
    }
    if (volumeOpt) {
        const double v = std::atof(volumeOpt->c_str());
        if (v < 0 || v > 1) return fail("--volume must be 0..1");
        for (auto& ch : mixer) ch.values[4] = ch.values[5] = v;
    }
    if (gateOpt) {
        const double g = std::atof(gateOpt->c_str());
        if (g < 0) return fail("--gate must be >= 0");
        for (auto& ch : mixer) ch.values[0] = g, ch.values[1] = 0;
    }

    // Icons: PS3_ (174 px) and base (87 px).
    const std::string iconRel = "images/EntityMenu/Icons/" + type + ".png";
    std::vector<std::pair<fs::path, Bytes>> icons;
    if (iconOpt) {
        auto data = readFile(*iconOpt);
        Image img;
        if (!data || !decodePng(data->data(), data->size(), img, err)) return fail(*iconOpt + ": " + err);
        img = toRgba(img);
        for (auto [prefix, size] : {std::pair<const char*, int>{"PS3_Platformer/", 174}, {"Platformer/", 87}}) {
            Bytes png;
            if (!encodePng(resizeRgba(img, size, size), png, err)) return fail(err);
            icons.emplace_back(overlay / (prefix + iconRel), std::move(png));
        }
    } else {
        const std::string refIcon = "images/EntityMenu/Icons/Platformer_EntityPacks_Hills" + std::string(kind->base) + ".png";
        for (const char* prefix : {"PS3_Platformer/", "Platformer/"})
            if (auto data = archives.readMounted(prefix + refIcon))
                icons.emplace_back(overlay / (prefix + iconRel), std::move(*data));
        if (icons.empty()) std::printf("note: no retail Hills%s icon; the toolbox shows the label\n", kind->base);
    }

    // Write: samples (replacing old ones), icons, script, menu.
    if (fs::exists(sampleDir, ec))
        for (const auto& e : fs::directory_iterator(sampleDir, ec))
            if (e.is_regular_file() && lower(e.path().extension().string()) == ".wav") fs::remove(e.path(), ec);
    for (const auto& [canon, bytes] : converted)
        if (!writeFile(sampleDir / (canon + ".wav"), bytes, err)) return fail(err);
    for (const auto& prefix : {"PS3_Platformer/", "Platformer/"}) fs::remove(overlay / (std::string(prefix) + iconRel), ec);
    for (const auto& [path, bytes] : icons)
        if (!writeFile(path, bytes, err)) return fail(err);
    if (!writeFile(scriptPath, generateScript(type, *kind, soundDir, menu, mixerRef, mixer, fixedPitch), err))
        return fail(err);
    std::printf("wrote %s (%s, %zu sample(s), %s pitch)\n", scriptPath.string().c_str(), type.c_str(),
                converted.size(), fixedPitch ? "fixed" : "scale");
    return writeMenu(overlay, options);
}

int instrumentMenu(std::vector<std::string> args) {
    AssetOptions options;
    std::string err;
    if (!takeAssetOptions(args, options, err)) return fail(err);
    if (args.size() != 1 || !rejectUnknownOptions(args))
        return fail(std::string("instrument menu needs OVERLAY\n") + kInstrumentUsage);
    return writeMenu(args[0], options);
}

int instrumentList(std::vector<std::string> args) {
    if (args.size() != 1 || !rejectUnknownOptions(args))
        return fail(std::string("instrument list needs OVERLAY\n") + kInstrumentUsage);
    for (const auto& e : scanMods(args[0]))
        std::printf("%s  label \"%s\"  section \"%s\"\n", e.type.c_str(), e.label.c_str(), e.section.c_str());
    return 0;
}

}  // namespace

int cmdInstrument(std::vector<std::string> args) {
    if (args.empty()) {
        std::fputs(kInstrumentUsage, stderr);
        return 1;
    }
    const std::string action = args[0];
    args.erase(args.begin());
    if (action == "new") return instrumentNew(args);
    if (action == "menu") return instrumentMenu(args);
    if (action == "list") return instrumentList(args);
    return fail("unknown instrument action '" + action + "'\n" + kInstrumentUsage);
}

}  // namespace ss
