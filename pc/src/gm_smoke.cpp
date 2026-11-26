#include "gmMachine.h"
#include "gmTableObject.h"
#include "gmStringObject.h"

#include <cstdio>
#include <cstring>
#include <string>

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

    auto* globals = machine.GetGlobals();
    globals->Set(&machine, "stampProbe", gmVariable(1.0f));
    const auto unchangedStamp = globals->GetStamp();
    globals->Set(&machine, "stampProbe", gmVariable(1.0f));
    if (globals->GetStamp() != unchangedStamp) return 1;
    globals->Set(&machine, "stampProbe", gmVariable(2.0f));
    if (globals->GetStamp() == unchangedStamp) return 1;
    const auto changedStamp = globals->GetStamp();
    globals->Set(&machine, "stampProbe", gmVariable(GM_NULL, 0));
    if (globals->GetStamp() == changedStamp) return 1;
    char reusedKey[] = "cacheA";
    globals->Set(&machine, "cachedString", gmVariable(machine.AllocStringObject(reusedKey)));
    reusedKey[5] = 'B';
    if (std::strcmp(machine.AllocStringObject(reusedKey)->GetString(), "cacheB")) return 1;
    machine.CollectGarbage(true);
    if (std::strcmp(machine.AllocStringObject(reusedKey)->GetString(), "cacheB")) return 1;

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
        "print(`a->b`);\n"
        // Infix `->` stores pass the object through __ss_vecOwn and write it back.
        "global __ss_vecOwn = function(v) { if (typeid(v) == GM_TABLE && v.isVec) { return { isVec = 1, x = v.x, y = v.y }; } return v; };\n"
        "global f = function() {\n"
        "  local a = { isVec = 1, x = 1, y = 2 };\n"
        "  local b = a; b->x = 5; b->y += 1;\n"
        "  assert(a.x == 1 && a.y == 2 && b.x == 5 && b.y == 3);\n"
        "  local h = { p = a }; local q = h.p; h.p->x = 7;\n"
        "  assert(q.x == 1 && h.p.x == 7);\n"
        "  local arr = {}; arr[0] = a; arr[0]->y = 9;\n"
        "  assert(a.y == 2 && arr[0].y == 9);\n"
        "  local plain = { x = 1 }; local alias = plain; alias->x = 2;\n"
        "  assert(plain.x == 2);\n"
        "};\n"
        "f();\n"
        "global g = function() { if (1) ->v = 3; };\n"
        "global t2 = {}; t2:g(); assert(t2.v == 3);\n";
    const int arrowErrors = machine.ExecuteString(arrow, nullptr, true, "arrow.gm");
    if (arrowErrors || drainLog(machine)) return 1;

    const std::string payload(5000, 'x');
    gmLog log;
    log.LogEntry("%s:%d", payload.c_str(), 42);
    log.LogEntry("following entry");
    bool first = true;
    const char* entry = log.GetEntry(first);
    if (!entry || std::string(entry) != payload + ":42" + GM_NL) return 1;
    entry = log.GetEntry(first);
    if (!entry || std::string(entry) != std::string("following entry") + GM_NL) return 1;
    if (log.GetEntry(first)) return 1;
    log.Reset();
    log.SetMemLimit(GMLOG_CHAINSIZE * 2);
    log.LogEntry("%s", payload.c_str());
    log.LogEntry("after limit reset");
    first = true;
    entry = log.GetEntry(first);
    if (!entry || std::string(entry) != std::string("after limit reset") + GM_NL || log.GetEntry(first)) return 1;
    log.ResetAndFreeMemory();

    const std::string failingLine = std::string(5000, ' ') + "absentForDiagnostic(); // complete_source_tail";
    if (machine.ExecuteString(failingLine.c_str(), nullptr, true, "long-line.gm")) return 1;
    std::string diagnostics;
    first = true;
    while ((entry = machine.GetLog().GetEntry(first)) != nullptr) diagnostics += entry;
    if (diagnostics.find(failingLine) == std::string::npos ||
        diagnostics.find("attempt to call non function type") == std::string::npos) {
        std::fprintf(stderr, "complete exception source line missing\n");
        return 1;
    }
    machine.GetLog().Reset();
    return 0;
}
