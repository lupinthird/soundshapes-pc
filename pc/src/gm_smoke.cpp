#include "gmMachine.h"

#include <cstdio>

namespace {

void GM_CDECL printCallback(gmMachine*, const char* text) {
    std::fprintf(stdout, "%s\n", text ? text : "");
}

bool drainLog(gmMachine& machine) {
    bool first = true;
    bool any = false;
    const char* message;
    while ((message = machine.GetLog().GetEntry(first)) != nullptr) {
        std::fprintf(stderr, "%s\n", message);
        any = true;
    }
    if (any) machine.GetLog().Reset();
    return any;
}

} // namespace

int main() {
    gmMachine::s_printCallback = printCallback;

    gmMachine machine;
    machine.SetDebugMode(true);

    const char* script =
        "print(`Hello world`);\n"
        "print(7 / 2);\n"
        "global tab = { a = 1, b = 2 };\n"
        "foreach (k and v in tab) {\n"
        "  print(v);\n"
        "}\n"
        "thread(function() {\n"
        "  yield();\n"
        "  print(`yielded`);\n"
        "});\n";

    const int errors = machine.ExecuteString(script, nullptr, true, "smoke.gm");
    if (errors || drainLog(machine)) return 1;

    for (int i = 0; i < 100; ++i) {
        const int threads = machine.Execute(16);
        if (drainLog(machine)) return 1;
        if (threads == 0) break;
        if (i == 99) {
            std::fprintf(stderr, "thread pump did not finish\n");
            return 1;
        }
    }

    // !?0 is 0, so it is compared with 0. assert(!?0) would reject a correct result.
    const char* exists =
        "assert(__ss_exists(0));\n"
        "assert(!__ss_exists(null));\n"
        "assert(?0);\n"
        "assert(!?null);\n"
        "assert(!?0 == 0);\n"
        "assert(!?null == 1);\n"
        "global parent = { saveCallback = null };\n"
        "assert(!?parent.saveCallback);\n"
        "parent.saveCallback = 1;\n"
        "assert(?parent.saveCallback);\n"
        "print(`question?mark`);\n";
    const int existsErrors = machine.ExecuteString(exists, nullptr, true, "exists.gm");
    if (existsErrors || drainLog(machine)) return 1;

    const char* arrow =
        "global o = { x = 3 };\n"
        "assert(o->x == 3);\n"
        "o->x = 4;\n"
        "assert(o.x == 4);\n"
        "global n = 5;\n"
        "n -= 1;\n"
        "assert(n == 4);\n"
        "global get = function() { return ->v; };\n"
        "global t = { v = 5 };\n"
        "assert(t:get() == 5);\n"
        "print(`a->b`);\n";
    const int arrowErrors = machine.ExecuteString(arrow, nullptr, true, "arrow.gm");
    if (arrowErrors || drainLog(machine)) return 1;
    return 0;
}
