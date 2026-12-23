#pragma once
// Soft ceilings, in integer math only (adapted from Found Motive kit 019 loud.hpp).
#include <opxy/math/Q31.hpp>

namespace looper { namespace limit {
using opxy::i32;
// Output, in Q27 (16 times headroom). Below 0.63 of full scale (-4 dBFS) the
// signal passes untouched; above it a quadratic knee (slope 1 at the knee, 0 at
// the top) bends it into a ceiling at 0.891 of full scale (-1 dBFS).
const i32 kKnee = 84557701;   // 0.63 in Q27
const i32 kCeil = 119587512;  // 0.891 in Q27
const i32 kSpan = 70059622;   // 2 * (ceiling - knee)
const i32 kBend = 64282214;   // 2^26 / (4 * (ceiling - knee)) in Q27
inline i32 soft_q27(i32 v) {
    const i32 sg = v >> 31;
    i32 a = (v ^ sg) - sg;
    if (a > kKnee) {
        const i32 u = a - kKnee;
        if (u >= kSpan) a = kCeil;
        else {
            const i32 q = (u >> 13) * (u >> 13);  // u^2 / 2^26
            a = kKnee + u - opxy::q31::multiply(q << 4, kBend);
            if (a > kCeil) a = kCeil;  // the truncated square can overshoot by a hair
        }
    }
    return (a ^ sg) - sg;
}
// Storage, in 16-bit units: untouched below 0.75 of full scale, then a quadratic
// knee into 32767 (slope 1 at the knee, 0 at the top), so stacked layers bend
// instead of wrapping or hard clipping.
inline i32 soft_i16(i32 v) {
    const i32 knee = 24576, span = 16384;
    const i32 sg = v >> 31;
    i32 a = (v ^ sg) - sg;
    if (a > knee) {
        const i32 u = a - knee;
        a = u >= span ? 32767 : knee + u - ((u * u) >> 15);
        if (a > 32767) a = 32767;
    }
    return (a ^ sg) - sg;
}
}}
