#include "draw.hpp"

#include <algorithm>
#include <cmath>
#include <SDL3/SDL.h>
#include <SDL3/SDL_opengl.h>
#include <SDL3/SDL_opengl_glext.h>

#include <cstdlib>
#include <cstring>
#include <fstream>
#include <type_traits>
#include <vector>
#include <string>
#include <utility>

namespace {

PFNGLGENVERTEXARRAYSPROC pGenVao;
PFNGLBINDVERTEXARRAYPROC pBindVao;
PFNGLGENBUFFERSPROC pGenBuf;
PFNGLBINDBUFFERPROC pBindBuf;
PFNGLBUFFERDATAPROC pBufferData;
PFNGLENABLEVERTEXATTRIBARRAYPROC pEnableAttr;
PFNGLVERTEXATTRIBPOINTERPROC pAttrPtr;
PFNGLCREATESHADERPROC pCreateShader;
PFNGLSHADERSOURCEPROC pShaderSource;
PFNGLCOMPILESHADERPROC pCompile;
PFNGLGETSHADERIVPROC pGetShaderiv;
PFNGLGETSHADERINFOLOGPROC pGetShaderLog;
PFNGLCREATEPROGRAMPROC pCreateProgram;
PFNGLATTACHSHADERPROC pAttach;
PFNGLLINKPROGRAMPROC pLink;
PFNGLGETPROGRAMIVPROC pGetProgramiv;
PFNGLGETPROGRAMINFOLOGPROC pGetProgramLog;
PFNGLUSEPROGRAMPROC pUseProgram;
PFNGLGETUNIFORMLOCATIONPROC pGetUniform;
PFNGLUNIFORM4FPROC pUniform4f;
PFNGLUNIFORM3FPROC pUniform3f;
PFNGLUNIFORM2FPROC pUniform2f;
PFNGLUNIFORM1FPROC pUniform1f;
PFNGLUNIFORM1IPROC pUniform1i;
PFNGLUNIFORMMATRIX4FVPROC pUniformMatrix4fv;
PFNGLDELETESHADERPROC pDeleteShader;
PFNGLACTIVETEXTUREPROC pActiveTexture;
PFNGLGENFRAMEBUFFERSPROC pGenFramebuffers;
PFNGLDELETEFRAMEBUFFERSPROC pDeleteFramebuffers;
PFNGLBINDFRAMEBUFFERPROC pBindFramebuffer;
PFNGLFRAMEBUFFERRENDERBUFFERPROC pFramebufferRenderbuffer;
PFNGLFRAMEBUFFERTEXTURE2DPROC pFramebufferTexture2D;
PFNGLCHECKFRAMEBUFFERSTATUSPROC pCheckFramebufferStatus;
PFNGLGENRENDERBUFFERSPROC pGenRenderbuffers;
PFNGLDELETERENDERBUFFERSPROC pDeleteRenderbuffers;
PFNGLBINDRENDERBUFFERPROC pBindRenderbuffer;
PFNGLRENDERBUFFERSTORAGEMULTISAMPLEPROC pRenderbufferStorageMultisample;
PFNGLBLITFRAMEBUFFERPROC pBlitFramebuffer;

bool loadGL() {
    auto load = [](auto& fn, const char* name) {
        fn = reinterpret_cast<std::decay_t<decltype(fn)>>(SDL_GL_GetProcAddress(name));
        return fn != nullptr;
    };
    return load(pGenVao, "glGenVertexArrays") && load(pBindVao, "glBindVertexArray") &&
           load(pGenBuf, "glGenBuffers") && load(pBindBuf, "glBindBuffer") && load(pBufferData, "glBufferData") &&
           load(pEnableAttr, "glEnableVertexAttribArray") && load(pAttrPtr, "glVertexAttribPointer") &&
           load(pCreateShader, "glCreateShader") && load(pShaderSource, "glShaderSource") &&
           load(pCompile, "glCompileShader") && load(pGetShaderiv, "glGetShaderiv") &&
           load(pGetShaderLog, "glGetShaderInfoLog") && load(pCreateProgram, "glCreateProgram") &&
           load(pAttach, "glAttachShader") && load(pLink, "glLinkProgram") && load(pGetProgramiv, "glGetProgramiv") &&
           load(pGetProgramLog, "glGetProgramInfoLog") && load(pUseProgram, "glUseProgram") &&
           load(pGetUniform, "glGetUniformLocation") && load(pUniform4f, "glUniform4f") &&
           load(pUniform3f, "glUniform3f") && load(pUniform2f, "glUniform2f") &&
           load(pUniform1f, "glUniform1f") &&
           load(pUniform1i, "glUniform1i") && load(pUniformMatrix4fv, "glUniformMatrix4fv") &&
           load(pDeleteShader, "glDeleteShader") && load(pActiveTexture, "glActiveTexture") &&
           load(pGenFramebuffers, "glGenFramebuffers") && load(pDeleteFramebuffers, "glDeleteFramebuffers") &&
           load(pBindFramebuffer, "glBindFramebuffer") &&
           load(pFramebufferRenderbuffer, "glFramebufferRenderbuffer") &&
           load(pFramebufferTexture2D, "glFramebufferTexture2D") &&
           load(pCheckFramebufferStatus, "glCheckFramebufferStatus") &&
           load(pGenRenderbuffers, "glGenRenderbuffers") && load(pDeleteRenderbuffers, "glDeleteRenderbuffers") &&
           load(pBindRenderbuffer, "glBindRenderbuffer") &&
           load(pRenderbufferStorageMultisample, "glRenderbufferStorageMultisample") &&
           load(pBlitFramebuffer, "glBlitFramebuffer");
}

// Frame depth range: z maps linearly so that zFar -> +1 and zNear -> -1 in NDC.
struct DepthRange { float scale = 0, offset = 0; };

// Column-major ortho(left..right, bottom..top) * world, the host's aViewWorldProjection.
void setViewWorldProjection(int location, float left, float right, float bottom, float top, const DrawWorld& w,
                            const DepthRange& depth = {}) {
    const float sx = 2.0f / (right - left), sy = 2.0f / (top - bottom);
    const float ox = -(right + left) / (right - left), oy = -(top + bottom) / (top - bottom);
    const float m[16] = {sx * w.a, sy * w.c, 0, 0,
                         sx * w.b, sy * w.d, 0, 0,
                         0, 0, depth.scale, 0,
                         sx * w.tx + ox, sy * w.ty + oy, depth.offset, 1};
    pUniformMatrix4fv(location, 1, GL_FALSE, m);
}

unsigned compile(unsigned type, const char* src) {
    unsigned s = pCreateShader(type);
    pShaderSource(s, 1, &src, nullptr);
    pCompile(s);
    int ok = 0;
    pGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[512];
        pGetShaderLog(s, sizeof log, nullptr, log);
        SDL_Log("shader: %s", log);
    }
    return s;
}

const char* kVert = R"(#version 330 core
// Default2d_v (EBOOT 0x4163d8): vPosition = aViewWorldProjection * (aPosition, aZ, 1).
// Occlusion between draws is resolved by the depth buffer, as on the PS3.
layout(location=0) in vec2 aPos;
layout(location=1) in vec4 aColor;
layout(location=2) in vec2 aUV;
layout(location=3) in float aZ;
uniform mat4 aViewWorldProjection;
out vec4 vColor;
out vec2 vUV;
void main() {
    gl_Position = aViewWorldProjection * vec4(aPos, aZ, 1.0);
    vColor = aColor;
    vUV = aUV;
}
)";

const char* kOutputGammaFrag = R"(#version 330 core
uniform sampler2D uFrame;
uniform float uGamma;
out vec4 frag;
void main() {
    vec4 colour = texelFetch(uFrame, ivec2(gl_FragCoord.xy), 0);
    frag = vec4(pow(clamp(colour.rgb, 0.0, 1.0), vec3(uGamma)), colour.a);
}
)";

// Scales the offscreen frame into the output rect (x, y, width, height) with display gamma.
const char* kScaledOutputFrag = R"(#version 330 core
uniform sampler2D uFrame;
uniform float uGamma;
uniform vec4 uRect;
out vec4 frag;
void main() {
    vec4 colour = texture(uFrame, (gl_FragCoord.xy - uRect.xy) / uRect.zw);
    frag = vec4(pow(clamp(colour.rgb, 0.0, 1.0), vec3(uGamma)), colour.a);
}
)";

// PlayerGet_v (EBOOT 0x419e88), transcribed from its RSX microcode. aPosition is the
// attribute pair (aPos, aZ) and aDetail is aUV. The program writes object z = 0, so the
// list depth arrives as uZ. vColor is the constant aColor (the list colour) per vertex.
// LG2/EX2 powers give 0 at 0, and the 0.3 power of sin(pi*y) restores its sign.
const char* kPlayerGetVert = R"(#version 330 core
layout(location=0) in vec2 aPos;
layout(location=1) in vec4 aColor;
layout(location=2) in vec2 aUV;
layout(location=3) in float aZ;
uniform mat4 aViewWorldProjection;
uniform vec3 uPulse; // pulsePerc, pulseDir, list depth
out vec4 vColor;
out vec2 vUV;
float ex2lg2(float x, float e) { return x > 0.0 ? exp2(e * log2(x)) : 0.0; }
void main() {
    float pp = uPulse.x;
    float a = 0.061 + 0.20333333 * aUV.y;
    float c = 0.61 * aUV.x + 0.61;
    float b = uPulse.y > 0.0 ? c * ex2lg2(pp, 7.3) : a + c;
    float r = aPos.y * a * pp + b;
    float s = sin(3.14159274 * aPos.y);
    float sp = ex2lg2(abs(s), 0.3);
    if (s < 0.0) sp = -sp;
    float side = aZ * pp * sp;
    float theta = 6.28318548 * pp;
    vec2 p = r * vec2(cos(aPos.x + theta), sin(aPos.x + theta)) +
             0.915 * side * vec2(sin(aPos.x), -cos(aPos.x));
    gl_Position = aViewWorldProjection * vec4(p, uPulse.z, 1.0);
    vColor = aColor;
    vUV = aUV;
}
)";

const char* kPaletteOverlayVert = R"(#version 330 core
layout(location=0) in vec2 aPos;
layout(location=1) in vec4 aColor;
layout(location=2) in vec2 aUV;
layout(location=3) in float aZ;
uniform mat4 aViewWorldProjection;
uniform vec2 uFrontScale;
uniform float uZ;
out vec2 vBackUV;
out vec2 vFrontUV;
void main() {
    gl_Position = aViewWorldProjection * vec4(aPos, uZ, 1.0);
    vBackUV = aUV;
    vFrontUV = aUV * uFrontScale;
}
)";

const char* kPaletteOverlayFrag = R"(#version 330 core
in vec2 vBackUV;
in vec2 vFrontUV;
uniform sampler2D uBack;
uniform sampler2D uFront;
uniform sampler2D uBackPalette;
uniform sampler2D uFrontPalette;
uniform float uBackWidth;
out vec4 frag;
int indexAt(sampler2D image, vec2 uv, int x) {
    ivec2 size = textureSize(image, 0);
    ivec2 pos = clamp(ivec2(floor(uv * vec2(size))), ivec2(0), size - ivec2(1));
    int byteValue = int(floor(texelFetch(image, pos, 0).a * 255.0 + 0.5));
    return (x & 1) != 0 ? (byteValue >> 4) : (byteValue & 15);
}
void main() {
    int x = int(vBackUV.x * uBackWidth);
    vec4 back = texelFetch(uBackPalette, ivec2(indexAt(uBack, vBackUV, x), 0), 0);
    vec4 front = texelFetch(uFrontPalette, ivec2(indexAt(uFront, vFrontUV, x), 0), 0);
    if (back.a == 0.0 && front.a == 0.0) discard;
    frag = vec4(back.rgb + front.a * (front.rgb - back.rgb), back.a);
}
)";

const char* kPalette4bTransFrag = R"(#version 330 core
in vec4 vColor;
in vec2 vUV;
uniform sampler2D uIndex;
uniform sampler2D uPalette;
uniform float uIndexWidth;
uniform vec4 uSelection;
uniform vec4 uSelectionState;
out vec4 frag;
void main() {
    int byteValue = int(floor(texture(uIndex, vUV).a * 255.0 + 0.5));
    int x = int(vUV.x * uIndexWidth);
    int index = (x & 1) != 0 ? (byteValue >> 4) : (byteValue & 15);
    if (index == 0) discard;
    vec4 colour = texelFetch(uPalette, ivec2(index, 0), 0);
    if (uSelectionState.y != 0.0) {
        float alpha = colour.a * uSelectionState.x;
        vec3 rgb = mix(colour.rgb, uSelection.rgb, uSelection.a);
        if (uSelectionState.z != 0.0) rgb = mix(uSelection.rgb, rgb, uSelectionState.x);
        frag = vec4(rgb, alpha);
    } else {
        frag = colour;
    }
}
)";

// ClearScreen_v (EBOOT 0x41cc48): o0 = (aPosition.xyz, 1) in clip space, colour = the
// aColor uniform (c467, the list colour). ClearScreen_f and ClearScreenBlend_f share one
// fragment program (0x42cb78) that outputs that colour unmodified.
const char* kClearScreenVert = R"(#version 330 core
layout(location=0) in vec2 aPos;
layout(location=3) in float aZ;
uniform vec4 aColor;
out vec4 vColor;
void main() {
    gl_Position = vec4(aPos, aZ, 1.0);
    vColor = aColor;
}
)";

const char* kClearScreenFrag = R"(#version 330 core
in vec4 vColor;
out vec4 frag;
void main() { frag = vColor; }
)";

const char* kFrag = R"(#version 330 core
in vec4 vColor;
in vec2 vUV;
uniform sampler2D uTex;
uniform int uTextured;
uniform vec4 uDist;
uniform vec4 uSelection;
uniform vec4 uSelectionState;
out vec4 frag;
void main() {
    // Textures are premultiplied, so filtering never blends in transparent texels' RGB.
    vec4 c = vec4(vColor.rgb * vColor.a, vColor.a);
    if (uTextured != 0) {
        vec4 texel = texture(uTex, vUV);
        if (uDist.y > uDist.x) {
            // TextureDist_f (0x41f358) kills fragments at or below its discard level.
            float distance = texel.a > 0.0 ? texel.r / texel.a : 0.0;
            float coverage = smoothstep(uDist.x, uDist.y, distance);
            if (coverage <= 0.0) discard;
            c *= coverage;
        } else {
            // TextureTrans_f (0x41ffa8) and the palette programs kill fully transparent
            // texels, so they neither blend nor write depth.
            if (texel.a <= 0.0) discard;
            c *= texel;
        }
    }
    if (uSelectionState.y != 0.0) {
        if (uTextured != 0 && uDist.y <= uDist.x) {
            vec4 texel = texture(uTex, vUV);
            if (texel.a <= 0.0) discard;
            float alpha = texel.a * uSelectionState.x;
            vec3 rgb = mix(texel.rgb / texel.a, uSelection.rgb, uSelection.a);
            if (uSelectionState.z != 0.0) rgb = mix(uSelection.rgb, rgb, uSelectionState.x);
            c = vec4(rgb * alpha, alpha);
        } else {
            float alpha = c.a * uSelectionState.x;
            c = vec4(mix(vColor.rgb, uSelection.rgb, uSelection.a) * alpha, alpha);
        }
    }
    frag = c;
}
)";

} // namespace

bool Draw::init(void* sdlWindow) {
    window_ = sdlWindow;
    gl_ = SDL_GL_CreateContext(static_cast<SDL_Window*>(sdlWindow));
    if (!gl_) return false;
    SDL_GL_SetSwapInterval(1);
    if (!loadGL()) return false;
    unsigned vs = compile(GL_VERTEX_SHADER, kVert);
    unsigned fs = compile(GL_FRAGMENT_SHADER, kFrag);
    program_ = pCreateProgram();
    pAttach(program_, vs);
    pAttach(program_, fs);
    pLink(program_);
    int ok = 0;
    pGetProgramiv(program_, GL_LINK_STATUS, &ok);
    if (!ok) return false;
    unsigned pvs = compile(GL_VERTEX_SHADER, kPlayerGetVert);
    playerGet_ = pCreateProgram();
    pAttach(playerGet_, pvs);
    pAttach(playerGet_, fs);
    pLink(playerGet_);
    pGetProgramiv(playerGet_, GL_LINK_STATUS, &ok);
    if (!ok) return false;
    unsigned ovs = compile(GL_VERTEX_SHADER, kPaletteOverlayVert);
    unsigned ofs = compile(GL_FRAGMENT_SHADER, kPaletteOverlayFrag);
    paletteOverlay_ = pCreateProgram();
    pAttach(paletteOverlay_, ovs);
    pAttach(paletteOverlay_, ofs);
    pLink(paletteOverlay_);
    pGetProgramiv(paletteOverlay_, GL_LINK_STATUS, &ok);
    if (!ok) return false;
    unsigned p4fs = compile(GL_FRAGMENT_SHADER, kPalette4bTransFrag);
    palette4bTrans_ = pCreateProgram();
    pAttach(palette4bTrans_, vs);
    pAttach(palette4bTrans_, p4fs);
    pLink(palette4bTrans_);
    pGetProgramiv(palette4bTrans_, GL_LINK_STATUS, &ok);
    if (!ok) return false;
    unsigned cvs = compile(GL_VERTEX_SHADER, kClearScreenVert);
    unsigned cfs = compile(GL_FRAGMENT_SHADER, kClearScreenFrag);
    clearScreen_ = pCreateProgram();
    pAttach(clearScreen_, cvs);
    pAttach(clearScreen_, cfs);
    pLink(clearScreen_);
    pGetProgramiv(clearScreen_, GL_LINK_STATUS, &ok);
    if (!ok) return false;
    locClearColour_ = pGetUniform(clearScreen_, "aColor");
    unsigned gfs = compile(GL_FRAGMENT_SHADER, kOutputGammaFrag);
    gammaProgram_ = pCreateProgram();
    pAttach(gammaProgram_, cvs);
    pAttach(gammaProgram_, gfs);
    pLink(gammaProgram_);
    pGetProgramiv(gammaProgram_, GL_LINK_STATUS, &ok);
    if (!ok) return false;
    locGamma_ = pGetUniform(gammaProgram_, "uGamma");
    pUseProgram(gammaProgram_);
    pUniform1i(pGetUniform(gammaProgram_, "uFrame"), 0);
    unsigned sfs = compile(GL_FRAGMENT_SHADER, kScaledOutputFrag);
    scaleProgram_ = pCreateProgram();
    pAttach(scaleProgram_, cvs);
    pAttach(scaleProgram_, sfs);
    pLink(scaleProgram_);
    pGetProgramiv(scaleProgram_, GL_LINK_STATUS, &ok);
    if (!ok) return false;
    locScaleGamma_ = pGetUniform(scaleProgram_, "uGamma");
    locScaleRect_ = pGetUniform(scaleProgram_, "uRect");
    pUseProgram(scaleProgram_);
    pUniform1i(pGetUniform(scaleProgram_, "uFrame"), 0);
    pDeleteShader(sfs);
    pDeleteShader(gfs);
    pDeleteShader(vs);
    pDeleteShader(pvs);
    pDeleteShader(fs);
    pDeleteShader(ovs);
    pDeleteShader(ofs);
    pDeleteShader(p4fs);
    pDeleteShader(cvs);
    pDeleteShader(cfs);
    locPlayerGetVWP_ = pGetUniform(playerGet_, "aViewWorldProjection");
    locPlayerGetPulse_ = pGetUniform(playerGet_, "uPulse");
    locPaletteOverlayVWP_ = pGetUniform(paletteOverlay_, "aViewWorldProjection");
    locPaletteOverlaySize_ = pGetUniform(paletteOverlay_, "uFrontScale");
    locPaletteOverlayWidth_ = pGetUniform(paletteOverlay_, "uBackWidth");
    locPaletteOverlayZ_ = pGetUniform(paletteOverlay_, "uZ");
    locPaletteOverlayBack_ = pGetUniform(paletteOverlay_, "uBack");
    locPaletteOverlayFront_ = pGetUniform(paletteOverlay_, "uFront");
    locPaletteOverlayBackPalette_ = pGetUniform(paletteOverlay_, "uBackPalette");
    locPaletteOverlayFrontPalette_ = pGetUniform(paletteOverlay_, "uFrontPalette");
    locPalette4bTransVWP_ = pGetUniform(palette4bTrans_, "aViewWorldProjection");
    locPalette4bTransIndex_ = pGetUniform(palette4bTrans_, "uIndex");
    locPalette4bTransPalette_ = pGetUniform(palette4bTrans_, "uPalette");
    locPalette4bTransWidth_ = pGetUniform(palette4bTrans_, "uIndexWidth");
    locPalette4bTransSelection_ = pGetUniform(palette4bTrans_, "uSelection");
    locPalette4bTransSelectionState_ = pGetUniform(palette4bTrans_, "uSelectionState");
    pUseProgram(playerGet_);
    pUniform1i(pGetUniform(playerGet_, "uTextured"), 0);
    pUniform4f(pGetUniform(playerGet_, "uSelectionState"), 1, 0, 0, 0);
    locViewWorldProjection_ = pGetUniform(program_, "aViewWorldProjection");
    locSampler_ = pGetUniform(program_, "uTex");
    locTextured_ = pGetUniform(program_, "uTextured");
    locDist_ = pGetUniform(program_, "uDist");
    locSelection_ = pGetUniform(program_, "uSelection");
    locSelectionState_ = pGetUniform(program_, "uSelectionState");
    pGenVao(1, &vao_);
    pGenBuf(1, &vbo_);
    pBindVao(vao_);
    pBindBuf(GL_ARRAY_BUFFER, vbo_);
    pEnableAttr(0);
    pEnableAttr(1);
    pEnableAttr(2);
    pEnableAttr(3);
    pAttrPtr(0, 2, GL_FLOAT, GL_FALSE, sizeof(DrawVert), reinterpret_cast<void*>(0));
    pAttrPtr(1, 4, GL_FLOAT, GL_FALSE, sizeof(DrawVert), reinterpret_cast<void*>(sizeof(float) * 2));
    pAttrPtr(2, 2, GL_FLOAT, GL_FALSE, sizeof(DrawVert), reinterpret_cast<void*>(sizeof(float) * 6));
    pAttrPtr(3, 1, GL_FLOAT, GL_FALSE, sizeof(DrawVert), reinterpret_cast<void*>(sizeof(float) * 8));
    textures_.push_back(0);
    ready_ = true;
    glEnable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
    glEnable(GL_MULTISAMPLE);
    if (!SDL_GL_GetAttribute(SDL_GL_MULTISAMPLESAMPLES, &samples_)) samples_ = 0;
    return true;
}

void Draw::shutdown() {
    if (gl_) releaseScene();
    if (gl_) SDL_GL_DestroyContext(static_cast<SDL_GLContext>(gl_));
    gl_ = nullptr;
    ready_ = false;
    gammaTexture_ = 0;
    gammaWidth_ = gammaHeight_ = 0;
    framebufferGammaApplied_ = false;
}

namespace {

const uint8_t* premultiplied(const uint8_t* rgba, int w, int h, std::vector<uint8_t>& out) {
    if (!rgba) return nullptr;
    const size_t bytes = (size_t)w * (size_t)h * 4;
    out.assign(rgba, rgba + bytes);
    for (size_t i = 0; i < bytes; i += 4) {
        const unsigned a = out[i + 3];
        if (a == 255) continue;
        for (int c = 0; c < 3; ++c) out[i + c] = (uint8_t)((out[i + c] * a + 127) / 255);
    }
    return out.data();
}

} // namespace

int Draw::upload(const uint8_t* rgba, int w, int h) {
    if (!ready_ || w <= 0 || h <= 0) return 0;
    std::vector<uint8_t> pixels;
    rgba = premultiplied(rgba, w, h, pixels);
    unsigned tex = 0;
    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
    textures_.push_back(tex);
    return (int)textures_.size() - 1;
}

int Draw::uploadRaw(const uint8_t* rgba, int w, int h) {
    if (!ready_ || !rgba || w <= 0 || h <= 0) return 0;
    unsigned tex = 0;
    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
    textures_.push_back(tex);
    return (int)textures_.size() - 1;
}

void Draw::replace(int id, const uint8_t* rgba, int w, int h) {
    if (!ready_ || !rgba || w <= 0 || h <= 0) return;
    if (id <= 0 || id >= (int)textures_.size() || !textures_[id]) return;
    std::vector<uint8_t> pixels;
    rgba = premultiplied(rgba, w, h, pixels);
    glBindTexture(GL_TEXTURE_2D, textures_[id]);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
}

void Draw::destroyTexture(int id) {
    if (id <= 0 || id >= (int)textures_.size() || !textures_[id]) return;
    glDeleteTextures(1, &textures_[id]);
    textures_[id] = 0;
}

void Draw::clearCommands() { cmds_.clear(); }

void Draw::setOutputRect(int x, int y, int width, int height, int framebufferW, int framebufferH) {
    outX_ = std::max(0, x);
    outY_ = std::max(0, y);
    outW_ = width;
    outH_ = height;
    fbW_ = framebufferW;
    fbH_ = framebufferH;
}

void Draw::setRenderSize(int width, int height) {
    renderW_ = width > 0 && height > 0 ? width : 0;
    renderH_ = renderW_ ? height : 0;
}

void Draw::releaseScene() {
    if (sceneFbo_) pDeleteFramebuffers(1, &sceneFbo_);
    if (resolveFbo_) pDeleteFramebuffers(1, &resolveFbo_);
    if (sceneColour_) pDeleteRenderbuffers(1, &sceneColour_);
    if (sceneDepth_) pDeleteRenderbuffers(1, &sceneDepth_);
    if (resolveTexture_) glDeleteTextures(1, &resolveTexture_);
    sceneFbo_ = resolveFbo_ = sceneColour_ = sceneDepth_ = resolveTexture_ = 0;
    sceneW_ = sceneH_ = 0;
}

bool Draw::ensureScene() {
    if (sceneFbo_ && sceneW_ == renderW_ && sceneH_ == renderH_) return true;
    releaseScene();
    int maxSamples = 0;
    glGetIntegerv(GL_MAX_SAMPLES, &maxSamples);
    const int samples = std::clamp(samples_, 0, std::max(0, maxSamples));
    pGenRenderbuffers(1, &sceneColour_);
    pBindRenderbuffer(GL_RENDERBUFFER, sceneColour_);
    pRenderbufferStorageMultisample(GL_RENDERBUFFER, samples, GL_RGBA8, renderW_, renderH_);
    pGenRenderbuffers(1, &sceneDepth_);
    pBindRenderbuffer(GL_RENDERBUFFER, sceneDepth_);
    pRenderbufferStorageMultisample(GL_RENDERBUFFER, samples, GL_DEPTH24_STENCIL8, renderW_, renderH_);
    pBindRenderbuffer(GL_RENDERBUFFER, 0);
    pGenFramebuffers(1, &sceneFbo_);
    pBindFramebuffer(GL_FRAMEBUFFER, sceneFbo_);
    pFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, sceneColour_);
    pFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER, sceneDepth_);
    bool complete = pCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
    glGenTextures(1, &resolveTexture_);
    glBindTexture(GL_TEXTURE_2D, resolveTexture_);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, renderW_, renderH_, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    pGenFramebuffers(1, &resolveFbo_);
    pBindFramebuffer(GL_FRAMEBUFFER, resolveFbo_);
    pFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, resolveTexture_, 0);
    complete = complete && pCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
    pBindFramebuffer(GL_FRAMEBUFFER, 0);
    if (!complete) {
        SDL_Log("offscreen %dx%d target unavailable; rendering at the window size", renderW_, renderH_);
        releaseScene();
        renderW_ = renderH_ = 0;
        return false;
    }
    sceneW_ = renderW_;
    sceneH_ = renderH_;
    return true;
}

void Draw::resolveScene() {
    pBindFramebuffer(GL_READ_FRAMEBUFFER, sceneFbo_);
    pBindFramebuffer(GL_DRAW_FRAMEBUFFER, resolveFbo_);
    pBlitFramebuffer(0, 0, sceneW_, sceneH_, 0, 0, sceneW_, sceneH_, GL_COLOR_BUFFER_BIT, GL_NEAREST);
    pBindFramebuffer(GL_FRAMEBUFFER, resolveFbo_);
}

void Draw::presentScene() {
    pBindFramebuffer(GL_FRAMEBUFFER, 0);
    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_BLEND);
    glViewport(0, 0, fbW_, fbH_);
    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    glViewport(outX_, outY_, outW_, outH_);
    pUseProgram(scaleProgram_);
    pUniform1f(locScaleGamma_, outputGamma_);
    pUniform4f(locScaleRect_, (float)outX_, (float)outY_, (float)outW_, (float)outH_);
    pActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, resolveTexture_);
    const DrawVert triangle[] = {{-1, -1}, {3, -1}, {-1, 3}};
    pBindBuf(GL_ARRAY_BUFFER, vbo_);
    pBufferData(GL_ARRAY_BUFFER, sizeof triangle, triangle, GL_STREAM_DRAW);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    glEnable(GL_BLEND);
}

bool Draw::capture(std::vector<uint8_t>& pixels, int& width, int& height) {
    if (!ready_) return false;
    if (renderW_ > 0) {
        width = renderW_;
        height = renderH_;
    } else {
        if (!SDL_GetWindowSizeInPixels(static_cast<SDL_Window*>(window_), &width, &height) ||
            width <= 0 || height <= 0) return false;
        width -= 2 * outX_;
        height -= 2 * outY_;
    }
    if (width <= 0 || height <= 0) return false;
    flush(width, height, -1, 1, -1, 1, &pixels, false);
    return !pixels.empty();
}

void Draw::addClear(float r, float g, float b, float a, int flags) {
    DrawCmd c;
    c.type = DrawCmd::Clear;
    c.clearFlags = flags;
    c.r = r;
    c.g = g;
    c.b = b;
    c.a = a;
    cmds_.push_back(std::move(c));
}

void Draw::addDepthClear() {
    DrawCmd c;
    c.type = DrawCmd::ClearDepth;
    cmds_.push_back(std::move(c));
}

void Draw::addTriangles(int texture, std::span<const DrawVert> verts, float left, float right, float bottom, float top,
                        float distLo, float distHi, const DrawSelection& selection, const DrawWorld& world,
                        const DrawDepth& depth, const DrawProgram& program, const DrawStencil& stencil) {
    if (verts.empty()) return;
    auto sameBatch = [](const DrawCmd& c, float l, float r, float b, float t, float d0, float d1) {
        return c.left == l && c.right == r && c.bottom == b && c.top == t && c.distLo == d0 && c.distHi == d1;
    };
    if (!cmds_.empty() && cmds_.back().type == DrawCmd::Triangles && cmds_.back().texture == texture &&
        cmds_.back().selection == selection && cmds_.back().world == world && cmds_.back().depth == depth &&
        cmds_.back().program == program && cmds_.back().stencil == stencil && sameBatch(cmds_.back(), left, right, bottom, top, distLo, distHi)) {
        cmds_.back().verts.insert(cmds_.back().verts.end(), verts.begin(), verts.end());
        return;
    }
    DrawCmd c;
    c.type = DrawCmd::Triangles;
    c.texture = texture;
    c.left = left;
    c.right = right;
    c.bottom = bottom;
    c.top = top;
    c.distLo = distLo;
    c.distHi = distHi;
    c.selection = selection;
    c.world = world;
    c.depth = depth;
    c.program = program;
    c.stencil = stencil;
    c.verts.assign(verts.begin(), verts.end());
    cmds_.push_back(std::move(c));
}

void Draw::flush(int width, int height, float left, float right, float bottom, float top,
                 std::vector<uint8_t>* capture, bool present) {
    if (!ready_) {
        cmds_.clear();
        return;
    }
    const bool colourChanged = std::any_of(cmds_.begin(), cmds_.end(), [](const DrawCmd& cmd) {
        return (cmd.type == DrawCmd::Clear && (cmd.clearFlags & ColourSurface)) ||
               (cmd.type == DrawCmd::Triangles && !cmd.verts.empty());
    });
    const bool offscreen = renderW_ > 0 && ensureScene();
    const int viewX = offscreen ? 0 : outX_, viewY = offscreen ? 0 : outY_;
    if (offscreen) {
        width = renderW_;
        height = renderH_;
    }
    pBindFramebuffer(GL_FRAMEBUFFER, offscreen ? sceneFbo_ : 0);
    const bool letterboxed = !offscreen && (outX_ > 0 || outY_ > 0);
    if (letterboxed && colourChanged) {
        glViewport(0, 0, fbW_, fbH_);
        glClearColor(0, 0, 0, 1);
        glEnable(GL_SCISSOR_TEST);
        const int right = outX_ + width, top = outY_ + height;
        const int borders[][4] = {
            {0, 0, outX_, fbH_}, {right, 0, std::max(0, fbW_ - right), fbH_},
            {outX_, 0, width, outY_}, {outX_, top, width, std::max(0, fbH_ - top)}
        };
        for (const auto& border : borders) {
            if (border[2] <= 0 || border[3] <= 0) continue;
            glScissor(border[0], border[1], border[2], border[3]);
            glClear(GL_COLOR_BUFFER_BIT);
        }
        glScissor(outX_, outY_, width, height);
    }
    glViewport(viewX, viewY, width, height);
    // Map this frame's z extent onto the depth range; larger z is nearer (LEQUAL passes).
    float zMin = 0, zMax = 0;
    bool anyZ = false;
    auto extend = [&](float z) {
        if (!std::isfinite(z)) return;
        zMin = anyZ ? std::min(zMin, z) : z;
        zMax = anyZ ? std::max(zMax, z) : z;
        anyZ = true;
    };
    for (const auto& cmd : cmds_) {
        if (cmd.type != DrawCmd::Triangles || cmd.verts.empty()) continue;
        if (cmd.program.id == DrawProgram::PlayerGet || cmd.program.id == DrawProgram::Palette4bOverlay ||
            cmd.program.id == DrawProgram::Palette4bTrans)
            extend(cmd.program.z);
        else for (const auto& v : cmd.verts) extend(v.z);
    }
    const float margin = std::max(1.0f, (zMax - zMin) * 0.01f);
    zMin -= margin;
    zMax += margin;
    const DepthRange depthRange{-2.0f / (zMax - zMin), 1.0f + 2.0f * zMin / (zMax - zMin)};
    glDepthMask(GL_TRUE);
    glClearDepth(1.0);
    glStencilMask(0xff);
    glClearStencil(0);
    glClear(GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
    glDisable(GL_STENCIL_TEST);
    pUseProgram(program_);
    setViewWorldProjection(locViewWorldProjection_, left, right, bottom, top, {});
    pUniform1i(locSampler_, 0);
    pBindVao(vao_);
    auto applyDepth = [](const DrawDepth& depth) {
        if (!depth.test && !depth.write) {
            glDisable(GL_DEPTH_TEST);
            return;
        }
        // GL only writes depth while the test is enabled; ALWAYS keeps untested writes.
        glEnable(GL_DEPTH_TEST);
        glDepthFunc(depth.test ? (depth.strict ? GL_LESS : GL_LEQUAL) : GL_ALWAYS);
        glDepthMask(depth.write ? GL_TRUE : GL_FALSE);
    };
    // VIDEOPARAMS_* index -> GL enum (ELF table 0x36b3a4).
    auto stencilEnum = [](int index) -> GLenum {
        static const GLenum table[] = {GL_KEEP, GL_KEEP, GL_ZERO, GL_REPLACE, GL_INCR, GL_DECR, GL_INVERT,
                                       GL_NEVER, GL_LESS, GL_LEQUAL, GL_GREATER, GL_GEQUAL, GL_EQUAL,
                                       GL_NOTEQUAL, GL_ALWAYS};
        return index >= 0 && index < (int)(sizeof(table) / sizeof(table[0])) ? table[index] : GL_KEEP;
    };
    auto applyStencil = [&](const DrawStencil& stencil) {
        const GLboolean colour = stencil.colourWrite ? GL_TRUE : GL_FALSE;
        glColorMask(colour, colour, colour, colour);
        if (!stencil.enabled) {
            glDisable(GL_STENCIL_TEST);
            return;
        }
        glEnable(GL_STENCIL_TEST);
        glStencilMask(0xff);
        glStencilFunc(stencilEnum(stencil.func), stencil.ref & 0xff, (GLuint)(stencil.mask & 0xff));
        glStencilOp(stencilEnum(stencil.sfail), stencilEnum(stencil.zfail), stencilEnum(stencil.zpass));
    };
    for (auto& cmd : cmds_) {
        if (cmd.type == DrawCmd::ClearDepth) {
            glDepthMask(GL_TRUE);
            glClear(GL_DEPTH_BUFFER_BIT);
            continue;
        }
        if (cmd.type == DrawCmd::Clear) {
            // ELF 0x450b4 with ClearScreenShader (renderer+0x8118) or, for the blend bit,
            // ClearScreenBlendShader (+0x811c): the triangle (-1,-1), (3,-1), (-1,3) at z 1.
            // The depth test is on with func ALWAYS; colour, depth and stencil writes follow
            // the flags (0x30a1fc, 0x30a144, 0x30a02c). The blend program's fragment record
            // enables SRC_ALPHA, ONE_MINUS_SRC_ALPHA for colour and alpha (ELF 0x54958); the
            // opaque one disables blending. 
            const int flags = cmd.clearFlags;
            pUseProgram(clearScreen_);
            pUniform4f(locClearColour_, cmd.r, cmd.g, cmd.b, cmd.a);
            glEnable(GL_DEPTH_TEST);
            glDepthFunc(GL_ALWAYS);
            glDepthMask((flags & DepthSurface) ? GL_TRUE : GL_FALSE);
            const GLboolean colour = (flags & ColourSurface) ? GL_TRUE : GL_FALSE;
            glColorMask(colour, colour, colour, colour);
            // The stencil bit writes ALWAYS/REPLACE with reference 0 (record 0x36b3e0).
            if (flags & StencilSurface) {
                glEnable(GL_STENCIL_TEST);
                glStencilMask(0xff);
                glStencilFunc(GL_ALWAYS, 0, 0xff);
                glStencilOp(GL_REPLACE, GL_REPLACE, GL_REPLACE);
            } else {
                glDisable(GL_STENCIL_TEST);
            }
            if (flags & BlendSurface) glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
            else glDisable(GL_BLEND);
            DrawVert v[3];
            const float xy[6] = {-1, -1, 3, -1, -1, 3};
            for (int i = 0; i < 3; ++i) {
                v[i].x = xy[i * 2];
                v[i].y = xy[i * 2 + 1];
                v[i].z = 1;
            }
            pBindBuf(GL_ARRAY_BUFFER, vbo_);
            pBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)sizeof(v), v, GL_STREAM_DRAW);
            glDrawArrays(GL_TRIANGLES, 0, 3);
            glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
            glEnable(GL_BLEND);
            glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
            pUseProgram(program_);
            continue;
        }
        if (cmd.program.id == DrawProgram::Palette4bOverlay) {
            pUseProgram(paletteOverlay_);
            setViewWorldProjection(locPaletteOverlayVWP_, cmd.left, cmd.right, cmd.bottom, cmd.top, cmd.world,
                                   depthRange);
            pUniform1i(locPaletteOverlayBack_, 0);
            pUniform1i(locPaletteOverlayFront_, 1);
            pUniform1i(locPaletteOverlayBackPalette_, 2);
            pUniform1i(locPaletteOverlayFrontPalette_, 3);
            pUniform1f(locPaletteOverlayWidth_, cmd.program.backWidth);
            pUniform2f(locPaletteOverlaySize_, cmd.program.frontScaleX, cmd.program.frontScaleY);
            pUniform1f(locPaletteOverlayZ_, cmd.program.z);
            const int ids[] = {cmd.texture, cmd.program.frontIndex, cmd.program.backPalette,
                               cmd.program.frontPalette};
            for (int unit = 0; unit < 4; ++unit) {
                pActiveTexture(GL_TEXTURE0 + unit);
                const int id = ids[unit];
                glBindTexture(GL_TEXTURE_2D, id > 0 && id < (int)textures_.size() ? textures_[id] : 0);
            }
            glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
            applyDepth(cmd.depth);
            applyStencil(cmd.stencil);
            pBindBuf(GL_ARRAY_BUFFER, vbo_);
            pBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(cmd.verts.size() * sizeof(DrawVert)), cmd.verts.data(),
                        GL_STREAM_DRAW);
            glDrawArrays(GL_TRIANGLES, 0, (GLsizei)cmd.verts.size());
            glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
            pActiveTexture(GL_TEXTURE0);
            pUseProgram(program_);
            continue;
        }
        if (cmd.program.id == DrawProgram::Palette4bTrans) {
            pUseProgram(palette4bTrans_);
            setViewWorldProjection(locPalette4bTransVWP_, cmd.left, cmd.right, cmd.bottom, cmd.top, cmd.world,
                                   depthRange);
            pUniform1i(locPalette4bTransIndex_, 0);
            pUniform1i(locPalette4bTransPalette_, 1);
            pUniform1f(locPalette4bTransWidth_, cmd.program.indexWidth);
            pUniform4f(locPalette4bTransSelection_, cmd.selection.r, cmd.selection.g, cmd.selection.b,
                       cmd.selection.pulse);
            pUniform4f(locPalette4bTransSelectionState_, cmd.selection.alpha,
                       cmd.selection.enabled ? 1 : 0, cmd.selection.palette4 ? 1 : 0, 0);
            const int ids[] = {cmd.texture, cmd.program.palette};
            for (int unit = 0; unit < 2; ++unit) {
                pActiveTexture(GL_TEXTURE0 + unit);
                const int id = ids[unit];
                glBindTexture(GL_TEXTURE_2D, id > 0 && id < (int)textures_.size() ? textures_[id] : 0);
            }
            glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
            applyDepth(cmd.depth);
            applyStencil(cmd.stencil);
            pBindBuf(GL_ARRAY_BUFFER, vbo_);
            pBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(cmd.verts.size() * sizeof(DrawVert)), cmd.verts.data(),
                        GL_STREAM_DRAW);
            glDrawArrays(GL_TRIANGLES, 0, (GLsizei)cmd.verts.size());
            glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
            pActiveTexture(GL_TEXTURE0);
            pUseProgram(program_);
            continue;
        }
        if (cmd.verts.empty()) continue;
        if (cmd.program.id == DrawProgram::PlayerGet) {
            pUseProgram(playerGet_);
            setViewWorldProjection(locPlayerGetVWP_, cmd.left, cmd.right, cmd.bottom, cmd.top, cmd.world, depthRange);
            pUniform3f(locPlayerGetPulse_, cmd.program.pulsePerc, cmd.program.pulseDir, cmd.program.z);
            applyDepth(cmd.depth);
            applyStencil(cmd.stencil);
            pBindBuf(GL_ARRAY_BUFFER, vbo_);
            pBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(cmd.verts.size() * sizeof(DrawVert)), cmd.verts.data(),
                        GL_STREAM_DRAW);
            glDrawArrays(GL_TRIANGLES, 0, (GLsizei)cmd.verts.size());
            pUseProgram(program_);
            continue;
        }
        setViewWorldProjection(locViewWorldProjection_, cmd.left, cmd.right, cmd.bottom, cmd.top, cmd.world,
                               depthRange);
        applyDepth(cmd.depth);
        applyStencil(cmd.stencil);
        pUniform4f(locSelection_, cmd.selection.r, cmd.selection.g, cmd.selection.b, cmd.selection.pulse);
        pUniform4f(locSelectionState_, cmd.selection.alpha, cmd.selection.enabled ? 1 : 0,
                   cmd.selection.palette4 ? 1 : 0, 0);
        if (locDist_ >= 0) pUniform4f(locDist_, cmd.distLo, cmd.distHi, 0, 0);
        pBindBuf(GL_ARRAY_BUFFER, vbo_);
        pBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(cmd.verts.size() * sizeof(DrawVert)), cmd.verts.data(), GL_STREAM_DRAW);
        const bool textured = cmd.texture > 0 && cmd.texture < (int)textures_.size() && textures_[cmd.texture];
        pUniform1i(locTextured_, textured ? 1 : 0);
        if (textured) {
            pActiveTexture(GL_TEXTURE0);
            glBindTexture(GL_TEXTURE_2D, textures_[cmd.texture]);
        }
        glDrawArrays(GL_TRIANGLES, 0, (GLsizei)cmd.verts.size());
    }
    cmds_.clear();
    glDisable(GL_STENCIL_TEST);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glDisable(GL_DEPTH_TEST);
    glDepthMask(GL_TRUE);
    if (colourChanged) framebufferGammaApplied_ = false;
    if (offscreen) framebufferGammaApplied_ = false;
    const bool applyGamma = !offscreen && outputGamma_ != 1 && (present || capture) && !framebufferGammaApplied_;
    if (applyGamma) {
        // Display gamma follows all blending, without changing the MSAA/depth/stencil target.
        const int framebufferWidth = fbW_ > 0 ? fbW_ : width;
        const int framebufferHeight = fbH_ > 0 ? fbH_ : height;
        pActiveTexture(GL_TEXTURE0);
        if (!gammaTexture_) glGenTextures(1, &gammaTexture_);
        glBindTexture(GL_TEXTURE_2D, gammaTexture_);
        if (gammaWidth_ != framebufferWidth || gammaHeight_ != framebufferHeight) {
            glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, framebufferWidth, framebufferHeight,
                         0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
            gammaWidth_ = framebufferWidth;
            gammaHeight_ = framebufferHeight;
        }
        glCopyTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 0, 0, framebufferWidth, framebufferHeight);
        glDisable(GL_SCISSOR_TEST);
        glDisable(GL_BLEND);
        glViewport(0, 0, framebufferWidth, framebufferHeight);
        pUseProgram(gammaProgram_);
        pUniform1f(locGamma_, outputGamma_);
        const DrawVert triangle[] = {{-1, -1}, {3, -1}, {-1, 3}};
        pBindBuf(GL_ARRAY_BUFFER, vbo_);
        pBufferData(GL_ARRAY_BUFFER, sizeof triangle, triangle, GL_STREAM_DRAW);
        glDrawArrays(GL_TRIANGLES, 0, 3);
        glEnable(GL_BLEND);
        glViewport(outX_, outY_, width, height);
        framebufferGammaApplied_ = true;
    }
    const bool shotRequested = present && std::getenv("SS_SHOT");
    if (offscreen && (capture || shotRequested)) resolveScene();
    if (capture) {
        capture->resize((size_t)width * height * 4);
        glReadPixels(viewX, viewY, width, height, GL_RGBA, GL_UNSIGNED_BYTE, capture->data());
        if (offscreen && outputGamma_ != 1) {
            uint8_t curve[256];
            for (int i = 0; i < 256; ++i)
                curve[i] = (uint8_t)std::lround(std::pow(i / 255.0f, outputGamma_) * 255.0f);
            for (size_t i = 0; i < capture->size(); i += 4)
                for (int c = 0; c < 3; ++c) (*capture)[i + c] = curve[(*capture)[i + c]];
        }
    }
    if (const char* shot = present ? std::getenv("SS_SHOT") : nullptr) {
        static int shots = 0;
        const char* frame = std::getenv("SS_SHOT_FRAME");
        ++shots; bool hit = false; std::string path = shot;
        for (const char* f = frame ? frame : "40"; *f; ) { if (std::atoi(f) == shots) hit = true; while (*f && *f != ',') ++f; if (*f) ++f; }
        if (auto pos = path.find("%d"); pos != std::string::npos) path.replace(pos, 2, std::to_string(shots));
        if (hit) {
            std::vector<unsigned char> buf((size_t)width * (size_t)height * 3);
            glPixelStorei(GL_PACK_ALIGNMENT, 1);
            glReadPixels(viewX, viewY, width, height, GL_RGB, GL_UNSIGNED_BYTE, buf.data());
            std::ofstream out(path, std::ios::binary);
            out << "P6\n" << width << " " << height << "\n255\n";
            for (int y = height - 1; y >= 0; --y)
                out.write(reinterpret_cast<char*>(buf.data() + (size_t)y * width * 3), (std::streamsize)width * 3);
        }
    }
    if (applyGamma && !present) {
        glDisable(GL_SCISSOR_TEST);
        glDisable(GL_BLEND);
        glViewport(0, 0, gammaWidth_, gammaHeight_);
        pUseProgram(gammaProgram_);
        pUniform1f(locGamma_, 1);
        glDrawArrays(GL_TRIANGLES, 0, 3);
        glEnable(GL_BLEND);
        glViewport(outX_, outY_, width, height);
        framebufferGammaApplied_ = false;
    }
    if (letterboxed) glDisable(GL_SCISSOR_TEST);
    if (offscreen && present) {
        resolveScene();
        presentScene();
    }
    if (present) SDL_GL_SwapWindow(static_cast<SDL_Window*>(window_));
}
