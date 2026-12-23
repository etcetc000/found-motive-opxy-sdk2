#include "display.h"

// Upright Bass screen (kit 018): the front of a double bass, strings running
// from the fingerboard over the bridge. Each note plucks one string, which
// swings wide and slow (Pluck sets how wide, Tone how fast it shivers) and
// rings for the Decay time while its neighbours hum along. The fingertip slides
// to a new stop on every note, gliding as slowly as Slide asks. A ring spreads
// from the bridge on each pluck. A held pattern keeps the line walking. Page 2
// headers name the Mode and the Key ("Am" with minor). Reduced motion holds still.
// Inspired by the animated screens of Max Mockett's OP-XY machines; drawn new.
// MIT, copyright 2026 Open-XY contributors.
namespace upright {
namespace {
using namespace opxy::draw;
using opxy::i32;
using opxy::u32;
i32 frac10(i32 q31) { return q31 < 0 ? 0 : q31 >> 21; }
u32 step_of(i32 q31, u32 count) {
    const u32 s = ((q31 < 0 ? 0u : u32(q31) >> 16) * count) >> 15;
    return s < count ? s : count - 1u;
}
u32 step3(i32 q31) { return step_of(q31, 3); }
const char* const kModeText[3] = {"play", "major", "minor"};
const char* const kKeyText[12] = {"C", "Db", "D", "Eb", "E", "F", "Gb", "G", "Ab", "A", "Bb", "B"};
// Page 2 header: the stock page would show Mode and Key as numbers, so the
// header names them: "minor" and "Am" (the m follows the Mode).
void key_header(Frame& frame, const opxy::SynthScreenInput& input, u32 mode) {
    char key[4] = {0, 0, 0, 0};
    const char* name = kKeyText[step_of(input.slots()[5], 12)];
    u32 n = 0;
    while (name[n] && n < 2) { key[n] = name[n]; ++n; }
    if (mode == 2u) key[n] = 'm';
    for (u32 i = 0; i < 4; ++i) {
        const u32 shown = input.shown(i);
        header(frame, i, shown == 4u ? kModeText[mode] : shown == 5u ? key : "");
    }
}
}
// String columns in path units (drawn at scale 1, centred at x 240), E to G.
const signed char kColumn[4] = {-18, -6, 6, 18};
const unsigned char kPluckOrder[8] = {0, 2, 1, 3, 0, 1, 2, 1};
namespace {
// A pair of strings as one closed loop: string a down, string b back up; the
// ends hide under the nut and the bridge.
void pair(Frame::path_type& path, const DisplayState& s, u32 a, i32 stop, bool still) {
    for (u32 k = 0; k < 2; ++k) {
        const u32 str = a + k;
        const i32 swing = still ? 0 : s.amp[str] * sine(i32(s.phase[str])) >> 10;  // Q10 px
        for (u32 i = 0; i < 16; ++i) {
            const u32 j = k ? 15 - i : i;
            const i32 y = -64 + i32(j) * 128 / 15;
            // The plucked string swings below the fingertip only.
            const i32 from = str == s.pluck ? stop : -64 * unit;
            const i32 span = 64 * unit - from;
            const i32 at = y * unit - from;
            const i32 bow = at <= 0 || span <= 0 ? 0 : swing * sine(i32((at >> 4) * 1800 / (span >> 4))) >> 10;
            path.points[k * 16 + i].x = clamp(kColumn[str] * unit + bow, -63 * unit, 63 * unit);
            path.points[k * 16 + i].y = y * unit;
        }
    }
}
}

inline void display_reset(DisplayState& state) {
    state.track = state.initialized = state.serial = 0;
    state.key = 1;
    state.next = 0;
    state.pluck = 0;
    state.finger = state.target = -20 * unit;
    for (u32 i = 0; i < 4; ++i) { state.amp[i] = 0; state.phase[i] = i * 900u; }
    for (u32 i = 0; i < 3; ++i) state.ring[i] = 1024;
}

inline void display(DisplayState& state, const opxy::SynthScreenInput& input, Frame& frame) {
    const i32 elapsed = clamp(input.elapsed(), 0, 102);
    if (!state.initialized || state.track != input.track().firmwareIndex()) {
        for (u32 i = 0; i < 4; ++i) state.amp[i] = 0;
        for (u32 i = 0; i < 3; ++i) state.ring[i] = 1024;
        state.serial = input.noteSerial();
    }
    state.initialized = 1;
    state.track = input.track().firmwareIndex();
    const bool held = input.heldNotes().valueOr(0u) != 0;
    const u32 mode = step3(input.slots()[4]);  // 0 play, 1 major, 2 minor
    const bool pattern = mode != 0u;
    const bool still = input.reducedMotion() != 0;
    const i32 reach = (5 + frac10(input.slots()[1]) * 9 / 1024) * unit;  // Pluck: 5 to 14 px
    const i32 shiver = 500 + frac10(input.slots()[0]) * 900 / 1024;      // Tone: 5 to 14 swings a second
    const i32 fall = 4 - frac10(input.slots()[7]) * 3 / 1024;            // Decay: about 0.3 to 3 s
    const i32 glide = 1024 - frac10(input.slots()[2]) * 15 / 16;          // Slide: snap to slow glide
    if (input.noteSerial() != state.serial) {
        const u32 starts = input.noteSerial() - state.serial;
        state.serial = input.noteSerial();
        for (u32 n = 0; n < (starts < 2u ? starts : 2u); ++n) {
            state.pluck = kPluckOrder[(state.next + n) % 8u];
            state.amp[state.pluck] = reach;
            for (u32 i = 0; i < 4; ++i) if (i != state.pluck && state.amp[i] < reach / 6) state.amp[i] = reach / 6;
        }
        // A new stop down the fingerboard, from the scroll end to the body.
        state.target = (-50 + i32((state.serial * 37u + state.next * 11u) % 60u)) * unit;
        state.ring[state.next % 3u] = 0;
        state.next = state.next + 1u;
    }
    if (!still) {
        for (u32 i = 0; i < 4; ++i) {
            state.phase[i] = (state.phase[i] + u32(elapsed) * u32(shiver - i32(i) * 60) * 36u / 1024u * 10u / 10u) % 3600u;
            state.amp[i] = clamp(state.amp[i] - (state.amp[i] * elapsed * fall >> 11) - elapsed * 2, 0, 14 * unit);
        }
        if (held && pattern && state.amp[state.pluck] < reach / 3) state.amp[state.pluck] = reach * 2 / 3;
        const i32 d = state.target - state.finger;
        state.finger += d * clamp(elapsed * glide >> 9, 1, 1024) >> 10;
        if (d > -unit && d < unit) state.finger = state.target;
        for (u32 i = 0; i < 3; ++i) state.ring[i] = clamp(state.ring[i] + elapsed * fall / 3 + elapsed / 2, 0, 1024);
    } else {
        for (u32 i = 0; i < 4; ++i) state.amp[i] = 0;
        for (u32 i = 0; i < 3; ++i) state.ring[i] = 1024;
        state.finger = state.target;
    }
    pair(frame.paths[0], state, 0, state.finger, still);
    pair(frame.paths[1], state, 2, state.finger, still);
    state.key = state.key + 1u ? state.key + 1u : 1u;
    frame.paths[0].key = frame.paths[1].key = state.key;
    place(frame, 0, 240 * unit, 100 * unit, unit, 3, Paint::stroke);
    place(frame, 1, 240 * unit, 100 * unit, unit, 0, Paint::stroke);
    const bool pressing = held || state.amp[state.pluck] > reach / 2;
    place(frame, 2, (240 + kColumn[state.pluck]) * unit, 100 * unit + state.finger, unit,
          pressing ? 0 : 1, pressing ? Paint::fill_and_stroke : Paint::stroke);
    for (u32 i = 0; i < 3; ++i) {
        const i32 age = state.ring[i];
        if (age >= 1024) { hide(frame, 3 + i); continue; }
        place(frame, 3 + i, 240 * unit, 172 * unit, unit + age, age < 300 ? 2 : age < 650 ? 4 : 5, Paint::stroke);
    }
    key_header(frame, input, mode);
}
}
