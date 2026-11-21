#define main soundshapes_host_entry
#include "../src/gm_run.cpp"
#undef main

int main() {
    gmMachine machine;
    auto* getter = machine.AllocFunctionObject(gm_getCurrentTick);
    auto getTick = [&]() {
        gmVariable result;
        if (failed(callFunction(machine, getter, gmVariable(GM_NULL, 0), nullptr, 0, &result)) ||
            result.m_type != GM_INT) return -1;
        return result.m_value.m_int;
    };
    g_currentTick = 0;
    if (getTick() != 0) return 1;
    advanceHostTick();
    if (getTick() != 1 || getTick() != 1) return 1;
    g_simMs = 100;
    if (failed(callFunction(machine, machine.AllocFunctionObject(gm_resetSimulationTimer),
                            gmVariable(GM_NULL, 0), nullptr, 0, nullptr)) ||
        g_simMs != 0 || getTick() != 1) return 1;
    g_currentTick = UINT32_MAX;
    advanceHostTick();
    return getTick() == 0 ? 0 : 1;
}
