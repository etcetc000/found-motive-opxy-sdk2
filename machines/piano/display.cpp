#include "display.h"

// Piano screen (kit 018): looking down into the case at eight strings over a
// row of felt hammers. Each note start throws the next hammer up, its string
// shivers and rings out over the Decay time. Tone sets the harmonic the string
// rings in (felt: one wide bow, hard: three tight ones), Chorus makes each
// string beat slowly against its twin, Level how far they swing. A chord
// throws several hammers at once. Reduced motion holds still.
// Inspired by the animated screens of Max Mockett's OP-XY machines; drawn new.
// MIT, copyright 2026 Open-XY contributors.
namespace piano {
namespace {
using namespace opxy::draw;
using opxy::i32;
using opxy::u32;
i32 frac10(i32 q31) { return q31 < 0 ? 0 : q31 >> 21; }  // 0..1023
// String columns in path units at scale 2 around x 240.
i32 column(u32 s) { return -385 + i32(s) * 110; }  // tenths of a unit
const unsigned char kOrder[8] = {3, 5, 1, 6, 2, 4, 0, 7};
void pair(Frame::path_type& path, const DisplayState& s, u32 a, i32 mode10, bool still) {
    const i32 low = mode10 >> 10, f = mode10 & 1023;
    for (u32 k = 0; k < 2; ++k) {
        const u32 str = a + k;
        // The chorus beating swells and dips the swing.
        const i32 beatw = 1024 - (s.amp[str] ? 0 : 0);
        const i32 swing = still ? 0 : (s.amp[str] * sine(i32(s.phase[str])) >> 10) * beatw >> 10;
        for (u32 i = 0; i < 16; ++i) {
            const u32 j = k ? 15 - i : i;
            const i32 t = i32(j) * 1800 / 15;  // 0..180 degrees along the string
            const i32 m1 = sine(clamp(t * (low < 1 ? 1 : low), 0, 1 << 20) % 3600);
            const i32 m2 = sine((t * (low + 1)) % 3600);
            const i32 shape = ((1024 - f) * m1 + f * m2) >> 10;
            path.points[k * 16 + i].x = clamp(column(str) * unit / 10 + (swing * shape >> 10), -63 * unit, 63 * unit);
            path.points[k * 16 + i].y = (-32 + i32(j) * 64 / 15) * unit;
        }
    }
}
}

inline void display_reset(DisplayState& state) {
    state.serial = state.track = state.initialized = 0;
    state.key = 1;
    state.next = 0;
    state.beat = 0;
    for (u32 i = 0; i < 8; ++i) { state.amp[i] = 0; state.phase[i] = i * 450u; state.hit[i] = 0; }
}

inline void display(DisplayState& state, const opxy::SynthScreenInput& input, Frame& frame) {
    const i32 elapsed = clamp(input.elapsed(), 0, 102);
    if (!state.initialized || state.track != input.track().firmwareIndex()) {
        for (u32 i = 0; i < 8; ++i) state.amp[i] = state.hit[i] = 0;
        state.serial = input.noteSerial();
    }
    state.initialized = 1;
    state.track = input.track().firmwareIndex();
    const bool held = input.heldNotes().valueOr(0u) != 0;
    const bool still = input.reducedMotion() != 0;
    const i32 tone = frac10(input.slots()[0]), decay = frac10(input.slots()[1]);
    const i32 chorus = frac10(input.slots()[2]), level = frac10(input.slots()[3]);
    const i32 reach = (3 * 1024 + level * 5) >> 0;  // Q10 units of swing: 3 to 8
    const i32 mode10 = 1024 + tone * 2;             // harmonic 1 to 3
    if (input.noteSerial() != state.serial) {
        u32 starts = input.noteSerial() - state.serial;
        state.serial = input.noteSerial();
        if (starts > 4u) starts = 4u;
        for (u32 n = 0; n < starts; ++n) {
            const u32 s = kOrder[state.next % 8u];
            state.next = state.next + 1u;
            state.amp[s] = reach;
            state.hit[s] = 1024;
        }
    }
    if (!still) {
        // Held notes ring on (the damper is up); released ones settle over Decay.
        const i32 fall = held ? 1 + (1023 - decay) / 400 : 3 + (1023 - decay) * 9 / 1024;
        state.beat = (state.beat + u32(elapsed) * u32(chorus) * 3u / 1024u * 10u) % 3600u;
        for (u32 i = 0; i < 8; ++i) {
            state.phase[i] = (state.phase[i] + u32(elapsed) * (7200u + i * 700u) / 1024u * 2u) % 3600u;
            state.amp[i] = clamp(state.amp[i] - (state.amp[i] * elapsed * fall >> 12) - elapsed / 4, 0, 9 * unit);
            state.hit[i] = clamp(state.hit[i] - elapsed * 10, 0, 1024);
        }
        // A held key keeps its string singing softly.
        const u32 last = kOrder[(state.next + 7u) % 8u];
        if (held && state.amp[last] < reach / 5) state.amp[last] = reach / 5;
    } else {
        for (u32 i = 0; i < 8; ++i) state.amp[i] = state.hit[i] = 0;
    }
    // Chorus: odd strings drift against even ones, so neighbours beat.
    DisplayState shown = state;
    for (u32 i = 0; i < 8; ++i) {
        const i32 w = 1024 - (chorus * (1024 - sine(i32((state.beat + i * 900u) % 3600u))) >> 11);
        shown.amp[i] = state.amp[i] * w >> 10;
    }
    for (u32 p = 0; p < 4; ++p) pair(frame.paths[p], shown, p * 2, mode10, still);
    state.key = state.key + 1u ? state.key + 1u : 1u;
    for (u32 p = 0; p < 4; ++p) {
        frame.paths[p].key = state.key;
        place(frame, p, 240 * unit, 102 * unit, 2 * unit, p & 1u ? 0 : 3, Paint::stroke);
    }
    for (u32 i = 0; i < 8; ++i) {
        const i32 lift = state.hit[i] * state.hit[i] >> 10;
        place(frame, 4 + i, 240 * unit + column(i) * unit / 5, 186 * unit - lift * 14,
              unit, lift > 300 ? 0 : held && state.amp[i] > 0 ? 2 : 1, lift > 300 ? Paint::fill_and_stroke : Paint::stroke);
    }
}
}
