#pragma once

#include <cstdint>
#include <span>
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
    bool test = false, write = false, strict = false;
    bool operator==(const DrawDepth&) const = default;
};

// Stencil state from draw-list command 0x22 (ELF 0x30a02c). Functions and operations are
// VIDEOPARAMS_* indices (KEEP 1 ... ALWAYS 14); disabled is the retail default/pop state.
// colourWrite false is setColourMask(true): the triangle only updates stencil.
struct DrawStencil {
    bool enabled = false;
    int func = 14, sfail = 1, zfail = 1, zpass = 1, ref = 0, mask = 0xff;
    bool colourWrite = true;
    bool operator==(const DrawStencil&) const = default;
};

// Vertex program for a Triangles command. Default2d uses each vertex's x, y and z.
// PlayerGet_v (EBOOT 0x419e88) instead takes aPosition = (x, y, z) and aDetail = (u, v)
// in object space, evaluates the pulse ring on the GPU, and draws at depth `z` here.
struct DrawProgram {
    enum Id { Default2d = 0, PlayerGet, Palette4bOverlay, Palette4bTrans } id = Default2d;
    float pulsePerc = 0, pulseDir = 0, z = 0;
    int frontIndex = 0, backPalette = 0, frontPalette = 0;
    int palette = 0;
    float backWidth = 0, frontScaleX = 1, frontScaleY = 1;
    float indexWidth = 0;
    bool operator==(const DrawProgram&) const = default;
};

struct DrawCmd {
    enum Type { Clear, ClearDepth, Triangles } type = Triangles;
    int texture = 0;
    // Clear: VIDEO_*SURFACE bits (colour 1, depth 2, stencil 4, blend 8).
    int clearFlags = 0;
    float r = 0, g = 0, b = 0, a = 1;
    float left = -1, right = 1, bottom = -1, top = 1;
    float distLo = 0, distHi = 0;
    DrawSelection selection;
    DrawWorld world;
    DrawDepth depth;
    DrawProgram program;
    DrawStencil stencil;
    std::vector<DrawVert> verts;
};

class Draw {
public:
    bool init(void* sdlWindow);
    void shutdown();
    int upload(const uint8_t* rgba, int w, int h);
    int uploadRaw(const uint8_t* rgba, int w, int h);
    void replace(int id, const uint8_t* rgba, int w, int h);
    void destroyTexture(int id);
    void clearCommands();
    // Draw-list command 4 (ELF 0x450b4): a ClearScreen_v triangle covering the viewport at
    // clip depth 1. VIDEO_ALLSURFACES (7) by default for the host's own frame clears.
    enum Surface { ColourSurface = 1, DepthSurface = 2, StencilSurface = 4, BlendSurface = 8, AllSurfaces = 7 };
    void addClear(float r, float g, float b, float a, int flags = AllSurfaces);
    void addDepthClear();
    void addTriangles(int texture, std::span<const DrawVert> verts, float left, float right, float bottom, float top,
                      float distLo = 0, float distHi = 0, const DrawSelection& selection = {},
                      const DrawWorld& world = {}, const DrawDepth& depth = {}, const DrawProgram& program = {},
                      const DrawStencil& stencil = {});
    void flush(int width, int height, float left, float right, float bottom, float top,
               std::vector<uint8_t>* capture = nullptr, bool present = true);
    bool capture(std::vector<uint8_t>& pixels, int& width, int& height);
    bool ready() const { return ready_; }
    // Place the width x height game image at (x, y) in a larger framebuffer, black elsewhere.
    void setOutputRect(int x, int y, int width, int height, int framebufferW, int framebufferH);
    // Render frames at width x height offscreen and scale them into the output rect;
    // 0 renders straight into the window at the output size.
    void setRenderSize(int width, int height);
    void setOutputGamma(float gamma) { outputGamma_ = gamma; }

private:
    bool ready_ = false;
    int outX_ = 0, outY_ = 0, outW_ = 0, outH_ = 0, fbW_ = 0, fbH_ = 0;
    int renderW_ = 0, renderH_ = 0;
    // Offscreen scene (multisampled like the window) and its single-sample resolve.
    unsigned sceneFbo_ = 0, sceneColour_ = 0, sceneDepth_ = 0, resolveFbo_ = 0, resolveTexture_ = 0;
    int sceneW_ = 0, sceneH_ = 0, samples_ = 0;
    unsigned scaleProgram_ = 0;
    int locScaleGamma_ = -1, locScaleRect_ = -1;
    bool ensureScene();
    void releaseScene();
    void resolveScene();
    void presentScene();
    float outputGamma_ = 1;
    bool framebufferGammaApplied_ = false;
    unsigned gammaProgram_ = 0, gammaTexture_ = 0;
    int gammaWidth_ = 0, gammaHeight_ = 0, locGamma_ = -1;
    void* window_ = nullptr;
    void* gl_ = nullptr;
    unsigned vao_ = 0, vbo_ = 0, program_ = 0, playerGet_ = 0, paletteOverlay_ = 0, palette4bTrans_ = 0,
             clearScreen_ = 0;
    int locClearColour_ = -1;
    int locPlayerGetVWP_ = -1, locPlayerGetPulse_ = -1;
    int locPaletteOverlayVWP_ = -1, locPaletteOverlaySize_ = -1, locPaletteOverlayWidth_ = -1;
    int locPaletteOverlayZ_ = -1;
    int locPaletteOverlayBack_ = -1, locPaletteOverlayFront_ = -1;
    int locPaletteOverlayBackPalette_ = -1, locPaletteOverlayFrontPalette_ = -1;
    int locPalette4bTransVWP_ = -1, locPalette4bTransIndex_ = -1, locPalette4bTransPalette_ = -1;
    int locPalette4bTransWidth_ = -1, locPalette4bTransSelection_ = -1, locPalette4bTransSelectionState_ = -1;
    int locViewWorldProjection_ = -1, locSampler_ = -1, locTextured_ = -1, locDist_ = -1;
    int locSelection_ = -1, locSelectionState_ = -1;
    std::vector<unsigned> textures_;
    std::vector<DrawCmd> cmds_;
};
