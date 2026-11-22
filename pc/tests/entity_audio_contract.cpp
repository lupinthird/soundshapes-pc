#define main soundshapes_host_entry
#include "../src/gm_run.cpp"
#undef main

int GM_CDECL fixtureAudibility(gmThread* thread) {
    thread->PushFloat(0.25f);
    return GM_OK;
}

int main() {
    gmMachine machine;
    registerRetailNotes(machine);
    if (machine.GetGlobals()->Get(&machine, "C0").m_value.m_int != 0 ||
        machine.GetGlobals()->Get(&machine, "C4").m_value.m_int != 48 ||
        machine.GetGlobals()->Get(&machine, "A4").m_value.m_int != 57 ||
        machine.GetGlobals()->Get(&machine, "B7").m_value.m_int != 95 ||
        machine.GetGlobals()->Get(&machine, "BASE_NOTE").m_value.m_int != 96 ||
        retailNoteFromName("Cs4") != 49 || retailNoteFromName("BASE_NOTE") != 96 ||
        retailNoteFromName("C#4") != -1 || retailNoteFromName("C8") != -1 ||
        retailNoteFromName("Es4") != -1) return 1;
    gmVariable lookupArgs[] = {gmVariable(machine.AllocStringObject("C0"))};
    gmVariable lookup;
    if (failed(callFunction(machine, machine.AllocFunctionObject(gm_getNoteNumber),
                            gmVariable(GM_NULL, 0), lookupArgs, 1, &lookup)) ||
        lookup.m_type != GM_INT || lookup.m_value.m_int != 0) return 1;
    auto* shell = machine.AllocTableObject();
    auto* behavior = machine.AllocTableObject();
    shell->Set(&machine, "_hostBehavior", gmVariable(behavior));
    behavior->Set(&machine, "Entity", gmVariable(shell));
    machine.GetGlobals()->Set(&machine, "fixture", gmVariable(behavior));
    bindEntityShell(&machine, shell, "fixture");
    installEntityBehaviorMethods(&machine, behavior);

    Sample sample;
    sample.rate = 48000;
    sample.mono.assign(256, 1);
    g_samples["fixture.wav"] = std::make_shared<const Sample>(sample);
    g_samples["unload.wav"] = std::make_shared<const Sample>(sample);
    machine.RegisterLibraryFunction("unloadAllSounds", gm_audioUnloadAllSounds, "Audio");
    machine.RegisterLibraryFunction("unloadSound", gm_audioUnloadSound, "Audio");
    const gmVariable audio = machine.GetGlobals()->Get(&machine, "Audio");
    gmVariable unloadResult;
    if (failed(callMethod(machine, audio, "unloadAllSounds", nullptr, 0, &unloadResult)) ||
        unloadResult.m_type != GM_NULL || g_samples.count("fixture.wav") != 1) return 1;
    const int retainedVoice = g_audio.play(g_samples["unload.wav"], 60, 1, 0);
    const gmVariable unloadPath(machine.AllocStringObject("unload.wav"));
    if (!retainedVoice || failed(callMethod(machine, audio, "unloadSound", &unloadPath, 1, &unloadResult)) ||
        unloadResult.m_type != GM_NULL || g_samples.count("unload.wav") != 0 ||
        g_samples.count("fixture.wav") != 1) return 1;
    float retainedOutput[2]{};
    g_audio.mix(retainedOutput, 1);
    if (retainedOutput[0] != 1 || retainedOutput[1] != 1) return 1;
    g_audio.stop(retainedVoice);
    g_audio.mix(retainedOutput, 1);
    auto call = [&](gmTableObject* receiver, const char* method, const gmVariable* args, int count) {
        gmVariable result;
        result.Nullify();
        if (failed(callMethod(machine, gmVariable(receiver), method, args, count, &result))) {
            std::fprintf(stderr, "%s failed\n", method);
            std::exit(1);
        }
        return result;
    };
    auto getFloat = [](gmVariable v) { return v.m_type == GM_FLOAT ? v.m_value.m_float : -99.0f; };
    auto near = [](float a, float b) { return std::abs(a - b) < 0.0001f; };
    machine.RegisterLibraryFunction("loadSoundSlicker", gm_audioLoadSlicker, "Audio");
    machine.RegisterLibraryFunction("spawnSoundSlicker", gm_audioSpawnSlicker, "Audio");
    machine.RegisterLibraryFunction("playSoundSlicker", gm_audioPlaySlicker, "Audio");
    machine.RegisterLibraryFunction("getNumDiracDSPsUsed", gm_audioSlickersUsed, "Audio");
    machine.RegisterLibraryFunction("getNumDiracDSPsFree", gm_audioSlickersFree, "Audio");
    machine.RegisterLibraryFunction("checkDiracPoolIntegrity", gm_audioSlickerIntegrity, "Audio");
    gmVariable slickerArgs[] = {gmVariable(machine.AllocStringObject("fixture.wav")),
        gmVariable(100.0f), gmVariable(0), gmVariable(1.0f), gmVariable(0.9f)};
    gmVariable slickerResult;
    if (failed(callMethod(machine, audio, "loadSoundSlicker", slickerArgs, 1, &slickerResult)) ||
        slickerResult.m_type != GM_INT || slickerResult.m_value.m_int != 1 ||
        failed(callMethod(machine, audio, "spawnSoundSlicker", slickerArgs, 5, &slickerResult)) ||
        slickerResult.m_type != GM_INT || !slickerResult.m_value.m_int) return 1;
    const int slickerID = slickerResult.m_value.m_int;
    if (failed(callMethod(machine, audio, "getNumDiracDSPsUsed", nullptr, 0, &slickerResult)) ||
        slickerResult.m_type != GM_INT || slickerResult.m_value.m_int != 1 ||
        failed(callMethod(machine, audio, "getNumDiracDSPsFree", nullptr, 0, &slickerResult)) ||
        slickerResult.m_type != GM_INT || slickerResult.m_value.m_int != 6 ||
        failed(callMethod(machine, audio, "checkDiracPoolIntegrity", nullptr, 0, &slickerResult)) ||
        slickerResult.m_type != GM_INT || slickerResult.m_value.m_int != 0) return 1;
    g_audio.mix(retainedOutput, 1);
    if (retainedOutput[0] != 0 || !g_audio.alive(slickerID)) return 1;
    gmVariable playSlickerArgs[] = {gmVariable(slickerID), gmVariable(1.0f), gmVariable(1), gmVariable(0.5f)};
    if (failed(callMethod(machine, audio, "playSoundSlicker", playSlickerArgs, 4, &slickerResult)) ||
        slickerResult.m_type != GM_INT || slickerResult.m_value.m_int != slickerID) return 1;
    g_audio.mix(retainedOutput, 1);
    if (!near(retainedOutput[0], 0) || !near(retainedOutput[1], 0.5f)) return 1;
    g_audio.stop(slickerID);
    g_audio.mix(retainedOutput, 1);
    if (failed(callMethod(machine, audio, "checkDiracPoolIntegrity", nullptr, 0, &slickerResult)) ||
        slickerResult.m_type != GM_INT || slickerResult.m_value.m_int != 1) return 1;
    machine.RegisterLibraryFunction("setVoiceSpeed", gm_audioSetSpeed, "Audio");
    machine.RegisterLibraryFunction("getVoiceSpeed", gm_audioGetSpeed, "Audio");
    const int speedVoice = g_audio.play(g_samples["fixture.wav"], 60, 1, 0);
    gmVariable speedArgs[] = {gmVariable(speedVoice), gmVariable(2.0f), gmVariable(100.0f)};
    gmVariable speedResult;
    if (!speedVoice || failed(callMethod(machine, audio, "setVoiceSpeed", speedArgs, 3, nullptr)) ||
        failed(callMethod(machine, audio, "getVoiceSpeed", speedArgs, 1, &speedResult)) ||
        !near(getFloat(speedResult), 1.0f)) return 1;
    g_audio.updatePitchBends(25);
    if (failed(callMethod(machine, audio, "getVoiceSpeed", speedArgs, 1, &speedResult)) ||
        !near(getFloat(speedResult), 1.25f)) return 1;
    speedArgs[1] = gmVariable(0.5f);
    speedArgs[2] = gmVariable(30);
    if (failed(callMethod(machine, audio, "setVoiceSpeed", speedArgs, 3, nullptr)) ||
        failed(callMethod(machine, audio, "getVoiceSpeed", speedArgs, 1, &speedResult)) ||
        !near(getFloat(speedResult), 0.5f)) return 1;
    g_audio.stop(speedVoice);
    if (failed(callMethod(machine, audio, "getVoiceSpeed", speedArgs, 1, &speedResult)) ||
        !near(getFloat(speedResult), 0.0f)) return 1;
    gmVariable mixerID = call(behavior, "getMixerID", nullptr, 0);
    if (mixerID.m_type != GM_INT || mixerID.m_value.m_int != 1000000 + entityTypeID("fixture") ||
        call(shell, "getMixerID", nullptr, 0).m_value.m_int != mixerID.m_value.m_int) return 1;
    gmVariable mixerData[] = {mixerID, gmVariable(7), gmVariable(3.0f), gmVariable(0.5f),
                              gmVariable(-0.2f), gmVariable(0.4f), gmVariable(0.3f), gmVariable(0.8f)};
    if (failed(callFunction(machine, machine.AllocFunctionObject(gm_setMixerData),
                            gmVariable(GM_NULL, 0), mixerData, 8, nullptr))) return 1;
    gmVariable channelID(7);
    gmVariable channel = call(behavior, "getMixerParams", &channelID, 1);
    gmVariable globalChannel;
    if (failed(callFunction(machine, machine.AllocFunctionObject(gm_globalMixerParams),
                            gmVariable(GM_NULL, 0), mixerData, 2, &globalChannel)) ||
        channel.m_type != GM_TABLE || globalChannel.m_type != GM_TABLE ||
        channel.m_value.m_ref != globalChannel.m_value.m_ref) return 1;
    auto* registered = (gmTableObject*)GM_MOBJECT(&machine, channel.m_value.m_ref);
    if (!near(getFloat(call(registered, "getGateSteps", nullptr, 0)), 3.0f) ||
        !near(getFloat(call(registered, "getGateStepsRand", nullptr, 0)), 0.5f) ||
        !near(getFloat(call(registered, "getMinPan", nullptr, 0)), -0.2f) ||
        !near(getFloat(call(registered, "getMaxVol", nullptr, 0)), 0.8f)) return 1;
    mixerData[7] = gmVariable(0.65f);
    if (failed(callFunction(machine, machine.AllocFunctionObject(gm_setMixerData),
                            gmVariable(GM_NULL, 0), mixerData, 8, nullptr)) ||
        !near(getFloat(call(registered, "getMaxVol", nullptr, 0)), 0.65f)) return 1;
    gmVariable iterator;
    if (failed(callFunction(machine, machine.AllocFunctionObject(gm_mixerChannelIDs),
                            gmVariable(GM_NULL, 0), &mixerID, 1, &iterator)) || iterator.m_type != GM_TABLE) return 1;
    auto* channelIDs = (gmTableObject*)GM_MOBJECT(&machine, iterator.m_value.m_ref);
    if (call(channelIDs, "get", nullptr, 0).m_value.m_int != 7) return 1;
    call(channelIDs, "goToNext", nullptr, 0);
    if (call(channelIDs, "isValid", nullptr, 0).m_value.m_int != 0) return 1;
    gmVariable overrideID(20000001);
    call(shell, "setMixerID", &overrideID, 1);
    if (call(behavior, "getMixerID", nullptr, 0).m_value.m_int != 20000001) return 1;
    gmVariable newChannel = call(behavior, "getMixerParams", &channelID, 1);
    if (newChannel.m_type != GM_TABLE) return 1;
    auto* defaults = (gmTableObject*)GM_MOBJECT(&machine, newChannel.m_value.m_ref);
    if (newChannel.m_value.m_ref == channel.m_value.m_ref ||
        !near(getFloat(call(defaults, "getMinVol", nullptr, 0)), 1.0f)) return 1;
    if (failed(callFunction(machine, machine.AllocFunctionObject(gm_mixerIDs),
                            gmVariable(GM_NULL, 0), nullptr, 0, &iterator)) || iterator.m_type != GM_TABLE) return 1;
    auto* ids = (gmTableObject*)GM_MOBJECT(&machine, iterator.m_value.m_ref);
    if (call(ids, "get", nullptr, 0).m_value.m_int != mixerID.m_value.m_int) return 1;
    call(ids, "goToNext", nullptr, 0);
    if (call(ids, "get", nullptr, 0).m_value.m_int != 20000001) return 1;
    call(ids, "goToNext", nullptr, 0);
    if (call(ids, "isValid", nullptr, 0).m_value.m_int != 0 ||
        failed(callFunction(machine, machine.AllocFunctionObject(gm_clearMixer),
                            gmVariable(GM_NULL, 0), nullptr, 0, nullptr))) return 1;
    channel = call(behavior, "getMixerParams", &channelID, 1);
    if (channel.m_type != GM_TABLE || channel.m_value.m_ref == newChannel.m_value.m_ref) return 1;
    auto* instrument = machine.AllocTableObject();
    machine.GetGlobals()->Set(&machine, "noteInstrument", gmVariable(instrument));
    instrument->Set(&machine, "dir", gmVariable(machine.AllocStringObject("notes")));
    bindMethod(&machine, instrument, "getSampleInfo", gm_getSampleInfo);
    g_sampleDirs["notes"] = {{36, 1, "notes/C3V1.wav"}, {48, 1, "notes/C4V1.wav"},
                             {48, 3, "notes/C4V3.wav"}};
    gmVariable requested(50.0f);
    gmVariable info = call(instrument, "getSampleInfo", &requested, 1);
    if (info.m_type != GM_TABLE) return 1;
    auto* sampleInfo = (gmTableObject*)GM_MOBJECT(&machine, info.m_value.m_ref);
    gmVariable selected = sampleInfo->Get(&machine, "sound");
    gmVariable playback = sampleInfo->Get(&machine, "note");
    if (selected.m_type != GM_STRING ||
        std::string(((gmStringObject*)GM_MOBJECT(&machine, selected.m_value.m_ref))->GetString()) != "notes/C4V1.wav" ||
        playback.m_type != GM_INT || playback.m_value.m_int != 50) return 1;
    gmVariable velocityArgs[] = {gmVariable(50), gmVariable(2)};
    info = call(instrument, "getSampleInfo", velocityArgs, 2);
    sampleInfo = (gmTableObject*)GM_MOBJECT(&machine, info.m_value.m_ref);
    selected = sampleInfo->Get(&machine, "sound");
    if (selected.m_type != GM_STRING ||
        std::string(((gmStringObject*)GM_MOBJECT(&machine, selected.m_value.m_ref))->GetString()) != "notes/C4V2.wav")
        return 1;
    velocityArgs[1] = gmVariable(4);
    info = call(instrument, "getSampleInfo", velocityArgs, 2);
    sampleInfo = (gmTableObject*)GM_MOBJECT(&machine, info.m_value.m_ref);
    selected = sampleInfo->Get(&machine, "sound");
    if (selected.m_type != GM_STRING ||
        std::string(((gmStringObject*)GM_MOBJECT(&machine, selected.m_value.m_ref))->GetString()) != "notes/C4V1.wav")
        return 1;
    velocityArgs[1] = gmVariable(0);
    info = call(instrument, "getSampleInfo", velocityArgs, 2);
    sampleInfo = (gmTableObject*)GM_MOBJECT(&machine, info.m_value.m_ref);
    selected = sampleInfo->Get(&machine, "sound");
    playback = sampleInfo->Get(&machine, "note");
    if (selected.m_type != GM_STRING ||
        *(((gmStringObject*)GM_MOBJECT(&machine, selected.m_value.m_ref))->GetString()) ||
        playback.m_type != GM_INT || playback.m_value.m_int != 48) return 1;
    requested = gmVariable(0);
    info = call(instrument, "getSampleInfo", &requested, 1);
    sampleInfo = (gmTableObject*)GM_MOBJECT(&machine, info.m_value.m_ref);
    playback = sampleInfo->Get(&machine, "note");
    if (playback.m_type != GM_INT || playback.m_value.m_int != 12) return 1;
    instrument->Set(&machine, "dir", gmVariable(machine.AllocStringObject("empty-notes")));
    info = call(instrument, "getSampleInfo", &requested, 1);
    sampleInfo = (gmTableObject*)GM_MOBJECT(&machine, info.m_value.m_ref);
    selected = sampleInfo->Get(&machine, "sound");
    playback = sampleInfo->Get(&machine, "note");
    if (selected.m_type != GM_STRING ||
        std::string(((gmStringObject*)GM_MOBJECT(&machine, selected.m_value.m_ref))->GetString()) !=
            "Platformer/sounds/error.mp3" ||
        playback.m_type != GM_INT || playback.m_value.m_int != 48) return 1;

    Sample ramp;
    ramp.rate = 48000;
    for (int i = 0; i < 128; ++i) ramp.mono.push_back(i / 128.0f);
    g_samples["note-ramp.wav"] = std::make_shared<const Sample>(ramp);
    for (const auto& test : {std::pair{0.0, 0.0625f}, {48.0, 1.0f}, {60.0, 2.0f}, {96.0, 1.0f}}) {
        int voice = playSampleFile("note-ramp.wav", test.first, 1, 0);
        float output[4];
        g_audio.mix(output, 2);
        if (!voice || !near(output[2], test.second / 128.0f)) return 1;
        g_audio.stop(voice);
        g_audio.mix(output, 1);
    }
    if (failed(callFunction(machine, machine.AllocFunctionObject(gm_audioDefaultBaseNote),
                            gmVariable(GM_NULL, 0), nullptr, 0, &lookup)) ||
        lookup.m_type != GM_INT || lookup.m_value.m_int != 48) return 1;
    const int changingVoice = playSampleFile("note-ramp.wav", 48, 1, 0);
    gmVariable pitchArgs[] = {gmVariable(changingVoice), gmVariable(60)};
    if (failed(callFunction(machine, machine.AllocFunctionObject(gm_audioSetVoiceNote),
                            gmVariable(GM_NULL, 0), pitchArgs, 2, nullptr))) return 1;
    float pitchOutput[4];
    g_audio.mix(pitchOutput, 2);
    if (!near(pitchOutput[2], 2.0f / 128)) return 1;
    pitchArgs[1] = gmVariable(96);
    if (failed(callFunction(machine, machine.AllocFunctionObject(gm_audioSetVoiceNote),
                            gmVariable(GM_NULL, 0), pitchArgs, 2, nullptr))) return 1;
    g_audio.mix(pitchOutput, 2);
    if (!near(pitchOutput[2] - pitchOutput[0], 1.0f / 128)) return 1;
    gmVariable bendArgs[] = {gmVariable(changingVoice), gmVariable(60), gmVariable(100)};
    if (failed(callFunction(machine, machine.AllocFunctionObject(gm_audioSetVoicePitchBend),
                            gmVariable(GM_NULL, 0), bendArgs, 3, nullptr))) return 1;
    g_audio.updatePitchBends(50);
    g_audio.setPosition(changingVoice, 0);
    g_audio.mix(pitchOutput, 2);
    if (!near(pitchOutput[2], 1.5f / 128)) return 1;
    bendArgs[1] = gmVariable(96);
    bendArgs[2] = gmVariable(0);
    if (failed(callFunction(machine, machine.AllocFunctionObject(gm_audioSetVoicePitchBend),
                            gmVariable(GM_NULL, 0), bendArgs, 3, nullptr))) return 1;
    g_audio.updatePitchBends(16.666667f);
    g_audio.setPosition(changingVoice, 0);
    g_audio.mix(pitchOutput, 2);
    if (!near(pitchOutput[2], 16.0f / 128)) return 1;
    gmVariable fadeArgs[] = {gmVariable(changingVoice), gmVariable(100)};
    if (failed(callFunction(machine, machine.AllocFunctionObject(gm_audioFadeOutVoice),
                            gmVariable(GM_NULL, 0), fadeArgs, 2, nullptr))) return 1;
    g_audio.updateFades(50);
    if (!near(g_audio.voiceVolume(changingVoice), 0.5f)) return 1;
    g_audio.stop(changingVoice);
    g_audio.mix(pitchOutput, 1);
    gmVariable playArgs[] = {gmVariable(machine.AllocStringObject("note-ramp.wav")),
                             gmVariable(-1.0f), gmVariable(0.5f)};
    if (failed(callFunction(machine, machine.AllocFunctionObject(gm_audioPlay),
                            gmVariable(GM_NULL, 0), playArgs, 3, &lookup)) ||
        lookup.m_type != GM_INT || !lookup.m_value.m_int) return 1;
    g_audio.mix(pitchOutput, 2);
    if (!near(pitchOutput[2], 0.5f / 128) || !near(pitchOutput[3], 0)) return 1;
    g_audio.stop(lookup.m_value.m_int);
    g_audio.mix(pitchOutput, 1);
    gmVariable fractionalArgs[] = {playArgs[0], gmVariable(60.9f), gmVariable(0),
                                   gmVariable(0), gmVariable(1)};
    if (failed(callFunction(machine, machine.AllocFunctionObject(gm_audioPlay),
                            gmVariable(GM_NULL, 0), fractionalArgs, 5, &lookup)) ||
        lookup.m_type != GM_INT || !lookup.m_value.m_int) return 1;
    g_audio.mix(pitchOutput, 2);
    if (!near(pitchOutput[2], 2.0f / 128)) return 1;
    g_audio.stop(lookup.m_value.m_int);
    g_audio.mix(pitchOutput, 1);
    float pcm[2];
    auto mix = [&]() { g_audio.mix(pcm, 1); return pcm[0]; };
    if (!near(getFloat(call(behavior, "getGlobalVolume", nullptr, 0)), 1)) return 1;
    gmVariable global(0.5f);
    call(behavior, "setGlobalVolume", &global, 1);
    gmVariable args[] = {gmVariable(machine.AllocStringObject("fixture.wav")), gmVariable(60),
                         gmVariable(0), gmVariable(0), gmVariable(0.8f)};
    gmVariable result = call(shell, "playSound", args, 5);
    if (result.m_type != GM_INT || result.m_value.m_int == 0) return 1;
    gmVariable id = result;
    if (!near(mix(), 0.4f) || !near(getFloat(call(behavior, "getVoiceVolume", &id, 1)), 0.8f)) return 1;
    gmVariable audioVolume;
    if (failed(callFunction(machine, machine.AllocFunctionObject(gm_audioGetVoiceVolume),
                            gmVariable(GM_NULL, 0), &id, 1, &audioVolume)) ||
        !near(getFloat(audioVolume), 0.4f)) return 1;
    global = gmVariable(0.25f);
    call(shell, "setGlobalVolume", &global, 1);
    if (!near(mix(), 0.4f)) return 1;
    updateEntityVoices(&machine, behavior);
    if (!near(mix(), 0.2f)) return 1;
    gmVariable voiceArgs[] = {id, gmVariable(0.4f)};
    call(behavior, "setVoiceVolume", voiceArgs, 2);
    if (!near(mix(), 0.1f)) return 1;
    call(shell, "disownVoice", &id, 1);
    global = gmVariable(1.0f);
    call(behavior, "setGlobalVolume", &global, 1);
    updateEntityVoices(&machine, behavior);
    if (!near(mix(), 0.1f) || !near(getFloat(call(shell, "getVoiceVolume", &id, 1)), 0)) return 1;
    g_audio.stop(id.m_value.m_int);
    args[4] = gmVariable(0.6f);
    result = call(behavior, "playSound", args, 5);
    if (result.m_type != GM_INT || result.m_value.m_int == 0) return 1;
    id = result;
    global = gmVariable(0.0f);
    call(shell, "setGlobalVolume", &global, 1);
    updateEntityVoices(&machine, behavior);
    voiceArgs[0] = id;
    voiceArgs[1] = gmVariable(0.3f);
    call(shell, "setVoiceVolume", voiceArgs, 2);
    if (!near(getFloat(call(shell, "getVoiceVolume", &id, 1)), 0.6f)) return 1;
    g_audio.stop(id.m_value.m_int);
    updateEntityVoices(&machine, behavior);
    if (!near(getFloat(call(shell, "getVoiceVolume", &id, 1)), 0)) return 1;
    auto* processShell = machine.AllocTableObject();
    auto* process = machine.AllocTableObject();
    processShell->Set(&machine, "__behavior", gmVariable(process));
    process->Set(&machine, "Process", gmVariable(processShell));
    machine.GetGlobals()->Set(&machine, "processFixture", gmVariable(process));
    installProcessMethods(machine, gmVariable(processShell));
    installProcessMethods(machine, gmVariable(process));
    args[4] = gmVariable(0.8f);
    result = call(process, "playSound", args, 5);
    if (result.m_type != GM_INT || result.m_value.m_int == 0) return 1;
    global = gmVariable(0.5f);
    call(processShell, "setGlobalVolume", &global, 1);
    updateEntityVoices(&machine, process);
    if (!near(mix(), 0.4f)) return 1;
    g_audio.stop(result.m_value.m_int);
    mix();

    channel = call(behavior, "getMixerParams", &channelID, 1);
    auto* playbackChannel = (gmTableObject*)GM_MOBJECT(&machine, channel.m_value.m_ref);
    const char* playbackSetters[] = {"setMinVol", "setMaxVol", "setMinPan", "setMaxPan", "setGateSteps"};
    const float playbackValues[] = {1, 1, 0.5f, 0.5f, 0.024f};
    for (int i = 0; i < 5; ++i) {
        gmVariable value(playbackValues[i]);
        call(playbackChannel, playbackSetters[i], &value, 1);
    }
    global = gmVariable(0.5f);
    call(behavior, "setGlobalVolume", &global, 1);
    gmVariable limit(0.75f);
    call(shell, "setLimitVolPerc", &limit, 1);
    gmVariable mixerPlay[] = {channelID, gmVariable(machine.AllocStringObject("fixture.wav")), gmVariable(96),
                              gmVariable(0), gmVariable(0.8f), gmVariable(0.5f)};
    result = call(behavior, "playSoundWithMixer", mixerPlay, 6);
    if (result.m_type != GM_INT || !result.m_value.m_int) return 1;
    id = result;
    g_audio.mix(pcm, 1);
    if (!near(pcm[0], 0.0375f) || !near(pcm[1], 0.075f) ||
        !near(getFloat(call(shell, "getVoiceVolume", &id, 1)), 0.15f)) return 1;
    float gateOutput[96];
    g_audio.mix(gateOutput, 48);
    if (!near(gateOutput[92], 0.0375f) || !near(gateOutput[94], 0)) return 1;
    mixerPlay[5] = gmVariable(0.0f);
    result = call(behavior, "playSoundWithMixer", mixerPlay, 6);
    if (result.m_type != GM_INT || result.m_value.m_int != 0) return 1;
    bindMethod(&machine, behavior, "getAudibilityPerc", fixtureAudibility);
    result = call(behavior, "playSoundWithMixer", mixerPlay, 5);
    id = result;
    g_audio.mix(pcm, 1);
    if (result.m_type != GM_INT || !result.m_value.m_int || !near(pcm[1], 0.0375f)) return 1;
    global = gmVariable(1.0f);
    call(behavior, "setGlobalVolume", &global, 1);
    updateEntityVoices(&machine, behavior);
    g_audio.mix(pcm, 1);
    if (!near(pcm[1], 0.075f)) return 1;
    g_audio.stop(id.m_value.m_int);
    mix();
    global = gmVariable(0.5f);
    call(behavior, "setGlobalVolume", &global, 1);
    mixerPlay[5] = gmVariable(1.0f);
    mixerPlay[3] = gmVariable(1);
    result = call(behavior, "playSoundWithMixer", mixerPlay, 6);
    id = result;
    if (result.m_type != GM_INT || !result.m_value.m_int || !near(mix(), 0)) return 1;
    gmVariable unmute[] = {id, gmVariable(0.4f)};
    call(shell, "setVoiceVolume", unmute, 2);
    if (!near(mix(), 0.1f)) return 1;
    g_audio.stop(id.m_value.m_int);
    mix();

    instrument->Set(&machine, "dir", gmVariable(machine.AllocStringObject("notes")));
    g_samples["notes/C4V2.wav"] = std::make_shared<const Sample>(sample);
    gmVariable instrumentPlay[] = {channelID, gmVariable(instrument), gmVariable(48), gmVariable(2),
                                   gmVariable(0), gmVariable(0.8f), gmVariable(0.5f)};
    result = call(behavior, "playInstrumentWithMixer", instrumentPlay, 7);
    id = result;
    g_audio.mix(pcm, 1);
    if (result.m_type != GM_INT || !result.m_value.m_int ||
        !near(pcm[0], 0.0375f) || !near(pcm[1], 0.075f)) return 1;
    g_audio.stop(id.m_value.m_int);
    mix();
    auto* mixer = machine.AllocTableObject();
    machine.GetGlobals()->Set(&machine, "mixerFixture", gmVariable(mixer));
    bindMixerChannel(&machine, mixer);
    const char* setters[] = {"setMinVol", "setMaxVol", "setMinPan", "setMaxPan", "setGateSteps", "setGateStepsRand"};
    const char* getters[] = {"getMinVol", "getMaxVol", "getMinPan", "getMaxPan", "getGateSteps", "getGateStepsRand"};
    const float values[] = {-0.3f, 1.4f, -0.5f, 0.7f, 4.0f, 1.5f};
    for (int i = 0; i < 6; ++i) {
        gmVariable value(values[i]);
        call(mixer, setters[i], &value, 1);
    }
    for (int i = 0; i < 6; ++i)
        if (!near(getFloat(call(mixer, getters[i], nullptr, 0)), values[i])) return 1;
    return 0;
}
