#define main soundshapes_host_entry
#include "../src/gm_run.cpp"
#undef main

int main(int argc, char** argv) {
    if (argc != 3) return 1;
    Vfs vfs;
    if (!vfs.mountCommunityLevels(argv[1])) return 1;
    g_vfs = &vfs;
    gmMachine machine;
    const std::string path = std::string("__community_levels/") + argv[2] + ".json.z";
    const gmVariable arg(machine.AllocStringObject(path.c_str()));
    gmVariable result;
    auto fileExists = [&](const gmVariable* args, int count, int expected) {
        return !failed(callFunction(machine, machine.AllocFunctionObject(gm_fileIsExists),
                                    gmVariable(GM_NULL, 0), args, count, &result)) &&
               result.m_type == GM_INT && result.m_value.m_int == expected;
    };
    const gmVariable missing(machine.AllocStringObject("__community_levels/missing.json.z"));
    if (!fileExists(&arg, 1, 1) || !fileExists(&missing, 1, 0)) return 1;
    g_memorySaves = true;
    g_savedFiles["myLevels_toc.json"] = "{}";
    g_savedFiles["empty"] = "";
    const gmVariable save[] = {gmVariable(machine.AllocStringObject("myLevels/toc.json")), gmVariable(0)};
    const gmVariable empty[] = {gmVariable(machine.AllocStringObject("empty")), gmVariable(0)};
    if (!fileExists(save, 2, 1) || !fileExists(empty, 2, 0)) return 1;
    g_savedFiles.clear();
    g_memorySaves = false;
    if (failed(callFunction(machine, machine.AllocFunctionObject(gm_loadJson),
                            gmVariable(GM_NULL, 0), &arg, 1, &result)) ||
        result.m_type != GM_TABLE) return 1;
    auto* level = (gmTableObject*)GM_MOBJECT(&machine, result.m_value.m_ref);
    const gmVariable entities = level->Get(&machine, "entities");
    if (entities.m_type != GM_TABLE) return 1;
    auto* list = (gmTableObject*)GM_MOBJECT(&machine, entities.m_value.m_ref);
    if (list->Count() == 0) return 1;
    std::printf("parsed community level: %d entities\n", list->Count());
    const gmVariable other = level->Get(&machine, "entitiesB");
    if (other.m_type == GM_TABLE)
        std::printf("parsed entitiesB: %d entities\n",
                    ((gmTableObject*)GM_MOBJECT(&machine, other.m_value.m_ref))->Count());
    g_vfs = nullptr;
    return 0;
}
