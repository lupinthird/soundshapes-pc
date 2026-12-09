#include "entity_audio.hpp"

#include <cstdio>
#include <initializer_list>

namespace {
int invalidations = 0;

void watch(gmTableObject*, bool destructing) {
    if (!destructing) ++invalidations;
}
}

int main() {
    gmMachine machine;
    auto* entity = machine.AllocTableObject();
    machine.GetGlobals()->Set(&machine, "entity", gmVariable(entity));
    gmTableObject::s_watchHook = watch;

    entity->SetWatched(true);
    setEntityGlobalVolume(&machine, entity, 1.0f);
    if (invalidations != 0 || entityGlobalVolume(&machine, entity) != 1.0f) {
        std::fputs("Unity volume should not touch the entity\n", stderr);
        return 1;
    }

    setEntityGlobalVolume(&machine, entity, 0.9f);
    entity->SetWatched(true);
    invalidations = 0;
    const auto stamp = entity->GetStamp();
    for (float gain : {0.8f, 0.5f, 0.1f}) setEntityGlobalVolume(&machine, entity, gain);
    if (invalidations != 0 || entity->GetStamp() != stamp || entityGlobalVolume(&machine, entity) != 0.1f) {
        std::fputs("Volume fade touched the entity table or lost gain\n", stderr);
        return 1;
    }
    gmTableObject::s_watchHook = nullptr;
    return 0;
}
