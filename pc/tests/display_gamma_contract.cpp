#include "draw.hpp"
#include <SDL3/SDL.h>
#include <GL/gl.h>
#include <array>
#include <cmath>
#include <cstdio>

int main() {
    if (!SDL_Init(SDL_INIT_VIDEO)) return 1;
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
    SDL_GL_SetAttribute(SDL_GL_MULTISAMPLEBUFFERS, 1);
    SDL_GL_SetAttribute(SDL_GL_MULTISAMPLESAMPLES, 2);
    auto* window = SDL_CreateWindow("Native display gamma contract", 64, 64,
                                    SDL_WINDOW_OPENGL | SDL_WINDOW_HIDDEN);
    Draw draw;
    bool ok = window && draw.init(window);
    if (ok) {
        int samples = 0;
        glGetIntegerv(GL_SAMPLES, &samples);
        ok = samples >= 2;
        if (!ok) std::fprintf(stderr, "Expected multisampling, got %d samples\n", samples);
        draw.setOutputGamma(1.1f);
        auto quad = [&](float left, float right, float bottom, float top,
                        const std::array<float, 4>& colour) {
            auto vertex = [&](float x, float y) {
                return DrawVert{x, y, colour[0], colour[1], colour[2], colour[3]};
            };
            draw.addTriangles(0, {vertex(left, bottom), vertex(right, bottom), vertex(right, top),
                                  vertex(left, bottom), vertex(right, top), vertex(left, top)},
                              -1, 1, -1, 1);
        };
        for (int size : {32, 64, 48}) {
            draw.setOutputRect(size == 48 ? 8 : 0, size == 48 ? 8 : 0,
                               size == 48 ? 64 : size, size == 48 ? 64 : size);
            draw.addClear(50.f / 255, 40.f / 255, 19.f / 255, 1);
            quad(-1, 0, -1, 0, {215.f / 255, 195.f / 255, 160.f / 255, 1});
            quad(0, 1, 0, 1, {1, 1, 1, 1});
            quad(-1, 0, 0, 1, {1, 1, 1, 0.5f});
            std::vector<uint8_t> pixels;
            draw.flush(size, size, -1, 1, -1, 1, &pixels, false);
            auto pixel = [&](int x, int y, const std::array<int, 3>& expected) {
                for (int channel = 0; channel < 3; ++channel)
                    if (std::abs(int(pixels[(y * size + x) * 4 + channel]) - expected[channel]) > 1)
                        return false;
                return true;
            };
            std::array<int, 3> blended;
            const int ground[] = {50, 40, 19};
            for (int channel = 0; channel < 3; ++channel) {
                const float framebuffer = std::round((255 + ground[channel]) * 0.5f) / 255;
                blended[channel] = std::lround(std::pow(framebuffer, 1.1f) * 255);
            }
            ok = ok && pixel(size * 3 / 4, size / 4, {42, 33, 15}) &&
                 pixel(size / 4, size / 4, {211, 190, 153}) &&
                 pixel(size * 3 / 4, size * 3 / 4, {255, 255, 255}) &&
                 pixel(size / 4, size * 3 / 4, blended);
            if (size == 48) {
                uint8_t border[4];
                glReadPixels(1, 1, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, border);
                ok = ok && border[0] == 0 && border[1] == 0 && border[2] == 0;
            }
            ok = ok && glGetError() == GL_NO_ERROR;
            std::vector<uint8_t> recaptured;
            draw.flush(size, size, -1, 1, -1, 1, &recaptured, false);
            if (recaptured != pixels) {
                std::fprintf(stderr, "Empty flush changed the %d-pixel gamma capture\n", size);
                ok = false;
            }
        }
        for (int size : {64, 48}) {
            draw.setOutputRect(size == 48 ? 8 : 0, size == 48 ? 8 : 0, 64, 64);
            draw.addClear(0.5f, 0.5f, 0.5f, 1);
            std::vector<uint8_t> first;
            draw.flush(size, size, -1, 1, -1, 1, &first, false);
            quad(-1, 1, -1, 1, {1, 1, 1, 0.5f});
            std::vector<uint8_t> continued;
            draw.flush(size, size, -1, 1, -1, 1, &continued, false);
            const int expectedBlend = std::lround(std::pow(192.f / 255, 1.1f) * 255);
            if (std::abs(int(continued[0]) - expectedBlend) > 1) {
                std::fprintf(stderr, "Capturing before more drawing altered %d-pixel blending: got %d expected %d\n",
                             size, continued[0], expectedBlend);
                ok = false;
            }
            ok = ok && glGetError() == GL_NO_ERROR;
        }
        draw.setOutputGamma(1);
        draw.setOutputRect(0, 0, 64, 64);
        draw.addClear(50.f / 255, 40.f / 255, 19.f / 255, 1);
        std::vector<uint8_t> pixels;
        draw.flush(64, 64, -1, 1, -1, 1, &pixels, false);
        ok = ok && pixels[0] == 50 && pixels[1] == 40 && pixels[2] == 19;
    }
    draw.shutdown();
    if (window) SDL_DestroyWindow(window);
    SDL_Quit();
    if (!ok) std::fprintf(stderr, "Native display gamma contract failed: %s\n", SDL_GetError());
    return ok ? 0 : 1;
}
