#define main soundshapes_host_entry
#include "../src/gm_run.cpp"
#undef main

int main() {
    gmMachine machine;
    constexpr float tau = 6.283185482025146484375f;
    auto check = [&](gmCFunction function, float from, float to, float expected) {
        const gmVariable args[] = {gmVariable(from), gmVariable(to)};
        gmVariable result;
        return !failed(callFunction(machine, machine.AllocFunctionObject(function),
                                    gmVariable(GM_NULL, 0), args, 2, &result)) &&
            result.m_type == GM_FLOAT && std::abs(result.m_value.m_float - expected) < 0.00001f;
    };
    if (!check(gm_angleDistancePositive, 6, 0.25f, tau - 5.75f) ||
        !check(gm_angleDistanceNegative, 6, 0.25f, 5.75f) ||
        !check(gm_angleDistancePositive, 0, tau * 2 + 0.5f, 0.5f) ||
        !check(gm_angleDistanceNegative, 0, 0, 0) ||
        !check(gm_angleDistancePositive, -0.5f, 0.5f, 1)) return 1;
    const gmVariable vector = makeVec(&machine, 0, -1);
    gmVariable angle;
    if (failed(callFunction(machine, machine.AllocFunctionObject(gm_angleRad360),
                            gmVariable(GM_NULL, 0), &vector, 1, &angle)) ||
        angle.m_type != GM_FLOAT || std::abs(angle.m_value.m_float - tau * 0.75f) > 0.00001f)
        return 1;
    machine.RegisterLibraryFunction("distanceLine", gm_closestDistanceFromLine);
    machine.RegisterLibraryFunction("distanceSegment", gm_closestDistanceFromLine, nullptr,
                                    (const void*)(intptr_t)1);
    auto distance = [&](const char* name, float dx, float dy, float px, float py, float expected) {
        const gmVariable args[] = {makeVec(&machine, 1, 2), makeVec(&machine, dx, dy),
                                   makeVec(&machine, px, py)};
        gmVariable result;
        const gmVariable function = machine.GetGlobals()->Get(&machine, name);
        if (function.m_type != GM_FUNCTION) return false;
        return !failed(callFunction(machine, (gmFunctionObject*)GM_MOBJECT(&machine, function.m_value.m_ref),
                                    gmVariable(GM_NULL, 0), args, 3, &result)) &&
            result.m_type == GM_FLOAT && std::abs(result.m_value.m_float - expected) < 0.00001f;
    };
    if (!distance("distanceLine", 2, 0, 5, 5, 3) ||
        !distance("distanceSegment", 2, 0, 5, 5, std::sqrt(13.0f)) ||
        !distance("distanceSegment", 0, 0, 4, 6, 5) ||
        !distance("distanceSegment", 2, 0, 0, 2, 1)) return 1;
    auto checkTime = [&](gmCFunction function, float milliseconds, float expected) {
        const gmVariable arg(milliseconds);
        gmVariable result;
        return !failed(callFunction(machine, machine.AllocFunctionObject(function),
                                    gmVariable(GM_NULL, 0), &arg, 1, &result)) &&
            result.m_type == GM_FLOAT && std::abs(result.m_value.m_float - expected) < 0.0001f;
    };
    if (!checkTime(gm_getMinutes, 90000, 1.5f) ||
        !checkTime(gm_getSeconds, 90000, 30) ||
        !checkTime(gm_getSeconds, -90000, -30) ||
        !checkTime(gm_getSeconds, 61250, 1.25f)) return 1;
    return 0;
}
