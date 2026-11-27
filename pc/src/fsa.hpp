#pragma once

#include <cstdint>
#include <string>
#include <vector>

// One decoded frame from a .fsa container (see docs/formats/fsa-bci.md).
// For BCI art, `index` holds the stored row-major bytes, width × height. Each
// byte packs two horizontal pixels (low nibble left), each a 0–15 palette role,
// so the drawn image is 2·width pixels wide. `rgba` is a width × height CPU
// preview that averages each nibble pair; PNG frames have no `index`.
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

// Previews nibble pairs in `index` through `pal` as one averaged RGBA8 pixel.
void applyIndexedPalette(std::vector<uint8_t>& rgba, const std::vector<uint8_t>& index, int w, int h,
                         const uint8_t pal[16][4]);

// Parses the animation container. BCI frames are raw or run-length encoded
// 4-bit indexed images; embedded PNG frames are decoded to RGBA.
FsaFile parseFsa(const uint8_t* data, size_t size);
