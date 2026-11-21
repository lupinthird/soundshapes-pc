#define main soundshapes_host_entry
#include "../src/gm_run.cpp"
#undef main

int main() {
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
    const gmVariable args[] = {gmVariable(1.0f), gmVariable(2.0f), gmVariable(0),
        gmVariable(machine.AllocStringObject("AA")), gmVariable(0.5f),
        gmVariable(0), gmVariable(info)};
    gmVariable result;
    if (failed(callMethod(machine, gmVariable(list), "printTranslated", args, 7, &result)) ||
        result.m_type != GM_FLOAT || result.m_value.m_float != 0.5f ||
        fieldFloat(info, &machine, "left", -1) != 1.0f ||
        fieldFloat(info, &machine, "right", -1) != 1.5f ||
        fieldFloat(info, &machine, "numLines", 0) != 1) return 1;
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
    return 0;
}
