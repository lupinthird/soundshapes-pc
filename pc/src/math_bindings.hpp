#pragma once

#include "gmThread.h"

#include <cmath>

// PS3 MATH_SIN_POW/MATH_COS_POW (ELF 0xa6bf0/0xa6858) power the magnitude,
// then restore the trig result's sign, including for fractional exponents.
inline int gm_mathTrigPow(gmThread* a_thread, bool cosine) {
    GM_CHECK_NUM_PARAMS(2);
    const float angle = a_thread->ParamFloatOrInt(0, 0);
    const float exponent = a_thread->ParamFloatOrInt(1, 1);
    const float value = cosine ? std::cos(angle) : std::sin(angle);
    const float magnitude = std::pow(std::fabs(value), exponent);
    a_thread->PushFloat(value < 0 ? -magnitude : magnitude);
    return GM_OK;
}

inline int GM_CDECL gm_mathSinPow(gmThread* a_thread) {
    return gm_mathTrigPow(a_thread, false);
}

inline int GM_CDECL gm_mathCosPow(gmThread* a_thread) {
    return gm_mathTrigPow(a_thread, true);
}
