#include "display.h"

// Groove Kit screen (kit 018): the pattern as a round step sequencer. Four
// rings of 16 steps show the style's Kick (inside), Snare, Hats and Perc; a
// hand sweeps round while a pattern is held (a bar in two seconds; screens do
// not see the tempo), each step lighting up as it plays, swung by Feel and
// sized by Punch. The drum head in the middle jumps with every kick and snare,
// cornered by Tone; Room sets how long the hits glow. Parts that are off go
// dark. In one-shot styles each note flashes a ring. The line at the top names
// the mode and style ("PATTERN HIP HOP" or "ONE SHOT HIP HOP"); Style and Parts
// are drawn by name in place of the stock numbers. Reduced motion holds still.
// Inspired by the animated screens of Max Mockett's OP-XY machines; drawn new.
// MIT, copyright 2026 Open-XY contributors.
namespace groovekit {
namespace {
using namespace opxy::draw;
using opxy::i32;
using opxy::u32;
i32 frac10(i32 q31) { return q31 < 0 ? 0 : q31 >> 21; }
u32 step_of(i32 q31, u32 count) {
    const u32 s = ((q31 < 0 ? 0u : u32(q31) >> 16) * count) >> 15;
    return s < count ? s : count - 1u;
}
const unsigned char kPartsMask[8] = {15, 11, 14, 7, 3, 13, 12, 1};
const char* const kStyleText[7] = {"HipHop", "Alt", "R&B", "Rock", "Regtn", "Latin", "Funk"};
const char* const kStyleLine[7] = {"HIP HOP", "ALT", "R&B", "ROCK", "REGGAETON", "LATIN", "FUNK"};
const char* const kPartsText[8] = {"All", "NoHat", "NoKik", "NoPrc", "K+S", "NoSnr", "H+P", "Kick"};
// Steps per part for each style, bit n = step n (a picture of the groove).
const unsigned short kSteps[7][4] = {
    {0x0541, 0x1010, 0x5555, 0x4080},  // HipHop
    {0x0101, 0x1010, 0xFFFF, 0x0404},  // Alt
    {0x0441, 0x9010, 0x5D5D, 0x2020},  // R&B
    {0x0501, 0x1010, 0x5555, 0x8000},  // Rock
    {0x1111, 0x4848, 0x5555, 0x0404},  // Regtn
    {0x0909, 0x1090, 0x6D6D, 0x2424},  // Latin
    {0x1441, 0x9290, 0xFFFF, 0x0802},  // Funk
};
const unsigned char kRadius[4] = {34, 50, 66, 82};
void names(Frame& frame, const opxy::SynthScreenInput& input, u32 style, u32 parts, bool oneshot) {
    char line[24];
    const char* mode = oneshot ? "ONE SHOT " : "PATTERN ";
    u32 n = 0;
    for (const char* c = mode; *c && n < 23; ++c) line[n++] = *c;
    for (const char* c = kStyleLine[style]; *c && n < 23; ++c) line[n++] = *c;
    line[n] = 0;
    text(frame, 0, 16 * unit, 40 * unit, unit, line);
    for (u32 i = 0; i < 4; ++i) {
        const u32 shown = input.shown(i);
        header(frame, i, shown == 0u ? kStyleText[style] : shown == 1u ? kPartsText[parts] : "");
    }
}
void head(Frame::path_type& path, i32 wobble, i32 sharp, u32 turn) {
    for (u32 i = 0; i < 16; ++i) {
        const i32 t = i32(i) * 225;
        i32 r = 20 * unit - (i & 1u ? sharp * 3 : 0) + (wobble * sine(i32((u32(t * 3) + turn) % 3600u)) >> 10) * 4;
        r = clamp(r, 12 * unit, 28 * unit);
        path.points[i].x = (r >> 5) * sine(t + 900 < 3600 ? t + 900 : t - 2700) >> 5;
        path.points[i].y = (r >> 5) * sine(t) >> 5;
    }
}
// The hand: a slim closed needle from the head's rim to past the last ring.
void hand(Frame::path_type& path, i32 a) {
    for (u32 i = 0; i < 16; ++i) {
        const u32 j = i < 8 ? i : 15 - i;
        const i32 len = 24 + i32(j) * 64 / 7;  // 24 to 88 px along
        const i32 w = (i < 8 ? 1 : -1) * (j == 7 ? 1 : 2) * unit;  // half width, Q10 px
        const i32 c = sine((a + 900) % 3600), s = sine(a);
        path.points[i].x = len * s + (w * c >> 10);
        path.points[i].y = -(len * c) + (w * s >> 10);
        path.points[i].x = clamp(path.points[i].x / 2, -63 * unit, 63 * unit);
        path.points[i].y = clamp(path.points[i].y / 2, -63 * unit, 63 * unit);
    }
}
}

inline void display_reset(DisplayState& state) {
    state.track = state.initialized = state.serial = 0;
    state.key = 1;
    state.clock = 0;
    state.step = 15;
    state.running = 0;
    state.energy = 0;
    state.wobble = 0;
    for (u32 i = 0; i < 4; ++i) { state.flash[i] = 0; state.lit[i] = 0; }
}

// Always inlined: a stand-alone copy would land in a COMDAT group, which the kit linker refuses.
[[gnu::always_inline]] inline void display(DisplayState& state, const opxy::SynthScreenInput& input, Frame& frame) {
    const i32 elapsed = clamp(input.elapsed(), 0, 102);
    if (!state.initialized || state.track != input.track().firmwareIndex()) {
        state.energy = 0;
        state.running = 0;
        for (u32 i = 0; i < 4; ++i) state.flash[i] = 0;
        state.serial = input.noteSerial();
    }
    state.initialized = 1;
    state.track = input.track().firmwareIndex();
    const bool held = input.heldNotes().valueOr(0u) != 0;
    const bool still = input.reducedMotion() != 0;
    const u32 style14 = step_of(input.slots()[0], 14), parts = step_of(input.slots()[1], 8);
    const bool oneshot = style14 >= 7u;
    const u32 style = style14 % 7u;
    const u32 mask = kPartsMask[parts];
    const i32 feel = frac10(input.slots()[2]), human = frac10(input.slots()[3]);
    const i32 tone = frac10(input.slots()[4]), punch = frac10(input.slots()[5]);
    const i32 room = frac10(input.slots()[7]);
    bool start = false;
    if (input.noteSerial() != state.serial) { state.serial = input.noteSerial(); start = true; }
    const auto hit = [&](u32 part, u32 at) {
        if (!((mask >> part) & 1u)) return;
        state.flash[part] = 1024;
        state.lit[part] = at;
        if (part < 2u) state.energy = clamp(state.energy + 600 + (punch >> 1), 0, 1024);
    };
    if (!still) {
        if (oneshot) {
            state.running = 0;
            if (start) {
                const u32 part = state.serial % 4u;
                for (u32 p = 0; p < 4; ++p) if ((mask >> ((part + p) % 4u)) & 1u) { hit((part + p) % 4u, 16u); break; }
            }
        } else if (held) {
            if (start || !state.running) { state.clock = 0; state.step = 15; }
            state.running = 1;
            state.clock += elapsed * 1000 / 1024;
            if (state.clock >= 2000) state.clock -= 2000;
            // Feel swings the odd steps late, up to a third of a step.
            u32 now = u32(state.clock) / 125u;
            const i32 into = state.clock - i32(now) * 125;
            if ((now & 1u) && into < feel * 42 / 1024) now -= 1u;
            if (now != state.step) {
                state.step = now;
                for (u32 p = 0; p < 4; ++p) if ((kSteps[style][p] >> now) & 1u) hit(p, now);
            }
        } else {
            state.running = 0;
        }
        const i32 fade = (6 - room * 5 / 1024) / (oneshot ? 2 : 1) + 1;  // one-shot hits glow longer
        for (u32 p = 0; p < 4; ++p) state.flash[p] = clamp(state.flash[p] - elapsed * fade, 0, 1024);
        state.energy = clamp(state.energy - elapsed * 4, 0, 1024);
        if (state.energy) state.wobble = (state.wobble + u32(elapsed) * (2000u + u32(human) * 4u) / 1024u * 4u) % 3600u;
    } else {
        state.running = 0;
        state.energy = 0;
        for (u32 p = 0; p < 4; ++p) state.flash[p] = 0;
    }
    names(frame, input, style, parts, oneshot);
    head(frame.paths[0], state.energy, tone, state.wobble);
    const i32 angle = state.running ? state.clock * 3600 / 2000 : 0;
    hand(frame.paths[1], angle);
    state.key = state.key + 1u ? state.key + 1u : 1u;
    frame.paths[0].key = frame.paths[1].key = state.key;
    const i32 cx = 240 * unit, cy = 124 * unit;
    place(frame, 0, cx, cy, unit, state.energy > 300 ? 3 : 0, Paint::stroke);
    if (state.running) place(frame, 1, cx, cy, 2 * unit, 2, Paint::fill_and_stroke);
    else hide(frame, 1);
    for (u32 p = 0; p < 4; ++p) {
        const bool on = (mask >> p) & 1u;
        for (u32 s = 0; s < 16; ++s) {
            const u32 n = 2 + p * 16 + s;
            const i32 a = i32(s) * 225;
            const i32 px = cx + kRadius[p] * sine(a);
            const i32 py = cy - kRadius[p] * sine((a + 900) % 3600);
            const bool set = (kSteps[style][p] >> s) & 1u;
            const bool lit = on && state.flash[p] > 0 && (state.lit[p] == s || state.lit[p] == 16u);
            if (lit) {
                const i32 f = state.flash[p];
                place(frame, n, px, py, unit + (f * (256 + (punch >> 1)) >> 10), f > 400 ? 0 : 2, Paint::fill_and_stroke);
            } else if (on && set) {
                place(frame, n, px, py, unit, 1, Paint::stroke);
            } else {
                place(frame, n, px, py, unit / 2 - 128, on ? 4 : 5, Paint::stroke);
            }
        }
    }
}
}
