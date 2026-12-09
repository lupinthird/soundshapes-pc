#pragma once

#include "gmMachine.h"
#include "gmTableObject.h"
#include "gmThread.h"

// Results screens fade every entity's global volume each frame. Keep that gain
// in a host-owned child table so the fade does not touch the entity table,
// which would mark its geometry dirty and invalidate stamp-keyed caches.
inline gmTableObject* entityAudioState(gmMachine* machine, gmTableObject* owner, bool create) {
    if (!owner) return nullptr;
    const gmVariable state = owner->Get(machine, "_hostAudio");
    if (state.m_type == GM_TABLE) return (gmTableObject*)GM_MOBJECT(machine, state.m_value.m_ref);
    if (!create) return nullptr;
    auto* result = machine->AllocTableObject();
    owner->Set(machine, "_hostAudio", gmVariable(result));
    return result;
}

inline float entityGlobalVolume(gmMachine* machine, gmTableObject* owner) {
    auto* state = entityAudioState(machine, owner, false);
    if (!state) return 1.0f;
    const gmVariable value = state->Get(machine, "globalVolume");
    if (value.m_type == GM_FLOAT) return value.m_value.m_float;
    if (value.m_type == GM_INT) return (float)value.m_value.m_int;
    return 1.0f;
}

inline void setEntityGlobalVolume(gmMachine* machine, gmTableObject* owner, float volume) {
    if (!owner || (volume == 1.0f && !entityAudioState(machine, owner, false))) return;
    entityAudioState(machine, owner, true)->Set(machine, "globalVolume", gmVariable(volume));
}
