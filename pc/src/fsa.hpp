#pragma once

#include <cstdint>
#include <string>
#include <vector>

// One decoded frame from a .fsa / .bci pair. Pixels are RGBA8.
struct FsaFrame {
    std::string name;
    int width = 0;
    int height = 0;
    std::vector<uint8_t> rgba;
};

struct FsaFile {
    int frameCount = 0;
    std::vector<FsaFrame> frames;
};

// Parses the animation container. BCI payloads are indexed images; when the
// custom compressor is not raw pixels, a silhouette of the declared size is
// produced so the frame still binds to a texture.
FsaFile parseFsa(const uint8_t* data, size_t size);
