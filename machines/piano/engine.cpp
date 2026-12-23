#include "core.h"
#include "table.hpp"
#include "partials.hpp"
#include "decay.hpp"
#include "loud.hpp"

namespace { const opxy::i32 kLoud_piano = loud::gain_q31(1.2589); }  // +2 dB
#include <opxy/math/Q31.hpp>

// Piano is original and sample free: a modal model of a struck stiff string.
// Six stretched partials ring on two strings a few cents apart, the upper
// partials die faster than the low ones, the second string decays at half the
// rate (the piano's aftersound), and a short filtered noise gives the hammer.
// MIT, copyright 2026 Open-XY contributors. The SDK headers this file includes
// are Open-XY, MIT, copyright the Open-XY contributors (etcetc000).
namespace piano {
namespace {
opxy::i32 smooth(opxy::i32 value, opxy::i32 target) {
    const opxy::i32 difference = target - value;
    const opxy::i32 step = difference / 8;
    return value + (step ? step : (difference > 0) - (difference < 0));
}

// 0x7fffffff / (n + 1), so the per-block test needs no division.
const opxy::i32 kQuiet = 1 << 16;  // about -90 dB below a full partial
const opxy::u32 kWrapLimit[6] = {0x7fffffffu, 0x7fffffffu / 2u, 0x7fffffffu / 3u, 0x7fffffffu / 4u, 0x7fffffffu / 5u, 0x7fffffffu / 6u};

opxy::i32 positive(opxy::i32 v) { return v < 0 ? 0 : v; }
opxy::i32 magnitude(opxy::i32 v) { return v < 0 ? -v : v; }

opxy::i32 decay_rate(opxy::i32 decay) {
    const opxy::u32 d = static_cast<opxy::u32>(positive(decay));
    const opxy::u32 index = d >> 27;  // 0..15
    const opxy::i32 frac = static_cast<opxy::i32>((d >> 12) & 32767u);
    const opxy::i32 a = kRate[index];
    const opxy::i32 b = kRate[index + 1u];
    return a + static_cast<opxy::i32>((static_cast<opxy::i32>(b - a) >> 15) * frac);
}
}

// Adds one string's partial to the block and returns its new phase; the
// envelope advances in place.
// Kit 026: the two strings of one partial run in a single pass. String b is
// string a shifted by a phase difference d that moves by under a degree per
// block, so
//   ea sin(pa) + eb sin(pa + d) = (ea + eb cos d) sin(pa) + (eb sin d) cos(pa).
// C and S are formed at both block ends (d from an interpolated table) and
// ramped like the envelopes. One phase walk instead of two; the cosine is the
// same table entry a quarter turn on. Phases and envelopes still advance
// exactly as before, so decay, culling and restrikes do not change.
// The soft ceiling above the knee, as loud::out with the gain already applied.
__attribute__((noinline)) opxy::i32 bend(opxy::i32 v) {
    const opxy::i32 sg = v >> 31;
    opxy::i32 a = (v ^ sg) - sg;
    const opxy::i32 u = a - loud::kKnee;
    if (u >= loud::kSpan) a = loud::kCeil;
    else {
        const opxy::i32 q = (u >> 13) * (u >> 13);
        a = loud::kKnee + u - opxy::q31::multiply(q << 4, loud::kBend);
    }
    a <<= 4;
    return (a ^ sg) - sg;
}

opxy::i32 sine_fine(opxy::u32 phase) {
    const opxy::u32 k = phase >> kSineShift;
    // 7 fraction bits: |b - a| is under 2^24, so the product fits and the
    // result stays between a and b (no wrap at the peaks).
    const opxy::i32 f = static_cast<opxy::i32>((phase >> (kSineShift - 7)) & 127u);
    const opxy::i32 a = kSine[k];
    const opxy::i32 b = kSine[k + 1u];
    return a + (((b - a) * f) >> 7);
}

// Kit 030 quadrature pass. Accumulate modulo 2^32 as in the original DSP loop.
static_assert(sizeof(kSine) / sizeof(kSine[0]) >= (1u << (32 - kSineShift)) + kSineQuarter,
              "The sine table must include the extra quarter cycle.");
inline void pair_pass(opxy::i32* __restrict acc, opxy::u32 pa, opxy::u32 ia, opxy::i32 c, opxy::i32 dc,
                      opxy::i32 s, opxy::i32 ds) {
    for (unsigned i = 0; i < opxy::block_frames; ++i) {
        pa += ia;
        c = static_cast<opxy::i32>(static_cast<opxy::u32>(c) + dc);
        s = static_cast<opxy::i32>(static_cast<opxy::u32>(s) + ds);
        const auto* wave = kSine + (pa >> kSineShift);
        const auto sum = static_cast<opxy::u32>(acc[i]) + opxy::q31::multiply(wave[0], c)
                         + opxy::q31::multiply(wave[kSineQuarter], s);
        acc[i] = static_cast<opxy::i32>(sum);
    }
}

inline void initialize(Voice& voice, Shared&, opxy::u32) {
    for (unsigned n = 0; n < kPartials; ++n) {
        voice.phase_a[n] = 0;
        voice.phase_b[n] = 0;
        voice.env_a[n] = 0;
        voice.env_b[n] = 0;
    }
    voice.noise = 22222u;
    voice.hammer = 0;
    voice.lowpass = 0;
    voice.level = 0;
    voice.chorus = 0;
    voice.struck = 0;
}
inline void start(Voice& voice, Shared&, opxy::u32) { voice.struck = 1; }
inline void destroy(Voice&, Shared&, opxy::u32) {}

// Parameters: 0 tone, 1 decay, 2 chorus, 3 level.
inline void render(Voice& voice, Shared&, opxy::u32, opxy::Output output, opxy::Parameters parameters,
                   opxy::Pitch pitch) {
    const opxy::i32 tone = positive(parameters[0]);
    voice.chorus = smooth(voice.chorus, positive(parameters[2]));
    voice.level = smooth(voice.level, positive(parameters[3]));

    // Kit 030: a strike no longer jumps the partials to their new level at
    // whatever phase they sit (a step in a sine is a click, worst on Felt where
    // the soft hammer cannot hide it, and on voice steals). The partials ramp to
    // the struck level across this block (1.5 ms), like the felt compressing.
    opxy::i32 strike[kPartials];
    const bool struck = voice.struck != 0;
    if (struck) {
        voice.struck = 0;
        for (unsigned n = 0; n < kPartials; ++n) {
            const opxy::i32 amp = kDark[n] + opxy::q31::multiply(kBright[n] - kDark[n], tone);
            // A restrike keeps a little of what still rings; the sum stays under half scale.
            // Each string carries half the partial, stored pre-halved.
            strike[n] = amp / 2 + voice.env_a[n] / 8;
        }
        voice.hammer = 40000000 + opxy::q31::multiply(80000000, tone);
    }

    const opxy::u32 base = pitch[0];
    // Higher notes die faster: about 0.6x at C2, 0.9x at C4, 2x at C6.
    opxy::u32 key_q8 = 128u + (base >> 18);
    if (key_q8 > 1024u) key_q8 = 1024u;
    const opxy::i32 rate = decay_rate(parameters[1]);
    const opxy::u32 detune = static_cast<opxy::u32>(voice.chorus) >> 23;  // 0..255, about 6 cents
    const opxy::i32 tone_c = 300000000 + opxy::q31::multiply(1500000000, tone);

    opxy::u32 inc_a[kPartials];
    opxy::u32 inc_b[kPartials];
    opxy::i32 step_a[kPartials];
    opxy::i32 step_b[kPartials];
    for (unsigned n = 0; n < kPartials; ++n) {
        const opxy::u32 harmonic = n + 1u;
        opxy::u32 inc = 0;
        if (base < kWrapLimit[n]) inc = base * harmonic + (base >> 16) * kStretch[n];
        const bool audible = inc != 0 && inc < 0x73333333u;  // below about 19.8 kHz
        opxy::u32 r = static_cast<opxy::u32>(rate) >> 8;
        r = (r * key_q8) >> 8;
        r = (r * kDampQ8[n]) >> 8;
        if (r > 0x00400000u) r = 0x00400000u;
        const opxy::i32 rq = static_cast<opxy::i32>(r << 8);
        opxy::i32 target_a = audible ? voice.env_a[n] - opxy::q31::multiply(voice.env_a[n], rq) : 0;
        opxy::i32 target_b = audible ? voice.env_b[n] - opxy::q31::multiply(voice.env_b[n], rq / 2) : 0;
        if (struck) target_a = target_b = audible ? strike[n] : 0;
        // Kit 030: a partial under -90 dB fades to zero across the block and then
        // costs nothing, instead of ringing on inaudibly for seconds.
        else if (target_a < kQuiet && target_b < kQuiet) target_a = target_b = 0;
        step_a[n] = (target_a - voice.env_a[n]) / 64;
        step_b[n] = (target_b - voice.env_b[n]) / 64;
        inc_a[n] = inc;
        inc_b[n] = inc + (inc >> 16) * detune;
    }

    // Partials that have died out or sit above Nyquist cost nothing.
    unsigned count = 0;
    for (unsigned n = 0; n < kPartials; ++n)
        if (voice.env_a[n] > 256 || voice.env_b[n] > 256 || step_a[n] || step_b[n]) count = n + 1u;

    // Partial by partial, each string's phase and envelope stay in registers
    // for the whole block; the per-sample sums are the same integers in another
    // order, so the output is bit-identical to summing sample by sample.
    opxy::u32 peak_a[kPartials], peak_b[kPartials];
    for (unsigned n = 0; n < count; ++n) {
        const opxy::i32 a0 = voice.env_a[n], a1 = a0 + step_a[n] * 64, b0 = voice.env_b[n], b1 = b0 + step_b[n] * 64;
        peak_a[n] = static_cast<opxy::u32>(magnitude(a0) > magnitude(a1) ? magnitude(a0) : magnitude(a1));
        peak_b[n] = static_cast<opxy::u32>(magnitude(b0) > magnitude(b1) ? magnitude(b0) : magnitude(b1));
    }
    const opxy::i32 hammer_start = voice.hammer > 4096 ? voice.hammer : 0;
    opxy::i32* acc = output;
    if (voice.hammer > 4096) {
        opxy::u32 noise = voice.noise;
        opxy::i32 lowpass = voice.lowpass, hammer = voice.hammer;
        for (unsigned i = 0; i < opxy::block_frames; ++i) {
            opxy::i32 v = 0;
            if (hammer > 4096) {
                noise = noise * 1664525u + 1013904223u;
                const opxy::i32 white = static_cast<opxy::i32>(noise) >> 1;
                lowpass += opxy::q31::multiply(white - lowpass, tone_c);
                v = opxy::q31::multiply(lowpass, hammer);
                hammer -= hammer >> 7;
            }
            acc[i] = v;
        }
        voice.noise = noise;
        voice.lowpass = lowpass;
        voice.hammer = hammer;
    } else {
        for (unsigned i = 0; i < opxy::block_frames; ++i) acc[i] = 0;
    }
    for (unsigned n = 0; n < count; ++n) {
        // Kit 026: one string per pass keeps phase, increment, envelope, step,
        // the table and the output pointer in registers (two strings at once
        // spilled to the stack on Blackfin). The sums are the same integers in
        // another order, so the output is bit-identical.
        const opxy::u32 pa = voice.phase_a[n], pb = voice.phase_b[n];
        const opxy::i32 ea = voice.env_a[n], eb = voice.env_b[n];
        const opxy::u32 pa1 = pa + inc_a[n] * opxy::block_frames, pb1 = pb + inc_b[n] * opxy::block_frames;
        const opxy::i32 ea1 = ea + step_a[n] * static_cast<opxy::i32>(opxy::block_frames);
        const opxy::i32 eb1 = eb + step_b[n] * static_cast<opxy::i32>(opxy::block_frames);
        const opxy::u32 d0 = pb - pa, d1 = pb1 - pa1;
        const opxy::i32 c0 = ea + opxy::q31::multiply(eb, sine_fine(d0 + 0x40000000u));
        const opxy::i32 c1 = ea1 + opxy::q31::multiply(eb1, sine_fine(d1 + 0x40000000u));
        const opxy::i32 s0 = opxy::q31::multiply(eb, sine_fine(d0));
        const opxy::i32 s1 = opxy::q31::multiply(eb1, sine_fine(d1));
        const opxy::i32 dc = (c1 - c0) >> 6, ds = (s1 - s0) >> 6;
        pair_pass(acc, pa, inc_a[n], c0, dc, s0, ds);
        voice.phase_a[n] = pa1;
        voice.phase_b[n] = pb1;
        voice.env_a[n] = ea1;
        voice.env_b[n] = eb1;
    }
    // Kit 019: 2 dB of make-up into the soft ceiling (-1 dBFS); four-note
    // chords already peak near full scale once summed, so this stays small.
    // Kit 026: |acc| is bounded by the hammer (|lowpass| < 2^30, so at most
    // half the hammer level) plus every running envelope at its larger end.
    // When that bound times level and make-up stays under the knee, the soft
    // ceiling is the identity (times 16), so skip its per-sample test: the
    // output is bit-identical.
    opxy::u32 bound = static_cast<opxy::u32>(positive(hammer_start)) / 2u + 1u + 4096u;
    for (unsigned n = 0; n < count; ++n) bound += peak_a[n] + peak_b[n];
    const opxy::i32 b31 = bound >= 0x7fffffffu ? 0x7fffffff : static_cast<opxy::i32>(bound);
    // Kit 030: level and make-up are one gain, one multiply per sample.
    const opxy::i32 gain = opxy::q31::multiply(voice.level, kLoud_piano);
    if (opxy::q31::multiply(b31, gain) + 1 < loud::kKnee) {
        for (unsigned i = 0; i < opxy::block_frames; ++i)
            output[i] = opxy::q31::multiply(acc[i], gain) << 4;
    } else {
        // Same ceiling, with the common under-knee case tested first.
        for (unsigned i = 0; i < opxy::block_frames; ++i) {
            const opxy::i32 v = opxy::q31::multiply(acc[i], gain);
            output[i] = static_cast<opxy::u32>(v + loud::kKnee) <= static_cast<opxy::u32>(2 * loud::kKnee) ? v << 4 : bend(v);
        }
    }
}
static_assert(sizeof(Voice) == 120, "piano voice size");
}
