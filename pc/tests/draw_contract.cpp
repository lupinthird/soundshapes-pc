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
            shaderEntity.getVertexShaderParamIndex(1, "aMissing") == -1;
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
        shaderList.setVertexShaderParam(shaderEntity, 0, shaderEntity.getVertexShaderParamIndex(0, "aHitPulsePerc"), 1);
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

int main() {
    if (!editorShapeContract() || !editorSelectionContract()) return 1;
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
    if (!depthOrderContract(machine)) return 1;
    if (!colourInheritanceContract(machine) || !entityShaderContract(machine)) return 1;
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
