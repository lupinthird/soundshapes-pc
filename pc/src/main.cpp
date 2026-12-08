#include "host.hpp"

#include <SDL3/SDL.h>

#include <chrono>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

namespace {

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

} // namespace

int main(int argc, char** argv) {
    std::string psarc;
    std::vector<std::string> patches;
    std::vector<std::string> assetDirectories;
    bool discoverPatch = true;
    std::string level;
    bool headless = false;
    bool tapAccept = false;
    bool holdRight = false;
    int frames = 0;
    for (int i = 1; i < argc; ++i) {
        std::string a = argv[i];
        if (a == "--tap-accept") tapAccept = true;
        else if (a == "--hold-right") holdRight = true;
        else if (a == "--headless") headless = true;
        else if (a == "--frames" && i + 1 < argc) frames = std::stoi(argv[++i]);
        else if (a == "--psarc" && i + 1 < argc) psarc = argv[++i];
        else if (a == "--patch" && i + 1 < argc) patches.emplace_back(argv[++i]);
        else if (a == "--assets" && i + 1 < argc) assetDirectories.emplace_back(argv[++i]);
        else if (a == "--no-auto-patch") discoverPatch = false;
        else if (a == "--level" && i + 1 < argc) level = argv[++i];
        else if (a == "--level-path" && i + 1 < argc) {
            /* stored after app init */
            psarc = psarc;
        }
    }
    std::string levelPath = "Platformer/levels";
    std::string mode = "play";
    for (int i = 1; i < argc; ++i) {
        std::string a = argv[i];
        if (a == "--level-path" && i + 1 < argc) levelPath = argv[++i];
        else if (a == "--mode" && i + 1 < argc) mode = argv[++i];
    }
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_GAMEPAD)) {
        std::cerr << "SDL_Init failed: " << SDL_GetError() << "\n";
        if (!headless) return 1;
    }

    App app;
    app.headless = headless;
    app.autoLevel = level;
    app.autoPath = levelPath;
    app.autoMode = level.empty() ? "" : mode;
    hostInit(app);
    std::string mountError;
    if (!app.vfs.mountAssets(findPsarc(psarc), patches, assetDirectories, discoverPatch, mountError)) {
        std::cerr << mountError << "\n";
        hostShutdown(app);
        SDL_Quit();
        return 1;
    }
    std::cout << "asset files " << app.vfs.list().size() << "\n";

    SDL_Window* window = nullptr;
    if (!headless) {
#ifdef __APPLE__
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 4);
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 1);
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_FLAGS, SDL_GL_CONTEXT_FORWARD_COMPATIBLE_FLAG);
#else
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 3);
#endif
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
        SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 24);
        window = SDL_CreateWindow("Sound Shapes", app.screenW, app.screenH, SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE);
        if (!window || !app.draw.init(window)) {
            std::cerr << "OpenGL window failed: " << SDL_GetError() << "\n";
            hostShutdown(app);
            SDL_Quit();
            return 1;
        }
    }
    if (!app.audio.open()) std::cerr << "audio device unavailable, continuing silent\n";

    if (!hostBoot(app)) {
        std::cerr << "boot failed\n";
        hostShutdown(app);
        if (window) SDL_DestroyWindow(window);
        SDL_Quit();
        return 1;
    }

    SDL_Gamepad* pad = nullptr;
    int padCount = 0;
    SDL_JoystickID* pads = SDL_GetGamepads(&padCount);
    if (pads && padCount > 0) pad = SDL_OpenGamepad(pads[0]);
    SDL_free(pads);

    if (headless && frames <= 0) frames = 2;
    auto last = std::chrono::steady_clock::now();
    int ran = 0;
    while (!app.quit && (frames <= 0 || ran < frames)) {
        SDL_Event ev;
        while (SDL_PollEvent(&ev)) {
            if (ev.type == SDL_EVENT_QUIT) app.quit = true;
            else if (ev.type == SDL_EVENT_KEY_DOWN) hostKey(app, ev.key.scancode, true);
            else if (ev.type == SDL_EVENT_KEY_UP) hostKey(app, ev.key.scancode, false);
            else if (ev.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN) hostPadButton(app, ev.gbutton.button, true);
            else if (ev.type == SDL_EVENT_GAMEPAD_BUTTON_UP) hostPadButton(app, ev.gbutton.button, false);
        }
        if (pad) {
            float x = SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_LEFTX) / 32767.f;
            float y = -SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_LEFTY) / 32767.f;
            float rx = SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_RIGHTX) / 32767.f;
            float ry = -SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_RIGHTY) / 32767.f;
            hostPadAxis(app, x, y, rx, ry);
        }
        auto now = std::chrono::steady_clock::now();
        double dt = std::chrono::duration<double, std::milli>(now - last).count();
        last = now;
        if (dt > 100) dt = 100;
        if (dt < 1) dt = 1000.0 / 60.0;
        if (holdRight) hostKey(app, SDL_SCANCODE_D, true);
        if (tapAccept && ran == 2) {
            hostKey(app, SDL_SCANCODE_RETURN, true);
            hostKey(app, SDL_SCANCODE_RETURN, false);
        }
        hostFrame(app, dt);
        ++ran;
    }
    std::cout << "frames " << ran << "\n";
    if (pad) SDL_CloseGamepad(pad);
    hostShutdown(app);
    if (window) SDL_DestroyWindow(window);
    SDL_Quit();
    return 0;
}
