#include "sequence_bindings.hpp"

#include <cstdio>

int main() {
    gmMachine machine;
    auto* entity = machine.AllocTableObject();
    machine.GetGlobals()->Set(&machine, "entity", gmVariable(entity));
    entity->Set(&machine, "setupBlankCustomSequence",
                gmVariable(machine.AllocFunctionObject(gm_setupBlankCustomSequence)));
    machine.RegisterLibraryFunction("SEQUENCE_FromTable", gm_sequenceFromTable);
    const char* script = R"(
        entity.firstStepRecorded = 10;
        entity.setupBlankCustomSequence();
        global blank = entity.customSequence;
        global packed = {};
        packed[0] = 2304;
        packed[1] = 0;
        global decoded = SEQUENCE_FromTable(packed, entity.customSequence);
        entity.setupBlankCustomSequence();
        global empty = SEQUENCE_FromTable({}, entity.customSequence);
        global reset = entity.customSequence;
        global signedSequence = {};
        packed[0] = -1;
        packed[1] = null;
        SEQUENCE_FromTable(packed, signedSequence);
    )";
    if (machine.ExecuteString(script) != 0) {
        std::fputs("Failed to compile sequence checks\n", stderr);
        return 1;
    }
    machine.Execute(0);
    auto* globals = machine.GetGlobals();
    const auto table = [&](const char* name) -> gmTableObject* {
        const gmVariable value = globals->Get(&machine, name);
        return value.m_type == GM_TABLE ? (gmTableObject*)GM_MOBJECT(&machine, value.m_value.m_ref) : nullptr;
    };
    const auto integer = [&](gmTableObject* object, const char* name, int expected) {
        if (!object) return false;
        const gmVariable value = object->Get(&machine, name);
        return value.m_type == GM_INT && value.m_value.m_int == expected;
    };
    auto* blank = table("blank");
    auto* decoded = table("decoded");
    auto* reset = table("reset");
    auto* signedSequence = table("signedSequence");
    if (!blank || decoded != blank || !reset || reset == blank ||
        !integer(decoded, "size", 32) || !integer(reset, "size", 256) ||
        !integer(signedSequence, "size", 16) ||
        reset->Get(&machine, "parent").m_value.m_ref != entity->GetRef() ||
        entity->Get(&machine, "firstStepRecorded").m_type != GM_NULL ||
        globals->Get(&machine, "empty").m_type != GM_NULL) {
        std::fputs("Legacy sequence setup or decoding failed\n", stderr);
        return 1;
    }
    for (int i = 0; i < 256; ++i) {
        const gmVariable value = decoded->Get(i);
        const gmVariable cleared = reset->Get(i);
        const int expected = i == 4 ? 1 : i == 5 ? 2 : 0;
        if (value.m_type != GM_INT || value.m_value.m_int != expected ||
            cleared.m_type != GM_INT || cleared.m_value.m_int != 0) return 1;
    }
    for (int i = 0; i < 16; ++i) {
        const gmVariable value = signedSequence->Get(i);
        if (value.m_type != GM_INT || value.m_value.m_int != 3) return 1;
    }
    machine.CollectGarbage(true);
    if (table("reset") != reset || table("decoded") != decoded) return 1;
    return 0;
}
