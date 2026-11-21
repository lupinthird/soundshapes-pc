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
    if (animDuration(g_hostAnims[0]) != 100 || getInt("getNumFrames") != 3) return fail(__LINE__);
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
    return 0;
}
