#include "audio.hpp"
#include "draw.hpp"
#include "fsa.hpp"
#include "gmFunctionObject.h"
#include "gmMachine.h"
#include "gmOperators.h"
#include "gmStringObject.h"
#include "gmTableObject.h"
#include "gmThread.h"
#include "vfs.hpp"

#include <SDL3/SDL.h>

#include <dirent.h>
#include <fcntl.h>
#include <linux/input.h>
#include <linux/joystick.h>
#include <sys/ioctl.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <png.h>
#include <zlib.h>

#include <cstdint>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <fstream>
#include <filesystem>
#include <iomanip>
#include <limits>
#include <map>
#include <sstream>
#include <string>

#include <ft2build.h>
#include FT_FREETYPE_H
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace {

int g_scriptExceptions = 0;

void GM_CDECL printCallback(gmMachine*, const char* text) {
    std::fprintf(stdout, "%s\n", text ? text : "");
}

bool GM_CDECL machineCallback(gmMachine* machine, gmMachineCommand command, const void* context) {
    if (command != MC_THREAD_EXCEPTION || !machine) return false;
    ++g_scriptExceptions;
    auto* thread = (gmThread*)context;
    std::fprintf(stderr, "GM exception in thread %d\n", thread ? thread->GetId() : -1);
    bool first = true;
    const char* entry;
    while ((entry = machine->GetLog().GetEntry(first)) != nullptr) std::fprintf(stderr, "GM: %s\n", entry);
    machine->GetLog().Reset();
    return false;
}

int GM_CDECL gm_loadScript(gmThread* a_thread) {
    GM_CHECK_NUM_PARAMS(1);
    gmMachine* machine = a_thread->GetMachine();
    const gmVariable* fnVar = a_thread->GetFunction();
    auto* fn = (gmFunctionObject*)GM_MOBJECT(machine, fnVar->m_value.m_ref);
    auto* vfs = (Vfs*)fn->m_cUserData;
    const char* path = a_thread->ParamString(0, "");
    const auto text = vfs->readText(path);
    if (!text) {
        machine->GetLog().LogEntry("ERROR: Could not load script %s", path);
        a_thread->PushInt(0);
        return GM_OK;
    }
    const int errors = machine->ExecuteString(text->c_str(), nullptr, true, path);
    a_thread->PushInt(errors ? 0 : 1);
    return errors ? GM_EXCEPTION : GM_OK;
}

int GM_CDECL gm_getOsid(gmThread* a_thread) {
    a_thread->PushInt(1);
    return GM_OK;
}

void replaceToken(std::string& text, const char* from, const char* to) {
    const size_t fromLen = std::strlen(from);
    const size_t toLen = std::strlen(to);
    for (size_t at = 0; (at = text.find(from, at)) != std::string::npos;) {
        text.replace(at, fromLen, to);
        at += toLen;
    }
}

Vfs* g_vfs = nullptr;

std::unordered_map<std::string, std::string> g_extraStrings;
bool g_extraStringsLoaded = false;
int g_tutorialMessageCount = 0;

void expandPlatformTokens(std::string& text) {
    replaceToken(text, "{ACCEPT}", "{CROSS}");
    replaceToken(text, "{JUMP}", "{CROSS}");
    replaceToken(text, "{CANCEL}", "{CIRCLE}");
    replaceToken(text, "{LSX}", "{LS}");
    replaceToken(text, "{LSY}", "{LS}");
    replaceToken(text, "{RSX}", "{RS}");
    replaceToken(text, "{RSY}", "{RS}");
}

void loadExtraStrings() {
    if (g_extraStringsLoaded || !g_vfs) return;
    g_extraStringsLoaded = true;
    const auto text = g_vfs->readText("localization/ExtraStrings.gm");
    if (!text) return;
    for (size_t at = 0; (at = text->find("_(\"", at)) != std::string::npos;) {
        at += 3;
        const size_t end = text->find("\")", at);
        if (end == std::string::npos) break;
        const std::string key = text->substr(at, end - at);
        g_extraStrings[key] = key;
        at = end + 2;
    }
}

int GM_CDECL gm_localize(gmThread* a_thread) {
    loadExtraStrings();
    std::string out = a_thread->ParamString(0, "");
    const auto found = g_extraStrings.find(out);
    if (found != g_extraStrings.end()) out = found->second;
    expandPlatformTokens(out);
    a_thread->PushNewString(out.c_str());
    return GM_OK;
}

int GM_CDECL gm_timeString(gmThread* a_thread) {
    const int seconds = (int)(std::max(0.0f, a_thread->ParamFloatOrInt(0, 0)) / 1000.0f);
    char text[32];
    std::snprintf(text, sizeof(text), "%d:%02d", seconds / 60, seconds % 60);
    a_thread->PushNewString(text);
    return GM_OK;
}

int GM_CDECL gm_packScore(gmThread* a_thread) {
    GM_CHECK_NUM_PARAMS(2);
    GM_CHECK_INT_PARAM(tokens, 0);
    GM_CHECK_INT_PARAM(milliseconds, 1);
    // PS3 scores sort ascending: inverted note count, then elapsed milliseconds.
    const uint64_t score = (uint64_t(32767LL - std::min(tokens, 32766)) << 32) |
                           uint64_t(int64_t(milliseconds));
    a_thread->PushNewString(std::to_string(score).c_str());
    return GM_OK;
}

int GM_CDECL gm_trace(gmThread* a_thread) {
    std::string line;
    char buffer[256];
    gmMachine* machine = a_thread->GetMachine();
    for (int i = 0; i < a_thread->GetNumParams(); ++i) {
        const char* part = a_thread->Param(i).AsString(machine, buffer, 256);
        if (part) line += part;
    }
    std::fprintf(stdout, "%s\n", line.c_str());
    return GM_OK;
}

double g_simMs = 0;
float g_updateInterval = 1000.0f / 60.0f;
int g_seqStep = -1;
int g_seqSteps = 32;
bool g_seqRunning = false;
bool g_seqPaused = false;
double g_seqAcc = 0;
double g_seqMs = 62.5;
float g_bpm = 120.0f;
int g_textPrints = 0;

struct SeqTrig {
    gmVariable action;
    bool looped = true;
};
std::vector<std::vector<SeqTrig>> g_seqTrigs;

int GM_CDECL gm_resetSimulationTimer(gmThread*) {
    g_simMs = 0;
    return GM_OK;
}

int GM_CDECL gm_getCurrentStep(gmThread* a_thread) {
    a_thread->PushInt(g_seqStep);
    return GM_OK;
}

int GM_CDECL gm_getUpdateInterval(gmThread* a_thread) {
    a_thread->PushFloat(g_updateInterval);
    return GM_OK;
}

int GM_CDECL gm_setSaveSystemSafe(gmThread*) {
    return GM_OK;
}

int GM_CDECL gm_registerFunctionCallbacks(gmThread* a_thread) {
    gmMachine* machine = a_thread->GetMachine();
    machine->GetGlobals()->Set(machine, "__ss_gameCallbacks", gmVariable(1));
    return GM_OK;
}

int GM_CDECL gm_coodrinatorIsOnline(gmThread* a_thread) {
    a_thread->PushInt(0);
    return GM_OK;
}

int GM_CDECL gm_coordinatorIsOnline(gmThread* a_thread) {
    a_thread->PushInt(0);
    return GM_OK;
}

gmTableObject* thisTable(gmThread* a_thread);
float fieldFloat(gmTableObject* table, gmMachine* machine, const char* key, float fallback);
gmVariable makeVec(gmMachine* machine, float x, float y);
bool vecXY(gmMachine* machine, const gmVariable& value, float& x, float& y);
void bindMethod(gmMachine* machine, gmTableObject* table, const char* name, gmCFunction fn);
int GM_CDECL gm_loadAnimation(gmThread* a_thread);
int GM_CDECL gm_dlDrawTexture(gmThread* a_thread);
int GM_CDECL gm_textureIsValid(gmThread* a_thread);
int GM_CDECL gm_getDimensions(gmThread* a_thread);

struct TexRec {
    int id = 0;
    int w = 128;
    int h = 128;
};
TexRec ensureTexture(const std::string& path);

struct Colour {
    float r = 1.0f;
    float g = 1.0f;
    float b = 1.0f;
    float a = 1.0f;
};

Draw* g_draw = nullptr;

struct HostAnim {
    std::vector<int> frames;
    std::vector<std::vector<uint8_t>> rgbaCache;
    std::vector<std::vector<uint8_t>> index;
    std::vector<int> frameW;
    std::vector<int> frameH;
    uint8_t pal[16][4]{};
    std::string path;
    int cur = 0;
    int srcW = 1;
    int srcH = 1;
    double acc = 0;
    double playMs = -1;
    bool playing = false;
    bool once = false;
    bool reversed = false;
    bool indexed = false;
    std::array<uint8_t, 64> uploadedPalette{};
    bool paletteReady = false;
};

std::vector<HostAnim> g_hostAnims;
std::unordered_map<std::string, int> g_animCache;
std::map<std::pair<std::string, std::array<uint8_t, 64>>, std::vector<int>> g_animationPaletteFrames;
size_t g_animationPaletteUploads = 0;

HostAnim* hostAnimFromTable(gmTableObject* table, gmMachine* machine) {
    if (!table) return nullptr;
    const gmVariable idVar = table->Get(machine, "_hostAnim");
    if (idVar.m_type != GM_INT) return nullptr;
    const int id = idVar.m_value.m_int;
    if (id < 0 || id >= (int)g_hostAnims.size()) return nullptr;
    return &g_hostAnims[(size_t)id];
}

void schemePalette(uint8_t pal[16][4], float fr, float fg, float fb, float orr, float og, float ob) {
    auto put = [&](int i, float r, float g, float b, float a) {
        auto ch = [](float v) {
            if (v < 0) v = 0;
            if (v > 1) v = 1;
            return (uint8_t)(v * 255.f + 0.5f);
        };
        pal[i][0] = ch(r);
        pal[i][1] = ch(g);
        pal[i][2] = ch(b);
        pal[i][3] = ch(a);
    };
    auto lerp = [&](int i, float t) { put(i, fr + (orr - fr) * t, fg + (og - fg) * t, fb + (ob - fb) * t, 1); };
    put(0, 0, 0, 0, 0);
    put(1, fr, fg, fb, 1);
    lerp(2, 0.12f);
    lerp(3, 0.28f);
    lerp(4, 0.5f);
    lerp(5, 0.75f);
    put(6, orr, og, ob, 1);
    lerp(7, 0.9f);
    put(8, fr, fg, fb, 1);
    put(9, fr, fg, fb, 1);
    lerp(10, 0.4f);
    for (int i = 11; i < 16; ++i) lerp(i, (i - 11) / 4.f);
}

void recolorHostAnim(HostAnim& anim) {
    if (!g_draw || !g_draw->ready()) return;
    std::array<uint8_t, 64> palette;
    std::memcpy(palette.data(), anim.pal, palette.size());
    if (anim.paletteReady && anim.uploadedPalette == palette) return;
    const auto key = std::make_pair(anim.path, palette);
    auto cached = g_animationPaletteFrames.find(key);
    if (cached != g_animationPaletteFrames.end()) {
        anim.frames = cached->second;
        anim.uploadedPalette = palette;
        anim.paletteReady = true;
        return;
    }
    // Animation instances share source frames, but must not overwrite each
    // other's colours while their draws are deferred.
    auto frames = anim.frames;
    for (size_t i = 0; i < anim.frames.size() && i < anim.index.size(); ++i) {
        if (anim.index[i].empty()) continue;
        const int w = i < anim.frameW.size() ? anim.frameW[i] : anim.srcW;
        const int h = i < anim.frameH.size() ? anim.frameH[i] : anim.srcH;
        std::vector<uint8_t> rgba;
        applyIndexedPalette(rgba, anim.index[i], w, h, anim.pal);
        frames[i] = g_draw->upload(rgba.data(), w, h);
        ++g_animationPaletteUploads;
    }
    anim.frames = std::move(frames);
    g_animationPaletteFrames.emplace(key, anim.frames);
    anim.uploadedPalette = palette;
    anim.paletteReady = true;
}

std::string resolveAssetPath(const std::string& path) {
    if (path.empty() || !g_vfs) return path;
    if (g_vfs->exists(path)) return path;
    const auto slash = path.find_last_of('/');
    const std::string localized =
        slash == std::string::npos ? "en/" + path : path.substr(0, slash + 1) + "en/" + path.substr(slash + 1);
    auto ps3Path = [](const std::string& p) -> std::string {
        if (p.rfind("Platformer/", 0) != 0) return {};
        return "PS3_Platformer/" + p.substr(std::string("Platformer/").size());
    };
    if (g_vfs->exists(localized)) return localized;
    if (const std::string alt = ps3Path(path); !alt.empty() && g_vfs->exists(alt)) return alt;
    if (const std::string alt = ps3Path(localized); !alt.empty() && g_vfs->exists(alt)) return alt;
    return path;
}

int GM_CDECL gm_localizeFilename(gmThread* a_thread) {
    const std::string path = resolveAssetPath(a_thread->ParamString(0, ""));
    a_thread->PushNewString(path.c_str());
    return GM_OK;
}

void uploadPendingAnimFrames() {
    if (!g_draw || !g_draw->ready()) return;
    for (auto& anim : g_hostAnims) {
        for (size_t i = 0; i < anim.rgbaCache.size(); ++i) {
            if (i < anim.frames.size() && anim.frames[i] > 0) continue;
            if (anim.rgbaCache[i].empty()) continue;
            const int w = i < anim.frameW.size() ? anim.frameW[i] : anim.srcW;
            const int h = i < anim.frameH.size() ? anim.frameH[i] : anim.srcH;
            const int handle = g_draw->upload(anim.rgbaCache[i].data(), w, h);
            if (i >= anim.frames.size()) anim.frames.resize(i + 1, 0);
            anim.frames[i] = handle;
        }
    }
}

double animDuration(const HostAnim& anim) {
    const int n = (int)anim.frames.size();
    if (anim.playMs >= 0) return anim.playMs;
    return (n > 1 ? n : 1) * (1000.0 / 30.0);
}

void placeAnimFrame(HostAnim& anim) {
    const int n = (int)anim.frames.size();
    if (n <= 0) {
        anim.cur = 0;
        return;
    }
    const double dur = animDuration(anim);
    if (dur == 0) {
        anim.acc = 0;
        anim.cur = anim.once && !anim.reversed ? n - 1 : 0;
        if (anim.once) anim.playing = false;
        return;
    }
    const double frameMs = dur / (double)n;
    int frame = frameMs > 0.0 ? (int)(anim.acc / frameMs) : 0;
    if (frame < 0) frame = 0;
    if (frame >= n) frame = n - 1;
    anim.cur = frame;
}

void stepHostAnims(double dtMs) {
    for (auto& anim : g_hostAnims) {
        if (!anim.playing) continue;
        const int n = (int)anim.frames.size();
        if (n < 2) {
            if (anim.once) anim.playing = false;
            continue;
        }
        const double dur = animDuration(anim);
        anim.acc += anim.reversed ? -dtMs : dtMs;
        if (anim.once) {
            if (!anim.reversed && anim.acc >= dur) {
                anim.acc = dur - 0.001;
                anim.playing = false;
            } else if (anim.reversed && anim.acc <= 0.0) {
                anim.acc = 0.0;
                anim.playing = false;
            }
        } else if (dur > 0.0) {
            anim.acc = std::fmod(anim.acc, dur);
            if (anim.acc < 0.0) anim.acc += dur;
        }
        placeAnimFrame(anim);
    }
}
std::unordered_map<std::string, Colour> g_colours;
std::vector<std::string> g_colourNames;
std::unordered_map<std::string, int> g_colourIds;
std::string g_colourFile = "Platformer/colours.dat";
int g_colourScheme = 0;
bool g_drawingPlayer = false;
gmTableObject* g_drawnPlayer = nullptr;
std::unordered_map<std::string, int> g_entityTypes;
std::vector<std::string> g_entityTypeNames;
float g_masterVolume = 1.0f;
AudioMixer g_audio;
int g_noteMusicPlays = 0;
std::unordered_map<std::string, Sample> g_samples;

std::unordered_map<std::string, int> g_keyCode;
std::unordered_map<int, bool> g_keyDown;
std::unordered_map<int, bool> g_keyboardDown;
std::array<bool, SDL_GAMEPAD_BUTTON_COUNT> g_gamepadDown{};
int g_keySeq = 1;
float g_padX = 0, g_padY = 0, g_padRX = 0, g_padRY = 0;
bool g_inputEnabled = true;
gmMachine* g_machine = nullptr;
std::vector<gmVariable> g_processStack;

int pauseProcessIndex(gmMachine* machine) {
    for (int i = (int)g_processStack.size() - 1; i >= 0; --i) {
        const gmVariable& value = g_processStack[(size_t)i];
        if (value.m_type != GM_TABLE || !machine) continue;
        auto* process = (gmTableObject*)GM_MOBJECT(machine, value.m_value.m_ref);
        if (fieldFloat(process, machine, "_hostPauseProcess", 0) != 0 &&
            fieldFloat(process, machine, "_hostEnabled", 1) != 0 &&
            fieldFloat(process, machine, "_hostTerminated", 0) == 0) return i;
    }
    return -1;
}

bool processCanUpdate(gmMachine* machine, const gmVariable& process) {
    const int pause = pauseProcessIndex(machine);
    if (pause < 0) return true;
    for (size_t i = (size_t)pause; i < g_processStack.size(); ++i)
        if (g_processStack[i].m_type == process.m_type &&
            g_processStack[i].m_value.m_ref == process.m_value.m_ref) return true;
    return false;
}

struct PlayerContact {
    gmTableObject* ground = nullptr;
    float nx = 0;
    float ny = 1;
    float cx = 0;
    float cy = 0;
};
std::vector<PlayerContact> g_playerContacts;
gmTableObject* g_playerPhysics = nullptr;
std::unordered_map<int, gmTableObject*> g_bodiesById;

gmVariable levelMain(gmMachine* machine) {
    if (!g_processStack.empty() && g_processStack[0].m_type == GM_TABLE) return g_processStack[0];
    gmVariable none;
    none.Nullify();
    if (!machine) return none;
    return machine->GetGlobals()->Get(machine, "__ss_active");
}

gmThread::State callMethod(gmMachine& machine, const gmVariable& self, const char* name, const gmVariable* args, int argCount,
                           gmVariable* result);
void dispatchEntityKey(const char* keyName, bool down);
void dispatchProcessKey(const char* keyName, bool down);

int keyOf(gmMachine* machine, const char* name) {
    auto found = g_keyCode.find(name);
    if (found != g_keyCode.end()) return found->second;
    const int id = g_keySeq++;
    g_keyCode[name] = id;
    if (machine) machine->GetGlobals()->Set(machine, name, gmVariable(id));
    return id;
}

bool keyDown(int code) {
    const auto found = g_keyDown.find(code);
    return found != g_keyDown.end() && found->second;
}

void setDown(const char* name, bool down) { g_keyDown[keyOf(nullptr, name)] = down; }

void refreshActionKeys() {
    const bool jump = g_keyboardDown[SDL_SCANCODE_X] || g_keyboardDown[SDL_SCANCODE_SPACE] ||
                      g_gamepadDown[SDL_GAMEPAD_BUTTON_SOUTH];
    const bool roll = g_keyboardDown[SDL_SCANCODE_Z] || g_gamepadDown[SDL_GAMEPAD_BUTTON_WEST] ||
                      g_gamepadDown[SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER];
    setDown("KEYBOARD_X", jump);
    setDown("KEYBOARD_Z", roll);
    setDown("JOYSTICK0_BUTTON0", g_gamepadDown[SDL_GAMEPAD_BUTTON_SOUTH]);
    setDown("JOYSTICK0_BUTTON2", g_gamepadDown[SDL_GAMEPAD_BUTTON_WEST] || g_gamepadDown[SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER]);
    setDown("JOYSTICK0_R1", g_keyboardDown[SDL_SCANCODE_E] || g_gamepadDown[SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER]);
}

void dispatchEntityKey(const char* keyName, bool down) {
    if (!g_machine || !keyName || !keyName[0]) return;
    if (pauseProcessIndex(g_machine) >= 0) return;
    const gmVariable code(keyOf(g_machine, keyName));
    const gmVariable rooted = g_machine->GetGlobals()->Get(g_machine, "__ss_all");
    if (rooted.m_type != GM_TABLE) return;
    auto* all = (gmTableObject*)GM_MOBJECT(g_machine, rooted.m_value.m_ref);
    const int count = all->Count();
    for (int index = 0; index < count; ++index) {
        const gmVariable ent = all->Get(index);
        if (ent.m_type != GM_TABLE) continue;
        callMethod(*g_machine, ent, down ? "onKeyPress" : "onKeyRelease", &code, 1, nullptr);
    }
}

void pageEntityMenuIfNeeded(const char* keyName, bool down) {
    if (!down || !g_machine || !keyName) return;
    if (std::strcmp(keyName, "JOYSTICK0_L1") != 0 && std::strcmp(keyName, "JOYSTICK0_R1") != 0) return;
    const gmVariable rooted = g_machine->GetGlobals()->Get(g_machine, "__ss_procs");
    if (rooted.m_type != GM_TABLE) return;
    auto* procs = (gmTableObject*)GM_MOBJECT(g_machine, rooted.m_value.m_ref);
    const gmVariable mainVar = procs->Get(g_machine, "Platformer_Main");
    if (mainVar.m_type != GM_TABLE) return;
    auto* mainTable = (gmTableObject*)GM_MOBJECT(g_machine, mainVar.m_value.m_ref);
    const gmVariable mode = mainTable->Get(g_machine, "mode");
    const char* modeText = mode.m_type == GM_STRING ? ((gmStringObject*)GM_MOBJECT(g_machine, mode.m_value.m_ref))->GetString() : nullptr;
    if (!modeText) return;
    if (std::strcmp(modeText, "edit") != 0 && std::strcmp(modeText, "editPlay") != 0 && std::strcmp(modeText, "trophyEdit") != 0) return;
    gmVariable tf = mainTable->Get(g_machine, "tutorialFlags");
    if (tf.m_type == GM_TABLE) {
        auto* tft = (gmTableObject*)GM_MOBJECT(g_machine, tf.m_value.m_ref);
        const gmVariable allow = tft->Get(g_machine, "entityMenuChangePage");
        if (allow.m_type == GM_INT && allow.m_value.m_int) return;
        if (allow.m_type == GM_FLOAT && allow.m_value.m_float != 0.0f) return;
    }
    gmVariable menu;
    gmTableIterator it;
    for (gmTableNode* node = procs->GetFirst(it); node; node = procs->GetNext(it)) {
        if (node->m_key.m_type != GM_STRING) continue;
        const char* name = ((gmStringObject*)GM_MOBJECT(g_machine, node->m_key.m_value.m_ref))->GetString();
        if (name && std::strstr(name, "EntityMenu")) {
            menu = node->m_value;
            break;
        }
    }
    if (menu.m_type != GM_TABLE) return;
    auto* menuTable = (gmTableObject*)GM_MOBJECT(g_machine, menu.m_value.m_ref);
    const gmVariable open = menuTable->Get(g_machine, "open");
    if (open.m_type == GM_INT && !open.m_value.m_int) return;
    if (open.m_type == GM_FLOAT && open.m_value.m_float == 0.0f) return;
    const gmVariable dir(std::strcmp(keyName, "JOYSTICK0_L1") == 0 ? -1 : 1);
    callMethod(*g_machine, menu, "changePage", &dir, 1, nullptr);
}

void dispatchProcessKey(const char* keyName, bool down) {
    if (!g_machine || !keyName || !keyName[0]) return;
    const gmVariable code(keyOf(g_machine, keyName));
    auto dispatch = [&](const gmVariable& proc) {
        if (proc.m_type != GM_TABLE) return;
        callMethod(*g_machine, proc, down ? "onKeyPress" : "onKeyRelease", &code, 1, nullptr);
        if (down) callMethod(*g_machine, proc, "onKeyType", &code, 1, nullptr);
    };
    const auto processes = g_processStack;
    for (auto it = processes.rbegin(); it != processes.rend(); ++it) {
        if (it->m_type != GM_TABLE) continue;
        if (std::none_of(g_processStack.begin(), g_processStack.end(),
                         [&](const gmVariable& value) { return value.m_value.m_ref == it->m_value.m_ref; })) continue;
        auto* table = (gmTableObject*)GM_MOBJECT(g_machine, it->m_value.m_ref);
        if (fieldFloat(table, g_machine, "_hostTerminated", 0) != 0 ||
            fieldFloat(table, g_machine, "_hostEnabled", 1) == 0) continue;
        const bool focus = fieldFloat(table, g_machine, "_hostStealsInputFocus", 0) != 0;
        dispatch(*it);
        if (focus) break;
    }
    pageEntityMenuIfNeeded(keyName, down);
}

void registerInputKeys(gmMachine& machine) {
    const char* names[] = {
        "KEYBOARD_UP", "KEYBOARD_DOWN", "KEYBOARD_LEFT", "KEYBOARD_RIGHT", "KEYBOARD_SPACE", "KEYBOARD_ENTER",
        "KEYBOARD_ESCAPE", "KEYBOARD_TAB", "KEYBOARD_BACKSPACE", "KEYBOARD_LEFTSHIFT", "KEYBOARD_RIGHTSHIFT",
        "KEYBOARD_LEFTCONTROL", "KEYBOARD_RIGHTCONTROL", "KEYBOARD_LEFTALT", "KEYBOARD_A", "KEYBOARD_B",
        "KEYBOARD_C", "KEYBOARD_D", "KEYBOARD_E", "KEYBOARD_F", "KEYBOARD_G", "KEYBOARD_H", "KEYBOARD_I",
        "KEYBOARD_J", "KEYBOARD_K", "KEYBOARD_L", "KEYBOARD_M", "KEYBOARD_N", "KEYBOARD_O", "KEYBOARD_P",
        "KEYBOARD_Q", "KEYBOARD_R", "KEYBOARD_S", "KEYBOARD_T", "KEYBOARD_U", "KEYBOARD_V", "KEYBOARD_W",
        "KEYBOARD_X", "KEYBOARD_Y", "KEYBOARD_Z", "KEYBOARD_0", "KEYBOARD_1", "KEYBOARD_2", "KEYBOARD_3",
        "KEYBOARD_4", "KEYBOARD_5", "KEYBOARD_6", "KEYBOARD_7", "KEYBOARD_8", "KEYBOARD_9", "KEYBOARD_F1",
        "KEYBOARD_F2", "KEYBOARD_F3", "KEYBOARD_F4", "KEYBOARD_F5", "KEYBOARD_F6", "KEYBOARD_F9", "KEYBOARD_F11",
        "KEYBOARD_LEFTSQUAREBRACKET", "KEYBOARD_RIGHTSQUAREBRACKET",
        "JOYSTICK0_UP", "JOYSTICK0_DOWN", "JOYSTICK0_LEFT", "JOYSTICK0_RIGHT", "JOYSTICK0_CROSS", "JOYSTICK0_CIRCLE",
        "JOYSTICK0_SQUARE", "JOYSTICK0_TRIANGLE", "JOYSTICK0_L1", "JOYSTICK0_R1", "JOYSTICK0_L2", "JOYSTICK0_R2",
        "JOYSTICK0_START", "JOYSTICK0_SELECT", "JOYSTICK0_ACCEPT", "JOYSTICK0_CANCEL", "JOYSTICK0_LS_UP",
        "JOYSTICK0_LS_DOWN", "JOYSTICK0_LS_LEFT", "JOYSTICK0_LS_RIGHT", "JOYSTICK0_RS_UP", "JOYSTICK0_RS_DOWN",
        "JOYSTICK0_RS_LEFT", "JOYSTICK0_RS_RIGHT"};
    for (const char* name : names) keyOf(&machine, name);
    for (int i = 0; i < 16; ++i) keyOf(&machine, ("JOYSTICK0_BUTTON" + std::to_string(i)).c_str());
    const char* aliases[][2] = {{"JOYSTICK0_ACCEPT", "JOYSTICK0_CROSS"}, {"JOYSTICK0_CANCEL", "JOYSTICK0_CIRCLE"}};
    for (const auto& alias : aliases) {
        const int code = keyOf(&machine, alias[1]);
        g_keyCode[alias[0]] = code;
        machine.GetGlobals()->Set(&machine, alias[0], gmVariable(code));
    }
}

void hostKey(int scancode, bool down) {
    if (g_keyboardDown[scancode] == down) return;
    g_keyboardDown[scancode] = down;
    struct Map {
        int scan;
        const char* name;
        const char* also;
    };
    const Map maps[] = {
        {SDL_SCANCODE_UP, "KEYBOARD_UP", "JOYSTICK0_UP"},
        {SDL_SCANCODE_DOWN, "KEYBOARD_DOWN", "JOYSTICK0_DOWN"},
        {SDL_SCANCODE_LEFT, "KEYBOARD_LEFT", "JOYSTICK0_LEFT"},
        {SDL_SCANCODE_RIGHT, "KEYBOARD_RIGHT", "JOYSTICK0_RIGHT"},
        {SDL_SCANCODE_W, "KEYBOARD_W", "JOYSTICK0_UP"},
        {SDL_SCANCODE_S, "KEYBOARD_S", "JOYSTICK0_DOWN"},
        {SDL_SCANCODE_A, "KEYBOARD_A", "JOYSTICK0_LEFT"},
        {SDL_SCANCODE_D, "KEYBOARD_D", "JOYSTICK0_RIGHT"},
        {SDL_SCANCODE_RETURN, "KEYBOARD_ENTER", "JOYSTICK0_CROSS"},
        {SDL_SCANCODE_SPACE, "KEYBOARD_SPACE", "JOYSTICK0_ACCEPT"},
        {SDL_SCANCODE_ESCAPE, "KEYBOARD_ESCAPE", "JOYSTICK0_CIRCLE"},
        {SDL_SCANCODE_Z, "KEYBOARD_Z", "JOYSTICK0_CROSS"},
        {SDL_SCANCODE_X, "KEYBOARD_X", nullptr},
        {SDL_SCANCODE_C, "KEYBOARD_C", nullptr},
        {SDL_SCANCODE_LSHIFT, "KEYBOARD_LEFTSHIFT", nullptr},
        {SDL_SCANCODE_RSHIFT, "KEYBOARD_RIGHTSHIFT", nullptr},
        {SDL_SCANCODE_LCTRL, "KEYBOARD_LEFTCONTROL", nullptr},
        {SDL_SCANCODE_LALT, "KEYBOARD_LEFTALT", nullptr},
        {SDL_SCANCODE_P, "KEYBOARD_P", nullptr},
        {SDL_SCANCODE_J, "KEYBOARD_J", "JOYSTICK0_RS_LEFT"},
        {SDL_SCANCODE_L, "KEYBOARD_L", "JOYSTICK0_RS_RIGHT"},
        {SDL_SCANCODE_I, "KEYBOARD_I", "JOYSTICK0_RS_UP"},
        {SDL_SCANCODE_K, "KEYBOARD_K", "JOYSTICK0_RS_DOWN"},
        {SDL_SCANCODE_Q, "KEYBOARD_Q", "JOYSTICK0_L1"},
        {SDL_SCANCODE_E, "KEYBOARD_E", "JOYSTICK0_R1"},
    };
    for (const auto& m : maps) {
        if (m.scan != scancode) continue;
        setDown(m.name, down);
        if (m.also) setDown(m.also, down);
    }
    if (scancode == SDL_SCANCODE_RETURN || scancode == SDL_SCANCODE_Z || scancode == SDL_SCANCODE_SPACE)
        setDown("JOYSTICK0_ACCEPT", down);
    if (scancode == SDL_SCANCODE_ESCAPE) setDown("JOYSTICK0_CANCEL", down);
    if (scancode == SDL_SCANCODE_SPACE || scancode == SDL_SCANCODE_X) setDown("KEYBOARD_X", down);
    if (scancode == SDL_SCANCODE_Z) setDown("JOYSTICK0_CROSS", down);
    refreshActionKeys();
    if (!g_machine) return;
    const char* pressed = nullptr;
    if (scancode == SDL_SCANCODE_RETURN || scancode == SDL_SCANCODE_Z || scancode == SDL_SCANCODE_SPACE)
        pressed = "JOYSTICK0_ACCEPT";
    else if (scancode == SDL_SCANCODE_ESCAPE) pressed = "JOYSTICK0_CANCEL";
    else if (scancode == SDL_SCANCODE_UP || scancode == SDL_SCANCODE_W) pressed = "JOYSTICK0_UP";
    else if (scancode == SDL_SCANCODE_DOWN || scancode == SDL_SCANCODE_S) pressed = "JOYSTICK0_DOWN";
    else if (scancode == SDL_SCANCODE_LEFT || scancode == SDL_SCANCODE_A) pressed = "JOYSTICK0_LEFT";
    else if (scancode == SDL_SCANCODE_RIGHT || scancode == SDL_SCANCODE_D) pressed = "JOYSTICK0_RIGHT";
    else if (scancode == SDL_SCANCODE_Q) pressed = "JOYSTICK0_L1";
    else if (scancode == SDL_SCANCODE_E) pressed = "JOYSTICK0_R1";
    if (pressed) dispatchProcessKey(pressed, down);
    const char* typed = nullptr;
    if (scancode == SDL_SCANCODE_X || scancode == SDL_SCANCODE_SPACE) typed = "KEYBOARD_X";
    else if (scancode == SDL_SCANCODE_UP || scancode == SDL_SCANCODE_W) typed = "KEYBOARD_UP";
    else if (scancode == SDL_SCANCODE_DOWN || scancode == SDL_SCANCODE_S) typed = "KEYBOARD_DOWN";
    else if (scancode == SDL_SCANCODE_LEFT || scancode == SDL_SCANCODE_A) typed = "KEYBOARD_LEFT";
    else if (scancode == SDL_SCANCODE_RIGHT || scancode == SDL_SCANCODE_D) typed = "KEYBOARD_RIGHT";
    else if (scancode == SDL_SCANCODE_Z) typed = "KEYBOARD_Z";
    else if (scancode == SDL_SCANCODE_RETURN) typed = "KEYBOARD_ENTER";
    else if (scancode == SDL_SCANCODE_ESCAPE) typed = "KEYBOARD_ESCAPE";
    if (typed) dispatchEntityKey(typed, down);
}

void hostPadButton(int button, bool down) {
    if (button < 0 || button >= SDL_GAMEPAD_BUTTON_COUNT) return;
    if (g_gamepadDown[(size_t)button] == down) return;
    const bool wasJump = keyDown(keyOf(nullptr, "KEYBOARD_X"));
    g_gamepadDown[(size_t)button] = down;
    struct Map {
        int button;
        const char* name;
    };
    const Map maps[] = {
        {SDL_GAMEPAD_BUTTON_DPAD_UP, "JOYSTICK0_UP"},
        {SDL_GAMEPAD_BUTTON_DPAD_DOWN, "JOYSTICK0_DOWN"},
        {SDL_GAMEPAD_BUTTON_DPAD_LEFT, "JOYSTICK0_LEFT"},
        {SDL_GAMEPAD_BUTTON_DPAD_RIGHT, "JOYSTICK0_RIGHT"},
        {SDL_GAMEPAD_BUTTON_SOUTH, "JOYSTICK0_CROSS"},
        {SDL_GAMEPAD_BUTTON_EAST, "JOYSTICK0_CIRCLE"},
        {SDL_GAMEPAD_BUTTON_WEST, "JOYSTICK0_SQUARE"},
        {SDL_GAMEPAD_BUTTON_NORTH, "JOYSTICK0_TRIANGLE"},
        {SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, "JOYSTICK0_L1"},
        {SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, "JOYSTICK0_R1"},
        {SDL_GAMEPAD_BUTTON_START, "JOYSTICK0_START"},
        {SDL_GAMEPAD_BUTTON_BACK, "JOYSTICK0_SELECT"},
    };
    const char* pressed = nullptr;
    for (const auto& m : maps) {
        if (m.button == button) {
            setDown(m.name, down);
            pressed = m.name;
        }
    }
    if (button == SDL_GAMEPAD_BUTTON_SOUTH) {
        setDown("JOYSTICK0_ACCEPT", down);
        setDown("JOYSTICK0_BUTTON0", down);
        setDown("KEYBOARD_X", down);
        pressed = "JOYSTICK0_ACCEPT";
    }
    if (button == SDL_GAMEPAD_BUTTON_WEST || button == SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER) {
        setDown("JOYSTICK0_BUTTON2", down);
        setDown("KEYBOARD_Z", down);
    }
    if (button == SDL_GAMEPAD_BUTTON_EAST) {
        setDown("JOYSTICK0_CANCEL", down);
        pressed = "JOYSTICK0_CANCEL";
    }
    if (button == SDL_GAMEPAD_BUTTON_SOUTH) setDown("JOYSTICK0_CROSS", down);
    if (button >= 0 && button < 16) setDown(("JOYSTICK0_BUTTON" + std::to_string(button)).c_str(), down);
    refreshActionKeys();
    const bool isJump = keyDown(keyOf(nullptr, "KEYBOARD_X"));
    if (wasJump != isJump) dispatchEntityKey("KEYBOARD_X", isJump);
    if (pressed) dispatchProcessKey(pressed, down);
}

void hostPadAxis(float x, float y, float rx, float ry) {
    g_padX = x;
    g_padY = y;
    g_padRX = rx;
    g_padRY = ry;
}

static void closeGamepad(SDL_Gamepad*& pad) {
    if (pad) {
        SDL_CloseGamepad(pad);
        pad = nullptr;
    }
}

static SDL_Gamepad* tryOpenGamepad(SDL_JoystickID id) {
    if (!SDL_IsGamepad(id)) return nullptr;
    return SDL_OpenGamepad(id);
}

static float normAxis(Sint16 raw);
static void hostJoystickButton(int button, bool down);
static SDL_Joystick* g_rawJoy = nullptr;
static bool g_loggedPad = false;

static void closeRawJoy() {
    if (!g_rawJoy) return;
    SDL_CloseJoystick(g_rawJoy);
    g_rawJoy = nullptr;
}

static SDL_Gamepad* openBestGamepad() {
    int count = 0;
    SDL_Gamepad* pad = nullptr;
    SDL_JoystickID* ids = SDL_GetGamepads(&count);
    for (int i = 0; ids && i < count; ++i) {
        SDL_Gamepad* g = tryOpenGamepad(ids[i]);
        if (!g) continue;
        closeGamepad(pad);
        pad = g;
    }
    SDL_free(ids);
    if (pad) return pad;

    ids = SDL_GetJoysticks(&count);
    for (int i = 0; ids && i < count; ++i) {
        pad = tryOpenGamepad(ids[i]);
        if (pad) break;
    }
    SDL_free(ids);
    return pad;
}

static void openRawJoystick() {
    if (g_rawJoy && SDL_JoystickConnected(g_rawJoy)) return;
    closeRawJoy();
    SDL_UpdateJoysticks();
    int count = 0;
    SDL_JoystickID* ids = SDL_GetJoysticks(&count);
    for (int i = 0; ids && i < count; ++i) {
        g_rawJoy = SDL_OpenJoystick(ids[i]);
        if (g_rawJoy) break;
    }
    SDL_free(ids);
}

struct LinuxPad {
    int fd = -1;
    int naxes = 0;
    int ix = -1, iy = -1, irx = -1, iry = -1, ilt = -1, irt = -1, ihx = -1, ihy = -1;
    int16_t axis[16]{};
    bool prevBtn[32]{};
    char name[128]{};
};

static LinuxPad g_linuxPad;

static int linuxAxisIndex(const uint8_t* map, int naxes, uint8_t code) {
    for (int i = 0; i < naxes && i < ABS_MAX + 1; ++i)
        if (map[i] == code) return i;
    return -1;
}

static bool openLinuxPad() {
    if (g_linuxPad.fd >= 0) return true;
    DIR* dir = ::opendir("/dev/input");
    if (!dir) return false;
    int bestFd = -1;
    int bestScore = -1;
    LinuxPad best;
    while (dirent* ent = ::readdir(dir)) {
        if (std::strncmp(ent->d_name, "js", 2) != 0) continue;
        const std::string path = std::string("/dev/input/") + ent->d_name;
        const int fd = ::open(path.c_str(), O_RDONLY | O_NONBLOCK);
        if (fd < 0) continue;
        uint8_t axes = 0;
        if (::ioctl(fd, JSIOCGAXES, &axes) < 0 || axes < 2) {
            ::close(fd);
            continue;
        }
        LinuxPad pad;
        pad.fd = fd;
        pad.naxes = axes < 16 ? axes : 16;
        uint8_t map[ABS_MAX + 1];
        std::memset(map, 0, sizeof(map));
        ::ioctl(fd, JSIOCGAXMAP, map);
        pad.ix = linuxAxisIndex(map, pad.naxes, ABS_X);
        pad.iy = linuxAxisIndex(map, pad.naxes, ABS_Y);
        pad.irx = linuxAxisIndex(map, pad.naxes, ABS_RX);
        pad.iry = linuxAxisIndex(map, pad.naxes, ABS_RY);
        pad.ilt = linuxAxisIndex(map, pad.naxes, ABS_Z);
        pad.irt = linuxAxisIndex(map, pad.naxes, ABS_RZ);
        pad.ihx = linuxAxisIndex(map, pad.naxes, ABS_HAT0X);
        pad.ihy = linuxAxisIndex(map, pad.naxes, ABS_HAT0Y);
        if (pad.ix < 0) pad.ix = 0;
        if (pad.iy < 0) pad.iy = 1;
        ::ioctl(fd, JSIOCGNAME(sizeof(pad.name)), pad.name);
        int score = pad.naxes;
        if (std::strstr(pad.name, "Box") || std::strstr(pad.name, "pad") || std::strstr(pad.name, "Pad")) score += 10;
        if (score > bestScore) {
            if (bestFd >= 0) ::close(bestFd);
            bestScore = score;
            bestFd = fd;
            best = pad;
        } else ::close(fd);
    }
    ::closedir(dir);
    if (bestFd < 0) return false;
    g_linuxPad = best;
    return true;
}

static void applyStickKeys(float x, float y, float rx, float ry);

static void pollLinuxPad() {
    if (g_linuxPad.fd < 0) return;
    js_event event{};
    while (::read(g_linuxPad.fd, &event, sizeof(event)) == (ssize_t)sizeof(event)) {
        const uint8_t type = event.type & ~JS_EVENT_INIT;
        if (type == JS_EVENT_AXIS && event.number < 16) g_linuxPad.axis[event.number] = event.value;
        else if (type == JS_EVENT_BUTTON && event.number < 32) {
            const bool down = event.value != 0;
            if (down != g_linuxPad.prevBtn[event.number]) {
                g_linuxPad.prevBtn[event.number] = down;
                hostJoystickButton((int)event.number, down);
            }
        }
    }
    auto axisAt = [&](int index, float sign) {
        if (index < 0 || index >= 16) return 0.0f;
        return sign * normAxis(g_linuxPad.axis[index]);
    };
    const float x = axisAt(g_linuxPad.ix, 1.0f);
    const float y = axisAt(g_linuxPad.iy, -1.0f);
    const float rx = axisAt(g_linuxPad.irx, 1.0f);
    const float ry = axisAt(g_linuxPad.iry, -1.0f);
    setDown("JOYSTICK0_L2", axisAt(g_linuxPad.ilt, 1.0f) > 0.5f);
    setDown("JOYSTICK0_R2", axisAt(g_linuxPad.irt, 1.0f) > 0.5f);
    applyStickKeys(x, y, rx, ry);
    const float hx = axisAt(g_linuxPad.ihx, 1.0f);
    const float hy = axisAt(g_linuxPad.ihy, -1.0f);
    if (hx < -0.5f) {
        setDown("JOYSTICK0_LEFT", true);
        setDown("JOYSTICK0_RIGHT", false);
    } else if (hx > 0.5f) {
        setDown("JOYSTICK0_RIGHT", true);
        setDown("JOYSTICK0_LEFT", false);
    }
    if (hy < -0.5f) {
        setDown("JOYSTICK0_DOWN", true);
        setDown("JOYSTICK0_UP", false);
    } else if (hy > 0.5f) {
        setDown("JOYSTICK0_UP", true);
        setDown("JOYSTICK0_DOWN", false);
    }
}

static void logJoystickScan() {
    static bool logged = false;
    if (logged) return;
    logged = true;
    SDL_UpdateJoysticks();
    int count = 0;
    SDL_JoystickID* ids = SDL_GetJoysticks(&count);
    std::fprintf(stderr, "joysticks: %d\n", count);
    for (int i = 0; ids && i < count; ++i) {
        std::fprintf(stderr, "  [%d] %s gamepad=%d\n", i, SDL_GetJoystickNameForID(ids[i]), SDL_IsGamepad(ids[i]) ? 1 : 0);
    }
    SDL_free(ids);
    if (count == 0) {
        if (openLinuxPad()) std::fprintf(stderr, "  js: %s\n", g_linuxPad.name[0] ? g_linuxPad.name : "(unnamed)");
        else std::fprintf(stderr, "  (none — /dev/input/js* not readable by this process)\n");
    }
}

static void notePad(const char* kind, const char* name) {
    if (g_loggedPad) return;
    g_loggedPad = true;
    std::fprintf(stderr, "input: %s %s\n", kind, name ? name : "(unnamed)");
}

static void pollGamepadButtons(SDL_Gamepad* pad) {
    static bool prev[32]{};
    const int n = SDL_GAMEPAD_BUTTON_COUNT < 32 ? SDL_GAMEPAD_BUTTON_COUNT : 32;
    for (int i = 0; i < n; ++i) {
        const bool down = SDL_GetGamepadButton(pad, (SDL_GamepadButton)i) != 0;
        if (down == prev[i]) continue;
        prev[i] = down;
        hostPadButton(i, down);
    }
}

static void pollRawJoystick(SDL_Joystick* joy) {
    const int naxes = SDL_GetNumJoystickAxes(joy);
    auto axis = [&](int i, float sign) {
        if (i >= naxes) return 0.0f;
        return sign * normAxis(SDL_GetJoystickAxis(joy, i));
    };
    hostPadAxis(axis(0, 1.0f), axis(1, -1.0f), axis(2, 1.0f), axis(3, -1.0f));
    if (naxes > 5) {
        setDown("JOYSTICK0_L2", axis(4, 1.0f) > 0.5f);
        setDown("JOYSTICK0_R2", axis(5, 1.0f) > 0.5f);
    }
    if (SDL_GetNumJoystickHats(joy) > 0) {
        const Uint8 hat = SDL_GetJoystickHat(joy, 0);
        setDown("JOYSTICK0_UP", (hat & SDL_HAT_UP) != 0);
        setDown("JOYSTICK0_DOWN", (hat & SDL_HAT_DOWN) != 0);
        setDown("JOYSTICK0_LEFT", (hat & SDL_HAT_LEFT) != 0);
        setDown("JOYSTICK0_RIGHT", (hat & SDL_HAT_RIGHT) != 0);
    }
    static bool prev[32]{};
    const int nbtn = SDL_GetNumJoystickButtons(joy);
    const int n = nbtn < 32 ? nbtn : 32;
    for (int i = 0; i < n; ++i) {
        const bool down = SDL_GetJoystickButton(joy, i) != 0;
        if (down == prev[i]) continue;
        prev[i] = down;
        hostJoystickButton(i, down);
    }
}

static void adoptGamepad(SDL_Gamepad*& pad, SDL_JoystickID id) {
    SDL_Gamepad* g = tryOpenGamepad(id);
    if (!g) return;
    closeGamepad(pad);
    pad = g;
}

static void refreshGamepad(SDL_Gamepad*& pad) {
    if (pad && SDL_GamepadConnected(pad)) return;
    closeGamepad(pad);
    pad = openBestGamepad();
}

static float normAxis(Sint16 raw) {
    const float scale = raw < 0 ? 32768.0f : 32767.0f;
    return (float)raw / scale;
}

static void hostJoystickButton(int button, bool down) {
    struct Map {
        int button;
        int gamepadButton;
    };
    const Map maps[] = {
        {0, SDL_GAMEPAD_BUTTON_SOUTH},  {1, SDL_GAMEPAD_BUTTON_EAST},  {2, SDL_GAMEPAD_BUTTON_WEST},
        {3, SDL_GAMEPAD_BUTTON_NORTH},  {4, SDL_GAMEPAD_BUTTON_LEFT_SHOULDER}, {5, SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER},
        {6, SDL_GAMEPAD_BUTTON_BACK},   {7, SDL_GAMEPAD_BUTTON_START}, {8, SDL_GAMEPAD_BUTTON_LEFT_STICK},
        {9, SDL_GAMEPAD_BUTTON_RIGHT_STICK}, {11, SDL_GAMEPAD_BUTTON_DPAD_UP}, {12, SDL_GAMEPAD_BUTTON_DPAD_DOWN},
        {13, SDL_GAMEPAD_BUTTON_DPAD_LEFT}, {14, SDL_GAMEPAD_BUTTON_DPAD_RIGHT},
    };
    for (const auto& m : maps) {
        if (m.button == button) {
            hostPadButton(m.gamepadButton, down);
            return;
        }
    }
}

static void applyStickKeys(float x, float y, float rx, float ry) {
    hostPadAxis(x, y, rx, ry);
    const float dead = 0.2f;
    if (x < -dead) {
        setDown("JOYSTICK0_LEFT", true);
        setDown("JOYSTICK0_RIGHT", false);
        setDown("JOYSTICK0_LS_LEFT", true);
        setDown("JOYSTICK0_LS_RIGHT", false);
    } else if (x > dead) {
        setDown("JOYSTICK0_RIGHT", true);
        setDown("JOYSTICK0_LEFT", false);
        setDown("JOYSTICK0_LS_RIGHT", true);
        setDown("JOYSTICK0_LS_LEFT", false);
    } else {
        setDown("JOYSTICK0_LEFT", false);
        setDown("JOYSTICK0_RIGHT", false);
        setDown("JOYSTICK0_LS_LEFT", false);
        setDown("JOYSTICK0_LS_RIGHT", false);
    }
    if (y < -dead) {
        setDown("JOYSTICK0_DOWN", true);
        setDown("JOYSTICK0_UP", false);
        setDown("JOYSTICK0_LS_DOWN", true);
        setDown("JOYSTICK0_LS_UP", false);
    } else if (y > dead) {
        setDown("JOYSTICK0_UP", true);
        setDown("JOYSTICK0_DOWN", false);
        setDown("JOYSTICK0_LS_UP", true);
        setDown("JOYSTICK0_LS_DOWN", false);
    } else {
        setDown("JOYSTICK0_DOWN", false);
        setDown("JOYSTICK0_UP", false);
        setDown("JOYSTICK0_LS_DOWN", false);
        setDown("JOYSTICK0_LS_UP", false);
    }
    if (rx < -dead) {
        setDown("JOYSTICK0_RS_LEFT", true);
        setDown("JOYSTICK0_RS_RIGHT", false);
    } else if (rx > dead) {
        setDown("JOYSTICK0_RS_RIGHT", true);
        setDown("JOYSTICK0_RS_LEFT", false);
    } else {
        setDown("JOYSTICK0_RS_LEFT", false);
        setDown("JOYSTICK0_RS_RIGHT", false);
    }
    if (ry < -dead) {
        setDown("JOYSTICK0_RS_DOWN", true);
        setDown("JOYSTICK0_RS_UP", false);
    } else if (ry > dead) {
        setDown("JOYSTICK0_RS_UP", true);
        setDown("JOYSTICK0_RS_DOWN", false);
    } else {
        setDown("JOYSTICK0_RS_DOWN", false);
        setDown("JOYSTICK0_RS_UP", false);
    }
}

static void pollGamepadAxes(SDL_Gamepad* pad) {
    float x = normAxis(SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_LEFTX));
    float y = -normAxis(SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_LEFTY));
    float rx = normAxis(SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_RIGHTX));
    float ry = -normAxis(SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_RIGHTY));
    if (SDL_Joystick* joy = SDL_GetGamepadJoystick(pad)) {
        if (std::fabs(x) < 0.01f) x = normAxis(SDL_GetJoystickAxis(joy, 0));
        if (std::fabs(y) < 0.01f) y = -normAxis(SDL_GetJoystickAxis(joy, 1));
        if (std::fabs(rx) < 0.01f) rx = normAxis(SDL_GetJoystickAxis(joy, 2));
        if (std::fabs(ry) < 0.01f) ry = -normAxis(SDL_GetJoystickAxis(joy, 3));
    }
    const float lt = normAxis(SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_LEFT_TRIGGER));
    const float rt = normAxis(SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER));
    setDown("JOYSTICK0_L2", lt > 0.5f);
    setDown("JOYSTICK0_R2", rt > 0.5f);
    applyStickKeys(x, y, rx, ry);
}

int GM_CDECL gm_colourGetRed(gmThread* a_thread) {
    gmTableObject* self = thisTable(a_thread);
    a_thread->PushFloat(self ? fieldFloat(self, a_thread->GetMachine(), "r", 1.0f) : 1.0f);
    return GM_OK;
}

int GM_CDECL gm_colourGetGreen(gmThread* a_thread) {
    gmTableObject* self = thisTable(a_thread);
    a_thread->PushFloat(self ? fieldFloat(self, a_thread->GetMachine(), "g", 1.0f) : 1.0f);
    return GM_OK;
}

int GM_CDECL gm_colourGetBlue(gmThread* a_thread) {
    gmTableObject* self = thisTable(a_thread);
    a_thread->PushFloat(self ? fieldFloat(self, a_thread->GetMachine(), "b", 1.0f) : 1.0f);
    return GM_OK;
}

int GM_CDECL gm_colourGetAlpha(gmThread* a_thread) {
    gmTableObject* self = thisTable(a_thread);
    a_thread->PushFloat(self ? fieldFloat(self, a_thread->GetMachine(), "a", 1.0f) : 1.0f);
    return GM_OK;
}

gmVariable makeColour(gmMachine* machine, const Colour& colour) {
    gmTableObject* table = machine->AllocTableObject();
    table->Set(machine, "r", gmVariable(colour.r));
    table->Set(machine, "g", gmVariable(colour.g));
    table->Set(machine, "b", gmVariable(colour.b));
    table->Set(machine, "a", gmVariable(colour.a));
    bindMethod(machine, table, "getRed", gm_colourGetRed);
    bindMethod(machine, table, "getGreen", gm_colourGetGreen);
    bindMethod(machine, table, "getBlue", gm_colourGetBlue);
    bindMethod(machine, table, "getAlpha", gm_colourGetAlpha);
    return gmVariable(table);
}

int GM_CDECL gm_colour(gmThread* a_thread) {
    Colour colour;
    colour.r = a_thread->ParamFloatOrInt(0, 0.0f);
    colour.g = a_thread->ParamFloatOrInt(1, 0.0f);
    colour.b = a_thread->ParamFloatOrInt(2, 0.0f);
    colour.a = a_thread->ParamFloatOrInt(3, 1.0f);
    a_thread->Push(makeColour(a_thread->GetMachine(), colour));
    return GM_OK;
}

bool schemeColour(const char* name, Colour& out) {
    if (!name || !name[0]) return false;
    // The retail player keeps its aura and eye white across screen palettes.
    if (g_drawingPlayer && !std::strcmp(name, "player_out")) {
        out = {1, 1, 1, 1};
        return true;
    }
    if (g_colourScheme != 0) {
        const std::string keyed = "s" + std::to_string(g_colourScheme) + "_" + name;
        auto keyedColour = g_colours.find(keyed);
        if (keyedColour != g_colours.end()) {
            out = keyedColour->second;
            return true;
        }
    }
    auto found = g_colours.find(name);
    if (found == g_colours.end()) return false;
    out = found->second;
    return true;
}

Colour colourOf(gmThread* a_thread, int index) {
    const gmVariable& value = a_thread->Param(index);
    if (value.m_type == GM_STRING) {
        Colour colour;
        if (schemeColour(a_thread->ParamString(index, ""), colour)) return colour;
        return {};
    }
    if (value.m_type == GM_TABLE) {
        auto* table = (gmTableObject*)GM_MOBJECT(a_thread->GetMachine(), value.m_value.m_ref);
        Colour colour;
        colour.r = fieldFloat(table, a_thread->GetMachine(), "r", 1.0f);
        colour.g = fieldFloat(table, a_thread->GetMachine(), "g", 1.0f);
        colour.b = fieldFloat(table, a_thread->GetMachine(), "b", 1.0f);
        colour.a = fieldFloat(table, a_thread->GetMachine(), "a", 1.0f);
        return colour;
    }
    return {};
}

void rememberColour(const std::string& name, const Colour& colour) {
    if (!g_colourIds.count(name)) {
        g_colourIds[name] = (int)g_colourNames.size();
        g_colourNames.push_back(name);
    }
    g_colours[name] = colour;
}

void loadColoursFromVfs() {
    if (!g_vfs) return;
    const auto text = g_vfs->readText("Platformer/colours.dat");
    if (!text) return;
    std::istringstream in(*text);
    std::string name;
    float r = 0, g = 0, b = 0;
    while (in >> name >> r >> g >> b) rememberColour(name, Colour{r, g, b, 1.0f});
}

void activateColourScheme(int schemeId) {
    g_colourScheme = schemeId;
    if (schemeId == 0) return;
    const std::string prefix = "s" + std::to_string(schemeId) + "_";
    std::vector<std::pair<std::string, Colour>> colours;
    for (const auto& entry : g_colours) {
        if (entry.first.compare(0, prefix.size(), prefix) != 0) continue;
        colours.emplace_back(entry.first.substr(prefix.size()), entry.second);
    }
    for (const auto& entry : colours) rememberColour(entry.first, entry.second);
}

int GM_CDECL gm_colourLoad(gmThread* a_thread) {
    const char* path = a_thread->GetNumParams() > 0 ? a_thread->ParamString(0, g_colourFile.c_str()) : g_colourFile.c_str();
    if (!path || !path[0]) path = "Platformer/colours.dat";
    g_colourFile = path;
    if (!g_vfs) return GM_OK;
    const auto text = g_vfs->readText(path);
    if (!text) {
        a_thread->GetMachine()->GetLog().LogEntry("ERROR: Could not load colours %s", path);
        return GM_OK;
    }
    std::istringstream in(*text);
    std::string name;
    float r = 0, g = 0, b = 0;
    while (in >> name >> r >> g >> b) rememberColour(name, Colour{r, g, b, 1.0f});
    return GM_OK;
}

int GM_CDECL gm_colourGet(gmThread* a_thread) {
    Colour colour;
    if (!schemeColour(a_thread->ParamString(0, ""), colour)) colour = {};
    a_thread->Push(makeColour(a_thread->GetMachine(), colour));
    return GM_OK;
}

int GM_CDECL gm_effectOn(gmThread* a_thread) {
    a_thread->PushInt(0);
    return GM_OK;
}

int GM_CDECL gm_colourSet(gmThread* a_thread) {
    rememberColour(a_thread->ParamString(0, ""), colourOf(a_thread, 1));
    return GM_OK;
}

int GM_CDECL gm_colourGetId(gmThread* a_thread) {
    const std::string name = a_thread->ParamString(0, "");
    if (!g_colourIds.count(name)) rememberColour(name, Colour{});
    a_thread->PushInt(g_colourIds[name]);
    return GM_OK;
}

int GM_CDECL gm_colourGetNames(gmThread* a_thread) {
    gmMachine* machine = a_thread->GetMachine();
    gmTableObject* names = machine->AllocTableObject();
    for (int i = 0; i < (int)g_colourNames.size(); ++i)
        names->Set(machine, i, gmVariable(machine->AllocStringObject(g_colourNames[(size_t)i].c_str())));
    a_thread->PushTable(names);
    return GM_OK;
}

int GM_CDECL gm_colourGetFilename(gmThread* a_thread) {
    a_thread->PushNewString(g_colourFile.c_str());
    return GM_OK;
}

int GM_CDECL gm_colourSave(gmThread*) {
    return GM_OK;
}

int GM_CDECL gm_colourLerp(gmThread* a_thread) {
    const float t = a_thread->ParamFloatOrInt(0, 0.0f);
    const Colour a = colourOf(a_thread, 1);
    const Colour b = colourOf(a_thread, 2);
    Colour out;
    out.r = a.r + (b.r - a.r) * t;
    out.g = a.g + (b.g - a.g) * t;
    out.b = a.b + (b.b - a.b) * t;
    out.a = a.a + (b.a - a.a) * t;
    a_thread->Push(makeColour(a_thread->GetMachine(), out));
    return GM_OK;
}

int GM_CDECL gm_entityGetType(gmThread* a_thread) {
    const std::string name = a_thread->ParamString(0, "");
    auto found = g_entityTypes.find(name);
    if (found == g_entityTypes.end()) {
        const int id = (int)g_entityTypeNames.size() + 1;
        g_entityTypes[name] = id;
        g_entityTypeNames.push_back(name);
        a_thread->PushInt(id);
        return GM_OK;
    }
    a_thread->PushInt(found->second);
    return GM_OK;
}

int GM_CDECL gm_entityGetTypeName(gmThread* a_thread) {
    const int id = (int)a_thread->ParamFloatOrInt(0, 0.0f);
    if (id < 1 || id > (int)g_entityTypeNames.size()) {
        a_thread->PushNewString("");
        return GM_OK;
    }
    a_thread->PushNewString(g_entityTypeNames[(size_t)id - 1].c_str());
    return GM_OK;
}

int GM_CDECL gm_hackSetEnabled(gmThread*) {
    return GM_OK;
}

int GM_CDECL gm_setMasterVolume(gmThread* a_thread) {
    g_masterVolume = a_thread->ParamFloatOrInt(0, 1.0f);
    if (g_masterVolume < 0.0f) g_masterVolume = 0.0f;
    g_audio.setMaster(g_masterVolume);
    return GM_OK;
}

std::string g_autoLevel;
std::string g_autoPath = "Platformer/levels";
std::string g_autoMode = "play";
std::filesystem::path g_saveDirectory = "saves";
bool g_memorySaves = false;
std::unordered_map<std::string, std::string> g_savedFiles;
std::vector<std::pair<std::string, std::string>> g_saveRequests;
int g_saveResult = 0;

std::string saveFilename(std::string name) {
    for (char& c : name) {
        if (c == '/' || c == '\\') c = '_';
    }
    return name == "." || name == ".." ? "" : name;
}

std::optional<std::string> readSave(const std::string& path) {
    const std::string name = saveFilename(path);
    if (name.empty()) return std::nullopt;
    if (g_memorySaves) {
        const auto found = g_savedFiles.find(name);
        if (found != g_savedFiles.end()) return found->second;
        return std::nullopt;
    }
    std::ifstream in(g_saveDirectory / name, std::ios::binary);
    if (!in) return std::nullopt;
    return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
}

gmTableObject* saveTicket(gmMachine* machine, const std::string& text) {
    auto* ticket = machine->AllocTableObject();
    ticket->Set(machine, "contents", gmVariable(machine->AllocStringObject(text.c_str())));
    ticket->Set(machine, "size", gmVariable((int)text.size()));
    return ticket;
}

int GM_CDECL gm_typeName(gmThread* a_thread) {
    const char* name = "null";
    if (a_thread->GetNumParams() > 0) {
        switch (a_thread->Param(0).m_type) {
        case GM_INT: name = "int"; break;
        case GM_FLOAT: name = "float"; break;
        case GM_STRING: name = "string"; break;
        case GM_TABLE: name = "table"; break;
        case GM_FUNCTION: name = "function"; break;
        case GM_NULL: name = "null"; break;
        default: name = "user"; break;
        }
    }
    a_thread->PushNewString(name);
    return GM_OK;
}

int GM_CDECL gm_clearMixer(gmThread*) { return GM_OK; }
int GM_CDECL gm_setMixerData(gmThread*) { return GM_OK; }

int GM_CDECL gm_entityList(gmThread* a_thread) {
    a_thread->PushTable(a_thread->GetMachine()->AllocTableObject());
    return GM_OK;
}

int GM_CDECL gm_isAutoLoadLevel(gmThread* a_thread) {
    a_thread->PushInt(g_autoLevel.empty() ? 0 : 1);
    return GM_OK;
}

int GM_CDECL gm_getAutoLoadMode(gmThread* a_thread) {
    if (g_autoMode.empty()) return GM_OK;
    a_thread->PushNewString(g_autoMode.c_str());
    return GM_OK;
}

int GM_CDECL gm_getAutoLoadLevel(gmThread* a_thread) {
    if (g_autoLevel.empty()) return GM_OK;
    a_thread->PushNewString(g_autoLevel.c_str());
    return GM_OK;
}

int GM_CDECL gm_getAutoLoadPath(gmThread* a_thread) {
    a_thread->PushNewString(g_autoPath.c_str());
    return GM_OK;
}

int GM_CDECL gm_getAutoLoadArea(gmThread* a_thread) {
    a_thread->PushInt(0);
    return GM_OK;
}

int GM_CDECL gm_splashResults(gmThread* a_thread) {
    gmMachine* machine = a_thread->GetMachine();
    gmTableObject* table = machine->AllocTableObject();
    const auto save = readSave("save.json");
    const auto toc = readSave("myLevels/toc.json");
    table->Set(machine, "savedataResult", gmVariable(save ? (toc ? 3 : 2) : 0));
    if (save) table->Set(machine, "saveFileTicket", gmVariable(saveTicket(machine, *save)));
    if (toc) table->Set(machine, "tocFileTicket", gmVariable(saveTicket(machine, *toc)));
    table->Set(machine, "SAVEDATARESULT_NOSAVE", gmVariable(0));
    table->Set(machine, "SAVEDATARESULT_NEWSAVE", gmVariable(1));
    table->Set(machine, "SAVEDATARESULT_NOTOC", gmVariable(2));
    table->Set(machine, "SAVEDATARESULT_OK", gmVariable(3));
    table->Set(machine, "SAVEDATARESULT_OK_TOCXML", gmVariable(4));
    a_thread->PushTable(table);
    return GM_OK;
}

struct XmlP {
    const std::string& s;
    size_t i = 0;
    void skip() {
        while (i < s.size()) {
            if (std::isspace((unsigned char)s[i])) {
                ++i;
                continue;
            }
            if (s.compare(i, 4, "<!--") == 0) {
                i += 4;
                while (i + 2 < s.size() && !(s[i] == '-' && s[i + 1] == '-' && s[i + 2] == '>')) ++i;
                i = std::min(i + 3, s.size());
                continue;
            }
            break;
        }
    }
};

bool readTag(XmlP& p, std::string& name, std::unordered_map<std::string, std::string>& attr, bool& closing, bool& self) {
    p.skip();
    if (p.i >= p.s.size() || p.s[p.i] != '<') return false;
    ++p.i;
    closing = false;
    self = false;
    if (p.i < p.s.size() && p.s[p.i] == '/') {
        closing = true;
        ++p.i;
    }
    name.clear();
    while (p.i < p.s.size() && (std::isalnum((unsigned char)p.s[p.i]) || p.s[p.i] == '_' || p.s[p.i] == ':')) name.push_back(p.s[p.i++]);
    attr.clear();
    while (p.i < p.s.size() && p.s[p.i] != '>' && p.s[p.i] != '/') {
        while (p.i < p.s.size() && std::isspace((unsigned char)p.s[p.i])) ++p.i;
        if (p.i < p.s.size() && (p.s[p.i] == '>' || p.s[p.i] == '/')) break;
        std::string key;
        while (p.i < p.s.size() && (std::isalnum((unsigned char)p.s[p.i]) || p.s[p.i] == '_' || p.s[p.i] == ':')) key.push_back(p.s[p.i++]);
        while (p.i < p.s.size() && std::isspace((unsigned char)p.s[p.i])) ++p.i;
        if (p.i < p.s.size() && p.s[p.i] == '=') ++p.i;
        while (p.i < p.s.size() && std::isspace((unsigned char)p.s[p.i])) ++p.i;
        std::string value;
        if (p.i < p.s.size() && (p.s[p.i] == '"' || p.s[p.i] == '\'')) {
            const char quote = p.s[p.i++];
            while (p.i < p.s.size() && p.s[p.i] != quote) value.push_back(p.s[p.i++]);
            if (p.i < p.s.size()) ++p.i;
        }
        if (!key.empty()) attr[key] = value;
    }
    if (p.i < p.s.size() && p.s[p.i] == '/') {
        self = true;
        ++p.i;
    }
    if (p.i < p.s.size() && p.s[p.i] == '>') ++p.i;
    return !name.empty();
}

gmVariable xmlToken(gmMachine* machine, const std::string& text) {
    if (text.empty()) return gmVariable(machine->AllocStringObject(""));
    char* end = nullptr;
    if (text.find('.') != std::string::npos || text.find('e') != std::string::npos || text.find('E') != std::string::npos) {
        const float number = std::strtof(text.c_str(), &end);
        if (end && *end == 0) return gmVariable(number);
    } else {
        const long number = std::strtol(text.c_str(), &end, 10);
        if (end && *end == 0 && end != text.c_str()) return gmVariable((int)number);
    }
    return gmVariable(machine->AllocStringObject(text.c_str()));
}

gmTableObject* parseXmlChildren(gmMachine* machine, XmlP& p) {
    gmTableObject* table = machine->AllocTableObject();
    int next = 0;
    for (;;) {
        p.skip();
        if (p.i >= p.s.size() || p.s[p.i] != '<') break;
        if (p.i + 1 < p.s.size() && p.s[p.i + 1] == '/') break;
        std::string name;
        std::unordered_map<std::string, std::string> attr;
        bool closing = false, self = false;
        const size_t mark = p.i;
        if (!readTag(p, name, attr, closing, self)) break;
        if (closing) {
            p.i = mark;
            break;
        }
        gmVariable child;
        child.Nullify();
        if (name == "element") child = xmlToken(machine, attr["value"]);
        else if (name == "tableElement") child = gmVariable(self ? machine->AllocTableObject() : parseXmlChildren(machine, p));
        else {
            if (!self) {
                std::string dummy;
                std::unordered_map<std::string, std::string> ignored;
                bool close = false, alone = false;
                while (p.i < p.s.size()) {
                    if (!readTag(p, dummy, ignored, close, alone)) break;
                    if (close && dummy == name) break;
                }
            }
            continue;
        }
        if (!self && name == "tableElement") {
            std::string endName;
            std::unordered_map<std::string, std::string> ignored;
            bool close = false, alone = false;
            readTag(p, endName, ignored, close, alone);
        }
        if (attr.count("key")) table->Set(machine, attr["key"].c_str(), child);
        else table->Set(machine, next++, child);
    }
    return table;
}

void jsonSkipWs(const std::string& s, size_t& i) {
    while (i < s.size() && std::isspace((unsigned char)s[i])) ++i;
}

gmVariable parseJsonValue(gmMachine* machine, const std::string& s, size_t& i);

gmVariable parseJsonString(gmMachine* machine, const std::string& s, size_t& i) {
    ++i;
    std::string out;
    while (i < s.size() && s[i] != '"') {
        if (s[i] == '\\' && i + 1 < s.size()) {
            ++i;
            if (s[i] == 'n') out.push_back('\n');
            else if (s[i] == 't') out.push_back('\t');
            else if (s[i] == 'r') out.push_back('\r');
            else out.push_back(s[i]);
        } else
            out.push_back(s[i]);
        ++i;
    }
    if (i < s.size()) ++i;
    return gmVariable(machine->AllocStringObject(out.c_str()));
}

gmVariable parseJsonValue(gmMachine* machine, const std::string& s, size_t& i) {
    jsonSkipWs(s, i);
    if (i >= s.size()) {
        gmVariable n;
        n.Nullify();
        return n;
    }
    const char c = s[i];
    if (c == '"') return parseJsonString(machine, s, i);
    if (c == '{') {
        ++i;
        gmTableObject* table = machine->AllocTableObject();
        jsonSkipWs(s, i);
        if (i < s.size() && s[i] == '}') {
            ++i;
            return gmVariable(table);
        }
        while (i < s.size()) {
            jsonSkipWs(s, i);
            gmVariable keyVar = parseJsonValue(machine, s, i);
            jsonSkipWs(s, i);
            if (i < s.size() && s[i] == ':') ++i;
            gmVariable value = parseJsonValue(machine, s, i);
            if (keyVar.m_type == GM_STRING) {
                const char* key = ((gmStringObject*)GM_MOBJECT(machine, keyVar.m_value.m_ref))->GetString();
                table->Set(machine, key, value);
            } else
                table->Set(machine, table->Count(), value);
            jsonSkipWs(s, i);
            if (i < s.size() && s[i] == ',') {
                ++i;
                continue;
            }
            if (i < s.size() && s[i] == '}') ++i;
            break;
        }
        return gmVariable(table);
    }
    if (c == '[') {
        ++i;
        gmTableObject* table = machine->AllocTableObject();
        int next = 0;
        jsonSkipWs(s, i);
        if (i < s.size() && s[i] == ']') {
            ++i;
            return gmVariable(table);
        }
        while (i < s.size()) {
            table->Set(machine, next++, parseJsonValue(machine, s, i));
            jsonSkipWs(s, i);
            if (i < s.size() && s[i] == ',') {
                ++i;
                continue;
            }
            if (i < s.size() && s[i] == ']') ++i;
            break;
        }
        return gmVariable(table);
    }
    if (s.compare(i, 4, "true") == 0) {
        i += 4;
        return gmVariable(1);
    }
    if (s.compare(i, 5, "false") == 0) {
        i += 5;
        return gmVariable(0);
    }
    if (s.compare(i, 4, "null") == 0) {
        i += 4;
        gmVariable n;
        n.Nullify();
        return n;
    }
    const size_t start = i;
    if (c == '-' || std::isdigit((unsigned char)c)) {
        ++i;
        bool flt = false;
        while (i < s.size() &&
               (std::isdigit((unsigned char)s[i]) || s[i] == '.' || s[i] == 'e' || s[i] == 'E' || s[i] == '+' || s[i] == '-')) {
            if (s[i] == '.' || s[i] == 'e' || s[i] == 'E') flt = true;
            ++i;
        }
        const std::string num = s.substr(start, i - start);
        if (flt) return gmVariable((float)std::strtod(num.c_str(), nullptr));
        return gmVariable((int)std::strtoll(num.c_str(), nullptr, 10));
    }
    gmVariable n;
    n.Nullify();
    return n;
}

int GM_CDECL gm_loadJson(gmThread* a_thread) {
    gmMachine* machine = a_thread->GetMachine();
    const char* path = a_thread->ParamString(0, "");
    if (!g_vfs || !path || !path[0]) {
        a_thread->Push(gmVariable(GM_NULL, 0));
        return GM_OK;
    }
    const auto text = g_vfs->readText(path);
    if (!text || text->empty()) {
        machine->GetLog().LogEntry("missing json %s", path);
        a_thread->Push(gmVariable(GM_NULL, 0));
        return GM_OK;
    }
    size_t at = 0;
    gmVariable root = parseJsonValue(machine, *text, at);
    if (root.m_type == GM_TABLE) a_thread->Push(root);
    else a_thread->Push(gmVariable(GM_NULL, 0));
    return GM_OK;
}

int GM_CDECL gm_freeQuota(gmThread* a_thread) {
    a_thread->PushInt(1024 * 1024);
    return GM_OK;
}

int GM_CDECL gm_freeSaveMedia(gmThread* a_thread) {
    const int maximum = std::numeric_limits<int>::max();
    if (g_memorySaves) {
        a_thread->PushInt(maximum);
        return GM_OK;
    }
    std::error_code error;
    auto directory = g_saveDirectory;
    while (!directory.empty() && !std::filesystem::exists(directory, error)) directory = directory.parent_path();
    const auto space = std::filesystem::space(directory.empty() ? "." : directory, error);
    a_thread->PushInt(error ? 0 : (int)std::min(space.available, (std::uintmax_t)maximum));
    return GM_OK;
}

bool writeSaveJson(std::ostream& out, gmMachine* machine, const gmVariable& value,
                   std::unordered_set<gmTableObject*>& stack) {
    switch (value.m_type) {
    case GM_NULL: out << "null"; return true;
    case GM_INT: out << value.m_value.m_int; return true;
    case GM_FLOAT:
        if (!std::isfinite(value.m_value.m_float)) return false;
        out << std::setprecision(9) << value.m_value.m_float;
        return true;
    case GM_STRING: {
        out << '"';
        const char* text = ((gmStringObject*)GM_MOBJECT(machine, value.m_value.m_ref))->GetString();
        for (const unsigned char* p = (const unsigned char*)text; *p; ++p) {
            switch (*p) {
            case '"': out << "\\\""; break;
            case '\\': out << "\\\\"; break;
            case '\n': out << "\\n"; break;
            case '\r': out << "\\r"; break;
            case '\t': out << "\\t"; break;
            default:
                if (*p < 32) return false;
                out << *p;
            }
        }
        out << '"';
        return true;
    }
    case GM_TABLE: {
        auto* table = (gmTableObject*)GM_MOBJECT(machine, value.m_value.m_ref);
        if (!stack.insert(table).second) return false;
        bool array = table->Count() > 0;
        int last = -1;
        gmTableIterator it;
        for (gmTableNode* node = table->GetFirst(it); node; node = table->GetNext(it)) {
            if (node->m_key.m_type != GM_INT || node->m_key.m_value.m_int < 0) array = false;
            else last = std::max(last, node->m_key.m_value.m_int);
        }
        if (array && last > 1000000) return false;
        out << (array ? '[' : '{');
        if (array) {
            for (int i = 0; i <= last; ++i) {
                if (i) out << ',';
                if (!writeSaveJson(out, machine, table->Get(gmVariable(i)), stack)) return false;
            }
        } else {
            bool first = true;
            for (gmTableNode* node = table->GetFirst(it); node; node = table->GetNext(it)) {
                if (node->m_key.m_type != GM_STRING) return false;
                if (!first) out << ',';
                first = false;
                if (!writeSaveJson(out, machine, node->m_key, stack)) return false;
                out << ':';
                if (!writeSaveJson(out, machine, node->m_value, stack)) return false;
            }
        }
        out << (array ? ']' : '}');
        stack.erase(table);
        return true;
    }
    default: return false;
    }
}

int GM_CDECL gm_queueJsonSave(gmThread* a_thread) {
    gmMachine* machine = a_thread->GetMachine();
    const std::string name = saveFilename(a_thread->ParamString(0, ""));
    std::ostringstream out;
    std::unordered_set<gmTableObject*> stack;
    if (name.empty() || a_thread->GetNumParams() < 2 ||
        !writeSaveJson(out, machine, a_thread->Param(1), stack)) {
        g_saveResult = 4;
        return GM_OK;
    }
    const std::string text = out.str();
    g_saveRequests.emplace_back(name, text);
    a_thread->PushTable(saveTicket(machine, text));
    return GM_OK;
}

int GM_CDECL gm_loadJsonSave(gmThread* a_thread) {
    gmMachine* machine = a_thread->GetMachine();
    gmTableObject* ticket = a_thread->ParamTable(0);
    if (!ticket) return GM_OK;
    const gmVariable contents = ticket->Get(machine, "contents");
    if (contents.m_type != GM_STRING) return GM_OK;
    const char* text = ((gmStringObject*)GM_MOBJECT(machine, contents.m_value.m_ref))->GetString();
    size_t at = 0;
    a_thread->Push(parseJsonValue(machine, text, at));
    return GM_OK;
}

int GM_CDECL gm_doRequest(gmThread* a_thread) {
    for (const auto& request : g_saveRequests) {
        if (g_memorySaves) {
            g_savedFiles[request.first] = request.second;
            continue;
        }
        std::error_code error;
        std::filesystem::create_directories(g_saveDirectory, error);
        const auto target = g_saveDirectory / request.first;
        const auto temporary = g_saveDirectory / (request.first + ".tmp");
        if (error) {
            g_saveResult = 4;
            break;
        }
        {
            std::ofstream out(temporary, std::ios::binary | std::ios::trunc);
            out.write(request.second.data(), (std::streamsize)request.second.size());
            out.close();
            if (!out) {
                g_saveResult = 4;
                std::filesystem::remove(temporary, error);
                break;
            }
        }
        std::filesystem::rename(temporary, target, error);
        if (error) {
            g_saveResult = 4;
            std::filesystem::remove(temporary, error);
            break;
        }
    }
    g_saveRequests.clear();
    a_thread->PushInt(1);
    return GM_OK;
}

int GM_CDECL gm_requestDone(gmThread* a_thread) {
    a_thread->PushInt(1);
    return GM_OK;
}

int GM_CDECL gm_processSaveRequest(gmThread* a_thread) {
    a_thread->PushInt(g_saveResult);
    return GM_OK;
}

int GM_CDECL gm_clearSaveRequest(gmThread*) {
    g_saveRequests.clear();
    g_saveResult = 0;
    return GM_OK;
}

int GM_CDECL gm_saveSucceeded(gmThread* a_thread) {
    a_thread->PushInt(0);
    return GM_OK;
}

int GM_CDECL gm_keyPressed(gmThread* a_thread) {
    const int code = (int)a_thread->ParamFloatOrInt(0, 0.0f);
    a_thread->PushInt(keyDown(code) ? 1 : 0);
    return GM_OK;
}

int GM_CDECL gm_controllerPresent(gmThread* a_thread) {
    a_thread->PushInt(1);
    return GM_OK;
}

int GM_CDECL gm_joyAxis(gmThread* a_thread) {
    const int axis = (int)a_thread->ParamFloatOrInt(1, 0.0f);
    float v = 0.0f;
    if (axis == 0) v = g_padX;
    else if (axis == 1) v = g_padY;
    else if (axis == 2) v = g_padRX;
    else if (axis == 3) v = g_padRY;
    if (axis == 0) {
        if (keyDown(keyOf(nullptr, "JOYSTICK0_LEFT")) || keyDown(keyOf(nullptr, "KEYBOARD_LEFT")) ||
            keyDown(keyOf(nullptr, "KEYBOARD_A")))
            v -= 1.0f;
        if (keyDown(keyOf(nullptr, "JOYSTICK0_RIGHT")) || keyDown(keyOf(nullptr, "KEYBOARD_RIGHT")) ||
            keyDown(keyOf(nullptr, "KEYBOARD_D")))
            v += 1.0f;
    } else if (axis == 1) {
        if (keyDown(keyOf(nullptr, "JOYSTICK0_DOWN")) || keyDown(keyOf(nullptr, "KEYBOARD_DOWN")) ||
            keyDown(keyOf(nullptr, "KEYBOARD_S")))
            v -= 1.0f;
        if (keyDown(keyOf(nullptr, "JOYSTICK0_UP")) || keyDown(keyOf(nullptr, "KEYBOARD_UP")) ||
            keyDown(keyOf(nullptr, "KEYBOARD_W")))
            v += 1.0f;
    } else if (axis == 2) {
        if (keyDown(keyOf(nullptr, "JOYSTICK0_RS_LEFT"))) v -= 1.0f;
        if (keyDown(keyOf(nullptr, "JOYSTICK0_RS_RIGHT"))) v += 1.0f;
    } else if (axis == 3) {
        if (keyDown(keyOf(nullptr, "JOYSTICK0_RS_DOWN"))) v -= 1.0f;
        if (keyDown(keyOf(nullptr, "JOYSTICK0_RS_UP"))) v += 1.0f;
    }
    if (v < -1.0f) v = -1.0f;
    if (v > 1.0f) v = 1.0f;
    a_thread->PushFloat(v);
    return GM_OK;
}

int GM_CDECL gm_touchCount(gmThread* a_thread) {
    a_thread->PushInt(0);
    return GM_OK;
}

int GM_CDECL gm_mousePos(gmThread* a_thread) {
    gmMachine* machine = a_thread->GetMachine();
    gmTableObject* point = machine->AllocTableObject();
    point->Set(machine, "x", gmVariable(0.0f));
    point->Set(machine, "y", gmVariable(0.0f));
    a_thread->PushTable(point);
    return GM_OK;
}

int GM_CDECL gm_altPressed(gmThread* a_thread) {
    (void)a_thread;
    a_thread->PushInt(keyDown(keyOf(nullptr, "KEYBOARD_LEFTALT")) ? 1 : 0);
    return GM_OK;
}

int GM_CDECL gm_shiftPressed(gmThread* a_thread) {
    (void)a_thread;
    const int down = keyDown(keyOf(nullptr, "KEYBOARD_LEFTSHIFT")) || keyDown(keyOf(nullptr, "KEYBOARD_RIGHTSHIFT"));
    a_thread->PushInt(down ? 1 : 0);
    return GM_OK;
}

int GM_CDECL gm_controlPressed(gmThread* a_thread) {
    (void)a_thread;
    a_thread->PushInt(keyDown(keyOf(nullptr, "KEYBOARD_LEFTCONTROL")) ? 1 : 0);
    return GM_OK;
}

int GM_CDECL gm_mathReal(gmThread* a_thread) {
    a_thread->PushFloat(a_thread->ParamFloatOrInt(0, 0.0f));
    return GM_OK;
}

int GM_CDECL gm_mathInt(gmThread* a_thread) {
    a_thread->PushInt((int)a_thread->ParamFloatOrInt(0, 0.0f));
    return GM_OK;
}

int GM_CDECL gm_stringToInt(gmThread* a_thread) {
    const char* text = a_thread->ParamString(0, nullptr);
    a_thread->PushInt(text ? (int)std::strtol(text, nullptr, 10) : (int)a_thread->ParamFloatOrInt(0, 0));
    return GM_OK;
}

int GM_CDECL gm_hexToInt(gmThread* a_thread) {
    a_thread->PushInt((int)std::strtol(a_thread->ParamString(0, ""), nullptr, 16));
    return GM_OK;
}

int GM_CDECL gm_inRangeInt(gmThread* a_thread) {
    const float value = a_thread->ParamFloatOrInt(0, 0);
    const float low = a_thread->ParamFloatOrInt(1, value);
    const float high = a_thread->ParamFloatOrInt(2, value);
    const float result = std::max(low, std::min(value, high));
    a_thread->PushInt((int)result);
    return GM_OK;
}

int GM_CDECL gm_unixTimestamp(gmThread* a_thread) {
    a_thread->PushInt((int)std::time(nullptr));
    return GM_OK;
}

int GM_CDECL gm_mathSign(gmThread* a_thread) {
    const float x = a_thread->ParamFloatOrInt(0, 0.0f);
    a_thread->PushInt(x < 0.0f ? -1 : x > 0.0f ? 1 : 0);
    return GM_OK;
}

int GM_CDECL gm_mathMod(gmThread* a_thread) {
    const float b = a_thread->ParamFloatOrInt(1, 0.0f);
    a_thread->PushFloat(b == 0.0f ? 0.0f : std::fmod(a_thread->ParamFloatOrInt(0, 0.0f), b));
    return GM_OK;
}

int GM_CDECL gm_mathAtan2(gmThread* a_thread) {
    a_thread->PushFloat(std::atan2(a_thread->ParamFloatOrInt(0, 0.0f), a_thread->ParamFloatOrInt(1, 0.0f)));
    return GM_OK;
}

int GM_CDECL gm_math1(gmThread* a_thread) {
    const float x = a_thread->ParamFloatOrInt(0, 0.0f);
    const gmVariable* fnVar = a_thread->GetFunction();
    auto* fn = (gmFunctionObject*)GM_MOBJECT(a_thread->GetMachine(), fnVar->m_value.m_ref);
    const int which = (int)(intptr_t)fn->m_cUserData;
    float y = x;
    if (which == 1) y = std::fabs(x);
    else if (which == 2) y = std::floor(x);
    else if (which == 3) y = std::sqrt(x);
    else if (which == 4) y = std::sin(x);
    else if (which == 5) y = std::cos(x);
    a_thread->PushFloat(y);
    return GM_OK;
}

int GM_CDECL gm_mathMin(gmThread* a_thread) {
    a_thread->PushFloat(std::min(a_thread->ParamFloatOrInt(0, 0.0f), a_thread->ParamFloatOrInt(1, 0.0f)));
    return GM_OK;
}

int GM_CDECL gm_mathMax(gmThread* a_thread) {
    a_thread->PushFloat(std::max(a_thread->ParamFloatOrInt(0, 0.0f), a_thread->ParamFloatOrInt(1, 0.0f)));
    return GM_OK;
}

int GM_CDECL gm_mathPow(gmThread* a_thread) {
    const float base = a_thread->ParamFloatOrInt(0, 0.0f);
    const float exp = a_thread->ParamFloatOrInt(1, 1.0f);
    a_thread->PushFloat(std::pow(base, exp));
    return GM_OK;
}

bool varTruthy(const gmVariable& value) {
    if (value.m_type == GM_INT) return value.m_value.m_int != 0;
    if (value.m_type == GM_FLOAT) return value.m_value.m_float != 0.0f;
    if (value.m_type == GM_NULL) return false;
    return true;
}

void ensureSeqSlots() {
    if (g_seqSteps < 1) g_seqSteps = 32;
    if ((int)g_seqTrigs.size() < g_seqSteps) g_seqTrigs.resize((size_t)g_seqSteps);
}

gmTableObject* seqRoot(gmMachine* machine) {
    gmVariable existing = machine->GetGlobals()->Get(machine, "__ss_seq");
    if (existing.m_type == GM_TABLE) return (gmTableObject*)GM_MOBJECT(machine, existing.m_value.m_ref);
    gmTableObject* table = machine->AllocTableObject();
    machine->GetGlobals()->Set(machine, "__ss_seq", gmVariable(table));
    return table;
}

int GM_CDECL gm_seqTagRemove(gmThread* a_thread) {
    if (gmTableObject* self = thisTable(a_thread)) self->Set(a_thread->GetMachine(), "_hostSeqRemove", gmVariable(1));
    return GM_OK;
}

void rememberSeqAction(gmMachine* machine, const gmVariable& action) {
    if (action.m_type != GM_TABLE) return;
    gmTableObject* root = seqRoot(machine);
    auto* table = (gmTableObject*)GM_MOBJECT(machine, action.m_value.m_ref);
    if (table->Get(machine, "tagForRemoval").m_type != GM_FUNCTION) bindMethod(machine, table, "tagForRemoval", gm_seqTagRemove);
    const int count = root->Count();
    for (int i = 0; i < count; ++i) {
        if (root->Get(i).m_value.m_ref == action.m_value.m_ref) return;
    }
    root->Set(machine, count, action);
}

void addSeqTrigger(gmMachine* machine, int step, const gmVariable& action, bool looped) {
    if (action.m_type != GM_TABLE || step < 0) return;
    ensureSeqSlots();
    if (g_seqSteps > 0) step %= g_seqSteps;
    rememberSeqAction(machine, action);
    auto& slot = g_seqTrigs[(size_t)step];
    for (auto& trig : slot) {
        if (trig.action.m_value.m_ref == action.m_value.m_ref) {
            trig.looped = looped;
            return;
        }
    }
    slot.push_back({action, looped});
}

int nextNoteStep(int beat) {
    if (beat < 1) beat = 2;
    ensureSeqSlots();
    const int base = g_seqStep < 0 ? 0 : g_seqStep + 1;
    const int mod = base % beat;
    int next = mod == 0 ? base : base + (beat - mod);
    if (g_seqSteps > 0) next %= g_seqSteps;
    return next;
}

int GM_CDECL gm_getBPM(gmThread* a_thread) {
    a_thread->PushFloat(g_bpm);
    return GM_OK;
}

int GM_CDECL gm_setBPM(gmThread* a_thread) {
    g_bpm = a_thread->ParamFloatOrInt(0, 120.0f);
    if (g_bpm < 1.0f) g_bpm = 120.0f;
    g_seqMs = 62.5 * (120.0 / (double)g_bpm);
    return GM_OK;
}

int GM_CDECL gm_seqStart(gmThread*) {
    g_seqRunning = true;
    return GM_OK;
}

int GM_CDECL gm_seqIsPlaying(gmThread* a_thread) {
    a_thread->PushInt(g_seqRunning ? 1 : 0);
    return GM_OK;
}

int GM_CDECL gm_seqStop(gmThread*) {
    g_seqRunning = false;
    return GM_OK;
}

int GM_CDECL gm_seqPauseAll(gmThread*) {
    g_seqPaused = true;
    return GM_OK;
}

int GM_CDECL gm_seqUnpauseAll(gmThread*) {
    g_seqPaused = false;
    return GM_OK;
}

int GM_CDECL gm_seqGoto(gmThread* a_thread) {
    g_seqStep = (int)a_thread->ParamFloatOrInt(0, -1.0f);
    g_seqAcc = 0;
    return GM_OK;
}

int GM_CDECL gm_seqMsPerStep(gmThread* a_thread) {
    a_thread->PushFloat((float)g_seqMs);
    return GM_OK;
}

int GM_CDECL gm_seqMsTillNext(gmThread* a_thread) {
    double remain = g_seqMs - g_seqAcc;
    if (remain < 0.0) remain = 0.0;
    a_thread->PushFloat((float)remain);
    return GM_OK;
}

int GM_CDECL gm_seqNumSteps(gmThread* a_thread) {
    a_thread->PushInt(g_seqSteps > 0 ? g_seqSteps : 32);
    return GM_OK;
}

int GM_CDECL gm_seqSetNumSteps(gmThread* a_thread) {
    int n = (int)a_thread->ParamFloatOrInt(0, 32.0f);
    if (n < 1) n = 32;
    g_seqSteps = n;
    g_seqTrigs.resize((size_t)n);
    return GM_OK;
}

int GM_CDECL gm_seqClear(gmThread*) {
    for (auto& slot : g_seqTrigs) slot.clear();
    return GM_OK;
}

int GM_CDECL gm_seqSetTrigger(gmThread* a_thread) {
    const int step = (int)a_thread->ParamFloatOrInt(0, -1.0f);
    const bool looped = a_thread->GetNumParams() < 3 || varTruthy(a_thread->Param(2));
    addSeqTrigger(a_thread->GetMachine(), step, a_thread->Param(1), looped);
    return GM_OK;
}

int GM_CDECL gm_seqNextNote(gmThread* a_thread) {
    a_thread->PushInt(nextNoteStep((int)a_thread->ParamFloatOrInt(0, 2.0f)));
    return GM_OK;
}

int GM_CDECL gm_seqSetTriggerOnNext(gmThread* a_thread) {
    const int step = nextNoteStep((int)a_thread->ParamFloatOrInt(0, 2.0f));
    const bool looped = a_thread->GetNumParams() < 3 || varTruthy(a_thread->Param(2));
    addSeqTrigger(a_thread->GetMachine(), step, a_thread->Param(1), looped);
    return GM_OK;
}

int GM_CDECL gm_sequenceFromTable(gmThread* a_thread) {
    gmMachine* machine = a_thread->GetMachine();
    gmTableObject* packed = a_thread->ParamTable(0);
    gmTableObject* sequence = a_thread->ParamTable(1);
    if (!packed || !sequence) return GM_OK;
    int count = 0;
    while (count < packed->Count() && !packed->Get(count).IsNull()) ++count;
    const int size = count * 16;
    for (int i = 0; i < count; ++i) {
        const gmVariable value = packed->Get(i);
        const uint32_t bits = value.m_type == GM_INT ? (uint32_t)value.m_value.m_int :
                              value.m_type == GM_FLOAT ? (uint32_t)value.m_value.m_float : 0;
        for (int j = 0; j < 16; ++j)
            sequence->Set(machine, i * 16 + j, gmVariable((int)((bits >> (j * 2)) & 3)));
    }
    sequence->Set(machine, "size", gmVariable(size));
    a_thread->PushTable(sequence);
    return GM_OK;
}

int GM_CDECL gm_sequenceToTable(gmThread* a_thread) {
    gmMachine* machine = a_thread->GetMachine();
    gmTableObject* sequence = a_thread->ParamTable(0);
    gmTableObject* packed = a_thread->ParamTable(1);
    if (!sequence) return GM_OK;
    if (!packed) packed = machine->AllocTableObject();
    const int size = (int)fieldFloat(sequence, machine, "size", 256);
    for (int i = 0; i < (size + 15) / 16; ++i) {
        uint32_t bits = 0;
        for (int j = 0; j < 16 && i * 16 + j < size; ++j) {
            const gmVariable value = sequence->Get(i * 16 + j);
            const uint32_t step = value.m_type == GM_INT ? (uint32_t)value.m_value.m_int : 0;
            bits |= (step & 3) << (j * 2);
        }
        packed->Set(machine, i, gmVariable((int)bits));
    }
    a_thread->PushTable(packed);
    return GM_OK;
}

bool failed(gmThread::State state);
bool dumpLog(gmMachine& machine);
void placeConfiguredBodies(gmMachine& machine);

void stepSequencer(gmMachine& machine, float dtMs) {
    if (g_seqPaused || pauseProcessIndex(&machine) >= 0) return;
    placeConfiguredBodies(machine);
    if (!g_seqRunning || !(dtMs > 0.0f)) return;
    if (g_seqMs < 1.0) g_seqMs = 62.5;
    ensureSeqSlots();
    g_seqAcc += dtMs;
    int guard = 0;
    while (g_seqAcc >= g_seqMs && guard++ < 8) {
        g_seqAcc -= g_seqMs;
        g_seqStep = g_seqStep < 0 ? 0 : (g_seqStep + 1) % g_seqSteps;
        if (g_seqStep < 0 || g_seqStep >= (int)g_seqTrigs.size()) continue;
        const std::vector<SeqTrig> fired = g_seqTrigs[(size_t)g_seqStep];
        for (const SeqTrig& trig : fired) {
            if (trig.action.m_type != GM_TABLE) continue;
            if (failed(callMethod(machine, trig.action, "execute", nullptr, 0, nullptr))) {
                static int logged = 0;
                if (logged++ < 4) dumpLog(machine);
            }
            auto* table = (gmTableObject*)GM_MOBJECT(&machine, trig.action.m_value.m_ref);
            const gmVariable remove = table->Get(&machine, "_hostSeqRemove");
            const bool drop = !trig.looped || (remove.m_type == GM_INT && remove.m_value.m_int);
            if (!drop) continue;
            auto& live = g_seqTrigs[(size_t)g_seqStep];
            live.erase(std::remove_if(live.begin(), live.end(),
                                      [&](const SeqTrig& item) { return item.action.m_value.m_ref == trig.action.m_value.m_ref; }),
                       live.end());
        }
    }
}

int GM_CDECL gm_setIsLoading(gmThread*) { return GM_OK; }

int GM_CDECL gm_setIsShouldUpdateEntities(gmThread*) { return GM_OK; }

int GM_CDECL gm_isShouldUpdateEntities(gmThread* a_thread) {
    a_thread->PushInt(1);
    return GM_OK;
}

int GM_CDECL gm_gmsClean(gmThread*) { return GM_OK; }

int GM_CDECL gm_gmsSetIsCheckingInfiniteLoop(gmThread*) { return GM_OK; }

int GM_CDECL gm_gmsGetNumObjectsInGC(gmThread* a_thread) {
    a_thread->PushInt(0);
    return GM_OK;
}

int GM_CDECL gm_msSincePlay(gmThread* a_thread) {
    a_thread->PushFloat((float)g_simMs);
    return GM_OK;
}

gmTableObject* entityAllTable(gmMachine* machine) {
    gmVariable rooted = machine->GetGlobals()->Get(machine, "__ss_all");
    if (rooted.m_type != GM_TABLE) return nullptr;
    return (gmTableObject*)GM_MOBJECT(machine, rooted.m_value.m_ref);
}

int entityAllCount(gmMachine* machine) {
    gmTableObject* all = entityAllTable(machine);
    return all ? all->Count() : 0;
}

bool entityBehaviorMatchesType(gmTableObject* behavior, gmMachine* machine, const char* type) {
    if (!behavior || !type || !type[0]) return false;
    gmVariable proc = behavior->Get(machine, "_hostProc");
    if (proc.m_type == GM_STRING) {
        const char* text = ((gmStringObject*)GM_MOBJECT(machine, proc.m_value.m_ref))->GetString();
        if (text && !std::strcmp(text, type)) return true;
    }
    gmVariable cd = behavior->Get(machine, "configureData");
    if (cd.m_type == GM_TABLE) {
        auto* cdt = (gmTableObject*)GM_MOBJECT(machine, cd.m_value.m_ref);
        gmVariable et = cdt->Get(machine, "entType");
        if (et.m_type == GM_STRING) {
            const char* text = ((gmStringObject*)GM_MOBJECT(machine, et.m_value.m_ref))->GetString();
            if (text && !std::strcmp(text, type)) return true;
        }
    }
    return false;
}

const char* surfaceBodyKey(gmTableObject* entity, gmMachine* machine) {
    return entityBehaviorMatchesType(entity, machine, "Platformer_EntityPacks_MarshmallowTree") ||
           entityBehaviorMatchesType(entity, machine, "Platformer_EntityPacks_SwayingTree") ? "headpb" : "mainpb";
}

void collectEntitiesByType(gmMachine* machine, const char* type, std::vector<gmVariable>& out) {
    out.clear();
    gmTableObject* all = entityAllTable(machine);
    if (!all || !type || !type[0]) return;
    const int count = all->Count();
    for (int i = 0; i < count; ++i) {
        gmVariable value = all->Get(i);
        if (value.m_type != GM_TABLE) continue;
        auto* behavior = (gmTableObject*)GM_MOBJECT(machine, value.m_value.m_ref);
        if (entityBehaviorMatchesType(behavior, machine, type)) out.push_back(value);
    }
}

gmTableObject* iterItems(gmTableObject* self, gmMachine* machine) {
    if (!self) return nullptr;
    gmVariable items = self->Get(machine, "_hostItems");
    if (items.m_type != GM_TABLE) return nullptr;
    return (gmTableObject*)GM_MOBJECT(machine, items.m_value.m_ref);
}

int GM_CDECL gm_iterValid(gmThread* a_thread) {
    gmTableObject* self = thisTable(a_thread);
    int valid = 0;
    if (self) {
        gmMachine* machine = a_thread->GetMachine();
        gmTableObject* all = iterItems(self, machine);
        if (!all) all = entityAllTable(machine);
        const int idx = (int)fieldFloat(self, machine, "_hostIdx", 0.0f);
        gmVariable filterVar = self->Get(machine, "_hostFilter");
        const char* filter = nullptr;
        if (filterVar.m_type == GM_STRING)
            filter = ((gmStringObject*)GM_MOBJECT(machine, filterVar.m_value.m_ref))->GetString();
        if (all && idx >= 0 && idx < all->Count()) {
            if (!filter || !filter[0]) valid = 1;
            else {
                gmVariable value = all->Get(idx);
                if (value.m_type == GM_TABLE) {
                    auto* behavior = (gmTableObject*)GM_MOBJECT(machine, value.m_value.m_ref);
                    valid = entityBehaviorMatchesType(behavior, machine, filter) ? 1 : 0;
                }
            }
        }
    }
    a_thread->PushInt(valid);
    return GM_OK;
}

int GM_CDECL gm_iterNext(gmThread* a_thread) {
    gmTableObject* self = thisTable(a_thread);
    if (self) {
        gmMachine* machine = a_thread->GetMachine();
        int idx = (int)fieldFloat(self, machine, "_hostIdx", 0.0f);
        if (iterItems(self, machine)) {
            self->Set(machine, "_hostIdx", gmVariable(idx + 1));
            return GM_OK;
        }
        gmVariable filterVar = self->Get(machine, "_hostFilter");
        const char* filter = nullptr;
        if (filterVar.m_type == GM_STRING)
            filter = ((gmStringObject*)GM_MOBJECT(machine, filterVar.m_value.m_ref))->GetString();
        gmTableObject* all = entityAllTable(machine);
        if (all && filter && filter[0]) {
            for (++idx; idx < all->Count(); ++idx) {
                gmVariable value = all->Get(idx);
                if (value.m_type != GM_TABLE) continue;
                auto* behavior = (gmTableObject*)GM_MOBJECT(machine, value.m_value.m_ref);
                if (entityBehaviorMatchesType(behavior, machine, filter)) break;
            }
        } else
            ++idx;
        self->Set(machine, "_hostIdx", gmVariable(idx));
    }
    return GM_OK;
}

int GM_CDECL gm_iterGet(gmThread* a_thread) {
    gmTableObject* self = thisTable(a_thread);
    if (!self) return GM_OK;
    gmMachine* machine = a_thread->GetMachine();
    gmTableObject* all = iterItems(self, machine);
    if (!all) all = entityAllTable(machine);
    const int idx = (int)fieldFloat(self, machine, "_hostIdx", 0.0f);
    if (all && idx >= 0 && idx < all->Count()) a_thread->Push(all->Get(idx));
    return GM_OK;
}

int GM_CDECL gm_emptyIterator(gmThread* a_thread) {
    gmMachine* machine = a_thread->GetMachine();
    gmTableObject* it = machine->AllocTableObject();
    it->Set(machine, "_hostIdx", gmVariable(0x7fffffff));
    bindMethod(machine, it, "isValid", gm_iterValid);
    bindMethod(machine, it, "goToNext", gm_iterNext);
    bindMethod(machine, it, "get", gm_iterGet);
    a_thread->PushTable(it);
    return GM_OK;
}

int GM_CDECL gm_getAllEntities(gmThread* a_thread) {
    gmMachine* machine = a_thread->GetMachine();
    gmTableObject* it = machine->AllocTableObject();
    const char* filter = a_thread->GetNumParams() > 0 ? a_thread->ParamString(0, "") : "";
    int startIdx = 0;
    if (filter && filter[0]) {
        it->Set(machine, "_hostFilter", gmVariable(machine->AllocStringObject(filter)));
        gmTableObject* all = entityAllTable(machine);
        if (all) {
            for (; startIdx < all->Count(); ++startIdx) {
                gmVariable value = all->Get(startIdx);
                if (value.m_type != GM_TABLE) continue;
                auto* behavior = (gmTableObject*)GM_MOBJECT(machine, value.m_value.m_ref);
                if (entityBehaviorMatchesType(behavior, machine, filter)) break;
            }
        }
    }
    it->Set(machine, "_hostIdx", gmVariable(startIdx));
    bindMethod(machine, it, "isValid", gm_iterValid);
    bindMethod(machine, it, "goToNext", gm_iterNext);
    bindMethod(machine, it, "get", gm_iterGet);
    a_thread->PushTable(it);
    return GM_OK;
}

int GM_CDECL gm_getRandomEntity(gmThread* a_thread) {
    gmMachine* machine = a_thread->GetMachine();
    const char* type = a_thread->ParamString(0, "");
    if (!type || !type[0]) return GM_OK;
    std::vector<gmVariable> matches;
    collectEntitiesByType(machine, type, matches);
    if (matches.empty()) return GM_OK;
    const size_t pick = matches.size() == 1 ? 0 : (size_t)(std::rand() % (int)matches.size());
    a_thread->Push(matches[pick]);
    return GM_OK;
}

int GM_CDECL gm_getRandomPlayer(gmThread* a_thread) {
    gmMachine* machine = a_thread->GetMachine();
    std::vector<gmVariable> matches;
    collectEntitiesByType(machine, "Platformer_Player", matches);
    if (!matches.empty()) {
        a_thread->Push(matches[0]);
        return GM_OK;
    }
    gmVariable rooted = machine->GetGlobals()->Get(machine, "__ss_procs");
    if (rooted.m_type != GM_TABLE) return GM_OK;
    auto* procs = (gmTableObject*)GM_MOBJECT(machine, rooted.m_value.m_ref);
    gmVariable found = procs->Get(machine, "Platformer_Player");
    if (found.m_type == GM_TABLE) a_thread->Push(found);
    return GM_OK;
}

int GM_CDECL gm_entityCount(gmThread* a_thread) {
    a_thread->PushInt(entityAllCount(a_thread->GetMachine()));
    return GM_OK;
}

gmTableObject* behaviorForEntityShell(gmMachine* machine, gmTableObject* shell);

int GM_CDECL gm_tagForDeletion(gmThread* a_thread) {
    gmTableObject* self = thisTable(a_thread);
    if (!self) return GM_OK;
    gmMachine* machine = a_thread->GetMachine();
    self->Set(machine, "_hostDelete", gmVariable(1));
    gmVariable ent = self->Get(machine, "Entity");
    if (ent.m_type == GM_TABLE) {
        auto* shell = (gmTableObject*)GM_MOBJECT(machine, ent.m_value.m_ref);
        shell->Set(machine, "_hostDelete", gmVariable(1));
    }
    if (gmTableObject* behavior = behaviorForEntityShell(machine, self)) {
        if (behavior != self) behavior->Set(machine, "_hostDelete", gmVariable(1));
    }
    return GM_OK;
}

bool entityTaggedForDeletion(gmTableObject* table, gmMachine* machine) {
    if (!table) return false;
    auto flagged = [&](gmTableObject* t) {
        if (!t) return false;
        const gmVariable flag = t->Get(machine, "_hostDelete");
        return (flag.m_type == GM_INT && flag.m_value.m_int) || (flag.m_type == GM_FLOAT && flag.m_value.m_float != 0.0f);
    };
    if (flagged(table)) return true;
    gmVariable ent = table->Get(machine, "Entity");
    if (ent.m_type == GM_TABLE && flagged((gmTableObject*)GM_MOBJECT(machine, ent.m_value.m_ref))) return true;
    return false;
}

void reinsertMainPlayer(gmMachine* machine) {
    gmVariable active = levelMain(machine);
    if (active.m_type != GM_TABLE) return;
    auto* main = (gmTableObject*)GM_MOBJECT(machine, active.m_value.m_ref);
    gmVariable player = main->Get(machine, "player");
    if (player.m_type != GM_TABLE) return;
    auto* table = (gmTableObject*)GM_MOBJECT(machine, player.m_value.m_ref);
    gmVariable behavior = player;
    gmVariable linked = table->Get(machine, "_hostBehavior");
    if (linked.m_type == GM_TABLE) behavior = linked;
    gmVariable rooted = machine->GetGlobals()->Get(machine, "__ss_all");
    gmTableObject* all = nullptr;
    if (rooted.m_type == GM_TABLE) all = (gmTableObject*)GM_MOBJECT(machine, rooted.m_value.m_ref);
    else {
        all = machine->AllocTableObject();
        machine->GetGlobals()->Set(machine, "__ss_all", gmVariable(all));
    }
    const int count = all->Count();
    for (int index = 0; index < count; ++index) {
        if (all->Get(index).m_type == GM_TABLE && all->Get(index).m_value.m_ref == behavior.m_value.m_ref) return;
    }
    all->Set(machine, all->Count(), behavior);
}

int GM_CDECL gm_entityFlush(gmThread* a_thread) {
    gmMachine* machine = a_thread->GetMachine();
    machine->GetGlobals()->Set(machine, "__ss_all", gmVariable(machine->AllocTableObject()));
    reinsertMainPlayer(machine);
    return GM_OK;
}

int GM_CDECL gm_deleteAllEntities(gmThread* a_thread) {
    gmMachine* machine = a_thread->GetMachine();
    machine->GetGlobals()->Set(machine, "__ss_all", gmVariable(machine->AllocTableObject()));
    return GM_OK;
}

int GM_CDECL gm_setALevelLoaded(gmThread*) { return GM_OK; }

gmThread::State callFunction(gmMachine& machine, gmFunctionObject* func, const gmVariable& self, const gmVariable* args, int argCount, gmVariable* result);
gmTableObject* behaviorForEntityShell(gmMachine* machine, gmTableObject* shell);
bool failed(gmThread::State state);
bool dumpLog(gmMachine& machine);
int GM_CDECL gm_getPhysicsData(gmThread* a_thread);
void installMethod(gmMachine* machine, gmTableObject* table, const char* name, gmCFunction fn);
void bindEntityShell(gmMachine* machine, gmTableObject* entity, const char* typeName);
void installEntityBehaviorMethods(gmMachine* machine, gmTableObject* behavior);
void installProcessMethods(gmMachine& machine, const gmVariable& self);
void ensureEntityInited(gmMachine& machine, gmTableObject* behavior);
void ensureEntityHostDrawMethods(gmMachine& machine, gmTableObject* behavior);
bool tableNumber(gmTableObject* table, gmMachine* machine, const char* key, float& out);
bool levelStarted(gmMachine& machine, const gmVariable& active);
void drawScriptedPlayers(gmMachine& machine, const gmVariable& active);

void rootProcessStack(gmMachine& machine) {
    gmTableObject* stack = machine.AllocTableObject();
    for (size_t i = 0; i < g_processStack.size(); ++i) stack->Set(&machine, (int)i, g_processStack[i]);
    machine.GetGlobals()->Set(&machine, "__ss_processStack", gmVariable(stack));
}

void destroyPauseProcess(gmMachine& machine, const gmVariable& value) {
    if (value.m_type != GM_TABLE) return;
    auto* process = (gmTableObject*)GM_MOBJECT(&machine, value.m_value.m_ref);
    if (fieldFloat(process, &machine, "_hostPauseProcess", 0) == 0 ||
        fieldFloat(process, &machine, "_hostPauseDestroyed", 0) != 0) return;
    process->Set(&machine, "_hostPauseDestroyed", gmVariable(1));
    if (failed(callMethod(machine, value, "destructor", nullptr, 0, nullptr))) dumpLog(machine);
    process->Set(&machine, "_hostPauseProcess", gmVariable(0));
}

gmVariable startProcess(gmMachine& machine, const std::string& name, bool replaceStack) {
    gmVariable none;
    none.Nullify();
    gmVariable existing = machine.GetGlobals()->Get(&machine, name.c_str());
    if (existing.m_type != GM_FUNCTION && g_vfs) {
        std::string path = name;
        for (char& c : path)
            if (c == '_') c = '/';
        path += ".gm";
        const auto text = g_vfs->readText(path);
        if (!text) {
            machine.GetLog().LogEntry("ERROR: Could not load script %s", path.c_str());
            return none;
        }
        if (machine.ExecuteString(text->c_str(), nullptr, true, path.c_str())) return none;
        existing = machine.GetGlobals()->Get(&machine, name.c_str());
    }
    if (existing.m_type != GM_FUNCTION) {
        machine.GetLog().LogEntry("unimplemented process %s", name.c_str());
        return none;
    }
    auto* mainFn = (gmFunctionObject*)GM_MOBJECT(&machine, existing.m_value.m_ref);
    gmTableObject* process = machine.AllocTableObject();
    process->Set(&machine, "name", gmVariable(machine.AllocStringObject(name.c_str())));
    bindEntityShell(&machine, process, name.c_str());
    installMethod(&machine, process, "getPhysicsData", gm_getPhysicsData);
    installProcessMethods(machine, gmVariable(process));
    gmVariable arg(process);
    gmVariable result;
    result.Nullify();
    if (callFunction(machine, mainFn, gmVariable(GM_NULL, 0), &arg, 1, &result) != gmThread::KILLED) return none;
    if (result.m_type != GM_TABLE) result = arg;
    if (replaceStack) {
        const auto previous = g_processStack;
        for (auto it = previous.rbegin(); it != previous.rend(); ++it) destroyPauseProcess(machine, *it);
    }
    gmVariable rooted = machine.GetGlobals()->Get(&machine, "__ss_procs");
    gmTableObject* procs = nullptr;
    if (!replaceStack && rooted.m_type == GM_TABLE) procs = (gmTableObject*)GM_MOBJECT(&machine, rooted.m_value.m_ref);
    else {
        procs = machine.AllocTableObject();
        machine.GetGlobals()->Set(&machine, "__ss_procs", gmVariable(procs));
    }
    procs->Set(&machine, name.c_str(), result);
    process->Set(&machine, "__behavior", result);
    if (result.m_type == GM_TABLE) {
        auto* behavior = (gmTableObject*)GM_MOBJECT(&machine, result.m_value.m_ref);
        behavior->Set(&machine, "_hostProc", gmVariable(machine.AllocStringObject(name.c_str())));
    }
    if (replaceStack) {
        g_processStack.clear();
        machine.GetGlobals()->Set(&machine, "__ss_active", result);
    }
    if (result.m_type == GM_TABLE) g_processStack.push_back(result);
    rootProcessStack(machine);
    installProcessMethods(machine, result);
    if (result.m_type == GM_TABLE)
        installMethod(&machine, (gmTableObject*)GM_MOBJECT(&machine, result.m_value.m_ref), "getPhysicsData", gm_getPhysicsData);
    if (failed(callMethod(machine, result, "constructor", nullptr, 0, nullptr))) return none;
    return result;
}

struct Aff {
    float a = 1, b = 0, c = 0, d = 1, tx = 0, ty = 0, tz = 0;
    void mul(float x, float y, float& ox, float& oy) const {
        ox = a * x + b * y + tx;
        oy = c * x + d * y + ty;
    }
    Aff applied(const Aff& o) const {
        Aff r;
        r.a = a * o.a + b * o.c;
        r.b = a * o.b + b * o.d;
        r.tx = a * o.tx + b * o.ty + tx;
        r.c = c * o.a + d * o.c;
        r.d = c * o.b + d * o.d;
        r.ty = c * o.tx + d * o.ty + ty;
        r.tz = tz + o.tz;
        return r;
    }
};

struct RecTri {
    int tex = 0;
    DrawVert v[3];
    float left = -1, right = 1, bottom = -1, top = 1;
    float z = 0;
    int processLayer = 0;
    float distLo = 0;
    float distHi = 0;
};

struct DrawListCall {
    int source = 0;
    size_t beforeTriangle = 0;
    Aff transform;
    float left = -1, right = 1, bottom = -1, top = 1;
    int processLayer = 0;
};

struct DlState {
    std::vector<Aff> mats{Aff{}};
    std::vector<std::array<float, 4>> colors{{{1, 1, 1, 1}}};
    // true: stencil-only draw, the shape must not paint. Checkpoints clear a
    // large rect this way; drawing it is the solid placeholder block.
    std::vector<char> colourMask{0};
    std::vector<float> distLo{0};
    std::vector<float> distHi{0};
    float lineWidth = 0.01f;
    std::vector<RecTri> tris;
    std::vector<DrawListCall> calls;
    bool consumed = false;
    bool dirty = false;
    bool staticCapture = false;
    bool retained = false;
    bool childOnly = false;
    int texture = 0;
    int paletteSource = 0;
    int paletteTexture = 0;
};

std::vector<DlState> g_drawLists;

gmTableObject* videoList(gmMachine* machine);

int drawListIndex(gmTableObject* table) {
    if (!table || !g_machine) return 0;
    const gmVariable idx = table->Get(g_machine, "_hostListIdx");
    if (idx.m_type == GM_INT) return idx.m_value.m_int;
    return 0;
}

void ensureVideoDrawList(gmMachine* machine) {
    if (!machine) return;
    gmTableObject* video = videoList(machine);
    if (!video) return;
    if (video->Get(machine, "_hostListIdx").m_type == GM_INT) return;
    if (g_drawLists.empty()) g_drawLists.push_back(DlState{});
    video->Set(machine, "_hostListIdx", gmVariable(0));
}

DlState& dlist(int idx) {
    if (idx < 0) idx = 0;
    if ((int)g_drawLists.size() <= idx) g_drawLists.resize((size_t)idx + 1);
    return g_drawLists[(size_t)idx];
}
std::unordered_map<gmTableObject*, gmTableObject*> g_shapeList;
std::vector<float> g_buildXY;
std::vector<float> g_buildZ;
int g_buildType = 0;
gmTableObject* g_buildList = nullptr;
bool g_aspectView = false;
float g_camX = 0, g_camY = 0, g_camZ = 0, g_viewScale = 1;
int g_triCount = 0;
int g_processDrawLayer = 0;

int GM_CDECL gm_dlNop(gmThread*) { return GM_OK; }

int GM_CDECL gm_getScreenViewScale(gmThread* a_thread) {
    a_thread->PushFloat(g_viewScale);
    return GM_OK;
}

int GM_CDECL gm_setScreenViewScale(gmThread* a_thread) {
    const float scale = a_thread->ParamFloatOrInt(0, 1);
    if (std::isfinite(scale)) g_viewScale = std::clamp(scale, 0.75f, 1.25f);
    return GM_OK;
}

DlState& listOf(gmTableObject* table) { return dlist(drawListIndex(table)); }

void viewRect(float& left, float& right, float& bottom, float& top);

void submitTri(int li, int tex, float x0, float y0, float u0, float v0, float x1, float y1, float u1, float v1, float x2,
               float y2, float u2, float v2, gmTableObject* list) {
    if (!g_draw || !list) return;
    DlState& L = listOf(list);
    if (L.mats.empty() || L.colors.empty()) return;
    if (!L.colourMask.empty() && L.colourMask.back()) return;
    const Aff& m = L.mats.back();
    const auto& c = L.colors.back();
    auto pt = [&](float x, float y, float u, float v) {
        DrawVert vert;
        m.mul(x, y, vert.x, vert.y);
        vert.r = c[0];
        vert.g = c[1];
        vert.b = c[2];
        vert.a = c[3];
        vert.u = u;
        vert.v = v;
        return vert;
    };
    RecTri rec;
    rec.tex = tex;
    rec.v[0] = pt(x0, y0, u0, v0);
    rec.v[1] = pt(x1, y1, u1, v1);
    rec.v[2] = pt(x2, y2, u2, v2);
    viewRect(rec.left, rec.right, rec.bottom, rec.top);
    rec.z = L.mats.back().tz;
    rec.processLayer = g_processDrawLayer;
    if (!L.distLo.empty()) rec.distLo = L.distLo.back();
    if (!L.distHi.empty()) rec.distHi = L.distHi.back();
    dlist(li).tris.push_back(rec);
    dlist(li).dirty = true;
}

void appendDrawListTriangles(int index, std::vector<RecTri>& output, std::vector<int>& stack) {
    if (index < 0 || index >= (int)g_drawLists.size() ||
        std::find(stack.begin(), stack.end(), index) != stack.end()) return;
    stack.push_back(index);
    const auto& list = g_drawLists[(size_t)index];
    size_t triangle = 0;
    for (const auto& call : list.calls) {
        while (triangle < std::min(call.beforeTriangle, list.tris.size())) output.push_back(list.tris[triangle++]);
        std::vector<RecTri> child;
        appendDrawListTriangles(call.source, child, stack);
        for (auto tri : child) {
            for (auto& vertex : tri.v)
                call.transform.mul(vertex.x, vertex.y, vertex.x, vertex.y);
            tri.z += call.transform.tz;
            tri.left = call.left;
            tri.right = call.right;
            tri.bottom = call.bottom;
            tri.top = call.top;
            tri.processLayer = std::max(tri.processLayer, call.processLayer);
            output.push_back(tri);
        }
    }
    while (triangle < list.tris.size()) output.push_back(list.tris[triangle++]);
    stack.pop_back();
}

std::vector<RecTri> drawListTriangles(int index) {
    std::vector<RecTri> result;
    std::vector<int> stack;
    appendDrawListTriangles(index, result, stack);
    return result;
}

void flushDeferredDrawLists() {
    if (!g_draw) return;
    std::vector<RecTri> ordered;
    for (size_t i = 0; i < g_drawLists.size(); ++i) {
        auto& list = g_drawLists[i];
        // Static lists render only via drawStaticSurface (retail capture path).
        if (list.staticCapture || list.childOnly) continue;
        if (list.dirty && !list.consumed) {
            std::vector<int> stack;
            appendDrawListTriangles((int)i, ordered, stack);
        }
    }
    for (auto& list : g_drawLists) {
        if (!list.staticCapture && !list.retained) {
            list.tris.clear();
            list.calls.clear();
        }
        list.dirty = false;
        list.consumed = false;
    }
    std::stable_sort(ordered.begin(), ordered.end(), [](const RecTri& a, const RecTri& b) {
        return a.processLayer != b.processLayer ? a.processLayer < b.processLayer : a.z < b.z;
    });
    for (const auto& t : ordered)
        g_draw->addTriangles(t.tex, {t.v[0], t.v[1], t.v[2]}, t.left, t.right, t.bottom, t.top, t.distLo, t.distHi);
    g_triCount += (int)ordered.size();
}

void viewRect(float& left, float& right, float& bottom, float& top) {
    const float ar = 1280.0f / 720.0f;
    float scale = g_viewScale < 0.05f ? 1.0f : g_viewScale;
    float visW = 0, visH = 0;
    if (g_aspectView) {
        visH = 1.0f / scale;
        visW = visH * ar;
    } else {
        const float sintheta = 0.44721359f;
        const float z = std::fabs(g_camZ);
        if (z > 1e-4f) {
            visW = 4.0f * z * sintheta / scale;
            visH = visW / ar;
        } else {
            visH = 16.0f / scale;
            visW = visH * ar;
        }
    }
    const float cx = g_aspectView ? 0.0f : g_camX;
    const float cy = g_aspectView ? 0.0f : g_camY;
    left = cx - visW * 0.5f;
    right = cx + visW * 0.5f;
    bottom = cy - visH * 0.5f;
    top = cy + visH * 0.5f;
}

void emitTri(gmTableObject* list, float x0, float y0, float x1, float y1, float x2, float y2) {
    submitTri(drawListIndex(list), 0, x0, y0, 0, 0, x1, y1, 0, 0, x2, y2, 0, 0, list);
}

void emitTexTri(gmTableObject* list, int texture, float x0, float y0, float u0, float v0, float x1, float y1, float u1,
                float v1, float x2, float y2, float u2, float v2) {
    submitTri(drawListIndex(list), texture, x0, y0, u0, v0, x1, y1, u1, v1, x2, y2, u2, v2, list);
}

void emitLine(gmTableObject* list, float x0, float y0, float x1, float y1) {
    const float dx = x1 - x0, dy = y1 - y0;
    const float len = std::hypot(dx, dy);
    if (len < 1e-6f || !list) return;
    const float w = listOf(list).lineWidth * 0.5f;
    const float nx = -dy / len * w, ny = dx / len * w;
    emitTri(list, x0 + nx, y0 + ny, x1 + nx, y1 + ny, x1 - nx, y1 - ny);
    emitTri(list, x0 + nx, y0 + ny, x1 - nx, y1 - ny, x0 - nx, y0 - ny);
}

void emitXY(gmTableObject* list, int type, const std::vector<float>& xy, const std::vector<float>& zs = {}) {
    if (!list) return;
    auto depth = [&](size_t i) { return i / 2 < zs.size() ? zs[i / 2] : 0.0f; };
    auto triangle = [&](size_t a, size_t b, size_t c) {
        auto& matrix = listOf(list).mats.back();
        const float z = matrix.tz;
        matrix.tz += (depth(a) + depth(b) + depth(c)) / 3;
        emitTri(list, xy[a], xy[a + 1], xy[b], xy[b + 1], xy[c], xy[c + 1]);
        matrix.tz = z;
    };
    auto line = [&](size_t a, size_t b) {
        auto& matrix = listOf(list).mats.back();
        const float z = matrix.tz;
        matrix.tz += (depth(a) + depth(b)) / 2;
        emitLine(list, xy[a], xy[a + 1], xy[b], xy[b + 1]);
        matrix.tz = z;
    };
    if (type == 6) {
        for (size_t i = 0; i + 7 < xy.size(); i += 8) {
            triangle(i, i + 2, i + 4);
            triangle(i, i + 4, i + 6);
        }
    } else if (type == 0) {
        for (size_t i = 0; i + 3 < xy.size(); i += 4) line(i, i + 2);
    } else if (type == 1 || type == 2) {
        for (size_t i = 0; i + 3 < xy.size(); i += 2) line(i, i + 2);
        if (type == 2 && xy.size() >= 4) line(xy.size() - 2, 0);
    } else if (type == 3) {
        for (size_t i = 0; i + 5 < xy.size(); i += 6) triangle(i, i + 2, i + 4);
    } else if (type == 4 && xy.size() >= 6) {
        for (size_t i = 0; i + 5 < xy.size(); i += 2) triangle(i, i + 2, i + 4);
    } else if (xy.size() >= 6) {
        for (size_t i = 2; i + 3 < xy.size(); i += 2)
            triangle(0, i, i + 2);
    }
}

void readPoints(gmMachine* machine, gmTableObject* shape, std::vector<float>& xy, int& type, std::vector<float>& zs) {
    type = 5;
    gmVariable typeVar = shape->Get(machine, "type");
    if (typeVar.m_type == GM_INT) type = typeVar.m_value.m_int;
    else if (typeVar.m_type == GM_FLOAT) type = (int)typeVar.m_value.m_float;
    gmVariable points = shape->Get(machine, "points");
    if (points.m_type != GM_TABLE) return;
    auto* table = (gmTableObject*)GM_MOBJECT(machine, points.m_value.m_ref);
    const int count = table->Count();
    for (int i = 0; i < count; ++i) {
        gmVariable entry = table->Get(i);
        if (entry.m_type != GM_TABLE) continue;
        auto* point = (gmTableObject*)GM_MOBJECT(machine, entry.m_value.m_ref);
        xy.push_back(fieldFloat(point, machine, "x", 0.0f));
        xy.push_back(fieldFloat(point, machine, "y", 0.0f));
        zs.push_back(fieldFloat(point, machine, "z", 0.0f));
    }
}

void paintList(gmThread* a_thread, gmTableObject* self, int colourIndex) {
    if (!self) return;
    gmMachine* machine = a_thread->GetMachine();
    float r = 1, g = 1, b = 1, a = 1;
    const int params = a_thread->GetNumParams();
    if (params > colourIndex && a_thread->Param(colourIndex).m_type == GM_STRING) {
        Colour named;
        if (schemeColour(a_thread->ParamString(colourIndex, ""), named)) {
            r = named.r;
            g = named.g;
            b = named.b;
            a = named.a;
        }
        if (params > colourIndex + 1 && a_thread->Param(colourIndex + 1).m_type != GM_TABLE)
            a = a_thread->ParamFloatOrInt(colourIndex + 1, 1.0f);
    } else if (params > colourIndex && a_thread->Param(colourIndex).m_type == GM_TABLE) {
        const Colour colour = colourOf(a_thread, colourIndex);
        r = colour.r;
        g = colour.g;
        b = colour.b;
        a = colour.a;
    } else if (params >= colourIndex + 3) {
        r = a_thread->ParamFloatOrInt(colourIndex, 1.0f);
        g = a_thread->ParamFloatOrInt(colourIndex + 1, 1.0f);
        b = a_thread->ParamFloatOrInt(colourIndex + 2, 1.0f);
        a = a_thread->ParamFloatOrInt(colourIndex + 3, 1.0f);
    }
    auto& colour = listOf(self).colors.back();
    colour = {r, g, b, a};
    self->Set(machine, "r", gmVariable(r));
    self->Set(machine, "g", gmVariable(g));
    self->Set(machine, "b", gmVariable(b));
    self->Set(machine, "a", gmVariable(a));
}

bool argXY(gmThread* a_thread, int index, float& x, float& y) {
    if (a_thread->GetNumParams() <= index) return false;
    if (a_thread->Param(index).m_type == GM_TABLE) {
        auto* point = (gmTableObject*)GM_MOBJECT(a_thread->GetMachine(), a_thread->Param(index).m_value.m_ref);
        x = fieldFloat(point, a_thread->GetMachine(), "x", 0.0f);
        y = fieldFloat(point, a_thread->GetMachine(), "y", 0.0f);
        return true;
    }
    if (a_thread->GetNumParams() <= index + 1) return false;
    x = a_thread->ParamFloatOrInt(index, 0.0f);
    y = a_thread->ParamFloatOrInt(index + 1, 0.0f);
    return true;
}

float vertexZ(gmThread* thread) {
    if (thread->GetNumParams() > 0 && thread->ParamType(0) == GM_TABLE)
        return thread->ParamFloatOrInt(1, fieldFloat(thread->ParamTable(0), thread->GetMachine(), "z", 0));
    return thread->ParamFloatOrInt(2, 0);
}

int GM_CDECL gm_shapePlot(gmThread* a_thread) {
    gmTableObject* self = thisTable(a_thread);
    if (!self) return GM_OK;
    float x = 0, y = 0;
    if (!argXY(a_thread, 0, x, y)) return GM_OK;
    gmMachine* machine = a_thread->GetMachine();
    gmVariable points = self->Get(machine, "points");
    gmTableObject* table = points.m_type == GM_TABLE ? (gmTableObject*)GM_MOBJECT(machine, points.m_value.m_ref) : machine->AllocTableObject();
    if (points.m_type != GM_TABLE) self->Set(machine, "points", gmVariable(table));
    gmTableObject* point = machine->AllocTableObject();
    point->Set(machine, "x", gmVariable(x));
    point->Set(machine, "y", gmVariable(y));
    point->Set(machine, "z", gmVariable(vertexZ(a_thread)));
    if (a_thread->GetNumParams() >= 5 && a_thread->ParamType(0) != GM_TABLE) {
        point->Set(machine, "u", gmVariable(a_thread->ParamFloatOrInt(3, 0)));
        point->Set(machine, "v", gmVariable(a_thread->ParamFloatOrInt(4, 0)));
    }
    table->Set(machine, table->Count(), gmVariable(point));
    return GM_OK;
}

int GM_CDECL gm_shapeEnd(gmThread* a_thread) {
    gmTableObject* self = thisTable(a_thread);
    if (!self) return GM_OK;
    gmMachine* machine = a_thread->GetMachine();
    // Filled circles set this on the shape. A pointer set of shape objects
    // dangles after the screen-change GC and a recycled address then no-ops
    // or writes into a freed draw list.
    const gmVariable defer = self->Get(machine, "_hostDefer");
    if ((defer.m_type == GM_INT && defer.m_value.m_int) || (defer.m_type == GM_FLOAT && defer.m_value.m_float != 0.0f))
        return GM_OK;
    auto owner = g_shapeList.find(self);
    gmTableObject* list = owner == g_shapeList.end() ? g_buildList : owner->second;
    if (owner != g_shapeList.end()) g_shapeList.erase(owner);
    if (!list) return GM_OK;
    std::vector<float> xy, zs;
    int type = 5;
    readPoints(a_thread->GetMachine(), self, xy, type, zs);
    emitXY(list, type, xy, zs);
    return GM_OK;
}

int GM_CDECL gm_videoShapeReset(gmThread* a_thread) {
    gmTableObject* self = thisTable(a_thread);
    if (!self) return GM_OK;
    gmMachine* machine = a_thread->GetMachine();
    self->Set(machine, "points", gmVariable(machine->AllocTableObject()));
    return GM_OK;
}

void bindVideoShapeMethods(gmMachine* machine, gmTableObject* shape) {
    bindMethod(machine, shape, "reset", gm_videoShapeReset);
    bindMethod(machine, shape, "plotVertex", gm_shapePlot);
    bindMethod(machine, shape, "endShape", gm_shapeEnd);
    shape->Set(machine, "_hostDefer", gmVariable(1));
}

int GM_CDECL gm_videoBeginShape(gmThread* a_thread) {
    gmMachine* machine = a_thread->GetMachine();
    gmTableObject* shape = machine->AllocTableObject();
    const int type = (int)a_thread->ParamFloatOrInt(0, 5.0f);
    shape->Set(machine, "type", gmVariable(type));
    shape->Set(machine, "points", gmVariable(machine->AllocTableObject()));
    bindVideoShapeMethods(machine, shape);
    a_thread->PushTable(shape);
    return GM_OK;
}

int GM_CDECL gm_playerTestFn(gmThread* a_thread) {
    gmTableObject* self = thisTable(a_thread);
    if (!self) return GM_OK;
    gmMachine* machine = a_thread->GetMachine();
    if (a_thread->GetNumParams() > 0) {
        self->Set(machine, "_hostTestFn", gmVariable((int)a_thread->ParamFloatOrInt(0, 0.0f)));
        return GM_OK;
    }
    const gmVariable flag = self->Get(machine, "_hostTestFn");
    // Unset: script owns draw/preDraw (retail engine testfn gate idle). Zero: testDraw after testfn(0).
    if (flag.m_type == GM_NULL) {
        a_thread->PushInt(1);
        return GM_OK;
    }
    if (flag.m_type == GM_INT) {
        a_thread->PushInt(flag.m_value.m_int ? 1 : 0);
        return GM_OK;
    }
    if (flag.m_type == GM_FLOAT) {
        a_thread->PushInt(flag.m_value.m_float != 0.0f ? 1 : 0);
        return GM_OK;
    }
    a_thread->PushInt(1);
    return GM_OK;
}

int GM_CDECL gm_dlSetColour(gmThread* a_thread) {
    paintList(a_thread, thisTable(a_thread), 0);
    return GM_OK;
}

int GM_CDECL gm_setColourScheme(gmThread* a_thread) {
    activateColourScheme((int)a_thread->ParamFloatOrInt(0, 0.0f));
    return GM_OK;
}

int GM_CDECL gm_getColourScheme(gmThread* a_thread) {
    a_thread->PushInt(g_colourScheme);
    return GM_OK;
}

int GM_CDECL gm_schemeSetColour(gmThread* a_thread) {
    if (a_thread->GetNumParams() < 2) return GM_OK;
    const gmVariable& listVar = a_thread->Param(a_thread->GetNumParams() - 1);
    if (listVar.m_type != GM_TABLE) return GM_OK;
    paintList(a_thread, (gmTableObject*)GM_MOBJECT(a_thread->GetMachine(), listVar.m_value.m_ref), 0);
    return GM_OK;
}

int GM_CDECL gm_schemeSetInterpolated(gmThread* a_thread) {
    if (a_thread->GetNumParams() < 4) return GM_OK;
    const gmVariable& listVar = a_thread->Param(a_thread->GetNumParams() - 1);
    if (listVar.m_type != GM_TABLE) return GM_OK;
    float t = a_thread->ParamFloatOrInt(0, 0.0f);
    if (t < 0.0f) t = 0.0f;
    if (t > 1.0f) t = 1.0f;
    Colour from{};
    Colour to{};
    schemeColour(a_thread->ParamString(1, ""), from);
    schemeColour(a_thread->ParamString(2, ""), to);
    float alpha = 1.0f;
    if (a_thread->GetNumParams() >= 5 && a_thread->Param(3).m_type != GM_TABLE)
        alpha = a_thread->ParamFloatOrInt(3, 1.0f);
    auto* self = (gmTableObject*)GM_MOBJECT(a_thread->GetMachine(), listVar.m_value.m_ref);
    listOf(self).colors.back() = {to.r + (from.r - to.r) * t, to.g + (from.g - to.g) * t, to.b + (from.b - to.b) * t, alpha};
    return GM_OK;
}

int GM_CDECL gm_dlClear(gmThread* a_thread) {
    gmTableObject* self = thisTable(a_thread);
    if (!self || !g_draw) return GM_OK;
    const auto& c = listOf(self).colors.back();
    g_draw->addClear(c[0], c[1], c[2], c[3]);
    return GM_OK;
}

int GM_CDECL gm_dlDrawStatic(gmThread* a_thread) {
    gmTableObject* self = thisTable(a_thread);
    if (!self || !g_draw) return GM_OK;
    const int li = drawListIndex(self);
    float left = 0, right = 0, bottom = 0, top = 0;
    viewRect(left, right, bottom, top);
    DlState& dst = dlist(li);
    for (size_t i = 0; i < g_drawLists.size(); ++i) {
        if ((int)i == li) continue;
        auto& src = g_drawLists[i];
        if (!src.staticCapture || (src.tris.empty() && src.calls.empty())) continue;
        const auto triangles = drawListTriangles((int)i);
        if (li == 0) {
            for (const auto& t : triangles)
                g_draw->addTriangles(t.tex, {t.v[0], t.v[1], t.v[2]}, left, right, bottom, top, t.distLo, t.distHi);
            ++g_triCount;
        } else {
            for (auto t : triangles) {
                t.left = left;
                t.right = right;
                t.bottom = bottom;
                t.top = top;
                dst.tris.push_back(t);
            }
            dst.dirty = true;
        }
        src.consumed = true;
    }
    return GM_OK;
}

int GM_CDECL gm_dlCallDrawList(gmThread* a_thread) {
    gmTableObject* self = thisTable(a_thread);
    if (!self || a_thread->GetNumParams() < 1) return GM_OK;
    const gmVariable& childVar = a_thread->Param(0);
    if (childVar.m_type != GM_TABLE) return GM_OK;
    auto* child = (gmTableObject*)GM_MOBJECT(a_thread->GetMachine(), childVar.m_value.m_ref);
    const int dstIdx = drawListIndex(self);
    const int srcIdx = drawListIndex(child);
    if (srcIdx < 0 || srcIdx >= (int)g_drawLists.size() || srcIdx == dstIdx) return GM_OK;
    g_drawLists[(size_t)srcIdx].consumed = true;
    g_drawLists[(size_t)srcIdx].retained = true;
    g_drawLists[(size_t)srcIdx].childOnly = true;
    auto& dst = dlist(dstIdx);
    if (dst.mats.empty()) return GM_OK;
    DrawListCall call;
    call.source = srcIdx;
    call.beforeTriangle = dst.tris.size();
    call.transform = dst.mats.back();
    call.processLayer = g_processDrawLayer;
    viewRect(call.left, call.right, call.bottom, call.top);
    dst.calls.push_back(call);
    dst.dirty = true;
    return GM_OK;
}

int GM_CDECL gm_dlReset(gmThread* a_thread) {
    gmTableObject* self = thisTable(a_thread);
    if (!self) return GM_OK;
    const int idx = drawListIndex(self);
    const bool capture = dlist(idx).staticCapture;
    const bool retained = dlist(idx).retained;
    const bool childOnly = dlist(idx).childOnly;
    const bool consumed = dlist(idx).consumed;
    dlist(idx) = DlState{};
    dlist(idx).staticCapture = capture;
    dlist(idx).retained = retained;
    dlist(idx).childOnly = childOnly;
    dlist(idx).consumed = consumed;
    gmMachine* machine = a_thread->GetMachine();
    self->Set(machine, "r", gmVariable(1.0f));
    self->Set(machine, "g", gmVariable(1.0f));
    self->Set(machine, "b", gmVariable(1.0f));
    self->Set(machine, "a", gmVariable(1.0f));
    return GM_OK;
}

int GM_CDECL gm_dlPushMatrix(gmThread* a_thread) {
    gmTableObject* self = thisTable(a_thread);
    if (!self) return GM_OK;
    auto& mats = listOf(self).mats;
    mats.push_back(mats.back());
    return GM_OK;
}

int GM_CDECL gm_dlPopMatrix(gmThread* a_thread) {
    gmTableObject* self = thisTable(a_thread);
    if (!self) return GM_OK;
    auto& mats = listOf(self).mats;
    if (mats.size() > 1) mats.pop_back();
    return GM_OK;
}

int GM_CDECL gm_dlMultMatrix(gmThread* a_thread) {
    gmTableObject* self = thisTable(a_thread);
    if (!self || a_thread->Param(0).m_type != GM_TABLE) return GM_OK;
    auto* matrix = (gmTableObject*)GM_MOBJECT(a_thread->GetMachine(), a_thread->Param(0).m_value.m_ref);
    const Aff transform = listOf(matrix).mats.back();
    auto& mats = listOf(self).mats;
    mats.back() = mats.back().applied(transform);
    return GM_OK;
}

int GM_CDECL gm_dlTranslate(gmThread* a_thread) {
    gmTableObject* self = thisTable(a_thread);
    if (!self) return GM_OK;
    float x = 0, y = 0, z = 0;
    const gmVariable& p0 = a_thread->Param(0);
    if (p0.m_type == GM_TABLE) {
        argXY(a_thread, 0, x, y);
        z = a_thread->ParamFloatOrInt(1, 0.0f);
    } else {
        x = a_thread->ParamFloatOrInt(0, 0.0f);
        y = a_thread->ParamFloatOrInt(1, 0.0f);
        z = a_thread->ParamFloatOrInt(2, 0.0f);
    }
    Aff t;
    t.tx = x;
    t.ty = y;
    t.tz = z;
    auto& mats = listOf(self).mats;
    mats.back() = mats.back().applied(t);
    return GM_OK;
}

int GM_CDECL gm_dlScale(gmThread* a_thread) {
    gmTableObject* self = thisTable(a_thread);
    if (!self) return GM_OK;
    Aff s;
    const float sx = a_thread->ParamFloatOrInt(0, 1.0f);
    s.a = sx;
    s.d = a_thread->ParamFloatOrInt(1, sx);
    auto& mats = listOf(self).mats;
    mats.back() = mats.back().applied(s);
    return GM_OK;
}

int GM_CDECL gm_dlRotate(gmThread* a_thread) {
    gmTableObject* self = thisTable(a_thread);
    if (!self) return GM_OK;
    float angle = a_thread->ParamFloatOrInt(0, 0.0f);
    if (a_thread->GetNumParams() > 0 && a_thread->Param(0).m_type == GM_TABLE) {
        float x = 0, y = 0;
        argXY(a_thread, 0, x, y);
        angle = std::atan2(y, x);
    }
    const float co = std::cos(angle), si = std::sin(angle);
    Aff r;
    r.a = co;
    r.b = -si;
    r.c = si;
    r.d = co;
    auto& mats = listOf(self).mats;
    mats.back() = mats.back().applied(r);
    return GM_OK;
}

int GM_CDECL gm_createMatrix(gmThread* a_thread) {
    gmMachine* machine = a_thread->GetMachine();
    auto* matrix = machine->AllocTableObject();
    matrix->Set(machine, "_hostListIdx", gmVariable((int)g_drawLists.size()));
    g_drawLists.push_back(DlState{});
    bindMethod(machine, matrix, "reset", gm_dlReset);
    bindMethod(machine, matrix, "translate", gm_dlTranslate);
    bindMethod(machine, matrix, "scale", gm_dlScale);
    bindMethod(machine, matrix, "rotate", gm_dlRotate);
    bindMethod(machine, matrix, "rotateZ", gm_dlRotate);
    a_thread->PushTable(matrix);
    return GM_OK;
}

int GM_CDECL gm_dlPushAttr(gmThread* a_thread) {
    gmTableObject* self = thisTable(a_thread);
    if (!self) return GM_OK;
    DlState& list = listOf(self);
    list.colors.push_back(list.colors.back());
    list.colourMask.push_back(list.colourMask.back());
    list.distLo.push_back(list.distLo.back());
    list.distHi.push_back(list.distHi.back());
    return GM_OK;
}

int GM_CDECL gm_dlPopAttr(gmThread* a_thread) {
    gmTableObject* self = thisTable(a_thread);
    if (!self) return GM_OK;
    DlState& list = listOf(self);
    if (list.colors.size() > 1) list.colors.pop_back();
    if (list.colourMask.size() > 1) list.colourMask.pop_back();
    if (list.distLo.size() > 1) list.distLo.pop_back();
    if (list.distHi.size() > 1) list.distHi.pop_back();
    return GM_OK;
}

int GM_CDECL gm_dlSetColourMask(gmThread* a_thread) {
    gmTableObject* self = thisTable(a_thread);
    if (!self) return GM_OK;
    DlState& list = listOf(self);
    if (list.colourMask.empty()) list.colourMask.push_back(0);
    list.colourMask.back() = a_thread->ParamFloatOrInt(0, 0.0f) != 0.0f ? 1 : 0;
    return GM_OK;
}

int GM_CDECL gm_dlSetOrderTransparent(gmThread* a_thread) {
    gmTableObject* self = thisTable(a_thread);
    if (!self) return GM_OK;
    auto& mats = listOf(self).mats;
    if (!mats.empty()) mats.back().tz = a_thread->ParamFloatOrInt(0, 0.0f);
    return GM_OK;
}

int GM_CDECL gm_dlSetDistance(gmThread* a_thread) {
    gmTableObject* self = thisTable(a_thread);
    if (!self) return GM_OK;
    DlState& list = listOf(self);
    if (list.distLo.empty()) list.distLo.push_back(0);
    if (list.distHi.empty()) list.distHi.push_back(0);
    list.distLo.back() = a_thread->ParamFloatOrInt(0, 0.0f);
    list.distHi.back() = a_thread->ParamFloatOrInt(1, 0.0f);
    return GM_OK;
}

void emitTexturedShape(gmMachine* machine, gmTableObject* list, gmTableObject* shape, int handle, bool flipV = false) {
    if (!list || !shape) return;
    std::vector<float> xy, zs;
    int type;
    readPoints(machine, shape, xy, type, zs);
    if (handle <= 0) {
        emitXY(list, type, xy, zs);
        return;
    }
    const gmVariable vertices = shape->Get(machine, "points");
    if (vertices.m_type != GM_TABLE) return;
    auto* points = (gmTableObject*)GM_MOBJECT(machine, vertices.m_value.m_ref);
    auto triangle = [&](int a, int b, int c) {
        float x[3], y[3], u[3], v[3], z = 0;
        const int indices[] = {a, b, c};
        for (int j = 0; j < 3; ++j) {
            const gmVariable entry = points->Get(indices[j]);
            if (entry.m_type != GM_TABLE) return;
            auto* point = (gmTableObject*)GM_MOBJECT(machine, entry.m_value.m_ref);
            x[j] = fieldFloat(point, machine, "x", 0);
            y[j] = fieldFloat(point, machine, "y", 0);
            u[j] = fieldFloat(point, machine, "u", 0);
            v[j] = fieldFloat(point, machine, "v", 0);
            if (flipV) v[j] = 1 - v[j];
            z += fieldFloat(point, machine, "z", 0) / 3;
        }
        auto& matrix = listOf(list).mats.back();
        const float depth = matrix.tz;
        matrix.tz += z;
        emitTexTri(list, handle, x[0], y[0], u[0], v[0], x[1], y[1], u[1], v[1], x[2], y[2], u[2], v[2]);
        matrix.tz = depth;
    };
    const int count = points->Count();
    if (type == 6) {
        for (int i = 0; i + 3 < count; i += 4) {
            triangle(i, i + 1, i + 2);
            triangle(i, i + 2, i + 3);
        }
    } else if (type == 3) {
        for (int i = 0; i + 2 < count; i += 3) triangle(i, i + 1, i + 2);
    } else if (type == 4) {
        for (int i = 0; i + 2 < count; ++i)
            triangle(i + (i % 2), i + 1 - (i % 2), i + 2);
    } else if (type == 5) {
        for (int i = 1; i + 1 < count; ++i) triangle(0, i, i + 1);
    }
}

int GM_CDECL gm_dlSetTexture(gmThread* thread) {
    auto* self = thisTable(thread);
    if (!self) return GM_OK;
    auto& state = listOf(self);
    const int handle = thread->ParamType(0) == GM_TABLE ?
        (int)fieldFloat(thread->ParamTable(0), thread->GetMachine(), "handle", 0) : (int)thread->ParamFloatOrInt(0, 0);
    state.texture = handle == state.paletteSource && state.paletteTexture > 0 ? state.paletteTexture : handle;
    return GM_OK;
}

int GM_CDECL gm_dlClearTexture(gmThread* thread) {
    if (auto* self = thisTable(thread)) listOf(self).texture = 0;
    return GM_OK;
}

int GM_CDECL gm_dlDrawShape(gmThread* a_thread) {
    gmTableObject* self = thisTable(a_thread);
    gmTableObject* shape = a_thread->ParamTable(0);
    if (!self || !shape) return GM_OK;
    gmMachine* machine = a_thread->GetMachine();
    if (g_drawnPlayer && fieldFloat(g_drawnPlayer, machine, "stickyOn", 1) == 0) {
        const gmVariable auras = g_drawnPlayer->Get(machine, "auraShapes");
        if (auras.m_type == GM_TABLE) {
            auto* shapes = (gmTableObject*)GM_MOBJECT(machine, auras.m_value.m_ref);
            for (int i = 0; i < shapes->Count(); ++i) {
                const gmVariable aura = shapes->Get(i);
                if (aura.m_type != GM_TABLE || GM_MOBJECT(machine, aura.m_value.m_ref) != shape) continue;
                const gmVariable primary = g_drawnPlayer->Get(machine, "mainpb");
                if (primary.m_type != GM_TABLE) break;
                auto* body = (gmTableObject*)GM_MOBJECT(machine, primary.m_value.m_ref);
                auto& list = listOf(self);
                const Aff savedMatrix = list.mats.back();
                const auto savedColour = list.colors.back();
                list.mats.back().tx = fieldFloat(body, machine, "x", 0);
                list.mats.back().ty = fieldFloat(body, machine, "y", 0);
                list.colors.back() = {0, 0, 0, 1};
                const float radius = fieldFloat(g_drawnPlayer, machine, "radius", 0.5f) * 1.3f;
                std::vector<float> circle{0, 0};
                for (int point = 0; point <= 64; ++point) {
                    const float angle = 6.2831853f * point / 64;
                    circle.insert(circle.end(), {radius * std::cos(angle), radius * std::sin(angle)});
                }
                emitXY(self, 5, circle);
                list.mats.back() = savedMatrix;
                list.colors.back() = savedColour;
                return GM_OK;
            }
        }
    }
    emitTexturedShape(machine, self, shape, listOf(self).texture);
    return GM_OK;
}

int GM_CDECL gm_dlDrawShapeWithTexture(gmThread* a_thread) {
    gmTableObject* self = thisTable(a_thread);
    gmTableObject* shape = a_thread->ParamTable(0);
    if (!self || !shape) return GM_OK;
    gmMachine* machine = a_thread->GetMachine();
    int handle = (int)a_thread->ParamFloatOrInt(1, 0);
    if (a_thread->ParamType(1) == GM_TABLE)
        handle = (int)fieldFloat(a_thread->ParamTable(1), machine, "handle", 0);
    const auto& state = listOf(self);
    if (handle == state.paletteSource && state.paletteTexture > 0) handle = state.paletteTexture;
    emitTexturedShape(machine, self, shape, handle);
    return GM_OK;
}

int GM_CDECL gm_dlBeginShape(gmThread* a_thread) {
    gmMachine* machine = a_thread->GetMachine();
    gmTableObject* shape = machine->AllocTableObject();
    const int type = (int)a_thread->ParamFloatOrInt(0, 5.0f);
    shape->Set(machine, "type", gmVariable(type));
    shape->Set(machine, "points", gmVariable(machine->AllocTableObject()));
    bindMethod(machine, shape, "plotVertex", gm_shapePlot);
    bindMethod(machine, shape, "endShape", gm_shapeEnd);
    bindMethod(machine, shape, "reset", gm_videoShapeReset);
    g_buildType = type;
    g_buildXY.clear();
    g_buildZ.clear();
    g_buildList = thisTable(a_thread);
    g_shapeList[shape] = g_buildList;
    a_thread->PushTable(shape);
    return GM_OK;
}

int GM_CDECL gm_dlPlot(gmThread* a_thread) {
    float x = 0, y = 0;
    if (!argXY(a_thread, 0, x, y)) return GM_OK;
    g_buildXY.push_back(x);
    g_buildXY.push_back(y);
    g_buildZ.push_back(vertexZ(a_thread));
    return GM_OK;
}

int GM_CDECL gm_dlEndShape(gmThread* a_thread) {
    emitXY(thisTable(a_thread), g_buildType, g_buildXY, g_buildZ);
    g_buildXY.clear();
    g_buildZ.clear();
    return GM_OK;
}

int GM_CDECL gm_dlLineWidth(gmThread* a_thread) {
    gmTableObject* self = thisTable(a_thread);
    if (self) listOf(self).lineWidth = a_thread->ParamFloatOrInt(0, 0.01f);
    return GM_OK;
}

int GM_CDECL gm_dlWorldView(gmThread*) {
    g_aspectView = false;
    return GM_OK;
}

int GM_CDECL gm_dlAspectView(gmThread*) {
    g_aspectView = true;
    return GM_OK;
}

int GM_CDECL gm_setCamera(gmThread* a_thread) {
    g_camX = a_thread->ParamFloatOrInt(0, 0.0f);
    g_camY = a_thread->ParamFloatOrInt(1, 0.0f);
    if (a_thread->GetNumParams() > 2) g_camZ = a_thread->ParamFloatOrInt(2, 0.0f);
    return GM_OK;
}

int GM_CDECL gm_camX(gmThread* a_thread) {
    a_thread->PushFloat(g_camX);
    return GM_OK;
}

int GM_CDECL gm_camY(gmThread* a_thread) {
    a_thread->PushFloat(g_camY);
    return GM_OK;
}

int GM_CDECL gm_camZ(gmThread* a_thread) {
    a_thread->PushFloat(g_camZ);
    return GM_OK;
}

int GM_CDECL gm_videoPixelsW(gmThread* a_thread) {
    a_thread->PushInt(1280);
    return GM_OK;
}

int GM_CDECL gm_videoPixelsH(gmThread* a_thread) {
    a_thread->PushInt(720);
    return GM_OK;
}

int GM_CDECL gm_videoAspect(gmThread* a_thread) {
    a_thread->PushFloat(1280.0f / 720.0f);
    return GM_OK;
}

void emitQuad(gmTableObject* list, float x1, float y1, float x2, float y2);
int textureId(const std::string& path);
int GM_CDECL gm_setNormalFont(gmThread* a_thread);
int GM_CDECL gm_dlSetOrderLast(gmThread* a_thread);
int GM_CDECL gm_dlPrint(gmThread* a_thread);
int GM_CDECL gm_dlSetTextureSubImg(gmThread* a_thread);

int GM_CDECL gm_dlDrawAnimation(gmThread* a_thread) {
    gmTableObject* list = thisTable(a_thread);
    gmMachine* machine = a_thread->GetMachine();
    int handle = 0;
    gmTableObject* shape = nullptr;
    if (a_thread->GetNumParams() > 0 && a_thread->Param(0).m_type == GM_TABLE) {
        auto* animTable = (gmTableObject*)GM_MOBJECT(machine, a_thread->Param(0).m_value.m_ref);
        const gmVariable custom = animTable->Get(machine, "_hostShape");
        if (custom.m_type == GM_TABLE) shape = (gmTableObject*)GM_MOBJECT(machine, custom.m_value.m_ref);
        if (HostAnim* anim = hostAnimFromTable(animTable, machine)) {
            const int nframes = (int)anim->frames.size();
            if (nframes > 0) {
                int cur = anim->cur % nframes;
                if (cur < 0) cur += nframes;
                handle = anim->frames[(size_t)cur];
            }
        } else {
            gmVariable path = animTable->Get(machine, "path");
            if (path.m_type == GM_STRING) {
                const char* text = ((gmStringObject*)GM_MOBJECT(machine, path.m_value.m_ref))->GetString();
                handle = textureId(text ? text : "");
            }
        }
    }
    if (shape) {
        emitTexturedShape(machine, list, shape, handle, true);
    } else if (handle > 0) {
        emitTexTri(list, handle, 0, 0, 0, 1, 1, 0, 1, 1, 1, 1, 1, 0);
        emitTexTri(list, handle, 0, 0, 0, 1, 1, 1, 1, 0, 0, 1, 0, 0);
    } else emitQuad(list, 0.0f, 0.0f, 1.0f, 1.0f);
    return GM_OK;
}

void bindDrawSurface(gmMachine* machine, gmTableObject* table) {
    listOf(table);
    bindMethod(machine, table, "reset", gm_dlReset);
    bindMethod(machine, table, "setFontRenderAttributes", gm_dlNop);
    bindMethod(machine, table, "resetFontRenderAttributes", gm_dlNop);
    bindMethod(machine, table, "pushAttributes", gm_dlPushAttr);
    bindMethod(machine, table, "popAttributes", gm_dlPopAttr);
    bindMethod(machine, table, "setColourMask", gm_dlSetColourMask);
    bindMethod(machine, table, "setColorMask", gm_dlSetColourMask);
    bindMethod(machine, table, "setOrderTransparent", gm_dlSetOrderTransparent);
    bindMethod(machine, table, "setDistanceTextureRenderAttributes", gm_dlSetDistance);
    bindMethod(machine, table, "setAttrDepthTest", gm_dlNop);
    bindMethod(machine, table, "setAttrDepthWrite", gm_dlNop);
    bindMethod(machine, table, "setAttrStencil", gm_dlNop);
    bindMethod(machine, table, "setAttrAlphaBlend", gm_dlNop);
    bindMethod(machine, table, "setAttrBlend", gm_dlNop);
    bindMethod(machine, table, "pushMatrix", gm_dlPushMatrix);
    bindMethod(machine, table, "popMatrix", gm_dlPopMatrix);
    bindMethod(machine, table, "multMatrix", gm_dlMultMatrix);
    bindMethod(machine, table, "translate", gm_dlTranslate);
    bindMethod(machine, table, "scale", gm_dlScale);
    bindMethod(machine, table, "rotate", gm_dlRotate);
    bindMethod(machine, table, "rotateZ", gm_dlRotate);
    bindMethod(machine, table, "drawStaticSurface", gm_dlDrawStatic);
    bindMethod(machine, table, "callDrawList", gm_dlCallDrawList);
    bindMethod(machine, table, "setColour", gm_dlSetColour);
    bindMethod(machine, table, "setColor", gm_dlSetColour);
    bindMethod(machine, table, "clear", gm_dlClear);
    bindMethod(machine, table, "clearDepthBuffer", gm_dlNop);
    bindMethod(machine, table, "clearStencilBuffer", gm_dlNop);
    bindMethod(machine, table, "setLineWidth", gm_dlLineWidth);
    bindMethod(machine, table, "beginShape", gm_dlBeginShape);
    bindMethod(machine, table, "plotVertex", gm_dlPlot);
    bindMethod(machine, table, "endShape", gm_dlEndShape);
    bindMethod(machine, table, "drawShape", gm_dlDrawShape);
    bindMethod(machine, table, "drawShapeWithTexture", gm_dlDrawShapeWithTexture);
    bindMethod(machine, table, "draw", gm_dlDrawShape);
    bindMethod(machine, table, "drawTexture", gm_dlDrawTexture);
    bindMethod(machine, table, "drawAnimation", gm_dlDrawAnimation);
    bindMethod(machine, table, "drawTextureByHandle", gm_dlDrawTexture);
    bindMethod(machine, table, "setTextureSubImg", gm_dlSetTextureSubImg);
    bindMethod(machine, table, "setTextureByHandle", gm_dlSetTexture);
    bindMethod(machine, table, "clearTexture", gm_dlClearTexture);
    bindMethod(machine, table, "setupWorldView", gm_dlWorldView);
    bindMethod(machine, table, "setupOrthoView", gm_dlWorldView);
    bindMethod(machine, table, "setupAspectRatioOrthoView", gm_dlAspectView);
    bindMethod(machine, table, "setCameraPos", gm_setCamera);
    bindMethod(machine, table, "getCameraPosX", gm_camX);
    bindMethod(machine, table, "getCameraPosY", gm_camY);
    bindMethod(machine, table, "getCameraPosZ", gm_camZ);
    bindMethod(machine, table, "getScreenWidth", gm_videoPixelsW);
    bindMethod(machine, table, "getScreenHeight", gm_videoPixelsH);
    bindMethod(machine, table, "getAspectRatio", gm_videoAspect);
    bindMethod(machine, table, "loadAnimation", gm_loadAnimation);
    bindMethod(machine, table, "setNormalFont", gm_setNormalFont);
    bindMethod(machine, table, "setHeavyFont", gm_setNormalFont);
    bindMethod(machine, table, "setFont", gm_setNormalFont);
    bindMethod(machine, table, "print", gm_dlPrint);
    bindMethod(machine, table, "printUntranslated", gm_dlPrint);
    bindMethod(machine, table, "setOrderLast", gm_dlSetOrderLast);
    bindMethod(machine, table, "setIsShouldDrawEntities", gm_dlNop);
    bindMethod(machine, table, "unloadTextureByHandle", gm_dlNop);
    bindMethod(machine, table, "unloadTexture", gm_dlNop);
}

gmVariable makeDrawList(gmMachine* machine, bool staticCapture) {
    ensureVideoDrawList(machine);
    const int idx = (int)g_drawLists.size();
    g_drawLists.push_back(DlState{});
    g_drawLists.back().staticCapture = staticCapture;
    gmTableObject* list = machine->AllocTableObject();
    list->Set(machine, "_hostListIdx", gmVariable(idx));
    list->Set(machine, "r", gmVariable(1.0f));
    list->Set(machine, "g", gmVariable(1.0f));
    list->Set(machine, "b", gmVariable(1.0f));
    list->Set(machine, "a", gmVariable(1.0f));
    bindDrawSurface(machine, list);
    return gmVariable(list);
}

int GM_CDECL gm_createDrawList(gmThread* a_thread) {
    const gmVariable list = makeDrawList(a_thread->GetMachine(), false);
    listOf((gmTableObject*)GM_MOBJECT(a_thread->GetMachine(), list.m_value.m_ref)).retained = true;
    a_thread->Push(list);
    return GM_OK;
}

int GM_CDECL gm_setupDrawList(gmThread* a_thread) {
    a_thread->Push(makeDrawList(a_thread->GetMachine(), false));
    return GM_OK;
}

int GM_CDECL gm_setupStaticDrawList(gmThread* a_thread) {
    a_thread->Push(makeDrawList(a_thread->GetMachine(), true));
    return GM_OK;
}

int GM_CDECL gm_isInited(gmThread* a_thread) {
    gmTableObject* self = thisTable(a_thread);
    int ready = 0;
    if (self) {
        const gmVariable flag = self->Get(a_thread->GetMachine(), "_hostInited");
        if (flag.m_type == GM_INT) ready = flag.m_value.m_int;
        else if (flag.m_type == GM_FLOAT) ready = flag.m_value.m_float != 0.0f;
    }
    a_thread->PushInt(ready);
    return GM_OK;
}

int GM_CDECL gm_screenWidth(gmThread* a_thread) {
    a_thread->PushFloat(39.0365f);
    return GM_OK;
}

int GM_CDECL gm_screenHeight(gmThread* a_thread) {
    a_thread->PushFloat(39.0365f * 9.0f / 16.0f);
    return GM_OK;
}

int GM_CDECL gm_numCellsX(gmThread* a_thread) {
    a_thread->PushFloat(16.0f);
    return GM_OK;
}

int GM_CDECL gm_numCellsY(gmThread* a_thread) {
    a_thread->PushFloat(9.0f);
    return GM_OK;
}

int screenField(gmTableObject* self, gmMachine* machine, const char* key) {
    if (!self) return 0;
    const gmVariable value = self->Get(machine, key);
    if (value.m_type == GM_INT) return value.m_value.m_int;
    if (value.m_type == GM_FLOAT) return (int)value.m_value.m_float;
    return 0;
}

void storeScreenField(gmThread* a_thread, const char* key) {
    gmTableObject* self = thisTable(a_thread);
    if (!self) return;
    int value = 0;
    if (a_thread->GetNumParams() > 0) {
        const gmVariable& param = a_thread->Param(0);
        if (param.m_type == GM_INT) value = param.m_value.m_int;
        else if (param.m_type == GM_FLOAT) value = (int)param.m_value.m_float;
    }
    self->Set(a_thread->GetMachine(), key, gmVariable(value));
}

int GM_CDECL gm_getCurrentScreenX(gmThread* a_thread) {
    a_thread->PushInt(screenField(thisTable(a_thread), a_thread->GetMachine(), "currentScreenX"));
    return GM_OK;
}

int GM_CDECL gm_getCurrentScreenY(gmThread* a_thread) {
    a_thread->PushInt(screenField(thisTable(a_thread), a_thread->GetMachine(), "currentScreenY"));
    return GM_OK;
}

int GM_CDECL gm_setCurrentScreenX(gmThread* a_thread) {
    storeScreenField(a_thread, "currentScreenX");
    return GM_OK;
}

int GM_CDECL gm_setCurrentScreenY(gmThread* a_thread) {
    storeScreenField(a_thread, "currentScreenY");
    return GM_OK;
}

int GM_CDECL gm_getDescriptionBits(gmThread* a_thread) {
    gmTableObject* self = thisTable(a_thread);
    a_thread->PushInt(self ? (int)fieldFloat(self, a_thread->GetMachine(), "descriptionBits", 0.0f) : 0);
    return GM_OK;
}

int GM_CDECL gm_setDescriptionBits(gmThread* a_thread) {
    gmTableObject* self = thisTable(a_thread);
    if (self) self->Set(a_thread->GetMachine(), "descriptionBits", gmVariable((int)a_thread->ParamFloatOrInt(0, 0.0f)));
    return GM_OK;
}

void entityScreenFromConfigure(gmTableObject* self, gmMachine* machine, int& cx, int& cy) {
    cx = cy = 0;
    if (!self) return;
    gmVariable cd = self->Get(machine, "configureData");
    if (cd.m_type != GM_TABLE) return;
    auto* cdt = (gmTableObject*)GM_MOBJECT(machine, cd.m_value.m_ref);
    const float px = fieldFloat(cdt, machine, "posX", 0.0f);
    const float py = fieldFloat(cdt, machine, "posY", 0.0f);
    cx = (int)std::floor(px / 39.0365f);
    cy = (int)std::floor(py / (39.0365f * 9.0f / 16.0f));
}

bool entityOccupiesScreen(gmMachine* machine, gmTableObject* entity, int sx, int sy) {
    if (!entity) return false;
    const gmVariable config = entity->Get(machine, "configureData");
    if (config.m_type == GM_TABLE) {
        auto* cd = (gmTableObject*)GM_MOBJECT(machine, config.m_value.m_ref);
        float minX, maxX, minY, maxY;
        if (tableNumber(cd, machine, "minScreenX", minX) && tableNumber(cd, machine, "maxScreenX", maxX) &&
            tableNumber(cd, machine, "minScreenY", minY) && tableNumber(cd, machine, "maxScreenY", maxY))
            return sx >= minX && sx <= maxX && sy >= minY && sy <= maxY;
    }
    for (const char* key : {"mainpb", "pbnote"}) {
        const gmVariable body = entity->Get(machine, key);
        if (body.m_type != GM_TABLE) continue;
        auto* pb = (gmTableObject*)GM_MOBJECT(machine, body.m_value.m_ref);
        return (int)std::floor(fieldFloat(pb, machine, "x", 0) / 39.0365f) == sx &&
               (int)std::floor(fieldFloat(pb, machine, "y", 0) / (39.0365f * 9.0f / 16.0f)) == sy;
    }
    int x, y;
    entityScreenFromConfigure(entity, machine, x, y);
    return x == sx && y == sy;
}

int entityExtentField(gmTableObject* self, gmMachine* machine, const char* key) {
    if (!self || !key) return 0;
    gmVariable stored = self->Get(machine, key);
    if (stored.m_type == GM_INT) return stored.m_value.m_int;
    if (stored.m_type == GM_FLOAT) return (int)stored.m_value.m_float;
    int cx = 0, cy = 0;
    entityScreenFromConfigure(self, machine, cx, cy);
    if (!std::strcmp(key, "minCX") || !std::strcmp(key, "maxCX")) {
        self->Set(machine, "minCX", gmVariable(cx));
        self->Set(machine, "maxCX", gmVariable(cx));
        return cx;
    }
    if (!std::strcmp(key, "minCY") || !std::strcmp(key, "maxCY")) {
        self->Set(machine, "minCY", gmVariable(cy));
        self->Set(machine, "maxCY", gmVariable(cy));
        return cy;
    }
    return 0;
}

int GM_CDECL gm_extent(gmThread* a_thread) {
    gmTableObject* self = thisTable(a_thread);
    gmMachine* machine = a_thread->GetMachine();
    const gmVariable* fnVar = a_thread->GetFunction();
    auto* fn = (gmFunctionObject*)GM_MOBJECT(machine, fnVar->m_value.m_ref);
    const char* key = fn && fn->m_cUserData ? (const char*)fn->m_cUserData : "minCX";
    a_thread->PushInt(entityExtentField(self, machine, key));
    return GM_OK;
}

gmTableObject* behaviorForEntityShell(gmMachine* machine, gmTableObject* shell) {
    if (!shell) return nullptr;
    for (const char* key : {"_hostBehavior", "__behavior"}) {
        const gmVariable linked = shell->Get(machine, key);
        if (linked.m_type == GM_TABLE) return (gmTableObject*)GM_MOBJECT(machine, linked.m_value.m_ref);
    }
    return shell;
}

int entityCurrentScreen(gmThread* a_thread, bool horizontal) {
    gmMachine* machine = a_thread->GetMachine();
    gmTableObject* entity = behaviorForEntityShell(machine, thisTable(a_thread));
    if (!entity) return 0;
    for (const char* key : {"pbnote", "mainpb"}) {
        const gmVariable value = entity->Get(machine, key);
        if (value.m_type != GM_TABLE) continue;
        auto* body = (gmTableObject*)GM_MOBJECT(machine, value.m_value.m_ref);
        const float position = fieldFloat(body, machine, horizontal ? "x" : "y", 0);
        return (int)std::floor(position / (horizontal ? 39.0365f : 39.0365f * 9.0f / 16.0f));
    }
    int x = 0, y = 0;
    entityScreenFromConfigure(entity, machine, x, y);
    return horizontal ? x : y;
}

int GM_CDECL gm_entityCurrentScreenX(gmThread* a_thread) {
    a_thread->PushInt(entityCurrentScreen(a_thread, true));
    return GM_OK;
}

int GM_CDECL gm_entityCurrentScreenY(gmThread* a_thread) {
    a_thread->PushInt(entityCurrentScreen(a_thread, false));
    return GM_OK;
}

int GM_CDECL gm_entityVectorToNormalized(gmThread* a_thread) {
    gmMachine* machine = a_thread->GetMachine();
    float x[2]{}, y[2]{};
    gmTableObject* entities[] = {thisTable(a_thread), a_thread->ParamTable(0)};
    for (int i = 0; i < 2; ++i) {
        auto* entity = behaviorForEntityShell(machine, entities[i]);
        if (!entity) continue;
        gmVariable body = entity->Get(machine, "mainpb");
        if (body.m_type != GM_TABLE) {
            const gmVariable physics = entity->Get(machine, "PhysicsData");
            if (physics.m_type == GM_TABLE)
                body = ((gmTableObject*)GM_MOBJECT(machine, physics.m_value.m_ref))->Get(machine, "body");
        }
        if (body.m_type == GM_TABLE) {
            auto* table = (gmTableObject*)GM_MOBJECT(machine, body.m_value.m_ref);
            x[i] = fieldFloat(table, machine, "x", 0);
            y[i] = fieldFloat(table, machine, "y", 0);
        }
    }
    const float dx = x[1] - x[0], dy = y[1] - y[0];
    const float length = std::hypot(dx, dy);
    a_thread->Push(makeVec(machine, length > 1.0e-6f ? dx / length : 0,
                          length > 1.0e-6f ? dy / length : 0));
    return GM_OK;
}

int GM_CDECL gm_entityCallBehavior(gmThread* a_thread) {
    gmTableObject* shell = thisTable(a_thread);
    gmMachine* machine = a_thread->GetMachine();
    const gmVariable* fnVar = a_thread->GetFunction();
    auto* hostFn = (gmFunctionObject*)GM_MOBJECT(machine, fnVar->m_value.m_ref);
    const char* method = hostFn && hostFn->m_cUserData ? (const char*)hostFn->m_cUserData : "";
    if (!method[0]) return GM_OK;
    gmTableObject* behavior = behaviorForEntityShell(machine, shell);
    if (!behavior || behavior == shell) return GM_OK;
    if (behavior->Get(machine, method).m_type != GM_FUNCTION) return GM_OK;
    const int n = a_thread->GetNumParams();
    gmVariable result;
    result.Nullify();
    gmThread::State state = gmThread::KILLED;
    if (n <= 0) state = callMethod(*machine, gmVariable(behavior), method, nullptr, 0, &result);
    else {
        std::vector<gmVariable> args((size_t)n);
        for (int i = 0; i < n; ++i) args[(size_t)i] = a_thread->Param(i);
        state = callMethod(*machine, gmVariable(behavior), method, args.data(), n, &result);
    }
    if (state == gmThread::KILLED && result.m_type) a_thread->Push(result);
    return GM_OK;
}

void bindShellBehaviorForwarder(gmMachine* machine, gmTableObject* shell, const char* method) {
    if (shell->Get(machine, method).m_type == GM_FUNCTION) return;
    gmFunctionObject* fn = machine->AllocFunctionObject(gm_entityCallBehavior);
    fn->m_cUserData = (void*)method;
    shell->Set(machine, method, gmVariable(fn));
}

void bindEntityShellBehaviorForwarders(gmMachine* machine, gmTableObject* shell) {
    static const char* kForwarded[] = {
        "configure", "reset", "constructor", "update", "draw", "destructor", "postUpdate",
        "die", "getMainBody", "isInvincible", "isWizard", "isDead", "isPlayer", "isKillable",
    };
    for (const char* method : kForwarded) bindShellBehaviorForwarder(machine, shell, method);
}

int GM_CDECL gm_entityExtentShell(gmThread* a_thread) {
    gmTableObject* shell = thisTable(a_thread);
    gmMachine* machine = a_thread->GetMachine();
    const gmVariable* fnVar = a_thread->GetFunction();
    auto* fn = (gmFunctionObject*)GM_MOBJECT(machine, fnVar->m_value.m_ref);
    const char* key = fn && fn->m_cUserData ? (const char*)fn->m_cUserData : "minCX";
    gmTableObject* self = behaviorForEntityShell(machine, shell);
    a_thread->PushInt(entityExtentField(self, machine, key));
    return GM_OK;
}

std::string entityInstanceTypeName(gmTableObject* self, gmMachine* machine) {
    if (!self) return "entity";
    gmVariable cd = self->Get(machine, "configureData");
    if (cd.m_type == GM_TABLE) {
        auto* cdt = (gmTableObject*)GM_MOBJECT(machine, cd.m_value.m_ref);
        gmVariable et = cdt->Get(machine, "entType");
        if (et.m_type == GM_STRING) {
            const char* text = ((gmStringObject*)GM_MOBJECT(machine, et.m_value.m_ref))->GetString();
            if (text && text[0]) return text;
        }
    }
    gmVariable proc = self->Get(machine, "_hostProc");
    if (proc.m_type == GM_STRING) {
        const char* text = ((gmStringObject*)GM_MOBJECT(machine, proc.m_value.m_ref))->GetString();
        if (text && text[0]) return text;
    }
    proc = self->Get(machine, "_hostEntType");
    if (proc.m_type == GM_STRING) {
        const char* text = ((gmStringObject*)GM_MOBJECT(machine, proc.m_value.m_ref))->GetString();
        if (text && text[0]) return text;
    }
    proc = self->Get(machine, "name");
    if (proc.m_type == GM_STRING) {
        const char* text = ((gmStringObject*)GM_MOBJECT(machine, proc.m_value.m_ref))->GetString();
        if (text && text[0]) return text;
    }
    return "entity";
}

int GM_CDECL gm_entityInstanceGetTypeName(gmThread* a_thread) {
    gmTableObject* self = thisTable(a_thread);
    const std::string name = entityInstanceTypeName(self, a_thread->GetMachine());
    a_thread->PushNewString(name.c_str());
    return GM_OK;
}

int GM_CDECL gm_entityShellGetTypeName(gmThread* a_thread) {
    gmTableObject* shell = thisTable(a_thread);
    gmTableObject* self = behaviorForEntityShell(a_thread->GetMachine(), shell);
    const std::string name = entityInstanceTypeName(self, a_thread->GetMachine());
    a_thread->PushNewString(name.c_str());
    return GM_OK;
}

int GM_CDECL gm_entityInstanceGetType(gmThread* a_thread) {
    gmTableObject* shell = thisTable(a_thread);
    gmMachine* machine = a_thread->GetMachine();
    gmTableObject* self = behaviorForEntityShell(machine, shell);
    if (!self) self = shell;
    const std::string name = entityInstanceTypeName(self, machine);
    auto found = g_entityTypes.find(name);
    if (found == g_entityTypes.end()) {
        const int id = (int)g_entityTypeNames.size() + 1;
        g_entityTypes[name] = id;
        g_entityTypeNames.push_back(name);
        a_thread->PushInt(id);
        return GM_OK;
    }
    a_thread->PushInt(found->second);
    return GM_OK;
}

int GM_CDECL gm_audibility(gmThread* a_thread) {
    gmMachine* machine = a_thread->GetMachine();
    gmTableObject* self = behaviorForEntityShell(machine, thisTable(a_thread));
    if (!self) self = thisTable(a_thread);
    float x = 0.0f, y = 0.0f;
    bool have = false;
    const char* bodies[] = {"pbnote", "mainpb"};
    for (const char* key : bodies) {
        gmVariable pb = self ? self->Get(machine, key) : gmVariable(GM_NULL, 0);
        if (pb.m_type != GM_TABLE) continue;
        auto* body = (gmTableObject*)GM_MOBJECT(machine, pb.m_value.m_ref);
        x = fieldFloat(body, machine, "x", 0.0f);
        y = fieldFloat(body, machine, "y", 0.0f);
        have = true;
        break;
    }
    if (!have) {
        gmVariable cd = self ? self->Get(machine, "configureData") : gmVariable(GM_NULL, 0);
        if (cd.m_type == GM_TABLE) {
            auto* cdt = (gmTableObject*)GM_MOBJECT(machine, cd.m_value.m_ref);
            x = fieldFloat(cdt, machine, "posX", 0.0f);
            y = fieldFloat(cdt, machine, "posY", 0.0f);
            have = true;
        }
    }
    const float screenW = 39.0365f;
    const float screenH = screenW * 9.0f / 16.0f;
    const int sx = (int)std::floor(x / screenW);
    const int sy = (int)std::floor(y / screenH);
    int csx = 0, csy = 0;
    const gmVariable mainVar = levelMain(machine);
    if (mainVar.m_type == GM_TABLE) {
        auto* main = (gmTableObject*)GM_MOBJECT(machine, mainVar.m_value.m_ref);
        csx = screenField(main, machine, "currentScreenX");
        csy = screenField(main, machine, "currentScreenY");
    }
    const int diff = self && entityOccupiesScreen(machine, self, csx, csy) ? 0 :
        std::abs(sx - csx) + std::abs(sy - csy);
    if (self && have && diff == 0)
        self->Set(machine, "getAudibilityPerc_neverOnScreen", gmVariable(0));
    if (self && fieldFloat(self, machine, "getAudibilityPerc_neverOnScreen", 1) != 0) {
        a_thread->PushFloat(0.0f);
        return GM_OK;
    }
    int maxScreens = 0;
    if (self) {
        const gmVariable off = self->Get(machine, "numOffScreensAudible");
        if (off.m_type == GM_INT) maxScreens = off.m_value.m_int;
        else if (off.m_type == GM_FLOAT) maxScreens = (int)off.m_value.m_float;
    }
    float perc = 0.0f;
    if (!have) perc = 0.0f;
    else if (diff == 0) perc = 1.0f;
    else if (maxScreens > 0 && diff <= maxScreens) perc = 1.0f - (float)diff / (float)(maxScreens + 1);
    a_thread->PushFloat(perc);
    return GM_OK;
}

int GM_CDECL gm_audibilityNeverOnScreen(gmThread* a_thread) {
    gmMachine* machine = a_thread->GetMachine();
    gmTableObject* self = behaviorForEntityShell(machine, thisTable(a_thread));
    if (a_thread->GetNumParams() > 0) {
        if (self) self->Set(machine, "getAudibilityPerc_neverOnScreen",
                           gmVariable(a_thread->ParamFloatOrInt(0, 0) != 0 ? 1 : 0));
    } else {
        a_thread->PushInt(fieldFloat(self, machine, "getAudibilityPerc_neverOnScreen", 1) != 0 ? 1 : 0);
    }
    return GM_OK;
}

int GM_CDECL gm_noteIsGetting(gmThread* a_thread) {
    gmMachine* machine = a_thread->GetMachine();
    gmTableObject* self = behaviorForEntityShell(machine, thisTable(a_thread));
    a_thread->PushInt(fieldFloat(self, machine, "getting", 0) != 0 ? 1 : 0);
    return GM_OK;
}

int GM_CDECL gm_numOffScreensAudible(gmThread* a_thread) {
    gmMachine* machine = a_thread->GetMachine();
    gmTableObject* self = behaviorForEntityShell(machine, thisTable(a_thread));
    int n = 0;
    if (self) {
        gmVariable v = self->Get(machine, "numOffScreensAudible");
        if (v.m_type == GM_INT) n = v.m_value.m_int;
        else if (v.m_type == GM_FLOAT) n = (int)v.m_value.m_float;
    }
    a_thread->PushInt(n);
    return GM_OK;
}

int GM_CDECL gm_setNumOffScreensAudible(gmThread* a_thread) {
    gmMachine* machine = a_thread->GetMachine();
    gmTableObject* shell = thisTable(a_thread);
    gmTableObject* behavior = behaviorForEntityShell(machine, shell);
    const gmVariable range(std::max(0, (int)a_thread->ParamFloatOrInt(0, 0)));
    if (shell) shell->Set(machine, "numOffScreensAudible", range);
    if (behavior) {
        behavior->Set(machine, "numOffScreensAudible", range);
        behavior->Set(machine, "_hostMusicRegistrationDirty", gmVariable(1));
    }
    return GM_OK;
}

void storeScreenExtents(gmMachine* machine, gmTableObject* table, int minx, int maxx, int miny, int maxy) {
    if (!table) return;
    table->Set(machine, "minCX", gmVariable(minx));
    table->Set(machine, "maxCX", gmVariable(maxx));
    table->Set(machine, "minCY", gmVariable(miny));
    table->Set(machine, "maxCY", gmVariable(maxy));
}

int screenOfX(float x) { return (int)std::floor(x / 39.0365f); }

int screenOfY(float y) { return (int)std::floor(y / (39.0365f * 9.0f / 16.0f)); }

void applyScreenExtents(gmThread* a_thread, int minx, int maxx, int miny, int maxy) {
    gmTableObject* self = thisTable(a_thread);
    if (!self) return;
    gmMachine* machine = a_thread->GetMachine();
    if (minx > maxx) std::swap(minx, maxx);
    if (miny > maxy) std::swap(miny, maxy);
    storeScreenExtents(machine, self, minx, maxx, miny, maxy);
    gmTableObject* behavior = behaviorForEntityShell(machine, self);
    if (behavior && behavior != self) storeScreenExtents(machine, behavior, minx, maxx, miny, maxy);
}

int GM_CDECL gm_recordScreenExtents(gmThread* a_thread) {
    // World AABB: minx, miny, maxx, maxy. Screen indices are a different call.
    if (a_thread->GetNumParams() >= 4) {
        const float minx = a_thread->ParamFloatOrInt(0, 0.0f);
        const float miny = a_thread->ParamFloatOrInt(1, 0.0f);
        const float maxx = a_thread->ParamFloatOrInt(2, 0.0f);
        const float maxy = a_thread->ParamFloatOrInt(3, 0.0f);
        applyScreenExtents(a_thread, screenOfX(minx), screenOfX(maxx), screenOfY(miny), screenOfY(maxy));
        return GM_OK;
    }
    gmTableObject* self = thisTable(a_thread);
    gmMachine* machine = a_thread->GetMachine();
    gmTableObject* behavior = behaviorForEntityShell(machine, self);
    int cx = 0, cy = 0;
    entityScreenFromConfigure(behavior ? behavior : self, machine, cx, cy);
    applyScreenExtents(a_thread, cx, cx, cy, cy);
    return GM_OK;
}

int GM_CDECL gm_initScreenExtents(gmThread* a_thread) {
    // Saved level extents are already screen indices: minX, maxX, minY, maxY.
    if (a_thread->GetNumParams() >= 4) {
        applyScreenExtents(a_thread, (int)a_thread->ParamFloatOrInt(0, 0.0f), (int)a_thread->ParamFloatOrInt(1, 0.0f),
                           (int)a_thread->ParamFloatOrInt(2, 0.0f), (int)a_thread->ParamFloatOrInt(3, 0.0f));
        return GM_OK;
    }
    return gm_recordScreenExtents(a_thread);
}

int GM_CDECL gm_getScreenX(gmThread* a_thread) {
    const float x = a_thread->ParamFloatOrInt(0, 0.0f);
    a_thread->PushInt((int)std::floor(x / 39.0365f));
    return GM_OK;
}

int GM_CDECL gm_getScreenY(gmThread* a_thread) {
    const float y = a_thread->ParamFloatOrInt(0, 0.0f);
    a_thread->PushInt((int)std::floor(y / (39.0365f * 9.0f / 16.0f)));
    return GM_OK;
}

int GM_CDECL gm_getObjectID(gmThread* a_thread) {
    gmMachine* machine = a_thread->GetMachine();
    gmTableObject* self = thisTable(a_thread);
    if (!self) {
        a_thread->PushInt(0);
        return GM_OK;
    }
    gmVariable entity = self->Get(machine, "Entity");
    if (entity.m_type == GM_TABLE) self = (gmTableObject*)GM_MOBJECT(machine, entity.m_value.m_ref);
    gmVariable id = self->Get(machine, "objectID");
    if (id.m_type != GM_INT) {
        static int nextId = 1;
        id = gmVariable(nextId++);
        self->Set(machine, "objectID", id);
    }
    a_thread->Push(id);
    return GM_OK;
}

gmTableObject* findEntity(gmMachine* machine, int id, bool uid) {
    if (id < 0 || (!uid && id == 0)) return nullptr;
    auto* all = entityAllTable(machine);
    for (int i = 0; all && i < all->Count(); ++i) {
        const gmVariable value = all->Get(i);
        if (value.m_type != GM_TABLE) continue;
        auto* entity = behaviorForEntityShell(machine, (gmTableObject*)GM_MOBJECT(machine, value.m_value.m_ref));
        if (!entity || entityTaggedForDeletion(entity, machine)) continue;
        const gmVariable source = entity->Get(machine, uid ? "configureData" : "Entity");
        auto* table = source.m_type == GM_TABLE ? (gmTableObject*)GM_MOBJECT(machine, source.m_value.m_ref) : entity;
        if ((int)fieldFloat(table, machine, uid ? "uid" : "objectID", -1) == id) return entity;
    }
    return nullptr;
}

int GM_CDECL gm_entityByID(gmThread* thread) {
    auto* entity = findEntity(thread->GetMachine(), (int)thread->ParamFloatOrInt(0, -1), false);
    if (entity) thread->PushTable(entity);
    else thread->PushNull();
    return GM_OK;
}

int GM_CDECL gm_entityByUID(gmThread* thread) {
    auto* entity = findEntity(thread->GetMachine(), (int)thread->ParamFloatOrInt(0, -1), true);
    if (entity) thread->PushTable(entity);
    else thread->PushNull();
    return GM_OK;
}

int GM_CDECL gm_entityIDValid(gmThread* thread) {
    thread->PushInt(findEntity(thread->GetMachine(), (int)thread->ParamFloatOrInt(0, -1), false) ? 1 : 0);
    return GM_OK;
}

int GM_CDECL gm_getType(gmThread* a_thread) {
    gmMachine* machine = a_thread->GetMachine();
    gmTableObject* self = thisTable(a_thread);
    gmVariable name = self ? self->Get(machine, "name") : gmVariable(GM_NULL, 0);
    if (name.m_type != GM_STRING) name = gmVariable(machine->AllocStringObject("entity"));
    a_thread->Push(name);
    return GM_OK;
}

int GM_CDECL gm_occludeUpdates(gmThread*) { return GM_OK; }

int GM_CDECL gm_osDescription(gmThread* a_thread) {
    a_thread->PushNewString("PS3");
    return GM_OK;
}

int GM_CDECL gm_clearTable(gmThread* a_thread) {
    gmTableObject* table = a_thread->ParamTable(0);
    if (!table) return GM_OK;
    gmMachine* machine = a_thread->GetMachine();
    std::vector<gmVariable> keys;
    gmTableIterator it;
    for (gmTableNode* node = table->GetFirst(it); node; node = table->GetNext(it)) keys.push_back(node->m_key);
    // A default gmVariable is uninitialized. Storing it leaves a garbage
    // reference, and the next screen-change collection segfaults tracing it.
    const gmVariable nullValue(GM_NULL, 0);
    for (const gmVariable& key : keys) table->Set(machine, key, nullValue);
    return GM_OK;
}

int GM_CDECL gm_stubTable(gmThread* a_thread) {
    a_thread->PushTable(a_thread->GetMachine()->AllocTableObject());
    return GM_OK;
}

struct SampleFile {
    int note = 60;
    int vel = 1;
    std::string path;
};

std::unordered_map<std::string, std::vector<SampleFile>> g_sampleDirs;

int midiFromName(const std::string& name) {
    if (name.empty()) return 60;
    int semi = 0;
    size_t i = 0;
    switch (name[0]) {
    case 'C': semi = 0; break;
    case 'D': semi = 2; break;
    case 'E': semi = 4; break;
    case 'F': semi = 5; break;
    case 'G': semi = 7; break;
    case 'A': semi = 9; break;
    case 'B': semi = 11; break;
    default: return 60;
    }
    i = 1;
    if (i < name.size() && (name[i] == 's' || name[i] == '#')) {
        ++semi;
        ++i;
    }
    int oct = 4;
    int sign = 1;
    if (i < name.size() && name[i] == '-') {
        sign = -1;
        ++i;
    }
    if (i < name.size() && std::isdigit(static_cast<unsigned char>(name[i]))) {
        oct = 0;
        while (i < name.size() && std::isdigit(static_cast<unsigned char>(name[i]))) {
            oct = oct * 10 + (name[i] - '0');
            ++i;
        }
        oct *= sign;
    }
    return (oct + 1) * 12 + semi;
}

const std::vector<SampleFile>& samplesIn(const std::string& dir) {
    auto found = g_sampleDirs.find(dir);
    if (found != g_sampleDirs.end()) return found->second;
    std::vector<SampleFile> files;
    if (g_vfs && !dir.empty()) {
        const std::string prefix = dir.back() == '/' ? dir : dir + "/";
        for (const std::string& path : g_vfs->list()) {
            if (path.size() <= prefix.size() || path.compare(0, prefix.size(), prefix) != 0) continue;
            const std::string file = path.substr(prefix.size());
            if (file.find('/') != std::string::npos) continue;
            const auto v = file.find('V');
            const auto dot = file.find('.');
            if (v == std::string::npos || dot == std::string::npos || v == 0) continue;
            SampleFile sample;
            sample.note = midiFromName(file.substr(0, v));
            sample.vel = std::atoi(file.c_str() + v + 1);
            if (sample.vel < 1) sample.vel = 1;
            sample.path = path;
            files.push_back(std::move(sample));
        }
    }
    auto inserted = g_sampleDirs.emplace(dir, std::move(files));
    return inserted.first->second;
}

const Sample& loadSampleFile(const std::string& path) {
    const std::string resolved = resolveAssetPath(path);
    auto found = g_samples.find(resolved);
    if (found == g_samples.end()) {
        Sample decoded;
        if (g_vfs) {
            const auto bytes = g_vfs->read(resolved);
            if (bytes) decoded = g_audio.decode(bytes->data(), bytes->size());
        }
        found = g_samples.emplace(resolved, std::move(decoded)).first;
    }
    return found->second;
}

int playSampleFile(const std::string& path, double note, float volume, float pan, double gateMs = 0) {
    if (path.empty()) return 0;
    const Sample& sample = loadSampleFile(path);
    if (sample.mono.empty()) return 0;
    if (note <= 0.0) note = 60.0;
    return g_audio.play(sample, note, std::max(0.0f, volume), pan, gateMs);
}

int GM_CDECL gm_setSampleDir(gmThread* a_thread) {
    gmTableObject* self = thisTable(a_thread);
    if (self && a_thread->GetNumParams() > 0 && a_thread->Param(0).m_type == GM_STRING)
        self->Set(a_thread->GetMachine(), "dir", a_thread->Param(0));
    return GM_OK;
}

int GM_CDECL gm_getSampleInfo(gmThread* a_thread) {
    gmMachine* machine = a_thread->GetMachine();
    gmTableObject* self = thisTable(a_thread);
    gmTableObject* info = machine->AllocTableObject();
    std::string dir;
    if (self) {
        gmVariable dirVar = self->Get(machine, "dir");
        if (dirVar.m_type == GM_STRING)
            dir = ((gmStringObject*)GM_MOBJECT(machine, dirVar.m_value.m_ref))->GetString();
    }
    const float requested = a_thread->ParamFloatOrInt(0, 60.0f);
    const auto& files = samplesIn(dir);
    const SampleFile* chosen = nullptr;
    for (const auto& sample : files) {
        if (sample.vel != 1) continue;
        if (sample.note <= requested && (!chosen || sample.note > chosen->note)) chosen = &sample;
    }
    if (!chosen) {
        for (const auto& sample : files) {
            if (sample.vel != 1) continue;
            if (!chosen || sample.note < chosen->note) chosen = &sample;
        }
    }
    if (!chosen && !files.empty()) chosen = &files.front();
    if (chosen) {
        const float playback = requested - (float)(chosen->note - 60);
        info->Set(machine, "sound", gmVariable(machine->AllocStringObject(chosen->path.c_str())));
        info->Set(machine, "note", gmVariable(playback));
    } else {
        info->Set(machine, "sound", gmVariable(machine->AllocStringObject(dir.c_str())));
        info->Set(machine, "note", gmVariable(requested > 0.0f ? requested : 60.0f));
    }
    a_thread->PushTable(info);
    return GM_OK;
}

int GM_CDECL gm_instrument(gmThread* a_thread) {
    gmMachine* machine = a_thread->GetMachine();
    gmTableObject* instrument = machine->AllocTableObject();
    if (a_thread->GetNumParams() > 0 && a_thread->Param(0).m_type == GM_STRING)
        instrument->Set(machine, "dir", a_thread->Param(0));
    bindMethod(machine, instrument, "setSampleDir", gm_setSampleDir);
    bindMethod(machine, instrument, "getSampleInfo", gm_getSampleInfo);
    a_thread->PushTable(instrument);
    return GM_OK;
}

int GM_CDECL gm_envAppend(gmThread* a_thread) {
    gmTableObject* self = thisTable(a_thread);
    if (!self) return GM_OK;
    gmMachine* machine = a_thread->GetMachine();
    gmVariable pts = self->Get(machine, "pts");
    gmTableObject* points = pts.m_type == GM_TABLE ? (gmTableObject*)GM_MOBJECT(machine, pts.m_value.m_ref) : machine->AllocTableObject();
    if (pts.m_type != GM_TABLE) self->Set(machine, "pts", gmVariable(points));
    gmTableObject* point = machine->AllocTableObject();
    point->Set(machine, "t", gmVariable(a_thread->ParamFloatOrInt(0, 0.0f)));
    point->Set(machine, "v", gmVariable(a_thread->ParamFloatOrInt(1, 0.0f)));
    points->Set(machine, points->Count(), gmVariable(point));
    return GM_OK;
}

int GM_CDECL gm_envSetTime(gmThread* a_thread) {
    gmTableObject* self = thisTable(a_thread);
    if (self) self->Set(a_thread->GetMachine(), "time", gmVariable(a_thread->ParamFloatOrInt(0, 0.0f)));
    return GM_OK;
}

int GM_CDECL gm_envGetValue(gmThread* a_thread) {
    a_thread->PushFloat(1.0f);
    return GM_OK;
}

int GM_CDECL gm_envDone(gmThread* a_thread) {
    gmTableObject* self = thisTable(a_thread);
    int done = 1;
    if (self) {
        gmMachine* machine = a_thread->GetMachine();
        const float time = fieldFloat(self, machine, "time", 0.0f);
        gmVariable pts = self->Get(machine, "pts");
        if (pts.m_type == GM_TABLE) {
            auto* points = (gmTableObject*)GM_MOBJECT(machine, pts.m_value.m_ref);
            const int count = points->Count();
            if (count > 0) {
                gmVariable last = points->Get(count - 1);
                float end = 0.0f;
                if (last.m_type == GM_TABLE)
                    end = fieldFloat((gmTableObject*)GM_MOBJECT(machine, last.m_value.m_ref), machine, "t", 0.0f);
                done = time >= end ? 1 : 0;
            }
        }
    }
    a_thread->PushInt(done);
    return GM_OK;
}

int GM_CDECL gm_envelope(gmThread* a_thread) {
    gmMachine* machine = a_thread->GetMachine();
    gmTableObject* env = machine->AllocTableObject();
    env->Set(machine, "pts", gmVariable(machine->AllocTableObject()));
    env->Set(machine, "time", gmVariable(0.0f));
    bindMethod(machine, env, "appendPoint", gm_envAppend);
    bindMethod(machine, env, "setTime", gm_envSetTime);
    bindMethod(machine, env, "getValue", gm_envGetValue);
    bindMethod(machine, env, "isDone", gm_envDone);
    a_thread->PushTable(env);
    return GM_OK;
}

bool paramVec(gmThread* a_thread, int index, float& x, float& y) {
    if (index >= a_thread->GetNumParams()) return false;
    const gmVariable& value = a_thread->Param(index);
    if (value.m_type == GM_TABLE) {
        gmMachine* machine = a_thread->GetMachine();
        auto* table = (gmTableObject*)GM_MOBJECT(machine, value.m_value.m_ref);
        x = fieldFloat(table, machine, "x", 0.0f);
        y = fieldFloat(table, machine, "y", 0.0f);
        return true;
    }
    x = a_thread->ParamFloatOrInt(index, 0.0f);
    y = a_thread->ParamFloatOrInt(index + 1, 0.0f);
    return true;
}

float paramAngle(gmThread* a_thread) {
    gmMachine* machine = a_thread->GetMachine();
    if (a_thread->GetNumParams() > 0 && a_thread->Param(0).m_type == GM_TABLE) {
        auto* vector = a_thread->ParamTable(0);
        const float x = fieldFloat(vector, machine, "x", 1.0f);
        const float y = fieldFloat(vector, machine, "y", 0.0f);
        return std::hypot(x, y) > 1e-6f ? std::atan2(y, x) : x;
    }
    if (a_thread->GetNumParams() >= 2) return std::atan2(a_thread->ParamFloatOrInt(1, 0.0f), a_thread->ParamFloatOrInt(0, 1.0f));
    return a_thread->ParamFloatOrInt(0, 0.0f);
}

int GM_CDECL gm_bodySetPos(gmThread* a_thread) {
    gmTableObject* self = thisTable(a_thread);
    if (!self) return GM_OK;
    float x = 0.0f, y = 0.0f;
    paramVec(a_thread, 0, x, y);
    gmMachine* machine = a_thread->GetMachine();
    self->Set(machine, "x", gmVariable(x));
    self->Set(machine, "y", gmVariable(y));
    return GM_OK;
}

int GM_CDECL gm_bodyGetPos(gmThread* a_thread) {
    gmTableObject* self = thisTable(a_thread);
    gmMachine* machine = a_thread->GetMachine();
    const float x = self ? fieldFloat(self, machine, "x", 0.0f) : 0.0f;
    const float y = self ? fieldFloat(self, machine, "y", 0.0f) : 0.0f;
    a_thread->Push(makeVec(machine, x, y));
    return GM_OK;
}

int GM_CDECL gm_bodySetDir(gmThread* a_thread) {
    gmTableObject* self = thisTable(a_thread);
    if (self) self->Set(a_thread->GetMachine(), "ang", gmVariable(paramAngle(a_thread)));
    return GM_OK;
}

int GM_CDECL gm_bodyGetDir(gmThread* a_thread) {
    gmTableObject* self = thisTable(a_thread);
    const float ang = self ? fieldFloat(self, a_thread->GetMachine(), "ang", 0.0f) : 0.0f;
    a_thread->Push(makeVec(a_thread->GetMachine(), std::cos(ang), std::sin(ang)));
    return GM_OK;
}

int GM_CDECL gm_bodyGetRadius(gmThread* a_thread) {
    gmTableObject* self = thisTable(a_thread);
    a_thread->PushFloat(self ? fieldFloat(self, a_thread->GetMachine(), "radius", 0.5f) : 0.5f);
    return GM_OK;
}

int GM_CDECL gm_bodySetCollidable(gmThread* a_thread) {
    gmTableObject* self = thisTable(a_thread);
    if (self) self->Set(a_thread->GetMachine(), "collidable", gmVariable(a_thread->ParamFloatOrInt(0, 1.0f) != 0.0f ? 1 : 0));
    return GM_OK;
}

void playerSurfaceVelocity(gmMachine* machine, gmTableObject* player, float& vx, float& vy);

int GM_CDECL gm_bodyGetVel(gmThread* a_thread) {
    gmTableObject* self = thisTable(a_thread);
    gmMachine* machine = a_thread->GetMachine();
    float sx = 0, sy = 0;
    if (g_drawnPlayer && self) {
        const gmVariable primary = g_drawnPlayer->Get(machine, "mainpb");
        if (primary.m_type == GM_TABLE && GM_MOBJECT(machine, primary.m_value.m_ref) == self)
            playerSurfaceVelocity(machine, g_drawnPlayer, sx, sy);
    }
    a_thread->Push(makeVec(machine, self ? fieldFloat(self, machine, "vx", 0) - sx : 0,
                                 self ? fieldFloat(self, machine, "vy", 0) - sy : 0));
    return GM_OK;
}

void playerSurfaceVelocity(gmMachine* machine, gmTableObject* player, float& vx, float& vy) {
    vx = vy = 0;
    if (!player || fieldFloat(player, machine, "stickyOn", 0) == 0) return;
    for (const auto& contact : g_playerContacts) {
        if (!contact.ground) continue;
        const gmVariable primary = contact.ground->Get(machine, surfaceBodyKey(contact.ground, machine));
        if (primary.m_type != GM_TABLE) continue;
        auto* body = (gmTableObject*)GM_MOBJECT(machine, primary.m_value.m_ref);
        vx = fieldFloat(body, machine, "vx", 0);
        vy = fieldFloat(body, machine, "vy", 0);
        if (vx != 0 || vy != 0) return;
    }
}

int GM_CDECL gm_bodyGetSpeed(gmThread* thread) {
    gmMachine* machine = thread->GetMachine();
    gmTableObject* body = thisTable(thread);
    float sx = 0, sy = 0;
    if (g_drawnPlayer && body) {
        const gmVariable primary = g_drawnPlayer->Get(machine, "mainpb");
        if (primary.m_type == GM_TABLE && GM_MOBJECT(machine, primary.m_value.m_ref) == body)
            playerSurfaceVelocity(machine, g_drawnPlayer, sx, sy);
    }
    thread->PushFloat(body ? std::hypot(fieldFloat(body, machine, "vx", 0) - sx, fieldFloat(body, machine, "vy", 0) - sy) : 0);
    return GM_OK;
}

int GM_CDECL gm_bodySetVel(gmThread* a_thread) {
    gmTableObject* self = thisTable(a_thread);
    if (!self) return GM_OK;
    float x = 0.0f, y = 0.0f;
    paramVec(a_thread, 0, x, y);
    gmMachine* machine = a_thread->GetMachine();
    self->Set(machine, "vx", gmVariable(x));
    self->Set(machine, "vy", gmVariable(y));
    return GM_OK;
}

int GM_CDECL gm_bodySetSpeed(gmThread* a_thread) {
    gmTableObject* self = thisTable(a_thread);
    if (!self) return GM_OK;
    gmMachine* machine = a_thread->GetMachine();
    const float speed = a_thread->ParamFloatOrInt(0, 0.0f);
    const float ang = fieldFloat(self, machine, "ang", 0.0f);
    self->Set(machine, "vx", gmVariable(std::cos(ang) * speed));
    self->Set(machine, "vy", gmVariable(std::sin(ang) * speed));
    return GM_OK;
}

int GM_CDECL gm_bodySetMass(gmThread* thread) {
    auto* body = thisTable(thread);
    if (!body) return GM_OK;
    auto* machine = thread->GetMachine();
    const float mass = std::max(0.0f, thread->ParamFloatOrInt(0, 1));
    body->Set(machine, "mass", gmVariable(mass));
    if (mass == 0) {
        for (const char* key : {"vx", "vy", "rotateVel", "_hostForceX", "_hostForceY", "_hostTorque",
                               "_hostCarrierVX", "_hostCarrierVY"})
            body->Set(machine, key, gmVariable(0.0f));
    }
    return GM_OK;
}

int GM_CDECL gm_bodyGetMass(gmThread* thread) {
    auto* body = thisTable(thread);
    thread->PushFloat(body ? fieldFloat(body, thread->GetMachine(), "mass", 1) : 0);
    return GM_OK;
}

int GM_CDECL gm_bodySetFriction(gmThread* thread) {
    if (auto* body = thisTable(thread))
        body->Set(thread->GetMachine(), "friction", gmVariable(std::max(0.0f, thread->ParamFloatOrInt(0, 0))));
    return GM_OK;
}

float bodyInverseInertia(gmMachine* machine, gmTableObject* body);

int GM_CDECL gm_bodyRotationResponse(gmThread* thread) {
    auto* body = thisTable(thread);
    thread->PushInt(body && bodyInverseInertia(thread->GetMachine(), body) > 0 ? 1 : 0);
    return GM_OK;
}

int GM_CDECL gm_bodySetRotationResponse(gmThread* thread) {
    if (auto* body = thisTable(thread))
        body->Set(thread->GetMachine(), "rotationResponse", gmVariable(thread->ParamFloatOrInt(0, 0) != 0 ? 1 : 0));
    return GM_OK;
}

int GM_CDECL gm_bodyGetRotateVel(gmThread* thread) {
    auto* body = thisTable(thread);
    thread->PushFloat(body ? fieldFloat(body, thread->GetMachine(), "rotateVel", 0) : 0);
    return GM_OK;
}

int GM_CDECL gm_bodySetRotateVel(gmThread* thread) {
    if (auto* body = thisTable(thread))
        body->Set(thread->GetMachine(), "rotateVel", gmVariable(thread->ParamFloatOrInt(0, 0)));
    return GM_OK;
}

int GM_CDECL gm_bodySetMaxRotateSpeed(gmThread* thread) {
    if (auto* body = thisTable(thread))
        body->Set(thread->GetMachine(), "maxRotateSpeed", gmVariable(std::max(0.0f, thread->ParamFloatOrInt(0, 0))));
    return GM_OK;
}

int GM_CDECL gm_bodyApplyForce(gmThread* thread) {
    auto* body = thisTable(thread);
    if (!body) return GM_OK;
    float x = 0, y = 0;
    paramVec(thread, 0, x, y);
    auto* machine = thread->GetMachine();
    if (fieldFloat(body, machine, "mass", 1) <= 0) return GM_OK;
    body->Set(machine, "_hostForceX", gmVariable(fieldFloat(body, machine, "_hostForceX", 0) + x));
    body->Set(machine, "_hostForceY", gmVariable(fieldFloat(body, machine, "_hostForceY", 0) + y));
    float px = 0, py = 0;
    if (thread->GetNumParams() > 1 && thread->ParamType(1) == GM_TABLE) {
        paramVec(thread, 1, px, py);
        const float torque = (px - fieldFloat(body, machine, "x", 0)) * y -
                             (py - fieldFloat(body, machine, "y", 0)) * x;
        body->Set(machine, "_hostTorque", gmVariable(fieldFloat(body, machine, "_hostTorque", 0) + torque));
    }
    machine->GetGlobals()->Set(machine, "__ss_hasForces", gmVariable(1));
    return GM_OK;
}

int GM_CDECL gm_bodyRaycast(gmThread* thread);
int GM_CDECL gm_physicsRaycast(gmThread* thread);
void setShapeSensor(gmMachine* machine, gmTableObject* shape, int flag);

gmTableObject* bodyShape(gmThread* thread, int index) {
    auto* body = thisTable(thread);
    auto* machine = thread->GetMachine();
    const gmVariable shapes = body ? body->Get(machine, "_hostShapes") : gmVariable(GM_NULL, 0);
    if (shapes.m_type != GM_TABLE) return nullptr;
    const gmVariable shape = ((gmTableObject*)GM_MOBJECT(machine, shapes.m_value.m_ref))->Get(index);
    return shape.m_type == GM_TABLE ? (gmTableObject*)GM_MOBJECT(machine, shape.m_value.m_ref) : nullptr;
}

int GM_CDECL gm_bodySetShapeSensor(gmThread* thread) {
    if (auto* shape = bodyShape(thread, (int)thread->ParamFloatOrInt(0, -1)))
        setShapeSensor(thread->GetMachine(), shape, thread->ParamFloatOrInt(1, 0) != 0 ? 1 : 0);
    return GM_OK;
}

int GM_CDECL gm_bodySetSensor(gmThread* thread) {
    const int flag = thread->ParamFloatOrInt(0, 0) != 0 ? 1 : 0;
    for (int i = 0; ; ++i) {
        auto* shape = bodyShape(thread, i);
        if (!shape) break;
        setShapeSensor(thread->GetMachine(), shape, flag);
    }
    if (auto* body = thisTable(thread)) body->Set(thread->GetMachine(), "sensor", gmVariable(flag));
    return GM_OK;
}

float bodyShapeDimension(gmThread* thread, bool height) {
    auto* shape = bodyShape(thread, (int)thread->ParamFloatOrInt(0, -1));
    if (!shape) return 0;
    auto* machine = thread->GetMachine();
    const float radius = fieldFloat(shape, machine, "r", 0);
    if (radius > 0) return radius * 2;
    const gmVariable poly = shape->Get(machine, "poly");
    if (poly.m_type == GM_TABLE) {
        auto* points = (gmTableObject*)GM_MOBJECT(machine, poly.m_value.m_ref);
        float low = 1.0e9f, high = -1.0e9f;
        for (int i = 0; i < points->Count(); ++i) {
            const gmVariable point = points->Get(i);
            if (point.m_type != GM_TABLE) continue;
            const float value = fieldFloat((gmTableObject*)GM_MOBJECT(machine, point.m_value.m_ref), machine, height ? "y" : "x", 0);
            low = std::min(low, value);
            high = std::max(high, value);
        }
        return std::max(0.0f, high - low);
    }
    return fieldFloat(shape, machine, height ? "h" : "w", 0);
}

int GM_CDECL gm_bodyShapeHeight(gmThread* thread) {
    thread->PushFloat(bodyShapeDimension(thread, true));
    return GM_OK;
}

int GM_CDECL gm_bodyShapeWidth(gmThread* thread) {
    thread->PushFloat(bodyShapeDimension(thread, false));
    return GM_OK;
}

int GM_CDECL gm_bodyAppendShapes(gmThread* a_thread) {
    gmTableObject* body = thisTable(a_thread);
    gmTableObject* def = a_thread->ParamTable(0);
    if (!body || !def) return GM_OK;
    gmMachine* machine = a_thread->GetMachine();
    const float sensor = fieldFloat(def, machine, "sensor", 0.0f);
    const gmVariable existing = body->Get(machine, "_hostShapes");
    const bool sensorExtension = sensor != 0 && existing.m_type == GM_TABLE &&
        ((gmTableObject*)GM_MOBJECT(machine, existing.m_value.m_ref))->Count() > 0 &&
        fieldFloat(body, machine, "sensor", 0) == 0;
    const gmVariable category = def->Get(machine, "category");
    if (!sensorExtension && category.m_type == GM_INT) body->Set(machine, "category", category);
    const gmVariable mask = def->Get(machine, "collideWith");
    if (!sensorExtension && mask.m_type == GM_INT) body->Set(machine, "collideWith", mask);
    auto* shapes = existing.m_type == GM_TABLE ? (gmTableObject*)GM_MOBJECT(machine, existing.m_value.m_ref) : machine->AllocTableObject();
    body->Set(machine, "_hostShapes", gmVariable(shapes));
    const bool allSensors = shapes->Count() == 0 || fieldFloat(body, machine, "sensor", 0.0f) != 0.0f;
    body->Set(machine, "sensor", gmVariable(allSensors && sensor != 0.0f ? 1 : 0));
    body->Set(machine, "mass", gmVariable(fieldFloat(def, machine, "mass", 1.0f)));
    float reach = fieldFloat(body, machine, "radius", 0.0f);
    gmVariable itemsVar = def->Get(machine, "items");
    if (itemsVar.m_type == GM_TABLE) {
        auto* items = (gmTableObject*)GM_MOBJECT(machine, itemsVar.m_value.m_ref);
        const int count = items->Count();
        for (int i = 0; i < count; ++i) {
            gmVariable itemVar = items->Get(i);
            if (itemVar.m_type != GM_TABLE) continue;
            auto* item = (gmTableObject*)GM_MOBJECT(machine, itemVar.m_value.m_ref);
            auto* copy = machine->AllocTableObject();
            gmTableIterator it;
            for (gmTableNode* node = item->GetFirst(it); node; node = item->GetNext(it))
                copy->Set(machine, node->m_key, node->m_value);
            copy->Set(machine, "sensor", gmVariable(sensor != 0.0f ? 1 : 0));
            if (sensor != 0 && category.m_type == GM_INT && category.m_value.m_int == 0 &&
                mask.m_type == GM_INT && mask.m_value.m_int == 0)
                copy->Set(machine, "_hostRegistrationOnly", gmVariable(1));
            copy->Set(machine, "_hostBody", gmVariable(body));
            gmVariable registry = machine->GetGlobals()->Get(machine, "__ss_shapeSensors");
            if (registry.m_type != GM_TABLE) {
                registry = gmVariable(machine->AllocTableObject());
                machine->GetGlobals()->Set(machine, "__ss_shapeSensors", registry);
            }
            auto* sensors = (gmTableObject*)GM_MOBJECT(machine, registry.m_value.m_ref);
            const int id = sensors->Count() + 1;
            copy->Set(machine, "_hostShapeID", gmVariable(id));
            sensors->Set(machine, id, gmVariable(sensor != 0.0f ? 1 : 0));
            shapes->Set(machine, shapes->Count(), gmVariable(copy));
            const float ox = fieldFloat(item, machine, "x", 0.0f);
            const float oy = fieldFloat(item, machine, "y", 0.0f);
            float r = fieldFloat(item, machine, "r", 0.0f);
            if (r <= 0.0f) {
                const float w = fieldFloat(item, machine, "w", 0.0f);
                const float h = fieldFloat(item, machine, "h", 0.0f);
                r = 0.5f * std::max(std::fabs(w), std::fabs(h));
            }
            if (r < 0.05f) r = 0.05f;
            reach = std::max(reach, std::hypot(ox, oy) + r);
        }
    }
    body->Set(machine, "radius", gmVariable(reach));
    return GM_OK;
}

int GM_CDECL gm_bodyNumShapes(gmThread* a_thread) {
    gmMachine* machine = a_thread->GetMachine();
    gmTableObject* body = thisTable(a_thread);
    const gmVariable shapes = body ? body->Get(machine, "_hostShapes") : gmVariable(GM_NULL, 0);
    a_thread->PushInt(shapes.m_type == GM_TABLE ? ((gmTableObject*)GM_MOBJECT(machine, shapes.m_value.m_ref))->Count() : 0);
    return GM_OK;
}

int GM_CDECL gm_bodyShapeID(gmThread* a_thread) {
    gmMachine* machine = a_thread->GetMachine();
    gmTableObject* body = thisTable(a_thread);
    const gmVariable shapes = body ? body->Get(machine, "_hostShapes") : gmVariable(GM_NULL, 0);
    int id = -1;
    if (shapes.m_type == GM_TABLE) {
        auto* items = (gmTableObject*)GM_MOBJECT(machine, shapes.m_value.m_ref);
        const gmVariable shape = items->Get((int)a_thread->ParamFloatOrInt(0, 0.0f));
        if (shape.m_type == GM_TABLE)
            id = (int)fieldFloat((gmTableObject*)GM_MOBJECT(machine, shape.m_value.m_ref), machine, "_hostShapeID", -1);
    }
    a_thread->PushInt(id);
    return GM_OK;
}

int GM_CDECL gm_bodyContainsShape(gmThread* thread) {
    gmMachine* machine = thread->GetMachine();
    gmTableObject* body = thisTable(thread);
    const gmVariable shapes = body ? body->Get(machine, "_hostShapes") : gmVariable(GM_NULL, 0);
    const int id = (int)thread->ParamFloatOrInt(0, -1);
    if (shapes.m_type == GM_TABLE) {
        auto* items = (gmTableObject*)GM_MOBJECT(machine, shapes.m_value.m_ref);
        for (int i = 0; i < items->Count(); ++i) {
            const gmVariable shape = items->Get(i);
            if (shape.m_type == GM_TABLE &&
                (int)fieldFloat((gmTableObject*)GM_MOBJECT(machine, shape.m_value.m_ref), machine, "_hostShapeID", -1) == id) {
                thread->PushInt(1);
                return GM_OK;
            }
        }
    }
    thread->PushInt(0);
    return GM_OK;
}

int GM_CDECL gm_bodyShapeCenter(gmThread* a_thread) {
    gmTableObject* self = thisTable(a_thread);
    gmMachine* machine = a_thread->GetMachine();
    float x = self ? fieldFloat(self, machine, "x", 0.0f) : 0.0f;
    float y = self ? fieldFloat(self, machine, "y", 0.0f) : 0.0f;
    const gmVariable shapes = self ? self->Get(machine, "_hostShapes") : gmVariable(GM_NULL, 0);
    if (shapes.m_type == GM_TABLE) {
        auto* items = (gmTableObject*)GM_MOBJECT(machine, shapes.m_value.m_ref);
        const gmVariable shape = items->Get((int)a_thread->ParamFloatOrInt(0, 0.0f));
        if (shape.m_type == GM_TABLE) {
            auto* item = (gmTableObject*)GM_MOBJECT(machine, shape.m_value.m_ref);
            const float ox = fieldFloat(item, machine, "x", 0.0f);
            const float oy = fieldFloat(item, machine, "y", 0.0f);
            const float angle = fieldFloat(self, machine, "ang", 0.0f);
            x += ox * std::cos(angle) - oy * std::sin(angle);
            y += ox * std::sin(angle) + oy * std::cos(angle);
        }
    }
    a_thread->Push(makeVec(machine, x, y));
    return GM_OK;
}

int GM_CDECL gm_bodyIsSensor(gmThread* a_thread) {
    gmTableObject* self = thisTable(a_thread);
    const int sensor = self && fieldFloat(self, a_thread->GetMachine(), "sensor", 0.0f) != 0.0f ? 1 : 0;
    a_thread->PushInt(sensor);
    return GM_OK;
}

int GM_CDECL gm_bodyPointWithin(gmThread* a_thread) {
    a_thread->PushInt(0);
    return GM_OK;
}

int GM_CDECL gm_bodySetCategory(gmThread* thread) {
    gmTableObject* body = thisTable(thread);
    if (body) body->Set(thread->GetMachine(), "category", gmVariable((int)thread->ParamFloatOrInt(0, 0)));
    return GM_OK;
}

int GM_CDECL gm_bodySetCollisionMask(gmThread* thread) {
    if (auto* body = thisTable(thread))
        body->Set(thread->GetMachine(), "collideWith", gmVariable((int)thread->ParamFloatOrInt(0, -1)));
    return GM_OK;
}

int GM_CDECL gm_bodyGetCollisionMask(gmThread* thread) {
    auto* body = thisTable(thread);
    thread->PushInt(body ? (int)fieldFloat(body, thread->GetMachine(), "collideWith", -1) : -1);
    return GM_OK;
}

gmVariable makeBody(gmMachine* machine) {
    gmTableObject* body = machine->AllocTableObject();
    body->Set(machine, "x", gmVariable(0.0f));
    body->Set(machine, "y", gmVariable(0.0f));
    const char* nops[] = {"setMaxSpeed", "setVelocityDecayRate",
                          "setRotationDecayRate", "setRotateAcc", "setIsUsingContinuousPhysics"};
    for (const char* name : nops) bindMethod(machine, body, name, gm_dlNop);
    bindMethod(machine, body, "setMass", gm_bodySetMass);
    bindMethod(machine, body, "getMass", gm_bodyGetMass);
    bindMethod(machine, body, "setFriction", gm_bodySetFriction);
    bindMethod(machine, body, "applyForce", gm_bodyApplyForce);
    bindMethod(machine, body, "doesRotationResponse", gm_bodyRotationResponse);
    bindMethod(machine, body, "setDoesRotationResponse", gm_bodySetRotationResponse);
    bindMethod(machine, body, "getRotateVel", gm_bodyGetRotateVel);
    bindMethod(machine, body, "setRotateVel", gm_bodySetRotateVel);
    bindMethod(machine, body, "setMaxRotateSpeed", gm_bodySetMaxRotateSpeed);
    bindMethod(machine, body, "setCollisionCategory", gm_bodySetCategory);
    bindMethod(machine, body, "setCategoriesToCollideWith", gm_bodySetCollisionMask);
    bindMethod(machine, body, "getCategoriesToCollideWith", gm_bodyGetCollisionMask);
    bindMethod(machine, body, "getShapeObjectID", gm_bodyShapeID);
    bindMethod(machine, body, "isContainsShape", gm_bodyContainsShape);
    bindMethod(machine, body, "getDir", gm_bodyGetDir);
    bindMethod(machine, body, "setDir", gm_bodySetDir);
    bindMethod(machine, body, "setPos", gm_bodySetPos);
    bindMethod(machine, body, "getPos", gm_bodyGetPos);
    bindMethod(machine, body, "getRadius", gm_bodyGetRadius);
    bindMethod(machine, body, "getVel", gm_bodyGetVel);
    bindMethod(machine, body, "getSpeed", gm_bodyGetSpeed);
    bindMethod(machine, body, "setVel", gm_bodySetVel);
    bindMethod(machine, body, "setIsCollidable", gm_bodySetCollidable);
    bindMethod(machine, body, "setSpeed", gm_bodySetSpeed);
    bindMethod(machine, body, "appendShapes", gm_bodyAppendShapes);
    bindMethod(machine, body, "getNumShapes", gm_bodyNumShapes);
    bindMethod(machine, body, "getShapeWorldCenterPos", gm_bodyShapeCenter);
    bindMethod(machine, body, "isSensor", gm_bodyIsSensor);
    bindMethod(machine, body, "setIsSensor", gm_bodySetSensor);
    bindMethod(machine, body, "setIsShapeSensor", gm_bodySetShapeSensor);
    bindMethod(machine, body, "getShapeHeight", gm_bodyShapeHeight);
    bindMethod(machine, body, "getShapeWidth", gm_bodyShapeWidth);
    bindMethod(machine, body, "isPointWithin", gm_bodyPointWithin);
    bindMethod(machine, body, "raycast", gm_bodyRaycast);
    return gmVariable(body);
}

int GM_CDECL gm_telescopeGetBody(gmThread* a_thread) {
    gmTableObject* self = thisTable(a_thread);
    if (!self) return GM_OK;
    gmMachine* machine = a_thread->GetMachine();
    gmVariable body = self->Get(machine, "_hostBody");
    if (body.m_type != GM_TABLE) {
        body = makeBody(machine);
        self->Set(machine, "_hostBody", body);
    }
    a_thread->Push(body);
    return GM_OK;
}

int GM_CDECL gm_addTelescope(gmThread* a_thread) {
    gmMachine* machine = a_thread->GetMachine();
    gmTableObject* tele = machine->AllocTableObject();
    const char* nops[] = {"setSegmentWidth", "setSegmentHeight", "setNumSegments", "setupPhysics", "setExtensionPerc",
                          "setCollisionCategory", "setCategoriesToCollideWith", "setNumberOfSolidSegments", "setPosition"};
    for (const char* name : nops) bindMethod(machine, tele, name, gm_dlNop);
    bindMethod(machine, tele, "getBody", gm_telescopeGetBody);
    if (gmTableObject* self = thisTable(a_thread)) {
        gmVariable list = self->Get(machine, "telescopes");
        gmTableObject* items = list.m_type == GM_TABLE ? (gmTableObject*)GM_MOBJECT(machine, list.m_value.m_ref) : machine->AllocTableObject();
        if (list.m_type != GM_TABLE) self->Set(machine, "telescopes", gmVariable(items));
        items->Set(machine, items->Count(), gmVariable(tele));
    }
    a_thread->PushTable(tele);
    return GM_OK;
}

int GM_CDECL gm_clearTelescopes(gmThread* a_thread) {
    gmTableObject* self = thisTable(a_thread);
    if (self) self->Set(a_thread->GetMachine(), "telescopes", gmVariable(a_thread->GetMachine()->AllocTableObject()));
    return GM_OK;
}

gmTableObject* physicsBodyList(gmMachine* machine, gmTableObject* self) {
    gmVariable list = self->Get(machine, "bodies");
    if (list.m_type == GM_TABLE) return (gmTableObject*)GM_MOBJECT(machine, list.m_value.m_ref);
    gmTableObject* created = machine->AllocTableObject();
    self->Set(machine, "bodies", gmVariable(created));
    return created;
}

int GM_CDECL gm_createBody(gmThread* a_thread) {
    gmTableObject* self = thisTable(a_thread);
    gmMachine* machine = a_thread->GetMachine();
    if (!self) {
        a_thread->PushInt(0);
        return GM_OK;
    }
    gmTableObject* list = physicsBodyList(machine, self);
    auto applyDefinition = [&](const gmVariable& body) {
        if (a_thread->GetNumParams() == 0 || a_thread->ParamType(0) != GM_TABLE) return;
        auto* def = a_thread->ParamTable(0);
        auto* table = (gmTableObject*)GM_MOBJECT(machine, body.m_value.m_ref);
        table->Set(machine, "x", gmVariable(fieldFloat(def, machine, "x", 0.0f)));
        table->Set(machine, "y", gmVariable(fieldFloat(def, machine, "y", 0.0f)));
    };
    if (list->Count() == 0) {
        gmVariable existing = self->Get(machine, "body");
        if (existing.m_type == GM_TABLE) {
            applyDefinition(existing);
            list->Set(machine, 0, existing);
            a_thread->PushInt(0);
            return GM_OK;
        }
    }
    const int index = list->Count();
    gmVariable body = makeBody(machine);
    applyDefinition(body);
    list->Set(machine, index, body);
    if (index == 0) self->Set(machine, "body", body);
    a_thread->PushInt(index);
    return GM_OK;
}

int GM_CDECL gm_getBody(gmThread* a_thread) {
    gmTableObject* self = thisTable(a_thread);
    gmMachine* machine = a_thread->GetMachine();
    if (!self) {
        a_thread->Push(makeBody(machine));
        return GM_OK;
    }
    gmTableObject* list = physicsBodyList(machine, self);
    int index = a_thread->GetNumParams() > 0 ? (int)a_thread->ParamFloatOrInt(0, 0.0f) : 0;
    if (index < 0) index = 0;
    gmVariable body = list->Get(index);
    if (body.m_type != GM_TABLE) {
        if (index == 0) body = self->Get(machine, "body");
        if (body.m_type != GM_TABLE) body = makeBody(machine);
        list->Set(machine, index, body);
        if (list->Get(0).m_type != GM_TABLE || index == 0) self->Set(machine, "body", list->Get(0));
    }
    a_thread->Push(body);
    return GM_OK;
}

int GM_CDECL gm_removeBody(gmThread* thread) {
    gmTableObject* physics = thisTable(thread);
    if (!physics) return GM_OK;
    gmMachine* machine = thread->GetMachine();
    auto* bodies = physicsBodyList(machine, physics);
    const int index = (int)thread->ParamFloatOrInt(0, -1);
    if (index < -1 || index >= bodies->Count()) return GM_OK;
    auto* remaining = machine->AllocTableObject();
    for (int i = 0; i < bodies->Count(); ++i) {
        const gmVariable value = bodies->Get(i);
        if (value.m_type != GM_TABLE) continue;
        if (index != -1 && i != index) {
            remaining->Set(machine, remaining->Count(), value);
            continue;
        }
        auto* body = (gmTableObject*)GM_MOBJECT(machine, value.m_value.m_ref);
        body->Set(machine, "collidable", gmVariable(0));
        body->Set(machine, "vx", gmVariable(0.0f));
        body->Set(machine, "vy", gmVariable(0.0f));
        body->Set(machine, "_hostShapes", gmVariable(GM_NULL, 0));
        for (auto it = g_bodiesById.begin(); it != g_bodiesById.end();) {
            if (it->second != body) { ++it; continue; }
            it = g_bodiesById.erase(it);
            if (machine->IsCPPOwnedGMObject(body)) machine->RemoveCPPOwnedGMObject(body);
        }
    }
    physics->Set(machine, "bodies", gmVariable(remaining));
    physics->Set(machine, "body", remaining->Get(0));
    return GM_OK;
}

int GM_CDECL gm_getAABB(gmThread* a_thread) {
    gmMachine* machine = a_thread->GetMachine();
    gmTableObject* self = thisTable(a_thread);
    float x = 0.0f, y = 0.0f, r = 32.0f;
    if (self) {
        gmVariable body = self->Get(machine, "body");
        if (body.m_type == GM_TABLE) {
            auto* bt = (gmTableObject*)GM_MOBJECT(machine, body.m_value.m_ref);
            x = fieldFloat(bt, machine, "x", x);
            y = fieldFloat(bt, machine, "y", y);
            r = fieldFloat(bt, machine, "radius", r);
        }
    }
    gmTableObject* box = machine->AllocTableObject();
    box->Set(machine, "minx", gmVariable(x - r));
    box->Set(machine, "miny", gmVariable(y - r));
    box->Set(machine, "maxx", gmVariable(x + r));
    box->Set(machine, "maxy", gmVariable(y + r));
    a_thread->PushTable(box);
    return GM_OK;
}

int GM_CDECL gm_physicsGetPos(gmThread* a_thread) {
    gmTableObject* self = thisTable(a_thread);
    gmMachine* machine = a_thread->GetMachine();
    float x = 0.0f, y = 0.0f;
    if (self) {
        gmVariable body = self->Get(machine, "body");
        if (body.m_type == GM_TABLE) {
            auto* table = (gmTableObject*)GM_MOBJECT(machine, body.m_value.m_ref);
            x = fieldFloat(table, machine, "x", 0.0f);
            y = fieldFloat(table, machine, "y", 0.0f);
        }
    }
    a_thread->Push(makeVec(machine, x, y));
    return GM_OK;
}

int GM_CDECL gm_physicsSetPos(gmThread* a_thread) {
    gmTableObject* self = thisTable(a_thread);
    if (!self) return GM_OK;
    gmMachine* machine = a_thread->GetMachine();
    gmVariable body = self->Get(machine, "body");
    if (body.m_type != GM_TABLE) {
        body = makeBody(machine);
        self->Set(machine, "body", body);
    }
    float x = 0.0f, y = 0.0f;
    paramVec(a_thread, 0, x, y);
    auto* table = (gmTableObject*)GM_MOBJECT(machine, body.m_value.m_ref);
    table->Set(machine, "x", gmVariable(x));
    table->Set(machine, "y", gmVariable(y));
    return GM_OK;
}

int GM_CDECL gm_physicsNumBodies(gmThread* a_thread) {
    gmTableObject* self = thisTable(a_thread);
    int count = 0;
    if (self) {
        gmVariable list = self->Get(a_thread->GetMachine(), "bodies");
        if (list.m_type == GM_TABLE) count = ((gmTableObject*)GM_MOBJECT(a_thread->GetMachine(), list.m_value.m_ref))->Count();
        else if (self->Get(a_thread->GetMachine(), "body").m_type == GM_TABLE) count = 1;
    }
    a_thread->PushInt(count);
    return GM_OK;
}

gmTableObject* physicsBody(gmThread* a_thread);

int GM_CDECL gm_physicsSetSpeed(gmThread* a_thread) {
    gmTableObject* body = physicsBody(a_thread);
    if (!body) return GM_OK;
    gmMachine* machine = a_thread->GetMachine();
    const float speed = a_thread->ParamFloatOrInt(0, 0.0f);
    const float ang = fieldFloat(body, machine, "ang", 0.0f);
    body->Set(machine, "vx", gmVariable(std::cos(ang) * speed));
    body->Set(machine, "vy", gmVariable(std::sin(ang) * speed));
    return GM_OK;
}

gmTableObject* physicsBody(gmThread* a_thread) {
    gmTableObject* self = thisTable(a_thread);
    if (!self) return nullptr;
    gmMachine* machine = a_thread->GetMachine();
    gmVariable body = self->Get(machine, "body");
    if (body.m_type != GM_TABLE) {
        body = makeBody(machine);
        self->Set(machine, "body", body);
    }
    return (gmTableObject*)GM_MOBJECT(machine, body.m_value.m_ref);
}

int GM_CDECL gm_physicsGetVel(gmThread* a_thread) {
    gmMachine* machine = a_thread->GetMachine();
    gmTableObject* body = physicsBody(a_thread);
    const float vx = body ? fieldFloat(body, machine, "vx", 0.0f) : 0.0f;
    const float vy = body ? fieldFloat(body, machine, "vy", 0.0f) : 0.0f;
    a_thread->Push(makeVec(machine, vx, vy));
    return GM_OK;
}

int GM_CDECL gm_physicsSetVel(gmThread* a_thread) {
    gmTableObject* body = physicsBody(a_thread);
    if (!body) return GM_OK;
    float x = 0.0f, y = 0.0f;
    paramVec(a_thread, 0, x, y);
    gmMachine* machine = a_thread->GetMachine();
    body->Set(machine, "vx", gmVariable(x));
    body->Set(machine, "vy", gmVariable(y));
    return GM_OK;
}

int GM_CDECL gm_physicsSetCollisionGroup(gmThread*) { return GM_OK; }

int GM_CDECL gm_entityNop(gmThread*) { return GM_OK; }

int GM_CDECL gm_entityIsEditable(gmThread* thread) {
    gmMachine* machine = thread->GetMachine();
    gmTableObject* self = behaviorForEntityShell(machine, thisTable(thread));
    thread->PushInt(self && fieldFloat(self, machine, "editable", 1) != 0 ? 1 : 0);
    return GM_OK;
}

int GM_CDECL gm_entitySetEditable(gmThread* thread) {
    gmMachine* machine = thread->GetMachine();
    gmTableObject* shell = thisTable(thread);
    gmTableObject* self = behaviorForEntityShell(machine, shell);
    const gmVariable value(thread->ParamFloatOrInt(0, 1) != 0 ? 1 : 0);
    if (self) self->Set(machine, "editable", value);
    if (shell && shell != self) shell->Set(machine, "editable", value);
    return GM_OK;
}

int GM_CDECL gm_entityIsGround(gmThread* a_thread) {
    gmTableObject* shell = thisTable(a_thread);
    gmMachine* machine = a_thread->GetMachine();
    gmTableObject* self = behaviorForEntityShell(machine, shell);
    if (!self) self = shell;
    const std::string name = entityInstanceTypeName(self, machine);
    const bool ground = name.find("Ground") != std::string::npos || name.find("Wall") != std::string::npos;
    a_thread->PushInt(ground ? 1 : 0);
    return GM_OK;
}

int GM_CDECL gm_entityIsOnCurrentScreen(gmThread* a_thread) {
    gmMachine* machine = a_thread->GetMachine();
    gmTableObject* self = behaviorForEntityShell(machine, thisTable(a_thread));
    int sx = 0, sy = 0;
    const gmVariable mainVar = levelMain(machine);
    if (mainVar.m_type == GM_TABLE) {
        auto* main = (gmTableObject*)GM_MOBJECT(machine, mainVar.m_value.m_ref);
        sx = screenField(main, machine, "currentScreenX");
        sy = screenField(main, machine, "currentScreenY");
    }
    a_thread->PushInt(entityOccupiesScreen(machine, self, sx, sy) ? 1 : 0);
    return GM_OK;
}

void ensureConfigureUid(gmMachine& machine, gmTableObject* cd) {
    if (!cd) return;
    gmVariable uid = cd->Get(&machine, "uid");
    if (uid.m_type == GM_INT || uid.m_type == GM_FLOAT) return;
    uid = cd->Get(&machine, "UID");
    if (uid.m_type == GM_INT || uid.m_type == GM_FLOAT) {
        cd->Set(&machine, "uid", uid);
        return;
    }
    static int nextUid = 1;
    cd->Set(&machine, "uid", gmVariable(nextUid++));
}

void syncEntityShellFromBehavior(gmMachine& machine, gmTableObject* behavior) {
    if (!behavior) return;
    gmVariable ent = behavior->Get(&machine, "Entity");
    if (ent.m_type != GM_TABLE) return;
    auto* shell = (gmTableObject*)GM_MOBJECT(&machine, ent.m_value.m_ref);
    gmVariable cd = behavior->Get(&machine, "configureData");
    if (cd.m_type == GM_TABLE) {
        shell->Set(&machine, "configureData", cd);
    }
    gmVariable pd = behavior->Get(&machine, "PhysicsData");
    if (pd.m_type == GM_TABLE) shell->Set(&machine, "PhysicsData", pd);
}

void patchAllEntityConfigureData(gmMachine& machine) {
    const gmVariable rooted = machine.GetGlobals()->Get(&machine, "__ss_all");
    if (rooted.m_type != GM_TABLE) return;
    auto* all = (gmTableObject*)GM_MOBJECT(&machine, rooted.m_value.m_ref);
    const int count = all->Count();
    for (int i = 0; i < count; ++i) {
        gmVariable value = all->Get(i);
        if (value.m_type != GM_TABLE) continue;
        auto* behavior = (gmTableObject*)GM_MOBJECT(&machine, value.m_value.m_ref);
        syncEntityShellFromBehavior(machine, behavior);
    }
}

gmTableObject* activeMainTable(gmMachine& machine, const gmVariable& active) {
    gmVariable rooted = machine.GetGlobals()->Get(&machine, "__ss_active");
    if (rooted.m_type == GM_TABLE) return (gmTableObject*)GM_MOBJECT(&machine, rooted.m_value.m_ref);
    if (active.m_type == GM_TABLE) return (gmTableObject*)GM_MOBJECT(&machine, active.m_value.m_ref);
    return nullptr;
}

void ensureLoadingScreenVec(gmMachine& machine, gmTableObject* loading, const char* key, float x, float y) {
    gmVariable existing = loading->Get(&machine, key);
    gmTableObject* vec = nullptr;
    if (existing.m_type == GM_TABLE) vec = (gmTableObject*)GM_MOBJECT(&machine, existing.m_value.m_ref);
    if (!vec) {
        vec = machine.AllocTableObject();
        loading->Set(&machine, key, gmVariable(vec));
    }
    auto ensureAxis = [&](const char* axis, const char* alt, float fallback) {
        if (vec->Get(&machine, axis).m_type != GM_NULL) return;
        gmVariable fromAlt = vec->Get(&machine, alt);
        if (fromAlt.m_type == GM_FLOAT || fromAlt.m_type == GM_INT)
            vec->Set(&machine, axis, fromAlt);
        else
            vec->Set(&machine, axis, gmVariable(fallback));
    };
    ensureAxis("x", "w", x);
    ensureAxis("y", "h", y);
}

gmTableObject* ensureLoadingTexture(gmMachine* machine, gmTableObject* loading, const char* path, float w, float h) {
    gmVariable existing = loading->Get(machine, "texture");
    gmTableObject* tex = existing.m_type == GM_TABLE ? (gmTableObject*)GM_MOBJECT(machine, existing.m_value.m_ref) : nullptr;
    if (!tex) {
        tex = machine->AllocTableObject();
        loading->Set(machine, "texture", gmVariable(tex));
    }
    if (path && path[0]) tex->Set(machine, "path", gmVariable(machine->AllocStringObject(path)));
    tex->Set(machine, "w", gmVariable(w));
    tex->Set(machine, "h", gmVariable(h));
    tex->Set(machine, "handle", gmVariable((int)fieldFloat(tex, machine, "handle", 0.0f)));
    if (tex->Get(machine, "isValid").m_type != GM_FUNCTION) bindMethod(machine, tex, "isValid", gm_textureIsValid);
    if (tex->Get(machine, "getDimensions").m_type != GM_FUNCTION) bindMethod(machine, tex, "getDimensions", gm_getDimensions);
    return tex;
}

bool isLoadingScreenTable(gmMachine* machine, gmTableObject* table) {
    if (!table) return false;
    if (table->Get(machine, "texturePath").m_type == GM_STRING) return true;
    if (table->Get(machine, "tooltip").m_type == GM_STRING) return true;
    return false;
}

void healLoadingScreenTable(gmMachine& machine, gmTableObject* loading) {
    if (!loading) return;
    float texW = 512.0f, texH = 256.0f;
    const char* texPath = nullptr;
    gmVariable pathVar = loading->Get(&machine, "texturePath");
    if (pathVar.m_type == GM_STRING) {
        texPath = ((gmStringObject*)GM_MOBJECT(&machine, pathVar.m_value.m_ref))->GetString();
        const TexRec rec = ensureTexture(texPath ? texPath : "");
        texW = (float)rec.w;
        texH = (float)rec.h;
        ensureLoadingTexture(&machine, loading, texPath, texW, texH);
        gmVariable texVar = loading->Get(&machine, "texture");
        if (texVar.m_type == GM_TABLE) {
            auto* tex = (gmTableObject*)GM_MOBJECT(&machine, texVar.m_value.m_ref);
            if (rec.id > 0) tex->Set(&machine, "handle", gmVariable(rec.id));
        }
    } else {
        ensureLoadingTexture(&machine, loading, nullptr, texW, texH);
    }
    const float aspect = 16.0f / 9.0f;
    const float screenW = 1280.0f;
    const float screenH = 720.0f;
    ensureLoadingScreenVec(machine, loading, "textureDimensions", texW / screenW * aspect, texH / screenH);
    ensureLoadingScreenVec(machine, loading, "barDimensions", 400.0f / screenW * aspect, 32.0f / screenH);
    if (loading->Get(&machine, "bgcolour").m_type == GM_NULL)
        loading->Set(&machine, "bgcolour", makeColour(&machine, {0.04f, 0.045f, 0.07f, 1.0f}));
    if (loading->Get(&machine, "barTexture").m_type == GM_NULL) {
        gmTableObject* tex = machine.AllocTableObject();
        tex->Set(&machine, "handle", gmVariable(0));
        loading->Set(&machine, "barTexture", gmVariable(tex));
    }
}

void patchMainLoadingScreen(gmMachine& machine, const gmVariable& active) {
    gmTableObject* main = activeMainTable(machine, active);
    if (!main) return;
    gmVariable ls = main->Get(&machine, "loadingScreen");
    if (ls.m_type == GM_TABLE) healLoadingScreenTable(machine, (gmTableObject*)GM_MOBJECT(&machine, ls.m_value.m_ref));
}

bool mainStartLevelFlag(gmMachine& machine, gmTableObject* main) {
    gmVariable started = main->Get(&machine, "startLevel");
    if (started.m_type == GM_INT) return started.m_value.m_int != 0;
    if (started.m_type == GM_FLOAT) return started.m_value.m_float != 0.0f;
    return false;
}

void hostDismissLoadingOverlay(gmMachine& machine, const gmVariable& active) {
    if (g_autoLevel.empty()) return;
    gmTableObject* main = activeMainTable(machine, active);
    if (!main || mainStartLevelFlag(machine, main)) return;

    // setupData exists while entities are still being created from cdList.
    // finalizeLoad clears setupData; calling it here skips that work and spawn lookup fails.
    if (main->Get(&machine, "setupData").m_type == GM_TABLE) {
        main->Set(&machine, "_hostSawSetupData", gmVariable(1));
        return;
    }
    if (main->Get(&machine, "_hostSawSetupData").m_type != GM_INT) return;
    if (main->Get(&machine, "_hostAcceptArmed").m_type == GM_INT) return;

    gmVariable ls = main->Get(&machine, "loadingScreen");
    if (ls.m_type != GM_TABLE) {
        gmTableObject* loading = machine.AllocTableObject();
        main->Set(&machine, "loadingScreen", gmVariable(loading));
        ls = gmVariable(loading);
    }
    healLoadingScreenTable(machine, (gmTableObject*)GM_MOBJECT(&machine, ls.m_value.m_ref));
    main->Set(&machine, "waitingForAcceptButtonClearToAcceptLoad", gmVariable(0));
    main->Set(&machine, "acceptedLoadFinished", gmVariable(1));
    machine.GetGlobals()->Set(&machine, "DONT_PRESS_X", gmVariable(0));
    main->Set(&machine, "_hostAcceptArmed", gmVariable(1));
    std::fprintf(stderr, "host: level entities ready (%d), accepting load\n", entityAllCount(&machine));
}

void patchLevelConfigureList(gmMachine& machine, const gmVariable& active) {
    if (active.m_type != GM_TABLE) return;
    auto* main = (gmTableObject*)GM_MOBJECT(&machine, active.m_value.m_ref);
    gmVariable sd = main->Get(&machine, "setupData");
    if (sd.m_type != GM_TABLE) return;
    auto* setup = (gmTableObject*)GM_MOBJECT(&machine, sd.m_value.m_ref);
    gmVariable cdList = setup->Get(&machine, "cdList");
    if (cdList.m_type != GM_TABLE) return;
    auto* list = (gmTableObject*)GM_MOBJECT(&machine, cdList.m_value.m_ref);
    const int count = list->Count();
    for (int i = 0; i < count; ++i) {
        gmVariable entry = list->Get(i);
        if (entry.m_type != GM_TABLE) continue;
        ensureConfigureUid(machine, (gmTableObject*)GM_MOBJECT(&machine, entry.m_value.m_ref));
    }
}

int GM_CDECL gm_oneShapeValid(gmThread* a_thread) {
    gmTableObject* self = thisTable(a_thread);
    const int idx = self ? (int)fieldFloat(self, a_thread->GetMachine(), "_hostIdx", 0.0f) : 1;
    a_thread->PushInt(idx == 0 ? 1 : 0);
    return GM_OK;
}

int GM_CDECL gm_oneShapeNext(gmThread* a_thread) {
    gmTableObject* self = thisTable(a_thread);
    if (self) self->Set(a_thread->GetMachine(), "_hostIdx", gmVariable(1));
    return GM_OK;
}

int GM_CDECL gm_oneShapeGet(gmThread* a_thread) {
    a_thread->PushInt(0);
    return GM_OK;
}

int GM_CDECL gm_contactShapeCount(gmThread* a_thread) {
    gmTableObject* self = thisTable(a_thread);
    gmMachine* machine = a_thread->GetMachine();
    const gmVariable contacts = self ? self->Get(machine, "_contacts") : gmVariable(GM_NULL, 0);
    a_thread->PushInt(contacts.m_type == GM_TABLE ? ((gmTableObject*)GM_MOBJECT(machine, contacts.m_value.m_ref))->Count() :
                      (self && fieldFloat(self, machine, "_hit", 0) != 0 ? 1 : 0));
    return GM_OK;
}

gmTableObject* indexedContact(gmThread* thread) {
    gmTableObject* self = thisTable(thread);
    gmMachine* machine = thread->GetMachine();
    const gmVariable contacts = self ? self->Get(machine, "_contacts") : gmVariable(GM_NULL, 0);
    if (contacts.m_type != GM_TABLE) return self;
    auto* items = (gmTableObject*)GM_MOBJECT(machine, contacts.m_value.m_ref);
    const gmVariable contact = items->Get((int)thread->ParamFloatOrInt(0, 0));
    return contact.m_type == GM_TABLE ? (gmTableObject*)GM_MOBJECT(machine, contact.m_value.m_ref) : nullptr;
}

int GM_CDECL gm_contactMyShape(gmThread* a_thread) {
    gmTableObject* contact = indexedContact(a_thread);
    a_thread->PushInt(contact ? (int)fieldFloat(contact, a_thread->GetMachine(), "_myShape", 0) : -1);
    return GM_OK;
}

int GM_CDECL gm_contactNormal(gmThread* a_thread) {
    gmTableObject* self = indexedContact(a_thread);
    gmMachine* machine = a_thread->GetMachine();
    const float nx = self ? fieldFloat(self, machine, "_nx", 0.0f) : 0.0f;
    const float ny = self ? fieldFloat(self, machine, "_ny", 1.0f) : 1.0f;
    a_thread->Push(makeVec(machine, nx, ny));
    return GM_OK;
}

int GM_CDECL gm_contactPos(gmThread* a_thread);

int GM_CDECL gm_shapeCollisionInfo(gmThread* a_thread) {
    gmTableObject* self = thisTable(a_thread);
    gmMachine* machine = a_thread->GetMachine();
    gmTableObject* info = machine->AllocTableObject();
    info->Set(machine, "_nx", gmVariable(self ? fieldFloat(self, machine, "_nx", 0.0f) : 0.0f));
    info->Set(machine, "_ny", gmVariable(self ? fieldFloat(self, machine, "_ny", 1.0f) : 1.0f));
    info->Set(machine, "_cx", gmVariable(self ? fieldFloat(self, machine, "_cx", 0.0f) : 0.0f));
    info->Set(machine, "_cy", gmVariable(self ? fieldFloat(self, machine, "_cy", 0.0f) : 0.0f));
    info->Set(machine, "_hit", gmVariable(self ? fieldFloat(self, machine, "_hit", 0.0f) : 0.0f));
    const gmVariable contacts = self ? self->Get(machine, "_contacts") : gmVariable(GM_NULL, 0);
    if (contacts.m_type == GM_TABLE) {
        auto* source = (gmTableObject*)GM_MOBJECT(machine, contacts.m_value.m_ref);
        auto* selected = machine->AllocTableObject();
        const int id = (int)a_thread->ParamFloatOrInt(0, -1);
        int firstID = -1;
        for (int i = 0; i < source->Count(); ++i) {
            const gmVariable value = source->Get(i);
            if (value.m_type != GM_TABLE) continue;
            auto* contact = (gmTableObject*)GM_MOBJECT(machine, value.m_value.m_ref);
            const int otherID = (int)fieldFloat(contact, machine, "_otherShape", 0);
            if (firstID < 0) firstID = otherID;
            if (otherID == (id >= 0 ? id : firstID))
                selected->Set(machine, selected->Count(), value);
        }
        info->Set(machine, "_contacts", gmVariable(selected));
    }
    bindMethod(machine, info, "getNumOfMyShapesColliding", gm_contactShapeCount);
    bindMethod(machine, info, "getMyContactShapeID", gm_contactMyShape);
    bindMethod(machine, info, "getContactNormal", gm_contactNormal);
    bindMethod(machine, info, "getContactPos", gm_contactPos);
    bindMethod(machine, info, "getNumContacts", gm_contactShapeCount);
    a_thread->PushTable(info);
    return GM_OK;
}

int GM_CDECL gm_collidingShapeList(gmThread* a_thread) {
    gmMachine* machine = a_thread->GetMachine();
    gmTableObject* self = thisTable(a_thread);
    const gmVariable contacts = self ? self->Get(machine, "_contacts") : gmVariable(GM_NULL, 0);
    if (contacts.m_type == GM_TABLE) {
        auto* source = (gmTableObject*)GM_MOBJECT(machine, contacts.m_value.m_ref);
        auto* items = machine->AllocTableObject();
        std::vector<int> ids;
        for (int i = 0; i < source->Count(); ++i) {
            const gmVariable value = source->Get(i);
            if (value.m_type != GM_TABLE) continue;
            const int id = (int)fieldFloat((gmTableObject*)GM_MOBJECT(machine, value.m_value.m_ref), machine, "_otherShape", 0);
            if (std::find(ids.begin(), ids.end(), id) != ids.end()) continue;
            ids.push_back(id);
            items->Set(machine, items->Count(), gmVariable(id));
        }
        gmTableObject* it = machine->AllocTableObject();
        it->Set(machine, "_hostItems", gmVariable(items));
        it->Set(machine, "_hostIdx", gmVariable(0));
        bindMethod(machine, it, "isValid", gm_iterValid);
        bindMethod(machine, it, "goToNext", gm_iterNext);
        bindMethod(machine, it, "get", gm_iterGet);
        a_thread->PushTable(it);
        return GM_OK;
    }
    gmTableObject* it = machine->AllocTableObject();
    it->Set(machine, "_hostIdx", gmVariable(0));
    bindMethod(machine, it, "isValid", gm_oneShapeValid);
    bindMethod(machine, it, "goToNext", gm_oneShapeNext);
    bindMethod(machine, it, "get", gm_oneShapeGet);
    a_thread->PushTable(it);
    return GM_OK;
}

int GM_CDECL gm_contactPos(gmThread* a_thread) {
    gmTableObject* self = indexedContact(a_thread);
    gmMachine* machine = a_thread->GetMachine();
    const float x = self ? fieldFloat(self, machine, "_cx", 0.0f) : 0.0f;
    const float y = self ? fieldFloat(self, machine, "_cy", 0.0f) : 0.0f;
    a_thread->Push(makeVec(machine, x, y));
    return GM_OK;
}

int GM_CDECL gm_collisionAllSensors(gmThread* a_thread) {
    gmTableObject* self = thisTable(a_thread);
    gmMachine* machine = a_thread->GetMachine();
    const gmVariable contacts = self ? self->Get(machine, "_contacts") : gmVariable(GM_NULL, 0);
    if (contacts.m_type == GM_TABLE) {
        auto* list = (gmTableObject*)GM_MOBJECT(machine, contacts.m_value.m_ref);
        for (int i = 0; i < list->Count(); ++i) {
            const gmVariable value = list->Get(i);
            if (value.m_type == GM_TABLE &&
                fieldFloat((gmTableObject*)GM_MOBJECT(machine, value.m_value.m_ref), machine, "_otherSensor", 0) == 0) {
                a_thread->PushInt(0);
                return GM_OK;
            }
        }
        a_thread->PushInt(1);
    } else {
        a_thread->PushInt(!self || fieldFloat(self, machine, "_hit", 0) == 0 ? 1 : 0);
    }
    return GM_OK;
}

int GM_CDECL gm_bodyGetEntity(gmThread* a_thread) {
    gmTableObject* self = thisTable(a_thread);
    if (!self) {
        a_thread->PushNull();
        return GM_OK;
    }
    gmVariable ent = self->Get(a_thread->GetMachine(), "_hostEntity");
    if (ent.m_type == GM_TABLE) a_thread->Push(ent);
    else a_thread->PushNull();
    return GM_OK;
}

gmTableObject* contactGroundBody(gmMachine* machine, int shapeID = 0) {
    gmTableObject* ground = nullptr;
    gmVariable bodyVar(GM_NULL, 0);
    if (shapeID > 0) {
        gmTableObject* all = entityAllTable(machine);
        for (int i = 0; all && i < all->Count() && !ground; ++i) {
            const gmVariable value = all->Get(i);
            if (value.m_type != GM_TABLE) continue;
            auto* entity = (gmTableObject*)GM_MOBJECT(machine, value.m_value.m_ref);
            const gmVariable physicsVar = entity->Get(machine, "PhysicsData");
            if (physicsVar.m_type != GM_TABLE) continue;
            auto* physics = (gmTableObject*)GM_MOBJECT(machine, physicsVar.m_value.m_ref);
            auto* bodies = physicsBodyList(machine, physics);
            for (int b = 0; b < bodies->Count() && !ground; ++b) {
                const gmVariable bodyValue = bodies->Get(b);
                if (bodyValue.m_type != GM_TABLE) continue;
                auto* body = (gmTableObject*)GM_MOBJECT(machine, bodyValue.m_value.m_ref);
                const gmVariable shapes = body->Get(machine, "_hostShapes");
                if (shapes.m_type != GM_TABLE) continue;
                auto* list = (gmTableObject*)GM_MOBJECT(machine, shapes.m_value.m_ref);
                for (int s = 0; s < list->Count(); ++s) {
                    const gmVariable shape = list->Get(s);
                    if (shape.m_type != GM_TABLE) continue;
                    if ((int)fieldFloat((gmTableObject*)GM_MOBJECT(machine, shape.m_value.m_ref), machine, "_hostShapeID", -1) != shapeID) continue;
                    ground = entity;
                    bodyVar = bodyValue;
                    break;
                }
            }
        }
        if (!ground) return nullptr;
    } else {
        if (g_playerContacts.empty() || !g_playerContacts[0].ground) return nullptr;
        ground = g_playerContacts[0].ground;
    }
    gmVariable phys = ground->Get(machine, "PhysicsData");
    gmTableObject* physics = phys.m_type == GM_TABLE ? (gmTableObject*)GM_MOBJECT(machine, phys.m_value.m_ref) : nullptr;
    if (bodyVar.m_type != GM_TABLE) bodyVar = ground->Get(machine, surfaceBodyKey(ground, machine));
    if (bodyVar.m_type != GM_TABLE) bodyVar = physics ? physics->Get(machine, "body") : gmVariable(GM_NULL, 0);
    if (bodyVar.m_type != GM_TABLE) {
        bodyVar = makeBody(machine);
        if (physics) physics->Set(machine, "body", bodyVar);
    }
    auto* body = (gmTableObject*)GM_MOBJECT(machine, bodyVar.m_value.m_ref);
    body->Set(machine, "_hostEntity", gmVariable(ground));
    bindMethod(machine, body, "getObjectID", gm_getObjectID);
    bindMethod(machine, body, "doesRotationResponse", gm_bodyRotationResponse);
    bindMethod(machine, body, "getRotateVel", gm_bodyGetRotateVel);
    bindMethod(machine, body, "getEntity", gm_bodyGetEntity);
    gmVariable id = body->Get(machine, "objectID");
    if (id.m_type != GM_INT) {
        static int nextBodyId = 1;
        id = gmVariable(nextBodyId++);
        body->Set(machine, "objectID", id);
    }
    gmTableObject* previous = nullptr;
    const auto existing = g_bodiesById.find(id.m_value.m_int);
    if (existing != g_bodiesById.end()) previous = existing->second;
    g_bodiesById[id.m_value.m_int] = body;
    // The id is what scripts keep (anchorBodyID). The table itself is replaced
    // on reset, and a screen change then collects the old one. GetBodyByID
    // would hand that freed table back and the next getdot segfaults.
    if (previous && previous != body) machine->RemoveCPPOwnedGMObject(previous);
    if (!machine->IsCPPOwnedGMObject(body)) machine->AddCPPOwnedGMObject(body);
    return body;
}

bool probeEntityContact(gmMachine* machine, gmTableObject* physics, gmTableObject* other, float& nx, float& ny, float& cx, float& cy);
int collectTouchingGrounds(gmMachine* machine, gmTableObject* physics, gmTableObject* items);
struct HostShape;
int fillShapeContacts(gmMachine* machine, gmTableObject* physics, gmTableObject* other, gmTableObject* contacts,
                      gmTableObject* solidBody = nullptr, const std::vector<HostShape>* queryShapes = nullptr,
                      bool solidTargetsOnly = false);

int GM_CDECL gm_isBodyColliding(gmThread* a_thread) {
    gmTableObject* self = thisTable(a_thread);
    gmMachine* machine = a_thread->GetMachine();
    const gmVariable contacts = self ? self->Get(machine, "_contacts") : gmVariable(GM_NULL, 0);
    if (contacts.m_type == GM_TABLE && a_thread->GetNumParams() > 0 && a_thread->ParamType(0) == GM_TABLE) {
        auto* items = (gmTableObject*)GM_MOBJECT(machine, contacts.m_value.m_ref);
        bool hit = false;
        for (int i = 0; i < items->Count(); ++i) {
            const gmVariable value = items->Get(i);
            if (value.m_type != GM_TABLE) continue;
            auto* contact = (gmTableObject*)GM_MOBJECT(machine, value.m_value.m_ref);
            const gmVariable body = contact->Get(machine, "_myBody");
            if (body.m_type == GM_TABLE && body.m_value.m_ref == a_thread->Param(0).m_value.m_ref) hit = true;
            const gmVariable otherBody = contact->Get(machine, "_otherBody");
            if (otherBody.m_type == GM_TABLE && otherBody.m_value.m_ref == a_thread->Param(0).m_value.m_ref) hit = true;
        }
        a_thread->PushInt(hit ? 1 : 0);
        return GM_OK;
    }
    const int hit = self && fieldFloat(self, a_thread->GetMachine(), "_hit", 0.0f) != 0.0f ? 1 : 0;
    a_thread->PushInt(hit);
    return GM_OK;
}

int collisionHasShape(gmThread* thread, bool withBody) {
    auto* machine = thread->GetMachine();
    auto* self = thisTable(thread);
    const gmVariable contacts = self ? self->Get(machine, "_contacts") : gmVariable(GM_NULL, 0);
    const int id = (int)thread->ParamFloatOrInt(withBody ? 1 : 0, -1);
    bool hit = false;
    if (contacts.m_type == GM_TABLE && (!withBody || thread->ParamType(0) == GM_TABLE)) {
        auto* list = (gmTableObject*)GM_MOBJECT(machine, contacts.m_value.m_ref);
        for (int i = 0; i < list->Count(); ++i) {
            const gmVariable value = list->Get(i);
            if (value.m_type != GM_TABLE) continue;
            auto* contact = (gmTableObject*)GM_MOBJECT(machine, value.m_value.m_ref);
            for (const bool mine : {true, false}) {
                if ((int)fieldFloat(contact, machine, mine ? "_myShape" : "_otherShape", -1) != id) continue;
                const gmVariable body = contact->Get(machine, mine ? "_otherBody" : "_myBody");
                if (!withBody || (body.m_type == GM_TABLE && body.m_value.m_ref == thread->Param(0).m_value.m_ref))
                    hit = true;
            }
        }
    }
    thread->PushInt(hit ? 1 : 0);
    return GM_OK;
}

int GM_CDECL gm_isShapeColliding(gmThread* thread) {
    return collisionHasShape(thread, false);
}

int GM_CDECL gm_isBodyCollidingWithShape(gmThread* thread) {
    return collisionHasShape(thread, true);
}

int GM_CDECL gm_getCollisionInfo(gmThread* a_thread) {
    gmMachine* machine = a_thread->GetMachine();
    gmTableObject* self = thisTable(a_thread);
    const gmVariable& other = a_thread->Param(0);
    float nx = 0.0f, ny = 1.0f, cx = 0.0f, cy = 0.0f;
    bool hit = false;
    gmTableObject* otherTable = other.m_type == GM_TABLE ? (gmTableObject*)GM_MOBJECT(machine, other.m_value.m_ref) : nullptr;
    otherTable = behaviorForEntityShell(machine, otherTable);
    const bool physicalOther = otherTable && otherTable->Get(machine, "PhysicsData").m_type == GM_TABLE;
    if (!physicalOther && otherTable && self == g_playerPhysics) {
        for (const PlayerContact& contact : g_playerContacts) {
            const bool otherIsGround = contact.ground == otherTable;
            if (!otherIsGround) continue;
            nx = contact.nx;
            ny = contact.ny;
            cx = contact.cx;
            cy = contact.cy;
            hit = true;
            break;
        }
    }
    if (!physicalOther && !hit && self && otherTable &&
        probeEntityContact(machine, self, otherTable, nx, ny, cx, cy)) hit = true;
    gmTableObject* info = machine->AllocTableObject();
    gmTableObject* contacts = machine->AllocTableObject();
    const gmVariable owner = self ? self->Get(machine, "_hostOwner") : gmVariable(GM_NULL, 0);
    auto* behavior = owner.m_type == GM_TABLE ?
        behaviorForEntityShell(machine, (gmTableObject*)GM_MOBJECT(machine, owner.m_value.m_ref)) : nullptr;
    const bool radioPlayer = entityBehaviorMatchesType(behavior, machine, "Platformer_EntityPacks_HappyAfricaKalimbaPinwheel") &&
        entityBehaviorMatchesType(otherTable, machine, "Platformer_Player");
    // Radio pulses use this optional query as a predicate; other callers require an empty info object.
    if (self && otherTable && fillShapeContacts(machine, self, otherTable, contacts, nullptr, nullptr, radioPlayer) > 0) {
        const gmVariable first = contacts->Get(0);
        auto* contact = (gmTableObject*)GM_MOBJECT(machine, first.m_value.m_ref);
        nx = fieldFloat(contact, machine, "_nx", nx);
        ny = fieldFloat(contact, machine, "_ny", ny);
        cx = fieldFloat(contact, machine, "_cx", cx);
        cy = fieldFloat(contact, machine, "_cy", cy);
        hit = true;
        info->Set(machine, "_contacts", gmVariable(contacts));
    } else if (!hit) {
        info->Set(machine, "_contacts", gmVariable(contacts));
    }
    if (!hit && radioPlayer) {
        a_thread->PushNull();
        return GM_OK;
    }
    info->Set(machine, "_nx", gmVariable(nx));
    info->Set(machine, "_ny", gmVariable(ny));
    info->Set(machine, "_cx", gmVariable(cx));
    info->Set(machine, "_cy", gmVariable(cy));
    info->Set(machine, "_hit", gmVariable(hit ? 1 : 0));
    bindMethod(machine, info, "getCollidingShapeIDList", gm_collidingShapeList);
    bindMethod(machine, info, "getShapeCollisionInfo", gm_shapeCollisionInfo);
    bindMethod(machine, info, "getFirstShapeCollisionInfo", gm_shapeCollisionInfo);
    bindMethod(machine, info, "isBodyColliding", gm_isBodyColliding);
    bindMethod(machine, info, "isShapeColliding", gm_isShapeColliding);
    bindMethod(machine, info, "isBodyCollidingWithShape", gm_isBodyCollidingWithShape);
    bindMethod(machine, info, "isAllSensors", gm_collisionAllSensors);
    a_thread->PushTable(info);
    return GM_OK;
}

int GM_CDECL gm_collidingEntities(gmThread* a_thread) {
    gmTableObject* self = thisTable(a_thread);
    if (!self) return gm_emptyIterator(a_thread);
    gmMachine* machine = a_thread->GetMachine();
    gmTableObject* items = machine->AllocTableObject();
    int count = 0;
    if (self == g_playerPhysics) {
        for (const PlayerContact& contact : g_playerContacts) {
            if (!contact.ground) continue;
            items->Set(machine, count++, gmVariable(contact.ground));
        }
    } else {
        count = collectTouchingGrounds(machine, self, items);
    }
    if (count == 0) return gm_emptyIterator(a_thread);
    gmTableObject* it = machine->AllocTableObject();
    it->Set(machine, "_hostItems", gmVariable(items));
    it->Set(machine, "_hostIdx", gmVariable(0));
    bindMethod(machine, it, "isValid", gm_iterValid);
    bindMethod(machine, it, "goToNext", gm_iterNext);
    bindMethod(machine, it, "get", gm_iterGet);
    a_thread->PushTable(it);
    return GM_OK;
}

int GM_CDECL gm_isShapeSensor(gmThread* a_thread) {
    gmMachine* machine = a_thread->GetMachine();
    const gmVariable registry = machine->GetGlobals()->Get(machine, "__ss_shapeSensors");
    int sensor = 0;
    if (registry.m_type == GM_TABLE) {
        auto* sensors = (gmTableObject*)GM_MOBJECT(machine, registry.m_value.m_ref);
        const gmVariable value = sensors->Get((int)a_thread->ParamFloatOrInt(0, -1));
        if (value.m_type == GM_INT) sensor = value.m_value.m_int;
    }
    a_thread->PushInt(sensor);
    return GM_OK;
}

int GM_CDECL gm_shapeSetIsSensor(gmThread* a_thread);

int GM_CDECL gm_shapeById(gmThread* thread) {
    gmMachine* machine = thread->GetMachine();
    const int id = (int)thread->ParamFloatOrInt(0, -1);
    gmTableObject* body = id > 0 ? contactGroundBody(machine, id) : nullptr;
    const gmVariable shapes = body ? body->Get(machine, "_hostShapes") : gmVariable(GM_NULL, 0);
    if (shapes.m_type == GM_TABLE) {
        auto* items = (gmTableObject*)GM_MOBJECT(machine, shapes.m_value.m_ref);
        for (int i = 0; i < items->Count(); ++i) {
            const gmVariable shape = items->Get(i);
            if (shape.m_type != GM_TABLE) continue;
            auto* item = (gmTableObject*)GM_MOBJECT(machine, shape.m_value.m_ref);
            if ((int)fieldFloat(item, machine, "_hostShapeID", -1) != id) continue;
            item->Set(machine, "_hostBody", gmVariable(body));
            bindMethod(machine, item, "setIsSensor", gm_shapeSetIsSensor);
            bindMethod(machine, item, "isSensor", gm_bodyIsSensor);
            thread->Push(shape);
            return GM_OK;
        }
    }
    thread->PushNull();
    return GM_OK;
}

int GM_CDECL gm_entityFromShape(gmThread* a_thread) {
    gmMachine* machine = a_thread->GetMachine();
    gmTableObject* body = contactGroundBody(machine, (int)a_thread->ParamFloatOrInt(0, 0));
    if (body) a_thread->Push(body->Get(machine, "_hostEntity"));
    else a_thread->PushNull();
    return GM_OK;
}

int GM_CDECL gm_bodyFromShape(gmThread* a_thread) {
    gmTableObject* body = contactGroundBody(a_thread->GetMachine(), (int)a_thread->ParamFloatOrInt(0, 0));
    if (body) a_thread->PushTable(body);
    else a_thread->PushNull();
    return GM_OK;
}

int GM_CDECL gm_bodyById(gmThread* a_thread) {
    const int id = (int)a_thread->ParamFloatOrInt(0, -1);
    auto found = g_bodiesById.find(id);
    if (found != g_bodiesById.end() && found->second) a_thread->PushTable(found->second);
    else a_thread->PushNull();
    return GM_OK;
}

void bindPhysics(gmMachine* machine, gmTableObject* physics) {
    bindMethod(machine, physics, "createBody", gm_createBody);
    bindMethod(machine, physics, "getBody", gm_getBody);
    bindMethod(machine, physics, "removeBody", gm_removeBody);
    bindMethod(machine, physics, "getAABB", gm_getAABB);
    bindMethod(machine, physics, "getPos", gm_physicsGetPos);
    bindMethod(machine, physics, "setPos", gm_physicsSetPos);
    bindMethod(machine, physics, "setSpeed", gm_physicsSetSpeed);
    bindMethod(machine, physics, "getVel", gm_physicsGetVel);
    bindMethod(machine, physics, "setVel", gm_physicsSetVel);
    bindMethod(machine, physics, "getNumBodies", gm_physicsNumBodies);
    bindMethod(machine, physics, "getCollidingEntities", gm_collidingEntities);
    bindMethod(machine, physics, "getCollisionInfo", gm_getCollisionInfo);
    bindMethod(machine, physics, "setCollisionGroup", gm_physicsSetCollisionGroup);
    bindMethod(machine, physics, "raycast", gm_physicsRaycast);
}

enum class RaycastScope { World, Physics, Body };
int raycastQuery(gmThread* thread, RaycastScope scope, bool iterator);

int GM_CDECL gm_raycastOne(gmThread* a_thread) {
    return raycastQuery(a_thread, RaycastScope::World, false);
}

int GM_CDECL gm_raycast(gmThread* thread) {
    return raycastQuery(thread, RaycastScope::World, true);
}

int GM_CDECL gm_physicsRaycast(gmThread* thread) {
    return raycastQuery(thread, RaycastScope::Physics, false);
}

int GM_CDECL gm_bodyRaycast(gmThread* thread) {
    return raycastQuery(thread, RaycastScope::Body, false);
}

int GM_CDECL gm_getPhysicsData(gmThread* a_thread) {
    gmMachine* machine = a_thread->GetMachine();
    gmTableObject* self = thisTable(a_thread);
    if (self) {
        gmTableObject* behavior = behaviorForEntityShell(machine, self);
        if (behavior && behavior != self) self = behavior;
    }
    if (self) {
        gmVariable existing = self->Get(machine, "PhysicsData");
        if (existing.m_type == GM_TABLE) {
            auto* physics = (gmTableObject*)GM_MOBJECT(machine, existing.m_value.m_ref);
            bindPhysics(machine, physics);
            if (physics->Get(machine, "_hostOwner").m_type != GM_TABLE) physics->Set(machine, "_hostOwner", gmVariable(self));
            a_thread->Push(existing);
            return GM_OK;
        }
    }
    gmTableObject* physics = machine->AllocTableObject();
    bindPhysics(machine, physics);
    if (self) physics->Set(machine, "_hostOwner", gmVariable(self));
    gmVariable value(physics);
    if (self) self->Set(machine, "PhysicsData", value);
    a_thread->Push(value);
    return GM_OK;
}

int GM_CDECL gm_createEntity(gmThread* a_thread) {
    gmMachine* machine = a_thread->GetMachine();
    const char* type = a_thread->ParamString(0, "");
    if (!type || !type[0]) return GM_OK;
    gmVariable fnVar = machine->GetGlobals()->Get(machine, type);
    if (fnVar.m_type != GM_FUNCTION && g_vfs) {
        std::string path = type;
        for (char& c : path)
            if (c == '_') c = '/';
        path += ".gm";
        if (const auto text = g_vfs->readText(path)) machine->ExecuteString(text->c_str(), nullptr, true, path.c_str());
        fnVar = machine->GetGlobals()->Get(machine, type);
    }
    gmTableObject* entity = machine->AllocTableObject();
    entity->Set(machine, "name", gmVariable(machine->AllocStringObject(type)));
    bindEntityShell(machine, entity, type);
    gmVariable shell(entity);
    gmVariable behavior;
    behavior.Nullify();
    if (fnVar.m_type == GM_FUNCTION) {
        auto* fn = (gmFunctionObject*)GM_MOBJECT(machine, fnVar.m_value.m_ref);
        // Retail entity scripts use the same calling convention as processes: null self, entity table arg.
        if (callFunction(*machine, fn, gmVariable(GM_NULL, 0), &shell, 1, &behavior) != gmThread::KILLED) {
            a_thread->PushNull();
            return GM_OK;
        }
    }
    if (behavior.m_type != GM_TABLE) behavior = shell;
    if (behavior.m_type == GM_TABLE) {
        auto* bt = (gmTableObject*)GM_MOBJECT(machine, behavior.m_value.m_ref);
        if (bt->Get(machine, "Entity").m_type != GM_TABLE) bt->Set(machine, "Entity", shell);
        installEntityBehaviorMethods(machine, bt);
        bt->Set(machine, "_hostProc", gmVariable(machine->AllocStringObject(type)));
        bt->Set(machine, "_hostEnabled", gmVariable(1));
        gmVariable rootedAll = machine->GetGlobals()->Get(machine, "__ss_all");
        gmTableObject* all = nullptr;
        if (rootedAll.m_type == GM_TABLE) all = (gmTableObject*)GM_MOBJECT(machine, rootedAll.m_value.m_ref);
        else {
            all = machine->AllocTableObject();
            machine->GetGlobals()->Set(machine, "__ss_all", gmVariable(all));
        }
        all->Set(machine, all->Count(), behavior);
        entity->Set(machine, "_hostBehavior", behavior);
        {
            const gmVariable mainProc = levelMain(machine);
            if (mainProc.m_type == GM_TABLE) {
                bt->Set(machine, "gameProcess", mainProc);
                entity->Set(machine, "gameProcess", mainProc);
            }
        }
        installProcessMethods(*machine, behavior);
        callMethod(*machine, behavior, "constructor", nullptr, 0, nullptr);
        bt->Set(machine, "_hostCtorRan", gmVariable(1));
        ensureEntityHostDrawMethods(*machine, bt);
        bt->Set(machine, "_hostEntityReady", gmVariable(1));
        syncEntityShellFromBehavior(*machine, bt);
        bindEntityShellBehaviorForwarders(machine, entity);
        if (type && std::strstr(type, "Platformer_Player")) entity->Set(machine, "_hostInvisible", gmVariable(1));
    }
    a_thread->PushTable(entity);
    return GM_OK;
}

int GM_CDECL gm_setEnabled(gmThread* a_thread) {
    gmTableObject* self = thisTable(a_thread);
    if (self) {
        const gmVariable behavior = self->Get(a_thread->GetMachine(), "__behavior");
        if (behavior.m_type == GM_TABLE) self = (gmTableObject*)GM_MOBJECT(a_thread->GetMachine(), behavior.m_value.m_ref);
    }
    if (self) {
        gmMachine* machine = a_thread->GetMachine();
        const gmVariable enabled(a_thread->ParamFloatOrInt(0, 1) != 0 ? 1 : 0);
        self->Set(machine, "_hostEnabled", enabled);
        if (auto* behavior = behaviorForEntityShell(machine, self)) behavior->Set(machine, "_hostEnabled", enabled);
    }
    return GM_OK;
}

int GM_CDECL gm_isEnabled(gmThread* a_thread) {
    gmTableObject* self = thisTable(a_thread);
    if (self) {
        const gmVariable behavior = self->Get(a_thread->GetMachine(), "__behavior");
        if (behavior.m_type == GM_TABLE) self = (gmTableObject*)GM_MOBJECT(a_thread->GetMachine(), behavior.m_value.m_ref);
    }
    int on = 0;
    if (self) {
        const gmVariable flag = self->Get(a_thread->GetMachine(), "_hostEnabled");
        if (flag.m_type == GM_INT) on = flag.m_value.m_int;
        else if (flag.m_type == GM_FLOAT) on = flag.m_value.m_float != 0.0f;
    }
    a_thread->PushInt(on);
    return GM_OK;
}

int GM_CDECL gm_setAsPauseProcess(gmThread* thread) {
    gmTableObject* process = behaviorForEntityShell(thread->GetMachine(), thread->ParamTable(1));
    if (process)
        process->Set(thread->GetMachine(), "_hostPauseProcess", gmVariable(thread->ParamFloatOrInt(0, 0) != 0 ? 1 : 0));
    return GM_OK;
}

int GM_CDECL gm_isPaused(gmThread* thread) {
    thread->PushInt(pauseProcessIndex(thread->GetMachine()) >= 0 ? 1 : 0);
    return GM_OK;
}

int GM_CDECL gm_setIsInvisible(gmThread* a_thread) {
    gmTableObject* self = thisTable(a_thread);
    if (self)
        self->Set(a_thread->GetMachine(), "_hostInvisible", gmVariable(a_thread->ParamFloatOrInt(0, 0.0f) != 0.0f ? 1 : 0));
    return GM_OK;
}

int GM_CDECL gm_isInvisible(gmThread* a_thread) {
    gmTableObject* self = thisTable(a_thread);
    int invisible = 0;
    if (self) {
        const gmVariable flag = self->Get(a_thread->GetMachine(), "_hostInvisible");
        if (flag.m_type == GM_INT) invisible = flag.m_value.m_int;
        else if (flag.m_type == GM_FLOAT) invisible = flag.m_value.m_float != 0.0f;
    }
    a_thread->PushInt(invisible);
    return GM_OK;
}

int GM_CDECL gm_entityCppRebirth(gmThread*) { return GM_OK; }

int GM_CDECL gm_entityIsPlayer(gmThread* a_thread) {
    gmTableObject* self = thisTable(a_thread);
    int player = 0;
    if (self) {
        gmMachine* machine = a_thread->GetMachine();
        gmVariable type = self->Get(machine, "_hostEntType");
        if (type.m_type != GM_STRING) type = self->Get(machine, "name");
        if (type.m_type == GM_STRING) {
            const char* text = ((gmStringObject*)GM_MOBJECT(machine, type.m_value.m_ref))->GetString();
            if (text) {
                if (!std::strcmp(text, "Platformer_Player")) player = 1;
                else {
                    const size_t len = std::strlen(text);
                    if (len > 7 && !std::strcmp(text + len - 7, "_Player")) player = 1;
                }
            }
        }
    }
    a_thread->PushInt(player);
    return GM_OK;
}

void installExtentGetters(gmMachine* machine, gmTableObject* table, gmCFunction fn) {
    const char* fields[] = {"minCX", "maxCX", "minCY", "maxCY"};
    const char* getters[] = {"getMinCX", "getMaxCX", "getMinCY", "getMaxCY"};
    for (int i = 0; i < 4; ++i) {
        if (table->Get(machine, getters[i]).m_type == GM_FUNCTION) continue;
        gmFunctionObject* extentFn = machine->AllocFunctionObject(fn);
        extentFn->m_cUserData = (void*)fields[i];
        table->Set(machine, getters[i], gmVariable(extentFn));
    }
}

float audibilityOf(gmMachine* machine, gmTableObject* self) {
    if (!self) return 1.0f;
    gmVariable result;
    result.Nullify();
    if (failed(callMethod(*machine, gmVariable(self), "getAudibilityPerc", nullptr, 0, &result))) return 1.0f;
    if (result.m_type == GM_FLOAT) return result.m_value.m_float;
    if (result.m_type == GM_INT) return (float)result.m_value.m_int;
    return 1.0f;
}

int GM_CDECL gm_playSoundWithMixer(gmThread* a_thread) {
    gmTableObject* self = thisTable(a_thread);
    std::string path;
    for (int i = 0; i < a_thread->GetNumParams(); ++i) {
        if (a_thread->Param(i).m_type != GM_STRING) continue;
        path = a_thread->ParamString(i, "");
        if (!path.empty()) break;
    }
    double note = 60.0;
    if (a_thread->GetNumParams() > 2) note = a_thread->ParamFloatOrInt(2, 60.0f);
    const bool muted = a_thread->GetNumParams() > 3 && varTruthy(a_thread->Param(3));
    float vol = a_thread->GetNumParams() > 4 ? a_thread->ParamFloatOrInt(4, 1.0f) : 1.0f;
    const float aud = audibilityOf(a_thread->GetMachine(), self);
    if (muted || aud <= 0.0f) vol = 0.0f;
    else vol *= aud;
    a_thread->PushInt(playSampleFile(path, note, vol, 0.0f));
    return GM_OK;
}

int GM_CDECL gm_playInstrumentWithMixer(gmThread* a_thread) {
    gmMachine* machine = a_thread->GetMachine();
    gmTableObject* self = thisTable(a_thread);
    if (a_thread->GetNumParams() < 3 || a_thread->Param(1).m_type != GM_TABLE) {
        a_thread->PushInt(0);
        return GM_OK;
    }
    const float requested = a_thread->ParamFloatOrInt(2, 60.0f);
    float vol = a_thread->ParamFloatOrInt(3, 1.0f);
    const bool muted = a_thread->GetNumParams() > 4 && varTruthy(a_thread->Param(4));
    if (a_thread->GetNumParams() > 5) vol *= a_thread->ParamFloatOrInt(5, 1.0f);
    const float aud = audibilityOf(machine, self);
    if (aud <= 0.0f) {
        a_thread->PushInt(0);
        return GM_OK;
    }
    gmVariable noteArg(requested);
    gmVariable info;
    info.Nullify();
    gmVariable inst(a_thread->Param(1));
    if (failed(callMethod(*machine, inst, "getSampleInfo", &noteArg, 1, &info)) || info.m_type != GM_TABLE) {
        a_thread->PushInt(0);
        return GM_OK;
    }
    auto* table = (gmTableObject*)GM_MOBJECT(machine, info.m_value.m_ref);
    gmVariable sound = table->Get(machine, "sound");
    std::string path;
    if (sound.m_type == GM_STRING) path = ((gmStringObject*)GM_MOBJECT(machine, sound.m_value.m_ref))->GetString();
    float playback = requested;
    gmVariable pitched = table->Get(machine, "note");
    if (pitched.m_type == GM_FLOAT) playback = pitched.m_value.m_float;
    else if (pitched.m_type == GM_INT) playback = (float)pitched.m_value.m_int;
    if (muted) vol = 0.0f;
    else vol *= aud;
    const int voice = playSampleFile(path, playback, vol, 0.0f);
    gmTableObject* behavior = behaviorForEntityShell(machine, self);
    if (voice && vol > 0 && fieldFloat(behavior ? behavior : self, machine, "got", 0) != 0) ++g_noteMusicPlays;
    a_thread->PushInt(voice);
    return GM_OK;
}

int GM_CDECL gm_audioPlay(gmThread* a_thread) {
    const char* path = a_thread->ParamString(0, "");
    double note = a_thread->GetNumParams() > 1 ? a_thread->ParamFloatOrInt(1, 60.0f) : 60.0;
    float pan = 0.0f;
    float vol = 1.0f;
    float gateMs = 0;
    if (a_thread->GetNumParams() >= 4) {
        gateMs = a_thread->ParamFloatOrInt(2, 0.0f);
        pan = a_thread->ParamFloatOrInt(3, 0.0f);
        vol = a_thread->ParamFloatOrInt(4, 1.0f);
    } else if (a_thread->GetNumParams() == 3) {
        vol = a_thread->ParamFloatOrInt(2, 1.0f);
    }
    a_thread->PushInt(playSampleFile(path ? path : "", note, vol, pan, gateMs));
    return GM_OK;
}

int GM_CDECL gm_audioLoad(gmThread* a_thread) {
    const char* path = a_thread->ParamString(0, "");
    a_thread->PushInt(path && path[0] && !loadSampleFile(path).mono.empty() ? 1 : 0);
    return GM_OK;
}

int GM_CDECL gm_audioVoiceValid(gmThread* a_thread) {
    a_thread->PushInt(g_audio.alive((int)a_thread->ParamFloatOrInt(0, 0.0f)) ? 1 : 0);
    return GM_OK;
}

int GM_CDECL gm_audioAllVoices(gmThread* thread) {
    gmMachine* machine = thread->GetMachine();
    auto* items = machine->AllocTableObject();
    for (int id : g_audio.activeVoices()) items->Set(machine, items->Count(), gmVariable(id));
    auto* iterator = machine->AllocTableObject();
    iterator->Set(machine, "_hostItems", gmVariable(items));
    iterator->Set(machine, "_hostIdx", gmVariable(0));
    bindMethod(machine, iterator, "isValid", gm_iterValid);
    bindMethod(machine, iterator, "goToNext", gm_iterNext);
    bindMethod(machine, iterator, "get", gm_iterGet);
    thread->PushTable(iterator);
    return GM_OK;
}

int GM_CDECL gm_audioVoicePaused(gmThread* thread) {
    thread->PushInt(g_audio.isPaused((int)thread->ParamFloatOrInt(0, 0)) ? 1 : 0);
    return GM_OK;
}

int GM_CDECL gm_audioSetPaused(gmThread* thread) {
    g_audio.setPaused((int)thread->ParamFloatOrInt(0, 0), thread->ParamFloatOrInt(1, 0) != 0);
    return GM_OK;
}

int GM_CDECL gm_audioStop(gmThread* a_thread) {
    g_audio.stop((int)a_thread->ParamFloatOrInt(0, 0.0f));
    return GM_OK;
}

int GM_CDECL gm_audioStopAll(gmThread*) {
    g_audio.stopAll();
    return GM_OK;
}

int GM_CDECL gm_audioGetMaster(gmThread* a_thread) {
    a_thread->PushFloat(g_masterVolume);
    return GM_OK;
}

int GM_CDECL gm_audioSoundLength(gmThread* a_thread) {
    const char* path = a_thread->ParamString(0, "");
    const std::string resolved = resolveAssetPath(path ? path : "");
    auto found = g_samples.find(resolved);
    if (found == g_samples.end()) {
        Sample decoded;
        if (g_vfs) {
            const auto bytes = g_vfs->read(resolved);
            if (bytes) decoded = g_audio.decode(bytes->data(), bytes->size());
        }
        found = g_samples.emplace(resolved, std::move(decoded)).first;
    }
    const Sample& sample = found->second;
    const float ms = sample.rate > 0 ? (float)sample.mono.size() * 1000.0f / (float)sample.rate : 0.0f;
    a_thread->PushFloat(ms);
    return GM_OK;
}

int GM_CDECL gm_audioSetVolume(gmThread* a_thread) {
    g_audio.setVolume((int)a_thread->ParamFloatOrInt(0, 0.0f), a_thread->ParamFloatOrInt(1, 1.0f));
    return GM_OK;
}

int GM_CDECL gm_audioSetPosition(gmThread* a_thread) {
    g_audio.setPosition((int)a_thread->ParamFloatOrInt(0, 0.0f), a_thread->ParamFloatOrInt(1, 0.0f));
    return GM_OK;
}

int GM_CDECL gm_audioSetLoopCount(gmThread* a_thread) {
    const int count = (int)a_thread->ParamFloatOrInt(1, 0.0f);
    g_audio.setLoopCount((int)a_thread->ParamFloatOrInt(0, 0.0f), count);
    return GM_OK;
}

int GM_CDECL gm_audioSetSpeed(gmThread* a_thread) {
    const float ratio = a_thread->ParamFloatOrInt(1, 1.0f);
    if (ratio > 0.01f) {
        const double note = 60.0 + 12.0 * std::log(ratio) / std::log(2.0);
        g_audio.setPitch((int)a_thread->ParamFloatOrInt(0, 0.0f), note);
    }
    return GM_OK;
}

int GM_CDECL gm_mixerMaxVol(gmThread* a_thread) {
    gmTableObject* self = thisTable(a_thread);
    a_thread->PushFloat(self ? fieldFloat(self, a_thread->GetMachine(), "maxVol", 1.0f) : 1.0f);
    return GM_OK;
}

int GM_CDECL gm_mixerMinVol(gmThread* a_thread) {
    gmTableObject* self = thisTable(a_thread);
    a_thread->PushFloat(self ? fieldFloat(self, a_thread->GetMachine(), "minVol", 1.0f) : 1.0f);
    return GM_OK;
}

int GM_CDECL gm_mixerMaxPan(gmThread* a_thread) {
    gmTableObject* self = thisTable(a_thread);
    a_thread->PushFloat(self ? fieldFloat(self, a_thread->GetMachine(), "maxPan", 0.0f) : 0.0f);
    return GM_OK;
}

int GM_CDECL gm_mixerMinPan(gmThread* a_thread) {
    gmTableObject* self = thisTable(a_thread);
    a_thread->PushFloat(self ? fieldFloat(self, a_thread->GetMachine(), "minPan", 0.0f) : 0.0f);
    return GM_OK;
}

int GM_CDECL gm_mixerGateSteps(gmThread* a_thread) {
    gmTableObject* self = thisTable(a_thread);
    a_thread->PushFloat(self ? fieldFloat(self, a_thread->GetMachine(), "gateSteps", 0.0f) : 0.0f);
    return GM_OK;
}

void bindMixerChannel(gmMachine* machine, gmTableObject* channel) {
    bindMethod(machine, channel, "getMaxVol", gm_mixerMaxVol);
    bindMethod(machine, channel, "getMinVol", gm_mixerMinVol);
    bindMethod(machine, channel, "getMaxPan", gm_mixerMaxPan);
    bindMethod(machine, channel, "getMinPan", gm_mixerMinPan);
    bindMethod(machine, channel, "getGateSteps", gm_mixerGateSteps);
    bindMethod(machine, channel, "getGateStepsRand", gm_mixerGateSteps);
}

int GM_CDECL gm_getMixerParams(gmThread* a_thread) {
    gmMachine* machine = a_thread->GetMachine();
    gmTableObject* self = thisTable(a_thread);
    const int id = (int)a_thread->ParamFloatOrInt(0, 0.0f);
    gmVariable rooted = machine->GetGlobals()->Get(machine, "Platformer_Mixer_MixerData");
    gmTableObject* all = rooted.m_type == GM_TABLE ? (gmTableObject*)GM_MOBJECT(machine, rooted.m_value.m_ref) : machine->AllocTableObject();
    if (rooted.m_type != GM_TABLE) machine->GetGlobals()->Set(machine, "Platformer_Mixer_MixerData", gmVariable(all));
    const char* ename = "entity";
    if (self) {
        gmVariable named = self->Get(machine, "mixerName");
        if (named.m_type != GM_STRING) named = self->Get(machine, "_hostProc");
        if (named.m_type == GM_STRING) ename = ((gmStringObject*)GM_MOBJECT(machine, named.m_value.m_ref))->GetString();
    }
    gmVariable bucketVar = all->Get(machine, ename);
    gmTableObject* bucket = bucketVar.m_type == GM_TABLE ? (gmTableObject*)GM_MOBJECT(machine, bucketVar.m_value.m_ref) : machine->AllocTableObject();
    if (bucketVar.m_type != GM_TABLE) all->Set(machine, ename, gmVariable(bucket));
    gmVariable channelVar = bucket->Get(id);
    gmTableObject* channel = channelVar.m_type == GM_TABLE ? (gmTableObject*)GM_MOBJECT(machine, channelVar.m_value.m_ref) : nullptr;
    if (!channel) {
        channel = machine->AllocTableObject();
        channel->Set(machine, "name", gmVariable(id));
        channel->Set(machine, "minVol", gmVariable(1.0f));
        channel->Set(machine, "maxVol", gmVariable(1.0f));
        channel->Set(machine, "minPan", gmVariable(0.0f));
        channel->Set(machine, "maxPan", gmVariable(0.0f));
        channel->Set(machine, "gateSteps", gmVariable(0.0f));
        channel->Set(machine, "gateStepsRand", gmVariable(0.0f));
        bucket->Set(machine, id, gmVariable(channel));
    }
    if (channel->Get(machine, "getMaxVol").m_type != GM_FUNCTION) bindMixerChannel(machine, channel);
    a_thread->PushTable(channel);
    return GM_OK;
}

int GM_CDECL gm_notifyEvent(gmThread* a_thread) {
    gmMachine* machine = a_thread->GetMachine();
    gmVariable main = levelMain(machine);
    if (main.m_type != GM_TABLE) return GM_OK;
    const int count = a_thread->GetNumParams();
    std::vector<gmVariable> args((size_t)count);
    for (int i = 0; i < count; ++i) args[(size_t)i] = a_thread->Param(i);
    if (failed(callMethod(*machine, main, "notifyEvent", args.empty() ? nullptr : args.data(), count, nullptr))) dumpLog(*machine);
    return GM_OK;
}

void installEntityBehaviorMethods(gmMachine* machine, gmTableObject* behavior) {
    if (!behavior) return;
    installMethod(machine, behavior, "isEditable", gm_entityIsEditable);
    installMethod(machine, behavior, "setIsEditable", gm_entitySetEditable);
    installMethod(machine, behavior, "getCurrentScreenX", gm_entityCurrentScreenX);
    installMethod(machine, behavior, "getCurrentScreenY", gm_entityCurrentScreenY);
    installMethod(machine, behavior, "isOnCurrentScreen", gm_entityIsOnCurrentScreen);
    installMethod(machine, behavior, "getPhysicsData", gm_getPhysicsData);
    installMethod(machine, behavior, "getVectorToNormalized", gm_entityVectorToNormalized);
    installMethod(machine, behavior, "getMixerParams", gm_getMixerParams);
    installMethod(machine, behavior, "playSoundWithMixer", gm_playSoundWithMixer);
    installMethod(machine, behavior, "playInstrumentWithMixer", gm_playInstrumentWithMixer);
    installExtentGetters(machine, behavior, gm_extent);
    installMethod(machine, behavior, "getNumOffScreensAudible", gm_numOffScreensAudible);
    installMethod(machine, behavior, "setNumOffScreensAudible", gm_setNumOffScreensAudible);
    installMethod(machine, behavior, "getAudibilityPerc", gm_audibility);
    installMethod(machine, behavior, "is_getAudibilityPerc_neverOnScreen", gm_audibilityNeverOnScreen);
    installMethod(machine, behavior, "set_getAudibilityPerc_neverOnScreen", gm_audibilityNeverOnScreen);
    installMethod(machine, behavior, "forceAudibilityRecalc", gm_entityNop);
    installMethod(machine, behavior, "isGetting", gm_noteIsGetting);
    installMethod(machine, behavior, "recordScreenExtents", gm_recordScreenExtents);
    installMethod(machine, behavior, "initializeScreenExtents", gm_initScreenExtents);
    installMethod(machine, behavior, "getTypeName", gm_entityInstanceGetTypeName);
    installMethod(machine, behavior, "getType", gm_entityInstanceGetType);
    installMethod(machine, behavior, "getObjectID", gm_getObjectID);
    installMethod(machine, behavior, "addTelescope", gm_addTelescope);
    installMethod(machine, behavior, "clearTelescopes", gm_clearTelescopes);
    installMethod(machine, behavior, "tagForDeletion", gm_tagForDeletion);
}

void bindEntityShell(gmMachine* machine, gmTableObject* entity, const char* typeName) {
    if (typeName && typeName[0]) entity->Set(machine, "_hostEntType", gmVariable(machine->AllocStringObject(typeName)));
    installMethod(machine, entity, "isEditable", gm_entityIsEditable);
    installMethod(machine, entity, "setIsEditable", gm_entitySetEditable);
    installMethod(machine, entity, "getPhysicsData", gm_getPhysicsData);
    installMethod(machine, entity, "getVectorToNormalized", gm_entityVectorToNormalized);
    installMethod(machine, entity, "getCurrentScreenX", gm_entityCurrentScreenX);
    installMethod(machine, entity, "getCurrentScreenY", gm_entityCurrentScreenY);
    installMethod(machine, entity, "loadAnimation", gm_loadAnimation);
    installExtentGetters(machine, entity, gm_entityExtentShell);
    installMethod(machine, entity, "getNumOffScreensAudible", gm_numOffScreensAudible);
    installMethod(machine, entity, "setNumOffScreensAudible", gm_setNumOffScreensAudible);
    installMethod(machine, entity, "is_getAudibilityPerc_neverOnScreen", gm_audibilityNeverOnScreen);
    installMethod(machine, entity, "set_getAudibilityPerc_neverOnScreen", gm_audibilityNeverOnScreen);
    installMethod(machine, entity, "forceAudibilityRecalc", gm_entityNop);
    installMethod(machine, entity, "isGetting", gm_noteIsGetting);
    installMethod(machine, entity, "getTypeName", gm_entityShellGetTypeName);
    installMethod(machine, entity, "getType", gm_entityInstanceGetType);
    installMethod(machine, entity, "getObjectID", gm_getObjectID);
    installMethod(machine, entity, "isGround", gm_entityIsGround);
    installMethod(machine, entity, "isOnCurrentScreen", gm_entityIsOnCurrentScreen);
    installMethod(machine, entity, "onEnable", gm_entityNop);
    installMethod(machine, entity, "onDisable", gm_entityNop);
    installMethod(machine, entity, "setUIDData", gm_entityNop);
    installMethod(machine, entity, "setIsInvisible", gm_setIsInvisible);
    installMethod(machine, entity, "isInvisible", gm_isInvisible);
    installMethod(machine, entity, "setIsAutoRemove", gm_dlNop);
    installMethod(machine, entity, "setIsAutoRemoveStranded", gm_dlNop);
    installMethod(machine, entity, "isPlayer", gm_entityIsPlayer);
    installMethod(machine, entity, "cppRebirth", gm_entityCppRebirth);
    installMethod(machine, entity, "addTelescope", gm_addTelescope);
    installMethod(machine, entity, "clearTelescopes", gm_clearTelescopes);
    installMethod(machine, entity, "tagForDeletion", gm_tagForDeletion);
}

void installMethod(gmMachine* machine, gmTableObject* table, const char* name, gmCFunction fn) {
    if (table->Get(machine, name).m_type == GM_FUNCTION) return;
    bindMethod(machine, table, name, fn);
}

int GM_CDECL gm_processTerminate(gmThread* a_thread);
int GM_CDECL gm_processInputFocus(gmThread* a_thread);

gmTableObject* scaleNoteList(gmMachine* machine, gmTableObject* self) {
    if (!self) return nullptr;
    const gmVariable scales = self->Get(machine, "scaleList");
    if (scales.m_type != GM_TABLE) return nullptr;
    const gmVariable scale = ((gmTableObject*)GM_MOBJECT(machine, scales.m_value.m_ref))->Get(
        gmVariable((int)fieldFloat(self, machine, "currentScaleIndex", 0)));
    if (scale.m_type != GM_TABLE) return nullptr;
    const gmVariable notes = ((gmTableObject*)GM_MOBJECT(machine, scale.m_value.m_ref))->Get(machine, "noteList");
    return notes.m_type == GM_TABLE ? (gmTableObject*)GM_MOBJECT(machine, notes.m_value.m_ref) : nullptr;
}

int scaleNoteIndex(gmThread* thread, int count) {
    gmMachine* machine = thread->GetMachine();
    const float step = fieldFloat(machine->GetGlobals(), machine, "SW", 39.0365f / 64.0f);
    const float screenHeight = step * 36.0f;
    const float pitchHeight = step * 4.0f;
    const float y = fieldFloat(thread->ParamTable(0), machine, "y", 0);
    float localY = std::fmod(y, screenHeight);
    if (localY < 0) localY += screenHeight;
    // Retail shares the bottom two rows, then advances one scale degree per cell.
    const int row = (int)(localY / pitchHeight);
    const int offset = (int)thread->ParamFloatOrInt(1, 0);
    return std::max(0, row + offset - 1) % count;
}

int GM_CDECL gm_scaleNoteIndex(gmThread* a_thread) {
    auto* notes = scaleNoteList(a_thread->GetMachine(), thisTable(a_thread));
    if (!notes || notes->Count() == 0) return GM_EXCEPTION;
    a_thread->PushInt(scaleNoteIndex(a_thread, notes->Count()));
    return GM_OK;
}

int GM_CDECL gm_scaleNote(gmThread* a_thread) {
    gmMachine* machine = a_thread->GetMachine();
    auto* self = thisTable(a_thread);
    auto* notes = scaleNoteList(machine, self);
    if (!notes || notes->Count() == 0) return GM_EXCEPTION;
    const gmVariable note = notes->Get(gmVariable(scaleNoteIndex(a_thread, notes->Count())));
    const float pitch = note.m_type == GM_INT ? (float)note.m_value.m_int : note.m_value.m_float;
    a_thread->PushFloat(pitch + fieldFloat(self, machine, "transposeValue", 0));
    return GM_OK;
}

int GM_CDECL gm_scaleProperty(gmThread* a_thread) {
    auto* self = thisTable(a_thread);
    if (!self) return GM_EXCEPTION;
    gmMachine* machine = a_thread->GetMachine();
    const gmVariable* fnVar = a_thread->GetFunction();
    auto* fn = (gmFunctionObject*)GM_MOBJECT(machine, fnVar->m_value.m_ref);
    const char* field = (const char*)fn->m_cUserData;
    if (a_thread->GetNumParams() > 0) self->Set(machine, field, gmVariable((int)a_thread->ParamFloatOrInt(0, 0)));
    else a_thread->PushInt((int)fieldFloat(self, machine, field, 0));
    return GM_OK;
}

void installProcessMethods(gmMachine& machine, const gmVariable& self) {
    if (self.m_type != GM_TABLE) return;
    auto* table = (gmTableObject*)GM_MOBJECT(&machine, self.m_value.m_ref);
    installMethod(&machine, table, "setupPreDrawList", gm_setupDrawList);
    installMethod(&machine, table, "setupPostDrawList", gm_setupDrawList);
    installMethod(&machine, table, "setupDrawList", gm_setupDrawList);
    installMethod(&machine, table, "setupStaticDrawList", gm_setupStaticDrawList);
    installMethod(&machine, table, "initRenderStuff", gm_dlNop);
    installMethod(&machine, table, "killRenderStuff", gm_dlNop);
    installMethod(&machine, table, "loadAnimation", gm_loadAnimation);
    installMethod(&machine, table, "setIsUpdatesEntities", gm_dlNop);
    installMethod(&machine, table, "setFileArea", gm_dlNop);
    installMethod(&machine, table, "stopFades", gm_dlNop);
    installMethod(&machine, table, "terminate", gm_processTerminate);
    installMethod(&machine, table, "setIsStealsInputFocus", gm_processInputFocus);
    installMethod(&machine, table, "isInited", gm_isInited);
    installMethod(&machine, table, "getScreenWidth", gm_screenWidth);
    installMethod(&machine, table, "getScreenHeight", gm_screenHeight);
    installMethod(&machine, table, "getNumCellsX", gm_numCellsX);
    installMethod(&machine, table, "getNumCellsY", gm_numCellsY);
    installMethod(&machine, table, "getCurrentScreenX", gm_getCurrentScreenX);
    installMethod(&machine, table, "getCurrentScreenY", gm_getCurrentScreenY);
    installMethod(&machine, table, "setCurrentScreenX", gm_setCurrentScreenX);
    installMethod(&machine, table, "setCurrentScreenY", gm_setCurrentScreenY);
    installMethod(&machine, table, "getDescriptionBits", gm_getDescriptionBits);
    installMethod(&machine, table, "setDescriptionBits", gm_setDescriptionBits);
    installMethod(&machine, table, "getScreenX", gm_getScreenX);
    installMethod(&machine, table, "getScreenY", gm_getScreenY);
    installMethod(&machine, table, "getObjectID", gm_getObjectID);
    installMethod(&machine, table, "getType", gm_getType);
    installMethod(&machine, table, "getTypeName", gm_getType);
    installMethod(&machine, table, "setIsEnabled", gm_setEnabled);
    installMethod(&machine, table, "isEnabled", gm_isEnabled);
    const char* extents[] = {"minCX", "maxCX", "minCY", "maxCY"};
    const char* getters[] = {"getMinCX", "getMaxCX", "getMinCY", "getMaxCY"};
    for (int i = 0; i < 4; ++i) {
        if (table->Get(&machine, getters[i]).m_type == GM_FUNCTION) continue;
        gmFunctionObject* fn = machine.AllocFunctionObject(gm_extent);
        fn->m_cUserData = (void*)extents[i];
        table->Set(&machine, getters[i], gmVariable(fn));
    }
    if (table->Get(&machine, "testDraw").m_type == GM_FUNCTION) installMethod(&machine, table, "testfn", gm_playerTestFn);
    const gmVariable processName = table->Get(&machine, "_hostProc");
    if (processName.m_type == GM_STRING &&
        std::strcmp(((gmStringObject*)GM_MOBJECT(&machine, processName.m_value.m_ref))->GetString(), "Platformer_ScaleOfTheWorld") == 0) {
        installMethod(&machine, table, "getNoteIndexWithPositionAndOffset", gm_scaleNoteIndex);
        installMethod(&machine, table, "getNoteWithPositionAndOffset", gm_scaleNote);
        const char* methods[] = {"getScaleIndex", "setScaleIndex", "getTranspose", "setTranspose"};
        const char* fields[] = {"currentScaleIndex", "currentScaleIndex", "transposeValue", "transposeValue"};
        for (int i = 0; i < 4; ++i) {
            if (table->Get(&machine, methods[i]).m_type == GM_FUNCTION) continue;
            auto* fn = machine.AllocFunctionObject(gm_scaleProperty);
            fn->m_cUserData = (void*)fields[i];
            table->Set(&machine, methods[i], gmVariable(fn));
        }
    }
}

int GM_CDECL gm_runProcess(gmThread* a_thread) {
    gmVariable started = startProcess(*a_thread->GetMachine(), a_thread->ParamString(0, ""), false);
    if (started.m_type == GM_TABLE) a_thread->Push(started);
    return GM_OK;
}

int GM_CDECL gm_startNewProcessList(gmThread* a_thread) {
    gmVariable started = startProcess(*a_thread->GetMachine(), a_thread->ParamString(0, ""), true);
    if (started.m_type == GM_TABLE) a_thread->Push(started);
    return GM_OK;
}

int GM_CDECL gm_getProcessByIndex(gmThread* a_thread) {
    const int i = (int)a_thread->ParamFloatOrInt(0, 0.0f);
    if (i >= 0 && i < (int)g_processStack.size()) a_thread->Push(g_processStack[(size_t)i]);
    return GM_OK;
}

int GM_CDECL gm_isProcessRunning(gmThread* a_thread) {
    gmMachine* machine = a_thread->GetMachine();
    const char* name = a_thread->ParamString(0, "");
    int running = 0;
    if (name && name[0]) {
        const gmVariable rooted = machine->GetGlobals()->Get(machine, "__ss_procs");
        if (rooted.m_type == GM_TABLE) {
            auto* procs = (gmTableObject*)GM_MOBJECT(machine, rooted.m_value.m_ref);
            if (procs->Get(machine, name).m_type == GM_TABLE) running = 1;
        }
    }
    a_thread->PushInt(running);
    return GM_OK;
}

int GM_CDECL gm_getEntityUpdateProcess(gmThread* a_thread) {
    gmMachine* machine = a_thread->GetMachine();
    gmVariable active = machine->GetGlobals()->Get(machine, "__ss_active");
    if (active.m_type == GM_NULL) active = machine->GetGlobals()->Get(machine, "__ss_boot");
    if (active.m_type != GM_NULL) a_thread->Push(active);
    return GM_OK;
}

int GM_CDECL gm_processTerminate(gmThread* a_thread) {
    gmMachine* machine = a_thread->GetMachine();
    gmTableObject* self = thisTable(a_thread);
    if (!self) return GM_OK;
    const gmVariable behavior = self->Get(machine, "__behavior");
    if (behavior.m_type == GM_TABLE) self = (gmTableObject*)GM_MOBJECT(machine, behavior.m_value.m_ref);
    self->Set(machine, "_hostTerminated", gmVariable(1));
    return GM_OK;
}

int GM_CDECL gm_processInputFocus(gmThread* a_thread) {
    gmMachine* machine = a_thread->GetMachine();
    gmTableObject* self = thisTable(a_thread);
    if (!self) return GM_OK;
    const gmVariable behavior = self->Get(machine, "__behavior");
    if (behavior.m_type == GM_TABLE) self = (gmTableObject*)GM_MOBJECT(machine, behavior.m_value.m_ref);
    self->Set(machine, "_hostStealsInputFocus", gmVariable((int)a_thread->ParamFloatOrInt(0, 0)));
    return GM_OK;
}

int GM_CDECL gm_getProcess(gmThread* a_thread) {
    gmMachine* machine = a_thread->GetMachine();
    if (a_thread->GetNumParams() > 0 && a_thread->ParamType(0) != GM_STRING) {
        const int id = (int)a_thread->ParamFloatOrInt(0, -1.0f);
        auto matches = [&](const gmVariable& value) {
            if (value.m_type != GM_TABLE) return false;
            auto* table = (gmTableObject*)GM_MOBJECT(machine, value.m_value.m_ref);
            const gmVariable oid = table->Get(machine, "objectID");
            if (oid.m_type == GM_INT && oid.m_value.m_int == id) return true;
            const gmVariable process = table->Get(machine, "Process");
            if (process.m_type != GM_TABLE) return false;
            const gmVariable shellId = ((gmTableObject*)GM_MOBJECT(machine, process.m_value.m_ref))->Get(machine, "objectID");
            return shellId.m_type == GM_INT && shellId.m_value.m_int == id;
        };
        for (const gmVariable& value : g_processStack) {
            if (!matches(value)) continue;
            a_thread->Push(value);
            return GM_OK;
        }
        const char* roots[] = {"__ss_active", "__ss_boot"};
        for (const char* key : roots) {
            const gmVariable value = machine->GetGlobals()->Get(machine, key);
            if (!matches(value)) continue;
            a_thread->Push(value);
            return GM_OK;
        }
    }
    gmVariable rooted = machine->GetGlobals()->Get(machine, "__ss_procs");
    if (rooted.m_type != GM_TABLE) return GM_OK;
    auto* procs = (gmTableObject*)GM_MOBJECT(machine, rooted.m_value.m_ref);
    gmVariable found = procs->Get(machine, a_thread->ParamString(0, ""));
    if (found.m_type != GM_NULL) a_thread->Push(found);
    return GM_OK;
}

int GM_CDECL gm_loadXml(gmThread* a_thread) {
    gmMachine* machine = a_thread->GetMachine();
    const char* path = a_thread->ParamString(0, "");
    if (!g_vfs) {
        a_thread->Push(gmVariable(GM_NULL, 0));
        return GM_OK;
    }
    const auto text = g_vfs->readText(path);
    if (!text || text->empty()) {
        machine->GetLog().LogEntry("missing xml %s", path);
        a_thread->Push(gmVariable(GM_NULL, 0));
        return GM_OK;
    }
    XmlP parser{*text, 0};
    a_thread->PushTable(parseXmlChildren(machine, parser));
    return GM_OK;
}

gmTableObject* thisTable(gmThread* a_thread) {
    const gmVariable* self = a_thread->GetThis();
    if (!self || self->m_type != GM_TABLE) return nullptr;
    return (gmTableObject*)GM_MOBJECT(a_thread->GetMachine(), self->m_value.m_ref);
}

gmTableObject* itemsTable(gmThread* a_thread, gmTableObject* self) {
    gmMachine* machine = a_thread->GetMachine();
    gmVariable items = self->Get(machine, "items");
    if (items.m_type == GM_TABLE) return (gmTableObject*)GM_MOBJECT(machine, items.m_value.m_ref);
    gmTableObject* created = machine->AllocTableObject();
    self->Set(machine, "items", gmVariable(created));
    return created;
}

void appendItem(gmThread* a_thread, gmTableObject* self, gmTableObject* item) {
    gmTableObject* items = itemsTable(a_thread, self);
    items->Set(a_thread->GetMachine(), items->Count(), gmVariable(item));
}

void bindMethod(gmMachine* machine, gmTableObject* table, const char* name, gmCFunction fn) {
    gmFunctionObject* func = machine->AllocFunctionObject(fn);
    table->Set(machine, name, gmVariable(func));
}

int GM_CDECL gm_shapeReset(gmThread* a_thread) {
    gmTableObject* self = thisTable(a_thread);
    if (!self) return GM_OK;
    gmMachine* machine = a_thread->GetMachine();
    self->Set(machine, "items", gmVariable(machine->AllocTableObject()));
    self->Set(machine, "sensor", gmVariable(0));
    self->Set(machine, "mass", gmVariable(1.0f));
    self->Set(machine, "category", gmVariable(-1));
    self->Set(machine, "collideWith", gmVariable(GM_NULL, 0));
    return GM_OK;
}

int GM_CDECL gm_shapeAddCircle(gmThread* a_thread) {
    gmTableObject* self = thisTable(a_thread);
    if (!self) return GM_OK;
    gmMachine* machine = a_thread->GetMachine();
    gmTableObject* item = machine->AllocTableObject();
    item->Set(machine, "box", gmVariable(0));
    item->Set(machine, "r", gmVariable(a_thread->ParamFloatOrInt(0, 0.0f)));
    item->Set(machine, "x", gmVariable(a_thread->ParamFloatOrInt(1, 0.0f)));
    item->Set(machine, "y", gmVariable(a_thread->ParamFloatOrInt(2, 0.0f)));
    appendItem(a_thread, self, item);
    return GM_OK;
}

int GM_CDECL gm_shapeAddBox(gmThread* a_thread) {
    gmTableObject* self = thisTable(a_thread);
    if (!self) return GM_OK;
    gmMachine* machine = a_thread->GetMachine();
    gmTableObject* item = machine->AllocTableObject();
    item->Set(machine, "box", gmVariable(1));
    item->Set(machine, "w", gmVariable(a_thread->ParamFloatOrInt(0, 0.0f)));
    item->Set(machine, "h", gmVariable(a_thread->ParamFloatOrInt(1, 0.0f)));
    item->Set(machine, "x", gmVariable(a_thread->ParamFloatOrInt(2, 0.0f)));
    item->Set(machine, "y", gmVariable(a_thread->ParamFloatOrInt(3, 0.0f)));
    item->Set(machine, "rot", gmVariable(a_thread->ParamFloatOrInt(4, 0.0f)));
    appendItem(a_thread, self, item);
    return GM_OK;
}

int GM_CDECL gm_shapeAddPolygon(gmThread* a_thread) {
    gmTableObject* self = thisTable(a_thread);
    gmTableObject* points = a_thread->ParamTable(0);
    if (!self || !points) return GM_OK;
    gmMachine* machine = a_thread->GetMachine();
    gmTableObject* item = machine->AllocTableObject();
    const int count = (int)a_thread->ParamFloatOrInt(1, (float)points->Count());
    gmTableObject* copy = machine->AllocTableObject();
    for (int i = 0; i < count; ++i) {
        gmVariable point = points->Get(i);
        if (point.m_type != GM_TABLE) continue;
        auto* vector = (gmTableObject*)GM_MOBJECT(machine, point.m_value.m_ref);
        copy->Set(machine, i, makeVec(machine, fieldFloat(vector, machine, "x", 0.0f), fieldFloat(vector, machine, "y", 0.0f)));
    }
    item->Set(machine, "poly", gmVariable(copy));
    item->Set(machine, "count", gmVariable(count));
    appendItem(a_thread, self, item);
    return GM_OK;
}

int GM_CDECL gm_shapeAddEdges(gmThread* a_thread) {
    gmTableObject* self = thisTable(a_thread);
    gmTableObject* vertices = a_thread->ParamTable(0);
    if (!self || !vertices) return GM_OK;
    gmMachine* machine = a_thread->GetMachine();
    const int count = std::min(vertices->Count(), (int)a_thread->ParamFloatOrInt(1, vertices->Count()));
    const bool closed = a_thread->ParamFloatOrInt(2, 0) != 0;
    for (int i = 0; count >= 2 && i < count - (closed ? 0 : 1); ++i) {
        float ax = 0, ay = 0, bx = 0, by = 0;
        if (!vecXY(machine, vertices->Get(i), ax, ay) ||
            !vecXY(machine, vertices->Get((i + 1) % count), bx, by) ||
            std::hypot(bx - ax, by - ay) < 1.0e-6f) continue;
        auto* edge = machine->AllocTableObject();
        auto* points = machine->AllocTableObject();
        points->Set(machine, 0, makeVec(machine, ax, ay));
        points->Set(machine, 1, makeVec(machine, bx, by));
        edge->Set(machine, "poly", gmVariable(points));
        appendItem(a_thread, self, edge);
    }
    return GM_OK;
}

void setShapeSensor(gmMachine* machine, gmTableObject* self, int flag) {
    self->Set(machine, "sensor", gmVariable(flag));
    const gmVariable registry = machine->GetGlobals()->Get(machine, "__ss_shapeSensors");
    const gmVariable id = self->Get(machine, "_hostShapeID");
    if (registry.m_type == GM_TABLE && id.m_type == GM_INT)
        ((gmTableObject*)GM_MOBJECT(machine, registry.m_value.m_ref))->Set(machine, id, gmVariable(flag));
    const gmVariable owner = self->Get(machine, "_hostBody");
    if (owner.m_type == GM_TABLE) {
        auto* body = (gmTableObject*)GM_MOBJECT(machine, owner.m_value.m_ref);
        const gmVariable shapes = body->Get(machine, "_hostShapes");
        if (shapes.m_type == GM_TABLE) {
            auto* items = (gmTableObject*)GM_MOBJECT(machine, shapes.m_value.m_ref);
            bool sensor = true;
            for (int i = 0; i < items->Count(); ++i) {
                const gmVariable shape = items->Get(i);
                if (shape.m_type == GM_TABLE &&
                    fieldFloat((gmTableObject*)GM_MOBJECT(machine, shape.m_value.m_ref), machine, "sensor", 0) == 0)
                    sensor = false;
            }
            body->Set(machine, "sensor", gmVariable(sensor ? 1 : 0));
        }
    }
}

int GM_CDECL gm_shapeSetIsSensor(gmThread* a_thread) {
    if (auto* shape = thisTable(a_thread))
        setShapeSensor(a_thread->GetMachine(), shape, a_thread->ParamFloatOrInt(0, 0) != 0 ? 1 : 0);
    return GM_OK;
}

int GM_CDECL gm_shapeSetMass(gmThread* a_thread) {
    gmTableObject* self = thisTable(a_thread);
    if (!self) return GM_OK;
    self->Set(a_thread->GetMachine(), "mass", gmVariable(a_thread->ParamFloatOrInt(0, 1.0f)));
    return GM_OK;
}

int GM_CDECL gm_shapeSetCollisionCategory(gmThread* a_thread) {
    gmTableObject* self = thisTable(a_thread);
    if (!self) return GM_OK;
    self->Set(a_thread->GetMachine(), "category", gmVariable((int)a_thread->ParamFloatOrInt(0, 1.0f)));
    return GM_OK;
}

int GM_CDECL gm_shapeDef(gmThread* a_thread) {
    gmMachine* machine = a_thread->GetMachine();
    gmTableObject* table = machine->AllocTableObject();
    table->Set(machine, "items", gmVariable(machine->AllocTableObject()));
    table->Set(machine, "sensor", gmVariable(0));
    table->Set(machine, "mass", gmVariable(1.0f));
    table->Set(machine, "category", gmVariable(-1));
    bindMethod(machine, table, "reset", gm_shapeReset);
    bindMethod(machine, table, "addCircle", gm_shapeAddCircle);
    bindMethod(machine, table, "addBox", gm_shapeAddBox);
    bindMethod(machine, table, "addPolygon", gm_shapeAddPolygon);
    bindMethod(machine, table, "addEdges", gm_shapeAddEdges);
    bindMethod(machine, table, "setIsSensor", gm_shapeSetIsSensor);
    bindMethod(machine, table, "setMass", gm_shapeSetMass);
    bindMethod(machine, table, "setCollisionCategory", gm_shapeSetCollisionCategory);
    bindMethod(machine, table, "setCategoriesToCollideWith", gm_bodySetCollisionMask);
    a_thread->PushTable(table);
    return GM_OK;
}

float fieldFloat(gmTableObject* table, gmMachine* machine, const char* key, float fallback) {
    gmVariable value = table->Get(machine, key);
    if (value.m_type == GM_FLOAT) return value.m_value.m_float;
    if (value.m_type == GM_INT) return (float)value.m_value.m_int;
    return fallback;
}

void setFloatField(gmTableObject* table, gmMachine* machine, const char* key, float value) {
    table->Set(machine, key, gmVariable(value));
}

int GM_CDECL gm_vecNormalized(gmThread* a_thread);
int GM_CDECL gm_vecLeftNormal(gmThread* a_thread);
int GM_CDECL gm_vecRightNormal(gmThread* a_thread);
int GM_CDECL gm_vecToPoint(gmThread* a_thread);
int GM_CDECL gm_vecToPointNormalized(gmThread* a_thread);
int GM_CDECL gm_vecLength(gmThread* a_thread);
int GM_CDECL gm_vecDistance(gmThread* a_thread);
int GM_CDECL gm_vecProject(gmThread* a_thread);
int GM_CDECL gm_vecPrettyMuchEqual(gmThread* a_thread);

gmVariable makeVecLite(gmMachine* machine, float x, float y) {
    gmTableObject* vector = machine->AllocTableObject();
    vector->Set(machine, "x", gmVariable(x));
    vector->Set(machine, "y", gmVariable(y));
    return gmVariable(vector);
}

gmVariable makeVec(gmMachine* machine, float x, float y) {
    gmTableObject* vector = machine->AllocTableObject();
    setFloatField(vector, machine, "x", x);
    setFloatField(vector, machine, "y", y);
    bindMethod(machine, vector, "getNormalized", gm_vecNormalized);
    bindMethod(machine, vector, "getLeftNormal", gm_vecLeftNormal);
    bindMethod(machine, vector, "getRightNormal", gm_vecRightNormal);
    bindMethod(machine, vector, "getVectorToPoint", gm_vecToPoint);
    bindMethod(machine, vector, "getVectorToPointNormalized", gm_vecToPointNormalized);
    bindMethod(machine, vector, "length", gm_vecLength);
    bindMethod(machine, vector, "distance", gm_vecDistance);
    bindMethod(machine, vector, "scalarProjectOnto", gm_vecProject);
    bindMethod(machine, vector, "isPrettyMuchEqual", gm_vecPrettyMuchEqual);
    return gmVariable(vector);
}

int GM_CDECL gm_vecPrettyMuchEqual(gmThread* a_thread) {
    GM_CHECK_TABLE_PARAM(other, 0);
    gmMachine* machine = a_thread->GetMachine();
    gmTableObject* self = thisTable(a_thread);
    a_thread->PushInt(self &&
        std::fabs(fieldFloat(self, machine, "x", 0) - fieldFloat(other, machine, "x", 0)) < 1.0e-5f &&
        std::fabs(fieldFloat(self, machine, "y", 0) - fieldFloat(other, machine, "y", 0)) < 1.0e-5f);
    return GM_OK;
}

int GM_CDECL gm_vecProject(gmThread* a_thread) {
    gmTableObject* self = thisTable(a_thread);
    gmMachine* machine = a_thread->GetMachine();
    float sx = self ? fieldFloat(self, machine, "x", 0.0f) : 0.0f;
    float sy = self ? fieldFloat(self, machine, "y", 0.0f) : 0.0f;
    float ox = 0.0f, oy = 0.0f;
    paramVec(a_thread, 0, ox, oy);
    const float olen = std::hypot(ox, oy);
    const float along = olen > 1.0e-6f ? (sx * ox + sy * oy) / olen : 0.0f;
    a_thread->PushFloat(along);
    return GM_OK;
}

int GM_CDECL gm_vecNormalized(gmThread* a_thread) {
    gmTableObject* self = thisTable(a_thread);
    gmMachine* machine = a_thread->GetMachine();
    float x = self ? fieldFloat(self, machine, "x", 0.0f) : 0.0f;
    float y = self ? fieldFloat(self, machine, "y", 0.0f) : 0.0f;
    const float len = std::hypot(x, y);
    if (len > 1e-8f) {
        x /= len;
        y /= len;
    }
    a_thread->Push(makeVec(machine, x, y));
    return GM_OK;
}

int GM_CDECL gm_vecLeftNormal(gmThread* a_thread) {
    gmTableObject* self = thisTable(a_thread);
    gmMachine* machine = a_thread->GetMachine();
    const float x = self ? fieldFloat(self, machine, "x", 0.0f) : 0.0f;
    const float y = self ? fieldFloat(self, machine, "y", 0.0f) : 0.0f;
    a_thread->Push(makeVec(machine, -y, x));
    return GM_OK;
}

int GM_CDECL gm_vecRightNormal(gmThread* a_thread) {
    gmTableObject* self = thisTable(a_thread);
    gmMachine* machine = a_thread->GetMachine();
    const float x = self ? fieldFloat(self, machine, "x", 0.0f) : 0.0f;
    const float y = self ? fieldFloat(self, machine, "y", 0.0f) : 0.0f;
    a_thread->Push(makeVec(machine, y, -x));
    return GM_OK;
}

int GM_CDECL gm_vecToPoint(gmThread* a_thread) {
    gmTableObject* self = thisTable(a_thread);
    gmMachine* machine = a_thread->GetMachine();
    float ox = 0, oy = 0;
    paramVec(a_thread, 0, ox, oy);
    const float x = self ? fieldFloat(self, machine, "x", 0.0f) : 0.0f;
    const float y = self ? fieldFloat(self, machine, "y", 0.0f) : 0.0f;
    a_thread->Push(makeVec(machine, ox - x, oy - y));
    return GM_OK;
}

int GM_CDECL gm_vecToPointNormalized(gmThread* a_thread) {
    gmTableObject* self = thisTable(a_thread);
    gmMachine* machine = a_thread->GetMachine();
    float ox = 0, oy = 0;
    paramVec(a_thread, 0, ox, oy);
    const float x = self ? fieldFloat(self, machine, "x", 0.0f) : 0.0f;
    const float y = self ? fieldFloat(self, machine, "y", 0.0f) : 0.0f;
    float dx = ox - x, dy = oy - y;
    const float len = std::hypot(dx, dy);
    if (len > 1e-8f) {
        dx /= len;
        dy /= len;
    } else {
        dx = dy = 0;
    }
    a_thread->Push(makeVec(machine, dx, dy));
    return GM_OK;
}

int GM_CDECL gm_vecLength(gmThread* a_thread) {
    gmTableObject* self = thisTable(a_thread);
    gmMachine* machine = a_thread->GetMachine();
    const float x = self ? fieldFloat(self, machine, "x", 0.0f) : 0.0f;
    const float y = self ? fieldFloat(self, machine, "y", 0.0f) : 0.0f;
    a_thread->PushFloat(std::hypot(x, y));
    return GM_OK;
}

int GM_CDECL gm_vecDistance(gmThread* a_thread) {
    gmTableObject* self = thisTable(a_thread);
    gmMachine* machine = a_thread->GetMachine();
    float ox = 0.0f, oy = 0.0f;
    paramVec(a_thread, 0, ox, oy);
    const float x = self ? fieldFloat(self, machine, "x", 0.0f) : 0.0f;
    const float y = self ? fieldFloat(self, machine, "y", 0.0f) : 0.0f;
    a_thread->PushFloat(std::hypot(ox - x, oy - y));
    return GM_OK;
}

float expDecay(float rate, float dt) {
    float x = -rate * dt;
    if (x < -40.0f) x = -40.0f;
    return std::exp(x);
}

int GM_CDECL gm_expDecay(gmThread* a_thread) {
    a_thread->PushFloat(expDecay(a_thread->ParamFloatOrInt(0, 0.0f), a_thread->ParamFloatOrInt(1, 0.0f)));
    return GM_OK;
}

int GM_CDECL gm_expDecayRev(gmThread* a_thread) {
    a_thread->PushFloat(1.0f - expDecay(a_thread->ParamFloatOrInt(0, 0.0f), a_thread->ParamFloatOrInt(1, 0.0f)));
    return GM_OK;
}

int GM_CDECL gm_inRange(gmThread* a_thread) {
    float value = a_thread->ParamFloatOrInt(0, 0.0f);
    const float lo = a_thread->ParamFloatOrInt(1, 0.0f);
    const float hi = a_thread->ParamFloatOrInt(2, 0.0f);
    if (value < lo) value = lo;
    if (value > hi) value = hi;
    a_thread->PushFloat(value);
    return GM_OK;
}

int GM_CDECL gm_percentageInRange(gmThread* a_thread) {
    const float value = a_thread->ParamFloatOrInt(0, 0.0f);
    const float lo = a_thread->ParamFloatOrInt(1, 0.0f);
    const float hi = a_thread->ParamFloatOrInt(2, 1.0f);
    const float span = hi - lo;
    a_thread->PushFloat(std::fabs(span) < 1.0e-8f ? 0.0f : (value - lo) / span);
    return GM_OK;
}

int GM_CDECL gm_trianglePercentage(gmThread* a_thread) {
    const float value = std::clamp(a_thread->ParamFloatOrInt(0, 0), 0.0f, 1.0f);
    const float peak = std::clamp(a_thread->ParamFloatOrInt(1, 0.5f), 0.0f, 1.0f);
    a_thread->PushFloat(value == peak ? 1.0f : value < peak ? value / peak : (1 - value) / (1 - peak));
    return GM_OK;
}

int GM_CDECL gm_angleRad(gmThread* a_thread) {
    float x = 1.0f, y = 0.0f;
    if (a_thread->GetNumParams() > 0 && a_thread->Param(0).m_type == GM_TABLE) {
        gmTableObject* vector = a_thread->ParamTable(0);
        gmMachine* machine = a_thread->GetMachine();
        x = fieldFloat(vector, machine, "x", 1.0f);
        y = fieldFloat(vector, machine, "y", 0.0f);
    }
    a_thread->PushFloat(std::atan2(y, x));
    return GM_OK;
}

int GM_CDECL gm_degToRad(gmThread* a_thread) {
    a_thread->PushFloat(a_thread->ParamFloatOrInt(0, 0) * (3.14159265358979323846f / 180.0f));
    return GM_OK;
}

int GM_CDECL gm_signedAngleDistance(gmThread* a_thread) {
    const float from = a_thread->ParamFloatOrInt(0, 0.0f);
    const float to = a_thread->ParamFloatOrInt(1, 0.0f);
    float delta = std::fmod(to - from, 6.2831853f);
    if (delta > 3.14159265f) delta -= 6.2831853f;
    if (delta < -3.14159265f) delta += 6.2831853f;
    a_thread->PushFloat(delta);
    return GM_OK;
}

int GM_CDECL gm_angleDistance(gmThread* a_thread) {
    a_thread->PushFloat(std::fabs(std::remainder(a_thread->ParamFloatOrInt(1, 0) -
                                                a_thread->ParamFloatOrInt(0, 0), 6.2831853f)));
    return GM_OK;
}

int GM_CDECL gm_closestPointOnLine(gmThread* a_thread) {
    float ox = 0.0f, oy = 0.0f, dx = 1.0f, dy = 0.0f, px = 0.0f, py = 0.0f;
    paramVec(a_thread, 0, ox, oy);
    if (a_thread->GetNumParams() > 1) paramVec(a_thread, 1, dx, dy);
    if (a_thread->GetNumParams() > 2) paramVec(a_thread, 2, px, py);
    const float dd = dx * dx + dy * dy;
    float t = dd == 0.0f ? 0.0f : ((px - ox) * dx + (py - oy) * dy) / dd;
    const gmVariable* fnVar = a_thread->GetFunction();
    auto* fn = (gmFunctionObject*)GM_MOBJECT(a_thread->GetMachine(), fnVar->m_value.m_ref);
    if (fn->m_cUserData) t = std::clamp(t, 0.0f, 1.0f);
    a_thread->Push(makeVec(a_thread->GetMachine(), ox + dx * t, oy + dy * t));
    return GM_OK;
}

int GM_CDECL gm_radiansBetween(gmThread* a_thread) {
    float ax = 1.0f, ay = 0.0f, bx = 1.0f, by = 0.0f;
    paramVec(a_thread, 0, ax, ay);
    if (a_thread->GetNumParams() > 1) paramVec(a_thread, 1, bx, by);
    const float la = std::hypot(ax, ay), lb = std::hypot(bx, by);
    if (la < 1e-6f || lb < 1e-6f) {
        a_thread->PushFloat(0.0f);
        return GM_OK;
    }
    float c = (ax * bx + ay * by) / (la * lb);
    if (c < -1.0f) c = -1.0f;
    if (c > 1.0f) c = 1.0f;
    a_thread->PushFloat(std::acos(c));
    return GM_OK;
}

int GM_CDECL gm_rotateVec(gmThread* a_thread) {
    gmMachine* machine = a_thread->GetMachine();
    float x = 0.0f, y = 0.0f;
    if (a_thread->GetNumParams() > 0 && a_thread->Param(0).m_type == GM_TABLE) {
        gmTableObject* vector = a_thread->ParamTable(0);
        x = fieldFloat(vector, machine, "x", 0.0f);
        y = fieldFloat(vector, machine, "y", 0.0f);
    }
    const float angle = a_thread->ParamFloatOrInt(1, 0.0f);
    const float co = std::cos(angle), si = std::sin(angle);
    a_thread->Push(makeVec(machine, x * co - y * si, x * si + y * co));
    return GM_OK;
}

int GM_CDECL gm_circleIntersection(gmThread* a_thread) {
    gmMachine* machine = a_thread->GetMachine();
    auto* first = a_thread->ParamTable(0);
    auto* second = a_thread->ParamTable(2);
    auto* result = a_thread->ParamTable(4);
    if (!first || !second || !result) return GM_OK;
    const float x = fieldFloat(first, machine, "x", 0), y = fieldFloat(first, machine, "y", 0);
    const float dx = fieldFloat(second, machine, "x", 0) - x, dy = fieldFloat(second, machine, "y", 0) - y;
    const float distance = std::hypot(dx, dy);
    const float r = a_thread->ParamFloatOrInt(1, 0), s = a_thread->ParamFloatOrInt(3, 0);
    if (distance <= 1.0e-6f || distance > r + s || distance < std::fabs(r - s)) {
        a_thread->PushInt(0);
        return GM_OK;
    }
    const float along = (r * r - s * s + distance * distance) / (2 * distance);
    const float offset = std::sqrt(std::max(0.0f, r * r - along * along)) / distance;
    const float cx = x + dx * along / distance, cy = y + dy * along / distance;
    result->Set(machine, "p1", makeVec(machine, cx - dy * offset, cy + dx * offset));
    result->Set(machine, "p2", makeVec(machine, cx + dy * offset, cy - dx * offset));
    a_thread->PushInt(1);
    return GM_OK;
}

bool asNum(const gmVariable& value, float& out) {
    if (value.m_type == GM_FLOAT) {
        out = value.m_value.m_float;
        return true;
    }
    if (value.m_type == GM_INT) {
        out = (float)value.m_value.m_int;
        return true;
    }
    return false;
}

gmVariable walkDirFromContact(gmMachine* machine) {
    float nx = 0.0f;
    float ny = 1.0f;
    if (!g_playerContacts.empty()) {
        nx = g_playerContacts[0].nx;
        ny = g_playerContacts[0].ny;
    }
    float x = -ny;
    float y = nx;
    const float len = std::hypot(x, y);
    if (len > 1.0e-5f) {
        x /= len;
        y /= len;
    }
    return makeVec(machine, x, y);
}

bool vecXY(gmMachine* machine, const gmVariable& value, float& x, float& y) {
    if (value.m_type != GM_TABLE) return false;
    auto* table = (gmTableObject*)GM_MOBJECT(machine, value.m_value.m_ref);
    return asNum(table->Get(machine, "x"), x) && asNum(table->Get(machine, "y"), y);
}

void GM_CDECL opTableGetDot(gmThread* a_thread, gmVariable* ops) {
    gmMachine* machine = a_thread->GetMachine();
    auto* table = (gmTableObject*)GM_MOBJECT(machine, ops[0].m_value.m_ref);
    gmVariable found = table->Get(ops[1]);
    if (found.m_type == GM_NULL && ops[1].m_type == GM_STRING) {
        const char* key = ((gmStringObject*)GM_MOBJECT(machine, ops[1].m_value.m_ref))->GetString();
        if (key) found = table->Get(machine, key);
    }
    gmTableObject* behavior = behaviorForEntityShell(machine, table);
    if (behavior != table && found.m_type != GM_FUNCTION) {
        const gmVariable current = behavior->Get(ops[1]);
        if (current.m_type != GM_NULL) found = current;
    }
    if (ops[1].m_type == GM_STRING) {
        const char* key = ((gmStringObject*)GM_MOBJECT(machine, ops[1].m_value.m_ref))->GetString();
        if (key && found.m_type == GM_TABLE && !std::strcmp(key, "loadingScreen"))
            healLoadingScreenTable(*machine, (gmTableObject*)GM_MOBJECT(machine, found.m_value.m_ref));
        if (key && isLoadingScreenTable(machine, table)) {
            if (found.m_type == GM_NULL && (!std::strcmp(key, "texture") || !std::strcmp(key, "textureDimensions") ||
                                            !std::strcmp(key, "barDimensions"))) {
                healLoadingScreenTable(*machine, table);
                found = table->Get(machine, key);
            }
            if (found.m_type == GM_NULL &&
                (!std::strcmp(key, "textureDimensions") || !std::strcmp(key, "barDimensions"))) {
                float w = 512.0f, h = 256.0f;
                if (!std::strcmp(key, "barDimensions")) {
                    w = 400.0f;
                    h = 32.0f;
                }
                const float aspect = 16.0f / 9.0f;
                found = makeVecLite(machine, w / 1280.0f * aspect, h / 720.0f);
                table->Set(machine, key, found);
            } else if (found.m_type == GM_NULL && (!std::strcmp(key, "x") || !std::strcmp(key, "y"))) {
                gmVariable alt = table->Get(machine, key[0] == 'x' ? "w" : "h");
                if (alt.m_type == GM_FLOAT || alt.m_type == GM_INT) found = alt;
            }
        }
    }
    if (found.m_type == GM_NULL && ops[1].m_type == GM_STRING) {
        const char* key = ((gmStringObject*)GM_MOBJECT(machine, ops[1].m_value.m_ref))->GetString();
        if (key && !std::strcmp(key, "gameProcess")) {
            const gmVariable main = levelMain(machine);
            if (main.m_type == GM_TABLE && (gmTableObject*)GM_MOBJECT(machine, main.m_value.m_ref) != table) found = main;
        }
    }
    if (found.m_type == GM_STRING && ops[1].m_type == GM_STRING) {
        const char* key = ((gmStringObject*)GM_MOBJECT(machine, ops[1].m_value.m_ref))->GetString();
        // Sticky walk direction has to be a vector. A string here aborts the hang update.
        if (key && !std::strcmp(key, "bestWalkDir")) {
            found = walkDirFromContact(machine);
            table->Set(machine, key, found);
        }
    }
    ops[0] = found;
}

void GM_CDECL opTableSetDot(gmThread* a_thread, gmVariable* ops) {
    gmMachine* machine = a_thread->GetMachine();
    if (ops[0].m_type != GM_TABLE) return;
    auto* table = (gmTableObject*)GM_MOBJECT(machine, ops[0].m_value.m_ref);
    gmVariable value = ops[1];
    if (value.m_type == GM_STRING && ops[2].m_type == GM_STRING) {
        const char* key = ((gmStringObject*)GM_MOBJECT(machine, ops[2].m_value.m_ref))->GetString();
        if (key && !std::strcmp(key, "bestWalkDir")) value = walkDirFromContact(machine);
    }
    table->Set(machine, ops[2], value);
    gmTableObject* behavior = behaviorForEntityShell(machine, table);
    if (!behavior || behavior == table) return;
    gmVariable existing = behavior->Get(ops[2]);
    if (existing.m_type == GM_FUNCTION) return;
    behavior->Set(machine, ops[2], value);
}

void GM_CDECL opTableGetInd(gmThread* thread, gmVariable* ops) {
    if (ops[1].m_type == GM_STRING) {
        opTableGetDot(thread, ops);
        return;
    }
    auto* table = (gmTableObject*)GM_MOBJECT(thread->GetMachine(), ops[0].m_value.m_ref);
    ops[0] = table->Get(ops[1]);
}

void GM_CDECL opTableSetInd(gmThread* thread, gmVariable* ops) {
    if (ops[1].m_type == GM_STRING) {
        gmVariable fields[] = {ops[0], ops[2], ops[1]};
        opTableSetDot(thread, fields);
        return;
    }
    auto* table = (gmTableObject*)GM_MOBJECT(thread->GetMachine(), ops[0].m_value.m_ref);
    table->Set(thread->GetMachine(), ops[1], ops[2]);
}

void GM_CDECL opTableAdd(gmThread* a_thread, gmVariable* ops) {
    gmMachine* machine = a_thread->GetMachine();
    float ax, ay, bx, by;
    if (!vecXY(machine, ops[0], ax, ay) || !vecXY(machine, ops[1], bx, by)) {
        ops[0].Nullify();
        return;
    }
    ops[0] = makeVec(machine, ax + bx, ay + by);
}

void GM_CDECL opTableSub(gmThread* a_thread, gmVariable* ops) {
    gmMachine* machine = a_thread->GetMachine();
    float ax, ay, bx, by;
    if (!vecXY(machine, ops[0], ax, ay) || !vecXY(machine, ops[1], bx, by)) {
        ops[0].Nullify();
        return;
    }
    ops[0] = makeVec(machine, ax - bx, ay - by);
}

void GM_CDECL opTableMul(gmThread* a_thread, gmVariable* ops) {
    gmMachine* machine = a_thread->GetMachine();
    float x, y, scale;
    if (vecXY(machine, ops[0], x, y) && asNum(ops[1], scale)) ops[0] = makeVec(machine, x * scale, y * scale);
    else if (asNum(ops[0], scale) && vecXY(machine, ops[1], x, y)) ops[0] = makeVec(machine, x * scale, y * scale);
    else ops[0].Nullify();
}

void GM_CDECL opStringMul(gmThread* a_thread, gmVariable* ops) {
    // A hang walk direction can arrive as a string. Scaling it must not abort the update.
    gmMachine* machine = a_thread->GetMachine();
    float scale = 0.0f;
    if (ops[0].m_type == GM_STRING) asNum(ops[1], scale);
    else asNum(ops[0], scale);
    (void)scale;
    ops[0] = makeVec(machine, 0.0f, 0.0f);
}

void GM_CDECL opTableDiv(gmThread* a_thread, gmVariable* ops) {
    gmMachine* machine = a_thread->GetMachine();
    float x, y, scale;
    if (!vecXY(machine, ops[0], x, y) || !asNum(ops[1], scale) || scale == 0.0f) {
        ops[0].Nullify();
        return;
    }
    ops[0] = makeVec(machine, x / scale, y / scale);
}

void GM_CDECL opTableNeg(gmThread* a_thread, gmVariable* ops) {
    gmMachine* machine = a_thread->GetMachine();
    float x, y;
    if (!vecXY(machine, ops[0], x, y)) {
        ops[0].Nullify();
        return;
    }
    ops[0] = makeVec(machine, -x, -y);
}

bool pickNum(gmTableObject* table, gmMachine* machine, const char* key, float& out) {
    return table && asNum(table->Get(machine, key), out);
}

void ensureGlobalVertexBuffers(gmMachine& machine) {
    const char* names[] = {"g_GroundResizeNoRotate_tmpVerts", "g_TriangleGround_tmpVerts"};
    for (const char* name : names) {
        gmVariable existing = machine.GetGlobals()->Get(&machine, name);
        if (existing.m_type != GM_TABLE)
            machine.GetGlobals()->Set(&machine, name, gmVariable(machine.AllocTableObject()));
    }
}

int fillVerts(gmThread* a_thread, bool triangle) {
    gmMachine* machine = a_thread->GetMachine();
    if (a_thread->GetNumParams() < 2 || a_thread->ParamType(0) != GM_TABLE || a_thread->ParamType(1) != GM_TABLE) return GM_OK;
    gmTableObject* dest = a_thread->ParamTable(0);
    gmTableObject* body = a_thread->ParamTable(1);
    if (!dest || !body) return GM_OK;
    if (((gmObject*)dest)->GetType() != GM_TABLE || ((gmObject*)body)->GetType() != GM_TABLE) return GM_OK;
    gmVariable cdVar = body->Get(machine, "configureData");
    gmTableObject* cd = cdVar.m_type == GM_TABLE ? (gmTableObject*)GM_MOBJECT(machine, cdVar.m_value.m_ref) : nullptr;
    auto pick = [&](const char* key, float& out) {
        return pickNum(body, machine, key, out) || pickNum(cd, machine, key, out);
    };
    float ax, ay, bx, by, cx, cy, dx = 0.0f, dy = 0.0f;
    if (!pick("ax", ax) || !pick("ay", ay) || !pick("bx", bx) || !pick("by", by) || !pick("cx", cx) || !pick("cy", cy))
        return GM_OK;
    const bool hasD = !triangle && pick("dx", dx) && pick("dy", dy);
    float px = 0.0f, py = 0.0f;
    pickNum(cd, machine, "posX", px);
    pickNum(cd, machine, "posY", py);
    std::vector<std::pair<float, float>> pts = {{ax, ay}, {bx, by}, {cx, cy}};
    if (hasD) pts.push_back({dx, dy});
    // Triangle editor rotation is already baked into the saved corners.
    for (auto& point : pts) {
        point = {px + point.first, py + point.second};
    }
    const float dist = a_thread->ParamFloatOrInt(2, 0.0f);
    if (std::fabs(dist) > 1e-8f && pts.size() >= 3) {
        auto unit = [](float x, float y) {
            const float len = std::hypot(x, y);
            if (len < 1e-8f) return std::pair<float, float>{0.0f, 0.0f};
            return std::pair<float, float>{x / len, y / len};
        };
        std::vector<std::pair<float, float>> inset;
        const int n = (int)pts.size();
        for (int i = 0; i < n; ++i) {
            auto prev = pts[(i + n - 1) % n];
            auto next = pts[(i + 1) % n];
            auto cur = pts[i];
            auto tn = unit(next.first - cur.first, next.second - cur.second);
            auto tp = unit(prev.first - cur.first, prev.second - cur.second);
            inset.push_back({cur.first + (tn.first + tp.first) * dist, cur.second + (tn.second + tp.second) * dist});
        }
        pts.swap(inset);
    }
    const int prevCount = dest->Count();
    for (size_t i = 0; i < pts.size(); ++i)
        dest->Set(machine, (int)i, makeVecLite(machine, pts[i].first, pts[i].second));
    const gmVariable nullValue(GM_NULL, 0);
    for (int i = (int)pts.size(); i < prevCount; ++i) dest->Set(machine, i, nullValue);
    return GM_OK;
}

int GM_CDECL gm_fillVerts(gmThread* a_thread) { return fillVerts(a_thread, false); }

int GM_CDECL gm_fillTriVerts(gmThread* a_thread) { return fillVerts(a_thread, true); }

int GM_CDECL gm_vector2D(gmThread* a_thread) {
    gmMachine* machine = a_thread->GetMachine();
    float x = 0.0f;
    float y = 0.0f;
    if (a_thread->GetNumParams() == 1 && a_thread->ParamType(0) == GM_TABLE) {
        gmTableObject* table = a_thread->ParamTable(0);
        x = fieldFloat(table, machine, "x", 0.0f);
        y = fieldFloat(table, machine, "y", 0.0f);
    } else if (a_thread->GetNumParams() == 1) {
        const float angle = a_thread->ParamFloatOrInt(0, 0.0f);
        x = std::cos(angle);
        y = std::sin(angle);
    } else {
        x = a_thread->ParamFloatOrInt(0, 0.0f);
        y = a_thread->ParamFloatOrInt(1, 0.0f);
    }
    a_thread->Push(makeVec(machine, x, y));
    return GM_OK;
}

gmTableObject* videoList(gmMachine* machine) {
    gmVariable video = machine->GetGlobals()->Get(machine, "Video");
    if (video.m_type != GM_TABLE) return nullptr;
    return (gmTableObject*)GM_MOBJECT(machine, video.m_value.m_ref);
}

void emitQuad(gmTableObject* list, float x1, float y1, float x2, float y2) {
    emitTri(list, x1, y1, x2, y1, x2, y2);
    emitTri(list, x1, y1, x2, y2, x1, y2);
}

int GM_CDECL gm_isNull(gmThread* a_thread) {
    int null = 1;
    if (a_thread->GetNumParams() > 0) null = a_thread->Param(0).m_type == GM_NULL ? 1 : 0;
    a_thread->PushInt(null);
    return GM_OK;
}

int GM_CDECL gm_printInfo(gmThread* a_thread) {
    gmMachine* machine = a_thread->GetMachine();
    gmTableObject* info = machine->AllocTableObject();
    info->Set(machine, "left", gmVariable(0.0f));
    info->Set(machine, "right", gmVariable(4.0f));
    info->Set(machine, "top", gmVariable(0.0f));
    info->Set(machine, "bottom", gmVariable(0.0f));
    info->Set(machine, "shouldDraw", gmVariable(1));
    a_thread->PushTable(info);
    return GM_OK;
}

struct HostGlyph {
    float w = 0.4f;
    float h = 0.8f;
    float adv = 0.5f;
    float bx = 0;
    float yo = 0;
    float u0 = 0, v0 = 0, u1 = 1, v1 = 1;
};

struct HostFont {
    int tex = 0;
    int imgW = 1;
    int imgH = 1;
    float pixels = 64;
    std::unordered_map<int, HostGlyph> glyphs;
};

HostFont g_font;
bool g_fontLoaded = false;

void loadHostFontTtf(const std::string& path) {
    if (!g_vfs || !g_draw || !g_draw->ready()) return;
    const auto bytes = g_vfs->read(path);
    if (!bytes) return;
    FT_Library library = nullptr;
    if (FT_Init_FreeType(&library)) return;
    FT_Face face = nullptr;
    if (FT_New_Memory_Face(library, bytes->data(), (FT_Long)bytes->size(), 0, &face)) {
        FT_Done_FreeType(library);
        return;
    }
    const int px = 64;
    const int atlas = 1024;
    FT_Set_Pixel_Sizes(face, 0, px);
    std::vector<uint8_t> rgba((size_t)atlas * atlas * 4, 0);
    int penX = 2, penY = 2, rowH = 0;
    g_font.glyphs.clear();
    g_font.pixels = (float)px;
    g_font.imgW = atlas;
    g_font.imgH = atlas;
    for (int code = 32; code < 256; ++code) {
        if (FT_Load_Char(face, code, FT_LOAD_RENDER)) continue;
        FT_GlyphSlot slot = face->glyph;
        const int w = (int)slot->bitmap.width;
        const int h = (int)slot->bitmap.rows;
        if (penX + w + 2 > atlas) {
            penX = 2;
            penY += rowH + 2;
            rowH = 0;
        }
        if (penY + h + 2 > atlas) break;
        for (int y = 0; y < h; ++y) {
            for (int x = 0; x < w; ++x) {
                const uint8_t a = slot->bitmap.buffer[y * slot->bitmap.pitch + x];
                const size_t di = (size_t)((penY + y) * atlas + (penX + x)) * 4;
                rgba[di] = rgba[di + 1] = rgba[di + 2] = 255;
                rgba[di + 3] = a;
            }
        }
        HostGlyph g;
        g.u0 = penX / (float)atlas;
        g.v0 = penY / (float)atlas;
        g.u1 = (penX + w) / (float)atlas;
        g.v1 = (penY + h) / (float)atlas;
        g.w = w / (float)px;
        g.h = h / (float)px;
        g.adv = (slot->advance.x / 64.f) / px;
        g.bx = slot->bitmap_left / (float)px;
        g.yo = (slot->bitmap_top - h) / (float)px;
        g_font.glyphs[code] = g;
        penX += w + 2;
        rowH = std::max(rowH, h);
    }
    g_font.tex = g_draw->upload(rgba.data(), atlas, atlas);
    FT_Done_Face(face);
    FT_Done_FreeType(library);
}

void ensureHostFont() {
    if (g_fontLoaded) return;
    g_fontLoaded = true;
    loadHostFontTtf("HelveticaNeueLTCom-Lt.ttf");
}

int GM_CDECL gm_setNormalFont(gmThread*) {
    ensureHostFont();
    return GM_OK;
}

int GM_CDECL gm_dlSetOrderLast(gmThread*) { return GM_OK; }

float glyphAdvance(unsigned char ch, float size) {
    const auto it = g_font.glyphs.find((int)ch);
    if (it == g_font.glyphs.end()) return 0.0f;
    return it->second.adv * size;
}

int iconTexture(const std::string& name) {
    static std::unordered_map<std::string, int> cache;
    const auto found = cache.find(name);
    if (found != cache.end()) return found->second;
    const int id = textureId("Platformer/extFont/" + name + ".png");
    cache[name] = id;
    return id;
}

bool iconTokenAt(const std::string& text, size_t i, std::string& name, size_t& end) {
    if (i >= text.size() || text[i] != '{') return false;
    const size_t close = text.find('}', i + 1);
    if (close == std::string::npos || close - i > 16) return false;
    name = text.substr(i + 1, close - i - 1);
    if (name.empty()) return false;
    for (char c : name)
        if (c < 'A' || (c > 'Z' && c < 'a') || c > 'z') return false;
    if (iconTexture(name) <= 0) return false;
    end = close + 1;
    return true;
}

float lineWidth(const std::string& line, float size) {
    float w = 0;
    for (size_t i = 0; i < line.size();) {
        std::string name;
        size_t end = 0;
        if (iconTokenAt(line, i, name, end)) {
            w += size;
            i = end;
            continue;
        }
        w += glyphAdvance((unsigned char)line[i], size);
        ++i;
    }
    return w;
}

int GM_CDECL gm_dlPrint(gmThread* a_thread) {
    gmTableObject* list = thisTable(a_thread);
    if (!list) return GM_OK;
    ensureHostFont();
    const int params = a_thread->GetNumParams();
    bool boxed = params >= 5 && a_thread->Param(4).m_type == GM_STRING;
    float left = 0, right = 0, boxBottom = 0, boxTop = 0, x = 0, y = 0;
    std::string text;
    float size = 0.04f;
    int align = 0;
    if (boxed) {
        left = a_thread->ParamFloatOrInt(0, 0.0f);
        right = a_thread->ParamFloatOrInt(1, 0.0f);
        boxBottom = a_thread->ParamFloatOrInt(2, 0.0f);
        boxTop = a_thread->ParamFloatOrInt(3, 0.0f);
        text = a_thread->ParamString(4, "");
        if (params > 5 && a_thread->Param(5).m_type != GM_TABLE) size = a_thread->ParamFloatOrInt(5, 0.04f);
        if (params > 6 && a_thread->Param(6).m_type != GM_TABLE) align = (int)a_thread->ParamFloatOrInt(6, 0);
    } else {
        x = a_thread->ParamFloatOrInt(0, 0.0f);
        y = a_thread->ParamFloatOrInt(1, 0.0f);
        size_t ti = 2;
        while (ti < (size_t)params && a_thread->Param((int)ti).m_type != GM_STRING) ++ti;
        if (ti < (size_t)params) text = a_thread->ParamString((int)ti, "");
        if (ti + 1 < (size_t)params && a_thread->Param((int)ti + 1).m_type != GM_TABLE)
            size = a_thread->ParamFloatOrInt((int)ti + 1, 0.04f);
        if (ti + 2 < (size_t)params && a_thread->Param((int)ti + 2).m_type != GM_TABLE)
            align = (int)a_thread->ParamFloatOrInt((int)ti + 2, 0);
    }
    expandPlatformTokens(text);
    gmTableObject* info = nullptr;
    if (params > 0 && a_thread->Param(params - 1).m_type == GM_TABLE)
        info = (gmTableObject*)GM_MOBJECT(a_thread->GetMachine(), a_thread->Param(params - 1).m_value.m_ref);
    bool drawText = true;
    if (info) {
        gmVariable sd = info->Get(a_thread->GetMachine(), "shouldDraw");
        if (sd.m_type == GM_INT && !sd.m_value.m_int) drawText = false;
        if (sd.m_type == GM_FLOAT && sd.m_value.m_float == 0.0f) drawText = false;
    }
    std::vector<std::string> lines;
    const float maxW = boxed ? right - left : 0.0f;
    auto pushWrapped = [&](const std::string& para) {
        if (maxW <= size || para.empty()) {
            lines.push_back(para);
            return;
        }
        std::string cur;
        float w = 0;
        auto flush = [&] {
            lines.push_back(cur);
            cur.clear();
            w = 0;
        };
        size_t i = 0;
        while (i < para.size()) {
            size_t j = para.find(' ', i);
            if (j == std::string::npos) j = para.size();
            const std::string word = para.substr(i, j - i);
            const float ww = lineWidth(word, size);
            if (!cur.empty() && w + ww > maxW) flush();
            cur += word;
            w += ww;
            if (j < para.size()) {
                cur.push_back(' ');
                w += glyphAdvance(' ', size);
                i = j + 1;
            } else
                i = j;
        }
        if (!cur.empty() || lines.empty()) lines.push_back(cur);
    };
    for (size_t at = 0; at <= text.size();) {
        const size_t br = text.find("^^", at);
        if (br == std::string::npos) {
            pushWrapped(text.substr(at));
            break;
        }
        pushWrapped(text.substr(at, br - at));
        at = br + 2;
    }
    if (lines.empty()) lines.push_back("");
    const int nlines = (int)lines.size();
    float widest = 0;
    for (auto& ln : lines) widest = std::max(widest, lineWidth(ln, size));
    const float blockTop = boxed ? (boxTop == 0 && boxBottom == 0 ? nlines * size : boxTop) : y + size;
    const float anchor = boxed ? (left + right) * 0.5f : x;
    float pen0 = boxed ? left : x;
    if (!boxed && align == 1) pen0 = x - widest * 0.5f;
    if (!boxed && align == 2) pen0 = x - widest;
    if (info) {
        gmMachine* machine = a_thread->GetMachine();
        info->Set(machine, "left", gmVariable(pen0));
        info->Set(machine, "right", gmVariable(pen0 + widest));
        info->Set(machine, "bottom", gmVariable(blockTop - nlines * size));
        info->Set(machine, "top", gmVariable(blockTop));
        info->Set(machine, "numLines", gmVariable(nlines));
    }
    if (!drawText || g_font.tex <= 0) {
        a_thread->PushFloat(size);
        return GM_OK;
    }
    if (!text.empty()) ++g_textPrints;
    for (int li = 0; li < nlines; ++li) {
        const float baseline = boxed ? blockTop - (li + 1) * size : y - li * size;
        const float lineW = lineWidth(lines[(size_t)li], size);
        float pen = boxed ? (align == 1 ? anchor - lineW * 0.5f : align == 2 ? right - lineW : left) : pen0;
        if (!boxed && align == 1) pen = x - lineW * 0.5f;
        if (!boxed && align == 2) pen = x - lineW;
        const std::string& line = lines[(size_t)li];
        for (size_t i = 0; i < line.size();) {
            std::string name;
            size_t end = 0;
            if (iconTokenAt(line, i, name, end)) {
                const int icon = iconTexture(name);
                emitTexTri(list, icon, pen, baseline, 0, 1, pen + size, baseline, 1, 1, pen + size, baseline + size, 1, 0);
                emitTexTri(list, icon, pen, baseline, 0, 1, pen + size, baseline + size, 1, 0, pen, baseline + size, 0, 0);
                pen += size;
                i = end;
                continue;
            }
            const unsigned char ch = (unsigned char)line[i++];
            const auto it = g_font.glyphs.find((int)ch);
            if (it == g_font.glyphs.end()) continue;
            const HostGlyph& g = it->second;
            const float gx = pen + g.bx * size;
            const float gy = baseline + g.yo * size;
            const float gw = g.w * size;
            const float gh = g.h * size;
            emitTexTri(list, g_font.tex, gx, gy, g.u0, g.v1, gx + gw, gy, g.u1, g.v1, gx + gw, gy + gh, g.u1, g.v0);
            emitTexTri(list, g_font.tex, gx, gy, g.u0, g.v1, gx + gw, gy + gh, g.u1, g.v0, gx, gy + gh, g.u0, g.v0);
            pen += g.adv * size;
        }
    }
    a_thread->PushFloat(size);
    return GM_OK;
}

gmVariable rectShape(gmMachine* machine, float x1, float y1, float x2, float y2, int type) {
    gmTableObject* shape = machine->AllocTableObject();
    gmTableObject* points = machine->AllocTableObject();
    const float xs[4] = {x1, x2, x2, x1};
    const float ys[4] = {y1, y1, y2, y2};
    for (int i = 0; i < 4; ++i) {
        gmTableObject* point = machine->AllocTableObject();
        point->Set(machine, "x", gmVariable(xs[i]));
        point->Set(machine, "y", gmVariable(ys[i]));
        points->Set(machine, i, gmVariable(point));
    }
    shape->Set(machine, "type", gmVariable(type));
    shape->Set(machine, "points", gmVariable(points));
    return gmVariable(shape);
}

int GM_CDECL gm_drawRect(gmThread* a_thread) {
    a_thread->Push(rectShape(a_thread->GetMachine(), a_thread->ParamFloatOrInt(0, 0.0f), a_thread->ParamFloatOrInt(1, 0.0f),
                             a_thread->ParamFloatOrInt(2, 0.0f), a_thread->ParamFloatOrInt(3, 0.0f), 2));
    return GM_OK;
}

int GM_CDECL gm_drawFilledRect(gmThread* a_thread) {
    emitQuad(videoList(a_thread->GetMachine()), a_thread->ParamFloatOrInt(0, 0.0f), a_thread->ParamFloatOrInt(1, 0.0f),
             a_thread->ParamFloatOrInt(2, 0.0f), a_thread->ParamFloatOrInt(3, 0.0f));
    return GM_OK;
}

gmVariable roundedShape(gmMachine* machine, float x, float y, float w, float h, float curve, int quality, bool filled, float z) {
    if (quality < 8) quality = 32;
    if (curve <= 0.0f) curve = 1.0f;
    gmTableObject* points = machine->AllocTableObject();
    int index = 0;
    if (filled) {
        gmTableObject* center = machine->AllocTableObject();
        center->Set(machine, "x", gmVariable(x));
        center->Set(machine, "y", gmVariable(y));
        center->Set(machine, "z", gmVariable(z));
        points->Set(machine, index++, gmVariable(center));
    }
    const float hw = w * 0.5f, hh = h * 0.5f;
    for (int i = 0; i <= quality; ++i) {
        if (i == quality) {
            points->Set(machine, index++, points->Get(filled ? 1 : 0));
            break;
        }
        const float ang = 6.283185307179586f * (float)i / (float)quality;
        auto powered = [&](float v) { return std::copysign(std::pow(std::fabs(v), curve), v); };
        gmTableObject* point = machine->AllocTableObject();
        point->Set(machine, "x", gmVariable(x + powered(std::cos(ang)) * hw));
        point->Set(machine, "y", gmVariable(y + powered(std::sin(ang)) * hh));
        point->Set(machine, "z", gmVariable(z));
        points->Set(machine, index++, gmVariable(point));
    }
    gmTableObject* shape = machine->AllocTableObject();
    shape->Set(machine, "points", gmVariable(points));
    shape->Set(machine, "type", gmVariable(filled ? 5 : 2));
    return gmVariable(shape);
}

int GM_CDECL gm_drawFilledRoundRect(gmThread* a_thread) {
    const float curve = a_thread->ParamFloatOrInt(6, 0.07f);
    const int quality = (int)a_thread->ParamFloatOrInt(7, 32.0f);
    a_thread->Push(roundedShape(a_thread->GetMachine(), a_thread->ParamFloatOrInt(1, 0.0f), a_thread->ParamFloatOrInt(2, 0.0f),
                                a_thread->ParamFloatOrInt(4, 1.0f), a_thread->ParamFloatOrInt(5, 1.0f), curve, quality, true,
                                a_thread->ParamFloatOrInt(3, 0)));
    return GM_OK;
}

int GM_CDECL gm_drawFilledHalfRoundRect(gmThread* a_thread) {
    gmMachine* machine = a_thread->GetMachine();
    const float x = a_thread->ParamFloatOrInt(1, 0), y = a_thread->ParamFloatOrInt(2, 0);
    const float w = a_thread->ParamFloatOrInt(4, 1), h = a_thread->ParamFloatOrInt(5, 1);
    const gmVariable value = roundedShape(machine, x, y, w, h, a_thread->ParamFloatOrInt(6, 0.5f),
                                         32, true, a_thread->ParamFloatOrInt(3, 0));
    auto* shape = (gmTableObject*)GM_MOBJECT(machine, value.m_value.m_ref);
    auto* points = (gmTableObject*)GM_MOBJECT(machine, shape->Get(machine, "points").m_value.m_ref);
    for (int i = 1; i < points->Count(); ++i) {
        auto* point = (gmTableObject*)GM_MOBJECT(machine, points->Get(i).m_value.m_ref);
        if (fieldFloat(point, machine, "y", y) >= y - h * 0.00001f) continue;
        point->Set(machine, "x", gmVariable(x + std::copysign(w * 0.5f, fieldFloat(point, machine, "x", x) - x)));
        point->Set(machine, "y", gmVariable(y - h * 0.5f));
    }
    a_thread->Push(value);
    return GM_OK;
}

int GM_CDECL gm_drawCircle(gmThread* a_thread) {
    const float radius = a_thread->ParamFloatOrInt(3, 1);
    a_thread->Push(roundedShape(a_thread->GetMachine(), a_thread->ParamFloatOrInt(0, 0), a_thread->ParamFloatOrInt(1, 0),
                                radius * 2, radius * 2, 1, 64, false, a_thread->ParamFloatOrInt(2, 0)));
    return GM_OK;
}

int GM_CDECL gm_drawRoundRect(gmThread* a_thread) {
    const float curve = a_thread->ParamFloatOrInt(6, 0.07f);
    const int quality = (int)a_thread->ParamFloatOrInt(7, 32.0f);
    a_thread->Push(roundedShape(a_thread->GetMachine(), a_thread->ParamFloatOrInt(1, 0.0f), a_thread->ParamFloatOrInt(2, 0.0f),
                                a_thread->ParamFloatOrInt(4, 1.0f), a_thread->ParamFloatOrInt(5, 1.0f), curve, quality, false,
                                a_thread->ParamFloatOrInt(3, 0)));
    return GM_OK;
}

int GM_CDECL gm_drawFilledRectCentered(gmThread* a_thread) {
    const float x = a_thread->ParamFloatOrInt(0, 0.0f);
    const float y = a_thread->ParamFloatOrInt(1, 0.0f);
    const float w = a_thread->ParamFloatOrInt(3, 0.0f);
    const float h = a_thread->ParamFloatOrInt(4, 0.0f);
    emitQuad(videoList(a_thread->GetMachine()), x - w * 0.5f, y - h * 0.5f, x + w * 0.5f, y + h * 0.5f);
    return GM_OK;
}

int GM_CDECL gm_drawFilledPolygon(gmThread* a_thread) {
    gmMachine* machine = a_thread->GetMachine();
    gmTableObject* shape = machine->AllocTableObject();
    gmTableObject* points = machine->AllocTableObject();
    gmTableObject* verts = a_thread->ParamTable(0);
    const int count = (int)a_thread->ParamFloatOrInt(1, 0.0f);
    if (verts) {
        for (int i = 0; i < count; ++i) {
            gmVariable entry = verts->Get(i);
            if (entry.m_type != GM_TABLE) continue;
            auto* point = (gmTableObject*)GM_MOBJECT(machine, entry.m_value.m_ref);
            gmTableObject* copy = machine->AllocTableObject();
            setFloatField(copy, machine, "x", fieldFloat(point, machine, "x", 0.0f));
            setFloatField(copy, machine, "y", fieldFloat(point, machine, "y", 0.0f));
            points->Set(machine, points->Count(), gmVariable(copy));
        }
    }
    shape->Set(machine, "points", gmVariable(points));
    shape->Set(machine, "type", gmVariable(5));
    a_thread->PushTable(shape);
    return GM_OK;
}

int GM_CDECL gm_drawFilledCircle(gmThread* a_thread) {
    gmMachine* machine = a_thread->GetMachine();
    float radius = a_thread->ParamFloatOrInt(3, a_thread->ParamFloatOrInt(2, 1.0f));
    if (radius < 0.05f) radius = 0.05f;
    int segments = 16;
    if (a_thread->GetNumParams() > 4) segments = (int)a_thread->ParamFloatOrInt(4, 16.0f);
    if (segments < 3) segments = 3;
    gmTableObject* points = machine->AllocTableObject();
    gmTableObject* center = machine->AllocTableObject();
    center->Set(machine, "x", gmVariable(0.0f));
    center->Set(machine, "y", gmVariable(0.0f));
    points->Set(machine, 0, gmVariable(center));
    for (int i = 0; i <= segments; ++i) {
        const float angle = (float)i / (float)segments * 6.2831853f;
        gmTableObject* point = machine->AllocTableObject();
        point->Set(machine, "x", gmVariable(std::cos(angle) * radius));
        point->Set(machine, "y", gmVariable(std::sin(angle) * radius));
        points->Set(machine, i + 1, gmVariable(point));
    }
    gmTableObject* shape = machine->AllocTableObject();
    shape->Set(machine, "points", gmVariable(points));
    shape->Set(machine, "type", gmVariable(5));
    bindVideoShapeMethods(machine, shape);
    a_thread->PushTable(shape);
    return GM_OK;
}

int GM_CDECL gm_drawFilledDonut(gmThread* a_thread) {
    gmMachine* machine = a_thread->GetMachine();
    // Cache-first calls update the original mesh; callers may ignore the return value.
    const bool cached = a_thread->GetNumParams() > 0 &&
        (a_thread->ParamType(0) == GM_TABLE || a_thread->ParamType(0) == GM_NULL);
    const int base = cached ? 1 : 0;
    const float x = a_thread->ParamFloatOrInt(base, 0), y = a_thread->ParamFloatOrInt(base + 1, 0);
    const float z = a_thread->ParamFloatOrInt(base + 2, 0);
    const float rx = a_thread->ParamFloatOrInt(base + 3, 0.6f);
    const float ry = a_thread->ParamFloatOrInt(base + 4, rx);
    const float hx = a_thread->ParamFloatOrInt(base + 5, 0.2f) * 0.5f;
    const float hy = a_thread->ParamFloatOrInt(base + 6, hx * 2) * 0.5f;
    const int quality = std::max(4, (int)a_thread->ParamFloatOrInt(base + 7, 22));
    gmTableObject* shape = cached ? a_thread->ParamTable(0) : nullptr;
    if (!shape) {
        shape = machine->AllocTableObject();
        bindVideoShapeMethods(machine, shape);
    }
    const gmVariable existing = shape->Get(machine, "points");
    gmTableObject* points = existing.m_type == GM_TABLE ?
        (gmTableObject*)GM_MOBJECT(machine, existing.m_value.m_ref) : nullptr;
    if (!points || points->Count() != quality * 2) {
        points = machine->AllocTableObject();
        shape->Set(machine, "points", gmVariable(points));
    }
    for (int i = 0; i < quality; ++i) {
        const float angle = i == quality - 1 ? 0 : (float)i / (float)(quality - 1) * 6.283185307179586f;
        const float c = std::cos(angle), s = std::sin(angle);
        for (int side = 0; side < 2; ++side) {
            const int slot = i * 2 + side;
            const gmVariable previous = points->Get(slot);
            gmTableObject* vertex = previous.m_type == GM_TABLE ?
                (gmTableObject*)GM_MOBJECT(machine, previous.m_value.m_ref) : machine->AllocTableObject();
            const float sign = side == 0 ? 1.0f : -1.0f;
            vertex->Set(machine, "x", gmVariable(x + c * (rx + sign * hx)));
            vertex->Set(machine, "y", gmVariable(y + s * (ry + sign * hy)));
            vertex->Set(machine, "z", gmVariable(z));
            points->Set(machine, slot, gmVariable(vertex));
        }
    }
    shape->Set(machine, "type", gmVariable(4));
    a_thread->PushTable(shape);
    return GM_OK;
}

int GM_CDECL gm_textureIsValid(gmThread* a_thread) {
    a_thread->PushInt(1);
    return GM_OK;
}

void pngSize(const char* path, int& w, int& h);

bool loadPng(const uint8_t* data, size_t size, std::vector<uint8_t>& rgba, int& w, int& h) {
    png_image image{};
    image.version = PNG_IMAGE_VERSION;
    if (!png_image_begin_read_from_memory(&image, data, size)) return false;
    image.format = PNG_FORMAT_RGBA;
    rgba.resize(PNG_IMAGE_SIZE(image));
    if (!png_image_finish_read(&image, nullptr, rgba.data(), 0, nullptr)) {
        png_image_free(&image);
        return false;
    }
    w = (int)image.width;
    h = (int)image.height;
    return w > 0 && h > 0;
}

std::unordered_map<std::string, TexRec> g_textures;
std::unordered_map<std::string, std::array<float, 6>> g_texturePalettes;
std::map<std::pair<std::string, std::array<float, 6>>, int> g_paletteTextures;

void colourGeneratedTexture(std::vector<uint8_t>& rgba, const Colour& fill, const Colour& outline) {
    // Generated PNGs encode fill in red, outline in blue, and transparency in green.
    for (size_t i = 0; i + 3 < rgba.size(); i += 4) {
        const float red = rgba[i], blue = rgba[i + 2], coverage = red + blue;
        const float f[] = {fill.r, fill.g, fill.b}, o[] = {outline.r, outline.g, outline.b};
        for (int c = 0; c < 3; ++c)
            rgba[i + c] = coverage > 0 ? (uint8_t)std::clamp(std::lround((f[c] * red + o[c] * blue) * 255 / coverage), 0L, 255L) : 0;
        rgba[i + 3] = (uint8_t)std::lround(rgba[i + 3] * std::min(255.0f, coverage) / 255);
    }
}

TexRec ensureTexture(const std::string& path) {
    const std::string resolved = resolveAssetPath(path);
    auto found = g_textures.find(resolved);
    if (found != g_textures.end() && (found->second.id > 0 || !g_draw || !g_draw->ready())) return found->second;
    TexRec rec;
    pngSize(resolved.c_str(), rec.w, rec.h);
    if (g_vfs && g_draw && g_draw->ready()) {
        const auto bytes = g_vfs->read(resolved);
        std::vector<uint8_t> rgba;
        int w = 0, h = 0;
        if (bytes && loadPng(bytes->data(), bytes->size(), rgba, w, h)) {
            rec.w = w;
            rec.h = h;
            rec.id = g_draw->upload(rgba.data(), w, h);
        }
    }
    if (rec.id > 0 || !g_draw || !g_draw->ready()) g_textures[resolved] = rec;
    return rec;
}

int textureId(const std::string& path) { return ensureTexture(path).id; }

struct StartupScreen {
    const char* path;
    float duration;
    float minimum;
};

// Native PS3 splash states, not the obsolete splash definitions retained in Main.gm.
const std::array<StartupScreen, 5> g_startupScreens{{
    {"PS3_Platformer/images/loadingScreens/warningScreenEN.png", 5000, 5000},
    {"PS3_Platformer/images/loadingScreens/scepresentsTextOnly_English.png", 2000, 300},
    {"PS3_Platformer/images/loadingScreens/santa_monica_studios.png", 2000, 300},
    {"Platformer/EntityPacks/GameStuff/PlayerCheckpoint.png", 2000, 300},
    {"Platformer/images/loadingScreens/disk.png", 2000, 300},
}};
const Colour g_startupBackground{240.0f/255, 227.0f/255, 221.0f/255, 1};
const Colour g_startupInk{76.0f/255, 59.0f/255, 52.0f/255, 1};

struct StartupPresentation {
    size_t index = 0;
    double elapsed = 0;
    bool held = false;

    explicit StartupPresentation(bool enabled = true) : index(enabled ? 0 : g_startupScreens.size()) {}
    bool active() const { return index < g_startupScreens.size() || held; }

    void advance(float ms, bool accept) {
        const bool pressed = accept && !held;
        held = accept;
        if (index >= g_startupScreens.size()) return;
        elapsed += std::max(0.0f, ms);
        const auto& screen = g_startupScreens[index];
        if (elapsed >= screen.duration || (pressed && elapsed >= screen.minimum)) {
            ++index;
            elapsed = 0;
        }
    }
};

bool drawStartupScreen(gmMachine& machine, size_t index) {
    index = std::min(index, g_startupScreens.size() - 1);
    const auto& screen = g_startupScreens[index];
    const TexRec texture = ensureTexture(screen.path);
    if (texture.id <= 0 || !g_draw) return false;
    gmVariable list = machine.GetGlobals()->Get(&machine, "__ss_startupDrawList");
    if (list.m_type != GM_TABLE) {
        list = makeDrawList(&machine, false);
        machine.GetGlobals()->Set(&machine, "__ss_startupDrawList", list);
    }
    callMethod(machine, list, "reset", nullptr, 0, nullptr);
    g_aspectView = true;
    g_draw->addClear(g_startupBackground.r, g_startupBackground.g, g_startupBackground.b, 1);
    auto* table = (gmTableObject*)GM_MOBJECT(&machine, list.m_value.m_ref);
    const float aspect = 16.0f / 9.0f;
    const auto paint = [&](const Colour& colour) {
        listOf(table).colors.back() = {colour.r, colour.g, colour.b, colour.a};
    };
    const auto quad = [&](int handle, float left, float bottom, float right, float top) {
        emitTexTri(table, handle, left, bottom, 0, 1, right, bottom, 1, 1, right, top, 1, 0);
        emitTexTri(table, handle, left, bottom, 0, 1, right, top, 1, 0, left, top, 0, 0);
    };
    const auto print = [&](const char* text, float baseline, float size) {
        const gmVariable args[] = {
            gmVariable(0.0f), gmVariable(baseline), gmVariable(0.0f),
            gmVariable(machine.AllocStringObject(text)), gmVariable(size), gmVariable(1)
        };
        callMethod(machine, list, "print", args, 6, nullptr);
    };
    if (index == 3) {
        paint(g_startupInk);
        quad(texture.id, -0.090168f, -0.070457f, 0.090168f, 0.109879f);
        print("Queasy Games", -0.096977f, 0.0663f);
    } else if (index == 4) {
        quad(texture.id, -0.1f, -0.1f, 0.1f, 0.1f);
        paint(g_startupInk);
        print("Do not turn off the PlayStation\xAE" "3 system while this icon is displayed.", -0.2053f, 0.039f);
    } else {
        if (index != 2) paint(g_startupInk);
        const float height = std::min(1.0f, aspect * texture.h / texture.w);
        const float width = height * texture.w / texture.h;
        quad(texture.id, -width/2, -height/2, width/2, height/2);
        if (index == 1) {
            print("\xA9" "2012 Sony Computer Entertainment America LLC.", -0.4028f, 0.0288f);
            print("Sound Shapes is a trademark of Sony Computer Entertainment America LLC.", -0.4378f, 0.0288f);
        }
    }
    paint({1, 1, 1, 1});
    const TexRec vignette = ensureTexture("PS3_Platformer/images/MainMenu/vignette.png");
    if (vignette.id > 0) quad(vignette.id, -aspect/2, -0.5f, aspect/2, 0.5f);
    return vignette.id > 0;
}

int generatedPaletteTexture(gmMachine* machine, gmTableObject* texture, gmTableObject* palette) {
    if (!texture || !palette || !g_vfs || !g_draw || !g_draw->ready()) return 0;
    const gmVariable path = texture->Get(machine, "path");
    const gmVariable fillName = palette->Get(machine, "_hostPaletteFill");
    const gmVariable outlineName = palette->Get(machine, "_hostPaletteOutline");
    if (path.m_type != GM_STRING || fillName.m_type != GM_STRING || outlineName.m_type != GM_STRING) return 0;
    const std::string resolved = resolveAssetPath(((gmStringObject*)GM_MOBJECT(machine, path.m_value.m_ref))->GetString());
    Colour fill{}, outline{};
    schemeColour(((gmStringObject*)GM_MOBJECT(machine, fillName.m_value.m_ref))->GetString(), fill);
    schemeColour(((gmStringObject*)GM_MOBJECT(machine, outlineName.m_value.m_ref))->GetString(), outline);
    const auto key = std::make_pair(resolved, std::array<float, 6>{fill.r, fill.g, fill.b, outline.r, outline.g, outline.b});
    auto cached = g_paletteTextures.find(key);
    if (cached == g_paletteTextures.end()) {
        const auto bytes = g_vfs->read(resolved);
        std::vector<uint8_t> rgba;
        int w = 0, h = 0;
        if (!bytes || !loadPng(bytes->data(), bytes->size(), rgba, w, h)) return 0;
        colourGeneratedTexture(rgba, fill, outline);
        const int handle = g_draw->upload(rgba.data(), w, h);
        if (handle <= 0) return 0;
        cached = g_paletteTextures.emplace(key, handle).first;
    }
    return cached->second;
}

int GM_CDECL gm_dlSetTextureSubImg(gmThread* a_thread) {
    auto* self = thisTable(a_thread);
    if (!self) return GM_OK;
    auto& state = listOf(self);
    state.paletteSource = state.paletteTexture = 0;
    auto* texture = a_thread->ParamTable(0);
    const int handle = generatedPaletteTexture(a_thread->GetMachine(), texture, a_thread->ParamTable(1));
    if (handle <= 0) return GM_OK;
    state.paletteSource = (int)fieldFloat(texture, a_thread->GetMachine(), "handle", 0);
    state.paletteTexture = handle;
    return GM_OK;
}

int GM_CDECL gm_createTextBubble(gmThread* a_thread) {
    gmMachine* machine = a_thread->GetMachine();
    gmTableObject* texture = a_thread->ParamTable(0);
    const float left = a_thread->ParamFloatOrInt(1, 0), middleX = a_thread->ParamFloatOrInt(2, 1);
    const float right = a_thread->ParamFloatOrInt(3, 0), top = a_thread->ParamFloatOrInt(4, 0);
    const float middleY = a_thread->ParamFloatOrInt(5, 1), bottom = a_thread->ParamFloatOrInt(6, 0);
    const float width = std::max(1.0f, left + a_thread->ParamFloatOrInt(7, middleX) + right);
    const float height = std::max(1.0f, top + a_thread->ParamFloatOrInt(8, middleY) + bottom);
    const float tw = std::max(1.0f, fieldFloat(texture, machine, "w", left + middleX + right));
    const float th = std::max(1.0f, fieldFloat(texture, machine, "h", top + middleY + bottom));
    const float x[] = {0, std::min(0.5f, left / width), std::max(0.5f, 1 - right / width), 1};
    const float y[] = {0, std::min(0.5f, bottom / height), std::max(0.5f, 1 - top / height), 1};
    const float u[] = {0, left / tw, (left + middleX) / tw, (left + middleX + right) / tw};
    const float v[] = {(top + middleY + bottom) / th, (top + middleY) / th, top / th, 0};
    gmTableObject* shape = machine->AllocTableObject();
    gmTableObject* points = machine->AllocTableObject();
    shape->Set(machine, "type", gmVariable(6));
    shape->Set(machine, "points", gmVariable(points));
    for (int row = 0; row < 3; ++row) {
        for (int column = 0; column < 3; ++column) {
            const int cx[] = {column, column + 1, column + 1, column};
            const int cy[] = {row, row, row + 1, row + 1};
            for (int corner = 0; corner < 4; ++corner) {
                gmTableObject* point = machine->AllocTableObject();
                point->Set(machine, "x", gmVariable(x[cx[corner]]));
                point->Set(machine, "y", gmVariable(y[cy[corner]]));
                point->Set(machine, "u", gmVariable(u[cx[corner]]));
                point->Set(machine, "v", gmVariable(v[cy[corner]]));
                points->Set(machine, points->Count(), gmVariable(point));
            }
        }
    }
    a_thread->PushTable(shape);
    return GM_OK;
}

int GM_CDECL gm_videoLoadTexture(gmThread* a_thread) {
    const char* path = a_thread->ParamString(0, "");
    gmMachine* machine = a_thread->GetMachine();
    gmTableObject* info = nullptr;
    for (int i = a_thread->GetNumParams() - 1; i >= 0; --i) {
        if (a_thread->Param(i).m_type != GM_TABLE) continue;
        info = (gmTableObject*)GM_MOBJECT(machine, a_thread->Param(i).m_value.m_ref);
        break;
    }
    int w = 0, h = 0, bpp = 32;
    if (g_vfs && path && path[0]) {
        const auto bytes = g_vfs->read(path);
        if (bytes && bytes->size() >= 26 && (*bytes)[0] == 0x89) {
            const uint8_t* p = bytes->data();
            w = (p[16] << 24) | (p[17] << 16) | (p[18] << 8) | p[19];
            h = (p[20] << 24) | (p[21] << 16) | (p[22] << 8) | p[23];
            if (p[25] == 2) bpp = 24;
            else if (p[25] == 0 || p[25] == 3) bpp = 8;
        }
    }
    if (info) {
        info->Set(machine, "width", gmVariable(w));
        info->Set(machine, "height", gmVariable(h));
        info->Set(machine, "bpp", gmVariable(bpp));
    }
    textureId(path ? path : "");
    return GM_OK;
}

void pngSize(const char* path, int& w, int& h) {
    w = 128;
    h = 128;
    if (!g_vfs || !path) return;
    const auto bytes = g_vfs->read(path);
    if (!bytes || bytes->size() < 24) return;
    const uint8_t* p = bytes->data();
    if (p[0] != 0x89 || p[1] != 'P' || p[2] != 'N' || p[3] != 'G') return;
    w = (p[16] << 24) | (p[17] << 16) | (p[18] << 8) | p[19];
    h = (p[20] << 24) | (p[21] << 16) | (p[22] << 8) | p[23];
    if (w <= 0 || h <= 0) {
        w = 128;
        h = 128;
    }
}

int GM_CDECL gm_getDimensions(gmThread* a_thread) {
    gmMachine* machine = a_thread->GetMachine();
    gmTableObject* self = thisTable(a_thread);
    float w = self ? fieldFloat(self, machine, "w", 0.0f) : 0.0f;
    float h = self ? fieldFloat(self, machine, "h", 0.0f) : 0.0f;
    if (w <= 0.0f || h <= 0.0f) {
        int iw = 128, ih = 128;
        if (self) {
            gmVariable path = self->Get(machine, "path");
            if (path.m_type == GM_STRING) pngSize(((gmStringObject*)GM_MOBJECT(machine, path.m_value.m_ref))->GetString(), iw, ih);
        }
        w = (float)iw;
        h = (float)ih;
    }
    a_thread->Push(makeVec(machine, w, h));
    return GM_OK;
}

int GM_CDECL gm_dlDrawTexture(gmThread* a_thread) {
    gmTableObject* self = thisTable(a_thread);
    if (!self) return GM_OK;
    gmMachine* machine = a_thread->GetMachine();
    std::vector<float> nums;
    int handle = 0;
    bool wantedTex = false;
    for (int i = 0; i < a_thread->GetNumParams(); ++i) {
        const gmVariable& value = a_thread->Param(i);
        if (value.m_type == GM_INT || value.m_type == GM_FLOAT) nums.push_back(a_thread->ParamFloatOrInt(i, 0.0f));
        else if (value.m_type == GM_STRING && handle <= 0) {
            const char* path = a_thread->ParamString(i, "");
            handle = textureId(path ? path : "");
            wantedTex = true;
        } else if (value.m_type == GM_TABLE) {
            auto* texture = (gmTableObject*)GM_MOBJECT(machine, value.m_value.m_ref);
            gmVariable path = texture->Get(machine, "path");
            const bool hasPath = path.m_type == GM_STRING;
            const bool hasHandle = texture->Get(machine, "handle").m_type == GM_INT || texture->Get(machine, "handle").m_type == GM_FLOAT;
            // drawTextureByHandle also receives the quad shape. That table has no
            // texture fields; treating it as the texture clears the real handle
            // and the note draws as a solid quad.
            if (!hasPath && !hasHandle) continue;
            wantedTex = true;
            handle = (int)fieldFloat(texture, machine, "handle", 0.0f);
            if (handle <= 0 && hasPath) {
                TexRec rec = ensureTexture(((gmStringObject*)GM_MOBJECT(machine, path.m_value.m_ref))->GetString());
                handle = rec.id;
                texture->Set(machine, "handle", gmVariable(handle));
            }
            if (const int paletted = generatedPaletteTexture(machine, texture, texture); paletted > 0) handle = paletted;
        }
    }
    if (wantedTex && handle <= 0) return GM_OK;
    const auto& state = listOf(self);
    if (handle == state.paletteSource && state.paletteTexture > 0) handle = state.paletteTexture;
    float xy[8];
    if (nums.size() >= 8) {
        for (int i = 0; i < 8; ++i) xy[i] = nums[(size_t)i];
    } else if (nums.size() >= 4) {
        const float x = nums[0], y = nums[1], w = nums[2], h = nums[3];
        float q[8] = {x, y, x + w, y, x + w, y + h, x, y + h};
        for (int i = 0; i < 8; ++i) xy[i] = q[i];
    } else return GM_OK;
    const float uv[8] = {0, 1, 1, 1, 1, 0, 0, 0};
    emitTexTri(self, handle, xy[0], xy[1], uv[0], uv[1], xy[2], xy[3], uv[2], uv[3], xy[4], xy[5], uv[4], uv[5]);
    emitTexTri(self, handle, xy[0], xy[1], uv[0], uv[1], xy[4], xy[5], uv[4], uv[5], xy[6], xy[7], uv[6], uv[7]);
    return GM_OK;
}

int GM_CDECL gm_animNop(gmThread* a_thread) {
    (void)a_thread;
    return GM_OK;
}

int GM_CDECL gm_animSetPlayTime(gmThread* a_thread) {
    if (HostAnim* anim = hostAnimFromTable(thisTable(a_thread), a_thread->GetMachine()))
        anim->playMs = a_thread->ParamFloatOrInt(0, 0.0f);
    return GM_OK;
}

int GM_CDECL gm_animPlay(gmThread* a_thread) {
    gmTableObject* self = thisTable(a_thread);
    if (HostAnim* anim = hostAnimFromTable(self, a_thread->GetMachine())) {
        anim->playing = true;
        anim->once = false;
    }
    return GM_OK;
}

int GM_CDECL gm_animPlayOnce(gmThread* a_thread) {
    gmTableObject* self = thisTable(a_thread);
    if (HostAnim* anim = hostAnimFromTable(self, a_thread->GetMachine())) {
        anim->playing = true;
        anim->once = true;
        const int n = (int)anim->frames.size();
        if (anim->reversed) {
            anim->acc = animDuration(*anim);
            anim->cur = n > 0 ? n - 1 : 0;
        } else {
            anim->acc = 0;
            anim->cur = 0;
        }
    }
    return GM_OK;
}

int GM_CDECL gm_animPause(gmThread* a_thread) {
    gmTableObject* self = thisTable(a_thread);
    if (HostAnim* anim = hostAnimFromTable(self, a_thread->GetMachine())) anim->playing = false;
    return GM_OK;
}

int GM_CDECL gm_animIsPlaying(gmThread* a_thread) {
    HostAnim* anim = hostAnimFromTable(thisTable(a_thread), a_thread->GetMachine());
    a_thread->PushInt(anim && anim->playing ? 1 : 0);
    return GM_OK;
}

int GM_CDECL gm_animIsPaused(gmThread* a_thread) {
    HostAnim* anim = hostAnimFromTable(thisTable(a_thread), a_thread->GetMachine());
    a_thread->PushInt(anim && !anim->playing ? 1 : 0);
    return GM_OK;
}

int GM_CDECL gm_animSetPlayPosition(gmThread* a_thread) {
    HostAnim* anim = hostAnimFromTable(thisTable(a_thread), a_thread->GetMachine());
    if (!anim) return GM_OK;
    double pos = a_thread->ParamFloatOrInt(0, 0.0f);
    const double dur = animDuration(*anim);
    if (pos < 0.0) pos = 0.0;
    if (pos > dur) pos = dur;
    anim->acc = pos;
    placeAnimFrame(*anim);
    return GM_OK;
}

int GM_CDECL gm_animGetPlayPosition(gmThread* a_thread) {
    HostAnim* anim = hostAnimFromTable(thisTable(a_thread), a_thread->GetMachine());
    a_thread->PushFloat(anim ? (float)anim->acc : 0.0f);
    return GM_OK;
}

int GM_CDECL gm_animSetReversed(gmThread* a_thread) {
    if (HostAnim* anim = hostAnimFromTable(thisTable(a_thread), a_thread->GetMachine()))
        anim->reversed = a_thread->ParamFloatOrInt(0, 0.0f) != 0.0f;
    return GM_OK;
}

int GM_CDECL gm_animIsReversed(gmThread* thread) {
    const HostAnim* anim = hostAnimFromTable(thisTable(thread), thread->GetMachine());
    thread->PushInt(anim && anim->reversed ? 1 : 0);
    return GM_OK;
}

int GM_CDECL gm_animCurrentFrame(gmThread* a_thread) {
    HostAnim* anim = hostAnimFromTable(thisTable(a_thread), a_thread->GetMachine());
    a_thread->PushInt(anim ? anim->cur : 0);
    return GM_OK;
}

int GM_CDECL gm_animNumFrames(gmThread* thread) {
    const HostAnim* anim = hostAnimFromTable(thisTable(thread), thread->GetMachine());
    thread->PushInt(anim ? (int)anim->frames.size() : 0);
    return GM_OK;
}

int GM_CDECL gm_animSetCurrentFrame(gmThread* a_thread) {
    HostAnim* anim = hostAnimFromTable(thisTable(a_thread), a_thread->GetMachine());
    if (!anim || anim->frames.empty()) return GM_OK;
    int frame = (int)a_thread->ParamFloatOrInt(0, 0.0f);
    if (frame < 0) frame = 0;
    if (frame >= (int)anim->frames.size()) frame = (int)anim->frames.size() - 1;
    anim->cur = frame;
    const double dur = animDuration(*anim);
    anim->acc = dur * ((double)frame / (double)anim->frames.size());
    return GM_OK;
}

int GM_CDECL gm_animIsDone(gmThread* a_thread) {
    gmTableObject* self = thisTable(a_thread);
    int done = 1;
    if (HostAnim* anim = hostAnimFromTable(self, a_thread->GetMachine())) {
        const int n = (int)anim->frames.size();
        if (anim->playing) done = 0;
        else if (n < 2) done = 1;
        else if (anim->reversed) done = anim->cur <= 0 ? 1 : 0;
        else done = anim->cur + 1 >= n ? 1 : 0;
    }
    a_thread->PushInt(done);
    return GM_OK;
}

int GM_CDECL gm_animWidth(gmThread* a_thread) {
    gmTableObject* self = thisTable(a_thread);
    HostAnim* anim = hostAnimFromTable(self, a_thread->GetMachine());
    a_thread->PushInt(anim ? anim->srcW : (self ? (int)fieldFloat(self, a_thread->GetMachine(), "w", 128.0f) : 128));
    return GM_OK;
}

int GM_CDECL gm_animHeight(gmThread* a_thread) {
    gmTableObject* self = thisTable(a_thread);
    HostAnim* anim = hostAnimFromTable(self, a_thread->GetMachine());
    a_thread->PushInt(anim ? anim->srcH : (self ? (int)fieldFloat(self, a_thread->GetMachine(), "h", 128.0f) : 128));
    return GM_OK;
}

int GM_CDECL gm_animTextureExt(gmThread* thread) {
    // Host frames occupy their entire texture, without the retail atlas padding.
    thread->Push(makeVec(thread->GetMachine(), 1, 1));
    return GM_OK;
}

int GM_CDECL gm_animSetShape(gmThread* thread) {
    if (auto* anim = thisTable(thread))
        anim->Set(thread->GetMachine(), "_hostShape",
                  thread->GetNumParams() ? thread->Param(0) : gmVariable(GM_NULL, 0));
    return GM_OK;
}

void bindHostAnimMethods(gmMachine* machine, gmTableObject* anim) {
    bindMethod(machine, anim, "getTextureExt", gm_animTextureExt);
    bindMethod(machine, anim, "setShape", gm_animSetShape);
    bindMethod(machine, anim, "finishLoad", gm_animNop);
    bindMethod(machine, anim, "playOnceHide", gm_animPlayOnce);
    bindMethod(machine, anim, "play", gm_animPlay);
    bindMethod(machine, anim, "playOnce", gm_animPlayOnce);
    bindMethod(machine, anim, "pause", gm_animPause);
    bindMethod(machine, anim, "stop", gm_animPause);
    bindMethod(machine, anim, "setPlayTime", gm_animSetPlayTime);
    bindMethod(machine, anim, "setPlayPosition", gm_animSetPlayPosition);
    bindMethod(machine, anim, "getPlayPosition", gm_animGetPlayPosition);
    bindMethod(machine, anim, "setIsReversed", gm_animSetReversed);
    bindMethod(machine, anim, "isReversed", gm_animIsReversed);
    bindMethod(machine, anim, "isPlaying", gm_animIsPlaying);
    bindMethod(machine, anim, "isPaused", gm_animIsPaused);
    bindMethod(machine, anim, "getCurrentFrame", gm_animCurrentFrame);
    bindMethod(machine, anim, "getNumFrames", gm_animNumFrames);
    bindMethod(machine, anim, "setCurrentFrame", gm_animSetCurrentFrame);
    bindMethod(machine, anim, "isDone", gm_animIsDone);
    bindMethod(machine, anim, "getSourcePixelWidth", gm_animWidth);
    bindMethod(machine, anim, "getSourcePixelHeight", gm_animHeight);
}

int GM_CDECL gm_loadAnimation(gmThread* a_thread) {
    gmMachine* machine = a_thread->GetMachine();
    std::string path = a_thread->ParamString(0, "");
    if (path.rfind("Platformer/", 0) == 0 && g_vfs) {
        const std::string ps3 = "PS3_Platformer/" + path.substr(std::string("Platformer/").size());
        if (g_vfs->exists(ps3)) path = ps3;
    }
    path = resolveAssetPath(path);

    HostAnim loaded;
    indexedDefaultPalette(loaded.pal);
    loaded.path = path;
    const auto cached = g_animCache.find(path);
    if (cached != g_animCache.end() && cached->second >= 0 && cached->second < (int)g_hostAnims.size()) {
        const HostAnim& src = g_hostAnims[(size_t)cached->second];
        loaded.frames = src.frames;
        loaded.frameW = src.frameW;
        loaded.frameH = src.frameH;
        loaded.index = src.index;
        loaded.srcW = src.srcW;
        loaded.srcH = src.srcH;
        loaded.indexed = src.indexed;
        std::memcpy(loaded.pal, src.pal, sizeof(loaded.pal));
    } else if (g_vfs) {
        const auto bytes = g_vfs->read(path);
        if (bytes) {
            const FsaFile file = parseFsa(bytes->data(), bytes->size());
            // BCI art needs platform normalization; embedded PNG dimensions are already logical pixels.
            const int resolutionScale = path.rfind("PS3_Platformer/", 0) == 0 ? 1 : 2;
            for (auto& frame : file.frames) {
                loaded.rgbaCache.push_back(std::move(frame.rgba));
                int handle = 0;
                if (g_draw && g_draw->ready() && !loaded.rgbaCache.back().empty())
                    handle = g_draw->upload(loaded.rgbaCache.back().data(), frame.width, frame.height);
                loaded.frames.push_back(handle);
                loaded.index.push_back(std::move(frame.index));
                loaded.frameW.push_back(frame.width);
                loaded.frameH.push_back(frame.height);
                if (!loaded.index.back().empty()) loaded.indexed = true;
                if (frame.width > 1) loaded.srcW = frame.png ? frame.width : frame.width * resolutionScale;
                if (frame.height > 1) loaded.srcH = frame.png ? frame.height : frame.height * resolutionScale / 2;
            }
        } else
            machine->GetLog().LogEntry("missing animation %s", path.c_str());
        g_animCache[path] = (int)g_hostAnims.size();
    }

    const int id = (int)g_hostAnims.size();
    g_hostAnims.push_back(std::move(loaded));
    HostAnim& hostAnim = g_hostAnims.back();

    gmTableObject* anim = machine->AllocTableObject();
    anim->Set(machine, "_hostAnim", gmVariable(id));
    anim->Set(machine, "path", gmVariable(machine->AllocStringObject(path.c_str())));
    anim->Set(machine, "w", gmVariable((float)hostAnim.srcW));
    anim->Set(machine, "h", gmVariable((float)hostAnim.srcH));
    bindHostAnimMethods(machine, anim);
    a_thread->PushTable(anim);
    return GM_OK;
}

void applyAnimationScheme(gmThread* a_thread, int animIndex, int fillIndex, int outIndex) {
    if (animIndex < 0 || fillIndex < 0 || outIndex < 0) return;
    if (a_thread->ParamType(animIndex) != GM_TABLE) return;
    gmTableObject* animTable = (gmTableObject*)GM_MOBJECT(a_thread->GetMachine(), a_thread->Param(animIndex).m_value.m_ref);
    HostAnim* anim = hostAnimFromTable(animTable, a_thread->GetMachine());
    if (!anim) return;
    Colour fill{};
    Colour outline{};
    if (!schemeColour(a_thread->ParamString(fillIndex, ""), fill)) fill = {1, 1, 1, 1};
    if (!schemeColour(a_thread->ParamString(outIndex, ""), outline)) outline = {0.1f, 0.1f, 0.12f, 1};
    schemePalette(anim->pal, fill.r, fill.g, fill.b, outline.r, outline.g, outline.b);
    if (anim->indexed) recolorHostAnim(*anim);
}

int GM_CDECL gm_setAnimationPaletteColour(gmThread* a_thread) {
    if (a_thread->GetNumParams() < 3) return GM_OK;
    applyAnimationScheme(a_thread, 0, 2, 1);
    return GM_OK;
}

int GM_CDECL gm_setGeneratedPaletteColour(gmThread* a_thread) {
    if (a_thread->GetNumParams() < 3) return GM_OK;
    if (a_thread->ParamType(0) == GM_TABLE) {
        auto* table = a_thread->ParamTable(0);
        if (hostAnimFromTable(table, a_thread->GetMachine())) applyAnimationScheme(a_thread, 0, 1, 2);
        else {
            table->Set(a_thread->GetMachine(), "_hostPaletteFill", a_thread->Param(1));
            table->Set(a_thread->GetMachine(), "_hostPaletteOutline", a_thread->Param(2));
        }
    } else if (a_thread->ParamType(0) == GM_STRING && g_vfs && g_draw && g_draw->ready()) {
        const std::string path = resolveAssetPath(a_thread->ParamString(0, ""));
        const TexRec texture = ensureTexture(path);
        if (texture.id <= 0) return GM_OK;
        Colour fill{}, outline{};
        schemeColour(a_thread->ParamString(1, ""), fill);
        schemeColour(a_thread->ParamString(2, ""), outline);
        const std::array<float, 6> colours{fill.r, fill.g, fill.b, outline.r, outline.g, outline.b};
        const auto cached = g_texturePalettes.find(path);
        if (cached != g_texturePalettes.end() && cached->second == colours) return GM_OK;
        const auto bytes = g_vfs->read(path);
        std::vector<uint8_t> rgba;
        int w = 0, h = 0;
        if (bytes && loadPng(bytes->data(), bytes->size(), rgba, w, h)) {
            colourGeneratedTexture(rgba, fill, outline);
            g_draw->replace(texture.id, rgba.data(), w, h);
            g_texturePalettes[path] = colours;
        }
    }
    return GM_OK;
}

int GM_CDECL gm_videoUnloadTextureByHandle(gmThread* a_thread) {
    if (a_thread->GetNumParams() < 1) return GM_OK;
    const gmVariable& value = a_thread->Param(0);
    if (value.m_type == GM_TABLE) {
        auto* tex = (gmTableObject*)GM_MOBJECT(a_thread->GetMachine(), value.m_value.m_ref);
        (void)fieldFloat(tex, a_thread->GetMachine(), "handle", 0.0f);
    }
    return GM_OK;
}

int GM_CDECL gm_getTexture(gmThread* a_thread) {
    gmMachine* machine = a_thread->GetMachine();
    gmTableObject* texture = machine->AllocTableObject();
    const char* path = a_thread->ParamString(0, "");
    const std::string resolved = resolveAssetPath(path ? path : "");
    const TexRec rec = ensureTexture(resolved);
    path = resolved.c_str();
    texture->Set(machine, "path", gmVariable(machine->AllocStringObject(path ? path : "")));
    texture->Set(machine, "w", gmVariable((float)rec.w));
    texture->Set(machine, "h", gmVariable((float)rec.h));
    texture->Set(machine, "handle", gmVariable(rec.id));
    bindMethod(machine, texture, "isValid", gm_textureIsValid);
    bindMethod(machine, texture, "getDimensions", gm_getDimensions);
    a_thread->PushTable(texture);
    return GM_OK;
}

void ensureVideoLibrary(gmMachine& machine) {
    gmTableObject* video = videoList(&machine);
    if (!video) {
        video = machine.AllocTableObject();
        machine.GetGlobals()->Set(&machine, "Video", gmVariable(video));
    }
    auto bindVideoFn = [&](const char* name, gmCFunction fn) {
        if (video->Get(&machine, name).m_type != GM_FUNCTION) bindMethod(&machine, video, name, fn);
    };
    bindVideoFn("getTexture", gm_getTexture);
    bindVideoFn("loadTexture", gm_videoLoadTexture);
    bindVideoFn("unloadTextureByHandle", gm_videoUnloadTextureByHandle);
    bindVideoFn("unloadTexture", gm_videoUnloadTextureByHandle);
    bindVideoFn("createDrawList", gm_createDrawList);
    bindVideoFn("createDynamicDrawList", gm_createDrawList);
    bindVideoFn("loadAnimation", gm_loadAnimation);
    bindVideoFn("beginShape", gm_videoBeginShape);
    bindVideoFn("createPalette", gm_stubTable);
    bindVideoFn("getScreenViewScale", gm_getScreenViewScale);
    bindVideoFn("setScreenViewScale", gm_setScreenViewScale);
    bindDrawSurface(&machine, video);
    ensureVideoDrawList(&machine);
}

int GM_CDECL gm_processCount(gmThread* a_thread) {
    a_thread->PushInt((int)g_processStack.size());
    return GM_OK;
}

int GM_CDECL gm_setIsInputEnabled(gmThread* a_thread) {
    g_inputEnabled = a_thread->ParamFloatOrInt(0, 1.0f) != 0.0f;
    return GM_OK;
}

int GM_CDECL gm_lfoSetRate(gmThread* a_thread) {
    gmTableObject* self = thisTable(a_thread);
    if (self) setFloatField(self, a_thread->GetMachine(), "rate", a_thread->ParamFloatOrInt(0, 700.0f));
    return GM_OK;
}

int GM_CDECL gm_lfoUpdate(gmThread* a_thread) {
    gmTableObject* self = thisTable(a_thread);
    if (!self) return GM_OK;
    gmMachine* machine = a_thread->GetMachine();
    const float rate = fieldFloat(self, machine, "rate", 700.0f);
    float phase = fieldFloat(self, machine, "phase", 0.0f) + a_thread->ParamFloatOrInt(0, 0.0f);
    if (rate > 0.0f) {
        phase = std::fmod(phase, rate);
        if (phase < 0.0f) phase += rate;
    }
    const float t = rate > 0.0f ? phase / rate : 0.0f;
    const float value = t < 0.5f ? t * 2.0f : (1.0f - t) * 2.0f;
    setFloatField(self, machine, "phase", phase);
    setFloatField(self, machine, "value", value);
    return GM_OK;
}

int GM_CDECL gm_lfoGetValue(gmThread* a_thread) {
    gmTableObject* self = thisTable(a_thread);
    a_thread->PushFloat(self ? fieldFloat(self, a_thread->GetMachine(), "value", 0.0f) : 0.0f);
    return GM_OK;
}

int GM_CDECL gm_triangleLfo(gmThread* a_thread) {
    gmMachine* machine = a_thread->GetMachine();
    gmTableObject* lfo = machine->AllocTableObject();
    setFloatField(lfo, machine, "rate", 700.0f);
    setFloatField(lfo, machine, "phase", 0.0f);
    setFloatField(lfo, machine, "value", 0.0f);
    bindMethod(machine, lfo, "setRate", gm_lfoSetRate);
    bindMethod(machine, lfo, "update", gm_lfoUpdate);
    bindMethod(machine, lfo, "getValue", gm_lfoGetValue);
    a_thread->PushTable(lfo);
    return GM_OK;
}

int GM_CDECL gm_randInt(gmThread* a_thread) {
    int lo = (int)a_thread->ParamFloatOrInt(0, 0.0f);
    int hi = (int)a_thread->ParamFloatOrInt(1, (float)lo);
    if (hi < lo) std::swap(lo, hi);
    const int span = hi - lo + 1;
    a_thread->PushInt(lo + (span > 1 ? std::rand() % span : 0));
    return GM_OK;
}

int GM_CDECL gm_randReal(gmThread* a_thread) {
    float lo = a_thread->ParamFloatOrInt(0, 0.0f);
    float hi = a_thread->ParamFloatOrInt(1, 1.0f);
    if (hi < lo) std::swap(lo, hi);
    const float t = lo + (hi - lo) * (std::rand() / (float)RAND_MAX);
    a_thread->PushFloat(t);
    return GM_OK;
}

int GM_CDECL gm_randDir(gmThread* a_thread) {
    const float ang = (std::rand() / (float)RAND_MAX) * 6.283185307179586f;
    a_thread->Push(makeVec(a_thread->GetMachine(), std::cos(ang), std::sin(ang)));
    return GM_OK;
}

int GM_CDECL gm_randBool(gmThread* a_thread) {
    a_thread->PushInt(std::rand() & 1);
    return GM_OK;
}

int GM_CDECL gm_randSign(gmThread* a_thread) {
    a_thread->PushInt(std::rand() & 1 ? 1 : -1);
    return GM_OK;
}

int GM_CDECL gm_randAngle(gmThread* a_thread) {
    const float ang = (std::rand() / (float)RAND_MAX) * 6.283185307179586f;
    a_thread->PushFloat(ang);
    return GM_OK;
}

void advancePulse(gmTableObject* self, gmMachine* machine, float ms) {
    if (fieldFloat(self, machine, "running", 0.0f) == 0.0f) return;
    const float birth = fieldFloat(self, machine, "birth", 31.0f);
    const float sustain = fieldFloat(self, machine, "sustain", 0.0f);
    const float decay = fieldFloat(self, machine, "decay", 361.0f);
    float elapsed = fieldFloat(self, machine, "elapsed", 0.0f) + ms;
    setFloatField(self, machine, "elapsed", elapsed);
    float value = 0.0f;
    if (elapsed < birth) {
        value = birth > 0.0f ? elapsed / birth : 1.0f;
    } else if (elapsed < birth + sustain) {
        value = 1.0f;
    } else if (elapsed < birth + sustain + decay) {
        const float t = elapsed - birth - sustain;
        value = decay > 0.0f ? 1.0f - t / decay : 0.0f;
    } else {
        self->Set(machine, "running", gmVariable(0));
        self->Set(machine, "done", gmVariable(1));
    }
    setFloatField(self, machine, "value", value);
}

int GM_CDECL gm_pulseSetByTime(gmThread* a_thread) {
    gmTableObject* self = thisTable(a_thread);
    if (!self) return GM_OK;
    gmMachine* machine = a_thread->GetMachine();
    setFloatField(self, machine, "birth", a_thread->ParamFloatOrInt(0, 31.0f));
    setFloatField(self, machine, "decay", a_thread->ParamFloatOrInt(1, 361.0f));
    setFloatField(self, machine, "sustain", 0.0f);
    return GM_OK;
}

int GM_CDECL gm_pulseSetSustainTime(gmThread* a_thread) {
    gmTableObject* self = thisTable(a_thread);
    if (!self) return GM_OK;
    setFloatField(self, a_thread->GetMachine(), "sustain", a_thread->ParamFloatOrInt(0, 0.0f));
    return GM_OK;
}

int GM_CDECL gm_pulsePulse(gmThread* a_thread) {
    gmTableObject* self = thisTable(a_thread);
    if (!self) return GM_OK;
    gmMachine* machine = a_thread->GetMachine();
    setFloatField(self, machine, "elapsed", 0.0f);
    setFloatField(self, machine, "value", 0.0f);
    self->Set(machine, "running", gmVariable(1));
    self->Set(machine, "done", gmVariable(0));
    return GM_OK;
}

int GM_CDECL gm_pulseReset(gmThread* a_thread) {
    gmTableObject* self = thisTable(a_thread);
    if (!self) return GM_OK;
    gmMachine* machine = a_thread->GetMachine();
    setFloatField(self, machine, "elapsed", 0.0f);
    setFloatField(self, machine, "value", 0.0f);
    self->Set(machine, "running", gmVariable(0));
    self->Set(machine, "done", gmVariable(1));
    return GM_OK;
}

int GM_CDECL gm_pulseUpdate(gmThread* a_thread) {
    gmTableObject* self = thisTable(a_thread);
    if (!self) return GM_OK;
    gmMachine* machine = a_thread->GetMachine();
    advancePulse(self, machine, a_thread->ParamFloatOrInt(0, 0.0f));
    a_thread->PushFloat(fieldFloat(self, machine, "value", 0.0f));
    return GM_OK;
}

int GM_CDECL gm_pulseGetValue(gmThread* a_thread) {
    gmTableObject* self = thisTable(a_thread);
    a_thread->PushFloat(self ? fieldFloat(self, a_thread->GetMachine(), "value", 0.0f) : 0.0f);
    return GM_OK;
}

int GM_CDECL gm_pulseGetDir(gmThread* thread) {
    auto* self = thisTable(thread);
    auto* machine = thread->GetMachine();
    int direction = 0;
    if (self && fieldFloat(self, machine, "running", 0) != 0) {
        const float elapsed = fieldFloat(self, machine, "elapsed", 0);
        const float birth = fieldFloat(self, machine, "birth", 31);
        if (elapsed < birth) direction = 1;
        else if (elapsed >= birth + fieldFloat(self, machine, "sustain", 0)) direction = -1;
    }
    thread->PushInt(direction);
    return GM_OK;
}

int GM_CDECL gm_pulseIsDone(gmThread* a_thread) {
    gmTableObject* self = thisTable(a_thread);
    const float done = self ? fieldFloat(self, a_thread->GetMachine(), "done", 0.0f) : 0.0f;
    a_thread->PushInt(done != 0.0f ? 1 : 0);
    return GM_OK;
}

int GM_CDECL gm_pulsePerc(gmThread* a_thread) {
    gmMachine* machine = a_thread->GetMachine();
    gmTableObject* table = machine->AllocTableObject();
    setFloatField(table, machine, "birth", 31.0f);
    setFloatField(table, machine, "sustain", 0.0f);
    setFloatField(table, machine, "decay", 361.0f);
    setFloatField(table, machine, "elapsed", 0.0f);
    setFloatField(table, machine, "value", 0.0f);
    table->Set(machine, "running", gmVariable(0));
    table->Set(machine, "done", gmVariable(1));
    bindMethod(machine, table, "setByTime", gm_pulseSetByTime);
    bindMethod(machine, table, "setByRate", gm_pulseSetByTime);
    bindMethod(machine, table, "setSustainTime", gm_pulseSetSustainTime);
    bindMethod(machine, table, "pulse", gm_pulsePulse);
    bindMethod(machine, table, "reset", gm_pulseReset);
    bindMethod(machine, table, "update", gm_pulseUpdate);
    bindMethod(machine, table, "getValue", gm_pulseGetValue);
    bindMethod(machine, table, "getDir", gm_pulseGetDir);
    bindMethod(machine, table, "isDone", gm_pulseIsDone);
    a_thread->PushTable(table);
    return GM_OK;
}

bool dumpLog(gmMachine& machine) {
    bool first = true;
    bool any = false;
    const char* message;
    while ((message = machine.GetLog().GetEntry(first)) != nullptr) {
        std::fprintf(stderr, "%s\n", message);
        any = true;
    }
    if (any) machine.GetLog().Reset();
    return any;
}

gmThread::State callFunction(gmMachine& machine, gmFunctionObject* fn, const gmVariable& self, const gmVariable* args, int argCount, gmVariable* result) {
    const int exceptions = g_scriptExceptions;
    int id = 0;
    gmThread* thread = machine.CreateThread(&id);
    thread->Push(self);
    thread->PushFunction(fn);
    for (int i = 0; i < argCount; ++i) thread->Push(args[i]);
    gmThread::State state = thread->PushStackFrame(argCount);
    if (fn->m_cFunction && state == gmThread::KILLED) {
        if (result) *result = *(thread->GetTop() - 1);
        machine.Sys_SwitchState(thread, gmThread::KILLED);
    } else if (state == gmThread::RUNNING) {
        state = thread->Sys_Execute(result);
    }
    // KILLED may already have freed the thread. Any other leftover stays in the
    // running list, roots its stack, and is executed again every frame.
    if (state != gmThread::KILLED && state != gmThread::SLEEPING && state != gmThread::BLOCKED && state != gmThread::SYS_PENDING &&
        state != gmThread::EXCEPTION) {
        machine.Sys_SwitchState(thread, gmThread::KILLED);
    }
    return state == gmThread::KILLED && g_scriptExceptions != exceptions ? gmThread::EXCEPTION : state;
}

bool bootMain(gmMachine& machine) {
    gmVariable mainVar = machine.GetGlobals()->Get(&machine, "Main");
    if (mainVar.m_type != GM_FUNCTION) {
        std::fprintf(stderr, "Main is not a function\n");
        return false;
    }
    auto* mainFn = (gmFunctionObject*)GM_MOBJECT(&machine, mainVar.m_value.m_ref);
    gmTableObject* process = machine.AllocTableObject();
    process->Set(&machine, "name", gmVariable(machine.AllocStringObject("Main")));
    installProcessMethods(machine, gmVariable(process));
    gmVariable arg(process);
    gmVariable result;
    result.Nullify();
    const gmThread::State state = callFunction(machine, mainFn, gmVariable(GM_NULL, 0), &arg, 1, &result);
    if (state != gmThread::KILLED) return true;
    machine.GetGlobals()->Set(&machine, "__ss_boot", result);
    if (result.m_type != GM_TABLE) {
        std::fprintf(stderr, "Main did not return a table\n");
        return false;
    }
    auto* table = (gmTableObject*)GM_MOBJECT(&machine, result.m_value.m_ref);
    gmVariable ctor = table->Get(&machine, "constructor");
    if (ctor.m_type != GM_FUNCTION) {
        std::fprintf(stderr, "Main returned no constructor\n");
        return false;
    }
    auto* ctorFn = (gmFunctionObject*)GM_MOBJECT(&machine, ctor.m_value.m_ref);
    gmVariable ignored;
    ignored.Nullify();
    callFunction(machine, ctorFn, result, nullptr, 0, &ignored);
    return true;
}

void runGameCallback(gmMachine& machine, const char* name, const gmVariable* args = nullptr, int count = 0) {
    if (fieldFloat(machine.GetGlobals(), &machine, "__ss_gameCallbacks", 0) == 0) return;
    const gmVariable fn = machine.GetGlobals()->Get(&machine, name);
    if (fn.m_type != GM_FUNCTION) return;
    if (failed(callFunction(machine, (gmFunctionObject*)GM_MOBJECT(&machine, fn.m_value.m_ref),
                            gmVariable(GM_NULL, 0), args, count, nullptr))) dumpLog(machine);
}

gmThread::State callMethod(gmMachine& machine, const gmVariable& self, const char* name, const gmVariable* args, int argCount, gmVariable* result) {
    gmVariable ignored;
    ignored.Nullify();
    if (!result) result = &ignored;
    result->Nullify();
    if (self.m_type != GM_TABLE) return gmThread::EXCEPTION;
    auto* table = (gmTableObject*)GM_MOBJECT(&machine, self.m_value.m_ref);
    gmVariable fn = table->Get(&machine, name);
    gmVariable selfCall = self;
    if (fn.m_type != GM_FUNCTION) {
        gmTableObject* behavior = behaviorForEntityShell(&machine, table);
        if (behavior && behavior != table) {
            fn = behavior->Get(&machine, name);
            selfCall = gmVariable(behavior);
        }
    }
    if (fn.m_type != GM_FUNCTION) return gmThread::KILLED;
    auto* func = (gmFunctionObject*)GM_MOBJECT(&machine, fn.m_value.m_ref);
    return callFunction(machine, func, selfCall, args, argCount, result);
}

bool failed(gmThread::State state) {
    return state == gmThread::EXCEPTION || state == gmThread::SYS_EXCEPTION;
}

bool initFinished(const gmVariable& result) {
    if (result.m_type == GM_INT) return result.m_value.m_int != 0;
    if (result.m_type == GM_FLOAT) return result.m_value.m_float != 0.0f;
    return true;
}

void stepAdditionalProcesses(gmMachine& machine, const gmVariable& active, const char* method,
                             const gmVariable* args, int argc) {
    const auto processes = g_processStack;
    for (size_t index = 0; index < processes.size(); ++index) {
        const gmVariable& value = processes[index];
        if (value.m_type != GM_TABLE || (active.m_type == GM_TABLE && value.m_value.m_ref == active.m_value.m_ref)) continue;
        if (std::none_of(g_processStack.begin(), g_processStack.end(),
                         [&](const gmVariable& current) { return current.m_value.m_ref == value.m_value.m_ref; })) continue;
        auto* table = (gmTableObject*)GM_MOBJECT(&machine, value.m_value.m_ref);
        if (fieldFloat(table, &machine, "_hostTerminated", 0) != 0) continue;
        const bool ready = fieldFloat(table, &machine, "_hostInited", 0) != 0;
        if (std::strcmp(method, "init") == 0) {
            if (ready) continue;
            gmVariable result;
            if (failed(callMethod(machine, value, "init", nullptr, 0, &result))) {
                dumpLog(machine);
                continue;
            }
            if (!initFinished(result)) continue;
            table->Set(&machine, "_hostInited", gmVariable(1));
            const gmVariable shell = table->Get(&machine, "Process");
            if (shell.m_type == GM_TABLE)
                ((gmTableObject*)GM_MOBJECT(&machine, shell.m_value.m_ref))->Set(&machine, "_hostInited", gmVariable(1));
        } else if (ready && fieldFloat(table, &machine, "_hostEnabled", 1) != 0) {
            if ((!std::strcmp(method, "update") || !std::strcmp(method, "postUpdate")) && !processCanUpdate(&machine, value)) continue;
            const int previousLayer = g_processDrawLayer;
            if (fieldFloat(table, &machine, "_hostStealsInputFocus", 0) != 0 &&
                (!std::strcmp(method, "preDraw") || !std::strcmp(method, "draw") || !std::strcmp(method, "postDraw")))
                g_processDrawLayer = (int)index + 1;
            if (failed(callMethod(machine, value, method, args, argc, nullptr))) dumpLog(machine);
            g_processDrawLayer = previousLayer;
        }
    }
}

void pruneTerminatedProcesses(gmMachine& machine) {
    const gmVariable rooted = machine.GetGlobals()->Get(&machine, "__ss_procs");
    auto* procs = rooted.m_type == GM_TABLE ? (gmTableObject*)GM_MOBJECT(&machine, rooted.m_value.m_ref) : nullptr;
    const size_t previousSize = g_processStack.size();
    g_processStack.erase(std::remove_if(g_processStack.begin(), g_processStack.end(), [&](const gmVariable& value) {
        if (value.m_type != GM_TABLE) return true;
        auto* table = (gmTableObject*)GM_MOBJECT(&machine, value.m_value.m_ref);
        if (fieldFloat(table, &machine, "_hostTerminated", 0) == 0) return false;
        destroyPauseProcess(machine, value);
        const gmVariable name = table->Get(&machine, "_hostProc");
        if (procs && name.m_type == GM_STRING) {
            const gmVariable registered = procs->Get(name);
            if (registered.m_type == GM_TABLE && registered.m_value.m_ref == value.m_value.m_ref) {
                gmVariable none;
                none.Nullify();
                procs->Set(&machine, name, none);
            }
        }
        return true;
    }), g_processStack.end());
    if (g_processStack.size() != previousSize) rootProcessStack(machine);
}

gmVariable startLevel(gmMachine& machine, Vfs& vfs, const std::string& level, const std::string& path, const std::string& mode) {
    gmVariable none;
    none.Nullify();
    // Direct launches need shared entity data without inventing campaign progress.
    if (machine.GetGlobals()->Get(&machine, "LEVEL_DATA").m_type == GM_NULL) {
        auto* data = machine.AllocTableObject();
        machine.GetGlobals()->Set(&machine, "LEVEL_DATA", gmVariable(data));
        data->Set(&machine, "mode", gmVariable(machine.AllocStringObject(mode.c_str())));
        data->Set(&machine, "playMode", gmVariable(machine.AllocStringObject(mode.c_str())));
        data->Set(&machine, "baseFilename", gmVariable(machine.AllocStringObject(level.c_str())));
        data->Set(&machine, "campaign", gmVariable(0));
    }
    gmVariable existing = machine.GetGlobals()->Get(&machine, "Platformer_Main");
    if (existing.m_type != GM_FUNCTION) {
        const auto text = vfs.readText("Platformer/Main.gm");
        if (!text) {
            std::fprintf(stderr, "failed to read Platformer/Main.gm\n");
            return none;
        }
        if (machine.ExecuteString(text->c_str(), nullptr, true, "Platformer/Main.gm")) return none;
        existing = machine.GetGlobals()->Get(&machine, "Platformer_Main");
    }
    ensureGlobalVertexBuffers(machine);
    if (existing.m_type != GM_FUNCTION) {
        std::fprintf(stderr, "Platformer_Main is not a function\n");
        return none;
    }
    auto* mainFn = (gmFunctionObject*)GM_MOBJECT(&machine, existing.m_value.m_ref);
    gmTableObject* process = machine.AllocTableObject();
    process->Set(&machine, "name", gmVariable(machine.AllocStringObject("Platformer_Main")));
    installProcessMethods(machine, gmVariable(process));
    gmVariable arg(process);
    gmVariable result;
    result.Nullify();
    if (callFunction(machine, mainFn, gmVariable(GM_NULL, 0), &arg, 1, &result) != gmThread::KILLED) return none;
    if (result.m_type != GM_TABLE) {
        std::fprintf(stderr, "Platformer_Main did not return a table\n");
        return none;
    }
    machine.GetGlobals()->Set(&machine, "__ss_active", result);
    gmTableObject* procs = machine.AllocTableObject();
    procs->Set(&machine, "Platformer_Main", result);
    machine.GetGlobals()->Set(&machine, "__ss_procs", gmVariable(procs));
    process->Set(&machine, "__behavior", result);
    installProcessMethods(machine, result);
    g_processStack.clear();
    g_processStack.push_back(result);
    rootProcessStack(machine);
    startProcess(machine, "ControllerConfig", false);
    if (failed(callMethod(machine, result, "constructor", nullptr, 0, nullptr))) return none;
    gmVariable config[3];
    config[0].SetString(&machine, path.c_str());
    config[1].SetString(&machine, level.c_str());
    config[2].SetString(&machine, mode.c_str());
    if (failed(callMethod(machine, result, "configure", config, 3, nullptr))) return none;
    gmVariable area(0);
    if (failed(callMethod(machine, result, "setFileArea", &area, 1, nullptr))) return none;
    return result;
}

void setAutoLoad(const std::string& level, const std::string& path, const std::string& mode) {
    g_autoLevel = level;
    g_autoPath = path;
    g_autoMode = mode;
}

bool levelStarted(gmMachine& machine, const gmVariable& active) {
    if (active.m_type != GM_TABLE) return false;
    auto* table = (gmTableObject*)GM_MOBJECT(&machine, active.m_value.m_ref);
    const gmVariable started = table->Get(&machine, "startLevel");
    if (started.m_type == GM_INT) return started.m_value.m_int != 0;
    if (started.m_type == GM_FLOAT) return started.m_value.m_float != 0.0f;
    return false;
}

void resetPlayerTestFn(gmMachine& machine, const gmVariable& active) {
    if (!levelStarted(machine, active) || active.m_type != GM_TABLE) return;
    auto* table = (gmTableObject*)GM_MOBJECT(&machine, active.m_value.m_ref);
    const gmVariable player = table->Get(&machine, "player");
    if (player.m_type != GM_TABLE) return;
    auto* behavior = (gmTableObject*)GM_MOBJECT(&machine, player.m_value.m_ref);
    gmVariable cleared;
    cleared.Nullify();
    behavior->Set(&machine, "_hostTestFn", cleared);
}

void drawScriptedPlayers(gmMachine& machine, const gmVariable& active) {
    if (!levelStarted(machine, active) || active.m_type != GM_TABLE) return;
    auto* table = (gmTableObject*)GM_MOBJECT(&machine, active.m_value.m_ref);
    const gmVariable player = table->Get(&machine, "player");
    const gmVariable drawList = table->Get(&machine, "preDrawList");
    if (player.m_type != GM_TABLE || drawList.m_type != GM_TABLE) return;
    auto* behavior = (gmTableObject*)GM_MOBJECT(&machine, player.m_value.m_ref);
    gmTableObject* body = behavior;
    gmVariable linked = behavior->Get(&machine, "_hostBehavior");
    if (linked.m_type == GM_TABLE) body = (gmTableObject*)GM_MOBJECT(&machine, linked.m_value.m_ref);
    const bool savedAspect = g_aspectView;
    const bool savedPlayerDrawing = g_drawingPlayer;
    gmTableObject* savedPlayer = g_drawnPlayer;
    g_aspectView = false;
    g_drawingPlayer = true;
    g_drawnPlayer = body;
    if (failed(callMethod(machine, gmVariable(body), "testDraw", &drawList, 1, nullptr))) dumpLog(machine);
    g_drawingPlayer = savedPlayerDrawing;
    g_drawnPlayer = savedPlayer;
    g_aspectView = savedAspect;
}

bool procIsTutorialMessage(const char* text) {
    return text && std::strstr(text, "TutorialMessage");
}

void ensureGlobalShapeDef(gmMachine& machine) {
    gmVariable existing = machine.GetGlobals()->Get(&machine, "g_ShapeDef1");
    if (existing.m_type == GM_TABLE) return;
    gmTableObject* table = machine.AllocTableObject();
    table->Set(&machine, "items", gmVariable(machine.AllocTableObject()));
    table->Set(&machine, "sensor", gmVariable(0));
    table->Set(&machine, "mass", gmVariable(1.0f));
    table->Set(&machine, "category", gmVariable(-1));
    bindMethod(&machine, table, "reset", gm_shapeReset);
    bindMethod(&machine, table, "addCircle", gm_shapeAddCircle);
    bindMethod(&machine, table, "addBox", gm_shapeAddBox);
    bindMethod(&machine, table, "addPolygon", gm_shapeAddPolygon);
    bindMethod(&machine, table, "setIsSensor", gm_shapeSetIsSensor);
    bindMethod(&machine, table, "setMass", gm_shapeSetMass);
    bindMethod(&machine, table, "setCollisionCategory", gm_shapeSetCollisionCategory);
    bindMethod(&machine, table, "setCategoriesToCollideWith", gm_bodySetCollisionMask);
    machine.GetGlobals()->Set(&machine, "g_ShapeDef1", gmVariable(table));
}

void ensureEntityHostDrawMethods(gmMachine& machine, gmTableObject* behavior) {
    if (!behavior) return;
    if (behavior->Get(&machine, "setupDrawList").m_type == GM_FUNCTION) return;
    installProcessMethods(machine, gmVariable(behavior));
}

void writeBodyXY(gmMachine& machine, gmTableObject* behavior, const char* key, float x, float y) {
    gmVariable pb = behavior->Get(&machine, key);
    if (pb.m_type != GM_TABLE) return;
    auto* body = (gmTableObject*)GM_MOBJECT(&machine, pb.m_value.m_ref);
    body->Set(&machine, "x", gmVariable(x));
    body->Set(&machine, "y", gmVariable(y));
}

bool bodyNear(gmMachine& machine, gmTableObject* behavior, const char* key, float x, float y, float& bx, float& by) {
    gmVariable pb = behavior->Get(&machine, key);
    if (pb.m_type != GM_TABLE) return false;
    auto* body = (gmTableObject*)GM_MOBJECT(&machine, pb.m_value.m_ref);
    bx = fieldFloat(body, &machine, "x", 0);
    by = fieldFloat(body, &machine, "y", 0);
    return std::hypot(bx - x, by - y) < 0.75f;
}

void reconfigureEntityFromData(gmMachine& machine, gmTableObject* behavior) {
    if (!behavior) return;
    gmVariable ent = behavior->Get(&machine, "Entity");
    if (ent.m_type == GM_TABLE) {
        auto* shell = (gmTableObject*)GM_MOBJECT(&machine, ent.m_value.m_ref);
        gmVariable shellCd = shell->Get(&machine, "configureData");
        if (shellCd.m_type == GM_TABLE) behavior->Set(&machine, "configureData", shellCd);
    }
    gmVariable cd = behavior->Get(&machine, "configureData");
    if (cd.m_type != GM_TABLE) return;
    auto* cdt = (gmTableObject*)GM_MOBJECT(&machine, cd.m_value.m_ref);
    float px = 0, py = 0;
    if (!tableNumber(cdt, &machine, "posX", px)) return;
    tableNumber(cdt, &machine, "posY", py);
    if (std::hypot(px, py) < 1.0f) return;
    float bx = 0, by = 0;
    if (bodyNear(machine, behavior, "mainpb", px, py, bx, by) || bodyNear(machine, behavior, "pbnote", px, py, bx, by)) return;
    if (std::hypot(bx, by) > 1.0f) return;
    const gmVariable applied = behavior->Get(&machine, "_hostPoseApplied");
    if (applied.m_type != GM_INT) {
        behavior->Set(&machine, "_hostPoseApplied", gmVariable(1));
        if (behavior->Get(&machine, "configure").m_type == GM_FUNCTION) {
            ensureGlobalShapeDef(machine);
            if (failed(callMethod(machine, gmVariable(behavior), "configure", &cd, 1, nullptr))) dumpLog(machine);
        }
    }
    if (!bodyNear(machine, behavior, "mainpb", px, py, bx, by)) writeBodyXY(machine, behavior, "mainpb", px, py);
    if (!bodyNear(machine, behavior, "pbnote", px, py, bx, by)) writeBodyXY(machine, behavior, "pbnote", px, py);
}

void placeConfiguredBodies(gmMachine& machine) {
    gmTableObject* all = entityAllTable(&machine);
    if (!all) return;
    const int count = all->Count();
    for (int index = 0; index < count; ++index) {
        gmVariable value = all->Get(index);
        if (value.m_type != GM_TABLE) continue;
        auto* entity = (gmTableObject*)GM_MOBJECT(&machine, value.m_value.m_ref);
        reconfigureEntityFromData(machine, entity);
        if (fieldFloat(entity, &machine, "_hostMusicRegistrationDirty", 0) != 0) {
            const gmVariable main = levelMain(&machine);
            if (main.m_type != GM_TABLE) continue;
            auto* owner = (gmTableObject*)GM_MOBJECT(&machine, main.m_value.m_ref);
            if (owner->Get(&machine, "screenData").m_type != GM_TABLE) continue;
            const gmVariable shell = entity->Get(&machine, "Entity");
            if (shell.m_type != GM_TABLE) continue;
            if (!failed(callMethod(machine, main, "registerEntityIntoMusicTriggerList", &shell, 1, nullptr)))
                entity->Set(&machine, "_hostMusicRegistrationDirty", gmVariable(0));
        }
    }
}

void ensureEntityConfigured(gmMachine& machine, gmTableObject* behavior) {
    if (!behavior) return;
    if (behavior->Get(&machine, "mainpb").m_type != GM_NULL) return;
    if (behavior->Get(&machine, "_hostConfigureTried").m_type == GM_INT) return;
    behavior->Set(&machine, "_hostConfigureTried", gmVariable(1));
    gmVariable cd = behavior->Get(&machine, "configureData");
    if (cd.m_type != GM_TABLE) return;
    if (behavior->Get(&machine, "configure").m_type != GM_FUNCTION) return;
    ensureGlobalShapeDef(machine);
    if (failed(callMethod(machine, gmVariable(behavior), "configure", &cd, 1, nullptr))) dumpLog(machine);
    else syncEntityShellFromBehavior(machine, behavior);
}

void ensureEntityInited(gmMachine& machine, gmTableObject* behavior) {
    if (!behavior) return;
    const gmVariable ready = behavior->Get(&machine, "_hostEntityReady");
    if (ready.m_type == GM_INT && ready.m_value.m_int) {
        ensureEntityConfigured(machine, behavior);
        reconfigureEntityFromData(machine, behavior);
        return;
    }
    ensureEntityHostDrawMethods(machine, behavior);
    if (behavior->Get(&machine, "drawList").m_type != GM_TABLE) {
        const gmVariable ran = behavior->Get(&machine, "_hostCtorRan");
        if (ran.m_type != GM_INT || !ran.m_value.m_int) {
            if (behavior->Get(&machine, "constructor").m_type == GM_FUNCTION)
                callMethod(machine, gmVariable(behavior), "constructor", nullptr, 0, nullptr);
            behavior->Set(&machine, "_hostCtorRan", gmVariable(1));
        }
    }
    ensureEntityConfigured(machine, behavior);
    reconfigureEntityFromData(machine, behavior);
    behavior->Set(&machine, "_hostEntityReady", gmVariable(1));
}

bool procShouldStep(gmMachine& machine, gmTableObject* table) {
    if (fieldFloat(table, &machine, "_hostEnabled", 1) == 0) return false;
    gmVariable name = table->Get(&machine, "_hostProc");
    if (name.m_type != GM_STRING) name = table->Get(&machine, "name");
    if (name.m_type != GM_STRING) return false;
    const char* text = ((gmStringObject*)GM_MOBJECT(&machine, name.m_value.m_ref))->GetString();
    if (!text) return false;
    // Level processes configure the world. Stepping them again reenters loading.
    if (std::strstr(text, "Process")) return false;
    return true;
}

void ensureGroundProcess(gmMachine& machine, const gmVariable& active) {
    if (active.m_type != GM_TABLE) return;
    auto* main = (gmTableObject*)GM_MOBJECT(&machine, active.m_value.m_ref);
    if (main->Get(&machine, "groundProcess").m_type == GM_TABLE) return;
    gmTableObject* proc = machine.AllocTableObject();
    bindMethod(&machine, proc, "registerEntity", gm_dlNop);
    bindMethod(&machine, proc, "setupDrawLists", gm_dlNop);
    bindMethod(&machine, proc, "setIsRefreshDrawListOnChange", gm_dlNop);
    main->Set(&machine, "groundProcess", gmVariable(proc));
}

void ensureEntityGameProcess(gmMachine& machine, const gmVariable& active) {
    gmVariable main = levelMain(&machine);
    if (main.m_type != GM_TABLE) main = active;
    if (main.m_type != GM_TABLE) return;
    const gmVariable rooted = machine.GetGlobals()->Get(&machine, "__ss_all");
    if (rooted.m_type != GM_TABLE) return;
    auto* all = (gmTableObject*)GM_MOBJECT(&machine, rooted.m_value.m_ref);
    const int count = all->Count();
    for (int index = 0; index < count; ++index) {
        gmVariable value = all->Get(index);
        if (value.m_type != GM_TABLE) continue;
        auto* table = (gmTableObject*)GM_MOBJECT(&machine, value.m_value.m_ref);
        if (table->Get(&machine, "gameProcess").m_type != GM_TABLE) table->Set(&machine, "gameProcess", main);
        gmVariable ent = table->Get(&machine, "Entity");
        if (ent.m_type != GM_TABLE) continue;
        auto* shell = (gmTableObject*)GM_MOBJECT(&machine, ent.m_value.m_ref);
        if (shell->Get(&machine, "gameProcess").m_type != GM_TABLE) shell->Set(&machine, "gameProcess", main);
    }
}

void revealPlayerWhenSpawned(gmMachine& machine) {
    const gmVariable rooted = machine.GetGlobals()->Get(&machine, "__ss_all");
    if (rooted.m_type != GM_TABLE) return;
    auto* all = (gmTableObject*)GM_MOBJECT(&machine, rooted.m_value.m_ref);
    gmVariable spawn;
    spawn.Nullify();
    gmTableObject* player = nullptr;
    const int count = all->Count();
    for (int index = 0; index < count; ++index) {
        gmVariable value = all->Get(index);
        if (value.m_type != GM_TABLE) continue;
        auto* table = (gmTableObject*)GM_MOBJECT(&machine, value.m_value.m_ref);
        gmVariable name = table->Get(&machine, "_hostProc");
        if (name.m_type != GM_STRING) continue;
        const char* text = ((gmStringObject*)GM_MOBJECT(&machine, name.m_value.m_ref))->GetString();
        if (!text) continue;
        if (std::strstr(text, "SpawnPoint")) spawn = value;
        else if (std::strstr(text, "Platformer_Player")) player = table;
    }
    if (!player || spawn.m_type != GM_TABLE || fieldFloat(player, &machine, "_hostSpawnRevealed", 0) != 0) return;
    auto* spawnTable = (gmTableObject*)GM_MOBJECT(&machine, spawn.m_value.m_ref);
    auto sameId = [](const gmVariable& a, const gmVariable& b) {
        if (a.m_type == GM_INT && b.m_type == GM_INT) return a.m_value.m_int == b.m_value.m_int;
        if ((a.m_type == GM_INT || a.m_type == GM_FLOAT) && (b.m_type == GM_INT || b.m_type == GM_FLOAT)) {
            const float av = a.m_type == GM_INT ? (float)a.m_value.m_int : a.m_value.m_float;
            const float bv = b.m_type == GM_INT ? (float)b.m_value.m_int : b.m_value.m_float;
            return av == bv;
        }
        return false;
    };
    gmVariable state = spawnTable->Get(&machine, "state");
    gmVariable cur;
    cur.Nullify();
    if (state.m_type == GM_TABLE) callMethod(machine, state, "getState", nullptr, 0, &cur);
    if (cur.m_type == GM_NULL) {
        if (!failed(callMethod(machine, spawn, "beginSpawn", nullptr, 0, nullptr))) {
            spawnTable->Set(&machine, "_hostSpawnBegun", gmVariable(1));
            if (state.m_type == GM_TABLE) callMethod(machine, state, "getState", nullptr, 0, &cur);
        }
    }
    const gmVariable started = spawnTable->Get(&machine, "startedSpawnAnim");
    const bool animStarted = (started.m_type == GM_INT && started.m_value.m_int) || (started.m_type == GM_FLOAT && started.m_value.m_float != 0.0f);
    if (!animStarted && sameId(cur, spawnTable->Get(&machine, "TRIGGER_STATEID"))) {
        gmVariable anim = spawnTable->Get(&machine, "triggerAnim");
        if (anim.m_type == GM_TABLE && !failed(callMethod(machine, anim, "playOnce", nullptr, 0, nullptr)))
            spawnTable->Set(&machine, "startedSpawnAnim", gmVariable(1));
    }
    gmVariable done;
    done.Nullify();
    if (failed(callMethod(machine, spawn, "isDone", nullptr, 0, &done))) return;
    const bool spawned = (done.m_type == GM_INT && done.m_value.m_int) || (done.m_type == GM_FLOAT && done.m_value.m_float != 0.0f);
    if (!spawned) return;
    gmVariable ent = player->Get(&machine, "Entity");
    if (ent.m_type != GM_TABLE) return;
    auto* shell = (gmTableObject*)GM_MOBJECT(&machine, ent.m_value.m_ref);
    shell->Set(&machine, "_hostInvisible", gmVariable(0));
    player->Set(&machine, "_hostSpawnRevealed", gmVariable(1));
}

bool groundPoly(gmMachine& machine, gmTableObject* table, std::vector<std::pair<float, float>>& corners) {
    corners.clear();
    gmVariable nameVar = table->Get(&machine, "_hostProc");
    if (nameVar.m_type != GM_STRING) return false;
    const char* name = ((gmStringObject*)GM_MOBJECT(&machine, nameVar.m_value.m_ref))->GetString();
    if (!name) return false;
    if (std::strstr(name, "Wallpaper")) return false;
    const bool platform = std::strstr(name, "BrianMover") != nullptr;
    const bool cannon = !std::strcmp(name, "Platformer_EntityPacks_BlockCannon");
    const bool flower = !std::strcmp(name, "Platformer_EntityPacks_MarshmallowTree");
    const bool ground = std::strstr(name, "Ground") || std::strstr(name, "Wall") || platform || cannon || flower;
    if (!ground || std::strstr(name, "Process")) return false;
    gmVariable cdVar = table->Get(&machine, "configureData");
    if (cdVar.m_type != GM_TABLE) return false;
    auto* cd = (gmTableObject*)GM_MOBJECT(&machine, cdVar.m_value.m_ref);
    float configuredX = 0.0f, configuredY = 0.0f;
    const bool hasPosition = tableNumber(cd, &machine, "posX", configuredX) && tableNumber(cd, &machine, "posY", configuredY);
    float width = 0.0f, height = 0.0f, radius = 0.0f;
    if (hasPosition && std::strstr(name, "GroundResizeNoRotate") &&
        tableNumber(cd, &machine, "w", width) && tableNumber(cd, &machine, "h", height)) {
        const float angle = std::atan2(fieldFloat(cd, &machine, "ry", 0.0f), fieldFloat(cd, &machine, "rx", 1.0f));
        corners = {{-width * 0.5f, -height * 0.5f}, {width * 0.5f, -height * 0.5f},
                   {width * 0.5f, height * 0.5f}, {-width * 0.5f, height * 0.5f}};
        for (auto& corner : corners) {
            const float x = corner.first, y = corner.second;
            corner = {configuredX + x * std::cos(angle) - y * std::sin(angle),
                      configuredY + x * std::sin(angle) + y * std::cos(angle)};
        }
        return true;
    }
    if (hasPosition && std::strstr(name, "SingleCircleGround") &&
        (tableNumber(cd, &machine, "editStretchValue", radius) || tableNumber(cd, &machine, "radius", radius)) && radius > 0.0f) {
        for (int p = 0; p < 64; ++p) {
            const float angle = 6.2831853f * p / 64.0f;
            corners.push_back({configuredX + radius * std::cos(angle), configuredY + radius * std::sin(angle)});
        }
        return true;
    }
    if (hasPosition && std::strstr(name, "TriangleGround")) {
        const char* xs[] = {"ax", "bx", "cx"};
        const char* ys[] = {"ay", "by", "cy"};
        for (int i = 0; i < 3; ++i) {
            float x = 0.0f, y = 0.0f;
            if (!tableNumber(cd, &machine, xs[i], x) || !tableNumber(cd, &machine, ys[i], y)) break;
            corners.push_back({x, y});
        }
        if (corners.size() == 3) {
            for (auto& corner : corners) {
                corner = {configuredX + corner.first, configuredY + corner.second};
            }
            return true;
        }
        corners.clear();
    }
    gmVariable physics = table->Get(&machine, "PhysicsData");
    if (physics.m_type == GM_TABLE) {
        auto* phys = (gmTableObject*)GM_MOBJECT(&machine, physics.m_value.m_ref);
        const gmVariable bodyVar = flower ? table->Get(&machine, "headpb") :
            platform || cannon ? table->Get(&machine, "mainpb") : phys->Get(&machine, "body");
        if (bodyVar.m_type == GM_TABLE) {
            auto* body = (gmTableObject*)GM_MOBJECT(&machine, bodyVar.m_value.m_ref);
            if ((int)fieldFloat(body, &machine, "category", 0) == (1 << 8)) return false;
            const gmVariable shapesVar = body->Get(&machine, "_hostShapes");
            if (shapesVar.m_type == GM_TABLE) {
                auto* shapes = (gmTableObject*)GM_MOBJECT(&machine, shapesVar.m_value.m_ref);
                for (int i = 0; i < shapes->Count(); ++i) {
                    const gmVariable shapeVar = shapes->Get(i);
                    if (shapeVar.m_type != GM_TABLE) continue;
                    auto* shape = (gmTableObject*)GM_MOBJECT(&machine, shapeVar.m_value.m_ref);
                    if (fieldFloat(shape, &machine, "sensor", 0.0f) != 0.0f) continue;
                    const gmVariable polyVar = shape->Get(&machine, "poly");
                    if (polyVar.m_type == GM_TABLE) {
                        auto* poly = (gmTableObject*)GM_MOBJECT(&machine, polyVar.m_value.m_ref);
                        for (int p = 0; p < poly->Count(); ++p) {
                            const gmVariable point = poly->Get(p);
                            if (point.m_type != GM_TABLE) continue;
                            auto* vector = (gmTableObject*)GM_MOBJECT(&machine, point.m_value.m_ref);
                            corners.push_back({fieldFloat(vector, &machine, "x", 0.0f), fieldFloat(vector, &machine, "y", 0.0f)});
                        }
                    } else if (fieldFloat(shape, &machine, "box", 0.0f) != 0.0f) {
                        const float w = fieldFloat(shape, &machine, "w", 0.0f) * 0.5f;
                        const float h = fieldFloat(shape, &machine, "h", 0.0f) * 0.5f;
                        corners = {{-w, -h}, {w, -h}, {w, h}, {-w, h}};
                    } else {
                        const float r = fieldFloat(shape, &machine, "r", 0.0f);
                        if (r <= 0.0f) continue;
                        for (int p = 0; p < 64; ++p) {
                            const float angle = 6.2831853f * p / 64.0f;
                            corners.push_back({r * std::cos(angle), r * std::sin(angle)});
                        }
                    }
                    if (corners.size() < 3) {
                        corners.clear();
                        continue;
                    }
                    const float angle = fieldFloat(body, &machine, "ang", 0.0f);
                    const float shapeAngle = fieldFloat(shape, &machine, "rot", 0.0f);
                    const float ox = fieldFloat(shape, &machine, "x", 0.0f);
                    const float oy = fieldFloat(shape, &machine, "y", 0.0f);
                    const float px = hasPosition && !platform && !cannon && !flower ? configuredX : fieldFloat(body, &machine, "x", 0.0f);
                    const float py = hasPosition && !platform && !cannon && !flower ? configuredY : fieldFloat(body, &machine, "y", 0.0f);
                    for (auto& corner : corners) {
                        const float x = corner.first * std::cos(shapeAngle) - corner.second * std::sin(shapeAngle) + ox;
                        const float y = corner.first * std::sin(shapeAngle) + corner.second * std::cos(shapeAngle) + oy;
                        corner = {px + x * std::cos(angle) - y * std::sin(angle), py + x * std::sin(angle) + y * std::cos(angle)};
                    }
                    return true;
                }
            }
        }
    }
    float px = 0, py = 0;
    if (!tableNumber(cd, &machine, "posX", px) || !tableNumber(cd, &machine, "posY", py)) {
        gmVariable physics = table->Get(&machine, "PhysicsData");
        if (physics.m_type != GM_TABLE) return false;
        auto* phys = (gmTableObject*)GM_MOBJECT(&machine, physics.m_value.m_ref);
        gmVariable body = phys->Get(&machine, "body");
        if (body.m_type != GM_TABLE) return false;
        auto* bodyTable = (gmTableObject*)GM_MOBJECT(&machine, body.m_value.m_ref);
        if (!tableNumber(bodyTable, &machine, "x", px) || !tableNumber(bodyTable, &machine, "y", py)) return false;
    }
    const char* xs[] = {"ax", "bx", "cx", "dx"};
    const char* ys[] = {"ay", "by", "cy", "dy"};
    for (int i = 0; i < 4; ++i) {
        float x = 0, y = 0;
        if (!tableNumber(table, &machine, xs[i], x) || !tableNumber(table, &machine, ys[i], y)) {
            if (!tableNumber(cd, &machine, xs[i], x) || !tableNumber(cd, &machine, ys[i], y)) break;
        }
        corners.push_back({x, y});
    }
    if (corners.size() < 3) return false;
    for (auto& corner : corners) {
        corner = {px + corner.first, py + corner.second};
    }
    return true;
}

struct PolySep {
    bool hit = false;
    float pen = 0;
    float nx = 0;
    float ny = 1;
    float qx = 0;
    float qy = 0;
    float tangentRadius = 0;
};

// Separate a circle from a convex ground quad. A face the ball is not touching is not a hit,
// so a jump cannot be pulled up onto a ledge that only happens to be above it.
PolySep separateCircle(float x, float y, float radius, const std::vector<std::pair<float, float>>& corners) {
    PolySep sep;
    const size_t n = corners.size();
    if (n == 2) {
        const auto a = corners[0], b = corners[1];
        const float dx = b.first - a.first, dy = b.second - a.second;
        const float length2 = dx * dx + dy * dy;
        if (length2 < 1.0e-12f) return sep;
        const float t = std::clamp(((x - a.first) * dx + (y - a.second) * dy) / length2, 0.0f, 1.0f);
        sep.qx = a.first + t * dx;
        sep.qy = a.second + t * dy;
        const float distance = std::hypot(x - sep.qx, y - sep.qy);
        const float length = std::sqrt(length2);
        sep.nx = distance > 1.0e-6f ? (x - sep.qx) / distance : -dy / length;
        sep.ny = distance > 1.0e-6f ? (y - sep.qy) / distance : dx / length;
        sep.pen = radius - distance;
        sep.hit = sep.pen > -0.02f;
        return sep;
    }
    if (n < 3) return sep;
    double cx = 0, cy = 0;
    for (const auto& corner : corners) {
        cx += corner.first;
        cy += corner.second;
    }
    cx /= (double)n;
    cy /= (double)n;
    bool inside = true;
    float faceDist = -1.0e9f;
    float fnx = 0, fny = 1, fqx = x, fqy = y;
    float closest = 1.0e9f;
    float cnx = 0, cny = 1, cqx = x, cqy = y;
    for (size_t i = 0, j = n - 1; i < n; j = i++) {
        const float x0 = corners[j].first;
        const float y0 = corners[j].second;
        const float x1 = corners[i].first;
        const float y1 = corners[i].second;
        float enx = -(y1 - y0);
        float eny = x1 - x0;
        const float len = std::hypot(enx, eny);
        if (len < 1.0e-5f) continue;
        enx /= len;
        eny /= len;
        const float mx = (x0 + x1) * 0.5f - (float)cx;
        const float my = (y0 + y1) * 0.5f - (float)cy;
        if (enx * mx + eny * my < 0.0f) {
            enx = -enx;
            eny = -eny;
        }
        const float signedDist = (x - x0) * enx + (y - y0) * eny;
        if (signedDist > 0.0f) inside = false;
        const float ex = x1 - x0;
        const float ey = y1 - y0;
        const float len2 = ex * ex + ey * ey;
        float t = len2 > 1.0e-8f ? ((x - x0) * ex + (y - y0) * ey) / len2 : 0.0f;
        if (t < 0.0f) t = 0.0f;
        else if (t > 1.0f) t = 1.0f;
        const float qx = x0 + ex * t;
        const float qy = y0 + ey * t;
        if (signedDist > faceDist) {
            faceDist = signedDist;
            fnx = enx;
            fny = eny;
            fqx = qx;
            fqy = qy;
        }
        const float dist = std::hypot(x - qx, y - qy);
        if (dist < closest) {
            closest = dist;
            cqx = qx;
            cqy = qy;
            if (dist > 1.0e-5f) {
                cnx = (x - qx) / dist;
                cny = (y - qy) / dist;
            } else {
                cnx = enx;
                cny = eny;
            }
        }
    }
    if (inside) {
        sep.pen = radius - faceDist;
        sep.nx = fnx;
        sep.ny = fny;
        sep.qx = fqx;
        sep.qy = fqy;
        sep.hit = sep.pen > -0.02f;
        return sep;
    }
    sep.pen = radius - closest;
    sep.nx = cnx;
    sep.ny = cny;
    sep.qx = cqx;
    sep.qy = cqy;
    sep.hit = sep.pen > -0.02f;
    return sep;
}

bool entityAnchor(gmMachine& machine, gmTableObject* table, float& x, float& y, float& radius);

PolySep separatePolygons(const std::vector<std::pair<float, float>>& a, const std::vector<std::pair<float, float>>& b) {
    PolySep result;
    if (a.size() < 2 || b.size() < 2) return result;
    result.pen = 1.0e9f;
    for (const auto* polygon : {&a, &b}) {
        for (size_t i = 0; i < polygon->size(); ++i) {
            const auto p = (*polygon)[i], q = (*polygon)[(i + 1) % polygon->size()];
            float nx = q.second - p.second, ny = p.first - q.first;
            const float length = std::hypot(nx, ny);
            if (length < 1.0e-6f) continue;
            nx /= length;
            ny /= length;
            float amin = 1.0e9f, amax = -1.0e9f, bmin = 1.0e9f, bmax = -1.0e9f;
            for (const auto& v : a) {
                const float projection = v.first * nx + v.second * ny;
                amin = std::min(amin, projection);
                amax = std::max(amax, projection);
            }
            for (const auto& v : b) {
                const float projection = v.first * nx + v.second * ny;
                bmin = std::min(bmin, projection);
                bmax = std::max(bmax, projection);
            }
            const float positive = bmax - amin, negative = amax - bmin;
            const float penetration = std::min(positive, negative);
            if (penetration < -0.02f) return PolySep{};
            if (penetration < result.pen) {
                result.pen = penetration;
                const float sign = positive < negative ? 1.0f : -1.0f;
                result.nx = nx * sign;
                result.ny = ny * sign;
            }
        }
    }
    result.hit = result.pen < 1.0e9f;
    if (result.hit) {
        const float nx = result.nx, ny = result.ny;
        float bottom = 1.0e9f, top = -1.0e9f;
        for (const auto& p : a) bottom = std::min(bottom, p.first * nx + p.second * ny);
        for (const auto& p : b) top = std::max(top, p.first * nx + p.second * ny);
        float amin = 1.0e9f, amax = -1.0e9f, bmin = 1.0e9f, bmax = -1.0e9f;
        for (size_t i = 0; i < a.size(); ++i) {
            const auto p = a[i], q = a[(i + 1) % a.size()];
            const float pn = p.first * nx + p.second * ny;
            const float qn = q.first * nx + q.second * ny;
            if (pn <= std::max(top, bottom) + 0.0001f) {
                const float tangent = -p.first * ny + p.second * nx;
                amin = std::min(amin, tangent);
                amax = std::max(amax, tangent);
            }
            if ((pn < top && qn > top) || (pn > top && qn < top)) {
                const float along = (top - pn) / (qn - pn);
                const float tangent = -(p.first + (q.first - p.first) * along) * ny +
                                      (p.second + (q.second - p.second) * along) * nx;
                amin = std::min(amin, tangent);
                amax = std::max(amax, tangent);
            }
        }
        for (const auto& p : b) {
            if (p.first * nx + p.second * ny < top - 0.0001f) continue;
            const float tangent = -p.first * ny + p.second * nx;
            bmin = std::min(bmin, tangent);
            bmax = std::max(bmax, tangent);
        }
        // Use the overlapping support features, not an arbitrary polygon vertex.
        const float tangent = (std::max(amin, bmin) + std::min(amax, bmax)) * 0.5f;
        result.tangentRadius = std::max(0.0f, (std::min(amax, bmax) - std::max(amin, bmin)) * 0.5f);
        result.qx = nx * top - ny * tangent;
        result.qy = ny * top + nx * tangent;
    }
    return result;
}

struct HostShape {
    gmTableObject* body = nullptr;
    int id = 0;
    bool sensor = false;
    float x = 0, y = 0, radius = 0;
    std::vector<std::pair<float, float>> polygon;
};

void bodyShapes(gmMachine* machine, gmTableObject* body, std::vector<HostShape>& out) {
    if (!body || fieldFloat(body, machine, "collidable", 1) == 0) return;
    const gmVariable shapes = body->Get(machine, "_hostShapes");
    if (shapes.m_type != GM_TABLE) return;
    auto* items = (gmTableObject*)GM_MOBJECT(machine, shapes.m_value.m_ref);
    const float angle = fieldFloat(body, machine, "ang", 0);
    const float px = fieldFloat(body, machine, "x", 0), py = fieldFloat(body, machine, "y", 0);
    for (int i = 0; i < items->Count(); ++i) {
        const gmVariable value = items->Get(i);
        if (value.m_type != GM_TABLE) continue;
        auto* item = (gmTableObject*)GM_MOBJECT(machine, value.m_value.m_ref);
        if (fieldFloat(item, machine, "_hostRegistrationOnly", 0) != 0) continue;
        HostShape shape;
        shape.body = body;
        shape.id = (int)fieldFloat(item, machine, "_hostShapeID", 0);
        shape.sensor = fieldFloat(item, machine, "sensor", 0) != 0;
        const float ox = fieldFloat(item, machine, "x", 0), oy = fieldFloat(item, machine, "y", 0);
        shape.x = px + ox * std::cos(angle) - oy * std::sin(angle);
        shape.y = py + ox * std::sin(angle) + oy * std::cos(angle);
        shape.radius = fieldFloat(item, machine, "r", 0);
        const gmVariable poly = item->Get(machine, "poly");
        if (poly.m_type == GM_TABLE) {
            auto* points = (gmTableObject*)GM_MOBJECT(machine, poly.m_value.m_ref);
            for (int p = 0; p < points->Count(); ++p) {
                float x = 0, y = 0;
                if (vecXY(machine, points->Get(p), x, y)) shape.polygon.push_back({x, y});
            }
        } else if (fieldFloat(item, machine, "box", 0) != 0) {
            const float w = fieldFloat(item, machine, "w", 0) * 0.5f;
            const float h = fieldFloat(item, machine, "h", 0) * 0.5f;
            shape.polygon = {{-w, -h}, {w, -h}, {w, h}, {-w, h}};
        }
        const float rotation = angle + fieldFloat(item, machine, "rot", 0);
        for (auto& point : shape.polygon) {
            const float x = point.first, y = point.second;
            point = {shape.x + x * std::cos(rotation) - y * std::sin(rotation),
                     shape.y + x * std::sin(rotation) + y * std::cos(rotation)};
        }
        if (shape.radius > 0 || shape.polygon.size() >= 2) out.push_back(std::move(shape));
    }
}

float bodyInverseInertia(gmMachine* machine, gmTableObject* body) {
    const float mass = fieldFloat(body, machine, "mass", 1);
    if (mass <= 0 || fieldFloat(body, machine, "rotationResponse", 1) == 0 ||
        fieldFloat(body, machine, "maxRotateSpeed", 1) == 0) return 0;
    std::vector<HostShape> shapes;
    bodyShapes(machine, body, shapes);
    const float x = fieldFloat(body, machine, "x", 0), y = fieldFloat(body, machine, "y", 0);
    double area = 0, moment = 0;
    for (const auto& shape : shapes) {
        if (shape.sensor) continue;
        if (shape.polygon.empty()) {
            const double a = 3.141592653589793 * shape.radius * shape.radius;
            area += a;
            moment += a * (0.5 * shape.radius * shape.radius +
                (shape.x - x) * (shape.x - x) + (shape.y - y) * (shape.y - y));
            continue;
        }
        double crossSum = 0, inertiaSum = 0;
        for (size_t i = 0; i < shape.polygon.size(); ++i) {
            const auto p = shape.polygon[i], q = shape.polygon[(i + 1) % shape.polygon.size()];
            const double px = p.first - x, py = p.second - y, qx = q.first - x, qy = q.second - y;
            const double cross = px * qy - py * qx;
            crossSum += cross;
            inertiaSum += cross * (px * px + px * qx + qx * qx + py * py + py * qy + qy * qy);
        }
        area += std::fabs(crossSum) * 0.5;
        moment += std::fabs(inertiaSum) / 12;
    }
    return moment > 1.0e-12 ? (float)(area / (mass * moment)) : 0;
}

void physicsShapes(gmMachine* machine, gmTableObject* physics, std::vector<HostShape>& out) {
    if (!physics) return;
    const gmVariable ownerVar = physics->Get(machine, "_hostOwner");
    auto* owner = ownerVar.m_type == GM_TABLE ? (gmTableObject*)GM_MOBJECT(machine, ownerVar.m_value.m_ref) : nullptr;
    const gmVariable behavior = owner ? owner->Get(machine, "_hostBehavior") : gmVariable(GM_NULL, 0);
    if (behavior.m_type == GM_TABLE) owner = (gmTableObject*)GM_MOBJECT(machine, behavior.m_value.m_ref);
    if (entityBehaviorMatchesType(owner, machine, "Platformer_EntityPacks_SwayingTree") &&
        owner->Get(machine, "headpb").m_type == GM_TABLE) {
        // Reconfiguration can leave old bodies in the host registry. Only the
        // current root, head and stem belong to the live flower.
        for (const char* key : {"mainpb", "headpb", "stempb"}) {
            const gmVariable body = owner->Get(machine, key);
            if (body.m_type == GM_TABLE) bodyShapes(machine, (gmTableObject*)GM_MOBJECT(machine, body.m_value.m_ref), out);
        }
        return;
    }
    const gmVariable bodies = physics->Get(machine, "bodies");
    if (bodies.m_type == GM_TABLE) {
        auto* list = (gmTableObject*)GM_MOBJECT(machine, bodies.m_value.m_ref);
        for (int i = 0; i < list->Count(); ++i) {
            const gmVariable body = list->Get(i);
            if (body.m_type == GM_TABLE) bodyShapes(machine, (gmTableObject*)GM_MOBJECT(machine, body.m_value.m_ref), out);
        }
    } else {
        const gmVariable body = physics->Get(machine, "body");
        if (body.m_type == GM_TABLE) bodyShapes(machine, (gmTableObject*)GM_MOBJECT(machine, body.m_value.m_ref), out);
    }
}

bool flowerHeadShapes(gmMachine* machine, gmTableObject* entity, std::vector<HostShape>& shapes) {
    if (!entityBehaviorMatchesType(entity, machine, "Platformer_EntityPacks_SwayingTree")) return false;
    const gmVariable head = entity->Get(machine, "headpb");
    if (head.m_type != GM_TABLE) return false;
    bodyShapes(machine, (gmTableObject*)GM_MOBJECT(machine, head.m_value.m_ref), shapes);
    std::erase_if(shapes, [](const HostShape& shape) { return shape.sensor; });
    return !shapes.empty();
}

struct HostGround {
    gmTableObject* entity = nullptr;
    bool hangable = true;
    bool filterMasks = false;
    std::vector<std::pair<float, float>> polygon;
    std::vector<HostShape> shapes;
};

bool bodyCollisionMasksAllow(gmMachine* machine, gmTableObject* a, gmTableObject* b);

bool groundGeometry(gmMachine& machine, gmTableObject* entity, HostGround& ground) {
    ground.entity = entity;
    if (groundPoly(machine, entity, ground.polygon) || flowerHeadShapes(&machine, entity, ground.shapes)) return true;
    const std::string name = entityInstanceTypeName(entity, &machine);
    if ((name.find("Craig") == std::string::npos &&
         name != "Platformer_EntityPacks_ControlledPlatform" &&
         name != "Platformer_EntityPacks_DoorGuard" &&
         name != "Platformer_EntityPacks_PolicedDoor" &&
         name != "Platformer_EntityPacks_PlatformController" &&
         name != "Platformer_EntityPacks_HappyAfricaAhhh" &&
         name != "Platformer_EntityPacks_HappyAfricaALittle" &&
         name != "Platformer_EntityPacks_HappyAfricaWreckingBall" &&
         name != "Platformer_EntityPacks_HappyAfricaPipe" &&
         name != "Platformer_EntityPacks_HappyAfricaMGuitarGoomba" &&
         name != "Platformer_EntityPacks_HappyAfricaKalimbaPinwheel" &&
         name != "Platformer_EntityPacks_HappyAfricaBustedBuilding1" &&
         name != "Platformer_EntityPacks_HappyAfricaBustedBuilding2" &&
         name != "Platformer_EntityPacks_HappyAfricaTileableBuilding1" &&
         name != "Platformer_EntityPacks_ComputerBoulder" &&
         name != "Platformer_EntityPacks_TimedComputerBoulder") || name.find("Wallpaper") != std::string::npos) return false;
    if (fieldFloat(entity, &machine, "_hostEnabled", 1) == 0) return false;
    const gmVariable physics = entity->Get(&machine, "PhysicsData");
    if (physics.m_type != GM_TABLE) return false;
    physicsShapes(&machine, (gmTableObject*)GM_MOBJECT(&machine, physics.m_value.m_ref), ground.shapes);
    const gmVariable primary = entity->Get(&machine, "mainpb");
    std::erase_if(ground.shapes, [&](const HostShape& shape) {
        return shape.sensor || (int)fieldFloat(shape.body, &machine, "category", 0) == (1 << 8) ||
            (name == "Platformer_EntityPacks_HappyAfricaWreckingBall" &&
             (primary.m_type != GM_TABLE || shape.body != GM_MOBJECT(&machine, primary.m_value.m_ref)));
    });
    if (ground.shapes.empty()) return false;
    ground.filterMasks = true;
    gmVariable hangable;
    hangable.Nullify();
    if (entity->Get(&machine, "isHangable").m_type == GM_FUNCTION &&
        failed(callMethod(machine, gmVariable(entity), "isHangable", nullptr, 0, &hangable))) dumpLog(machine);
    ground.hangable = (hangable.m_type == GM_INT && hangable.m_value.m_int != 0) ||
        (hangable.m_type == GM_FLOAT && hangable.m_value.m_float != 0);
    return true;
}

PolySep separateGroundGeometry(const HostGround& ground, float x, float y, float radius,
                              gmMachine* machine = nullptr, gmTableObject* queryBody = nullptr) {
    PolySep result;
    result.pen = -1.0e9f;
    if (!ground.polygon.empty()) {
        return separateCircle(x, y, radius, ground.polygon);
    }
    for (const auto& shape : ground.shapes) {
        if (queryBody && (queryBody == shape.body ||
            (ground.filterMasks && !bodyCollisionMasksAllow(machine, queryBody, shape.body)))) continue;
        PolySep sep;
        if (!shape.polygon.empty()) sep = separateCircle(x, y, radius, shape.polygon);
        else {
            const float dx = x - shape.x, dy = y - shape.y;
            const float distance = std::hypot(dx, dy);
            sep.pen = radius + shape.radius - distance;
            sep.hit = sep.pen > -0.02f;
            sep.nx = distance > 1.0e-6f ? dx / distance : 0;
            sep.ny = distance > 1.0e-6f ? dy / distance : 1;
            sep.qx = shape.x + sep.nx * shape.radius;
            sep.qy = shape.y + sep.ny * shape.radius;
        }
        if (sep.pen > result.pen) result = sep;
    }
    return result;
}

PolySep separateBodyGround(gmMachine* machine, gmTableObject* body, const std::vector<HostShape>& moving,
                          const HostGround& ground, gmTableObject** hitBody = nullptr) {
    PolySep best;
    best.pen = -1.0e9f;
    if ((int)fieldFloat(body, machine, "collideWith", -1) == 0) return best;
    for (const auto& shape : moving) {
        if (shape.sensor || shape.polygon.empty()) continue;
        if (!ground.polygon.empty()) {
            const PolySep sep = separatePolygons(shape.polygon, ground.polygon);
            if (sep.hit && sep.pen > best.pen) {
                best = sep;
                if (hitBody) *hitBody = nullptr;
            }
        }
        for (const auto& fixed : ground.shapes) {
            if (fixed.sensor || fieldFloat(fixed.body, machine, "sensor", 0) != 0 ||
                fixed.body == body || !bodyCollisionMasksAllow(machine, body, fixed.body)) continue;
            PolySep sep;
            if (!fixed.polygon.empty()) sep = separatePolygons(shape.polygon, fixed.polygon);
            else {
                sep = separateCircle(fixed.x, fixed.y, fixed.radius, shape.polygon);
                sep.nx = -sep.nx;
                sep.ny = -sep.ny;
                sep.qx = fixed.x + sep.nx * fixed.radius;
                sep.qy = fixed.y + sep.ny * fixed.radius;
            }
            if (sep.hit && sep.pen > best.pen) {
                best = sep;
                if (hitBody) *hitBody = fixed.body;
            }
        }
    }
    return best;
}

bool separateGround(gmMachine& machine, gmTableObject* entity, float x, float y, float radius, PolySep& result) {
    HostGround ground;
    if (!groundGeometry(machine, entity, ground)) return false;
    result = separateGroundGeometry(ground, x, y, radius);
    return true;
}

void screenWallShapes(gmMachine* machine, gmTableObject* entity, std::vector<HostShape>& walls) {
    entity = behaviorForEntityShell(machine, entity);
    if (!entity) return;
    const gmVariable physics = entity->Get(machine, "PhysicsData");
    if (physics.m_type != GM_TABLE) return;
    auto* data = (gmTableObject*)GM_MOBJECT(machine, physics.m_value.m_ref);
    const gmVariable bodies = data->Get(machine, "bodies");
    bool border = false;
    if (bodies.m_type == GM_TABLE) {
        auto* list = (gmTableObject*)GM_MOBJECT(machine, bodies.m_value.m_ref);
        for (int i = 0; i < list->Count(); ++i) {
            const gmVariable body = list->Get(i);
            if (body.m_type == GM_TABLE &&
                (int)fieldFloat((gmTableObject*)GM_MOBJECT(machine, body.m_value.m_ref), machine, "category", 0) == (1 << 8))
                border = true;
        }
    } else {
        const gmVariable body = data->Get(machine, "body");
        border = body.m_type == GM_TABLE &&
            (int)fieldFloat((gmTableObject*)GM_MOBJECT(machine, body.m_value.m_ref), machine, "category", 0) == (1 << 8);
    }
    if (!border) return;
    std::vector<HostShape> shapes;
    physicsShapes(machine, data, shapes);
    for (auto& shape : shapes)
        if (!shape.sensor && (int)fieldFloat(shape.body, machine, "category", 0) == (1 << 8))
            walls.push_back(std::move(shape));
}

bool screenWallBlocks(gmMachine* machine, gmTableObject* body, gmTableObject* wall) {
    const int mask = (int)fieldFloat(body, machine, "collideWith", -1);
    const int category = (int)fieldFloat(body, machine, "category", -1);
    const int wallMask = (int)fieldFloat(wall, machine, "collideWith", -1);
    return (mask & (1 << 8)) != 0 && (wallMask & category) != 0;
}

bool bodyCollisionMasksAllow(gmMachine* machine, gmTableObject* a, gmTableObject* b) {
    const int categoryA = a ? (int)fieldFloat(a, machine, "category", -1) : -1;
    const int categoryB = b ? (int)fieldFloat(b, machine, "category", -1) : -1;
    const int maskA = a ? (int)fieldFloat(a, machine, "collideWith", -1) : -1;
    const int maskB = b ? (int)fieldFloat(b, machine, "collideWith", -1) : -1;
    return (maskA & categoryB) != 0 && (maskB & categoryA) != 0;
}

int fillShapeContacts(gmMachine* machine, gmTableObject* physics, gmTableObject* other, gmTableObject* contacts,
                      gmTableObject* solidBody, const std::vector<HostShape>* queryShapes, bool solidTargetsOnly) {
    if (!physics || !other) return 0;
    const gmVariable behavior = other->Get(machine, "_hostBehavior");
    if (behavior.m_type == GM_TABLE) other = (gmTableObject*)GM_MOBJECT(machine, behavior.m_value.m_ref);
    const gmVariable otherPhysics = other->Get(machine, "PhysicsData");
    auto* otherPB = otherPhysics.m_type == GM_TABLE ? (gmTableObject*)GM_MOBJECT(machine, otherPhysics.m_value.m_ref) : nullptr;
    if (otherPB == physics) return 0;
    std::vector<HostShape> shapes, theirs;
    if (!queryShapes) physicsShapes(machine, physics, shapes);
    const auto& mine = queryShapes ? *queryShapes : shapes;
    physicsShapes(machine, otherPB, theirs);
    std::vector<std::pair<float, float>> ground;
    const bool border = std::any_of(theirs.begin(), theirs.end(), [&](const HostShape& shape) {
        return (int)fieldFloat(shape.body, machine, "category", 0) == (1 << 8);
    });
    if (!border && groundPoly(*machine, other, ground)) {
        HostShape terrain;
        const gmVariable mainBody = other->Get(machine, "mainpb");
        for (const auto& shape : theirs) {
            if (!shape.sensor) {
                terrain = shape;
                if (mainBody.m_type != GM_TABLE || shape.body == GM_MOBJECT(machine, mainBody.m_value.m_ref)) break;
            }
        }
        terrain.radius = 0;
        terrain.polygon = std::move(ground);
        theirs = {std::move(terrain)};
    }
    int count = 0;
    for (const auto& a : mine) {
        if (solidBody && (a.body != solidBody || a.sensor)) continue;
        for (const auto& b : theirs) {
            if (solidTargetsOnly && b.sensor) continue;
            if (!bodyCollisionMasksAllow(machine, a.body, b.body)) continue;
            PolySep sep;
            if (a.radius > 0 && !b.polygon.empty()) {
                sep = separateCircle(a.x, a.y, a.radius, b.polygon);
            } else if (!a.polygon.empty() && b.radius > 0) {
                sep = separateCircle(b.x, b.y, b.radius, a.polygon);
                sep.nx *= -1;
                sep.ny *= -1;
            } else if (!a.polygon.empty() && !b.polygon.empty()) {
                sep = separatePolygons(a.polygon, b.polygon);
            } else if (a.radius > 0 && b.radius > 0) {
                const float distance = std::hypot(a.x - b.x, a.y - b.y);
                sep.pen = a.radius + b.radius - distance;
                sep.hit = sep.pen >= -0.02f;
                sep.nx = distance > 1.0e-6f ? (a.x - b.x) / distance : 0;
                sep.ny = distance > 1.0e-6f ? (a.y - b.y) / distance : 1;
                sep.qx = b.x + sep.nx * b.radius;
                sep.qy = b.y + sep.ny * b.radius;
            }
            if (!sep.hit) continue;
            if (!contacts) return 1;
            auto* contact = machine->AllocTableObject();
            contact->Set(machine, "_myBody", gmVariable(a.body));
            if (b.body) contact->Set(machine, "_otherBody", gmVariable(b.body));
            contact->Set(machine, "_myShape", gmVariable(a.id));
            contact->Set(machine, "_otherShape", gmVariable(b.id));
            contact->Set(machine, "_otherSensor", gmVariable(b.sensor ? 1 : 0));
            contact->Set(machine, "_nx", gmVariable(sep.nx));
            contact->Set(machine, "_ny", gmVariable(sep.ny));
            contact->Set(machine, "_cx", gmVariable(sep.qx));
            contact->Set(machine, "_cy", gmVariable(sep.qy));
            contacts->Set(machine, count++, gmVariable(contact));
        }
    }
    return count;
}

void bodyCircle(gmMachine* machine, gmTableObject* body, float& x, float& y, float& radius, bool includeSensors = false) {
    x = fieldFloat(body, machine, "x", 0.0f);
    y = fieldFloat(body, machine, "y", 0.0f);
    radius = fieldFloat(body, machine, "radius", 0.35f);
    const gmVariable shapesVar = body->Get(machine, "_hostShapes");
    if (shapesVar.m_type != GM_TABLE) return;
    auto* shapes = (gmTableObject*)GM_MOBJECT(machine, shapesVar.m_value.m_ref);
    for (int i = 0; i < shapes->Count(); ++i) {
        const gmVariable shapeVar = shapes->Get(i);
        if (shapeVar.m_type != GM_TABLE) continue;
        auto* shape = (gmTableObject*)GM_MOBJECT(machine, shapeVar.m_value.m_ref);
        if (!includeSensors && fieldFloat(shape, machine, "sensor", 0.0f) != 0.0f) continue;
        const float r = fieldFloat(shape, machine, "r", 0.0f);
        if (r <= 0.0f) continue;
        const float angle = fieldFloat(body, machine, "ang", 0.0f);
        const float ox = fieldFloat(shape, machine, "x", 0.0f);
        const float oy = fieldFloat(shape, machine, "y", 0.0f);
        x += ox * std::cos(angle) - oy * std::sin(angle);
        y += ox * std::sin(angle) + oy * std::cos(angle);
        radius = r;
        return;
    }
}

bool physicsCircle(gmMachine* machine, gmTableObject* physics, float& x, float& y, float& radius) {
    if (!physics) return false;
    gmVariable body;
    body.Nullify();
    gmVariable owner = physics->Get(machine, "_hostOwner");
    if (owner.m_type == GM_TABLE) {
        auto* behavior = (gmTableObject*)GM_MOBJECT(machine, owner.m_value.m_ref);
        gmVariable main = behavior->Get(machine, "mainpb");
        if (main.m_type == GM_TABLE) body = main;
    }
    if (body.m_type != GM_TABLE) body = physics->Get(machine, "body");
    if (body.m_type != GM_TABLE) return false;
    auto* table = (gmTableObject*)GM_MOBJECT(machine, body.m_value.m_ref);
    bodyCircle(machine, table, x, y, radius);
    if (radius < 0.05f) radius = 0.35f;
    return true;
}

bool probeEntityContact(gmMachine* machine, gmTableObject* physics, gmTableObject* other, float& nx, float& ny, float& cx, float& cy) {
    float x = 0, y = 0, radius = 0.35f;
    if (!physicsCircle(machine, physics, x, y, radius) || !other) return false;
    PolySep sep;
    if (separateGround(*machine, other, x, y, radius, sep)) {
        if (!sep.hit) return false;
        nx = sep.nx;
        ny = sep.ny;
        cx = sep.qx;
        cy = sep.qy;
        return true;
    }
    float ox = 0, oy = 0, oRadius = 0.35f;
    if (!entityAnchor(*machine, other, ox, oy, oRadius)) return false;
    const float dx = x - ox;
    const float dy = y - oy;
    const float dist = std::hypot(dx, dy);
    if (dist > radius + oRadius + 0.05f) return false;
    if (dist > 1.0e-4f) {
        nx = dx / dist;
        ny = dy / dist;
    } else {
        nx = 0.0f;
        ny = 1.0f;
    }
    cx = ox;
    cy = oy;
    return true;
}

int collectTouchingGrounds(gmMachine* machine, gmTableObject* physics, gmTableObject* items) {
    float x = 0, y = 0, radius = 0.35f;
    if (!physicsCircle(machine, physics, x, y, radius) || !items) return 0;
    gmTableObject* all = entityAllTable(machine);
    if (!all) return 0;
    std::vector<HostShape> queryShapes;
    physicsShapes(machine, physics, queryShapes);
    int count = 0;
    const int total = all->Count();
    for (int index = 0; index < total; ++index) {
        gmVariable value = all->Get(index);
        if (value.m_type != GM_TABLE) continue;
        auto* ground = (gmTableObject*)GM_MOBJECT(machine, value.m_value.m_ref);
        const gmVariable otherPhysics = ground->Get(machine, "PhysicsData");
        if (otherPhysics.m_type == GM_TABLE && GM_MOBJECT(machine, otherPhysics.m_value.m_ref) == physics) continue;
        std::vector<std::pair<float, float>> polygon;
        const bool terrain = groundPoly(*machine, ground, polygon);
        if (!terrain && fieldFloat(ground, machine, "_hostEnabled", 1) == 0) continue;
        if (!fillShapeContacts(machine, physics, ground, nullptr, nullptr, &queryShapes)) {
            if (!terrain || !separateCircle(x, y, radius, polygon).hit) continue;
        }
        items->Set(machine, count++, value);
    }
    // Main's non-EntityBase wall can live outside the level entity registry.
    const gmVariable main = levelMain(machine);
    if (main.m_type == GM_TABLE) {
        const gmVariable wall = ((gmTableObject*)GM_MOBJECT(machine, main.m_value.m_ref))->Get(machine, "wallEntity");
        if (wall.m_type == GM_TABLE) {
            auto* border = behaviorForEntityShell(machine, (gmTableObject*)GM_MOBJECT(machine, wall.m_value.m_ref));
            bool present = false;
            for (int i = 0; i < count; ++i) {
                const gmVariable value = items->Get(i);
                present = present || (value.m_type == GM_TABLE &&
                    behaviorForEntityShell(machine, (gmTableObject*)GM_MOBJECT(machine, value.m_value.m_ref)) == border);
            }
            if (!present && fillShapeContacts(machine, physics, border, nullptr, nullptr, &queryShapes))
                items->Set(machine, count++, gmVariable(border));
        }
    }
    return count;
}

bool segmentEdge(float x0, float y0, float x1, float y1, float ax, float ay, float bx, float by, float& lambda, float& nx, float& ny) {
    const float rx = x1 - x0, ry = y1 - y0;
    const float sx = bx - ax, sy = by - ay;
    const float den = rx * sy - ry * sx;
    if (std::fabs(den) < 1.0e-8f) return false;
    const float qpx = ax - x0, qpy = ay - y0;
    const float t = (qpx * sy - qpy * sx) / den;
    const float u = (qpx * ry - qpy * rx) / den;
    if (t < 0.0f || t > 1.0f || u < 0.0f || u > 1.0f) return false;
    float enx = sy, eny = -sx;
    const float len = std::hypot(enx, eny);
    if (len < 1.0e-6f) return false;
    enx /= len;
    eny /= len;
    if (enx * rx + eny * ry > 0.0f) {
        enx = -enx;
        eny = -eny;
    }
    lambda = t;
    nx = enx;
    ny = eny;
    return true;
}

bool segmentCircle(float x0, float y0, float x1, float y1, float cx, float cy, float radius, float& lambda, float& nx, float& ny) {
    const float dx = x1 - x0, dy = y1 - y0;
    const float fx = x0 - cx, fy = y0 - cy;
    const float a = dx * dx + dy * dy;
    if (a < 1.0e-8f) return false;
    const float b = 2.0f * (fx * dx + fy * dy);
    const float c = fx * fx + fy * fy - radius * radius;
    const float disc = b * b - 4.0f * a * c;
    if (disc < 0.0f) return false;
    const float root = std::sqrt(disc);
    float t = (-b - root) / (2.0f * a);
    if (t < 0.0f || t > 1.0f) t = (-b + root) / (2.0f * a);
    if (t < 0.0f || t > 1.0f) return false;
    float hx = x0 + dx * t - cx;
    float hy = y0 + dy * t - cy;
    const float len = std::hypot(hx, hy);
    if (len < 1.0e-5f) return false;
    lambda = t;
    nx = hx / len;
    ny = hy / len;
    return true;
}

int raycastQuery(gmThread* a_thread, RaycastScope scope, bool iterator) {
    gmMachine* machine = a_thread->GetMachine();
    float x0 = 0.0f, y0 = 0.0f, x1 = 0.0f, y1 = 0.0f;
    if (!paramVec(a_thread, 0, x0, y0) || !paramVec(a_thread, 1, x1, y1)) {
        if (iterator) return gm_emptyIterator(a_thread);
        a_thread->PushInt(0);
        return GM_OK;
    }
    const bool world = scope == RaycastScope::World;
    const int count = a_thread->GetNumParams();
    const bool alreadyColliding = world && count > 2 && a_thread->ParamFloatOrInt(2, 0) != 0;
    const bool sensors = world && count > 3 && a_thread->ParamFloatOrInt(3, 0) != 0;
    const int exclude = world && count > 6 ? (int)a_thread->ParamFloatOrInt(6, 0) : 0;
    const int include = world && count > 7 && !a_thread->Param(7).IsNull() ? (int)a_thread->ParamFloatOrInt(7, ~0) : ~0;
    const int resultIndex = world ? 4 : 2;
    gmTableObject* result = count > resultIndex && a_thread->ParamType(resultIndex) == GM_TABLE ?
        a_thread->ParamTable(resultIndex) : nullptr;
    gmTableObject* excludedBodies = world && count > 5 && a_thread->ParamType(5) == GM_TABLE ?
        a_thread->ParamTable(5) : nullptr;
    struct Hit {
        gmTableObject* entity = nullptr;
        float lambda = 2, nx = 0, ny = 1;
    };
    std::vector<Hit> hits;
    auto trace = [&](gmTableObject* entity, gmTableObject* physics, gmTableObject* body) {
        std::vector<std::pair<float, float>> polygon;
        const bool terrain = !body && entity && groundPoly(*machine, entity, polygon);
        // Native terrain remains in the world when its script body is culled.
        if (!terrain && entity && fieldFloat(entity, machine, "_hostEnabled", 1) == 0) return;
        std::vector<HostShape> shapes;
        if (body) bodyShapes(machine, body, shapes);
        else physicsShapes(machine, physics, shapes);
        if (terrain) {
            HostShape surface;
            const gmVariable primary = entity->Get(machine, surfaceBodyKey(entity, machine));
            if (primary.m_type == GM_TABLE)
                surface.body = (gmTableObject*)GM_MOBJECT(machine, primary.m_value.m_ref);
            else if (!shapes.empty()) surface.body = shapes.front().body;
            surface.polygon = std::move(polygon);
            shapes = {std::move(surface)};
        }
        Hit hit;
        hit.entity = entity;
        for (const auto& shape : shapes) {
            if (!sensors && shape.sensor) continue;
            const int category = shape.body ? (int)fieldFloat(shape.body, machine, "category", -1) : 4;
            if (!(include & category) || (exclude & category)) continue;
            bool excluded = false;
            for (int i = 0; excludedBodies && i < excludedBodies->Count(); ++i) {
                const gmVariable value = excludedBodies->Get(i);
                if (value.m_type == GM_TABLE && GM_MOBJECT(machine, value.m_value.m_ref) == shape.body)
                    excluded = true;
            }
            if (excluded) continue;
            PolySep inside;
            if (!shape.polygon.empty()) inside = separateCircle(x0, y0, 0, shape.polygon);
            else {
                const float distance = std::hypot(x0 - shape.x, y0 - shape.y);
                inside.pen = shape.radius - distance;
                inside.nx = distance > 1.0e-6f ? (x0 - shape.x) / distance : 0;
                inside.ny = distance > 1.0e-6f ? (y0 - shape.y) / distance : 1;
            }
            if (inside.pen > 0) {
                if (alreadyColliding) {
                    hit.lambda = 0;
                    hit.nx = inside.nx;
                    hit.ny = inside.ny;
                }
                continue;
            }
            auto accept = [&](float lambda, float nx, float ny) {
                if (lambda < hit.lambda) {
                    hit.lambda = lambda;
                    hit.nx = nx;
                    hit.ny = ny;
                }
            };
            float lambda, nx, ny;
            if (shape.radius > 0 && segmentCircle(x0, y0, x1, y1, shape.x, shape.y, shape.radius, lambda, nx, ny))
                accept(lambda, nx, ny);
            for (size_t edge = 0; edge < shape.polygon.size(); ++edge) {
                const auto& a = shape.polygon[edge];
                const auto& b = shape.polygon[(edge + 1) % shape.polygon.size()];
                if (segmentEdge(x0, y0, x1, y1, a.first, a.second, b.first, b.second, lambda, nx, ny))
                    accept(lambda, nx, ny);
            }
        }
        if (hit.lambda <= 1) hits.push_back(hit);
    };
    gmTableObject* all = entityAllTable(machine);
    const int entities = world ? (all ? all->Count() : 0) : 1;
    for (int index = 0; index < entities; ++index) {
        if (!world) {
            gmTableObject* self = thisTable(a_thread);
            if (scope == RaycastScope::Body) trace(nullptr, nullptr, self);
            else {
                const gmVariable owner = self ? self->Get(machine, "_hostOwner") : gmVariable(GM_NULL, 0);
                trace(owner.m_type == GM_TABLE ? behaviorForEntityShell(machine,
                    (gmTableObject*)GM_MOBJECT(machine, owner.m_value.m_ref)) : nullptr, self, nullptr);
            }
        } else {
            const gmVariable value = all->Get(index);
            if (value.m_type != GM_TABLE) continue;
            auto* entity = behaviorForEntityShell(machine, (gmTableObject*)GM_MOBJECT(machine, value.m_value.m_ref));
            if (!entity) continue;
            const gmVariable physics = entity->Get(machine, "PhysicsData");
            trace(entity, physics.m_type == GM_TABLE ? (gmTableObject*)GM_MOBJECT(machine, physics.m_value.m_ref) : nullptr, nullptr);
        }
    }
    std::stable_sort(hits.begin(), hits.end(), [](const Hit& a, const Hit& b) { return a.lambda < b.lambda; });
    if (result && !hits.empty()) {
        const auto& hit = hits.front();
        if (hit.entity) result->Set(machine, "entity", gmVariable(hit.entity));
        result->Set(machine, "lambda", gmVariable(hit.lambda));
        result->Set(machine, "nx", gmVariable(hit.nx));
        result->Set(machine, "ny", gmVariable(hit.ny));
        result->Set(machine, "x", gmVariable(x0 + (x1 - x0) * hit.lambda));
        result->Set(machine, "y", gmVariable(y0 + (y1 - y0) * hit.lambda));
    }
    if (iterator) {
        auto* items = machine->AllocTableObject();
        auto* it = machine->AllocTableObject();
        it->Set(machine, "_hostItems", gmVariable(items));
        it->Set(machine, "_hostIdx", gmVariable(0));
        bindMethod(machine, it, "isValid", gm_iterValid);
        bindMethod(machine, it, "goToNext", gm_iterNext);
        bindMethod(machine, it, "get", gm_iterGet);
        for (const auto& hit : hits) {
            bool present = false;
            for (int i = 0; i < items->Count(); ++i)
                present = present || items->Get(i).m_value.m_ref == gmVariable(hit.entity).m_value.m_ref;
            if (!present) items->Set(machine, items->Count(), gmVariable(hit.entity));
        }
        a_thread->PushTable(it);
        return GM_OK;
    }
    a_thread->PushInt(hits.empty() ? 0 : 1);
    return GM_OK;
}

void keepPlayerOnGround(gmMachine& machine, const std::vector<HostGround>& grounds, gmTableObject* player, gmTableObject* body, float dtMs) {
    g_playerContacts.clear();
    gmVariable physics = player->Get(&machine, "PhysicsData");
    g_playerPhysics = physics.m_type == GM_TABLE ? (gmTableObject*)GM_MOBJECT(&machine, physics.m_value.m_ref) : nullptr;
    if (fieldFloat(body, &machine, "sensor", 0) != 0) return;
    float radius = fieldFloat(player, &machine, "radius", 0.5f);
    if (radius < 0.05f) radius = 0.5f;
    float x = fieldFloat(body, &machine, "x", 0.0f);
    float y = fieldFloat(body, &machine, "y", 0.0f);
    float vx = fieldFloat(body, &machine, "vx", 0.0f);
    float vy = fieldFloat(body, &machine, "vy", 0.0f);
    bool stickyOn = true;
    {
        const gmVariable sticky = player->Get(&machine, "stickyOn");
        if (sticky.m_type == GM_INT) stickyOn = sticky.m_value.m_int != 0;
        else if (sticky.m_type == GM_FLOAT) stickyOn = sticky.m_value.m_float != 0.0f;
        else if (sticky.m_type != GM_NULL) stickyOn = false;
    }
    const gmVariable dir = player->Get(&machine, "logicalDir");
    const float dirPerc = fieldFloat(player, &machine, "dirPerc", 0);
    auto* logical = dir.m_type == GM_TABLE ? (gmTableObject*)GM_MOBJECT(&machine, dir.m_value.m_ref) : nullptr;
    const float lx = logical ? fieldFloat(logical, &machine, "x", 0) : 0;
    const float ly = logical ? fieldFloat(logical, &machine, "y", 0) : 0;
    auto alignment = [&](float nx, float ny) {
        return dirPerc > 0.05f ? std::fabs(lx * -ny + ly * nx) : 0.0f;
    };
    auto styleOf = [&](gmTableObject* ground) {
        gmVariable cd = ground->Get(&machine, "configureData");
        if (cd.m_type != GM_TABLE) return 0;
        auto* cdt = (gmTableObject*)GM_MOBJECT(&machine, cd.m_value.m_ref);
        return (int)fieldFloat(cdt, &machine, "style", 0.0f);
    };
    const float stickySnap = 0.18f;
    for (int iter = 0; iter < 4; ++iter) {
        float bestPen = 0.0f;
        PolySep best;
        for (const auto& ground : grounds) {
            if (ground.entity == player) continue;
            const PolySep sep = separateGroundGeometry(ground, x, y, radius, &machine, body);
            if (sep.pen <= bestPen) continue;
            bestPen = sep.pen;
            best = sep;
        }
        if (bestPen <= 0.0f) break;
        float step = best.pen;
        const float limit = radius * 0.5f;
        if (step > limit) step = limit;
        x += best.nx * step;
        y += best.ny * step;
    }
    const bool takingOff = fieldFloat(player, &machine, "floatGravity", 0) != 0 &&
        fieldFloat(player, &machine, "msSinceJump", 1.0e9f) <=
        fieldFloat(player, &machine, "noPhysicsAfterJumpTime", 71);
    // Honour the retail takeoff interval even on steep slopes, where a jump's
    // outward component is smaller than the normal adhesion speed cutoff.
    if (stickyOn && !takingOff) {
        const float jumpCut = std::max(0.008f, fieldFloat(player, &machine, "jumpSpeed", 0.012f) * 0.8f);
        float bestPen = -1.0e9f;
        float bestAlignment = -1;
        PolySep glue;
        bool haveGlue = false;
        for (const auto& ground : grounds) {
            if (ground.entity == player || !ground.hangable || styleOf(ground.entity) != 0) continue;
            const PolySep sep = separateGroundGeometry(ground, x, y, radius, &machine, body);
            if (sep.pen < -stickySnap) continue;
            const float score = sep.pen >= -0.02f ? 1 + alignment(sep.nx, sep.ny) : 0;
            if (score < bestAlignment || (score == bestAlignment && sep.pen <= bestPen)) continue;
            const float outward = vx * sep.nx + vy * sep.ny;
            if (outward >= jumpCut) continue;
            bestPen = sep.pen;
            bestAlignment = score;
            glue = sep;
            haveGlue = true;
        }
        if (haveGlue) {
            const float outward = vx * glue.nx + vy * glue.ny;
            vx -= glue.nx * outward;
            vy -= glue.ny * outward;
            if (glue.pen < 0.0f) {
                float pull = -glue.pen;
                const float cap = radius * 0.45f;
                if (pull > cap) pull = cap;
                x -= glue.nx * pull;
                y -= glue.ny * pull;
            }
        }
    }
    bool haveWalk = false, haveWall = false;
    float walkNx = 0.0f, walkNy = 1.0f, walkPen = -1.0e9f;
    float wallNx = 0.0f, wallNy = 1.0f, wallPen = -1.0e9f;
    for (const auto& ground : grounds) {
        auto* table = ground.entity;
        if (table == player) continue;
        const PolySep sep = separateGroundGeometry(ground, x, y, radius, &machine, body);
        if (!sep.hit || sep.pen < -0.02f) continue;
        g_playerContacts.push_back({table, sep.nx, sep.ny, sep.qx, sep.qy});
        const bool walkable = sep.ny > 0.25f;
        const bool betterWalk = walkable && (!haveWalk || sep.ny > walkNy + 0.05f || (sep.ny > walkNy - 0.05f && sep.pen > walkPen));
        if (betterWalk) {
            haveWalk = true;
            walkNx = sep.nx;
            walkNy = sep.ny;
            walkPen = sep.pen;
        } else if (sep.pen > wallPen) {
            haveWall = true;
            wallNx = sep.nx;
            wallNy = sep.ny;
            wallPen = sep.pen;
        }
    }
    if (haveWalk || haveWall) {
        const float nx = haveWalk ? walkNx : wallNx;
        const float ny = haveWalk ? walkNy : wallNy;
        const float into = vx * nx + vy * ny;
        if (into < 0.0f) {
            vx -= nx * into;
            vy -= ny * into;
        }
    }
    // Hangable ground (style 0) should carry the player along the surface. The
    // script walk often bails before it writes that tangent, so a jump is the
    // only input that still moves them.
    if (stickyOn && !takingOff && !g_playerContacts.empty()) {
        const PlayerContact* sticky = nullptr;
        float best = -1.0f;
        for (const PlayerContact& contact : g_playerContacts) {
            if (!contact.ground) continue;
            if (std::none_of(grounds.begin(), grounds.end(), [&](const HostGround& ground) {
                return ground.entity == contact.ground && ground.hangable;
            })) continue;
            gmVariable cd = contact.ground->Get(&machine, "configureData");
            int style = 0;
            if (cd.m_type == GM_TABLE) {
                auto* cdt = (gmTableObject*)GM_MOBJECT(&machine, cd.m_value.m_ref);
                style = (int)fieldFloat(cdt, &machine, "style", 0.0f);
            }
            if (style != 0) continue;
            float tx = -contact.ny, ty = contact.nx;
            if (lx * tx + ly * ty < 0) { tx = -tx; ty = -ty; }
            if (std::any_of(g_playerContacts.begin(), g_playerContacts.end(), [&](const PlayerContact& other) {
                return tx * other.nx + ty * other.ny < -0.01f;
            })) continue;
            const float score = alignment(contact.nx, contact.ny);
            if (score <= best) continue;
            best = score;
            sticky = &contact;
        }
        if (sticky && dir.m_type == GM_TABLE && dirPerc > 0.05f) {
            float tx = -sticky->ny;
            float ty = sticky->nx;
            float along = lx * tx + ly * ty;
            if (along < 0.0f) {
                tx = -tx;
                ty = -ty;
                along = -along;
            }
            float maxHang = fieldFloat(player, &machine, "maxHangSpeed", 0.0f);
            if (maxHang <= 0.0f) maxHang = (39.0365f / 64.0f) / 51.0f * 0.7f;
            const float want = dirPerc * along * maxHang;
            const float have = vx * tx + vy * ty;
            // Match the script's hangMoveAcc. Snapping to full hang speed in one
            // frame launches the player off a steep face before they can turn.
            float add = want - have;
            const float acc = maxHang / 61.0f * (dtMs > 0.0f ? dtMs : 16.0f);
            if (add > acc) add = acc;
            if (add < 0.0f) add = 0.0f;
            if (want > 0.0004f && add > 0.0f) {
                vx += add * tx;
                vy += add * ty;
            }
        }
    }
    float ang = fieldFloat(body, &machine, "ang", 0.0f);
    float surfaceX = 0, surfaceY = 0;
    playerSurfaceVelocity(&machine, player, surfaceX, surfaceY);
    if (radius > 0.05f) ang -= ((vx - surfaceX) * dtMs) / radius;
    body->Set(&machine, "x", gmVariable(x));
    body->Set(&machine, "y", gmVariable(y));
    body->Set(&machine, "vx", gmVariable(vx));
    body->Set(&machine, "vy", gmVariable(vy));
    body->Set(&machine, "ang", gmVariable(ang));
    // Ground contacts are skipped by the touch dispatcher, so fire and danger
    // floors never reach checkDeath. The script still decides immunity and death.
    for (const PlayerContact& contact : g_playerContacts) {
        if (!contact.ground) continue;
        gmVariable cd = contact.ground->Get(&machine, "configureData");
        if (cd.m_type != GM_TABLE) continue;
        auto* cdt = (gmTableObject*)GM_MOBJECT(&machine, cd.m_value.m_ref);
        const int style = (int)fieldFloat(cdt, &machine, "style", 0.0f);
        if (style != 2 && style != 3) continue;
        gmVariable who(contact.ground);
        if (failed(callMethod(machine, gmVariable(player), "checkDeath", &who, 1, nullptr))) dumpLog(machine);
        break;
    }
}

void ensureJumpNormal(gmMachine& machine) {
    if (g_playerContacts.empty() || g_playerContacts[0].ny <= 0.0f) return;
    const gmVariable rooted = machine.GetGlobals()->Get(&machine, "__ss_all");
    if (rooted.m_type != GM_TABLE) return;
    auto* all = (gmTableObject*)GM_MOBJECT(&machine, rooted.m_value.m_ref);
    const int count = all->Count();
    for (int index = 0; index < count; ++index) {
        gmVariable value = all->Get(index);
        if (value.m_type != GM_TABLE) continue;
        auto* table = (gmTableObject*)GM_MOBJECT(&machine, value.m_value.m_ref);
        gmVariable name = table->Get(&machine, "_hostProc");
        if (name.m_type != GM_STRING) continue;
        const char* text = ((gmStringObject*)GM_MOBJECT(&machine, name.m_value.m_ref))->GetString();
        if (!text || !std::strstr(text, "Platformer_Player")) continue;
        if (table->Get(&machine, "lastJumpNormal").m_type == GM_TABLE) return;
        const PlayerContact& contact = g_playerContacts[0];
        table->Set(&machine, "lastJumpNormal", makeVec(&machine, contact.nx, contact.ny));
        return;
    }
}

void stepPlayCamera(gmMachine& machine, float dtMs) {
    gmVariable mainVar = levelMain(&machine);
    if (mainVar.m_type != GM_TABLE) return;
    auto* main = (gmTableObject*)GM_MOBJECT(&machine, mainVar.m_value.m_ref);
    gmVariable player = main->Get(&machine, "player");
    if (player.m_type != GM_TABLE) return;
    auto* shell = (gmTableObject*)GM_MOBJECT(&machine, player.m_value.m_ref);
    gmVariable behavior = player;
    gmVariable linked = shell->Get(&machine, "_hostBehavior");
    if (linked.m_type == GM_TABLE) behavior = linked;
    auto* beh = (gmTableObject*)GM_MOBJECT(&machine, behavior.m_value.m_ref);
    gmVariable pb = beh->Get(&machine, "mainpb");
    if (pb.m_type != GM_TABLE) return;
    auto* body = (gmTableObject*)GM_MOBJECT(&machine, pb.m_value.m_ref);
    const float px = fieldFloat(body, &machine, "x", 0.0f);
    const float py = fieldFloat(body, &machine, "y", 0.0f);
    const float screenW = 39.0365f;
    const float screenH = screenW * 9.0f / 16.0f;
    const int sx = (int)std::floor(px / screenW);
    const int sy = (int)std::floor(py / screenH);
    const int cx = screenField(main, &machine, "currentScreenX");
    const int cy = screenField(main, &machine, "currentScreenY");
    // Retail palette selection follows the camera target as well as the scene.
    const gmVariable cameraVar = main->Get(&machine, "camera");
    if (cameraVar.m_type == GM_TABLE) {
        auto* camera = (gmTableObject*)GM_MOBJECT(&machine, cameraVar.m_value.m_ref);
        const gmVariable axesVar = camera->Get(&machine, "axis");
        if (axesVar.m_type == GM_TABLE) {
            auto* axes = (gmTableObject*)GM_MOBJECT(&machine, axesVar.m_value.m_ref);
            for (int i = 0; i < 2; ++i) {
                const gmVariable axisVar = axes->Get(i);
                if (axisVar.m_type != GM_TABLE) continue;
                auto* axis = (gmTableObject*)GM_MOBJECT(&machine, axisVar.m_value.m_ref);
                axis->Set(&machine, "targetScreen", gmVariable(i == 0 ? sx : sy));
            }
        }
    }
    if (sx != cx || sy != cy) {
        main->Set(&machine, "currentScreenX", gmVariable(sx));
        main->Set(&machine, "currentScreenY", gmVariable(sy));
        callMethod(machine, mainVar, "enterCurrentScreen", nullptr, 0, nullptr);
        const gmVariable rooted = machine.GetGlobals()->Get(&machine, "__ss_all");
        if (rooted.m_type == GM_TABLE) {
            auto* all = (gmTableObject*)GM_MOBJECT(&machine, rooted.m_value.m_ref);
            const int count = all->Count();
            gmVariable enabled(1);
            gmVariable disabled(0);
            for (int index = 0; index < count; ++index) {
                gmVariable value = all->Get(index);
                if (value.m_type != GM_TABLE) continue;
                auto* table = (gmTableObject*)GM_MOBJECT(&machine, value.m_value.m_ref);
                gmVariable name = table->Get(&machine, "_hostProc");
                if (name.m_type != GM_STRING) continue;
                const char* text = ((gmStringObject*)GM_MOBJECT(&machine, name.m_value.m_ref))->GetString();
                if (!text || std::strstr(text, "Process") || std::strstr(text, "Platformer_Player")) continue;
                if (std::strstr(text, "Ground") || std::strstr(text, "Wall")) continue;
                ensureEntityConfigured(machine, table);
                const bool occupied = entityOccupiesScreen(&machine, table, sx, sy);
                const bool wasEnabled = fieldFloat(table, &machine, "_hostEnabled", 1) != 0;
                // enterCurrentScreen may already have activated or culled this entity.
                if (occupied == wasEnabled) continue;
                if (occupied) {
                    callMethod(machine, value, "reset", nullptr, 0, nullptr);
                    callMethod(machine, value, "setIsEnabled", &enabled, 1, nullptr);
                    callMethod(machine, value, "onEnable", nullptr, 0, nullptr);
                } else {
                    callMethod(machine, value, "setIsEnabled", &disabled, 1, nullptr);
                    callMethod(machine, value, "onDisable", nullptr, 0, nullptr);
                }
            }
        }
    }
    g_camX = (float)sx * screenW + screenW * 0.5f;
    g_camY = (float)sy * screenH + screenH * 0.5f;
    (void)dtMs;
}

bool ridesGround(const char* text) {
    if (!text) return false;
    return std::strstr(text, "Critter") || std::strstr(text, "Goomba") ||
        !std::strcmp(text, "Platformer_EntityPacks_CraigCat");
}

void settleMover(gmMachine& machine, const std::vector<HostGround>& grounds, gmTableObject* body) {
    float x = 0.0f, y = 0.0f, radius = 0.35f;
    bodyCircle(&machine, body, x, y, radius);
    const float ox = x - fieldFloat(body, &machine, "x", 0.0f);
    const float oy = y - fieldFloat(body, &machine, "y", 0.0f);
    float vx = fieldFloat(body, &machine, "vx", 0.0f);
    float vy = fieldFloat(body, &machine, "vy", 0.0f);
    if (radius < 0.02f) radius = 0.02f;
    for (int iter = 0; iter < 3; ++iter) {
        float bestPen = 0.0f;
        PolySep best;
        for (const auto& ground : grounds) {
            const PolySep sep = separateGroundGeometry(ground, x, y, radius, &machine, body);
            if (!sep.hit || sep.pen <= bestPen) continue;
            bestPen = sep.pen;
            best = sep;
        }
        if (bestPen <= 0.0f) break;
        x += best.nx * bestPen;
        y += best.ny * bestPen;
    }
    for (const auto& ground : grounds) {
        const PolySep sep = separateGroundGeometry(ground, x, y, radius, &machine, body);
        if (!sep.hit || sep.pen < -0.02f) continue;
        const float into = vx * sep.nx + vy * sep.ny;
        if (into < 0.0f) {
            vx -= sep.nx * into;
            vy -= sep.ny * into;
        }
    }
    body->Set(&machine, "x", gmVariable(x - ox));
    body->Set(&machine, "y", gmVariable(y - oy));
    body->Set(&machine, "vx", gmVariable(vx));
    body->Set(&machine, "vy", gmVariable(vy));
}

void resolveCrateContact(gmMachine& machine, gmTableObject* body, const PolySep& contact,
                         float inverseInertia, float surfaceVX, float surfaceVY) {
    const float inverseMass = 1 / fieldFloat(body, &machine, "mass", 1);
    const float friction = fieldFloat(body, &machine, "friction", 0);
    const float x = fieldFloat(body, &machine, "x", 0), y = fieldFloat(body, &machine, "y", 0);
    float vx = fieldFloat(body, &machine, "vx", 0) - surfaceVX;
    float vy = fieldFloat(body, &machine, "vy", 0) - surfaceVY;
    float omega = inverseInertia > 0 ? fieldFloat(body, &machine, "rotateVel", 0) : 0;
    const int points = contact.tangentRadius > 0.0001f ? 2 : 1;
    float normalImpulse[2]{}, tangentImpulse[2]{};
    for (int iteration = 0; iteration < 16; ++iteration) {
        for (int i = 0; i < points; ++i) {
            const float tangent = points == 1 ? 0 : (i == 0 ? -contact.tangentRadius : contact.tangentRadius);
            const float rx = contact.qx - contact.ny * tangent - x;
            const float ry = contact.qy + contact.nx * tangent - y;
            const float normalMoment = rx * contact.ny - ry * contact.nx;
            const float tangentMoment = rx * contact.nx + ry * contact.ny;
            const float normalSpeed = vx * contact.nx + vy * contact.ny + omega * normalMoment;
            const float nextNormal = std::max(0.0f, normalImpulse[i] -
                normalSpeed / (inverseMass + normalMoment * normalMoment * inverseInertia));
            const float normalDelta = nextNormal - normalImpulse[i];
            normalImpulse[i] = nextNormal;
            vx += contact.nx * normalDelta * inverseMass;
            vy += contact.ny * normalDelta * inverseMass;
            omega += normalMoment * normalDelta * inverseInertia;
            const float tangentSpeed = -vx * contact.ny + vy * contact.nx + omega * tangentMoment;
            const float nextTangent = std::clamp(tangentImpulse[i] -
                tangentSpeed / (inverseMass + tangentMoment * tangentMoment * inverseInertia),
                -friction * nextNormal, friction * nextNormal);
            const float tangentDelta = nextTangent - tangentImpulse[i];
            tangentImpulse[i] = nextTangent;
            vx -= contact.ny * tangentDelta * inverseMass;
            vy += contact.nx * tangentDelta * inverseMass;
            omega += tangentMoment * tangentDelta * inverseInertia;
        }
    }
    body->Set(&machine, "vx", gmVariable(vx + surfaceVX));
    body->Set(&machine, "vy", gmVariable(vy + surfaceVY));
    body->Set(&machine, "rotateVel", gmVariable(omega));
}

void stepHostMotion(gmMachine& machine, float dtMs) {
    if (!(dtMs > 0.0f)) return;
    const gmVariable rooted = machine.GetGlobals()->Get(&machine, "__ss_all");
    if (rooted.m_type != GM_TABLE) return;
    auto* all = (gmTableObject*)GM_MOBJECT(&machine, rooted.m_value.m_ref);
    const int count = all->Count();
    if (fieldFloat(machine.GetGlobals(), &machine, "__ss_hasForces", 0) != 0) {
        for (int index = 0; index < count; ++index) {
            const gmVariable value = all->Get(index);
            if (value.m_type != GM_TABLE) continue;
            auto* entity = (gmTableObject*)GM_MOBJECT(&machine, value.m_value.m_ref);
            if (fieldFloat(entity, &machine, "_hostEnabled", 1) == 0) continue;
            const gmVariable physics = entity->Get(&machine, "PhysicsData");
            if (physics.m_type != GM_TABLE) continue;
            auto* bodies = physicsBodyList(&machine, (gmTableObject*)GM_MOBJECT(&machine, physics.m_value.m_ref));
            for (int i = 0; i < bodies->Count(); ++i) {
                const gmVariable value = bodies->Get(i);
                if (value.m_type != GM_TABLE) continue;
                auto* body = (gmTableObject*)GM_MOBJECT(&machine, value.m_value.m_ref);
                const float fx = fieldFloat(body, &machine, "_hostForceX", 0);
                const float fy = fieldFloat(body, &machine, "_hostForceY", 0);
                const float torque = fieldFloat(body, &machine, "_hostTorque", 0);
                if (fx == 0 && fy == 0 && torque == 0) continue;
                const float mass = fieldFloat(body, &machine, "mass", 1);
                if (mass > 0) {
                    body->Set(&machine, "vx", gmVariable(fieldFloat(body, &machine, "vx", 0) + fx * dtMs / mass));
                    body->Set(&machine, "vy", gmVariable(fieldFloat(body, &machine, "vy", 0) + fy * dtMs / mass));
                    if (torque != 0)
                        body->Set(&machine, "rotateVel", gmVariable(fieldFloat(body, &machine, "rotateVel", 0) +
                            torque * bodyInverseInertia(&machine, body) * dtMs));
                }
                body->Set(&machine, "_hostForceX", gmVariable(0.0f));
                body->Set(&machine, "_hostForceY", gmVariable(0.0f));
                body->Set(&machine, "_hostTorque", gmVariable(0.0f));
            }
        }
        machine.GetGlobals()->Set(&machine, "__ss_hasForces", gmVariable(0));
    }
    std::vector<HostShape> walls;
    std::unordered_map<gmTableObject*, std::pair<float, float>> carriedVelocity;
    std::unordered_map<gmTableObject*, gmTableObject*> crateCarriers;
    const gmVariable main = levelMain(&machine);
    gmVariable wallEntity(GM_NULL, 0);
    if (main.m_type == GM_TABLE) {
        const gmVariable wall = ((gmTableObject*)GM_MOBJECT(&machine, main.m_value.m_ref))->Get(&machine, "wallEntity");
        if (wall.m_type == GM_TABLE) {
            screenWallShapes(&machine, (gmTableObject*)GM_MOBJECT(&machine, wall.m_value.m_ref), walls);
            wallEntity = gmVariable(behaviorForEntityShell(&machine, (gmTableObject*)GM_MOBJECT(&machine, wall.m_value.m_ref)));
        }
    }
    for (int index = 0; index < count; ++index) {
        const gmVariable value = all->Get(index);
        if (value.m_type != GM_TABLE) continue;
        auto* platform = (gmTableObject*)GM_MOBJECT(&machine, value.m_value.m_ref);
        if (fieldFloat(platform, &machine, "_hostEnabled", 1) == 0) continue;
        const gmVariable name = platform->Get(&machine, "_hostProc");
        if (name.m_type != GM_STRING) continue;
        const char* type = ((gmStringObject*)GM_MOBJECT(&machine, name.m_value.m_ref))->GetString();
        const bool controlled = !std::strcmp(type, "Platformer_EntityPacks_ControlledPlatform");
        if (!std::strstr(type, "BrianMover") && !controlled) continue;
        const gmVariable pb = platform->Get(&machine, "mainpb");
        if (pb.m_type != GM_TABLE) continue;
        auto* body = (gmTableObject*)GM_MOBJECT(&machine, pb.m_value.m_ref);
        const bool stopped = controlled && fieldFloat(body, &machine, "mass", 1) <= 0;
        HostGround previous;
        if (!groundGeometry(machine, platform, previous)) continue;
        const float oldX = fieldFloat(body, &machine, "x", 0), oldY = fieldFloat(body, &machine, "y", 0);
        const float vx = fieldFloat(body, &machine, "vx", 0), vy = fieldFloat(body, &machine, "vy", 0);
        const float travel = std::hypot(vx, vy) * dtMs;
        const int steps = stopped ? 0 : (int)std::clamp(std::ceil(travel / 0.1f), 1.0f, 256.0f);
        std::vector<gmVariable> collisions;
        for (int step = 0; step < steps; ++step) {
            body->Set(&machine, "x", gmVariable(fieldFloat(body, &machine, "x", 0) + fieldFloat(body, &machine, "vx", 0) * dtMs / steps));
            body->Set(&machine, "y", gmVariable(fieldFloat(body, &machine, "y", 0) + fieldFloat(body, &machine, "vy", 0) * dtMs / steps));
            for (int otherIndex = 0; otherIndex < count; ++otherIndex) {
                const gmVariable other = all->Get(otherIndex);
                if (other.m_type != GM_TABLE || other.m_value.m_ref == value.m_value.m_ref) continue;
                auto* terrain = (gmTableObject*)GM_MOBJECT(&machine, other.m_value.m_ref);
                std::vector<std::pair<float, float>> moving, fixed;
                if (!groundPoly(machine, terrain, fixed)) continue;
                if (controlled) {
                    std::vector<HostShape> shapes;
                    bodyShapes(&machine, body, shapes);
                    for (const auto& shape : shapes)
                        if (!shape.sensor && !shape.polygon.empty()) { moving = shape.polygon; break; }
                } else if (!groundPoly(machine, platform, moving)) continue;
                if (moving.empty()) continue;
                const PolySep sep = separatePolygons(moving, fixed);
                if (!sep.hit) continue;
                if (sep.pen > 0) {
                    body->Set(&machine, "x", gmVariable(fieldFloat(body, &machine, "x", 0) + sep.nx * sep.pen));
                    body->Set(&machine, "y", gmVariable(fieldFloat(body, &machine, "y", 0) + sep.ny * sep.pen));
                }
                const float into = fieldFloat(body, &machine, "vx", 0) * sep.nx + fieldFloat(body, &machine, "vy", 0) * sep.ny;
                if (into < 0) {
                    body->Set(&machine, "vx", gmVariable(fieldFloat(body, &machine, "vx", 0) - sep.nx * into));
                    body->Set(&machine, "vy", gmVariable(fieldFloat(body, &machine, "vy", 0) - sep.ny * into));
                }
                if (std::none_of(collisions.begin(), collisions.end(), [&](const gmVariable& old) { return old.m_value.m_ref == other.m_value.m_ref; }))
                    collisions.push_back(other);
            }
        }
        const float dx = fieldFloat(body, &machine, "x", 0) - oldX, dy = fieldFloat(body, &machine, "y", 0) - oldY;
        for (int riderIndex = 0; riderIndex < count; ++riderIndex) {
            const gmVariable riderVar = all->Get(riderIndex);
            if (riderVar.m_type != GM_TABLE) continue;
            auto* rider = (gmTableObject*)GM_MOBJECT(&machine, riderVar.m_value.m_ref);
            if (fieldFloat(rider, &machine, "_hostEnabled", 1) == 0) continue;
            const gmVariable riderName = rider->Get(&machine, "_hostProc");
            if (riderName.m_type != GM_STRING) continue;
            const char* riderType = ((gmStringObject*)GM_MOBJECT(&machine, riderName.m_value.m_ref))->GetString();
            const bool crate = !std::strcmp(riderType, "Platformer_EntityPacks_ComputerBoulder") ||
                               !std::strcmp(riderType, "Platformer_EntityPacks_TimedComputerBoulder");
            if (!crate && !std::strstr(riderType, "Platformer_Player")) continue;
            const gmVariable riderPB = rider->Get(&machine, "mainpb");
            if (riderPB.m_type != GM_TABLE) continue;
            auto* riderBody = (gmTableObject*)GM_MOBJECT(&machine, riderPB.m_value.m_ref);
            const float x = fieldFloat(riderBody, &machine, "x", 0), y = fieldFloat(riderBody, &machine, "y", 0);
            if (crate) {
                if (fieldFloat(riderBody, &machine, "mass", 0) <= 0 || crateCarriers.contains(riderBody)) continue;
                std::vector<HostShape> shapes;
                bodyShapes(&machine, riderBody, shapes);
                const PolySep support = separateBodyGround(&machine, riderBody, shapes, previous);
                if (!support.hit || support.ny < 0.25f ||
                    (fieldFloat(riderBody, &machine, "vy", 0) - fieldFloat(riderBody, &machine, "_hostCarrierVY", 0) > 0.008f &&
                     fieldFloat(riderBody, &machine, "vy", 0) > vy + 0.008f)) continue;
                std::vector<HostGround> obstacles;
                if (dx != 0 || dy != 0) {
                    for (int i = 0; i < count; ++i) {
                        const gmVariable other = all->Get(i);
                        if (other.m_type != GM_TABLE) continue;
                        auto* entity = (gmTableObject*)GM_MOBJECT(&machine, other.m_value.m_ref);
                        HostGround obstacle;
                        if (entity != platform && entity != rider && groundGeometry(machine, entity, obstacle))
                            obstacles.push_back(std::move(obstacle));
                    }
                }
                const int carrySteps = (int)std::clamp(std::ceil(std::hypot(dx, dy) / 0.1f), 1.0f, 256.0f);
                for (int i = 0; i < carrySteps; ++i) {
                    riderBody->Set(&machine, "x", gmVariable(fieldFloat(riderBody, &machine, "x", 0) + dx / carrySteps));
                    riderBody->Set(&machine, "y", gmVariable(fieldFloat(riderBody, &machine, "y", 0) + dy / carrySteps));
                    for (int iteration = 0; iteration < 4; ++iteration) {
                        shapes.clear();
                        bodyShapes(&machine, riderBody, shapes);
                        PolySep best;
                        for (const auto& obstacle : obstacles) {
                            const PolySep sep = separateBodyGround(&machine, riderBody, shapes, obstacle);
                            if (sep.hit && sep.pen > best.pen) best = sep;
                        }
                        if (best.pen <= 0) break;
                        riderBody->Set(&machine, "x", gmVariable(fieldFloat(riderBody, &machine, "x", 0) + best.nx * best.pen));
                        riderBody->Set(&machine, "y", gmVariable(fieldFloat(riderBody, &machine, "y", 0) + best.ny * best.pen));
                    }
                }
                const float carryVX = dx / dtMs, carryVY = dy / dtMs;
                riderBody->Set(&machine, "vx", gmVariable(fieldFloat(riderBody, &machine, "vx", 0) +
                    carryVX - fieldFloat(riderBody, &machine, "_hostCarrierVX", 0)));
                riderBody->Set(&machine, "vy", gmVariable(fieldFloat(riderBody, &machine, "vy", 0) +
                    carryVY - fieldFloat(riderBody, &machine, "_hostCarrierVY", 0)));
                riderBody->Set(&machine, "_hostCarrierVX", gmVariable(carryVX));
                riderBody->Set(&machine, "_hostCarrierVY", gmVariable(carryVY));
                carriedVelocity[riderBody] = {carryVX, carryVY};
                crateCarriers[riderBody] = body;
                continue;
            }
            const PolySep sep = separateGroundGeometry(previous, x, y,
                fieldFloat(rider, &machine, "radius", 0.5f), &machine, riderBody);
            const float away = (fieldFloat(riderBody, &machine, "vx", 0) - vx) * sep.nx +
                               (fieldFloat(riderBody, &machine, "vy", 0) - vy) * sep.ny;
            const float outward = fieldFloat(riderBody, &machine, "vx", 0) * sep.nx +
                                  fieldFloat(riderBody, &machine, "vy", 0) * sep.ny;
            if (!sep.hit || (away > 0.008f && (!controlled || outward > 0.008f)) ||
                (sep.ny < 0.25f && fieldFloat(rider, &machine, "stickyOn", 0) == 0)) continue;
            const gmVariable state = rider->Get(&machine, "state");
            if (fieldFloat(rider, &machine, "stickyOn", 0) != 0 && state.m_type == GM_TABLE) {
                auto* states = (gmTableObject*)GM_MOBJECT(&machine, state.m_value.m_ref);
                const gmVariable data = states->Get(&machine, "stateData");
                if (data.m_type == GM_TABLE) {
                    const gmVariable hang = ((gmTableObject*)GM_MOBJECT(&machine, data.m_value.m_ref))->Get(
                        (int)fieldFloat(rider, &machine, "HANG_STATEID", -1));
                    if (hang.m_type == GM_TABLE) {
                        const int anchor = (int)fieldFloat((gmTableObject*)GM_MOBJECT(&machine, hang.m_value.m_ref), &machine, "anchorBodyID", -1);
                        const auto attached = g_bodiesById.find(anchor);
                        // Descending/ascending controlled platforms must carry before
                        // support substeps; integrate anchored riders relative to that carry.
                        if (attached != g_bodiesById.end() && attached->second == body) {
                            if (!controlled) continue;
                            carriedVelocity[riderBody] = {vx, vy};
                        }
                    }
                }
            }
            riderBody->Set(&machine, "x", gmVariable(x + dx));
            riderBody->Set(&machine, "y", gmVariable(y + dy));
        }
        for (const gmVariable& collision : collisions)
            callMethod(machine, value, "onEntityCollide", &collision, 1, nullptr);
    }
    for (int index = 0; index < count; ++index) {
        const gmVariable value = all->Get(index);
        if (value.m_type != GM_TABLE) continue;
        auto* entity = (gmTableObject*)GM_MOBJECT(&machine, value.m_value.m_ref);
        if (fieldFloat(entity, &machine, "_hostEnabled", 1) == 0) continue;
        const gmVariable primary = entity->Get(&machine, "mainpb");
        const gmVariable physics = entity->Get(&machine, "PhysicsData");
        if (primary.m_type != GM_TABLE || physics.m_type != GM_TABLE) continue;
        auto* bodies = physicsBodyList(&machine, (gmTableObject*)GM_MOBJECT(&machine, physics.m_value.m_ref));
        const bool crate = entityBehaviorMatchesType(entity, &machine, "Platformer_EntityPacks_ComputerBoulder") ||
            entityBehaviorMatchesType(entity, &machine, "Platformer_EntityPacks_TimedComputerBoulder");
        for (int i = 0; i < bodies->Count(); ++i) {
            const gmVariable secondary = bodies->Get(i);
            if (secondary.m_type != GM_TABLE) continue;
            auto* body = (gmTableObject*)GM_MOBJECT(&machine, secondary.m_value.m_ref);
            // Crate primaries integrate contact-driven rotation in their collision substeps below.
            if (!crate || secondary.m_value.m_ref != primary.m_value.m_ref) {
                const float maximum = std::max(0.0f, fieldFloat(body, &machine, "maxRotateSpeed", 1));
                const float omega = std::clamp(fieldFloat(body, &machine, "rotateVel", 0), -maximum, maximum);
                body->Set(&machine, "rotateVel", gmVariable(omega));
                body->Set(&machine, "ang", gmVariable(fieldFloat(body, &machine, "ang", 0) + omega * dtMs));
            }
            if (secondary.m_value.m_ref == primary.m_value.m_ref) continue;
            body->Set(&machine, "x", gmVariable(fieldFloat(body, &machine, "x", 0) + fieldFloat(body, &machine, "vx", 0) * dtMs));
            body->Set(&machine, "y", gmVariable(fieldFloat(body, &machine, "y", 0) + fieldFloat(body, &machine, "vy", 0) * dtMs));
        }
    }
    // Platform and secondary-body motion is complete; reuse these exact surfaces
    // only for this native step, never across script updates or collections.
    std::vector<HostGround> grounds;
    for (int index = 0; index < count; ++index) {
        const gmVariable value = all->Get(index);
        if (value.m_type != GM_TABLE) continue;
        HostGround ground;
        if (groundGeometry(machine, (gmTableObject*)GM_MOBJECT(&machine, value.m_value.m_ref), ground))
            grounds.push_back(std::move(ground));
    }
    for (auto& ground : grounds) {
        const std::string name = entityInstanceTypeName(ground.entity, &machine);
        if (name != "Platformer_EntityPacks_ComputerBoulder" &&
            name != "Platformer_EntityPacks_TimedComputerBoulder") continue;
        const gmVariable pb = ground.entity->Get(&machine, "mainpb");
        if (pb.m_type != GM_TABLE) continue;
        auto* body = (gmTableObject*)GM_MOBJECT(&machine, pb.m_value.m_ref);
        if (fieldFloat(body, &machine, "mass", 0) <= 0) continue;
        const auto carried = carriedVelocity.find(body);
        const float carrierVX = carried != carriedVelocity.end() ? carried->second.first : 0;
        const float carrierVY = carried != carriedVelocity.end() ? carried->second.second : 0;
        body->Set(&machine, "vx", gmVariable(fieldFloat(body, &machine, "vx", 0) - carrierVX));
        body->Set(&machine, "vy", gmVariable(fieldFloat(body, &machine, "vy", 0) - carrierVY));
        const float inverseInertia = bodyInverseInertia(&machine, body);
        const float travel = (std::hypot(fieldFloat(body, &machine, "vx", 0), fieldFloat(body, &machine, "vy", 0)) +
            std::fabs(fieldFloat(body, &machine, "rotateVel", 0)) * fieldFloat(body, &machine, "radius", 1)) * dtMs;
        const int steps = (int)std::clamp(std::ceil(std::max(travel / 0.1f, dtMs / 8)), 1.0f, 256.0f);
        std::vector<gmTableObject*> collisions;
        for (int step = 0; step < steps; ++step) {
            body->Set(&machine, "x", gmVariable(fieldFloat(body, &machine, "x", 0) + fieldFloat(body, &machine, "vx", 0) * dtMs / steps));
            body->Set(&machine, "y", gmVariable(fieldFloat(body, &machine, "y", 0) + fieldFloat(body, &machine, "vy", 0) * dtMs / steps));
            const float maximum = fieldFloat(body, &machine, "maxRotateSpeed", 1.0f);
            const float omega = inverseInertia > 0 ?
                std::clamp(fieldFloat(body, &machine, "rotateVel", 0), -maximum, maximum) : 0;
            body->Set(&machine, "rotateVel", gmVariable(omega));
            body->Set(&machine, "ang", gmVariable(fieldFloat(body, &machine, "ang", 0) + omega * dtMs / steps));
            for (int iteration = 0; iteration < 4; ++iteration) {
                std::vector<HostShape> moving;
                bodyShapes(&machine, body, moving);
                PolySep best;
                best.pen = -1.0e9f;
                gmTableObject* hitBody = nullptr;
                gmTableObject* hitEntity = nullptr;
                for (const auto& other : grounds) {
                    if (other.entity == ground.entity) continue;
                    gmTableObject* fixed = nullptr;
                    const PolySep sep = separateBodyGround(&machine, body, moving, other, &fixed);
                    if (sep.hit && sep.pen > best.pen) {
                        best = sep;
                        hitBody = fixed;
                        hitEntity = other.entity;
                    }
                }
                if (!best.hit || best.pen < -0.00001f) break;
                if (std::find(collisions.begin(), collisions.end(), hitEntity) == collisions.end()) {
                    collisions.push_back(hitEntity);
                    gmVariable who = ground.entity->Get(&machine, "Entity");
                    if (who.m_type != GM_TABLE) who = gmVariable(ground.entity);
                    callMethod(machine, gmVariable(hitEntity), "onEntityCollide", &who, 1, nullptr);
                    gmVariable other = hitEntity->Get(&machine, "Entity");
                    if (other.m_type != GM_TABLE) other = gmVariable(hitEntity);
                    callMethod(machine, gmVariable(ground.entity), "onEntityCollide", &other, 1, nullptr);
                }
                if (hitBody && fieldFloat(hitBody, &machine, "sensor", 0) != 0) continue;
                body->Set(&machine, "x", gmVariable(fieldFloat(body, &machine, "x", 0) + best.nx * std::max(0.0f, best.pen)));
                body->Set(&machine, "y", gmVariable(fieldFloat(body, &machine, "y", 0) + best.ny * std::max(0.0f, best.pen)));
                const bool onCarrier = crateCarriers.contains(body) && crateCarriers.at(body) == hitBody;
                const float surfaceVX = onCarrier ? 0 : (hitBody ? fieldFloat(hitBody, &machine, "vx", 0) : 0) - carrierVX;
                const float surfaceVY = onCarrier ? 0 : (hitBody ? fieldFloat(hitBody, &machine, "vy", 0) : 0) - carrierVY;
                resolveCrateContact(machine, body, best, inverseInertia, surfaceVX, surfaceVY);
            }
        }
        body->Set(&machine, "vx", gmVariable(fieldFloat(body, &machine, "vx", 0) + carrierVX));
        body->Set(&machine, "vy", gmVariable(fieldFloat(body, &machine, "vy", 0) + carrierVY));
        if (carried == carriedVelocity.end()) {
            body->Set(&machine, "_hostCarrierVX", gmVariable(0.0f));
            body->Set(&machine, "_hostCarrierVY", gmVariable(0.0f));
        }
        HostGround updated;
        if (groundGeometry(machine, ground.entity, updated)) ground = std::move(updated);
    }
    for (int index = 0; index < count; ++index) {
        gmVariable value = all->Get(index);
        if (value.m_type != GM_TABLE) continue;
        auto* table = (gmTableObject*)GM_MOBJECT(&machine, value.m_value.m_ref);
        if (fieldFloat(table, &machine, "_hostEnabled", 1) == 0) continue;
        gmVariable pb = table->Get(&machine, "mainpb");
        if (pb.m_type != GM_TABLE) continue;
        auto* body = (gmTableObject*)GM_MOBJECT(&machine, pb.m_value.m_ref);
        gmVariable name = table->Get(&machine, "_hostProc");
        const char* text = nullptr;
        if (name.m_type == GM_STRING) text = ((gmStringObject*)GM_MOBJECT(&machine, name.m_value.m_ref))->GetString();
        if (text && (std::strstr(text, "BrianMover") ||
                     !std::strcmp(text, "Platformer_EntityPacks_ControlledPlatform") ||
                     !std::strcmp(text, "Platformer_EntityPacks_ComputerBoulder") ||
                     !std::strcmp(text, "Platformer_EntityPacks_TimedComputerBoulder"))) continue;
        const bool player = text && std::strstr(text, "Platformer_Player");
        const bool projectile = text && std::strstr(text, "BlockCannonBullet");
        const bool missile = text && !std::strcmp(text, "Platformer_EntityPacks_HappyAfricaChaseBass");
        if (projectile && fieldFloat(table, &machine, "bulletCache_used", 1) == 0) continue;
        const auto carried = carriedVelocity.find(body);
        if (carried != carriedVelocity.end()) {
            body->Set(&machine, "vx", gmVariable(fieldFloat(body, &machine, "vx", 0) - carried->second.first));
            body->Set(&machine, "vy", gmVariable(fieldFloat(body, &machine, "vy", 0) - carried->second.second));
        }
        const float vx = fieldFloat(body, &machine, "vx", 0.0f);
        const float vy = fieldFloat(body, &machine, "vy", 0.0f);
        const bool rider = !player && ridesGround(text);
        if (vx == 0.0f && vy == 0.0f && !player && !rider) continue;
        int steps = 1;
        const bool bounded = std::any_of(walls.begin(), walls.end(), [&](const HostShape& wall) {
            return screenWallBlocks(&machine, body, wall.body);
        });
        if (player || rider || projectile || missile || bounded) {
            float x = 0.0f, y = 0.0f, radius = 0.35f;
            bodyCircle(&machine, body, x, y, radius, projectile);
            if (player) radius = fieldFloat(table, &machine, "radius", radius);
            const float travel = std::hypot(vx, vy) * dtMs;
            steps = (int)std::clamp(std::ceil(travel / std::max(0.025f, radius * 0.5f)), 1.0f, 256.0f);
        }
        const float stepMs = dtMs / steps;
        std::vector<gmVariable> collisions;
        for (int step = 0; step < steps; ++step) {
            const float previousX = fieldFloat(body, &machine, "x", 0.0f);
            const float previousY = fieldFloat(body, &machine, "y", 0.0f);
            const float x = previousX + fieldFloat(body, &machine, "vx", 0.0f) * stepMs;
            const float y = previousY + fieldFloat(body, &machine, "vy", 0.0f) * stepMs;
            body->Set(&machine, "x", gmVariable(x));
            body->Set(&machine, "y", gmVariable(y));
            if (player) keepPlayerOnGround(machine, grounds, table, body, stepMs);
            else if (rider) settleMover(machine, grounds, body);
            else if (projectile || missile) {
                const gmVariable physics = table->Get(&machine, "PhysicsData");
                if (physics.m_type != GM_TABLE) continue;
                bool stopped = false;
                const int obstacles = missile ? (int)grounds.size() + (wallEntity.m_type == GM_TABLE ? 1 : 0) : count;
                for (int otherIndex = 0; otherIndex < obstacles; ++otherIndex) {
                    const gmVariable other = !missile ? all->Get(otherIndex) :
                        otherIndex < (int)grounds.size() ? gmVariable(grounds[(size_t)otherIndex].entity) : wallEntity;
                    if (other.m_type != GM_TABLE || other.m_value.m_ref == value.m_value.m_ref) continue;
                    if (std::any_of(collisions.begin(), collisions.end(),
                                    [&](const gmVariable& old) { return old.m_value.m_ref == other.m_value.m_ref; })) continue;
                    auto* terrain = (gmTableObject*)GM_MOBJECT(&machine, other.m_value.m_ref);
                    std::vector<std::pair<float, float>> polygon;
                    if ((!missile && !groundPoly(machine, terrain, polygon)) ||
                        !fillShapeContacts(&machine, (gmTableObject*)GM_MOBJECT(&machine, physics.m_value.m_ref),
                                           terrain, nullptr, missile ? body : nullptr, nullptr, missile)) continue;
                    collisions.push_back(other);
                    const gmVariable state = table->Get(&machine, "state");
                    gmVariable before, after;
                    callMethod(machine, state, "getState", nullptr, 0, &before);
                    callMethod(machine, value, "onEntityCollide", &other, 1, nullptr);
                    callMethod(machine, state, "getState", nullptr, 0, &after);
                    if (missile || fieldFloat(table, &machine, "bulletCache_used", 1) == 0 ||
                        (before.m_type == GM_INT && after.m_type == GM_INT && before.m_value.m_int != after.m_value.m_int)) {
                        if (missile) {
                            body->Set(&machine, "x", gmVariable(previousX));
                            body->Set(&machine, "y", gmVariable(previousY));
                        }
                        body->Set(&machine, "vx", gmVariable(0.0f));
                        body->Set(&machine, "vy", gmVariable(0.0f));
                        stopped = true;
                        break;
                    }
                }
                if (stopped) break;
            }
            if (missile) continue;
            for (const auto& wall : walls) {
                if (!screenWallBlocks(&machine, body, wall.body)) continue;
                float bx = 0, by = 0, radius = 0;
                bodyCircle(&machine, body, bx, by, radius);
                const PolySep sep = separateCircle(bx, by, radius, wall.polygon);
                if (!sep.hit || sep.pen <= 0) continue;
                body->Set(&machine, "x", gmVariable(fieldFloat(body, &machine, "x", 0) + sep.nx * sep.pen));
                body->Set(&machine, "y", gmVariable(fieldFloat(body, &machine, "y", 0) + sep.ny * sep.pen));
                const float into = fieldFloat(body, &machine, "vx", 0) * sep.nx + fieldFloat(body, &machine, "vy", 0) * sep.ny;
                if (into < 0) {
                    body->Set(&machine, "vx", gmVariable(fieldFloat(body, &machine, "vx", 0) - sep.nx * into));
                    body->Set(&machine, "vy", gmVariable(fieldFloat(body, &machine, "vy", 0) - sep.ny * into));
                }
            }
        }
        if (carried != carriedVelocity.end()) {
            body->Set(&machine, "vx", gmVariable(fieldFloat(body, &machine, "vx", 0) + carried->second.first));
            body->Set(&machine, "vy", gmVariable(fieldFloat(body, &machine, "vy", 0) + carried->second.second));
        }
    }
}

bool entityAnchor(gmMachine& machine, gmTableObject* table, float& x, float& y, float& radius) {
    if (!table) return false;
    radius = fieldFloat(table, &machine, "radius", 0.45f);
    const char* keys[] = {"pbnote", surfaceBodyKey(table, &machine)};
    for (const char* key : keys) {
        gmVariable pb = table->Get(&machine, key);
        if (pb.m_type != GM_TABLE) continue;
        auto* body = (gmTableObject*)GM_MOBJECT(&machine, pb.m_value.m_ref);
        x = fieldFloat(body, &machine, "x", 0.0f);
        y = fieldFloat(body, &machine, "y", 0.0f);
        radius = std::max(radius, fieldFloat(body, &machine, "radius", radius));
        if (entityBehaviorMatchesType(table, &machine, "Platformer_EntityPacks_SwayingTree"))
            radius = std::max(radius, fieldFloat(table, &machine, "headWidth", 0) * 0.5f);
        return true;
    }
    gmVariable cd = table->Get(&machine, "configureData");
    if (cd.m_type != GM_TABLE) return false;
    auto* cdt = (gmTableObject*)GM_MOBJECT(&machine, cd.m_value.m_ref);
    if (!tableNumber(cdt, &machine, "posX", x)) return false;
    tableNumber(cdt, &machine, "posY", y);
    return true;
}

std::vector<std::pair<gmTableObject*, gmTableObject*>> g_touches;

void dispatchCraigCatTouches(gmMachine& machine) {
    gmTableObject* all = entityAllTable(&machine);
    if (!all) return;
    std::vector<gmTableObject*> cats, controllers;
    for (int i = 0; i < all->Count(); ++i) {
        const gmVariable value = all->Get(i);
        if (value.m_type != GM_TABLE) continue;
        auto* entity = (gmTableObject*)GM_MOBJECT(&machine, value.m_value.m_ref);
        if (fieldFloat(entity, &machine, "_hostEnabled", 1) == 0 || entityTaggedForDeletion(entity, &machine)) continue;
        if (entityBehaviorMatchesType(entity, &machine, "Platformer_EntityPacks_CraigCat")) cats.push_back(entity);
        else if (entityBehaviorMatchesType(entity, &machine, "Platformer_EntityPacks_DoorGuard") ||
                 entityBehaviorMatchesType(entity, &machine, "Platformer_EntityPacks_PlatformController"))
            controllers.push_back(entity);
    }
    for (auto* cat : cats) {
        const gmVariable body = cat->Get(&machine, "mainpb");
        const gmVariable physics = cat->Get(&machine, "PhysicsData");
        if (body.m_type != GM_TABLE || physics.m_type != GM_TABLE) continue;
        gmVariable who = cat->Get(&machine, "Entity");
        if (who.m_type != GM_TABLE) who = gmVariable(cat);
        for (auto* controller : controllers) {
            if (!fillShapeContacts(&machine, (gmTableObject*)GM_MOBJECT(&machine, physics.m_value.m_ref),
                controller, nullptr, (gmTableObject*)GM_MOBJECT(&machine, body.m_value.m_ref), nullptr, true)) continue;
            callMethod(machine, gmVariable(controller), "onEntityCollide", &who, 1, nullptr);
            gmVariable other = controller->Get(&machine, "Entity");
            if (other.m_type != GM_TABLE) other = gmVariable(controller);
            callMethod(machine, gmVariable(cat), "onEntityCollide", &other, 1, nullptr);
        }
    }
}

void dispatchPlayerTouches(gmMachine& machine) {
    const gmVariable rooted = machine.GetGlobals()->Get(&machine, "__ss_all");
    if (rooted.m_type != GM_TABLE) return;
    auto* all = (gmTableObject*)GM_MOBJECT(&machine, rooted.m_value.m_ref);
    gmTableObject* player = nullptr;
    gmVariable playerWho;
    playerWho.Nullify();
    const int count = all->Count();
    for (int index = 0; index < count; ++index) {
        gmVariable value = all->Get(index);
        if (value.m_type != GM_TABLE) continue;
        auto* table = (gmTableObject*)GM_MOBJECT(&machine, value.m_value.m_ref);
        gmVariable name = table->Get(&machine, "_hostProc");
        if (name.m_type != GM_STRING) continue;
        const char* text = ((gmStringObject*)GM_MOBJECT(&machine, name.m_value.m_ref))->GetString();
        if (!text || !std::strstr(text, "Platformer_Player")) continue;
        player = table;
        playerWho = table->Get(&machine, "Entity");
        if (playerWho.m_type != GM_TABLE) playerWho = value;
        break;
    }
    if (!player) return;
    float px = 0, py = 0, pr = 0.5f;
    if (!entityAnchor(machine, player, px, py, pr)) return;
    const gmVariable playerPB = player->Get(&machine, "mainpb");
    if (playerPB.m_type == GM_TABLE) bodyCircle(&machine, (gmTableObject*)GM_MOBJECT(&machine, playerPB.m_value.m_ref), px, py, pr);
    std::vector<std::pair<gmTableObject*, gmTableObject*>> now;
    for (int index = 0; index < count; ++index) {
        gmVariable value = all->Get(index);
        if (value.m_type != GM_TABLE) continue;
        auto* table = (gmTableObject*)GM_MOBJECT(&machine, value.m_value.m_ref);
        if (table == player) continue;
        if (fieldFloat(table, &machine, "_hostEnabled", 1) == 0) continue;
        gmVariable name = table->Get(&machine, "_hostProc");
        if (name.m_type != GM_STRING) continue;
        const char* text = ((gmStringObject*)GM_MOBJECT(&machine, name.m_value.m_ref))->GetString();
        if (!text || std::strstr(text, "Process")) continue;
        if (std::strstr(text, "Ground") || std::strstr(text, "Wall")) continue;
        const gmVariable notePB = table->Get(&machine, "pbnote");
        const gmVariable entityPhysics = table->Get(&machine, "PhysicsData");
        const gmVariable playerPhysics = player->Get(&machine, "PhysicsData");
        if (entityPhysics.m_type == GM_TABLE && playerPhysics.m_type == GM_TABLE && playerPB.m_type == GM_TABLE) {
            if (!fillShapeContacts(&machine,
                (gmTableObject*)GM_MOBJECT(&machine, playerPhysics.m_value.m_ref), table, nullptr,
                (gmTableObject*)GM_MOBJECT(&machine, playerPB.m_value.m_ref))) continue;
        } else {
            float x = 0, y = 0, r = 0.45f;
            if (!entityAnchor(machine, table, x, y, r)) continue;
            if (notePB.m_type == GM_TABLE)
                r = fieldFloat((gmTableObject*)GM_MOBJECT(&machine, notePB.m_value.m_ref), &machine, "radius", r);
            const float dx = px - x, dy = py - y;
            const float reach = pr + r;
            if (dx * dx + dy * dy > reach * reach) continue;
        }
        now.push_back({player, table});
        bool fresh = true;
        for (const auto& prev : g_touches) {
            if (prev.first == player && prev.second == table) {
                fresh = false;
                break;
            }
        }
        gmVariable other = table->Get(&machine, "Entity");
        if (other.m_type != GM_TABLE) other = value;
        if (!fresh) {
            if ((notePB.m_type == GM_TABLE && fieldFloat(table, &machine, "got", 0) == 0) ||
                (std::strstr(text, "WinThing") && fieldFloat(table, &machine, "notifiedWon", 0) == 0))
                callMethod(machine, value, "onEntityTouch", &playerWho, 1, nullptr);
            // Checkpoints and other entry handlers must not run again every frame.
            if (entityBehaviorMatchesType(table, &machine, "Platformer_EntityPacks_Stomper"))
                callMethod(machine, value, "onEntityCollide", &playerWho, 1, nullptr);
            if (entityBehaviorMatchesType(table, &machine, "Platformer_EntityPacks_CraigPlant") ||
                entityBehaviorMatchesType(table, &machine, "Platformer_EntityPacks_CraigElevator") ||
                entityBehaviorMatchesType(table, &machine, "Platformer_EntityPacks_HappyAfricaALittle") ||
                entityBehaviorMatchesType(table, &machine, "Platformer_EntityPacks_HappyAfricaWreckingBall") ||
                entityBehaviorMatchesType(table, &machine, "Platformer_EntityPacks_HappyAfricaPipe"))
                callMethod(machine, value, "onEntityTouch", &playerWho, 1, nullptr);
            continue;
        }
        callMethod(machine, value, "onEntityTouch", &playerWho, 1, nullptr);
        callMethod(machine, playerWho, "onEntityTouch", &other, 1, nullptr);
        callMethod(machine, value, "onEntityCollide", &playerWho, 1, nullptr);
        callMethod(machine, playerWho, "onEntityCollide", &other, 1, nullptr);
    }
    for (const auto& prev : g_touches) {
        bool still = false;
        for (const auto& cur : now) {
            if (cur.first == prev.first && cur.second == prev.second) {
                still = true;
                break;
            }
        }
        if (still || prev.second == nullptr) continue;
        gmVariable other(prev.second);
        gmVariable ent = prev.second->Get(&machine, "Entity");
        if (ent.m_type == GM_TABLE) other = ent;
        callMethod(machine, gmVariable(prev.second), "onEntitySeparate", &playerWho, 1, nullptr);
        callMethod(machine, playerWho, "onEntitySeparate", &other, 1, nullptr);
    }
    g_touches.swap(now);
}

float g_screenPX = 0.0f;
float g_screenPY = 0.0f;
bool g_screenReady = false;

void notePlayerScreen(gmMachine& machine, gmTableObject* all) {
    g_screenReady = false;
    const int count = all->Count();
    for (int index = 0; index < count; ++index) {
        gmVariable value = all->Get(index);
        if (value.m_type != GM_TABLE) continue;
        auto* table = (gmTableObject*)GM_MOBJECT(&machine, value.m_value.m_ref);
        gmVariable name = table->Get(&machine, "_hostProc");
        if (name.m_type != GM_STRING) continue;
        const char* text = ((gmStringObject*)GM_MOBJECT(&machine, name.m_value.m_ref))->GetString();
        if (!text || !std::strstr(text, "Platformer_Player")) continue;
        gmVariable pb = table->Get(&machine, "mainpb");
        if (pb.m_type != GM_TABLE) return;
        auto* body = (gmTableObject*)GM_MOBJECT(&machine, pb.m_value.m_ref);
        g_screenPX = fieldFloat(body, &machine, "x", 0.0f);
        g_screenPY = fieldFloat(body, &machine, "y", 0.0f);
        g_screenReady = true;
        return;
    }
}

bool bodySharesPlayerScreen(gmMachine& machine, gmTableObject* table) {
    if (!g_screenReady) return true;
    gmVariable pb = table->Get(&machine, "mainpb");
    if (pb.m_type != GM_TABLE) return true;
    auto* body = (gmTableObject*)GM_MOBJECT(&machine, pb.m_value.m_ref);
    const float screenW = 39.0365f;
    const float screenH = screenW * 9.0f / 16.0f;
    const float x = fieldFloat(body, &machine, "x", g_screenPX);
    const float y = fieldFloat(body, &machine, "y", g_screenPY);
    return std::floor(x / screenW) == std::floor(g_screenPX / screenW) && std::floor(y / screenH) == std::floor(g_screenPY / screenH);
}

void stepGameplayBehaviors(gmMachine& machine, const gmVariable& active, const char* method, const gmVariable* arg, int argc) {
    if (pauseProcessIndex(&machine) >= 0) return;
    if (!levelStarted(machine, active)) return;
    const gmVariable rooted = machine.GetGlobals()->Get(&machine, "__ss_all");
    if (rooted.m_type != GM_TABLE) return;
    auto* all = (gmTableObject*)GM_MOBJECT(&machine, rooted.m_value.m_ref);
    const int count = all->Count();
    float px = 0.0f, py = 0.0f;
    bool havePlayer = false;
    for (int index = 0; index < count; ++index) {
        gmVariable value = all->Get(index);
        if (value.m_type != GM_TABLE) continue;
        auto* table = (gmTableObject*)GM_MOBJECT(&machine, value.m_value.m_ref);
        gmVariable name = table->Get(&machine, "_hostProc");
        if (name.m_type != GM_STRING) continue;
        const char* text = ((gmStringObject*)GM_MOBJECT(&machine, name.m_value.m_ref))->GetString();
        if (!text || !std::strstr(text, "Platformer_Player")) continue;
        gmVariable pb = table->Get(&machine, "mainpb");
        if (pb.m_type != GM_TABLE) break;
        auto* body = (gmTableObject*)GM_MOBJECT(&machine, pb.m_value.m_ref);
        px = fieldFloat(body, &machine, "x", 0.0f);
        py = fieldFloat(body, &machine, "y", 0.0f);
        havePlayer = true;
        break;
    }
    const float screenW = 39.0365f;
    const float screenH = screenW * 9.0f / 16.0f;
    for (int index = 0; index < count; ++index) {
        gmVariable value = all->Get(index);
        if (value.m_type != GM_TABLE) continue;
        auto* table = (gmTableObject*)GM_MOBJECT(&machine, value.m_value.m_ref);
        if (table->Get(&machine, "_hostProc").m_type != GM_STRING) continue;
        if (!procShouldStep(machine, table)) continue;
        if (std::strcmp(method, "update") == 0) ensureEntityConfigured(machine, table);
        if (havePlayer && table->Get(&machine, "mainpb").m_type == GM_TABLE &&
            !entityOccupiesScreen(&machine, table, (int)std::floor(px / screenW), (int)std::floor(py / screenH))) continue;
        const char* text = nullptr;
        gmVariable name = table->Get(&machine, "_hostProc");
        if (name.m_type == GM_STRING) {
            text = ((gmStringObject*)GM_MOBJECT(&machine, name.m_value.m_ref))->GetString();
            if (text && procIsTutorialMessage(text)) ensureEntityInited(machine, table);
        }
        if (table->Get(&machine, method).m_type != GM_FUNCTION) continue;
        gmVariable physLink = table->Get(&machine, "PhysicsData");
        if (physLink.m_type == GM_TABLE) {
            auto* physics = (gmTableObject*)GM_MOBJECT(&machine, physLink.m_value.m_ref);
            physics->Set(&machine, "_hostOwner", gmVariable(table));
            gmVariable mainpb = table->Get(&machine, "mainpb");
            if (mainpb.m_type == GM_TABLE) physics->Set(&machine, "body", mainpb);
        }
        if (failed(callMethod(machine, value, method, arg, argc, nullptr))) dumpLog(machine);
    }
}

// SauceBase drawing lives in the retail engine, not its script.
void drawSauceEntity(gmMachine& machine, gmTableObject* entity) {
    const gmVariable list = entity->Get(&machine, "drawList");
    const gmVariable body = entity->Get(&machine, "mainpb");
    if (list.m_type != GM_TABLE || body.m_type != GM_TABLE) return;
    auto* physics = (gmTableObject*)GM_MOBJECT(&machine, body.m_value.m_ref);
    auto* drawList = (gmTableObject*)GM_MOBJECT(&machine, list.m_value.m_ref);
    gmVariable layers = entity->Get(&machine, "idleAnimData");
    const gmVariable pulse = entity->Get(&machine, "pulseAnimData");
    if (pulse.m_type == GM_TABLE) {
        auto* rows = (gmTableObject*)GM_MOBJECT(&machine, pulse.m_value.m_ref);
        for (int i = 0;; ++i) {
            const gmVariable row = rows->Get(i);
            if (row.m_type != GM_TABLE) break;
            const gmVariable animation = ((gmTableObject*)GM_MOBJECT(&machine, row.m_value.m_ref))->Get(&machine, "anim");
            if (animation.m_type != GM_TABLE) continue;
            const auto* anim = hostAnimFromTable((gmTableObject*)GM_MOBJECT(&machine, animation.m_value.m_ref), &machine);
            if (anim && anim->playing) { layers = pulse; break; }
        }
    }
    if (layers.m_type != GM_TABLE) return;
    callMethod(machine, list, "reset", nullptr, 0, nullptr);
    listOf(drawList).staticCapture = false;
    const float angle = fieldFloat(physics, &machine, "ang", 0);
    const float flip = fieldFloat(entity, &machine, "xFlip", 1);
    Aff world;
    world.a = std::cos(angle) * flip;
    world.b = -std::sin(angle);
    world.c = std::sin(angle) * flip;
    world.d = std::cos(angle);
    world.tx = fieldFloat(physics, &machine, "x", 0);
    world.ty = fieldFloat(physics, &machine, "y", 0);
    world.tz = fieldFloat(entity, &machine, "z", 0);
    const gmVariable origin = entity->Get(&machine, "bottomLeftRegistration_pos");
    auto* rows = (gmTableObject*)GM_MOBJECT(&machine, layers.m_value.m_ref);
    for (int i = 0;; ++i) {
        const gmVariable row = rows->Get(i);
        if (row.m_type != GM_TABLE) break;
        auto* layer = (gmTableObject*)GM_MOBJECT(&machine, row.m_value.m_ref);
        const gmVariable animation = layer->Get(&machine, "anim");
        if (animation.m_type != GM_TABLE) continue;
        auto* anim = hostAnimFromTable((gmTableObject*)GM_MOBJECT(&machine, animation.m_value.m_ref), &machine);
        if (!anim) continue;
        char fillName[256], outlineName[256];
        Colour fill{1,1,1,1}, outline{0.1f,0.1f,0.12f,1};
        schemeColour(layer->Get(&machine, "colour2").AsString(&machine, fillName, sizeof(fillName)), fill);
        schemeColour(layer->Get(&machine, "colour1").AsString(&machine, outlineName, sizeof(outlineName)), outline);
        schemePalette(anim->pal, fill.r, fill.g, fill.b, outline.r, outline.g, outline.b);
        if (anim->indexed) recolorHostAnim(*anim);
        Aff local;
        const float width = fieldFloat(layer, &machine, "animWidth", 0);
        const float height = fieldFloat(layer, &machine, "animHeight", 0);
        local.a = width * fieldFloat(layer, &machine, "scaleX", 1);
        local.d = height * fieldFloat(layer, &machine, "scaleY", 1);
        if (origin.m_type == GM_TABLE) {
            auto* pos = (gmTableObject*)GM_MOBJECT(&machine, origin.m_value.m_ref);
            local.tx = fieldFloat(pos, &machine, "x", 0);
            local.ty = fieldFloat(pos, &machine, "y", 0);
        } else {
            local.tx = fieldFloat(layer, &machine, "ofsX", 0) - width / 2;
            local.ty = fieldFloat(layer, &machine, "ofsY", 0) - height / 2;
        }
        local.tz = fieldFloat(layer, &machine, "zofs", 0);
        listOf(drawList).mats.back() = world.applied(local);
        if (failed(callMethod(machine, list, "drawAnimation", &animation, 1, nullptr))) dumpLog(machine);
    }
    listOf(drawList).mats.back() = Aff{};
}

void queueEntityDrawLists(gmMachine& machine, gmTableObject* entity) {
    for (const char* key : {"drawList", "drawListIdle", "drawListPulse"}) {
        const gmVariable value = entity->Get(&machine, key);
        if (value.m_type != GM_TABLE) continue;
        auto* table = (gmTableObject*)GM_MOBJECT(&machine, value.m_value.m_ref);
        const gmVariable id = table->Get(&machine, "_hostListIdx");
        if (id.m_type != GM_INT) continue;
        auto& list = dlist(id.m_value.m_int);
        list.retained = true;
        list.childOnly = std::strcmp(key, "drawList") != 0;
        if (!list.childOnly && (!list.tris.empty() || !list.calls.empty())) {
            list.dirty = true;
            float left, right, bottom, top;
            viewRect(left, right, bottom, top);
            for (auto& tri : list.tris) {
                tri.left = left;
                tri.right = right;
                tri.bottom = bottom;
                tri.top = top;
                tri.processLayer = g_processDrawLayer;
            }
            for (auto& call : list.calls) {
                call.left = left;
                call.right = right;
                call.bottom = bottom;
                call.top = top;
                call.processLayer = g_processDrawLayer;
            }
        }
    }
}

void finishGrowingCircleDraw(gmMachine& machine, gmTableObject* entity) {
    if (!entityBehaviorMatchesType(entity, &machine, "Platformer_EntityPacks_HappyAfricaGrowingCircle")) return;
    const gmVariable list = entity->Get(&machine, "drawList");
    if (list.m_type != GM_TABLE) return;
    auto texture = [&](const char* key) {
        const gmVariable value = entity->Get(&machine, key);
        auto* animation = value.m_type == GM_TABLE ?
            hostAnimFromTable((gmTableObject*)GM_MOBJECT(&machine, value.m_value.m_ref), &machine) : nullptr;
        return animation && animation->cur >= 0 && animation->cur < (int)animation->frames.size() ?
            animation->frames[animation->cur] : 0;
    };
    const int fire = texture("fireAnim"), bomb = texture("bombAnim");
    if (fire <= 0 || bomb <= 0) return;
    auto& triangles = listOf((gmTableObject*)GM_MOBJECT(&machine, list.m_value.m_ref)).tris;
    float front = -1.0e9f;
    for (const auto& triangle : triangles)
        if (triangle.tex != fire && triangle.tex != bomb) front = std::max(front, triangle.z);
    const float increment = std::fabs(fieldFloat(machine.GetGlobals(), &machine, "ZINCER", 0.001f));
    // The retail overlays follow the rings; their small authored offsets overlap the arrow-depth band.
    for (auto& triangle : triangles) {
        if (triangle.tex != fire && triangle.tex != bomb) continue;
        triangle.z = std::max(triangle.z, front + increment * (triangle.tex == bomb ? 2 : 1));
        for (auto& vertex : triangle.v) vertex.r = vertex.g = vertex.b = 1;
    }
}

void stepScriptedEntityDraw(gmMachine& machine, const gmVariable& active) {
    if (!levelStarted(machine, active)) return;
    const gmVariable rooted = machine.GetGlobals()->Get(&machine, "__ss_all");
    if (rooted.m_type != GM_TABLE) return;
    const bool savedAspect = g_aspectView;
    g_aspectView = false;
    auto* all = (gmTableObject*)GM_MOBJECT(&machine, rooted.m_value.m_ref);
    auto* main = (gmTableObject*)GM_MOBJECT(&machine, active.m_value.m_ref);
    const gmVariable levelName = main->Get(&machine, "levelName");
    const bool tutorial = levelName.m_type == GM_STRING &&
        std::strcmp(((gmStringObject*)GM_MOBJECT(&machine, levelName.m_value.m_ref))->GetString(), "campaignTutorial") == 0;
    const int count = all->Count();
    for (int index = 0; index < count; ++index) {
        gmVariable value = all->Get(index);
        if (value.m_type != GM_TABLE) continue;
        auto* table = (gmTableObject*)GM_MOBJECT(&machine, value.m_value.m_ref);
        if (!procShouldStep(machine, table)) continue;
        ensureEntityConfigured(machine, table);
        gmVariable name = table->Get(&machine, "_hostProc");
        if (name.m_type != GM_STRING) continue;
        const char* text = ((gmStringObject*)GM_MOBJECT(&machine, name.m_value.m_ref))->GetString();
        if (!text) continue;
        const bool tutorialMsg = procIsTutorialMessage(text);
        const bool tutorialGfx = std::strstr(text, "TutorialGraphics") != nullptr;
        const bool groundSheet = std::strstr(text, "Ground") ||
            (std::strstr(text, "Wall") && !std::strstr(text, "Wallpaper"));
        if (groundSheet) continue;
        if (tutorialGfx && tutorial && g_tutorialMessageCount > 0) continue;
        if (table->Get(&machine, "mainpb").m_type == GM_TABLE) {
            gmVariable mainVar = levelMain(&machine);
            int sx = 0, sy = 0;
            if (mainVar.m_type == GM_TABLE) {
                auto* main = (gmTableObject*)GM_MOBJECT(&machine, mainVar.m_value.m_ref);
                sx = screenField(main, &machine, "currentScreenX");
                sy = screenField(main, &machine, "currentScreenY");
            }
            if (!entityOccupiesScreen(&machine, table, sx, sy)) continue;
        }
        if (tutorialMsg) ensureEntityInited(machine, table);
        const char* method = "draw";
        if (table->Get(&machine, method).m_type != GM_FUNCTION) {
            if (table->Get(&machine, "drawStatic").m_type == GM_FUNCTION) method = "drawStatic";
            else {
                if (table->Get(&machine, "idleAnimData").m_type == GM_TABLE) drawSauceEntity(machine, table);
                continue;
            }
        }
        const gmVariable list = table->Get(&machine, "drawList");
        if (!std::strcmp(method, "drawStatic") && list.m_type == GM_TABLE)
            listOf((gmTableObject*)GM_MOBJECT(&machine, list.m_value.m_ref)).staticCapture = false;
        if (failed(callMethod(machine, value, method, nullptr, 0, nullptr))) dumpLog(machine);
        finishGrowingCircleDraw(machine, table);
        queueEntityDrawLists(machine, table);
    }
    g_aspectView = savedAspect;
}

void logLevelEntitySummary(gmMachine& machine, const gmVariable& active) {
    if (!levelStarted(machine, active)) return;
    auto* main = (gmTableObject*)GM_MOBJECT(&machine, active.m_value.m_ref);
    if (fieldFloat(main, &machine, "_hostSummaryLogged", 0) != 0) return;
    const gmVariable rooted = machine.GetGlobals()->Get(&machine, "__ss_all");
    if (rooted.m_type != GM_TABLE) return;
    auto* all = (gmTableObject*)GM_MOBJECT(&machine, rooted.m_value.m_ref);
    std::unordered_map<std::string, int> counts;
    int tutorialMsgs = 0;
    const int count = all->Count();
    for (int index = 0; index < count; ++index) {
        gmVariable value = all->Get(index);
        if (value.m_type != GM_TABLE) continue;
        auto* table = (gmTableObject*)GM_MOBJECT(&machine, value.m_value.m_ref);
        gmVariable name = table->Get(&machine, "_hostProc");
        if (name.m_type != GM_STRING) continue;
        const char* text = ((gmStringObject*)GM_MOBJECT(&machine, name.m_value.m_ref))->GetString();
        if (!text) continue;
        ++counts[text];
        if (procIsTutorialMessage(text)) ++tutorialMsgs;
    }
    if (tutorialMsgs == 0 && count < 8) return;
    main->Set(&machine, "_hostSummaryLogged", gmVariable(1));
    g_tutorialMessageCount = tutorialMsgs;
    char nameBuffer[256], pathBuffer[256];
    const char* level = main->Get(&machine, "levelName").AsString(&machine, nameBuffer, sizeof(nameBuffer));
    const char* path = main->Get(&machine, "levelDirName").AsString(&machine, pathBuffer, sizeof(pathBuffer));
    std::fprintf(stdout, "LEVEL ENTITIES: count=%d TutorialMessage=%d level=%s path=%s/%s.json.z\n", count, tutorialMsgs,
                 level, path, level);
    for (const auto& entry : counts) {
        if (procIsTutorialMessage(entry.first.c_str()) || std::strstr(entry.first.c_str(), "Tutorial"))
            std::fprintf(stdout, "  %s x%d\n", entry.first.c_str(), entry.second);
    }
}

bool tableNumber(gmTableObject* table, gmMachine* machine, const char* key, float& out) {
    gmVariable value = table->Get(machine, key);
    if (value.m_type == GM_FLOAT) {
        out = value.m_value.m_float;
        return true;
    }
    if (value.m_type == GM_INT) {
        out = (float)value.m_value.m_int;
        return true;
    }
    return false;
}

void emitWorldTri(float x0, float y0, float x1, float y1, float x2, float y2, const Colour& colour, float z) {
    if (!g_draw) return;
    const bool saved = g_aspectView;
    g_aspectView = false;
    float left = 0, right = 0, bottom = 0, top = 0;
    viewRect(left, right, bottom, top);
    g_aspectView = saved;
    DrawVert verts[3];
    const float xs[3] = {x0, x1, x2};
    const float ys[3] = {y0, y1, y2};
    for (int i = 0; i < 3; ++i) {
        verts[i].x = xs[i];
        verts[i].y = ys[i];
        verts[i].r = colour.r;
        verts[i].g = colour.g;
        verts[i].b = colour.b;
        verts[i].a = colour.a;
    }
    RecTri rec;
    rec.tex = 0;
    rec.v[0] = verts[0];
    rec.v[1] = verts[1];
    rec.v[2] = verts[2];
    rec.left = left;
    rec.right = right;
    rec.bottom = bottom;
    rec.top = top;
    rec.z = z;
    dlist(0).tris.push_back(rec);
    dlist(0).dirty = true;
}

std::vector<std::pair<float, float>> terrainContour(const std::vector<std::pair<float, float>>& polygon,
                                                  float radius, float inset = 0) {
    if (polygon.size() < 3) return polygon;
    float area = 0, cx = 0, cy = 0;
    for (size_t i = 0; i < polygon.size(); ++i) {
        const auto& p = polygon[i];
        const auto& q = polygon[(i + 1) % polygon.size()];
        area += (p.first - polygon[0].first) * (q.second - polygon[0].second) -
                (q.first - polygon[0].first) * (p.second - polygon[0].second);
        cx += p.first;
        cy += p.second;
    }
    const float winding = area >= 0 ? 1 : -1;
    cx /= polygon.size();
    cy /= polygon.size();
    std::vector<std::pair<float, float>> points = polygon;
    for (size_t i = 0; i < polygon.size(); ++i) {
        const auto& p = polygon[i];
        const auto& q = polygon[(i + 1) % polygon.size()];
        const float dx = q.first - p.first, dy = q.second - p.second;
        const float length = std::hypot(dx, dy);
        if (length > 0.0001f)
            inset = std::min(inset, std::max(0.0f, winding * (dx * (cy - p.second) - dy * (cx - p.first)) /
                                                        length * 0.5f));
    }
    for (size_t i = 0; i < polygon.size(); ++i) {
        const auto& prev = polygon[(i + polygon.size() - 1) % polygon.size()];
        const auto& p = polygon[i];
        const auto& next = polygon[(i + 1) % polygon.size()];
        const float ax = p.first - prev.first, ay = p.second - prev.second;
        const float bx = next.first - p.first, by = next.second - p.second;
        const float al = std::hypot(ax, ay), bl = std::hypot(bx, by);
        if (al < 0.0001f || bl < 0.0001f) continue;
        const float divisor = 1 + (ax * bx + ay * by) / (al * bl);
        if (divisor < 0.0001f) continue;
        points[i].first += inset * winding * (-ay / al - by / bl) / divisor;
        points[i].second += inset * winding * (ax / al + bx / bl) / divisor;
    }
    std::vector<std::pair<float, float>> contour;
    for (size_t i = 0; i < points.size(); ++i) {
        const auto& prev = points[(i + points.size() - 1) % points.size()];
        const auto& p = points[i];
        const auto& next = points[(i + 1) % points.size()];
        float ax = p.first - prev.first, ay = p.second - prev.second;
        float bx = next.first - p.first, by = next.second - p.second;
        const float al = std::hypot(ax, ay), bl = std::hypot(bx, by);
        if (al < 0.0001f || bl < 0.0001f) continue;
        ax /= al;
        ay /= al;
        bx /= bl;
        by /= bl;
        const float turn = std::atan2(ax * by - ay * bx, ax * bx + ay * by);
        const float tangentScale = std::tan(std::fabs(turn) * 0.5f);
        if (turn * winding <= 0.0001f || radius <= 0 || tangentScale < 0.0001f) {
            contour.push_back(p);
            continue;
        }
        const float r = std::min(radius, std::min(al, bl) * 0.45f / tangentScale);
        const float tangent = r * tangentScale;
        const float x = p.first - ax * tangent - ay * winding * r;
        const float y = p.second - ay * tangent + ax * winding * r;
        const float start = std::atan2(-ax * winding, ay * winding);
        const int steps = std::max(1, (int)std::ceil(std::fabs(turn) / (3.14159265f / 12)));
        for (int j = 0; j <= steps; ++j) {
            const float angle = start + turn * (float)j / steps;
            contour.emplace_back(x + std::cos(angle) * r, y + std::sin(angle) * r);
        }
    }
    return contour;
}

void drawTerrainContour(const std::vector<std::pair<float, float>>& contour, const Colour& colour, float z) {
    for (size_t i = 1; i + 1 < contour.size(); ++i)
        emitWorldTri(contour[0].first, contour[0].second, contour[i].first, contour[i].second, contour[i + 1].first,
                     contour[i + 1].second, colour, z);
}

void drawLevelGrounds(gmMachine& machine) {
    if (!g_draw) return;
    const gmVariable rooted = machine.GetGlobals()->Get(&machine, "__ss_all");
    if (rooted.m_type != GM_TABLE) return;
    auto* all = (gmTableObject*)GM_MOBJECT(&machine, rooted.m_value.m_ref);
    const int count = all->Count();
    float left, right, bottom, top;
    viewRect(left, right, bottom, top);
    for (int index = 0; index < count; ++index) {
        gmVariable value = all->Get(index);
        if (value.m_type != GM_TABLE) continue;
        auto* table = (gmTableObject*)GM_MOBJECT(&machine, value.m_value.m_ref);
        const gmVariable name = table->Get(&machine, "_hostProc");
        if (name.m_type == GM_STRING) {
            const char* type = ((gmStringObject*)GM_MOBJECT(&machine, name.m_value.m_ref))->GetString();
            if (std::strstr(type, "BrianMover") || !std::strcmp(type, "Platformer_EntityPacks_BlockCannon") ||
                !std::strcmp(type, "Platformer_EntityPacks_MarshmallowTree")) continue;
        }
        std::vector<std::pair<float, float>> corners;
        if (!groundPoly(machine, table, corners)) continue;
        if (std::all_of(corners.begin(), corners.end(), [&](const auto& p) { return p.first < left; }) ||
            std::all_of(corners.begin(), corners.end(), [&](const auto& p) { return p.first > right; }) ||
            std::all_of(corners.begin(), corners.end(), [&](const auto& p) { return p.second < bottom; }) ||
            std::all_of(corners.begin(), corners.end(), [&](const auto& p) { return p.second > top; })) continue;
        gmVariable cdVar = table->Get(&machine, "configureData");
        if (cdVar.m_type != GM_TABLE) continue;
        auto* cd = (gmTableObject*)GM_MOBJECT(&machine, cdVar.m_value.m_ref);
        float style = 0;
        tableNumber(cd, &machine, "style", style);
        const float groundZ = fieldFloat(machine.GetGlobals(), &machine, "GROUND_Z", 1);
        const float conversion = fieldFloat(machine.GetGlobals(), &machine, "BACK_CONVERSION", 0.001f);
        const float offset = (int)style == 1 ? 40 : (int)style == 2 ? 30 : (int)style == 3 ? 8 : 60;
        const float z = groundZ + offset * conversion;
        const char* colourName = "ground_fill";
        if ((int)style == 1) colourName = "ground_noClimb_fill";
        else if ((int)style == 2 || (int)style == 3) colourName = "danger_fill";
        Colour colour{0.20f, 0.16f, 0.07f, 1.0f};
        if ((int)style == 0) colour = {0.93f, 0.94f, 0.90f, 1.0f};
        else if ((int)style == 2 || (int)style == 3) colour = {0.86f, 0.16f, 0.14f, 1.0f};
        schemeColour(colourName, colour);
        const float pixel = 39.0365f / 1280;
        const float radius = 8 * pixel;
        const float thickness = 2 * pixel;
        Colour outline = colour;
        if (((int)style == 2 || (int)style == 3) && schemeColour("danger_out", outline)) {
            drawTerrainContour(terrainContour(corners, radius), outline, z);
            drawTerrainContour(terrainContour(corners, radius - thickness, thickness), colour, z);
        } else {
            drawTerrainContour(terrainContour(corners, radius), colour, z);
        }
    }
}

int runHostSelfTests(const char* only) {
    if (only && std::strcmp(only, "geometry") && std::strcmp(only, "motion") &&
        std::strcmp(only, "contacts") && std::strcmp(only, "input") && std::strcmp(only, "processes") &&
        std::strcmp(only, "visuals") && std::strcmp(only, "music") && std::strcmp(only, "saves")) {
        std::fprintf(stderr, "unknown selftest: %s (geometry, motion, contacts, input, processes, visuals, music, saves)\n", only);
        return 1;
    }
    gmMachine machine;
    machine.SetDebugMode(true);
    machine.RegisterLibraryFunction("PHYSICSSHAPECOLLECTIONDEF", gm_shapeDef);
    machine.RegisterLibraryFunction("MATRIX4", gm_createMatrix);
    machine.RegisterLibraryFunction("GAME_CalculateTriangleFillVerts", gm_fillTriVerts);
    machine.RegisterLibraryFunction("raycastOne", gm_raycastOne, "Physics");
    machine.RegisterLibraryFunction("raycast", gm_raycast, "Physics");
    machine.RegisterLibraryFunction("isShapeSensor", gm_isShapeSensor, "Physics");
    machine.RegisterLibraryFunction("getBodyFromShapeID", gm_bodyFromShape, "Physics");
    machine.RegisterLibraryFunction("getShapeByID", gm_shapeById, "Physics");
    machine.RegisterLibraryFunction("getEntity", gm_entityByID, "EntityManager");
    machine.RegisterLibraryFunction("getEntityFromUID", gm_entityByUID, "EntityManager");
    machine.RegisterLibraryFunction("isEntityIDValid", gm_entityIDValid, "EntityManager");
    machine.RegisterLibraryFunction("isKeyPressed", gm_keyPressed, "Input");
    machine.RegisterTypeOperator(GM_TABLE, O_GETDOT, nullptr, opTableGetDot);
    machine.RegisterTypeOperator(GM_TABLE, O_SETDOT, nullptr, opTableSetDot);
    machine.RegisterTypeOperator(GM_TABLE, O_GETIND, nullptr, opTableGetInd);
    machine.RegisterTypeOperator(GM_TABLE, O_SETIND, nullptr, opTableSetInd);
    registerInputKeys(machine);
    int failures = 0;
    auto check = [&](bool ok, const char* message) {
        if (!ok) {
            std::fprintf(stderr, "FAIL: %s\n", message);
            ++failures;
        }
    };
    auto near = [](float a, float b) { return std::fabs(a - b) < 0.0001f; };
    auto table = [&](const char* name) {
        const gmVariable value = machine.GetGlobals()->Get(&machine, name);
        return value.m_type == GM_TABLE ? (gmTableObject*)GM_MOBJECT(&machine, value.m_value.m_ref) : nullptr;
    };
    auto root = [&](const char* name) {
        auto* value = machine.AllocTableObject();
        machine.GetGlobals()->Set(&machine, name, gmVariable(value));
        return value;
    };
    auto script = [&](const char* code) {
        const int errors = machine.ExecuteString(code, nullptr, true, "host-selftest.gm");
        const bool logged = dumpLog(machine);
        return errors == 0 && !logged;
    };
    auto selected = [&](const char* name) { return !only || !std::strcmp(only, name); };
    if (selected("saves")) {
        machine.RegisterLibraryFunction("Watermelon_PackScore", gm_packScore);
        if (!script(R"(
            global packedScoreExact = Watermelon_PackScore(2, 45001) == "140724603498441";
            global packedScoreEmpty = Watermelon_PackScore(0, 0) == "140733193388032";
            global packedScoreLimit = Watermelon_PackScore(32766, 2147483647) == "6442450943" &&
                Watermelon_PackScore(40000, 2147483647) == "6442450943";
        )")) return 1;
        check(fieldFloat(machine.GetGlobals(), &machine, "packedScoreExact", 0) != 0 &&
              fieldFloat(machine.GetGlobals(), &machine, "packedScoreEmpty", 0) != 0,
              "PS3 leaderboard scores preserve note priority and millisecond precision as decimal 64-bit strings");
        check(fieldFloat(machine.GetGlobals(), &machine, "packedScoreLimit", 0) != 0,
              "PS3 score packing caps notes at 32766 without rounding large integer times");
        machine.RegisterLibraryFunction("saveTableToJsonSaveRequest", gm_queueJsonSave, "GameMonkeyScript");
        machine.RegisterLibraryFunction("loadTableFromJsonSaveRequest", gm_loadJsonSave, "GameMonkeyScript");
        machine.RegisterLibraryFunction("SAVEDATA_doRequest", gm_doRequest);
        machine.RegisterLibraryFunction("SAVEDATA_processRequest", gm_processSaveRequest);
        machine.RegisterLibraryFunction("SAVEDATA_clearRequest", gm_clearSaveRequest);
        machine.RegisterLibraryFunction("SPLASHSCREEN_FinalizeSplashScreenAndGetResults", gm_splashResults);
        machine.RegisterLibraryFunction("GAME_RegisterFunctionCallbacks", gm_registerFunctionCallbacks);
        char path[] = "/tmp/soundshapes-saves-XXXXXX";
        const char* directory = mkdtemp(path);
        check(directory != nullptr, "save regressions get an isolated directory");
        if (!directory) return 1;
        const auto previousDirectory = g_saveDirectory;
        const bool previousMemorySaves = g_memorySaves;
        g_saveDirectory = directory;
        g_memorySaves = false;
        if (!script(R"(
            global persistFixture = { version=2.7, tutorialCompleted=0, text="line\n\t\r\"\\end",
                                      notes={17,23}, nested={enabled=1} };
            GameMonkeyScript.saveTableToJsonSaveRequest("save.json", persistFixture);
            GameMonkeyScript.saveTableToJsonSaveRequest("myLevels/toc.json", {levels={},nextUniqueID=0});
            persistFixture.notes[0] = 99;
            persistFixture.nested.enabled = 0;
        )")) return 1;
        check(!readSave("save.json"), "save requests snapshot data without writing before submission");
        if (!script(R"(
            SAVEDATA_doRequest();
            global persistSplash = SPLASHSCREEN_FinalizeSplashScreenAndGetResults();
            global persistLoaded = GameMonkeyScript.loadTableFromJsonSaveRequest(persistSplash.saveFileTicket);
        )")) return 1;
        check(g_saveResult == 0 && fieldFloat(table("persistSplash"), &machine, "savedataResult", -1) == 3,
              "disk-backed save and TOC reload through the retail splash tickets");
        auto* loaded = table("persistLoaded");
        const gmVariable notes = loaded ? loaded->Get(&machine, "notes") : gmVariable(GM_NULL, 0);
        check(notes.m_type == GM_TABLE && ((gmTableObject*)GM_MOBJECT(&machine, notes.m_value.m_ref))->Get(0).m_value.m_int == 17,
              "save serialization preserves indexed tables and snapshots before later script mutations");
        const gmVariable text = loaded ? loaded->Get(&machine, "text") : gmVariable(GM_NULL, 0);
        check(text.m_type == GM_STRING && std::strcmp(((gmStringObject*)GM_MOBJECT(&machine, text.m_value.m_ref))->GetString(),
                                                     "line\n\t\r\"\\end") == 0,
              "persisted strings round-trip JSON escapes");
        const auto saved = readSave("save.json");
        g_saveDirectory /= "save.json";
        if (!script(R"(
            SAVEDATA_clearRequest();
            GameMonkeyScript.saveTableToJsonSaveRequest("save.json", {version=1});
            SAVEDATA_doRequest();
        )")) return 1;
        check(g_saveResult == 4, "failed disk writes report the retail filesystem error");
        g_saveDirectory = directory;
        check(readSave("save.json") == saved, "failed saves preserve the previous profile");
        if (!script(R"(
            SAVEDATA_clearRequest();
            global persistCycle = {};
            persistCycle.self = persistCycle;
            GameMonkeyScript.saveTableToJsonSaveRequest("save.json", persistCycle);
            SAVEDATA_doRequest();
        )")) return 1;
        check(g_saveResult == 4 && readSave("save.json") == saved,
              "unsupported cyclic save data fails without replacing a valid profile");
        if (!script(R"(
            SAVEDATA_clearRequest();
            global callbackTotal = 0;
            global GAME_Update = function(ms) { global callbackTotal; callbackTotal += ms; };
        )")) return 1;
        const gmVariable elapsed(17.0f);
        runGameCallback(machine, "GAME_Update", &elapsed, 1);
        check(fieldFloat(machine.GetGlobals(), &machine, "callbackTotal", -1) == 0,
              "global frame callbacks stay inactive until retail registration");
        if (!script("GAME_RegisterFunctionCallbacks();")) return 1;
        runGameCallback(machine, "GAME_Update", &elapsed, 1);
        check(fieldFloat(machine.GetGlobals(), &machine, "callbackTotal", -1) == 17,
              "registered global updates receive the frame interval");
        machine.GetGlobals()->Set(&machine, "__ss_gameCallbacks", gmVariable(0));
        Vfs fixtureVfs;
        fixtureVfs.mountDirectory(directory);
        const std::string levelJson = "{\"bpm\":120,\"entities\":[{\"uid\":17}],\"padding\":\"" +
            std::string(200000, ' ') + "\"}";
        const std::string levelXml = "<element key=\"bpm\" value=\"120\"/>";
        auto compressed = [&](const std::string& text) {
            std::vector<uint8_t> bytes(compressBound(text.size()));
            uLongf size = bytes.size();
            const int result = compress2(bytes.data(), &size, (const Bytef*)text.data(), text.size(), Z_BEST_COMPRESSION);
            check(result == Z_OK, "compressed level fixtures encode successfully");
            bytes.resize(result == Z_OK ? size : 0);
            return bytes;
        };
        auto writeFixture = [&](const char* name, const auto& bytes) {
            std::ofstream out(std::filesystem::path(directory) / name, std::ios::binary);
            out.write((const char*)bytes.data(), bytes.size());
            check(out.good(), "level data fixtures write to their isolated directory");
        };
        const auto compressedJson = compressed(levelJson);
        writeFixture("level.json", levelJson);
        writeFixture("level.json.z", compressedJson);
        writeFixture("decoded.json.z", levelJson);
        writeFixture("level.xml.z", compressed(levelXml));
        writeFixture("corrupt.json.z", std::vector<uint8_t>{0x78, 0x9c, 1, 2});
        writeFixture("invalid.json", std::string("not json"));
        check(fixtureVfs.readText("level.json.z") == levelJson &&
              fixtureVfs.readText("level.xml.z") == levelXml,
              "text assets decode their inner zlib stream, including large expansion and XML data");
        check(fixtureVfs.readText("level.json") == levelJson &&
              fixtureVfs.readText("decoded.json.z") == levelJson &&
              fixtureVfs.read("level.json.z") == compressedJson,
              "plain and already-decoded text stay unchanged while binary reads retain compressed bytes");
        check(!fixtureVfs.readText("corrupt.json.z") && !fixtureVfs.readText("missing.json.z"),
              "corrupt zlib and missing text fail rather than exposing compressed bytes as level data");
        auto* previousVfs = g_vfs;
        g_vfs = &fixtureVfs;
        machine.RegisterLibraryFunction("loadTableFromCompressedJsonFile", gm_loadJson, "GameMonkeyScript");
        machine.RegisterLibraryFunction("loadTableFromJsonFile", gm_loadJson, "GameMonkeyScript");
        machine.RegisterLibraryFunction("loadTableFromCompressedXMLFile", gm_loadXml, "GameMonkeyScript");
        if (!script(R"(
            local level=GameMonkeyScript.loadTableFromCompressedJsonFile("level.json.z");
            assert(level.bpm==120 && level.entities[0].uid==17);
            local xml=GameMonkeyScript.loadTableFromCompressedXMLFile("level.xml.z");
            assert(xml.bpm==120);
        )")) return 1;
        const int loadErrors = machine.ExecuteString(R"(
            global missingJson=GameMonkeyScript.loadTableFromCompressedJsonFile("missing.json.z");
            global missingXml=GameMonkeyScript.loadTableFromCompressedXMLFile("missing.xml.z");
            global invalidJson=GameMonkeyScript.loadTableFromJsonFile("invalid.json");
            assert(!?missingJson && !?missingXml && !?invalidJson);
        )", nullptr, true, "host-selftest.gm");
        machine.GetLog().Reset();
        check(loadErrors == 0 &&
              machine.GetGlobals()->Get(&machine, "missingJson").m_type == GM_NULL &&
              machine.GetGlobals()->Get(&machine, "missingXml").m_type == GM_NULL &&
              machine.GetGlobals()->Get(&machine, "invalidJson").m_type == GM_NULL,
              "failed JSON/XML loads return null so retail loading can fall back or show its error popup");
        g_vfs = previousVfs;
        for (const char* name : {"level.json", "level.json.z", "decoded.json.z", "level.xml.z",
                                 "corrupt.json.z", "invalid.json"})
            std::filesystem::remove(std::filesystem::path(directory) / name);
        std::filesystem::remove(g_saveDirectory / "save.json");
        std::filesystem::remove(g_saveDirectory / "myLevels_toc.json");
        std::filesystem::remove(g_saveDirectory);
        g_saveDirectory = previousDirectory;
        g_memorySaves = previousMemorySaves;
    }
    if (selected("music")) {
        machine.RegisterLibraryFunction("INSTRUMENT", gm_instrument);
        machine.RegisterLibraryFunction("loadSound", gm_audioLoad, "Audio");
        machine.RegisterLibraryFunction("playSound", gm_audioPlay, "Audio");
        machine.RegisterLibraryFunction("setVoiceLoopCount", gm_audioSetLoopCount, "Audio");
        machine.RegisterLibraryFunction("setVoicePosition", gm_audioSetPosition, "Audio");
        machine.RegisterLibraryFunction("getAllVoices", gm_audioAllVoices, "Audio");
        machine.RegisterLibraryFunction("isVoicePaused", gm_audioVoicePaused, "Audio");
        machine.RegisterLibraryFunction("setVoicePause", gm_audioSetPaused, "Audio");
        machine.RegisterLibraryFunction("SEQUENCER_PauseAllSequencers", gm_seqPauseAll);
        machine.RegisterLibraryFunction("SEQUENCER_UnpauseAllSequencers", gm_seqUnpauseAll);
        machine.RegisterLibraryFunction("SEQUENCE_FromTable", gm_sequenceFromTable);
        machine.RegisterLibraryFunction("SEQUENCE_ToTable", gm_sequenceToTable);
        Sample sample;
        sample.rate = 48000;
        sample.mono.assign(1024, 0.5f);
        g_samples["fixture/fx/C4V1.wav"] = sample;
        g_sampleDirs["fixture/fx"] = {{60, 1, "fixture/fx/C4V1.wav"}};
        if (!script(R"(
            global fixtureInstrument = INSTRUMENT("fixture/fx");
            global fixtureEntity = { getAudibilityPerc=function() { return 0.5; } };
            global fixtureSequence = { size=256, marker=7 };
            SEQUENCE_FromTable({ 699049, 174761, size=2 }, fixtureSequence);
            global fixturePacked = SEQUENCE_ToTable(fixtureSequence, {});
        )")) return 1;
        gmVariable info;
        info.Nullify();
        const gmVariable note(60.0f);
        const gmVariable instrument = machine.GetGlobals()->Get(&machine, "fixtureInstrument");
        check(!failed(callMethod(machine, instrument, "getSampleInfo", &note, 1, &info)) && info.m_type == GM_TABLE,
              "host calls receive native instrument sample metadata");
        check(fieldFloat(table("fixtureSequence"), &machine, "size", 0) == 32 &&
              table("fixtureSequence")->Get(0).m_value.m_int == 1 &&
              table("fixtureSequence")->Get(1).m_value.m_int == 2 &&
              table("fixtureSequence")->Get(10).m_value.m_int == 0 &&
              table("fixturePacked")->Get(0).m_value.m_int == 699049 &&
              table("fixturePacked")->Get(1).m_value.m_int == 174761,
              "saved two-bit sequences decode on/sustain/off steps and round-trip without metadata");
        g_audio.stopAll();
        const float savedMaster = g_audio.master();
        g_audio.setMaster(0.25f);
        std::vector<float> mixed(64 * 2);
        if (!script("Audio.loadSound(\"fixture/fx/C4V1.wav\");")) return 1;
        g_audio.mix(mixed.data(), 64);
        check(std::all_of(mixed.begin(), mixed.end(), [&](float v) { return near(v, 0); }),
              "loading FX samples does not start audible playback");
        const int muted = playSampleFile("fixture/fx/C4V1.wav", 60, 0, 0);
        g_audio.mix(mixed.data(), 64);
        check(muted && g_audio.alive(muted) &&
              std::all_of(mixed.begin(), mixed.end(), [&](float v) { return near(v, 0); }),
              "muted checkpoint voices remain valid but silent until unmuted");
        g_audio.setVolume(muted, 0.5f);
        g_audio.mix(mixed.data(), 64);
        check(near(mixed[0], 0.0625f), "unmuting applies the configured master gain from the first sample");
        g_audio.stopAll();
        Sample wrapSample;
        wrapSample.rate = 48000;
        wrapSample.mono = {0.1f, 0.2f, 0.3f, 0.4f};
        const int wrapVoice = g_audio.play(wrapSample, 60, 1, 0);
        machine.GetGlobals()->Set(&machine, "fixtureWrapVoice", gmVariable(wrapVoice));
        if (!script("Audio.setVoiceLoopCount(fixtureWrapVoice,1);")) return 1;
        g_audio.setPosition(wrapVoice, 3.0 * 1000 / 48000);
        g_audio.mix(mixed.data(), 3);
        check(near(mixed[0], 0.4f * 0.25f) && near(mixed[2], 0.1f * 0.25f) &&
              near(mixed[4], 0.2f * 0.25f) && g_audio.alive(wrapVoice),
              "one repeat wraps a prepared effect from its pre-roll tail into the audible beginning");
        g_audio.mix(mixed.data(), 4);
        check(near(mixed[0], 0.3f * 0.25f) && near(mixed[2], 0.4f * 0.25f) &&
              near(mixed[4], 0) && !g_audio.alive(wrapVoice),
              "a finite repeat finishes after one replay instead of ending at pre-roll or looping forever");
        if (!script(R"(
            global fixtureGateVoice=Audio.playSound("fixture/fx/C4V1.wav",72,1.5,0,1);
            Audio.setVoiceLoopCount(fixtureGateVoice,-1);
            Audio.setVoicePause(fixtureGateVoice,true);
        )")) return 1;
        const int gateVoice = (int)fieldFloat(machine.GetGlobals(), &machine, "fixtureGateVoice", 0);
        g_audio.mix(mixed.data(), 64);
        check(g_audio.alive(gateVoice) &&
              std::all_of(mixed.begin(), mixed.end(), [&](float v) { return near(v, 0); }),
              "paused song voices retain their playback gate without consuming its duration");
        if (!script("Audio.setVoicePause(fixtureGateVoice,false);")) return 1;
        g_audio.mix(mixed.data(), 64);
        check(g_audio.alive(gateVoice) && near(mixed.back(), 0.125f),
              "pitched looping samples remain audible until their output-time gate expires");
        g_audio.mix(mixed.data(), 16);
        check(!g_audio.alive(gateVoice) && near(mixed[14], 0.125f) &&
              std::all_of(mixed.begin() + 16, mixed.begin() + 32, [&](float v) { return near(v, 0); }),
              "script gate durations stop looping voices at the exact output frame instead of duplicating later notes");
        Sample seekSample;
        seekSample.rate = 1000;
        for (int i = 0; i < 4000; ++i) seekSample.mono.push_back(i / 4000.0f);
        const int seekVoice = g_audio.play(seekSample, 72, 1, 0);
        machine.GetGlobals()->Set(&machine, "fixtureSeekVoice", gmVariable(seekVoice));
        if (!script("Audio.setVoicePosition(fixtureSeekVoice, 1250.5);")) return 1;
        g_audio.mix(mixed.data(), 64);
        check(near(mixed[0], 1250.5f / 4000 * 0.25f) &&
              near(mixed[2], (1250.5f + 1000.0f / 48000 * 2) / 4000 * 0.25f),
              "voice seeks use source milliseconds with fractional interpolation independently of pitch");
        g_audio.setPosition(seekVoice, -100);
        g_audio.mix(mixed.data(), 64);
        check(near(mixed[0], 0), "negative voice positions clamp to the start");
        g_audio.setPosition(seekVoice, 100000);
        g_audio.mix(mixed.data(), 64);
        check(!g_audio.alive(seekVoice) &&
              std::all_of(mixed.begin(), mixed.end(), [&](float v) { return near(v, 0); }),
              "seeking beyond a one-shot sample ends playback without wrapping or reading outside PCM");
        g_audio.stopAll();
        const int pausedVoice = g_audio.play(seekSample, 60, 1, 0);
        const int previouslyPaused = g_audio.play(sample, 60, 1, 0);
        g_audio.setPosition(pausedVoice, 1250.5);
        g_audio.setPaused(previouslyPaused, true);
        machine.GetGlobals()->Set(&machine, "fixturePauseVoice", gmVariable(pausedVoice));
        if (!script(R"(
            global fixturePausedVoices={};
            local it=Audio.getAllVoices();
            local count=0;
            while (it.isValid()) {
                local voice=it.get();
                if (!Audio.isVoicePaused(voice)) {
                    fixturePausedVoices[tableCount(fixturePausedVoices)]=voice;
                    Audio.setVoicePause(voice,true);
                }
                count+=1;
                it.goToNext();
            }
            assert(count==2 && tableCount(fixturePausedVoices)==1);
            assert(fixturePausedVoices[0]==fixturePauseVoice);
        )")) return 1;
        g_audio.mix(mixed.data(), 64);
        check(g_audio.alive(pausedVoice) && std::all_of(mixed.begin(), mixed.end(), [&](float v) { return near(v, 0); }),
              "pausing all playing voices produces silence without ending them");
        if (!script("Audio.setVoicePause(fixturePausedVoices[0],false);")) return 1;
        g_audio.mix(mixed.data(), 64);
        check(near(mixed[0], 1250.5f / 4000 * 0.25f) && g_audio.isPaused(previouslyPaused),
              "resume continues from the exact source position and leaves already-paused voices paused");
        g_audio.stopAll();
        const bool savedRunning = g_seqRunning;
        const int savedStep = g_seqStep;
        const double savedAcc = g_seqAcc;
        g_seqRunning = true;
        g_seqStep = 3;
        g_seqAcc = g_seqMs * 0.25;
        if (!script("SEQUENCER_PauseAllSequencers();")) return 1;
        stepSequencer(machine, (float)g_seqMs * 5);
        check(g_seqStep == 3 && g_seqAcc == g_seqMs * 0.25 && g_seqRunning,
              "sequencer pause preserves its running state, current beat and fractional progress");
        if (!script("SEQUENCER_UnpauseAllSequencers();")) return 1;
        stepSequencer(machine, (float)g_seqMs * 0.75f);
        check(g_seqStep == 4 && std::fabs(g_seqAcc) < 0.001,
              "sequencer resume advances from the retained beat without catching up paused time");
        g_seqRunning = false;
        if (!script("SEQUENCER_PauseAllSequencers(); SEQUENCER_UnpauseAllSequencers();")) return 1;
        check(!g_seqRunning, "unpausing does not start a stopped sequencer");
        g_seqRunning = savedRunning;
        g_seqStep = savedStep;
        g_seqAcc = savedAcc;
        bindMethod(&machine, table("fixtureEntity"), "playInstrumentWithMixer", gm_playInstrumentWithMixer);
        if (!script("global fixtureVoice = fixtureEntity.playInstrumentWithMixer(0, fixtureInstrument, 60, 1);")) return 1;
        g_audio.mix(mixed.data(), 64);
        check(fieldFloat(machine.GetGlobals(), &machine, "fixtureVoice", 0) > 0 && near(mixed[0], 0.0625f),
              "instrument playback produces real PCM at the entity's audibility and master gain");
        g_audio.stopAll();
        const gmVariable savedProcesses = machine.GetGlobals()->Get(&machine, "__ss_procs");
        const gmVariable savedActive = machine.GetGlobals()->Get(&machine, "__ss_active");
        if (!script(R"(
            global __ss_procs = { Platformer_Main = { currentScreenX=0, currentScreenY=0 } };
            global __ss_active = __ss_procs.Platformer_Main;
            global audibleNote = { pbnote={x=1.0,y=1.0}, got=1 };
            global audibleShell = { _hostBehavior=audibleNote };
        )")) return 1;
        bindMethod(&machine, table("audibleShell"), "setNumOffScreensAudible", gm_setNumOffScreensAudible);
        bindMethod(&machine, table("audibleShell"), "getNumOffScreensAudible", gm_numOffScreensAudible);
        bindMethod(&machine, table("audibleShell"), "getAudibilityPerc", gm_audibility);
        bindMethod(&machine, table("audibleShell"), "is_getAudibilityPerc_neverOnScreen", gm_audibilityNeverOnScreen);
        bindMethod(&machine, table("audibleShell"), "set_getAudibilityPerc_neverOnScreen", gm_audibilityNeverOnScreen);
        bindMethod(&machine, table("audibleShell"), "playInstrumentWithMixer", gm_playInstrumentWithMixer);
        if (!script("audibleShell.setNumOffScreensAudible(2);")) return 1;
        auto* currentScreen = (gmTableObject*)GM_MOBJECT(&machine, table("__ss_procs")->Get(&machine, "Platformer_Main").m_value.m_ref);
        currentScreen->Set(&machine, "currentScreenX", gmVariable(1));
        if (!script(R"(
            audibleShell.set_getAudibilityPerc_neverOnScreen(1);
            global unvisitedNoteSilent=audibleShell.getAudibilityPerc()==0;
        )")) return 1;
        check(fieldFloat(machine.GetGlobals(), &machine, "unvisitedNoteSilent", 0) != 0,
              "unvisited notes remain inaudible from a neighboring screen");
        currentScreen->Set(&machine, "currentScreenX", gmVariable(0));
        if (!script(R"(
            global visitedNoteAudible=audibleShell.getAudibilityPerc()==1 &&
                ?audibleShell.is_getAudibilityPerc_neverOnScreen() &&
                !audibleShell.is_getAudibilityPerc_neverOnScreen();
        )")) return 1;
        check(fieldFloat(machine.GetGlobals(), &machine, "visitedNoteAudible", 0) != 0,
              "visiting a note records an explicit false flag that checkpoint snapshots can restore");
        for (int distance = 0; distance <= 3; ++distance) {
            currentScreen->Set(&machine, "currentScreenX", gmVariable(distance));
            if (!script("global audibleVoice = audibleShell.playInstrumentWithMixer(0, fixtureInstrument, 60, 1);")) return 1;
            g_audio.mix(mixed.data(), 64);
            const float expected = distance <= 2 ? 0.125f * (1.0f - distance / 3.0f) : 0;
            check(near(mixed[0], expected), "nearby-screen note playback fades its actual PCM gain and stops beyond the retail range");
            g_audio.stopAll();
        }
        if (!script(R"(
            global fixtureScale = {
                _hostProc="Platformer_ScaleOfTheWorld", currentScaleIndex=0, transposeValue=0,
                scaleList={
                    { noteList={60,62,64,65,67,69,71,72,74,76,77,79,81,83,84} },
                    { noteList={48,51,55} }
                }
            };
            fixtureEntity.pos={x=10.0,y=0.0};
            fixtureEntity.getNote=function() {
                return fixtureScale.getNoteWithPositionAndOffset(this.pos,0);
            };
        )")) return 1;
        installProcessMethods(machine, gmVariable(table("fixtureScale")));
        const float cell = 39.0365f / 16.0f;
        auto* position = (gmTableObject*)GM_MOBJECT(&machine, table("fixtureEntity")->Get(&machine, "pos").m_value.m_ref);
        auto pitchAt = [&](float row, int offset = 0) {
            position->Set(&machine, "y", gmVariable(row * cell));
            const gmVariable args[] = {gmVariable(position), gmVariable(offset)};
            gmVariable result;
            result.Nullify();
            if (failed(callMethod(machine, gmVariable(table("fixtureScale")), "getNoteWithPositionAndOffset", args, 2, &result)))
                return -1.0f;
            return result.m_type == GM_FLOAT ? result.m_value.m_float :
                result.m_type == GM_INT ? (float)result.m_value.m_int : -1.0f;
        };
        check(near(pitchAt(0.5f), 60) && near(pitchAt(1.5f), 60) &&
              near(pitchAt(-0.5f), 72) && near(pitchAt(17.5f), 72) &&
              near(fieldFloat(position, &machine, "y", 0), 17.5f * cell),
              "pitch shares the bottom rows, repeats across positive and negative screens, and leaves positions unchanged");
        if (!script("fixtureScale.setScaleIndex(1); fixtureScale.setTranspose(7);")) return 1;
        check(near(pitchAt(3.5f), 62) && near(pitchAt(3.5f, 5), 58) && near(pitchAt(3.5f, -8), 55),
              "position pitch follows the selected scale, transposition, scale-degree offsets, wrap, and bottom clamp");
        if (!script("fixtureScale.setScaleIndex(0); fixtureScale.setTranspose(0);")) return 1;
        for (size_t i = 0; i < sample.mono.size(); ++i) sample.mono[i] = (float)i / 2048.0f;
        g_samples["fixture/fx/C4V1.wav"] = sample;
        const float rows[] = {1.5f, 3.5f, 5.5f, 8.5f};
        const float pitches[] = {60, 64, 67, 72};
        for (int i = 0; i < 4; ++i) {
            position->Set(&machine, "y", gmVariable(rows[i] * cell));
            if (!script("fixtureVoice=fixtureEntity.playInstrumentWithMixer(0,fixtureInstrument,fixtureEntity.getNote(),1);")) return 1;
            g_audio.mix(mixed.data(), 64);
            const float expected = 17.0f * std::pow(2.0f, (pitches[i] - 60.0f) / 12.0f) / 2048.0f * 0.125f;
            check(std::fabs(mixed[17 * 2] - expected) < 0.000001f &&
                  fieldFloat(machine.GetGlobals(), &machine, "fixtureVoice", 0) > 0,
                  "note height drives the instrument's actual PCM resampling through C, E, G, and the next C");
            g_audio.stopAll();
        }
        machine.GetGlobals()->Set(&machine, "__ss_procs", savedProcesses);
        machine.GetGlobals()->Set(&machine, "__ss_active", savedActive);
        g_audio.setMaster(savedMaster);
        g_samples.erase("fixture/fx/C4V1.wav");
        g_sampleDirs.erase("fixture/fx");
    }
    if (selected("visuals")) {
        gmMachine* matrixMachine = g_machine;
        g_machine = &machine;
        Draw ringRenderer;
        Draw* previousRingRenderer = g_draw;
        g_draw = &ringRenderer;
        machine.RegisterLibraryFunction("visualDonut", gm_drawFilledDonut);
        machine.GetGlobals()->Set(&machine, "albumRingList", makeDrawList(&machine, false));
        if (!script(R"(
            global albumRing=visualDonut(3,4,5,2,1,0.2,0.4,101);
            albumRingList.drawShape(albumRing);
        )")) return 1;
        const auto initialRing = listOf(table("albumRingList")).tris;
        check(initialRing.size() == 200 && near(initialRing[0].v[0].x, 5.1f) &&
              near(initialRing[0].v[0].y, 4) && near(initialRing[0].z, 5),
              "song rings honor authored circular quality, elliptical radii, center and depth");
        auto* ring = table("albumRing");
        if (!script(R"(
            global albumRingUpdated=visualDonut(albumRing,-2,7,-3,4,2,0.8,0.6,101);
            albumRingList.reset();
            albumRingList.drawShape(albumRing);
        )")) return 1;
        const auto updatedRing = listOf(table("albumRingList")).tris;
        check(table("albumRingUpdated") == ring && updatedRing.size() == 200 &&
              near(updatedRing[0].v[0].x, 2.4f) && near(updatedRing[0].v[0].y, 7) &&
              near(updatedRing[0].z, -3),
              "cached ring updates modify the original drawable shape rather than returning an ignored replacement");
        if (!script(R"(
            albumRing.reset();
            visualDonut(albumRing,0,0,2,3,3,0.1,0.1,9);
            albumRingList.reset();
            albumRingList.drawShape(albumRing);
            global albumRingFromNull=visualDonut(null,0,0,0,3,3,0.1,0.1,101);
        )")) return 1;
        const auto resetRing = listOf(table("albumRingList")).tris;
        check(resetRing.size() == 16 && near(resetRing[0].v[0].x, 3.05f) &&
              near(resetRing.back().v[1].x, 3.05f) && near(resetRing.back().v[1].y, 0) &&
              near(resetRing.back().z, 2) && table("albumRingFromNull") != nullptr,
              "reset or resized cached rings rebuild a closed strip and null caches create drawable rings");
        if (!script("albumRingList.reset();")) return 1;
        g_draw = previousRingRenderer;
        machine.GetGlobals()->Set(&machine, "matrixDraw", makeDrawList(&machine, false));
        check(script(R"(
            local matrix=MATRIX4();
            matrix.scale(2,3);
            matrixDraw.translate(4,5);
            matrixDraw.multMatrix(matrix);
            matrix.reset();
            matrix.scale(7,8);
        )"), "retail matrix construction, scaling and reset are available");
        const Aff transformed = listOf(table("matrixDraw")).mats.back();
        check(near(transformed.a, 2) && near(transformed.d, 3) &&
              near(transformed.tx, 4) && near(transformed.ty, 5),
              "draw-list matrix multiplication composes a copy with the existing translation");
        {
            const size_t listCount = g_drawLists.size();
            Draw retainedRenderer;
            Draw* savedRenderer = g_draw;
            const int trianglesBefore = g_triCount;
            const float savedCameraX = g_camX;
            const bool savedAspect = g_aspectView;
            g_aspectView = false;
            g_draw = &retainedRenderer;
            for (const char* name : {"retainedParent", "retainedChild", "retainedUnused"})
                machine.GetGlobals()->Set(&machine, name, makeDrawList(&machine, false));
            check(script(R"(
                retainedParent.translate(3,4);
                retainedParent.callDrawList(retainedChild);
                global retainedEntity={drawList=retainedParent,drawListIdle=retainedChild,drawListPulse=retainedUnused};
            )"), "cached entity lists can reference child graphics before their initial compilation");
            auto* parent = table("retainedParent");
            auto* child = table("retainedChild");
            emitQuad(child, 0, 0, 1, 1);
            emitQuad(table("retainedUnused"), 0, 0, 1, 1);
            queueEntityDrawLists(machine, table("retainedEntity"));
            const auto first = drawListTriangles(drawListIndex(parent));
            check(first.size() == 2 && near(first[0].v[0].x, 3) && near(first[0].v[0].y, 4),
                  "deferred child references resolve graphics built later in the same frame");
            flushDeferredDrawLists();
            check(g_triCount == trianglesBefore + 2 && drawListTriangles(drawListIndex(parent)).size() == 2,
                  "cached graphics survive submission without independently drawing unselected idle/pulse lists");
            g_camX += 7;
            queueEntityDrawLists(machine, table("retainedEntity"));
            const auto movedView = drawListTriangles(drawListIndex(parent));
            check(first.size() == 2 && movedView.size() == 2 && near(movedView[0].left - first[0].left, 7),
                  "retained entity graphics follow the current camera rather than their compilation-time viewport");
            flushDeferredDrawLists();
            check(g_triCount == trianglesBefore + 4 && listOf(parent).calls.size() == 1,
                  "an unchanged entity draw list replays on subsequent frames without accumulating duplicate geometry");
            check(script("retainedChild.reset();"), "cached child graphics can be rebuilt");
            emitQuad(child, 2, 0, 3, 1);
            const auto updated = drawListTriangles(drawListIndex(parent));
            check(updated.size() == 2 && near(updated[0].v[0].x, 5),
                  "cached parent lists keep live child references rather than stale copied triangles");
            flushDeferredDrawLists();
            check(g_triCount == trianglesBefore + 4, "inactive cached entities and child lists are not submitted");
            g_drawLists.resize(listCount);
            g_triCount = trianglesBefore;
            g_camX = savedCameraX;
            g_aspectView = savedAspect;
            g_draw = savedRenderer;
        }
        g_machine = matrixMachine;
        StartupPresentation startup;
        startup.advance(1000, true);
        check(startup.index == 0, "startup health warning cannot be skipped before its minimum duration");
        startup.advance(4000, true);
        startup.advance(1, true);
        check(startup.index == 1, "holding accept does not skip subsequent startup screens");
        startup.advance(1, false);
        startup.advance(1, true);
        check(startup.index == 1, "a new accept press cannot skip a startup screen before its minimum time");
        startup.advance(1, false);
        startup.advance(300, true);
        check(startup.index == 2, "a new accept press skips a skippable studio screen");
        while (startup.index < g_startupScreens.size()) startup.advance(5000, true);
        check(startup.active(), "startup consumes a held final confirmation before opening the menu");
        startup.advance(0, false);
        check(!startup.active() && !StartupPresentation(false).active(),
              "startup completes on release and direct level loading bypasses the presentation");
        machine.RegisterLibraryFunction("trianglePercentage", gm_trianglePercentage);
        check(script(R"(
            assert(trianglePercentage(0.45,0.9)>0.499 && trianglePercentage(0.45,0.9)<0.501);
            assert(trianglePercentage(0.95,0.9)>0.499 && trianglePercentage(0.95,0.9)<0.501);
            assert(trianglePercentage(0.9,0.9)==1.0);
            assert(trianglePercentage(-1.0,0.9)==0.0 && trianglePercentage(2.0,0.9)==0.0);
            assert(trianglePercentage(0.0,0.0)==1.0 && trianglePercentage(1.0,1.0)==1.0);
        )"), "swaying-head stretch rises and falls around its asymmetric peak, including endpoint peaks");
        std::vector<uint8_t> generated{255,0,0,255, 0,0,255,128, 0,255,0,255};
        colourGeneratedTexture(generated, {0.8f,0.4f,0.2f,1}, {0.2f,0.1f,0.05f,1});
        check(generated[0] == 204 && generated[4] == 51 &&
              generated[3] == 255 && generated[7] == 128 && generated[11] == 0,
              "piston texture masks become scheme fill, dark outline, and transparent gaps instead of RGB placeholders");
        {
            png_image image{};
            image.version = PNG_IMAGE_VERSION;
            image.width = 3;
            image.height = 2;
            image.format = PNG_FORMAT_RGBA_COLORMAP;
            image.colormap_entries = 7;
            const uint8_t pixels[] = {0, 1, 6, 6, 1, 0};
            uint8_t palette[16][4];
            indexedDefaultPalette(palette);
            png_alloc_size_t pngSize = 0;
            bool encoded = png_image_write_to_memory(&image, nullptr, &pngSize, 0, pixels, 0, palette) != 0;
            std::vector<uint8_t> png(pngSize);
            encoded = encoded && png_image_write_to_memory(&image, png.data(), &pngSize, 0, pixels, 0, palette);
            std::vector<uint8_t> container(64 + 128 + pngSize, 0);
            container[0] = 0xa7;
            container[1] = 0xf5;
            container[2] = 0xbf;
            container[8] = 1;
            for (int i = 0; i < 4; ++i) container[68+i] = (uint8_t)(pngSize >> (8*i));
            std::copy(png.begin(), png.end(), container.begin() + 192);
            const auto decoded = parseFsa(container.data(), container.size());
            check(encoded && decoded.frames.size() == 1 && decoded.frames[0].png && decoded.frames[0].width == 3 &&
                  decoded.frames[0].height == 2 &&
                  decoded.frames[0].index == std::vector<uint8_t>({0x00,0x11,0x66,0x66,0x11,0x00}) &&
                  decoded.frames[0].rgba[3] == 0 && decoded.frames[0].rgba[7] == 255,
                  "embedded indexed PNG animation frames preserve palette roles, transparency, dimensions and orientation instead of placeholder art");
        }
        const std::vector<std::pair<float, float>> box{{-502,-80}, {-500,-80}, {-500,-78}, {-502,-78}};
        const auto rounded = terrainContour(box, 0.25f);
        const auto inner = terrainContour(box, 0.19f, 0.06f);
        check(rounded.size() > box.size() && near(rounded[0].first, -502) && near(rounded[0].second, -79.75f),
              "terrain corners have tangent arcs at world coordinates instead of square physics vertices");
        bool inside = !inner.empty();
        for (const auto& p : inner)
            inside = inside && p.first >= -501.941f && p.first <= -500.059f &&
                               p.second >= -79.941f && p.second <= -78.059f;
        check(inside && near(box[0].first, -502) && near(box[0].second, -80),
              "outlined terrain insets its fill without changing collision vertices");
        auto reversed = box;
        std::reverse(reversed.begin(), reversed.end());
        const auto clockwise = terrainContour(reversed, 0.25f);
        bool finite = clockwise.size() == rounded.size();
        const auto thin = terrainContour({{0,0}, {0.01f,0}, {0,0.02f}}, 0.25f, 0.06f);
        for (const auto& p : thin) finite = finite && std::isfinite(p.first) && std::isfinite(p.second);
        check(finite && !thin.empty(), "rounded terrain handles either winding and thin triangles");
        const auto savedColours = g_colours;
        const auto savedIds = g_colourIds;
        const auto savedNames = g_colourNames;
        const int savedScheme = g_colourScheme;
        rememberColour("s150_player_out", {0.3f, 0.23f, 0.2f, 1});
        rememberColour("s150_player_fill", {0.84f, 0.76f, 0.63f, 1});
        activateColourScheme(150);
        Colour outer{}, fill{}, ordinary{};
        g_drawingPlayer = true;
        schemeColour("player_out", outer);
        schemeColour("player_fill", fill);
        g_drawingPlayer = false;
        schemeColour("player_out", ordinary);
        check(near(outer.r, 1) && near(fill.r, 0.84f) && near(ordinary.r, 0.3f),
              "player drawing uses a white aura and eye but retains the scheme's center and other palette roles");
        rememberColour("s150_danger_fill", {0.86f, 0.34f, 0.32f, 1});
        rememberColour("s150_danger_out", {0.43f, 0.17f, 0.16f, 1});
        if (!script(R"(
            global visualHazard = {
                _hostProc = "Platformer_EntityPacks_GroundResizeNoRotate",
                configureData = { posX = 0.0, posY = 0.0, w = 2.0, h = 2.0, style = 2 }
            };
            global __ss_all = { visualHazard };
        )")) return 1;
        Draw renderer;
        Draw* savedDraw = g_draw;
        g_draw = &renderer;
        auto* platformList = root("visualPlatformList");
        bindDrawSurface(&machine, platformList);
        machine.RegisterLibraryFunction("roundedPlatform", gm_drawFilledRoundRect);
        machine.RegisterLibraryFunction("platformColour", gm_schemeSetInterpolated);
        if (!script(R"(
            visualPlatformList.drawShape(roundedPlatform(null, 0.0, 0.0, 0.0, 2.0, 2.0, 0.17, 8));
        )")) return 1;
        float platformArea = 0;
        for (const auto& tri : dlist(0).tris)
            platformArea += std::fabs((tri.v[1].x - tri.v[0].x) * (tri.v[2].y - tri.v[0].y) -
                                      (tri.v[2].x - tri.v[0].x) * (tri.v[1].y - tri.v[0].y)) * 0.5f;
        check(platformArea > 3.5f, "rounded moving-platform fans cover the closing sector instead of leaving a missing wedge");
        if (!script("platformColour(0.0, \"danger_fill\", \"danger_out\", 0.75, visualPlatformList);")) return 1;
        const auto restingColour = listOf(platformList).colors.back();
        if (!script("platformColour(1.0, \"danger_fill\", \"danger_out\", 0.75, visualPlatformList);")) return 1;
        const auto pulseColour = listOf(platformList).colors.back();
        check(near(restingColour[0], 0.43f) && near(pulseColour[0], 0.86f) && near(pulseColour[3], 0.75f),
              "platform centres rest dark and pulse toward the bright colour without losing alpha");
        if (!script(R"(
            global visualAura = { type=5, points={ {x=0,y=0}, {x=2,y=0}, {x=0,y=2}, {x=2,y=0} } };
            global visualPlayer = { radius=1.0, stickyOn=0, mainpb={x=5.0,y=6.0}, auraShapes={visualAura} };
            visualPlatformList.reset();
            visualPlatformList.translate(4.0,6.0);
            visualPlatformList.setColour(1,1,1,1);
        )")) return 1;
        g_drawnPlayer = table("visualPlayer");
        if (!script("visualPlatformList.drawShape(visualAura);")) return 1;
        bool circular = listOf(platformList).tris.size() == 64;
        for (const auto& tri : listOf(platformList).tris) {
            for (int i = 0; i < 3; ++i) {
                const auto& vertex = tri.v[i];
                circular = circular && near(vertex.r, 0) && near(vertex.g, 0) &&
                    near(std::hypot(vertex.x - 5, vertex.y - 6), i == 0 ? 0.0f : 1.3f);
            }
        }
        check(circular && near(listOf(platformList).colors.back()[0], 1),
              "rolling replaces only the sticky aura with a centered black circle matching the reference outline thickness");
        table("visualPlayer")->Set(&machine, "stickyOn", gmVariable(1));
        if (!script("visualPlatformList.reset(); visualPlatformList.drawShape(visualAura);")) return 1;
        check(listOf(platformList).tris.size() == 2, "sticky mode retains the retail cloud geometry");
        g_drawnPlayer = nullptr;
        dlist(0).tris.clear();
        drawLevelGrounds(machine);
        bool hasFill = false, hasOutline = false;
        for (const auto& tri : dlist(0).tris) {
            hasFill = hasFill || (near(tri.v[0].r, 0.86f) && near(tri.v[0].g, 0.34f));
            hasOutline = hasOutline || (near(tri.v[0].r, 0.43f) && near(tri.v[0].g, 0.17f));
        }
        check(hasFill && hasOutline, "saved fire-style obstacles use the muted danger fill and dark outline");
        const size_t animationCount = g_hostAnims.size();
        HostAnim idle, pulse;
        idle.frames = {71};
        pulse.frames = {72};
        g_hostAnims.push_back(std::move(idle));
        g_hostAnims.push_back(std::move(pulse));
        machine.GetGlobals()->Set(&machine, "visualIdleID", gmVariable((int)animationCount));
        machine.GetGlobals()->Set(&machine, "visualPulseID", gmVariable((int)animationCount + 1));
        auto* tiledAnim = root("visualTiledAnim");
        auto* plainAnim = root("visualPlainAnim");
        for (auto* anim : {tiledAnim, plainAnim}) {
            anim->Set(&machine, "_hostAnim", gmVariable((int)animationCount));
            bindHostAnimMethods(&machine, anim);
        }
        machine.RegisterLibraryFunction("visualBeginShape", gm_videoBeginShape);
        if (!script(R"(
            local ext=visualTiledAnim.getTextureExt();
            global visualTiles=visualBeginShape(4,8,5);
            for (i=0;i<2;i+=1) {
                visualTiles.plotVertex(i,1,2,0,ext.y);
                visualTiles.plotVertex(i,0,2,0,0);
                visualTiles.plotVertex(i+1.05,1,2,ext.x,ext.y);
                visualTiles.plotVertex(i+1.05,0,2,ext.x,0);
            }
            visualTiles.endShape();
            visualTiledAnim.setShape(visualTiles);
            visualPlatformList.reset();
            visualPlatformList.translate(10,20,3);
            visualPlatformList.scale(2,4);
            visualPlatformList.drawAnimation(visualTiledAnim);
        )")) return 1;
        const auto tiledTriangles = listOf(platformList).tris;
        bool tiled = tiledTriangles.size() == 6;
        float tiledRight = 0;
        for (const auto& tri : tiledTriangles) {
            tiled = tiled && tri.tex == 71 && near(tri.z, 5);
            for (const auto& vertex : tri.v) tiledRight = std::max(tiledRight, vertex.x);
        }
        check(tiled && near(tiledRight, 14.1f) && near(tiledTriangles[0].v[0].y, 24) &&
              near(tiledTriangles[0].v[0].v, 0) && near(tiledTriangles[0].v[1].v, 1) &&
              near(tiledTriangles[0].v[2].u, 1),
              "animation triangle strips repeat complete tiles with texture coordinates, transforms and vertex depth");
        if (!script("visualPlatformList.reset(); visualPlatformList.drawAnimation(visualPlainAnim);")) return 1;
        check(listOf(platformList).tris.size() == 2 && near(listOf(platformList).tris[0].v[1].x, 1),
              "custom animation shapes do not leak to another instance using the same source frames");
        if (!script(R"(
            visualTiledAnim.setShape(null);
            visualPlatformList.reset();
            visualPlatformList.drawAnimation(visualTiledAnim);
        )")) return 1;
        check(listOf(platformList).tris.size() == 2 && near(listOf(platformList).tris[0].v[1].x, 1),
              "clearing an animation shape restores the ordinary unit quad");
        if (!script(R"(
            global visualPetal=visualBeginShape(3,6,5);
            visualPetal.plotVertex(0,1,2,0,0);
            visualPetal.plotVertex(0,0,2,0,1);
            visualPetal.plotVertex(1,0,2,1,1);
            visualPetal.plotVertex(0,1,2,0,0);
            visualPetal.plotVertex(1,0,2,1,1);
            visualPetal.plotVertex(1,1,2,1,0);
            visualPetal.endShape();
            visualPlatformList.reset();
            visualPlatformList.setTextureByHandle({handle=71});
            visualPlatformList.drawShape(visualPetal);
            visualPlatformList.clearTexture();
            visualPlatformList.drawShape(visualPetal);
        )")) return 1;
        const auto petalTriangles = listOf(platformList).tris;
        check(petalTriangles.size() == 4 && petalTriangles[0].tex == 71 && petalTriangles[1].tex == 71 &&
              petalTriangles[2].tex == 0 && near(petalTriangles[0].v[0].v, 0) && near(petalTriangles[0].z, 2),
              "bound vine textures use complete triangle meshes and original UVs, then clear without affecting later shapes");
        if (!script(R"(
            global visualSauce = {
                drawList=visualPlatformList, mainpb={x=10.0,y=20.0,ang=1.57079632679}, z=-2.0,
                bottomLeftRegistration_pos={x=-2.0,y=-1.0},
                idleAnimData={{anim={_hostAnim=visualIdleID},animWidth=4.0,animHeight=2.0}},
                pulseAnimData={{anim={_hostAnim=visualPulseID},animWidth=6.0,animHeight=2.0}}
            };
            visualSauce.idleAnimData[0].colour1="danger_out";
            visualSauce.idleAnimData[0].colour2="danger_fill";
        )")) return 1;
        drawSauceEntity(machine, table("visualSauce"));
        const auto idleTriangles = listOf(platformList).tris;
        check(idleTriangles.size() == 2 && idleTriangles[0].tex == 71 &&
              near(idleTriangles[0].v[0].x, 11) && near(idleTriangles[0].v[0].y, 18) &&
              near(idleTriangles[0].v[1].y, 22) && near(idleTriangles[0].z, -2),
              "native Sauce sprites retain bottom-left registration, body rotation, dimensions and depth");
        check(g_hostAnims[animationCount].pal[1][0] == 219 && g_hostAnims[animationCount].pal[6][0] == 110,
              "native Sauce uses colour1 for outline and colour2 for fill, matching the original script drawing helper");
        g_hostAnims[animationCount + 1].playing = true;
        if (!script(R"(
            visualSauce.bottomLeftRegistration_pos=null;
            visualSauce.mainpb.ang=0.0;
            visualSauce.xFlip=-1.0;
            visualSauce.pulseAnimData[0].ofsX=1.0;
            visualSauce.pulseAnimData[0].scaleX=0.5;
        )")) return 1;
        drawSauceEntity(machine, table("visualSauce"));
        const auto pulseTriangles = listOf(platformList).tris;
        check(pulseTriangles.size() == 2 && pulseTriangles[0].tex == 72 &&
              near(pulseTriangles[0].v[0].x, 12) && near(pulseTriangles[0].v[1].x, 9) &&
              near(pulseTriangles[0].v[0].y, 19),
              "native Sauce switches to playing pulse layers with centered offsets, scale and mirroring");
        g_hostAnims[animationCount + 1].playing = false;
        drawSauceEntity(machine, table("visualSauce"));
        check(listOf(platformList).tris.size() == 2 && listOf(platformList).tris[0].tex == 71,
              "completed Sauce pulses restore idle art without stale draw geometry");
        g_hostAnims[animationCount].frames = {71,72,73};
        if (!script("visualPlainAnim.setPlayTime(0); visualPlainAnim.play();")) return 1;
        stepHostAnims(500);
        check(g_hostAnims[animationCount].cur == 0 && g_hostAnims[animationCount].acc == 0,
              "zero-duration idle animations stay on their first frame instead of using the default looping rate");
        if (!script("visualPlainAnim.setPlayTime(visualPlainAnim.getNumFrames()*30); visualPlainAnim.playOnce();")) return 1;
        stepHostAnims(30);
        check(g_hostAnims[animationCount].cur == 1, "an explicitly timed clock pulse advances normally");
        stepHostAnims(100);
        check(g_hostAnims[animationCount].cur == 2 && !g_hostAnims[animationCount].playing,
              "a clock pulse completes once instead of continuing to spin");
        g_hostAnims.resize(animationCount);
        dlist(0).tris.clear();
        g_draw = savedDraw;
        g_colours = savedColours;
        g_colourIds = savedIds;
        g_colourNames = savedNames;
        g_colourScheme = savedScheme;
    }
    auto* physics = root("physics");
    bindPhysics(&machine, physics);
    if (!script(R"(
        global body = physics.getBody(physics.createBody({ x = 20.0, y = 30.0 }));
        global points = {
            { x = 10.0, y = 3.0 }, { x = 12.0, y = 3.0 },
            { x = 12.0, y = 5.0 }, { x = 10.0, y = 5.0 }
        };
        global def = PHYSICSSHAPECOLLECTIONDEF();
        def.addPolygon(points, 4);
        body.appendShapes(def);
        body.setDir(1.57079632679);
        points[0].x = 999.0;
        def.reset();
        global wall = {
            _hostProc = "Platformer_EntityPacks_Wall",
            PhysicsData = physics, configureData = { posX = 20.0, posY = 30.0 }
        };
        global ground = {
            _hostProc = "Platformer_EntityPacks_GroundResizeNoRotate",
            PhysicsData = physics,
            configureData = { posX = -487.0, posY = -87.0, w = 40.0, h = 4.0, rx = 1.0, ry = 0.0, style = 0 }
        };
        global circle = {
            _hostProc = "Platformer_EntityPacks_SingleCircleGround",
            configureData = { posX = 10.0, posY = 15.0, editStretchValue = 2.0 }
        };
        global triangle = {
            _hostProc = "Platformer_EntityPacks_TriangleGround",
            PhysicsData = physics,
            configureData = {
                posX = 12.0, posY = 23.0, rotationx = 0.5, rotationy = 0.8660254,
                ax = -1.0, ay = 1.0, bx = 0.0, by = -2.0, cx = 1.0, cy = 1.0
            }
        };
        global vertices = {};
        GAME_CalculateTriangleFillVerts(vertices, triangle, 0.0);
        global floor = {
            _hostProc = "Platformer_EntityPacks_GroundResizeNoRotate",
            configureData = { posX = 0.0, posY = -1.0, w = 10.0, h = 2.0, style = 0 }
        };
    )")) return 1;

    if (selected("geometry")) {
        machine.RegisterLibraryFunction("MATHUTIL_DEGTORAD", gm_degToRad);
        machine.RegisterLibraryFunction("MATHUTIL_GetClosestPointOnLineSegment", gm_closestPointOnLine,
                                        nullptr, (const void*)(intptr_t)1);
        machine.RegisterLibraryFunction("MATHUTIL_FindClosestPointOnLine", gm_closestPointOnLine);
        machine.RegisterLibraryFunction("intersectCircles", gm_circleIntersection);
        machine.RegisterLibraryFunction("angleDistance", gm_angleDistance);
        if (!script(R"(
            global circleIntersections = {};
            intersectCircles({x=0,y=0}, 5, {x=6,y=0}, 5, circleIntersections);
            global wrappedAngleDistance = angleDistance(0.0, 6.0);
            global wreckingBallStartAngle = MATHUTIL_DEGTORAD(45);
            global wreckingBallLimitAngle = MATHUTIL_DEGTORAD(-88.0);
            local start={x=2,y=3};
            local delta={x=4,y=2};
            local p=MATHUTIL_GetClosestPointOnLineSegment(start,delta,{x=3,y=6});
            assert(p.x==4 && p.y==4);
            p=MATHUTIL_GetClosestPointOnLineSegment(start,delta,{x=-8,y=-2});
            assert(p.x==2 && p.y==3);
            p=MATHUTIL_GetClosestPointOnLineSegment(start,delta,{x=12,y=8});
            assert(p.x==6 && p.y==5);
            p=MATHUTIL_GetClosestPointOnLineSegment(start,{x=0,y=0},{x=12,y=8});
            assert(p.x==2 && p.y==3);
            p=MATHUTIL_FindClosestPointOnLine(start,delta,{x=12,y=8});
            assert(p.x==12 && p.y==8);
        )")) return 1;
        check(near(fieldFloat(machine.GetGlobals(), &machine, "wreckingBallStartAngle", 0), 0.785398163f) &&
              near(fieldFloat(machine.GetGlobals(), &machine, "wreckingBallLimitAngle", 0), -1.53588974f),
              "wrecking-ball construction and rotation limits convert integer and negative float degrees to radians");
        float ix = 0, iy = 0;
        check(vecXY(&machine, table("circleIntersections")->Get(&machine, "p1"), ix, iy) &&
              near(ix, 3) && near(iy, 4), "record-player tonearm circles produce the expected intersection");
        check(near(fieldFloat(machine.GetGlobals(), &machine, "wrappedAngleDistance", 0), 6.2831853f - 6),
              "record-player angle distances wrap across a full revolution");
        check(near(fieldFloat(table("body"), &machine, "x", 0), 20.0f), "body definition position is applied");
        std::vector<std::pair<float, float>> corners;
        check(groundPoly(machine, table("wall"), corners) && corners.size() == 4 &&
              near(corners[0].first, 17.0f) && near(corners[0].second, 40.0f),
              "polygon snapshots survive source-buffer reuse and rotate in body space");
        check(groundPoly(machine, table("ground"), corners) && corners.size() == 4 &&
              near(corners[0].first, -507.0f) && near(corners[0].second, -89.0f),
              "level rectangle dimensions and position override placeholder physics geometry");
        check(groundPoly(machine, table("circle"), corners) && corners.size() == 64 &&
              near(corners[0].first, 12.0f) && near(corners[0].second, 15.0f),
              "circular ground has world-space geometry");
        check(groundPoly(machine, table("triangle"), corners) && corners.size() == 3 &&
              near(corners[0].first, 11.0f) && near(corners[0].second, 24.0f) &&
              near(corners[1].second, 21.0f),
              "triangle ground does not rotate already-transformed saved corners twice");
        gmVariable first = table("vertices")->Get(0);
        float x = 0, y = 0;
        check(vecXY(&machine, first, x, y) && near(x, 11.0f) && near(y, 24.0f),
              "triangle fill and collision preserve the same saved corners");
        if (!script("global __ss_all = { ground, circle, triangle };")) return 1;
        Draw draw;
        g_draw = &draw;
        const float savedCameraX = g_camX, savedCameraY = g_camY, savedCameraZ = g_camZ;
        g_camZ = 1000;
        dlist(0).tris.clear();
        drawLevelGrounds(machine);
        check(dlist(0).tris.size() > 65 && near(dlist(0).tris[0].v[0].x, -507.0f),
              "ground drawing emits configured rectangle, circle, and triangle geometry");
        dlist(0).tris.clear();
        g_camZ = 0;
        drawLevelGrounds(machine);
        check(dlist(0).tris.empty(), "offscreen terrain is culled before generating its rounded draw geometry");
        g_camX = -483;
        g_camY = -80;
        drawLevelGrounds(machine);
        check(!dlist(0).tris.empty(), "terrain crossing the viewport is retained even when its centre and corners lie outside");
        dlist(0).tris.clear();
        g_camX = savedCameraX;
        g_camY = savedCameraY;
        g_camZ = 1000;
        if (!script(R"(
            global renderPlatform = {
                _hostProc = "Platformer_EntityPacks_BrianMover", PhysicsData = physics,
                mainpb = body, configureData = { posX = 20.0, posY = 30.0 }
            };
            global fire = {
                _hostProc = "Platformer_EntityPacks_GroundResizeNoRotate",
                configureData = { posX = 0.0, posY = 0.0, w = 4.0, h = 4.0, style = 2 }
            };
            global danger = {
                _hostProc = "Platformer_EntityPacks_GroundResizeNoRotate",
                configureData = { posX = 0.0, posY = 0.0, w = 4.0, h = 4.0, style = 3 }
            };
            global __ss_all = { ground, fire, danger, renderPlatform };
        )")) return 1;
        drawLevelGrounds(machine);
        const size_t withPlatform = dlist(0).tris.size();
        const float terrainZ = dlist(0).tris[0].z;
        bool behind = true, foundHazard = false;
        for (const auto& tri : dlist(0).tris) {
            if (near(tri.z, terrainZ)) continue;
            behind = behind && tri.z < terrainZ;
            foundHazard = true;
        }
        check(behind && foundHazard, "ordinary ground occludes overlapping fire and danger rectangles");
        dlist(0).tris.clear();
        if (!script("global __ss_all = { ground, fire, danger };")) return 1;
        drawLevelGrounds(machine);
        check(dlist(0).tris.size() == withPlatform, "moving-platform physics boxes are not painted as terrain");
        dlist(0).tris.clear();
        auto* layerList = root("layerList");
        bindDrawSurface(&machine, layerList);
        machine.RegisterLibraryFunction("roundShape", gm_drawFilledRoundRect);
        if (!script(R"(
            layerList.pushMatrix();
            layerList.translate(0.0, 0.0, 2.0);
            global layerShape = layerList.beginShape(3);
            layerShape.plotVertex(0.0, 0.0, 4.0);
            layerShape.plotVertex(1.0, 0.0, 4.0);
            layerShape.plotVertex(0.0, 1.0, 4.0);
            layerShape.endShape();
            layerList.popMatrix();
            layerList.drawShape(roundShape(null, 0.0, 0.0, -3.0, 2.0, 2.0, 0.17, 8));
        )")) return 1;
        check(!dlist(0).tris.empty() && near(dlist(0).tris[0].z, 6) && near(dlist(0).tris.back().z, -3),
              "cached shape vertices and rounded rectangles retain their script depth");
        dlist(0).tris.clear();
        g_draw = nullptr;
        g_camZ = savedCameraZ;
    }

    auto* moverPhysics = root("moverPhysics");
    bindPhysics(&machine, moverPhysics);
    if (!script(R"(
        global moverBody = moverPhysics.getBody(moverPhysics.createBody());
        global player = {
            _hostProc = "Platformer_Player", PhysicsData = moverPhysics,
            mainpb = moverBody, radius = 0.25, stickyOn = 0,
            logicalDir = { x = 1.0, y = 0.0 }, dirPerc = 1.0, maxHangSpeed = 0.02
        };
        global __ss_all = { player, floor };
    )")) return 1;
    auto* mover = table("moverBody");
    if (selected("motion")) {
        mover->Set(&machine, "y", gmVariable(10.0f));
        mover->Set(&machine, "vx", gmVariable(0.005f));
        mover->Set(&machine, "vy", gmVariable(-0.01f));
        stepHostMotion(machine, 100.0f);
        check(near(fieldFloat(mover, &machine, "x", 0), 0.5f) &&
              near(fieldFloat(mover, &machine, "y", 0), 9.0f) &&
              near(fieldFloat(mover, &machine, "vy", 0), -0.01f),
              "host integrates the full script timestep without adding falling gravity");
        mover->Set(&machine, "vy", gmVariable(0.015f));
        stepHostMotion(machine, 100.0f);
        check(near(fieldFloat(mover, &machine, "y", 0), 10.5f),
              "airborne jump velocity is not altered by the host");
        mover->Set(&machine, "x", gmVariable(0.0f));
        mover->Set(&machine, "y", gmVariable(0.25f));
        mover->Set(&machine, "vx", gmVariable(0.001f));
        mover->Set(&machine, "vy", gmVariable(0.0f));
        stepHostMotion(machine, 16.0f);
        check(!g_playerContacts.empty() && near(fieldFloat(mover, &machine, "vx", 0), 0.001f),
              "rolling players do not receive sticky surface acceleration");
        if (!script(R"(
            global barrier = {
                _hostProc = "Platformer_EntityPacks_GroundResizeNoRotate",
                configureData = { posX = 1.0, posY = 0.0, w = 0.1, h = 10.0, style = 1 }
            };
            global __ss_all = { player, floor, barrier };
            moverBody.setPos(0.0, 0.5);
            moverBody.setVel(0.02, 0.0);
        )")) return 1;
        stepHostMotion(machine, 100.0f);
        check(fieldFloat(mover, &machine, "x", 0) <= 0.701f &&
              near(fieldFloat(mover, &machine, "y", 0), 0.5f),
              "fast rolling motion cannot tunnel through a thin tall wall");
        auto* buildingPhysics = root("buildingPhysics");
        bindPhysics(&machine, buildingPhysics);
        if (!script(R"(
            global buildingBody=buildingPhysics.getBody(buildingPhysics.createBody());
            global roofVertices={
                {x=-2,y=0},{x=-2,y=2},{x=-1,y=2},{x=-1,y=1},
                {x=1,y=1},{x=1,y=2},{x=2,y=2},{x=2,y=0}
            };
            def.reset();
            def.addEdges(roofVertices,tableCount(roofVertices),1);
            def.setMass(0);
            buildingBody.appendShapes(def);
            buildingBody.setPos(30,10);
            global building={
                _hostProc="Platformer_EntityPacks_HappyAfricaBustedBuilding1",
                PhysicsData=buildingPhysics,mainpb=buildingBody,
                isHangable=function() { return 1; }
            };
            roofVertices[3].y=100;
            global __ss_all={player,building};
            moverBody.setPos(30,13);
            moverBody.setVel(0,-0.02);
        )")) return 1;
        stepHostMotion(machine, 150);
        check(near(fieldFloat(mover, &machine, "y", 0), 11.25f) && !g_playerContacts.empty(),
              "players land in a concave building roof notch without a phantom convex roof or falling through its edges");
        if (!script("moverBody.setPos(30,9); moverBody.setVel(0,0.02);")) return 1;
        stepHostMotion(machine, 100);
        check(near(fieldFloat(mover, &machine, "y", 0), 9.75f),
              "closed building outlines include the last-to-first underside edge");
        if (!script(R"(
            player.stickyOn=1;
            moverBody.setPos(27.65,11);
            moverBody.setVel(0,0);
        )")) return 1;
        stepHostMotion(machine, 16);
        check(near(fieldFloat(mover, &machine, "x", 0), 27.75f) && !g_playerContacts.empty(),
              "sticky players attach to the authored building wall edges");
        if (!script(R"(
            player.stickyOn=0;
            buildingBody.setCategoriesToCollideWith(0);
            moverBody.setPos(30,13);
            moverBody.setVel(0,-0.02);
        )")) return 1;
        stepHostMotion(machine, 150);
        check(near(fieldFloat(mover, &machine, "y", 0), 10),
              "edge-backed building support respects collision masks");
        if (!script(R"(
            global openBuildingBody=buildingPhysics.getBody(buildingPhysics.createBody());
            def.reset();
            def.addEdges({{x=0,y=0},{x=2,y=0},{x=2,y=2}},3,0);
            def.setMass(0);
            openBuildingBody.appendShapes(def);
            openBuildingBody.setPos(50,0);
            building.mainpb=openBuildingBody;
            moverBody.setPos(51,1.5);
            moverBody.setVel(0,-0.02);
        )")) return 1;
        stepHostMotion(machine, 100);
        check(near(fieldFloat(mover, &machine, "y", 0), 0.25f),
              "open edge chains do not gain a false diagonal closing surface");
        auto* rotationPhysics = root("rotationPhysics");
        bindPhysics(&machine, rotationPhysics);
        if (!script(R"(
            global rotatingPrimary=rotationPhysics.getBody(rotationPhysics.createBody());
            def.reset();
            def.addBox(1,1,0,0,0);
            def.setMass(0);
            rotatingPrimary.appendShapes(def);
            rotatingPrimary.setRotateVel(0.004);
            rotatingPrimary.setMaxRotateSpeed(0.002);
            global rotatingSecondary=rotationPhysics.getBody(rotationPhysics.createBody());
            def.reset();
            def.addCircle(0.25,0,-2);
            def.setIsSensor(true);
            rotatingSecondary.appendShapes(def);
            rotatingSecondary.setPos(10,20);
            rotatingSecondary.setRotateVel(0.003);
            global rotatingEntity={_hostProc="rotationFixture",PhysicsData=rotationPhysics,mainpb=rotatingPrimary};
            global __ss_all={rotatingEntity};
        )")) return 1;
        stepHostMotion(machine, 100);
        std::vector<HostShape> rotated;
        bodyShapes(&machine, table("rotatingSecondary"), rotated);
        check(near(fieldFloat(table("rotatingPrimary"), &machine, "ang", 0), 0.2f) &&
              near(fieldFloat(table("rotatingSecondary"), &machine, "ang", 0), 0.3f) &&
              rotated.size() == 1 && near(rotated[0].x, 10 + 2 * std::sin(0.3f)) &&
              near(rotated[0].y, 20 - 2 * std::cos(0.3f)),
              "scripted primary and secondary angular velocities advance their live offset geometry once, with speed limits");
        if (!script(R"(
            rotatingEntity._hostEnabled=false;
            rotatingSecondary.setMaxRotateSpeed(0);
        )")) return 1;
        stepHostMotion(machine, 100);
        check(near(fieldFloat(table("rotatingPrimary"), &machine, "ang", 0), 0.2f),
              "disabled entities do not advance their scripted rotation");
        if (!script("rotatingEntity._hostEnabled=true;")) return 1;
        stepHostMotion(machine, 100);
        check(near(fieldFloat(table("rotatingSecondary"), &machine, "ang", 0), 0.3f) &&
              near(fieldFloat(table("rotatingSecondary"), &machine, "rotateVel", -1), 0),
              "a zero rotation-speed limit stops secondary scripted rotation");
        if (!script(R"(
            rotationPhysics.removeBody(1);
            rotatingSecondary.setMaxRotateSpeed(1);
            rotatingSecondary.setRotateVel(0.01);
        )")) return 1;
        stepHostMotion(machine, 100);
        check(near(fieldFloat(table("rotatingSecondary"), &machine, "ang", 0), 0.3f),
              "removed secondary bodies cannot continue rotating through retained script handles");
        auto* platformPhysics = root("platformPhysics");
        bindPhysics(&machine, platformPhysics);
        if (!script(R"(
            global placeholder = platformPhysics.getBody(platformPhysics.createBody());
            def.reset();
            def.addBox(0.5, 0.5, 0.0, 0.0, 0.0);
            placeholder.appendShapes(def);
            global platformBody = platformPhysics.getBody(platformPhysics.createBody());
            def.reset();
            def.addBox(1.0, 0.5, 0.0, 0.0, 0.0);
            platformBody.appendShapes(def);
            platformBody.setPos(3.0, 1.0);
            platformBody.setVel(0.01, 0.0);
            global platform = {
                _hostProc = "Platformer_EntityPacks_BrianMover",
                PhysicsData = platformPhysics, mainpb = platformBody,
                configureData = { posX = 20.0, posY = 30.0 },
                collisions = 0,
                onEntityCollide = function(who) { this.collisions += 1; }
            };
            barrier.configureData.posX = 5.0;
            global __ss_all = { player, platform, barrier };
            moverBody.setPos(3.0, 1.5);
            moverBody.setVel(0.0, 0.0);
            def.reset();
            def.addCircle(0.25, 0.0, 0.0);
            moverBody.appendShapes(def);
        )")) return 1;
        std::vector<std::pair<float, float>> corners;
        check(groundPoly(machine, table("platform"), corners) &&
              near(corners[0].first, 2.5f) && near(corners[0].second, 0.75f),
              "moving platform collision geometry follows its body, not its saved spawn");
        stepHostMotion(machine, 50.0f);
        check(near(fieldFloat(table("platformBody"), &machine, "x", 0), 3.5f) &&
              near(fieldFloat(mover, &machine, "x", 0), 3.5f) && !g_playerContacts.empty(),
              "moving platforms carry a rolling player standing on top");
        check(script(R"(
            local ci = moverPhysics.getCollisionInfo(platform);
            local shapes = ci.getCollidingShapeIDList();
            assert(shapes.isValid());
            assert(Physics.getBodyFromShapeID(shapes.get()) == platformBody);
            player.stickyOn = 1;
            player.dirPerc = 0;
            player.HANG_STATEID = 0;
            player.state = { stateData = { { anchorBodyID = platformBody.getObjectID() } } };
            moverBody.setVel(0.01, 0.0);
        )"), "platform contacts identify the moving body rather than its placeholder");
        const float riderAngle = fieldFloat(mover, &machine, "ang", 0);
        stepHostMotion(machine, 25.0f);
        check(near(fieldFloat(mover, &machine, "x", 0), 3.75f) &&
              near(fieldFloat(table("platformBody"), &machine, "x", 0), 3.75f),
              "sticky anchor velocity carries the player without double-counting platform motion");
        g_drawnPlayer = table("player");
        gmVariable visualSpeed, physicalVelocity;
        callMethod(machine, gmVariable(mover), "getSpeed", nullptr, 0, &visualSpeed);
        g_drawnPlayer = nullptr;
        callMethod(machine, gmVariable(mover), "getVel", nullptr, 0, &physicalVelocity);
        check(visualSpeed.m_type == GM_FLOAT && near(visualSpeed.m_value.m_float, 0) &&
              near(fieldFloat((gmTableObject*)GM_MOBJECT(&machine, physicalVelocity.m_value.m_ref), &machine, "x", 0), 0.01f) &&
              near(fieldFloat(mover, &machine, "ang", 0), riderAngle),
              "a stationary platform rider has idle visual speed while keeping its real transport velocity");
        if (!script("platformBody.setVel(-0.01, 0.0); moverBody.setVel(-0.01, 0.0);")) return 1;
        stepHostMotion(machine, 25.0f);
        check(near(fieldFloat(mover, &machine, "x", 0), 3.5f) &&
              near(fieldFloat(table("platformBody"), &machine, "x", 0), 3.5f),
              "sticky carry follows a platform reversing direction");
        if (!script("player.stickyOn=0; platformBody.setVel(0.01, 0.0); moverBody.setVel(0.0, 0.015);")) return 1;
        stepHostMotion(machine, 50.0f);
        check(near(fieldFloat(mover, &machine, "x", 0), 3.5f) &&
              fieldFloat(mover, &machine, "y", 0) > 2.0f,
              "jumping away from a platform releases its positional carry");
        stepHostMotion(machine, 300.0f);
        check(fieldFloat(table("platformBody"), &machine, "x", 0) <= 4.451f &&
              fieldFloat(table("platform"), &machine, "collisions", 0) > 0,
              "moving platforms stop at thin walls and notify the retail turnaround callback");
        if (!script(R"(
            platform._hostProc="Platformer_EntityPacks_ControlledPlatform";
            platform.isHangable=function() { return true; };
            placeholder.setIsCollidable(false);
            platformBody.setPos(30,10);
            platformBody.setVel(0,-0.02);
            platformBody.setCategoriesToCollideWith(511);
            assert(platformBody.getCategoriesToCollideWith()==511);
            platformBody.setCategoriesToCollideWith(platformBody.getCategoriesToCollideWith() ^ 256);
            assert(platformBody.getCategoriesToCollideWith()==255);
            def.reset();
            def.addBox(1,20,0,-10,0);
            def.setIsSensor(true);
            def.setCollisionCategory(0);
            def.setCategoriesToCollideWith(0);
            platformBody.appendShapes(def);
            assert(platformBody.getCategoriesToCollideWith()==255);
            global __ss_all={player,platform};
            player.stickyOn=0;
            moverBody.setPos(30,10.5);
            moverBody.setVel(0,0);
        )")) return 1;
        HostGround controlledGround;
        check(groundGeometry(machine, table("platform"), controlledGround) &&
              controlledGround.shapes.size() == 1 && controlledGround.hangable,
              "controlled platforms expose their solid body but not their long travel sensor");
        stepHostMotion(machine, 50);
        check(near(fieldFloat(table("platformBody"), &machine, "y", 0), 9) &&
              near(fieldFloat(mover, &machine, "y", 0), 9.5f) && !g_playerContacts.empty(),
              "a descending controlled platform carries a rolling rider and advances only once per frame");
        if (!script(R"(
            player.stickyOn=1;
            moverBody.setVel(0,-0.02);
        )")) return 1;
        stepHostMotion(machine, 25);
        check(near(fieldFloat(table("platformBody"), &machine, "y", 0), 8.5f) &&
              near(fieldFloat(mover, &machine, "y", 0), 9),
              "a sticky controlled-platform anchor carries its rider without applying transport twice");
        if (!script("platformBody.setVel(0,0.02); moverBody.setVel(0,0.02);")) return 1;
        stepHostMotion(machine, 25);
        check(near(fieldFloat(table("platformBody"), &machine, "y", 0), 9) &&
              near(fieldFloat(mover, &machine, "y", 0), 9.5f),
              "controlled platform support follows upward reversal with live geometry");
        if (!script(R"(
            player.stickyOn=0;
            platformBody.setVel(0,0);
            moverBody.setPos(30,5);
            moverBody.setVel(0,0);
        )")) return 1;
        stepHostMotion(machine, 16);
        check(near(fieldFloat(mover, &machine, "y", 0), 5) && g_playerContacts.empty(),
              "the controlled platform's travel sensor does not create an invisible solid column");
        check(script(R"(
            local ci=moverPhysics.getCollisionInfo(platform);
            assert(!ci.isShapeColliding(platformBody.getShapeObjectID(1)));
        )"), "zero-category registration sensors do not generate false contacts throughout platform travel");
        if (!script("platformBody.setVel(0,0.02); platformBody.setMass(0);")) return 1;
        stepHostMotion(machine, 1000);
        check(near(fieldFloat(table("platformBody"), &machine, "y", 0), 9) &&
              near(fieldFloat(table("platformBody"), &machine, "vy", 0), 0),
              "setting a returned controlled platform static clears its velocity and prevents upward drift");
        auto* cratePhysics = root("cratePhysics");
        bindPhysics(&machine, cratePhysics);
        if (!script(R"(
            global crateBody=cratePhysics.getBody(cratePhysics.createBody());
            def.reset();
            def.addBox(2,1,0,0,0);
            crateBody.appendShapes(def);
            crateBody.setMass(20);
            crateBody.setPos(30,5);
            global crate={
                _hostProc="Platformer_EntityPacks_ComputerBoulder",
                PhysicsData=cratePhysics,mainpb=crateBody,
                isHangable=function() { return false; }
            };
            global crateFloor={
                _hostProc="Platformer_EntityPacks_GroundResizeNoRotate",
                configureData={posX=30,posY=0,w=20,h=1,style=0}
            };
            global __ss_all={crate,crateFloor};
            assert(crateBody.getMass()==20);
            crateBody.applyForce({x=0,y=-0.0003824},{x=30,y=5});
        )")) return 1;
        stepHostMotion(machine, 100);
        check(near(fieldFloat(table("crateBody"), &machine, "vy", 0), -0.001912f) &&
              near(fieldFloat(table("crateBody"), &machine, "y", 0), 4.8088f),
              "script forces accelerate a dynamic crate by mass and elapsed milliseconds");
        stepHostMotion(machine, 100);
        check(near(fieldFloat(table("crateBody"), &machine, "vy", 0), -0.001912f),
              "body forces are consumed once rather than accumulating across native steps");
        for (int i = 0; i < 80; ++i) {
            if (!script("crateBody.applyForce({x=0,y=-0.0003824},{x=30,y=5});")) return 1;
            stepHostMotion(machine, 16);
        }
        check(near(fieldFloat(table("crateBody"), &machine, "y", 0), 1) &&
              near(fieldFloat(table("crateBody"), &machine, "vy", 0), 0),
              "a falling rectangular crate lands on its flat bottom, not its bounding circle");
        if (!script("crateBody.setVel(0.005,0);")) return 1;
        stepHostMotion(machine, 100);
        check(near(fieldFloat(table("crateBody"), &machine, "x", 0), 30.5f),
              "a grounded crate can move horizontally without duplicate native integration");
        if (!script(R"(
            crateBody.setFriction(2);
            crateBody.setVel(0.001,0);
            crateBody.applyForce({x=0,y=-0.0003824},{x=30.5,y=1});
        )")) return 1;
        stepHostMotion(machine, 100);
        check(near(fieldFloat(table("crateBody"), &machine, "vx", 0), 0) &&
              near(fieldFloat(table("crateBody"), &machine, "y", 0), 1),
              "the crate's original friction brings a released push to rest on solid ground");
        if (!script(R"(
            global __ss_all={player,crate,crateFloor};
            player.stickyOn=0;
            moverBody.setPos(30.5,1.7);
            moverBody.setVel(0,-0.002);
            crateBody.setVel(0,0);
        )")) return 1;
        stepHostMotion(machine, 16);
        check(near(fieldFloat(mover, &machine, "y", 0), 1.75f) && !g_playerContacts.empty(),
              "the crate is solid to the player after landing");
        check(std::fabs(fieldFloat(table("crateBody"), &machine, "ang", 0)) < 0.001f,
              "a fully supported crate stays upright through landing, pushing, and friction");
        auto* carrierPhysics = root("carrierPhysics");
        bindPhysics(&machine, carrierPhysics);
        auto* shelfPhysics = root("shelfPhysics");
        bindPhysics(&machine, shelfPhysics);
        auto* controllerPhysics = root("controllerPhysics");
        bindPhysics(&machine, controllerPhysics);
        if (!script(R"(
            global carrierBody=carrierPhysics.getBody(carrierPhysics.createBody());
            def.reset();
            def.addBox(4,0.5,0,0,0);
            carrierBody.appendShapes(def);
            carrierBody.setPos(50,5);
            carrierBody.setVel(0.01,0);
            global carrier={
                _hostProc="Platformer_EntityPacks_ControlledPlatform",
                PhysicsData=carrierPhysics,mainpb=carrierBody,
                isHangable=function() { return true; }
            };
            crateBody.setPos(50,5.75);
            crateBody.setVel(0,0);
            crateBody.setRotateVel(0);
            crateBody.setDir(1,0);
            global __ss_all={crate,carrier};
        )")) return 1;
        stepHostMotion(machine, 50);
        stepHostMotion(machine, 50);
        check(near(fieldFloat(table("crateBody"), &machine, "x", 0), 51) &&
              near(fieldFloat(table("crateBody"), &machine, "y", 0), 5.75f) &&
              near(fieldFloat(table("crateBody"), &machine, "vx", 0), 0.01f),
              "a solid crate rides a moving platform without integrating its transport velocity twice");
        if (!script("carrierBody.setVel(-0.01,0);")) return 1;
        stepHostMotion(machine, 50);
        if (!script("carrierBody.setMass(0);")) return 1;
        stepHostMotion(machine, 100);
        check(near(fieldFloat(table("crateBody"), &machine, "x", 0), 50.5f) &&
              near(fieldFloat(table("crateBody"), &machine, "vx", 1), 0),
              "a carried crate follows reversal and stops with its platform instead of drifting");
        if (!script("carrierBody.setMass(20); carrierBody.setVel(0,0.01);")) return 1;
        stepHostMotion(machine, 50);
        check(near(fieldFloat(table("crateBody"), &machine, "y", 0), 6.25f),
              "an ascending platform carries a crate using its actual solid polygon");
        if (!script("carrierBody.setVel(0,-0.01);")) return 1;
        stepHostMotion(machine, 50);
        check(near(fieldFloat(table("crateBody"), &machine, "y", 0), 5.75f),
              "a descending platform keeps its crate in contact through a vertical reversal");
        if (!script(R"(
            carrierBody.setPos(50,5);
            carrierBody.setVel(-0.01,0);
            crateBody.setPos(53,5);
            crateBody.setVel(0,0);
        )")) return 1;
        stepHostMotion(machine, 50);
        check(near(fieldFloat(table("crateBody"), &machine, "x", 0), 53),
              "a crate touching a platform's side is not treated as a supported rider");
        if (!script(R"(
            carrierBody.setPos(50,5);
            carrierBody.setVel(0.01,0);
            crateBody.setPos(50,5.75);
            crateBody.setIsSensor(true);
        )")) return 1;
        stepHostMotion(machine, 50);
        check(near(fieldFloat(table("crateBody"), &machine, "x", 0), 50),
              "a spawning sensor crate is not carried as a solid object");
        if (!script(R"(
            crateBody.setIsSensor(false);
            crateBody.setPos(50,5.75);
            crateBody.setVel(0,0);
            carrierBody.setPos(50,5);
            carrierBody.setCategoriesToCollideWith(0);
        )")) return 1;
        stepHostMotion(machine, 50);
        check(near(fieldFloat(table("crateBody"), &machine, "x", 0), 50),
              "crate carry respects the platform's collision mask");
        if (!script(R"(
            carrierBody.setCategoriesToCollideWith(-1);
            carrierBody.setPos(50,5);
            carrierBody.setVel(0.04,0);
            crateBody.setPos(50,5.75);
            crateBody.setVel(0,0);
            global crateObstruction={
                _hostProc="Platformer_EntityPacks_GroundResizeNoRotate",
                configureData={posX=52.5,posY=7.5,w=0.1,h=4,style=1}
            };
            global __ss_all={crate,carrier,crateObstruction};
        )")) return 1;
        stepHostMotion(machine, 100);
        check(fieldFloat(table("crateBody"), &machine, "x", 0) <= 51.451f,
              "platform transport cannot sweep a carried crate through an overhanging thin wall");
        if (!script(R"(
            global shelfBody=shelfPhysics.getBody(shelfPhysics.createBody());
            def.reset();
            def.addBox(1,0.5,0,0,0);
            def.setMass(0);
            shelfBody.appendShapes(def);
            global shelf={
                _hostProc="Platformer_EntityPacks_CraigComputerShelf",
                PhysicsData=shelfPhysics,mainpb=shelfBody
            };
            global controllerBody=controllerPhysics.getBody(controllerPhysics.createBody());
            def.reset();
            def.addBox(6,1,0,0,0);
            def.setMass(0);
            controllerBody.appendShapes(def);
            controllerBody.setPos(-2,-3);
            global controller={
                _hostProc="Platformer_EntityPacks_PlatformController",
                PhysicsData=controllerPhysics,mainpb=controllerBody,collisions=0,
                onEntityCollide=function(who) { if(who==crate) { this.collisions+=1; } }
            };
            crateBody.setPos(-0.8,5);
            crateBody.setVel(0,0);
            crateBody.setRotateVel(0);
            crateBody.setDir(1,0);
            global __ss_all={crate,shelf,controller};
        )")) return 1;
        float tippedAngle = 0;
        for (int i = 0; i < 200; ++i) {
            if (!script("crateBody.applyForce({x=0,y=-0.0003824},crateBody.getPos());")) return 1;
            stepHostMotion(machine, 16);
            tippedAngle = std::max(tippedAngle, std::fabs(fieldFloat(table("crateBody"), &machine, "ang", 0)));
        }
        check(tippedAngle > 0.5f && fieldFloat(table("crateBody"), &machine, "x", 0) < -0.8f &&
              fieldFloat(table("controller"), &machine, "collisions", 0) > 0,
              "an off-center shelf impact tips a crate onto a controller and delivers its real solid collision");
        if (!script(R"(
            global __ss_all={crate};
            crateBody.setPos(100,100);
            crateBody.setVel(0,0);
            crateBody.setDir(1,0);
            crateBody.setRotateVel(0);
            crateBody.applyForce({x=0,y=-0.0004},{x=101,y=100});
        )")) return 1;
        stepHostMotion(machine, 100);
        check(script("assert(crateBody.doesRotationResponse()); assert(crateBody.getRotateVel() < -0.0047);") &&
              fieldFloat(table("crateBody"), &machine, "ang", 0) < -0.4f,
              "off-center forces use crate inertia and expose angular velocity to original scripts");
        if (!script(R"(
            crateBody.setDoesRotationResponse(false);
            crateBody.setRotateVel(0.01);
            crateBody.setDir(1,0);
            crateBody.applyForce({x=0,y=-0.0004},{x=101,y=100});
        )")) return 1;
        stepHostMotion(machine, 100);
        check(near(fieldFloat(table("crateBody"), &machine, "ang", 1), 0) &&
              script("assert(!crateBody.doesRotationResponse());"),
              "rotation-locked bodies ignore torque and angular motion");
        if (!script(R"(
            global cannonBody = platformPhysics.getBody(platformPhysics.createBody());
            def.reset();
            def.addBox(2.0, 3.0, 0.0, 1.5, 0.0);
            cannonBody.appendShapes(def);
            cannonBody.setPos(10.0, 4.0);
            global cannon = {
                _hostProc = "Platformer_EntityPacks_BlockCannon",
                PhysicsData = platformPhysics, mainpb = cannonBody,
                configureData = { posX = -10.0, posY = -40.0 }
            };
            global __ss_all = { player, cannon };
            moverBody.setPos(10.0, 7.6);
            moverBody.setVel(0.0, -0.02);
        )")) return 1;
        check(groundPoly(machine, table("cannon"), corners) && corners.size() == 4 &&
              near(corners[0].first, 9) && near(corners[0].second, 4) && near(corners[2].second, 7),
              "launcher support uses its actual main body and the bottom-anchored box offset");
        stepHostMotion(machine, 25.0f);
        check(near(fieldFloat(mover, &machine, "y", 0), 7.25f) &&
              near(fieldFloat(mover, &machine, "vy", -1), 0) && !g_playerContacts.empty(),
              "a falling player lands on the solid launcher and loses downward velocity");
        if (!script("global __ss_all = { cannon };")) return 1;
        Draw renderer;
        g_draw = &renderer;
        dlist(0).tris.clear();
        drawLevelGrounds(machine);
        check(dlist(0).tris.empty(), "launcher collision boxes do not paint over their sprite");
        g_draw = nullptr;
        auto* bulletPhysics = root("bulletPhysics");
        bindPhysics(&machine, bulletPhysics);
        if (!script(R"(
            global bulletBody = bulletPhysics.getBody(bulletPhysics.createBody());
            def.reset();
            def.addCircle(0.1, 0.0, 0.0);
            def.setIsSensor(true);
            bulletBody.appendShapes(def);
            bulletBody.setVel(0.05, 0.0);
            global bullet = {
                _hostProc = "Platformer_EntityPacks_BlockCannonBullet",
                PhysicsData = bulletPhysics, mainpb = bulletBody, bulletCache_used = true,
                state = { index=1, getState=function() { return this.index; } },
                collisions=0,
                onEntityCollide=function(who) { this.collisions+=1; this.state.index=2; }
            };
            barrier.configureData.posX=1.0;
            global __ss_all = { bullet, barrier };
        )")) return 1;
        stepHostMotion(machine, 100.0f);
        check(fieldFloat(table("bullet"), &machine, "collisions", 0) == 1 &&
              fieldFloat(table("bulletBody"), &machine, "x", 0) >= 0.84f &&
              fieldFloat(table("bulletBody"), &machine, "x", 0) <= 0.91f &&
              near(fieldFloat(table("bulletBody"), &machine, "vx", -1), 0),
              "fast sensor projectiles hit thin terrain and stop when the retail collision changes state");
        const float impactX = fieldFloat(table("bulletBody"), &machine, "x", 0);
        if (!script("bullet.bulletCache_used=false; bulletBody.setVel(0.05, 0.0);")) return 1;
        stepHostMotion(machine, 100.0f);
        check(near(fieldFloat(table("bulletBody"), &machine, "x", 0), impactX) &&
              fieldFloat(table("bullet"), &machine, "collisions", 0) == 1,
              "cached projectiles neither move nor retrigger terrain collisions");
        if (!script("moverBody._hostShapes={}; player.dirPerc=1;")) return 1;
        auto* borderPhysics = root("borderPhysics");
        auto* subjectPhysics = root("subjectPhysics");
        bindPhysics(&machine, borderPhysics);
        bindPhysics(&machine, subjectPhysics);
        const gmVariable savedActive = machine.GetGlobals()->Get(&machine, "__ss_active");
        if (!script(R"(
            global wallPos = { {x=-39.3365,y=-10.979}, {x=0.3,y=-10.979}, {x=-19.51825,y=0.3}, {x=-19.51825,y=-22.257} };
            for(i=0;i<4;i+=1) {
                local b=borderPhysics.getBody(borderPhysics.createBody());
                def.reset();
                local width=39.0365;
                local height=0.6;
                if(i<2) { width=0.6; height=21.957; }
                def.addBox(width,height,0,0,0);
                b.appendShapes(def);
                b.setPos(wallPos[i]);
                b.setCollisionCategory(256);
                b.setCategoriesToCollideWith(-2);
            }
            global border = { _hostProc="Platformer_EntityPacks_Wall", PhysicsData=borderPhysics, configureData={} };
            global subjectBody=subjectPhysics.getBody(subjectPhysics.createBody());
            def.reset();
            def.addCircle(0.25,0,0.2);
            subjectBody.appendShapes(def);
            subjectBody.setCollisionCategory(16);
            subjectBody.setCategoriesToCollideWith(256);
            global subject={ _hostProc="Platformer_EntityPacks_GoombaCritter", mainpb=subjectBody, PhysicsData=subjectPhysics };
            global __ss_active={ wallEntity=border };
            global __ss_all={subject};
        )")) return 1;
        const float cases[][4] = {{-0.6f,-10,0.06f,0}, {-38.4365f,-10,-0.06f,0},
                                 {-20,-0.8f,0,0.06f}, {-20,-21.557f,0,-0.06f}};
        for (const auto& test : cases) {
            auto* subject = table("subjectBody");
            subject->Set(&machine, "x", gmVariable(test[0]));
            subject->Set(&machine, "y", gmVariable(test[1]));
            subject->Set(&machine, "vx", gmVariable(test[2]));
            subject->Set(&machine, "vy", gmVariable(test[3]));
            stepHostMotion(machine, 100);
            float x = 0, y = 0, radius = 0;
            bodyCircle(&machine, subject, x, y, radius);
            check(x - radius >= -39.037f && x + radius <= 0.001f &&
                  y - radius >= -21.958f && y + radius <= 0.001f,
                  "all four retail screen-wall bodies block fast enemy motion at negative screen coordinates");
            check(script(R"(
                local contacts=subjectPhysics.getCollidingEntities();
                assert(contacts.isValid());
                assert(contacts.get()==border);
                assert(subjectPhysics.getCollisionInfo(border).isBodyColliding(subjectBody));
            )"), "screen-edge contacts reach the same collision APIs the retail enemy uses to turn around");
        }
        if (!script("subjectBody.setCollisionCategory(1); subjectBody.setPos(-0.6,-10); subjectBody.setVel(0.06,0);")) return 1;
        stepHostMotion(machine, 25);
        check(fieldFloat(table("subjectBody"), &machine, "x", 0) > 0,
              "screen-wall collision masks let the player cross between screens");
        machine.GetGlobals()->Set(&machine, "__ss_active", savedActive);
        auto* flowerPhysics = root("flowerPhysics");
        bindPhysics(&machine, flowerPhysics);
        if (!script(R"(
            global flowerRoot=flowerPhysics.getBody(flowerPhysics.createBody());
            def.reset();
            def.addCircle(0.5,0,0);
            def.setIsSensor(1);
            flowerRoot.appendShapes(def);
            flowerRoot.setPos(0,-10);
            global flowerHead=flowerPhysics.getBody(flowerPhysics.createBody());
            def.reset();
            def.addCircle(2,0,0);
            flowerHead.appendShapes(def);
            flowerHead.setPos(10,4);
            flowerHead.setCollisionCategory(8);
            global flower={
                _hostProc="Platformer_EntityPacks_MarshmallowTree",
                PhysicsData=flowerPhysics, mainpb=flowerRoot, headpb=flowerHead,
                configureData={posX=0,posY=-10}, radius=2
            };
            global __ss_all={player,flower};
            player.stickyOn=1;
            player.logicalDir={x=1,y=0};
            moverBody.setPos(10,6.25);
            moverBody.setVel(0,0);
            global flowerRay={};
            assert(Physics.raycastOne({x=10,y=8},{x=10,y=3},false,false,flowerRay,null,1,8));
            assert(flowerRay.entity==flower);
        )")) return 1;
        std::vector<std::pair<float, float>> flowerPolygon;
        check(groundPoly(machine, table("flower"), flowerPolygon) && flowerPolygon.size() == 64 &&
              near(flowerPolygon[0].first, 12) && near(flowerPolygon[0].second, 4),
              "flower support uses the live solid head rather than the saved sensor-root position");
        for (int i = 0; i < 8; ++i) stepHostMotion(machine, 16);
        const float flowerWalkX = fieldFloat(mover, &machine, "x", 0);
        check(flowerWalkX > 10.2f && !g_playerContacts.empty() &&
              std::fabs(std::hypot(flowerWalkX - 10, fieldFloat(mover, &machine, "y", 0) - 4) - 2.25f) < 0.02f,
              "right input walks along a sticky flower's curved head without falling through it");
        if (!script("player.logicalDir={x=-1,y=0}; moverBody.setVel(0,0);")) return 1;
        for (int i = 0; i < 8; ++i) stepHostMotion(machine, 16);
        check(fieldFloat(mover, &machine, "x", 0) < flowerWalkX - 0.2f && !g_playerContacts.empty(),
              "reversing input moves left across the flower while retaining sticky contact");
        if (!script(R"(
            player.logicalDir={x=0,y=0};
            player.dirPerc=0;
            player.jumpSpeed=0.0129;
            player.msSinceJump=0;
            player.noPhysicsAfterJumpTime=71;
            player.floatGravity=1;
            moverBody.setPos(11.8,5.35);
            moverBody.setVel(0,0.0129);
        )")) return 1;
        stepHostMotion(machine, 16);
        check(near(fieldFloat(mover, &machine, "vy", 0), 0.0129f) && g_playerContacts.empty(),
              "sticky adhesion preserves retail takeoff velocity on a steep curved surface");
        if (!script(R"(
            player.floatGravity=0;
            moverBody.setPos(11.88,5.41);
            moverBody.setVel(0,0);
        )")) return 1;
        stepHostMotion(machine, 16);
        check(!g_playerContacts.empty() &&
              std::fabs(std::hypot(fieldFloat(mover, &machine, "x", 0) - 10,
                                   fieldFloat(mover, &machine, "y", 0) - 4) - 2.25f) < 0.02f,
              "ordinary sticky contact still snaps to a nearby surface outside an active jump");
        {
            HostGround floorCorner, wallCorner;
            auto* wallConfig = (gmTableObject*)GM_MOBJECT(&machine, table("barrier")->Get(&machine, "configureData").m_value.m_ref);
            const gmVariable savedStyle = wallConfig->Get(&machine, "style");
            wallConfig->Set(&machine, "style", gmVariable(0));
            floorCorner.entity = table("floor");
            floorCorner.polygon = {{-4,-2},{0,-2},{0,0},{-4,0}};
            wallCorner.entity = table("barrier");
            wallCorner.polygon = {{0,-2},{2,-2},{2,4},{0,4}};
            const std::vector<HostGround> corner = {floorCorner, wallCorner};
            if (!script(R"(
                player.logicalDir={x=0,y=1};
                player.dirPerc=1;
                moverBody.setPos(-0.25,0.25);
                moverBody.setVel(0,0);
            )")) return 1;
            keepPlayerOnGround(machine, corner, table("player"), mover, 16);
            check(fieldFloat(mover, &machine, "vy", 0) > 0.001f,
                  "up input transfers from the floor to its adjacent sticky wall without jumping or rolling");
            for (int i = 0; i < 16; ++i) {
                mover->Set(&machine, "y", gmVariable(fieldFloat(mover, &machine, "y", 0) +
                    fieldFloat(mover, &machine, "vy", 0) * 16));
                keepPlayerOnGround(machine, corner, table("player"), mover, 16);
            }
            check(fieldFloat(mover, &machine, "y", 0) > 0.75f &&
                  near(fieldFloat(mover, &machine, "x", 0), -0.25f),
                  "continued sticky input climbs the new wall while remaining attached");
            floorCorner.polygon = {{-4,4},{0,4},{0,6},{-4,6}};
            if (!script("player.logicalDir={x=-1,y=0}; moverBody.setPos(-0.25,3.75); moverBody.setVel(0,0);")) return 1;
            keepPlayerOnGround(machine, {wallCorner, floorCorner}, table("player"), mover, 16);
            check(fieldFloat(mover, &machine, "vx", 0) < -0.001f,
                  "left input transfers from a wall to an adjacent ceiling regardless of terrain order");
            if (!script("player.stickyOn=false; player.logicalDir={x=0,y=1}; moverBody.setPos(-0.25,0.25); moverBody.setVel(0,0);")) return 1;
            keepPlayerOnGround(machine, corner, table("player"), mover, 16);
            check(near(fieldFloat(mover, &machine, "vy", -1), 0), "rolling does not inherit sticky corner acceleration");
            if (!script("player.stickyOn=true; player.msSinceJump=0; player.floatGravity=1; moverBody.setVel(-0.0129,0.006);")) return 1;
            keepPlayerOnGround(machine, corner, table("player"), mover, 16);
            check(near(fieldFloat(mover, &machine, "vx", 0), -0.0129f) &&
                  near(fieldFloat(mover, &machine, "vy", 0), 0.006f),
                  "corner transfers preserve an active jump's outward takeoff velocity");
            if (!script("player.floatGravity=0; player.msSinceJump=1000; player.dirPerc=0;")) return 1;
            wallConfig->Set(&machine, "style", savedStyle);
        }
        auto* swayPhysics = root("swayPhysics");
        bindPhysics(&machine, swayPhysics);
        if (!script(R"(
            global swayRoot=swayPhysics.getBody(swayPhysics.createBody());
            def.reset();
            def.addBox(4,4,0,0,0);
            def.setIsSensor(1);
            swayRoot.appendShapes(def);
            swayRoot.setPos(20,-10);
            global swayHead=swayPhysics.getBody(swayPhysics.createBody());
            def.reset();
            def.addBox(2,2,0,0,0);
            def.addCircle(1,1,0);
            def.addCircle(1,-1,0);
            def.addPolygon({ {x=2,y=0},{x=-2,y=0},{x=-1.28,y=-1.28},{x=0,y=-1.6},{x=1.28,y=-1.28} },5);
            swayHead.appendShapes(def);
            swayHead.setCollisionCategory(8);
            swayHead.setPos(20,10);
            global swayStem=swayPhysics.getBody(swayPhysics.createBody());
            def.reset();
            def.addBox(0.5,20,0,0,0);
            def.setIsSensor(1);
            swayStem.appendShapes(def);
            swayStem.setPos(20,0);
            global swayFlower={
                _hostProc="Platformer_EntityPacks_SwayingTree", configureData={
                    posX=20,posY=-10,minScreenX=0,maxScreenX=0,minScreenY=-1,maxScreenY=0
                },
                PhysicsData=swayPhysics, mainpb=swayRoot, headpb=swayHead, stempb=swayStem, headWidth=4
            };
            swayPhysics._hostOwner=swayFlower;
            global obsoleteHead=swayPhysics.getBody(swayPhysics.createBody());
            def.reset();
            def.addCircle(3,0,0);
            obsoleteHead.appendShapes(def);
            obsoleteHead.setPos(20,10);
            global __ss_all={player,swayFlower};
            player.msSinceJump=1000;
            global swayRay={};
            assert(Physics.raycastOne({x=23,y=10},{x=20,y=10},false,false,swayRay,null,1,8));
            assert(swayRay.entity==swayFlower && swayRay.x>21.99);
            assert(Physics.raycastOne({x=17,y=10},{x=20,y=10},false,false,swayRay,null,1,8));
            assert(swayRay.x<18.01);
            assert(Physics.raycastOne({x=20,y=7},{x=20,y=10},false,false,swayRay,null,1,8));
            assert(swayRay.y>8.39 && swayRay.y<8.41);
            assert(!Physics.raycastOne({x=19,y=0},{x=21,y=0},false,false,swayRay,null,1,8));
        )")) return 1;
        check(entityOccupiesScreen(&machine, table("swayFlower"), 0, 0) &&
              entityOccupiesScreen(&machine, table("swayFlower"), 0, -1) &&
              !entityOccupiesScreen(&machine, table("swayFlower"), 1, 0) &&
              !entityOccupiesScreen(&machine, table("swayFlower"), 0, 1),
              "multi-screen flowers use their inclusive saved extent, not only the sensor root's screen");
        const float supportPoints[][4] = {{22.25f,10,1,0}, {17.75f,10,-1,0},
                                         {20,11.25f,0,1}, {20,8.15f,0,-1}};
        for (const auto& point : supportPoints) {
            PolySep sep;
            check(separateGround(machine, table("swayFlower"), point[0], point[1], 0.25f, sep) &&
                  sep.hit && near(sep.nx, point[2]) && near(sep.ny, point[3]),
                  "swaying flower support retains its box, both circular lobes, and bottom polygon");
        }
        if (!script("moverBody.setPos(22.25,10); moverBody.setVel(-0.002,0);")) return 1;
        stepHostMotion(machine, 16);
        check(!g_playerContacts.empty() && g_playerContacts.front().ground == table("swayFlower") &&
              fieldFloat(mover, &machine, "x", 0) > 22.24f,
              "sticky collision resolves against the outer flower lobe instead of falling through the missing box-only area");
        if (!script(R"(
            swayHead.setPos(24,12);
            swayHead.setDir(1.57079632679);
        )")) return 1;
        PolySep rotatedHead;
        check(separateGround(machine, table("swayFlower"), 24, 14.25f, 0.25f, rotatedHead) &&
              rotatedHead.hit && near(rotatedHead.ny, 1),
              "compound flower support follows the head body's live position and rotation");
        if (!script(R"(
            swayHead.setPos(20,10);
            swayHead.setDir(0);
            global savedMotionShapes=moverBody._hostShapes;
            moverBody._hostShapes={};
            def.reset();
            def.addCircle(3,0,0);
            moverBody.appendShapes(def);
            moverBody.setPos(20,10);
        )")) return 1;
        auto* compoundContacts = root("compoundContacts");
        fillShapeContacts(&machine, moverPhysics, table("swayFlower"), compoundContacts, mover);
        int solidHeadContacts = 0, obsoleteContacts = 0;
        for (int i = 0; i < compoundContacts->Count(); ++i) {
            const gmVariable value = compoundContacts->Get(i);
            auto* contact = (gmTableObject*)GM_MOBJECT(&machine, value.m_value.m_ref);
            if (fieldFloat(contact, &machine, "_otherSensor", 0) == 0 &&
                contact->Get(&machine, "_otherBody").m_value.m_ref == gmVariable(table("swayHead")).m_value.m_ref)
                ++solidHeadContacts;
            if (contact->Get(&machine, "_otherBody").m_value.m_ref == gmVariable(table("obsoleteHead")).m_value.m_ref)
                ++obsoleteContacts;
        }
        check(solidHeadContacts == 4 && obsoleteContacts == 0,
              "retail collision queries preserve all four live head shapes and ignore obsolete flower bodies");
        if (!script("moverBody._hostShapes=savedMotionShapes; moverBody.radius=0.25;")) return 1;
    }

    if (selected("contacts")) {
        if (!script(R"(
            moverBody.setPos(0.0, 0.0);
            moverBody.setDir(0.0);
            def.reset();
            def.addCircle(0.5, 0.0, 0.5);
            moverBody.appendShapes(def);
            def.reset();
            def.addCircle(10.0, 0.0, 0.0);
            def.setIsSensor(1);
            moverBody.appendShapes(def);
        )")) return 1;
        auto* headPhysics = root("headPhysics");
        bindPhysics(&machine, headPhysics);
        if (!script(R"(
            global footBody = headPhysics.getBody(headPhysics.createBody());
            def.reset();
            def.addCircle(0.2, 0.0, 0.2);
            footBody.appendShapes(def);
            def.reset();
            def.addCircle(0.4, 0.3, 1.0);
            footBody.appendShapes(def);
            global feeler = headPhysics.getBody(headPhysics.createBody());
            def.reset();
            def.addCircle(0.1, 0.3, -0.05);
            def.setIsSensor(1);
            feeler.appendShapes(def);
            assert(footBody.getNumShapes() == 2);
            assert(footBody.getShapeObjectID(0) != footBody.getShapeObjectID(1));
            assert(footBody.getShapeObjectID(1) != feeler.getShapeObjectID(0));
            assert(footBody.isContainsShape(footBody.getShapeObjectID(1)));
            assert(!footBody.isContainsShape(feeler.getShapeObjectID(0)));
            assert(!footBody.isContainsShape(-1));
            assert(!Physics.isShapeSensor(footBody.getShapeObjectID(1)));
            assert(Physics.isShapeSensor(feeler.getShapeObjectID(0)));
            global headWall = {
                _hostProc = "Platformer_EntityPacks_GroundResizeNoRotate",
                configureData = { posX = 0.75, posY = 1.0, w = 0.1, h = 2.0, style = 1 }
            };
            global headCI = headPhysics.getCollisionInfo(headWall);
            global headSCI = headCI.getFirstShapeCollisionInfo();
            assert(headSCI.getNumOfMyShapesColliding() == 1);
            assert(headSCI.getMyContactShapeID(0) == footBody.getShapeObjectID(1));
            assert(headSCI.getContactNormal(0).x < -0.9);
            assert(headCI.isBodyColliding(footBody));
            assert(!headCI.isBodyColliding(feeler));
            assert(headCI.isShapeColliding(footBody.getShapeObjectID(1)));
            assert(!headCI.isShapeColliding(footBody.getShapeObjectID(0)));
            assert(!headCI.isShapeColliding(-1));
            global pairCI=headPhysics.getCollisionInfo(player);
            assert(pairCI.isBodyCollidingWithShape(moverBody,footBody.getShapeObjectID(0)));
            assert(!pairCI.isBodyCollidingWithShape(feeler,footBody.getShapeObjectID(0)));
            global headEnemy = {
                _hostProc = "Platformer_EntityPacks_GoombaCritter",
                PhysicsData = headPhysics, mainpb = footBody
            };
            global __ss_all = { headEnemy, headWall };
            global headShape = Physics.getShapeByID(footBody.getShapeObjectID(1));
            headShape.setIsSensor(true);
            assert(headShape.isSensor());
            assert(Physics.isShapeSensor(footBody.getShapeObjectID(1)));
            headShape.setIsSensor(false);
            assert(!Physics.isShapeSensor(footBody.getShapeObjectID(1)));
            local sensorShape=Physics.getShapeByID(feeler.getShapeObjectID(0));
            footBody.setIsShapeSensor(1,true);
            assert(headShape.isSensor() && Physics.isShapeSensor(footBody.getShapeObjectID(1)));
            footBody.setIsShapeSensor(1,false);
            assert(!headShape.isSensor());
            sensorShape.setIsSensor(false);
            assert(!feeler.isSensor());
            sensorShape.setIsSensor(true);
            assert(feeler.isSensor());
            assert(!?Physics.getShapeByID(-1));
            global headEntities = headPhysics.getCollidingEntities();
            assert(headEntities.isValid());
            assert(headEntities.get().configureData.posX == 0.75);
            global floorCI = headPhysics.getCollisionInfo(floor);
            global floorSCI = floorCI.getFirstShapeCollisionInfo();
            assert(floorSCI.getNumOfMyShapesColliding() == 2);
        )")) return 1;
        float x = 0, y = 0, radius = 0;
        check(physicsCircle(&machine, moverPhysics, x, y, radius) &&
              near(y, 0.5f) && near(radius, 0.5f),
              "enemy contacts use the solid circle offset, not a large sensor bound");
        g_playerPhysics = physics;
        g_playerContacts = {{table("floor"), 1.0f, 0.0f, 0.0f, 0.0f}};
        if (!script("global collisionInfo = moverPhysics.getCollisionInfo(floor);")) return 1;
        auto* contact = table("collisionInfo");
        check(contact != nullptr, "enemy collision query returns contact information");
        if (contact) {
            check(near(fieldFloat(contact, &machine, "_nx", -1), 0.0f) &&
                  near(fieldFloat(contact, &machine, "_ny", -1), 1.0f),
                  "enemy collision normals do not reuse player wall contacts");
        }
        if (!script(R"(
            global enemy = {
                _hostProc = "Platformer_EntityPacks_GoombaCritter",
                mainpb = moverBody, PhysicsData = moverPhysics
            };
            global barrier = {
                _hostProc = "Platformer_EntityPacks_GroundResizeNoRotate",
                configureData = { posX = 1.0, posY = 0.0, w = 0.1, h = 10.0, style = 1 }
            };
            global __ss_all = { enemy, floor, barrier };
            moverBody.setVel(0.02, 0.0);
        )")) return 1;
        stepHostMotion(machine, 100.0f);
        check(fieldFloat(mover, &machine, "x", 0) <= 0.451f &&
              near(fieldFloat(mover, &machine, "y", 0), 0.0f),
              "ground enemy feet remain on the floor instead of tunneling through a tall wall");
        auto* shell = root("shell");
        bindMethod(&machine, shell, "getObjectID", gm_getObjectID);
        bindMethod(&machine, table("player"), "getObjectID", gm_getObjectID);
        table("player")->Set(&machine, "Entity", gmVariable(shell));
        mover->Set(&machine, "x", gmVariable(0.0f));
        mover->Set(&machine, "y", gmVariable(10.0f));
        machine.GetGlobals()->Set(&machine, "__ss_all", gmVariable(root("rayEntities")));
        table("rayEntities")->Set(&machine, 0, gmVariable(table("player")));
        if (!script(R"(
            assert(shell.getObjectID() == player.getObjectID());
            global hit = {};
            assert(Physics.raycastOne({ x = -2.0, y = 10.0 }, { x = 2.0, y = 10.0 }, 0, 0, hit, null, null, 1));
            assert(hit.entity.getObjectID() == shell.getObjectID());
        )")) return 1;
        auto* notePhysics = root("notePhysics");
        bindPhysics(&machine, notePhysics);
        if (!script(R"(
            global noteBody = notePhysics.getBody(notePhysics.createBody());
            def.reset();
            def.addCircle(0.1, 0.0, 0.0);
            def.setIsSensor(1);
            noteBody.appendShapes(def);
            noteBody.setPos(0.0, 10.0);
            global note = {
                _hostProc = "Platformer_EntityPacks_HillsTextural",
                PhysicsData = notePhysics, pbnote = noteBody,
                got = 0, accepting = 0,
                onEntityTouch = function(who) { if (this.accepting) { this.got = 1; } }
            };
            global __ss_all = { player, note };
        )")) return 1;
        g_touches.clear();
        mover->Set(&machine, "x", gmVariable(2.0f));
        dispatchPlayerTouches(machine);
        check(g_touches.empty(), "large player sensor envelopes do not start note touches prematurely");
        mover->Set(&machine, "x", gmVariable(0.0f));
        dispatchPlayerTouches(machine);
        check(g_touches.size() == 1, "Hills notes participate in player touch events");
        table("note")->Set(&machine, "accepting", gmVariable(1));
        dispatchPlayerTouches(machine);
        check(fieldFloat(table("note"), &machine, "got", 0) == 1,
              "a note can collect once the player becomes playable without leaving its overlap");
        if (!script(R"(
            global noteCI = notePhysics.getCollisionInfo(player);
            assert(!noteCI.isAllSensors());
            moverBody.setPos(2.0, 10.0);
            noteCI = notePhysics.getCollisionInfo(player);
            assert(noteCI.isAllSensors());
        )")) return 1;
        auto* guitarPhysics = root("guitarPhysics");
        bindPhysics(&machine, guitarPhysics);
        if (!script(R"(
            global guitarPlayerShapes=moverBody._hostShapes;
            global guitarPlayerCategory=moverBody.category;
            global guitarPlayerMask=moverBody.collideWith;
            moverBody._hostShapes={};
            def.reset();
            def.addCircle(0.25,0,0);
            moverBody.appendShapes(def);
            moverBody.setCollisionCategory(1);
            moverBody.setCategoriesToCollideWith(-1);
            def.reset();
            def.addCircle(0.5,0,2);
            global guitarBody=guitarPhysics.getBody(guitarPhysics.createBody());
            guitarBody.appendShapes(def);
            guitarBody.setPos(0,10);
            guitarBody.setCollisionCategory(32);
            guitarBody.setCategoriesToCollideWith(1);
            def.reset();
            def.addBox(0.3,1.0,0,0,0);
            def.setIsSensor(true);
            def.setCollisionCategory(32);
            def.setCategoriesToCollideWith(4);
            global guitarGroundSensor=guitarPhysics.getBody(guitarPhysics.createBody());
            guitarGroundSensor.appendShapes(def);
            guitarGroundSensor.setPos(1.4,10);
            global guitar={
                _hostProc="Platformer_EntityPacks_GoombaCritterGuitar",
                PhysicsData=guitarPhysics, mainpb=guitarBody, hits=0,
                onEntityTouch=function(who) { this.hits+=1; }
            };
            global __ss_all={player,guitar};
            moverBody.setPos(1.4,10);
            global guitarCI=moverPhysics.getCollisionInfo(guitar);
        )")) return 1;
        g_touches.clear();
        dispatchPlayerTouches(machine);
        check(g_touches.empty() && fieldFloat(table("guitar"), &machine, "hits", 0) == 0,
              "a guitar enemy's ground-only feeler cannot deliver lethal player touches");
        check(fieldFloat(table("guitarCI"), &machine, "_hit", 1) == 0,
              "a masked sensor contact cannot be recreated by the collision query's broad-radius fallback");
        mover->Set(&machine, "x", gmVariable(0.0f));
        mover->Set(&machine, "y", gmVariable(12.0f));
        dispatchPlayerTouches(machine);
        check(fieldFloat(table("guitar"), &machine, "hits", 0) == 1,
              "the guitar enemy's actual body still delivers a lethal touch");
        if (!script(R"(
            moverBody.setCategoriesToCollideWith(4);
            global guitarCI=moverPhysics.getCollisionInfo(guitar);
        )")) return 1;
        dispatchPlayerTouches(machine);
        check(g_touches.empty() && fieldFloat(table("guitarCI"), &machine, "_hit", 1) == 0,
              "both participants' collision masks must admit a player/enemy contact");
        if (!script(R"(
            moverBody._hostShapes=guitarPlayerShapes;
            moverBody.category=guitarPlayerCategory;
            moverBody.collideWith=guitarPlayerMask;
            moverBody.setPos(2,10);
        )")) return 1;
        g_touches.clear();
        auto* goalPhysics = root("goalPhysics");
        bindPhysics(&machine, goalPhysics);
        if (!script(R"(
            global goalBody = goalPhysics.getBody(goalPhysics.createBody());
            def.reset();
            def.addBox(1.0, 2.0, 0.0, 1.0, 0.0);
            def.setIsSensor(1);
            goalBody.appendShapes(def);
            goalBody.setPos(3.0, 10.0);
            global goal = {
                _hostProc = "Platformer_EntityPacks_WinThing", mainpb = goalBody,
                PhysicsData = goalPhysics, notifiedWon = 0, events = 0,
                onEntityTouch = function(who) {
                    local ci = this.PhysicsData.getCollisionInfo(player);
                    if (!this.notifiedWon && ci.isBodyColliding(moverBody)) {
                        this.notifiedWon = 1;
                        this.events += 1;
                    }
                }
            };
            global __ss_all = { player, goal };
            moverBody.setPos(4.7, 10.0);
        )")) return 1;
        dispatchPlayerTouches(machine);
        check(fieldFloat(table("goal"), &machine, "events", 0) == 0, "goal bounds do not trigger before the solid player body reaches its sensor");
        mover->Set(&machine, "x", gmVariable(3.0f));
        dispatchPlayerTouches(machine);
        dispatchPlayerTouches(machine);
        check(fieldFloat(table("goal"), &machine, "events", 0) == 1, "goal recognizes the player body on the other side of its sensor contact exactly once");
        if (!script(R"(
            global checkpoint = {
                _hostProc="Platformer_EntityPacks_GameStuff_PlayerCheckpoint",
                mainpb=goalBody, PhysicsData=goalPhysics, entries=0,
                onEntityCollide=function(who) { this.entries+=1; }
            };
            global __ss_all={player,checkpoint};
        )")) return 1;
        g_touches.clear();
        dispatchPlayerTouches(machine);
        dispatchPlayerTouches(machine);
        check(fieldFloat(table("checkpoint"), &machine, "entries", 0) == 1,
              "remaining inside a checkpoint does not repeatedly activate or resnapshot it");
        mover->Set(&machine, "x", gmVariable(6.0f));
        dispatchPlayerTouches(machine);
        mover->Set(&machine, "x", gmVariable(3.0f));
        dispatchPlayerTouches(machine);
        check(fieldFloat(table("checkpoint"), &machine, "entries", 0) == 2,
              "leaving and reentering a checkpoint still activates it again");
        auto* pistonPhysics = root("pistonPhysics");
        bindPhysics(&machine, pistonPhysics);
        if (!script(R"(
            def.reset();
            def.addBox(2.0, 2.0, 0.0, 0.0, 0.0);
            global pistonHousing = pistonPhysics.getBody(pistonPhysics.createBody());
            pistonHousing.appendShapes(def);
            pistonHousing.setPos(0.0, 18.0);
            global pistonHead = pistonPhysics.getBody(pistonPhysics.createBody());
            pistonHead.appendShapes(def);
            pistonHead.setPos(0.0, 10.0);
            global piston = {
                _hostProc="Platformer_EntityPacks_Stomper", PhysicsData=pistonPhysics,
                mainpb=pistonHousing, killerpb=pistonHead, armed=0, hits=0,
                onEntityCollide=function(who) {
                    if (this.armed && this.PhysicsData.getCollisionInfo(who).isBodyColliding(this.killerpb)) {
                        this.hits+=1;
                    }
                }
            };
            global __ss_all = {player,piston};
            shell._hostBehavior=player;
            moverBody.setPos(0.0,10.0);
        )")) return 1;
        g_touches.clear();
        dispatchPlayerTouches(machine);
        check(g_touches.size() == 1 && fieldFloat(table("piston"), &machine, "hits", 0) == 0,
              "an extended piston contacts the player far below its housing without killing during its warning");
        bindMethod(&machine, table("piston"), "getVectorToNormalized", gm_entityVectorToNormalized);
        if (!script(R"(
            local direction=piston.getVectorToNormalized(shell);
            assert(direction.x==0 && direction.y==-1);
        )")) return 1;
        table("piston")->Set(&machine, "armed", gmVariable(1));
        dispatchPlayerTouches(machine);
        check(fieldFloat(table("piston"), &machine, "hits", 0) == 1,
              "persistent contact dispatches collision callbacks when a piston becomes lethal without a new touch");
        mover->Set(&machine, "x", gmVariable(4.0f));
        dispatchPlayerTouches(machine);
        check(g_touches.empty() && fieldFloat(table("piston"), &machine, "hits", 0) == 1,
              "piston contacts stop when the player leaves the actual head geometry");
        if (!script(R"(
            moverBody.setPos(0.0,10.0);
            piston._hostEnabled=0;
        )")) return 1;
        dispatchPlayerTouches(machine);
        check(g_touches.empty() && fieldFloat(table("piston"), &machine, "hits", 0) == 1,
              "disabled hazards cannot touch or kill a player after a screen change");
        if (!script(R"(
            piston._hostEnabled=1;
            pistonHousing.setIsCollidable(false);
            pistonHead.setIsCollidable(false);
            moverBody.setPos(pistonHousing.getPos());
        )")) return 1;
        dispatchPlayerTouches(machine);
        check(g_touches.empty(),
              "a hazard with noncollidable bodies cannot regain contact through the anchor fallback");
        if (!script(R"(
            pistonHead.setIsCollidable(true);
            local retiredShapeID=pistonHead.getShapeObjectID(0);
            pistonPhysics.removeBody(-1);
            assert(pistonPhysics.getNumBodies()==0);
            assert(!pistonHead.isContainsShape(retiredShapeID));
            assert(!?Physics.getShapeByID(retiredShapeID));
            global oldPistonHead=pistonHead;
            def.reset();
            def.addBox(2.0,2.0,0.0,0.0,0.0);
            pistonHead=pistonPhysics.getBody(pistonPhysics.createBody());
            pistonHead.appendShapes(def);
            pistonHead.setPos(20.0,10.0);
            piston.mainpb=pistonHead;
            piston.killerpb=pistonHead;
            local discarded=pistonPhysics.getBody(pistonPhysics.createBody());
            discarded.appendShapes(def);
            discarded.setPos(0.0,10.0);
            pistonPhysics.removeBody(1);
            assert(pistonPhysics.getNumBodies()==1);
            moverBody.setPos(0.0,10.0);
        )")) return 1;
        dispatchPlayerTouches(machine);
        check(g_touches.empty() && fieldFloat(table("piston"), &machine, "hits", 0) == 1,
              "recreated hazards cannot collide through invisible bodies left at their previous positions");
        check(fieldFloat(table("oldPistonHead"), &machine, "collidable", 1) == 0,
              "removed bodies are noncollidable even if a script still retains their handles");
        mover->Set(&machine, "x", gmVariable(20.0f));
        dispatchPlayerTouches(machine);
        check(fieldFloat(table("piston"), &machine, "hits", 0) == 2,
              "removing obsolete bodies preserves the recreated hazard's live lethal contact");
        if (!script(R"(
            shell._hostBehavior = player;
            shell.got = 0;
            player.got = 1;
            player.isGot = function() { return this.got; };
            assert(shell.isGot() == 1);
            shell.got = 0;
            assert(player.isGot() == 0);
        )")) return 1;
        g_touches.clear();
        if (!script(R"(
            moverBody.setPos(0.0, 0.0);
            global __ss_all = { player, floor };
            global ray = {};
            assert(!Physics.raycastOne({x=-0.5,y=0.5}, {x=-0.502,y=0.5}, false, false, ray, null, 1));
            assert(Physics.raycastOne({x=0.0,y=2.0}, {x=0.0,y=-2.0}, false, false, ray, null, 1));
            assert(ray.entity.configureData.posY == -1.0);
            assert(Physics.raycastOne({x=0.0,y=2.0}, {x=0.0,y=-2.0}, false, false, ray, null, 0, 1));
            assert(ray.entity.getObjectID() == shell.getObjectID());
        )")) return 1;
        auto* nearPhysics = root("nearPhysics");
        auto* farPhysics = root("farPhysics");
        auto* sensorPhysics = root("sensorPhysics");
        for (auto* physics : {nearPhysics, farPhysics, sensorPhysics}) bindPhysics(&machine, physics);
        if (!script(R"(
            global nearBody=nearPhysics.getBody(nearPhysics.createBody());
            def.reset();
            def.addBox(1,1,0,0,0);
            def.addCircle(0.25,0,0);
            nearBody.appendShapes(def);
            nearBody.setCollisionCategory(4);
            nearBody.setPos(3,0);
            global nearProp={
                _hostProc="Platformer_EntityPacks_CraigFilingCabinet",
                PhysicsData=nearPhysics, mainpb=nearBody,
                isHangable=function() { return this.hangable; }, hangable=true
            };
            nearPhysics._hostOwner=nearProp;
            global farBody=farPhysics.getBody(farPhysics.createBody());
            def.reset();
            def.addCircle(0.5,0,0);
            farBody.appendShapes(def);
            farBody.setCollisionCategory(8);
            farBody.setPos(6,0);
            global farProp={_hostProc="Platformer_EntityPacks_CraigPlant",PhysicsData=farPhysics,mainpb=farBody};
            farPhysics._hostOwner=farProp;
            global sensorBody=sensorPhysics.getBody(sensorPhysics.createBody());
            def.reset();
            def.addBox(1,1,0,0,0);
            def.setIsSensor(true);
            sensorBody.appendShapes(def);
            sensorBody.setPos(1,0);
            global sensorProp={_hostProc="Platformer_EntityPacks_CraigServers",PhysicsData=sensorPhysics};
            sensorPhysics._hostOwner=sensorProp;
            global __ss_all={farProp,sensorProp,nearProp};
            global rayStart={x=0,y=0};
            global rayEnd={x=10,y=0};
            local it=Physics.raycast(rayStart,rayEnd,false,false,ray);
            assert(it.isValid() && it.get()==nearProp && ray.lambda==0.25);
            it.goToNext();
            assert(it.isValid() && it.get()==farProp);
            it.goToNext();
            assert(!it.isValid());
            assert(!Physics.raycast({x=0,y=5},{x=10,y=5},false,false).isValid());
            assert(Physics.raycast(rayStart,rayEnd,false,true).get()==sensorProp);
            assert(Physics.raycast(rayStart,rayEnd,false,false,null,{nearBody,size=1}).get()==farProp);
            assert(Physics.raycast(rayStart,rayEnd,false,false,null,null,4).get()==farProp);
            assert(Physics.raycast(rayStart,rayEnd,false,false,null,null,0,4).get()==nearProp);
            assert(Physics.raycast({x=3,y=0},rayEnd,false,false).get()==farProp);
            assert(Physics.raycast({x=3,y=0},rayEnd,true,false,ray).get()==nearProp && ray.lambda==0);
            assert(farPhysics.raycast(rayStart,rayEnd,ray) && ray.lambda>0.549 && ray.lambda<0.551);
            assert(farBody.raycast(rayStart,rayEnd,ray) && ray.lambda>0.549 && ray.lambda<0.551);
            assert(!nearPhysics.raycast({x=5,y=0},rayEnd,ray));
            player.radius=0.25;
            player.stickyOn=1;
            player.logicalDir={x=0,y=0};
            player.dirPerc=0;
            player.floatGravity=0;
            moverBody.setPos(3,0.85);
            moverBody.setVel(0,0);
            global __ss_all={player,nearProp};
        )")) return 1;
        stepHostMotion(machine, 16);
        check(near(fieldFloat(mover, &machine, "y", 0), 0.75f) && !g_playerContacts.empty(),
              "Craig solids support sticky players using their actual compound geometry");
        if (!script("nearProp.hangable=false; moverBody.setPos(3,0.85); moverBody.setVel(0,0);")) return 1;
        stepHostMotion(machine, 16);
        check(near(fieldFloat(mover, &machine, "y", 0), 0.85f) && g_playerContacts.empty(),
              "non-hangable Craig solids block without attracting sticky players");
        if (!script("moverBody.setPos(3,0.65); moverBody.setVel(0,-0.001);")) return 1;
        stepHostMotion(machine, 16);
        check(near(fieldFloat(mover, &machine, "y", 0), 0.75f),
              "non-sticky Craig drones remain physically solid");
        if (!script(R"(
            Physics.getShapeByID(nearBody.getShapeObjectID(0)).setIsSensor(true);
            moverBody.setPos(3,0.65);
            moverBody.setVel(0,0);
        )")) return 1;
        stepHostMotion(machine, 16);
        check(near(fieldFloat(mover, &machine, "y", 0), 0.65f) && g_playerContacts.empty(),
              "Craig support follows live standing/knockdown shape sensor changes");
        if (!script(R"(
            Physics.getShapeByID(nearBody.getShapeObjectID(0)).setIsSensor(false);
            local offsetBody=nearPhysics.getBody(nearPhysics.createBody());
            def.reset();
            def.addBox(2.0,0.5,1.0,0.0,0.0);
            offsetBody.appendShapes(def);
            offsetBody.setPos(10,0);
            offsetBody.setDir({x=0,y=1});
            assert(nearPhysics.raycast({x=10,y=-2},{x=10,y=4},ray) && ray.lambda>0.333 && ray.lambda<0.334);
            nearPhysics.removeBody(1);
        )")) return 1;
        if (!script("nearBody.setCategoriesToCollideWith(0); moverBody.setPos(3,0.65); moverBody.setVel(0,0);")) return 1;
        stepHostMotion(machine, 16);
        check(near(fieldFloat(mover, &machine, "y", 0), 0.65f) && g_playerContacts.empty(),
              "Craig support respects the other body's collision mask");
        if (!script(R"(
            nearBody.setCategoriesToCollideWith(-1);
            moverBody.setCategoriesToCollideWith(0);
            moverBody.setPos(3,0.65);
        )")) return 1;
        stepHostMotion(machine, 16);
        check(near(fieldFloat(mover, &machine, "y", 0), 0.65f),
              "Craig support respects the player's collision mask");
        if (!script(R"(
            moverBody.setCategoriesToCollideWith(-1);
            nearProp._hostEnabled=0;
            global __ss_all={nearProp,sensorProp,farProp};
            assert(Physics.raycast(rayStart,rayEnd,false,false).get()==farProp);
            farPhysics.removeBody(-1);
            assert(!Physics.raycast(rayStart,rayEnd,false,false).isValid());
            assert(!farPhysics.raycast(rayStart,rayEnd,ray));
            assert(!farBody.raycast(rayStart,rayEnd,ray));
            global __ss_all={player,sensorProp};
            moverBody.setPos(1,0.25);
            moverBody.setVel(0,0);
        )")) return 1;
        stepHostMotion(machine, 16);
        check(near(fieldFloat(mover, &machine, "y", 0), 0.25f) && g_playerContacts.empty(),
              "sensor-only Craig decorations never become solid support");
        HostGround selfGround;
        if (!script("nearProp._hostEnabled=1; nearBody.setVel(0,0);")) return 1;
        check(groundGeometry(machine, table("nearProp"), selfGround), "Craig self-collision fixture has solid geometry");
        settleMover(machine, {selfGround}, table("nearBody"));
        check(near(fieldFloat(table("nearBody"), &machine, "x", 0), 3) &&
              near(fieldFloat(table("nearBody"), &machine, "y", 0), 0),
              "Craig movers cannot collide with their own support shapes");
    }

    if (selected("contacts")) {
        bindPhysics(&machine, root("catPhysics"));
        bindPhysics(&machine, root("catGuardPhysics"));
        if (!script(R"(
            global catBody=catPhysics.getBody(catPhysics.createBody());
            global catGuardBody=catGuardPhysics.getBody(catGuardPhysics.createBody());
            local def=PHYSICSSHAPECOLLECTIONDEF();
            def.addCircle(0.25,0,0);
            catBody.appendShapes(def);
            def.reset();
            def.addCircle(0.35,0,1);
            catBody.appendShapes(def);
            local feeler=catPhysics.getBody(catPhysics.createBody());
            def.reset();
            def.addCircle(10,0,0);
            def.setIsSensor(true);
            feeler.appendShapes(def);
            def.reset();
            def.addCircle(0.3,0,0);
            catGuardBody.appendShapes(def);
            catGuardBody.setPos(4,1);
            global cat={
                _hostProc="Platformer_EntityPacks_CraigCat",PhysicsData=catPhysics,mainpb=catBody,hits=0,
                onEntityCollide=function(who) { this.hits+=1; }
            };
            global catGuard={
                _hostProc="Platformer_EntityPacks_DoorGuard",PhysicsData=catGuardPhysics,mainpb=catGuardBody,hits=0,
                onEntityCollide=function(who) { assert(who==cat); this.hits+=1; }
            };
            global catFloor={_hostProc="Platformer_EntityPacks_GroundResizeNoRotate",
                configureData={posX=0,posY=-1,w=20,h=2,style=1}};
            global __ss_all={cat,catGuard,catFloor};
        )")) return 1;
        dispatchCraigCatTouches(machine);
        check(fieldFloat(table("catGuard"), &machine, "hits", 0) == 0,
              "cat detection sensors do not bump remote guards");
        if (!script("catGuardBody.setPos(0.5,1);")) return 1;
        dispatchCraigCatTouches(machine);
        check(fieldFloat(table("catGuard"), &machine, "hits", 0) == 1 &&
              fieldFloat(table("cat"), &machine, "hits", 0) == 1,
              "a cat's upper solid shape sends reciprocal collision callbacks without a player");
        if (!script("catGuardBody.setIsSensor(true);")) return 1;
        dispatchCraigCatTouches(machine);
        check(fieldFloat(table("catGuard"), &machine, "hits", 0) == 1,
              "sensor-only guards do not receive solid cat collision callbacks");
        if (!script("catGuardBody.setIsSensor(false); cat._hostEnabled=0;")) return 1;
        dispatchCraigCatTouches(machine);
        check(fieldFloat(table("catGuard"), &machine, "hits", 0) == 1, "inactive cats do not trigger guards");
        if (!script(R"(
            cat._hostEnabled=1;
            catGuardBody.setCategoriesToCollideWith(0);
        )")) return 1;
        dispatchCraigCatTouches(machine);
        check(fieldFloat(table("catGuard"), &machine, "hits", 0) == 1, "cat collisions respect body masks");
        if (!script(R"(
            catGuardBody.setPos(4,1);
            catBody.setPos(0,0.2);
            catBody.setVel(0.001,-0.01);
        )")) return 1;
        stepHostMotion(machine, 16);
        check(fieldFloat(table("catBody"), &machine, "y", -1) >= 0.249f &&
              near(fieldFloat(table("catBody"), &machine, "vy", -1), 0) &&
              fieldFloat(table("catBody"), &machine, "x", 0) > 0,
              "cats settle their solid feet on terrain while preserving forward motion");
    }
    if (selected("input")) {
        g_keyDown.clear();
        g_keyboardDown.clear();
        g_gamepadDown.fill(false);
        hostKey(SDL_SCANCODE_Z, true);
        hostPadButton(SDL_GAMEPAD_BUTTON_WEST, true);
        hostPadButton(SDL_GAMEPAD_BUTTON_WEST, false);
        check(keyDown(keyOf(nullptr, "KEYBOARD_Z")), "controller release preserves a held keyboard rolling button");
        hostKey(SDL_SCANCODE_Z, false);
        hostPadButton(SDL_GAMEPAD_BUTTON_WEST, true);
        hostPadButton(SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, true);
        hostPadButton(SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, false);
        check(keyDown(keyOf(nullptr, "KEYBOARD_Z")) && keyDown(keyOf(nullptr, "JOYSTICK0_BUTTON2")),
              "rolling stays held until every contributing controller button is released");
        hostPadButton(SDL_GAMEPAD_BUTTON_WEST, false);
        check(!keyDown(keyOf(nullptr, "KEYBOARD_Z")) && !keyDown(keyOf(nullptr, "JOYSTICK0_BUTTON2")),
              "rolling ends after the final rolling button is released");
        hostPadButton(SDL_GAMEPAD_BUTTON_NORTH, true);
        check(keyDown(keyOf(nullptr, "JOYSTICK0_TRIANGLE")) &&
              !keyDown(keyOf(nullptr, "KEYBOARD_X")) && !keyDown(keyOf(nullptr, "JOYSTICK0_BUTTON0")),
              "triangle remains an independent menu button without activating jump");
        hostPadButton(SDL_GAMEPAD_BUTTON_SOUTH, true);
        hostPadButton(SDL_GAMEPAD_BUTTON_NORTH, false);
        check(keyDown(keyOf(nullptr, "KEYBOARD_X")) && keyDown(keyOf(nullptr, "JOYSTICK0_BUTTON0")),
              "releasing triangle does not interrupt a held cross jump");
        hostPadButton(SDL_GAMEPAD_BUTTON_NORTH, true);
        hostPadButton(SDL_GAMEPAD_BUTTON_SOUTH, false);
        check(!keyDown(keyOf(nullptr, "KEYBOARD_X")) && !keyDown(keyOf(nullptr, "JOYSTICK0_BUTTON0")),
              "releasing cross ends jump even when triangle remains held");
        hostPadButton(SDL_GAMEPAD_BUTTON_NORTH, false);
    }
    if (selected("processes")) {
        machine.RegisterLibraryFunction("startNewProcessList", gm_startNewProcessList, "GameSystem");
        machine.RegisterLibraryFunction("getProcess", gm_getProcess, "GameSystem");
        machine.RegisterLibraryFunction("setAsPauseProcess", gm_setAsPauseProcess, "GameSystem");
        machine.RegisterLibraryFunction("createEntity", gm_createEntity, "EntityManager");
        machine.RegisterLibraryFunction("deleteAllEntities", gm_deleteAllEntities, "EntityManager");
        check(script(R"(
            global fixtureLinkedEntity = function(e) {
                return {
                    Entity=e, counter=0,
                    constructor=function() {
                        EntityManager.deleteAllEntities();
                        this.Entity.counter+=1;
                        this.Entity["fireAnim"]={frame=1};
                    }
                };
            };
            global linkedEntity = EntityManager.createEntity("fixtureLinkedEntity");
            assert(linkedEntity.counter==1);
            linkedEntity.counter+=2;
            assert(linkedEntity._hostBehavior.counter==3);
            linkedEntity._hostBehavior.animations={ first={frame=0} };
            linkedEntity._hostBehavior.selected="first";
            linkedEntity._hostBehavior.onMusicTrigger=function(step) {
                local anim=this[this.selected];
                anim.frame=step;
                this.fireAnim.frame=step;
            };
            linkedEntity._hostBehavior.first=linkedEntity._hostBehavior.animations.first;
            linkedEntity.onMusicTrigger(7);
            assert(linkedEntity._hostBehavior.first.frame==7);
            assert(linkedEntity._hostBehavior.fireAnim.frame==7);
            linkedEntity._hostBehavior.onMusicTrigger(9);
            assert(linkedEntity["first"].frame==9 && linkedEntity.fireAnim.frame==9);
            global fixtureLookupEntity=function(e) { return {Entity=e,configureData={uid=8001}}; };
            local lookupEntity=EntityManager.createEntity("fixtureLookupEntity");
            local id=lookupEntity.getObjectID();
            assert(EntityManager.getEntity(id).Entity==lookupEntity);
            assert(EntityManager.getEntityFromUID(8001).Entity==lookupEntity);
            assert(EntityManager.isEntityIDValid(id));
            assert(!EntityManager.isEntityIDValid(-1) && !?EntityManager.getEntity(0));
            lookupEntity.tagForDeletion();
            assert(!EntityManager.isEntityIDValid(id) && !?EntityManager.getEntityFromUID(8001));
            local ordinary={counter=10};
            ordinary.counter+=1;
            assert(ordinary.counter==11 && !?ordinary.missing);
            global fixtureDeferredEntity=function(e) {
                return {
                    Entity=e,configureData={},configures=0,
                    configure=function(cd) { this.configureData=cd; this.configures+=1; }
                };
            };
            local deferred=EntityManager.createEntity("fixtureDeferredEntity");
            assert(deferred.configures==0 && !?deferred.configureData.uid);
            deferred.configure({uid=8002,parentEntity=8001});
            assert(deferred.configures==1 && deferred.configureData.parentEntity==8001);
        )"), "entity forwarding survives registry replacement during construction without treating ordinary tables as shells");
        if (!script(R"(
            global fixtureMain = function(p) {
                return { Process=p, keys=0, onKeyPress=function(kc) { this.keys+=1; this.lastKey=kc; } };
            };
            global fixtureOverlay = function(p) {
                return {
                    Process=p, inits=0, updates=0, draws=0, keys=0,
                    init=function() {
                        this.inits+=1;
                        this.Process.setIsStealsInputFocus(1);
                        return this.inits >= 2;
                    },
                    update=function(dt) { this.updates+=1; },
                    postDraw=function() { this.draws+=1; },
                    onKeyPress=function(kc) { this.keys+=1; }
                };
            };
        )")) return 1;
        const gmVariable main = startProcess(machine, "fixtureMain", true);
        const gmVariable overlay = startProcess(machine, "fixtureOverlay", false);
        check(main.m_type == GM_TABLE && overlay.m_type == GM_TABLE, "process fixtures start through the native lifecycle");
        if (main.m_type != GM_TABLE || overlay.m_type != GM_TABLE) return 1;
        auto* panel = (gmTableObject*)GM_MOBJECT(&machine, overlay.m_value.m_ref);
        if (!script(R"(
            local p = __ss_procs.fixtureMain;
            global fixtureProcessFound = GameSystem.getProcess(p.Process.getObjectID()) == p;
            p.Process.slideInPerc=0.5;
            assert(p.slideInPerc==0.5);
            p.slideInPerc=0.25;
            assert(p.Process.slideInPerc==0.25);
        )")) return 1;
        check(fieldFloat(machine.GetGlobals(), &machine, "fixtureProcessFound", 0) != 0,
              "music actions can look up their parent by the numeric process shell ID");
        const gmVariable dt(16.666f);
        stepAdditionalProcesses(machine, main, "init", nullptr, 0);
        stepAdditionalProcesses(machine, main, "update", &dt, 1);
        check(fieldFloat(panel, &machine, "updates", -1) == 0, "unfinished process initialization blocks updates");
        stepAdditionalProcesses(machine, main, "init", nullptr, 0);
        stepAdditionalProcesses(machine, main, "init", nullptr, 0);
        stepAdditionalProcesses(machine, main, "update", &dt, 1);
        stepAdditionalProcesses(machine, main, "postDraw", nullptr, 0);
        const gmVariable shell = panel->Get(&machine, "Process");
        check(fieldFloat(panel, &machine, "inits", 0) == 2 && fieldFloat(panel, &machine, "updates", 0) == 1 &&
              fieldFloat(panel, &machine, "draws", 0) == 1 && shell.m_type == GM_TABLE &&
              fieldFloat((gmTableObject*)GM_MOBJECT(&machine, shell.m_value.m_ref), &machine, "_hostInited", 0) == 1,
              "ready overlay processes initialize once and receive update and drawing callbacks");
        const gmVariable disabled(0);
        callMethod(machine, shell, "setIsEnabled", &disabled, 1, nullptr);
        stepAdditionalProcesses(machine, main, "update", &dt, 1);
        stepAdditionalProcesses(machine, main, "postDraw", nullptr, 0);
        check(fieldFloat(panel, &machine, "updates", 0) == 1 && fieldFloat(panel, &machine, "draws", 0) == 1,
              "disabled processes do not update or draw through their native shells");
        const gmVariable enabled(1);
        callMethod(machine, shell, "setIsEnabled", &enabled, 1, nullptr);
        gmMachine* previousMachine = g_machine;
        g_machine = &machine;
        Draw panelRenderer;
        Draw* previousDraw = g_draw;
        g_draw = &panelRenderer;
        const gmVariable cachedDraw = makeDrawList(&machine, true);
        const gmVariable panelDraw = makeDrawList(&machine, false);
        machine.GetGlobals()->Set(&machine, "fixtureCachedDraw", cachedDraw);
        machine.GetGlobals()->Set(&machine, "fixturePanelDraw", panelDraw);
        auto* cachedList = (gmTableObject*)GM_MOBJECT(&machine, cachedDraw.m_value.m_ref);
        auto* panelList = (gmTableObject*)GM_MOBJECT(&machine, panelDraw.m_value.m_ref);
        listOf(cachedList).mats.back().tz = 3;
        emitQuad(cachedList, 0, 0, 1, 1);
        listOf(panelList).mats.back().tx = 5;
        listOf(panelList).mats.back().tz = -2;
        if (!script(R"(
            __ss_procs.fixtureOverlay.postDraw=function() {
                fixturePanelDraw.callDrawList(fixtureCachedDraw);
            };
        )")) return 1;
        stepAdditionalProcesses(machine, main, "postDraw", nullptr, 0);
        stepAdditionalProcesses(machine, main, "postDraw", nullptr, 0);
        const auto triangles = drawListTriangles(drawListIndex(panelList));
        check(triangles.size() == 4 && near(triangles[0].v[0].x, 5) && near(triangles[0].z, 1) &&
              triangles[0].processLayer > 0 && listOf(cachedList).tris.size() == 2,
              "modal panels replay cached graphics with parent depth above gameplay on every frame");
        g_draw = previousDraw;
        dispatchProcessKey("KEYBOARD_ENTER", true);
        g_machine = previousMachine;
        check(fieldFloat(panel, &machine, "keys", 0) == 1 &&
              fieldFloat((gmTableObject*)GM_MOBJECT(&machine, main.m_value.m_ref), &machine, "keys", -1) == 0,
              "modal results input does not reach the underlying gameplay process");
        if (!script(R"(
            global fixturePauseCleanups=0;
            __ss_procs.fixtureOverlay.destructor=function() { global fixturePauseCleanups; fixturePauseCleanups+=1; };
            GameSystem.setAsPauseProcess(true,__ss_procs.fixtureOverlay.Process);
        )")) return 1;
        check(!processCanUpdate(&machine, main) && processCanUpdate(&machine, overlay),
              "a native pause process suspends lower processes without suspending its own UI");
        callMethod(machine, shell, "terminate", nullptr, 0, nullptr);
        pruneTerminatedProcesses(machine);
        pruneTerminatedProcesses(machine);
        check(pauseProcessIndex(&machine) < 0 &&
              fieldFloat(machine.GetGlobals(), &machine, "fixturePauseCleanups", 0) == 1,
              "terminating a pause process runs its retail cleanup exactly once and restores lower processes");
        const gmVariable registry = machine.GetGlobals()->Get(&machine, "__ss_procs");
        check(g_processStack.size() == 1 &&
              ((gmTableObject*)GM_MOBJECT(&machine, registry.m_value.m_ref))->Get(&machine, "fixtureOverlay").m_type == GM_NULL,
              "terminating an overlay removes it from scheduling and process lookup");
        g_machine = &machine;
        hostKey(SDL_SCANCODE_RETURN, true);
        hostKey(SDL_SCANCODE_RETURN, true);
        hostKey(SDL_SCANCODE_RETURN, false);
        hostPadButton(SDL_GAMEPAD_BUTTON_SOUTH, true);
        hostPadButton(SDL_GAMEPAD_BUTTON_SOUTH, true);
        hostPadButton(SDL_GAMEPAD_BUTTON_SOUTH, false);
        g_machine = previousMachine;
        check(fieldFloat((gmTableObject*)GM_MOBJECT(&machine, main.m_value.m_ref), &machine, "keys", -1) == 2,
              "keyboard and controller confirmation each dispatch once despite aliases, repeats, and duplicate device events");
        g_machine = &machine;
        hostPadButton(SDL_GAMEPAD_BUTTON_NORTH, true);
        hostPadButton(SDL_GAMEPAD_BUTTON_NORTH, false);
        g_machine = previousMachine;
        auto* menu = (gmTableObject*)GM_MOBJECT(&machine, main.m_value.m_ref);
        check(fieldFloat(menu, &machine, "keys", -1) == 3 &&
              fieldFloat(menu, &machine, "lastKey", -1) == keyOf(&machine, "JOYSTICK0_TRIANGLE"),
              "triangle sends its own menu action once without also sending cross confirmation");
        startProcess(machine, "fixtureOverlay", false);
        if (!script(R"(
            global changingPanel = __ss_procs.fixtureOverlay;
            GameSystem.setAsPauseProcess(true,changingPanel.Process);
            changingPanel.destructor=function() { global fixturePauseCleanups; fixturePauseCleanups+=1; };
            changingPanel.onKeyPress=function(kc) { GameSystem.startNewProcessList("fixtureMain"); };
        )")) return 1;
        g_machine = &machine;
        dispatchProcessKey("KEYBOARD_ENTER", true);
        g_machine = previousMachine;
        const gmVariable next = machine.GetGlobals()->Get(&machine, "__ss_active");
        check(next.m_type == GM_TABLE && next.m_value.m_ref != main.m_value.m_ref && g_processStack.size() == 1,
              "a continuation can replace the process stack safely during input dispatch");
        check(pauseProcessIndex(&machine) < 0 &&
              fieldFloat(machine.GetGlobals(), &machine, "fixturePauseCleanups", 0) == 2,
              "replacing the process stack also releases the old pause process exactly once");
        g_processStack.clear();
        rootProcessStack(machine);
    }
    g_playerContacts.clear();
    g_playerPhysics = nullptr;
    std::fprintf(stdout, "host selftests: %s (%d failures)\n", only ? only : "all", failures);
    return failures ? 1 : 0;
}

std::string findPsarc(const std::string& given) {
    if (!given.empty()) return given;
    const char* candidates[] = {
        "gamedata/NPUA80543/USRDIR/game_data.psarc",
        "../gamedata/NPUA80543/USRDIR/game_data.psarc",
        "game_data.psarc",
    };
    for (const char* c : candidates) {
        std::ifstream in(c, std::ios::binary);
        if (in) return c;
    }
    return candidates[0];
}

void checkCampaignGameplay(gmMachine& machine, int frame, int& failures) {
    const int elapsed = frame;
    // Stay on screen fifteen for another musical cycle before the gameplay checks.
    if (frame > 300) frame -= 140;
    else if (frame > 160) frame = 150;
    auto check = [&](bool ok, const char* message) {
        if (!ok) {
            std::fprintf(stderr, "FAIL: %s\n", message);
            ++failures;
        }
    };
    if (elapsed >= 305 && elapsed <= 315) {
        hostKey(SDL_SCANCODE_LEFT, false);
        hostKey(SDL_SCANCODE_DOWN, true);
        if (elapsed == 305) {
            const int errors = machine.ExecuteString(R"(
                local p=__ss_campaignMain.player;
                local ceiling;
                local wall;
                foreach (e in __ss_all) {
                    if (!?e.configureData || !?e.configureData.w) { continue; }
                    if (MATH_ABS(e.configureData.posX+126.88)<0.01 &&
                        MATH_ABS(e.configureData.posY+64.965)<0.01) { ceiling=e.configureData; }
                    if (MATH_ABS(e.configureData.posX+125.66)<0.01 &&
                        MATH_ABS(e.configureData.posY+69.128)<0.01) { wall=e.configureData; }
                }
                global __ss_cornerWallX=wall.posX-wall.w/2;
                global __ss_cornerStartY=ceiling.posY-ceiling.h/2-p.radius;
                p.stopHanging();
                p.stickyOn=true;
                p.msSinceJump=1000;
                p.floatGravity=false;
                p.mainpb.setPos(__ss_cornerWallX-p.radius,__ss_cornerStartY);
                p.mainpb.setVel(0,0);
            )", nullptr, true, "campaign-selftest.gm");
            stepPlayCamera(machine, 0);
            stepHostMotion(machine, 0.001f);
            check(errors == 0, "the real tutorial player reaches the saved ceiling-to-wall sticky corner");
        }
        if (elapsed == 315) {
            const int errors = machine.ExecuteString(R"(
                local p=__ss_campaignMain.player;
                global __ss_cornerTransferred=p.stickyOn && p.state.getState()==p.HANG_STATEID &&
                    p.mainpb.getPos().y<__ss_cornerStartY-0.5 &&
                    MATH_ABS(p.mainpb.getPos().x-(__ss_cornerWallX-p.radius))<0.03;
                GameSystem.trace("tutorial sticky corner: start ",__ss_cornerStartY," pos ",
                    p.mainpb.getPos().x," ",p.mainpb.getPos().y," state ",p.state.getState(),
                    " wall ",__ss_cornerWallX," input ",p.logicalDir.x," ",p.logicalDir.y);
            )", nullptr, true, "campaign-selftest.gm");
            check(errors == 0 && fieldFloat(machine.GetGlobals(), &machine, "__ss_cornerTransferred", 0) != 0,
                  "holding down transfers the real tutorial player onto the adjacent wall without jumping or rolling");
            hostKey(SDL_SCANCODE_DOWN, false);
        }
        return;
    }
    if (elapsed == 316) {
        const int errors = machine.ExecuteString(R"(
            local p=__ss_campaignMain.player;
            p.stopHanging();
            p.mainpb.setPos(-118,-68.32-p.radius);
            p.mainpb.setVel(0,0);
        )", nullptr, true, "campaign-selftest.gm");
        stepPlayCamera(machine, 0);
        stepHostMotion(machine, 0.001f);
        check(errors == 0, "the sticky transfer fixture returns to the original walking corridor");
    }
    if (elapsed >= 125 && elapsed <= 240) {
        static bool extended[2]{};
        std::vector<gmVariable> stompers;
        collectEntitiesByType(&machine, "Platformer_EntityPacks_Stomper", stompers);
        for (const gmVariable& value : stompers) {
            auto* stomper = (gmTableObject*)GM_MOBJECT(&machine, value.m_value.m_ref);
            const gmVariable config = stomper->Get(&machine, "configureData");
            if (config.m_type != GM_TABLE) continue;
            const int uid = (int)fieldFloat((gmTableObject*)GM_MOBJECT(&machine, config.m_value.m_ref), &machine, "uid", 0);
            const int index = uid == 3246 ? 0 : uid == 3520 ? 1 : -1;
            if (index < 0) continue;
            const gmVariable housing = stomper->Get(&machine, "mainpb");
            const gmVariable piston = stomper->Get(&machine, "killerpb");
            if (housing.m_type != GM_TABLE || piston.m_type != GM_TABLE) continue;
            auto* killerBody = (gmTableObject*)GM_MOBJECT(&machine, piston.m_value.m_ref);
            const float bottom = fieldFloat(killerBody, &machine, "y", 0) - fieldFloat(stomper, &machine, "killerHeight", 0) / 2;
            extended[index] = extended[index] ||
                (fieldFloat(stomper, &machine, "perc", 0) > 0.9f && std::fabs(bottom + 71.98f) < 0.03f);
        }
        if (elapsed == 240)
            check(extended[0] && extended[1], "both retail pistons extend toward the floor on their alternating music steps");
    }
    if (frame == 20) {
        machine.GetGlobals()->Set(&machine, "__ss_campaignMain", levelMain(&machine));
        const int errors = machine.ExecuteString(R"(
            local m = __ss_campaignMain;
            global __ss_campaignMusicClock = m.stepForever > 0 &&
                GameSystem.getProcess(m.stepAct.parentProcessID) == m;
            global __ss_campaignCannonSize = 0;
            global __ss_campaignNotePitches = 0;
            foreach (e in __ss_all) {
                if (!?e.configureData) { continue; }
                if (e.configureData.uid == 3251) {
                    __ss_campaignCannonSize = MATH_ABS(e.width - 2.43978) < 0.01 &&
                        MATH_ABS(e.height - 2.92774) < 0.01;
                }
                if (e.configureData.uid == 2971 && e.getNote() == 60) { __ss_campaignNotePitches += 1; }
                if (e.configureData.uid == 2974 && e.getNote() == 62) { __ss_campaignNotePitches += 1; }
                if (e.configureData.uid == 3043 && e.getNote() == 65) { __ss_campaignNotePitches += 1; }
            }
        )", nullptr, true, "campaign-selftest.gm");
        check(errors == 0 && fieldFloat(machine.GetGlobals(), &machine, "__ss_campaignMusicClock", 0) != 0,
              "the retail music clock advances and resolves its parent process");
        check(errors == 0 && fieldFloat(machine.GetGlobals(), &machine, "__ss_campaignCannonSize", 0) != 0,
              "the retail launcher uses the reference source-pixel dimensions instead of an inflated sprite");
        check(errors == 0 && fieldFloat(machine.GetGlobals(), &machine, "__ss_campaignNotePitches", 0) == 3,
              "real tutorial melody notes at different heights resolve to C, D, and F through their retail getNote methods");
        bool found = false;
        auto* all = entityAllTable(&machine);
        for (int i = 0; all && i < all->Count() && !found; ++i) {
            const gmVariable value = all->Get(i);
            if (value.m_type != GM_TABLE) continue;
            auto* note = (gmTableObject*)GM_MOBJECT(&machine, value.m_value.m_ref);
            const gmVariable config = note->Get(&machine, "configureData");
            if (config.m_type != GM_TABLE ||
                fieldFloat((gmTableObject*)GM_MOBJECT(&machine, config.m_value.m_ref), &machine, "uid", 0) != 2974) continue;
            machine.GetGlobals()->Set(&machine, "__ss_campaignScreenEightNote", value);
            const int noteErrors = machine.ExecuteString(R"(
                local n=__ss_campaignScreenEightNote;
                n.draw();
                global __ss_campaignNoteIdle=!n.graphic.isPulsing();
            )", nullptr, true, "campaign-selftest.gm");
            const gmVariable list = note->Get(&machine, "drawList");
            check(noteErrors == 0 && fieldFloat(machine.GetGlobals(), &machine, "__ss_campaignNoteIdle", 0) != 0 &&
                  list.m_type == GM_TABLE && listOf((gmTableObject*)GM_MOBJECT(&machine, list.m_value.m_ref)).tris.size() == 2,
                  "screen-eight notes draw only their original full-sized texture before collection, without tiny idle explosions");
            const int pulseErrors = machine.ExecuteString(R"(
                local n=__ss_campaignScreenEightNote;
                n.graphic.start();
                n.graphic.update(100.0);
                n.draw();
            )", nullptr, true, "campaign-selftest.gm");
            auto& drawn = listOf((gmTableObject*)GM_MOBJECT(&machine, list.m_value.m_ref));
            check(pulseErrors == 0 && drawn.tris.size() == 4 &&
                  std::fabs(drawn.tris[0].v[1].x - drawn.tris[0].v[0].x) > 3.0f,
                  "a triggered retail melody-note effect expands to its configured size instead of its tiny idle size");
            machine.ExecuteString("__ss_campaignScreenEightNote.graphic.reset();", nullptr, true, "campaign-selftest.gm");
            found = true;
        }
        check(found, "tutorial screen eight contains the reported melody-note fixture");
    }
    if (frame == 700) {
        machine.GetGlobals()->Set(&machine, "__ss_campaignMain", levelMain(&machine));
        const int errors = machine.ExecuteString(R"(
            local results = GameSystem.getProcess("Platformer_WinScreenProcess");
            global __ss_campaignResults = ?results && results.isInited() && results.canExit &&
                results.notesCollected > 0 &&
                results.currentNoteNumber == __ss_campaignMain.getNumNotePlantsGot() &&
                results.notesTotal == __ss_campaignMain.getNumNotePlants() &&
                results.acceptButton.isVisible() && !results.acceptButton.isDisabled();
            GameSystem.trace("campaign results: ready ", __ss_campaignResults);
            if (?results) {
                GameSystem.trace("campaign counter: collected ", results.notesCollected,
                    " counted ", results.currentNoteNumber, " total ", results.notesTotal,
                    " exit ", results.canExit, " inited ", results.isInited());
            }
            global __ss_campaignSaveFinished =
                GAMEUPDATEDATA.saveState.getState() == GAMEUPDATEDATA.SAVESTATE_READY &&
                GAMEUPDATEDATA.saveDrawState.getState() == GAMEUPDATEDATA.SAVEDRAWSTATE_NOTDRAWING &&
                !?GAMEUPDATEDATA.saveCallback;
        )", nullptr, true, "campaign-selftest.gm");
        check(errors == 0 && fieldFloat(machine.GetGlobals(), &machine, "__ss_campaignResults", 0) != 0,
              "retail results screen finishes counting notes and enables continuation");
        check(errors == 0 && fieldFloat(machine.GetGlobals(), &machine, "__ss_campaignSaveFinished", 0) != 0 &&
              g_saveResult == 0 && g_saveRequests.empty(),
              "goal saving returns to ready and dismisses the disk icon before results");
        const auto saved = readSave("save.json");
        size_t at = 0;
        const gmVariable profile = saved ? parseJsonValue(&machine, saved->c_str(), at) : gmVariable(GM_NULL, 0);
        machine.GetGlobals()->Set(&machine, "__ss_campaignSavedProfile", profile);
        const int saveErrors = machine.ExecuteString(R"(
            global __ss_campaignProgressSaved = ?__ss_campaignSavedProfile &&
                __ss_campaignSavedProfile.campaign.asides.Tutorials.campaignTutorial.stats.totalPlayTime > 0;
        )", nullptr, true, "campaign-selftest.gm");
        check(saveErrors == 0 && fieldFloat(machine.GetGlobals(), &machine, "__ss_campaignProgressSaved", 0) != 0,
              "tutorial goal persists run statistics in the isolated disk-backed profile");
    }
    if (frame == 710 || frame == 711) hostKey(SDL_SCANCODE_RETURN, frame == 710);
    if (frame == 780) {
        const gmVariable procs = machine.GetGlobals()->Get(&machine, "__ss_procs");
        auto* registry = procs.m_type == GM_TABLE ? (gmTableObject*)GM_MOBJECT(&machine, procs.m_value.m_ref) : nullptr;
        check(registry && registry->Get(&machine, "Platformer_WinScreenProcess").m_type == GM_NULL &&
              (registry->Get(&machine, "Platformer_MenuLauncher").m_type == GM_TABLE ||
               registry->Get(&machine, "Platformer_MainMenu5").m_type == GM_TABLE),
              "accepting retail results leaves the completed level for the continuation process");
    }
    if (frame == 440 || frame == 480) {
        const gmVariable main = machine.GetGlobals()->Get(&machine, "__ss_campaignMain");
        auto* level = (gmTableObject*)GM_MOBJECT(&machine, main.m_value.m_ref);
        const gmVariable player = level->Get(&machine, "player");
        auto* behavior = behaviorForEntityShell(&machine, (gmTableObject*)GM_MOBJECT(&machine, player.m_value.m_ref));
        const gmVariable entity = behavior->Get(&machine, "Entity");
        auto* shell = (gmTableObject*)GM_MOBJECT(&machine, entity.m_value.m_ref);
        check(fieldFloat(shell, &machine, "_hostInvisible", 0) != 0,
              "retail goal completion keeps the player hidden instead of the spawn fallback revealing it again");
    }
    if (frame > 440) return;
    static int notesPlayedBeforeCollection = 0;
    if (frame == 310) notesPlayedBeforeCollection = g_noteMusicPlays;
    if (frame == 420) {
        const int errors = machine.ExecuteString(R"(
            local n = __ss_campaignNote;
            local m = __ss_campaignMain;
            global __ss_campaignNoteSounds = n.got && n.getAudibilityPerc() > 0 &&
                ?m.getCurrentScreen().musicTriggerEntities[n.getObjectID()] && ?n.voiceID;
            local sampleInfo = n.instrument.getSampleInfo(n.getNote());
            global __ss_campaignNoteSample = sampleInfo.sound;
        )", nullptr, true, "campaign-selftest.gm");
        const gmVariable sound = machine.GetGlobals()->Get(&machine, "__ss_campaignNoteSample");
        const auto sample = g_samples.find(sound.m_type == GM_STRING ?
            ((gmStringObject*)GM_MOBJECT(&machine, sound.m_value.m_ref))->GetString() : "");
        check(errors == 0 && fieldFloat(machine.GetGlobals(), &machine, "__ss_campaignNoteSounds", 0) != 0 &&
              sample != g_samples.end() &&
              std::any_of(sample->second.mono.begin(), sample->second.mono.end(), [](float value) { return std::fabs(value) > 0.001f; }),
              "a collected retail note selects and decodes audible instrument PCM");
        std::fprintf(stdout, "campaign music: collected-note sample starts %d\n", g_noteMusicPlays - notesPlayedBeforeCollection);
        check(g_noteMusicPlays > notesPlayedBeforeCollection, "collected retail notes play samples on the shared music clock");
        const gmVariable mainValue = levelMain(&machine);
        auto* main = (gmTableObject*)GM_MOBJECT(&machine, mainValue.m_value.m_ref);
        const gmVariable note = machine.GetGlobals()->Get(&machine, "__ss_campaignNote");
        const gmVariable action = main->Get(&machine, "stepAct");
        const gmVariable savedX = main->Get(&machine, "currentScreenX");
        const int savedStep = g_seqStep;
        gmVariable playStep;
        callMethod(machine, note, "getPlayStep", nullptr, 0, &playStep);
        const char* counters[] = {"step40", "step80", "step100", "stepForever"};
        gmVariable savedCounters[4];
        for (int i = 0; i < 4; ++i) savedCounters[i] = main->Get(&machine, counters[i]);
        for (int distance = 1; distance <= 3; ++distance) {
            main->Set(&machine, "currentScreenX", gmVariable(savedX.m_value.m_int + distance));
            g_seqStep = playStep.m_type == GM_FLOAT ? (int)playStep.m_value.m_float : playStep.m_value.m_int;
            const int before = g_noteMusicPlays;
            const bool ran = !failed(callMethod(machine, action, "execute", nullptr, 0, nullptr));
            gmVariable audibility;
            callMethod(machine, note, "getAudibilityPerc", nullptr, 0, &audibility);
            std::fprintf(stdout, "retail note range: distance %d audibility %.3f plays %d\n",
                         distance, audibility.m_value.m_float, g_noteMusicPlays - before);
            check(ran && (distance <= 2 ? g_noteMusicPlays > before : g_noteMusicPlays == before),
                  "the shared retail music clock retriggers collected notes on nearby screens but not beyond their range");
        }
        main->Set(&machine, "currentScreenX", savedX);
        for (int i = 0; i < 4; ++i) main->Set(&machine, counters[i], savedCounters[i]);
        g_seqStep = savedStep;
    }
    if (frame == 0) {
        machine.GetGlobals()->Set(&machine, "__ss_campaignMain", levelMain(&machine));
        const int errors = machine.ExecuteString(R"(
            local m = __ss_campaignMain;
            GameSystem.trace("campaign palette: current ", m.getCurrentScreenX(), " ", m.getCurrentScreenY(),
                " saved ", m.getScreenData(-13,-4).colourSchemeID,
                " camera ", m.camera.axis[0].targetScreen, " ", m.camera.axis[1].targetScreen);
        )", nullptr, true, "campaign-selftest.gm");
        check(errors == 0 && g_colourScheme == 150, "tutorial starts with its saved gold palette");
    }
    gmTableObject* all = entityAllTable(&machine);
    if (!all) return;
    if (frame == 65) {
        bool found = false;
        for (int i = 0; i < all->Count() && !found; ++i) {
            const gmVariable value = all->Get(i);
            if (value.m_type != GM_TABLE) continue;
            auto* enemy = (gmTableObject*)GM_MOBJECT(&machine, value.m_value.m_ref);
            const gmVariable type = enemy->Get(&machine, "_hostProc");
            if (type.m_type != GM_STRING ||
                !ridesGround(((gmStringObject*)GM_MOBJECT(&machine, type.m_value.m_ref))->GetString())) continue;
            int sx = 0, sy = 0;
            entityScreenFromConfigure(enemy, &machine, sx, sy);
            if (sx != -11 || sy != -4) continue;
            const gmVariable primary = enemy->Get(&machine, "mainpb");
            if (primary.m_type != GM_TABLE) continue;
            auto* body = (gmTableObject*)GM_MOBJECT(&machine, primary.m_value.m_ref);
            float x = 0, y = 0, radius = 0;
            bodyCircle(&machine, body, x, y, radius);
            body->Set(&machine, "x", gmVariable(-10 * 39.0365f - radius - 0.01f));
            machine.GetGlobals()->Set(&machine, "__ss_campaignEdgeEnemy", value);
            found = true;
        }
        check(found, "tutorial screen three contains its red ground enemy");
    }
    if (frame == 80) {
        const int errors = machine.ExecuteString(R"(
            local e=__ss_campaignEdgeEnemy;
            global __ss_campaignEdgeWaiting=e.waitingToSwitchUp || e.dirSign<0;
            if (e.waitingToSwitchUp) {
                foreach(index and value in e.switchUpQuantizeSteps) {
                    if(value==1) {
                        e.onMusicTrigger(index*2,0,0,0);
                        break;
                    }
                }
            }
        )", nullptr, true, "campaign-selftest.gm");
        check(errors == 0 && fieldFloat(machine.GetGlobals(), &machine, "__ss_campaignEdgeWaiting", 0) != 0,
              "the retail enemy requests its music-quantized turnaround on contact with Main's screen wall");
    }
    if (frame == 90) {
        const gmVariable value = machine.GetGlobals()->Get(&machine, "__ss_campaignEdgeEnemy");
        if (value.m_type == GM_TABLE) {
            auto* enemy = (gmTableObject*)GM_MOBJECT(&machine, value.m_value.m_ref);
            const gmVariable primary = enemy->Get(&machine, "mainpb");
            auto* body = (gmTableObject*)GM_MOBJECT(&machine, primary.m_value.m_ref);
            float x = 0, y = 0, radius = 0;
            bodyCircle(&machine, body, x, y, radius);
            std::fprintf(stdout, "campaign screen edge: x %.3f radius %.3f velocity %.5f\n",
                         x, radius, fieldFloat(body, &machine, "vx", 0));
            check(x + radius <= -10 * 39.0365f + 0.02f &&
                  fieldFloat(body, &machine, "vx", 0) < -0.0001f,
                  "the first red enemy stays on screen three and turns away from its right boundary");
        }
    }
    if (frame == 95) {
        const int errors = machine.ExecuteString(R"(
            local e=__ss_campaignEdgeEnemy;
            local p=__ss_campaignMain.player;
            global __ss_thirdOldBody=e.mainpb;
            global __ss_thirdDeaths=p.numDeaths;
            e.mainpb.setPos(-412,-85.324);
            p.mainpb.setPos(e.mainpb.getPos()+vector2D(0,e.radius*0.75));
        )", nullptr, true, "campaign-selftest.gm");
        stepPlayCamera(machine, 0);
        const int resetErrors = machine.ExecuteString(R"(
            local e=__ss_campaignEdgeEnemy;
            for (i=0;i<3;i+=1) { e.reset(); }
            global __ss_thirdBodies=e.PhysicsData.getNumBodies();
            global __ss_thirdOldRetired=__ss_thirdOldBody.collidable==0;
            GameSystem.trace("third-screen reset: editable ",e.isEditable()," flag ",e.editable,
                " bodies ",__ss_thirdBodies,
                " player ",__ss_campaignMain.player.mainpb.getPos().x,
                " visible enemy ",e.mainpb.getPos().x);
        )", nullptr, true, "campaign-selftest.gm");
        check(errors == 0 && resetErrors == 0 &&
              fieldFloat(machine.GetGlobals(), &machine, "__ss_thirdBodies", 0) == 3 &&
              fieldFloat(machine.GetGlobals(), &machine, "__ss_thirdOldRetired", 0) != 0,
              "real third-screen enemy resets retire previous bodies instead of accumulating invisible lethal copies");
        dispatchPlayerTouches(machine);
        const int survivalErrors = machine.ExecuteString(R"(
            local m=__ss_campaignMain;
            global __ss_thirdOldPositionSafe=!m.player.isDead() && m.player.numDeaths==__ss_thirdDeaths;
            if (m.player.isDead()) {
                m.respawnPlayer();
                m.player.finishRespawning();
            }
        )", nullptr, true, "campaign-selftest.gm");
        check(survivalErrors == 0 &&
              fieldFloat(machine.GetGlobals(), &machine, "__ss_thirdOldPositionSafe", 0) != 0,
              "the third-screen guitar enemy cannot kill at an old body position far from its visible body");
    }
    if (frame == 100) {
        const int errors = machine.ExecuteString(R"(
            local m=__ss_campaignMain;
            global __ss_guitarEnemy=null;
            foreach(e in __ss_all) {
                if (?e.configureData && e.configureData.uid==2870) { __ss_guitarEnemy=e; }
            }
            local e=__ss_guitarEnemy;
            local p=m.player;
            global __ss_guitarDeaths=p.numDeaths;
            local up=e.mainpb.getDir().getLeftNormal();
            p.mainpb.setPos(e.sensorpb.getPos()+up*(e.groundSensorHeight/2+p.radius-0.01));
            GameSystem.trace("guitar feeler probe: player ",p.mainpb.getPos().x," ",p.mainpb.getPos().y,
                " enemy ",e.mainpb.getPos().x," ",e.mainpb.getPos().y,
                " sensor ",e.sensorpb.getPos().x," ",e.sensorpb.getPos().y);
        )", nullptr, true, "campaign-selftest.gm");
        check(errors == 0, "tutorial screen four has its real guitar enemy and ground feeler");
        const gmVariable enemy = machine.GetGlobals()->Get(&machine, "__ss_guitarEnemy");
        const gmVariable main = levelMain(&machine);
        auto* level = (gmTableObject*)GM_MOBJECT(&machine, main.m_value.m_ref);
        const gmVariable player = level->Get(&machine, "player");
        auto* behavior = behaviorForEntityShell(&machine, (gmTableObject*)GM_MOBJECT(&machine, player.m_value.m_ref));
        auto* contacts = machine.AllocTableObject();
        machine.GetGlobals()->Set(&machine, "__ss_guitarProbeContacts", gmVariable(contacts));
        if (enemy.m_type == GM_TABLE) {
            auto* e = (gmTableObject*)GM_MOBJECT(&machine, enemy.m_value.m_ref);
            const gmVariable physics = behavior->Get(&machine, "PhysicsData");
            const gmVariable body = behavior->Get(&machine, "mainpb");
            const gmVariable enemyBody = e->Get(&machine, "mainpb");
            fillShapeContacts(&machine, (gmTableObject*)GM_MOBJECT(&machine, physics.m_value.m_ref), e, contacts,
                              (gmTableObject*)GM_MOBJECT(&machine, body.m_value.m_ref));
            bool hitVisibleBody = false;
            for (int i = 0; i < contacts->Count(); ++i) {
                auto* contact = (gmTableObject*)GM_MOBJECT(&machine, contacts->Get(i).m_value.m_ref);
                hitVisibleBody = hitVisibleBody ||
                    contact->Get(&machine, "_otherBody").m_value.m_ref == enemyBody.m_value.m_ref;
            }
            check(!hitVisibleBody, "the guitar feeler fixture does not touch the enemy's visible compound body");
        }
        dispatchPlayerTouches(machine);
        const int touchErrors = machine.ExecuteString(R"(
            local p=__ss_campaignMain.player;
            global __ss_guitarFeelerSafe=!p.isDead() && p.numDeaths==__ss_guitarDeaths;
            if (!p.isDead()) {
                local e=__ss_guitarEnemy;
                p.mainpb.setPos(e.mainpb.getPos()+e.mainpb.getDir().getLeftNormal()*e.radius);
            }
        )", nullptr, true, "campaign-selftest.gm");
        check(touchErrors == 0 && fieldFloat(machine.GetGlobals(), &machine, "__ss_guitarFeelerSafe", 0) != 0,
              "the real screen-four guitar enemy cannot kill the player through its ground-only feeler");
        dispatchPlayerTouches(machine);
        const int killErrors = machine.ExecuteString(R"(
            local m=__ss_campaignMain;
            global __ss_guitarBodyLethal=m.player.isDead();
            if (m.player.isDead()) {
                m.respawnPlayer();
                m.player.finishRespawning();
            }
        )", nullptr, true, "campaign-selftest.gm");
        check(killErrors == 0 && fieldFloat(machine.GetGlobals(), &machine, "__ss_guitarBodyLethal", 0) != 0,
              "actual contact with the real guitar enemy remains lethal");
    }
    if (elapsed >= 241 && elapsed <= 300) {
        const gmVariable main = levelMain(&machine);
        auto* level = (gmTableObject*)GM_MOBJECT(&machine, main.m_value.m_ref);
        const gmVariable player = level->Get(&machine, "player");
        auto* behavior = behaviorForEntityShell(&machine, (gmTableObject*)GM_MOBJECT(&machine, player.m_value.m_ref));
        if (elapsed == 241) {
            hostKey(SDL_SCANCODE_Z, false);
            bool found = false;
            for (int i = 0; i < all->Count() && !found; ++i) {
                const gmVariable value = all->Get(i);
                if (value.m_type != GM_TABLE) continue;
                auto* checkpoint = (gmTableObject*)GM_MOBJECT(&machine, value.m_value.m_ref);
                const gmVariable type = checkpoint->Get(&machine, "_hostProc");
                if (type.m_type != GM_STRING ||
                    !std::strstr(((gmStringObject*)GM_MOBJECT(&machine, type.m_value.m_ref))->GetString(), "Checkpoint")) continue;
                const gmVariable config = checkpoint->Get(&machine, "configureData");
                if (config.m_type != GM_TABLE) continue;
                auto* data = (gmTableObject*)GM_MOBJECT(&machine, config.m_value.m_ref);
                if (std::cos(fieldFloat(data, &machine, "editRotateValue", 0)) > -0.5f) continue;
                machine.GetGlobals()->Set(&machine, "__ss_campaignCeilingCheckpoint", value);
                writeBodyXY(machine, behavior, "mainpb", fieldFloat(data, &machine, "posX", 0), fieldFloat(data, &machine, "posY", 0));
                found = true;
            }
            check(found, "the tutorial has a ceiling-mounted checkpoint");
            stepPlayCamera(machine, 0);
        }
        if (elapsed == 245) writeBodyXY(machine, behavior, "mainpb", 59.5f, -85.0f);
        if (elapsed == 246) {
            const gmVariable spawn = behavior->Get(&machine, "spawnPos");
            check(spawn.m_type == GM_TABLE, "touching the ceiling checkpoint records a respawn position");
            callMethod(machine, main, "respawnPlayer", nullptr, 0, nullptr);
            machine.ExecuteString(R"(
                local p=__ss_campaignMain.player;
                GameSystem.trace("ceiling respawn: spawn ",p.spawnPos.x," ",p.spawnPos.y,
                    " body ",p.mainpb.getPos().x," ",p.mainpb.getPos().y,
                    " attached ",__ss_campaignCeilingCheckpoint.attached);
            )", nullptr, true, "campaign-selftest.gm");
        }
        if (elapsed == 280) {
            gmVariable hanging;
            callMethod(machine, behavior->Get(&machine, "state"), "getState", nullptr, 0, &hanging);
            const bool ceiling = std::any_of(g_playerContacts.begin(), g_playerContacts.end(),
                [](const PlayerContact& contact) { return contact.ny < -0.5f; });
            check(hanging.m_type == GM_INT && hanging.m_value.m_int == (int)fieldFloat(behavior, &machine, "HANG_STATEID", -1) && ceiling,
                  "respawning at the ceiling checkpoint leaves the real retail player attached overhead");
        }
        return;
    }
    if (elapsed == 130) {
        std::vector<gmVariable> cannons;
        collectEntitiesByType(&machine, "Platformer_EntityPacks_BlockCannon", cannons);
        bool found = false;
        for (int i = 0; i < all->Count() && !found && !cannons.empty(); ++i) {
            const gmVariable value = all->Get(i);
            if (value.m_type != GM_TABLE) continue;
            auto* terrain = (gmTableObject*)GM_MOBJECT(&machine, value.m_value.m_ref);
            std::vector<std::pair<float, float>> polygon;
            if (!groundPoly(machine, terrain, polygon)) continue;
            float minX = polygon[0].first, maxX = minX, maxY = polygon[0].second;
            for (const auto& point : polygon) {
                minX = std::min(minX, point.first);
                maxX = std::max(maxX, point.first);
                maxY = std::max(maxY, point.second);
            }
            if (minX <= 45 || maxX >= 65 || maxY <= -85 || maxY >= -83) continue;
            machine.GetGlobals()->Set(&machine, "__ss_campaignCannon", cannons[0]);
            machine.GetGlobals()->Set(&machine, "__ss_campaignObstacleX", gmVariable(maxX));
            machine.GetGlobals()->Set(&machine, "__ss_campaignObstacleY", gmVariable(maxY));
            const int errors = machine.ExecuteString(R"(
                local c=__ss_campaignCannon;
                local cache=ENTITYBASE_GetBulletCache(c);
                global __ss_campaignBullet=cache.getBullet("Platformer_EntityPacks_BlockCannonBullet");
                local b=__ss_campaignBullet;
                local radius=b.height/1.9;
                local start=vector2D(__ss_campaignObstacleX+radius+1.0, __ss_campaignObstacleY-radius*0.5);
                b.fire(vector2D(-1,0),c.mainpb,1,start);
                b.startPosition=start;
                b.mainpb.setPos(start);
                b.claim();
                b.state.changeState(b.FIRED_STATEID);
            )", nullptr, true, "campaign-selftest.gm");
            check(errors == 0, "the retail launcher fires a real cached projectile toward the raised screen-fifteen ground");
            found = errors == 0;
        }
        check(found, "screen fifteen contains the raised ground obstacle for the projectile impact check");
    }
    if (elapsed == 139 || elapsed == 145 || elapsed == 160) {
        const int errors = machine.ExecuteString(R"(
            local b=__ss_campaignBullet;
            global __ss_campaignBulletExploding=b.state.getState()==b.EXPLODE_STATEID && b.explodeAnim.isPlaying();
            global __ss_campaignBulletCached=!b.bulletCache_used;
            global __ss_campaignBulletX=b.mainpb.getPos().x;
        )", nullptr, true, "campaign-selftest.gm");
        static float impactX = 0;
        const float x = fieldFloat(machine.GetGlobals(), &machine, "__ss_campaignBulletX", 0);
        if (elapsed == 139) {
            impactX = x;
            check(errors == 0 && fieldFloat(machine.GetGlobals(), &machine, "__ss_campaignBulletExploding", 0) != 0,
                  "the retail projectile starts its explosion animation on raised-ground impact");
        } else if (elapsed == 145) {
            check(errors == 0 && std::fabs(x - impactX) < 0.001f,
                  "an exploding retail projectile stops moving through the ground");
        } else {
            check(errors == 0 && fieldFloat(machine.GetGlobals(), &machine, "__ss_campaignBulletCached", 0) != 0,
                  "the completed retail explosion returns its projectile to the cache");
        }
    }
    float testX = 59.5f, testY = -75.0f;
    if (frame >= 31 && frame <= 120) {
        const int sx = frame <= 60 ? -12 : frame <= 90 ? -11 : -10;
        testX = (sx + 0.5f) * 39.0365f;
        testY = -68.0f;
        if (frame == 60 || frame == 90 || frame == 120)
            check(g_colourScheme == (sx == -10 ? 152 : 150),
                  "tutorial screen changes select their saved gold or beige palette");
    }
    const bool walking = frame > 190 && frame <= 300;
    hostKey(SDL_SCANCODE_LEFT, walking);
    if (elapsed == 161 || elapsed == 181) hostKey(SDL_SCANCODE_Z, elapsed == 161);
    if (elapsed == 161) {
        std::vector<gmVariable> platforms;
        collectEntitiesByType(&machine, "Platformer_EntityPacks_BrianMover", platforms);
        if (!platforms.empty()) {
            machine.GetGlobals()->Set(&machine, "__ss_campaignRide", platforms[0]);
            auto* platform = (gmTableObject*)GM_MOBJECT(&machine, platforms[0].m_value.m_ref);
            std::vector<std::pair<float, float>> corners;
            if (groundPoly(machine, platform, corners)) {
                testX = (corners[0].first + corners[2].first) / 2;
                testY = std::max_element(corners.begin(), corners.end(),
                    [](const auto& a, const auto& b) { return a.second < b.second; })->second;
            }
        }
    }
    if (frame >= 341 && frame <= 400) {
        hostKey(SDL_SCANCODE_RIGHT, frame >= 361 && frame < 391);
        if (frame == 341) {
            const int positionErrors = machine.ExecuteString(R"(
                local m=__ss_campaignMain;
                local p=m.player;
                local c=__ss_checkpointFirst.configureData;
                p.mainpb.setPos(c.posX,c.posY);
            )", nullptr, true, "campaign-selftest.gm");
            stepPlayCamera(machine, 0);
            const int errors = machine.ExecuteString(R"(
                local m=__ss_campaignMain;
                local p=m.player;
                __ss_checkpointFirst.onEntityCollide(p);
                p.die(vector2D(0,1));
                m.respawnPlayer();
                global __ss_respawnDeaths=p.numDeaths;
                global __ss_respawnStartX=p.mainpb.getPos().x;
            )", nullptr, true, "campaign-selftest.gm");
            check(positionErrors == 0 && errors == 0, "the checkpoint movement fixture starts with a real death and respawn");
        }
        if (frame == 360 || frame == 391 || frame == 400) {
            const int errors = machine.ExecuteString(R"(
                local p=__ss_campaignMain.player;
                global __ss_respawnStillAlive=!p.isDead() && p.numDeaths==__ss_respawnDeaths;
                global __ss_respawnMoved=p.mainpb.getPos().x>__ss_respawnStartX+0.5;
                GameSystem.trace("checkpoint escape: deaths ",p.numDeaths,
                    " baseline ",__ss_respawnDeaths," pos ",p.mainpb.getPos().x," ",p.mainpb.getPos().y,
                    " state ",p.state.getState());
            )", nullptr, true, "campaign-selftest.gm");
            check(errors == 0 && fieldFloat(machine.GetGlobals(), &machine, "__ss_respawnStillAlive", 0) != 0,
                  "a checkpoint respawn remains alive while idle, moving away, and entering the next screen");
            if (frame == 391) {
                check(fieldFloat(machine.GetGlobals(), &machine, "__ss_respawnMoved", 0) != 0,
                      "normal sticky movement escapes the checkpoint after respawning");
                machine.ExecuteString(
                    "local c=__ss_checkpointNext.configureData; __ss_campaignMain.player.mainpb.setPos(c.posX,c.posY);",
                    nullptr, true, "campaign-selftest.gm");
            }
        }
        return;
    }
    if (frame >= 310 && frame <= 420) {
        for (int i = 0; i < all->Count(); ++i) {
            const gmVariable value = all->Get(i);
            if (value.m_type != GM_TABLE) continue;
            auto* note = (gmTableObject*)GM_MOBJECT(&machine, value.m_value.m_ref);
            const gmVariable config = note->Get(&machine, "configureData");
            if (config.m_type != GM_TABLE) continue;
            auto* data = (gmTableObject*)GM_MOBJECT(&machine, config.m_value.m_ref);
            if (fieldFloat(data, &machine, "uid", 0) != 3090) continue;
            testX = fieldFloat(data, &machine, "posX", testX);
            testY = fieldFloat(data, &machine, "posY", testY);
            if (frame == 340) {
                machine.GetGlobals()->Set(&machine, "__ss_campaignMain", levelMain(&machine));
                machine.GetGlobals()->Set(&machine, "__ss_campaignNote", value);
                const int errors = machine.ExecuteString(
                    "global __ss_campaignNotes = __ss_campaignMain.getNumNotePlantsGot();",
                    nullptr, true, "campaign-selftest.gm");
                check(errors == 0 && fieldFloat(machine.GetGlobals(), &machine, "__ss_campaignNotes", 0) > 0,
                      "tutorial note collision contributes to the real collected-note tally");
                const int checkpointErrors = machine.ExecuteString(R"(
                    local m=__ss_campaignMain;
                    global __ss_checkpointBanked=__ss_campaignNote;
                    global __ss_checkpointUnbanked=null;
                    global __ss_checkpointFirst=null;
                    global __ss_checkpointNext=null;
                    global __ss_firstPiston=null;
                    foreach(e in __ss_all) {
                        if (!?e.configureData) { continue; }
                        if (e.configureData.uid==3775) { __ss_checkpointFirst=e; }
                        if (e.configureData.uid==3776) { __ss_checkpointNext=e; }
                        if (e.configureData.uid==3232) { __ss_firstPiston=e; }
                    }
                    foreach(e in m.notePlants) {
                        if (typeName(e)!="table" || !?e.pbnote || e.isGot()) { continue; }
                        __ss_checkpointUnbanked=e;
                        break;
                    }
                    m.player.mainpb.setPos(__ss_checkpointFirst.mainpb.getPos());
                    __ss_checkpointFirst.onEntityCollide(m.player);
                    global __ss_checkpointSnapshotValid=
                        __ss_checkpointFirst.flagged && __ss_checkpointBanked.checkpoint_got &&
                        ?__ss_checkpointBanked.checkpoint_neverOnScreen &&
                        !__ss_checkpointBanked.checkpoint_neverOnScreen &&
                        !__ss_checkpointUnbanked.checkpoint_got;
                    m.player.mainpb.setPos(__ss_checkpointUnbanked.pbnote.getPos());
                    __ss_checkpointUnbanked.onEntityTouch(m.player);
                    global __ss_checkpointCollected=__ss_checkpointUnbanked.isGot();
                    local c=__ss_firstPiston.configureData;
                    m.player.mainpb.setPos(c.posX,c.posY);
                )", nullptr, true, "campaign-selftest.gm");
                check(checkpointErrors == 0 &&
                      fieldFloat(machine.GetGlobals(), &machine, "__ss_checkpointSnapshotValid", 0) != 0 &&
                      fieldFloat(machine.GetGlobals(), &machine, "__ss_checkpointCollected", 0) != 0,
                      "a real checkpoint banks existing notes and snapshots uncollected notes, including visited-screen false flags");
                stepPlayCamera(machine, 0);
                const int pistonErrors = machine.ExecuteString(R"(
                    local m=__ss_campaignMain;
                    local s=__ss_firstPiston;
                    s.state.changeState(s.FIRE_STATEID);
                    s.killerpb.setPos(s.extensionPos);
                    s.perc=1.0;
                    local floor={};
                    global __ss_firstPistonFloor=Physics.raycastOne(s.mainpb.getPos(),
                        s.mainpb.getPos()+vector2D(0,-20),false,false,floor,null,null,GROUND_COLLISION_CATEGORY);
                    m.player.mainpb.setPos(s.mainpb.getPos().x,floor.y+m.player.radius);
                    GameSystem.trace("first piston: housing ",s.mainpb.getPos().y,
                        " head ",s.killerpb.getPos().y," floor ",floor.y,
                        " player ",m.player.mainpb.getPos().y);
                )", nullptr, true, "campaign-selftest.gm");
                dispatchPlayerTouches(machine);
                const int respawnErrors = machine.ExecuteString(R"(
                    local m=__ss_campaignMain;
                    local p=m.player;
                    global __ss_firstPistonKilled=p.isDead();
                    m.respawnPlayer();
                    global __ss_checkpointRestored=__ss_checkpointBanked.isGot() &&
                        !__ss_checkpointUnbanked.isGot() &&
                        p.mainpb.getPos().distance(p.spawnPos)<0.01;
                    p.finishRespawning();
                    p.mainpb.setPos(__ss_checkpointUnbanked.pbnote.getPos());
                    __ss_checkpointUnbanked.onEntityTouch(p);
                    global __ss_checkpointRecollected=__ss_checkpointUnbanked.isGot();
                    p.die(vector2D(0,1));
                    m.respawnPlayer();
                    global __ss_checkpointRestoredAgain=__ss_checkpointBanked.isGot() &&
                        !__ss_checkpointUnbanked.isGot();
                    p.finishRespawning();
                    p.mainpb.setPos(__ss_checkpointUnbanked.pbnote.getPos());
                    __ss_checkpointUnbanked.onEntityTouch(p);
                    p.mainpb.setPos(__ss_checkpointNext.mainpb.getPos());
                    __ss_checkpointNext.onEntityCollide(p);
                    p.die(vector2D(0,1));
                    m.respawnPlayer();
                    global __ss_checkpointAdvanced=__ss_checkpointNext.flagged &&
                        __ss_checkpointBanked.isGot() && __ss_checkpointUnbanked.isGot();
                    p.finishRespawning();
                )", nullptr, true, "campaign-selftest.gm");
                check(pistonErrors == 0 && respawnErrors == 0 &&
                      fieldFloat(machine.GetGlobals(), &machine, "__ss_firstPistonFloor", 0) != 0 &&
                      fieldFloat(machine.GetGlobals(), &machine, "__ss_firstPistonKilled", 0) != 0,
                      "the first tutorial piston kills the real player standing on the floor beneath its fully extended head");
                check(respawnErrors == 0 &&
                      fieldFloat(machine.GetGlobals(), &machine, "__ss_checkpointRestored", 0) != 0 &&
                      fieldFloat(machine.GetGlobals(), &machine, "__ss_checkpointRecollected", 0) != 0 &&
                      fieldFloat(machine.GetGlobals(), &machine, "__ss_checkpointRestoredAgain", 0) != 0,
                      "death preserves banked notes and restores unbanked notes for collection across repeated checkpoint respawns");
                check(respawnErrors == 0 && fieldFloat(machine.GetGlobals(), &machine, "__ss_checkpointAdvanced", 0) != 0,
                      "reaching the next checkpoint banks recollected notes so later deaths preserve them");
            }
            break;
        }
    }
    if (frame > 160 && frame <= 300) {
        testX = -118.0f;
        testY = -68.32f;
    }
    if (frame > 430) {
        std::vector<gmVariable> goals;
        collectEntitiesByType(&machine, "Platformer_EntityPacks_WinThing", goals);
        check(goals.size() == 1, "tutorial has one goal trigger");
        if (goals.size() != 1) return;
        auto* goal = (gmTableObject*)GM_MOBJECT(&machine, goals[0].m_value.m_ref);
        const gmVariable physics = goal->Get(&machine, "PhysicsData");
        std::vector<HostShape> shapes;
        if (physics.m_type == GM_TABLE)
            physicsShapes(&machine, (gmTableObject*)GM_MOBJECT(&machine, physics.m_value.m_ref), shapes);
        check(!shapes.empty(), "retail goal has sensor geometry");
        if (shapes.empty()) return;
        testX = shapes.back().x;
        testY = shapes.back().y;
        if (frame == 440) {
            check(fieldFloat(goal, &machine, "notifiedWon", 0) != 0, "goal collision invokes the retail win trigger");
            machine.GetGlobals()->Set(&machine, "__ss_campaignMain", levelMain(&machine));
            const int errors = machine.ExecuteString("global __ss_campaignWon = __ss_campaignMain.isWon();", nullptr, true, "campaign-selftest.gm");
            check(errors == 0 && fieldFloat(machine.GetGlobals(), &machine, "__ss_campaignWon", 0) != 0,
                  "goal collision reaches the retail end-of-level state");
            std::fprintf(stdout, "campaign goal: notified %.0f won %.0f\n",
                         fieldFloat(goal, &machine, "notifiedWon", 0), fieldFloat(machine.GetGlobals(), &machine, "__ss_campaignWon", 0));
        }
    }
    for (int i = 0; i < all->Count(); ++i) {
        const gmVariable value = all->Get(i);
        if (value.m_type != GM_TABLE) continue;
        auto* player = (gmTableObject*)GM_MOBJECT(&machine, value.m_value.m_ref);
        if (!entityBehaviorMatchesType(player, &machine, "Platformer_Player")) continue;
        if (!walking && !(elapsed > 161 && elapsed <= 210)) writeBodyXY(machine, player, "mainpb", testX,
            elapsed == 161 ? testY + fieldFloat(player, &machine, "radius", 0.5f) :
            testY - (frame > 160 && frame <= 300 ? fieldFloat(player, &machine, "radius", 0.5f) : 0));
        const gmVariable pb = player->Get(&machine, "mainpb");
        if (pb.m_type == GM_TABLE) {
            auto* body = (gmTableObject*)GM_MOBJECT(&machine, pb.m_value.m_ref);
            static float startX = 0;
            if (elapsed == 180 || elapsed == 210) {
                const gmVariable ride = machine.GetGlobals()->Get(&machine, "__ss_campaignRide");
                check(ride.m_type == GM_TABLE, "retail carry has a moving platform fixture");
                if (ride.m_type != GM_TABLE) continue;
                auto* platform = (gmTableObject*)GM_MOBJECT(&machine, ride.m_value.m_ref);
                const gmVariable platformPB = platform->Get(&machine, "mainpb");
                check(platformPB.m_type == GM_TABLE, "retail carry platform has a physics body");
                if (platformPB.m_type != GM_TABLE) continue;
                auto* platformBody = (gmTableObject*)GM_MOBJECT(&machine, platformPB.m_value.m_ref);
                const float offset = fieldFloat(body, &machine, "x", 0) - fieldFloat(platformBody, &machine, "x", 0);
                check(std::fabs(offset) < 0.02f &&
                      fieldFloat(player, &machine, "stickyOn", 0) == (elapsed == 210 ? 1 : 0),
                      elapsed == 210 ? "the retail sticky state stays attached to its moving platform" :
                                       "the retail rolling state rides its moving platform");
                std::fprintf(stdout, "campaign carry: %s horizontal drift %.3f\n", elapsed == 210 ? "sticky" : "rolling", offset);
            }
            if (frame == 191) startX = fieldFloat(body, &machine, "x", 0);
            if (frame == 300) {
                const float x = fieldFloat(body, &machine, "x", 0), vx = fieldFloat(body, &machine, "vx", 0);
                machine.GetGlobals()->Set(&machine, "__ss_campaignPlayer", value);
                const int errors = machine.ExecuteString(R"(
                    global __ss_campaignHanging = __ss_campaignPlayer.state.getState() == __ss_campaignPlayer.HANG_STATEID;
                    global __ss_campaignAnchorX = __ss_campaignPlayer.state.stateData[__ss_campaignPlayer.HANG_STATEID].getWorldAnchorPos().x;
                )", nullptr, true, "campaign-selftest.gm");
                check(x < startX - 2 && vx < -0.002f, "sustained sticky input keeps moving beyond the original anchor");
                const float anchorX = fieldFloat(machine.GetGlobals(), &machine, "__ss_campaignAnchorX", startX);
                check(errors == 0 && fieldFloat(machine.GetGlobals(), &machine, "__ss_campaignHanging", 0) != 0 &&
                      anchorX < startX - 2 && std::fabs(x - anchorX) < 0.75f,
                      "retail sticky walking advances its surface anchor while remaining attached");
                std::fprintf(stdout, "campaign sticky: travel %.3f velocity %.5f sticky %.0f input %.2f contacts %zu\n",
                             x - startX, vx, fieldFloat(player, &machine, "stickyOn", 0),
                             fieldFloat(player, &machine, "dirPerc", 0), g_playerContacts.size());
            }
            if (!walking && !(elapsed >= 161 && elapsed <= 210)) {
                body->Set(&machine, "vx", gmVariable(0.0f));
                body->Set(&machine, "vy", gmVariable(0.0f));
            }
        }
    }
    stepPlayCamera(machine, 0);
    if (frame != 20 && frame != 160) return;
    std::vector<gmVariable> movers;
    collectEntitiesByType(&machine, "Platformer_EntityPacks_BrianMover", movers);
    check(movers.size() == 2, "tutorial lava screen contains both moving platforms");
    static std::vector<float> initial;
    if (frame == 20) initial.clear();
    for (size_t i = 0; i < movers.size(); ++i) {
        auto* mover = (gmTableObject*)GM_MOBJECT(&machine, movers[i].m_value.m_ref);
        const gmVariable pb = mover->Get(&machine, "mainpb");
        check(pb.m_type == GM_TABLE, "retail moving platform creates its main body");
        if (pb.m_type != GM_TABLE) continue;
        auto* body = (gmTableObject*)GM_MOBJECT(&machine, pb.m_value.m_ref);
        const float x = fieldFloat(body, &machine, "x", 0), y = fieldFloat(body, &machine, "y", 0);
        std::fprintf(stdout, "campaign platform %zu: pos %.3f %.3f velocity %.5f move %.1f draw %d\n",
                     i, x, y, fieldFloat(body, &machine, "vx", 0), fieldFloat(mover, &machine, "movePerc", 0),
                     mover->Get(&machine, "fillShape").m_type == GM_TABLE ? 1 : 0);
        std::vector<std::pair<float, float>> polygon;
        check(groundPoly(machine, mover, polygon) && polygon.size() == 4,
              "retail moving platform has solid world-space geometry");
        if (frame == 20) initial.push_back(x);
        else {
            check(i < initial.size() && std::fabs(x - initial[i]) > 0.01f,
                  "retail music callbacks move both lava platforms");
            check(mover->Get(&machine, "fillShape").m_type == GM_TABLE,
                  "retail moving platform reaches scripted drawing");
        }
    }
}

void checkStartupFrame(size_t index, const std::vector<uint8_t>& pixels, int width, int height, int& failures) {
    auto check = [&](bool ok, const char* message) {
        if (!ok) {
            std::fprintf(stderr, "FAIL: startup screen %zu: %s\n", index, message);
            ++failures;
        }
    };
    if (pixels.size() != (size_t)width * height * 4) {
        check(false, "framebuffer capture is available");
        return;
    }
    const auto pixel = [&](float x, float y) {
        const int px = std::clamp((int)((x * 9.0f/16 + 0.5f) * width), 0, width - 1);
        const int py = std::clamp((int)((y + 0.5f) * height), 0, height - 1);
        return pixels.data() + ((size_t)py * width + px) * 4;
    };
    const auto dark = [&](float x, float y) {
        const auto* p = pixel(x, y);
        return p[0] < 130 && p[1] < 110 && p[2] < 100;
    };
    const auto darkCount = [&](float left, float bottom, float right, float top) {
        int count = 0;
        for (float y = bottom; y < top; y += 1.0f/height)
            for (float x = left; x < right; x += (16.0f/9)/width)
                if (dark(x, y)) ++count;
        return count;
    };
    const auto* background = pixel(0.65f, 0.3f);
    check(background[0] > 200 && background[1] > 190 && background[2] > 180 &&
          background[0] > background[1] + 7 && background[1] > background[2] + 2,
          "the rendered background is cream, not black or white");
    const auto* edge = pixel(0.85f, 0.45f);
    check(edge[0] + 3 < background[0], "the original vignette is visible at the screen edges");
    if (index == 0) {
        check(darkCount(-0.65f, -0.3f, 0.65f, 0.3f) > 2000, "health-warning lettering is dark and visible");
    } else if (index == 1) {
        check(darkCount(-0.65f, -0.07f, 0.65f, 0.08f) > 500, "publisher lettering is visible");
        check(darkCount(-0.7f, -0.47f, 0.7f, -0.36f) > 200, "copyright appears on the publisher screen");
    } else if (index == 2) {
        check(darkCount(-0.4f, -0.1f, 0.4f, 0.1f) > 500, "the Santa Monica logo is visible over cream");
    } else if (index == 3) {
        check(dark(0, 0.06f), "the Queasy checkpoint emblem is visible above its name");
        check(darkCount(-0.25f, -0.12f, 0.25f, -0.04f) > 500, "Queasy Games is printed below its emblem");
    } else if (index == 4) {
        check(dark(0.09f, 0.08f), "the small native save icon is visible at the correct scale");
        check(darkCount(-0.75f, -0.24f, 0.75f, -0.16f) > 500, "the save warning is visible below the icon");
    }
}

void checkMenuGameplay(gmMachine& machine, int frame, int& failures) {
    auto check = [&](bool ok, const char* message) {
        if (!ok) {
            std::fprintf(stderr, "FAIL: %s\n", message);
            ++failures;
        }
    };
    auto process = [&](const char* name) -> gmTableObject* {
        const gmVariable list = machine.GetGlobals()->Get(&machine, "__ss_procs");
        if (list.m_type != GM_TABLE) return nullptr;
        const gmVariable value = ((gmTableObject*)GM_MOBJECT(&machine, list.m_value.m_ref))->Get(&machine, name);
        return value.m_type == GM_TABLE ? (gmTableObject*)GM_MOBJECT(&machine, value.m_value.m_ref) : nullptr;
    };
    if (frame >= 1400 && frame < 1640) {
        auto* main = process("Platformer_Main");
        check(main != nullptr, "Hills remains active during later-screen resource checks");
        if (!main) return;
        const gmVariable player = main->Get(&machine, "player");
        gmVariable body(GM_NULL, 0);
        callMethod(machine, player, "getMainBody", nullptr, 0, &body);
        const gmVariable position = makeVec(&machine, ((frame - 1400) / 100 + 1.5f) * 39.0365f, 42.0f);
        const gmVariable velocity = makeVec(&machine, 0, 0);
        callMethod(machine, body, "setPos", &position, 1, nullptr);
        callMethod(machine, body, "setVel", &velocity, 1, nullptr);
    }
    static std::array<size_t, 5> warmResources{};
    const auto resources = [&]() {
        return std::array<size_t, 5>{g_animationPaletteUploads, g_animationPaletteFrames.size(),
                                    g_paletteTextures.size(), g_hostAnims.size(), g_drawLists.size()};
    };
    if (frame == 1420 || frame == 1520 || frame == 1620) warmResources = resources();
    if (frame == 1490 || frame == 1590 || frame == 1639)
        check(resources() == warmResources, "warmed Hills screens reuse animation palettes, textures and draw lists without resource growth");
    if (frame == 1490) {
        const int errors = machine.ExecuteString(R"(
            global __ss_hillsWalkersMoved=0;
            foreach (w in __ss_hillsWalkers) {
                if (MATH_ABS(w.enemy.mainpb.getPos().x-w.x)>0.05) { __ss_hillsWalkersMoved+=1; }
            }
        )", nullptr, true, "menu-selftest.gm");
        check(errors == 0 && fieldFloat(machine.GetGlobals(), &machine, "__ss_hillsWalkersMoved", 0) == 3,
              "all three Hills guitar enemies continue walking rather than being skipped to improve performance");
    }
    if (frame == 1420 || frame == 1421) {
        const int errors = machine.ExecuteString(R"(
            global __ss_decorVine=ENTITYBASE_GetEntityByUID(5466);
        )", nullptr, true, "menu-selftest.gm");
        auto* main = process("Platformer_Main");
        if (main) stepScriptedEntityDraw(machine, gmVariable(main));
        const gmVariable value = machine.GetGlobals()->Get(&machine, "__ss_decorVine");
        auto* vine = value.m_type == GM_TABLE ? (gmTableObject*)GM_MOBJECT(&machine, value.m_value.m_ref) : nullptr;
        const gmVariable draw = vine ? vine->Get(&machine, "drawList") : gmVariable(GM_NULL, 0);
        bool stem = false, petals = false;
        if (draw.m_type == GM_TABLE) {
            const auto& list = listOf((gmTableObject*)GM_MOBJECT(&machine, draw.m_value.m_ref));
            Colour danger{};
            schemeColour("danger_out", danger);
            for (const auto& tri : list.tris) {
                stem |= tri.tex == 0 && std::fabs(tri.v[0].r - danger.r) < 0.001f &&
                    std::fabs(tri.v[0].g - danger.g) < 0.001f && std::fabs(tri.v[0].b - danger.b) < 0.001f;
                petals |= list.paletteTexture > 0 && tri.tex == list.paletteTexture;
            }
        }
        check(errors == 0 && stem && petals,
              "the original Hills danger vine retains its red stem and paletted textured petals across cached draw frames");
    }
    if (frame == 1760) {
        const int errors = machine.ExecuteString(R"(
            local p=GameSystem.getProcess("Platformer_Main").player;
            p.mainpb.setPos(vector2D(58.55,42));
            p.mainpb.setVel(vector2D());
        )", nullptr, true, "menu-selftest.gm");
        check(errors == 0, "Hills collision checks reactivate the real three-enemy screen");
    }
    if (frame == 1780) {
        const int contactErrors = machine.ExecuteString(R"(
            local p=GameSystem.getProcess("Platformer_Main").player;
            local e=__ss_hillsWalkers[0].enemy;
            p.mainpb.setPos(e.mainpb.getShapeWorldCenterPos(2));
            p.mainpb.setVel(vector2D());
            GameSystem.trace("Hills side contact: playing ",p.isPlayerAndPlaying()," stunned ",e.canBeStunned);
        )", nullptr, true, "menu-selftest.gm");
        dispatchPlayerTouches(machine);
        const int deathErrors = machine.ExecuteString(R"(
            local m=GameSystem.getProcess("Platformer_Main");
            global __ss_hillsSideLethal=m.player.isDead();
            if (__ss_hillsSideLethal) { m.respawnPlayer(); }
        )", nullptr, true, "menu-selftest.gm");
        check(contactErrors == 0 && deathErrors == 0 &&
              fieldFloat(machine.GetGlobals(), &machine, "__ss_hillsSideLethal", 0) != 0,
              "touching a real Hills guitar enemy's side kills the player");
    }
    if (frame == 1760) machine.GetGlobals()->Set(&machine, "DONT_SIGN_IN", gmVariable(1));
    if (frame == 2100) {
        const int errors = machine.ExecuteString(R"(
            GameSystem.startNewProcessList("Platformer_MainMenu5");
        )", nullptr, true, "menu-selftest.gm");
        check(errors == 0, "returning from Hills recreates the retail campaign menu");
    }
    if (frame == 2230) {
        const int errors = machine.ExecuteString(R"(
            local c=GameSystem.getProcess("Platformer_MainMenu5_CampaignScreen");
            c.setCurrentAlbumByIndex(1);
            c.recordPlayer.setupRecord();
            c.playCurrentTrack();
        )", nullptr, true, "menu-selftest.gm");
        check(errors == 0, "campaign selection launches the second album's first stage");
    }
    if (frame >= 1800 && frame < 1820) {
        std::vector<gmVariable> goals;
        collectEntitiesByType(&machine, "Platformer_EntityPacks_WinThing", goals);
        check(goals.size() == 1, "Hills has one real goal trigger");
        if (goals.size() == 1) {
            auto* goal = (gmTableObject*)GM_MOBJECT(&machine, goals[0].m_value.m_ref);
            float x = 348.53f, y = 40;
            const gmVariable physics = goal->Get(&machine, "PhysicsData");
            std::vector<HostShape> shapes;
            if (physics.m_type == GM_TABLE)
                physicsShapes(&machine, (gmTableObject*)GM_MOBJECT(&machine, physics.m_value.m_ref), shapes);
            if (!shapes.empty()) {
                x = shapes.back().x;
                y = shapes.back().y;
            }
            auto* main = process("Platformer_Main");
            const gmVariable player = main ? main->Get(&machine, "player") : gmVariable(GM_NULL, 0);
            if (player.m_type == GM_TABLE && fieldFloat(goal, &machine, "notifiedWon", 0) == 0) {
                auto* behavior = behaviorForEntityShell(&machine, (gmTableObject*)GM_MOBJECT(&machine, player.m_value.m_ref));
                writeBodyXY(machine, behavior, "mainpb", x, y);
                if (shapes.empty()) {
                    stepPlayCamera(machine, 0);
                    const gmVariable current = goal->Get(&machine, "PhysicsData");
                    if (current.m_type == GM_TABLE)
                        physicsShapes(&machine, (gmTableObject*)GM_MOBJECT(&machine, current.m_value.m_ref), shapes);
                    if (!shapes.empty()) writeBodyXY(machine, behavior, "mainpb", shapes.back().x, shapes.back().y);
                }
                const gmVariable body = behavior->Get(&machine, "mainpb");
                const gmVariable velocity = makeVec(&machine, 0, 0);
                callMethod(machine, body, "setVel", &velocity, 1, nullptr);
            }
        }
    }
    static int resultsFrame = -1;
    static Uint64 resultsTicks = 0;
    if (frame >= 1800) {
        auto* results = process("Platformer_WinScreenProcess");
        if (results && fieldFloat(results, &machine, "_hostInited", 0) != 0) {
            if (resultsFrame < 0) {
                resultsFrame = frame;
                resultsTicks = SDL_GetTicks();
            }
            if (frame == resultsFrame + 30) {
                check(fieldFloat(results, &machine, "slideInPerc", 1) == 0,
                      "Hills results finish sliding into view within half a second of initialization");
                std::fprintf(stdout, "Hills results: slide=%.4f frames=30 elapsed=%llu\n",
                             fieldFloat(results, &machine, "slideInPerc", 1),
                             (unsigned long long)(SDL_GetTicks() - resultsTicks));
            }
        }
        static bool craigGraphProgress = false;
        static bool craigConfigureProgress = false;
        if (frame > 2230) {
            auto* main = process("Platformer_Main");
            const gmVariable setup = main ? main->Get(&machine, "setupData") : gmVariable(GM_NULL, 0);
            if (setup.m_type == GM_TABLE) {
                auto* data = (gmTableObject*)GM_MOBJECT(&machine, setup.m_value.m_ref);
                for (const char* name : {"graphProgress", "configureProgress"}) {
                    const gmVariable progress = data->Get(&machine, name);
                    if (progress.m_type != GM_TABLE) continue;
                    auto* stage = (gmTableObject*)GM_MOBJECT(&machine, progress.m_value.m_ref);
                    if (fieldFloat(stage, &machine, "inited", 0) == 0 || fieldFloat(stage, &machine, "done", 0) != 0) continue;
                    const gmVariable list = data->Get(&machine, "cdList");
                    check(list.m_type == GM_TABLE, "Craig loading keeps a real configure-data table throughout displayed progress");
                    if (!std::strcmp(name, "graphProgress")) craigGraphProgress = true;
                    else craigConfigureProgress = true;
                }
            }
            if (frame == 2690) {
                const int errors = machine.ExecuteString(R"(
                    local m=GameSystem.getProcess("Platformer_Main");
                    local data=SAVEDATAHELPER_GetLevelData();
                    global __ss_craigPlaying=data.baseFilename=="craig1" && data.campaign &&
                        !?m.setupData && m.player.isPlayerAndPlaying();
                )", nullptr, true, "menu-selftest.gm");
                check(errors == 0 && craigGraphProgress && craigConfigureProgress &&
                      fieldFloat(machine.GetGlobals(), &machine, "__ss_craigPlaying", 0) != 0,
                      "the second album's first campaign stage renders both loading phases and reaches live gameplay");
                stepScriptedEntityDraw(machine, gmVariable(main));
                const auto elevator = std::find_if(g_hostAnims.begin(), g_hostAnims.end(), [](const HostAnim& anim) {
                    return anim.path == "Platformer/EntityPacks/CraigElevator/3elevatorClosedCO.fsa";
                });
                const auto guitar = std::find_if(g_hostAnims.begin(), g_hostAnims.end(), [](const HostAnim& anim) {
                    return anim.path == "PS3_Platformer/EntityPacks/GuitarCreature/sgoomba_walk_head.fsa";
                });
                check(elevator != g_hostAnims.end() && elevator->srcW == 106 && elevator->srcH == 110 &&
                      guitar != g_hostAnims.end() && guitar->srcW == 64 && guitar->srcH == 54,
                      "Craig's half-resolution art uses retail source dimensions without rescaling PS3-resolution art");
                auto* all = entityAllTable(&machine);
                int decorations = 0;
                bool elevatorSized = false, wallpaperStriped = false;
                for (int i = 0; all && i < all->Count(); ++i) {
                    const gmVariable value = all->Get(i);
                    if (value.m_type != GM_TABLE) continue;
                    auto* entity = (gmTableObject*)GM_MOBJECT(&machine, value.m_value.m_ref);
                    const gmVariable config = entity->Get(&machine, "configureData");
                    if (config.m_type != GM_TABLE) continue;
                    const int uid = (int)fieldFloat((gmTableObject*)GM_MOBJECT(&machine, config.m_value.m_ref), &machine, "uid", 0);
                    if (uid != 1757 && uid != 4891 && uid != 4892 && uid != 4901 && uid != 4902) continue;
                    const gmVariable list = entity->Get(&machine, "drawList");
                    if (list.m_type != GM_TABLE) continue;
                    const auto& triangles = listOf((gmTableObject*)GM_MOBJECT(&machine, list.m_value.m_ref)).tris;
                    if (uid == 1757 && triangles.size() >= 2)
                        elevatorSized = std::fabs(triangles[0].v[1].x - triangles[0].v[0].x) > 4.30f &&
                            std::fabs(triangles[0].v[1].x - triangles[0].v[0].x) < 4.32f;
                    else if (uid == 4902) {
                        std::vector<std::pair<float, float>> polygon;
                        wallpaperStriped = triangles.size() == 48 && !groundPoly(machine, entity, polygon);
                        for (const auto& tri : triangles) {
                            const float low = std::min({tri.v[0].y, tri.v[1].y, tri.v[2].y});
                            const float high = std::max({tri.v[0].y, tri.v[1].y, tri.v[2].y});
                            wallpaperStriped = wallpaperStriped && high - low < 0.21f && tri.z < 0;
                        }
                    } else if (!triangles.empty() && triangles[0].tex > 0) ++decorations;
                }
                check(elevatorSized && decorations == 3,
                      "Craig's opening elevator, clock and both ceiling lights render through the actual entity draw pass at retail scale");
                check(wallpaperStriped,
                      "Craig wallpaper draws its original thin background stripes instead of painting a solid collision rectangle");
            }
        }
        if (frame == 2080) {
            const int errors = machine.ExecuteString(R"(
                local m=GameSystem.getProcess("Platformer_Main");
                local r=GameSystem.getProcess("Platformer_WinScreenProcess");
                global __ss_hillsResultsReady=m.isWon() && ?r && r.isInited() && r.canExit &&
                    r.slideInPerc==0 && r.acceptButton.isVisible() && !r.acceptButton.isDisabled() &&
                    GAMEUPDATEDATA.saveState.getState()==GAMEUPDATEDATA.SAVESTATE_READY &&
                    GAMEUPDATEDATA.saveDrawState.getState()==GAMEUPDATEDATA.SAVEDRAWSTATE_NOTDRAWING;
            )", nullptr, true, "menu-selftest.gm");
            check(errors == 0 && resultsFrame >= 0 &&
                  fieldFloat(machine.GetGlobals(), &machine, "__ss_hillsResultsReady", 0) != 0,
                  "the real Hills goal finishes saving and exposes usable results");
        }
    }
    static int pauseVoice = 0, alreadyPausedVoice = 0, pauseStep = -1;
    static double pauseAcc = 0, pauseTime = 0;
    static std::vector<double> pauseAnimations;
    if (frame == 2691) {
        Sample sample;
        sample.rate = 48000;
        sample.mono.assign(48000, 0.1f);
        pauseVoice = g_audio.play(sample, 60, 1, 0);
        alreadyPausedVoice = g_audio.play(sample, 60, 1, 0);
        g_audio.setLoop(pauseVoice, true);
        g_audio.setLoop(alreadyPausedVoice, true);
        g_audio.setPaused(alreadyPausedVoice, true);
    }
    if (frame == 2691 || frame == 2750 || frame == 2770)
        hostPadButton(SDL_GAMEPAD_BUTTON_START, true);
    if (frame == 2692 || frame == 2751 || frame == 2771)
        hostPadButton(SDL_GAMEPAD_BUTTON_START, false);
    if (frame == 2700) {
        hostPadButton(SDL_GAMEPAD_BUTTON_DPAD_RIGHT, true);
        hostKey(SDL_SCANCODE_X, true);
    }
    if (frame == 2735) {
        hostPadButton(SDL_GAMEPAD_BUTTON_DPAD_RIGHT, false);
        hostKey(SDL_SCANCODE_X, false);
    }
    if (frame == 2695) {
        auto* pause = process("Platformer_PauseProcess");
        check(pause && fieldFloat(pause, &machine, "_hostInited", 0) != 0 &&
              pauseProcessIndex(&machine) >= 0 && g_seqPaused && g_audio.isPaused(pauseVoice),
              "controller Start initializes the real PS3 pause menu and pauses sequencer and live voices");
        auto* snapshots = machine.AllocTableObject();
        machine.GetGlobals()->Set(&machine, "__ss_pauseBodies", gmVariable(snapshots));
        auto* all = entityAllTable(&machine);
        for (int i = 0; all && i < all->Count(); ++i) {
            const gmVariable value = all->Get(i);
            if (value.m_type != GM_TABLE) continue;
            auto* entity = (gmTableObject*)GM_MOBJECT(&machine, value.m_value.m_ref);
            if (fieldFloat(entity, &machine, "_hostEnabled", 1) == 0) continue;
            const gmVariable physics = entity->Get(&machine, "PhysicsData");
            if (physics.m_type != GM_TABLE) continue;
            auto* bodies = physicsBodyList(&machine, (gmTableObject*)GM_MOBJECT(&machine, physics.m_value.m_ref));
            for (int b = 0; b < bodies->Count(); ++b) {
                const gmVariable body = bodies->Get(b);
                if (body.m_type != GM_TABLE) continue;
                auto* snapshot = machine.AllocTableObject();
                snapshots->Set(&machine, snapshots->Count(), gmVariable(snapshot));
                snapshot->Set(&machine, "body", body);
                auto* table = (gmTableObject*)GM_MOBJECT(&machine, body.m_value.m_ref);
                for (const char* key : {"x", "y", "vx", "vy", "ang"})
                    snapshot->Set(&machine, key, gmVariable(fieldFloat(table, &machine, key, 0)));
            }
        }
        check(snapshots->Count() > 0, "pause regression observes the live world's physics bodies");
        pauseStep = g_seqStep;
        pauseAcc = g_seqAcc;
        pauseTime = g_simMs;
        pauseAnimations.clear();
        for (const auto& anim : g_hostAnims) pauseAnimations.push_back(anim.acc);
    }
    if (frame == 2740) {
        const gmVariable snapshots = machine.GetGlobals()->Get(&machine, "__ss_pauseBodies");
        bool still = snapshots.m_type == GM_TABLE;
        if (still) {
            auto* list = (gmTableObject*)GM_MOBJECT(&machine, snapshots.m_value.m_ref);
            for (int i = 0; i < list->Count(); ++i) {
                auto* snapshot = (gmTableObject*)GM_MOBJECT(&machine, list->Get(i).m_value.m_ref);
                auto* body = (gmTableObject*)GM_MOBJECT(&machine, snapshot->Get(&machine, "body").m_value.m_ref);
                for (const char* key : {"x", "y", "vx", "vy", "ang"})
                    still = still && fieldFloat(body, &machine, key, 0) == fieldFloat(snapshot, &machine, key, 0);
            }
        }
        for (size_t i = 0; i < pauseAnimations.size(); ++i)
            still = still && g_hostAnims[i].acc == pauseAnimations[i];
        check(still && g_seqStep == pauseStep && g_seqAcc == pauseAcc && g_simMs == pauseTime,
              "pause freezes player/enemy physics, animations, music phase and gameplay time despite held movement/jump");
        auto* pause = process("Platformer_PauseProcess");
        const int previousLayer = g_processDrawLayer;
        g_processDrawLayer = (int)g_processStack.size();
        const bool drawn = pause && !failed(callMethod(machine, gmVariable(pause), "postDraw", nullptr, 0, nullptr));
        g_processDrawLayer = previousLayer;
        const gmVariable list = pause ? pause->Get(&machine, "preDrawList") : gmVariable(GM_NULL, 0);
        const gmVariable selected = pause ? pause->Get(&machine, "selectedButton") : gmVariable(GM_NULL, 0);
        const gmVariable retry = pause ? pause->Get(&machine, "retryButton") : gmVariable(GM_NULL, 0);
        check(drawn && fieldFloat(pause, &machine, "slideInPerc", 1) == 0 && list.m_type == GM_TABLE &&
              selected.m_type == GM_TABLE && selected.m_value.m_ref == retry.m_value.m_ref &&
              !listOf((gmTableObject*)GM_MOBJECT(&machine, list.m_value.m_ref)).tris.empty() &&
              listOf((gmTableObject*)GM_MOBJECT(&machine, list.m_value.m_ref)).tris.front().processLayer > 0,
              "the retail pause panel keeps animating and drawing over frozen gameplay");
    }
    if (frame == 2760 || frame == 2810) {
        check(!process("Platformer_PauseProcess") && pauseProcessIndex(&machine) < 0 && !g_seqPaused &&
              !g_audio.isPaused(pauseVoice) && g_audio.isPaused(alreadyPausedVoice) &&
              g_simMs > pauseTime && g_seqStep != pauseStep,
              frame == 2760 ? "Start resumes gameplay, sequencing and only the voices paused by the menu" :
                              "accepting Resume also releases pause state after a second pause cycle");
    }
    if (frame == 2785 || frame == 2786)
        hostPadButton(SDL_GAMEPAD_BUTTON_SOUTH, frame == 2785);
    if (frame == 2810) {
        g_audio.stop(pauseVoice);
        g_audio.stop(alreadyPausedVoice);
    }
    if (frame == 2812) {
        std::vector<gmVariable> plants;
        collectEntitiesByType(&machine, "Platformer_EntityPacks_CraigPlant", plants);
        auto* main = process("Platformer_Main");
        const gmVariable playerValue = main ? main->Get(&machine, "player") : gmVariable(GM_NULL, 0);
        auto* player = playerValue.m_type == GM_TABLE ?
            behaviorForEntityShell(&machine, (gmTableObject*)GM_MOBJECT(&machine, playerValue.m_value.m_ref)) : nullptr;
        const gmVariable bodyValue = player ? player->Get(&machine, "mainpb") : gmVariable(GM_NULL, 0);
        bool supported = false;
        for (const gmVariable& value : plants) {
            auto* plant = (gmTableObject*)GM_MOBJECT(&machine, value.m_value.m_ref);
            HostGround ground;
            if (!player || bodyValue.m_type != GM_TABLE || !groundGeometry(machine, plant, ground) || !ground.hangable) continue;
            const auto bush = std::find_if(ground.shapes.begin(), ground.shapes.end(), [](const HostShape& shape) {
                return shape.radius > 0;
            });
            if (bush == ground.shapes.end()) continue;
            auto* body = (gmTableObject*)GM_MOBJECT(&machine, bodyValue.m_value.m_ref);
            const auto contacts = g_playerContacts;
            const gmVariable sticky = player->Get(&machine, "stickyOn");
            const gmVariable gravity = player->Get(&machine, "floatGravity");
            const gmVariable direction = player->Get(&machine, "dirPerc");
            std::vector<std::pair<const char*, gmVariable>> saved;
            for (const char* key : {"x", "y", "vx", "vy", "ang"}) saved.push_back({key, body->Get(&machine, key)});
            player->Set(&machine, "stickyOn", gmVariable(1));
            player->Set(&machine, "floatGravity", gmVariable(0));
            player->Set(&machine, "dirPerc", gmVariable(0));
            const float radius = fieldFloat(player, &machine, "radius", 0.5f);
            body->Set(&machine, "x", gmVariable(bush->x));
            body->Set(&machine, "y", gmVariable(bush->y + bush->radius + radius + 0.1f));
            body->Set(&machine, "vx", gmVariable(0.0f));
            body->Set(&machine, "vy", gmVariable(0.0f));
            keepPlayerOnGround(machine, {ground}, player, body, 16);
            supported = !g_playerContacts.empty() && g_playerContacts.front().ground == plant &&
                std::fabs(fieldFloat(body, &machine, "y", 0) - bush->y - bush->radius - radius) < 0.02f;
            for (const auto& entry : saved) body->Set(&machine, entry.first, entry.second);
            player->Set(&machine, "stickyOn", sticky);
            player->Set(&machine, "floatGravity", gravity);
            player->Set(&machine, "dirPerc", direction);
            g_playerContacts = contacts;
            break;
        }
        check(supported, "the real Craig player sticks to an original plant's solid bush above its sensor geometry");
        const int errors = machine.ExecuteString(R"(
            global __ss_liftCeiling=EntityManager.createEntity("Platformer_EntityPacks_GroundResizeNoRotate");
            __ss_liftCeiling.configure({posX=1000.0,posY=10.0,w=20.0,h=1.0,rx=1.0,ry=0.0,style=0});
            global __ss_liftFixture=EntityManager.createEntity("Platformer_EntityPacks_CraigLiftComputer");
            __ss_liftFixture.configure({posX=1000.0,posY=0.0,editRotateValue=0.0,editStretchValue=20.0});
            global __ss_liftRaycastReady=__ss_liftFixture.numStreamTiles>0 &&
                MATH_ABS(__ss_liftFixture.streamLength-(9.5-__ss_liftFixture.physicalHeight))<0.01;
            __ss_liftFixture.setIsEnabled(false);
            __ss_liftCeiling.setIsEnabled(false);
        )", nullptr, true, "menu-selftest.gm");
        check(errors == 0 && fieldFloat(machine.GetGlobals(), &machine, "__ss_liftRaycastReady", 0) != 0,
              "the original lift computer configures and clips its stream against raycast ceiling geometry");
    }
    if (frame == 2820) {
        const int errors = machine.ExecuteString(R"(
            local m=GameSystem.getProcess("Platformer_Main");
            global __ss_touchPlant=null;
            global __ss_touchElevator=null;
            foreach (e in __ss_all) {
                if (!?e.configureData) { continue; }
                if (e.getTypeName()=="Platformer_EntityPacks_CraigPlant" && e.isEnabled() && !?__ss_touchPlant) {
                    __ss_touchPlant=e;
                }
                if (e.configureData.uid==1757) { __ss_touchElevator=e; }
            }
            global __ss_touchExit=__ss_touchElevator.getChildEntityByIndex(0);
            global __ss_touchLinks=?__ss_touchPlant && ?__ss_touchExit &&
                __ss_touchExit.configureData.parentEntity==__ss_touchElevator.configureData.uid;
            local p=m.player;
            local plant=__ss_touchPlant;
            local pos=plant.mainpb.getShapeWorldCenterPos(0);
            p.mainpb.setPos(pos.x,plant.configureData.posY+p.radius);
            p.mainpb.setVel(0,0);
            p.stopHanging();
            p.stickyOn=false;
        )", nullptr, true, "menu-selftest.gm");
        check(errors == 0 && fieldFloat(machine.GetGlobals(), &machine, "__ss_touchLinks", 0) != 0,
              "Craig's real elevator resolves its linked exit by saved UID");
        dispatchPlayerTouches(machine);
        const int pulseErrors = machine.ExecuteString(R"(
            global __ss_touchPotPlaying=ENTITYBASE_IsAnimationLayersPlaying(__ss_touchPlant.basePulseLayers);
            local p=GameSystem.getProcess("Platformer_Main").player;
            local pos=__ss_touchPlant.mainpb.getShapeWorldCenterPos(1);
            p.mainpb.setPos(pos.x,pos.y+__ss_touchPlant.bushWidth*0.47+p.radius-0.01);
            p.mainpb.setVel(0,0);
        )", nullptr, true, "menu-selftest.gm");
        dispatchPlayerTouches(machine);
        const int bushErrors = machine.ExecuteString(R"(
            global __ss_touchBushPlaying=ENTITYBASE_IsAnimationLayersPlaying(__ss_touchPlant.bushPulseLayers) &&
                ENTITYBASE_IsAnimationLayersPlaying(__ss_touchPlant.stemTopPulseLayers);
        )", nullptr, true, "menu-selftest.gm");
        check(pulseErrors == 0 && bushErrors == 0 &&
              fieldFloat(machine.GetGlobals(), &machine, "__ss_touchPotPlaying", 0) != 0 &&
              fieldFloat(machine.GetGlobals(), &machine, "__ss_touchBushPlaying", 0) != 0,
              "real pot and bush contacts start their original separate interaction animations");
    }
    if (frame == 2830) {
        const int errors = machine.ExecuteString(R"(
            local p=GameSystem.getProcess("Platformer_Main").player;
            local e=__ss_touchElevator;
            local pos=e.mainpb.getShapeWorldCenterPos(e.elevatorShapeIndex);
            p.mainpb.setPos(pos);
            p.mainpb.setVel(0,0);
            p.stopHanging();
        )", nullptr, true, "menu-selftest.gm");
        dispatchPlayerTouches(machine);
        const int guardErrors = machine.ExecuteString(R"(
            global __ss_doorStayedIdle=__ss_touchElevator.state.getState()==__ss_touchElevator.IDLE_STATEID;
            local p=GameSystem.getProcess("Platformer_Main").player;
            p.mainpb.setPos(__ss_touchElevator.mainpb.getShapeWorldCenterPos(__ss_touchElevator.guardShapeIndex));
            p.mainpb.setVel(0,0);
        )", nullptr, true, "menu-selftest.gm");
        dispatchPlayerTouches(machine);
        const int stateErrors = machine.ExecuteString(R"(
            global __ss_guardSatDown=__ss_touchElevator.state.getState()==__ss_touchElevator.STUN_STATEID;
            local p=GameSystem.getProcess("Platformer_Main").player;
            local e=__ss_touchElevator;
            p.mainpb.setPos(e.mainpb.getPos().x,e.mainpb.getPos().y+p.radius);
            p.mainpb.setVel(0,0);
        )", nullptr, true, "menu-selftest.gm");
        check(errors == 0 && guardErrors == 0 && stateErrors == 0 &&
              fieldFloat(machine.GetGlobals(), &machine, "__ss_doorStayedIdle", 0) != 0 &&
              fieldFloat(machine.GetGlobals(), &machine, "__ss_guardSatDown", 0) != 0,
              "door sensor overlap alone does not knock down the guard, but an actual guard bump does");
    }
    if (frame > 2830 && frame < 2950) {
        machine.ExecuteString(R"(
            local p=GameSystem.getProcess("Platformer_Main").player;
            if (!p.isEntityControlled()) {
                local e=__ss_touchElevator;
                p.mainpb.setPos(e.configureData.posX,e.configureData.posY+p.radius);
                p.mainpb.setVel(0,0);
            }
        )", nullptr, true, "menu-selftest.gm");
    }
    if (frame == 2890 || frame == 3110) {
        const int errors = machine.ExecuteString(frame == 2890 ? R"(
            global __ss_elevatorOpened=__ss_touchElevator.openPerc==1 &&
                __ss_touchElevator.state.getState()==__ss_touchElevator.STUNIDLE_STATEID;
        )" : R"(
            local m=GameSystem.getProcess("Platformer_Main");
            local p=m.player;
            local e=__ss_touchExit;
            global __ss_elevatorArrived=p.mainpb.getPos().distance(vector2D(e.configureData.posX,e.configureData.posY+p.radius))<1.0 &&
                !p.isEntityControlled() && m.currentScreenX==m.getScreenX(e.configureData.posX) &&
                m.currentScreenY==m.getScreenY(e.configureData.posY);
        )", nullptr, true, "menu-selftest.gm");
        check(errors == 0 && fieldFloat(machine.GetGlobals(), &machine,
              frame == 2890 ? "__ss_elevatorOpened" : "__ss_elevatorArrived", 0) != 0,
              frame == 2890 ? "the bumped guard sits down and the original elevator door finishes opening" :
                              "the closing elevator transports its overlapping player to the linked room and releases control");
    }
    if (frame == 3120) {
        const int errors = machine.ExecuteString(R"(
            global __ss_desk=ENTITYBASE_GetEntityByUID(4033);
            local p=GameSystem.getProcess("Platformer_Main").player;
            p.stopHanging();
            p.mainpb.setPos(__ss_desk.configureData.posX,__ss_desk.configureData.posY+3);
            p.mainpb.setVel(0,0);
        )", nullptr, true, "menu-selftest.gm");
        stepPlayCamera(machine, 0);
        const int drawErrors = machine.ExecuteString(R"(
            ENTITYBASE_DirtyDrawList(__ss_desk);
            __ss_desk.draw();
        )", nullptr, true, "menu-selftest.gm");
        const gmVariable value = machine.GetGlobals()->Get(&machine, "__ss_desk");
        bool tiled = false;
        if (value.m_type == GM_TABLE) {
            auto* desk = (gmTableObject*)GM_MOBJECT(&machine, value.m_value.m_ref);
            const gmVariable animation = desk->Get(&machine, "tileAnim");
            const gmVariable list = desk->Get(&machine, "drawList");
            if (animation.m_type == GM_TABLE && list.m_type == GM_TABLE) {
                auto* anim = (gmTableObject*)GM_MOBJECT(&machine, animation.m_value.m_ref);
                const gmVariable shape = anim->Get(&machine, "_hostShape");
                HostAnim* source = hostAnimFromTable(anim, &machine);
                const auto& tris = listOf((gmTableObject*)GM_MOBJECT(&machine, list.m_value.m_ref)).tris;
                tiled = shape.m_type == GM_TABLE && source && !source->frames.empty() && tris.size() > 2 &&
                    std::any_of(tris.begin(), tris.end(), [&](const RecTri& tri) {
                        return tri.tex == source->frames[source->cur % source->frames.size()];
                    });
            }
        }
        check(errors == 0 && drawErrors == 0 && tiled,
              "the original Craig boardroom desk draws its textured tiled mesh and end piece without getdot failures");
    }
    if (frame == 3130) {
        const int errors = machine.ExecuteString(R"(
            global __ss_controlled=ENTITYBASE_GetEntityByUID(609);
            global __ss_platformController=ENTITYBASE_GetEntityByUID(610);
            global __ss_platformRidingChecked=false;
            local p=GameSystem.getProcess("Platformer_Main").player;
            p.stopHanging();
            p.mainpb.setPos(__ss_platformController.configureData.posX,__ss_platformController.configureData.posY+3);
            p.mainpb.setVel(0,0);
            p.stickyOn=false;
        )", nullptr, true, "menu-selftest.gm");
        stepPlayCamera(machine, 0);
        const int bumpErrors = machine.ExecuteString(R"(
            local p=GameSystem.getProcess("Platformer_Main").player;
            p.mainpb.setPos(__ss_platformController.bodypb.getShapeWorldCenterPos(1));
            p.mainpb.setVel(0,0);
        )", nullptr, true, "menu-selftest.gm");
        dispatchPlayerTouches(machine);
        const int stateErrors = machine.ExecuteString(R"(
            global __ss_controllerWoke=__ss_platformController.state.getState()==__ss_platformController.WAKE_UP_STATEID;
            local p=GameSystem.getProcess("Platformer_Main").player;
            p.mainpb.setPos(__ss_controlled.mainpb.getPos().x,__ss_controlled.mainpb.getPos().y+4);
            p.mainpb.setVel(0,0);
        )", nullptr, true, "menu-selftest.gm");
        check(errors == 0 && bumpErrors == 0 && stateErrors == 0 &&
              fieldFloat(machine.GetGlobals(), &machine, "__ss_controllerWoke", 0) != 0,
              "bumping the real Craig platform controller starts its original wake-up animation");
    }
    if (frame > 3130 && frame < 3400 &&
        fieldFloat(machine.GetGlobals(), &machine, "__ss_platformRidingChecked", 0) == 0) {
        const gmVariable value = machine.GetGlobals()->Get(&machine, "__ss_controlled");
        auto* platform = value.m_type == GM_TABLE ? (gmTableObject*)GM_MOBJECT(&machine, value.m_value.m_ref) : nullptr;
        const gmVariable pb = platform ? platform->Get(&machine, "mainpb") : gmVariable(GM_NULL, 0);
        auto* body = pb.m_type == GM_TABLE ? (gmTableObject*)GM_MOBJECT(&machine, pb.m_value.m_ref) : nullptr;
        if (body && fieldFloat(body, &machine, "vy", 0) < -0.001f) {
            HostGround ground;
            const bool solid = groundGeometry(machine, platform, ground) && ground.shapes.size() == 1;
            const int errors = machine.ExecuteString(R"(
                local p=GameSystem.getProcess("Platformer_Main").player;
                p.stopHanging();
                p.stickyOn=false;
                p.mainpb.setVel(0,0);
            )", nullptr, true, "menu-selftest.gm");
            auto* main = process("Platformer_Main");
            const gmVariable playerValue = main->Get(&machine, "player");
            auto* player = behaviorForEntityShell(&machine, (gmTableObject*)GM_MOBJECT(&machine, playerValue.m_value.m_ref));
            const gmVariable playerPB = player->Get(&machine, "mainpb");
            auto* playerBody = (gmTableObject*)GM_MOBJECT(&machine, playerPB.m_value.m_ref);
            float top = -1.0e9f;
            if (solid)
                for (const auto& point : ground.shapes.front().polygon) top = std::max(top, point.second);
            const float y = top + fieldFloat(player, &machine, "radius", 0.5f);
            const float platformY = fieldFloat(body, &machine, "y", 0);
            playerBody->Set(&machine, "x", gmVariable(fieldFloat(body, &machine, "x", 0)));
            playerBody->Set(&machine, "y", gmVariable(y));
            stepHostMotion(machine, 16);
            const float dy = fieldFloat(body, &machine, "y", 0) - platformY;
            const bool contact = std::any_of(g_playerContacts.begin(), g_playerContacts.end(),
                [&](const PlayerContact& hit) { return hit.ground == platform; });
            check(errors == 0 && solid && dy < 0 && contact &&
                  std::fabs(fieldFloat(playerBody, &machine, "y", 0) - y - dy) < 0.02f,
                  "the original guard-controlled platform descends with a solid surface that carries the real rolling player");
            machine.GetGlobals()->Set(&machine, "__ss_platformRidingChecked", gmVariable(1));
        }
    }
    if (frame == 3400)
        check(fieldFloat(machine.GetGlobals(), &machine, "__ss_platformRidingChecked", 0) != 0,
              "the original controller animation and music-synchronized platform movement complete their activation path");
    if (frame == 3410) {
        // The offline fixture does not consume normal audio, leaving old banks occupied.
        g_audio.stopAll();
        machine.ExecuteString(R"(
            global __ss_roomCabinet=ENTITYBASE_GetEntityByUID(2391);
            local p=GameSystem.getProcess("Platformer_Main").player;
            p.stopHanging();
            p.mainpb.setPos(__ss_roomCabinet.mainpb.getShapeWorldCenterPos(0));
            p.mainpb.setVel(0,0);
        )", nullptr, true, "menu-selftest.gm");
        dispatchPlayerTouches(machine);
        const int errors = machine.ExecuteString(R"(
            global __ss_cabinetVoice=0;
            global __ss_cabinetSoundChecked=false;
            global __ss_cabinetPulsed=__ss_roomCabinet.pulseAnimData[0].anim.isPlaying();
            foreach (b in gTimeStretchBanks) {
                if (?b.voiceID && Audio.isVoiceValid(b.voiceID)) {
                    __ss_cabinetVoice=b.voiceID;
                }
            }
        )", nullptr, true, "menu-selftest.gm");
        check(errors == 0 && fieldFloat(machine.GetGlobals(), &machine, "__ss_cabinetVoice", 0) > 0 &&
              fieldFloat(machine.GetGlobals(), &machine, "__ss_cabinetPulsed", 0) != 0,
              "contact with an original filing cabinet prepares its original drawer tone");
    }
    if (frame > 3410 && frame < 3440 &&
        fieldFloat(machine.GetGlobals(), &machine, "__ss_cabinetSoundChecked", 0) == 0) {
        machine.ExecuteString(R"(
            global __ss_cabinetUnmuted=false;
            foreach (b in gTimeStretchBanks) {
                if (b.voiceID==__ss_cabinetVoice && !?b.stepToUnmute) {
                    __ss_cabinetUnmuted=true;
                }
            }
        )", nullptr, true, "menu-selftest.gm");
        const int voice = (int)fieldFloat(machine.GetGlobals(), &machine, "__ss_cabinetVoice", 0);
        if (voice > 0 && g_audio.alive(voice) && !g_audio.isPaused(voice) &&
            fieldFloat(machine.GetGlobals(), &machine, "__ss_cabinetUnmuted", 0) != 0) {
            for (const int other : g_audio.activeVoices())
                if (other != voice) g_audio.stop(other);
            std::vector<float> pcm(4800 * 2);
            g_audio.mix(pcm.data(), 4800);
            check(std::any_of(pcm.begin(), pcm.end(), [](float v) { return std::fabs(v) > 1.0e-5f; }),
                  "the cabinet tone is audible PCM after its real music-triggered unmute, not just a pulse animation");
            machine.GetGlobals()->Set(&machine, "__ss_cabinetSoundChecked", gmVariable(1));
        }
    }
    if (frame == 3440)
        check(fieldFloat(machine.GetGlobals(), &machine, "__ss_cabinetSoundChecked", 0) != 0,
              "the original cabinet voice reaches its scheduled audible playback");
    if (frame == 3170) {
        const int errors = machine.ExecuteString(R"(
            global __ss_boxSpawner=ENTITYBASE_GetEntityByUID(574);
            local p=GameSystem.getProcess("Platformer_Main").player;
            p.stopHanging();
            p.mainpb.setPos(__ss_boxSpawner.mainpb.getShapeWorldCenterPos(__ss_boxSpawner.bodyShapeIndex));
            p.mainpb.setVel(0,0);
        )", nullptr, true, "menu-selftest.gm");
        dispatchPlayerTouches(machine);
        check(errors == 0, "the real room's crate-spawning person receives the player's bump");
    }
    if (frame == 3190) {
        const int errors = machine.ExecuteString(R"(
            global __ss_roomCrate=__ss_boxSpawner.spawnPlatform.boulder;
            global __ss_roomCrateStartY=__ss_roomCrate.mainpb.getPos().y;
            local p=GameSystem.getProcess("Platformer_Main").player;
            p.mainpb.setPos(100,10);
            p.mainpb.setVel(0,0);
        )", nullptr, true, "menu-selftest.gm");
        check(errors == 0, "the original bumped spawner creates a reusable computer crate");
    }
    if (frame == 3700) {
        const int errors = machine.ExecuteString(R"(
            global __ss_crateFell=__ss_roomCrate.mainpb.getPos().y<__ss_roomCrateStartY-0.25 &&
                __ss_roomCrate.mainpb.getMass()>0 && !__ss_roomCrate.mainpb.isSensor() &&
                MATH_ABS(__ss_roomCrate.mainpb.getVel().y)<0.0001;
            global __ss_crateRestY=__ss_roomCrate.mainpb.getPos().y;
        )", nullptr, true, "menu-selftest.gm");
        check(errors == 0 && fieldFloat(machine.GetGlobals(), &machine, "__ss_crateFell", 0) != 0,
              "the original computer crate becomes solid and falls under its scripted gravity");
    }
    if (frame == 3710) {
        const int errors = machine.ExecuteString(R"(
            local p=GameSystem.getProcess("Platformer_Main").player;
            p.stopHanging();
            p.stickyOn=true;
            p.mainpb.setPos(__ss_roomCrate.mainpb.getPos().x-__ss_roomCrate.width/2-p.radius+0.01,
                __ss_roomCrate.mainpb.getPos().y);
            p.mainpb.setVel(0.005,0);
            global __ss_cratePushX=__ss_roomCrate.mainpb.getPos().x;
        )", nullptr, true, "menu-selftest.gm");
        hostPadButton(SDL_GAMEPAD_BUTTON_DPAD_RIGHT, true);
        check(errors == 0, "the real player reaches the landed crate's side for a pushing interaction");
    }
    if (frame == 3740) {
        hostPadButton(SDL_GAMEPAD_BUTTON_DPAD_RIGHT, false);
        const int errors = machine.ExecuteString(R"(
            global __ss_cratePushed=__ss_roomCrate.mainpb.getPos().x>__ss_cratePushX+0.02;
        )", nullptr, true, "menu-selftest.gm");
        check(errors == 0 && fieldFloat(machine.GetGlobals(), &machine, "__ss_cratePushed", 0) != 0,
              "actual player input pushes the solid computer crate through its original onPush callback");
    }
    if (frame == 3200) {
        const gmVariable value = machine.GetGlobals()->Get(&machine, "__ss_controlled");
        auto* platform = value.m_type == GM_TABLE ? (gmTableObject*)GM_MOBJECT(&machine, value.m_value.m_ref) : nullptr;
        HostGround support;
        const bool solid = platform && groundGeometry(machine, platform, support) && !support.shapes.empty();
        float top = -1.0e9f;
        if (solid)
            for (const auto& point : support.shapes.front().polygon) top = std::max(top, point.second);
        machine.GetGlobals()->Set(&machine, "__ss_crateCarrierTop", gmVariable(top));
        const int errors = machine.ExecuteString(R"(
            local p=GameSystem.getProcess("Platformer_Main").player;
            p.stopHanging();
            p.mainpb.setPos(100,10);
            p.mainpb.setVel(0,0);
            __ss_roomCrate.mainpb.setDir(1,0);
            __ss_roomCrate.mainpb.setRotateVel(0);
            __ss_roomCrate.mainpb.setPos(__ss_controlled.mainpb.getPos().x,
                __ss_crateCarrierTop+__ss_roomCrate.height/2);
            __ss_roomCrate.mainpb.setVel(0,0);
            global __ss_crateCarrierStart=__ss_controlled.mainpb.getPos();
            global __ss_crateCarrierOffset=__ss_roomCrate.mainpb.getPos()-__ss_controlled.mainpb.getPos();
            global __ss_crateRodePlatform=false;
            GameSystem.trace("Craig carry start: platform y ",__ss_controlled.mainpb.getPos().y,
                " vy ",__ss_controlled.mainpb.getVel().y," crate y ",__ss_roomCrate.mainpb.getPos().y,
                " height ",__ss_roomCrate.height);
        )", nullptr, true, "menu-selftest.gm");
        check(solid && errors == 0, "the real spawned crate is placed on the returning platform's actual top surface");
    }
    if (frame > 3200 && frame < 3700) {
        const int errors = machine.ExecuteString(R"(
            global __ss_crateRodePlatform;
            if (__ss_controlled.mainpb.getPos().distance(__ss_crateCarrierStart)>0.1 &&
                (__ss_roomCrate.mainpb.getPos()-__ss_controlled.mainpb.getPos()).distance(__ss_crateCarrierOffset)<0.02) {
                __ss_crateRodePlatform=true;
            }
        )", nullptr, true, "menu-selftest.gm");
        check(errors == 0, "the original moving-platform crate remains available throughout transport");
    }
    if (frame == 3900 || frame == 3950) {
        const int errors = machine.ExecuteString(R"(
            global __ss_platformReturned=__ss_controlled.state.getState()==__ss_controlled.STOP_STATEID &&
                __ss_controlled.mainpb.getPos().distance(__ss_controlled.startPosition)<0.02 &&
                __ss_controlled.mainpb.getMass()==0 && __ss_controlled.mainpb.getSpeed()==0;
        )", nullptr, true, "menu-selftest.gm");
        check(errors == 0 && fieldFloat(machine.GetGlobals(), &machine, "__ss_platformReturned", 0) != 0,
              frame == 3900 ? "the controlled platform completes its real descent/wait/return cycle at its starting position" :
                              "the returned platform stays at its starting position instead of drifting into the ceiling");
    }
    if (frame == 3700) {
        const int errors = machine.ExecuteString(R"(
            global __ss_crateCarryWorked=__ss_crateRodePlatform &&
                (__ss_roomCrate.mainpb.getPos()-__ss_controlled.mainpb.getPos()).distance(__ss_crateCarrierOffset)<0.02 &&
                __ss_roomCrate.mainpb.getSpeed()<0.0001;
            GameSystem.trace("Craig carry end: moved ",__ss_crateRodePlatform,
                " offset error ",(__ss_roomCrate.mainpb.getPos()-__ss_controlled.mainpb.getPos()).distance(__ss_crateCarrierOffset),
                " speed ",__ss_roomCrate.mainpb.getSpeed()," crate y ",__ss_roomCrate.mainpb.getPos().y);
        )", nullptr, true, "menu-selftest.gm");
        check(errors == 0 && fieldFloat(machine.GetGlobals(), &machine, "__ss_crateCarryWorked", 0) != 0,
              "the original Craig1 crate rides the returning platform and stops on it without drifting");
    }
    if (frame == 3970) {
        const int errors = machine.ExecuteString(R"(
            SAVEDATAHELPER_GetLevelData().baseFilename="craig2";
            local m=GameSystem.startNewProcessList("Platformer_Main",true);
            GameSystem.runProcess("ControllerConfig");
            m.configure("Platformer/levels","craig2","play");
            m.setFileArea(0);
        )", nullptr, true, "menu-selftest.gm");
        check(errors == 0, "the Craig interaction fixture loads the original second stage");
    }
    if (frame == 4320) {
        const int errors = machine.ExecuteString(R"(
            global __ss_catDoor=ENTITYBASE_GetEntityByUID(12272);
            global __ss_catGuard=ENTITYBASE_GetEntityByUID(12273);
            global __ss_doorCat=ENTITYBASE_GetEntityByUID(12274);
            global __ss_catPlatform=ENTITYBASE_GetEntityByUID(12276);
            global __ss_catController=ENTITYBASE_GetEntityByUID(12277);
            global __ss_platformCat=ENTITYBASE_GetEntityByUID(12278);
            local p=GameSystem.getProcess("Platformer_Main").player;
            p.stopHanging();
            p.mainpb.setPos(__ss_doorCat.configureData.posX-3.5,__ss_doorCat.configureData.posY+p.radius);
            p.mainpb.setVel(0,0);
            p.stickyOn=false;
        )", nullptr, true, "menu-selftest.gm");
        stepPlayCamera(machine, 0);
        check(errors == 0, "the real player enters the room with the two cat-operated mechanisms");
    }
    if (frame == 4330 || frame == 4331) {
        const int errors = machine.ExecuteString(R"(
            global __ss_decorDesk=ENTITYBASE_GetEntityByUID(12221);
            global __ss_decorPC=ENTITYBASE_GetEntityByUID(12222);
        )", nullptr, true, "menu-selftest.gm");
        auto* main = process("Platformer_Main");
        if (main) stepScriptedEntityDraw(machine, gmVariable(main));
        for (const char* name : {"__ss_decorDesk", "__ss_decorPC"}) {
            const gmVariable value = machine.GetGlobals()->Get(&machine, name);
            auto* entity = value.m_type == GM_TABLE ? (gmTableObject*)GM_MOBJECT(&machine, value.m_value.m_ref) : nullptr;
            const gmVariable draw = entity ? entity->Get(&machine, "drawList") : gmVariable(GM_NULL, 0);
            std::vector<RecTri> triangles;
            if (draw.m_type == GM_TABLE)
                triangles = drawListTriangles(drawListIndex((gmTableObject*)GM_MOBJECT(&machine, draw.m_value.m_ref)));
            check(errors == 0 && std::any_of(triangles.begin(), triangles.end(), [](const RecTri& tri) { return tri.tex > 0; }),
                  !std::strcmp(name, "__ss_decorDesk") ? "the original Craig2 desk mesh remains textured across cached frames" :
                                                       "an original Craig2 computer retains its textured animation layers");
        }
    }
    if (frame == 4350 || frame == 4365 || frame == 4420) {
        const int errors = machine.ExecuteString(R"(
            global __ss_decorClock=ENTITYBASE_GetEntityByUID(12402);
        )", nullptr, true, "menu-selftest.gm");
        const gmVariable value = machine.GetGlobals()->Get(&machine, "__ss_decorClock");
        auto* clock = value.m_type == GM_TABLE ? (gmTableObject*)GM_MOBJECT(&machine, value.m_value.m_ref) : nullptr;
        auto animation = [&](const char* key) -> HostAnim* {
            const gmVariable data = clock ? clock->Get(&machine, key) : gmVariable(GM_NULL, 0);
            if (data.m_type != GM_TABLE) return nullptr;
            const gmVariable layer = ((gmTableObject*)GM_MOBJECT(&machine, data.m_value.m_ref))->Get(0);
            if (layer.m_type != GM_TABLE) return nullptr;
            const gmVariable anim = ((gmTableObject*)GM_MOBJECT(&machine, layer.m_value.m_ref))->Get(&machine, "anim");
            return anim.m_type == GM_TABLE ? hostAnimFromTable((gmTableObject*)GM_MOBJECT(&machine, anim.m_value.m_ref), &machine) : nullptr;
        };
        const HostAnim* idle = animation("idleAnimData");
        const HostAnim* pulse = animation("pulseAnimData");
        check(errors == 0 && idle && pulse && idle->cur == 0 && idle->playMs == 0 &&
              (frame == 4365 ? pulse->playing && pulse->cur > 0 : !pulse->playing),
              "the original elevator clock stays static at idle, spins only during its timed pulse, then returns to idle");
        if (frame == 4350) check(!failed(callMethod(machine, value, "pulse", nullptr, 0, nullptr)),
                                 "the real clock accepts its original pulse callback");
    }
    if (frame == 4710) {
        const int errors = machine.ExecuteString(R"(
            local p=GameSystem.getProcess("Platformer_Main").player;
            p.stopHanging();
            p.mainpb.setPos(173,17);
            p.mainpb.setVel(0,0);
            global __ss_decorMainframe=ENTITYBASE_GetEntityByUID(12789);
        )", nullptr, true, "menu-selftest.gm");
        stepPlayCamera(machine, 0);
        check(errors == 0, "the Craig graphics fixture enters the original mainframe-computer room");
    }
    if (frame == 4720 || frame == 4721) {
        auto* main = process("Platformer_Main");
        if (main) stepScriptedEntityDraw(machine, gmVariable(main));
        const gmVariable value = machine.GetGlobals()->Get(&machine, "__ss_decorMainframe");
        auto* entity = value.m_type == GM_TABLE ? (gmTableObject*)GM_MOBJECT(&machine, value.m_value.m_ref) : nullptr;
        const gmVariable draw = entity ? entity->Get(&machine, "drawList") : gmVariable(GM_NULL, 0);
        std::vector<RecTri> triangles;
        if (draw.m_type == GM_TABLE)
            triangles = drawListTriangles(drawListIndex((gmTableObject*)GM_MOBJECT(&machine, draw.m_value.m_ref)));
        check(std::any_of(triangles.begin(), triangles.end(), [](const RecTri& tri) { return tri.tex > 0; }),
              "the original mainframe computer resolves late-built child graphics and retains them on later frames");
    }
    if (frame == 4730 || frame == 4750 || frame == 4770 || frame == 4780) {
        const int errors = machine.ExecuteString(frame == 4730 ? R"(
            local p=GameSystem.getProcess("Platformer_Main").player;
            p.stopHanging();
            p.mainpb.setPos(60,17);
            p.mainpb.setVel(0,0);
        )" : frame == 4750 ? R"(
            local p=GameSystem.getProcess("Platformer_Main").player;
            p.stopHanging();
            p.mainpb.setPos(333,17);
            p.mainpb.setVel(0,0);
        )" : frame == 4770 ? R"(
            local p=GameSystem.getProcess("Platformer_Main").player;
            p.stopHanging();
            p.mainpb.setPos(210,40);
            p.mainpb.setVel(0,0);
        )" : R"(
            local p=GameSystem.getProcess("Platformer_Main").player;
            p.stopHanging();
            p.mainpb.setPos(250,20);
            p.mainpb.setVel(0,0);
        )", nullptr, true, "menu-selftest.gm");
        stepPlayCamera(machine, 0);
        check(errors == 0, "the Craig graphics fixture enters the original chart and background-computer rooms");
    }
    if (frame == 4731 || frame == 4732 || frame == 4751 || frame == 4752 ||
        frame == 4771 || frame == 4772 || frame == 4781 || frame == 4782 || frame == 5360 || frame == 5361) {
        auto* main = process("Platformer_Main");
        if (main) stepScriptedEntityDraw(machine, gmVariable(main));
        const bool piles = frame >= 4750 && frame < 4770;
        const bool fallingRoom = frame >= 5360;
        const bool mainframes = frame >= 4770 && !fallingRoom;
        const std::vector<int> uids = fallingRoom ?
            std::vector<int>{706, 709, 10845, 10849, 10857, 10858, 10859, 10860, 10861, 10862,
                             10863, 10866, 10881, 10896, 11957, 12008, 12069, 12070, 12071,
                             12056, 12121, 12122, 12123} :
            frame >= 4780 ? std::vector<int>{14152, 14153, 14154, 14155, 14156} :
            frame >= 4770 ? std::vector<int>{11024, 11025, 11027, 11028, 11060} :
            piles ? std::vector<int>{13811, 13812, 13814, 13822, 13837} :
                    std::vector<int>{11959, 12097, 12098, 12099, 12100, 12101, 12102, 12108, 12111};
        const float playerZ = fieldFloat(machine.GetGlobals(), &machine, "PLAYER_Z", 0);
        const float noteZ = fieldFloat(machine.GetGlobals(), &machine, "PLAYER_MODE_NOTE_Z", playerZ);
        const float enemyZ = fieldFloat(machine.GetGlobals(), &machine, "CRAIG_DRONES_Z", playerZ);
        const float backgroundZ = fieldFloat(machine.GetGlobals(), &machine, "BG_Z", 0);
        int drawn = 0, behindPlayer = 0, visible = 0;
        for (const int uid : uids) {
            const gmVariable arg(uid);
            gmVariable value;
            value.Nullify();
            callMethod(machine, gmVariable(machine.GetGlobals()), "ENTITYBASE_GetEntityByUID", &arg, 1, &value);
            auto* entity = value.m_type == GM_TABLE ? (gmTableObject*)GM_MOBJECT(&machine, value.m_value.m_ref) : nullptr;
            const gmVariable draw = entity ? entity->Get(&machine, "drawList") : gmVariable(GM_NULL, 0);
            std::vector<RecTri> triangles;
            if (draw.m_type == GM_TABLE)
                triangles = drawListTriangles(drawListIndex((gmTableObject*)GM_MOBJECT(&machine, draw.m_value.m_ref)));
            if (std::any_of(triangles.begin(), triangles.end(), [](const RecTri& tri) { return tri.tex > 0; })) ++drawn;
            size_t visibleSamples = 0;
            std::unordered_set<int> textureEvidence;
            for (const auto& tri : triangles) {
                if (tri.tex <= 0) continue;
                const HostAnim* source = nullptr;
                size_t sourceFrame = 0;
                for (const auto& anim : g_hostAnims) {
                    const auto found = std::find(anim.frames.begin(), anim.frames.end(), tri.tex);
                    if (found == anim.frames.end()) continue;
                    sourceFrame = (size_t)(found - anim.frames.begin());
                    if (sourceFrame >= anim.index.size() || anim.index[sourceFrame].empty()) continue;
                    source = &anim;
                    break;
                }
                if (!source || sourceFrame >= source->frameW.size() || sourceFrame >= source->frameH.size()) continue;
                const int width = source->frameW[sourceFrame], height = source->frameH[sourceFrame];
                if (fallingRoom && source->path.find("/CraigSauce/computers/") != std::string::npos)
                    check(source->srcW == width && source->srcH == height,
                          "the falling-room PNG-backed PCs retain their original pixel aspect and physical dimensions");
                std::vector<uint8_t> rgba;
                applyIndexedPalette(rgba, source->index[sourceFrame], width, height, source->pal);
                const auto& a = tri.v[0];
                const auto& b = tri.v[1];
                const auto& c = tri.v[2];
                const float determinant = (b.v-c.v)*(a.u-c.u)+(c.u-b.u)*(a.v-c.v);
                if (std::fabs(determinant) < 0.000001f) continue;
                int alphaLeft = width, alphaBottom = height, alphaRight = -1, alphaTop = -1;
                for (int y = 0; y < height; ++y) {
                    for (int x = 0; x < width; ++x) {
                        if (rgba[((size_t)y * width + x) * 4 + 3] < 32) continue;
                        alphaLeft = std::min(alphaLeft, x);
                        alphaBottom = std::min(alphaBottom, y);
                        alphaRight = std::max(alphaRight, x);
                        alphaTop = std::max(alphaTop, y);
                        const float u = (x + 0.5f) / width, v = (y + 0.5f) / height;
                        const float wa = ((b.v-c.v)*(u-c.u)+(c.u-b.u)*(v-c.v))/determinant;
                        const float wb = ((c.v-a.v)*(u-c.u)+(a.u-c.u)*(v-c.v))/determinant;
                        const float wc = 1-wa-wb;
                        if (wa < 0 || wb < 0 || wc < 0 || wa*a.a+wb*b.a+wc*c.a < 0.1f) continue;
                        const float px = wa*a.x+wb*b.x+wc*c.x;
                        const float py = wa*a.y+wb*b.y+wc*c.y;
                        if (px >= tri.left && px <= tri.right && py >= tri.bottom && py <= tri.top) ++visibleSamples;
                    }
                }
                if (frame % 10 == 1 && textureEvidence.insert(tri.tex).second)
                    std::fprintf(stdout, "Craig FSA art: uid=%d asset=%s frame=%zu size=%dx%d source=%dx%d alphaBounds=%d,%d..%d,%d\n",
                                 uid, source->path.c_str(), sourceFrame, width, height, source->srcW, source->srcH,
                                 alphaLeft, alphaBottom, alphaRight, alphaTop);
            }
            if (visibleSamples >= 16) ++visible;
            std::fprintf(stdout, "Craig actual art: frame=%d uid=%d on-screen nontransparent samples=%zu\n",
                         frame, uid, visibleSamples);
            if (!triangles.empty() && std::all_of(triangles.begin(), triangles.end(),
                                                [&](const RecTri& tri) {
                                                    return tri.z > backgroundZ &&
                                                        tri.z < std::min({playerZ, noteZ, enemyZ});
                                                })) ++behindPlayer;
            if (triangles.empty())
                std::fprintf(stdout, "Craig background art: frame=%d uid=%d has no draw triangles\n", frame, uid);
        }
        const int expected = (int)uids.size();
        check(drawn == expected, fallingRoom ?
              "the actual falling-crate room loads all saved PCs, shelves, servers, desk and controller artwork" : mainframes ?
              "the other original Craig2 PC rooms retain their distinct textured mainframe styles on successive frames" : piles ?
              "all five original Craig2 background PC piles render on first and subsequent room frames" :
              "the original Craig2 charts retain their selected textured styles on successive frames");
        check(visible == expected,
              "each original Craig2 artwork entity has palette-expanded opaque pixels inside its transformed viewport");
        if (!mainframes && !fallingRoom) check(behindPlayer == expected, piles ?
              "the authored background PC pile depth stays above wallpaper but behind notes, player and Craig enemies" :
              "the authored chart depth stays above wallpaper but behind notes, player and Craig enemies");
        std::fprintf(stdout, "Craig background art: frame=%d type=%s textured=%d visible=%d behind=%d expected=%d\n",
                     frame, fallingRoom ? "falling-crate room" : mainframes ? "mainframes" : piles ? "piles" : "charts",
                     drawn, visible, behindPlayer, expected);
    }
    if (frame == 4340 || frame == 4500) {
        const int errors = machine.ExecuteString(frame == 4340 ? R"(
            global __ss_activeCat=__ss_doorCat;
            global __ss_doorCatStart=__ss_activeCat.mainpb.getPos().x;
            global __ss_catOpenedDoor=false;
            global __ss_catGuardLinked=__ss_catGuard.parentEntity==__ss_catDoor;
        )" : R"(
            global __ss_activeCat=__ss_platformCat;
            global __ss_platformCatStart=__ss_activeCat.mainpb.getPos().x;
            global __ss_catMovedPlatform=false;
            global __ss_catPlatformStart=__ss_catPlatform.mainpb.getPos();
        )", nullptr, true, "menu-selftest.gm");
        check(errors == 0, "cat interaction tracking begins from the cat's original unmodified position");
    }
    if (frame >= 4340 && frame < 4700) {
        const int errors = machine.ExecuteString(R"(
            global __ss_catOpenedDoor;
            global __ss_catMovedPlatform;
            local c=__ss_activeCat;
            local p=GameSystem.getProcess("Platformer_Main").player;
            p.stopHanging();
            p.mainpb.setPos(c.mainpb.getPos().x-3.5,c.startingPos.y+p.radius);
            p.mainpb.setVel(0,0);
            p.stickyOn=false;
            if (__ss_catDoor.mainpb.isSensor() && !__ss_catGuard.doorClosed) { __ss_catOpenedDoor=true; }
            if (?__ss_catPlatformStart && !__ss_catController.sleeping &&
                __ss_catPlatform.mainpb.getPos().distance(__ss_catPlatformStart)>0.1) { __ss_catMovedPlatform=true; }
        )", nullptr, true, "menu-selftest.gm");
        check(errors == 0, "the player approaches from behind without moving the cat or activating its mechanism directly");
        if (frame % 40 == 0) {
            machine.ExecuteString(R"(
                GameSystem.trace("Craig cat: x ",__ss_activeCat.mainpb.getPos().x,
                    " y ",__ss_activeCat.mainpb.getPos().y," vx ",__ss_activeCat.mainpb.getVel().x,
                    " state ",__ss_activeCat.state.getState()," substate ",__ss_activeCat.substate.getState(),
                    " guard ",__ss_catGuard.state.getState()," door ",__ss_catDoor.state.getState(),
                    " controller ",__ss_catController.state.getState()," opened ",__ss_catOpenedDoor,
                    " platform moved ",__ss_catMovedPlatform);
            )", nullptr, true, "menu-selftest.gm");
        }
    }
    if (frame == 4490 || frame == 4690) {
        const int errors = machine.ExecuteString(frame == 4490 ? R"(
            global __ss_catDoorWorked=__ss_catGuardLinked && __ss_catOpenedDoor &&
                __ss_doorCat.mainpb.getPos().x>__ss_doorCatStart+1.5;
        )" : R"(
            global __ss_catPlatformWorked=__ss_catMovedPlatform &&
                __ss_platformCat.mainpb.getPos().x>__ss_platformCatStart+1.5;
        )", nullptr, true, "menu-selftest.gm");
        check(errors == 0 && fieldFloat(machine.GetGlobals(), &machine,
              frame == 4490 ? "__ss_catDoorWorked" : "__ss_catPlatformWorked", 0) != 0,
              frame == 4490 ? "the fleeing cat bumps the real guard and opens the linked door's solid body" :
                              "the second fleeing cat wakes the real controller and moves its linked platform");
    }
    if (frame == 5200) {
        const int errors = machine.ExecuteString(R"(
            global __ss_tipSpawner=ENTITYBASE_GetEntityByUID(706);
            global __ss_fallingCrateFell=false;
            global __ss_fallingCrateTurned=false;
            local p=GameSystem.getProcess("Platformer_Main").player;
            p.stopHanging();
            p.stickyOn=false;
            p.mainpb.setPos(60,17);
            p.mainpb.setVel(0,0);
        )", nullptr, true, "menu-selftest.gm");
        stepPlayCamera(machine, 0);
        stepHostMotion(machine, 0.001f);
        check(errors == 0, "the real player reaches Craig2's original ceiling-crate room");
    }
    if (frame == 5205) {
        const int errors = machine.ExecuteString(R"(
            local p=GameSystem.getProcess("Platformer_Main").player;
            p.stopHanging();
            p.mainpb.setPos(__ss_tipSpawner.mainpb.getShapeWorldCenterPos(__ss_tipSpawner.bodyShapeIndex));
            p.mainpb.setVel(0,0);
        )", nullptr, true, "menu-selftest.gm");
        dispatchPlayerTouches(machine);
        machine.ExecuteString(R"(
            local p=GameSystem.getProcess("Platformer_Main").player;
            p.stopHanging();
            p.mainpb.setPos(60,17);
            p.mainpb.setVel(0,0);
        )", nullptr, true, "menu-selftest.gm");
        stepHostMotion(machine, 0.001f);
        check(errors == 0, "bumping the original Craig2 spawner releases its ceiling crate without scripting the crate's trajectory");
    }
    if (frame == 5225) {
        const int errors = machine.ExecuteString(R"(
            global __ss_tipCrate=__ss_tipSpawner.spawnPlatform.boulder;
            global __ss_fallingCrateStartY=__ss_tipCrate.mainpb.getPos().y;
            global __ss_fallingCrateStartDir=__ss_tipCrate.mainpb.getDir();
        )", nullptr, true, "menu-selftest.gm");
        check(errors == 0, "the original ceiling spawner creates its live computer crate");
    }
    if (frame > 5225 && frame <= 5700) {
        const int errors = machine.ExecuteString(R"(
            global __ss_fallingCrateFell;
            global __ss_fallingCrateTurned;
            if (__ss_tipCrate.mainpb.getMass()>0) {
                if (__ss_tipCrate.mainpb.getPos().y<__ss_fallingCrateStartY-0.25) {
                    __ss_fallingCrateFell=true;
                }
                if (__ss_tipCrate.mainpb.getDir().distance(__ss_fallingCrateStartDir)>0.3) {
                    __ss_fallingCrateTurned=true;
                }
            }
        )", nullptr, true, "menu-selftest.gm");
        check(errors == 0, "the original falling crate remains available through its physical interactions");
    }
    if (frame == 5700) {
        check(fieldFloat(machine.GetGlobals(), &machine, "__ss_fallingCrateFell", 0) != 0 &&
              fieldFloat(machine.GetGlobals(), &machine, "__ss_fallingCrateTurned", 0) != 0,
              "the real Craig2 ceiling crate falls and turns through native contact response rather than remaining rotation-locked");
    }
    if (frame == 5750) {
        int compressedLevels = 0, decodedLevels = 0;
        for (const auto& path : g_vfs->list()) {
            if (!path.ends_with(".json.z") && !path.ends_with(".xml.z")) continue;
            const auto bytes = g_vfs->read(path);
            if (!bytes || bytes->size() < 2 || (*bytes)[0] != 0x78) continue;
            ++compressedLevels;
            const auto text = g_vfs->readText(path);
            const size_t first = text ? text->find_first_not_of(" \t\r\n") : std::string::npos;
            if (first != std::string::npos && ((*text)[first] == '{' || (*text)[first] == '<')) ++decodedLevels;
        }
        check(compressedLevels > 0 && decodedLevels == compressedLevels,
              "all real level JSON/XML payloads retaining inner zlib decode as text after PSARC extraction");
        const int errors = machine.ExecuteString(R"(
            foreach (name in {"beckCities","colinFactory","colinUnderwater"}) {
                global __ss_compressedLevel=GameMonkeyScript.loadTableFromCompressedJsonFile(
                    "Platformer/levels/"+name+".json.z");
                assert(tableCount(__ss_compressedLevel.entities)>0);
                __ss_compressedLevel=null;
            }
        )", nullptr, true, "menu-selftest.gm");
        check(errors == 0, "previously compressed Beck and Colin levels expose their actual entity tables to retail loading");
        std::fprintf(stdout, "Compressed level data: decoded=%d expected=%d\n", decodedLevels, compressedLevels);
    }
    if (frame == 5770) {
        const int errors = machine.ExecuteString(R"(
            GameSystem.startNewProcessList("Platformer_MainMenu5");
        )", nullptr, true, "menu-selftest.gm");
        check(errors == 0, "returning from Craig recreates the campaign menu for Beck loading");
    }
    if (frame == 5890) {
        const int errors = machine.ExecuteString(R"(
            local c=GameSystem.getProcess("Platformer_MainMenu5_CampaignScreen");
            global __ss_beckSelected=false;
            for (album=0;album<tableCount(c.albumList);album+=1) {
                local record=c.albumList[album];
                for (track=0;track<tableCount(record.tracks);track+=1) {
                    if (record.tracks[track].baseFilename=="beckCities") {
                        SAVEDATAHELPER_UnlockTrack(record.recordName,"beckCities","Cities",false);
                        c.setCurrentAlbumByIndex(album);
                        c.recordPlayer.setupRecord();
                        c.recordPlayer.selectGroove(track);
                        c.playCurrentTrack();
                        __ss_beckSelected=true;
                    }
                }
            }
        )", nullptr, true, "menu-selftest.gm");
        check(errors == 0 && fieldFloat(machine.GetGlobals(), &machine, "__ss_beckSelected", 0) != 0,
              "the original campaign action selects Beck Cities with real track metadata");
    }
    if (frame == 6070 || frame == 6071) hostKey(SDL_SCANCODE_RETURN, frame == 6070);
    if (frame == 6160) {
        const gmVariable active = machine.GetGlobals()->Get(&machine, "__ss_active");
        check(levelStarted(machine, active), "Beck Cities finishes campaign loading and starts gameplay");
        std::vector<gmVariable> wreckingBalls;
        collectEntitiesByType(&machine, "Platformer_EntityPacks_HappyAfricaWreckingBall", wreckingBalls);
        bool configured = !wreckingBalls.empty();
        for (const gmVariable& value : wreckingBalls) {
            auto* ball = (gmTableObject*)GM_MOBJECT(&machine, value.m_value.m_ref);
            configured = configured && ball->Get(&machine, "chainpb").m_type == GM_TABLE &&
                ball->Get(&machine, "ballAnim").m_type == GM_TABLE &&
                fieldFloat(ball, &machine, "numCraneSegments", 0) > 0 &&
                std::abs(fieldFloat(ball, &machine, "craneLengthToChainLengthRatio", 0) - std::sqrt(0.5f)) < 0.0001f;
        }
        check(configured, "all real Beck wrecking balls finish their original constructor and configuration");
        std::fprintf(stdout, "Beck wrecking balls configured: %zu\n", wreckingBalls.size());
    }
    if (frame == 6165 || frame == 6175 || frame == 6185 || frame == 6197 || frame == 6198 || frame == 6200) {
        const int uid = frame == 6165 ? 476 : frame == 6175 ? 411 : frame == 6185 ? 1748 :
                        frame == 6197 ? 5067 : frame == 6200 ? 483 : 802;
        machine.GetGlobals()->Set(&machine, "__ss_buildingUID", gmVariable(uid));
        const int errors = machine.ExecuteString(R"(
            global __ss_building=ENTITYBASE_GetEntityByUID(__ss_buildingUID);
            local m=GameSystem.getProcess("Platformer_Main");
            local p=m.player;
            if (p.isDead()) {
                m.respawnPlayer();
            }
            p.finishRespawning();
            p.stopHanging();
            p.stickyOn=false;
            p.mainpb.setPos(__ss_building.configureData.posX,__ss_building.configureData.posY+1);
            p.mainpb.setVel(0,0);
        )", nullptr, true, "menu-selftest.gm");
        stepPlayCamera(machine, 0);
        const gmVariable value = machine.GetGlobals()->Get(&machine, "__ss_building");
        auto* building = value.m_type == GM_TABLE ?
            behaviorForEntityShell(&machine, (gmTableObject*)GM_MOBJECT(&machine, value.m_value.m_ref)) : nullptr;
        HostGround surface;
        const bool solid = building && groundGeometry(machine, building, surface) && !surface.shapes.empty();
        check(errors == 0 && solid, "each real Beck building, chimney and radio tower exposes its authored solid collision shapes");
        if (solid) {
            if (frame == 6197 || frame == 6198)
                check(surface.shapes.size() == (frame == 6197 ? 14 : 1),
                      "Beck chimney entrance sensors and radio-tower bounce sensors are not solid support surfaces");
            // Isolate the chimney outline from the building and lethal spikes enclosing it.
            const bool underside = frame == 6197;
            float roofX = 0, roofY = underside ? 1.0e9f : -1.0e9f, nx = 0, ny = 1;
            for (const auto& shape : surface.shapes) {
                if (shape.radius > 0 && shape.y + shape.radius > roofY) {
                    roofX = shape.x;
                    roofY = shape.y + shape.radius;
                    nx = 0;
                    ny = 1;
                }
                for (size_t i = 0; i < shape.polygon.size(); ++i) {
                    const auto a = shape.polygon[i], b = shape.polygon[(i + 1) % shape.polygon.size()];
                    const float length = std::hypot(b.first - a.first, b.second - a.second);
                    if (length < 0.0001f || std::abs(b.first - a.first) < 0.0001f) continue;
                    const float y = (a.second + b.second) * 0.5f;
                    if (underside ? y >= roofY : y <= roofY) continue;
                    roofX = (a.first + b.first) * 0.5f;
                    roofY = y;
                    const float sign = (b.first > a.first ? 1.0f : -1.0f) * (underside ? -1.0f : 1.0f);
                    nx = -(b.second - a.second) / length * sign;
                    ny = (b.first - a.first) / length * sign;
                }
            }
            const gmVariable main = levelMain(&machine);
            auto* level = main.m_type == GM_TABLE ? (gmTableObject*)GM_MOBJECT(&machine, main.m_value.m_ref) : nullptr;
            const gmVariable player = level ? level->Get(&machine, "player") : gmVariable(GM_NULL, 0);
            auto* behavior = player.m_type == GM_TABLE ?
                behaviorForEntityShell(&machine, (gmTableObject*)GM_MOBJECT(&machine, player.m_value.m_ref)) : nullptr;
            const gmVariable body = behavior ? behavior->Get(&machine, "mainpb") : gmVariable(GM_NULL, 0);
            if (body.m_type == GM_TABLE) {
                auto* pb = (gmTableObject*)GM_MOBJECT(&machine, body.m_value.m_ref);
                const float radius = fieldFloat(behavior, &machine, "radius", 0.25f);
                setFloatField(pb, &machine, "x", roofX + nx * (radius + 0.15f));
                setFloatField(pb, &machine, "y", roofY + ny * (radius + 0.15f));
                setFloatField(pb, &machine, "vx", -nx * 0.02f);
                setFloatField(pb, &machine, "vy", -ny * 0.02f);
                const gmVariable world = machine.GetGlobals()->Get(&machine, "__ss_all");
                if (underside) {
                    machine.GetGlobals()->Set(&machine, "__ss_beckStructureWorld", world);
                    auto* fixture = machine.AllocTableObject();
                    fixture->Set(&machine, 0, gmVariable(behavior));
                    fixture->Set(&machine, 1, gmVariable(building));
                    machine.GetGlobals()->Set(&machine, "__ss_all", gmVariable(fixture));
                }
                bool supported = false;
                for (int step = 0; step < 10 && !supported; ++step) {
                    stepHostMotion(machine, 16);
                    supported = std::any_of(g_playerContacts.begin(), g_playerContacts.end(),
                        [&](const PlayerContact& contact) { return contact.ground == building; });
                }
                if (underside) {
                    machine.GetGlobals()->Set(&machine, "__ss_all", world);
                    machine.GetGlobals()->Set(&machine, "__ss_beckStructureWorld", gmVariable(GM_NULL, 0));
                }
                check(supported, "the real rolling player collides with original Beck building roofs, chimney outlines and radio-tower heads");
                std::fprintf(stdout, "Beck structure support: uid=%d shapes=%zu supported=%d\n",
                             uid, surface.shapes.size(), supported ? 1 : 0);
            } else check(false, "Beck structure checks retain the actual player body");
        }
    }
    if (frame == 6190) {
        int errors = machine.ExecuteString(R"(
                    global __ss_beckAhhh=ENTITYBASE_GetEntityByUID(688);
                    local p=GameSystem.getProcess("Platformer_Main").player;
                    p.stopHanging();
                    p.stickyOn=false;
                    p.mainpb.setPos(__ss_beckAhhh.configureData.posX,__ss_beckAhhh.configureData.posY);
                    p.mainpb.setVel(0,0);
                )",
                                           nullptr, true, "menu-selftest.gm");
        stepPlayCamera(machine, 0);
        errors += machine.ExecuteString(R"(
                    local e=__ss_beckAhhh;
                    local p=GameSystem.getProcess("Platformer_Main").player;
                    p.mainpb.setPos(e.mainpb.getShapeWorldCenterPos(0));
                    e.state.changeState(e.BLOWING_STATEID);
                    assert(e.state.getState()==e.BLOWING_STATEID);
                    global __ss_ahhhWarped=p.mainpb.getPos().distance(e.mainpb.getShapeWorldCenterPos(0))>0.1;
                    e.onMusicTrigger(0,0x20,0x60,0x60);
                )",
                                        nullptr, true, "menu-selftest.gm");
        const gmVariable value = machine.GetGlobals()->Get(&machine, "__ss_beckAhhh");
        auto *cloud = value.m_type == GM_TABLE
                          ? behaviorForEntityShell(&machine, (gmTableObject *)GM_MOBJECT(&machine, value.m_value.m_ref))
                          : nullptr;
        HostGround hidden;
        check(errors == 0 && cloud && fieldFloat(machine.GetGlobals(), &machine, "__ss_ahhhWarped", 0) != 0 &&
                  !groundGeometry(machine, cloud, hidden),
              "the fourth-screen Ahhh cloud safely displaces an overlapping player and becomes non-solid when its "
              "music phase ends");
        errors += machine.ExecuteString(R"(
                    local e=__ss_beckAhhh;
                    e.state.changeState(e.IDLE_STATEID);
                    e.onMusicTrigger(0x1a,0x3a,0x7a,0x7a);
                    assert(e.state.getState()==e.GROWING_STATEID);
                )",
                                        nullptr, true, "menu-selftest.gm");
        stepHostAnims((cloud ? fieldFloat(cloud, &machine, "growingSteps", 6) : 6) * g_seqMs + 1);
        errors += machine.ExecuteString(R"(
                    __ss_beckAhhh.update(1);
                    assert(__ss_beckAhhh.state.getState()==__ss_beckAhhh.BLOWING_STATEID);
                )",
                                        nullptr, true, "menu-selftest.gm");
        HostGround visible;
        const bool solid = cloud && groundGeometry(machine, cloud, visible) && !visible.shapes.empty();
        check(errors == 0 && solid, "the real Ahhh growing animation restores its authored solid platform");
        if (solid) {
            const auto &shape = visible.shapes.front();
            float top = -1.0e9f;
            for (const auto &point : shape.polygon)
                top = std::max(top, point.second);
            machine.GetGlobals()->Set(&machine, "__ss_ahhhLandX", gmVariable(shape.x));
            machine.GetGlobals()->Set(&machine, "__ss_ahhhLandY", gmVariable(top));
            errors += machine.ExecuteString(R"(
                        local p=GameSystem.getProcess("Platformer_Main").player;
                        p.mainpb.setPos(__ss_ahhhLandX,__ss_ahhhLandY+p.radius+0.15);
                        p.mainpb.setVel(0,-0.01);
                    )",
                                            nullptr, true, "menu-selftest.gm");
            bool landed = false;
            for (int step = 0; step < 10 && !landed; ++step) {
                stepHostMotion(machine, 16);
                landed = std::any_of(g_playerContacts.begin(), g_playerContacts.end(),
                                     [&](const PlayerContact &contact) { return contact.ground == cloud; });
            }
            check(errors == 0 && landed,
                  "the real rolling player lands on the fourth-screen Ahhh platform while it is visible");
            errors += machine.ExecuteString(R"(
                        local p=GameSystem.getProcess("Platformer_Main").player;
                        global __ss_ahhhSupportedY=p.mainpb.getPos().y;
                        __ss_beckAhhh.onMusicTrigger(0,0x20,0x60,0x60);
                        p.mainpb.setVel(0,-0.01);
                    )",
                                            nullptr, true, "menu-selftest.gm");
            stepHostMotion(machine, 16);
            errors += machine.ExecuteString(R"(
                        assert(GameSystem.getProcess("Platformer_Main").player.mainpb.getPos().y<__ss_ahhhSupportedY-0.1);
                    )",
                                            nullptr, true, "menu-selftest.gm");
            check(errors == 0 && std::none_of(g_playerContacts.begin(), g_playerContacts.end(),
                                              [&](const PlayerContact &contact) { return contact.ground == cloud; }),
                  "the real player loses support when the Ahhh platform disappears instead of standing on an invisible "
                  "surface");
        }
    }
    if (frame == 6195) {
        g_audio.close();
        g_audio.stopAll();
        const int savedStep = g_seqStep;
        const double savedAcc = g_seqAcc;
        g_seqStep = 7;
        g_seqAcc = 0;
        const int errors = machine.ExecuteString(R"(
                    global __ss_ahhhGate=MainSequencer.getMSPerStep()*9;
                    __ss_beckAhhh.onMusicTrigger(7,7,7,7);
                )",
                                                 nullptr, true, "menu-selftest.gm");
        const auto voices = g_audio.activeVoices();
        check(errors == 0 && voices.size() == 1,
              "the original fourth-screen Ahhh music trigger prepares one shared song-loop voice");
        if (voices.size() == 1) {
            const int voice = voices.front();
            const int frames = (int)std::ceil(fieldFloat(machine.GetGlobals(), &machine, "__ss_ahhhGate", 0) * 48.0);
            const int preRoll = (int)std::ceil(g_seqMs * 48);
            if (frames > preRoll + 1) {
                std::vector<float> pcm((size_t)frames * 2);
                g_audio.mix(pcm.data(), preRoll);
                stepSequencer(machine, (float)g_seqMs + 0.01f);
                for (int other : g_audio.activeVoices())
                    if (other != voice)
                        g_audio.stop(other);
                g_audio.mix(pcm.data(), frames - preRoll - 1);
                check(g_audio.alive(voice) && std::any_of(pcm.begin(), pcm.begin() + (frames - preRoll - 1) * 2,
                                                          [](float v) { return std::fabs(v) > 1.0e-5f; }),
                      "the original sequencer unmutes the real Beck loop into audible PCM for its scheduled gate");
                g_audio.mix(pcm.data(), 2);
                check(!g_audio.alive(voice) && pcm[2] == 0 && pcm[3] == 0,
                      "the real Beck loop ends at its nine-step gate instead of overlapping subsequent loop restarts");
            } else
                check(false, "the original Beck loop supplies a positive playback gate");
        }
        g_seqStep = savedStep;
        g_seqAcc = savedAcc;
        check(g_audio.open(), "the audio device resumes after deterministic Beck loop inspection");
    }
    if (frame == 6198) {
        const gmVariable value = machine.GetGlobals()->Get(&machine, "__ss_building");
        auto* tower = value.m_type == GM_TABLE ?
            behaviorForEntityShell(&machine, (gmTableObject*)GM_MOBJECT(&machine, value.m_value.m_ref)) : nullptr;
        const gmVariable shell = tower ? tower->Get(&machine, "Entity") : gmVariable(GM_NULL, 0);
        const gmVariable data = tower ? tower->Get(&machine, "gd") : gmVariable(GM_NULL, 0);
        const gmVariable sequence = data.m_type == GM_TABLE ?
            ((gmTableObject*)GM_MOBJECT(&machine, data.m_value.m_ref))->Get(&machine, "sequence") : gmVariable(GM_NULL, 0);
        bool animated = shell.m_type == GM_TABLE && sequence.m_type == GM_TABLE;
        int transitions = 0;
        if (animated) {
            machine.ExecuteString(R"(
                local p=GameSystem.getProcess("Platformer_Main").player;
                p.stopHanging();
                p.mainpb.setPos(180,20);
                p.mainpb.setVel(0,0);
            )", nullptr, true, "menu-selftest.gm");
            auto* events = (gmTableObject*)GM_MOBJECT(&machine, sequence.m_value.m_ref);
            for (int step = 0; step < 32; ++step) {
                const gmVariable args[] = {gmVariable(step), gmVariable(step), gmVariable(step), gmVariable(step)};
                animated = !failed(callMethod(machine, shell, "onMusicTrigger", args, 4, nullptr)) && animated;
                const gmVariable event = events->Get(step);
                if (event.m_type != GM_TABLE) continue;
                auto* cue = (gmTableObject*)GM_MOBJECT(&machine, event.m_value.m_ref);
                const gmVariable name = cue->Get(&machine, "animName");
                const gmVariable expected = name.m_type == GM_STRING ? tower->Get(name) : gmVariable(GM_NULL, 0);
                const gmVariable selected = tower->Get(&machine, "currAnim");
                auto* animation = expected.m_type == GM_TABLE ?
                    hostAnimFromTable((gmTableObject*)GM_MOBJECT(&machine, expected.m_value.m_ref), &machine) : nullptr;
                animated = animated && animation && selected.m_type == GM_TABLE &&
                    selected.m_value.m_ref == expected.m_value.m_ref;
                if (!animation) continue;
                animated = animated && animation->frames.size() > 1 && animation->playing &&
                    std::fabs(animation->playMs - g_seqMs) < 0.01;
                stepHostAnims((float)g_seqMs * 0.6f);
                animated = animated && animation->cur > 0;
                callMethod(machine, shell, "draw", nullptr, 0, nullptr);
                const gmVariable list = tower->Get(&machine, "drawList");
                const auto triangles = list.m_type == GM_TABLE ?
                    drawListTriangles(drawListIndex((gmTableObject*)GM_MOBJECT(&machine, list.m_value.m_ref))) :
                    std::vector<RecTri>{};
                const int texture = animation->frames[(size_t)animation->cur];
                animated = animated && texture > 0 && std::any_of(triangles.begin(), triangles.end(),
                    [&](const RecTri& tri) { return tri.tex == texture; });
                ++transitions;
            }
        }
        check(animated && transitions == 7,
              "the original radio tower selects and renders every expanding/retracting wave animation on its music cues without missing-animation exceptions");
        std::fprintf(stdout, "Beck radio waves: transitions=%d animated=%d\n", transitions, animated ? 1 : 0);
    }
    if (frame == 6199) {
        int errors = machine.ExecuteString(R"(
            global __ss_beckExpander=ENTITYBASE_GetEntityByUID(853);
            local p=GameSystem.getProcess("Platformer_Main").player;
            p.mainpb.setPos(220,10);
            p.mainpb.setVel(0,0);
        )", nullptr, true, "menu-selftest.gm");
        stepPlayCamera(machine, 0);
        errors += machine.ExecuteString(R"(
            __ss_beckExpander.onMusicTrigger(0,0,0,0);
            assert(__ss_beckExpander.fireAnim.isPlaying());
            assert(__ss_beckExpander.fireAnim==__ss_beckExpander.Entity["fireAnim"]);
            assert(__ss_beckExpander.bombAnim==__ss_beckExpander.Entity["bombAnim"]);
        )", nullptr, true, "menu-selftest.gm");
        const gmVariable value = machine.GetGlobals()->Get(&machine, "__ss_beckExpander");
        auto* entity = value.m_type == GM_TABLE ?
            behaviorForEntityShell(&machine, (gmTableObject*)GM_MOBJECT(&machine, value.m_value.m_ref)) : nullptr;
        const gmVariable fire = entity ? entity->Get(&machine, "fireAnim") : gmVariable(GM_NULL, 0);
        auto* animation = fire.m_type == GM_TABLE ?
            hostAnimFromTable((gmTableObject*)GM_MOBJECT(&machine, fire.m_value.m_ref), &machine) : nullptr;
        stepHostAnims((float)g_seqMs);
        check(errors == 0 && animation && animation->playing && animation->cur > 0 &&
              std::fabs(animation->playMs - g_seqMs * 3) < 0.01,
              "the original growing-circle hazard finds its shell-installed fire/bomb animations and plays its music-triggered fire without getdot exceptions");
        std::fprintf(stdout, "Beck growing-circle fire: animated=%d\n", animation && animation->cur > 0 ? 1 : 0);
        stepScriptedEntityDraw(machine, levelMain(&machine));
        const gmVariable list = entity ? entity->Get(&machine, "drawList") : gmVariable(GM_NULL, 0);
        const gmVariable bomb = entity ? entity->Get(&machine, "bombAnim") : gmVariable(GM_NULL, 0);
        auto* bombAnimation = bomb.m_type == GM_TABLE ?
            hostAnimFromTable((gmTableObject*)GM_MOBJECT(&machine, bomb.m_value.m_ref), &machine) : nullptr;
        const int fireTexture = animation && !animation->frames.empty() ? animation->frames[animation->cur] : 0;
        const int bombTexture = bombAnimation && !bombAnimation->frames.empty() ?
            bombAnimation->frames[bombAnimation->cur] : 0;
        float geometryZ = -1.0e9f, fireZ = -1.0e9f, bombZ = -1.0e9f;
        bool untinted = true;
        if (list.m_type == GM_TABLE) {
            for (const auto& triangle : drawListTriangles(drawListIndex(
                     (gmTableObject*)GM_MOBJECT(&machine, list.m_value.m_ref)))) {
                if (triangle.tex == fireTexture || triangle.tex == bombTexture) {
                    for (const auto& vertex : triangle.v)
                        untinted = untinted && vertex.r == 1 && vertex.g == 1 && vertex.b == 1;
                    if (triangle.tex == fireTexture) fireZ = triangle.z;
                    else bombZ = triangle.z;
                } else geometryZ = std::max(geometryZ, triangle.z);
            }
        }
        check(fireTexture > 0 && bombTexture > 0 && fireZ > geometryZ && bombZ > fireZ,
              "the original expander draws its flames above all growing geometry and its bomb above the flames");
        check(untinted, "expander animation palettes are not tinted by the preceding red procedural outlines");
        std::fprintf(stdout, "Beck expander layers: geometry=%.6f fire=%.6f bomb=%.6f untinted=%d\n",
                     geometryZ, fireZ, bombZ, untinted ? 1 : 0);
    }
    if (frame == 6201) {
        int errors = machine.ExecuteString(R"(
            local m=GameSystem.getProcess("Platformer_Main");
            local p=m.player;
            if (p.isDead()) { m.respawnPlayer(); }
            p.finishRespawning();
            p.stopHanging();
            p.mainpb.setPos(650,10);
            p.mainpb.setVel(0,0);
            global __ss_edgeBomb=ENTITYBASE_GetEntityByUID(2219);
        )", nullptr, true, "menu-selftest.gm");
        stepPlayCamera(machine, 0);
        errors += machine.ExecuteString(R"(
            assert(__ss_edgeBomb.configureData.posY>GameSystem.getProcess("Platformer_Main").getScreenHeight());
            assert(__ss_edgeBomb.isOnCurrentScreen());
            assert(__ss_edgeBomb.getAudibilityPerc()==1);
        )", nullptr, true, "menu-selftest.gm");
        for (int step = 0; step < 32; ++step) stepSequencer(machine, (float)g_seqMs);
        errors += machine.ExecuteString(R"(
            assert(__ss_edgeBomb.fireAnim.isPlaying());
            assert(__ss_edgeBomb.state.stateData[__ss_edgeBomb.IDLE_STATEID].targetKillRadius>__ss_edgeBomb.baseRadius);
        )", nullptr, true, "menu-selftest.gm");
        check(errors == 0, "a visible bomb centered above the screen receives real sequencer cues and grows without visiting the neighboring screen");
    }
    if (frame == 6202) {
        int errors = machine.ExecuteString(R"(
            local m=GameSystem.getProcess("Platformer_Main");
            local p=m.player;
            if (p.isDead()) { m.respawnPlayer(); }
            p.finishRespawning();
            p.stopHanging();
            global __ss_tunnel=ENTITYBASE_GetEntityByUID(5067);
            p.mainpb.setPos(230,15);
            p.mainpb.setVel(0,0);
        )", nullptr, true, "menu-selftest.gm");
        stepPlayCamera(machine, 0);
        errors += machine.ExecuteString(R"(
            local p=GameSystem.getProcess("Platformer_Main").player;
            local s=__ss_tunnel.playerSensors[0];
            p.mainpb.setPos(__ss_tunnel.PhysicsData.getBody(s.pbID).getPos());
            p.logicalDir=s.inDir;
            p.dirPerc=0;
        )", nullptr, true, "menu-selftest.gm");
        g_touches.clear();
        dispatchPlayerTouches(machine);
        errors += machine.ExecuteString(R"(
            assert(!?__ss_tunnel.attachedPlayer);
            GameSystem.getProcess("Platformer_Main").player.dirPerc=1;
        )", nullptr, true, "menu-selftest.gm");
        dispatchPlayerTouches(machine);
        errors += machine.ExecuteString(R"(
            assert(?__ss_tunnel.attachedPlayer);
            local p=GameSystem.getProcess("Platformer_Main").player;
            assert(p.isEntityControlled());
            global __ss_tunnelEntryPos=p.mainpb.getPos();
            __ss_tunnel.update(1);
            assert(p.Entity.isInvisible());
        )", nullptr, true, "menu-selftest.gm");
        stepHostMotion(machine, 16);
        errors += machine.ExecuteString(R"(
            local p=GameSystem.getProcess("Platformer_Main").player;
            assert((p.mainpb.getPos()-__ss_tunnelEntryPos).length()<0.001);
        )", nullptr, true, "menu-selftest.gm");
        check(errors == 0, "the real screen-edge tunnel captures a player moving into its original entrance sensor");
        for (int step = 0; step < 32; ++step) stepSequencer(machine, (float)g_seqMs);
        errors = machine.ExecuteString(R"(
            local m=GameSystem.getProcess("Platformer_Main");
            local p=m.player;
            local out=__ss_tunnel.PhysicsData.getBody(__ss_tunnel.playerSensors[1].pbID).getPos();
            assert(!?__ss_tunnel.attachedPlayer);
            assert(!p.isEntityControlled());
            assert(!p.Entity.isInvisible());
            assert((p.mainpb.getPos()-out).length()<p.radius);
            assert(m.getScreenX(p.mainpb.getPos().x)==6);
        )", nullptr, true, "menu-selftest.gm");
        stepPlayCamera(machine, 0);
        errors += machine.ExecuteString(R"(
            assert(GameSystem.getProcess("Platformer_Main").currentScreenX==6);
        )", nullptr, true, "menu-selftest.gm");
        check(errors == 0, "the original music cue releases the tunnel player on the next screen");
    }
    if (frame == 6203) {
        int errors = machine.ExecuteString(R"(
            local m=GameSystem.getProcess("Platformer_Main");
            local p=m.player;
            p.mainpb.setPos(450,15);
            p.mainpb.setVel(0,0);
            global __ss_missile=ENTITYBASE_GetEntityByUID(1024);
        )", nullptr, true, "menu-selftest.gm");
        stepPlayCamera(machine, 0);
        errors += machine.ExecuteString(R"(
            __ss_missile.mainpb.setPos(__ss_missile.position);
            __ss_missile.onPulse();
            __ss_missile.update(16);
            assert(__ss_missile.mainpb.getVel().x>0);
            global __ss_missileTravelMS=GameSystem.getProcess("Platformer_Main").getScreenWidth()/
                __ss_missile.mainpb.getVel().x;
        )", nullptr, true, "menu-selftest.gm");
        const gmVariable missileValue = machine.GetGlobals()->Get(&machine, "__ss_missile");
        auto* missile = missileValue.m_type == GM_TABLE ?
            behaviorForEntityShell(&machine, (gmTableObject*)GM_MOBJECT(&machine, missileValue.m_value.m_ref)) : nullptr;
        const float travelMs = fieldFloat(machine.GetGlobals(), &machine, "__ss_missileTravelMS", 0);
        for (float elapsed = 0; missile && elapsed < travelMs && fieldFloat(missile, &machine, "dirSign", 1) > 0;
             elapsed += 16)
            stepHostMotion(machine, 16);
        errors += machine.ExecuteString(R"(
            assert(__ss_missile.dirSign==-1);
            assert(__ss_missile.state.getState()==__ss_missile.TURN_STATE);
            assert(__ss_missile.mainpb.getPos().x<468.438);
        )", nullptr, true, "menu-selftest.gm");
        stepHostAnims((float)g_seqMs * 4 + 1);
        errors += machine.ExecuteString(R"(
            __ss_missile.update(1);
            assert(__ss_missile.turnAnim.isReversed());
        )", nullptr, true, "menu-selftest.gm");
        stepHostAnims((float)g_seqMs * 4 + 1);
        errors += machine.ExecuteString(R"(
            __ss_missile.update(1);
            assert(__ss_missile.state.getState()==__ss_missile.IDLE_STATE);
            __ss_missile.onPulse();
            __ss_missile.update(16);
            assert(__ss_missile.mainpb.getVel().x<0);
            global __ss_missileTurnX=__ss_missile.mainpb.getPos().x;
        )", nullptr, true, "menu-selftest.gm");
        stepHostMotion(machine, 32);
        errors += machine.ExecuteString(R"(
            assert(__ss_missile.mainpb.getPos().x<__ss_missileTurnX);
            assert(__ss_missile.dirSign==-1);
        )", nullptr, true, "menu-selftest.gm");
        check(errors == 0, "the real rhythmic missile hits a screen wall, plays both turn-animation halves and resumes in the opposite direction");
    }
    if (frame == 6204) {
        std::vector<gmVariable> words;
        collectEntitiesByType(&machine, "Platformer_EntityPacks_HappyAfricaALittle", words);
        check(!words.empty(), "Beck Cities contains the original animated word block");
        if (words.empty()) return;
        machine.GetGlobals()->Set(&machine, "__ss_words", words.front());
        int errors = machine.ExecuteString(R"(
            local m=GameSystem.getProcess("Platformer_Main");
            local p=m.player;
            if (p.isDead()) { m.respawnPlayer(); }
            p.finishRespawning();
            p.stopHanging();
            p.mainpb.setPos(__ss_words.configureData.posX,__ss_words.configureData.posY+1);
            p.mainpb.setVel(0,0);
        )", nullptr, true, "menu-selftest.gm");
        stepPlayCamera(machine, 0);
        errors += machine.ExecuteString(R"(
            global __ss_wordWorld=__ss_all;
            global __ss_wordPlayer=GameSystem.getProcess("Platformer_Main").player;
            global __ss_all={__ss_wordPlayer._hostBehavior,__ss_words};
            local i;
            for (i=0;i<__ss_words.PhysicsData.getNumBodies();i+=1) {
                __ss_words.PhysicsData.getBody(i).setVel(0,0);
            }
            __ss_words.mainpb.setIsSensor(false);
            __ss_words.losepb.setIsSensor(true);
            for (i=0;i<5;i+=1) { __ss_words.breakLetters[i].body.setIsSensor(true); }
            __ss_wordPlayer.stickyOn=false;
        )", nullptr, true, "menu-selftest.gm");
        auto* entity = (gmTableObject*)GM_MOBJECT(&machine, words.front().m_value.m_ref);
        const gmVariable player = machine.GetGlobals()->Get(&machine, "__ss_wordPlayer");
        auto* behavior = player.m_type == GM_TABLE ?
            behaviorForEntityShell(&machine, (gmTableObject*)GM_MOBJECT(&machine, player.m_value.m_ref)) : nullptr;
        const gmVariable body = behavior ? behavior->Get(&machine, "mainpb") : gmVariable(GM_NULL, 0);
        auto* pb = body.m_type == GM_TABLE ? (gmTableObject*)GM_MOBJECT(&machine, body.m_value.m_ref) : nullptr;
        for (const char* state : {"IDLE_MOVE_STATEID", "TURN_STATEID", "IDLE_BREAK_STATEID", "HURT_STATEID", "LOSE_STATEID"}) {
            const gmVariable stateName(machine.AllocStringObject(state));
            machine.GetGlobals()->Set(&machine, "__ss_wordState", stateName);
            errors += machine.ExecuteString(R"(
                __ss_words.state.changeState(__ss_words[__ss_wordState]);
            )", nullptr, true, "menu-selftest.gm");
            HostGround surface;
            const bool solid = groundGeometry(machine, entity, surface);
            check(errors == 0 && solid && surface.shapes.size() == (!std::strcmp(state, "IDLE_BREAK_STATEID") ? 5u : 1u),
                  "the original word block exposes only the current solid main body, broken letters or lose platform");
            if (!solid || !pb) continue;
            float roofX = 0, roofY = -1.0e9f;
            for (const auto& shape : surface.shapes) {
                for (size_t i = 0; i < shape.polygon.size(); ++i) {
                    const auto a = shape.polygon[i], b = shape.polygon[(i + 1) % shape.polygon.size()];
                    const float y = (a.second + b.second) * 0.5f;
                    if (std::abs(b.first - a.first) < 0.0001f || y <= roofY) continue;
                    roofX = (a.first + b.first) * 0.5f;
                    roofY = y;
                }
            }
            const float radius = fieldFloat(behavior, &machine, "radius", 0.25f);
            setFloatField(pb, &machine, "x", roofX);
            setFloatField(pb, &machine, "y", roofY + radius + 0.1f);
            setFloatField(pb, &machine, "vx", 0);
            setFloatField(pb, &machine, "vy", -0.01f);
            stepHostMotion(machine, 32);
            check(std::any_of(g_playerContacts.begin(), g_playerContacts.end(),
                [&](const PlayerContact& contact) { return contact.ground == entity; }),
                  "the real rolling player lands on each original word-block solid phase");
        }
        errors += machine.ExecuteString(R"(
            __ss_words.losepb.setIsSensor(true);
            __ss_words.state.changeState(__ss_words.HURT_STATEID);
            local p=__ss_wordPlayer;
            p.mainpb.setPos(__ss_words.mainpb.getPos()+vector2D(0,__ss_words.height/2+p.radius-0.01));
            p.mainpb.setVel(0,0);
            assert(!p.isDead());
        )", nullptr, true, "menu-selftest.gm");
        g_touches.clear();
        dispatchPlayerTouches(machine);
        errors += machine.ExecuteString(R"(
            assert(!__ss_wordPlayer.isDead());
            local hurt=__ss_words.state.stateData[__ss_words.HURT_STATEID];
            hurt.hurtTimeStamp=GameSystem.getMSSincePlayStart()-hurt.startHurtTime-1;
            __ss_words.update(1);
            assert(hurt.isHurting());
            assert(hurt.colours[0]=="danger_out" && hurt.colours[1]=="danger_fill");
        )", nullptr, true, "menu-selftest.gm");
        dispatchPlayerTouches(machine);
        errors += machine.ExecuteString(R"(
            assert(__ss_wordPlayer.isDead());
            global __ss_all=__ss_wordWorld;
            global __ss_wordWorld=null;
        )", nullptr, true, "menu-selftest.gm");
        check(errors == 0, "sustained word-block contact is harmless before the retail red interval and lethal when that interval starts");
    }
    if (frame == 6205) {
        std::vector<gmVariable> cranes;
        collectEntitiesByType(&machine, "Platformer_EntityPacks_HappyAfricaWreckingBall", cranes);
        for (const auto& value : cranes) {
            machine.GetGlobals()->Set(&machine, "__ss_crane", value);
            int errors = machine.ExecuteString(R"(
                local m=GameSystem.getProcess("Platformer_Main");
                local p=m.player;
                if (p.isDead()) { m.respawnPlayer(); }
                p.finishRespawning();
                p.stopHanging();
                p.mainpb.setPos(__ss_crane.configureData.posX,__ss_crane.configureData.posY+1);
                p.mainpb.setVel(0,0);
            )", nullptr, true, "menu-selftest.gm");
            stepPlayCamera(machine, 0);
            errors += machine.ExecuteString(R"(
                global __ss_craneWorld=__ss_all;
                global __ss_cranePlayer=GameSystem.getProcess("Platformer_Main").player;
                global __ss_all={__ss_cranePlayer._hostBehavior,__ss_crane};
                __ss_cranePlayer.mainpb.setPos(__ss_crane.position+vector2D(20,10));
                __ss_cranePlayer.mainpb.setVel(0,0);
                __ss_cranePlayer.stickyOn=false;
            )", nullptr, true, "menu-selftest.gm");
            auto* crane = (gmTableObject*)GM_MOBJECT(&machine, value.m_value.m_ref);
            const gmVariable chain = crane->Get(&machine, "chainpb");
            auto* chainBody = chain.m_type == GM_TABLE ?
                (gmTableObject*)GM_MOBJECT(&machine, chain.m_value.m_ref) : nullptr;
            float minimum = 1.0e9f, maximum = -1.0e9f;
            bool follows = chainBody != nullptr;
            for (int step = 0; step < 32; ++step) {
                const gmVariable cue[] = {gmVariable(step), gmVariable(step), gmVariable(step), gmVariable(step)};
                const gmVariable dt((float)g_seqMs);
                follows = !failed(callMethod(machine, value, "onMusicTrigger", cue, 4, nullptr)) && follows;
                follows = !failed(callMethod(machine, value, "update", &dt, 1, nullptr)) && follows;
                stepHostMotion(machine, (float)g_seqMs);
                const float angle = fieldFloat(chainBody, &machine, "ang", 0);
                minimum = std::min(minimum, angle);
                maximum = std::max(maximum, angle);
                const float expected = fieldFloat(crane, &machine, "amplitude", 0) *
                    std::cos(6.2831853f * (step + 1) / 32);
                follows = follows && std::fabs(angle - expected) < 0.001f;
            }
            check(errors == 0 && follows && maximum - minimum > 0.1f,
                  "each original crane swings its live chain and ball through a full music-synchronized cycle");
            HostGround ground;
            const bool solid = groundGeometry(machine, crane, ground);
            const gmVariable primary = crane->Get(&machine, "mainpb");
            auto* craneBody = primary.m_type == GM_TABLE ?
                (gmTableObject*)GM_MOBJECT(&machine, primary.m_value.m_ref) : nullptr;
            check(solid && ground.hangable && ground.shapes.size() ==
                  (size_t)fieldFloat(crane, &machine, "numCraneSegments", 0) + 1 &&
                  std::all_of(ground.shapes.begin(), ground.shapes.end(),
                      [&](const HostShape& shape) { return shape.body == craneBody && !shape.sensor; }),
                  "the original crane truck and every arm segment are sticky support, but its cable and lethal ball are not");
            const gmVariable player = machine.GetGlobals()->Get(&machine, "__ss_cranePlayer");
            auto* playerBehavior = player.m_type == GM_TABLE ?
                behaviorForEntityShell(&machine, (gmTableObject*)GM_MOBJECT(&machine, player.m_value.m_ref)) : nullptr;
            const gmVariable playerBody = playerBehavior ? playerBehavior->Get(&machine, "mainpb") : gmVariable(GM_NULL, 0);
            auto* pb = playerBody.m_type == GM_TABLE ?
                (gmTableObject*)GM_MOBJECT(&machine, playerBody.m_value.m_ref) : nullptr;
            if (solid && ground.shapes.size() > 1 && pb) {
                const auto& arm = ground.shapes.back().polygon;
                const auto a = arm[1], b = arm[2];
                const float length = std::hypot(b.first - a.first, b.second - a.second);
                const float tx = (b.first - a.first) / length, ty = (b.second - a.second) / length;
                const float radius = fieldFloat(playerBehavior, &machine, "radius", 0.25f);
                setFloatField(pb, &machine, "x", (a.first + b.first) * 0.5f + ty * (radius + 0.1f));
                setFloatField(pb, &machine, "y", (a.second + b.second) * 0.5f - tx * (radius + 0.1f));
                setFloatField(pb, &machine, "vx", 0);
                setFloatField(pb, &machine, "vy", 0);
                errors += machine.ExecuteString(R"(
                    __ss_cranePlayer.stickyOn=true;
                    __ss_cranePlayer.msSinceJump=1000;
                    __ss_cranePlayer.logicalDir=vector2D(0,1);
                    __ss_cranePlayer.dirPerc=1;
                )", nullptr, true, "menu-selftest.gm");
                stepHostMotion(machine, 16);
                const float x = fieldFloat(pb, &machine, "x", 0), y = fieldFloat(pb, &machine, "y", 0);
                for (int step = 0; step < 4; ++step) stepHostMotion(machine, 16);
                const float distance = (fieldFloat(pb, &machine, "x", 0) - x) * tx +
                    (fieldFloat(pb, &machine, "y", 0) - y) * ty;
                check(distance > 0.05f && std::any_of(g_playerContacts.begin(), g_playerContacts.end(),
                    [&](const PlayerContact& contact) { return contact.ground == crane; }),
                      "held up input climbs the original sloped crane arm while retaining sticky contact");
                g_touches.clear();
                dispatchPlayerTouches(machine);
                errors += machine.ExecuteString(R"(
                    assert(!__ss_cranePlayer.isDead());
                    __ss_cranePlayer.stickyOn=false;
                    __ss_cranePlayer.mainpb.setPos(__ss_crane.chainpb.getShapeWorldCenterPos(2));
                    __ss_cranePlayer.mainpb.setVel(0,0);
                )", nullptr, true, "menu-selftest.gm");
                dispatchPlayerTouches(machine);
                errors += machine.ExecuteString(R"(
                    assert(__ss_cranePlayer.isDead());
                )", nullptr, true, "menu-selftest.gm");
                check(errors == 0, "the original truck and arm are harmless but contact with the live swinging ball is lethal");
            }
            const gmVariable data = crane->Get(&machine, "configureData");
            auto* configure = data.m_type == GM_TABLE ? (gmTableObject*)GM_MOBJECT(&machine, data.m_value.m_ref) : nullptr;
            std::fprintf(stdout, "Beck crane: uid=%d swing=%.3f follows=%d support=%zu\n",
                         (int)(configure ? fieldFloat(configure, &machine, "uid", 0) : 0),
                         maximum - minimum, follows ? 1 : 0, ground.shapes.size());
            errors += machine.ExecuteString(R"(
                global __ss_all=__ss_craneWorld;
                global __ss_craneWorld=null;
            )", nullptr, true, "menu-selftest.gm");
            check(errors == 0, "the crane fixture restores the retail entity registry");
        }
    }
    if (frame == 6206) {
        int errors = machine.ExecuteString(R"(
            global __ss_radio=ENTITYBASE_GetEntityByUID(802);
            local m=GameSystem.getProcess("Platformer_Main");
            local p=m.player;
            if (p.isDead()) { m.respawnPlayer(); }
            p.finishRespawning();
            p.stopHanging();
            p.mainpb.setPos(__ss_radio.configureData.posX,__ss_radio.configureData.posY);
            p.mainpb.setVel(0,0);
        )", nullptr, true, "menu-selftest.gm");
        stepPlayCamera(machine, 0);
        errors += machine.ExecuteString(R"(
            local p=GameSystem.getProcess("Platformer_Main").player;
            local edge=__ss_radio.radius*1.3+p.radius;
            p.mainpb.setPos(__ss_radio.mainpb.getPos()+vector2D(edge+0.1,0));
            p.mainpb.setVel(0,0);
            __ss_radio.onMusicTrigger(4,4,4,4);
            assert(p.mainpb.getVel().length()<0.001);
        )", nullptr, true, "menu-selftest.gm");
        check(errors == 0, "radio-wave pulses do not push a player outside the actual circular sensor");
        errors = machine.ExecuteString(R"(
            local p=GameSystem.getProcess("Platformer_Main").player;
            local edge=__ss_radio.radius*1.3+p.radius;
            p.mainpb.setPos(__ss_radio.mainpb.getPos()+vector2D(edge-0.01,0));
            p.mainpb.setVel(0,0);
            __ss_radio.onMusicTrigger(4,4,4,4);
            assert(p.mainpb.getVel().x>0.01);
            p.mainpb.setCategoriesToCollideWith(0);
            p.mainpb.setVel(0,0);
            __ss_radio.onMusicTrigger(4,4,4,4);
            assert(p.mainpb.getVel().length()<0.001);
            p.mainpb.setCategoriesToCollideWith(ALL_COLLISION_CATEGORIES);
        )", nullptr, true, "menu-selftest.gm");
        check(errors == 0, "the real radio wave pushes on sensor contact but respects the player's collision mask");
    }
    if (frame == 6207) {
        for (const char* type : {"Platformer_EntityPacks_HappyAfricaVerseGuyOne", "Platformer_EntityPacks_HappyAfricaVerseGuyTwo"}) {
            std::vector<gmVariable> singers;
            collectEntitiesByType(&machine, type, singers);
            if (singers.empty()) { check(false, "the original Beck lyric emitter is available"); continue; }
            machine.GetGlobals()->Set(&machine, "__ss_singer", singers.front());
            int errors = machine.ExecuteString(R"(
                local p=GameSystem.getProcess("Platformer_Main").player;
                p.mainpb.setPos(__ss_singer.configureData.posX,__ss_singer.configureData.posY+5);
                p.mainpb.setVel(0,0);
            )", nullptr, true, "menu-selftest.gm");
            stepPlayCamera(machine, 0);
            const gmVariable dt(250.0f);
            for (const char* file : {"07e_verse_1_1_waiting.fsa", "07e_verse_2_6_outside.fsa", "07e_verse_5_5_fault.fsa"}) {
                machine.GetGlobals()->Set(&machine, "__ss_lyricFile", gmVariable(machine.AllocStringObject(file)));
                errors += machine.ExecuteString(R"(
                    __ss_singer.shoot(__ss_lyricFile,true);
                    foreach (e in __ss_singer.bulletCache.elist) {
                        if (e.bulletCache_used) { global __ss_lyric=e; }
                    }
                )", nullptr, true, "menu-selftest.gm");
                const gmVariable value = machine.GetGlobals()->Get(&machine, "__ss_lyric");
                auto* lyric = value.m_type == GM_TABLE ?
                    behaviorForEntityShell(&machine, (gmTableObject*)GM_MOBJECT(&machine, value.m_value.m_ref)) : nullptr;
                bool positioned = lyric != nullptr;
                for (int sample = 0; sample < 3 && lyric; ++sample) {
                    stepScriptedEntityDraw(machine, levelMain(&machine));
                    const gmVariable list = lyric->Get(&machine, "drawList");
                    const gmVariable body = lyric->Get(&machine, "mainpb");
                    auto* pb = body.m_type == GM_TABLE ? (gmTableObject*)GM_MOBJECT(&machine, body.m_value.m_ref) : nullptr;
                    const auto triangles = list.m_type == GM_TABLE ?
                        drawListTriangles(drawListIndex((gmTableObject*)GM_MOBJECT(&machine, list.m_value.m_ref))) :
                        std::vector<RecTri>{};
                    const float scale = fieldFloat(lyric, &machine, "imageScale", 0) *
                        fieldFloat(lyric, &machine, "fadeTime", 0) / fieldFloat(lyric, &machine, "timeAlive", 1);
                    const float width = fieldFloat(lyric, &machine, "idleAnimWidth", 0) * scale;
                    const float height = fieldFloat(lyric, &machine, "idleAnimHeight", 0) * scale;
                    if (triangles.size() == 2 && pb) {
                        const auto a = triangles[0].v[0], b = triangles[0].v[1], c = triangles[0].v[2];
                        const float angle = fieldFloat(pb, &machine, "ang", 0);
                        const float centerX = (a.x + c.x) * 0.5f, centerY = (a.y + c.y) * 0.5f;
                        positioned = positioned && std::fabs(std::hypot(b.x-a.x,b.y-a.y)-width)<0.01f &&
                            std::fabs(std::hypot(c.x-b.x,c.y-b.y)-height)<0.01f &&
                            std::fabs(centerX-(fieldFloat(pb,&machine,"x",0)-std::sin(angle)*height/2))<0.01f &&
                            std::fabs(centerY-(fieldFloat(pb,&machine,"y",0)+std::cos(angle)*height/2))<0.01f;
                        std::fprintf(stdout, "Beck lyric: %s sample=%d width=%.3f expected=%.3f center=%.2f,%.2f body=%.2f,%.2f\n",
                                     file, sample, std::hypot(b.x-a.x,b.y-a.y), width, centerX, centerY,
                                     fieldFloat(pb,&machine,"x",0), fieldFloat(pb,&machine,"y",0));
                    } else positioned = false;
                    callMethod(machine, value, "update", &dt, 1, nullptr);
                    stepHostMotion(machine, 250);
                }
                check(errors == 0 && positioned, "cached lyric particles keep their authored scale and live body position across repeated draws");
                callMethod(machine, value, "kill", nullptr, 0, nullptr);
            }
        }
    }
    if (frame == 6208) {
        for (int entrance = 0; entrance < 2; ++entrance) {
            machine.GetGlobals()->Set(&machine, "__ss_pipeEntrance", gmVariable(entrance));
            int errors = machine.ExecuteString(R"(
                global __ss_tunnel=ENTITYBASE_GetEntityByUID(5067);
                local p=GameSystem.getProcess("Platformer_Main").player;
                if (p.isDead()) { GameSystem.getProcess("Platformer_Main").respawnPlayer(); }
                p.finishRespawning();
                p.stopHanging();
                p.mainpb.setPos(__ss_tunnel.configureData.posX,__ss_tunnel.configureData.posY+1);
                p.mainpb.setVel(0,0);
                p.stickyOn=true;
                p.msSinceJump=1000;
            )", nullptr, true, "menu-selftest.gm");
            stepPlayCamera(machine, 0);
            errors += machine.ExecuteString(R"(
                local p=GameSystem.getProcess("Platformer_Main").player;
                local s=__ss_tunnel.playerSensors[__ss_pipeEntrance];
                p.mainpb.setPos(__ss_tunnel.PhysicsData.getBody(s.pbID).getPos());
                p.logicalDir=s.inDir;
                p.dirPerc=1;
            )", nullptr, true, "menu-selftest.gm");
            g_touches.clear();
            dispatchPlayerTouches(machine);
            errors += machine.ExecuteString(R"(
                assert(?__ss_tunnel.attachedPlayer);
            )", nullptr, true, "menu-selftest.gm");
            for (int step = 0; step < 32; ++step) stepSequencer(machine, (float)g_seqMs);
            errors += machine.ExecuteString(R"(
                local p=GameSystem.getProcess("Platformer_Main").player;
                global __ss_pipeExitPos=p.mainpb.getPos();
                assert(!p.isEntityControlled());
                assert(!?__ss_tunnel.attachedPlayer);
            )", nullptr, true, "menu-selftest.gm");
            stepPlayCamera(machine, 0);
            const int key = entrance == 0 ? SDL_SCANCODE_RIGHT : SDL_SCANCODE_LEFT;
            hostKey(key, true);
            const gmVariable dt(16.0f);
            for (int step = 0; step < 30; ++step) {
                g_shapeList.clear();
                g_simMs += 16;
                g_updateInterval = 16;
                stepSequencer(machine, 16);
                const gmVariable main = levelMain(&machine);
                callMethod(machine, main, "update", &dt, 1, nullptr);
                ensureJumpNormal(machine);
                stepGameplayBehaviors(machine, main, "update", &dt, 1);
                stepGameplayBehaviors(machine, main, "postUpdate", &dt, 1);
                stepAdditionalProcesses(machine, main, "update", &dt, 1);
                stepAdditionalProcesses(machine, main, "postUpdate", &dt, 1);
                stepHostMotion(machine, 16);
                dispatchPlayerTouches(machine);
                stepPlayCamera(machine, 16);
            }
            hostKey(key, false);
            machine.GetGlobals()->Set(&machine, "__ss_pipeExitDir", gmVariable(entrance == 0 ? 1.0f : -1.0f));
            errors += machine.ExecuteString(R"(
                local m=GameSystem.getProcess("Platformer_Main");
                local p=m.player;
                local travel=(p.mainpb.getPos().x-__ss_pipeExitPos.x)*__ss_pipeExitDir;
                GameSystem.trace("Beck tunnel exit: direction ",__ss_pipeExitDir," travel ",travel,
                    " velocity ",p.mainpb.getVel().x," controlled ",p.isEntityControlled());
                assert(!p.isDead() && !p.isEntityControlled());
                assert(!?__ss_tunnel.attachedPlayer);
                assert(p.logicalDir.x*__ss_pipeExitDir>0.9 && p.stickyOn);
                assert(travel>0.1 && travel<8);
                assert(m.currentScreenX==6-__ss_pipeEntrance);
            )", nullptr, true, "menu-selftest.gm");
            if (errors) dumpLog(machine);
            check(errors == 0, "sticky players can keep moving outward after either real tunnel exit without recapture or a distant radio launch");
        }
    }
    if (frame == 30) {
        check(process("Platformer_ResizeScreenProcess") != nullptr, "PS3 boot preserves viewport calibration");
    } else if (frame == 120) {
        auto* menu = process("Platformer_MainMenu5");
        check(menu && fieldFloat(menu, &machine, "_hostInited", 0) != 0, "viewport acceptance reaches the initialized PS3 menu");
        const auto text = readSave("save.json");
        size_t at = 0;
        const gmVariable data = text ? parseJsonValue(&machine, *text, at) : gmVariable(GM_NULL, 0);
        check(data.m_type == GM_TABLE && fieldFloat((gmTableObject*)GM_MOBJECT(&machine, data.m_value.m_ref),
                                                   &machine, "screenScale", 0) == g_viewScale,
              "viewport acceptance saves the chosen scale");
        check(process("Platformer_MainMenu5_PreTutorialScreen") != nullptr,
              "a fresh profile preserves the retail first-run tutorial gate");
        const int errors = machine.ExecuteString(R"(
            SAVEDATAHELPER_SetTutorialComplete();
            SAVEDATAHELPER_SaveToFile(false);
            GameSystem.startNewProcessList("Platformer_MainMenu5");
        )", nullptr, true, "menu-selftest.gm");
        check(errors == 0, "a completed-tutorial fixture returns through the retail menu entry");
    } else if (frame == 180) {
        auto* home = process("Platformer_MainMenu5_HomeScreen");
        check(home != nullptr, "the real PS3 title process is available for artwork and audio checks");
        if (!home) return;
        const gmVariable homeValue(home);
        auto checkArtwork = [&](const char* name, const char* message) {
            callMethod(machine, homeValue, "preDraw", nullptr, 0, nullptr);
            const gmVariable texture = home->Get(&machine, name);
            const gmVariable list = home->Get(&machine, "preDrawList");
            bool visible = false;
            if (texture.m_type == GM_TABLE && list.m_type == GM_TABLE) {
                const int handle = (int)fieldFloat((gmTableObject*)GM_MOBJECT(&machine, texture.m_value.m_ref),
                                                   &machine, "handle", 0);
                const auto& tris = listOf((gmTableObject*)GM_MOBJECT(&machine, list.m_value.m_ref)).tris;
                visible = handle > 0 && std::any_of(tris.begin(), tris.end(), [&](const RecTri& tri) {
                    return tri.tex == handle && tri.v[0].a > 0.99f;
                });
            }
            check(visible, message);
        };
        checkArtwork("logoTexture", "an unfinished campaign renders the retail red title artwork");
        g_audio.close();
        g_audio.stopAll();
        const float master = g_audio.master();
        const gmVariable volume = home->Get(&machine, "volume");
        g_audio.setMaster(1);
        home->Set(&machine, "volume", gmVariable(1.0f));
        const std::string titlePath = "Platformer/sounds/uisounds/titlescreenOn.wav";
        const Sample& title = loadSampleFile(titlePath);
        bool advancing = !title.mono.empty();
        for (int step : {8, 32, 64, 128}) {
            const gmVariable args[] = {gmVariable(step % g_seqSteps), gmVariable(step % 64),
                                       gmVariable(step % 128), gmVariable(step)};
            callMethod(machine, homeValue, "onMusicTrigger", args, 4, nullptr);
            std::array<float, 128> pcm{};
            g_audio.mix(pcm.data(), 64);
            const double offset = (float)(step * g_seqMs) * (double)title.rate / 1000;
            for (int i = 0; i < 64; ++i) {
                const double position = offset + i * (double)title.rate / 48000;
                const size_t sample = (size_t)position;
                if (sample + 1 >= title.mono.size()) {
                    advancing = false;
                    break;
                }
                const float expected = title.mono[sample] * (1 - (float)(position - sample)) +
                                       title.mono[sample + 1] * (float)(position - sample);
                if (std::abs(pcm[i * 2] - expected) > 0.00001f) advancing = false;
            }
        }
        check(advancing, "retail title resyncs produce PCM from advancing song positions over multiple seconds, not the intro");
        home->Set(&machine, "volume", volume);
        g_audio.setMaster(master);
        check(g_audio.open(), "the title audio device resumes after deterministic PCM inspection");
        int errors = machine.ExecuteString(R"(
            global __ss_titleCompletions=ARRAYHELPER_Create();
            global __ss_titleInitiallyNormal=!SAVEDATAHELPER_IsBsideAvailable() && !?WIN_ASIDES_CELEBRATION_PERC;
            foreach (record in SAVE_DATA.campaign.asides) {
                foreach (track in record) {
                    __ss_titleCompletions.pushBack({track=track, completion=track.completion});
                    track.completion=2;
                }
            }
            SAVEDATAHELPER_GetSaveData(SAVE_DATA);
            global __ss_titleUnlocked=SAVEDATAHELPER_IsBsideAvailable() && WIN_ASIDES_CELEBRATION_PERC==1.0;
        )", nullptr, true, "menu-selftest.gm");
        check(errors == 0 && fieldFloat(machine.GetGlobals(), &machine, "__ss_titleInitiallyNormal", 0) != 0 &&
              fieldFloat(machine.GetGlobals(), &machine, "__ss_titleUnlocked", 0) != 0,
              "retail campaign completion, not platform selection, unlocks the character-filled title");
        checkArtwork("winTexture", "the unlocked title renders the cream/cyan artwork and characters from the PS3 reference");
        errors = machine.ExecuteString(R"(
            for (i=0; i<__ss_titleCompletions.size; i+=1) {
                local entry=__ss_titleCompletions[i];
                entry.track.completion=entry.completion;
            }
            __ss_titleCompletions=null;
            SAVEDATAHELPER_GetSaveData(SAVE_DATA);
        )", nullptr, true, "menu-selftest.gm");
        check(errors == 0 && machine.GetGlobals()->Get(&machine, "WIN_ASIDES_CELEBRATION_PERC").m_type == GM_NULL,
              "title-art checks restore the isolated profile's original campaign progress");
    } else if (frame == 300) {
        check(fieldFloat(process("Platformer_MainMenu5"), &machine, "currentRegion", -1) == 1,
              "PS3 home input opens campaign track selection");
        check(process("Platformer_Main") == nullptr,
              "opening campaign selection does not also confirm the first stage");
        const int errors = machine.ExecuteString(R"(
            local c=GameSystem.getProcess("Platformer_MainMenu5_CampaignScreen");
            local original=c.getCurrentAlbumIndex();
            global __ss_albumRingsChecked=0;
            global __ss_albumRingDrawList=Video.createDrawList(65536,4096);
            for (album=0;album<tableCount(c.albumList);album+=1) {
                c.setCurrentAlbumByIndex(album);
                c.recordPlayer.setupRecord();
                local r=c.recordPlayer;
                local selected=r.getSelectedGroove();
                if (?selected) { selected.selectPulsePerc.reset(); }
                __ss_albumRingDrawList.reset();
                r.drawLabel(__ss_albumRingDrawList,0);
                local cached={};
                for (i=0;i<r.grooves.size;i+=1) {
                    local g=r.grooves[i];
                    assert(tableCount(g.grooveShape.points)==202);
                    assert(g.grooveShape.type==SHAPETYPE_TRIANGLESTRIP);
                    cached[i]={shape=g.grooveShape,x=g.grooveShape.points[0].x};
                }
                if (?selected) {
                    selected.selectPulsePerc.pulse();
                    selected.selectPulsePerc.update(61);
                }
                __ss_albumRingDrawList.reset();
                r.drawLabel(__ss_albumRingDrawList,0);
                for (i=0;i<r.grooves.size;i+=1) {
                    local g=r.grooves[i];
                    assert(g.grooveShape==cached[i].shape);
                    assert(tableCount(g.grooveShape.points)==202);
                    assert(g.grooveShape.points[0].x==g.grooveShape.points[200].x);
                    assert(g.grooveShape.points[0].y==g.grooveShape.points[200].y);
                    if (g.selected) { assert(g.grooveShape.points[0].x!=cached[i].x); }
                    __ss_albumRingsChecked+=1;
                }
            }
            c.setCurrentAlbumByIndex(original);
            c.recordPlayer.setupRecord();
            __ss_albumRingDrawList.reset();
            __ss_albumRingDrawList=null;
        )", nullptr, true, "menu-selftest.gm");
        check(errors == 0 && fieldFloat(machine.GetGlobals(), &machine, "__ss_albumRingsChecked", 0) > 0,
              "every real campaign album keeps smooth closed song rings and updates selected-ring thickness in place");
        std::fprintf(stdout, "Album song rings checked: %.0f\n",
                     fieldFloat(machine.GetGlobals(), &machine, "__ss_albumRingsChecked", 0));
        const int panelErrors = machine.ExecuteString(R"(
            global __ss_songPanel=GameSystem.getProcess("Platformer_MainMenu5_CampaignScreen").sidePanel.panelBox;
            global __ss_songPanelList=Video.createDrawList(65536,4096);
            __ss_songPanel.draw(__ss_songPanelList);
        )", nullptr, true, "menu-selftest.gm");
        const gmVariable panelList = machine.GetGlobals()->Get(&machine, "__ss_songPanelList");
        const auto panelTris = panelList.m_type == GM_TABLE ?
            drawListTriangles(drawListIndex((gmTableObject*)GM_MOBJECT(&machine, panelList.m_value.m_ref))) :
            std::vector<RecTri>{};
        const int opaque = (int)std::count_if(panelTris.begin(), panelTris.end(), [](const RecTri& tri) {
            return tri.tex == 0 && tri.v[0].a > 0.99f;
        });
        std::fprintf(stdout, "Song panel: triangles=%zu opaque=%d\n", panelTris.size(), opaque);
        check(panelErrors == 0 && opaque == 2, "the actual song-detail panel renders its opaque light square behind the title");
        machine.ExecuteString(R"(
            __ss_songPanelList.reset();
            __ss_songPanelList=null;
            __ss_songPanel=null;
        )", nullptr, true, "menu-selftest.gm");
    } else if (frame == 1100) {
        const int errors = machine.ExecuteString(R"(
            global __ss_menuPlayerStartX = GameSystem.getProcess("Platformer_Main").player.mainpb.getPos().x;
        )", nullptr, true, "menu-selftest.gm");
        check(errors == 0, "menu-started gameplay creates a controllable player");
        std::vector<gmVariable> flowers;
        collectEntitiesByType(&machine, "Platformer_EntityPacks_MarshmallowTree", flowers);
        bool paletted = false;
        for (const gmVariable& value : flowers) {
            auto* flower = (gmTableObject*)GM_MOBJECT(&machine, value.m_value.m_ref);
            if (!procShouldStep(machine, flower)) continue;
            const gmVariable list = flower->Get(&machine, "drawList");
            if (list.m_type != GM_TABLE) continue;
            if (failed(callMethod(machine, value, "draw", nullptr, 0, nullptr))) continue;
            const auto& drawn = listOf((gmTableObject*)GM_MOBJECT(&machine, list.m_value.m_ref));
            paletted = paletted || std::any_of(drawn.tris.begin(), drawn.tris.end(), [&](const RecTri& tri) {
                return std::any_of(g_paletteTextures.begin(), g_paletteTextures.end(), [&](const auto& texture) {
                    return texture.second == tri.tex && texture.first.first.find("MarshmallowTree/") != std::string::npos;
                });
            });
        }
        check(paletted, "real flower PNG draws use recoloured transparent mask textures instead of raw RGB palette placeholders");
    } else if (frame == 1199) {
        const gmVariable active = machine.GetGlobals()->Get(&machine, "__ss_active");
        check(levelStarted(machine, active), "PS3 campaign selection starts gameplay");
        const int errors = machine.ExecuteString(R"(
            local data = SAVEDATAHELPER_GetLevelData();
            global __ss_menuSelectedFirstStage = false;
            if (?data) { __ss_menuSelectedFirstStage = data.baseFilename == "vic1_ver2"; }
            local p = GameSystem.getProcess("Platformer_Main").player;
            global __ss_menuPlayerMoved = p.mainpb.getPos().x - __ss_menuPlayerStartX > 0.1;
            GameSystem.trace("Hills movement: start ", __ss_menuPlayerStartX, " x ", p.mainpb.getPos().x, " y ", p.mainpb.getPos().y,
                             " vx ", p.mainpb.getVel().x, " input ", p.logicalDir.x,
                             " sticky ", p.stickyOn, " state ", p.state.getState());
        )", nullptr, true, "menu-selftest.gm");
        check(errors == 0 && fieldFloat(machine.GetGlobals(), &machine, "__ss_menuSelectedFirstStage", 0) != 0,
              "PS3 menu launches Hills n' Spills through the retail campaign action");
        check(fieldFloat(machine.GetGlobals(), &machine, "__ss_menuPlayerMoved", 0) != 0,
              "the menu-started player moves right when right is held");
    } else if (frame == 1200) {
        const int errors = machine.ExecuteString(R"(
            global __ss_hillsFlower=null;
            foreach (e in __ss_all) {
                if (?e.configureData && e.configureData.uid==5337) { __ss_hillsFlower=e; }
            }
            local f=__ss_hillsFlower;
            local p=GameSystem.getProcess("Platformer_Main").player;
            p.mainpb.setPos(f.headpb.getPos()+vector2D(0,f.radius+p.radius));
            p.mainpb.setVel(vector2D());
            p.msSinceJump=1000;
            p.checkHangTime_lastInfo=null;
            p.state.changeState(p.DECISION_STATEID);
            global __ss_hillsRelativeX=p.mainpb.getPos().x-f.headpb.getPos().x;
        )", nullptr, true, "menu-selftest.gm");
        check(errors == 0, "Hills sticky regression starts on a real flower's solid head");
        hostKey(SDL_SCANCODE_RIGHT, true);
    } else if (frame == 1230 || frame == 1270) {
        const int errors = machine.ExecuteString(R"(
            local f=__ss_hillsFlower;
            local p=GameSystem.getProcess("Platformer_Main").player;
            global __ss_hillsTravel=p.mainpb.getPos().x-f.headpb.getPos().x-__ss_hillsRelativeX;
            global __ss_hillsAttached=p.stickyOn && p.state.getState()==p.HANG_STATEID &&
                MATH_ABS(p.mainpb.getPos().distance(f.headpb.getPos())-f.radius-p.radius)<0.1;
            GameSystem.trace("Hills flower: travel ",__ss_hillsTravel," attached ",__ss_hillsAttached,
                             " distance ",p.mainpb.getPos().distance(f.headpb.getPos()),
                             " radius ", f.radius+p.radius," state ",p.state.getState()," hang ",p.HANG_STATEID,
                             " input ",p.logicalDir.x," ",p.logicalDir.y);
        )", nullptr, true, "menu-selftest.gm");
        const float travel = fieldFloat(machine.GetGlobals(), &machine, "__ss_hillsTravel", 0);
        check(errors == 0 && (frame == 1230 ? travel > 0.15f : travel < -0.15f),
              frame == 1230 ? "right input advances right around a real sticky flower" :
                              "left input reverses movement across the real sticky flower");
        check(fieldFloat(machine.GetGlobals(), &machine, "__ss_hillsAttached", 0) != 0,
              "sticky movement remains attached to the flower's live solid head");
        hostKey(frame == 1230 ? SDL_SCANCODE_RIGHT : SDL_SCANCODE_LEFT, false);
    } else if (frame == 1240) {
        const int errors = machine.ExecuteString(R"(
            local p=GameSystem.getProcess("Platformer_Main").player;
            p.mainpb.setVel(vector2D());
            global __ss_hillsRelativeX=p.mainpb.getPos().x-__ss_hillsFlower.headpb.getPos().x;
        )", nullptr, true, "menu-selftest.gm");
        check(errors == 0, "Hills sticky regression reverses direction after stopping");
        hostKey(SDL_SCANCODE_LEFT, true);
    } else if (frame == 1280) {
        const int errors = machine.ExecuteString(R"(
            local f=__ss_hillsFlower;
            local p=GameSystem.getProcess("Platformer_Main").player;
            p.mainpb.setPos(f.headpb.getPos()+vector2D(0,f.radius+p.radius));
            p.mainpb.setVel(vector2D());
            p.msSinceJump=1000;
            p.checkHangTime_lastInfo=null;
            p.state.changeState(p.DECISION_STATEID);
        )", nullptr, true, "menu-selftest.gm");
        check(errors == 0, "sticky jump regression settles on a real Hills flower");
    } else if (frame == 1300) {
        const int errors = machine.ExecuteString(R"(
            local p=GameSystem.getProcess("Platformer_Main").player;
            global __ss_hillsJumpReady=p.stickyOn && p.state.getState()==p.HANG_STATEID;
            global __ss_hillsJumpY=p.mainpb.getPos().y;
            GameSystem.trace("Hills jump before: ready ",__ss_hillsJumpReady," normal ",p.getJumpNormal().x," ",p.getJumpNormal().y,
                " collision timer ",p.msSinceLastPlayerCollision," canJump ",p.canJump);
        )", nullptr, true, "menu-selftest.gm");
        check(errors == 0 && fieldFloat(machine.GetGlobals(), &machine, "__ss_hillsJumpReady", 0) != 0,
              "jump input begins in sticky HANG without toggling to rolling");
        hostKey(SDL_SCANCODE_SPACE, true);
    } else if (frame == 1310) {
        hostKey(SDL_SCANCODE_SPACE, false);
        const int errors = machine.ExecuteString(R"(
            local p=GameSystem.getProcess("Platformer_Main").player;
            global __ss_hillsJumped=p.stickyOn && p.mainpb.getPos().y-__ss_hillsJumpY>0.4 &&
                p.state.getState()!=p.HANG_STATEID;
            GameSystem.trace("Hills jump height ",p.mainpb.getPos().y-__ss_hillsJumpY,
                " velocity ",p.mainpb.getVel().x," ",p.mainpb.getVel().y," state ",p.state.getState());
        )", nullptr, true, "menu-selftest.gm");
        check(errors == 0 && fieldFloat(machine.GetGlobals(), &machine, "__ss_hillsJumped", 0) != 0,
              "jumping directly from a sticky Hills flower takes off without reattachment");
    } else if (frame == 1315) {
        const int errors = machine.ExecuteString(R"(
            local p=GameSystem.getProcess("Platformer_Main").player;
            p.mainpb.setPos(vector2D(-28.9,28.8));
            p.mainpb.setVel(vector2D());
            p.msSinceJump=1000;
            p.checkHangTime_lastInfo=null;
            p.state.changeState(p.DECISION_STATEID);
        )", nullptr, true, "menu-selftest.gm");
        check(errors == 0, "sticky slope jump regression returns to the Hills starting ground");
    } else if (frame == 1335) {
        const int errors = machine.ExecuteString(R"(
            local p=GameSystem.getProcess("Platformer_Main").player;
            global __ss_hillsSlopeJumpReady=p.stickyOn && p.state.getState()==p.HANG_STATEID;
            global __ss_hillsSlopeJumpY=p.mainpb.getPos().y;
            GameSystem.trace("Hills slope before: state ",p.state.getState()," normal ",p.getJumpNormal().x," ",
                p.getJumpNormal().y," timer ",p.msSinceLastPlayerCollision);
        )", nullptr, true, "menu-selftest.gm");
        check(errors == 0 && fieldFloat(machine.GetGlobals(), &machine, "__ss_hillsSlopeJumpReady", 0) != 0,
              "slope jump input starts while adhered to the Hills sticky ground");
        hostKey(SDL_SCANCODE_SPACE, true);
    } else if (frame == 1345) {
        hostKey(SDL_SCANCODE_SPACE, false);
        const int errors = machine.ExecuteString(R"(
            local p=GameSystem.getProcess("Platformer_Main").player;
            global __ss_hillsSlopeJumped=p.stickyOn && p.mainpb.getPos().y-__ss_hillsSlopeJumpY>0.4 &&
                p.state.getState()!=p.HANG_STATEID;
            GameSystem.trace("Hills slope jump height ",p.mainpb.getPos().y-__ss_hillsSlopeJumpY,
                " velocity ",p.mainpb.getVel().x," ",p.mainpb.getVel().y," state ",p.state.getState());
        )", nullptr, true, "menu-selftest.gm");
        check(errors == 0 && fieldFloat(machine.GetGlobals(), &machine, "__ss_hillsSlopeJumped", 0) != 0,
              "jumping directly from the Hills sticky slope takes off without rolling");
    } else if (frame == 1360) {
        const int errors = machine.ExecuteString(R"(
            local p=GameSystem.getProcess("Platformer_Main").player;
            p.mainpb.setPos(vector2D(27.8,40.0));
            p.mainpb.setVel(vector2D());
        )", nullptr, true, "menu-selftest.gm");
        check(errors == 0, "Hills regression enters the second screen");
    } else if (frame == 1380) {
        std::vector<gmVariable> flowers;
        collectEntitiesByType(&machine, "Platformer_EntityPacks_SwayingTree", flowers);
        int heads = 0;
        for (const gmVariable& value : flowers) {
            auto* flower = (gmTableObject*)GM_MOBJECT(&machine, value.m_value.m_ref);
            const gmVariable config = flower->Get(&machine, "configureData");
            if (config.m_type != GM_TABLE) continue;
            const int uid = (int)fieldFloat((gmTableObject*)GM_MOBJECT(&machine, config.m_value.m_ref), &machine, "uid", 0);
            if (uid != 6433 && uid != 6434 && uid != 6435) continue;
            const gmVariable list = flower->Get(&machine, "drawList");
            if (list.m_type != GM_TABLE || failed(callMethod(machine, value, "draw", nullptr, 0, nullptr))) continue;
            const auto& drawn = listOf((gmTableObject*)GM_MOBJECT(&machine, list.m_value.m_ref));
            const bool head = std::any_of(drawn.tris.begin(), drawn.tris.end(), [&](const RecTri& tri) {
                const float area = (tri.v[1].x - tri.v[0].x) * (tri.v[2].y - tri.v[0].y) -
                                   (tri.v[2].x - tri.v[0].x) * (tri.v[1].y - tri.v[0].y);
                if (!std::isfinite(area) || std::fabs(area) < 0.01f) return false;
                return std::any_of(g_paletteTextures.begin(), g_paletteTextures.end(), [&](const auto& texture) {
                    return texture.second == tri.tex && texture.first.first.find("SwayTree/sway_tree_idle.png") != std::string::npos;
                });
            });
            if (head) ++heads;
        }
        check(heads == 3, "all three second-screen swaying flowers draw their paletted idle heads");
        const auto indexed = std::find_if(g_hostAnims.begin(), g_hostAnims.end(), [](const HostAnim& anim) {
            return anim.indexed && !anim.frames.empty();
        });
        check(indexed != g_hostAnims.end(), "Hills loads indexed animation frames for palette reuse");
        if (indexed != g_hostAnims.end()) {
            HostAnim first = *indexed, second = *indexed;
            schemePalette(first.pal, 0.8f, 0.3f, 0.2f, 0.1f, 0.1f, 0.1f);
            schemePalette(second.pal, 0.2f, 0.4f, 0.8f, 0.1f, 0.1f, 0.1f);
            recolorHostAnim(first);
            recolorHostAnim(second);
            check(first.frames != second.frames, "different palettes retain distinct animation textures for deferred draws");
            const auto firstFrames = first.frames;
            const size_t uploads = g_animationPaletteUploads;
            recolorHostAnim(first);
            std::memcpy(second.pal, first.pal, sizeof(first.pal));
            recolorHostAnim(second);
            check(g_animationPaletteUploads == uploads && first.frames == firstFrames && second.frames == first.frames,
                  "unchanged and reused animation palettes avoid new uploads without overwriting shared source frames");
        }
    } else if (frame == 1430 || frame == 1530 || frame == 1630) {
        static size_t previousUploads = 0;
        static int previousTris = 0;
        static Uint64 previousTicks = 0;
        const Uint64 ticks = SDL_GetTicks();
        std::fprintf(stdout, "Hills palette work: frame=%d uploads=%zu total=%zu animations=%zu variants=%zu tris=%d elapsed=%llu\n",
                     frame, g_animationPaletteUploads - previousUploads, g_animationPaletteUploads,
                     g_hostAnims.size(), g_paletteTextures.size(), g_triCount - previousTris,
                     (unsigned long long)(ticks - previousTicks));
        previousUploads = g_animationPaletteUploads;
        previousTris = g_triCount;
        previousTicks = ticks;
        if (frame == 1430) {
            const int errors = machine.ExecuteString(R"(
                global __ss_hillsWalkers={};
                global __ss_hillsWalkerCount=0;
                foreach (e in __ss_all) {
                    if (?e.configureData && e.getTypeName()=="Platformer_EntityPacks_GoombaCritterGuitar3" &&
                        e.configureData.minScreenX==1 && e.isEnabled()) {
                        __ss_hillsWalkers[__ss_hillsWalkerCount]={enemy=e,x=e.mainpb.getPos().x};
                        __ss_hillsWalkerCount+=1;
                    }
                }
            )", nullptr, true, "menu-selftest.gm");
            check(errors == 0 && fieldFloat(machine.GetGlobals(), &machine, "__ss_hillsWalkerCount", 0) == 3,
                  "the reported Hills screen runs all three real walking guitar enemies");
        }
        if (frame == 1530) {
            stepScriptedEntityDraw(machine, gmVariable(process("Platformer_Main")));
            std::vector<gmVariable> flowers;
            collectEntitiesByType(&machine, "Platformer_EntityPacks_SwayingTree", flowers);
            int drawnHeads = 0, enabledFlowers = 0;
            for (const gmVariable& value : flowers) {
                auto* flower = (gmTableObject*)GM_MOBJECT(&machine, value.m_value.m_ref);
                const gmVariable config = flower->Get(&machine, "configureData");
                if (config.m_type != GM_TABLE) continue;
                const int uid = (int)fieldFloat((gmTableObject*)GM_MOBJECT(&machine, config.m_value.m_ref), &machine, "uid", 0);
                if (uid < 4194 || uid > 4198) continue;
                if (fieldFloat(flower, &machine, "_hostEnabled", 0) != 0) ++enabledFlowers;
                const gmVariable list = flower->Get(&machine, "drawList");
                if (list.m_type != GM_TABLE) continue;
                const auto& triangles = listOf((gmTableObject*)GM_MOBJECT(&machine, list.m_value.m_ref)).tris;
                const bool drawn = std::any_of(triangles.begin(), triangles.end(), [](const RecTri& tri) {
                    return std::any_of(g_paletteTextures.begin(), g_paletteTextures.end(), [&](const auto& texture) {
                        return texture.second == tri.tex &&
                            texture.first.first.find("SwayTree/sway_tree_idle.png") != std::string::npos;
                    });
                });
                if (drawn) ++drawnHeads;
            }
            check(drawnHeads == 5 && enabledFlowers == 5,
                  "all five fourth-screen swaying flowers remain enabled and draw through the actual screen-filtered render path");
            std::fprintf(stdout, "Hills fourth-screen flowers: enabled=%d drawn=%d\n", enabledFlowers, drawnHeads);
        }
    } else if (frame >= 1640 && frame < 1760) {
        const int phase = (frame - 1640) % 40;
        if (phase == 0) {
            const gmVariable uid(6433 + (frame - 1640) / 40);
            machine.GetGlobals()->Set(&machine, "__ss_swayTestUID", uid);
            const int errors = machine.ExecuteString(R"(
                local p=GameSystem.getProcess("Platformer_Main").player;
                p.mainpb.setPos(vector2D(27.8,42.0));
                p.mainpb.setVel(vector2D());
                p.state.changeState(p.DECISION_STATEID);
            )", nullptr, true, "menu-selftest.gm");
            check(errors == 0, "adhesion regression activates the second screen before using its live head positions");
        } else if (phase == 3) {
            // Isolate adhesion from the separately tracked melody-loop callback error.
            const int errors = machine.ExecuteString(R"(
                if (__ss_swayTestUID==6433) {
                    global __ss_swayNoteFixture={};
                    local next=0;
                    foreach (e in __ss_all) {
                        if (?e.configureData && (e.configureData.uid==6043 || e.configureData.uid==6044)) {
                            __ss_swayNoteFixture[next]={body=e.pbnote,pos=e.pbnote.getPos()};
                            e.pbnote.setPos(e.pbnote.getPos()+vector2D(1000,0));
                            next+=1;
                        }
                    }
                }
                global __ss_swayFlower=null;
                foreach (e in __ss_all) {
                    if (?e.configureData && e.configureData.uid==__ss_swayTestUID) { __ss_swayFlower=e; }
                }
                local f=__ss_swayFlower;
                local p=GameSystem.getProcess("Platformer_Main").player;
                local up=f.headpb.getDir().getLeftNormal();
                local top=f.headHeight/8.0+f.physHeadWidth/4.0;
                p.mainpb.setPos(f.headpb.getPos()+up*(top+p.radius));
                p.mainpb.setVel(vector2D());
                p.floatGravity=false;
                p.msSinceJump=1000;
                p.checkHangTime_lastInfo=null;
                p.state.changeState(p.DECISION_STATEID);
            )", nullptr, true, "menu-selftest.gm");
            check(errors == 0, "adhesion regression starts on each real second-screen swaying flower head");
        } else if (phase == 20) {
            const int errors = machine.ExecuteString(R"(
                local p=GameSystem.getProcess("Platformer_Main").player;
                local f=__ss_swayFlower;
                global __ss_swayAttached=p.stickyOn && p.state.getState()==p.HANG_STATEID &&
                    p.state.stateData[p.HANG_STATEID].anchorBodyID==f.headpb.getObjectID();
                global __ss_swayWalkX=p.mainpb.getPos().x-f.headpb.getPos().x;
                GameSystem.trace("Hills swaying flower ",__ss_swayTestUID," attached ",__ss_swayAttached,
                    " player ",p.mainpb.getPos().x," ",p.mainpb.getPos().y,
                    " head ",f.headpb.getPos().x," ",f.headpb.getPos().y," state ",p.state.getState());
            )", nullptr, true, "menu-selftest.gm");
            check(errors == 0 && fieldFloat(machine.GetGlobals(), &machine, "__ss_swayAttached", 0) != 0,
                  "the player adheres to each real compound flower head rather than falling through it or anchoring to its root");
            hostKey(SDL_SCANCODE_RIGHT, true);
        } else if (phase == 30) {
            hostKey(SDL_SCANCODE_RIGHT, false);
            const int errors = machine.ExecuteString(R"(
                local p=GameSystem.getProcess("Platformer_Main").player;
                local f=__ss_swayFlower;
                global __ss_swayWalked=p.stickyOn && p.state.getState()==p.HANG_STATEID &&
                    p.state.stateData[p.HANG_STATEID].anchorBodyID==f.headpb.getObjectID() &&
                    p.mainpb.getPos().x-f.headpb.getPos().x-__ss_swayWalkX>0.05;
            )", nullptr, true, "menu-selftest.gm");
            check(errors == 0 && fieldFloat(machine.GetGlobals(), &machine, "__ss_swayWalked", 0) != 0,
                  "the player walks right across each real moving flower while retaining sticky head attachment");
        } else if (frame == 1759) {
            const int errors = machine.ExecuteString(R"(
                foreach (note in __ss_swayNoteFixture) { note.body.setPos(note.pos); }
            )", nullptr, true, "menu-selftest.gm");
            check(errors == 0, "adhesion regression restores the temporarily isolated melody-note bodies");
        }
    }
}

} // namespace

int main(int argc, char** argv) {
    g_saveDirectory = std::filesystem::path(argv[0]).parent_path().parent_path() / "saves";
    std::string psarc;
    std::string scriptPath = "Main.gm";
    std::string level;
    std::string levelPath = "Platformer/levels";
    std::string mode = "play";
    int frames = 0;
    bool campaignTest = false;
    bool menuTest = false;
    bool campaignChecked = false;
    int campaignFailures = 0;
    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg == "--selftest") {
            if (i + 1 < argc && std::string(argv[i + 1]) == "menu") {
                ++i;
                menuTest = true;
                g_memorySaves = true;
                frames = 6209;
            } else if (i + 1 < argc && std::string(argv[i + 1]) == "campaign") {
                ++i;
                campaignTest = true;
                level = "campaignTutorial";
                frames = 1340;
            } else return runHostSelfTests(i + 1 < argc ? argv[i + 1] : nullptr);
        }
        else if (arg == "--psarc" && i + 1 < argc) psarc = argv[++i];
        else if (arg == "--script" && i + 1 < argc) scriptPath = argv[++i];
        else if (arg == "--level" && i + 1 < argc) level = argv[++i];
        else if (arg == "--level-path" && i + 1 < argc) levelPath = argv[++i];
        else if (arg == "--mode" && i + 1 < argc) mode = argv[++i];
        else if (arg == "--frames" && i + 1 < argc) frames = std::stoi(argv[++i]);
        else if (arg == "--save-dir" && i + 1 < argc) g_saveDirectory = argv[++i];
    }

    std::filesystem::path campaignSaveDirectory;
    if (campaignTest) {
        char path[] = "/tmp/soundshapes-campaign-saves-XXXXXX";
        const char* directory = mkdtemp(path);
        if (!directory) return 1;
        campaignSaveDirectory = directory;
        g_saveDirectory = campaignSaveDirectory;
        g_memorySaves = false;
    }

    Vfs vfs;
    setAutoLoad(level, levelPath, mode);
    const std::string archive = findPsarc(psarc);
    if (!vfs.mountPsarc(archive)) {
        std::fprintf(stderr, "failed to mount psarc %s\n", archive.c_str());
        return 1;
    }
    g_vfs = &vfs;
    loadColoursFromVfs();

    const auto text = vfs.readText(scriptPath);
    if (!text) {
        std::fprintf(stderr, "failed to read %s\n", scriptPath.c_str());
        return 1;
    }

    gmMachine::s_printCallback = printCallback;
    gmMachine::s_machineCallback = machineCallback;
    gmMachine machine;
    g_machine = &machine;
    machine.SetDebugMode(true);
    // Retail scripts use true/false as literals (see pc/src/gm.cpp). GameMonkey compiles them as globals.
    machine.GetGlobals()->Set(&machine, "true", gmVariable(1));
    machine.GetGlobals()->Set(&machine, "false", gmVariable(0));
    machine.GetGlobals()->Set(&machine, "OSID_PS3", gmVariable(1));
    machine.GetGlobals()->Set(&machine, "OSID_NGP", gmVariable(2));
    machine.GetGlobals()->Set(&machine, "OSID_WIN32", gmVariable(3));
    machine.GetGlobals()->Set(&machine, "OSID_OSX", gmVariable(4));
    machine.GetGlobals()->Set(&machine, "TARGETID_RETAIL", gmVariable(1));
    machine.GetGlobals()->Set(&machine, "BASE_NOTE", gmVariable(60));
    {
        const char* pitch[] = {"C", "Cs", "D", "Ds", "E", "F", "Fs", "G", "Gs", "A", "As", "B"};
        for (int oct = 0; oct <= 8; ++oct) {
            for (int semi = 0; semi < 12; ++semi) {
                const std::string name = std::string(pitch[semi]) + std::to_string(oct);
                machine.GetGlobals()->Set(&machine, name.c_str(), gmVariable((oct + 1) * 12 + semi));
            }
        }
    }
    machine.RegisterLibraryFunction("SYSTEM_GetOSID", gm_getOsid);
    machine.RegisterLibraryFunction("_", gm_localize);
    machine.RegisterLibraryFunction("STRINGHELPER_MakeTimeString", gm_timeString);
    machine.RegisterLibraryFunction("STRINGHELPER_MakeTimeTable", gm_timeString);
    machine.RegisterLibraryFunction("STRINGHELPER_ConvertToInt", gm_stringToInt);
    machine.RegisterLibraryFunction("STRINGHELPER_ConvertHexStringToInt", gm_hexToInt);
    machine.RegisterLibraryFunction("MATHUTIL_GETINRANGEI", gm_inRangeInt);
    machine.RegisterLibraryFunction("SYSTEM_getUNIXTimestamp", gm_unixTimestamp);
    machine.RegisterLibraryFunction("Watermelon_PackScore", gm_packScore);
    machine.RegisterLibraryFunction("Localization_LocalizeFilename", gm_localizeFilename);
    machine.RegisterLibraryFunction("trace", gm_trace, "GameSystem");
    machine.RegisterLibraryFunction("getRandomInteger", gm_randInt, "GameSystem");
    machine.RegisterLibraryFunction("getRandomReal", gm_randReal, "GameSystem");
    machine.RegisterLibraryFunction("getRandomDir", gm_randDir, "GameSystem");
    machine.RegisterLibraryFunction("getRandomBoolean", gm_randBool, "GameSystem");
    machine.RegisterLibraryFunction("getRandomSign", gm_randSign, "GameSystem");
    machine.RegisterLibraryFunction("getRandomSignAndReal", gm_randReal, "GameSystem");
    machine.RegisterLibraryFunction("getRandomAngle", gm_randAngle, "GameSystem");
    machine.RegisterLibraryFunction("resetSimulationTimer", gm_resetSimulationTimer, "GameSystem");
    machine.RegisterLibraryFunction("resetPlayTimer", gm_resetSimulationTimer, "GameSystem");
    machine.RegisterLibraryFunction("getProcessCount", gm_processCount, "GameSystem");
    machine.RegisterLibraryFunction("getProcessByIndex", gm_getProcessByIndex, "GameSystem");
    machine.RegisterLibraryFunction("startNewProcessList", gm_startNewProcessList, "GameSystem");
    machine.RegisterLibraryFunction("isProcessRunning", gm_isProcessRunning, "GameSystem");
    machine.RegisterLibraryFunction("setIsInputEnabled", gm_setIsInputEnabled, "GameSystem");
    machine.RegisterLibraryFunction("setALevelLoaded", gm_setALevelLoaded, "GameSystem");
    machine.RegisterLibraryFunction("getCurrentStep", gm_getCurrentStep, "MainSequencer");
    machine.RegisterLibraryFunction("getBPM", gm_getBPM, "MainSequencer");
    machine.RegisterLibraryFunction("setBPM", gm_setBPM, "MainSequencer");
    machine.RegisterLibraryFunction("start", gm_seqStart, "MainSequencer");
    machine.RegisterLibraryFunction("play", gm_seqStart, "MainSequencer");
    machine.RegisterLibraryFunction("isPlaying", gm_seqIsPlaying, "MainSequencer");
    machine.RegisterLibraryFunction("stop", gm_seqStop, "MainSequencer");
    machine.RegisterLibraryFunction("SEQUENCER_PauseAllSequencers", gm_seqPauseAll);
    machine.RegisterLibraryFunction("SEQUENCER_UnpauseAllSequencers", gm_seqUnpauseAll);
    machine.RegisterLibraryFunction("gotoStep", gm_seqGoto, "MainSequencer");
    machine.RegisterLibraryFunction("getMSPerStep", gm_seqMsPerStep, "MainSequencer");
    machine.RegisterLibraryFunction("getMSTillNextStep", gm_seqMsTillNext, "MainSequencer");
    machine.RegisterLibraryFunction("getMSTillNextStepAccurate", gm_seqMsTillNext, "MainSequencer");
    machine.RegisterLibraryFunction("getNumStepsPerPattern", gm_seqNumSteps, "MainSequencer");
    machine.RegisterLibraryFunction("clearTriggers", gm_seqClear, "MainSequencer");
    machine.RegisterLibraryFunction("setNumStepsPerPattern", gm_seqSetNumSteps, "MainSequencer");
    machine.RegisterLibraryFunction("setTrigger", gm_seqSetTrigger, "MainSequencer");
    machine.RegisterLibraryFunction("addTrigger", gm_seqSetTrigger, "MainSequencer");
    machine.RegisterLibraryFunction("getNextNoteStep", gm_seqNextNote, "MainSequencer");
    machine.RegisterLibraryFunction("setTriggerOnNext", gm_seqSetTriggerOnNext, "MainSequencer");
    machine.RegisterLibraryFunction("setIsShouldDrawEntities", gm_dlNop, "Video");
    machine.RegisterLibraryFunction("debug_clearWorldMarkers", gm_dlNop, "Video");
    machine.RegisterLibraryFunction("destroyAllRenderBufferTextures", gm_dlNop, "Video");
    machine.RegisterLibraryFunction("destroyAllShaders", gm_dlNop, "Video");
    machine.RegisterLibraryFunction("setIsLoading", gm_setIsLoading, "GameSystem");
    machine.RegisterLibraryFunction("setAsPauseProcess", gm_setAsPauseProcess, "GameSystem");
    machine.RegisterLibraryFunction("isPaused", gm_isPaused, "GameSystem");
    machine.RegisterLibraryFunction("setIsShouldUpdateEntities", gm_setIsShouldUpdateEntities, "GameSystem");
    machine.RegisterLibraryFunction("isShouldUpdateEntities", gm_isShouldUpdateEntities, "GameSystem");
    machine.RegisterLibraryFunction("getMSSincePlayStart", gm_msSincePlay, "GameSystem");
    machine.RegisterLibraryFunction("getMSAlive", gm_msSincePlay, "GameSystem");
    machine.RegisterLibraryFunction("getUpdateInterval", gm_getUpdateInterval, "GameSystem");
    machine.RegisterLibraryFunction("MATH_REAL", gm_mathReal);
    machine.RegisterLibraryFunction("MATH_INT", gm_mathInt);
    machine.RegisterLibraryFunction("MATH_ABS", gm_math1, nullptr, (const void*)(intptr_t)1);
    machine.RegisterLibraryFunction("MATH_FLOOR", gm_math1, nullptr, (const void*)(intptr_t)2);
    machine.RegisterLibraryFunction("MATH_SQRT", gm_math1, nullptr, (const void*)(intptr_t)3);
    machine.RegisterLibraryFunction("MATH_SIN", gm_math1, nullptr, (const void*)(intptr_t)4);
    machine.RegisterLibraryFunction("MATH_COS", gm_math1, nullptr, (const void*)(intptr_t)5);
    machine.RegisterLibraryFunction("MATH_MIN", gm_mathMin);
    machine.RegisterLibraryFunction("MATH_MAX", gm_mathMax);
    machine.RegisterLibraryFunction("MATH_POW", gm_mathPow);
    machine.RegisterLibraryFunction("MATH_SIGN", gm_mathSign);
    machine.RegisterLibraryFunction("MATH_MINI", gm_mathMin);
    machine.RegisterLibraryFunction("MATH_MAXI", gm_mathMax);
    machine.RegisterLibraryFunction("MATRIX4", gm_createMatrix);
    machine.RegisterLibraryFunction("MATH_MOD", gm_mathMod);
    machine.RegisterLibraryFunction("MATH_ATAN2", gm_mathAtan2);
    machine.RegisterLibraryFunction("MATH_ROUND", gm_mathInt);
    machine.RegisterLibraryFunction("MATH_SIN_POW", gm_math1, nullptr, (const void*)(intptr_t)4);
    machine.RegisterLibraryFunction("MATH_COS_POW", gm_math1, nullptr, (const void*)(intptr_t)5);
    machine.RegisterLibraryFunction("PULSEPERC", gm_pulsePerc);
    machine.RegisterLibraryFunction("SAVEDATA_setSaveSystemSafe", gm_setSaveSystemSafe);
    machine.RegisterLibraryFunction("GAME_RegisterFunctionCallbacks", gm_registerFunctionCallbacks);
    machine.RegisterLibraryFunction("GAME_GetPostDrawList", gm_createDrawList);
    // The PS3 scripts omit the wrapper around their two empty home-input setup hooks.
    machine.RegisterLibraryFunction("setupInputPS3HomeScreen", gm_dlNop);
    machine.RegisterLibraryFunction("OnlineCoodrinator_isOnline", gm_coodrinatorIsOnline);
    machine.RegisterLibraryFunction("OnlineCoordinator_IsOnline", gm_coordinatorIsOnline);
    machine.RegisterLibraryFunction("TRIANGLELFO", gm_triangleLfo);
    machine.RegisterLibraryFunction("COLOUR", gm_colour);
    machine.RegisterLibraryFunction("GAME_IsEffectOn", gm_effectOn);
    machine.RegisterLibraryFunction("load", gm_colourLoad, "ColourManager");
    machine.RegisterLibraryFunction("getColour", gm_colourGet, "ColourManager");
    machine.RegisterLibraryFunction("setColour", gm_colourSet, "ColourManager");
    machine.RegisterLibraryFunction("getColourID", gm_colourGetId, "ColourManager");
    machine.RegisterLibraryFunction("getColourNames", gm_colourGetNames, "ColourManager");
    machine.RegisterLibraryFunction("getCurrentFilename", gm_colourGetFilename, "ColourManager");
    machine.RegisterLibraryFunction("save", gm_colourSave, "ColourManager");
    machine.RegisterLibraryFunction("makeInterpolatedColour", gm_colourLerp, "ColourManager");
    machine.RegisterLibraryFunction("ENTITY_GetType", gm_entityGetType);
    machine.RegisterLibraryFunction("ENTITY_GetTypeName", gm_entityGetTypeName);
    machine.RegisterLibraryFunction("hack_setEnabled", gm_hackSetEnabled, "Audio");
    machine.RegisterLibraryFunction("setMasterVolume", gm_setMasterVolume, "Audio");
    machine.RegisterLibraryFunction("getMasterVolume", gm_audioGetMaster, "Audio");
    machine.RegisterLibraryFunction("loadSound", gm_audioLoad, "Audio");
    machine.RegisterLibraryFunction("playSound", gm_audioPlay, "Audio");
    machine.RegisterLibraryFunction("playSoundSlicker", gm_audioPlay, "Audio");
    machine.RegisterLibraryFunction("playSoundWithMixer", gm_audioPlay, "Audio");
    machine.RegisterLibraryFunction("getSoundLength", gm_audioSoundLength, "Audio");
    machine.RegisterLibraryFunction("setVoiceVolume", gm_audioSetVolume, "Audio");
    machine.RegisterLibraryFunction("setVoicePosition", gm_audioSetPosition, "Audio");
    machine.RegisterLibraryFunction("setVoiceLoopCount", gm_audioSetLoopCount, "Audio");
    machine.RegisterLibraryFunction("setVoiceSpeed", gm_audioSetSpeed, "Audio");
    machine.RegisterLibraryFunction("isVoiceValid", gm_audioVoiceValid, "Audio");
    machine.RegisterLibraryFunction("getAllVoices", gm_audioAllVoices, "Audio");
    machine.RegisterLibraryFunction("isVoicePaused", gm_audioVoicePaused, "Audio");
    machine.RegisterLibraryFunction("setVoicePause", gm_audioSetPaused, "Audio");
    machine.RegisterLibraryFunction("Watermelon_Prepare_Screenshot", gm_dlNop);
    machine.RegisterLibraryFunction("Watermelon_Clear_Prepared_Screenshot", gm_dlNop);
    machine.RegisterLibraryFunction("stopVoice", gm_audioStop, "Audio");
    machine.RegisterLibraryFunction("stopSound", gm_audioStop, "Audio");
    machine.RegisterLibraryFunction("stopAllVoices", gm_audioStopAll, "Audio");
    machine.RegisterLibraryFunction("typeName", gm_typeName);
    machine.RegisterLibraryFunction("ENTITYBASE_ClearMixer", gm_clearMixer);
    machine.RegisterLibraryFunction("ENTITYBASE_SetMixerData", gm_setMixerData);
    machine.RegisterLibraryFunction("ENTITYLISTREFCONTAINER", gm_entityList);
    machine.RegisterLibraryFunction("INTLISTREFCONTAINER", gm_entityList);
    machine.RegisterLibraryFunction("getEntityUpdateProcess", gm_getEntityUpdateProcess, "GameSystem");
    machine.RegisterLibraryFunction("isAutoLoadLevel", gm_isAutoLoadLevel, "GameSystem");
    machine.RegisterLibraryFunction("getAutoLoadMode", gm_getAutoLoadMode, "GameSystem");
    machine.RegisterLibraryFunction("getAutoLoadLevel", gm_getAutoLoadLevel, "GameSystem");
    machine.RegisterLibraryFunction("getAutoLoadPath", gm_getAutoLoadPath, "GameSystem");
    machine.RegisterLibraryFunction("getAutoLoadArea", gm_getAutoLoadArea, "GameSystem");
    machine.RegisterLibraryFunction("SPLASHSCREEN_FinalizeSplashScreenAndGetResults", gm_splashResults);
    machine.RegisterLibraryFunction("loadTableFromXMLFile", gm_loadXml, "GameMonkeyScript");
    machine.RegisterLibraryFunction("loadTableFromCompressedXMLFile", gm_loadXml, "GameMonkeyScript");
    machine.RegisterLibraryFunction("loadTableFromJsonFile", gm_loadJson, "GameMonkeyScript");
    machine.RegisterLibraryFunction("loadTableFromCompressedJsonFile", gm_loadJson, "GameMonkeyScript");
    machine.RegisterLibraryFunction("saveTableToJsonSaveRequest", gm_queueJsonSave, "GameMonkeyScript");
    machine.RegisterLibraryFunction("saveTableToCompressedJsonSaveRequest", gm_queueJsonSave, "GameMonkeyScript");
    machine.RegisterLibraryFunction("loadTableFromJsonSaveRequest", gm_loadJsonSave, "GameMonkeyScript");
    machine.RegisterLibraryFunction("clean", gm_gmsClean, "GameMonkeyScript");
    machine.RegisterLibraryFunction("setIsCheckingInfiniteLoop", gm_gmsSetIsCheckingInfiniteLoop, "GameMonkeyScript");
    machine.RegisterLibraryFunction("getNumObjectsInGC", gm_gmsGetNumObjectsInGC, "GameMonkeyScript");
    machine.RegisterLibraryFunction("SAVEDATA_getSystemFreeSpaceQuota", gm_freeQuota);
    machine.RegisterLibraryFunction("SAVEDATA_getSystemFreeSpaceMedia", gm_freeSaveMedia);
    machine.RegisterLibraryFunction("SAVEDATA_doRequest", gm_doRequest);
    machine.RegisterLibraryFunction("SAVEDATA_isRequestDone", gm_requestDone);
    machine.RegisterLibraryFunction("SAVEDATA_processRequest", gm_processSaveRequest);
    machine.RegisterLibraryFunction("SAVEDATA_clearRequest", gm_clearSaveRequest);
    machine.RegisterLibraryFunction("SAVEDATA_abortLoad", gm_dlNop);
    machine.RegisterLibraryFunction("raycastOne", gm_raycastOne, "Physics");
    machine.RegisterLibraryFunction("raycast", gm_raycast, "Physics");
    machine.RegisterLibraryFunction("SYSTEMHELPER_NotifyEvent", gm_notifyEvent);
    machine.RegisterLibraryFunction("isShapeSensor", gm_isShapeSensor, "Physics");
    machine.RegisterLibraryFunction("getEntityFromShapeID", gm_entityFromShape, "Physics");
    machine.RegisterLibraryFunction("getBodyFromShapeID", gm_bodyFromShape, "Physics");
    machine.RegisterLibraryFunction("getShapeByID", gm_shapeById, "Physics");
    machine.RegisterLibraryFunction("PHYSICSBODY_GetBodyByID", gm_bodyById);
    machine.RegisterLibraryFunction("isKeyPressed", gm_keyPressed, "Input");
    machine.RegisterLibraryFunction("isControllerPresent", gm_controllerPresent, "Input");
    machine.RegisterLibraryFunction("getJoystickAxis", gm_joyAxis, "Input");
    machine.RegisterLibraryFunction("getFrontTouchCount", gm_touchCount, "Input");
    machine.RegisterLibraryFunction("getBackTouchCount", gm_touchCount, "Input");
    machine.RegisterLibraryFunction("getMousePos", gm_mousePos, "Input");
    machine.RegisterLibraryFunction("getMousePosVec", gm_mousePos, "Input");
    machine.RegisterLibraryFunction("isAltPressed", gm_altPressed, "Input");
    machine.RegisterLibraryFunction("isShiftPressed", gm_shiftPressed, "Input");
    machine.RegisterLibraryFunction("isControlPressed", gm_controlPressed, "Input");
    const char* keys[] = {
        "KEYBOARD_UP", "KEYBOARD_DOWN", "KEYBOARD_LEFT", "KEYBOARD_RIGHT", "KEYBOARD_SPACE", "KEYBOARD_ENTER",
        "KEYBOARD_ESCAPE", "KEYBOARD_TAB", "KEYBOARD_BACKSPACE", "KEYBOARD_LEFTSHIFT", "KEYBOARD_RIGHTSHIFT",
        "KEYBOARD_LEFTCONTROL", "KEYBOARD_RIGHTCONTROL", "KEYBOARD_LEFTALT", "KEYBOARD_A", "KEYBOARD_B",
        "KEYBOARD_C", "KEYBOARD_D", "KEYBOARD_E", "KEYBOARD_F", "KEYBOARD_G", "KEYBOARD_H", "KEYBOARD_I",
        "KEYBOARD_J", "KEYBOARD_K", "KEYBOARD_L", "KEYBOARD_M", "KEYBOARD_N", "KEYBOARD_O", "KEYBOARD_P",
        "KEYBOARD_Q", "KEYBOARD_R", "KEYBOARD_S", "KEYBOARD_T", "KEYBOARD_U", "KEYBOARD_V", "KEYBOARD_W",
        "KEYBOARD_X", "KEYBOARD_Y", "KEYBOARD_Z", "KEYBOARD_0", "KEYBOARD_1", "KEYBOARD_2", "KEYBOARD_3",
        "KEYBOARD_4", "KEYBOARD_5", "KEYBOARD_6", "KEYBOARD_7", "KEYBOARD_8", "KEYBOARD_9", "KEYBOARD_F1",
        "KEYBOARD_F2", "KEYBOARD_F3", "KEYBOARD_F4", "KEYBOARD_F5", "KEYBOARD_F6", "KEYBOARD_F9", "KEYBOARD_F11",
        "JOYSTICK0_UP", "JOYSTICK0_DOWN", "JOYSTICK0_LEFT", "JOYSTICK0_RIGHT", "JOYSTICK0_CROSS", "JOYSTICK0_CIRCLE",
        "JOYSTICK0_SQUARE", "JOYSTICK0_TRIANGLE", "JOYSTICK0_L1", "JOYSTICK0_R1", "JOYSTICK0_L2", "JOYSTICK0_R2",
        "JOYSTICK0_START", "JOYSTICK0_SELECT", "JOYSTICK0_ACCEPT", "JOYSTICK0_CANCEL", "JOYSTICK0_LS_UP",
        "JOYSTICK0_LS_DOWN", "JOYSTICK0_LS_LEFT", "JOYSTICK0_LS_RIGHT", "JOYSTICK0_RS_UP", "JOYSTICK0_RS_DOWN",
    };
    for (int i = 0; i < (int)(sizeof(keys) / sizeof(keys[0])); ++i)
        machine.GetGlobals()->Set(&machine, keys[i], gmVariable(i + 1));
    machine.RegisterLibraryFunction("getAllEntities", gm_getAllEntities, "EntityManager");
    machine.RegisterLibraryFunction("getEntity", gm_entityByID, "EntityManager");
    machine.RegisterLibraryFunction("getEntityFromUID", gm_entityByUID, "EntityManager");
    machine.RegisterLibraryFunction("isEntityIDValid", gm_entityIDValid, "EntityManager");
    machine.RegisterLibraryFunction("getRandomEntity", gm_getRandomEntity, "EntityManager");
    machine.RegisterLibraryFunction("getRandomPlayer", gm_getRandomPlayer, "EntityManager");
    machine.RegisterLibraryFunction("getAllNonManualEntities", gm_getAllEntities, "EntityManager");
    machine.RegisterLibraryFunction("getAllPlayerEntities", gm_getAllEntities, "EntityManager");
    machine.RegisterLibraryFunction("getAllPlayerEntitiesRandomly", gm_getAllEntities, "EntityManager");
    machine.RegisterLibraryFunction("getEntitiesNear", gm_getAllEntities, "EntityManager");
    machine.RegisterLibraryFunction("getEntitiesRoughlyWithin", gm_getAllEntities, "EntityManager");
    machine.RegisterLibraryFunction("getNumEntities", gm_entityCount, "EntityManager");
    machine.RegisterLibraryFunction("getNumPlayers", gm_entityCount, "EntityManager");
    machine.RegisterLibraryFunction("flush", gm_entityFlush, "EntityManager");
    machine.RegisterLibraryFunction("deleteAllEntities", gm_deleteAllEntities, "EntityManager");
    machine.RegisterLibraryFunction("createEntity", gm_createEntity, "EntityManager");
    machine.RegisterLibraryFunction("createEntityAsPlayer", gm_createEntity, "EntityManager");
    machine.RegisterLibraryFunction("SetIsOccludingUpdates", gm_occludeUpdates);
    machine.RegisterLibraryFunction("SuperTool", gm_occludeUpdates);
    machine.RegisterLibraryFunction("SYSTEM_GetOSDescription", gm_osDescription);
    machine.RegisterLibraryFunction("ClearTable", gm_clearTable);
    machine.RegisterLibraryFunction("INSTRUMENT", gm_instrument);
    machine.RegisterLibraryFunction("SEQUENCER", gm_stubTable);
    machine.RegisterLibraryFunction("SEQUENCERACTION", gm_stubTable);
    machine.RegisterLibraryFunction("ENVELOPE", gm_envelope);
    machine.GetGlobals()->Set(&machine, "SW", gmVariable(39.0365f / 64.0f));
    // Retail sprite geometry uses a 960x540 reference, independently of the host window.
    machine.GetGlobals()->Set(&machine, "PX2SW", gmVariable(39.0365f / 960.0f));
    machine.GetGlobals()->Set(&machine, "PI", gmVariable(3.141592653589793f));
    machine.GetGlobals()->Set(&machine, "TWOPI", gmVariable(6.283185307179586f));
    machine.GetGlobals()->Set(&machine, "PIBYTWO", gmVariable(1.5707963267948966f));
    machine.GetGlobals()->Set(&machine, "PLAYER_Z", gmVariable(0.0f));
    machine.GetGlobals()->Set(&machine, "GROUND_Z", gmVariable(1.0f));
    machine.GetGlobals()->Set(&machine, "FIREGROUND_Z", gmVariable(1.2f));
    machine.GetGlobals()->Set(&machine, "PLAYER_MODE_NOTE_Z", gmVariable(-1.0f));
    machine.GetGlobals()->Set(&machine, "FRONT_Z", gmVariable(5.0f));
    // Retail background layers add up to 400 * BACK_CONVERSION (3.2).
    // Keep that entire band behind notes and gameplay without changing process-layer ordering.
    machine.GetGlobals()->Set(&machine, "BG_Z", gmVariable(-5.0f));
    machine.GetGlobals()->Set(&machine, "ZINCER", gmVariable(0.001f));
    machine.GetGlobals()->Set(&machine, "NORMAL_GROUNDSTYLEID", gmVariable(0));
    machine.GetGlobals()->Set(&machine, "NOCLIMB_GROUNDSTYLEID", gmVariable(1));
    machine.GetGlobals()->Set(&machine, "FIRE_GROUNDSTYLEID", gmVariable(2));
    machine.GetGlobals()->Set(&machine, "DANGER_GROUNDSTYLEID", gmVariable(3));
    machine.GetGlobals()->Set(&machine, "ICE_GROUNDSTYLEID", gmVariable(4));
    machine.GetGlobals()->Set(&machine, "MUD_GROUNDSTYLEID", gmVariable(5));
    machine.GetGlobals()->Set(&machine, "BOUNCY_GROUNDSTYLEID", gmVariable(6));
    machine.GetGlobals()->Set(&machine, "TEXTALIGN_LEFT", gmVariable(0));
    machine.GetGlobals()->Set(&machine, "TEXTALIGN_CENTER", gmVariable(1));
    machine.GetGlobals()->Set(&machine, "TEXTALIGN_RIGHT", gmVariable(2));
    machine.GetGlobals()->Set(&machine, "SELECTED_ENTITY_DESCRIPTION", gmVariable(1));
    machine.GetGlobals()->Set(&machine, "BACK_CONVERSION", gmVariable(0.008f));
    machine.GetGlobals()->Set(&machine, "STEP_OFF", gmVariable(0));
    machine.GetGlobals()->Set(&machine, "STEP_ON", gmVariable(1));
    machine.GetGlobals()->Set(&machine, "STEP_SUSTAIN", gmVariable(2));
    machine.RegisterLibraryFunction("SEQUENCE_FromTable", gm_sequenceFromTable);
    machine.RegisterLibraryFunction("SEQUENCE_FromString", gm_dlNop);
    machine.RegisterLibraryFunction("SEQUENCE_ToTable", gm_sequenceToTable);
    machine.RegisterLibraryFunction("SEQUENCE_ToString", gm_dlNop);
    machine.GetGlobals()->Set(&machine, "SIXTEENTH_NOTE", gmVariable(2));
    machine.GetGlobals()->Set(&machine, "EIGHTH_NOTE", gmVariable(4));
    machine.GetGlobals()->Set(&machine, "QUARTER_NOTE", gmVariable(8));
    machine.GetGlobals()->Set(&machine, "HALF_NOTE", gmVariable(16));
    machine.GetGlobals()->Set(&machine, "WHOLE_NOTE", gmVariable(32));
    const char* categories[] = {
        "PLAYER_COLLISION_CATEGORY", "PLAYERSENSOR_COLLISION_CATEGORY", "GROUND_COLLISION_CATEGORY",
        "STRUCTURE_COLLISION_CATEGORY", "CREATURE_COLLISION_CATEGORY", "DANGER_COLLISION_CATEGORY",
        "BOULDER_COLLISION_CATEGORY", "BULLET_COLLISION_CATEGORY", "SCREENWALL_COLLISION_CATEGORY",
        "LINE_COLLISION_CATEGORY", "INTERACTIVE_COLLISION_CATEGORY", "VISUAL_COLLISION_CATEGORY",
        "MOVING_ENTITY_COLLISION_CATEGORY",
    };
    for (int i = 0; i < (int)(sizeof(categories) / sizeof(categories[0])); ++i)
        machine.GetGlobals()->Set(&machine, categories[i], gmVariable(1 << i));
    machine.GetGlobals()->Set(&machine, "ALL_COLLISION_CATEGORIES", gmVariable(-1));
    machine.RegisterLibraryFunction("runProcess", gm_runProcess, "GameSystem");
    machine.RegisterLibraryFunction("getProcess", gm_getProcess, "GameSystem");
    machine.RegisterLibraryFunction("vector2D", gm_vector2D);
    machine.RegisterLibraryFunction("MATHUTIL_CalculateExponentialDecay", gm_expDecay);
    machine.RegisterLibraryFunction("MATHUTIL_CalculateExponentialDecayReversed", gm_expDecayRev);
    machine.RegisterLibraryFunction("MATHUTIL_GETINRANGE", gm_inRange);
    machine.RegisterLibraryFunction("MATHUTIL_GetPercentageInRange", gm_percentageInRange);
    machine.RegisterLibraryFunction("MATHUTIL_GetTrianglePercentage", gm_trianglePercentage);
    machine.RegisterLibraryFunction("MATHUTIL_GetAngleRad", gm_angleRad);
    machine.RegisterLibraryFunction("MATHUTIL_DEGTORAD", gm_degToRad);
    machine.RegisterLibraryFunction("MATHUTIL_GetSignedAngleDistance", gm_signedAngleDistance);
    machine.RegisterLibraryFunction("MATHUTIL_GetAngleDistance", gm_angleDistance);
    machine.RegisterLibraryFunction("MATHUTIL_FindClosestPointOnLine", gm_closestPointOnLine);
    machine.RegisterLibraryFunction("MATHUTIL_GetClosestPointOnLineSegment", gm_closestPointOnLine,
                                    nullptr, (const void*)(intptr_t)1);
    machine.RegisterLibraryFunction("MATHUTIL_GetRadiansBetween", gm_radiansBetween);
    machine.RegisterLibraryFunction("MATHUTIL_Rotate", gm_rotateVec);
    machine.RegisterLibraryFunction("MATHUTIL_FindCircleCircleIntersection", gm_circleIntersection);
    machine.RegisterLibraryFunction("GAME_CalculateFillVerts", gm_fillVerts);
    machine.RegisterLibraryFunction("GAME_CalculateTriangleFillVerts", gm_fillTriVerts);
    machine.RegisterTypeOperator(GM_TABLE, O_GETDOT, nullptr, opTableGetDot);
    machine.RegisterTypeOperator(GM_TABLE, O_SETDOT, nullptr, opTableSetDot);
    machine.RegisterTypeOperator(GM_TABLE, O_GETIND, nullptr, opTableGetInd);
    machine.RegisterTypeOperator(GM_TABLE, O_SETIND, nullptr, opTableSetInd);
    machine.RegisterTypeOperator(GM_TABLE, O_ADD, nullptr, opTableAdd);
    machine.RegisterTypeOperator(GM_TABLE, O_SUB, nullptr, opTableSub);
    machine.RegisterTypeOperator(GM_TABLE, O_MUL, nullptr, opTableMul);
    machine.RegisterTypeOperator(GM_STRING, O_MUL, nullptr, opStringMul);
    machine.RegisterTypeOperator(GM_TABLE, O_DIV, nullptr, opTableDiv);
    machine.RegisterTypeOperator(GM_TABLE, O_NEG, nullptr, opTableNeg);
    machine.RegisterLibraryFunction("PRINTINFO", gm_printInfo);
    machine.RegisterLibraryFunction("IsNull", gm_isNull);
    machine.RegisterLibraryFunction("VIDEOHELPER_DrawFilledPolygon", gm_drawFilledPolygon);
    machine.RegisterLibraryFunction("VIDEOHELPER_DrawFilledCircle", gm_drawFilledCircle);
    machine.RegisterLibraryFunction("VIDEOHELPER_DrawFilledDonut", gm_drawFilledDonut);
    machine.RegisterLibraryFunction("VIDEOHELPER_CreateTextBubble", gm_createTextBubble);
    machine.RegisterLibraryFunction("getTexture", gm_getTexture, "Video");
    machine.RegisterLibraryFunction("loadTexture", gm_videoLoadTexture, "Video");
    machine.RegisterLibraryFunction("unloadTextureByHandle", gm_videoUnloadTextureByHandle, "Video");
    machine.RegisterLibraryFunction("unloadTexture", gm_videoUnloadTextureByHandle, "Video");
    machine.RegisterLibraryFunction("artTestUnloadTexturesFromFile", gm_dlNop, "Video");
    machine.RegisterLibraryFunction("createDrawList", gm_createDrawList, "Video");
    machine.RegisterLibraryFunction("createDynamicDrawList", gm_createDrawList, "Video");
    machine.RegisterLibraryFunction("loadAnimation", gm_loadAnimation, "Video");
    machine.RegisterLibraryFunction("beginShape", gm_videoBeginShape, "Video");
    machine.RegisterLibraryFunction("createPalette", gm_stubTable, "Video");
    registerInputKeys(machine);
    machine.RegisterLibraryFunction("COLOURSCHEME_SetColour", gm_schemeSetColour);
    machine.RegisterLibraryFunction("COLOURSCHEME_SetInterpolatedColour", gm_schemeSetInterpolated);
    machine.RegisterLibraryFunction("COLOURSCHEME_SetAnimationPaletteColour", gm_setAnimationPaletteColour);
    machine.RegisterLibraryFunction("COLOURSCHEME_SetGeneratedPaletteColour", gm_setGeneratedPaletteColour);
    machine.RegisterLibraryFunction("COLOURSCHEME_SetTexturePaletteColour", gm_dlNop);
    machine.RegisterLibraryFunction("COLOURSCHEME_SetColourScheme", gm_setColourScheme);
    machine.RegisterLibraryFunction("COLOURSCHEME_GetCurrentSchemeID", gm_getColourScheme);
    const char* shapeTypes[] = {"SHAPETYPE_LINES", "SHAPETYPE_LINESTRIP", "SHAPETYPE_LINELOOP", "SHAPETYPE_TRIANGLES",
                                "SHAPETYPE_TRIANGLESTRIP", "SHAPETYPE_TRIANGLEFAN", "SHAPETYPE_QUADS"};
    for (int i = 0; i < 7; ++i) machine.GetGlobals()->Set(&machine, shapeTypes[i], gmVariable(i));
    {
        gmVariable video = machine.GetGlobals()->Get(&machine, "Video");
        if (video.m_type == GM_TABLE) {
            bindDrawSurface(&machine, (gmTableObject*)GM_MOBJECT(&machine, video.m_value.m_ref));
            ensureVideoDrawList(&machine);
        }
    }
    machine.RegisterLibraryFunction("PHYSICSSHAPECOLLECTIONDEF", gm_shapeDef);
    machine.RegisterLibraryFunction("loadScript", gm_loadScript, "GameMonkeyScript", &vfs);

    for (const char* dependency : {"Platformer/CoryPopup.gm", "Platformer/ScrollingString.gm"}) {
        const auto source = vfs.readText(dependency);
        if (!source) {
            std::fprintf(stderr, "failed to read %s\n", dependency);
            return 1;
        }
        if (machine.ExecuteString(source->c_str(), nullptr, true, dependency)) {
            dumpLog(machine);
            return 1;
        }
    }
    if (dumpLog(machine)) return campaignTest || menuTest ? 1 : 0;

    const int errors = machine.ExecuteString(text->c_str(), nullptr, true, scriptPath.c_str());
    if (errors) {
        dumpLog(machine);
        return 1;
    }
    if (dumpLog(machine)) return campaignTest || menuTest ? 1 : 0;
    ensureGlobalVertexBuffers(machine);
    if (!bootMain(machine)) return 1;
    if (campaignTest) {
        const int errors = machine.ExecuteString(R"(
            global SAVE_DATA = SAVEDATAHELPER_MakeNewSave(true);
            SAVE_DATA.screenScale = 1.0;
            SAVEDATAHELPER_UpdateRecords();
            foreach (record in RECORD_LIST.campaignList) {
                if (record.recordName == "Tutorials") {
                    local track = record.tracks[0];
                    SAVEDATAHELPER_SetLevelData({
                        mode="play", playMode="play", campaign=true,
                        recordName=record.recordName, baseFilename=track.baseFilename,
                        trackName=track.trackName, artist=record.musicianName,
                        graphicArtist=record.artistName, levelUnlocks=track.unlock,
                        leaderboardURL="global/~campaign:" + track.baseFilename
                    });
                }
            }
            global DONT_SIGN_IN = true;
        )", nullptr, true, "campaign-selftest.gm");
        if (errors || dumpLog(machine)) return 1;
    }
    if (menuTest) {
        const int errors = machine.ExecuteString(R"(
            local data = SAVEDATAHELPER_MakeNewSave(false);
            data.screenScale = null;
            GameMonkeyScript.saveTableToJsonSaveRequest("save.json", data);
            SAVEDATA_doRequest();
            SAVEDATA_clearRequest(true);
            global SAVE_DATA = null;
        )", nullptr, true, "menu-selftest.gm");
        if (errors || dumpLog(machine)) return 1;
    }
    {
        const gmVariable errors = machine.GetGlobals()->Get(&machine, "SAVE_ERRORS");
        if (errors.m_type == GM_TABLE) {
            auto* handlers = (gmTableObject*)GM_MOBJECT(&machine, errors.m_value.m_ref);
            // Retail lists error handlers only; success must not open a dialog.
            if (handlers->Get(gmVariable(0)).m_type == GM_NULL)
                handlers->Set(&machine, 0, gmVariable(machine.AllocFunctionObject(gm_saveSucceeded)));
        }
    }
    if (dumpLog(machine)) return campaignTest || menuTest ? 1 : 0;
    if (machine.GetGlobals()->Get(&machine, "VIDEOHELPER_DrawFilledRect").m_type != GM_FUNCTION)
        machine.RegisterLibraryFunction("VIDEOHELPER_DrawFilledRect", gm_drawFilledRect);
    if (machine.GetGlobals()->Get(&machine, "VIDEOHELPER_DrawRect").m_type != GM_FUNCTION)
        machine.RegisterLibraryFunction("VIDEOHELPER_DrawRect", gm_drawRect);
    if (machine.GetGlobals()->Get(&machine, "VIDEOHELPER_DrawFilledRectCentered").m_type != GM_FUNCTION)
        machine.RegisterLibraryFunction("VIDEOHELPER_DrawFilledRectCentered", gm_drawFilledRectCentered);
    if (machine.GetGlobals()->Get(&machine, "VIDEOHELPER_DrawFilledRoundedRectCentered").m_type != GM_FUNCTION)
        machine.RegisterLibraryFunction("VIDEOHELPER_DrawFilledRoundedRectCentered", gm_drawFilledRoundRect);
    if (machine.GetGlobals()->Get(&machine, "VIDEOHELPER_DrawRoundedRectCentered").m_type != GM_FUNCTION)
        machine.RegisterLibraryFunction("VIDEOHELPER_DrawRoundedRectCentered", gm_drawRoundRect);
    machine.RegisterLibraryFunction("VIDEOHELPER_DrawFilledHalfRoundedRectCentered", gm_drawFilledHalfRoundRect);
    if (machine.GetGlobals()->Get(&machine, "VIDEOHELPER_DrawCircle").m_type != GM_FUNCTION)
        machine.RegisterLibraryFunction("VIDEOHELPER_DrawCircle", gm_drawCircle);

    // Kernel js* (xpad / xpadneo) for Xbox USB and Bluetooth. HIDAPI opens the
    // same pad and then reports empty axes, which hid the working joystick.
    SDL_SetHint(SDL_HINT_JOYSTICK_HIDAPI, "0");
    SDL_SetHint(SDL_HINT_JOYSTICK_HIDAPI_XBOX, "0");
    SDL_SetHint(SDL_HINT_JOYSTICK_LINUX_CLASSIC, "1");
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_GAMEPAD | SDL_INIT_JOYSTICK)) {
        std::fprintf(stderr, "SDL_Init failed: %s\n", SDL_GetError());
        return 1;
    }
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
    const int screenW = 1280;
    const int screenH = 720;
    SDL_Window* window = SDL_CreateWindow("Sound Shapes", screenW, screenH, SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE);
    Draw draw;
    if (!window || !draw.init(window)) {
        std::fprintf(stderr, "OpenGL window failed: %s\n", SDL_GetError());
        if (window) SDL_DestroyWindow(window);
        SDL_Quit();
        return 1;
    }
    g_draw = &draw;
    g_audio.setMaster(g_masterVolume);
    if (!g_audio.open()) std::fprintf(stderr, "audio open failed: %s\n", SDL_GetError());
    uploadPendingAnimFrames();

    SDL_SetJoystickEventsEnabled(true);
    SDL_SetGamepadEventsEnabled(true);
    SDL_UpdateJoysticks();
    logJoystickScan();
    SDL_Gamepad* pad = campaignTest || menuTest ? nullptr : openBestGamepad();

    gmVariable active = machine.GetGlobals()->Get(&machine, "__ss_boot");
    if (!level.empty()) {
        gmVariable started = startLevel(machine, vfs, level, levelPath, mode);
        const float viewH = 16.0f;
        const float viewW = viewH * (float)screenW / (float)screenH;
        draw.addClear(0.04f, 0.045f, 0.07f, 1.0f);
        if (draw.ready()) draw.flush(screenW, screenH, -viewW * 0.5f, viewW * 0.5f, -viewH * 0.5f, viewH * 0.5f);
        if (dumpLog(machine)) {
            g_draw = nullptr;
            g_audio.close();
            draw.shutdown();
            SDL_DestroyWindow(window);
            SDL_Quit();
            if (!campaignSaveDirectory.empty()) {
                std::filesystem::remove(campaignSaveDirectory / "save.json");
                std::filesystem::remove(campaignSaveDirectory / "myLevels_toc.json");
                std::filesystem::remove(campaignSaveDirectory);
            }
            return 0;
        }
        if (started.m_type != GM_TABLE) {
            g_draw = nullptr;
            g_audio.close();
            draw.shutdown();
            SDL_DestroyWindow(window);
            SDL_Quit();
            return 1;
        }
        active = started;
    }

    bool inited = false;
    bool quit = false;
    int ran = 0;
    int startupFrames = 0;
    unsigned startupSeen = 0;
    StartupPresentation startup(level.empty() && scriptPath == "Main.gm");
    const auto startupSave = menuTest ? readSave("save.json") : std::optional<std::string>{};
    Uint64 prev = SDL_GetTicks();
    while (!quit && (frames <= 0 || ran - (menuTest ? startupFrames : 0) < frames)) {
        // Shapes from the previous frame are garbage after a screen-change
        // collection. Drop the raw pointers before any script runs.
        g_shapeList.clear();
        g_buildList = nullptr;
        SDL_Event event;
        while (SDL_PollEvent(&event)) {
            if (event.type == SDL_EVENT_QUIT) quit = true;
            else if (campaignTest || menuTest) continue;
            else if (event.type == SDL_EVENT_KEY_DOWN) hostKey((int)event.key.scancode, true);
            else if (event.type == SDL_EVENT_KEY_UP) hostKey((int)event.key.scancode, false);
            else if (event.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN) hostPadButton((int)event.gbutton.button, true);
            else if (event.type == SDL_EVENT_GAMEPAD_BUTTON_UP) hostPadButton((int)event.gbutton.button, false);
            else if (event.type == SDL_EVENT_GAMEPAD_AXIS_MOTION && pad && event.gaxis.which == SDL_GetGamepadID(pad)) {
                pollGamepadAxes(pad);
            } else if (event.type == SDL_EVENT_JOYSTICK_BUTTON_DOWN)
                hostJoystickButton((int)event.jbutton.button, true);
            else if (event.type == SDL_EVENT_JOYSTICK_BUTTON_UP)
                hostJoystickButton((int)event.jbutton.button, false);
            else if (event.type == SDL_EVENT_JOYSTICK_AXIS_MOTION && pad) {
                SDL_Joystick* joy = SDL_GetGamepadJoystick(pad);
                if (joy && event.jaxis.which == SDL_GetJoystickID(joy)) pollGamepadAxes(pad);
            }
            else if (event.type == SDL_EVENT_GAMEPAD_ADDED) adoptGamepad(pad, event.gdevice.which);
            else if (event.type == SDL_EVENT_JOYSTICK_ADDED) {
                if (SDL_IsGamepad(event.jdevice.which)) adoptGamepad(pad, event.jdevice.which);
            } else if (event.type == SDL_EVENT_GAMEPAD_REMOVED && pad && event.gdevice.which == SDL_GetGamepadID(pad)) {
                closeGamepad(pad);
                pad = openBestGamepad();
            } else if (event.type == SDL_EVENT_JOYSTICK_REMOVED && pad &&
                       event.jdevice.which == SDL_GetGamepadID(pad)) {
                closeGamepad(pad);
                pad = openBestGamepad();
            }
        }
        if (!campaignTest && !menuTest) {
            SDL_UpdateJoysticks();
            refreshGamepad(pad);
            if (pad) {
                notePad("gamepad", SDL_GetGamepadName(pad));
                pollGamepadButtons(pad);
                pollGamepadAxes(pad);
            } else {
                openRawJoystick();
                if (g_rawJoy) {
                    notePad("joystick", SDL_GetJoystickName(g_rawJoy));
                    pollRawJoystick(g_rawJoy);
                } else if (openLinuxPad()) {
                    notePad("js", g_linuxPad.name);
                    pollLinuxPad();
                }
            }
        }
        const Uint64 now = SDL_GetTicks();
        float dt = (float)(now - prev);
        prev = now;
        if (dt > 100.0f) dt = 100.0f;
        if (dt < 1.0f) dt = 1000.0f / 60.0f;
        if (campaignTest || menuTest) dt = 1000.0f / 60.0f;
        g_updateInterval = dt;
        if (startup.active()) {
            const bool drawn = drawStartupScreen(machine, startup.index);
            const bool inspect = menuTest && startup.index < g_startupScreens.size() && !(startupSeen & (1u << startup.index));
            if (inspect) {
                startupSeen |= 1u << startup.index;
                if (!drawn || readSave("save.json") != startupSave) {
                    std::fprintf(stderr, "FAIL: startup screen %zu renders before profile initialization\n", startup.index);
                    ++campaignFailures;
                }
            }
            flushDeferredDrawLists();
            std::vector<uint8_t> pixels;
            draw.flush(screenW, screenH, -8.0f/9, 8.0f/9, -0.5f, 0.5f, inspect ? &pixels : nullptr);
            if (inspect) checkStartupFrame(startup.index, pixels, screenW, screenH, campaignFailures);
            startup.advance(dt, keyDown(keyOf(nullptr, "JOYSTICK0_ACCEPT")) || keyDown(keyOf(nullptr, "KEYBOARD_X")));
            if (!startup.active()) g_aspectView = false;
            ++ran;
            ++startupFrames;
            continue;
        }
        if (menuTest) {
            const int menuFrame = ran - startupFrames;
            checkMenuGameplay(machine, menuFrame, campaignFailures);
            if (menuFrame == 60 || menuFrame == 240 || menuFrame == 360 || menuFrame == 900) hostKey(SDL_SCANCODE_RETURN, true);
            if (menuFrame == 61 || menuFrame == 241 || menuFrame == 361 || menuFrame == 901) hostKey(SDL_SCANCODE_RETURN, false);
            if (menuFrame == 2180 || menuFrame == 2600 || menuFrame == 4300) hostKey(SDL_SCANCODE_RETURN, true);
            if (menuFrame == 2181 || menuFrame == 2601 || menuFrame == 4301) hostKey(SDL_SCANCODE_RETURN, false);
            if (menuFrame == 1100) hostKey(SDL_SCANCODE_RIGHT, true);
            if (menuFrame == 1150) hostKey(SDL_SCANCODE_RIGHT, false);
        }
        if (pauseProcessIndex(&machine) < 0) g_simMs += dt;
        uploadPendingAnimFrames();
        if (pauseProcessIndex(&machine) < 0) stepHostAnims(dt);
        stepSequencer(machine, dt);
        ensureVideoLibrary(machine);
        machine.Execute((gmuint32)dt);
        const gmVariable gameDt(dt);
        runGameCallback(machine, "GAME_Update", &gameDt, 1);
        pruneTerminatedProcesses(machine);
        {
            gmVariable rooted = machine.GetGlobals()->Get(&machine, "__ss_active");
            if (rooted.m_type == GM_TABLE) {
                if (active.m_type != GM_TABLE || active.m_value.m_ref != rooted.m_value.m_ref) inited = false;
                active = rooted;
            }
        }
        patchMainLoadingScreen(machine, active);
        hostDismissLoadingOverlay(machine, active);
        Colour background{0.04f, 0.045f, 0.07f, 1.0f};
        if (g_colourScheme != 0) schemeColour("clear", background);
        draw.addClear(background.r, background.g, background.b, 1.0f);
        bool stop = false;
        if (!inited) {
            gmVariable initResult;
            const gmThread::State initState = callMethod(machine, active, "init", nullptr, 0, &initResult);
            dumpLog(machine);
            if (failed(initState)) stop = true;
            else {
                inited = initFinished(initResult);
                if (inited && active.m_type == GM_TABLE) {
                    auto* table = (gmTableObject*)GM_MOBJECT(&machine, active.m_value.m_ref);
                    table->Set(&machine, "_hostInited", gmVariable(1));
                }
            }
        }
        if (!stop) {
            if (inited) stepAdditionalProcesses(machine, active, "init", nullptr, 0);
            logLevelEntitySummary(machine, active);
            {
                gmVariable groundOwner = levelMain(&machine);
                if (groundOwner.m_type != GM_TABLE) groundOwner = active;
                ensureGroundProcess(machine, groundOwner);
            }
            ensureEntityGameProcess(machine, active);
            if (levelStarted(machine, active)) revealPlayerWhenSpawned(machine);
            gmVariable dtArg((float)dt);
            auto runStep = [&](const char* step, const gmVariable* arg, int argc, bool fatal) {
                if (stop) return;
                if (failed(callMethod(machine, active, step, arg, argc, nullptr))) {
                    dumpLog(machine);
                    if (fatal) stop = true;
                }
            };
            patchLevelConfigureList(machine, active);
            patchAllEntityConfigureData(machine);
            patchMainLoadingScreen(machine, active);
            // Keep the spawn animation on-screen before teleporting the campaign player.
            if (campaignTest && ran >= 400 && (ran > 880 || levelStarted(machine, active))) {
                checkCampaignGameplay(machine, ran - 400, campaignFailures);
                if (ran == 1180) campaignChecked = true;
            }
            // Draw before update so update can clear loadingScreen after it was rendered this frame.
            runGameCallback(machine, "GAME_PreDraw");
            runStep("preDraw", nullptr, 0, false);
            if (!stop) stepAdditionalProcesses(machine, active, "preDraw", nullptr, 0);
            if (!stop) drawScriptedPlayers(machine, active);
            runStep("draw", nullptr, 0, false);
            if (!stop) stepAdditionalProcesses(machine, active, "draw", nullptr, 0);
            if (!stop && levelStarted(machine, active)) drawLevelGrounds(machine);
            if (!stop) stepScriptedEntityDraw(machine, active);
            runStep("postDraw", nullptr, 0, false);
            if (!stop) stepAdditionalProcesses(machine, active, "postDraw", nullptr, 0);
            const int savedLayer = g_processDrawLayer;
            g_processDrawLayer = (int)g_processStack.size() + 1;
            runGameCallback(machine, "GAME_PostDraw");
            g_processDrawLayer = savedLayer;
            if (!stop) {
                if (processCanUpdate(&machine, active)) runStep("update", &dtArg, 1, false);
                ensureJumpNormal(machine);
                stepGameplayBehaviors(machine, active, "update", &dtArg, 1);
                stepGameplayBehaviors(machine, active, "postUpdate", &dtArg, 1);
                stepAdditionalProcesses(machine, active, "update", &dtArg, 1);
                stepAdditionalProcesses(machine, active, "postUpdate", &dtArg, 1);
                if (levelStarted(machine, active) && pauseProcessIndex(&machine) < 0) {
                    g_inputEnabled = true;
                    stepHostMotion(machine, (float)dt);
                    dispatchPlayerTouches(machine);
                    if (machine.GetGlobals()->Get(&machine, "Platformer_EntityPacks_CraigCat").m_type == GM_FUNCTION)
                        dispatchCraigCatTouches(machine);
                    stepPlayCamera(machine, (float)dt);
                }
                resetPlayerTestFn(machine, active);
            }
        }
        flushDeferredDrawLists();
        float left = 0, right = 0, bottom = 0, top = 0;
        viewRect(left, right, bottom, top);
        if (draw.ready()) draw.flush(screenW, screenH, left, right, bottom, top);
        else draw.clearCommands();
        if (stop) break;
        ++ran;
    }
    if (!quit && frames > 0) {
        std::fprintf(stdout, "frames %d tris %d scheme %d cam %.2f %.2f %.2f prints %d step %d\n", ran, g_triCount, g_colourScheme,
                     g_camX, g_camY, g_camZ, g_textPrints, g_seqStep);
    }

    g_draw = nullptr;
    g_audio.close();
    closeGamepad(pad);
    draw.shutdown();
    SDL_DestroyWindow(window);
    SDL_Quit();
    if (!campaignSaveDirectory.empty()) {
        std::filesystem::remove(campaignSaveDirectory / "save.json");
        std::filesystem::remove(campaignSaveDirectory / "myLevels_toc.json");
        std::filesystem::remove(campaignSaveDirectory);
    }
    if (campaignTest || menuTest) {
        if (campaignTest && !campaignChecked) ++campaignFailures;
        if (menuTest && (ran - startupFrames < 5800 || startupSeen != (1u << g_startupScreens.size()) - 1)) ++campaignFailures;
        if (g_scriptExceptions) {
            std::fprintf(stderr, "FAIL: %s raised %d script exceptions\n", menuTest ? "menu" : "campaign", g_scriptExceptions);
            ++campaignFailures;
        }
        std::fprintf(stdout, "host selftests: %s (%d failures)\n", menuTest ? "menu" : "campaign", campaignFailures);
    }
    return campaignFailures ? 1 : 0;
}
