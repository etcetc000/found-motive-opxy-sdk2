#include "core.h"
#include <opxy/math/Q31.hpp>

// Tape character send. Original code, MIT, copyright 2026 Open-XY contributors.
// The effect API and Q31 helpers are Open-XY, MIT, copyright the Open-XY
// contributors (etcetc000). Dry is the stock mixer.
//
// Kit 007 redesign. Every control starts from an exact bypass:
// - Wow and Flutter are a modulated delay whose depth, and so whose average
//   delay, is zero at zero. Kit 006 always read 14.5 ms behind the input,
//   and with Dry at its 100% default the stock mixer added that late copy
//   to the source: a comb filter that buzzed on every sound.
// - Drive is the only control that saturates. At zero it is skipped.
// - Dust is sparse, soft crackle that follows the input level. No hiss, no
//   dropouts.
// - Tone is a low pass that is fully open (skipped) at its 100% default.
// - Dry defaults to 0, so at full send the return replaces the source and the
//   effect behaves like an insert.
// With Wow, Flutter, Drive and Dust at zero the return is the input, bit for
// bit, in stereo.
namespace tapechar {
namespace {
using opxy::i32;
using opxy::u32;
const i32 kMax = opxy::q31::maximum;
const i32 kMin = -kMax - 1;
const u32 kLine = 2048;            // frames per side, one word each, about 46 ms
const u32 kMask = kLine - 1;
const i32 kWowDepth = 67738;       // 6 ms in Q8 samples: delay swings 0..12 ms
const i32 kFlutterDepth = 3387;    // 0.3 ms in Q8 samples
const i32 kDark = 64424509;        // tone coefficient 0.03 (about 210 Hz)

i32 control(i32 word) { return word < 0 ? 0 : word; }

using opxy::q31::add;

// Half the distance fits in Q31 even when the samples have opposite signs.
// Add it in two steps so a full-scale transition cannot overflow.
i32 blend(i32 from, i32 to, i32 fraction) {
    const i32 step = opxy::q31::multiply(opxy::q31::half(to) - opxy::q31::half(from), fraction);
    return add(add(from, step), step);
}

// About 6 ms per knob, so turning a knob never clicks. Lands exactly on the
// target, so zero is a true zero.
i32 smooth(i32 value, i32 target) {
    const i32 difference = opxy::q31::half(target) - opxy::q31::half(value);
    const i32 step = difference / 16;
    if (!step) return target;
    return value + step * 2;
}

// Smooth sine-like LFO in Q31, -1..1: 4t(1 - |t|) on t = phase as -1..1.
i32 wave(u32 phase) {
    const i32 x = static_cast<i32>(phase);
    const i32 ax = x == kMin ? kMax : (x < 0 ? -x : x);
    const i32 quarter = opxy::q31::multiply(x, kMax - ax);  // -0.25..0.25
    return quarter > kMax / 4 ? kMax : quarter < -(kMax / 4) ? -kMax : quarter * 4;
}

// Full 32-bit samples, like stock delay and Ping Pong: left line in words
// [0, kLine), right line in [kLine, 2 * kLine). Kit 007 packed the top 16 bits
// of each side into one word, which is exact only for loud sends: at device
// send levels the delayed path, and only that path, lost most of its bits.
i32 at_age(const i32* line, const State& state, u32 age) {
    if (age >= state.written) return 0;
    return line[(state.write - 1u - age) & kMask];
}

// near + (far - near) * part / 256 at full precision, no overflow.
i32 lerp(i32 near, i32 far, i32 part) {
    return blend(near, far, part << 23);
}

// x in, 1.5u - 0.5u^3 on u = gain * x clamped to +-1, times `trim`.
i32 saturate(i32 x, i32 gain_q27, i32 trim) {
    // x * gain >> 27 in 32 bits (the device runtime has no 64-bit multiply):
    // the Q31 product is that over 16, then four bits of clamped headroom.
    const i32 m = opxy::q31::multiply(x, gain_q27);
    const i32 v = m > (kMax >> 4) ? kMax : m < -(kMax >> 4) ? -kMax : m * 16;
    const i32 cube = opxy::q31::multiply(opxy::q31::multiply(v, v), v);
    const i32 shaped = add(v, opxy::q31::half(v)) - opxy::q31::half(cube);  // |shaped| <= 1
    return opxy::q31::multiply(shaped, trim);
}

void silence(opxy::Channel left, opxy::Channel right) {
    for (unsigned i = 0; i < opxy::block_frames; ++i) left[i] = right[i] = 0;
}
}

void initialize(State& state) {
    state = State();
    state.noise = 0x12345679u;
}

void process(State& state, opxy::Buffer buffer, opxy::Channel left, opxy::Channel right,
             opxy::Parameters parameters) {
    if (!buffer.words || buffer.count < 2u * kLine) {
        silence(left, right);
        return;
    }
    if (!state.ready) {  // storage starts zeroed; a zero seed would never move
        state.ready = 1;
        state.noise |= 1u;
        state.wow = control(parameters[0]);
        state.flutter = control(parameters[1]);
        state.drive = control(parameters[2]);
        state.dust = control(parameters[3]);
        state.color = control(parameters[4]);
    }
    i32* const lines = buffer.words;
    i32* const right_line = buffer.words + kLine;
    state.wow = smooth(state.wow, control(parameters[0]));
    state.flutter = smooth(state.flutter, control(parameters[1]));
    state.drive = smooth(state.drive, control(parameters[2]));
    state.dust = smooth(state.dust, control(parameters[3]));
    state.color = smooth(state.color, control(parameters[4]));

    // Wow and flutter: delay = depth * (1 + wave), so zero depth is zero
    // delay. Computed at both ends of the block and glided, one add a sample.
    const bool moving = state.wow || state.flutter;
    const i32 wow_amount = opxy::q31::multiply(state.wow, kWowDepth);            // Q8 samples
    const i32 flutter_amount = opxy::q31::multiply(state.flutter, kFlutterDepth);
    const i32 begin_q8 = wow_amount + opxy::q31::multiply(wave(state.wow_phase), wow_amount) +
                         flutter_amount + opxy::q31::multiply(wave(state.flutter_phase), flutter_amount);
    state.wow_phase += 48700u * opxy::block_frames;      // about 0.5 Hz
    state.flutter_phase += 584000u * opxy::block_frames; // about 6 Hz
    const i32 end_q8 = wow_amount + opxy::q31::multiply(wave(state.wow_phase), wow_amount) +
                       flutter_amount + opxy::q31::multiply(wave(state.flutter_phase), flutter_amount);
    const i32 slide = (end_q8 - begin_q8) / static_cast<i32>(opxy::block_frames);
    i32 delay_q8 = begin_q8 < 0 ? 0 : begin_q8;

    // Drive: gain 1..4 into the shoulder, trimmed from 2/3 to 1/2 so quiet
    // signals gain up to about +9 dB while peaks are held under 0.5, blended
    // in from zero.
    const i32 drive = state.drive;
    const i32 gain_q27 = (1 << 27) + opxy::q31::multiply(drive, 3 << 27);
    const i32 trim = kMax / 3 * 2 - opxy::q31::multiply(drive, kMax / 6);

    // Tone: squared so the useful range is spread over the knob; open at full.
    const i32 squared = opxy::q31::multiply(state.color, state.color);
    const i32 coefficient = state.color >= kMax - 1024 ? kMax : add(kDark, opxy::q31::multiply(squared, kMax - kDark));

    // Dust: up to about 40 crackles a second, louder as the knob rises.
    const u32 chance = static_cast<u32>(state.dust >> 16) * 119u;
    const i32 crackle_level = opxy::q31::multiply(opxy::q31::multiply(state.dust, state.envelope), kMax / 3);

    i32 peak = 0;
    for (unsigned i = 0; i < opxy::block_frames; ++i) {
        i32 l = left[i], r = right[i];
        const i32 ml = l < 0 ? (l == kMin ? kMax : -l) : l, mr = r < 0 ? (r == kMin ? kMax : -r) : r;
        if (ml > peak) peak = ml;
        if (mr > peak) peak = mr;
        // Keep the line current even when still, so turning Wow up starts
        // from fresh audio.
        lines[state.write] = l;
        right_line[state.write] = r;
        state.write = (state.write + 1u) & kMask;
        if (state.written < kLine) ++state.written;
        if (moving) {
            const u32 whole = static_cast<u32>(delay_q8) >> 8;
            const i32 part = delay_q8 & 255;
            delay_q8 += slide;
            if (delay_q8 < 0) delay_q8 = 0;
            l = lerp(at_age(lines, state, whole), at_age(lines, state, whole + 1u), part);
            r = lerp(at_age(right_line, state, whole), at_age(right_line, state, whole + 1u), part);
        }
        if (drive) {
            l = add(l, opxy::q31::multiply(opxy::q31::subtract(saturate(l, gain_q27, trim), l), drive));
            r = add(r, opxy::q31::multiply(opxy::q31::subtract(saturate(r, gain_q27, trim), r), drive));
        }
        if (chance) {
            state.noise = state.noise * 1664525u + 1013904223u;
            if (state.noise < chance) {
                state.noise = state.noise * 1664525u + 1013904223u;
                state.click = add(state.click, opxy::q31::multiply(static_cast<i32>(state.noise), crackle_level));
            }
            state.click -= state.click >> 3;                                  // fast decay, under 1 ms
            state.crackle += (state.click >> 2) - (state.crackle >> 2);       // soften the edge
            if ((state.crackle >> 4) == 0 && (state.click >> 4) == 0) state.click = state.crackle = 0;
            l = add(l, state.crackle);
            r = add(r, state.crackle);
        } else if (state.click || state.crackle) {
            state.click -= state.click >> 3;
            state.crackle += (state.click >> 2) - (state.crackle >> 2);
            if ((state.crackle >> 4) == 0 && (state.click >> 4) == 0) state.click = state.crackle = 0;
            l = add(l, state.crackle);
            r = add(r, state.crackle);
        }
        if (coefficient != kMax) {
            state.tone[0] = blend(state.tone[0], l, coefficient);
            state.tone[1] = blend(state.tone[1], r, coefficient);
            l = state.tone[0];
            r = state.tone[1];
        } else {
            state.tone[0] = l;
            state.tone[1] = r;
        }
        left[i] = l;
        right[i] = r;
    }
    // Envelope: rise to the block peak at once, fall over about 250 ms, so
    // crackle lasts through a note's tail and stops in silence.
    state.envelope = peak > state.envelope ? peak : (state.envelope < 65536 ? 0 : state.envelope - (state.envelope >> 4));
}
}
