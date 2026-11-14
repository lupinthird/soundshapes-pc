#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

// Reads the PS3 package filesystem. game_data.psarc is a zlib PSARC v1.4
// archive; an optional extracted directory overrides individual paths.
class Vfs {
public:
    bool mountPsarc(const std::string& path);
    void mountDirectory(const std::string& dir);

    bool exists(std::string_view path) const;
    std::optional<std::vector<uint8_t>> read(std::string_view path) const;
    // Text .z assets may retain a file-level zlib stream after archive decoding.
    std::optional<std::string> readText(std::string_view path) const;
    std::vector<std::string> list() const;

private:
    struct Entry {
        uint32_t blockIndex = 0;
        uint64_t uncompressed = 0;
        uint64_t offset = 0;
    };

    std::vector<uint8_t> readEntry(size_t index) const;

    std::string psarcPath_;
    uint32_t blockSize_ = 65536;
    std::vector<Entry> entries_;
    std::vector<uint16_t> blockSizes_;
    std::unordered_map<std::string, size_t> byLower_;
    std::vector<std::string> paths_;
    std::string dirRoot_;
};
