#define main soundshapes_host_entry
#include "../src/gm_run.cpp"
#undef main

int main() {
    gmMachine machine;
    auto invoke = [&](gmCFunction fn, const gmVariable* args, int count, gmVariable* out) {
        return !failed(callFunction(machine, machine.AllocFunctionObject(fn),
                                    gmVariable(GM_NULL, 0), args, count, out));
    };
    auto equals = [&](const gmVariable& value, const char* text) {
        return value.m_type == GM_STRING &&
            std::strcmp(((gmStringObject*)GM_MOBJECT(&machine, value.m_value.m_ref))->GetString(), text) == 0;
    };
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
