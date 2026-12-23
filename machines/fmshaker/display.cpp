#include "display.h"

// Shaker screen: the shell of the chosen material (egg, tube, soft egg, cabasa,
// gourd of seeds) shakes from side to side while keys are held, about four strokes a
// second, tilting into each stroke. At every turn the beads fly to the far end;
// Grain sets how many there are. With the keys up the shell settles and the
// beads drop to the bottom. The screen gets no tempo, so the shake does not
// follow the BPM. Reduced motion holds everything still.
// MIT, copyright 2026 Open-XY contributors.
namespace fmshaker {
namespace {
using namespace opxy::draw;
using opxy::i32;
using opxy::u32;
i32 frac10(i32 q31) { return q31 < 0 ? 0 : q31 >> 21; }  // 0..1023
u32 material_of(i32 q31) {
    const u32 v = q31 < 0 ? 0u : u32(q31) >> 16;
    const u32 s = (v * 5u) >> 15;
    return s < 5u ? s : 4u;
}
// Half length and half height of each shell, in pixels.
// Kit 020: the soft egg (2) is a slightly larger, rounder egg.
const i32 kLength[5] = {44, 58, 46, 36, 50};
const i32 kHeight[5] = {28, 14, 31, 32, 24};
void shell(Frame::path_type& path, u32 material) {
    const i32 a = kLength[material], b = kHeight[material];
    for (u32 i = 0; i < Frame::point_count; ++i) {
        const i32 t = i32(i) * 150;  // tenths of a degree
        const i32 c = sine(t + 900), s = sine(t);
        i32 x = a * c, y = b * s;  // Q10 px
        if (material == 1) {
            // Tube: long flat sides, rounded ends.
            x = a * clamp(c * 3 / 2, -1024, 1024);
        } else if (material == 3) {
            // Cabasa: a ridged round shell (alternate points pulled in).
            if (i & 1u) { x = x * 7 / 8; y = y * 7 / 8; }
        } else if (material == 4) {
            // Gourd: a fat bulb on the left, a neck on the right.
            if (c > 0) y = y * (1024 - (c * 5 >> 3)) >> 10;
        }
        path.points[i].x = clamp(x, -path_extent * unit, path_extent * unit);
        path.points[i].y = clamp(y, -path_extent * unit, path_extent * unit);
    }
}
}

inline void display_reset(DisplayState& state) {
    state.notes.reset();
    state.track = state.initialized = 0;
    state.phase = 0;
    state.swing = 0;
    state.key = 1;
    state.material = 255;
    for (u32 i = 0; i < 8; ++i) state.bead[i] = 0;
}

inline void display(DisplayState& state, const opxy::SynthScreenInput& input, Frame& frame) {
    const i32 elapsed = clamp(input.elapsed(), 0, 102);

    if (!state.initialized || state.track != input.track().firmwareIndex()) {
        state.swing = 0;
        state.phase = 0;
        for (u32 i = 0; i < 8; ++i) state.bead[i] = 0;
    }
    state.initialized = 1;
    state.track = input.track().firmwareIndex();
    const u32 material = material_of(input.slots()[4]);
    const i32 grain = frac10(input.slots()[5]);
    const u32 count = 3u + u32(grain * 5 >> 10);  // 3 to 8 beads
    const bool held = input.heldNotes().valueOr(0u) != 0;
    const i32 a = kLength[material], b = kHeight[material];
    const i32 room = (a - 7) * unit;  // bead travel either side, Q10 px
    if (input.reducedMotion()) {
        state.swing = 0;
    } else {
        // Depth: up in about 0.1 s while held, down in about 0.4 s after.
        if (held) state.swing = clamp(state.swing + elapsed * 10, 0, 1024);
        else state.swing = clamp(state.swing - elapsed * 5 / 2, 0, 1024);
        if (state.swing) state.phase = (state.phase + u32(elapsed) * 7200u / 1024u) % 3600u;  // two back-and-forths a second
        else state.phase = 0;
    }
    const i32 s = sine(i32(state.phase)), velocity = sine(i32(state.phase) + 900);
    const i32 shift = (48 * s >> 10) * state.swing;  // Q10 px
    const i32 tilt = (80 * s >> 10) * state.swing >> 10;  // tenths of a degree, up to 8 degrees
    // Beads: thrown toward the end opposite the shell's motion, each at its own speed;
    // at rest they slide to the middle of the bottom.
    for (u32 i = 0; i < 8; ++i) {
        i32 target = 0;
        if (state.swing > 64) target = velocity > 0 ? -1024 : 1024;
        else target = (i32(i) - 4) * 200;
        const i32 speed = (24 + i32(i) * 5) * elapsed >> 6;  // share of the gap per frame, of 16
        if (!input.reducedMotion()) state.bead[i] += (target - state.bead[i]) * clamp(speed, 1, 16) >> 4;
        state.bead[i] = clamp(state.bead[i], -1024, 1024);
    }
    if (material != state.material || !frame.paths[0].key) {
        shell(frame.paths[0], material);
        state.material = material;
        state.key = state.key + 1u ? state.key + 1u : 1u;
    }
    frame.paths[0].key = state.key;
    const i32 cx = 240 * unit + shift, cy = 122 * unit;
    place(frame, 0, cx, cy, unit, held ? 0 : 1, Paint::stroke);
    const Turn t = rotation(tilt);
    turn(frame, 0, t);
    for (u32 i = 0; i < 8; ++i) {
        const u32 node = 1u + i;
        if (i >= count) { hide(frame, node); continue; }
        // Bead place in the shell frame: along the axis, and at a row from the floor.
        const i32 lx = (room >> 10) * state.bead[i];
        const i32 row = state.swing > 64 ? (i32(i % 3u) - 1) * (b - 6) * unit / 2 : (b - 5) * unit - i32(i & 1u) * 5 * unit;
        const i32 x = cx + ((lx >> 5) * t.cos >> 5) - ((row >> 5) * t.sin >> 5);
        const i32 y = cy + ((lx >> 5) * t.sin >> 5) + ((row >> 5) * t.cos >> 5);
        place(frame, node, x, y, unit, i & 1u ? 2 : 3, Paint::fill_and_stroke);
    }
}
}
