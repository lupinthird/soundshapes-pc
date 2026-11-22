#define main soundshapes_host_entry
#include "../src/gm_run.cpp"
#undef main

int main() {
    gmMachine machine;
    const gmVariable interval(80.0f);
    gmVariable alarm;
    if (failed(callFunction(machine, machine.AllocFunctionObject(gm_alarm),
                            gmVariable(GM_NULL, 0), &interval, 1, &alarm)) || alarm.m_type != GM_TABLE)
        return 1;
    machine.GetGlobals()->Set(&machine, "testAlarm", alarm);
    auto* table = (gmTableObject*)GM_MOBJECT(&machine, alarm.m_value.m_ref);
    table->Set(&machine, "_enabled", gmVariable(0));
    for (const float duration : {80.0f, 0.0f, -12.0f}) {
        table->Set(&machine, "_interval", gmVariable(duration));
        table->Set(&machine, "_elapsed", gmVariable(999.0f));
        g_retailRandom.seed(1);
        const float expected = duration * (static_cast<float>(uint32_t(1791095845u)) * 0x1p-32f);
        if (failed(callMethod(machine, alarm, "randomReset", nullptr, 0, nullptr)) ||
            std::fabs(fieldFloat(table, &machine, "_elapsed", 0) - expected) > 0.0001f ||
            fieldFloat(table, &machine, "_enabled", 1) != 0 ||
            fieldFloat(table, &machine, "_interval", 1) != duration) {
            std::fputs("alarm random phase reset contract failed\n", stderr);
            return 1;
        }
    }
    g_retailRandom.seed(1);
    g_gameRandom.seed(1);
    gmVariable oscillator;
    if (failed(callFunction(machine, machine.AllocFunctionObject(gm_sawLfo),
                            gmVariable(GM_NULL, 0), nullptr, 0, &oscillator)) ||
        oscillator.m_type != GM_TABLE) return 1;
    machine.GetGlobals()->Set(&machine, "testOscillator", oscillator);
    auto* lfo = (gmTableObject*)GM_MOBJECT(&machine, oscillator.m_value.m_ref);
    if (failed(callMethod(machine, oscillator, "setRandomPhase", nullptr, 0, nullptr)) ||
        fieldFloat(lfo, &machine, "_value", -1) != static_cast<float>(uint32_t(1791095845u)) * 0x1p-32f ||
        failed(callMethod(machine, alarm, "randomReset", nullptr, 0, nullptr)) ||
        fieldFloat(table, &machine, "_elapsed", 0) !=
            -12.0f * (static_cast<float>(uint32_t(4282876139u)) * 0x1p-32f) ||
        g_retailRandom() != 3093770124u || g_gameRandom() != 1791095845u)
        return 1;
    return 0;
}
