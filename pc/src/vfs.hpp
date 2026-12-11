#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

// Directory mounts override PSARC mounts; within each kind, the last mount wins.
class Vfs {
public:
    bool mountPsarc(const std::string& path);
    bool mountDirectory(const std::string& dir);
    bool mountCommunityLevels(const std::string& dir);
    bool mountAssets(const std::string& base, const std::vector<std::string>& patches,
                     const std::vector<std::string>& directories, bool discoverPatch, std::string& error);
    // Finds patch_data<N>.psarc beside the base archive, in ascending N order.
    static bool discoverPatchArchives(const std::string& base, std::vector<std::string>& patches,
                                      std::string& error);

    bool exists(std::string_view path) const;
    std::optional<std::vector<uint8_t>> read(std::string_view path) const;
    // Reads from the mounted archives only, ignoring directory overrides.
    std::optional<std::vector<uint8_t>> readArchive(std::string_view path) const;
    // Text .z assets may retain a file-level zlib stream after archive decoding.
    std::optional<std::string> readText(std::string_view path) const;
    std::optional<std::string> readScript(std::string_view path) const;
    std::vector<std::string> list() const;
    std::vector<std::string> listDirectory(std::string_view directory) const;
    std::string nativeFileRoot() const;

private:
    struct Entry {
        uint32_t blockIndex = 0;
        uint64_t uncompressed = 0;
        uint64_t offset = 0;
    };

    struct Archive {
        std::string path;
        uint32_t blockSize = 65536;
        std::vector<Entry> entries;
        std::vector<uint16_t> blockSizes;
        std::unordered_map<std::string, size_t> byLower;
        std::vector<std::string> paths;
    };

    static std::optional<std::vector<uint8_t>> readEntry(const Archive& archive, size_t index);
    std::optional<std::string> communityFilename(std::string_view path) const;

    std::vector<Archive> archives_;
    std::vector<std::string> directories_;
    std::string communityDirectory_;
};
