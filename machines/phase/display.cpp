#include "display.h"

// Phase screen (kit 018): an oscilloscope in X Y mode. The voice's bent sine
// runs across and its overtone up, drawing a Lissajous figure. Bend leans and
// kinks the trace the way phase distortion kinks the wave, Drive pulls the kink
// sharper and the figure wider, Color blends a third lobe in, Level sets its
// size. Each note start swells the trace and sends the beams racing; held
// notes keep it drifting with two fading afterglows; after the release it
// slows to a stop. Reduced motion holds still.
// Inspired by the animated screens of Max Mockett's OP-XY machines; drawn new.
// MIT, copyright 2026 Open-XY contributors.
namespace phase {
namespace {
using namespace opxy::draw;
using opxy::i32;
using opxy::u32;
i32 frac10(i32 q31) { return q31 < 0 ? 0 : q31 >> 21; }
i32 s10(i32 a) { a %= 3600; if (a < 0) a += 3600; return sine(a); }
struct Shape { i32 bend, drive, color, ax, ay; };
// One point of the figure at angle t (tenths of a degree), Q10 units.
void at(const Shape& s, i32 t, i32 turn, i32& x, i32& y) {
    const i32 warp = (s.bend * s10(t) >> 10) * (300 + s.drive) >> 10;  // up to about 130 degrees
    x = s.ax * s10(t + warp) >> 10;
    const i32 two = s10(2 * t + turn), three = s10(3 * t + turn * 2);
    y = s.ay * (((1024 - s.color) * two + s.color * three) >> 10) >> 10;
}
void trace(Frame::path_type& path, const Shape& s, i32 turn) {
    for (u32 i = 0; i < Frame::point_count; ++i) {
        i32 x, y;
        at(s, i32(i) * 3600 / i32(Frame::point_count), turn, x, y);
        path.points[i].x = clamp(x, -63 * unit, 63 * unit);
        path.points[i].y = clamp(y, -63 * unit, 63 * unit);
    }
}
}

inline void display_reset(DisplayState& state) {
    state.serial = state.track = state.initialized = 0;
    state.key = 1;
    state.pulse = state.glow = 0;
    state.turn = 300;
    state.run = 0;
    state.lag[0] = state.lag[1] = 300;
}

inline void display(DisplayState& state, const opxy::SynthScreenInput& input, Frame& frame) {
    const i32 elapsed = clamp(input.elapsed(), 0, 102);
    if (!state.initialized || state.track != input.track().firmwareIndex()) { state.pulse = state.glow = 0; state.serial = input.noteSerial(); }
    state.initialized = 1;
    state.track = input.track().firmwareIndex();
    const bool held = input.heldNotes().valueOr(0u) != 0;
    const bool still = input.reducedMotion() != 0;
    const i32 drive = frac10(input.slots()[0]), bend = frac10(input.slots()[1]);
    const i32 level = frac10(input.slots()[2]), color = frac10(input.slots()[3]);
    if (input.noteSerial() != state.serial) {
        state.serial = input.noteSerial();
        state.pulse = 1024;
        state.turn = (state.turn + 450u) % 3600u;
    }
    if (!still) {
        state.pulse = clamp(state.pulse - elapsed * 2, 0, 1024);
        state.glow = clamp(state.glow + (held ? elapsed * 4 : -elapsed * 2), 0, 1024);
        const u32 speed = u32(state.glow) * 3u + u32(state.pulse) * 6u;  // tenths of a degree a second, times 1024/1000
        state.lag[1] = state.lag[0];
        state.lag[0] = state.turn;
        state.turn = (state.turn + u32(elapsed) * speed / 1024u * 40u / 100u) % 3600u;
        if (speed) state.run = (state.run + u32(elapsed) * (speed + 300u) / 1024u) % 3600u;
        if (!speed) { state.lag[0] = state.lag[1] = state.turn; }
    } else {
        state.pulse = state.glow = 0;
        state.lag[0] = state.lag[1] = state.turn;
    }
    const i32 grow = 704 + (level * 200 >> 10) + (state.pulse * state.pulse >> 13);  // Q10 of 64 units
    Shape s{bend - 512, drive, color, 0, 0};
    s.bend = (bend - 512) * 2;  // -1024..1022: lean either way
    s.ax = (40 + (drive * 16 >> 10)) * grow;  // Q10 units
    s.ay = 32 * grow;
    s.ax >>= 0; s.ay >>= 0;
    s.ax = s.ax * unit >> 10; s.ay = s.ay * unit >> 10;
    trace(frame.paths[0], s, i32(state.turn));
    trace(frame.paths[1], s, i32(state.lag[0]) - 60);
    trace(frame.paths[2], s, i32(state.lag[1]) - 140);
    state.key = state.key + 1u ? state.key + 1u : 1u;
    for (u32 p = 0; p < 3; ++p) frame.paths[p].key = state.key;
    place(frame, 0, 240 * unit, 120 * unit, 2 * unit - 400, 3, Paint::stroke);
    if (state.glow > 0 || state.pulse > 0) {
        place(frame, 1, 240 * unit, 120 * unit, 2 * unit - 400, 1, Paint::stroke);
        place(frame, 2, 240 * unit, 120 * unit, 2 * unit - 400, 4, Paint::stroke);
    } else {
        hide(frame, 1);
        hide(frame, 2);
    }
    // Beam heads: a bright head and a tail of dimming dots.
    for (u32 i = 0; i < 6; ++i) {
        i32 x, y;
        at(s, i32(state.run) - i32(i) * 70, i32(state.turn), x, y);
        const i32 k = 2 * unit - 400;
        const i32 r = i == 0 ? unit + (state.pulse >> 1) : unit - i32(i) * 120;
        place(frame, 3 + i, 240 * unit + (x * k >> 10), 120 * unit + (y * k >> 10), r,
              i == 0 ? 0 : i < 3 ? 2 : 1, i == 0 ? Paint::fill_and_stroke : Paint::stroke);
    }
}
}
