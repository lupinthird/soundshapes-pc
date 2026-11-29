#include <chrono>
#include <deque>
#include <SDL3/SDL.h>

bool parityPollEvent(SDL_Event* event);
Sint16 parityGamepadAxis(SDL_Gamepad*, SDL_GamepadAxis);
bool parityGamepadButton(SDL_Gamepad*, SDL_GamepadButton);
SDL_Joystick* parityGamepadJoystick(SDL_Gamepad*);
Sint16 parityJoystickAxis(SDL_Joystick*, int);

#define SDL_PollEvent parityPollEvent
#define SDL_GetGamepadAxis parityGamepadAxis
#define SDL_GetGamepadButton parityGamepadButton
#define SDL_GetGamepadJoystick parityGamepadJoystick
#define SDL_GetJoystickAxis parityJoystickAxis
#define main soundshapes_host_entry
#include "../src/gm_run.cpp"
#undef main
#undef SDL_GetGamepadButton
#undef SDL_GetGamepadJoystick
#undef SDL_GetJoystickAxis
#undef SDL_GetGamepadAxis
#undef SDL_PollEvent

namespace {
std::string fixture;
int fixtureFrame = 0;
bool rollPlaced = false;
bool flamesCaptured = false;
int flamesArrived = 0;
int smokestackChecks = 0;
float smokestackDrift = -1;
int cannonCount = 0, cannonBulletsCreated = 0, cannonMaxLive = 0, cannonReclaims = 0, cannonFrames = 0, cannonExplosions = 0;
int launcherLaunches = 0, launcherReclaims = 0;
float launcherTravel = 0, launcherDrift = 0;
std::map<int, std::pair<int, float>> vic4CannonReclaims;
int slimeExcitedFrames = 0;
float slimeMinScaleX = 1e9f, slimeMinScaleY = 1e9f;
int cannonLiveAway = -1, cannonLiveAfterReturn = 0;
int bassPatrols = -1;
float peopleTopMin = 1e9f, peopleUnderMin = 1e9f;
int peopleShapes = 0, peopleShapesTextured = 0;
std::string peopleCapture(const char* suffix) {
    const char* base = std::getenv("SS_PARITY_CAPTURE");
    return base ? std::string(base) + "." + suffix + ".png" : std::string();
}
float rollBeforeSeam = 0, rollAfterSeam = 0;
int rollAfterFrames = 0;
int targetID = 0;
int controllerID = 0;
int controlFrame = 0;
bool entered = false;
bool sustained = true;
bool moved = false;
bool returned = false;
bool placed = false;
bool carPlayerDrawn = false;
bool carBoostDown = false;
bool carBoostRolling = false;
#ifdef SS_BOX2D_EXPERIMENT
Box2DWorldBridge::Id carBoxBodyId = 0;
b2Body* carBoxBody = nullptr;
uint64_t carBoxGeneration = 0;
int carBoxPersistentFrames = 0;
#endif
float startX = 0;
int bubbleTouchFrames = 0;
bool selected = false;
float selectionStartY = 0;
bool edited = false;
bool played = false;
bool saved = false;
bool stopRequested = false;
bool reloading = false;
bool reloaded = false;
int editedID = 0;
int editedUID = 0;
float editedX = 0;
float rightStick = 0;
float rightStickY = 0;
float leftStickX = 0, leftStickY = 0;
bool triangleDown = false;
bool noteOutlineAligned = false;
bool toolboxOpened = false;
int notePressFrame = 0;
int toolboxOpenFrame = 0;
int retailNotes = 0;
int editorStartScreen = 0;
int editorStartLine = 0;
bool editorLeftSeen = false;
int editorLeftHoldFrames = 0;
bool editorLeftPromptVisible = false;
bool editorStayedRight = true;
bool noteReady = false;
bool limitPopupSeen = false;
bool notePreviewsDormant = false;
bool testingMappedNeutral = false;
bool tutorialInteractive = true;
bool toolboxLayout = false;
bool toolboxPopup = false;
bool editorGrid = false;
bool editorPlayhead = false;
bool spiralArtworkChecked = false;
bool spiralWoodArtwork = false;
bool spiralBoxArtwork = false;
bool spiralWoodHasNativeFill = true;
bool spiralBoxHasNativeFill = true;
bool spiralWoodGroundFlag = false;
bool spiralBoxGroundFlag = false;
bool spiralRetailGroundFound = false;
bool spiralRetailGroundDrawn = false;
bool spiralWoodVisible = false;
bool spiralBoxVisible = false;
bool spiralWoodSubmitted = false;
bool spiralBoxSubmitted = false;
bool spiralCompositingChecked = false;
bool spiralWoodComposited = false;
bool spiralBoxComposited = false;
bool spiralFireComposited = false;
uint64_t spiralWoodDrawSeq = 0;
uint64_t spiralBoxDrawSeq = 0;
int spiralWoodDrawList = -1;
int spiralBoxDrawList = -1;
bool spiralArtworkCaptured = false;
bool spiralFountainContact = false;
bool spiralFountainOwner = false;
bool spiralFountainAnchor = false;
bool spiralFountainSurvived = false;
bool spiralFountainSeparated = false;
bool spiralFountainSeparatedLookup = false;
int spiralFountainContactFrame = 0;
int spiralFountainOwnerCalls = 0;
bool expanderDrawChecked = false;
bool expanderLayers = false;
bool expanderUntinted = false;
bool expanderIndexed = false;
bool craigBottleChecked = false;
bool craigBottleVisible = false;
gmTableObject* spiralBulbTarget = nullptr;
std::string spiralBulbTargetType;
bool spiralBulbPlaced = false;
bool spiralBulbTouched = false;
bool spiralBulbWireFiltered = false;
bool spiralBulbImpact = false;
bool spiralBulbSeparated = true;
bool spiralBulbIndependent = false;
bool spiralBulbProbeRight = false;
bool spiralBulbProbeLeft = false;
int spiralBulbReplayFrame = 0;
constexpr const char* bulbReplayFields[] = {
    "x", "y", "ang", "vx", "vy", "rotateVel", "_hostSleepTime", "_hostSleeping"
};
std::array<float, std::size(bulbReplayFields)> spiralBulbReplayState{};
std::vector<std::array<float, std::size(bulbReplayFields)>> spiralBulbReplayTrail;
float spiralBulbReplayError = 0;
int bulbContactStart = 0, bulbContactFrames = 0;
float bulbContactRestX = 0, bulbContactMinX = INFINITY, bulbContactMaxAngle = 0;
bool bulbContactRight = false;
bool bulbContactTurned = false, bulbContactReturned = false;
bool shoulderDown = false;
int gestureLine = -1;
int gestureHold = 0;
int selectionHold = 0;
bool moveHeld = false, stretchHeld = false;
bool moveControlled = false, stretchControlled = false;
bool rotateHeld = false, rotateControlled = false, rotateRendered = false;
bool dangerPlaced = false;
bool snarePlaced = false;
bool manipulationDone = false;
std::vector<float> gestureStart;
bool titleShopVisible = false;
bool titleIconTokens = false;
int paletteThumbnails = -1;
int titleTabPixels = -1;

bool guidedEditor() {
    return fixture == "editor-toolbox" || fixture == "editor-manipulation";
}

void captureParityFrame(const char* overridePath = nullptr) {
    const char* path = overridePath ? overridePath : std::getenv("SS_PARITY_CAPTURE");
    if (!path || !g_draw) return;
    std::vector<uint8_t> pixels;
    int width = 0, height = 0;
    if (!g_draw->capture(pixels, width, height)) return;
    const int stride = width * 4;
    for (int y = 0; y < height / 2; ++y)
        std::swap_ranges(pixels.begin() + y * stride, pixels.begin() + (y + 1) * stride,
                         pixels.begin() + (height - 1 - y) * stride);
    png_image image{};
    image.version = PNG_IMAGE_VERSION;
    image.width = width; image.height = height;
    image.format = PNG_FORMAT_RGBA;
    png_image_write_to_file(&image, path, 0, pixels.data(), 0, nullptr);
}

std::array<int, 3> parityPixel(const std::vector<uint8_t>& pixels, int width, int height, float x, float y) {
    if (width <= 0 || height <= 0 || pixels.size() != (size_t)width * height * 4) return {-1, -1, -1};
    const int px = std::clamp((int)(x * width), 0, width - 1);
    const int py = height - 1 - std::clamp((int)(y * height), 0, height - 1);
    const size_t index = ((size_t)py * width + px) * 4;
    return {pixels[index], pixels[index + 1], pixels[index + 2]};
}

gmTableObject* tableField(gmMachine& machine, gmTableObject* table, const char* key) {
    if (!table) return nullptr;
    table = behaviorForEntityShell(&machine, table);
    const gmVariable value = table->Get(&machine, key);
    return value.m_type == GM_TABLE ?
        behaviorForEntityShell(&machine, (gmTableObject*)GM_MOBJECT(&machine, value.m_value.m_ref)) : nullptr;
}

bool boolMethod(gmMachine& machine, gmTableObject* table, const char* method) {
    gmVariable result(GM_NULL, 0);
    return table && !failed(callMethod(machine, gmVariable(table), method, nullptr, 0, &result)) &&
        result.m_type == GM_INT && result.m_value.m_int != 0;
}

int GM_CDECL countFountainOwnerLookup(gmThread* thread) {
    ++spiralFountainOwnerCalls;
    return gm_bodyGetEntity(thread);
}

bool texturedEntityDraw(gmMachine& machine, gmTableObject* shell) {
    if (failed(callMethod(machine, gmVariable(shell), "draw", nullptr, 0, nullptr))) return false;
    auto* list = tableField(machine, shell, "drawList");
    if (!list) return false;
    const auto triangles = drawListTriangles(drawListIndex(list));
    return std::any_of(triangles.begin(), triangles.end(), [](const RecTri& triangle) {
        return triangle.tex > 0;
    });
}

bool nativeGroundFillFor(gmMachine& machine, gmTableObject* shell) {
    const gmVariable allValue = machine.GetGlobals()->Get(&machine, "__ss_all");
    const float cameraX = g_camX, cameraY = g_camY;
    auto* list = machine.AllocTableObject();
    list->Set(&machine, 0, gmVariable(behaviorForEntityShell(&machine, shell)));
    machine.GetGlobals()->Set(&machine, "__ss_groundTestSavedAll", allValue);
    machine.GetGlobals()->Set(&machine, "__ss_all", gmVariable(list));
    auto* body = tableField(machine, shell, "mainpb");
    if (body) {
        g_camX = fieldFloat(body, &machine, "x", 0);
        g_camY = fieldFloat(body, &machine, "y", 0);
    } else if (auto* data = tableField(machine, shell, "configureData")) {
        g_camX = fieldFloat(data, &machine, "posX", cameraX);
        g_camY = fieldFloat(data, &machine, "posY", cameraY);
    }
    const size_t start = dlist(0).tris.size();
    drawLevelGrounds(machine);
    const bool drew = dlist(0).tris.size() > start;
    dlist(0).tris.resize(start);
    machine.GetGlobals()->Set(&machine, "__ss_all", allValue);
    machine.GetGlobals()->Set(&machine, "__ss_groundTestSavedAll", gmVariable(GM_NULL, 0));
    g_camX = cameraX;
    g_camY = cameraY;
    return drew;
}

bool alignedNoteOutline(gmMachine& machine, gmTableObject* tutorial, gmTableObject* line) {
    auto* texture = tableField(machine, line, "outlineTexture");
    auto* target = tableField(machine, line, "targetPos");
    auto* list = tableField(machine, tutorial, "postDrawList");
    if (!texture || !target || !list ||
        failed(callMethod(machine, gmVariable(tutorial), "postDraw", nullptr, 0, nullptr))) return false;
    const int handle = (int)fieldFloat(texture, &machine, "handle", 0);
    std::vector<RecTri> outline;
    for (const auto& triangle : drawListTriangles(drawListIndex(list)))
        if (triangle.tex == handle) outline.push_back(triangle);
    if (!handle || outline.size() < 2) return false;
    float minX = INFINITY, maxX = -INFINITY, minY = INFINITY, maxY = -INFINITY;
    for (size_t i = outline.size() - 2; i < outline.size(); ++i) {
        for (const auto& vertex : outline[i].v) {
            minX = std::min(minX, vertex.x); maxX = std::max(maxX, vertex.x);
            minY = std::min(minY, vertex.y); maxY = std::max(maxY, vertex.y);
        }
    }
    const float targetX = fieldFloat(target, &machine, "x", 0);
    const float targetY = fieldFloat(target, &machine, "y", 0);
    std::fprintf(stderr, "editor outline centre: actual=%g,%g target=%g,%g\n",
                 (minX + maxX) / 2, (minY + maxY) / 2, targetX, targetY);
    return std::fabs((minX + maxX) / 2 - targetX) < 0.061f &&
        std::fabs((minY + maxY) / 2 - targetY) < 0.061f;
}

bool selectionPixels() {
    g_draw->clearCommands();
    g_draw->addClear(0, 0, 0, 1);
    const DrawSelection selection{true, 0, 0, 1, 0.25f, 0.5f};
    const uint8_t rgba[] = {255, 0, 0, 128};
    const int texture = g_draw->upload(rgba, 1, 1);
    for (int part = 0; part < 4; ++part) {
        const float left = -1 + part / 2.0f;
        const float right = left + 0.5f;
        std::vector<DrawVert> vertices;
        for (auto point : {std::pair{left, -1.0f}, {right, -1.0f}, {right, 1.0f},
                           {left, -1.0f}, {right, 1.0f}, {left, 1.0f}})
            vertices.push_back({point.first, point.second, part == 0 ? 1.0f : 0.0f,
                               part == 0 ? 0.0f : 1.0f, 0, part == 0 ? 0.5f : 1, 0.5f, 0.5f});
        DrawSelection mode = part < 3 ? selection : DrawSelection{};
        mode.palette4 = part == 2;
        g_draw->addTriangles(part == 1 || part == 2 ? texture : 0, vertices, -1, 1, -1, 1, 0, 0, mode);
    }
    std::vector<uint8_t> pixels;
    int width = 0, height = 0;
    const bool captured = g_draw->capture(pixels, width, height);
    g_draw->destroyTexture(texture);
    if (!captured) return false;
    for (int part = 0; part < 4; ++part) {
        const size_t offset = ((size_t)(height / 2) * width + width * (part * 2 + 1) / 8) * 4;
        const int expected[] = {part < 2 ? 48 : part == 2 ? 24 : 0,
                               part < 3 ? 0 : 255, part < 2 ? 16 : part == 2 ? 40 : 0};
        for (int channel = 0; channel < 3; ++channel)
            if (std::abs((int)pixels[offset + channel] - expected[channel]) > 3) {
                std::fprintf(stderr, "selection pixel part=%d channel=%d got=%d expected=%d\n",
                             part, channel, pixels[offset + channel], expected[channel]);
                return false;
            }
    }
    return true;
}

bool savedArtifacts(gmMachine& machine, const std::string& filename, size_t levelSize) {
    const std::string base = filename.substr(0, filename.size() - 7);
    const auto png = readSave(base + ".png");
    const auto jef = readSave(base + ".jef");
    const auto toc = readSave("myLevels/toc.json");
    if (!png || !jef || !toc || !jef->starts_with("FunctionObjectRecorderV4\n37\n")) return false;
    png_image image{};
    image.version = PNG_IMAGE_VERSION;
    bool decoded = false;
    if (png_image_begin_read_from_memory(&image, png->data(), png->size()) &&
        image.width > 0 && image.height > 0 && image.width <= 4096 && image.height <= 4096) {
        image.format = PNG_FORMAT_RGBA;
        std::vector<uint8_t> pixels(PNG_IMAGE_SIZE(image));
        decoded = png_image_finish_read(&image, nullptr, pixels.data(), 0, nullptr) != 0;
    }
    png_image_free(&image);
    if (!decoded) return false;
    size_t at = 0;
    const gmVariable value = parseJsonValue(&machine, *toc, at);
    if (value.m_type != GM_TABLE) return false;
    auto* root = (gmTableObject*)GM_MOBJECT(&machine, value.m_value.m_ref);
    auto* levels = tableField(machine, root, "levels");
    for (int i = 0; levels && i < levels->Count(); ++i) {
        const gmVariable entry = levels->Get(i);
        if (entry.m_type != GM_TABLE) continue;
        auto* data = (gmTableObject*)GM_MOBJECT(&machine, entry.m_value.m_ref);
        if (fieldFloat(data, &machine, "levelSize", 0) == levelSize &&
            fieldFloat(data, &machine, "screenshotSize", 0) == png->size() &&
            fieldFloat(data, &machine, "audioSize", 0) == jef->size() &&
            data->Get(&machine, "title").m_type == GM_STRING) return true;
    }
    return false;
}

gmTableObject* crateSpawner = nullptr;
gmTableObject* crateController = nullptr;
float crateButtonX = 0, crateButtonY = 0;
int crateSpawnFrame = 0;
bool crateLanded = false;
bool crateWoke = false;
bool crateAsleepAtSpawn = false;
bool liftMoved = false;
float crateMinX = 1.0e9f;
float liftStartX = 0, liftStartY = 0;

int stateID(gmMachine& machine, gmTableObject* entity) {
    auto* state = tableField(machine, entity, "state");
    gmVariable result(GM_NULL, 0);
    if (!state || failed(callMethod(machine, gmVariable(state), "getState", nullptr, 0, &result))) return -1;
    return result.m_type == GM_INT ? result.m_value.m_int : -1;
}

void stepCrate(gmMachine& machine, gmTableObject* player, gmTableObject* playerBody) {
    if (!crateSpawner) {
        auto* all = committedEntityTable(&machine);
        for (int i = 0; all && i < all->Count(); ++i) {
            auto* shell = (gmTableObject*)GM_MOBJECT(&machine, all->Get(i).m_value.m_ref);
            auto* entity = behaviorForEntityShell(&machine, shell);
            auto* data = tableField(machine, entity, "configureData");
            const int uid = data ? (int)fieldFloat(data, &machine, "uid", 0) : 0;
            if (uid == 707) crateSpawner = entity;
            if (uid == 709) crateController = entity;
            if (uid == 706) {
                crateButtonX = fieldFloat(data, &machine, "posX", 0);
                crateButtonY = fieldFloat(data, &machine, "posY", 0) + 1.2f;
            }
        }
        if (!crateSpawner || !crateController || crateButtonX == 0) return;
    }
    auto* boulder = tableField(machine, crateSpawner, "boulder");
    auto* body = tableField(machine, boulder, "mainpb");
    if (!body || fieldFloat(crateSpawner, &machine, "boulderExists", 0) == 0) {
        if (!boolMethod(machine, player, "isOkToControl")) return;
        const gmVariable pos[] = {gmVariable(crateButtonX), gmVariable(crateButtonY)};
        callMethod(machine, gmVariable(playerBody), "setPos", pos, 2, nullptr);
        return;
    }
    const int sleep = (int)fieldFloat(crateController, &machine, "SLEEP_STATEID", -2);
    auto* lift = tableField(machine, tableField(machine, crateController, "parentEntity"), "mainpb");
    if (!crateSpawnFrame) {
        crateSpawnFrame = fixtureFrame;
        entered = true;
        crateAsleepAtSpawn = stateID(machine, crateController) == sleep;
        liftStartX = fieldFloat(lift, &machine, "x", 0);
        liftStartY = fieldFloat(lift, &machine, "y", 0);
    }
    const float x = fieldFloat(body, &machine, "x", 0), y = fieldFloat(body, &machine, "y", 0);
    crateMinX = std::min(crateMinX, x);
    liftMoved = liftMoved || (lift && std::hypot(fieldFloat(lift, &machine, "x", 0) - liftStartX,
                                                 fieldFloat(lift, &machine, "y", 0) - liftStartY) > 1.0f);
    crateWoke = crateWoke || stateID(machine, crateController) != sleep;
    crateLanded = crateLanded || (crateWoke && x < 49.5f);
    if (std::getenv("SS_CRATE_TRACE") && (fixtureFrame - crateSpawnFrame) % 2 == 0)
        std::fprintf(stderr, "crate f=%d x=%.3f y=%.3f ang=%.3f vx=%.4f vy=%.4f rv=%.4f mass=%g woke=%d\n",
                     fixtureFrame - crateSpawnFrame, x, y, fieldFloat(body, &machine, "ang", 0),
                     fieldFloat(body, &machine, "vx", 0), fieldFloat(body, &machine, "vy", 0),
                     fieldFloat(body, &machine, "rotateVel", 0), fieldFloat(body, &machine, "mass", 0), crateWoke);
}

gmTableObject* doorSpawner = nullptr;
gmTableObject* doorSensor = nullptr;
gmTableObject* sensoredDoor = nullptr;
float doorButtonX = 0, doorButtonY = 0;
int doorDropFrame = 0, doorLandFrame = 0;
bool doorBoulderControlled = false, doorOpened = false;

// craig2's crate puzzle: a spawned crate (script "boulder") from 9819 dropped into DoorSensor
// 9812's scan box must be claimed through onEntityCollide and open SensoredDoor 9811.
void stepDoorSensor(gmMachine& machine, gmTableObject* player, gmTableObject* playerBody) {
    if (!doorSpawner) {
        auto* all = committedEntityTable(&machine);
        for (int i = 0; all && i < all->Count(); ++i) {
            auto* shell = (gmTableObject*)GM_MOBJECT(&machine, all->Get(i).m_value.m_ref);
            auto* entity = behaviorForEntityShell(&machine, shell);
            auto* data = tableField(machine, entity, "configureData");
            const int uid = data ? (int)fieldFloat(data, &machine, "uid", 0) : 0;
            if (uid == 9819) doorSpawner = entity;
            if (uid == 9812) doorSensor = entity;
            if (uid == 9811) sensoredDoor = entity;
            if (uid == 9818) {
                doorButtonX = fieldFloat(data, &machine, "posX", 0);
                doorButtonY = fieldFloat(data, &machine, "posY", 0) + 1.2f;
            }
        }
        if (!doorSpawner || !doorSensor || !sensoredDoor || doorButtonX == 0) {
            doorSpawner = nullptr;
            return;
        }
    }
    auto* boulder = tableField(machine, doorSpawner, "boulder");
    auto* body = tableField(machine, boulder, "mainpb");
    if (!body || fieldFloat(doorSpawner, &machine, "boulderExists", 0) == 0) {
        if (doorDropFrame || !boolMethod(machine, player, "isOkToControl")) return;
        const gmVariable pos[] = {gmVariable(doorButtonX), gmVariable(doorButtonY)};
        callMethod(machine, gmVariable(playerBody), "setPos", pos, 2, nullptr);
        return;
    }
    auto* sensorBody = tableField(machine, doorSensor, "mainpb");
    if (!doorLandFrame) {
        if (fieldFloat(body, &machine, "mass", 0) <= 0 || fieldFloat(body, &machine, "vy", 0) != 0) return;
        doorLandFrame = fixtureFrame;
    }
    if (!doorDropFrame) {
        if (fixtureFrame - doorLandFrame < 30) return;
        doorDropFrame = fixtureFrame;
        entered = true;
        const gmVariable pos[] = {gmVariable(fieldFloat(sensorBody, &machine, "x", 0)),
                                  gmVariable(fieldFloat(sensorBody, &machine, "y", 0) + 2.0f)};
        callMethod(machine, gmVariable(body), "setPos", pos, 2, nullptr);
        const gmVariable zero[] = {gmVariable(0.0f), gmVariable(0.0f)};
        callMethod(machine, gmVariable(body), "setVel", zero, 2, nullptr);
        const gmVariable away[] = {gmVariable(fieldFloat(sensorBody, &machine, "x", 0) - 6.0f),
                                   gmVariable(fieldFloat(sensorBody, &machine, "y", 0) + 1.0f)};
        callMethod(machine, gmVariable(playerBody), "setPos", away, 2, nullptr);
    }
    doorBoulderControlled = doorBoulderControlled || tableField(machine, doorSensor, "controlledBoulder");
    doorOpened = doorOpened || stateID(machine, sensoredDoor) == (int)fieldFloat(sensoredDoor, &machine, "OPEN_STATEID", -2);
}

gmTableObject* liftController = nullptr;
gmTableObject* liftPlatform = nullptr;
int liftWakeFrame = 0;
int liftLastState = -99;
int liftWakes = 0;
bool liftReturned = false;
bool liftGuardFell = false;
float liftHomeX = 0, liftHomeY = 0, liftFarthest = 0;

// Wakes the craig2 horizontal lift controller (UID 1867): the platform must reach the
// door guard (knocking it down), then return to STOP at home with the controller asleep again.
void stepLift(gmMachine& machine, gmTableObject* player, gmTableObject* playerBody) {
    const int controllerUID = std::getenv("SS_LIFT_UID") ? std::atoi(std::getenv("SS_LIFT_UID")) : 1867;
    if (!liftController) {
        auto* all = committedEntityTable(&machine);
        for (int i = 0; all && i < all->Count(); ++i) {
            auto* shell = (gmTableObject*)GM_MOBJECT(&machine, all->Get(i).m_value.m_ref);
            auto* entity = behaviorForEntityShell(&machine, shell);
            auto* data = tableField(machine, entity, "configureData");
            if (data && (int)fieldFloat(data, &machine, "uid", 0) == controllerUID) liftController = entity;
        }
        if (!liftController) return;
        liftPlatform = tableField(machine, liftController, "parentEntity");
        auto* data = tableField(machine, liftPlatform, "configureData");
        liftHomeX = fieldFloat(data, &machine, "posX", 0);
        liftHomeY = fieldFloat(data, &machine, "posY", 0);
    }
    auto* body = tableField(machine, liftPlatform, "mainpb");
    const int sleep = (int)fieldFloat(liftController, &machine, "SLEEP_STATEID", -2);
    const int stop = (int)fieldFloat(liftPlatform, &machine, "STOP_STATEID", -2);
    const int controllerState = stateID(machine, liftController);
    const int state = stateID(machine, liftPlatform);
    const float x = fieldFloat(body, &machine, "x", 0), y = fieldFloat(body, &machine, "y", 0);
    if (std::getenv("SS_LIFT_TRACE") && liftWakeFrame && (state != liftLastState || (fixtureFrame - liftWakeFrame) % 20 == 0))
        std::fprintf(stderr, "lift f=%d state=%d ctrl=%d x=%.3f y=%.3f vx=%.4f goingToEnd=%d\n",
                     fixtureFrame - liftWakeFrame, state, controllerState, x, y, fieldFloat(body, &machine, "vx", 0),
                     (int)fieldFloat(liftPlatform, &machine, "goingToEnd", -1));
    if (liftWakeFrame) {
        static gmTableObject* guard = nullptr;
        static int guardLast = -99;
        if (!guard) {
            auto* all = committedEntityTable(&machine);
            for (int i = 0; all && i < all->Count(); ++i) {
                auto* e = behaviorForEntityShell(&machine, (gmTableObject*)GM_MOBJECT(&machine, all->Get(i).m_value.m_ref));
                auto* d = tableField(machine, e, "configureData");
                if (d && (int)fieldFloat(d, &machine, "uid", 0) == 1863) guard = e;
            }
        }
        const int gs = guard ? stateID(machine, guard) : -3;
        if (guard && gs == (int)fieldFloat(guard, &machine, "FALL_STATEID", -2)) liftGuardFell = true;
        if (gs != guardLast && std::getenv("SS_LIFT_TRACE")) {
            auto* gb = tableField(machine, guard, "mainpb");
            std::fprintf(stderr, "guard f=%d state=%d doorClosed=%d gx=%.3f gy=%.3f\n", fixtureFrame - liftWakeFrame, gs,
                         (int)fieldFloat(guard, &machine, "doorClosed", -1), fieldFloat(gb, &machine, "x", 0), fieldFloat(gb, &machine, "y", 0));
            guardLast = gs;
        }
    }
    liftLastState = state;
    if (body) liftFarthest = std::max(liftFarthest, std::hypot(x - liftHomeX, y - liftHomeY));
    const bool home = body && state == stop && controllerState == sleep && std::hypot(x - liftHomeX, y - liftHomeY) < 0.05f;
    if (liftWakes == 1 && home && liftFarthest > 10.0f) liftReturned = true;
    const bool waiting = liftWakes == 0;
    if (!waiting) return;
    if (controllerState != sleep) {
        ++liftWakes;
        liftWakeFrame = fixtureFrame;
        entered = true;
        return;
    }
    auto* data = tableField(machine, liftController, "configureData");
    const float cx = fieldFloat(data, &machine, "posX", 0) + 0.8f, cy = fieldFloat(data, &machine, "posY", 0);
    if (liftWakes == 0) {
        if (boolMethod(machine, player, "isOkToControl")) {
            const gmVariable pos[] = {gmVariable(cx), gmVariable(cy + 2.5f)};
            callMethod(machine, gmVariable(playerBody), "setPos", pos, 2, nullptr);
        }
        return;
    }
}

// colinFactory screen (23,-5) holds ten FactoryGears; frame time must stay bounded there.
bool gearsPlaced = false;
int gearsPlacedFrame = 0;
std::vector<double> gearFrameMS;
int gearsChecked = 0, gearsPaletted = 0;
std::chrono::steady_clock::time_point gearLastTick;

void stepGears(gmMachine& machine, gmTableObject* player, gmTableObject* playerBody) {
    // Visit the route's checkpoints (screens 15..23,-4, three to five BuzzSawSmalls each
    // from screen 20) before the gear screen, so state accumulated en route is included.
    static const float route[][2] = {{638.79f, -79.157f}, {708.37f, -80.406f}, {784.77f, -79.604f},
        {823.47f, -76.748f}, {862.54f, -76.746f}, {900.06f, -69.812f}, {917.0f, -92.0f}};
    constexpr int routeLength = sizeof(route) / sizeof(route[0]);
    constexpr int framesPerStop = 240;
    const auto now = std::chrono::steady_clock::now();
    if (gearsPlaced) {
        const double ms = std::chrono::duration<double, std::milli>(now - gearLastTick).count();
        gearFrameMS.push_back(ms);
        if (std::getenv("SS_GEARS_TRACE") && gearFrameMS.size() % 60 == 59) {
            double sum = 0;
            for (size_t i = gearFrameMS.size() - 60; i < gearFrameMS.size(); ++i) sum += gearFrameMS[i];
            gmVariable pos(GM_NULL, 0);
            callMethod(machine, gmVariable(playerBody), "getPos", nullptr, 0, &pos);
            float px = 0, py = 0;
            vecXY(&machine, pos, px, py);
            auto* main = (gmTableObject*)GM_MOBJECT(&machine, levelMain(&machine).m_value.m_ref);
            std::fprintf(stderr, "gears stop=%d avg=%.2fms px=%.2f py=%.2f ok=%d state=%d scr=%d,%d vy=%.3f\n", (fixtureFrame - gearsPlacedFrame) / framesPerStop,
                         sum / 60, px, py, (int)boolMethod(machine, player, "isOkToControl"), stateID(machine, player),
                         screenField(main, &machine, "currentScreenX"), screenField(main, &machine, "currentScreenY"), fieldFloat(playerBody, &machine, "vy", 0));
        }
    }
    gearLastTick = now;
    if (!gearsPlaced) {
        if (!boolMethod(machine, player, "isOkToControl")) return;
        gearsPlaced = entered = true;
        gearsPlacedFrame = fixtureFrame;
    }
    const int elapsed = fixtureFrame - gearsPlacedFrame;
    if (elapsed == routeLength * framesPerStop - 60) {
        // A resting FactoryGear draws through Texture.getSubTexture()'s palette; without it the
        // shared PNG's raw red/green/blue key colours are drawn.
        auto* all = entityAllTable(&machine);
        for (int i = 0; all && i < all->Count(); ++i) {
            const gmVariable entry = all->Get(i);
            if (entry.m_type != GM_TABLE) continue;
            auto* gear = behaviorForEntityShell(&machine, (gmTableObject*)GM_MOBJECT(&machine, entry.m_value.m_ref));
            if (!entityBehaviorMatchesType(gear, &machine, "Platformer_EntityPacks_FactoryGear") || !procShouldStep(machine, gear)) continue;
            auto* texture = tableField(machine, gear, "Texture");
            if (!texture) continue;
            gear->Set(&machine, "colourized", gmVariable(0));
            callMethod(machine, gmVariable(gear), "draw", nullptr, 0, nullptr);
            auto* list = tableField(machine, gear, "drawList");
            const int raw = (int)fieldFloat(texture, &machine, "handle", 0);
            bool paletted = list && !drawListTriangles(drawListIndex(list)).empty();
            for (const auto& tri : list ? drawListTriangles(drawListIndex(list)) : std::vector<RecTri>{})
                paletted = paletted && tri.tex > 0 && tri.tex != raw;
            ++gearsChecked;
            gearsPaletted += paletted;
        }
    }
    if (std::getenv("SS_GEARS_HOLD")) hostKey(SDL_SCANCODE_RIGHT, elapsed >= (routeLength - 1) * framesPerStop);
    if (elapsed % framesPerStop || elapsed / framesPerStop >= routeLength) return;
    const auto* stop = route[elapsed / framesPerStop];
    float x = stop[0], y = stop[1];
    if (elapsed / framesPerStop == routeLength - 1 && std::getenv("SS_GEARS_X")) {
        x = std::atof(std::getenv("SS_GEARS_X"));
        y = std::atof(std::getenv("SS_GEARS_Y"));
    }
    const gmVariable pos[] = {gmVariable(x), gmVariable(y)};
    callMethod(machine, gmVariable(playerBody), "setPos", pos, 2, nullptr);
}

int waterPlaced = 0, waterQuicksandFrames = 0;
float waterSurfaceY = 0, waterLowestY = 1e9f;

// colinUnderwater's first pool spans x 12..24 below y ~17.9; a player dropped above it must sink into the water.
void stepWaterProbe(gmMachine& machine, gmTableObject* player, gmTableObject* playerBody) {
    if (!waterPlaced) {
        if (!boolMethod(machine, player, "isOkToControl")) return;
        waterPlaced = fixtureFrame;
        const gmVariable pos[] = {gmVariable(18.5f), gmVariable(19.0f)};
        callMethod(machine, gmVariable(playerBody), "setPos", pos, 2, nullptr);
        return;
    }
    for (const auto& pair : g_touches)
        if (entityInstanceTypeName(pair.second, &machine).find("ColinQuicksand") != std::string::npos) {
            if (!waterQuicksandFrames) waterSurfaceY = fieldFloat(playerBody, &machine, "y", 0);
            ++waterQuicksandFrames;
            break;
        }
    if (waterQuicksandFrames) waterLowestY = std::min(waterLowestY, fieldFloat(playerBody, &machine, "y", 0));
}

struct InvaderTrack {
    gmTableObject* entity = nullptr;
    float startX = 0, startY = 0, offsetX = 0, offsetY = 0;
    bool sampled = false;
};
std::vector<InvaderTrack> invaders;
int invaderStartFrame = 0;
float invaderTravel = 0, invaderDrift = 0;

// beckCities authors transposeValue -2. The native scale transpose is C++ state (ELF 0x1a4d9c/0x1a4e10),
// so ScaleOfTheWorld.resetChain zeroing its script field after 3 s must not change getTranspose().
int transposeFrames = 0, transposeWrong = 0, transposeScriptReset = 0;
void stepTranspose(gmMachine& machine, gmTableObject* main) {
    auto* scale = tableField(machine, main, "worldScaleProcess");
    if (!scale) return;
    gmVariable value;
    value.Nullify();
    if (failed(callMethod(machine, gmVariable(scale), "getTranspose", nullptr, 0, &value))) return;
    ++transposeFrames;
    if (value.m_type != GM_INT || value.m_value.m_int != -2) ++transposeWrong;
    const gmVariable field = scale->Get(&machine, "transposeValue");
    if (field.m_type == GM_INT && field.m_value.m_int == 0 && fieldFloat(scale, &machine, "pointChainCounter", 0) > 3000)
        transposeScriptReset = 1;
}

// pixeljam4's first-screen PJShootLineInvaders record their cached draw list once through
// multMatrix(posMatrix); the drawn sprite must follow the body as the line path moves it.
void stepInvaders(gmMachine& machine, gmTableObject* player) {
    if (!invaderStartFrame) {
        if (!boolMethod(machine, player, "isOkToControl")) return;
        auto* all = committedEntityTable(&machine);
        for (int i = 0; all && i < all->Count(); ++i) {
            auto* shell = (gmTableObject*)GM_MOBJECT(&machine, all->Get(i).m_value.m_ref);
            auto* entity = behaviorForEntityShell(&machine, shell);
            if (entityInstanceTypeName(entity, &machine).find("PJShootLineInvader") != std::string::npos)
                invaders.push_back({entity});
        }
        invaderStartFrame = fixtureFrame;
        return;
    }
    for (auto& invader : invaders) {
        auto* body = tableField(machine, invader.entity, "mainpb");
        auto* list = tableField(machine, invader.entity, "drawList");
        if (!body || !list) continue;
        const auto triangles = drawListTriangles(drawListIndex(list));
        if (triangles.empty()) continue;
        float cx = 0, cy = 0;
        for (const auto& tri : triangles)
            for (const auto& vertex : tri.v) {
                cx += vertex.x;
                cy += vertex.y;
            }
        cx /= triangles.size() * 3;
        cy /= triangles.size() * 3;
        const float bx = fieldFloat(body, &machine, "x", 0), by = fieldFloat(body, &machine, "y", 0);
        if (!invader.sampled) {
            invader = {invader.entity, bx, by, cx - bx, cy - by, true};
            continue;
        }
        entered = true;
        invaderTravel = std::max(invaderTravel, std::hypot(bx - invader.startX, by - invader.startY));
        invaderDrift = std::max(invaderDrift, std::hypot(cx - bx - invader.offsetX, cy - by - invader.offsetY));
    }
}

std::vector<std::pair<int, gmTableObject*>> carCheckpoints;
std::set<int> carFlagged;
int carStartFrame = 0;
std::vector<double> carFrameMS;
std::chrono::steady_clock::time_point carLastTick;

// carDLC (patch_data001) starts the player in a checkpoint-spawned car. Driving right
// must flag the CarCheckpoints the car passes through via the vehicle's onEntityCollide.
void stepCarDLC(gmMachine& machine, gmTableObject* player, gmTableObject* playerBody) {
    const auto now = std::chrono::steady_clock::now();
    if (carStartFrame) carFrameMS.push_back(std::chrono::duration<double, std::milli>(now - carLastTick).count());
    carLastTick = now;
    if (carCheckpoints.empty()) {
        auto* all = committedEntityTable(&machine);
        for (int i = 0; all && i < all->Count(); ++i) {
            auto* shell = (gmTableObject*)GM_MOBJECT(&machine, all->Get(i).m_value.m_ref);
            auto* entity = behaviorForEntityShell(&machine, shell);
            auto* data = tableField(machine, entity, "configureData");
            if (data && entityBehaviorMatchesType(entity, &machine, "Platformer_EntityPacks_GameStuff_CarCheckpoint"))
                carCheckpoints.push_back({(int)fieldFloat(data, &machine, "uid", 0), entity});
        }
        return;
    }
    if (!carStartFrame) {
        if (!boolMethod(machine, player, "isOkToControl")) return;
        carStartFrame = fixtureFrame;
    }
    const int elapsed = fixtureFrame - carStartFrame;
    // The ceiling spawn above the first checkpoint: roll (non-sticky) to drop into it, then drive.
    hostKey(SDL_SCANCODE_E, elapsed < 90);
    hostKey(SDL_SCANCODE_RIGHT, elapsed >= 90);
    // CarVehicle.boostKeyboardButton (KEYBOARD_H) is the keyboard Square: accelerate.
    hostKey(SDL_SCANCODE_H, elapsed >= 90);
    entered = entered || boolMethod(machine, player, "isEntityControlled");
    for (const auto& [uid, checkpoint] : carCheckpoints)
        if (fieldFloat(checkpoint, &machine, "flagged", 0) != 0 && carFlagged.insert(uid).second)
            std::fprintf(stderr, "carDLC flagged %d at frame %d\n", uid, elapsed);
    if (std::getenv("SS_PARITY_CAPTURE") && elapsed == std::atoi(std::getenv("SS_CAR_CAPTURE_FRAME") ? std::getenv("SS_CAR_CAPTURE_FRAME") : "100"))
        captureParityFrame();
    if (std::getenv("SS_CAR_TRACE2") && elapsed == 530) {
        machine.ExecuteString(R"(local p=GameSystem.getProcess("Platformer_Main").player;
            local a=p.mainpb.getPos(); p.PhysicsData.setPos(p.spawnPos); local b=p.mainpb.getPos(); local c=p.PhysicsData.getPos();
            GameSystem.trace("SETPOS before ",a.x," after mainpb ",b.x," pd ",c.x, " sameBody=", p.mainpb.getObjectID()==p.getMainBody().getObjectID(), " nb=", p.PhysicsData.getNumBodies());)", nullptr, true, "t.gm");
        dumpLog(machine);
    }
    if (std::getenv("SS_CAR_TRACE2") && elapsed > 520 && elapsed < 560) {
        machine.ExecuteString(R"(local m=GameSystem.getProcess("Platformer_Main"); local p=m.player; local pp=p.mainpb.getPos();
            local cs="none"; if(?p.getControllingEntity()){cs=p.getControllingEntity().getTypeName();}
            GameSystem.trace("F tod=",m.timeOfDeath," ms=",GameSystem.getMSSincePlayStart()," step=",MainSequencer.getCurrentStep()," dead=",p.dead," st=",p.state.getState()," pos=",pp.x,",",pp.y," deaths=",p.numDeaths," spawn=",p.spawnPos.x,",",p.spawnPos.y," ctl=",cs," scr=",m.getCurrentScreenX(),",",m.getCurrentScreenY());)", nullptr, true, "t.gm");
        dumpLog(machine);
    }
    if (std::getenv("SS_CAR_TRACE") && elapsed % 60 == 0) {
        const gmVariable active = levelMain(&machine);
        auto* main = (gmTableObject*)GM_MOBJECT(&machine, active.m_value.m_ref);
        std::fprintf(stderr, "  main spawnNext=%d msTill=%s timeOfDeath=%.0f\n",
                     (int)fieldFloat(main, &machine, "shouldSpawnOnNextSyncPoint", -1),
                     main->Get(&machine, "msTillRespawnPlayer").m_type == GM_NULL ? "null" : "set",
                     fieldFloat(main, &machine, "timeOfDeath", -1));
        if (elapsed == 60) machine.ExecuteString(R"(
            local m=GameSystem.getProcess("Platformer_Main");
            m.__ssOrigNE=m.notifyEvent;
            m.__ssOrigRP=m.respawnPlayer;
            m.respawnPlayer=function(q){
                local pl=this.player; local a=pl.mainpb.getPos();
                GameSystem.trace("RP begin pos=",a.x," dead=",pl.dead);
                local r=this.__ssOrigRP(q);
                local b=pl.mainpb.getPos();
                GameSystem.trace("RP end pos=",b.x,",",b.y," dead=",pl.dead," st=",pl.state.getState()," r=",r);
                return r;
            };
            local pl=m.player;
            pl.__ssOrigRB=pl.rebirth;
            pl.rebirth=function(x,y){ local r=this.__ssOrigRB(x,y); local b=this.mainpb.getPos(); GameSystem.trace("RB end pos=",b.x," spawn=",this.spawnPos.x," r=",r); return r; };
            m.notifyEvent=function(n,a,b,c,d,e,f,g){
                if(n=="KillPlayer"){ local bn="null"; if(?b){bn=b.getTypeName();} local pp=a.getMainBody().getPos(); for(it=EntityManager.getAllEntities("Platformer_EntityPacks_CarVehicle");it.isValid();it.goToNext()){local v=it.get(); if(?v.mainpb){local vp=v.mainpb.getPos(); GameSystem.trace("  car ",v.getObjectID()," ang=",MATHUTIL_GetAngleRad(v.mainpb.getDir())," vel=",v.mainpb.getVel().x,",",v.mainpb.getVel().y," en=",v.isEnabled()," pos=",vp.x,",",vp.y," cd=",v.configureData.posX,",",v.configureData.posY);}} GameSystem.trace("KP from ",bn," st=",a.state.getState()," pos=",pp.x,",",pp.y," dead=",a.dead," ms=",GameSystem.getMSSincePlayStart()); }
                return this.__ssOrigNE(n,a,b,c,d,e,f,g);
            };
        )", nullptr, true, "cartrace.gm");
        machine.ExecuteString(R"(
            local m=GameSystem.getProcess("Platformer_Main");
            GameSystem.trace("  M tod=",m.timeOfDeath," ms=",GameSystem.getMSSincePlayStart()," spawn=",m.shouldSpawnOnNextSyncPoint," procs=",GameSystem.getProcessCount());
            for(i=0;i<GameSystem.getProcessCount();i+=1){ local p=GameSystem.getProcessByIndex(i); GameSystem.trace("   proc ",i," ",p.getName()," same=",p==m); }
        )", nullptr, true, "cartrace.gm");
        dumpLog(machine);
        machine.ExecuteString("GameSystem.trace(\"  seq step=\",MainSequencer.getCurrentStep(),\" upd=\",GameSystem.isShouldUpdateEntities(),\" ms=\",GameSystem.getMSSincePlayStart(),\" playing=\",MainSequencer.isPlaying());", nullptr, true, "cartrace.gm");
        dumpLog(machine);
        gmTableObject* body = playerBody;
        if (auto* car = playerVehicleController(&machine, player)) body = tableField(machine, car, "mainpb");
        std::fprintf(stderr, "carDLC f=%d state=%d x=%.2f y=%.2f controlled=%d dead=%d\n", elapsed, stateID(machine, player), fieldFloat(body, &machine, "x", 0),
                     fieldFloat(body, &machine, "y", 0), (int)boolMethod(machine, player, "isEntityControlled"),
                     (int)boolMethod(machine, player, "isDead"));
    }
}

std::deque<SDL_Event> injectedEvents;
int browserStart = 0, browserOriginX = 0, browserOriginY = 0, browserX = 0;
int browserDX = 1;
float browserPlayerX = 0, browserPlayerY = 0;
double browserSimMs = 0;
bool browserEntered = false, browserMoved = false, browserFrozen = false, browserShot = false, browserRestored = false;
int browserGroundCount = 0, browserGroundVisible = 0;
bool browserGroundBodiesPreserved = true;
std::unordered_map<int, int> browserGroundBodyIDs;

void injectKey(SDL_Scancode scancode) {
    SDL_Event event{};
    event.type = SDL_EVENT_KEY_DOWN;
    event.key.scancode = scancode;
    injectedEvents.push_back(event);
    event.type = SDL_EVENT_KEY_UP;
    injectedEvents.push_back(event);
}

void stepScreenBrowser(gmMachine& machine, gmTableObject* main, gmTableObject* playerBody) {
    if (!browserStart) {
        browserStart = fixtureFrame;
        const char* screenshotDir = std::getenv("SS_BROWSER_SHOT_DIR");
        if (screenshotDir && *screenshotDir) {
            g_screenshotDirectory = screenshotDir;
            if (std::filesystem::exists(g_screenshotDirectory)) {
                std::fprintf(stderr, "browser screenshot directory already exists: %s\n", screenshotDir);
                return;
            }
        } else {
            g_screenshotDirectory = std::filesystem::temp_directory_path() / "soundshapes-browser-shots";
            std::filesystem::remove_all(g_screenshotDirectory);
        }
    }
    const int elapsed = fixtureFrame - browserStart;
    if (elapsed == 5) {
        if (const char* path = std::getenv("SS_BROWSER_ORIGIN_CAPTURE")) captureParityFrame(path);
    } else if (elapsed == 10) {
        browserOriginX = screenField(main, &machine, "currentScreenX");
        browserOriginY = screenField(main, &machine, "currentScreenY");
        injectKey(SDL_SCANCODE_TAB);
    } else if (elapsed == 12) {
        browserEntered = g_screenBrowser.active;
        browserPlayerX = fieldFloat(playerBody, &machine, "x", 0);
        browserPlayerY = fieldFloat(playerBody, &machine, "y", 0);
        browserSimMs = g_simMs;
        browserDX = levelScreenExists(machine, main, browserOriginX + 1, browserOriginY) ? 1 : -1;
        if (fixture == "spiral-browser") {
            auto* all = committedEntityTable(&machine);
            for (int i = 0; all && i < all->Count(); ++i) {
                const gmVariable value = all->Get(i);
                if (value.m_type != GM_TABLE) continue;
                auto* entity = behaviorForEntityShell(&machine,
                    (gmTableObject*)GM_MOBJECT(&machine, value.m_value.m_ref));
                const auto type = entityInstanceTypeName(entity, &machine);
                if ((type != "Platformer_EntityPacks_SpiralWoodGround" &&
                     type != "Platformer_EntityPacks_SpiralBoxGrounds") ||
                    !entityOccupiesScreen(&machine, entity, browserOriginX + browserDX, browserOriginY)) continue;
                auto* data = tableField(machine, entity, "configureData");
                auto* body = tableField(machine, entity, "mainpb");
                browserGroundBodyIDs[(int)fieldFloat(data, &machine, "uid", -1)] =
                    (int)fieldFloat(body, &machine, "objectID", -1);
            }
        }
        injectKey(browserDX > 0 ? SDL_SCANCODE_RIGHT : SDL_SCANCODE_LEFT);
    } else if (elapsed == 20) {
        browserX = g_screenBrowser.x;
        browserMoved = browserX == browserOriginX + browserDX &&
            screenField(main, &machine, "currentScreenX") == browserX &&
            std::fabs(g_camX - (browserX + 0.5f) * 39.0365f) < 0.01f;
        if (fixture == "spiral-browser") {
            auto* all = committedEntityTable(&machine);
            for (int i = 0; all && i < all->Count(); ++i) {
                const gmVariable value = all->Get(i);
                if (value.m_type != GM_TABLE) continue;
                auto* entity = behaviorForEntityShell(&machine,
                    (gmTableObject*)GM_MOBJECT(&machine, value.m_value.m_ref));
                const auto type = entityInstanceTypeName(entity, &machine);
                if (type != "Platformer_EntityPacks_SpiralWoodGround" &&
                    type != "Platformer_EntityPacks_SpiralBoxGrounds") continue;
                if (!entityOccupiesScreen(&machine, entity, browserX, browserOriginY)) continue;
                auto* data = tableField(machine, entity, "configureData");
                auto* body = tableField(machine, entity, "mainpb");
                auto* list = tableField(machine, entity, "drawList");
                const int index = list ? drawListIndex(list) : -1;
                const auto triangles = index < 0 ? std::vector<RecTri>{} : drawListTriangles(index);
                ++browserGroundCount;
                if (body && fieldFloat(entity, &machine, "_hostEnabled", 1) != 0 &&
                    std::any_of(triangles.begin(), triangles.end(), [](const RecTri& tri) { return tri.tex > 0; }))
                    ++browserGroundVisible;
                const int uid = (int)fieldFloat(data, &machine, "uid", -1);
                browserGroundBodiesPreserved = browserGroundBodiesPreserved &&
                    browserGroundBodyIDs.contains(uid) &&
                    browserGroundBodyIDs.at(uid) == (int)fieldFloat(body, &machine, "objectID", -1);
                if (std::getenv("SS_SPIRAL_DRAW_TRACE"))
                    std::fprintf(stderr, "spiral draw uid=%d type=%s enabled=%g body=%d list=%d tris=%zu\n",
                        uid, type.c_str(), fieldFloat(entity, &machine, "_hostEnabled", 1),
                        body != nullptr, index, triangles.size());
            }
            captureParityFrame();
        }
        injectKey(SDL_SCANCODE_F12);
    } else if (elapsed == 60) {
        browserFrozen = g_simMs == browserSimMs &&
            fieldFloat(playerBody, &machine, "x", 0) == browserPlayerX && fieldFloat(playerBody, &machine, "y", 0) == browserPlayerY;
        std::error_code error;
        char levelBuffer[256];
        const gmVariable levelName = main->Get(&machine, "levelName");
        const std::string level = levelName.m_type == GM_STRING ?
            levelName.AsString(&machine, levelBuffer, sizeof(levelBuffer)) : "craig2";
        const std::string prefix = level + "_x" + std::to_string(browserX) + "y" + std::to_string(browserOriginY) + "_";
        std::vector<uint8_t> framebuffer;
        int width = 0, height = 0;
        if (g_draw && g_draw->capture(framebuffer, width, height)) {
            for (const auto& entry : std::filesystem::directory_iterator(g_screenshotDirectory, error)) {
                if (entry.path().filename().string().rfind(prefix, 0) != 0 || entry.path().extension() != ".png")
                    continue;
                png_image image{};
                image.version = PNG_IMAGE_VERSION;
                if (png_image_begin_read_from_file(&image, entry.path().c_str())) {
                    if (image.width == (png_uint_32)width && image.height == (png_uint_32)height) {
                        image.format = PNG_FORMAT_RGBA;
                        std::vector<uint8_t> pixels(PNG_IMAGE_SIZE(image));
                        browserShot = browserShot || png_image_finish_read(&image, nullptr, pixels.data(), 0, nullptr);
                    }
                }
                png_image_free(&image);
            }
        }
        injectKey(SDL_SCANCODE_TAB);
    } else if (elapsed == 70) {
        browserRestored = !g_screenBrowser.active && g_simMs > browserSimMs &&
            screenField(main, &machine, "currentScreenX") == browserOriginX &&
            screenField(main, &machine, "currentScreenY") == browserOriginY;
    }
}

void stepFixture() {
    if ((uint32_t)fixtureFrame == g_currentTick) return;
    fixtureFrame = (int)g_currentTick;
    if (!g_machine) return;
    auto& machine = *g_machine;
    if (fixture == "editor-stick" || fixture == "editor-note" || guidedEditor()) pollGamepadAxes(nullptr);
    if (fixture == "title") {
        if (fixtureFrame == 450) {
            // CommunityScreen's preDraw stencils its widgets to its own region, so its Home
            // tab (positioned below that region) must not appear on the title screen.
            std::vector<uint8_t> pixels;
            int width = 0, height = 0;
            if (g_draw && g_draw->capture(pixels, width, height)) {
                const auto background = parityPixel(pixels, width, height, 0.5f, 0.25f);
                const auto shop = parityPixel(pixels, width, height, 0.05f, 0.08f);
                int tabPixels = 0;
                for (float y = 0.24f; y <= 0.34f; y += 0.005f)
                    for (float x = 0.05f; x <= 0.23f; x += 0.005f) {
                        const auto pixel = parityPixel(pixels, width, height, x, y);
                        for (int i = 0; i < 3; ++i)
                            if (std::abs(pixel[i] - background[i]) > 6) { ++tabPixels; break; }
                    }
                titleShopVisible = shop[0] < 120 && shop[1] < 120 && shop[2] < 120;
                titleTabPixels = tabPixels;
                std::fprintf(stderr, "title screen: shop=%d tabPixels=%d\n", titleShopVisible, tabPixels);
            }
            // Track selection and edit prompts use digit-bearing FontSpecialChars names.
            std::string name;
            size_t end = 0;
            titleIconTokens = iconTokenAt("{L1}", 0, name, end) && iconTokenAt("{R1}", 0, name, end) &&
                iconTokenAt("{L2}", 0, name, end) && !iconTokenAt("{TM}", 0, name, end);
            std::fprintf(stderr, "title icon tokens: %d\n", titleIconTokens);
            if (std::getenv("SS_PARITY_CAPTURE")) captureParityFrame();
        }
        return;
    }
    if (fixture == "editor-palette") {
        if (fixtureFrame != 120) return;
        // The editor's scheme picker gives each cell its own Video.createPalette CLUT for one shared PNG.
        machine.ExecuteString(R"(GameMonkeyScript.loadScript("Platformer/EntityMenu_ColourSchemeCell.gm");
            global __palette_lists = table(); global __palette_cells = table(); local parent = Video.createDrawList(256, 16);
            foreach(id in {100, 101, 102}) { local cell = ENTITYMENU_COLOURSCHEMECELL();
                local data = table(); data.type = "colourScheme"; data.id = id; cell.setup(data);
                cell.setDrawSize(0.1, 0.1); cell.draw(parent); __palette_lists[id] = cell.drawList; __palette_cells[id] = cell; })",
            nullptr, true, "palette.gm");
        const int raw = textureId("Platformer/images/EntityMenu/schemeTest.png");
        const int background = textureId("Platformer/images/EntityMenu/Icons/cellbg.png");
        const gmVariable lists = machine.GetGlobals()->Get(&machine, "__palette_lists");
        std::set<int> distinct;
        int resolved = 0;
        for (int id : {100, 101, 102}) {
            const gmVariable list = lists.m_type == GM_TABLE ?
                ((gmTableObject*)GM_MOBJECT(&machine, lists.m_value.m_ref))->Get(id) : gmVariable::s_null;
            if (list.m_type != GM_TABLE) continue;
            for (const auto& tri : drawListTriangles(drawListIndex((gmTableObject*)GM_MOBJECT(&machine, list.m_value.m_ref))))
                if (tri.tex > 0 && tri.tex != background) {
                    resolved += tri.tex != raw;
                    distinct.insert(tri.tex);
                }
        }
        // schemeTest.png uses indices 0..8; each must hold that cell's own colours.dat entry.
        static const char* const used[] = {"clear", "creature_fill", "interact_fill", "ground_noClimb_fill",
                                           "struct_fill", "danger_fill", "ground_fill", "structVis_fill", "boulder_fill"};
        const gmVariable cells = machine.GetGlobals()->Get(&machine, "__palette_cells");
        int matched = 0;
        for (int id : {100, 101, 102}) {
            const gmVariable cellVar = cells.m_type == GM_TABLE ?
                ((gmTableObject*)GM_MOBJECT(&machine, cells.m_value.m_ref))->Get(id) : gmVariable::s_null;
            auto* cell = cellVar.m_type == GM_TABLE ? (gmTableObject*)GM_MOBJECT(&machine, cellVar.m_value.m_ref) : nullptr;
            auto* palette = tableField(machine, cell, "palette");
            auto* entries = tableField(machine, palette, "_hostPaletteEntries");
            for (int i = 0; entries && i < 9; ++i) {
                const auto found = g_colours.find("s" + std::to_string(id) + "_" + used[i]);
                const gmVariable entry = entries->Get(i);
                if (found == g_colours.end() || entry.m_type != GM_INT) continue;
                const uint32_t expected = paletteChannel(found->second.r) | (uint32_t)paletteChannel(found->second.g) << 8 |
                    (uint32_t)paletteChannel(found->second.b) << 16 | 0xff000000u;
                matched += (uint32_t)entry.m_value.m_int == expected;
            }
        }
        std::fprintf(stderr, "editor palette entries matching colours.dat: %d/27\n", matched);
        // DLC toolbox icons exist only as PS3_Platformer/...; FILE_IsExists must find them.
        machine.ExecuteString(R"(GameMonkeyScript.loadScript("Platformer/EntityMenu_EntityCell.gm");
            global __dlc_cell = ENTITYMENU_ENTITYCELL(); local data = table(); data.type = "createEntity";
            data.label = "PineNeedles"; data.entityType = "Platformer_EntityPacks_dlcNature_PineNeedles1";
            __dlc_cell.setup(data);)", nullptr, true, "dlcicon.gm");
        auto* dlcCell = tableField(machine, machine.GetGlobals(), "__dlc_cell");
        const gmVariable placeholder = dlcCell ? dlcCell->Get(&machine, "usingPlaceholder") : gmVariable::s_null;
        const bool dlcIcon = dlcCell && placeholder.m_type == GM_NULL && tableField(machine, dlcCell, "texture");
        std::fprintf(stderr, "editor dlc icon: %d\n", dlcIcon);
        if (!dlcIcon) matched = 0;
        paletteThumbnails = resolved > 0 && !distinct.count(raw) && matched == 27 ? (int)distinct.size() : 0;
        std::fprintf(stderr, "editor palette thumbnails: distinct=%d raw=%d\n", (int)distinct.size(), (int)distinct.count(raw));
        return;
    }
    if (reloading && !reloaded) hostKey(SDL_SCANCODE_RETURN, fixtureFrame % 90 == 40);
    const gmVariable active = levelMain(&machine);
    if (active.m_type != GM_TABLE || !levelStarted(machine, active)) return;
    auto* main = (gmTableObject*)GM_MOBJECT(&machine, active.m_value.m_ref);
    auto* player = tableField(machine, main, "player");
    auto* playerBody = tableField(machine, player, "mainpb");
    if (fixture == "spiral-art" && std::getenv("SS_SPIRAL_BULB_TRACE") && fixtureFrame % 20 == 0) {
        auto* all = committedEntityTable(&machine);
        int traced = 0;
        for (int i = 0; all && i < all->Count() && traced < 3; ++i) {
            const gmVariable value = all->Get(i);
            if (value.m_type != GM_TABLE) continue;
            auto* shell = (gmTableObject*)GM_MOBJECT(&machine, value.m_value.m_ref);
            auto* entity = behaviorForEntityShell(&machine, shell);
            if (!entityBehaviorMatchesType(entity, &machine, "Platformer_EntityPacks_SpiralLightBulb")) continue;
            if (fieldFloat(shell, &machine, "_hostEnabled", 1) == 0) continue;
            auto* body = tableField(machine, entity, "mainpb");
            if (!body) continue;
            std::fprintf(stderr, "spiral bulb frame=%d enabled=%d x=%.5f y=%.5f angle=%.5f vx=%.5f vy=%.5f omega=%.5f\n",
                         fixtureFrame, (int)fieldFloat(shell, &machine, "_hostEnabled", 1),
                         fieldFloat(body, &machine, "x", 0), fieldFloat(body, &machine, "y", 0),
                         fieldFloat(body, &machine, "ang", 0), fieldFloat(body, &machine, "vx", 0),
                         fieldFloat(body, &machine, "vy", 0), fieldFloat(body, &machine, "rotateVel", 0));
            ++traced;
        }
    }
    if (!playerBody || fixtureFrame < 200) return;
    if (fixture == "beck-flames") {
        // beckCities screen (3,0): danger TriangleGround spikes, danger circles and HiHatLava fire.
        static int start = 0;
        if (!start) start = fixtureFrame;
        const int elapsed = fixtureFrame - start;
        if (elapsed == 10) injectKey(SDL_SCANCODE_TAB);
        else if (elapsed > 12 && elapsed < 200 && g_screenBrowser.active && elapsed % 4 == 0 &&
                 (g_screenBrowser.x != 3 || g_screenBrowser.y != 0)) {
            injectKey(g_screenBrowser.x < 3 ? SDL_SCANCODE_RIGHT : g_screenBrowser.x > 3 ? SDL_SCANCODE_LEFT :
                      g_screenBrowser.y < 0 ? SDL_SCANCODE_UP : SDL_SCANCODE_DOWN);
        } else if (!flamesCaptured && elapsed > 12 && g_screenBrowser.active &&
                   g_screenBrowser.x == 3 && g_screenBrowser.y == 0) {
            if (!flamesArrived) flamesArrived = elapsed;
            if (elapsed - flamesArrived == 10) {
                captureParityFrame();
                flamesCaptured = true;
                injectKey(SDL_SCANCODE_TAB);
            }
        } else if (flamesCaptured && !g_screenBrowser.active) {
            // The static smokestack (HappyAfricaMGuitarGoomba, setMass(0)) must stay where it was saved.
            static gmTableObject* stack = nullptr;
            static int liveFrames = 0;
            if (!stack) {
                float best = 1e9f;
                auto* all = entityAllTable(&machine);
                for (int i = 0; all && i < all->Count(); ++i) {
                    const gmVariable entry = all->Get(i);
                    if (entry.m_type != GM_TABLE) continue;
                    auto* entity = (gmTableObject*)GM_MOBJECT(&machine, entry.m_value.m_ref);
                    const gmVariable type = entity->Get(&machine, "_hostProc");
                    auto* data = tableField(machine, entity, "configureData");
                    if (type.m_type != GM_STRING || !data ||
                        std::strcmp(((gmStringObject*)GM_MOBJECT(&machine, type.m_value.m_ref))->GetString(),
                                    "Platformer_EntityPacks_HappyAfricaMGuitarGoomba")) continue;
                    const float d = std::hypot(fieldFloat(data, &machine, "posX", 0) - 128.0f,
                                               fieldFloat(data, &machine, "posY", 0) - 10.0f);
                    if (d < best) { best = d; stack = entity; }
                }
                if (!stack) return;
                auto* data = tableField(machine, stack, "configureData");
                const gmVariable pos[] = {gmVariable(fieldFloat(data, &machine, "posX", 0)),
                                          gmVariable(fieldFloat(data, &machine, "posY", 0) + 3.0f)};
                const gmVariable vel[] = {gmVariable(0.0f), gmVariable(0.0f)};
                callMethod(machine, gmVariable(playerBody), "setPos", pos, 2, nullptr);
                callMethod(machine, gmVariable(playerBody), "setVel", vel, 2, nullptr);
                return;
            }
            if (++liveFrames < 60) return;
            auto* data = tableField(machine, stack, "configureData");
            auto* body = tableField(machine, stack, "mainpb");
            if (data && body && smokestackDrift < 0) {
                smokestackDrift = std::hypot(fieldFloat(body, &machine, "x", 0) - fieldFloat(data, &machine, "posX", 0),
                                             fieldFloat(body, &machine, "y", 0) - fieldFloat(data, &machine, "posY", 0));
                smokestackChecks = fieldFloat(stack, &machine, "_hostEnabled", 1) != 0;
            }
        }
        return;
    }
    if (fixture == "results") {
        // campaignTutorial's goal opens WinScreenProcessBase: heavy stats, bold level name
        // and normal credits, all distance-field prints at their ELF baselines.
        static int start = 0;
        if (!start) start = fixtureFrame;
        const int elapsed = fixtureFrame - start - 300;
        if (elapsed == 0) {
            // The PS3 campaign menu supplies these fields; a direct --level launch has none.
            machine.ExecuteString(R"(local d=SAVEDATAHELPER_GetLevelData(); d.trackName="Campaign Tutorial";
                d.artist="Queasy Games"; d.graphicArtist="Queasy Games"; d.campaign=true;)", nullptr, true, "results.gm");
        }
        if (elapsed >= 0 && elapsed < 60) {
            std::vector<gmVariable> goals;
            collectEntitiesByType(&machine, "Platformer_EntityPacks_WinThing", goals);
            if (goals.size() == 1) {
                auto* goal = (gmTableObject*)GM_MOBJECT(&machine, goals[0].m_value.m_ref);
                const gmVariable physics = goal->Get(&machine, "PhysicsData");
                std::vector<HostShape> shapes;
                if (physics.m_type == GM_TABLE)
                    physicsShapes(&machine, (gmTableObject*)GM_MOBJECT(&machine, physics.m_value.m_ref), shapes);
                if (!shapes.empty()) {
                    char script[384];
                    std::snprintf(script, sizeof(script), R"(local p=GameSystem.getProcess("Platformer_Main").player;
                        p.invincible=true; p.mainpb.setPos(vector2D(%.3f,%.3f)); p.mainpb.setVel(vector2D());)",
                        shapes.back().x, shapes.back().y);
                    machine.ExecuteString(script, nullptr, true, "results.gm");
                }
            }
        }
        if (std::getenv("SS_PARITY_CAPTURE") && (elapsed == 500 || elapsed == 650)) {
            const std::string path = std::string(std::getenv("SS_PARITY_CAPTURE")) + "-" + std::to_string(elapsed) + ".png";
            captureParityFrame(path.c_str());
        }
        return;
    }
    if (fixture == "beck-people") {
        // beckThePeople (-1,0): the compound pill (two end circles plus centre box) must support the
        // player along its whole top and hold a sticky player underneath, not just the first circle.
        static int start = 0;
        if (!start) start = fixtureFrame;
        const int elapsed = fixtureFrame - start - 300;
        if (elapsed == -60 && std::getenv("SS_PARITY_CAPTURE")) captureParityFrame(peopleCapture("spawn").c_str());
        if (elapsed == 260) {
            // Screen (-5,0): ThePeopleBGShape/BGGeoShape are SauceBase PixelBG entities whose own
            // draw() would pass a null idleAnim; PS3 draws their idle layers natively instead.
            machine.ExecuteString(R"(local p=GameSystem.getProcess("Platformer_Main").player;
                p.mainpb.setPos(vector2D(-175.7,12.0)); p.mainpb.setVel(vector2D());
                p.msSinceJump=1000; p.checkHangTime_lastInfo=null; p.state.changeState(p.DECISION_STATEID);)", nullptr, true, "people.gm");
        }
        if (elapsed == 360) {
            auto* all = entityAllTable(&machine);
            for (int i = 0; all && i < all->Count(); ++i) {
                const gmVariable entry = all->Get(i);
                if (entry.m_type != GM_TABLE) continue;
                auto* entity = (gmTableObject*)GM_MOBJECT(&machine, entry.m_value.m_ref);
                const gmVariable type = entity->Get(&machine, "_hostProc");
                if (type.m_type != GM_STRING) continue;
                const std::string name = ((gmStringObject*)GM_MOBJECT(&machine, type.m_value.m_ref))->GetString();
                if (name != "Platformer_EntityPacks_ThePeopleBGShape" && name != "Platformer_EntityPacks_ThePeopleBGGeoShape")
                    continue;
                if (!procShouldStep(machine, entity)) continue;
                auto* list = tableField(machine, entity, "drawList");
                if (!list) continue;
                const auto& tris = listOf(list).tris;
                const bool textured = !tris.empty() && std::all_of(tris.begin(), tris.end(),
                    [](const RecTri& tri) { return tri.tex > 0 && tri.animation >= 0; });
                ++peopleShapes;
                if (textured) ++peopleShapesTextured;
            }
            if (std::getenv("SS_PARITY_CAPTURE")) captureParityFrame(peopleCapture("ovals").c_str());
        }
        if (elapsed < 0 || elapsed > 240) return;
        const float drops[][2] = {{-25.0f, 9.0f}, {-25.0f, 4.80f}};
        if (elapsed % 120 == 0 && elapsed < 240) {
            char script[512];
            std::snprintf(script, sizeof(script), R"(local p=GameSystem.getProcess("Platformer_Main").player;
                p.invincible=true; p.mainpb.setPos(vector2D(%.3f,%.3f)); p.mainpb.setVel(vector2D());
                p.msSinceJump=1000; p.checkHangTime_lastInfo=null; p.state.changeState(p.DECISION_STATEID);)",
                drops[elapsed / 120][0], drops[elapsed / 120][1]);
            machine.ExecuteString(script, nullptr, true, "people.gm");
            return;
        }
        const float y = fieldFloat(playerBody, &machine, "y", 0);
        if (elapsed % 120 < 60) return;
        if (elapsed < 120) peopleTopMin = std::min(peopleTopMin, y);
        else peopleUnderMin = std::min(peopleUnderMin, y);
        return;
    }
    if (fixture == "beck-chasebass") {
        // beckCities: UID 1244 starts overlapping a building at screen (5,0)'s left edge and must
        // separate, travel and turn at the screen wall; UID 671 on (3,0) must keep patrolling.
        static int start = 0;
        if (!start) start = fixtureFrame;
        const int elapsed = fixtureFrame - start;
        const int visit = elapsed / 900, screens[] = {5, 3};
        if (visit < 2 && elapsed % 900 == 0) {
            const float w = 39.0365f;
            const gmVariable pos[] = {gmVariable(screens[visit] * w + 2.0f), gmVariable(12.0f)};
            const gmVariable vel[] = {gmVariable(0.0f), gmVariable(0.0f)};
            callMethod(machine, gmVariable(playerBody), "setPos", pos, 2, nullptr);
            callMethod(machine, gmVariable(playerBody), "setVel", vel, 2, nullptr);
        }
        machine.ExecuteString(R"(local m=GameSystem.getProcess("Platformer_Main"); m.player.invincible=true;
            if (!?__ss_bass) { global __ss_bass={}; }
            foreach(e in __ss_all) {
                if (e._hostProc!="Platformer_EntityPacks_HappyAfricaChaseBass" || !?e.mainpb || !e.isEnabled()) { continue; }
                local uid=e.configureData.uid; local x=e.mainpb.getPos().x; local r=__ss_bass[uid];
                if (!?r) { r={minX=x,maxX=x,flips=0,dir=e.dirSign,frames=0}; __ss_bass[uid]=r; }
                if (x<r.minX) { r.minX=x; } if (x>r.maxX) { r.maxX=x; }
                if (e.dirSign!=r.dir) { r.flips+=1; r.dir=e.dirSign; }
                r.frames+=1;
            })", nullptr, true, "bass.gm");
        if (std::getenv("SS_BASS_TRACE") && elapsed % 60 == 0) {
            machine.ExecuteString(R"(foreach(uid,r in __ss_bass) { GameSystem.trace("BASS uid=",uid," min=",r.minX," max=",r.maxX," flips=",r.flips," frames=",r.frames); })", nullptr, true, "bass.gm");
            dumpLog(machine);
        }
        if (elapsed == 1799) {
            machine.ExecuteString(R"(local ok=0; foreach(uid in {1244,671}) { local r=__ss_bass[uid];
                if (?r && r.maxX-r.minX>4 && r.flips>=2) { ok+=1; }
                else if (?r) { GameSystem.trace("BASS FAIL uid=",uid," min=",r.minX," max=",r.maxX," flips=",r.flips); } }
                global __ss_bassOK=ok;)", nullptr, true, "bass.gm");
            dumpLog(machine);
            bassPatrols = (int)fieldFloat(machine.GetGlobals(), &machine, "__ss_bassOK", 0);
        }
        return;
    }
    if (fixture == "vic3-slime") {
        // vic3's first SlimeEyes (UID 12088) draws its touched/excited body scaled by
        // touch/walk source-pixel ratios; integer pixel sizes truncated that width to zero.
        static bool placed = false;
        if (!placed) {
            const gmVariable pos[] = {gmVariable(-317.3f), gmVariable(7.0f)};
            const gmVariable vel[] = {gmVariable(0.0f), gmVariable(0.0f)};
            callMethod(machine, gmVariable(playerBody), "setPos", pos, 2, nullptr);
            callMethod(machine, gmVariable(playerBody), "setVel", vel, 2, nullptr);
            placed = true;
        }
        auto* all = committedEntityTable(&machine);
        for (int i = 0; all && i < all->Count(); ++i) {
            auto* entity = behaviorForEntityShell(&machine, (gmTableObject*)GM_MOBJECT(&machine, all->Get(i).m_value.m_ref));
            auto* data = tableField(machine, entity, "configureData");
            if (!data || (int)fieldFloat(data, &machine, "uid", 0) != 12088) continue;
            if (fieldFloat(entity, &machine, "excited", 0) == 0 &&
                fieldFloat(entity, &machine, "beingTouched", 0) <= 0) break;
            ++slimeExcitedFrames;
            slimeMinScaleX = std::min(slimeMinScaleX, fieldFloat(entity, &machine, "squishedscalex", 0));
            slimeMinScaleY = std::min(slimeMinScaleY, fieldFloat(entity, &machine, "squishedscaley", 0));
            break;
        }
        return;
    }
    if (fixture == "vic4-cannons") {
        // vic4_master screen (2,11): four FlareBuddyCannons whose bullets spawn overlapping
        // the cannon's mount circles. Their tolerance-time disableContact must keep those
        // pairs non-solid until the contacts end, so every bullet reaches the far ground.
        const gmVariable pos[] = {gmVariable(80.0f), gmVariable(255.0f)};
        const gmVariable vel[] = {gmVariable(0.0f), gmVariable(0.0f)};
        callMethod(machine, gmVariable(playerBody), "setPos", pos, 2, nullptr);
        callMethod(machine, gmVariable(playerBody), "setVel", vel, 2, nullptr);
        static std::map<gmTableObject*, std::pair<float, float>> start;
        static std::map<gmTableObject*, float> travel;
        auto* all = entityAllTable(&machine);
        for (int i = 0; all && i < all->Count(); ++i) {
            const gmVariable entry = all->Get(i);
            if (entry.m_type != GM_TABLE) continue;
            auto* entity = (gmTableObject*)GM_MOBJECT(&machine, entry.m_value.m_ref);
            const gmVariable type = entity->Get(&machine, "_hostProc");
            auto* data = tableField(machine, entity, "configureData");
            const int uid = data ? (int)fieldFloat(data, &machine, "uid", 0) : 0;
            if (type.m_type != GM_STRING || uid < 2909 || uid > 2912 ||
                std::strcmp(((gmStringObject*)GM_MOBJECT(&machine, type.m_value.m_ref))->GetString(),
                            "Platformer_EntityPacks_FlareBuddyCannon")) continue;
            auto* cache = tableField(machine, entity, "bulletCache");
            auto* list = cache ? tableField(machine, cache, "elist") : nullptr;
            for (int b = 0; list && b < 4096; ++b) {
                const gmVariable bullet = list->Get(b);
                if (bullet.m_type != GM_TABLE) break;
                auto* bt = behaviorForEntityShell(&machine, (gmTableObject*)GM_MOBJECT(&machine, bullet.m_value.m_ref));
                auto* body = bt ? tableField(machine, bt, "mainpb") : nullptr;
                if (!body) continue;
                const auto found = start.find(bt);
                if (fieldFloat(bt, &machine, "bulletCache_used", 0) == 0) {
                    if (found == start.end()) continue;
                    auto& [reclaims, shortest] = vic4CannonReclaims.try_emplace(uid, 0, 1e9f).first->second;
                    ++reclaims;
                    shortest = std::min(shortest, travel[bt]);
                    start.erase(found);
                    travel.erase(bt);
                    continue;
                }
                const float x = fieldFloat(body, &machine, "x", 0), y = fieldFloat(body, &machine, "y", 0);
                if (found == start.end()) { start[bt] = {x, y}; travel[bt] = 0; continue; }
                if (fieldFloat(bt, &machine, "exploding", 0) == 0)
                    travel[bt] = std::max(travel[bt], std::hypot(x - found->second.first, y - found->second.second));
            }
        }
        return;
    }
    if (fixture == "vic4-launcher") {
        // vic4_master's first screen: a FlareBuddyCannon launches rideable bullets that
        // spawn embedded in its mount and must pass through it along their launch line.
        static std::map<gmTableObject*, float> startX;
        auto* all = entityAllTable(&machine);
        for (int i = 0; all && i < all->Count(); ++i) {
            const gmVariable entry = all->Get(i);
            if (entry.m_type != GM_TABLE) continue;
            auto* entity = (gmTableObject*)GM_MOBJECT(&machine, entry.m_value.m_ref);
            const gmVariable type = entity->Get(&machine, "_hostProc");
            if (type.m_type != GM_STRING ||
                std::strcmp(((gmStringObject*)GM_MOBJECT(&machine, type.m_value.m_ref))->GetString(),
                            "Platformer_EntityPacks_FlareBuddyCannon")) continue;
            auto* cache = tableField(machine, entity, "bulletCache");
            auto* list = cache ? tableField(machine, cache, "elist") : nullptr;
            for (int b = 0; list && b < 4096; ++b) {
                const gmVariable bullet = list->Get(b);
                if (bullet.m_type != GM_TABLE) break;
                auto* bt = behaviorForEntityShell(&machine, (gmTableObject*)GM_MOBJECT(&machine, bullet.m_value.m_ref));
                auto* body = bt ? tableField(machine, bt, "mainpb") : nullptr;
                if (!body) continue;
                const bool used = fieldFloat(bt, &machine, "bulletCache_used", 0) != 0;
                const bool exploding = fieldFloat(bt, &machine, "exploding", 0) != 0;
                const auto start = startX.find(bt);
                if (!used) {
                    if (start != startX.end()) { ++launcherReclaims; startX.erase(start); }
                    continue;
                }
                const float x = fieldFloat(body, &machine, "x", 0), y = fieldFloat(body, &machine, "y", 0);
                if (start == startX.end()) { startX[bt] = x; ++launcherLaunches; continue; }
                if (exploding) continue;
                launcherTravel = std::max(launcherTravel, x - start->second);
                if (x - start->second < 20) launcherDrift = std::max(launcherDrift, std::fabs(y - 223.2f));
            }
        }
        return;
    }
    if (fixture == "pixeljam-cannons") {
        // pixeljam3 screen (4,-1): a column of five BlockCannons firing into ground.
        static bool placed = false;
        static float startX = 0, startY = 0;
        static std::map<gmTableObject*, bool> lastUsed;
        if (!placed) {
            startX = fieldFloat(playerBody, &machine, "x", 0);
            startY = fieldFloat(playerBody, &machine, "y", 0);
            const gmVariable pos[] = {gmVariable(158.25f), gmVariable(-15.0f)};
            const gmVariable vel[] = {gmVariable(0.0f), gmVariable(0.0f)};
            callMethod(machine, gmVariable(playerBody), "setPos", pos, 2, nullptr);
            callMethod(machine, gmVariable(playerBody), "setVel", vel, 2, nullptr);
            placed = true;
            return;
        }
        ++cannonFrames;
        // Leave the cannons' screen and come back: Main disables their screen
        // and destroys its bullets, so none may persist or be fired meanwhile.
        constexpr int leaveFrame = 800, returnFrame = 1000;
        if (cannonFrames == leaveFrame || cannonFrames == returnFrame) {
            const bool leaving = cannonFrames == leaveFrame;
            const gmVariable pos[] = {gmVariable(leaving ? startX : 158.25f), gmVariable(leaving ? startY : -15.0f)};
            const gmVariable vel[] = {gmVariable(0.0f), gmVariable(0.0f)};
            callMethod(machine, gmVariable(playerBody), "setPos", pos, 2, nullptr);
            callMethod(machine, gmVariable(playerBody), "setVel", vel, 2, nullptr);
        }
        int cannons = 0, created = 0, live = 0, liveHome = 0;
        auto* all = entityAllTable(&machine);
        std::vector<gmTableObject*> seen;
        for (int i = 0; all && i < all->Count(); ++i) {
            const gmVariable entry = all->Get(i);
            if (entry.m_type != GM_TABLE) continue;
            auto* entity = (gmTableObject*)GM_MOBJECT(&machine, entry.m_value.m_ref);
            const gmVariable type = entity->Get(&machine, "_hostProc");
            if (type.m_type != GM_STRING ||
                std::strcmp(((gmStringObject*)GM_MOBJECT(&machine, type.m_value.m_ref))->GetString(),
                            "Platformer_EntityPacks_BlockCannon")) continue;
            auto* cache = tableField(machine, entity, "bulletCache");
            auto* list = cache ? tableField(machine, cache, "elist") : nullptr;
            if (!list || std::find(seen.begin(), seen.end(), cache) != seen.end()) continue;
            seen.push_back(cache);
            ++cannons;
            for (int b = 0; b < 4096; ++b) {
                const gmVariable bullet = list->Get(b);
                if (bullet.m_type != GM_TABLE) break;
                auto* bt = behaviorForEntityShell(&machine, (gmTableObject*)GM_MOBJECT(&machine, bullet.m_value.m_ref));
                if (!bt) continue;
                ++created;
                const bool used = fieldFloat(bt, &machine, "bulletCache_used", 0) != 0;
                live += used;
                liveHome += used && fieldFloat(bt, &machine, "sx", 0) == 4 && fieldFloat(bt, &machine, "sy", 0) == -1;
                static std::map<gmTableObject*, bool> exploding;
                gmVariable state(GM_NULL, 0);
                const gmVariable machineState = bt->Get(&machine, "state");
                if (used && machineState.m_type == GM_TABLE)
                    callMethod(machine, machineState, "getState", nullptr, 0, &state);
                const bool explodingNow = used && state.m_type == GM_INT &&
                    state.m_value.m_int == (int)fieldFloat(bt, &machine, "EXPLODE_STATEID", -1);
                if (explodingNow && !exploding[bt]) ++cannonExplosions;
                exploding[bt] = explodingNow;
                auto old = lastUsed.find(bt);
                if (old != lastUsed.end() && old->second && !used) ++cannonReclaims;
                lastUsed[bt] = used;
            }
        }
        if (cannonFrames > leaveFrame + 10 && cannonFrames <= returnFrame) {
            cannonLiveAway = std::max(cannonLiveAway, liveHome);
            // Respawning would return the player to the cannons' screen.
            const gmVariable mainVar = levelMain(&machine);
            if (mainVar.m_type == GM_TABLE) {
                auto* main = (gmTableObject*)GM_MOBJECT(&machine, mainVar.m_value.m_ref);
                if (screenField(main, &machine, "currentScreenX") == 4 &&
                    screenField(main, &machine, "currentScreenY") == -1) cannonLiveAway = 99;
            }
        }
        if (cannonFrames > returnFrame + 10) cannonLiveAfterReturn = std::max(cannonLiveAfterReturn, liveHome);
        cannonCount = std::max(cannonCount, cannons);
        cannonBulletsCreated = std::max(cannonBulletsCreated, created);
        cannonMaxLive = std::max(cannonMaxLive, live);
        if (std::getenv("SS_CANNON_TRACE") && cannonFrames % 60 == 0)
            std::fprintf(stderr, "frame=%d cannons=%d created=%d live=%d home=%d reclaims=%d explosions=%d\n",
                         cannonFrames, cannons, created, live, liveHome, cannonReclaims, cannonExplosions);
        return;
    }
    if (fixture == "beck-expander") {
        if (expanderDrawChecked) return;
        if (!placed) {
            const gmVariable pos[] = {gmVariable(220.0f), gmVariable(10.0f)};
            const gmVariable vel[] = {gmVariable(0.0f), gmVariable(0.0f)};
            callMethod(machine, gmVariable(playerBody), "setPos", pos, 2, nullptr);
            callMethod(machine, gmVariable(playerBody), "setVel", vel, 2, nullptr);
            placed = true;
            return;
        }
        if (!targetID) {
            auto* all = committedEntityTable(&machine);
            for (int i = 0; all && i < all->Count(); ++i) {
                const gmVariable value = all->Get(i);
                if (value.m_type != GM_TABLE) continue;
                auto* shell = (gmTableObject*)GM_MOBJECT(&machine, value.m_value.m_ref);
                auto* entity = behaviorForEntityShell(&machine, shell);
                auto* data = tableField(machine, entity, "configureData");
                if (entityBehaviorMatchesType(entity, &machine, "Platformer_EntityPacks_HappyAfricaGrowingCircle") &&
                    (int)fieldFloat(data, &machine, "uid", 0) == 853) {
                    targetID = (int)fieldFloat(shell, &machine, "_hostObjectID", 0);
                    break;
                }
            }
        }
        auto* entity = entityByObjectID(&machine, targetID, false);
        if (!entity || !tableField(machine, entity, "mainpb") ||
            fieldFloat(entity, &machine, "_hostEnabled", 0) == 0) return;
        const gmVariable args[] = {gmVariable(0), gmVariable(0), gmVariable(0), gmVariable(0)};
        if (failed(callMethod(machine, gmVariable(entity), "onMusicTrigger", args, 4, nullptr))) return;
        stepScriptedEntityDraw(machine, active);
        auto* list = tableField(machine, entity, "drawList");
        auto* fire = tableField(machine, entity, "fireAnim");
        auto* bomb = tableField(machine, entity, "bombAnim");
        if (!list || !fire || !bomb) return;
        const int fireID = (int)fieldFloat(fire, &machine, "_hostAnim", -1);
        const int bombID = (int)fieldFloat(bomb, &machine, "_hostAnim", -1);
        float geometryZ = -INFINITY, fireZ = INFINITY, bombZ = INFINITY;
        bool fireSeen = false, bombSeen = false, untinted = true, indexed = true;
        for (const auto& triangle : drawListTriangles(drawListIndex(list))) {
            if (triangle.animation == fireID || triangle.animation == bombID) {
                if (triangle.animation == fireID) {
                    fireSeen = true;
                    fireZ = std::min(fireZ, triangle.z);
                } else {
                    bombSeen = true;
                    bombZ = std::min(bombZ, triangle.z);
                }
                indexed = indexed && triangle.program.id == DrawProgram::Palette4bTrans && triangle.tex > 0;
                for (const auto& vertex : triangle.v)
                    untinted = untinted && vertex.r == 1 && vertex.g == 1 && vertex.b == 1;
            } else {
                geometryZ = std::max(geometryZ, triangle.z);
            }
        }
        expanderDrawChecked = true;
        expanderLayers = fireSeen && bombSeen && std::isfinite(geometryZ) &&
            fireZ > geometryZ && bombZ > fireZ;
        expanderUntinted = fireSeen && bombSeen && untinted;
        expanderIndexed = fireSeen && bombSeen && indexed;
        std::fprintf(stderr, "beck expander: geometry=%g fire=%g bomb=%g indexed=%d untinted=%d\n",
                     geometryZ, fireZ, bombZ, expanderIndexed, expanderUntinted);
        return;
    }
    if (fixture == "spiral-fountain") {
        if (!targetID) {
            auto* all = committedEntityTable(&machine);
            for (int i = 0; all && i < all->Count(); ++i) {
                const gmVariable value = all->Get(i);
                if (value.m_type != GM_TABLE) continue;
                auto* shell = (gmTableObject*)GM_MOBJECT(&machine, value.m_value.m_ref);
                auto* entity = behaviorForEntityShell(&machine, shell);
                auto* data = tableField(machine, entity, "configureData");
                if (entityBehaviorMatchesType(entity, &machine, "Platformer_EntityPacks_SpiralDangerFountain") &&
                    (int)fieldFloat(data, &machine, "uid", 0) == 1300) {
                    targetID = (int)fieldFloat(shell, &machine, "_hostObjectID", 0);
                    break;
                }
            }
        }
        auto* fountain = entityByObjectID(&machine, targetID, false);
        auto* data = tableField(machine, fountain, "configureData");
        if (!fountain || !data) return;
        if (!placed) {
            const gmVariable pos[] = {gmVariable(fieldFloat(data, &machine, "posX", 0)),
                                      gmVariable(fieldFloat(data, &machine, "posY", 0) + 5)};
            callMethod(machine, gmVariable(playerBody), "setPos", pos, 2, nullptr);
            placed = true;
            return;
        }
        auto* head = tableField(machine, fountain, "headpb");
        if (!head || fieldFloat(fountain, &machine, "_hostEnabled", 0) == 0 ||
            fieldFloat(head, &machine, "_hostRetired", 0) != 0) return;
        if (!spiralFountainContact) {
            std::vector<HostShape> shapes;
            bodyShapes(&machine, head, shapes);
            auto* physics = tableField(machine, player, "PhysicsData");
            if (shapes.empty() || !physics) return;
            float x = shapes[0].x, y = shapes[0].y;
            if (!shapes[0].polygon.empty()) {
                x = y = 0;
                for (const auto& point : shapes[0].polygon) { x += point.first; y += point.second; }
                x /= shapes[0].polygon.size();
                y /= shapes[0].polygon.size();
            }
            const gmVariable pos[] = {gmVariable(x), gmVariable(y)};
            callMethod(machine, gmVariable(playerBody), "setPos", pos, 2, nullptr);
            if (!fillShapeContacts(&machine, physics, fountain, nullptr)) return;
            gmVariable owner;
            spiralFountainOwner = !failed(callMethod(machine, gmVariable(head), "getEntity", nullptr, 0, &owner)) &&
                owner.m_type == GM_TABLE && owner.m_value.m_ref == gmVariable(fountain).m_value.m_ref;
            spiralFountainContact = true;
            spiralFountainContactFrame = fixtureFrame;
            dispatchPlayerTouches(machine);
            auto* state = tableField(machine, player, "state");
            auto* states = tableField(machine, state, "stateData");
            const int hangID = (int)fieldFloat(player, &machine, "HANG_STATEID", -1);
            const gmVariable hang = states ? states->Get(hangID) : gmVariable(GM_NULL, 0);
            gmVariable bodyID;
            callMethod(machine, gmVariable(head), "getObjectID", nullptr, 0, &bodyID);
            spiralFountainAnchor = stateID(machine, player) == hangID && hang.m_type == GM_TABLE &&
                bodyID.m_type == GM_INT &&
                (int)fieldFloat((gmTableObject*)GM_MOBJECT(&machine, hang.m_value.m_ref),
                                &machine, "anchorBodyID", -1) == bodyID.m_value.m_int;
            bindMethod(&machine, head, "getEntity", countFountainOwnerLookup);
        } else if (fixtureFrame == spiralFountainContactFrame + 1) {
            const gmVariable pos[] = {gmVariable(fieldFloat(head, &machine, "x", 0)),
                                      gmVariable(fieldFloat(head, &machine, "y", 0) + 4)};
            callMethod(machine, gmVariable(playerBody), "setPos", pos, 2, nullptr);
            auto* physics = tableField(machine, player, "PhysicsData");
            const int state = stateID(machine, player);
            const int hangID = (int)fieldFloat(player, &machine, "HANG_STATEID", -1);
            auto* states = tableField(machine, tableField(machine, player, "state"), "stateData");
            const gmVariable hang = states ? states->Get(hangID) : gmVariable(GM_NULL, 0);
            auto* hangTable = hang.m_type == GM_TABLE ?
                (gmTableObject*)GM_MOBJECT(&machine, hang.m_value.m_ref) : nullptr;
            const gmVariable args[] = {hangTable ? hangTable->Get(&machine, "hangTimeResults") : gmVariable(GM_NULL, 0),
                                       gmVariable(0), gmVariable(1)};
            gmVariable result;
            spiralFountainSeparated = physics && hangTable && state == hangID &&
                !fillShapeContacts(&machine, physics, fountain, nullptr) &&
                !failed(callMethod(machine, gmVariable(player), "checkHangTime", args, 3, &result)) &&
                !varTruthy(result);
            if (spiralFountainSeparated) {
                const int before = spiralFountainOwnerCalls;
                const gmVariable updateArgs[] = {gmVariable(0.0f), gmVariable(player)};
                spiralFountainSeparatedLookup =
                    !failed(callMethod(machine, hang, "update", updateArgs, 2, nullptr)) &&
                    spiralFountainOwnerCalls > before;
            }
        } else if (fixtureFrame > spiralFountainContactFrame + 5 && !g_scriptExceptions) {
            spiralFountainSurvived = true;
        }
        return;
    }
    if (fixture == "spiral-art") {
        if (spiralArtworkChecked) {
            if (fixtureFrame > 200) {
                if (spiralWoodDrawList >= 0)
                    spiralWoodSubmitted = dlist(spiralWoodDrawList).seq > spiralWoodDrawSeq;
                if (spiralBoxDrawList >= 0)
                    spiralBoxSubmitted = dlist(spiralBoxDrawList).seq > spiralBoxDrawSeq;
            }
            if (!spiralCompositingChecked && fixtureFrame > 210 && g_draw) {
                std::vector<uint8_t> pixels;
                int width = 0, height = 0;
                if (g_draw->capture(pixels, width, height)) {
                    const auto wood = parityPixel(pixels, width, height, 150.0f / 1280, 700.0f / 720);
                    const auto box = parityPixel(pixels, width, height, 430.0f / 1280, 660.0f / 720);
                    const auto fire = parityPixel(pixels, width, height, 600.0f / 1280, 650.0f / 720);
                    spiralWoodComposited = wood[0] < 100;
                    spiralBoxComposited = box[0] < 130;
                    spiralFireComposited = fire[0] > 140 && fire[0] > 2 * fire[1];
                    spiralCompositingChecked = true;
                }
            }
            if (!spiralArtworkCaptured && fixtureFrame > 210 && std::getenv("SS_PARITY_CAPTURE")) {
                captureParityFrame();
                spiralArtworkCaptured = true;
            }
            return;
        }
        auto* all = committedEntityTable(&machine);
        const int screenX = screenField(main, &machine, "currentScreenX");
        const int screenY = screenField(main, &machine, "currentScreenY");
        bool woodFound = false, boxFound = false;
        for (int i = 0; all && i < all->Count(); ++i) {
            const gmVariable value = all->Get(i);
            if (value.m_type != GM_TABLE) continue;
            auto* shell = (gmTableObject*)GM_MOBJECT(&machine, value.m_value.m_ref);
            auto* entity = behaviorForEntityShell(&machine, shell);
            if (!woodFound &&
                entityBehaviorMatchesType(entity, &machine, "Platformer_EntityPacks_SpiralWoodGround")) {
                if (!entityOccupiesScreen(&machine, shell, screenX, screenY) || !procShouldStep(machine, shell))
                    continue;
                woodFound = true;
                spiralWoodVisible = true;
                spiralWoodGroundFlag = boolMethod(machine, shell, "isGround");
                spiralWoodArtwork = texturedEntityDraw(machine, shell);
                spiralWoodHasNativeFill = nativeGroundFillFor(machine, shell);
                auto* list = tableField(machine, shell, "drawList");
                if (list) {
                    spiralWoodDrawList = drawListIndex(list);
                    spiralWoodDrawSeq = dlist(spiralWoodDrawList).seq;
                }
            } else if (!boxFound &&
                       entityBehaviorMatchesType(entity, &machine, "Platformer_EntityPacks_SpiralBoxGrounds")) {
                if (!entityOccupiesScreen(&machine, shell, screenX, screenY) || !procShouldStep(machine, shell))
                    continue;
                boxFound = true;
                spiralBoxVisible = true;
                spiralBoxGroundFlag = boolMethod(machine, shell, "isGround");
                spiralBoxArtwork = texturedEntityDraw(machine, shell);
                spiralBoxHasNativeFill = nativeGroundFillFor(machine, shell);
                auto* list = tableField(machine, shell, "drawList");
                if (list) {
                    spiralBoxDrawList = drawListIndex(list);
                    spiralBoxDrawSeq = dlist(spiralBoxDrawList).seq;
                }
            } else if (!spiralRetailGroundDrawn && boolMethod(machine, shell, "isGround")) {
                spiralRetailGroundFound = true;
                spiralRetailGroundDrawn = nativeGroundFillFor(machine, shell);
            }
        }
        spiralArtworkChecked = woodFound && boxFound;
        return;
    }
    if (fixture == "craig-bottle") {
        if (!craigBottleChecked && fixtureFrame > 250 && g_draw) {
            std::vector<uint8_t> pixels;
            int width = 0, height = 0;
            if (g_draw->capture(pixels, width, height)) {
                const auto bottle = parityPixel(pixels, width, height, 318.0f / 640, 130.0f / 360);
                const auto background = parityPixel(pixels, width, height, 330.0f / 640, 130.0f / 360);
                craigBottleVisible = bottle[0] > background[0] + 20 &&
                    bottle[1] > background[1] + 20 && bottle[2] > background[2] + 20;
                craigBottleChecked = true;
            }
        }
        return;
    }
    if (fixture == "rolling") {
        // campaignTutorial: roll from screen (-10,-4) across a seam where two flat
        // GroundResizeNoRotate blocks overlap at the start of screen (-9,-4).
        static int start = 0;
        if (!start) start = fixtureFrame;
        const int elapsed = fixtureFrame - start;
        if (elapsed == 120) {
            const gmVariable position[] = {gmVariable(-361.932251f), gmVariable(-70.270004f)};
            const gmVariable velocity[] = {gmVariable(0.0f), gmVariable(0.0f)};
            rollPlaced = !failed(callMethod(machine, gmVariable(playerBody), "setPos", position, 2, nullptr)) &&
                !failed(callMethod(machine, gmVariable(playerBody), "setVel", velocity, 2, nullptr));
        }
        if (elapsed < 120 || elapsed > 400) return;
        const bool rolling = elapsed >= 200;
        hostKey(SDL_SCANCODE_Z, rolling);
        hostKey(SDL_SCANCODE_RIGHT, rolling);
        const float x = fieldFloat(playerBody, &machine, "x", 0), y = fieldFloat(playerBody, &machine, "y", 0);
        const float vx = fieldFloat(playerBody, &machine, "vx", 0);
        const bool flat = std::fabs(y + 70.27f) < 0.05f;
        const int sx = screenField(main, &machine, "currentScreenX"), sy = screenField(main, &machine, "currentScreenY");
        if (rolling && flat && sx == -10 && sy == -4 && x > -356) rollBeforeSeam = std::max(rollBeforeSeam, vx);
        if (rolling && flat && sx == -9 && sy == -4 && x > -348.5f && x < -343.5f) {
            rollAfterSeam = std::max(rollAfterSeam, vx);
            ++rollAfterFrames;
        }
        if (std::getenv("SS_ROLL_TRACE") && elapsed % 4 == 0)
            std::fprintf(stderr, "roll t=%d x=%.4f y=%.4f vx=%.6f w=%.6f ang=%.4f eye=%.4f screen=%d,%d\n", elapsed, x, y, vx,
                fieldFloat(playerBody, &machine, "rotateVel", 0), fieldFloat(playerBody, &machine, "ang", 0),
                fieldFloat(player, &machine, "_hostEyeAngle", -99), sx, sy);
        return;
    }
    if (fixture == "spiral-bulb-contact") {
        auto* all = committedEntityTable(&machine);
        if (!spiralBulbTarget) {
            std::vector<std::pair<float, gmTableObject*>> bulbs;
            for (int i = 0; all && i < all->Count(); ++i) {
                const gmVariable value = all->Get(i);
                if (value.m_type != GM_TABLE) continue;
                auto* entity = behaviorForEntityShell(&machine, (gmTableObject*)GM_MOBJECT(&machine, value.m_value.m_ref));
                auto* body = tableField(machine, entity, "mainpb");
                if (body && fieldFloat(entity, &machine, "_hostEnabled", 1) != 0 &&
                    entityBehaviorMatchesType(entity, &machine, "Platformer_EntityPacks_SpiralLightBulb") &&
                    entityOccupiesScreen(&machine, entity, screenField(main, &machine, "currentScreenX"),
                                        screenField(main, &machine, "currentScreenY")))
                    bulbs.emplace_back(fieldFloat(body, &machine, "x", 0), entity);
            }
            std::sort(bulbs.begin(), bulbs.end());
            if (bulbs.size() != 3) return;
            spiralBulbTarget = bulbs[1].second;
            bulbContactRestX = bulbs[1].first;
        }
        auto* body = tableField(machine, spiralBulbTarget, "mainpb");
        if (!spiralBulbPlaced) {
            std::vector<HostShape> shapes;
            bodyShapes(&machine, body, shapes);
            float right = -INFINITY, y = fieldFloat(body, &machine, "y", 0);
            for (const auto& shape : shapes) {
                if (shape.sensor) continue;
                if (shape.polygon.empty()) {
                    right = std::max(right, shape.x + shape.radius);
                    y = shape.y;
                } else for (const auto& point : shape.polygon) right = std::max(right, point.first);
            }
            const gmVariable position[] = {gmVariable(right + fieldFloat(playerBody, &machine, "radius", 0.5f) + 0.04f), gmVariable(y)};
            const gmVariable velocity[] = {gmVariable(-0.006f), gmVariable(0)};
            hostKey(SDL_SCANCODE_LEFT, true);
            spiralBulbPlaced =
                !failed(callMethod(machine, gmVariable(playerBody), "setPos", position, 2, nullptr)) &&
                !failed(callMethod(machine, gmVariable(playerBody), "setVel", velocity, 2, nullptr));
        }
        gmVariable contactInfo;
        const gmVariable contactPlayer(player);
        const bool contacting =
            !failed(callMethod(machine, gmVariable(tableField(machine, spiralBulbTarget, "PhysicsData")),
                               "getCollisionInfo", &contactPlayer, 1, &contactInfo)) &&
            contactInfo.m_type == GM_TABLE &&
            fieldFloat((gmTableObject*)GM_MOBJECT(&machine, contactInfo.m_value.m_ref), &machine, "_hit", 0) != 0;
        if (contacting && fieldFloat(spiralBulbTarget, &machine, "timeSinceLastTouch", 400) < 50) {
            spiralBulbTouched = true;
            ++bulbContactFrames;
            if (!bulbContactStart) bulbContactStart = fixtureFrame;
        }
        if (bulbContactStart) {
            const bool neutral = std::getenv("SS_BULB_CONTACT_NEUTRAL");
            hostKey(SDL_SCANCODE_LEFT, false);
            hostKey(SDL_SCANCODE_RIGHT, !neutral);
            bulbContactRight = bulbContactRight || fieldFloat(playerBody, &machine, "vx", 0) > 0.0001f;
            bulbContactMinX = std::min(bulbContactMinX, fieldFloat(body, &machine, "x", 0));
            bulbContactMaxAngle = std::max(bulbContactMaxAngle, std::fabs(fieldFloat(body, &machine, "ang", 0)));
            const float x = fieldFloat(body, &machine, "x", 0);
            bulbContactTurned = bulbContactTurned || (contacting && fixtureFrame > bulbContactStart + 25 &&
                x < bulbContactRestX - 0.25f && fieldFloat(body, &machine, "vx", 0) > 0.001f);
            bulbContactReturned = bulbContactReturned || (contacting && bulbContactTurned && x >= bulbContactRestX);
            if (fixtureFrame == bulbContactStart + 180) captureParityFrame();
        }
        if (std::getenv("SS_BULB_TRACE") && fixtureFrame % 25 == 0)
            std::fprintf(stderr, "bulb sustained frame=%d x=%.5f angle=%.6f vx=%.6f playerX=%.5f playerVX=%.6f playerMass=%.6f bulbMass=%.3f touch=%.2f\n",
                fixtureFrame, fieldFloat(body, &machine, "x", 0), fieldFloat(body, &machine, "ang", 0),
                fieldFloat(body, &machine, "vx", 0), fieldFloat(playerBody, &machine, "x", 0),
                fieldFloat(playerBody, &machine, "vx", 0), fieldFloat(playerBody, &machine, "mass", 0),
                fieldFloat(body, &machine, "mass", 0), fieldFloat(spiralBulbTarget, &machine, "timeSinceLastTouch", 400));
        return;
    }
    if (fixture == "spiral-bulb") {
        auto* all = committedEntityTable(&machine);
        if (!spiralBulbTarget) {
            for (int i = 0; all && i < all->Count(); ++i) {
                const gmVariable value = all->Get(i);
                if (value.m_type != GM_TABLE) continue;
                auto* shell = (gmTableObject*)GM_MOBJECT(&machine, value.m_value.m_ref);
                auto* entity = behaviorForEntityShell(&machine, shell);
                if (entityBehaviorMatchesType(entity, &machine, "Platformer_EntityPacks_SpiralLightBulb") &&
                    fieldFloat(shell, &machine, "_hostEnabled", 1) != 0 && tableField(machine, entity, "mainpb")) {
                    spiralBulbTarget = entity;
                    spiralBulbTargetType = entityInstanceTypeName(entity, &machine);
                    const auto shapes = bodyFilterShapes(&machine, tableField(machine, entity, "mainpb"));
                    bool solidPlayerContact = false, wireFound = false, wirePlayerContact = false;
                    for (const auto& shape : shapes) {
                        const bool allowed = shapeBodyFiltersAllow(&machine, shape, playerBody);
                        if (shape.sensor) {
                            wireFound = true;
                            wirePlayerContact = wirePlayerContact || allowed;
                        } else solidPlayerContact = solidPlayerContact || allowed;
                    }
                    spiralBulbWireFiltered = wireFound && solidPlayerContact && !wirePlayerContact;
                    break;
                }
            }
        }
        if (spiralBulbTarget && !spiralBulbPlaced) {
            auto* body = tableField(machine, spiralBulbTarget, "mainpb");
            std::vector<HostShape> shapes;
            bodyShapes(&machine, body, shapes);
            float left = INFINITY, impactY = fieldFloat(body, &machine, "y", 0);
            for (const auto& shape : shapes) {
                if (shape.sensor) continue;
                if (shape.polygon.empty()) {
                    left = std::min(left, shape.x - shape.radius);
                    impactY = shape.y;
                } else for (const auto& point : shape.polygon) left = std::min(left, point.first);
            }
            const gmVariable position[] = {gmVariable(left - fieldFloat(playerBody, &machine, "radius", 0.5f) - 0.04f),
                                           gmVariable(impactY)};
            const gmVariable velocity[] = {gmVariable(0.02f), gmVariable(0)};
            hostKey(SDL_SCANCODE_Z, true);
            hostKey(SDL_SCANCODE_RIGHT, true);
            const bool positioned =
                !failed(callMethod(machine, gmVariable(playerBody), "setPos", position, 2, nullptr)) &&
                !failed(callMethod(machine, gmVariable(playerBody), "setVel", velocity, 2, nullptr));
            spiralBulbPlaced = positioned;
        }
        if (spiralBulbTarget && fieldFloat(spiralBulbTarget, &machine, "timeSinceLastTouch", 400) < 50)
            spiralBulbTouched = true;
        if (spiralBulbTarget && spiralBulbTouched && !spiralBulbReplayFrame) {
            auto* body = tableField(machine, spiralBulbTarget, "mainpb");
            spiralBulbImpact = std::hypot(fieldFloat(body, &machine, "vx", 0),
                fieldFloat(body, &machine, "vy", 0)) > 0.0001f;
            if (spiralBulbImpact) {
                spiralBulbReplayFrame = fixtureFrame;
                hostKey(SDL_SCANCODE_Z, false);
                for (size_t i = 0; i < std::size(bulbReplayFields); ++i)
                    spiralBulbReplayState[i] = fieldFloat(body, &machine, bulbReplayFields[i], 0);
            }
        }
        if (spiralBulbReplayFrame && !spiralBulbIndependent) {
            // Replay the same post-impact body state: neutral input, then left/right input beside the wire.
            auto* body = tableField(machine, spiralBulbTarget, "mainpb");
            const int elapsed = fixtureFrame - spiralBulbReplayFrame;
            std::array<float, std::size(bulbReplayFields)> state{};
            for (size_t i = 0; i < state.size(); ++i)
                state[i] = fieldFloat(body, &machine, bulbReplayFields[i], 0);
            if (elapsed > 0 && elapsed <= 60) spiralBulbReplayTrail.push_back(state);
            if (elapsed > 60 && elapsed <= 120) {
                const float playerVX = fieldFloat(playerBody, &machine, "vx", 0);
                spiralBulbProbeRight = spiralBulbProbeRight || (elapsed < 90 && playerVX > 0.0001f);
                spiralBulbProbeLeft = spiralBulbProbeLeft || (elapsed > 90 && playerVX < -0.0001f);
                const auto& expected = spiralBulbReplayTrail[elapsed - 61];
                for (size_t i = 0; i < 6; ++i)
                    spiralBulbReplayError = std::max(spiralBulbReplayError, std::fabs(state[i] - expected[i]));
            }
            if (elapsed == 60) {
                for (size_t i = 0; i < state.size(); ++i)
                    body->Set(&machine, bulbReplayFields[i], gmVariable(spiralBulbReplayState[i]));
                spiralBulbTarget->Set(&machine, "timeSinceLastTouch", gmVariable(400.0f));
            }
            if (elapsed == 120) {
                spiralBulbIndependent = spiralBulbReplayError < 0.0001f && spiralBulbSeparated &&
                    spiralBulbProbeRight && spiralBulbProbeLeft;
                hostKey(SDL_SCANCODE_LEFT, false);
                hostKey(SDL_SCANCODE_RIGHT, false);
                hostKey(SDL_SCANCODE_Z, false);
            } else {
                hostKey(SDL_SCANCODE_LEFT, elapsed >= 90);
                hostKey(SDL_SCANCODE_RIGHT, elapsed >= 60 && elapsed < 90);
                const float halfWire = fieldFloat(spiralBulbTarget, &machine, "wireLength", 0) * 0.5f;
                const float angle = fieldFloat(body, &machine, "ang", 0);
                const gmVariable position[] = {
                    gmVariable(fieldFloat(body, &machine, "x", 0) - std::sin(angle) * halfWire),
                    gmVariable(fieldFloat(body, &machine, "y", 0) + std::cos(angle) * halfWire)
                };
                if (failed(callMethod(machine, gmVariable(playerBody), "setPos", position, 2, nullptr)))
                    spiralBulbSeparated = false;
                gmVariable info;
                const gmVariable other(player);
                if (failed(callMethod(machine, gmVariable(tableField(machine, spiralBulbTarget, "PhysicsData")),
                                      "getCollisionInfo", &other, 1, &info)) || info.m_type != GM_TABLE ||
                    fieldFloat((gmTableObject*)GM_MOBJECT(&machine, info.m_value.m_ref), &machine, "_hit", 0) != 0)
                    spiralBulbSeparated = false;
            }
        }
        if (spiralBulbTarget && std::getenv("SS_BULB_TRACE") && fixtureFrame % 50 == 0) {
            auto* body = tableField(machine, spiralBulbTarget, "mainpb");
            std::vector<HostShape> shapes;
            bodyShapes(&machine, body, shapes);
            int pins = 0;
            auto* joints = jointRegistry(&machine);
            for (int i = 0; i < joints->Count(); ++i) {
                const gmVariable value = joints->Get(i);
                if (value.m_type != GM_TABLE) continue;
                auto* joint = (gmTableObject*)GM_MOBJECT(&machine, value.m_value.m_ref);
                const gmVariable a = joint->Get(&machine, "_a");
                if (a.m_type == GM_TABLE && a.m_value.m_ref == gmVariable(body).m_value.m_ref &&
                    fieldFloat(joint, &machine, "_ready", 0) != 0) ++pins;
            }
            std::fprintf(stderr, "bulb frame=%d pos=%.5f,%.5f vel=%.6f,%.6f ang=%.6f omega=%.6f mass=%.4f pins=%d shapes=%zu timer=%.2f player=%.5f,%.5f\n",
                fixtureFrame, fieldFloat(body, &machine, "x", 0), fieldFloat(body, &machine, "y", 0),
                fieldFloat(body, &machine, "vx", 0), fieldFloat(body, &machine, "vy", 0),
                fieldFloat(body, &machine, "ang", 0), fieldFloat(body, &machine, "rotateVel", 0),
                fieldFloat(body, &machine, "mass", 0), pins, shapes.size(),
                fieldFloat(spiralBulbTarget, &machine, "timeSinceLastTouch", 400),
                fieldFloat(playerBody, &machine, "x", 0), fieldFloat(playerBody, &machine, "y", 0));
            for (const auto& shape : shapes)
                std::fprintf(stderr, "bulb shape=%d sensor=%d category=%d mask=%d\n", shape.id, shape.sensor,
                    shapeFilter(&machine, shape, "category", 1), shapeFilter(&machine, shape, "collideWith", 65535));
        }
        return;
    }
    if (fixture == "crate") {
        stepCrate(machine, player, playerBody);
        return;
    }
    if (fixture == "lift") {
        stepLift(machine, player, playerBody);
        return;
    }
    if (fixture == "gears") {
        stepGears(machine, player, playerBody);
        return;
    }
    if (fixture == "doorsensor") {
        stepDoorSensor(machine, player, playerBody);
        return;
    }
    if (fixture == "browser" || fixture == "spiral-browser") {
        stepScreenBrowser(machine, main, playerBody);
        return;
    }
    if (fixture == "water") {
        stepWaterProbe(machine, player, playerBody);
        return;
    }
    if (fixture == "invader") {
        stepInvaders(machine, player);
        return;
    }
    if (fixture == "transpose") {
        stepTranspose(machine, main);
        return;
    }
    if (fixture == "cardlc") {
        stepCarDLC(machine, player, playerBody);
        return;
    }
    if (fixture == "selection") {
        if (fixtureFrame == 300) selected = selectionPixels();
        // Pick up and drop a placed entity with CROSS, then marquee-select backwards.
        auto* editor = tableField(machine, main, "TouchEditProcess");
        auto* cursor = editor ? tableField(machine, editor, "cursorTool") : nullptr;
        auto* cursorState = cursor ? tableField(machine, cursor, "state") : nullptr;
        if (!cursorState) return;
        gmVariable stateID(GM_NULL, 0);
        callMethod(machine, gmVariable(cursorState), "getState", nullptr, 0, &stateID);
        const int state = stateID.m_type == GM_INT ? stateID.m_value.m_int : -1;
        auto* position = tableField(machine, cursor, "position");
        if (fixtureFrame == 310 && position) {
            auto* menu = tableField(machine, main, "entityMenuProcess");
            const gmVariable type(machine.AllocStringObject("Platformer_EntityPacks_SingleCircleGround"));
            callMethod(machine, gmVariable(menu), "setActiveEntityByType", &type, 1, nullptr);
            const gmVariable at[] = {gmVariable(fieldFloat(position, &machine, "x", 0)),
                                     gmVariable(fieldFloat(position, &machine, "y", 0))};
            gmVariable entity(GM_NULL, 0);
            if (!failed(callMethod(machine, gmVariable(editor), "createEntityFromMenuSelection", at, 2, &entity)) &&
                entity.m_type == GM_TABLE) {
                auto* behavior = behaviorForEntityShell(&machine,
                    (gmTableObject*)GM_MOBJECT(&machine, entity.m_value.m_ref));
                editedID = entityFlagOwner(&machine, behavior)->Get(&machine, "_hostObjectID").m_value.m_int;
                placed = true;
            }
        }
        const int hidden = (int)fieldFloat(cursor, &machine, "HIDDEN_STATEID", -2);
        const int hovering = (int)fieldFloat(cursor, &machine, "HOVERING_STATEID", -2);
        const int stamp = (int)fieldFloat(cursor, &machine, "STAMP_STATEID", -2);
        auto underCursor = [&]() {
            gmVariable under(GM_NULL, 0);
            callMethod(machine, gmVariable(cursor), "getEntityUnder", nullptr, 0, &under);
            return under.m_type == GM_TABLE;
        };
        if (fixtureFrame >= 320 && fixtureFrame <= 326) hostKey(SDL_SCANCODE_Z, fixtureFrame < 326);
        if (fixtureFrame == 330) placed = placed && state == stamp;
        if (fixtureFrame >= 335 && fixtureFrame <= 341) hostKey(SDL_SCANCODE_ESCAPE, fixtureFrame < 341);
        if (fixtureFrame >= 350 && fixtureFrame <= 356) hostKey(SDL_SCANCODE_Z, fixtureFrame < 356);
        if (fixtureFrame == 365) moved = placed && boolMethod(machine, editor, "isSomethingSelected") && state == hidden;
        if (fixtureFrame >= 375 && fixtureFrame <= 381) hostKey(SDL_SCANCODE_Z, fixtureFrame < 381);
        if (fixtureFrame == 330 || fixtureFrame == 345 || fixtureFrame == 365 || fixtureFrame == 388)
            std::fprintf(stderr, "editor select: frame=%d state=%d (hover=%d stamp=%d hidden=%d) selected=%d under=%d\n",
                         fixtureFrame, state, hovering, stamp, hidden,
                         boolMethod(machine, editor, "isSomethingSelected"), underCursor());
        if (fixtureFrame == 388) {
            edited = moved && !boolMethod(machine, editor, "isSomethingSelected") && state == hovering && underCursor();
            startX = fieldFloat(position, &machine, "x", 0);
            selectionStartY = fieldFloat(position, &machine, "y", 0);
        }
        if (fixtureFrame >= 395 && fixtureFrame <= 435) hostKey(SDL_SCANCODE_Z, fixtureFrame < 435);
        if (fixtureFrame == 400) {
            const gmVariable target = makeVec(&machine, startX - 3, selectionStartY - 2);
            callMethod(machine, gmVariable(cursor), "setRelativePosFromAbsolute", &target, 1, nullptr);
        }
        if (fixtureFrame == 420) {
            auto* stateData = tableField(machine, cursorState, "stateData");
            const gmVariable marqueeID = cursor->Get(&machine, "MARQUEE_STATEID");
            gmTableObject* marquee = nullptr;
            if (stateData && marqueeID.m_type == GM_INT) {
                const gmVariable value = stateData->Get(marqueeID);
                if (value.m_type == GM_TABLE) marquee = (gmTableObject*)GM_MOBJECT(&machine, value.m_value.m_ref);
            }
            auto* startPoint = marquee ? tableField(machine, marquee, "startPoint") : nullptr;
            auto* aabb = marquee ? tableField(machine, marquee, "marqueeAABB") : nullptr;
            const float sx = fieldFloat(startPoint, &machine, "x", 0), sy = fieldFloat(startPoint, &machine, "y", 0);
            const float width = fieldFloat(aabb, &machine, "maxx", 0) - fieldFloat(aabb, &machine, "minx", 0);
            const float height = fieldFloat(aabb, &machine, "maxy", 0) - fieldFloat(aabb, &machine, "miny", 0);
            std::fprintf(stderr, "editor marquee: state=%d start=%g,%g expected=%g,%g size=%gx%g\n", state, sx, sy,
                         startX, selectionStartY, width, height);
            returned = marqueeID.m_type == GM_INT && state == marqueeID.m_value.m_int &&
                std::fabs(sx - startX) < 0.01f && std::fabs(sy - selectionStartY) < 0.01f &&
                width > 2.5f && height > 1.5f;
        }
        return;
    }
    if (fixture == "editor-stick" || fixture == "editor-note" || guidedEditor()) {
        auto* editor = tableField(machine, main, "TouchEditProcess");
        auto* tutorial = tableField(machine, main, "tutorialProcess");
        auto* flags = tableField(machine, main, "tutorialFlags");
        tutorialInteractive = tutorialInteractive &&
            machine.GetGlobals()->Get(&machine, "TUTORIAL_RECORD").m_type == GM_NULL &&
            fieldFloat(tutorial, &machine, "playAndRecord", 0) == 0;
        entered = editor && boolMethod(machine, player, "isWizard");
        const bool right = fieldFloat(flags, &machine, "moveWorldRight", 0) != 0;
        const bool left = fieldFloat(flags, &machine, "moveWorldLeft", 0) != 0;
        if (right && !controlFrame) {
            controlFrame = fixtureFrame;
            startX = g_camX;
            editorStartScreen = screenField(main, &machine, "currentScreenX");
            editorStartLine = (int)fieldFloat(tutorial, &machine, "currentScriptLineIndex", 0);
        }
        moved = moved || (controlFrame && g_camX > startX + 20 &&
                         screenField(main, &machine, "currentScreenX") == editorStartScreen + 1);
        editorLeftSeen = editorLeftSeen || left;
        if (left && editorLeftHoldFrames < 90) {
            ++editorLeftHoldFrames;
            editorStayedRight = editorStayedRight &&
                screenField(main, &machine, "currentScreenX") == editorStartScreen + 1 &&
                g_camX > startX + 20;
            if (editorLeftHoldFrames == 45) {
                auto* decorators = tableField(machine, tutorial, "decoratorList");
                bool promptExists = false;
                for (int i = 0; i < (int)fieldFloat(decorators, &machine, "size", 0); ++i) {
                    const gmVariable entry = decorators->Get(i);
                    if (entry.m_type != GM_TABLE) continue;
                    auto* decorator = (gmTableObject*)GM_MOBJECT(&machine, entry.m_value.m_ref);
                    const gmVariable id = decorator->Get(&machine, "id");
                    promptExists = promptExists || (id.m_type == GM_STRING &&
                        !std::strcmp(((gmStringObject*)GM_MOBJECT(&machine, id.m_value.m_ref))->GetString(),
                                     "scrollLeftPopUp"));
                }
                callMethod(machine, gmVariable(tutorial), "postDraw", nullptr, 0, nullptr);
                auto* list = tableField(machine, tutorial, "postDrawList");
                int visibleTextures = 0;
                if (list) {
                    for (const auto& triangle : drawListTriangles(drawListIndex(list))) {
                        float minX = triangle.v[0].x, maxX = minX, minY = triangle.v[0].y, maxY = minY;
                        for (const auto& vertex : triangle.v) {
                            minX = std::min(minX, vertex.x); maxX = std::max(maxX, vertex.x);
                            minY = std::min(minY, vertex.y); maxY = std::max(maxY, vertex.y);
                        }
                        visibleTextures += triangle.tex > 0 && maxX >= triangle.left && minX <= triangle.right &&
                            maxY >= triangle.bottom && minY <= triangle.top;
                    }
                }
                editorLeftPromptVisible = promptExists && visibleTextures > 0;
                std::fprintf(stderr, "editor return prompt: exists=%d visibleTextures=%d camera=%g screen=%d\n",
                             promptExists, visibleTextures, g_camX,
                             screenField(main, &machine, "currentScreenX"));
            }
        }
        returned = returned || (moved && editorLeftSeen && g_camX < startX + 1 &&
                               screenField(main, &machine, "currentScreenX") == editorStartScreen);
        sustained = returned &&
            fieldFloat(tutorial, &machine, "currentScriptLineIndex", 0) > editorStartLine;
        rightStick = !returned && right ? 1 :
            !returned && left && editorLeftHoldFrames >= 90 ? -1 : 0;
        const bool create = fieldFloat(flags, &machine, "createEntity", 0) != 0;
        noteReady = noteReady || (returned && create);
        const gmVariable procs = machine.GetGlobals()->Get(&machine, "__ss_procs");
        if (procs.m_type == GM_TABLE) {
            auto* processes = (gmTableObject*)GM_MOBJECT(&machine, procs.m_value.m_ref);
            const bool popupNow = processes->Get(&machine, "Platformer_PopupProcess").m_type == GM_TABLE;
            limitPopupSeen = limitPopupSeen || popupNow;
        }
        bool accept = (!controlFrame ||
            ((fixture == "editor-note" || guidedEditor()) && returned && !noteReady)) &&
            fixtureFrame % 90 == 40;
        if (guidedEditor() && noteReady) {
            gmVariable currentLine(GM_NULL, 0);
            callMethod(machine, gmVariable(tutorial), "getCurrentScriptLine", nullptr, 0, &currentLine);
            auto* line = currentLine.m_type == GM_TABLE ?
                (gmTableObject*)GM_MOBJECT(&machine, currentLine.m_value.m_ref) : nullptr;
            auto* target = tableField(machine, line, "targetPos");
            auto* cursor = tableField(machine, editor, "cursorTool");
            gmVariable cursorPos(GM_NULL, 0);
            callMethod(machine, gmVariable(cursor), "getPos", nullptr, 0, &cursorPos);
            float cursorX = 0, cursorY = 0;
            vecXY(&machine, cursorPos, cursorX, cursorY);
            leftStickX = leftStickY = 0;
            if (target) {
                if (!noteOutlineAligned) noteOutlineAligned = alignedNoteOutline(machine, tutorial, line);
                const float dx = fieldFloat(target, &machine, "x", 0) - cursorX;
                const float dy = fieldFloat(target, &machine, "y", 0) - cursorY;
                const float distance = std::hypot(dx, dy);
                if (distance > 0.15f) {
                    leftStickX = dx / distance;
                    leftStickY = dy / distance;
                }
                if (distance < 0.3f && fieldFloat(line, &machine, "isPosOk", 0) != 0 &&
                    fieldFloat(line, &machine, "created", 0) == 0 && fixtureFrame > notePressFrame + 3) {
                    notePressFrame = fixtureFrame;
                    accept = true;
                }
            } else if (!toolboxOpened) {
                accept = fixtureFrame % 90 == 40;
            }
            const bool menuEnabled = fieldFloat(flags, &machine, "entityMenu", 0) != 0;
            triangleDown = !toolboxOpened && menuEnabled && fixtureFrame % 90 == 40;
            hostPadButton(SDL_GAMEPAD_BUTTON_NORTH, triangleDown);
            if (boolMethod(machine, editor, "isMenuOpen")) {
                toolboxOpened = true;
                if (!toolboxOpenFrame) toolboxOpenFrame = fixtureFrame;
                accept = false;
            }
            if (fixture == "editor-manipulation" && toolboxOpened &&
                fixtureFrame > toolboxOpenFrame + 180 && !manipulationDone) {
                auto* menu = tableField(machine, main, "entityMenuProcess");
                if (!target) accept = fixtureFrame % 90 == 40;
                SDL_Scancode direction = SDL_SCANCODE_UNKNOWN;
                shoulderDown = false;
                if (boolMethod(machine, editor, "isMenuOpen")) {
                    const gmVariable page = line->Get(&machine, "targetPage");
                    const gmVariable index = line->Get(&machine, "targetIndex");
                    if (page.m_type == GM_INT)
                        shoulderDown = fieldFloat(menu, &machine, "currentPage", 0) < page.m_value.m_int &&
                            fixtureFrame % 20 == 0;
                    if (index.m_type == GM_INT) {
                        auto* pages = tableField(machine, menu, "pageData");
                        const int currentPage = (int)fieldFloat(menu, &machine, "currentPage", 0);
                        const gmVariable current = pages->Get(currentPage);
                        auto* data = (gmTableObject*)GM_MOBJECT(&machine, current.m_value.m_ref);
                        const int section = (int)fieldFloat(data, &machine, "currentSection", 0);
                        const int cell = (int)fieldFloat(data, &machine, "currentCell", 0);
                        const int wantedSection = (int)fieldFloat(line, &machine, "targetSection", 0);
                        if (section < wantedSection) direction = SDL_SCANCODE_DOWN;
                        else if (section > wantedSection) direction = SDL_SCANCODE_UP;
                        else if (cell < index.m_value.m_int) direction = SDL_SCANCODE_RIGHT;
                        else if (cell > index.m_value.m_int) direction = SDL_SCANCODE_LEFT;
                        accept = direction == SDL_SCANCODE_UNKNOWN && fixtureFrame % 20 == 0;
                    }
                } else {
                    auto* entity = tableField(machine, line, "entity");
                    auto* outline = tableField(machine, line, "outline");
                    auto* selection = tableField(machine, line, "target");
                    if (selection && fieldFloat(flags, &machine, "selectEntity", 0) != 0) {
                        accept = false;
                        if (selectionHold < 120) {
                            ++selectionHold;
                            leftStickX = leftStickY = 0;
                        } else {
                            auto* data = tableField(machine, selection, "configureData");
                            const float dx = fieldFloat(data, &machine, "posX", 0) - cursorX;
                            const float dy = fieldFloat(data, &machine, "posY", 0) - cursorY;
                            const float distance = std::hypot(dx, dy);
                            if (distance > 0.15f) {
                                leftStickX = dx / distance;
                                leftStickY = dy / distance;
                            }
                            accept = distance < 0.3f && fixtureFrame % 20 == 0;
                        }
                    } else if (entity && outline) {
                        accept = false;
                        leftStickX = leftStickY = rightStickY = 0;
                        auto* data = tableField(machine, entity, "configureData");
                        auto* wanted = tableField(machine, outline, "configureData");
                        std::vector<float> geometry;
                        for (const char* key : {"posX", "posY"})
                            geometry.push_back(fieldFloat(data, &machine, key, 0));
                        for (const char* key : {"ax", "ay", "bx", "by", "cx", "cy", "dx", "dy"})
                            geometry.push_back(fieldFloat(entity, &machine, key, 0));
                        const int index = (int)fieldFloat(tutorial, &machine, "currentScriptLineIndex", 0);
                        const bool stretch = fieldFloat(flags, &machine, "stickStretchEntity", 0) != 0;
                        const bool rotate = !stretch && fieldFloat(flags, &machine, "stickRotateEntity", 0) != 0;
                        if (gestureLine != index) {
                            gestureLine = index;
                            gestureHold = 0;
                            gestureStart = geometry;
                        }
                        if (gestureHold < 120) {
                            if (geometry != gestureStart || fieldFloat(outline, &machine, "ok", 0) != 0) {
                                std::fprintf(stderr, "tutorial gesture changed during neutral input\n");
                                tutorialInteractive = false;
                            }
                            ++gestureHold;
                            if (gestureHold == 120) {
                                if (rotate) rotateHeld = true;
                                else if (stretch) stretchHeld = true;
                                else moveHeld = true;
                            }
                        } else if (rotate) {
                            auto* entityData = tableField(machine, entity, "configureData");
                            const float current = std::atan2(fieldFloat(entityData, &machine, "ry", 0),
                                                             fieldFloat(entityData, &machine, "rx", 1));
                            const float desired = std::atan2(fieldFloat(wanted, &machine, "ry", 0),
                                                             fieldFloat(wanted, &machine, "rx", 1));
                            const float delta = std::remainder(desired - current, 6.2831853f);
                            rightStick = fieldFloat(outline, &machine, "ok", 0) == 0 ? (delta > 0 ? -0.5f : 0.5f) : 0;
                            const float side = std::hypot(geometry[4] - geometry[2], geometry[5] - geometry[3]);
                            const float startSide = std::hypot(gestureStart[4] - gestureStart[2],
                                                               gestureStart[5] - gestureStart[3]);
                            const float edge = std::atan2(geometry[5] - geometry[3], geometry[4] - geometry[2]);
                            const float startEdge = std::atan2(gestureStart[5] - gestureStart[3],
                                                               gestureStart[4] - gestureStart[2]);
                            const bool turned = std::fabs(std::remainder(edge - startEdge, 6.2831853f)) > 0.05f;
                            if (turned && std::fabs(side - startSide) < 0.01f) rotateControlled = true;
                            if (turned) {
                                std::vector<std::pair<float, float>> polygon;
                                std::vector<gmTableObject*> deps;
                                if (groundPolyUncached(machine, entity, polygon, deps) && polygon.size() == 4) {
                                    const float drawn = std::atan2(polygon[1].second - polygon[0].second,
                                                                   polygon[1].first - polygon[0].first);
                                    rotateRendered = rotateRendered ||
                                        std::fabs(std::remainder(drawn - edge, 6.2831853f)) < 0.02f;
                                }
                            }
                        } else if (stretch) {
                            const float actualWidth = std::hypot(geometry[4] - geometry[2], geometry[5] - geometry[3]);
                            const float wantedWidth = std::hypot(fieldFloat(wanted, &machine, "bx", 0) -
                                fieldFloat(wanted, &machine, "ax", 0), fieldFloat(wanted, &machine, "by", 0) -
                                fieldFloat(wanted, &machine, "ay", 0));
                            rightStickY = fieldFloat(outline, &machine, "ok", 0) == 0 ?
                                (wantedWidth > actualWidth ? 0.5f : -0.5f) : 0;
                            stretchControlled = stretchControlled || geometry != gestureStart;
                        } else {
                            const float dx = fieldFloat(wanted, &machine, "posX", 0) - geometry[0];
                            const float dy = fieldFloat(wanted, &machine, "posY", 0) - geometry[1];
                            const float distance = std::hypot(dx, dy);
                            if (distance > 0.15f) {
                                leftStickX = dx / distance;
                                leftStickY = dy / distance;
                            }
                            moveControlled = moveControlled || geometry != gestureStart;
                        }
                    } else if (!target && line && line->Get(&machine, "done").m_type == GM_INT) {
                        accept = false;
                        triangleDown = fixtureFrame % 90 == 40;
                        hostPadButton(SDL_GAMEPAD_BUTTON_NORTH, triangleDown);
                    }
                }
                for (SDL_Scancode key : {SDL_SCANCODE_LEFT, SDL_SCANCODE_RIGHT, SDL_SCANCODE_UP, SDL_SCANCODE_DOWN})
                    hostKey(key, direction == key && fixtureFrame % 20 == 0);
                hostPadButton(SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, shoulderDown);
            }
            if (toolboxOpened) {
                retailNotes = 0;
                auto* all = entityAllTable(&machine);
                for (int i = 0; all && i < all->Count(); ++i) {
                    const gmVariable entry = all->Get(i);
                    if (entry.m_type != GM_TABLE) continue;
                    auto* entity = (gmTableObject*)GM_MOBJECT(&machine, entry.m_value.m_ref);
                    const gmVariable type = entity->Get(&machine, "_hostProc");
                    retailNotes += type.m_type == GM_STRING &&
                        !std::strcmp(((gmStringObject*)GM_MOBJECT(&machine, type.m_value.m_ref))->GetString(),
                                     "Platformer_EntityPacks_HillsShortMelody") &&
                        fieldFloat(entity, &machine, "isStamp", 0) == 0 &&
                        fieldFloat(entity, &machine, "isPreview", 0) == 0;
                    snarePlaced = snarePlaced || (type.m_type == GM_STRING &&
                        !std::strcmp(((gmStringObject*)GM_MOBJECT(&machine, type.m_value.m_ref))->GetString(),
                                     "Platformer_EntityPacks_SnareLaser") &&
                        fieldFloat(entity, &machine, "isStamp", 0) == 0 &&
                        fieldFloat(entity, &machine, "isPreview", 0) == 0 &&
                        fieldFloat(entity, &machine, "isPlacing", 0) == 0);
                    dangerPlaced = dangerPlaced || (type.m_type == GM_STRING &&
                        !std::strcmp(((gmStringObject*)GM_MOBJECT(&machine, type.m_value.m_ref))->GetString(),
                                     "Platformer_EntityPacks_BrianMoverDanger") &&
                        fieldFloat(entity, &machine, "isStamp", 0) == 0 &&
                        fieldFloat(entity, &machine, "isPreview", 0) == 0 &&
                        fieldFloat(entity, &machine, "isPlacing", 0) == 0);
                }
                if (fixture == "editor-manipulation" && dangerPlaced && snarePlaced && rotateControlled)
                    manipulationDone = true;
                if (fixtureFrame == toolboxOpenFrame + 120) {
                    auto* menu = tableField(machine, main, "entityMenuProcess");
                    auto* cell = tableField(machine, menu, "selectedCell");
                    auto* list = tableField(machine, cell, "drawList");
                    auto* texture = tableField(machine, cell, "bgTexture");
                    const int handle = (int)fieldFloat(texture, &machine, "handle", 0);
                    float minX = INFINITY, maxX = -INFINITY;
                    for (const auto& triangle : drawListTriangles(drawListIndex(list)))
                        if (triangle.tex == handle)
                            for (const auto& vertex : triangle.v) {
                                minX = std::min(minX, vertex.x);
                                maxX = std::max(maxX, vertex.x);
                            }
                    toolboxLayout = maxX - minX < fieldFloat(cell, &machine, "width", 0);
                    gmVariable currentPopup(GM_NULL, 0);
                    callMethod(machine, gmVariable(tutorial), "getCurrentScriptLine", nullptr, 0, &currentPopup);
                    auto* popupLine = currentPopup.m_type == GM_TABLE ?
                        (gmTableObject*)GM_MOBJECT(&machine, currentPopup.m_value.m_ref) : nullptr;
                    auto* bubble = tableField(machine, popupLine, "bubble");
                    toolboxPopup = bubble && !failed(callMethod(machine, gmVariable(tutorial), "postDraw",
                                                                  nullptr, 0, nullptr)) &&
                        !drawListTriangles(drawListIndex(tableField(machine, tutorial, "postDrawList"))).empty();
                    std::fprintf(stderr, "editor toolbox graphics: iconWidth=%g cellWidth=%g popup=%d interactive=%d\n",
                                 maxX - minX, fieldFloat(cell, &machine, "width", 0), toolboxPopup, tutorialInteractive);
                    std::vector<uint8_t> pixels;
                    int width = 0, height = 0;
                    if (g_draw->capture(pixels, width, height)) {
                        const auto* centre = &pixels[(height / 2 * width + width / 2) * 4];
                        Colour button;
                        toolboxPopup = toolboxPopup && schemeColour("cory_blue", button) &&
                            std::abs((int)centre[0] - (int)std::lround(button.r * 255)) <= 2 &&
                            std::abs((int)centre[1] - (int)std::lround(button.g * 255)) <= 2 &&
                            std::abs((int)centre[2] - (int)std::lround(button.b * 255)) <= 2;
                    } else toolboxPopup = false;
                    captureParityFrame();
                }
            }
        }
        hostKey(SDL_SCANCODE_RETURN, accept);
        if (fixtureFrame == 1599) {
            if (fixture == "editor-note") {
                gmVariable currentLine(GM_NULL, 0);
                callMethod(machine, gmVariable(tutorial), "getCurrentScriptLine", nullptr, 0, &currentLine);
                auto* line = currentLine.m_type == GM_TABLE ?
                    (gmTableObject*)GM_MOBJECT(&machine, currentLine.m_value.m_ref) : nullptr;
                auto* texture = tableField(machine, line, "outlineTexture");
                noteOutlineAligned = alignedNoteOutline(machine, tutorial, line);
                int commonW = 0, commonH = 0, ps3W = 0, ps3H = 0;
                pngSize("Platformer/images/outlines/Platformer_EntityPacks_HillsShortMelody.png", commonW, commonH);
                pngSize("PS3_Platformer/images/outlines/Platformer_EntityPacks_HillsShortMelody.png", ps3W, ps3H);
                std::fprintf(stderr, "editor note outline: loaded=%gx%g generic=%dx%d ps3=%dx%d offset=%g,%g\n",
                             fieldFloat(texture, &machine, "w", 0), fieldFloat(texture, &machine, "h", 0),
                             commonW, commonH, ps3W, ps3H,
                             fieldFloat(tableField(machine, line, "outlineOffset"), &machine, "x", 0),
                             fieldFloat(tableField(machine, line, "outlineOffset"), &machine, "y", 0));
                auto* pool = tableField(machine, editor, "soundPreviewPool");
                const int size = (int)fieldFloat(pool, &machine, "size", 0);
                int activeBodies = 0, musicCallbacks = 0;
                notePreviewsDormant = size > 0;
                auto* pre = tableField(machine, main, "preDrawList");
                callMethod(machine, gmVariable(main), "preDraw", nullptr, 0, nullptr);
                const auto triangles = drawListTriangles(drawListIndex(pre));
                const auto marker = makeDrawList(&machine, false);
                auto* markerTable = (gmTableObject*)GM_MOBJECT(&machine, marker.m_value.m_ref);
                emitTexturedShape(&machine, markerTable, tableField(machine, editor, "largeEditGrid"), 0);
                const auto grid = drawListTriangles(drawListIndex(markerTable));
                listOf(markerTable).childOnly = true;
                const float sw = fieldFloat(machine.GetGlobals(), &machine, "SW", 0.61f);
                const int sx = screenField(main, &machine, "currentScreenX");
                const int sy = screenField(main, &machine, "currentScreenY");
                if (!grid.empty())
                    for (const auto& triangle : triangles) {
                        bool matches = true;
                        for (int v = 0; v < 3; ++v)
                            matches = matches &&
                                std::fabs(triangle.v[v].x - grid[0].v[v].x - (sx + 1) * 64 * sw) < 0.001f &&
                                std::fabs(triangle.v[v].y - grid[0].v[v].y - sy * 36 * sw) < 0.001f;
                        editorGrid = editorGrid || matches;
                    }
                gmVariable step(GM_NULL, 0);
                callMethod(machine, machine.GetGlobals()->Get(&machine, "MainSequencer"),
                           "getCurrentStep", nullptr, 0, &step);
                const float stepValue = step.m_type == GM_INT ? (float)step.m_value.m_int :
                    step.m_type == GM_FLOAT ? step.m_value.m_float : 0;
                const float headX = sx * 64 * sw + std::floor(stepValue / 2) * 4 * sw;
                for (const auto& triangle : triangles) {
                    float minX = INFINITY, maxX = -INFINITY, minY = INFINITY, maxY = -INFINITY;
                    for (const auto& vertex : triangle.v) {
                        minX = std::min(minX, vertex.x); maxX = std::max(maxX, vertex.x);
                        minY = std::min(minY, vertex.y); maxY = std::max(maxY, vertex.y);
                    }
                    editorPlayhead = editorPlayhead || (triangle.tex == 0 &&
                        std::fabs(minX - headX) < 0.001f && std::fabs(maxX - headX - 4 * sw) < 0.001f &&
                        std::fabs(minY - sy * 36 * sw) < 0.001f &&
                        std::fabs(maxY - (sy + 1) * 36 * sw) < 0.001f);
                }
                std::fprintf(stderr, "editor grid: grid=%d playhead=%d interactive=%d\n",
                             editorGrid, editorPlayhead, tutorialInteractive);
                captureParityFrame();
                for (int i = 0; i < size; ++i) {
                    const gmVariable entry = pool->Get(i);
                    auto* preview = entry.m_type == GM_TABLE ?
                        tableField(machine, (gmTableObject*)GM_MOBJECT(&machine, entry.m_value.m_ref), "entity") : nullptr;
                    if (!preview) { notePreviewsDormant = false; continue; }
                    const bool configured = preview->Get(&machine, "pbnote").m_type == GM_TABLE;
                    const bool callback = preview->Get(&machine, "onMusicTrigger").m_type == GM_FUNCTION;
                    activeBodies += configured;
                    musicCallbacks += callback;
                    notePreviewsDormant = notePreviewsDormant && !configured && !callback &&
                        !boolMethod(machine, preview, "isEnabled");
                }
                std::fprintf(stderr, "editor sound previews: count=%d configured=%d musicCallbacks=%d\n",
                             size, activeBodies, musicCallbacks);
            }
            std::fprintf(stderr, "editor stick: axis=%g camera=%g scriptCamera=%g screen=%d line=%g startLine=%d\n",
                         g_padRX, g_camX, fieldFloat(tableField(machine, editor, "camPos"), &machine, "x", 0),
                         screenField(main, &machine, "currentScreenX"),
                         fieldFloat(tutorial, &machine, "currentScriptLineIndex", 0), editorStartLine);
        }
        return;
    }
    if (fixture == "editing") {
        auto* editor = tableField(machine, main, "TouchEditProcess");
        entered = editor && boolMethod(machine, player, "isWizard");
        if (fixtureFrame == 300 && editor) {
            auto* menu = tableField(machine, main, "entityMenuProcess");
            const gmVariable type(machine.AllocStringObject("Platformer_EntityPacks_SingleCircleGround"));
            callMethod(machine, gmVariable(menu), "setActiveEntityByType", &type, 1, nullptr);
            const gmVariable position[] = {gmVariable(g_camX + 3), gmVariable(g_camY + 3)};
            gmVariable entity(GM_NULL, 0);
            if (!failed(callMethod(machine, gmVariable(editor), "createEntityFromMenuSelection",
                                   position, 2, &entity)) && entity.m_type == GM_TABLE) {
                auto* behavior = behaviorForEntityShell(&machine,
                    (gmTableObject*)GM_MOBJECT(&machine, entity.m_value.m_ref));
                editedID = entityFlagOwner(&machine, behavior)->Get(&machine, "_hostObjectID").m_value.m_int;
                auto* data = tableField(machine, behavior, "configureData");
                editedUID = (int)fieldFloat(data, &machine, "uid", 0);
                editedX = fieldFloat(data, &machine, "posX", 0);
                placed = true;
            }
        }
        if (fixtureFrame == 350 && placed) {
            callMethod(machine, gmVariable(editor), "onGroupBeginMoving", nullptr, 0, nullptr);
            const gmVariable displacement = makeVec(&machine, 1.5f, 0);
            callMethod(machine, gmVariable(editor), "onGroupMove", &displacement, 1, nullptr);
            callMethod(machine, gmVariable(editor), "onGroupFinishMoving", nullptr, 0, nullptr);
            auto* entity = entityByObjectID(&machine, editedID, false);
            edited = fieldFloat(tableField(machine, entity, "configureData"), &machine, "posX", 0) > editedX + 1;
        }
        if (fixtureFrame == 450) {
            const gmVariable wizard(0);
            callMethod(machine, gmVariable(player), "setIsWizard", &wizard, 1, nullptr);
        }
        if (fixtureFrame > 450 && fixtureFrame < 600) {
            played = played || boolMethod(machine, player, "isPlayerAndPlaying");
            hostKey(SDL_SCANCODE_RIGHT, fixtureFrame < 550);
        }
        if (fixtureFrame == 600) {
            hostKey(SDL_SCANCODE_RIGHT, false);
            const gmVariable wizard(1);
            callMethod(machine, gmVariable(player), "setIsWizard", &wizard, 1, nullptr);
        }
        if (fixtureFrame > 600) returned = returned || boolMethod(machine, player, "isWizard");
        if (fixtureFrame == 650) callMethod(machine, gmVariable(main), "saveLevel", nullptr, 0, nullptr);
        if (fixtureFrame > 750 && !saved) {
            gmVariable filename(GM_NULL, 0);
            if (!failed(callMethod(machine, gmVariable(main), "getCurrentCompressedAreaFilename", nullptr, 0, &filename)) &&
                filename.m_type == GM_STRING) {
                const std::string path = ((gmStringObject*)GM_MOBJECT(&machine, filename.m_value.m_ref))->GetString();
                const auto bytes = readSave(path);
                const auto text = bytes ? inflateSaveJson(*bytes) : std::nullopt;
                if (text) {
                    size_t at = 0;
                    const gmVariable value = parseJsonValue(&machine, *text, at);
                    if (value.m_type == GM_TABLE) {
                        auto* level = (gmTableObject*)GM_MOBJECT(&machine, value.m_value.m_ref);
                        auto* entities = tableField(machine, level, "entitiesB");
                        bool restored = false;
                        for (int i = 0; entities && i < entities->Count(); ++i) {
                            const gmVariable entry = entities->Get(i);
                            if (entry.m_type != GM_TABLE) continue;
                            auto* data = (gmTableObject*)GM_MOBJECT(&machine, entry.m_value.m_ref);
                            if ((int)fieldFloat(data, &machine, "uid", 0) == editedUID &&
                                fieldFloat(data, &machine, "posX", 0) > editedX + 1) restored = true;
                        }
                        saved = restored && g_saveResult == 0 && g_saveRequests.empty() &&
                            g_inputEnabled && savedArtifacts(machine, path, bytes->size());
                    }
                }
            }
        }
        if (saved && fixtureFrame > 1400 && !reloading) {
            const gmVariable name = main->Get(&machine, "levelName");
            const gmVariable start[] = {gmVariable(machine.AllocStringObject("Platformer_Main")), gmVariable(1)};
            gmVariable process(GM_NULL, 0);
            const gmVariable system = machine.GetGlobals()->Get(&machine, "GameSystem");
            if (!failed(callMethod(machine, system, "startNewProcessList", start, 2, &process)) &&
                process.m_type == GM_TABLE) {
                const gmVariable controller(machine.AllocStringObject("ControllerConfig"));
                callMethod(machine, system, "runProcess", &controller, 1, nullptr);
                const gmVariable config[] = {gmVariable(machine.AllocStringObject("myLevels")), name,
                                             gmVariable(machine.AllocStringObject("edit"))};
                callMethod(machine, process, "configure", config, 3, nullptr);
                const gmVariable area(0);
                callMethod(machine, process, "setFileArea", &area, 1, nullptr);
                reloading = true;
            }
            return;
        }
        if (reloading && !reloaded) {
            auto* all = committedEntityTable(&machine);
            for (int i = 0; all && i < all->Count(); ++i) {
                const gmVariable value = all->Get(i);
                if (value.m_type != GM_TABLE) continue;
                auto* entity = behaviorForEntityShell(&machine, (gmTableObject*)GM_MOBJECT(&machine, value.m_value.m_ref));
                auto* data = tableField(machine, entity, "configureData");
                if ((int)fieldFloat(data, &machine, "uid", 0) == editedUID &&
                    fieldFloat(data, &machine, "posX", 0) > editedX + 1 &&
                    boolMethod(machine, player, "isWizard")) {
                    reloaded = true;
                    hostKey(SDL_SCANCODE_RETURN, false);
                }
            }
        }
        return;
    }
    if (fixture == "editor") {
        auto* tutorial = tableField(machine, main, "tutorialProcess");
        entered = tableField(machine, main, "TouchEditProcess") && boolMethod(machine, player, "isWizard");
        if (tutorial) {
            const int scriptIndex = (int)fieldFloat(tutorial, &machine, "currentScriptLineIndex", 0);
            moved = moved || scriptIndex > 2;
        }
        hostKey(SDL_SCANCODE_RETURN, fixtureFrame % 90 == 40);
        if (entered && fixtureFrame == 500) {
            auto* editor = tableField(machine, main, "TouchEditProcess");
            auto* all = committedEntityTable(&machine);
            for (int i = 0; all && i < all->Count(); ++i) {
                auto* shell = (gmTableObject*)GM_MOBJECT(&machine, all->Get(i).m_value.m_ref);
                auto* entity = behaviorForEntityShell(&machine, shell);
                if (!entityBehaviorMatchesType(entity, &machine, "Platformer_EntityPacks_SpawnPoint")) continue;
                auto* data = tableField(machine, entity, "configureData");
                const gmVariable position = makeVec(&machine, fieldFloat(data, &machine, "posX", 0),
                                                     fieldFloat(data, &machine, "posY", 0));
                const gmVariable args[] = {gmVariable(entity), position};
                if (!failed(callMethod(machine, gmVariable(editor), "addToSelected", args, 2, nullptr))) {
                    selected = fieldFloat(shell, &machine, "_hostSelection", 0) != 0;
                    callMethod(machine, gmVariable(editor), "removeFromSelected", args, 1, nullptr);
                    selected = selected && fieldFloat(shell, &machine, "_hostSelection", 0) == 0;
                }
                break;
            }
        }
        return;
    }
    if (!targetID) {
        auto* all = committedEntityTable(&machine);
        for (int i = 0; all && i < all->Count(); ++i) {
            auto* shell = (gmTableObject*)GM_MOBJECT(&machine, all->Get(i).m_value.m_ref);
            auto* entity = behaviorForEntityShell(&machine, shell);
            auto* data = tableField(machine, entity, "configureData");
            const int wantedUID = fixture == "car" ?
                (std::getenv("SS_CAR_CHECKPOINT") ? std::atoi(std::getenv("SS_CAR_CHECKPOINT")) : 815) : 14063;
            if (data && ((fixture == "fireflies" &&
                          entityBehaviorMatchesType(entity, &machine, "Platformer_EntityPacks_GameStuff_FireflyCheckpoint")) ||
                         (fixture == "bubbles" &&
                          entityBehaviorMatchesType(entity, &machine, "Platformer_EntityPacks_Bubbles")) ||
                         (fixture != "fireflies" && fixture != "bubbles" &&
                          fieldFloat(data, &machine, "uid", 0) == wantedUID))) {
                targetID = shell->Get(&machine, "_hostObjectID").m_value.m_int;
                controllerID = fixture == "bubbles" ? targetID :
                    (int)fieldFloat(entity, &machine, "vehicleEntityID", 0);
                break;
            }
        }
    }
    auto* target = entityByObjectID(&machine, targetID, false);
    auto* controller = entityByObjectID(&machine, controllerID, false);
    if (!target || !controller) return;
    if (fixture == "bubbles") {
        auto* affecting = tableField(machine, target, "whoToBubble");
        const int playerID = entityFlagOwner(&machine, player)->Get(&machine, "_hostObjectID").m_value.m_int;
        const bool inside = affecting && affecting->Get(playerID).m_type == GM_TABLE;
        if (!entered && inside) {
            entered = true;
            controlFrame = fixtureFrame;
            startX = fieldFloat(playerBody, &machine, "y", 0);
        }
        if (!entered && !placed) {
            auto* data = tableField(machine, target, "configureData");
            if (!data || !boolMethod(machine, player, "isOkToControl")) return;
            const gmVariable pos[] = {gmVariable(fieldFloat(data, &machine, "posX", 0)),
                gmVariable(fieldFloat(data, &machine, "posY", 0) +
                           fieldFloat(target, &machine, "animBubblesHeight", 0) / 2)};
            callMethod(machine, gmVariable(playerBody), "setPos", pos, 2, nullptr);
            placed = boolMethod(machine, target, "isEnabled");
        }
        if (entered) {
            const int elapsed = fixtureFrame - controlFrame;
            if (inside) ++bubbleTouchFrames;
            sustained = bubbleTouchFrames >= 3;
            if (elapsed < 40) {
                hostKey(SDL_SCANCODE_SPACE, true);
                moved = moved || fieldFloat(playerBody, &machine, "y", 0) > startX + 0.2f;
            } else {
                hostKey(SDL_SCANCODE_SPACE, false);
                hostKey(SDL_SCANCODE_RIGHT, elapsed < 180);
                returned = returned || (!inside && boolMethod(machine, player, "isPlayerAndPlaying"));
            }
        }
        return;
    }
    if (!entered && boolMethod(machine, player, "isEntityControlled") &&
        tableField(machine, controller, "controlledPlayer") == player) {
        entered = true;
        controlFrame = fixtureFrame;
        startX = fieldFloat(tableField(machine, controller, "mainpb"), &machine, "x", 0);
    }
    if (!entered) {
        if (placed) return;
        auto* data = tableField(machine, target, "configureData");
        if (!data || !boolMethod(machine, player, "isOkToControl")) return;
        if (fixture == "fireflies") {
            // Isolate takeover from authored hazards along the movement probe.
            auto* all = committedEntityTable(&machine);
            for (int i = 0; all && i < all->Count(); ++i) {
                auto* shell = (gmTableObject*)GM_MOBJECT(&machine, all->Get(i).m_value.m_ref);
                auto* entity = behaviorForEntityShell(&machine, shell);
                if (entityBehaviorMatchesType(entity, &machine, "Platformer_EntityPacks_SpiralDangerSpiral") ||
                    entityBehaviorMatchesType(entity, &machine, "Platformer_EntityPacks_SpiralDeadlyMover")) {
                    const gmVariable disabled(0);
                    callMethod(machine, gmVariable(entity), "setIsEnabled", &disabled, 1, nullptr);
                }
            }
        }
        const gmVariable pos[] = {gmVariable(fieldFloat(data, &machine, "posX", 0)),
                                  gmVariable(fieldFloat(data, &machine, "posY", 0))};
        callMethod(machine, gmVariable(playerBody), "setPos", pos, 2, nullptr);
        placed = boolMethod(machine, target, "isEnabled") && tableField(machine, target, "mainpb");
        return;
    }
    const int settleFrames = fixture == "car" && std::getenv("SS_CAR_SETTLE_FRAMES") ?
        std::max(0, std::atoi(std::getenv("SS_CAR_SETTLE_FRAMES"))) : 0;
    const int elapsed = fixtureFrame - controlFrame - settleFrames;
    if (elapsed < 0) return;
    const int driveEnd = fixture == "car" && std::getenv("SS_CAR_DRIVE_END") ?
        std::max(21, std::atoi(std::getenv("SS_CAR_DRIVE_END"))) : 100;
    if (fixture == "car" && elapsed == 10) {
        const int errors = machine.ExecuteString(R"GM(
            global __ss_parityCarPlayerDraw=Video.createDrawList();
            GameSystem.getProcess("Platformer_Main").player.testDraw(__ss_parityCarPlayerDraw);
        )GM", nullptr, true, "car-player-parity.gm");
        const gmVariable list = machine.GetGlobals()->Get(&machine, "__ss_parityCarPlayerDraw");
        carPlayerDrawn = errors == 0 && list.m_type == GM_TABLE &&
            !drawListTriangles(drawListIndex((gmTableObject*)GM_MOBJECT(&machine, list.m_value.m_ref))).empty();
    }
    if (fixture == "car") {
#ifdef SS_BOX2D_EXPERIMENT
        if (std::getenv("SS_BOX2D_ASSERT_PERSISTENCE")) {
            auto* chassis = tableField(machine, controller, "mainpb");
            const gmVariable id = chassis ? chassis->Get(&machine, "_hostBox2DIdentity") : gmVariable(GM_NULL, 0);
            b2Body* current = id.m_type == GM_INT && g_box2dProbe ?
                g_box2dProbe->bridge.body((Box2DWorldBridge::Id)id.m_value.m_int) : nullptr;
            const uint64_t generation = g_box2dProbe ? g_box2dProbe->generation : 0;
            if (current && generation == carBoxGeneration &&
                carBoxBodyId == (Box2DWorldBridge::Id)id.m_value.m_int && carBoxBody == current)
                ++carBoxPersistentFrames;
            carBoxBody = current;
            carBoxGeneration = generation;
            carBoxBodyId = id.m_type == GM_INT ? (Box2DWorldBridge::Id)id.m_value.m_int : 0;
        }
#endif
        carBoostDown = std::getenv("SS_CAR_THRUST") && elapsed >= 20 && elapsed < driveEnd;
        hostPadButton(SDL_GAMEPAD_BUTTON_WEST, carBoostDown);
        if (carBoostDown && elapsed >= 25)
            carBoostRolling = carBoostRolling || fieldFloat(player, &machine, "stickyOn", 1) == 0;
    }
    const int carTraceEvery = std::getenv("SS_CAR_TRACE_EVERY") ?
        std::max(1, std::atoi(std::getenv("SS_CAR_TRACE_EVERY"))) : 5;
    if (fixture == "car" && std::getenv("SS_CAR_TRACE") &&
        elapsed % carTraceEvery == 0 && elapsed < driveEnd + 120) {
        auto* chassis = tableField(machine, controller, "mainpb");
        auto* left = tableField(machine, controller, "leftpb");
        auto* right = tableField(machine, controller, "rightpb");
        std::fprintf(stderr,
            "car motion frame=%d pos=(%.6f,%.6f) vel=(%.9f,%.9f) angle=%.9f angular=%.9f airborne=%.3f wheels=((%.6f,%.6f,%.9f,%.9f),(%.6f,%.6f,%.9f,%.9f)) mass=(%.6f,%.6f,%.6f) sticky=%.0f run=%.6f limits=(%.9f,%.9f)\n",
            elapsed, fieldFloat(chassis, &machine, "x", 0), fieldFloat(chassis, &machine, "y", 0),
            fieldFloat(chassis, &machine, "vx", 0), fieldFloat(chassis, &machine, "vy", 0),
            fieldFloat(chassis, &machine, "ang", 0), fieldFloat(chassis, &machine, "rotateVel", 0),
            fieldFloat(controller, &machine, "timeSinceGrounded", 0),
            fieldFloat(left, &machine, "x", 0), fieldFloat(left, &machine, "y", 0),
            fieldFloat(left, &machine, "vx", 0), fieldFloat(left, &machine, "vy", 0),
            fieldFloat(right, &machine, "x", 0), fieldFloat(right, &machine, "y", 0),
            fieldFloat(right, &machine, "vx", 0), fieldFloat(right, &machine, "vy", 0),
            fieldFloat(chassis, &machine, "mass", 0), fieldFloat(left, &machine, "mass", 0),
            fieldFloat(right, &machine, "mass", 0), fieldFloat(player, &machine, "stickyOn", 0),
            fieldFloat(player, &machine, "runPerc", 0), fieldFloat(controller, &machine, "fMaxWheelSpeed", 0),
            fieldFloat(controller, &machine, "fMaxThrustSpeed", 0));
    }
    if (fixture == "car" && std::getenv("SS_PARITY_CAPTURE")) {
        const char* every = std::getenv("SS_CAR_CAPTURE_EVERY");
        if (every) {
            const int interval = std::max(1, std::atoi(every));
            const int first = std::getenv("SS_CAR_CAPTURE_START") ?
                std::atoi(std::getenv("SS_CAR_CAPTURE_START")) : 0;
            const int last = std::getenv("SS_CAR_CAPTURE_END") ?
                std::atoi(std::getenv("SS_CAR_CAPTURE_END")) : driveEnd;
            if (elapsed >= first && elapsed <= last && (elapsed - first) % interval == 0) {
                const std::string path = std::string(std::getenv("SS_PARITY_CAPTURE")) +
                    "-" + std::to_string(elapsed) + ".png";
                captureParityFrame(path.c_str());
            }
        } else if (elapsed == std::atoi(std::getenv("SS_CAR_CAPTURE_FRAME") ?
                                         std::getenv("SS_CAR_CAPTURE_FRAME") : "100")) {
            captureParityFrame();
        }
    }
    if (elapsed < driveEnd + 20) {
        const bool stillControlled = boolMethod(machine, player, "isEntityControlled") &&
            (int)fieldFloat(player, &machine, "entityControllerEntityID", 0) == controllerID;
        if (sustained && !stillControlled && fixture == "car" && std::getenv("SS_CAR_TRACE"))
            std::fprintf(stderr, "car control lost frame=%d playerController=%d expected=%d\n", elapsed,
                         (int)fieldFloat(player, &machine, "entityControllerEntityID", 0), controllerID);
        sustained = sustained && stillControlled;
        hostKey(SDL_SCANCODE_RIGHT, elapsed >= 20 && elapsed < driveEnd);
        if (elapsed == driveEnd)
            moved = fieldFloat(tableField(machine, controller, "mainpb"), &machine, "x", 0) > startX + 0.2f;
    } else {
        hostKey(SDL_SCANCODE_RIGHT, false);
        hostKey(SDL_SCANCODE_SPACE, elapsed % 30 == 0);
        returned = returned || (!boolMethod(machine, player, "isEntityControlled") &&
            !tableField(machine, controller, "controlledPlayer") && boolMethod(machine, player, "isPlayerAndPlaying"));
    }
}
}

bool parityPollEvent(SDL_Event* event) {
    stepFixture();
    while (SDL_PollEvent(event)) {}
    if (g_scriptExceptions && !stopRequested) {
        stopRequested = true;
        event->type = SDL_EVENT_QUIT;
        return true;
    }
    if (!injectedEvents.empty()) {
        *event = injectedEvents.front();
        injectedEvents.pop_front();
        return true;
    }
    return false;
}

Sint16 parityGamepadAxis(SDL_Gamepad*, SDL_GamepadAxis axis) {
    return axis == SDL_GAMEPAD_AXIS_RIGHTX ? (Sint16)(rightStick * 32767) :
        axis == SDL_GAMEPAD_AXIS_RIGHTY ? (Sint16)(-rightStickY * 32767) :
        axis == SDL_GAMEPAD_AXIS_LEFTX ? (Sint16)(leftStickX * 32767) :
        axis == SDL_GAMEPAD_AXIS_LEFTY ? (Sint16)(-leftStickY * 32767) : 0;
}
bool parityGamepadButton(SDL_Gamepad*, SDL_GamepadButton button) {
    return (button == SDL_GAMEPAD_BUTTON_NORTH && triangleDown) ||
        (button == SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER && shoulderDown) ||
        (button == SDL_GAMEPAD_BUTTON_WEST && carBoostDown);
}
SDL_Joystick* parityGamepadJoystick(SDL_Gamepad* pad) {
    return testingMappedNeutral ? reinterpret_cast<SDL_Joystick*>(&testingMappedNeutral) : SDL_GetGamepadJoystick(pad);
}
Sint16 parityJoystickAxis(SDL_Joystick* joystick, int axis) {
    return testingMappedNeutral ? (axis == 2 ? -32768 : 0) : SDL_GetJoystickAxis(joystick, axis);
}

int main(int argc, char** argv) {
    if (argc != 2) return 1;
    fixture = argv[1];
    testingMappedNeutral = true;
    pollGamepadAxes(nullptr);
    testingMappedNeutral = false;
    if (g_padRX != 0) {
        std::fprintf(stderr, "mapped neutral stick was replaced by an unrelated raw joystick axis\n");
        return 1;
    }
    if (fixture != "car" && fixture != "ufo" && fixture != "editor" && fixture != "editor-stick" &&
        fixture != "editor-note" && fixture != "editor-toolbox" && fixture != "editor-manipulation" &&
        fixture != "editing" && fixture != "selection" && fixture != "crate" && fixture != "lift" &&
        fixture != "fireflies" && fixture != "spiral-art" && fixture != "spiral-fountain" && fixture != "spiral-bulb" && fixture != "spiral-bulb-contact" && fixture != "spiral-browser" &&
        fixture != "bubbles" && fixture != "gears" && fixture != "water" && fixture != "doorsensor" && fixture != "browser" &&
        fixture != "invader" && fixture != "cardlc" && fixture != "transpose" && fixture != "beck-expander" &&
        fixture != "craig-bottle" && fixture != "rolling" && fixture != "beck-flames" &&
        fixture != "pixeljam-cannons" && fixture != "vic4-launcher" && fixture != "vic4-cannons" && fixture != "vic3-slime" && fixture != "beck-chasebass" && fixture != "beck-people" && fixture != "title" && fixture != "results" && fixture != "editor-palette") return 1;
    char directory[] = "/tmp/soundshapes-retail-parity-XXXXXX";
    if (!mkdtemp(directory)) return 1;
    const char* level = fixture == "car" ? "carTutorial" :
        fixture == "ufo" ? "colinUFO" : (fixture == "fireflies" || fixture == "spiral-art" || fixture == "spiral-fountain" || fixture == "spiral-bulb" || fixture == "spiral-bulb-contact" || fixture == "spiral-browser") ? "beckSpiralStaircase" :
        (fixture == "bubbles" || fixture == "water") ? "colinUnderwater" : fixture == "gears" ? "colinFactory" : fixture == "invader" ? "pixeljam4" : fixture == "pixeljam-cannons" ? "pixeljam3" : (fixture == "vic4-launcher" || fixture == "vic4-cannons") ? "vic4_master" : fixture == "vic3-slime" ? "vic3" : fixture == "cardlc" ? "carDLC" : (fixture == "transpose" || fixture == "beck-expander" || fixture == "beck-flames" || fixture == "beck-chasebass") ? "beckCities" : fixture == "beck-people" ? "beckThePeople" : fixture == "craig-bottle" ? "craig1" : (fixture == "rolling" || fixture == "results" || fixture == "editor-palette") ? "campaignTutorial" :         (fixture == "crate" || fixture == "lift" || fixture == "doorsensor" || fixture == "browser") ? "craig2" :
        (fixture == "editing" || fixture == "selection") ? "default_new_level" : "editorTutorialPS3";
    if (fixture == "car" && std::getenv("SS_CAR_LEVEL")) level = std::getenv("SS_CAR_LEVEL");
    const char* mode = fixture == "editor" || fixture == "editor-stick" ||
        fixture == "editor-note" || guidedEditor() ? "editPlay" :
        (fixture == "editing" || fixture == "selection") ? "edit" : "play";
    std::vector<std::string> args = {argv[0], "--level", level, "--mode", mode,
                                     "--frames", fixture == "editor-manipulation" ? "14000" :
                                         fixture == "editor-toolbox" ? "5000" : fixture == "editing" ? "2200" : fixture == "lift" ? "3000" : fixture == "cardlc" ? "2400" : fixture == "doorsensor" ? "2000" : fixture == "gears" ? "2400" :
                                         fixture == "editor-stick" || fixture == "editor-note" ? "1600" : fixture == "spiral-fountain" ? "600" : (fixture == "spiral-bulb" || fixture == "spiral-bulb-contact") ? "450" : fixture == "rolling" ? "650" : (fixture == "beck-expander" || fixture == "craig-bottle") ? "350" : fixture == "beck-flames" ? "400" : fixture == "pixeljam-cannons" ? "1400" : fixture == "vic4-launcher" ? "500" : fixture == "vic4-cannons" ? "1000" : fixture == "vic3-slime" ? "600" : fixture == "beck-chasebass" ? "2050" : fixture == "beck-people" ? "1000" : fixture == "results" ? "1400" : fixture == "editor-palette" ? "200" : "1000",
                                     "--save-dir", directory};
    if (fixture == "car" && std::getenv("SS_CAR_LEVELS_DIR")) {
        args.push_back("--community-levels");
        args.push_back(std::getenv("SS_CAR_LEVELS_DIR"));
    }
    if (fixture == "title") {
        // Boot the real PS3 startup/menu path with a profile that has completed the tutorial.
        std::filesystem::copy_file("saves/save.json", std::string(directory) + "/save.json");
        std::filesystem::copy_file("saves/eula.json", std::string(directory) + "/eula.json");
        args = {argv[0], "--frames", "1320", "--save-dir", directory};
    }
    if (const char* display = std::getenv("SS_PARITY_DISPLAY")) {
        args.push_back("--display");
        args.push_back(display);
    }
    if (std::getenv("SS_FIXTURE_PROFILE")) args.push_back("--profile");
    std::vector<char*> pointers;
    for (auto& arg : args) pointers.push_back(arg.data());
    const int result = soundshapes_host_entry((int)pointers.size(), pointers.data());
    std::fprintf(stderr, "retail parity %s: entered=%d sustained=%d moved=%d returned=%d selected=%d placed=%d edited=%d played=%d saved=%d reloaded=%d exceptions=%d\n",
                 fixture.c_str(), entered, sustained, moved, returned, selected, placed, edited, played, saved, reloaded, g_scriptExceptions);
    if (fixture == "car")
        std::fprintf(stderr, "car player: drawn=%d boostRolling=%d\n", carPlayerDrawn, carBoostRolling);
#ifdef SS_BOX2D_EXPERIMENT
    if (fixture == "car" && std::getenv("SS_BOX2D_ASSERT_PERSISTENCE")) {
        std::fprintf(stderr, "car persistent Box2D frames=%d\n", carBoxPersistentFrames);
        if (carBoxPersistentFrames < 2) return 1;
    }
#endif
    std::filesystem::remove_all(directory);
    if (fixture == "results") return result || g_scriptExceptions;
    if (fixture == "editor-palette") return result || g_scriptExceptions || paletteThumbnails != 3;
    if (fixture == "title") return result || g_scriptExceptions || !titleShopVisible || titleTabPixels != 0 || !titleIconTokens;
    if (fixture == "editor-note") {
        std::fprintf(stderr, "editor note preview: ready=%d limitPopup=%d previewsDormant=%d\n",
                     noteReady, limitPopupSeen, notePreviewsDormant);
        return result || g_scriptExceptions || !entered || !moved || !returned || !noteReady ||
            !tutorialInteractive || !editorGrid || !editorPlayhead ||
            limitPopupSeen || !notePreviewsDormant || !editorLeftPromptVisible || !editorStayedRight || !noteOutlineAligned;
    }
    if (fixture == "editor-manipulation") {
        std::fprintf(stderr, "editor gestures: moved=%d stretched=%d moveNeutral=%d stretchNeutral=%d rotateNeutral=%d rotated=%d rotateDrawn=%d danger=%d limitPopup=%d done=%d\n",
                     moveControlled, stretchControlled, moveHeld, stretchHeld, rotateHeld, rotateControlled,
                     rotateRendered, dangerPlaced, limitPopupSeen, manipulationDone);
        std::fprintf(stderr, "editor snare: placed=%d\n", snarePlaced);
        return result || g_scriptExceptions || !tutorialInteractive || !moveControlled || !stretchControlled ||
            !moveHeld || !stretchHeld || !rotateHeld || !rotateControlled || !rotateRendered || limitPopupSeen ||
            selectionHold != 120 || !manipulationDone || !toolboxLayout || !toolboxPopup;
    }
    if (fixture == "editor-toolbox") {
        std::fprintf(stderr, "editor toolbox: notes=%d opened=%d held=%d outlineAligned=%d\n",
                     retailNotes, toolboxOpened, fixtureFrame - toolboxOpenFrame, noteOutlineAligned);
        return result || g_scriptExceptions || !editorLeftPromptVisible || !editorStayedRight ||
            !noteOutlineAligned || !toolboxOpened || retailNotes != 4 || fixtureFrame - toolboxOpenFrame < 300 ||
            !tutorialInteractive || !toolboxLayout || !toolboxPopup;
    }
    if (fixture == "lift") {
        std::fprintf(stderr, "craig2 lift: wakes=%d farthest=%.3f guardFell=%d returnedHome=%d\n", liftWakes, liftFarthest,
                     liftGuardFell, liftReturned);
        return result || g_scriptExceptions || !liftGuardFell || !liftReturned || liftWakes != 1;
    }
    if (fixture == "gears") {
        std::vector<double> sorted = gearFrameMS;
        std::sort(sorted.begin(), sorted.end());
        const double median = sorted.empty() ? 0 : sorted[sorted.size() / 2];
        const double worst = sorted.empty() ? 0 : sorted.back();
        std::fprintf(stderr, "colinFactory gears: frames=%zu median=%.2fms max=%.2fms paletted=%d/%d\n", sorted.size(), median, worst,
                     gearsPaletted, gearsChecked);
        return result || g_scriptExceptions || !entered || sorted.size() < 1500 || median > 20.0 ||
            !gearsChecked || gearsPaletted != gearsChecked;
    }
    if (fixture == "browser" || fixture == "spiral-browser") {
        std::fprintf(stderr, "screen browser: entered=%d moved=%d frozen=%d screenshot=%d restored=%d\n", browserEntered,
                     browserMoved, browserFrozen, browserShot, browserRestored);
        if (fixture == "spiral-browser")
            std::fprintf(stderr, "spiral second-screen ground: visible=%d/%d bodiesPreserved=%d\n",
                browserGroundVisible, browserGroundCount, browserGroundBodiesPreserved);
        return result || g_scriptExceptions || !browserEntered || !browserMoved || !browserFrozen || !browserShot ||
            !browserRestored || (fixture == "spiral-browser" &&
                (browserGroundCount != 32 || browserGroundVisible != browserGroundCount || !browserGroundBodiesPreserved));
    }
    if (fixture == "doorsensor") {
        std::fprintf(stderr, "craig2 door sensor: spawned=%d controlled=%d opened=%d\n", entered, doorBoulderControlled, doorOpened);
        return result || g_scriptExceptions || !entered || !doorBoulderControlled || !doorOpened;
    }
    if (fixture == "cardlc") {
        std::vector<double> sorted = carFrameMS;
        std::sort(sorted.begin(), sorted.end());
        const double median = sorted.empty() ? 0 : sorted[sorted.size() / 2];
        const double p99 = sorted.empty() ? 0 : sorted[sorted.size() * 99 / 100];
        std::fprintf(stderr, "carDLC: entered=%d flagged=%zu median=%.2fms p99=%.2fms max=%.2fms\n", entered, carFlagged.size(),
                     median, p99, sorted.empty() ? 0 : sorted.back());
        return result || g_scriptExceptions || !entered || carFlagged.size() < 2;
    }
    if (fixture == "transpose") {
        std::fprintf(stderr, "beckCities transpose: frames=%d wrong=%d scriptReset=%d\n", transposeFrames, transposeWrong, transposeScriptReset);
        return result || g_scriptExceptions || transposeFrames < 300 || transposeWrong || !transposeScriptReset;
    }
    if (fixture == "beck-expander") {
        return result || g_scriptExceptions || !expanderDrawChecked || !expanderLayers ||
            !expanderUntinted || !expanderIndexed;
    }
    if (fixture == "craig-bottle") {
        std::fprintf(stderr, "Craig bottle: checked=%d visible=%d\n", craigBottleChecked, craigBottleVisible);
        return result || g_scriptExceptions || !craigBottleChecked || !craigBottleVisible;
    }
    if (fixture == "spiral-art") {
        std::fprintf(stderr, "beckSpiralStaircase art: checked=%d wood=%d/%d visible=%d submitted=%d ground=%d boxes=%d/%d visible=%d submitted=%d ground=%d retailGround=%d/%d composited=%d/%d/%d/%d captured=%d\n",
                     spiralArtworkChecked, spiralWoodArtwork, !spiralWoodHasNativeFill,
                     spiralWoodVisible, spiralWoodSubmitted, spiralWoodGroundFlag,
                     spiralBoxArtwork, !spiralBoxHasNativeFill, spiralBoxVisible, spiralBoxSubmitted,
                     spiralBoxGroundFlag, spiralRetailGroundFound, spiralRetailGroundDrawn,
                     spiralCompositingChecked, spiralWoodComposited, spiralBoxComposited, spiralFireComposited,
                     spiralArtworkCaptured);
        return result || g_scriptExceptions || !spiralArtworkChecked || !spiralWoodArtwork ||
            spiralWoodHasNativeFill || !spiralBoxArtwork || spiralBoxHasNativeFill ||
            !spiralWoodVisible || !spiralBoxVisible || !spiralWoodSubmitted || !spiralBoxSubmitted ||
            spiralWoodGroundFlag || spiralBoxGroundFlag || !spiralRetailGroundFound || !spiralRetailGroundDrawn ||
            !spiralCompositingChecked || !spiralWoodComposited || !spiralBoxComposited || !spiralFireComposited;
    }
    if (fixture == "spiral-fountain") {
        std::fprintf(stderr, "beckSpiralStaircase fountain: placed=%d contact=%d owner=%d anchor=%d separated=%d lookup=%d survived=%d\n",
                     placed, spiralFountainContact, spiralFountainOwner, spiralFountainAnchor, spiralFountainSeparated,
                     spiralFountainSeparatedLookup, spiralFountainSurvived);
        return result || g_scriptExceptions || !placed || !spiralFountainContact || !spiralFountainOwner ||
            !spiralFountainAnchor || !spiralFountainSeparated || !spiralFountainSeparatedLookup ||
            !spiralFountainSurvived;
    }
    if (fixture == "beck-flames") {
        std::fprintf(stderr, "beckCities flames: captured=%d smokestack active=%d drift=%.4f\n", flamesCaptured,
                     smokestackChecks, smokestackDrift);
        return result || g_scriptExceptions || !flamesCaptured || !smokestackChecks ||
            smokestackDrift < 0 || smokestackDrift > 0.001f;
    }
    if (fixture == "beck-people") {
        std::fprintf(stderr, "beckThePeople pill: topMin=%.3f underMin=%.3f bgShapes=%d textured=%d\n",
                     peopleTopMin, peopleUnderMin, peopleShapes, peopleShapesTextured);
        // Pill top is y 7.32 and bottom 5.37 at x -25; the player radius is 0.49.
        return result || g_scriptExceptions || peopleTopMin < 7.7f || peopleTopMin > 7.9f ||
            peopleUnderMin < 4.7f || peopleUnderMin > 5.0f || peopleShapes < 6 || peopleShapesTextured != peopleShapes;
    }
    if (fixture == "beck-chasebass") {
        std::fprintf(stderr, "beckCities chase bass: patrolling=%d of 2\n", bassPatrols);
        return result || g_scriptExceptions || bassPatrols != 2;
    }
    if (fixture == "vic3-slime") {
        std::fprintf(stderr, "vic3 SlimeEyes: excitedFrames=%d minSquishedScale=%.3f,%.3f\n",
                     slimeExcitedFrames, slimeMinScaleX, slimeMinScaleY);
        return result || g_scriptExceptions || slimeExcitedFrames < 1 ||
            slimeMinScaleX < 0.5f || slimeMinScaleY < 0.5f;
    }
    if (fixture == "vic4-cannons") {
        bool ok = vic4CannonReclaims.size() == 4;
        for (const auto& [uid, stats] : vic4CannonReclaims) {
            std::fprintf(stderr, "vic4_master cannon %d: reclaims=%d shortestTravel=%.3f\n", uid, stats.first, stats.second);
            // Cannon 2910's bullets used to explode against its mount within a unit.
            ok = ok && stats.first >= 1 && stats.second >= 10;
        }
        return result || g_scriptExceptions || !ok;
    }
    if (fixture == "vic4-launcher") {
        std::fprintf(stderr, "vic4_master launcher: launches=%d reclaims=%d travel=%.3f drift=%.3f\n",
                     launcherLaunches, launcherReclaims, launcherTravel, launcherDrift);
        // Bullets used to explode on their own mount after under one unit of travel.
        return result || g_scriptExceptions || launcherLaunches < 2 || launcherReclaims < 1 ||
            launcherTravel < 15 || launcherDrift > 0.25f;
    }
    if (fixture == "pixeljam-cannons") {
        std::fprintf(stderr, "pixeljam3 cannons: cannons=%d created=%d maxLive=%d reclaims=%d explosions=%d "
                     "liveAway=%d liveAfterReturn=%d frames=%d\n", cannonCount, cannonBulletsCreated, cannonMaxLive,
                     cannonReclaims, cannonExplosions, cannonLiveAway, cannonLiveAfterReturn, cannonFrames);
        // Sensor bullets explode on ground and are reclaimed rather than accumulating in flight.
        return result || g_scriptExceptions || cannonCount < 5 || cannonReclaims < cannonCount || cannonExplosions < 1 ||
            cannonMaxLive > cannonCount * 3 || cannonLiveAway != 0 || cannonLiveAfterReturn < 1;
    }
    if (fixture == "rolling") {
        std::fprintf(stderr, "campaignTutorial rolling seam: placed=%d before=%.6f after=%.6f frames=%d\n",
                     rollPlaced, rollBeforeSeam, rollAfterSeam, rollAfterFrames);
        return result || g_scriptExceptions || !rollPlaced || rollBeforeSeam < 0.011f ||
            rollAfterFrames < 10 || rollAfterSeam < 0.97f * rollBeforeSeam;
    }
    if (fixture == "spiral-bulb-contact") {
        std::fprintf(stderr, "middle bulb sustained: placed=%d touched=%d right=%d contactFrames=%d turned=%d returned=%d restX=%.5f minX=%.5f maxAngle=%.6f\n",
            spiralBulbPlaced, spiralBulbTouched, bulbContactRight, bulbContactFrames, bulbContactTurned, bulbContactReturned,
            bulbContactRestX, bulbContactMinX, bulbContactMaxAngle);
        return result || g_scriptExceptions || !spiralBulbPlaced || !spiralBulbTouched ||
            (!std::getenv("SS_BULB_CONTACT_NEUTRAL") && !bulbContactRight) ||
            bulbContactFrames < 150 || !bulbContactTurned || !bulbContactReturned;
    }
    if (fixture == "spiral-bulb") {
        std::fprintf(stderr, "beckSpiralStaircase bulb: placed=%d touched=%d wireFiltered=%d impact=%d separated=%d inputRight=%d inputLeft=%d independent=%d replayError=%.7f target=%s\n",
                     spiralBulbPlaced, spiralBulbTouched, spiralBulbWireFiltered, spiralBulbImpact,
                     spiralBulbSeparated, spiralBulbProbeRight, spiralBulbProbeLeft,
                     spiralBulbIndependent, spiralBulbReplayError,
                     spiralBulbTargetType.empty() ? "none" : spiralBulbTargetType.c_str());
        return result || g_scriptExceptions || !spiralBulbPlaced ||
            !spiralBulbTouched || !spiralBulbWireFiltered || !spiralBulbImpact || !spiralBulbIndependent;
    }
    if (fixture == "invader") {
        std::fprintf(stderr, "pixeljam4 invaders: count=%zu travel=%.3f drift=%.3f\n", invaders.size(), invaderTravel, invaderDrift);
        return result || g_scriptExceptions || !entered || invaderTravel < 1.0f || invaderDrift > 0.25f;
    }
    if (fixture == "water") {
        std::fprintf(stderr, "colinUnderwater water: quicksandFrames=%d surfaceY=%.3f lowestY=%.3f\n",
                     waterQuicksandFrames, waterSurfaceY, waterLowestY);
        return result || g_scriptExceptions || !waterPlaced || waterQuicksandFrames < 60 || waterLowestY > waterSurfaceY - 1.0f;
    }
    if (fixture == "crate") {
        std::fprintf(stderr, "crate drop: spawned=%d asleep=%d minX=%.3f controllerWoke=%d reachedController=%d liftMoved=%d\n",
                     entered, crateAsleepAtSpawn, crateMinX, crateWoke, crateLanded, liftMoved);
        return result || g_scriptExceptions || !entered || !crateAsleepAtSpawn || !crateWoke || !crateLanded || !liftMoved;
    }
    if (fixture == "selection") {
        std::fprintf(stderr, "editor selection: pixels=%d placed=%d pickedUp=%d dropped=%d marquee=%d\n",
                     selected, placed, moved, edited, returned);
        return result || g_scriptExceptions || !selected || !moved || !edited || !returned;
    }
    if (fixture == "editor-stick")
        return result || g_scriptExceptions || !entered || !moved || !returned ||
            !editorLeftPromptVisible || !editorStayedRight;
    if (fixture == "editing") return result || g_scriptExceptions || !entered || !placed || !edited || !played || !returned || !saved || !reloaded;
    return result || g_scriptExceptions || !entered || !moved ||
        (fixture == "car" && (!carPlayerDrawn || (std::getenv("SS_CAR_THRUST") && !carBoostRolling))) ||
        (fixture == "editor" && !selected) ||
        (fixture != "editor" && (!sustained || !returned));
}
