#include "game_output.hpp"

#include <cstdio>

int main() {
    const struct {
        int width, height;
        OutputRect expected;
    } cases[] = {
        {1920, 1080, {0, 0, 1920, 1080}},
        {3840, 2160, {0, 0, 3840, 2160}},
        {1366, 768, {0, 0, 1366, 768}},
        {3440, 1440, {440, 0, 2560, 1440}},
        {5120, 1440, {1280, 0, 2560, 1440}},
        {1920, 1200, {0, 60, 1920, 1080}},
        {1280, 1024, {0, 152, 1280, 720}},
        {1080, 1920, {0, 656, 1080, 607}},
        {3441, 1440, {440, 0, 2560, 1440}},
        {1920, 1201, {0, 60, 1920, 1080}},
        {1, 3, {0, 1, 1, 1}},
        {0, 0, {0, 0, 0, 0}},
        {1920, 0, {0, 0, 1920, 0}},
    };
    for (const auto& test : cases) {
        const OutputRect actual = fitGameOutput(test.width, test.height);
        const OutputRect expected = test.expected;
        if (actual.x != expected.x || actual.y != expected.y ||
            actual.width != expected.width || actual.height != expected.height) {
            std::fprintf(stderr, "%dx%d: got (%d,%d) %dx%d, expected (%d,%d) %dx%d\n",
                         test.width, test.height, actual.x, actual.y, actual.width, actual.height,
                         expected.x, expected.y, expected.width, expected.height);
            return 1;
        }
    }
    return 0;
}
