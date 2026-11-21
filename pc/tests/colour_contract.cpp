#define main soundshapes_host_entry
#include "../src/gm_run.cpp"
#undef main

int main() {
    gmMachine machine;
    gmVariable colour = makeColour(&machine, {0.25f, 0.5f, 0.75f, 0.4f});
    machine.GetGlobals()->Set(&machine, "colour", colour);
    auto invoke = [&](gmVariable object, const char* method, const gmVariable* args, int count, gmVariable* result = nullptr) {
        return !failed(callMethod(machine, object, method, args, count, result));
    };
    auto getFloat = [&](gmVariable object, const char* method, float expected) {
        gmVariable result;
        if (!invoke(object, method, nullptr, 0, &result) || result.m_type != GM_FLOAT ||
            std::abs(result.m_value.m_float - expected) > 0.00001f) {
            std::fprintf(stderr, "%s expected %.6f\n", method, expected);
            return false;
        }
        return true;
    };
    auto set = [&](gmVariable object, const char* method, float value) {
        gmVariable arg(value);
        return invoke(object, method, &arg, 1);
    };
    auto checkRgb = [&](gmVariable object, float r, float g, float b) {
        return getFloat(object, "getRed", r) && getFloat(object, "getGreen", g) &&
               getFloat(object, "getBlue", b) && getFloat(object, "getAlpha", 0.4f);
    };
    gmVariable result;
    if (!getFloat(colour, "getBrightness", std::sqrt(0.875f) / std::sqrt(3.0f)) ||
        !getFloat(colour, "getHue", 7.0f / 12.0f) ||
        !getFloat(colour, "getSaturation", 0.5f) ||
        !getFloat(colour, "getLightness", 0.5f) ||
        !invoke(colour, "getGreenIndexed", nullptr, 0, &result) ||
        result.m_type != GM_INT || result.m_value.m_int != 127 ||
        !set(colour, "setRed", -1.0f) || !set(colour, "setGreen", 2.0f) ||
        !set(colour, "setBlueIndexed", 127.9f) ||
        !checkRgb(colour, 0.0f, 1.0f, 127.0f / 255.0f)) return 1;

    gmVariable hsl[] = {gmVariable(0.0f), gmVariable(1.0f), gmVariable(0.5f)};
    if (!invoke(colour, "setHSL", hsl, 3) || !checkRgb(colour, 1, 0, 0) ||
        !getFloat(colour, "getSaturation", 1)) return 1;
    hsl[0] = gmVariable(-1.0f / 3.0f);
    if (!invoke(colour, "setHSL", hsl, 3) || !checkRgb(colour, 0, 0, 1) ||
        !getFloat(colour, "getHue", 2.0f / 3.0f)) return 1;
    hsl[1] = gmVariable(0.0f);
    hsl[2] = gmVariable(0.3f);
    if (!invoke(colour, "setHSL", hsl, 3) || !checkRgb(colour, 0.3f, 0.3f, 0.3f) ||
        !getFloat(colour, "getSaturation", 0)) return 1;

    gmVariable amount(0.5f);
    if (!invoke(colour, "makeWithShade", &amount, 1, &result)) return 1;
    machine.GetGlobals()->Set(&machine, "copy", result);
    if (!checkRgb(result, 0.65f, 0.65f, 0.65f) || !checkRgb(colour, 0.3f, 0.3f, 0.3f) ||
        !set(result, "shade", 0.5f) || !checkRgb(result, 0.325f, 0.325f, 0.325f) ||
        !set(colour, "setIntensity", 4.0f) || !checkRgb(colour, 1.2f, 1.2f, 1.2f) ||
        !getFloat(colour, "getBrightness", 1.0f) ||
        !invoke(colour, "makeAsGrayscale", nullptr, 0, &result)) return 1;
    machine.GetGlobals()->Set(&machine, "copy", result);
    const float gray = std::sqrt(3.0f * 1.2f * 1.2f);
    if (!checkRgb(result, gray, gray, gray) || !invoke(colour, "makeGrayscale", nullptr, 0) ||
        !checkRgb(colour, gray, gray, gray) ||
        !invoke(colour, "makeWithIntensity", &amount, 1, &result)) return 1;
    machine.GetGlobals()->Set(&machine, "copy", result);
    if (!checkRgb(result, gray * 0.5f, gray * 0.5f, gray * 0.5f) ||
        !checkRgb(colour, gray, gray, gray)) return 1;

    rememberColour("debug", {0.1f, 0.2f, 0.3f, 0.4f});
    rememberColour("danger_fill", {0.2f, 0.4f, 0.6f, 0.4f});
    rememberColour("s17_danger_fill", {0.6f, 0.4f, 0.2f, 0.4f});
    activateColourScheme(17);
    auto schemeCall = [&](gmCFunction function, const char* name, gmVariable& out) {
        const gmVariable arg(machine.AllocStringObject(name));
        return !failed(callFunction(machine, machine.AllocFunctionObject(function),
                                    gmVariable(GM_NULL, 0), &arg, 1, &out));
    };
    if (!schemeCall(gm_schemeGetId, "danger_fill", result) || result.m_type != GM_INT ||
        result.m_value.m_int != 25 || !schemeCall(gm_schemeGetId, "missing", result) ||
        result.m_type != GM_INT || result.m_value.m_int != 0 ||
        !schemeCall(gm_schemeGetColour, "danger_fill", result)) return 1;
    machine.GetGlobals()->Set(&machine, "copy", result);
    if (!checkRgb(result, 0.6f, 0.4f, 0.2f) ||
        !set(result, "setRed", 1.0f) ||
        !schemeCall(gm_schemeGetColour, "danger_fill", result)) return 1;
    machine.GetGlobals()->Set(&machine, "copy", result);
    if (!checkRgb(result, 0.6f, 0.4f, 0.2f) ||
        !schemeCall(gm_schemeGetColour, "missing", result)) return 1;
    machine.GetGlobals()->Set(&machine, "copy", result);
    if (!checkRgb(result, 0.1f, 0.2f, 0.3f)) return 1;
    const gmVariable red = makeColour(&machine, {1, 0, 0, 0.4f});
    const gmVariable blue = makeColour(&machine, {0, 0, 1, 0.4f});
    machine.GetGlobals()->Set(&machine, "red", red);
    machine.GetGlobals()->Set(&machine, "blue", blue);
    auto interpolate = [&](float t, float r, float g, float b) {
        const gmVariable args[] = {gmVariable(t), red, blue};
        gmVariable mixed;
        if (failed(callFunction(machine, machine.AllocFunctionObject(gm_makeInterpolatedColour),
                                gmVariable(GM_NULL, 0), args, 3, &mixed))) return false;
        machine.GetGlobals()->Set(&machine, "mixed", mixed);
        return checkRgb(mixed, r, g, b);
    };
    if (!interpolate(-1, 0, 0, 1) || !interpolate(0.5f, 1, 0, 1) ||
        !interpolate(2, 1, 0, 0)) return 1;
    const gmVariable output = makeColour(&machine, {0, 0, 0, 0.4f});
    machine.GetGlobals()->Set(&machine, "output", output);
    const gmVariable lerpArgs[] = {gmVariable(0.5f), red, blue, output};
    if (failed(callFunction(machine, machine.AllocFunctionObject(gm_colourLerp),
                            gmVariable(GM_NULL, 0), lerpArgs, 4, &result)) ||
        result.m_type != GM_TABLE || result.m_value.m_ref != output.m_value.m_ref ||
        !checkRgb(output, 1, 0, 1)) return 1;
    const gmVariable namedArgs[] = {gmVariable(1.0f), gmVariable(machine.AllocStringObject("danger_fill")),
                                     gmVariable(g_colourIds["debug"])};
    if (failed(callFunction(machine, machine.AllocFunctionObject(gm_colourLerp),
                            gmVariable(GM_NULL, 0), namedArgs, 3, &result))) return 1;
    machine.GetGlobals()->Set(&machine, "mixed", result);
    if (!checkRgb(result, 0.6f, 0.4f, 0.2f)) return 1;
    std::puts("colour contracts passed");
    return 0;
}
