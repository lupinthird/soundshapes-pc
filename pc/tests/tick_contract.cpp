#define main soundshapes_host_entry
#include "../src/gm_run.cpp"
#undef main

int main() {
    gmMachine machine;
    auto flagCall = [&](gmCFunction fn, const gmVariable* args, int count, gmVariable* result) {
        return !failed(callFunction(machine, machine.AllocFunctionObject(fn),
                                    gmVariable(GM_NULL, 0), args, count, result));
    };
    gmVariable fingerFlag;
    if (!flagCall(gm_isPlayerFingers, nullptr, 0, &fingerFlag) ||
        fingerFlag.m_type != GM_INT || fingerFlag.m_value.m_int != 1) return 1;
    for (const auto& test : {std::pair{gmVariable(0), 0}, {gmVariable(7), 1},
                             {gmVariable(0.0f), 0}, {gmVariable(-0.0f), 1}}) {
        if (!flagCall(gm_setPlayerFingers, &test.first, 1, nullptr) ||
            !flagCall(gm_isPlayerFingers, nullptr, 0, &fingerFlag) ||
            fingerFlag.m_type != GM_INT || fingerFlag.m_value.m_int != test.second) return 1;
    }
    const gmVariable trophyId(3);
    if (!flagCall(gm_trophyUnlock, &trophyId, 1, &fingerFlag) ||
        fingerFlag.m_type != GM_INT || fingerFlag.m_value.m_int != -1 ||
        !flagCall(gm_trophyQueueFull, nullptr, 0, &fingerFlag) ||
        fingerFlag.m_type != GM_INT || fingerFlag.m_value.m_int != 0) return 1;
    for (int id = 0; id < 2; ++id) {
        const gmVariable key(id);
        if (!flagCall(gm_effectOn, &key, 1, &fingerFlag) ||
            fingerFlag.m_type != GM_INT || fingerFlag.m_value.m_int != 0) return 1;
    }
    for (const auto& test : {std::tuple{0, gmVariable(1), 1, 0},
                             {1, gmVariable(-0.0f), 1, 1},
                             {0, gmVariable(0), 0, 1},
                             {1, gmVariable(0.0f), 0, 0}}) {
        const gmVariable args[] = {gmVariable(std::get<0>(test)), std::get<1>(test)};
        if (!flagCall(gm_setEffectOn, args, 2, nullptr)) return 1;
        for (int id = 0; id < 2; ++id) {
            const gmVariable key(id);
            if (!flagCall(gm_effectOn, &key, 1, &fingerFlag) ||
                fingerFlag.m_type != GM_INT ||
                fingerFlag.m_value.m_int != (id ? std::get<3>(test) : std::get<2>(test))) return 1;
        }
    }
    const gmVariable invalidEffect(2);
    if (flagCall(gm_effectOn, &invalidEffect, 1, &fingerFlag)) return 1;
    for (const float speed : {0.0f, 0.5f, 2.0f, -1.0f, 1.0f}) {
        const gmVariable value(speed);
        if (!flagCall(gm_setSimulationSpeed, &value, 1, nullptr) ||
            !flagCall(gm_getSimulationSpeed, nullptr, 0, &fingerFlag) ||
            fingerFlag.m_type != GM_FLOAT || fingerFlag.m_value.m_float != speed) return 1;
    }
    using Decision = ScaledFramePacer::Decision;
    ScaledFramePacer pacer{0};
    if (pacer.advance(20000000, 0) != Decision::Wait ||
        pacer.advance(40000000, 0.5f) != Decision::Wait ||
        pacer.advance(60000000, 0.5f) != Decision::Present ||
        pacer.advance(1060000000, 2) != Decision::Update ||
        pacer.advance(1060000000, 2) != Decision::Update ||
        pacer.advance(1060000000, 2) != Decision::Present ||
        pacer.advance(1060000000, 2) != Decision::Wait) return 1;
    pacer.reset(0);
    if (pacer.advance(20000000, -1) != Decision::Wait ||
        pacer.advance(40000000, 1) != Decision::Wait ||
        pacer.advance(60000000, 1) != Decision::Present) return 1;
    for (const auto& test : {std::pair{0.5f, 300}, {1.0f, 600}, {2.0f, 1200}}) {
        ScaledFramePacer clock{0};
        int ticks = 0;
        for (Uint64 now = 1000000; now <= 10000000000ULL; now += 1000000) {
            Decision decision = clock.advance(now, test.first);
            while (decision != Decision::Wait) {
                ++ticks;
                if (decision == Decision::Present) break;
                decision = clock.advance(now, test.first);
            }
        }
        if (std::abs(ticks - test.second) > 1) return 1;
    }
    if (machine.ExecuteString(R"GM(
        global callbackTarget = { update = function() { return 1; } };
        global processShell = { __behavior = callbackTarget };
        global entityShell = { _hostBehavior = callbackTarget };
        callbackTarget.Entity = entityShell;
    )GM") != 0) return 1;
    auto* callbackTarget = (gmTableObject*)GM_MOBJECT(&machine, machine.GetGlobals()->Get(&machine, "callbackTarget").m_value.m_ref);
    auto* processShell = (gmTableObject*)GM_MOBJECT(&machine, machine.GetGlobals()->Get(&machine, "processShell").m_value.m_ref);
    auto* entityShell = (gmTableObject*)GM_MOBJECT(&machine, machine.GetGlobals()->Get(&machine, "entityShell").m_value.m_ref);
    installProcessMethods(machine, gmVariable(processShell));
    bindEntityShell(&machine, entityShell, "fixture");
    installEntityBehaviorMethods(&machine, callbackTarget);
    auto callbackValue = [&](gmTableObject* receiver) {
        gmVariable result;
        if (failed(callMethod(machine, gmVariable(receiver), "update", nullptr, 0, &result)) ||
            result.m_type != GM_INT) return -1;
        return result.m_value.m_int;
    };
    if (callbackValue(processShell) != 1 || callbackValue(entityShell) != 1) return 1;
    if (machine.ExecuteString(R"GM(
        callbackTarget.update = function() { return 2; };
        processShell.refreshFunctionCache();
        entityShell.refreshFunctionCache();
        callbackTarget.refreshFunctionCache();
    )GM") != 0 ||
        callbackValue(processShell) != 2 || callbackValue(entityShell) != 2) return 1;
    machine.RegisterLibraryFunction("setIsShouldUpdateEntities", gm_setIsShouldUpdateEntities, "GameSystem");
    machine.RegisterLibraryFunction("isShouldUpdateEntities", gm_isShouldUpdateEntities, "GameSystem");
    machine.RegisterLibraryFunction("setIsBeingNice", gm_setIsBeingNice, "GameSystem");
    machine.RegisterLibraryFunction("isBeingNice", gm_isBeingNice, "GameSystem");
    machine.RegisterLibraryFunction("setIsLoading", gm_setIsLoading, "GameSystem");
    machine.RegisterLibraryFunction("isLoading", gm_isLoading, "GameSystem");
    machine.RegisterLibraryFunction("suppressSharing", gm_suppressSharing, "Input");
    machine.RegisterLibraryFunction("openConsole", gm_openConsole, "GameSystem");
    machine.RegisterLibraryFunction("closeConsole", gm_closeConsole, "GameSystem");
    machine.RegisterLibraryFunction("isConsoleOpen", gm_isConsoleOpen, "GameSystem");
    machine.RegisterLibraryFunction("getSimulationSpeed", gm_getSimulationSpeed, "GameSystem");
    machine.RegisterLibraryFunction("getAllProcesses", gm_getAllProcesses, "GameSystem");
    machine.RegisterLibraryFunction("check", gm_gameSystemCheck, "GameSystem");
    machine.RegisterLibraryFunction("PS3ReloadAnims", gm_ps3ReloadAnims, "GameSystem");
    if (machine.ExecuteString(R"GM(
        global pauseA = { destroyed = 0, destructor = function() { this.destroyed += 1; } };
        global pauseB = { destroyed = 0, destructor = function() { this.destroyed += 1; } };
        global pauseShell = { __behavior = pauseA };
        global outsidePause = {};
    )GM") != 0) return 1;
    const gmVariable pauseA = machine.GetGlobals()->Get(&machine, "pauseA");
    const gmVariable pauseB = machine.GetGlobals()->Get(&machine, "pauseB");
    const gmVariable pauseShell = machine.GetGlobals()->Get(&machine, "pauseShell");
    const gmVariable outsidePause = machine.GetGlobals()->Get(&machine, "outsidePause");
    for (const gmVariable& process : {pauseA, pauseB, pauseShell, outsidePause})
        installProcessMethods(machine, process);
    g_processStack = {pauseA, pauseB};
    rootProcessStack(machine);
    const gmVariable yes(1), no(0);
    if (failed(callMethod(machine, pauseShell, "setAsPauseProcess", &yes, 1, nullptr)) ||
        pauseProcessIndex(&machine) != 0 || !processCanUpdate(&machine, pauseA) ||
        failed(callMethod(machine, pauseB, "setAsPauseProcess", &yes, 1, nullptr)) ||
        pauseProcessIndex(&machine) != 1 || processCanUpdate(&machine, pauseA) ||
        failed(callMethod(machine, outsidePause, "setAsPauseProcess", &yes, 1, nullptr)) ||
        pauseProcessIndex(&machine) != 1 ||
        failed(callMethod(machine, pauseShell, "setAsPauseProcess", &no, 1, nullptr)) ||
        pauseProcessIndex(&machine) != -1) return 1;
    destroyPauseProcess(machine, pauseA);
    destroyPauseProcess(machine, pauseA);
    destroyPauseProcess(machine, pauseB);
    auto* aTable = (gmTableObject*)GM_MOBJECT(&machine, pauseA.m_value.m_ref);
    auto* bTable = (gmTableObject*)GM_MOBJECT(&machine, pauseB.m_value.m_ref);
    if (fieldFloat(aTable, &machine, "destroyed", 0) != 1 ||
        fieldFloat(bTable, &machine, "destroyed", 0) != 1) return 1;
    g_processStack.clear();
    rootProcessStack(machine);
    if (machine.ExecuteString(R"GM(
        global updateFlagOK = GameSystem.isShouldUpdateEntities();
        global suppressResult = Input.suppressSharing(1);
        GameSystem.openConsole();
        updateFlagOK = updateFlagOK && !GameSystem.isConsoleOpen();
        updateFlagOK = updateFlagOK && GameSystem.getSimulationSpeed() == 1.0;
        GameSystem.closeConsole();
        GameSystem.check();
        GameSystem.PS3ReloadAnims();
        updateFlagOK = updateFlagOK && !GameSystem.isConsoleOpen();
        updateFlagOK = updateFlagOK && !GameSystem.isBeingNice();
        GameSystem.setIsBeingNice(1);
        updateFlagOK = updateFlagOK && GameSystem.isBeingNice();
        GameSystem.setIsBeingNice(0);
        updateFlagOK = updateFlagOK && !GameSystem.isBeingNice();
        updateFlagOK = updateFlagOK && !GameSystem.isLoading();
        GameSystem.setIsLoading(1);
        updateFlagOK = updateFlagOK && GameSystem.isLoading();
        GameSystem.setIsLoading(0);
        updateFlagOK = updateFlagOK && !GameSystem.isLoading();
        GameSystem.setIsShouldUpdateEntities(0);
        updateFlagOK = updateFlagOK && !GameSystem.isShouldUpdateEntities();
        GameSystem.setIsShouldUpdateEntities(1);
        updateFlagOK = updateFlagOK && GameSystem.isShouldUpdateEntities();
    )GM") != 0) {
        dumpLog(machine);
        return 1;
    }
    const gmVariable updateFlagOK = machine.GetGlobals()->Get(&machine, "updateFlagOK");
    if (updateFlagOK.m_type != GM_INT || !updateFlagOK.m_value.m_int) return 1;
    if (machine.GetGlobals()->Get(&machine, "suppressResult").m_type != GM_NULL) return 1;
    auto* first = machine.AllocTableObject();
    auto* second = machine.AllocTableObject();
    first->Set(&machine, "marker", gmVariable(11));
    second->Set(&machine, "marker", gmVariable(22));
    g_processStack = {gmVariable(first), gmVariable(second)};
    rootProcessStack(machine);
    if (machine.ExecuteString("global processSnapshot = GameSystem.getAllProcesses();") != 0) return 1;
    g_processStack.clear();
    rootProcessStack(machine);
    machine.CollectGarbage(true);
    machine.CollectGarbage(true);
    if (machine.ExecuteString(R"GM(
        global snapshotOK = processSnapshot.isValid() && processSnapshot.get().marker == 11;
        processSnapshot.goToNext();
        snapshotOK = snapshotOK && processSnapshot.isValid() && processSnapshot.get().marker == 22;
        processSnapshot.goToNext();
        snapshotOK = snapshotOK && !processSnapshot.isValid();
        processSnapshot.reset();
        snapshotOK = snapshotOK && processSnapshot.isValid() && processSnapshot.get().marker == 11;
        global emptyProcesses = GameSystem.getAllProcesses();
        snapshotOK = snapshotOK && !emptyProcesses.isValid();
    )GM") != 0) {
        dumpLog(machine);
        return 1;
    }
    const gmVariable snapshotOK = machine.GetGlobals()->Get(&machine, "snapshotOK");
    if (snapshotOK.m_type != GM_INT || !snapshotOK.m_value.m_int) return 1;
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
