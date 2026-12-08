#include "fsa.hpp"

#include <cstring>
#include <utility>
#include <png.h>

namespace {

uint32_t le32(const uint8_t* p) {
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

uint16_t le16(const uint8_t* p) { return (uint16_t)(p[0] | (p[1] << 8)); }

void paintSilhouette(FsaFrame& frame) {
    const int w = frame.width;
    const int h = frame.height;
    frame.rgba.assign((size_t)w * (size_t)h * 4, 0);
    const float cx = (w - 1) * 0.5f;
    const float cy = (h - 1) * 0.5f;
    const float rx = cx * 0.82f;
    const float ry = cy * 0.82f;
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            float nx = (x - cx) / (rx > 1 ? rx : 1);
            float ny = (y - cy) / (ry > 1 ? ry : 1);
            if (nx * nx + ny * ny <= 1.f) {
                uint8_t* p = frame.rgba.data() + ((size_t)y * w + x) * 4;
                p[0] = p[1] = p[2] = p[3] = 255;
            }
        }
    }
}

// The stream fills column 0 from top to bottom, then column 1.
void columnToRow(std::vector<uint8_t>& index, int w, int h) {
    const size_t pixels = (size_t)w * (size_t)h;
    if (index.size() < pixels || w <= 0 || h <= 0) return;
    std::vector<uint8_t> row(pixels);
    for (size_t i = 0; i < pixels; ++i) {
        const size_t x = i / (size_t)h;
        const size_t y = i % (size_t)h;
        row[y * (size_t)w + x] = index[i];
    }
    index.swap(row);
}

// Column-major art sits 90° counter-clockwise. Turn it clockwise.
void quarterTurnCW(std::vector<uint8_t>& index, int& w, int& h) {
    const size_t pixels = (size_t)w * (size_t)h;
    if (index.size() < pixels || w <= 0 || h <= 0) return;
    std::vector<uint8_t> turned(pixels);
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            const int nx = h - 1 - y;
            const int ny = x;
            turned[(size_t)ny * (size_t)h + (size_t)nx] = index[(size_t)y * (size_t)w + (size_t)x];
        }
    }
    index.swap(turned);
    const int oldW = w;
    w = h;
    h = oldW;
}

// The clockwise turn leaves the picture mirrored. Flip it back across X.
void mirrorX(std::vector<uint8_t>& index, int w, int h) {
    const size_t pixels = (size_t)w * (size_t)h;
    if (index.size() < pixels || w <= 1 || h <= 0) return;
    for (int y = 0; y < h; ++y) {
        uint8_t* row = index.data() + (size_t)y * (size_t)w;
        for (int x = 0; x < w / 2; ++x) std::swap(row[x], row[w - 1 - x]);
    }
}

bool decompressRle(const uint8_t* src, size_t n, size_t pixels, std::vector<uint8_t>& out) {
    out.clear();
    if (pixels == 0 || n < 2) return false;
    out.reserve(pixels);
    size_t i = 0;
    while (i + 1 < n && out.size() < pixels) {
        uint8_t value = src[i];
        unsigned count = src[i + 1];
        i += 2;
        if (count == 255 && i < n) {
            count = 255u * src[i];
            ++i;
        }
        if (count == 0) continue;
        if (out.size() + count > pixels) return false;
        out.insert(out.end(), count, value);
    }
    return out.size() == pixels;
}

bool unpackRaw(const uint8_t* payload, size_t payloadLen, FsaFrame& frame) {
    const size_t pixels = (size_t)frame.width * (size_t)frame.height;
    if (pixels == 0) return false;
    frame.rgba.assign(pixels * 4, 0);
    if (payloadLen >= pixels * 4) {
        std::memcpy(frame.rgba.data(), payload, pixels * 4);
        return true;
    }
    if (payloadLen >= pixels) {
        for (size_t i = 0; i < pixels; ++i) {
            uint8_t v = payload[i];
            uint8_t* p = frame.rgba.data() + i * 4;
            p[0] = p[1] = p[2] = v;
            p[3] = v ? 255 : 0;
        }
        return true;
    }
    if (payloadLen * 2 >= pixels) {
        for (size_t i = 0; i < pixels; ++i) {
            uint8_t byte = payload[i / 2];
            uint8_t nib = (i & 1) ? (byte >> 4) : (byte & 0x0f);
            uint8_t v = (uint8_t)(nib * 17);
            uint8_t* p = frame.rgba.data() + i * 4;
            p[0] = p[1] = p[2] = v;
            p[3] = nib ? 255 : 0;
        }
        return true;
    }
    return false;
}

bool unpackPng(const uint8_t* payload, size_t size, FsaFrame& frame) {
    png_image image{};
    image.version = PNG_IMAGE_VERSION;
    if (!png_image_begin_read_from_memory(&image, payload, size)) return false;
    if (!image.width || !image.height || image.width > 8192 || image.height > 8192) {
        png_image_free(&image);
        return false;
    }
    frame.width = (int)image.width;
    frame.height = (int)image.height;
    const bool indexed = (image.format & PNG_FORMAT_FLAG_COLORMAP) != 0;
    image.format = indexed ? PNG_FORMAT_RGBA_COLORMAP : PNG_FORMAT_RGBA;
    std::vector<uint8_t> pixels(PNG_IMAGE_SIZE(image));
    std::vector<uint8_t> palette(indexed ? PNG_IMAGE_COLORMAP_SIZE(image) : 0);
    if (!png_image_finish_read(&image, nullptr, pixels.data(), 0, indexed ? palette.data() : nullptr)) {
        png_image_free(&image);
        return false;
    }
    png_image_free(&image);
    frame.png = true;
    if (indexed && size > 24) frame.paletteBits = payload[24];
    if (!indexed) {
        frame.rgba = std::move(pixels);
        return true;
    }
    // PNG frames store the same retail palette roles as BCI, in ordinary row-major order.
    bool retailPalette = true;
    for (const uint8_t index : pixels) retailPalette = retailPalette && index < 16;
    if (retailPalette) {
        frame.index = std::move(pixels);
        for (auto& index : frame.index) index = (uint8_t)(index | (index << 4));
        uint8_t pal[16][4];
        indexedDefaultPalette(pal);
        applyIndexedPalette(frame.rgba, frame.index, frame.width, frame.height, pal);
    } else {
        frame.rgba.resize(pixels.size() * 4);
        for (size_t i = 0; i < pixels.size(); ++i)
            std::memcpy(frame.rgba.data() + i * 4, palette.data() + pixels[i] * 4, 4);
    }
    return true;
}

} // namespace

void indexedDefaultPalette(uint8_t pal[16][4]) {
    const uint8_t fill[3] = {255, 255, 255}, outline[3] = {0, 0, 0};
    indexedColourPalette(pal, fill, outline);
}

void indexedColourPalette(uint8_t pal[16][4], const uint8_t fill[3], const uint8_t outline[3]) {
    std::memset(pal, 0, 16 * 4);
    // PS3 palette builder 0x49dc8: two coverage ramps and five opaque colour blends.
    constexpr float step = 1.0f / 6;
    float coverage = 1;
    float blend = step;
    for (int i = 0; i < 5; ++i) {
        std::memcpy(pal[1 + i], fill, 3);
        std::memcpy(pal[6 + i], outline, 3);
        pal[1 + i][3] = pal[6 + i][3] = (uint8_t)(coverage * 255);
        for (int channel = 0; channel < 3; ++channel)
            pal[11 + i][channel] = (uint8_t)(fill[channel] + (outline[channel] - fill[channel]) * blend + 0.5f);
        pal[11 + i][3] = 255;
        coverage -= step;
        blend += step;
    }
}

void applyIndexedPalette(std::vector<uint8_t>& rgba, const std::vector<uint8_t>& index, int w, int h,
                         const uint8_t pal[16][4]) {
    const size_t pixels = (size_t)w * (size_t)h;
    rgba.assign(pixels * 4, 0);
    if (index.size() < pixels || w <= 0 || h <= 0) return;
    for (size_t i = 0; i < pixels; ++i) {
        uint8_t byte = index[i];
        int lo = byte & 15;
        int hi = byte >> 4;
        const uint8_t* a = pal[lo];
        const uint8_t* b = pal[hi];
        uint8_t* p = rgba.data() + i * 4;
        if (lo == hi) {
            p[0] = a[0];
            p[1] = a[1];
            p[2] = a[2];
            p[3] = a[3];
        } else if (lo == 0) {
            p[0] = b[0];
            p[1] = b[1];
            p[2] = b[2];
            p[3] = b[3] / 2;
        } else if (hi == 0) {
            p[0] = a[0];
            p[1] = a[1];
            p[2] = a[2];
            p[3] = a[3] / 2;
        } else {
            p[0] = (uint8_t)((a[0] + b[0]) / 2);
            p[1] = (uint8_t)((a[1] + b[1]) / 2);
            p[2] = (uint8_t)((a[2] + b[2]) / 2);
            p[3] = (uint8_t)((a[3] + b[3]) / 2);
        }
    }
}

FsaFile parseFsa(const uint8_t* data, size_t size) {
    FsaFile file;
    if (!data || size < 0x40) return file;
    if (!(data[0] == 0xa7 && data[1] == 0xf5 && data[2] == 0xbf && data[3] == 0x00)) return file;
    const uint32_t n = le32(data + 8);
    if (n == 0 || n > 4096) return file;
    const size_t dirBytes = (size_t)n * 0x80;
    if (0x40 + dirBytes > size) return file;
    file.frameCount = (int)n;
    const uint8_t* payload = data + 0x40 + dirBytes;
    const size_t payloadLen = size - (0x40 + dirBytes);

    for (uint32_t i = 0; i < n; ++i) {
        const uint8_t* rec = data + 0x40 + (size_t)i * 0x80;
        const uint32_t off = le32(rec);
        const uint32_t len = le32(rec + 4);
        FsaFrame frame;
        const char* name = reinterpret_cast<const char*>(rec + 12);
        size_t nameLen = 0;
        while (nameLen < 100 && name[nameLen]) ++nameLen;
        frame.name.assign(name, nameLen);

        if ((size_t)off + 16 <= payloadLen && (size_t)off + len <= payloadLen && len >= 16 &&
            std::memcmp(payload + off, "BCI ", 4) == 0) {
            const uint8_t* bci = payload + off;
            frame.height = le16(bci + 4);
            frame.width = le16(bci + 6);
            const uint32_t count = le32(bci + 8);
            const uint32_t flags = le32(bci + 12);
            if (frame.width <= 0 || frame.height <= 0 || frame.width > 8192 || frame.height > 8192) {
                frame.width = 32;
                frame.height = 32;
            }
            const size_t pixels = (size_t)frame.width * (size_t)frame.height;
            const uint8_t* pix = bci + 16;
            const size_t pixLen = len > 16 ? len - 16 : 0;
            bool indexed = false;
            if ((flags & 1u) || pixLen < pixels) {
                indexed = decompressRle(pix, pixLen, pixels, frame.index);
            }
            if (!indexed && pixLen >= pixels && pixLen < pixels * 4 && (count == pixels || pixLen == pixels)) {
                frame.index.assign(pix, pix + pixels);
                indexed = true;
            }
            if (indexed) {
                frame.paletteBits = 4;
                columnToRow(frame.index, frame.width, frame.height);
                quarterTurnCW(frame.index, frame.width, frame.height);
                mirrorX(frame.index, frame.width, frame.height);
                uint8_t pal[16][4];
                indexedDefaultPalette(pal);
                applyIndexedPalette(frame.rgba, frame.index, frame.width, frame.height, pal);
            } else if (!unpackRaw(pix, pixLen, frame)) {
                frame.index.clear();
                paintSilhouette(frame);
            }
        } else if (!((size_t)off + len <= payloadLen && len >= 8 &&
                     png_sig_cmp(payload + off, 0, 8) == 0 && unpackPng(payload + off, len, frame))) {
            frame.width = 32;
            frame.height = 32;
            paintSilhouette(frame);
        }
        file.frames.push_back(std::move(frame));
    }
    return file;
}
