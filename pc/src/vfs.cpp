#include "vfs.hpp"

#include <algorithm>
#include <cctype>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <unordered_set>
#include <iterator>
#include <system_error>
#include <utility>
#include <zlib.h>

namespace {

uint32_t be32(const uint8_t* p) {
    return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
}

uint64_t beN(const uint8_t* p, int n) {
    uint64_t v = 0;
    for (int i = 0; i < n; ++i) v = (v << 8) | p[i];
    return v;
}

std::string lowerCopy(std::string_view s) {
    std::string o(s);
    for (char& c : o) {
        if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a');
        if (c == '\\') c = '/';
    }
    return o;
}

std::string normalize(std::string_view path) {
    std::string o;
    o.reserve(path.size());
    for (char c : path) {
        char n = c == '\\' ? '/' : c;
        if (n == '/' && !o.empty() && o.back() == '/') continue;
        o.push_back(n);
    }
    while (!o.empty() && o.front() == '/') o.erase(o.begin());
    return o;
}

std::optional<std::filesystem::path> directoryFile(const std::string& root, const std::string& path) {
    namespace fs = std::filesystem;
    std::error_code ec;
    fs::path exact = fs::path(root) / path;
    if (fs::exists(exact, ec) || ec) return exact;
    fs::path resolved(root);
    for (const auto& part : fs::path(path)) {
        const auto next = resolved / part;
        if (fs::exists(next, ec) || ec) {
            resolved = next;
            continue;
        }
        bool found = false;
        for (fs::directory_iterator it(resolved, ec), end; !ec && it != end; it.increment(ec)) {
            if (lowerCopy(it->path().filename().string()) == lowerCopy(part.string())) {
                resolved = it->path();
                found = true;
                break;
            }
        }
        if (ec) return exact;
        if (!found) return std::nullopt;
    }
    return resolved;
}

bool inflateZlib(const uint8_t* data, size_t size, std::vector<uint8_t>& out) {
    if (size < 2) return false;
    if ((data[0] & 15) != 8 || (data[0] >> 4) > 7 ||
        ((unsigned)data[0] * 256 + data[1]) % 31 != 0)
        return false;
    z_stream strm{};
    strm.next_in = const_cast<Bytef*>(reinterpret_cast<const Bytef*>(data));
    strm.avail_in = (uInt)size;
    if (inflateInit(&strm) != Z_OK) return false;
    std::vector<uint8_t> buf(size * 4 + 64);
    int rc;
    do {
        if (strm.total_out >= buf.size()) buf.resize(buf.size() * 2);
        strm.next_out = buf.data() + strm.total_out;
        strm.avail_out = (uInt)(buf.size() - strm.total_out);
        rc = inflate(&strm, Z_NO_FLUSH);
    } while (rc == Z_OK);
    inflateEnd(&strm);
    if (rc != Z_STREAM_END) return false;
    buf.resize(strm.total_out);
    out.insert(out.end(), buf.begin(), buf.end());
    return true;
}

} // namespace

bool Vfs::mountPsarc(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) return false;
    uint8_t hdr[32];
    in.read(reinterpret_cast<char*>(hdr), 32);
    if (!in || std::memcmp(hdr, "PSAR", 4) != 0) return false;
    const uint32_t tocLen = be32(hdr + 12);
    const uint32_t entrySize = be32(hdr + 16);
    const uint32_t nfiles = be32(hdr + 20);
    Archive archive;
    archive.path = path;
    archive.blockSize = be32(hdr + 24);
    if (entrySize < 30 || nfiles == 0 || archive.blockSize == 0) return false;
    const uint64_t blockTableOff = 32 + uint64_t(nfiles) * entrySize;
    in.seekg(0, std::ios::end);
    const auto fileSize = in.tellg();
    if (fileSize < 0 || blockTableOff > tocLen || tocLen > uint64_t(fileSize)) return false;
    in.seekg(32);

    std::vector<uint8_t> toc(size_t(nfiles) * entrySize);
    in.read(reinterpret_cast<char*>(toc.data()), (std::streamsize)toc.size());
    if (!in) return false;

    archive.entries.reserve(nfiles);
    for (uint32_t i = 0; i < nfiles; ++i) {
        const uint8_t* e = toc.data() + i * entrySize;
        Entry ent;
        ent.blockIndex = be32(e + 16);
        ent.uncompressed = beN(e + 20, 5);
        ent.offset = beN(e + 25, 5);
        if (ent.offset > uint64_t(fileSize)) return false;
        archive.entries.push_back(ent);
    }

    const uint32_t blockBytes = tocLen - blockTableOff;
    if (blockBytes % 2 != 0) return false;
    std::vector<uint8_t> btab(blockBytes);
    in.read(reinterpret_cast<char*>(btab.data()), (std::streamsize)btab.size());
    if (!in) return false;
    archive.blockSizes.resize(btab.size() / 2);
    for (size_t i = 0; i < archive.blockSizes.size(); ++i)
        archive.blockSizes[i] = (uint16_t)((btab[i * 2] << 8) | btab[i * 2 + 1]);

    auto manifest = readEntry(archive, 0);
    if (!manifest) return false;
    std::string text(manifest->begin(), manifest->end());
    std::string line;
    size_t idx = 1;
    for (size_t i = 0; i <= text.size(); ++i) {
        if (i == text.size() || text[i] == '\n') {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            if (!line.empty()) {
                if (idx >= archive.entries.size()) return false;
                const auto normalized = normalize(line);
                archive.paths.push_back(normalized);
                archive.byLower[lowerCopy(normalized)] = idx++;
            }
            line.clear();
        } else {
            line.push_back(text[i]);
        }
    }
    if (archive.paths.empty() || idx != archive.entries.size()) return false;
    archives_.push_back(std::move(archive));
    return true;
}

std::string Vfs::nativeFileRoot() const {
    if (!directories_.empty()) return directories_.back();
    if (!archives_.empty()) {
        const auto parent = std::filesystem::path(archives_.front().path).parent_path();
        return parent.empty() ? "." : parent.string();
    }
    return ".";
}

bool Vfs::mountDirectory(const std::string& dir) {
    std::error_code ec;
    if (!std::filesystem::is_directory(dir, ec)) return false;
    directories_.push_back(dir);
    return true;
}

bool Vfs::mountCommunityLevels(const std::string& dir) {
    std::error_code ec;
    if (!std::filesystem::is_directory(dir, ec)) return false;
    communityDirectory_ = dir;
    return true;
}

std::optional<std::string> Vfs::communityFilename(std::string_view path) const {
    constexpr std::string_view prefix = "__community_levels/";
    if (communityDirectory_.empty() || !path.starts_with(prefix)) return std::nullopt;
    std::string name(path.substr(prefix.size()));
    if (name.empty() || name == "." || name == ".." ||
        name.find('/') != std::string::npos || name.find('\\') != std::string::npos)
        return std::nullopt;
    const std::string lower = lowerCopy(name);
    if (lower.ends_with(".json.z")) {
        name.resize(name.size() - 7);
        if (name.empty() || name == "." || name == "..") return std::nullopt;
        return name + ".ZSN";
    }
    // Pre-JSON levels were saved as compressed GameMonkey XML; the PS3 save
    // naming maps ".xml.z" to ".ZML" just as ".json.z" maps to ".ZSN".
    if (lower.ends_with(".xml.z")) {
        name.resize(name.size() - 6);
        if (name.empty() || name == "." || name == "..") return std::nullopt;
        return name + ".ZML";
    }
    if (lower.ends_with(".jef") || lower.ends_with(".png")) return name;
    return std::nullopt;
}

bool Vfs::discoverPatchArchives(const std::string& base, std::vector<std::string>& patches,
                                std::string& error) {
    patches.clear();
    error.clear();
    auto dir = std::filesystem::path(base).parent_path();
    if (dir.empty()) dir = ".";
    // PS3 updates add patch_data001, patch_data002, ...; each later patch
    // overrides earlier ones. Scanning the directory avoids a fixed limit.
    constexpr std::string_view prefix = "patch_data", suffix = ".psarc";
    // Patch numbers are kept as digit strings without leading zeros so any
    // length sorts numerically without overflow.
    std::vector<std::pair<std::string, std::filesystem::path>> found;
    std::error_code ec;
    std::filesystem::directory_iterator it(dir, ec), end;
    for (; !ec && it != end; it.increment(ec)) {
        const std::string name = lowerCopy(it->path().filename().string());
        if (name.size() <= prefix.size() + suffix.size() || !name.starts_with(prefix) ||
            !name.ends_with(suffix))
            continue;
        const std::string digits = name.substr(prefix.size(), name.size() - prefix.size() - suffix.size());
        if (!std::all_of(digits.begin(), digits.end(), [](unsigned char c) { return std::isdigit(c); }))
            continue;
        std::error_code fileEc;
        if (!it->is_regular_file(fileEc)) continue;
        const size_t significant = std::min(digits.find_first_not_of('0'), digits.size() - 1);
        found.emplace_back(digits.substr(significant), it->path());
    }
    if (ec) {
        error = "failed to inspect patch archives in: " + dir.string();
        return false;
    }
    std::sort(found.begin(), found.end(), [](const auto& a, const auto& b) {
        if (a.first.size() != b.first.size()) return a.first.size() < b.first.size();
        if (a.first != b.first) return a.first < b.first;
        return a.second < b.second;
    });
    for (auto& [number, path] : found) patches.push_back(path.string());
    return true;
}

bool Vfs::mountAssets(const std::string& base, const std::vector<std::string>& patches,
                      const std::vector<std::string>& directories, bool discoverPatch, std::string& error) {
    Vfs mounted;
    auto mount = [&](const std::string& path) {
        if (mounted.mountPsarc(path)) return true;
        error = "failed to mount PSARC: " + path;
        return false;
    };
    error.clear();
    if (!mount(base)) return false;
    if (patches.empty() && discoverPatch) {
        std::vector<std::string> discovered;
        if (!discoverPatchArchives(base, discovered, error)) return false;
        for (const auto& patch : discovered)
            if (!mount(patch)) return false;
    }
    for (const auto& patch : patches)
        if (!mount(patch)) return false;
    for (const auto& dir : directories) {
        if (!mounted.mountDirectory(dir)) {
            error = "failed to mount asset directory: " + dir;
            return false;
        }
    }
    *this = std::move(mounted);
    return true;
}

std::optional<std::vector<uint8_t>> Vfs::readEntry(const Archive& archive, size_t index) {
    std::vector<uint8_t> out;
    if (index >= archive.entries.size()) return std::nullopt;
    const Entry& ent = archive.entries[index];
    std::ifstream in(archive.path, std::ios::binary);
    if (!in) return std::nullopt;
    in.seekg((std::streamoff)ent.offset);
    size_t bi = ent.blockIndex;
    const size_t blockEnd = index + 1 < archive.entries.size() ?
        archive.entries[index + 1].blockIndex : archive.blockSizes.size();
    int blocksRead = 0;
    bool lastWasZlib = false;
    while (out.size() < ent.uncompressed && bi < blockEnd) {
        if (bi >= archive.blockSizes.size()) return std::nullopt;
        uint16_t csz = archive.blockSizes[bi++];
        const size_t toRead = csz == 0 ? archive.blockSize : csz;
        std::vector<uint8_t> chunk(toRead);
        in.read(reinterpret_cast<char*>(chunk.data()), (std::streamsize)toRead);
        if (!in) return std::nullopt;
        ++blocksRead;
        std::vector<uint8_t> inflated;
        if (csz != 0 && inflateZlib(chunk.data(), chunk.size(), inflated)) {
            out.insert(out.end(), inflated.begin(), inflated.end());
            lastWasZlib = true;
        } else {
            out.insert(out.end(), chunk.begin(), chunk.end());
            lastWasZlib = false;
        }
    }
    if (out.size() < ent.uncompressed && !(blocksRead == 1 && lastWasZlib)) return std::nullopt;
    // A one-block zlib member is the whole file. Some TOC lengths store that
    // block's compressed size instead, so trimming would cut the payload.
    if (out.size() > ent.uncompressed && !(blocksRead == 1 && lastWasZlib)) out.resize((size_t)ent.uncompressed);
    return out;
}

bool Vfs::exists(std::string_view path) const {
    const std::string norm = normalize(path);
    if (!communityDirectory_.empty() && norm.starts_with("__community_levels/")) {
        const auto name = communityFilename(norm);
        if (!name) return false;
        const auto file = directoryFile(communityDirectory_, *name);
        std::error_code ec;
        return file && std::filesystem::is_regular_file(*file, ec);
    }
    for (auto dir = directories_.rbegin(); dir != directories_.rend(); ++dir) {
        const auto file = directoryFile(*dir, norm);
        if (file) {
            std::error_code ec;
            return std::filesystem::is_regular_file(*file, ec);
        }
    }
    const auto key = lowerCopy(norm);
    for (auto archive = archives_.rbegin(); archive != archives_.rend(); ++archive)
        if (archive->byLower.contains(key)) return true;
    return false;
}

std::optional<std::vector<uint8_t>> Vfs::read(std::string_view path) const {
    const std::string norm = normalize(path);
    if (!communityDirectory_.empty() && norm.starts_with("__community_levels/")) {
        const auto name = communityFilename(norm);
        if (!name) return std::nullopt;
        const auto file = directoryFile(communityDirectory_, *name);
        if (!file) return std::nullopt;
        std::error_code ec;
        if (!std::filesystem::is_regular_file(*file, ec)) return std::nullopt;
        std::ifstream in(*file, std::ios::binary);
        if (!in) return std::nullopt;
        std::vector<uint8_t> bytes(std::istreambuf_iterator<char>(in), {});
        return in.bad() ? std::nullopt : std::optional(std::move(bytes));
    }
    for (auto dir = directories_.rbegin(); dir != directories_.rend(); ++dir) {
        const auto file = directoryFile(*dir, norm);
        if (!file) continue;
        std::error_code ec;
        if (!std::filesystem::is_regular_file(*file, ec)) return std::nullopt;
        std::ifstream in(*file, std::ios::binary);
        if (!in) return std::nullopt;
        std::vector<uint8_t> bytes(std::istreambuf_iterator<char>(in), {});
        return in.bad() ? std::nullopt : std::optional(std::move(bytes));
    }
    return readArchive(norm);
}

std::optional<std::vector<uint8_t>> Vfs::readArchive(std::string_view path) const {
    const auto key = lowerCopy(normalize(path));
    for (auto archive = archives_.rbegin(); archive != archives_.rend(); ++archive) {
        const auto it = archive->byLower.find(key);
        if (it != archive->byLower.end()) return readEntry(*archive, it->second);
    }
    return std::nullopt;
}

std::optional<std::string> Vfs::readText(std::string_view path) const {
    auto b = read(path);
    if (!b) return std::nullopt;
    const std::string norm = normalize(path);
    const bool community = !communityDirectory_.empty() &&
                           norm.starts_with("__community_levels/") &&
                           lowerCopy(norm).ends_with(".json.z");
    if (community || (lowerCopy(path).ends_with(".z") && b->size() >= 2 && (*b)[0] == 0x78)) {
        std::vector<uint8_t> inflated;
        if (!inflateZlib(b->data(), b->size(), inflated)) return std::nullopt;
        b = std::move(inflated);
    }
    return std::string(b->begin(), b->end());
}

std::optional<std::string> Vfs::readScript(std::string_view path) const {
    const std::string norm = normalize(path);
    const std::string key = lowerCopy(norm);
    if (key.starts_with("platformer/") && key.ends_with(".gm")) {
        for (const char* prefix : {"PS4_", "PS3_"})
            if (auto text = readText(prefix + norm)) return text;
    }
    return readText(norm);
}

std::vector<std::string> Vfs::list() const {
    std::vector<std::string> paths;
    std::unordered_set<std::string> seen;
    auto append = [&](const std::string& path) {
        if (seen.insert(lowerCopy(path)).second) paths.push_back(path);
    };
    for (auto dir = directories_.rbegin(); dir != directories_.rend(); ++dir) {
        std::vector<std::string> files;
        std::error_code ec;
        for (std::filesystem::recursive_directory_iterator it(*dir, ec), end; !ec && it != end; it.increment(ec)) {
            if (it->is_regular_file(ec))
                files.push_back(it->path().lexically_relative(*dir).generic_string());
        }
        std::sort(files.begin(), files.end());
        for (const auto& file : files) append(file);
    }
    for (auto archive = archives_.rbegin(); archive != archives_.rend(); ++archive)
        for (const auto& path : archive->paths) append(path);
    return paths;
}

std::vector<std::string> Vfs::listDirectory(std::string_view directory) const {
    std::string prefix = lowerCopy(normalize(directory));
    while (!prefix.empty() && prefix.back() == '/') prefix.pop_back();
    if (!prefix.empty()) prefix += '/';
    std::vector<std::string> paths;
    for (const auto& path : list()) {
        const std::string key = lowerCopy(path);
        if (key.starts_with(prefix) && key.size() > prefix.size() &&
            key.find('/', prefix.size()) == std::string::npos)
            paths.push_back(path);
    }
    return paths;
}
