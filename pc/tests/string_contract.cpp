#define main soundshapes_host_entry
#include "../src/gm_run.cpp"
#undef main

bool idleSaveCompletionContract() {
    const bool memorySaves = g_memorySaves;
    const int previousResult = g_saveResult;
    g_memorySaves = true;
    gmMachine machine;
    machine.RegisterLibraryFunction("SAVEDATA_doRequest", gm_doRequest);
    machine.RegisterLibraryFunction("SAVEDATA_isRequestDone", gm_requestDone);
    machine.RegisterLibraryFunction("SAVEDATA_processRequest", gm_processSaveRequest);
    machine.RegisterLibraryFunction("saveTableToJsonSaveRequest", gm_queueJsonSave, "GameMonkeyScript");
    machine.ExecuteString(R"GM(
        global SAVE_ERRORS={};
        SAVE_ERRORS[4]=function() { return true; };
    )GM");
    installSaveResultHandlers(machine);
    const int errors = machine.ExecuteString(R"GM(
        global saveCompletionOK=1;
        global saveBusy=false;
        global saveCallbacks={};
        global completeSave=function() {
            global saveBusy;
            global saveCallbacks;
            local result=SAVEDATA_processRequest(true);
            if (!SAVE_ERRORS[result]()) {
                saveCallbacks[tableCount(saveCallbacks)]=!result;
                saveBusy=false;
            }
        };
        for (i=0;i<2;i+=1) {
            saveBusy=true;
            if (!SAVEDATA_doRequest() || !SAVEDATA_isRequestDone()) { saveCompletionOK=-1; }
            completeSave();
            if (saveBusy || saveCallbacks[i]!=0) { saveCompletionOK=-2; }
        }
        GameMonkeyScript.saveTableToJsonSaveRequest("idle-save-contract.json",{value=7});
        saveBusy=true;
        SAVEDATA_doRequest();
        completeSave();
        if (saveBusy || saveCallbacks[2]!=1 || !SAVE_ERRORS[4]()) { saveCompletionOK=-3; }
    )GM");
    const bool ok = errors == 0 &&
        fieldFloat(machine.GetGlobals(), &machine, "saveCompletionOK", 0) == 1 &&
        g_savedFiles["idle-save-contract.json"] == "{\"value\":7}" &&
        g_saveRequests.empty() && g_saveServiceFlags == 0;
    if (!ok) dumpLog(machine);
    g_savedFiles.erase("idle-save-contract.json");
    g_memorySaves = memorySaves;
    g_saveResult = previousResult;
    return ok;
}

bool jefRecordingContract() {
    JefRecording recording;
    recording.start(1000);
    recording.play(1250, 17, "tone.wav", 48, 125, -0.5, 0.75);
    recording.voice(1300, 3, 17, {0.5});
    recording.voice(1350, 33, 17, {250.75});
    recording.stop(1500);
    recording.play(1600, 18, "ignored.wav", 48, 0, 0, 1);
    const std::string text = recording.serialize();
    std::istringstream input(text);
    std::string line;
    std::getline(input, line);
    if (line != "FunctionObjectRecorderV4") return false;
    std::getline(input, line);
    const int functions = std::stoi(line);
    for (int i = 0; i < functions; ++i) std::getline(input, line);
    std::getline(input, line);
    if (line != "1") return false;
    std::getline(input, line);
    if (line != "tone.wav") return false;
    std::getline(input, line);
    if (line != "0.5") return false;
    const std::string body((std::istreambuf_iterator<char>(input)), std::istreambuf_iterator<char>());
    if (body != "1\n$0\n48\n0.25\n#32\n$0\n48\n125\n-0.5\n0.75\n128\n0\n0\n"
                "0.3\n#3\n2000000001\n0.5\n0.35\n#33\n2000000001\n250\n") {
        std::fprintf(stderr, "JEF body mismatch:\n%s", body.c_str());
        return false;
    }
    const bool memorySaves = g_memorySaves;
    auto savedFiles = g_savedFiles;
    auto previous = std::move(g_jefRecording);
    g_jefRecording = std::move(recording);
    g_memorySaves = true;
    gmMachine machine;
    machine.RegisterLibraryFunction("saveScriptToFile", gm_saveAudioScript, "Audio");
    machine.RegisterLibraryFunction("doRequest", gm_doRequest);
    machine.RegisterLibraryFunction("processRequest", gm_processSaveRequest);
    bool ok = machine.ExecuteString(R"GM(
        global audioTicket=Audio.saveScriptToFile("recording-contract.jef",0);
        global ticketSize=audioTicket.getSize();
        doRequest();
        processRequest(true);
    )GM") == 0;
    machine.CollectGarbage(true);
    ok = ok && fieldFloat(machine.GetGlobals(), &machine, "ticketSize", 0) == text.size() &&
        readSave("recording-contract.jef") == text && g_saveRequests.empty();
    if (!ok) {
        std::fprintf(stderr, "JEF ticket size=%g bytes=%zu stored=%d pending=%zu\n",
                     fieldFloat(machine.GetGlobals(), &machine, "ticketSize", 0), text.size(),
                     readSave("recording-contract.jef") == text, g_saveRequests.size());
        dumpLog(machine);
    }
    g_memorySaves = memorySaves;
    g_savedFiles = std::move(savedFiles);
    g_jefRecording = std::move(previous);
    return ok;
}

bool directProfileContract() {
    const bool memorySaves = g_memorySaves;
    auto savedFiles = g_savedFiles;
    g_memorySaves = true;
    g_savedFiles.erase("save.json");
    gmMachine machine;
    machine.RegisterLibraryFunction("collectProfile", [](gmThread* thread) -> int {
        thread->GetMachine()->CollectGarbage(true);
        return GM_OK;
    });
    const int errors = machine.ExecuteString(R"GM(
        global SAVE_DATA;
        global profileCalls=0;
        global SAVEDATAHELPER_GetSaveData=function(data) {
            collectProfile();
            global profileCalls;
            global SAVE_DATA;
            profileCalls+=1;
            if (!?data) { data={newProfile=true}; }
            SAVE_DATA=data;
        };
    )GM");
    bool ok = errors == 0 && initializeDirectProfile(machine) &&
        initializeDirectProfile(machine) &&
        fieldFloat(machine.GetGlobals(), &machine, "profileCalls", 0) == 1;
    g_savedFiles["save.json"] =
        "{\"tutorialCompleted\":false,\"campaign\":{\"asides\":{\"test\":{\"notes\":7}}}}";
    machine.GetGlobals()->Set(&machine, "SAVE_DATA", gmVariable(GM_NULL, 0));
    ok = ok && initializeDirectProfile(machine);
    machine.CollectGarbage(true);
    ok = ok && machine.ExecuteString(R"GM(
        global profileOK=profileCalls==2 && SAVE_DATA.tutorialCompleted==false &&
            SAVE_DATA.campaign.asides.test.notes==7;
    )GM") == 0 && fieldFloat(machine.GetGlobals(), &machine, "profileOK", 0) == 1;
    if (!ok) dumpLog(machine);
    g_savedFiles = std::move(savedFiles);
    g_memorySaves = memorySaves;
    return ok;
}

bool nullEqualityContract() {
    gmMachine machine;
    machine.GetGlobals()->Set(&machine, "poisonedNull",
        gmVariable(GM_NULL, std::numeric_limits<gmptr>::max()));
    if (machine.ExecuteString(R"GM(
        global nullOK=(poisonedNull==null) && (null==poisonedNull) &&
            !(poisonedNull!=null) && !(null!=poisonedNull) &&
            (poisonedNull!="value") && !(poisonedNull=="value");
    )GM") != 0) return false;
    const gmVariable result = machine.GetGlobals()->Get(&machine, "nullOK");
    return result.m_type == GM_INT && result.m_value.m_int == 1;
}

bool loggerContract() {
    gmMachine machine;
    gmBindStringLib(&machine);
    bindLogger(&machine);
    machine.RegisterLibraryFunction("trace", gm_trace, "GameSystem");
    if (machine.ExecuteString(R"GM(
        global loggerOK=1;
        global initial=Logger.getOutput();
        if (initial.size!=512 || initial[0]!="" || initial[511]!="" ||
            Logger.getChangeID()!=1) { loggerOK=-1; }
        GameSystem.trace("a", "b");
        global saved=Logger.getOutput();
        if (saved[510]!="" || saved[511]!="ab" || Logger.getChangeID()!=2) { loggerOK=-2; }
        Logger.logText("left\nright\n");
        global current=Logger.getOutput();
        if (current[509]!="ab" || current[510]!="left" || current[511]!="right" ||
            saved[511]!="ab" || initial[511]!="" || Logger.getChangeID()!=3) { loggerOK=-3; }
        current[511]="changed snapshot";
        local unchanged=Logger.getOutput();
        if (unchanged[511]!="right") { loggerOK=-4; }
        Logger.reset();
        if (Logger.getOutput()[511]!="" || Logger.getChangeID()!=4) { loggerOK=-5; }
        Logger.logText("");
        if (Logger.getOutput()[511]!="\n" || Logger.getChangeID()!=5) { loggerOK=-6; }
    )GM") != 0) {
        dumpLog(machine);
        return false;
    }
    const std::string longLine = std::string(63, 'x') + "tail\n\nlast";
    appendLoggerText(&machine, longLine.c_str());
    if (machine.ExecuteString(R"GM(
        local output=Logger.getOutput();
        if (output[507]!="\n" || output[508].Length()!=63 ||
            output[509]!="tail" || output[510]!="" || output[511]!="last" ||
            Logger.getChangeID()!=6) { loggerOK=-7; }
    )GM") != 0) {
        dumpLog(machine);
        return false;
    }
    for (int i = 0; i < 513; ++i) appendLoggerText(&machine, std::to_string(i).c_str());
    machine.CollectGarbage(true);
    if (machine.ExecuteString(R"GM(
        local output=Logger.getOutput();
        if (output[0]!="1" || output[511]!="512" || Logger.getChangeID()!=519 ||
            saved[511]!="ab") { loggerOK=-8; }
    )GM") != 0) {
        dumpLog(machine);
        return false;
    }
    auto* state = loggerState(&machine);
    state->Set(&machine, "changeID", gmVariable(INT32_MAX));
    appendLoggerText(&machine, "wrap");
    if (state->Get(&machine, "changeID").m_value.m_int != INT32_MIN) return false;
    const gmVariable result = machine.GetGlobals()->Get(&machine, "loggerOK");
    if (result.m_type != GM_INT || result.m_value.m_int != 1) {
        std::fprintf(stderr, "logger contract failed: %d\n",
            result.m_type == GM_INT ? result.m_value.m_int : -99);
        return false;
    }
    return true;
}

int main() {
    if (!idleSaveCompletionContract() || !directProfileContract() || !jefRecordingContract()) return 1;
    if (!nullEqualityContract() || !loggerContract()) return 1;
    gmMachine machine;
    auto invoke = [&](gmCFunction fn, const gmVariable* args, int count, gmVariable* out) {
        return !failed(callFunction(machine, machine.AllocFunctionObject(fn),
                                    gmVariable(GM_NULL, 0), args, count, out));
    };
    auto equals = [&](const gmVariable& value, const char* text) {
        return value.m_type == GM_STRING &&
            std::strcmp(((gmStringObject*)GM_MOBJECT(&machine, value.m_value.m_ref))->GetString(), text) == 0;
    };
    gmVariable region;
    if (!invoke(gm_isScee, nullptr, 0, &region) ||
        region.m_type != GM_INT || region.m_value.m_int != 0) return 1;
    for (const auto& test : {std::pair{"  -42suffix", -42}, {"0", 0},
                             {"+2147483647", INT32_MAX}, {"-2147483648", INT32_MIN}}) {
        const gmVariable text(machine.AllocStringObject(test.first));
        gmVariable result;
        if (!invoke(gm_stringToInt, &text, 1, &result) ||
            result.m_type != GM_INT || result.m_value.m_int != test.second) return 1;
    }
    for (gmCFunction fn : {gm_stringToInt, gm_stringToReal, gm_stringMillisecondsToSeconds}) {
        for (const char* invalid : {"", "  ", "not numeric", "+"}) {
            const gmVariable text(machine.AllocStringObject(invalid));
            gmVariable result;
            if (!invoke(fn, &text, 1, &result) || result.m_type != GM_NULL) return 1;
        }
    }
    for (const auto& test : {std::pair{" -1.25suffix", -1.25f}, {"0", 0.0f}, {"2.5e2", 250.0f}}) {
        const gmVariable text(machine.AllocStringObject(test.first));
        gmVariable result;
        if (!invoke(gm_stringToReal, &text, 1, &result) ||
            result.m_type != GM_FLOAT || result.m_value.m_float != test.second) return 1;
    }
    for (const auto& test : {std::pair{"999", 0}, {"-1999suffix", -1},
                             {"1234567890123", 1234567890}, {"2147483648000", INT32_MIN}}) {
        const gmVariable text(machine.AllocStringObject(test.first));
        gmVariable result;
        if (!invoke(gm_stringMillisecondsToSeconds, &text, 1, &result) ||
            result.m_type != GM_INT || result.m_value.m_int != test.second) return 1;
    }
    for (const auto& test : {std::pair{0, "00:00.00"}, {999, "00:00.99"},
                             {-123456, "02:03.45"}, {60000, "01:00.00"},
                             {6000000, "99:00.00"}}) {
        const gmVariable milliseconds(test.first);
        gmVariable result;
        if (!invoke(gm_timeString, &milliseconds, 1, &result) || !equals(result, test.second)) return 1;
    }
    for (const auto& test : {std::pair{0, "00:00.00"}, {-123456, "02:03.45"},
                             {6000000, "99:59.99"}, {INT32_MIN, "99:59.99"}}) {
        const gmVariable milliseconds(test.first);
        gmVariable result;
        if (!invoke(gm_timeTable, &milliseconds, 1, &result) || result.m_type != GM_TABLE) return 1;
        machine.GetGlobals()->Set(&machine, "timeTableContract", result);
        machine.CollectGarbage(true);
        auto* table = (gmTableObject*)GM_MOBJECT(&machine, result.m_value.m_ref);
        if (table->Count() != 4 || !equals(table->Get(0), "%1:%2.%3")) return 1;
        std::unordered_set<gmTableObject*> visiting;
        std::string text;
        if (!localizedTableText(&machine, result, text, visiting) || text != test.second) return 1;
    }
    {
        const gmVariable milliseconds(123456.75f);
        gmVariable result;
        if (!invoke(gm_timeString, &milliseconds, 1, &result) || !equals(result, "02:03.45")) return 1;
    }
    if (machine.ExecuteString(R"GM(
        global formattedText={"%%:%2:%1:%0", {untranslated="%2"}, "B"};
        global indexedText={"%10", "1","2","3","4","5","6","7","8","9","10"};
        global emptyText={};
        global cyclicText={"%1"};
        cyclicText[1]=cyclicText;
    )GM") != 0) return 1;
    for (const auto& test : {std::pair{"formattedText", "%:B:%2:%2"},
                             {"indexedText", "10"}, {"emptyText", ""}}) {
        std::unordered_set<gmTableObject*> visiting;
        std::string text;
        if (!localizedTableText(&machine, machine.GetGlobals()->Get(&machine, test.first), text, visiting) ||
            text != test.second) return 1;
    }
    {
        std::unordered_set<gmTableObject*> visiting;
        std::string text;
        if (localizedTableText(&machine, machine.GetGlobals()->Get(&machine, "cyclicText"), text, visiting)) return 1;
    }
    for (const auto& test : {std::pair{"Platformer_EntityPacks_CraigCat", "Platformer/EntityPacks/CraigCat.gm"},
                             {"A__B_", "A//B/.gm"}, {"", ".gm"}, {"a/b.gm", "a/b.gm.gm"}}) {
        const gmVariable value(machine.AllocStringObject(test.first));
        gmVariable result;
        if (!invoke(gm_makeGMScriptFilename, &value, 1, &result) || !equals(result, test.second)) return 1;
    }
    auto* score = machine.AllocTableObject();
    score->Set(&machine, "keep", gmVariable(17));
    machine.GetGlobals()->Set(&machine, "testScore", gmVariable(score));
    for (const auto& test : {std::tuple{"140724603498441", 2, 45001},
                             {"0", 32767, 0}, {"-1 trailing", 0, -1},
                             {"140737488355328", 32767, 0}}) {
        const gmVariable args[] = {gmVariable(machine.AllocStringObject(std::get<0>(test))), gmVariable(score)};
        gmVariable result;
        if (!invoke(gm_unpackScore, args, 2, &result) || result.m_type != GM_TABLE ||
            GM_MOBJECT(&machine, result.m_value.m_ref) != score ||
            fieldFloat(score, &machine, "tokens", -1) != std::get<1>(test) ||
            score->Get(&machine, "time").m_type != GM_INT ||
            score->Get(&machine, "time").m_value.m_int != std::get<2>(test) ||
            fieldFloat(score, &machine, "keep", 0) != 17) return 1;
    }
    for (const auto& test : {std::tuple{"a/b:42", "a", "b", "42"},
                             {"simple", "", "simple", ""},
                             {"a:b/c", "a:b", "c", ""},
                             {"/:x", "", "", "x"},
                             {"a/b:c:d", "a", "b:c", "d"}}) {
        const gmVariable args[] = {gmVariable(machine.AllocStringObject(std::get<0>(test))), gmVariable(score)};
        gmVariable result;
        if (!invoke(gm_baseKeyValue, args, 2, &result) || result.m_type != GM_TABLE ||
            GM_MOBJECT(&machine, result.m_value.m_ref) != score ||
            !equals(score->Get(&machine, "base"), std::get<1>(test)) ||
            !equals(score->Get(&machine, "key"), std::get<2>(test)) ||
            !equals(score->Get(&machine, "value"), std::get<3>(test))) return 1;
    }
    const std::string longKey = std::string(198, 'a') + "\xc3\xa9";
    const gmVariable longArgs[] = {gmVariable(machine.AllocStringObject(longKey.c_str())), gmVariable(score)};
    if (!invoke(gm_baseKeyValue, longArgs, 2, nullptr) ||
        !equals(score->Get(&machine, "key"), std::string(198, 'a').c_str())) return 1;
    for (const auto& test : {std::tuple{"root:level/version:upload", "level", "upload"},
                             {"root:level:upload", "level:upload", "upload"},
                             {"abc:42", "bc:42", "42"},
                             {"no-colon", "", ""},
                             {"", "", ""}}) {
        const gmVariable args[] = {gmVariable(machine.AllocStringObject(std::get<0>(test))), gmVariable(score)};
        gmVariable result;
        if (!invoke(gm_parseLevelObjectString, args, 2, &result) || result.m_type != GM_TABLE ||
            GM_MOBJECT(&machine, result.m_value.m_ref) != score ||
            !equals(score->Get(&machine, "levelId"), std::get<1>(test)) ||
            !equals(score->Get(&machine, "uploadId"), std::get<2>(test))) return 1;
    }
    const std::string longLevel = "x:" + std::string(120, 'a') + "/v:" + std::string(120, 'b');
    const gmVariable levelArgs[] = {gmVariable(machine.AllocStringObject(longLevel.c_str())), gmVariable(score)};
    if (!invoke(gm_parseLevelObjectString, levelArgs, 2, nullptr) ||
        !equals(score->Get(&machine, "levelId"), std::string(99, 'a').c_str()) ||
        !equals(score->Get(&machine, "uploadId"), std::string(99, 'b').c_str())) return 1;
    const gmVariable text(machine.AllocStringObject("abc"));
    machine.GetGlobals()->Set(&machine, "testText", text);
    gmVariable out;
    if (!invoke(gm_stringLength, &text, 1, &out) || out.m_type != GM_INT || out.m_value.m_int != 3 ||
        !invoke(gm_stringBackspace, &text, 1, &out) || !equals(out, "ab")) return 1;
    for (const auto& test : {std::pair{-1, ""}, {0, "a"}, {2, "c"}, {3, ""}}) {
        const gmVariable args[] = {gmVariable(test.first), text};
        if (!invoke(gm_stringChar, args, 2, &out) || !equals(out, test.second)) return 1;
    }
    const gmVariable empty(machine.AllocStringObject(""));
    if (!invoke(gm_stringBackspace, &empty, 1, &out) || !equals(out, "")) return 1;
    for (const auto& test : {std::tuple{0, 1, "ab"}, {1, 2, "bc"}, {-1, 1, ""},
                             {2, 1, ""}, {0, 3, ""}}) {
        const gmVariable args[] = {gmVariable(std::get<0>(test)), gmVariable(std::get<1>(test)), text};
        if (!invoke(gm_stringSubstring, args, 3, &out) || !equals(out, std::get<2>(test))) return 1;
    }
    const gmVariable code(65);
    if (!invoke(gm_stringFromChar, &code, 1, &out) || !equals(out, "A")) return 1;
    registerInputKeys(machine);
    for (const auto& test : {std::pair{"KEYBOARD_A", 0}, {"KEYBOARD_Z", 25},
                             {"KEYBOARD_1", 26}, {"KEYBOARD_0", 35},
                             {"KEYBOARD_ESCAPE", 48}, {"KEYBOARD_SPACE", 64},
                             {"KEYBOARD_LEFT", 80}, {"KEYBOARD_UP", 82},
                             {"KEYBOARD_KEYPAD_9", 100}}) {
        const gmVariable value = machine.GetGlobals()->Get(&machine, test.first);
        if (value.m_type != GM_INT || value.m_value.m_int != test.second ||
            keyOf(&machine, test.first) != test.second) {
            std::fprintf(stderr, "native keyboard code mismatch: %s\n", test.first);
            return 1;
        }
    }
    for (const auto& test : {std::tuple{"KEYBOARD_A", "a", "A"}, {"KEYBOARD_Z", "z", "Z"},
                             {"KEYBOARD_0", "0", ")"}, {"KEYBOARD_8", "8", "*"},
                             {"KEYBOARD_SPACE", " ", " "}, {"KEYBOARD_MINUS", "-", "_"},
                             {"KEYBOARD_PLUS", "=", "+"}, {"KEYBOARD_LEFTSQUAREBRACKET", "[", "{"},
                             {"KEYBOARD_RIGHTSQUAREBRACKET", "]", "}"}, {"KEYBOARD_BACKSLASH", "\\", "|"},
                             {"KEYBOARD_COLON", ";", ":"}, {"KEYBOARD_DOUBLEQUOTE", "'", "\""},
                             {"KEYBOARD_COMMA", ",", "<"}, {"KEYBOARD_PERIOD", ".", ">"},
                             {"KEYBOARD_TILDE", "`", "~"}, {"KEYBOARD_SLASH", "/", "|"},
                             {"KEYBOARD_KEYPAD_9", "9", "9"}, {"KEYBOARD_KEYPAD_PLUS", "+", "+"},
                             {"KEYBOARD_ENTER", "", ""}, {"JOYSTICK0_CROSS", "", ""}}) {
        const gmVariable args[] = {gmVariable(keyOf(&machine, std::get<0>(test))), gmVariable(1)};
        if (!invoke(gm_keyCodeGetAscii, args, 1, &out) || !equals(out, std::get<1>(test)) ||
            !invoke(gm_keyCodeGetAscii, args, 2, &out) || !equals(out, std::get<2>(test))) return 1;
    }
    const gmVariable unknownKey(-123);
    const gmVariable zeroShift[] = {gmVariable(keyOf(&machine, "KEYBOARD_B")), gmVariable(0)};
    const gmVariable excessArgs[] = {zeroShift[0], zeroShift[1], gmVariable(1)};
    if (!invoke(gm_keyCodeGetAscii, &unknownKey, 1, &out) || !equals(out, "") ||
        !invoke(gm_keyCodeGetAscii, zeroShift, 2, &out) || !equals(out, "b") ||
        invoke(gm_keyCodeGetAscii, excessArgs, 3, &out) ||
        invoke(gm_keyCodeGetAscii, nullptr, 0, &out)) return 1;
    for (const auto& test : {std::tuple{SDL_SCANCODE_LCTRL, SDL_SCANCODE_RCTRL, gm_controlPressed},
                             {SDL_SCANCODE_LALT, SDL_SCANCODE_RALT, gm_altPressed},
                             {SDL_SCANCODE_LSHIFT, SDL_SCANCODE_RSHIFT, gm_shiftPressed}}) {
        hostKey(std::get<0>(test), true);
        hostKey(std::get<1>(test), true);
        hostKey(std::get<0>(test), false);
        if (!invoke(std::get<2>(test), nullptr, 0, &out) ||
            out.m_type != GM_INT || out.m_value.m_int != 1) return 1;
        hostKey(std::get<1>(test), false);
        if (!invoke(std::get<2>(test), nullptr, 0, &out) ||
            out.m_type != GM_INT || out.m_value.m_int != 0) return 1;
    }
    g_machine = &machine;
    if (machine.ExecuteString(R"GM(
        global keyLower = { presses = 0, onKeyPress = function(k) { this.presses += 1; } };
        global keyUpper = {
            _hostStealsInputFocus = 1, presses = 0, types = 0, releases = 0,
            onKeyPress = function(k) { this.presses += 1; this.pressed = k; },
            onKeyType = function(k) { this.types += 1; this.typed = k; },
            onKeyRelease = function(k) { this.releases += 1; this.released = k; }
        };
    )GM") != 0) return 1;
    const gmVariable lower = machine.GetGlobals()->Get(&machine, "keyLower");
    const gmVariable upper = machine.GetGlobals()->Get(&machine, "keyUpper");
    auto* upperTable = (gmTableObject*)GM_MOBJECT(&machine, upper.m_value.m_ref);
    auto* lowerTable = (gmTableObject*)GM_MOBJECT(&machine, lower.m_value.m_ref);
    g_processStack = {lower, upper};
    rootProcessStack(machine);
    int calls = 0;
    for (const auto& test : {std::pair{SDL_SCANCODE_B, "KEYBOARD_B"},
                             {SDL_SCANCODE_BACKSPACE, "KEYBOARD_BACKSPACE"},
                             {SDL_SCANCODE_INSERT, "KEYBOARD_INSERT"},
                             {SDL_SCANCODE_PAGEUP, "KEYBOARD_PAGEUP"},
                             {SDL_SCANCODE_KP_PLUS, "KEYBOARD_KEYPAD_PLUS"},
                             {SDL_SCANCODE_F7, "KEYBOARD_F7"},
                             {SDL_SCANCODE_RALT, "KEYBOARD_RIGHTALT"},
                             {SDL_SCANCODE_KP_ENTER, "KEYBOARD_KEYPAD_ENTER"},
                             {SDL_SCANCODE_W, "JOYSTICK0_UP"}}) {
        const int expected = keyOf(&machine, test.second);
        hostKey(test.first, true);
        hostKey(test.first, true);
        ++calls;
        if (fieldFloat(upperTable, &machine, "pressed", -1) != expected ||
            fieldFloat(upperTable, &machine, "typed", -1) != expected ||
            fieldFloat(upperTable, &machine, "presses", -1) != calls ||
            fieldFloat(upperTable, &machine, "types", -1) != calls ||
            !keyDown(expected)) return 1;
        if (test.first == SDL_SCANCODE_W && !keyDown(keyOf(&machine, "KEYBOARD_W"))) return 1;
        hostKey(test.first, false);
        if (fieldFloat(upperTable, &machine, "released", -1) != expected ||
            fieldFloat(upperTable, &machine, "releases", -1) != calls ||
            keyDown(expected) || fieldFloat(lowerTable, &machine, "presses", -1) != 0) return 1;
    }
    for (const auto& test : {
             std::tuple{SDL_GAMEPAD_BUTTON_SOUTH, 113, "JOYSTICK0_BUTTON0", 125},
             {SDL_GAMEPAD_BUTTON_EAST, 114, "JOYSTICK0_BUTTON1", 126},
             {SDL_GAMEPAD_BUTTON_WEST, 115, "JOYSTICK0_BUTTON2", 115},
             {SDL_GAMEPAD_BUTTON_NORTH, 116, "JOYSTICK0_BUTTON3", 116},
             {SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, 117, "JOYSTICK0_BUTTON4", 117},
             {SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, 118, "JOYSTICK0_BUTTON5", 118},
             {SDL_GAMEPAD_BUTTON_BACK, 119, "JOYSTICK0_BUTTON6", 119},
             {SDL_GAMEPAD_BUTTON_START, 120, "JOYSTICK0_BUTTON7", 120},
             {SDL_GAMEPAD_BUTTON_LEFT_STICK, 121, "JOYSTICK0_BUTTON8", 121},
             {SDL_GAMEPAD_BUTTON_RIGHT_STICK, 122, "JOYSTICK0_BUTTON9", 122}}) {
        hostPadButton(std::get<0>(test), true);
        hostPadButton(std::get<0>(test), true);
        ++calls;
        if (keyOf(&machine, std::get<2>(test)) != std::get<1>(test) ||
            !keyDown(std::get<1>(test)) || !keyDown(std::get<3>(test)) ||
            fieldFloat(upperTable, &machine, "pressed", -1) != std::get<3>(test) ||
            fieldFloat(upperTable, &machine, "presses", -1) != calls ||
            fieldFloat(lowerTable, &machine, "presses", -1) != 0) return 1;
        if (std::get<0>(test) == SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER &&
            (keyDown(115) || !keyDown(keyOf(&machine, "KEYBOARD_Z")))) return 1;
        if (std::get<0>(test) == SDL_GAMEPAD_BUTTON_LEFT_SHOULDER && keyDown(122)) return 1;
        hostPadButton(std::get<0>(test), false);
        if (keyDown(std::get<1>(test)) || keyDown(std::get<3>(test)) ||
            fieldFloat(upperTable, &machine, "released", -1) != std::get<3>(test) ||
            fieldFloat(upperTable, &machine, "releases", -1) != calls) return 1;
    }
    hostKey(SDL_SCANCODE_SPACE, true);
    ++calls;
    if (!keyDown(125) || keyDown(113) ||
        !keyDown(keyOf(&machine, "KEYBOARD_X")) ||
        fieldFloat(upperTable, &machine, "pressed", -1) != 125) return 1;
    hostPadButton(SDL_GAMEPAD_BUTTON_SOUTH, true);
    ++calls;
    hostPadButton(SDL_GAMEPAD_BUTTON_SOUTH, false);
    if (!keyDown(125) || keyDown(113) || !keyDown(keyOf(&machine, "KEYBOARD_X"))) return 1;
    hostKey(SDL_SCANCODE_SPACE, false);
    if (keyDown(125) || keyDown(keyOf(&machine, "KEYBOARD_X")) ||
        fieldFloat(upperTable, &machine, "presses", -1) != calls ||
        fieldFloat(upperTable, &machine, "releases", -1) != calls) return 1;
    SDL_Event mouseEvent{};
    mouseEvent.type = SDL_EVENT_MOUSE_MOTION;
    mouseEvent.motion.x = 640;
    mouseEvent.motion.y = 180;
    hostMouseEvent(mouseEvent, 1280, 720);
    float mouseX, mouseY;
    if (!invoke(gm_mousePos, nullptr, 0, &out) || !vecXY(&machine, out, mouseX, mouseY) ||
        mouseX != 0.5f || mouseY != 0.25f) return 1;
    hostMousePosition(10, 10, 0, 720);
    if (!invoke(gm_mousePos, nullptr, 0, &out) || !vecXY(&machine, out, mouseX, mouseY) ||
        mouseX != 0.5f || mouseY != 0.25f) return 1;
    for (const auto& test : {std::tuple{SDL_BUTTON_LEFT, "MOUSE_LEFTBUTTON", 138},
                             {SDL_BUTTON_RIGHT, "MOUSE_RIGHTBUTTON", 139},
                             {SDL_BUTTON_MIDDLE, "MOUSE_MIDDLEBUTTON", 140}}) {
        const gmVariable mouseCode = machine.GetGlobals()->Get(&machine, std::get<1>(test));
        if (mouseCode.m_type != GM_INT || mouseCode.m_value.m_int != std::get<2>(test)) return 1;
        mouseEvent.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
        mouseEvent.button.button = std::get<0>(test);
        mouseEvent.button.x = 320;
        mouseEvent.button.y = 360;
        hostMouseEvent(mouseEvent, 1280, 720);
        hostMouseEvent(mouseEvent, 1280, 720);
        ++calls;
        if (!invoke(gm_keyPressed, &mouseCode, 1, &out) || out.m_value.m_int != 1 ||
            !invoke(gm_mousePos, nullptr, 0, &out) || !vecXY(&machine, out, mouseX, mouseY) ||
            mouseX != 0.25f || mouseY != 0.5f ||
            fieldFloat(upperTable, &machine, "pressed", -1) != mouseCode.m_value.m_int ||
            fieldFloat(upperTable, &machine, "presses", -1) != calls) return 1;
        mouseEvent.type = SDL_EVENT_MOUSE_BUTTON_UP;
        hostMouseEvent(mouseEvent, 1280, 720);
        if (!invoke(gm_keyPressed, &mouseCode, 1, &out) || out.m_value.m_int != 0 ||
            fieldFloat(upperTable, &machine, "released", -1) != mouseCode.m_value.m_int ||
            fieldFloat(upperTable, &machine, "releases", -1) != calls ||
            fieldFloat(lowerTable, &machine, "presses", -1) != 0) return 1;
    }
    for (int i = 0; i < 32; ++i) {
        const int id = keyOf(&machine, ("TEST_INPUT_" + std::to_string(i)).c_str());
        if (id < 155) return 1;
    }
    upperTable->Set(&machine, "_hostEnabled", gmVariable(0));
    hostKey(SDL_SCANCODE_B, true);
    hostKey(SDL_SCANCODE_B, false);
    if (fieldFloat(lowerTable, &machine, "presses", -1) != 1 ||
        fieldFloat(upperTable, &machine, "presses", -1) != calls) return 1;
    g_processStack.clear();
    rootProcessStack(machine);
    g_machine = nullptr;
    const gmVariable touchArgs[] = {gmVariable(0), gmVariable(3)};
    float touchX, touchY;
    if (!invoke(gm_touchPos, touchArgs, 1, &out) || !vecXY(&machine, out, touchX, touchY) ||
        touchX != 0 || touchY != 0 ||
        !invoke(gm_touchMoving, touchArgs, 2, &out) || out.m_type != GM_INT || out.m_value.m_int != 0 ||
        !invoke(gm_touchTapOrHold, touchArgs, 1, &out) || out.m_type != GM_INT || out.m_value.m_int != 0 ||
        !invoke(gm_touchTapOrHold, touchArgs, 2, &out) || out.m_type != GM_INT || out.m_value.m_int != 0 ||
        invoke(gm_touchTapOrHold, nullptr, 0, &out) ||
        invoke(gm_touchTapOrHold, excessArgs, 3, &out)) return 1;
    auto checkJson = [&](const gmVariable& value, const char* expected) {
        return invoke(gm_gameMonkeyToJson, &value, 1, &out) && equals(out, expected);
    };
    auto* jsonArray = machine.AllocTableObject();
    machine.GetGlobals()->Set(&machine, "testJsonArray", gmVariable(jsonArray));
    if (!checkJson(gmVariable(jsonArray), "[]") || !checkJson(gmVariable(GM_NULL, 0), "null") ||
        !checkJson(gmVariable(1.234567f), "1.2346") ||
        !checkJson(gmVariable(machine.AllocStringObject("a\b\f\n\r\t\"\\/\1")),
                   "\"a\\b\\f\\n\\r\\t\\\"\\\\/\\u0001\"")) return 1;
    const std::string escapedJson = "\"a\\b\\f\\n\\r\\t\\\"\\\\/\\u0001\"";
    size_t jsonOffset = 0;
    if (!equals(parseJsonValue(&machine, escapedJson, jsonOffset), "a\b\f\n\r\t\"\\/\1") ||
        jsonOffset != escapedJson.size()) return 1;
    const std::string unicodeJson = "\"\\u00e9 \\uD83D\\uDE00\"";
    jsonOffset = 0;
    if (!equals(parseJsonValue(&machine, unicodeJson, jsonOffset), "\xc3\xa9 \xf0\x9f\x98\x80") ||
        jsonOffset != unicodeJson.size()) return 1;
    jsonArray->Set(&machine, 0, gmVariable(4));
    jsonArray->Set(&machine, 1, gmVariable(machine.AllocStringObject("x")));
    if (!checkJson(gmVariable(jsonArray), "[4,\"x\"]")) return 1;
    auto process = [&](int expected, bool all = true) {
        const gmVariable arg(all ? 1 : 0);
        gmVariable result;
        return invoke(gm_processSaveRequest, &arg, 1, &result) && result.m_type == GM_INT &&
            result.m_value.m_int == expected;
    };
    gmVariable lifecycle;
    if (!process(1) || !invoke(gm_requestDone, nullptr, 0, &lifecycle) ||
        lifecycle.m_type != GM_INT || lifecycle.m_value.m_int != 1 ||
        !invoke(gm_doRequest, nullptr, 0, &lifecycle) ||
        lifecycle.m_type != GM_INT || lifecycle.m_value.m_int != 1 || !process(1)) return 1;
    const gmVariable saveArgs[] = {gmVariable(machine.AllocStringObject("fixture.json.z")), gmVariable(jsonArray)};
    gmVariable saveRequest, saveSize;
    if (!invoke(gm_queueJsonSave, saveArgs, 2, &saveRequest) || saveRequest.m_type != GM_TABLE ||
        failed(callMethod(machine, saveRequest, "getSize", nullptr, 0, &saveSize)) ||
        saveSize.m_type != GM_INT || saveSize.m_value.m_int != (int)g_saveRequests.back().second.size())
        return 1;
    const gmVariable clearAll(1);
    if (!invoke(gm_clearSaveRequest, &clearAll, 1, nullptr)) return 1;
    if (!invoke(gm_queueCompressedJsonSave, saveArgs, 2, &saveRequest) || saveRequest.m_type != GM_TABLE ||
        failed(callMethod(machine, saveRequest, "getSize", nullptr, 0, &saveSize)) ||
        saveSize.m_type != GM_INT || saveSize.m_value.m_int != (int)g_saveRequests.back().second.size())
        return 1;
    const std::string compressedBytes = g_saveRequests.back().second;
    machine.GetGlobals()->Set(&machine, "testCompressedTicket", saveRequest);
    machine.GetGlobals()->Set(&machine, "testSavedPath", saveArgs[0]);
    machine.CollectGarbage(true);
    gmVariable ticketData;
    if (!invoke(gm_loadCompressedJsonSave, &saveRequest, 1, &ticketData) ||
        ticketData.m_type != GM_TABLE || !checkJson(ticketData, "[4,\"x\"]") ||
        !invoke(gm_loadJsonSave, &saveRequest, 1, &ticketData) || ticketData.m_type != GM_NULL)
        return 1;
    auto* corruptTicket = saveTicket(&machine, std::string("\x78\x9c\x00\x01", 4), true);
    const gmVariable corruptArg(corruptTicket);
    if (!invoke(gm_loadCompressedJsonSave, &corruptArg, 1, &ticketData) ||
        ticketData.m_type != GM_NULL || invoke(gm_loadCompressedJsonSave, nullptr, 0, &ticketData))
        return 1;
    char decoded[128];
    uLongf decodedSize = sizeof(decoded);
    if (uncompress((Bytef*)decoded, &decodedSize, (const Bytef*)compressedBytes.data(),
                   compressedBytes.size()) != Z_OK ||
        std::string(decoded, decodedSize) != "[4,\"x\"]") return 1;
    gmVariable sizeRequest, missingRequest;
    const gmVariable missingPath(machine.AllocStringObject("folder/missing.json.z"));
    machine.GetGlobals()->Set(&machine, "testMissingPath", missingPath);
    if (!invoke(gm_requestFileSize, saveArgs, 1, &sizeRequest) || sizeRequest.m_type != GM_TABLE ||
        !invoke(gm_requestFileSize, &missingPath, 1, &missingRequest) || missingRequest.m_type != GM_TABLE)
        return 1;
    if (failed(callMethod(machine, missingRequest, "getFilename", nullptr, 0, &out)) ||
        !equals(out, "folder/missing.json.z")) return 1;
    auto flag = [&](gmVariable ticket, const char* method, int expected) {
        gmVariable result;
        return !failed(callMethod(machine, ticket, method, nullptr, 0, &result)) &&
            result.m_type == GM_INT && result.m_value.m_int == expected;
    };
    if (!flag(saveRequest, "getIfDone", 0) || !flag(sizeRequest, "getIfDone", 0) ||
        !flag(sizeRequest, "getSize", 0)) return 1;
    g_memorySaves = true;
    machine.CollectGarbage(true);
    if (!flag(sizeRequest, "getIfDone", 0) || !flag(missingRequest, "getIfDone", 0)) return 1;
    machine.GetGlobals()->Set(&machine, "testSizeRequest", sizeRequest);
    machine.GetGlobals()->Set(&machine, "testMissingRequest", missingRequest);
    if (!invoke(gm_doRequest, nullptr, 0, &out) ||
        readSave("fixture.json.z") != std::optional<std::string>(compressedBytes) ||
        !flag(saveRequest, "getIfDone", 1) || !flag(saveRequest, "getIfError", 0) ||
        !flag(sizeRequest, "getIfDone", 1) || !flag(sizeRequest, "getIfError", 0) ||
        !flag(sizeRequest, "getSize", 0) ||
        !flag(missingRequest, "getIfDone", 1) || !flag(missingRequest, "getIfError", 0) ||
        !flag(missingRequest, "getSize", 0)) return 1;
    const gmVariable keepPending(0);
    gmVariable rejected;
    const size_t completedCount = g_saveRequests.size();
    const gmVariable busyLoad[] = {saveArgs[0], gmVariable(64)};
    const gmVariable busyCopy[] = {saveArgs[0], saveRequest};
    const gmVariable rawSave[] = {saveArgs[0], gmVariable(machine.AllocStringObject("raw"))};
    if (!invoke(gm_requestFileSize, saveArgs, 1, &rejected) || rejected.m_type != GM_NULL ||
        !invoke(gm_requestLoadFile, busyLoad, 2, &rejected) || rejected.m_type != GM_NULL ||
        !invoke(gm_requestSaveFromLoad, busyCopy, 2, &rejected) || rejected.m_type != GM_NULL ||
        !invoke(gm_requestDelete, saveArgs, 1, &rejected) || rejected.m_type != GM_NULL ||
        !invoke(gm_queueJsonSave, saveArgs, 2, &rejected) || rejected.m_type != GM_NULL ||
        !invoke(gm_queueCompressedJsonSave, saveArgs, 2, &rejected) || rejected.m_type != GM_NULL ||
        !invoke(gm_requestSaveString, rawSave, 2, &rejected) || rejected.m_type != GM_NULL ||
        !invoke(gm_requestCreateSave, nullptr, 0, &rejected) || rejected.m_type != GM_NULL ||
        g_saveRequests.size() != completedCount ||
        !invoke(gm_clearSaveRequest, &keepPending, 1, nullptr) ||
        !invoke(gm_doRequest, nullptr, 0, &out) || out.m_type != GM_INT || out.m_value.m_int != 0 ||
        !process(0, false) ||
        !invoke(gm_requestFileSize, saveArgs, 1, &sizeRequest) || sizeRequest.m_type != GM_TABLE ||
        !invoke(gm_clearSaveRequest, &keepPending, 1, nullptr) ||
        !flag(sizeRequest, "getIfDone", 0) ||
        !invoke(gm_doRequest, nullptr, 0, &out) ||
        !flag(sizeRequest, "getSize", (int)compressedBytes.size()) || !process(0)) return 1;
    machine.GetGlobals()->Set(&machine, "testSizeRequest", sizeRequest);
    const gmVariable loadByTicket[] = {saveArgs[0], sizeRequest};
    const gmVariable undersized[] = {saveArgs[0], gmVariable((int)compressedBytes.size() - 1)};
    const gmVariable oversized[] = {saveArgs[0], gmVariable((int)compressedBytes.size() + 10)};
    const gmVariable missingLoad[] = {missingPath, gmVariable(64)};
    const gmVariable negativeLoad[] = {saveArgs[0], gmVariable(-1)};
    gmVariable loadedTicket, shortTicket, largeTicket, missingTicket;
    if (!invoke(gm_requestLoadFile, loadByTicket, 2, &loadedTicket) ||
        !invoke(gm_requestLoadFile, undersized, 2, &shortTicket) ||
        !invoke(gm_requestLoadFile, oversized, 2, &largeTicket) ||
        !invoke(gm_requestLoadFile, missingLoad, 2, &missingTicket) ||
        invoke(gm_requestLoadFile, negativeLoad, 2, &out) ||
        !flag(largeTicket, "getSize", (int)compressedBytes.size() + 10) ||
        !flag(loadedTicket, "getIfDone", 0)) return 1;
    machine.CollectGarbage(true);
    machine.GetGlobals()->Set(&machine, "testLoadedTicket", loadedTicket);
    machine.GetGlobals()->Set(&machine, "testShortTicket", shortTicket);
    machine.GetGlobals()->Set(&machine, "testLargeTicket", largeTicket);
    machine.GetGlobals()->Set(&machine, "testMissingTicket", missingTicket);
    if (!invoke(gm_doRequest, nullptr, 0, &out) ||
        !flag(loadedTicket, "getIfDone", 1) || !flag(loadedTicket, "getIfError", 0) ||
        !flag(loadedTicket, "getSize", (int)compressedBytes.size()) ||
        !flag(largeTicket, "getSize", (int)compressedBytes.size()) ||
        !flag(shortTicket, "getIfError", 1) || !flag(shortTicket, "getSize", 0) ||
        !flag(missingTicket, "getIfError", 1) || !flag(missingTicket, "getSize", 64) ||
        !invoke(gm_loadCompressedJsonSave, &loadedTicket, 1, &ticketData) ||
        ticketData.m_type != GM_TABLE || !checkJson(ticketData, "[4,\"x\"]") || !process(2)) return 1;
    g_savedFiles["plain.json"] = "{\"answer\":42}";
    g_savedFiles["binary.dat"] = std::string("a\0b", 3);
    const gmVariable plainLoad[] = {gmVariable(machine.AllocStringObject("plain.json")), gmVariable(64)};
    const gmVariable binaryLoad[] = {gmVariable(machine.AllocStringObject("binary.dat")), gmVariable(3)};
    gmVariable plainTicket, binaryTicket;
    if (!invoke(gm_requestLoadFile, plainLoad, 2, &plainTicket) ||
        !invoke(gm_requestLoadFile, binaryLoad, 2, &binaryTicket) ||
        !invoke(gm_doRequest, nullptr, 0, &out) ||
        !invoke(gm_loadJsonSave, &plainTicket, 1, &ticketData) ||
        ticketData.m_type != GM_TABLE || !checkJson(ticketData, "{\"answer\":42}") ||
        saveTicketBytes(&machine, (gmTableObject*)GM_MOBJECT(&machine, binaryTicket.m_value.m_ref)) !=
            std::optional<std::string>(std::string("a\0b", 3)) || !process(0)) return 1;
    const gmVariable copyArgs[] = {gmVariable(machine.AllocStringObject("copy.dat")), binaryTicket};
    gmVariable copyTicket, deleteTicket, absentDelete;
    if (!invoke(gm_requestSaveFromLoad, copyArgs, 2, &copyTicket) ||
        !invoke(gm_requestDelete, binaryLoad, 1, &deleteTicket) ||
        !invoke(gm_requestDelete, &missingPath, 1, &absentDelete) ||
        !flag(copyTicket, "getSize", 3) || !flag(copyTicket, "getIfDone", 0)) return 1;
    if (failed(callMethod(machine, copyTicket, "getFilename", nullptr, 0, &out)) ||
        !equals(out, "copy.dat")) return 1;
    auto* binarySource = (gmTableObject*)GM_MOBJECT(&machine, binaryTicket.m_value.m_ref);
    setSaveTicketBytes(&machine, binarySource, "changed", true);
    machine.CollectGarbage(true);
    machine.GetGlobals()->Set(&machine, "testCopyTicket", copyTicket);
    machine.GetGlobals()->Set(&machine, "testDeleteTicket", deleteTicket);
    machine.GetGlobals()->Set(&machine, "testAbsentDelete", absentDelete);
    if (!invoke(gm_doRequest, nullptr, 0, &out) ||
        readSave("copy.dat") != std::optional<std::string>(std::string("a\0b", 3)) ||
        readSave("binary.dat") || !flag(copyTicket, "getIfError", 0) ||
        !flag(deleteTicket, "getIfDone", 1) || !flag(deleteTicket, "getIfError", 0) ||
        !flag(deleteTicket, "getSize", 3) || !flag(absentDelete, "getIfError", 1) || !process(2)) return 1;
    const gmVariable rawArgs[] = {gmVariable(machine.AllocStringObject("raw.dat")),
        gmVariable(machine.AllocStringObject("raw text, not JSON"))};
    const gmVariable compressedArgs[] = {gmVariable(machine.AllocStringObject("raw.z")),
        rawArgs[1], gmVariable(-2)};
    const gmVariable emptyArgs[] = {gmVariable(machine.AllocStringObject("empty.z")),
        gmVariable(machine.AllocStringObject("")), gmVariable(1)};
    gmVariable rawTicket, rawCompressedTicket, emptyTicket, ignoredSize;
    if (!invoke(gm_requestSaveString, rawArgs, 2, &rawTicket) || rawTicket.m_type != GM_TABLE ||
        !invoke(gm_requestSaveString, compressedArgs, 3, &rawCompressedTicket) ||
        rawCompressedTicket.m_type != GM_TABLE ||
        !invoke(gm_requestSaveString, emptyArgs, 3, &emptyTicket) || emptyTicket.m_type != GM_TABLE ||
        !invoke(gm_requestFileSize, rawArgs, 1, &ignoredSize) ||
        !invoke(gm_requestLoadFile, binaryLoad, 2, &out) ||
        !invoke(gm_requestDelete, &missingPath, 1, &out)) return 1;
    const size_t expectedBytes = g_saveRequests[0].second.size() +
        g_saveRequests[1].second.size() + g_saveRequests[2].second.size();
    if (!invoke(gm_calcNeededSaveSpace, nullptr, 0, &out) || out.m_type != GM_INT ||
        out.m_value.m_int != (int)expectedBytes || !flag(rawTicket, "getSize", 18) ||
        !flag(rawTicket, "getIfDone", 0)) return 1;
    machine.CollectGarbage(true);
    if (!invoke(gm_doRequest, nullptr, 0, &out) ||
        readSave("raw.dat") != std::optional<std::string>("raw text, not JSON") ||
        !readSave("raw.z") ||
        inflateSaveJson(*readSave("raw.z")) != std::optional<std::string>("raw text, not JSON") ||
        !readSave("empty.z") || inflateSaveJson(*readSave("empty.z")) != std::optional<std::string>("") ||
        !flag(rawTicket, "getIfDone", 1) ||
        !invoke(gm_calcNeededSaveSpace, nullptr, 0, &out) || out.m_type != GM_INT ||
        out.m_value.m_int != (int)expectedBytes || !process(2) ||
        !invoke(gm_calcNeededSaveSpace, nullptr, 0, &out) || out.m_type != GM_INT ||
        out.m_value.m_int != 0) return 1;
    const gmVariable zeroWrite[] = {gmVariable(machine.AllocStringObject("zero.dat")), emptyArgs[1]};
    gmVariable zeroTicket, blockedTicket;
    g_savedFiles["raw.dat"] = "unchanged";
    if (!invoke(gm_requestSaveString, zeroWrite, 2, &zeroTicket) || zeroTicket.m_type != GM_TABLE ||
        !invoke(gm_requestSaveString, rawArgs, 2, &blockedTicket) || blockedTicket.m_type != GM_TABLE ||
        !invoke(gm_doRequest, nullptr, 0, &out) || out.m_type != GM_INT || out.m_value.m_int != 1 ||
        !flag(zeroTicket, "getIfDone", 1) || !flag(zeroTicket, "getIfError", 1) ||
        !flag(blockedTicket, "getIfError", 1) || readSave("zero.dat") ||
        readSave("raw.dat") != std::optional<std::string>("unchanged") ||
        !process(130) || g_saveRequests.size() != 2 ||
        !invoke(gm_clearSaveRequest, &clearAll, 1, nullptr) || !g_saveRequests.empty()) return 1;
    if (!invoke(gm_getAutoLoadArea, nullptr, 0, &out) || out.m_type != GM_INT || out.m_value.m_int != 1)
        return 1;
    const gmVariable loadArgs[] = {saveArgs[0], gmVariable(0)};
    gmVariable loaded;
    if (!invoke(gm_loadJson, loadArgs, 2, &loaded) || loaded.m_type != GM_TABLE ||
        !checkJson(loaded, "[4,\"x\"]")) return 1;
    g_savedFiles["fixture.json.z"] = "\x78\x9c\x01";
    if (!invoke(gm_loadJson, loadArgs, 2, &loaded) || loaded.m_type != GM_NULL) return 1;
    g_savedFiles.clear();
    g_memorySaves = false;
    {
        char path[] = "/tmp/soundshapes-save-contract-XXXXXX";
        const char* directory = mkdtemp(path);
        if (!directory) return 1;
        const auto previousDirectory = g_saveDirectory;
        g_saveDirectory = directory;
        struct Cleanup {
            std::filesystem::path root;
            ~Cleanup() {
                std::error_code error;
                std::filesystem::remove(root / "disk.json.z", error);
                std::filesystem::remove(root / "disk.json.z.tmp", error);
                std::filesystem::remove(root / "retry.json.z", error);
                std::filesystem::remove(root / "retry.json.z.tmp", error);
                std::filesystem::remove(root / "ICON0.PNG", error);
                std::filesystem::remove(root / "PS3_Platformer" / "SaveIcon" / "ICON0.PNG", error);
                std::filesystem::remove(root / "PS3_Platformer" / "SaveIcon", error);
                std::filesystem::remove(root / "PS3_Platformer", error);
                std::filesystem::remove(root, error);
            }
        } cleanup{g_saveDirectory};
        const auto iconDirectory = cleanup.root / "PS3_Platformer" / "SaveIcon";
        std::filesystem::create_directories(iconDirectory);
        const std::string iconBytes("\x89PNG\r\n\x1a\n\0", 9);
        {
            std::ofstream icon(iconDirectory / "ICON0.PNG", std::ios::binary);
            icon.write(iconBytes.data(), iconBytes.size());
        }
        Vfs iconVfs;
        iconVfs.mountDirectory(cleanup.root.string());
        auto* previousVfs = g_vfs;
        g_vfs = &iconVfs;
        gmVariable createTicket;
        const bool created = invoke(gm_requestCreateSave, nullptr, 0, &createTicket);
        g_vfs = previousVfs;
        if (!created || createTicket.m_type != GM_TABLE ||
            !flag(createTicket, "getIfDone", 0) || !flag(createTicket, "getSize", 9) ||
            g_saveServiceFlags != 128 ||
            !invoke(gm_calcNeededSaveSpace, nullptr, 0, &out) || out.m_type != GM_INT ||
            out.m_value.m_int != 9 ||
            !invoke(gm_doRequest, nullptr, 0, &out) ||
            readSave("ICON0.PNG") != std::optional<std::string>(iconBytes) ||
            !flag(createTicket, "getIfError", 0) || !process(0)) return 1;
        const gmVariable diskPath(machine.AllocStringObject("disk.json.z"));
        machine.GetGlobals()->Set(&machine, "testDiskPath", diskPath);
        const gmVariable diskCopyArgs[] = {diskPath, loadedTicket};
        gmVariable diskCopy, diskLoad, diskDelete;
        if (!invoke(gm_requestSaveFromLoad, diskCopyArgs, 2, &diskCopy) ||
            !invoke(gm_doRequest, nullptr, 0, &out) ||
            readSave("disk.json.z") != std::optional<std::string>(compressedBytes) || !process(0)) return 1;
        const gmVariable retryPath(machine.AllocStringObject("retry.json.z"));
        const gmVariable retryArgs[] = {retryPath, loadedTicket};
        gmVariable retryTicket;
        g_saveDirectory = cleanup.root / "disk.json.z";
        if (!invoke(gm_requestSaveFromLoad, retryArgs, 2, &retryTicket) ||
            !invoke(gm_doRequest, nullptr, 0, &out) || !flag(retryTicket, "getIfError", 1) ||
            !process(4) || g_saveRequests.empty() ||
            !invoke(gm_resetLastSaveRequests, nullptr, 0, nullptr) ||
            !flag(retryTicket, "getIfDone", 0) || !flag(retryTicket, "getIfError", 0)) return 1;
        g_saveDirectory = cleanup.root;
        if (!invoke(gm_doRequest, nullptr, 0, &out) ||
            !flag(retryTicket, "getIfDone", 1) || !flag(retryTicket, "getIfError", 0) ||
            readSave("retry.json.z") != std::optional<std::string>(compressedBytes) || !process(0)) return 1;
        const gmVariable diskLoadArgs[] = {diskPath, gmVariable((int)compressedBytes.size())};
        if (!invoke(gm_requestLoadFile, diskLoadArgs, 2, &diskLoad) ||
            !invoke(gm_doRequest, nullptr, 0, &out) ||
            !flag(diskLoad, "getIfError", 0) ||
            !invoke(gm_loadCompressedJsonSave, &diskLoad, 1, &ticketData) ||
            ticketData.m_type != GM_TABLE || !checkJson(ticketData, "[4,\"x\"]") || !process(0) ||
            !invoke(gm_requestDelete, &diskPath, 1, &diskDelete) ||
            !invoke(gm_doRequest, nullptr, 0, &out) ||
            !flag(diskDelete, "getIfError", 0) || readSave("disk.json.z") || !process(0)) return 1;
        g_saveDirectory = previousDirectory;
    }
    auto* jsonObject = machine.AllocTableObject();
    machine.GetGlobals()->Set(&machine, "testJsonObject", gmVariable(jsonObject));
    jsonObject->Set(&machine, "values", gmVariable(jsonArray));
    if (!checkJson(gmVariable(jsonObject), "{\"values\":[4,\"x\"]}")) return 1;
    auto* sparse = machine.AllocTableObject();
    machine.GetGlobals()->Set(&machine, "testJsonSparse", gmVariable(sparse));
    sparse->Set(&machine, 2, gmVariable(42));
    if (!checkJson(gmVariable(sparse), "{}")) return 1;
    sparse->Set(&machine, 2, gmVariable(machine.AllocStringObject("orphan")));
    if (!checkJson(gmVariable(sparse), "{\"orphan\"}")) return 1;
    auto* unsupported = machine.AllocTableObject();
    machine.GetGlobals()->Set(&machine, "testJsonUnsupported", gmVariable(unsupported));
    unsupported->Set(&machine, "fn", gmVariable(machine.AllocFunctionObject(gm_keyCodeGetAscii)));
    if (!checkJson(gmVariable(unsupported), "{\"fn\"}") ||
        !checkJson(gmVariable(std::numeric_limits<float>::infinity()), "")) return 1;
    jsonArray->Set(&machine, 2, gmVariable(machine.AllocFunctionObject(gm_keyCodeGetAscii)));
    if (!checkJson(gmVariable(jsonArray), "[4,\"x\"]")) return 1;
    machine.RegisterLibraryFunction("GameMonkey2JSON", gm_gameMonkeyToJson);
    machine.RegisterLibraryFunction("loadTableFromJsonString", gm_loadJsonString, "GameMonkeyScript");
    if (machine.ExecuteString("global serializedFixture = GameMonkey2JSON({answer = 42});") != 0 ||
        !equals(machine.GetGlobals()->Get(&machine, "serializedFixture"), "{\"answer\":42}")) return 1;
    if (machine.ExecuteString(R"GM(
        global parsedLinerNotes = GameMonkeyScript.loadTableFromJsonString(
            "{\"version\":1,\"text\":\"music\\nnotes\",\"tags\":[\"one\",\"two\"]}");
        global parsedJsonArray = GameMonkeyScript.loadTableFromJsonString("[3,{\"value\":5}]");
    )GM") != 0) return 1;
    const gmVariable notes = machine.GetGlobals()->Get(&machine, "parsedLinerNotes");
    const gmVariable array = machine.GetGlobals()->Get(&machine, "parsedJsonArray");
    if (notes.m_type != GM_TABLE || array.m_type != GM_TABLE) return 1;
    auto* noteTable = (gmTableObject*)GM_MOBJECT(&machine, notes.m_value.m_ref);
    auto* arrayTable = (gmTableObject*)GM_MOBJECT(&machine, array.m_value.m_ref);
    const gmVariable nested = arrayTable->Get(1);
    if (fieldFloat(noteTable, &machine, "version", 0) != 1 ||
        !equals(noteTable->Get(&machine, "text"), "music\nnotes") ||
        noteTable->Get(&machine, "tags").m_type != GM_TABLE ||
        arrayTable->Get(0).m_type != GM_INT || arrayTable->Get(0).m_value.m_int != 3 ||
        nested.m_type != GM_TABLE ||
        fieldFloat((gmTableObject*)GM_MOBJECT(&machine, nested.m_value.m_ref), &machine, "value", 0) != 5)
        return 1;
    const gmVariable emptyJson(machine.AllocStringObject(""));
    if (!invoke(gm_loadJsonString, &emptyJson, 1, &out) || out.m_type != GM_TABLE ||
        ((gmTableObject*)GM_MOBJECT(&machine, out.m_value.m_ref))->Count() != 0) return 1;
    jsonObject->Set(&machine, "cycle", gmVariable(jsonObject));
    const gmVariable cyclicJson(jsonObject);
    if (invoke(gm_gameMonkeyToJson, &cyclicJson, 1, &out)) return 1;
    for (const auto& test : {std::pair{0, "0"}, {15, "f"}, {0x1234abcd, "1234abcd"},
                             {-1, "ffffffff"}}) {
        const gmVariable value(test.first);
        if (!invoke(gm_stringMakeHex, &value, 1, &out) || !equals(out, test.second)) return 1;
    }
    auto checkClass = [&](gmCFunction fn, const char* input, int expected) {
        const gmVariable value(machine.AllocStringObject(input));
        return invoke(fn, &value, 1, &out) && out.m_type == GM_INT && out.m_value.m_int == expected;
    };
    if (!checkClass(gm_stringIsNumeric, "012", 1) || !checkClass(gm_stringIsNumeric, "", 0) ||
        !checkClass(gm_stringIsNumeric, "1a", 0) || !checkClass(gm_stringIsAlpha, "Z", 1) ||
        !checkClass(gm_stringIsAlpha, "ab", 0) || !checkClass(gm_stringIsWhitespace, "\n", 1) ||
        !checkClass(gm_stringIsWhitespace, "\t", 0) || !checkClass(gm_stringIsWhitespace, "  ", 0)) return 1;
    const gmVariable space(32);
    if (!invoke(gm_stringIsWhitespace, &space, 1, &out) || out.m_type != GM_INT || out.m_value.m_int != 1)
        return 1;
    if (!checkClass(gm_stringIsEntireWhitespace, "", 1) ||
        !checkClass(gm_stringIsEntireWhitespace, " \t\n\v\f\r", 1) ||
        !checkClass(gm_stringIsEntireWhitespace, " \ta ", 0)) return 1;
    auto checkByte = [&](gmCFunction fn, int input, int expected) {
        const gmVariable value(input);
        return invoke(fn, &value, 1, &out) && out.m_type == GM_INT && out.m_value.m_int == expected;
    };
    if (!checkByte(gm_stringIsLowercase, 'a', 1) || !checkByte(gm_stringIsLowercase, 'Z', 0) ||
        !checkByte(gm_stringIsUppercase, 'Z', 1) || !checkByte(gm_stringIsUppercase, 'a', 0) ||
        !checkByte(gm_stringIsAlphanumeric, '0', 1) || !checkByte(gm_stringIsAlphanumeric, '_', 0) ||
        !checkByte(gm_stringIsAlphanumeric, 0x141, 1) ||
        !checkByte(gm_stringIsBackspace, 8, 1) || !checkByte(gm_stringIsBackspace, 127, 1) ||
        !checkByte(gm_stringIsBackspace, 9, 0)) return 1;
    const gmVariable mixed(machine.AllocStringObject("aBc Z1"));
    if (!invoke(gm_stringMakeLowercase, &mixed, 1, &out) || !equals(out, "abc z1") ||
        !invoke(gm_stringMakeUppercase, &mixed, 1, &out) || !equals(out, "ABC Z1") ||
        !checkByte(gm_stringMakeLowercase, 'a', 1) || !checkByte(gm_stringMakeLowercase, 'A', 0) ||
        !checkByte(gm_stringMakeUppercase, 'A', 1) || !checkByte(gm_stringMakeUppercase, 'a', 0)) return 1;
    auto checkSearch = [&](gmCFunction fn, const char* first, const char* second, int expected) {
        const gmVariable args[] = {gmVariable(machine.AllocStringObject(first)),
                                   gmVariable(machine.AllocStringObject(second))};
        return invoke(fn, args, 2, &out) && out.m_type == GM_INT && out.m_value.m_int == expected;
    };
    if (!checkSearch(gm_stringFirstOccurrence, "bc", "abcabc", 1) ||
        !checkSearch(gm_stringFirstOccurrence, "", "abc", 0) ||
        !checkSearch(gm_stringFirstOccurrence, "z", "abc", -1) ||
        !checkSearch(gm_stringBeginsWith, "abc", "ab", 1) ||
        !checkSearch(gm_stringBeginsWith, "abc", "abcd", 0) ||
        !checkSearch(gm_stringBeginsWith, "abc", "", 1) ||
        !checkSearch(gm_stringBeginsWithSkipSpaceNoCase, "\t  Error: text", "error", 1) ||
        !checkSearch(gm_stringBeginsWithSkipSpaceNoCase, "Err", "error", 0) ||
        !checkSearch(gm_stringCompare, "a", "z", -1) ||
        !checkSearch(gm_stringCompare, "z", "a", 1) ||
        !checkSearch(gm_stringCompare, "abc", "abc", 0)) return 1;
    const gmVariable slash(machine.AllocStringObject("/extra"));
    const gmVariable replacement[] = {gmVariable(1), slash, text};
    if (!invoke(gm_stringCopyAndSetChar, replacement, 3, &out) || !equals(out, "a/c")) return 1;
    const gmVariable invalid[] = {gmVariable(3), slash, text};
    const gmVariable negative[] = {gmVariable(-1), slash, text};
    const gmVariable emptyReplacement[] = {gmVariable(0), empty, text};
    if (!invoke(gm_stringCopyAndSetChar, invalid, 3, &out) || !out.IsNull() ||
        !invoke(gm_stringCopyAndSetChar, negative, 3, &out) || !out.IsNull() ||
        !invoke(gm_stringCopyAndSetChar, emptyReplacement, 3, &out) || !out.IsNull()) return 1;
    for (const auto& test : {std::pair{" \t^one/two\\{three}\n\t", "one two  three"},
                             {"\t / \n", ""}, {" \rone\t two\r ", "\rone\t two\r"}}) {
        const gmVariable value(machine.AllocStringObject(test.first));
        if (!invoke(gm_stringFormatLevelName, &value, 1, &out) || !equals(out, test.second)) return 1;
    }
    auto* unsorted = machine.AllocTableObject();
    machine.GetGlobals()->Set(&machine, "testUnsorted", gmVariable(unsorted));
    unsorted->Set(&machine, "z", gmVariable(machine.AllocStringObject("beta")));
    unsorted->Set(&machine, "A", gmVariable(machine.AllocStringObject("alpha")));
    unsorted->Set(&machine, "b", gmVariable(machine.AllocStringObject("alpha")));
    unsorted->Set(&machine, 7, gmVariable(42));
    auto checkSorted = [&](const gmVariable* args, int count, const char* a, const char* b, const char* c) {
        if (!invoke(gm_stringSortAscending, args, count, &out) || out.m_type != GM_TABLE) return false;
        auto* sorted = (gmTableObject*)GM_MOBJECT(&machine, out.m_value.m_ref);
        return sorted->Count() == 3 && equals(sorted->Get(0), a) &&
            equals(sorted->Get(1), b) && equals(sorted->Get(2), c);
    };
    const gmVariable sortValues[] = {gmVariable(unsorted)};
    const gmVariable sortKeys[] = {gmVariable(unsorted), gmVariable(0)};
    if (!checkSorted(sortValues, 1, "alpha", "alpha", "beta") ||
        !checkSorted(sortKeys, 2, "A", "b", "z")) return 1;

    gmVariable stream;
    if (!invoke(gm_stringStreamCreate, nullptr, 0, &stream) || stream.m_type != GM_TABLE) return 1;
    machine.GetGlobals()->Set(&machine, "testStream", stream);
    if (!invoke(gm_stringStreamGet, &stream, 1, &out) || !equals(out, "")) return 1;
    for (const gmVariable value : {text, gmVariable(-42), gmVariable(1.25f)}) {
        const gmVariable args[] = {stream, value};
        if (!invoke(gm_stringStreamAppend, args, 2, nullptr)) return 1;
    }
    machine.CollectGarbage(true);
    if (!invoke(gm_stringStreamGet, &stream, 1, &out) || !equals(out, "abc-421.25") ||
        !invoke(gm_stringStreamDelete, &stream, 1, nullptr) ||
        invoke(gm_stringStreamGet, &stream, 1, &out)) {
        std::fputs("string stream contract failed\n", stderr);
        return 1;
    }
    return 0;
}
