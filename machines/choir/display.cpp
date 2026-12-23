#include "display.h"

// Choir screen: eight wooden singers in a row, bass at the left to soprano at
// the right. A singer lights up for each held note, and Fill lights more, the
// same count the engine sings (the screen gets no pitches, so it lights them
// from the middle out). Lit singers open their mouths in the shape of the
// vowel (a wide open, e and i wide, o round, u small and round), sway a little
// and their mouths flutter with Vibrato. A breath line over the choir swells
// with the number singing. Reduced motion holds still.
// MIT, copyright 2026 Open-XY contributors.
namespace fmchoir {
namespace {
using namespace opxy::draw;
using opxy::i32;
using opxy::u32;
i32 frac10(i32 q31) { return q31 < 0 ? 0 : q31 >> 21; }  // 0..1023
// Singers lit first to last: the middle out.
const u32 kOrder[8] = {3, 4, 2, 5, 1, 6, 0, 7};
// Doll heights by register, Q10 of the drawn size: bass tall, soprano small.
const i32 kSize[8] = {1126, 1100, 1075, 1050, 1024, 1000, 980, 960};
// Mouth shapes per vowel a e i o u, Q10 scales: wide (e, i) and round (a, o, u).
const i32 kWide[5] = {0, 1150, 1400, 0, 0};
const i32 kRound[5] = {1400, 0, 0, 960, 560};
i32 shape(const i32* table, i32 vowel) {
    const i32 i = vowel >> 10, f = vowel & 1023;
    const i32 a = table[i], b = table[i < 4 ? i + 1 : 4];
    return a + ((b - a) * f >> 10);
}
}

inline void display_reset(DisplayState& state) {
    state.track = state.initialized = 0;
    state.phase = 0;
    state.key = 1;
    for (u32 i = 0; i < 8; ++i) state.lit[i] = 0;
}

inline void display(DisplayState& state, const opxy::SynthScreenInput& input, Frame& frame) {
    const i32 elapsed = clamp(input.elapsed(), 0, 102);
    if (!state.initialized || state.track != input.track().firmwareIndex())
        for (u32 i = 0; i < 8; ++i) state.lit[i] = 0;
    state.initialized = 1;
    state.track = input.track().firmwareIndex();
    // Singers: held notes plus Fill, up to eight (as the engine counts them).
    u32 held = input.heldNotes().valueOr(0u);
    if (held > 8u) held = 8u;
    const u32 fill = u32(frac10(input.slots()[4]));
    u32 count = held ? held + (((8u - held) * fill + 512u) >> 10) : 0u;
    if (count > 8u) count = 8u;
    const i32 vib = frac10(input.slots()[0]);
    const i32 vowel = frac10(input.slots()[2]) * 4;  // 0..4092
    if (!input.reducedMotion()) state.phase = (state.phase + u32(elapsed) * 2000u / 1024u) % 3600u;  // about 5.5 Hz
    for (u32 n = 0; n < 8; ++n) {
        const u32 s = kOrder[n];
        const i32 target = n < count ? 1024 : 0;
        if (input.reducedMotion()) state.lit[s] = target;
        else if (target > state.lit[s]) state.lit[s] = clamp(state.lit[s] + elapsed * 16, 0, 1024);   // in about 60 ms
        else state.lit[s] = clamp(state.lit[s] - elapsed * 5, 0, 1024);                                // out in about 0.2 s
    }
    // Breath line: a calm wave that swells with the singers.
    if (!frame.paths[0].key) frame.paths[0].key = state.key;
    i32 sum = 0;
    for (u32 i = 0; i < 8; ++i) sum += state.lit[i];
    const i32 swell = sum >> 3;  // Q10 of a full choir
    // A closed ribbon: 16 points along the top wave, 16 back along its mirror.
    for (u32 i = 0; i < Frame::point_count; ++i) {
        const i32 j = i < 16u ? i32(i) : 31 - i32(i);
        const i32 x = (j * 8 - 62 + (i < 16u ? 0 : 4)) * unit;  // top -62..58 px, back along -58..62
        const i32 wave = (sine(j * 450 + i32(state.phase)) * (1 + (swell * 4 >> 10)) * swell >> 10) + (swell * 3) + unit;  // Q10 px, at least 1 px thick
        frame.paths[0].points[i].x = clamp(x, -path_extent * unit, path_extent * unit);
        frame.paths[0].points[i].y = clamp(i < 16u ? -wave : wave, -path_extent * unit, path_extent * unit);
    }
    frame.paths[0].key = state.key = state.key + 1u ? state.key + 1u : 1u;
    place(frame, 0, 240 * unit, 46 * unit, unit * 2, swell > 32 ? 0 : 1, Paint::stroke);
    const i32 wide = shape(kWide, vowel), round = shape(kRound, vowel);
    for (u32 s = 0; s < 8; ++s) {
        const i32 lit = state.lit[s];
        const i32 x = (65 + 50 * i32(s)) * unit;
        const i32 bob = input.reducedMotion() ? 0 : sine(i32(state.phase) + i32(s) * 450) * 2 * lit >> 10;  // up to 2 px
        const i32 size = kSize[s];
        const i32 y = 150 * unit + bob;
        place(frame, 1 + s, x, y, size, lit > 512 ? 3 : 1, Paint::fill_and_stroke);
        const i32 sway = input.reducedMotion() ? 0 : (sine(i32(state.phase) / 3 + i32(s) * 700) * 20 >> 10) * lit >> 10;
        turn(frame, 1 + s, rotation(sway));
        // Mouth, on the face: open by the light, fluttering with Vibrato.
        const i32 flutter = input.reducedMotion() ? 1024 : 1024 + (sine(i32(state.phase) * 2 + i32(s) * 300) * vib >> 13);
        const i32 mx = x, my = y - (31 * size >> 10) * unit;
        const i32 w = (wide * lit >> 10) * flutter >> 10, r = (round * lit >> 10) * flutter >> 10;
        if (lit < 40) {
            place(frame, 9 + s, mx, my, unit * 3 / 4, 0, Paint::fill_and_stroke);  // closed: a short line
            hide(frame, 17 + s);
        } else {
            if (w > 40) place(frame, 9 + s, mx, my, clamp(w, 40, 2048), 0, Paint::fill_and_stroke); else hide(frame, 9 + s);
            if (r > 40) place(frame, 17 + s, mx, my, clamp(r, 40, 2048), 0, Paint::fill_and_stroke); else hide(frame, 17 + s);
        }
    }
}
}
