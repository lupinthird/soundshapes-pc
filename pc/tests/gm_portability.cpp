#include "gmMachine.h"
#include "gmTableObject.h"

#include <cstdio>

int main() {
    gmMachine machine;
    const char* script = R"(
        global result = 0;
        global zero = 0;
        global absent = null;
        global worker = function(value) {
            local copy = value;
            local item = { answer = copy };
            if (?zero && !?absent) { return item.answer; }
            return -1;
        };
        result = worker(42);
    )";
    if (machine.ExecuteString(script) != 0) {
        std::fprintf(stderr, "GameMonkey failed to compile the portability script\n");
        bool first = true;
        while (const char* entry = machine.GetLog().GetEntry(first))
            std::fprintf(stderr, "%s\n", entry);
        return 1;
    }
    machine.Execute(0);
    const gmVariable result = machine.GetGlobals()->Get(&machine, "result");
    if (result.m_type != GM_INT || result.m_value.m_int != 42) {
        std::fprintf(stderr, "GameMonkey declaration/existence semantics failed\n");
        return 1;
    }
    return 0;
}
