#include "common.hpp"
#include "vfs.hpp"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <cstddef>
#include <system_error>

namespace ss {

namespace {

const char* kPsarcUsage =
    "usage:\n"
    "  ss_assets psarc list ARCHIVE [--long]\n"
    "  ss_assets psarc extract ARCHIVE OUTDIR [--prefix PATH]\n"
    "      Exact archive bytes: .z files stay compressed (unlike Vfs::read).\n"
    "  ss_assets psarc pack INDIR OUT.psarc [--store]\n"
    "      PSARC 1.4, zlib, 64 KiB blocks; a block is compressed only when smaller.\n"
    "      The result is re-read and checked through the host's Vfs.\n";

// ---- MD5 (RFC 1321), for TOC name hashes
struct Md5 {
    uint32_t a = 0x67452301, b = 0xefcdab89, c = 0x98badcfe, d = 0x10325476;
    void block(const uint8_t* p) {
        static const uint32_t K[64] = {
            0xd76aa478, 0xe8c7b756, 0x242070db, 0xc1bdceee, 0xf57c0faf, 0x4787c62a, 0xa8304613, 0xfd469501,
            0x698098d8, 0x8b44f7af, 0xffff5bb1, 0x895cd7be, 0x6b901122, 0xfd987193, 0xa679438e, 0x49b40821,
            0xf61e2562, 0xc040b340, 0x265e5a51, 0xe9b6c7aa, 0xd62f105d, 0x02441453, 0xd8a1e681, 0xe7d3fbc8,
            0x21e1cde6, 0xc33707d6, 0xf4d50d87, 0x455a14ed, 0xa9e3e905, 0xfcefa3f8, 0x676f02d9, 0x8d2a4c8a,
            0xfffa3942, 0x8771f681, 0x6d9d6122, 0xfde5380c, 0xa4beea44, 0x4bdecfa9, 0xf6bb4b60, 0xbebfbc70,
            0x289b7ec6, 0xeaa127fa, 0xd4ef3085, 0x04881d05, 0xd9d4d039, 0xe6db99e5, 0x1fa27cf8, 0xc4ac5665,
            0xf4292244, 0x432aff97, 0xab9423a7, 0xfc93a039, 0x655b59c3, 0x8f0ccc92, 0xffeff47d, 0x85845dd1,
            0x6fa87e4f, 0xfe2ce6e0, 0xa3014314, 0x4e0811a1, 0xf7537e82, 0xbd3af235, 0x2ad7d2bb, 0xeb86d391};
        static const int R[64] = {7, 12, 17, 22, 7, 12, 17, 22, 7, 12, 17, 22, 7, 12, 17, 22,
                                  5, 9,  14, 20, 5, 9,  14, 20, 5, 9,  14, 20, 5, 9,  14, 20,
                                  4, 11, 16, 23, 4, 11, 16, 23, 4, 11, 16, 23, 4, 11, 16, 23,
                                  6, 10, 15, 21, 6, 10, 15, 21, 6, 10, 15, 21, 6, 10, 15, 21};
        uint32_t m[16];
        for (int i = 0; i < 16; ++i) m[i] = le32(p + i * 4);
        uint32_t A = a, B = b, C = c, D = d;
        for (int i = 0; i < 64; ++i) {
            uint32_t f;
            int g;
            if (i < 16) { f = (B & C) | (~B & D); g = i; }
            else if (i < 32) { f = (D & B) | (~D & C); g = (5 * i + 1) % 16; }
            else if (i < 48) { f = B ^ C ^ D; g = (3 * i + 5) % 16; }
            else { f = C ^ (B | ~D); g = (7 * i) % 16; }
            const uint32_t t = D;
            D = C;
            C = B;
            const uint32_t x = A + f + K[i] + m[g];
            B = B + ((x << R[i]) | (x >> (32 - R[i])));
            A = t;
        }
        a += A; b += B; c += C; d += D;
    }
    static std::array<uint8_t, 16> of(std::string_view s) {
        Md5 h;
        Bytes msg(s.begin(), s.end());
        const uint64_t bits = (uint64_t)s.size() * 8;
        msg.push_back(0x80);
        while (msg.size() % 64 != 56) msg.push_back(0);
        for (int i = 0; i < 8; ++i) msg.push_back((uint8_t)(bits >> (8 * i)));
        for (size_t i = 0; i < msg.size(); i += 64) h.block(msg.data() + i);
        std::array<uint8_t, 16> out;
        for (int i = 0; i < 4; ++i) {
            const uint32_t w = i == 0 ? h.a : i == 1 ? h.b : i == 2 ? h.c : h.d;
            for (int j = 0; j < 4; ++j) out[i * 4 + j] = (uint8_t)(w >> (8 * j));
        }
        return out;
    }
};

uint64_t be40(const uint8_t* p) { return ((uint64_t)p[0] << 32) | be32(p + 1); }
void putBe40(Bytes& b, uint64_t v) {
    b.push_back((uint8_t)(v >> 32));
    putBe32(b, (uint32_t)v);
}

// ---- exact reader
struct Archive {
    struct Entry {
        std::array<uint8_t, 16> md5{};
        uint32_t block = 0;
        uint64_t size = 0;
        uint64_t offset = 0;
        std::string path;
    };
    std::ifstream file;
    uint32_t blockSize = 65536;
    std::vector<Entry> entries;  // entries[0] is the manifest
    std::vector<uint16_t> blocks;

    bool open(const std::string& path, std::string& err) {
        file.open(path, std::ios::binary);
        if (!file) return (err = "cannot open " + path), false;
        uint8_t h[32];
        if (!file.read(reinterpret_cast<char*>(h), 32)) return (err = path + ": short header"), false;
        if (std::memcmp(h, "PSAR", 4) != 0) return (err = path + ": not a PSARC archive"), false;
        if (std::memcmp(h + 8, "zlib", 4) != 0)
            return (err = path + ": unsupported compression '" + std::string((const char*)h + 8, 4) + "'"), false;
        const uint32_t tocLength = be32(h + 0x0C), entrySize = be32(h + 0x10), count = be32(h + 0x14);
        blockSize = be32(h + 0x18);
        if (entrySize != 30 || count == 0 || tocLength < 32 + (uint64_t)count * 30)
            return (err = path + ": unsupported TOC layout"), false;
        Bytes toc(tocLength - 32);
        if (!file.read(reinterpret_cast<char*>(toc.data()), toc.size())) return (err = path + ": short TOC"), false;
        for (uint32_t i = 0; i < count; ++i) {
            const uint8_t* e = toc.data() + i * 30;
            Entry entry;
            std::memcpy(entry.md5.data(), e, 16);
            entry.block = be32(e + 16);
            entry.size = be40(e + 20);
            entry.offset = be40(e + 25);
            entries.push_back(entry);
        }
        for (size_t p = (size_t)count * 30; p + 1 < toc.size(); p += 2) blocks.push_back(be16(toc.data() + p));
        Bytes manifest;
        if (!read(0, manifest, err)) return false;
        std::string text(manifest.begin(), manifest.end());
        size_t start = 0;
        for (size_t i = 1; i < entries.size(); ++i) {
            const size_t end = std::min(text.find('\n', start), text.size());
            entries[i].path = text.substr(start, end - start);
            start = end + 1;
        }
        return true;
    }

    bool read(size_t index, Bytes& out, std::string& err) {
        const Entry& e = entries[index];
        out.clear();
        out.reserve(e.size);
        file.clear();
        file.seekg((std::streamoff)e.offset);
        for (size_t b = e.block; out.size() < e.size; ++b) {
            if (b >= blocks.size()) return (err = "entry " + std::to_string(index) + " runs past the block table"), false;
            const uint64_t expected = std::min<uint64_t>(blockSize, e.size - out.size());
            const uint32_t stored = blocks[b] ? blocks[b] : blockSize;
            Bytes raw(stored);
            if (!file.read(reinterpret_cast<char*>(raw.data()), stored) && stored > expected) {
                // A raw final block may be listed with a full stored size near the end of the file.
                raw.resize((size_t)file.gcount());
            }
            if (stored < expected) {
                Bytes inflated;
                if (!zInflate(raw.data(), raw.size(), inflated) || inflated.size() != expected)
                    return (err = "entry " + std::to_string(index) + ": bad zlib block"), false;
                out.insert(out.end(), inflated.begin(), inflated.end());
            } else {
                if (raw.size() < expected) return (err = "entry " + std::to_string(index) + ": truncated"), false;
                out.insert(out.end(), raw.begin(), raw.begin() + (std::ptrdiff_t)expected);
            }
        }
        return true;
    }
};

bool safeRelative(const std::string& path) {
    if (path.empty() || path[0] == '/' || path.find('\\') != std::string::npos || path.find(':') != std::string::npos)
        return false;
    for (const auto& part : fs::path(path))
        if (part == "..") return false;
    return true;
}

int psarcList(std::vector<std::string> args) {
    const bool longFormat = takeFlag(args, "--long");
    if (args.size() != 1 || !rejectUnknownOptions(args)) return fail(std::string("psarc list needs ARCHIVE\n") + kPsarcUsage);
    Archive a;
    std::string err;
    if (!a.open(args[0], err)) return fail(err);
    for (size_t i = 1; i < a.entries.size(); ++i) {
        const auto& e = a.entries[i];
        if (longFormat)
            std::printf("%10llu %12llu %s %s\n", (unsigned long long)e.size, (unsigned long long)e.offset,
                        hexEncode(e.md5.data(), 16).c_str(), e.path.c_str());
        else
            std::printf("%s\n", e.path.c_str());
    }
    return 0;
}

int psarcExtract(std::vector<std::string> args) {
    const std::string prefix = takeOption(args, "--prefix").value_or("");
    if (args.size() != 2 || !rejectUnknownOptions(args))
        return fail(std::string("psarc extract needs ARCHIVE OUTDIR\n") + kPsarcUsage);
    Archive a;
    std::string err;
    if (!a.open(args[0], err)) return fail(err);
    size_t written = 0;
    for (size_t i = 1; i < a.entries.size(); ++i) {
        const auto& e = a.entries[i];
        if (!startsWith(lower(e.path), lower(prefix))) continue;
        if (!safeRelative(e.path)) {
            std::fprintf(stderr, "skipping unsafe path %s\n", e.path.c_str());
            continue;
        }
        Bytes data;
        if (!a.read(i, data, err) || !writeFile(fs::path(args[1]) / e.path, data, err)) return fail(e.path + ": " + err);
        ++written;
    }
    std::printf("extracted %zu file(s) to %s\n", written, args[1].c_str());
    return 0;
}

int psarcPack(std::vector<std::string> args) {
    const bool store = takeFlag(args, "--store");
    if (args.size() != 2 || !rejectUnknownOptions(args)) return fail(std::string("psarc pack needs INDIR OUT\n") + kPsarcUsage);
    const fs::path root = args[0];
    std::error_code ec;
    if (!fs::is_directory(root, ec)) return fail(args[0] + " is not a directory");
    std::vector<std::string> paths;
    for (auto it = fs::recursive_directory_iterator(root, ec); !ec && it != fs::recursive_directory_iterator(); it.increment(ec))
        if (it->is_regular_file()) paths.push_back(fs::relative(it->path(), root).generic_string());
    if (ec) return fail(args[0] + ": " + ec.message());
    std::sort(paths.begin(), paths.end());
    if (paths.empty()) return fail(args[0] + " contains no files");

    constexpr uint32_t kBlock = 65536;
    std::string manifest;
    for (size_t i = 0; i < paths.size(); ++i) manifest += (i ? "\n" : "") + paths[i];

    std::vector<uint16_t> blocks;
    Bytes data;
    Bytes toc;
    auto addEntry = [&](const Bytes& content, const std::array<uint8_t, 16>& md5, bool compress) {
        toc.insert(toc.end(), md5.begin(), md5.end());
        putBe32(toc, (uint32_t)blocks.size());
        putBe40(toc, content.size());
        putBe40(toc, data.size());  // relative; fixed up once the TOC length is known
        for (size_t p = 0; p < content.size(); p += kBlock) {
            const size_t n = std::min<size_t>(kBlock, content.size() - p);
            Bytes z = compress ? zDeflate(content.data() + p, n, 9) : Bytes();
            if (compress && !z.empty() && z.size() < n) {
                blocks.push_back((uint16_t)z.size());
                data.insert(data.end(), z.begin(), z.end());
            } else {
                blocks.push_back((uint16_t)(n == kBlock ? 0 : n));
                data.insert(data.end(), content.begin() + (std::ptrdiff_t)p, content.begin() + (std::ptrdiff_t)(p + n));
            }
        }
    };
    addEntry(Bytes(manifest.begin(), manifest.end()), {}, true);
    for (const auto& p : paths) {
        auto content = readFile(root / p);
        if (!content) return fail("cannot read " + (root / p).string());
        addEntry(*content, Md5::of(p), !store);
    }
    const uint32_t count = (uint32_t)paths.size() + 1;
    const uint64_t tocLength = 32 + (uint64_t)count * 30 + blocks.size() * 2;
    if (tocLength > 0xffffffffu) return fail("too many blocks");
    for (uint32_t i = 0; i < count; ++i) {
        uint8_t* off = toc.data() + i * 30 + 25;
        const uint64_t v = be40(off) + tocLength;
        off[0] = (uint8_t)(v >> 32);
        off[1] = (uint8_t)(v >> 24);
        off[2] = (uint8_t)(v >> 16);
        off[3] = (uint8_t)(v >> 8);
        off[4] = (uint8_t)v;
    }
    Bytes out;
    out.insert(out.end(), {'P', 'S', 'A', 'R'});
    putBe16(out, 1);
    putBe16(out, 4);
    out.insert(out.end(), {'z', 'l', 'i', 'b'});
    putBe32(out, (uint32_t)tocLength);
    putBe32(out, 30);
    putBe32(out, count);
    putBe32(out, kBlock);
    putBe32(out, 0);
    out.insert(out.end(), toc.begin(), toc.end());
    for (uint16_t b : blocks) putBe16(out, b);
    out.insert(out.end(), data.begin(), data.end());
    std::string err;
    if (!writeFile(args[1], out, err)) return fail(err);

    // Verify: exact bytes through our reader, and visibility through the host's Vfs.
    Archive check;
    if (!check.open(args[1], err)) return fail("verification: " + err);
    Vfs vfs;
    if (!vfs.mountPsarc(args[1])) return fail("verification: Vfs cannot mount " + args[1]);
    for (size_t i = 0; i < paths.size(); ++i) {
        Bytes got;
        const auto want = readFile(root / paths[i]);
        if (check.entries[i + 1].path != paths[i] || !check.read(i + 1, got, err) || got != *want)
            return fail("verification: " + paths[i] + " does not read back");
        if (!vfs.exists(paths[i])) return fail("verification: Vfs cannot find " + paths[i]);
    }
    std::printf("packed %zu file(s) into %s (%zu bytes)\n", paths.size(), args[1].c_str(), out.size());
    return 0;
}

}  // namespace

int cmdPsarc(std::vector<std::string> args) {
    if (args.empty()) {
        std::fputs(kPsarcUsage, stderr);
        return 1;
    }
    const std::string action = args[0];
    args.erase(args.begin());
    if (action == "list") return psarcList(args);
    if (action == "extract") return psarcExtract(args);
    if (action == "pack") return psarcPack(args);
    return fail("unknown psarc action '" + action + "'\n" + kPsarcUsage);
}

}  // namespace ss
