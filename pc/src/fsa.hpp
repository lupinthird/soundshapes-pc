#pragma once

#include <cstdint>
#include <string>
#include <vector>

// One decoded frame from a .fsa / .bci pair. Pixels are RGBA8.
// `index` is one byte per pixel for palette art: each nibble is a 0–15
// palette entry (they match on solid pixels and differ on antialiased edges).
struct FsaFrame {
    std::string name;
    int width = 0;
    int height = 0;
    bool png = false;
    uint8_t paletteBits = 0;
    std::vector<uint8_t> rgba;
    std::vector<uint8_t> index;
};

struct FsaFile {
    int frameCount = 0;
    std::vector<FsaFrame> frames;
};

// 16-colour default used until a colour scheme replaces it.
// Index 0 is transparent; 1..5 and 6..10 are fill/detail coverage ramps.
void indexedDefaultPalette(uint8_t pal[16][4]);

void indexedColourPalette(uint8_t pal[16][4], const uint8_t fill[3], const uint8_t outline[3]);

// Expands nibble pairs in `index` through `pal` into RGBA8.
void applyIndexedPalette(std::vector<uint8_t>& rgba, const std::vector<uint8_t>& index, int w, int h,
                         const uint8_t pal[16][4]);

// Parses the animation container. Compressed BCI frames are run-length
// encoded indexed images, stored down each column and a quarter turn
// counter-clockwise from the art. They are turned clockwise and mirrored
// across X into row-major RGBA.
FsaFile parseFsa(const uint8_t* data, size_t size);
