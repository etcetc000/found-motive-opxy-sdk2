#pragma once
// Kit 019 loudness: a make-up gain and a soft ceiling, in 32-bit math.
// The input is scaled by gain / 16 with the fractional multiply (it cannot
// wrap), so the work is in Q27 with 16 times headroom. Below the knee at
// 0.63 of full scale (-4 dBFS) the signal passes untouched; above it a
// quadratic knee (slope 1 at the knee, 0 at the top) bends it into a
// ceiling at 0.891 of full scale (-1 dBFS), which it can never pass.
#include <opxy/math/Q31.hpp>

namespace loud {
// gain / 16 in Q31: kGain(g) for a gain of g (under 16).
constexpr opxy::i32 gain_q31(double g) { return opxy::i32(g / 16.0 * 2147483648.0); }
const opxy::i32 kKnee = 84557701;      // 0.63 in Q27
const opxy::i32 kCeil = 119587512;     // 0.891 in Q27
const opxy::i32 kSpan = 70059622;      // 2 * (ceiling - knee)
const opxy::i32 kBend = 64282214;      // 2^26 / (4 * (ceiling - knee)) in Q27
inline opxy::i32 out(opxy::i32 x, opxy::i32 g) {
    const opxy::i32 v = opxy::q31::multiply(x, g);  // Q27
    const opxy::i32 sg = v >> 31;
    opxy::i32 a = (v ^ sg) - sg;
    if (a > kKnee) {
        const opxy::i32 u = a - kKnee;
        if (u >= kSpan) a = kCeil;
        else {
            const opxy::i32 q = (u >> 13) * (u >> 13);  // u^2 / 2^26
            a = kKnee + u - opxy::q31::multiply(q << 4, kBend);
            // Kit 020: the truncated square can land a hair over the top.
            if (a > kCeil) a = kCeil;
        }
    }
    a <<= 4;
    return (a ^ sg) - sg;
}
}  // namespace loud
