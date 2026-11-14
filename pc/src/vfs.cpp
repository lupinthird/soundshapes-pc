#include "vfs.hpp"

#include <cstring>
#include <fstream>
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

bool inflateZlib(const uint8_t* data, size_t size, std::vector<uint8_t>& out) {
    if (size < 2) return false;
    if (!(data[0] == 0x78 && (data[1] == 0x01 || data[1] == 0x9c || data[1] == 0xda || data[1] == 0x5e)))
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
    blockSize_ = be32(hdr + 24);
    if (entrySize < 30 || nfiles == 0 || blockSize_ == 0) return false;

    std::vector<uint8_t> toc(nfiles * entrySize);
    in.read(reinterpret_cast<char*>(toc.data()), (std::streamsize)toc.size());
    if (!in) return false;

    entries_.clear();
    entries_.reserve(nfiles);
    for (uint32_t i = 0; i < nfiles; ++i) {
        const uint8_t* e = toc.data() + i * entrySize;
        Entry ent;
        ent.blockIndex = be32(e + 16);
        ent.uncompressed = beN(e + 20, 5);
        ent.offset = beN(e + 25, 5);
        entries_.push_back(ent);
    }

    const uint32_t blockTableOff = 32 + nfiles * entrySize;
    if (tocLen < blockTableOff) return false;
    const uint32_t blockBytes = tocLen - blockTableOff;
    std::vector<uint8_t> btab(blockBytes);
    in.read(reinterpret_cast<char*>(btab.data()), (std::streamsize)btab.size());
    if (!in) return false;
    blockSizes_.resize(btab.size() / 2);
    for (size_t i = 0; i < blockSizes_.size(); ++i)
        blockSizes_[i] = (uint16_t)((btab[i * 2] << 8) | btab[i * 2 + 1]);

    psarcPath_ = path;
    auto manifest = readEntry(0);
    std::string text(manifest.begin(), manifest.end());
    paths_.clear();
    byLower_.clear();
    std::string line;
    size_t idx = 1;
    for (size_t i = 0; i <= text.size(); ++i) {
        if (i == text.size() || text[i] == '\n') {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            if (!line.empty()) {
                paths_.push_back(line);
                byLower_[lowerCopy(line)] = idx++;
            }
            line.clear();
        } else {
            line.push_back(text[i]);
        }
    }
    return !paths_.empty();
}

void Vfs::mountDirectory(const std::string& dir) { dirRoot_ = dir; }

std::vector<uint8_t> Vfs::readEntry(size_t index) const {
    std::vector<uint8_t> out;
    if (index >= entries_.size() || psarcPath_.empty()) return out;
    const Entry& ent = entries_[index];
    std::ifstream in(psarcPath_, std::ios::binary);
    if (!in) return out;
    in.seekg((std::streamoff)ent.offset);
    size_t bi = ent.blockIndex;
    const size_t blockEnd = index + 1 < entries_.size() ? entries_[index + 1].blockIndex : blockSizes_.size();
    int blocksRead = 0;
    bool lastWasZlib = false;
    while (out.size() < ent.uncompressed && bi < blockEnd) {
        if (bi >= blockSizes_.size()) break;
        uint16_t csz = blockSizes_[bi++];
        const size_t toRead = csz == 0 ? blockSize_ : csz;
        std::vector<uint8_t> chunk(toRead);
        in.read(reinterpret_cast<char*>(chunk.data()), (std::streamsize)toRead);
        if (!in) break;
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
    // A one-block zlib member is the whole file. Some TOC lengths store that
    // block's compressed size instead, so trimming would cut the payload.
    if (out.size() > ent.uncompressed && !(blocksRead == 1 && lastWasZlib)) out.resize((size_t)ent.uncompressed);
    return out;
}

bool Vfs::exists(std::string_view path) const {
    const std::string key = lowerCopy(normalize(path));
    if (!dirRoot_.empty()) {
        std::ifstream in(dirRoot_ + "/" + normalize(path), std::ios::binary);
        if (in) return true;
    }
    return byLower_.find(key) != byLower_.end();
}

std::optional<std::vector<uint8_t>> Vfs::read(std::string_view path) const {
    const std::string norm = normalize(path);
    if (!dirRoot_.empty()) {
        std::ifstream in(dirRoot_ + "/" + norm, std::ios::binary);
        if (in) {
            return std::vector<uint8_t>(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
        }
    }
    auto it = byLower_.find(lowerCopy(norm));
    if (it == byLower_.end()) return std::nullopt;
    return readEntry(it->second);
}

std::optional<std::string> Vfs::readText(std::string_view path) const {
    auto b = read(path);
    if (!b) return std::nullopt;
    if (lowerCopy(path).ends_with(".z") && b->size() >= 2 && (*b)[0] == 0x78) {
        std::vector<uint8_t> inflated;
        if (!inflateZlib(b->data(), b->size(), inflated)) return std::nullopt;
        b = std::move(inflated);
    }
    return std::string(b->begin(), b->end());
}

std::vector<std::string> Vfs::list() const { return paths_; }
