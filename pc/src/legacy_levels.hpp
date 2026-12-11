#pragma once

#include "gmMachine.h"
#include "gmTableObject.h"
#include "gmThread.h"

#include <cstring>
#include <unordered_map>
#include <vector>

// Legacy levels: those saved without `formatVersion` (or below 2).
//
// In play mode, retail Main.finalizeLoad clears every ground's configureData for
// these levels (an "scee build" memory saving). The ground's next reset() then
// rebuilds it from the empty table as a default box at the origin, so the level
// has no floor. Every level the retail game offers has formatVersion 2, and the
// editor never clears the data, which is why legacy levels play correctly when
// loaded through it. In every known script version (0.312, 0.1598, 0.1786) that
// wipe is the only ClearTable call on an entity's configureData, so ClearTable
// keeps exactly those tables during legacy play loads and behaves as before
// everywhere else.
namespace legacy_levels {

inline gmTableObject* globalTable(gmMachine* machine, const char* name) {
    const gmVariable value = machine->GetGlobals()->Get(machine, name);
    return value.m_type == GM_TABLE ? (gmTableObject*)GM_MOBJECT(machine, value.m_value.m_ref) : nullptr;
}

inline gmTableObject* tableField(gmMachine* machine, gmTableObject* table, const char* key) {
    const gmVariable value = table->Get(machine, key);
    return value.m_type == GM_TABLE ? (gmTableObject*)GM_MOBJECT(machine, value.m_value.m_ref) : nullptr;
}

// Mirrors Main.getIsOldLevelVersion (`!?version || version < 2`), limited to
// play mode, the only mode in which Main clears ground data.
inline bool isLegacyPlayLevel(gmMachine* machine, gmTableObject* main) {
    if (!main) return false;
    const gmVariable mode = main->Get(machine, "mode");
    if (mode.m_type != GM_STRING ||
        std::strcmp(((gmStringObject*)GM_MOBJECT(machine, mode.m_value.m_ref))->GetString(), "play") != 0)
        return false;
    const gmVariable version = main->Get(machine, "levelFileFormatVersion");
    if (version.m_type == GM_NULL) return true;
    if (version.m_type == GM_INT) return version.m_value.m_int < 2;
    if (version.m_type == GM_FLOAT) return version.m_value.m_float < 2.0f;
    return false;
}

// Finds which registry entity owns a configureData table. Hits are confirmed
// against the live registry, so stale keys can only cause a miss, and a miss on
// a table that looks like entity data (it has posX) rebuilds the index once.
class ConfigureDataIndex {
public:
    bool owns(gmMachine* machine, gmTableObject* all, gmTableObject* table) {
        if (!all || !table) return false;
        if (all_ == all && confirmed(machine, all, table)) return true;
        if (table->Get(machine, "posX").m_type == GM_NULL) return false;
        rebuild(machine, all);
        return confirmed(machine, all, table);
    }

private:
    static bool ownedBy(gmMachine* machine, gmTableObject* entity, gmTableObject* table) {
        if (tableField(machine, entity, "configureData") == table) return true;
        gmTableObject* shell = tableField(machine, entity, "Entity");
        return shell && tableField(machine, shell, "configureData") == table;
    }

    bool confirmed(gmMachine* machine, gmTableObject* all, gmTableObject* table) const {
        const auto found = slots_.find(table);
        if (found == slots_.end()) return false;
        const gmVariable value = all->Get(found->second);
        return value.m_type == GM_TABLE &&
            ownedBy(machine, (gmTableObject*)GM_MOBJECT(machine, value.m_value.m_ref), table);
    }

    void rebuild(gmMachine* machine, gmTableObject* all) {
        all_ = all;
        slots_.clear();
        for (int slot = 0; slot < all->Count(); ++slot) {
            const gmVariable value = all->Get(slot);
            if (value.m_type != GM_TABLE) continue;
            auto* entity = (gmTableObject*)GM_MOBJECT(machine, value.m_value.m_ref);
            if (gmTableObject* data = tableField(machine, entity, "configureData")) slots_.emplace(data, slot);
            if (gmTableObject* shell = tableField(machine, entity, "Entity"))
                if (gmTableObject* data = tableField(machine, shell, "configureData")) slots_.emplace(data, slot);
        }
    }

    const gmTableObject* all_ = nullptr;
    std::unordered_map<const gmTableObject*, int> slots_;
};

inline bool keepsTableContents(gmMachine* machine, gmTableObject* table) {
    gmTableObject* procs = globalTable(machine, "__ss_procs");
    gmTableObject* main = procs ? tableField(machine, procs, "Platformer_Main") : nullptr;
    if (!isLegacyPlayLevel(machine, main)) return false;
    static ConfigureDataIndex index;
    return index.owns(machine, globalTable(machine, "__ss_all"), table);
}

inline int GM_CDECL gm_clearTable(gmThread* a_thread) {
    gmTableObject* table = a_thread->ParamTable(0);
    if (!table) return GM_OK;
    gmMachine* machine = a_thread->GetMachine();
    if (keepsTableContents(machine, table)) return GM_OK;
    std::vector<gmVariable> keys;
    gmTableIterator it;
    for (gmTableNode* node = table->GetFirst(it); node; node = table->GetNext(it)) keys.push_back(node->m_key);
    // A default gmVariable is uninitialized. Storing it leaves a garbage
    // reference, and the next screen-change collection segfaults tracing it.
    for (const gmVariable& key : keys) table->Set(machine, key, gmVariable::s_null);
    return GM_OK;
}

} // namespace legacy_levels
