#include "fsa.hpp"

#include <cstring>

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

} // namespace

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
            frame.height = bci[4];
            frame.width = le16(bci + 6);
            const uint32_t count = le32(bci + 8);
            if (frame.width == 0 || frame.height == 0 ||
                (uint32_t)frame.width * (uint32_t)frame.height != count) {
                frame.width = frame.width ? frame.width : 1;
                frame.height = frame.height ? frame.height : 1;
            }
            const uint8_t* pix = bci + 16;
            const size_t pixLen = len > 16 ? len - 16 : 0;
            if (!unpackRaw(pix, pixLen, frame)) paintSilhouette(frame);
        } else {
            frame.width = 32;
            frame.height = 32;
            paintSilhouette(frame);
        }
        file.frames.push_back(std::move(frame));
    }
    return file;
}
