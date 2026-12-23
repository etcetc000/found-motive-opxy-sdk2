#include "core.h"
#include "sine.hpp"
#include <opxy/math/Q31.hpp>

// Phase is original. The waveform is a sine of a bent phase: at zero drive the
// corner sits at half a cycle and the bend is the identity, so the output is
// a sine. Raising drive moves that corner toward the Bend knob. MIT, copyright
// 2026 Open-XY contributors. The note-player and SDK headers this file includes
// are Open-XY, MIT, copyright the Open-XY contributors (etcetc000).
namespace phase {
namespace {
opxy::i32 smooth(opxy::i32 value, opxy::i32 target) {
    const opxy::i32 difference = target - value;
    const opxy::i32 step = difference / 8;
    return value + (step ? step : (difference > 0) - (difference < 0));
}

opxy::i32 sine_at(opxy::u32 phase16) {
    const opxy::u32 index = phase16 >> 8;
    const opxy::i32 frac = static_cast<opxy::i32>(phase16 & 255u);
    const opxy::i32 a = kSine[index & 255u];
    const opxy::i32 b = kSine[(index + 1u) & 255u];
    return a + ((b / 256) - (a / 256)) * frac;
}

opxy::i32 sat_add(opxy::i32 a, opxy::i32 b) {
    const opxy::i32 limit = opxy::q31::maximum;
    if (b > 0 && a > limit - b) return limit;
    if (b < 0 && a < -limit - b) return -limit;
    return a + b;
}

opxy::u32 warped(opxy::u32 phase, opxy::u32 corner, opxy::u32 slope0, opxy::u32 slope1) {
    const opxy::u32 p = phase >> 16;
    if (p < corner) return (p * slope0) >> 8;
    return 32768u + (((p - corner) * slope1) >> 8);
}
}

inline void initialize(Voice& voice, Shared&, opxy::u32) {
    voice.phase = 0;
    voice.drive = 0;
    voice.bend = 0;
    voice.level = 0;
    voice.color = 0;
}
inline void start(Voice& voice, Shared&, opxy::u32) { voice.phase = 0; }
inline void destroy(Voice&, Shared&, opxy::u32) {}

inline void render(Voice& voice, Shared&, opxy::u32, opxy::Output output, opxy::Parameters parameters,
                   opxy::Pitch pitch) {
    const opxy::i32 drive_target = parameters[0] < 0 ? 0 : parameters[0];
    const opxy::i32 bend_target = parameters[1] < 0 ? 0 : parameters[1];
    const opxy::i32 level_target = parameters[2] < 0 ? 0 : parameters[2];
    const opxy::i32 color_target = parameters[3] < 0 ? 0 : parameters[3];
    voice.drive = smooth(voice.drive, drive_target);
    voice.bend = smooth(voice.bend, bend_target);
    voice.level = smooth(voice.level, level_target);
    voice.color = smooth(voice.color, color_target);

    const opxy::i32 bend = voice.bend < 0 ? 0 : voice.bend;
    const opxy::i32 drive = voice.drive < 0 ? 0 : voice.drive;
    const opxy::i32 half = 1073741824;
    const opxy::i32 steps = bend >= half ? (bend - half) / 65536 : -((half - bend) / 65536);
    opxy::i32 corner_i = 32768 + opxy::q31::multiply(steps * 3 / 2, drive);
    // Anti-alias limit: the faster half-cycle may run at most about 2.8 kHz,
    // so a high note cannot fold its kink harmonics back as a whine.
    opxy::i32 edge = static_cast<opxy::i32>(pitch[0] >> 13);
    if (edge < 4096) edge = 4096;
    if (edge > 32768) edge = 32768;
    if (corner_i < edge) corner_i = edge;
    if (corner_i > 65536 - edge) corner_i = 65536 - edge;
    const opxy::u32 corner = static_cast<opxy::u32>(corner_i);
    const opxy::u32 rest = 65536u - corner;
    const opxy::u32 slope0 = (32768u << 8) / corner;
    const opxy::u32 slope1 = (32768u << 8) / rest;
    const opxy::i32 color = voice.color < 0 ? 0 : voice.color;
    const opxy::i32 fundamental_mix = opxy::q31::maximum - color / 2;
    const opxy::i32 level = voice.level < 0 ? 0 : voice.level;
    // An off-center corner gives the bent sine a DC offset of (2/pi)(2c - 1).
    // Remove it exactly so notes do not thump and the mix stays centered.
    const opxy::i32 dc_unit = (static_cast<opxy::i32>(corner) - 32768) * 41721;  // 2/pi * 2 in Q31 / 65536
    const opxy::i32 dc = opxy::q31::multiply(dc_unit, fundamental_mix);

    for (unsigned i = 0; i < opxy::block_frames; ++i) {
        const opxy::u32 w = warped(voice.phase, corner, slope0, slope1) & 65535u;
        const opxy::i32 fundamental = sine_at(w);
        const opxy::i32 second = sine_at((w << 1) & 65535u);
        // Half scale before the DC shift keeps the peak inside the declared 0.5.
        const opxy::i32 mixed = sat_add(opxy::q31::half(opxy::q31::multiply(fundamental, fundamental_mix)) -
                                            opxy::q31::half(dc),
                                        opxy::q31::half(opxy::q31::multiply(second, color / 2)));
        output[i] = opxy::q31::multiply(mixed, level) / 8 * 5;
        voice.phase += pitch[i];
    }
}
static_assert(sizeof(Voice) == 20, "phase voice size");
}
