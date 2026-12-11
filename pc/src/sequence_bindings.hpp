#pragma once

#include "gmThread.h"

#include <cstdint>

inline int GM_CDECL gm_setupBlankCustomSequence(gmThread* a_thread) {
    GM_CHECK_THIS_TABLE;
    auto* machine = a_thread->GetMachine();
    auto* entity = (gmTableObject*)GM_MOBJECT(machine, a_thread->GetThis()->m_value.m_ref);
    auto* sequence = machine->AllocTableObject();
    entity->Set(machine, "customSequence", gmVariable(sequence));
    sequence->Set(machine, "parent", gmVariable(entity));
    sequence->Set(machine, "size", gmVariable(256));
    for (int i = 0; i < 256; ++i) sequence->Set(machine, i, gmVariable(0));
    entity->Set(machine, "firstStepRecorded", gmVariable::s_null);
    return GM_OK;
}

inline int GM_CDECL gm_sequenceFromTable(gmThread* a_thread) {
    GM_CHECK_NUM_PARAMS(2);
    auto* machine = a_thread->GetMachine();
    auto* packed = a_thread->ParamTable(0);
    auto* sequence = a_thread->ParamTable(1);
    if (!packed || !sequence) {
        GM_EXCEPTION_MSG("SEQUENCE_FromTable expects two tables");
        return GM_EXCEPTION;
    }
    if (!packed->Count()) {
        a_thread->PushNull();
        return GM_OK;
    }
    int size = 0;
    for (int i = 0; i < 16; ++i) {
        const gmVariable value = packed->Get(i);
        if (value.m_type != GM_INT) continue;
        const uint32_t bits = (uint32_t)value.m_value.m_int;
        for (int j = 0; j < 16; ++j)
            sequence->Set(machine, size++, gmVariable((int)((bits >> (j * 2)) & 3)));
    }
    sequence->Set(machine, "size", gmVariable(size));
    a_thread->PushTable(sequence);
    return GM_OK;
}
