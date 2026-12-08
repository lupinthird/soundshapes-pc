#include "gmMachine.h"
#include "gmTableObject.h"
#include "math_bindings.hpp"

#include <cstdio>

int main() {
    gmMachine machine;
    machine.RegisterLibraryFunction("MATH_SIN_POW", gm_mathSinPow);
    machine.RegisterLibraryFunction("MATH_COS_POW", gm_mathCosPow);
    const char* script = R"(
        global results = {};
        results[0] = MATH_SIN_POW(0.5235987756, 0.7);
        results[1] = MATH_SIN_POW(3.665191429, 0.7);
        results[2] = MATH_COS_POW(1.047197551, 0.7);
        results[3] = MATH_COS_POW(2.094395102, 0.7);
        results[4] = MATH_SIN_POW(-0.5235987756, 2);
        results[5] = MATH_COS_POW(2.094395102, 2);
        results[6] = MATH_SIN_POW(0, 0.7);
        results[7] = MATH_COS_POW(0, 0.7);
        results[8] = MATH_SIN_POW(0.5235987756, 1);
        results[9] = MATH_COS_POW(1.047197551, 1);
    )";
    if (machine.ExecuteString(script) != 0) {
        std::fprintf(stderr, "Failed to compile math binding checks\n");
        return 1;
    }
    machine.Execute(0);
    const gmVariable value = machine.GetGlobals()->Get(&machine, "results");
    if (value.m_type != GM_TABLE) return 1;
    auto* results = (gmTableObject*)GM_MOBJECT(&machine, value.m_value.m_ref);
    const float expected[] = {0.6155722f, -0.6155722f, 0.6155722f, -0.6155722f,
                              -0.25f, -0.25f, 0, 1, 0.5f, 0.5f};
    for (int i = 0; i < (int)(sizeof(expected) / sizeof(expected[0])); ++i) {
        const gmVariable result = results->Get(i);
        if (result.m_type != GM_FLOAT || !std::isfinite(result.m_value.m_float) ||
            std::fabs(result.m_value.m_float - expected[i]) > 1e-6f) {
            std::fprintf(stderr, "Trig power check %d failed (expected %g)\n", i, expected[i]);
            return 1;
        }
    }
    return 0;
}
