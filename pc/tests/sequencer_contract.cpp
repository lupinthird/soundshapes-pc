#define main soundshapes_host_entry
#include "../src/gm_run.cpp"
#undef main

int GM_CDECL countTrigger(gmThread* thread) {
    auto* machine = thread->GetMachine();
    auto* action = thisTable(thread);
    action->Set(machine, "count", gmVariable((int)fieldFloat(action, machine, "count", 0) + 1));
    return GM_OK;
}

int GM_CDECL countAndTagTrigger(gmThread* thread) {
    countTrigger(thread);
    return gm_seqTagRemove(thread);
}

static int snapshotExecutions = 0;
static int snapshotDestructions = 0;

int GM_CDECL clearAndCollectTriggers(gmThread* thread) {
    gm_seqClear(thread);
    thread->GetMachine()->CollectGarbage(true);
    thread->GetMachine()->CollectGarbage(true);
    return GM_OK;
}

int GM_CDECL countSnapshotTrigger(gmThread*) {
    ++snapshotExecutions;
    return GM_OK;
}

int GM_CDECL clearIndependentAndCollect(gmThread* thread) {
    if (gm_independentSeqClearTriggers(thread) != GM_OK) return GM_EXCEPTION;
    thread->GetMachine()->CollectGarbage(true);
    thread->GetMachine()->CollectGarbage(true);
    return GM_OK;
}

int GM_CDECL createIndependentDuringTrigger(gmThread* thread) {
    gmVariable created;
    gmMachine* machine = thread->GetMachine();
    if (failed(callFunction(*machine, machine->AllocFunctionObject(gm_independentSequencer),
                            gmVariable(GM_NULL, 0), nullptr, 0, &created))) return GM_EXCEPTION;
    machine->GetGlobals()->Set(machine, "createdDuringTrigger", created);
    return GM_OK;
}

void GM_CDECL destroySnapshotMarker(gmMachine*, gmUserObject*) {
    ++snapshotDestructions;
}

int main() {
    g_seqSteps = 32;
    struct Case { int current, note, expected; };
    const Case cases[] = {
        {-1, 0, 0}, {-1, 1, 2}, {0, 1, 2}, {1, 1, 2}, {2, 1, 4},
        {3, 2, 4}, {4, 2, 8}, {7, 3, 8}, {8, 3, 16}, {31, 4, 0},
        {0, 5, 0}, {31, 0, 0}
    };
    for (const auto& test : cases) {
        g_seqStep = test.current;
        const int actual = nextNoteStep(test.note);
        if (actual != test.expected) {
            std::fprintf(stderr, "next note (%d,%d): expected %d, got %d\n",
                         test.current, test.note, test.expected, actual);
            return 1;
        }
    }
    if (nextNoteStep(-1) != -1 || nextNoteStep(6) != -1) return 1;
    g_seqSteps = 4;
    g_seqStep = 0;
    if (nextNoteStep(5) != 28) return 1;

    gmMachine machine;
    auto invoke = [&](gmCFunction fn, const gmVariable* args, int count, gmVariable* result) {
        return !failed(callFunction(machine, machine.AllocFunctionObject(fn),
                                    gmVariable(GM_NULL, 0), args, count, result));
    };
    const gmVariable mainBpm(123), mainNote(2), restoreBpm(120);
    gmVariable mainPeriod, mainNoteTime;
    if (!invoke(gm_setBPM, &mainBpm, 1, nullptr) ||
        !invoke(gm_seqMsPerStep, nullptr, 0, &mainPeriod) ||
        !invoke(gm_seqNoteTime, &mainNote, 1, &mainNoteTime) ||
        mainPeriod.m_type != GM_FLOAT || mainPeriod.m_value.m_float != 60.97560501098633f ||
        mainNoteTime.m_type != GM_FLOAT || mainNoteTime.m_value.m_float != 243.9024200439453f ||
        !invoke(gm_setBPM, &restoreBpm, 1, nullptr)) {
        std::fputs("main sequencer native float timing failed\n", stderr); return 1;
    }
    const gmVariable fractionalMainBpm(123.9f);
    gmVariable readBpm, remaining;
    if (!invoke(gm_setBPM, &fractionalMainBpm, 1, nullptr) ||
        !invoke(gm_getBPM, nullptr, 0, &readBpm) ||
        readBpm.m_type != GM_INT || readBpm.m_value.m_int != 123 ||
        !invoke(gm_seqMsTillNext, nullptr, 0, &remaining) ||
        remaining.m_type != GM_FLOAT || remaining.m_value.m_float != 0.0f) {
        std::fputs("main sequencer BPM conversion/reset failed\n", stderr); return 1;
    }
    g_seqAcc = g_seqMs - 20.0;
    const gmVariable preserveBpm[] = {restoreBpm, gmVariable(1)};
    if (!invoke(gm_setBPM, preserveBpm, 2, nullptr) ||
        !invoke(gm_seqMsTillNext, nullptr, 0, &remaining) ||
        remaining.m_type != GM_FLOAT || remaining.m_value.m_float != 20.0f) {
        std::fputs("main sequencer BPM preservation failed\n", stderr); return 1;
    }
    const gmVariable fourSteps(4);
    if (!invoke(gm_seqSetNumSteps, &fourSteps, 1, nullptr) ||
        !invoke(gm_seqMsTillNext, nullptr, 0, &remaining) ||
        remaining.m_type != GM_FLOAT || remaining.m_value.m_float != 0.0f) {
        std::fputs("main sequencer pattern-length timer reset failed\n", stderr); return 1;
    }
    if (!invoke(gm_setBPM, &restoreBpm, 1, nullptr)) return 1;
    g_seqMs = 10;
    g_seqAcc = 0;
    g_seqRunning = false;
    stepSequencer(machine, 3);
    if (g_seqStep != 0 || !invoke(gm_seqMsTillNext, nullptr, 0, &remaining) ||
        remaining.m_type != GM_FLOAT || remaining.m_value.m_float != 7.0f) {
        std::fputs("stopped main sequencer countdown failed\n", stderr); return 1;
    }
    g_seqRunning = true;
    stepSequencer(machine, 40);
    if (g_seqStep != 1 || !invoke(gm_seqMsTillNext, nullptr, 0, &remaining) ||
        remaining.m_type != GM_FLOAT || remaining.m_value.m_float != 10.0f) {
        std::fputs("main sequencer single-step catchup failed\n", stderr); return 1;
    }
    const gmVariable fastBpm(15000);
    if (!invoke(gm_setBPM, &fastBpm, 1, nullptr)) return 1;
    g_seqStep = 0;
    stepSequencer(machine, 0.1f);
    if (g_seqStep != 1 || !invoke(gm_seqMsTillNext, nullptr, 0, &remaining) ||
        remaining.m_type != GM_FLOAT || remaining.m_value.m_float != 0.3999999761581421f) {
        std::fprintf(stderr, "main sequencer submillisecond period failed: step=%d remaining=%.9g period=%.9g\n",
                     g_seqStep, remaining.m_value.m_float, g_seqMs); return 1;
    }
    if (!invoke(gm_setBPM, &restoreBpm, 1, nullptr)) return 1;
    g_seqRunning = false;
    g_seqStep = 0;
    g_seqMs = seqPeriodMs(120.0f);
    g_seqAcc = 0;
    auto* serializedSequence = machine.AllocTableObject();
    machine.GetGlobals()->Set(&machine, "serializedSequence", gmVariable(serializedSequence));
    serializedSequence->Set(&machine, "size", gmVariable(6));
    serializedSequence->Set(&machine, 0, gmVariable(2));
    serializedSequence->Set(&machine, 1, gmVariable(-1));
    serializedSequence->Set(&machine, 2, gmVariable(4));
    serializedSequence->Set(&machine, 3, gmVariable(1.0f));
    serializedSequence->Set(&machine, 5, gmVariable(1));
    const gmVariable sequenceArg(serializedSequence);
    gmVariable encoded;
    if (!invoke(gm_sequenceToString, &sequenceArg, 1, &encoded) || encoded.m_type != GM_STRING ||
        std::strcmp(((gmStringObject*)GM_MOBJECT(&machine, encoded.m_value.m_ref))->GetString(), "z2001") != 0)
        return 1;
    const gmVariable decodeArgs[] = {encoded, sequenceArg};
    gmVariable decoded;
    if (!invoke(gm_sequenceFromString, decodeArgs, 2, &decoded) ||
        decoded.m_type != GM_TABLE || GM_MOBJECT(&machine, decoded.m_value.m_ref) != serializedSequence ||
        serializedSequence->Get(&machine, "size").m_value.m_int != 4 ||
        serializedSequence->Get(0).m_value.m_int != 2 || serializedSequence->Get(1).m_value.m_int != 0 ||
        serializedSequence->Get(2).m_value.m_int != 0 || serializedSequence->Get(3).m_value.m_int != 1 ||
        serializedSequence->Get(5).m_value.m_int != 1) return 1;
    const gmVariable invalidArgs[] = {gmVariable(machine.AllocStringObject("012")), sequenceArg};
    if (!invoke(gm_sequenceFromString, invalidArgs, 2, &decoded) || !decoded.IsNull() ||
        serializedSequence->Get(&machine, "size").m_value.m_int != 4) return 1;
    const gmVariable unusualArgs[] = {gmVariable(machine.AllocStringObject("z3/")), sequenceArg};
    if (!invoke(gm_sequenceFromString, unusualArgs, 2, &decoded) ||
        serializedSequence->Get(0).m_value.m_int != 3 || serializedSequence->Get(1).m_value.m_int != -1 ||
        serializedSequence->Get(&machine, "size").m_value.m_int != 2) return 1;
    if (!invoke(gm_sequenceToString, &sequenceArg, 1, &encoded) || encoded.m_type != GM_STRING ||
        std::strcmp(((gmStringObject*)GM_MOBJECT(&machine, encoded.m_value.m_ref))->GetString(), "z") != 0)
        return 1;
    serializedSequence->Set(&machine, "size", gmVariable(1026));
    for (int i = 0; i < 1026; ++i) serializedSequence->Set(&machine, i, gmVariable(1));
    if (!invoke(gm_sequenceToString, &sequenceArg, 1, &encoded) || encoded.m_type != GM_STRING ||
        std::strlen(((gmStringObject*)GM_MOBJECT(&machine, encoded.m_value.m_ref))->GetString()) != 1025)
        return 1;
    auto* packed = machine.AllocTableObject();
    machine.GetGlobals()->Set(&machine, "packedSequence", gmVariable(packed));
    const gmVariable tableArgs[] = {sequenceArg, gmVariable(packed)};
    serializedSequence->Set(&machine, "size", gmVariable(18));
    serializedSequence->Set(&machine, 0, gmVariable(3));
    serializedSequence->Set(&machine, 1, gmVariable(4));
    serializedSequence->Set(&machine, 2, gmVariable(1.0f));
    if (!invoke(gm_sequenceToTable, tableArgs, 2, &decoded) ||
        decoded.m_type != GM_TABLE || GM_MOBJECT(&machine, decoded.m_value.m_ref) != packed ||
        packed->Get(0).m_type != GM_INT || (uint32_t)packed->Get(0).m_value.m_int != 0x55555553u ||
        !packed->Get(1).IsNull()) return 1;
    packed->Set(&machine, 0, gmVariable(GM_NULL, 0));
    packed->Set(&machine, 2, gmVariable(-1));
    packed->Set(&machine, 15, gmVariable(0));
    packed->Set(&machine, 16, gmVariable(-1));
    const gmVariable unpackArgs[] = {gmVariable(packed), sequenceArg};
    if (!invoke(gm_sequenceFromTable, unpackArgs, 2, &decoded) ||
        decoded.m_type != GM_TABLE ||
        serializedSequence->Get(&machine, "size").m_value.m_int != 32 ||
        serializedSequence->Get(0).m_value.m_int != 3 ||
        serializedSequence->Get(15).m_value.m_int != 3 ||
        serializedSequence->Get(16).m_value.m_int != 0) return 1;
    auto* emptyPacked = machine.AllocTableObject();
    const gmVariable emptyArgs[] = {gmVariable(emptyPacked), sequenceArg};
    if (!invoke(gm_sequenceFromTable, emptyArgs, 2, &decoded) || !decoded.IsNull() ||
        serializedSequence->Get(&machine, "size").m_value.m_int != 32) return 1;
    gmVariable first, second;
    if (failed(callFunction(machine, machine.AllocFunctionObject(gm_independentSequencer),
                            gmVariable(GM_NULL, 0), nullptr, 0, &first)) ||
        failed(callFunction(machine, machine.AllocFunctionObject(gm_independentSequencer),
                            gmVariable(GM_NULL, 0), nullptr, 0, &second))) return 1;
    machine.GetGlobals()->Set(&machine, "independentFirst", first);
    machine.GetGlobals()->Set(&machine, "independentSecond", second);
    machine.CollectGarbage(true);
    auto independentInt = [&](gmVariable seq, const char* method, int expected) {
        gmVariable out;
        return !failed(callMethod(machine, seq, method, nullptr, 0, &out)) &&
               out.m_type == GM_INT && out.m_value.m_int == expected;
    };
    auto independentFloat = [&](gmVariable seq, const char* method, float expected) {
        gmVariable out;
        return !failed(callMethod(machine, seq, method, nullptr, 0, &out)) &&
               out.m_type == GM_FLOAT && std::abs(out.m_value.m_float - expected) < 0.001f;
    };
    if (!independentInt(first, "getBPM", 98) || !independentInt(first, "getCurrentStep", -1) ||
        !independentInt(first, "getCurrentStep16", 0) ||
        !independentInt(first, "getCurrentPattern", 0) ||
        !independentInt(first, "getNumStepsPerPattern", 32) || !independentInt(first, "isPlaying", 0) ||
        !independentFloat(first, "getMSPerStep", 7500.0f / 98) ||
        !independentFloat(first, "getMSTillNextStep", 0)) {
        std::fputs("independent sequencer defaults failed\n", stderr); return 1;
    }
    if (failed(callMethod(machine, first, "start", nullptr, 0, nullptr))) return 1;
    stepSequencer(machine, 0);
    if (!independentInt(first, "getCurrentStep", 0) ||
        failed(callMethod(machine, first, "stop", nullptr, 0, nullptr))) {
        std::fputs("independent sequencer zero-delta service failed\n", stderr); return 1;
    }
    const gmVariable fractionalPeriodBpm(123), quarterNote(2);
    gmVariable periodResult, noteTimeResult;
    if (failed(callMethod(machine, first, "setBPM", &fractionalPeriodBpm, 1, nullptr)) ||
        failed(callMethod(machine, first, "getMSPerStep", nullptr, 0, &periodResult)) ||
        failed(callMethod(machine, first, "getNoteTime", &quarterNote, 1, &noteTimeResult)) ||
        periodResult.m_type != GM_FLOAT || periodResult.m_value.m_float != 60.97560501098633f ||
        noteTimeResult.m_type != GM_FLOAT || noteTimeResult.m_value.m_float != 243.9024200439453f) {
        std::fputs("independent sequencer native float timing failed\n", stderr); return 1;
    }
    stepIndependentSequencers(machine, 1);
    if (failed(callMethod(machine, first, "getMSTillNextStep", nullptr, 0, &periodResult)) ||
        periodResult.m_type != GM_FLOAT || periodResult.m_value.m_float != 59.97560501098633f) {
        std::fputs("independent sequencer native period failed\n", stderr); return 1;
    }
    const gmVariable bpm(120);
    const gmVariable twoSteps(2);
    if (failed(callMethod(machine, first, "setBPM", &bpm, 1, nullptr)) ||
        failed(callMethod(machine, first, "setNumStepsPerPattern", &twoSteps, 1, nullptr)) ||
        failed(callMethod(machine, first, "restart", nullptr, 0, nullptr))) {
        std::fputs("independent sequencer configuration failed\n", stderr); return 1;
    }
    stepIndependentSequencers(machine, 1);
    if (!independentInt(first, "getCurrentStep", 0) || !independentInt(second, "getCurrentStep", -1) ||
        !independentFloat(first, "getMSPerStep", 62.5f) ||
        !independentFloat(first, "getMSTillNextStep", 61.5f) ||
        !independentFloat(first, "getMSTillNextStepAccurate", 61.5f) ||
        !independentFloat(first, "getMSTillNextStep16", 123.0f))
        { std::fputs("independent sequencer first step failed\n", stderr); return 1; }
    g_seqPaused = true;
    stepSequencer(machine, 1000);
    g_seqPaused = false;
    if (!independentInt(first, "getCurrentStep", 0)) {
        std::fputs("independent sequencer pause failed\n", stderr); return 1;
    }
    stepIndependentSequencers(machine, 1000);
    if (!independentInt(first, "getCurrentStep", 1) ||
        !independentFloat(first, "getMSTillNextStep16", 62.5f))
        { std::fputs("independent sequencer catchup failed\n", stderr); return 1; }
    if (failed(callMethod(machine, first, "restart", nullptr, 0, nullptr))) return 1;
    stepIndependentSequencers(machine, 1);
    if (!independentInt(first, "getCurrentStep", -1)) { std::fputs("independent sequencer restart failed\n", stderr); return 1; }
    stepIndependentSequencers(machine, 62);
    if (!independentInt(first, "getCurrentStep", 0) ||
        failed(callMethod(machine, first, "stop", nullptr, 0, nullptr))) {
        std::fputs("independent sequencer retained timer failed\n", stderr); return 1;
    }
    stepIndependentSequencers(machine, 63);
    if (!independentInt(first, "getCurrentStep", 0) || !independentInt(first, "isPlaying", 0) ||
        !independentInt(second, "getBPM", 98)) { std::fputs("independent sequencer stop failed\n", stderr); return 1; }
    if (failed(callMethod(machine, second, "setBPM", &bpm, 1, nullptr)) ||
        failed(callMethod(machine, second, "setNumStepsPerPattern", &twoSteps, 1, nullptr)) ||
        failed(callMethod(machine, second, "setLoopLen", &twoSteps, 1, nullptr)) ||
        failed(callMethod(machine, second, "restart", nullptr, 0, nullptr))) return 1;
    stepIndependentSequencers(machine, 1);
    stepIndependentSequencers(machine, 63);
    stepIndependentSequencers(machine, 63);
    if (!independentInt(second, "getCurrentStep", 0) || !independentInt(second, "getCurrentPattern", 1) ||
        !independentInt(first, "getCurrentPattern", 0)) {
        std::fputs("independent sequencer pattern progression failed\n", stderr); return 1;
    }
    auto queryWithArg = [&](gmVariable seq, const char* method, int arg, int expected) {
        const gmVariable value(arg);
        gmVariable out;
        return !failed(callMethod(machine, seq, method, &value, 1, &out)) &&
               out.m_type == GM_INT && out.m_value.m_int == expected;
    };
    if (!queryWithArg(second, "getWrappedStep", -3, 1) ||
        !queryWithArg(second, "getNextNoteStep", 0, 1) ||
        !queryWithArg(second, "getNextNotePattern", 1, 0) ||
        !queryWithArg(second, "getNumStepsPerNote", 5, 32) ||
        !queryWithArg(second, "getNumStepsPerNote", 6, 0)) return 1;
    const gmVariable noteDuration(2);
    gmVariable noteResult;
    if (failed(callMethod(machine, second, "getNoteTime", &noteDuration, 1, &noteResult)) ||
        noteResult.m_type != GM_FLOAT || noteResult.m_value.m_float != 250.0f ||
        failed(callMethod(machine, second, "getMSTillNextNoteStep", &noteDuration, 1, &noteResult)) ||
        noteResult.m_type != GM_FLOAT || noteResult.m_value.m_float != 0.0f) return 1;
    const gmVariable negativeStep(-3);
    if (failed(callMethod(machine, second, "gotoStep", &negativeStep, 1, nullptr)) ||
        !independentInt(second, "getCurrentStep", 1) || !independentInt(second, "getCurrentPattern", 0) ||
        !independentInt(first, "getCurrentStep", 0)) return 1;
    const gmVariable rawStep(9);
    if (failed(callMethod(machine, second, "setCurrentStep", &rawStep, 1, nullptr)) ||
        !independentInt(second, "getCurrentStep", 9)) return 1;
    const gmVariable unwrappedArgs[] = {negativeStep, gmVariable(0)};
    if (failed(callMethod(machine, second, "gotoStep", unwrappedArgs, 2, nullptr)) ||
        !independentInt(second, "getCurrentStep", -3) ||
        !independentInt(second, "getCurrentStep16", -1)) return 1;
    const gmVariable restartStep(1);
    if (failed(callMethod(machine, second, "setBPM", &bpm, 1, nullptr)) ||
        failed(callMethod(machine, second, "restart", &restartStep, 1, nullptr)) ||
        failed(callMethod(machine, second, "restart", nullptr, 0, nullptr))) return 1;
    stepIndependentSequencers(machine, 1);
    if (!independentInt(second, "getCurrentStep", 0)) return 1;
    stepIndependentSequencers(machine, 63);
    if (!independentInt(second, "getCurrentStep", -1) ||
        !independentInt(second, "isPlaying", 1) ||
        !independentFloat(second, "getMSTillNextStep", 61)) return 1;
    stepIndependentSequencers(machine, 63);
    if (!independentInt(second, "getCurrentStep", 0)) return 1;
    if (failed(callMethod(machine, first, "setBPM", &bpm, 1, nullptr)) ||
        failed(callMethod(machine, first, "restart", &negativeStep, 1, nullptr))) return 1;
    stepIndependentSequencers(machine, 1);
    if (!independentInt(first, "getCurrentStep", 0) || !independentInt(first, "isPlaying", 0) ||
        failed(callMethod(machine, first, "start", nullptr, 0, nullptr))) return 1;
    stepIndependentSequencers(machine, 63);
    if (!independentInt(first, "getCurrentStep", -1)) return 1;
    stepIndependentSequencers(machine, 63);
    stepIndependentSequencers(machine, 63);
    if (!independentInt(first, "getCurrentStep", 1)) return 1;
    if (failed(callMethod(machine, second, "restart", nullptr, 0, nullptr))) return 1;
    stepIndependentSequencers(machine, 63);
    stepIndependentSequencers(machine, 63);
    stepIndependentSequencers(machine, 63);
    if (!independentInt(second, "getCurrentPattern", 1) ||
        !independentInt(second, "getCurrentStep", 0) ||
        failed(callMethod(machine, second, "restart", &restartStep, 1, nullptr))) return 1;
    stepIndependentSequencers(machine, 63);
    if (!independentInt(second, "getCurrentPattern", 1) ||
        !independentInt(second, "getCurrentStep", 1)) return 1;
    stepIndependentSequencers(machine, 63);
    stepIndependentSequencers(machine, 63);
    if (!independentInt(second, "getCurrentPattern", 0) ||
        !independentInt(second, "getCurrentStep", -1)) return 1;
    if (!independentInt(second, "getNumTriggers", 0) ||
        failed(callMethod(machine, second, "restart", &restartStep, 1, nullptr)) ||
        failed(callMethod(machine, second, "restart", &restartStep, 1, nullptr)) ||
        !independentInt(second, "getNumTriggers", 2) ||
        !independentInt(first, "getNumTriggers", 0) ||
        failed(callMethod(machine, second, "clearTriggers", nullptr, 0, nullptr)) ||
        !independentInt(second, "getNumTriggers", 0)) return 1;
    stepIndependentSequencers(machine, 63);
    stepIndependentSequencers(machine, 63);
    if (!independentInt(second, "getCurrentStep", 1)) return 1;
    machine.GetGlobals()->Set(&machine, "independentFirst", gmVariable(GM_NULL, 0));
    machine.GetGlobals()->Set(&machine, "independentSecond", gmVariable(GM_NULL, 0));
    first.Nullify();
    second.Nullify();
    machine.CollectGarbage(true);
    machine.CollectGarbage(true);
    stepIndependentSequencers(machine, 1);
    if (!g_independentSequencers.empty()) { std::fputs("independent sequencer collection failed\n", stderr); return 1; }

    gmVariable independent;
    if (failed(callFunction(machine, machine.AllocFunctionObject(gm_independentSequencer),
                            gmVariable(GM_NULL, 0), nullptr, 0, &independent))) return 1;
    machine.GetGlobals()->Set(&machine, "independentTest", independent);
    if (failed(callMethod(machine, independent, "setBPM", &bpm, 1, nullptr)) ||
        failed(callMethod(machine, independent, "setNumStepsPerPattern", &twoSteps, 1, nullptr)) ||
        failed(callMethod(machine, independent, "restart", nullptr, 0, nullptr))) return 1;
    auto* independentAction = machine.AllocTableObject();
    bindMethod(&machine, independentAction, "execute", countTrigger);
    const gmVariable sixteenthArgs[] = {gmVariable(-1), gmVariable(independentAction), gmVariable(0)};
    const gmVariable explicitSixteenthArgs[] = {gmVariable(1), gmVariable(3),
                                                 gmVariable(independentAction), gmVariable(0)};
    gmVariable sixteenth, explicitSixteenth;
    if (failed(callMethod(machine, independent, "setTrigger16", sixteenthArgs, 3, &sixteenth)) ||
        failed(callMethod(machine, independent, "setTrigger16", explicitSixteenthArgs, 4, &explicitSixteenth)) ||
        !independentInt(sixteenth, "getStep", 0) || !independentInt(explicitSixteenth, "getPattern", 1) ||
        !independentInt(explicitSixteenth, "getStep", 6) ||
        failed(callMethod(machine, independent, "clearTriggers", nullptr, 0, nullptr))) return 1;
    const gmVariable independentArgs[] = {gmVariable(1), gmVariable(independentAction), gmVariable(0)};
    gmVariable independentTrigger, independentIterator, independentCurrent;
    if (failed(callMethod(machine, independent, "setTrigger", independentArgs, 3, &independentTrigger)) ||
        failed(callMethod(machine, independent, "setTrigger", independentArgs, 3, nullptr)) ||
        !independentInt(independent, "getNumTriggers", 2) ||
        failed(callMethod(machine, independent, "getAllTriggers", nullptr, 0, &independentIterator))) return 1;
    machine.GetGlobals()->Set(&machine, "independentIterator", independentIterator);
    if (!independentInt(independentIterator, "isValid", 1) ||
        !independentInt(independentIterator, "size", 2) ||
        failed(callMethod(machine, independentIterator, "get", nullptr, 0, &independentCurrent)) ||
        independentCurrent.m_value.m_ref != independentTrigger.m_value.m_ref) return 1;
    machine.CollectGarbage(true);
    stepIndependentSequencers(machine, 1);
    stepIndependentSequencers(machine, 63);
    if (fieldFloat(independentAction, &machine, "count", 0) != 2 ||
        !independentInt(independent, "getNumTriggers", 0) ||
        !independentInt(independentIterator, "isValid", 0) ||
        !independentInt(independentIterator, "size", 0)) {
        std::fputs("independent trigger dispatch failed\n", stderr); return 1;
    }
    const gmVariable nextIndependentArgs[] = {gmVariable(0), gmVariable(independentAction), gmVariable(0)};
    const gmVariable explicitIndependentArgs[] = {gmVariable(1), gmVariable(0),
                                                   gmVariable(independentAction), gmVariable(0)};
    gmVariable nextIndependent, explicitIndependent;
    if (failed(callMethod(machine, independent, "setLoopLen", &twoSteps, 1, nullptr)) ||
        failed(callMethod(machine, independent, "setTriggerOnNext", nextIndependentArgs, 3, &nextIndependent)) ||
        failed(callMethod(machine, independent, "setTrigger", explicitIndependentArgs, 4, &explicitIndependent)) ||
        !independentInt(nextIndependent, "getPattern", 1) || !independentInt(nextIndependent, "getStep", 0) ||
        failed(callMethod(machine, independent, "moveTriggerToFront", &explicitIndependent, 1, nullptr)) ||
        failed(callMethod(machine, independentIterator, "reset", nullptr, 0, nullptr)) ||
        failed(callMethod(machine, independentIterator, "get", nullptr, 0, &independentCurrent)) ||
        independentCurrent.m_value.m_ref != explicitIndependent.m_value.m_ref) return 1;
    stepIndependentSequencers(machine, 63);
    if (fieldFloat(independentAction, &machine, "count", 0) != 4 ||
        !independentInt(independent, "getNumTriggers", 0) ||
        failed(callMethod(machine, independent, "setTrigger", independentArgs, 3, nullptr)) ||
        failed(callMethod(machine, gmVariable(independentAction), "tagForRemoval", nullptr, 0, nullptr))) return 1;
    stepIndependentSequencers(machine, 1);
    if (!independentInt(independent, "getNumTriggers", 0)) return 1;

    const gmType independentMarkerType = machine.CreateUserType("__independent_snapshot_marker");
    machine.RegisterUserCallbacks(independentMarkerType, nullptr, destroySnapshotMarker);
    const gmVariable holder = ((gmTableObject*)GM_MOBJECT(&machine, independent.m_value.m_ref))
                                  ->Get(&machine, "_hostIndependentSequencer");
    auto* clearIndependent = machine.AllocTableObject();
    clearIndependent->Set(&machine, "_hostIndependentSequencer", holder);
    bindMethod(&machine, clearIndependent, "execute", clearIndependentAndCollect);
    auto* collectedAction = machine.AllocTableObject();
    bindMethod(&machine, collectedAction, "execute", countSnapshotTrigger);
    collectedAction->Set(&machine, "marker", gmVariable(machine.AllocUserObject(nullptr, independentMarkerType)));
    const gmVariable clearArgs[] = {gmVariable(0), gmVariable(clearIndependent)};
    const gmVariable snapshotArgs[] = {gmVariable(0), gmVariable(collectedAction), gmVariable(0)};
    if (failed(callMethod(machine, independent, "setTrigger", clearArgs, 2, nullptr)) ||
        failed(callMethod(machine, independent, "setTrigger", snapshotArgs, 3, nullptr)) ||
        failed(callMethod(machine, independent, "setBPM", &bpm, 1, nullptr)) ||
        failed(callMethod(machine, independent, "restart", nullptr, 0, nullptr))) return 1;
    stepIndependentSequencers(machine, 1);
    if (snapshotExecutions != 1 || snapshotDestructions != 0 ||
        !independentInt(independent, "getNumTriggers", 0)) {
        std::fputs("independent callback snapshot lifetime failed\n", stderr); return 1;
    }
    machine.CollectGarbage(true);
    machine.CollectGarbage(true);
    if (snapshotDestructions != 1) {
        std::fputs("independent callback actions retained\n", stderr); return 1;
    }
    snapshotExecutions = 0;
    snapshotDestructions = 0;

    auto* createAction = machine.AllocTableObject();
    bindMethod(&machine, createAction, "execute", createIndependentDuringTrigger);
    const gmVariable createArgs[] = {gmVariable(0), gmVariable(createAction), gmVariable(0)};
    if (failed(callMethod(machine, independent, "setTrigger", createArgs, 3, nullptr)) ||
        failed(callMethod(machine, independent, "setBPM", &bpm, 1, nullptr)) ||
        failed(callMethod(machine, independent, "restart", nullptr, 0, nullptr))) return 1;
    stepIndependentSequencers(machine, 1);
    if (machine.GetGlobals()->Get(&machine, "createdDuringTrigger").m_type != GM_TABLE) {
        std::fputs("independent sequencer registry reentrancy failed\n", stderr); return 1;
    }
    machine.GetGlobals()->Set(&machine, "createdDuringTrigger", gmVariable(GM_NULL, 0));
    auto* retainedAction = machine.AllocTableObject();
    bindMethod(&machine, retainedAction, "execute", countSnapshotTrigger);
    retainedAction->Set(&machine, "marker", gmVariable(machine.AllocUserObject(nullptr, independentMarkerType)));
    const gmVariable retainedArgs[] = {gmVariable(0), gmVariable(retainedAction)};
    if (failed(callMethod(machine, independent, "setTrigger", retainedArgs, 2, nullptr)) ||
        failed(callMethod(machine, independent, "setBPM", &bpm, 1, nullptr)) ||
        failed(callMethod(machine, independent, "restart", nullptr, 0, nullptr)) ||
        failed(callMethod(machine, independent, "getAllTriggers", nullptr, 0, &independentIterator))) return 1;
    machine.GetGlobals()->Set(&machine, "independentIterator", independentIterator);
    machine.GetGlobals()->Set(&machine, "independentTest", gmVariable(GM_NULL, 0));
    independent.Nullify();
    machine.CollectGarbage(true);
    machine.CollectGarbage(true);
    if (!independentInt(independentIterator, "isValid", 1) || snapshotDestructions != 0) return 1;
    stepIndependentSequencers(machine, 1);
    if (snapshotExecutions != 1) {
        std::fputs("independent iterator owner lifetime failed\n", stderr); return 1;
    }
    machine.GetGlobals()->Set(&machine, "independentIterator", gmVariable(GM_NULL, 0));
    independentIterator.Nullify();
    machine.CollectGarbage(true);
    machine.CollectGarbage(true);
    stepIndependentSequencers(machine, 1);
    if (!g_independentSequencers.empty() || snapshotDestructions != 1) {
        std::fputs("independent trigger owner collection failed\n", stderr); return 1;
    }
    snapshotExecutions = 0;
    snapshotDestructions = 0;
    g_seqSteps = 32;
    g_seqStep = 3;
    g_seqPattern = 0;
    g_seqPatterns = 1;
    g_seqTrigs.clear();
    auto& triggers = g_seqTrigs;
    auto slot = [&](int pattern, int step) -> std::vector<SeqTrig>& { return triggers[{pattern, step}]; };
    const gmVariable note(2);
    gmVariable result;
    g_seqAcc = 3.5;
    const gmVariable negative(-1);
    if (failed(callFunction(machine, machine.AllocFunctionObject(gm_seqGoto),
                            gmVariable(GM_NULL, 0), &negative, 1, nullptr)) ||
        g_seqStep != 31 || g_seqAcc != 3.5) return 1;
    const gmVariable unwrapped[] = {negative, gmVariable(0)};
    if (failed(callFunction(machine, machine.AllocFunctionObject(gm_seqGoto),
                            gmVariable(GM_NULL, 0), unwrapped, 2, nullptr)) ||
        g_seqStep != -1 || g_seqAcc != 3.5) return 1;
    const gmVariable raw(65);
    if (failed(callFunction(machine, machine.AllocFunctionObject(gm_seqSetCurrentStep),
                            gmVariable(GM_NULL, 0), &raw, 1, nullptr)) ||
        g_seqStep != 65 || g_seqAcc != 3.5) return 1;
    if (failed(callFunction(machine, machine.AllocFunctionObject(gm_seqGoto),
                            gmVariable(GM_NULL, 0), &raw, 1, nullptr)) ||
        g_seqStep != 1 || g_seqAcc != 3.5) return 1;
    g_seqStep = 3;
    if (failed(callFunction(machine, machine.AllocFunctionObject(gm_seqNextNote),
                            gmVariable(GM_NULL, 0), &note, 1, &result)) ||
        result.m_type != GM_INT || result.m_value.m_int != 4) return 1;
    for (const auto& test : {std::pair{-33, 31}, {32, 0}, {65, 1}}) {
        const gmVariable arg(test.first);
        if (failed(callFunction(machine, machine.AllocFunctionObject(gm_seqWrappedStep),
                                gmVariable(GM_NULL, 0), &arg, 1, &result)) ||
            result.m_type != GM_INT || result.m_value.m_int != test.second) {
            std::fputs("wrapped-step contract failed\n", stderr);
            return 1;
        }
    }
    auto* action = machine.AllocTableObject();
    const gmVariable mainSixteenthArgs[] = {gmVariable(-1), gmVariable(action), gmVariable(0)};
    gmVariable mainSixteenth;
    if (failed(callFunction(machine, machine.AllocFunctionObject(gm_seqSetTrigger16),
                            gmVariable(GM_NULL, 0), mainSixteenthArgs, 3, &mainSixteenth)) ||
        !independentInt(mainSixteenth, "getStep", 30) ||
        failed(callFunction(machine, machine.AllocFunctionObject(gm_seqClear),
                            gmVariable(GM_NULL, 0), nullptr, 0, nullptr))) return 1;
    const gmVariable args[] = {note, gmVariable(action), gmVariable(0)};
    if (failed(callFunction(machine, machine.AllocFunctionObject(gm_seqSetTriggerOnNext),
                            gmVariable(GM_NULL, 0), args, 3, &result)) ||
        slot(0, 4).size() != 1 ||
        result.m_type != GM_TABLE || result.m_value.m_ref != slot(0, 4)[0].object.m_value.m_ref ||
        slot(0, 4)[0].action.m_value.m_ref != args[1].m_value.m_ref ||
        slot(0, 4)[0].looped) {
        std::fputs("next-note trigger contract failed\n", stderr);
        return 1;
    }
    bindMethod(&machine, action, "execute", countTrigger);
    addSeqTrigger(&machine, 4, gmVariable(action), true);
    if (slot(0, 4).size() != 2 || slot(0, 4)[0].id == slot(0, 4)[1].id) {
        std::fputs("duplicate trigger insertion contract failed\n", stderr);
        return 1;
    }
    const uint64_t loopingId = slot(0, 4)[1].id;
    g_seqAcc = 0;
    g_seqMs = 10;
    g_seqRunning = true;
    g_seqPaused = false;
    stepSequencer(machine, 10);
    if (fieldFloat(action, &machine, "count", 0) != 2 ||
        slot(0, 4).size() != 1 || slot(0, 4)[0].id != loopingId) {
        std::fputs("duplicate trigger lifetime contract failed\n", stderr);
        return 1;
    }
    const gmVariable late = addSeqTrigger(&machine, -1, gmVariable(action), false);
    const gmVariable early = addSeqTrigger(&machine, 1, gmVariable(action), true);
    gmVariable iterator;
    if (failed(callFunction(machine, machine.AllocFunctionObject(gm_seqGetAllTriggers),
                            gmVariable(GM_NULL, 0), nullptr, 0, &iterator)) || iterator.m_type != GM_TABLE)
        return 1;
    machine.GetGlobals()->Set(&machine, "contractIterator", iterator);
    machine.CollectGarbage(true);
    auto read = [&](gmVariable self, const char* method, gmVariable& out) {
        return !failed(callMethod(machine, self, method, nullptr, 0, &out));
    };
    auto checkInt = [&](gmVariable self, const char* method, int expected) {
        gmVariable value;
        return read(self, method, value) && value.m_type == GM_INT && value.m_value.m_int == expected;
    };
    gmVariable current, returnedAction;
    if (!checkInt(iterator, "isValid", 1) || !checkInt(iterator, "size", 3) || !read(iterator, "get", current) ||
        current.m_value.m_ref != early.m_value.m_ref || !checkInt(current, "getStep", 1) ||
        !checkInt(current, "getPattern", 0) || !checkInt(current, "getLooped", 1) ||
        !read(current, "getAction", returnedAction) || returnedAction.m_value.m_ref != args[1].m_value.m_ref)
        return 1;
    const gmVariable middle = addSeqTrigger(&machine, 2, gmVariable(action), false);
    if (failed(callMethod(machine, iterator, "goToNext", nullptr, 0, nullptr)) ||
        !read(iterator, "get", current) || current.m_value.m_ref != middle.m_value.m_ref ||
        failed(callMethod(machine, iterator, "goToNext", nullptr, 0, nullptr)) ||
        !read(iterator, "get", current) || !checkInt(current, "getStep", 4) ||
        failed(callMethod(machine, iterator, "goToNext", nullptr, 0, nullptr)) ||
        !read(iterator, "get", current) || current.m_value.m_ref != late.m_value.m_ref ||
        !checkInt(current, "getStep", 31) || !checkInt(current, "getLooped", 0) ||
        failed(callMethod(machine, iterator, "goToNext", nullptr, 0, nullptr)) ||
        !checkInt(iterator, "isValid", 0) ||
        failed(callMethod(machine, iterator, "reset", nullptr, 0, nullptr)) ||
        !read(iterator, "get", current) || current.m_value.m_ref != early.m_value.m_ref ||
        failed(callFunction(machine, machine.AllocFunctionObject(gm_seqClear),
                            gmVariable(GM_NULL, 0), nullptr, 0, nullptr)) ||
        !checkInt(iterator, "isValid", 0)) {
        std::fputs("live trigger iterator contract failed\n", stderr);
        return 1;
    }
    auto* tagged = machine.AllocTableObject();
    bindMethod(&machine, tagged, "execute", countAndTagTrigger);
    const gmVariable taggedAction(tagged);
    addSeqTrigger(&machine, 5, taggedAction, true);
    addSeqTrigger(&machine, 5, taggedAction, false);
    addSeqTrigger(&machine, 8, taggedAction, true);
    if (!checkInt(taggedAction, "isTaggedForRemoval", 0)) return 1;
    g_seqStep = 4;
    g_seqAcc = 0;
    stepSequencer(machine, 40);
    if (fieldFloat(tagged, &machine, "count", 0) != 2 ||
        !checkInt(taggedAction, "isTaggedForRemoval", 1) ||
        slot(0, 5).size() != 1 || slot(0, 8).size() != 1) {
        std::fputs("queued trigger tagging contract failed\n", stderr);
        return 1;
    }
    g_seqRunning = false;
    stepSequencer(machine, 0);
    if (!slot(0, 5).empty() || !slot(0, 8).empty()) {
        std::fputs("tagged trigger cleanup contract failed\n", stderr);
        return 1;
    }
    g_seqRunning = true;
    g_seqStep = -3;
    g_seqAcc = 0;
    if (failed(callFunction(machine, machine.AllocFunctionObject(gm_seqGetCurrentStep16),
                            gmVariable(GM_NULL, 0), nullptr, 0, &result)) ||
        result.m_type != GM_INT || result.m_value.m_int != -1 ||
        failed(callFunction(machine, machine.AllocFunctionObject(gm_seqNoteTime),
                            gmVariable(GM_NULL, 0), &note, 1, &result)) ||
        result.m_type != GM_FLOAT || result.m_value.m_float != 40.0f ||
        failed(callFunction(machine, machine.AllocFunctionObject(gm_seqMsTillNext16),
                            gmVariable(GM_NULL, 0), nullptr, 0, &result)) ||
        result.m_type != GM_FLOAT || result.m_value.m_float != 10.0f) return 1;
    stepSequencer(machine, 10);
    if (g_seqStep != -2 ||
        failed(callFunction(machine, machine.AllocFunctionObject(gm_seqMsTillNext16),
                            gmVariable(GM_NULL, 0), nullptr, 0, &result)) ||
        result.m_type != GM_FLOAT || result.m_value.m_float != 20.0f) return 1;
    g_seqStep = 65;
    stepSequencer(machine, 10);
    if (g_seqStep != 0) return 1;
    if (failed(callFunction(machine, machine.AllocFunctionObject(gm_seqClear),
                            gmVariable(GM_NULL, 0), nullptr, 0, nullptr))) return 1;
    auto* patternAction = machine.AllocTableObject();
    bindMethod(&machine, patternAction, "execute", countTrigger);
    const gmVariable actionValue(patternAction);
    const gmVariable length(3);
    const gmVariable steps(4);
    if (failed(callFunction(machine, machine.AllocFunctionObject(gm_seqSetLoopLen),
                            gmVariable(GM_NULL, 0), &length, 1, nullptr)) ||
        failed(callFunction(machine, machine.AllocFunctionObject(gm_seqSetNumSteps),
                            gmVariable(GM_NULL, 0), &steps, 1, nullptr))) return 1;
    const gmVariable explicitArgs[] = {gmVariable(1), gmVariable(0), actionValue, gmVariable(0)};
    gmVariable explicitTrigger;
    if (failed(callFunction(machine, machine.AllocFunctionObject(gm_seqSetTrigger),
                            gmVariable(GM_NULL, 0), explicitArgs, 4, &explicitTrigger)) ||
        !checkInt(explicitTrigger, "getPattern", 1) || !checkInt(explicitTrigger, "getStep", 0) ||
        !checkInt(explicitTrigger, "getLooped", 0)) return 1;
    const gmVariable loopArgs[] = {gmVariable(1), gmVariable(1), actionValue};
    gmVariable loopTrigger;
    if (failed(callFunction(machine, machine.AllocFunctionObject(gm_seqSetTrigger),
                            gmVariable(GM_NULL, 0), loopArgs, 3, &loopTrigger)) ||
        !checkInt(loopTrigger, "getLooped", 1)) return 1;
    const gmVariable prior = addSeqTrigger(&machine, 3, actionValue, true);
    g_seqPattern = 0;
    g_seqStep = 3;
    const gmVariable beat(0);
    if (failed(callFunction(machine, machine.AllocFunctionObject(gm_seqNextNotePattern),
                            gmVariable(GM_NULL, 0), &beat, 1, &result)) ||
        result.m_type != GM_INT || result.m_value.m_int != 1) return 1;
    const gmVariable nextArgs[] = {beat, actionValue, gmVariable(0)};
    gmVariable nextTrigger;
    if (failed(callFunction(machine, machine.AllocFunctionObject(gm_seqSetTriggerOnNext),
                            gmVariable(GM_NULL, 0), nextArgs, 3, &nextTrigger)) ||
        !checkInt(nextTrigger, "getPattern", 1) || !checkInt(nextTrigger, "getStep", 0)) return 1;
    if (failed(callFunction(machine, machine.AllocFunctionObject(gm_seqGetAllTriggers),
                            gmVariable(GM_NULL, 0), nullptr, 0, &iterator)) ||
        !read(iterator, "get", current) || current.m_value.m_ref != prior.m_value.m_ref ||
        failed(callMethod(machine, iterator, "goToNext", nullptr, 0, nullptr)) ||
        !read(iterator, "get", current) || current.m_value.m_ref != explicitTrigger.m_value.m_ref ||
        failed(callMethod(machine, iterator, "goToNext", nullptr, 0, nullptr)) ||
        !read(iterator, "get", current) || current.m_value.m_ref != nextTrigger.m_value.m_ref ||
        failed(callMethod(machine, iterator, "goToNext", nullptr, 0, nullptr)) ||
        !read(iterator, "get", current) || current.m_value.m_ref != loopTrigger.m_value.m_ref)
        return 1;
    if (failed(callFunction(machine, machine.AllocFunctionObject(gm_seqNumTriggers),
                            gmVariable(GM_NULL, 0), nullptr, 0, &result)) ||
        result.m_type != GM_INT || result.m_value.m_int != 4 ||
        failed(callFunction(machine, machine.AllocFunctionObject(gm_seqMoveTriggerToFront),
                            gmVariable(GM_NULL, 0), &nextTrigger, 1, nullptr)) ||
        failed(callMethod(machine, iterator, "reset", nullptr, 0, nullptr)) ||
        failed(callMethod(machine, iterator, "goToNext", nullptr, 0, nullptr)) ||
        !read(iterator, "get", current) || current.m_value.m_ref != nextTrigger.m_value.m_ref ||
        failed(callMethod(machine, iterator, "goToNext", nullptr, 0, nullptr)) ||
        !read(iterator, "get", current) || current.m_value.m_ref != explicitTrigger.m_value.m_ref)
        return 1;
    g_seqAcc = 0;
    stepSequencer(machine, 10);
    if (g_seqPattern != 1 || g_seqStep != 0 || fieldFloat(patternAction, &machine, "count", 0) != 2 ||
        !slot(1, 0).empty()) return 1;
    stepSequencer(machine, 10);
    if (g_seqPattern != 1 || g_seqStep != 1 || fieldFloat(patternAction, &machine, "count", 0) != 3)
        return 1;
    stepSequencer(machine, 70);
    if (g_seqPattern != 1 || g_seqStep != 2) return 1;
    for (int i = 0; i < 6; ++i) stepSequencer(machine, 10);
    if (g_seqPattern != 0 || g_seqStep != 0) return 1;
    const gmVariable shorter(2);
    if (failed(callFunction(machine, machine.AllocFunctionObject(gm_seqSetNumSteps),
                            gmVariable(GM_NULL, 0), &shorter, 1, nullptr)) ||
        slot(0, 3).size() != 1) return 1;
    g_seqPattern = 2;
    g_seqStep = 1;
    if (nextNotePattern(0) != 0) return 1;

    if (failed(callFunction(machine, machine.AllocFunctionObject(gm_seqClear),
                            gmVariable(GM_NULL, 0), nullptr, 0, nullptr))) return 1;
    const gmType markerType = machine.CreateUserType("__snapshot_marker");
    machine.RegisterUserCallbacks(markerType, nullptr, destroySnapshotMarker);
    auto* clearAction = machine.AllocTableObject();
    bindMethod(&machine, clearAction, "execute", clearAndCollectTriggers);
    auto* snapshotAction = machine.AllocTableObject();
    bindMethod(&machine, snapshotAction, "execute", countSnapshotTrigger);
    snapshotAction->Set(&machine, "marker", gmVariable(machine.AllocUserObject(nullptr, markerType)));
    addSeqTrigger(&machine, 0, gmVariable(clearAction), true);
    addSeqTrigger(&machine, 0, gmVariable(snapshotAction), false);
    g_seqPattern = 0;
    g_seqStep = -1;
    g_seqAcc = 0;
    stepSequencer(machine, 10);
    if (snapshotExecutions != 1 || snapshotDestructions != 0 || !g_seqTrigs.empty()) {
        std::fputs("trigger callback snapshot lifetime failed\n", stderr); return 1;
    }
    machine.CollectGarbage(true);
    machine.CollectGarbage(true);
    if (snapshotDestructions != 1) {
        std::fputs("trigger actions retained after removal\n", stderr); return 1;
    }
    auto* scale = machine.AllocTableObject();
    scale->Set(&machine, "_hostProc", gmVariable(machine.AllocStringObject("Platformer_ScaleOfTheWorld")));
    machine.GetGlobals()->Set(&machine, "scaleFixture", gmVariable(scale));
    installProcessMethods(machine, gmVariable(scale));
    auto* position = machine.AllocTableObject();
    machine.GetGlobals()->Set(&machine, "scalePosition", gmVariable(position));
    auto scaleInt = [&](const char* name, int expected, const gmVariable* args = nullptr, int count = 0) {
        gmVariable value;
        if (failed(callMethod(machine, gmVariable(scale), name, args, count, &value)) ||
            value.m_type != GM_INT || value.m_value.m_int != expected) {
            std::fprintf(stderr, "scale %s expected %d\n", name, expected);
            return false;
        }
        return true;
    };
    auto scaleSet = [&](const char* name, int value) {
        const gmVariable argument(value);
        return !failed(callMethod(machine, gmVariable(scale), name, &argument, 1, nullptr));
    };
    auto* playerEntities = machine.AllocTableObject();
    machine.GetGlobals()->Set(&machine, "__ss_all", gmVariable(playerEntities));
    const int emptyTranspose = (int)(-9999999.0f / (7.0f * 2.440000057220459f));
    if (!scaleInt("getCurrentTransposeIndex", emptyTranspose)) return 1;
    auto addScaleEntity = [&](int slot, bool player, float y) {
        auto* shell = machine.AllocTableObject();
        shell->Set(&machine, "_hostPlayer", gmVariable(player ? 1 : 0));
        auto* behavior = machine.AllocTableObject();
        behavior->Set(&machine, "Entity", gmVariable(shell));
        auto* physics = machine.AllocTableObject();
        auto* body = machine.AllocTableObject();
        body->Set(&machine, "y", gmVariable(y));
        physics->Set(&machine, "body", gmVariable(body));
        behavior->Set(&machine, "PhysicsData", gmVariable(physics));
        playerEntities->Set(&machine, slot, gmVariable(behavior));
        return body;
    };
    addScaleEntity(0, false, 999.0f);
    auto* lowerPlayer = addScaleEntity(1, true, -40.0f);
    auto* higherPlayer = addScaleEntity(2, true, 80.0f);
    if (!scaleInt("getCurrentTransposeIndex", 4)) return 1;
    higherPlayer->Set(&machine, "y", gmVariable(-50.0f));
    if (!scaleInt("getCurrentTransposeIndex", -2)) return 1;
    lowerPlayer->Set(&machine, "y", gmVariable(-99999999.0f));
    higherPlayer->Set(&machine, "y", gmVariable(-99999999.0f));
    if (!scaleInt("getCurrentTransposeIndex", emptyTranspose)) return 1;
    const gmVariable positionArgs[] = {gmVariable(position), gmVariable(0)};
    position->Set(&machine, "y", gmVariable(0.0f));
    if (!scaleInt("getRootNote", 48) || !scaleInt("getNumNotesPerOctave", 7) ||
        !scaleInt("getNoteWithPositionAndOffset", 48, positionArgs, 2)) return 1;
    position->Set(&machine, "y", gmVariable(20.74f));
    if (!scaleInt("getNoteIndexWithPositionAndOffset", 0, positionArgs, 2) ||
        !scaleInt("getNoteWithPositionAndOffset", 60, positionArgs, 2)) return 1;
    position->Set(&machine, "y", gmVariable(-1.22f));
    if (!scaleInt("getNoteWithPositionAndOffset", 60, positionArgs, 2)) return 1;
    position->Set(&machine, "y", gmVariable(-40.0f));
    const gmVariable penArgs[] = {gmVariable(position), gmVariable(1)};
    if (!scaleInt("getTransposeIndex", -2, positionArgs, 2) ||
        !scaleInt("getTransposeIndex", -1, penArgs, 2)) return 1;
    const gmVariable boundsArgs[] = {gmVariable(-2), gmVariable(1)};
    gmVariable bound;
    if (failed(callMethod(machine, gmVariable(scale), "getTransposeBottom", boundsArgs, 2, &bound)) ||
        bound.m_type != GM_FLOAT || std::abs(bound.m_value.m_float - -73.2f) > 0.001f ||
        failed(callMethod(machine, gmVariable(scale), "getTransposeTop", boundsArgs, 2, &bound)) ||
        bound.m_type != GM_FLOAT || std::abs(bound.m_value.m_float - -36.6f) > 0.001f) return 1;
    position->Set(&machine, "y", gmVariable(-1.22f));
    const gmVariable advancedArgs[] = {gmVariable(position), gmVariable(14)};
    if (!scaleInt("getNoteWithPositionAndOffset", 84, advancedArgs, 2)) return 1;
    if (!scaleSet("setModeIndex", -1) || !scaleInt("getModeIndex", -1) ||
        !scaleInt("getRootNote", 47) || !scaleSet("setModeIndex", -7) ||
        !scaleInt("getRootNote", 24) || !scaleSet("setModeIndex", 7) ||
        !scaleInt("getRootNote", 60) || !scaleSet("setTranspose", 50) ||
        !scaleInt("getRootNote", 95) || !scaleSet("setTranspose", -100) ||
        !scaleInt("getRootNote", 0) || !scaleSet("setTranspose", 0) ||
        !scaleSet("setModeIndex", 0)) return 1;
    const int roots[] = {48, 48, 45, 48};
    const int sizes[] = {7, 5, 7, 12};
    const char* names[] = {"MAJ", "PEN", "MIN", "CHR"};
    const std::vector<std::vector<int>> notes = {
        {48, 50, 52, 53, 55, 57, 59},
        {48, 50, 52, 55, 57, 60, 62, 64, 67, 69, 72, 74, 76, 79, 81},
        {45, 47, 48, 50, 52, 53, 55, 57, 59, 60, 62, 64, 65, 67, 69},
        {48, 49, 50, 51, 52, 53, 54, 55, 56, 57, 58, 59, 60, 61, 62, 63, 64}
    };
    position->Set(&machine, "y", gmVariable(0.0f));
    for (int i = 0; i < 4; ++i) {
        gmVariable name;
        if (!scaleSet("setScaleIndex", i) || !scaleInt("getRootNote", roots[i]) ||
            !scaleInt("getNumNotesPerOctave", sizes[i]) ||
            failed(callMethod(machine, gmVariable(scale), "getCurrentScaleDescription", nullptr, 0, &name)) ||
            name.m_type != GM_STRING ||
            std::strcmp(((gmStringObject*)GM_MOBJECT(&machine, name.m_value.m_ref))->GetString(), names[i]))
            return 1;
        for (size_t j = 0; j < notes[i].size(); ++j) {
            const gmVariable args[] = {gmVariable(position), gmVariable((int)j + 1)};
            if (!scaleInt("getNoteWithPositionAndOffset", notes[i][j], args, 2)) return 1;
        }
    }
    if (failed(callMethod(machine, gmVariable(scale), "nextScale", nullptr, 0, nullptr)) ||
        !scaleInt("getScaleIndex", 0) ||
        failed(callMethod(machine, gmVariable(scale), "lastScale", nullptr, 0, nullptr)) ||
        !scaleInt("getScaleIndex", 3) || !scaleSet("setModeIndex", 16777217) ||
        !scaleInt("getModeIndex", 16777217)) return 1;
    return 0;
}
