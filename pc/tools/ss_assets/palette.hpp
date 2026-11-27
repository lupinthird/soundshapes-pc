#pragma once

#include "common.hpp"

#include <map>

namespace ss {

using Rgbf = std::array<float, 3>;
using Rgba8 = std::array<uint8_t, 4>;
using Palette16 = std::array<Rgba8, 16>;

// Platformer/colours.dat (pc/docs/formats/palettes.md).
struct ColourTable {
    std::map<int, std::vector<std::pair<std::string, Rgbf>>> schemes;  // s<N>_<role>, file order
    std::vector<std::pair<std::string, Rgbf>> named;                   // everything else
    const Rgbf* role(int scheme, const std::string& role) const;
    // Role base names X with both X_fill and X_out in the scheme, in file order.
    std::vector<std::string> pairs(int scheme) const;
};
bool parseColours(std::string_view text, ColourTable& table, std::string& err);
bool loadColours(AssetSource& source, const std::string& path, ColourTable& table, std::string& err);

// Scheme floats → bytes as the PS3 palette builder does: clamp to 0–1, truncate.
std::array<uint8_t, 3> colourBytes(const Rgbf& c);
// The 16-role runtime ramp (indexedColourPalette in pc/src/fsa.cpp).
Palette16 rampPalette(const std::array<uint8_t, 3>& fill, const std::array<uint8_t, 3>& outline);
// The red/green/blue role template used by retail indexed PNGs; role 0 is transparent.
Palette16 authoringPalette();
bool parseHexColour(std::string_view s, std::array<uint8_t, 3>& out);

std::string gplPalette(const std::string& name, const std::vector<Rgba8>& colours);
// Minimal Aseprite file (indexed, one empty layer) carrying the palette with alpha.
Bytes asePalette(const std::vector<Rgba8>& colours);

}  // namespace ss
