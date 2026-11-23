#define main soundshapes_host_entry
#include "../src/gm_run.cpp"
#undef main

int main() {
    struct Case {
        const char* text;
        bool ok;
        int width, height;
    };
    const Case cases[] = {
        {"720p", true, 1280, 720},     {"1080P", true, 1920, 1080}, {"1440p", true, 2560, 1440},
        {"2160p", true, 3840, 2160},   {"4K", true, 3840, 2160},    {"2560x1440", true, 2560, 1440},
        {"1366x768", true, 1366, 768}, {"1000x1000", false, 0, 0},  {"1920x1080x", false, 0, 0},
        {"1920", false, 0, 0},         {"", false, 0, 0},           {"160x90", false, 0, 0},
        {"-1920x-1080", false, 0, 0},  {"20000x11250", false, 0, 0},
    };
    int failures = 0;
    for (const auto& test : cases) {
        int width = -1, height = -1;
        const bool ok = parseResolution(test.text, width, height);
        if (ok != test.ok || (ok && (width != test.width || height != test.height)) || (!ok && (width != -1 || height != -1))) {
            std::fprintf(stderr, "parseResolution(\"%s\") = %d %dx%d\n", test.text, ok, width, height);
            ++failures;
        }
    }
    if (logicalWindowExtent(3840, 2.0f) != 1920 || logicalWindowExtent(1920, 1.5f) != 1280 ||
        logicalWindowExtent(1280, 1.0f) != 1280 || logicalWindowExtent(1280, 0.0f) != 1280 ||
        logicalWindowExtent(1, 4.0f) != 1) {
        std::fprintf(stderr, "logicalWindowExtent mismatch\n");
        ++failures;
    }
    struct Fit {
        int fbW, fbH, x, y, width, height;
    };
    const Fit fits[] = {
        {1920, 1080, 0, 0, 1920, 1080}, {3840, 2160, 0, 0, 3840, 2160}, {1366, 768, 0, 0, 1366, 768},
        {3440, 1440, 440, 0, 2560, 1440}, {5120, 1440, 1280, 0, 2560, 1440},
        {1920, 1200, 0, 0, 1920, 1200}, {1024, 768, 0, 0, 1024, 768},
    };
    for (const auto& fit : fits) {
        const OutputRect rect = fitGameOutput(fit.fbW, fit.fbH);
        if (rect.x != fit.x || rect.y != fit.y || rect.width != fit.width || rect.height != fit.height) {
            std::fprintf(stderr, "fitGameOutput(%d, %d) = %d,%d %dx%d\n", fit.fbW, fit.fbH, rect.x, rect.y, rect.width,
                         rect.height);
            ++failures;
        }
    }
    const char* badOptions[][2] = {{"--resolution", nullptr}, {"--display", nullptr}, {"--display", "0"}, {"--display", "x"}};
    for (const auto& option : badOptions) {
        std::string program = "gm_run", flag = option[0], value = option[1] ? option[1] : "";
        char* argv[] = {program.data(), flag.data(), value.data()};
        if (soundshapes_host_entry(option[1] ? 3 : 2, argv) != 1) {
            std::fprintf(stderr, "%s %s was accepted\n", option[0], option[1] ? option[1] : "(missing)");
            ++failures;
        }
    }
    std::fprintf(stderr, "resolution contract: %s\n", failures ? "FAILED" : "ok");
    return failures != 0;
}
