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
        std::srand(17);
        const float expected = duration * (std::rand() / (float)RAND_MAX);
        std::srand(17);
        if (failed(callMethod(machine, alarm, "randomReset", nullptr, 0, nullptr)) ||
            std::fabs(fieldFloat(table, &machine, "_elapsed", 0) - expected) > 0.0001f ||
            fieldFloat(table, &machine, "_enabled", 1) != 0 ||
            fieldFloat(table, &machine, "_interval", 1) != duration) {
            std::fputs("alarm random phase reset contract failed\n", stderr);
            return 1;
        }
    }
    return 0;
}
