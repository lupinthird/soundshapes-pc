#include "bci.hpp"

#include <cstring>
#include <algorithm>

namespace ss {

namespace {
constexpr size_t kHeader = 0x40;
constexpr size_t kEntry = 0x80;
constexpr size_t kNameField = 116;
}  // namespace

bool isFsa(const Bytes& d) {
    return d.size() >= 4 && d[0] == 0xa7 && d[1] == 0xf5 && d[2] == 0xbf && d[3] == 0x00;
}

bool isBci(const Bytes& d) { return d.size() >= 16 && std::memcmp(d.data(), "BCI ", 4) == 0; }

bool decodeBciBlob(const uint8_t* blob, size_t size, ContainerFrame& f, std::string& err) {
    if (size < 16 || std::memcmp(blob, "BCI ", 4) != 0) {
        err = "not a BCI image";
        return false;
    }
    f.bci = true;
    f.stride = le16(blob + 4);
    f.rows = le16(blob + 6);
    f.count = le32(blob + 8);
    f.flags = le32(blob + 12);
    const uint8_t* in = blob + 16;
    const size_t n = size - 16;
    f.data.clear();
    f.rleTail.clear();
    if (!(f.flags & 1)) {
        f.data.assign(in, in + n);
        return true;
    }
    // The PS3 loader keeps reading runs while input remains; it never stops on `count`.
    size_t p = 0;
    while (p < n) {
        if (p + 2 > n || (in[p + 1] == 0xff && p + 3 > n)) break;
        const uint8_t value = in[p];
        size_t run = in[p + 1];
        if (run == 0xff) {
            run = 255u * in[p + 2];
            p += 3;
        } else {
            p += 2;
        }
        if (f.data.size() + run > (64u << 20)) {
            err = "RLE run exceeds 64 MiB";
            return false;
        }
        f.data.insert(f.data.end(), run, value);
    }
    f.rleTail.assign(in + p, in + n);
    return true;
}

Bytes encodeRle(const Bytes& data) {
    Bytes out;
    out.reserve(data.size() / 2);
    for (size_t i = 0; i < data.size();) {
        const uint8_t value = data[i];
        size_t j = i;
        while (j < data.size() && data[j] == value) ++j;
        size_t run = j - i;
        while (run >= 255) {
            const size_t m = std::min<size_t>(run / 255, 255);
            out.push_back(value);
            out.push_back(0xff);
            out.push_back((uint8_t)m);
            run -= 255 * m;
        }
        if (run) {
            out.push_back(value);
            out.push_back((uint8_t)run);
        }
        i = j;
    }
    return out;
}

Bytes encodeBciBlob(const ContainerFrame& f) {
    Bytes out = {'B', 'C', 'I', ' '};
    putLe16(out, f.stride);
    putLe16(out, f.rows);
    putLe32(out, f.count);
    putLe32(out, f.flags);
    if (f.flags & 1) {
        const Bytes rle = encodeRle(f.data);
        out.insert(out.end(), rle.begin(), rle.end());
        out.insert(out.end(), f.rleTail.begin(), f.rleTail.end());
    } else {
        out.insert(out.end(), f.data.begin(), f.data.end());
    }
    return out;
}

bool parseContainer(const Bytes& d, Container& c, std::string& err) {
    c = Container{};
    if (isBci(d)) {
        // A lone BCI file: present it as a one-frame container without FSA framing.
        ContainerFrame f;
        if (!decodeBciBlob(d.data(), d.size(), f, err)) return false;
        c.frames.push_back(std::move(f));
        c.loneBci = true;
        return true;
    }
    if (!isFsa(d) || d.size() < kHeader) {
        err = "not an FSA container";
        return false;
    }
    c.word4 = le32(d.data() + 4);
    const uint32_t n = le32(d.data() + 8);
    bool zeroTail = true;
    for (size_t i = 0x0c; i < kHeader; ++i) zeroTail = zeroTail && d[i] == 0;
    if (!zeroTail) c.headerTail.assign(d.begin() + 0x0c, d.begin() + kHeader);
    if (n > 65536 || kHeader + (size_t)n * kEntry > d.size()) {
        err = "frame directory exceeds file size";
        return false;
    }
    const size_t payload = kHeader + (size_t)n * kEntry;
    size_t expected = 0;
    size_t end = 0;
    for (uint32_t i = 0; i < n; ++i) {
        const uint8_t* e = d.data() + kHeader + (size_t)i * kEntry;
        const uint32_t off = le32(e), len = le32(e + 4);
        ContainerFrame f;
        f.reserved = le32(e + 8);
        const char* name = reinterpret_cast<const char*>(e + 12);
        const size_t nameLen = strnlen(name, kNameField);
        f.name.assign(name, nameLen);
        bool padded = true;
        for (size_t k = nameLen; k < kNameField; ++k) padded = padded && e[12 + k] == 0;
        if (!padded) f.nameField.assign(e + 12, e + 12 + kNameField);
        if (payload + (size_t)off + len > d.size()) {
            err = "frame " + std::to_string(i) + " exceeds file size";
            return false;
        }
        if (off != expected) c.contiguous = false;
        expected = (size_t)off + len;
        end = std::max(end, expected);
        const uint8_t* blob = d.data() + payload + off;
        if (len >= 16 && std::memcmp(blob, "BCI ", 4) == 0) {
            if (!decodeBciBlob(blob, len, f, err)) return false;
        } else {
            f.blob.assign(blob, blob + len);
        }
        c.frames.push_back(std::move(f));
    }
    if (payload + end < d.size()) c.trailer.assign(d.begin() + payload + end, d.end());
    return true;
}

Bytes encodeContainer(const Container& c) {
    if (c.loneBci && c.frames.size() == 1 && c.frames[0].bci) return encodeBciBlob(c.frames[0]);
    Bytes out = {0xa7, 0xf5, 0xbf, 0x00};
    putLe32(out, c.word4);
    putLe32(out, (uint32_t)c.frames.size());
    if (c.headerTail.size() == kHeader - 0x0c) out.insert(out.end(), c.headerTail.begin(), c.headerTail.end());
    else out.resize(kHeader, 0);
    std::vector<Bytes> blobs;
    for (const auto& f : c.frames) blobs.push_back(f.bci ? encodeBciBlob(f) : f.blob);
    uint32_t offset = 0;
    for (size_t i = 0; i < c.frames.size(); ++i) {
        const auto& f = c.frames[i];
        putLe32(out, offset);
        putLe32(out, (uint32_t)blobs[i].size());
        putLe32(out, f.reserved);
        if (f.nameField.size() == kNameField) {
            out.insert(out.end(), f.nameField.begin(), f.nameField.end());
        } else {
            Bytes name(kNameField, 0);
            std::memcpy(name.data(), f.name.data(), std::min(f.name.size(), kNameField - 1));
            out.insert(out.end(), name.begin(), name.end());
        }
        offset += (uint32_t)blobs[i].size();
    }
    for (const auto& b : blobs) out.insert(out.end(), b.begin(), b.end());
    out.insert(out.end(), c.trailer.begin(), c.trailer.end());
    return out;
}

Image frameRoleImage(const ContainerFrame& f, const std::array<std::array<uint8_t, 4>, 16>& palette) {
    Image img;
    img.indexed = true;
    img.width = f.pixelWidth();
    img.height = f.rows;
    img.palette.assign(palette.begin(), palette.end());
    img.pixels.assign((size_t)img.width * img.height, 0);
    for (size_t y = 0; y < f.rows; ++y)
        for (size_t x = 0; x < f.stride; ++x) {
            const size_t i = y * f.stride + x;
            const uint8_t b = i < f.data.size() ? f.data[i] : 0;
            img.pixels[y * img.width + 2 * x] = b & 15;
            img.pixels[y * img.width + 2 * x + 1] = b >> 4;
        }
    return img;
}

bool setFrameFromRoleImage(ContainerFrame& f, const Image& img, std::string& err) {
    if (!img.indexed) {
        err = "frame image is not indexed";
        return false;
    }
    if (img.width % 2) {
        err = "frame width must be even (two pixels per byte); got " + std::to_string(img.width);
        return false;
    }
    if (img.width / 2 > 0xffff || img.height > 0xffff || img.width == 0 || img.height == 0) {
        err = "frame size out of range";
        return false;
    }
    for (uint8_t v : img.pixels)
        if (v > 15) {
            err = "palette index " + std::to_string(v) + " is not a role (0-15)";
            return false;
        }
    const size_t oldImage = f.imageBytes();
    Bytes extra;
    if (f.data.size() > oldImage) extra.assign(f.data.begin() + oldImage, f.data.end());
    const bool countMatchedData = f.count == f.data.size();
    f.bci = true;
    f.stride = (uint16_t)(img.width / 2);
    f.rows = (uint16_t)img.height;
    f.data.assign(f.imageBytes(), 0);
    for (size_t y = 0; y < f.rows; ++y)
        for (size_t x = 0; x < f.stride; ++x)
            f.data[y * f.stride + x] =
                (uint8_t)(img.pixels[y * img.width + 2 * x] | img.pixels[y * img.width + 2 * x + 1] << 4);
    f.data.insert(f.data.end(), extra.begin(), extra.end());
    if (countMatchedData || f.count == 0) f.count = (uint32_t)f.data.size();
    return true;
}

}  // namespace ss
