#include "palette.hpp"

#include <cstdio>
#include <map>
#include <set>

namespace ss {

namespace {

const char* kLevelUsage =
    "usage:\n"
    "  ss_assets level unpack IN OUT.json [--raw]\n"
    "      Inflates a .json.z level (or reads plain JSON) and pretty-prints it;\n"
    "      --raw writes the stored JSON text unchanged.\n"
    "  ss_assets level pack IN.json OUT.json.z [--compact] [--no-validate]\n"
    "      Validates and zlib-compresses a level as the game saves it.\n"
    "  ss_assets level validate IN [--assets DIR]...\n"
    "      Checks the structure, UIDs, links, colour schemes and entity scripts.\n"
    "IN may be a disk path or an archive path such as Platformer/levels/vic2.json.z.\n";

bool loadLevelText(AssetSource& source, const std::string& path, std::string& text, std::string& err) {
    auto data = source.read(path);
    if (!data) {
        err = "cannot read " + path + (source.error().empty() ? "" : " (" + source.error() + ")");
        return false;
    }
    Bytes inflated;
    if (looksLikeZlib(data->data(), data->size())) {
        if (!zInflate(data->data(), data->size(), inflated)) {
            err = path + ": corrupt zlib stream";
            return false;
        }
        data = std::move(inflated);
    }
    text.assign(reinterpret_cast<const char*>(data->data()), data->size());
    return true;
}

// The game derives a script path from a type name: '_' → '/', plus ".gm".
std::string scriptPathForType(const std::string& type) {
    std::string path = type;
    for (auto& c : path)
        if (c == '_') c = '/';
    return path + ".gm";
}

struct Report {
    int errors = 0;
    int warnings = 0;
    void error(const std::string& m) { ++errors; std::printf("error: %s\n", m.c_str()); }
    void warn(const std::string& m) { ++warnings; std::printf("warning: %s\n", m.c_str()); }
};

void validateLevel(const Json& level, AssetSource* source, bool checkScripts, Report& r) {
    if (!level.isObject()) {
        r.error("top level is not an object");
        return;
    }
    for (const char* key : {"bpm", "screenData", "entities"})
        if (!level.find(key)) r.error(std::string("missing top-level key '") + key + "'");
    for (const char* key : {"scaleIndex", "transposeValue", "playerX", "playerY", "firstScreenX", "firstScreenY"})
        if (const Json* v = level.find(key); v && !v->isNumber()) r.error(std::string("'") + key + "' is not a number");
    if (const Json* fv = level.find("formatVersion"); fv && fv->integer() != 2)
        r.warn("formatVersion is " + fv->text + ", retail levels use 2");

    std::set<int> schemesUsed;
    if (const Json* screens = level.find("screenData")) {
        if (!screens->isArray()) r.error("screenData is not an array");
        else {
            std::set<std::pair<int64_t, int64_t>> seen;
            for (size_t i = 0; i < screens->items.size(); ++i) {
                const Json& s = screens->items[i];
                const Json* x = s.find("screenX");
                const Json* y = s.find("screenY");
                if (!x || !y) {
                    r.error("screenData[" + std::to_string(i) + "] lacks screenX/screenY");
                    continue;
                }
                if (!seen.insert({x->integer(), y->integer()}).second)
                    r.warn("screen (" + x->text + ", " + y->text + ") is listed twice");
                if (const Json* c = s.find("colourSchemeID")) schemesUsed.insert((int)c->integer());
            }
        }
    }

    std::map<int64_t, std::string> uids;
    std::set<std::string> types;
    const Json* entities = level.find("entities");
    if (entities && !entities->isArray()) r.error("entities is not an array");
    if (entities && entities->isArray()) {
        for (size_t i = 0; i < entities->items.size(); ++i) {
            const Json& e = entities->items[i];
            const std::string where = "entities[" + std::to_string(i) + "]";
            const Json* type = e.find("entType");
            const Json* uid = e.find("uid");
            if (!type || !type->isString() || type->text.empty()) { r.error(where + " has no entType"); continue; }
            if (!uid || !uid->isNumber()) { r.error(where + " (" + type->text + ") has no numeric uid"); continue; }
            if (!e.find("posX") || !e.find("posY")) r.error(where + " (" + type->text + ") lacks posX/posY");
            if (!uids.emplace(uid->integer(), type->text).second)
                r.warn(where + " reuses uid " + uid->text + " (three retail Trophy levels also do this)");
            types.insert(type->text);
        }
        for (const Json& e : entities->items) {
            const Json* uid = e.find("uid");
            const Json* parent = e.find("parentEntity");
            if (parent && parent->isNumber() && parent->integer() >= 0 && !uids.count(parent->integer()))
                r.error("uid " + (uid ? uid->text : "?") + " names missing parentEntity " + parent->text);
            if (const Json* kids = e.find("childEntityList"); kids && kids->isArray())
                for (const Json& k : kids->items)
                    if (const Json* id = k.find("id"); id && id->isNumber() && !uids.count(id->integer()))
                        r.error("uid " + (uid ? uid->text : "?") + " lists missing child " + id->text);
        }
    }

    if (const Json* used = level.find("entityTypesUsed"); used && used->isArray()) {
        std::set<std::string> listed;
        for (const Json& t : used->items) listed.insert(t.str());
        for (const auto& t : types)
            if (!listed.count(t)) r.warn("entityTypesUsed omits " + t + " (informational; the game ignores this list)");
    }

    if (!source) return;
    ColourTable table;
    std::string err;
    if (!schemesUsed.empty()) {
        if (!loadColours(*source, "Platformer/colours.dat", table, err)) r.warn("colour schemes not checked: " + err);
        else
            for (int id : schemesUsed)
                if (!table.schemes.count(id)) r.error("colourSchemeID " + std::to_string(id) + " is not in colours.dat");
    }
    if (checkScripts) {
        for (const auto& t : types)
            if (!source->existsMounted(scriptPathForType(t)))
                r.warn(t + ": no " + scriptPathForType(t) + " in the archives or overlays (it must be defined by another script)");
    }
}

int levelUnpack(std::vector<std::string> args) {
    AssetOptions options;
    std::string err;
    if (!takeAssetOptions(args, options, err)) return fail(err);
    const bool raw = takeFlag(args, "--raw");
    if (args.size() != 2 || !rejectUnknownOptions(args)) return fail(std::string("level unpack needs IN OUT\n") + kLevelUsage);
    AssetSource source(options);
    std::string text;
    if (!loadLevelText(source, args[0], text, err)) return fail(err);
    if (!raw) {
        Json level;
        if (!parseJson(text, level, err)) return fail(args[0] + ": " + err);
        text = dumpJson(level, 4);
    }
    if (!writeFile(args[1], text, err)) return fail(err);
    std::printf("wrote %s (%zu bytes)\n", args[1].c_str(), text.size());
    return 0;
}

int levelPack(std::vector<std::string> args) {
    const bool compact = takeFlag(args, "--compact");
    const bool noValidate = takeFlag(args, "--no-validate");
    if (args.size() != 2 || !rejectUnknownOptions(args)) return fail(std::string("level pack needs IN OUT\n") + kLevelUsage);
    auto data = readFile(args[0]);
    if (!data) return fail("cannot read " + args[0]);
    Json level;
    std::string err;
    if (!parseJson(std::string_view(reinterpret_cast<const char*>(data->data()), data->size()), level, err))
        return fail(args[0] + ": " + err);
    if (!noValidate) {
        Report r;
        validateLevel(level, nullptr, false, r);
        if (r.errors) return fail(std::to_string(r.errors) + " error(s); fix them or pass --no-validate");
    }
    const std::string text = dumpJson(level, compact ? 0 : 4);
    const Bytes packed = zDeflate(reinterpret_cast<const uint8_t*>(text.data()), text.size(), 9);
    if (packed.empty()) return fail("compression failed");
    if (!writeFile(args[1], packed, err)) return fail(err);
    std::printf("wrote %s (%zu bytes, %zu uncompressed)\n", args[1].c_str(), packed.size(), text.size());
    return 0;
}

int levelValidate(std::vector<std::string> args) {
    AssetOptions options;
    std::string err;
    if (!takeAssetOptions(args, options, err)) return fail(err);
    const bool noScripts = takeFlag(args, "--no-scripts");
    if (args.size() != 1 || !rejectUnknownOptions(args)) return fail(std::string("level validate needs IN\n") + kLevelUsage);
    AssetSource source(options);
    std::string text;
    if (!loadLevelText(source, args[0], text, err)) return fail(err);
    Json level;
    if (!parseJson(text, level, err)) return fail(args[0] + ": " + err);
    Report r;
    const bool haveArchive = source.vfs() != nullptr;
    if (!haveArchive) std::printf("note: %s; archive checks skipped\n", source.error().c_str());
    validateLevel(level, haveArchive ? &source : nullptr, !noScripts, r);
    const Json* entities = level.find("entities");
    std::printf("%s: %zu entities, %d error(s), %d warning(s)\n", args[0].c_str(),
                entities && entities->isArray() ? entities->items.size() : 0, r.errors, r.warnings);
    return r.errors ? 1 : 0;
}

}  // namespace

int cmdLevel(std::vector<std::string> args) {
    if (args.empty()) {
        std::fputs(kLevelUsage, stderr);
        return 1;
    }
    const std::string action = args[0];
    args.erase(args.begin());
    if (action == "unpack") return levelUnpack(args);
    if (action == "pack") return levelPack(args);
    if (action == "validate") return levelValidate(args);
    return fail("unknown level action '" + action + "'\n" + kLevelUsage);
}

}  // namespace ss
