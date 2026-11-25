#define main soundshapes_host_entry
#include "../src/gm_run.cpp"
#undef main

bool editorShapeContract() {
    gmMachine machine;
    machine.RegisterLibraryFunction("line", gm_drawThickLine);
    machine.RegisterLibraryFunction("rect", gm_drawFilledRect);
    machine.RegisterLibraryFunction("centered", gm_drawFilledRectCentered);
    if (machine.ExecuteString(R"GM(
        global lineShape=line(0,0,3,4,7,2);
        global linePoints=lineShape.points;
        global lineFirst=linePoints[0];
        global editorShapeOK=
            lineShape.getNumVertices()==4 &&
            lineFirst.x>0.799 && lineFirst.x<0.801 &&
            lineFirst.y>-0.601 && lineFirst.y<-0.599 &&
            lineFirst.z==7;
        line(lineShape, {x=2,y=3}, {x=2,y=7}, 8, 2);
        if (lineShape.points!=linePoints || lineShape.points[0]!=lineFirst ||
            lineFirst.x!=3 || lineFirst.y!=3 || lineFirst.z!=8) { editorShapeOK=0; }
        global rectangle=rect(-2,-1,2,1,9);
        global rectanglePoints=rectangle.points;
        rect(rectangle,0,0,4,2,10);
        if (rectangle.points!=rectanglePoints || rectangle.getNumVertices()!=4 ||
            rectanglePoints[2].x!=4 || rectanglePoints[2].y!=2 ||
            rectanglePoints[2].z!=10) { editorShapeOK=0; }
        global flatRectangle=rect(-1,-2,1,2);
        if (flatRectangle.points[2].z!=0) { editorShapeOK=0; }
        global centerShape=centered(3,4,5,8,6);
        if (centerShape.points[0].x!=-1 || centerShape.points[0].y!=1 ||
            centerShape.points[2].x!=7 || centerShape.points[2].y!=7 ||
            centerShape.points[2].z!=5) { editorShapeOK=0; }
    )GM") != 0) return false;
    return fieldFloat(machine.GetGlobals(), &machine, "editorShapeOK", 0) == 1;
}

bool editorSelectionContract() {
    gmMachine machine;
    registerSelectionBindings(machine);
    rememberColour("edit_selected", {0, 0, 1, 1});
    rememberColour("screenClear", {1, 1, 1, 1});
    if (machine.ExecuteString(R"GM(
        global selectionShell={};
        global selectionBehavior={Entity=selectionShell};
        selectionShell._hostBehavior=selectionBehavior;
        GAME_SetIsUsingSelectionFragmentProgram(true,selectionBehavior);
        GAME_SetIsSelectionPulseEnabled(true);
        GAME_SetSelectionPulseRate(700);
    )GM") != 0) return false;
    const gmVariable value = machine.GetGlobals()->Get(&machine, "selectionBehavior");
    auto* entity = (gmTableObject*)GM_MOBJECT(&machine, value.m_value.m_ref);
    const auto initial = entitySelection(machine, entity);
    if (!initial.enabled || std::abs(initial.pulse - 0.35f) > 0.0001f || initial.b != 1) return false;
    stepSelection(machine, 175);
    if (std::abs(entitySelection(machine, entity).pulse - 0.175f) > 0.0001f) return false;
    stepSelection(machine, 175);
    if (std::abs(entitySelection(machine, entity).pulse) > 0.0001f) return false;
    if (machine.ExecuteString("GAME_SetIsSelectionPulseEnabled(false);") != 0) return false;
    stepSelection(machine, 175);
    const auto paused = entitySelection(machine, entity);
    if (paused.pulse != 0.5f || paused.r != 1) return false;
    if (machine.ExecuteString("GAME_SetIsSelectionPulseEnabled(true);") != 0) return false;
    stepSelection(machine, 175);
    if (std::abs(entitySelection(machine, entity).pulse - 0.175f) > 0.0001f) return false;
    auto lists = std::move(g_drawLists);
    g_drawLists.resize(3);
    dlist(1).tris.emplace_back();
    dlist(0).calls.push_back({1});
    dlist(2).calls.push_back({1});
    dlist(0).selection = entitySelection(machine, entity);
    const auto selected = drawListTriangles(0);
    const auto ordinary = drawListTriangles(2);
    const bool isolated = selected.size() == 1 && selected[0].selection.enabled &&
        ordinary.size() == 1 && !ordinary[0].selection.enabled &&
        !dlist(1).tris[0].selection.enabled && dlist(1).tris[0].v[0].a == 1;
    g_drawLists = std::move(lists);
    if (!isolated) return false;
    if (machine.ExecuteString("GAME_SetIsUsingSelectionFragmentProgram(false,selectionShell);") != 0) return false;
    return !entitySelection(machine, entity).enabled;
}

bool groundMembershipContract(gmMachine& machine) {
    auto lists = std::move(g_drawLists);
    g_drawLists = {};
    Draw recorder;
    Draw* previousDraw = g_draw;
    g_draw = &recorder;
    const gmVariable previousAll = machine.GetGlobals()->Get(&machine, "__ss_all");
    const float previousX = g_camX, previousY = g_camY;
    g_camX = g_camY = 0;
    bool ok = machine.ExecuteString(R"GM(
        global groundContractShell = {};
        global groundContractBehavior = {
            Entity = groundContractShell,
            _hostProc = "Platformer_EntityPacks_GroundResizeNoRotate",
            configureData = { posX = 0, posY = 0, w = 4, h = 2 },
            isGround = function() { return 1; }
        };
        groundContractShell._hostBehavior = groundContractBehavior;
        global groundContractProp = {
            _hostProc = "Platformer_EntityPacks_GroundResizeNoRotate",
            configureData = { posX = 0, posY = 0, w = 4, h = 2 },
            isGround = function() { return 0; }
        };
    )GM") == 0;
    auto table = [&](const char* name) {
        const gmVariable value = machine.GetGlobals()->Get(&machine, name);
        return value.m_type == GM_TABLE ? (gmTableObject*)GM_MOBJECT(&machine, value.m_value.m_ref) : nullptr;
    };
    auto* shell = table("groundContractShell");
    auto* behavior = table("groundContractBehavior");
    auto* prop = table("groundContractProp");
    auto* nativeOnly = machine.AllocTableObject();
    machine.GetGlobals()->Set(&machine, "groundContractNative", gmVariable(nativeOnly));
    bindMethod(&machine, nativeOnly, "isGround", gm_entityIsGround);
    if (shell) bindMethod(&machine, shell, "isGround", gm_entityIsGround);
    bool member = false;
    ok = ok && shell && behavior && prop &&
        callEntityGroundMethod(machine, shell, member) == gmThread::KILLED && member &&
        callEntityGroundMethod(machine, behavior, member) == gmThread::KILLED && member &&
        callEntityGroundMethod(machine, prop, member) == gmThread::KILLED && !member &&
        callEntityGroundMethod(machine, nativeOnly, member) == gmThread::KILLED && !member;
    gmVariable wrapped(GM_NULL, 0);
    ok = ok && !failed(callMethod(machine, gmVariable(shell), "isGround", nullptr, 0, &wrapped)) &&
        wrapped.m_type == GM_INT && wrapped.m_value.m_int == 1;
    auto* all = machine.AllocTableObject();
    machine.GetGlobals()->Set(&machine, "__ss_all", gmVariable(all));
    if (behavior) all->Set(&machine, 0, gmVariable(behavior));
    drawLevelGrounds(machine);
    ok = ok && !dlist(0).tris.empty();
    dlist(0).tris.clear();
    if (prop) all->Set(&machine, 0, gmVariable(prop));
    drawLevelGrounds(machine);
    ok = ok && dlist(0).tris.empty();
    g_groundPolyCache.clear();
    machine.GetGlobals()->Set(&machine, "__ss_all", previousAll);
    g_camX = previousX;
    g_camY = previousY;
    g_draw = previousDraw;
    g_drawLists = std::move(lists);
    if (!ok) std::fprintf(stderr, "Ground membership and rendering contract failed\n");
    return ok;
}

bool groundLayerContract(gmMachine& machine) {
    auto lists = std::move(g_drawLists);
    auto groundCache = std::move(g_groundPolyCache);
    const auto colours = g_colours;
    const auto colourNames = g_colourNames;
    const auto colourIds = g_colourIds;
    const int colourScheme = g_colourScheme;
    const gmVariable previousAll = machine.GetGlobals()->Get(&machine, "__ss_all");
    const gmVariable previousGroundZ = machine.GetGlobals()->Get(&machine, "GROUND_Z");
    const gmVariable previousFireZ = machine.GetGlobals()->Get(&machine, "FIREGROUND_Z");
    const gmVariable previousConversion = machine.GetGlobals()->Get(&machine, "BACK_CONVERSION");
    const float cameraX = g_camX, cameraY = g_camY, cameraZ = g_camZ, viewScale = g_viewScale;
    const bool aspect = g_aspectView;
    Draw recorder;
    Draw* previousDraw = g_draw;
    g_draw = &recorder;
    g_drawLists = {};
    g_groundPolyCache.clear();
    g_camX = g_camY = g_camZ = 0;
    g_viewScale = 1;
    g_aspectView = false;
    g_colourScheme = 0;
    rememberColour("danger_fill", {1, 0, 0, 1});
    rememberColour("danger_out", {1, 1, 0, 1});
    rememberColour("ground_fill", {0, 0, 1, 1});
    rememberColour("ground_noClimb_fill", {1, 0, 1, 1});
    machine.GetGlobals()->Set(&machine, "GROUND_Z", gmVariable(-10.0f));
    machine.GetGlobals()->Set(&machine, "FIREGROUND_Z", gmVariable(-13.0f));
    machine.GetGlobals()->Set(&machine, "BACK_CONVERSION", gmVariable(0.01f));
    bool ok = machine.ExecuteString(R"GM(
        global groundLayerFire1={_hostProc="Platformer_EntityPacks_GroundResizeNoRotate",
            configureData={posX=-2,posY=0,w=8,h=6,style=2},isGround=function(){return 1;}};
        global groundLayerFire2={_hostProc="Platformer_EntityPacks_GroundResizeNoRotate",
            configureData={posX=2,posY=0,w=8,h=6,style=2},isGround=function(){return 1;}};
        global groundLayerNormal={_hostProc="Platformer_EntityPacks_GroundResizeNoRotate",
            configureData={posX=-9,posY=0,w=4,h=6,style=0},isGround=function(){return 1;}};
        global groundLayerNoClimb={_hostProc="Platformer_EntityPacks_GroundResizeNoRotate",
            configureData={posX=9,posY=0,w=4,h=6,style=1},isGround=function(){return 1;}};
        global groundLayerBackdrop={_hostProc="Platformer_EntityPacks_GroundResizeNoRotate",
            configureData={posX=-9,posY=0,w=6,h=6,style=1},isGround=function(){return 1;}};
        global groundLayerDanger={_hostProc="Platformer_EntityPacks_GroundResizeNoRotate",
            configureData={posX=-9,posY=0,w=6,h=6,style=3},isGround=function(){return 1;}};
        global groundLayerDangerFire={_hostProc="Platformer_EntityPacks_GroundResizeNoRotate",
            configureData={posX=2,posY=0,w=8,h=6,style=3},isGround=function(){return 1;}};
    )GM") == 0;
    auto* all = machine.AllocTableObject();
    machine.GetGlobals()->Set(&machine, "__ss_all", gmVariable(all));
    const char* names[] = {"groundLayerFire1", "groundLayerFire2", "groundLayerNormal", "groundLayerNoClimb",
                           "groundLayerBackdrop", "groundLayerDanger", "groundLayerDangerFire"};
    for (int i = 0; i < 7; ++i) all->Set(&machine, i, machine.GetGlobals()->Get(&machine, names[i]));
    drawLevelGrounds(machine);

    bool sawFire = false, sawNormal = false, sawNoClimb = false, sawOutline = false;
    for (size_t i = 0; i < dlist(0).tris.size(); ++i) {
        const auto& tri = dlist(0).tris[i];
        const auto& colour = tri.v[0];
        if (colour.r == 1 && colour.g == 0 && colour.b == 0) {
            sawFire = true;
            ok = ok && tri.z < -10.03f;
        } else if (colour.r == 1 && colour.g == 1 && colour.b == 0) {
            sawOutline = true;
            ok = ok && tri.z < -10.03f;
        } else if (colour.r == 0 && colour.g == 0 && colour.b == 1) {
            sawNormal = true;
            ok = ok && tri.z > -10.03f;
        } else if (colour.r == 1 && colour.g == 0 && colour.b == 1) {
            sawNoClimb = true;
            ok = ok && tri.z > -10.03f;
        }
    }
    ok = ok && sawFire && sawNormal && sawNoClimb && sawOutline;

    if (std::getenv("SS_CONTRACT_GL")) {
        SDL_Init(SDL_INIT_VIDEO);
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 3);
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
        SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 24);
        SDL_Window* window = SDL_CreateWindow("Ground layer contract", 1280, 720, SDL_WINDOW_OPENGL | SDL_WINDOW_HIDDEN);
        Draw draw;
        const bool ready = window && draw.init(window);
        ok = ok && ready;
        if (ready) {
            g_draw = &draw;
            auto* sprite = machine.AllocTableObject();
            sprite->Set(&machine, "_hostListIdx", gmVariable(1));
            DlState& state = listOf(sprite);
            state.colors.back() = {0, 1, 0, 1};
            state.mats.back().tz = -10.03f;
            markColourSet(state);
            for (float x : {-9.0f, -4.0f, 9.0f}) {
                emitTri(sprite, x - 0.5f, -0.5f, x + 0.5f, -0.5f, x + 0.5f, 0.5f);
                emitTri(sprite, x - 0.5f, -0.5f, x + 0.5f, 0.5f, x - 0.5f, 0.5f);
            }
            float left, right, bottom, top;
            viewRect(left, right, bottom, top);
            draw.addClear(0, 0, 0, 1);
            flushDeferredDrawLists();
            std::vector<uint8_t> pixels;
            draw.flush(1280, 720, left, right, bottom, top, &pixels, false);
            auto pixel = [&](float x) {
                const int col = (int)((x - left) * 1280 / (right - left));
                const size_t index = ((size_t)360 * 1280 + col) * 4;
                return pixels.size() == 1280 * 720 * 4
                    ? std::array<int, 3>{pixels[index], pixels[index + 1], pixels[index + 2]}
                    : std::array<int, 3>{-1, -1, -1};
            };
            const auto green = std::array<int, 3>{0, 255, 0};
            const auto blue = std::array<int, 3>{0, 0, 255};
            const auto purple = std::array<int, 3>{255, 0, 255};
            const auto red = std::array<int, 3>{255, 0, 0};
            const auto yellow = std::array<int, 3>{255, 255, 0};
            ok = ok && pixel(-4) == green && pixel(-9) == blue && pixel(9) == purple &&
                pixel(-1.97f) == red && pixel(-5.97f) == yellow;
            draw.shutdown();
        }
        if (window) SDL_DestroyWindow(window);
        SDL_Quit();
    }
    machine.GetGlobals()->Set(&machine, "__ss_all", previousAll);
    machine.GetGlobals()->Set(&machine, "GROUND_Z", previousGroundZ);
    machine.GetGlobals()->Set(&machine, "FIREGROUND_Z", previousFireZ);
    machine.GetGlobals()->Set(&machine, "BACK_CONVERSION", previousConversion);
    g_colours = colours;
    g_colourNames = colourNames;
    g_colourIds = colourIds;
    g_colourScheme = colourScheme;
    g_camX = cameraX; g_camY = cameraY; g_camZ = cameraZ; g_viewScale = viewScale;
    g_aspectView = aspect;
    g_draw = previousDraw;
    g_drawLists = std::move(lists);
    g_groundPolyCache = std::move(groundCache);
    if (!ok) std::fprintf(stderr, "ground and foreground layering contract failed\n");
    return ok;
}

bool localizedTimeDrawContract() {
    gmMachine machine;
    Draw draw;
    Draw* previousDraw = g_draw;
    g_draw = &draw;
    const HostFont previousFont = g_font;
    const bool previousLoaded = g_fontLoaded;
    g_font = {};
    g_font.tex = 91;
    g_fontLoaded = true;
    for (int c = 0; c < 256; ++c)
        g_font.glyphs[c].w = g_font.glyphs[c].adv = 0.5f;
    auto* list = machine.AllocTableObject();
    list->Set(&machine, "_hostListIdx", gmVariable(0));
    bindDrawSurface(&machine, list);
    machine.GetGlobals()->Set(&machine, "localizedTimeList", gmVariable(list));
    const gmVariable milliseconds(6000000);
    gmVariable time;
    bool ok = !failed(callFunction(machine, machine.AllocFunctionObject(gm_timeTable),
                                  gmVariable(GM_NULL, 0), &milliseconds, 1, &time));
    machine.GetGlobals()->Set(&machine, "localizedTime", time);
    const gmVariable literal(machine.AllocStringObject("99:59.99"));
    for (bool boxed : {false, true}) {
        std::vector<gmVariable> args = boxed ?
            std::vector<gmVariable>{gmVariable(-1), gmVariable(1), gmVariable(-1), gmVariable(1),
                                    literal, gmVariable(0.04f)} :
            std::vector<gmVariable>{gmVariable(0), gmVariable(0), gmVariable(0),
                                    literal, gmVariable(0.04f)};
        ok = ok && !failed(callMethod(machine, gmVariable(list), "reset", nullptr, 0, nullptr)) &&
            !failed(callMethod(machine, gmVariable(list), "print", args.data(), (int)args.size(), nullptr));
        const auto expected = drawListTriangles(0);
        args[boxed ? 4 : 3] = time;
        ok = ok && !expected.empty() &&
            !failed(callMethod(machine, gmVariable(list), "reset", nullptr, 0, nullptr)) &&
            !failed(callMethod(machine, gmVariable(list), "print", args.data(), (int)args.size(), nullptr));
        const auto actual = drawListTriangles(0);
        ok = ok && actual.size() == expected.size();
        for (size_t i = 0; ok && i < actual.size(); ++i)
            for (int j = 0; j < 3; ++j)
                ok = ok && actual[i].v[j].x == expected[i].v[j].x &&
                    actual[i].v[j].y == expected[i].v[j].y && actual[i].tex == expected[i].tex;
    }
    g_font = previousFont;
    g_fontLoaded = previousLoaded;
    g_draw = previousDraw;
    callMethod(machine, gmVariable(list), "reset", nullptr, 0, nullptr);
    return ok;
}

bool startupTextAlignmentContract() {
    gmMachine machine;
    Draw draw;
    Draw* previousDraw = g_draw;
    const HostFont previousFont = g_font;
    const bool previousFontLoaded = g_fontLoaded;
    const bool previousAspect = g_aspectView;
    const auto previousTextures = g_textures;
    g_draw = &draw;
    g_font = {};
    g_font.tex = 91;
    g_fontLoaded = true;
    for (int c = 0; c < 256; ++c) {
        HostGlyph glyph;
        glyph.w = glyph.adv = 0.5f;
        g_font.glyphs[c] = glyph;
    }
    for (const auto& screen : g_startupScreens)
        g_textures[resolveAssetPath(screen.path)] = {92, 256, 256, true};
    g_textures[resolveAssetPath("PS3_Platformer/images/MainMenu/vignette.png")] = {93, 256, 256, true};
    bool ok = true;
    for (size_t screen : {1u, 3u, 4u}) {
        if (!drawStartupScreen(machine, screen)) { ok = false; break; }
        const gmVariable value = machine.GetGlobals()->Get(&machine, "__ss_startupDrawList");
        auto* list = (gmTableObject*)GM_MOBJECT(&machine, value.m_value.m_ref);
        std::map<float, std::pair<float, float>> lineBounds;
        for (const auto& triangle : drawListTriangles(drawListIndex(list))) {
            if (triangle.tex != g_font.tex) continue;
            const float baseline = std::min({triangle.v[0].y, triangle.v[1].y, triangle.v[2].y});
            auto [it, inserted] = lineBounds.emplace(baseline, std::pair{INFINITY, -INFINITY});
            for (const auto& vertex : triangle.v) {
                it->second.first = std::min(it->second.first, vertex.x);
                it->second.second = std::max(it->second.second, vertex.x);
            }
        }
        if (lineBounds.size() != (screen == 1 ? 2u : 1u)) { ok = false; break; }
        for (const auto& [baseline, bounds] : lineBounds) {
            if (std::fabs(bounds.first + bounds.second) > 0.00001f) {
                std::fprintf(stderr, "startup %zu text is not centered: [%g,%g]\n",
                    screen, bounds.first, bounds.second);
                ok = false;
            }
        }
        callMethod(machine, value, "reset", nullptr, 0, nullptr);
    }
    g_draw = previousDraw;
    g_font = previousFont;
    g_fontLoaded = previousFontLoaded;
    g_aspectView = previousAspect;
    g_textures = previousTextures;
    return ok;
}

bool textureValidity(gmMachine& machine, gmVariable texture, int expected) {
    gmVariable valid;
    return !failed(callMethod(machine, texture, "isValid", nullptr, 0, &valid)) &&
        valid.m_type == GM_INT && valid.m_value.m_int == expected;
}

bool assetTextureValidityContract(gmMachine& machine, gmVariable video, const std::string& png) {
    char directory[] = "/tmp/ss-texture-contract-XXXXXX";
    if (!mkdtemp(directory)) return false;
    const std::string good = std::string(directory) + "/valid.png";
    const std::string corrupt = std::string(directory) + "/corrupt.png";
    {
        std::ofstream out(good, std::ios::binary);
        out.write(png.data(), png.size());
    }
    {
        std::ofstream out(corrupt, std::ios::binary);
        out.write(png.data(), 26);
    }
    Vfs vfs;
    Vfs* previous = g_vfs;
    g_vfs = &vfs;
    bool ok = vfs.mountDirectory(directory);
    for (const auto& [name, expected] : {
             std::pair{"valid.png", 1}, {"corrupt.png", 0}, {"missing.png", 0}}) {
        const gmVariable path(machine.AllocStringObject(name));
        gmVariable texture;
        ok = ok && !failed(callMethod(machine, video, "getTexture", &path, 1, &texture)) &&
            texture.m_type == GM_TABLE && textureValidity(machine, texture, expected);
        g_textures.erase(name);
    }
    const auto commonDir = std::filesystem::path(directory) / "Platformer";
    const auto ps3Dir = std::filesystem::path(directory) / "PS3_Platformer";
    std::filesystem::create_directory(commonDir);
    std::filesystem::create_directory(ps3Dir);
    {
        std::ofstream out(commonDir / "preferred.png", std::ios::binary);
        out.write(png.data(), png.size());
    }
    png_image image{};
    image.version = PNG_IMAGE_VERSION;
    image.width = 5;
    image.height = 3;
    image.format = PNG_FORMAT_RGBA;
    const std::vector<uint8_t> pixels(5 * 3 * 4, 255);
    png_alloc_size_t size = 0;
    ok = ok && png_image_write_to_memory(&image, nullptr, &size, 0, pixels.data(), 0, nullptr);
    std::string ps3Png(size, '\0');
    ok = ok && png_image_write_to_memory(&image, ps3Png.data(), &size, 0, pixels.data(), 0, nullptr);
    {
        std::ofstream out(ps3Dir / "preferred.png", std::ios::binary);
        out.write(ps3Png.data(), size);
    }
    for (const auto& [name, factor] : {
             std::pair{"Platformer/preferred.png", 0.5f},
             {"PS3_Platformer/preferred.png", 1.0f}}) {
        const gmVariable path(machine.AllocStringObject(name));
        gmVariable texture, dimensions, resize;
        ok = ok && !failed(callMethod(machine, video, "getTexture", &path, 1, &texture)) &&
            texture.m_type == GM_TABLE &&
            !failed(callMethod(machine, texture, "getDimensions", nullptr, 0, &dimensions)) &&
            !failed(callMethod(machine, texture, "getResizeFactor", nullptr, 0, &resize));
        float width = 0, height = 0;
        ok = ok && vecXY(&machine, dimensions, width, height) &&
            resize.m_type == GM_FLOAT && resize.m_value.m_float == factor &&
            width == std::floor(5 * factor) && height == std::floor(3 * factor);
        auto* info = machine.AllocTableObject();
        const gmVariable loadArgs[] = {path, gmVariable(1), gmVariable(info)};
        ok = ok && !failed(callMethod(machine, video, "loadTexture", loadArgs, 3, nullptr)) &&
            fieldFloat(info, &machine, "width", 0) == width &&
            fieldFloat(info, &machine, "height", 0) == height;
        const auto rec = ensureTexture(name);
        ok = ok && rec.valid && rec.w == 5 && rec.h == 3;
    }
    g_textures.erase("PS3_Platformer/preferred.png");
    g_vfs = previous;
    std::remove(good.c_str());
    std::remove(corrupt.c_str());
    std::filesystem::remove(commonDir / "preferred.png");
    std::filesystem::remove(ps3Dir / "preferred.png");
    std::filesystem::remove(commonDir);
    std::filesystem::remove(ps3Dir);
    rmdir(directory);
    return ok;
}

bool fractionalLineContract(gmMachine& machine, Draw& draw) {
    auto lists = std::move(g_drawLists);
    g_drawLists = {};
    const bool aspect = g_aspectView;
    const float scale = g_viewScale;
    g_aspectView = true;
    g_viewScale = 1;
    const int outputW = g_outputW, outputH = g_outputH;
    // Line coverage is measured against the 16x16 target this contract renders.
    g_outputW = g_outputH = 16;
    auto* list = machine.AllocTableObject();
    list->Set(&machine, "_hostListIdx", gmVariable(0));
    bool ok = true;
    for (float x : {0.0f, 1.0f / 36}) {
        dlist(0) = {};
        emitLine(list, x, -0.4f, x, 0.4f);
        const auto triangles = drawListTriangles(0);
        ok = ok && triangles.size() == 2 && listOf(list).colors.back()[3] == 1;
        if (triangles.size() != 2) break;
        ok = ok && std::abs(triangles[0].v[0].a - 0.09f) < 0.0001f;
        draw.clearCommands();
        draw.addClear(0, 0, 0, 1);
        for (const auto& triangle : triangles)
            draw.addTriangles(0, {triangle.v[0], triangle.v[1], triangle.v[2]},
                              triangle.left, triangle.right, triangle.bottom, triangle.top);
        std::vector<uint8_t> pixels;
        draw.flush(16, 16, -1, 1, -1, 1, &pixels);
        int brightness = 0;
        for (int column = 0; column < 16 && pixels.size() == 16 * 16 * 4; ++column)
            brightness += pixels[(8 * 16 + column) * 4];
        ok = ok && brightness > 10 && brightness < 40;
    }
    dlist(0) = {};
    dlist(0).lineWidth = 0.5f;
    emitLine(list, 0, -0.4f, 0, 0.4f);
    ok = ok && dlist(0).tris.size() == 2 && dlist(0).tris[0].v[0].a == 1 &&
        std::abs(dlist(0).tris[0].v[0].x) == 0.25f;
    g_drawLists = std::move(lists);
    g_outputW = outputW;
    g_outputH = outputH;
    g_aspectView = aspect;
    g_viewScale = scale;
    if (!ok) std::fprintf(stderr, "fractional line coverage contract failed\n");
    return ok;
}

bool saveTextureContract(gmMachine& machine, gmVariable video) {
    SDL_Window* window = nullptr;
    Draw draw;
    const bool useGL = std::getenv("SS_CONTRACT_GL") != nullptr;
    if (useGL) {
        if (!SDL_Init(SDL_INIT_VIDEO)) return false;
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 3);
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
        window = SDL_CreateWindow("Save texture contract", 16, 16, SDL_WINDOW_OPENGL | SDL_WINDOW_HIDDEN);
        if (!window || !draw.init(window)) return false;
        g_draw = &draw;
    }
    png_image image{};
    image.version = PNG_IMAGE_VERSION;
    image.width = 2;
    image.height = 1;
    image.format = PNG_FORMAT_RGBA;
    const uint8_t pixels[] = {255, 0, 0, 255, 0, 255, 0, 255};
    png_alloc_size_t size = 0;
    if (!png_image_write_to_memory(&image, nullptr, &size, 0, pixels, 0, nullptr)) return false;
    std::string png(size, '\0');
    if (!png_image_write_to_memory(&image, png.data(), &size, 0, pixels, 0, nullptr)) return false;
    png.resize(size);
    if (!assetTextureValidityContract(machine, video, png)) return false;
    g_memorySaves = true;
    g_savedFiles["thumbnail.png"] = png;
    const gmVariable requestArgs[] = {gmVariable(machine.AllocStringObject("thumbnail.png")), gmVariable((int)size)};
    gmVariable ticket, texture;
    if (failed(callFunction(machine, machine.AllocFunctionObject(gm_requestLoadFile),
                            gmVariable(GM_NULL, 0), requestArgs, 2, &ticket)) ||
        failed(callFunction(machine, machine.AllocFunctionObject(gm_doRequest),
                            gmVariable(GM_NULL, 0), nullptr, 0, nullptr)) ||
        failed(callMethod(machine, video, "loadTextureFromSaveRequest", &ticket, 1, &texture)) ||
        texture.m_type != GM_TABLE || !textureValidity(machine, texture, 1)) return false;
    machine.GetGlobals()->Set(&machine, "contractSavedTexture", texture);
    auto* table = (gmTableObject*)GM_MOBJECT(&machine, texture.m_value.m_ref);
    if (fieldFloat(table, &machine, "w", 0) != 2 || fieldFloat(table, &machine, "h", 0) != 1)
        return false;
    image.width = 1;
    png_alloc_size_t secondSize = 0;
    if (!png_image_write_to_memory(&image, nullptr, &secondSize, 0, pixels + 4, 0, nullptr)) return false;
    std::string secondPng(secondSize, '\0');
    if (!png_image_write_to_memory(&image, secondPng.data(), &secondSize, 0, pixels + 4, 0, nullptr)) return false;
    secondPng.resize(secondSize);
    g_savedFiles["thumbnail.png"] = secondPng;
    const gmVariable savedPath[] = {requestArgs[0], gmVariable(0)};
    gmVariable lookup;
    if (failed(callMethod(machine, video, "getTexture", savedPath, 2, &lookup)) ||
        lookup.m_type != GM_TABLE) return false;
    auto* lookupTable = (gmTableObject*)GM_MOBJECT(&machine, lookup.m_value.m_ref);
    if (fieldFloat(lookupTable, &machine, "w", 0) != 2 ||
        fieldFloat(lookupTable, &machine, "handle", -1) != fieldFloat(table, &machine, "handle", -2)) return false;
    auto* info = machine.AllocTableObject();
    const gmVariable loadArgs[] = {requestArgs[0], gmVariable(0), gmVariable(info)};
    if (failed(callMethod(machine, video, "loadTexture", loadArgs, 3, nullptr)) ||
        fieldFloat(info, &machine, "width", 0) != 2 ||
        fieldFloat(info, &machine, "height", 0) != 1 ||
        fieldFloat(info, &machine, "bpp", 0) != 32) return false;
    const gmVariable badTicket(saveTicket(&machine, "invalid PNG", true, "thumbnail.png"));
    gmVariable invalidTexture;
    if (failed(callMethod(machine, video, "loadTextureFromSaveRequest", &badTicket, 1, &invalidTexture)) ||
        invalidTexture.m_type != GM_TABLE || !textureValidity(machine, invalidTexture, 0) ||
        fieldFloat((gmTableObject*)GM_MOBJECT(&machine, invalidTexture.m_value.m_ref), &machine, "w", 0) != 8)
        return false;
    auto* ticketTable = (gmTableObject*)GM_MOBJECT(&machine, ticket.m_value.m_ref);
    setSaveTicketBytes(&machine, ticketTable, secondPng, true);
    ticketTable->Set(&machine, "size", gmVariable((int)secondSize));
    gmVariable reused, result, replacement;
    if (failed(callMethod(machine, video, "loadTextureFromSaveRequest", &ticket, 1, &reused)) ||
        reused.m_type != GM_TABLE) return false;
    auto* reusedTable = (gmTableObject*)GM_MOBJECT(&machine, reused.m_value.m_ref);
    if (fieldFloat(reusedTable, &machine, "w", 0) != 2 ||
        fieldFloat(reusedTable, &machine, "handle", -1) != fieldFloat(table, &machine, "handle", -2)) return false;
    if (failed(callMethod(machine, video, "unloadTextureByHandle", &texture, 1, &result)) ||
        result.m_type != GM_INT || result.m_value.m_int != 0) return false;
    const gmVariable unloadArgs[] = {texture, gmVariable(0)};
    if (failed(callMethod(machine, video, "unloadTextureByHandle", unloadArgs, 2, &result)) ||
        result.m_type != GM_INT || result.m_value.m_int != 1 ||
        !textureValidity(machine, texture, 1) ||
        failed(callMethod(machine, video, "loadTextureFromSaveRequest", &ticket, 1, &replacement)) ||
        replacement.m_type != GM_TABLE) return false;
    auto* replacementTable = (gmTableObject*)GM_MOBJECT(&machine, replacement.m_value.m_ref);
    if (fieldFloat(replacementTable, &machine, "w", 0) != 1 ||
        failed(callMethod(machine, video, "unloadTextureByHandle", unloadArgs, 2, &result)) ||
        result.m_type != GM_INT || result.m_value.m_int != 0) return false;
    const gmVariable unloadName[] = {requestArgs[0], gmVariable(0)};
    if (failed(callMethod(machine, video, "unloadTexture", unloadName, 2, &result)) ||
        result.m_type != GM_INT || result.m_value.m_int != 1 ||
        failed(callMethod(machine, video, "unloadTexture", unloadName, 2, &result)) ||
        result.m_type != GM_INT || result.m_value.m_int != 0) return false;
    if (failed(callMethod(machine, video, "getTexture", savedPath, 2, &lookup)) ||
        lookup.m_type != GM_TABLE) return false;
    lookupTable = (gmTableObject*)GM_MOBJECT(&machine, lookup.m_value.m_ref);
    if (fieldFloat(lookupTable, &machine, "w", 0) != 1 ||
        failed(callMethod(machine, video, "loadTextureFromSaveRequest", &ticket, 1, &reused)) ||
        reused.m_type != GM_TABLE) return false;
    reusedTable = (gmTableObject*)GM_MOBJECT(&machine, reused.m_value.m_ref);
    if (fieldFloat(reusedTable, &machine, "handle", -1) != fieldFloat(lookupTable, &machine, "handle", -2))
        return false;
    if (useGL) {
        const int handle = (int)fieldFloat(table, &machine, "handle", 0);
        if (handle <= 0) return false;
        std::vector<DrawVert> vertices(6);
        const float xy[] = {-1,-1, 1,-1, 1,1, -1,-1, 1,1, -1,1};
        for (int i = 0; i < 6; ++i) {
            vertices[i].x = xy[2 * i];
            vertices[i].y = xy[2 * i + 1];
            vertices[i].u = 0.25f;
            vertices[i].v = 0.5f;
        }
        std::vector<uint8_t> capture;
        draw.addClear(0, 0, 0, 1);
        draw.addTriangles(handle, vertices, -1, 1, -1, 1);
        draw.flush(16, 16, -1, 1, -1, 1, &capture);
        const size_t center = (8 * 16 + 8) * 4;
        if (capture.size() <= center + 2 || capture[center] < 250 ||
            capture[center + 1] > 5 || capture[center + 2] > 5) return false;
        if (!fractionalLineContract(machine, draw)) return false;
    }
    int fallbackHandle = -1;
    for (int kind = 0; kind < 3; ++kind) {
        auto* invalid = saveTicket(&machine, kind == 0 ? "not a PNG" : kind == 1 ? "" : png, true);
        if (kind == 2) invalid->Set(&machine, "_hostError", gmVariable(1));
        gmVariable invalidArg(invalid), fallback;
        if (failed(callMethod(machine, video, "loadTextureFromSaveRequest", &invalidArg, 1, &fallback)) ||
            fallback.m_type != GM_TABLE || !textureValidity(machine, fallback, 0)) return false;
        auto* fallbackTable = (gmTableObject*)GM_MOBJECT(&machine, fallback.m_value.m_ref);
        if (fieldFloat(fallbackTable, &machine, "w", 0) != 8 ||
            fieldFloat(fallbackTable, &machine, "h", 0) != 8) return false;
        const int handle = (int)fieldFloat(fallbackTable, &machine, "handle", -1);
        if (fallbackHandle != -1 && handle != fallbackHandle) return false;
        fallbackHandle = handle;
    }
    g_memorySaves = false;
    g_savedFiles.clear();
    g_savedTextures.clear();
    g_savedTextureFallback = 0;
    if (useGL) {
        g_draw = nullptr;
        draw.shutdown();
        SDL_DestroyWindow(window);
        SDL_Quit();
    }
    return true;
}

// Retail lists draw against a depth buffer (LEQUAL, writes on by default; ELF 0x44a30),
// so recorded geometry stays whole, and only the entity block is reordered by order key.
bool depthOrderContract(gmMachine& machine) {
    auto lists = std::move(g_drawLists);
    g_drawLists = {};
    Draw recorder;
    Draw* previousDraw = g_draw;
    g_draw = &recorder;
    auto* list = machine.AllocTableObject();
    list->Set(&machine, "_hostListIdx", gmVariable(1));
    bindDrawSurface(&machine, list);
    machine.GetGlobals()->Set(&machine, "depthList", gmVariable(list));
    bool ok = listOf(list).orderKey == 0x200000ffu;
    ok = ok && machine.ExecuteString(R"GM(
        depthList.setOrderTransparent(1.5);
    )GM") == 0 && listOf(list).orderKey == 0x3000ff32u;
    ok = ok && machine.ExecuteString(R"GM(
        depthList.setOrderAlphaTest(1.5);
    )GM") == 0 && listOf(list).orderKey == 0x200000cdu;
    ok = ok && machine.ExecuteString(R"GM(
        depthList.setOrderLast();
    )GM") == 0 && listOf(list).orderKey == 0x300000cdu;
    // A nearer translucent fill no longer clips a later, farther outline on the CPU.
    emitTri(list, -1, -1, 1, -1, 1, 1);
    ok = ok && machine.ExecuteString(R"GM(
        depthList.pushAttributes();
        depthList.setAttrDepthTest(false);
        depthList.setAttrDepthWrite(false);
    )GM") == 0;
    emitTri(list, -1.5f, -1.5f, 1.5f, -1.5f, 1.5f, 1.5f);
    const auto tris = drawListTriangles(1);
    ok = ok && tris.size() == 2 && tris[0].depthTest && tris[0].depthWrite && !tris[1].depthTest &&
        !tris[1].depthWrite && tris[1].v[0].x == -1.5f;
    g_drawLists = {};

    if (std::getenv("SS_CONTRACT_GL")) {
        Draw draw;
        const bool aspect = g_aspectView;
        const float scale = g_viewScale;
        g_aspectView = true;
        g_viewScale = 1;
        SDL_Init(SDL_INIT_VIDEO);
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 3);
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
        SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 24);
        SDL_Window* window = SDL_CreateWindow("Depth order contract", 16, 16, SDL_WINDOW_OPENGL | SDL_WINDOW_HIDDEN);
        ok = ok && window && draw.init(window);
        g_draw = &draw;
        struct Fill {
            float red = 0, green = 0, alpha = 1, z = 0, half = 2;
            bool entity = false;
            uint32_t key = kDrawListDefaultOrderKey;
            int texture = 0;
            signed char test = -1, write = -1;
        };
        auto fill = [&](int index, const Fill& f) {
            auto* table = machine.AllocTableObject();
            table->Set(&machine, "_hostListIdx", gmVariable(index));
            DlState& state = listOf(table);
            state.colors.back() = {f.red, f.green, 0, f.alpha};
            state.mats.back().tz = f.z;
            state.depthTest.back() = f.test;
            state.depthWrite.back() = f.write;
            const float h = f.half;
            emitTexTri(table, f.texture, -h, -h, 0, 0, h, -h, 1, 0, h, h, 1, 1);
            emitTexTri(table, f.texture, -h, -h, 0, 0, h, h, 1, 1, -h, h, 0, 1);
            dlist(index).entityQueued = f.entity;
            dlist(index).orderKey = f.key;
        };
        // Red and green at (column, row) 8,8 (centre) and 1,8 (left edge) of a 16x16 frame.
        auto render = [&]() {
            std::vector<uint8_t> pixels;
            draw.addClear(0, 0, 0, 1);
            flushDeferredDrawLists();
            draw.flush(16, 16, -1, 1, -1, 1, &pixels, false);
            g_drawLists = {};
            auto at = [&](int column) {
                const size_t i = ((size_t)8 * 16 + column) * 4;
                return pixels.size() == 16 * 16 * 4 ? std::array<int, 2>{pixels[i], pixels[i + 1]}
                                                   : std::array<int, 2>{-1, -1};
            };
            return std::array<std::array<int, 2>, 2>{at(8), at(1)};
        };
        auto near = [](std::array<int, 2> got, int red, int green) {
            return std::abs(got[0] - red) <= 3 && std::abs(got[1] - green) <= 3;
        };
        // Equal depth: the transparent-keyed red list sorts after the later default green one.
        fill(1, {.red = 1, .entity = true, .key = 0x3000ff00u});
        fill(2, {.green = 1, .entity = true});
        auto px = render();
        ok = ok && near(px[0], 255, 0);
        // A nearer list drawn first hides a later, farther one.
        fill(1, {.red = 1, .z = 2});
        fill(2, {.green = 1, .z = 1});
        px = render();
        ok = ok && near(px[0], 255, 0);
        // Translucent edges: a nearer 20% fill still writes depth, so the farther opaque
        // outline drawn afterwards survives only outside it (the editor selection ring).
        fill(1, {.red = 1, .alpha = 0.2f, .z = 20, .half = 0.5f});
        fill(2, {.green = 1, .z = 19.9f});
        px = render();
        ok = ok && near(px[0], 51, 0) && near(px[1], 0, 255);
        // Depth test disabled: the later, farther draw paints over the nearer one.
        fill(1, {.red = 1, .z = 2});
        fill(2, {.green = 1, .z = 1, .test = 0});
        px = render();
        ok = ok && near(px[0], 0, 255);
        // Depth write disabled: the nearer first draw leaves no depth to hide the later one.
        fill(1, {.red = 1, .z = 2, .write = 0});
        fill(2, {.green = 1, .z = 1});
        px = render();
        ok = ok && near(px[0], 0, 255);
        // TextureTrans_f discards alpha-0 texels: they neither blend nor write depth.
        const uint8_t clearTexel[4] = {255, 255, 255, 0};
        const uint8_t solidTexel[4] = {255, 255, 255, 255};
        const int clearTexture = draw.upload(clearTexel, 1, 1);
        const int solidTexture = draw.upload(solidTexel, 1, 1);
        fill(1, {.red = 1, .z = 2, .texture = clearTexture});
        fill(2, {.green = 1, .z = 1});
        px = render();
        ok = ok && near(px[0], 0, 255);
        fill(1, {.red = 1, .z = 2, .texture = solidTexture});
        fill(2, {.green = 1, .z = 1});
        px = render();
        ok = ok && near(px[0], 255, 0);
        // Untextured draws never discard: a zero-alpha fill is invisible but still writes depth.
        fill(1, {.red = 1, .alpha = 0, .z = 2});
        fill(2, {.green = 1, .z = 1});
        px = render();
        ok = ok && near(px[0], 0, 0);
        g_drawLists = {};
        g_draw = &recorder;
        g_aspectView = aspect;
        g_viewScale = scale;
        draw.shutdown();
        if (window) SDL_DestroyWindow(window);
        SDL_Quit();
    }
    g_draw = previousDraw;
    g_drawLists = std::move(lists);
    if (!ok) std::fprintf(stderr, "draw-list depth/order contract failed\n");
    return ok;
}

// Draw-list colour is execution state (command 11): a called list that never sets
// a colour draws with its caller's current colour, including through nesting.
bool colourInheritanceContract(gmMachine& machine) {
    Draw draw;
    Draw* previousDraw = g_draw;
    g_draw = &draw;
    bool ok = machine.ExecuteString(R"GM(
        global inheritShape = Video.beginShape(4);
        inheritShape.plotVertex(0, 0, 0);
        inheritShape.plotVertex(1, 0, 0);
        inheritShape.plotVertex(0, 1, 0);
        inheritShape.endShape();
        global inheritChild = Video.createDrawList();
        inheritChild.drawShape(inheritShape);
        global inheritOwn = Video.createDrawList();
        inheritOwn.setColour(0, 1, 0);
        inheritOwn.drawShape(inheritShape);
        global inheritMiddle = Video.createDrawList();
        inheritMiddle.callDrawList(inheritChild);
        global inheritParent = Video.createDrawList();
        inheritParent.setColour(1, 0, 0);
        inheritParent.callDrawList(inheritChild);
        inheritParent.setColour(0, 0, 1);
        inheritParent.callDrawList(inheritChild);
        inheritParent.callDrawList(inheritOwn);
        inheritParent.setColour(1, 1, 0);
        inheritParent.callDrawList(inheritMiddle);
    )GM") == 0;
    const gmVariable parent = machine.GetGlobals()->Get(&machine, "inheritParent");
    ok = ok && parent.m_type == GM_TABLE;
    if (ok) {
        const auto tris = drawListTriangles(drawListIndex((gmTableObject*)GM_MOBJECT(&machine, parent.m_value.m_ref)));
        const float expected[4][3] = {{1, 0, 0}, {0, 0, 1}, {0, 1, 0}, {1, 1, 0}};
        ok = tris.size() == 4;
        for (size_t i = 0; ok && i < 4; ++i)
            for (const auto& v : tris[i].v)
                ok = ok && v.r == expected[i][0] && v.g == expected[i][1] && v.b == expected[i][2];
    }
    if (!ok) {
        dumpLog(machine);
        std::fprintf(stderr, "draw-list colour inheritance contract failed\n");
    }
    g_draw = previousDraw;
    return ok;
}

// The entity vertex programs decoded from the ELF's CgBinary microcode.
bool entityShaderContract(gmMachine& machine) {
    Draw draw;
    Draw* previousDraw = g_draw;
    g_draw = &draw;
    auto* entity = machine.AllocTableObject();
    entity->Set(&machine, "_hostEntType", gmVariable(machine.AllocStringObject("Platformer_EntityPacks_SnareLaser")));
    installMethod(&machine, entity, "getVertexShaderParamIndex", gm_entityGetVertexShaderParamIndex);
    machine.GetGlobals()->Set(&machine, "shaderEntity", gmVariable(entity));
    bool ok = machine.ExecuteString(R"GM(
        global shaderIndicesOK = shaderEntity.getVertexShaderParamIndex(1, "aLaserLen") == 4 &&
            shaderEntity.getVertexShaderParamIndex(0, "aRebirthPulsePerc") == 3 &&
            shaderEntity.getVertexShaderParamIndex(1, "aMissing") == -1 &&
            shaderEntity.getVertexShaderParamIndex("aRebirthPulsePerc") == 3 &&
            !?shaderEntity.getVertexShaderParamIndex(0, "aMaxAmp", 1);
        global shaderList = Video.createDrawList();
        global beam = Video.beginShape(4);
        beam.bindEntityShader(shaderEntity, 1);
        beam.plotVertex(-1, 1, 0, 0.5, 0);
        beam.plotVertex(1, 1, 0, 0.5, 0);
        beam.plotVertex(1, 1, 0, 0, 0);
        beam.endShape();
        shaderList.setVertexShaderParam(shaderEntity, 1, shaderEntity.getVertexShaderParamIndex(1, "aStartAng"), 3.14159265 / 2);
        shaderList.setVertexShaderParam(shaderEntity, 1, shaderEntity.getVertexShaderParamIndex(1, "aMinHTH"), 0.5);
        shaderList.setVertexShaderParam(shaderEntity, 1, shaderEntity.getVertexShaderParamIndex(1, "aMaxAmp"), 2);
        shaderList.setVertexShaderParam(shaderEntity, 1, shaderEntity.getVertexShaderParamIndex(1, "aLaserLen"), 10);
        shaderList.drawShape(beam);
        global body = Video.beginShape(4);
        body.bindEntityShader(shaderEntity, 0);
        body.plotVertex(2, 1, 0, 2, 0);
        body.plotVertex(2, 1, 0, 3, 0);
        body.plotVertex(3.14159265 / 2, 0, 0, 1, -1);
        body.endShape();
        shaderList.setVertexShaderParam(shaderEntity, 0, shaderEntity.getVertexShaderParamIndex(0, "aMaxAmp"), 1);
        shaderList.setVertexShaderParam(shaderEntity, 0, shaderEntity.getVertexShaderParamIndex(0, "aTopMinA"), 0.5);
        shaderList.setVertexShaderParam(shaderEntity, shaderEntity.getVertexShaderParamIndex("aHitPulsePerc"), 1);
        shaderList.drawShape(body);
    )GM") == 0;
    const gmVariable indices = machine.GetGlobals()->Get(&machine, "shaderIndicesOK");
    ok = ok && indices.m_type == GM_INT && indices.m_value.m_int;
    const gmVariable list = machine.GetGlobals()->Get(&machine, "shaderList");
    ok = ok && list.m_type == GM_TABLE;
    if (ok) {
        const auto tris = drawListTriangles(drawListIndex((gmTableObject*)GM_MOBJECT(&machine, list.m_value.m_ref)));
        auto near = [](const DrawVert& v, float x, float y) {
            return std::fabs(v.x - x) < 1e-4f && std::fabs(v.y - y) < 1e-4f;
        };
        // Laser: half-width aMinHTH + sin^0.7(angle) * aMaxAmp; y advances by aData.x * aLaserLen.
        ok = tris.size() == 2 && near(tris[0].v[0], -2.5f, 6) && near(tris[0].v[1], 2.5f, 6) &&
             near(tris[0].v[2], 2.5f, 1);
        // Body: type 2 passes through, type 3 tapers by aTopMinA, and type 1 applies
        // amplitude, the top taper, the hit pulse and the half-width sign.
        const float perc = (3.14159265f / 2 - 0.9424778819f) * 0.4547284245f;
        const float scale = 0.5f * (1 - std::pow(perc, 1.3f)) + 0.5f;
        ok = ok && near(tris[1].v[0], 2, 1) && near(tris[1].v[1], 1, 1) &&
             near(tris[1].v[2], -(1 + 1) * scale * 1.3f, 0);
    }
    if (!ok) {
        dumpLog(machine);
        std::fprintf(stderr, "entity vertex shader contract failed\n");
    }
    g_draw = previousDraw;
    return ok;
}

// CPU reference of PlayerGet_v's RSX microcode (EBOOT 0x419e88), used to check the GPU port.
std::array<float, 2> playerGetReference(float pulsePerc, float pulseDir, float x, float y, float z, float u, float v) {
    auto ex2lg2 = [](float value, float exponent) { return value > 0 ? std::exp2(exponent * std::log2(value)) : 0.0f; };
    const float a = 0.061f + 0.20333333f * v;
    const float c = 0.61f * u + 0.61f;
    const float b = pulseDir > 0 ? c * ex2lg2(pulsePerc, 7.3f) : a + c;
    const float r = y * a * pulsePerc + b;
    const float s = std::sin(3.14159274f * y);
    const float sp = (s < 0 ? -1.0f : 1.0f) * ex2lg2(std::fabs(s), 0.3f);
    const float side = z * pulsePerc * sp;
    const float theta = 6.28318548f * pulsePerc;
    return {r * std::cos(x + theta) + 0.915f * side * std::sin(x), r * std::sin(x + theta) - 0.915f * side * std::cos(x)};
}

// Player's shader 0 is PlayerGet: one-argument parameter lookup, three-argument parameter
// set, and object-space recording for the GPU with the list matrix kept separately.
bool playerGetContract(gmMachine& machine) {
    Draw recorder;
    Draw* previousDraw = g_draw;
    g_draw = &recorder;
    auto* player = machine.AllocTableObject();
    player->Set(&machine, "_hostEntType", gmVariable(machine.AllocStringObject("Platformer_Player")));
    installMethod(&machine, player, "getVertexShaderParamIndex", gm_entityGetVertexShaderParamIndex);
    machine.GetGlobals()->Set(&machine, "playerEntity", gmVariable(player));
    bool ok = machine.ExecuteString(R"GM(
        global playerIndicesOK = playerEntity.getVertexShaderParamIndex("pulsePerc") == 0 &&
            playerEntity.getVertexShaderParamIndex("pulseDir") == 1 &&
            playerEntity.getVertexShaderParamIndex(0, "pulseDir") == 1 &&
            playerEntity.getVertexShaderParamIndex(1, "pulseDir") == -1;
        global playerList = Video.createDrawList();
        global ring = Video.beginShape(5);
        ring.bindEntityShader(playerEntity);
        ring.plotVertex(0, 0.5, 1, 1, 0);
        ring.plotVertex(2.0943951, 0.5, 1, 1, 0);
        ring.plotVertex(4.1887902, 0.5, 1, 1, 0);
        ring.endShape();
        playerList.setVertexShaderParam(playerEntity, playerEntity.getVertexShaderParamIndex("pulsePerc"), 0.5);
        playerList.setVertexShaderParam(playerEntity, playerEntity.getVertexShaderParamIndex("pulseDir"), 1);
    )GM") == 0;
    const gmVariable indices = machine.GetGlobals()->Get(&machine, "playerIndicesOK");
    ok = ok && indices.m_type == GM_INT && indices.m_value.m_int;
    const gmVariable list = machine.GetGlobals()->Get(&machine, "playerList");
    ok = ok && list.m_type == GM_TABLE;
    if (ok) {
        auto* table = (gmTableObject*)GM_MOBJECT(&machine, list.m_value.m_ref);
        listOf(table).mats.back().tx = 3;
        listOf(table).mats.back().tz = 7;
        ok = machine.ExecuteString("playerList.drawShape(ring);") == 0;
        const auto tris = drawListTriangles(drawListIndex(table));
        ok = ok && tris.size() == 1 && tris[0].program.id == DrawProgram::PlayerGet &&
             tris[0].program.pulsePerc == 0.5f && tris[0].program.pulseDir == 1 && tris[0].local.tx == 3 &&
             tris[0].z == 7 && std::fabs(tris[0].v[1].x - 2.0943951f) < 1e-5f && tris[0].v[1].y == 0.5f &&
             tris[0].v[1].z == 1 && tris[0].v[1].u == 1 && tris[0].v[1].v == 0;
    }

    if (ok && std::getenv("SS_CONTRACT_GL")) {
        SDL_Init(SDL_INIT_VIDEO);
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 3);
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
        SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 24);
        SDL_Window* window = SDL_CreateWindow("PlayerGet contract", 32, 32, SDL_WINDOW_OPENGL | SDL_WINDOW_HIDDEN);
        Draw draw;
        ok = window && draw.init(window);
        struct Case { float pulsePerc, pulseDir, y, z, u, v, tx; };
        // Base ring rotated by 2*pi*pulsePerc; the pulseDir>0 branch with the signed
        // sin^0.3 side term; and the same under a translated list matrix.
        const Case cases[] = {{0.5f, 0, 0, 0, 1, 0, 0}, {0.5f, 1, 0.5f, 1, 1, 0, 0}, {0.3f, 0, 1.5f, 1, 0.5f, 1, 0.5f}};
        for (const auto& k : cases) {
            if (!ok) break;
            const float angles[3] = {0, 2.0943951f, 4.1887902f};
            std::vector<DrawVert> verts(3);
            float ex[3], ey[3];
            for (int i = 0; i < 3; ++i) {
                verts[i].x = angles[i];
                verts[i].y = k.y;
                verts[i].z = k.z;
                verts[i].u = k.u;
                verts[i].v = k.v;
                verts[i].r = 1;
                verts[i].g = verts[i].b = 0;
                const auto p = playerGetReference(k.pulsePerc, k.pulseDir, angles[i], k.y, k.z, k.u, k.v);
                ex[i] = p[0] + k.tx;
                ey[i] = p[1];
            }
            std::vector<uint8_t> pixels;
            draw.addClear(0, 0, 0, 1);
            draw.addTriangles(0, verts, -2, 2, -2, 2, 0, 0, {}, DrawWorld{1, 0, 0, 1, k.tx, 0}, {},
                              DrawProgram{DrawProgram::PlayerGet, k.pulsePerc, k.pulseDir});
            draw.flush(32, 32, -2, 2, -2, 2, &pixels, false);
            ok = pixels.size() == 32 * 32 * 4;
            int filled = 0;
            for (int row = 0; ok && row < 32; ++row)
                for (int column = 0; column < 32; ++column) {
                    const float px = -2 + (column + 0.5f) * 0.125f, py = -2 + (row + 0.5f) * 0.125f;
                    // Signed distances to each edge; skip pixels within half a pixel of one.
                    float inside = 1e9f;
                    const float area = (ex[1] - ex[0]) * (ey[2] - ey[0]) - (ey[1] - ey[0]) * (ex[2] - ex[0]);
                    for (int e = 0; e < 3; ++e) {
                        const int n = (e + 1) % 3;
                        const float dx = ex[n] - ex[e], dy = ey[n] - ey[e];
                        const float cross = dx * (py - ey[e]) - dy * (px - ex[e]);
                        inside = std::min(inside, (area < 0 ? -cross : cross) / std::hypot(dx, dy));
                    }
                    if (std::fabs(inside) < 0.0625f) continue;
                    const bool red = pixels[((size_t)row * 32 + column) * 4] > 128;
                    if (red != (inside > 0)) ok = false;
                    filled += red;
                }
            ok = ok && filled > 4;
        }
        draw.shutdown();
        if (window) SDL_DestroyWindow(window);
    }
    if (!ok) {
        dumpLog(machine);
        std::fprintf(stderr, "PlayerGet vertex shader contract failed\n");
    }
    g_draw = previousDraw;
    return ok;
}

// VMDRAWLIST.clear (command 4, ELF 0x800e0/0x450b4) through ClearScreen_v.
bool clearScreenContract(gmMachine& machine) {
    auto lists = std::move(g_drawLists);
    g_drawLists = {DlState{}};
    Draw recorder;
    Draw* previousDraw = g_draw;
    g_draw = &recorder;
    bool ok = machine.ExecuteString(R"GM(
        global clearList = Video.createDrawList();
        clearList.setColour(0, 0, 0, 0.5);
        clearList.clear();
        clearList.clear(7);
        Video.clear(0, 0, 0);
    )GM") == 0;
    {
        gmMachine constants;
        registerParityConstants(constants);
        for (const auto& [name, value] : {std::pair{"VIDEO_COLOURSURFACE", 1}, {"VIDEO_DEPTHSURFACE", 2},
                                          {"VIDEO_STENCILSURFACE", 4}, {"VIDEO_ALLSURFACES", 7},
                                          {"VIDEO_COLOURSURFACEBLEND", 9}}) {
            const gmVariable got = constants.GetGlobals()->Get(&constants, name);
            ok = ok && got.m_type == GM_INT && got.m_value.m_int == value;
        }
    }
    const gmVariable listVar = machine.GetGlobals()->Get(&machine, "clearList");
    gmTableObject* list = listVar.m_type == GM_TABLE ? (gmTableObject*)GM_MOBJECT(&machine, listVar.m_value.m_ref) : nullptr;
    ok = ok && list;
    const gmVariable twoFlags[] = {gmVariable(1), gmVariable(2)};
    ok = ok && failed(callMethod(machine, listVar, "clear", twoFlags, 2, nullptr));
    if (ok) {
        // Clears are list commands in recorded order, not immediate frame clears.
        emitTri(list, -1, -1, 1, -1, 1, 1);
        const auto tris = drawListTriangles(drawListIndex(list));
        ok = tris.size() == 3 && tris[0].clearFlags == 9 && tris[0].v[0].a == 0.5f && tris[0].v[0].r == 0 &&
             tris[1].clearFlags == 7 && tris[2].clearFlags == 0 && dlist(0).tris.empty();
    }
    g_drawLists = {};

    if (ok && std::getenv("SS_CONTRACT_GL")) {
        const bool aspect = g_aspectView;
        const float scale = g_viewScale;
        g_aspectView = true;
        g_viewScale = 1;
        SDL_Init(SDL_INIT_VIDEO);
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 3);
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
        SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 24);
        SDL_Window* window = SDL_CreateWindow("ClearScreen contract", 16, 16, SDL_WINDOW_OPENGL | SDL_WINDOW_HIDDEN);
        Draw draw;
        ok = window && draw.init(window);
        g_draw = &draw;
        // One list: a fill at depth z1, a clear, then a fill at depth z2. Returns centre RGBA.
        struct Fill { float r, g, b, a, z; };
        auto render = [&](const Fill& first, int flags, const std::array<float, 4>& colour, const Fill* second) {
            auto* table = machine.AllocTableObject();
            table->Set(&machine, "_hostListIdx", gmVariable(1));
            bindDrawSurface(&machine, table);
            machine.GetGlobals()->Set(&machine, "clearFixture", gmVariable(table));
            auto fill = [&](const Fill& f) {
                listOf(table).colors.back() = {f.r, f.g, f.b, f.a};
                listOf(table).mats.back().tz = f.z;
                emitTri(table, -2, -2, 2, -2, 2, 2);
                emitTri(table, -2, -2, 2, 2, -2, 2);
            };
            fill(first);
            char script[128];
            std::snprintf(script, sizeof(script), "clearFixture.setColour(%g, %g, %g, %g); clearFixture.clear(%d);",
                          colour[0], colour[1], colour[2], colour[3], flags);
            ok = ok && machine.ExecuteString(script) == 0;
            if (second) fill(*second);
            std::vector<uint8_t> pixels;
            draw.addClear(0, 0, 0, 1);
            flushDeferredDrawLists();
            draw.flush(16, 16, -1, 1, -1, 1, &pixels, false);
            g_drawLists = {};
            const size_t i = ((size_t)8 * 16 + 8) * 4;
            return pixels.size() == 16 * 16 * 4 ?
                std::array<int, 4>{pixels[i], pixels[i + 1], pixels[i + 2], pixels[i + 3]} :
                std::array<int, 4>{-1, -1, -1, -1};
        };
        auto near = [](std::array<int, 4> got, int r, int g, int b, int a = -1) {
            return std::abs(got[0] - r) <= 3 && std::abs(got[1] - g) <= 3 && std::abs(got[2] - b) <= 3 &&
                   (a < 0 || std::abs(got[3] - a) <= 3);
        };
        const Fill red{1, 0, 0, 1, 2}, farGreen{0, 1, 0, 1, 1};
        // Default flags (9): ClearScreenBlend_f, SRC_ALPHA blending over earlier list geometry.
        ok = ok && near(render(red, 9, {0, 0, 1, 0.5f}, nullptr), 128, 0, 128);
        // ClearScreen_f is opaque: colour and alpha are written unblended.
        ok = ok && near(render(red, 1, {0, 1, 0, 0.5f}, nullptr), 0, 255, 0, 128);
        // No colour bit: the colour mask is off.
        ok = ok && near(render(red, 0, {0, 0, 1, 1}, nullptr), 255, 0, 0);
        // Depth bit: z 1 resets depth to far, so a later, farther fill draws over the nearer one.
        ok = ok && near(render(red, 2, {0, 0, 1, 1}, &farGreen), 0, 255, 0);
        // Without it the earlier depth survives the clear and still hides the farther fill.
        ok = ok && near(render(red, 9, {0, 0, 1, 0}, &farGreen), 255, 0, 0);
        g_aspectView = aspect;
        g_viewScale = scale;
        draw.shutdown();
        if (window) SDL_DestroyWindow(window);
    }
    g_draw = previousDraw;
    g_drawLists = std::move(lists);
    if (!ok) {
        dumpLog(machine);
        std::fprintf(stderr, "ClearScreen contract failed\n");
    }
    return ok;
}

bool saucePaletteBankContract() {
    const int previousScheme = g_colourScheme;
    constexpr const char* path = "sauce-palette-bank-contract";
    constexpr const char* structuralFill = "s141_contract_struct_fill";
    constexpr const char* structuralOutline = "s141_contract_struct_out";
    constexpr const char* dangerFill = "s141_contract_danger_fill";
    constexpr const char* dangerOutline = "s141_contract_danger_out";
    g_colourScheme = 141;
    g_colours[structuralFill] = {0.2f, 0.3f, 0.4f, 1};
    g_colours[structuralOutline] = {0.1f, 0.2f, 0.3f, 1};
    g_colours[dangerFill] = {0.8f, 0.4f, 0.2f, 1};
    g_colours[dangerOutline] = {0.7f, 0.3f, 0.1f, 1};
    gmMachine machine;
    const bool created = machine.ExecuteString(R"GM(
        global contractStructuralLayer={paletteBank=0,colour1="contract_struct_out",colour2="contract_struct_fill"};
        global contractDangerLayer={paletteBank=1,colour1="contract_danger_out",colour2="contract_danger_fill"};
    )GM") == 0;
    bool ok = false;
    const gmVariable structuralValue = machine.GetGlobals()->Get(&machine, "contractStructuralLayer");
    const gmVariable dangerValue = machine.GetGlobals()->Get(&machine, "contractDangerLayer");
    if (created && structuralValue.m_type == GM_TABLE && dangerValue.m_type == GM_TABLE) {
        HostAnim structural, danger;
        structural.path = danger.path = path;
        applySauceLayerPalette(machine, (gmTableObject*)GM_MOBJECT(&machine, structuralValue.m_value.m_ref), structural);
        applySauceLayerPalette(machine, (gmTableObject*)GM_MOBJECT(&machine, dangerValue.m_value.m_ref), danger);
        syncAnimationPalette(structural);
        syncAnimationPalette(danger);
        const auto banks = g_animationBanks.find(path);
        ok = structural.paletteBank == 0 && danger.paletteBank == 1 &&
            banks != g_animationBanks.end() && banks->second.size() == 2 &&
            banks->second.at(0)[4] == 51 && banks->second.at(0)[5] == 76 && banks->second.at(0)[6] == 102 &&
            banks->second.at(1)[4] == 204 && banks->second.at(1)[5] == 102 && banks->second.at(1)[6] == 51 &&
            structural.pal[1][0] == 51 && structural.pal[1][1] == 76 && structural.pal[1][2] == 102 &&
            danger.pal[1][0] == 204 && danger.pal[1][1] == 102 && danger.pal[1][2] == 51;
    }
    g_animationBanks.erase(path);
    g_colours.erase(structuralFill);
    g_colours.erase(structuralOutline);
    g_colours.erase(dangerFill);
    g_colours.erase(dangerOutline);
    g_colourScheme = previousScheme;
    if (!ok) std::fprintf(stderr, "SauceBase palette-bank contract failed\n");
    return ok;
}

bool palette4bBciContract() {
    std::vector<uint8_t> bytes(0x40 + 0x80 + 18, 0);
    auto put16 = [&](size_t offset, uint16_t value) {
        bytes[offset] = (uint8_t)value;
        bytes[offset + 1] = (uint8_t)(value >> 8);
    };
    auto put32 = [&](size_t offset, uint32_t value) {
        for (int i = 0; i < 4; ++i) bytes[offset + (size_t)i] = (uint8_t)(value >> (i * 8));
    };
    bytes[0] = 0xa7; bytes[1] = 0xf5; bytes[2] = 0xbf;
    put32(8, 1);
    put32(0x40, 0);
    put32(0x44, 18);
    std::memcpy(bytes.data() + 0x4c, "contract", 8);
    const size_t bci = 0xc0;
    std::memcpy(bytes.data() + bci, "BCI ", 4);
    put16(bci + 4, 2);
    put16(bci + 6, 2);
    put32(bci + 8, 4);
    put32(bci + 12, 1);
    bytes[bci + 16] = 0x21;
    bytes[bci + 17] = 4;
    const FsaFile file = parseFsa(bytes.data(), bytes.size());
    return file.frameCount == 1 && file.frames.size() == 1 &&
        file.frames[0].paletteBits == 4 && file.frames[0].index.size() == 4;
}

bool palette4bTransRecordingContract(gmMachine& machine, Draw& draw) {
    const size_t animationCount = g_hostAnims.size();
    const size_t listCount = g_drawLists.size();
    Draw* previousDraw = g_draw;
    g_draw = &draw;
    HostAnim animation;
    indexedDefaultPalette(animation.pal);
    animation.path = "palette4b-trans-contract";
    animation.frames = {0};
    animation.index.push_back({0x21, 0x04});
    animation.paletteBits = {4};
    animation.frameW = {2};
    animation.frameH = {1};
    animation.srcW = 4;
    animation.srcH = 1;
    const int animationId = (int)g_hostAnims.size();
    g_hostAnims.push_back(std::move(animation));
    auto* animTable = machine.AllocTableObject();
    animTable->Set(&machine, "_hostAnim", gmVariable(animationId));
    bindHostAnimMethods(&machine, animTable);
    const int listId = (int)g_drawLists.size();
    auto* list = machine.AllocTableObject();
    list->Set(&machine, "_hostListIdx", gmVariable(listId));
    bindDrawSurface(&machine, list);
    gmVariable animArg(animTable);
    bool ok = !failed(callMethod(machine, gmVariable(list), "drawAnimation", &animArg, 1, nullptr));
    const auto recorded = drawListTriangles(listId);
    ok = ok && recorded.size() == 2 &&
        std::all_of(recorded.begin(), recorded.end(), [](const RecTri& tri) {
            return tri.program.id == DrawProgram::Palette4bTrans && tri.tex > 0 &&
                tri.program.palette > 0 && tri.program.indexWidth == 4;
        });
    g_hostAnims.resize(animationCount);
    g_drawLists.resize(listCount);
    g_draw = previousDraw;
    if (!ok) std::fprintf(stderr, "Palette4bTrans recording contract failed\n");
    return ok;
}

bool palette4bTransPixelContract(Draw& draw) {
    std::vector<uint8_t> indices(2 * 4, 0);
    indices[3] = 0x21;
    indices[7] = 0x04;
    std::vector<uint8_t> palette(16 * 4, 0);
    auto colour = [&](int index, uint8_t r, uint8_t g, uint8_t b, uint8_t a) {
        palette[(size_t)index * 4] = r;
        palette[(size_t)index * 4 + 1] = g;
        palette[(size_t)index * 4 + 2] = b;
        palette[(size_t)index * 4 + 3] = a;
    };
    colour(1, 255, 0, 0, 255);
    colour(2, 0, 255, 0, 128);
    colour(4, 255, 255, 0, 255);
    const int indexId = draw.uploadRaw(indices.data(), 2, 1);
    const int paletteId = draw.uploadRaw(palette.data(), 16, 1);
    std::vector<DrawVert> quad(6);
    const float xyuv[][4] = {{-1, -1, 0, 0.5f}, {1, -1, 1, 0.5f}, {1, 1, 1, 0.5f},
                             {-1, -1, 0, 0.5f}, {1, 1, 1, 0.5f}, {-1, 1, 0, 0.5f}};
    for (int i = 0; i < 6; ++i) {
        quad[(size_t)i].x = xyuv[i][0];
        quad[(size_t)i].y = xyuv[i][1];
        quad[(size_t)i].u = xyuv[i][2];
        quad[(size_t)i].v = xyuv[i][3];
    }
    DrawProgram program;
    program.id = DrawProgram::Palette4bTrans;
    program.palette = paletteId;
    program.indexWidth = 4;
    draw.clearCommands();
    draw.addClear(0, 0, 1, 1);
    draw.addTriangles(indexId, quad, -1, 1, -1, 1, 0, 0, {}, {}, {}, program);
    std::vector<uint8_t> pixels;
    int width = 0, height = 0;
    const bool captured = draw.capture(pixels, width, height);
    draw.destroyTexture(indexId);
    draw.destroyTexture(paletteId);
    draw.clearCommands();
    if (!captured || width < 4 || height < 1) return false;
    const int xs[] = {width / 8, width * 3 / 8, width * 5 / 8, width * 7 / 8};
    const int expected[][3] = {{255, 0, 0}, {0, 128, 127}, {255, 255, 0}, {0, 0, 255}};
    for (int i = 0; i < 4; ++i) {
        const size_t pixel = ((size_t)(height / 2) * (size_t)width + (size_t)xs[i]) * 4;
        for (int channel = 0; channel < 3; ++channel)
            if (std::abs((int)pixels[pixel + (size_t)channel] - expected[i][channel]) > 4) {
                std::fprintf(stderr, "Palette4bTrans pixel %d channel %d: got %d expected %d\n",
                             i, channel, pixels[pixel + (size_t)channel], expected[i][channel]);
                return false;
            }
    }
    return true;
}

bool paletteOverlayRecordingContract(gmMachine& machine, Draw& draw) {
    const size_t animationCount = g_hostAnims.size();
    const size_t listCount = g_drawLists.size();
    Draw* previousDraw = g_draw;
    g_draw = &draw;
    HostAnim back, front;
    indexedDefaultPalette(back.pal);
    indexedDefaultPalette(front.pal);
    back.path = "overlay-contract-back";
    front.path = "overlay-contract-front";
    back.frames = {0, 0};
    front.frames = {0, 0};
    back.index.push_back({0x21});
    front.index.push_back({0x43});
    back.index.push_back({0x11, 0x11});
    front.index.push_back({0x22, 0x22});
    back.paletteBits = {4};
    front.paletteBits = {4};
    back.paletteBits.push_back(4);
    front.paletteBits.push_back(4);
    back.frameW = front.frameW = {1, 2};
    back.frameH = front.frameH = {1, 1};
    back.srcW = front.srcW = 2;
    back.srcH = front.srcH = 1;
    const int backId = (int)g_hostAnims.size();
    g_hostAnims.push_back(std::move(back));
    const int frontId = (int)g_hostAnims.size();
    g_hostAnims.push_back(std::move(front));
    auto* backTable = machine.AllocTableObject();
    auto* frontTable = machine.AllocTableObject();
    backTable->Set(&machine, "_hostAnim", gmVariable(backId));
    frontTable->Set(&machine, "_hostAnim", gmVariable(frontId));
    bindHostAnimMethods(&machine, backTable);
    bindHostAnimMethods(&machine, frontTable);
    gmVariable overlay(frontTable), result;
    bool ok = !failed(callMethod(machine, gmVariable(backTable), "attachOverlayAnim", &overlay, 1, &result)) &&
              result.m_type == GM_NULL && g_hostAnims[(size_t)backId].overlayAnimation == frontId;

    const int listId = (int)g_drawLists.size();
    auto* list = machine.AllocTableObject();
    list->Set(&machine, "_hostListIdx", gmVariable(listId));
    bindDrawSurface(&machine, list);
    listOf(list).retained = true;
    gmVariable backArg(backTable);
    ok = ok && !failed(callMethod(machine, gmVariable(list), "drawAnimation", &backArg, 1, nullptr));
    const auto recorded = drawListTriangles(listId);
    ok = ok && recorded.size() == 2 &&
         std::all_of(recorded.begin(), recorded.end(), [&](const RecTri& tri) {
             return tri.program.id == DrawProgram::Palette4bOverlay && tri.tex > 0 &&
                    tri.program.frontIndex > 0 && tri.program.backPalette > 0 &&
                    tri.program.frontPalette > 0 && tri.program.backWidth == 2;
         });
    g_hostAnims[(size_t)backId].cur = 1;
    g_hostAnims[(size_t)frontId].cur = 1;
    const auto refreshed = drawListTriangles(listId);
    ok = ok && refreshed.size() == 2 &&
         std::all_of(refreshed.begin(), refreshed.end(), [&](const RecTri& tri) {
             return tri.program.id == DrawProgram::Palette4bOverlay &&
                 tri.tex > 0 && tri.tex != recorded[0].tex &&
                 tri.program.frontIndex > 0 && tri.program.frontIndex != recorded[0].program.frontIndex &&
                 tri.program.backWidth == 4 && tri.program.frontPalette > 0 &&
                 tri.program.backPalette > 0;
         });
    auto& backAnim = g_hostAnims[(size_t)backId];
    auto& frontAnim = g_hostAnims[(size_t)frontId];
    std::memset(backAnim.pal, 0, sizeof(backAnim.pal));
    std::memset(frontAnim.pal, 0, sizeof(frontAnim.pal));
    backAnim.pal[1][0] = 255;
    backAnim.pal[1][3] = 255;
    frontAnim.pal[2][2] = 255;
    frontAnim.pal[2][3] = 128;
    storeAnimationPalette(backAnim);
    storeAnimationPalette(frontAnim);
    const auto recoloured = drawListTriangles(listId);
    ok = ok && recoloured.size() == 2 &&
         recoloured[0].program.backPalette != refreshed[0].program.backPalette &&
         recoloured[0].program.frontPalette != refreshed[0].program.frontPalette;
    if (ok) {
        std::vector<DrawVert> quad(6);
        const float xyuv[][4] = {{0, 0, 0, 1}, {1, 0, 1, 1}, {1, 1, 1, 0},
                                 {0, 0, 0, 1}, {1, 1, 1, 0}, {0, 1, 0, 0}};
        for (size_t i = 0; i < quad.size(); ++i) {
            quad[i].x = xyuv[i][0];
            quad[i].y = xyuv[i][1];
            quad[i].u = xyuv[i][2];
            quad[i].v = xyuv[i][3];
        }
        DrawProgram program = recoloured[0].program;
        program.z = 0;
        draw.clearCommands();
        draw.addClear(0, 0, 0, 1);
        draw.addTriangles(recoloured[0].tex, quad, 0, 1, 0, 1, 0, 0, {}, {}, {}, program);
        std::vector<uint8_t> pixels;
        int width = 0, height = 0;
        ok = draw.capture(pixels, width, height) && pixels.size() == 32 * 32 * 4;
        if (ok) {
            const size_t pixel = ((size_t)(height / 2) * (size_t)width + (size_t)(width / 2)) * 4;
            ok = std::abs((int)pixels[pixel] - 127) < 8 &&
                std::abs((int)pixels[pixel + 2] - 128) < 8 &&
                pixels[pixel + 3] > 240;
        }
        draw.clearCommands();
    }
    g_hostAnims.resize(animationCount);
    g_drawLists.resize(listCount);
    g_draw = previousDraw;
    if (!ok) std::fprintf(stderr, "Palette4bOverlay recording contract failed\n");
    return ok;
}

bool paletteOverlayContract(gmMachine& machine) {
    if (!std::getenv("SS_CONTRACT_GL")) return true;
    SDL_Init(SDL_INIT_VIDEO);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
    SDL_Window* window = SDL_CreateWindow("Palette4bOverlay contract", 32, 32,
                                          SDL_WINDOW_OPENGL | SDL_WINDOW_HIDDEN);
    Draw draw;
    bool ok = window && draw.init(window);
    if (ok) {
        ok = palette4bTransRecordingContract(machine, draw);
    }
    if (ok) {
        ok = palette4bTransPixelContract(draw);
    }
    if (ok) {
        ok = paletteOverlayRecordingContract(machine, draw);
    }
    if (ok) {
        std::vector<uint8_t> back(4, 0), front(2, 0), palette(16 * 4, 0);
        back[1] = 0x21;
        front[1] = 0x54;
        auto colour = [&](int index, uint8_t r, uint8_t g, uint8_t b, uint8_t a) {
            palette[(size_t)index * 4] = r;
            palette[(size_t)index * 4 + 1] = g;
            palette[(size_t)index * 4 + 2] = b;
            palette[(size_t)index * 4 + 3] = a;
        };
        colour(1, 255, 0, 0, 255);
        colour(2, 0, 0, 255, 128);
        colour(4, 255, 255, 0, 128);
        colour(5, 0, 255, 0, 128);
        colour(7, 255, 255, 255, 255);
        auto indexTexture = [](const std::vector<uint8_t>& indices) {
            std::vector<uint8_t> rgba(indices.size() * 4, 0);
            for (size_t i = 0; i < indices.size(); ++i) rgba[i * 4 + 3] = indices[i];
            return rgba;
        };
        const auto backRgba = indexTexture(back), frontRgba = indexTexture(front);
        const int backId = draw.uploadRaw(backRgba.data(), 4, 1);
        const int frontId = draw.uploadRaw(frontRgba.data(), 2, 1);
        const int backPalette = draw.uploadRaw(palette.data(), 16, 1);
        const int frontPalette = draw.uploadRaw(palette.data(), 16, 1);
        std::vector<DrawVert> quad(6);
        const float xyuv[][4] = {{0, 0, 0, 1}, {1, 0, 1, 1}, {1, 1, 1, 0},
                                 {0, 0, 0, 1}, {1, 1, 1, 0}, {0, 1, 0, 0}};
        for (size_t i = 0; i < quad.size(); ++i) {
            quad[i].x = xyuv[i][0]; quad[i].y = xyuv[i][1];
            quad[i].u = xyuv[i][2]; quad[i].v = xyuv[i][3];
        }
        DrawProgram program;
        program.id = DrawProgram::Palette4bOverlay;
        program.frontIndex = frontId;
        program.backPalette = backPalette;
        program.frontPalette = frontPalette;
        program.backWidth = 8;
        program.frontScaleX = 2;
        program.frontScaleY = 1;
        std::vector<uint8_t> pixels;
        draw.addClear(0, 0, 0, 1);
        draw.addTriangles(backId, quad, 0, 1, 0, 1, 0, 0, {}, {}, {}, program);
        draw.flush(32, 32, 0, 1, 0, 1, &pixels, false);
        auto pixel = [&](int x, int y, int c) { return pixels[((size_t)y * 32 + x) * 4 + c]; };
        ok = pixels.size() == 32 * 32 * 4 &&
             pixel(8, 16, 0) > 240 && pixel(8, 16, 1) > 110 && pixel(8, 16, 1) < 145 &&
             pixel(8, 16, 2) < 10 &&
             pixel(12, 16, 0) < 10 &&
             pixel(12, 16, 1) > 45 && pixel(12, 16, 1) < 80 &&
             pixel(12, 16, 2) > 45 && pixel(12, 16, 2) < 80 &&
             pixel(12, 16, 3) > 175 && pixel(12, 16, 3) < 205 &&
             pixel(2, 16, 0) == 0 && pixel(2, 16, 1) == 0 && pixel(2, 16, 2) == 0;
        if (!ok && pixels.size() == 32 * 32 * 4)
            std::fprintf(stderr, "overlay samples: (%d,%d,%d,%d) (%d,%d,%d,%d) (%d,%d,%d,%d)\n",
                         pixel(8,16,0), pixel(8,16,1), pixel(8,16,2), pixel(8,16,3),
                         pixel(12,16,0), pixel(12,16,1), pixel(12,16,2), pixel(12,16,3),
                         pixel(2,16,0), pixel(2,16,1), pixel(2,16,2), pixel(2,16,3));
    }
    if (draw.ready()) draw.shutdown();
    if (window) SDL_DestroyWindow(window);
    if (!ok) std::fprintf(stderr, "Palette4bOverlay shader contract failed\n");
    return ok;
}

int main() {
    if (!editorShapeContract() || !editorSelectionContract()) return 1;
    if (!saucePaletteBankContract()) return 1;
    if (!palette4bBciContract()) return 1;
    if (!localizedTimeDrawContract()) return 1;
    if (!startupTextAlignmentContract()) return 1;
    gmMachine machine;
    g_machine = &machine;
    g_fontLoaded = true;
    g_font.glyphs['A'].adv = 0.5f;
    auto* list = machine.AllocTableObject();
    list->Set(&machine, "_hostListIdx", gmVariable(0));
    bindDrawSurface(&machine, list);
    auto* info = machine.AllocTableObject();
    info->Set(&machine, "shouldDraw", gmVariable(0));
    machine.GetGlobals()->Set(&machine, "contractList", gmVariable(list));
    machine.GetGlobals()->Set(&machine, "contractInfo", gmVariable(info));
    const gmVariable debugId(machine.AllocStringObject("fixture"));
    gmVariable debugResult;
    if (failed(callMethod(machine, gmVariable(list), "setDebugID", &debugId, 1, &debugResult)) ||
        debugResult.m_type != GM_NULL) return 1;
    ensureVideoLibrary(machine);
    if (!groundMembershipContract(machine)) return 1;
    if (!groundLayerContract(machine)) return 1;
    if (!depthOrderContract(machine)) return 1;
    if (!colourInheritanceContract(machine) || !entityShaderContract(machine)) return 1;
    if (!playerGetContract(machine)) return 1;
    if (!clearScreenContract(machine)) return 1;
    if (!paletteOverlayContract(machine)) return 1;
    if (machine.ExecuteString(R"GM(
        global standaloneShape = Video.beginShape(4);
        global vertexCountsOK = standaloneShape.getNumVertices() == 0;
        standaloneShape.plotVertex(1, 2, 0);
        standaloneShape.plotVertex(3, 4, 0);
        vertexCountsOK = vertexCountsOK && standaloneShape.getNumVertices() == 2;
        standaloneShape.endShape();
        vertexCountsOK = vertexCountsOK && standaloneShape.getNumVertices() == 2;
        standaloneShape.reset();
        vertexCountsOK = vertexCountsOK && standaloneShape.getNumVertices() == 0;
        global listShape = contractList.beginShape(4);
        listShape.plotVertex(0, 0, 0);
        vertexCountsOK = vertexCountsOK && listShape.getNumVertices() == 1;
        listShape.endShape();
        vertexCountsOK = vertexCountsOK && listShape.getNumVertices() == 1;
        listShape.reset();
        vertexCountsOK = vertexCountsOK && listShape.getNumVertices() == 0;
    )GM") != 0) {
        dumpLog(machine);
        return 1;
    }
    const gmVariable vertexCountsOK = machine.GetGlobals()->Get(&machine, "vertexCountsOK");
    if (vertexCountsOK.m_type != GM_INT || !vertexCountsOK.m_value.m_int) return 1;
    auto* texture = machine.AllocTableObject();
    texture->Set(&machine, "handle", gmVariable(1));
    machine.GetGlobals()->Set(&machine, "contractTexture", gmVariable(texture));
    const gmVariable video = machine.GetGlobals()->Get(&machine, "Video");
    if (!saveTextureContract(machine, video)) return 1;
    if (failed(callMethod(machine, video, "flushStaticSurface", nullptr, 0, nullptr))) return 1;
    gmVariable viewResult;
    const gmVariable pointArgs[] = {gmVariable(1), gmVariable(2)};
    if (failed(callMethod(machine, video, "isPointInView", pointArgs, 2, &viewResult)) ||
        viewResult.m_type != GM_NULL) return 1;
    const gmVariable textureArg(texture);
    gmVariable extent;
    for (const char* axis : {"getTextureExtX", "getTextureExtY"}) {
        if (failed(callMethod(machine, video, axis, &textureArg, 1, &extent)) ||
            extent.m_type != GM_FLOAT || extent.m_value.m_float != 1.0f) return 1;
    }
    const gmVariable path(machine.AllocStringObject("missing-contract-texture.png"));
    gmVariable loaded, resize;
    if (failed(callMethod(machine, video, "getTexture", &path, 1, &loaded)) ||
        loaded.m_type != GM_TABLE ||
        failed(callMethod(machine, loaded, "getResizeFactor", nullptr, 0, &resize)) ||
        resize.m_type != GM_FLOAT || resize.m_value.m_float != 1.0f) return 1;
    auto* loading = machine.AllocTableObject();
    machine.GetGlobals()->Set(&machine, "contractLoading", gmVariable(loading));
    auto* loadingTexture = ensureLoadingTexture(&machine, loading, nullptr, 32, 64);
    if (failed(callMethod(machine, gmVariable(loadingTexture), "getResizeFactor", nullptr, 0, &resize)) ||
        resize.m_type != GM_FLOAT || resize.m_value.m_float != 1.0f) return 1;
    const gmVariable args[] = {gmVariable(1.0f), gmVariable(2.0f), gmVariable(0),
        gmVariable(machine.AllocStringObject("AA")), gmVariable(0.5f),
        gmVariable(0), gmVariable(info)};
    gmVariable result;
    if (failed(callMethod(machine, gmVariable(list), "printTranslated", args, 7, &result)) ||
        result.m_type != GM_FLOAT || result.m_value.m_float != 0.5f ||
        fieldFloat(info, &machine, "left", -1) != 1.0f ||
        fieldFloat(info, &machine, "right", -1) != 1.5f ||
        fieldFloat(info, &machine, "numLines", 0) != 1) return 1;
    gmVariable alignedArgs[] = {args[0], args[1], args[2], args[3], args[4], gmVariable(1), args[6]};
    if (failed(callMethod(machine, gmVariable(list), "print", alignedArgs, 7, nullptr)) ||
        fieldFloat(info, &machine, "left", -1) != 0.5f) {
        std::fprintf(stderr, "right-aligned text left=%g\n", fieldFloat(info, &machine, "left", -1));
        return 1;
    }
    alignedArgs[5] = gmVariable(2 | 65536);
    if (failed(callMethod(machine, gmVariable(list), "print", alignedArgs, 7, nullptr)) ||
        fieldFloat(info, &machine, "left", -1) != 0.75f) {
        std::fprintf(stderr, "center-aligned text left=%g\n", fieldFloat(info, &machine, "left", -1));
        return 1;
    }
    info->Set(&machine, "shouldDraw", gmVariable(1));
    Draw textDraw;
    g_draw = &textDraw;
    g_font.tex = 1;
    gmVariable boxedArgs[] = {gmVariable(10.0f), gmVariable(14.0f), gmVariable(0.0f),
                              gmVariable(1.0f), args[3], gmVariable(1.0f), gmVariable(1)};
    if (failed(callMethod(machine, gmVariable(list), "reset", nullptr, 0, nullptr)) ||
        failed(callMethod(machine, gmVariable(list), "print", boxedArgs, 7, nullptr))) return 1;
    auto textTris = drawListTriangles(0);
    if (textTris.empty() || textTris[0].v[0].x != 13.0f) {
        std::fprintf(stderr, "right-aligned boxed text count=%zu x=%g\n",
                     textTris.size(), textTris.empty() ? -1 : textTris[0].v[0].x);
        return 1;
    }
    boxedArgs[6] = gmVariable(2 | 65536);
    if (failed(callMethod(machine, gmVariable(list), "reset", nullptr, 0, nullptr)) ||
        failed(callMethod(machine, gmVariable(list), "print", boxedArgs, 7, nullptr))) return 1;
    textTris = drawListTriangles(0);
    if (textTris.empty() || textTris[0].v[0].x != 11.5f ||
        failed(callMethod(machine, gmVariable(list), "reset", nullptr, 0, nullptr))) {
        std::fprintf(stderr, "center-aligned boxed text count=%zu x=%g\n",
                     textTris.size(), textTris.empty() ? -1 : textTris[0].v[0].x);
        return 1;
    }
    const std::vector<float> quad = {0, 0, 1, 0, 1, 1, 0, 1};
    const std::pair<int, size_t> topologies[] = {
        {1, 4}, {258, 6}, {259, 8}, {4, 1}, {5, 2}, {6, 2}, {7, 2}};
    for (const auto& [type, count] : topologies) {
        if (failed(callMethod(machine, gmVariable(list), "reset", nullptr, 0, nullptr))) return 1;
        emitXY(list, type, quad);
        if (drawListTriangles(0).size() != count) {
            std::fprintf(stderr, "shape topology %d emitted wrong untextured triangles\n", type);
            return 1;
        }
        if (type >= 4 && type <= 7) {
            if (failed(callMethod(machine, gmVariable(list), "reset", nullptr, 0, nullptr))) return 1;
            gmVariable shapeValue = rectShape(&machine, 0, 0, 1, 1, type);
            auto* testShape = (gmTableObject*)GM_MOBJECT(&machine, shapeValue.m_value.m_ref);
            emitTexturedShape(&machine, list, testShape, 1);
            if (drawListTriangles(0).size() != count) {
                std::fprintf(stderr, "shape topology %d emitted wrong textured triangles\n", type);
                return 1;
            }
        }
    }
    if (failed(callMethod(machine, gmVariable(list), "reset", nullptr, 0, nullptr))) return 1;
    g_font.tex = 0;
    g_draw = nullptr;
    info->Set(&machine, "shouldDraw", gmVariable(0));
    rememberColour("danger_fill", {1, 0, 0, 1});
    rememberColour("danger_out", {0, 0, 1, 1});
    const gmVariable colourArgs[] = {gmVariable(0.5f),
        gmVariable(machine.AllocStringObject("danger_fill")),
        gmVariable(machine.AllocStringObject("danger_out")), gmVariable(0.25f), gmVariable(list)};
    if (failed(callFunction(machine, machine.AllocFunctionObject(gm_schemeSetInterpolated),
                            gmVariable(GM_NULL, 0), colourArgs, 5, nullptr))) return 1;
    const auto& colour = listOf(list).colors.back();
    if (std::abs(colour[0] - 1) > 0.00001f || std::abs(colour[1]) > 0.00001f ||
        std::abs(colour[2] - 1) > 0.00001f || std::abs(colour[3] - 0.25f) > 0.00001f) return 1;
    const gmVariable listArgs[] = {gmVariable(0.5f), colourArgs[1], colourArgs[2], gmVariable(0.75f)};
    if (failed(callMethod(machine, gmVariable(list), "setInterpolatedColour", listArgs, 4, nullptr)) ||
        std::abs(colour[0] - 1) > 0.00001f || std::abs(colour[1]) > 0.00001f ||
        std::abs(colour[2] - 1) > 0.00001f || std::abs(colour[3] - 0.75f) > 0.00001f) return 1;
    gmVariable objectArgs[] = {gmVariable(0.5f), makeColour(&machine, {1, 0, 0, 1}), colourArgs[2]};
    if (failed(callMethod(machine, gmVariable(list), "setInterpolatedColour", objectArgs, 3, nullptr)) ||
        std::abs(colour[0] - 1) > 0.00001f || std::abs(colour[2] - 1) > 0.00001f ||
        std::abs(colour[3] - 1) > 0.00001f) return 1;
    const gmVariable colourObjectArgs[] = {objectArgs[1], gmVariable(0.3f)};
    if (failed(callMethod(machine, gmVariable(list), "setColour", colourObjectArgs, 2, nullptr)) ||
        std::abs(colour[0] - 1) > 0.00001f || std::abs(colour[1]) > 0.00001f ||
        std::abs(colour[2]) > 0.00001f || std::abs(colour[3] - 0.3f) > 0.00001f) return 1;
    gmVariable rectArgs[] = {gmVariable(GM_NULL, 0), gmVariable(3.0f), gmVariable(4.0f),
        gmVariable(5.0f), gmVariable(4.0f), gmVariable(2.0f), gmVariable(1.0f), gmVariable(8)};
    gmVariable rect;
    auto* roundRect = machine.AllocFunctionObject(gm_drawFilledRoundRect);
    if (failed(callFunction(machine, roundRect, gmVariable(GM_NULL, 0), rectArgs, 8, &rect)) ||
        rect.m_type != GM_TABLE) return 1;
    machine.GetGlobals()->Set(&machine, "contractRect", rect);
    auto* shape = (gmTableObject*)GM_MOBJECT(&machine, rect.m_value.m_ref);
    auto* points = (gmTableObject*)GM_MOBJECT(&machine, shape->Get(&machine, "points").m_value.m_ref);
    if (points->Count() != 8 || fieldFloat(shape, &machine, "type", -1) != 5) return 1;
    gmVariable count;
    if (failed(callMethod(machine, rect, "getNumVertices", nullptr, 0, &count)) ||
        count.m_type != GM_INT || count.m_value.m_int != 8) return 1;
    auto* point = (gmTableObject*)GM_MOBJECT(&machine, points->Get(2).m_value.m_ref);
    auto* mirror = (gmTableObject*)GM_MOBJECT(&machine, points->Get(3).m_value.m_ref);
    if (std::abs(fieldFloat(point, &machine, "x", 0) - (4.0f + std::sqrt(0.5f))) > 0.00001f ||
        std::abs(fieldFloat(point, &machine, "y", 0) - (4.0f + std::sqrt(0.5f))) > 0.00001f ||
        std::abs(fieldFloat(mirror, &machine, "y", 0) - (4.0f - std::sqrt(0.5f))) > 0.00001f ||
        fieldFloat(point, &machine, "z", 0) != 5.0f) return 1;
    rectArgs[0] = rect;
    rectArgs[1] = gmVariable(8.0f);
    if (failed(callFunction(machine, roundRect, gmVariable(GM_NULL, 0), rectArgs, 8, &result)) ||
        result.m_value.m_ref != rect.m_value.m_ref ||
        shape->Get(&machine, "points").m_value.m_ref != gmVariable(points).m_value.m_ref ||
        fieldFloat(point, &machine, "x", 0) < 9.0f) return 1;
    if (failed(callFunction(machine, roundRect, gmVariable(GM_NULL, 0), rectArgs, 7, &result)) ||
        result.m_value.m_ref != rect.m_value.m_ref) return 1;
    points = (gmTableObject*)GM_MOBJECT(&machine, shape->Get(&machine, "points").m_value.m_ref);
    if (points->Count() != 62) return 1;
    rectArgs[4] = gmVariable(2.0f);
    rectArgs[5] = gmVariable(4.0f);
    rectArgs[7] = gmVariable(5);
    if (failed(callFunction(machine, roundRect, gmVariable(GM_NULL, 0), rectArgs, 8, nullptr))) return 1;
    points = (gmTableObject*)GM_MOBJECT(&machine, shape->Get(&machine, "points").m_value.m_ref);
    if (points->Count() != 6) return 1;
    point = (gmTableObject*)GM_MOBJECT(&machine, points->Get(0).m_value.m_ref);
    mirror = (gmTableObject*)GM_MOBJECT(&machine, points->Get(1).m_value.m_ref);
    if (fieldFloat(point, &machine, "x", 0) != 9.0f ||
        fieldFloat(point, &machine, "y", 0) != 3.0f ||
        fieldFloat(mirror, &machine, "y", 0) != 5.0f) return 1;
    auto* outline = machine.AllocFunctionObject(gm_drawRoundRect);
    rectArgs[0] = gmVariable(GM_NULL, 0);
    rectArgs[7] = gmVariable(8);
    if (failed(callFunction(machine, outline, gmVariable(GM_NULL, 0), rectArgs, 8, &result)) ||
        result.m_type != GM_TABLE) return 1;
    machine.GetGlobals()->Set(&machine, "contractOutline", result);
    auto* outlineShape = (gmTableObject*)GM_MOBJECT(&machine, result.m_value.m_ref);
    points = (gmTableObject*)GM_MOBJECT(&machine, outlineShape->Get(&machine, "points").m_value.m_ref);
    if (points->Count() != 9 || fieldFloat(outlineShape, &machine, "type", -1) != 258) return 1;
    point = (gmTableObject*)GM_MOBJECT(&machine, points->Get(1).m_value.m_ref);
    mirror = (gmTableObject*)GM_MOBJECT(&machine, points->Get(8).m_value.m_ref);
    if (std::abs(fieldFloat(point, &machine, "x", 0) - (8.0f + std::sqrt(0.5f))) > 0.00001f ||
        std::abs(fieldFloat(point, &machine, "y", 0) - (4.0f + 2.0f * std::sqrt(0.5f))) > 0.00001f ||
        fieldFloat(mirror, &machine, "x", 0) != 9.0f ||
        fieldFloat(mirror, &machine, "y", 0) != 4.0f) return 1;
    rectArgs[0] = result;
    rectArgs[1] = gmVariable(10.0f);
    if (failed(callFunction(machine, outline, gmVariable(GM_NULL, 0), rectArgs, 8, nullptr)) ||
        outlineShape->Get(&machine, "points").m_value.m_ref != gmVariable(points).m_value.m_ref ||
        fieldFloat(mirror, &machine, "x", 0) != 11.0f) return 1;
    auto* halfRounded = machine.AllocFunctionObject(gm_drawFilledHalfRoundRect);
    rectArgs[0] = gmVariable(GM_NULL, 0);
    if (failed(callFunction(machine, halfRounded, gmVariable(GM_NULL, 0), rectArgs, 8, &result)) ||
        result.m_type != GM_TABLE) return 1;
    machine.GetGlobals()->Set(&machine, "contractHalf", result);
    auto* halfShape = (gmTableObject*)GM_MOBJECT(&machine, result.m_value.m_ref);
    points = (gmTableObject*)GM_MOBJECT(&machine, halfShape->Get(&machine, "points").m_value.m_ref);
    if (points->Count() != 6 || fieldFloat(halfShape, &machine, "type", -1) != 5) return 1;
    point = (gmTableObject*)GM_MOBJECT(&machine, points->Get(0).m_value.m_ref);
    mirror = (gmTableObject*)GM_MOBJECT(&machine, points->Get(4).m_value.m_ref);
    if (fieldFloat(point, &machine, "x", 0) != 11.0f ||
        fieldFloat(point, &machine, "y", 0) != 6.0f ||
        std::abs(fieldFloat(mirror, &machine, "x", 0) - (10.0f - std::sqrt(0.5f))) > 0.00001f ||
        std::abs(fieldFloat(mirror, &machine, "y", 0) - (5.0f + std::sqrt(0.5f))) > 0.00001f) return 1;
    rectArgs[0] = result;
    rectArgs[1] = gmVariable(12.0f);
    if (failed(callFunction(machine, halfRounded, gmVariable(GM_NULL, 0), rectArgs, 8, nullptr)) ||
        halfShape->Get(&machine, "points").m_value.m_ref != gmVariable(points).m_value.m_ref ||
        fieldFloat(point, &machine, "x", 0) != 13.0f) return 1;
    return 0;
}
