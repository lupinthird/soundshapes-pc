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
    auto* points = machine.AllocTableObject();
    machine.GetGlobals()->Set(&machine, "centroidPoints", gmVariable(points));
    points->Set(&machine, 0, makeVec(&machine, 0, 6));
    points->Set(&machine, 1, makeVec(&machine, 3, 0));
    points->Set(&machine, 2, makeVec(&machine, 9, -3));
    auto centroid = [&](int count, float expectedX, float expectedY) {
        const gmVariable args[] = {gmVariable(points), gmVariable(count)};
        gmVariable result;
        float x, y;
        return !failed(callFunction(machine, machine.AllocFunctionObject(gm_getCentroid),
                                    gmVariable(GM_NULL, 0), args, 2, &result)) &&
            vecXY(&machine, result, x, y) &&
            ((std::isnan(expectedX) && std::isnan(x)) || std::abs(x - expectedX) < 0.00001f) &&
            ((std::isnan(expectedY) && std::isnan(y)) || std::abs(y - expectedY) < 0.00001f);
    };
    const float nan = std::numeric_limits<float>::quiet_NaN();
    if (!centroid(3, 4, 1) || !centroid(2, 1.5f, 3) || !centroid(0, nan, nan)) return 1;
    points->Set(&machine, 1, gmVariable(2));
    const gmVariable invalid[] = {gmVariable(points), gmVariable(2)};
    if (!failed(callFunction(machine, machine.AllocFunctionObject(gm_getCentroid),
                             gmVariable(GM_NULL, 0), invalid, 2, nullptr))) return 1;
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
    g_retailRandom.seed(1);
    auto randomCall = [&](gmCFunction fn, const gmVariable* args, int count, gmVariable& result) {
        return !failed(callFunction(machine, machine.AllocFunctionObject(fn),
                                    gmVariable(GM_NULL, 0), args, count, &result));
    };
    gmVariable randomResult;
    const gmVariable reversed[] = {gmVariable(9), gmVariable(3)};
    if (!randomCall(gm_globalRandomInteger, reversed, 2, randomResult) ||
        randomResult.m_type != GM_INT || randomResult.m_value.m_int != 7) return 1;
    const gmVariable realBounds[] = {gmVariable(8.0f), gmVariable(-2.0f)};
    const float secondUnit = static_cast<float>(uint32_t(4282876139u)) * 0x1p-32f;
    if (!randomCall(gm_globalRandomReal, realBounds, 2, randomResult) ||
        randomResult.m_type != GM_FLOAT ||
        randomResult.m_value.m_float != std::fma(secondUnit, -10.0f, 8.0f)) return 1;
    if (!randomCall(gm_globalRandomBoolean, nullptr, 0, randomResult) ||
        randomResult.m_type != GM_INT || randomResult.m_value.m_int != 0 ||
        !randomCall(gm_globalRandomSign, nullptr, 0, randomResult) ||
        randomResult.m_type != GM_FLOAT || randomResult.m_value.m_float != -1.0f ||
        !randomCall(gm_globalRandomBoolean, nullptr, 0, randomResult) ||
        randomResult.m_value.m_int != 1) return 1;
    g_retailRandom.seed(1);
    const gmVariable singleton[] = {gmVariable(16777217), gmVariable(16777217)};
    if (!randomCall(gm_globalRandomInteger, singleton, 2, randomResult) ||
        randomResult.m_value.m_int != 16777217 ||
        !randomCall(gm_globalRandomReal, nullptr, 0, randomResult) ||
        randomResult.m_value.m_float != secondUnit) return 1;
    if (randomCall(gm_globalRandomReal, singleton, 1, randomResult)) return 1;
    g_gameRandom.seed(1);
    g_retailRandom.seed(1);
    const float firstUnit = static_cast<float>(uint32_t(1791095845u)) * 0x1p-32f;
    if (!randomCall(gm_randReal, nullptr, 0, randomResult) ||
        randomResult.m_type != GM_FLOAT || randomResult.m_value.m_float != firstUnit ||
        !randomCall(gm_globalRandomReal, nullptr, 0, randomResult) ||
        randomResult.m_value.m_float != firstUnit ||
        !randomCall(gm_randSign, nullptr, 0, randomResult) ||
        randomResult.m_type != GM_FLOAT || randomResult.m_value.m_float != -1.0f) return 1;
    g_gameRandom.seed(1);
    const gmVariable fourBounds[] = {gmVariable(10), gmVariable(20), gmVariable(0.25f), gmVariable(0.5f)};
    if (!randomCall(gm_randReal, fourBounds, 4, randomResult) ||
        randomResult.m_value.m_float != std::fma(10.0f, std::fma(firstUnit, 0.25f, 0.25f), 10.0f))
        return 1;
    g_gameRandom.seed(1);
    const gmVariable magnitude(4.0f);
    if (!randomCall(gm_randSignAndReal, &magnitude, 1, randomResult) ||
        randomResult.m_type != GM_FLOAT || randomResult.m_value.m_float != -firstUnit * 4.0f) return 1;
    g_gameRandom.seed(1);
    if (!randomCall(gm_randBool, nullptr, 0, randomResult) ||
        randomResult.m_type != GM_INT || randomResult.m_value.m_int != 1) return 1;
    g_gameRandom.seed(1);
    const gmVariable exponential[] = {gmVariable(10), gmVariable(-2.0f), gmVariable(2)};
    if (!randomCall(gm_randRealExp, exponential, 3, randomResult) ||
        randomResult.m_type != GM_FLOAT ||
        randomResult.m_value.m_float != std::fma(std::pow(firstUnit, 2.0f), -12.0f, 10.0f) ||
        !randomCall(gm_randReal, nullptr, 0, randomResult) ||
        randomResult.m_value.m_float != secondUnit ||
        randomCall(gm_randRealExp, exponential, 2, randomResult)) return 1;
    gmVariable object;
    if (!randomCall(gm_randomObject, nullptr, 0, object) || object.m_type != GM_TABLE) return 1;
    machine.GetGlobals()->Set(&machine, "contractRandom", object);
    auto randomMethod = [&](const char* name, const gmVariable* args, int count) {
        return !failed(callMethod(machine, object, name, args, count, &randomResult));
    };
    if (!randomMethod("getOriginalSeed", nullptr, 0) || randomResult.m_type != GM_INT ||
        randomResult.m_value.m_int != 1 ||
        !randomMethod("getNext", nullptr, 0) || randomResult.m_value.m_float != firstUnit ||
        !randomMethod("reset", nullptr, 0) ||
        !randomMethod("getNextInt", reversed, 2) ||
        randomResult.m_type != GM_FLOAT || randomResult.m_value.m_float != 7.0f ||
        !randomMethod("reset", nullptr, 0)) return 1;
    const gmVariable gaussianArgs[] = {gmVariable(2.0f), gmVariable(3.0f)};
    const float x = std::fma(static_cast<float>(uint32_t(3093770124u)) * 0x1p-32f, 2.0f, -1.0f);
    const float y = std::fma(static_cast<float>(uint32_t(4005303368u)) * 0x1p-32f, 2.0f, -1.0f);
    const float radius = std::fma(x, x, y * y);
    const float scale = std::sqrt((-2.0f * std::log(radius)) / radius);
    if (!randomMethod("getNextGaussian", gaussianArgs, 2) ||
        randomResult.m_type != GM_FLOAT || randomResult.m_value.m_float != std::fma(3.0f, scale * x, 2.0f) ||
        !randomMethod("getNextGaussian", gaussianArgs, 2) ||
        randomResult.m_value.m_float != std::fma(3.0f, scale * y, 2.0f) ||
        !randomMethod("getNext", nullptr, 0) ||
        randomResult.m_value.m_float != static_cast<float>(uint32_t(491263u)) * 0x1p-32f) return 1;
    if (!randomMethod("reset", nullptr, 0) ||
        !randomMethod("getNextGaussian", gaussianArgs, 2) ||
        !randomMethod("reset", nullptr, 0) ||
        !randomMethod("getNext", nullptr, 0) || randomResult.m_value.m_float != firstUnit) return 1;
    machine.CollectGarbage(true);
    if (!randomMethod("getNext", nullptr, 0) || randomResult.m_value.m_float != secondUnit) return 1;
    const gmVariable seed(-17);
    gmVariable seeded;
    if (!randomCall(gm_randomObject, &seed, 1, seeded) || seeded.m_type != GM_TABLE ||
        failed(callMethod(machine, seeded, "getOriginalSeed", nullptr, 0, &randomResult)) ||
        randomResult.m_type != GM_INT || randomResult.m_value.m_int != -17) return 1;
    return 0;
}
