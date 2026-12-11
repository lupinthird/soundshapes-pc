#include "legacy_levels.hpp"

#include <cstdio>

namespace {

gmTableObject* makeTable(gmMachine& machine) {
    return machine.AllocTableObject();
}

void setField(gmMachine& machine, gmTableObject* table, const char* key, gmTableObject* value) {
    table->Set(&machine, key, gmVariable(value));
}

bool clearTable(gmMachine& machine, gmTableObject* table) {
    machine.GetGlobals()->Set(&machine, "dataToClear", gmVariable(table));
    const int compileResult = machine.ExecuteString("global dataToClear; ClearTable(dataToClear);");
    if (compileResult != 0) {
        std::fprintf(stderr, "ClearTable script compile returned %d\n", compileResult);
        bool first = true;
        const char* entry = nullptr;
        while ((entry = machine.GetLog().GetEntry(first)) != nullptr) std::fprintf(stderr, "%s\n", entry);
        return false;
    }
    machine.Execute(0);
    return true;
}

bool hasValue(gmMachine& machine, gmTableObject* table, const char* key) {
    return table->Get(&machine, key).m_type != GM_NULL;
}

} // namespace

int main() {
    gmMachine machine;
    machine.RegisterLibraryFunction("ClearTable", legacy_levels::gm_clearTable);

    auto* procs = makeTable(machine);
    auto* main = makeTable(machine);
    auto* all = makeTable(machine);
    auto* entity = makeTable(machine);
    auto* data = makeTable(machine);
    auto* unrelated = makeTable(machine);

    main->Set(&machine, "mode", gmVariable(machine.AllocStringObject("play")));
    setField(machine, procs, "Platformer_Main", main);
    setField(machine, entity, "configureData", data);
    data->Set(&machine, "posX", gmVariable(10));
    data->Set(&machine, "style", gmVariable(1));
    unrelated->Set(&machine, "keep", gmVariable(1));
    all->Set(&machine, 0, gmVariable(entity));
    machine.GetGlobals()->Set(&machine, "__ss_procs", gmVariable(procs));
    machine.GetGlobals()->Set(&machine, "__ss_all", gmVariable(all));

    if (!clearTable(machine, data) || !hasValue(machine, data, "style")) {
        std::fputs("Legacy play cleared entity configureData\n", stderr);
        return 1;
    }
    if (!clearTable(machine, unrelated) || hasValue(machine, unrelated, "keep")) {
        std::fputs("Legacy play did not clear an unrelated table\n", stderr);
        return 1;
    }

    main->Set(&machine, "levelFileFormatVersion", gmVariable(2));
    data->Set(&machine, "style", gmVariable(1));
    if (!clearTable(machine, data) || hasValue(machine, data, "style")) {
        std::fputs("Format 2 play level kept entity configureData\n", stderr);
        return 1;
    }

    main->Set(&machine, "levelFileFormatVersion", gmVariable::s_null);
    main->Set(&machine, "mode", gmVariable(machine.AllocStringObject("edit")));
    data->Set(&machine, "style", gmVariable(1));
    if (!clearTable(machine, data) || hasValue(machine, data, "style")) {
        std::fputs("Legacy edit level kept entity configureData\n", stderr);
        return 1;
    }

    main->Set(&machine, "mode", gmVariable(machine.AllocStringObject("play")));
    auto* newAll = makeTable(machine);
    auto* newEntity = makeTable(machine);
    auto* newData = makeTable(machine);
    newData->Set(&machine, "posX", gmVariable(20));
    newData->Set(&machine, "style", gmVariable(2));
    setField(machine, newEntity, "configureData", newData);
    newAll->Set(&machine, 0, gmVariable(newEntity));
    machine.GetGlobals()->Set(&machine, "oldAll", gmVariable(all));
    machine.GetGlobals()->Set(&machine, "__ss_all", gmVariable(newAll));
    if (!clearTable(machine, newData) || !hasValue(machine, newData, "style")) {
        std::fputs("Legacy play did not rebuild the configureData index\n", stderr);
        return 1;
    }

    auto* laterEntity = makeTable(machine);
    auto* laterData = makeTable(machine);
    laterData->Set(&machine, "posX", gmVariable(30));
    laterData->Set(&machine, "style", gmVariable(3));
    setField(machine, laterEntity, "configureData", laterData);
    newAll->Set(&machine, 1, gmVariable(laterEntity));
    if (!clearTable(machine, laterData) || !hasValue(machine, laterData, "style")) {
        std::fputs("Legacy play did not index a newly registered entity\n", stderr);
        return 1;
    }
    return 0;
}
