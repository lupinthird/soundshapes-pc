#pragma once

#include <cstdint>
#include <vector>

struct DrawVert {
    // z is Default2d_v's aZ attribute: larger values are nearer the viewer.
    float x = 0, y = 0, r = 1, g = 1, b = 1, a = 1, u = 0, v = 0, z = 0;
};

struct DrawSelection {
    bool enabled = false;
    float r = 0, g = 0, b = 0, pulse = 0.5f, alpha = 1;
    bool palette4 = false;
    bool operator==(const DrawSelection&) const = default;
};

// 2D affine world transform (Default2d_v's aViewWorldProjection without the view part).
struct DrawWorld {
    float a = 1, b = 0, c = 0, d = 1, tx = 0, ty = 0;
    bool operator==(const DrawWorld&) const = default;
};

// Per-draw depth state. Retail lists start each frame with LEQUAL testing and depth
// writes enabled (ELF 0x44a30); host overlays that predate ordering use neither.
struct DrawDepth {
    bool test = false, write = false;
    bool operator==(const DrawDepth&) const = default;
};

struct DrawCmd {
    enum Type { Clear, ClearDepth, Triangles } type = Triangles;
    int texture = 0;
    float r = 0, g = 0, b = 0, a = 1;
    float left = -1, right = 1, bottom = -1, top = 1;
    float distLo = 0, distHi = 0;
    DrawSelection selection;
    DrawWorld world;
    DrawDepth depth;
    std::vector<DrawVert> verts;
};

class Draw {
public:
    bool init(void* sdlWindow);
    void shutdown();
    int upload(const uint8_t* rgba, int w, int h);
    void replace(int id, const uint8_t* rgba, int w, int h);
    void destroyTexture(int id);
    void clearCommands();
    void addClear(float r, float g, float b, float a);
    void addDepthClear();
    void addTriangles(int texture, const std::vector<DrawVert>& verts, float left, float right, float bottom, float top,
                      float distLo = 0, float distHi = 0, const DrawSelection& selection = {},
                      const DrawWorld& world = {}, const DrawDepth& depth = {});
    void flush(int width, int height, float left, float right, float bottom, float top,
               std::vector<uint8_t>* capture = nullptr, bool present = true);
    bool capture(std::vector<uint8_t>& pixels, int& width, int& height);
    bool ready() const { return ready_; }
    // Place the flushed width x height image at (x, y) in a larger framebuffer, black elsewhere.
    void setOutputRect(int x, int y, int framebufferW, int framebufferH);

private:
    bool ready_ = false;
    int outX_ = 0, outY_ = 0, fbW_ = 0, fbH_ = 0;
    void* window_ = nullptr;
    void* gl_ = nullptr;
    unsigned vao_ = 0, vbo_ = 0, program_ = 0;
    int locViewWorldProjection_ = -1, locSampler_ = -1, locTextured_ = -1, locDist_ = -1;
    int locSelection_ = -1, locSelectionState_ = -1;
    std::vector<unsigned> textures_;
    std::vector<DrawCmd> cmds_;
};
