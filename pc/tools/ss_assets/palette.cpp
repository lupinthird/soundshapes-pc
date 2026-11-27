#include "palette.hpp"

#include "fsa.hpp"

#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <sstream>

namespace ss {

const Rgbf* ColourTable::role(int scheme, const std::string& name) const {
    auto it = schemes.find(scheme);
    if (it == schemes.end()) return nullptr;
    for (const auto& [k, v] : it->second)
        if (k == name) return &v;
    return nullptr;
}

std::vector<std::string> ColourTable::pairs(int scheme) const {
    std::vector<std::string> out;
    auto it = schemes.find(scheme);
    if (it == schemes.end()) return out;
    for (const auto& [k, v] : it->second) {
        if (!endsWith(k, "_fill")) continue;
        const std::string base = k.substr(0, k.size() - 5);
        if (role(scheme, base + "_out")) out.push_back(base);
    }
    return out;
}

bool parseColours(std::string_view text, ColourTable& table, std::string& err) {
    table = ColourTable{};
    std::istringstream in{std::string(text)};
    std::string line;
    int lineNo = 0;
    while (std::getline(in, line)) {
        ++lineNo;
        std::istringstream fields(line);
        std::string name;
        Rgbf c{};
        if (!(fields >> name)) continue;
        if (!(fields >> c[0] >> c[1] >> c[2])) {
            err = "colours.dat line " + std::to_string(lineNo) + ": expected <name> <r> <g> <b>";
            return false;
        }
        // s<N>_role with N written without leading zeros; the stray s09_ lines are named colours.
        size_t digits = 1;
        while (digits < name.size() && std::isdigit((unsigned char)name[digits])) ++digits;
        const bool scheme = name.size() > digits + 1 && name[0] == 's' && digits > 1 && name[digits] == '_' &&
                            !(name[1] == '0' && digits > 2);
        if (scheme)
            table.schemes[std::atoi(name.c_str() + 1)].emplace_back(name.substr(digits + 1), c);
        else
            table.named.emplace_back(name, c);
    }
    if (table.schemes.empty()) {
        err = "colours.dat has no s<N>_ scheme entries";
        return false;
    }
    return true;
}

bool loadColours(AssetSource& source, const std::string& path, ColourTable& table, std::string& err) {
    auto data = source.read(path);
    if (!data) {
        err = "cannot read " + path + (source.error().empty() ? "" : " (" + source.error() + ")");
        return false;
    }
    Bytes inflated;
    if (looksLikeZlib(data->data(), data->size()) && zInflate(data->data(), data->size(), inflated)) data = inflated;
    return parseColours(std::string_view(reinterpret_cast<const char*>(data->data()), data->size()), table, err);
}

std::array<uint8_t, 3> colourBytes(const Rgbf& c) {
    std::array<uint8_t, 3> out{};
    for (int i = 0; i < 3; ++i) {
        float v = c[i] < 0 ? 0 : c[i] > 1 ? 1 : c[i];
        out[i] = (uint8_t)(v * 255.0f);
    }
    return out;
}

Palette16 rampPalette(const std::array<uint8_t, 3>& fill, const std::array<uint8_t, 3>& outline) {
    uint8_t pal[16][4];
    indexedColourPalette(pal, fill.data(), outline.data());
    Palette16 out{};
    for (int i = 0; i < 16; ++i) std::memcpy(out[i].data(), pal[i], 4);
    return out;
}

Palette16 authoringPalette() {
    static const uint32_t rgb[16] = {0x00ff00, 0xff0000, 0xcc3300, 0x996600, 0x669900, 0x33cc00,
                                     0x0000ff, 0x0033cc, 0x006699, 0x009966, 0x00cc33, 0xd5002b,
                                     0xaa0055, 0x800080, 0x5500aa, 0x2b00d5};
    Palette16 out{};
    for (int i = 0; i < 16; ++i)
        out[i] = {(uint8_t)(rgb[i] >> 16), (uint8_t)(rgb[i] >> 8), (uint8_t)rgb[i], (uint8_t)(i ? 255 : 0)};
    return out;
}

bool parseHexColour(std::string_view s, std::array<uint8_t, 3>& out) {
    if (!s.empty() && s[0] == '#') s.remove_prefix(1);
    Bytes b;
    if (s.size() != 6 || !hexDecode(s, b)) return false;
    out = {b[0], b[1], b[2]};
    return true;
}

std::string gplPalette(const std::string& name, const std::vector<Rgba8>& colours) {
    std::string s = "GIMP Palette\nName: " + name + "\nColumns: 16\n#\n";
    char line[64];
    for (size_t i = 0; i < colours.size(); ++i) {
        std::snprintf(line, sizeof line, "%3d %3d %3d\trole %zu\n", colours[i][0], colours[i][1], colours[i][2], i);
        s += line;
    }
    return s;
}

Bytes asePalette(const std::vector<Rgba8>& colours) {
    Bytes layer, palette;
    // Layer chunk (0x2004): visible|editable image layer named "Layer 1".
    putLe16(layer, 3);
    putLe16(layer, 0);
    putLe16(layer, 0);
    putLe16(layer, 0);
    putLe16(layer, 0);
    putLe16(layer, 0);
    layer.push_back(255);
    layer.insert(layer.end(), 3, 0);
    const std::string layerName = "Layer 1";
    putLe16(layer, (uint16_t)layerName.size());
    layer.insert(layer.end(), layerName.begin(), layerName.end());
    // Palette chunk (0x2019).
    putLe32(palette, (uint32_t)colours.size());
    putLe32(palette, 0);
    putLe32(palette, (uint32_t)colours.size() - 1);
    palette.insert(palette.end(), 8, 0);
    for (const auto& c : colours) {
        putLe16(palette, 0);
        palette.insert(palette.end(), c.begin(), c.end());
    }
    auto chunk = [](Bytes& frame, uint16_t type, const Bytes& body) {
        putLe32(frame, (uint32_t)(body.size() + 6));
        putLe16(frame, type);
        frame.insert(frame.end(), body.begin(), body.end());
    };
    Bytes chunks;
    chunk(chunks, 0x2004, layer);
    chunk(chunks, 0x2019, palette);
    Bytes frame;
    putLe32(frame, (uint32_t)(16 + chunks.size()));
    putLe16(frame, 0xf1fa);
    putLe16(frame, 2);
    putLe16(frame, 100);
    frame.insert(frame.end(), 2, 0);
    putLe32(frame, 2);
    frame.insert(frame.end(), chunks.begin(), chunks.end());

    Bytes out;
    putLe32(out, (uint32_t)(128 + frame.size()));
    putLe16(out, 0xa5e0);
    putLe16(out, 1);                                 // frames
    putLe16(out, 16);                                // width
    putLe16(out, 16);                                // height
    putLe16(out, 8);                                 // indexed
    putLe32(out, 1);                                 // layer opacity valid
    putLe16(out, 100);
    putLe32(out, 0);
    putLe32(out, 0);
    out.push_back(0);                                // transparent index
    out.insert(out.end(), 3, 0);
    putLe16(out, (uint16_t)colours.size());
    out.push_back(1);
    out.push_back(1);
    putLe16(out, 0);
    putLe16(out, 0);
    putLe16(out, 16);
    putLe16(out, 16);
    out.resize(128, 0);
    out.insert(out.end(), frame.begin(), frame.end());
    return out;
}

}  // namespace ss
