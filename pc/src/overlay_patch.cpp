#include "overlay_patch.hpp"

#include "vfs.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <map>
#include <optional>
#include <sstream>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

namespace overlay_patch {
namespace {

constexpr std::array<uint32_t, 64> kSha256Round = {
    0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
    0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
    0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
    0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
    0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
    0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
    0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
    0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2};

uint32_t rotr(uint32_t x, int n) { return (x >> n) | (x << (32 - n)); }

// Splits after each '\n', keeping terminators; a final unterminated line is kept as-is.
std::vector<std::string> splitLines(std::string_view text) {
    std::vector<std::string> lines;
    size_t start = 0;
    while (start < text.size()) {
        const size_t end = text.find('\n', start);
        if (end == std::string_view::npos) {
            lines.emplace_back(text.substr(start));
            break;
        }
        lines.emplace_back(text.substr(start, end + 1 - start));
        start = end + 1;
    }
    return lines;
}

bool parseCommand(std::string_view line, size_t& first, size_t& last, char& op) {
    if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
    if (line.size() < 2) return false;
    op = line.back();
    if (op != 'a' && op != 'c' && op != 'd') return false;
    line.remove_suffix(1);
    auto number = [](std::string_view digits, size_t& value) {
        if (digits.empty() || digits.size() > 9) return false;
        value = 0;
        for (const char c : digits) {
            if (c < '0' || c > '9') return false;
            value = value * 10 + size_t(c - '0');
        }
        return true;
    };
    const size_t comma = line.find(',');
    if (comma == std::string_view::npos) {
        if (!number(line, first)) return false;
        last = first;
    } else if (!number(line.substr(0, comma), first) || !number(line.substr(comma + 1), last)) {
        return false;
    }
    return first <= last;
}

std::optional<std::string> readFile(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) return std::nullopt;
    return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
}

bool writeFileAtomically(const std::filesystem::path& path, std::string_view data) {
    std::error_code ec;
    std::filesystem::create_directories(path.parent_path(), ec);
    if (ec) return false;
    std::filesystem::path temporary = path;
    temporary += ".tmp";
    {
        std::ofstream out(temporary, std::ios::binary | std::ios::trunc);
        if (!out) return false;
        out.write(data.data(), std::streamsize(data.size()));
        if (!out.flush()) {
            out.close();
            std::filesystem::remove(temporary, ec);
            return false;
        }
    }
    std::filesystem::rename(temporary, path, ec);
    if (ec) std::filesystem::remove(temporary, ec);
    return !ec;
}

struct ManifestEntry {
    std::string path;
    std::string originalSha;
    std::string resultSha;
};

bool isSha(std::string_view text) {
    if (text.size() != 64) return false;
    for (const char c : text)
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) return false;
    return true;
}

// The overlay's record of files this module wrote: "<archive path> <sha256>".
constexpr const char* kGeneratedRecord = ".ss-generated";

std::map<std::string, std::string> readGeneratedRecord(const std::filesystem::path& overlayDir) {
    std::map<std::string, std::string> record;
    if (const auto text = readFile(overlayDir / kGeneratedRecord)) {
        std::istringstream lines(*text);
        std::string path, sha;
        while (lines >> path >> sha)
            if (isSha(sha)) record[path] = sha;
    }
    return record;
}

} // namespace

std::string sha256Hex(std::string_view data) {
    std::array<uint32_t, 8> h = {0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a,
                                 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};
    std::string message(data);
    const uint64_t bitLength = uint64_t(data.size()) * 8;
    message.push_back(char(0x80));
    while (message.size() % 64 != 56) message.push_back('\0');
    for (int i = 7; i >= 0; --i) message.push_back(char((bitLength >> (8 * i)) & 0xff));
    for (size_t chunk = 0; chunk < message.size(); chunk += 64) {
        std::array<uint32_t, 64> w{};
        for (int i = 0; i < 16; ++i) {
            const auto* p = reinterpret_cast<const unsigned char*>(message.data() + chunk + 4 * i);
            w[i] = (uint32_t(p[0]) << 24) | (uint32_t(p[1]) << 16) | (uint32_t(p[2]) << 8) | uint32_t(p[3]);
        }
        for (int i = 16; i < 64; ++i) {
            const uint32_t s0 = rotr(w[i - 15], 7) ^ rotr(w[i - 15], 18) ^ (w[i - 15] >> 3);
            const uint32_t s1 = rotr(w[i - 2], 17) ^ rotr(w[i - 2], 19) ^ (w[i - 2] >> 10);
            w[i] = w[i - 16] + s0 + w[i - 7] + s1;
        }
        auto [a, b, c, d, e, f, g, hh] = h;
        for (int i = 0; i < 64; ++i) {
            const uint32_t t1 = hh + (rotr(e, 6) ^ rotr(e, 11) ^ rotr(e, 25)) + ((e & f) ^ (~e & g)) +
                                kSha256Round[i] + w[i];
            const uint32_t t2 = (rotr(a, 2) ^ rotr(a, 13) ^ rotr(a, 22)) + ((a & b) ^ (a & c) ^ (b & c));
            hh = g; g = f; f = e; e = d + t1; d = c; c = b; b = a; a = t1 + t2;
        }
        const std::array<uint32_t, 8> add = {a, b, c, d, e, f, g, hh};
        for (int i = 0; i < 8; ++i) h[i] += add[i];
    }
    static const char* digits = "0123456789abcdef";
    std::string hex;
    for (const uint32_t word : h)
        for (int shift = 28; shift >= 0; shift -= 4) hex.push_back(digits[(word >> shift) & 0xf]);
    return hex;
}

bool applyEdScript(std::string_view original, std::string_view script, std::string& result,
                   std::string& error) {
    std::vector<std::string> lines = splitLines(original);
    const std::vector<std::string> commands = splitLines(script);
    size_t previousFirst = SIZE_MAX;
    for (size_t i = 0; i < commands.size();) {
        std::string_view command = commands[i];
        if (!command.empty() && command.back() == '\n') command.remove_suffix(1);
        size_t first = 0, last = 0;
        char op = 0;
        if (!parseCommand(command, first, last, op)) {
            error = "invalid ed command on script line " + std::to_string(i + 1);
            return false;
        }
        ++i;
        // diff -e lists edits bottom-up, so every line number refers to the original.
        const size_t lowest = op == 'a' ? first + 1 : first;
        if (last >= previousFirst || (op != 'a' && first == 0) || last > lines.size() ||
            (op == 'a' && first != last)) {
            error = "ed command out of order or range on script line " + std::to_string(i);
            return false;
        }
        previousFirst = lowest;
        std::vector<std::string> text;
        if (op != 'd') {
            bool terminated = false;
            while (i < commands.size()) {
                std::string_view line = commands[i++];
                if (line == ".\n" || line == "." || line == ".\r\n") {
                    terminated = true;
                    break;
                }
                text.emplace_back(line);
                if (text.back().empty() || text.back().back() != '\n') text.back().push_back('\n');
            }
            if (!terminated) {
                error = "unterminated ed text block";
                return false;
            }
        }
        if (op == 'a') {
            lines.insert(lines.begin() + std::ptrdiff_t(first), text.begin(), text.end());
        } else {
            lines.erase(lines.begin() + std::ptrdiff_t(first - 1), lines.begin() + std::ptrdiff_t(last));
            lines.insert(lines.begin() + std::ptrdiff_t(first - 1), text.begin(), text.end());
        }
    }
    result.clear();
    for (const auto& line : lines) result += line;
    return true;
}

void install(const Vfs& archives, const std::filesystem::path& patchDir,
             const std::filesystem::path& overlayDir) {
    const auto manifestText = readFile(patchDir / "overlay.manifest");
    if (!manifestText) return;
    std::vector<ManifestEntry> entries;
    {
        std::istringstream lines(*manifestText);
        std::string line;
        while (std::getline(lines, line)) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            if (line.empty() || line[0] == '#') continue;
            std::istringstream fields(line);
            ManifestEntry entry;
            if (!(fields >> entry.path >> entry.originalSha >> entry.resultSha) ||
                !isSha(entry.originalSha) || !isSha(entry.resultSha) ||
                entry.path.find("..") != std::string::npos ||
                entry.path.find_first_of(":\\") != std::string::npos || entry.path.front() == '/') {
                std::fprintf(stderr, "[overlay] ignoring malformed line in %s: %s\n",
                             (patchDir / "overlay.manifest").string().c_str(), line.c_str());
                return;
            }
            entries.push_back(std::move(entry));
        }
    }

    auto record = readGeneratedRecord(overlayDir);
    // Build every result first: the patched scripts depend on each other, so
    // install none of them unless all can be produced from the user's archives.
    std::vector<std::pair<const ManifestEntry*, std::string>> pending;
    for (const auto& entry : entries) {
        const auto target = overlayDir / std::filesystem::path(entry.path);
        if (const auto existing = readFile(target)) {
            const std::string existingSha = sha256Hex(*existing);
            if (existingSha == entry.resultSha) continue;
            const auto generated = record.find(entry.path);
            if (generated == record.end() || generated->second != existingSha) {
                std::fprintf(stderr, "[overlay] keeping modified %s (not regenerated from patch)\n",
                             target.string().c_str());
                continue;
            }
        }
        const auto original = archives.read(entry.path);
        if (!original) {
            std::fprintf(stderr, "[overlay] PC settings patch not applied: %s is missing from the game data\n",
                         entry.path.c_str());
            return;
        }
        const std::string_view originalText(reinterpret_cast<const char*>(original->data()), original->size());
        if (sha256Hex(originalText) != entry.originalSha) {
            std::fprintf(stderr,
                         "[overlay] PC settings patch not applied: %s does not match the supported game "
                         "version (it needs the updated game data, including the patch_data*.psarc archives)\n",
                         entry.path.c_str());
            return;
        }
        const auto script = readFile(patchDir / (entry.path + ".ed"));
        std::string patched, error;
        if (!script) error = "missing " + (patchDir / (entry.path + ".ed")).string();
        else if (!applyEdScript(originalText, *script, patched, error)) {}
        else if (sha256Hex(patched) != entry.resultSha) error = "patched result has an unexpected checksum";
        if (!error.empty()) {
            std::fprintf(stderr, "[overlay] PC settings patch not applied to %s: %s\n", entry.path.c_str(),
                         error.c_str());
            return;
        }
        pending.emplace_back(&entry, std::move(patched));
    }
    if (pending.empty()) return;

    for (const auto& [entry, text] : pending) {
        const auto target = overlayDir / std::filesystem::path(entry->path);
        if (!writeFileAtomically(target, text)) {
            std::fprintf(stderr, "[overlay] failed to write %s\n", target.string().c_str());
            continue;
        }
        record[entry->path] = entry->resultSha;
        std::fprintf(stderr, "[overlay] installed patched %s\n", target.string().c_str());
    }
    std::string recordText;
    for (const auto& [path, sha] : record) recordText += path + " " + sha + "\n";
    if (!writeFileAtomically(overlayDir / kGeneratedRecord, recordText))
        std::fprintf(stderr, "[overlay] failed to update %s\n", (overlayDir / kGeneratedRecord).string().c_str());
}

} // namespace overlay_patch
