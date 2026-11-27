#pragma once

#include "common.hpp"

namespace ss {

// Exact model of an FSA container (pc/docs/formats/fsa-bci.md). Unlike the
// host's parseFsa, it keeps every byte needed to rebuild the file.
struct ContainerFrame {
    std::string name;
    Bytes nameField;          // the raw 116-byte name field when it is not zero-padded
    uint32_t reserved = 0;    // directory word 8
    bool bci = false;
    Bytes blob;               // non-BCI frames (embedded PNGs): stored verbatim
    // BCI fields
    uint16_t stride = 0;      // W: bytes per row; the image is 2·W pixels wide
    uint16_t rows = 0;        // H
    uint32_t count = 0;       // header byte count, normally W·H
    uint32_t flags = 0;       // bit 0: RLE
    Bytes data;               // decoded bytes: W·H image bytes, then any extra
    Bytes rleTail;            // undecodable bytes left at the end of an RLE stream

    size_t imageBytes() const { return (size_t)stride * rows; }
    int pixelWidth() const { return stride * 2; }
};

struct Container {
    uint32_t word4 = 0x00800001;  // `01 00 80 00`
    Bytes headerTail;             // bytes 0x0C..0x40 when not all zero
    Bytes trailer;                // bytes after the last frame blob
    bool contiguous = true;       // blobs laid out back to back in directory order
    bool loneBci = false;         // a bare .bci file rather than an FSA
    std::vector<ContainerFrame> frames;
};

bool isFsa(const Bytes& data);
bool isBci(const Bytes& data);
bool parseContainer(const Bytes& data, Container& out, std::string& err);
Bytes encodeContainer(const Container& c);
bool decodeBciBlob(const uint8_t* blob, size_t size, ContainerFrame& frame, std::string& err);
Bytes encodeBciBlob(const ContainerFrame& frame);
Bytes encodeRle(const Bytes& data);

// Frame image as a 2W×H indexed role image (index = palette role 0–15).
Image frameRoleImage(const ContainerFrame& frame, const std::array<std::array<uint8_t, 4>, 16>& palette);
// Packs a role image back into frame.data (keeping any extra bytes past W·H).
bool setFrameFromRoleImage(ContainerFrame& frame, const Image& image, std::string& err);

}  // namespace ss
