#pragma once

#include <algorithm>
#include <cstdint>

struct OutputRect {
    int x = 0, y = 0, width = 0, height = 0;
};

inline OutputRect fitGameOutput(int framebufferW, int framebufferH) {
    OutputRect rect{0, 0, framebufferW, framebufferH};
    if (framebufferW <= 0 || framebufferH <= 0) return rect;
    // Ignore rounding-sized differences such as 1366x768.
    const int width = std::max(1, (int)((int64_t)framebufferH * 16 / 9));
    const int height = std::max(1, (int)((int64_t)framebufferW * 9 / 16));
    if (framebufferW - width > 1) {
        rect.width = width;
        rect.x = (framebufferW - width) / 2;
    } else if (framebufferH - height > 1) {
        rect.height = height;
        rect.y = (framebufferH - height) / 2;
    }
    return rect;
}
