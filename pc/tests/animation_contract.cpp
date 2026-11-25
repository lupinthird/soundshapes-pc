#define main soundshapes_host_entry
#include "../src/gm_run.cpp"
#undef main

int main() {
    auto fail = [](int line) { std::fprintf(stderr, "animation contract failed at line %d\n", line); return 1; };
    gmMachine machine;
    g_machine = &machine;
    Draw draw;
    g_draw = &draw;
    HostAnim animation;
    animation.frames = {1, 2};
    animation.playMs = 100;
    g_hostAnims.push_back(animation);
    auto* anim = machine.AllocTableObject();
    anim->Set(&machine, "_hostAnim", gmVariable(0));
    bindHostAnimMethods(&machine, anim);
    auto* list = machine.AllocTableObject();
    list->Set(&machine, "_hostListIdx", gmVariable(0));
    bindDrawSurface(&machine, list);
    listOf(list).retained = true;
    machine.GetGlobals()->Set(&machine, "testAnim", gmVariable(anim));
    machine.GetGlobals()->Set(&machine, "testList", gmVariable(list));
    const gmVariable animValue(anim), listValue(list);
    auto call = [&](gmVariable receiver, const char* method, const gmVariable* args = nullptr, int count = 0) {
        return !failed(callMethod(machine, receiver, method, args, count, nullptr));
    };
    auto hidden = [&]() {
        gmVariable result;
        return !failed(callMethod(machine, animValue, "isHidden", nullptr, 0, &result)) &&
            result.m_type == GM_INT && result.m_value.m_int != 0;
    };
    auto drawCount = [&]() {
        if (!call(listValue, "reset") || !call(listValue, "drawAnimation", &animValue, 1)) return size_t(-1);
        return drawListTriangles(0).size();
    };
    HostAnim banked;
    banked.path = "palette-bank-contract";
    banked.frames = {1};
    indexedDefaultPalette(banked.pal);
    const int firstBankId = (int)g_hostAnims.size();
    g_hostAnims.push_back(banked);
    g_hostAnims.push_back(banked);
    banked.path = "other-palette-contract";
    g_hostAnims.push_back(banked);
    auto* bankRoots = machine.AllocTableObject();
    machine.GetGlobals()->Set(&machine, "bankRoots", gmVariable(bankRoots));
    for (int i = 0; i < 3; ++i) {
        auto* table = machine.AllocTableObject();
        table->Set(&machine, "_hostAnim", gmVariable(firstBankId + i));
        bindHostAnimMethods(&machine, table);
        bankRoots->Set(&machine, i, gmVariable(table));
    }
    const gmVariable firstBank = bankRoots->Get(0), secondBank = bankRoots->Get(1);
    rememberColour("contract_bank_red", {1, 0, 0, 1});
    rememberColour("contract_bank_blue", {0, 0, 1, 1});
    const gmVariable redArgs[] = {firstBank, gmVariable(machine.AllocStringObject("contract_bank_red")),
                                  gmVariable(machine.AllocStringObject("contract_bank_red"))};
    if (failed(callFunction(machine, machine.AllocFunctionObject(gm_setAnimationPaletteColour),
                            gmVariable(GM_NULL, 0), redArgs, 3, nullptr))) return fail(__LINE__);
    syncAnimationPalette(g_hostAnims[firstBankId + 1]);
    syncAnimationPalette(g_hostAnims[firstBankId + 2]);
    if (g_hostAnims[firstBankId + 1].pal[1][0] != 255 ||
        g_hostAnims[firstBankId + 1].pal[1][2] != 0 ||
        g_hostAnims[firstBankId + 2].pal[1][2] != 255) return fail(__LINE__);
    const gmVariable bankOne(1), bankZero(0);
    if (!call(firstBank, "setPaletteBank", &bankOne, 1) ||
        g_hostAnims[firstBankId].pal[1][3] != 0) return fail(__LINE__);
    const gmVariable blueArgs[] = {firstBank, gmVariable(machine.AllocStringObject("contract_bank_blue")),
                                   gmVariable(machine.AllocStringObject("contract_bank_blue"))};
    if (failed(callFunction(machine, machine.AllocFunctionObject(gm_setAnimationPaletteColour),
                            gmVariable(GM_NULL, 0), blueArgs, 3, nullptr)) ||
        !call(secondBank, "setPaletteBank", &bankOne, 1) ||
        g_hostAnims[firstBankId + 1].pal[1][2] != 255 ||
        !call(firstBank, "setPaletteBank", &bankZero, 1) ||
        g_hostAnims[firstBankId].pal[1][0] != 255 ||
        g_hostAnims[firstBankId].pal[1][2] != 0) return fail(__LINE__);
    const gmVariable interpolated[] = {firstBank, gmVariable(2.0f), redArgs[1], blueArgs[1],
                                       gmVariable(-1.0f), redArgs[1], blueArgs[1]};
    if (failed(callFunction(machine, machine.AllocFunctionObject(gm_setInterpolatedAnimationPaletteColour),
                            gmVariable(GM_NULL, 0), interpolated, 7, nullptr)) ||
        g_hostAnims[firstBankId].pal[6][0] != 255 || g_hostAnims[firstBankId].pal[6][2] != 0 ||
        g_hostAnims[firstBankId].pal[1][0] != 0 || g_hostAnims[firstBankId].pal[1][2] != 255 ||
        failed(callFunction(machine, machine.AllocFunctionObject(gm_setAnimationPaletteColour),
                            gmVariable(GM_NULL, 0), redArgs, 3, nullptr))) return fail(__LINE__);
    const gmVariable yes(1), no(0);
    if (hidden() || drawCount() != 2 ||
        !call(animValue, "setIsHidden", &yes, 1) || !hidden() || drawCount() != 0 ||
        !call(animValue, "setIsHidden", &no, 1) || hidden() || drawCount() != 2 ||
        !call(animValue, "playOnceHide", &no, 1) || hidden()) return fail(__LINE__);
    if (!call(animValue, "setIsHidden", &yes, 1) || !drawListTriangles(0).empty() ||
        !call(animValue, "setIsHidden", &no, 1) || drawListTriangles(0).size() != 2) return fail(__LINE__);
    auto* parent = machine.AllocTableObject();
    parent->Set(&machine, "_hostListIdx", gmVariable(1));
    bindDrawSurface(&machine, parent);
    machine.GetGlobals()->Set(&machine, "testParent", gmVariable(parent));
    if (!call(gmVariable(parent), "callDrawList", &listValue, 1) ||
        drawListTriangles(1).size() != 2 ||
        !call(animValue, "setIsHidden", &yes, 1) || !drawListTriangles(1).empty() ||
        !call(animValue, "setIsHidden", &no, 1) || drawListTriangles(1).size() != 2) return fail(__LINE__);
    stepHostAnims(50);
    if (hidden() || drawListTriangles(0).at(0).tex != 2 ||
        drawListTriangles(1).at(0).tex != 2 || drawCount() != 2) return fail(__LINE__);
    stepHostAnims(50);
    if (hidden()) return fail(__LINE__);
    stepHostAnims(1);
    if (!hidden() || drawCount() != 0) return fail(__LINE__);
    if (!call(animValue, "playOnce", &yes, 1) || hidden()) return fail(__LINE__);
    stepHostAnims(101);
    if (hidden() || drawCount() != 2 ||
        !call(animValue, "setIsHidden", &yes, 1) ||
        !call(animValue, "play") || hidden() || drawCount() != 2) return fail(__LINE__);
    g_hostAnims[0].acc = 40;
    if (!call(animValue, "playOnce") || g_hostAnims[0].acc != 40 ||
        !call(animValue, "playOnce", &yes, 1) || g_hostAnims[0].acc != 0) return fail(__LINE__);
    g_hostAnims[0].acc = 40;
    if (!call(animValue, "play") || g_hostAnims[0].acc != 40 ||
        !call(animValue, "play", &yes, 1) || g_hostAnims[0].acc != 0) return fail(__LINE__);
    g_hostAnims[0].frames = {1};
    if (!call(animValue, "playOnceHide")) return fail(__LINE__);
    stepHostAnims(100);
    if (hidden()) return fail(__LINE__);
    stepHostAnims(1);
    if (!hidden()) return fail(__LINE__);
    g_hostAnims[0].frames = {1, 2};
    auto* sequence = machine.AllocTableObject();
    const gmVariable entries[] = {gmVariable(0), gmVariable(49.0f), gmVariable(1),
                                  gmVariable(50.0f), gmVariable(0), gmVariable(1.0f)};
    for (int i = 0; i < 6; ++i) sequence->Set(&machine, i, entries[i]);
    machine.GetGlobals()->Set(&machine, "testSequence", gmVariable(sequence));
    const gmVariable sequenceArgs[] = {gmVariable(0), gmVariable(sequence)};
    if (!call(animValue, "setAnimSequence", sequenceArgs, 2)) return fail(__LINE__);
    auto getInt = [&](const char* name) {
        gmVariable result;
        if (failed(callMethod(machine, animValue, name, nullptr, 0, &result)) || result.m_type != GM_INT) return -1;
        return result.m_value.m_int;
    };
    if (animDuration(g_hostAnims[0]) != 100 || getInt("getNumFrames") != 3 ||
        getInt("getNumImages") != 2) return fail(__LINE__);
    const gmVariable duration(200.0f), at98(98.0f), at198(198.0f);
    if (!call(animValue, "setPlayTime", &duration, 1) ||
        !call(animValue, "setPlayPosition", &at98, 1) || getInt("getCurrentFrame") != 1 ||
        !call(animValue, "setPlayPosition", &at198, 1) || getInt("getCurrentFrame") != 0 ||
        !call(animValue, "playOnceHide", &yes, 1)) return fail(__LINE__);
    stepHostAnims(100);
    if (getInt("getCurrentFrame") != 1 || drawListTriangles(1).at(0).tex != 2) return fail(__LINE__);
    stepHostAnims(101);
    if (!hidden() || getInt("isDone") != 0 ||
        !call(animValue, "playOnce", &yes, 1)) return fail(__LINE__);
    stepHostAnims(201);
    if (getInt("getCurrentFrame") != 0 || getInt("isDone") != 1 ||
        getInt("isPlaying") != 0 || getInt("isPaused") != 0) return fail(__LINE__);
    if (!call(animValue, "setPlayPosition", &at98, 1) ||
        getInt("isDone") != 0 || getInt("isPlaying") != 1 ||
        !call(animValue, "pause") || getInt("isDone") != 0) return fail(__LINE__);
    const gmVariable reverseEntries[] = {gmVariable(0), gmVariable(25.0f),
                                         gmVariable(1), gmVariable(75.0f)};
    auto* reverseSequence = machine.AllocTableObject();
    machine.GetGlobals()->Set(&machine, "reverseSequence", gmVariable(reverseSequence));
    for (int i = 0; i < 4; ++i) reverseSequence->Set(&machine, i, reverseEntries[i]);
    const gmVariable reverseArgs[] = {gmVariable(0), gmVariable(reverseSequence)};
    if (!call(animValue, "setAnimSequence", reverseArgs, 2) ||
        !call(animValue, "setIsReversed", &yes, 1) ||
        !call(animValue, "playOnce", &yes, 1)) return fail(__LINE__);
    if (getInt("getCurrentFrame") != 1) return fail(__LINE__);
    stepHostAnims(24);
    if (getInt("getCurrentFrame") != 1) return fail(__LINE__);
    stepHostAnims(1);
    if (getInt("getCurrentFrame") != 0 || getInt("isDone") != 0) return fail(__LINE__);
    stepHostAnims(75);
    if (getInt("getCurrentFrame") != 0 || getInt("isDone") != 1 ||
        getInt("isPaused") != 0) return fail(__LINE__);
    const gmVariable earlier(10.0f), later(150.0f);
    if (!call(animValue, "setPlayPosition", &earlier, 1) ||
        getInt("getCurrentFrame") != 1 || getInt("isPlaying") != 1 ||
        !call(animValue, "setPlayPosition", &later, 1) || getInt("isDone") != 1 ||
        g_hostAnims[0].acc != 150 || !call(animValue, "setPlayTime", &duration, 1) ||
        getInt("isDone") != 0 || getInt("isPlaying") != 1 ||
        !call(animValue, "pause") || getInt("isPaused") != 1 || getInt("isDone") != 0)
        return fail(__LINE__);
    const gmVariable second(1);
    if (!call(animValue, "setCurrentFrame", &second, 1) ||
        std::abs(g_hostAnims[0].acc - 257.5) > 0.001 ||
        getInt("getCurrentFrame") != 0) return fail(__LINE__);
    const gmVariable otherSequence[] = {gmVariable(1), gmVariable(reverseSequence)};
    const gmVariable toSecond[] = {gmVariable(1), gmVariable(0)};
    const gmVariable toFirst[] = {gmVariable(0), gmVariable(1)};
    if (!call(animValue, "setAnimSequence", otherSequence, 2) ||
        !call(animValue, "setIsReversed", &no, 1) ||
        !call(animValue, "playAnimToFrame", toSecond, 2) ||
        animDuration(g_hostAnims[0]) != 100 || getInt("getCurrentFrame") != 0 ||
        getInt("isPlaying") != 1) return fail(__LINE__);
    stepHostAnims(1);
    if (getInt("isPaused") != 1 || getInt("isDone") != 0) return fail(__LINE__);
    if (!call(animValue, "playAnimToFrame", toFirst, 2) ||
        animDuration(g_hostAnims[0]) != 200 || getInt("getCurrentFrame") != 0) return fail(__LINE__);
    stepHostAnims(50);
    if (getInt("getCurrentFrame") != 1 || getInt("isPaused") != 1) return fail(__LINE__);
    if (!call(animValue, "setDefaultAnim", &no, 1) ||
        !call(animValue, "playAnimDefault", &second, 1) ||
        g_hostAnims[0].currentSequence != 1) return fail(__LINE__);
    stepHostAnims(100);
    if (g_hostAnims[0].currentSequence != 0 || g_hostAnims[0].acc != 0 ||
        animDuration(g_hostAnims[0]) != 200 || getInt("isPlaying") != 1) return fail(__LINE__);
    if (!call(animValue, "playAnimDefault", &second, 1)) return fail(__LINE__);
    stepHostAnims(20);
    if (!call(animValue, "resumeAnimDefault", &yes, 1) ||
        !g_hostAnims[0].reversed || g_hostAnims[0].acc != 80) return fail(__LINE__);
    stepHostAnims(20);
    if (g_hostAnims[0].currentSequence != 0 || g_hostAnims[0].reversed ||
        g_hostAnims[0].acc != 0) return fail(__LINE__);
    g_animCache["owned-contract.fsa"] = 0;
    auto* owner = machine.AllocTableObject();
    auto* behavior = machine.AllocTableObject();
    machine.GetGlobals()->Set(&machine, "animationOwner", gmVariable(behavior));
    owner->Set(&machine, "_hostBehavior", gmVariable(behavior));
    behavior->Set(&machine, "Entity", gmVariable(owner));
    behavior->Set(&machine, "_hostEnabled", yes);
    bindEntityShell(&machine, owner, "animationFixture");
    installEntityBehaviorMethods(&machine, behavior);
    installProcessMethods(machine, gmVariable(behavior));
    machine.RegisterLibraryFunction("loadAnimation", gm_moduleLoadAnimation, "AnimationModule");
    machine.RegisterLibraryFunction("unloadAnimation", gm_moduleUnloadAnimation, "AnimationModule");
    machine.RegisterLibraryFunction("unloadAll", gm_moduleUnloadAllAnimations, "AnimationModule");
    const gmVariable module = machine.GetGlobals()->Get(&machine, "AnimationModule");
    const gmVariable path(machine.AllocStringObject("owned-contract.fsa"));
    gmVariable owned, preloaded;
    if (failed(callMethod(machine, gmVariable(behavior), "loadAnimation", &path, 1, &owned)) ||
        owned.m_type != GM_TABLE ||
        failed(callMethod(machine, module, "loadAnimation", &path, 1, &preloaded)) ||
        preloaded.m_type != GM_TABLE) return fail(__LINE__);
    machine.GetGlobals()->Set(&machine, "ownedAnimation", owned);
    machine.GetGlobals()->Set(&machine, "preloadedAnimation", preloaded);
    auto* ownedTable = (gmTableObject*)GM_MOBJECT(&machine, owned.m_value.m_ref);
    auto* preloadTable = (gmTableObject*)GM_MOBJECT(&machine, preloaded.m_value.m_ref);
    const int ownedId = ownedTable->Get(&machine, "_hostAnim").m_value.m_int;
    const int preloadId = preloadTable->Get(&machine, "_hostAnim").m_value.m_int;
    if (!call(owned, "setPlayTime", &duration, 1) || !call(owned, "play", &yes, 1) ||
        !call(preloaded, "setPlayTime", &duration, 1) || !call(preloaded, "play", &yes, 1))
        return fail(__LINE__);
    stepHostAnims(50);
    if (g_hostAnims[ownedId].acc != 50 || g_hostAnims[preloadId].acc != 0 ||
        !call(gmVariable(behavior), "setIsEnabled", &no, 1)) return fail(__LINE__);
    stepHostAnims(50);
    if (g_hostAnims[ownedId].acc != 50 ||
        !call(module, "unloadAnimation", &owned, 1) ||
        !call(gmVariable(behavior), "setIsEnabled", &yes, 1)) return fail(__LINE__);
    stepHostAnims(50);
    if (g_hostAnims[ownedId].acc != 100 ||
        !call(module, "unloadAll") || !call(owned, "play")) return fail(__LINE__);
    stepHostAnims(50);
    if (g_hostAnims[ownedId].acc != 100 ||
        !call(gmVariable(behavior), "setIsEnabled", &yes, 1)) return fail(__LINE__);
    stepHostAnims(50);
    if (g_hostAnims[ownedId].acc != 100 ||
        !call(gmVariable(behavior), "setIsEnabled", &no, 1) ||
        !call(gmVariable(behavior), "setIsEnabled", &yes, 1) ||
        !call(gmVariable(owner), "unloadAnimation", &owned, 1) ||
        !call(gmVariable(behavior), "setIsEnabled", &no, 1) ||
        !call(gmVariable(behavior), "setIsEnabled", &yes, 1) ||
        !call(listValue, "reset") || !call(listValue, "drawAnimation", &owned, 1))
        return fail(__LINE__);
    stepHostAnims(50);
    if (g_hostAnims[ownedId].acc != 100 || drawListTriangles(0).size() != 2)
        return fail(__LINE__);
    gmVariable another;
    if (failed(callMethod(machine, gmVariable(behavior), "loadAnimation", &path, 1, &another)) ||
        another.m_type != GM_TABLE || !call(another, "play", &yes, 1)) return fail(__LINE__);
    machine.GetGlobals()->Set(&machine, "anotherAnimation", another);
    auto* anotherTable = (gmTableObject*)GM_MOBJECT(&machine, another.m_value.m_ref);
    const int anotherId = anotherTable->Get(&machine, "_hostAnim").m_value.m_int;
    stepHostAnims(20);
    if (g_hostAnims[anotherId].acc != 20 ||
        !call(gmVariable(behavior), "unloadAnimationAll") ||
        !call(gmVariable(behavior), "setIsEnabled", &no, 1) ||
        !call(gmVariable(behavior), "setIsEnabled", &yes, 1)) return fail(__LINE__);
    stepHostAnims(20);
    if (g_hostAnims[anotherId].acc != 20) return fail(__LINE__);
    HostAnim boundaryAnim;
    boundaryAnim.frames = {1, 2};
    const int boundaryId = (int)g_hostAnims.size();
    g_hostAnims.push_back(boundaryAnim);
    auto* boundaryTable = machine.AllocTableObject();
    boundaryTable->Set(&machine, "_hostAnim", gmVariable(boundaryId));
    bindHostAnimMethods(&machine, boundaryTable);
    machine.GetGlobals()->Set(&machine, "boundaryAnimation", gmVariable(boundaryTable));
    if (!call(gmVariable(boundaryTable), "setPlayTime", &duration, 1) ||
        !call(gmVariable(boundaryTable), "setCurrentFrame", &no, 1) ||
        std::abs(g_hostAnims[boundaryId].acc - 5.0) > 0.0001 ||
        g_hostAnims[boundaryId].cur != 0 ||
        !call(gmVariable(boundaryTable), "setCurrentFrame", &second, 1) ||
        std::abs(g_hostAnims[boundaryId].acc - 505.0) > 0.0001 ||
        g_hostAnims[boundaryId].cur != 1 ||
        !call(gmVariable(boundaryTable), "setIsReversed", &yes, 1) ||
        !call(gmVariable(boundaryTable), "setCurrentFrame", &no, 1) ||
        g_hostAnims[boundaryId].cur != 1 ||
        !call(gmVariable(boundaryTable), "setIsReversed", &no, 1)) return fail(__LINE__);
    auto* boundarySequence = machine.AllocTableObject();
    machine.GetGlobals()->Set(&machine, "boundarySequence", gmVariable(boundarySequence));
    const gmVariable boundaryEntries[] = {gmVariable(0), gmVariable(5.0f),
                                           gmVariable(1), gmVariable(20.0f)};
    for (int i = 0; i < 4; ++i) boundarySequence->Set(&machine, i, boundaryEntries[i]);
    const gmVariable boundaryArgs[] = {gmVariable(0), gmVariable(boundarySequence)};
    const gmVariable boundaryTime(4.999999523162842f);
    if (!call(gmVariable(boundaryTable), "setAnimSequence", boundaryArgs, 2) ||
        !call(gmVariable(boundaryTable), "setPlayPosition", &boundaryTime, 1) ||
        g_hostAnims[boundaryId].cur != 1 ||
        !call(gmVariable(boundaryTable), "setCurrentFrame", &second, 1) ||
        std::abs(g_hostAnims[boundaryId].acc - 207.99998939037323) > 0.000001)
        return fail(__LINE__);
    if (std::getenv("SS_CONTRACT_GL")) {
        if (!SDL_Init(SDL_INIT_VIDEO)) return fail(__LINE__);
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 3);
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
        SDL_Window* window = SDL_CreateWindow("Animation palette contract", 16, 16, SDL_WINDOW_OPENGL | SDL_WINDOW_HIDDEN);
        if (!window || !draw.init(window)) return fail(__LINE__);
        for (int i = 0; i < 2; ++i) {
            auto& item = g_hostAnims[firstBankId + i];
            item.indexed = true;
            item.frames = {0};
            item.index.push_back({0x11});
            item.paletteBits = {4};
            item.frameW = {1};
            item.frameH = {1};
        }
        if (!call(secondBank, "setPaletteBank", &bankZero, 1)) return fail(__LINE__);
        auto* immediate = machine.AllocTableObject();
        immediate->Set(&machine, "_hostListIdx", gmVariable(2));
        bindDrawSurface(&machine, immediate);
        auto* retained = machine.AllocTableObject();
        retained->Set(&machine, "_hostListIdx", gmVariable(3));
        bindDrawSurface(&machine, retained);
        listOf(retained).retained = true;
        machine.GetGlobals()->Set(&machine, "bankImmediate", gmVariable(immediate));
        machine.GetGlobals()->Set(&machine, "bankRetained", gmVariable(retained));
        if (!call(gmVariable(immediate), "drawAnimation", &firstBank, 1) ||
            !call(gmVariable(immediate), "drawAnimation", &secondBank, 1) ||
            !call(gmVariable(retained), "drawAnimation", &firstBank, 1)) return fail(__LINE__);
        const auto initial = drawListTriangles(2);
        if (initial.size() != 4 || initial[0].tex <= 0 ||
            initial[2].tex <= 0 || initial[0].tex == initial[2].tex ||
            initial[0].program.palette <= 0 ||
            initial[0].program.palette != initial[2].program.palette) return fail(__LINE__);
        const gmVariable sharedBlueArgs[] = {secondBank, blueArgs[1], blueArgs[2]};
        if (failed(callFunction(machine, machine.AllocFunctionObject(gm_setAnimationPaletteColour),
                                gmVariable(GM_NULL, 0), sharedBlueArgs, 3, nullptr))) return fail(__LINE__);
        const auto updated = drawListTriangles(3);
        const auto saved = drawListTriangles(2);
        if (updated.size() != 2 || updated[0].tex != initial[0].tex ||
            updated[0].program.palette == initial[0].program.palette ||
            saved[0].tex != initial[0].tex || saved[2].tex != initial[2].tex ||
            saved[0].program.palette != updated[0].program.palette ||
            saved[2].program.palette != updated[0].program.palette)
            return fail(__LINE__);
        auto renderBoth = [&](const RecTri& left, const RecTri& right, int red, int blue) {
            const RecTri* triangles[] = {&left, &right};
            draw.clearCommands();
            draw.addClear(0, 0, 0, 1);
            for (int q = 0; q < 2; ++q) {
                const float x0 = q == 0 ? -1.0f : 0.0f;
                const float x1 = q == 0 ? 0.0f : 1.0f;
                const float xyuv[][4] = {{x0, -1, 0, 0.5f}, {x1, -1, 1, 0.5f},
                                         {x1, 1, 1, 0.5f}, {x0, -1, 0, 0.5f},
                                         {x1, 1, 1, 0.5f}, {x0, 1, 0, 0.5f}};
                std::vector<DrawVert> quad(6);
                for (int i = 0; i < 6; ++i) {
                    quad[(size_t)i].x = xyuv[i][0];
                    quad[(size_t)i].y = xyuv[i][1];
                    quad[(size_t)i].u = xyuv[i][2];
                    quad[(size_t)i].v = xyuv[i][3];
                }
                DrawProgram program = triangles[q]->program;
                program.z = 0;
                draw.addTriangles(triangles[q]->tex, quad, -1, 1, -1, 1, 0, 0, {}, {}, {}, program);
            }
            std::vector<uint8_t> pixels;
            int width = 0, height = 0;
            if (!draw.capture(pixels, width, height)) return false;
            auto matches = [&](int x) {
                const size_t pixel = ((size_t)(height / 2) * (size_t)width + (size_t)x) * 4;
                return std::abs((int)pixels[pixel] - red) < 8 &&
                    std::abs((int)pixels[pixel + 2] - blue) < 8 &&
                    pixels[pixel + 3] > 240;
            };
            return matches(width / 4) && matches(width * 3 / 4);
        };
        if (!renderBoth(initial[0], initial[2], 255, 0) ||
            !renderBoth(updated[0], saved[2], 0, 255))
            return fail(__LINE__);
        draw.shutdown();
        SDL_DestroyWindow(window);
        SDL_Quit();
    }
    return 0;
}
