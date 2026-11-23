#include "draw.hpp"

#include <algorithm>
#include <SDL3/SDL.h>
#include <GL/gl.h>
#include <GL/glext.h>

#include <cstdlib>
#include <cstring>
#include <fstream>
#include <type_traits>
#include <vector>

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
PFNGLUNIFORM1IPROC pUniform1i;
PFNGLDELETESHADERPROC pDeleteShader;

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
           load(pUniform1i, "glUniform1i") && load(pDeleteShader, "glDeleteShader");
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
layout(location=0) in vec2 aPos;
layout(location=1) in vec4 aColor;
layout(location=2) in vec2 aUV;
uniform vec4 uView;
out vec4 vColor;
out vec2 vUV;
void main() {
    float x = ((aPos.x - uView.x) / (uView.y - uView.x)) * 2.0 - 1.0;
    float y = ((aPos.y - uView.z) / (uView.w - uView.z)) * 2.0 - 1.0;
    gl_Position = vec4(x, y, 0.0, 1.0);
    vColor = aColor;
    vUV = aUV;
}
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
            float distance = texel.a > 0.0 ? texel.r / texel.a : 0.0;
            c *= smoothstep(uDist.x, uDist.y, distance);
        } else {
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
    pDeleteShader(vs);
    pDeleteShader(fs);
    locView_ = pGetUniform(program_, "uView");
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
    pAttrPtr(0, 2, GL_FLOAT, GL_FALSE, sizeof(DrawVert), reinterpret_cast<void*>(0));
    pAttrPtr(1, 4, GL_FLOAT, GL_FALSE, sizeof(DrawVert), reinterpret_cast<void*>(sizeof(float) * 2));
    pAttrPtr(2, 2, GL_FLOAT, GL_FALSE, sizeof(DrawVert), reinterpret_cast<void*>(sizeof(float) * 6));
    textures_.push_back(0);
    ready_ = true;
    glEnable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
    glEnable(GL_MULTISAMPLE);
    return true;
}

void Draw::shutdown() {
    if (gl_) SDL_GL_DestroyContext(static_cast<SDL_GLContext>(gl_));
    gl_ = nullptr;
    ready_ = false;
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

void Draw::setOutputRect(int x, int y, int framebufferW, int framebufferH) {
    outX_ = std::max(0, x);
    outY_ = std::max(0, y);
    fbW_ = framebufferW;
    fbH_ = framebufferH;
}

bool Draw::capture(std::vector<uint8_t>& pixels, int& width, int& height) {
    if (!ready_ || !SDL_GetWindowSizeInPixels(static_cast<SDL_Window*>(window_), &width, &height) ||
        width <= 0 || height <= 0) return false;
    width -= 2 * outX_;
    height -= 2 * outY_;
    if (width <= 0 || height <= 0) return false;
    flush(width, height, -1, 1, -1, 1, &pixels, false);
    return !pixels.empty();
}

void Draw::addClear(float r, float g, float b, float a) {
    DrawCmd c;
    c.type = DrawCmd::Clear;
    c.r = r;
    c.g = g;
    c.b = b;
    c.a = a;
    cmds_.push_back(std::move(c));
}
void Draw::addTriangles(int texture, const std::vector<DrawVert>& verts, float left, float right, float bottom, float top,
                        float distLo, float distHi, const DrawSelection& selection) {
    if (verts.empty()) return;
    auto sameBatch = [](const DrawCmd& c, float l, float r, float b, float t, float d0, float d1) {
        return c.left == l && c.right == r && c.bottom == b && c.top == t && c.distLo == d0 && c.distHi == d1;
    };
    if (!cmds_.empty() && cmds_.back().type == DrawCmd::Triangles && cmds_.back().texture == texture &&
        cmds_.back().selection == selection &&
        sameBatch(cmds_.back(), left, right, bottom, top, distLo, distHi)) {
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
    c.verts = verts;
    cmds_.push_back(std::move(c));
}

void Draw::flush(int width, int height, float left, float right, float bottom, float top,
                 std::vector<uint8_t>* capture, bool present) {
    if (!ready_) {
        cmds_.clear();
        return;
    }
    const bool letterboxed = outX_ > 0 || outY_ > 0;
    if (letterboxed) {
        glDisable(GL_SCISSOR_TEST);
        glViewport(0, 0, fbW_, fbH_);
        glClearColor(0, 0, 0, 1);
        glClear(GL_COLOR_BUFFER_BIT);
        glEnable(GL_SCISSOR_TEST);
        glScissor(outX_, outY_, width, height);
    }
    glViewport(outX_, outY_, width, height);
    pUseProgram(program_);
    pUniform4f(locView_, left, right, bottom, top);
    pUniform1i(locSampler_, 0);
    pBindVao(vao_);
    for (auto& cmd : cmds_) {
        if (cmd.type == DrawCmd::Clear) {
            pUniform4f(locSelectionState_, 1, 0, 0, 0);
            if (cmd.a >= 0.999f) {
                glClearColor(cmd.r, cmd.g, cmd.b, 1.f);
                glClear(GL_COLOR_BUFFER_BIT);
            } else {
                pUniform4f(locView_, -1.f, 1.f, -1.f, 1.f);
                pUniform1i(locTextured_, 0);
                DrawVert v[6];
                const float xy[12] = {-1, -1, 1, -1, 1, 1, -1, -1, 1, 1, -1, 1};
                for (int i = 0; i < 6; ++i) {
                    v[i].x = xy[i * 2];
                    v[i].y = xy[i * 2 + 1];
                    v[i].r = cmd.r;
                    v[i].g = cmd.g;
                    v[i].b = cmd.b;
                    v[i].a = cmd.a;
                }
                pBindBuf(GL_ARRAY_BUFFER, vbo_);
                pBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)sizeof(v), v, GL_STREAM_DRAW);
                glDrawArrays(GL_TRIANGLES, 0, 6);
            }
            continue;
        }
        if (cmd.verts.empty()) continue;
        pUniform4f(locView_, cmd.left, cmd.right, cmd.bottom, cmd.top);
        pUniform4f(locSelection_, cmd.selection.r, cmd.selection.g, cmd.selection.b, cmd.selection.pulse);
        pUniform4f(locSelectionState_, cmd.selection.alpha, cmd.selection.enabled ? 1 : 0,
                   cmd.selection.palette4 ? 1 : 0, 0);
        if (locDist_ >= 0) pUniform4f(locDist_, cmd.distLo, cmd.distHi, 0, 0);
        pBindBuf(GL_ARRAY_BUFFER, vbo_);
        pBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(cmd.verts.size() * sizeof(DrawVert)), cmd.verts.data(), GL_STREAM_DRAW);
        const bool textured = cmd.texture > 0 && cmd.texture < (int)textures_.size() && textures_[cmd.texture];
        pUniform1i(locTextured_, textured ? 1 : 0);
        if (textured) {
            glActiveTexture(GL_TEXTURE0);
            glBindTexture(GL_TEXTURE_2D, textures_[cmd.texture]);
        }
        glDrawArrays(GL_TRIANGLES, 0, (GLsizei)cmd.verts.size());
    }
    cmds_.clear();
    if (capture) {
        capture->resize((size_t)width * height * 4);
        glReadPixels(outX_, outY_, width, height, GL_RGBA, GL_UNSIGNED_BYTE, capture->data());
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
            glReadPixels(outX_, outY_, width, height, GL_RGB, GL_UNSIGNED_BYTE, buf.data());
            std::ofstream out(path, std::ios::binary);
            out << "P6\n" << width << " " << height << "\n255\n";
            for (int y = height - 1; y >= 0; --y)
                out.write(reinterpret_cast<char*>(buf.data() + (size_t)y * width * 3), (std::streamsize)width * 3);
        }
    }
    if (letterboxed) glDisable(GL_SCISSOR_TEST);
    if (present) SDL_GL_SwapWindow(static_cast<SDL_Window*>(window_));
}
