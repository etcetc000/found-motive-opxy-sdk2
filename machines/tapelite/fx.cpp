#include "core.h"
#include <opxy/q31.hpp>

// Tape Loop: a tempo-synced rhythmic latch in the spirit of the OP-XY tape
// repeat. Original code, MIT, copyright 2026 Open-XY contributors. The effect
// API and Q31 helpers are Open-XY, MIT, copyright the Open-XY contributors
// (etcetc000).
namespace tapelite {
namespace {
using opxy::i32;
using opxy::u32;
const i32 kMax = opxy::q31::maximum;
const i32 kFade = 128;                 // live and loop crossfade, samples
const i32 kFadeStep = kMax / kFade;
const u32 kSeam = 256;                 // crossfade at each loop seam, samples
const u32 kSeamShift = 8;
const u32 kSwap = 128;                 // old loop fade-out after a recapture
const i32 kSwapStep = kMax / kSwap;
const u32 kSizes = 7, kPatterns = 8;
const u32 kTicks[kSizes] = {24, 48, 96, 192, 384, 768, 1536};  // 96 per beat
// Bit n set means the loop is latched during step n of 8.
const unsigned char kMasks[kPatterns] = {0x00, 0xFF, 0xAA, 0xEE, 0x22, 0xCC, 0x88, 0xB6};

i32 nonneg(i32 value) { return value < 0 ? 0 : value; }

u32 choice(i32 value, u32 count) {
    const u32 v = value < 0 ? 0u : static_cast<u32>(value) >> 16;
    const u32 index = (v * count) >> 15;
    return index < count ? index : count - 1u;
}

i32 smooth(i32 value, i32 target) {
    const i32 difference = (target >> 1) - (value >> 1);
    const i32 step = difference >> 4;
    return value + (step ? step * 2 : (target > value) - (target < value));
}

i32 saturate(i32 a, i32 b) {
    const opxy::i64 sum = static_cast<opxy::i64>(a) + b;
    return sum > kMax ? kMax : sum < -kMax ? -kMax : static_cast<i32>(sum);
}

// Full 32-bit samples, one word each, like stock delay and Ping Pong. Kit 007
// kept only the top 16 bits, which is exact for loud sends but leaves a
// quiet device send with a few bits: the loop played back as grit or nothing
// while the live path stayed clean.
u32 wrap(u32 index, u32 slots) { return index >= slots ? index - slots : index; }

// Sample `p` of a loop, 0 <= p < length + kSeam. Past the end is the
// postroll: audio recorded just after the capture, which continues the loop's
// last sample. Full rate, so playback is the recorded audio sample for sample.
i32 sample_at(const i32* words, const Loop& loop, u32 p, u32 slots) {
    return words[wrap(loop.start + p, slots)];
}

// One output sample of a loop, then advance. After the first pass the seam is
// a crossfade: the loop start fades in while the postroll (the audio that
// followed the loop end when it was captured) fades out, so the wrap lands on
// continuous audio instead of a dip or a step.
i32 play(const i32* words, Loop& loop, i32 decay, u32 slots) {
    if (!loop.length) return 0;
    const u32 p = loop.position;
    i32 out = sample_at(words, loop, p, slots);
    if (p < kSeam && loop.wrapped) {
        const i32 in_weight = static_cast<i32>(p) + 1;  // 1 .. kSeam
        const i32 tail = sample_at(words, loop, p + loop.length, slots);
        out = opxy::q31::multiply((out >> kSeamShift) * in_weight, loop.gain) +
              opxy::q31::multiply((tail >> kSeamShift) * (static_cast<i32>(kSeam) - in_weight), loop.tail_gain);
    } else {
        out = opxy::q31::multiply(out, loop.gain);
    }
    if (++loop.position >= loop.length) {
        loop.position = 0;
        loop.wrapped = 1;
        loop.tail_gain = loop.gain;
        loop.gain = opxy::q31::multiply(loop.gain, decay);
    }
    return out;
}
}

void initialize(State& state) {
    state = State();
    state.pattern_prev = 0xffffffffu;
}

void process(State& state, opxy::Buffer buffer, const opxy::Transport& transport,
             opxy::Channel left, opxy::Channel right, opxy::Parameters parameters) {
    if (!buffer.words || buffer.count < 1024u) {
        for (unsigned i = 0; i < opxy::block_frames; ++i) left[i] = right[i] = 0;
        return;
    }
    // Ring of full-rate 32-bit samples: the whole buffer (88200 words, 2 s,
    // the size Ping Pong runs on the device).
    const u32 slots = buffer.count;

    const u32 size = choice(parameters[0], kSizes);
    const u32 pattern = choice(parameters[1], kPatterns);
    const i32 decay = nonneg(parameters[2]);
    state.level = smooth(state.level, nonneg(parameters[3]));

    // Step length in full-rate samples from the tempo (120 BPM without one).
    // The loop plus its preroll must fit in the ring with a margin.
    const u32 bpm_x10 = transport.bpm_x10 ? transport.bpm_x10 : 1200u;
    u32 step_samples = kTicks[size] * 275625u / bpm_x10;
    const u32 longest = slots - slots / 8u - 2u * kSeam;
    while (step_samples > longest) step_samples >>= 1;
    step_samples &= ~1u;
    if (step_samples < 4u * kSeam) step_samples = 4u * kSeam;

    // Follow the song position while playing, else run our own step clock.
    bool restart = pattern != state.pattern_prev;
    state.pattern_prev = pattern;
    u32 synced_step = 0xffffffffu;
    if (transport.playing && transport.bpm_x10) synced_step = (transport.ticks96 / kTicks[size]) & 7u;

    for (unsigned i = 0; i < opxy::block_frames; ++i) {
        const i32 input = opxy::q31::half(left[i]) + opxy::q31::half(right[i]);

        // Step boundaries decide the latch.
        bool boundary = restart;
        restart = false;
        if (synced_step != 0xffffffffu) {
            if (i == 0 && synced_step != state.step) { state.step = synced_step; boundary = true; state.clock = 0; }
        } else if (++state.clock >= step_samples) {
            state.clock = 0;
            state.step = (state.step + 1u) & 7u;
            boundary = true;
        }
        if (boundary) {
            const bool want = (kMasks[pattern] >> state.step) & 1u;
            if (want && !state.latched) {
                // Capture the last step of audio and start repeating it.
                u32 length = step_samples;
                // Only audio recorded since the last latch ended: older audio
                // sits on the far side of a gap and would splice into the loop.
                const u32 recorded = state.fresh < state.written ? state.fresh : state.written;
                if (length > recorded) length = recorded & ~1u;
                if (length >= 4u * kSeam) {
                    if (state.mix && state.loop.length) {  // still audible: fade it out
                        state.old = state.loop;
                        state.old_fade = kSwap;
                    }
                    state.loop.length = length;
                    state.loop.start = wrap(state.write + slots - length, slots);
                    state.loop.position = 0;
                    state.loop.gain = kMax;
                    state.loop.tail_gain = kMax;
                    state.loop.wrapped = 0;
                    state.postroll = kSeam + 2u;
                    state.latched = 1;
                }
            } else if (!want) {
                state.latched = 0;
            }
        }

        // Record every sample, but not while latched (after a short postroll
        // for the seam): the write head would otherwise run into the loop being
        // played and splice live audio into it (kit 006 bursts on long
        // latches). Every capture follows a live step, which refills the ring.
        if (!state.latched || state.postroll) {
            if (state.postroll) --state.postroll;
            buffer.words[state.write] = input;
            state.write = wrap(state.write + 1u, slots);
            if (state.written < slots) ++state.written;
            if (state.fresh < slots) ++state.fresh;
        } else {
            state.fresh = 0;
        }

        i32 loop = play(buffer.words, state.loop, decay, slots);
        if (state.old_fade) {
            const i32 tail = play(buffer.words, state.old, decay, slots);
            const i32 w = static_cast<i32>(state.old_fade) * kSwapStep;
            loop = saturate(opxy::q31::multiply(loop, kMax - w), opxy::q31::multiply(tail, w));
            --state.old_fade;
        }

        // Crossfade between the live send and the loop.
        if (state.latched) state.mix = state.mix > kMax - kFadeStep ? kMax : state.mix + kFadeStep;
        else state.mix = state.mix < kFadeStep ? 0 : state.mix - kFadeStep;
        i32 out = input;
        if (state.mix) out = saturate(input - opxy::q31::multiply(input, state.mix), opxy::q31::multiply(loop, state.mix));
        left[i] = right[i] = opxy::q31::multiply(out, state.level);
    }
}
}
