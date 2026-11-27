#include "palette.hpp"

#include <cstdio>
#include <cstdlib>

namespace ss {

namespace {

const char* kPaletteUsage =
    "usage:\n"
    "  ss_assets palette export OUTDIR [--colours PATH]\n"
    "      authoring.gpl/.ase      the role template used by retail indexed PNGs\n"
    "      schemes.json            every scheme's roles as 0-255 RGB, plus named colours\n"
    "      schemes/<N>/<role>.gpl/.ase  16-entry runtime ramp for each fill/outline pair\n"
    "  ss_assets palette show N [--pair ROLE] [--colours PATH]\n"
    "PATH defaults to Platformer/colours.dat from the archives.\n";

std::vector<Rgba8> toVector(const Palette16& p) { return std::vector<Rgba8>(p.begin(), p.end()); }

Json rgbJson(const Rgbf& c) {
    const auto b = colourBytes(c);
    Json a = Json::array();
    for (uint8_t v : b) a.push(Json::of((int)v));
    return a;
}

int paletteExport(std::vector<std::string> args) {
    AssetOptions options;
    std::string err;
    if (!takeAssetOptions(args, options, err)) return fail(err);
    const std::string colours = takeOption(args, "--colours").value_or("Platformer/colours.dat");
    if (args.size() != 1 || !rejectUnknownOptions(args)) return fail(std::string("palette export needs OUTDIR\n") + kPaletteUsage);
    AssetSource source(options);
    ColourTable table;
    if (!loadColours(source, colours, table, err)) return fail(err);
    const fs::path out = args[0];
    const auto authoring = toVector(authoringPalette());
    if (!writeFile(out / "authoring.gpl", gplPalette("Sound Shapes roles (authoring)", authoring), err) ||
        !writeFile(out / "authoring.ase", asePalette(authoring), err))
        return fail(err);
    Json schemes = Json::object();
    size_t files = 2;
    for (const auto& [id, roles] : table.schemes) {
        Json sj = Json::object();
        for (const auto& [name, c] : roles) sj.set(name, rgbJson(c));
        schemes.set(std::to_string(id), std::move(sj));
        for (const auto& pair : table.pairs(id)) {
            const auto ramp = toVector(rampPalette(colourBytes(*table.role(id, pair + "_fill")),
                                                   colourBytes(*table.role(id, pair + "_out"))));
            const fs::path base = out / "schemes" / std::to_string(id) / pair;
            if (!writeFile(base.string() + ".gpl", gplPalette("scheme " + std::to_string(id) + " " + pair, ramp), err) ||
                !writeFile(base.string() + ".ase", asePalette(ramp), err))
                return fail(err);
            files += 2;
        }
    }
    Json named = Json::object();
    for (const auto& [name, c] : table.named) named.set(name, rgbJson(c));
    Json index = Json::object();
    index.set("format", Json::of("ss_assets.schemes"));
    index.set("version", Json::of(1));
    index.set("source", Json::of(colours));
    index.set("schemes", std::move(schemes));
    index.set("named", std::move(named));
    if (!writeFile(out / "schemes.json", dumpJson(index), err)) return fail(err);
    std::printf("exported %zu scheme(s), %zu named colour(s), %zu palette file(s) to %s\n", table.schemes.size(),
                table.named.size(), files + 1, out.c_str());
    return 0;
}

int paletteShow(std::vector<std::string> args) {
    AssetOptions options;
    std::string err;
    if (!takeAssetOptions(args, options, err)) return fail(err);
    const std::string colours = takeOption(args, "--colours").value_or("Platformer/colours.dat");
    const auto pair = takeOption(args, "--pair");
    if (args.size() != 1 || !rejectUnknownOptions(args)) return fail(std::string("palette show needs N\n") + kPaletteUsage);
    AssetSource source(options);
    ColourTable table;
    if (!loadColours(source, colours, table, err)) return fail(err);
    const int id = std::atoi(args[0].c_str());
    if (!table.schemes.count(id)) return fail("no scheme " + args[0]);
    for (const auto& name : table.pairs(id)) {
        if (pair && name != *pair) continue;
        const auto ramp = rampPalette(colourBytes(*table.role(id, name + "_fill")), colourBytes(*table.role(id, name + "_out")));
        std::printf("%-20s", name.c_str());
        for (const auto& c : ramp) std::printf(" %02x%02x%02x/%02x", c[0], c[1], c[2], c[3]);
        std::printf("\n");
    }
    return 0;
}

}  // namespace

int cmdPalette(std::vector<std::string> args) {
    if (args.empty()) {
        std::fputs(kPaletteUsage, stderr);
        return 1;
    }
    const std::string action = args[0];
    args.erase(args.begin());
    if (action == "export") return paletteExport(args);
    if (action == "show") return paletteShow(args);
    return fail("unknown palette action '" + action + "'\n" + kPaletteUsage);
}

}  // namespace ss
