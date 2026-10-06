#pragma once

#include "audio.hpp"
#include "draw.hpp"
#include "gm.hpp"
#include "vfs.hpp"

#include <memory>
#include <string>
#include <vector>

struct App {
    Vfs vfs;
    VM vm;
    Draw draw;
    AudioMixer audio;
    bool headless = false;
    bool quit = false;
    int screenW = 1280;
    int screenH = 720;
    std::string autoMode;
    std::string autoLevel;
    std::string autoPath = "Platformer/levels";
    int frame = 0;
    std::vector<std::string> console;
    bool consoleOpen = false;
    bool helpOpen = true;

    struct Detail;
    Detail* detail = nullptr;
};

void hostInit(App& app);
void hostShutdown(App& app);
bool hostBoot(App& app);
void hostFrame(App& app, double dtMs);
void hostKey(App& app, int scancode, bool down);
void hostPadButton(App& app, int button, bool down);
void hostPadAxis(App& app, float x, float y, float rx, float ry);
void hostNote(App& app, const std::string& line);
int hostSelfTest();
