#define main soundshapes_host_entry
#include "../src/gm_run.cpp"
#undef main

int main() {
    gmMachine machine;
    machine.RegisterLibraryFunction("setEntityPerfCost", gm_setEntityPerfCost, "EntityManager");
    machine.RegisterLibraryFunction("getEntityPerfCost", gm_getEntityPerfCost, "EntityManager");
    const char* script = R"GM(
        global ok = 1;
        local empty = EntityManager.getEntityPerfCost("missing");
        if (empty.cost != 0 || empty.firstInstCost != 0 || empty.additionalInstCost != 0) { ok = 0; }
        EntityManager.setEntityPerfCost("A", 12, 3);
        EntityManager.setEntityPerfCost("B", 8);
        local a = EntityManager.getEntityPerfCost("A");
        local b = EntityManager.getEntityPerfCost("B");
        if (a.cost != 12 || a.firstInstCost != 12 || a.additionalInstCost != 3) { ok = 0; }
        if (b.cost != 8 || b.firstInstCost != 8 || b.additionalInstCost != 8) { ok = 0; }
        a.cost = 99;
        if (EntityManager.getEntityPerfCost("A").cost != 12) { ok = 0; }
        EntityManager.setEntityPerfCost("A", -5, 0);
        a = EntityManager.getEntityPerfCost("A");
        if (a.cost != -5 || a.firstInstCost != -5 || a.additionalInstCost != -5) { ok = 0; }
        if (EntityManager.getEntityPerfCost("B").cost != 8) { ok = 0; }
    )GM";
    if (machine.ExecuteString(script) != 0) {
        dumpLog(machine);
        return 1;
    }
    gmVariable result = machine.GetGlobals()->Get(&machine, "ok");
    return result.m_type == GM_INT && result.m_value.m_int == 1 ? 0 : 1;
}
